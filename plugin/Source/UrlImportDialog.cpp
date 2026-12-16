#include "UrlImportDialog.h"

#include "Strings.h"

#if JUCE_MAC || JUCE_LINUX
 #include <unistd.h>
#endif

namespace
{
bool hasFfmpeg()
{
    // Match the Python importer's PATH lookup, including GUI launches outside a shell.
    juce::StringArray folders;
   #if JUCE_WINDOWS
    constexpr auto separator = ";";
    constexpr auto executable = "ffmpeg.exe";
   #else
    constexpr auto separator = ":";
    constexpr auto executable = "ffmpeg";
   #endif
    folders.addTokens (juce::SystemStats::getEnvironmentVariable ("PATH", {}), separator, {});
    folders.add ("/opt/homebrew/bin");
    folders.add ("/usr/local/bin");
    for (const auto& folder : folders)
    {
        if (! juce::File::isAbsolutePath (folder))
            continue;
        auto binary = juce::File (folder).getChildFile (executable);
        if (! binary.existsAsFile())
            continue;
       #if JUCE_MAC || JUCE_LINUX
        if (::access (binary.getFullPathName().toRawUTF8(), X_OK) != 0)
            continue;
       #endif
        return true;
    }
    return false;
}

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

void styleDialogEditor (juce::TextEditor& editor, juce::Colour textColour)
{
    editor.setFont (Theme::bodyFont (13.5f));
    editor.setColour (juce::TextEditor::backgroundColourId, Theme::panel());
    editor.setColour (juce::TextEditor::outlineColourId, Theme::hairline().withAlpha (0.72f));
    editor.setColour (juce::TextEditor::focusedOutlineColourId, Theme::focusRing().withAlpha (0.82f));
    editor.setColour (juce::TextEditor::textColourId, textColour);
    editor.setColour (juce::TextEditor::highlightColourId, Theme::accent().withAlpha (0.18f));
    editor.setColour (juce::TextEditor::highlightedTextColourId, Theme::text());
}

juce::String formatDuration (const juce::var& seconds)
{
    if (! (seconds.isInt() || seconds.isDouble()))
        return {};
    const auto totalSeconds = (int) seconds;
    if (totalSeconds <= 0)
        return {};
    const auto minutes = totalSeconds / 60;
    const auto rest = totalSeconds % 60;
    return juce::String (minutes) + ":" + juce::String (rest).paddedLeft ('0', 2);
}
}

namespace
{
class PlaylistEntryRow final : public juce::Component
{
public:
    PlaylistEntryRow()
    {
        toggle.setColour (juce::ToggleButton::textColourId, Theme::text());
        toggle.setColour (juce::ToggleButton::tickColourId, Theme::accentSoft());
        toggle.onClick = [this]
        {
            if (callback)
                callback (row, toggle.getToggleState());
        };
        addAndMakeVisible (toggle);
    }

    void setEntry (int rowIndex,
                   const juce::String& title,
                   const juce::String& meta,
                   bool isChecked,
                   std::function<void (int, bool)> onToggle)
    {
        row = rowIndex;
        const auto displayTitle = title.isNotEmpty() ? title : meta;
        toggle.setButtonText (displayTitle);
        toggle.setTooltip (title.isEmpty() ? meta : title + "\n" + meta);
        toggle.setToggleState (isChecked, juce::dontSendNotification);
        callback = std::move (onToggle);
    }

    void resized() override
    {
        toggle.setBounds (getLocalBounds().reduced (10, 2));
    }

private:
    void enablementChanged() override
    {
        toggle.setEnabled (isEnabled());
    }

    int row = -1;
    juce::ToggleButton toggle;
    std::function<void (int, bool)> callback;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PlaylistEntryRow)
};
}

