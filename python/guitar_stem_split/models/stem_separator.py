from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path
from typing import Protocol

from ..config import AppConfig, RuntimeOptions
from ..model_pool import ModelPool
from ..status import StatusReporter


@dataclass(frozen=True)
class StemSeparationResult:
    exported_files: dict[str, Path]
    processing_files: dict[str, Path]


class StemSeparator(Protocol):
    def separate(self, input_file: Path, output_dir: Path) -> StemSeparationResult:
        ...


def requires_lossless_processing_stems(runtime: RuntimeOptions) -> bool:
    return runtime.process_mode != "stems-only" and runtime.guitar_splitter in {"local", "auto"} and runtime.output_format == "mp3"


def create_stem_separator(
    config: AppConfig, runtime: RuntimeOptions, reporter: StatusReporter, *, model_pool: ModelPool | None = None
) -> StemSeparator:
    if config.model.stem_separator_backend == "demucs":
        from .demucs_stage import DemucsStage

        return DemucsStage(config, runtime, reporter, model_pool=model_pool)
    if config.model.stem_separator_backend == "bs-roformer":
        from .bs_roformer_stage import BSRoformerStage

        return BSRoformerStage(config, runtime, reporter)

    raise ValueError(f"Unsupported stem separator backend: {config.model.stem_separator_backend}")
