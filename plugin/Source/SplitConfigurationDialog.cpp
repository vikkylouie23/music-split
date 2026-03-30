#include "SplitConfigurationDialog.h"

namespace
{
juce::File defaultOutputDirectoryForInput (const juce::File& inputFile)
{
    if (! inputFile.existsAsFile())
        return {};

    auto parent = inputFile.getParentDirectory();
    if (! parent.isDirectory())
        return {};

    return parent.getChildFile (inputFile.getFileNameWithoutExtension() + " - Guitar Stem Split");
}

void styleDialogLabel (juce::Label& label, float size, juce::Colour colour, juce::Justification justification = juce::Justification::centredLeft)
{
    label.setFont (Theme::bodyFont (size));
    label.setColour (juce::Label::textColourId, colour);
    label.setJustificationType (justification);
}

void styleDialogButton (juce::TextButton& button, juce::Colour fill, juce::Colour text)
{
    button.setColour (juce::TextButton::buttonColourId, fill);
    button.setColour (juce::TextButton::buttonOnColourId, fill.brighter (0.08f));
    button.setColour (juce::TextButton::textColourOffId, text);
    button.setColour (juce::TextButton::textColourOnId, text);
}
} // namespace

SplitConfigurationDialog::SplitConfigurationDialog (SplitConfiguration initialConfiguration)
    : configuration (std::move (initialConfiguration))
{
    setLookAndFeel (&lookAndFeel);
    setOpaque (true);
    setSize (640, 600);

    if (configuration.inputFile.existsAsFile() && configuration.outputDirectory == juce::File())
        configuration.outputDirectory = defaultOutputDirectoryForInput (configuration.inputFile);

    titleLabel.setText ("Add Song to Split", juce::dontSendNotification);
    titleLabel.setFont (Theme::headlineFont (22.0f));
    titleLabel.setColour (juce::Label::textColourId, Theme::text());
    addAndMakeVisible (titleLabel);

    subtitleLabel.setText ("Configure a new separation task and add it to the track explorer.", juce::dontSendNotification);
    styleDialogLabel (subtitleLabel, 14.0f, Theme::textMuted());
    addAndMakeVisible (subtitleLabel);

    sourceSectionLabel.setText ("Source", juce::dontSendNotification);
    presetSectionLabel.setText ("Preset", juce::dontSendNotification);
    workflowSectionLabel.setText ("Split Level", juce::dontSendNotification);
    outputSectionLabel.setText ("Export", juce::dontSendNotification);
    for (auto* label : { &sourceSectionLabel, &presetSectionLabel, &workflowSectionLabel, &outputSectionLabel })
    {
        styleDialogLabel (*label, 12.0f, Theme::accentSoft());
        addAndMakeVisible (*label);
    }

    styleDialogLabel (inputPathLabel, 13.0f, Theme::text());
    styleDialogLabel (outputPathLabel, 13.0f, Theme::textMuted());
    addAndMakeVisible (inputPathLabel);
    addAndMakeVisible (outputPathLabel);

    styleDialogButton (chooseSongButton, Theme::panelAlt(), Theme::text());
    styleDialogButton (chooseFolderButton, Theme::panelAlt(), Theme::text());
    styleDialogButton (ultraButton, Theme::panelAlt(), Theme::text());
    styleDialogButton (balancedButton, Theme::panelAlt(), Theme::text());
    styleDialogButton (fasterButton, Theme::panelAlt(), Theme::text());
    styleDialogButton (stemsOnlyButton, Theme::panelAlt(), Theme::text());
    styleDialogButton (fullSplitButton, Theme::panelAlt(), Theme::text());
    styleDialogButton (startButton, Theme::accent(), juce::Colours::black);
    styleDialogButton (cancelButton, Theme::panelAlt(), Theme::text());
    stemsOnlyButton.setButtonText ("6 Stems Only");
    fullSplitButton.setButtonText ("6 Stems + Lead/Rhythm");

    for (auto* button : { &chooseSongButton, &chooseFolderButton, &ultraButton, &balancedButton, &fasterButton,
                          &stemsOnlyButton, &fullSplitButton, &startButton, &cancelButton })
        addAndMakeVisible (*button);

    outputFormatBox.addItem ("MP3", 1);
    outputFormatBox.addItem ("WAV", 2);
    outputFormatBox.addItem ("FLAC", 3);
    outputFormatBox.setSelectedId (configuration.outputFormat == "wav" ? 2 : configuration.outputFormat == "flac" ? 3 : 1);
    addAndMakeVisible (outputFormatBox);

    mp3BitrateBox.addItem ("128 kbps", 128);
    mp3BitrateBox.addItem ("192 kbps", 192);
    mp3BitrateBox.addItem ("256 kbps", 256);
    mp3BitrateBox.addItem ("320 kbps", 320);
    mp3BitrateBox.setSelectedId (configuration.mp3BitrateKbps > 0 ? configuration.mp3BitrateKbps : 192);
    addAndMakeVisible (mp3BitrateBox);

    chooseSongButton.onClick = [this] { chooseInputFile(); };
    chooseFolderButton.onClick = [this] { chooseOutputDirectory(); };

    ultraButton.onClick = [this] { configuration.preset = "ultra-clean"; refreshButtonStates(); };
    balancedButton.onClick = [this] { configuration.preset = "balanced"; refreshButtonStates(); };
    fasterButton.onClick = [this] { configuration.preset = "faster"; refreshButtonStates(); };

    stemsOnlyButton.onClick = [this]
    {
        configuration.processMode = "stems-only";
        configuration.guitarSplitter = "local";
        refreshButtonStates();
        updateStartButtonLabel();
    };

    fullSplitButton.onClick = [this]
    {
        configuration.processMode = "full";
        configuration.guitarSplitter = "mvsep";
        refreshButtonStates();
        updateStartButtonLabel();
    };

    outputFormatBox.onChange = [this]
    {
        const auto selectedId = outputFormatBox.getSelectedId();
        configuration.outputFormat = selectedId == 2 ? "wav" : selectedId == 3 ? "flac" : "mp3";
        refreshButtonStates();
    };

    mp3BitrateBox.onChange = [this]
    {
        configuration.mp3BitrateKbps = mp3BitrateBox.getSelectedId();
    };

    startButton.onClick = [this]
    {
        if (! configuration.inputFile.existsAsFile())
            return;

        if (onStart != nullptr)
            onStart (configuration);
        closeDialog (1);
    };

    cancelButton.onClick = [this]
    {
        if (onCancel != nullptr)
            onCancel();
        closeDialog (0);
    };

    refreshPathLabels();
    refreshButtonStates();
    updateStartButtonLabel();
}

