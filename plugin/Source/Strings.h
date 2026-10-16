#pragma once

#include <juce_core/juce_core.h>

namespace Strings
{
// Returns the translated string for `key` when the current locale resolves to a
// supported language, otherwise the English fallback. Set GSS_LANG=zh to force Chinese.
juce::String get (const char* key, const juce::String& englishFallback);

bool isChineseLocale();
}
