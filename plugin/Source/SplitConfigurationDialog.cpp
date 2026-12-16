#include "SplitConfigurationDialog.h"

#include "Strings.h"
#include "BackendBridge.h"

namespace
{
constexpr auto defaultModelPreset = "default";
constexpr auto melBandRoformerGuitarModelPreset = "mel-band-roformer-guitar";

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

void styleDialogPathEditor (juce::TextEditor& editor, juce::Colour textColour)
{
    editor.setMultiLine (true);
    editor.setReadOnly (true);
    editor.setScrollbarsShown (true);
    editor.setPopupMenuEnabled (true);
    editor.setCaretVisible (false);
    editor.setSelectAllWhenFocused (true);
    editor.setFont (Theme::bodyFont (13.0f));
    editor.setColour (juce::TextEditor::backgroundColourId, Theme::panel());
    editor.setColour (juce::TextEditor::outlineColourId, Theme::hairline().withAlpha (0.72f));
    editor.setColour (juce::TextEditor::focusedOutlineColourId, Theme::focusRing().withAlpha (0.82f));
    editor.setColour (juce::TextEditor::shadowColourId, juce::Colours::transparentBlack);
    editor.setColour (juce::TextEditor::textColourId, textColour);
    editor.setColour (juce::TextEditor::highlightColourId, Theme::accent().withAlpha (0.18f));
    editor.setColour (juce::TextEditor::highlightedTextColourId, Theme::text());
    editor.setColour (juce::CaretComponent::caretColourId, juce::Colours::transparentBlack);
}

bool isMelWorkflow (const SplitConfiguration& configuration)
{
    return configuration.modelPreset == melBandRoformerGuitarModelPreset;
}

}

SplitConfigurationDialog::SplitConfigurationDialog (SplitConfiguration initialConfiguration)
    : configuration (std::move (initialConfiguration))
{
    setLookAndFeel (&lookAndFeel);
    setOpaque (true);
    setSize (760, 548);

    if (configuration.inputFile.existsAsFile() && configuration.outputDirectory == juce::File())
        configuration.outputDirectory = defaultOutputDirectoryForInput (configuration.inputFile);

    titleLabel.setText (Strings::tr ("Add Song to Split"), juce::dontSendNotification);
    titleLabel.setFont (Theme::headlineFont (22.0f));
    titleLabel.setColour (juce::Label::textColourId, Theme::text());
    addAndMakeVisible (titleLabel);

    subtitleLabel.setText (Strings::tr ("Each split is saved in a new folder. Your previous exports stay intact."), juce::dontSendNotification);
    styleDialogLabel (subtitleLabel, 14.0f, Theme::textMuted());
    addAndMakeVisible (subtitleLabel);

    sourceSectionLabel.setText (Strings::tr ("Source"), juce::dontSendNotification);
    presetSectionLabel.setText (Strings::tr ("Preset"), juce::dontSendNotification);
    workflowSectionLabel.setText (Strings::tr ("Workflow"), juce::dontSendNotification);
    outputSectionLabel.setText (Strings::tr ("Export"), juce::dontSendNotification);
    for (auto* label : { &sourceSectionLabel, &presetSectionLabel, &workflowSectionLabel, &outputSectionLabel })
    {
        styleDialogLabel (*label, 12.0f, Theme::accentSoft());
        addAndMakeVisible (*label);
    }

    styleDialogPathEditor (inputPathEditor, Theme::text());
    styleDialogPathEditor (outputPathEditor, Theme::textMuted());
    addAndMakeVisible (inputPathEditor);
    addAndMakeVisible (outputPathEditor);

    styleDialogButton (chooseSongButton, Theme::panelAlt(), Theme::text());
    styleDialogButton (chooseFolderButton, Theme::panelAlt(), Theme::text());
    styleDialogButton (ultraButton, Theme::panelAlt(), Theme::text());
    styleDialogButton (balancedButton, Theme::panelAlt(), Theme::text());
    styleDialogButton (fasterButton, Theme::panelAlt(), Theme::text());
    styleDialogButton (stemsOnlyButton, Theme::panelAlt(), Theme::text());
    styleDialogButton (melGuitarButton, Theme::panelAlt(), Theme::text());
    styleDialogButton (fullSplitButton, Theme::panelAlt(), Theme::text());
    styleDialogButton (startButton, Theme::accent(), juce::Colours::black);
    styleDialogButton (cancelButton, Theme::panelAlt(), Theme::text());
    chooseSongButton.setButtonText (Strings::tr ("Choose Song"));
    chooseFolderButton.setButtonText (Strings::tr ("Export Folder"));
    ultraButton.setButtonText (Strings::tr ("Ultra Clean"));
    balancedButton.setButtonText (Strings::tr ("Balanced"));
    fasterButton.setButtonText (Strings::tr ("Faster"));
    stemsOnlyButton.setButtonText (Strings::tr ("6 Stems Only"));
    melGuitarButton.setButtonText (Strings::tr ("Mel Guitar + Lead/Rhythm"));
    fullSplitButton.setButtonText (Strings::tr ("Local 6 + 2"));
    melGuitarButton.setButtonText (Strings::tr ("Guitar only · 2"));
    cloudButton.setButtonText (Strings::tr ("MVSep · Cloud"));
    consent.setButtonText (Strings::tr ("Upload the entire song to MVSep and use account credits"));
    styleDialogLabel (workflowHint, 14.f, Theme::textMuted());
    addAndMakeVisible (workflowHint);
    addAndMakeVisible (cloudButton);
    addChildComponent (consent);
    consent.onClick = [this] { refreshButtonStates(); };
    startButton.setButtonText (Strings::tr ("Start"));
    cancelButton.setButtonText (Strings::tr ("Cancel"));

    for (auto* button : { &chooseSongButton, &chooseFolderButton, &ultraButton, &balancedButton, &fasterButton,
                          &stemsOnlyButton, &melGuitarButton, &fullSplitButton, &startButton, &cancelButton })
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
        configuration.modelPreset = defaultModelPreset;
        configuration.processMode = "stems-only";
        configuration.guitarSplitter = "local";
        refreshButtonStates();
        updateStartButtonLabel();
    };

    melGuitarButton.onClick = [this]
    {
        configuration.modelPreset = melBandRoformerGuitarModelPreset;
        configuration.processMode = "guitar-only";
        configuration.guitarSplitter = "local";
        refreshButtonStates();
        updateStartButtonLabel();
    };

    fullSplitButton.onClick = [this]
    {
        configuration.modelPreset = defaultModelPreset;
        configuration.processMode = "full";
        configuration.guitarSplitter = "local";
        refreshButtonStates();
        updateStartButtonLabel();
    };
    cloudButton.onClick = [this]
    {
        configuration.modelPreset = defaultModelPreset;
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
        refreshButtonStates();
        if (! startButton.isEnabled())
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
    g.fillAll (Theme::panel());
}

