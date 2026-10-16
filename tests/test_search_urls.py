from __future__ import annotations

import sys
import types
import unittest
from unittest.mock import patch

from guitar_stem_split.search_urls import search_tracks


def _fake_ytdlp_module(search_entries: list[dict], resolve_map: dict[str, dict] | None = None) -> tuple[types.ModuleType, dict]:
    captured: dict = {}
    module = types.ModuleType("yt_dlp")

    class FakeYoutubeDL:
        def __init__(self, options: dict) -> None:
            captured["options"] = options

        def __enter__(self):
            return self

        def __exit__(self, *args) -> None:
            return None

        def extract_info(self, target: str, download: bool = False, process: bool = True) -> dict:
            captured.setdefault("targets", []).append(target)
            if target.startswith(("ytsearch", "bilisearch")):
                return {"entries": search_entries}
            if process is False and resolve_map and target in resolve_map:
                return resolve_map[target]
            return {}

    module.YoutubeDL = FakeYoutubeDL
    return module, captured


class SearchTracksTests(unittest.TestCase):
    def test_youtube_search_parses_flat_entries(self) -> None:
        module, captured = _fake_ytdlp_module (
            [
                {
                    "id": "abc123",
                    "title": "Song A",
                    "url": "https://www.youtube.com/watch?v=abc123",
                    "uploader": "Channel A",
                    "duration": 210,
                },
                {"id": "def456", "title": "Song B"},  # url missing -> build from id
            ]
        )

        with patch.dict (sys.modules, {"yt_dlp": module}):
            results = search_tracks ("query", source="youtube", limit=5)

        self.assertEqual (captured["targets"][0], "ytsearch5:query")
        self.assertEqual (len(results), 2)
        self.assertEqual (results[0]["url"], "https://www.youtube.com/watch?v=abc123")
        self.assertEqual (results[0]["duration_seconds"], 210.0)
        self.assertEqual (results[1]["url"], "https://www.youtube.com/watch?v=def456")

    def test_bilibili_search_resolves_titles_and_upgrades_https(self) -> None:
        entries = [
            {"id": "1106418423", "url": "http://www.bilibili.com/video/av1106418423"},
        ]
        resolve_map = {
            "http://www.bilibili.com/video/av1106418423": {
                "title": "某歌曲吉他翻弹",
                "uploader": "UP主",
            }
        }
        module, captured = _fake_ytdlp_module (entries, resolve_map)

        with patch.dict (sys.modules, {"yt_dlp": module}):
            results = search_tracks ("加州旅馆", source="bilibili", limit=3)

        self.assertEqual (captured["targets"][0], "bilisearch3:加州旅馆")
        self.assertIn ("http_headers", captured["options"])
        self.assertEqual (captured["options"]["http_headers"]["Referer"], "https://www.bilibili.com/")
        self.assertEqual (results[0]["title"], "某歌曲吉他翻弹")
        self.assertEqual (results[0]["url"], "https://www.bilibili.com/video/av1106418423")
        self.assertEqual (results[0]["uploader"], "UP主")

    def test_empty_query_returns_no_results(self) -> None:
        module, _ = _fake_ytdlp_module ([])
        with patch.dict (sys.modules, {"yt_dlp": module}):
            self.assertEqual (search_tracks ("   "), [])

    def test_unknown_source_raises(self) -> None:
        module, _ = _fake_ytdlp_module ([])
        with patch.dict (sys.modules, {"yt_dlp": module}):
            with self.assertRaisesRegex (ValueError, "Unsupported search source"):
                search_tracks ("query", source="soundcloud")

    def test_missing_ytdlp_raises(self) -> None:
        with patch.dict (sys.modules, {"yt_dlp": None}):
            with self.assertRaisesRegex (RuntimeError, "yt-dlp"):
                search_tracks ("query")


if __name__ == "__main__":
    unittest.main()
