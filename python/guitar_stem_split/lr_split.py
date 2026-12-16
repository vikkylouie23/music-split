from __future__ import annotations

import json
from dataclasses import dataclass
from pathlib import Path

import torch

from .audio_io import load_audio, save_audio
from .mid_side import encode_mid_side, stereo_width


@dataclass(frozen=True)
class LrSplitResult:
    produced: bool
    reason: str
    stereo_width: float
    files: dict[str, Path]


def detect_dual_guitar(guitar_stem: Path, *, min_width: float = 0.55) -> tuple[bool, float, str]:
    """A dual-panned guitar stem has substantial side energy relative to its mid energy."""
    audio, _ = load_audio(guitar_stem, None)
    if audio.shape[0] < 2:
        return False, 0.0, "mono source"
    width = stereo_width(audio)
    if width < min_width:
        return False, round(width, 3), f"stereo width {width:.3f} below threshold {min_width}"
    mid, side = encode_mid_side(audio)
    if float(side.pow(2).mean()) <= 0.0:
        return False, round(width, 3), "no side-channel energy"
    _ = mid
    return True, round(width, 3), "dual-panned guitar detected"


def split_guitar_lr(
    guitar_file: Path,
    output_dir: Path,
    *,
    min_width: float = 0.55,
    output_format: str = "wav",
    bitrate: int = 192,
) -> LrSplitResult:
    """Produce left-only / right-only guitar files when the stem is dual-panned.

    Mirrors Bunri's `lr-split`: two guitars panned apart become individually listenable.
    Left-only + right-only add back up to the original stereo stem.
    """
    produced, width, reason = detect_dual_guitar(guitar_file, min_width=min_width)
    if not produced:
        return LrSplitResult(False, reason, width, {})

    audio, sample_rate = load_audio(guitar_file, None)
    left_only = audio.clone()
    right_only = audio.clone()
    left_only[1] = 0.0
    right_only[0] = 0.0

    output_dir.mkdir(parents=True, exist_ok=True)
    suffix = f".{output_format}"
    prefix = guitar_file.stem.removesuffix("_guitar")
    left_file = output_dir / f"{prefix}_guitar.left{suffix}"
    right_file = output_dir / f"{prefix}_guitar.right{suffix}"
    metadata_path = output_dir / f"{prefix}_guitar.lr-split.json"
    for destination in (left_file, right_file, metadata_path):
        if destination.exists() or destination.is_symlink():
            raise FileExistsError(f"Choose another output directory to preserve {destination.name}")
    save_audio(left_file, left_only, sample_rate, bitrate)
    save_audio(right_file, right_only, sample_rate, bitrate)

    metadata = {
        "source": guitar_file.name,
        "stereo_width": width,
        "reason": reason,
        "files": {name: path.name for name, path in {"left": left_file, "right": right_file}.items()},
    }
    metadata_path.write_text(json.dumps(metadata, indent=2), encoding="utf-8")
    return LrSplitResult(True, reason, width, {"left": left_file, "right": right_file})
