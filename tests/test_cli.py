from __future__ import annotations

import unittest
from pathlib import Path

from guitar_stem_split.cli import (
    MODEL_PRESET_MEL_BAND_ROFORMER_GUITAR,
    apply_model_preset,
    build_parser,
)
from guitar_stem_split.config import AppConfig


class ModelPresetTests(unittest.TestCase):
    def _parse(self, *extra_args: str):
        parser = build_parser()
        args = parser.parse_args(
            [
                "separate",
                "--input",
                "/tmp/input.wav",
                "--output",
                "/tmp/output",
                *extra_args,
            ]
        )
        return parser, args

    def test_mel_band_roformer_guitar_preset_resolves_expected_defaults(self) -> None:
        _parser, args = self._parse("--model-preset", MODEL_PRESET_MEL_BAND_ROFORMER_GUITAR)
        config = AppConfig()

        process_mode, guitar_splitter = apply_model_preset(args, config)

        self.assertEqual(process_mode, "guitar-only")
        self.assertEqual(guitar_splitter, "local")
        self.assertEqual(config.model.stem_separator_backend, "bs-roformer")
        self.assertEqual(config.model.bs_roformer_model_type, "mel_band_roformer")
        self.assertEqual(config.model.bs_roformer_config_path, config.model.mel_band_roformer_guitar_config_path)
        self.assertEqual(config.model.bs_roformer_checkpoint, config.model.mel_band_roformer_guitar_checkpoint)

    def test_mel_band_roformer_guitar_preset_rejects_non_local_splitter(self) -> None:
        _parser, args = self._parse(
            "--model-preset",
            MODEL_PRESET_MEL_BAND_ROFORMER_GUITAR,
            "--guitar-splitter",
            "mvsep",
        )

        with self.assertRaisesRegex(ValueError, "requires --guitar-splitter local"):
            apply_model_preset(args, AppConfig())

    def test_mel_band_roformer_guitar_preset_accepts_explicit_override_paths(self) -> None:
        _parser, args = self._parse(
            "--model-preset",
            MODEL_PRESET_MEL_BAND_ROFORMER_GUITAR,
            "--bs-roformer-config",
            "/tmp/custom-guitar.yaml",
            "--bs-roformer-checkpoint",
            "/tmp/custom-guitar.ckpt",
        )
        config = AppConfig()

        apply_model_preset(args, config)

        self.assertEqual(config.model.bs_roformer_config_path, Path("/tmp/custom-guitar.yaml").resolve())
        self.assertEqual(config.model.bs_roformer_checkpoint, Path("/tmp/custom-guitar.ckpt").resolve())


if __name__ == "__main__":
    unittest.main()
