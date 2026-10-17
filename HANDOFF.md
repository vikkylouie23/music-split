# 交接说明（GLM）

> 更新时间：2026-10-18（第二次更新）
> 分支：`codex/core-ui-refactor`
> 状态：`git status` 干净；Python 72 个测试全绿；C++ Standalone / VST3 / AU 均能构建；烟测与 UI 快照通过（含拍格 tick 计数）。

## 一、已完成的能力（按竞品分析 P0/P1/P2）

### P0 分离质量与工程底座

- **质量基准**：`scripts/benchmark_guitar.py` 对比 `htdemucs` / `becruily` / `bandsplit-local`，输出人声串入、安静段保留、能量比、立体声宽度、频谱等代理指标；方法学见 `BENCHMARK.md`。
- **becruily 吉他模型**：`--guitar-stem-model becruily` 可在完整 6 轨流程里用 Mel-Band RoFormer 重提吉他轨（`python/guitar_stem_split/pipeline.py`）。
- **模型完整性**：固定 commit `6409e7f8…`，`models/model_checksums.json` + SHA-256 校验（bootstrap 下载后、BS-RoFormer/BandSplit 加载前）；许可见 `models/MODEL_LICENSES.md`。
- **持久化 worker（已接入 app）**：`guitar-stem-split serve` + `ModelPool`；`BackendBridge` 自动起 daemon、HTTP 提交/轮询任务、协作取消（`POST /jobs/<id>/cancel` → `<job>.status.json.cancel` 标记 → pipeline 检查点 `raise_if_cancelled`）。任何 daemon 失败自动回退逐任务进程；`GSS_DISABLE_DAEMON=1` 强制旧路径，`GSS_DAEMON_PORT` 覆盖默认 8331；app 退出时终止 daemon。

### P1 练习工作流

- **练习包**：`practice-package` 命令，产出 solo + 伴奏 + 原曲（+ lead/rhythm）+ 单文件离线 HTML 播放器（轨道切换、A-B 循环、保调慢速）。
- **双吉他 L/R 拆分**：`lr-split` 命令，检测双定位吉他轨并导出左/右声道成分。
- **workspace 状态**：按 history 条目保存/恢复独奏、静音、循环、速度、移调、BPM、拍点偏移、拍组；app 端在载入/停止/切歌/退出时自动读写（防抖 1.5s）。
- **移调**：±12 半音，实时 SoundTouch 路径 + 离线渲染路径（`preview_stretch.py --semitones`）。
- **节拍器/数拍/拍格**：`MetronomeAudioSource` 跟随编辑器时间线，支持手动 BPM/Offset/拍组（如 `3+2+2`，三档重音：小节头/组头/普通拍）；数拍长度 = 一个完整拍组循环；修复了拍点恰好落在音频块边界（尤其从头播放、offset=0 的第一拍）被丢弃的 bug。
- **拍格可视化**：原曲波形上叠加拍格（普通拍白脚、组头青线、小节头全长线；缩放过远时自动降级隐藏普通拍再隐藏组头线）；**Alt 拖动**波形可 1ms 步进对齐 offset，Offset 输入框与节拍器实时跟随。

### P2 导入与体验

- **应用内搜索**：导入对话框支持 YouTube / Bilibili 搜索（`ytsearch` / `bilisearch`），结果多选导入（`search-urls` 命令）。
- **导入队列**：多链接顺序下载、逐条进度、"取消导入"（当前条目完成后停止）。
- **歌单展开前预览**：所有链接先统一展开；歌单/合集/多 P 条目弹出勾选对话框（标题/上传者/逐条勾选/全选全不选/实时计数），只下载勾选条目；单曲与直链仍直接导入。
- **Bilibili**：b23.tv 短链解析；浏览器特征头绕过 HTTP 412；可选浏览器 Cookies（Safari/Chrome/Edge/Firefox）；flat 搜索结果懒解析标题。
- **i18n**：静态文案 + 动态状态句均在显示层翻译；后端状态协议保持英文（C++ 端按英文前缀解析）；系统中文区域自动切换，`GSS_LANG=zh` 可强制。
- **插件格式**：CMake 已切换为 `Standalone VST3 AU`，三个目标都能构建（未签名/未公证）。
- **运营**：`ROADMAP.md` 公开路线图 + README "诚实对比"表。

