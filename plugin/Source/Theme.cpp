#include "Theme.h"

#include <cmath>

namespace Theme
{
StudioLookAndFeel::StudioLookAndFeel()
{
    setColour (juce::Slider::rotarySliderFillColourId, accent());
    setColour (juce::Slider::rotarySliderOutlineColourId, juce::Colour (0xff333333));
}

void StudioLookAndFeel::drawButtonBackground (juce::Graphics& g,
                                              juce::Button& button,
                                              const juce::Colour& backgroundColour,
                                              bool shouldDrawButtonAsHighlighted,
                                              bool shouldDrawButtonAsDown)
{
    if (static_cast<bool> (button.getProperties().getWithDefault ("textOnlyButton", false)))
        return;

    auto bounds = button.getLocalBounds().toFloat().reduced (0.5f);
    const auto cornerSize = 8.0f;
    const auto isPrimary = static_cast<bool> (button.getProperties().getWithDefault ("primaryAction", false));

    auto base = backgroundColour;
    if (shouldDrawButtonAsDown)
        base = base.brighter (0.12f);
    else if (shouldDrawButtonAsHighlighted)
        base = base.brighter (0.06f);

    if (isPrimary)
        base = base.interpolatedWith (accentSoft(), shouldDrawButtonAsDown ? 0.14f : 0.08f);

    const auto top = base.brighter (0.08f);
    const auto bottom = base.darker (0.20f);
    juce::ColourGradient fill (top, bounds.getCentreX(), bounds.getY(),
                               bottom, bounds.getCentreX(), bounds.getBottom(), false);
    g.setGradientFill (fill);
    g.fillRoundedRectangle (bounds, cornerSize);

    if (isPrimary)
    {
        auto sheenArea = bounds.removeFromTop (bounds.getHeight() * 0.52f);
        juce::ColourGradient sheen (juce::Colours::white.withAlpha (0.16f), sheenArea.getCentreX(), sheenArea.getY(),
                                    juce::Colours::transparentWhite, sheenArea.getCentreX(), sheenArea.getBottom(), false);
        g.setGradientFill (sheen);
        g.fillRoundedRectangle (sheenArea, cornerSize);
    }

    g.setColour (juce::Colours::white.withAlpha (0.035f));
    g.drawRoundedRectangle (bounds.reduced (1.0f), cornerSize - 1.0f, 1.0f);

    g.setColour (isPrimary ? accent().withAlpha (0.55f) : juce::Colour (0xff333333));
    g.drawRoundedRectangle (bounds, cornerSize, isPrimary ? 1.2f : 1.0f);
}

juce::Font StudioLookAndFeel::getTextButtonFont (juce::TextButton& button, int buttonHeight)
{
    if (static_cast<bool> (button.getProperties().getWithDefault ("textOnlyButton", false)))
        return bodyFont ((float) buttonHeight * 0.70f);

    const auto isPrimary = static_cast<bool> (button.getProperties().getWithDefault ("primaryAction", false));
    return titleFont ((float) buttonHeight * (isPrimary ? 0.33f : 0.38f));
}

void StudioLookAndFeel::drawButtonText (juce::Graphics& g,
                                        juce::TextButton& button,
                                        bool shouldDrawButtonAsHighlighted,
                                        bool shouldDrawButtonAsDown)
{
    juce::ignoreUnused (shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown);

    auto bounds = button.getLocalBounds();
    g.setFont (getTextButtonFont (button, bounds.getHeight()));
    g.setColour (button.findColour (button.getToggleState() ? juce::TextButton::textColourOnId
                                                            : juce::TextButton::textColourOffId));
    g.drawFittedText (button.getButtonText(), bounds.reduced (8, 1), juce::Justification::centred, 1);
}

void StudioLookAndFeel::drawRotarySlider (juce::Graphics& g,
                                          int x, int y, int width, int height,
                                          float sliderPosProportional,
                                          float rotaryStartAngle,
                                          float rotaryEndAngle,
                                          juce::Slider& slider)
{
    auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height).reduced (12.0f, 10.0f);
    const auto radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto centre = bounds.getCentre();
    const auto stroke = juce::jmax (2.0f, radius * 0.08f);
    const auto arcRadius = radius - stroke;
    const auto endAngle = rotaryStartAngle + sliderPosProportional * (rotaryEndAngle - rotaryStartAngle);

    juce::Path backgroundArc;
    backgroundArc.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                                 rotaryStartAngle, rotaryEndAngle, true);

    g.setColour (juce::Colour (0xff242424));
    g.strokePath (backgroundArc, juce::PathStrokeType (stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    juce::Path valueArc;
    valueArc.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                            rotaryStartAngle, endAngle, true);

    g.setColour (accent().withAlpha (0.16f));
    g.strokePath (valueArc, juce::PathStrokeType (stroke + 4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (accent().withAlpha (0.94f));
    g.strokePath (valueArc, juce::PathStrokeType (stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const auto thumbRadius = stroke * 0.85f;
    juce::Point<float> thumbPoint (centre.x + arcRadius * std::sin (endAngle),
                                   centre.y - arcRadius * std::cos (endAngle));
    g.setColour (accentSoft().withAlpha (0.18f));
    g.fillEllipse (thumbPoint.x - thumbRadius - 3.0f, thumbPoint.y - thumbRadius - 3.0f,
                   (thumbRadius + 3.0f) * 2.0f, (thumbRadius + 3.0f) * 2.0f);
    g.setColour (juce::Colours::white.withAlpha (0.92f));
    g.fillEllipse (thumbPoint.x - thumbRadius, thumbPoint.y - thumbRadius, thumbRadius * 2.0f, thumbRadius * 2.0f);

    juce::ignoreUnused (slider);
}

juce::Colour background()  { return juce::Colour::fromString ("ff121212"); }
juce::Colour panel()       { return juce::Colour::fromRGB (26, 26, 26); }
juce::Colour panelAlt()    { return juce::Colour::fromRGB (22, 22, 22); }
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

void drawRecessedPanel (juce::Graphics& g, juce::Rectangle<float> area, float cornerSize)
{
    g.setColour (juce::Colour (0xff1A1A1A));
    g.fillRoundedRectangle (area, cornerSize);

    g.setColour (juce::Colours::black.withAlpha (0.34f));
    g.drawRoundedRectangle (area.reduced (1.0f), cornerSize - 1.0f, 2.0f);

    g.setColour (juce::Colours::white.withAlpha (0.035f));
    g.drawRoundedRectangle (area.reduced (2.0f), cornerSize - 2.0f, 1.0f);

    auto inner = area.reduced (3.0f);
    g.setColour (juce::Colours::black.withAlpha (0.28f));
    g.drawLine (inner.getX(), inner.getBottom(), inner.getRight(), inner.getBottom(), 1.5f);
    g.drawLine (inner.getRight(), inner.getY(), inner.getRight(), inner.getBottom(), 1.5f);
}

void drawOutline (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour strokeColour, float cornerSize)
{
    g.setColour (strokeColour);
    g.drawRoundedRectangle (area, cornerSize, 1.2f);
}
} // namespace Theme
