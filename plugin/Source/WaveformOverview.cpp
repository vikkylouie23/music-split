#include "WaveformOverview.h"
#include "Theme.h"

WaveformOverview::WaveformOverview()
    : thumbnailCache (8), thumbnail (1024, formatManager, thumbnailCache)
{
    formatManager.registerBasicFormats();
    thumbnail.addChangeListener (this);
}

WaveformOverview::~WaveformOverview()
{
    thumbnail.removeChangeListener (this);
}

void WaveformOverview::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    juce::ColourGradient background (Theme::panelAlt().brighter (0.06f), bounds.getTopLeft(),
                                     Theme::panel().darker (0.15f), bounds.getBottomRight(), false);
    g.setGradientFill (background);
    g.fillRoundedRectangle (bounds, 14.0f);

    g.setColour (Theme::panel().darker (0.45f));
    g.fillRoundedRectangle (bounds.reduced (12.0f, 18.0f), 8.0f);

    const auto waveformArea = bounds.reduced (18.0f, 24.0f);

    if (thumbnail.getTotalLength() > 0.0)
    {
        if (loopEndSeconds > loopStartSeconds)
        {
            const auto loopX = secondsToPosition (loopStartSeconds);
            const auto loopWidth = juce::jmax (2.0f, secondsToPosition (loopEndSeconds) - loopX);
            g.setColour (Theme::accent().withAlpha (0.10f));
            g.fillRoundedRectangle (juce::Rectangle<float> (loopX, waveformArea.getY(), loopWidth, waveformArea.getHeight()), 8.0f);
        }

        g.setColour (Theme::accent().withAlpha (0.24f));
        thumbnail.drawChannels (g, waveformArea.toNearestInt(), 0.0, thumbnail.getTotalLength(), 1.0f);

        if (loopEndSeconds > loopStartSeconds)
        {
            const auto startX = secondsToPosition (loopStartSeconds);
            const auto endX = secondsToPosition (loopEndSeconds);
            g.setColour (Theme::accentSoft().withAlpha (0.90f));
            g.fillRect (juce::Rectangle<float> (startX - 1.0f, waveformArea.getY(), 2.0f, waveformArea.getHeight()));
            g.fillRect (juce::Rectangle<float> (endX - 1.0f, waveformArea.getY(), 2.0f, waveformArea.getHeight()));
        }

        g.setColour (Theme::accentSoft().withAlpha (0.95f));
        const auto safeDuration = juce::jmax (thumbnail.getTotalLength(), durationSeconds, 0.001);
        const auto normalized = juce::jlimit (0.0, 1.0, playheadSeconds / safeDuration);
        const auto playheadX = waveformArea.getX() + waveformArea.getWidth() * (float) normalized;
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
    else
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

    repaint();
}

void WaveformOverview::clear()
{
    currentFile = juce::File();
    playheadSeconds = 0.0;
    durationSeconds = 0.0;
    thumbnail.clear();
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
    playheadSeconds = juce::jmax (0.0, seconds);
    durationSeconds = juce::jmax (newDurationSeconds, thumbnail.getTotalLength());
    repaint();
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

void WaveformOverview::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (thumbnail.getTotalLength() > 0.0)
        durationSeconds = thumbnail.getTotalLength();
    repaint();
}

double WaveformOverview::positionToSeconds (float mouseX) const
{
    const auto waveformArea = getLocalBounds().toFloat().reduced (18.0f, 24.0f);
    const auto normalized = juce::jlimit (0.0f, 1.0f, (mouseX - waveformArea.getX()) / waveformArea.getWidth());
    return thumbnail.getTotalLength() * (double) normalized;
}

float WaveformOverview::secondsToPosition (double seconds) const
{
    const auto waveformArea = getLocalBounds().toFloat().reduced (18.0f, 24.0f);
    const auto safeDuration = juce::jmax (thumbnail.getTotalLength(), durationSeconds, 0.001);
    const auto normalized = juce::jlimit (0.0, 1.0, seconds / safeDuration);
    return waveformArea.getX() + waveformArea.getWidth() * (float) normalized;
}
