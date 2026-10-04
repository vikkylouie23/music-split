from __future__ import annotations

from dataclasses import dataclass, field
from pathlib import Path
from typing import Literal


SUPPORTED_INPUT_SUFFIXES = {".wav", ".mp3", ".flac", ".m4a"}
DEFAULT_STEMS = ("drums", "bass", "other", "vocals", "guitar", "piano")


def repo_root() -> Path:
    return Path(__file__).resolve().parents[2]


@dataclass
class ModelConfig:
    demucs_model_name: str = "htdemucs_6s"
    stem_separator_backend: Literal["demucs", "bs-roformer"] = "demucs"
    demucs_cache_dir: Path = field(default_factory=lambda: repo_root() / "models" / "demucs" / "torch-cache")
    bs_roformer_repo_dir: Path = field(default_factory=lambda: repo_root() / "third_party" / "Music-Source-Separation-Training")
    bs_roformer_config_path: Path = field(default_factory=lambda: repo_root() / "models" / "bs_roformer" / "bs_roformer.yaml")
    bs_roformer_checkpoint: Path = field(default_factory=lambda: repo_root() / "models" / "bs_roformer" / "bs_roformer.ckpt")
    mel_band_roformer_guitar_dir: Path = field(default_factory=lambda: repo_root() / "models" / "mel_band_roformer_guitar")
    mel_band_roformer_guitar_config_path: Path = field(
        default_factory=lambda: repo_root() / "models" / "mel_band_roformer_guitar" / "config_guitar_becruily.yaml"
    )
    mel_band_roformer_guitar_checkpoint: Path = field(
        default_factory=lambda: repo_root() / "models" / "mel_band_roformer_guitar" / "becruily_guitar.ckpt"
    )
    bs_roformer_model_type: Literal["bs_roformer", "mel_band_roformer"] = "bs_roformer"
    bs_roformer_use_tta: bool = False
    bs_roformer_timeout_seconds: int = 3600
    bandsplit_checkpoint: Path = field(
        default_factory=lambda: repo_root() / "models" / "bandsplit" / "bandsplit_lead_rhythm.ckpt"
    )
    mvsep_api_base_url: str = "https://mvsep.com/api"
    # Explicit token from the CLI; kept out of os.environ so subprocesses
    # (e.g. the BS-RoFormer runner) never inherit the secret.
    mvsep_api_token: str = ""
    mvsep_api_token_file: Path = field(default_factory=lambda: Path.home() / ".guitar_stem_split" / "mvsep_api_token.txt")
    mvsep_api_token_env: str = "MVSEP_API_TOKEN"
    mvsep_lead_rhythm_sep_type: int = 101
    mvsep_lead_rhythm_model_type: int = 0
    mvsep_poll_interval_seconds: int = 8
    mvsep_max_polls: int = 180
    mp3_bitrate_kbps: int = 192
    sample_rate: int = 44_100
    demucs_overlap: float = 0.25
    demucs_segment_seconds: float = 12.0
    bandsplit_fft_size: int = 2048
    bandsplit_hop_length: int = 512
    bandsplit_chunk_seconds: float = 10.0


@dataclass
class RuntimeOptions:
    device: Literal["auto", "cpu", "cuda", "mps"] = "auto"
    output_format: Literal["mp3", "wav", "flac"] = "mp3"
    mp3_bitrate_kbps: int = 192
    one_click_preset: str = "ultra-clean"
    export_mid_side_debug: bool = False
    guitar_splitter: Literal["auto", "local", "mvsep"] = "local"
    process_mode: Literal["full", "stems-only", "guitar-only"] = "stems-only"
    keep_intermediate: bool = False
    write_manifest: bool = True


@dataclass
class AppConfig:
    root_dir: Path = field(default_factory=repo_root)
    model: ModelConfig = field(default_factory=ModelConfig)
    stems: tuple[str, ...] = DEFAULT_STEMS
