"""One separation request, result and history contract for both entry points."""
from __future__ import annotations

import re
import traceback
import uuid
from dataclasses import fields
from pathlib import Path
from typing import Any, get_args, get_type_hints

from .config import AppConfig, RuntimeOptions
from .history import append_history_entry, compute_file_md5, state_dir, summarize_manifest_exports
from .logger import SessionLogger
from .model_pool import ModelPool
from .status import PipelineCancelledError, StatusReporter

MODEL_PRESET_MEL_BAND_ROFORMER_GUITAR = "mel-band-roformer-guitar"


def job_identifier(value: str | None) -> str:
    if value is None:
        return uuid.uuid4().hex
    if not isinstance(value, str) or not re.fullmatch(r"[A-Za-z0-9_-]{1,64}", value):
        raise ValueError("Invalid job_id")
    return value


def apply_model_preset(payload: dict[str, Any]) -> None:
    name = payload.get("model_preset", "default")
    if name == "default":
        return
    if name != MODEL_PRESET_MEL_BAND_ROFORMER_GUITAR:
        raise ValueError(f"Unknown model preset: {name}")
    if payload.get("process_mode", "stems-only") not in ("stems-only", "guitar-only"):
        raise ValueError(f"model preset '{name}' only supports --process-mode guitar-only")
    if payload.get("guitar_splitter", "local") != "local":
        raise ValueError(f"model preset '{name}' requires --guitar-splitter local")
    payload.update(process_mode="guitar-only", guitar_splitter="local",
                   stems_backend="bs-roformer", bs_roformer_model_type="mel_band_roformer")


def build_runtime(payload: dict[str, Any]) -> RuntimeOptions:
    values = {f.name: payload[f.name] for f in fields(RuntimeOptions) if f.name in payload}
    for name, annotation in get_type_hints(RuntimeOptions).items():
        if name not in values:
            continue
        choices = get_args(annotation)
        if choices and values[name] not in choices:
            raise ValueError(f"Unsupported {name}: {values[name]}")
        if annotation in (bool, int, str) and type(values[name]) is not annotation:
            raise ValueError(f"Invalid {name}")
    runtime = RuntimeOptions(**values)
    if runtime.one_click_preset not in ("ultra-clean", "balanced", "faster"):
        raise ValueError("Invalid one_click_preset")
    if not 8 <= runtime.mp3_bitrate_kbps <= 320:
        raise ValueError("Invalid mp3_bitrate_kbps")
    return runtime


def build_config(payload: dict[str, Any], config: AppConfig | None = None) -> AppConfig:
    config = config or AppConfig()
    model = config.model
    if payload.get("model_preset") == MODEL_PRESET_MEL_BAND_ROFORMER_GUITAR:
        model.bs_roformer_config_path = model.mel_band_roformer_guitar_config_path
        model.bs_roformer_checkpoint = model.mel_band_roformer_guitar_checkpoint
    for key, field in {
        "demucs_model": "demucs_model_name",
        "stems_backend": "stem_separator_backend",
        "bs_roformer_model_type": "bs_roformer_model_type",
        "bs_roformer_tta": "bs_roformer_use_tta",
        "mvsep_api_token": "mvsep_api_token",
        "mvsep_model_type": "mvsep_lead_rhythm_model_type",
    }.items():
        if payload.get(key) is not None:
            setattr(model, field, payload[key])
    for key, field in {
        "bandsplit_checkpoint": "bandsplit_checkpoint",
        "bs_roformer_repo": "bs_roformer_repo_dir",
        "bs_roformer_config": "bs_roformer_config_path",
        "bs_roformer_checkpoint": "bs_roformer_checkpoint",
        "mvsep_token_file": "mvsep_api_token_file",
    }.items():
        if payload.get(key):
            setattr(model, field, Path(payload[key]).resolve())
    return config


