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

## In flight / Next

按竞品分析的 P2 清单排：

1. **应用内 YouTube 导入**：`import-url` 已可用，待接 UI（搜索框/链接输入 + 导入队列）。
2. **i18n 全面铺开**：目前只覆盖首批高可见字符串，需把分离/设置/历史面板文案全部迁入 `Strings` 表，并补 zh 词条。
3. **插件形态发布**：VST3/AU 已能构建，待补签名、公证与 Logic/Ableton 冒烟验证。
4. **拍格编辑**：节拍器已上线，BPM 来自检测值；手动修正拍格与自定义拍组（3+2+2）是 StemDeck 级体验的下一步。
5. **运营模板**：README 的"诚实对比"表、Release Note 点名致谢、社区渠道。

## 发布流程

- Python 侧：`zsh scripts/run_tests.sh` 全绿后才允许提交；模型权重按 `models/model_checksums.json` 校验。
- C++ 侧：`cmake --build plugin_build --config Release` 后必须通过 `gss_realtime_stretch_smoke`、`gss_metronome_smoke`、`gss_preview_smoke` 与 `gss_ui_snapshot`。
- 版本从 git tag 派生；checkpoint commit 与 CHANGELOG 条目一一对应。
