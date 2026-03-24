#include "../plugin/Source/PluginProcessor.h"

#include <cmath>
#include <iostream>

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::cerr << "usage: gss_preview_smoke <audio-file>\n";
        return 2;
    }

    GuitarStemSplitAudioProcessor processor;
    processor.prepareToPlay (44100.0, 512);
    processor.setSelectedInputFile (juce::File (argv[1]));
    processor.setPreviewPlaying (true);

    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;

    double maxMagnitude = 0.0;

    for (int i = 0; i < 32; ++i)
    {
        buffer.clear();
        processor.processBlock (buffer, midi);

        for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
            for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
                maxMagnitude = std::max (maxMagnitude, std::abs ((double) buffer.getReadPointer (channel)[sample]));
    }

    processor.releaseResources();

    std::cout << "loaded=" << (processor.hasPreviewFileLoaded() ? "1" : "0")
              << " playing=" << (processor.isPreviewPlaying() ? "1" : "0")
              << " length=" << processor.getPreviewLengthSeconds()
              << " max=" << maxMagnitude << "\n";

    return maxMagnitude > 0.0 ? 0 : 1;
}
