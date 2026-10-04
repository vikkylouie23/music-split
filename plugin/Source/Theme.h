#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace Theme
{
class StudioLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    StudioLookAndFeel();

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& backgroundColour,
                               bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&,
                         bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPosProportional, float rotaryStartAngle, float rotaryEndAngle,
                           juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPos, float minSliderPos, float maxSliderPos,
                           const juce::Slider::SliderStyle, juce::Slider&) override;
    void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown,
                       int buttonX, int buttonY, int buttonW, int buttonH, juce::ComboBox&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&,
                           bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
    void drawProgressBar (juce::Graphics&, juce::ProgressBar&, int width, int height,
                          double progress, const juce::String& textToShow) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    juce::Font getPopupMenuFont() override;
};

juce::Colour background();
juce::Colour panel();
juce::Colour panelAlt();
juce::Colour panelRaised();
juce::Colour accent();
juce::Colour accentSoft();
juce::Colour danger();
juce::Colour text();
juce::Colour textMuted();
juce::Colour hairline();
juce::Colour focusRing();

// Stable per-stem colour coding used by waveforms, lane accents, and chips so
// each instrument reads the same colour everywhere in the app.
juce::Colour stemColour (const juce::String& stemName);

juce::Font headlineFont(float size);
juce::Font titleFont(float size);
juce::Font mediumFont(float size);
juce::Font bodyFont(float size);

void drawPanel(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour fillColour, float cornerSize = 24.0f);
void drawRecessedPanel(juce::Graphics& g, juce::Rectangle<float> area, float cornerSize = 16.0f);
void drawOutline(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour strokeColour, float cornerSize = 24.0f);
} // namespace Theme
