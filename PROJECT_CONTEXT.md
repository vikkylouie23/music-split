# Project Context

Last updated: 2026-03-25

## Purpose

`Guitar Stem Split` is a macOS standalone app for offline music source separation.

- Stage 1: split a song into 6 stems with `HTDemucs` (`drums`, `bass`, `other`, `vocals`, `guitar`, `piano`)
- Stage 2: optionally split the guitar content into `Lead Guitar` and `Rhythm Guitar`
- Primary development target: `Standalone` app only
- Current repo direction: keep the app usable for iterative local development, preview, and export

## Current Snapshot

- Branch: `codex/core-ui-refactor`
- Stable rollback tag: `standalone-baseline-2026-03-24`
- Working tree is dirty
- Current local work is focused on standalone preview transport and realtime pitch-preserved speed control

## Current Product State

The standalone app currently includes:

- `Separation / History / Settings` tab layout
- drag-and-drop or chooser-based source import
- original-track waveform preview
- loop playback and return-to-start transport controls
- per-stem waveform lanes with `Solo / Mute`
- monitored stem playback aligned to the same transport timeline
- standalone master volume knob
- realtime pitch-preserved playback speed buttons at `35% / 50% / 75% / 85% / 100%`
- offline separation/export pipeline launched from the UI

## Important Reality Check

The repo is operational as code, but clean `Lead Guitar` / `Rhythm Guitar` quality still depends on the checkpoint or service being used.

- `HTDemucs 6s` is available and integrated
- local lead/rhythm split uses `BandSplitRNN` when a checkpoint is present
- if no suitable local checkpoint is bundled, the result quality is limited
- optional `MVSep` integration exists for cloud-based lead/rhythm splitting

## Default Runtime Behavior

Current defaults in the codebase:

- guitar splitter: `local`
- process mode: `stems-only`
- output format: `mp3`
- mp3 bitrate: `192 kbps`
- device: `auto`

Supported input formats:

- `.wav`
- `.mp3`
- `.flac`
- `.m4a`

## Architecture

### Python backend

Main backend flow:

1. CLI entry starts `guitar-stem-split separate`
2. `run_pipeline()` validates input and resolves preset/device
3. `DemucsStage` writes stage-1 stem outputs when needed
4. lead/rhythm split runs through `MVSep` or local `BandSplitSeparator`
5. optional mid/side debug exports are generated
6. `manifest.json`, status updates, logs, and history are written

Important backend files:

- `python/guitar_stem_split/cli.py`
- `python/guitar_stem_split/pipeline.py`
- `python/guitar_stem_split/config.py`
- `python/guitar_stem_split/history.py`
- `python/guitar_stem_split/models/demucs_stage.py`
- `python/guitar_stem_split/models/bandsplit_rnn.py`
- `python/guitar_stem_split/models/mvsep_api.py`

### JUCE standalone app

Main standalone pieces:

- `PluginEditor.*`: main UI, transport, tabs, preview, stem monitoring
- `PluginProcessor.*`: app state, parameters, preview transport wiring, backend launch
- `BackendBridge.*`: starts the Python process, watches status/log files, reports progress back to the UI
- `WaveformOverview.*`: original waveform view
- `StemLaneView.*`: stem lane UI and monitoring controls
- `RealtimeTimeStretchAudioSource.*`: realtime pitch-preserved speed control

Important app behavior:

- preview playback is editor-managed and standalone-specific
- preview is not driven by plugin `processBlock` semantics alone
- original preview and stem-monitor playback share a synchronized timeline model
- realtime rate changes use vendored `SoundTouch 2.4.0`
- the older Python preview-stretch path remains as a fallback/safety path

## Build and Packaging

Main build file:

- `CMakeLists.txt`

Important build facts:

- JUCE can come from local `JUCE_DIR` or FetchContent
- only `Standalone` format is built
- backend Python, models, and runtime are copied into the app bundle resources
- `SoundTouch` is vendored and built as a static library inside the project

Useful commands:

```bash
./scripts/build_standalone.sh
./scripts/build_macos.sh
./scripts/package_runtime.sh
zsh ./scripts/run_tests.sh
zsh ./scripts/restore_standalone_baseline.sh
```

Typical app output:

- `plugin_build/GuitarStemSplit_artefacts/Standalone/Guitar Stem Split.app`

## Models and State

Expected local model locations:

- `models/demucs/torch-cache/`
- `models/bandsplit/bandsplit_lead_rhythm.ckpt`

Important local state locations outside the repo:

- history: `~/Library/Application Support/Guitar Stem Split/history.json`
- legacy history fallback: `~/.guitar_stem_split/history.json`
- optional MVSep token file: `~/.guitar_stem_split/mvsep_api_token.txt`

## Current Uncommitted Work

Local uncommitted changes currently touch:

- `CHANGELOG.md`
- `CONTEXT_SUMMARY.md`
- `README.md`
- `plugin/Source/PluginEditor.cpp`
- `plugin/Source/PluginEditor.h`
- `plugin/Source/RealtimeTimeStretchAudioSource.cpp`
- `tools/gss_realtime_stretch_smoke.cpp`

What those edits are doing:

- changed preview speed UI from `25% / 50% / 75% / 100%` to `35% / 50% / 75% / 85% / 100%`
- clamped realtime playback speed range to `0.35` through `1.0`
- added rate-dependent `SoundTouch` tuning for slower playback quality
- expanded the realtime stretch smoke test to cover `35%` and `85%`
- updated docs/changelog to match the new speed set

## Verification Status

Verified locally on 2026-03-25:

- `zsh ./scripts/run_tests.sh` -> passed
- `plugin_build/gss_realtime_stretch_smoke` -> passed
- `plugin_build/gss_preview_smoke /tmp/gss_preview_smoke.wav` -> passed

Observed smoke outputs:

- preview smoke: `loaded=1 playing=1 length=1 max=0.199982`
- realtime stretch smoke: `available=1 rate=1 max=0.25`

## Known Constraints and Risks

- the repo is strongest as a standalone app, not as a DAW plugin product right now
- lead/rhythm quality is still bottlenecked by model availability and checkpoint quality
- `MVSep` is optional and introduces a cloud dependency if enabled
- preview transport work is active, so future edits should preserve synchronized behavior across:
  - original preview
  - loop playback
  - stem monitor playback
  - speed switching

## Good Resume Points

If resuming development after switching accounts, the most natural next tasks are:

1. Continue tuning `SoundTouch` settings for better low-speed audio quality
2. Run more manual QA on loop + stem monitoring + speed-change combinations
3. Decide whether to commit the current realtime speed changes as a focused checkpoint
4. Keep docs and release notes aligned with the actual speed options and standalone behavior

## Resume Prompt

Use this as a starter prompt in a new account if needed:

```text
Read PROJECT_CONTEXT.md first, then continue work on the Guitar Stem Split standalone app in /Users/mac/Documents/Guitar Split AI. The current branch is codex/core-ui-refactor. Focus on the standalone preview transport and realtime pitch-preserved speed control work, preserve synchronized playback behavior, and respect existing uncommitted changes.
```
