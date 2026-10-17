#include "BackendBridge.h"

#include <cmath>
#include <dlfcn.h>

namespace
{
constexpr int statusPollMs = 250;
// Safety net for a wedged backend: if the child is alive but neither the
// status file nor process output changes for this long, fail the job.
constexpr juce::uint32 backendStallTimeoutMs = 30 * 60 * 1000;

juce::File getCurrentModuleBinary()
{
    Dl_info info {};
    if (dladdr (reinterpret_cast<const void*> (&getCurrentModuleBinary), &info) != 0 && info.dli_fname != nullptr)
        return juce::File (juce::String::fromUTF8 (info.dli_fname));

    return {};
}

class ProcessOutputReaderThread final : public juce::Thread
{
public:
    ProcessOutputReaderThread (juce::ChildProcess& processToRead,
                               juce::CriticalSection& bufferLock,
                               juce::String& sharedBuffer)
        : juce::Thread ("GSS Backend Output Reader"),
          process (processToRead),
          bufferLock (bufferLock),
          buffer (sharedBuffer)
    {
    }

    void run() override
    {
        while (! threadShouldExit())
        {
            char chunk[4096];
            const auto bytesRead = process.readProcessOutput (chunk, sizeof (chunk));
            if (bytesRead <= 0)
                break; // EOF: the child closed its output pipe

            {
                const juce::ScopedLock scopedLock (bufferLock);
                buffer += juce::String::fromUTF8 (chunk, (size_t) bytesRead);
            }
        }
    }

private:
    juce::ChildProcess& process;
    juce::CriticalSection& bufferLock;
    juce::String& buffer;
};

} // namespace

BackendBridge::BackendBridge() = default;
BackendBridge::~BackendBridge()
{
    cancel();
    shutdownDaemon();
}

namespace
{
constexpr int defaultDaemonPort = 8331;
constexpr int daemonStartupTimeoutMs = 45'000;

// Minimal JSON HTTP helper: a non-empty body makes the request a POST.
bool daemonJsonRequest (const juce::String& url,
                        const juce::String& body,
                        int timeoutMs,
                        juce::var& parsedOut,
                        int& statusCodeOut)
{
    auto target = juce::URL (url);
    if (body.isNotEmpty())
        target = target.withPOSTData (body);

    auto statusCode = 0;
    auto stream = std::unique_ptr<juce::InputStream> (target.createInputStream (
        juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
            .withConnectionTimeoutMs (timeoutMs)
            .withExtraHeaders ("Content-Type: application/json")
            .withStatusCode (&statusCode)));
    if (stream == nullptr)
        return false;

    statusCodeOut = statusCode;
    if (statusCode < 200 || statusCode >= 300)
        return false;

    parsedOut = juce::JSON::parse (stream->readEntireStreamAsString());
    return true;
}

juce::File daemonJobsDirectory()
{
    return juce::File::getSpecialLocation (juce::File::tempDirectory)
        .getChildFile ("GuitarStemSplit")
        .getChildFile ("daemon-jobs");
}
}