PlaylistPreviewDialog::PlaylistPreviewDialog (std::vector<Entry> initialEntries)
    : entryList ("playlistEntries", this)
{
    setLookAndFeel (&lookAndFeel);
    setOpaque (true);
    entries = std::move (initialEntries);
    checked.assign (entries.size(), true);
    setSize (680, 560);

    titleLabel.setText (Strings::tr ("Select playlist tracks"), juce::dontSendNotification);
    titleLabel.setFont (Theme::headlineFont (22.0f));
    titleLabel.setColour (juce::Label::textColourId, Theme::text());
    addAndMakeVisible (titleLabel);

    subtitleLabel.setText (Strings::tr ("The playlist links expand to these tracks. Uncheck anything you do not want to download."),
                           juce::dontSendNotification);
    subtitleLabel.setFont (Theme::bodyFont (13.5f));
    subtitleLabel.setColour (juce::Label::textColourId, Theme::textMuted());
    subtitleLabel.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (subtitleLabel);

    entryList.setColour (juce::ListBox::backgroundColourId, Theme::panel());
    entryList.setColour (juce::ListBox::outlineColourId, Theme::hairline().withAlpha (0.5f));
    entryList.setOutlineThickness (1);
    entryList.setRowHeight (36);
    entryList.updateContent();
    addAndMakeVisible (entryList);

    selectionLabel.setFont (Theme::bodyFont (12.0f));
    selectionLabel.setColour (juce::Label::textColourId, Theme::textMuted());
    selectionLabel.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (selectionLabel);

    styleDialogButton (selectAllButton, Theme::panelAlt(), Theme::text());
    selectAllButton.onClick = [this] { setAllChecked (true); };
    addAndMakeVisible (selectAllButton);
    styleDialogButton (deselectAllButton, Theme::panelAlt(), Theme::text());
    deselectAllButton.onClick = [this] { setAllChecked (false); };
    addAndMakeVisible (deselectAllButton);

    styleDialogButton (importButton, Theme::panelRaised().interpolatedWith (Theme::accent(), 0.18f), Theme::text());
    importButton.onClick = [this]
    {
        juce::StringArray selected;
        for (size_t index = 0; index < entries.size(); ++index)
            if (checked[index])
                selected.add (entries[index].url);
        if (onImport != nullptr && ! selected.isEmpty())
            onImport (selected);
        if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
            dialog->exitModalState (1);
    };
    addAndMakeVisible (importButton);

    styleDialogButton (cancelButton, Theme::panelAlt(), Theme::textMuted());
    cancelButton.onClick = [this]
    {
        if (onCancel != nullptr)
            onCancel();
        if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
            dialog->exitModalState (0);
    };
    addAndMakeVisible (cancelButton);

    selectAllButton.setButtonText (Strings::tr ("Select All"));
    deselectAllButton.setButtonText (Strings::tr ("Deselect All"));
    cancelButton.setButtonText (Strings::tr ("Cancel"));
    importButton.setButtonText (Strings::tr ("Import"));
    refreshFooter();
}

PlaylistPreviewDialog::~PlaylistPreviewDialog()
{
    setLookAndFeel (nullptr);
}

void PlaylistPreviewDialog::paint (juce::Graphics& g)
{
    g.fillAll (Theme::panel());
}

bool PlaylistPreviewDialog::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        cancelButton.triggerClick();
        return true;
    }
    return false;
}

void PlaylistPreviewDialog::resized()
{
    auto bounds = getLocalBounds().reduced (26);
    titleLabel.setBounds (bounds.removeFromTop (30));
    subtitleLabel.setBounds (bounds.removeFromTop (36));
    bounds.removeFromTop (8);

    auto footer = bounds.removeFromBottom (34);
    bounds.removeFromBottom (10);
    entryList.setBounds (bounds);

    importButton.setBounds (footer.removeFromRight (130));
    footer.removeFromRight (10);
    cancelButton.setBounds (footer.removeFromRight (92));
    footer.removeFromRight (20);
    deselectAllButton.setBounds (footer.removeFromRight (110));
    footer.removeFromRight (10);
    selectAllButton.setBounds (footer.removeFromRight (92));
    selectionLabel.setBounds (footer);
}

int PlaylistPreviewDialog::getNumRows()
{
    return (int) entries.size();
}

void PlaylistPreviewDialog::paintListBoxItem (int, juce::Graphics&, int, int, bool)
{
}

