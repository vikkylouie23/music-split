#include "WaveformOverview.h"
#include "Theme.h"
#include "Strings.h"

#include <cmath>
#include <vector>

WaveformOverview::WaveformOverview()
    : thumbnailCache (8), thumbnail (1024, formatManager, thumbnailCache)
{
    formatManager.registerBasicFormats();
    thumbnail.addChangeListener (this);
    setOpaque (false);
    setWantsKeyboardFocus (true);
    setMouseClickGrabsKeyboardFocus (true);
}

WaveformOverview::~WaveformOverview()
{
    thumbnail.removeChangeListener (this);
}

void WaveformOverview::resized()
{
    invalidateWaveformCache();
}

void WaveformOverview::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    const auto waveformArea = getWaveformArea();
    const auto cornerSize = 9.0f;


    if (showContainerChrome)
        Theme::drawRecessedPanel (g, bounds, 14.0f);
    else if (showOutline)
    {
        g.setColour (Theme::hairline().withAlpha (0.60f));
        g.drawRoundedRectangle (bounds.reduced (0.5f), cornerSize, 1.0f);
    }

    if (thumbnail.getTotalLength() > 0.0)
    {
        auto clipScope = juce::Graphics::ScopedSaveState (g);
        g.reduceClipRegion (waveformArea.toNearestInt());

        if (loopEndSeconds > loopStartSeconds)
        {
            const auto loopX = secondsToPosition (loopStartSeconds);
            const auto loopWidth = juce::jmax (2.0f, secondsToPosition (loopEndSeconds) - loopX);
            g.setColour (Theme::accent().withAlpha (0.08f));
            g.fillRoundedRectangle (juce::Rectangle<float> (loopX, waveformArea.getY(), loopWidth, waveformArea.getHeight()), 8.0f);
        }

        paintBeatGrid (g, waveformArea);

        auto waveformPath = createWaveformPath (waveformArea);
        g.setColour (waveformColour.withAlpha (waveformFillAlpha * 0.72f));
        g.fillPath (waveformPath);

        g.setColour (waveformColour.withAlpha (waveformStrokeAlpha));
        g.strokePath (waveformPath, juce::PathStrokeType (1.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        if (loopEndSeconds > loopStartSeconds)
        {
            const auto startX = secondsToPosition (loopStartSeconds);
            const auto endX = secondsToPosition (loopEndSeconds);
            g.setColour (Theme::accentSoft().withAlpha (0.82f));
            g.fillRect (juce::Rectangle<float> (startX - 1.0f, waveformArea.getY(), 2.0f, waveformArea.getHeight()));
            g.fillRect (juce::Rectangle<float> (endX - 1.0f, waveformArea.getY(), 2.0f, waveformArea.getHeight()));
        }
        else if (keyboardLoopAnchorSeconds.has_value())
        {
            const auto anchorX = secondsToPosition (*keyboardLoopAnchorSeconds);
            g.setColour (Theme::accentSoft().withAlpha (0.72f));
            g.fillRect (juce::Rectangle<float> (anchorX - 1.0f, waveformArea.getY(), 2.0f, waveformArea.getHeight()));
        }

        const auto safeDuration = juce::jmax (thumbnail.getTotalLength(), durationSeconds, 0.001);
        const auto normalized = juce::jlimit (0.0, 1.0, playheadSeconds / safeDuration);
        const auto playheadX = waveformArea.getX() + waveformArea.getWidth() * (float) normalized;
        juce::Path playheadPath;
        playheadPath.addRectangle (playheadX - 1.0f, waveformArea.getY(), 2.0f, waveformArea.getHeight());
        if (playheadGlowEnabled)
            juce::DropShadow (Theme::accentSoft().withAlpha (0.10f), 6, {}).drawForPath (g, playheadPath);
        g.setColour (juce::Colours::white.withAlpha (0.96f));
        g.fillRect (juce::Rectangle<float> (playheadX - 1.0f, waveformArea.getY(), 2.0f, waveformArea.getHeight()));
        g.fillEllipse (playheadX - 4.0f, waveformArea.getY() - 6.0f, 8.0f, 8.0f);
    }
    else
    {
        g.setColour (Theme::textMuted());
        g.setFont (Theme::bodyFont (15.0f));
        g.drawFittedText (Strings::tr ("Drop audio here"),
                          getLocalBounds().reduced (14), juce::Justification::centred, 3);
    }

    if (dragActive)
    {
        g.setColour (Theme::accent().withAlpha (0.10f));
        g.fillRoundedRectangle (bounds, cornerSize);
        g.setColour (Theme::focusRing().withAlpha (0.56f));
        g.drawRoundedRectangle (bounds.reduced (2.0f), cornerSize - 2.0f, 1.0f);
    }
    else if (showContainerChrome)
    {
        g.setColour (Theme::hairline().withAlpha (0.64f));
        g.drawRoundedRectangle (bounds.reduced (1.0f), 14.0f, 1.0f);
    }

    if (hasKeyboardFocus (true))
    {
        g.setColour (Theme::focusRing().withAlpha (0.76f));
        g.drawRoundedRectangle (bounds.reduced (2.0f), cornerSize - 2.0f, 1.4f);
    }
}

void WaveformOverview::setShowOutline (bool shouldShow)
{
    if (showOutline == shouldShow)
        return;

    showOutline = shouldShow;
    repaint();
}

void WaveformOverview::mouseDown (const juce::MouseEvent& event)
{
    grabKeyboardFocus();
    isSelectingRegion = false;

    if (beginBeatGridDrag (event))
        return;

    mouseDownX = event.position.x;
    selectionAnchorX = event.position.x;
}

void WaveformOverview::mouseDrag (const juce::MouseEvent& event)
{
    if (beatGridDragActive)
    {
        updateBeatGridDrag (event);
        return;
    }

    if (thumbnail.getTotalLength() <= 0.0)
        return;

    if (! isSelectingRegion && std::abs (event.position.x - mouseDownX) > 6.0f)
        isSelectingRegion = true;

    if (! isSelectingRegion)
        return;

    keyboardLoopAnchorSeconds.reset();
    // Loop points land on beat-grid lines when the grid is visible; hold
    // Shift for free placement.
    const auto snapDisabled = event.mods.isShiftDown();
    const auto start = snapLoopPointToBeatGrid (positionToSeconds (selectionAnchorX), snapDisabled);
    const auto end = snapLoopPointToBeatGrid (positionToSeconds (event.position.x), snapDisabled);
    loopStartSeconds = juce::jmin (start, end);
    loopEndSeconds = juce::jmax (start, end);

    if (onLoopRegionChanged != nullptr)
        onLoopRegionChanged (loopStartSeconds, loopEndSeconds);

    repaint();
}

bool WaveformOverview::keyPressed (const juce::KeyPress& key)
{
    if (thumbnail.getTotalLength() <= 0.0)
        return false;

    const auto safeDuration = juce::jmax (thumbnail.getTotalLength(), durationSeconds, 0.001);
    const auto currentSeconds = juce::jlimit (0.0, safeDuration, playheadSeconds);
    auto seekStepSeconds = 1.0;

    if (key.getModifiers().isCommandDown() || key.getModifiers().isAltDown())
        seekStepSeconds = 10.0;
    else if (key.getModifiers().isShiftDown())
        seekStepSeconds = 5.0;

    const auto keyCode = key.getKeyCode();

    if (keyCode == juce::KeyPress::leftKey)
    {
        seekToSeconds (currentSeconds - seekStepSeconds);
        return true;
    }

    if (keyCode == juce::KeyPress::rightKey)
    {
        seekToSeconds (currentSeconds + seekStepSeconds);
        return true;
    }

    if (keyCode == juce::KeyPress::homeKey)
    {
        seekToSeconds (0.0);
        return true;
    }

    if (keyCode == juce::KeyPress::endKey)
    {
        seekToSeconds (safeDuration);
        return true;
    }

    if (keyCode == juce::KeyPress::escapeKey)
    {
        if (beatGridDragActive)
        {
            beatGridDragActive = false;
            repaint();
            return true;
        }
        keyboardLoopAnchorSeconds.reset();
        clearLoopRegion();
        if (onLoopRegionChanged != nullptr)
            onLoopRegionChanged (0.0, 0.0);
        return true;
    }

    const auto character = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());

    if (character == '[' || character == 'i')
        return markLoopPoint (true, key.getModifiers().isShiftDown());
    if (character == ']' || character == 'o')
        return markLoopPoint (false, key.getModifiers().isShiftDown());
    return false;
}

