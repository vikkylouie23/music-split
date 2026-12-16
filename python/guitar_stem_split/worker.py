from __future__ import annotations

import hmac
import json
import os
import queue
import threading
import time
from dataclasses import fields
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from typing import Any, Callable
from urllib.parse import urlparse

from .config import RuntimeOptions
from .jobs import (
    apply_model_preset as _apply_model_preset,
    build_config as _build_config,
    build_runtime as _build_runtime,
    execute_job,
    job_identifier,
)
from .model_pool import ModelPool
from .status import PipelineCancelledError

JobRunner = Callable[[Path, dict[str, Any]], dict[str, Any]]

_REQUEST_FIELDS = {f.name for f in fields(RuntimeOptions)} | {
    "job_id", "input", "output", "model_preset", "bs_roformer_tta", "mvsep_model_type",
}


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
            "job_id": self.id,
            "running": self.state in ("queued", "running"),
            "failed": self.state in ("failed", "cancelled"),
            "finished": self.state in ("failed", "cancelled", "done"),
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


def run_job_with_pool(pool: ModelPool, jobs_dir: Path, payload: dict[str, Any]) -> dict[str, Any]:
    job_id = job_identifier(payload["job_id"])
    return execute_job(
        payload, status_file=jobs_dir / f"{job_id}.status.json",
        log_file=Path(payload["output"]).resolve() / "guitar_stem_split.log",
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
        self._token = os.environ.get("GSS_DAEMON_TOKEN", "")
        self.host = host
        self.port = port
        self.jobs_dir = jobs_dir
        self.pool = pool or ModelPool()
        self.runner: JobRunner = runner or (lambda job_dir, payload: run_job_with_pool(self.pool, job_dir, payload))
        self._jobs: dict[str, Job] = {}
        self._lock = threading.Lock()
        self._queue: "queue.Queue[Job | None]" = queue.Queue()
        self._worker = threading.Thread(target=self._worker_loop, name="pipeline-worker", daemon=True)
        self._server: ThreadingHTTPServer | None = None

    def start(self) -> None:
        self.jobs_dir.mkdir(parents=True, exist_ok=True)
        self._server = ThreadingHTTPServer((self.host, self.port), self._make_handler())
        self._worker.start()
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
        self._http_thread.join()

    def shutdown(self) -> None:
        if self._server is not None:
            self._server.shutdown()
            self._server.server_close()
            self._server = None
            self._queue.put(None)
            self._worker.join(timeout=2)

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

            def _authenticated(self) -> bool:
                provided = self.headers.get("X-GSS-Token", "")
                if server._token and not hmac.compare_digest(provided.encode(), server._token.encode()):
                    self._send(401, {"error": "Unauthorized"})
                    return False
                return True

            def do_GET(self) -> None:  # noqa: N802
                if not self._authenticated():
                    return
                parsed = urlparse(self.path)
                if parsed.path == "/health":
                    with server._lock:
                        jobs = server._jobs.values()
                        states = {state: sum(1 for job in jobs if job.state == state) for state in ("queued", "running", "done", "failed", "cancelled")}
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
                        for field in ("manifest_file", "output_dir", "log_file", "provider", "warning"):
                            snapshot[field] = status.get(field, "")
                        if status.get("updated_at"):
                            snapshot["updated_at"] = float(status["updated_at"])
                        if status.get("error"):
                            snapshot["error"] = str(status["error"])
                    self._send(200, snapshot)
                    return
                self._send(404, {"error": "not found"})

            def do_POST(self) -> None:  # noqa: N802
                if not self._authenticated():
                    return
                path = urlparse(self.path).path
                if path.endswith("/cancel") and path.startswith("/jobs/"):
                    job_id = path[: -len("/cancel")].rsplit("/", 1)[-1]
                    with server._lock:
                        job = server._jobs.get(job_id)
                        if job is None:
                            self._send(404, {"error": f"unknown job {job_id}"})
                            return
                        if job.state in {"queued", "running"}:
                            job.cancel_requested = True
                            job.updated_at = time.time()
                            cancel_marker = server.jobs_dir / f"{job_id}.status.json.cancel"
                            cancel_marker.parent.mkdir(parents=True, exist_ok=True)
                            cancel_marker.touch()
                            if job.state == "queued":
                                job.phase = job.state = "cancelled"
                                job.message = "Cancelled before starting."
                    self._send(200, job.snapshot())
                    return
                if path != "/jobs":
                    self._send(404, {"error": "not found"})
                    return
                try:
                    length = int(self.headers.get("Content-Length", "0"))
                    if not 0 < length <= 65536:
                        raise ValueError("Invalid request size")
                    payload = json.loads(self.rfile.read(length))
                    if not isinstance(payload, dict) or payload.keys() - _REQUEST_FIELDS:
                        raise ValueError("Unknown job options")
                    for field in ("input", "output"):
                        value = payload.get(field)
                        if not isinstance(value, str) or not value.strip() or "\0" in value:
                            raise ValueError("Input and output paths are required")
                    job_id = job_identifier(payload.get("job_id"))
                    options = dict(payload)
                    _apply_model_preset(options)
                    _build_runtime(options)
                    if type(options.get("bs_roformer_tta", False)) is not bool or type(options.get("mvsep_model_type", 0)) is not int:
                        raise ValueError("Invalid model options")
                except (ValueError, TypeError, RecursionError) as exc:
                    self._send(400, {"error": str(exc)})
                    return

                with server._lock:
                    # Retried submissions must not start a second upload.
                    existing = server._jobs.get(job_id)
                    if existing and existing.payload == payload:
                        code, result = 202, {"id": job_id, "state": existing.state}
                    elif existing or (server.jobs_dir / f"{job_id}.status.json").exists():
                        code, result = 409, {"error": "Job ID already used"}
                    else:
                        job = Job(job_id, payload)
                        server._jobs[job_id] = job
                        server._queue.put(job)
                        code, result = 202, {"id": job_id, "state": "queued"}
                self._send(code, result)

        return Handler

    def _worker_loop(self) -> None:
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
            except queue.Empty:
                if (
                    idle_unload_secs > 0
                    and time.time() - last_busy_at >= idle_unload_secs
                ):
                    released = self.pool.clear()
                    if released:
                        print(
                            f"[daemon] idle {idle_unload_secs}s: released {released} cached model(s)",
                            flush=True,
                        )
                continue

            if job is None:
                self._queue.task_done()
                return
            try:
                if job.cancel_requested:
                    job.phase = job.state = "cancelled"
                    job.message = "Cancelled before starting."
                else:
                    job.state = "running"
                    job.phase = "prepare"
                    job.message = "Separation started."
                    job.updated_at = time.time()
                    payload = dict(job.payload)
                    payload["job_id"] = job.id
                    job.manifest = self.runner(self.jobs_dir, payload)
                    job.phase = job.state = "done"
                    job.progress = 1.0
                    job.message = "Finished."
            except PipelineCancelledError:
                job.phase = job.state = "cancelled"
                job.error = None
                job.message = "Separation cancelled."
            except Exception as exc:
                job.phase = job.state = "failed"
                job.error = f"{exc}"
                job.message = "Separation failed."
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
                with self._lock:
                    completed = [key for key, value in self._jobs.items()
                                 if value.state in ("done", "failed", "cancelled")]
                    for old_id in completed[:-100]:
                        del self._jobs[old_id]


def serve_forever(host: str, port: int, jobs_dir: Path, *, pool: ModelPool | None = None) -> None:
    server = PipelineServer(host, port, jobs_dir, pool=pool)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.shutdown()
