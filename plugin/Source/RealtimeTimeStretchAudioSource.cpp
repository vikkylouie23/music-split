#include "RealtimeTimeStretchAudioSource.h"

#include <SoundTouch.h>

#include <atomic>
#include <cmath>
#include <vector>

namespace
{
constexpr int maxRealtimeFeedIterations = 12;
constexpr float silenceThreshold = 1.0e-6f;

struct StretchTuning
{
    int sequenceMs;
    int seekWindowMs;
    int overlapMs;
    int aaFilterLength;
};

StretchTuning getStretchTuningForRate (double rate)
{
    if (rate <= 0.30)
        return { 128, 18, 18, 64 };

    if (rate <= 0.55)
        return { 122, 16, 18, 64 };

    if (rate <= 0.80)
        return { 88, 16, 12, 48 };

    if (rate <= 0.90)
        return { 64, 14, 10, 40 };

    return { 0, 0, 8, 32 };
}
}

struct RealtimeTimeStretchAudioSource::Impl
{
    explicit Impl (juce::AudioSource& preview, juce::AudioSource& stems)
        : previewSource (preview),
          stemsSource (stems)
    {
        currentInputSource.store (&previewSource);
    }

    ~Impl()
    {
        releaseResources();
    }

    void setInputSource (juce::AudioSource* newSource)
    {
        const juce::ScopedLock sl (stateLock);
        if (prepared && currentSampleRate > 0.0 && currentBlockSize > 0 && newSource != nullptr)
            newSource->prepareToPlay (currentBlockSize, currentSampleRate);

        currentInputSource.store (newSource);
        reset();
    }

    juce::AudioSource* getInputSource() const noexcept
    {
        return currentInputSource.load();
    }

    void setRate (double newRate)
    {
        targetRate.store (juce::jlimit (0.35, 1.0, newRate));

        const juce::ScopedLock sl (stateLock);
        if (prepared)
        {
            applySoundTouchSettings();
        }
        reset();
    }

    double getRate() const noexcept
    {
        return targetRate.load();
    }

    void setPitchSemiTones (int semiTones)
    {
        targetPitchSemiTones.store (juce::jlimit (-12, 12, semiTones));

        const juce::ScopedLock sl (stateLock);
        if (prepared)
        {
            applySoundTouchSettings();
        }
        reset();
    }

    int getPitchSemiTones() const noexcept
    {
        return targetPitchSemiTones.load();
    }

    void reset()
    {
        const juce::ScopedLock sl (stateLock);
        if (! prepared)
            return;

        soundTouch.clear();
        applySoundTouchSettings();
    }

    bool isAvailable() const noexcept
    {
        const juce::ScopedLock sl (stateLock);
        return prepared;
    }

    juce::String getLastError() const
    {
        const juce::ScopedLock sl (stateLock);
        return lastError;
    }

    void prepareToPlay (int samplesPerBlockExpected, double sampleRate)
    {
        const juce::ScopedLock sl (stateLock);
        currentSampleRate = sampleRate;
        currentBlockSize = juce::jmax (32, samplesPerBlockExpected);
        if (auto* source = currentInputSource.load())
            source->prepareToPlay (currentBlockSize, currentSampleRate);
        processingBuffer.setSize (2, currentBlockSize * 8, false, false, true);
        interleavedInput.resize ((size_t) processingBuffer.getNumSamples() * 2u);
        interleavedOutput.resize ((size_t) processingBuffer.getNumSamples() * 2u);

        try
        {
            soundTouch.clear();
            soundTouch.setChannels (2);
            soundTouch.setSampleRate ((uint) juce::roundToInt (sampleRate));
            applySoundTouchSettings();
            prepared = true;
            lastError.clear();
        }
        catch (const std::exception& e)
        {
            prepared = false;
            lastError = e.what();
        }
    }

