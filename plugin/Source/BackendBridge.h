#pragma once

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>

#include <optional>

class BackendBridge : private juce::Timer
{
public:
    struct Request
    {
        juce::File inputFile;
        juce::File outputDirectory;
        juce::String preset { "ultra-clean" };
        juce::String modelPreset { "default" };
        juce::String device { "auto" };
        juce::String outputFormat { "mp3" };
        juce::String guitarSplitter { "local" };
        juce::String processMode { "full" };
        int mp3BitrateKbps = 192;
        bool keepIntermediate = false;
        bool writeManifest = true;
        bool exportMidSideDebug = false;
    };

    struct Status
    {
        juce::String phase { "idle" };
        juce::String message { "Choose a song file, then run the offline split." };
        juce::String error;
        juce::File inputFile;
        juce::File outputDirectory;
        juce::File statusFile;
        juce::File manifestFile;
        juce::File logFile;
        juce::String resultSummary;
        double updatedAt = 0.0;
        double progress = 0.0;
        bool running = false;
        bool finished = false;
        bool failed = false;
    };

    class Listener
    {
    public:
        virtual ~Listener() = default;
        virtual void backendStatusChanged (const Status& newStatus) = 0;
    };

    BackendBridge();
    ~BackendBridge() override;

    bool start (const Request& request);
    void cancel();

    Status getStatus() const;
    void addListener (Listener* listener);
    void removeListener (Listener* listener);

    // Returns lib/pythonX.Y/site-packages under the given runtime lib dir.
    static juce::File findSitePackagesUnder (const juce::File& libRoot);

private:
    void timerCallback() override;
    void publishStatus();
    void updateFromStatusFile();
    void appendToSessionLog (const juce::String& message);
    void drainPendingProcessOutput();
    void stopOutputReader();
    void terminateChildProcess();
    void cleanupTempJobDir();
    juce::File resolvePluginResourcesDirectory() const;
    juce::File resolveBackendPythonRoot() const;
    juce::File resolveModelsRoot() const;
    juce::File resolveBundledSitePackagesRoot() const;
    juce::File resolveBundledPythonExecutable() const;
    juce::File resolvePythonExecutable() const;
    juce::StringArray buildCommandLine (const Request& request, const juce::File& pythonRoot) const;

    // Daemon mode: a persistent `guitar-stem-split serve` process keeps model
    // weights loaded across jobs. Any daemon failure falls back to the classic
    // per-job child process.
    void initialiseStatusFor (const Request& request);
    void startDirectProcessLocked (const Request& request);
    int resolveDaemonPort() const;
    bool daemonHealthCheck (int timeoutMs) const;
    bool startDaemonProcess();
    bool submitDaemonJob (const Request& request);
    void pollDaemonJob();
    void requestDaemonJobCancel();
    void shutdownDaemon();
    void fallbackToDirectProcess (const Request& request);

    mutable juce::CriticalSection lock;
    std::unique_ptr<juce::ChildProcess> childProcess;
    // Child stdout/stderr are drained by a dedicated reader thread because the
    // POSIX pipe read blocks; without draining, a chatty child deadlocks on a
    // full 64 KB pipe buffer.
    std::unique_ptr<juce::Thread> outputReader;
    juce::CriticalSection outputLock;
    juce::String pendingProcessOutput;
    juce::ListenerList<Listener> listeners;
    Status status;
    juce::File tempJobDir;
    double lastObservedStatusUpdate = 0.0;
    juce::uint32 lastActivityMs = 0;
    bool logDirectoryEnsured = false;

    std::unique_ptr<juce::ChildProcess> daemonProcess;
    std::optional<Request> pendingDaemonRequest;
    juce::String daemonJobId;
    int daemonPort = 0;
    bool daemonStarting = false;
    juce::uint32 daemonStartAttemptMs = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BackendBridge)
};
