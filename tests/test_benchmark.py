from __future__ import annotations

import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import torch

from guitar_stem_split.audio_io import load_audio, save_audio
from guitar_stem_split.config import AppConfig, RuntimeOptions
from guitar_stem_split.benchmark import (
    envelope_correlation,
    part_diagnostics,
    quiet_retention_metrics,
    run_benchmark,
    si_sdr_db,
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
            synthesize_dual_guitar_track(path, seconds=4.0, seed=7, reference_dir=path.parent)
            audio, sample_rate = load_audio(path, None)
            self.assertEqual(audio.shape[0], 2)
            self.assertGreater(sample_rate, 0)
            self.assertGreater(float(audio.abs().max()), 0.1)
            self.assertGreater(float(audio.pow(2).mean()), 1e-5)
            lead, _ = load_audio(path.parent / "track.wav.lead_guitar.wav")
            rhythm, _ = load_audio(path.parent / "track.wav.rhythm_guitar.wav")
            for source, other in ((lead, rhythm), (rhythm, lead)):
                scores = part_diagnostics(source, source, other, sample_rate)
                self.assertIsNotNone(scores["leakage_db"])


class MetricTests(unittest.TestCase):
    def test_quiet_power_is_in_decibels_and_silence_is_undefined(self) -> None:
        signal = torch.ones(2, 44100)
        signal[:, :22050] *= 0.1
        self.assertAlmostEqual(quiet_retention_metrics(signal, signal)["quiet_to_loud_db"], -20.0)
        self.assertIsNone(quiet_retention_metrics(signal * 0, signal * 0)["quiet_energy_ratio"])

    def test_swapped_parts_are_detected_even_when_sum_is_exact(self) -> None:
        lead = torch.zeros(2, 44100)
        rhythm = torch.zeros_like(lead)
        lead[0, :22050] = torch.sin(torch.arange(22050))
        rhythm[1, 22050:] = torch.cos(torch.arange(22050))
        self.assertTrue(torch.equal(lead + rhythm, rhythm + lead))
        self.assertGreater(si_sdr_db(lead * 0.2, lead), 100)
        self.assertLess(si_sdr_db(rhythm, lead), -100)
        self.assertIsNone(si_sdr_db(lead * 0, lead))
        swapped = part_diagnostics(rhythm, lead, rhythm, 44100)
        correct = part_diagnostics(lead, lead, rhythm, 44100)
        self.assertEqual(swapped["dropout_fraction"], 1.0)
        self.assertEqual(swapped["leakage_db"], 0.0)
        self.assertLess(correct["leakage_db"], -100)
        self.assertEqual(correct["attack_energy_delta_db"], 0.0)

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


class BenchmarkCacheTests(unittest.TestCase):
    def test_reuse_is_opt_in_and_verifies_inputs_models_options_and_outputs(self) -> None:
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            track = root / "song.wav"
            out = root / "results"
            marker = out / "song" / "_unrelated" / "keep"
            marker.parent.mkdir(parents=True)
            marker.touch()
            save_audio(track, torch.randn(2, 44100), 44100)
            config = AppConfig()
            config.model.mvsep_api_token = "do-not-export"
            config.model.demucs_cache_dir = root / "models"
            ckpt = root / "models" / "hub" / "checkpoints" / "fake.th"
            ckpt.parent.mkdir(parents=True)
            ckpt.write_bytes(b"one")
            runtime = RuntimeOptions(device="cpu")

            def benchmark(seconds=0.5, reuse=True):
                report = run_benchmark([track], out, config=config, runtime=runtime, reuse=reuse,
                                       max_seconds=seconds, strategies=("htdemucs",))
                return report["tracks"][track.name]

            with patch("guitar_stem_split.benchmark.run_pipeline") as run:
                run.side_effect = lambda path, *args, **kwargs: {"stems": {"guitar": str(path), "vocals": str(path)}}
                first = benchmark()
                self.assertFalse(first["cached"])
                self.assertTrue(benchmark()["cached"])
                self.assertEqual(run.call_count, 1)
                second = benchmark(reuse=False)
                self.assertNotEqual(first["mix_file"], second["mix_file"])
                (out / second["mix_file"]).write_bytes(b"broken")
                self.assertFalse(benchmark()["cached"])
                ckpt.write_bytes(b"two")
                self.assertFalse(benchmark()["cached"])
                runtime.one_click_preset = "balanced"
                self.assertFalse(benchmark()["cached"])
                self.assertFalse(benchmark(0.8)["cached"])
                save_audio(track, torch.randn(2, 44100), 44100)
                self.assertFalse(benchmark()["cached"])
            self.assertTrue(marker.exists())
            report_text = (out / "benchmark_results.json").read_text()
            self.assertNotIn("do-not-export", report_text)
            self.assertNotIn(str(root), report_text)


if __name__ == "__main__":
    unittest.main()
