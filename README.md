# Guitar Stem Split

`Guitar Stem Split` is a macOS standalone app and Python backend for offline music source separation. It extracts 6 stems with HTDemucs, then optionally runs a second guitar-focused stage to produce `Lead Guitar` and `Rhythm Guitar`.

## Highlights

- Offline-first standalone workflow built with JUCE
- 6-stem extraction with HTDemucs
- Offline guitar detail via audio features, an optional registered BandSplit checkpoint, or opt-in MVSep
- Separations run through a persistent local daemon, so model weights load once per session and every later job skips the cold start
- Source waveform preview with click-to-seek, drag-to-loop, and a beat-grid overlay you can Alt-drag into alignment
- Metronome with manual BPM (or tap tempo), beat grouping such as `3+2+2`, and one-bar count-in
- Stem monitoring, solo/mute, and realtime pitch-preserved preview speed switching
- Master level for standalone preview and host bypass for plug-ins
- Input workflow tuned for common song formats, including `.wav`, `.mp3`, `.flac`, and `.m4a`
- In-app YouTube/Bilibili search and a multi-link import queue; playlists and multi-P videos expand into a checkbox preview before anything downloads
- Per-stem colour coding across waveforms, lanes, and solo states
- Bundled Inter typography and vector icon transport controls, rendered identically on every machine

## Project Layout

