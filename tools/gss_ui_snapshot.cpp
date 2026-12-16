// Renders the plugin editor to PNG files without a display server so UI
// changes can be reviewed headlessly. Dev-only tool; uses the same
// private-access pattern as gss_editor_preview_diagnose.cpp.
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_extra/juce_gui_extra.h>

#include <cmath>
#include <CoreFoundation/CoreFoundation.h>
#include <iostream>

#include "../plugin/Source/PluginProcessor.h"
#include "../plugin/Source/RealtimeTimeStretchAudioSource.h"

#include "../plugin/Source/StemLaneView.h"
#include "../plugin/Source/Theme.h"
#include "../plugin/Source/TrackDatabase.h"
#include "../plugin/Source/WaveformOverview.h"

#define private public
#include "../plugin/Source/SplitConfigurationDialog.h"
#include "../plugin/Source/PluginEditor.h"
#undef private

namespace
{
// AudioThumbnail loads its cache lazily while painting, so warm the caches by
// forcing a few throwaway paints before the real snapshots are taken.
void warmPaintCaches (juce::Component& component, int rounds = 6)
{
    for (int i = 0; i < rounds; ++i)
    {
        CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.09, false);
        component.createComponentSnapshot (component.getLocalBounds());
    }
}

juce::File writeSineWav (const juce::File& destination, double frequencyHz, float amplitude, double seconds)
{
    destination.deleteFile();
    destination.getParentDirectory().createDirectory();

    juce::WavAudioFormat wavFormat;
    std::unique_ptr<juce::FileOutputStream> stream (destination.createOutputStream());
    if (stream == nullptr)
        return {};

    std::unique_ptr<juce::AudioFormatWriter> writer (
        wavFormat.createWriterFor (stream.get(), 44100.0, 2, 16, {}, 0));
    if (writer == nullptr)
        return {};

    const auto samplesPerBlock = 4096;
    juce::AudioBuffer<float> block (2, samplesPerBlock);
    auto samplesRemaining = juce::roundToInt (seconds * 44100.0);

    while (samplesRemaining > 0)
    {
        const auto count = juce::jmin (samplesPerBlock, samplesRemaining);
        for (int channel = 0; channel < 2; ++channel)
        {
            auto* data = block.getWritePointer (channel);
            for (int i = 0; i < count; ++i)
            {
                const auto t = seconds - (double) (samplesRemaining - i) / 44100.0;
                const auto pulse = std::fmod (t * (1.6 + std::fmod (frequencyHz, 7.0) * 0.28), 1.0);
                const auto envelope = (0.15 + 0.85 * std::exp (-pulse * 3.0))
                                  * (0.76 + 0.24 * std::sin (3.2 * t + frequencyHz));
                data[i] = amplitude * (float) envelope
                        * std::sin (2.0 * juce::MathConstants<double>::pi * frequencyHz * t);
            }
        }
        writer->writeFromAudioSampleBuffer (block, 0, count);
        samplesRemaining -= count;
    }

    writer->flush();
    stream.release();
    return destination;
}

bool writeSnapshot (juce::Component& component, const juce::File& destination, double scale = 1.0)
{
    destination.deleteFile();
    destination.getParentDirectory().createDirectory();
    auto image = component.createComponentSnapshot (component.getLocalBounds(), false, scale);
    juce::PNGImageFormat png;
    std::unique_ptr<juce::FileOutputStream> stream (destination.createOutputStream());
    if (stream == nullptr)
        return false;

    png.writeImageToStream (image, *stream);
    std::cout << destination.getFullPathName() << std::endl;
    return true;
}

// Counts vertical tick runs in a horizontal band measured in pixels from the
// bottom of the image; used to verify the beat-grid feet programmatically.
int countBrightColumnRuns (const juce::Image& image, int bandBottomPx, int bandHeightPx)
{
    const auto height = image.getHeight();
    const auto y0 = juce::jlimit (0, height - 1, height - bandBottomPx - bandHeightPx);
    const auto y1 = juce::jlimit (0, height, height - bandBottomPx);

    auto count = 0;
    auto inRun = false;
    for (auto x = 0; x < image.getWidth(); ++x)
    {
        auto brightest = 0.0f;
        for (auto y = y0; y < y1; ++y)
            brightest = juce::jmax (brightest, image.getPixelAt (x, y).getBrightness());

        const auto bright = brightest > 0.35f;
        if (bright && ! inRun)
            ++count;
        inRun = bright;
    }
    return count;
}
} // namespace

