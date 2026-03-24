from __future__ import annotations

import json
import shutil
import time
from dataclasses import asdict
from pathlib import Path

import torch

from .audio_io import load_audio, save_audio
from .config import AppConfig, RuntimeOptions, SUPPORTED_INPUT_SUFFIXES
from .history import history_file
from .logger import SessionLogger
from .mid_side import encode_mid_side, stereo_width
from .models import BandSplitSeparator, DemucsStage, MvsepLeadRhythmClient
from .one_click import resolve_preset
from .status import StatusReporter


def resolve_device(runtime: RuntimeOptions) -> str:
    if runtime.device != "auto":
        return runtime.device
    if torch.cuda.is_available():
        return "cuda"
    if getattr(torch.backends, "mps", None) and torch.backends.mps.is_available():
        return "mps"
    return "cpu"


def resolve_local_guitar_source(input_file: Path, stems: dict[str, Path], runtime: RuntimeOptions) -> Path:
    if "guitar" in stems:
        return stems["guitar"]
    if runtime.process_mode == "guitar-only":
        return input_file
    raise RuntimeError("Local guitar split requires a guitar stem, but none was produced.")


def run_pipeline(
    input_file: Path,
    output_dir: Path,
    *,
    config: AppConfig | None = None,
    runtime: RuntimeOptions | None = None,
    status_file: Path | None = None,
    manifest_file: Path | None = None,
    log_file: Path | None = None,
) -> dict[str, str]:
    config = config or AppConfig()
    runtime = runtime or RuntimeOptions()
    reporter = StatusReporter(status_file)
    reporter.attach_log_file(log_file)
    logger = SessionLogger(log_file)
    started_at = time.time()

    if input_file.suffix.lower() not in SUPPORTED_INPUT_SUFFIXES:
        raise ValueError(f"Unsupported file format: {input_file.suffix}")
    if not input_file.exists():
        raise FileNotFoundError(input_file)

    output_dir.mkdir(parents=True, exist_ok=True)
    logger.log(f"Pipeline start: input={input_file} output={output_dir}")
    preset = resolve_preset(runtime.one_click_preset)
    config.model.demucs_overlap = preset.demucs_overlap
    config.model.demucs_segment_seconds = preset.demucs_segment_seconds
    config.model.bandsplit_chunk_seconds = preset.bandsplit_chunk_seconds

    device = resolve_device(runtime)

    reporter.write(
        phase="prepare",
        message=f"Stage 1/4: Preparing pipeline on {device}",
        progress=0.02,
    )

    stems: dict[str, Path] = {}
    guitar_detail_metadata: dict[str, object] = {"provider": "local-bandsplit", "applied": False}
    guitar_detail: dict[str, Path] = {}

    should_run_demucs = runtime.process_mode in {"full", "stems-only"} or (
        runtime.process_mode == "guitar-only" and runtime.guitar_splitter == "local"
    )

    demucs_output_dir = output_dir / "stems"
    if should_run_demucs:
        demucs = DemucsStage(config, runtime, reporter)
        stems = demucs.separate(input_file, demucs_output_dir)
        logger.log(f"Stage 1 complete. Stems: {', '.join(sorted(stems.keys()))}")

    if runtime.process_mode != "stems-only":
        if runtime.guitar_splitter != "local":
            try:
                mvsep = MvsepLeadRhythmClient(config, runtime, reporter)
                mvsep_result = mvsep.separate(
                    input_file=input_file,
                    output_dir=output_dir / "guitar_detail",
                )
                if mvsep_result is not None:
                    guitar_detail = mvsep_result["files"]
                    guitar_detail_metadata = dict(mvsep_result["metadata"])
                    logger.log(f"MVSep guitar split complete. Hash={guitar_detail_metadata.get('hash')}")
                else:
                    band_separator = BandSplitSeparator(config, preset, reporter, device, runtime.output_format, runtime.mp3_bitrate_kbps)
                    guitar_source = resolve_local_guitar_source(input_file, stems, runtime)
                    guitar_detail = band_separator.separate(guitar_source, output_dir / "guitar_detail")
                    guitar_detail_metadata = {
                        "provider": "local-bandsplit",
                        "applied": True,
                        "reason": "mvsep unavailable; used local fallback",
                    }
                    logger.log("MVSep unavailable, used local guitar split fallback.")
            except Exception as exc:
                if runtime.guitar_splitter == "mvsep":
                    raise
                band_separator = BandSplitSeparator(config, preset, reporter, device, runtime.output_format, runtime.mp3_bitrate_kbps)
                guitar_source = resolve_local_guitar_source(input_file, stems, runtime)
                guitar_detail = band_separator.separate(guitar_source, output_dir / "guitar_detail")
                guitar_detail_metadata = {
                    "provider": "local-bandsplit",
                    "applied": True,
                    "reason": f"mvsep failed; used local fallback: {exc}",
                }
                logger.log(f"MVSep failed, fell back to local guitar split: {exc}")
        else:
            band_separator = BandSplitSeparator(config, preset, reporter, device, runtime.output_format, runtime.mp3_bitrate_kbps)
            guitar_source = resolve_local_guitar_source(input_file, stems, runtime)
            guitar_detail = band_separator.separate(guitar_source, output_dir / "guitar_detail")
            guitar_detail_metadata = {
                "provider": "local-bandsplit",
                "applied": True,
                "reason": "guitar splitter forced to local",
            }
            logger.log("Guitar splitter forced to local.")

    if runtime.export_mid_side_debug and "guitar" in stems:
        guitar_audio, sr = load_audio(stems["guitar"], config.model.sample_rate)
        mid, side = encode_mid_side(guitar_audio)
        debug_dir = output_dir / "debug"
        save_audio(debug_dir / "guitar_mid.wav", torch.stack([mid, mid], dim=0), sr, runtime.mp3_bitrate_kbps)
        save_audio(debug_dir / "guitar_side.wav", torch.stack([side, side], dim=0), sr, runtime.mp3_bitrate_kbps)

    reporter.write(
        phase="finalize",
        message="Stage 4/4: Writing manifest",
        progress=0.92,
    )

    exported_stems = {name: path.as_posix() for name, path in stems.items()}

    manifest = {
        "input_file": input_file.as_posix(),
        "output_dir": output_dir.as_posix(),
        "device": device,
        "preset": preset.name,
        "stems": exported_stems,
        "guitar_detail": {name: path.as_posix() for name, path in guitar_detail.items()},
        "metrics": {
            "guitar_stereo_width": stereo_width(load_audio(stems["guitar"], config.model.sample_rate)[0]) if "guitar" in stems else 0.0,
        },
        "config": {
            "runtime": asdict(runtime),
            "demucs_model": config.model.demucs_model_name,
            "bandsplit_checkpoint": config.model.bandsplit_checkpoint.as_posix(),
            "mvsep_api_base_url": config.model.mvsep_api_base_url,
            "mvsep_token_file": config.model.mvsep_api_token_file.as_posix(),
            "mvsep_model_type": config.model.mvsep_lead_rhythm_model_type,
            "log_file": log_file.as_posix() if log_file else "",
            "history_file": history_file().as_posix(),
        },
        "guitar_split": guitar_detail_metadata,
        "summary": {
            "total_seconds": round(time.time() - started_at, 3),
            "process_mode": runtime.process_mode,
            "splitter": runtime.guitar_splitter,
            "output_format": runtime.output_format,
        },
    }

    manifest_path = manifest_file or output_dir / "manifest.json"
    if not runtime.write_manifest:
        manifest_path = None

    if not runtime.keep_intermediate:
        for intermediate_dir in (output_dir / "stems" / "_demucs_raw", output_dir / "guitar_detail" / "_mvsep_raw"):
            if intermediate_dir.exists():
                shutil.rmtree(intermediate_dir, ignore_errors=True)
                logger.log(f"Removed intermediate directory {intermediate_dir}")

        if runtime.process_mode == "guitar-only" and (output_dir / "stems").exists():
            shutil.rmtree(output_dir / "stems", ignore_errors=True)
            manifest["stems"] = {}
            logger.log("Removed stem exports because process_mode=guitar-only and keep_intermediate=False")

    if runtime.write_manifest and manifest_path is not None:
        manifest_path.write_text(json.dumps(manifest, indent=2), encoding="utf-8")
        logger.log(f"Manifest written to {manifest_path}")

    reporter.write(
        phase="done",
        message="Stage 4/4: Separation finished",
        progress=1.0,
        running=False,
        finished=True,
        failed=False,
    )
    logger.log("Pipeline done.")
    return manifest
