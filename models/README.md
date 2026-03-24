# Model Folder Layout

This project is designed to run fully offline at runtime.

## Expected Files

```text
models/
├── demucs/
│   └── torch-cache/
│       └── checkpoints/
│           └── <official demucs cached files>
└── bandsplit/
    └── bandsplit_lead_rhythm.ckpt
```

## Notes

- The Python backend sets `TORCH_HOME` to `models/demucs/torch-cache`, so official Demucs weights can be bundled there before shipping the plugin.
- `bandsplit_lead_rhythm.ckpt` is intentionally a local-file contract. If it is missing, the backend falls back to a deterministic spectral/transient mask splitter for development.
- The MVSep API path does not require a local checkpoint, but it does require a valid API token.
- Runtime can stay fully local, or use the MVSep API path when you supply an API token.