def execute_job(
    payload: dict[str, Any], *, status_file: Path | None, log_file: Path | None,
    manifest_file: Path | None = None, model_pool: ModelPool | None = None,
) -> dict[str, Any]:
    """Only signal done after the result is published and history is durable."""
    payload = dict(payload)
    job_id = job_identifier(payload.get("job_id"))
    input_file = Path(payload["input"]).resolve()
    output_dir = Path(payload["output"]).resolve()
    if log_file:
        log_file = log_file.absolute()
    # Guard explicit CLI paths as well as daemon paths. A log may already
    # contain the app's launch diagnostics, but may not point to source audio.
    auxiliary = [path for path in (status_file, log_file, manifest_file) if path is not None]
    if len({path.resolve() for path in auxiliary}) != len(auxiliary):
        raise ValueError("Status, log and manifest paths must be distinct.")
    for path in (status_file, log_file):
        if path is not None and (path.is_symlink() or (path.exists() and input_file.exists() and path.samefile(input_file))):
            raise ValueError("Unsafe status or log path.")
    reporter = StatusReporter(status_file, job_id=job_id)
    reporter.attach_log_file(log_file)
    logger = SessionLogger(log_file)
    entry = {
        "id": job_id, "input_file": str(input_file), "output_dir": str(output_dir),
        "log_file": str(log_file) if log_file else "", "manifest_file": "",
    }
    try:
        apply_model_preset(payload)
        runtime = build_runtime(payload)
        config = build_config(payload)
        entry.update(
            guitar_splitter=runtime.guitar_splitter, process_mode=runtime.process_mode,
            output_format=runtime.output_format, mp3_bitrate_kbps=runtime.mp3_bitrate_kbps,
        )
        reporter.raise_if_cancelled()
        reporter.write(phase="prepare", message="Loading audio backend", progress=0.01)
        entry["input_md5"] = compute_file_md5(input_file)
        from .pipeline import run_pipeline

        if not runtime.write_manifest:
            # The practice library needs a stable result even with JSON export off.
            manifest_file = state_dir() / "results" / job_id / "manifest.json"
        manifest = run_pipeline(
            input_file, output_dir, config=config, runtime=runtime, model_pool=model_pool,
            log_file=log_file, manifest_file=manifest_file, reporter=reporter,
        )
    except PipelineCancelledError:
        reporter.write(phase="cancelled", message="Separation cancelled.", progress=0,
                       running=False, finished=True, failed=True)
        raise
    except Exception as exc:
        logger.log(traceback.format_exc())
        try:
            append_history_entry({**entry, "success": False, "summary": f"FAILED: {exc}", "error": str(exc),
                                  **summarize_manifest_exports({})})
        except Exception as history_exc:
            logger.log(f"Failure history write skipped: {history_exc}")
        reporter.write(phase="error", message="Separation failed", error=str(exc), progress=0,
                       running=False, finished=True, failed=True)
        raise

    exports = summarize_manifest_exports(manifest)
    provider = manifest["guitar_split"]["provider"]
    warning = manifest["guitar_split"].get("warning", "")
    summary = f"{runtime.process_mode} / {provider} / {runtime.output_format} / {exports['export_count']} files"
    entry.update(success=True, output_dir=manifest["output_dir"], manifest_file=manifest["manifest_file"],
                 manifest=manifest, summary=summary, provider=provider, warning=warning, **exports)
    try:
        append_history_entry(entry)
    except Exception as exc:
        # Never turn a successful (possibly paid) separation into a retry.
        warning = f"{warning} Exported, but history could not be saved: {exc}".strip()
        logger.log(warning)
    reporter.write(
        phase="done", message=warning or "Stage 4/4: Separation finished", progress=1.0,
        running=False, finished=True, failed=False, warning=warning,
        summary=f"Done in {manifest['summary']['total_seconds']}s | {summary}",
        output_dir=manifest["output_dir"], manifest_file=manifest["manifest_file"],
        provider=provider, log_file=entry["log_file"],
    )
    return manifest
