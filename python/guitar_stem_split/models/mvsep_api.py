from __future__ import annotations

import os
import shutil
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from threading import Lock
from typing import Any

import requests

from ..config import AppConfig, RuntimeOptions
from ..logger import SessionLogger
from ..status import StatusReporter


def fetch_mvsep_user_info(config: AppConfig) -> dict[str, Any]:
    token = config.model.mvsep_api_token or os.environ.get(config.model.mvsep_api_token_env)
    if not token and config.model.mvsep_api_token_file.exists():
        token = config.model.mvsep_api_token_file.read_text(encoding="utf-8").strip()
    if not token:
        return {"success": False, "error": "No MVSep token configured."}

    try:
        response = requests.get(f"{config.model.mvsep_api_base_url}/app/user", params={"api_token": token}, timeout=60)
        response.raise_for_status()
        payload = response.json()
    except requests.RequestException as exc:
        # requests errors may contain the query URL, including the API token.
        return {"success": False, "error": f"Account check failed ({type(exc).__name__})."}
    if not payload.get("success"):
        return payload

    data = payload.get("data", {})
    return {
        "success": True,
        "name": data.get("name", ""),
        "premium_enabled": data.get("premium_enabled", 0),
        "premium_minutes": data.get("premium_minutes", 0),
        "left_count": data.get("left_count", 0),
        "max_count": data.get("max_count", 0),
    }


