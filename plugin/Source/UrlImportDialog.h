#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include "Theme.h"

class UrlImportDialog final : public juce::Component
{
public:
    UrlImportDialog();
    ~UrlImportDialog() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    std::function<void(const juce::StringArray& urls,
                       const juce::String& format,
                       const juce::String& cookiesFromBrowser)> onImport;
    std::function<void()> onCancel;

private:
    void closeDialog (int resultCode);
    void refreshButtonStates();

    Theme::StudioLookAndFeel lookAndFeel;

    juce::Label titleLabel;
    juce::Label subtitleLabel;
    juce::Label urlLabel;
    juce::Label formatLabel;
    juce::Label noteLabel;
    juce::TextEditor urlEditor;
    juce::ComboBox formatBox;
    juce::ToggleButton useCookiesToggle { "Use browser cookies (for login-required videos)" };
    juce::ComboBox cookieBrowserBox;
    juce::TextButton importButton { "Import" };
    juce::TextButton cancelButton { "Cancel" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UrlImportDialog)
};