void SplitConfigurationDialog::resized()
{
    auto area = getLocalBounds().reduced (24, 14);
    titleLabel.setBounds (area.removeFromTop (30));
    subtitleLabel.setBounds (area.removeFromTop (23));
    auto footer = area.removeFromBottom (40);
    startButton.setBounds (footer.removeFromRight (210));
    footer.removeFromRight (10);
    cancelButton.setBounds (footer.removeFromRight (116));
    auto section = [&] (juce::Label& label)
    {
        area.removeFromTop (7);
        label.setBounds (area.removeFromTop (21));
    };
    section (sourceSectionLabel);
    auto path = [&] (juce::TextButton& button, juce::TextEditor& pathEditor)
    {
        auto row = area.removeFromTop (40).reduced (0, 2);
        button.setBounds (row.removeFromRight (142));
        row.removeFromRight (10);
        pathEditor.setBounds (row);
    };
    path (chooseSongButton, inputPathEditor);
    path (chooseFolderButton, outputPathEditor);
    section (workflowSectionLabel);
    auto buttons = [&] (std::initializer_list<juce::Component*> controls)
    {
        auto row = area.removeFromTop (37);
        const int width = (row.getWidth() + 8) / (int) controls.size();
        for (auto* c : controls)
        {
            c->setBounds (row.removeFromLeft (width - 8));
            row.removeFromLeft (8);
        }
    };
    buttons ({ &stemsOnlyButton, &fullSplitButton, &melGuitarButton, &cloudButton });
    workflowHint.setBounds (area.removeFromTop (25));
    consent.setBounds (area.removeFromTop (28));
    section (presetSectionLabel);
    buttons ({ &ultraButton, &balancedButton, &fasterButton });
    section (outputSectionLabel);
    buttons ({ &outputFormatBox, &mp3BitrateBox });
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
                       configuration.processMode == "stems-only" && ! isMelWorkflow (configuration) ? Theme::accentSoft() : Theme::panelAlt(),
                       configuration.processMode == "stems-only" && ! isMelWorkflow (configuration) ? juce::Colours::black : Theme::text());
    styleDialogButton (melGuitarButton,
                       isMelWorkflow (configuration) ? Theme::accentSoft() : Theme::panelAlt(),
                       isMelWorkflow (configuration) ? juce::Colours::black : Theme::text());
    styleDialogButton (fullSplitButton,
                       configuration.processMode == "full" && configuration.guitarSplitter == "local" ? Theme::accentSoft() : Theme::panelAlt(),
                       configuration.processMode == "full" && configuration.guitarSplitter == "local" ? juce::Colours::black : Theme::text());

    const bool cloud = configuration.guitarSplitter == "mvsep";
    styleDialogButton (cloudButton, cloud ? Theme::accentSoft() : Theme::panelAlt(),
                       cloud ? juce::Colours::black : Theme::text());
    const auto models = BackendBridge::resolvePluginResourcesDirectory().getChildFile ("backend/models");
    const bool available = isMelWorkflow (configuration)
        ? models.getChildFile ("mel_band_roformer_guitar/becruily_guitar.ckpt").existsAsFile()
          && models.getChildFile ("mel_band_roformer_guitar/config_guitar_becruily.yaml").existsAsFile()
        : models.getChildFile ("demucs/torch-cache/hub/checkpoints/5c90dfd2-34c22ccb.th").existsAsFile();
    const bool tokenPresent = ! cloud || juce::SystemStats::getEnvironmentVariable ("MVSEP_API_TOKEN", {}).trim().isNotEmpty()
        || juce::File::getSpecialLocation (juce::File::userHomeDirectory)
            .getChildFile (".guitar_stem_split/mvsep_api_token.txt").getSize() > 0;
    consent.setVisible (cloud);
    if (! cloud)
        consent.setToggleState (false, juce::dontSendNotification);
    configuration.cloudConsent = cloud && consent.getToggleState();
    const auto* hint = ! available ? "Local model missing. Check the app bundle."
                     : ! tokenPresent ? "Missing MVSep token. Check Settings."
                     : cloud ? "Local six stems plus cloud lead and rhythm guitar."
                     : configuration.processMode == "stems-only" ? "Offline · Guitar, vocals, drums, bass, piano and other."
                     : models.getChildFile ("bandsplit/bandsplit_lead_rhythm.ckpt").existsAsFile()
                        ? "Offline · BandSplit lead and rhythm guitar."
                        : "Offline · Lead and rhythm are estimates based on audio features.";
    workflowHint.setText (Strings::tr (hint), juce::dontSendNotification);
    workflowHint.setColour (juce::Label::textColourId, available && tokenPresent ? Theme::textMuted() : Theme::danger());
    startButton.setEnabled (configuration.inputFile.existsAsFile() && available && tokenPresent
                            && (! cloud || configuration.cloudConsent));
    mp3BitrateBox.setEnabled (configuration.outputFormat == "mp3");
}