SplitConfigurationDialog::~SplitConfigurationDialog()
{
    setLookAndFeel (nullptr);
}

void SplitConfigurationDialog::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xff1A1A1A));
    g.fillRoundedRectangle (bounds, 16.0f);
    g.setColour (juce::Colour (0xff333333));
    g.drawRoundedRectangle (bounds.reduced (0.5f), 16.0f, 1.0f);
}

void SplitConfigurationDialog::resized()
{
    constexpr int sidePadding = 24;
    constexpr int labelHeight = 18;
    constexpr int pathHeight = 30;
    constexpr int standardButtonHeight = 42;
    constexpr int workflowButtonHeight = 50;
    constexpr int sectionGap = 6;
    constexpr int rowGap = 8;

    auto bounds = getLocalBounds().reduced (sidePadding);
    auto footer = bounds.removeFromBottom (48);
    bounds.removeFromBottom (10);
    titleLabel.setBounds (bounds.removeFromTop (30));
    bounds.removeFromTop (6);
    subtitleLabel.setBounds (bounds.removeFromTop (22));
    bounds.removeFromTop (12);

    sourceSectionLabel.setBounds (bounds.removeFromTop (labelHeight));
    bounds.removeFromTop (sectionGap);

    inputPathLabel.setBounds (bounds.removeFromTop (pathHeight));
    bounds.removeFromTop (6);
    chooseSongButton.setBounds (bounds.removeFromTop (standardButtonHeight));
    bounds.removeFromTop (rowGap);

    outputPathLabel.setBounds (bounds.removeFromTop (pathHeight));
    bounds.removeFromTop (6);
    chooseFolderButton.setBounds (bounds.removeFromTop (standardButtonHeight));
    bounds.removeFromTop (14);

    presetSectionLabel.setBounds (bounds.removeFromTop (labelHeight));
    bounds.removeFromTop (sectionGap);

    auto presetRow = bounds.removeFromTop (standardButtonHeight);
    const auto presetGap = 10;
    const auto presetWidth = (presetRow.getWidth() - presetGap * 2) / 3;
    ultraButton.setBounds (presetRow.removeFromLeft (presetWidth));
    presetRow.removeFromLeft (presetGap);
    balancedButton.setBounds (presetRow.removeFromLeft (presetWidth));
    presetRow.removeFromLeft (presetGap);
    fasterButton.setBounds (presetRow);
    bounds.removeFromTop (14);

    workflowSectionLabel.setBounds (bounds.removeFromTop (labelHeight));
    bounds.removeFromTop (sectionGap);

    auto workflowRow = bounds.removeFromTop (workflowButtonHeight);
    const auto workflowGap = 12;
    const auto workflowWidth = (workflowRow.getWidth() - workflowGap) / 2;
    stemsOnlyButton.setBounds (workflowRow.removeFromLeft (workflowWidth));
    workflowRow.removeFromLeft (workflowGap);
    fullSplitButton.setBounds (workflowRow);
    bounds.removeFromTop (14);

    outputSectionLabel.setBounds (bounds.removeFromTop (labelHeight));
    bounds.removeFromTop (sectionGap);

    auto outputRow = bounds.removeFromTop (34);
    const auto outputGap = 12;
    const auto outputWidth = (outputRow.getWidth() - outputGap) / 2;
    outputFormatBox.setBounds (outputRow.removeFromLeft (outputWidth));
    outputRow.removeFromLeft (outputGap);
    mp3BitrateBox.setBounds (outputRow);

    auto footerButtons = footer.removeFromRight (juce::jmin (420, footer.getWidth()));
    const auto footerGap = 12;
    const auto cancelWidth = juce::jmax (136, footerButtons.getWidth() / 3);
    cancelButton.setBounds (footerButtons.removeFromLeft (cancelWidth));
    footerButtons.removeFromLeft (footerGap);
    startButton.setBounds (footerButtons);
}

