#include "PluginEditor.h"
#include "MacWindowStyling.h"
#include "Strings.h"
#include "Theme.h"

#include <cmath>
#include <deque>
#include <thread>

namespace
{
constexpr double previewRestartThresholdSeconds = 0.02;
constexpr int previewReadAheadSamples = 32768;
constexpr auto melBandRoformerGuitarModelPreset = "mel-band-roformer-guitar";

struct PreviewStretchRuntime
{
    juce::File pythonExecutable;
    juce::File pythonRoot;
    juce::File sitePackages;
};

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

void styleTabButton (juce::TextButton& button, bool active)
{
    const auto fill = active ? Theme::panelRaised().interpolatedWith (Theme::accent(), 0.08f)
                             : Theme::panel();
    const auto text = active ? Theme::text() : Theme::textMuted();
    styleButton (button, fill, text);
    button.setColour (juce::TextButton::buttonOnColourId, active ? Theme::panelRaised() : Theme::panel());
}

bool isGuitarDetail (const juce::String& name)
{
    return name == "LEAD_GUITAR" || name == "RHYTHM_GUITAR";
}

bool shouldRestartPreviewFromBeginning (double currentPositionSeconds, double lengthSeconds)
{
    return lengthSeconds > 0.0
        && currentPositionSeconds >= juce::jmax (0.0, lengthSeconds - previewRestartThresholdSeconds);
}

bool isMelBandRoformerWorkflow (const juce::String& modelPreset)
{
    return modelPreset == melBandRoformerGuitarModelPreset;
}

// Parses beat-group text such as "4" or "3+2+2"; returns an empty vector when
// the text does not describe a usable pattern.
std::vector<int> parseBeatGroupPatternText (const juce::String& text)
{
    const auto tokens = juce::StringArray::fromTokens (text.trim().toLowerCase(), "+, ", "");
    std::vector<int> groups;
    auto total = 0;
    for (const auto& token : tokens)
    {
        if (! token.containsOnly ("0123456789"))
            return {};
        const auto value = token.getIntValue();
        if (value < 1 || value > 32)
            return {};
        total += value;
        if (total > 64 || (int) groups.size() >= 16)
            return {};
        groups.push_back (value);
    }
    return groups;
}

juce::String formatBeatGroupPatternText (const std::vector<int>& groups)
{
    juce::StringArray parts;
    for (const auto group : groups)
        parts.add (juce::String (group));
    return parts.joinIntoString ("+");
}

juce::String describeWorkflow (const juce::String& processMode,
                               const juce::String& guitarSplitter,
                               const juce::String& modelPreset)
{
    juce::ignoreUnused (guitarSplitter);

    if (isMelBandRoformerWorkflow (modelPreset))
        return Strings::tr ("Mel Guitar + Lead/Rhythm");
    if (processMode == "stems-only")
        return Strings::tr ("6 Stems Only");
    if (processMode == "guitar-only")
        return Strings::tr ("Guitar Split Only");
    return Strings::tr ("6 Stems + Lead/Rhythm");
}

juce::String runActionLabel (const juce::String& processMode,
                             const juce::String& guitarSplitter,
                             const juce::String& modelPreset)
{
    juce::ignoreUnused (guitarSplitter);

    if (isMelBandRoformerWorkflow (modelPreset))
        return Strings::tr ("Split With Mel Guitar");
    if (processMode == "stems-only")
        return Strings::tr ("Split To 6 Stems");
    if (processMode == "guitar-only")
        return Strings::tr ("Split Guitar Only");
    return Strings::tr ("Split To 6 Stems + Lead/Rhythm");
}

void styleVerticalScrollBar (juce::ScrollBar& scrollBar, float thumbAlpha = 0.36f)
{
    scrollBar.setColour (juce::ScrollBar::thumbColourId, Theme::accentSoft().withAlpha (thumbAlpha));
    scrollBar.setColour (juce::ScrollBar::trackColourId, Theme::panel().withAlpha (0.18f));
    scrollBar.setColour (juce::ScrollBar::backgroundColourId, juce::Colours::transparentBlack);
}

juce::File getPreviewStretchResourcesDirectory()
{
    return BackendBridge::resolvePluginResourcesDirectory();
}

PreviewStretchRuntime resolvePreviewStretchRuntime()
{
    const auto resources = getPreviewStretchResourcesDirectory();

    PreviewStretchRuntime runtime;
    runtime.pythonRoot = resources.getChildFile (GSS_BUNDLED_BACKEND_RELATIVE);
    runtime.sitePackages = BackendBridge::findSitePackagesUnder (resources.getChildFile (GSS_BUNDLED_SITE_PACKAGES_RELATIVE));

    const auto bundledPython = resources.getChildFile (GSS_BUNDLED_PYTHON_RELATIVE);
    const auto bundledRuntimeRoot = bundledPython.getParentDirectory().getParentDirectory();
    const auto frameworkLayout = bundledRuntimeRoot.getChildFile ("Python3").isDirectory();
    const auto standaloneLayout = bundledRuntimeRoot.getChildFile ("lib").isDirectory();

    runtime.pythonExecutable = bundledPython.existsAsFile() && (frameworkLayout || standaloneLayout)
                                 ? bundledPython
                                 : juce::File ("/usr/bin/python3");

    return runtime;
}

juce::String runPythonModuleCommand (const juce::StringArray& moduleArgs,
                                     juce::String& stdOut,
                                     juce::String& stdErr)
{
    const auto runtime = resolvePreviewStretchRuntime();

    juce::StringArray cmd;
    juce::StringArray pythonPathEntries;
    pythonPathEntries.add (runtime.pythonRoot.getFullPathName());
    if (runtime.sitePackages.isDirectory())
        pythonPathEntries.add (runtime.sitePackages.getFullPathName());

    cmd.add ("/usr/bin/env");
    cmd.add ("PYTHONDONTWRITEBYTECODE=1");
    cmd.add ("PYTHONPATH=" + pythonPathEntries.joinIntoString (":"));
    cmd.add (runtime.pythonExecutable.getFullPathName());
    cmd.add ("-m");
    cmd.add ("guitar_stem_split");
    cmd.addArray (moduleArgs);

    juce::ChildProcess process;
    if (! process.start (cmd, juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr))
        return "Unable to start the python helper command.";

    const auto output = process.readAllProcessOutput();
    process.waitForProcessToFinish (-1);
    const auto exitCode = process.getExitCode();

    if (exitCode == 0)
        stdOut = output;
    else
        stdErr = output.isNotEmpty() ? output : "the python helper command failed.";

    return {};
}


juce::File defaultOutputDirectoryForInput (const juce::File& inputFile)
{
    if (! inputFile.existsAsFile())
        return {};

    auto parent = inputFile.getParentDirectory();
    if (! parent.isDirectory())
        return {};

    return parent.getChildFile (inputFile.getFileNameWithoutExtension() + " - Guitar Stem Split");
}

juce::File getApplicationSupportStateDirectory()
{
    return juce::File::getSpecialLocation (juce::File::userHomeDirectory)
        .getChildFile ("Library")
        .getChildFile ("Application Support")
        .getChildFile ("Guitar Stem Split");
}

juce::String normaliseTrackPathKey (juce::String path)
{
    path = path.convertToPrecomposedUnicode().trim();
    path = path.replaceCharacter ('\\', '/');

    while (path.contains ("//"))
        path = path.replace ("//", "/");

    return path.toLowerCase();
}

bool trackPathsMatch (const juce::String& a, const juce::String& b)
{
    return normaliseTrackPathKey (a) == normaliseTrackPathKey (b);
}

void paintTrackListRow (juce::Graphics& g,
                        juce::Rectangle<int> bounds,
                        const TrackMetadata& track,
                        bool rowIsSelected,
                        float rightReserveWidth)
{
    auto row = bounds.reduced (1, 3);
    if (rowIsSelected)
    {
        g.setColour (Theme::accent().withAlpha (0.11f));
        g.fillRoundedRectangle (row.toFloat(), 7.f);
        g.setColour (Theme::accent());
        g.fillRoundedRectangle ((float) row.getX(), (float) row.getCentreY() - 15.f, 3.f, 30.f, 1.5f);
    }
    row = row.reduced (12, 6).withTrimmedRight ((int) rightReserveWidth - 16);
    g.setColour (Theme::text());
    g.setFont (Theme::titleFont (15.5f));
    g.drawText (track.title, row.removeFromTop (24), juce::Justification::centredLeft, true);
    g.setFont (Theme::mediumFont (13.f));
    g.setColour (track.success ? Theme::textMuted() : track.status == "Processing" ? Theme::accent() : Theme::danger());
    const auto info = track.success ? track.bpm + " BPM    " + track.key + "     " + track.separationDate.formatted ("%m/%d %H%M")
                                    : Strings::tr (track.status);
    g.drawText (info, row, juce::Justification::centredLeft, true);
}

class TrackListRowComponent final : public juce::Component
{
public:
    TrackListRowComponent() : moreButton ("trackRowMore", BinaryData::icon_more_svg, BinaryData::icon_more_svgSize)
    {
        setInterceptsMouseClicks (false, true);
        moreButton.getProperties().set ("textOnlyButton", true);
        moreButton.setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
        moreButton.setColour (juce::TextButton::buttonOnColourId, juce::Colours::transparentBlack);
        moreButton.setTooltip (Strings::tr ("Track actions"));
        addAndMakeVisible (moreButton);
        moreButton.onClick = [this]
        {
            juce::PopupMenu menu;
            const auto canDelete = track.status != "Processing" && track.status != "Finishing";
            menu.addItem (1, Strings::tr ("Remove from library"), canDelete);

            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&moreButton),
                                [safe = juce::Component::SafePointer (this), id = track.id] (int result)
                                {
                                    if (result == 1 && safe && safe->onDeleteTrack != nullptr)
                                        safe->onDeleteTrack (id);
                                });
        };
    }

    void update (const TrackMetadata& newTrack,
                 bool shouldShowSelected,
                 std::function<void(const juce::String&)> deleteHandler)
    {
        const auto contentChanged = track.id != newTrack.id
                                 || track.title != newTrack.title
                                 || track.summary != newTrack.summary
                                 || track.status != newTrack.status
                                 || track.bpm != newTrack.bpm
                                 || track.key != newTrack.key
                                 || track.success != newTrack.success;
        const auto selectionChanged = rowSelected != shouldShowSelected;
        track = newTrack;
        rowSelected = shouldShowSelected;
        onDeleteTrack = std::move (deleteHandler);
        moreButton.setIconColours (rowSelected ? Theme::text().withAlpha (0.80f) : Theme::textMuted().withAlpha (0.85f),
                                   Theme::accentSoft());
        if (contentChanged || selectionChanged)
            repaint();
    }

    void paint (juce::Graphics& g) override
    {
        paintTrackListRow (g, getLocalBounds(), track, rowSelected, 54.0f);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (14, 10);
        auto moreArea = area.removeFromRight (36);
        moreButton.setBounds (moreArea.withHeight (28).withCentre (moreArea.getCentre()));
    }

private:
    TrackMetadata track;
    bool rowSelected = false;
    Icons::IconButton moreButton;
    std::function<void(const juce::String&)> onDeleteTrack;
};

} // namespace

SmoothListBox::SmoothListBox (const juce::String& componentName)
    : juce::ListBox (componentName),
      vBlankAttachment (this, [this] (double timestampSeconds) { animateFrame (timestampSeconds); })
{
}

void SmoothListBox::setMacLikeScrollTuning (int newVerticalStepPixels,
                                            float newSmoothPixelsPerUnit,
                                            float newAnimationResponseSeconds)
{
    verticalStepPixels = juce::jmax (6, newVerticalStepPixels);
    smoothPixelsPerUnit = juce::jmax (60.0f, newSmoothPixelsPerUnit);
    animationResponseSeconds = juce::jlimit (0.015f, 0.090f, newAnimationResponseSeconds);
    getVerticalScrollBar().setSingleStepSize (verticalStepPixels);

    if (auto* viewport = getViewport())
        viewport->setSingleStepSizes (20, verticalStepPixels);
}

bool SmoothListBox::isScrollInFlight (juce::uint32 gracePeriodMs) const noexcept
{
    const auto now = juce::Time::getMillisecondCounter();
    return animationActive || (lastInteractionMs != 0 && (now - lastInteractionMs) < gracePeriodMs);
}

void SmoothListBox::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (handleSmoothWheel (e, wheel))
        return;

    juce::ListBox::mouseWheelMove (e, wheel);
}

void SmoothListBox::animateFrame (double timestampSeconds)
{
    if (! animationActive)
        return;

    auto* viewport = getViewport();
    if (viewport == nullptr || viewport->getViewedComponent() == nullptr)
    {
        animationActive = false;
        animatedViewY = 0.0f;
        lastFrameTimestampSeconds = 0.0;
        return;
    }

    targetViewY = juce::jlimit (0.0f, (float) getMaximumScrollY(), targetViewY);

    const auto currentY = animatedViewY;
    const auto delta = targetViewY - currentY;
    const auto deltaMagnitude = std::abs (delta);

    if (deltaMagnitude <= 0.35f)
    {
        animatedViewY = targetViewY;
        applyAnimatedPosition (targetViewY);
        animationActive = false;
        animatedViewY = 0.0f;
        lastFrameTimestampSeconds = 0.0;
        return;
    }

    const auto dt = lastFrameTimestampSeconds > 0.0
                      ? juce::jlimit (1.0 / 240.0, 1.0 / 24.0, timestampSeconds - lastFrameTimestampSeconds)
                      : 1.0 / 120.0;
    lastFrameTimestampSeconds = timestampSeconds;

    const auto alpha = 1.0 - std::exp (-dt / (double) animationResponseSeconds);
    animatedViewY = currentY + delta * (float) alpha;
    applyAnimatedPosition (animatedViewY);
}

bool SmoothListBox::handleSmoothWheel (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (e.mods.isAltDown() || e.mods.isCtrlDown() || e.mods.isCommandDown())
        return false;

    if (std::abs (wheel.deltaY) < 0.0001f || std::abs (wheel.deltaX) > std::abs (wheel.deltaY))
        return false;

    if (getVerticalScrollBar().isVisible() == false)
        return false;

    const auto maxScrollY = getMaximumScrollY();
    if (maxScrollY <= 0)
        return false;

    const auto currentTarget = animationActive
                                 ? targetViewY
                                 : (float) getViewport()->getViewPositionY();
    animatedViewY = animationActive ? animatedViewY : currentTarget;
    lastInteractionMs = juce::Time::getMillisecondCounter();
    const auto pixelDelta = wheel.deltaY * (wheel.isSmooth ? smoothPixelsPerUnit
                                                           : (float) verticalStepPixels * 10.0f);

    targetViewY = juce::jlimit (0.0f, (float) maxScrollY, currentTarget - pixelDelta);
    animationActive = true;
    animateFrame (juce::Time::getMillisecondCounterHiRes() / 1000.0);
    return true;
}

int SmoothListBox::getMaximumScrollY() const
{
    if (auto* viewport = getViewport())
        if (auto* viewedComponent = viewport->getViewedComponent())
            return juce::jmax (0, viewedComponent->getHeight() - viewport->getHeight());

    return 0;
}

void SmoothListBox::applyAnimatedPosition (float yPixels)
{
    if (auto* viewport = getViewport())
        viewport->setViewPosition (viewport->getViewPositionX(), juce::roundToInt (yPixels));
}

SmoothViewport::SmoothViewport (const juce::String& componentName)
    : juce::Viewport (componentName),
      vBlankAttachment (this, [this] (double timestampSeconds) { animateFrame (timestampSeconds); })
{
}

void SmoothViewport::setMacLikeScrollTuning (int newVerticalStepPixels,
                                             int newHorizontalStepPixels,
                                             float newSmoothPixelsPerUnit,
                                             float newAnimationResponseSeconds)
{
    verticalStepPixels = juce::jmax (6, newVerticalStepPixels);
    horizontalStepPixels = juce::jmax (8, newHorizontalStepPixels);
    smoothPixelsPerUnit = juce::jmax (60.0f, newSmoothPixelsPerUnit);
    animationResponseSeconds = juce::jlimit (0.015f, 0.090f, newAnimationResponseSeconds);
    setSingleStepSizes (horizontalStepPixels, verticalStepPixels);
}

bool SmoothViewport::isScrollInFlight (juce::uint32 gracePeriodMs) const noexcept
{
    const auto now = juce::Time::getMillisecondCounter();
    return animationActive || (lastInteractionMs != 0 && (now - lastInteractionMs) < gracePeriodMs);
}

void SmoothViewport::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (handleSmoothWheel (e, wheel))
        return;

    juce::Viewport::mouseWheelMove (e, wheel);
}

void SmoothViewport::animateFrame (double timestampSeconds)
{
    if (! animationActive)
        return;

    targetViewY = juce::jlimit (0.0f, (float) getMaximumScrollY(), targetViewY);

    const auto currentY = animatedViewY;
    const auto delta = targetViewY - currentY;
    const auto deltaMagnitude = std::abs (delta);

    if (deltaMagnitude <= 0.35f)
    {
        animatedViewY = targetViewY;
        applyAnimatedPosition (targetViewY);
        animationActive = false;
        animatedViewY = 0.0f;
        lastFrameTimestampSeconds = 0.0;
        return;
    }

    const auto dt = lastFrameTimestampSeconds > 0.0
                      ? juce::jlimit (1.0 / 240.0, 1.0 / 24.0, timestampSeconds - lastFrameTimestampSeconds)
                      : 1.0 / 120.0;
    lastFrameTimestampSeconds = timestampSeconds;

    const auto alpha = 1.0 - std::exp (-dt / (double) animationResponseSeconds);
    animatedViewY = currentY + delta * (float) alpha;
    applyAnimatedPosition (animatedViewY);
}

bool SmoothViewport::handleSmoothWheel (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (e.mods.isAltDown() || e.mods.isCtrlDown() || e.mods.isCommandDown())
        return false;

    if (std::abs (wheel.deltaY) < 0.0001f || std::abs (wheel.deltaX) > std::abs (wheel.deltaY))
        return false;

    if (getViewedComponent() == nullptr)
        return false;

    const auto maxScrollY = getMaximumScrollY();
    if (maxScrollY <= 0)
        return false;

    const auto currentTarget = animationActive ? targetViewY : (float) getViewPositionY();
    animatedViewY = animationActive ? animatedViewY : currentTarget;
    lastInteractionMs = juce::Time::getMillisecondCounter();
    const auto pixelDelta = wheel.deltaY * (wheel.isSmooth ? smoothPixelsPerUnit
                                                           : (float) verticalStepPixels * 10.0f);

    targetViewY = juce::jlimit (0.0f, (float) maxScrollY, currentTarget - pixelDelta);
    animationActive = true;
    animateFrame (juce::Time::getMillisecondCounterHiRes() / 1000.0);
    return true;
}

int SmoothViewport::getMaximumScrollY() const
{
    if (auto* viewedComponent = getViewedComponent())
        return juce::jmax (0, viewedComponent->getHeight() - getViewHeight());

    return 0;
}

void SmoothViewport::applyAnimatedPosition (float yPixels)
{
    setViewPosition (getViewPositionX(), juce::roundToInt (yPixels));
}

SearchHeader::SearchHeader()
{
    setBufferedToImage (true);
    addAndMakeVisible (searchEditor);
    searchEditor.setBorder ({});
    searchEditor.setIndents (0, 0);
    searchEditor.setJustification (juce::Justification::centredLeft);
    searchEditor.setFont (Theme::bodyFont (14.0f));
    searchEditor.setTextToShowWhenEmpty (Strings::tr ("Search tracks"), Theme::textMuted().withAlpha (0.70f));
    searchEditor.setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
    searchEditor.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    searchEditor.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
    searchEditor.setColour (juce::TextEditor::shadowColourId, juce::Colours::transparentBlack);
    searchEditor.setColour (juce::TextEditor::textColourId, Theme::text());
    searchEditor.setColour (juce::TextEditor::highlightColourId, Theme::accent().withAlpha (0.20f));
    searchEditor.setColour (juce::TextEditor::highlightedTextColourId, Theme::text());
    searchEditor.setColour (juce::CaretComponent::caretColourId, Theme::accent());
    searchEditor.onTextChange = [this]
    {
        if (onSearchTextChanged != nullptr)
            onSearchTextChanged (searchEditor.getText());
    };
    searchEditor.onEscapeKey = [this]
    {
        searchEditor.clear();
    };
}

