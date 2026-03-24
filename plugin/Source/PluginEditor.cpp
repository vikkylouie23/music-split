#include "PluginEditor.h"
#include "Theme.h"

#include <thread>

namespace
{
void styleButton (juce::TextButton& button, juce::Colour colour, juce::Colour textColour)
{
    button.setColour (juce::TextButton::buttonColourId, colour);
    button.setColour (juce::TextButton::buttonOnColourId, colour.brighter (0.08f));
    button.setColour (juce::TextButton::textColourOffId, textColour);
    button.setColour (juce::TextButton::textColourOnId, textColour);
}

void styleLabel (juce::Label& label, float size, juce::Colour colour, juce::Justification justification = juce::Justification::centredLeft)
{
    label.setFont (Theme::bodyFont (size));
    label.setColour (juce::Label::textColourId, colour);
    label.setJustificationType (justification);
}
} // namespace

GuitarStemSplitAudioProcessorEditor::GuitarStemSplitAudioProcessorEditor (GuitarStemSplitAudioProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p), progressBar (progressValue)
{
    setSize (1100, 1180);

    titleLabel.setText ("Guitar Stem Split", juce::dontSendNotification);
    titleLabel.setFont (Theme::headlineFont (34.0f));
    titleLabel.setColour (juce::Label::textColourId, Theme::text());
    addAndMakeVisible (titleLabel);

    subtitleLabel.setText ("HTDemucs stem split with local or MVSep API lead/rhythm guitar export", juce::dontSendNotification);
    styleLabel (subtitleLabel, 16.0f, Theme::textMuted());
    addAndMakeVisible (subtitleLabel);

    styleLabel (inputPathLabel, 15.0f, Theme::text());
    styleLabel (outputPathLabel, 15.0f, Theme::text());
    styleLabel (statusLabel, 16.0f, Theme::text());
    styleLabel (stepsLabel, 14.0f, Theme::textMuted());
    styleLabel (manifestLabel, 14.0f, Theme::textMuted());
    styleLabel (monitorLabel, 15.0f, Theme::textMuted(), juce::Justification::centredRight);
    styleLabel (mvsepInfoLabel, 14.0f, Theme::textMuted());
    styleLabel (summaryTitleLabel, 13.0f, Theme::accent());
    styleLabel (errorTitleLabel, 13.0f, Theme::danger());
    styleLabel (historyDetailLabel, 14.0f, Theme::textMuted());
    styleLabel (resultDetailLabel, 14.0f, Theme::text(), juce::Justification::topLeft);
    styleLabel (errorDetailLabel, 14.0f, Theme::danger(), juce::Justification::topLeft);

    inputPathLabel.setText ("No source file selected", juce::dontSendNotification);
    outputPathLabel.setText ("No export folder selected", juce::dontSendNotification);
    statusLabel.setText ("Ready for offline separation", juce::dontSendNotification);
    stepsLabel.setText ("Steps will appear here during processing.", juce::dontSendNotification);
    manifestLabel.setText ("Manifest will be written after a successful run.", juce::dontSendNotification);
    monitorLabel.setText ("Stereo pass-through stays active while exporting.", juce::dontSendNotification);
    mvsepInfoLabel.setText ("MVSep Credits: not loaded yet. Click Refresh MVSep.", juce::dontSendNotification);
    summaryTitleLabel.setText ("Live Summary", juce::dontSendNotification);
    errorTitleLabel.setText ("Errors", juce::dontSendNotification);
    historyDetailLabel.setText ("History details will appear here.", juce::dontSendNotification);
    resultDetailLabel.setText ("Live summary appears here while a task is running.", juce::dontSendNotification);
    errorDetailLabel.setText ("No errors.", juce::dontSendNotification);

    addAndMakeVisible (inputPathLabel);
    addAndMakeVisible (outputPathLabel);
    addAndMakeVisible (statusLabel);
    addAndMakeVisible (stepsLabel);
    addAndMakeVisible (manifestLabel);
    addAndMakeVisible (monitorLabel);
    addAndMakeVisible (mvsepInfoLabel);
    addAndMakeVisible (summaryTitleLabel);
    addAndMakeVisible (errorTitleLabel);
    addAndMakeVisible (historyDetailLabel);
    addAndMakeVisible (resultDetailLabel);
    addAndMakeVisible (errorDetailLabel);

    styleButton (chooseInputButton, Theme::panelAlt(), Theme::text());
    styleButton (chooseOutputButton, Theme::panelAlt(), Theme::text());
    styleButton (runButton, Theme::accent(), juce::Colours::black);
    styleButton (cancelButton, Theme::danger(), Theme::text());
    styleButton (openOutputButton, Theme::panelAlt(), Theme::text());
    styleButton (openLogButton, Theme::panelAlt(), Theme::text());
    styleButton (openHistoryOutputButton, Theme::panelAlt(), Theme::text());
    styleButton (openHistoryLogButton, Theme::panelAlt(), Theme::text());
    styleButton (openHistoryManifestButton, Theme::panelAlt(), Theme::text());
    styleButton (refreshMvsepButton, Theme::panelAlt(), Theme::text());
    styleButton (ultraButton, Theme::accentSoft().withAlpha (0.92f), juce::Colours::black);
    styleButton (balancedButton, Theme::panelAlt(), Theme::text());
    styleButton (fasterButton, Theme::panelAlt(), Theme::text());
    styleButton (localButton, Theme::accentSoft().withAlpha (0.92f), juce::Colours::black);
    styleButton (mvsepButton, Theme::panelAlt(), Theme::text());

    for (auto* button : { &chooseInputButton, &chooseOutputButton, &runButton, &cancelButton, &openOutputButton,
                          &openLogButton, &openHistoryOutputButton, &openHistoryLogButton, &openHistoryManifestButton,
                          &refreshMvsepButton, &ultraButton, &balancedButton, &fasterButton, &localButton, &mvsepButton })
        addAndMakeVisible (*button);

    for (auto* combo : { &outputFormatBox, &mp3BitrateBox, &processModeBox, &historyBox })
        addAndMakeVisible (*combo);

    bypassToggle.setColour (juce::ToggleButton::textColourId, Theme::textMuted());
    addAndMakeVisible (bypassToggle);
    keepIntermediateToggle.setColour (juce::ToggleButton::textColourId, Theme::textMuted());
    writeManifestToggle.setColour (juce::ToggleButton::textColourId, Theme::textMuted());
    exportDebugToggle.setColour (juce::ToggleButton::textColourId, Theme::textMuted());
    addAndMakeVisible (keepIntermediateToggle);
    addAndMakeVisible (writeManifestToggle);
    addAndMakeVisible (exportDebugToggle);

    outputGainSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    outputGainSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 80, 22);
    outputGainSlider.setColour (juce::Slider::trackColourId, Theme::accent());
    outputGainSlider.setColour (juce::Slider::thumbColourId, Theme::accentSoft());
    addAndMakeVisible (outputGainSlider);

    addAndMakeVisible (progressBar);

    outputFormatBox.addItem ("MP3", 1);
    outputFormatBox.addItem ("WAV", 2);
    outputFormatBox.addItem ("FLAC", 3);
    outputFormatBox.setSelectedId (audioProcessor.getSelectedOutputFormat() == "wav" ? 2 : audioProcessor.getSelectedOutputFormat() == "flac" ? 3 : 1);
    outputFormatBox.onChange = [this]
    {
        const auto id = outputFormatBox.getSelectedId();
        audioProcessor.setSelectedOutputFormat (id == 2 ? "wav" : id == 3 ? "flac" : "mp3");
        refreshUi();
    };

    mp3BitrateBox.addItem ("128 kbps", 128);
    mp3BitrateBox.addItem ("192 kbps", 192);
    mp3BitrateBox.addItem ("256 kbps", 256);
    mp3BitrateBox.addItem ("320 kbps", 320);
    mp3BitrateBox.setSelectedId (audioProcessor.getSelectedMp3Bitrate(), juce::dontSendNotification);
    mp3BitrateBox.onChange = [this] { audioProcessor.setSelectedMp3Bitrate (mp3BitrateBox.getSelectedId()); };

    processModeBox.addItem ("Full Pipeline", 1);
    processModeBox.addItem ("Stems Only", 2);
    processModeBox.addItem ("Guitar Split Only", 3);
    processModeBox.setVisible (false);

    historyBox.onChange = [this] { updateHistoryDetail(); };

    keepIntermediateToggle.setToggleState (audioProcessor.getKeepIntermediate(), juce::dontSendNotification);
    writeManifestToggle.setToggleState (audioProcessor.getWriteManifest(), juce::dontSendNotification);
    exportDebugToggle.setToggleState (audioProcessor.getExportMidSideDebug(), juce::dontSendNotification);
    keepIntermediateToggle.onClick = [this] { audioProcessor.setKeepIntermediate (keepIntermediateToggle.getToggleState()); };
    writeManifestToggle.onClick = [this] { audioProcessor.setWriteManifest (writeManifestToggle.getToggleState()); };
    exportDebugToggle.onClick = [this] { audioProcessor.setExportMidSideDebug (exportDebugToggle.getToggleState()); };

    chooseInputButton.onClick = [this] { launchInputChooser(); };
    chooseOutputButton.onClick = [this] { launchOutputChooser(); };
    runButton.onClick = [this]
    {
        if (! audioProcessor.launchCurrentJob())
            statusLabel.setText ("Choose a source file first. The export folder will be created automatically.", juce::dontSendNotification);
    };
    cancelButton.onClick = [this] { audioProcessor.cancelCurrentJob(); };
    openOutputButton.onClick = [this]
    {
        auto dir = audioProcessor.getSelectedOutputDirectory();
        if (dir.isDirectory())
            dir.revealToUser();
    };
    openLogButton.onClick = [this]
    {
        auto log = cachedStatus.logFile;
        if (log == juce::File())
        {
            const auto output = audioProcessor.getSelectedOutputDirectory();
            if (output.isDirectory())
                log = output.getChildFile ("guitar_stem_split.log");
        }
        if (log.existsAsFile())
            log.revealToUser();
    };
    openHistoryOutputButton.onClick = [this]
    {
        if (auto* entry = selectedHistoryEntry())
        {
            auto* object = entry->getDynamicObject();
            if (object != nullptr)
            {
                const auto dir = juce::File (object->getProperty ("output_dir").toString());
                if (dir.isDirectory())
                    dir.revealToUser();
            }
        }
    };
    openHistoryLogButton.onClick = [this]
    {
        if (auto* entry = selectedHistoryEntry())
        {
            auto* object = entry->getDynamicObject();
            if (object != nullptr)
            {
                const auto path = juce::File (object->getProperty ("log_file").toString());
                if (path.existsAsFile())
                    path.revealToUser();
            }
        }
    };
    openHistoryManifestButton.onClick = [this]
    {
        if (auto* entry = selectedHistoryEntry())
        {
            auto* object = entry->getDynamicObject();
            if (object != nullptr)
            {
                const auto path = juce::File (object->getProperty ("manifest_file").toString());
                if (path.existsAsFile())
                    path.revealToUser();
            }
        }
    };
    refreshMvsepButton.onClick = [this] { refreshMvsepAccountInfo(); };
    ultraButton.onClick = [this] { audioProcessor.setSelectedPreset ("ultra-clean"); setPresetButtonState(); };
    balancedButton.onClick = [this] { audioProcessor.setSelectedPreset ("balanced"); setPresetButtonState(); };
    fasterButton.onClick = [this] { audioProcessor.setSelectedPreset ("faster"); setPresetButtonState(); };
    localButton.onClick = [this]
    {
        audioProcessor.setSelectedProcessMode ("stems-only");
        audioProcessor.setSelectedGuitarSplitter ("local");
        setWorkflowButtonState();
        runButton.setButtonText ("Split To 6 Stems");
        statusLabel.setText ("Workflow selected: 6 stems only. No MVSep credits will be used.", juce::dontSendNotification);
    };
    mvsepButton.onClick = [this]
    {
        audioProcessor.setSelectedProcessMode ("full");
        audioProcessor.setSelectedGuitarSplitter ("mvsep");
        setWorkflowButtonState();
        runButton.setButtonText ("Split To 6 Stems + Lead/Rhythm");
        statusLabel.setText ("Workflow selected: 6 stems plus MVSep lead/rhythm split. This will use MVSep credits.", juce::dontSendNotification);
        refreshMvsepAccountInfo();
    };

    gainAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        audioProcessor.getValueTreeState(), "outputGain", outputGainSlider);
    bypassAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        audioProcessor.getValueTreeState(), "bypass", bypassToggle);

    audioProcessor.getBackendBridge().addListener (this);
    cachedStatus = audioProcessor.getBackendBridge().getStatus();
    setPresetButtonState();
    setWorkflowButtonState();
    runButton.setButtonText (audioProcessor.getSelectedProcessMode() == "stems-only" ? "Split To 6 Stems" : "Split To 6 Stems + Lead/Rhythm");
    refreshHistory();
    refreshMvsepAccountInfo();
    refreshUi();
    startTimerHz (8);
}

