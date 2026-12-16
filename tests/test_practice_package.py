from __future__ import annotations

import json
import tempfile
import unittest
from pathlib import Path

import torch

from guitar_stem_split.audio_io import load_audio, save_audio
from guitar_stem_split.practice_package import build_practice_package


class PracticePackageTests(unittest.TestCase):
    def setUp(self) -> None:
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.temp_dir = Path(directory.name)
        sample_rate = 44100
        duration = sample_rate // 2
        timeline = torch.arange(duration, dtype=torch.float32) / sample_rate
        stems = {
            "drums": 0.10 * torch.sin(2 * torch.pi * 90 * timeline),
            "vocals": 0.12 * torch.sin(2 * torch.pi * 300 * timeline),
            "guitar": 0.20 * torch.sin(2 * torch.pi * 220 * timeline),
            "bass": 0.10 * torch.sin(2 * torch.pi * 80 * timeline),
        }
        self.stem_files = {}
        for name, mono in stems.items():
            path = self.temp_dir / f"song_{name}.wav"
            save_audio(path, torch.stack([mono, mono]), sample_rate, 192)
            self.stem_files[name] = path
        self.input_file = self.temp_dir / "song.mp3"
        save_audio(self.input_file, torch.randn(2, duration) * 0.1, sample_rate, 192)
        self.manifest = {
            "input_file": self.input_file.as_posix(),
            "output_dir": self.temp_dir.as_posix(),
            "stems": {name: path.as_posix() for name, path in self.stem_files.items()},
            "guitar_detail": {},
        }
        (self.temp_dir / "manifest.json").write_text(json.dumps(self.manifest), encoding="utf-8")

    def test_builds_package_with_player_and_backing(self) -> None:
        package = build_practice_package(
            self.temp_dir / "manifest.json",
            output_format="wav",
            include_original=True,
        )
        package_dir = self.temp_dir / f"{self.input_file.stem}.guitar.practice-package"
        self.assertTrue(package_dir.is_dir())
        self.assertTrue((package_dir / "player.html").exists())
        self.assertTrue((package_dir / "package.json").exists())
        self.assertIn("guitar", package["files"])
        self.assertIn("backing", package["files"])
        self.assertIn("original", package["files"])

        player_html = (package_dir / "player.html").read_text(encoding="utf-8")
        self.assertIn("song.guitar.wav", player_html)
        self.assertIn("song.backing.wav", player_html)
        self.assertIn("markA", player_html)

        backing, _ = load_audio(package_dir / "song.backing.wav", 44100)
        drums, _ = load_audio(self.stem_files["drums"], 44100)
        vocals, _ = load_audio(self.stem_files["vocals"], 44100)
        bass, _ = load_audio(self.stem_files["bass"], 44100)
        expected = drums + vocals + bass
        self.assertTrue(torch.allclose(backing, expected, atol=1e-3))

    def test_missing_target_stem_raises(self) -> None:
        manifest = dict(self.manifest)
        manifest["stems"] = {"vocals": self.stem_files["vocals"].as_posix()}
        (self.temp_dir / "manifest.json").write_text(json.dumps(manifest), encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "guitar"):
            build_practice_package(self.temp_dir / "manifest.json")

    def test_single_default_track_escaped_title_and_no_private_paths(self) -> None:
        manifest = self.temp_dir / "manifest.json"
        self.manifest["input_file"] = str(self.temp_dir / "试听 <script> #&.mp3")
        manifest.write_text(json.dumps(self.manifest))
        output = self.temp_dir / "share"
        build_practice_package(manifest, target="vocals", output_dir=output, include_original=False)
        html = (output / "player.html").read_text()
        self.assertNotIn("试听 <script>", html)
        self.assertIn("试听 &lt;script&gt; #&amp;", html)
        self.assertIn("%23%26.vocals.mp3", html)
        self.assertNotIn(str(self.temp_dir), (output / "package.json").read_text())
        tracks = json.loads(html.split("const TRACKS = ")[1].split(";")[0])
        self.assertEqual([t["name"] for t in tracks if t["defaultOn"]], ["vocals"])

    def test_package_for_guitar_only_manifest(self) -> None:
        manifest = self.temp_dir / "manifest.json"
        self.manifest["stems"] = {}
        self.manifest["guitar_detail"] = {"lead_guitar": str(self.stem_files["guitar"]),
                                          "rhythm_guitar": str(self.stem_files["bass"])}
        manifest.write_text(json.dumps(self.manifest))
        package = build_practice_package(manifest, include_original=False)
        self.assertEqual(set(package["files"]), {"lead_guitar", "rhythm_guitar"})

    def test_rejects_nonempty_destination_even_with_no_original(self) -> None:
        output = self.temp_dir / "share"
        output.mkdir()
        original = output / "song.original.mp3"
        original.write_bytes(b"private")
        with self.assertRaises(FileExistsError):
            build_practice_package(self.temp_dir / "manifest.json", output_dir=output, include_original=False)
        self.assertEqual(list(output.iterdir()), [original])
        self.assertEqual(original.read_bytes(), b"private")

    def test_includes_lead_rhythm_when_present(self) -> None:
        lead = self.temp_dir / "song_lead_guitar.wav"
        rhythm = self.temp_dir / "song_rhythm_guitar.wav"
        mono = torch.zeros(22050)
        save_audio(lead, torch.stack([mono, mono]), 44100, 192)
        save_audio(rhythm, torch.stack([mono, mono]), 44100, 192)
        manifest = dict(self.manifest)
        manifest["guitar_detail"] = {"lead_guitar": lead.as_posix(), "rhythm_guitar": rhythm.as_posix()}
        (self.temp_dir / "manifest.json").write_text(json.dumps(manifest), encoding="utf-8")

        package = build_practice_package(self.temp_dir / "manifest.json", output_format="wav")
        self.assertIn("lead_guitar", package["files"])
        self.assertIn("rhythm_guitar", package["files"])


if __name__ == "__main__":
    unittest.main()
