from __future__ import annotations

import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from guitar_stem_split.config import AppConfig, RuntimeOptions
from guitar_stem_split.models.bs_roformer_stage import BSRoformerStage
from guitar_stem_split.models.demucs_stage import DemucsStage
from guitar_stem_split.models.stem_separator import create_stem_separator, requires_lossless_processing_stems
from guitar_stem_split.status import StatusReporter


class StemSeparatorFactoryTests(unittest.TestCase):
    def test_create_stem_separator_returns_demucs_backend(self) -> None:
        separator = create_stem_separator(AppConfig(), RuntimeOptions(), StatusReporter(None))

        self.assertIsInstance(separator, DemucsStage)

    def test_unknown_backend_raises_clear_error(self) -> None:
        config = AppConfig()
        config.model.stem_separator_backend = "unknown"

        with self.assertRaisesRegex(ValueError, "Unsupported stem separator backend"):
            create_stem_separator(config, RuntimeOptions(), StatusReporter(None))

    def test_create_stem_separator_returns_bs_roformer_backend(self) -> None:
        config = AppConfig()
        config.model.stem_separator_backend = "bs-roformer"

        separator = create_stem_separator(config, RuntimeOptions(), StatusReporter(None))

        self.assertIsInstance(separator, BSRoformerStage)


class LosslessProcessingStemTests(unittest.TestCase):
    def test_mp3_local_full_split_uses_lossless_processing_stems(self) -> None:
        runtime = RuntimeOptions(process_mode="full", guitar_splitter="local", output_format="mp3")

        self.assertTrue(requires_lossless_processing_stems(runtime))

    def test_flac_exports_are_already_lossless(self) -> None:
        runtime = RuntimeOptions(process_mode="full", guitar_splitter="local", output_format="flac")

        self.assertFalse(requires_lossless_processing_stems(runtime))

    def test_stems_only_does_not_need_processing_stems(self) -> None:
        runtime = RuntimeOptions(process_mode="stems-only", guitar_splitter="local", output_format="mp3")

        self.assertFalse(requires_lossless_processing_stems(runtime))


