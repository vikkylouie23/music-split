from __future__ import annotations

import json
import time
from dataclasses import dataclass, asdict
from pathlib import Path
from typing import Any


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


class StatusReporter:
    def __init__(self, status_file: Path | None) -> None:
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
            summary=summary,
        )
        self.status_file.parent.mkdir(parents=True, exist_ok=True)
        tmp = self.status_file.with_suffix(self.status_file.suffix + ".tmp")
        tmp.write_text(json.dumps(asdict(payload), indent=2), encoding="utf-8")
        tmp.replace(self.status_file)

        if self.log_file is not None:
            self.log_file.parent.mkdir(parents=True, exist_ok=True)
            with self.log_file.open("a", encoding="utf-8") as handle:
                handle.write(
                    f"[{time.strftime('%Y-%m-%d %H:%M:%S')}] "
                    f"phase={payload.phase} progress={payload.progress:.3f} "
                    f"running={payload.running} finished={payload.finished} failed={payload.failed} "
                    f"message={payload.message}\n"
                )

    def read(self) -> dict[str, Any] | None:
        if self.status_file is None or not self.status_file.exists():
            return None
        return json.loads(self.status_file.read_text(encoding="utf-8"))
