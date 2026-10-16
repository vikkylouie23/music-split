#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include "Theme.h"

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

    void startSearch();
    void applySearchResults (const juce::Array<juce::var>& results);
    void applySearchError (const juce::String& error);
    void closeDialog (int resultCode);
    void refreshButtonStates();

    Theme::StudioLookAndFeel lookAndFeel;

    juce::Label titleLabel;
    juce::Label subtitleLabel;
    juce::Label urlLabel;
    juce::Label pasteSectionLabel;
    juce::Label formatLabel;
    juce::Label noteLabel;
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
