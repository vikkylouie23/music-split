from __future__ import annotations

import json
import os
import shutil
import tempfile
import uuid
import time
from dataclasses import asdict
from pathlib import Path

import librosa
import numpy as np
import torch

from .audio_io import load_audio, read_samples, save_audio
from .config import AppConfig, RuntimeOptions, SUPPORTED_INPUT_SUFFIXES
from .devices import resolve_device
from .history import history_file
from .logger import SessionLogger
from .mid_side import encode_mid_side, stereo_width
from .model_pool import ModelPool
from .models import BandSplitSeparator, BSRoformerStage, MvsepLeadRhythmClient, create_stem_separator
from .one_click import resolve_preset
from .status import PipelineCancelledError, StatusReporter


def _format_key_name(index: int, minor: bool) -> str:
    pitch_names = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]
    return pitch_names[index % 12] + ("m" if minor else "")


def estimate_track_metadata(input_file: Path, logger: SessionLogger) -> dict[str, str]:
    try:
        # Keep analysis light enough for interactive use while still being musically useful.
        samples, sr = read_samples(input_file, max_seconds=150.0)
        sample_rate = 22050
        audio = librosa.resample(samples.mean(axis=1), orig_sr=sr, target_sr=sample_rate)
        if audio.size == 0:
            return {"bpm": "", "key": ""}

        onset_env = librosa.onset.onset_strength(y=audio, sr=sample_rate)
        tempo, _ = librosa.beat.beat_track(onset_envelope=onset_env, sr=sample_rate)
        tempo_value = float(np.atleast_1d(tempo)[0]) if np.size(tempo) else 0.0
        bpm = str(int(round(tempo_value))) if tempo_value > 0.0 else ""

        chroma = librosa.feature.chroma_cqt(y=audio, sr=sample_rate)
        if chroma.size == 0:
            return {"bpm": bpm, "key": ""}

        chroma_mean = chroma.mean(axis=1)
        if float(chroma_mean.sum()) <= 0.0:
            return {"bpm": bpm, "key": ""}

        chroma_mean = chroma_mean / chroma_mean.sum()

        major_profile = np.array([6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88])
        minor_profile = np.array([6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17])

        best_score = -1.0
        best_key = ""

        for index in range(12):
            major_score = float(np.corrcoef(chroma_mean, np.roll(major_profile, index))[0, 1])
            minor_score = float(np.corrcoef(chroma_mean, np.roll(minor_profile, index))[0, 1])

            if np.isfinite(major_score) and major_score > best_score:
                best_score = major_score
                best_key = _format_key_name(index, False)

            if np.isfinite(minor_score) and minor_score > best_score:
                best_score = minor_score
                best_key = _format_key_name(index, True)

        logger.log(f"Track metadata estimated: bpm={bpm or '--'} key={best_key or '--'}")
        return {"bpm": bpm, "key": best_key}
    except Exception as exc:
        logger.log(f"Track metadata analysis skipped: {exc}")
        return {"bpm": "", "key": ""}


def resolve_local_guitar_source(
    input_file: Path,
    stems: dict[str, Path],
    runtime: RuntimeOptions,
    processing_stems: dict[str, Path] | None = None,
) -> Path:
    if processing_stems and "guitar" in processing_stems:
        return processing_stems["guitar"]
    if "guitar" in stems:
        return stems["guitar"]
    if runtime.process_mode == "guitar-only":
        return input_file
    raise RuntimeError("Local guitar split requires a guitar stem, but none was produced.")


def replace_guitar_stem_with_becruily(
    input_file: Path,
    stems_dir: Path,
    stems: dict[str, Path],
    processing_stems: dict[str, Path],
    *,
    config: AppConfig,
    runtime: RuntimeOptions,
    reporter: StatusReporter,
) -> dict[str, Path]:
    """Re-extract the guitar lane from the source mix with the becruily RoFormer.

    The becruily checkpoint targets a single `guitar` instrument, so the stage is run in
    guitar-only mode against the original input. Returns the guitar detail paths keyed as
    {"guitar": path} for downstream processing, while `stems` and `processing_stems` keep
    their non-guitar entries.
    """
    if runtime.process_mode not in {"full", "stems-only"}:
        return {}
    if "guitar" not in stems:
        return {}

    reporter.write(
        phase="stage-1",
        message="Stage 2/4: Re-extracting guitar lane with becruily Mel-Band RoFormer",
        progress=0.10,
    )
    stage = create_becruily_guitar_stage(config, runtime, reporter)
    result = stage.separate(input_file, stems_dir / "_becruily_guitar")
    guitar_file = result.exported_files.get("guitar")
    if guitar_file is None:
        return {}

    stems["guitar"] = guitar_file
    processing_stems["guitar"] = result.processing_files.get("guitar", guitar_file)
    return {"guitar": guitar_file}


