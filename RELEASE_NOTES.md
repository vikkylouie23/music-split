# Release Notes

Local development build for evaluation. Complete the publishing checklist below before distributing it.

---

## v0.1.0 — Unreleased (draft)

Offline, local-first stem separation for guitar practice on macOS (Apple
silicon). Source code and a packaged standalone app.

### Highlights

- 6-stem extraction with HTDemucs; optional second-stage Lead/Rhythm guitar
  split. This local build uses feature-based estimates for guitar detail.
  MVSep requires a separate confirmation to upload the full song and can consume credits.
- Persistent separation daemon: model weights load once per session and every
  later job skips the cold start; cooperative cancel; fallback to
  per-job processing if daemon startup fails.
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
- Bundled Python, Demucs 6s and Mel-Band RoFormer resources. Each format uses about 1 GB on this development machine. Local inference uses the included weights.
- Link import requires ffmpeg for MP3, FLAC and WAV conversions. Local song files can be opened directly.

### Known issues

- The Mel guitar preset is enabled in this local build. Check the model terms in `MODEL_LICENSES.md` and resolve distribution rights before any public release.
- The bundled model set lacks BandSplit weights. Feature-based lead and rhythm estimates can leak into one another. See `BENCHMARK.md` for the evaluation protocol.
- AU and VST3 need testing in real hosts. A local ad-hoc signature does not provide Developer ID notarization.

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
