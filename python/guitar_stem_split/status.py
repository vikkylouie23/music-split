from __future__ import annotations

import json
import os
import threading
import time
from dataclasses import dataclass, asdict
from pathlib import Path
from typing import Any


class PipelineCancelledError(Exception):
    """Raised at pipeline checkpoint boundaries when a cancel marker appears."""


@dataclass
class StatusSnapshot:
    phase: str
    message: str
    progress: float
    running: bool
    finished: bool
    failed: bool
    error: str = ""
    updated_at: float = 0.0
    summary: str = ""
    job_id: str = ""
    output_dir: str = ""
    manifest_file: str = ""
    log_file: str = ""
    provider: str = ""
    warning: str = ""


class StatusReporter:
    def __init__(self, status_file: Path | None, *, job_id: str = "") -> None:
        self.job_id = job_id
        self.status_file = status_file
        self.log_file: Path | None = None

    def attach_log_file(self, log_file: Path | None) -> None:
        self.log_file = log_file

    def write(
        self,
        *,
        phase: str,
        message: str,
        progress: float,
        running: bool = True,
        finished: bool = False,
        failed: bool = False,
        error: str = "",
        summary: str = "",
        output_dir: str = "",
        manifest_file: str = "",
        log_file: str = "",
        provider: str = "",
        warning: str = "",
    ) -> None:
        if self.status_file is None:
            return
        payload = StatusSnapshot(
            phase=phase,
            message=message,
            progress=max(0.0, min(progress, 1.0)),
            running=running,
            finished=finished,
            failed=failed,
            error=error,
            updated_at=time.time(),
            summary=summary, job_id=self.job_id, output_dir=output_dir,
            manifest_file=manifest_file, log_file=log_file, provider=provider, warning=warning,
        )
        self.status_file.parent.mkdir(parents=True, exist_ok=True)
        # MVSep download workers call this from multiple threads; a unique tmp
        # name keeps concurrent writers from clobbering each other's partial file.
        tmp = self.status_file.with_name(
            f"{self.status_file.name}.{os.getpid()}.{threading.get_ident()}.tmp"
        )
        tmp.write_text(json.dumps(asdict(payload), indent=2), encoding="utf-8")
        os.replace(tmp, self.status_file)

        if self.log_file is not None:
            self.log_file.parent.mkdir(parents=True, exist_ok=True)
            with self.log_file.open("a", encoding="utf-8") as handle:
                handle.write(
                    f"[{time.strftime('%Y-%m-%d %H:%M:%S')}] "
                    f"phase={payload.phase} progress={payload.progress:.3f} "
                    f"running={payload.running} finished={payload.finished} failed={payload.failed} "
                    f"message={payload.message}\n"
                )

    def cancel_requested(self) -> bool:
        """Cooperative cancellation: an external supervisor (the HTTP daemon)
        drops a `<status_file>.cancel` marker next to the status file; pipeline
        loops poll this between chunks."""
        if self.status_file is None:
            return False
        return self.status_file.with_name(self.status_file.name + ".cancel").exists()

    def raise_if_cancelled(self) -> None:
        if self.cancel_requested():
            raise PipelineCancelledError()

    def read(self) -> dict[str, Any] | None:
        if self.status_file is None or not self.status_file.exists():
            return None
        return json.loads(self.status_file.read_text(encoding="utf-8"))
