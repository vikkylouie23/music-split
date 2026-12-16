from __future__ import annotations

import sys
import tempfile
import types
import unittest
from pathlib import Path
from unittest.mock import MagicMock, patch

from guitar_stem_split.import_url import download_audio_from_url, expand_url, resolve_short_url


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


class ExpandUrlTests(unittest.TestCase):
    def _fake_module(self, info: dict) -> tuple[types.ModuleType, dict]:
        captured: dict = {}
        module = types.ModuleType("yt_dlp")

        class FakeYoutubeDL:
            def __init__(self, options: dict) -> None:
                captured["options"] = options

            def __enter__(self):
                return self

            def __exit__(self, *args) -> None:
                return None

            def extract_info(self, url: str, download: bool = False) -> dict:
                captured["url"] = url
                return info

        module.YoutubeDL = FakeYoutubeDL
        return module, captured

    def test_playlist_entries_are_expanded(self) -> None:
        module, captured = self._fake_module (
            {
                "_type": "playlist",
                "entries": [
                    {"id": "a", "title": "One", "url": "https://www.youtube.com/watch?v=a", "uploader": "X"},
                    {"id": "b", "url": "https://www.youtube.com/watch?v=b"},
                    {"broken": True},
                ],
            }
        )

        with patch.dict (sys.modules, {"yt_dlp": module}):
            payload = expand_url ("https://www.youtube.com/playlist?list=abc", limit=10)

        self.assertTrue (payload["is_playlist"])
        self.assertEqual (captured["options"]["playlistend"], 10)
        self.assertEqual ([e["url"] for e in payload["entries"]], [
            "https://www.youtube.com/watch?v=a",
            "https://www.youtube.com/watch?v=b",
        ])

    def test_single_video_is_not_a_playlist(self) -> None:
        module, _ = self._fake_module (
            {"id": "solo", "title": "Solo", "webpage_url": "https://www.youtube.com/watch?v=solo"}
        )
        with patch.dict (sys.modules, {"yt_dlp": module}):
            payload = expand_url ("https://www.youtube.com/watch?v=solo")
        self.assertFalse (payload["is_playlist"])
        self.assertEqual (payload["entries"][0]["url"], "https://www.youtube.com/watch?v=solo")

    def test_cookies_are_passed_when_provided(self) -> None:
        module, captured = self._fake_module ({"id": "x", "webpage_url": "https://example.com/x"})
        with patch.dict (sys.modules, {"yt_dlp": module}):
            expand_url ("https://example.com/x", cookies_from_browser="chrome:Profile 1")
        self.assertEqual (captured["options"]["cookiesfrombrowser"], ("chrome", "Profile 1"))


class ImportUrlTests(unittest.TestCase):
    def test_download_matches_reported_file_and_never_overwrites_existing_audio(self) -> None:
        fake = MagicMock()

        def extract(url, download):
            options = fake.YoutubeDL.call_args.args[0]
            folder = Path(options["outtmpl"]).parent
            selected = folder / "Song [A].mp3"
            selected.write_bytes(b"A")
            (folder / "wrong.mp3").write_bytes(b"wrong")
            options["post_hooks"][0](str(selected))
            return {"title": "Song", "id": "A"}

        fake.YoutubeDL.return_value.__enter__.return_value.extract_info.side_effect = extract
        with tempfile.TemporaryDirectory() as output, patch.dict(sys.modules, {"yt_dlp": fake}), \
                patch("guitar_stem_split.import_url.shutil.which", return_value="/usr/bin/ffmpeg"):
            folder = Path(output)
            prior = folder / "Song [A].mp3"
            prior.write_bytes(b"original")
            (folder / "Other [B].mp3").write_bytes(b"B")
            imported = download_audio_from_url("https://example.com/A", folder)
            self.assertEqual(imported.read_bytes(), b"A")
            self.assertEqual(prior.read_bytes(), b"original")
            self.assertEqual(len(list(folder.iterdir())), 3)

    def test_ambiguous_download_does_not_choose_by_mtime(self) -> None:
        fake = MagicMock()

        def extract(url, download):
            directory = Path(fake.YoutubeDL.call_args.args[0]["outtmpl"]).parent
            for name in ("first", "second"):
                (directory / f"{name}.wav").write_bytes(b"x")
            return {}

        fake.YoutubeDL.return_value.__enter__.return_value.extract_info.side_effect = extract
        with tempfile.TemporaryDirectory() as output, patch.dict(sys.modules, {"yt_dlp": fake}), \
                patch("guitar_stem_split.import_url.shutil.which", return_value="/usr/bin/ffmpeg"):
            with self.assertRaisesRegex(RuntimeError, "identifiable"):
                download_audio_from_url("https://example.com/A", Path(output), audio_format="wav")
            self.assertEqual(list(Path(output).iterdir()), [])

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
