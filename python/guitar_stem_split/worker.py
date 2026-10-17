from __future__ import annotations

import json
import queue
import threading
import time
import traceback
import uuid
from dataclasses import asdict
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from typing import Any, Callable
from urllib.parse import urlparse

from .config import AppConfig, RuntimeOptions
from .model_pool import ModelPool
from .status import PipelineCancelledError

JobRunner = Callable[[Path, dict[str, Any]], dict[str, Any]]

MODEL_PRESET_MEL_BAND_ROFORMER_GUITAR = "mel-band-roformer-guitar"


class Job:
    def __init__(self, job_id: str, payload: dict[str, Any]) -> None:
        self.id = job_id
        self.payload = payload
        self.state = "queued"
        self.error: str | None = None
        self.manifest: dict[str, Any] | None = None
        self.updated_at = time.time()
        self.progress = 0.0
        self.phase = "queued"
        self.message = "Waiting for an available worker."
        self.cancel_requested = False

    def snapshot(self) -> dict[str, Any]:
        return {
            "id": self.id,
            "state": self.state,
            "progress": self.progress,
            "phase": self.phase,
            "message": self.message,
            "error": self.error,
            "updated_at": self.updated_at,
            "manifest": self.manifest,
            "cancel_requested": self.cancel_requested,
        }


def _read_status_file(jobs_dir: Path, job_id: str) -> dict[str, Any] | None:
    status_path = jobs_dir / f"{job_id}.status.json"
    if not status_path.exists():
        return None
    try:
        return json.loads(status_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError):
        return None


def _apply_model_preset(payload: dict[str, Any]) -> None:
    """Replicates the CLI's `--model-preset` resolution on the job payload."""
    if payload.get("model_preset") != MODEL_PRESET_MEL_BAND_ROFORMER_GUITAR:
        return
    if not payload.get("process_mode") or payload["process_mode"] == "stems-only":
        payload["process_mode"] = "guitar-only"
    payload["guitar_splitter"] = "local"
    payload["stems_backend"] = "bs-roformer"
    payload["bs_roformer_model_type"] = "mel_band_roformer"


def _build_runtime(payload: dict[str, Any]) -> RuntimeOptions:
    allowed = {
        "device",
        "output_format",
        "mp3_bitrate_kbps",
        "one_click_preset",
        "export_mid_side_debug",
        "guitar_splitter",
        "guitar_stem_model",
        "process_mode",
        "keep_intermediate",
        "write_manifest",
    }
    runtime_values = {key: payload[key] for key in allowed if key in payload}
    return RuntimeOptions(**runtime_values)


def _build_config(payload: dict[str, Any]) -> AppConfig:
    config = AppConfig()
    overrides = {
        "demucs_model_name": payload.get("demucs_model"),
        "stem_separator_backend": payload.get("stems_backend"),
        "bandsplit_checkpoint": Path(payload["bandsplit_checkpoint"]) if payload.get("bandsplit_checkpoint") else None,
        "bs_roformer_model_type": payload.get("bs_roformer_model_type"),
        "bs_roformer_use_tta": payload.get("bs_roformer_tta"),
        "bs_roformer_repo_dir": Path(payload["bs_roformer_repo"]) if payload.get("bs_roformer_repo") else None,
        "bs_roformer_config_path": Path(payload["bs_roformer_config"]) if payload.get("bs_roformer_config") else None,
        "bs_roformer_checkpoint": Path(payload["bs_roformer_checkpoint"]) if payload.get("bs_roformer_checkpoint") else None,
        "mvsep_api_token": payload.get("mvsep_api_token"),
        "mvsep_api_token_file": Path(payload["mvsep_token_file"]) if payload.get("mvsep_token_file") else None,
        "mvsep_lead_rhythm_model_type": payload.get("mvsep_model_type"),
    }
    for field_name, value in overrides.items():
        if value is not None:
            setattr(config.model, field_name, value)
    return config