bool BackendBridge::start (const Request& request)
{
    if (! request.inputFile.existsAsFile() || ! request.outputDirectory.isDirectory())
        return false;

    cancel();

    const juce::ScopedLock scopedLock (lock);

    cleanupTempJobDir();

    const auto pythonRoot = resolveBackendPythonRoot();

    if (! pythonRoot.isDirectory())
    {
        status.phase = "error";
        status.message = "Bundled backend package is missing from the plugin bundle.";
        status.error = "Missing bundled backend package.";
        status.failed = true;
        status.finished = true;
        status.running = false;
        publishStatus();
        return false;
    }

    // Daemon path first: a warm `serve` process skips the per-job model load.
    // Set GSS_DISABLE_DAEMON=1 to force the classic per-job process.
    const auto daemonDisabled =
        juce::SystemStats::getEnvironmentVariable ("GSS_DISABLE_DAEMON", {}).trim() == "1";

    if (! daemonDisabled)
    {
        daemonPort = resolveDaemonPort();
        if (daemonHealthCheck (300))
        {
            if (submitDaemonJob (request))
            {
                startTimer (statusPollMs);
                return true;
            }
            appendToSessionLog ("Daemon job submit failed; falling back to a per-job process.");
        }
        else if (startDaemonProcess())
        {
            tempJobDir = juce::File();
            initialiseStatusFor (request);
            status.message = "Starting the separation daemon (first job loads model weights)...";
            appendToSessionLog ("Launching separation daemon on port " + juce::String (daemonPort) + ".");
            pendingDaemonRequest = request;
            daemonStarting = true;
            daemonStartAttemptMs = juce::Time::getMillisecondCounter();
            publishStatus();
            startTimer (statusPollMs);
            return true;
        }
    }

    startDirectProcessLocked (request);
    return status.running;
}

void BackendBridge::initialiseStatusFor (const Request& request)
{
    status = {};
    status.phase = "launch";
    status.message = "Launching offline separation backend";
    status.running = true;
    status.finished = false;
    status.failed = false;
    status.progress = 0.01;
    status.inputFile = request.inputFile;
    status.outputDirectory = request.outputDirectory;
    status.statusFile = tempJobDir.getChildFile ("status.json");
    status.manifestFile = request.outputDirectory.getChildFile ("manifest.json");
    status.logFile = request.outputDirectory.getChildFile ("guitar_stem_split.log");
    status.resultSummary = {};
    status.updatedAt = juce::Time::getCurrentTime().toMilliseconds() / 1000.0;
    lastObservedStatusUpdate = 0.0;
    lastActivityMs = juce::Time::getMillisecondCounter();
    logDirectoryEnsured = false;
}

void BackendBridge::startDirectProcessLocked (const Request& request)
{
    const auto bundledPythonExecutable = resolveBundledPythonExecutable();
    tempJobDir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                     .getChildFile ("GuitarStemSplit")
                     .getChildFile (juce::Uuid().toString());
    if (! tempJobDir.createDirectory())
    {
        status.phase = "error";
        status.message = "Unable to create the backend job workspace.";
        status.error = "Temp directory creation failed.";
        status.failed = true;
        status.finished = true;
        status.running = false;
        publishStatus();
        return;
    }

    initialiseStatusFor (request);

    const auto pythonRoot = resolveBackendPythonRoot();
    const auto pythonExecutable = resolvePythonExecutable();
    childProcess = std::make_unique<juce::ChildProcess>();
    appendToSessionLog ("Starting backend job");
    appendToSessionLog ("Input: " + request.inputFile.getFullPathName());
    appendToSessionLog ("Output: " + request.outputDirectory.getFullPathName());
    appendToSessionLog ("Preset: " + request.preset + " | Device: " + request.device + " | Format: " + request.outputFormat);
    appendToSessionLog ("Model preset: " + request.modelPreset);
    appendToSessionLog ("Guitar splitter: " + request.guitarSplitter);
    appendToSessionLog(
        "Process mode: " + request.processMode
        + " | MP3 bitrate: " + juce::String (request.mp3BitrateKbps)
        + " | Keep intermediate: " + juce::String (request.keepIntermediate ? "true" : "false")
        + " | Write manifest: " + juce::String (request.writeManifest ? "true" : "false")
        + " | Export debug: " + juce::String (request.exportMidSideDebug ? "true" : "false")
    );
    if (! pythonExecutable.existsAsFile())
    {
        status.phase = "error";
        status.message = "Python runtime is not available.";
        status.error = "Missing python executable.";
        status.failed = true;
        status.finished = true;
        status.running = false;
        appendToSessionLog ("Python runtime unavailable.");
        publishStatus();
        return;
    }

    appendToSessionLog ("Python executable: " + pythonExecutable.getFullPathName());
    if (bundledPythonExecutable.existsAsFile() && bundledPythonExecutable != pythonExecutable)
        appendToSessionLog ("Bundled python runtime is incomplete; falling back to system python.");

    const auto args = buildCommandLine (request, pythonRoot);
    appendToSessionLog ("Command: " + args.joinIntoString (" "));
    if (! childProcess->start (args, juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr))
    {
        status.phase = "error";
        status.message = "Failed to start backend process.";
        status.error = "Unable to launch python child process.";
        status.running = false;
        status.finished = true;
        status.failed = true;
        appendToSessionLog ("Failed to start backend process.");
        publishStatus();
        return;
    }

    outputReader = std::make_unique<ProcessOutputReaderThread> (*childProcess, outputLock, pendingProcessOutput);
    outputReader->startThread();

    publishStatus();
    startTimer (statusPollMs);
}

