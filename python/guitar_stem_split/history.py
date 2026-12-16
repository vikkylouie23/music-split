from __future__ import annotations

import hashlib
import json
import os
import tempfile
import time
import uuid
from contextlib import contextmanager
from pathlib import Path
from typing import Any, Iterator

try:
    import fcntl
except ImportError:  # non-POSIX fallback; the app ships macOS-only today
    fcntl = None  # type: ignore[assignment]


def state_dir() -> Path:
    return Path.home() / "Library" / "Application Support" / "Guitar Stem Split"


def history_file() -> Path:
    return state_dir() / "history.json"


def legacy_history_file() -> Path:
    return Path.home() / ".guitar_stem_split" / "history.json"


def history_lock_file(target: Path) -> Path:
    return target.with_name(target.name + ".lock")


@contextmanager
def _history_lock(target: Path, timeout_seconds: float = 5.0) -> Iterator[None]:
    """Cross-process lock shared with the standalone app's TrackDatabase."""
    if fcntl is None:
        yield
        return

    lock_path = history_lock_file(target)
    lock_path.parent.mkdir(parents=True, exist_ok=True)
    with lock_path.open("a") as handle:
        deadline = time.monotonic() + timeout_seconds
        while True:
            try:
                fcntl.flock(handle.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
                break
            except OSError:
                if time.monotonic() >= deadline:
                    raise TimeoutError(f"Timed out waiting for the history lock: {lock_path}")
                time.sleep(0.05)
        try:
            yield
        finally:
            fcntl.flock(handle.fileno(), fcntl.LOCK_UN)


def _write_history(target: Path, entries: list) -> None:
    with tempfile.NamedTemporaryFile(mode="w", encoding="utf-8", dir=target.parent, delete=False) as handle:
        tmp = Path(handle.name)
        try:
            json.dump(entries, handle, indent=2, ensure_ascii=False, allow_nan=False)
            handle.flush()
            os.fsync(handle.fileno())
            os.replace(tmp, target)
        finally:
            tmp.unlink(missing_ok=True)


def _read_history(target: Path) -> list:
    if not target.exists():
        return []
    entries = json.loads(target.read_text(encoding="utf-8"))
    if not isinstance(entries, list):
        raise ValueError(f"Malformed history: {target}")
    return entries


def migrate_legacy_history_if_needed() -> Path:
    target = history_file()
    legacy = legacy_history_file()
    if not target.exists() and legacy.exists():
        target.parent.mkdir(parents=True, exist_ok=True)
        with _history_lock(target):
            if not target.exists():
                _write_history(target, _read_history(legacy))
    return target


def append_history_entry(entry: dict[str, Any], max_entries: int | None = None) -> None:
    target = migrate_legacy_history_if_needed()
    target.parent.mkdir(parents=True, exist_ok=True)
    with _history_lock(target):
        # A malformed library must be left intact for recovery, never reset.
        current = _read_history(target)
        if entry.get("id") and any(isinstance(item, dict) and item.get("id") == entry["id"] for item in current):
            raise ValueError("Job ID already used in history")
        current.insert(0, {"id": uuid.uuid4().hex, "created_at": time.time(), **entry})
        _write_history(target, current if max_entries is None else current[:max_entries])


def compute_file_md5(path: Path, chunk_size: int = 1024 * 1024) -> str:
    digest = hashlib.md5()

    with path.open("rb") as handle:
        while True:
            chunk = handle.read(chunk_size)
            if not chunk:
                break
            digest.update(chunk)

    return digest.hexdigest()


def summarize_manifest_exports(manifest: dict[str, Any]) -> dict[str, Any]:
    stems = manifest.get("stems", {}) if isinstance(manifest, dict) else {}
    guitar_detail = manifest.get("guitar_detail", {}) if isinstance(manifest, dict) else {}

    export_records: list[dict[str, str]] = []

    if isinstance(stems, dict):
        for name, path in sorted(stems.items()):
            export_records.append({"category": "stem", "name": str(name), "path": str(path)})

    if isinstance(guitar_detail, dict):
        for name, path in sorted(guitar_detail.items()):
            export_records.append({"category": "guitar_detail", "name": str(name), "path": str(path)})

    guitar_split = manifest.get("guitar_split", {}) if isinstance(manifest, dict) else {}
    guitar_split_hash = ""
    if isinstance(guitar_split, dict):
        guitar_split_hash = str(guitar_split.get("hash", ""))

    return {
        "export_records": export_records,
        "export_count": len(export_records),
        "stem_count": len(stems) if isinstance(stems, dict) else 0,
        "guitar_detail_count": len(guitar_detail) if isinstance(guitar_detail, dict) else 0,
        "guitar_split_hash": guitar_split_hash,
    }


def _find_entry(entries: list, entry_id: str) -> dict[str, Any] | None:
    if entry_id:
        for field in ("id", "input_md5"):
            for entry in entries:
                if isinstance(entry, dict) and str(entry.get(field, "")) == entry_id:
                    return entry
    return None


def upsert_workspace_state(entry_id: str, state: dict[str, Any], *, target: Path | None = None) -> dict[str, Any] | None:
    """Merge workspace updates while ignoring late snapshots for the same track."""
    history_path = target or migrate_legacy_history_if_needed()
    with _history_lock(history_path):
        entries = _read_history(history_path)
        entry = _find_entry(entries, entry_id)
        if entry is None:
            return None
        existing = entry.get("workspace")
        merged = dict(existing) if isinstance(existing, dict) else {}
        old = merged.get("revision")
        new = state.get("revision")
        if isinstance(old, (int, float)) and isinstance(new, (int, float)) and new < old:
            return merged
        merged.update(state)
        entry["workspace"] = merged
        entry["workspace_updated_at"] = time.time()
        _write_history(history_path, entries)
        return merged


def load_workspace_state(entry_id: str, *, target: Path | None = None) -> dict[str, Any] | None:
    history_path = target or migrate_legacy_history_if_needed()
    with _history_lock(history_path):
        entry = _find_entry(_read_history(history_path), entry_id)
        workspace = entry.get("workspace") if entry else None
        return dict(workspace) if isinstance(workspace, dict) else None
