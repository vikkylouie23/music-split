#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include "WaveformOverview.h"

class StemLaneView final : public juce::Component
{
public:
    StemLaneView();
    ~StemLaneView() override;

    void mouseDown (const juce::MouseEvent&) override;
    void resized() override;
    void paint (juce::Graphics&) override;

    void setStemName (juce::String newName);
    void setStemFile (const juce::File& file);
    void clearStem();
    void setPlayheadSeconds (double seconds, double durationSeconds);
    void setSoloState (bool shouldSolo);
    void setMuteState (bool shouldMute);
    void setSelectedState (bool shouldSelect);
    bool isSelected() const noexcept;
    const juce::String& getStemName() const noexcept;
    void setVolume (double newVolume);
    double getVolume() const noexcept;

    std::function<void(const juce::ModifierKeys&)> onSelectionRequested;
    std::function<void(bool)> onSoloChanged;
    std::function<void(bool)> onMuteChanged;
    std::function<void(double)> onVolumeChanged;
    std::function<void()> onDragRequested;

private:
    juce::Label stemNameLabel;
    juce::Label stemFileLabel;
    juce::TextButton soloButton { "S" };
    juce::TextButton muteButton { "M" };
    juce::Slider volumeSlider;
    std::unique_ptr<juce::Component> dragHandle;
    WaveformOverview waveformView;
    juce::File currentStemFile;
    juce::String stemName;
    juce::Colour stemColourCode { juce::Colours::transparentBlack };
    bool soloed = false;
    bool muted = false;
    bool selected = false;

    void refreshButtonAppearance();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StemLaneView)
};
