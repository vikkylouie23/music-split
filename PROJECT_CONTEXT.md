# Project Context

Last updated: `2026-03-30`

## Purpose

`Guitar Stem Split` is a macOS standalone workstation for offline music source separation and guitar-focused practice/export workflows.

- Stage 1: split a song into 6 stems with `HTDemucs`
- Stage 2: optionally split guitar content into `Lead Guitar` and `Rhythm Guitar`
- Primary product direction: standalone app only
- Current product emphasis: fast iteration, aligned preview playback, and export workflow quality

## Current Branch State

- Branch: `codex/core-ui-refactor`
- Working tree status at handoff: clean
- Stable rollback tag: `standalone-baseline-2026-03-24`

Recent checkpoint commits:

- `5c9b251` Add realtime SoundTouch playback and context summary
- `ebe42af` Tune slow-speed playback and replace 25 with 35 percent
- `5adf458` Polish standalone visual system and waveform rendering
- `eae05c8` Refine standalone action-panel alignment
- `32c213f` Add standalone stem drag export workflow
- `2c56eba` Add grouped stem selection and spacebar playback
- `7b1bbec` Enhance history records with md5 and export details

## Current Product Features

### Separation tab

- drag-and-drop or chooser-based source import
- original waveform preview
- loop playback, return-to-start, seek-on-click
- realtime pitch-preserved playback rates: `35% / 50% / 75% / 85% / 100%`
- `Play / Stop / Loop / Return` controls
- spacebar play/pause shortcut
- standalone master volume rotary control
- stem multi-track display
- per-stem `Solo / Mute`
- grouped stem selection:
  - click for single selection
  - `Command` for additive multi-select
  - `Shift` for range select
- grouped `Solo / Mute` across the current selection
- grouped stem drag export into Finder / Logic

### History tab

- task list sourced from persistent history json
- task details include:
  - input filename
  - process mode
  - splitter
  - output format / bitrate
  - success / failure
  - created time
  - input `MD5`
  - export counts
  - export preview list
  - guitar split hash when available

### Settings tab

- baseline shell exists
- current settings coverage is still partial
- audio device visibility is present
- token/path/device management is still a natural next iteration target

## Core Architecture

### JUCE app side

Important files:

- [plugin/Source/PluginEditor.cpp](/Users/mac/Documents/Guitar%20Split%20AI/plugin/Source/PluginEditor.cpp)
- [plugin/Source/PluginEditor.h](/Users/mac/Documents/Guitar%20Split%20AI/plugin/Source/PluginEditor.h)
- [plugin/Source/PluginProcessor.cpp](/Users/mac/Documents/Guitar%20Split%20AI/plugin/Source/PluginProcessor.cpp)
- [plugin/Source/PluginProcessor.h](/Users/mac/Documents/Guitar%20Split%20AI/plugin/Source/PluginProcessor.h)
- [plugin/Source/BackendBridge.cpp](/Users/mac/Documents/Guitar%20Split%20AI/plugin/Source/BackendBridge.cpp)
- [plugin/Source/WaveformOverview.cpp](/Users/mac/Documents/Guitar%20Split%20AI/plugin/Source/WaveformOverview.cpp)
- [plugin/Source/StemLaneView.cpp](/Users/mac/Documents/Guitar%20Split%20AI/plugin/Source/StemLaneView.cpp)
- [plugin/Source/RealtimeTimeStretchAudioSource.cpp](/Users/mac/Documents/Guitar%20Split%20AI/plugin/Source/RealtimeTimeStretchAudioSource.cpp)
- [plugin/Source/Theme.cpp](/Users/mac/Documents/Guitar%20Split%20AI/plugin/Source/Theme.cpp)

Important behavior:

- preview playback is editor-managed and standalone-specific
- preview is not driven purely by plugin `processBlock`
- original preview and stem monitoring share a synchronized timeline
- realtime speed uses vendored `SoundTouch 2.4.0`
- stem export drag uses JUCE external file drag-drop

### Python backend

Important files:

- [python/guitar_stem_split/cli.py](/Users/mac/Documents/Guitar%20Split%20AI/python/guitar_stem_split/cli.py)
- [python/guitar_stem_split/pipeline.py](/Users/mac/Documents/Guitar%20Split%20AI/python/guitar_stem_split/pipeline.py)
- [python/guitar_stem_split/history.py](/Users/mac/Documents/Guitar%20Split%20AI/python/guitar_stem_split/history.py)
- [python/guitar_stem_split/config.py](/Users/mac/Documents/Guitar%20Split%20AI/python/guitar_stem_split/config.py)
- [python/guitar_stem_split/models/demucs_stage.py](/Users/mac/Documents/Guitar%20Split%20AI/python/guitar_stem_split/models/demucs_stage.py)
- [python/guitar_stem_split/models/bandsplit_rnn.py](/Users/mac/Documents/Guitar%20Split%20AI/python/guitar_stem_split/models/bandsplit_rnn.py)
- [python/guitar_stem_split/models/mvsep_api.py](/Users/mac/Documents/Guitar%20Split%20AI/python/guitar_stem_split/models/mvsep_api.py)

Current backend notes:

- writes `manifest.json`, status, logs, and history
- history now stores `MD5` and export metadata
- `MVSep` remains optional

## Current Runtime Defaults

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

## Paths and Resources

### Repo structure

See [PROJECT_RESOURCES.md](/Users/mac/Documents/Guitar%20Split%20AI/PROJECT_RESOURCES.md) for the current resource inventory.

### External state

- history: `~/Library/Application Support/Guitar Stem Split/history.json`
- legacy history fallback: `~/.guitar_stem_split/history.json`
- optional MVSep token file: `~/.guitar_stem_split/mvsep_api_token.txt`

### Models

- `models/demucs/torch-cache/`
- `models/bandsplit/bandsplit_lead_rhythm.ckpt`

### App output

- `plugin_build/GuitarStemSplit_artefacts/Standalone/Guitar Stem Split.app`

## Verification Snapshot

Verified locally:

- `zsh ./scripts/run_tests.sh`
- `plugin_build/gss_preview_smoke`
- `plugin_build/gss_realtime_stretch_smoke`

User-verified manually:

- realtime speed switching
- grouped stem selection
- grouped stem drag to Logic
- grouped `Solo / Mute`

## Recommended Resume Point

The most natural next major iteration is to deepen the `Settings` and `History` areas while preserving the already-stable standalone preview/export workflow.

Best immediate candidates:

1. local token management UI
2. persistent default export path management
3. richer audio device selection and routing controls
4. deeper history/export library browsing
