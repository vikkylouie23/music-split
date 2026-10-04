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
        return false;
    }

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
        return false;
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
        return false;
    }

    outputReader = std::make_unique<ProcessOutputReaderThread> (*childProcess, outputLock, pendingProcessOutput);
    outputReader->startThread();

    publishStatus();
    startTimer (statusPollMs);
    return true;
}

void BackendBridge::cancel()
{
    stopTimer();

    const juce::ScopedLock scopedLock (lock);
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
