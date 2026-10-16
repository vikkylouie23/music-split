from __future__ import annotations

import tempfile
import unittest
from pathlib import Path
from unittest.mock import MagicMock, patch

from guitar_stem_split.cli import build_parser
from guitar_stem_split.config import AppConfig, RuntimeOptions
from guitar_stem_split.models.stem_separator import StemSeparationResult
from guitar_stem_split.pipeline import replace_guitar_stem_with_becruily
from guitar_stem_split.status import StatusReporter


class GuitarStemModelCliTests(unittest.TestCase):
    def test_flag_defaults_to_demucs(self) -> None:
        args = build_parser().parse_args(
            ["separate", "--input", "/tmp/a.mp3", "--output", "/tmp/out"]
        )
        self.assertEqual(args.guitar_stem_model, "demucs")

    def test_flag_accepts_becruily(self) -> None:
        args = build_parser().parse_args(
            [
                "separate",
                "--input",
                "/tmp/a.mp3",
                "--output",
                "/tmp/out",
                "--guitar-stem-model",
                "becruily",
            ]
        )
        self.assertEqual(args.guitar_stem_model, "becruily")


class ReplaceGuitarStemWithBecruilyTests(unittest.TestCase):
    def test_replaces_guitar_stem_entries(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            stems_dir = root / "stems"
            stems_dir.mkdir()
            input_file = root / "song.mp3"
            input_file.write_bytes(b"x")
            stems = {"guitar": stems_dir / "song_guitar.wav", "vocals": stems_dir / "song_vocals.wav"}
            processing = dict(stems)

            fake_result = StemSeparationResult(
                exported_files={"guitar": stems_dir / "_becruily_guitar" / "song_guitar.wav"},
                processing_files={"guitar": stems_dir / "_becruily_guitar" / "song_guitar.wav"},
            )
            fake_stage = MagicMock()
            fake_stage.separate.return_value = fake_result

            with patch(
                "guitar_stem_split.pipeline.create_becruily_guitar_stage",
                return_value=fake_stage,
            ):
                detail = replace_guitar_stem_with_becruily(
                    input_file,
                    stems_dir,
                    stems,
                    processing,
                    config=AppConfig(),
                    runtime=RuntimeOptions(process_mode="full"),
                    reporter=StatusReporter(None),
                )

            self.assertEqual(set(detail), {"guitar"})
            self.assertEqual(stems["guitar"], fake_result.exported_files["guitar"])
            self.assertNotEqual(stems["guitar"], stems_dir / "song_guitar.wav")
            self.assertEqual(stems["vocals"], stems_dir / "song_vocals.wav")
            self.assertEqual(fake_stage.separate.call_args.args[1], stems_dir / "_becruily_guitar")

    def test_no_op_when_guitar_stem_missing(self) -> None:
        stems = {"vocals": Path("/tmp/song_vocals.wav")}
        detail = replace_guitar_stem_with_becruily(
            Path("/tmp/song.mp3"),
            Path("/tmp/stems"),
            stems,
            dict(stems),
            config=AppConfig(),
            runtime=RuntimeOptions(process_mode="full"),
            reporter=StatusReporter(None),
        )
        self.assertEqual(detail, {})

    def test_no_op_in_guitar_only_mode(self) -> None:
        stems = {"guitar": Path("/tmp/song_guitar.wav")}
        detail = replace_guitar_stem_with_becruily(
            Path("/tmp/song.mp3"),
            Path("/tmp/stems"),
            stems,
            dict(stems),
            config=AppConfig(),
            runtime=RuntimeOptions(process_mode="guitar-only"),
            reporter=StatusReporter(None),
        )
        self.assertEqual(detail, {})


if __name__ == "__main__":
    unittest.main()
