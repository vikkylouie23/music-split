from __future__ import annotations

import hashlib
import json
import math
import tempfile
import time
from dataclasses import asdict, dataclass, field, replace
from pathlib import Path
from typing import Any

import soundfile as sf
import torch
from scipy.signal import correlate

from .audio_io import load_audio, save_audio
from .config import AppConfig, RuntimeOptions
from .devices import resolve_device
from .mid_side import stereo_width
from .model_integrity import sha256_of
from .models import BandSplitSeparator
from .one_click import resolve_preset
from .pipeline import create_becruily_guitar_stage, run_pipeline
from .status import StatusReporter

DEFAULT_STRATEGIES = ("htdemucs", "becruily", "bandsplit-local")
PARTS = ("lead_guitar", "rhythm_guitar")


@dataclass
class StrategyResult:
    strategy: str
    guitar_file: str | None = None
    parts: dict[str, str] = field(default_factory=dict)
    isolated_parts: dict[str, str] = field(default_factory=dict)
    isolated_metrics: dict[str, Any] = field(default_factory=dict)
    provider: str | None = None
    duration_seconds: float = 0.0
    error: str | None = None
    metrics: dict[str, Any] = field(default_factory=dict)


def synthesize_dual_guitar_track(
    path: Path, *, seconds: float = 18.0, sample_rate: int = 44_100, seed: int = 7, reference_dir: Path | None = None
) -> None:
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
    # Leave a rhythm-only intro so both directions of leakage can be measured.
    for note_index in range(1, int(seconds / note_every)):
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
    # Float WAVs from libsndfile contain a timestamped PEAK chunk. Use integer
    # PCM so regenerating this fixture produces byte-identical cache inputs.
    def save_fixture(destination: Path, audio: torch.Tensor) -> None:
        if destination.suffix.lower() == ".wav":
            destination.parent.mkdir(parents=True, exist_ok=True)
            sf.write(destination, audio.T.numpy(), sample_rate, subtype="PCM_24")
        else:
            save_audio(destination, audio, sample_rate)

    save_fixture(path, stereo)
    if reference_dir is not None:
        zero = torch.zeros_like(lead)
        for part, source in zip(PARTS, (torch.stack([zero, lead * 0.72]), torch.stack([rhythm * 0.55, zero]))):
            save_fixture(reference_dir / f"{path.name}.{part}.wav", source / peak * 0.8)


def frame_rms(waveform: torch.Tensor, frame_samples: int = 4410, hop_samples: int = 2205) -> torch.Tensor:
    mono = waveform.mean(dim=0)
    frames = mono.unfold(0, min(frame_samples, mono.numel()), hop_samples)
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


def quiet_retention_metrics(candidate: torch.Tensor, mix: torch.Tensor) -> dict[str, float | None]:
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
        return float(10.0 * torch.log10(energy.clamp_min(1e-12)))

    quiet_db = db(candidate_rms[quiet_mask].pow(2).mean())
    loud_db = db(candidate_rms[loud_mask].pow(2).mean())
    mix_energy = float(mix_rms[quiet_mask].pow(2).mean())
    quiet_energy = float(candidate_rms[quiet_mask].pow(2).mean())
    return {
        "quiet_to_loud_db": round(quiet_db - loud_db, 2) if candidate_rms.max() > 0 else None,
        "quiet_energy_ratio": round(quiet_energy / mix_energy, 3) if mix_energy > 0 else None,
    }


def spectral_stats(waveform: torch.Tensor, sample_rate: int) -> dict[str, float]:
    n_fft = 2048
    window = torch.hann_window(n_fft)
    spec = torch.stft(waveform.mean(dim=0), n_fft=n_fft, hop_length=512, window=window,
                      pad_mode="constant", return_complex=True).abs()
    freqs = torch.arange(spec.shape[0], dtype=torch.float32) * sample_rate / n_fft
    total = spec.sum(dim=1)
    if total.sum() == 0:
        return {"spectral_centroid_hz": 0.0, "spectral_rolloff_hz": 0.0}
    centroid = float((total * freqs).sum() / total.sum())
    cumulative = total.cumsum(dim=0)
    rolloff_index = int((cumulative >= 0.85 * total.sum()).nonzero()[0, 0])
    return {
        "spectral_centroid_hz": round(centroid, 1),
        "spectral_rolloff_hz": round(float(freqs[rolloff_index]), 1),
    }


