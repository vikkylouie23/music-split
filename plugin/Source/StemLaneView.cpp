#include "StemLaneView.h"
#include "Strings.h"
#include "Theme.h"

namespace
{
class FileDragHandle final : public juce::Component
{
public:
    std::function<void()> onDragRequested;

    void setFile (const juce::File& file)
    {
        dragFile = file;
        setVisible (dragFile.existsAsFile());
        repaint();
    }

    void clear()
    {
        dragFile = juce::File();
        dragStarted = false;
        setVisible (false);
    }

    void paint (juce::Graphics& g) override
    {
        auto bounds = getLocalBounds().toFloat().reduced (1.0f);
        constexpr float cornerSize = 12.0f;
        g.setColour (Theme::panel());
        g.fillRoundedRectangle (bounds, cornerSize);
        if (dragFile.existsAsFile())
        {
            g.setColour (Theme::accent().withAlpha (0.08f));
            g.fillRoundedRectangle (bounds.reduced (1.5f), cornerSize - 1.5f);
        }
        g.setColour (dragFile.existsAsFile() ? Theme::focusRing().withAlpha (0.46f) : Theme::hairline().withAlpha (0.64f));
        g.drawRoundedRectangle (bounds, cornerSize, 1.0f);

        juce::Path icon;
        auto iconArea = bounds.reduced (juce::jmax (8.0f, bounds.getWidth() * 0.24f),
                                        juce::jmax (7.0f, bounds.getHeight() * 0.30f));
        const auto centreY = iconArea.getCentreY();
        const auto shaftStart = iconArea.getX() + 1.5f;
        const auto shaftEnd = iconArea.getRight() - 5.0f;
        icon.startNewSubPath (shaftStart, centreY);
        icon.lineTo (shaftEnd, centreY);
        icon.startNewSubPath (shaftEnd - 3.5f, centreY - 3.5f);
        icon.lineTo (shaftEnd, centreY);
        icon.lineTo (shaftEnd - 3.5f, centreY + 3.5f);

        g.setColour (Theme::accentSoft().withAlpha (dragFile.existsAsFile() ? 0.90f : 0.42f));
        g.strokePath (icon, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        dragStarted = false;
        juce::ignoreUnused (event);
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        if (dragStarted || ! dragFile.existsAsFile())
            return;

        if (event.getDistanceFromDragStart() < 4)
            return;

        dragStarted = true;

        if (onDragRequested != nullptr)
            onDragRequested();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        dragStarted = false;
    }

private:
    juce::File dragFile;
    bool dragStarted = false;
};

void styleLaneLabel (juce::Label& label, float size, juce::Colour colour, juce::Justification justification)
{
    label.setFont (Theme::bodyFont (size));
    label.setColour (juce::Label::textColourId, colour);
    label.setJustificationType (justification);
}

void styleTrackButton (juce::TextButton& button, juce::Colour fill, juce::Colour text)
{
    button.setColour (juce::TextButton::buttonColourId, fill);
    button.setColour (juce::TextButton::buttonOnColourId, fill.brighter (0.08f));
    button.setColour (juce::TextButton::textColourOffId, text);
    button.setColour (juce::TextButton::textColourOnId, text);
}
} // namespace

StemLaneView::StemLaneView()
{
    setOpaque (false);
    styleLaneLabel (stemNameLabel, 16.0f, Theme::text(), juce::Justification::centredLeft);
    styleLaneLabel (stemFileLabel, 12.5f, Theme::textMuted(), juce::Justification::centredLeft);

    stemNameLabel.setText ("Stem", juce::dontSendNotification);
    stemFileLabel.setText ("No file loaded", juce::dontSendNotification);
    dragHandle = std::make_unique<FileDragHandle>();
    stemNameLabel.setInterceptsMouseClicks (false, false);
    stemFileLabel.setInterceptsMouseClicks (false, false);
    waveformView.setWaveformAppearance (Theme::accent(), 0.82f, 0.88f);
    waveformView.setShowContainerChrome (false);
    waveformView.setShowOutline (false);
    waveformView.setPlayheadGlowEnabled (false);
    waveformView.setInterceptsMouseClicks (false, false);

    addAndMakeVisible (stemNameLabel);
    addAndMakeVisible (stemFileLabel);
    addAndMakeVisible (soloButton);
    addAndMakeVisible (muteButton);
    addAndMakeVisible (volumeSlider);
    addAndMakeVisible (*dragHandle);
    addAndMakeVisible (waveformView);
    soloButton.getProperties().set ("stemMiniButton", true);
    muteButton.getProperties().set ("stemMiniButton", true);

    volumeSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    volumeSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    volumeSlider.setDoubleClickReturnValue (true, 1.0);
    volumeSlider.setRange (0.0, 1.5, 0.01);
    volumeSlider.setValue (1.0, juce::dontSendNotification);
    volumeSlider.setTooltip (Strings::tr ("Stem volume (0-150%)."));
    volumeSlider.setColour (juce::Slider::trackColourId, Theme::accentSoft());
    volumeSlider.setColour (juce::Slider::backgroundColourId, juce::Colours::white.withAlpha (0.08f));
    volumeSlider.setColour (juce::Slider::thumbColourId, Theme::accentSoft());
    volumeSlider.setMouseDragSensitivity (140);
    volumeSlider.onValueChange = [this]
    {
        repaint();
        if (onVolumeChanged != nullptr)
            onVolumeChanged (volumeSlider.getValue());
    };

    soloButton.onClick = [this]
    {
        soloed = soloButton.getToggleState();
        refreshButtonAppearance();
        if (onSoloChanged != nullptr)
            onSoloChanged (soloed);
    };
    muteButton.onClick = [this]
    {
        muted = muteButton.getToggleState();
        refreshButtonAppearance();
        if (onMuteChanged != nullptr)
            onMuteChanged (muted);
    };

    soloButton.setClickingTogglesState (true);
    muteButton.setClickingTogglesState (true);
    refreshButtonAppearance();

    static_cast<FileDragHandle&> (*dragHandle).onDragRequested = [this]
    {
        if (onDragRequested != nullptr)
            onDragRequested();
    };
}

StemLaneView::~StemLaneView() = default;

void StemLaneView::resized()
{
    auto row = getLocalBounds().reduced (14, 0);
    stemNameLabel.setBounds (row.removeFromLeft (88));
    stemFileLabel.setVisible (false);
    soloButton.setBounds (row.removeFromLeft (36).withSizeKeepingCentre (34, 32));
    muteButton.setBounds (row.removeFromLeft (36).withSizeKeepingCentre (34, 32));
    dragHandle->setBounds (row.removeFromRight (40).withSizeKeepingCentre (36, 30));
    row.removeFromRight (52);
    volumeSlider.setBounds (row.removeFromRight (juce::jlimit (94, 158, getWidth() / 8)));
    waveformView.setBounds (row);
}

void StemLaneView::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (selected ? Theme::panel().interpolatedWith (stemColourCode, 0.11f) : Theme::panel());
    g.fillRoundedRectangle (bounds, 7.0f);
    g.setColour (stemColourCode);
    if (selected)
        g.drawRoundedRectangle (bounds, 7.0f, 1.0f);
    g.fillRoundedRectangle (7.f, bounds.getCentreY() - 14.f, 3.f, 28.f, 1.5f);
    g.setColour (Theme::textMuted());
    g.setFont (Theme::mediumFont (13.f));
    g.drawText (juce::String (juce::roundToInt (100 * volumeSlider.getValue())) + "%",
                getLocalBounds().withTrimmedRight (54).removeFromRight (52), juce::Justification::centred);
}