GuitarStemSplitAudioProcessorEditor::~GuitarStemSplitAudioProcessorEditor()
{
    audioProcessor.getBackendBridge().removeListener (this);
}

void GuitarStemSplitAudioProcessorEditor::paint (juce::Graphics& g)
{
    juce::ColourGradient gradient (Theme::background().brighter (0.08f), 0.0f, 0.0f,
                                   Theme::background().darker (0.20f), 0.0f, static_cast<float> (getHeight()), false);
    g.setGradientFill (gradient);
    g.fillAll();

    Theme::drawPanel (g, headerBounds.toFloat(), Theme::panelAlt(), 28.0f);
    Theme::drawPanel (g, sourcePanelBounds.toFloat(), Theme::panel(), 24.0f);
    Theme::drawPanel (g, statusPanelBounds.toFloat(), Theme::panel(), 24.0f);
    Theme::drawPanel (g, actionPanelBounds.toFloat(), Theme::panelAlt(), 24.0f);

    Theme::drawOutline (g, headerBounds.toFloat(), Theme::accent().withAlpha (0.3f), 28.0f);
    Theme::drawOutline (g, sourcePanelBounds.toFloat(), juce::Colours::white.withAlpha (0.05f), 24.0f);
    Theme::drawOutline (g, statusPanelBounds.toFloat(), juce::Colours::white.withAlpha (0.05f), 24.0f);
    Theme::drawOutline (g, actionPanelBounds.toFloat(), juce::Colours::white.withAlpha (0.05f), 24.0f);

    Theme::drawPanel (g, summaryCardBounds.toFloat(), Theme::panelAlt().brighter (0.04f), 18.0f);
    Theme::drawPanel (g, errorCardBounds.toFloat(), Theme::panelAlt().darker (0.02f), 18.0f);
    Theme::drawOutline (g, summaryCardBounds.toFloat(), Theme::accent().withAlpha (0.22f), 18.0f);
    Theme::drawOutline (g, errorCardBounds.toFloat(), Theme::danger().withAlpha (0.22f), 18.0f);
}

