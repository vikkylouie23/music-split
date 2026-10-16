#include "Strings.h"

#include <unordered_map>

namespace
{
const std::unordered_map<std::string, const char*> chineseStrings = {
    { "tab.separation", "分离" },
    { "tab.history", "历史" },
    { "tab.settings", "设置" },
    { "button.add_song", "+ 添加歌曲" },
    { "transport.speed", "播放速度" },
    { "transport.key_shift", "移调" },
    { "transport.metronome", "节拍器" },
    { "transport.count_in", "数拍" },
    { "transport.master_vol", "总音量" },
    { "transport.idle", "待机" },
    { "stems.title", "分轨多轨视图" },
    { "status.ready", "准备就绪" },
    { "settings.title", "设置面板" },
};
}

namespace Strings
{
bool isChineseLocale()
{
    const auto forced = juce::SystemStats::getEnvironmentVariable ("GSS_LANG", {}).trim();
    if (forced.equalsIgnoreCase ("zh") || forced.equalsIgnoreCase ("zh-CN"))
        return true;
    if (forced.isNotEmpty())
        return false;

    const auto language = juce::SystemStats::getUserLanguage().toLowerCase();
    const auto region = juce::SystemStats::getUserRegion().toLowerCase();
    return language.startsWith ("zh") || region == "cn" || region == "hk" || region == "tw";
}

juce::String get (const char* key, const juce::String& englishFallback)
{
    if (! isChineseLocale())
        return englishFallback;

    const auto found = chineseStrings.find (key);
    return found != chineseStrings.end() ? juce::String::fromUTF8 (found->second) : englishFallback;
}
}