int BackendBridge::resolveDaemonPort() const
{
    const auto forced = juce::SystemStats::getEnvironmentVariable ("GSS_DAEMON_PORT", {}).trim();
    const auto parsed = forced.getIntValue();
    return parsed > 0 ? parsed : defaultDaemonPort;
}

bool BackendBridge::daemonHealthCheck (int timeoutMs) const
{
    juce::var parsed;
    auto statusCode = 0;
    if (! daemonJsonRequest ("http://127.0.0.1:" + juce::String (daemonPort) + "/health",
                             {}, timeoutMs, parsed, statusCode))
        return false;

    auto* object = parsed.getDynamicObject();
    return object != nullptr && (bool) object->getProperty ("ok");
}

bool BackendBridge::startDaemonProcess()
{
    const auto jobsDir = daemonJobsDirectory();
    if (! jobsDir.createDirectory())
        return false;

    const auto pythonRoot = resolveBackendPythonRoot();
    const auto pythonExecutable = resolvePythonExecutable();
    if (! pythonRoot.isDirectory() || ! pythonExecutable.existsAsFile())
        return false;

    juce::StringArray pythonPathEntries;
    pythonPathEntries.add (pythonRoot.getFullPathName());
    const auto bundledSitePackages = resolveBundledSitePackagesRoot();
    if (bundledSitePackages.isDirectory())
        pythonPathEntries.add (bundledSitePackages.getFullPathName());

    juce::StringArray args;
    args.add ("/usr/bin/env");
    args.add ("PYTHONPATH=" + pythonPathEntries.joinIntoString (":"));
    args.add ("TORCH_HOME=" + resolveModelsRoot().getChildFile ("demucs/torch-cache").getFullPathName());
    args.add (pythonExecutable.getFullPathName());
    args.add ("-m");
    args.add ("guitar_stem_split");
    args.add ("serve");
    args.add ("--host");
    args.add ("127.0.0.1");
    args.add ("--port");
    args.add (juce::String (daemonPort));
    args.add ("--jobs-dir");
    args.add (jobsDir.getFullPathName());

    daemonProcess = std::make_unique<juce::ChildProcess>();
    if (! daemonProcess->start (args, juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr))
    {
        daemonProcess.reset();
        return false;
    }
    return true;
}

