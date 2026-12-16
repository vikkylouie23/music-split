# Changelog

## 2026-12-17 · Local practice build

- New runs preserve earlier files. The worker and CLI share job IDs, presets, model lookup, history and output metadata. The editor follows the selected job through completion.
- Practice view puts guitar first, with direct monitoring choices, A/B controls, click settings and realtime speed and pitch. Each library entry saves its own mix and practice state.
- Local and cloud choices are separate. The app identifies feature-based estimates and requires confirmation before uploading a song.
- Added M4A decoding, download selection fixes, portable practice exports, independent lead/rhythm reference metrics and isolated editor tests.
- Standalone, AU and VST3 now include local resources. Bundle verification checks model digests, source freshness, version and an offline CPU inference.

## mixer-volumes-idle-unload-2026-10-18

- Per-stem volume: every stem lane gains a 0–150% volume slider (between M and the drag handle) applied live through the transport gain and persisted per song (`volumes` in workspace state) — quiet the vocals, boost the guitar, without touching solo/mute.
- Click volume: the metronome gets a 0–150% slider next to the Count-in toggle (`click_volume` in workspace state).
- Daemon idle unload: after 15 minutes without a job the daemon releases its cached model weights so an all-day practice session stops pinning RAM; the next job reloads on demand. `GSS_DAEMON_IDLE_UNLOAD_SECS` overrides (0 disables). `ModelPool.clear()` is unit-tested.

## release-prep-grid-polish-2026-10-18

- Release packaging (source + standalone app model, plugin signing parked): `CREDITS.md` (dependency/model/font license table incl. the JUCE AGPLv3 decision), `RELEASE_NOTES.md` (v0.1.0 draft + publishing checklist), and `scripts/package_release.sh` which verifies weights, ad-hoc re-signs the app (a zip invalidates the original signature), and assembles a versioned zip with SHA-256 — verified end-to-end (474 MB output). `releases/*.zip` is gitignored.
- Beat-group preset dropdown (4 / 3 / 3+2 / 2+3 / 3+3 / 3+2+2 / 2+2+3 / 3+3+3) fills the free-text field and stays in sync with the active pattern; custom input remains.
- Unparseable beat-group text turns red immediately instead of waiting for the focus-lost revert.
- Loop points snap to the beat grid for both mouse selection and the `[` / `]` keyboard flow; hold Shift for free placement.

## review-fixes-2026-10-18

- Review pass over the beat-grid / import-preview / daemon / responsiveness changes; four fixes:
  - Import cancel-token poisoning: cancelling during expansion or the playlist dialog and then confirming the download used to carry the already-set cancel flag, so the run bailed out after the first item. Downloads now always mint a fresh token.
  - Daemon jobs had no stall watchdog (the direct path had one): job snapshots now carry the pipeline status timestamp and a 30-minute watchdog fails the job — active only while running (a long-queued job legitimately waits behind another) and reset on the queued→running transition.
  - The worker left `<job>.status.json.cancel` markers behind after cancelled jobs; they are now removed when the job ends (unit-tested).
  - Escape now cancels an in-progress Alt-drag on the beat grid instead of only clearing the loop.
- Verified during review: JUCE `CriticalSection` is recursive (pthread `PTHREAD_MUTEX_RECURSIVE`), so the daemon shutdown re-entry under a held lock is safe; cooperative cancellation on a real running job lands in `cancelled` within ~2 s; the daemon-mode empty `status.statusFile` is never read by the UI.

## layout-tap-daemon-tuning-2026-10-18

- Transport card layout: 「Reveal Exports」/「Open Log」 moved from a dedicated bottom row (which overflowed the card column at the default 1440x900 window) to the right end of the transport button row; the right-hand column now fits cleanly with nothing clipped.
- BPM tap tempo: a `Tap` button next to the BPM field averages the last six taps (2.5 s reset window) to set the click tempo, updating the metronome, editors and workspace state live.
- Daemon timing measured end-to-end on real weights (90 s stereo file, stems-only, MPS): cold job 34.7 s vs warm 29.4 s — the model load costs ~5 s once per session and every later job skips it; the honest takeaway is that inference dominates, so the win is per-task seconds rather than minutes for stems-only runs (full workflows additionally reuse the BandSplit weights).
- AU host-side smoke: `auval -v aufx Gss1 Open` passes Apple's validation (render tests across sample rates, parameter scheduling, MIDI) after installing the built component into `~/Library/Audio/Plug-Ins/Components`. Signing/notarization remain deferred pending an Apple Developer identity.
- Local model cache bootstrapped: `htdemucs_6s` weights downloaded into `models/demucs/torch-cache` (via the demucs loader); the earlier 4-source `htdemucs` checkpoint alone cannot drive the 6-stem config.