def run_job_with_pool(pool: ModelPool, jobs_dir: Path, payload: dict[str, Any]) -> dict[str, Any]:
    from .pipeline import run_pipeline

    job_id = payload["job_id"]
    input_file = Path(payload["input"]).resolve()
    output_dir = Path(payload["output"]).resolve()
    jobs_dir.mkdir(parents=True, exist_ok=True)
    _apply_model_preset(payload)
    runtime = _build_runtime(payload)
    config = _build_config(payload)
    return run_pipeline(
        input_file,
        output_dir,
        config=config,
        runtime=runtime,
        status_file=jobs_dir / f"{job_id}.status.json",
        log_file=jobs_dir / f"{job_id}.log",
        model_pool=pool,
    )


class PipelineServer:
    """Threaded JSON HTTP server that runs separation jobs sequentially with a shared ModelPool.

    Endpoints:
      POST /jobs              {"input": "...", "output": "...", ...} -> {"id": "...", "state": "queued"}
      GET  /jobs/<id>         job snapshot incl. progress from the job status file
      POST /jobs/<id>/cancel  cooperative cancel via the status-file cancel marker
      GET  /health            {"ok": true, "model_pool": {...}, "jobs": {...}}
    """

    def __init__(
        self,
        host: str,
        port: int,
        jobs_dir: Path,
        *,
        pool: ModelPool | None = None,
        runner: JobRunner | None = None,
    ) -> None:
        self.host = host
        self.port = port
        self.jobs_dir = jobs_dir
        self.pool = pool or ModelPool()
        self.runner: JobRunner = runner or (lambda job_dir, payload: run_job_with_pool(self.pool, job_dir, payload))
        self._jobs: dict[str, Job] = {}
        self._lock = threading.Lock()
        self._queue: "queue.Queue[Job]" = queue.Queue()
        self._worker = threading.Thread(target=self._worker_loop, name="pipeline-worker", daemon=True)
        self._server: ThreadingHTTPServer | None = None

    def start(self) -> None:
        self.jobs_dir.mkdir(parents=True, exist_ok=True)
        self._worker.start()
        self._server = ThreadingHTTPServer((self.host, self.port), self._make_handler())
        self._http_thread = threading.Thread(target=self._server.serve_forever, name="pipeline-http", daemon=True)
        self._http_thread.start()

    @property
    def bound_port(self) -> int | None:
        if self._server is None:
            return None
        return int(self._server.server_address[1])

    def serve_forever(self) -> None:
        if self._server is None:
            self.start()
        assert self._server is not None
        self._server.serve_forever()

    def shutdown(self) -> None:
        if self._server is not None:
            self._server.shutdown()

    def _make_handler(self) -> type[BaseHTTPRequestHandler]:
        server = self

        class Handler(BaseHTTPRequestHandler):
            def log_message(self, format: str, *args: Any) -> None:  # noqa: A002
                return

            def _send(self, code: int, payload: dict[str, Any]) -> None:
                body = json.dumps(payload).encode("utf-8")
                self.send_response(code)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)

            def do_GET(self) -> None:  # noqa: N802
                parsed = urlparse(self.path)
                if parsed.path == "/health":
                    with server._lock:
                        jobs = server._jobs.values()
                        states = {state: sum(1 for job in jobs if job.state == state) for state in ("queued", "running", "done", "failed")}
                    self._send(200, {"ok": True, "model_pool": server.pool.stats(), "jobs": states})
                    return
                if parsed.path.startswith("/jobs/"):
                    job_id = parsed.path.rsplit("/", 1)[-1]
                    job = server._jobs.get(job_id)
                    if job is None:
                        self._send(404, {"error": f"unknown job {job_id}"})
                        return
                    snapshot = job.snapshot()
                    status = _read_status_file(server.jobs_dir, job_id)
                    if status:
                        snapshot["progress"] = float(status.get("progress", 0.0))
                        snapshot["phase"] = str(status.get("phase", ""))
                        snapshot["message"] = str(status.get("message", ""))
                        snapshot["summary"] = str(status.get("summary", ""))
                        snapshot["running"] = bool(status.get("running", False))
                        snapshot["finished"] = bool(status.get("finished", False))
                        snapshot["failed"] = bool(status.get("failed", False))
                        if status.get("updated_at"):
                            snapshot["updated_at"] = float(status["updated_at"])
                        if status.get("error"):
                            snapshot["error"] = str(status["error"])
                    self._send(200, snapshot)
                    return
                self._send(404, {"error": "not found"})

            def do_POST(self) -> None:  # noqa: N802
                path = urlparse(self.path).path
                if path.endswith("/cancel") and path.startswith("/jobs/"):
                    job_id = path[: -len("/cancel")].rsplit("/", 1)[-1]
                    with server._lock:
                        job = server._jobs.get(job_id)
                        if job is None:
                            self._send(404, {"error": f"unknown job {job_id}"})
                            return
                        job.cancel_requested = True
                        job.updated_at = time.time()
                        if job.state in {"queued", "running"}:
                            cancel_marker = server.jobs_dir / f"{job_id}.status.json.cancel"
                            cancel_marker.parent.mkdir(parents=True, exist_ok=True)
                            cancel_marker.write_text("cancel", encoding="utf-8")
                            if job.state == "queued":
                                job.state = "cancelled"
                                job.message = "Cancelled before starting."
                    self._send(200, job.snapshot())
                    return
                if path != "/jobs":
                    self._send(404, {"error": "not found"})
                    return
                length = int(self.headers.get("Content-Length", "0"))
                try:
                    payload = json.loads(self.rfile.read(length) or b"{}")
                except json.JSONDecodeError as exc:
                    self._send(400, {"error": f"invalid JSON: {exc}"})
                    return
                if "input" not in payload or "output" not in payload:
                    self._send(400, {"error": "'input' and 'output' are required"})
                    return
                job_id = uuid.uuid4().hex[:12]
                job = Job(job_id, payload)
                with server._lock:
                    server._jobs[job_id] = job
                server._queue.put(job)
                self._send(202, {"id": job_id, "state": "queued"})

        return Handler

    def _worker_loop(self) -> None:
        import os
        import queue as queue_module

        # Idle unload: a practice session leaves the daemon open for hours;
        # after this many idle seconds the model weights are released so they
        # stop pinning RAM. 0 disables. The next job reloads on demand.
        try:
            idle_unload_secs = max(0, int(os.environ.get("GSS_DAEMON_IDLE_UNLOAD_SECS", "900")))
        except ValueError:
            idle_unload_secs = 900
        last_busy_at = time.time()

        while True:
            try:
                job = self._queue.get(timeout=5)
            except queue_module.Empty:
                if (
                    idle_unload_secs > 0
                    and time.time() - last_busy_at >= idle_unload_secs
                    and self.pool.stats()["demucs_models"]
                ):
                    released = self.pool.clear()
                    if released:
                        print(
                            f"[daemon] idle {idle_unload_secs}s: released {released} cached model(s)",
                            flush=True,
                        )
                continue

            try:
                if job.cancel_requested:
                    job.state = "cancelled"
                    job.message = "Cancelled before starting."
                else:
                    job.state = "running"
                    job.phase = "prepare"
                    job.message = "Separation started."
                    job.updated_at = time.time()
                    payload = dict(job.payload)
                    payload["job_id"] = job.id
                    job.manifest = self.runner(self.jobs_dir, payload)
                    job.state = "done"
                    job.progress = 1.0
                    job.message = "Finished."
            except PipelineCancelledError:
                job.state = "cancelled"
                job.error = None
                job.message = "Separation cancelled."
            except Exception as exc:
                job.state = "failed"
                job.error = f"{exc}"
                job.message = traceback.format_exc(limit=5)
            finally:
                job.updated_at = time.time()
                last_busy_at = time.time()
                # Drop the cancel marker so finished jobs leave nothing behind.
                cancel_marker = self.jobs_dir / f"{job.id}.status.json.cancel"
                if cancel_marker.exists():
                    try:
                        cancel_marker.unlink()
                    except OSError:
                        pass
                self._queue.task_done()


def serve_forever(host: str, port: int, jobs_dir: Path, *, pool: ModelPool | None = None) -> None:
    server = PipelineServer(host, port, jobs_dir, pool=pool)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