bool BackendBridge::submitDaemonJob (const Request& request)
{
    auto* payload = new juce::DynamicObject();
    payload->setProperty ("input", request.inputFile.getFullPathName());
    payload->setProperty ("output", request.outputDirectory.getFullPathName());
    payload->setProperty ("device", request.device);
    payload->setProperty ("one_click_preset", request.preset);
    payload->setProperty ("model_preset", request.modelPreset);
    payload->setProperty ("output_format", request.outputFormat);
    payload->setProperty ("mp3_bitrate_kbps", request.mp3BitrateKbps);
    payload->setProperty ("guitar_splitter", request.guitarSplitter);
    payload->setProperty ("process_mode", request.processMode);
    payload->setProperty ("keep_intermediate", request.keepIntermediate);
    payload->setProperty ("write_manifest", request.writeManifest);
    payload->setProperty ("export_mid_side_debug", request.exportMidSideDebug);

    const auto bandsplit = resolveModelsRoot().getChildFile ("bandsplit/bandsplit_lead_rhythm.ckpt");
    if (bandsplit.existsAsFile())
        payload->setProperty ("bandsplit_checkpoint", bandsplit.getFullPathName());

    juce::var parsed;
    auto statusCode = 0;
    const auto submitted = daemonJsonRequest (
        "http://127.0.0.1:" + juce::String (daemonPort) + "/jobs",
        juce::JSON::toString (juce::var (payload), false), 3000, parsed, statusCode);
    if (! submitted)
    {
        appendToSessionLog ("Daemon POST /jobs failed with HTTP " + juce::String (statusCode) + ".");
        return false;
    }

    auto* object = parsed.getDynamicObject();
    const auto jobId = object != nullptr ? object->getProperty ("id").toString() : juce::String();
    if (jobId.isEmpty())
    {
        appendToSessionLog ("Daemon POST /jobs returned no job id.");
        return false;
    }

    tempJobDir = juce::File();
    initialiseStatusFor (request);
    daemonJobId = jobId;
    status.message = "Job accepted by the separation daemon.";
    appendToSessionLog ("Daemon job " + jobId + " submitted (port " + juce::String (daemonPort) + ").");
    appendToSessionLog ("Daemon job log: " + daemonJobsDirectory().getChildFile (jobId + ".log").getFullPathName());
    publishStatus();
    return true;
}

void BackendBridge::pollDaemonJob()
{
    juce::var parsed;
    auto statusCode = 0;
    if (! daemonJsonRequest ("http://127.0.0.1:" + juce::String (daemonPort) + "/jobs/" + daemonJobId,
                             {}, 2000, parsed, statusCode))
    {
        appendToSessionLog ("Daemon job poll failed (HTTP " + juce::String (statusCode) + ").");
        status.phase = "error";
        status.message = "The separation daemon connection was lost.";
        status.error = "Lost contact with the separation daemon while the job was running.";
        status.running = false;
        status.finished = true;
        status.failed = true;
        daemonJobId.clear();
        stopTimer();
        shutdownDaemon();
        publishStatus();
        return;
    }

    auto* object = parsed.getDynamicObject();
    if (object == nullptr)
        return;

    const auto state = object->getProperty ("state").toString();
    const auto wasRunning = status.running;
    status.phase = object->getProperty ("phase").toString();
    status.message = object->getProperty ("message").toString();
    status.progress = (double) object->getProperty ("progress");
    status.updatedAt = (double) object->getProperty ("updated_at");
    // The snapshot's updated_at mirrors the pipeline status file, so a stalled
    // pipeline shows up as a frozen timestamp; mirror the direct path's
    // watchdog on it.
    if (status.updatedAt > 0.0 && std::abs (status.updatedAt - lastObservedStatusUpdate) > 0.0001)
    {
        lastObservedStatusUpdate = status.updatedAt;
        lastActivityMs = juce::Time::getMillisecondCounter();
    }

    // Only running jobs can stall; a queued job may legitimately wait a long
    // time behind another task on the shared daemon worker.
    if (state == "running" && juce::Time::getMillisecondCounter() - lastActivityMs > backendStallTimeoutMs)
    {
        appendToSessionLog ("Watchdog: daemon job stopped reporting progress; giving up.");
        requestDaemonJobCancel();
        status.phase = "error";
        status.message = "Separation timed out.";
        status.error = "The backend stopped reporting progress for over 30 minutes and was cancelled. "
                       "Check the session log, then retry the job.";
        status.running = false;
        status.finished = true;
        status.failed = true;
        daemonJobId.clear();
        stopTimer();
        publishStatus();
        return;
    }

    if (state == "done")
    {
        status.running = false;
        status.finished = true;
        status.failed = false;
        status.progress = 1.0;
        const auto summary = object->getProperty ("summary").toString();
        if (summary.isNotEmpty())
            status.resultSummary = summary;
        else if (status.manifestFile.existsAsFile())
        {
            const auto manifest = juce::JSON::parse (status.manifestFile.loadFileAsString());
            if (auto* manifestObject = manifest.getDynamicObject())
                if (auto* summaryObject = manifestObject->getProperty ("summary").getDynamicObject())
                    status.resultSummary = "Done in " + juce::String ((double) summaryObject->getProperty ("total_seconds"), 1) + "s"
                                         + " | mode=" + summaryObject->getProperty ("process_mode").toString()
                                         + " | splitter=" + summaryObject->getProperty ("splitter").toString()
                                         + " | format=" + summaryObject->getProperty ("output_format").toString();
        }
        daemonJobId.clear();
        stopTimer();
        appendToSessionLog ("Daemon job finished.");
        publishStatus();
        cleanupTempJobDir();
        return;
    }

    if (state == "failed")
    {
        status.running = false;
        status.finished = true;
        status.failed = true;
        status.error = object->getProperty ("error").toString();
        if (status.error.isEmpty())
            status.error = "The daemon job failed.";
        daemonJobId.clear();
        stopTimer();
        appendToSessionLog ("Daemon job failed: " + status.error);
        publishStatus();
        return;
    }

    if (state == "cancelled")
    {
        status.phase = "cancelled";
        status.message = "Separation cancelled.";
        status.running = false;
        status.finished = true;
        status.failed = true;
        daemonJobId.clear();
        stopTimer();
        appendToSessionLog ("Daemon job cancelled.");
        publishStatus();
        return;
    }

    status.running = true;
    // A job that sat queued for a long time would otherwise trip the stall
    // watchdog on its first running poll.
    if (! wasRunning)
        lastActivityMs = juce::Time::getMillisecondCounter();
    publishStatus();
}

