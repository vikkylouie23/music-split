# Changelog

## standalone-realtime-speed-2026-03-25

- Added DAW-style waveform preview workflow in the standalone app, including original-track preview, loop playback, and stem lane monitoring.
- Added per-stem `Solo / Mute` monitoring with aligned transport behavior.
- Added standalone master volume control as a rotary knob.
- Replaced offline-only preview-rate switching with vendored `SoundTouch 2.4.0` realtime pitch-preserved speed control for `35% / 50% / 75% / 85% / 100%`.
- Kept the older Python preview-stretch path as a fallback safety path instead of the main playback path.
- Slimmed the vendored `SoundTouch` payload to only the files needed for this repo and documented the import in `third_party/soundtouch/VENDORED.md`.
- Added local smoke tests for standalone preview playback and realtime stretch playback.
- Added per-stem external file dragging from the standalone app into Finder / Logic-style destinations.

## standalone-baseline-2026-03-24

- Established the standalone app as the primary development target.
- Stabilized backend launch with a safe fallback from bundled Python to `/usr/bin/python3`.
- Fixed the false-success path where the backend could exit immediately without writing outputs.
- Fixed the UI freeze caused by blocking child-process output reads on the message thread.
- Added clearer runtime progress reporting with chunk/export telemetry and elapsed time in the UI.
- Added safer build, test, and cleanup scripts for iterative local development.
