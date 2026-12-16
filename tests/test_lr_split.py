from __future__ import annotations

import tempfile
import unittest
from pathlib import Path

import torch

from guitar_stem_split.audio_io import load_audio, save_audio
from guitar_stem_split.lr_split import detect_dual_guitar, split_guitar_lr


class LrSplitTests(unittest.TestCase):
    def setUp(self) -> None:
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.temp_dir = Path(directory.name)

    def _write_stereo(self, path: Path, left: torch.Tensor, right: torch.Tensor) -> None:
        save_audio(path, torch.stack([left, right]), 44100, 192)

    def test_dual_panned_stem_is_detected_and_split(self) -> None:
        sample_rate = 44100
        timeline = torch.arange(sample_rate, dtype=torch.float32) / sample_rate
        left = 0.2 * torch.sin(2 * torch.pi * 220 * timeline)
        right = 0.2 * torch.sin(2 * torch.pi * 330 * timeline)
        guitar_file = self.temp_dir / "song_guitar.wav"
        self._write_stereo(guitar_file, left, right)

        detected, width, reason = detect_dual_guitar(guitar_file)
        self.assertTrue(detected)
        self.assertIn("dual", reason)

        result = split_guitar_lr(guitar_file, self.temp_dir / "out")
        self.assertTrue(result.produced)
        left_audio, _ = load_audio(result.files["left"], None)
        right_audio, _ = load_audio(result.files["right"], None)
        self.assertEqual(float(left_audio[1].abs().max()), 0.0)
        self.assertEqual(float(right_audio[0].abs().max()), 0.0)
        self.assertEqual(width, result.stereo_width)
        self.assertTrue(torch.allclose(left_audio + right_audio, torch.stack([left, right])))
        metadata = (self.temp_dir / "out" / "song_guitar.lr-split.json").read_text()
        self.assertNotIn(str(self.temp_dir), metadata)

    def test_existing_right_channel_prevents_partial_export(self) -> None:
        timeline = torch.arange(44100, dtype=torch.float32) / 44100
        source = self.temp_dir / "song_guitar.wav"
        self._write_stereo(source, torch.sin(440 * torch.pi * timeline), torch.sin(660 * torch.pi * timeline))
        previous = self.temp_dir / "song_guitar.right.wav"
        previous.write_bytes(b"keep")
        with self.assertRaises(FileExistsError):
            split_guitar_lr(source, self.temp_dir)
        self.assertEqual(previous.read_bytes(), b"keep")
        self.assertFalse((self.temp_dir / "song_guitar.left.wav").exists())

    def test_mono_or_centered_stem_is_rejected(self) -> None:
        timeline = torch.arange(22050, dtype=torch.float32) / 44100
        mono = 0.2 * torch.sin(2 * torch.pi * 220 * timeline)
        guitar_file = self.temp_dir / "song_guitar.wav"
        self._write_stereo(guitar_file, mono, mono)

        detected, width, _ = detect_dual_guitar(guitar_file)
        self.assertFalse(detected)
        self.assertLess(width, 0.55)

        result = split_guitar_lr(guitar_file, self.temp_dir / "out")
        self.assertFalse(result.produced)
        self.assertEqual(result.files, {})


if __name__ == "__main__":
    unittest.main()