void BackendBridge::requestDaemonJobCancel()
{
    if (daemonJobId.isEmpty())
        return;

    juce::var parsed;
    auto statusCode = 0;
    daemonJsonRequest ("http://127.0.0.1:" + juce::String (daemonPort) + "/jobs/" + daemonJobId + "/cancel",
                       "{}", 1000, parsed, statusCode);
    daemonJobId.clear();
}

void BackendBridge::shutdownDaemon()
{
    const juce::ScopedLock scopedLock (lock);
    if (daemonProcess != nullptr)
    {
        daemonProcess->kill();
        daemonProcess->waitForProcessToFinish (2000);
        daemonProcess.reset();
    }
    daemonJobId.clear();
    daemonStarting = false;
    pendingDaemonRequest.reset();
}

void BackendBridge::fallbackToDirectProcess (const Request& request)
{
    appendToSessionLog ("Falling back to a per-job backend process.");
    startDirectProcessLocked (request);
}

void BackendBridge::cancel()
{
    stopTimer();

    const juce::ScopedLock scopedLock (lock);

    if (daemonJobId.isNotEmpty())
        requestDaemonJobCancel();

    pendingDaemonRequest.reset();
    daemonStarting = false;

    terminateChildProcess();

    if (status.running)
    {
        status.phase = "cancelled";
        status.message = "Separation cancelled.";
        status.running = false;
        status.finished = true;
        status.failed = true;
        appendToSessionLog ("Job cancelled.");
        publishStatus();
    }
}
BackendBridge::Status BackendBridge::getStatus() const
{
    const juce::ScopedLock scopedLock (lock);
    return status;
}

void BackendBridge::addListener (Listener* listener)
{
    listeners.add (listener);
}

void BackendBridge::removeListener (Listener* listener)
{
    listeners.remove (listener);
}

