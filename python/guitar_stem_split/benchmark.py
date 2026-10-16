from __future__ import annotations

import json
import shutil
import time
from dataclasses import asdict, dataclass, field
from pathlib import Path
from typing import Any

import torch
from scipy.signal import correlate

from .audio_io import load_audio, save_audio
from .config import AppConfig, RuntimeOptions
from .devices import resolve_device
from .mid_side import stereo_width
from .models import BandSplitSeparator
from .one_click import resolve_preset
from .pipeline import create_becruily_guitar_stage, run_pipeline
from .status import StatusReporter

DEFAULT_STRATEGIES = ("htdemucs", "becruily", "bandsplit-local")


@dataclass
class StrategyResult:
    strategy: str
    guitar_file: str | None = None
    duration_seconds: float = 0.0
    error: str | None = None
    metrics: dict[str, Any] = field(default_factory=dict)


def synthesize_dual_guitar_track(path: Path, *, seconds: float = 18.0, sample_rate: int = 44_100, seed: int = 7) -> None:
    """Deterministic synthetic 'band' track for CI smoke runs (not a quality reference).

    Left channel: rhythm chord stabs. Right channel: lead melody plucks with decay.
    Both channels: a quiet formant-like 'vocal' noise layer around 180-360 Hz.
    """
    generator = torch.Generator().manual_seed(seed)
    num_samples = int(seconds * sample_rate)
    timeline = torch.arange(num_samples, dtype=torch.float32) / sample_rate

    # Rhythm: alternating power chords on A2/E3, 2 beats per second.
    chord_freqs = (110.0, 164.8, 220.0)
    rhythm = torch.zeros(num_samples)
    beat = 0.5
    for chord_index in range(int(seconds / beat)):
        start = chord_index * beat
        t = timeline - start
        active = (t >= 0) & (t < 0.32)
        if not active.any():
            continue
        root = chord_freqs[chord_index % len(chord_freqs)]
        tone = torch.zeros(num_samples)
        for harmonic in range(1, 5):
            tone = tone + (torch.sin(2 * torch.pi * root * harmonic * timeline) / harmonic)
        envelope = torch.exp(-t.clamp(min=0) * 9.0) * active.float()
        rhythm = rhythm + 0.22 * envelope * tone

    # Lead: pentatonic plucks over A minor, with decaying harmonics.
    scale = (220.0, 261.6, 293.7, 329.6, 392.0, 440.0)
    lead = torch.zeros(num_samples)
    note_every = 0.28
    for note_index in range(int(seconds / note_every)):
        start = note_index * note_every
        t = timeline - start
        active = (t >= 0) & (t < 0.45)
        if not active.any():
            continue
        step = torch.rand(1, generator=generator).item() >= 0.2
        freq = scale[(note_index + (1 if step else 0)) % len(scale)]
        tone = torch.zeros(num_samples)
        for harmonic in range(1, 7):
            tone = tone + torch.sin(2 * torch.pi * freq * harmonic * timeline) * (0.7**harmonic)
        envelope = torch.exp(-t.clamp(min=0) * 5.5) * active.float()
        lead = lead + 0.16 * envelope * tone

    # 'Vocals': noise bursts filtered toward formant range, centered image.
    vocal = torch.zeros(num_samples)
    for burst_index in range(int(seconds / 0.9)):
        start = burst_index * 0.9 + 0.1
        t = timeline - start
        active = (t >= 0) & (t < 0.55)
        if not active.any():
            continue
        noise = torch.randn(num_samples, generator=generator)
        tone = noise * (0.55 + 0.45 * torch.sin(2 * torch.pi * 2.3 * timeline))
        envelope = (0.5 + 0.5 * torch.sin(torch.pi * t.clamp(min=0) / 0.55)) * active.float()
        vocal = vocal + 0.06 * envelope * tone

    stereo = torch.stack([rhythm * 0.55 + vocal * 0.30, lead * 0.72 + vocal * 0.30], dim=0)
    peak = stereo.abs().max().clamp_min(1e-6)
    stereo = stereo / peak * 0.8
    save_audio(path, stereo, sample_rate, mp3_bitrate_kbps=192)