bool WaveformOverview::markLoopPoint (bool isStart, bool disableSnap)
{
    const auto duration = juce::jmax (thumbnail.getTotalLength(), durationSeconds);
    if (duration <= 0.0)
        return false;

    const auto seconds = juce::jlimit (0.0, duration, playheadSeconds);
    if (isStart)
    {
        clearLoopRegion();
        keyboardLoopAnchorSeconds = snapLoopPointToBeatGrid (seconds, disableSnap);
        if (onLoopRegionChanged)
            onLoopRegionChanged (0.0, 0.0);
        repaint();
        return true;
    }

    if (! keyboardLoopAnchorSeconds.has_value())
        return false;

    const auto anchor = *keyboardLoopAnchorSeconds;
    keyboardLoopAnchorSeconds.reset();
    publishKeyboardLoopRegion (anchor, seconds, disableSnap);
    return true;
}

void WaveformOverview::focusGained (FocusChangeType)
{
    repaint();
}

void WaveformOverview::focusLost (FocusChangeType)
{
    repaint();
}

void WaveformOverview::mouseUp (const juce::MouseEvent& event)
{
    if (beatGridDragActive)
    {
        beatGridDragActive = false;
        repaint();
        return;
    }

    if (thumbnail.getTotalLength() <= 0.0)
        return;

    if (! isSelectingRegion)
    {
        if (onSeekRequested != nullptr)
            onSeekRequested (positionToSeconds (event.position.x));
        return;
    }

    const auto snapDisabled = event.mods.isShiftDown();
    const auto start = snapLoopPointToBeatGrid (positionToSeconds (selectionAnchorX), snapDisabled);
    const auto end = snapLoopPointToBeatGrid (positionToSeconds (event.position.x), snapDisabled);
    loopStartSeconds = juce::jmin (start, end);
    loopEndSeconds = juce::jmax (start, end);

    if (std::abs (loopEndSeconds - loopStartSeconds) < 0.05)
    {
        clearLoopRegion();
        if (onLoopRegionChanged != nullptr)
            onLoopRegionChanged (0.0, 0.0);
        return;
    }

    if (onLoopRegionChanged != nullptr)
        onLoopRegionChanged (loopStartSeconds, loopEndSeconds);

    repaint();
}

