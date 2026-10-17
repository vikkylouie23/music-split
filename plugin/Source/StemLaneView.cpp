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
    volumeSlider.setRange (0.0, 1.5, 0.01);
    volumeSlider.setValue (1.0, juce::dontSendNotification);
    volumeSlider.setTooltip (Strings::tr ("Stem volume (0-150%)."));
    volumeSlider.setColour (juce::Slider::trackColourId, Theme::accentSoft());
    volumeSlider.setColour (juce::Slider::backgroundColourId, juce::Colours::white.withAlpha (0.08f));
    volumeSlider.setColour (juce::Slider::thumbColourId, Theme::accentSoft());
    volumeSlider.setMouseDragSensitivity (140);
    volumeSlider.onValueChange = [this]
    {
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
    auto bounds = getLocalBounds().reduced (18, 12);
    auto leftColumnWidth = juce::jmin (240, juce::jmax (188, bounds.getWidth() / 3));
    auto leftColumn = bounds.removeFromLeft (leftColumnWidth);
    bounds.removeFromLeft (12);

    constexpr int titleHeight = 20;
    constexpr int fileHeight = 16;
    constexpr int buttonHeight = 26;
    constexpr int buttonWidth = 44;
    constexpr int compactGap = 4;
    constexpr int controlGap = 8;

    stemNameLabel.setBounds (leftColumn.removeFromTop (titleHeight));
    leftColumn.removeFromTop (compactGap);
    stemFileLabel.setBounds (leftColumn.removeFromTop (fileHeight));

    auto buttonRow = leftColumn.removeFromBottom (buttonHeight);
    soloButton.setBounds (buttonRow.removeFromLeft (buttonWidth));
    buttonRow.removeFromLeft (controlGap);
    muteButton.setBounds (buttonRow.removeFromLeft (buttonWidth));
    buttonRow.removeFromLeft (controlGap);
    dragHandle->setBounds (buttonRow.removeFromRight (buttonWidth));
    buttonRow.removeFromRight (controlGap);
    volumeSlider.setBounds (buttonRow);

    waveformView.setBounds (bounds.reduced (0, 2));
}

void StemLaneView::paint (juce::Graphics& g)
{
    auto outerBounds = getLocalBounds().toFloat().reduced (6.0f, 6.0f);
    const auto cornerSize = 20.0f;
    g.setColour ((selected ? Theme::accent() : juce::Colours::black).withAlpha (selected ? 0.08f : 0.12f));
    g.fillRoundedRectangle (outerBounds.translated (0.0f, 2.0f), cornerSize);

    g.setColour (selected ? Theme::panelRaised().interpolatedWith (stemColourCode, 0.10f)
                          : Theme::panel());
    g.fillRoundedRectangle (outerBounds, cornerSize);

    if (selected)
    {
        auto selectionWash = outerBounds.reduced (1.5f);
        g.setColour (stemColourCode.withAlpha (0.12f));
        g.fillRoundedRectangle (selectionWash, cornerSize - 2.0f);
    }

    if (stemColourCode.isTransparent())
    {
        g.setColour (selected ? Theme::focusRing().withAlpha (0.60f) : Theme::hairline().withAlpha (0.70f));
    }
    else
    {
        // Tint the lane border toward the stem colour so the coding reads even
        // when the lane is idle, and strongly when selected.
        const auto baseBorder = selected ? stemColourCode.withAlpha (0.72f)
                                         : Theme::hairline().interpolatedWith (stemColourCode, 0.34f).withAlpha (0.90f);
        g.setColour (baseBorder);
    }
    g.drawRoundedRectangle (outerBounds, cornerSize, 1.0f);

    if (! stemColourCode.isTransparent())
    {
        auto indicator = juce::Rectangle<float> (outerBounds.getX() + 9.0f,
                                                 outerBounds.getCentreY() - 17.0f,
                                                 4.0f,
                                                 34.0f);
        g.setColour (stemColourCode.withAlpha (selected ? 0.95f : 0.60f));
        g.fillRoundedRectangle (indicator, 2.0f);
    }
}

void StemLaneView::mouseDown (const juce::MouseEvent& event)
{
    if (onSelectionRequested != nullptr)
        onSelectionRequested (event.mods);
}

void StemLaneView::setVolume (double newVolume)
{
    volumeSlider.setValue (juce::jlimit (0.0, 1.5, newVolume), juce::dontSendNotification);
}

double StemLaneView::getVolume() const noexcept
{
    return volumeSlider.getValue();
}

void StemLaneView::setStemName (juce::String newName)
{
    stemName = std::move (newName);
    stemNameLabel.setText (stemName, juce::dontSendNotification);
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
