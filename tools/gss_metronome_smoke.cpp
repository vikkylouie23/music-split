#include "../plugin/Source/MetronomeAudioSource.h"

#include <cmath>
#include <iostream>
#include <vector>

namespace
{
struct ClickOnset
{
    double seconds = 0.0;
    float peak = 0.0f;
};

// Runs the metronome for `durationSeconds` at 120 BPM / 44.1 kHz and records the
// onset position and peak amplitude of every click block.
std::vector<ClickOnset> collectClicks (MetronomeAudioSource& metronome,
                                       double offsetSeconds,
                                       double durationSeconds,
                                       double& simulatedPosition)
{
    constexpr int blockSize = 512;
    constexpr double sampleRate = 44100.0;
    constexpr double blockDuration = (double) blockSize / sampleRate;

    metronome.setBeatOffsetSeconds (offsetSeconds);
    metronome.prepareToPlay (blockSize, sampleRate);
    metronome.start();

    juce::AudioBuffer<float> buffer (2, blockSize);
    std::vector<ClickOnset> onsets;
    bool inClick = false;

    for (auto block = 0; block < (int) std::ceil (durationSeconds / blockDuration) + 4; ++block)
    {
        buffer.clear();
        juce::AudioSourceChannelInfo info (&buffer, 0, buffer.getNumSamples());
        metronome.getNextAudioBlock (info);
        simulatedPosition += blockDuration;

        const auto rms = (double) buffer.getRMSLevel (0, 0, buffer.getNumSamples());
        if (rms > 0.02)
        {
            if (! inClick)
            {
                onsets.push_back ({ (double) block * blockDuration, 0.0f });
                inClick = true;
            }
            const auto blockPeak = juce::FloatVectorOperations::findMinAndMax (
                buffer.getReadPointer (0), buffer.getNumSamples());
            onsets.back().peak = juce::jmax (onsets.back().peak, juce::jmax (std::abs (blockPeak.getStart()), blockPeak.getEnd()));
        }
        else
        {
            inClick = false;
        }
    }

    // The trailing click may be cut by the loop end; drop onsets that started
    // at or beyond the requested duration.
    while (! onsets.empty() && onsets.back().seconds >= durationSeconds)
        onsets.pop_back();

    metronome.stop();
    metronome.releaseResources();
    return onsets;
}
}

int main()
{
    // --- Uniform 4/4 at 120 BPM with a 250 ms offset -------------------------
    {
        MetronomeAudioSource metronome;
        double simulatedPosition = 0.0;
        metronome.setPositionProvider ([&simulatedPosition] { return simulatedPosition; });
        metronome.setTempo (120.0);
        metronome.setBeatGroupPattern ({ 4 });

        const auto onsets = collectClicks (metronome, 0.25, 2.0, simulatedPosition);

        // Beats at 0.25 / 0.75 / 1.25 / 1.75 s -> 4 clicks, the first near 0.25 s.
        const auto firstOnset = onsets.empty() ? -1.0 : onsets.front().seconds;
        const auto offsetOk = std::abs (firstOnset - 0.25) < 0.03;
        std::cout << "uniform4 onsets=" << onsets.size()
                  << " tempo=" << metronome.getTempo()
                  << " firstOnset=" << firstOnset << "s\n";
        if (! (onsets.size() == 4 && std::abs (metronome.getTempo() - 120.0) < 0.001 && offsetOk))
            return 1;
    }

    // --- 3+2+2 grouping at 120 BPM -------------------------------------------
    {
        MetronomeAudioSource metronome;
        double simulatedPosition = 0.0;
        metronome.setPositionProvider ([&simulatedPosition] { return simulatedPosition; });
        metronome.setTempo (120.0);
        metronome.setBeatGroupPattern ({ 3, 2, 2 });

        const auto onsets = collectClicks (metronome, 0.0, 3.75, simulatedPosition);

        // 3.75 s at 0.5 s per beat -> beats 0..7 (a full 7-beat cycle).
        // Expected accents: downbeat on 0, group starts on 3 and 5, plain on the rest.
        std::cout << "groups322 onsets=" << onsets.size() << " peaks:";
        for (const auto& onset : onsets)
            std::cout << " " << onset.seconds << "/" << onset.peak;
        std::cout << "\n";

        if (onsets.size() != 8)
            return 1;
        if (metronome.getTotalPatternBeats() != 7)
            return 1;

        // Classify each click by peak level; gains are 0.55 / 0.48 / 0.38.
        const auto levelFor = [] (float peak) -> int
        {
            if (peak > 0.52f)
                return 2;
            if (peak > 0.42f)
                return 1;
            return 0;
        };

        const int expected[8] = { 2, 0, 0, 1, 0, 1, 0, 2 };
        for (int i = 0; i < 8; ++i)
        {
            const auto actual = levelFor (onsets[(size_t) i].peak);
            if (actual != expected[i])
            {
                std::cout << "beat " << i << " expected level " << expected[i]
                          << " but got " << actual << " (peak " << onsets[(size_t) i].peak << ")\n";
                return 1;
            }
        }
    }

    // --- Pattern parsing guards ----------------------------------------------
    {
        MetronomeAudioSource metronome;
        metronome.setBeatGroupPattern ({});
        if (metronome.getTotalPatternBeats() != 4)
            return 1;
        metronome.setBeatGroupPattern ({ 0, -2 });
        if (metronome.getTotalPatternBeats() != 2 || metronome.getBeatGroupPattern().size() != 2)
            return 1;
        metronome.setBeatsPerBar (6);
        if (metronome.getTotalPatternBeats() != 6)
            return 1;
    }

    std::cout << "metronome smoke ok\n";
    return 0;
}
