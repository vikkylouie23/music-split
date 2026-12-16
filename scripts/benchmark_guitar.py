#!/usr/bin/env python3
"""Compare guitar-extraction strategies on your own tracks.

Strategies:
  htdemucs          guitar stem straight from the 6-stem Demucs run
  becruily          becruily Mel-Band RoFormer guitar model (non-commercial)
  bandsplit-local   Demucs guitar stem -> local Lead/Rhythm estimates

Aligned reference stems enable SI-SDR. Other metrics are proxies (see BENCHMARK.md):
  vocal_bleed_corr   peak correlation of guitar/vocals RMS envelopes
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
import math
import sys
import tempfile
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
    parser.add_argument("--references", type=Path, help="Aligned <song.ext>.lead_guitar.wav and .rhythm_guitar.wav files.")
    parser.add_argument("--max-seconds", type=float, default=120.0, help="First N seconds (0 = whole track).")
    parser.add_argument("--reuse", action="store_true", help="Reuse matching, verified complete track runs.")
    return parser


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    if args.synthetic and args.references:
        parser.error("--synthetic generates its own reference stems.")
    if not math.isfinite(args.max_seconds) or args.max_seconds < 0:
        parser.error("--max-seconds must be finite and nonnegative.")
    try:
        if args.synthetic:
            with tempfile.TemporaryDirectory(prefix="gss-synthetic-") as scratch:
                reference_dir = Path(scratch)
                synthetic_path = reference_dir / "_synthetic_dual_guitar.wav"
                synthesize_dual_guitar_track(synthetic_path, seconds=18.0, reference_dir=reference_dir)
                return _run(args, [synthetic_path], reference_dir)
        if not args.tracks.is_dir():
            parser.error("--tracks must point to a directory of audio files.")
        tracks = sorted(
            path
            for path in args.tracks.iterdir()
            if path.is_file() and path.suffix.lower() in SUPPORTED_INPUT_SUFFIXES
        )
        if not tracks:
            parser.error(f"No supported audio files found in {args.tracks} (formats: {sorted(SUPPORTED_INPUT_SUFFIXES)})")
        return _run(args, tracks, args.references)
    except (ValueError, OSError) as exc:
        parser.error(str(exc))


def _run(args: argparse.Namespace, tracks: list[Path], reference_dir: Path | None) -> int:
    output = args.output.resolve()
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
        max_seconds=args.max_seconds or None,
        reference_dir=reference_dir,
        reuse=args.reuse,
    )
    print(render_markdown(report))
    print(f"\nFull results: {output / 'benchmark_results.json'}")
    return int(any(result["error"] for track in report["tracks"].values() for result in track["strategies"].values()))


if __name__ == "__main__":
    raise SystemExit(main())