def frame_rms(waveform: torch.Tensor, frame_samples: int = 4410, hop_samples: int = 2205) -> torch.Tensor:
    mono = waveform.mean(dim=0)
    num_frames = max(1, (mono.shape[-1] - frame_samples) // hop_samples + 1)
    frames = torch.stack([mono[i * hop_samples : i * hop_samples + frame_samples] for i in range(num_frames)])
    return frames.pow(2).mean(dim=-1).sqrt()


def envelope_correlation(candidate: torch.Tensor, reference: torch.Tensor) -> float:
    """Peak normalized cross-correlation of 100 ms RMS envelopes (vocal-bleed proxy)."""
    candidate_env = frame_rms(candidate)
    reference_env = frame_rms(reference)
    length = min(candidate_env.shape[0], reference_env.shape[0])
    candidate_env = candidate_env[:length].double() - candidate_env[:length].mean()
    reference_env = reference_env[:length].double() - reference_env[:length].mean()
    denominator = (candidate_env.norm() * reference_env.norm()).clamp_min(1e-8)
    if float(denominator) <= 1e-8:
        return 0.0
    cross = torch.as_tensor(
        correlate(reference_env.numpy(), candidate_env.numpy(), mode="full", method="auto"),
        dtype=torch.float64,
    )
    peak = cross.abs().max() / denominator
    return float(peak.clamp(0.0, 1.0))


def quiet_retention_metrics(candidate: torch.Tensor, mix: torch.Tensor) -> dict[str, float]:
    """How much of the guitar stem survives the mix's quiet passages vs its loud ones.

    A stem that drops quiet arpeggios will show a strongly negative quiet_to_loud_db.
    This is a proxy: 'quiet frames' are defined on the mix, not on a ground-truth guitar."""
    mix_rms = frame_rms(mix)
    candidate_rms = frame_rms(candidate)
    length = min(mix_rms.shape[0], candidate_rms.shape[0])
    mix_rms = mix_rms[:length]
    candidate_rms = candidate_rms[:length]
    threshold = torch.quantile(mix_rms, 0.25)
    quiet_mask = mix_rms <= threshold
    loud_mask = mix_rms >= torch.quantile(mix_rms, 0.75)
    if not quiet_mask.any() or not loud_mask.any():
        return {"quiet_to_loud_db": 0.0, "quiet_energy_ratio": 1.0}

    def db(energy: torch.Tensor) -> float:
        return float(20.0 * torch.log10(energy.clamp_min(1e-9)))

    quiet_db = db(candidate_rms[quiet_mask].pow(2).mean())
    loud_db = db(candidate_rms[loud_mask].pow(2).mean())
    quiet_energy_ratio = float(
        (candidate_rms[quiet_mask].pow(2).sum() / mix_rms[quiet_mask].pow(2).sum()).clamp(0.0, 4.0)
    )
    return {"quiet_to_loud_db": round(quiet_db - loud_db, 2), "quiet_energy_ratio": round(quiet_energy_ratio, 3)}


def spectral_stats(waveform: torch.Tensor, sample_rate: int) -> dict[str, float]:
    n_fft = 2048
    window = torch.hann_window(n_fft)
    spec = torch.stft(waveform.mean(dim=0), n_fft=n_fft, hop_length=512, window=window, return_complex=True).abs()
    freqs = torch.arange(spec.shape[0], dtype=torch.float32) * sample_rate / n_fft
    total = spec.sum(dim=1).clamp_min(1e-9)
    centroid = float((total * freqs).sum() / total.sum())
    cumulative = total.cumsum(dim=0)
    rolloff_index = int((cumulative >= 0.85 * total.sum()).nonzero()[0, 0])
    return {
        "spectral_centroid_hz": round(centroid, 1),
        "spectral_rolloff_hz": round(float(freqs[rolloff_index]), 1),
    }


def _compute_metrics(
    guitar_file: Path, mix_file: Path, vocals_file: Path, sample_rate: int
) -> dict[str, float]:
    guitar, sr = load_audio(guitar_file, sample_rate)
    mix, _ = load_audio(mix_file, sample_rate)
    vocals, _ = load_audio(vocals_file, sample_rate)
    metrics: dict[str, float] = {
        "vocal_bleed_corr": round(envelope_correlation(guitar, vocals), 3),
        "energy_ratio_db": round(
            float(20.0 * torch.log10(guitar.pow(2).mean().sqrt() / mix.pow(2).mean().sqrt().clamp_min(1e-9)).clamp(-60.0, 20.0)),
            2,
        ),
        "stereo_width": round(stereo_width(guitar), 3),
    }
    metrics.update(quiet_retention_metrics(guitar, mix))
    metrics.update(spectral_stats(guitar, sr))
    return metrics


def _trim_track(input_file: Path, work_dir: Path, max_seconds: float | None) -> tuple[Path, Path | None]:
    """Return (track_path, trimmed_file). `mix_file` is the path metrics are computed against."""
    if max_seconds is None:
        return input_file, input_file
    audio, sr = load_audio(input_file, None)
    frames = min(audio.shape[-1], int(max_seconds * sr))
    trimmed_path = work_dir / f"{input_file.stem}_trim_{int(max_seconds)}s.wav"
    save_audio(trimmed_path, audio[:, :frames], sr, 192)
    return trimmed_path, trimmed_path


def _run_strategy_htdemucs(
    track: Path, work_dir: Path, config: AppConfig, runtime: RuntimeOptions
) -> tuple[Path, Path, dict[str, Path]]:
    stems_output = work_dir / "a_demucs"
    manifest_path = stems_output / "manifest.json"
    if not manifest_path.exists():
        stems_runtime = RuntimeOptions(
            **{**asdict(runtime), "process_mode": "stems-only", "output_format": "wav"}
        )
        run_pipeline(track, stems_output, config=config, runtime=stems_runtime)
    stems_root = stems_output / "stems"
    stem_files = {
        name: next(stems_root.glob(f"{track.stem}_{name}.*"))
        for name in ("guitar", "vocals")
        if next(stems_root.glob(f"{track.stem}_{name}.*"), None)
    }
    if "guitar" not in stem_files or "vocals" not in stem_files:
        raise RuntimeError("htdemucs strategy did not produce guitar and vocals stems.")
    return stem_files["guitar"], stem_files["vocals"], stem_files


def _run_strategy_becruily(
    track: Path, work_dir: Path, config: AppConfig, runtime: RuntimeOptions
) -> Path:
    becruily_output = work_dir / "b_becruily"
    existing = sorted(becruily_output.glob(f"{track.stem}_guitar.*"))
    if existing:
        return existing[0]
    stage = create_becruily_guitar_stage(config, runtime, StatusReporter(None))
    result = stage.separate(track, becruily_output)
    guitar_file = result.exported_files.get("guitar")
    if guitar_file is None:
        raise RuntimeError("becruily strategy produced no guitar stem.")
    return guitar_file


def _run_strategy_bandsplit(
    guitar_file: Path, work_dir: Path, config: AppConfig, runtime: RuntimeOptions
) -> Path:
    combined = work_dir / "c_bandsplit" / f"{guitar_file.stem}_combined.wav"
    if combined.exists():
        return combined
    preset = resolve_preset(runtime.one_click_preset)
    device = resolve_device(runtime.device)
    separator = BandSplitSeparator(config, preset, StatusReporter(None), device, "wav", runtime.mp3_bitrate_kbps)
    detail = separator.separate(guitar_file, work_dir / "c_bandsplit", stem_prefix="benchmark")
    lead, sr = load_audio(detail["lead_guitar"], None)
    rhythm, _ = load_audio(detail["rhythm_guitar"], None)
    save_audio(combined, torch.clamp(lead + rhythm, -1.0, 1.0), sr, 192)
    return combined


def run_benchmark(
    tracks: list[Path],
    output_root: Path,
    *,
    config: AppConfig | None = None,
    runtime: RuntimeOptions | None = None,
    strategies: tuple[str, ...] = DEFAULT_STRATEGIES,
    max_seconds: float | None = 120.0,
    reuse: bool = False,
    reporter: StatusReporter | None = None,
) -> dict[str, Any]:
    config = config or AppConfig()
    runtime = runtime or RuntimeOptions()
    reporter = reporter or StatusReporter(None)
    output_root.mkdir(parents=True, exist_ok=True)
    report: dict[str, Any] = {
        "generated_at": time.strftime("%Y-%m-%dT%H:%M:%S%z"),
        "runtime": asdict(runtime),
        "strategies": list(strategies),
        "tracks": {},
    }

    for track in tracks:
        track_report: dict[str, Any] = {"strategies": {}}
        work_dir = output_root / track.stem
        work_dir.mkdir(parents=True, exist_ok=True)
        trimmed, mix_file = _trim_track(track, work_dir, max_seconds)
        if mix_file is None:
            mix_file = track

        vocals_file: Path | None = None
        if "htdemucs" in strategies:
            start = time.time()
            try:
                guitar_a, vocals_file, _ = _run_strategy_htdemucs(trimmed, work_dir, config, runtime)
                metrics = _compute_metrics(guitar_a, mix_file, vocals_file, config.model.sample_rate)
                track_report["strategies"]["htdemucs"] = asdict(
                    StrategyResult(
                        strategy="htdemucs",
                        guitar_file=guitar_a.as_posix(),
                        duration_seconds=round(time.time() - start, 1),
                        metrics=metrics,
                    )
                )
            except Exception as exc:
                track_report["strategies"]["htdemucs"] = asdict(
                    StrategyResult(strategy="htdemucs", error=f"{type(exc).__name__}: {exc}")
                )

        if "becruily" in strategies:
            start = time.time()
            try:
                guitar_b = _run_strategy_becruily(trimmed, work_dir, config, runtime)
                vocals_source = vocals_file if vocals_file else None
                if vocals_source:
                    metrics = _compute_metrics(guitar_b, mix_file, vocals_source, config.model.sample_rate)
                else:
                    metrics = {}
                track_report["strategies"]["becruily"] = asdict(
                    StrategyResult(
                        strategy="becruily",
                        guitar_file=guitar_b.as_posix(),
                        duration_seconds=round(time.time() - start, 1),
                        metrics=metrics,
                    )
                )
            except Exception as exc:
                track_report["strategies"]["becruily"] = asdict(
                    StrategyResult(strategy="becruily", error=f"{type(exc).__name__}: {exc}")
                )

        if "bandsplit-local" in strategies:
            start = time.time()
            try:
                if "htdemucs" not in track_report["strategies"] or track_report["strategies"]["htdemucs"].get("guitar_file") is None:
                    raise RuntimeError("bandsplit-local needs the htdemucs strategy to run first.")
                guitar_a = Path(track_report["strategies"]["htdemucs"]["guitar_file"])
                combined = _run_strategy_bandsplit(guitar_a, work_dir, config, runtime)
                vocals_source = vocals_file if vocals_file else None
                metrics = _compute_metrics(combined, mix_file, vocals_source, config.model.sample_rate) if vocals_source else {}
                track_report["strategies"]["bandsplit-local"] = asdict(
                    StrategyResult(
                        strategy="bandsplit-local",
                        guitar_file=combined.as_posix(),
                        duration_seconds=round(time.time() - start, 1),
                        metrics=metrics,
                    )
                )
            except Exception as exc:
                track_report["strategies"]["bandsplit-local"] = asdict(
                    StrategyResult(strategy="bandsplit-local", error=f"{type(exc).__name__}: {exc}")
                )

        track_report["mix_file"] = mix_file.as_posix()
        report["tracks"][track.name] = track_report

        if not reuse:
            for stale_dir in work_dir.glob("_*"):
                shutil.rmtree(stale_dir, ignore_errors=True)

    report_path = output_root / "benchmark_results.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    return report


def render_markdown(report: dict[str, Any]) -> str:
    lines = ["| track | strategy | duration_s | bleed_corr | quiet→loud dB | energy dB | width | centroid Hz |", "|---|---|---|---|---|---|---|---|"]
    for track_name, track_report in report["tracks"].items():
        for strategy, result in track_report["strategies"].items():
            metrics = result.get("metrics") or {}
            if result.get("error"):
                lines.append(f"| {track_name} | {strategy} | — | error: {result['error'][:50]} |")
                continue
            lines.append(
                f"| {track_name} | {strategy} | {result['duration_seconds']} | "
                f"{metrics.get('vocal_bleed_corr', '—')} | {metrics.get('quiet_to_loud_db', '—')} | "
                f"{metrics.get('energy_ratio_db', '—')} | {metrics.get('stereo_width', '—')} | "
                f"{metrics.get('spectral_centroid_hz', '—')} |"
            )
    return "\n".join(lines)
