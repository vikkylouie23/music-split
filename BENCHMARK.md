# 吉他提取与主音、节奏分离基准

先回答两个问题。一首歌中，吉他总轨提取得怎样？给定一条干净的吉他总轨，主音和节奏又分得怎样？两条估算轨的和即使完全重建了输入吉他，主音与节奏也有可能互换。只有提供独立参考轨才能进行声部评分。

## 快速检查

在项目根目录使用已安装模型的本地运行时。以下命令生成确定性的合成双吉他和参考轨，取前 6 秒跑 CPU。合成信号只用于验证流程和指标，不代表真实录音的质量。

```bash
runtime/bin/python scripts/benchmark_guitar.py \
  --synthetic --output /tmp/gss-benchmark \
  --strategies htdemucs bandsplit-local --device cpu --max-seconds 6
```

比较自己有权使用的歌曲时，将混音和参考轨分别放在两个目录。请使用同步导出的 WAV，保留原始声像与相对音量。示例目录结构如下。

```text
songs/Song.wav
refs/Song.wav.lead_guitar.wav
refs/Song.wav.rhythm_guitar.wav
```

```bash
runtime/bin/python scripts/benchmark_guitar.py \
  --tracks songs --references refs --output benchmark_results \
  --strategies htdemucs bandsplit-local \
  --device auto --preset balanced --max-seconds 120
```

- 参考文件名保留输入的完整文件名和扩展名。指定 `--references` 时每首歌都需两条参考轨，重采样和截取后的长度必须相同。脚本不做自动对齐，编码延迟会影响结果。
- 没有独立参考轨时省略 `--references`。仍会导出各声部和总轨的描述性指标。缺失或无法定义的分数以 `—` 或 JSON 的 `null` 表示。
- `--max-seconds` 默认为 120，设为 0 处理整曲。若要比较歌曲中段，先把所有输入与参考轨同步裁成同一片段。
- 比较时固定曲目、设备、预设和截取区间。记录失真双吉他、清音琶音、人声重叠、主音和节奏交替等不同段落，配合相同响度、隐藏策略名称的试听，分别判断漏音、串音、起音和可辨识度。

## 如何读结果

| 输出行 | 输入与用途 |
|---|---|
| `htdemucs` | 从整曲提取六轨中的吉他，使用同次输出的人声作为包络对照。 |
| `becruily` | 从整曲直接提取吉他。单独运行时没有 Demucs 人声对照。此模型仅限非商用，需安装 MSST 和对应权重，详见 [模型许可](models/MODEL_LICENSES.md)。 |
| `bandsplit-local` | 使用 Demucs 吉他作输入，分别评估端到端的主音和节奏。只选此策略时自动运行 `htdemucs`。没有 BandSplitRNN 权重时会标注 `local-feature`。 |
| `stage 2 only` | 有参考轨时，额外用干净的主音加节奏运行一次本地拆分。与上一行对比，可以判断第一阶段对结果的影响。 |

脚本默认尝试三个策略。若只需本地 Demucs 与特征估算，使用上方显式指定策略的命令。任何策略报错时脚本返回非零退出码。

**有参考轨时**，`guitar_si_sdr_db` 量化吉他总轨与参考总和的相似度。只有主音和节奏的独立 SI-SDR 才能反映各自声部的还原程度。各声道去直流后共用一个缩放系数，保留声像误差，分数越高越好。静音时无定义，极端值限在 ±120 dB。SI-SDR 对统一的音量变化不敏感，请同时查看能量指标。

JSON 中的 `metrics` 与 `isolated_metrics` 分别是端到端与仅第二阶段的结果。两者都按 `lead_guitar`、`rhythm_guitar` 提供以下诊断。按 20 ms 非重叠窗计算双声道均方能量，相对本轨峰值高于 −40 dB 视为活跃。没有适用帧时不计分。

| 指标 | 解释 |
|---|---|
| `leakage_db` | 只有另一把吉他活跃时，输出能量相对另一把参考吉他的 dB。数值越低，残留越少。端到端结果也可能包含人声等其他干扰。 |
| `dropout_fraction` | 目标活跃时，输出比参考低超过 20 dB 的帧占比。整体音量偏低也会使该值升高。 |
| `attack_energy_delta_db` | 参考轨相邻窗的能量增量超过参考峰值能量 10% 的帧中，输出与参考能量的 dB 差。接近零表示起音段能量相近。 |

**没有参考轨时**，以下指标只能提示需要试听的位置，不能单独证明分离质量。

- `vocal_bleed_corr` 记录吉他与人声的 100 ms RMS 包络在不同时移下的最大绝对相关性。两轨共享节拍也会提高此值。
- `quiet_to_loud_db` 使用混音 RMS 的低、高四分位帧，按 10 × log₁₀ 计算吉他功率比。振幅 0.1 与 1 对应 −20 dB。编曲也会影响安静段的吉他能量。
- `quiet_energy_ratio` 是安静段吉他和混音的能量比，`energy_ratio_db` 是整段的能量比换算为 dB。
- `stereo_width` 为侧声道与中声道的 RMS 比值，频谱质心和 85% 滚降点描述音色亮度。

## 文件、缓存和隐私

`benchmark_results.json` 保存最新报告。各轨路径相对输出目录，`parts` 和 `isolated_parts` 分别指向两组声部文件。控制台显示 Markdown 表格，耗时仅包含各策略本次主运行，额外的参考拆分和指标计算不计入。缓存命中时显示 `cached`，JSON 保留原始耗时。

默认每次创建独立工作目录。加上 `--reuse` 时，只有歌曲和参考轨 SHA-256、模型文件摘要、策略、设备、预设、参数与截取时长相符，且报告引用的音频均通过摘要检查，才复用整首歌的成功结果。改动分离代码后，先不加 `--reuse` 重新运行。旧目录不会自动删除。

输出目录含歌曲名称、混音副本、模型输出和摘要，错误信息也可能含本机路径。对外分享前请审查报告和授权范围，不要直接分发整个目录。