## 二、剩余工作（建议按此顺序）

1. **VST3/AU 正式发布**：签名与公证需要 Apple Developer 身份（用户提供证书后：codesign + notarize + staple，三个目标各自处理）。宿主侧已验证——`auval -v aufx Gss1 Open` 全项通过（渲染/参数/MIDI）；Logic/Ableton 内人工冒烟仍待做。
2. **运营**：有正式发布节奏后补 Release Note 点名致谢、社区渠道。
3. **可选打磨**：拍格吸附到循环点、拍组预设下拉（3+2+2 / 2+2+3 / 3+3 等常见奇拍）。

已完成的收尾（本轮）：
- **右栏布局**：「打开导出目录/打开日志」挪进 transport 卡顶行右端，独立底行删除，1440x900 下右栏完整无裁剪。
- **BPM 点按**：BPM 旁 `Tap` 按钮，最近 6 次点击取平均（2.5s 重置窗口），实时更新节拍器/输入框/workspace。
- **daemon 计时实测**（90s 立体声、stems-only、MPS、htdemucs_6s）：冷 34.7s → 热 29.4s，权重加载约 5s/会话一次性；诚实结论：推理占大头，收益为每任务数秒级（full 工作流还额外复用 BandSplit）。
- **htdemucs_6s 权重已下载**到 `models/demucs/torch-cache`（此前本机只有 4 源 htdemucs，与 6 轨配置不匹配会越界失败）。

## 三、关键文件地图

Python：

- `python/guitar_stem_split/benchmark.py` / `scripts/benchmark_guitar.py`：三策略基准
- `python/guitar_stem_split/model_integrity.py` / `model_pool.py` / `worker.py`：校验、模型池、daemon（含 cancel 端点与 model_preset 载荷解析）
- `python/guitar_stem_split/status.py`：`PipelineCancelledError` + `raise_if_cancelled`（协作取消标记）
- `python/guitar_stem_split/practice_package.py` / `lr_split.py`：练习包、L/R 拆分
- `python/guitar_stem_split/import_url.py` / `search_urls.py`：下载、短链、歌单展开（条目含 title/uploader）、搜索、Cookies
- `python/guitar_stem_split/history.py`：workspace 状态持久化（自由 dict，新字段直接合并）
- `python/guitar_stem_split/preview_stretch.py`：离线变速/移调渲染

C++（`plugin/Source/`）：

- `BackendBridge.cpp`：任务分发——daemon 优先（`submitDaemonJob`/`pollDaemonJob`/`requestDaemonJobCancel`），失败回退 `startDirectProcessLocked`；45s 启动超时；daemon 随 app 退出终止
- `PluginEditor.cpp`：主 UI、导入两阶段（展开→勾选→下载：`startUrlImport`/`runUrlImportDownloads`/`finishUrlImport`）、workspace 读写、节拍器与 BPM/Offset/拍组、i18n 显示层
- `MetronomeAudioSource.cpp`：点击音生成、偏移、拍组 pattern（三档重音）
- `WaveformOverview.cpp`：波形 + 拍格绘制（`paintBeatGrid`）+ Alt 拖动对齐（`beginBeatGridDrag`/`updateBeatGridDrag`）
- `RealtimeTimeStretchAudioSource.cpp`：SoundTouch 变速/移调
- `UrlImportDialog.cpp`：搜索 + 多链接 + Cookies 对话框 + `PlaylistPreviewDialog`（歌单勾选）
- `Strings.cpp`：英文原文→中文映射（静态 + 动态）

## 四、验证命令