juce::Component* PlaylistPreviewDialog::refreshComponentForRow (int rowNumber, bool, juce::Component* existingComponentToUpdate)
{
    if (rowNumber < 0 || rowNumber >= (int) entries.size())
    {
        delete existingComponentToUpdate;
        return nullptr;
    }

    auto* row = dynamic_cast<PlaylistEntryRow*> (existingComponentToUpdate);
    if (row == nullptr)
    {
        delete existingComponentToUpdate;
        row = new PlaylistEntryRow();
    }

    juce::StringArray meta;
    if (entries[(size_t) rowNumber].uploader.isNotEmpty())
        meta.add (entries[(size_t) rowNumber].uploader);
    meta.add (entries[(size_t) rowNumber].url);

    juce::Component::SafePointer<PlaylistPreviewDialog> safeThis (this);
    row->setEntry (rowNumber, entries[(size_t) rowNumber].title, meta.joinIntoString (juce::String::fromUTF8 ("  ·  ")),
                   checked[(size_t) rowNumber],
                   [safeThis] (int index, bool isChecked)
                   {
                       if (safeThis != nullptr)
                           safeThis->setRowChecked (index, isChecked);
                   });
    return row;
}

void PlaylistPreviewDialog::setRowChecked (int rowNumber, bool isChecked)
{
    if (rowNumber < 0 || rowNumber >= (int) checked.size())
        return;

    checked[(size_t) rowNumber] = isChecked;
    refreshFooter();
}

void PlaylistPreviewDialog::setAllChecked (bool isChecked)
{
    checked.assign (checked.size(), isChecked);
    entryList.updateContent();
    entryList.repaint();
    refreshFooter();
}

void PlaylistPreviewDialog::refreshFooter()
{
    auto selectedCount = 0;
    for (const auto isChecked : checked)
        if (isChecked)
            ++selectedCount;

    selectionLabel.setText (juce::String (selectedCount) + " / " + juce::String ((int) checked.size()) + " "
                                + Strings::tr ("selected"),
                            juce::dontSendNotification);
    importButton.setEnabled (selectedCount > 0);
    importButton.setButtonText (Strings::tr ("Import") + " (" + juce::String (selectedCount) + ")");
}