void StemLaneView::mouseDown (const juce::MouseEvent& event)
{
    if (onSelectionRequested != nullptr)
        onSelectionRequested (event.mods);
}

void StemLaneView::setVolume (double newVolume)
{
    repaint();
    volumeSlider.setValue (juce::jlimit (0.0, 1.5, newVolume), juce::dontSendNotification);
}

double StemLaneView::getVolume() const noexcept
{
    return volumeSlider.getValue();
}

void StemLaneView::setStemName (juce::String newName)
{
    stemName = std::move (newName);
    stemNameLabel.setText (Strings::tr (stemName.replaceCharacter ('_', ' ')), juce::dontSendNotification);
    stemFileLabel.setText (currentStemFile.existsAsFile() ? currentStemFile.getFileName() : "No file loaded",
                           juce::dontSendNotification);

    stemColourCode = Theme::stemColour (stemName);
    waveformView.setWaveformAppearance (stemColourCode, 0.72f, 0.86f);
    repaint();
}

void StemLaneView::setStemFile (const juce::File& file)
{
    if (currentStemFile == file)
        return;

    currentStemFile = file;
    stemFileLabel.setText (file.existsAsFile() ? file.getFileName() : "No file loaded", juce::dontSendNotification);
    static_cast<FileDragHandle&> (*dragHandle).setFile (file);
    waveformView.setFile (file);
}

void StemLaneView::clearStem()
{
    currentStemFile = juce::File();
    stemName.clear();
    stemColourCode = juce::Colours::transparentBlack;
    stemNameLabel.setText ("Stem", juce::dontSendNotification);
    stemFileLabel.setText ("No file loaded", juce::dontSendNotification);
    soloed = false;
    muted = false;
    soloButton.setToggleState (false, juce::dontSendNotification);
    muteButton.setToggleState (false, juce::dontSendNotification);
    refreshButtonAppearance();
    static_cast<FileDragHandle&> (*dragHandle).clear();
    waveformView.clear();
}

void StemLaneView::setPlayheadSeconds (double seconds, double durationSeconds)
{
    waveformView.setPlayheadSeconds (seconds, durationSeconds);
}

void StemLaneView::setSoloState (bool shouldSolo)
{
    soloed = shouldSolo;
    soloButton.setToggleState (soloed, juce::dontSendNotification);
    refreshButtonAppearance();
}

void StemLaneView::setMuteState (bool shouldMute)
{
    muted = shouldMute;
    muteButton.setToggleState (muted, juce::dontSendNotification);
    refreshButtonAppearance();
}

void StemLaneView::setSelectedState (bool shouldSelect)
{
    if (selected == shouldSelect)
        return;

    selected = shouldSelect;
    repaint();
}

bool StemLaneView::isSelected() const noexcept
{
    return selected;
}

const juce::String& StemLaneView::getStemName() const noexcept
{
    return stemName;
}

void StemLaneView::refreshButtonAppearance()
{
    const auto idleFill = Theme::panelRaised().interpolatedWith (Theme::panel(), 0.55f);
    const auto soloFill = stemColourCode.isTransparent()
                              ? Theme::accent().withAlpha (0.85f)
                              : stemColourCode.withAlpha (0.88f);
    styleTrackButton (soloButton,
                      soloed ? soloFill : idleFill,
                      soloed ? juce::Colours::black : Theme::text().withAlpha (0.86f));
    styleTrackButton (muteButton,
                      muted ? Theme::panelRaised().interpolatedWith (Theme::danger(), 0.16f) : idleFill,
                      muted ? Theme::text() : Theme::text().withAlpha (0.86f));
    soloButton.setButtonText ("S");
    muteButton.setButtonText ("M");
    dragHandle->repaint();
}