void BackendBridge::timerCallback()
{
    const juce::ScopedLock scopedLock (lock);

    if (daemonStarting)
    {
        if (daemonHealthCheck (250))
        {
            daemonStarting = false;
            const auto request = *pendingDaemonRequest;
            pendingDaemonRequest.reset();
            if (! submitDaemonJob (request))
                fallbackToDirectProcess (request);
        }
        else if (daemonProcess != nullptr && ! daemonProcess->isRunning())
        {
            appendToSessionLog ("Separation daemon exited during startup; falling back to a per-job process.");
            const auto request = *pendingDaemonRequest;
            pendingDaemonRequest.reset();
            daemonStarting = false;
            shutdownDaemon();
            fallbackToDirectProcess (request);
        }
        else if (juce::Time::getMillisecondCounter() - daemonStartAttemptMs > daemonStartupTimeoutMs)
        {
            appendToSessionLog ("Separation daemon did not become healthy in time; falling back to a per-job process.");
            const auto request = *pendingDaemonRequest;
            pendingDaemonRequest.reset();
            daemonStarting = false;
            shutdownDaemon();
            fallbackToDirectProcess (request);
        }
        return;
    }

    if (daemonJobId.isNotEmpty())
    {
        pollDaemonJob();
        return;
    }

    updateFromStatusFile();
    drainPendingProcessOutput();

    if (childProcess == nullptr)
    {
        stopTimer();
        return;
    }

    if (! childProcess->isRunning())
    {
        const auto exitCode = childProcess->getExitCode();
        drainPendingProcessOutput();
        stopOutputReader();
        childProcess.reset();
        stopTimer();

        updateFromStatusFile();
        if (! status.finished)
        {
            const auto missingCompletionStatus = exitCode == 0;
            status.phase = "error";
            status.message = missingCompletionStatus ? "Backend exited before confirming completion." : "Backend exited with an error.";
            status.error = missingCompletionStatus
                             ? "The backend process exited successfully but did not write a final completion status. Check the session log for process output."
                             : "The backend process exited before writing a detailed error.";
            status.running = false;
            status.finished = true;
            status.failed = true;
            appendToSessionLog ("Backend process exited with code " + juce::String (exitCode));
            if (! missingCompletionStatus && status.manifestFile.existsAsFile())
            {
                const auto manifest = juce::JSON::parse (status.manifestFile.loadFileAsString());
                auto* object = manifest.getDynamicObject();
                if (object != nullptr)
                {
                    auto summary = object->getProperty ("summary");
                    auto* summaryObject = summary.getDynamicObject();
                    if (summaryObject != nullptr)
                    {
                        status.resultSummary =
                            "Done in " + juce::String ((double) summaryObject->getProperty ("total_seconds"), 1) + "s"
                            + " | mode=" + summaryObject->getProperty ("process_mode").toString()
                            + " | splitter=" + summaryObject->getProperty ("splitter").toString()
                            + " | format=" + summaryObject->getProperty ("output_format").toString();
                    }
                }
            }
            publishStatus();
        }

        cleanupTempJobDir();
        return;
    }

    if (juce::Time::getMillisecondCounter() - lastActivityMs > backendStallTimeoutMs)
    {
        appendToSessionLog ("Watchdog: backend stopped reporting progress; terminating job.");
        terminateChildProcess();
        status.phase = "error";
        status.message = "Separation timed out.";
        status.error = "The backend stopped reporting progress for over 30 minutes and was terminated. "
                       "Check the session log, then retry the job.";
        status.running = false;
        status.finished = true;
        status.failed = true;
        stopTimer();
        publishStatus();
        cleanupTempJobDir();
    }
}

void BackendBridge::publishStatus()
{
    const auto snapshot = status;
    listeners.call ([&snapshot] (Listener& listener) { listener.backendStatusChanged (snapshot); });
}