```text
.
├── CMakeLists.txt
├── README.md
├── assets/
│   ├── fonts/          # Inter weights embedded via JUCE BinaryData
│   └── icons/          # fill-only SVG icons for transport and actions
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

## How This Compares

An honest comparison, in the spirit of StemDeck's own table — where this project stands versus the alternatives you might be weighing:

| | Guitar Stem Split | StemDeck / StemRoller | Moises / LALAL.AI |
|---|---|---|---|
| Price | Free, local build | Free / open source | Freemium subscription |
| Where it runs | On your Mac, offline | On your machine (web UI) | Cloud upload |
| Guitar depth | 6 stems + **Lead/Rhythm** second stage | 6 stems, single guitar lane | Varies by product |
| Practice tools | Slow preview, loop, transpose, click + count-in, offline practice package | Slow, loop, transpose, click, lyrics | Varies by product |
| Native app | JUCE standalone + VST3/AU targets | Tauri/Electron web UI | Mobile/desktop apps |
| Import | Local files + YouTube/Bilibili search & queue | YouTube/SoundCloud | Cloud catalogs |

Where the alternatives win: StemDeck is more polished and bundles lyrics, sections and 11 languages; commercial services separate faster on any hardware and need no setup. This project bets on guitar-specific separation quality and a native macOS practice workflow.

## Project Status (October 2026)

The competitive roadmap in [COMPETITIVE_ANALYSIS.md](COMPETITIVE_ANALYSIS.md) is implemented through P2, except the intentionally parked plugin-release work:

- **Separation quality (P0).** Benchmarked `htdemucs` / `becruily` / local BandSplit lead-rhythm (`scripts/benchmark_guitar.py`, [BENCHMARK.md](BENCHMARK.md)); optional `--guitar-stem-model becruily`; SHA-256-pinned models with [MODEL_LICENSES.md](models/MODEL_LICENSES.md); persistent daemon (`guitar-stem-split serve`) reusing loaded weights.
- **Practice workflow (P1).** Offline practice packages with a single-file HTML player; dual-guitar L/R split; per-song workspace state; transpose (±12 semitones); click track with one-bar count-in; manual BPM and beat-offset correction, beat grouping (`3+2+2`), and a visual beat grid on the waveform that can be Alt-dragged into alignment.
- **Import & polish (P2).** In-app YouTube/Bilibili search and multi-link queue with playlist/multi-P expansion, b23.tv resolution and optional browser cookies; English/Chinese UI (static and status strings); Standalone + VST3 + AU build targets; honest comparison and a public [ROADMAP.md](ROADMAP.md).

Beyond P2, the October 18 wave shipped:

- **Beat-grid practice tools** (`54de24c`): beat grouping with three accent levels, a waveform beat-grid overlay with Alt-drag offset scrubbing, and per-song persistence of BPM/offset/grouping.
- **Playlist import preview** (`54de24c`): expanded playlist/multi-P entries open a checkbox selection dialog before any download starts.
- **Responsiveness** (`2a0e49e`): lightweight CLI commands dropped from ~1.4 s to ~45 ms (lazy heavy imports), workspace saves moved off the message thread, idle timer downclocked to 15 Hz.
- **Daemon wiring** (`d50d63f`): the app submits separations to the persistent daemon with cooperative cancellation and automatic fallback to per-job processes.
- **Polish + validation** (`bf699a4`, `9b0d358`): tap tempo, transport layout fix, cold/warm daemon timing measured, and Apple's `auval` passes for the AU.

Remaining work, verification commands, and known constraints are in [HANDOFF.md](HANDOFF.md).

## Standalone Workflow

1. Drag in a file or choose **Add Song**. Choose a local workflow and a destination. The app creates a fresh subfolder on each run.
2. **6 Stems Only** exports guitar, vocals, drums, bass, piano and other. **Local 6 + 2** adds lead and rhythm estimates. **Guitar only** uses Mel-Band RoFormer and exports just the two guitar parts. The local development bundle uses audio features for the second stage unless you register a BandSplit checkpoint.
3. **MVSep** requires an explicit confirmation for each upload. It sends the full song to MVSep and can use account credits. A cloud stage failure can leave you with a useful six-stem result and a warning.
4. The current job loads into Practice on completion. You can select another track while it runs. Use Original, Guitar only, Backing track or Mix. Expand the detail lanes to solo lead or rhythm. The guitar parent and its parts are mutually exclusive during playback.
5. Seek on the waveform and mark A/B with the buttons or brackets. Shift bypasses snapping. Change speed, key or click settings. Reset practice clears stored loop and mix choices for this version.
6. Export an offline practice package or split stereo guitar channels from the Export menu. History links to each run's output, log and manifest. With JSON export off, the app keeps an internal manifest under `~/Library/Application Support/Guitar Stem Split/results/<job-id>/`.

## UI Design Notes

The standalone UI is styled entirely through `plugin/Source/Theme.h`/`.cpp` plus `plugin/Source/Icons.h`/`.cpp`. Things to know before touching them:

- **Typography.** Inter (Regular/Medium/SemiBold/Bold) is embedded through `juce_add_binary_data` from `assets/fonts/`, so rendering never depends on fonts installed on the target machine. BinaryData asset filenames must stay identifier-safe (no hyphens).
- **Per-stem palette.** `Theme::stemColour()` maps stem names to fixed colours: Lead Guitar amber, Rhythm Guitar mint, Drums coral, Bass violet, Vocals blue, Other slate. Waveforms, lane accents, and solo states all derive from this one function — add or change mappings there only.
- **Icons.** Transport and row actions use fill-only SVGs from `assets/icons/` loaded via `Icons::IconButton`. The recolour pass rewrites fills only, so stroked SVGs would render blank; keep icons as filled shapes.
- **Control coverage.** Buttons, sliders, combo boxes, toggle switches, progress bars, and popup menus are all drawn by `StudioLookAndFeel`. A new stock JUCE control added to the editor will fall back to default styling until it is covered there.

### Headless UI Snapshots

After changing anything visual, render the editor to PNG without launching the app:

```bash
cmake --build plugin_build/verified --target gss_ui_snapshot
zsh scripts/verify_workstation.sh
```

Build the standalone first. The script prints its isolated temporary directory and renders English and Chinese views at 1440 × 900 and 1120 × 700. It also tests cancellation, local full, Mel guitar-only, and direct six-stem runs with real bundled models and synthetic inputs. Each successful run checks the library, playback settings, A/B persistence and reset in a fresh editor. It also renders zoomed captures of the beat-grid overlay (`ui_waveform_grid.png`, `ui_waveform_isolated.png`), the transport card (`ui_transport_card.png`) and the playlist-selection dialog (`ui_playlist_preview.png`), and prints a pixel-level beat-grid tick count for regression checks.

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
   - optional: `models/mel_band_roformer_guitar/`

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

### Try Mel-Band RoFormer Guitar

This repo now has a convenience preset for the public `becruily/mel-band-roformer-guitar` checkpoint.

1. Bootstrap the required inference repo and model files:

   ```bash
   python3 scripts/bootstrap_models.py --mel-band-roformer-guitar
   ```

2. Run the guitar-only preset and let the local BandSplit stage turn the extracted guitar into `Lead Guitar` and `Rhythm Guitar`:

   ```bash
   guitar-stem-split separate \
     --input /absolute/path/song.mp3 \
     --output /absolute/path/output-mel-band-roformer-guitar \
     --model-preset mel-band-roformer-guitar \
     --output-format wav
   ```

This preset resolves to:

- `--stems-backend bs-roformer`
- `--bs-roformer-model-type mel_band_roformer`
- `--process-mode guitar-only`
- `--guitar-splitter local`

The becruily model can also replace only the guitar lane inside a normal 6-stem run:

```bash
guitar-stem-split separate \
  --input /absolute/path/song.mp3 \
  --output /absolute/path/output \
  --guitar-stem-model becruily