void SearchHeader::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (juce::Colours::black.withAlpha (0.08f));
    g.fillRoundedRectangle (bounds.translated (0.0f, 2.0f), 18.0f);

    g.setColour (Theme::panel());
    g.fillRoundedRectangle (bounds, 18.0f);

    const auto focused = searchEditor.hasKeyboardFocus (true);
    const auto outline = focused ? Theme::focusRing().withAlpha (0.60f)
                                 : Theme::hairline().withAlpha (0.70f);
    g.setColour (outline);
    g.drawRoundedRectangle (bounds, 18.0f, 1.0f);

    const auto iconCentre = juce::Point<float> (19.0f, getHeight() * 0.5f);
    const auto ringRadius = 5.0f;
    g.setColour (focused ? Theme::accentSoft().withAlpha (0.95f) : Theme::textMuted().withAlpha (0.90f));
    g.drawEllipse (juce::Rectangle<float> (iconCentre.x - ringRadius,
                                           iconCentre.y - ringRadius,
                                           ringRadius * 2.0f,
                                           ringRadius * 2.0f),
                   1.7f);

    juce::Path handle;
    handle.startNewSubPath (iconCentre.x + ringRadius - 1.2f, iconCentre.y + ringRadius - 1.2f);
    handle.lineTo (iconCentre.x + ringRadius + 3.2f, iconCentre.y + ringRadius + 3.2f);
    g.strokePath (handle, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void SearchHeader::resized()
{
    searchEditor.setBounds (getLocalBounds().reduced (12, 7).withTrimmedLeft (22));
}

void SearchHeader::clear()
{
    searchEditor.clear();
}

juce::String SearchHeader::getText() const
{
    return searchEditor.getText();
}

juce::TextEditor& SearchHeader::getEditor() noexcept
{
    return searchEditor;
}

GuitarStemSplitAudioProcessorEditor::GuitarStemSplitAudioProcessorEditor (GuitarStemSplitAudioProcessor& p)
    : AudioProcessorEditor (&p),
      audioProcessor (p),
      progressBar (progressValue),
      realtimeStretchSource (previewTransport, stemsMixer)
{
    setLookAndFeel (&lookAndFeel);
    setWantsKeyboardFocus (true);
    previewFormatManager.registerBasicFormats();
    previewReadThread.startThread (juce::Thread::Priority::normal);
    setResizable (true, false);
    setResizeLimits (1120, 700, 1920, 1200);

    titleLabel.setText ("Guitar Stem Split", juce::dontSendNotification);
    titleLabel.setFont (Theme::headlineFont (34.0f));
    titleLabel.setColour (juce::Label::textColourId, Theme::text());
    addAndMakeVisible (titleLabel);

    subtitleLabel.setText (Strings::tr ("Standalone separation workstation for stem extraction and guitar-focused detail workflows"),
                           juce::dontSendNotification);
    styleLabel (subtitleLabel, 16.0f, Theme::textMuted());
    addAndMakeVisible (subtitleLabel);

    styleLabel (leftPanelTitleLabel, 16.f, Theme::text());
    styleLabel (centerPanelTitleLabel, 16.f, Theme::text());
    styleLabel (rightPanelTitleLabel, 16.f, Theme::text());
    styleLabel (inputPathLabel, 15.0f, Theme::text());
    styleLabel (outputPathLabel, 15.0f, Theme::text());
    styleLabel (waveformMetaLabel, 11.0f, Theme::accentSoft());
    styleLabel (waveformHintLabel, 11.0f, Theme::textMuted());
    styleLabel (stemsTitleLabel, 11.5f, Theme::accentSoft());
    styleLabel (stemsHintLabel, 11.0f, Theme::textMuted());
    styleLabel (statusLabel, 15.0f, Theme::text());
    styleLabel (stepsLabel, 13.0f, Theme::textMuted());
    styleLabel (manifestLabel, 14.0f, Theme::textMuted());
    styleLabel (monitorLabel, 15.0f, Theme::textMuted(), juce::Justification::centredRight);
    styleLabel (mvsepInfoLabel, 14.0f, Theme::textMuted());
    styleLabel (settingsPathLabel, 14.0f, Theme::textMuted(), juce::Justification::topLeft);
    styleLabel (settingsAudioLabel, 14.0f, Theme::textMuted(), juce::Justification::topLeft);
    styleLabel (settingsHintLabel, 13.0f, Theme::textMuted(), juce::Justification::topLeft);
    styleLabel (summaryTitleLabel, 13.0f, Theme::accent());
    styleLabel (errorTitleLabel, 13.0f, Theme::danger());
    styleLabel (historyDetailLabel, 14.0f, Theme::textMuted());
    styleLabel (resultDetailLabel, 14.0f, Theme::text(), juce::Justification::topLeft);
    styleLabel (errorDetailLabel, 14.0f, Theme::danger(), juce::Justification::topLeft);
    styleLabel (transportStatusLabel, 12.0f, Theme::textMuted());
    styleLabel (transportTimeLabel, 16.0f, Theme::text());
    styleLabel (playbackSpeedLabel, 11.0f, Theme::textMuted());
    styleLabel (transposeLabel, 11.0f, Theme::textMuted());
    styleLabel (bpmLabel, 11.0f, Theme::textMuted());
    styleLabel (beatOffsetLabel, 11.0f, Theme::textMuted());
    styleLabel (beatGroupLabel, 11.0f, Theme::textMuted());
    styleLabel (masterVolumeLabel, 11.0f, Theme::textMuted());
    styleLabel (emptyTrackStateLabel, 14.0f, Theme::textMuted(), juce::Justification::centred);

    leftPanelTitleLabel.setText ("Source", juce::dontSendNotification);
    centerPanelTitleLabel.setText ("Separation Status", juce::dontSendNotification);
    rightPanelTitleLabel.setText ("Transport & Actions", juce::dontSendNotification);
    inputPathLabel.setText (Strings::tr ("No source file selected"), juce::dontSendNotification);
    outputPathLabel.setText (Strings::tr ("No export folder selected"), juce::dontSendNotification);
    waveformMetaLabel.setText ("Original track preview", juce::dontSendNotification);
    waveformHintLabel.setText ("Drop audio here, click or drag to seek, use [ ] for loops, and Alt-drag to align the beat grid.", juce::dontSendNotification);
    stemsTitleLabel.setText (Strings::get ("stems.title", "Stems multi-track view"), juce::dontSendNotification);
    stemsHintLabel.setText ("Separated stems will appear here after a successful run.", juce::dontSendNotification);
    statusLabel.setText (Strings::get ("status.ready", "Ready for offline separation"), juce::dontSendNotification);
    stepsLabel.setText ("Steps will appear here during processing.", juce::dontSendNotification);
    manifestLabel.setText ("Manifest will be written after a successful run.", juce::dontSendNotification);
    monitorLabel.setText ("Stereo pass-through stays active while exporting.", juce::dontSendNotification);
    mvsepInfoLabel.setText ("MVSep Credits: not loaded yet. Click Refresh MVSep.", juce::dontSendNotification);
    settingsPathLabel.setText ("Default export path: follows the source file folder.", juce::dontSendNotification);
    settingsAudioLabel.setText ("Audio engine: CoreAudio standalone host.", juce::dontSendNotification);
    settingsHintLabel.setText ("Settings here establish the shell for deeper token, path, and device controls in later sprints.", juce::dontSendNotification);
    summaryTitleLabel.setText ("Live Summary", juce::dontSendNotification);
    errorTitleLabel.setText ("Errors", juce::dontSendNotification);
    historyDetailLabel.setText ("History details will appear here.", juce::dontSendNotification);
    resultDetailLabel.setText ("Live summary appears here while a task is running.", juce::dontSendNotification);
    errorDetailLabel.setText ("No errors.", juce::dontSendNotification);
    transportStatusLabel.setText (Strings::get ("transport.idle", "Transport idle"), juce::dontSendNotification);
    transportTimeLabel.setText ("00:00 / 00:00", juce::dontSendNotification);
    playbackSpeedLabel.setText (Strings::get ("transport.speed", "Playback Speed"), juce::dontSendNotification);
    transposeLabel.setText (Strings::get ("transport.key_shift", "Key Shift"), juce::dontSendNotification);
    bpmLabel.setText ("BPM", juce::dontSendNotification);
    beatOffsetLabel.setText ("Offset", juce::dontSendNotification);
    beatGroupLabel.setText ("Group", juce::dontSendNotification);
    masterVolumeLabel.setText (Strings::get ("transport.master_vol", "MASTER VOL"), juce::dontSendNotification);
    emptyTrackStateLabel.setText ("No songs processed yet. Click + to start.", juce::dontSendNotification);

    addAndMakeVisible (leftPanelTitleLabel);
    addAndMakeVisible (centerPanelTitleLabel);
    addAndMakeVisible (rightPanelTitleLabel);
    addAndMakeVisible (inputPathLabel);
    addAndMakeVisible (outputPathLabel);
    addAndMakeVisible (waveformMetaLabel);
    addAndMakeVisible (waveformHintLabel);
    addAndMakeVisible (stemsTitleLabel);
    addAndMakeVisible (stemsHintLabel);
    addAndMakeVisible (statusLabel);
    addAndMakeVisible (stepsLabel);
    addAndMakeVisible (manifestLabel);
    addAndMakeVisible (monitorLabel);
    addAndMakeVisible (mvsepInfoLabel);
    addAndMakeVisible (settingsPathLabel);
    addAndMakeVisible (settingsAudioLabel);
    addAndMakeVisible (settingsHintLabel);
    addAndMakeVisible (summaryTitleLabel);
    addAndMakeVisible (errorTitleLabel);
    addAndMakeVisible (historyDetailLabel);
    addAndMakeVisible (resultDetailLabel);
    addAndMakeVisible (errorDetailLabel);
    addAndMakeVisible (transportStatusLabel);
    addAndMakeVisible (transportTimeLabel);
    addAndMakeVisible (playbackSpeedLabel);
    addAndMakeVisible (transposeLabel);
    addAndMakeVisible (bpmLabel);
    addAndMakeVisible (beatOffsetLabel);
    addAndMakeVisible (beatGroupLabel);
    addAndMakeVisible (masterVolumeLabel);
    addAndMakeVisible (emptyTrackStateLabel);
    originalWaveformView.setWaveformAppearance (Theme::accent(), 0.85f, 0.90f);
    originalWaveformView.setShowContainerChrome (false);
    originalWaveformView.setShowOutline (false);
    originalWaveformView.setPlayheadGlowEnabled (false);
    addAndMakeVisible (originalWaveformView);

    styleButton (addSongButton, Theme::panelRaised().interpolatedWith (Theme::accent(), 0.08f), Theme::text());
    addSongButton.setButtonText (Strings::get ("button.add_song", "+ Add Song To Split"));
    addAndMakeVisible (addSongButton);
    styleButton (importLinkButton, Theme::panelAlt(), Theme::textMuted());
    importLinkButton.onClick = [this] { showUrlImportDialog(); };
    addAndMakeVisible (importLinkButton);

    searchHeader.onSearchTextChanged = [this] (const juce::String& text)
    {
        updateFilter (text);
    };
    addAndMakeVisible (searchHeader);

    trackListBox.setModel (this);
    trackListBox.setRowHeight (66);
    trackListBox.setMultipleSelectionEnabled (false);
    trackListBox.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    trackListBox.setColour (juce::ListBox::outlineColourId, juce::Colours::transparentBlack);
    trackListBox.setOutlineThickness (0);
    trackListBox.setMacLikeScrollTuning (7, 154.0f, 0.024f);
    if (auto* viewport = trackListBox.getViewport())
    {
        auto& scrollBar = viewport->getVerticalScrollBar();
        styleVerticalScrollBar (scrollBar, 0.34f);
    }
    addAndMakeVisible (trackListBox);

    stemsViewport.setViewedComponent (&stemsViewportContent, false);
    stemsViewport.setScrollBarsShown (true, false);
    stemsViewport.setMacLikeScrollTuning (8, 16, 188.0f, 0.020f);
    styleVerticalScrollBar (stemsViewport.getVerticalScrollBar(), 0.30f);
    addAndMakeVisible (stemsViewport);

    for (int i = 0; i < 8; ++i)
    {
        auto* lane = stemLanes.add (new StemLaneView());
        lane->setVisible (false);
        stemsViewportContent.addAndMakeVisible (lane);
        const auto laneIndex = i;
        lane->onSelectionRequested = [this, laneIndex] (juce::ModifierKeys modifiers)
        {
            handleStemLaneSelectionRequest (laneIndex, modifiers);
        };
        lane->onSoloChanged = [this, laneIndex] (bool soloed)
        {
            if (laneIndex < (int) stemTrackStates.size())
                applyGroupedStemSoloState (laneIndex, soloed);
        };
        lane->onMuteChanged = [this, laneIndex] (bool muted)
        {
            if (laneIndex < (int) stemTrackStates.size())
                applyGroupedStemMuteState (laneIndex, muted);
        };
        lane->onVolumeChanged = [this, laneIndex] (double newVolume)
        {
            if (laneIndex >= (int) stemTrackStates.size())
                return;
            auto& state = stemTrackStates[(size_t) laneIndex];
            state.volume = newVolume;
            if (state.transport != nullptr)
            {
                const juce::ScopedLock sl (practicePlayback.getLock());
                state.transport->setGain ((float) newVolume);
            }
            if (activateStemMix (laneIndex))
            {
                updateStemMixControls();
                rebuildStemMonitorInputs();
                refreshPreviewState();
            }
            workspaceDirty = true;
        };
        lane->onDragRequested = [this, laneIndex]
        {
            beginGroupedStemDrag (laneIndex);
        };
    }

    for (auto* button : { &separationTabButton, &historyTabButton, &settingsTabButton })
        addAndMakeVisible (*button);
    separationTabButton.setButtonText (Strings::get ("tab.separation", "Separation"));
    historyTabButton.setButtonText (Strings::get ("tab.history", "History"));
    settingsTabButton.setButtonText (Strings::get ("tab.settings", "Settings"));

    styleButton (chooseInputButton, Theme::panelAlt(), Theme::text());
    styleButton (chooseOutputButton, Theme::panelAlt(), Theme::text());
    styleButton (runButton, Theme::panelRaised().interpolatedWith (Theme::accent(), 0.10f), Theme::text());
    styleButton (openOutputButton, Theme::panelAlt(), Theme::text());
    styleButton (openLogButton, Theme::panelAlt(), Theme::text());
    styleButton (openHistoryOutputButton, Theme::panelAlt(), Theme::text());
    styleButton (openHistoryLogButton, Theme::panelAlt(), Theme::text());
    styleButton (openHistoryManifestButton, Theme::panelAlt(), Theme::text());
    styleButton (refreshMvsepButton, Theme::panelAlt(), Theme::text());
    styleButton (audioSettingsButton, Theme::panelAlt(), Theme::text());
    styleButton (ultraButton, Theme::panelRaised().interpolatedWith (Theme::accent(), 0.08f), Theme::text());
    styleButton (balancedButton, Theme::panelAlt(), Theme::text());
    styleButton (fasterButton, Theme::panelAlt(), Theme::text());
    styleButton (localButton, Theme::panelRaised().interpolatedWith (Theme::accent(), 0.08f), Theme::text());
    styleButton (mvsepButton, Theme::panelAlt(), Theme::text());
    styleButton (speed35Button, Theme::panelAlt(), Theme::textMuted());
    styleButton (speed50Button, Theme::panelAlt(), Theme::textMuted());
    styleButton (speed75Button, Theme::panelAlt(), Theme::textMuted());
    styleButton (speed85Button, Theme::panelAlt(), Theme::textMuted());
    styleButton (speed100Button, Theme::panelRaised().interpolatedWith (Theme::accent(), 0.08f), Theme::text());

    separationTabButton.onClick = [this] { setActiveTab (EditorTab::separation); };
    historyTabButton.onClick = [this] { setActiveTab (EditorTab::history); };
    settingsTabButton.onClick = [this] { setActiveTab (EditorTab::settings); };
    addSongButton.onClick = [this] { showSplitConfigurationDialog(); };

    for (auto* button : { &chooseInputButton, &chooseOutputButton, &runButton, &openOutputButton,
                          &openLogButton, &openHistoryOutputButton, &openHistoryLogButton, &openHistoryManifestButton,
                          &refreshMvsepButton, &audioSettingsButton, &ultraButton, &balancedButton, &fasterButton, &localButton, &mvsepButton,
                          &speed35Button, &speed50Button, &speed75Button, &speed85Button, &speed100Button })
        addAndMakeVisible (*button);

    for (auto* button : { &previewPlayButton, &previewStopButton, &previewLoopButton, &previewReturnButton })
        addAndMakeVisible (*button);

    previewPlayButton.getProperties().set ("primaryAction", true);
    previewPlayButton.setColour (juce::TextButton::buttonColourId, Theme::panelRaised().interpolatedWith (Theme::accent(), 0.14f));
    previewPlayButton.setColour (juce::TextButton::buttonOnColourId, Theme::panelRaised().interpolatedWith (Theme::accent(), 0.14f));
    previewPlayButton.setIconColours (Theme::text(), Theme::text());
    previewPlayButton.setAlternateIcon (BinaryData::icon_pause_svg, BinaryData::icon_pause_svgSize);
    previewPlayButton.setTooltip ("Play or pause the preview (Space)");

    previewStopButton.setColour (juce::TextButton::buttonColourId, Theme::panelAlt());
    previewStopButton.setColour (juce::TextButton::buttonOnColourId, Theme::panelAlt());
    previewStopButton.setIconColours (Theme::text().withAlpha (0.92f), Theme::text());
    previewStopButton.setTooltip ("Stop");

    previewLoopButton.setColour (juce::TextButton::buttonColourId, Theme::panelAlt());
    previewLoopButton.setColour (juce::TextButton::buttonOnColourId, Theme::panelRaised().interpolatedWith (Theme::accent(), 0.12f));
    previewLoopButton.setIconColours (Theme::text().withAlpha (0.92f), Theme::accentSoft());
    previewLoopButton.setTooltip ("Toggle loop for the selected range");

    previewReturnButton.setColour (juce::TextButton::buttonColourId, Theme::panelAlt());
    previewReturnButton.setColour (juce::TextButton::buttonOnColourId, Theme::panelAlt());
    previewReturnButton.setIconColours (Theme::text().withAlpha (0.92f), Theme::text());
    previewReturnButton.setTooltip ("Return to start");

    runButton.getProperties().set ("primaryAction", true);
    addChildComponent (cancelButton);
    styleButton (cancelButton, Theme::panelRaised(), Theme::danger());

    for (auto* combo : { &outputFormatBox, &mp3BitrateBox, &processModeBox, &historyBox, &transposeBox })
        addAndMakeVisible (*combo);

    bypassToggle.setColour (juce::ToggleButton::textColourId, Theme::textMuted());
    addAndMakeVisible (bypassToggle);
    metronomeToggle.setColour (juce::ToggleButton::textColourId, Theme::textMuted());
    metronomeToggle.setTooltip ("Click track at the detected song BPM (available after a run).");
    metronomeToggle.setButtonText (Strings::get ("transport.metronome", "Click"));
    addAndMakeVisible (metronomeToggle);
    countInToggle.setColour (juce::ToggleButton::textColourId, Theme::textMuted());
    countInToggle.setTooltip ("Count in one bar before playback starts.");
    countInToggle.setButtonText (Strings::get ("transport.count_in", "Count-in"));
    addAndMakeVisible (countInToggle);
    keepIntermediateToggle.setColour (juce::ToggleButton::textColourId, Theme::textMuted());
    writeManifestToggle.setColour (juce::ToggleButton::textColourId, Theme::textMuted());
    exportDebugToggle.setColour (juce::ToggleButton::textColourId, Theme::textMuted());
    addAndMakeVisible (keepIntermediateToggle);
    addAndMakeVisible (writeManifestToggle);
    addAndMakeVisible (exportDebugToggle);

    outputGainSlider.setRange (-60.0, 12.0, 0.1);
    outputGainSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    outputGainSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    outputGainSlider.setTextValueSuffix (" dB");
    outputGainSlider.setNumDecimalPlacesToDisplay (1);
    outputGainSlider.setDoubleClickReturnValue (true, 0.0);
    outputGainSlider.setMouseDragSensitivity (220);
    outputGainSlider.setColour (juce::Slider::trackColourId, Theme::accentSoft());
    outputGainSlider.setColour (juce::Slider::backgroundColourId, juce::Colours::white.withAlpha (0.08f));
    outputGainSlider.setColour (juce::Slider::thumbColourId, Theme::accentSoft());
    outputGainSlider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    outputGainSlider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    outputGainSlider.setColour (juce::Slider::textBoxTextColourId, Theme::text());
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

    for (int semitones = -12; semitones <= 12; ++semitones)
        transposeBox.addItem (semitones > 0 ? "+" + juce::String (semitones) : juce::String (semitones), semitones + 13);
    transposeBox.setSelectedId (13, juce::dontSendNotification);
    transposeBox.onChange = [this]
    {
        const auto value = transposeBox.getText().getIntValue();
        if (value == selectedTransposeSemiTones)
            return;
        selectedTransposeSemiTones = value;
        workspaceDirty = true;
        requestPitchPreservedPreviewRate (selectedPlaybackRate);
    };

    const auto styleTempoEditor = [this] (juce::TextEditor& editor, const juce::String& tooltip,
                                          const juce::String& allowed, int maxLength)
    {
        editor.setInputRestrictions (maxLength, allowed);
        editor.setFont (Theme::bodyFont (12.5f));
        editor.setJustification (juce::Justification::centred);
        editor.setTooltip (tooltip);
        editor.setColour (juce::TextEditor::backgroundColourId, Theme::panel());
        editor.setColour (juce::TextEditor::outlineColourId, Theme::hairline().withAlpha (0.72f));
        editor.setColour (juce::TextEditor::focusedOutlineColourId, Theme::focusRing().withAlpha (0.82f));
        editor.setColour (juce::TextEditor::textColourId, Theme::text());
        editor.setColour (juce::TextEditor::highlightColourId, Theme::accent().withAlpha (0.18f));
        editor.setColour (juce::TextEditor::highlightedTextColourId, Theme::text());
        editor.onFocusLost = [this] { applyTempoEditors(); };
        editor.onReturnKey = [this] { applyTempoEditors(); };
    };
    styleTempoEditor (bpmEditor, Strings::tr ("Tempo override in BPM (leave empty to use the detected value)."), "0123456789", 3);
    styleTempoEditor (beatOffsetEditor, Strings::tr ("Beat-grid offset in milliseconds, e.g. -120."), "-0123456789", 5);
    styleTempoEditor (beatGroupEditor, Strings::tr ("Beat grouping, e.g. 4 or 3+2+2. Group starts get accented clicks."), "0123456789+", 17);
    addAndMakeVisible (bpmEditor);
    addAndMakeVisible (beatOffsetEditor);
    addAndMakeVisible (beatGroupEditor);

    // Live validation: flag an unparseable pattern immediately instead of
    // waiting for the focus-lost revert.
    beatGroupEditor.onTextChange = [this]
    {
        const auto text = beatGroupEditor.getText().trim();
        const auto valid = text.isEmpty() || ! parseBeatGroupPatternText (text).empty();
        beatGroupEditor.setColour (juce::TextEditor::textColourId,
                                   valid ? Theme::text() : Theme::danger());
    };

    for (const auto* preset : { "4", "3", "3+2", "2+3", "3+3", "3+2+2", "2+2+3", "3+3+3" })
        beatGroupPresetBox.addItem (juce::CharPointer_ASCII (preset), beatGroupPresetBox.getNumItems() + 1);
    beatGroupPresetBox.setTooltip (Strings::tr ("Common beat-group presets; the field also accepts custom patterns like 2+2+3."));
    beatGroupPresetBox.onChange = [this]
    {
        if (beatGroupPresetBox.getSelectedId() == 0)
            return;
        beatGroupEditor.setText (beatGroupPresetBox.getText(), juce::dontSendNotification);
        applyTempoEditors();
    };
    addAndMakeVisible (beatGroupPresetBox);

    bpmTapButton.setColour (juce::TextButton::buttonColourId, Theme::panelAlt());
    bpmTapButton.setColour (juce::TextButton::buttonOnColourId, Theme::panelAlt().brighter (0.08f));
    bpmTapButton.setColour (juce::TextButton::textColourOffId, Theme::text());
    bpmTapButton.setColour (juce::TextButton::textColourOnId, Theme::text());
    bpmTapButton.setTooltip (Strings::tr ("Tap in time with the music to set the tempo."));
    bpmTapButton.onClick = [this]
    {
        const auto now = juce::Time::getMillisecondCounter();
        if (! bpmTapTimestamps.empty() && now - bpmTapTimestamps.back() > 2500u)
            bpmTapTimestamps.clear();
        bpmTapTimestamps.push_back (now);
        if (bpmTapTimestamps.size() > 6)
            bpmTapTimestamps.pop_front();
        if (bpmTapTimestamps.size() < 2)
            return;

        const auto spanMs = bpmTapTimestamps.back() - bpmTapTimestamps.front();
        const auto intervals = bpmTapTimestamps.size() - 1;
        if (spanMs == 0)
            return;

        activeMetronomeBpm = juce::jlimit (30.0, 300.0, 60000.0 * (double) intervals / (double) spanMs);
        metronomeSource.setTempo (juce::jmax (30.0, activeMetronomeBpm));
        workspaceDirty = true;
        refreshMetronomeControls();
        refreshTempoEditors();
    };
    addAndMakeVisible (bpmTapButton);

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
    metronomeToggle.onClick = [this]
    {
        metronomeEnabled = metronomeToggle.getToggleState();
        workspaceDirty = true;
        if (! metronomeEnabled)
            metronomeSource.stop();
        syncMetronomeToPlaybackState();
        refreshMetronomeControls();
    };
    countInToggle.onClick = [this] { countInEnabled = countInToggle.getToggleState(); workspaceDirty = true; };

    clickVolumeSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    clickVolumeSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    clickVolumeSlider.setRange (0.0, 1.5, 0.01);
    clickVolumeSlider.setValue (1.0, juce::dontSendNotification);
    clickVolumeSlider.setTooltip (Strings::tr ("Click volume (0-150%)."));
    clickVolumeSlider.setColour (juce::Slider::trackColourId, Theme::accentSoft());
    clickVolumeSlider.setColour (juce::Slider::backgroundColourId, juce::Colours::white.withAlpha (0.08f));
    clickVolumeSlider.setColour (juce::Slider::thumbColourId, Theme::accentSoft());
    clickVolumeSlider.setMouseDragSensitivity (120);
    clickVolumeSlider.onValueChange = [this]
    {
        activeClickVolume = clickVolumeSlider.getValue();
        metronomeSource.setClickVolume (activeClickVolume);
        workspaceDirty = true;
    };
    addAndMakeVisible (clickVolumeSlider);

    chooseInputButton.onClick = [this] { launchInputChooser(); };
    chooseOutputButton.onClick = [this] { launchOutputChooser(); };
    previewPlayButton.onClick = [this]
    {
        if (practicePlayback.isRunning())
        {
            previewStopButton.onClick();
            return;
        }
        ensureStandaloneAudioDeviceReady();
        if (previewReaderSource != nullptr || shouldMonitorStems())
            startPreviewPlayback();
    };
    previewStopButton.onClick = [this]
    {
        practicePlayback.stop();
        metronomeSource.stop();
        refreshPreviewState();
        saveWorkspaceStateNow();
    };
    previewLoopButton.onClick = [this]
    {
        loopEnabled = ! loopEnabled && loopEndSeconds > loopStartSeconds;
        workspaceDirty = true;
        refreshPreviewState();
    };
    previewReturnButton.onClick = [this]
    {
        setAllPreviewPositions (0.0);
        refreshPreviewState();
    };
    speed35Button.onClick = [this] { requestPitchPreservedPreviewRate (0.35); };
    speed50Button.onClick = [this] { requestPitchPreservedPreviewRate (0.50); };
    speed75Button.onClick = [this] { requestPitchPreservedPreviewRate (0.75); };
    speed85Button.onClick = [this] { requestPitchPreservedPreviewRate (0.85); };
    speed100Button.onClick = [this] { requestPitchPreservedPreviewRate (1.0); };
    runButton.onClick = [this] { showSplitConfigurationDialog(); };
    cancelButton.setButtonText (Strings::tr ("Cancel"));
    cancelButton.onClick = [this]
    {
        cancelButton.setEnabled (false);
        cancelButton.setButtonText (Strings::tr ("Cancelling…"));
        audioProcessor.cancelCurrentJob();
    };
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
    audioSettingsButton.onClick = [this] { openStandaloneAudioSettings(); };
    ultraButton.onClick = [this] { audioProcessor.setSelectedPreset ("ultra-clean"); setPresetButtonState(); };
    balancedButton.onClick = [this] { audioProcessor.setSelectedPreset ("balanced"); setPresetButtonState(); };
    fasterButton.onClick = [this] { audioProcessor.setSelectedPreset ("faster"); setPresetButtonState(); };
    localButton.onClick = [this]
    {
        audioProcessor.setSelectedModelPreset ("default");
        audioProcessor.setSelectedProcessMode ("stems-only");
        audioProcessor.setSelectedGuitarSplitter ("local");
        setWorkflowButtonState();
        runButton.setButtonText (runActionLabel ("stems-only", "local", audioProcessor.getSelectedModelPreset()));
        statusLabel.setText (Strings::tr ("Workflow selected: 6 stems only. No MVSep credits will be used."), juce::dontSendNotification);
    };
    mvsepButton.onClick = [this]
    {
        audioProcessor.setSelectedModelPreset ("default");
        audioProcessor.setSelectedProcessMode ("full");
        audioProcessor.setSelectedGuitarSplitter ("mvsep");
        setWorkflowButtonState();
        runButton.setButtonText (runActionLabel ("full", "mvsep", audioProcessor.getSelectedModelPreset()));
        statusLabel.setText (Strings::tr ("Workflow selected: 6 stems plus MVSep lead/rhythm split. This will use MVSep credits."), juce::dontSendNotification);
    };

    originalWaveformView.onSeekRequested = [this] (double targetSeconds)
    {
        setAllPreviewPositions (targetSeconds);
        refreshPreviewState();
    };
    originalWaveformView.onLoopRegionChanged = [this] (double startSeconds, double endSeconds)
    {
        loopStartSeconds = startSeconds;
        loopEndSeconds = endSeconds;
        loopEnabled = loopEndSeconds - loopStartSeconds >= 0.01;
        workspaceDirty = true;
        refreshTransportButtons();
        refreshPreviewState();
    };
    originalWaveformView.onBeatGridOffsetChanged = [this] (double newOffsetSeconds)
    {
        if (std::abs (newOffsetSeconds - activeBeatOffsetSeconds) <= 0.0005)
            return;
        activeBeatOffsetSeconds = newOffsetSeconds;
        metronomeSource.setBeatOffsetSeconds (newOffsetSeconds);
        workspaceDirty = true;
        if (! beatOffsetEditor.hasKeyboardFocus (true))
            beatOffsetEditor.setText (juce::String (juce::roundToInt (newOffsetSeconds * 1000.0)),
                                      juce::dontSendNotification);
    };

    gainAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        audioProcessor.getValueTreeState(), "outputGain", outputGainSlider);
    bypassAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        audioProcessor.getValueTreeState(), "bypass", bypassToggle);
    bypassToggle.onClick = [this]
    {
        applyStandalonePreviewGain();
    };
    outputGainSlider.onValueChange = [this]
    {
        applyStandalonePreviewGain();
    };

    audioProcessor.getBackendBridge().addListener (this);
    cachedStatus = audioProcessor.getBackendBridge().getStatus();
    setPresetButtonState();
    setWorkflowButtonState();
    runButton.setButtonText (
        runActionLabel (
            audioProcessor.getSelectedProcessMode(),
            audioProcessor.getSelectedGuitarSplitter(),
            audioProcessor.getSelectedModelPreset()
        )
    );
    for (auto* b : { &openHistoryManifestButton, &openHistoryLogButton, &openHistoryOutputButton })
        b->setEnabled (false);
    // A host can close and reopen the editor without destroying the processor.
    // Reconnect the pending row to that processor's job, never to a path match.
    if (cachedStatus.running)
    {
        TrackMetadata item;
        item.id = cachedStatus.jobId;
        item.filePath = cachedStatus.inputFile.getFullPathName();
        item.title = cachedStatus.inputFile.getFileNameWithoutExtension();
        item.outputDirectory = cachedStatus.outputDirectory.getFullPathName();
        item.status = "Processing";
        pendingTrack = item;
        selectedTrackId = item.id;
    }
    else
    {
        preferredTrackFilePath = audioProcessor.getSelectedInputFile().getFullPathName();
        preferredTrackOutputDirectory = audioProcessor.getSelectedOutputDirectory().getFullPathName();
    }
    refreshHistory (true);
    refreshSettingsSummary();
    refreshTabState();
    refreshTrackLibrary (true);
    refreshTransportButtons();
    refreshSpeedButtons();
    refreshTransposeBox();
    refreshMetronomeControls();
    refreshUi();
    localiseStaticUi();
    for (auto* button : { &originalButton, &guitarButton, &backingButton, &mixButton,
                          &detailsButton, &markAButton, &markBButton, &resetButton, &exportButton })
    {
        addAndMakeVisible (button);
        styleButton (*button, Theme::panelRaised(), Theme::text());
        button->setColour (juce::TextButton::buttonOnColourId, Theme::accentSoft());
        button->setColour (juce::TextButton::textColourOnId, Theme::background());
    }
    originalButton.setButtonText (Strings::tr ("Original"));
    guitarButton.setButtonText (Strings::tr ("Guitar only"));
    backingButton.setButtonText (Strings::tr ("Backing track"));
    mixButton.setButtonText (Strings::tr ("Mix"));
    resetButton.setButtonText (Strings::tr ("Reset practice"));
    bpmTapButton.setButtonText (Strings::tr ("Tap"));
    markAButton.setButtonText ("A [");
    markBButton.setButtonText ("B ]");
    exportButton.setButtonText (Strings::tr ("Export…"));
    originalButton.onClick = [this] { selectMonitorMode (MonitorMode::original); };
    guitarButton.onClick = [this] { selectMonitorMode (MonitorMode::guitar); };
    backingButton.onClick = [this] { selectMonitorMode (MonitorMode::backing); };
    mixButton.onClick = [this] { selectMonitorMode (MonitorMode::custom); };
    detailsButton.onClick = [this]
    {
        detailsExpanded = ! detailsExpanded;
        stemsViewport.setViewPosition (0, 0);
        refreshStemLanes();
    };
    markAButton.onClick = [this] { markLoopPoint (true); };
    markBButton.onClick = [this] { markLoopPoint (false); };
    resetButton.onClick = [this] { resetPracticeSettings(); };
    exportButton.onClick = [this] { exportPracticeFiles(); };
    addChildComponent (downloadsBox);
    downloadsBox.onChange = [this]
    {
        const int index = downloadsBox.getSelectedItemIndex();
        if (! juce::isPositiveAndBelow (index, downloadedPaths.size()))
            return;
        importAudioFile (juce::File (downloadedPaths[index]));
        showSplitConfigurationDialog();
        downloadsBox.setSelectedId (0, juce::dontSendNotification);
    };
    refreshDownloads();
    updateStatusText (cachedStatus);
    addChildComponent (clickVolumeLabel);
    clickVolumeLabel.setText (Strings::tr ("Level"), juce::dontSendNotification);
    for (auto* label : { &playbackSpeedLabel, &transposeLabel, &masterVolumeLabel, &beatOffsetLabel,
                         &beatGroupLabel, &clickVolumeLabel, &bpmLabel })
        styleLabel (*label, 14.f, Theme::textMuted(), juce::Justification::centred);
    styleLabel (statusLabel, 14.5f, Theme::textMuted());
    styleLabel (waveformMetaLabel, 20.f, Theme::text());
    styleLabel (transportTimeLabel, 15.5f, Theme::text());
    styleLabel (waveformHintLabel, 13.5f, Theme::textMuted(), juce::Justification::centredRight);
    styleLabel (stemsHintLabel, 16.f, Theme::textMuted(), juce::Justification::centred);
    beatOffsetLabel.setText (Strings::tr ("Offset ms"), juce::dontSendNotification);
    beatGroupLabel.setText (Strings::tr ("Group"), juce::dontSendNotification);
    masterVolumeLabel.setText (Strings::tr ("Master"), juce::dontSendNotification);
    playbackSpeedLabel.setText (Strings::tr ("Speed"), juce::dontSendNotification);
    separationTabButton.setButtonText (Strings::tr ("Practice"));
    styleButton (addSongButton, Theme::accent(), Theme::background());
    styleButton (chooseInputButton, Theme::accent(), Theme::background());
    styleButton (importLinkButton, Theme::panelRaised(), Theme::text());
    titleLabel.setFont (Theme::headlineFont (20.f));
    styleLabel (historyDetailLabel, 16.f, Theme::text(), juce::Justification::topLeft);
    refreshTabState();
    setSize (1440, 900);
    resized();
    lastPreviewBypassed = isStandalonePreviewBypassed();
    realtimeStretchSource.setInputSource (getDesiredPreviewAudioSource());
    realtimeStretchSource.setRate (selectedPlaybackRate);
    practicePlayback.onSeek = [this] (double seconds) { seekPreviewSources (seconds); };
    previewPlayer.setSource (&practicePlayback);
    outputGainSlider.onValueChange();
    configureStandaloneWindow();
    refreshPreviewState();
    startTimerHz (60);
}