UrlImportDialog::UrlImportDialog()
    : resultsList ("results", this)
{
    setLookAndFeel (&lookAndFeel);
    setOpaque (true);
    setSize (680, 580);
    const auto zh = Strings::isChineseLocale();

    titleLabel.setText (Strings::tr ("Import from URL"), juce::dontSendNotification);
    titleLabel.setFont (Theme::headlineFont (22.0f));
    titleLabel.setColour (juce::Label::textColourId, Theme::text());
    addAndMakeVisible (titleLabel);

    subtitleLabel.setText (zh ? juce::String::fromUTF8 ("搜索 YouTube 或哔哩哔哩，或直接粘贴链接。请仅导入有权处理的音频。")
                              : "Search YouTube or Bilibili, or paste links. Only import audio you have permission to use.",
                           juce::dontSendNotification);
    styleDialogLabel (subtitleLabel, 13.5f, Theme::textMuted());
    addAndMakeVisible (subtitleLabel);

    styleDialogEditor (searchEditor, Theme::text());
    searchEditor.setTitle (Strings::tr ("Search for a song or artist"));
    searchEditor.setMultiLine (false);
    searchEditor.setReturnKeyStartsNewLine (false);
    searchEditor.setTextToShowWhenEmpty (Strings::tr ("Search for a song or artist"), Theme::textMuted().withAlpha (0.7f));
    searchEditor.onReturnKey = [this] { startSearch(); };
    addAndMakeVisible (searchEditor);

    searchSourceBox.addItem ("YouTube", 1);
    searchSourceBox.addItem (zh ? juce::String::fromUTF8 ("哔哩哔哩") : "Bilibili", 2);
    searchSourceBox.setTitle (zh ? juce::String::fromUTF8 ("搜索平台") : "Search platform");
    searchSourceBox.setSelectedId (1, juce::dontSendNotification);
    addAndMakeVisible (searchSourceBox);

    styleDialogButton (searchButton, Theme::panelAlt(), Theme::text());
    searchButton.setButtonText (Strings::tr ("Search"));
    searchButton.onClick = [this] { startSearch(); };
    addAndMakeVisible (searchButton);

    styleDialogLabel (searchStatusLabel, 12.0f, Theme::textMuted());
    addAndMakeVisible (searchStatusLabel);

    resultsList.setColour (juce::ListBox::backgroundColourId, Theme::panel());
    resultsList.setColour (juce::ListBox::outlineColourId, Theme::hairline().withAlpha (0.5f));
    resultsList.setOutlineThickness (1);
    resultsList.setRowHeight (46);
    resultsList.setTitle (zh ? juce::String::fromUTF8 ("搜索结果") : "Search results");
    resultsList.setMultipleSelectionEnabled (true);
    addAndMakeVisible (resultsList);

    styleDialogLabel (pasteSectionLabel, 12.0f, Theme::accentSoft());
    pasteSectionLabel.setText (Strings::tr ("Or paste links (one per line)"), juce::dontSendNotification);
    addAndMakeVisible (pasteSectionLabel);

    styleDialogEditor (urlEditor, Theme::text());
    urlEditor.setTitle (Strings::tr ("URLs (one per line)"));
    urlEditor.setMultiLine (true);
    urlEditor.setReturnKeyStartsNewLine (true);
    urlEditor.setScrollbarsShown (true);
    urlEditor.setTextToShowWhenEmpty ("https://...", Theme::textMuted().withAlpha (0.7f));
    urlEditor.onTextChange = [this] { refreshButtonStates(); };
    addAndMakeVisible (urlEditor);

    styleDialogLabel (formatLabel, 12.0f, Theme::accentSoft());
    formatLabel.setText (Strings::tr ("Format"), juce::dontSendNotification);
    addAndMakeVisible (formatLabel);

    formatBox.addItem ("MP3", 1);
    formatBox.addItem ("WAV", 2);
    formatBox.addItem ("FLAC", 3);
    formatBox.setSelectedId (1, juce::dontSendNotification);
    formatBox.setTitle (Strings::tr ("Format"));
    addAndMakeVisible (formatBox);

    useCookiesToggle.setColour (juce::ToggleButton::textColourId, Theme::textMuted());
    useCookiesToggle.setButtonText (zh ? juce::String::fromUTF8 ("使用浏览器登录状态（Cookies）") : "Use browser cookies for sign-in");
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
    cookieBrowserBox.setTitle (zh ? juce::String::fromUTF8 ("登录状态来源") : "Cookie source");
    cookieBrowserBox.setEnabled (false);
    addAndMakeVisible (cookieBrowserBox);

    styleDialogLabel (privacyLabel, 12.5f, Theme::textMuted());
    privacyLabel.setText (zh ? juce::String::fromUTF8 ("开启后，yt-dlp 会读取浏览器 Cookies 并发送给匹配的网站。请仅使用可信链接。")
                             : "If enabled, yt-dlp reads cookies and sends them to matching sites. Use trusted links only.",
                          juce::dontSendNotification);
    addAndMakeVisible (privacyLabel);
    styleDialogLabel (noteLabel, 13.0f, Theme::textMuted());
    addAndMakeVisible (noteLabel);
    styleDialogButton (recheckButton, Theme::panelAlt(), Theme::text());
    recheckButton.setButtonText (zh ? juce::String::fromUTF8 ("重新检测 ffmpeg") : "Check ffmpeg again");
    recheckButton.onClick = [this] { checkConverter(); };
    addAndMakeVisible (recheckButton);

    styleDialogButton (importButton, Theme::panelRaised().interpolatedWith (Theme::accent(), 0.18f), Theme::text());
    styleDialogButton (cancelButton, Theme::panelAlt(), Theme::textMuted());
    importButton.setButtonText (Strings::tr ("Import"));
    cancelButton.setButtonText (Strings::tr ("Cancel"));
    importButton.onClick = [this]
    {
        checkConverter();
        if (importButton.isEnabled())
            closeDialog (1);
    };
    cancelButton.onClick = [this] { closeDialog (0); };
    addAndMakeVisible (importButton);
    addAndMakeVisible (cancelButton);
    checkConverter();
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
    auto bounds = getLocalBounds().reduced (24, 18);
    titleLabel.setBounds (bounds.removeFromTop (32));
    subtitleLabel.setBounds (bounds.removeFromTop (24));
    bounds.removeFromTop (8);

    auto searchRow = bounds.removeFromTop (34);
    searchButton.setBounds (searchRow.removeFromRight (104));
    searchRow.removeFromRight (8);
    searchSourceBox.setBounds (searchRow.removeFromRight (118));
    searchRow.removeFromRight (8);
    searchEditor.setBounds (searchRow);
    searchStatusLabel.setBounds (bounds.removeFromTop (24));

    auto buttons = bounds.removeFromBottom (36);
    importButton.setBounds (buttons.removeFromRight (132));
    buttons.removeFromRight (10);
    cancelButton.setBounds (buttons.removeFromRight (100));
    recheckButton.setBounds (buttons.removeFromLeft (180));
    bounds.removeFromBottom (8);
    noteLabel.setBounds (bounds.removeFromBottom (24));
    privacyLabel.setBounds (bounds.removeFromBottom (24));
    bounds.removeFromBottom (4);

    auto formatRow = bounds.removeFromBottom (32);
    formatLabel.setBounds (formatRow.removeFromLeft (58));
    formatBox.setBounds (formatRow.removeFromLeft (108));
    formatRow.removeFromLeft (20);
    cookieBrowserBox.setBounds (formatRow.removeFromRight (120));
    formatRow.removeFromRight (8);
    useCookiesToggle.setBounds (formatRow);
    bounds.removeFromBottom (12);
    urlEditor.setBounds (bounds.removeFromBottom (72));
    pasteSectionLabel.setBounds (bounds.removeFromBottom (26));
    bounds.removeFromBottom (6);
    resultsList.setBounds (bounds);
}