void SplitConfigurationDialog::refreshPathLabels()
{
    const auto inputText = configuration.inputFile.existsAsFile()
                             ? configuration.inputFile.getFullPathName()
                             : Strings::tr ("No source file selected");
    const auto outputText = configuration.outputDirectory.getFullPathName().isNotEmpty()
                              ? configuration.outputDirectory.getFullPathName()
                              : Strings::tr ("Default export folder will follow the source file");

    inputPathEditor.setText (inputText, juce::dontSendNotification);
    outputPathEditor.setText (outputText, juce::dontSendNotification);
    inputPathEditor.setCaretPosition (0);
    outputPathEditor.setCaretPosition (0);
    inputPathEditor.setTooltip (inputText);
    outputPathEditor.setTooltip (outputText);
}

void SplitConfigurationDialog::updateStartButtonLabel()
{
    startButton.setButtonText (Strings::tr (configuration.guitarSplitter == "mvsep" ? "Upload and split" : "Start local split"));
}

void SplitConfigurationDialog::chooseInputFile()
{
    inputChooser = std::make_unique<juce::FileChooser> (Strings::tr ("Choose a song to split"), juce::File(), "*.wav;*.mp3;*.flac;*.m4a");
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
    outputChooser = std::make_unique<juce::FileChooser> (Strings::tr ("Choose an export folder"), juce::File());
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
