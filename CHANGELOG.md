# Changelog

## standalone-baseline-2026-03-24

- Established the standalone app as the primary development target.
- Stabilized backend launch with a safe fallback from bundled Python to `/usr/bin/python3`.
- Fixed the false-success path where the backend could exit immediately without writing outputs.
- Fixed the UI freeze caused by blocking child-process output reads on the message thread.
- Added clearer runtime progress reporting with chunk/export telemetry and elapsed time in the UI.
- Added safer build, test, and cleanup scripts for iterative local development.
