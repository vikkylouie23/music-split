from __future__ import annotations

import os
import shutil
import time
import subprocess
import sys
import re
from pathlib import Path
from typing import Any

from ..audio_io import load_audio, save_audio
from ..config import AppConfig, RuntimeOptions
from ..devices import resolve_device
from ..logger import SessionLogger
from ..model_integrity import verify_or_raise
from ..status import StatusReporter
from .stem_separator import StemSeparationResult, requires_lossless_processing_stems


class BSRoformerStage:
    def __init__(self, config: AppConfig, runtime: RuntimeOptions, reporter: StatusReporter) -> None:
        self.config = config
        self.runtime = runtime
        self.reporter = reporter
        self.logger = SessionLogger(reporter.log_file)

    def _checkpoint_path(self) -> Path:
        return self.config.model.bs_roformer_checkpoint

    def _config_path(self) -> Path:
        return self.config.model.bs_roformer_config_path

    def _repo_dir(self) -> Path:
        return self.config.model.bs_roformer_repo_dir

    def _inference_script(self) -> Path:
        return self._repo_dir() / "inference.py"

    def _validate_ready(self) -> tuple[Path, Path, Path]:
        checkpoint = self._checkpoint_path()
        if not checkpoint.exists():
            raise FileNotFoundError(
                "BS-RoFormer backend selected but no checkpoint was found. "
                f"Expected a local checkpoint at {checkpoint}."
            )

        config_path = self._config_path()
        if not config_path.exists():
            raise FileNotFoundError(
                "BS-RoFormer backend selected but no config file was found. "
                f"Expected a config at {config_path}."
            )

        repo_dir = self._repo_dir()
        inference_script = self._inference_script()
        if not repo_dir.is_dir() or not inference_script.exists():
            raise FileNotFoundError(
                "BS-RoFormer backend selected but the official inference repo was not found. "
                f"Expected inference.py at {inference_script}."
            )

        verify_or_raise(checkpoint, what="BS-RoFormer checkpoint")
        verify_or_raise(config_path, what="BS-RoFormer config")

        return checkpoint, config_path, repo_dir

    def _load_external_config(self, config_path: Path) -> dict[str, Any]:
        import yaml

        with config_path.open("r", encoding="utf-8") as handle:
            data = yaml.load(handle, Loader=yaml.FullLoader)
        if not isinstance(data, dict):
            raise ValueError(f"BS-RoFormer config at {config_path} is not a valid mapping.")
        return data

    def _normalize_instrument_name(self, instrument: str) -> str:
        normalized = re.sub(r"[\s\-]+", "_", str(instrument).strip().lower())
        return normalized.strip("_")

    def _expected_instruments(self, external_config: dict[str, Any]) -> list[str]:
        training = external_config.get("training", {})
        if not isinstance(training, dict):
            return []

        target_instrument = training.get("target_instrument")
        if target_instrument:
            return [str(target_instrument)]

        instruments = training.get("instruments", [])
        if not isinstance(instruments, list):
            return []
        return [str(item) for item in instruments]

    def _canonical_instrument_map(self, instruments: list[str]) -> dict[str, str]:
        canonical_map: dict[str, str] = {}
        for instrument in instruments:
            canonical_name = self._normalize_instrument_name(instrument)
            if not canonical_name:
                continue
            if Path(canonical_name).name != canonical_name or canonical_name in (".", ".."):
                raise ValueError("Invalid instrument name in BS-RoFormer config")
            if canonical_name in canonical_map.values():
                raise RuntimeError(
                    "BS-RoFormer config contains ambiguous instrument names after normalization. "
                    f"Multiple instruments map to {canonical_name!r}."
                )
            canonical_map[instrument] = canonical_name
        return canonical_map

    def _validate_pipeline_compatibility(self, instruments: list[str], config_path: Path) -> None:
        instrument_map = self._canonical_instrument_map(instruments)
        available = set(instrument_map.values())
        if self.runtime.process_mode == "guitar-only":
            required = {"guitar"}
        else:
            required = {self._normalize_instrument_name(stem) for stem in self.config.stems}

        missing = sorted(required - available)
        if missing:
            raise RuntimeError(
                "BS-RoFormer config is not compatible with the current pipeline mode. "
                f"Config {config_path} outputs {sorted(instruments)} (normalized: {sorted(available)}), but "
                f"process_mode={self.runtime.process_mode} requires {sorted(required)}. "
                "Use a compatible multi-stem config, or run guitar-only with a guitar-targeted model."
            )

    def _build_command(self, *, input_dir: Path, store_dir: Path, checkpoint: Path, config_path: Path) -> list[str]:
        command = [
            sys.executable,
            self._inference_script().as_posix(),
            "--model_type",
            self.config.model.bs_roformer_model_type,
            "--config_path",
            config_path.as_posix(),
            "--start_check_point",
            checkpoint.as_posix(),
            "--input_folder",
            input_dir.as_posix(),
            "--store_dir",
            store_dir.as_posix(),
            "--filename_template",
            "{instr}",
        ]

        if self._should_force_cpu():
            command.append("--force_cpu")
        if self.config.model.bs_roformer_use_tta:
            command.append("--use_tta")

        return command

    def _should_force_cpu(self) -> bool:
        if self.runtime.device == "cpu":
            return True
        if self.runtime.device != "auto":
            return False

        # The external MSST runner is only reliable on CUDA; when "auto" would
        # pick MPS, fall back to CPU instead.
        return resolve_device("auto") == "mps"

    def _prepare_input_folder(self, input_file: Path, input_dir: Path) -> Path:
        input_dir.mkdir(parents=True, exist_ok=True)
        prepared_input = input_dir / input_file.name
        if input_file.suffix.lower() == ".m4a":
            prepared_input = prepared_input.with_suffix(".wav")
            audio, sample_rate = load_audio(input_file)
            save_audio(prepared_input, audio, sample_rate)
        else:
            shutil.copy2(input_file, prepared_input)
        return prepared_input

    def _run_external_inference(self, command: list[str], repo_dir: Path) -> None:
        self.logger.log(f"BS-RoFormer exec: cwd={repo_dir} cmd={' '.join(command)}")
        timeout_seconds = self.config.model.bs_roformer_timeout_seconds
        try:
            if self.reporter.status_file is None:
                completed = subprocess.run(
                    command, cwd=repo_dir, capture_output=True, text=True,
                    check=False, timeout=timeout_seconds,
                )
            else:
                environment = os.environ.copy()
                environment.pop("GSS_DAEMON_TOKEN", None)
                environment.pop(self.config.model.mvsep_api_token_env, None)
                deadline = time.monotonic() + timeout_seconds
                with subprocess.Popen(
                    command, cwd=repo_dir, env=environment, text=True,
                    stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                ) as process:
                    try:
                        while True:
                            self.reporter.raise_if_cancelled()
                            try:
                                stdout, stderr = process.communicate(timeout=0.25)
                                break
                            except subprocess.TimeoutExpired:
                                if time.monotonic() >= deadline:
                                    raise
                    except BaseException:
                        process.kill()
                        process.communicate()
                        raise
                    completed = subprocess.CompletedProcess(command, process.returncode, stdout, stderr)
        except subprocess.TimeoutExpired as exc:
            stdout = (exc.stdout or b"").decode("utf-8", errors="replace") if isinstance(exc.stdout, bytes) else (exc.stdout or "")
            stderr = (exc.stderr or b"").decode("utf-8", errors="replace") if isinstance(exc.stderr, bytes) else (exc.stderr or "")
            if stdout:
                self.logger.log(f"BS-RoFormer stdout:\n{stdout.strip()}")
            if stderr:
                self.logger.log(f"BS-RoFormer stderr:\n{stderr.strip()}")
            raise RuntimeError(
                f"BS-RoFormer inference timed out after {timeout_seconds}s and was terminated."
            ) from exc

        if completed.stdout:
            self.logger.log(f"BS-RoFormer stdout:\n{completed.stdout.strip()}")
        if completed.stderr:
            self.logger.log(f"BS-RoFormer stderr:\n{completed.stderr.strip()}")

        if completed.returncode != 0:
            raise RuntimeError(
                "BS-RoFormer inference failed. "
                f"Exit code: {completed.returncode}. "
                "See the session log for stdout/stderr details."
            )

    def _resolve_raw_output(self, store_dir: Path, instrument: str) -> Path:
        candidates = sorted(path for path in store_dir.glob(f"{instrument}.*") if path.is_file())
        if not candidates:
            normalized_instrument = self._normalize_instrument_name(instrument)
            candidates = sorted(
                path
                for path in store_dir.iterdir()
                if path.is_file() and self._normalize_instrument_name(path.stem) == normalized_instrument
            )
        if not candidates:
            available_files = sorted(path.name for path in store_dir.iterdir() if path.is_file()) if store_dir.exists() else []
            raise FileNotFoundError(
                f"BS-RoFormer did not produce an output file for stem '{instrument}' in {store_dir}. "
                f"Available files: {available_files}"
            )
        return candidates[0]

    def separate(self, input_file: Path, output_dir: Path) -> StemSeparationResult:
        output_dir.mkdir(parents=True, exist_ok=True)
        checkpoint, config_path, repo_dir = self._validate_ready()
        external_config = self._load_external_config(config_path)
        expected_instruments = self._expected_instruments(external_config)
        if not expected_instruments:
            raise RuntimeError(f"Unable to resolve instruments from BS-RoFormer config at {config_path}.")
        self._validate_pipeline_compatibility(expected_instruments, config_path)
        canonical_instrument_map = self._canonical_instrument_map(expected_instruments)

        keep_raw = self.runtime.keep_intermediate
        needs_lossless_processing = requires_lossless_processing_stems(self.runtime)
        raw_root = output_dir / "_bs_roformer_raw"
        job_root = raw_root / input_file.stem if (keep_raw or needs_lossless_processing) else output_dir / "_bs_roformer_tmp" / input_file.stem
        input_dir = job_root / "input"
        store_dir = job_root / "output"

        self.reporter.write(
            phase="stage-1",
            message=f"Stage 2/4: Starting {self.config.model.bs_roformer_model_type} on {input_file.name}",
            progress=0.10,
        )
        self.reporter.raise_if_cancelled()

        if self._should_force_cpu():
            self.logger.log(
                "BS-RoFormer auto device fallback: forcing CPU because the current model path "
                "is not stable on Apple MPS for complex scatter operations."
            )

        self._prepare_input_folder(input_file, input_dir)
        command = self._build_command(input_dir=input_dir, store_dir=store_dir, checkpoint=checkpoint, config_path=config_path)
        self._run_external_inference(command, repo_dir)
        self.reporter.raise_if_cancelled()

        exported_files: dict[str, Path] = {}
        processing_files: dict[str, Path] = {}
        suffix = f".{self.runtime.output_format}"
        export_start_progress = 0.54
        export_end_progress = 0.90 if self.runtime.process_mode == "stems-only" else 0.55

        for stem_index, stem_name in enumerate(expected_instruments):
            self.reporter.raise_if_cancelled()
            canonical_stem_name = canonical_instrument_map[stem_name]
            raw_file = self._resolve_raw_output(store_dir, stem_name)
            exported_file = output_dir / f"{input_file.stem}_{canonical_stem_name}{suffix}"
            audio, sample_rate = load_audio(raw_file, None)
            save_audio(exported_file, audio, sample_rate, self.runtime.mp3_bitrate_kbps)

            exported_files[canonical_stem_name] = exported_file
            processing_files[canonical_stem_name] = raw_file if (keep_raw or needs_lossless_processing) else exported_file

            export_progress = export_start_progress + (export_end_progress - export_start_progress) * ((stem_index + 1) / len(expected_instruments))
            self.reporter.write(
                phase="stage-1",
                message=f"Stage 2/4: Exporting stem {stem_index + 1}/{len(expected_instruments)} ({canonical_stem_name})",
                progress=export_progress,
            )

        if not keep_raw and not needs_lossless_processing and job_root.exists():
            shutil.rmtree(job_root, ignore_errors=True)

        self.logger.log(
            f"BS-RoFormer finished with output_format={self.runtime.output_format} "
            f"processing_format={'wav' if needs_lossless_processing else self.runtime.output_format} "
            f"model_type={self.config.model.bs_roformer_model_type}"
        )

        return StemSeparationResult(exported_files=exported_files, processing_files=processing_files)
