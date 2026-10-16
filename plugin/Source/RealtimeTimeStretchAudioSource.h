#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

class RealtimeTimeStretchAudioSource final : public juce::AudioSource
{
public:
    RealtimeTimeStretchAudioSource (juce::AudioSource& previewSource,
                                    juce::AudioSource& stemsSource);
    ~RealtimeTimeStretchAudioSource() override;

    void setInputSource (juce::AudioSource* newSource);
    juce::AudioSource* getInputSource() const noexcept;

    void setRate (double newRate);
    double getRate() const noexcept;

    void setPitchSemiTones (int semiTones);
    int getPitchSemiTones() const noexcept;

    void reset();

    bool isAvailable() const noexcept;
    juce::String getLastError() const;

    void prepareToPlay (int samplesPerBlockExpected, double sampleRate) override;
    void releaseResources() override;
    void getNextAudioBlock (const juce::AudioSourceChannelInfo& info) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
