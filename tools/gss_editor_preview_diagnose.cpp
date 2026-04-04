#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_extra/juce_gui_extra.h>

#include <algorithm>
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
constexpr double sampleRate = 44100.0;
constexpr int blockSize = 512;
constexpr int renderBlocks = 48;

double measureSourceMagnitude (juce::AudioSource& source)
{
    juce::AudioBuffer<float> buffer (2, blockSize);
    double maxMagnitude = 0.0;

    source.prepareToPlay (blockSize, sampleRate);

    for (int i = 0; i < renderBlocks; ++i)
    {
        buffer.clear();
        juce::AudioSourceChannelInfo info (&buffer, 0, blockSize);
        source.getNextAudioBlock (info);

        for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
            for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
                maxMagnitude = std::max (maxMagnitude, std::abs ((double) buffer.getReadPointer (channel)[sample]));
    }

    source.releaseResources();
    return maxMagnitude;
}

void printBool (const char* name, bool value)
{
    std::cout << name << "=" << (value ? "1" : "0") << " ";
}

void loadSavedStandaloneStateIfAvailable (GuitarStemSplitAudioProcessor& processor)
{
    const auto settingsFile = juce::File::getSpecialLocation (juce::File::userHomeDirectory)
                                  .getChildFile ("Library")
                                  .getChildFile ("Application Support")
                                  .getChildFile ("Guitar Stem Split.settings");

    if (! settingsFile.existsAsFile())
    {
        std::cout << "saved_state available=0\n";
        return;
    }

    const auto xml = juce::XmlDocument::parse (settingsFile);
    if (xml == nullptr)
    {
        std::cout << "saved_state available=0 parse=0\n";
        return;
    }

    juce::MemoryBlock stateData;
    forEachXmlChildElement (*xml, child)
    {
        if (! child->hasTagName ("VALUE"))
            continue;

        if (child->getStringAttribute ("name") == "filterState")
        {
            stateData.fromBase64Encoding (child->getStringAttribute ("val"));
            break;
        }
    }

    if (stateData.getSize() <= 0)
    {
        std::cout << "saved_state available=0 filter=0\n";
        return;
    }

    processor.setStateInformation (stateData.getData(), (int) stateData.getSize());

    const auto* bypass = processor.getValueTreeState().getRawParameterValue ("bypass");
    const auto* outputGain = processor.getValueTreeState().getRawParameterValue ("outputGain");
    std::cout << "saved_state available=1 ";
    printBool ("saved_bypass", bypass != nullptr && bypass->load() > 0.5f);
    std::cout << "saved_output_gain_db=" << (outputGain != nullptr ? outputGain->load() : 0.0f) << "\n";
}
}

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::cerr << "usage: gss_editor_preview_diagnose <audio-file> [manifest-file]\n";
        return 2;
    }

    juce::ScopedJuceInitialiser_GUI gui;

    const juce::File audioFile (argv[1]);
    const juce::File manifestFile (argc >= 3 ? juce::File (argv[2]) : juce::File());

    if (! audioFile.existsAsFile())
    {
        std::cerr << "audio file missing: " << audioFile.getFullPathName() << "\n";
        return 2;
    }

    GuitarStemSplitAudioProcessor processor;
    processor.prepareToPlay (sampleRate, blockSize);
    loadSavedStandaloneStateIfAvailable (processor);

    GuitarStemSplitAudioProcessorEditor editor (processor);
    editor.setSize (1440, 900);
    editor.resized();

    editor.importAudioFile (audioFile);

    printBool ("processor_loaded", processor.hasPreviewFileLoaded());
    printBool ("editor_loaded", editor.previewReaderSource != nullptr);
    std::cout << "timeline=" << editor.masterTimelineSeconds << "\n";

    editor.previewPlayButton.onClick();

    editor.realtimeStretchSource.prepareToPlay (blockSize, sampleRate);
    const auto originalPreviewMagnitude = measureSourceMagnitude (editor.realtimeStretchSource);

    std::cout << "original_preview ";
    printBool ("preview_active", editor.previewPlaybackActive);
    printBool ("processor_playing", processor.isPreviewPlaying());
    printBool ("editor_transport_playing", editor.previewTransport.isPlaying());
    printBool ("editor_callback_attached", editor.previewAudioCallbackAttached);
    std::cout << "preview_max=" << originalPreviewMagnitude
              << " processor_pos=" << processor.getPreviewPositionSeconds()
              << " editor_pos=" << editor.getSynchronizedTimelinePositionSeconds()
              << "\n";

    editor.previewStopButton.onClick();
    editor.realtimeStretchSource.releaseResources();

    if (manifestFile.existsAsFile())
    {
        editor.loadStemLanesFromManifest (manifestFile);
        std::cout << "stems=";
        for (size_t index = 0; index < editor.stemTrackStates.size(); ++index)
        {
            if (index != 0)
                std::cout << ",";
            std::cout << editor.stemTrackStates[index].stemName;
        }
        std::cout << "\n";

        if (! editor.stemTrackStates.empty())
            editor.applyGroupedStemMuteState (0, true);

        editor.realtimeStretchSource.prepareToPlay (blockSize, sampleRate);
        editor.previewPlayButton.onClick();
        const auto stemMagnitude = measureSourceMagnitude (editor.realtimeStretchSource);

        std::cout << "stem_preview ";
        printBool ("monitoring", editor.shouldMonitorStems());
        printBool ("preview_active", editor.previewPlaybackActive);
        printBool ("stems_running", editor.stemsMonitoringActive);
        printBool ("editor_transport_playing", editor.previewTransport.isPlaying());
        printBool ("editor_callback_attached", editor.previewAudioCallbackAttached);
        std::cout << "stem_max=" << stemMagnitude
                  << " stem_count=" << editor.stemTrackStates.size()
                  << "\n";

        editor.previewStopButton.onClick();
        editor.realtimeStretchSource.releaseResources();
    }

    processor.releaseResources();
    return 0;
}
