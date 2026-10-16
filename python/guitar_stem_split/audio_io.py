from __future__ import annotations

import warnings
from pathlib import Path

import lameenc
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


def load_audio(path: Path, target_sr: int | None = None) -> tuple[torch.Tensor, int]:
    try:
        with warnings.catch_warnings():
            warnings.filterwarnings(
                "ignore",
                message=r"In 2\.9, this function's implementation will be changed to use torchaudio\.load_with_torchcodec` under the hood\..*",
                category=UserWarning,
            )
            waveform, sample_rate = torchaudio.load(path.as_posix())
    except Exception:
        # torchaudio >= 2.7 defaults to the torchcodec backend; when it is not installed
        # (our runtime pins torch 2.14 without torchcodec), fall back to soundfile.
        samples, sample_rate = sf.read(path.as_posix(), always_2d=True, dtype="float32")
        waveform = torch.from_numpy(samples).transpose(0, 1)
    waveform = _ensure_stereo(waveform).float()

    if target_sr is not None and sample_rate != target_sr:
        waveform = torchaudio.functional.resample(waveform, sample_rate, target_sr)
        sample_rate = target_sr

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
