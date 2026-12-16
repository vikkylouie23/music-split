#include "../plugin/Source/RealtimeTimeStretchAudioSource.h"

#include <iostream>

int main()
{
    juce::ToneGeneratorAudioSource toneA;
    toneA.setAmplitude (0.25f);
    toneA.setFrequency (220.0);

    juce::ToneGeneratorAudioSource toneB;
    toneB.setAmplitude (0.20f);
    toneB.setFrequency (440.0);

    RealtimeTimeStretchAudioSource stretch (toneA, toneB);
    stretch.setInputSource (&toneA);
    stretch.prepareToPlay (512, 44100.0);

    juce::AudioBuffer<float> buffer (2, 512);
    double maxMagnitude = 0.0;

    const auto renderPass = [&] (double rate, juce::AudioSource* source, int passes)
    {
        stretch.setRate (rate);
        stretch.setInputSource (source);

        for (int i = 0; i < passes; ++i)
        {
            buffer.clear();
            juce::AudioSourceChannelInfo info (&buffer, 0, buffer.getNumSamples());
            stretch.getNextAudioBlock (info);

            for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
                for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
                    maxMagnitude = std::max (maxMagnitude, std::abs ((double) buffer.getReadPointer (channel)[sample]));
        }
    };

    renderPass (0.35, &toneA, 16);
    renderPass (0.50, &toneA, 16);
    renderPass (0.75, &toneB, 16);
    renderPass (0.85, &toneA, 12);
    renderPass (1.00, &toneA, 8);

    stretch.setRate (1.0);
    stretch.setPitchSemiTones (12);
    stretch.setInputSource (&toneA);

    constexpr int pitchPassBlocks = 130;
    constexpr int warmupBlocks = 20;
    long long crossingCount = 0;
    long long countedSamples = 0;
    for (int i = 0; i < pitchPassBlocks; ++i)
    {
        buffer.clear();
        juce::AudioSourceChannelInfo info (&buffer, 0, buffer.getNumSamples());
        stretch.getNextAudioBlock (info);
        if (i < warmupBlocks)
            continue;
        const auto* samples = buffer.getReadPointer (0);
        for (int sample = 1; sample < buffer.getNumSamples(); ++sample)
            if ((samples[sample - 1] < 0.0f) != (samples[sample] < 0.0f))
                ++crossingCount;
        countedSamples += buffer.getNumSamples();
    }

    const auto shiftedFrequency = countedSamples > 0
                                    ? (double) crossingCount * 44100.0 / (2.0 * (double) countedSamples)
                                    : 0.0;

    const auto available = stretch.isAvailable();
    const auto error = stretch.getLastError();
    stretch.releaseResources();

    std::cout << "available=" << (available ? "1" : "0")
              << " rate=" << stretch.getRate()
              << " pitch=" << stretch.getPitchSemiTones()
              << " shiftedHz=" << shiftedFrequency
              << " max=" << maxMagnitude;

    if (error.isNotEmpty())
        std::cout << " error=" << error;

    std::cout << "\n";
    // Prime a short block as a low-latency host would, without relying on
    // additional silent callbacks to fill SoundTouch's analysis window.
    stretch.setPitchSemiTones (0);
    stretch.setRate (0.35);
    stretch.prepareToPlay (32, 48000.0);
    buffer.clear();
    stretch.getNextAudioBlock ({ &buffer, 16, 32 });
    const auto shortBlockOk = buffer.getMagnitude (0, 16, 32) > 0.001f
                              && buffer.getMagnitude (0, 0, 16) < 0.0001f
                              && buffer.getMagnitude (0, 48, 64) < 0.0001f;
    stretch.releaseResources();
    std::cout << "35% speed, first 32-frame block=" << (shortBlockOk ? "ok" : "failed") << "\n";
    const auto pitchShiftOk = shiftedFrequency > 330.0 && shiftedFrequency < 550.0;
    return available && maxMagnitude > 0.0 && pitchShiftOk && shortBlockOk ? 0 : 1;
}
