# Guitar Stem Split

`Guitar Stem Split` is an offline macOS standalone app project that separates a song into 6 stems with HTDemucs, then runs a second-stage guitar split into `Lead Guitar` and `Rhythm Guitar`. AU/VST3 packaging remains available, but the default development workflow now focuses on the standalone app.

## What This Project Includes

- Python backend for local offline inference
- HTDemucs stage-1 wrapper for 6-stem extraction
- BandSplitRNN stage-2 implementation for guitar sub-separation
- Mid/Side helper module
- One-click preset logic
- JUCE standalone app shell
- optional AU + VST3 packaging
- macOS build and packaging scripts

## Important Reality Check

This repository is complete as a project and runnable as code, but the exact `Lead Guitar` / `Rhythm Guitar` quality depends on the checkpoint you bundle.

- Official Demucs provides an `htdemucs_6s` model with `guitar` and `piano`, but the original Demucs README says the 6-source model is experimental and mentions noticeable artifacts for some sources.
- I did not find a primary-source public checkpoint specifically trained for `Lead Guitar` vs `Rhythm Guitar`. The code below therefore supports:
  - a real local `BandSplitRNN` checkpoint if you package one into `models/bandsplit/`
  - a deterministic feature-mask fallback for development if that checkpoint is absent
  - an optional [MVSep API](https://mvsep.com/en/full_api) path for cloud-based `Lead/Rhythm Guitar` separation

That means the project is operational end to end, but a truly production-clean `Lead/Rhythm` result still depends on bundling a suitable checkpoint.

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

## Python Backend Quick Start

1. Create a virtual environment:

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

3. Run:

   ```bash
   guitar-stem-split separate \
     --input /absolute/path/song.mp3 \
     --output /absolute/path/output \
     --preset ultra-clean \
     --device auto \
     --output-format mp3
   ```

To enable the optional `MVSep` lead/rhythm API stage:

1. Export a valid API token:

   ```bash
   export MVSEP_API_TOKEN=your_token_here
   ```

2. Run:

   ```bash
   guitar-stem-split separate \
     --input /absolute/path/song.mp3 \
     --output /absolute/path/output \
     --guitar-splitter mvsep \
     --output-format mp3
   ```

The default splitter is now `local`, so test runs will not consume MVSep credits unless you explicitly switch to `mvsep`.
For smaller files and faster transfer, `mp3` is now the recommended default output format for both local stems and MVSep downloads.

## Tests

Run the backend regression tests with the bundled runtime:

```bash
zsh ./scripts/run_tests.sh
```

This currently covers lightweight Python logic and regression checks without requiring a full model inference run.

## Baseline Release

The current baseline release is:

- `standalone-baseline-2026-03-24`

To return to this baseline later, create a fresh branch from the saved tag:

```bash
zsh ./scripts/restore_standalone_baseline.sh
```

## JUCE Standalone Build

The JUCE project expects either:

- a local JUCE checkout via `-DJUCE_DIR=/path/to/JUCE`, or
- CMake FetchContent to download JUCE during build

Build example:

```bash
./scripts/build_standalone.sh
```

The default build now targets the standalone app only. If you also want AU/VST3 artifacts, use:

```bash
./scripts/build_macos.sh --with-plugins
```

To keep generated files outside the repo, you can override the default directories:

```bash
export GSS_BUILD_DIR="$HOME/.cache/guitar-stem-split/plugin_build"
export GSS_RUNTIME_DIR="$HOME/.cache/guitar-stem-split/runtime"
./scripts/build_standalone.sh
```

`zsh ./scripts/run_tests.sh` will automatically use the same `GSS_RUNTIME_DIR` if you set it.

## macOS Deployment And Packaging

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

### 2. Prepare offline runtime

```bash
./scripts/package_runtime.sh
```

This creates:

- `runtime/bin/python3`
- all Python dependencies required by the backend

At build time, `CMakeLists.txt` copies:

- `python/` into `Contents/Resources/backend/python`
- `models/` into `Contents/Resources/backend/models`
- `runtime/` into `Contents/Resources/runtime`

### 3. Bundle models

Copy model files into the repository before building:

```bash
python3 scripts/bootstrap_models.py \
  --demucs-cache /absolute/path/to/torch-cache \
  --bandsplit-ckpt /absolute/path/to/bandsplit_lead_rhythm.ckpt
```

### 4. Build outputs

After a successful build, the standalone artifact is typically under:

- `plugin_build/GuitarStemSplit_artefacts/Standalone/Guitar Stem Split.app`

If you enabled plugin formats with `--with-plugins`, additional artifacts are under:

- `plugin_build/GuitarStemSplit_artefacts/VST3/Guitar Stem Split.vst3`
- `plugin_build/GuitarStemSplit_artefacts/AU/Guitar Stem Split.component`

### 5. Optional Plugin Install For Logic Pro

If you built with `--with-plugins`, copy the generated plugin bundles:

```bash
cp -R "plugin_build/GuitarStemSplit_artefacts/AU/Guitar Stem Split.component" ~/Library/Audio/Plug-Ins/Components/
cp -R "plugin_build/GuitarStemSplit_artefacts/VST3/Guitar Stem Split.vst3" ~/Library/Audio/Plug-Ins/VST3/
```

Then validate:

```bash
auval -v aufx Gss1 Open
```

### 6. Runtime Behavior In The Standalone App

- The standalone app is the primary workflow for iterative development.
- You choose an input audio file and an export directory in the UI.
- Clicking `Split To 6 Stems + Lead/Rhythm` launches a fully local offline background job.
- If `MVSEP_API_TOKEN` or `~/.guitar_stem_split/mvsep_api_token.txt` is available, lead/rhythm guitar can be generated through the MVSep cloud API instead of the local fallback splitter.
- Results are written into the folder you selected, with `manifest.json` describing every exported file.

If you build AU/VST3 formats as well, they share the same backend and resource bundling.

## Packaging Notes

- Runtime can be fully local, or hybrid local+cloud when you enable the MVSep API guitar stage.
- You can pre-bundle Python dependencies and model weights into the plugin bundle `Resources/` folder.
- The plugin shell falls back to the system `python3` if a bundled runtime is not present.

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