void WaveformOverview::setFile (const juce::File& file)
{
    if (currentFile == file)
        return;

    currentFile = file;
    playheadSeconds = 0.0;
    durationSeconds = 0.0;
    keyboardLoopAnchorSeconds.reset();

    if (currentFile.existsAsFile())
        thumbnail.setSource (new juce::FileInputSource (currentFile));
    else
        thumbnail.clear();

    invalidateWaveformCache();
    repaint();
}

void WaveformOverview::clear()
{
    currentFile = juce::File();
    playheadSeconds = 0.0;
    durationSeconds = 0.0;
    keyboardLoopAnchorSeconds.reset();
    thumbnail.clear();
    invalidateWaveformCache();
    repaint();
}

void WaveformOverview::setDragActive (bool shouldHighlight)
{
    if (dragActive == shouldHighlight)
        return;

    dragActive = shouldHighlight;
    repaint();
}

void WaveformOverview::setPlayheadSeconds (double seconds, double newDurationSeconds)
{
    const auto resolvedSeconds = juce::jmax (0.0, seconds);
    const auto resolvedDuration = juce::jmax (newDurationSeconds, thumbnail.getTotalLength());
    const auto oldSeconds = playheadSeconds;
    const auto oldDuration = durationSeconds;

    if (std::abs (oldSeconds - resolvedSeconds) <= 0.0001
        && std::abs (oldDuration - resolvedDuration) <= 0.0001)
        return;

    playheadSeconds = resolvedSeconds;
    durationSeconds = resolvedDuration;

    if (thumbnail.getTotalLength() <= 0.0
        || std::abs (durationSeconds - oldDuration) > 0.001)
    {
        repaint();
        return;
    }

    repaint (createPlayheadRepaintBounds (oldSeconds, oldDuration)
                 .getUnion (createPlayheadRepaintBounds (playheadSeconds, durationSeconds))
                 .expanded (6, 10));
}

void WaveformOverview::setLoopRegion (double startSeconds, double endSeconds)
{
    const auto hadKeyboardAnchor = keyboardLoopAnchorSeconds.has_value();
    keyboardLoopAnchorSeconds.reset();

    const auto newLoopStart = juce::jmax (0.0, juce::jmin (startSeconds, endSeconds));
    const auto newLoopEnd = juce::jmax (newLoopStart, juce::jmax (startSeconds, endSeconds));

    if (! hadKeyboardAnchor
        && std::abs (loopStartSeconds - newLoopStart) <= 0.0001
        && std::abs (loopEndSeconds - newLoopEnd) <= 0.0001)
        return;

    loopStartSeconds = newLoopStart;
    loopEndSeconds = newLoopEnd;
    repaint();
}

