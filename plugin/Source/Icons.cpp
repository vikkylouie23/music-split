#include "Icons.h"

namespace
{
void recolourDrawableTree (juce::Drawable* drawable, juce::Colour colour)
{
    if (drawable == nullptr)
        return;

    if (auto* shape = dynamic_cast<juce::DrawableShape*> (drawable))
        shape->setFill (juce::FillType (colour));

    for (int index = 0; index < drawable->getNumChildComponents(); ++index)
        if (auto* child = dynamic_cast<juce::Drawable*> (drawable->getChildComponent (index)))
            recolourDrawableTree (child, colour);
}
} // namespace

namespace Icons
{
std::unique_ptr<juce::Drawable> recolouredIcon (const void* svgData, size_t svgDataSize, juce::Colour colour)
{
    auto drawable = juce::Drawable::createFromImageData (svgData, svgDataSize);
    if (drawable != nullptr)
        recolourDrawableTree (drawable.get(), colour);

    return drawable;
}

IconButton::IconButton (const juce::String& buttonName, const void* primarySvgData, size_t primarySvgSize)
    : juce::DrawableButton (buttonName, juce::DrawableButton::ImageOnButtonBackground),
      primaryData (primarySvgData),
      primarySize (primarySvgSize)
{
    jassert (primaryData != nullptr);
    setEdgeIndent (7);
}

void IconButton::setIconColours (juce::Colour normalColour, juce::Colour toggledColour)
{
    iconColour = normalColour;
    iconOnColour = toggledColour;
    refreshImages();
}

void IconButton::setAlternateIcon (const void* svgData, size_t svgSize)
{
    alternateData = svgData;
    alternateSize = svgSize;
    refreshImages();
}

void IconButton::setAlternateActive (bool shouldBeActive)
{
    if (shouldBeActive == alternateActive)
        return;

    alternateActive = shouldBeActive;
    refreshImages();
}

void IconButton::refreshImages()
{
    const auto currentData = alternateActive && alternateData != nullptr ? alternateData : primaryData;
    const auto currentSize = alternateActive && alternateData != nullptr ? alternateSize : primarySize;

    auto normal = recolouredIcon (currentData, currentSize, iconColour);
    auto over = recolouredIcon (currentData, currentSize, iconColour.brighter (0.22f));
    auto down = recolouredIcon (currentData, currentSize, iconColour.darker (0.18f));
    auto on = recolouredIcon (currentData, currentSize, iconOnColour);
    auto onOver = recolouredIcon (currentData, currentSize, iconOnColour.brighter (0.12f));
    auto onDown = recolouredIcon (currentData, currentSize, iconOnColour.darker (0.12f));
    auto disabled = recolouredIcon (currentData, currentSize, iconColour.withMultipliedAlpha (0.45f));

    setImages (normal.get(), over.get(), down.get(), disabled.get(),
               on.get(), onOver.get(), onDown.get(), disabled.get());
}
} // namespace Icons
