#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace Theme
{
juce::Colour background();
juce::Colour panel();
juce::Colour panelAlt();
juce::Colour accent();
juce::Colour accentSoft();
juce::Colour danger();
juce::Colour text();
juce::Colour textMuted();

juce::Font headlineFont(float size);
juce::Font titleFont(float size);
juce::Font bodyFont(float size);

void drawPanel(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour fillColour, float cornerSize = 24.0f);
void drawOutline(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour strokeColour, float cornerSize = 24.0f);
} // namespace Theme

