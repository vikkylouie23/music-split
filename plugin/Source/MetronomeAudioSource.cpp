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
constexpr int maxPatternGroups = 16;
constexpr int maxPatternTotalBeats = 64;

void renderClick (juce::AudioBuffer<float>& buffer,
                  int startSample,
                  int firstFrame,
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

        const auto t = (double) (i + firstFrame) / sampleRate;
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
    double previousProviderPosition = 0.0;
    double previousBlockDuration = 0.0;
    double providerRate = 1.0;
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
        previousBlockDuration = 0.0;
    }

    void prepareToPlay (int, double newSampleRate)
    {
        const juce::ScopedLock sl (lock);
        sampleRate = newSampleRate;
        previousBlockDuration = 0.0;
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
        const juce::ScopedLock sl (lock);
        if (playing.load() && prepared && sampleRate > 0.0)
        {
            const auto duration = (double) info.numSamples / sampleRate;
            if (positionProvider)
            {
                // Standalone callers provide source seconds at the beginning
                // of each block. Measure the previous block's slope, ignoring
                // discontinuities such as seeking or wrapping a loop.
                positionSeconds = positionProvider();
                if (previousBlockDuration > 0.0)
                {
                    const auto slope = (positionSeconds - previousProviderPosition) / previousBlockDuration;
                    if (slope >= 0.1 && slope <= 2.0)
                        providerRate = slope;
                }
                previousProviderPosition = positionSeconds;
                previousBlockDuration = duration;
            }
            mixClick (info, positionSeconds, providerRate, false);
            positionSeconds += duration * providerRate;
        }
    }

    void mixClick (const juce::AudioSourceChannelInfo& info, double blockStart, double rate, bool countIn)
    {
        const juce::ScopedLock sl (lock);
        if (! prepared || sampleRate <= 0.0 || (! countIn && ! playing.load()))
            return;

        const auto secondsPerBeat = 60.0 / juce::jmax (20.0, tempoBpm.load());
        const auto offsetSeconds = countIn ? 0.0 : beatOffsetSeconds.load();
        const auto blockEnd = blockStart + info.numSamples * rate / sampleRate;
        // Include tails from the previous block. The click's duration and pitch
        // stay fixed in output seconds even when the practice tempo is slowed.
        const auto firstBeat = (long long) std::floor ((blockStart - offsetSeconds - clickLengthSeconds * rate) / secondsPerBeat);
        const auto lastBeat = (long long) std::ceil ((blockEnd - offsetSeconds) / secondsPerBeat);
        const auto clickFrames = juce::roundToInt (clickLengthSeconds * sampleRate);

        for (auto beat = firstBeat; beat <= lastBeat; ++beat)
        {
            const auto beatTime = offsetSeconds + (double) beat * secondsPerBeat;
            const auto onset = juce::roundToInt ((beatTime - blockStart) * sampleRate / rate);
            const auto startSample = juce::jmax (0, onset);
            const auto numSamples = juce::jmin (info.numSamples, onset + clickFrames) - startSample;
            if (numSamples <= 0)
                continue;

            const auto accentLevel = accentLevelForBeat (beat);
            const auto frequency = accentLevel >= 2 ? downbeatFrequency
                                 : accentLevel == 1 ? accentFrequency
                                                    : beatFrequency;
            const auto gain = (accentLevel >= 2 ? downbeatGain
                              : accentLevel == 1 ? accentGain
                                                 : beatGain)
                            * (float) clickVolume.load();
            renderClick (*info.buffer, info.startSample + startSample, startSample - onset, numSamples, sampleRate, frequency, gain);
        }
    }
};

MetronomeAudioSource::MetronomeAudioSource()
    : impl (std::make_unique<Impl>())
{
}

MetronomeAudioSource::~MetronomeAudioSource() = default;

void MetronomeAudioSource::setPositionProvider (PositionProvider provider)
{
    const juce::ScopedLock sl (impl->lock);
    impl->positionProvider = std::move (provider);
    impl->previousBlockDuration = 0.0;
    impl->providerRate = 1.0;
}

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

void MetronomeAudioSource::mixClick (const juce::AudioSourceChannelInfo& info, double position, double rate, bool countIn)
{
    impl->mixClick (info, position, rate, countIn);
}

void PracticePlaybackSource::prepareToPlay (int blockSize, double newSampleRate)
{
    const juce::ScopedLock sl (lock);
    sampleRate = newSampleRate;
    song.prepareToPlay (blockSize, sampleRate);
    click.prepareToPlay (blockSize, sampleRate);
    if (running && onSeek)
        onSeek (position);
}

void PracticePlaybackSource::releaseResources()
{
    const juce::ScopedLock sl (lock);
    sampleRate = 0.0;
    song.releaseResources();
    click.releaseResources();
}

void PracticePlaybackSource::start (double lengthSeconds, double countInSeconds)
{
    const juce::ScopedLock sl (lock);
    length = lengthSeconds;
    countPosition = 0.0;
    countLength = countInSeconds;
    running = length > 0.0;
}

void PracticePlaybackSource::stop()
{
    const juce::ScopedLock sl (lock);
    running = false;
}

void PracticePlaybackSource::setPosition (double seconds)
{
    const juce::ScopedLock sl (lock);
    position = seconds;
    if (onSeek)
        onSeek (position);
}

void PracticePlaybackSource::setRate (double speed)
{
    const juce::ScopedLock sl (lock);
    rate = juce::jlimit (0.35, 1.0, speed);
}

void PracticePlaybackSource::setLoop (double startSeconds, double endSeconds)
{
    const juce::ScopedLock sl (lock);
    loopStart = startSeconds;
    loopEnd = endSeconds;
}

bool PracticePlaybackSource::isRunning() const    { const juce::ScopedLock sl (lock); return running; }
bool PracticePlaybackSource::isCountingIn() const { const juce::ScopedLock sl (lock); return running && countPosition < countLength; }
double PracticePlaybackSource::getPosition() const { const juce::ScopedLock sl (lock); return position; }

void PracticePlaybackSource::getNextAudioBlock (const juce::AudioSourceChannelInfo& info)
{
    info.clearActiveBufferRegion();
    const juce::ScopedLock sl (lock);
    if (sampleRate <= 0.0)
        return;

    int written = 0;
    while (running && written < info.numSamples)
    {
        const auto counting = countPosition < countLength;
        const auto looping = loopStart >= 0.0 && loopEnd <= length && loopEnd - loopStart >= 0.01;
        auto& cursor = counting ? countPosition : position;
        const auto end = counting ? countLength : (looping ? loopEnd : length);
        const auto remaining = std::llround ((end - cursor) * sampleRate / rate);
        const auto frames = (int) juce::jmin<long long> (info.numSamples - written, remaining);
        if (frames > 0)
        {
            const juce::AudioSourceChannelInfo block (info.buffer, info.startSample + written, frames);
            if (! counting)
                song.getNextAudioBlock (block);
            click.mixClick (block, cursor, rate, counting);
            cursor += frames * rate / sampleRate;
            written += frames;
        }

        if (frames >= remaining)
        {
            cursor = end;
            if (counting)
                continue;
            if (looping)
                setPosition (loopStart);
            else
                running = false;
        }
    }
}
