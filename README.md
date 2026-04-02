# Guitar Stem Split

`Guitar Stem Split` is a macOS standalone app and Python backend for offline music source separation. It extracts 6 stems with HTDemucs, then optionally runs a second guitar-focused stage to produce `Lead Guitar` and `Rhythm Guitar`.

## Highlights

- Offline-first standalone workflow built with JUCE
- 6-stem extraction with HTDemucs
- Optional second-stage guitar split using a bundled local checkpoint or the MVSep API
- Source waveform preview with click-to-seek and drag-to-loop interaction
- Stem monitoring, solo/mute, and realtime pitch-preserved preview speed switching
- Standalone preview path that respects both output gain and bypass
- Input workflow tuned for common song formats, including `.wav`, `.mp3`, `.flac`, and `.m4a`

## Project Layout

```text
.
├── CMakeLists.txt
├── README.md
├── plugin/
│   └── Source/
├── models/
├── python/
│   └── guitar_stem_split/
├── tests/
├── requirements.txt
└── scripts/
```

## Current Reality

This repository is runnable end to end, but the final `Lead Guitar` / `Rhythm Guitar` quality still depends on the checkpoint you bundle.

- Demucs provides an `htdemucs_6s` model, but its 6-source output is still imperfect on some material.
- There is no official public checkpoint here that guarantees production-grade `Lead` vs `Rhythm Guitar` isolation.
- The codebase therefore supports:
  - a real local `BandSplitRNN` checkpoint in `models/bandsplit/`
  - a deterministic local fallback for development if that checkpoint is missing
  - an optional [MVSep API](https://mvsep.com/en/full_api) path for cloud-based guitar sub-separation

The app is operational today, but production-grade guitar-detail quality depends on the assets you package with it.

## Standalone Workflow

The standalone app is the primary development target on this branch.

1. Add or drag in a source track.
2. Preview the original waveform.
3. Click to seek or drag across the waveform to define a loop range.
4. Switch preview speed between `35%`, `50%`, `75%`, `85%`, and `100%`.
5. Monitor separated stems with solo/mute after a run completes.
6. Launch either:
   - `6 Stems Only`
   - `6 Stems + Lead/Rhythm`

Standalone behavior worth knowing:

- Preview gain and bypass apply to the standalone preview/monitoring path, not just the processor callback.
- Slow preview rendering now works for `.m4a` inputs as well as uncompressed files.
- Separation results are written into the selected output folder, with `manifest.json` describing exported files.

## Python Backend Quick Start

1. Create and activate a virtual environment:

   ```bash
   python3 -m venv .venv
   source .venv/bin/activate
   pip install -U pip
   pip install -r requirements.txt
   pip install -e .
   ```

2. Put local checkpoints into:

   - `models/demucs/torch-cache/`
   - `models/bandsplit/bandsplit_lead_rhythm.ckpt`

3. Run a local separation:

   ```bash
   guitar-stem-split separate \
     --input /absolute/path/song.mp3 \
     --output /absolute/path/output \
     --preset ultra-clean \
     --device auto \
     --output-format mp3
   ```

If you want the optional MVSep stage:

1. Export a valid token:

   ```bash
   export MVSEP_API_TOKEN=your_token_here
   ```

2. Run with the API guitar splitter:

   ```bash
   guitar-stem-split separate \
     --input /absolute/path/song.mp3 \
     --output /absolute/path/output \
     --guitar-splitter mvsep \
     --output-format mp3
   ```

The default guitar splitter remains `local`, so MVSep credits are only used when you explicitly opt in.

## Tests

Run the lightweight Python regression suite with the bundled runtime:

```bash
zsh ./scripts/run_tests.sh
```

This covers backend logic and preview-stretch regressions without requiring a full model inference run.

## Building The Standalone App

The JUCE project expects either:

- a local JUCE checkout via `-DJUCE_DIR=/path/to/JUCE`, or
- CMake FetchContent to download JUCE during configure

Build with the helper script:

```bash
./scripts/build_standalone.sh
```

To keep generated files outside the repo:

```bash
export GSS_BUILD_DIR="$HOME/.cache/guitar-stem-split/plugin_build"
export GSS_RUNTIME_DIR="$HOME/.cache/guitar-stem-split/runtime"
./scripts/build_standalone.sh
```

`zsh ./scripts/run_tests.sh` will automatically respect the same `GSS_RUNTIME_DIR`.

## macOS Deployment

### 1. Prepare the machine

```bash
sudo xcodebuild -license
brew install cmake
```

If you already have a JUCE checkout:

```bash
./scripts/build_macos.sh -DJUCE_DIR=/absolute/path/to/JUCE
```

If you do not set `JUCE_DIR`, CMake will try to fetch JUCE automatically.

### 2. Prepare the bundled runtime

```bash
./scripts/package_runtime.sh
```

This creates:

- `runtime/bin/python3`
- the Python dependencies required by the backend and preview tooling

At build time, `CMakeLists.txt` copies:

- `python/` into `Contents/Resources/backend/python`
- `models/` into `Contents/Resources/backend/models`
- `runtime/` into `Contents/Resources/runtime`

### 3. Bundle model assets

Copy model files into the repository before building:

```bash
python3 scripts/bootstrap_models.py \
  --demucs-cache /absolute/path/to/torch-cache \
  --bandsplit-ckpt /absolute/path/to/bandsplit_lead_rhythm.ckpt
```

### 4. Build output

After a successful build, the standalone artifact is typically under:

- `plugin_build/GuitarStemSplit_artefacts/Standalone/Guitar Stem Split.app`

## Packaging Notes

- Runtime can stay fully local, or become hybrid local+cloud when you enable the MVSep stage.
- You can pre-bundle Python dependencies and model weights into the app bundle `Resources/` folder.
- If the bundled runtime is absent, the standalone app falls back to the system `python3`.

## Baseline Release

The current saved baseline release is:

- `standalone-baseline-2026-03-24`

To return to it later, create a fresh branch from the saved tag:

```bash
zsh ./scripts/restore_standalone_baseline.sh
```

## Workspace Hygiene

Generated directories can be cleaned explicitly when you no longer need them:

```bash
zsh ./scripts/clean_generated.sh --repro-artifacts
zsh ./scripts/clean_generated.sh --build --runtime
```

Available cleanup targets are `--build`, `--runtime`, `--artifacts`, `--repro-artifacts`, and `--all`.

## Sources Used For Model Reality Checks

- [facebookresearch/demucs](https://github.com/facebookresearch/demucs)
- [BandSplitRNN-PyTorch](https://github.com/amanteur/BandSplitRNN-PyTorch)
- [BSRNN checkpoints on Zenodo](https://zenodo.org/records/17516442)
- [MVSep Full API](https://mvsep.com/en/full_api)