void SplitConfigurationDialog::refreshButtonStates()
{
    styleDialogButton (ultraButton,
                       configuration.preset == "ultra-clean" ? Theme::accentSoft() : Theme::panelAlt(),
                       configuration.preset == "ultra-clean" ? juce::Colours::black : Theme::text());
    styleDialogButton (balancedButton,
                       configuration.preset == "balanced" ? Theme::accentSoft() : Theme::panelAlt(),
                       configuration.preset == "balanced" ? juce::Colours::black : Theme::text());
    styleDialogButton (fasterButton,
                       configuration.preset == "faster" ? Theme::accentSoft() : Theme::panelAlt(),
                       configuration.preset == "faster" ? juce::Colours::black : Theme::text());
    styleDialogButton (stemsOnlyButton,
                       configuration.processMode == "stems-only" ? Theme::accentSoft() : Theme::panelAlt(),
                       configuration.processMode == "stems-only" ? juce::Colours::black : Theme::text());
    styleDialogButton (fullSplitButton,
                       configuration.processMode == "full" ? Theme::accentSoft() : Theme::panelAlt(),
                       configuration.processMode == "full" ? juce::Colours::black : Theme::text());

    startButton.setEnabled (configuration.inputFile.existsAsFile());
    mp3BitrateBox.setEnabled (configuration.outputFormat == "mp3");
}

void SplitConfigurationDialog::refreshPathLabels()
{
    inputPathLabel.setText (
        configuration.inputFile.existsAsFile()
          ? configuration.inputFile.getFullPathName()
          : "No source file selected",
        juce::dontSendNotification);

    outputPathLabel.setText (
        configuration.outputDirectory.getFullPathName().isNotEmpty()
          ? configuration.outputDirectory.getFullPathName()
          : "Default export folder will follow the source file",
        juce::dontSendNotification);
}

void SplitConfigurationDialog::updateStartButtonLabel()
{
    startButton.setButtonText (configuration.processMode == "stems-only"
                                 ? "Start Split To 6 Stems"
                                 : "Start Split To 6 Stems + Lead/Rhythm");
}

void SplitConfigurationDialog::chooseInputFile()
{
    inputChooser = std::make_unique<juce::FileChooser> ("Choose a song to split", juce::File(), "*.wav;*.mp3;*.flac;*.m4a");
    inputChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                               [this] (const juce::FileChooser& chooser)
                               {
                                   const auto result = chooser.getResult();
                                   if (result.existsAsFile())
                                   {
                                       configuration.inputFile = result;
                                       if (! outputDirectoryManuallyChosen)
                                           configuration.outputDirectory = defaultOutputDirectoryForInput (result);
                                       refreshPathLabels();
                                       refreshButtonStates();
                                   }
                               });
}

void SplitConfigurationDialog::chooseOutputDirectory()
{
    outputChooser = std::make_unique<juce::FileChooser> ("Choose an export folder", juce::File());
    outputChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                [this] (const juce::FileChooser& chooser)
                                {
                                    const auto result = chooser.getResult();
                                    if (result.isDirectory())
                                    {
                                        configuration.outputDirectory = result;
                                        outputDirectoryManuallyChosen = true;
                                        refreshPathLabels();
                                    }
                                });
}

void SplitConfigurationDialog::closeDialog (int resultCode)
{
    if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
        dialog->exitModalState (resultCode);
}
