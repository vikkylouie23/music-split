# Context Summary

## Current Snapshot

- Branch: `codex/core-ui-refactor`
- Stable standalone baseline tag: `standalone-baseline-2026-03-24`
- Current direction: standalone-only app, no plugin-format feature work planned

## Product State

- Professional dark standalone shell with `Separation / History / Settings`
- Drag-and-drop source import with original waveform rendering
- Standalone preview transport with seek, stop-at-cursor, return-to-start, and loop region playback
- Stem lanes with aligned waveform display plus per-stem `Solo / Mute`
- Stem lanes can drag finished stem files directly out to Finder / Logic
- Smooth source switching between original preview and monitored stem mix
- Master volume rotary control for standalone playback
- Realtime pitch-preserved playback speed control at `35% / 50% / 75% / 85% / 100%`

## Key Architecture

- Preview playback is editor-managed and standalone-specific, not driven by `processBlock`
- Unified timeline keeps original track, loop playback, and stem monitoring aligned
- Realtime speed control now runs through vendored `SoundTouch 2.4.0`
- Offline Python preview stretch remains as a fallback path if realtime stretch becomes unavailable

## Important Files

- Main editor: [PluginEditor.cpp](/Users/mac/Documents/Guitar%20Split%20AI/plugin/Source/PluginEditor.cpp)
- Main editor header: [PluginEditor.h](/Users/mac/Documents/Guitar%20Split%20AI/plugin/Source/PluginEditor.h)
- Realtime stretch wrapper: [RealtimeTimeStretchAudioSource.cpp](/Users/mac/Documents/Guitar%20Split%20AI/plugin/Source/RealtimeTimeStretchAudioSource.cpp)
- Waveform overview: [WaveformOverview.cpp](/Users/mac/Documents/Guitar%20Split%20AI/plugin/Source/WaveformOverview.cpp)
- Stem lane UI: [StemLaneView.cpp](/Users/mac/Documents/Guitar%20Split%20AI/plugin/Source/StemLaneView.cpp)
- Build integration: [CMakeLists.txt](/Users/mac/Documents/Guitar%20Split%20AI/CMakeLists.txt)
- Vendored SoundTouch notes: [VENDORED.md](/Users/mac/Documents/Guitar%20Split%20AI/third_party/soundtouch/VENDORED.md)

## Local Verification Status

- `gss_preview_smoke` passes
- `gss_realtime_stretch_smoke` passes
- User-verified manually:
  - realtime speed changes are instant
  - playback position stays aligned when switching rates
  - current standalone app feels smooth in practice

## Recommended Next Work

- Tune SoundTouch realtime parameters for slower-speed audio quality
- Expand long-run manual QA around loop + stem monitor + speed combinations
- Add lightweight release notes for future rollback/reference
