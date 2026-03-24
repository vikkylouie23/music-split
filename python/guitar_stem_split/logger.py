from __future__ import annotations

import time
from pathlib import Path


class SessionLogger:
    def __init__(self, log_file: Path | None) -> None:
        self.log_file = log_file

    def log(self, message: str) -> None:
        if self.log_file is None:
            return
        self.log_file.parent.mkdir(parents=True, exist_ok=True)
        timestamp = time.strftime("%Y-%m-%d %H:%M:%S")
        with self.log_file.open("a", encoding="utf-8") as handle:
            handle.write(f"[{timestamp}] {message}\n")
