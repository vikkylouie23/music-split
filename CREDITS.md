# Credits & Licenses

Guitar Stem Split builds on top of several open-source projects and freely
shared model checkpoints. This file is the canonical list for release notes
and the packaged app; per-model details live in
[`models/MODEL_LICENSES.md`](models/MODEL_LICENSES.md).

## Source dependencies

| Project | Use | License |
|---|---|---|
| [JUCE](https://juce.com) | Application / plugin framework | AGPLv3 (free tier) or commercial |
| [SoundTouch](https://codeberg.org/soundtouch/soundtouch) | Realtime pitch-preserved tempo change, vendored in `third_party/` | LGPLv2.1 |
| [Demucs](https://github.com/facebookresearch/demucs) | 6-stem separation (`htdemucs_6s`) | MIT |
| [Music-Source-Separation-Training](https://github.com/ZFTurbo/Music-Source-Separation-Training) | BS-RoFormer / Mel-Band RoFormer inference | MIT |
| [BandSplitRNN-PyTorch](https://github.com/amanteur/BandSplitRNN-PyTorch) | Local lead/rhythm guitar split | MIT |
| [yt-dlp](https://github.com/yt-dlp/yt-dlp) | URL import (YouTube / Bilibili) | Unlicense |
| [python-build-standalone](https://github.com/indygreg/python-build-standalone) | Bundled relocatable Python runtime | Python Software Foundation license |
| PyTorch / torchaudio, NumPy, FastAPI-free stdlib HTTP | Backend runtime | BSD-style (see `runtime` site-packages) |

## Model checkpoints

- `htdemucs_6s` — Meta's public Demucs checkpoint (MIT).
- `bandsplit_lead_rhythm.ckpt` — see `models/MODEL_LICENSES.md`; the local
  fallback used for development is deterministic DSP, not a trained model.
- `becruily/mel-band-roformer-guitar` — shared by the author for
  **non-commercial use only** (verbal statement; no formal license text).
  Do not ship this checkpoint in a commercial package.

## Fonts & assets

- [Inter](https://rsms.me/inter/) — SIL Open Font License 1.1, embedded via
  JUCE BinaryData.
- App icon and transport icons — original work in this repository.

## Services (optional)

- [MVSep](https://mvsep.com) — optional cloud-based guitar split; requires a
  user API token, never used by default.

## License note for this repository

The application code itself has no license yet — picking one is a release
blocker. JUCE's free tier is AGPLv3, which requires this project (source
**and** the packaged app) to be distributed under AGPLv3-compatible terms
unless a JUCE commercial license is purchased. SoundTouch (LGPLv2.1) is
satisfied by publishing this repository (source availability).
