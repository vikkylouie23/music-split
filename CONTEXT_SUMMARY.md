# Context Summary

## Current Snapshot

- Date: `2026-03-30`
- Branch: `codex/core-ui-refactor`
- Stable rollback tag: `standalone-baseline-2026-03-24`
- Development target: standalone app only

## Product State

- `Separation / History / Settings` tab shell is in place
- Drag-and-drop source import works
- Original waveform preview supports seek, stop-at-cursor, return-to-start, and loop playback
- Stem lanes render aligned waveforms with per-stem `Solo / Mute`
- Stem lanes support grouped selection:
  - single-click select
  - `Command` multi-select
  - `Shift` range select
- Grouped `Solo / Mute` operations work on the current stem selection
- Stem files can be dragged directly from the app into Finder / Logic
- Standalone master volume rotary control is present
- Realtime pitch-preserved playback speed control is available at `35% / 50% / 75% / 85% / 100%`
- Spacebar toggles preview play/pause
- History records now include input `MD5`, export counts, and export previews

## Key Architecture

- Preview playback is editor-managed and standalone-specific
- Playback uses a synchronized timeline model shared by original preview, loop playback, and stem monitoring
- Realtime rate changes run through vendored `SoundTouch 2.4.0`
- Offline Python preview stretching remains only as a fallback safety path
- Python backend writes `manifest.json`, logs, and history entries

## Important Files

- Main UI: [plugin/Source/PluginEditor.cpp](/Users/mac/Documents/Guitar%20Split%20AI/plugin/Source/PluginEditor.cpp)
- Main UI header: [plugin/Source/PluginEditor.h](/Users/mac/Documents/Guitar%20Split%20AI/plugin/Source/PluginEditor.h)
- Realtime speed engine: [plugin/Source/RealtimeTimeStretchAudioSource.cpp](/Users/mac/Documents/Guitar%20Split%20AI/plugin/Source/RealtimeTimeStretchAudioSource.cpp)
- Waveform renderer: [plugin/Source/WaveformOverview.cpp](/Users/mac/Documents/Guitar%20Split%20AI/plugin/Source/WaveformOverview.cpp)
- Stem lane UI: [plugin/Source/StemLaneView.cpp](/Users/mac/Documents/Guitar%20Split%20AI/plugin/Source/StemLaneView.cpp)
- Backend launcher: [plugin/Source/BackendBridge.cpp](/Users/mac/Documents/Guitar%20Split%20AI/plugin/Source/BackendBridge.cpp)
- History helpers: [python/guitar_stem_split/history.py](/Users/mac/Documents/Guitar%20Split%20AI/python/guitar_stem_split/history.py)
- Build integration: [CMakeLists.txt](/Users/mac/Documents/Guitar%20Split%20AI/CMakeLists.txt)
- Vendored SoundTouch notes: [third_party/soundtouch/VENDORED.md](/Users/mac/Documents/Guitar%20Split%20AI/third_party/soundtouch/VENDORED.md)

## Recent Checkpoints

- `5c9b251` realtime SoundTouch playback baseline
- `ebe42af` slow-speed tuning and `35% / 85%` playback steps
- `5adf458` visual system and waveform rendering polish
- `eae05c8` action-panel alignment refinement
- `32c213f` standalone stem drag export workflow
- `2c56eba` grouped stem selection and spacebar playback
- `7b1bbec` history MD5 and export detail tracking

## Verification Status

- `zsh ./scripts/run_tests.sh` passes
- `plugin_build/gss_preview_smoke` passes
- `plugin_build/gss_realtime_stretch_smoke` passes
- User-verified manually:
  - realtime speed switching feels instant
  - grouped stem drag works into Logic
  - grouped selection and grouped `S / M` work as expected

## Recommended Next Work

- Expand `Settings` into a fuller standalone control page:
  - local token management
  - persistent default paths
  - audio device routing/preferences
- Continue improving history browsing and export management
- Begin the next major feature/UI iteration from this branch state
