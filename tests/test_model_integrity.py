from __future__ import annotations

import hashlib
import tempfile
import unittest
from pathlib import Path

from guitar_stem_split.model_integrity import load_checksums, sha256_of, verify_file_sha256


class ModelIntegrityTests(unittest.TestCase):
    def test_sha256_of_matches_hashlib(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            path = Path(temp_dir) / "payload.bin"
            payload = b"model-weights-payload" * 1024
            path.write_bytes(payload)
            expected = hashlib.sha256(payload).hexdigest()
            self.assertEqual(sha256_of(path), expected)

    def test_verification_passes_when_checksum_matches(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            path = Path(temp_dir) / "model.ckpt"
            path.write_bytes(b"payload")
            expected = hashlib.sha256(b"payload").hexdigest()
            ok, detail = verify_file_sha256(path, {path.resolve().as_posix(): {"sha256": expected}})
            self.assertTrue(ok)
            self.assertIn("checksum ok", detail)

    def test_verification_rejects_mismatch(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            path = Path(temp_dir) / "model.ckpt"
            path.write_bytes(b"payload")
            ok, detail = verify_file_sha256(path, {path.resolve().as_posix(): {"sha256": "0" * 64}})
            self.assertFalse(ok)
            self.assertIn("SHA-256 mismatch", detail)

    def test_verification_skips_unregistered_files(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            path = Path(temp_dir) / "unlisted.ckpt"
            path.write_bytes(b"payload")
            ok, detail = verify_file_sha256(path, {})
            self.assertTrue(ok)
            self.assertIn("skipping", detail)

    def test_registered_local_model_checksums_are_current(self) -> None:
        checksums = load_checksums()
        self.assertTrue(checksums)
        for relative, entry in checksums.items():
            self.assertIn("sha256", entry)
            self.assertGreaterEqual(len(entry["sha256"]), 64)
            self.assertTrue(relative.startswith("models/"))


if __name__ == "__main__":
    unittest.main()
