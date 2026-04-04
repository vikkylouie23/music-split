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
    const auto isTextOnly = static_cast<bool> (button.getProperties().getWithDefault ("textOnlyButton", false));
    const auto isEnabled = button.isEnabled();

    if (isTextOnly)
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

    if (! isEnabled)
        base = base.interpolatedWith (panel(), isPrimary ? 0.68f : 0.56f).withMultipliedAlpha (0.74f);

    juce::Path shadowPath;
    shadowPath.addRoundedRectangle (bounds.translated (0.0f, isStemMini ? 1.0f : 2.0f), cornerSize);
    juce::DropShadow ((isPrimary || isToggleOn ? accent() : juce::Colours::black).withAlpha (isEnabled ? ((isPrimary || isToggleOn) ? 0.07f : 0.10f)
                                                                                                          : 0.04f),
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

    if ((isPrimary || isToggleOn) && isEnabled)
    {
        auto selectionWash = bounds.reduced (1.5f);
        g.setColour (accent().withAlpha (isPrimary ? 0.11f : 0.08f));
        g.fillRoundedRectangle (selectionWash, cornerSize - 2.0f);
    }

    auto outlineBounds = button.getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (! isEnabled ? hairline().withAlpha (0.28f)
                             : (isPrimary || isToggleOn) ? focusRing().withAlpha (0.56f)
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
    if (! button.isEnabled())
        textColour = textColour.interpolatedWith (textMuted(), 0.55f).withMultipliedAlpha (0.50f);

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
    auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height).reduced (10.0f, 10.0f);
    const auto radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto centre = bounds.getCentre();
    const auto stroke = juce::jmax (2.4f, radius * 0.10f);
    const auto arcRadius = radius - stroke * 1.15f;
    const auto endAngle = rotaryStartAngle + sliderPosProportional * (rotaryEndAngle - rotaryStartAngle);

    g.setColour (panelRaised().interpolatedWith (panelAlt(), 0.55f));
    g.fillEllipse (bounds);
    g.setColour (hairline().withAlpha (0.72f));
    g.drawEllipse (bounds.reduced (0.5f), 1.0f);

    auto innerDisk = bounds.reduced (stroke * 1.2f);
    g.setColour (panelAlt().interpolatedWith (panel(), 0.55f));
    g.fillEllipse (innerDisk);

    juce::Path backgroundArc;
    backgroundArc.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                                 rotaryStartAngle, rotaryEndAngle, true);

    g.setColour (juce::Colours::white.withAlpha (0.10f));
    g.strokePath (backgroundArc, juce::PathStrokeType (stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    juce::Path valueArc;
    valueArc.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                            rotaryStartAngle, endAngle, true);

    g.setColour (accent().withAlpha (0.86f));
    g.strokePath (valueArc, juce::PathStrokeType (stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const auto thumbRadius = stroke * 0.72f;
    juce::Point<float> thumbPoint (centre.x + arcRadius * std::sin (endAngle),
                                   centre.y - arcRadius * std::cos (endAngle));
    g.setColour (accentSoft().withAlpha (0.92f));
    g.fillEllipse (thumbPoint.x - thumbRadius, thumbPoint.y - thumbRadius, thumbRadius * 2.0f, thumbRadius * 2.0f);

    g.setColour (textMuted().withAlpha (0.78f));
    g.setFont (bodyFont (9.5f));
    g.drawFittedText ("VOL",
                      innerDisk.withTrimmedTop (innerDisk.getHeight() * 0.18f).toNearestInt(),
                      juce::Justification::centredTop, 1);

    g.setColour (text());
    g.setFont (titleFont (14.0f));
    g.drawFittedText (juce::String (slider.getValue(), 0),
                      innerDisk.withTrimmedTop (innerDisk.getHeight() * 0.30f).toNearestInt(),
                      juce::Justification::centred, 1);
}

void StudioLookAndFeel::drawLinearSlider (juce::Graphics& g,
                                          int x, int y, int width, int height,
                                          float sliderPos, float minSliderPos, float maxSliderPos,
                                          const juce::Slider::SliderStyle style,
                                          juce::Slider& slider)
{
    if (style != juce::Slider::LinearHorizontal)
    {
        juce::LookAndFeel_V4::drawLinearSlider (g, x, y, width, height,
                                                sliderPos, minSliderPos, maxSliderPos,
                                                style, slider);
        return;
    }

    juce::ignoreUnused (minSliderPos, maxSliderPos, slider);

    auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height).reduced (8.0f, 4.0f);
    const auto trackHeight = 5.0f;
    auto track = juce::Rectangle<float> (bounds.getX(),
                                         bounds.getCentreY() - trackHeight * 0.5f,
                                         bounds.getWidth(),
                                         trackHeight);

    const auto knobRadius = 6.0f;
    const auto clampedSliderPos = juce::jlimit (track.getX(), track.getRight(), sliderPos);
    auto activeTrack = track.withWidth (juce::jmax (0.0f, clampedSliderPos - track.getX()));

    g.setColour (juce::Colours::black.withAlpha (0.20f));
    g.fillRoundedRectangle (track.translated (0.0f, 1.0f), trackHeight);

    g.setColour (juce::Colours::white.withAlpha (0.08f));
    g.fillRoundedRectangle (track, trackHeight);

    g.setColour (accentSoft().withAlpha (0.98f));
    g.fillRoundedRectangle (activeTrack, trackHeight);

    g.setColour (accent().withAlpha (0.16f));
    g.fillEllipse (clampedSliderPos - 12.0f, track.getCentreY() - 12.0f, 24.0f, 24.0f);

    g.setColour (accentSoft());
    g.fillEllipse (clampedSliderPos - knobRadius, track.getCentreY() - knobRadius,
                   knobRadius * 2.0f, knobRadius * 2.0f);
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
    g.setColour (juce::Colours::black.withAlpha (0.10f));
    g.fillRoundedRectangle (area.translated (0.0f, 2.0f), cornerSize);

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
