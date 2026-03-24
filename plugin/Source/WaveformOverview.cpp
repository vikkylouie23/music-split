#include "WaveformOverview.h"
#include "Theme.h"

#include <cmath>
#include <vector>

WaveformOverview::WaveformOverview()
    : thumbnailCache (8), thumbnail (1024, formatManager, thumbnailCache)
{
    formatManager.registerBasicFormats();
    thumbnail.addChangeListener (this);
    setOpaque (true);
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
    const auto waveformArea = showContainerChrome ? bounds.reduced (18.0f, 24.0f)
                                                  : bounds.reduced (8.0f, 10.0f);

    g.setColour (Theme::panel().darker (0.08f));
    g.fillRect (bounds);

    if (showContainerChrome)
        Theme::drawRecessedPanel (g, bounds, 14.0f);
    else
    {
        g.setColour (Theme::panel().darker (0.10f));
        g.fillRect (bounds);
    }

    if (thumbnail.getTotalLength() > 0.0)
    {
        auto clipScope = juce::Graphics::ScopedSaveState (g);
        g.reduceClipRegion (waveformArea.toNearestInt());

        if (loopEndSeconds > loopStartSeconds)
        {
            const auto loopX = secondsToPosition (loopStartSeconds);
            const auto loopWidth = juce::jmax (2.0f, secondsToPosition (loopEndSeconds) - loopX);
            g.setColour (Theme::accent().withAlpha (0.10f));
            g.fillRoundedRectangle (juce::Rectangle<float> (loopX, waveformArea.getY(), loopWidth, waveformArea.getHeight()), 8.0f);
        }

        auto waveformPath = createWaveformPath (waveformArea);
        juce::ColourGradient waveformGradient (waveformColour.withAlpha (waveformFillAlpha),
                                               waveformArea.getCentreX(), waveformArea.getY(),
                                               juce::Colours::transparentBlack,
                                               waveformArea.getCentreX(), waveformArea.getBottom(), false);
        waveformGradient.addColour (0.55, waveformColour.withAlpha (waveformFillAlpha * 0.12f));
        waveformGradient.addColour (1.0, juce::Colours::transparentBlack);
        g.setGradientFill (waveformGradient);
        g.fillPath (waveformPath);

        g.setColour (waveformColour.withAlpha (waveformStrokeAlpha));
        g.strokePath (waveformPath, juce::PathStrokeType (1.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        if (loopEndSeconds > loopStartSeconds)
        {
            const auto startX = secondsToPosition (loopStartSeconds);
            const auto endX = secondsToPosition (loopEndSeconds);
            g.setColour (Theme::accentSoft().withAlpha (0.90f));
            g.fillRect (juce::Rectangle<float> (startX - 1.0f, waveformArea.getY(), 2.0f, waveformArea.getHeight()));
            g.fillRect (juce::Rectangle<float> (endX - 1.0f, waveformArea.getY(), 2.0f, waveformArea.getHeight()));
        }

        const auto safeDuration = juce::jmax (thumbnail.getTotalLength(), durationSeconds, 0.001);
        const auto normalized = juce::jlimit (0.0, 1.0, playheadSeconds / safeDuration);
        const auto playheadX = waveformArea.getX() + waveformArea.getWidth() * (float) normalized;
        juce::Path playheadPath;
        playheadPath.addRectangle (playheadX - 1.0f, waveformArea.getY(), 2.0f, waveformArea.getHeight());
        if (playheadGlowEnabled)
            juce::DropShadow (juce::Colours::white.withAlpha (0.30f), 8, {}).drawForPath (g, playheadPath);
        g.setColour (juce::Colours::white.withAlpha (0.96f));
        g.fillRect (juce::Rectangle<float> (playheadX - 1.0f, waveformArea.getY(), 2.0f, waveformArea.getHeight()));
        g.fillEllipse (playheadX - 4.0f, waveformArea.getY() - 6.0f, 8.0f, 8.0f);
    }
    else
    {
        g.setColour (Theme::textMuted());
        g.setFont (Theme::bodyFont (15.0f));
        g.drawFittedText ("Drop an audio file here or choose one to render the original waveform.",
                          getLocalBounds().reduced (36), juce::Justification::centred, 3);
    }

    if (dragActive)
    {
        g.setColour (Theme::accent().withAlpha (0.28f));
        g.fillRoundedRectangle (bounds, 14.0f);
        g.setColour (Theme::accentSoft());
        g.drawRoundedRectangle (bounds.reduced (3.0f), 12.0f, 2.0f);
    }
    else if (showContainerChrome)
    {
        g.setColour (Theme::accent().withAlpha (0.14f));
        g.drawRoundedRectangle (bounds.reduced (1.0f), 14.0f, 1.5f);
    }
}

void WaveformOverview::mouseDown (const juce::MouseEvent& event)
{
    mouseDownX = event.position.x;
    selectionAnchorX = event.position.x;
    isSelectingRegion = false;
}

void WaveformOverview::mouseDrag (const juce::MouseEvent& event)
{
    if (thumbnail.getTotalLength() <= 0.0)
        return;

    if (! isSelectingRegion && std::abs (event.position.x - mouseDownX) > 6.0f)
        isSelectingRegion = true;

    if (! isSelectingRegion)
        return;

    const auto start = positionToSeconds (selectionAnchorX);
    const auto end = positionToSeconds (event.position.x);
    loopStartSeconds = juce::jmin (start, end);
    loopEndSeconds = juce::jmax (start, end);

    if (onLoopRegionChanged != nullptr)
        onLoopRegionChanged (loopStartSeconds, loopEndSeconds);

    repaint();
}

void WaveformOverview::mouseUp (const juce::MouseEvent& event)
{
    if (thumbnail.getTotalLength() <= 0.0)
        return;

    if (! isSelectingRegion)
    {
        if (onSeekRequested != nullptr)
            onSeekRequested (positionToSeconds (event.position.x));
        return;
    }

    const auto start = positionToSeconds (selectionAnchorX);
    const auto end = positionToSeconds (event.position.x);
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
    const auto oldSeconds = playheadSeconds;
    const auto oldDuration = durationSeconds;
    playheadSeconds = juce::jmax (0.0, seconds);
    durationSeconds = juce::jmax (newDurationSeconds, thumbnail.getTotalLength());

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
    loopStartSeconds = juce::jmax (0.0, juce::jmin (startSeconds, endSeconds));
    loopEndSeconds = juce::jmax (loopStartSeconds, juce::jmax (startSeconds, endSeconds));
    repaint();
}

void WaveformOverview::clearLoopRegion()
{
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

double WaveformOverview::positionToSeconds (float mouseX) const
{
    const auto waveformArea = showContainerChrome ? getLocalBounds().toFloat().reduced (18.0f, 24.0f)
                                                  : getLocalBounds().toFloat().reduced (8.0f, 10.0f);
    const auto normalized = juce::jlimit (0.0f, 1.0f, (mouseX - waveformArea.getX()) / waveformArea.getWidth());
    return thumbnail.getTotalLength() * (double) normalized;
}

float WaveformOverview::secondsToPosition (double seconds) const
{
    const auto waveformArea = showContainerChrome ? getLocalBounds().toFloat().reduced (18.0f, 24.0f)
                                                  : getLocalBounds().toFloat().reduced (8.0f, 10.0f);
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
    const auto waveformArea = showContainerChrome ? getLocalBounds().toFloat().reduced (18.0f, 24.0f)
                                                  : getLocalBounds().toFloat().reduced (8.0f, 10.0f);
    const auto safeDuration = juce::jmax (thumbnail.getTotalLength(), duration, 0.001);
    const auto normalized = juce::jlimit (0.0, 1.0, seconds / safeDuration);
    const auto x = waveformArea.getX() + waveformArea.getWidth() * (float) normalized;
    return juce::Rectangle<int> ((int) std::floor (x - 10.0f),
                                 (int) std::floor (waveformArea.getY() - 10.0f),
                                 20,
                                 (int) std::ceil (waveformArea.getHeight() + 20.0f));
}