void WaveformOverview::clearLoopRegion()
{
    const auto hadKeyboardAnchor = keyboardLoopAnchorSeconds.has_value();
    keyboardLoopAnchorSeconds.reset();

    if (! hadKeyboardAnchor
        && loopStartSeconds <= 0.0
        && loopEndSeconds <= 0.0
        && ! isSelectingRegion)
        return;

    loopStartSeconds = 0.0;
    loopEndSeconds = 0.0;
    isSelectingRegion = false;
    repaint();
}

void WaveformOverview::setWaveformAppearance (juce::Colour colour, float fillAlpha, float strokeAlpha)
{
    waveformColour = colour;
    waveformFillAlpha = juce::jlimit (0.0f, 1.0f, fillAlpha);
    waveformStrokeAlpha = juce::jlimit (0.0f, 1.0f, strokeAlpha);
    invalidateWaveformCache();
    repaint();
}

void WaveformOverview::setShowContainerChrome (bool shouldShow)
{
    if (showContainerChrome == shouldShow)
        return;

    showContainerChrome = shouldShow;
    invalidateWaveformCache();
    repaint();
}

void WaveformOverview::setPlayheadGlowEnabled (bool shouldEnable)
{
    if (playheadGlowEnabled == shouldEnable)
        return;

    playheadGlowEnabled = shouldEnable;
    repaint();
}

void WaveformOverview::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (thumbnail.getTotalLength() > 0.0)
        durationSeconds = thumbnail.getTotalLength();
    invalidateWaveformCache();
    repaint();
}

juce::Rectangle<float> WaveformOverview::getWaveformArea() const
{
    const auto bounds = getLocalBounds().toFloat();
    return showContainerChrome ? bounds.reduced (18.0f, 24.0f)
                               : bounds.reduced (16.0f, bounds.getHeight() < 90.f ? 7.f : 16.f);
}

double WaveformOverview::positionToSeconds (float mouseX) const
{
    const auto waveformArea = getWaveformArea();
    const auto normalized = juce::jlimit (0.0f, 1.0f, (mouseX - waveformArea.getX()) / waveformArea.getWidth());
    return thumbnail.getTotalLength() * (double) normalized;
}

float WaveformOverview::secondsToPosition (double seconds) const
{
    const auto waveformArea = getWaveformArea();
    const auto safeDuration = juce::jmax (thumbnail.getTotalLength(), durationSeconds, 0.001);
    const auto normalized = juce::jlimit (0.0, 1.0, seconds / safeDuration);
    return waveformArea.getX() + waveformArea.getWidth() * (float) normalized;
}

juce::Path WaveformOverview::createWaveformPath (juce::Rectangle<float> area) const
{
    const auto totalLength = juce::jmax (thumbnail.getTotalLength(), durationSeconds, 0.001);
    const auto channelCount = juce::jmax (1, thumbnail.getNumChannels());
    if (cachedWaveformRevision == waveformRevision
        && cachedWaveformArea == area
        && std::abs (cachedWaveformDuration - totalLength) < 0.0001
        && cachedWaveformChannels == channelCount)
        return cachedWaveformPath;

    juce::Path path;
    const auto widthSteps = juce::jmax (24, (int) std::round (area.getWidth()));
    const auto centreY = area.getCentreY();
    const auto amplitude = area.getHeight() * 0.45f;

    std::vector<juce::Point<float>> upper;
    std::vector<juce::Point<float>> lower;
    upper.reserve ((size_t) widthSteps + 1u);
    lower.reserve ((size_t) widthSteps + 1u);

    for (int step = 0; step <= widthSteps; ++step)
    {
        const auto startTime = totalLength * (double) step / (double) widthSteps;
        const auto endTime = totalLength * (double) (step + 1) / (double) widthSteps;

        float minValue = 1.0f;
        float maxValue = -1.0f;

        for (int channel = 0; channel < channelCount; ++channel)
        {
            float channelMin = 0.0f;
            float channelMax = 0.0f;
            thumbnail.getApproximateMinMax (startTime, endTime, channel, channelMin, channelMax);
            minValue = juce::jmin (minValue, channelMin);
            maxValue = juce::jmax (maxValue, channelMax);
        }

        const auto x = area.getX() + area.getWidth() * (float) step / (float) widthSteps;
        upper.push_back ({ x, centreY - maxValue * amplitude });
        lower.push_back ({ x, centreY - minValue * amplitude });
    }

    if (upper.empty())
        return path;

    path.startNewSubPath (upper.front());
    for (size_t index = 1; index < upper.size(); ++index)
        path.lineTo (upper[index]);

    for (size_t index = lower.size(); index-- > 0;)
        path.lineTo (lower[index]);

    path.closeSubPath();
    cachedWaveformPath = path;
    cachedWaveformArea = area;
    cachedWaveformDuration = totalLength;
    cachedWaveformChannels = channelCount;
    cachedWaveformRevision = waveformRevision;
    return path;
}