def si_sdr_db(candidate: torch.Tensor, reference: torch.Tensor) -> float | None:
    """One projection across both channels so panning errors contribute to the residual."""
    if candidate.shape != reference.shape:
        raise ValueError("SI-SDR requires time-aligned audio with identical shape.")
    estimate = candidate.double()
    source = reference.double()
    estimate = (estimate - estimate.mean(dim=-1, keepdim=True)).flatten()
    source = (source - source.mean(dim=-1, keepdim=True)).flatten()
    if estimate.norm() == 0 or source.norm() == 0:
        return None
    estimate /= estimate.norm()
    source /= source.norm()
    projection = source * estimate.dot(source)
    ratio = projection.square().sum() / (estimate - projection).square().sum().clamp_min(1e-12)
    return round(float(10 * torch.log10(ratio.clamp_min(1e-12))), 2)


def part_diagnostics(
    estimate: torch.Tensor, target: torch.Tensor, other: torch.Tensor, sample_rate: int
) -> dict[str, float | None]:
    """Energy diagnostics on non-overlapping 20 ms windows, counted across both channels."""
    frame = min(target.size(-1), max(1, round(0.02 * sample_rate)))

    def power(signal: torch.Tensor) -> torch.Tensor:
        return signal.unfold(-1, frame, frame).square().mean(dim=(0, -1))

    def db_ratio(a: torch.Tensor, b: torch.Tensor) -> float | None:
        if not a.numel() or not b.sum():
            return None
        return round(float(10 * torch.log10((a.sum() / b.sum()).clamp_min(1e-12))), 2)

    actual, wanted, alternate = map(power, (estimate, target, other))
    active = wanted > 1e-4 * wanted.max()
    alternate_only = ~active & (alternate > 1e-4 * alternate.max())
    rise = wanted.diff(prepend=wanted.new_zeros(1))
    attacks = active & (rise > 0.1 * wanted.max())
    return {
        "leakage_db": db_ratio(actual[alternate_only], alternate[alternate_only]),
        "dropout_fraction": round(float((actual[active] < 0.01 * wanted[active]).float().mean()), 4)
        if active.any() else None,
        "attack_energy_delta_db": db_ratio(actual[attacks], wanted[attacks]),
    }


def _score_parts(
    references: dict[str, torch.Tensor], parts: dict[str, Path], sample_rate: int
) -> dict[str, Any]:
    scores = {}
    for name, other in zip(PARTS, reversed(PARTS)):
        estimate, _ = load_audio(parts[name], sample_rate)
        scores[f"{name}_si_sdr_db"] = si_sdr_db(estimate, references[name])
        scores[name] = part_diagnostics(estimate, references[name], references[other], sample_rate)
    return scores


def _compute_metrics(
    guitar_file: Path, mix: torch.Tensor, vocals_file: Path | None, sample_rate: int,
    references: dict[str, torch.Tensor], parts: dict[str, Path],
) -> dict[str, Any]:
    guitar, sr = load_audio(guitar_file, sample_rate)
    metrics: dict[str, Any] = {
        "energy_ratio_db": round(
            float((20 * torch.log10(guitar.pow(2).mean().sqrt() / mix.pow(2).mean().sqrt().clamp_min(1e-9))).clamp(-120, 120)),
            2,
        ),
        "stereo_width": round(stereo_width(guitar), 3),
    }
    if vocals_file:
        vocals, _ = load_audio(vocals_file, sample_rate)
        metrics["vocal_bleed_corr"] = round(envelope_correlation(guitar, vocals), 3)
    metrics.update(quiet_retention_metrics(guitar, mix))
    metrics.update(spectral_stats(guitar, sr))
    if references:
        metrics["guitar_si_sdr_db"] = si_sdr_db(guitar, references["lead_guitar"] + references["rhythm_guitar"])
        if parts:
            metrics.update(_score_parts(references, parts, sr))
    return metrics


def _run_strategy_htdemucs(
    track: Path, work_dir: Path, config: AppConfig, runtime: RuntimeOptions
) -> tuple[Path, Path]:
    manifest = run_pipeline(track, work_dir / "a_demucs", config=config, runtime=runtime)
    stems = manifest["stems"]
    if not all(stems.get(name) for name in ("guitar", "vocals")):
        raise RuntimeError("htdemucs did not produce guitar and vocals stems.")
    return Path(stems["guitar"]), Path(stems["vocals"])


def _run_strategy_becruily(
    track: Path, work_dir: Path, config: AppConfig, runtime: RuntimeOptions
) -> Path:
    stage = create_becruily_guitar_stage(config, runtime, StatusReporter(None))
    result = stage.separate(track, work_dir / "b_becruily")
    guitar_file = result.exported_files.get("guitar")
    if guitar_file is None:
        raise RuntimeError("becruily produced no guitar stem.")
    return guitar_file


def _run_strategy_bandsplit(
    guitar_file: Path, work_dir: Path, separator: BandSplitSeparator
) -> tuple[Path, dict[str, Path]]:
    detail = separator.separate(guitar_file, work_dir / "c_bandsplit", stem_prefix="benchmark")
    lead, sr = load_audio(detail["lead_guitar"], None)
    rhythm, _ = load_audio(detail["rhythm_guitar"], None)
    combined = work_dir / "c_bandsplit" / "combined.wav"
    save_audio(combined, lead + rhythm, sr)
    return combined, detail