void GuitarStemSplitAudioProcessorEditor::resized()
{
    auto bounds = getLocalBounds().reduced (18);
    headerBounds = bounds.removeFromTop (110);
    bounds.removeFromTop (16);

    auto topRow = bounds.removeFromTop (560);
    sourcePanelBounds = topRow.removeFromLeft (440);
    topRow.removeFromLeft (16);
    statusPanelBounds = topRow;
    bounds.removeFromTop (16);
    actionPanelBounds = bounds;

    auto header = headerBounds.reduced (24, 18);
    titleLabel.setBounds (header.removeFromTop (44));
    subtitleLabel.setBounds (header.removeFromTop (28));
    monitorLabel.setBounds (header.removeFromBottom (22));

    auto source = sourcePanelBounds.reduced (22);
    inputPathLabel.setBounds (source.removeFromTop (48));
    chooseInputButton.setBounds (source.removeFromTop (38).removeFromLeft (180));
    source.removeFromTop (12);
    outputPathLabel.setBounds (source.removeFromTop (48));
    chooseOutputButton.setBounds (source.removeFromTop (38).removeFromLeft (180));
    source.removeFromTop (18);

    auto presetRow = source.removeFromTop (42);
    ultraButton.setBounds (presetRow.removeFromLeft (120));
    presetRow.removeFromLeft (10);
    balancedButton.setBounds (presetRow.removeFromLeft (110));
    presetRow.removeFromLeft (10);
    fasterButton.setBounds (presetRow.removeFromLeft (100));
    source.removeFromTop (10);
    auto splitterRow = source.removeFromTop (42);
    localButton.setBounds (splitterRow.removeFromLeft (100));
    splitterRow.removeFromLeft (10);
    mvsepButton.setBounds (splitterRow.removeFromLeft (100));
    source.removeFromTop (10);
    outputFormatBox.setBounds (source.removeFromTop (34).removeFromLeft (180));
    source.removeFromTop (8);
    mp3BitrateBox.setBounds (source.removeFromTop (34).removeFromLeft (180));
    source.removeFromTop (8);
    keepIntermediateToggle.setBounds (source.removeFromTop (24));
    writeManifestToggle.setBounds (source.removeFromTop (24));
    exportDebugToggle.setBounds (source.removeFromTop (24));

    auto status = statusPanelBounds.reduced (22);
    statusLabel.setBounds (status.removeFromTop (56));
    progressBar.setBounds (status.removeFromTop (28));
    status.removeFromTop (12);
    stepsLabel.setBounds (status.removeFromTop (84));
    status.removeFromTop (8);
    manifestLabel.setBounds (status.removeFromTop (52));
    status.removeFromTop (10);
    mvsepInfoLabel.setBounds (status.removeFromTop (56));
    auto statusButtonRow = status.removeFromTop (34);
    refreshMvsepButton.setBounds (statusButtonRow.removeFromLeft (150));
    statusButtonRow.removeFromLeft (10);
    openOutputButton.setBounds (statusButtonRow.removeFromLeft (170));
    status.removeFromTop (10);
    summaryCardBounds = status.removeFromTop (96);
    status.removeFromTop (8);
    errorCardBounds = status.removeFromTop (86);

    auto summary = summaryCardBounds.reduced (14, 12);
    summaryTitleLabel.setBounds (summary.removeFromTop (18));
    summary.removeFromTop (6);
    resultDetailLabel.setBounds (summary);

    auto error = errorCardBounds.reduced (14, 12);
    errorTitleLabel.setBounds (error.removeFromTop (18));
    error.removeFromTop (6);
    errorDetailLabel.setBounds (error);

    auto action = actionPanelBounds.reduced (22);
    runButton.setBounds (action.removeFromTop (48));
    action.removeFromTop (14);
    auto buttonRow = action.removeFromTop (38);
    cancelButton.setBounds (buttonRow.removeFromLeft (120));
    buttonRow.removeFromLeft (10);
    openOutputButton.setBounds (buttonRow.removeFromLeft (150));
    buttonRow.removeFromLeft (10);
    openLogButton.setBounds (buttonRow.removeFromLeft (120));
    action.removeFromTop (12);
    outputGainSlider.setBounds (action.removeFromTop (38));
    action.removeFromTop (12);
    bypassToggle.setBounds (action.removeFromTop (24));
    action.removeFromTop (14);
    historyBox.setBounds (action.removeFromTop (34).removeFromLeft (420));
    action.removeFromTop (10);
    auto historyButtons = action.removeFromTop (34);
    openHistoryOutputButton.setBounds (historyButtons.removeFromLeft (140));
    historyButtons.removeFromLeft (10);
    openHistoryLogButton.setBounds (historyButtons.removeFromLeft (120));
    historyButtons.removeFromLeft (10);
    openHistoryManifestButton.setBounds (historyButtons.removeFromLeft (150));
    action.removeFromTop (10);
    historyDetailLabel.setBounds (action.removeFromTop (120));
}