```

Note the becruily checkpoint is non-commercial; see `models/MODEL_LICENSES.md`.

### Guitar extraction benchmark

Compare guitar-stem strategies (Demucs vs becruily vs local BandSplit lead/rhythm) with
reproducible proxy metrics:

```bash
runtime/bin/python scripts/benchmark_guitar.py --tracks /path/to/songs --output benchmark_results
```

Methodology, caveats, and the CI synthetic-track mode are in `BENCHMARK.md`.

### Persistent separation daemon

Run a local daemon that keeps Demucs and BandSplitRNN weights loaded across jobs:

```bash
guitar-stem-split serve --host 127.0.0.1 --port 8331
curl -X POST http://127.0.0.1:8331/jobs -H 'Content-Type: application/json' \
  -d '{"input": "/absolute/path/song.mp3", "output": "/absolute/path/output", "device": "auto"}'
```

The app starts a private local daemon with a random port and per-instance token.
`GSS_DAEMON_PORT` overrides the app port. The CLI defaults to 8331 and accepts
`GSS_DAEMON_TOKEN` for clients sending the `X-GSS-Token` header. The app falls
back to a child process if startup fails, and monitors the same job ID after
an uncertain submission. Use `GSS_DISABLE_DAEMON=1` for direct jobs. Cancel
from the status row or with `POST /jobs/<id>/cancel`. Cancellation is
cooperative. The idle model timeout defaults to 15 minutes and can be changed
with `GSS_DAEMON_IDLE_UNLOAD_SECS` (zero keeps the cache).

Model downloads and weight files are SHA-256 verified via `models/model_checksums.json`.

### Practice package export

Turn a completed run into a portable practice package with an offline single-file player:

```bash
guitar-stem-split practice-package --manifest-dir /absolute/path/output
```

The package contains the instrument alone, the backing track, the original, the lead/rhythm
guitar pair when available, and `player.html` with per-track switching, A-B loop and
pitch-preserved slow-down.

### Dual-guitar L/R split

When the guitar stem is dual-panned (two guitars left and right), split them apart:

```bash
guitar-stem-split lr-split --guitar /absolute/path/song_guitar.wav
```

### Workspace state

Persist per-song practice state (volume, solo/mute, loop, speed, key) in history:

```bash
guitar-stem-split workspace-state save --entry <history-id-or-md5> --state-file state.json
guitar-stem-split workspace-state load --entry <history-id-or-md5>
```

The standalone app now saves and restores this state automatically (solo/mute, loop,
speed and key shift) when you load a song, stop playback, switch songs, or quit.

### Metronome and count-in

The transport now has a click track at the detected song BPM (available after a run)
and a one-bar count-in before playback. The beat grid is tunable by hand:

- **BPM** overrides the detected tempo (or tap the **Tap** button in time with
  the music to measure it); **Offset (ms)** shifts the grid in time; the click
  itself has its own volume slider next to the Count-in toggle.
- Every stem lane has a 0–150% volume slider — balance the mix you practise
  against (mute-less vocal ducking, guitar boost) and it is saved per song.
- **Group** sets the beat grouping, e.g. `4` or `3+2+2` for grouped meters —
  group starts get accented clicks and the bar start a stronger downbeat.
- The original-track waveform overlays the grid; **Alt-drag** on the waveform to
  scrub the offset until the lines line up with the music.
- BPM, offset and grouping persist per song with the rest of the workspace state.

### Import from a URL

```bash
guitar-stem-split import-url --url "https://..." --output /absolute/path/folder
```

Only import content you have the rights to process. Downloads are single-track, audio-only.
MP3/WAV/FLAC conversion requires `ffmpeg` (`brew install ffmpeg`); `--keep-original`
downloads the source stream unchanged. The standalone app exposes the same flow through
the **Import Link** button in the source panel, where you can paste several links at once
(the queue downloads them one by one and can be cancelled between items).

YouTube and Bilibili links are supported. b23.tv short links are resolved automatically,
and `--cookies-from-browser safari|chrome|edge|firefox` (or the dialog checkbox) lets the
importer reuse a browser session for login-required content.

Playlist, album and multi-P links are expanded before anything downloads: the app lists
every entry with checkboxes so you can trim the queue first, then downloads only the
selected tracks.

The import dialog can also search directly:

```bash
guitar-stem-split search-urls --query "hotel california solo" --source bilibili --limit 8
```

Search returns metadata only (no download); pick results in the dialog to add them to the
import queue.

### Plugin formats and language

- `zsh scripts/build_macos.sh` builds and verifies **Standalone + VST3 + AU**. Each macOS bundle contains a private Python runtime, the backend, models and inference code. Builds use local ad-hoc signing. Public distribution still requires a signing and notarization decision.
- The UI follows the system language for its first set of high-visibility strings
  (Chinese when the system is Chinese; force with `GSS_LANG=zh`).
- See `ROADMAP.md` for what shipped and what is next.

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

This installs a **relocatable** [python-build-standalone](https://github.com/indygreg/python-build-standalone) distribution under `runtime/` plus the Python dependencies required by the backend and preview tooling. The runtime is arch-specific (`aarch64` or `x86_64`, matching the packaging machine) because standalone CPython builds are no longer published as universal2. Override the pinned release with `GSS_PBS_RELEASE` / `GSS_PYTHON_VERSION`.

At build time, `CMakeLists.txt` copies (replacing, not merging):

- `python/` into `Contents/Resources/backend/python`
- `models/` into `Contents/Resources/backend/models`
- `third_party/Music-Source-Separation-Training/` into `Contents/Resources/backend/third_party/Music-Source-Separation-Training`
- `runtime/` into `Contents/Resources/runtime`

### 3. Bundle model assets

Copy model files into the repository before building:

```bash
python3 scripts/bootstrap_models.py \
  --demucs-cache /absolute/path/to/torch-cache \
  --bandsplit-ckpt /absolute/path/to/bandsplit_lead_rhythm.ckpt