GuitarStemSplitAudioProcessorEditor::~GuitarStemSplitAudioProcessorEditor()
{
    stopTimer();
    practicePlayback.stop();
    detachPreviewAudioCallbackIfNeeded();
    previewPlayer.setSource (nullptr);
    audioProcessor.getBackendBridge().removeListener (this);
    saveWorkspaceStateNow (true);
    // The mixer holds non-owning pointers. Remove them before the transports,
    // readers or their shared disk thread are destroyed.
    stemsMixer.removeAllInputs();
    stemTrackStates.clear();
    previewTransport.setSource (nullptr);
    previewReaderSource.reset();
    previewReadThread.stopThread (2000);
    setLookAndFeel (nullptr);
}

void GuitarStemSplitAudioProcessorEditor::parentHierarchyChanged()
{
    AudioProcessorEditor::parentHierarchyChanged();
    configureStandaloneWindow();
}

bool GuitarStemSplitAudioProcessorEditor::keyPressed (const juce::KeyPress& key)
{
    if (activeTab == EditorTab::separation && (key.getTextCharacter() == '[' || key.getTextCharacter() == ']'))
    {
        markLoopPoint (key.getTextCharacter() == '[');
        return true;
    }
    if (key == juce::KeyPress::spaceKey)
    {
        previewPlayButton.triggerClick();
        return true;
    }

    return juce::AudioProcessorEditor::keyPressed (key);
}

int GuitarStemSplitAudioProcessorEditor::getNumRows()
{
    return (int) displayTrackItems.size();
}

void GuitarStemSplitAudioProcessorEditor::paintListBoxItem (int rowNumber,
                                                            juce::Graphics& g,
                                                            int width,
                                                            int height,
                                                            bool rowIsSelected)
{
    if (! juce::isPositiveAndBelow (rowNumber, (int) displayTrackItems.size()))
        return;

    const auto& track = displayTrackItems[(size_t) rowNumber];
    paintTrackListRow (g, { 0, 0, width, height }, track, rowIsSelected, 54.0f);
}

juce::Component* GuitarStemSplitAudioProcessorEditor::refreshComponentForRow (int rowNumber,
                                                                              bool isRowSelected,
                                                                              juce::Component* existingComponentToUpdate)
{
    auto* rowComponent = dynamic_cast<TrackListRowComponent*> (existingComponentToUpdate);

    if (rowComponent == nullptr)
        rowComponent = new TrackListRowComponent();

    if (juce::isPositiveAndBelow (rowNumber, (int) displayTrackItems.size()))
    {
        rowComponent->update (displayTrackItems[(size_t) rowNumber],
                              isRowSelected,
                              [this] (const juce::String& trackId)
                              {
                                  deleteTrackEntry (trackId);
                              });
    }

    return rowComponent;
}

void GuitarStemSplitAudioProcessorEditor::selectedRowsChanged (int lastRowSelected)
{
    if (! juce::isPositiveAndBelow (lastRowSelected, (int) displayTrackItems.size()))
        return;

    selectedTrackId = displayTrackItems[(size_t) lastRowSelected].id;
    if (! activeTrackMetadata || activeTrackMetadata->id != selectedTrackId)
        loadTrackPreview (displayTrackItems[(size_t) lastRowSelected]);
    resized();
}

juce::String GuitarStemSplitAudioProcessorEditor::buildTrackKeyLabel (const TrackMetadata& track)
{
    return "KEY " + (track.key.isNotEmpty() ? track.key : "--");
}

juce::String GuitarStemSplitAudioProcessorEditor::buildTrackBpmLabel (const TrackMetadata& track)
{
    return "BPM " + (track.bpm.isNotEmpty() ? track.bpm : "--");
}

void GuitarStemSplitAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (Theme::background());
    auto panel = [&g] (juce::Rectangle<int> r, juce::Colour fill)
    {
        g.setColour (fill);
        g.fillRoundedRectangle (r.toFloat(), 10.f);
    };
    panel (sourcePanelBounds, Theme::panel());
    if (activeTab == EditorTab::separation)
    {
        panel (waveformBounds, Theme::panelAlt());
        if (chooseInputButton.isVisible())
        {
            // Six strings sit behind a pick-shaped mark in the drop target.
            const float x = (float) waveformBounds.getCentreX();
            const float y = (float) waveformBounds.getCentreY() - 82.f;
            if (dragActive)
            {
                g.setColour (Theme::accent().withAlpha (0.08f));
                g.fillRoundedRectangle (waveformBounds.toFloat(), 10.f);
                g.setColour (Theme::accent());
                g.drawRoundedRectangle (waveformBounds.toFloat().reduced (1.f), 10.f, 1.5f);
            }
            auto width = (float) waveformBounds.getWidth() * 0.42f;
            for (int index = 0; index < 6; ++index)
            {
                juce::Path curve;
                const auto offset = (float) index - 2.5f;
                for (int step = -200; step <= 200; ++step)
                {
                    const auto t = (float) step / 200.f;
                    const float envelope = std::exp (-10.f * t * t);
                    const float shape = std::sin (t * 13.f + offset * 0.35f) * 50.f * envelope;
                    const auto py = y + shape + offset * (7.f + envelope * 5.f);
                    if (step == -200)
                        curve.startNewSubPath (x - width, py);
                    else
                        curve.lineTo (x + t * width, py);
                }
                juce::ColourGradient gradient (Theme::accent().withAlpha (0.f), x - width, y,
                                               Theme::accent().withAlpha (0.f), x + width, y, false);
                gradient.addColour (0.50, Theme::accent().withAlpha (0.50f));
                g.setGradientFill (gradient);
                g.strokePath (curve, juce::PathStrokeType (1.2f));
            }
            juce::Path pick;
            pick.startNewSubPath (x, y - 44.f);
            pick.cubicTo (x + 62.f, y - 44.f, x + 53.f, y - 2.f, x + 10.f, y + 44.f);
            pick.quadraticTo (x, y + 55.f, x - 10.f, y + 44.f);
            pick.cubicTo (x - 53.f, y - 2.f, x - 62.f, y - 44.f, x, y - 44.f);
            g.setColour (Theme::accent());
            g.fillPath (pick);
            g.setColour (Theme::background());
            constexpr float heights[] { 12.f, 24.f, 41.f, 22.f, 30.f, 14.f };
            for (int i = 0; i < 6; ++i)
                g.fillRoundedRectangle (x - 20.f + 7.f * (float) i, y - 5.f - heights[i] / 2.f, 4.5f, heights[i], 2.f);
        }
        panel (transportCardBounds, Theme::panel());
        g.setColour (Theme::hairline().withAlpha (0.38f));
        g.fillRect (transportCardBounds.reduced (18, 0).withSizeKeepingCentre (transportCardBounds.getWidth() - 36, 1));
    }
    g.setColour (Theme::accent());
    constexpr int bars[] { 9, 21, 31, 16, 24, 11 };
    for (int i = 0; i < 6; ++i)
        g.fillRoundedRectangle ((float) (22 + i * 5), (float) headerBounds.getCentreY() - bars[i] * 0.5f,
                                3.f, (float) bars[i], 1.5f);
}

void GuitarStemSplitAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced (16, 10);
    if (area.isEmpty())
        return;
    juce::Array<juce::Component*> visible;
    auto place = [&] (juce::Component& c, juce::Rectangle<int> r)
    {
        visible.add (&c);
        c.setBounds (r);
    };
    auto take = [&] (juce::Rectangle<int>& row, juce::Component& c, int width, int gap = 5)
    {
        place (c, row.removeFromLeft (width));
        row.removeFromLeft (gap);
    };
    headerBounds = area.removeFromTop (49);
    auto header = headerBounds.reduced (0, 6);
    header.removeFromLeft (43);
    take (header, titleLabel, 222, 14);
    take (header, separationTabButton, 105);
    take (header, historyTabButton, 94);
    take (header, settingsTabButton, 94);
    area.removeFromTop (8);
    if (activeTab == EditorTab::separation)
    {
        place (exportButton, header.removeFromRight (114));
        header.removeFromRight (8);
        place (openOutputButton, header.removeFromRight (140));
        transportCardBounds = area.removeFromBottom (116);
        area.removeFromBottom (8);
        sourcePanelBounds = area.removeFromLeft (juce::jlimit (248, 310, getWidth() / 5));
        area.removeFromLeft (14);
        auto library = sourcePanelBounds.reduced (12, 12);
        place (leftPanelTitleLabel, library.removeFromTop (25));
        library.removeFromTop (6);
        auto actions = library.removeFromTop (38);
        take (actions, addSongButton, (actions.getWidth() * 55 / 100), 6);
        place (importLinkButton, actions);
        if (! downloadedPaths.isEmpty())
        {
            library.removeFromTop (8);
            place (downloadsBox, library.removeFromTop (34));
        }
        library.removeFromTop (12);
        place (searchHeader, library.removeFromTop (36));
        library.removeFromTop (8);
        place (trackListBox, library);
        emptyTrackStateLabel.setBounds (library.reduced (10).removeFromTop (88));
        if (displayTrackItems.empty())
            visible.add (&emptyTrackStateLabel);

        progressCardBounds = area.removeFromBottom (39);
        auto status = progressCardBounds.reduced (0, 4);
        if (cachedStatus.running)
        {
            place (cancelButton, status.removeFromRight (92));
            status.removeFromRight (6);
            place (progressBar, status.removeFromRight (175));
        }
        if (cachedStatus.logFile.existsAsFile())
            place (openLogButton, status.removeFromRight (100));
        place (statusLabel, status);

        if (previewReaderSource == nullptr && stemTrackStates.empty() && ! cachedStatus.running)
        {
            waveformBounds = area;
            const auto centre = area.getCentre();
            place (centerPanelTitleLabel, area.withSizeKeepingCentre (640, 43).withCentre (centre.translated (0, 13)));
            place (stemsHintLabel, area.withSizeKeepingCentre (640, 28).withCentre (centre.translated (0, 53)));
            place (chooseInputButton, area.withSizeKeepingCentre (200, 43).withCentre (centre.translated (0, 117)));
            place (waveformHintLabel, area.withSizeKeepingCentre (320, 26).withCentre (centre.translated (0, 162)));
            waveformHintLabel.setJustificationType (juce::Justification::centred);
        }
        else
        {
            waveformHintLabel.setJustificationType (juce::Justification::centredRight);
            auto title = area.removeFromTop (34);
            place (waveformHintLabel, title.removeFromRight (title.getWidth() / 2));
            place (waveformMetaLabel, title);
            area.removeFromTop (6);
            waveformBounds = area.removeFromTop (juce::jlimit (90, 156, getHeight() / 7));
            place (originalWaveformView, waveformBounds);
            area.removeFromTop (10);
            auto modes = area.removeFromTop (36);
            take (modes, originalButton, 92);
            take (modes, guitarButton, 114);
            take (modes, backingButton, 135);
            take (modes, mixButton, 84);
            if (stemTrackStates.size() > 2 && std::any_of (stemTrackStates.begin(), stemTrackStates.end(),
                    [] (const auto& st) { return st.stemName == "LEAD_GUITAR"; }))
                place (detailsButton, modes.removeFromRight (182));
            area.removeFromTop (9);
            stemsBounds = area;
            if (stemTrackStates.empty())
                place (stemsHintLabel, area);
            else
                place (stemsViewport, area);
            refreshStemLanes();

        }

        auto desk = transportCardBounds.reduced (14, 10);
        auto top = desk.removeFromTop (38);
        auto low = desk.removeFromBottom (36);
        take (top, previewReturnButton, 38);
        take (top, previewPlayButton, 42);
        take (top, previewStopButton, 38, 10);
        take (top, transportTimeLabel, 142);
        take (top, markAButton, 42);
        take (top, markBButton, 42);
        take (top, previewLoopButton, 40, 16);
        take (top, playbackSpeedLabel, 60);
        for (auto* b : { &speed35Button, &speed50Button, &speed75Button, &speed85Button, &speed100Button })
            take (top, *b, getWidth() > 1260 ? 62 : 53, 3);
        top.removeFromLeft (12);
        take (top, transposeLabel, 64);
        take (top, transposeBox, 98);
        place (resetButton, top.removeFromRight (126));
        take (low, metronomeToggle, 88);
        take (low, countInToggle, 97);
        take (low, clickVolumeLabel, 46, 0);
        take (low, clickVolumeSlider, juce::jlimit (90, 149, getWidth() / 11), 15);
        take (low, bpmLabel, 42, 2);
        take (low, bpmEditor, 60);
        take (low, bpmTapButton, 54, 12);
        take (low, beatOffsetLabel, 83);
        take (low, beatOffsetEditor, 64, 12);
        take (low, beatGroupLabel, 55, 3);
        take (low, beatGroupEditor, 70);
        take (low, beatGroupPresetBox, 85);
        auto master = low.removeFromRight (juce::jmin (low.getWidth(), 260));
        take (master, masterVolumeLabel, 67, 0);
        place (outputGainSlider, master);
    }
    else
    {
        sourcePanelBounds = area;
        auto page = area.reduced (36, 25);
        place (leftPanelTitleLabel, page.removeFromTop (38));
        page.removeFromTop (12);
        if (activeTab == EditorTab::history)
        {
            place (historyBox, page.removeFromTop (42));
            page.removeFromTop (18);
            auto actions = page.removeFromTop (38);
            take (actions, openHistoryOutputButton, 166);
            take (actions, openHistoryManifestButton, 166);
            take (actions, openHistoryLogButton, 166);
            page.removeFromTop (20);
            place (historyDetailLabel, page);
        }
        else
        {
            place (settingsPathLabel, page.removeFromTop (42));
            for (auto* toggle : { &writeManifestToggle, &keepIntermediateToggle, &exportDebugToggle })
                place (*toggle, page.removeFromTop (38));
            page.removeFromTop (20);
            place (rightPanelTitleLabel, page.removeFromTop (33));
            place (settingsAudioLabel, page.removeFromTop (39));
            if (audioProcessor.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
                place (audioSettingsButton, page.removeFromTop (38).removeFromLeft (192));
            else
                place (bypassToggle, page.removeFromTop (38));
            page.removeFromTop (20);
            place (centerPanelTitleLabel, page.removeFromTop (32));
            place (settingsHintLabel, page.removeFromTop (52));
            auto account = page.removeFromTop (40);
            take (account, refreshMvsepButton, 192, 15);
            place (mvsepInfoLabel, account);
        }
    }
    for (auto* c : getChildren())
        if (dynamic_cast<juce::ResizableCornerComponent*> (c) == nullptr && dynamic_cast<juce::ResizableBorderComponent*> (c) == nullptr)
            c->setVisible (visible.contains (c));
    repaint();
}