void GuitarStemSplitAudioProcessorEditor::timerCallback()
{
    refreshUi();
}

void GuitarStemSplitAudioProcessorEditor::backendStatusChanged (const BackendBridge::Status& newStatus)
{
    cachedStatus = newStatus;
    updateStatusText (cachedStatus);
}

void GuitarStemSplitAudioProcessorEditor::refreshUi()
{
    const auto input = audioProcessor.getSelectedInputFile();
    inputPathLabel.setText (input.existsAsFile() ? input.getFullPathName() : "No source file selected", juce::dontSendNotification);

    const auto output = audioProcessor.getSelectedOutputDirectory();
    outputPathLabel.setText (output.getFullPathName().isNotEmpty() ? output.getFullPathName() : "No export folder selected", juce::dontSendNotification);
    if (output.getFullPathName().isNotEmpty() && ! cachedStatus.running)
        monitorLabel.setText ("Log: " + output.getChildFile ("guitar_stem_split.log").getFullPathName(), juce::dontSendNotification);

    cachedStatus = audioProcessor.getBackendBridge().getStatus();
    updateStatusText (cachedStatus);
    refreshHistory();
}

void GuitarStemSplitAudioProcessorEditor::launchInputChooser()
{
    inputChooser = std::make_unique<juce::FileChooser> ("Choose a song to split", juce::File(), "*.wav;*.mp3;*.flac;*.m4a");
    inputChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                               [this] (const juce::FileChooser& chooser)
                               {
                                   const auto result = chooser.getResult();
                                   if (result.existsAsFile())
                                   {
                                       audioProcessor.setSelectedInputFile (result);
                                       statusLabel.setText ("Source ready. Default export folder prepared automatically.", juce::dontSendNotification);
                                   }
                                   refreshUi();
                               });
}

