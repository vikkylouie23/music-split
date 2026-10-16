# Roadmap

公开路线图，格式借鉴 StemDeck 的 ROADMAP：每个版本记录"做成了什么、为什么"，下一步排优先级并链接到问题或竞品分析。

## Shipped

### 2026-03-24 · standalone-baseline

- 确立 standalone app 为主目标，稳定了后端拉起、假成功修复、进度上报与文件拖拽导出。

### 2026-03-25 · standalone-realtime-speed

- DAW 式波形预览、循环播放、分轨 Solo/Mute、vendored SoundTouch 实时变速（35–100%）与拖拽导出到 Finder/Logic。

### 2026-10-16 · competitive P0（`567162c`）

- 模型完整性：固定 becruily commit + SHA-256 校验 + `models/MODEL_LICENSES.md`。
- `--guitar-stem-model becruily`：完整 6 轨流程里用 becruily 重提吉他轨。
- 吉他提取基准：`scripts/benchmark_guitar.py`（htdemucs / becruily / bandsplit-local + 代理指标），方法学见 `BENCHMARK.md`。
- 持久化分离守护进程 `guitar-stem-split serve`，`ModelPool` 跨任务复用权重。

### 2026-10-16 · competitive P1（`d6529fd`）

- 练习包导出（`practice-package`）：solo + 伴奏 + 原曲 + 离线单文件 HTML 播放器。
- 双吉他 L/R 拆分（`lr-split`）。
- workspace 状态持久化（`workspace-state save/load`）。
- 移调 ±12 半音：实时 SoundTouch 路径 + 离线渲染路径。

### 2026-10-16 · metronome + P2 开工

- 节拍器/点击音（跟随编辑器时间线，BPM 取自最近一次运行的 manifest）+ 一小节数拍。
- workspace 状态接入 JUCE 端（切歌/停止/防抖自动保存，载入时恢复）。
- 插件格式从 Standalone 扩到 **Standalone + VST3 + AU**（构建产物已生成，签名/公证另计）。
- `import-url` 命令（yt-dlp，单曲、仅音频，需对内容拥有处理权）。
- i18n 基建：`Strings` 表 + 中文系统区域自动切换（`GSS_LANG=zh` 可强制）。

### 2026-10-16 · 导入 UI + i18n 铺开

- 应用内「链接导入」：新增 `UrlImportDialog`（链接 + MP3/WAV/FLAC），后台线程调用 `import-url`，完成后自动带着下载文件打开分离配置。
- MP3/FLAC 转码依赖 ffmpeg，缺省时给出可执行的错误提示；`--keep-original` 保留原始音频流。
- i18n 全面铺开：所有静态 UI 文案（面板、传输、对话框、设置、历史、MVSep 状态、错误前缀）统一走 `Strings` 表，附中文翻译与系统语言自动识别。

### 2026-10-16 · 导入队列 + Bilibili

- 链接导入支持多行批量：后台顺序下载、逐条进度、"取消导入"按钮（当前条目完成后停止）。
- Bilibili 支持：b23.tv 短链自动解析为规范视频链接；可选浏览器 Cookies（Safari/Chrome/Edge/Firefox）用于需要登录的清晰度。
- 下载文件名加入视频 id，避免同名视频互相覆盖。

### 2026-10-16 · 应用内搜索

- 导入对话框内置搜索：YouTube / Bilibili 结果列表（标题、UP 主/频道、时长），多选导入，或与粘贴链接混用。
- B 站搜索修复：浏览器特征头绕过 HTTP 412；flat 搜索结果只有 id，落地懒解析标题。
- 新增 `search-urls` 命令（仅元数据、不下载）作为搜索后端。

### 2026-10-16 · 歌单展开 + 动态 i18n

- 队列中的每个链接先经 `expand-url` 检查：歌单、合集、B 站多 P 视频自动展开为逐条任务（单次上限 200 条 / 40 次展开）。
- 动态状态句 i18n：后端状态（阶段进度、分块/导出遥测、运行摘要、完成行）在显示层翻译，Python 状态协议保持英文，前缀解析不受影响；导入汇总与步骤列表同步翻译。
- README 增加"诚实对比"表（对照 StemDeck/StemRoller 与 Moises/LALAL.AI）。

### 2026-10-16 · 拍格轻量版

- Transport 新增 BPM 与 Offset(ms) 输入：可手动覆盖检测 BPM、平移点击点位（修正检测偏差）。
- 节拍器在播放与数拍中均遵循偏移（烟测：120 BPM + 250ms 偏移，首个点击落在 0.244s）。
- BPM/偏移随 workspace 状态按歌曲持久化。

## In flight / Next

按竞品分析的 P2 清单排：

1. **拍格编辑（进阶）**：BPM/偏移手动覆盖已上线；剩余自定义拍组（3+2+2）与可视化拍格拖动。
2. **插件形态发布**（暂缓）：VST3/AU 已能构建，待补签名、公证与 Logic/Ableton 冒烟验证。
3. **导入细节**：歌单展开已有上限保护；后续可加"展开前预览勾选"与进度细粒度。
4. **运营模板**：ROADMAP 与"诚实对比"表已上线；待办 Release Note 点名致谢与社区渠道。

## 发布流程

- Python 侧：`zsh scripts/run_tests.sh` 全绿后才允许提交；模型权重按 `models/model_checksums.json` 校验。
- C++ 侧：`cmake --build plugin_build --config Release` 后必须通过 `gss_realtime_stretch_smoke`、`gss_metronome_smoke`、`gss_preview_smoke` 与 `gss_ui_snapshot`。
- 版本从 git tag 派生；checkpoint commit 与 CHANGELOG 条目一一对应。
