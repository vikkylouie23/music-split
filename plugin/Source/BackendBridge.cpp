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
                               juce::CriticalSection& sharedLock,
                               juce::String& sharedBuffer)
        : juce::Thread ("GSS Backend Output Reader"),
          process (processToRead),
          bufferLock (sharedLock),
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
                buffer += juce::String::fromUTF8 (chunk, bytesRead);
            }
        }
    }

private:
    juce::ChildProcess& process;
    juce::CriticalSection& bufferLock;
    juce::String& buffer;
};

} // namespace

BackendBridge::BackendBridge() : juce::Thread ("GSS job monitor") {}

BackendBridge::~BackendBridge()
{
    stopTimer();
    signalThreadShouldExit();
    notify();
    waitForThreadToExit (-1);
    shutdownDaemon();
}

namespace
{
constexpr int daemonStartupTimeoutMs = 45'000;

// Minimal JSON HTTP helper: a non-empty body makes the request a POST.
bool daemonJsonRequest (const juce::String& token,
                        const juce::String& url,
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
            .withExtraHeaders ("Content-Type: application/json\r\nX-GSS-Token: " + token)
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
    if (isThreadRunning() || getStatus().running || ! request.inputFile.existsAsFile()
        || ! request.outputDirectory.isDirectory() || ! resolveBackendPythonRoot().isDirectory())
        return false;

    currentRequest = request;
    if (currentRequest.jobId.isEmpty())
        currentRequest.jobId = juce::Uuid().toString();
    cancelRequested = false;
    initialiseStatusFor (currentRequest);
    publishStatus();
    if (! startThread())
    {
        fail ("Could not start the job monitor.");
        return false;
    }
    startTimer (statusPollMs);
    return true;
}

void BackendBridge::cancel()
{
    cancelRequested = true;
    notify();
}

void BackendBridge::fail (const juce::String& reason)
{
    status.phase = cancelRequested ? "cancelled" : "error";
    status.error = status.message = reason;
    status.running = false;
    status.failed = status.finished = true;
    appendToSessionLog (reason);
    publishStatus();
}

void BackendBridge::run()
{
    // Only startup failures are safe to retry with a different backend.
    if (juce::SystemStats::getEnvironmentVariable ("GSS_DISABLE_DAEMON", {}) != "1")
    {
        if (daemonProcess == nullptr || ! daemonProcess->isRunning())
        {
            daemonPort = resolveDaemonPort();
            startDaemonProcess();
        }
        const auto started = juce::Time::getMillisecondCounter();
        while (daemonProcess != nullptr && daemonProcess->isRunning()
               && juce::Time::getMillisecondCounter() - started < daemonStartupTimeoutMs)
        {
            if (cancelRequested || threadShouldExit())
                return fail ("Separation cancelled.");
            if (daemonHealthCheck (600))
            {
                if (cancelRequested || threadShouldExit())
                    return fail ("Separation cancelled.");
                if (! submitDaemonJob (currentRequest))
                    appendToSessionLog ("Submission uncertain. Checking the original job ID.");
                return pollDaemonJob();
            }
            wait (statusPollMs);
        }
        shutdownDaemon();
    }
    if (cancelRequested || threadShouldExit())
        return fail ("Separation cancelled.");

    startDirectProcess (currentRequest);
    if (childProcess != nullptr && status.running)
    {
        bool marked = false;
        while (childProcess->isRunning())
        {
            if (cancelRequested && ! marked)
                marked = juce::File (status.statusFile.getFullPathName() + ".cancel").replaceWithText ("cancel");
            drainPendingProcessOutput();
            updateFromStatusFile();
            if (threadShouldExit() || juce::Time::getMillisecondCounter() - lastActivityMs > backendStallTimeoutMs)
            {
                terminateChildProcess();
                fail ("Backend stopped responding.");
                break;
            }
            wait (statusPollMs);
        }
        if (childProcess != nullptr)
        {
            outputReader->waitForThreadToExit (1000);
            drainPendingProcessOutput();
            stopOutputReader();
            updateFromStatusFile();
            childProcess.reset();
            if (! status.finished)
                fail ("Backend exited without a result. Check the log.");
        }
    }
    childProcess.reset();
    cleanupTempJobDir();
    publishStatus();
}

void BackendBridge::initialiseStatusFor (const Request& request)
{
    status = {};
    status.jobId = request.jobId;
    status.phase = "launch";
    status.message = "Launching offline separation backend";
    status.running = true;
    status.finished = false;
    status.failed = false;
    status.progress = 0.01;
    status.inputFile = request.inputFile;
    status.outputDirectory = request.outputDirectory;
    if (tempJobDir != juce::File())
        status.statusFile = tempJobDir.getChildFile ("status.json");
    status.manifestFile = request.outputDirectory.getChildFile ("manifest.json");
    status.logFile = request.outputDirectory.getChildFile ("guitar_stem_split.log");
    status.resultSummary = {};
    status.updatedAt = juce::Time::getCurrentTime().toMilliseconds() / 1000.0;
    lastObservedStatusUpdate = 0.0;
    lastActivityMs = juce::Time::getMillisecondCounter();
    logDirectoryEnsured = false;
}

void BackendBridge::startDirectProcess (const Request& request)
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
}

int BackendBridge::resolveDaemonPort() const
{
    const auto forced = juce::SystemStats::getEnvironmentVariable ("GSS_DAEMON_PORT", {}).trim();
    const auto parsed = forced.getIntValue();
    return parsed > 0 && parsed <= 65535 ? parsed : juce::Random::getSystemRandom().nextInt ({ 49152, 65536 });
}