void GuitarStemSplitAudioProcessorEditor::launchOutputChooser()
{
    outputChooser = std::make_unique<juce::FileChooser> ("Choose an export folder", juce::File());
    outputChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                [this] (const juce::FileChooser& chooser)
                                {
                                    const auto result = chooser.getResult();
                                    if (result.isDirectory())
                                        audioProcessor.setSelectedOutputDirectory (result);
                                    refreshUi();
                                });
}

void GuitarStemSplitAudioProcessorEditor::setPresetButtonState()
{
    const auto preset = audioProcessor.getSelectedPreset();
    styleButton (ultraButton, preset == "ultra-clean" ? Theme::accentSoft() : Theme::panelAlt(),
                 preset == "ultra-clean" ? juce::Colours::black : Theme::text());
    styleButton (balancedButton, preset == "balanced" ? Theme::accentSoft() : Theme::panelAlt(),
                 preset == "balanced" ? juce::Colours::black : Theme::text());
    styleButton (fasterButton, preset == "faster" ? Theme::accentSoft() : Theme::panelAlt(),
                 preset == "faster" ? juce::Colours::black : Theme::text());
    repaint();
}

void GuitarStemSplitAudioProcessorEditor::setWorkflowButtonState()
{
    const auto stemsOnly = audioProcessor.getSelectedProcessMode() == "stems-only";
    styleButton (localButton, stemsOnly ? Theme::accentSoft() : Theme::panelAlt(),
                 stemsOnly ? juce::Colours::black : Theme::text());
    styleButton (mvsepButton, ! stemsOnly ? Theme::accentSoft() : Theme::panelAlt(),
                 ! stemsOnly ? juce::Colours::black : Theme::text());
    repaint();
}