juce::String UrlImportDialog::getTooltipForRow (int rowNumber)
{
    if (rowNumber >= 0 && rowNumber < searchResults.size())
        if (auto* object = searchResults[rowNumber].getDynamicObject())
            return object->getProperty ("title").toString();
    return {};
}

int UrlImportDialog::getNumRows()
{
    return searchResults.size();
}

void UrlImportDialog::paintListBoxItem (int rowNumber, juce::Graphics& g, int width, int height, bool rowIsSelected)
{
    if (rowNumber < 0 || rowNumber >= searchResults.size())
        return;

    auto* object = searchResults[rowNumber].getDynamicObject();
    if (object == nullptr)
        return;

    if (rowIsSelected)
        g.fillAll (Theme::accent().withAlpha (0.14f));

    const auto title = object->getProperty ("title").toString();
    const auto uploader = object->getProperty ("uploader").toString();
    const auto duration = formatDuration (object->getProperty ("duration_seconds"));
    const auto source = object->getProperty ("source").toString();

    auto bounds = juce::Rectangle<int> (0, 0, width, height).reduced (10, 6);
    g.setColour (Theme::text());
    g.setFont (Theme::bodyFont (13.5f));
    g.drawFittedText (title, bounds.removeFromTop (18), juce::Justification::centredLeft, 1);

    juce::StringArray meta;
    if (uploader.isNotEmpty())
        meta.add (uploader);
    if (source.isNotEmpty())
        meta.add (source == "bilibili" ? "Bilibili" : "YouTube");
    if (duration.isNotEmpty())
        meta.add (duration);

    g.setColour (Theme::textMuted());
    g.setFont (Theme::bodyFont (11.5f));
    g.drawFittedText (meta.joinIntoString (juce::String::fromUTF8 ("  ·  ")), bounds, juce::Justification::centredLeft, 1);
}

void UrlImportDialog::selectedRowsChanged (int)
{
    refreshButtonStates();
}

