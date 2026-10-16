from __future__ import annotations

import hashlib
import json
from pathlib import Path
from typing import Any

from .config import repo_root

CHECKSUMS_PATH = repo_root() / "models" / "model_checksums.json"
_READ_BLOCK = 1024 * 1024


def load_checksums(path: Path | None = None) -> dict[str, dict[str, str]]:
    checksums_path = path or CHECKSUMS_PATH
    if not checksums_path.exists():
        return {}
    with checksums_path.open("r", encoding="utf-8") as handle:
        data: Any = json.load(handle)
    if not isinstance(data, dict):
        return {}
    files = data.get("files")
    if not isinstance(files, dict):
        return {}
    return {str(key): dict(value) for key, value in files.items()}


def sha256_of(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        while True:
            block = handle.read(_READ_BLOCK)
            if not block:
                break
            digest.update(block)
    return digest.hexdigest()


def relative_model_path(path: Path) -> str:
    root = repo_root()
    try:
        return path.resolve().relative_to(root).as_posix()
    except ValueError:
        return path.resolve().as_posix()


def expected_sha256(path: Path, checksums: dict[str, dict[str, str]] | None = None) -> str | None:
    entry = (checksums if checksums is not None else load_checksums()).get(relative_model_path(path))
    if not entry:
        return None
    return entry.get("sha256") or None


def verify_file_sha256(path: Path, checksums: dict[str, dict[str, str]] | None = None) -> tuple[bool, str]:
    """Return (ok, detail). A missing checksum entry counts as ok."""
    expected = expected_sha256(path, checksums)
    if expected is None:
        return True, "no checksum registered; skipping verification"
    if not path.exists():
        return False, f"file {path} is missing"
    actual = sha256_of(path)
    if actual != expected:
        return (
            False,
            f"SHA-256 mismatch for {path}: expected {expected}, got {actual}. "
            "Refusing to use the file. Re-run scripts/bootstrap_models.py to repair it.",
        )
    return True, "checksum ok"


def verify_or_raise(path: Path, *, what: str = "model file") -> None:
    ok, detail = verify_file_sha256(path)
    if not ok:
        raise RuntimeError(f"{what} failed integrity verification: {detail}")
