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

    const auto available = stretch.isAvailable();
    const auto error = stretch.getLastError();
    stretch.releaseResources();

    std::cout << "available=" << (available ? "1" : "0")
              << " rate=" << stretch.getRate()
              << " max=" << maxMagnitude;

    if (error.isNotEmpty())
        std::cout << " error=" << error;

    std::cout << "\n";
    return available && maxMagnitude > 0.0 ? 0 : 1;
}
