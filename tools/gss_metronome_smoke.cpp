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
    metronome.setBeatOffsetSeconds (0.25);
    metronome.prepareToPlay (512, 44100.0);
    metronome.start();

    constexpr int blockSize = 512;
    constexpr int blocksPerSecond = 44100 / blockSize;
    constexpr int totalBlocks = 2 * blocksPerSecond + 4;
    constexpr double blockDuration = (double) blockSize / 44100.0;

    juce::AudioBuffer<float> buffer (2, blockSize);
    int clickOnsets = 0;
    int firstOnsetSample = -1;
    double previousRms = 0.0;

    for (int block = 0; block < totalBlocks; ++block)
    {
        buffer.clear();
        juce::AudioSourceChannelInfo info (&buffer, 0, buffer.getNumSamples());
        metronome.getNextAudioBlock (info);
        simulatedPosition += blockDuration;

        const auto rms = (double) buffer.getRMSLevel (0, 0, buffer.getNumSamples());
        if (rms > 0.02 && previousRms <= 0.02)
        {
            if (firstOnsetSample < 0)
                firstOnsetSample = block * blockSize;
            ++clickOnsets;
        }
        previousRms = rms;
    }

    metronome.stop();
    metronome.releaseResources();

    // 120 BPM with a 250 ms offset: beats at 0.25 / 0.75 / 1.25 / 1.75 s -> 4 clicks,
    // the first one landing near sample 11025 (0.25 s).
    const auto firstOnsetSeconds = firstOnsetSample >= 0 ? (double) firstOnsetSample / 44100.0 : -1.0;
    const auto offsetOk = std::abs (firstOnsetSeconds - 0.25) < 0.03;

    std::cout << "clickOnsets=" << clickOnsets
              << " tempo=" << metronome.getTempo()
              << " firstOnset=" << firstOnsetSeconds << "s\n";
    return (clickOnsets == 4 && std::abs (metronome.getTempo() - 120.0) < 0.001 && offsetOk) ? 0 : 1;
}
