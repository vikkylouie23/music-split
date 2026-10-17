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
    const auto appBundle = juce::File::getSpecialLocation (juce::File::currentApplicationFile);
    return appBundle.getChildFile ("Contents").getChildFile ("Resources");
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

// Runs `python -m guitar_stem_split <moduleArgs...>` and captures stdout/stderr.
// Free of editor state so background threads can call it safely.
std::atomic<int> activeWorkspaceSaves { 0 };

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
    cmd.add ("PYTHONPATH=" + pythonPathEntries.joinIntoString (":"));
    cmd.add (runtime.pythonExecutable.getFullPathName());
    cmd.add ("-m");
    cmd.add ("guitar_stem_split");
    cmd.addArray (moduleArgs);

    juce::ChildProcess process;
    if (! process.start (cmd, juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr))
        return "Unable to start the python helper command.";

    process.waitForProcessToFinish (5000);
    const auto output = process.readAllProcessOutput();
    const auto exitCode = process.getExitCode();

    if (exitCode == 0)
        stdOut = output;
    else
        stdErr = output.isNotEmpty() ? output : "the python helper command failed.";

    return {};
}

juce::File getPreviewCacheDirectory()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
        .getChildFile ("Guitar Stem Split")
        .getChildFile ("preview-cache");
}

juce::File buildPitchPreservedCacheFile (const juce::File& sourceFile, double rate, int semiTones)
{
    const auto signature = sourceFile.getFullPathName()
                         + "|"
                         + juce::String (sourceFile.getLastModificationTime().toMilliseconds())
                         + "|"
                         + juce::String (sourceFile.getSize())
                         + "|"
                         + juce::String (rate, 3)
                         + "|"
                         + juce::String (semiTones);
    const auto hash = juce::String (std::hash<std::string>{} (signature.toStdString()));
    return getPreviewCacheDirectory()
        .getChildFile (hash.substring (0, 2))
        .getChildFile (hash + ".wav");
}

bool renderPitchPreservedCache (const PreviewStretchRuntime& runtime,
                                const juce::File& sourceFile,
                                const juce::File& outputFile,
                                double rate,
                                int semiTones,
                                juce::String& errorText)
{
    outputFile.getParentDirectory().createDirectory();

    juce::StringArray cmd;
    juce::StringArray pythonPathEntries;
    pythonPathEntries.add (runtime.pythonRoot.getFullPathName());
    if (runtime.sitePackages.isDirectory())
        pythonPathEntries.add (runtime.sitePackages.getFullPathName());

    cmd.add ("/usr/bin/env");
    cmd.add ("PYTHONPATH=" + pythonPathEntries.joinIntoString (":"));
    cmd.add (runtime.pythonExecutable.getFullPathName());
    cmd.add ("-m");
    cmd.add ("guitar_stem_split.preview_stretch");
    cmd.add ("--input");
    cmd.add (sourceFile.getFullPathName());
    cmd.add ("--output");
    cmd.add (outputFile.getFullPathName());
    cmd.add ("--rate");
    cmd.add (juce::String (rate, 3));
    if (semiTones != 0)
    {
        cmd.add ("--semitones");
        cmd.add (juce::String (semiTones));
    }

    juce::ChildProcess process;
    if (! process.start (cmd, juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr))
    {
        errorText = "Unable to start pitch-preserved preview renderer.";
        return false;
    }

    process.waitForProcessToFinish (-1);
    const auto output = process.readAllProcessOutput();
    if (process.getExitCode() != 0 || ! outputFile.existsAsFile())
    {
        errorText = output.isNotEmpty() ? output : "Pitch-preserved preview rendering failed.";
        return false;
    }

    return true;
}

