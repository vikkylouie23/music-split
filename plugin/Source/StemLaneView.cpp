#include "StemLaneView.h"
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
        g.setColour (Theme::panel().brighter (isMouseOver() ? 0.10f : 0.04f));
        g.fillRoundedRectangle (bounds, 7.0f);
        g.setColour (Theme::accent().withAlpha (dragFile.existsAsFile() ? 0.42f : 0.12f));
        g.drawRoundedRectangle (bounds, 7.0f, 1.0f);

        juce::Path icon;
        auto iconArea = bounds.reduced (7.0f);
        icon.startNewSubPath (iconArea.getX(), iconArea.getCentreY());
        icon.lineTo (iconArea.getRight() - 5.0f, iconArea.getCentreY());
        icon.lineTo (iconArea.getRight() - 9.0f, iconArea.getCentreY() - 4.0f);
        icon.startNewSubPath (iconArea.getRight() - 5.0f, iconArea.getCentreY());
        icon.lineTo (iconArea.getRight() - 9.0f, iconArea.getCentreY() + 4.0f);
        icon.startNewSubPath (iconArea.getX() + 2.0f, iconArea.getBottom() - 2.0f);
        icon.lineTo (iconArea.getX() + 2.0f, iconArea.getY() + 2.0f);
        icon.lineTo (iconArea.getX() + 8.0f, iconArea.getY() + 2.0f);

        g.setColour (Theme::accentSoft().withAlpha (dragFile.existsAsFile() ? 0.95f : 0.25f));
        g.strokePath (icon, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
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
    setOpaque (true);
    styleLaneLabel (stemNameLabel, 12.5f, Theme::accentSoft(), juce::Justification::centredLeft);
    styleLaneLabel (stemFileLabel, 11.0f, Theme::textMuted(), juce::Justification::centredLeft);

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
    addAndMakeVisible (*dragHandle);
    addAndMakeVisible (waveformView);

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
    auto bounds = getLocalBounds().reduced (12, 10);
    auto leftColumn = bounds.removeFromLeft (228);
    stemNameLabel.setBounds (leftColumn.removeFromTop (18));
    leftColumn.removeFromTop (4);
    stemFileLabel.setBounds (leftColumn.removeFromTop (16));
    leftColumn.removeFromTop (8);
    auto buttonRow = leftColumn.removeFromTop (24);
    soloButton.setBounds (buttonRow.removeFromLeft (34));
    buttonRow.removeFromLeft (8);
    muteButton.setBounds (buttonRow.removeFromLeft (34));
    buttonRow.removeFromLeft (10);
    dragHandle->setBounds (buttonRow.removeFromLeft (30));
    waveformView.setBounds (bounds);
}

void StemLaneView::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    g.setColour (selected ? Theme::panelAlt().brighter (0.08f) : Theme::panelAlt());
    g.fillRect (bounds);
    g.setColour (selected ? Theme::accent().withAlpha (0.18f) : juce::Colours::white.withAlpha (0.04f));
    g.drawLine (bounds.getX() + 198.0f, bounds.getY() + 10.0f, bounds.getX() + 198.0f, bounds.getBottom() - 10.0f, 1.0f);
    g.setColour (selected ? Theme::accentSoft().withAlpha (0.46f) : juce::Colours::white.withAlpha (0.03f));
    g.drawRect (bounds.toNearestInt(), 1);

    if (selected)
    {
        g.setColour (Theme::accent().withAlpha (0.12f));
        g.fillRect (juce::Rectangle<float> (bounds.getX(), bounds.getY(), 3.0f, bounds.getHeight()));
    }
}

void StemLaneView::mouseDown (const juce::MouseEvent& event)
{
    if (onSelectionRequested != nullptr)
        onSelectionRequested (event.mods);
}

void StemLaneView::setStemName (juce::String newName)
{
    stemName = std::move (newName);
    stemNameLabel.setText (stemName, juce::dontSendNotification);

    const auto upper = stemName.toUpperCase();
    if (upper.contains ("RHYTHM"))
        waveformView.setWaveformAppearance (Theme::accent(), 0.60f, 0.72f);
    else if (upper.contains ("LEAD"))
        waveformView.setWaveformAppearance (Theme::accentSoft(), 0.88f, 0.94f);
    else
        waveformView.setWaveformAppearance (Theme::accent(), 0.76f, 0.86f);
}

void StemLaneView::setStemFile (const juce::File& file)
{
    if (currentStemFile == file)
        return;

    currentStemFile = file;
    stemFileLabel.setText (file.getFileName(), juce::dontSendNotification);
    static_cast<FileDragHandle&> (*dragHandle).setFile (file);
    waveformView.setFile (file);
}

void StemLaneView::clearStem()
{
    currentStemFile = juce::File();
    stemName.clear();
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
    styleTrackButton (soloButton,
                      soloed ? Theme::accentSoft() : Theme::panel(),
                      soloed ? juce::Colours::black : Theme::textMuted());
    styleTrackButton (muteButton,
                      muted ? Theme::danger() : Theme::panel(),
                      Theme::text());
}
