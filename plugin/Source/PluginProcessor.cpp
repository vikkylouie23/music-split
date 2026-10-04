#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
constexpr auto bypassId = "bypass";
constexpr auto outputGainId = "outputGain";
constexpr auto outputGainMinusInfinityDb = -60.0f;
constexpr int previewReadAheadSamples = 32768;
}

GuitarStemSplitAudioProcessor::GuitarStemSplitAudioProcessor()
    : AudioProcessor (
       #if JucePlugin_Build_Standalone
        BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)
       #else
        BusesProperties().withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                         .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
       #endif
      ),
      state (*this, nullptr, "PARAMETERS", createParameterLayout())
{
    formatManager.registerBasicFormats();
    previewReadThread.startThread (juce::Thread::Priority::normal);
}

GuitarStemSplitAudioProcessor::~GuitarStemSplitAudioProcessor()
{
    clearPreviewFile();
    previewReadThread.stopThread (2000);
}

void GuitarStemSplitAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    const juce::ScopedLock scopedLock (previewLock);
    previewTransport.prepareToPlay (samplesPerBlock, sampleRate);
}

void GuitarStemSplitAudioProcessor::releaseResources()
{
    const juce::ScopedLock scopedLock (previewLock);
    previewTransport.releaseResources();
}

bool GuitarStemSplitAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
   #if JucePlugin_Build_Standalone
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
   #else
    return layouts.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
   #endif
}

void GuitarStemSplitAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ignoreUnused (midiMessages);
    juce::ScopedNoDenormals noDenormals;

    const auto totalInputs = getTotalNumInputChannels();
    const auto totalOutputs = getTotalNumOutputChannels();
    for (auto channel = totalInputs; channel < totalOutputs; ++channel)
        buffer.clear (channel, 0, buffer.getNumSamples());

    const auto bypass = state.getRawParameterValue (bypassId)->load() > 0.5f;
    if (bypass)
        return;

    {
        const juce::ScopedTryLock scopedTryLock (previewLock);
        if (scopedTryLock.isLocked() && previewReaderSource != nullptr)
        {
            buffer.clear();
            juce::AudioSourceChannelInfo channelInfo (&buffer, 0, buffer.getNumSamples());
            previewTransport.getNextAudioBlock (channelInfo);
        }
    }

    const auto gainDb = state.getRawParameterValue (outputGainId)->load();
    buffer.applyGain (juce::Decibels::decibelsToGain (gainDb, outputGainMinusInfinityDb));
}

juce::AudioProcessorEditor* GuitarStemSplitAudioProcessor::createEditor()
{
    return new GuitarStemSplitAudioProcessorEditor (*this);
}

bool GuitarStemSplitAudioProcessor::hasEditor() const                       { return true; }
const juce::String GuitarStemSplitAudioProcessor::getName() const           { return JucePlugin_Name; }
bool GuitarStemSplitAudioProcessor::acceptsMidi() const                     { return false; }
bool GuitarStemSplitAudioProcessor::producesMidi() const                    { return false; }
bool GuitarStemSplitAudioProcessor::isMidiEffect() const                    { return false; }
double GuitarStemSplitAudioProcessor::getTailLengthSeconds() const          { return 0.0; }
int GuitarStemSplitAudioProcessor::getNumPrograms()                         { return 1; }
int GuitarStemSplitAudioProcessor::getCurrentProgram()                      { return 0; }
void GuitarStemSplitAudioProcessor::setCurrentProgram (int index)           { juce::ignoreUnused (index); }
const juce::String GuitarStemSplitAudioProcessor::getProgramName (int index){ juce::ignoreUnused (index); return {}; }
void GuitarStemSplitAudioProcessor::changeProgramName (int index, const juce::String& newName)
{
    juce::ignoreUnused (index, newName);
}

void GuitarStemSplitAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto root = state.copyState();
    root.setProperty ("selectedInputFile", selectedInputFile.getFullPathName(), nullptr);
    root.setProperty ("selectedOutputDirectory", selectedOutputDirectory.getFullPathName(), nullptr);
    root.setProperty ("selectedPreset", selectedPreset, nullptr);
    root.setProperty ("selectedModelPreset", selectedModelPreset, nullptr);
    root.setProperty ("selectedGuitarSplitter", selectedGuitarSplitter, nullptr);
    root.setProperty ("selectedOutputFormat", selectedOutputFormat, nullptr);
    root.setProperty ("selectedProcessMode", selectedProcessMode, nullptr);
    root.setProperty ("selectedMp3BitrateKbps", selectedMp3BitrateKbps, nullptr);
    root.setProperty ("keepIntermediate", keepIntermediate, nullptr);
    root.setProperty ("writeManifest", writeManifest, nullptr);
    root.setProperty ("exportMidSideDebug", exportMidSideDebug, nullptr);

    std::unique_ptr<juce::XmlElement> xml (root.createXml());
    copyXmlToBinary (*xml, destData);
}

void GuitarStemSplitAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xmlState (getXmlFromBinary (data, sizeInBytes));
    if (xmlState == nullptr)
        return;

    if (xmlState->hasTagName (state.state.getType()))
    {
        auto restored = juce::ValueTree::fromXml (*xmlState);
        state.replaceState (restored);
        selectedInputFile = juce::File (restored.getProperty ("selectedInputFile").toString());
        selectedOutputDirectory = juce::File (restored.getProperty ("selectedOutputDirectory").toString());
        selectedPreset = restored.getProperty ("selectedPreset", "ultra-clean").toString();
        selectedModelPreset = restored.getProperty ("selectedModelPreset", "default").toString();
        selectedGuitarSplitter = restored.getProperty ("selectedGuitarSplitter", "local").toString();
        selectedOutputFormat = restored.getProperty ("selectedOutputFormat", "mp3").toString();
        selectedProcessMode = restored.getProperty ("selectedProcessMode", "full").toString();
        selectedMp3BitrateKbps = static_cast<int> (restored.getProperty ("selectedMp3BitrateKbps", 192));
        keepIntermediate = static_cast<bool> (restored.getProperty ("keepIntermediate", false));
        writeManifest = static_cast<bool> (restored.getProperty ("writeManifest", true));
        exportMidSideDebug = static_cast<bool> (restored.getProperty ("exportMidSideDebug", false));
        if (selectedInputFile.existsAsFile())
            loadPreviewFile (selectedInputFile);
        else
            clearPreviewFile();
    }
}

BackendBridge& GuitarStemSplitAudioProcessor::getBackendBridge() noexcept
{
    return backendBridge;
}

juce::AudioProcessorValueTreeState& GuitarStemSplitAudioProcessor::getValueTreeState() noexcept
{
    return state;
}

void GuitarStemSplitAudioProcessor::setSelectedInputFile (const juce::File& file)
{
    selectedInputFile = file;
    if (selectedInputFile.existsAsFile())
    {
        selectedOutputDirectory = defaultOutputDirectoryFor (selectedInputFile);
        loadPreviewFile (selectedInputFile);
    }
    else
    {
        clearPreviewFile();
    }
}

juce::File GuitarStemSplitAudioProcessor::getSelectedInputFile() const
{
    return selectedInputFile;
}

void GuitarStemSplitAudioProcessor::setSelectedOutputDirectory (const juce::File& directory)
{
    selectedOutputDirectory = directory;
}

juce::File GuitarStemSplitAudioProcessor::getSelectedOutputDirectory() const
{
    return selectedOutputDirectory;
}

void GuitarStemSplitAudioProcessor::setSelectedPreset (juce::String presetName)
{
    selectedPreset = std::move (presetName);
}

juce::String GuitarStemSplitAudioProcessor::getSelectedPreset() const
{
    return selectedPreset;
}

void GuitarStemSplitAudioProcessor::setSelectedModelPreset (juce::String modelPreset)
{
    selectedModelPreset = std::move (modelPreset);
}

juce::String GuitarStemSplitAudioProcessor::getSelectedModelPreset() const
{
    return selectedModelPreset;
}

void GuitarStemSplitAudioProcessor::setSelectedGuitarSplitter (juce::String splitterName)
{
    selectedGuitarSplitter = std::move (splitterName);
}

juce::String GuitarStemSplitAudioProcessor::getSelectedGuitarSplitter() const
{
    return selectedGuitarSplitter;
}

void GuitarStemSplitAudioProcessor::setSelectedOutputFormat (juce::String formatName)
{
    selectedOutputFormat = std::move (formatName);
}

juce::String GuitarStemSplitAudioProcessor::getSelectedOutputFormat() const
{
    return selectedOutputFormat;
}

void GuitarStemSplitAudioProcessor::setSelectedProcessMode (juce::String processMode)
{
    selectedProcessMode = std::move (processMode);
}

juce::String GuitarStemSplitAudioProcessor::getSelectedProcessMode() const
{
    return selectedProcessMode;
}

void GuitarStemSplitAudioProcessor::setSelectedMp3Bitrate (int kbps)
{
    selectedMp3BitrateKbps = kbps;
}

int GuitarStemSplitAudioProcessor::getSelectedMp3Bitrate() const
{
    return selectedMp3BitrateKbps;
}

void GuitarStemSplitAudioProcessor::setKeepIntermediate (bool shouldKeep)
{
    keepIntermediate = shouldKeep;
}

bool GuitarStemSplitAudioProcessor::getKeepIntermediate() const
{
    return keepIntermediate;
}

void GuitarStemSplitAudioProcessor::setWriteManifest (bool shouldWrite)
{
    writeManifest = shouldWrite;
}

bool GuitarStemSplitAudioProcessor::getWriteManifest() const
{
    return writeManifest;
}