bool ensurePitchPreservedCache (const PreviewStretchRuntime& runtime,
                                const juce::File& sourceFile,
                                double rate,
                                int semiTones,
                                juce::File& outputFile,
                                juce::String& errorText)
{
    if (rate >= 0.999 && rate <= 1.001 && semiTones == 0)
    {
        outputFile = sourceFile;
        return true;
    }

    outputFile = buildPitchPreservedCacheFile (sourceFile, rate, semiTones);
    if (outputFile.existsAsFile())
        return true;

    return renderPitchPreservedCache (runtime, sourceFile, outputFile, rate, semiTones, errorText);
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

juce::String extractManifestTrackField (const juce::var& manifest, const juce::Identifier& keyName)
{
    auto* manifestObject = manifest.getDynamicObject();
    if (manifestObject == nullptr)
        return {};

    if (manifestObject->hasProperty (keyName))
        return manifestObject->getProperty (keyName).toString();

    auto trackMetadata = manifestObject->getProperty ("track_metadata");
    auto* trackObject = trackMetadata.getDynamicObject();
    if (trackObject != nullptr && trackObject->hasProperty (keyName))
        return trackObject->getProperty (keyName).toString();

    return {};
}

void paintTrackListRow (juce::Graphics& g,
                        juce::Rectangle<int> bounds,
                        const TrackMetadata& track,
                        bool rowIsSelected,
                        float rightReserveWidth)
{
    auto outerBounds = bounds.toFloat().reduced (6.0f, 6.0f);
    const auto cornerSize = 20.0f;

    g.setColour ((rowIsSelected ? Theme::accent() : juce::Colours::black).withAlpha (rowIsSelected ? 0.08f : 0.12f));
    g.fillRoundedRectangle (outerBounds.translated (0.0f, 2.0f), cornerSize);

    g.setColour (rowIsSelected ? Theme::panelRaised().interpolatedWith (Theme::accent(), 0.12f)
                               : Theme::panel());
    g.fillRoundedRectangle (outerBounds, cornerSize);

    if (rowIsSelected)
    {
        auto selectionWash = outerBounds.reduced (1.5f);
        g.setColour (Theme::accent().withAlpha (0.16f));
        g.fillRoundedRectangle (selectionWash, cornerSize - 2.0f);
    }

    g.setColour (rowIsSelected ? Theme::focusRing().withAlpha (0.62f) : Theme::hairline().withAlpha (0.74f));
    g.drawRoundedRectangle (outerBounds, cornerSize, 1.0f);

    auto content = outerBounds.reduced (16.0f, 14.0f);
    auto rightColumn = content.removeFromRight (juce::jmax (160.0f, rightReserveWidth + 98.0f));
    content.removeFromRight (16.0f);

    auto titleArea = content.removeFromTop (24.0f);
    g.setColour (Theme::text());
    g.setFont (Theme::titleFont (16.5f));
    g.drawFittedText (track.title, titleArea.toNearestInt(), juce::Justification::centredLeft, 1);

    auto summaryArea = content.removeFromTop (21.0f);
    g.setColour (Theme::textMuted().withAlpha (0.92f));
    g.setFont (Theme::bodyFont (12.7f));
    g.drawFittedText (track.summary, summaryArea.toNearestInt(), juce::Justification::centredLeft, 1);

    const auto statusText = track.status == "Ready" ? juce::String() : track.status;
    auto statusArea = rightColumn.removeFromTop (24.0f);
    if (statusText.isNotEmpty())
    {
        g.setColour (track.status == "Processing" || track.status == "Finishing"
                       ? Theme::accentSoft()
                       : track.success ? Theme::text().withAlpha (0.92f) : Theme::danger());
        g.setFont (Theme::titleFont (15.0f));
        g.drawFittedText (statusText, statusArea.toNearestInt(), juce::Justification::centredRight, 1);
    }

    rightColumn.removeFromTop (10.0f);
    auto metaArea = rightColumn.removeFromTop (18.0f);
    g.setColour (Theme::textMuted().withAlpha (0.86f));
    g.setFont (Theme::bodyFont (11.2f));
    g.drawFittedText ("BPM " + (track.bpm.isNotEmpty() ? track.bpm : "--")
                        + "   KEY " + (track.key.isNotEmpty() ? track.key : "--"),
                      metaArea.toNearestInt(), juce::Justification::centredRight, 1);

    juce::ignoreUnused (track);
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
        moreButton.setTooltip ("Track actions");
        addAndMakeVisible (moreButton);
        moreButton.onClick = [this]
        {
            juce::PopupMenu menu;
            const auto canDelete = track.status != "Processing" && track.status != "Finishing";
            menu.addItem (1, "Delete", canDelete);

            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&moreButton),
                                [this] (int result)
                                {
                                    if (result == 1 && onDeleteTrack != nullptr)
                                        onDeleteTrack (track.id);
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
    searchEditor.setTextToShowWhenEmpty ("Search tracks", Theme::textMuted().withAlpha (0.70f));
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
    setSize (1440, 900);

    titleLabel.setText ("Guitar Stem Split", juce::dontSendNotification);
    titleLabel.setFont (Theme::headlineFont (34.0f));
    titleLabel.setColour (juce::Label::textColourId, Theme::text());
    addAndMakeVisible (titleLabel);

    subtitleLabel.setText (Strings::tr ("Standalone separation workstation for stem extraction and guitar-focused detail workflows"),
                           juce::dontSendNotification);
    styleLabel (subtitleLabel, 16.0f, Theme::textMuted());
    addAndMakeVisible (subtitleLabel);

    styleLabel (leftPanelTitleLabel, 12.0f, Theme::accent());
    styleLabel (centerPanelTitleLabel, 12.0f, Theme::accent());
    styleLabel (rightPanelTitleLabel, 12.0f, Theme::accent());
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
    trackListBox.setRowHeight (82);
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

    for (int i = 0; i < 6; ++i)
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
            workspaceDirty = true;
        };
        lane->onMuteChanged = [this, laneIndex] (bool muted)
        {
            if (laneIndex < (int) stemTrackStates.size())
                applyGroupedStemMuteState (laneIndex, muted);
            workspaceDirty = true;
        };
        lane->onVolumeChanged = [this, laneIndex] (double newVolume)
        {
            if (laneIndex >= (int) stemTrackStates.size())
                return;
            auto& state = stemTrackStates[(size_t) laneIndex];
            state.volume = newVolume;
            if (state.transport != nullptr)
                state.transport->setGain ((float) newVolume);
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
    cancelButton.setVisible (false);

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
        if (! metronomeEnabled)
            metronomeSource.stop();
        syncMetronomeToPlaybackState();
        refreshMetronomeControls();
    };
    countInToggle.onClick = [this] { countInEnabled = countInToggle.getToggleState(); };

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
        ensureStandaloneAudioDeviceReady();
        if (previewReaderSource != nullptr || shouldMonitorStems())
        {
            if (previewPlaybackActive)
            {
                const auto currentPosition = getSynchronizedTimelinePositionSeconds();
                previewTransport.stop();
                stopStemMonitoring();
                detachPreviewAudioCallbackIfNeeded();
                setAllPreviewPositions (currentPosition);
                masterTimelineSeconds = currentPosition;
                masterTimelineAnchorSeconds = currentPosition;
                masterTimelineAnchorTimestampMs = juce::Time::getMillisecondCounterHiRes();
                previewPlaybackActive = false;
                metronomeSource.stop();
            }
            else
            {
                if (countInPending)
                    finishCountInAndPlay();
                else if (countInEnabled && metronomeEnabled && activeMetronomeBpm > 0.0)
                    beginCountIn();
                else
                    startPreviewPlayback();
            }
        }
        refreshTransportButtons();
        refreshPreviewState();
    };
    previewStopButton.onClick = [this]
    {
        const auto currentPosition = getSynchronizedTimelinePositionSeconds();
        previewTransport.stop();
        stopStemMonitoring();
        detachPreviewAudioCallbackIfNeeded();
        setAllPreviewPositions (currentPosition);
        previewPlaybackActive = false;
        countInPending = false;
        metronomeSource.stop();
        masterTimelineSeconds = currentPosition;
        masterTimelineAnchorSeconds = currentPosition;
        masterTimelineAnchorTimestampMs = juce::Time::getMillisecondCounterHiRes();
        refreshTransportButtons();
        refreshPreviewState();
        saveWorkspaceStateNow();
    };
    previewLoopButton.onClick = [this]
    {
        loopEnabled = ! loopEnabled;
        refreshTransportButtons();
        refreshPreviewState();
    };
    previewReturnButton.onClick = [this]
    {
        setAllPreviewPositions (0.0);
        masterTimelineSeconds = 0.0;
        masterTimelineAnchorSeconds = 0.0;
        masterTimelineAnchorTimestampMs = juce::Time::getMillisecondCounterHiRes();
        refreshPreviewState();
    };
    speed35Button.onClick = [this] { requestPitchPreservedPreviewRate (0.35); };
    speed50Button.onClick = [this] { requestPitchPreservedPreviewRate (0.50); };
    speed75Button.onClick = [this] { requestPitchPreservedPreviewRate (0.75); };
    speed85Button.onClick = [this] { requestPitchPreservedPreviewRate (0.85); };
    speed100Button.onClick = [this] { requestPitchPreservedPreviewRate (1.0); };
    runButton.onClick = [this]
    {
        if (! audioProcessor.launchCurrentJob())
        statusLabel.setText (Strings::tr ("Choose a source file first. The export folder will be created automatically."), juce::dontSendNotification);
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
        refreshMvsepAccountInfo();
    };

    originalWaveformView.onSeekRequested = [this] (double targetSeconds)
    {
        setAllPreviewPositions (targetSeconds);
        masterTimelineSeconds = targetSeconds;
        masterTimelineAnchorSeconds = targetSeconds;
        masterTimelineAnchorTimestampMs = juce::Time::getMillisecondCounterHiRes();
        refreshPreviewState();
    };
    originalWaveformView.onLoopRegionChanged = [this] (double startSeconds, double endSeconds)
    {
        loopStartSeconds = startSeconds;
        loopEndSeconds = endSeconds;
        if (loopEndSeconds <= loopStartSeconds)
            loopEnabled = false;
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
    refreshHistory (true);
    refreshMvsepAccountInfo();
    refreshSettingsSummary();
    refreshTabState();
    refreshTrackLibrary (true);
    refreshTransportButtons();
    refreshSpeedButtons();
    refreshTransposeBox();
    refreshMetronomeControls();
    refreshUi();
    localiseStaticUi();
    lastPreviewBypassed = isStandalonePreviewBypassed();
    realtimeStretchSource.setInputSource (getDesiredPreviewAudioSource());
    realtimeStretchSource.setRate (selectedPlaybackRate);
    clickMixer.addInputSource (&realtimeStretchSource, false);
    clickMixer.addInputSource (&metronomeSource, false);
    metronomeSource.setPositionProvider ([this] { return getSynchronizedTimelinePositionSeconds(); });
    previewPlayer.setSource (&clickMixer);
    outputGainSlider.onValueChange();
    configureStandaloneWindow();
    startTimerHz (60);
}

GuitarStemSplitAudioProcessorEditor::~GuitarStemSplitAudioProcessorEditor()
{
    saveWorkspaceStateNow (true);
    audioProcessor.getBackendBridge().removeListener (this);
    previewPlayer.setSource (nullptr);
    clearStandalonePreviewFile();
    stopStemMonitoring();
    detachPreviewAudioCallbackIfNeeded();
    // Sources must be detached before the disk reader thread stops.
    previewTransport.setSource (nullptr);
    previewReaderSource.reset();
    for (auto& state : stemTrackStates)
    {
        if (state.transport != nullptr)
            state.transport->setSource (nullptr);
        state.readerSource.reset();
    }
    stemTrackStates.clear();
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
    loadTrackPreview (displayTrackItems[(size_t) lastRowSelected]);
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

    const auto sourceFill = activeTab == EditorTab::separation ? Theme::panelAlt() : Theme::panel();
    const auto statusFill = activeTab == EditorTab::separation ? Theme::panelRaised().interpolatedWith (Theme::panel(), 0.72f)
                                                               : Theme::panel();
    const auto actionFill = activeTab == EditorTab::separation ? Theme::panel().interpolatedWith (Theme::panelAlt(), 0.25f)
                                                               : Theme::panel();

    Theme::drawPanel (g, sourcePanelBounds.toFloat(), sourceFill, 24.0f);
    Theme::drawPanel (g, statusPanelBounds.toFloat(), statusFill, 24.0f);
    Theme::drawPanel (g, actionPanelBounds.toFloat(), actionFill, 24.0f);

    Theme::drawOutline (g, sourcePanelBounds.toFloat(), Theme::hairline().withAlpha (0.52f), 24.0f);
    Theme::drawOutline (g, statusPanelBounds.toFloat(), Theme::focusRing().withAlpha (0.24f), 24.0f);
    Theme::drawOutline (g, actionPanelBounds.toFloat(), Theme::hairline().withAlpha (0.58f), 24.0f);

    if (activeTab == EditorTab::separation)
    {
        Theme::drawPanel (g, progressCardBounds.toFloat(), Theme::panelAlt(), 20.0f);
        Theme::drawOutline (g, progressCardBounds.toFloat(), Theme::hairline().withAlpha (0.56f), 20.0f);
        Theme::drawPanel (g, transportCardBounds.toFloat(), Theme::panelAlt(), 20.0f);
        Theme::drawOutline (g, transportCardBounds.toFloat(), Theme::hairline().withAlpha (0.52f), 20.0f);

        auto waveformCard = waveformBounds.toFloat().reduced (6.0f, 6.0f);
        const auto cornerSize = 20.0f;
        juce::Path waveformShadow;
        waveformShadow.addRoundedRectangle (waveformCard.translated (0.0f, 3.0f), cornerSize);
        juce::DropShadow (juce::Colours::black.withAlpha (0.12f), 12, { 0, 4 }).drawForPath (g, waveformShadow);
        g.setColour (Theme::panelRaised().interpolatedWith (Theme::panel(), 0.35f));
        g.fillRoundedRectangle (waveformCard, cornerSize);
        g.setColour (Theme::focusRing().withAlpha (0.34f));
        g.drawRoundedRectangle (waveformCard, cornerSize, 1.0f);
    }

}

void GuitarStemSplitAudioProcessorEditor::resized()
{
    auto bounds = getLocalBounds().reduced (16, 10);
    headerBounds = {};

    tabBarBounds = bounds.removeFromTop (32);
    bounds.removeFromTop (8);

    auto tabNav = tabBarBounds;
   #if JUCE_MAC && JucePlugin_Build_Standalone
    tabNav.removeFromLeft (22);
   #endif
    separationTabButton.setBounds (tabNav.removeFromLeft (136));
    tabNav.removeFromLeft (10);
    historyTabButton.setBounds (tabNav.removeFromLeft (120));
    tabNav.removeFromLeft (10);
    settingsTabButton.setBounds (tabNav.removeFromLeft (126));
    titleLabel.setBounds (0, 0, 0, 0);
    subtitleLabel.setBounds (0, 0, 0, 0);
    monitorLabel.setBounds (0, 0, 0, 0);

    const auto availableHeight = bounds.getHeight();
    const auto topRowHeight = juce::jlimit (450, 560, juce::roundToInt ((float) availableHeight * 0.58f));
    auto topRow = bounds.removeFromTop (topRowHeight);
    const auto sourceWidth = juce::jlimit (330, 400, juce::roundToInt ((float) topRow.getWidth() * 0.29f));
    sourcePanelBounds = topRow.removeFromLeft (sourceWidth);
    topRow.removeFromLeft (18);
    statusPanelBounds = topRow;
    bounds.removeFromTop (16);
    actionPanelBounds = bounds;
    runButton.setBounds (0, 0, 0, 0);

    auto source = sourcePanelBounds.reduced (18);
    leftPanelTitleLabel.setBounds (source.removeFromTop (18));
    source.removeFromTop (8);
    auto addRow = source.removeFromTop (38);
    const auto importWidth = juce::jlimit (96, 130, juce::roundToInt ((float) addRow.getWidth() * 0.30f));
    addSongButton.setBounds (addRow.removeFromLeft (addRow.getWidth() - importWidth - 8));
    addRow.removeFromLeft (8);
    importLinkButton.setBounds (addRow);
    source.removeFromTop (10);
    searchHeader.setBounds (source.removeFromTop (34));
    source.removeFromTop (10);
    trackListBox.setBounds (source);
    emptyTrackStateLabel.setBounds (trackListBox.getBounds().reduced (18));

    inputPathLabel.setBounds (0, 0, 0, 0);
    outputPathLabel.setBounds (0, 0, 0, 0);
    chooseInputButton.setBounds (0, 0, 0, 0);
    chooseOutputButton.setBounds (0, 0, 0, 0);
    ultraButton.setBounds (0, 0, 0, 0);
    balancedButton.setBounds (0, 0, 0, 0);
    fasterButton.setBounds (0, 0, 0, 0);
    localButton.setBounds (0, 0, 0, 0);
    mvsepButton.setBounds (0, 0, 0, 0);

    auto status = statusPanelBounds.reduced (18);
    centerPanelTitleLabel.setBounds (status.removeFromTop (18));
    status.removeFromTop (8);
    waveformMetaLabel.setBounds (status.removeFromTop (18));
    status.removeFromTop (4);
    waveformHintLabel.setBounds (status.removeFromTop (16));
    status.removeFromTop (10);
    const auto waveformHeight = juce::jlimit (160, 220, juce::roundToInt ((float) status.getHeight() * 0.46f));
    waveformBounds = status.removeFromTop (waveformHeight);
    originalWaveformView.setBounds (waveformBounds.reduced (8, 8));
    status.removeFromTop (8);
    stemsTitleLabel.setBounds (status.removeFromTop (18));
    status.removeFromTop (4);
    stemsHintLabel.setBounds (status.removeFromTop (16));
    status.removeFromTop (8);
    stemsBounds = status.removeFromTop (status.getHeight());
    stemsViewport.setBounds (stemsBounds);

    progressCardBounds = {};
    transportCardBounds = {};
    masterVolumeCardBounds = {};
    summaryCardBounds = {};
    errorCardBounds = {};

    auto action = actionPanelBounds.reduced (18);
    rightPanelTitleLabel.setBounds (action.removeFromTop (18));
    action.removeFromTop (8);
    runButton.setBounds (0, 0, 0, 0);
    const auto progressCardHeight = juce::jlimit (124, 152, juce::roundToInt ((float) action.getHeight() * 0.22f));
    progressCardBounds = action.removeFromTop (progressCardHeight);
    auto progress = progressCardBounds.reduced (12, 12);
    statusLabel.setBounds (progress.removeFromTop (22));
    progress.removeFromTop (4);
    stepsLabel.setBounds (progress.removeFromTop (40));
    progress.removeFromTop (4);
    progressBar.setBounds (progress.removeFromTop (26));

    action.removeFromTop (10);
    const auto transportCardHeight = juce::jlimit (138, 174, juce::roundToInt ((float) action.getHeight() * 0.48f));
    transportCardBounds = action.removeFromTop (transportCardHeight);
    // Tighter vertical padding keeps the four content rows (transport, meta,
    // speed pills, tempo inputs) inside the card at its minimum height.
    auto transportPanel = transportCardBounds.reduced (12, 8);

    auto transportRow = transportPanel.removeFromTop (40);
    previewPlayButton.setBounds (transportRow.removeFromLeft (62));
    transportRow.removeFromLeft (8);
    previewStopButton.setBounds (transportRow.removeFromLeft (54));
    transportRow.removeFromLeft (8);
    previewLoopButton.setBounds (transportRow.removeFromLeft (54));
    transportRow.removeFromLeft (8);
    previewReturnButton.setBounds (transportRow.removeFromLeft (54));
    transportRow.removeFromLeft (12);
    metronomeToggle.setBounds (transportRow.removeFromLeft (74));
    transportRow.removeFromLeft (8);
    countInToggle.setBounds (transportRow.removeFromLeft (94));
    transportRow.removeFromLeft (10);
    clickVolumeSlider.setBounds (transportRow.removeFromLeft (64));
    // Reveal/log actions live at the right edge of the transport row; a
    // dedicated bottom row would overflow the card column at the default
    // window height.
    openLogButton.setBounds (transportRow.removeFromRight (120));
    transportRow.removeFromRight (8);
    openOutputButton.setBounds (transportRow.removeFromRight (120));

    transportPanel.removeFromTop (6);
    auto transportMeta = transportPanel.removeFromTop (18);
    transportStatusLabel.setBounds (transportMeta.removeFromLeft (336));
    transportTimeLabel.setBounds (transportMeta.removeFromRight (132));

    transportPanel.removeFromTop (6);
    auto lowerCluster = transportPanel.removeFromTop (52);
    auto speedCluster = lowerCluster.removeFromLeft (316);
    auto knobColumn = lowerCluster.removeFromRight (188);
    lowerCluster.removeFromRight (8);
    auto beatCluster = lowerCluster;

    auto speedPillRow = speedCluster.removeFromTop (30);
    speed35Button.setBounds (speedPillRow.removeFromLeft (46));
    speedPillRow.removeFromLeft (6);
    speed50Button.setBounds (speedPillRow.removeFromLeft (46));
    speedPillRow.removeFromLeft (6);
    speed75Button.setBounds (speedPillRow.removeFromLeft (46));
    speedPillRow.removeFromLeft (6);
    speed85Button.setBounds (speedPillRow.removeFromLeft (46));
    speedPillRow.removeFromLeft (6);
    speed100Button.setBounds (speedPillRow.removeFromLeft (54));

    auto transposeRow = speedCluster;
    transposeLabel.setBounds (transposeRow.removeFromLeft (58));
    transposeRow.removeFromLeft (4);
    transposeBox.setBounds (transposeRow.removeFromLeft (62));

    auto beatRow = beatCluster.removeFromBottom (22);
    beatRow.removeFromLeft (12);
    bpmLabel.setBounds (beatRow.removeFromLeft (34));
    beatRow.removeFromLeft (4);
    bpmEditor.setBounds (beatRow.removeFromLeft (48));
    beatRow.removeFromLeft (6);
    bpmTapButton.setBounds (beatRow.removeFromLeft (46));
    beatRow.removeFromLeft (14);
    beatOffsetLabel.setBounds (beatRow.removeFromLeft (44));
    beatRow.removeFromLeft (4);
    beatOffsetEditor.setBounds (beatRow.removeFromLeft (52));
    beatRow.removeFromLeft (14);
    beatGroupLabel.setBounds (beatRow.removeFromLeft (40));
    beatRow.removeFromLeft (4);
    beatGroupEditor.setBounds (beatRow.removeFromLeft (56));
    beatRow.removeFromLeft (6);
    beatGroupPresetBox.setBounds (beatRow.removeFromLeft (72));

    auto knobLabel = knobColumn.removeFromTop (14);
    masterVolumeLabel.setBounds (knobLabel.withTrimmedLeft (2));
    knobColumn.removeFromTop (6);
    outputGainSlider.setBounds (knobColumn.removeFromTop (28));

    action.removeFromTop (10);

    playbackSpeedLabel.setBounds (0, 0, 0, 0);

    cancelButton.setBounds (0, 0, 0, 0);

    summaryCardBounds = {};
    errorCardBounds = {};

    if (activeTab == EditorTab::history)
    {
        auto historySource = sourcePanelBounds.reduced (22);
        leftPanelTitleLabel.setBounds (historySource.removeFromTop (18));
        historySource.removeFromTop (10);
        historyBox.setBounds (historySource.removeFromTop (38));

        auto historyCenter = statusPanelBounds.reduced (22);
        centerPanelTitleLabel.setBounds (historyCenter.removeFromTop (18));
        historyCenter.removeFromTop (10);
        historyDetailLabel.setBounds (historyCenter.removeFromTop (260));

        auto historyActions = actionPanelBounds.reduced (22);
        rightPanelTitleLabel.setBounds (historyActions.removeFromTop (18));
        historyActions.removeFromTop (10);
        openHistoryOutputButton.setBounds (historyActions.removeFromTop (38).removeFromLeft (168));
        historyActions.removeFromTop (10);
        openHistoryLogButton.setBounds (historyActions.removeFromTop (38).removeFromLeft (148));
        historyActions.removeFromTop (10);
        openHistoryManifestButton.setBounds (historyActions.removeFromTop (38).removeFromLeft (182));
    }
    else if (activeTab == EditorTab::settings)
    {
        auto settingsLeft = sourcePanelBounds.reduced (22);
        leftPanelTitleLabel.setBounds (settingsLeft.removeFromTop (18));
        settingsLeft.removeFromTop (10);
        outputFormatBox.setBounds (settingsLeft.removeFromTop (36).removeFromLeft (188));
        settingsLeft.removeFromTop (10);
        mp3BitrateBox.setBounds (settingsLeft.removeFromTop (36).removeFromLeft (188));
        settingsLeft.removeFromTop (14);
        keepIntermediateToggle.setBounds (settingsLeft.removeFromTop (24));
        writeManifestToggle.setBounds (settingsLeft.removeFromTop (24));
        exportDebugToggle.setBounds (settingsLeft.removeFromTop (24));
        settingsLeft.removeFromTop (10);
        settingsPathLabel.setBounds (settingsLeft.removeFromTop (84));

        auto settingsCenter = statusPanelBounds.reduced (22);
        centerPanelTitleLabel.setBounds (settingsCenter.removeFromTop (18));
        settingsCenter.removeFromTop (10);
        mvsepInfoLabel.setBounds (settingsCenter.removeFromTop (64));
        settingsCenter.removeFromTop (10);
        auto settingsButtonRow = settingsCenter.removeFromTop (36);
        refreshMvsepButton.setBounds (settingsButtonRow.removeFromLeft (150));
        settingsButtonRow.removeFromLeft (10);
        audioSettingsButton.setBounds (settingsButtonRow.removeFromLeft (150));
        settingsCenter.removeFromTop (12);
        settingsAudioLabel.setBounds (settingsCenter.removeFromTop (68));
        settingsCenter.removeFromTop (10);
        settingsHintLabel.setBounds (settingsCenter.removeFromTop (84));

        auto settingsRight = actionPanelBounds.reduced (22);
        rightPanelTitleLabel.setBounds (settingsRight.removeFromTop (18));
        settingsRight.removeFromTop (10);
        masterVolumeLabel.setBounds (settingsRight.removeFromTop (16));
        settingsRight.removeFromTop (6);
        outputGainSlider.setBounds (settingsRight.removeFromTop (30).removeFromLeft (204));
        settingsRight.removeFromTop (14);
        bypassToggle.setBounds (settingsRight.removeFromTop (24));
        settingsRight.removeFromTop (16);
        resultDetailLabel.setBounds (settingsRight.removeFromTop (84));
        settingsRight.removeFromTop (10);
        errorDetailLabel.setBounds (settingsRight.removeFromTop (72));
    }

    refreshVisibleSections();
    refreshStemLanes();
}

void GuitarStemSplitAudioProcessorEditor::timerCallback()
{
    if (! standaloneWindowConfigured)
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
    if (countInPending && countInEndAtMs != 0 && now >= countInEndAtMs)
        finishCountInAndPlay();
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
    cachedStatus = audioProcessor.getBackendBridge().getStatus();
    refreshSettingsSummary();
    updateStatusText (cachedStatus);
    refreshHistory();
}

void GuitarStemSplitAudioProcessorEditor::configureStandaloneWindow()
{
   #if JucePlugin_Build_Standalone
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
    cachedStatus = newStatus;
    if (! newStatus.running && pendingTrack.has_value())
    {
        preferredTrackFilePath = pendingTrack->filePath;
        preferredTrackOutputDirectory = pendingTrack->outputDirectory;

        if (newStatus.finished && ! newStatus.failed)
        {
            pendingTrack->status = "Ready";
            pendingTrack->success = true;
            if (newStatus.manifestFile.existsAsFile())
            {
                pendingTrack->manifestPath = newStatus.manifestFile.getFullPathName();
                const auto parsed = juce::JSON::parse (newStatus.manifestFile.loadFileAsString());
                auto* object = parsed.getDynamicObject();
                if (object != nullptr)
                {
                    const auto bpm = extractManifestTrackField (juce::var (object), "bpm");
                    const auto key = extractManifestTrackField (juce::var (object), "key");
                    if (bpm.isNotEmpty())
                        pendingTrack->bpm = bpm;
                    if (key.isNotEmpty())
                        pendingTrack->key = key;
                }
            }
        }
        else if (newStatus.failed)
        {
            pendingTrack->status = "Failed";
            pendingTrack->success = false;
        }
        else
        {
            pendingTrack->status = "Finishing";
        }

        refreshTrackLibrary (true);
        delayedTrackRefreshAtMs = juce::Time::getMillisecondCounter() + 400u;
    }
    updateStatusText (cachedStatus);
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
    cachedStatus = audioProcessor.getBackendBridge().getStatus();
    refreshSettingsSummary();
    refreshPreviewState();
    updateStatusText (cachedStatus);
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
    const auto resolvedPendingTrack = tryResolvePendingTrackFromHistory();
    const auto pendingMismatch = pendingTrack.has_value()
                                   ? (fullTrackItems.empty() || fullTrackItems.front().id != pendingTrack->id)
                                   : (! fullTrackItems.empty() && fullTrackItems.front().status == "Processing");

    if (changed || resolvedPendingTrack || pendingMismatch || fullTrackItems.empty())
        rebuildVisibleTrackList();

    emptyTrackStateLabel.setVisible (activeTab == EditorTab::separation && displayTrackItems.empty());
}

bool GuitarStemSplitAudioProcessorEditor::tryResolvePendingTrackFromHistory()
{
    if (! pendingTrack.has_value())
        return false;

    for (const auto& track : trackDatabase.getTracks())
    {
        const auto sameFile = trackPathsMatch (track.filePath, pendingTrack->filePath);
        const auto sameOutput = trackPathsMatch (track.outputDirectory, pendingTrack->outputDirectory);

        if (sameFile && sameOutput)
        {
            selectedTrackId = track.id;
            preferredTrackFilePath = track.filePath;
            preferredTrackOutputDirectory = track.outputDirectory;
            pendingTrack.reset();
            delayedTrackRefreshAtMs = 0;
            return true;
        }
    }

    return false;
}

void GuitarStemSplitAudioProcessorEditor::rebuildVisibleTrackList()
{
    fullTrackItems = trackDatabase.getTracks();

    if (pendingTrack.has_value())
        fullTrackItems.insert (fullTrackItems.begin(), *pendingTrack);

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
    if (! displayTrackItems.empty())
    {
        trackListBox.scrollToEnsureRowIsOnscreen (0);
        if (auto* viewport = trackListBox.getViewport())
            viewport->setViewPosition (viewport->getViewPositionX(), 0);
    }

    restoreTrackSelection();
}

void GuitarStemSplitAudioProcessorEditor::restoreTrackSelection()
{
    if (displayTrackItems.empty())
    {
        trackListBox.deselectAllRows();
        selectedTrackId.clear();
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

    if (rowToSelect < 0 && preferredTrackFilePath.isNotEmpty())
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

    if (rowToSelect < 0)
        rowToSelect = 0;

    trackListBox.selectRow (rowToSelect, true, true);
}

void GuitarStemSplitAudioProcessorEditor::loadTrackPreview (const TrackMetadata& track)
{
    saveWorkspaceStateNow();
    activeTrackMetadata = track;
    activeMetronomeBpm = track.bpm.getDoubleValue();
    activeBeatOffsetSeconds = 0.0;
    activeBeatGroups = { 4 };
    if (activeMetronomeBpm <= 0.0)
        metronomeSource.stop();
    metronomeSource.setTempo (juce::jmax (30.0, activeMetronomeBpm));
    metronomeSource.setBeatOffsetSeconds (activeBeatOffsetSeconds);
    metronomeSource.setBeatGroupPattern (activeBeatGroups);
    refreshMetronomeControls();
    refreshTempoEditors();

    const juce::File inputFile (track.filePath);
    if (! inputFile.existsAsFile())
    {
        clearTrackPreview();
        return;
    }

    previewTransport.stop();
    stopStemMonitoring();
    previewPlaybackActive = false;
    activeClickVolume = 1.0;
    clickVolumeSlider.setValue (1.0, juce::dontSendNotification);
    metronomeSource.setClickVolume (1.0);
    for (auto& stemState : stemTrackStates)
        stemState.volume = 1.0;
    for (auto* lane : stemLanes)
        lane->setVolume (1.0);
    masterTimelineSeconds = 0.0;
    masterTimelineAnchorSeconds = 0.0;
    masterTimelineAnchorTimestampMs = juce::Time::getMillisecondCounterHiRes();
    loopEnabled = false;
    loopStartSeconds = 0.0;
    loopEndSeconds = 0.0;

    audioProcessor.setSelectedInputFile (inputFile);

    if (track.outputDirectory.isNotEmpty())
        audioProcessor.setSelectedOutputDirectory (juce::File (track.outputDirectory));

    lastPreviewFile = inputFile;
    originalWaveformView.setFile (inputFile);
    loadStandalonePreviewFile (inputFile);

    if (track.manifestPath.isNotEmpty())
    {
        const juce::File manifestFile (track.manifestPath);
        if (manifestFile.existsAsFile())
        {
            loadStemLanesFromManifest (manifestFile);
            applyWorkspaceStateForActiveTrack();
            refreshPreviewState();
            return;
        }
    }

    selectedStemLaneIndices.clear();
    stemSelectionAnchorIndex = -1;
    stemTrackStates.clear();
    loadedManifestFile = juce::File();
    loadedManifestModified = {};
    for (auto* lane : stemLanes)
    {
        lane->setVisible (false);
        lane->clearStem();
    }
    refreshStemSelectionVisuals();
    stemsHintLabel.setText ("Separated stems will appear here after a successful run.", juce::dontSendNotification);
    refreshPreviewState();
}

void GuitarStemSplitAudioProcessorEditor::clearTrackPreview()
{
    saveWorkspaceStateNow();
    selectedTrackId.clear();
    previewTransport.stop();
    stopStemMonitoring();
    previewPlaybackActive = false;
    activeClickVolume = 1.0;
    clickVolumeSlider.setValue (1.0, juce::dontSendNotification);
    metronomeSource.setClickVolume (1.0);
    for (auto& stemState : stemTrackStates)
        stemState.volume = 1.0;
    for (auto* lane : stemLanes)
        lane->setVolume (1.0);
    masterTimelineSeconds = 0.0;
    masterTimelineAnchorSeconds = 0.0;
    masterTimelineAnchorTimestampMs = juce::Time::getMillisecondCounterHiRes();
    audioProcessor.setSelectedInputFile (juce::File());
    audioProcessor.setSelectedOutputDirectory (juce::File());
    clearStandalonePreviewFile();
    activeTrackMetadata.reset();
    activeMetronomeBpm = 0.0;
    activeBeatOffsetSeconds = 0.0;
    activeBeatGroups = { 4 };
    metronomeSource.stop();
    metronomeSource.setBeatGroupPattern (activeBeatGroups);
    refreshMetronomeControls();
    refreshTempoEditors();
    stemTrackStates.clear();
    selectedStemLaneIndices.clear();
    stemSelectionAnchorIndex = -1;
    loadedManifestFile = juce::File();
    loadedManifestModified = {};
    for (auto* lane : stemLanes)
    {
        lane->setVisible (false);
        lane->clearStem();
    }
    refreshStemSelectionVisuals();
    refreshPreviewState();
}

void GuitarStemSplitAudioProcessorEditor::showSplitConfigurationDialog()
{
    SplitConfiguration configuration;
    configuration.inputFile = audioProcessor.getSelectedInputFile();
    configuration.outputDirectory = audioProcessor.getSelectedOutputDirectory();
    configuration.preset = audioProcessor.getSelectedPreset();
    configuration.modelPreset = audioProcessor.getSelectedModelPreset();
    configuration.processMode = audioProcessor.getSelectedProcessMode();
    configuration.guitarSplitter = audioProcessor.getSelectedGuitarSplitter();
    configuration.outputFormat = audioProcessor.getSelectedOutputFormat();
    configuration.mp3BitrateKbps = audioProcessor.getSelectedMp3Bitrate();

    auto dialog = std::make_unique<SplitConfigurationDialog> (configuration);
    dialog->onStart = [this] (SplitConfiguration config)
    {
        startSplitFromConfiguration (config);
    };

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (dialog.release());
    options.dialogTitle = "Add Song to Split";
    options.dialogBackgroundColour = Theme::panel();
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = false;
    options.resizable = true;
    options.componentToCentreAround = this;
    if (auto* dialogWindow = options.launchAsync())
        dialogWindow->setResizeLimits (720, 620, 1200, 900);
}

void GuitarStemSplitAudioProcessorEditor::startSplitFromConfiguration (const SplitConfiguration& configuration)
{
    if (! configuration.inputFile.existsAsFile())
    {
        statusLabel.setText (Strings::tr ("Choose a source file before starting a split."), juce::dontSendNotification);
        return;
    }

    audioProcessor.setSelectedInputFile (configuration.inputFile);
    if (configuration.outputDirectory != juce::File())
        audioProcessor.setSelectedOutputDirectory (configuration.outputDirectory);

    auto resolvedOutputDirectory = audioProcessor.getSelectedOutputDirectory();
    if (resolvedOutputDirectory == juce::File())
        resolvedOutputDirectory = defaultOutputDirectoryForInput (configuration.inputFile);

    if (resolvedOutputDirectory != juce::File())
        audioProcessor.setSelectedOutputDirectory (resolvedOutputDirectory);

    audioProcessor.setSelectedPreset (configuration.preset);
    audioProcessor.setSelectedModelPreset (configuration.modelPreset);
    audioProcessor.setSelectedProcessMode (configuration.processMode);
    audioProcessor.setSelectedGuitarSplitter (configuration.guitarSplitter);
    audioProcessor.setSelectedOutputFormat (configuration.outputFormat);
    audioProcessor.setSelectedMp3Bitrate (configuration.mp3BitrateKbps);

    TrackMetadata pending;
    pending.id = "pending-" + juce::Uuid().toString();
    pending.title = configuration.inputFile.getFileNameWithoutExtension();
    pending.filePath = configuration.inputFile.getFullPathName();
    pending.bpm = "--";
    pending.key = "--";
    pending.separationDate = juce::Time::getCurrentTime();
    pending.manifestPath = resolvedOutputDirectory.getChildFile ("manifest.json").getFullPathName();
    pending.outputDirectory = resolvedOutputDirectory.getFullPathName();
    pending.status = "Processing";
    pending.summary = describeWorkflow (configuration.processMode, configuration.guitarSplitter, configuration.modelPreset)
                    + " / " + configuration.outputFormat.toUpperCase();
    pending.success = false;

    if (searchHeader.getText().isNotEmpty())
        searchHeader.clear();

    pendingTrack = pending;
    preferredTrackFilePath = pending.filePath;
    preferredTrackOutputDirectory = pending.outputDirectory;
    selectedTrackId = pending.id;
    rebuildVisibleTrackList();
    loadTrackPreview (pending);

    runButton.setButtonText (runActionLabel (configuration.processMode, configuration.guitarSplitter, configuration.modelPreset));

    if (! audioProcessor.launchCurrentJob())
    {
        pendingTrack.reset();
        delayedTrackRefreshAtMs = 0;
        refreshTrackLibrary (true);
        statusLabel.setText (Strings::tr ("Unable to launch split. Verify the selected file and output path."), juce::dontSendNotification);
    }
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
    inputChooser = std::make_unique<juce::FileChooser> ("Choose a song to split", juce::File(), "*.wav;*.mp3;*.flac;*.m4a");
    inputChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                               [this] (const juce::FileChooser& chooser)
                               {
                                   const auto result = chooser.getResult();
                                   if (result.existsAsFile())
                                       importAudioFile (result);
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
            centerPanelTitleLabel.setText ("Separation Status", juce::dontSendNotification);
            rightPanelTitleLabel.setText ("Transport & Actions", juce::dontSendNotification);
            break;
        case EditorTab::history:
            leftPanelTitleLabel.setText (Strings::tr ("History Library"), juce::dontSendNotification);
            centerPanelTitleLabel.setText (Strings::tr ("Selected Task"), juce::dontSendNotification);
            rightPanelTitleLabel.setText (Strings::tr ("Quick Actions"), juce::dontSendNotification);
            break;
        case EditorTab::settings:
            leftPanelTitleLabel.setText (Strings::tr ("Defaults"), juce::dontSendNotification);
            centerPanelTitleLabel.setText (Strings::tr ("Integration"), juce::dontSendNotification);
            rightPanelTitleLabel.setText (Strings::tr ("Monitoring"), juce::dontSendNotification);
            break;
    }
}

void GuitarStemSplitAudioProcessorEditor::refreshVisibleSections()
{
    const auto separationVisible = activeTab == EditorTab::separation;
    const auto historyVisible = activeTab == EditorTab::history;
    const auto settingsVisible = activeTab == EditorTab::settings;

    for (juce::Component* component : { static_cast<juce::Component*> (&trackListBox),
                                        static_cast<juce::Component*> (&addSongButton),
                                        static_cast<juce::Component*> (&searchHeader),
                                        static_cast<juce::Component*> (&emptyTrackStateLabel),
                                        static_cast<juce::Component*> (&waveformMetaLabel),
                                        static_cast<juce::Component*> (&waveformHintLabel),
                                        static_cast<juce::Component*> (&stemsTitleLabel),
                                        static_cast<juce::Component*> (&stemsHintLabel) })
        component->setVisible (separationVisible);

    inputPathLabel.setVisible (false);
    outputPathLabel.setVisible (false);

    for (juce::Component* component : { static_cast<juce::Component*> (&chooseInputButton),
                                        static_cast<juce::Component*> (&chooseOutputButton),
                                        static_cast<juce::Component*> (&ultraButton),
                                        static_cast<juce::Component*> (&balancedButton),
                                        static_cast<juce::Component*> (&fasterButton),
                                        static_cast<juce::Component*> (&localButton),
                                        static_cast<juce::Component*> (&mvsepButton) })
        component->setVisible (false);

    for (juce::Component* component : { static_cast<juce::Component*> (&statusLabel),
                                        static_cast<juce::Component*> (&progressBar),
                                        static_cast<juce::Component*> (&stepsLabel),
                                        static_cast<juce::Component*> (&manifestLabel),
                                        static_cast<juce::Component*> (&originalWaveformView),
                                        static_cast<juce::Component*> (&stemsViewport),
                                        static_cast<juce::Component*> (&previewPlayButton),
                                        static_cast<juce::Component*> (&previewStopButton),
                                        static_cast<juce::Component*> (&previewLoopButton),
                                        static_cast<juce::Component*> (&previewReturnButton),
                                        static_cast<juce::Component*> (&transportStatusLabel),
                                        static_cast<juce::Component*> (&transportTimeLabel),
                                        static_cast<juce::Component*> (&playbackSpeedLabel),
                                        static_cast<juce::Component*> (&speed35Button),
                                        static_cast<juce::Component*> (&speed50Button),
                                        static_cast<juce::Component*> (&speed75Button),
                                        static_cast<juce::Component*> (&speed85Button),
                                        static_cast<juce::Component*> (&speed100Button),
                                        static_cast<juce::Component*> (&masterVolumeLabel),
                                        static_cast<juce::Component*> (&outputGainSlider),
                                        static_cast<juce::Component*> (&summaryTitleLabel),
                                        static_cast<juce::Component*> (&resultDetailLabel),
                                        static_cast<juce::Component*> (&errorTitleLabel),
                                        static_cast<juce::Component*> (&errorDetailLabel),
                                        static_cast<juce::Component*> (&cancelButton),
                                        static_cast<juce::Component*> (&openOutputButton),
                                        static_cast<juce::Component*> (&openLogButton) })
        component->setVisible (separationVisible);

    runButton.setVisible (false);

    for (juce::Component* component : { static_cast<juce::Component*> (&historyBox),
                                        static_cast<juce::Component*> (&historyDetailLabel),
                                        static_cast<juce::Component*> (&openHistoryOutputButton),
                                        static_cast<juce::Component*> (&openHistoryLogButton),
                                        static_cast<juce::Component*> (&openHistoryManifestButton) })
        component->setVisible (historyVisible);

    for (juce::Component* component : { static_cast<juce::Component*> (&outputFormatBox),
                                        static_cast<juce::Component*> (&mp3BitrateBox),
                                        static_cast<juce::Component*> (&keepIntermediateToggle),
                                        static_cast<juce::Component*> (&writeManifestToggle),
                                        static_cast<juce::Component*> (&exportDebugToggle),
                                        static_cast<juce::Component*> (&mvsepInfoLabel),
                                        static_cast<juce::Component*> (&refreshMvsepButton),
                                        static_cast<juce::Component*> (&audioSettingsButton),
                                        static_cast<juce::Component*> (&settingsPathLabel),
                                        static_cast<juce::Component*> (&settingsAudioLabel),
                                        static_cast<juce::Component*> (&settingsHintLabel),
                                        static_cast<juce::Component*> (&bypassToggle) })
        component->setVisible (settingsVisible);

    summaryTitleLabel.setVisible (false);
    resultDetailLabel.setVisible (false);
    errorTitleLabel.setVisible (false);
    errorDetailLabel.setVisible (false);
}

void GuitarStemSplitAudioProcessorEditor::refreshPreviewState()
{
    syncMetronomeToPlaybackState();

    const auto input = audioProcessor.getSelectedInputFile();
    if (input != lastPreviewFile && previewReaderSource == nullptr)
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
    auto timelinePositionSeconds = getSynchronizedTimelinePositionSeconds();
    auto displayPositionSeconds = timelinePositionSeconds;

    if (! shouldMonitorStems()
        && previewPlaybackActive
        && ! previewTransport.isPlaying()
        && shouldRestartPreviewFromBeginning (timelinePositionSeconds, lengthSeconds))
    {
        previewPlaybackActive = false;
        masterTimelineAnchorSeconds = lengthSeconds;
        masterTimelineAnchorTimestampMs = juce::Time::getMillisecondCounterHiRes();
    }

    const auto previewRunning = previewPlaybackActive;
    previewPlaybackActive = previewRunning;

    if (loopEnabled && loopEndSeconds > loopStartSeconds && previewRunning && timelinePositionSeconds >= loopEndSeconds)
    {
        setAllPreviewPositions (loopStartSeconds);
        timelinePositionSeconds = loopStartSeconds;
        displayPositionSeconds = loopStartSeconds;
        masterTimelineSeconds = loopStartSeconds;
        masterTimelineAnchorSeconds = loopStartSeconds;
        masterTimelineAnchorTimestampMs = juce::Time::getMillisecondCounterHiRes();
    }

    originalWaveformView.setPlayheadSeconds (displayPositionSeconds, lengthSeconds);
    if (loopEndSeconds > loopStartSeconds)
        originalWaveformView.setLoopRegion (loopStartSeconds, loopEndSeconds);
    else
        originalWaveformView.clearLoopRegion();

    if (input.existsAsFile())
    {
        waveformMetaLabel.setText (Strings::tr ("Original track | ") + input.getFileName(), juce::dontSendNotification);
        waveformHintLabel.setText (
            dragActive ? "Release to import this file into the original-track preview."
                       : "Click or drag to seek. [ and ] set loop points snapped to the beat grid (Shift for free placement); Alt-drag aligns the grid.",
            juce::dontSendNotification
        );
    }
    else
    {
        waveformMetaLabel.setText ("Original track preview", juce::dontSendNotification);
        waveformHintLabel.setText (Strings::tr ("Drop audio here or use Add Song to start a new split."), juce::dontSendNotification);
    }

    transportTimeLabel.setText (
        formatElapsedLabel (displayPositionSeconds).upToFirstOccurrenceOf (" elapsed", false, false)
            + " / "
            + formatElapsedLabel (lengthSeconds).upToFirstOccurrenceOf (" elapsed", false, false),
        juce::dontSendNotification
    );
    masterTimelineSeconds = timelinePositionSeconds;

    if (! input.existsAsFile())
        transportStatusLabel.setText ("Transport idle", juce::dontSendNotification);
    else if (previewStretchBusy)
        transportStatusLabel.setText (
            Strings::tr ("Preparing pitch-preserved preview: ")
                + juce::String (juce::roundToInt (requestedPlaybackRate * 100.0)) + "%",
            juce::dontSendNotification
        );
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
        && previewStretchBusy == lastTransportBusy
        && loopAvailable == lastTransportLoopAvailable
        && loopEnabled == lastTransportLoopEnabled
        && previewPlaybackActive == lastTransportPlaying)
        return;

    transportButtonsInitialized = true;
    lastTransportLoaded = loaded;
    lastTransportBusy = previewStretchBusy;
    lastTransportLoopAvailable = loopAvailable;
    lastTransportLoopEnabled = loopEnabled;
    lastTransportPlaying = previewPlaybackActive;

    previewPlayButton.setEnabled (loaded && ! previewStretchBusy);
    previewStopButton.setEnabled (loaded);
    previewLoopButton.setEnabled (loopAvailable);
    previewReturnButton.setEnabled (loaded);
    previewPlayButton.setAlternateActive (previewPlaybackActive);
    previewLoopButton.setToggleState (loopEnabled && loopAvailable, juce::dontSendNotification);
}

void GuitarStemSplitAudioProcessorEditor::refreshSpeedButtons()
{
    const auto displayRate = previewStretchBusy ? requestedPlaybackRate : selectedPlaybackRate;
    if (std::abs (lastStyledSpeedRate - displayRate) < 0.001 && lastSpeedBusy == previewStretchBusy)
        return;

    lastStyledSpeedRate = displayRate;
    lastSpeedBusy = previewStretchBusy;

    const auto applyStyle = [this, displayRate] (juce::TextButton& button, double rate)
    {
        const auto active = std::abs (displayRate - rate) < 0.001;
        styleButton (button,
                     active ? Theme::panelRaised().interpolatedWith (Theme::accent(), 0.08f) : Theme::panel(),
                     active ? Theme::text() : Theme::textMuted());
        button.setEnabled (! previewStretchBusy);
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
    transposeBox.setEnabled (! previewStretchBusy);
    transposeLabel.setColour (juce::Label::textColourId,
                              previewStretchBusy ? Theme::textMuted().withAlpha (0.5f) : Theme::textMuted());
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

            process.waitForProcessToFinish (-1);
            const auto output = process.readAllProcessOutput();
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

            process.waitForProcessToFinish (-1);
            const auto output = process.readAllProcessOutput();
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
    statusLabel.setText (summary, juce::dontSendNotification);
    audioProcessor.setSelectedInputFile (first);
    showSplitConfigurationDialog();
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
                  onResults = std::move (onResults), onError = std::move (onError)]() mutable
    {
        juce::StringArray cmd;
        juce::StringArray pythonPathEntries;
        pythonPathEntries.add (pythonRoot.getFullPathName());
        if (sitePackages.isDirectory())
            pythonPathEntries.add (sitePackages.getFullPathName());

        cmd.add ("/usr/bin/env");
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

        process.waitForProcessToFinish (-1);
        const auto output = process.readAllProcessOutput();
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
    const auto startPosition = loopEnabled && loopEndSeconds > loopStartSeconds
                                 ? loopStartSeconds
                                 : shouldRestartPreviewFromBeginning (masterTimelineSeconds, lengthSeconds)
                                     ? 0.0
                                     : masterTimelineSeconds;
    setAllPreviewPositions (startPosition);

    realtimeStretchSource.setInputSource (getDesiredPreviewAudioSource());
    attachPreviewAudioCallbackIfNeeded();
    if (shouldMonitorStems())
        startStemMonitoring();
    else
        previewTransport.start();

    previewPlaybackActive = true;
    masterTimelineSeconds = startPosition;
    masterTimelineAnchorSeconds = startPosition;
    masterTimelineAnchorTimestampMs = juce::Time::getMillisecondCounterHiRes();

    if (metronomeEnabled && activeMetronomeBpm > 0.0)
    {
        metronomeSource.setTempo (activeMetronomeBpm);
        metronomeSource.setBeatOffsetSeconds (activeBeatOffsetSeconds);
        metronomeSource.setBeatGroupPattern (activeBeatGroups);
        metronomeSource.reset (startPosition);
        metronomeSource.start();
    }
    else
    {
        metronomeSource.stop();
    }

    refreshTransportButtons();
    refreshPreviewState();
}

void GuitarStemSplitAudioProcessorEditor::beginCountIn()
{
    countInPending = true;
    metronomeSource.setTempo (activeMetronomeBpm);
    metronomeSource.setBeatOffsetSeconds (activeBeatOffsetSeconds);
    metronomeSource.setBeatGroupPattern (activeBeatGroups);
    metronomeSource.reset (juce::jmax (0.0, activeBeatOffsetSeconds - 0.001));
    metronomeSource.start();
    // One full pattern cycle (a bar of the grouped meter) before playback.
    const auto countInBeats = (double) juce::jmax (1, metronomeSource.getTotalPatternBeats());
    countInEndAtMs = (juce::uint32) juce::roundToInt (
        juce::Time::getMillisecondCounterHiRes() + countInBeats * 60.0 / activeMetronomeBpm * 1000.0);
    transportStatusLabel.setText (Strings::tr ("Count-in..."), juce::dontSendNotification);
    refreshTransportButtons();
    refreshPreviewState();
}

void GuitarStemSplitAudioProcessorEditor::finishCountInAndPlay()
{
    countInPending = false;
    startPreviewPlayback();
}

void GuitarStemSplitAudioProcessorEditor::syncMetronomeToPlaybackState()
{
    if (countInPending)
        return;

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

juce::String GuitarStemSplitAudioProcessorEditor::runWorkspaceStateCommand (const juce::StringArray& args,
                                                                            juce::String& stdOut,
                                                                            juce::String& stdErr)
{
    juce::StringArray moduleArgs;
    moduleArgs.add ("workspace-state");
    moduleArgs.addArray (args);
    const auto error = runPythonModuleCommand (moduleArgs, stdOut, stdErr);
    return error.replace ("python helper", "workspace-state");
}

bool GuitarStemSplitAudioProcessorEditor::saveWorkspaceStateNow (bool synchronous)
{
    if (! activeTrackMetadata.has_value())
        return false;

    const auto& track = *activeTrackMetadata;
    const auto entryKey = track.inputMd5.isNotEmpty() ? track.inputMd5 : track.id;
    if (entryKey.isEmpty())
        return false;

    juce::DynamicObject::Ptr state = new juce::DynamicObject();
    juce::Array<juce::var> soloed;
    juce::Array<juce::var> muted;
    for (const auto& stemState : stemTrackStates)
    {
        if (stemState.soloed)
            soloed.add (juce::var (stemState.stemName.toLowerCase()));
        if (stemState.muted)
            muted.add (juce::var (stemState.stemName.toLowerCase()));
    }
    state->setProperty ("soloed", soloed);
    state->setProperty ("muted", muted);
    if (loopEnabled && loopEndSeconds > loopStartSeconds)
    {
        juce::Array<juce::var> loop;
        loop.add (juce::var (loopStartSeconds));
        loop.add (juce::var (loopEndSeconds));
        state->setProperty ("loop", loop);
    }
    state->setProperty ("speed", juce::var (selectedPlaybackRate));
    state->setProperty ("key", juce::var (selectedTransposeSemiTones));
    auto* volumes = new juce::DynamicObject();
    auto anyVolume = false;
    for (const auto& stemState : stemTrackStates)
    {
        if (std::abs (stemState.volume - 1.0) > 0.001)
        {
            volumes->setProperty (stemState.stemName.toLowerCase(), juce::var (stemState.volume));
            anyVolume = true;
        }
    }
    if (anyVolume)
        state->setProperty ("volumes", juce::var (volumes));
    if (std::abs (activeClickVolume - 1.0) > 0.001)
        state->setProperty ("click_volume", juce::var (activeClickVolume));
    if (activeMetronomeBpm > 0.0)
        state->setProperty ("bpm", juce::var (activeMetronomeBpm));
    if (activeBeatOffsetSeconds != 0.0)
        state->setProperty ("beat_offset_seconds", juce::var (activeBeatOffsetSeconds));
    const auto beatPattern = formatBeatGroupPattern (activeBeatGroups);
    if (beatPattern != "4")
        state->setProperty ("beat_pattern", juce::var (beatPattern));

    const auto stateJson = juce::JSON::toString (juce::var (state.get()), false);
    workspaceDirty = false;
    lastWorkspaceSaveAtMs = juce::Time::getMillisecondCounter();

    if (synchronous)
    {
        // Let any in-flight async save finish first so its older snapshot
        // cannot land in history.json after this one.
        const auto waitDeadlineMs = juce::Time::getMillisecondCounter() + 3000u;
        while (activeWorkspaceSaves.load() > 0 && juce::Time::getMillisecondCounter() < waitDeadlineMs)
            juce::Thread::sleep (10);

        const auto stateFile = getApplicationSupportStateDirectory().getChildFile ("workspace-state.json");
        stateFile.getParentDirectory().createDirectory();
        stateFile.replaceWithText (stateJson);

        juce::String stdOut, stdErr;
        runWorkspaceStateCommand ({ "save", "--entry", entryKey, "--state-file", stateFile.getFullPathName() },
                                  stdOut, stdErr);
        return stdErr.isEmpty();
    }

    // Fire-and-forget: the helper is fast after the lazy-import fix, but even
    // ~100 ms must not stall the message thread. Unique file name per save so
    // overlapping saves cannot clobber each other's state file.
    static std::atomic<int> saveSerial { 0 };
    const auto stateFile = getApplicationSupportStateDirectory().getChildFile (
        "workspace-state-" + juce::String (juce::Time::getMillisecondCounter()) + "-"
        + juce::String (saveSerial.fetch_add (1)) + ".json");
    stateFile.getParentDirectory().createDirectory();
    if (! stateFile.replaceWithText (stateJson))
        return false;

    const auto stateFilePath = stateFile.getFullPathName();
    activeWorkspaceSaves.fetch_add (1);
    std::thread ([stateFilePath, entryKey]()
    {
        juce::StringArray moduleArgs;
        moduleArgs.add ("workspace-state");
        moduleArgs.add ("save");
        moduleArgs.add ("--entry");
        moduleArgs.add (entryKey);
        moduleArgs.add ("--state-file");
        moduleArgs.add (stateFilePath);

        juce::String stdOut, stdErr;
        runPythonModuleCommand (moduleArgs, stdOut, stdErr);
        juce::File (stateFilePath).deleteFile();
        activeWorkspaceSaves.fetch_sub (1);
    }).detach();

    return true;
}

void GuitarStemSplitAudioProcessorEditor::applyWorkspaceStateForActiveTrack()
{
    if (! activeTrackMetadata.has_value() || stemTrackStates.empty())
        return;

    const auto& track = *activeTrackMetadata;
    const auto entryKey = track.inputMd5.isNotEmpty() ? track.inputMd5 : track.id;
    if (entryKey.isEmpty())
        return;

    juce::String stdOut, stdErr;
    runWorkspaceStateCommand ({ "load", "--entry", entryKey }, stdOut, stdErr);
    if (stdOut.isEmpty())
        return;

    const auto parsed = juce::JSON::parse (stdOut);
    auto* state = parsed.getDynamicObject();
    if (state == nullptr || state->getProperties().isEmpty())
        return;

    const auto applyNames = [this] (const juce::var& namesVar, bool solo)
    {
        if (! namesVar.isArray())
            return;
        for (const auto& nameVar : *namesVar.getArray())
        {
            const auto name = nameVar.toString().toLowerCase();
            for (size_t index = 0; index < stemTrackStates.size(); ++index)
            {
                if (stemTrackStates[index].stemName.toLowerCase() != name)
                    continue;
                if (solo)
                    stemTrackStates[index].soloed = true;
                else
                    stemTrackStates[index].muted = true;
                if (index < stemLanes.size())
                {
                    if (solo)
                        stemLanes[(int) index]->setSoloState (true);
                    else
                        stemLanes[(int) index]->setMuteState (true);
                }
                break;
            }
        }
    };

    applyNames (state->getProperty ("soloed"), true);
    applyNames (state->getProperty ("muted"), false);

    if (auto* volumes = state->getProperty ("volumes").getDynamicObject())
    {
        auto* volumesObject = volumes;
        for (size_t index = 0; index < stemTrackStates.size(); ++index)
        {
            const auto key = stemTrackStates[index].stemName.toLowerCase();
            const auto stored = volumesObject->getProperty (key);
            if (stored.isDouble() || stored.isInt())
                stemTrackStates[index].volume = juce::jlimit (0.0, 1.5, (double) stored);
            if (index < stemLanes.size())
                stemLanes[(int) index]->setVolume (stemTrackStates[index].volume);
            if (stemTrackStates[index].transport != nullptr)
                stemTrackStates[index].transport->setGain ((float) stemTrackStates[index].volume);
        }
    }
    const auto storedClickVolume = state->getProperty ("click_volume");
    if (storedClickVolume.isDouble() || storedClickVolume.isInt())
    {
        activeClickVolume = juce::jlimit (0.0, 1.5, (double) storedClickVolume);
        clickVolumeSlider.setValue (activeClickVolume, juce::dontSendNotification);
        metronomeSource.setClickVolume (activeClickVolume);
    }

    const auto loop = state->getProperty ("loop");
    if (loop.isArray() && loop.size() == 2)
    {
        loopStartSeconds = (double) loop[0];
        loopEndSeconds = (double) loop[1];
        loopEnabled = loopEndSeconds > loopStartSeconds;
    }

    const auto speed = state->getProperty ("speed");
    if (speed.isDouble() && (double) speed >= 0.35 && (double) speed <= 1.0)
    {
        selectedPlaybackRate = (double) speed;
        requestedPlaybackRate = (double) speed;
        realtimeStretchSource.setRate (selectedPlaybackRate);
    }

    const auto keyShift = state->getProperty ("key");
    if ((keyShift.isInt() || keyShift.isDouble()) && (int) keyShift >= -12 && (int) keyShift <= 12)
    {
        selectedTransposeSemiTones = (int) keyShift;
        transposeBox.setSelectedId (selectedTransposeSemiTones + 13, juce::dontSendNotification);
        realtimeStretchSource.setPitchSemiTones (selectedTransposeSemiTones);
    }

    const auto bpm = state->getProperty ("bpm");
    if (bpm.isDouble() && (double) bpm >= 30.0 && (double) bpm <= 300.0)
        activeMetronomeBpm = (double) bpm;
    const auto beatOffset = state->getProperty ("beat_offset_seconds");
    if (beatOffset.isDouble() && std::abs ((double) beatOffset) <= 2.0)
        activeBeatOffsetSeconds = (double) beatOffset;
    const auto beatPattern = state->getProperty ("beat_pattern").toString().trim();
    if (beatPattern.isNotEmpty())
    {
        const auto parsedGroups = parseBeatGroupPatternText (beatPattern);
        if (! parsedGroups.empty())
            activeBeatGroups = parsedGroups;
    }
    metronomeSource.setTempo (juce::jmax (30.0, activeMetronomeBpm));
    metronomeSource.setBeatOffsetSeconds (activeBeatOffsetSeconds);
    metronomeSource.setBeatGroupPattern (activeBeatGroups);
    refreshMetronomeControls();
    refreshTempoEditors();

    refreshStemSelectionVisuals();
    refreshSpeedButtons();
    refreshTransposeBox();
    refreshTransportButtons();
}

void GuitarStemSplitAudioProcessorEditor::refreshStemLanes()
{
    if (stemsBounds.isEmpty())
        return;

    const auto laneHeight = 102;
    const auto laneGap = 8;
    auto contentWidth = juce::jmax (stemsViewport.getMaximumVisibleWidth(), stemsBounds.getWidth()) - 16;
    auto y = 0;

    for (auto* lane : stemLanes)
    {
        if (! lane->isVisible())
            continue;

        lane->setBounds (0, y, contentWidth, laneHeight);
        y += laneHeight + laneGap;
    }

    stemsViewportContent.setSize (contentWidth, juce::jmax (stemsBounds.getHeight(), y));
}

void GuitarStemSplitAudioProcessorEditor::updateStemLanePlayheads()
{
    const auto positionSeconds = previewTransport.getCurrentPosition();
    const auto lengthSeconds = previewTransport.getLengthInSeconds();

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

void GuitarStemSplitAudioProcessorEditor::applyGroupedStemSoloState (int triggerLaneIndex, bool shouldSolo)
{
    const auto indices = getGroupedStemLaneIndices (triggerLaneIndex);

    for (const auto index : indices)
    {
        stemTrackStates[(size_t) index].soloed = shouldSolo;
        if (auto* lane = stemLanes[index])
            lane->setSoloState (shouldSolo);
    }

    rebuildStemMonitorInputs();
    syncMonitoringSourceToTrackState();
}

void GuitarStemSplitAudioProcessorEditor::applyGroupedStemMuteState (int triggerLaneIndex, bool shouldMute)
{
    const auto indices = getGroupedStemLaneIndices (triggerLaneIndex);

    for (const auto index : indices)
    {
        stemTrackStates[(size_t) index].muted = shouldMute;
        if (auto* lane = stemLanes[index])
            lane->setMuteState (shouldMute);
    }

    rebuildStemMonitorInputs();
    syncMonitoringSourceToTrackState();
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

    auto stemsVar = object->getProperty ("stems");
    auto* stemsObject = stemsVar.getDynamicObject();
    if (stemsObject == nullptr)
        return;

    loadedManifestFile = manifestFile;
    loadedManifestModified = modified;
    stemTrackStates.clear();
    selectedStemLaneIndices.clear();
    stemSelectionAnchorIndex = -1;
    stemsMixer.removeAllInputs();

    int laneIndex = 0;
    for (auto* lane : stemLanes)
    {
        lane->setVisible (false);
        lane->clearStem();
    }

    for (const auto& property : stemsObject->getProperties())
    {
        if (laneIndex >= stemLanes.size())
            break;

        const juce::File stemFile (property.value.toString());
        if (! stemFile.existsAsFile())
            continue;

        StemTrackState state;
        state.stemName = property.name.toString().toUpperCase();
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
}

void GuitarStemSplitAudioProcessorEditor::importAudioFile (const juce::File& file)
{
    if (! file.existsAsFile())
        return;

    previewTransport.stop();
    stopStemMonitoring();
    detachPreviewAudioCallbackIfNeeded();
    previewPlaybackActive = false;
    masterTimelineSeconds = 0.0;
    masterTimelineAnchorSeconds = 0.0;
    masterTimelineAnchorTimestampMs = juce::Time::getMillisecondCounterHiRes();

    audioProcessor.setSelectedInputFile (file);
    lastPreviewFile = file;
    originalWaveformView.setFile (file);
    loadStandalonePreviewFile (file);
    loopEnabled = false;
    loopStartSeconds = 0.0;
    loopEndSeconds = 0.0;
    loadedManifestFile = juce::File();
    loadedManifestModified = juce::Time();
    selectedStemLaneIndices.clear();
    stemSelectionAnchorIndex = -1;
    for (auto* lane : stemLanes)
    {
        lane->setVisible (false);
        lane->clearStem();
    }
    stemTrackStates.clear();
    refreshStemSelectionVisuals();
    stemsHintLabel.setText ("Separated stems will appear here after a successful run.", juce::dontSendNotification);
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
    previewTransport.stop();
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

bool GuitarStemSplitAudioProcessorEditor::configureStemPlaybackFile (StemTrackState& state, const juce::File& file)
{
    std::unique_ptr<juce::AudioFormatReader> reader (previewFormatManager.createReaderFor (file));
    if (reader == nullptr)
        return false;

    auto newReaderSource = std::make_unique<juce::AudioFormatReaderSource> (reader.release(), true);
    auto newTransport = std::make_unique<juce::AudioTransportSource>();
    newTransport->setGain ((float) state.volume);
    newTransport->setSource (newReaderSource.get(), previewReadAheadSamples, &previewReadThread,
                             newReaderSource->getAudioFormatReader()->sampleRate);
    newTransport->setPosition (0.0);

    if (state.transport != nullptr)
    {
        state.transport->stop();
        state.transport->setSource (nullptr);
    }
    state.readerSource.reset();

    state.playbackFile = file;
    state.readerSource = std::move (newReaderSource);
    state.transport = std::move (newTransport);
    return true;
}

void GuitarStemSplitAudioProcessorEditor::clearStandalonePreviewFile()
{
    previewTransport.stop();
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

std::vector<size_t> GuitarStemSplitAudioProcessorEditor::collectPitchPreservedStemIndicesForCurrentMonitorSelection() const
{
    std::vector<size_t> indices;
    if (! shouldMonitorStems())
        return indices;

    bool anySolo = false;
    for (const auto& state : stemTrackStates)
        anySolo = anySolo || state.soloed;

    for (size_t index = 0; index < stemTrackStates.size(); ++index)
        if (shouldIncludeStemInMonitor (stemTrackStates[index], anySolo))
            indices.push_back (index);

    return indices;
}

bool GuitarStemSplitAudioProcessorEditor::currentMonitorSelectionNeedsPitchPreservedStems (double rate) const
{
    if ((rate >= 0.999 || rate <= 0.0) && selectedTransposeSemiTones == 0)
        return false;

    for (const auto index : collectPitchPreservedStemIndicesForCurrentMonitorSelection())
    {
        if (index >= stemTrackStates.size())
            continue;

        const auto& state = stemTrackStates[index];
        const auto expectedFile = buildPitchPreservedCacheFile (state.file, rate, selectedTransposeSemiTones);
        if (! expectedFile.existsAsFile() || state.playbackFile != expectedFile)
            return true;
    }

    return false;
}

juce::AudioSource* GuitarStemSplitAudioProcessorEditor::getDesiredPreviewAudioSource()
{
    return shouldMonitorStems()
             ? static_cast<juce::AudioSource*> (&stemsMixer)
             : static_cast<juce::AudioSource*> (&previewTransport);
}

void GuitarStemSplitAudioProcessorEditor::requestPitchPreservedPreviewRate (double rate)
{
    const auto clampedRate = juce::jlimit (0.35, 1.0, rate);
    workspaceDirty = true;
    const auto semiTones = selectedTransposeSemiTones;
    const auto currentPosition = getSynchronizedTimelinePositionSeconds();

    if (! realtimeStretchSource.isAvailable())
    {
        const auto resumePlayback = previewPlaybackActive;
        const auto sourceFile = audioProcessor.getSelectedInputFile();
        const auto requiredStemIndices = collectPitchPreservedStemIndicesForCurrentMonitorSelection();

        std::vector<juce::File> stemSourceFiles;
        std::vector<juce::File> stemPlaybackFiles;
        stemSourceFiles.reserve (stemTrackStates.size());
        stemPlaybackFiles.reserve (stemTrackStates.size());

        for (const auto& state : stemTrackStates)
        {
            stemSourceFiles.push_back (state.file);
            stemPlaybackFiles.push_back (state.playbackFile.existsAsFile() ? state.playbackFile : state.file);
        }

        previewStretchBusy = true;
        requestedPlaybackRate = clampedRate;
        refreshSpeedButtons();
        refreshTransposeBox();
        refreshTransportButtons();

        if (clampedRate >= 0.999 && clampedRate <= 1.001 && semiTones == 0)
        {
            for (size_t index = 0; index < stemPlaybackFiles.size(); ++index)
                stemPlaybackFiles[index] = stemSourceFiles[index];

            applyPitchPreservedPreviewRate (1.0, sourceFile, stemPlaybackFiles, currentPosition, resumePlayback);
            return;
        }

        const auto runtime = resolvePreviewStretchRuntime();
        const juce::Component::SafePointer<GuitarStemSplitAudioProcessorEditor> safeThis (this);

        std::thread ([safeThis, clampedRate, semiTones, runtime, sourceFile, stemSourceFiles, stemPlaybackFiles, requiredStemIndices, currentPosition, resumePlayback]() mutable
        {
            juce::File previewPlaybackFile = sourceFile;
            juce::String errorText;

            if (sourceFile.existsAsFile())
                if (! ensurePitchPreservedCache (runtime, sourceFile, clampedRate, semiTones, previewPlaybackFile, errorText))
                {
                    juce::MessageManager::callAsync ([safeThis, errorText]()
                    {
                        if (safeThis == nullptr)
                            return;
                        safeThis->previewStretchBusy = false;
                        safeThis->requestedPlaybackRate = safeThis->selectedPlaybackRate;
                        safeThis->transportStatusLabel.setText (Strings::tr ("Stretch render failed: ") + errorText, juce::dontSendNotification);
                        safeThis->refreshTransportButtons();
                        safeThis->refreshSpeedButtons();
                        safeThis->refreshTransposeBox();
                    });
                    return;
                }

            for (const auto index : requiredStemIndices)
                if (index < stemSourceFiles.size())
                {
                    juce::File outputFile;
                    if (! ensurePitchPreservedCache (runtime, stemSourceFiles[index], clampedRate, semiTones, outputFile, errorText))
                    {
                        juce::MessageManager::callAsync ([safeThis, errorText]()
                        {
                            if (safeThis == nullptr)
                                return;
                            safeThis->previewStretchBusy = false;
                            safeThis->requestedPlaybackRate = safeThis->selectedPlaybackRate;
                            safeThis->transportStatusLabel.setText (Strings::tr ("Stretch render failed: ") + errorText, juce::dontSendNotification);
                            safeThis->refreshTransportButtons();
                            safeThis->refreshSpeedButtons();
                            safeThis->refreshTransposeBox();
                        });
                        return;
                    }

                    stemPlaybackFiles[index] = outputFile;
                }

            juce::MessageManager::callAsync (
                [safeThis, clampedRate, previewPlaybackFile, renderedStemPlaybackFiles = std::move (stemPlaybackFiles), currentPosition, resumePlayback]() mutable
                {
                    if (safeThis == nullptr)
                        return;

                    safeThis->applyPitchPreservedPreviewRate (clampedRate,
                                                              previewPlaybackFile,
                                                              std::move (renderedStemPlaybackFiles),
                                                              currentPosition,
                                                              resumePlayback);
                });
        }).detach();
        return;
    }

    previewStretchBusy = false;
    selectedPlaybackRate = clampedRate;
    requestedPlaybackRate = clampedRate;

    realtimeStretchSource.setRate (clampedRate);
    realtimeStretchSource.setPitchSemiTones (semiTones);
    realtimeStretchSource.setInputSource (getDesiredPreviewAudioSource());
    setAllPreviewPositions (currentPosition);
    masterTimelineSeconds = currentPosition;
    masterTimelineAnchorSeconds = currentPosition;
    masterTimelineAnchorTimestampMs = juce::Time::getMillisecondCounterHiRes();
    refreshSpeedButtons();
    refreshTransposeBox();
    refreshTransportButtons();
    refreshPreviewState();
}

void GuitarStemSplitAudioProcessorEditor::applyPitchPreservedPreviewRate (double rate,
                                                                          juce::File previewPlaybackFile,
                                                                          std::vector<juce::File> stemPlaybackFiles,
                                                                          double timelinePositionSeconds,
                                                                          bool resumePlayback)
{
    previewTransport.stop();
    stopStemMonitoring();
    detachPreviewAudioCallbackIfNeeded();
    stemsMixer.removeAllInputs();
    previewPlaybackActive = false;

    selectedPlaybackRate = rate;
    requestedPlaybackRate = rate;
    previewStretchBusy = false;

    if (previewPlaybackFile.existsAsFile())
        loadStandalonePreviewFile (previewPlaybackFile);

    for (size_t index = 0; index < stemTrackStates.size() && index < stemPlaybackFiles.size(); ++index)
        if (! stemPlaybackFiles[index].existsAsFile() || ! configureStemPlaybackFile (stemTrackStates[index], stemPlaybackFiles[index]))
            return;

    rebuildStemMonitorInputs();
    setAllPreviewPositions (timelinePositionSeconds);
    masterTimelineSeconds = timelinePositionSeconds;
    masterTimelineAnchorSeconds = timelinePositionSeconds;
    masterTimelineAnchorTimestampMs = juce::Time::getMillisecondCounterHiRes();

    realtimeStretchSource.setInputSource (getDesiredPreviewAudioSource());
    if (resumePlayback)
    {
        attachPreviewAudioCallbackIfNeeded();
        if (shouldMonitorStems())
            startStemMonitoring();
        else
            previewTransport.start();
        previewPlaybackActive = true;
    }

    refreshSpeedButtons();
    refreshTransposeBox();
    refreshTransportButtons();
    refreshPreviewState();
}

bool GuitarStemSplitAudioProcessorEditor::shouldMonitorStems() const
{
    bool anySolo = false;
    bool anyMuted = false;

    for (const auto& state : stemTrackStates)
    {
        anySolo = anySolo || state.soloed;
        anyMuted = anyMuted || state.muted;
    }

    return anySolo || anyMuted;
}

bool GuitarStemSplitAudioProcessorEditor::isAnyPreviewRunning() const
{
    if (previewTransport.isPlaying())
        return true;

    return stemsMonitoringActive;
}

bool GuitarStemSplitAudioProcessorEditor::shouldIncludeStemInMonitor (const StemTrackState& state, bool anySolo) const
{
    return anySolo ? state.soloed : ! state.muted;
}

double GuitarStemSplitAudioProcessorEditor::getSynchronizedTimelinePositionSeconds() const
{
    auto positionSeconds = masterTimelineAnchorSeconds;

    if (previewPlaybackActive && masterTimelineAnchorTimestampMs > 0.0)
    {
        const auto elapsed = (juce::Time::getMillisecondCounterHiRes() - masterTimelineAnchorTimestampMs) / 1000.0;
        positionSeconds += juce::jmax (0.0, elapsed) * selectedPlaybackRate;
    }

    const auto lengthSeconds = getCurrentPreviewLengthSeconds();
    if (lengthSeconds > 0.0)
    {
        positionSeconds = juce::jlimit (0.0, lengthSeconds, positionSeconds);
    }

    return positionSeconds;
}

void GuitarStemSplitAudioProcessorEditor::rebuildStemMonitorInputs()
{
    const auto currentSource = realtimeStretchSource.getInputSource();
    const auto keepAlignedPosition = (currentSource == static_cast<juce::AudioSource*> (&stemsMixer))
                                       ? getCurrentPreviewPositionSeconds()
                                       : -1.0;

    stemsMixer.removeAllInputs();

    bool anySolo = false;
    for (const auto& state : stemTrackStates)
        anySolo = anySolo || state.soloed;

    for (auto& state : stemTrackStates)
    {
        if (state.transport == nullptr)
            continue;

        const auto includeTrack = shouldIncludeStemInMonitor (state, anySolo);
        if (includeTrack)
            stemsMixer.addInputSource (state.transport.get(), false);
    }

    if (keepAlignedPosition >= 0.0)
        setAllPreviewPositions (keepAlignedPosition);

    refreshTransportButtons();
}

void GuitarStemSplitAudioProcessorEditor::syncMonitoringSourceToTrackState()
{
    auto* const desiredSource = getDesiredPreviewAudioSource();
    auto* const currentSource = realtimeStretchSource.getInputSource();

    if (! realtimeStretchSource.isAvailable()
        && desiredSource == static_cast<juce::AudioSource*> (&stemsMixer)
        && currentMonitorSelectionNeedsPitchPreservedStems (selectedPlaybackRate))
    {
        requestPitchPreservedPreviewRate (selectedPlaybackRate);
        return;
    }

    if (currentSource == desiredSource)
    {
        refreshTransportButtons();
        refreshPreviewState();
        return;
    }

    const auto wasRunning = isAnyPreviewRunning();
    const auto currentPosition = getSynchronizedTimelinePositionSeconds();

    previewTransport.stop();
    stopStemMonitoring();

    realtimeStretchSource.setInputSource (desiredSource);
    setAllPreviewPositions (currentPosition);
    masterTimelineSeconds = currentPosition;
    masterTimelineAnchorSeconds = currentPosition;
    masterTimelineAnchorTimestampMs = juce::Time::getMillisecondCounterHiRes();

    if (wasRunning)
    {
        attachPreviewAudioCallbackIfNeeded();
        if (desiredSource == static_cast<juce::AudioSource*> (&stemsMixer))
            startStemMonitoring();
        else
            previewTransport.start();
        previewPlaybackActive = true;
    }
    else
    {
        previewPlaybackActive = false;
    }

    refreshTransportButtons();
    refreshPreviewState();
}

void GuitarStemSplitAudioProcessorEditor::startStemMonitoring()
{
    for (auto& state : stemTrackStates)
        if (state.transport != nullptr)
            if (! state.transport->isPlaying())
                state.transport->start();
    stemsMonitoringActive = true;
}

void GuitarStemSplitAudioProcessorEditor::stopStemMonitoring()
{
    for (auto& state : stemTrackStates)
        if (state.transport != nullptr && state.transport->isPlaying())
            state.transport->stop();
    stemsMonitoringActive = false;
}

void GuitarStemSplitAudioProcessorEditor::setAllPreviewPositions (double seconds)
{
    const auto playbackSeconds = realtimeStretchSource.isAvailable()
                                   ? seconds
                                   : (selectedPlaybackRate > 0.0 ? seconds / selectedPlaybackRate : seconds);
    previewTransport.setPosition (playbackSeconds);
    for (auto& state : stemTrackStates)
        if (state.transport != nullptr)
            state.transport->setPosition (playbackSeconds);
    realtimeStretchSource.reset();
}

double GuitarStemSplitAudioProcessorEditor::getCurrentPreviewPositionSeconds() const
{
    return masterTimelineSeconds;
}

double GuitarStemSplitAudioProcessorEditor::getCurrentPreviewLengthSeconds() const
{
    if (previewTransport.getLengthInSeconds() > 0.0)
        return realtimeStretchSource.isAvailable() ? previewTransport.getLengthInSeconds()
                                                   : previewTransport.getLengthInSeconds() * selectedPlaybackRate;

    if (shouldMonitorStems())
    {
        double length = 0.0;
        for (const auto& state : stemTrackStates)
            if (state.transport != nullptr)
                length = juce::jmax (length, state.transport->getLengthInSeconds());
        return realtimeStretchSource.isAvailable() ? length : length * selectedPlaybackRate;
    }

    double length = 0.0;
    for (const auto& state : stemTrackStates)
        if (state.transport != nullptr)
            length = juce::jmax (length, state.transport->getLengthInSeconds());

    return realtimeStretchSource.isAvailable() ? length : length * selectedPlaybackRate;
}

void GuitarStemSplitAudioProcessorEditor::attachPreviewAudioCallbackIfNeeded()
{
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
    const auto currentOutput = audioProcessor.getSelectedOutputDirectory();
    const auto outputText = currentOutput != juce::File() && currentOutput.getFullPathName().isNotEmpty()
                              ? currentOutput.getFullPathName()
                              : "Same folder as the imported source file";
    settingsPathLabel.setText (Strings::tr ("Default export path: ") + outputText, juce::dontSendNotification);

    juce::String audioDeviceText = "Audio engine: CoreAudio standalone host";
#if JucePlugin_Build_Standalone
    if (auto* holder = juce::StandalonePluginHolder::getInstance())
    {
        if (auto* device = holder->deviceManager.getCurrentAudioDevice())
        {
            audioDeviceText = "Audio engine: " + device->getName()
                            + " | outputs " + juce::String (device->getActiveOutputChannels().countNumberOfSetBits());
        }
        else
        {
            audioDeviceText = "Audio engine: no active output device";
        }
    }
#endif

    settingsAudioLabel.setText (
        audioDeviceText + " | Workflow: " + currentWorkflowLabel()
        + " | Format: " + audioProcessor.getSelectedOutputFormat().toUpperCase(),
        juce::dontSendNotification
    );

    settingsHintLabel.setText (
        "Token management, persistent defaults, and explicit device routing land in later refactor sprints.",
        juce::dontSendNotification
    );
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
    if (activeTab != EditorTab::separation || files.isEmpty())
        return false;

    const juce::File file (files[0]);
    return file.hasFileExtension ("wav;mp3;flac;m4a");
}

void GuitarStemSplitAudioProcessorEditor::fileDragEnter (const juce::StringArray& files, int x, int y)
{
    juce::ignoreUnused (x, y);
    dragActive = isInterestedInFileDrag (files);
    originalWaveformView.setDragActive (dragActive);
}

void GuitarStemSplitAudioProcessorEditor::fileDragExit (const juce::StringArray& files)
{
    juce::ignoreUnused (files);
    dragActive = false;
    originalWaveformView.setDragActive (false);
    refreshPreviewState();
}

void GuitarStemSplitAudioProcessorEditor::filesDropped (const juce::StringArray& files, int x, int y)
{
    juce::ignoreUnused (x, y);

    if (isInterestedInFileDrag (files))
        importAudioFile (juce::File (files[0]));

    dragActive = false;
    originalWaveformView.setDragActive (false);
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
        historyDetailLabel.setText (Strings::tr ("No task history yet."), juce::dontSendNotification);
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
        historyDetailLabel.setText (Strings::tr ("Task history file is invalid."), juce::dontSendNotification);
        return;
    }

    const auto* array = parsed.getArray();
    if (array == nullptr || array->isEmpty())
    {
        historyDetailLabel.setText (Strings::tr ("No task history yet."), juce::dontSendNotification);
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
    mvsepInfoLabel.setText (Strings::tr ("MVSep: checking account status..."), juce::dontSendNotification);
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
                        safeThis->mvsepInfoLabel.setText (Strings::tr ("MVSep: unable to start account check."), juce::dontSendNotification);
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

    juce::String exportPreview;
    if (auto* recordsArray = object->getProperty ("export_records").getArray())
    {
        const auto previewCount = juce::jmin (3, recordsArray->size());
        for (int index = 0; index < previewCount; ++index)
        {
            if (auto* recordObject = recordsArray->getReference (index).getDynamicObject())
            {
                exportPreview << "\n- "
                              << recordObject->getProperty ("name").toString()
                              << " ("
                              << recordObject->getProperty ("category").toString()
                              << ")";
            }
        }

        if ((int) recordsArray->size() > previewCount)
            exportPreview << "\n- +" << juce::String ((int) recordsArray->size() - previewCount) << " more exports";
    }

    const auto inputMd5 = object->getProperty ("input_md5").toString();
    const auto splitHash = object->getProperty ("guitar_split_hash").toString();

    historyDetailLabel.setText (
        "Input: " + juce::File (object->getProperty ("input_file").toString()).getFileName() + "\n"
        "Mode: " + object->getProperty ("process_mode").toString()
        + " | Splitter: " + object->getProperty ("guitar_splitter").toString()
        + " | Format: " + object->getProperty ("output_format").toString()
        + " | MP3: " + object->getProperty ("mp3_bitrate_kbps").toString() + "kbps\n"
        "Success: " + object->getProperty ("success").toString()
        + " | Created: " + juce::Time ((juce::int64) ((double) object->getProperty ("created_at") * 1000.0)).toString (true, true, true, true) + "\n"
        "MD5: " + (inputMd5.isNotEmpty() ? inputMd5 : "not recorded") + "\n"
        "Exports: " + object->getProperty ("export_count").toString()
        + " | Stems: " + object->getProperty ("stem_count").toString()
        + " | Guitar Detail: " + object->getProperty ("guitar_detail_count").toString()
        + (splitHash.isNotEmpty() ? " | Hash: " + splitHash : "") + "\n"
        "Output: " + object->getProperty ("output_dir").toString() + "\n"
        "Summary: " + object->getProperty ("summary").toString()
        + (exportPreview.isNotEmpty() ? "\nRecent Exports:" + exportPreview : ""),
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
        return Strings::tr ("elapsed ") + juce::String::formatted ("%d:%02d:%02d", hours, minutes, seconds);

    return Strings::tr ("elapsed ") + juce::String::formatted ("%02d:%02d", minutes, seconds);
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

    return message;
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
    auto text = translateBackendMessage (status.message);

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

    if (isMelBandRoformerWorkflow (audioProcessor.getSelectedModelPreset()))
    {
        stepsLabel.setText(
            Strings::tr ("Workflow: Mel Guitar + Lead/Rhythm") + "\n"
            + Strings::tr ("1. Prepare: ") + Strings::tr (phaseState ("prepare")) + "\n"
            + Strings::tr ("2. Mel guitar isolate: ") + Strings::tr (phaseState ("stage-1")) + "\n"
            + Strings::tr ("3. Local lead/rhythm split: ") + Strings::tr (phaseState ("stage-2")) + "\n"
            + Strings::tr ("4. Finalize export: ") + Strings::tr (phaseState ("finalize")),
            juce::dontSendNotification
        );
    }
    else if (audioProcessor.getSelectedProcessMode() == "stems-only")
    {
        stepsLabel.setText(
            Strings::tr ("Workflow: 6 Stems Only") + "\n"
            + Strings::tr ("1. Prepare: ") + Strings::tr (phaseState ("prepare")) + "\n"
            + Strings::tr ("2. Demucs 6 stems: ") + Strings::tr (phaseState ("stage-1")) + "\n"
            + Strings::tr ("3. Finalize export: ") + Strings::tr (phaseState ("finalize")),
            juce::dontSendNotification
        );
    }
    else
    {
        stepsLabel.setText(
            Strings::tr ("Workflow: 6 Stems + Lead/Rhythm") + "\n"
            + Strings::tr ("1. Prepare: ") + Strings::tr (phaseState ("prepare")) + "\n"
            + Strings::tr ("2. Demucs 6 stems: ") + Strings::tr (phaseState ("stage-1")) + "\n"
            + Strings::tr ("3. MVSep Lead/Rhythm: ") + Strings::tr (phaseState ("stage-2")) + "\n"
            + Strings::tr ("4. Finalize export: ") + Strings::tr (phaseState ("finalize")),
            juce::dontSendNotification
        );
    }

    if (status.manifestFile.existsAsFile())
        manifestLabel.setText (Strings::tr ("Manifest: ") + status.manifestFile.getFullPathName(), juce::dontSendNotification);
    else
        manifestLabel.setText (
            Strings::tr ("Preset: ") + audioProcessor.getSelectedPreset()
            + "  |  " + Strings::tr ("Workflow: ") + currentWorkflowLabel()
            + "  |  " + Strings::tr ("Format: ") + audioProcessor.getSelectedOutputFormat().toUpperCase(),
            juce::dontSendNotification
        );

    if (status.logFile != juce::File())
        monitorLabel.setText (Strings::tr ("Log: ") + status.logFile.getFullPathName(), juce::dontSendNotification);

    if (status.finished && ! status.failed)
    {
        auto summary = status.resultSummary;
        if (summary.startsWith ("Done in "))
            summary = Strings::tr ("Done in ") + summary.fromFirstOccurrenceOf ("Done in ", false, false);
        resultDetailLabel.setText (
            summary.isNotEmpty() ? summary : Strings::tr ("Task completed successfully."),
            juce::dontSendNotification
        );
        errorDetailLabel.setText (Strings::tr ("No errors."), juce::dontSendNotification);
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

        resultDetailLabel.setText (Strings::tr ("Task failed before full output was produced."), juce::dontSendNotification);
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
                                        : Strings::tr ("Live summary appears here while a task is running."),
            juce::dontSendNotification
        );
        errorDetailLabel.setText (Strings::tr ("No errors."), juce::dontSendNotification);
    }

    runButton.setEnabled (! status.running);
    cancelButton.setEnabled (status.running);
    refreshRunButtonAppearance();
}
