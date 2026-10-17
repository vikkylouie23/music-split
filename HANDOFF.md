# 交接说明（GLM）

> 更新时间：2026-10-18
> 分支：`codex/core-ui-refactor`
> P0–P2 功能检查点：`a6d5841`（本文档随其后提交）
> 状态：`git status` 干净；Python 72 个测试全绿；C++ Standalone / VST3 / AU 均能构建；烟测与 UI 快照通过。

## 一、已完成的能力（按竞品分析 P0/P1/P2）

### P0 分离质量与工程底座

- **质量基准**：`scripts/benchmark_guitar.py` 对比 `htdemucs` / `becruily` / `bandsplit-local`，输出人声串入、安静段保留、能量比、立体声宽度、频谱等代理指标；方法学见 `BENCHMARK.md`。
- **becruily 吉他模型**：`--guitar-stem-model becruily` 可在完整 6 轨流程里用 Mel-Band RoFormer 重提吉他轨（`python/guitar_stem_split/pipeline.py`）。
- **模型完整性**：固定 commit `6409e7f8…`，`models/model_checksums.json` + SHA-256 校验（bootstrap 下载后、BS-RoFormer/BandSplit 加载前）；许可见 `models/MODEL_LICENSES.md`。
- **持久化 worker**：`guitar-stem-split serve`（FastAPI 之外的轻量 HTTP 守护进程）+ `ModelPool`，连续任务只加载一次权重。

### P1 练习工作流

- **练习包**：`practice-package` 命令，产出 solo + 伴奏 + 原曲（+ lead/rhythm）+ 单文件离线 HTML 播放器（轨道切换、A-B 循环、保调慢速）。
- **双吉他 L/R 拆分**：`lr-split` 命令，检测双定位吉他轨并导出左/右声道成分。
- **workspace 状态**：按 history 条目保存/恢复独奏、静音、循环、速度、移调、BPM、拍点偏移；app 端在载入/停止/切歌/退出时自动读写（防抖 1.5s）。
- **移调**：±12 半音，实时 SoundTouch 路径 + 离线渲染路径（`preview_stretch.py --semitones`）。
- **节拍器/数拍**：`MetronomeAudioSource` 跟随编辑器时间线，BPM 来自最近一次运行，支持一小节数拍与手动 BPM/Offset 修正。

### P2 导入与体验

- **应用内搜索**：导入对话框支持 YouTube / Bilibili 搜索（`ytsearch` / `bilisearch`），结果多选导入（`search-urls` 命令）。
- **导入队列**：多链接顺序下载、逐条进度、"取消导入"（当前条目完成后停止）。
- **歌单/合集展开**：队列中每个链接先经 `expand-url` 检查，歌单、合集、B 站多 P 自动展开为逐条任务（上限 200 条 / 40 次展开）。
- **Bilibili**：b23.tv 短链解析；浏览器特征头绕过 HTTP 412；可选浏览器 Cookies（Safari/Chrome/Edge/Firefox）；flat 搜索结果懒解析标题。
- **i18n**：静态文案 + 动态状态句均在显示层翻译；后端状态协议保持英文（C++ 端按英文前缀解析）；系统中文区域自动切换，`GSS_LANG=zh` 可强制。
- **插件格式**：CMake 已切换为 `Standalone VST3 AU`，三个目标都能构建（未签名/未公证）。
- **运营**：`ROADMAP.md` 公开路线图 + README "诚实对比"表。

## 二、剩余工作（建议按此顺序）

1. **拍格进阶**：自定义拍组（3+2+2）、可视化拍格拖动/对齐。当前已有 BPM + Offset(ms) 手输与持久化，扩展点在 `MetronomeAudioSource`（拍点计算）与 `PluginEditor` 的 transport 布局。
2. **导入展开前预览**：现在队列直接展开并下载；可加"展开后列出条目、勾选后再下载"的中间步骤（`expand-url` 已返回标题/URL，可复用）。
3. **VST3/AU 发布**（用户明确暂缓）：签名、公证、Logic/Ableton 宿主内冒烟。
4. **daemon 接线**：`serve` 已可用，但 JUCE 端 `BackendBridge` 仍是每个任务起新进程；接入后才能真正消除跨任务权重加载。
5. **运营**：有正式发布节奏后补 Release Note 点名致谢、社区渠道。

## 三、关键文件地图

Python：

- `python/guitar_stem_split/benchmark.py` / `scripts/benchmark_guitar.py`：三策略基准
- `python/guitar_stem_split/model_integrity.py` / `model_pool.py` / `worker.py`：校验、模型池、daemon
- `python/guitar_stem_split/practice_package.py` / `lr_split.py`：练习包、L/R 拆分
- `python/guitar_stem_split/import_url.py` / `search_urls.py`：下载、短链、歌单展开、搜索、Cookies
- `python/guitar_stem_split/history.py`：workspace 状态持久化
- `python/guitar_stem_split/preview_stretch.py`：离线变速/移调渲染

C++（`plugin/Source/`）：

- `PluginEditor.cpp`：主 UI、导入队列/搜索、workspace 读写、节拍器与 BPM/Offset、i18n 显示层
- `MetronomeAudioSource.cpp`：点击音生成与偏移
- `RealtimeTimeStretchAudioSource.cpp`：SoundTouch 变速/移调
- `UrlImportDialog.cpp`：搜索 + 多链接 + Cookies 对话框
- `Strings.cpp`：英文原文→中文映射（静态 + 动态）

## 四、验证命令

```bash
# Python（必须用 bundled runtime）
PYTHONDONTWRITEBYTECODE=1 PYTHONPATH=python runtime/bin/python -m unittest discover -s tests -p 'test_*.py'

# C++ 全部目标
cmake --build plugin_build --config Release -j 8

# 烟测
./plugin_build/gss_metronome_smoke          # 120 BPM + 250ms offset：4 次点击，首个 ~0.244s
./plugin_build/gss_realtime_stretch_smoke   # 220Hz +12 半音 ≈ 439Hz
./plugin_build/gss_preview_smoke <audio>    # 需要音频文件
./plugin_build/gss_ui_snapshot /tmp/gss-ui-snapshot 1.0
```

## 五、环境与已知坑

- **ffmpeg 未安装**：本机 `ffmpeg` 缺失，MP3/FLAC 导入转码会失败（有明确提示）。正式使用前 `brew install ffmpeg`；`--keep-original` 可跳过转码。
- **Python 运行时**：用 `runtime/bin/python`（3.12，含 torch/demucs/yt-dlp 等），不要用系统 3.9。
- **模型文件**：`models/**/*.ckpt`、`third_party/Music-Source-Separation-Training/`、`runtime/` 都在 `.gitignore` 里，不随 git 分发。
- **许可**：becruily 吉他权重仅非商用（作者口头声明，无正式许可）；商业化前必须替换或取得授权。
- **MVSep**：需要 token 才能用云分离；本地默认路径不消耗额度。
- **i18n 约定**：后端状态消息保持英文协议，翻译只在 C++ 显示层做；新增后端消息时需在 `translateBackendMessage` 加规则（或保持英文回退）。
- **导入输出目录**：app 导入的文件落在 `~/Library/Application Support/Guitar Stem Split/imports/`。
- **提交约定**：每个迭代打 checkpoint commit + 更新 `CHANGELOG.md`；C++ 改动后跑烟测与 UI 快照。
