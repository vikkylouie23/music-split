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

### 2026-10-18 · 拍格进阶 + 导入展开前预览（`54de24c`）

- 拍组：`Group` 输入支持 `3+2+2` 等分组（三档重音：小节头/组头/普通拍），数拍长度为一个完整拍组循环，随 workspace 持久化。
- 可视化拍格：波形叠加拍格（普通拍白脚/组头青线/小节头全长线，缩放自动降级），**Alt 拖动** 1ms 步进对齐 offset。
- 修复节拍器在拍点恰逢音频块边界时丢拍的 bug（offset=0 从头播放的第一拍最易触发）。
- 导入两阶段：所有链接先统一展开，歌单/合集/多 P 弹出勾选对话框后再下载；单曲直链无感。
- 附带修复 transport 卡内容越界卡片底边约 16px 的历史布局问题。

### 2026-10-18 · 卡顿修复（`2a0e49e`）

- CLI 惰性导入：`__init__`/`cli.py` 不再顶层加载 torch 栈，workspace-state 等轻命令从 ~1.4s 降到 ~45ms——此前每次 workspace 保存都在主线程同步冻住约 1.4 秒（切歌约 2.8 秒）。
- workspace 保存移到后台线程（唯一临时文件防覆盖）；退出走同步路径并等在途保存。
- 空闲时编辑器定时器 60Hz→15Hz，播放/数拍恢复 60Hz；节拍器 pattern setter 未变化时短路。

### 2026-10-18 · daemon 接线（`d50d63f`）

- 分离任务自动走常驻 daemon：健康检查 → 自动拉起 → HTTP 提交/轮询；任何失败透明回退逐任务进程（`GSS_DISABLE_DAEMON=1` 强制旧路径）。
- 协作取消：`POST /jobs/<id>/cancel` 落标记文件，pipeline 在 Demucs 分块/各阶段边界检查并中止（实测真任务 2 秒内取消）；取消不杀 daemon。
- 实测（90s 音频、stems-only、MPS）：冷 34.7s → 热 29.4s；权重加载约 5s/会话一次性，推理占大头——收益为每任务数秒级。
- app 退出时 daemon 随之终止，不留驻留进程。

### 2026-10-18 · 收尾打磨 + AU 验证（`bf699a4`）

- 「打开导出目录/打开日志」挪进 transport 卡顶行，1440x900 右栏完整无裁剪。
- BPM 旁新增「点按」按钮（最近 6 次点击平均，2.5s 重置窗口）。
- `auval -v aufx Gss1 Open` 全项通过（各采样率渲染/参数调度/MIDI）；签名/公证待 Apple Developer 身份。
- 本机补齐 `htdemucs_6s` 权重（此前仅有 4 源 htdemucs，与 6 轨配置不匹配会越界失败）。

### 2026-10-18 · review 修复（`9b0d358`）

- 导入取消令牌毒化：取消后再确认下载不再首个条目即假取消（下载始终铸造新令牌）。
- daemon 轮询补 30 分钟 stall 看门狗（仅 running 计时，queued→running 转换重置）；worker 结束后清理 cancel 标记；Escape 可中止拍格拖动。
- 复核确认：JUCE CriticalSection 为递归锁（shutdown 重入安全）。

### 2026-10-18 · 发布准备 + 拍格打磨（`<this-commit>`）

- 发布形态定为**源码 + 打包 Standalone app**（插件签名暂缓）：新增 `CREDITS.md`（依赖/模型/字体的许可总表，含 JUCE AGPLv3 决策提示）、`RELEASE_NOTES.md`（v0.1.0 草稿 + 发布清单）、`scripts/package_release.sh`（校验权重 → ad-hoc 重签 → 组装 zip + 校验和，已实跑产出 474MB 包）。
- 拍组预设下拉：常用拍组（4/3/3+2/2+3/3+3/3+2+2/2+2+3/3+3+3）一键填入，保留自由输入；当前值自动同步选中项。
- 无效拍组输入即时红字反馈（此前要等失焦才回退）。
- 循环点吸附拍格：拖选与 `[` `]` 键盘循环点落到最近的拍线（按住 Shift 自由放置）。

## In flight / Next

1. **首次发布执行**：完成 RELEASE_NOTES.md 清单——选定项目许可证（JUCE 免费档要求 AGPLv3，或购买商业许可）、决定 becruily 非商用检查点是否随包、干净机器安装冒烟、打 tag 附 zip。
2. **社区渠道**：GitHub Issues/Discussions 或等价渠道（随首次发布开）。
3. **插件形态发布**（暂缓）：签名、公证、Logic/Ableton 冒烟。

## 发布流程

- Python 侧：`zsh scripts/run_tests.sh` 全绿后才允许提交；模型权重按 `models/model_checksums.json` 校验。
- C++ 侧：`cmake --build plugin_build --config Release` 后必须通过 `gss_realtime_stretch_smoke`、`gss_metronome_smoke`、`gss_preview_smoke` 与 `gss_ui_snapshot`。
- AU 侧（发布前）：组件拷入 `~/Library/Audio/Plug-Ins/Components/` 后 `auval -v aufx Gss1 Open` 须 PASS。
- 版本从 git tag 派生；checkpoint commit 与 CHANGELOG 条目一一对应。
