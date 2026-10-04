from __future__ import annotations

import argparse
import shutil
import subprocess
from pathlib import Path
from urllib.request import urlopen


MSS_REPO_URL = "https://github.com/ZFTurbo/Music-Source-Separation-Training.git"
MEL_BAND_ROFORMER_GUITAR_CHECKPOINT_URL = (
    "https://huggingface.co/becruily/mel-band-roformer-guitar/resolve/main/becruily_guitar.ckpt"
)
MEL_BAND_ROFORMER_GUITAR_CONFIG_URL = (
    "https://huggingface.co/becruily/mel-band-roformer-guitar/resolve/main/config_guitar_becruily.yaml"
)


def ensure_mss_repo(repo_root: Path) -> None:
    target = repo_root / "third_party" / "Music-Source-Separation-Training"
    inference_script = target / "inference.py"
    if inference_script.exists():
        print(f"Using existing Music-Source-Separation-Training checkout at {target}")
        return

    target.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run(
        ["git", "clone", "--depth", "1", MSS_REPO_URL, target.as_posix()],
        check=True,
    )
    print(f"Cloned Music-Source-Separation-Training into {target}")


def download_file(url: str, target: Path, *, force_download: bool) -> None:
    if target.exists() and not force_download:
        print(f"Using existing file {target}")
        return

    target.parent.mkdir(parents=True, exist_ok=True)
    with urlopen(url, timeout=300) as response, target.open("wb") as handle:
        shutil.copyfileobj(response, handle)
    print(f"Downloaded {target.name} into {target.parent}")


def main() -> int:
    parser = argparse.ArgumentParser(description="Prepare local model folders for offline packaging.")
    parser.add_argument("--demucs-cache", type=Path, help="Existing torch cache containing Demucs checkpoints.")
    parser.add_argument("--bandsplit-ckpt", type=Path, help="BandSplitRNN checkpoint to copy into the project.")
    parser.add_argument(
        "--mel-band-roformer-guitar",
        action="store_true",
        help="Download the public becruily Mel-Band RoFormer guitar checkpoint and config bundle.",
    )
    parser.add_argument(
        "--clone-mss-repo",
        action="store_true",
        help="Clone the Music-Source-Separation-Training inference repo into third_party/ if it is missing.",
    )
    parser.add_argument(
        "--force-download",
        action="store_true",
        help="Re-download model files even when they already exist locally.",
    )
    parser.add_argument("--repo-root", type=Path, default=Path(__file__).resolve().parents[1])
    args = parser.parse_args()

    repo_root = args.repo_root.resolve()
    demucs_target = repo_root / "models" / "demucs" / "torch-cache"
    bandsplit_target = repo_root / "models" / "bandsplit"
    mel_band_roformer_guitar_target = repo_root / "models" / "mel_band_roformer_guitar"
    demucs_target.mkdir(parents=True, exist_ok=True)
    bandsplit_target.mkdir(parents=True, exist_ok=True)
    mel_band_roformer_guitar_target.mkdir(parents=True, exist_ok=True)

    if args.demucs_cache:
        shutil.copytree(args.demucs_cache.resolve(), demucs_target, dirs_exist_ok=True)
        print(f"Copied Demucs cache into {demucs_target}")

    if args.bandsplit_ckpt:
        shutil.copy2(args.bandsplit_ckpt.resolve(), bandsplit_target / "bandsplit_lead_rhythm.ckpt")
        print(f"Copied BandSplitRNN checkpoint into {bandsplit_target}")

    if args.clone_mss_repo or args.mel_band_roformer_guitar:
        ensure_mss_repo(repo_root)

    if args.mel_band_roformer_guitar:
        download_file(
            MEL_BAND_ROFORMER_GUITAR_CONFIG_URL,
            mel_band_roformer_guitar_target / "config_guitar_becruily.yaml",
            force_download=args.force_download,
        )
        download_file(
            MEL_BAND_ROFORMER_GUITAR_CHECKPOINT_URL,
            mel_band_roformer_guitar_target / "becruily_guitar.ckpt",
            force_download=args.force_download,
        )

    print("Model bootstrap complete.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
