from __future__ import annotations

from dataclasses import dataclass


@dataclass(frozen=True)
class OneClickPreset:
    name: str
    demucs_segment_seconds: float
    demucs_overlap: float
    bandsplit_chunk_seconds: float
    transient_boost: float
    mask_sharpness: float


PRESETS: dict[str, OneClickPreset] = {
    "ultra-clean": OneClickPreset(
        name="ultra-clean",
        demucs_segment_seconds=14.0,
        demucs_overlap=0.35,
        bandsplit_chunk_seconds=12.0,
        transient_boost=1.35,
        mask_sharpness=1.20,
    ),
    "balanced": OneClickPreset(
        name="balanced",
        demucs_segment_seconds=12.0,
        demucs_overlap=0.25,
        bandsplit_chunk_seconds=10.0,
        transient_boost=1.10,
        mask_sharpness=1.00,
    ),
    "faster": OneClickPreset(
        name="faster",
        demucs_segment_seconds=8.0,
        demucs_overlap=0.15,
        bandsplit_chunk_seconds=8.0,
        transient_boost=0.95,
        mask_sharpness=0.90,
    ),
}


def resolve_preset(name: str) -> OneClickPreset:
    return PRESETS.get(name, PRESETS["ultra-clean"])
