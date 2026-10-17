# Release Notes

Template + current draft for the first public drop. Fill the `TODO` markers
before publishing; the checklist in [`scripts/package_release.sh`](scripts/package_release.sh)
prints the same list when it builds a package.

---

## v0.1.0 — Unreleased (draft)

Offline, local-first stem separation for guitar practice on macOS (Apple
silicon). Source code and a packaged standalone app.

### Highlights

- 6-stem extraction with HTDemucs; optional second-stage Lead/Rhythm guitar
  split (local BandSplit checkpoint or MVSep API).
- Persistent separation daemon: model weights load once per session and every
  later job skips the cold start; cooperative cancel; automatic fallback to
  per-job processing.
- Practice tools: per-stem solo/mute, realtime pitch-preserved speed
  (35–100%), transpose ±12 semitones, A-B loop, offline practice-package
  export with a single-file HTML player, dual-guitar L/R split.
- Beat grid: manual or tap-tempo BPM, millisecond offset, beat grouping such
  as `3+2+2` with three accent levels, a visual grid on the waveform that
  Alt-drag aligns, and loop points that snap to the grid.
- Import: YouTube/Bilibili search, multi-link queue, playlist/multi-P
  expansion with a checkbox preview before download, browser-cookie support
  for login-required content.
- English/Chinese UI following the system language.

### Requirements

- macOS 12+ on Apple silicon (Intel builds possible from source; untested).
- ~4 GB disk for model weights on first run (downloaded automatically) —
  TODO: confirm the exact first-run download list.
- `ffmpeg` (e.g. `brew install ffmpeg`) only for MP3/FLAC import transcoding;
  WAV works without it.

### Known issues

- The becruily Mel-Band RoFormer guitar checkpoint is **non-commercial**;
  the preset that uses it is disabled in the packaged app — TODO: decide
  (drop the preset from the shipped build, or keep it with a clear notice).
- Separation quality for Lead/Rhythm depends on the bundled BandSplit
  checkpoint; see `BENCHMARK.md` for honest numbers.
- Import requires content you have the rights to process; downloads are
  single-track, audio-only.

### Upgrading

First public release.

### Credits

See [`CREDITS.md`](CREDITS.md). Special thanks to the Demucs team, the
Music-Source-Separation-Training maintainers, and becruily for sharing the
guitar RoFormer checkpoint.

### Release checklist

- [ ] Pick the project license (AGPLv3 to match JUCE's free tier, or buy a
      JUCE commercial license and choose freely) — blocks publishing source.
- [ ] Decide the becruily checkpoint question above.
- [ ] `zsh scripts/run_tests.sh` green; smoke tests + UI snapshots pass.
- [ ] `zsh scripts/package_release.sh` produces the zip; install the app from
      the zip on a clean machine and run one end-to-end separation.
- [ ] Tag: `git tag -a v0.1.0 -m "..."` and attach the zip to the release.
- [ ] Community channels: TODO (GitHub Discussions / Issues at minimum).
