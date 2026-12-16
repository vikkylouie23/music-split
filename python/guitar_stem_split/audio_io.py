from __future__ import annotations

import math
import subprocess
import tempfile
import warnings
from pathlib import Path

import lameenc
import numpy as np
import soundfile as sf
import torch
import torchaudio


def _ensure_stereo(audio: torch.Tensor) -> torch.Tensor:
    if audio.dim() == 1:
        audio = audio.unsqueeze(0)
    if audio.size(0) == 1:
        audio = audio.repeat(2, 1)
    if audio.size(0) > 2:
        audio = audio[:2]
    return audio


def read_samples(path: Path, *, max_seconds: float | None = None) -> tuple[np.ndarray, int]:
    """Read frames × channels float PCM. Apple AudioToolbox handles AAC/ALAC on macOS."""
    if not path.is_file():
        raise FileNotFoundError(path)
    if max_seconds is not None and (max_seconds <= 0 or not math.isfinite(max_seconds)):
        raise ValueError("max_seconds must be positive")

    def read_file(source: Path) -> tuple[np.ndarray, int]:
        with sf.SoundFile(source) as stream:
            frames = -1 if max_seconds is None else math.ceil(stream.samplerate * max_seconds)
            return stream.read(frames, always_2d=True, dtype="float32"), stream.samplerate

    try:
        samples, sample_rate = read_file(path)
    except sf.LibsndfileError:
        if path.suffix.lower() == ".m4a" and Path("/usr/bin/afconvert").is_file():
            with tempfile.TemporaryDirectory(prefix="gss-aac-") as scratch:
                pcm = Path(scratch) / "decoded.wav"
                try:
                    subprocess.run(
                        ["/usr/bin/afconvert", "-f", "WAVE", "-d", "LEF32", str(path.resolve()), str(pcm)],
                        check=True, capture_output=True, timeout=300,
                    )
                    samples, sample_rate = read_file(pcm)
                except (subprocess.SubprocessError, sf.LibsndfileError, OSError) as exc:
                    raise RuntimeError(f"Cannot decode {path.name} as M4A. Try exporting a PCM WAV file.") from exc
        else:
            # Optional codecs provided by torchaudio on other platforms.
            with warnings.catch_warnings():
                warnings.simplefilter("ignore", FutureWarning)
                audio, sample_rate = torchaudio.load(str(path))
            samples = audio.T.numpy()
            if max_seconds is not None:
                samples = samples[:math.ceil(sample_rate * max_seconds)]
    if not len(samples):
        raise ValueError("input audio was empty")
    return samples, sample_rate


def load_audio(
    path: Path, target_sr: int | None = None, *, max_seconds: float | None = None
) -> tuple[torch.Tensor, int]:
    samples, sample_rate = read_samples(path, max_seconds=max_seconds)
    waveform = torch.from_numpy(samples).transpose(0, 1)
    waveform = _ensure_stereo(waveform).float()

    if target_sr is not None and sample_rate != target_sr:
        waveform = torchaudio.functional.resample(waveform, sample_rate, target_sr)
        sample_rate = target_sr
    if max_seconds is not None:
        waveform = waveform[:, :max(1, int(sample_rate * max_seconds))]

    return waveform.contiguous(), sample_rate


def save_audio(path: Path, audio: torch.Tensor, sample_rate: int, mp3_bitrate_kbps: int = 192) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    audio = audio.detach().cpu()
    audio = _ensure_stereo(audio)
    suffix = path.suffix.lower()
    if suffix == ".mp3":
        pcm = torch.clamp(audio, -1.0, 1.0)
        pcm = (pcm.transpose(0, 1).contiguous().numpy() * 32767.0).astype("int16")
        encoder = lameenc.Encoder()
        encoder.set_bit_rate(int(mp3_bitrate_kbps))
        encoder.set_in_sample_rate(int(sample_rate))
        encoder.set_channels(2)
        encoder.set_quality(2)
        mp3_data = encoder.encode(pcm.tobytes()) + encoder.flush()
        path.write_bytes(mp3_data)
        return

    subtype = "PCM_24" if suffix == ".flac" else "FLOAT"
    sf.write(path.as_posix(), audio.transpose(0, 1).numpy(), sample_rate, subtype=subtype)