class BSRoformerStageTests(unittest.TestCase):
    def test_missing_checkpoint_raises_clear_error(self) -> None:
        config = AppConfig()
        config.model.stem_separator_backend = "bs-roformer"
        config.model.bs_roformer_checkpoint = Path("/tmp/missing-bs-roformer.ckpt")

        separator = BSRoformerStage(config, RuntimeOptions(), StatusReporter(None))

        with self.assertRaisesRegex(FileNotFoundError, "BS-RoFormer backend selected but no checkpoint was found"):
            separator.separate(Path("/tmp/input.wav"), Path("/tmp/output"))

    def test_missing_config_raises_clear_error(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            checkpoint = Path(temp_dir) / "bs_roformer.ckpt"
            checkpoint.write_text("placeholder", encoding="utf-8")
            config = AppConfig()
            config.model.stem_separator_backend = "bs-roformer"
            config.model.bs_roformer_checkpoint = checkpoint
            config.model.bs_roformer_config_path = Path(temp_dir) / "missing.yaml"

            separator = BSRoformerStage(config, RuntimeOptions(), StatusReporter(None))

            with self.assertRaisesRegex(FileNotFoundError, "no config file was found"):
                separator.separate(Path("/tmp/input.wav"), Path(temp_dir) / "output")

    def test_build_command_matches_official_inference_contract(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            repo_dir = root / "Music-Source-Separation-Training"
            repo_dir.mkdir(parents=True, exist_ok=True)
            (repo_dir / "inference.py").write_text("# placeholder", encoding="utf-8")
            config_path = root / "bs_roformer.yaml"
            config_path.write_text("training:\n  instruments: [guitar]\n", encoding="utf-8")
            checkpoint = root / "bs_roformer.ckpt"
            checkpoint.write_text("placeholder", encoding="utf-8")

            config = AppConfig()
            config.model.bs_roformer_repo_dir = repo_dir
            config.model.bs_roformer_config_path = config_path
            config.model.bs_roformer_checkpoint = checkpoint
            config.model.bs_roformer_use_tta = True
            runtime = RuntimeOptions(device="cpu")
            separator = BSRoformerStage(config, runtime, StatusReporter(None))

            command = separator._build_command(
                input_dir=root / "input",
                store_dir=root / "output",
                checkpoint=checkpoint,
                config_path=config_path,
            )

            self.assertIn("--model_type", command)
            self.assertIn("bs_roformer", command)
            self.assertIn("--config_path", command)
            self.assertIn(config_path.as_posix(), command)
            self.assertIn("--start_check_point", command)
            self.assertIn(checkpoint.as_posix(), command)
            self.assertIn("--input_folder", command)
            self.assertIn("--store_dir", command)
            self.assertIn("--filename_template", command)
            self.assertIn("{instr}", command)
            self.assertIn("--force_cpu", command)
            self.assertIn("--use_tta", command)

    @patch("torch.backends.mps.is_available", return_value=True)
    @patch("torch.cuda.is_available", return_value=False)
    def test_build_command_falls_back_to_cpu_for_auto_mps(self, _mock_cuda, _mock_mps) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            repo_dir = root / "Music-Source-Separation-Training"
            repo_dir.mkdir(parents=True, exist_ok=True)
            (repo_dir / "inference.py").write_text("# placeholder", encoding="utf-8")
            config_path = root / "bs_roformer.yaml"
            config_path.write_text("training:\n  instruments: [guitar]\n", encoding="utf-8")
            checkpoint = root / "bs_roformer.ckpt"
            checkpoint.write_text("placeholder", encoding="utf-8")

            config = AppConfig()
            config.model.bs_roformer_repo_dir = repo_dir
            config.model.bs_roformer_config_path = config_path
            config.model.bs_roformer_checkpoint = checkpoint
            runtime = RuntimeOptions(device="auto")
            separator = BSRoformerStage(config, runtime, StatusReporter(None))

            command = separator._build_command(
                input_dir=root / "input",
                store_dir=root / "output",
                checkpoint=checkpoint,
                config_path=config_path,
            )

            self.assertIn("--force_cpu", command)

    def test_expected_instruments_prefers_target_instrument(self) -> None:
        separator = BSRoformerStage(AppConfig(), RuntimeOptions(), StatusReporter(None))
        instruments = separator._expected_instruments(
            {
                "training": {
                    "instruments": ["vocals", "other"],
                    "target_instrument": "vocals",
                }
            }
        )

        self.assertEqual(instruments, ["vocals"])

    def test_validate_pipeline_compatibility_normalizes_instrument_names(self) -> None:
        separator = BSRoformerStage(AppConfig(), RuntimeOptions(process_mode="guitar-only"), StatusReporter(None))

        separator._validate_pipeline_compatibility(["Guitar"], Path("/tmp/config.yaml"))

    def test_full_pipeline_rejects_partial_config(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            repo_dir = root / "Music-Source-Separation-Training"
            repo_dir.mkdir(parents=True, exist_ok=True)
            (repo_dir / "inference.py").write_text("# placeholder", encoding="utf-8")
            checkpoint = root / "bs_roformer.ckpt"
            checkpoint.write_text("placeholder", encoding="utf-8")
            config_path = root / "bs_roformer.yaml"
            config_path.write_text("training:\n  instruments: [guitar]\n", encoding="utf-8")
            input_file = root / "input.wav"
            input_file.write_bytes(b"RIFF")

            config = AppConfig()
            config.model.stem_separator_backend = "bs-roformer"
            config.model.bs_roformer_repo_dir = repo_dir
            config.model.bs_roformer_config_path = config_path
            config.model.bs_roformer_checkpoint = checkpoint
            runtime = RuntimeOptions(process_mode="full")
            separator = BSRoformerStage(config, runtime, StatusReporter(None))

            with self.assertRaisesRegex(RuntimeError, "not compatible with the current pipeline mode"):
                separator.separate(input_file, root / "output")

    @patch("guitar_stem_split.models.bs_roformer_stage.save_audio")
    @patch("guitar_stem_split.models.bs_roformer_stage.load_audio")
    @patch("guitar_stem_split.models.bs_roformer_stage.subprocess.run")
    def test_guitar_only_runner_exports_guitar_stem_from_capitalized_config(self, mock_run, mock_load_audio, mock_save_audio) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            import torch

            root = Path(temp_dir)
            repo_dir = root / "Music-Source-Separation-Training"
            repo_dir.mkdir(parents=True, exist_ok=True)
            (repo_dir / "inference.py").write_text("# placeholder", encoding="utf-8")
            checkpoint = root / "bs_roformer.ckpt"
            checkpoint.write_text("placeholder", encoding="utf-8")
            config_path = root / "bs_roformer.yaml"
            config_path.write_text("training:\n  instruments: [Guitar]\n  target_instrument: Guitar\n", encoding="utf-8")
            input_file = root / "input.wav"
            input_file.write_bytes(b"source")

            config = AppConfig()
            config.model.stem_separator_backend = "bs-roformer"
            config.model.bs_roformer_repo_dir = repo_dir
            config.model.bs_roformer_config_path = config_path
            config.model.bs_roformer_checkpoint = checkpoint
            runtime = RuntimeOptions(process_mode="guitar-only", output_format="wav", guitar_splitter="local")
            separator = BSRoformerStage(config, runtime, StatusReporter(None))
            mock_load_audio.return_value = (torch.zeros(2, 32), 44100)

            def save_audio_side_effect(path, audio, sample_rate, mp3_bitrate_kbps):
                Path(path).parent.mkdir(parents=True, exist_ok=True)
                Path(path).write_bytes(b"wav")

            mock_save_audio.side_effect = save_audio_side_effect

            def run_side_effect(command, cwd, capture_output, text, check, timeout=None):
                store_dir = Path(command[command.index("--store_dir") + 1])
                store_dir.mkdir(parents=True, exist_ok=True)
                (store_dir / "Guitar.wav").write_bytes(input_file.read_bytes())

                class Result:
                    returncode = 0
                    stdout = "ok"
                    stderr = ""

                return Result()

            mock_run.side_effect = run_side_effect

            result = separator.separate(input_file, root / "output")

            self.assertIn("guitar", result.exported_files)
            self.assertTrue(result.exported_files["guitar"].exists())
            self.assertTrue(result.exported_files["guitar"].name.endswith("_guitar.wav"))
            self.assertEqual(result.processing_files["guitar"], result.exported_files["guitar"])


if __name__ == "__main__":
    unittest.main()
