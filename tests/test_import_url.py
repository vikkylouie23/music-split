from __future__ import annotations

import sys
import tempfile
import types
import unittest
from pathlib import Path
from unittest.mock import MagicMock, patch

from guitar_stem_split.import_url import download_audio_from_url


class ImportUrlTests(unittest.TestCase):
    def test_download_returns_postprocessed_file(self) -> None:
        fake_ytdlp = types.ModuleType("yt_dlp")

        class FakeYoutubeDL:
            def __init__(self, options: dict) -> None:
                self.options = options

            def __enter__(self):
                return self

            def __exit__(self, *args) -> None:
                return None

            def extract_info(self, url: str, download: bool = True) -> dict:
                output_dir = Path(str(self.options["outtmpl"])).parent
                (output_dir / "song.mp3").write_bytes(b"fake audio")
                return {"title": "song", "id": "abc"}

        fake_ytdlp.YoutubeDL = FakeYoutubeDL

        with tempfile.TemporaryDirectory() as temp_dir:
            output_dir = Path(temp_dir) / "out"
            with patch.dict (sys.modules, {"yt_dlp": fake_ytdlp}), \
                 patch ("guitar_stem_split.import_url.shutil.which", return_value="/opt/homebrew/bin/ffmpeg"):
                result = download_audio_from_url ("https://example.com/watch?v=abc", output_dir)
            self.assertEqual(result, output_dir / "song.mp3")

    def test_missing_ffmpeg_raises_actionable_error(self) -> None:
        fake_ytdlp = types.ModuleType("yt_dlp")
        fake_ytdlp.YoutubeDL = MagicMock()

        with tempfile.TemporaryDirectory() as temp_dir:
            with patch.dict (sys.modules, {"yt_dlp": fake_ytdlp}), \
                 patch ("guitar_stem_split.import_url.shutil.which", return_value=None):
                with self.assertRaisesRegex (RuntimeError, "ffmpeg"):
                    download_audio_from_url ("https://example.com/watch?v=abc", Path(temp_dir) / "out")

    def test_keep_original_skips_conversion(self) -> None:
        fake_ytdlp = types.ModuleType("yt_dlp")

        class FakeYoutubeDL:
            def __init__(self, options: dict) -> None:
                self.options = options

            def __enter__(self):
                return self

            def __exit__(self, *args) -> None:
                return None

            def extract_info(self, url: str, download: bool = True) -> dict:
                if "postprocessors" in self.options:
                    raise AssertionError ("keep-original must not add postprocessors")
                output_dir = Path(str(self.options["outtmpl"])).parent
                (output_dir / "song.m4a").write_bytes(b"fake audio")
                return {"title": "song"}

        fake_ytdlp.YoutubeDL = FakeYoutubeDL

        with tempfile.TemporaryDirectory() as temp_dir:
            output_dir = Path(temp_dir) / "out"
            with patch.dict (sys.modules, {"yt_dlp": fake_ytdlp}):
                result = download_audio_from_url ("https://example.com/watch?v=abc", output_dir, convert=False)
            self.assertEqual(result, output_dir / "song.m4a")

    def test_missing_ytdlp_raises_clear_error(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            with patch.dict (sys.modules, {"yt_dlp": None}):
                with self.assertRaisesRegex (RuntimeError, "yt-dlp"):
                    download_audio_from_url ("https://example.com/watch?v=abc", Path(temp_dir))


if __name__ == "__main__":
    unittest.main()