def create_becruily_guitar_stage(
    config: AppConfig, runtime: RuntimeOptions, reporter: StatusReporter
) -> BSRoformerStage:
    """Build the BSRoformerStage wired to the pinned becruily guitar checkpoint.

    The becruily config targets a single `guitar` instrument, so callers must run it with
    process_mode="guitar-only" (see replace_guitar_stem_with_becruily and benchmark.py).
    """
    from dataclasses import replace

    becruily_config = AppConfig()
    becruily_config.stems = ("guitar",)
    becruily_config.model = replace(
        config.model,
        stem_separator_backend="bs-roformer",
        bs_roformer_model_type="mel_band_roformer",
        bs_roformer_config_path=config.model.mel_band_roformer_guitar_config_path,
        bs_roformer_checkpoint=config.model.mel_band_roformer_guitar_checkpoint,
    )
    becruily_runtime = replace(runtime, process_mode="guitar-only")
    return BSRoformerStage(becruily_config, becruily_runtime, reporter)


def _publish_manifest(path: Path, manifest: dict) -> None:
    # Publish complete JSON in one operation without replacing another job.
    encoded = json.dumps(manifest, indent=2, ensure_ascii=False, allow_nan=False).encode()
    with tempfile.NamedTemporaryFile(dir=path.parent) as temp:
        temp.write(encoded)
        temp.flush()
        os.fsync(temp.fileno())
        try:
            os.link(temp.name, path)
        except FileExistsError:
            raise
        except OSError:
            # External volumes such as exFAT may not support hard links.
            with path.open("xb") as handle:
                handle.write(encoded)


def run_pipeline(
    input_file: Path,
    output_dir: Path,
    *,
    config: AppConfig | None = None,
    runtime: RuntimeOptions | None = None,
    status_file: Path | None = None,
    manifest_file: Path | None = None,
    log_file: Path | None = None,
    model_pool: ModelPool | None = None,
    reporter: StatusReporter | None = None,
) -> dict:
    """Render in a private directory so cleanup can never delete previous exports."""
    config = config or AppConfig()
    runtime = runtime or RuntimeOptions()
    own_reporter = reporter is None
    reporter = reporter or StatusReporter(status_file, job_id=uuid.uuid4().hex)
    reporter.attach_log_file(log_file)
    logger = SessionLogger(log_file)
    output_dir = output_dir.resolve()
    output_dir.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output_dir, prefix=".separating-") as temp:
        stage = Path(temp)
        manifest = _render_pipeline(
            input_file.resolve(), stage, config=config, runtime=runtime,
            reporter=reporter, log_file=log_file, model_pool=model_pool,
        )
        if not manifest["stems"] and not manifest["guitar_detail"]:
            raise RuntimeError("Separation did not produce any audio files.")
        for field in ("stems", "guitar_detail", "becruily_guitar_files"):
            for path in manifest[field].values():
                source = Path(path).resolve()
                source.relative_to(stage)
                if not source.is_file() or source.stat().st_size == 0:
                    raise RuntimeError(f"Missing or empty export: {path}")

        reporter.raise_if_cancelled()
        # Reserve the first export layout for backwards compatibility. Concurrent
        # jobs and requests reusing a directory get a distinct version instead.
        lock = output_dir / ".gss-publishing"
        try:
            lock.mkdir()
        except FileExistsError:
            claimed = False
        else:
            claimed = True
        try:
            reserved = ("stems", "guitar_detail", "debug", "manifest.json")
            destination = output_dir
            if not claimed or any((output_dir / n).exists() or (output_dir / n).is_symlink() for n in reserved):
                destination = output_dir / f"run-{reporter.job_id or uuid.uuid4().hex}"
                destination.mkdir()
            if runtime.write_manifest:
                if not manifest_file or manifest_file.absolute() == output_dir / "manifest.json":
                    manifest_file = destination / "manifest.json"
            elif own_reporter:
                manifest_file = None
            if manifest_file is not None:
                manifest_file = manifest_file.absolute()
                manifest_file.parent.mkdir(parents=True, exist_ok=True)
                if manifest_file.exists() or manifest_file.is_symlink():
                    raise FileExistsError(f"Manifest already exists: {manifest_file}")

            manifest.update(output_dir=str(destination), job_id=reporter.job_id,
                            manifest_file=str(manifest_file) if manifest_file else "")
            for field in ("stems", "guitar_detail", "becruily_guitar_files"):
                manifest[field] = {
                    name: str(destination / Path(path).relative_to(stage))
                    for name, path in manifest[field].items()
                }
            for folder in stage.iterdir():
                folder.rename(destination / folder.name)
            if manifest_file:
                _publish_manifest(manifest_file, manifest)
                logger.log(f"Manifest written to {manifest_file}")
        finally:
            if claimed:
                lock.rmdir()
    if own_reporter:
        reporter.write(
            phase="done", message="Stage 4/4: Separation finished", progress=1.0,
            running=False, finished=True, output_dir=manifest["output_dir"],
            manifest_file=manifest["manifest_file"], provider=manifest["guitar_split"]["provider"],
            warning=manifest["guitar_split"].get("warning", ""),
        )
    logger.log("Pipeline done.")
    return manifest


