#!/usr/bin/env python3
"""Compare guitar-extraction strategies on your own tracks.

Strategies:
  htdemucs          guitar stem straight from the 6-stem Demucs run
  becruily          becruily Mel-Band RoFormer guitar model (non-commercial)
  bandsplit-local   Demucs guitar stem -> BandSplitRNN Lead/Rhythm -> sum

Metrics are proxies computed without ground truth (see BENCHMARK.md):
  vocal_bleed_corr   peak correlation of guitar/vocals RMS envelopes (lower = less bleed)
  quiet_to_loud_db   guitar energy in the mix's quiet frames vs loud frames
  energy_ratio_db    guitar RMS relative to the mix
  stereo_width       mid/side width of the guitar stem

Usage:
  python scripts/benchmark_guitar.py --tracks DIR_WITH_SONGS --output benchmark_results \
      --device auto --max-seconds 120

CI smoke run without any copyrighted audio:
  python scripts/benchmark_guitar.py --synthetic --output /tmp/gss-benchmark --strategies htdemucs
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "python"))

from guitar_stem_split.benchmark import DEFAULT_STRATEGIES, render_markdown, run_benchmark, synthesize_dual_guitar_track  # noqa: E402
from guitar_stem_split.config import AppConfig, RuntimeOptions, SUPPORTED_INPUT_SUFFIXES  # noqa: E402


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description="Compare guitar-extraction strategies on your own tracks.")
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--tracks", type=Path, help="Directory of audio files to benchmark.")
    source.add_argument("--synthetic", action="store_true", help="Generate a deterministic synthetic track (CI smoke).")
    parser.add_argument("--output", type=Path, required=True, help="Directory for results.")
    parser.add_argument(
        "--strategies",
        nargs="+",
        choices=list(DEFAULT_STRATEGIES),
        default=list(DEFAULT_STRATEGIES),
    )
    parser.add_argument("--preset", default="ultra-clean", choices=["ultra-clean", "balanced", "faster"])
    parser.add_argument("--device", default="auto", choices=["auto", "cpu", "cuda", "mps"])
    parser.add_argument("--max-seconds", type=float, default=120.0, help="Benchmark only the first N seconds (None = whole track).")
    parser.add_argument("--reuse", action="store_true", help="Reuse existing strategy outputs.")
    return parser


def main(argv: list[str] | None = None) -> int:
    args = build_parser().parse_args(argv)
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)

    tracks: list[Path] = []
    if args.synthetic:
        synthetic_path = output / "_synthetic_dual_guitar.wav"
        synthesize_dual_guitar_track(synthetic_path, seconds=18.0)
        tracks = [synthetic_path]
    else:
        tracks = sorted(
            path
            for path in args.tracks.iterdir()
            if path.is_file() and path.suffix.lower() in SUPPORTED_INPUT_SUFFIXES
        )
        if not tracks:
            print(f"No supported audio files found in {args.tracks} (formats: {sorted(SUPPORTED_INPUT_SUFFIXES)})")
            return 1

    runtime = RuntimeOptions(
        device=args.device,
        output_format="wav",
        one_click_preset=args.preset,
        process_mode="stems-only",
    )
    report = run_benchmark(
        tracks,
        output,
        config=AppConfig(),
        runtime=runtime,
        strategies=tuple(args.strategies),
        max_seconds=args.max_seconds,
        reuse=args.reuse,
    )
    print(render_markdown(report))
    print(f"\nFull results: {output / 'benchmark_results.json'}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