def _model_hashes(config: AppConfig, strategies: tuple[str, ...]) -> dict[str, str | None]:
    model = config.model
    files = {}
    if "htdemucs" in strategies:
        checkpoints = model.demucs_cache_dir / "hub" / "checkpoints"
        files.update({path.name: path for path in sorted(checkpoints.glob("*.th"))})
    if "becruily" in strategies:
        files["becruily_weights"] = model.mel_band_roformer_guitar_checkpoint
        files["becruily_config"] = model.mel_band_roformer_guitar_config_path
    if "bandsplit-local" in strategies:
        files["bandsplit_weights"] = model.bandsplit_checkpoint
    return {name: sha256_of(path) if path.is_file() else None for name, path in files.items()}


def _write_json(path: Path, contents: dict[str, Any]) -> None:
    serialized = json.dumps(contents, indent=2, allow_nan=False)
    with tempfile.NamedTemporaryFile(dir=path.parent, mode="w", encoding="utf-8", delete=False) as stream:
        stream.write(serialized)
    Path(stream.name).replace(path)


def _artifacts(track_report: dict[str, Any]) -> list[str]:
    paths = [track_report["mix_file"]]
    for result in track_report["strategies"].values():
        paths.extend([result["guitar_file"], *result["parts"].values(), *result["isolated_parts"].values()])
    return paths


def _cached_track(index: Path, root: Path, key: str) -> dict[str, Any] | None:
    try:
        entry = json.loads(index.read_text(encoding="utf-8"))
        track = entry["track"]
        if track["cache_key"] != key or not track["strategies"]:
            return None
        for name in _artifacts(track):
            path = (root / name).resolve()
            if not path.is_relative_to(root) or sha256_of(path) != entry["hashes"][name]:
                return None
        track["cached"] = True
        return track
    except (OSError, ValueError, KeyError, TypeError, AttributeError):
        return None