juce::String GuitarStemSplitAudioProcessorEditor::currentWorkflowLabel() const
{
    if (audioProcessor.getSelectedProcessMode() == "stems-only")
        return "6 Stems Only";
    return "6 Stems + Lead/Rhythm";
}

juce::File GuitarStemSplitAudioProcessorEditor::historyFile() const
{
    auto newPath = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
        .getChildFile ("Guitar Stem Split")
        .getChildFile ("history.json");
    if (newPath.existsAsFile())
        return newPath;

    auto legacyPath = juce::File::getSpecialLocation (juce::File::userHomeDirectory)
        .getChildFile (".guitar_stem_split")
        .getChildFile ("history.json");
    if (legacyPath.existsAsFile())
        return legacyPath;

    return newPath;
}

void GuitarStemSplitAudioProcessorEditor::refreshHistory()
{
    const auto file = historyFile();
    if (! file.existsAsFile())
    {
        historyEntries.clear();
        historyBox.clear (juce::dontSendNotification);
        historyDetailLabel.setText ("No task history yet.", juce::dontSendNotification);
        return;
    }

    const auto modified = file.getLastModificationTime();
    if (modified == historyLastModified && historyBox.getNumItems() > 0)
        return;

    historyLastModified = modified;
    historyEntries.clear();
    const auto previousSelectionId = historyBox.getSelectedId();
    historyBox.clear (juce::dontSendNotification);

    const auto parsed = juce::JSON::parse (file.loadFileAsString());
    if (! parsed.isArray())
    {
        historyDetailLabel.setText ("Task history file is invalid.", juce::dontSendNotification);
        return;
    }

    const auto* array = parsed.getArray();
    if (array == nullptr || array->isEmpty())
    {
        historyDetailLabel.setText ("No task history yet.", juce::dontSendNotification);
        return;
    }

    int itemId = 1;
    int restoredSelectionId = 0;
    for (const auto& entry : *array)
    {
        historyEntries.add (entry);
        auto* object = entry.getDynamicObject();
        if (object == nullptr)
            continue;
        const auto inputFile = juce::File (object->getProperty ("input_file").toString());
        const auto summary = object->getProperty ("summary").toString();
        const auto label = inputFile.getFileName() + " | " + summary;
        historyBox.addItem (label, itemId);
        if (itemId == previousSelectionId)
            restoredSelectionId = itemId;
        ++itemId;
    }

    if (historyBox.getNumItems() > 0)
        historyBox.setSelectedId (restoredSelectionId > 0 ? restoredSelectionId : 1, juce::dontSendNotification);

    updateHistoryDetail();
}

void GuitarStemSplitAudioProcessorEditor::refreshMvsepAccountInfo()
{
    mvsepInfoLabel.setText ("MVSep: checking account status...", juce::dontSendNotification);
    const juce::Component::SafePointer<GuitarStemSplitAudioProcessorEditor> safeThis (this);

    std::thread (
        [safeThis]()
        {
            if (safeThis == nullptr)
                return;

            juce::ChildProcess process;
            const auto appBundle = juce::File::getSpecialLocation (juce::File::currentApplicationFile);
            const auto resources = appBundle.getChildFile ("Contents").getChildFile ("Resources");
            const auto pythonRoot = resources.getChildFile ("backend").getChildFile ("python");
            const auto sitePackages = resources.getChildFile ("runtime").getChildFile ("lib").getChildFile ("python3.9").getChildFile ("site-packages");

            juce::StringArray cmd;
            cmd.add ("/usr/bin/env");
            cmd.add ("PYTHONPATH=" + pythonRoot.getFullPathName() + ":" + sitePackages.getFullPathName());
            cmd.add ("/usr/bin/python3");
            cmd.add ("-m");
            cmd.add ("guitar_stem_split");
            cmd.add ("mvsep-user");

            if (! process.start (cmd))
            {
                juce::MessageManager::callAsync ([safeThis]()
                {
                    if (safeThis != nullptr)
                        safeThis->mvsepInfoLabel.setText ("MVSep: unable to start account check.", juce::dontSendNotification);
                });
                return;
            }

            const auto output = process.readAllProcessOutput();
            juce::MessageManager::callAsync (
                [safeThis, output]()
                {
                    if (safeThis == nullptr)
                        return;
                    const auto parsed = juce::JSON::parse (output);
                    auto* object = parsed.getDynamicObject();
                    if (object == nullptr)
                    {
                        safeThis->mvsepInfoLabel.setText ("MVSep: account info unavailable.", juce::dontSendNotification);
                        return;
                    }

                    const auto success = static_cast<bool> (object->getProperty ("success"));
                    if (! success)
                    {
                        safeThis->mvsepInfoLabel.setText (
                            "MVSep: " + object->getProperty ("error").toString(),
                            juce::dontSendNotification
                        );
                        return;
                    }

                    safeThis->mvsepInfoLabel.setText (
                        "MVSep Credits: "
                        + object->getProperty ("premium_minutes").toString() + " premium minutes"
                        + " | free " + object->getProperty ("left_count").toString()
                        + "/" + object->getProperty ("max_count").toString()
                        + " | account " + object->getProperty ("name").toString(),
                        juce::dontSendNotification
                    );
                }
            );
        }
    ).detach();
}

