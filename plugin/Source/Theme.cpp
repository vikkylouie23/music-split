#include "Theme.h"

#include <cmath>

namespace Theme
{
StudioLookAndFeel::StudioLookAndFeel()
{
    setColour (juce::Slider::rotarySliderFillColourId, accent());
    setColour (juce::Slider::rotarySliderOutlineColourId, hairline());
}

void StudioLookAndFeel::drawButtonBackground (juce::Graphics& g,
                                              juce::Button& button,
                                              const juce::Colour& backgroundColour,
                                              bool shouldDrawButtonAsHighlighted,
                                              bool shouldDrawButtonAsDown)
{
    if (static_cast<bool> (button.getProperties().getWithDefault ("textOnlyButton", false)))
        return;

    auto bounds = button.getLocalBounds().toFloat().reduced (1.0f);
    const auto isStemMini = static_cast<bool> (button.getProperties().getWithDefault ("stemMiniButton", false));
    const auto cornerSize = isStemMini ? 12.0f : juce::jmin (20.0f, bounds.getHeight() * 0.48f);
    const auto isPrimary = static_cast<bool> (button.getProperties().getWithDefault ("primaryAction", false));
    const auto isToggleOn = button.getToggleState();

    auto base = backgroundColour;
    if (shouldDrawButtonAsDown)
        base = base.darker (0.05f);
    else if (shouldDrawButtonAsHighlighted)
        base = base.brighter (0.02f);

    if (isPrimary)
        base = panelRaised().interpolatedWith (accent(), 0.10f);
    else if (isToggleOn)
        base = panelRaised().interpolatedWith (accent(), 0.08f);

    juce::Path shadowPath;
    shadowPath.addRoundedRectangle (bounds.translated (0.0f, isStemMini ? 1.0f : 2.0f), cornerSize);
    juce::DropShadow ((isPrimary || isToggleOn ? accent() : juce::Colours::black).withAlpha ((isPrimary || isToggleOn) ? 0.07f : 0.10f),
                      isStemMini ? 8 : 10,
                      { 0, isStemMini ? 2 : 3 })
        .drawForPath (g, shadowPath);

    g.setColour (base);
    g.fillRoundedRectangle (bounds, cornerSize);

    if (isStemMini)
    {
        g.setColour (juce::Colours::black.withAlpha (0.18f));
        g.drawRoundedRectangle (bounds.reduced (1.0f), cornerSize - 1.0f, 1.0f);
    }

    if (isPrimary || isToggleOn)
    {
        auto selectionWash = bounds.reduced (1.5f);
        g.setColour (accent().withAlpha (isPrimary ? 0.11f : 0.08f));
        g.fillRoundedRectangle (selectionWash, cornerSize - 2.0f);
    }

    auto outlineBounds = button.getLocalBounds().toFloat().reduced (1.0f);
    g.setColour ((isPrimary || isToggleOn) ? focusRing().withAlpha (0.56f)
                                           : isStemMini ? juce::Colours::white.withAlpha (0.08f)
                                                        : hairline().withAlpha (0.64f));
    g.drawRoundedRectangle (outlineBounds, cornerSize, isPrimary ? 1.1f : 1.0f);
}

juce::Font StudioLookAndFeel::getTextButtonFont (juce::TextButton& button, int buttonHeight)
{
    if (static_cast<bool> (button.getProperties().getWithDefault ("textOnlyButton", false)))
        return bodyFont ((float) buttonHeight * 0.70f);

    if (static_cast<bool> (button.getProperties().getWithDefault ("stemMiniButton", false)))
        return titleFont ((float) buttonHeight * 0.52f);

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
    if (static_cast<bool> (button.getProperties().getWithDefault ("stemMiniButton", false)))
        bounds = bounds.translated (0, -1);
    g.setFont (getTextButtonFont (button, bounds.getHeight()));
    auto textColour = button.findColour (button.getToggleState() ? juce::TextButton::textColourOnId
                                                                 : juce::TextButton::textColourOffId);
    g.setColour (textColour.withMultipliedAlpha (static_cast<bool> (button.getProperties().getWithDefault ("stemMiniButton", false)) ? 1.0f : 0.98f));
    g.drawFittedText (button.getButtonText(),
                      bounds.reduced (static_cast<bool> (button.getProperties().getWithDefault ("stemMiniButton", false)) ? 4 : 8, 1),
                      juce::Justification::centred, 1);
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

    g.setColour (panel());
    g.strokePath (backgroundArc, juce::PathStrokeType (stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    juce::Path valueArc;
    valueArc.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                            rotaryStartAngle, endAngle, true);

    g.setColour (accent().withAlpha (0.08f));
    g.strokePath (valueArc, juce::PathStrokeType (stroke + 4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (accent().withAlpha (0.86f));
    g.strokePath (valueArc, juce::PathStrokeType (stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const auto thumbRadius = stroke * 0.85f;
    juce::Point<float> thumbPoint (centre.x + arcRadius * std::sin (endAngle),
                                   centre.y - arcRadius * std::cos (endAngle));
    g.setColour (accentSoft().withAlpha (0.10f));
    g.fillEllipse (thumbPoint.x - thumbRadius - 3.0f, thumbPoint.y - thumbRadius - 3.0f,
                   (thumbRadius + 3.0f) * 2.0f, (thumbRadius + 3.0f) * 2.0f);
    g.setColour (juce::Colours::white.withAlpha (0.92f));
    g.fillEllipse (thumbPoint.x - thumbRadius, thumbPoint.y - thumbRadius, thumbRadius * 2.0f, thumbRadius * 2.0f);

    juce::ignoreUnused (slider);
}

juce::Colour background()  { return juce::Colour::fromRGB (12, 14, 18); }
juce::Colour panel()       { return juce::Colour::fromRGB (24, 28, 34); }
juce::Colour panelAlt()    { return juce::Colour::fromRGB (19, 23, 29); }
juce::Colour panelRaised() { return juce::Colour::fromRGB (31, 36, 44); }
juce::Colour accent()      { return juce::Colour::fromRGB (0, 229, 255); }
juce::Colour accentSoft()  { return juce::Colour::fromRGB (156, 244, 255); }
juce::Colour danger()      { return juce::Colour::fromRGB (255, 126, 146); }
juce::Colour text()        { return juce::Colour::fromRGB (236, 241, 247); }
juce::Colour textMuted()   { return juce::Colour::fromRGB (142, 153, 167); }
juce::Colour hairline()    { return juce::Colour::fromRGB (66, 79, 94).withAlpha (0.92f); }
juce::Colour focusRing()   { return accent().interpolatedWith (juce::Colours::white, 0.18f); }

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
    juce::Path panelShadow;
    panelShadow.addRoundedRectangle (area.translated (0.0f, 2.0f), cornerSize);
    juce::DropShadow (juce::Colours::black.withAlpha (0.10f), 10, { 0, 3 }).drawForPath (g, panelShadow);

    g.setColour (fillColour);
    g.fillRoundedRectangle (area, cornerSize);

    auto innerFrame = area.reduced (2.0f);
    g.setColour (juce::Colours::white.withAlpha (0.04f));
    g.drawRoundedRectangle (innerFrame, cornerSize - 1.5f, 1.0f);
}

void drawRecessedPanel (juce::Graphics& g, juce::Rectangle<float> area, float cornerSize)
{
    g.setColour (panel());
    g.fillRoundedRectangle (area, cornerSize);

    g.setColour (hairline().withAlpha (0.56f));
    g.drawRoundedRectangle (area.reduced (0.5f), cornerSize, 1.0f);
}

void drawOutline (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour strokeColour, float cornerSize)
{
    g.setColour (strokeColour);
    g.drawRoundedRectangle (area, cornerSize, 1.0f);
}
} // namespace Theme