## daemon-wiring-2026-10-18

- The app now runs separations through the persistent daemon: `BackendBridge` checks `GET /health` on the local `guitar-stem-split serve` process, starts one if needed (first job shows "starting daemon" while weights load once), submits jobs over `POST /jobs` and polls the HTTP snapshot instead of spawning a per-job Python process. Model weights stay loaded across jobs, so back-to-back runs skip the repeated Demucs/BandSplit load entirely. Any daemon failure (submit error, lost connection, startup timeout of 45 s) falls back transparently to the classic per-job process; `GSS_DISABLE_DAEMON=1` forces the old path and `GSS_DAEMON_PORT` overrides the default 8331.
- Cooperative cancellation: `POST /jobs/<id>/cancel` drops a `<job>.status.json.cancel` marker; pipeline checkpoints (Demucs chunks, BS-RoFormer stages, BandSplit, stage boundaries) poll the marker via `StatusReporter.raise_if_cancelled()` and abort into a dedicated `cancelled` job state. Cancelling an app job keeps the daemon warm for the next run; the daemon process is terminated on app quit.
- `GET /jobs/<id>` snapshots now merge `summary`, `running`, `finished`, `failed` and `error` from the job status file so the C++ poller consumes the same protocol as the per-job path; job payloads support `model_preset` resolution mirroring the CLI's `--model-preset`.
- Worker tests extended to 10 (snapshot merge, running-job cancel, model-preset payload resolution); verified live against a real `serve` process (health, submit, failure path, cancel endpoint). 75 Python tests green.

## ui-responsiveness-2026-10-18

- UI stalls fixed: `workspace-state` (and every lightweight CLI command) no longer imports the torch stack — `python/guitar_stem_split/__init__.py` now exposes `run_pipeline` lazily and `cli.py` imports `pipeline` / `mvsep_api` inside the commands that need them. The app's workspace save/load helper dropped from ~1.4 s to ~45 ms per invocation, which used to freeze the message thread on stop, song switch and the 1.5 s debounce after any workspace change.
- Workspace saves now run on a background thread (unique temp state file per save); shutdown keeps a synchronous save that first waits for in-flight async saves so an older snapshot cannot land after the final one.
- Idle CPU: the editor timer drops from 60 Hz to 15 Hz when nothing is playing or counting in, and returns to 60 Hz for smooth playheads during playback/count-in.
- `MetronomeAudioSource::setBeatGroupPattern` short-circuits when the pattern is unchanged, so the 60 Hz sync tick no longer takes the audio lock and allocates every frame.

## beatgrid-groups-import-preview-2026-10-18

- Beat groups: the transport gains a `Group` field next to BPM/Offset accepting patterns like `4` or `3+2+2`; beats stay evenly spaced while each group start is accented and the cycle start is a downbeat (three audible click levels). Count-in now spans one full pattern cycle, and the pattern persists per song (`beat_pattern` in workspace state).
- Visual beat grid: the original-track waveform overlays the click grid — short white feet on every beat, taller cyan lines on group starts, full-height bar lines on cycle starts (density fallbacks hide plain beats then accents when zoomed far out). Alt-drag anywhere on the waveform to scrub the grid offset in 1 ms steps; the Offset field, metronome and workspace state follow live.
- Metronome fix: a click landing exactly on an audio-block boundary (notably the first beat when playing from position zero with no offset) was previously dropped; the boundary epsilon now keeps it (covered by the extended `gss_metronome_smoke`, which also asserts the 3+2+2 accent placement and amplitude tiers).
- Import preview before download: pasted/searched links are now all expanded up front; playlists, albums and multi-P entries open a selection dialog (titles, uploaders, per-entry checkboxes, select/deselect all, live count) and only the checked entries are downloaded. Single videos and direct links still import without an extra step.
- Transport card layout fix: the four content rows (transport buttons, status line, speed pills, tempo inputs) previously overflowed the card's bottom edge by ~16 px; rows and padding were tightened so everything sits inside the card at its minimum height.
- UI snapshot tool now also renders `ui_waveform_grid.png`, `ui_waveform_isolated.png`, `ui_transport_card.png` and `ui_playlist_preview.png`, and prints a pixel-level beat-grid tick count (48 expected for 30 s @ 96 BPM) plus the transport card geometry for layout regressions.

## docs-2026-10-18

- README gains a Project Status section summarizing the P0/P1/P2 work; added HANDOFF.md with remaining tasks, key files, verification commands and environment caveats for the next maintainer.

## competitive-p2-beatgrid-lite-2026-10-16

- Manual tempo/offset: the transport now has BPM and Offset (ms) fields; typed values override the detected BPM and shift the click grid, so a drifting detected tempo can be corrected by hand.
- The metronome honors the beat offset in playback and count-in (verified by smoke: 120 BPM + 250 ms offset puts the first click at 0.244 s).
- BPM/offset persist per song through the existing workspace state (saved with solo/mute/loop/speed/key).