class MvsepLeadRhythmClient:
    def __init__(self, config: AppConfig, runtime: RuntimeOptions, reporter: StatusReporter) -> None:
        self.config = config
        self.runtime = runtime
        self.reporter = reporter
        self.logger = SessionLogger(reporter.log_file)

    def require_api_token(self) -> str:
        token = self._resolve_api_token()
        if not token:
            raise RuntimeError(
                f"MVSep API token not found. Set ${self.config.model.mvsep_api_token_env} "
                f"or create {self.config.model.mvsep_api_token_file}."
            )
        return token

    def separate(self, *, input_file: Path, output_dir: Path) -> dict[str, Any]:
        token = self.require_api_token()
        self.reporter.raise_if_cancelled()
        self.reporter.write(
            phase="stage-2",
            message="Submitting lead/rhythm split to MVSep API",
            progress=0.55,
        )
        self.logger.log(
            f"MVSep submit: sep_type={self.config.model.mvsep_lead_rhythm_sep_type} "
            f"model_type={self.config.model.mvsep_lead_rhythm_model_type} output_format={self.runtime.output_format}"
        )

        hash_value = self._create_job(input_file=input_file, token=token)
        self.logger.log(f"MVSep job created: hash={hash_value}")
        info = self._wait_for_result(hash_value=hash_value, token=token)
        files = self._download_result_files(info=info, output_dir=output_dir, stem_prefix=input_file.stem)

        return {
            "files": files,
            "metadata": {
                "provider": "mvsep-api",
                "applied": True,
                "hash": hash_value,
                "sep_type": self.config.model.mvsep_lead_rhythm_sep_type,
                "model_type": self.config.model.mvsep_lead_rhythm_model_type,
                "status": "done",
                "raw_file_names": [Path(item.get("download") or "").name for item in info.get("files", [])],
            },
        }

    def _resolve_api_token(self) -> str | None:
        token = self.config.model.mvsep_api_token or os.environ.get(self.config.model.mvsep_api_token_env)
        if token:
            return token.strip()

        token_file = self.config.model.mvsep_api_token_file
        if token_file.exists():
            return token_file.read_text(encoding="utf-8").strip()

        return None

    def _create_job(self, *, input_file: Path, token: str) -> str:
        with input_file.open("rb") as handle:
            response = requests.post(
                f"{self.config.model.mvsep_api_base_url}/separation/create",
                files={
                    "audiofile": (input_file.name, handle, "application/octet-stream"),
                    "api_token": (None, token),
                    "sep_type": (None, str(self.config.model.mvsep_lead_rhythm_sep_type)),
                    "add_opt1": (None, str(self.config.model.mvsep_lead_rhythm_model_type)),
                    "add_opt2": (None, ""),
                    "output_format": (None, str(self._output_format_id())),
                    "is_demo": (None, "0"),
                },
                timeout=300,
            )
        response.raise_for_status()
        payload = response.json()
        self._ensure_success(payload, "create")

        hash_value = payload.get("data", {}).get("hash")
        if not hash_value:
            raise RuntimeError("MVSep create response did not include a hash.")
        return str(hash_value)

    def _wait_for_result(self, *, hash_value: str, token: str) -> dict[str, Any]:
        params = {"hash": hash_value}

        for poll_index in range(self.config.model.mvsep_max_polls):
            self.reporter.raise_if_cancelled()
            response = requests.get(f"{self.config.model.mvsep_api_base_url}/separation/get", params=params, timeout=60)
            response.raise_for_status()
            payload = response.json()
            self._ensure_success(payload, "get")

            info = payload.get("data", {})
            status = str(payload.get("status", info.get("status", ""))).lower()

            if status == "done":
                return info
            if status in {"error", "failed"}:
                raise RuntimeError("MVSep reported a failed job.")

            progress = min(0.90, 0.58 + (poll_index / max(self.config.model.mvsep_max_polls, 1)) * 0.28)
            self.reporter.write(
                phase="stage-2",
                message=f"Stage 3/4: MVSep job {hash_value} status: {status or 'pending'}",
                progress=progress,
            )
            self.logger.log(f"MVSep poll: hash={hash_value} status={status or 'pending'}")
            remaining = self.config.model.mvsep_poll_interval_seconds
            while remaining > 0:
                self.reporter.raise_if_cancelled()
                time.sleep(min(0.25, remaining))
                remaining -= 0.25

        raise TimeoutError(f"MVSep job {hash_value} did not finish after {self.config.model.mvsep_max_polls} polls.")

    def _download_result_files(self, *, info: dict[str, Any], output_dir: Path, stem_prefix: str) -> dict[str, Path]:
        output_dir.mkdir(parents=True, exist_ok=True)
        raw_dir = output_dir / "_mvsep_raw"
        keep_raw = self.runtime.keep_intermediate
        if keep_raw:
            raw_dir.mkdir(parents=True, exist_ok=True)

        selected_infos = self._select_lead_rhythm_infos(info.get("files", []))
        if not selected_infos:
            raise RuntimeError(f"MVSep returned no downloadable files: {info}")

        downloaded: dict[str, Path] = {}
        total_bytes = {role: 0 for role in selected_infos}
        downloaded_bytes = {role: 0 for role in selected_infos}
        progress_lock = Lock()

        def _download(role: str, item: dict[str, Any]) -> tuple[str, Path]:
            url = item.get("url")
            name = item.get("download") or Path(url or f"{role}.wav").name
            if not url:
                raise RuntimeError(f"MVSep result for {role} is missing a download URL: {item}")
            final_target = output_dir / f"{stem_prefix}_{'lead_guitar' if role == 'lead_guitar' else 'rhythm_guitar'}{Path(name).suffix.lower()}"
            if final_target.suffix not in (".wav", ".mp3", ".flac"):
                raise RuntimeError("MVSep returned an unsupported audio type")
            target = raw_dir / f"{role}{final_target.suffix}" if keep_raw else final_target
            # Stream to a partial file first so an interrupted download never
            # leaves a truncated file under the final name.
            partial_target = target.with_name(target.name + ".part")
            self.reporter.raise_if_cancelled()
            self.logger.log(f"MVSep download start: role={role}")
            try:
                with requests.get(url, stream=True, timeout=300) as response:
                    response.raise_for_status()
                    total_bytes[role] = int(response.headers.get("Content-Length", "0") or "0")
                    with partial_target.open("wb") as handle:
                        for chunk in response.iter_content(chunk_size=1024 * 1024):
                            self.reporter.raise_if_cancelled()
                            if chunk:
                                handle.write(chunk)
                                with progress_lock:
                                    downloaded_bytes[role] += len(chunk)
                                    known_total = sum(total_bytes.values())
                                    known_downloaded = sum(downloaded_bytes.values())
                                    if known_total > 0:
                                        fraction = known_downloaded / known_total
                                        percent = int(fraction * 100.0)
                                        progress = 0.86 + (0.12 * fraction)
                                        self.reporter.write(
                                            phase="stage-2",
                                            message=f"Stage 3/4: Downloading lead/rhythm files... {percent}%",
                                            progress=progress,
                                        )
                if not partial_target.stat().st_size:
                    raise RuntimeError("MVSep returned an empty download")
                partial_target.replace(target)
            except BaseException:
                partial_target.unlink(missing_ok=True)
                raise
            self.logger.log(f"MVSep download complete: role={role} file={target}")
            return role, target

        with ThreadPoolExecutor(max_workers=2) as pool:
            for role, path in pool.map(lambda item: _download(*item), selected_infos.items()):
                downloaded[role] = path

        lead = downloaded["lead_guitar"]
        rhythm = downloaded["rhythm_guitar"]
        lead_out = output_dir / f"{stem_prefix}_lead_guitar{lead.suffix.lower()}"
        rhythm_out = output_dir / f"{stem_prefix}_rhythm_guitar{rhythm.suffix.lower()}"
        if keep_raw:
            shutil.copy2(lead, lead_out)
            shutil.copy2(rhythm, rhythm_out)
        else:
            lead_out = lead
            rhythm_out = rhythm
        return {"lead_guitar": lead_out, "rhythm_guitar": rhythm_out}

    def _select_lead_rhythm_infos(self, files: list[dict[str, Any]]) -> dict[str, dict[str, Any]]:
        result: dict[str, dict[str, Any]] = {}
        lowered = [(str(item.get("download", "")).lower(), item) for item in files]

        for name, item in lowered:
            if "lead-guitar" in name or ("lead" in name and "guitar" in name):
                result["lead_guitar"] = item
            if "rhythm-guitar" in name or ("rhythm" in name and "guitar" in name):
                result["rhythm_guitar"] = item

        if "lead_guitar" in result and "rhythm_guitar" in result:
            return result

        if len(files) == 2:
            # Names are the only lead/rhythm signal left; sort so the mapping is
            # at least deterministic instead of trusting API list order.
            first, second = sorted(files, key=lambda item: str(item.get("download", "")))
            return {"lead_guitar": first, "rhythm_guitar": second}

        raise RuntimeError(
            "Unable to identify lead/rhythm files in MVSep response. "
            f"Files were: {[item.get('download', '') for item in files]}"
        )

    def _output_format_id(self) -> int:
        if self.runtime.output_format == "mp3":
            return 0
        if self.runtime.output_format == "flac":
            return 2
        return 1

    def _ensure_success(self, payload: dict[str, Any], endpoint: str) -> None:
        if payload.get("success") is True or payload.get("status") == "success":
            return
        raise RuntimeError(f"MVSep {endpoint} request failed.")
