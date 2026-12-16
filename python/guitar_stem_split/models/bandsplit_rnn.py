from __future__ import annotations

from copy import copy
from dataclasses import dataclass
from pathlib import Path

import librosa
import torch
import torch.nn as nn
import torch.nn.functional as F

from ..audio_io import load_audio, save_audio
from ..config import AppConfig
from ..model_integrity import verify_or_raise
from ..one_click import OneClickPreset
from ..status import StatusReporter


@dataclass(frozen=True)
class BandSpec:
    start: int
    end: int

    @property
    def width(self) -> int:
        return self.end - self.start


def make_bands(num_bins: int) -> list[BandSpec]:
    ratios = [
        0.015,
        0.030,
        0.050,
        0.075,
        0.100,
        0.140,
        0.190,
        0.260,
        0.350,
        0.470,
        0.630,
        0.820,
        1.000,
    ]
    bands: list[BandSpec] = []
    last = 0
    for ratio in ratios:
        end = min(num_bins, max(last + 8, int(num_bins * ratio)))
        bands.append(BandSpec(last, end))
        last = end
    if bands[-1].end < num_bins:
        bands[-1] = BandSpec(bands[-1].start, num_bins)
    return [band for band in bands if band.width > 0]


class ResidualLSTMBlock(nn.Module):
    def __init__(self, hidden_size: int) -> None:
        super().__init__()
        self.time_lstm = nn.LSTM(hidden_size, hidden_size, num_layers=1, batch_first=True, bidirectional=True)
        self.time_proj = nn.Linear(hidden_size * 2, hidden_size)
        self.band_lstm = nn.LSTM(hidden_size, hidden_size, num_layers=1, batch_first=True, bidirectional=True)
        self.band_proj = nn.Linear(hidden_size * 2, hidden_size)
        self.norm_time = nn.LayerNorm(hidden_size)
        self.norm_band = nn.LayerNorm(hidden_size)

    def forward(self, x: torch.Tensor) -> torch.Tensor:
        b, bands, frames, hidden = x.shape

        time_in = x.reshape(b * bands, frames, hidden)
        time_out, _ = self.time_lstm(time_in)
        time_out = self.time_proj(time_out)
        time_out = time_out.reshape(b, bands, frames, hidden)
        x = self.norm_time(x + time_out)

        band_in = x.permute(0, 2, 1, 3).reshape(b * frames, bands, hidden)
        band_out, _ = self.band_lstm(band_in)
        band_out = self.band_proj(band_out)
        band_out = band_out.reshape(b, frames, bands, hidden).permute(0, 2, 1, 3)
        x = self.norm_band(x + band_out)
        return x


class BandSplitRNN(nn.Module):
    def __init__(self, num_bins: int, hidden_size: int = 192, num_blocks: int = 5, num_sources: int = 2) -> None:
        super().__init__()
        self.bands = make_bands(num_bins)
        self.hidden_size = hidden_size
        self.encoders = nn.ModuleList(nn.Linear(band.width * 4, hidden_size) for band in self.bands)
        self.blocks = nn.ModuleList(ResidualLSTMBlock(hidden_size) for _ in range(num_blocks))
        self.decoders = nn.ModuleList(nn.Linear(hidden_size, band.width * num_sources * 2) for band in self.bands)
        self.num_sources = num_sources
        self.num_bins = num_bins

    def forward(self, complex_spec: torch.Tensor) -> torch.Tensor:
        # [B, C, F, T] complex -> masks [B, S, C, F, T]
        b, c, f, t = complex_spec.shape
        if c != 2:
            raise ValueError("BandSplitRNN expects stereo complex spectrograms.")

        real_imag = torch.view_as_real(complex_spec.permute(0, 2, 3, 1)).reshape(b, f, t, c * 2)
        band_features = []
        for band, encoder in zip(self.bands, self.encoders):
            band_slice = real_imag[:, band.start : band.end, :, :]
            band_slice = band_slice.permute(0, 2, 1, 3).reshape(b, t, band.width * c * 2)
            band_features.append(encoder(band_slice))
        x = torch.stack(band_features, dim=1)
        for block in self.blocks:
            x = block(x)

        mask_chunks = []
        for band, decoder, band_state in zip(self.bands, self.decoders, x.unbind(dim=1)):
            decoded = decoder(band_state)
            decoded = decoded.reshape(b, t, self.num_sources, band.width, c)
            decoded = decoded.permute(0, 2, 4, 3, 1)
            mask_chunks.append(decoded)

        masks = torch.cat(mask_chunks, dim=3)
        masks = torch.softmax(masks, dim=1)
        return masks


