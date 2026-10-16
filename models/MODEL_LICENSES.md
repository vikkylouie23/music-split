# Model Licenses

记录本仓库在运行时使用（或可用）的模型权重的许可状态。模型权重与代码的许可关系不同；权重不随本仓库分发时仍需把许可状态说清楚。

快照日期：2026-10-16。以下信息会因上游变化而失效，使用前以各配布源为准。

## 总览

| 用途 | 模型 | 许可状态 | 商用 | 再分发 | 本仓库是否同捆 |
|---|---|---|---|---|---|
| Stage 1 六轨分离 | Meta `htdemucs_6s` | 代码 MIT；权重无明示许可 | 不明 | 不明 | 不随 git 分发（`models/demucs/` 缓存被 gitignore） |
| 吉他轨替代（可选） | `becruily/mel-band-roformer-guitar` | 无正式许可文件；作者口头答复非商用可用 | 仅非商用 | 不明 | 不随 git 分发（`models/mel_band_roformer_guitar/` 被 gitignore） |
| Stage 2 Lead/Rhythm | `bandsplit_lead_rhythm.ckpt`（本地契约） | 项目自持文件，无公开发行许可 | 视持有方而定 | 视持有方而定 | 不随 git 分发 |
| Stage 2（云） | MVSep API | 服务条款（见下） | 按套餐 | 不适用 | 不适用 |

## Meta htdemucs_6s

- 权重：`5c90dfd2-34c22ccb.th`（Demucs v4 hybrid transformer，6 轨）
- SHA-256：`34c22ccb381c6f9fdbf324f04e1e2fe21aaaf293f5ded163a162697ff9a02ddd`（2026-10-16 本地校验）
- 配布元：https://dl.fbaipublicfiles.com/demucs/hybrid_transformer/5c90dfd2-34c22ccb.th
- 许可：Demucs 代码 MIT；训练权重上游未明示许可。维护者 2022-05-23 在 [facebookresearch/demucs#327](https://github.com/facebookresearch/demucs/issues/327) 回复当时的模型“权重不在 MIT 范围内，仅限科学目的”，但该答复早于 htdemucs(v4) 发布，是否适用于 `htdemucs_6s` 未明示。
- 结论：商用前需自行确认；Bunri 的同款评估结论一致。

## becruily Mel-Band Roformer（吉他）

- 权重：`becruily_guitar.ckpt`；配置：`config_guitar_becruily.yaml`
- 固定 commit：`6409e7f88754b07ef7ca3bd1b76a15f010f1672a`（与 2026-10-16 的 HF `main` 一致）
- SHA-256（2026-10-16 本地校验，与 Bunri 公开记录一致）：
  - ckpt `83472bbf125774af5282d2e0b86df89eaf2dd45e8a4ec8d68e820ebf3e42a83c`
  - yaml `b681c3f886251b04b666b3f06e87ce65d7ec610e40b5d75915c01782e5444b0e`
- 配布元：https://huggingface.co/becruily/mel-band-roformer-guitar
- 许可：无正式许可文件。作者在 [discussions/9](https://huggingface.co/becruily/mel-band-roformer-guitar/discussions/9) 口头答复“generally free to use as long as it's non commercial”，商用需个别商议。
- 结论：**当前仅可用于非商用路径**。商业发布前要么取得作者书面授权，要么换成许可明确的替代模型。这是 P0 基准对比把它当作“候选/对照系”而非默认发货模型的原因。

## BandSplitRNN Lead/Rhythm（本地契约）

- 路径：`models/bandsplit/bandsplit_lead_rhythm.ckpt`（不存在时 Stage 2 自动退化为确定性频谱/瞬态掩码）
- 许可：项目自持权重文件，无公开发行许可记录。作为“本地文件契约”由打包方保证权利。

## MVSep API

- 地址：https://mvsep.com/en/full_api
- 许可：以 MVSep 服务条款为准。输入音频上传至其服务器处理，输出与留存策略由其条款约束；客户端应持续向用户披露该路径（见 UI 的 splitter 选择）。

## 完整性

- `models/model_checksums.json` 是本仓库对以上本地权重文件的固定校验清单。
- `scripts/bootstrap_models.py` 下载后（以及运行时 `BSRoformerStage` / `BandSplitSeparator` 加载前）按该清单做 SHA-256 校验，不匹配即拒绝使用。
- 校验清单与本文档应同步更新。
