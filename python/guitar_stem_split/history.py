from __future__ import annotations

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
