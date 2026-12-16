from __future__ import annotations

import argparse
from pathlib import Path

import librosa
import numpy as np
import soundfile as sf


def load_audio_for_stretch(input_file: Path) -> tuple[np.ndarray, int]:
    if input_file.suffix.lower() == ".m4a":
        from .audio_io import read_samples

        samples, sample_rate = read_samples(input_file)
        return np.ascontiguousarray(samples.T, dtype=np.float32), sample_rate
    audio, sample_rate = librosa.load(input_file.as_posix(), sr=None, mono=False)
    channels_first = np.asarray(audio, dtype=np.float32)

    if channels_first.ndim == 1:
        channels_first = channels_first[np.newaxis, :]
    elif channels_first.ndim != 2:
        raise ValueError(f"unsupported audio shape: {channels_first.shape!r}")

    if channels_first.shape[-1] == 0:
        raise ValueError("input audio was empty")

    return np.ascontiguousarray(channels_first, dtype=np.float32), int(sample_rate)


def _shift_pitch_per_channel(channels_first: np.ndarray, sample_rate: int, semitones: int) -> np.ndarray:
    shifted_channels: list[np.ndarray] = []
    for channel in channels_first:
        shifted = librosa.effects.pitch_shift(y=channel, sr=sample_rate, n_steps=semitones)
        shifted_channels.append(np.asarray(shifted, dtype=np.float32))
    return np.asarray(shifted_channels, dtype=np.float32)


def stretch_audio(input_file: Path, output_file: Path, rate: float, semitones: int = 0) -> None:
    channels_first, sample_rate = load_audio_for_stretch(input_file)

    try:
        stretched = librosa.effects.time_stretch(channels_first, rate=rate)
        if semitones:
            stretched = _shift_pitch_per_channel(stretched, sample_rate, semitones)
        output = np.ascontiguousarray(stretched.T, dtype=np.float32)
    except Exception:
        stretched_channels: list[np.ndarray] = []
        for channel in channels_first:
            stretched_channel = librosa.effects.time_stretch(channel, rate=rate)
            if semitones:
                stretched_channel = librosa.effects.pitch_shift(y=stretched_channel, sr=sample_rate, n_steps=semitones)
            stretched_channels.append(np.asarray(stretched_channel, dtype=np.float32))

        max_length = max(channel.shape[-1] for channel in stretched_channels)
        output_channels = np.zeros((len(stretched_channels), max_length), dtype=np.float32)

        for index, channel in enumerate(stretched_channels):
            output_channels[index, : channel.shape[-1]] = channel

        output = output_channels.T

    output_file.parent.mkdir(parents=True, exist_ok=True)
    sf.write(output_file.as_posix(), output, sample_rate, subtype="FLOAT")


def main() -> int:
    parser = argparse.ArgumentParser(description="Render a pitch-preserved stretched preview file.")
    parser.add_argument("--input", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--rate", required=True, type=float)
    parser.add_argument("--semitones", type=int, default=0)
    args = parser.parse_args()

    if args.rate <= 0:
        raise ValueError("rate must be > 0")

    stretch_audio(args.input.resolve(), args.output.resolve(), args.rate, args.semitones)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