void WaveformOverview::invalidateWaveformCache()
{
    ++waveformRevision;
}

juce::Rectangle<int> WaveformOverview::createPlayheadRepaintBounds (double seconds, double duration) const
{
    const auto waveformArea = getWaveformArea();
    const auto safeDuration = juce::jmax (thumbnail.getTotalLength(), duration, 0.001);
    const auto normalized = juce::jlimit (0.0, 1.0, seconds / safeDuration);
    const auto x = waveformArea.getX() + waveformArea.getWidth() * (float) normalized;
    return juce::Rectangle<int> ((int) std::floor (x - 10.0f),
                                 (int) std::floor (waveformArea.getY() - 10.0f),
                                 20,
                                 (int) std::ceil (waveformArea.getHeight() + 20.0f));
}

void WaveformOverview::seekToSeconds (double seconds)
{
    const auto safeDuration = juce::jmax (thumbnail.getTotalLength(), durationSeconds, 0.001);
    const auto clampedSeconds = juce::jlimit (0.0, safeDuration, seconds);

    if (onSeekRequested != nullptr)
        onSeekRequested (clampedSeconds);
}

void WaveformOverview::publishKeyboardLoopRegion (double startSeconds, double endSeconds, bool disableSnap)
{
    endSeconds = snapLoopPointToBeatGrid (endSeconds, disableSnap);
    loopStartSeconds = juce::jmax (0.0, juce::jmin (startSeconds, endSeconds));
    loopEndSeconds = juce::jmax (loopStartSeconds, juce::jmax (startSeconds, endSeconds));
    isSelectingRegion = false;

    if (std::abs (loopEndSeconds - loopStartSeconds) < 0.05)
        loopEndSeconds = juce::jmin (juce::jmax (thumbnail.getTotalLength(), durationSeconds, 0.001),
                                     loopStartSeconds + 1.0);

    if (onLoopRegionChanged != nullptr)
        onLoopRegionChanged (loopStartSeconds, loopEndSeconds);

    repaint();
}

void WaveformOverview::setBeatGrid (double bpm, double offsetSeconds, const std::vector<int>& beatGroups)
{
    auto groups = beatGroups;
    auto total = 0;
    for (const auto group : groups)
        total += juce::jlimit (0, 64, group);
    if (groups.empty() || total <= 0)
        groups = { 4 };

    const auto changed = std::abs (beatGridBpm - bpm) > 0.0001
                      || std::abs (beatGridOffsetSeconds - offsetSeconds) > 0.0001
                      || beatGridGroups != groups;

    beatGridBpm = juce::jmax (0.0, bpm);
    beatGridOffsetSeconds = offsetSeconds;
    beatGridGroups = std::move (groups);

    if (changed)
        repaint();
}

void WaveformOverview::clearBeatGrid()
{
    if (beatGridBpm <= 0.0)
        return;

    beatGridBpm = 0.0;
    beatGridOffsetSeconds = 0.0;
    beatGridGroups = { 4 };
    beatGridDragActive = false;
    repaint();
}

bool WaveformOverview::isBeatGridAvailable() const noexcept
{
    return beatGridBpm > 0.0;
}

int WaveformOverview::beatAccentLevel (long long beatIndex) const
{
    auto total = 0;
    for (const auto group : beatGridGroups)
        total += group;
    if (total <= 0)
        return 0;

    auto index = beatIndex % total;
    if (index < 0)
        index += total;
    if (index == 0)
        return 2;

    auto cumulative = 0;
    for (const auto group : beatGridGroups)
    {
        cumulative += group;
        if (index == cumulative)
            return 1;
    }
    return 0;
}

