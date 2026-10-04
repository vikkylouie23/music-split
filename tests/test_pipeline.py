from __future__ import annotations

import unittest
from pathlib import Path

from guitar_stem_split.config import RuntimeOptions
from guitar_stem_split.pipeline import resolve_local_guitar_source


class ResolveLocalGuitarSourceTests(unittest.TestCase):
    def test_prefers_lossless_processing_stem_when_available(self) -> None:
        runtime = RuntimeOptions(process_mode="full", guitar_splitter="local")
        exported_path = Path("/tmp/guitar.mp3")
        processing_path = Path("/tmp/guitar.wav")

        resolved = resolve_local_guitar_source(
            Path("/tmp/input.mp3"),
            {"guitar": exported_path},
            runtime,
            {"guitar": processing_path},
        )

        self.assertEqual(resolved, processing_path)

    def test_returns_stem_when_available(self) -> None:
        runtime = RuntimeOptions(process_mode="full", guitar_splitter="local")
        stem_path = Path("/tmp/guitar.wav")

        resolved = resolve_local_guitar_source(Path("/tmp/input.mp3"), {"guitar": stem_path}, runtime)

        self.assertEqual(resolved, stem_path)

    def test_guitar_only_falls_back_to_input_file(self) -> None:
        runtime = RuntimeOptions(process_mode="guitar-only", guitar_splitter="auto")
        input_file = Path("/tmp/input.mp3")

        resolved = resolve_local_guitar_source(input_file, {}, runtime)

        self.assertEqual(resolved, input_file)

    def test_non_guitar_only_requires_guitar_stem(self) -> None:
        runtime = RuntimeOptions(process_mode="full", guitar_splitter="auto")

        with self.assertRaisesRegex(RuntimeError, "requires a guitar stem"):
            resolve_local_guitar_source(Path("/tmp/input.mp3"), {}, runtime)


if __name__ == "__main__":
    unittest.main()
