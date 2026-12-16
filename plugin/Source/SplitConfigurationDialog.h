#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include "Theme.h"

struct SplitConfiguration
{
    juce::File inputFile;
    juce::File outputDirectory;
    juce::String preset { "ultra-clean" };
    juce::String modelPreset { "default" };
    juce::String processMode { "stems-only" };
    juce::String guitarSplitter { "local" };
    juce::String outputFormat { "mp3" };
    bool cloudConsent = false;
    int mp3BitrateKbps = 192;
};

class SplitConfigurationDialog final : public juce::Component
{
public:
    explicit SplitConfigurationDialog (SplitConfiguration initialConfiguration);
    ~SplitConfigurationDialog() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    std::function<void(SplitConfiguration)> onStart;
    std::function<void()> onCancel;

private:
    void refreshButtonStates();
    void refreshPathLabels();
    void updateStartButtonLabel();
    void chooseInputFile();
    void chooseOutputDirectory();
    void closeDialog (int resultCode);

    Theme::StudioLookAndFeel lookAndFeel;
    SplitConfiguration configuration;

    juce::Label titleLabel;
    juce::Label subtitleLabel;
    juce::Label sourceSectionLabel;
    juce::Label presetSectionLabel;
    juce::Label workflowSectionLabel;
    juce::Label outputSectionLabel;
    juce::TextEditor inputPathEditor;
    juce::TextEditor outputPathEditor;
    juce::TextButton chooseSongButton { "Choose Song" };
    juce::TextButton chooseFolderButton { "Export Folder" };
    juce::TextButton ultraButton { "Ultra Clean" };
    juce::TextButton balancedButton { "Balanced" };
    juce::TextButton fasterButton { "Faster" };
    juce::TextButton stemsOnlyButton { "6 Stems Only" };
    juce::TextButton melGuitarButton { "Mel Guitar + Lead/Rhythm" };
    juce::TextButton fullSplitButton { "6 Stems + Lead/Rhythm" };
    juce::TextButton cloudButton;
    juce::ToggleButton consent;
    juce::Label workflowHint;
    juce::ComboBox outputFormatBox;
    juce::ComboBox mp3BitrateBox;
    juce::TextButton startButton { "Start" };
    juce::TextButton cancelButton { "Cancel" };

    std::unique_ptr<juce::FileChooser> inputChooser;
    std::unique_ptr<juce::FileChooser> outputChooser;
    bool outputDirectoryManuallyChosen = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SplitConfigurationDialog)
};