def _render_pipeline(
    input_file: Path, output_dir: Path, *, config: AppConfig,
    runtime: RuntimeOptions, reporter: StatusReporter,
    log_file: Path | None, model_pool: ModelPool | None,
) -> dict:
    logger = SessionLogger(log_file)
    started_at = time.time()

    if input_file.suffix.lower() not in SUPPORTED_INPUT_SUFFIXES:
        raise ValueError(f"Unsupported file format: {input_file.suffix}")
    if not input_file.is_file():
        raise FileNotFoundError(input_file)

    output_dir.mkdir(parents=True, exist_ok=True)
    logger.log(f"Pipeline start: input={input_file} output={output_dir}")
    preset = resolve_preset(runtime.one_click_preset)
    config.model.demucs_overlap = preset.demucs_overlap
    config.model.demucs_segment_seconds = preset.demucs_segment_seconds

    device = resolve_device(runtime.device)

    reporter.write(
        phase="prepare",
        message=f"Stage 1/4: Preparing pipeline on {device}",
        progress=0.02,
    )

    stems: dict[str, Path] = {}
    processing_stems: dict[str, Path] = {}
    becruily_guitar_files: dict[str, Path] = {}
    guitar_detail_metadata: dict[str, object] = {"provider": "none", "applied": False}
    guitar_detail: dict[str, Path] = {}

    def run_local_guitar_split(reason: str) -> None:
        nonlocal guitar_detail, guitar_detail_metadata
        if model_pool is not None:
            band_separator = model_pool.get_bandsplit_separator(
                config, preset, reporter, device, runtime.output_format, runtime.mp3_bitrate_kbps
            )
        else:
            band_separator = BandSplitSeparator(config, preset, reporter, device, runtime.output_format, runtime.mp3_bitrate_kbps)
        guitar_source = resolve_local_guitar_source(input_file, stems, runtime, processing_stems)
        guitar_detail = band_separator.separate(guitar_source, output_dir / "guitar_detail", stem_prefix=input_file.stem)
        guitar_detail_metadata = {"provider": band_separator.provider, "applied": True, "reason": reason}

    # "auto" stays offline even if a saved token exists. Upload requires an
    # explicit cloud choice and a usable credential before expensive work.
    mvsep = None
    if runtime.process_mode != "stems-only" and runtime.guitar_splitter == "mvsep":
        mvsep = MvsepLeadRhythmClient(config, runtime, reporter)
        mvsep.require_api_token()

    demucs_output_dir = output_dir / "stems"
    if runtime.process_mode != "guitar-only" or mvsep is None:
        reporter.raise_if_cancelled()
        stem_separator = create_stem_separator(config, runtime, reporter, model_pool=model_pool)
        separation_result = stem_separator.separate(input_file, demucs_output_dir)
        stems = separation_result.exported_files
        processing_stems = separation_result.processing_files
        logger.log(f"Stage 1 complete. Stems: {', '.join(sorted(stems.keys()))}")

        if runtime.guitar_stem_model == "becruily":
            becruily_guitar_files = replace_guitar_stem_with_becruily(
                input_file,
                demucs_output_dir,
                stems,
                processing_stems,
                config=config,
                runtime=runtime,
                reporter=reporter,
            )
            if becruily_guitar_files:
                logger.log("Guitar lane replaced with becruily Mel-Band RoFormer output.")
            else:
                logger.log("becruily guitar replacement produced no guitar stem; kept the Demucs stem.")

    if runtime.process_mode != "stems-only":
        reporter.raise_if_cancelled()
        if mvsep is not None:
            try:
                result = mvsep.separate(input_file=input_file, output_dir=output_dir / "guitar_detail")
                if not result:
                    raise RuntimeError("MVSep did not return audio.")
                guitar_detail = result["files"]
                guitar_detail_metadata = dict(result["metadata"])
            except PipelineCancelledError:
                raise
            except Exception as exc:
                reporter.raise_if_cancelled()
                if not stems:
                    raise
                # Never discard completed local stems or retry a paid upload.
                shutil.rmtree(output_dir / "guitar_detail", ignore_errors=True)
                guitar_detail = {}
                warning = f"MVSep failed ({type(exc).__name__}). Local stems were saved without lead/rhythm."
                guitar_detail_metadata = {"provider": "none", "applied": False, "warning": warning}
                logger.log(warning)
        else:
            if "guitar" not in stems:
                raise RuntimeError("Local guitar separation produced no guitar stem.")
            run_local_guitar_split("offline local split")

    reporter.raise_if_cancelled()
    if runtime.export_mid_side_debug and "guitar" in stems:
        guitar_debug_source = processing_stems.get("guitar", stems["guitar"])
        guitar_audio, sr = load_audio(guitar_debug_source, config.model.sample_rate)
        mid, side = encode_mid_side(guitar_audio)
        debug_dir = output_dir / "debug"
        save_audio(debug_dir / "guitar_mid.wav", torch.stack([mid, mid], dim=0), sr, runtime.mp3_bitrate_kbps)
        save_audio(debug_dir / "guitar_side.wav", torch.stack([side, side], dim=0), sr, runtime.mp3_bitrate_kbps)

    reporter.raise_if_cancelled()
    track_metadata = estimate_track_metadata(input_file, logger)

    reporter.raise_if_cancelled()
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
        "bpm": track_metadata["bpm"],
        "key": track_metadata["key"],
        "track_metadata": track_metadata,
        "stems": exported_stems,
        "guitar_detail": {name: path.as_posix() for name, path in guitar_detail.items()},
        "guitar_stem_model": runtime.guitar_stem_model,
        "becruily_guitar_files": {name: path.as_posix() for name, path in becruily_guitar_files.items()},
        "metrics": {
            "guitar_stereo_width": stereo_width(load_audio(processing_stems.get("guitar", stems["guitar"]), config.model.sample_rate)[0])
            if "guitar" in stems
            else 0.0,
        },
        "config": {
            "runtime": asdict(runtime),
            "stems_backend": config.model.stem_separator_backend,
            "demucs_model": config.model.demucs_model_name,
            "bs_roformer_repo_dir": config.model.bs_roformer_repo_dir.as_posix(),
            "bs_roformer_config_path": config.model.bs_roformer_config_path.as_posix(),
            "bs_roformer_checkpoint": config.model.bs_roformer_checkpoint.as_posix(),
            "bs_roformer_model_type": config.model.bs_roformer_model_type,
            "bs_roformer_use_tta": config.model.bs_roformer_use_tta,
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
            "provider": guitar_detail_metadata["provider"],
            "output_format": runtime.output_format,
        },
    }

    # output_dir here belongs exclusively to this render.
    if not runtime.keep_intermediate:
        for intermediate_dir in (
            output_dir / "stems" / "_demucs_raw",
            output_dir / "stems" / "_bs_roformer_raw",
            output_dir / "stems" / "_bs_roformer_tmp",
            output_dir / "guitar_detail" / "_mvsep_raw",
            output_dir / "stems" / "_becruily_guitar" / "_bs_roformer_tmp",
            output_dir / "stems" / "_becruily_guitar" / "_bs_roformer_raw",
        ):
            if intermediate_dir.exists():
                shutil.rmtree(intermediate_dir)
                logger.log(f"Removed intermediate directory {intermediate_dir}")

        if runtime.process_mode == "guitar-only" and (output_dir / "stems").exists():
            shutil.rmtree(output_dir / "stems")
            manifest["stems"] = {}
            logger.log("Removed stem exports because process_mode=guitar-only and keep_intermediate=False")

    return manifest
