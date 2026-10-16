from __future__ import annotations

import json
import tempfile
import unittest
from pathlib import Path

from guitar_stem_split.history import load_workspace_state, upsert_workspace_state


class WorkspaceStateTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temp_dir = Path(tempfile.mkdtemp())
        self.history_path = self.temp_dir / "history.json"
        self.entries = [
            {"id": "entry-1", "input_md5": "md5-1", "input_file": "/tmp/a.mp3"},
            {"id": "entry-2", "input_md5": "md5-2", "input_file": "/tmp/b.mp3"},
        ]
        self.history_path.write_text(json.dumps(self.entries), encoding="utf-8")

    def _read_entries(self) -> list[dict]:
        return json.loads(self.history_path.read_text(encoding="utf-8"))

    def test_upsert_and_load_by_entry_id(self) -> None:
        state = {"volume": 0.8, "soloed": ["guitar"], "loop": [12.0, 18.5], "speed": 0.75}
        merged = upsert_workspace_state("entry-1", state, target=self.history_path)
        self.assertEqual(merged, state)
        self.assertEqual(load_workspace_state("entry-1", target=self.history_path), state)
        entries = self._read_entries()
        self.assertEqual(entries[0]["workspace"], state)
        self.assertIn("workspace_updated_at", entries[0])

    def test_upsert_merges_and_lookup_by_md5(self) -> None:
        upsert_workspace_state("entry-2", {"volume": 0.5}, target=self.history_path)
        merged = upsert_workspace_state("md5-2", {"speed": 0.85}, target=self.history_path)
        self.assertEqual(merged, {"volume": 0.5, "speed": 0.85})
        self.assertEqual(load_workspace_state("md5-2", target=self.history_path), {"volume": 0.5, "speed": 0.85})

    def test_unknown_entry_returns_none(self) -> None:
        self.assertIsNone(upsert_workspace_state("missing", {"volume": 0.5}, target=self.history_path))
        self.assertIsNone(load_workspace_state("missing", target=self.history_path))


if __name__ == "__main__":
    unittest.main()
