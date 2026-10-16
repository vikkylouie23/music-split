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

const std::unordered_map<std::string, const char*> chineseByEnglish = {
    { "Separation", "分离" },
    { "History", "历史" },
    { "Settings", "设置" },
    { "+ Add Song To Split", "+ 添加歌曲" },
    { "Import Link", "链接导入" },
    { "Import from URL", "从链接导入" },
    { "Paste a link to a track you have the rights to process. Downloads run locally via yt-dlp.",
      "粘贴你有权处理的曲目链接。下载通过 yt-dlp 在本机进行。" },
    { "URL", "链接" },
    { "Format", "格式" },
    { "Import", "导入" },
    { "Cancel", "取消" },
    { "Importing audio from URL...", "正在从链接导入音频…" },
    { "Import failed: ", "导入失败：" },
    { "Import is already running.", "已有导入任务正在进行。" },
    { "Paste one or more links (YouTube / Bilibili), one per line. Downloads run locally via yt-dlp.",
      "粘贴一个或多个链接（YouTube / Bilibili），每行一个。下载通过 yt-dlp 在本机进行。" },
    { "URLs (one per line)", "链接（每行一个）" },
    { "Use browser cookies (for login-required videos)", "使用浏览器 Cookies（需要登录的视频）" },
    { "MP3 / FLAC conversion requires ffmpeg (brew install ffmpeg). YouTube and Bilibili links are supported.",
      "MP3 / FLAC 转码需要 ffmpeg（brew install ffmpeg）。支持 YouTube 与 Bilibili 链接。" },
    { "Cancelling after the current item...", "当前任务完成后取消…" },
    { "Cancel Import", "取消导入" },
    { "Search", "搜索" },
    { "Searching...", "搜索中…" },
    { "Search failed: ", "搜索失败：" },
    { "results", "条结果" },
    { "No results.", "没有结果。" },
    { "Search for a song or artist", "搜索歌曲或歌手" },
    { "Or paste links (one per line)", "或直接粘贴链接（每行一个）" },
    { "URLs", "链接" },
    { "Search YouTube or Bilibili, or paste links. Downloads run locally via yt-dlp.",
      "搜索 YouTube 或 Bilibili，或直接粘贴链接。下载通过 yt-dlp 在本机进行。" },
    { "MP3 / FLAC conversion requires ffmpeg (brew install ffmpeg).", "MP3 / FLAC 转码需要 ffmpeg（brew install ffmpeg）。" },
    { "Choose Song", "选择歌曲" },
    { "Export Folder", "导出文件夹" },
    { "Ultra Clean", "极致干净" },
    { "Balanced", "均衡" },
    { "Faster", "更快" },
    { "6 Stems Only", "仅 6 轨" },
    { "6 Stems + Lead/Rhythm", "6 轨 + 主音/节奏" },
    { "Mel Guitar + Lead/Rhythm", "Mel 吉他 + 主音/节奏" },
    { "Refresh MVSep", "刷新 MVSep" },
    { "Audio Settings", "音频设置" },
    { "Reveal Exports", "打开导出目录" },
    { "Open Log", "打开日志" },
    { "History Output", "历史输出" },
    { "History Log", "历史日志" },
    { "History Manifest", "历史 Manifest" },
    { "Audio pass-through bypass", "音频直通旁路" },
    { "Keep intermediate files", "保留中间文件" },
    { "Write manifest.json", "写入 manifest.json" },
    { "Export debug mid/side files", "导出调试 mid/side 文件" },
    { "Click", "节拍器" },
    { "Count-in", "数拍" },
    { "Playback Speed", "播放速度" },
    { "Key Shift", "移调" },
    { "MASTER VOL", "总音量" },
    { "Transport idle", "待机" },
    { "Ready for offline separation", "准备就绪" },
    { "Source", "来源" },
    { "Separation Status", "分离状态" },
    { "Transport & Actions", "传输与操作" },
    { "Stems multi-track view", "分轨多轨视图" },
    { "Separated stems will appear here after a successful run.", "分离完成后，分轨会显示在这里。" },
    { "Steps will appear here during processing.", "处理过程中步骤会显示在这里。" },
    { "Manifest will be written after a successful run.", "成功运行后会写入 manifest。" },
    { "Stereo pass-through stays active while exporting.", "导出时立体声直通保持开启。" },
    { "Live Summary", "实时摘要" },
    { "Errors", "错误" },
    { "Live summary appears here while a task is running.", "任务运行时实时摘要会显示在这里。" },
    { "No errors.", "没有错误。" },
    { "History details will appear here.", "历史详情会显示在这里。" },
    { "Original track preview", "原曲预览" },
    { "Drop audio here, click or drag to seek, and use arrow keys plus [ ] for loop control.",
      "拖入音频文件；点击或拖动可跳转；方向键移动，[ 和 ] 设置循环区间。" },
    { "Drop audio here or use Add Song to start a new split.", "拖入音频，或点击「添加歌曲」开始新的分离。" },
    { "No songs processed yet. Click + to start.", "还没有处理过的歌曲，点击 + 开始。" },
    { "No source file selected", "未选择源文件" },
    { "No export folder selected", "未选择导出文件夹" },
    { "Default export path: follows the source file folder.", "默认导出路径：跟随源文件所在文件夹。" },
    { "Audio engine: CoreAudio standalone host.", "音频引擎：CoreAudio 独立宿主。" },
    { "Settings here establish the shell for deeper token, path, and device controls in later sprints.",
      "此界面是设置面板的基础，后续会加入令牌、路径与设备控制。" },
    { "MVSep Credits: not loaded yet. Click Refresh MVSep.", "MVSep 额度：尚未加载，点击「刷新 MVSep」。" },
    { "MVSep: not checked yet", "MVSep：尚未检查" },
    { "Add Song to Split", "添加歌曲" },
    { "Configure a new separation task and add it to the track explorer.", "配置新的分离任务并加入曲目浏览器。" },
    { "Preset", "预设" },
    { "Workflow", "工作流" },
    { "Export", "导出" },
    { "Start", "开始" },
    { "Start Split To 6 Stems", "开始：仅 6 轨分离" },
    { "Start Split To 6 Stems + Lead/Rhythm", "开始：6 轨 + 主音/节奏" },
    { "Start Mel Guitar + Lead/Rhythm", "开始：Mel 吉他 + 主音/节奏" },
    { "Split To 6 Stems + Lead/Rhythm", "开始：6 轨 + 主音/节奏" },
    { "Split To 6 Stems", "开始：仅 6 轨分离" },
    { "Split With Mel Guitar", "开始：Mel 吉他分离" },
    { "Split Guitar Only", "开始：仅吉他分离" },
    { "Guitar Split Only", "仅吉他分离" },
    { "Play or pause the preview (Space)", "播放/暂停预览（空格）" },
    { "Stop", "停止" },
    { "Toggle loop for the selected range", "切换所选区间的循环" },
    { "Return to start", "回到开头" },
    { "Click track at the detected song BPM (available after a run).", "按检测到的歌曲 BPM 打节拍（运行一次后可用）。" },
    { "Count in one bar before playback starts.", "播放前先数一小节。" },
    { "Track actions", "曲目操作" },
    { "Track Explorer", "曲目浏览器" },
    { "History Library", "历史曲库" },
    { "Selected Task", "所选任务" },
    { "Quick Actions", "快捷操作" },
    { "Defaults", "默认项" },
    { "Integration", "集成" },
    { "Monitoring", "监控" },
    { "Standalone separation workstation for stem extraction and guitar-focused detail workflows",
      "面向分轨提取与吉他细节工作流的独立分离工作站" },
    { "Choose a source file first. The export folder will be created automatically.", "先选择源文件；导出文件夹会自动创建。" },
    { "Choose a source file before starting a split.", "开始分离前请先选择源文件。" },
    { "Workflow selected: 6 stems only. No MVSep credits will be used.", "已选择工作流：仅 6 轨分离，不会使用 MVSep 额度。" },
    { "Workflow selected: 6 stems plus MVSep lead/rhythm split. This will use MVSep credits.", "已选择工作流：6 轨 + MVSep 主音/节奏分离，将消耗 MVSep 额度。" },
    { "Unable to launch split. Verify the selected file and output path.", "无法启动分离，请检查所选文件与输出路径。" },
    { "Wait for the current split to finish before removing it from Track Explorer.", "请等待当前分离完成后再从曲目浏览器中移除。" },
    { "Unable to remove this track entry from the library.", "无法从曲库中移除此曲目条目。" },
    { "Removed track entry from Track Explorer history. Exported audio files were kept.", "已从曲目浏览器历史中移除该条目，导出文件保留。" },
    { "Count-in...", "数拍中…" },
    { "Source ready. Original waveform prepared for preview and seeking.", "源文件就绪，波形已准备好供预览与定位。" },
    { "No task history yet.", "还没有任务历史。" },
    { "Task history file is invalid.", "任务历史文件无效。" },
    { "History details unavailable.", "历史详情不可用。" },
    { "Task failed before full output was produced.", "任务在产出完整结果前失败。" },
    { "Stretch render failed: ", "变速渲染失败：" },
    { "Log: ", "日志：" },
    { "Manifest: ", "Manifest：" },
    { "Default export path: ", "默认导出路径：" },
    { "Original track | ", "原曲 | " },
    { "MVSep: checking account status...", "MVSep：正在检查账户状态…" },
    { "MVSep: account info unavailable.", "MVSep：账户信息不可用。" },
    { "MVSep: unable to start account check.", "MVSep：无法启动账户检查。" },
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

juce::String tr (const juce::String& englishText)
{
    if (! isChineseLocale())
        return englishText;

    const auto found = chineseByEnglish.find (englishText.toStdString());
    return found != chineseByEnglish.end() ? juce::String::fromUTF8 (found->second) : englishText;
}
}
