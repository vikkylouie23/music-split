#include "MetronomeAudioSource.h"

#include <atomic>
#include <cmath>

namespace
{
constexpr double downbeatFrequency = 2093.0;
constexpr double accentFrequency = 1568.0;
constexpr double beatFrequency = 1000.0;
constexpr double clickLengthSeconds = 0.035;
constexpr float beatGain = 0.38f;
constexpr float accentGain = 0.48f;
constexpr float downbeatGain = 0.55f;
constexpr double providerDriftToleranceSeconds = 0.015;
constexpr int maxPatternGroups = 16;
constexpr int maxPatternTotalBeats = 64;

void renderClick (juce::AudioBuffer<float>& buffer,
                  int startSample,
                  int numSamples,
                  double sampleRate,
                  double frequency,
                  float gain)
{
    auto* left = buffer.getWritePointer (0);
    auto* right = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;
    const auto totalSamples = buffer.getNumSamples();

    for (int i = 0; i < numSamples; ++i)
    {
        const auto index = startSample + i;
        if (index >= totalSamples)
            break;

        const auto t = (double) i / sampleRate;
        const auto envelope = std::exp (-t * 95.0) * (t < clickLengthSeconds ? 1.0 : 0.0);
        const auto sample = (float) (gain * envelope * std::sin (2.0 * juce::MathConstants<double>::pi * frequency * t));
        left[index] += sample;
        if (right != nullptr)
            right[index] += sample;
    }
}

int normaliseBeatGroupPattern (std::vector<int>& groups)
{
    if (groups.empty())
    {
        groups = { 4 };
        return 4;
    }

    std::vector<int> valid;
    valid.reserve (groups.size());
    auto total = 0;
    for (const auto group : groups)
    {
        const auto clamped = juce::jlimit (1, maxPatternTotalBeats, group);
        if ((int) valid.size() >= maxPatternGroups || total + clamped > maxPatternTotalBeats)
            break;
        valid.push_back (clamped);
        total += clamped;
    }

    if (valid.empty())
    {
        groups = { 4 };
        return 4;
    }

    groups = std::move (valid);
    return total;
}
}

struct MetronomeAudioSource::Impl
{
    PositionProvider positionProvider;
    std::atomic<double> tempoBpm { 120.0 };
    std::atomic<double> beatOffsetSeconds { 0.0 };
    std::atomic<double> clickVolume { 1.0 };
    std::atomic<bool> playing { false };

