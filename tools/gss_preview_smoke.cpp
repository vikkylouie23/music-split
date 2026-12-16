// Preview exercise with no physical device. --host simulates a VST3 callback.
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
        std::cerr << "usage: gss_preview_smoke <audio-file> [--host]\n";
        return 2;
    }

    juce::ScopedJuceInitialiser_GUI initialiser;
    const bool host = argc > 2 && juce::String (argv[2]) == "--host";
    if (host)
        juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
    GuitarStemSplitAudioProcessor processor;
    processor.prepareToPlay (44100.0, 512);

    GuitarStemSplitAudioProcessorEditor editor (processor);
    editor.setSize (1440, 900);
    const juce::File song (argv[1]);
    editor.importAudioFile (song);
    if (editor.previewReaderSource == nullptr)
        return 1;
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    const auto render = [&]
    {
        buffer.clear();
        if (host)
            processor.processBlock (buffer, midi);
        else
            editor.practicePlayback.getNextAudioBlock ({ &buffer, 0, 512 });
        return buffer.getMagnitude (0, 512);
    };
    const auto play = [&]
    {
        if (! host)
            editor.practicePlayback.prepareToPlay (512, 44100.0);
        editor.previewPlayButton.onClick();
    };
    const auto stop = [&]
    {
        editor.previewStopButton.onClick();
        if (! host)
            editor.practicePlayback.releaseResources();
    };
    play();
    float peak = 0.0f;
    for (int i = 0; i < 64; ++i)
        peak = std::max (peak, render());
    const auto length = editor.getCurrentPreviewLengthSeconds();
    std::cout << "host=" << host << " length=" << length << " max=" << peak << std::endl;
    if (peak <= 0.0f || editor.practicePlayback.getPosition() <= 0.0)
        return 1;
    stop();

    // The same recording in all four lanes makes routing mistakes observable.
    juce::TemporaryFile manifest (".json");
    const auto path = juce::JSON::toString (song.getFullPathName());
    manifest.getFile().replaceWithText ("{\"stems\":{\"guitar\":" + path + ",\"bass\":" + path
                                        + "},\"guitar_detail\":{\"lead_guitar\":" + path
                                        + ",\"rhythm_guitar\":" + path + "}}");
    TrackMetadata track;
    track.filePath = song.getFullPathName();
    track.manifestPath = manifest.getFile().getFullPathName();
    // An empty ID prevents the smoke test from updating the user's library.
    editor.loadTrackPreview (track);
    if (editor.stemTrackStates.size() != 4)
        return 1;
    editor.stemLanes[3]->onVolumeChanged (0.25);
    if (! editor.shouldMonitorStems() || editor.realtimeStretchSource.getInputSource() != &editor.stemsMixer)
        return 1;
    editor.stemLanes[1]->onSoloChanged (true);
    if (! editor.useGuitarDetails || ! editor.stemTrackStates[1].soloed
        || editor.shouldIncludeStemInMonitor (editor.stemTrackStates[0], false))
        return 1;
    editor.stemLanes[1]->onMuteChanged (true);
    if (editor.stemTrackStates[1].soloed || ! editor.stemTrackStates[1].muted)
        return 1;
    using Mode = GuitarStemSplitAudioProcessorEditor::MonitorMode;
    editor.selectMonitorMode (Mode::guitar);
    if (editor.useGuitarDetails || ! editor.stemTrackStates[0].soloed
        || editor.shouldIncludeStemInMonitor (editor.stemTrackStates[1], false))
        return 1;
    editor.selectMonitorMode (Mode::backing);
    if (! editor.stemTrackStates[0].muted || editor.stemTrackStates[3].muted)
        return 1;
    const auto firstAudio = [&]
    {
        editor.setAllPreviewPositions (0.0);
        play();
        render(); // initial gain ramp
        float level = 0.0f;
        for (int i = 0; i < 8; ++i)
            level = std::max (level, render());
        stop();
        return level;
    };
    const auto backingLevel = firstAudio();
    track.workspace = juce::JSON::parse (juce::JSON::toString (editor.buildWorkspaceSnapshot()));
    editor.loadTrackPreview (track);
    if (editor.monitorMode != Mode::backing || ! editor.stemTrackStates[0].muted
        || std::abs (firstAudio() - backingLevel) > 0.001f)
        return 1;
    editor.selectMonitorMode (Mode::guitar);
    const auto guitarLevel = firstAudio();
    std::cout << "backing=" << backingLevel << " guitar=" << guitarLevel << std::endl;
    if (std::abs (backingLevel * 4.0f - guitarLevel) > 0.001f)
        return 1;
    if (length > 0.5)
    {
        editor.setAllPreviewPositions (0.1);
        editor.markLoopPoint (true);
        editor.refreshPreviewState();
        editor.setAllPreviewPositions (0.4);
        editor.markLoopPoint (false);
        if (! editor.loopEnabled || std::abs (editor.loopStartSeconds - 0.1) > 0.001
            || std::abs (editor.loopEndSeconds - 0.4) > 0.001)
            return 1;
    }

    track.filePath = manifest.getFile().getSiblingFile ("missing.wav").getFullPathName();
    track.workspace = juce::JSON::parse (R"({"speed":0.5,"key":4,"bpm":120,"count_in":true,"soloed":["bass"],"volumes":{"bass":0.4}})");
    editor.loadTrackPreview (track);
    if (! editor.shouldMonitorStems() || editor.previewReaderSource != nullptr || ! editor.stemTrackStates[3].soloed
        || std::abs (editor.stemTrackStates[3].volume - 0.4) > 0.001 || editor.loopEnabled)
        return 1;
    play();
    if (! editor.practicePlayback.isCountingIn() || render() <= 0.0f)
        return 1;
    stop();
    editor.resetPracticeSettings();
    const auto defaults = editor.buildWorkspaceSnapshot();
    if ((bool) defaults["loop_enabled"] || ! defaults["loop"].isArray() || defaults["loop"].size() != 0
        || (bool) defaults["count_in"] || (double) defaults["volumes"]["bass"] < 0.999
        || defaults["beat_pattern"].toString() != "4")
        return 1;
    if (editor.countInEnabled || editor.selectedTransposeSemiTones != 0
        || std::abs (editor.selectedPlaybackRate - 1.0) > 0.001 || editor.stemTrackStates[3].soloed)
        return 1;
    play();
    editor.setAllPreviewPositions (juce::jmax (0.0, length - 0.005));
    render();
    editor.refreshPreviewState();
    if (editor.previewPlaybackActive || editor.previewAudioCallbackAttached)
        return 1;
    if (host)
    {
        buffer.clear();
        buffer.setSample (0, 0, 0.5f);
        processor.processBlock (buffer, midi);
        if (buffer.getSample (0, 0) <= 0.0f)
            return 1;
    }
    stop();
    editor.clearTrackPreview();
    processor.releaseResources();

    // Save to an isolated history. A stale save must not resurrect a loop or
    // overwrite another run of the same input file.
    juce::TemporaryFile history (".json");
    history.getFile().replaceWithText (R"([{"id":"a","input_md5":"same"},{"id":"b","input_md5":"same","workspace":{"loop":[1,2],"extra":1}}])");
    if (! TrackDatabase::saveWorkspace (history.getFile(), "b", juce::JSON::parse (R"({"revision":2,"loop":[]})"))
        || ! TrackDatabase::saveWorkspace (history.getFile(), "b", juce::JSON::parse (R"({"revision":1,"loop":[2,4]})")))
        return 1;
    const auto entries = juce::JSON::parse (history.getFile().loadFileAsString());
    history.getFile().getSiblingFile (history.getFile().getFileName() + ".lock").deleteFile();
    if (! entries[0]["workspace"].isVoid() || entries[1]["workspace"]["loop"].size() != 0
        || (int) entries[1]["workspace"]["extra"] != 1)
        return 1;
    std::cout << "preview, monitoring, loop and workspace smoke ok\n";
    return 0;
}