void GuitarStemSplitAudioProcessor::setExportMidSideDebug (bool shouldExport)
{
    exportMidSideDebug = shouldExport;
}

bool GuitarStemSplitAudioProcessor::getExportMidSideDebug() const
{
    return exportMidSideDebug;
}

bool GuitarStemSplitAudioProcessor::hasPreviewFileLoaded() const
{
    const juce::ScopedLock scopedLock (previewLock);
    return previewReaderSource != nullptr;
}

bool GuitarStemSplitAudioProcessor::isPreviewPlaying() const
{
    return previewTransport.isPlaying();
}

double GuitarStemSplitAudioProcessor::getPreviewPositionSeconds() const
{
    return previewTransport.getCurrentPosition();
}

double GuitarStemSplitAudioProcessor::getPreviewLengthSeconds() const
{
    return previewTransport.getLengthInSeconds();
}

void GuitarStemSplitAudioProcessor::setPreviewPlaying (bool shouldPlay)
{
    if (shouldPlay)
    {
        if (hasPreviewFileLoaded())
        {
            if (getPreviewLengthSeconds() > 0.0 && getPreviewPositionSeconds() >= getPreviewLengthSeconds() - 0.02)
                previewTransport.setPosition (0.0);
            previewTransport.start();
        }
        return;
    }

    previewTransport.stop();
}

void GuitarStemSplitAudioProcessor::stopPreview()
{
    previewTransport.stop();
}

void GuitarStemSplitAudioProcessor::setPreviewPositionSeconds (double seconds)
{
    previewTransport.setPosition (juce::jlimit (0.0, getPreviewLengthSeconds(), seconds));
}

bool GuitarStemSplitAudioProcessor::launchCurrentJob()
{
    if (! selectedInputFile.existsAsFile())
        return false;

    auto outputDirectory = selectedOutputDirectory;
    if (outputDirectory == juce::File())
        outputDirectory = defaultOutputDirectoryFor (selectedInputFile);

    if (! outputDirectory.isDirectory())
        outputDirectory.createDirectory();

    if (! outputDirectory.isDirectory())
        return false;

    selectedOutputDirectory = outputDirectory;

    BackendBridge::Request request;
    request.inputFile = selectedInputFile;
    request.outputDirectory = outputDirectory;
    request.preset = selectedPreset;
    request.modelPreset = selectedModelPreset;
    request.device = "auto";
    request.outputFormat = selectedOutputFormat;
    request.guitarSplitter = selectedGuitarSplitter;
    request.processMode = selectedProcessMode;
    request.mp3BitrateKbps = selectedMp3BitrateKbps;
    request.keepIntermediate = keepIntermediate;
    request.writeManifest = writeManifest;
    request.exportMidSideDebug = exportMidSideDebug;
    return backendBridge.start (request);
}

void GuitarStemSplitAudioProcessor::cancelCurrentJob()
{
    backendBridge.cancel();
}

bool GuitarStemSplitAudioProcessor::loadPreviewFile (const juce::File& file)
{
    if (! file.existsAsFile())
    {
        clearPreviewFile();
        return false;
    }

    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (file));
    if (reader == nullptr)
    {
        clearPreviewFile();
        return false;
    }

    auto newReaderSource = std::make_unique<juce::AudioFormatReaderSource> (reader.release(), true);

    const juce::ScopedLock scopedLock (previewLock);
    previewTransport.stop();
    previewTransport.setSource (nullptr);
    previewReaderSource.reset();

    // The read-ahead buffer keeps file I/O off the audio thread; without it the
    // transport reads straight from disk inside processBlock.
    previewTransport.setSource (newReaderSource.get(), previewReadAheadSamples, &previewReadThread,
                                newReaderSource->getAudioFormatReader()->sampleRate);
    previewReaderSource = std::move (newReaderSource);
    previewTransport.setPosition (0.0);
    return true;
}

void GuitarStemSplitAudioProcessor::clearPreviewFile()
{
    const juce::ScopedLock scopedLock (previewLock);
    previewTransport.stop();
    previewTransport.setSource (nullptr);
    previewReaderSource.reset();
}

juce::AudioProcessorValueTreeState::ParameterLayout GuitarStemSplitAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;
    params.push_back (std::make_unique<juce::AudioParameterBool> (bypassId, "Bypass", false));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        outputGainId, "Output Gain", juce::NormalisableRange<float> (outputGainMinusInfinityDb, 12.0f, 0.1f), 0.0f));
    return { params.begin(), params.end() };
}

juce::File GuitarStemSplitAudioProcessor::defaultOutputDirectoryFor (const juce::File& inputFile) const
{
    if (! inputFile.existsAsFile())
        return {};

    auto parent = inputFile.getParentDirectory();
    if (! parent.isDirectory())
        return {};

    return parent.getChildFile (inputFile.getFileNameWithoutExtension() + " - Guitar Stem Split");
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new GuitarStemSplitAudioProcessor();
}