double WaveformOverview::nearestBeatTime (double seconds) const
{
    if (beatGridBpm <= 0.0)
        return seconds;

    const auto secondsPerBeat = 60.0 / beatGridBpm;
    const auto nearestBeat = std::round ((seconds - beatGridOffsetSeconds) / secondsPerBeat);
    return beatGridOffsetSeconds + nearestBeat * secondsPerBeat;
}

double WaveformOverview::snapLoopPointToBeatGrid (double seconds, bool snapDisabled) const
{
    const auto snapped = nearestBeatTime (seconds);
    if (snapDisabled || beatGridBpm <= 0.0 || snapped < 0.0)
        return seconds;
    return snapped;
}

void WaveformOverview::paintBeatGrid (juce::Graphics& g, juce::Rectangle<float> area) const
{
    const auto safeDuration = juce::jmax (thumbnail.getTotalLength(), durationSeconds, 0.001);
    if (beatGridBpm <= 0.0 || area.getWidth() <= 4.0f)
        return;

    const auto secondsPerBeat = 60.0 / beatGridBpm;
    const auto pixelsPerBeat = (float) (area.getWidth() * secondsPerBeat / safeDuration);
    if (pixelsPerBeat < 2.0f)
        return;

    // Density fallbacks: plain beats need real breathing room, accented group
    // starts a bit less, and bar lines stay visible longest.
    const auto showAccents = pixelsPerBeat >= 4.0f;
    const auto showPlainBeats = pixelsPerBeat >= 7.0f;
    const auto emphasis = beatGridDragActive ? 1.5f : 1.0f;
    // Bright foot on the strip below the waveform body keeps every beat visible
    // even where the waveform fill covers the ascending line.
    const auto footHeight = juce::jmin (7.0f, area.getHeight() * 0.12f);

    auto firstBeat = (long long) std::ceil ((0.0 - beatGridOffsetSeconds) / secondsPerBeat - 1e-6);
    auto lastBeat = (long long) std::floor ((safeDuration - beatGridOffsetSeconds) / secondsPerBeat + 1e-6);
    firstBeat = juce::jmax (firstBeat, lastBeat - 4096);

    const auto bottom = area.getBottom();
    for (auto beat = firstBeat; beat <= lastBeat; ++beat)
    {
        const auto level = beatAccentLevel (beat);
        if (level == 0 && ! showPlainBeats)
            continue;
        if (level == 1 && ! showAccents)
            continue;

        const auto x = secondsToPosition (beatGridOffsetSeconds + (double) beat * secondsPerBeat);
        if (x < area.getX() - 2.0f || x > area.getRight() + 2.0f)
            continue;

        auto lineLength = footHeight;
        auto lineAlpha = 0.55f;
        auto lineColour = juce::Colours::white;
        if (level == 1)
        {
            lineLength = area.getHeight() * 0.40f;
            lineAlpha = 0.42f;
            lineColour = Theme::accentSoft();
        }
        else if (level == 2)
        {
            lineLength = area.getHeight();
            lineAlpha = 0.46f;
        }

        g.setColour (lineColour.withAlpha (juce::jlimit (0.0f, 0.9f, lineAlpha * emphasis)));
        g.drawVerticalLine (juce::roundToInt (x), bottom - lineLength, bottom);
    }
}

bool WaveformOverview::beginBeatGridDrag (const juce::MouseEvent& event)
{
    if (! event.mods.isAltDown() || beatGridBpm <= 0.0 || thumbnail.getTotalLength() <= 0.0)
        return false;

    beatGridDragActive = true;
    beatGridDragStartOffsetSeconds = beatGridOffsetSeconds;
    beatGridDragBeatTime = nearestBeatTime (positionToSeconds (event.position.x));
    repaint();
    return true;
}

void WaveformOverview::updateBeatGridDrag (const juce::MouseEvent& event)
{
    const auto desiredSeconds = positionToSeconds (event.position.x);
    auto newOffset = beatGridDragStartOffsetSeconds + (desiredSeconds - beatGridDragBeatTime);
    newOffset = juce::jlimit (-2.0, 2.0, std::round (newOffset * 1000.0) / 1000.0);
    beatGridOffsetSeconds = newOffset;

    if (onBeatGridOffsetChanged != nullptr)
        onBeatGridOffsetChanged (newOffset);

    repaint();
}