```bash
# Python（必须用 bundled runtime）
PYTHONDONTWRITEBYTECODE=1 PYTHONPATH=python runtime/bin/python -m unittest discover -s tests -p 'test_*.py'

# C++ 全部目标
cmake --build plugin_build --config Release -j 8

# 烟测
./plugin_build/gss_metronome_smoke          # 均匀 4/4：120 BPM + 250ms offset，4 次点击，首个 ~0.244s；
                                            # 3+2+2：8 拍，重音层级 小节头0.55/组头0.48/普通0.38
./plugin_build/gss_realtime_stretch_smoke   # 220Hz +12 半音 ≈ 439Hz
./plugin_build/gss_preview_smoke <audio>    # 需要音频文件
./plugin_build/gss_ui_snapshot /tmp/gss-ui-snapshot 1.0
```

`gss_ui_snapshot` 会输出 `ui_separation.png` / `ui_settings.png` / `ui_waveform_grid.png` /
`ui_waveform_isolated.png` / `ui_transport_card.png` / `ui_playlist_preview.png`，并打印
`beatGridTicks`（30s@96BPM 期望 ~48）与 transport 卡片几何。注意：该工具在打印 `done` 之后
退出码为 139（`#define private public` + JUCE teardown 的历史问题，PNG 均已完整写出，不影响使用）。

## 五、环境与已知坑

- **ffmpeg 未安装**：本机 `ffmpeg` 缺失，MP3/FLAC 导入转码会失败（有明确提示）。正式使用前 `brew install ffmpeg`；`--keep-original` 可跳过转码。
- **Python 运行时**：用 `runtime/bin/python`（3.12，含 torch/demucs/yt-dlp 等），不要用系统 3.9。
- **模型文件**：`models/**/*.ckpt`、`third_party/Music-Source-Separation-Training/`、`runtime/` 都在 `.gitignore` 里，不随 git 分发。本机 torch-cache 现有 `htdemucs`（4 源）与 `htdemucs_6s`（6 源）两份；产品配置固定 6 轨，缺 6s 权重会触发下载。
- **AU 验证命令**：`auval -v aufx Gss1 Open`（需先把 .component 拷进 `~/Library/Audio/Plug-Ins/Components/`）。
- **许可**：becruily 吉他权重仅非商用（作者口头声明，无正式许可）；商业化前必须替换或取得授权。
- **MVSep**：需要 token 才能用云分离；本地默认路径不消耗额度。
- **i18n 约定**：后端状态消息保持英文协议，翻译只在 C++ 显示层做；新增后端消息时需在 `translateBackendMessage` 加规则（或保持英文回退）；新增静态 UI 文案要在 `Strings.cpp` 的 `chineseByEnglish` 表补映射。
- **CLI 惰性导入约定**：`guitar_stem_split/__init__.py` 与 `cli.py` 不得在顶层 import `pipeline`（torch 全家）或 `mvsep_api`——轻命令（workspace-state / expand-url / search-urls / import-url）靠这个把启动从 1.4s 压到 ~45ms。新增重依赖命令时在命令分支内 import。
- **workspace 保存线程模型**：`saveWorkspaceStateNow()` 默认后台线程执行（每次保存用唯一临时 state 文件），析构走同步路径并先等在途异步保存结束（上限 3s），保证最终快照不被旧快照覆盖。
- **定时器频率**：编辑器 Timer 空闲 15Hz、播放/数拍 60Hz（`timerCallback` 开头按 `previewPlaybackActive || countInPending` 切换）；改动播放状态相关逻辑时注意保持这个不变量。
- **快照工具的确定性**：编辑器构造时会从本机曲库恢复上次选中曲目（波形/时长会随机器变化）；`gss_ui_snapshot` 已强制换回 30s 合成波形，改动快照逻辑时注意保持。
- **导入输出目录**：app 导入的文件落在 `~/Library/Application Support/Guitar Stem Split/imports/`。
- **提交约定**：每个迭代打 checkpoint commit + 更新 `CHANGELOG.md`；C++ 改动后跑烟测与 UI 快照。
