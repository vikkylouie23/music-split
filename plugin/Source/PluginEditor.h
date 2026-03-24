#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include "PluginProcessor.h"

class GuitarStemSplitAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                                  private juce::Timer,
                                                  private BackendBridge::Listener
{
public:
    explicit GuitarStemSplitAudioProcessorEditor (GuitarStemSplitAudioProcessor&);
    ~GuitarStemSplitAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void backendStatusChanged (const BackendBridge::Status& newStatus) override;
    void refreshUi();
    void refreshHistory();
    void refreshMvsepAccountInfo();
    void launchInputChooser();
    void launchOutputChooser();
    void setPresetButtonState();
    void setWorkflowButtonState();
    void updateStatusText (const BackendBridge::Status& status);
    void updateHistoryDetail();
    juce::File historyFile() const;
    juce::var* selectedHistoryEntry();
    juce::String currentWorkflowLabel() const;
    void updateRunningTelemetry (const BackendBridge::Status& status);
    juce::String buildRunningSummary (const BackendBridge::Status& status) const;
    static juce::String formatElapsedLabel (double elapsedSeconds);

    GuitarStemSplitAudioProcessor& audioProcessor;

    juce::Label titleLabel;
    juce::Label subtitleLabel;
    juce::Label inputPathLabel;
    juce::Label outputPathLabel;
    juce::Label statusLabel;
    juce::Label stepsLabel;
    juce::Label manifestLabel;
    juce::Label monitorLabel;
    juce::Label mvsepInfoLabel;
    juce::Label summaryTitleLabel;
    juce::Label errorTitleLabel;
    juce::Label historyDetailLabel;
    juce::Label resultDetailLabel;
    juce::Label errorDetailLabel;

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
    juce::ComboBox outputFormatBox;
    juce::ComboBox mp3BitrateBox;
    juce::ComboBox processModeBox;
    juce::ComboBox historyBox;

    juce::ToggleButton bypassToggle { "Audio pass-through bypass" };
    juce::ToggleButton keepIntermediateToggle { "Keep intermediate files" };
    juce::ToggleButton writeManifestToggle { "Write manifest.json" };
    juce::ToggleButton exportDebugToggle { "Export debug mid/side files" };
    juce::Slider outputGainSlider;
    juce::ProgressBar progressBar;

    std::unique_ptr<juce::FileChooser> inputChooser;
    std::unique_ptr<juce::FileChooser> outputChooser;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> gainAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAttachment;

    double progressValue = 0.0;
    BackendBridge::Status cachedStatus;
    juce::Array<juce::var> historyEntries;
    juce::String mvsepInfoText { "MVSep: not checked yet" };
    juce::Time historyLastModified;
    juce::Time runStartedAt;
    juce::String activeRuntimeDevice;
    bool observedRunInProgress = false;

    juce::Rectangle<int> headerBounds;
    juce::Rectangle<int> sourcePanelBounds;
    juce::Rectangle<int> statusPanelBounds;
    juce::Rectangle<int> actionPanelBounds;
    juce::Rectangle<int> summaryCardBounds;
    juce::Rectangle<int> errorCardBounds;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuitarStemSplitAudioProcessorEditor)
};