def run_benchmark(
    tracks: list[Path],
    output_root: Path,
    *,
    config: AppConfig | None = None,
    runtime: RuntimeOptions | None = None,
    strategies: tuple[str, ...] = DEFAULT_STRATEGIES,
    max_seconds: float | None = 120.0,
    reuse: bool = False,
    reference_dir: Path | None = None,
    reporter: StatusReporter | None = None,
) -> dict[str, Any]:
    if not strategies or set(strategies) - set(DEFAULT_STRATEGIES):
        raise ValueError("Choose at least one supported strategy.")
    if max_seconds is not None and (max_seconds <= 0 or not math.isfinite(max_seconds)):
        raise ValueError("max_seconds must be finite and positive.")
    if len({track.name for track in tracks}) != len(tracks):
        raise ValueError("Track names must be unique.")
    requested = set(strategies)
    if "bandsplit-local" in requested:
        requested.add("htdemucs")
    strategies = tuple(name for name in DEFAULT_STRATEGIES if name in requested)
    config = config or AppConfig()
    config = replace(config, model=replace(config.model, stem_separator_backend="demucs"))
    runtime = replace(runtime or RuntimeOptions(), output_format="wav", process_mode="stems-only",
                      guitar_stem_model="demucs", guitar_splitter="local", write_manifest=False)
    reporter = reporter or StatusReporter(None)
    output_root = output_root.resolve()
    output_root.mkdir(parents=True, exist_ok=True)
    settings = {
        "schema": 4,
        "runtime": asdict(runtime),
        "device": resolve_device(runtime.device),
        "torch": str(torch.__version__),
        "preset": asdict(resolve_preset(runtime.one_click_preset)),
        "strategies": list(strategies),
        "max_seconds": max_seconds,
        "sample_rate": config.model.sample_rate,
        "demucs_model": config.model.demucs_model_name,
        "bandsplit_fft_size": config.model.bandsplit_fft_size,
        "bandsplit_hop_length": config.model.bandsplit_hop_length,
        "tta": config.model.bs_roformer_use_tta,
        "models_sha256": _model_hashes(config, strategies),
    }
    report: dict[str, Any] = {**settings, "generated_at": time.strftime("%Y-%m-%dT%H:%M:%S%z"), "tracks": {}}
    for track in tracks:
        reporter.raise_if_cancelled()
        reference_paths = {name: reference_dir / f"{track.name}.{name}.wav" for name in PARTS} if reference_dir else {}
        inputs = {"input": sha256_of(track), **{name: sha256_of(path) for name, path in reference_paths.items()}}
        key = hashlib.sha256(json.dumps([settings, track.name, inputs], sort_keys=True).encode()).hexdigest()
        index = output_root / f".benchmark-{key}.json"
        cached = _cached_track(index, output_root, key) if reuse else None
        if cached:
            report["tracks"][track.name] = cached
            continue

        work_dir = Path(tempfile.mkdtemp(prefix="track-", dir=output_root))
        mix_file = work_dir / "mix.wav"
        sr = config.model.sample_rate
        mix, _ = load_audio(track, sr, max_seconds=max_seconds)
        save_audio(mix_file, mix, sr)
        references = {}
        for name, path in reference_paths.items():
            reference, _ = load_audio(path, sr, max_seconds=max_seconds)
            if reference.shape != mix.shape:
                raise ValueError(f"{path.name} must have the same duration as {track.name} after trimming.")
            references[name] = reference

        track_report: dict[str, Any] = {
            "cache_key": key, "cached": False, "inputs_sha256": inputs, "strategies": {},
            "mix_file": mix_file.relative_to(output_root).as_posix(),
        }
        vocals_file = demucs_guitar = None
        for name in strategies:
            reporter.raise_if_cancelled()
            result = StrategyResult(name)
            start = time.perf_counter()
            parts: dict[str, Path] = {}
            try:
                if name == "htdemucs":
                    result.provider = config.model.demucs_model_name
                    demucs_guitar, vocals_file = _run_strategy_htdemucs(mix_file, work_dir, config, runtime)
                    guitar = demucs_guitar
                elif name == "becruily":
                    result.provider = "becruily"
                    guitar = _run_strategy_becruily(mix_file, work_dir, config, runtime)
                else:
                    if not demucs_guitar:
                        raise RuntimeError("Missing htdemucs input for bandsplit-local.")
                    separator = BandSplitSeparator(
                        config, resolve_preset(runtime.one_click_preset), reporter, settings["device"],
                        "wav", runtime.mp3_bitrate_kbps,
                    )
                    result.provider = separator.provider
                    guitar, parts = _run_strategy_bandsplit(demucs_guitar, work_dir, separator)
                result.duration_seconds = round(time.perf_counter() - start, 3)
                result.guitar_file = guitar.relative_to(output_root).as_posix()
                result.parts = {role: path.relative_to(output_root).as_posix() for role, path in parts.items()}
                result.metrics = _compute_metrics(guitar, mix, vocals_file, sr, references, parts)
                if parts and references:
                    clean = work_dir / "isolated" / "guitar.wav"
                    save_audio(clean, references["lead_guitar"] + references["rhythm_guitar"], sr)
                    _, isolated = _run_strategy_bandsplit(clean, clean.parent, separator)
                    result.isolated_parts = {role: path.relative_to(output_root).as_posix() for role, path in isolated.items()}
                    result.isolated_metrics = _score_parts(references, isolated, sr)
            except Exception as exc:
                result.error = f"{type(exc).__name__}: {exc}"
            track_report["strategies"][name] = asdict(result)

        report["tracks"][track.name] = track_report
        if not any(result["error"] for result in track_report["strategies"].values()):
            hashes = {name: sha256_of(output_root / name) for name in _artifacts(track_report)}
            _write_json(index, {"track": track_report, "hashes": hashes})

    _write_json(output_root / "benchmark_results.json", report)
    return report


def render_markdown(report: dict[str, Any]) -> str:
    lines = [
        "| track | strategy | provider | run s | guitar SI-SDR dB | lead SI-SDR dB | rhythm SI-SDR dB | envelope corr | quiet→loud dB | energy dB | width | centroid Hz |",
        "|---|---|---|---|---|---|---|---|---|---|---|---|",
    ]
    fields = ("guitar_si_sdr_db", "lead_guitar_si_sdr_db", "rhythm_guitar_si_sdr_db", "vocal_bleed_corr",
              "quiet_to_loud_db", "energy_ratio_db", "stereo_width", "spectral_centroid_hz")
    for track_name, track_report in report["tracks"].items():
        for strategy, result in track_report["strategies"].items():
            metrics = result.get("metrics") or {}
            duration = "cached" if track_report.get("cached") else result["duration_seconds"]
            cells = [track_name, strategy, result.get("provider"), result.get("error") or duration]
            cells.extend(metrics.get(field) for field in fields)
            lines.append("| " + " | ".join(str(v).replace("|", r"\|").replace("\n", " ") if v is not None else "—"
                                           for v in cells) + " |")
            if isolated := result.get("isolated_metrics"):
                scores = [isolated.get(f"{part}_si_sdr_db") for part in PARTS]
                lead, rhythm = ("—" if score is None else score for score in scores)
                lines.append(f"| {track_name} | stage 2 only | {result['provider']} | — | — | {lead} | {rhythm} | — | — | — | — | — |")
    return "\n".join(lines)