bool BackendBridge::daemonHealthCheck (int timeoutMs) const
{
    juce::var parsed;
    auto statusCode = 0;
    if (! daemonJsonRequest (token, "http://127.0.0.1:" + juce::String (daemonPort) + "/health",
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
    args.add ("PYTHONDONTWRITEBYTECODE=1");
    args.add ("PYTHONPATH=" + pythonPathEntries.joinIntoString (":"));
    args.add ("TORCH_HOME=" + resolveModelsRoot().getChildFile ("demucs/torch-cache").getFullPathName());
    args.add ("GSS_DAEMON_TOKEN=" + token);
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
    if (! daemonProcess->start (args, 0))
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

    payload->setProperty ("job_id", request.jobId);
    juce::var parsed;
    auto statusCode = 0;
    const auto submitted = daemonJsonRequest (token,
        "http://127.0.0.1:" + juce::String (daemonPort) + "/jobs",
        juce::JSON::toString (juce::var (payload), false), 3000, parsed, statusCode);
    if (! submitted)
    {
        appendToSessionLog ("Daemon POST /jobs failed with HTTP " + juce::String (statusCode) + ".");
        return false;
    }

    auto* object = parsed.getDynamicObject();
    const auto jobId = object != nullptr ? object->getProperty ("id").toString() : juce::String();
    return jobId == request.jobId;
}

void BackendBridge::pollDaemonJob()
{
    const auto url = "http://127.0.0.1:" + juce::String (daemonPort) + "/jobs/" + status.jobId;
    auto lastContact = juce::Time::getMillisecondCounter();
    bool sentCancel = false;
    while (! threadShouldExit() && daemonProcess->isRunning())
    {
        juce::var parsed;
        int code = 0;
        if (cancelRequested && ! sentCancel)
            sentCancel = daemonJsonRequest (token, url + "/cancel", "{}", 1000, parsed, code);
        if (daemonJsonRequest (token, url, {}, 2000, parsed, code))
        {
            if (auto* obj = parsed.getDynamicObject(); obj != nullptr && obj->getProperty ("id").toString() == status.jobId)
            {
                lastContact = juce::Time::getMillisecondCounter();
                readSnapshot (*obj, true);
                publishStatus();
                if (status.finished)
                    return;
            }
        }
        const auto now = juce::Time::getMillisecondCounter();
        if (now - lastContact > 30000 || now - lastActivityMs > backendStallTimeoutMs)
            break;
        wait (statusPollMs);
    }
    shutdownDaemon();
    fail ("Lost contact with the separation daemon. Check history before retrying.");
}

void BackendBridge::shutdownDaemon()
{
    if (daemonProcess != nullptr)
    {
        if (daemonProcess->isRunning())
            daemonProcess->kill();
        daemonProcess->waitForProcessToFinish (2000);
        daemonProcess.reset();
    }
}

BackendBridge::Status BackendBridge::getStatus() const
{
    const juce::ScopedLock scopedLock (lock);
    return published;
}

void BackendBridge::addListener (Listener* listener) { listeners.add (listener); }
void BackendBridge::removeListener (Listener* listener) { listeners.remove (listener); }

void BackendBridge::timerCallback()
{
    const auto snapshot = getStatus();
    if (snapshot.finished)
    {
        if (isThreadRunning())
            return;
        stopTimer();
    }
    listeners.call ([&] (Listener& l) { l.backendStatusChanged (snapshot); });
}

void BackendBridge::publishStatus()
{
    const juce::ScopedLock scopedLock (lock);
    published = status;
}

void BackendBridge::updateFromStatusFile()
{
    const auto parsed = juce::JSON::parse (status.statusFile);
    if (auto* object = parsed.getDynamicObject())
    {
        readSnapshot (*object, false);
        if (! status.finished)
            publishStatus();
    }
}

void BackendBridge::readSnapshot (const juce::DynamicObject& obj, bool daemon)
{
    const auto value = [&] (const char* key) { return obj.getProperty (key).toString(); };
    const auto state = value ("state");
    status.phase = value ("phase");
    status.message = value ("message");
    status.error = value ("error");
    status.provider = value ("provider");
    status.warning = value ("warning");
    status.resultSummary = value ("summary");
    status.progress = (double) obj.getProperty ("progress");
    status.updatedAt = (double) obj.getProperty ("updated_at");
    status.finished = daemon ? (state == "done" || state == "failed" || state == "cancelled")
                             : (bool) obj.getProperty ("finished");
    status.failed = daemon ? (state == "failed" || state == "cancelled") : (bool) obj.getProperty ("failed");
    if (state == "cancelled" || status.phase == "cancelled")
    {
        status.phase = "cancelled";
        status.failed = true;
    }
    status.running = ! status.finished;
    if (value ("manifest_file").isNotEmpty())
        status.manifestFile = juce::File (value ("manifest_file"));
    if (value ("output_dir").isNotEmpty())
        status.outputDirectory = juce::File (value ("output_dir"));
    if (value ("log_file").isNotEmpty())
        status.logFile = juce::File (value ("log_file"));
    if (std::abs (status.updatedAt - lastObservedStatusUpdate) > 0.000001)
    {
        lastObservedStatusUpdate = status.updatedAt;
        lastActivityMs = juce::Time::getMillisecondCounter();
    }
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

juce::File BackendBridge::resolvePluginResourcesDirectory()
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
    args.add ("PYTHONDONTWRITEBYTECODE=1");
    args.add ("PYTHONPATH=" + pythonPathEntries.joinIntoString (":"));
    args.add ("TORCH_HOME=" + resolveModelsRoot().getChildFile ("demucs/torch-cache").getFullPathName());
    args.add (resolvePythonExecutable().getFullPathName());
    args.add ("-m");
    args.add ("guitar_stem_split");
    args.add ("separate");
    args.add ("--job-id");
    args.add (request.jobId);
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

    return args;
}
