# Standalone Baseline Release

- Release name: `standalone-baseline-2026-03-24`
- Purpose: stable baseline before core feature expansion and UI redesign
- Tag: `standalone-baseline-2026-03-24`
- Source archive: `releases/standalone-baseline-2026-03-24/source.zip`

## Included Baseline Qualities

- Standalone-first build flow
- Safe backend startup and fallback runtime behavior
- Long-running separation without UI freeze
- Clearer runtime progress and status feedback
- Repeatable test/build scripts for future iteration

## Restore

Create a fresh branch from the baseline tag:

```bash
zsh ./scripts/restore_standalone_baseline.sh
```

Then rebuild:

```bash
zsh ./scripts/build_standalone.sh
```
