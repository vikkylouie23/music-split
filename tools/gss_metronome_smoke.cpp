#include "../plugin/Source/MetronomeAudioSource.h"

#include <cmath>
#include <iostream>

int main()
{
    MetronomeAudioSource metronome;
    double simulatedPosition = 0.0;
    metronome.setPositionProvider ([&simulatedPosition] { return simulatedPosition; });
    metronome.setTempo (120.0);
    metronome.setBeatsPerBar (4);
    metronome.prepareToPlay (512, 44100.0);
    metronome.start();

    constexpr int blockSize = 512;
    constexpr int blocksPerSecond = 44100 / blockSize;
    constexpr int totalBlocks = 2 * blocksPerSecond + 4;
    constexpr double blockDuration = (double) blockSize / 44100.0;

    juce::AudioBuffer<float> buffer (2, blockSize);
    int clickOnsets = 0;
    double previousRms = 0.0;

    for (int block = 0; block < totalBlocks; ++block)
    {
        buffer.clear();
        juce::AudioSourceChannelInfo info (&buffer, 0, buffer.getNumSamples());
        metronome.getNextAudioBlock (info);
        simulatedPosition += blockDuration;

        const auto rms = (double) buffer.getRMSLevel (0, 0, buffer.getNumSamples());
        if (rms > 0.02 && previousRms <= 0.02)
            ++clickOnsets;
        previousRms = rms;
    }

    metronome.stop();
    metronome.releaseResources();

    // 120 BPM over 2 seconds should give exactly 4 clicks (beats 1..4).
    std::cout << "clickOnsets=" << clickOnsets << " tempo=" << metronome.getTempo() << "\n";
    return (clickOnsets == 4 && std::abs (metronome.getTempo() - 120.0) < 0.001) ? 0 : 1;
}