    void releaseResources()
    {
        const juce::ScopedLock sl (stateLock);
        if (auto* source = currentInputSource.load())
            source->releaseResources();
        soundTouch.clear();
        processingBuffer.setSize (0, 0);
        interleavedInput.clear();
        interleavedOutput.clear();
        currentSampleRate = 0.0;
        currentBlockSize = 0;
        prepared = false;
    }

    void getNextAudioBlock (const juce::AudioSourceChannelInfo& info)
    {
        info.clearActiveBufferRegion();

        auto* source = currentInputSource.load();
        if (source == nullptr)
            return;

        const auto rate = targetRate.load();
        const auto semiTones = targetPitchSemiTones.load();
        if (std::abs (rate - 1.0) < 0.0001 && semiTones == 0)
        {
            source->getNextAudioBlock (info);
            return;
        }

        const juce::ScopedLock sl (stateLock);
        if (! prepared)
        {
            source->getNextAudioBlock (info);
            return;
        }

        auto outputFramesWritten = 0;

        try
        {
            for (int iteration = 0; iteration < maxRealtimeFeedIterations && outputFramesWritten < info.numSamples; ++iteration)
            {
                const auto availableFrames = (int) soundTouch.numSamples();
                if (availableFrames > 0)
                {
                    const auto framesToPull = juce::jmin (availableFrames, info.numSamples - outputFramesWritten);
                    ensureInterleavedOutputCapacity (framesToPull);
                    const auto receivedFrames = (int) soundTouch.receiveSamples (interleavedOutput.data(), (uint) framesToPull);

                    if (receivedFrames <= 0)
                        continue;

                    deinterleaveToOutput (info, outputFramesWritten, receivedFrames);
                    outputFramesWritten += receivedFrames;
                    continue;
                }

                const auto remainingFrames = info.numSamples - outputFramesWritten;
                const auto requestedInputFrames = juce::jlimit (currentBlockSize,
                                                                currentBlockSize * 8,
                                                                (int) std::ceil ((remainingFrames + currentBlockSize) / rate));

                ensureProcessingCapacity (requestedInputFrames);
                processingBuffer.clear();

                juce::AudioSourceChannelInfo processingInfo (&processingBuffer, 0, requestedInputFrames);
                source->getNextAudioBlock (processingInfo);

                const auto silentInput = processingBuffer.getMagnitude (0, requestedInputFrames) <= silenceThreshold
                                      && processingBuffer.getMagnitude (1, requestedInputFrames) <= silenceThreshold;

                interleaveInput (requestedInputFrames);
                soundTouch.putSamples (interleavedInput.data(), (uint) requestedInputFrames);

                if (silentInput && soundTouch.numSamples() == 0)
                    break;
            }
        }
        catch (const std::exception& e)
        {
            lastError = e.what();
            source->getNextAudioBlock (info);
        }
    }

    void ensureProcessingCapacity (int frames)
    {
        if (processingBuffer.getNumSamples() >= frames)
            return;

        processingBuffer.setSize (2, frames, false, false, true);
        interleavedInput.resize ((size_t) frames * 2u);
        interleavedOutput.resize ((size_t) frames * 2u);
    }

    void ensureInterleavedOutputCapacity (int frames)
    {
        const auto needed = (size_t) frames * 2u;
        if (interleavedOutput.size() < needed)
            interleavedOutput.resize (needed);
    }

    void interleaveInput (int frames)
    {
        const auto* left = processingBuffer.getReadPointer (0);
        const auto* right = processingBuffer.getReadPointer (1);

        for (int frame = 0; frame < frames; ++frame)
        {
            const auto index = (size_t) frame * 2u;
            interleavedInput[index] = left[frame];
            interleavedInput[index + 1u] = right[frame];
        }
    }

    void deinterleaveToOutput (const juce::AudioSourceChannelInfo& info, int startFrame, int frames)
    {
        auto* left = info.buffer->getWritePointer (0, info.startSample + startFrame);
        auto* right = info.buffer->getNumChannels() > 1
                        ? info.buffer->getWritePointer (1, info.startSample + startFrame)
                        : nullptr;

        for (int frame = 0; frame < frames; ++frame)
        {
            const auto index = (size_t) frame * 2u;
            left[frame] = interleavedOutput[index];
            if (right != nullptr)
                right[frame] = interleavedOutput[index + 1u];
        }
    }