void GuitarStemSplitAudioProcessorEditor::updateHistoryDetail()
{
    const auto selected = historyBox.getSelectedId() - 1;
    if (! juce::isPositiveAndBelow (selected, historyEntries.size()))
    {
        historyDetailLabel.setText ("History details will appear here.", juce::dontSendNotification);
        return;
    }

    auto* object = historyEntries.getReference (selected).getDynamicObject();
    if (object == nullptr)
    {
        historyDetailLabel.setText ("History details unavailable.", juce::dontSendNotification);
        return;
    }

    historyDetailLabel.setText (
        "Input: " + juce::File (object->getProperty ("input_file").toString()).getFileName() + "\n"
        "Mode: " + object->getProperty ("process_mode").toString()
        + " | Splitter: " + object->getProperty ("guitar_splitter").toString()
        + " | Format: " + object->getProperty ("output_format").toString()
        + " | MP3: " + object->getProperty ("mp3_bitrate_kbps").toString() + "kbps\n"
        "Success: " + object->getProperty ("success").toString()
        + " | Created: " + juce::Time ((juce::int64) ((double) object->getProperty ("created_at") * 1000.0)).toString (true, true, true, true) + "\n"
        "Output: " + object->getProperty ("output_dir").toString() + "\n"
        "Summary: " + object->getProperty ("summary").toString(),
        juce::dontSendNotification
    );
}

juce::var* GuitarStemSplitAudioProcessorEditor::selectedHistoryEntry()
{
    const auto selected = historyBox.getSelectedId() - 1;
    if (! juce::isPositiveAndBelow (selected, historyEntries.size()))
        return nullptr;
    return &historyEntries.getReference (selected);
}

void GuitarStemSplitAudioProcessorEditor::updateRunningTelemetry (const BackendBridge::Status& status)
{
    if (status.running && ! observedRunInProgress)
    {
        observedRunInProgress = true;
        runStartedAt = juce::Time::getCurrentTime();
        activeRuntimeDevice.clear();
    }
    else if (! status.running && observedRunInProgress)
    {
        observedRunInProgress = false;
    }

    static constexpr auto preparePrefix = "Stage 1/4: Preparing pipeline on ";
    if (status.message.startsWith (preparePrefix))
        activeRuntimeDevice = status.message.fromFirstOccurrenceOf (preparePrefix, false, false).trim().toUpperCase();
}

juce::String GuitarStemSplitAudioProcessorEditor::formatElapsedLabel (double elapsedSeconds)
{
    const auto totalSeconds = juce::jmax (0, juce::roundToInt (elapsedSeconds));
    const auto hours = totalSeconds / 3600;
    const auto minutes = (totalSeconds % 3600) / 60;
    const auto seconds = totalSeconds % 60;

    if (hours > 0)
        return juce::String::formatted ("%d:%02d:%02d elapsed", hours, minutes, seconds);

    return juce::String::formatted ("%02d:%02d elapsed", minutes, seconds);
}

