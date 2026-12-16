"""Check the actual standalone, VST3 or AU bundle in an isolated Python process."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import plistlib
import re
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PROBE = """
import sys
from pathlib import Path
backend = Path(sys.argv[1])
runtime = Path(sys.argv[2])
if Path(sys.prefix).resolve() != runtime:
    raise RuntimeError("Interpreter points outside bundled runtime")
sys.path.insert(0, str(backend / "python"))
from guitar_stem_split import cli, pipeline, worker, import_url, practice_package
from guitar_stem_split.config import repo_root, ModelConfig
from guitar_stem_split.model_pool import load_demucs_model
from demucs.apply import apply_model
import torch, torchaudio, demucs, lameenc, soundfile, librosa, yt_dlp
if repo_root() != backend:
    raise RuntimeError("Imported an external backend")
model = ModelConfig()
loaded = load_demucs_model(model.demucs_model_name, model.demucs_cache_dir)
if set(loaded.sources) != {"vocals", "bass", "drums", "other", "guitar", "piano"}:
    raise RuntimeError("Unexpected Demucs source list")
tone = torch.sin(440 * 2 * torch.pi * torch.arange(44100) / 44100)
with torch.inference_mode():
    separated = apply_model(loaded, 0.1 * tone.repeat(1, 2, 1), device="cpu", shifts=0, split=False)
if separated.shape != (1, 6, 2, 44100) or not torch.isfinite(separated).all() or not separated.any():
    raise RuntimeError("Bundled Demucs did not produce six finite stereo sources")
sys.path.insert(0, str(model.bs_roformer_repo_dir))
from models.bs_roformer.mel_band_roformer import MelBandRoformer
print("Bundled Python", sys.version.split()[0], "torch", torch.__version__, "Demucs 6s and Mel-Band RoFormer OK")
"""


def digest(path: Path) -> str:
    sha = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            sha.update(chunk)
    return sha.hexdigest()


def verify(bundle: Path) -> None:
    contents = bundle.resolve(strict=True) / "Contents"

    def required(path: Path) -> Path:
        resolved = path.resolve(strict=True)
        if not resolved.is_relative_to(contents) or not resolved.is_file():
            raise ValueError(f"Missing or external bundle file: {path}")
        return resolved

    info = plistlib.loads(required(contents / "Info.plist").read_bytes())
    project = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
    version = re.search(r"project\(GuitarStemSplit\s+VERSION\s+([0-9.]+)", project)
    if not version or info.get("CFBundleShortVersionString") != version[1]:
        raise ValueError(f"Bundle version differs from CMake project: {info.get('CFBundleShortVersionString')}")
    print("Bundle version", version[1], flush=True)
    binary = required(contents / "MacOS" / info["CFBundleExecutable"])
    resources = contents / "Resources"
    runtime = resources / "runtime"
    backend = resources / "backend"
    interpreter = required(runtime / "bin" / "python3")
    if not os.access(binary, os.X_OK) or not os.access(interpreter, os.X_OK) or (runtime / "pyvenv.cfg").exists():
        raise ValueError("A native executable and relocatable Python are required")

    expected = json.loads((ROOT / "models/model_checksums.json").read_bytes())["files"]
    actual = json.loads(required(backend / "models/model_checksums.json").read_bytes())["files"]
    if not expected or actual != expected:
        raise ValueError("Bundled checkpoint manifest differs from the checkout")
    for relative, record in expected.items():
        checksum = digest(required(backend / relative))
        if checksum != record["sha256"]:
            raise ValueError(f"SHA-256 mismatch in bundled {relative}: {checksum}")
        print(checksum, relative, flush=True)
    optional = backend / "models/bandsplit/bandsplit_lead_rhythm.ckpt"
    if optional.exists() and str(optional.relative_to(backend)) not in expected:
        raise ValueError("Register the BandSplit checkpoint SHA-256 before packaging")
    if not optional.exists():
        print("No BandSplit weights. Local lead/rhythm uses the feature-based separator.")
    # Catch stale post-build copies, even if imports still succeed.
    for source in (ROOT / "python/guitar_stem_split").rglob("*.py"):
        if digest(required(backend / source.relative_to(ROOT))) != digest(source):
            raise ValueError(f"Stale backend in {bundle}: {source.name}. Rebuild first.")
    required(backend / "third_party/Music-Source-Separation-Training/inference.py")
    with tempfile.TemporaryDirectory(prefix="gss-verify-") as home:
        env = dict(PATH="/usr/bin:/bin:/usr/sbin:/sbin", HOME=home, CFFIXED_USER_HOME=home,
                   NUMBA_CACHE_DIR=home, HF_HUB_OFFLINE="1", TMPDIR=home)
        subprocess.run([str(interpreter), "-I", "-B", "-c", PROBE, str(backend), str(runtime)],
                       cwd=home, env=env, check=True, timeout=180)
    print(f"Verified {bundle}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bundles", nargs="+", type=Path)
    for path in parser.parse_args().bundles:
        verify(path)
