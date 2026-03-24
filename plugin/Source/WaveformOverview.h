#pragma once

#include <functional>

#include <juce_audio_utils/juce_audio_utils.h>

class WaveformOverview final : public juce::Component,
                               private juce::ChangeListener
{
public:
    WaveformOverview();
    ~WaveformOverview() override;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    void setFile (const juce::File& file);
    void clear();
    void setDragActive (bool shouldHighlight);
    void setPlayheadSeconds (double seconds, double durationSeconds);
    void setLoopRegion (double startSeconds, double endSeconds);
    void clearLoopRegion();

    std::function<void(double)> onSeekRequested;
    std::function<void(double, double)> onLoopRegionChanged;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    double positionToSeconds (float mouseX) const;
    float secondsToPosition (double seconds) const;

    juce::AudioFormatManager formatManager;
    juce::AudioThumbnailCache thumbnailCache;
    juce::AudioThumbnail thumbnail;
    juce::File currentFile;
    double playheadSeconds = 0.0;
    double durationSeconds = 0.0;
    double loopStartSeconds = 0.0;
    double loopEndSeconds = 0.0;
    bool dragActive = false;
    bool isSelectingRegion = false;
    float mouseDownX = 0.0f;
    float selectionAnchorX = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WaveformOverview)
};