juce::String GuitarStemSplitAudioProcessorEditor::buildRunningSummary (const BackendBridge::Status& status) const
{
    juce::StringArray parts;

    if (activeRuntimeDevice.isNotEmpty())
        parts.add (activeRuntimeDevice);

    if (status.message.contains ("Demucs chunk "))
    {
        parts.add (
            "Chunk "
            + status.message.fromFirstOccurrenceOf ("Demucs chunk ", false, false)
                  .upToFirstOccurrenceOf (" complete", false, false)
        );
    }
    else if (status.message.contains ("Exporting stem "))
    {
        parts.add (
            "Export "
            + status.message.fromFirstOccurrenceOf ("Exporting stem ", false, false)
                  .upToFirstOccurrenceOf (" (", false, false)
        );
    }
    else if (status.phase == "prepare")
    {
        parts.add ("Preparing");
    }
    else if (status.phase == "finalize")
    {
        parts.add ("Finalizing");
    }
    else if (status.phase == "stage-2" && status.message.isNotEmpty())
    {
        parts.add (status.message);
    }

    if (runStartedAt.toMilliseconds() > 0)
    {
        const auto elapsedSeconds = (juce::Time::getCurrentTime().toMilliseconds() - runStartedAt.toMilliseconds()) / 1000.0;
        parts.add (formatElapsedLabel (elapsedSeconds));
    }

    return parts.joinIntoString (" | ");
}

void GuitarStemSplitAudioProcessorEditor::updateStatusText (const BackendBridge::Status& status)
{
    updateRunningTelemetry (status);
    progressValue = status.progress;
    auto text = status.message;

    if (status.failed && status.error.isNotEmpty())
        text = text + "\n" + status.error.upToFirstOccurrenceOf ("\n", false, false);

    statusLabel.setText (text, juce::dontSendNotification);

    auto phaseState = [&status] (const juce::String& targetPhase) -> juce::String
    {
        if (status.phase == "error" || status.phase == "cancelled")
            return "-";
        if (status.phase == targetPhase)
            return "running";
        if ((targetPhase == "prepare" && status.progress > 0.02)
            || (targetPhase == "stage-1" && status.progress >= 0.55)
            || (targetPhase == "stage-2" && status.progress >= 0.92)
            || (targetPhase == "finalize" && status.finished))
            return "done";
        return "pending";
    };

    if (audioProcessor.getSelectedProcessMode() == "stems-only")
    {
        stepsLabel.setText(
            "Workflow: 6 Stems Only\n"
            "1. Prepare: " + phaseState ("prepare") + "\n"
            "2. Demucs 6 stems: " + phaseState ("stage-1") + "\n"
            "3. Finalize export: " + phaseState ("finalize"),
            juce::dontSendNotification
        );
    }
    else
    {
        stepsLabel.setText(
            "Workflow: 6 Stems + Lead/Rhythm\n"
            "1. Prepare: " + phaseState ("prepare") + "\n"
            "2. Demucs 6 stems: " + phaseState ("stage-1") + "\n"
            "3. MVSep Lead/Rhythm: " + phaseState ("stage-2") + "\n"
            "4. Finalize export: " + phaseState ("finalize"),
            juce::dontSendNotification
        );
    }

    if (status.manifestFile.existsAsFile())
        manifestLabel.setText ("Manifest: " + status.manifestFile.getFullPathName(), juce::dontSendNotification);
    else
        manifestLabel.setText (
            "Preset: " + audioProcessor.getSelectedPreset()
            + "  |  Workflow: " + currentWorkflowLabel()
            + "  |  Format: MP3",
            juce::dontSendNotification
        );

    if (status.logFile != juce::File())
        monitorLabel.setText ("Log: " + status.logFile.getFullPathName(), juce::dontSendNotification);

    if (status.finished && ! status.failed)
    {
        resultDetailLabel.setText (
            status.resultSummary.isNotEmpty() ? status.resultSummary
                                              : "Task completed successfully.",
            juce::dontSendNotification
        );
        errorDetailLabel.setText ("No errors.", juce::dontSendNotification);
    }
    else if (status.failed)
    {
        juce::String category = "runtime";
        if (status.phase == "stage-1")
            category = "demucs";
        else if (status.phase == "stage-2")
            category = "lead/rhythm split";
        else if (status.phase == "finalize")
            category = "export";

        resultDetailLabel.setText ("Task failed before full output was produced.", juce::dontSendNotification);
        errorDetailLabel.setText (
            "category=" + category + " | " + status.error,
            juce::dontSendNotification
        );
    }
    else
    {
        const auto runningSummary = buildRunningSummary (status);
        resultDetailLabel.setText (
            runningSummary.isNotEmpty() ? runningSummary
                                        : "Live summary appears here while a task is running.",
            juce::dontSendNotification
        );
        errorDetailLabel.setText ("No errors.", juce::dontSendNotification);
    }

    runButton.setEnabled (! status.running);
    cancelButton.setEnabled (status.running);
    repaint();
}
