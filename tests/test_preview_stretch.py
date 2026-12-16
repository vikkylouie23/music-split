from __future__ import annotations

import subprocess
import tempfile
import unittest
from pathlib import Path

import numpy as np
import soundfile as sf

from guitar_stem_split.preview_stretch import load_audio_for_stretch, stretch_audio
from guitar_stem_split.audio_io import load_audio, read_samples


class PreviewStretchTests(unittest.TestCase):
    @unittest.skipUnless(Path("/usr/bin/afconvert").is_file(), "Requires macOS AudioToolbox")
    def test_real_aac_m4a_decodes_for_preview_and_separation(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            source = Path(temp_dir) / "tone.wav"
            encoded = Path(temp_dir) / "试听 220.m4a"
            sf.write(source, 0.2 * np.sin(220 * 2 * np.pi * np.arange(44100) / 44100), 44100)
            subprocess.run(["/usr/bin/afconvert", "-f", "m4af", "-d", "aac", source, encoded], check=True)
            preview, sr = load_audio_for_stretch(encoded)
            decoded, _ = load_audio(encoded)
            self.assertEqual(sr, 44100)
            self.assertEqual(decoded.shape, (2, preview.shape[1]))
            self.assertGreater(float(decoded.abs().max()), 0.1)
            np.testing.assert_allclose(decoded[0].numpy(), preview[0], atol=1e-5)
            limited, _ = read_samples(encoded, max_seconds=0.25)
            self.assertEqual(len(limited), 11025)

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

    def test_stretch_audio_pitch_shift_moves_sine_frequency(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            sample_rate = 22050
            seconds = 1.5
            timeline = np.arange(int(sample_rate * seconds), dtype=np.float32) / sample_rate
            tone = (0.35 * np.sin(2.0 * np.pi * 220.0 * timeline)).astype(np.float32)
            input_path = root / "tone.wav"
            output_path = root / "tone_shifted.wav"
            sf.write(input_path.as_posix(), tone, sample_rate, subtype="FLOAT")

            stretch_audio(input_path, output_path, rate=1.0, semitones=12)

            shifted, sr = sf.read(output_path.as_posix(), always_2d=True, dtype="float32")
            self.assertEqual(sr, sample_rate)
            crossings = int(np.count_nonzero(np.diff(np.signbit(shifted[:, 0]))) / 2)
            estimated_hz = crossings / seconds
            self.assertGreater(estimated_hz, 300.0)
            self.assertLess(estimated_hz, 580.0)


if __name__ == "__main__":
    unittest.main()