## competitive-p2-playlists-i18n-dynamic-2026-10-16

- Playlist / collection expansion: the import queue now inspects every pasted or searched URL with `expand-url` first; playlists, albums and bilibili multi-P videos are expanded into individual queue items (bounded at 200 items / 40 expansions per run).
- Dynamic i18n: backend status messages (stage progress, chunk/export telemetry, running summary, done line) are translated at display time while the Python status protocol stays English, so the app's prefix parsing is unaffected; import summaries and step lists are translated too.
- README gains an honest comparison table (vs StemDeck/StemRoller and Moises/LALAL.AI).

## competitive-p2-search-2026-10-16

- In-app search: the import dialog now searches YouTube and Bilibili (`ytsearch` / `bilisearch`), lists results with title, uploader and duration, and imports any number of selected rows plus pasted links.
- Bilibili search fixes: browser-like headers avoid HTTP 412, and flat search entries get their titles resolved lazily (bilibili's flat results carry ids only).
- New `search-urls` CLI command (metadata only) backing the dialog; live-verified against YouTube and Bilibili; 69 Python tests green.

## competitive-p2-import-queue-bilibili-2026-10-16

- Import queue: the URL dialog accepts multiple links (one per line) and downloads them sequentially in the background with per-item progress; clicking the Import Link button again cancels after the current item.
- Bilibili support: b23.tv short links are resolved to canonical video URLs before download; browser cookies can be reused (`--cookies-from-browser safari|chrome|edge|firefox`, also exposed as a dialog option) for login-required quality.
- Download filenames now include the source id to avoid same-title collisions.
- Verified the queue path end-to-end against a local HTTP server (two files); 64 Python tests green.

## competitive-p2-import-ui-i18n-2026-10-16

- Added the in-app URL import flow: an "Import Link" button opens a styled dialog (URL + MP3/WAV/FLAC), downloads via the Python `import-url` command in a background thread, then opens the split configuration with the downloaded file prefilled.
- Import requires ffmpeg for MP3/FLAC conversion with an actionable error (`brew install ffmpeg`); `--keep-original` downloads the source audio unchanged.
- Completed the i18n sweep: every static UI string (panels, transport, dialogs, settings, history, MVSep states, error prefixes) now flows through the `Strings` table with Chinese translations and automatic locale detection.
- Verified the import path end-to-end against a local HTTP server and the error path without ffmpeg.

## competitive-p1b-p2start-2026-10-16

- Finished P1: metronome click track (BPM from the latest run) with one-bar count-in in the standalone transport.
- Finished P1: workspace state wired into the app — restores solo/mute/loop/speed/key on song load, saves on stop/song switch/quit (debounced).
- Started P2: plugin formats now build Standalone + VST3 + AU; added `import-url` (yt-dlp, single-track audio); added `Strings` i18n table with automatic Chinese locale detection (`GSS_LANG=zh` to force); added public `ROADMAP.md`.

## competitive-p1-2026-10-16

- Added practice package export (`practice-package` command): solo + backing + original (+ lead/rhythm) with a single-file offline HTML player (track switching, A-B loop, pitch-preserved slow-down).
- Added dual-guitar L/R split (`lr-split` command): detects dual-panned guitar stems and exports left-only / right-only files.
- Added workspace state persistence (`workspace-state` command) storing volume/solo/mute/loop/speed/key per history entry.
- Added transpose (key shift, ±12 semitones) to both preview paths: realtime SoundTouch pitch shift in the standalone transport and `--semitones` support in the offline Python preview renderer.

## competitive-p0-2026-10-16

- Added model integrity layer: `models/model_checksums.json` + `models/MODEL_LICENSES.md`, SHA-256 verification in `scripts/bootstrap_models.py` (pinned becruily commit) and before `BSRoformerStage` / `BandSplitSeparator` load.
- Added `--guitar-stem-model becruily` so the full pipeline can re-extract the guitar lane from the source mix with the becruily Mel-Band RoFormer instead of the Demucs guitar stem.
- Added guitar-extraction benchmark harness (`scripts/benchmark_guitar.py`, `BENCHMARK.md`) comparing `htdemucs` / `becruily` / `bandsplit-local` strategies with vocal-bleed, quiet-passage, stereo-width and spectral proxy metrics.
- Added persistent separation daemon (`guitar-stem-split serve`) with a shared `ModelPool` that reuses loaded Demucs and BandSplitRNN weights across jobs (StemDeck-style worker win).
- Hardened `load_audio` with a soundfile fallback for torchaudio 2.7+ runtimes that lack torchcodec.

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