void BackendBridge::updateFromStatusFile()
{
    if (! status.statusFile.existsAsFile())
        return;

    const auto parsed = juce::JSON::parse (status.statusFile.loadFileAsString());
    auto* object = parsed.getDynamicObject();
    if (object == nullptr)
        return;

    const auto incomingUpdatedAt = static_cast<double> (object->getProperty ("updated_at"));
    if (incomingUpdatedAt > 0.0 && std::abs (incomingUpdatedAt - lastObservedStatusUpdate) < 0.0001)
        return;

    status.phase = object->getProperty ("phase").toString();
    status.message = object->getProperty ("message").toString();
    status.error = object->getProperty ("error").toString();
    status.progress = static_cast<double> (object->getProperty ("progress"));
    status.updatedAt = incomingUpdatedAt;
    status.running = static_cast<bool> (object->getProperty ("running"));
    status.finished = static_cast<bool> (object->getProperty ("finished"));
    status.failed = static_cast<bool> (object->getProperty ("failed"));

    const auto summaryText = object->getProperty ("summary").toString();
    if (status.finished && ! status.failed && summaryText.isNotEmpty() && status.resultSummary.isEmpty())
        status.resultSummary = summaryText;

    lastObservedStatusUpdate = incomingUpdatedAt;
    lastActivityMs = juce::Time::getMillisecondCounter();
    appendToSessionLog(
        "Status update: phase=" + status.phase
        + " progress=" + juce::String (status.progress, 3)
        + " running=" + juce::String (status.running ? "true" : "false")
        + " finished=" + juce::String (status.finished ? "true" : "false")
        + " failed=" + juce::String (status.failed ? "true" : "false")
        + " message=" + status.message
    );
    publishStatus();
}

void BackendBridge::appendToSessionLog (const juce::String& message)
{
    if (status.logFile == juce::File())
        return;
    if (! logDirectoryEnsured)
    {
        status.logFile.getParentDirectory().createDirectory();
        logDirectoryEnsured = true;
    }
    const auto line = "[" + juce::Time::getCurrentTime().toString (true, true, true, true) + "] " + message + "\n";
    status.logFile.appendText (line, false, false, "\n");
}

void BackendBridge::drainPendingProcessOutput()
{
    juce::String drained;
    {
        const juce::ScopedLock scopedLock (outputLock);
        drained.swapWith (pendingProcessOutput);
    }

    if (drained.isEmpty())
        return;

    lastActivityMs = juce::Time::getMillisecondCounter();
    const auto lines = juce::StringArray::fromLines (drained);
    for (const auto& line : lines)
        if (line.isNotEmpty())
            appendToSessionLog ("Process: " + line);
}

void BackendBridge::stopOutputReader()
{
    if (outputReader == nullptr)
        return;

    outputReader->stopThread (2000);
    outputReader.reset();
    const juce::ScopedLock scopedLock (outputLock);
    pendingProcessOutput.clear();
}

void BackendBridge::terminateChildProcess()
{
    if (childProcess != nullptr)
    {
        childProcess->kill();
        // isRunning() reaps the child via waitpid, so poll it after SIGKILL to
        // avoid leaving a zombie behind.
        childProcess->waitForProcessToFinish (1000);
        drainPendingProcessOutput();
        stopOutputReader();
        childProcess.reset();
    }
}

void BackendBridge::cleanupTempJobDir()
{
    if (tempJobDir != juce::File())
        tempJobDir.deleteRecursively();
    tempJobDir = juce::File();
}

juce::File BackendBridge::resolvePluginResourcesDirectory() const
{
    auto binary = getCurrentModuleBinary();
    if (! binary.exists())
        return {};

    auto macOsDir = binary.getParentDirectory();
    if (macOsDir.getFileName() != "MacOS")
        return {};

    return macOsDir.getParentDirectory().getChildFile ("Resources");
}

juce::File BackendBridge::findSitePackagesUnder (const juce::File& libRoot)
{
    // Runtimes lay out site-packages as lib/pythonX.Y/site-packages; glob for
    // the version directory so the launcher is not pinned to one Python.
    if (! libRoot.isDirectory())
        return {};

    for (const auto& entry : libRoot.findChildFiles (juce::File::findDirectories, false))
        if (entry.getFileName().startsWith ("python")
            && entry.getChildFile ("site-packages").isDirectory())
            return entry.getChildFile ("site-packages");

    return {};
}

