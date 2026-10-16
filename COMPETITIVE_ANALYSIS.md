# 竞品分析报告 — Guitar Stem Split

> 快照日期：2026-10-16
> 数据来源：GitHub API / 仓库 README / 源码直读（StemDeck 与 Bunri 为 shallow clone 后逐文件拆解）
> Star 数、更新日期均为 2026-10-16 快照，会随时间变化。

## 1. 结论速览

1. **第一层（6 轨分离 + 静音/独奏 + 慢速 + 循环）已经是红海。** 需求被验证得很充分——[StemDeck](https://github.com/stemdeckapp/stemdeck) 2026-05 建库、5 个月冲到 4.1k+ star、83 次 Release，是目前最直接、最强、迭代最快的对手。
2. **第二层（Lead / Rhythm 吉他二次分离）几乎无人做。** GitHub 搜索 `"lead guitar" separation` 返回 0 个仓库，Hugging Face 也基本没有 lead/rhythm 语义模型。这是本产品在开源圈里最稀缺、最该被放大的差异点。
3. **离我们最近的“吉他练习包”思路已被 Bunri 做成产品**，而且它用实测证据选出了更好的吉他专属模型（becruily Mel-Band Roformer），还发明了 L/R 双吉他拆分——它没有做语义级 Lead/Rhythm，但这个方向离我们只有一步。
4. **我们没有的、竞品已经验证过的功能**：应用内 YouTube 导入、移调、节拍器/点击音、曲库管理、i18n、自动更新、离线练习包导出。这些是“抄作业”的主要清单。
5. **我们独有的筹码**：Lead/Rhythm 二次分离、JUCE 原生 macOS 体验、已有 plugin 代码基座（竞品要做插件得从零起）。三者组合起来，竞品短期追不上。

## 2. 市场地图

按“离我们产品的距离”分四层：

| 层 | 代表项目 | 说明 |
|---|---|---|
| L1 通用分轨工作站 | [UVR](https://github.com/Anjok07/ultimatevocalremovergui) (26.6k★)、[Demucs-Gui](https://github.com/CarlGao4/Demucs-Gui) (1.2k★)、[MISST](https://github.com/Frikallo/MISST) (181★) | 模型生态最全 / 套壳工具，面向“拿伴奏”而非吉他练习 |
| L2 练习型分轨播放器 | [StemDeck](https://github.com/stemdeckapp/stemdeck) (4.1k★)、[StemRoller](https://github.com/stemrollerapp/stemroller) (3.2k★)、[Timbrel](https://github.com/SammitBadodekar/timbrel)、[Stemcraft](https://github.com/pokoblin/stemcraft) | 分离 + 静音/独奏 + 慢速 + 循环 + 移调，最直接的竞品层 |
| L3 吉他垂直工具 | [Bunri](https://github.com/shimabox/Bunri)、[Guitar-Splitter](https://github.com/HaiHoang-AI/Guitar-Splitter)、[TabForge](https://github.com/rayBastard/tabforge)、[Justin's Magic Music Box](https://github.com/phillipkaraya/justins-magic-music-box)、[DrumLab](https://github.com/DomekRomek/DrumLab)（鼓版我们） | 吉他专属模型 / 练习包 / 分离→制谱，与我们定位重合度最高 |
| L4 模型与组件 | [guitar_source_separation](https://github.com/LukeSutor/guitar_source_separation)、[BandSplitRNN-PyTorch](https://github.com/amanteur/BandSplitRNN-PyTorch)、[BS-ROFO-SW-Fixed-CoreML](https://github.com/jonkubis/BS-ROFO-SW-Fixed-CoreML)、[audio-separator](https://github.com/nomadkaraoke/python-audio-separator) | 可组合进我们管线的零件，也是竞品共同的军火库 |

商业侧（非 GitHub，但影响用户心智）：Moises、LALAL.AI（云端订阅制，StemDeck 自己都拿它们做“诚实对比”）；RipX、AudioShake（专业级）；MVSep（我们 Stage 2 已在用的 API，任何竞品同样可接）；Songsterr、Amazing Slow Downer、Capo、Transcribe!（纯慢速练习工具，是我们“练习功能”的隐性对手）。

## 3. 竞品功能矩阵

| 能力 | StemDeck | Bunri | StemRoller | UVR | MISST | Timbrel | Stemcraft | Guitar-Splitter | **我们** |
|---|---|---|---|---|---|---|---|---|---|
| 本地文件导入 | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ |
| YouTube/SoundCloud 导入 | ✅ 应用内搜索 | ❌ | ✅ 核心入口 | ❌ | ❌ | ✅ | ❌ | ❌ | ❌ |
| 6 轨 Demucs | ✅ htdemucs_6s | 备胎 | ❌ 4 轨 | ✅ 多模型 | ❌ 4 轨 | ✅ | ✅ | ✅ | ✅ |
| 吉他专属模型 | ❌ | ✅ becruily Roformer | ❌ | 部分 | ❌ | ❌ | ❌ | ❌ | ✅ BandSplitRNN |
| **Lead/Rhythm 分离** | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | **✅ 独有** |
| 吉他 L/R 双吉他拆分 | ❌ | ✅ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ |
| 慢速播放（保调） | ✅ 0.5–0.99x | ✅ 播放器内 | ❌ | ❌ | ❌ | ✅ | ❌ | ❌ | ✅ 35–100% |
| A-B 循环 | ✅ | ✅ | ❌ | ❌ | ❌ | ✅ | ❌ | ❌ | ✅ |
| 移调 | ✅ | ❌ | ❌ | ❌ | ❌ | ✅ | ❌ | ❌ | ❌ |
| 节拍器 / 点击音 / 数拍 | ✅ | ❌ | ❌ | ❌ | ❌ | ✅ | ❌ | ❌ | ❌ |
| BPM / 调性检测 | ✅ | ❌ | ❌ | ❌ | ❌ | ✅ | ✅ 和弦图 | ❌ | ❌ |
| 同步歌词 | ✅ | ❌ | ❌ | ❌ | 本地元数据 | ✅ | ❌ | ❌ | ❌ |
| 曲库 / 历史 / 标签 | ✅ 完整曲库 | ✅ 曲单 | ✅ | ❌ | 播放器 | ✅ | ❌ | ❌ | ⚠️ 仅 History |
| 拖拽导出到 DAW | ✅ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ✅ Finder/Logic |
| 练习包导出 | ❌ | ✅ 含离线播放器 | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ |
| 原生桌面 UI | ⚠️ Tauri/WebView | ❌ 浏览器 | Electron | PySide/Qt | Tkinter | Web | GPUI(Rust) | Web | ✅ JUCE 原生 |
| 平台 | Win/mac/Linux/Docker/手机遥控 | Mac AS/Linux/Docker | Win/mac | Win 为主 | Win 为主 | Win/mac/Linux | macOS | Win | macOS |
| i18n | ✅ 11 语言 | ❌ 仅日语 | 英文 | 英文 | 英文 | 英文 | ✅ 中/英/繁 | 英文 | ❌ 仅英文 |
| 自动更新 | ✅ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ |

## 4. 深度拆解：StemDeck（最强直接对手）

### 4.1 定位与基本盘

- 4,138★，Apache-2.0，2026-05-03 建库，至今 **83 次 Release**，最新 v0.20.0（2026-10-04）。单人项目，作者把“诚实对比”写进 README。
- 一句话定位：**“Drop in a song. Get every instrument on its own track. Practice with them.”**——和我们第一层的产品主张几乎逐字重合。
- 商业模式：完全免费开源，拒绝捐款和赞助（README 明说）。社区：Discord、Reddit、X、Instagram 全套。

### 4.2 功能全景

**分离**：htdemucs_6s 六轨；**Lead/Backing 人声二次分离**（UVR-MDX-NET Karaoke 2，Intel Mac 不可用）；提取前可选轨；本地文件或 YouTube/SoundCloud 链接；应用内搜索；整歌单批量导入队列。

**练习**：逐轨静音/独奏/音量；0.50x–0.99x 保调慢速；拖拽波形做循环；整曲或单轨移调；跟随歌曲的点击音 + 数拍 + 自定义拍组（3+2+2）；拍格手动修正；BPM/调性/响度检测；段落检测（intro/verse/chorus，实验性）；LRCLIB 同步歌词（NVIDIA GPU 下可用 Whisper 转写缺失歌词）。

**导出与库**：导出当前混音 / 全部轨 zip / 仅循环段 / 带画面视频；单轨或循环段直接拖进其他音乐软件；曲库带彩色文件夹、`#标签`、收藏、回收站；手机通过局域网二维码遥控混音台（免装 App）。

**体验**：应用内 Guide（点哪解释哪）；11 种语言（含简体中文）；应用内自动更新；Docker/Unraid 镜像。

### 4.3 技术架构

- **前端**：vanilla JS，**零构建步骤、零运行时依赖**（33k 行 static/js，Web Audio 自研混音引擎、chunked 音频引擎供手机端）。
- **桌面壳**：Tauri 2（macOS/Win/Linux 便携版）。
- **后端**：FastAPI + uvicorn，自打包 Python 便携运行时；ffmpeg 统一输入归一化；Demucs 4.0.1 锁版 + torch 2.6 锁版。
- **管线**（app/pipeline 40 个文件）：download → analyze（librosa BPM/调性）→ separate（持久化 worker）→ sections（All-In-One 模型）→ lyrics → click render。
- **工程化值得细看的部分**（0.8.0 “health report”）：
  - 旋转日志、失败任务隔离、错误分类、**每阶段计时**，UI 不再吐内部异常文本；
  - GPU→CPU 自动降级；SSE 脏标记；预计算波形峰值；
  - **持久化 Demucs worker**（不重复加载权重），单这一步把分离阶段提速 **35–42%**（RTX 3080 实测）。

### 4.4 工程文化与运营亮点

- **公开 ROADMAP.md**：按版本号记录“做成了什么、为什么、踩了什么坑”，含 2 GiB Release 上限、yt-dlp 反爬等实战记录。这是零成本建立信任的模板。
- **“诚实对比”表**：主动把自己和 Moises/LALAL.AI 摆一起承认“商用产品质量更好”，反而赢得信任。
- **模型许可审计**（docs/models.md）：因许可不明，主动放弃 SDR 更高的 roformer 卡拉 OK 模型，改用 MIT 干净的 MDX-Net Karaoke 2。许可洁癖值得抄。
- **Issue 文化**：每个 Release Note 点名感谢报 bug 的人；安全项（XSS/SSRF/CSP/SHA-256 锁 FFmpeg）有专门记录。

### 4.5 弱点

- WebView 非原生（Windows WebView2 折腾记录最长，Mac 上是 WKWebView）。
- **没有吉他专属模型、没有 Lead/Rhythm**——吉他轨就是 htdemucs_6s 里的 `guitar` 一路。
- 单人项目可持续性存疑；分发自托管 GitHub，未签名、未上架。
- Intel Mac 被降级（无人声二次分离）；CPU 慢。
- 无和弦识别、无六线谱、无插件（VST 只在 roadmap 里“探索”）。

### 4.6 对照我们的差距 → 可抄作业

| 差距 | 抄什么 | 参考实现 |
|---|---|---|
| 没有输入源广度 | 应用内 YouTube/链接导入 + 批量队列（法律上需注意，但用户价值已被验证） | 其 search.py / queue.py / yt-dlp |
| 练习工具只有慢速+循环 | **移调、节拍器/点击音+数拍、BPM/调性检测** | 其 pitchBus.js / metronome.js / beat_detect.py |
| 没有曲库 | 曲库 + 标签 + 每首歌记忆音量/独奏/循环/速度（roadmap #425 工作区恢复） | 其 registry.py + 前端 library |
| 没有 i18n | 至少中/英双语（其 11 语言，简中用户群巨大） | 其 i18n.js 纯 JS 无框架方案 |
| 无自动更新/签名 | 应用内更新 + 签名/公证（其用 tag 提升控制灰度） | 其 updater |
| 分离慢 | **持久化模型 worker**（我们 Stage1+Stage2 两段都要加载权重，收益会更大） | 其 demucs_worker.py |
| 错误不可观测 | 每阶段计时、错误分类、日志脱敏 | 其 logging_setup / errors |
| 无信任建立 | 公开 ROADMAP、“诚实对比”表、Release Note 点名致谢 | 其 ROADMAP.md |

## 5. 深度拆解：Bunri（定位最像我们的项目）

### 5.1 定位与基本盘

- 2★，代码 MIT，日语项目。Python（uv 管理）+ CLI + localhost Web UI，Apple Silicon / Linux / Docker / WSL2。
- 一句话定位：**把歌曲拆成“某乐器 solo + 伴奏 + 原曲 + 离线练习播放器”的练习包**，主打吉他。非商用（模型许可决定）。

### 5.2 模型选型：全项目最有价值的部分

它没有闭眼用 Demucs 的 guitar 轨，而是对真实混音歌曲做了 10 指标 + 频谱 + 试听的对比（记录在 NOTES.md）：

- **becruily 吉他专属 Mel-Band Roformer** vs htdemucs_6s：**人声串入降到 1/3**，安静琶音保留更好，速度同阶；
- 两段式管线最干净但 **5 倍慢**、体感几乎无差异（B-D 相关 0.993）→ 放弃；
- 曾在意的 viperx 吉他 BS-Roformer 是 **MVSep 站内非公开模型**，开源拿不到 → 放弃（我们 Stage 2 用 MVSep API 正是这条路，需注意同样的不可分发性）。

接入方式也值得抄：固定 HF commit + **SHA-256 逐文件校验**（含缓存复检），修 audio-separator 上游 bug（`mlp_expansion_factor` 漏传）用 monkeypatch，失败时自动回退 htdemucs_6s，`--model` 显式指定则不回退。全部模型的许可状态写成 MODEL_LICENSES.md，含“不明/未确认”的诚实标注。

### 5.3 产品形态：练习包 + 离线单文件播放器

一次运行产出（`out/曲名/`）：

- `song.guitar.mp3/wav`（吉他 solo）、`song.guitar.backing.mp3/wav`（伴奏）、`song.original.mp3`（原曲）；
- **`song.guitar.left/right`**：当检测到吉他左右双定位（双吉他曲）时，把吉他 stem 再拆成 L-only / R-only——这是目前开源圈里最接近“两把吉他”的做法，也证明了这个需求的真实性；
- **`song.guitar.player.html`**：零依赖单文件播放器，双击即用，支持原曲/吉他/伴奏/L/R 切换、A-B 循环、保调慢速——**输出一个“交付物”而非一个“会话”**。

配套命令：`lr-split` 给旧包补 L/R（用缓存 stem，不重新分离）、`player` 批量升级旧播放器、`.cache/` 按输入摘要复用中间产物、可选 Bunri Pocket 云同步（MP3、剥离输入 tags、manifest 用 SHA-1）。

### 5.4 工程文化

- NOTES.md（27k 字）沉淀每次 spike 的实测结论，包括 `file://` 下 `captureStream()` 不可用、`decodeAudioData(ArrayBuffer)` 可用、手写 16-bit WAV 编码等一手证据。
- 播放器 2.0（混音器 + 循环导出）做到全测试通过后，**用户试用觉得“微妙”，整体回退**——敢砍功能的务实。
- 文档即产品：README 34k 字，许可、卸载、隐私（输入不默认上传）都写透。

### 5.5 弱点

- 没有桌面原生 UI（浏览器承载）；无 Lead/Rhythm 语义分离（L/R 是声像拆分，不是乐器语义）；
- 单乐器 target 一次一轨；日语文档；becruily 模型**非商用**（作者在 HF discussion 口头答复，无正式许可）；社区极小。

### 5.6 对照我们的差距 → 可抄作业

| 差距 | 抄什么 | 参考实现 |
|---|---|---|
| Stage 2 质量没有量化证据 | 学它的模型选型方法：固定几首真实混音曲目，htdemucs_6s vs becruily vs BandSplitRNN 逐项对比（人声串入、安静段保留、速度），写进文档 | NOTES.md “なぜ becruily…” 节 |
| 只输出 stem 文件，无交付物 | **练习包**：solo + backing + 原曲 + 离线 HTML 播放器（A-B 循环 + 保调慢速） | 其 player.html 生成逻辑 |
| 双吉他曲无能为力 | **L/R 拆分**：吉他 stem 声像检测 + 左右拆分（可作为 Lead/Rhythm 失败的降级或补充） | 其 lr-split |
| 模型下载无校验 | 固定 commit + SHA-256 校验 + 缓存复检 + 许可文档 | separate.py / MODEL_LICENSES.md |
| 重复分馏浪费 | 按输入摘要缓存中间产物、增量补算 | 其 .cache 机制 |
| 工程知识流失 | NOTES/复盘文化（spike 结论、回退原因都留档） | NOTES.md |

## 6. 其他值得盯的竞品速览

- **StemRoller（3.2k★）**：老牌“搜歌→出伴奏”，YouTube 搜索即入口，Electron，Demucs 4 轨。重下载轻练习，近年迭代放缓——是流量验证，不是体验标杆。
- **UVR（26.6k★）**：分轨工作站的“模型军火库”，MDX/VR/RoFormer 全生态，批量处理。吉他用户会拿它凑合用；它永远构成我们质量的下限参照。
- **Demucs-Gui（1.2k★）**：纯套壳，Win/macOS/Linux 一键包，证明“零门槛 GUI”有刚需。
- **MISST（181★）**：Tkinter 4 轨分离 + 音乐播放器（EQ、nightcore、Discord 状态），Windows 优先，更偏把玩。
- **Timbrel**：6 轨 + 混音台 + 变速变调 + 多设备输出路由 + WiZ 灯光，像“乐队排练机”；功能密度高但 3★、生态弱。
- **Stemcraft**：Rust + GPUI 的 macOS 原生 6 轨分离器，Metal GPU，32-bit float 输出，带和弦图。同为 macOS 原生，但更像混音导出工具而非练习工具。
- **Guitar-Splitter**：Windows 本地 Web 的“吉他/去吉他”二输出，Demo 级。
- **相邻生态**：TabForge（分离→Viterbi 指法→六线谱）、Justin's Magic Music Box（分离主奏→谱）、DrumLab（鼓版我们：分离+转谱+慢速）、Guitariz（Web 吉他学习全栈）。这些预示了“分离之后接制谱”是自然的下一步。

## 7. 与我们产品的差异总表

| 维度 | StemDeck | Bunri | **Guitar Stem Split（我们）** |
|---|---|---|---|
| 核心承诺 | 6 轨 + 练习工作室 | 吉他练习包 | 6 轨 + **Lead/Rhythm** |
| 吉他深度 | htdemucs 自带 guitar 轨 | becruily 单轨 + L/R | 两段式吉他语义分离（独有） |
| 入口 | 文件 + 链接 + 应用内搜索 | 文件（Web 上传） | 文件拖放 |
| 练习 | 慢速/循环/移调/节拍器/歌词 | 慢速/循环 | 慢速/循环 |
| 交付 | 会话式（app 内） | 文件夹 + HTML 文件 | 文件夹 + manifest + 拖拽导出 |
| 技术形态 | Tauri + Web | 浏览器 | JUCE 原生 |
| 分发 | 自动更新，未签名 | pip/uv | 本地构建 |
| 商业化路径 | 无 | 非商用 | 未定 |

## 8. 抄作业清单（按优先级）

> 实施状态（2026-10-16）：P0 四项已全部落地，见仓库 CHANGELOG `competitive-p0-2026-10-16`。P1/P2 待排期。

### P0 — 立刻能补、成本低收益高

1. ✅ **给 Stage 2 一个可对外解释的质量证据**（抄 Bunri）。已落地：`scripts/benchmark_guitar.py` + `BENCHMARK.md`，三策略对比（htdemucs / becruily / bandsplit-local）与代理指标（人声串入、安静段保留、处理时长）。剩下的动作是把 5–10 首**真实**含双吉他曲目跑一遍，把数字写进 README。
2. ✅ **接入 becruily 吉他模型作为 Stage 2 的候选/对比项**（抄 Bunri）。已落地：`--guitar-stem-model becruily` 可在 6 轨流程中替换吉他轨；许可为口头非商用，商用前需解决（见 models/MODEL_LICENSES.md）。
3. ✅ **模型固定版本 + SHA-256 校验 + 许可文档**（抄两者）。已落地：固定 becruily commit `6409e7f8…`，`models/model_checksums.json` + 加载前校验 + `models/MODEL_LICENSES.md`。
4. ✅ **持久化模型 worker**（抄 StemDeck）。已落地：`guitar-stem-split serve` 守护进程 + `ModelPool`，实测两个连续任务只加载一次 htdemucs_6s 权重；待接入 JUCE 端（BackendBridge 目前仍是每任务起新进程）。

### P1 — 一个迭代周期内的产品差距

5. ✅ **移调 + 节拍器/点击音 + 数拍**（抄 StemDeck/Timbrel）。已落地：移调（±12 半音）双路径；节拍器跟随编辑器时间线（BPM 取自最近运行）+ 一小节数拍。剩下的是 StemDeck 级的拍格手动修正与自定义拍组。
6. ✅ **练习包导出**（抄 Bunri）：已落地 `practice-package` 命令，产出 solo + backing + 原曲（+ lead/rhythm）+ 单文件 HTML 播放器（轨道切换、A-B 循环、保调慢速）。
7. ✅ **L/R 双吉他拆分**（抄 Bunri）：已落地 `lr-split` 命令，检测双定位吉他 stem 并导出 L-only/R-only。
8. ✅ **曲库增强**：`workspace-state save/load` 已落地且接入 JUCE 端（载入时恢复独奏/静音/循环/速度/移调，停止/切歌/退出时防抖保存）。

### P2 — 战略级，想清楚再做

9. 🔶 **应用内 YouTube/链接导入**。已落地：`import-url` + 应用内「链接导入」对话框（多链接队列、逐条进度、可取消、完成后自动打开分离配置）；Bilibili 支持（b23.tv 短链解析 + 浏览器 Cookies + 搜索）；**应用内搜索已上线**（YouTube/Bilibili 结果列表、多选导入）。剩余：歌单/合集批量展开。
10. 🔶 **i18n（中/英起步）**。静态 UI 文案已全部迁入 `Strings` 表（含中文翻译与系统语言自动识别）；剩余：带插值的动态状态句模板化。
11. 🔶 **VST/AU 插件形态**。CMake 已切换为 Standalone + VST3 + AU 且构建通过；待补签名/公证与宿主内冒烟。
12. **运营模板**：公开 ROADMAP + “诚实对比”表 + Release Note 点名感谢。零成本，直接抄 StemDeck。

## 9. 我们的护城河与主要风险

**护城河**

- Lead/Rhythm 语义分离：全开源圈无人做（搜索证据见第 1 节），用户感知差异最直接。
- JUCE 原生 macOS + plugin 代码基座：性能、手感、插件化三个维度都优于 WebView 竞品。
- 拖拽导出 Finder/Logic + manifest + History（MD5）已经成型，工程资产真实存在。

**风险**

- StemDeck 的演进方向：它已经做完了人声二次分离（RoFormer 调研是现成的），**把“吉他二次分离”抄过来只是时间问题**——我们要抢在它前面把 Lead/Rhythm 打出去。
- MVSep API 是公开服务：任何竞品都能接入，不能作为长期独有壁垒；应把质量核心压在自有本地模型 + 数据基准上。
- becruily 类社区模型多为非商用：若未来商业化，必须走许可明确的模型或自训，Bunri 的 MODEL_LICENSES 先例值得对照。

## 10. 附：数据快照与来源

| 项目 | Star | License | 最近更新 | 地址 |
|---|---|---|---|---|
| StemDeck | 4,138 | Apache-2.0 | 2026-10-16 | https://github.com/stemdeckapp/stemdeck |
| UVR | 26,636 | MIT | 2026-10-15 | https://github.com/Anjok07/ultimatevocalremovergui |
| StemRoller | 3,175 | 非标准 | 2026-10-13 | https://github.com/stemrollerapp/stemroller |
| Demucs-Gui | 1,201 | MIT | 2026-10-16 | https://github.com/CarlGao4/Demucs-Gui |
| MISST | 181 | GPL | 2026-10-10 | https://github.com/Frikallo/MISST |
| Bunri | 2 | MIT（模型另列） | 2026-10-12 | https://github.com/shimabox/Bunri |
| Stemcraft | 2 | MIT | 2026-10-10 | https://github.com/pokoblin/stemcraft |
| Guitar-Splitter | 2 | — | 2026-08-25 | https://github.com/HaiHoang-AI/Guitar-Splitter |
| Timbrel | 3 | MIT | 2026-09-16 | https://github.com/SammitBadodekar/timbrel |
| TabForge | 7 | — | 2026-10-13 | https://github.com/rayBastard/tabforge |

拆解所用一手材料：StemDeck `README.md` / `ROADMAP.md` / `docs/models.md` / `pyproject.toml` / `app/pipeline/*`；Bunri `README.md` / `NOTES.md` / `MODEL_LICENSES.md` / `THIRD_PARTY_NOTICES.md`（均于 2026-10-16 shallow clone 读取）。
