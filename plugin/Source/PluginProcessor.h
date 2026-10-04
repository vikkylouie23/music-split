#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_devices/juce_audio_devices.h>

#include "BackendBridge.h"

class GuitarStemSplitAudioProcessor final : public juce::AudioProcessor
{
public:
    GuitarStemSplitAudioProcessor();
    ~GuitarStemSplitAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;
    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    BackendBridge& getBackendBridge() noexcept;
    juce::AudioProcessorValueTreeState& getValueTreeState() noexcept;

    void setSelectedInputFile (const juce::File& file);
    juce::File getSelectedInputFile() const;

    void setSelectedOutputDirectory (const juce::File& directory);
    juce::File getSelectedOutputDirectory() const;

    void setSelectedPreset (juce::String presetName);
    juce::String getSelectedPreset() const;

    void setSelectedModelPreset (juce::String modelPreset);
    juce::String getSelectedModelPreset() const;

    void setSelectedGuitarSplitter (juce::String splitterName);
    juce::String getSelectedGuitarSplitter() const;

    void setSelectedOutputFormat (juce::String formatName);
    juce::String getSelectedOutputFormat() const;

    void setSelectedProcessMode (juce::String processMode);
    juce::String getSelectedProcessMode() const;

    void setSelectedMp3Bitrate (int kbps);
    int getSelectedMp3Bitrate() const;

    void setKeepIntermediate (bool shouldKeep);
    bool getKeepIntermediate() const;

    void setWriteManifest (bool shouldWrite);
    bool getWriteManifest() const;

    void setExportMidSideDebug (bool shouldExport);
    bool getExportMidSideDebug() const;

    bool hasPreviewFileLoaded() const;
    bool isPreviewPlaying() const;
    double getPreviewPositionSeconds() const;
    double getPreviewLengthSeconds() const;
    void setPreviewPlaying (bool shouldPlay);
    void stopPreview();
    void setPreviewPositionSeconds (double seconds);

    bool launchCurrentJob();
    void cancelCurrentJob();

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

private:
    juce::File defaultOutputDirectoryFor (const juce::File& inputFile) const;
    bool loadPreviewFile (const juce::File& file);
    void clearPreviewFile();

    juce::AudioProcessorValueTreeState state;
    BackendBridge backendBridge;
    juce::AudioFormatManager formatManager;
    juce::AudioTransportSource previewTransport;
    std::unique_ptr<juce::AudioFormatReaderSource> previewReaderSource;
    juce::TimeSliceThread previewReadThread { "GSS Preview Disk Reader" };
    mutable juce::CriticalSection previewLock;
    juce::File selectedInputFile;
    juce::File selectedOutputDirectory;
    juce::String selectedPreset { "ultra-clean" };
    juce::String selectedModelPreset { "default" };
    juce::String selectedGuitarSplitter { "local" };
    juce::String selectedOutputFormat { "mp3" };
    juce::String selectedProcessMode { "stems-only" };
    int selectedMp3BitrateKbps = 192;
    bool keepIntermediate = false;
    bool writeManifest = true;
    bool exportMidSideDebug = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuitarStemSplitAudioProcessor)
};
