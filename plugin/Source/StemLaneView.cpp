#include "StemLaneView.h"
#include "Theme.h"

namespace
{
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
    waveformView.setWaveformAppearance (Theme::accent(), 0.82f, 0.88f);
    waveformView.setShowContainerChrome (false);
    waveformView.setPlayheadGlowEnabled (false);

    addAndMakeVisible (stemNameLabel);
    addAndMakeVisible (stemFileLabel);
    addAndMakeVisible (soloButton);
    addAndMakeVisible (muteButton);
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
}

void StemLaneView::resized()
{
    auto bounds = getLocalBounds().reduced (12, 10);
    auto leftColumn = bounds.removeFromLeft (210);
    stemNameLabel.setBounds (leftColumn.removeFromTop (18));
    leftColumn.removeFromTop (4);
    stemFileLabel.setBounds (leftColumn.removeFromTop (16));
    leftColumn.removeFromTop (8);
    auto buttonRow = leftColumn.removeFromTop (24);
    soloButton.setBounds (buttonRow.removeFromLeft (34));
    buttonRow.removeFromLeft (8);
    muteButton.setBounds (buttonRow.removeFromLeft (34));
    waveformView.setBounds (bounds);
}

void StemLaneView::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    g.setColour (Theme::panelAlt());
    g.fillRect (bounds);
    g.setColour (juce::Colours::white.withAlpha (0.04f));
    g.drawLine (bounds.getX() + 198.0f, bounds.getY() + 10.0f, bounds.getX() + 198.0f, bounds.getBottom() - 10.0f, 1.0f);
    g.setColour (juce::Colours::white.withAlpha (0.03f));
    g.drawRect (bounds.toNearestInt(), 1);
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
