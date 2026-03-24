from __future__ import annotations

import argparse
import shutil
from pathlib import Path


def main() -> int:
    parser = argparse.ArgumentParser(description="Prepare local model folders for offline packaging.")
    parser.add_argument("--demucs-cache", type=Path, help="Existing torch cache containing Demucs checkpoints.")
    parser.add_argument("--bandsplit-ckpt", type=Path, help="BandSplitRNN checkpoint to copy into the project.")
    parser.add_argument("--repo-root", type=Path, default=Path(__file__).resolve().parents[1])
    args = parser.parse_args()

    repo_root = args.repo_root.resolve()
    demucs_target = repo_root / "models" / "demucs" / "torch-cache"
    bandsplit_target = repo_root / "models" / "bandsplit"
    demucs_target.mkdir(parents=True, exist_ok=True)
    bandsplit_target.mkdir(parents=True, exist_ok=True)

    if args.demucs_cache:
        shutil.copytree(args.demucs_cache.resolve(), demucs_target, dirs_exist_ok=True)
        print(f"Copied Demucs cache into {demucs_target}")

    if args.bandsplit_ckpt:
        shutil.copy2(args.bandsplit_ckpt.resolve(), bandsplit_target / "bandsplit_lead_rhythm.ckpt")
        print(f"Copied BandSplitRNN checkpoint into {bandsplit_target}")

    print("Model bootstrap complete.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
