// Renders the plugin editor to PNG files without a display server so UI
// changes can be reviewed headlessly. Dev-only tool; uses the same
// private-access pattern as gss_editor_preview_diagnose.cpp.
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_extra/juce_gui_extra.h>

#include <cmath>
#include <iostream>

#include "../plugin/Source/PluginProcessor.h"
#include "../plugin/Source/RealtimeTimeStretchAudioSource.h"
#include "../plugin/Source/SplitConfigurationDialog.h"
#include "../plugin/Source/StemLaneView.h"
#include "../plugin/Source/Theme.h"
#include "../plugin/Source/TrackDatabase.h"
#include "../plugin/Source/WaveformOverview.h"

#define private public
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
        juce::Thread::sleep (90);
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
                const auto t = (double) i / 44100.0;
                const auto envelope = 0.55 + 0.45 * std::sin (2.0 * juce::MathConstants<double>::pi * 0.7 * t);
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
} // namespace

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::cerr << "usage: gss_ui_snapshot <output-dir> [scale]" << std::endl;
        return 1;
    }

    const juce::File outputDir { juce::String::fromUTF8 (argv[1]) };
    const auto scale = argc >= 3 ? std::atof (argv[2]) : 1.0;

    juce::ScopedJuceInitialiser_GUI initialiser;

    auto scratch = outputDir.getChildFile ("snapshot-audio");
    const auto previewFile = writeSineWav (scratch.getChildFile ("preview.wav"), 220.0, 0.5f, 30.0);
    const auto stems = std::vector<std::pair<juce::String, double>> {
        { "vocals", 440.0 }, { "drums", 80.0 },  { "bass", 55.0 },
        { "other", 330.0 }, { "lead_guitar", 660.0 }, { "rhythm_guitar", 196.0 },
    };

    auto* dynamicObject = new juce::DynamicObject();
    for (const auto& [name, freq] : stems)
    {
        const auto stemFile = writeSineWav (scratch.getChildFile (name + ".wav"), freq, 0.5f, 30.0);
        dynamicObject->setProperty (name, stemFile.getFullPathName());
    }

    auto manifestObject = std::make_unique<juce::DynamicObject>();
    manifestObject->setProperty ("stems", juce::var (dynamicObject));
    const auto manifestFile = scratch.getChildFile ("manifest.json");
    manifestFile.replaceWithText (juce::JSON::toString (juce::var (manifestObject.get()), true));

    GuitarStemSplitAudioProcessor processor;
    processor.setSelectedInputFile (previewFile);
    GuitarStemSplitAudioProcessorEditor editor (processor);
    editor.setSize (1440, 900);

    editor.loadStemLanesFromManifest (manifestFile);
    editor.setAllPreviewPositions (42.0);
    editor.refreshPreviewState();

    TrackMetadata demoTrack;
    demoTrack.id = "snapshot-demo";
    demoTrack.title = "Midnight Strat Shuffle";
    demoTrack.filePath = previewFile.getFullPathName();
    demoTrack.outputDirectory = scratch.getFullPathName();
    demoTrack.bpm = "96";
    demoTrack.key = "Em";
    demoTrack.status = "Ready";
    demoTrack.summary = "6 Stems + Lead/Rhythm / MP3";
    demoTrack.success = true;
    editor.fullTrackItems.push_back (demoTrack);
    editor.rebuildVisibleTrackList();

    warmPaintCaches (editor);
    writeSnapshot (editor, outputDir.getChildFile ("ui_separation.png"), scale);

    editor.setActiveTab (GuitarStemSplitAudioProcessorEditor::EditorTab::settings);
    warmPaintCaches (editor, 3);
    writeSnapshot (editor, outputDir.getChildFile ("ui_settings.png"), scale);

    juce::Thread::sleep (600);

    std::cout << "done" << std::endl;
    return 0;
}
