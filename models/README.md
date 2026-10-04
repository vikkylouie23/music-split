# Model Folder Layout

This project is designed to run fully offline at runtime.

## Expected Files

```text
models/
├── bs_roformer/
│   ├── bs_roformer.yaml
│   └── bs_roformer.ckpt
├── mel_band_roformer_guitar/
│   ├── config_guitar_becruily.yaml
│   └── becruily_guitar.ckpt
├── demucs/
│   └── torch-cache/
│       └── checkpoints/
│           └── <official demucs cached files>
└── bandsplit/
    └── bandsplit_lead_rhythm.ckpt
```

## Notes

- The Python backend sets `TORCH_HOME` to `models/demucs/torch-cache`, so official Demucs weights can be bundled there before shipping the plugin.
- `bs_roformer/bs_roformer.yaml` and `bs_roformer/bs_roformer.ckpt` are used by the experimental BS-RoFormer runner.
- `mel_band_roformer_guitar/config_guitar_becruily.yaml` and `mel_band_roformer_guitar/becruily_guitar.ckpt` are used by the `--model-preset mel-band-roformer-guitar` CLI path.
- The runner expects a local checkout of `ZFTurbo/Music-Source-Separation-Training` at `third_party/Music-Source-Separation-Training/`, unless you override the repo/config/checkpoint paths via CLI.
- `bandsplit_lead_rhythm.ckpt` is intentionally a local-file contract. If it is missing, the backend falls back to a deterministic spectral/transient mask splitter for development.
- The MVSep API path does not require a local checkpoint, but it does require a valid API token.
- Runtime can stay fully local, or use the MVSep API path when you supply an API token.
