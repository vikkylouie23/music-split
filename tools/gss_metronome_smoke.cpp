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
                                       double& simulatedPosition,
                                       double rate = 1.0)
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
        simulatedPosition += blockDuration * rate;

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

    // Regression: half-speed provider, 44.1 kHz, 512 frames. The previous
    // drift correction occasionally crossed the same beat twice.
    {
        MetronomeAudioSource metronome;
        double position = 0.0;
        metronome.setPositionProvider ([&position] { return position; });
        const auto onsets = collectClicks (metronome, 0.0, 3.9, position, 0.5);
        if (onsets.size() != 4)
            return 1;
        for (size_t i = 0; i < onsets.size(); ++i)
            if (std::abs (onsets[i].seconds - (double) i) > 0.015)
                return 1;
        std::cout << "half-speed onsets=" << onsets.size() << "\n";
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

    // Exercise the same callback used by the player. Rendering fragmented
    // blocks must produce the same beat tails as a contiguous render.
    constexpr int sampleRate = 48000;
    for (auto rate : { 0.35, 0.50, 0.75, 0.85, 1.0 })
    {
        juce::MixerAudioSource silence;
        MetronomeAudioSource click;
        click.setTempo (120);
        click.setBeatOffsetSeconds (0.125);
        click.start();
        PracticePlaybackSource player (silence, click);
        player.prepareToPlay (127, sampleRate);
        player.setRate (rate);
        player.start (2.0, 0.0);
        const auto size = juce::roundToInt (1.1 * sampleRate / rate);
        juce::AudioBuffer<float> audio (2, size + 2);
        audio.clear();
        audio.setSample (0, 0, -1.0f);
        audio.setSample (0, size + 1, 1.0f);
        for (int pos = 0; pos < size; pos += 127)
            player.getNextAudioBlock ({ &audio, pos + 1, juce::jmin (127, size - pos) });
        if (audio.getSample (0, 0) >= 0.0f || audio.getSample (0, size + 1) <= 0.0f
            || std::abs (player.getPosition() - 1.1) > 1.0 / sampleRate)
            return 1;
        for (auto beat : { 0.125, 0.625 })
        {
            const auto start = 1 + juce::roundToInt (beat * sampleRate / rate);
            if (audio.getMagnitude (0, start - 256, 256) > 0.001f
                || audio.getMagnitude (0, start, 127) < 0.3f
                || audio.getMagnitude (0, start + 512, 127) < 0.08f)
                return 1;
        }
        player.releaseResources();
    }

    // Half speed: a two-beat count-in takes two seconds, even with the normal
    // click off. Split a single callback at count, loop and song boundaries.
    {
        juce::ToneGeneratorAudioSource song;
        song.setFrequency (400.0);
        song.setAmplitude (0.4f);
        MetronomeAudioSource click;
        click.setTempo (120.0);
        click.setBeatOffsetSeconds (0.25);
        PracticePlaybackSource player (song, click);
        player.prepareToPlay (512, sampleRate);
        player.setRate (0.5);
        player.setPosition (0.5);
        player.setLoop (0.5, 0.75);
        int wraps = 0;
        player.onSeek = [&wraps] (double) { ++wraps; };
        player.start (1.0, 1.0);
        juce::AudioBuffer<float> audio (2, 2 * sampleRate + 512);
        player.getNextAudioBlock ({ &audio, 0, 2 * sampleRate - 5 });
        if (! player.isCountingIn() || std::abs (player.getPosition() - 0.5) > 1.0e-6
            || audio.getMagnitude (0, 0, 512) < 0.3f
            || audio.getMagnitude (0, sampleRate, 512) < 0.3f
            || audio.getMagnitude (0, sampleRate + 2048, 512) > 0.001f)
            return 1;
        player.getNextAudioBlock ({ &audio, 0, sampleRate + 517 });
        if (player.isCountingIn() || wraps != 2
            || std::abs (player.getPosition() - (0.5 + 256.0 / sampleRate)) > 1.0e-6
            || audio.getMagnitude (0, 0, 5) > 0.001f || audio.getMagnitude (0, 5, 512) < 0.3f)
            return 1;
        player.setLoop (0.0, 0.0);
        player.getNextAudioBlock ({ &audio, 0, sampleRate });
        if (player.isRunning() || std::abs (player.getPosition() - 1.0) > 1.0e-6
            || audio.getMagnitude (0, sampleRate - 512, 512) > 0.001f)
            return 1;
        player.releaseResources();
    }

    std::cout << "metronome smoke ok\n";
    return 0;
}
