#pragma once

#include <functional>
#include <optional>

#include <juce_audio_utils/juce_audio_utils.h>

class WaveformOverview final : public juce::Component,
                               private juce::ChangeListener
{
public:
    WaveformOverview();
    ~WaveformOverview() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    void focusGained (FocusChangeType) override;
    void focusLost (FocusChangeType) override;

    void setFile (const juce::File& file);
    void clear();
    void setDragActive (bool shouldHighlight);
    void setPlayheadSeconds (double seconds, double durationSeconds);
    void setLoopRegion (double startSeconds, double endSeconds);
    void clearLoopRegion();
    void setWaveformAppearance (juce::Colour colour, float fillAlpha, float strokeAlpha = 0.8f);
    void setShowContainerChrome (bool shouldShow);
    void setShowOutline (bool shouldShow);
    void setPlayheadGlowEnabled (bool shouldEnable);

    std::function<void(double)> onSeekRequested;
    std::function<void(double, double)> onLoopRegionChanged;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    juce::Rectangle<float> getWaveformArea() const;
    double positionToSeconds (float mouseX) const;
    float secondsToPosition (double seconds) const;
    juce::Path createWaveformPath (juce::Rectangle<float> area) const;
    void invalidateWaveformCache();
    juce::Rectangle<int> createPlayheadRepaintBounds (double seconds, double duration) const;
    void seekToSeconds (double seconds);
    void publishKeyboardLoopRegion (double startSeconds, double endSeconds);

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
    bool showContainerChrome = true;
    bool showOutline = true;
    bool playheadGlowEnabled = true;
    float mouseDownX = 0.0f;
    float selectionAnchorX = 0.0f;
    juce::Colour waveformColour = juce::Colour::fromString ("ff00E5FF");
    float waveformFillAlpha = 0.82f;
    float waveformStrokeAlpha = 0.92f;
    int waveformRevision = 0;
    mutable int cachedWaveformRevision = -1;
    mutable juce::Rectangle<float> cachedWaveformArea;
    mutable double cachedWaveformDuration = -1.0;
    mutable int cachedWaveformChannels = -1;
    mutable juce::Path cachedWaveformPath;
    std::optional<double> keyboardLoopAnchorSeconds;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WaveformOverview)
};