    void applySoundTouchSettings()
    {
        const auto rate = targetRate.load();
        const auto semiTones = targetPitchSemiTones.load();
        const auto tuning = getStretchTuningForRate (rate);

        soundTouch.setTempo (rate);
        soundTouch.setPitchSemiTones (semiTones);
        soundTouch.setSetting (SETTING_USE_QUICKSEEK, 0);
        soundTouch.setSetting (SETTING_USE_AA_FILTER, 1);
        soundTouch.setSetting (SETTING_AA_FILTER_LENGTH, tuning.aaFilterLength);
        soundTouch.setSetting (SETTING_OVERLAP_MS, tuning.overlapMs);

        if (tuning.sequenceMs > 0)
            soundTouch.setSetting (SETTING_SEQUENCE_MS, tuning.sequenceMs);
        else
            soundTouch.setSetting (SETTING_SEQUENCE_MS, 0);

        if (tuning.seekWindowMs > 0)
            soundTouch.setSetting (SETTING_SEEKWINDOW_MS, tuning.seekWindowMs);
        else
            soundTouch.setSetting (SETTING_SEEKWINDOW_MS, 0);
    }

    juce::AudioSource& previewSource;
    juce::AudioSource& stemsSource;
    std::atomic<juce::AudioSource*> currentInputSource { nullptr };
    std::atomic<double> targetRate { 1.0 };
    std::atomic<int> targetPitchSemiTones { 0 };
    juce::CriticalSection stateLock;
    soundtouch::SoundTouch soundTouch;
    juce::AudioBuffer<float> processingBuffer;
    std::vector<float> interleavedInput;
    std::vector<float> interleavedOutput;
    juce::String lastError;
    double currentSampleRate = 0.0;
    int currentBlockSize = 0;
    bool prepared = false;
};

RealtimeTimeStretchAudioSource::RealtimeTimeStretchAudioSource (juce::AudioSource& previewSource,
                                                                juce::AudioSource& stemsSource)
    : impl (std::make_unique<Impl> (previewSource, stemsSource))
{
}

RealtimeTimeStretchAudioSource::~RealtimeTimeStretchAudioSource() = default;

void RealtimeTimeStretchAudioSource::setInputSource (juce::AudioSource* newSource)     { impl->setInputSource (newSource); }
juce::AudioSource* RealtimeTimeStretchAudioSource::getInputSource() const noexcept      { return impl->getInputSource(); }
void RealtimeTimeStretchAudioSource::setRate (double newRate)                           { impl->setRate (newRate); }
double RealtimeTimeStretchAudioSource::getRate() const noexcept                         { return impl->getRate(); }
void RealtimeTimeStretchAudioSource::setPitchSemiTones (int semiTones)                  { impl->setPitchSemiTones (semiTones); }
int RealtimeTimeStretchAudioSource::getPitchSemiTones() const noexcept                  { return impl->getPitchSemiTones(); }
void RealtimeTimeStretchAudioSource::reset()                                            { impl->reset(); }
bool RealtimeTimeStretchAudioSource::isAvailable() const noexcept                       { return impl->isAvailable(); }
juce::String RealtimeTimeStretchAudioSource::getLastError() const                       { return impl->getLastError(); }
void RealtimeTimeStretchAudioSource::prepareToPlay (int samplesPerBlockExpected,
                                                    double sampleRate)                  { impl->prepareToPlay (samplesPerBlockExpected, sampleRate); }
void RealtimeTimeStretchAudioSource::releaseResources()                                 { impl->releaseResources(); }
void RealtimeTimeStretchAudioSource::getNextAudioBlock (const juce::AudioSourceChannelInfo& info)
{
    impl->getNextAudioBlock (info);
}