void UrlImportDialog::startSearch()
{
    if (onSearch == nullptr || ! searchButton.isEnabled())
        return;

    const auto query = searchEditor.getText().trim();
    if (query.isEmpty())
        return;

    const auto source = searchSourceBox.getSelectedId() == 2 ? juce::String ("bilibili") : juce::String ("youtube");
    searchResults.clear();
    resultsList.deselectAllRows();
    resultsList.updateContent();
    searchStatusLabel.setTooltip ({});
    searchButton.setEnabled (false);
    searchButton.setButtonText (Strings::tr ("Searching..."));
    searchStatusLabel.setText (Strings::tr ("Searching..."), juce::dontSendNotification);

    juce::Component::SafePointer<UrlImportDialog> safeThis (this);
    onSearch (query, source,
              [safeThis] (const juce::Array<juce::var>& results)
              {
                  if (safeThis != nullptr)
                      safeThis->applySearchResults (results);
              },
              [safeThis] (const juce::String& error)
              {
                  if (safeThis != nullptr)
                      safeThis->applySearchError (error);
              });
}

void UrlImportDialog::applySearchResults (const juce::Array<juce::var>& results)
{
    searchResults = results;
    resultsList.deselectAllRows();
    resultsList.updateContent();
    resultsList.repaint();
    searchButton.setEnabled (true);
    searchButton.setButtonText (Strings::tr ("Search"));
    searchStatusLabel.setText (
        results.isEmpty() ? Strings::tr ("No results.")
                          : juce::String (results.size()) + " " + Strings::tr ("results"),
        juce::dontSendNotification);
    refreshButtonStates();
}

void UrlImportDialog::applySearchError (const juce::String& error)
{
    searchButton.setEnabled (true);
    searchButton.setButtonText (Strings::tr ("Search"));
    searchStatusLabel.setTooltip (error);
    searchStatusLabel.setText (Strings::isChineseLocale() ? juce::String::fromUTF8 ("搜索失败。请检查网络连接或直接粘贴链接。")
                                                         : "Search failed. Check your connection or paste links below.",
                               juce::dontSendNotification);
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

        const auto selectedRows = resultsList.getSelectedRows();
        for (int index = 0; index < selectedRows.size(); ++index)
        {
            const auto row = selectedRows[index];
            if (row >= 0 && row < searchResults.size())
                if (auto* object = searchResults[row].getDynamicObject())
                    urls.add (object->getProperty ("url").toString());
        }

        urls.removeDuplicates (false);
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

void UrlImportDialog::checkConverter()
{
    converterReady = hasFfmpeg();
    recheckButton.setVisible (! converterReady);
    refreshButtonStates();
}

void UrlImportDialog::refreshButtonStates()
{
    const auto zh = Strings::isChineseLocale();
    const auto lines = juce::StringArray::fromLines (urlEditor.getText());
    auto hasPasted = false;
    auto invalid = false;
    for (const auto& line : lines)
    {
        const auto url = line.trim();
        if (url.isEmpty())
            continue;
        hasPasted = true;
        if ((! url.startsWithIgnoreCase ("https://") && ! url.startsWithIgnoreCase ("http://"))
            || juce::URL (url).getDomain().isEmpty())
            invalid = true;
    }

    juce::String message;
    if (! converterReady)
        message = zh ? juce::String::fromUTF8 ("MP3、WAV 和 FLAC 均需 ffmpeg。请在终端运行 brew install ffmpeg 后重新检测。")
                     : "MP3, WAV and FLAC require ffmpeg. Run brew install ffmpeg in Terminal, then check again.";
    else if (invalid)
        message = zh ? juce::String::fromUTF8 ("每行请输入一个完整的 http:// 或 https:// 链接。")
                     : "Enter one complete http:// or https:// link per line.";
    else
        message = zh ? juce::String::fromUTF8 ("已检测到 ffmpeg，可导入 MP3、WAV 和 FLAC。")
                     : "ffmpeg is ready for MP3, WAV and FLAC.";
    noteLabel.setText (message, juce::dontSendNotification);
    noteLabel.setColour (juce::Label::textColourId, converterReady && ! invalid ? Theme::textMuted() : Theme::danger());
    importButton.setEnabled (converterReady && ! invalid && (hasPasted || resultsList.getNumSelectedRows() > 0));
}