class BandSplitSeparator:
    def __init__(
        self,
        config: AppConfig,
        preset: OneClickPreset,
        reporter: StatusReporter,
        device: str,
        output_format: str = "wav",
        mp3_bitrate_kbps: int = 192,
    ) -> None:
        self.config = config
        self.preset = preset
        self.reporter = reporter
        self.device = device
        self.output_format = output_format
        self.mp3_bitrate_kbps = mp3_bitrate_kbps
        self.window = torch.hann_window(self.config.model.bandsplit_fft_size)
        self.model = None
        checkpoint_path = self.config.model.bandsplit_checkpoint
        if checkpoint_path.exists():
            self.model = BandSplitRNN(num_bins=self.config.model.bandsplit_fft_size // 2 + 1)
            self._load_checkpoint(checkpoint_path)
            self.model.eval()

    @property
    def provider(self) -> str:
        return "local-bandsplit" if self.model is not None else "local-feature"

    def for_job(
        self, config: AppConfig, preset: OneClickPreset, reporter: StatusReporter,
        output_format: str, mp3_bitrate_kbps: int,
    ) -> "BandSplitSeparator":
        bound = copy(self)
        bound.config, bound.preset, bound.reporter = config, preset, reporter
        bound.output_format, bound.mp3_bitrate_kbps = output_format, mp3_bitrate_kbps
        return bound

    def _load_checkpoint(self, checkpoint_path: Path) -> None:
        verify_or_raise(checkpoint_path, what="BandSplitRNN checkpoint")
        state = torch.load(checkpoint_path, map_location="cpu", weights_only=True)
        if isinstance(state, dict) and "state_dict" in state:
            state = state["state_dict"]
        clean_state = {}
        for key, value in state.items():
            clean_key = key.replace("model.", "").replace("separator.", "")
            clean_state[clean_key] = value

        # Never apply random, uninitialised layers to an incomplete export.
        self.model.load_state_dict(clean_state, strict=True)
        self.model.to(self.device)

    def separate(self, guitar_file: Path, output_dir: Path, stem_prefix: str | None = None) -> dict[str, Path]:
        output_dir.mkdir(parents=True, exist_ok=True)
        waveform, sr = load_audio(guitar_file, self.config.model.sample_rate)

        self.reporter.write(
            phase="stage-2",
            message="Separating guitar stem into lead and rhythm",
            progress=0.55,
        )
        self.reporter.raise_if_cancelled()

        if self.model is not None:
            lead, rhythm = self._run_model(waveform.to(self.device), sr)
        else:
            lead, rhythm = self._fallback_feature_split(waveform, sr)

        suffix = f".{self.output_format}"
        prefix = stem_prefix or guitar_file.stem.removesuffix("_guitar")
        lead_file = output_dir / f"{prefix}_lead_guitar{suffix}"
        rhythm_file = output_dir / f"{prefix}_rhythm_guitar{suffix}"
        self.reporter.raise_if_cancelled()
        save_audio(lead_file, lead, sr, self.mp3_bitrate_kbps)
        save_audio(rhythm_file, rhythm, sr, self.mp3_bitrate_kbps)

        return {"lead_guitar": lead_file, "rhythm_guitar": rhythm_file}

    def _run_model(self, waveform: torch.Tensor, sample_rate: int) -> tuple[torch.Tensor, torch.Tensor]:
        del sample_rate
        n_fft = self.config.model.bandsplit_fft_size
        hop = self.config.model.bandsplit_hop_length
        window = self.window.to(waveform.device)

        spec = torch.stft(
            waveform,
            n_fft=n_fft,
            hop_length=hop,
            window=window,
            return_complex=True,
            center=True,
        )
        spec = spec.unsqueeze(0)

        with torch.no_grad():
            source_weights = self.model(spec)
            lead_spec = spec * source_weights[:, 0]
            rhythm_spec = spec * source_weights[:, 1]

        lead = torch.istft(
            lead_spec.squeeze(0),
            n_fft=n_fft,
            hop_length=hop,
            window=window,
            length=waveform.shape[-1],
            center=True,
        )
        rhythm = torch.istft(
            rhythm_spec.squeeze(0),
            n_fft=n_fft,
            hop_length=hop,
            window=window,
            length=waveform.shape[-1],
            center=True,
        )

        stacked = torch.stack([lead, rhythm], dim=0)
        energy = stacked.abs().amax(dim=(1, 2), keepdim=True).clamp_min(1e-6)
        stacked = stacked / energy
        return stacked[0].cpu(), stacked[1].cpu()

    def _fallback_feature_split(self, waveform: torch.Tensor, sample_rate: int) -> tuple[torch.Tensor, torch.Tensor]:
        n_fft = self.config.model.bandsplit_fft_size
        hop = self.config.model.bandsplit_hop_length
        window = self.window
        spec = torch.stft(
            waveform,
            n_fft=n_fft,
            hop_length=hop,
            window=window,
            return_complex=True,
            center=True,
        )

        mag = spec.abs().mean(dim=0).cpu().numpy()
        freq_bins = mag.shape[0]
        freq_weight = torch.linspace(0.3, 1.0, freq_bins).unsqueeze(-1)

        centroid = librosa.feature.spectral_centroid(S=mag, sr=sample_rate)[0]
        onset = librosa.onset.onset_strength(S=mag, sr=sample_rate)
        flatness = librosa.feature.spectral_flatness(S=mag + 1e-8)[0]
        rolloff = librosa.feature.spectral_rolloff(S=mag, sr=sample_rate)[0] / max(sample_rate / 2.0, 1.0)

        def _norm(x) -> torch.Tensor:
            if isinstance(x, torch.Tensor):
                tensor = x.detach().clone().to(dtype=torch.float32)
            else:
                tensor = torch.as_tensor(x, dtype=torch.float32)
            return (tensor - tensor.min()) / (tensor.max() - tensor.min() + 1e-6)

        centroid_n = _norm(centroid)
        onset_n = _norm(onset)
        flatness_n = _norm(flatness)
        rolloff_n = _norm(rolloff)
        lead_frame = 0.40 * centroid_n + 0.35 * onset_n + 0.15 * rolloff_n + 0.10 * flatness_n
        lead_frame = torch.clamp(lead_frame.pow(self.preset.mask_sharpness), 0.10, 0.88)
        lead_frame = F.avg_pool1d(lead_frame.view(1, 1, -1), kernel_size=7, stride=1, padding=3).view(-1)
        energy_curve = torch.from_numpy(mag.sum(axis=0)).to(dtype=torch.float32)
        transient = torch.relu(torch.diff(energy_curve, prepend=torch.zeros(1, dtype=torch.float32)))
        transient = _norm(transient) * self.preset.transient_boost

        lead_mask = lead_frame.unsqueeze(0) * freq_weight
        lead_mask = torch.clamp(lead_mask + transient.unsqueeze(0) * 0.15, 0.05, 0.95)
        rhythm_mask = torch.clamp(1.0 - lead_mask, 0.05, 0.95)
        norm = lead_mask + rhythm_mask
        lead_mask = lead_mask / norm
        rhythm_mask = rhythm_mask / norm

        lead_spec = spec * lead_mask.unsqueeze(0)
        rhythm_spec = spec * rhythm_mask.unsqueeze(0)

        lead = torch.istft(
            lead_spec,
            n_fft=n_fft,
            hop_length=hop,
            window=window,
            length=waveform.shape[-1],
            center=True,
        )
        rhythm = torch.istft(
            rhythm_spec,
            n_fft=n_fft,
            hop_length=hop,
            window=window,
            length=waveform.shape[-1],
            center=True,
        )

        return lead, rhythm