void GuitarStemSplitAudioProcessorEditor::timerCallback()
{
    if (! standaloneWindowConfigured && audioProcessor.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
        configureStandaloneWindow();

    // Full rate only while something actually animates; idle polling runs at
    // 15 Hz to keep the UI responsive without burning CPU.
    const auto needsFullRate = previewPlaybackActive || countInPending;
    const auto desiredTimerHz = needsFullRate ? 60 : 15;
    if (desiredTimerHz != currentTimerHz)
    {
        currentTimerHz = desiredTimerHz;
        startTimerHz (desiredTimerHz);
    }

    const auto now = juce::Time::getMillisecondCounter();
    if (workspaceDirty && (now - lastWorkspaceSaveAtMs) >= 1500u)
        saveWorkspaceStateNow();
    if (delayedTrackRefreshAtMs != 0 && now >= delayedTrackRefreshAtMs)
    {
        delayedTrackRefreshAtMs = 0;
        refreshTrackLibrary (true);
    }

    refreshPreviewState();

    const auto bypassed = isStandalonePreviewBypassed();
    if (bypassed != lastPreviewBypassed)
        applyStandalonePreviewGain();

    const auto scrollInteractionActive = trackListBox.isScrollInFlight (180)
                                      || stemsViewport.isScrollInFlight (180);

    if ((now - lastSlowUiRefreshMs) < 250u || scrollInteractionActive)
        return;

    lastSlowUiRefreshMs = now;

    const auto input = audioProcessor.getSelectedInputFile();
    inputPathLabel.setText (input.existsAsFile() ? input.getFullPathName() : Strings::tr ("No source file selected"), juce::dontSendNotification);

    const auto output = audioProcessor.getSelectedOutputDirectory();
    outputPathLabel.setText (output.getFullPathName().isNotEmpty() ? output.getFullPathName() : Strings::tr ("No export folder selected"), juce::dontSendNotification);
    if (output.getFullPathName().isNotEmpty() && ! cachedStatus.running)
        monitorLabel.setText (Strings::tr ("Log: ") + output.getChildFile ("guitar_stem_split.log").getFullPathName(), juce::dontSendNotification);

    refreshTrackLibrary();
    refreshSettingsSummary();
    refreshHistory();
}

void GuitarStemSplitAudioProcessorEditor::configureStandaloneWindow()
{
   #if JucePlugin_Build_Standalone
    if (audioProcessor.wrapperType != juce::AudioProcessor::wrapperType_Standalone)
        return;
    if (auto* window = findParentComponentOfClass<juce::DocumentWindow>())
    {
        if (! standaloneWindowConfigured)
        {
            standaloneWindowConfigured = true;
            applyMacWindowStyling (this);
            window->setName ({});
            window->setUsingNativeTitleBar (true);
            window->setResizable (true, true);
            window->setResizeLimits (1120, 700, 1920, 1200);

            if (auto* constrainer = window->getConstrainer())
                constrainer->setFixedAspectRatio (16.0 / 10.0);

            if (window->getWidth() < 1120 || window->getHeight() < 700)
                window->setSize (1440, 900);
        }
    }
   #endif
}

void GuitarStemSplitAudioProcessorEditor::backendStatusChanged (const BackendBridge::Status& newStatus)
{
    const auto layoutChanged = cachedStatus.running != newStatus.running || newStatus.finished;
    cachedStatus = newStatus;
    if (newStatus.finished && pendingTrack && pendingTrack->id == newStatus.jobId)
    {
        auto result = *pendingTrack;
        const bool follow = selectedTrackId == result.id && activeTrackMetadata && activeTrackMetadata->id == result.id;
        result.success = ! newStatus.failed && newStatus.manifestFile.existsAsFile();
        result.manifestPath = result.success ? newStatus.manifestFile.getFullPathName() : juce::String();
        result.outputDirectory = newStatus.outputDirectory.getFullPathName();
        result.status = result.success ? "Ready" : "Failed";
        pendingTrack.reset();
        preferredTrackFilePath.clear();
        preferredTrackOutputDirectory.clear();
        trackDatabase.refreshFromHistory();
        for (const auto& item : trackDatabase.getTracks())
            if (item.id == result.id)
                result = item;
        rebuildVisibleTrackList();
        if (follow)
        {
            loadTrackPreview (result);
            if (result.success && stemTrackStates.empty())
            {
                cachedStatus.warning = Strings::tr ("No playable stems. Add this song to split it.");
            }
        }
        refreshHistory (true);
    }
    updateStatusText (cachedStatus);
    refreshPracticeButtons();
    if (layoutChanged || (activeTab == EditorTab::separation && openLogButton.isVisible() != cachedStatus.logFile.existsAsFile()))
        resized();
}

void GuitarStemSplitAudioProcessorEditor::refreshUi()
{
    const auto input = audioProcessor.getSelectedInputFile();
    inputPathLabel.setText (input.existsAsFile() ? input.getFullPathName() : "No source file selected", juce::dontSendNotification);

    const auto output = audioProcessor.getSelectedOutputDirectory();
    outputPathLabel.setText (output.getFullPathName().isNotEmpty() ? output.getFullPathName() : "No export folder selected", juce::dontSendNotification);
    if (output.getFullPathName().isNotEmpty() && ! cachedStatus.running)
        monitorLabel.setText (Strings::tr ("Log: ") + output.getChildFile ("guitar_stem_split.log").getFullPathName(), juce::dontSendNotification);

    refreshTrackLibrary();
    refreshSettingsSummary();
    refreshPreviewState();
    refreshHistory();
}

void GuitarStemSplitAudioProcessorEditor::refreshTrackLibrary (bool force)
{
    const auto now = juce::Time::getMillisecondCounter();
    const auto awaitingPreferredTrack = preferredTrackFilePath.isNotEmpty();
    const auto minRefreshIntervalMs = awaitingPreferredTrack ? 250u : 750u;

    if (! force && (now - lastTrackLibraryPollMs) < minRefreshIntervalMs)
    {
        emptyTrackStateLabel.setVisible (activeTab == EditorTab::separation && displayTrackItems.empty());
        return;
    }

    lastTrackLibraryPollMs = now;
    const auto changed = trackDatabase.refreshFromHistory();
    if (changed || force || (fullTrackItems.empty() && ! trackDatabase.getTracks().empty()))
        rebuildVisibleTrackList();
    emptyTrackStateLabel.setVisible (activeTab == EditorTab::separation && displayTrackItems.empty());
}

void GuitarStemSplitAudioProcessorEditor::rebuildVisibleTrackList()
{
    fullTrackItems = trackDatabase.getTracks();

    if (pendingTrack)
    {
        std::erase_if (fullTrackItems, [this] (const auto& t) { return t.id == pendingTrack->id; });
        fullTrackItems.insert (fullTrackItems.begin(), *pendingTrack);
    }

    updateFilter (trackSearchText);
}

void GuitarStemSplitAudioProcessorEditor::updateFilter (const juce::String& searchText)
{
    trackSearchText = searchText.trim();
    displayTrackItems.clear();

    if (trackSearchText.isEmpty())
    {
        displayTrackItems = fullTrackItems;
    }
    else
    {
        const auto searchNeedle = trackSearchText.toLowerCase();

        for (const auto& track : fullTrackItems)
        {
            const auto matches = track.title.containsIgnoreCase (searchNeedle)
                              || track.filePath.containsIgnoreCase (searchNeedle)
                              || track.summary.containsIgnoreCase (searchNeedle)
                              || track.bpm.containsIgnoreCase (searchNeedle)
                              || track.key.containsIgnoreCase (searchNeedle);

            if (matches)
                displayTrackItems.push_back (track);
        }
    }

    emptyTrackStateLabel.setText (
        trackSearchText.isNotEmpty()
          ? Strings::tr ("No matching songs. Press Esc to clear search.")
          : Strings::tr ("No songs processed yet. Click + to start."),
        juce::dontSendNotification);

    trackListBox.updateContent();
    emptyTrackStateLabel.setVisible (activeTab == EditorTab::separation && displayTrackItems.empty());

    restoreTrackSelection();
}

void GuitarStemSplitAudioProcessorEditor::restoreTrackSelection()
{
    if (displayTrackItems.empty())
    {
        trackListBox.deselectAllRows();
        return;
    }

    int rowToSelect = -1;
    for (int index = 0; index < (int) displayTrackItems.size(); ++index)
    {
        const auto& track = displayTrackItems[(size_t) index];
        if (track.id == selectedTrackId)
        {
            rowToSelect = index;
            break;
        }
    }

    if (selectedTrackId.isEmpty() && rowToSelect < 0 && preferredTrackFilePath.isNotEmpty())
    {
        for (int index = 0; index < (int) displayTrackItems.size(); ++index)
        {
            const auto& track = displayTrackItems[(size_t) index];
            const auto sameFile = trackPathsMatch (track.filePath, preferredTrackFilePath);
            const auto sameOutput = preferredTrackOutputDirectory.isEmpty()
                                 || trackPathsMatch (track.outputDirectory, preferredTrackOutputDirectory);

            if (sameFile && sameOutput)
            {
                rowToSelect = index;
                selectedTrackId = track.id;
                preferredTrackFilePath.clear();
                preferredTrackOutputDirectory.clear();
                break;
            }
        }
    }

    if (rowToSelect < 0 && (selectedTrackId.isNotEmpty() || (previewReaderSource && ! activeTrackMetadata)))
    {
        trackListBox.deselectAllRows();
        return;
    }
    if (rowToSelect < 0)
        rowToSelect = 0;

    trackListBox.selectRow (rowToSelect, true, true);
    selectedRowsChanged (rowToSelect);
}

void GuitarStemSplitAudioProcessorEditor::loadTrackPreview (const TrackMetadata& track)
{
    // A selection can change while its previous save is still in flight.
    // Never carry volatile practice controls across tracks.
    const auto next = track;
    clearTrackPreview();
    activeTrackMetadata = next;
    selectedTrackId = next.id;
    activeMetronomeBpm = next.bpm.getDoubleValue();
    metronomeSource.setTempo (juce::jmax (30.0, activeMetronomeBpm));
    const juce::File inputFile (next.filePath);
    audioProcessor.setSelectedInputFile (inputFile);
    if (next.outputDirectory.isNotEmpty())
        audioProcessor.setSelectedOutputDirectory (juce::File (next.outputDirectory));
    openOutputButton.setEnabled (audioProcessor.getSelectedOutputDirectory().isDirectory());

    if (inputFile.existsAsFile() && loadStandalonePreviewFile (inputFile))
    {
        lastPreviewFile = inputFile;
        originalWaveformView.setFile (inputFile);
    }
    if (next.manifestPath.isNotEmpty())
    {
        const juce::File manifestFile (next.manifestPath);
        if (manifestFile.existsAsFile())
            loadStemLanesFromManifest (manifestFile);
    }

    if (previewReaderSource == nullptr && ! stemTrackStates.empty())
    {
        monitorMode = MonitorMode::custom;
        originalWaveformView.setFile (stemTrackStates.front().file);
    }
    applyWorkspaceStateForActiveTrack();
    if (useGuitarDetails)
    {
        detailsExpanded = true;
        refreshStemLanes();
    }
    updateStemMixControls();
    rebuildStemMonitorInputs();
    refreshTempoEditors();
    refreshMetronomeControls();
    refreshPreviewState();
    resized();
}

void GuitarStemSplitAudioProcessorEditor::clearTrackPreview()
{
    saveWorkspaceStateNow();
    practicePlayback.stop();
    selectedTrackId.clear();
    audioProcessor.setSelectedInputFile (juce::File());
    audioProcessor.setSelectedOutputDirectory (juce::File());
    openOutputButton.setEnabled (false);
    clearStandalonePreviewFile();
    activeTrackMetadata.reset();
    stemsMixer.removeAllInputs();
    stemTrackStates.clear();
    selectedStemLaneIndices.clear();
    stemSelectionAnchorIndex = -1;
    loadedManifestFile = juce::File();
    loadedManifestModified = {};
    for (auto* lane : stemLanes)
    {
        lane->setVisible (false);
        lane->clearStem();
        lane->setVolume (1.0);
    }
    stemsHintLabel.setText (Strings::tr ("Separated stems will appear here after a successful run."), juce::dontSendNotification);
    refreshStemSelectionVisuals();
    resetPracticeSettings();
    resized();
}

void GuitarStemSplitAudioProcessorEditor::resetPracticeSettings()
{
    practicePlayback.stop();
    metronomeSource.stop();
    setAllPreviewPositions (0.0);
    countInPending = false;
    metronomeEnabled = countInEnabled = false;
    activeClickVolume = 1.0;
    clickVolumeSlider.setValue (1.0, juce::dontSendNotification);
    metronomeSource.setClickVolume (1.0);
    bpmTapTimestamps.clear();
    activeMetronomeBpm = activeTrackMetadata ? activeTrackMetadata->bpm.getDoubleValue() : 0.0;
    activeBeatOffsetSeconds = 0.0;
    activeBeatGroups = { 4 };
    metronomeSource.setTempo (juce::jmax (30.0, activeMetronomeBpm));
    metronomeSource.setBeatOffsetSeconds (0.0);
    metronomeSource.setBeatGroupPattern (activeBeatGroups);
    loopStartSeconds = loopEndSeconds = 0.0;
    loopEnabled = false;
    originalWaveformView.clearLoopRegion();
    selectedTransposeSemiTones = 0;
    selectedPlaybackRate = 1.0;
    realtimeStretchSource.setPitchSemiTones (0);
    realtimeStretchSource.setRate (1.0);
    practicePlayback.setRate (1.0);
    for (auto& state : stemTrackStates)
        state.volume = 1.0;
    selectMonitorMode (MonitorMode::original);
    refreshMetronomeControls();
    refreshTempoEditors();
    workspaceDirty = activeTrackMetadata.has_value();
}

void GuitarStemSplitAudioProcessorEditor::showSplitConfigurationDialog()
{
    if (audioProcessor.getBackendBridge().getStatus().running)
        return;
    SplitConfiguration configuration;
    configuration.inputFile = audioProcessor.getSelectedInputFile();
    configuration.outputDirectory = exportBase;
    configuration.preset = audioProcessor.getSelectedPreset();
    configuration.modelPreset = audioProcessor.getSelectedModelPreset();
    configuration.processMode = audioProcessor.getSelectedProcessMode();
    configuration.guitarSplitter = audioProcessor.getSelectedGuitarSplitter();
    configuration.outputFormat = audioProcessor.getSelectedOutputFormat();
    configuration.mp3BitrateKbps = audioProcessor.getSelectedMp3Bitrate();

    auto dialog = std::make_unique<SplitConfigurationDialog> (configuration);
    dialog->onStart = [safe = juce::Component::SafePointer (this)] (SplitConfiguration config)
    {
        if (safe != nullptr)
            safe->startSplitFromConfiguration (config);
    };

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (dialog.release());
    options.dialogTitle = Strings::tr ("Add Song to Split");
    options.dialogBackgroundColour = Theme::panel();
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = false;
    options.resizable = true;
    options.componentToCentreAround = this;
    if (auto* dialogWindow = options.launchAsync())
        dialogWindow->setResizeLimits (720, 538, 1200, 900);
}

void GuitarStemSplitAudioProcessorEditor::startSplitFromConfiguration (const SplitConfiguration& configuration)
{
    if (! configuration.inputFile.existsAsFile())
    {
        statusLabel.setText (Strings::tr ("Choose a source file before starting a split."), juce::dontSendNotification);
        return;
    }

    if (audioProcessor.getBackendBridge().getStatus().running || (configuration.guitarSplitter == "mvsep" && ! configuration.cloudConsent))
        return;
    const auto jobId = juce::Uuid().toString();
    exportBase = configuration.outputDirectory == juce::File() ? defaultOutputDirectoryForInput (configuration.inputFile)
                                                             : configuration.outputDirectory;
    const auto resolvedOutputDirectory = exportBase.getChildFile (
        juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H%M%S") + " - " + jobId.substring (0, 8));
    audioProcessor.setSelectedInputFile (configuration.inputFile);
    audioProcessor.setSelectedOutputDirectory (resolvedOutputDirectory);

    audioProcessor.setSelectedPreset (configuration.preset);
    audioProcessor.setSelectedModelPreset (configuration.modelPreset);
    audioProcessor.setSelectedProcessMode (configuration.processMode);
    audioProcessor.setSelectedGuitarSplitter (configuration.guitarSplitter);
    audioProcessor.setSelectedOutputFormat (configuration.outputFormat);
    audioProcessor.setSelectedMp3Bitrate (configuration.mp3BitrateKbps);

    TrackMetadata pending;
    pending.id = jobId;
    pending.title = configuration.inputFile.getFileNameWithoutExtension();
    pending.filePath = configuration.inputFile.getFullPathName();
    pending.bpm = "--";
    pending.key = "--";
    pending.separationDate = juce::Time::getCurrentTime();

    pending.outputDirectory = resolvedOutputDirectory.getFullPathName();
    pending.status = "Processing";
    pending.summary = describeWorkflow (configuration.processMode, configuration.guitarSplitter, configuration.modelPreset)
                    + " / " + configuration.outputFormat.toUpperCase();
    pending.success = false;

    if (searchHeader.getText().isNotEmpty())
        searchHeader.clear();

    if (! audioProcessor.launchCurrentJob (jobId))
    {
        statusLabel.setText (Strings::tr ("Unable to launch split. Verify the selected file and output path."), juce::dontSendNotification);
        return;
    }
    pendingTrack = pending;
    preferredTrackFilePath.clear();
    preferredTrackOutputDirectory.clear();
    selectedTrackId = pending.id;
    rebuildVisibleTrackList();
    backendStatusChanged (audioProcessor.getBackendBridge().getStatus());
}

void GuitarStemSplitAudioProcessorEditor::deleteTrackEntry (const juce::String& trackId)
{
    if (trackId.isEmpty())
        return;

    auto matchesTrackId = [&trackId] (const TrackMetadata& track) { return track.id == trackId; };
    const auto inDisplay = std::find_if (displayTrackItems.begin(), displayTrackItems.end(), matchesTrackId);
    if (inDisplay == displayTrackItems.end())
        return;

    if (inDisplay->status == "Processing" || inDisplay->status == "Finishing")
    {
        statusLabel.setText (Strings::tr ("Wait for the current split to finish before removing it from Track Explorer."), juce::dontSendNotification);
        return;
    }

    juce::String nextSelectedId;
    if (selectedTrackId == trackId)
    {
        const auto deletedIndex = (int) std::distance (displayTrackItems.begin(), inDisplay);
        if (deletedIndex + 1 < (int) displayTrackItems.size())
            nextSelectedId = displayTrackItems[(size_t) (deletedIndex + 1)].id;
        else if (deletedIndex > 0)
            nextSelectedId = displayTrackItems[(size_t) (deletedIndex - 1)].id;
    }

    if (! trackDatabase.deleteTrackById (trackId))
    {
        statusLabel.setText (Strings::tr ("Unable to remove this track entry from the library."), juce::dontSendNotification);
        return;
    }

    if (pendingTrack.has_value() && pendingTrack->id == trackId)
        pendingTrack.reset();

    if (trackId == selectedTrackId)
        selectedTrackId = nextSelectedId;
    if (preferredTrackFilePath.isNotEmpty() && inDisplay->filePath == preferredTrackFilePath)
    {
        preferredTrackFilePath.clear();
        preferredTrackOutputDirectory.clear();
    }

    rebuildVisibleTrackList();
    refreshHistory (true);

    if (displayTrackItems.empty())
        clearTrackPreview();

    statusLabel.setText (Strings::tr ("Removed track entry from Track Explorer history. Exported audio files were kept."), juce::dontSendNotification);
}

void GuitarStemSplitAudioProcessorEditor::deleteSelectedTrackEntry()
{
    if (selectedTrackId.isNotEmpty())
        deleteTrackEntry (selectedTrackId);
}

void GuitarStemSplitAudioProcessorEditor::launchInputChooser()
{
    inputChooser = std::make_unique<juce::FileChooser> (Strings::tr ("Choose a song to split"), juce::File(), "*.wav;*.mp3;*.flac;*.m4a");
    inputChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                               [this] (const juce::FileChooser& chooser)
                               {
                                   const auto result = chooser.getResult();
                                   if (result.existsAsFile() && ! cachedStatus.running)
                                   {
                                       importAudioFile (result);
                                       showSplitConfigurationDialog();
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
    styleButton (ultraButton, preset == "ultra-clean" ? Theme::panelRaised().interpolatedWith (Theme::accent(), 0.08f) : Theme::panel(),
                 Theme::text());
    styleButton (balancedButton, preset == "balanced" ? Theme::panelRaised().interpolatedWith (Theme::accent(), 0.08f) : Theme::panel(),
                 Theme::text());
    styleButton (fasterButton, preset == "faster" ? Theme::panelRaised().interpolatedWith (Theme::accent(), 0.08f) : Theme::panel(),
                 Theme::text());
}

void GuitarStemSplitAudioProcessorEditor::setWorkflowButtonState()
{
    const auto modelPreset = audioProcessor.getSelectedModelPreset();
    const auto stemsOnly = audioProcessor.getSelectedProcessMode() == "stems-only" && ! isMelBandRoformerWorkflow (modelPreset);
    styleButton (localButton, stemsOnly ? Theme::panelRaised().interpolatedWith (Theme::accent(), 0.08f) : Theme::panel(),
                 Theme::text());
    styleButton (mvsepButton,
                 audioProcessor.getSelectedProcessMode() == "full" && ! isMelBandRoformerWorkflow (modelPreset)
                     ? Theme::panelRaised().interpolatedWith (Theme::accent(), 0.08f)
                     : Theme::panel(),
                 Theme::text());
}

juce::String GuitarStemSplitAudioProcessorEditor::currentWorkflowLabel() const
{
    return describeWorkflow (
        audioProcessor.getSelectedProcessMode(),
        audioProcessor.getSelectedGuitarSplitter(),
        audioProcessor.getSelectedModelPreset()
    );
}

void GuitarStemSplitAudioProcessorEditor::setActiveTab (EditorTab tab)
{
    if (activeTab == tab)
        return;

    activeTab = tab;
    refreshTabState();
    resized();
    refreshRunButtonAppearance();
    refreshUi();
}

void GuitarStemSplitAudioProcessorEditor::refreshTabState()
{
    styleTabButton (separationTabButton, activeTab == EditorTab::separation);
    styleTabButton (historyTabButton, activeTab == EditorTab::history);
    styleTabButton (settingsTabButton, activeTab == EditorTab::settings);

    switch (activeTab)
    {
        case EditorTab::separation:
            leftPanelTitleLabel.setText (Strings::tr ("Track Explorer"), juce::dontSendNotification);
            centerPanelTitleLabel.setText (Strings::tr ("Drop a song to practice"), juce::dontSendNotification);
            styleLabel (centerPanelTitleLabel, 27.f, Theme::text(), juce::Justification::centred);
            rightPanelTitleLabel.setText ("Transport & Actions", juce::dontSendNotification);
            break;
        case EditorTab::history:
            leftPanelTitleLabel.setText (Strings::tr ("History Library"), juce::dontSendNotification);
            centerPanelTitleLabel.setText (Strings::tr ("Selected Task"), juce::dontSendNotification);
            rightPanelTitleLabel.setText (Strings::tr ("Quick Actions"), juce::dontSendNotification);
            break;
        case EditorTab::settings:
            leftPanelTitleLabel.setText (Strings::tr ("Defaults"), juce::dontSendNotification);
            styleLabel (centerPanelTitleLabel, 16.f, Theme::text());
            centerPanelTitleLabel.setText (Strings::tr ("Integration"), juce::dontSendNotification);
            rightPanelTitleLabel.setText (Strings::tr ("Monitoring"), juce::dontSendNotification);
            break;
    }
}



void GuitarStemSplitAudioProcessorEditor::refreshPreviewState()
{
    const auto input = audioProcessor.getSelectedInputFile();
    if (input != lastPreviewFile && previewReaderSource == nullptr && stemTrackStates.empty())
    {
        lastPreviewFile = input;
        if (input.existsAsFile())
            originalWaveformView.setFile (input);
        else
            originalWaveformView.clear();
    }

    if (dragActive)
        originalWaveformView.setDragActive (true);

    const auto lengthSeconds = getCurrentPreviewLengthSeconds();
    practicePlayback.setLoop (loopStartSeconds, loopEnabled ? loopEndSeconds : 0.0);
    const auto displayPositionSeconds = getSynchronizedTimelinePositionSeconds();
    const auto previewRunning = practicePlayback.isRunning();
    previewPlaybackActive = previewRunning;
    if (! previewRunning && previewAudioCallbackAttached)
        detachPreviewAudioCallbackIfNeeded();
    stemsMonitoringActive = previewRunning && shouldMonitorStems();
    countInPending = practicePlayback.isCountingIn();
    syncMetronomeToPlaybackState();

    originalWaveformView.setPlayheadSeconds (displayPositionSeconds, lengthSeconds);
    if (previewReaderSource != nullptr || ! stemTrackStates.empty())
    {
        waveformMetaLabel.setText (activeTrackMetadata ? activeTrackMetadata->title : input.getFileNameWithoutExtension(), juce::dontSendNotification);
        const auto hint = loopEndSeconds > loopStartSeconds
            ? "A   " + juce::String (loopStartSeconds, 2) + " s     /     B   " + juce::String (loopEndSeconds, 2) + " s"
            : Strings::tr ("Click to seek   ·   [  ] Loop   ·   Alt-drag grid");
        waveformHintLabel.setText (previewReaderSource == nullptr ? Strings::tr ("Missing original. Playing stems.") : hint, juce::dontSendNotification);
    }
    else
    {
        waveformMetaLabel.setText (Strings::tr ("Choose a song"), juce::dontSendNotification);
        waveformHintLabel.setText ("WAV   MP3   FLAC   M4A", juce::dontSendNotification);
    }

    transportTimeLabel.setText (
        formatElapsedLabel (displayPositionSeconds)
            + " / "
            + formatElapsedLabel (lengthSeconds),
        juce::dontSendNotification
    );
    masterTimelineSeconds = displayPositionSeconds;

    if (lengthSeconds <= 0.0)
        transportStatusLabel.setText (Strings::tr ("Transport idle"), juce::dontSendNotification);
    else if (countInPending)
        transportStatusLabel.setText (Strings::tr ("Count-in..."), juce::dontSendNotification);
    else if (previewRunning)
        transportStatusLabel.setText (
            shouldMonitorStems()
              ? (loopEnabled && loopEndSeconds > loopStartSeconds
                    ? "Monitoring stems mix | loop engaged"
                    : "Monitoring stems mix")
              : (loopEnabled && loopEndSeconds > loopStartSeconds
                    ? "Preview playback active | loop engaged"
                    : "Preview playback active"),
            juce::dontSendNotification
        );
    else
        transportStatusLabel.setText (
            loopEndSeconds > loopStartSeconds
              ? "Preview loaded | loop range selected"
              : "Preview loaded and ready",
            juce::dontSendNotification
        );

    refreshPracticeButtons();
    refreshTransportButtons();
    refreshSpeedButtons();
    refreshTransposeBox();
    updateStemLanePlayheads();
}

void GuitarStemSplitAudioProcessorEditor::refreshTransportButtons()
{
    const auto loaded = previewReaderSource != nullptr || shouldMonitorStems();
    const auto loopAvailable = loaded && loopEndSeconds > loopStartSeconds;

    if (transportButtonsInitialized
        && loaded == lastTransportLoaded
        && loopAvailable == lastTransportLoopAvailable
        && loopEnabled == lastTransportLoopEnabled
        && previewPlaybackActive == lastTransportPlaying)
        return;

    transportButtonsInitialized = true;
    lastTransportLoaded = loaded;
    lastTransportLoopAvailable = loopAvailable;
    lastTransportLoopEnabled = loopEnabled;
    lastTransportPlaying = previewPlaybackActive;

    previewPlayButton.setEnabled (loaded);
    previewStopButton.setEnabled (loaded);
    previewLoopButton.setEnabled (loopAvailable);
    previewReturnButton.setEnabled (loaded);
    previewPlayButton.setAlternateActive (previewPlaybackActive);
    previewLoopButton.setToggleState (loopEnabled && loopAvailable, juce::dontSendNotification);
}

void GuitarStemSplitAudioProcessorEditor::refreshSpeedButtons()
{
    const auto displayRate = selectedPlaybackRate;
    if (std::abs (lastStyledSpeedRate - displayRate) < 0.001)
        return;

    lastStyledSpeedRate = displayRate;

    const auto applyStyle = [displayRate] (juce::TextButton& button, double rate)
    {
        const auto active = std::abs (displayRate - rate) < 0.001;
        styleButton (button,
                     active ? Theme::panelRaised().interpolatedWith (Theme::accent(), 0.08f) : Theme::panel(),
                     active ? Theme::text() : Theme::textMuted());
    };

    applyStyle (speed35Button, 0.35);
    applyStyle (speed50Button, 0.50);
    applyStyle (speed75Button, 0.75);
    applyStyle (speed85Button, 0.85);
    applyStyle (speed100Button, 1.0);
}

void GuitarStemSplitAudioProcessorEditor::refreshTransposeBox()
{
    const auto expectedId = selectedTransposeSemiTones + 13;
    if (transposeBox.getSelectedId() != expectedId)
        transposeBox.setSelectedId (expectedId, juce::dontSendNotification);
}

void GuitarStemSplitAudioProcessorEditor::refreshMetronomeControls()
{
    const auto bpmAvailable = activeMetronomeBpm > 0.0;
    metronomeToggle.setEnabled (bpmAvailable);
    countInToggle.setEnabled (bpmAvailable);
    metronomeToggle.setToggleState (metronomeEnabled, juce::dontSendNotification);
    countInToggle.setToggleState (countInEnabled, juce::dontSendNotification);
    metronomeToggle.setTooltip (
        bpmAvailable
            ? "Click track at " + juce::String (juce::roundToInt (activeMetronomeBpm)) + " BPM, grouped "
                  + formatBeatGroupPattern (activeBeatGroups) + "."
            : "Click track needs the song BPM from a completed run.");
    applyBeatGridToWaveform();
}

void GuitarStemSplitAudioProcessorEditor::applyBeatGridToWaveform()
{
    if (activeMetronomeBpm > 0.0)
        originalWaveformView.setBeatGrid (activeMetronomeBpm, activeBeatOffsetSeconds, activeBeatGroups);
    else
        originalWaveformView.clearBeatGrid();
}

std::vector<int> GuitarStemSplitAudioProcessorEditor::parseBeatGroupPattern (const juce::String& text)
{
    return parseBeatGroupPatternText (text);
}

juce::String GuitarStemSplitAudioProcessorEditor::formatBeatGroupPattern (const std::vector<int>& groups)
{
    return formatBeatGroupPatternText (groups);
}

void GuitarStemSplitAudioProcessorEditor::refreshTempoEditors()
{
    if (! bpmEditor.hasKeyboardFocus (true))
        bpmEditor.setText (activeMetronomeBpm > 0.0 ? juce::String (juce::roundToInt (activeMetronomeBpm)) : juce::String(),
                           juce::dontSendNotification);
    if (! beatOffsetEditor.hasKeyboardFocus (true))
        beatOffsetEditor.setText (activeBeatOffsetSeconds != 0.0
                                      ? juce::String (juce::roundToInt (activeBeatOffsetSeconds * 1000.0))
                                      : juce::String(),
                                  juce::dontSendNotification);
    if (! beatGroupEditor.hasKeyboardFocus (true))
        beatGroupEditor.setText (formatBeatGroupPattern (activeBeatGroups), juce::dontSendNotification);
    const auto patternText = formatBeatGroupPattern (activeBeatGroups);
    auto matchingPresetId = 0;
    for (int index = 1; index <= beatGroupPresetBox.getNumItems(); ++index)
        if (beatGroupPresetBox.getItemText (index - 1) == patternText)
        {
            matchingPresetId = index;
            break;
        }
    if (beatGroupPresetBox.getSelectedId() != matchingPresetId)
        beatGroupPresetBox.setSelectedId (matchingPresetId, juce::dontSendNotification);
}

void GuitarStemSplitAudioProcessorEditor::applyTempoEditors()
{
    const auto bpmText = bpmEditor.getText().trim();
    const auto parsedBpm = bpmText.isEmpty() ? 0.0 : bpmText.getDoubleValue();
    if (parsedBpm > 0.0 && parsedBpm >= 30.0 && parsedBpm <= 300.0)
        activeMetronomeBpm = parsedBpm;
    else if (bpmText.isEmpty())
        activeMetronomeBpm = 0.0;

    const auto offsetText = beatOffsetEditor.getText().trim();
    const auto offsetMs = offsetText.isEmpty() || offsetText == "-" ? 0 : offsetText.getIntValue();
    activeBeatOffsetSeconds = juce::jlimit (-2.0, 2.0, (double) offsetMs / 1000.0);

    const auto groupText = beatGroupEditor.getText().trim();
    if (groupText.isNotEmpty())
    {
        const auto parsedGroups = parseBeatGroupPatternText (groupText);
        if (! parsedGroups.empty())
            activeBeatGroups = parsedGroups;
    }
    else
    {
        activeBeatGroups = { 4 };
    }

    metronomeSource.setTempo (juce::jmax (30.0, activeMetronomeBpm));
    metronomeSource.setBeatOffsetSeconds (activeBeatOffsetSeconds);
    metronomeSource.setBeatGroupPattern (activeBeatGroups);
    workspaceDirty = true;
    refreshMetronomeControls();
    refreshTempoEditors();
}

void GuitarStemSplitAudioProcessorEditor::localiseStaticUi()
{
    separationTabButton.setButtonText (Strings::tr ("Separation"));
    historyTabButton.setButtonText (Strings::tr ("History"));
    settingsTabButton.setButtonText (Strings::tr ("Settings"));
    addSongButton.setButtonText (Strings::tr ("+ Add Song To Split"));
    importLinkButton.setButtonText (Strings::tr ("Import Link"));
    chooseInputButton.setButtonText (Strings::tr ("Choose Song"));
    chooseOutputButton.setButtonText (Strings::tr ("Export Folder"));
    openOutputButton.setButtonText (Strings::tr ("Reveal Exports"));
    openLogButton.setButtonText (Strings::tr ("Open Log"));
    openHistoryOutputButton.setButtonText (Strings::tr ("History Output"));
    openHistoryLogButton.setButtonText (Strings::tr ("History Log"));
    openHistoryManifestButton.setButtonText (Strings::tr ("History Manifest"));
    refreshMvsepButton.setButtonText (Strings::tr ("Refresh MVSep"));
    audioSettingsButton.setButtonText (Strings::tr ("Audio Settings"));
    ultraButton.setButtonText (Strings::tr ("Ultra Clean"));
    balancedButton.setButtonText (Strings::tr ("Balanced"));
    fasterButton.setButtonText (Strings::tr ("Faster"));
    localButton.setButtonText (Strings::tr ("6 Stems Only"));
    mvsepButton.setButtonText (Strings::tr ("6 Stems + Lead/Rhythm"));
    bypassToggle.setButtonText (Strings::tr ("Audio pass-through bypass"));
    keepIntermediateToggle.setButtonText (Strings::tr ("Keep intermediate files"));
    writeManifestToggle.setButtonText (Strings::tr ("Write manifest.json"));
    exportDebugToggle.setButtonText (Strings::tr ("Export debug mid/side files"));

    leftPanelTitleLabel.setText (Strings::tr ("Source"), juce::dontSendNotification);
    centerPanelTitleLabel.setText (Strings::tr ("Separation Status"), juce::dontSendNotification);
    rightPanelTitleLabel.setText (Strings::tr ("Transport & Actions"), juce::dontSendNotification);
    stemsHintLabel.setText (Strings::tr ("Separated stems will appear here after a successful run."), juce::dontSendNotification);
    stepsLabel.setText (Strings::tr ("Steps will appear here during processing."), juce::dontSendNotification);
    manifestLabel.setText (Strings::tr ("Manifest will be written after a successful run."), juce::dontSendNotification);
    monitorLabel.setText (Strings::tr ("Stereo pass-through stays active while exporting."), juce::dontSendNotification);
    summaryTitleLabel.setText (Strings::tr ("Live Summary"), juce::dontSendNotification);
    errorTitleLabel.setText (Strings::tr ("Errors"), juce::dontSendNotification);
    historyDetailLabel.setText (Strings::tr ("History details will appear here."), juce::dontSendNotification);
    resultDetailLabel.setText (Strings::tr ("Live summary appears here while a task is running."), juce::dontSendNotification);
    errorDetailLabel.setText (Strings::tr ("No errors."), juce::dontSendNotification);
    waveformMetaLabel.setText (Strings::tr ("Original track preview"), juce::dontSendNotification);
    waveformHintLabel.setText (Strings::tr ("Drop audio here, click or drag to seek, use [ ] for loops, and Alt-drag to align the beat grid."),
                               juce::dontSendNotification);
    emptyTrackStateLabel.setText (Strings::tr ("No songs processed yet. Click + to start."), juce::dontSendNotification);
    settingsPathLabel.setText (Strings::tr ("Default export path: follows the source file folder."), juce::dontSendNotification);
    settingsAudioLabel.setText (Strings::tr ("Audio engine: CoreAudio standalone host."), juce::dontSendNotification);
    settingsHintLabel.setText (Strings::tr ("Settings here establish the shell for deeper token, path, and device controls in later sprints."),
                               juce::dontSendNotification);
    mvsepInfoLabel.setText (Strings::tr ("MVSep Credits: not loaded yet. Click Refresh MVSep."), juce::dontSendNotification);

    previewPlayButton.setTooltip (Strings::tr ("Play or pause the preview (Space)"));
    previewStopButton.setTooltip (Strings::tr ("Stop"));
    previewLoopButton.setTooltip (Strings::tr ("Toggle loop for the selected range"));
    previewReturnButton.setTooltip (Strings::tr ("Return to start"));
}

void GuitarStemSplitAudioProcessorEditor::showUrlImportDialog()
{
    if (urlImportInProgress)
    {
        if (urlImportCancelToken != nullptr)
            urlImportCancelToken->store (true);
        statusLabel.setText (Strings::tr ("Cancelling after the current item..."), juce::dontSendNotification);
        return;
    }

    auto dialog = std::make_unique<UrlImportDialog>();
    dialog->onImport = [this] (const juce::StringArray& urls, const juce::String& format, const juce::String& cookiesFromBrowser)
    {
        startUrlImport (urls, format, cookiesFromBrowser);
    };
    dialog->onSearch = [this] (const juce::String& query,
                               const juce::String& source,
                               std::function<void (const juce::Array<juce::var>&)> onResults,
                               std::function<void (const juce::String&)> onError)
    {
        searchTracksAsync (query, source, std::move (onResults), std::move (onError));
    };

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (dialog.release());
    options.dialogTitle = Strings::tr ("Import from URL");
    options.dialogBackgroundColour = Theme::panel();
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = false;
    options.resizable = false;
    options.componentToCentreAround = this;
    if (auto* window = options.launchAsync())
        window->setResizeLimits (680, 580, 680, 580);
}

void GuitarStemSplitAudioProcessorEditor::startUrlImport (const juce::StringArray& urls,
                                                          const juce::String& format,
                                                          const juce::String& cookiesFromBrowser)
{
    if (urlImportInProgress)
    {
        if (urlImportCancelToken != nullptr)
            urlImportCancelToken->store (true);
        statusLabel.setText (Strings::tr ("Cancelling after the current item..."), juce::dontSendNotification);
        return;
    }

    juce::StringArray queue;
    for (const auto& candidate : urls)
    {
        const auto trimmed = candidate.trim();
        if (trimmed.isNotEmpty())
            queue.add (trimmed);
    }
    if (queue.isEmpty())
        return;

    urlImportInProgress = true;
    urlImportCancelToken = std::make_shared<std::atomic<bool>> (false);
    importLinkButton.setButtonText (Strings::tr ("Cancel Import"));
    statusLabel.setText (Strings::tr ("Expanding playlist links..."), juce::dontSendNotification);

    const auto runtime = resolvePreviewStretchRuntime();
    const auto outputDir = getApplicationSupportStateDirectory().getChildFile ("imports");
    outputDir.createDirectory();

    const juce::Component::SafePointer<GuitarStemSplitAudioProcessorEditor> safeThis (this);
    const auto pythonRoot = runtime.pythonRoot;
    const auto sitePackages = runtime.sitePackages;
    const auto pythonExecutable = runtime.pythonExecutable;
    const auto cancelToken = urlImportCancelToken;

    // Phase 1: expand every link up front. Single tracks go straight to the
    // download queue; playlists, albums and multi-P entries are collected for
    // the selection dialog so nothing is downloaded before the user confirms.
    std::thread ([safeThis, queue, format, cookiesFromBrowser, pythonRoot, sitePackages, pythonExecutable, cancelToken]() mutable
    {
        const auto makeBaseCommand = [&]()
        {
            juce::StringArray cmd;
            juce::StringArray pythonPathEntries;
            pythonPathEntries.add (pythonRoot.getFullPathName());
            if (sitePackages.isDirectory())
                pythonPathEntries.add (sitePackages.getFullPathName());

            cmd.add ("/usr/bin/env");
            cmd.add ("PYTHONDONTWRITEBYTECODE=1");
            cmd.add ("PYTHONPATH=" + pythonPathEntries.joinIntoString (":"));
            cmd.add (pythonExecutable.getFullPathName());
            cmd.add ("-m");
            cmd.add ("guitar_stem_split");
            return cmd;
        };

        struct ExpandedEntry
        {
            juce::String url;
            juce::String title;
            juce::String uploader;
        };

        juce::StringArray directUrls;
        std::vector<ExpandedEntry> previewEntries;
        int expansions = 0;
        constexpr int maxExpansions = 40;
        constexpr int maxQueueItems = 200;
        auto cancelled = cancelToken != nullptr && cancelToken->load();

        for (const auto& url : queue)
        {
            if (cancelled)
                break;

            if (expansions >= maxExpansions
                || directUrls.size() + (int) previewEntries.size() >= maxQueueItems)
            {
                directUrls.add (url);
                continue;
            }

            auto cmd = makeBaseCommand();
            cmd.add ("expand-url");
            cmd.add ("--url");
            cmd.add (url);
            cmd.add ("--limit");
            cmd.add ("200");
            if (cookiesFromBrowser.isNotEmpty())
            {
                cmd.add ("--cookies-from-browser");
                cmd.add (cookiesFromBrowser);
            }

            juce::ChildProcess process;
            if (! process.start (cmd, juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr))
                continue;

            const auto output = process.readAllProcessOutput();
            process.waitForProcessToFinish (-1);
            if (process.getExitCode() != 0)
            {
                // Expansion failed; let the direct importer try the raw URL.
                directUrls.add (url);
                continue;
            }

            const auto jsonStart = output.indexOfChar ('{');
            const auto parsed = juce::JSON::parse (jsonStart >= 0 ? output.substring (jsonStart) : output);
            auto* object = parsed.getDynamicObject();
            if (object == nullptr)
            {
                directUrls.add (url);
                continue;
            }

            std::vector<ExpandedEntry> entries;
            if (auto* entryArray = object->getProperty ("entries").getArray())
                for (const auto& entry : *entryArray)
                    if (auto* entryObject = entry.getDynamicObject())
                    {
                        ExpandedEntry expanded;
                        expanded.url = entryObject->getProperty ("url").toString();
                        if (expanded.url.isEmpty())
                            continue;
                        expanded.title = entryObject->getProperty ("title").toString();
                        expanded.uploader = entryObject->getProperty ("uploader").toString();
                        entries.push_back (std::move (expanded));
                    }

            const auto isPlaylist = object->getProperty ("is_playlist").toString() == "true";
            if (isPlaylist && ! entries.empty())
            {
                ++expansions;
                for (auto& entry : entries)
                {
                    if (directUrls.size() + (int) previewEntries.size() >= maxQueueItems)
                        break;
                    previewEntries.push_back (std::move (entry));
                }
            }
            else if (! entries.empty())
            {
                // Single video: the expansion canonicalises the playable URL.
                directUrls.add (entries.front().url);
            }
            else
            {
                directUrls.add (url);
            }
        }

        juce::MessageManager::callAsync ([safeThis, directUrls, previewEntries, cancelled, format,
                                          cookiesFromBrowser]() mutable
        {
            if (safeThis == nullptr)
                return;

            if (cancelled)
            {
                safeThis->finishUrlImport ({}, {}, true);
                return;
            }

            if (previewEntries.empty())
            {
                safeThis->runUrlImportDownloads (directUrls, format, cookiesFromBrowser);
                return;
            }

            std::vector<PlaylistPreviewDialog::Entry> dialogEntries;
            dialogEntries.reserve (previewEntries.size());
            for (auto& entry : previewEntries)
                dialogEntries.push_back ({ entry.url, entry.title, entry.uploader });

            auto dialog = std::make_unique<PlaylistPreviewDialog> (std::move (dialogEntries));
            dialog->onImport = [safeThis, directUrls, format, cookiesFromBrowser]
                               (const juce::StringArray& selectedUrls) mutable
            {
                if (safeThis == nullptr)
                    return;
                auto allUrls = directUrls;
                allUrls.addArray (selectedUrls);
                safeThis->runUrlImportDownloads (allUrls, format, cookiesFromBrowser);
            };
            dialog->onCancel = [safeThis]
            {
                if (safeThis != nullptr)
                    safeThis->finishUrlImport ({}, {}, true);
            };

            juce::DialogWindow::LaunchOptions options;
            options.content.setOwned (dialog.release());
            options.dialogTitle = Strings::tr ("Select playlist tracks");
            options.dialogBackgroundColour = Theme::panel();
            options.escapeKeyTriggersCloseButton = false;
            options.useNativeTitleBar = false;
            options.resizable = false;
            options.componentToCentreAround = safeThis.getComponent();
            if (auto* window = options.launchAsync())
                window->setResizeLimits (680, 560, 680, 560);
        });
    }).detach();
}

void GuitarStemSplitAudioProcessorEditor::runUrlImportDownloads (const juce::StringArray& urls,
                                                                 const juce::String& format,
                                                                 const juce::String& cookiesFromBrowser)
{
    if (urls.isEmpty())
    {
        finishUrlImport ({}, {}, false);
        return;
    }

    // Always mint a fresh token: a user cancel during the expansion phase or
    // the preview dialog must not poison the download run that follows.
    urlImportCancelToken = std::make_shared<std::atomic<bool>> (false);
    const auto cancelToken = urlImportCancelToken;

    const auto runtime = resolvePreviewStretchRuntime();
    const auto outputDir = getApplicationSupportStateDirectory().getChildFile ("imports");
    outputDir.createDirectory();

    const juce::Component::SafePointer<GuitarStemSplitAudioProcessorEditor> safeThis (this);
    const auto pythonRoot = runtime.pythonRoot;
    const auto sitePackages = runtime.sitePackages;
    const auto pythonExecutable = runtime.pythonExecutable;
    const auto total = urls.size();

    std::thread ([safeThis, urls, total, format, cookiesFromBrowser, pythonRoot, sitePackages, pythonExecutable,
                  outputDir, cancelToken]() mutable
    {
        const auto makeBaseCommand = [&]()
        {
            juce::StringArray cmd;
            juce::StringArray pythonPathEntries;
            pythonPathEntries.add (pythonRoot.getFullPathName());
            if (sitePackages.isDirectory())
                pythonPathEntries.add (sitePackages.getFullPathName());

            cmd.add ("/usr/bin/env");
            cmd.add ("PYTHONDONTWRITEBYTECODE=1");
            cmd.add ("PYTHONPATH=" + pythonPathEntries.joinIntoString (":"));
            cmd.add (pythonExecutable.getFullPathName());
            cmd.add ("-m");
            cmd.add ("guitar_stem_split");
            return cmd;
        };

        const auto extractLastErrorLine = [] (const juce::String& output, const juce::String& prefix)
        {
            auto lastLine = output.trim();
            const auto lastNewline = lastLine.lastIndexOfChar ('\n');
            if (lastNewline >= 0)
                lastLine = lastLine.substring (lastNewline + 1).trim();
            if (lastLine.startsWith (prefix))
                lastLine = lastLine.fromFirstOccurrenceOf (prefix, false, false).trim();
            return lastLine;
        };

        const auto runOne = [&] (const juce::String& url, juce::String& errorOut) -> juce::String
        {
            auto cmd = makeBaseCommand();
            cmd.add ("import-url");
            cmd.add ("--url");
            cmd.add (url);
            cmd.add ("--output");
            cmd.add (outputDir.getFullPathName());
            cmd.add ("--format");
            cmd.add (format);
            if (cookiesFromBrowser.isNotEmpty())
            {
                cmd.add ("--cookies-from-browser");
                cmd.add (cookiesFromBrowser);
            }

            juce::ChildProcess process;
            if (! process.start (cmd, juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr))
            {
                errorOut = "Unable to start the URL importer.";
                return {};
            }

            const auto output = process.readAllProcessOutput();
            process.waitForProcessToFinish (-1);
            if (process.getExitCode() != 0)
            {
                auto lastLine = extractLastErrorLine (output, "Import failed:");
                errorOut = lastLine.isNotEmpty() ? lastLine : "The URL importer failed.";
                return {};
            }

            const auto jsonStart = output.indexOfChar ('{');
            const auto parsed = juce::JSON::parse (jsonStart >= 0 ? output.substring (jsonStart) : output);
            if (auto* object = parsed.getDynamicObject())
            {
                const auto file = object->getProperty ("file").toString();
                if (file.isNotEmpty())
                    return file;
            }

            errorOut = "The URL importer did not report an output file.";
            return {};
        };

        juce::StringArray downloaded;
        juce::StringArray failures;
        auto cancelled = false;

        for (int index = 0; index < urls.size(); ++index)
        {
            if (cancelToken != nullptr && cancelToken->load())
            {
                cancelled = true;
                break;
            }

            const auto url = urls[index];
            const auto displayUrl = url.length() > 60 ? url.substring (0, 57) + "..." : url;
            const auto processed = index + 1;
            juce::MessageManager::callAsync ([safeThis, processed, total, displayUrl]()
            {
                if (safeThis == nullptr)
                    return;
                safeThis->statusLabel.setText (Strings::tr ("Importing ") + juce::String (processed) + "/" + juce::String (total)
                                                   + ": " + displayUrl,
                                               juce::dontSendNotification);
            });

            juce::String error;
            const auto file = runOne (url, error);
            if (file.isNotEmpty())
                downloaded.add (file);
            else
                failures.add (displayUrl + " - " + error);
        }

        juce::MessageManager::callAsync ([safeThis, downloaded, failures, cancelled]() mutable
        {
            if (safeThis != nullptr)
                safeThis->finishUrlImport (downloaded, failures, cancelled);
        });
    }).detach();
}

void GuitarStemSplitAudioProcessorEditor::finishUrlImport (const juce::StringArray& downloaded,
                                                           const juce::StringArray& failures,
                                                           bool cancelled)
{
    urlImportInProgress = false;
    urlImportCancelToken = nullptr;
    importLinkButton.setButtonText (Strings::tr ("Import Link"));

    if (downloaded.isEmpty())
    {
        if (cancelled)
        {
            statusLabel.setText (Strings::tr ("Import cancelled. "), juce::dontSendNotification);
            return;
        }
        const auto detail = failures.isEmpty()
                                ? Strings::tr ("no files were downloaded")
                                : failures.joinIntoString ("; ").substring (0, 240);
        statusLabel.setText (Strings::tr ("Import failed: ") + detail, juce::dontSendNotification);
        return;
    }

    const juce::File first (downloaded[0]);
    juce::String summary = cancelled ? Strings::tr ("Import cancelled. ") : juce::String();
    summary << Strings::tr ("Imported ") << downloaded.size() << Strings::tr (" file(s)");
    if (! failures.isEmpty())
        summary << Strings::tr (", failed: ") << failures.size();
    summary << (downloaded.size() > 1 ? Strings::tr (". Starting with: ") : ": ") << first.getFileName();
    refreshDownloads();
    resized();
    if (! cancelled && ! cachedStatus.running)
    {
        importAudioFile (first);
        showSplitConfigurationDialog();
    }
    statusLabel.setText (summary, juce::dontSendNotification);
}

void GuitarStemSplitAudioProcessorEditor::searchTracksAsync (const juce::String& query,
                                                             const juce::String& source,
                                                             std::function<void (const juce::Array<juce::var>&)> onResults,
                                                             std::function<void (const juce::String&)> onError)
{
    const auto runtime = resolvePreviewStretchRuntime();
    const auto pythonRoot = runtime.pythonRoot;
    const auto sitePackages = runtime.sitePackages;
    const auto pythonExecutable = runtime.pythonExecutable;

    std::thread ([query, source, pythonRoot, sitePackages, pythonExecutable,
                  onResults, onError]() mutable
    {
        juce::StringArray cmd;
        juce::StringArray pythonPathEntries;
        pythonPathEntries.add (pythonRoot.getFullPathName());
        if (sitePackages.isDirectory())
            pythonPathEntries.add (sitePackages.getFullPathName());

        cmd.add ("/usr/bin/env");
        cmd.add ("PYTHONDONTWRITEBYTECODE=1");
        cmd.add ("PYTHONPATH=" + pythonPathEntries.joinIntoString (":"));
        cmd.add (pythonExecutable.getFullPathName());
        cmd.add ("-m");
        cmd.add ("guitar_stem_split");
        cmd.add ("search-urls");
        cmd.add ("--query");
        cmd.add (query);
        cmd.add ("--source");
        cmd.add (source);
        cmd.add ("--limit");
        cmd.add ("8");

        juce::ChildProcess process;
        if (! process.start (cmd, juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr))
        {
            juce::MessageManager::callAsync ([onError]() mutable
            {
                onError ("Unable to start the search command.");
            });
            return;
        }

        const auto output = process.readAllProcessOutput();
        process.waitForProcessToFinish (-1);
        if (process.getExitCode() != 0)
        {
            auto lastLine = output.trim();
            const auto lastNewline = lastLine.lastIndexOfChar ('\n');
            if (lastNewline >= 0)
                lastLine = lastLine.substring (lastNewline + 1).trim();
            if (lastLine.startsWith ("Search failed:"))
                lastLine = lastLine.fromFirstOccurrenceOf ("Search failed:", false, false).trim();
            juce::MessageManager::callAsync ([onError, lastLine]() mutable
            {
                onError (lastLine.isNotEmpty() ? lastLine : "The search failed.");
            });
            return;
        }

        const auto jsonStart = output.indexOfChar ('[');
        const auto parsed = juce::JSON::parse (jsonStart >= 0 ? output.substring (jsonStart) : output);
        juce::Array<juce::var> results;
        if (auto* array = parsed.getArray())
            results = *array;

        juce::MessageManager::callAsync ([onResults, results]() mutable
        {
            onResults (results);
        });
    }).detach();
}

void GuitarStemSplitAudioProcessorEditor::startPreviewPlayback()
{
    const auto lengthSeconds = getCurrentPreviewLengthSeconds();
    if (lengthSeconds <= 0.0)
        return;

    const auto position = practicePlayback.getPosition();
    const auto startPosition = loopEnabled && (position < loopStartSeconds || position >= loopEndSeconds)
                                 ? loopStartSeconds
                                 : shouldRestartPreviewFromBeginning (position, lengthSeconds) ? 0.0 : position;

    if (realtimeStretchSource.getInputSource() != getDesiredPreviewAudioSource())
        realtimeStretchSource.setInputSource (getDesiredPreviewAudioSource());
    attachPreviewAudioCallbackIfNeeded();
    previewPlaybackActive = true;
    syncMetronomeToPlaybackState();
    const auto count = countInEnabled && activeMetronomeBpm > 0.0
                         ? metronomeSource.getTotalPatternBeats() * 60.0 / activeMetronomeBpm : 0.0;
    practicePlayback.setLoop (loopStartSeconds, loopEnabled ? loopEndSeconds : 0.0);
    practicePlayback.setRate (selectedPlaybackRate);
    setAllPreviewPositions (startPosition);
    practicePlayback.start (lengthSeconds, count);
    refreshPreviewState();
}

void GuitarStemSplitAudioProcessorEditor::markLoopPoint (bool isStart)
{
    originalWaveformView.setPlayheadSeconds (practicePlayback.getPosition(), getCurrentPreviewLengthSeconds());
    originalWaveformView.markLoopPoint (isStart, juce::ModifierKeys::getCurrentModifiers().isShiftDown());
}

void GuitarStemSplitAudioProcessorEditor::syncMetronomeToPlaybackState()
{
    const auto shouldClick = previewPlaybackActive && metronomeEnabled && activeMetronomeBpm > 0.0;
    if (shouldClick)
    {
        metronomeSource.setTempo (activeMetronomeBpm);
        metronomeSource.setBeatOffsetSeconds (activeBeatOffsetSeconds);
        metronomeSource.setBeatGroupPattern (activeBeatGroups);
        if (! metronomeSource.isPlaying())
            metronomeSource.start();
    }
    else if (metronomeSource.isPlaying())
    {
        metronomeSource.stop();
    }
}

juce::var GuitarStemSplitAudioProcessorEditor::buildWorkspaceSnapshot()
{
    juce::DynamicObject::Ptr state = new juce::DynamicObject();
    juce::Array<juce::var> soloed, muted, loop;
    auto* volumes = new juce::DynamicObject();
    for (const auto& stem : stemTrackStates)
    {
        const auto name = stem.stemName.toLowerCase();
        if (stem.soloed)
            soloed.add (name);
        if (stem.muted)
            muted.add (name);
        volumes->setProperty (name, stem.volume);
    }
    if (loopEndSeconds > loopStartSeconds)
    {
        loop.add (loopStartSeconds);
        loop.add (loopEndSeconds);
    }
    // Every known field is present, including cleared values. Older versions
    // merged partial snapshots, so missing keys could revive stale settings.
    state->setProperty ("soloed", soloed);
    state->setProperty ("muted", muted);
    state->setProperty ("volumes", juce::var (volumes));
    state->setProperty ("monitor_mode", monitorMode == MonitorMode::original ? "original"
                                       : monitorMode == MonitorMode::guitar ? "guitar"
                                       : monitorMode == MonitorMode::backing ? "backing" : "custom");
    state->setProperty ("guitar_details", useGuitarDetails);
    state->setProperty ("loop", loop);
    state->setProperty ("loop_enabled", loopEnabled);
    state->setProperty ("speed", selectedPlaybackRate);
    state->setProperty ("key", selectedTransposeSemiTones);
    state->setProperty ("click_volume", activeClickVolume);
    state->setProperty ("bpm", activeMetronomeBpm);
    state->setProperty ("beat_offset_seconds", activeBeatOffsetSeconds);
    state->setProperty ("beat_pattern", formatBeatGroupPattern (activeBeatGroups));
    state->setProperty ("metronome", metronomeEnabled);
    state->setProperty ("count_in", countInEnabled);
    workspaceRevision = juce::jmax (workspaceRevision + 1, juce::Time::getCurrentTime().toMilliseconds());
    state->setProperty ("revision", workspaceRevision);

    return juce::var (state.get());
}

bool GuitarStemSplitAudioProcessorEditor::saveWorkspaceStateNow (bool synchronous)
{
    if (synchronous)
    {
        // Let the single writer drain before the editor and its pool go away.
        while (workspaceWriter.getNumJobs() > 0)
            juce::Thread::sleep (2);
        for (const auto& [key, save] : workspaceCache)
            if (save->failed.load())
                save->failed = ! TrackDatabase::saveWorkspace (trackDatabase.getHistorySourceFile(), key, save->snapshot);
    }

    if (! workspaceDirty || ! activeTrackMetadata || ! activeTrackMetadata->success)
        return false;
    const auto entryKey = activeTrackMetadata->workspaceKey();
    if (entryKey.isEmpty())
        return false;

    const auto save = std::make_shared<WorkspaceSave>();
    save->snapshot = buildWorkspaceSnapshot();
    workspaceCache[entryKey] = save;
    lastWorkspaceSaveAtMs = juce::Time::getMillisecondCounter();
    workspaceDirty = false;
    const auto file = trackDatabase.getHistorySourceFile();
    if (synchronous)
    {
        save->failed = workspaceDirty = ! TrackDatabase::saveWorkspace (file, entryKey, save->snapshot);
        return ! workspaceDirty;
    }

    workspaceWriter.addJob ([file, entryKey, save, safe = juce::Component::SafePointer (this)]
    {
        save->failed = ! TrackDatabase::saveWorkspace (file, entryKey, save->snapshot);
        if (save->failed.load())
            juce::MessageManager::callAsync ([safe, entryKey, save]
            {
                if (safe == nullptr || safe->workspaceCache[entryKey] != save)
                    return;
                if (safe->activeTrackMetadata && safe->activeTrackMetadata->workspaceKey() == entryKey)
                {
                    safe->workspaceDirty = true;
                    safe->statusLabel.setText (Strings::tr ("Practice settings could not be saved."), juce::dontSendNotification);
                }
            });
    });
    return true;
}

void GuitarStemSplitAudioProcessorEditor::applyWorkspaceStateForActiveTrack()
{
    if (! activeTrackMetadata)
        return;

    const auto& track = *activeTrackMetadata;
    auto snapshot = track.workspace;
    // Reselecting a track can beat the background save and library polling.
    if (auto cached = workspaceCache.find (track.workspaceKey()); cached != workspaceCache.end())
        if ((juce::int64) cached->second->snapshot["revision"] >= (juce::int64) snapshot["revision"])
        {
            snapshot = cached->second->snapshot;
            workspaceDirty = cached->second->failed.load();
        }
    auto* state = snapshot.getDynamicObject();
    if (state == nullptr)
        return;

    const auto number = [] (const juce::var& value, double fallback)
    {
        return value.isInt() || value.isInt64() || value.isDouble() ? (double) value : fallback;
    };
    const auto includes = [] (const juce::var& list, const juce::String& name)
    {
        if (auto* names = list.getArray())
            for (const auto& item : *names)
                if (item.toString().equalsIgnoreCase (name))
                    return true;
        return false;
    };

    auto* volumes = state->getProperty ("volumes").getDynamicObject();
    auto manual = false;
    for (auto& stem : stemTrackStates)
    {
        const auto name = stem.stemName.toLowerCase();
        stem.soloed = includes (state->getProperty ("soloed"), name);
        stem.muted = includes (state->getProperty ("muted"), name);
        if (volumes != nullptr)
            stem.volume = juce::jlimit (0.0, 1.5, number (volumes->getProperty (name), 1.0));
        manual = manual || stem.soloed || stem.muted || std::abs (stem.volume - 1.0) > 0.001;
    }
    useGuitarDetails = (bool) state->getProperty ("guitar_details");
    const auto mode = state->getProperty ("monitor_mode").toString();
    if (! stemTrackStates.empty())
    {
        if (mode == "guitar")
            monitorMode = MonitorMode::guitar;
        else if (mode == "backing")
            monitorMode = MonitorMode::backing;
        else if (mode == "custom" || (mode.isEmpty() && manual) || previewReaderSource == nullptr)
            monitorMode = MonitorMode::custom;
    }

    const auto loop = state->getProperty ("loop");
    if (loop.isArray() && loop.size() == 2)
    {
        const auto length = getCurrentPreviewLengthSeconds();
        loopStartSeconds = juce::jlimit (0.0, length, number (loop[0], 0.0));
        loopEndSeconds = juce::jlimit (loopStartSeconds, length, number (loop[1], 0.0));
        loopEnabled = loopEndSeconds - loopStartSeconds >= 0.01
                      && (! state->hasProperty ("loop_enabled") || (bool) state->getProperty ("loop_enabled"));
        originalWaveformView.setLoopRegion (loopStartSeconds, loopEndSeconds);
    }
    selectedPlaybackRate = juce::jlimit (0.35, 1.0, number (state->getProperty ("speed"), 1.0));
    selectedTransposeSemiTones = juce::roundToInt (juce::jlimit (-12.0, 12.0, number (state->getProperty ("key"), 0.0)));
    realtimeStretchSource.setRate (selectedPlaybackRate);
    realtimeStretchSource.setPitchSemiTones (selectedTransposeSemiTones);
    practicePlayback.setRate (selectedPlaybackRate);
    activeClickVolume = juce::jlimit (0.0, 1.5, number (state->getProperty ("click_volume"), 1.0));
    clickVolumeSlider.setValue (activeClickVolume, juce::dontSendNotification);
    metronomeSource.setClickVolume (activeClickVolume);
    const auto bpm = number (state->getProperty ("bpm"), activeMetronomeBpm);
    if (bpm == 0.0 || (bpm >= 30.0 && bpm <= 300.0))
        activeMetronomeBpm = bpm;
    activeBeatOffsetSeconds = juce::jlimit (-2.0, 2.0, number (state->getProperty ("beat_offset_seconds"), 0.0));
    const auto groups = parseBeatGroupPatternText (state->getProperty ("beat_pattern").toString());
    if (! groups.empty())
        activeBeatGroups = groups;
    metronomeEnabled = (bool) state->getProperty ("metronome");
    countInEnabled = (bool) state->getProperty ("count_in");
    metronomeSource.setTempo (juce::jmax (30.0, activeMetronomeBpm));
    metronomeSource.setBeatOffsetSeconds (activeBeatOffsetSeconds);
    metronomeSource.setBeatGroupPattern (activeBeatGroups);
}

void GuitarStemSplitAudioProcessorEditor::refreshStemLanes()
{
    if (stemsBounds.isEmpty())
        return;
    const auto hasParent = std::any_of (stemTrackStates.begin(), stemTrackStates.end(),
                                         [] (const auto& st) { return st.stemName == "GUITAR"; });
    int count = 0;
    for (int i = 0; i < stemLanes.size(); ++i)
    {
        const bool show = i < (int) stemTrackStates.size() && (! hasParent || detailsExpanded
                           || ! isGuitarDetail (stemTrackStates[(size_t) i].stemName));
        stemLanes[i]->setVisible (show);
        if (show)
            ++count;
    }
    detailsButton.setButtonText (Strings::tr (detailsExpanded ? "Hide lead / rhythm" : "Show lead / rhythm"));
    const int gap = 4;
    const int height = juce::jlimit (56, 88, (stemsBounds.getHeight() + gap) / juce::jmax (1, count) - gap);
    const int total = count * (height + gap) - gap;
    int width = stemsBounds.getWidth() - (total > stemsBounds.getHeight() ? stemsViewport.getScrollBarThickness() + 3 : 0);
    int y = 0;
    for (auto* lane : stemLanes)
        if (lane->isVisible())
        {
            lane->setBounds (0, y, width, height);
            y += height + gap;
        }
    stemsViewportContent.setSize (width, juce::jmax (stemsBounds.getHeight(), total));
    updateStemLanePlayheads();
}

void GuitarStemSplitAudioProcessorEditor::refreshPracticeButtons()
{
    auto has = [&] (const juce::String& name)
    {
        return std::any_of (stemTrackStates.begin(), stemTrackStates.end(),
                            [&] (const auto& st) { return st.stemName == name; });
    };
    const bool audio = previewReaderSource != nullptr;
    originalButton.setEnabled (audio);
    guitarButton.setEnabled (has ("GUITAR") || has ("LEAD_GUITAR") || has ("RHYTHM_GUITAR"));
    backingButton.setEnabled (has ("DRUMS") || has ("BASS") || has ("VOCALS"));
    mixButton.setEnabled (! stemTrackStates.empty());
    originalButton.setToggleState (audio && monitorMode == MonitorMode::original, juce::dontSendNotification);
    guitarButton.setToggleState (monitorMode == MonitorMode::guitar, juce::dontSendNotification);
    backingButton.setToggleState (monitorMode == MonitorMode::backing, juce::dontSendNotification);
    mixButton.setToggleState (monitorMode == MonitorMode::custom, juce::dontSendNotification);
    markAButton.setEnabled (audio || ! stemTrackStates.empty());
    markBButton.setEnabled (audio || ! stemTrackStates.empty());
    resetButton.setEnabled (audio || ! stemTrackStates.empty());
    exportButton.setEnabled (! exportBusy && ! stemTrackStates.empty());

    if (stemTrackStates.empty())
        stemsHintLabel.setText (Strings::tr (cachedStatus.running ? "Separating… You can listen to the original."
            : audio ? "No playable stems. Add this song to split it."
            : activeTrackMetadata ? "Original file missing" : "Isolate guitar or play along with the backing track, locally."),
            juce::dontSendNotification);
}

void GuitarStemSplitAudioProcessorEditor::updateStemLanePlayheads()
{
    const auto positionSeconds = masterTimelineSeconds;
    const auto lengthSeconds = getCurrentPreviewLengthSeconds();

    for (auto* lane : stemLanes)
    {
        if (lane->isVisible())
            lane->setPlayheadSeconds (positionSeconds, lengthSeconds);
    }
}

void GuitarStemSplitAudioProcessorEditor::refreshStemSelectionVisuals()
{
    for (int laneIndex = 0; laneIndex < stemLanes.size(); ++laneIndex)
    {
        if (auto* lane = stemLanes[laneIndex])
            lane->setSelectedState (selectedStemLaneIndices.count (laneIndex) != 0);
    }
}

void GuitarStemSplitAudioProcessorEditor::handleStemLaneSelectionRequest (int laneIndex, juce::ModifierKeys modifiers)
{
    if (laneIndex < 0 || laneIndex >= (int) stemTrackStates.size())
        return;

    if (modifiers.isShiftDown() && stemSelectionAnchorIndex >= 0 && stemSelectionAnchorIndex < (int) stemTrackStates.size())
    {
        selectedStemLaneIndices.clear();
        const auto start = juce::jmin (stemSelectionAnchorIndex, laneIndex);
        const auto end = juce::jmax (stemSelectionAnchorIndex, laneIndex);

        for (int index = start; index <= end; ++index)
            selectedStemLaneIndices.insert (index);
    }
    else if (modifiers.isCommandDown())
    {
        if (selectedStemLaneIndices.count (laneIndex) != 0)
            selectedStemLaneIndices.erase (laneIndex);
        else
            selectedStemLaneIndices.insert (laneIndex);

        stemSelectionAnchorIndex = laneIndex;
    }
    else
    {
        selectedStemLaneIndices.clear();
        selectedStemLaneIndices.insert (laneIndex);
        stemSelectionAnchorIndex = laneIndex;
    }

    if (selectedStemLaneIndices.empty())
        stemSelectionAnchorIndex = -1;

    refreshStemSelectionVisuals();
}

std::vector<int> GuitarStemSplitAudioProcessorEditor::getGroupedStemLaneIndices (int triggerLaneIndex) const
{
    std::vector<int> indices;

    if (selectedStemLaneIndices.count (triggerLaneIndex) != 0 && selectedStemLaneIndices.size() > 1)
    {
        for (const auto index : selectedStemLaneIndices)
            if (index >= 0 && index < (int) stemTrackStates.size())
                indices.push_back (index);
    }
    else if (triggerLaneIndex >= 0 && triggerLaneIndex < (int) stemTrackStates.size())
    {
        indices.push_back (triggerLaneIndex);
    }

    return indices;
}

void GuitarStemSplitAudioProcessorEditor::selectMonitorMode (MonitorMode mode)
{
    monitorMode = mode == MonitorMode::original && previewReaderSource == nullptr && ! stemTrackStates.empty()
                    ? MonitorMode::custom : mode;
    useGuitarDetails = std::none_of (stemTrackStates.begin(), stemTrackStates.end(),
                                    [] (const auto& state) { return state.stemName == "GUITAR"; });
    for (auto& state : stemTrackStates)
    {
        const bool guitar = state.stemName == "GUITAR" || isGuitarDetail (state.stemName);
        state.soloed = mode == MonitorMode::guitar && guitar;
        state.muted = mode == MonitorMode::backing && guitar;
    }
    updateStemMixControls();
    rebuildStemMonitorInputs();
    workspaceDirty = true;
    refreshPreviewState();
}

bool GuitarStemSplitAudioProcessorEditor::activateStemMix (int laneIndex)
{
    auto changed = monitorMode != MonitorMode::custom;
    monitorMode = MonitorMode::custom;
    const auto& name = stemTrackStates[(size_t) laneIndex].stemName;
    if (name == "GUITAR" || isGuitarDetail (name))
    {
        changed = changed || useGuitarDetails != isGuitarDetail (name);
        useGuitarDetails = isGuitarDetail (name);
    }
    return changed;
}

void GuitarStemSplitAudioProcessorEditor::updateStemMixControls()
{
    const auto hasParent = std::any_of (stemTrackStates.begin(), stemTrackStates.end(),
                                        [] (const auto& state) { return state.stemName == "GUITAR"; });
    const auto hasDetails = std::any_of (stemTrackStates.begin(), stemTrackStates.end(),
                                         [] (const auto& state) { return isGuitarDetail (state.stemName); });
    useGuitarDetails = hasDetails && (useGuitarDetails || ! hasParent);
    for (size_t i = 0; i < stemTrackStates.size(); ++i)
    {
        auto& state = stemTrackStates[i];
        // Never sum the parent guitar with its lead/rhythm decomposition.
        if ((state.stemName == "GUITAR" && useGuitarDetails)
            || (isGuitarDetail (state.stemName) && ! useGuitarDetails))
            state.soloed = state.muted = false;
        if (state.soloed)
            state.muted = false;
        if (auto* lane = stemLanes[(int) i])
        {
            lane->setSoloState (state.soloed);
            lane->setMuteState (state.muted);
            lane->setVolume (state.volume);
        }
        if (state.transport != nullptr)
        {
            const juce::ScopedLock sl (practicePlayback.getLock());
            state.transport->setGain ((float) state.volume);
        }
    }
}

void GuitarStemSplitAudioProcessorEditor::applyGroupedStemSoloState (int triggerLaneIndex, bool shouldSolo)
{
    activateStemMix (triggerLaneIndex);
    for (const auto index : getGroupedStemLaneIndices (triggerLaneIndex))
    {
        auto& state = stemTrackStates[(size_t) index];
        state.soloed = shouldSolo;
        if (shouldSolo)
            state.muted = false;
    }
    updateStemMixControls();
    rebuildStemMonitorInputs();
    workspaceDirty = true;
    refreshPreviewState();
}

void GuitarStemSplitAudioProcessorEditor::applyGroupedStemMuteState (int triggerLaneIndex, bool shouldMute)
{
    activateStemMix (triggerLaneIndex);
    for (const auto index : getGroupedStemLaneIndices (triggerLaneIndex))
    {
        auto& state = stemTrackStates[(size_t) index];
        state.muted = shouldMute;
        if (shouldMute)
            state.soloed = false;
    }
    updateStemMixControls();
    rebuildStemMonitorInputs();
    workspaceDirty = true;
    refreshPreviewState();
}

void GuitarStemSplitAudioProcessorEditor::beginGroupedStemDrag (int triggerLaneIndex)
{
    if (triggerLaneIndex < 0 || triggerLaneIndex >= (int) stemTrackStates.size())
        return;

    if (selectedStemLaneIndices.count (triggerLaneIndex) == 0)
    {
        selectedStemLaneIndices.clear();
        selectedStemLaneIndices.insert (triggerLaneIndex);
        stemSelectionAnchorIndex = triggerLaneIndex;
        refreshStemSelectionVisuals();
    }

    juce::StringArray files;
    for (const auto index : getGroupedStemLaneIndices (triggerLaneIndex))
    {
        const auto& file = stemTrackStates[(size_t) index].file;
        if (file.existsAsFile())
            files.add (file.getFullPathName());
    }

    if (files.isEmpty())
        return;

    juce::DragAndDropContainer::performExternalDragDropOfFiles (files, false, this);
}

void GuitarStemSplitAudioProcessorEditor::loadStemLanesFromManifest (const juce::File& manifestFile)
{
    const auto modified = manifestFile.getLastModificationTime();
    if (loadedManifestFile == manifestFile && loadedManifestModified == modified)
        return;

    const auto parsed = juce::JSON::parse (manifestFile.loadFileAsString());
    auto* object = parsed.getDynamicObject();
    if (object == nullptr)
        return;

    juce::StringPairArray paths;
    for (const auto* section : { "stems", "guitar_detail" })
        if (auto* data = object->getProperty (section).getDynamicObject())
            for (const auto& prop : data->getProperties())
                paths.set (prop.name.toString().toLowerCase(), prop.value.toString());

    loadedManifestFile = manifestFile;
    loadedManifestModified = modified;
    detachPreviewAudioCallbackIfNeeded();
    practicePlayback.stop();
    stemsMixer.removeAllInputs();
    stemTrackStates.clear();
    selectedStemLaneIndices.clear();
    stemSelectionAnchorIndex = -1;
    detailsExpanded = ! paths.containsKey ("guitar");
    stemsViewport.setViewPosition (0, 0);

    int laneIndex = 0;
    for (auto* lane : stemLanes)
    {
        lane->setVisible (false);
        lane->clearStem();
    }

    juce::StringArray ordered { "guitar", "lead_guitar", "rhythm_guitar", "vocals", "drums", "bass", "piano", "other" };
    for (const auto& key : paths.getAllKeys())
        ordered.addIfNotAlreadyThere (key);
    for (const auto& key : ordered)
    {
        if (laneIndex >= stemLanes.size())
            break;
        if (paths[key].isEmpty())
            continue;
        const auto stemFile = manifestFile.getSiblingFile (paths[key]);
        if (! stemFile.existsAsFile())
            continue;

        StemTrackState state;
        state.stemName = key.toUpperCase();
        state.file = stemFile;
        std::unique_ptr<juce::AudioFormatReader> reader (previewFormatManager.createReaderFor (stemFile));
        if (reader == nullptr)
            continue;

        state.playbackFile = stemFile;
        state.readerSource = std::make_unique<juce::AudioFormatReaderSource> (reader.release(), true);
        state.transport = std::make_unique<juce::AudioTransportSource>();
        state.transport->setSource (state.readerSource.get(), previewReadAheadSamples, &previewReadThread,
                                    state.readerSource->getAudioFormatReader()->sampleRate);
        state.transport->setPosition (0.0);
        stemTrackStates.push_back (std::move (state));

        auto* lane = stemLanes[laneIndex++];

        lane->setStemName (stemTrackStates.back().stemName);
        lane->setStemFile (stemFile);
        lane->setSoloState (false);
        lane->setMuteState (false);
        lane->setVisible (true);
    }

    stemsHintLabel.setText (
        laneIndex > 0 ? "Loaded " + juce::String (laneIndex) + " aligned stems from the last separation run."
                      : "Separated stems will appear here after a successful run.",
        juce::dontSendNotification
    );

    refreshStemLanes();
    refreshStemSelectionVisuals();
    rebuildStemMonitorInputs();
    resized();
}

void GuitarStemSplitAudioProcessorEditor::importAudioFile (const juce::File& file)
{
    if (! file.existsAsFile())
        return;

    clearTrackPreview();
    trackListBox.deselectAllRows();
    audioProcessor.setSelectedInputFile (file);
    lastPreviewFile = file;
    originalWaveformView.setFile (file);
    loadStandalonePreviewFile (file);
    resized();
    statusLabel.setText (Strings::tr ("Source ready. Original waveform prepared for preview and seeking."), juce::dontSendNotification);
    realtimeStretchSource.setInputSource (getDesiredPreviewAudioSource());
    refreshPreviewState();
}

bool GuitarStemSplitAudioProcessorEditor::loadStandalonePreviewFile (const juce::File& file)
{
    std::unique_ptr<juce::AudioFormatReader> reader (previewFormatManager.createReaderFor (file));
    if (reader == nullptr)
    {
        clearStandalonePreviewFile();
        return false;
    }

    auto newReaderSource = std::make_unique<juce::AudioFormatReaderSource> (reader.release(), true);
    practicePlayback.stop();
    detachPreviewAudioCallbackIfNeeded();
    previewTransport.setSource (nullptr);
    previewReaderSource.reset();

    previewTransport.setSource (newReaderSource.get(), previewReadAheadSamples, &previewReadThread,
                                newReaderSource->getAudioFormatReader()->sampleRate);
    applyStandalonePreviewGain();
    previewReaderSource = std::move (newReaderSource);
    previewTransport.setPosition (0.0);
    realtimeStretchSource.setInputSource (getDesiredPreviewAudioSource());
    realtimeStretchSource.reset();
    return true;
}

void GuitarStemSplitAudioProcessorEditor::clearStandalonePreviewFile()
{
    practicePlayback.stop();
    detachPreviewAudioCallbackIfNeeded();
    previewTransport.setSource (nullptr);
    previewReaderSource.reset();
    loopEnabled = false;
    loopStartSeconds = 0.0;
    loopEndSeconds = 0.0;
    lastPreviewFile = juce::File();
    originalWaveformView.clear();
    realtimeStretchSource.setInputSource (nullptr);
    realtimeStretchSource.reset();
}

bool GuitarStemSplitAudioProcessorEditor::isStandalonePreviewBypassed() const
{
    if (auto* bypassValue = audioProcessor.getValueTreeState().getRawParameterValue ("bypass"))
        return bypassValue->load() > 0.5f;

    return bypassToggle.getToggleState();
}

void GuitarStemSplitAudioProcessorEditor::applyStandalonePreviewGain()
{
    lastPreviewBypassed = isStandalonePreviewBypassed();
    // Keep standalone preview audible even if the processor bypass state was saved on.
    const auto gain = juce::Decibels::decibelsToGain ((float) outputGainSlider.getValue(), -60.0f);
    previewPlayer.setGain (gain);
}

juce::AudioSource* GuitarStemSplitAudioProcessorEditor::getDesiredPreviewAudioSource()
{
    return shouldMonitorStems()
             ? static_cast<juce::AudioSource*> (&stemsMixer)
             : static_cast<juce::AudioSource*> (&previewTransport);
}

void GuitarStemSplitAudioProcessorEditor::requestPitchPreservedPreviewRate (double rate)
{
    workspaceDirty = true;
    selectedPlaybackRate = juce::jlimit (0.35, 1.0, rate);
    // SoundTouch is prepared when the device attaches. Setting these values
    // before the first play must not render a second, pre-stretched file.
    {
        const juce::ScopedLock sl (practicePlayback.getLock());
        realtimeStretchSource.setRate (selectedPlaybackRate);
        realtimeStretchSource.setPitchSemiTones (selectedTransposeSemiTones);
        practicePlayback.setRate (selectedPlaybackRate);
        setAllPreviewPositions (practicePlayback.getPosition());
    }
    refreshPreviewState();
}

bool GuitarStemSplitAudioProcessorEditor::shouldMonitorStems() const
{
    return ! stemTrackStates.empty() && (monitorMode != MonitorMode::original || previewReaderSource == nullptr);
}

bool GuitarStemSplitAudioProcessorEditor::shouldIncludeStemInMonitor (const StemTrackState& state, bool anySolo) const
{
    if (state.stemName == "GUITAR" && useGuitarDetails)
        return false;
    if (isGuitarDetail (state.stemName) && ! useGuitarDetails)
        return false;
    return ! state.muted && (! anySolo || state.soloed);
}

double GuitarStemSplitAudioProcessorEditor::getSynchronizedTimelinePositionSeconds() const
{
    return practicePlayback.getPosition();
}

void GuitarStemSplitAudioProcessorEditor::rebuildStemMonitorInputs()
{
    const juce::ScopedLock sl (practicePlayback.getLock());
    stemsMixer.removeAllInputs();
    bool anySolo = false;
    for (const auto& state : stemTrackStates)
        anySolo = anySolo || (state.soloed && shouldIncludeStemInMonitor (state, false));

    for (auto& state : stemTrackStates)
    {
        state.includedInMix = state.transport != nullptr && shouldIncludeStemInMonitor (state, anySolo);
        if (state.includedInMix)
            stemsMixer.addInputSource (state.transport.get(), false);
    }

    syncMonitoringSourceToTrackState();
}

void GuitarStemSplitAudioProcessorEditor::syncMonitoringSourceToTrackState()
{
    auto* const desired = getDesiredPreviewAudioSource();
    if (realtimeStretchSource.getInputSource() != desired)
        realtimeStretchSource.setInputSource (desired);

    if (practicePlayback.isRunning())
        seekPreviewSources (practicePlayback.getPosition());
}

void GuitarStemSplitAudioProcessorEditor::seekPreviewSources (double seconds)
{
    // Called from the audio thread on loop wrap, and under the same lock for
    // UI changes. Only pull the active source. AudioTransportSource::stop()
    // would wait for a render callback that disconnected lanes never receive.
    if (realtimeStretchSource.getInputSource() == &stemsMixer)
    {
        for (auto& state : stemTrackStates)
            if (state.includedInMix)
            {
                state.transport->setPosition (seconds);
                state.transport->start();
            }
    }
    else
    {
        previewTransport.setPosition (seconds);
        previewTransport.start();
    }
    realtimeStretchSource.reset();
}

void GuitarStemSplitAudioProcessorEditor::setAllPreviewPositions (double seconds)
{
    masterTimelineSeconds = juce::jlimit (0.0, getCurrentPreviewLengthSeconds(), seconds);
    practicePlayback.setPosition (masterTimelineSeconds);
}

double GuitarStemSplitAudioProcessorEditor::getCurrentPreviewPositionSeconds() const
{
    return practicePlayback.getPosition();
}

double GuitarStemSplitAudioProcessorEditor::getCurrentPreviewLengthSeconds() const
{
    const auto duration = [] (const auto& source)
    {
        auto* reader = source->getAudioFormatReader();
        return reader->sampleRate > 0.0 ? (double) reader->lengthInSamples / reader->sampleRate : 0.0;
    };
    if (previewReaderSource != nullptr)
        return duration (previewReaderSource);

    double length = 0.0;
    for (const auto& state : stemTrackStates)
        if (state.readerSource != nullptr)
            length = juce::jmax (length, duration (state.readerSource));
    return length;
}

void GuitarStemSplitAudioProcessorEditor::attachPreviewAudioCallbackIfNeeded()
{
    if (audioProcessor.wrapperType == juce::AudioProcessor::wrapperType_AudioUnit
        || audioProcessor.wrapperType == juce::AudioProcessor::wrapperType_VST3)
    {
        if (! previewAudioCallbackAttached)
            audioProcessor.setHostPreview (&practicePlayback);
        previewAudioCallbackAttached = true;
        return;
    }
#if JucePlugin_Build_Standalone
    if (! previewAudioCallbackAttached)
        if (auto* holder = juce::StandalonePluginHolder::getInstance())
        {
            holder->deviceManager.addAudioCallback (&previewPlayer);
            previewAudioCallbackAttached = true;
        }
#endif
}

void GuitarStemSplitAudioProcessorEditor::detachPreviewAudioCallbackIfNeeded()
{
    if (audioProcessor.wrapperType == juce::AudioProcessor::wrapperType_AudioUnit
        || audioProcessor.wrapperType == juce::AudioProcessor::wrapperType_VST3)
    {
        if (previewAudioCallbackAttached)
            audioProcessor.setHostPreview (nullptr);
        previewAudioCallbackAttached = false;
        return;
    }
#if JucePlugin_Build_Standalone
    if (previewAudioCallbackAttached)
        if (auto* holder = juce::StandalonePluginHolder::getInstance())
        {
            holder->deviceManager.removeAudioCallback (&previewPlayer);
            previewAudioCallbackAttached = false;
        }
#endif
}

void GuitarStemSplitAudioProcessorEditor::refreshRunButtonAppearance()
{
    const auto isActive = cachedStatus.running && activeTab == EditorTab::separation;
    const auto pulse = isActive ? (float) (0.5 + 0.5 * std::sin (juce::Time::getMillisecondCounterHiRes() * 0.008)) : 0.0f;
    const auto fill = isActive ? Theme::panelRaised().interpolatedWith (Theme::accent(), 0.10f + 0.06f * pulse)
                               : Theme::panelRaised().interpolatedWith (Theme::accent(), 0.10f);
    styleButton (runButton, fill, Theme::text());
}

void GuitarStemSplitAudioProcessorEditor::refreshSettingsSummary()
{
    const auto currentOutput = exportBase;
    const auto outputText = currentOutput != juce::File() && currentOutput.getFullPathName().isNotEmpty()
                              ? currentOutput.getFullPathName()
                              : Strings::tr ("Same folder as the imported source file");
    settingsPathLabel.setText (Strings::tr ("Default export path: ") + outputText, juce::dontSendNotification);

    auto deviceText = Strings::tr ("Audio follows your DAW output.");
#if JucePlugin_Build_Standalone
    if (audioProcessor.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
        if (auto* holder = juce::StandalonePluginHolder::getInstance())
        {
            auto* device = holder->deviceManager.getCurrentAudioDevice();
            deviceText = device == nullptr ? Strings::tr ("No active output device") : device->getName();
        }
#endif
    settingsAudioLabel.setText (deviceText, juce::dontSendNotification);
    settingsHintLabel.setText (Strings::tr ("Cloud is optional. Store your MVSep token in ~/.guitar_stem_split/mvsep_api_token.txt"),
                               juce::dontSendNotification);
}

void GuitarStemSplitAudioProcessorEditor::ensureStandaloneAudioDeviceReady()
{
#if JucePlugin_Build_Standalone
    if (auto* holder = juce::StandalonePluginHolder::getInstance())
    {
        auto* device = holder->deviceManager.getCurrentAudioDevice();
        const auto noOutputs = device == nullptr || device->getActiveOutputChannels().countNumberOfSetBits() == 0;

        if (noOutputs)
        {
            holder->deviceManager.initialiseWithDefaultDevices (0, 2);
            refreshSettingsSummary();
        }
    }
#endif
}

void GuitarStemSplitAudioProcessorEditor::openStandaloneAudioSettings()
{
#if JucePlugin_Build_Standalone
    if (auto* holder = juce::StandalonePluginHolder::getInstance())
        holder->showAudioSettingsDialog();
#endif
}

bool GuitarStemSplitAudioProcessorEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    if (activeTab != EditorTab::separation || cachedStatus.running || files.isEmpty())
        return false;

    const juce::File file (files[0]);
    return file.hasFileExtension ("wav;mp3;flac;m4a");
}

void GuitarStemSplitAudioProcessorEditor::fileDragEnter (const juce::StringArray& files, int x, int y)
{
    juce::ignoreUnused (x, y);
    dragActive = isInterestedInFileDrag (files);
    originalWaveformView.setDragActive (dragActive);
    repaint (waveformBounds);
}

void GuitarStemSplitAudioProcessorEditor::fileDragExit (const juce::StringArray& files)
{
    juce::ignoreUnused (files);
    dragActive = false;
    originalWaveformView.setDragActive (false);
    repaint (waveformBounds);
    refreshPreviewState();
}

void GuitarStemSplitAudioProcessorEditor::filesDropped (const juce::StringArray& files, int x, int y)
{
    juce::ignoreUnused (x, y);

    if (isInterestedInFileDrag (files))
    {
        importAudioFile (juce::File (files[0]));
        showSplitConfigurationDialog();
    }

    dragActive = false;
    originalWaveformView.setDragActive (false);
    repaint (waveformBounds);
    refreshUi();
}

juce::File GuitarStemSplitAudioProcessorEditor::historyFile() const
{
    auto newPath = getApplicationSupportStateDirectory().getChildFile ("history.json");
    if (newPath.existsAsFile())
        return newPath;

    auto legacyPath = juce::File::getSpecialLocation (juce::File::userHomeDirectory)
        .getChildFile (".guitar_stem_split")
        .getChildFile ("history.json");
    if (legacyPath.existsAsFile())
        return legacyPath;

    return newPath;
}

void GuitarStemSplitAudioProcessorEditor::refreshHistory (bool force)
{
    if (! force && activeTab != EditorTab::history)
        return;

    const auto now = juce::Time::getMillisecondCounter();
    if (! force && (now - lastHistoryPollMs) < 1000u)
        return;

    lastHistoryPollMs = now;
    const auto file = historyFile();
    if (! file.existsAsFile())
    {
        historyEntries.clear();
        historyBox.clear (juce::dontSendNotification);
        for (auto* b : { &openHistoryManifestButton, &openHistoryLogButton, &openHistoryOutputButton })
            b->setEnabled (false);
        historyDetailLabel.setText (Strings::tr ("No task history yet."), juce::dontSendNotification);
        return;
    }

    const auto modified = file.getLastModificationTime();
    if (! force && modified == historyLastModified)
        return;

    historyLastModified = modified;
    juce::String previousId;
    if (auto* previous = selectedHistoryEntry())
        previousId = previous->getProperty ("id", "").toString();
    historyEntries.clear();
    historyBox.clear (juce::dontSendNotification);

    const auto parsed = juce::JSON::parse (file.loadFileAsString());
    if (! parsed.isArray())
    {
        historyDetailLabel.setText (Strings::tr ("Task history file is invalid."), juce::dontSendNotification);
        return;
    }

    const auto* array = parsed.getArray();
    if (array == nullptr || array->isEmpty())
    {
        for (auto* b : { &openHistoryManifestButton, &openHistoryLogButton, &openHistoryOutputButton })
            b->setEnabled (false);
        historyDetailLabel.setText (Strings::tr ("No task history yet."), juce::dontSendNotification);
        return;
    }

    int itemId = 1;
    int restoredSelectionId = 0;
    for (const auto& entry : *array)
    {
        auto* object = entry.getDynamicObject();
        if (object == nullptr)
            continue;
        historyEntries.add (entry);
        const auto inputFile = juce::File (object->getProperty ("input_file").toString());
        const auto created = juce::Time ((juce::int64) ((double) object->getProperty ("created_at") * 1000.0));
        const auto label = created.formatted ("%Y-%m-%d  %H%M") + "     " + inputFile.getFileName() + "    /    "
            + ((bool) object->getProperty ("success") ? Strings::tr ("Split complete") : Strings::tr ("Failed"));
        historyBox.addItem (label, itemId);
        if (object->getProperty ("id").toString() == previousId)
            restoredSelectionId = itemId;
        ++itemId;
    }

    if (historyBox.getNumItems() > 0)
        historyBox.setSelectedId (restoredSelectionId > 0 ? restoredSelectionId : 1, juce::dontSendNotification);

    updateHistoryDetail();
}

void GuitarStemSplitAudioProcessorEditor::refreshMvsepAccountInfo()
{
    mvsepInfoLabel.setText (Strings::tr ("MVSep: checking account status..."), juce::dontSendNotification);
    const juce::Component::SafePointer<GuitarStemSplitAudioProcessorEditor> safeThis (this);

    std::thread (
        [safeThis]()
        {
            if (safeThis == nullptr)
                return;

            juce::String output, error;
            runPythonModuleCommand ({ "mvsep-user" }, output, error);
            juce::MessageManager::callAsync (
                [safeThis, output]()
                {
                    if (safeThis == nullptr)
                        return;
                    const auto parsed = juce::JSON::parse (output);
                    auto* object = parsed.getDynamicObject();
                    if (object == nullptr)
                    {
                        safeThis->mvsepInfoLabel.setText (Strings::tr ("MVSep: account info unavailable."), juce::dontSendNotification);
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
        historyDetailLabel.setText (Strings::tr ("History details unavailable."), juce::dontSendNotification);
        return;
    }

    auto value = [object] (const char* key) { return object->getProperty (key).toString(); };
    auto provider = value ("provider");
    if (provider.isEmpty())
        provider = object->getProperty ("manifest").getProperty ("guitar_split", {}).getProperty ("provider", "").toString();
    if (provider == "local-feature")
        provider = Strings::tr ("Local features");
    if (provider == "none")
        provider = Strings::tr ("Local six stems");
    const auto output = value ("output_dir");
    juce::String detail = juce::File (value ("input_file")).getFileName() + "    /    " + value ("output_format").toUpperCase();
    detail << "\n\n" << Strings::tr ("Stems") << "    " << value ("stem_count")
           << "       " << Strings::tr ("Guitar details") << "    " << value ("guitar_detail_count") << "       " << provider
           << "\n\n" << Strings::tr ("Output folder") << "\n" << output;
    if (value ("warning").isNotEmpty() || value ("error").isNotEmpty())
        detail << "\n\n" << value ("warning") << value ("error");
    historyDetailLabel.setText (detail, juce::dontSendNotification);
    openHistoryOutputButton.setEnabled (juce::File (output).isDirectory());
    openHistoryLogButton.setEnabled (juce::File (value ("log_file")).existsAsFile());
    openHistoryManifestButton.setEnabled (juce::File (value ("manifest_file")).existsAsFile());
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
        return juce::String::formatted ("%d:%02d:%02d", hours, minutes, seconds);

    return juce::String::formatted ("%02d:%02d", minutes, seconds);
}

juce::String GuitarStemSplitAudioProcessorEditor::translateBackendMessage (const juce::String& message) const
{
    if (! Strings::isChineseLocale() || message.isEmpty())
        return message;

    // The Python backend keeps emitting an English status protocol (the app parses
    // prefixes like "Demucs chunk "); translation happens only at display time.
    if (message == "Stage 4/4: Writing manifest"
        || message == "Stage 4/4: Separation finished"
        || message == "Stage 2/4: Separating guitar stem into lead and rhythm"
        || message == "Stage 2/4: Re-extracting guitar lane with becruily Mel-Band RoFormer")
        return Strings::tr (message);

    if (message.startsWith ("Stage 1/4: Preparing pipeline on "))
    {
        const auto device = message.fromFirstOccurrenceOf ("Stage 1/4: Preparing pipeline on ", false, false).trim();
        return Strings::tr ("Stage 1/4: Preparing pipeline on ") + device;
    }

    if (message.startsWith ("Stage 2/4: Starting ") && message.contains (" on "))
    {
        const auto rest = message.fromFirstOccurrenceOf ("Stage 2/4: Starting ", false, false);
        const auto model = rest.upToFirstOccurrenceOf (" on ", false, false);
        const auto file = rest.fromFirstOccurrenceOf (" on ", false, false);
        return Strings::tr ("Stage 2/4: Starting ") + model + Strings::tr (" on ") + file;
    }

    if (message.startsWith ("Stage 2/4: Demucs chunk ") && message.contains (" complete... elapsed "))
    {
        const auto rest = message.fromFirstOccurrenceOf ("Stage 2/4: Demucs chunk ", false, false);
        const auto progress = rest.upToFirstOccurrenceOf (" complete... elapsed ", false, false);
        const auto elapsed = rest.fromFirstOccurrenceOf (" complete... elapsed ", false, false);
        return Strings::tr ("Stage 2/4: Demucs chunk ") + progress + Strings::tr (" complete... elapsed ") + elapsed;
    }

    if (message.startsWith ("Stage 2/4: Exporting stem "))
    {
        const auto rest = message.fromFirstOccurrenceOf ("Stage 2/4: Exporting stem ", false, false);
        return Strings::tr ("Stage 2/4: Exporting stem ") + rest;
    }

    return Strings::tr (message);
}

juce::String GuitarStemSplitAudioProcessorEditor::buildRunningSummary (const BackendBridge::Status& status) const
{
    juce::StringArray parts;

    if (activeRuntimeDevice.isNotEmpty())
        parts.add (activeRuntimeDevice);

    if (status.message.contains ("Demucs chunk "))
    {
        parts.add (
            Strings::tr ("Chunk ")
            + status.message.fromFirstOccurrenceOf ("Demucs chunk ", false, false)
                  .upToFirstOccurrenceOf (" complete", false, false)
        );
    }
    else if (status.message.contains ("Exporting stem "))
    {
        parts.add (
            Strings::tr ("Export ")
            + status.message.fromFirstOccurrenceOf ("Exporting stem ", false, false)
                  .upToFirstOccurrenceOf (" (", false, false)
        );
    }
    else if (status.phase == "prepare")
    {
        parts.add (Strings::tr ("Preparing"));
    }
    else if (status.phase == "stage-1" && status.message.isNotEmpty())
    {
        parts.add (translateBackendMessage (status.message));
    }
    else if (status.phase == "finalize")
    {
        parts.add (Strings::tr ("Finalizing"));
    }
    else if (status.phase == "stage-2" && status.message.isNotEmpty())
    {
        parts.add (translateBackendMessage (status.message));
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
    addSongButton.setEnabled (! status.running);
    importLinkButton.setEnabled (! status.running || urlImportInProgress);
    downloadsBox.setEnabled (! status.running);
    if (! status.running)
        cancelButton.setButtonText (Strings::tr ("Cancel"));
    cancelButton.setEnabled (status.running && cancelButton.getButtonText() != Strings::tr ("Cancelling…"));
    openOutputButton.setEnabled (audioProcessor.getSelectedOutputDirectory().isDirectory());
    const auto separator = juce::String::fromUTF8 ("   ·   ");
    juce::String message;
    if (status.running)
        message = status.inputFile.getFileName() + separator + translateBackendMessage (status.message);
    else if (status.phase == "cancelled")
        message = Strings::tr ("Split cancelled");
    else if (status.failed)
        message = Strings::tr ("Split failed") + separator + (status.error.isNotEmpty() ? status.error : status.message);
    else if (status.finished)
        message = status.inputFile.getFileName() + separator + Strings::tr ("Split complete")
                + (status.warning.isNotEmpty() ? separator + status.warning
                   : status.provider == "local-feature" ? separator + Strings::tr ("Estimated lead and rhythm") : juce::String());
    else
        message = Strings::tr ("Space to play   ·   S solo   ·   M mute   ·   Double-click a stem level to reset");
    statusLabel.setColour (juce::Label::textColourId, status.failed || status.warning.isNotEmpty() ? Theme::danger() : Theme::textMuted());
    statusLabel.setText (message.upToFirstOccurrenceOf ("\n", false, false), juce::dontSendNotification);
    statusLabel.setTooltip (message);
}

void GuitarStemSplitAudioProcessorEditor::refreshDownloads()
{
    downloadsBox.clear (juce::dontSendNotification);
    downloadedPaths.clear();
    auto files = getApplicationSupportStateDirectory().getChildFile ("imports")
        .findChildFiles (juce::File::findFiles, true, "*.wav;*.mp3;*.flac;*.m4a");
    for (auto& file : files)
    {
        downloadedPaths.add (file.getFullPathName());
        downloadsBox.addItem (file.getFileName(), downloadedPaths.size());
    }
    downloadsBox.setTextWhenNothingSelected (Strings::tr ("Downloads") + "  (" + juce::String (downloadedPaths.size()) + ")");
}

void GuitarStemSplitAudioProcessorEditor::exportPracticeFiles()
{
    if (exportBusy || ! loadedManifestFile.existsAsFile())
        return;
    juce::File guitar;
    for (const auto& st : stemTrackStates)
        if (st.stemName == "GUITAR")
            guitar = st.file;
    const auto manifest = loadedManifestFile;
    const auto root = audioProcessor.getSelectedOutputDirectory();
    juce::PopupMenu menu;
    menu.addItem (1, Strings::tr ("Offline practice package"));
    menu.addItem (2, Strings::tr ("Left / right guitar channels"), guitar.existsAsFile());
    const juce::Component::SafePointer<GuitarStemSplitAudioProcessorEditor> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (exportButton),
        [safe, manifest, guitar, root] (int selection)
        {
            if (! safe || selection == 0)
                return;
            const bool package = selection == 1;
            const auto dest = root.getChildFile ((package ? "Practice - " : "LR - ") + juce::Uuid().toString().substring (0, 8));
            juce::StringArray args { package ? "practice-package" : "lr-split", package ? "--manifest-dir" : "--guitar",
                                     (package ? manifest.getParentDirectory() : guitar).getFullPathName(),
                                     "--output", dest.getFullPathName() };
            safe->exportBusy = true;
            safe->statusLabel.setText (Strings::tr ("Exporting…"), juce::dontSendNotification);
            juce::Thread::launch ([safe, args, dest, package]
            {
                juce::String output, error;
                const auto launchError = runPythonModuleCommand (args, output, error);
                if (launchError.isNotEmpty())
                    error = launchError;
                // A centred guitar is a valid analysis result with no files.
                if (error.isEmpty() && ! package && ! (bool) juce::JSON::parse (output)["produced"])
                    error = Strings::tr ("No distinct left and right guitars detected. No files exported.");
                if (error.isEmpty() && ! (package ? dest.getChildFile ("player.html").existsAsFile()
                                                 : dest.getNumberOfChildFiles (juce::File::findFiles, "*.wav") == 2))
                    error = Strings::tr ("Could not verify the exported files.");
                juce::MessageManager::callAsync ([safe, dest, error]
                {
                    if (! safe)
                        return;
                    safe->exportBusy = false;
                    safe->statusLabel.setText (error.isEmpty() ? Strings::tr ("Export complete") : error.getLastCharacters (180),
                                               juce::dontSendNotification);
                    if (error.isEmpty())
                        dest.revealToUser();
                });
            });
        });
}
