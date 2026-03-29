from __future__ import annotations

import hashlib
import json
import time
import uuid
from pathlib import Path
from typing import Any


def state_dir() -> Path:
    return Path.home() / "Library" / "Application Support" / "Guitar Stem Split"


def history_file() -> Path:
    return state_dir() / "history.json"


def legacy_history_file() -> Path:
    return Path.home() / ".guitar_stem_split" / "history.json"


def resolve_history_file() -> Path:
    new_file = history_file()
    old_file = legacy_history_file()
    if new_file.exists():
        return new_file
    if old_file.exists():
        return old_file
    return new_file


def migrate_legacy_history_if_needed() -> Path:
    new_file = history_file()
    old_file = legacy_history_file()

    if new_file.exists() or not old_file.exists():
        return new_file

    new_file.parent.mkdir(parents=True, exist_ok=True)
    try:
        new_file.write_text(old_file.read_text(encoding="utf-8"), encoding="utf-8")
    except Exception:
        return old_file
    return new_file


def append_history_entry(entry: dict[str, Any], max_entries: int = 30) -> None:
    target = migrate_legacy_history_if_needed()
    target.parent.mkdir(parents=True, exist_ok=True)

    if target.exists():
        try:
            current = json.loads(target.read_text(encoding="utf-8"))
            if not isinstance(current, list):
                current = []
        except Exception:
            current = []
    else:
        current = []

    current.insert(
        0,
        {
            "id": uuid.uuid4().hex,
            "created_at": time.time(),
            **entry,
        },
    )
    current = current[:max_entries]
    target.write_text(json.dumps(current, indent=2, ensure_ascii=False), encoding="utf-8")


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
