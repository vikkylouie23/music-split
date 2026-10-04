#include "Theme.h"

#include <BinaryData.h>

#include <cmath>

namespace Theme
{
StudioLookAndFeel::StudioLookAndFeel()
{
    setColour (juce::Slider::rotarySliderFillColourId, accent());
    setColour (juce::Slider::rotarySliderOutlineColourId, hairline());

    setColour (juce::ComboBox::backgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::ComboBox::textColourId, text());
    setColour (juce::ComboBox::arrowColourId, textMuted());

    setColour (juce::ToggleButton::textColourId, text());
    setColour (juce::ToggleButton::tickColourId, accent());
    setColour (juce::ToggleButton::tickDisabledColourId, textMuted().withAlpha (0.5f));

    setColour (juce::PopupMenu::backgroundColourId, panelRaised());
    setColour (juce::PopupMenu::textColourId, text());
    setColour (juce::PopupMenu::headerTextColourId, textMuted());
    setColour (juce::PopupMenu::highlightedBackgroundColourId, accent().withAlpha (0.16f));
    setColour (juce::PopupMenu::highlightedTextColourId, text());

    setColour (juce::ProgressBar::backgroundColourId, juce::Colours::white.withAlpha (0.08f));
    setColour (juce::ProgressBar::foregroundColourId, accent());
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
        base = base.darker (0.10f);
    else if (shouldDrawButtonAsHighlighted)
        base = base.brighter (0.05f);

    if (isPrimary)
        base = panelRaised().interpolatedWith (accent(), 0.14f);
    else if (isToggleOn)
        base = panelRaised().interpolatedWith (accent(), 0.12f);

    if (! isEnabled)
        base = base.interpolatedWith (panel(), isPrimary ? 0.68f : 0.56f).withMultipliedAlpha (0.74f);

    juce::Path shadowPath;
    shadowPath.addRoundedRectangle (bounds.translated (0.0f, isStemMini ? 1.0f : 2.0f), cornerSize);
    juce::DropShadow ((isPrimary || isToggleOn ? accent() : juce::Colours::black).withAlpha (isEnabled ? ((isPrimary || isToggleOn) ? 0.10f : 0.14f)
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
        g.setColour (accent().withAlpha (isPrimary ? 0.16f : 0.12f));
        g.fillRoundedRectangle (selectionWash, cornerSize - 2.0f);
    }

    auto outlineBounds = button.getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (! isEnabled ? hairline().withAlpha (0.28f)
                             : (isPrimary || isToggleOn) ? focusRing().withAlpha (0.62f)
                                                         : isStemMini ? juce::Colours::white.withAlpha (0.10f)
                                                                      : hairline().withAlpha (0.80f));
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

void StudioLookAndFeel::drawComboBox (juce::Graphics& g,
                                      int width, int height, bool isButtonDown,
                                      int buttonX, int buttonY, int buttonW, int buttonH,
                                      juce::ComboBox& box)
{
    juce::ignoreUnused (isButtonDown, buttonX, buttonY, buttonW, buttonH);

    auto bounds = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (0.5f);
    const auto cornerSize = juce::jmin (12.0f, bounds.getHeight() * 0.42f);
    const auto isEnabled = box.isEnabled();

    auto fill = panelAlt().interpolatedWith (panelRaised(), 0.45f);
    if (! isEnabled)
        fill = fill.interpolatedWith (panel(), 0.5f).withMultipliedAlpha (0.7f);

    g.setColour (fill);
    g.fillRoundedRectangle (bounds, cornerSize);

    g.setColour (! isEnabled ? hairline().withAlpha (0.35f)
                             : box.hasKeyboardFocus (true) ? focusRing().withAlpha (0.62f)
                                                           : hairline().withAlpha (0.85f));
    g.drawRoundedRectangle (bounds, cornerSize, 1.0f);

    const auto centreY = bounds.getCentreY();
    const auto caretTipX = bounds.getRight() - 11.0f;
    juce::Path caret;
    caret.startNewSubPath (caretTipX - 4.6f, centreY - 2.4f);
    caret.lineTo (caretTipX, centreY + 2.4f);
    caret.lineTo (caretTipX + 4.6f, centreY - 2.4f);

    g.setColour (! isEnabled ? textMuted().withAlpha (0.4f) : textMuted());
    g.strokePath (caret, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

juce::Font StudioLookAndFeel::getComboBoxFont (juce::ComboBox&)
{
    return mediumFont (14.0f);
}

void StudioLookAndFeel::drawToggleButton (juce::Graphics& g,
                                          juce::ToggleButton& button,
                                          bool shouldDrawButtonAsHighlighted,
                                          bool shouldDrawButtonAsDown)
{
    juce::ignoreUnused (shouldDrawButtonAsDown);

    const auto isEnabled = button.isEnabled();
    const auto isOn = button.getToggleState();
    auto bounds = button.getLocalBounds().toFloat();

    const auto trackWidth = 40.0f;
    const auto trackHeight = juce::jmin (22.0f, bounds.getHeight());
    auto track = juce::Rectangle<float> (bounds.getX(),
                                         bounds.getCentreY() - trackHeight * 0.5f,
                                         trackWidth,
                                         trackHeight);

    auto trackColour = isOn ? accent().withAlpha (0.92f)
                            : panelRaised().interpolatedWith (juce::Colours::white, 0.14f);
    if (shouldDrawButtonAsHighlighted && isEnabled)
        trackColour = trackColour.brighter (0.08f);
    if (! isEnabled)
        trackColour = trackColour.withMultipliedAlpha (0.45f);

    g.setColour (trackColour);
    g.fillRoundedRectangle (track, trackHeight * 0.5f);

    const auto knobSize = trackHeight - 6.0f;
    const auto knobX = isOn ? track.getRight() - knobSize - 3.0f : track.getX() + 3.0f;
    g.setColour ((isOn ? juce::Colours::white : juce::Colours::white.withAlpha (0.92f)).withMultipliedAlpha (isEnabled ? 1.0f : 0.45f));
    g.fillEllipse (knobX, track.getCentreY() - knobSize * 0.5f, knobSize, knobSize);

    auto textArea = bounds.withTrimmedLeft ((int) (trackWidth + 10.0f));
    auto labelColour = button.findColour (juce::ToggleButton::textColourId);
    if (! isEnabled)
        labelColour = labelColour.withMultipliedAlpha (0.45f);

    g.setColour (labelColour);
    g.setFont (bodyFont (13.5f));
    g.drawFittedText (button.getButtonText(), textArea.toNearestInt(), juce::Justification::centredLeft, 1);
}

void StudioLookAndFeel::drawProgressBar (juce::Graphics& g,
                                         juce::ProgressBar& bar,
                                         int width, int height,
                                         double progress,
                                         const juce::String& textToShow)
{
    juce::ignoreUnused (bar);

    auto bounds = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height);
    const auto showText = textToShow.isNotEmpty() && bounds.getHeight() >= 26.0f;
    auto trackArea = showText ? bounds.withTrimmedBottom (bounds.getHeight() * 0.5f) : bounds;
    const auto barHeight = juce::jmin (8.0f, trackArea.getHeight());
    auto track = juce::Rectangle<float> (trackArea.getX(),
                                         trackArea.getCentreY() - barHeight * 0.5f,
                                         trackArea.getWidth(),
                                         barHeight);

    g.setColour (juce::Colours::white.withAlpha (0.08f));
    g.fillRoundedRectangle (track, barHeight * 0.5f);

    if (progress >= 0.0 && progress <= 1.0)
    {
        const auto fillWidth = juce::jmax (barHeight, track.getWidth() * (float) progress);
        g.setColour (accent());
        g.fillRoundedRectangle (juce::Rectangle<float> (track.getX(), track.getY(), fillWidth, barHeight), barHeight * 0.5f);
    }

    if (showText)
    {
        g.setColour (textMuted().withAlpha (0.9f));
        g.setFont (mediumFont (11.5f));
        g.drawText (textToShow, bounds.toNearestInt().withTrimmedTop ((int) (bounds.getHeight() * 0.5f)),
                    juce::Justification::centred, true);
    }
}

juce::Font StudioLookAndFeel::getPopupMenuFont()
{
    return bodyFont (14.0f);
}

juce::Colour background()  { return juce::Colour::fromRGB (12, 14, 18); }
juce::Colour panel()       { return juce::Colour::fromRGB (25, 29, 36); }
juce::Colour panelAlt()    { return juce::Colour::fromRGB (17, 21, 27); }
juce::Colour panelRaised() { return juce::Colour::fromRGB (36, 42, 52); }
juce::Colour accent()      { return juce::Colour::fromRGB (0, 229, 255); }
juce::Colour accentSoft()  { return juce::Colour::fromRGB (156, 244, 255); }
juce::Colour danger()      { return juce::Colour::fromRGB (255, 126, 146); }
juce::Colour text()        { return juce::Colour::fromRGB (236, 241, 247); }
juce::Colour textMuted()   { return juce::Colour::fromRGB (152, 163, 178); }
juce::Colour hairline()    { return juce::Colour::fromRGB (84, 98, 114).withAlpha (0.95f); }
juce::Colour focusRing()   { return accent().interpolatedWith (juce::Colours::white, 0.18f); }

juce::Colour stemColour (const juce::String& stemName)
{
    const auto name = stemName.toUpperCase();

    if (name.contains ("LEAD"))
        return juce::Colour::fromRGB (255, 201, 77);    // amber
    if (name.contains ("RHYTHM"))
        return juce::Colour::fromRGB (46, 230, 168);    // mint
    if (name.contains ("DRUM"))
        return juce::Colour::fromRGB (255, 107, 122);   // coral
    if (name.contains ("BASS"))
        return juce::Colour::fromRGB (167, 139, 250);   // violet
    if (name.contains ("VOCAL"))
        return juce::Colour::fromRGB (110, 178, 255);   // blue
    if (name.contains ("GUITAR"))
        return juce::Colour::fromRGB (255, 214, 112);   // warm gold for the generic guitar stem
    if (name.contains ("OTHER"))
        return juce::Colour::fromRGB (148, 163, 184);   // slate

    return accent();
}

namespace
{
juce::Typeface::Ptr interTypeface (int weight)
{
    switch (weight)
    {
        case 1:  { static auto medium  = juce::Typeface::createSystemTypefaceFor (BinaryData::InterMedium_ttf,   BinaryData::InterMedium_ttfSize);   return medium; }
        case 2:  { static auto semiBold = juce::Typeface::createSystemTypefaceFor (BinaryData::InterSemiBold_ttf, BinaryData::InterSemiBold_ttfSize); return semiBold; }
        case 3:  { static auto bold    = juce::Typeface::createSystemTypefaceFor (BinaryData::InterBold_ttf,     BinaryData::InterBold_ttfSize);     return bold; }
        default: { static auto regular = juce::Typeface::createSystemTypefaceFor (BinaryData::InterRegular_ttf,  BinaryData::InterRegular_ttfSize);  return regular; }
    }
}

juce::Font interFont (float size, int weight)
{
    return juce::Font (juce::FontOptions (interTypeface (weight)).withHeight (size));
}
} // namespace

juce::Font headlineFont (float size) { return interFont (size, 3); }
juce::Font titleFont    (float size) { return interFont (size, 2); }
juce::Font mediumFont   (float size) { return interFont (size, 1); }
juce::Font bodyFont     (float size) { return interFont (size, 0); }

void drawPanel (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour fillColour, float cornerSize)
{
    g.setColour (juce::Colours::black.withAlpha (0.10f));
    g.fillRoundedRectangle (area.translated (0.0f, 2.0f), cornerSize);

    g.setColour (fillColour);
    g.fillRoundedRectangle (area, cornerSize);

    auto innerFrame = area.reduced (2.0f);
    g.setColour (juce::Colours::white.withAlpha (0.05f));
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
