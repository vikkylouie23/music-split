from __future__ import annotations

import hashlib
import tempfile
import unittest
from pathlib import Path

from guitar_stem_split.history import compute_file_md5, summarize_manifest_exports


class ComputeFileMd5Tests(unittest.TestCase):
    def test_returns_expected_md5(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            path = Path(temp_dir) / "input.bin"
            payload = b"guitar-stem-split-history-md5"
            path.write_bytes(payload)

            self.assertEqual(compute_file_md5(path), hashlib.md5(payload).hexdigest())


class SummarizeManifestExportsTests(unittest.TestCase):
    def test_builds_export_records_and_counts(self) -> None:
        manifest = {
            "stems": {
                "bass": "/tmp/bass.wav",
                "vocals": "/tmp/vocals.wav",
            },
            "guitar_detail": {
                "lead_guitar": "/tmp/lead.wav",
            },
            "guitar_split": {
                "hash": "mvsep-job-1234",
            },
        }

        summary = summarize_manifest_exports(manifest)

        self.assertEqual(summary["export_count"], 3)
        self.assertEqual(summary["stem_count"], 2)
        self.assertEqual(summary["guitar_detail_count"], 1)
        self.assertEqual(summary["guitar_split_hash"], "mvsep-job-1234")
        self.assertEqual(
            summary["export_records"],
            [
                {"category": "stem", "name": "bass", "path": "/tmp/bass.wav"},
                {"category": "stem", "name": "vocals", "path": "/tmp/vocals.wav"},
                {"category": "guitar_detail", "name": "lead_guitar", "path": "/tmp/lead.wav"},
            ],
        )


if __name__ == "__main__":
    unittest.main()
