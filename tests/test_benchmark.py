from __future__ import annotations

import tempfile
import unittest
from pathlib import Path

import torch

from guitar_stem_split.audio_io import load_audio
from guitar_stem_split.benchmark import (
    envelope_correlation,
    quiet_retention_metrics,
    synthesize_dual_guitar_track,
)


class SyntheticTrackTests(unittest.TestCase):
    def test_synthesizer_is_deterministic(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            first_path = Path(temp_dir) / "first.wav"
            second_path = Path(temp_dir) / "second.wav"
            synthesize_dual_guitar_track(first_path, seconds=4.0, seed=7)
            synthesize_dual_guitar_track(second_path, seconds=4.0, seed=7)
            first, _ = load_audio(first_path, None)
            second, _ = load_audio(second_path, None)
            self.assertTrue(torch.allclose(first, second, atol=1e-6))

    def test_synthesizer_output_has_stereo_content(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            path = Path(temp_dir) / "track.wav"
            synthesize_dual_guitar_track(path, seconds=4.0, seed=7)
            audio, sample_rate = load_audio(path, None)
            self.assertEqual(audio.shape[0], 2)
            self.assertGreater(sample_rate, 0)
            self.assertGreater(float(audio.abs().max()), 0.1)
            self.assertGreater(float(audio.pow(2).mean()), 1e-5)


class MetricTests(unittest.TestCase):
    def test_envelope_correlation_self_is_one(self) -> None:
        signal = torch.randn(2, 44100 * 3)
        self.assertAlmostEqual(envelope_correlation(signal, signal), 1.0, places=2)

    def test_envelope_correlation_uncorrelated_noise_is_low(self) -> None:
        generator = torch.Generator().manual_seed(3)
        candidate = torch.randn(2, 44100 * 3, generator=generator)
        reference = torch.randn(2, 44100 * 3, generator=generator)
        self.assertLess(envelope_correlation(candidate, reference), 0.5)

    def test_quiet_retention_penalizes_dropped_quiet_frames(self) -> None:
        sample_rate = 44100
        mix = torch.randn(2, sample_rate * 6)
        mix[:, : sample_rate * 3] *= 0.05
        kept = mix.clone()
        dropped = mix.clone()
        dropped[:, : sample_rate * 3] *= 0.001

        kept_metrics = quiet_retention_metrics(kept, mix)
        dropped_metrics = quiet_retention_metrics(dropped, mix)
        self.assertGreater(kept_metrics["quiet_to_loud_db"], dropped_metrics["quiet_to_loud_db"])
        self.assertGreater(kept_metrics["quiet_energy_ratio"], dropped_metrics["quiet_energy_ratio"])


if __name__ == "__main__":
    unittest.main()
