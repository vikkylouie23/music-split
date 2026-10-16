from __future__ import annotations

import sys
import tempfile
import types
import unittest
from pathlib import Path
from unittest.mock import MagicMock, patch

from guitar_stem_split.import_url import download_audio_from_url, resolve_short_url


class ResolveShortUrlTests(unittest.TestCase):
    def test_non_short_links_pass_through(self) -> None:
        url = "https://www.bilibili.com/video/BV1xx411c7mD"
        self.assertEqual(resolve_short_url(url), url)

    def test_b23_short_link_resolves_via_redirect(self) -> None:
        with patch ("requests.get") as get:
            get.return_value.url = "https://www.bilibili.com/video/BV1xx411c7mD/?share_source=copy_web"
            resolved = resolve_short_url("https://b23.tv/abcdefg")
        self.assertEqual(resolved, "https://www.bilibili.com/video/BV1xx411c7mD/?share_source=copy_web")

    def test_short_link_resolution_falls_back_on_error(self) -> None:
        with patch ("requests.get", side_effect=RuntimeError("network down")):
            resolved = resolve_short_url("https://b23.tv/abcdefg")
        self.assertEqual(resolved, "https://b23.tv/abcdefg")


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

    def test_cookies_and_resolved_url_are_passed_to_ytdlp(self) -> None:
        fake_ytdlp = types.ModuleType("yt_dlp")
        captured: dict = {}

        class FakeYoutubeDL:
            def __init__(self, options: dict) -> None:
                captured["options"] = options

            def __enter__(self):
                return self

            def __exit__(self, *args) -> None:
                return None

            def extract_info(self, url: str, download: bool = True) -> dict:
                captured["url"] = url
                output_dir = Path(str(captured["options"]["outtmpl"])).parent
                (output_dir / "song.m4a").write_bytes(b"fake audio")
                return {"title": "song"}

        fake_ytdlp.YoutubeDL = FakeYoutubeDL

        with tempfile.TemporaryDirectory() as temp_dir:
            output_dir = Path(temp_dir) / "out"
            with patch.dict (sys.modules, {"yt_dlp": fake_ytdlp}), \
                 patch ("guitar_stem_split.import_url.resolve_short_url",
                        return_value="https://www.bilibili.com/video/BV1resolved"):
                download_audio_from_url (
                    "https://b23.tv/abcdefg",
                    output_dir,
                    convert=False,
                    cookies_from_browser="safari",
                )

        self.assertEqual(captured["url"], "https://www.bilibili.com/video/BV1resolved")
        self.assertEqual(captured["options"]["cookiesfrombrowser"], ("safari",))


if __name__ == "__main__":
    unittest.main()
