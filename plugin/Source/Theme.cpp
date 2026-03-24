#include "Theme.h"

namespace Theme
{
juce::Colour background()  { return juce::Colour::fromString ("ff121212"); }
juce::Colour panel()       { return juce::Colour::fromRGB (25, 28, 31); }
juce::Colour panelAlt()    { return juce::Colour::fromRGB (31, 35, 39); }
juce::Colour accent()      { return juce::Colour::fromString ("ff00E5FF"); }
juce::Colour accentSoft()  { return juce::Colour::fromRGB (124, 244, 255); }
juce::Colour danger()      { return juce::Colour::fromRGB (255, 112, 136); }
juce::Colour text()        { return juce::Colour::fromRGB (236, 242, 248); }
juce::Colour textMuted()   { return juce::Colour::fromRGB (139, 149, 158); }

namespace
{
juce::Font makeInterFont (float size, int styleFlags)
{
    return juce::Font (juce::FontOptions ("Inter", size, styleFlags));
}
} // namespace

juce::Font headlineFont (float size) { return makeInterFont (size, juce::Font::bold); }
juce::Font titleFont    (float size) { return makeInterFont (size, juce::Font::bold); }
juce::Font bodyFont     (float size) { return makeInterFont (size, juce::Font::plain); }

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
