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
        auto iconArea = bounds.reduced (13.0f, 10.0f);
        const auto centreY = iconArea.getCentreY();
        const auto shaftStart = iconArea.getX() + 2.0f;
        const auto shaftEnd = iconArea.getRight() - 7.0f;
        icon.startNewSubPath (shaftStart, centreY);
        icon.lineTo (shaftEnd, centreY);
        icon.startNewSubPath (shaftEnd - 4.0f, centreY - 4.0f);
        icon.lineTo (shaftEnd, centreY);
        icon.lineTo (shaftEnd - 4.0f, centreY + 4.0f);

        g.setColour (Theme::accentSoft().withAlpha (dragFile.existsAsFile() ? 0.90f : 0.42f));
        g.strokePath (icon, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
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
    addAndMakeVisible (*dragHandle);
    addAndMakeVisible (waveformView);
    soloButton.getProperties().set ("stemMiniButton", true);
    muteButton.getProperties().set ("stemMiniButton", true);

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
    auto bounds = getLocalBounds().reduced (20, 16);
    auto leftColumn = bounds.removeFromLeft (224);
    bounds.removeFromRight (10);

    stemNameLabel.setBounds (leftColumn.removeFromTop (22));
    leftColumn.removeFromTop (4);
    stemFileLabel.setBounds (leftColumn.removeFromTop (18));
    leftColumn.removeFromTop (6);

    auto buttonRow = leftColumn.removeFromTop (34);
    soloButton.setBounds (buttonRow.removeFromLeft (52));
    buttonRow.removeFromLeft (8);
    muteButton.setBounds (buttonRow.removeFromLeft (52));
    buttonRow.removeFromLeft (8);
    dragHandle->setBounds (buttonRow.removeFromLeft (52));

    waveformView.setBounds (bounds.reduced (0, 2));
}

void StemLaneView::paint (juce::Graphics& g)
{
    auto outerBounds = getLocalBounds().toFloat().reduced (6.0f, 6.0f);
    const auto cornerSize = 20.0f;
    juce::Path shadowPath;
    shadowPath.addRoundedRectangle (outerBounds.translated (0.0f, 2.0f), cornerSize);
    juce::DropShadow ((selected ? Theme::accent() : juce::Colours::black).withAlpha (selected ? 0.05f : 0.10f), 10, { 0, 3 })
        .drawForPath (g, shadowPath);

    g.setColour (selected ? Theme::panelRaised().interpolatedWith (Theme::accent(), 0.06f)
                          : Theme::panel());
    g.fillRoundedRectangle (outerBounds, cornerSize);

    if (selected)
    {
        auto selectionWash = outerBounds.reduced (1.5f);
        g.setColour (Theme::accent().withAlpha (0.08f));
        g.fillRoundedRectangle (selectionWash, cornerSize - 2.0f);
    }

    g.setColour (selected ? Theme::focusRing().withAlpha (0.56f) : Theme::hairline().withAlpha (0.64f));
    g.drawRoundedRectangle (outerBounds, cornerSize, 1.0f);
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
    stemFileLabel.setText (currentStemFile.existsAsFile() ? currentStemFile.getFileName() : "No file loaded",
                           juce::dontSendNotification);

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
    stemFileLabel.setText (file.existsAsFile() ? file.getFileName() : "No file loaded", juce::dontSendNotification);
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
                      soloed ? Theme::panelRaised().interpolatedWith (Theme::accent(), 0.08f) : Theme::panelRaised().interpolatedWith (Theme::panel(), 0.55f),
                      soloed ? Theme::text() : Theme::text().withAlpha (0.86f));
    styleTrackButton (muteButton,
                      muted ? Theme::panelRaised().interpolatedWith (Theme::danger(), 0.10f) : Theme::panelRaised().interpolatedWith (Theme::panel(), 0.55f),
                      muted ? Theme::text() : Theme::text().withAlpha (0.86f));
    soloButton.setButtonText ("S");
    muteButton.setButtonText ("M");
    dragHandle->repaint();
}
