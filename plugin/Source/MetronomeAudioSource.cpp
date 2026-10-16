#include "MetronomeAudioSource.h"

#include <atomic>
#include <cmath>

namespace
{
constexpr double accentFrequency = 1568.0;
constexpr double beatFrequency = 1000.0;
constexpr double clickLengthSeconds = 0.035;
constexpr float beatGain = 0.38f;
constexpr float accentGain = 0.48f;
constexpr double providerDriftToleranceSeconds = 0.015;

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
}

struct MetronomeAudioSource::Impl
{
    PositionProvider positionProvider;
    std::atomic<double> tempoBpm { 120.0 };
    std::atomic<double> beatOffsetSeconds { 0.0 };
    std::atomic<int> beatsPerBar { 4 };
    std::atomic<bool> playing { false };

    juce::CriticalSection lock;
    double sampleRate = 44100.0;
    double positionSeconds = 0.0;
    bool prepared = false;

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

        const auto firstBeat = std::ceil ((blockStart - offsetSeconds + 1e-6) / secondsPerBeat);
        const auto lastBeat = std::floor ((blockEnd - offsetSeconds - 1e-6) / secondsPerBeat);

        for (auto beat = firstBeat; beat <= lastBeat; beat += 1.0)
        {
            const auto beatTime = offsetSeconds + beat * secondsPerBeat;
            const auto beatOffset = beatTime - blockStart;
            const auto startSample = juce::roundToInt (beatOffset * sampleRate);
            const auto remaining = info.numSamples - startSample;
            if (remaining <= 0)
                continue;

            const auto numSamples = juce::jmin (remaining, juce::roundToInt (clickLengthSeconds * sampleRate) + 1);
            const auto accent = (std::fmod (beat, (double) juce::jmax (1, beatsPerBar.load())) < 1e-6);
            renderClick (*info.buffer, startSample, numSamples, sampleRate,
                         accent ? accentFrequency : beatFrequency,
                         accent ? accentGain : beatGain);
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
void MetronomeAudioSource::setBeatsPerBar (int beatsPerBar)                 { impl->beatsPerBar.store (juce::jlimit (1, 16, beatsPerBar)); }
void MetronomeAudioSource::setBeatOffsetSeconds (double offsetSeconds)      { impl->beatOffsetSeconds.store (offsetSeconds); }
double MetronomeAudioSource::getBeatOffsetSeconds() const noexcept          { return impl->beatOffsetSeconds.load(); }
void MetronomeAudioSource::start()                                          { impl->start(); }
void MetronomeAudioSource::stop()                                           { impl->stop(); }
bool MetronomeAudioSource::isPlaying() const noexcept                       { return impl->playing.load(); }
void MetronomeAudioSource::reset (double positionSeconds)                   { impl->reset (positionSeconds); }
void MetronomeAudioSource::prepareToPlay (int samplesPerBlockExpected, double sampleRate) { impl->prepareToPlay (samplesPerBlockExpected, sampleRate); }
void MetronomeAudioSource::releaseResources()                               { impl->releaseResources(); }
void MetronomeAudioSource::getNextAudioBlock (const juce::AudioSourceChannelInfo& info) { impl->getNextAudioBlock (info); }