juce::File BackendBridge::resolveBackendPythonRoot() const
{
    return resolvePluginResourcesDirectory().getChildFile (GSS_BUNDLED_BACKEND_RELATIVE);
}

juce::File BackendBridge::resolveModelsRoot() const
{
    return resolvePluginResourcesDirectory().getChildFile (GSS_BUNDLED_MODELS_RELATIVE);
}

juce::File BackendBridge::resolveBundledSitePackagesRoot() const
{
    return findSitePackagesUnder (resolvePluginResourcesDirectory().getChildFile (GSS_BUNDLED_SITE_PACKAGES_RELATIVE));
}

juce::File BackendBridge::resolveBundledPythonExecutable() const
{
    return resolvePluginResourcesDirectory().getChildFile (GSS_BUNDLED_PYTHON_RELATIVE);
}

juce::File BackendBridge::resolvePythonExecutable() const
{
    const auto bundledPython = resolveBundledPythonExecutable();
    const auto bundledRuntimeRoot = bundledPython.getParentDirectory().getParentDirectory();
    const auto frameworkLayout = bundledRuntimeRoot.getChildFile ("Python3").isDirectory();
    const auto standaloneLayout = bundledRuntimeRoot.getChildFile ("lib").isDirectory();

    if (bundledPython.existsAsFile() && (frameworkLayout || standaloneLayout))
        return bundledPython;

    return juce::File ("/usr/bin/python3");
}

juce::StringArray BackendBridge::buildCommandLine (const Request& request, const juce::File& pythonRoot) const
{
    juce::StringArray args;
    juce::StringArray pythonPathEntries;
    pythonPathEntries.add (pythonRoot.getFullPathName());

    const auto bundledSitePackages = resolveBundledSitePackagesRoot();
    if (bundledSitePackages.isDirectory())
        pythonPathEntries.add (bundledSitePackages.getFullPathName());

    args.add ("/usr/bin/env");
    args.add ("PYTHONPATH=" + pythonPathEntries.joinIntoString (":"));
    args.add ("TORCH_HOME=" + resolveModelsRoot().getChildFile ("demucs/torch-cache").getFullPathName());
    args.add (resolvePythonExecutable().getFullPathName());
    args.add ("-m");
    args.add ("guitar_stem_split");
    args.add ("separate");
    args.add ("--input");
    args.add (request.inputFile.getFullPathName());
    args.add ("--output");
    args.add (request.outputDirectory.getFullPathName());
    args.add ("--preset");
    args.add (request.preset);
    args.add ("--model-preset");
    args.add (request.modelPreset);
    args.add ("--device");
    args.add (request.device);
    args.add ("--output-format");
    args.add (request.outputFormat);
    args.add ("--mp3-bitrate");
    args.add (juce::String (request.mp3BitrateKbps));
    args.add ("--guitar-splitter");
    args.add (request.guitarSplitter);
    args.add ("--process-mode");
    args.add (request.processMode);
    args.add ("--status-file");
    args.add (status.statusFile.getFullPathName());
    args.add ("--manifest-file");
    args.add (status.manifestFile.getFullPathName());
    args.add ("--log-file");
    args.add (status.logFile.getFullPathName());

    if (request.keepIntermediate)
        args.add ("--keep-intermediate");
    if (! request.writeManifest)
        args.add ("--no-manifest");
    if (request.exportMidSideDebug)
        args.add ("--export-mid-side-debug");

    const auto bandsplit = resolveModelsRoot().getChildFile ("bandsplit/bandsplit_lead_rhythm.ckpt");
    if (bandsplit.existsAsFile())
    {
        args.add ("--bandsplit-checkpoint");
        args.add (bandsplit.getFullPathName());
    }

    return args;
}
