#include "UrlImportDialog.h"

#include "Strings.h"

namespace
{
void styleDialogLabel (juce::Label& label, float size, juce::Colour colour)
{
    label.setFont (Theme::bodyFont (size));
    label.setColour (juce::Label::textColourId, colour);
    label.setJustificationType (juce::Justification::centredLeft);
}

void styleDialogButton (juce::TextButton& button, juce::Colour fill, juce::Colour text)
{
    button.setColour (juce::TextButton::buttonColourId, fill);
    button.setColour (juce::TextButton::buttonOnColourId, fill.brighter (0.08f));
    button.setColour (juce::TextButton::textColourOffId, text);
    button.setColour (juce::TextButton::textColourOnId, text);
}
}

UrlImportDialog::UrlImportDialog()
{
    setLookAndFeel (&lookAndFeel);
    setOpaque (true);
    setSize (640, 400);

    titleLabel.setText (Strings::tr ("Import from URL"), juce::dontSendNotification);
    titleLabel.setFont (Theme::headlineFont (22.0f));
    titleLabel.setColour (juce::Label::textColourId, Theme::text());
    addAndMakeVisible (titleLabel);

    subtitleLabel.setText (Strings::tr ("Paste one or more links (YouTube / Bilibili), one per line. Downloads run locally via yt-dlp."),
                           juce::dontSendNotification);
    styleDialogLabel (subtitleLabel, 13.5f, Theme::textMuted());
    addAndMakeVisible (subtitleLabel);

    styleDialogLabel (urlLabel, 12.0f, Theme::accentSoft());
    urlLabel.setText (Strings::tr ("URLs (one per line)"), juce::dontSendNotification);
    addAndMakeVisible (urlLabel);

    styleDialogLabel (formatLabel, 12.0f, Theme::accentSoft());
    formatLabel.setText (Strings::tr ("Format"), juce::dontSendNotification);
    addAndMakeVisible (formatLabel);

    styleDialogLabel (noteLabel, 12.0f, Theme::textMuted());
    noteLabel.setText (Strings::tr ("MP3 / FLAC conversion requires ffmpeg (brew install ffmpeg). YouTube and Bilibili links are supported."),
                       juce::dontSendNotification);
    addAndMakeVisible (noteLabel);

    urlEditor.setMultiLine (true);
    urlEditor.setReturnKeyStartsNewLine (true);
    urlEditor.setScrollbarsShown (true);
    urlEditor.setFont (Theme::bodyFont (14.0f));
    urlEditor.setColour (juce::TextEditor::backgroundColourId, Theme::panel());
    urlEditor.setColour (juce::TextEditor::outlineColourId, Theme::hairline().withAlpha (0.72f));
    urlEditor.setColour (juce::TextEditor::focusedOutlineColourId, Theme::focusRing().withAlpha (0.82f));
    urlEditor.setColour (juce::TextEditor::textColourId, Theme::text());
    urlEditor.setColour (juce::TextEditor::highlightColourId, Theme::accent().withAlpha (0.18f));
    urlEditor.setColour (juce::TextEditor::highlightedTextColourId, Theme::text());
    urlEditor.onTextChange = [this] { refreshButtonStates(); };
    addAndMakeVisible (urlEditor);

    formatBox.addItem ("MP3", 1);
    formatBox.addItem ("WAV", 2);
    formatBox.addItem ("FLAC", 3);
    formatBox.setSelectedId (1, juce::dontSendNotification);
    addAndMakeVisible (formatBox);

    useCookiesToggle.setColour (juce::ToggleButton::textColourId, Theme::textMuted());
    useCookiesToggle.setButtonText (Strings::tr ("Use browser cookies (for login-required videos)"));
    useCookiesToggle.onClick = [this]
    {
        cookieBrowserBox.setEnabled (useCookiesToggle.getToggleState());
    };
    addAndMakeVisible (useCookiesToggle);

    cookieBrowserBox.addItem ("Safari", 1);
    cookieBrowserBox.addItem ("Chrome", 2);
    cookieBrowserBox.addItem ("Edge", 3);
    cookieBrowserBox.addItem ("Firefox", 4);
    cookieBrowserBox.setSelectedId (1, juce::dontSendNotification);
    cookieBrowserBox.setEnabled (false);
    addAndMakeVisible (cookieBrowserBox);

    styleDialogButton (importButton, Theme::panelRaised().interpolatedWith (Theme::accent(), 0.18f), Theme::text());
    styleDialogButton (cancelButton, Theme::panelAlt(), Theme::textMuted());
    importButton.onClick = [this] { closeDialog (1); };
    cancelButton.onClick = [this] { closeDialog (0); };
    addAndMakeVisible (importButton);
    addAndMakeVisible (cancelButton);
    refreshButtonStates();
}

UrlImportDialog::~UrlImportDialog()
{
    setLookAndFeel (nullptr);
}

void UrlImportDialog::paint (juce::Graphics& g)
{
    g.fillAll (Theme::panel());
}

void UrlImportDialog::resized()
{
    auto bounds = getLocalBounds().reduced (26);
    titleLabel.setBounds (bounds.removeFromTop (30));
    subtitleLabel.setBounds (bounds.removeFromTop (36));
    bounds.removeFromTop (10);
    urlLabel.setBounds (bounds.removeFromTop (16));
    bounds.removeFromTop (4);
    urlEditor.setBounds (bounds.removeFromTop (96));
    bounds.removeFromTop (12);
    formatLabel.setBounds (bounds.removeFromTop (16));
    bounds.removeFromTop (4);
    formatBox.setBounds (bounds.removeFromTop (30).removeFromLeft (140));
    bounds.removeFromTop (12);
    auto cookieRow = bounds.removeFromTop (26);
    useCookiesToggle.setBounds (cookieRow.removeFromLeft (320));
    cookieRow.removeFromLeft (10);
    cookieBrowserBox.setBounds (cookieRow.removeFromLeft (130));
    bounds.removeFromTop (8);
    noteLabel.setBounds (bounds.removeFromTop (18));

    auto buttons = getLocalBounds().reduced (26).removeFromBottom (40);
    importButton.setBounds (buttons.removeFromRight (140));
    buttons.removeFromRight (10);
    cancelButton.setBounds (buttons.removeFromRight (110));
}

void UrlImportDialog::refreshButtonStates()
{
    importButton.setEnabled (urlEditor.getText().trim().isNotEmpty());
}

void UrlImportDialog::closeDialog (int resultCode)
{
    if (resultCode == 1 && onImport)
    {
        juce::StringArray urls;
        for (const auto& line : juce::StringArray::fromLines (urlEditor.getText()))
        {
            const auto trimmed = line.trim();
            if (trimmed.isNotEmpty())
                urls.add (trimmed);
        }

        const auto cookies = useCookiesToggle.getToggleState()
                                 ? cookieBrowserBox.getText().toLowerCase()
                                 : juce::String();
        onImport (urls, formatBox.getText().toLowerCase(), cookies);
    }
    if (resultCode == 0 && onCancel)
        onCancel();
    if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
        dialog->exitModalState (resultCode);
}
