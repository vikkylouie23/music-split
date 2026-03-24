#include "Theme.h"

namespace Theme
{
juce::Colour background()  { return juce::Colour::fromRGB (15, 22, 26); }
juce::Colour panel()       { return juce::Colour::fromRGB (28, 40, 46); }
juce::Colour panelAlt()    { return juce::Colour::fromRGB (34, 53, 61); }
juce::Colour accent()      { return juce::Colour::fromRGB (244, 143, 66); }
juce::Colour accentSoft()  { return juce::Colour::fromRGB (255, 202, 135); }
juce::Colour danger()      { return juce::Colour::fromRGB (220, 92, 75); }
juce::Colour text()        { return juce::Colour::fromRGB (245, 240, 227); }
juce::Colour textMuted()   { return juce::Colour::fromRGB (170, 178, 174); }

juce::Font headlineFont (float size) { return juce::Font ("Avenir Next", size, juce::Font::bold); }
juce::Font titleFont    (float size) { return juce::Font ("Avenir Next", size, juce::Font::bold); }
juce::Font bodyFont     (float size) { return juce::Font ("Avenir Next", size, juce::Font::plain); }

void drawPanel (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour fillColour, float cornerSize)
{
    juce::ColourGradient gradient (fillColour.brighter (0.05f), area.getTopLeft(),
                                   fillColour.darker   (0.18f), area.getBottomRight(), false);
    g.setGradientFill (gradient);
    g.fillRoundedRectangle (area, cornerSize);
}

void drawOutline (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour strokeColour, float cornerSize)
{
    g.setColour (strokeColour);
    g.drawRoundedRectangle (area, cornerSize, 1.2f);
}
} // namespace Theme

