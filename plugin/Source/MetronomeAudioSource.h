#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

#include <functional>
#include <memory>

class MetronomeAudioSource final : public juce::AudioSource
{
public:
    using PositionProvider = std::function<double()>;

    MetronomeAudioSource();
    ~MetronomeAudioSource() override;

    void setPositionProvider (PositionProvider provider);
    void setTempo (double bpm);
    double getTempo() const noexcept;
    void setBeatsPerBar (int beatsPerBar);
    void setBeatOffsetSeconds (double offsetSeconds);
    double getBeatOffsetSeconds() const noexcept;

    void start();
    void stop();
    bool isPlaying() const noexcept;

    // Jump the internal timeline to `positionSeconds` (seek / loop / reload).
    void reset (double positionSeconds);

    void prepareToPlay (int samplesPerBlockExpected, double sampleRate) override;
    void releaseResources() override;
    void getNextAudioBlock (const juce::AudioSourceChannelInfo& info) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
