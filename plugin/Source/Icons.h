#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace Icons
{
// Parses embedded SVG data and recolours every filled shape so callers can
// theme one asset in any colour. All bundled icons are fill-only by design;
// stroke-based SVGs would not survive the recolour pass.
std::unique_ptr<juce::Drawable> recolouredIcon (const void* svgData, size_t svgDataSize, juce::Colour colour);

class IconButton final : public juce::DrawableButton
{
public:
    IconButton (const juce::String& buttonName, const void* primarySvgData, size_t primarySvgSize);

    // Icon colours for the normal and toggled states; hover/press variants are derived.
    void setIconColours (juce::Colour normalColour, juce::Colour toggledColour);

    // Optional second icon (e.g. play/pause) shown while the alternate is active.
    void setAlternateIcon (const void* svgData, size_t svgSize);
    void setAlternateActive (bool shouldBeActive);

private:
    void refreshImages();

    const void* primaryData = nullptr;
    size_t primarySize = 0;
    const void* alternateData = nullptr;
    size_t alternateSize = 0;
    bool alternateActive = false;
    juce::Colour iconColour { juce::Colours::white };
    juce::Colour iconOnColour { juce::Colours::white };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (IconButton)
};
} // namespace Icons
