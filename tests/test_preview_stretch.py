from __future__ import annotations

import tempfile
import unittest
from pathlib import Path

import numpy as np
import soundfile as sf

from guitar_stem_split.preview_stretch import load_audio_for_stretch, stretch_audio


class PreviewStretchTests(unittest.TestCase):
    def test_load_audio_for_stretch_promotes_mono_to_channels_first(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            input_path = Path(temp_dir) / "mono.wav"
            samples = np.linspace(-0.25, 0.25, 512, dtype=np.float32)
            sf.write(input_path.as_posix(), samples, 22050, subtype="FLOAT")

            channels_first, sample_rate = load_audio_for_stretch(input_path)

            self.assertEqual(sample_rate, 22050)
            self.assertEqual(channels_first.shape, (1, 512))

    def test_stretch_audio_writes_a_longer_file_for_slower_rates(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            input_path = Path(temp_dir) / "stereo.wav"
            output_path = Path(temp_dir) / "stretched.wav"

            timeline = np.linspace(0.0, 0.1, 2205, endpoint=False)
            left = np.sin(2.0 * np.pi * 220.0 * timeline).astype(np.float32)
            right = np.sin(2.0 * np.pi * 330.0 * timeline).astype(np.float32)
            stereo = np.column_stack((left, right)).astype(np.float32)
            sf.write(input_path.as_posix(), stereo, 22050, subtype="FLOAT")

            stretch_audio(input_path, output_path, rate=0.5)

            stretched_audio, sample_rate = sf.read(output_path.as_posix(), always_2d=True, dtype="float32")
            self.assertEqual(sample_rate, 22050)
            self.assertEqual(stretched_audio.shape[1], 2)
            self.assertGreater(stretched_audio.shape[0], stereo.shape[0])


if __name__ == "__main__":
    unittest.main()
