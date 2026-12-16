#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include <vector>

#include "Theme.h"

// Shown after playlist/album/multi-P links are expanded: lists every entry with
// a checkbox so the user can trim the queue before any download starts.
class PlaylistPreviewDialog final : public juce::Component,
                                    private juce::ListBoxModel
{
public:
    struct Entry
    {
        juce::String url;
        juce::String title;
        juce::String uploader;
    };

    explicit PlaylistPreviewDialog (std::vector<Entry> entries);
    ~PlaylistPreviewDialog() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    std::function<void (const juce::StringArray& selectedUrls)> onImport;
    std::function<void()> onCancel;

private:
    int getNumRows() override;
    void paintListBoxItem (int rowNumber, juce::Graphics&, int width, int height, bool rowIsSelected) override;
    juce::Component* refreshComponentForRow (int rowNumber, bool isRowSelected, juce::Component* existingComponentToUpdate) override;
    void setRowChecked (int rowNumber, bool checked);
    void setAllChecked (bool checked);
    void refreshFooter();

    Theme::StudioLookAndFeel lookAndFeel;

    std::vector<Entry> entries;
    std::vector<bool> checked;

    juce::Label titleLabel;
    juce::Label subtitleLabel;
    juce::ListBox entryList;
    juce::Label selectionLabel;
    juce::TextButton selectAllButton { "Select All" };
    juce::TextButton deselectAllButton { "Deselect All" };
    juce::TextButton importButton { "Import" };
    juce::TextButton cancelButton { "Cancel" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PlaylistPreviewDialog)
};

class UrlImportDialog final : public juce::Component,
                              private juce::ListBoxModel
{
public:
    UrlImportDialog();
    ~UrlImportDialog() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    std::function<void(const juce::StringArray& urls,
                       const juce::String& format,
                       const juce::String& cookiesFromBrowser)> onImport;
    std::function<void(const juce::String& query,
                       const juce::String& source,
                       std::function<void(const juce::Array<juce::var>& results)> onResults,
                       std::function<void(const juce::String& error)> onError)> onSearch;
    std::function<void()> onCancel;

private:
    int getNumRows() override;
    void paintListBoxItem (int rowNumber, juce::Graphics&, int width, int height, bool rowIsSelected) override;
    void selectedRowsChanged (int lastRowSelected) override;
    juce::String getTooltipForRow (int rowNumber) override;

    void startSearch();
    void applySearchResults (const juce::Array<juce::var>& results);
    void applySearchError (const juce::String& error);
    void closeDialog (int resultCode);
    void refreshButtonStates();
    void checkConverter();

    Theme::StudioLookAndFeel lookAndFeel;

    juce::Label titleLabel;
    juce::Label subtitleLabel;
    juce::Label pasteSectionLabel;
    juce::Label formatLabel;
    juce::Label noteLabel;
    juce::Label privacyLabel;
    juce::TextButton recheckButton;
    bool converterReady = false;
    juce::Label searchStatusLabel;
    juce::TextEditor searchEditor;
    juce::ComboBox searchSourceBox;
    juce::TextButton searchButton { "Search" };
    juce::ListBox resultsList;
    juce::Array<juce::var> searchResults;
    juce::TextEditor urlEditor;
    juce::ComboBox formatBox;
    juce::ToggleButton useCookiesToggle { "Use browser cookies (for login-required videos)" };
    juce::ComboBox cookieBrowserBox;
    juce::TextButton importButton { "Import" };
    juce::TextButton cancelButton { "Cancel" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UrlImportDialog)
};
