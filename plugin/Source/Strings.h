#pragma once

#include <juce_core/juce_core.h>

namespace Strings
{
// Returns the translated string for `key` when the current locale resolves to a
// supported language, otherwise the English fallback. Set GSS_LANG=zh to force Chinese.
juce::String get (const char* key, const juce::String& englishFallback);

// Looks up a translation by the English source text itself. Falls back to the
// English text when no translation exists.
juce::String tr (const juce::String& englishText);

inline juce::String tr (const char* utf8) { return tr (juce::String::fromUTF8 (utf8)); }

bool isChineseLocale();
}
