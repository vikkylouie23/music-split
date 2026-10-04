// Exercises the standalone preview path through the editor: import a file,
// start playback via the transport button, and render the stretched source.
#include "../plugin/Source/PluginProcessor.h"

#define private public
#include "../plugin/Source/PluginEditor.h"
#undef private

#include <cmath>
#include <iostream>

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::cerr << "usage: gss_preview_smoke <audio-file>\n";
        return 2;
    }

    juce::ScopedJuceInitialiser_GUI initialiser;

    GuitarStemSplitAudioProcessor processor;
    processor.prepareToPlay (44100.0, 512);

    GuitarStemSplitAudioProcessorEditor editor (processor);
    editor.setSize (1440, 900);
    editor.importAudioFile (juce::File (argv[1]));

    const bool loaded = editor.previewReaderSource != nullptr;

    editor.previewPlayButton.onClick();

    editor.realtimeStretchSource.prepareToPlay (512, 44100.0);

    juce::AudioBuffer<float> buffer (2, 512);
    juce::AudioSourceChannelInfo info (&buffer, 0, 512);

    double maxMagnitude = 0.0;

    for (int i = 0; i < 64; ++i)
    {
        buffer.clear();
        editor.realtimeStretchSource.getNextAudioBlock (info);

        for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
            for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
                maxMagnitude = std::max (maxMagnitude, std::abs ((double) buffer.getReadPointer (channel)[sample]));
    }

    editor.realtimeStretchSource.releaseResources();
    processor.releaseResources();

    std::cout << "loaded=" << (loaded ? "1" : "0")
              << " playing=" << (editor.previewPlaybackActive ? "1" : "0")
              << " length=" << editor.previewTransport.getLengthInSeconds()
              << " max=" << maxMagnitude << "\n";

    return loaded && maxMagnitude > 0.0 ? 0 : 1;
}