```

To bundle the public Mel-Band RoFormer guitar checkpoint as well:

```bash
python3 scripts/bootstrap_models.py \
  --demucs-cache /absolute/path/to/torch-cache \
  --bandsplit-ckpt /absolute/path/to/bandsplit_lead_rhythm.ckpt \
  --mel-band-roformer-guitar
```

That command also clones the required `Music-Source-Separation-Training` inference repo into `third_party/`, which is bundled into the standalone app for the Mel preset.

### 4. Build output

After a successful build, the standalone artifact is typically under:

- `plugin_build/verified/GuitarStemSplit_artefacts/Release/Standalone/Guitar Stem Split.app`

## Packaging Notes

- Runtime can stay fully local, or become hybrid local+cloud when you enable the MVSep stage.
- The bundled runtime is self-contained; the app resolves `runtime/lib/pythonX.Y/site-packages` by glob, so Python version upgrades do not require code changes.
- If the bundled runtime is absent, the standalone app falls back to the system `python3`.

## Releases

The local archive includes the standalone app, credits, model notes and release notes. To build it, run

```bash
zsh ./scripts/build_standalone.sh
zsh ./scripts/package_release.sh     # creates a unique zip under releases/
```

[`RELEASE_NOTES.md`](RELEASE_NOTES.md) holds the current draft and the
publishing checklist (license pick, clean-machine test, git tag);
[`CREDITS.md`](CREDITS.md) is the canonical credits/license table. Zips under
`releases/` are build artifacts and not committed.

### Baseline

The saved baseline release is `standalone-baseline-2026-03-24`; to return to
it later:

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
