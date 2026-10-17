#pragma once

#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include <optional>
#include <set>
#include <atomic>
#include <deque>
#include <memory>

#include "PluginProcessor.h"
#include "Icons.h"
#include "MetronomeAudioSource.h"
#include "RealtimeTimeStretchAudioSource.h"
#include "SplitConfigurationDialog.h"
#include "StemLaneView.h"
#include "Theme.h"
#include "TrackDatabase.h"
#include "UrlImportDialog.h"
#include "WaveformOverview.h"

#include <BinaryData.h>

#if JucePlugin_Build_Standalone
 #include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#endif

class SmoothListBox final : public juce::ListBox
{
public:
    explicit SmoothListBox (const juce::String& componentName = {});

    void setMacLikeScrollTuning (int verticalStepPixels,
                                 float smoothPixelsPerUnit = 180.0f,
                                 float animationResponseSeconds = 0.045f);
    bool isScrollInFlight (juce::uint32 gracePeriodMs = 140) const noexcept;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    void animateFrame (double timestampSeconds);
    bool handleSmoothWheel (const juce::MouseEvent&, const juce::MouseWheelDetails&);
    int getMaximumScrollY() const;
    void applyAnimatedPosition (float yPixels);

    float targetViewY = 0.0f;
    int verticalStepPixels = 18;
    float smoothPixelsPerUnit = 180.0f;
    float animationResponseSeconds = 0.045f;
    float animatedViewY = 0.0f;
    double lastFrameTimestampSeconds = 0.0;
    juce::uint32 lastInteractionMs = 0;
    bool animationActive = false;
    juce::VBlankAttachment vBlankAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SmoothListBox)
};

class SmoothViewport final : public juce::Viewport
{
public:
    explicit SmoothViewport (const juce::String& componentName = {});

    void setMacLikeScrollTuning (int verticalStepPixels,
                                 int horizontalStepPixels = 20,
                                 float smoothPixelsPerUnit = 180.0f,
                                 float animationResponseSeconds = 0.043f);
    bool isScrollInFlight (juce::uint32 gracePeriodMs = 140) const noexcept;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    void animateFrame (double timestampSeconds);
    bool handleSmoothWheel (const juce::MouseEvent&, const juce::MouseWheelDetails&);
    int getMaximumScrollY() const;
    void applyAnimatedPosition (float yPixels);

    float targetViewY = 0.0f;
    int horizontalStepPixels = 20;
    int verticalStepPixels = 16;
    float smoothPixelsPerUnit = 180.0f;
    float animationResponseSeconds = 0.043f;
    float animatedViewY = 0.0f;
    double lastFrameTimestampSeconds = 0.0;
    juce::uint32 lastInteractionMs = 0;
    bool animationActive = false;
    juce::VBlankAttachment vBlankAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SmoothViewport)
};

class SearchHeader final : public juce::Component
{
public:
    SearchHeader();

    void paint (juce::Graphics&) override;
    void resized() override;

    void clear();
    juce::String getText() const;
    juce::TextEditor& getEditor() noexcept;

    std::function<void(const juce::String&)> onSearchTextChanged;

private:
    juce::TextEditor searchEditor;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SearchHeader)
};

class GuitarStemSplitAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                                  public juce::FileDragAndDropTarget,
                                                  private juce::ListBoxModel,
                                                  private juce::Timer,
                                                  private BackendBridge::Listener
{
public:
    explicit GuitarStemSplitAudioProcessorEditor (GuitarStemSplitAudioProcessor&);
    ~GuitarStemSplitAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void parentHierarchyChanged() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray& files, int x, int y) override;
    void fileDragExit (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

private:
    struct StemTrackState
    {
        juce::String stemName;
        juce::File file;
        juce::File playbackFile;
        bool soloed = false;
        bool muted = false;
        double volume = 1.0;
        std::unique_ptr<juce::AudioFormatReaderSource> readerSource;
        std::unique_ptr<juce::AudioTransportSource> transport;
    };

    enum class EditorTab
    {
        separation,
        history,
        settings,
    };

    void timerCallback() override;
    int getNumRows() override;
    void paintListBoxItem (int rowNumber, juce::Graphics&, int width, int height, bool rowIsSelected) override;
    juce::Component* refreshComponentForRow (int rowNumber, bool isRowSelected, juce::Component* existingComponentToUpdate) override;
    void selectedRowsChanged (int lastRowSelected) override;
    void backendStatusChanged (const BackendBridge::Status& newStatus) override;
    void refreshUi();
    void refreshTrackLibrary (bool force = false);
    void refreshHistory (bool force = false);
    void refreshMvsepAccountInfo();
    void launchInputChooser();
    void launchOutputChooser();
    void showSplitConfigurationDialog();
    void startSplitFromConfiguration (const SplitConfiguration& configuration);
    void deleteTrackEntry (const juce::String& trackId);
    void deleteSelectedTrackEntry();
    void rebuildVisibleTrackList();
    void updateFilter (const juce::String& searchText);
    bool tryResolvePendingTrackFromHistory();
    void restoreTrackSelection();
    void loadTrackPreview (const TrackMetadata& track);
    void clearTrackPreview();
    static juce::String buildTrackKeyLabel (const TrackMetadata& track);
    static juce::String buildTrackBpmLabel (const TrackMetadata& track);
    void setPresetButtonState();
    void setWorkflowButtonState();
    void updateStatusText (const BackendBridge::Status& status);
    void updateHistoryDetail();
    juce::File historyFile() const;
    juce::var* selectedHistoryEntry();
    juce::String currentWorkflowLabel() const;
    void setActiveTab (EditorTab tab);
    void refreshTabState();
    void refreshVisibleSections();
    void refreshRunButtonAppearance();
    void refreshSettingsSummary();
    void refreshPreviewState();
    void refreshTransportButtons();
    void refreshSpeedButtons();
    void refreshTransposeBox();
    void refreshMetronomeControls();
    void applyTempoEditors();
    void refreshTempoEditors();
    void applyBeatGridToWaveform();
    static std::vector<int> parseBeatGroupPattern (const juce::String& text);
    static juce::String formatBeatGroupPattern (const std::vector<int>& groups);
    void localiseStaticUi();
    void showUrlImportDialog();
    void startUrlImport (const juce::StringArray& urls,
                         const juce::String& format,
                         const juce::String& cookiesFromBrowser);
    void runUrlImportDownloads (const juce::StringArray& urls,
                                const juce::String& format,
                                const juce::String& cookiesFromBrowser);
    void finishUrlImport (const juce::StringArray& downloaded,
                          const juce::StringArray& failures,
                          bool cancelled);
    void searchTracksAsync (const juce::String& query,
                            const juce::String& source,
                            std::function<void(const juce::Array<juce::var>& results)> onResults,
                            std::function<void(const juce::String& error)> onError);
    void startPreviewPlayback();
    void beginCountIn();
    void finishCountInAndPlay();
    void syncMetronomeToPlaybackState();
    void applyWorkspaceStateForActiveTrack();
    // Saves workspace state; async by default (background thread), synchronous
    // for shutdown so the final snapshot is guaranteed to land.
    bool saveWorkspaceStateNow (bool synchronous = false);
    juce::String runWorkspaceStateCommand (const juce::StringArray& args,
                                           juce::String& stdOut,
                                           juce::String& stdErr);
    juce::String translateBackendMessage (const juce::String& message) const;
    void refreshStemLanes();
    void updateStemLanePlayheads();
    void refreshStemSelectionVisuals();
    void configureStandaloneWindow();
    void loadStemLanesFromManifest (const juce::File& manifestFile);
    void importAudioFile (const juce::File& file);
    bool loadStandalonePreviewFile (const juce::File& file);
    bool configureStemPlaybackFile (StemTrackState& state, const juce::File& file);
    void clearStandalonePreviewFile();
    void handleStemLaneSelectionRequest (int laneIndex, juce::ModifierKeys modifiers);
    std::vector<int> getGroupedStemLaneIndices (int triggerLaneIndex) const;
    void applyGroupedStemSoloState (int triggerLaneIndex, bool shouldSolo);
    void applyGroupedStemMuteState (int triggerLaneIndex, bool shouldMute);
    void beginGroupedStemDrag (int triggerLaneIndex);
    bool shouldMonitorStems() const;
    bool isAnyPreviewRunning() const;
    bool shouldIncludeStemInMonitor (const StemTrackState& state, bool anySolo) const;
    double getSynchronizedTimelinePositionSeconds() const;
    juce::AudioSource* getDesiredPreviewAudioSource();
    void requestPitchPreservedPreviewRate (double rate);
    void applyPitchPreservedPreviewRate (double rate,
                                         juce::File previewPlaybackFile,
                                         std::vector<juce::File> stemPlaybackFiles,
                                         double timelinePositionSeconds,
                                         bool resumePlayback);
    bool isStandalonePreviewBypassed() const;
    void applyStandalonePreviewGain();
    std::vector<size_t> collectPitchPreservedStemIndicesForCurrentMonitorSelection() const;
    bool currentMonitorSelectionNeedsPitchPreservedStems (double rate) const;
    void rebuildStemMonitorInputs();
    void syncMonitoringSourceToTrackState();
    void startStemMonitoring();
    void stopStemMonitoring();
    void setAllPreviewPositions (double seconds);
    double getCurrentPreviewPositionSeconds() const;
    double getCurrentPreviewLengthSeconds() const;
    void attachPreviewAudioCallbackIfNeeded();
    void detachPreviewAudioCallbackIfNeeded();
    void ensureStandaloneAudioDeviceReady();
    void openStandaloneAudioSettings();
    void updateRunningTelemetry (const BackendBridge::Status& status);
    juce::String buildRunningSummary (const BackendBridge::Status& status) const;
    static juce::String formatElapsedLabel (double elapsedSeconds);

    GuitarStemSplitAudioProcessor& audioProcessor;
    Theme::StudioLookAndFeel lookAndFeel;

    juce::Label titleLabel;
    juce::Label subtitleLabel;
    juce::Label leftPanelTitleLabel;
    juce::Label centerPanelTitleLabel;
    juce::Label rightPanelTitleLabel;
    juce::Label inputPathLabel;
    juce::Label outputPathLabel;
    juce::Label waveformMetaLabel;
    juce::Label waveformHintLabel;
    juce::Label stemsTitleLabel;
    juce::Label stemsHintLabel;
    juce::Label statusLabel;
    juce::Label stepsLabel;
    juce::Label manifestLabel;
    juce::Label monitorLabel;
    juce::Label mvsepInfoLabel;
    juce::Label settingsPathLabel;
    juce::Label settingsAudioLabel;
    juce::Label settingsHintLabel;
    juce::Label summaryTitleLabel;
    juce::Label errorTitleLabel;
    juce::Label historyDetailLabel;
    juce::Label resultDetailLabel;
    juce::Label errorDetailLabel;
    juce::Label transportStatusLabel;
    juce::Label transportTimeLabel;
    juce::Label playbackSpeedLabel;
    juce::Label transposeLabel;
    juce::Label bpmLabel;
    juce::Label beatOffsetLabel;
    juce::Label beatGroupLabel;
    juce::Label masterVolumeLabel;
    juce::Label emptyTrackStateLabel;

    juce::TextButton separationTabButton { "Separation" };
    juce::TextButton historyTabButton { "History" };
    juce::TextButton settingsTabButton { "Settings" };
    juce::TextButton addSongButton { "+ Add Song To Split" };
    juce::TextButton importLinkButton { "Import Link" };
    juce::TextButton chooseInputButton { "Choose Song" };
    juce::TextButton chooseOutputButton { "Export Folder" };
    juce::TextButton runButton { "Split To 6 Stems + Lead/Rhythm" };
    juce::TextButton cancelButton { "Cancel" };
    juce::TextButton openOutputButton { "Reveal Exports" };
    juce::TextButton openLogButton { "Open Log" };
    juce::TextButton openHistoryOutputButton { "History Output" };
    juce::TextButton openHistoryLogButton { "History Log" };
    juce::TextButton openHistoryManifestButton { "History Manifest" };
    juce::TextButton refreshMvsepButton { "Refresh MVSep" };
    juce::TextButton ultraButton { "Ultra Clean" };
    juce::TextButton balancedButton { "Balanced" };
    juce::TextButton fasterButton { "Faster" };
    juce::TextButton localButton { "6 Stems Only" };
    juce::TextButton mvsepButton { "6 Stems + Lead/Rhythm" };
    juce::TextButton speed35Button { "35%" };
    juce::TextButton speed50Button { "50%" };
    juce::TextButton speed75Button { "75%" };
    juce::TextButton speed85Button { "85%" };
    juce::TextButton speed100Button { "100%" };
    juce::TextButton audioSettingsButton { "Audio Settings" };
    Icons::IconButton previewPlayButton { "PreviewPlay", BinaryData::icon_play_svg, BinaryData::icon_play_svgSize };
    Icons::IconButton previewStopButton { "PreviewStop", BinaryData::icon_stop_svg, BinaryData::icon_stop_svgSize };
    Icons::IconButton previewLoopButton { "PreviewLoop", BinaryData::icon_loop_svg, BinaryData::icon_loop_svgSize };
    Icons::IconButton previewReturnButton { "PreviewReturn", BinaryData::icon_return_svg, BinaryData::icon_return_svgSize };
    juce::ComboBox outputFormatBox;
    juce::ComboBox mp3BitrateBox;
    juce::ComboBox transposeBox;
    juce::TextEditor bpmEditor;
    juce::TextEditor beatOffsetEditor;
    juce::TextEditor beatGroupEditor;
    juce::ComboBox beatGroupPresetBox;
    juce::TextButton bpmTapButton { "Tap" };
    juce::ComboBox processModeBox;
    juce::ComboBox historyBox;

    juce::Slider clickVolumeSlider;
    juce::ToggleButton bypassToggle { "Audio pass-through bypass" };
    juce::ToggleButton metronomeToggle { "Click" };
    juce::ToggleButton countInToggle { "Count-in" };
    juce::ToggleButton keepIntermediateToggle { "Keep intermediate files" };
    juce::ToggleButton writeManifestToggle { "Write manifest.json" };
    juce::ToggleButton exportDebugToggle { "Export debug mid/side files" };
    juce::Slider outputGainSlider;
    juce::ProgressBar progressBar;
    SearchHeader searchHeader;
    SmoothListBox trackListBox { "trackListBox" };
    SmoothViewport stemsViewport { "stemsViewport" };
    juce::Component stemsViewportContent;

    std::unique_ptr<juce::FileChooser> inputChooser;
    std::unique_ptr<juce::FileChooser> outputChooser;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> gainAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAttachment;
    WaveformOverview originalWaveformView;
    juce::OwnedArray<StemLaneView> stemLanes;
    std::vector<StemTrackState> stemTrackStates;
    juce::AudioFormatManager previewFormatManager;
    std::unique_ptr<juce::AudioFormatReaderSource> previewReaderSource;
    juce::AudioTransportSource previewTransport;
    juce::TimeSliceThread previewReadThread { "GSS Editor Preview Disk Reader" };
    juce::MixerAudioSource stemsMixer;
    RealtimeTimeStretchAudioSource realtimeStretchSource;
    MetronomeAudioSource metronomeSource;
    juce::MixerAudioSource clickMixer;
    juce::AudioSourcePlayer previewPlayer;
    TrackDatabase trackDatabase;
    std::vector<TrackMetadata> fullTrackItems;
    std::vector<TrackMetadata> displayTrackItems;
    std::optional<TrackMetadata> pendingTrack;
    std::optional<TrackMetadata> activeTrackMetadata;

    double progressValue = 0.0;
    BackendBridge::Status cachedStatus;
    juce::Array<juce::var> historyEntries;
    juce::String mvsepInfoText { "MVSep: not checked yet" };
    juce::Time historyLastModified;
    juce::uint32 lastTrackLibraryPollMs = 0;
    juce::uint32 lastSlowUiRefreshMs = 0;
    bool standaloneWindowConfigured = false;
    bool transportButtonsInitialized = false;
    bool lastTransportLoaded = false;
    bool lastTransportBusy = false;
    bool lastTransportLoopAvailable = false;
    bool lastTransportLoopEnabled = false;
    bool lastTransportPlaying = false;
    double lastStyledSpeedRate = -1.0;
    bool lastSpeedBusy = false;
    juce::uint32 lastHistoryPollMs = 0;
    juce::uint32 delayedTrackRefreshAtMs = 0;
    juce::Time runStartedAt;
    juce::String activeRuntimeDevice;
    bool observedRunInProgress = false;
    bool dragActive = false;
    bool loopEnabled = false;
    double loopStartSeconds = 0.0;
    double loopEndSeconds = 0.0;
    bool previewAudioCallbackAttached = false;
    bool stemsMonitoringActive = false;
    bool previewPlaybackActive = false;
    bool lastPreviewBypassed = false;
    bool metronomeEnabled = false;
    bool countInEnabled = false;
    double activeMetronomeBpm = 0.0;
    double activeBeatOffsetSeconds = 0.0;
    double activeClickVolume = 1.0;
    std::vector<int> activeBeatGroups { 4 };
    std::deque<juce::uint32> bpmTapTimestamps;
    juce::uint32 countInEndAtMs = 0;
    bool countInPending = false;
    bool workspaceDirty = false;
    juce::uint32 lastWorkspaceSaveAtMs = 0;
    bool urlImportInProgress = false;
    std::shared_ptr<std::atomic<bool>> urlImportCancelToken;
    double selectedPlaybackRate = 1.0;
    double requestedPlaybackRate = 1.0;
    int selectedTransposeSemiTones = 0;
    bool previewStretchBusy = false;
    double masterTimelineSeconds = 0.0;
    double masterTimelineAnchorSeconds = 0.0;
    double masterTimelineAnchorTimestampMs = 0.0;
    EditorTab activeTab = EditorTab::separation;
    int currentTimerHz = 60;
    juce::File lastPreviewFile;
    juce::File loadedManifestFile;
    juce::Time loadedManifestModified;
    juce::String preferredTrackFilePath;
    juce::String preferredTrackOutputDirectory;
    juce::String trackSearchText;
    juce::String selectedTrackId;
    std::set<int> selectedStemLaneIndices;
    int stemSelectionAnchorIndex = -1;

    juce::Rectangle<int> headerBounds;
    juce::Rectangle<int> tabBarBounds;
    juce::Rectangle<int> sourcePanelBounds;
    juce::Rectangle<int> statusPanelBounds;
    juce::Rectangle<int> actionPanelBounds;
    juce::Rectangle<int> waveformBounds;
    juce::Rectangle<int> stemsBounds;
    juce::Rectangle<int> progressCardBounds;
    juce::Rectangle<int> transportCardBounds;
    juce::Rectangle<int> masterVolumeCardBounds;
    juce::Rectangle<int> summaryCardBounds;
    juce::Rectangle<int> errorCardBounds;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuitarStemSplitAudioProcessorEditor)
};
