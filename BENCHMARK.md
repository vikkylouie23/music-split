# 吉他提取质量基准（Benchmark）

> P0 抄作业清单第 1 项。目的：给 Stage 1 / Stage 2 的吉他轨质量一个可复现、可对外解释的证据，而不是“听起来还行”。

## 对比的策略

| 策略 | 说明 |
|---|---|
| `htdemucs` | 6 轨 Demucs 直接输出的 `guitar` 轨（当前默认） |
| `becruily` | becruily Mel-Band RoFormer 吉他专属模型（非商用，见 [models/MODEL_LICENSES.md](models/MODEL_LICENSES.md)） |
| `bandsplit-local` | Demucs 吉他轨 → BandSplitRNN Lead/Rhythm → 两轨相加（我们 Stage 2 的合并结果） |

Bunri 的实测结论（NOTES.md）是 becruily 相对 htdemucs 人声串入降到约 1/3；本基准用于在我们自己的曲目集上独立复核这一结论，并量化 Stage 2 的增量。

## 指标（无 ground truth 的代理指标）

没有分轨母带时无法算真 SDR，因此全部用可复现的代理指标，**方向性解释，不做绝对质量判断**：

- `vocal_bleed_corr`：吉他轨与人声轨 100ms RMS 包络的峰值归一化互相关。越低 = 人声串入越少。人声轨来自同一次 Demucs 六轨分离。
- `quiet_to_loud_db`：以原曲 RMS 的下 25% 帧为“安静段”、上 25% 为“响亮段”，吉他轨在两组帧上的能量差（dB）。显著为负 = 模型丢掉了安静段（如分解和弦琶音）。
- `quiet_energy_ratio`：安静段吉他能量 / 原曲能量的比值。
- `energy_ratio_db`：吉他轨 RMS 相对原曲的 dB，衡量分离的“激进程度”（配合串入指标一起读）。
- `stereo_width`：吉他轨的 mid/side 宽度。
- `spectral_centroid_hz` / `spectral_rolloff_hz`：吉他轨的频谱位置与亮度的粗描。

## 用法

用自己的曲目（优先选含双吉他、分解和弦前奏、以及有人声段落的歌，5–10 首效果最好）：

```bash
runtime/bin/python scripts/benchmark_guitar.py \
  --tracks /path/to/my/songs \
  --output benchmark_results \
  --device auto \
  --max-seconds 120
```

无版权的 CI 冒烟（合成双吉他音轨，仅验证流程与指标，不代表真实质量）：

```bash
runtime/bin/python scripts/benchmark_guitar.py \
  --synthetic \
  --output /tmp/gss-benchmark \
  --strategies htdemucs \
  --max-seconds 6
```

结果写入 `benchmark_results.json`，控制台输出 Markdown 汇总表。`--reuse` 跳过已完成策略；`--max-seconds` 先把输入截到前 N 秒再跑全部策略（保证横向可比，且省时间）。

## 已知局限（诚实声明）

- 代理指标无法替代真实 SDR；人声串入指标依赖 Demucs 人声轨本身的质量。
- `quiet_to_loud_db` 的“安静段”定义在原曲上，不等于真实吉他安静段。
- `becruily` 策略需要 `third_party/Music-Source-Separation-Training` 与 `models/mel_band_roformer_guitar/` 就绪，且该模型仅限非商用。
- 结论应按“同一曲目集、同一设备、同一 `--max-seconds`”横向比较。