// Isolated beat-grid check: a fresh WaveformOverview with the same test file,
// outside of the editor, to verify the overlay paints on its own.
static void runIsolatedBeatGridCheck (const juce::File& previewFile, const juce::File& outputDir, double scale)
{
    WaveformOverview isolated;
    isolated.setSize (900, 180);
    isolated.setFile (previewFile);
    isolated.setBeatGrid (96.0, 0.18, { 3, 2, 2 });
    juce::Thread::sleep (400);
    for (int i = 0; i < 4; ++i)
    {
        juce::Thread::sleep (120);
        isolated.createComponentSnapshot (isolated.getLocalBounds());
    }
    auto image = isolated.createComponentSnapshot (isolated.getLocalBounds(), false, (float) (scale * 2.0));
    // Default chrome insets are (18, 24) -> area bottom sits 24*s*2 px above the edge.
    const auto ticks = countBrightColumnRuns (image, (int) (24 * scale * 2.0) - 2, 6);
    std::cout << "isolatedBeatGridTicks=" << ticks << " gridAvailable=" << isolated.isBeatGridAvailable() << std::endl;
    juce::PNGImageFormat png;
    const auto file = outputDir.getChildFile ("ui_waveform_isolated.png");
    if (auto stream = file.createOutputStream())
        png.writeImageToStream (image, *stream);
}

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::cerr << "usage: gss_ui_snapshot <output-dir> [scale]" << std::endl;
        return 1;
    }

    const juce::File outputDir { juce::String::fromUTF8 (argv[1]) };
    const auto scale = argc >= 3 ? std::atof (argv[2]) : 1.0;
    if (argc >= 4)
    {
        const auto home = juce::SystemStats::getEnvironmentVariable ("CFFIXED_USER_HOME", {});
        if (home.isEmpty() || ! juce::File (home).isAChildOf (outputDir)
            || juce::SystemStats::getEnvironmentVariable ("HOME", {}) != home)
        {
            std::cerr << "Use scripts/verify_workstation.sh for isolated job tests." << std::endl;
            return 10;
        }
    }

    juce::ScopedJuceInitialiser_GUI initialiser;

    auto scratch = outputDir.getChildFile ("snapshot-audio");
    using Editor = GuitarStemSplitAudioProcessorEditor;
    if (argc >= 4)
    {
        GuitarStemSplitAudioProcessor processor;
        Editor editor (processor);
        SplitConfiguration config;
        config.inputFile = writeSineWav (scratch.getChildFile ("sample.wav"), 330.0, 0.5f, 6.0);
        config.outputDirectory = outputDir.getChildFile ("exports");
        config.preset = "faster";
        config.outputFormat = "wav";
        const bool cancel = juce::String (argv[3]) == "cancel";
        config.processMode = cancel ? "stems-only" : argv[3];
        if (config.processMode == "guitar-only")
            config.modelPreset = "mel-band-roformer-guitar";
        processor.setWriteManifest (argc < 5);
        const auto expected = config.processMode == "full" ? 8 : config.processMode == "stems-only" ? 6 : 2;
        editor.startSplitFromConfiguration (config);
        const auto id = processor.getBackendBridge().getStatus().jobId;
        auto start = juce::Time::getMillisecondCounter();
        editor.startSplitFromConfiguration (config);
        if (! editor.cancelButton.isVisible() || editor.cancelButton.getWidth() < 70
            || editor.addSongButton.isEnabled() || processor.getBackendBridge().getStatus().jobId != id)
            return 11;
        writeSnapshot (editor, outputDir.getChildFile ("running.png"), scale);
        if (cancel)
            editor.cancelButton.onClick();
        if (id.isEmpty())
            return 2;
        juce::String previous;
        while (juce::Time::getMillisecondCounter() - start < 180000)
        {
            CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.10, false);
            const auto status = processor.getBackendBridge().getStatus();
            if (status.message != previous)
                std::cout << (previous = status.message) << " " << status.error << std::endl;
            if (status.finished && ! editor.pendingTrack)
                break;
        }
        const auto status = processor.getBackendBridge().getStatus();
        std::cout << "job=" << id << " lanes=" << editor.stemTrackStates.size()
                  << " history=" << editor.trackDatabase.getTracks().size() << " manifest=" << status.manifestFile.getFullPathName() << std::endl;
        warmPaintCaches (editor);
        writeSnapshot (editor, outputDir.getChildFile ("integration.png"), scale);
        if (cancel)
            return status.phase == "cancelled" && status.finished && ! editor.pendingTrack
                   && editor.addSongButton.isEnabled() && ! editor.cancelButton.isVisible() ? 0 : 12;
        if (status.failed || ! status.finished || editor.pendingTrack || ! editor.activeTrackMetadata
            || editor.activeTrackMetadata->id != id || (int) editor.stemTrackStates.size() != expected
            || editor.loadedManifestFile != status.manifestFile || editor.trackDatabase.getTracks().empty())
            return 3;
        if (editor.trackDatabase.getTracks().front().id != id || ! editor.guitarButton.isEnabled()
            || editor.backingButton.isEnabled() != (expected != 2))
            return 13;
        editor.guitarButton.onClick();
        editor.speed50Button.onClick();
        editor.setAllPreviewPositions (1.0);
        editor.markAButton.onClick();
        editor.setAllPreviewPositions (4.0);
        editor.markBButton.onClick();
        editor.guitarButton.onClick();
        if (! editor.saveWorkspaceStateNow (true))
            return 14;
        {
            GuitarStemSplitAudioProcessor fresh;
            Editor restored (fresh);
            if (! restored.activeTrackMetadata || restored.activeTrackMetadata->id != id
                || restored.monitorMode != Editor::MonitorMode::guitar || restored.selectedPlaybackRate != 0.5
                || restored.loopEndSeconds <= restored.loopStartSeconds)
                return 15;
            restored.resetButton.onClick();
            if (! restored.saveWorkspaceStateNow (true))
                return 16;
        }
        GuitarStemSplitAudioProcessor fresh;
        Editor reset (fresh);
        if (reset.selectedPlaybackRate != 1.0 || reset.loopEndSeconds > reset.loopStartSeconds
            || reset.monitorMode != Editor::MonitorMode::original)
            return 17;
        std::cout << "practice state restored and reset" << std::endl;
        return 0;
    }
    const auto previewFileEarly = writeSineWav (scratch.getChildFile ("preview.wav"), 220.0, 0.5f, 30.0);
    juce::ignoreUnused (previewFileEarly);
    runIsolatedBeatGridCheck (previewFileEarly, outputDir, scale);
    const auto previewFile = writeSineWav (scratch.getChildFile ("preview.wav"), 220.0, 0.5f, 30.0);
    const auto stems = std::vector<std::pair<juce::String, double>> {
        { "vocals", 440.0 }, { "drums", 80.0 },  { "bass", 55.0 },
        { "guitar", 330.0 }, { "piano", 520.0 }, { "other", 175.0 }, { "lead_guitar", 660.0 }, { "rhythm_guitar", 196.0 },
    };

    auto* details = new juce::DynamicObject();
    auto* dynamicObject = new juce::DynamicObject();
    for (const auto& [name, freq] : stems)
    {
        const auto stemFile = writeSineWav (scratch.getChildFile (name + ".wav"), freq, 0.5f, 30.0);
        (name.endsWith ("_guitar") ? details : dynamicObject)->setProperty (name, stemFile.getFullPathName());
    }

    juce::DynamicObject::Ptr manifestObject = new juce::DynamicObject();
    manifestObject->setProperty ("guitar_detail", juce::var (details));
    manifestObject->setProperty ("stems", juce::var (dynamicObject));
    const auto manifestFile = scratch.getChildFile ("manifest.json");
    manifestFile.replaceWithText (juce::JSON::toString (juce::var (manifestObject.get()), true));

    GuitarStemSplitAudioProcessor processor;

    GuitarStemSplitAudioProcessorEditor editor (processor);
    editor.setSize (1440, 900);

    writeSnapshot (editor, outputDir.getChildFile ("ui_empty.png"), scale);

    TrackMetadata demoTrack;
    demoTrack.id = {}; // Never save synthetic practice settings into a real library.
    demoTrack.title = "Midnight Strat Shuffle";
    demoTrack.filePath = previewFile.getFullPathName();
    demoTrack.outputDirectory = scratch.getFullPathName();
    demoTrack.separationDate = juce::Time::getCurrentTime();
    demoTrack.bpm = "96";
    demoTrack.key = "Em";
    demoTrack.status = "Ready";
    demoTrack.summary = "6 Stems + Lead/Rhythm / MP3";
    demoTrack.success = true;
    demoTrack.manifestPath = manifestFile.getFullPathName();
    editor.fullTrackItems = { demoTrack };
    editor.selectedTrackId = demoTrack.id;
    editor.updateFilter ({});
    editor.loadTrackPreview (demoTrack);
    editor.guitarButton.onClick();
    editor.setAllPreviewPositions (8.5);
    editor.resized();
    editor.refreshPreviewState();
    if (editor.stemTrackStates.size() != 8 || ! editor.guitarButton.isEnabled() || ! editor.backingButton.isEnabled())
        return 4;
    SplitConfiguration config;
    config.inputFile = previewFile;
    SplitConfigurationDialog split (config);
    split.fullSplitButton.onClick();
    if (split.configuration.guitarSplitter != "local")
        return 5;
    writeSnapshot (split, outputDir.getChildFile ("ui_split.png"), scale);
    split.cloudButton.onClick();
    if (split.startButton.isEnabled() || ! split.consent.isVisible())
        return 6;
    writeSnapshot (split, outputDir.getChildFile ("ui_cloud.png"), scale);

    // Exercise the beat-grid overlay (96 BPM, 3+2+2 grouping, small offset).
    // The editor restores whatever track the local library selected at
    // construction, so force the synthetic 30 s preview back in for a
    // deterministic waveform before capturing the grid.
    editor.activeMetronomeBpm = 96.0;
    editor.activeBeatOffsetSeconds = 0.18;
    editor.activeBeatGroups = { 3, 2, 2 };
    editor.metronomeSource.setBeatGroupPattern (editor.activeBeatGroups);
    editor.refreshMetronomeControls();
    editor.refreshTempoEditors();
    editor.refreshPreviewState();
    editor.lastPreviewFile = previewFile;
    editor.originalWaveformView.setFile (previewFile);

    // Zoomed waveform capture plus a pixel-level check of the beat-grid feet:
    // 30 s at 96 BPM (0.625 s per beat) should produce ~48 evenly spaced ticks.
    // The waveform area is inset 16 px (x2 scale here) from the component edge,
    // and the feet sit right above that inset.
    {
        auto waveformImage = editor.originalWaveformView.createComponentSnapshot (
            editor.originalWaveformView.getLocalBounds(), false, (float) (scale * 2.0));
        const auto ticks = countBrightColumnRuns (waveformImage, (int) (16 * scale * 2.0) - 2, 6);
        std::cout << "beatGridTicks=" << ticks << " (expected ~48 for 30s @ 96 BPM)" << std::endl;
        juce::PNGImageFormat png;
        const auto zoomFile = outputDir.getChildFile ("ui_waveform_grid.png");
        zoomFile.deleteFile();
        if (auto stream = zoomFile.createOutputStream())
        {
            png.writeImageToStream (waveformImage, *stream);
            std::cout << zoomFile.getFullPathName() << std::endl;
        }
    }

    warmPaintCaches (editor);
    writeSnapshot (editor, outputDir.getChildFile ("ui_separation.png"), scale);
    {
        // Cropped capture of the transport card for layout review.
        std::cout << "layout action=" << editor.actionPanelBounds.toString()
                  << " transport=" << editor.transportCardBounds.toString()
                  << " progress=" << editor.progressCardBounds.toString() << std::endl;
        auto cardImage = editor.createComponentSnapshot (
            editor.transportCardBounds.expanded (12, 12), false, (float) scale);
        juce::PNGImageFormat png;
        const auto file = outputDir.getChildFile ("ui_transport_card.png");
        if (auto stream = file.createOutputStream())
            png.writeImageToStream (cardImage, *stream);
        std::cout << file.getFullPathName() << std::endl;
    }

    editor.setSize (1120, 700);
    editor.detailsButton.onClick();
    warmPaintCaches (editor, 2);
    writeSnapshot (editor, outputDir.getChildFile ("ui_min.png"), scale);
    if (editor.outputGainSlider.getWidth() < 60 || editor.resetButton.getWidth() < 70
        || ! editor.stemLanes[1]->isVisible() || ! editor.stemLanes[2]->isVisible())
        return 7;
    editor.setActiveTab (Editor::EditorTab::history);
    writeSnapshot (editor, outputDir.getChildFile ("ui_history.png"), scale);
    for (auto tab : { Editor::EditorTab::history, Editor::EditorTab::settings })
    {
        editor.setActiveTab (tab);
        if (editor.importLinkButton.isVisible() || editor.metronomeToggle.isVisible()
            || editor.transposeBox.isVisible() || editor.stemsViewport.isVisible())
            return 8;
    }
    warmPaintCaches (editor, 3);
    writeSnapshot (editor, outputDir.getChildFile ("ui_settings.png"), scale);

    juce::Thread::sleep (600);

    // Standalone render of the playlist-preview selection dialog.
    {
        std::vector<PlaylistPreviewDialog::Entry> entries;
        for (int index = 1; index <= 6; ++index)
            entries.push_back ({ "https://example.com/watch?v=demo" + juce::String (index),
                                 "Demo Playlist Track " + juce::String (index),
                                 "Guitar Channel" });
        PlaylistPreviewDialog previewDialog (std::move (entries));
        previewDialog.setSize (680, 560);
        for (int i = 0; i < 3; ++i)
        {
            juce::Thread::sleep (120);
            previewDialog.createComponentSnapshot (previewDialog.getLocalBounds());
        }
        writeSnapshot (previewDialog, outputDir.getChildFile ("ui_playlist_preview.png"), scale);
    }

    std::cout << "done" << std::endl;
    return 0;
}