    juce::CriticalSection lock;
    int patternGroups[maxPatternGroups] { 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    int patternGroupCount = 1;
    int patternTotalBeats = 4;
    double sampleRate = 44100.0;
    double positionSeconds = 0.0;
    bool prepared = false;

    int accentLevelForBeat (long long beatIndex) const
    {
        auto index = beatIndex % patternTotalBeats;
        if (index < 0)
            index += patternTotalBeats;
        if (index == 0)
            return 2;

        auto cumulative = 0;
        for (int i = 0; i < patternGroupCount; ++i)
        {
            cumulative += patternGroups[i];
            if (index == cumulative)
                return 1;
        }
        return 0;
    }

    void start()
    {
        const juce::ScopedLock sl (lock);
        positionSeconds = positionProvider ? positionProvider() : 0.0;
        playing.store (true);
    }

    void stop()
    {
        playing.store (false);
    }

    void reset (double newPositionSeconds)
    {
        const juce::ScopedLock sl (lock);
        positionSeconds = newPositionSeconds;
    }

    void prepareToPlay (int, double newSampleRate)
    {
        const juce::ScopedLock sl (lock);
        sampleRate = newSampleRate;
        prepared = true;
    }

    void releaseResources()
    {
        const juce::ScopedLock sl (lock);
        prepared = false;
    }

    void getNextAudioBlock (const juce::AudioSourceChannelInfo& info)
    {
        info.clearActiveBufferRegion();
        if (! playing.load())
            return;

        const juce::ScopedLock sl (lock);
        if (! prepared || sampleRate <= 0.0)
            return;

        const auto blockDuration = (double) info.numSamples / sampleRate;
        const auto blockStart = positionSeconds;
        const auto blockEnd = positionSeconds + blockDuration;
        positionSeconds = blockEnd;

        const auto tempo = juce::jmax (20.0, tempoBpm.load());
        const auto secondsPerBeat = 60.0 / tempo;
        const auto offsetSeconds = beatOffsetSeconds.load();

        // The -1e-6 on firstBeat keeps a click that lands exactly on a block
        // boundary (notably the very first beat when playing from position 0
        // with zero offset) in the current block; the previous block already
        // excluded it via its own floor epsilon.
        const auto firstBeat = (long long) std::ceil ((blockStart - offsetSeconds - 1e-6) / secondsPerBeat);
        const auto lastBeat = (long long) std::floor ((blockEnd - offsetSeconds - 1e-6) / secondsPerBeat);

        for (auto beat = firstBeat; beat <= lastBeat; ++beat)
        {
            const auto beatTime = offsetSeconds + (double) beat * secondsPerBeat;
            const auto beatOffset = beatTime - blockStart;
            const auto startSample = juce::roundToInt (beatOffset * sampleRate);
            const auto remaining = info.numSamples - startSample;
            if (remaining <= 0)
                continue;

            const auto numSamples = juce::jmin (remaining, juce::roundToInt (clickLengthSeconds * sampleRate) + 1);
            const auto accentLevel = accentLevelForBeat (beat);
            const auto frequency = accentLevel >= 2 ? downbeatFrequency
                                 : accentLevel == 1 ? accentFrequency
                                                    : beatFrequency;
            const auto gain = (accentLevel >= 2 ? downbeatGain
                              : accentLevel == 1 ? accentGain
                                                 : beatGain)
                            * (float) clickVolume.load();
            renderClick (*info.buffer, startSample, numSamples, sampleRate, frequency, gain);
        }

        if (positionProvider)
        {
            const auto providerPosition = positionProvider();
            if (std::abs (providerPosition - positionSeconds) > providerDriftToleranceSeconds)
                positionSeconds = providerPosition;
        }
    }
};

MetronomeAudioSource::MetronomeAudioSource()
    : impl (std::make_unique<Impl>())
{
}

MetronomeAudioSource::~MetronomeAudioSource() = default;

void MetronomeAudioSource::setPositionProvider (PositionProvider provider) { impl->positionProvider = std::move (provider); }
void MetronomeAudioSource::setTempo (double bpm)                            { impl->tempoBpm.store (bpm); }
double MetronomeAudioSource::getTempo() const noexcept                      { return impl->tempoBpm.load(); }

void MetronomeAudioSource::setBeatsPerBar (int beatsPerBar)
{
    setBeatGroupPattern ({ juce::jlimit (1, maxPatternTotalBeats, beatsPerBar) });
}

void MetronomeAudioSource::setBeatGroupPattern (const std::vector<int>& groups)
{
    // Called every UI tick while playing; skip the lock+copy when unchanged.
    // All writers run on the message thread, so this unlocked compare is
    // consistent; the audio thread only reads these fields under the lock.
    if ((int) groups.size() == impl->patternGroupCount)
    {
        auto identical = true;
        for (size_t i = 0; i < groups.size(); ++i)
            if (impl->patternGroups[i] != groups[i])
            {
                identical = false;
                break;
            }
        if (identical)
            return;
    }

    auto normalised = groups;
    const auto total = normaliseBeatGroupPattern (normalised);

    const juce::ScopedLock sl (impl->lock);
    impl->patternGroupCount = (int) normalised.size();
    for (size_t i = 0; i < normalised.size(); ++i)
        impl->patternGroups[i] = normalised[i];
    impl->patternTotalBeats = total;
}

std::vector<int> MetronomeAudioSource::getBeatGroupPattern() const
{
    const juce::ScopedLock sl (impl->lock);
    return { impl->patternGroups, impl->patternGroups + impl->patternGroupCount };
}

int MetronomeAudioSource::getTotalPatternBeats() const
{
    const juce::ScopedLock sl (impl->lock);
    return impl->patternTotalBeats;
}

void MetronomeAudioSource::setBeatOffsetSeconds (double offsetSeconds)      { impl->beatOffsetSeconds.store (offsetSeconds); }
double MetronomeAudioSource::getBeatOffsetSeconds() const noexcept          { return impl->beatOffsetSeconds.load(); }
void MetronomeAudioSource::setClickVolume (double volume)                   { impl->clickVolume.store (juce::jlimit (0.0, 2.0, volume)); }
double MetronomeAudioSource::getClickVolume() const noexcept                { return impl->clickVolume.load(); }
void MetronomeAudioSource::start()                                          { impl->start(); }
void MetronomeAudioSource::stop()                                           { impl->stop(); }
bool MetronomeAudioSource::isPlaying() const noexcept                       { return impl->playing.load(); }
void MetronomeAudioSource::reset (double positionSeconds)                   { impl->reset (positionSeconds); }
void MetronomeAudioSource::prepareToPlay (int samplesPerBlockExpected, double sampleRate) { impl->prepareToPlay (samplesPerBlockExpected, sampleRate); }
void MetronomeAudioSource::releaseResources()                               { impl->releaseResources(); }
void MetronomeAudioSource::getNextAudioBlock (const juce::AudioSourceChannelInfo& info) { impl->getNextAudioBlock (info); }
