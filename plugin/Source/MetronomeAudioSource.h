#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

#include <functional>
#include <memory>
#include <vector>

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
    // Beat groups such as {3, 2, 2}: beats stay evenly spaced, the first beat of
    // each group is accented and the first beat of the whole cycle is a downbeat.
    void setBeatGroupPattern (const std::vector<int>& groups);
    std::vector<int> getBeatGroupPattern() const;
    int getTotalPatternBeats() const;
    void setBeatOffsetSeconds (double offsetSeconds);
    double getBeatOffsetSeconds() const noexcept;
    // Scales all click levels (1.0 = default loudness).
    void setClickVolume (double volume);
    double getClickVolume() const noexcept;

    void start();
    void stop();
    bool isPlaying() const noexcept;

    // Jump the internal timeline to `positionSeconds` (seek / loop / reload).
    void reset (double positionSeconds);

    void prepareToPlay (int samplesPerBlockExpected, double sampleRate) override;
    void releaseResources() override;
    void getNextAudioBlock (const juce::AudioSourceChannelInfo& info) override;

private:
    friend class PracticePlaybackSource;
    void mixClick (const juce::AudioSourceChannelInfo&, double position, double rate, bool countIn);
    struct Impl;
    std::unique_ptr<Impl> impl;
};

// One clock in source seconds for audio, clicks, count-in and the UI playheads.
// The song source may read ahead, so its file cursor cannot serve as that clock.
class PracticePlaybackSource final : public juce::AudioSource
{
public:
    PracticePlaybackSource (juce::AudioSource& source, MetronomeAudioSource& metronome)
        : song (source), click (metronome) {}

    void prepareToPlay (int blockSize, double sampleRate) override;
    void releaseResources() override;
    void getNextAudioBlock (const juce::AudioSourceChannelInfo&) override;

    void start (double lengthSeconds, double countInSeconds);
    void stop();
    void setPosition (double seconds);
    void setRate (double speed);
    void setLoop (double startSeconds, double endSeconds);
    bool isRunning() const;
    bool isCountingIn() const;
    double getPosition() const;

    // Serialize transport and source changes with rendering a complete block.
    const juce::CriticalSection& getLock() const { return lock; }
    std::function<void(double)> onSeek;

private:
    juce::AudioSource& song;
    MetronomeAudioSource& click;
    juce::CriticalSection lock;
    double sampleRate = 0.0, rate = 1.0, position = 0.0, length = 0.0;
    double loopStart = 0.0, loopEnd = 0.0;
    double countPosition = 0.0, countLength = 0.0;
    bool running = false;
};
