from __future__ import annotations

import threading
from dataclasses import replace
from pathlib import Path
from typing import TYPE_CHECKING, Any

if TYPE_CHECKING:
    from .config import AppConfig
    from .models.bandsplit_rnn import BandSplitSeparator
    from .one_click import OneClickPreset
    from .status import StatusReporter


def load_demucs_model(name: str, cache_dir: Path | None = None) -> Any:
    if cache_dir is not None and name == "htdemucs_6s":
        # Resolve the packaged bag locally. Newer get_model versions otherwise
        # contact the model hub even with the complete torch cache installed.
        from demucs.pretrained import REMOTE_ROOT
        from demucs.repo import BagOnlyRepo, LocalRepo
        from .model_integrity import verify_or_raise

        checkpoints = cache_dir / "hub" / "checkpoints"
        checkpoint = checkpoints / "5c90dfd2-34c22ccb.th"
        if not checkpoint.is_file():
            raise FileNotFoundError(f"Demucs model missing: {checkpoint}. Run scripts/bootstrap_models.py.")
        verify_or_raise(checkpoint, what="Demucs checkpoint")
        model = BagOnlyRepo(REMOTE_ROOT, LocalRepo(checkpoints)).get_model(name)
        return model.eval()

    from demucs.pretrained import get_model
    return get_model(name)


class ModelPool:
    """Reusable model instances for a long-lived process.

    Loading Demucs or BandSplitRNN weights dominates job latency (StemDeck measured a
    35-42% speedup on the separation stage just from keeping its Demucs worker alive).
    This pool keeps loaded models keyed by their inputs so consecutive jobs in one process
    skip weight loading entirely.
    """

    def __init__(self) -> None:
        self._lock = threading.Lock()
        self._demucs_models: dict[tuple[str, Path | None], Any] = {}
        self._bandsplit_separators: dict[tuple[Any, ...], "BandSplitSeparator"] = {}
        self._load_count = 0

    @property
    def load_count(self) -> int:
        return self._load_count

    def get_demucs_model(self, model_name: str, cache_dir: Path | None = None) -> Any:
        key = model_name, cache_dir
        with self._lock:
            if key not in self._demucs_models:
                self._demucs_models[key] = load_demucs_model(model_name, cache_dir)
                self._load_count += 1
            return self._demucs_models[key]

    def get_bandsplit_separator(
        self,
        config: "AppConfig",
        preset: "OneClickPreset",
        reporter: "StatusReporter",
        device: str,
        output_format: str,
        mp3_bitrate_kbps: int,
    ) -> "BandSplitSeparator":
        checkpoint = config.model.bandsplit_checkpoint
        key = (
            checkpoint,
            checkpoint.stat().st_mtime_ns if checkpoint.exists() else None,
            device,
            config.model.bandsplit_fft_size,
            config.model.bandsplit_hop_length,
        )
        with self._lock:
            if key not in self._bandsplit_separators:
                from .models.bandsplit_rnn import BandSplitSeparator

                from .status import StatusReporter

                # Only cache an unbound template. No token, cancel marker, log
                # handle or per-job options may leak into subsequent jobs.
                template = replace(config, model=replace(config.model, mvsep_api_token=""))
                self._bandsplit_separators[key] = BandSplitSeparator(
                    template, preset, StatusReporter(None), device,
                )
                self._load_count += 1
            return self._bandsplit_separators[key].for_job(
                config, preset, reporter, output_format, mp3_bitrate_kbps
            )

    def stats(self) -> dict[str, Any]:
        with self._lock:
            return {
                "load_count": self._load_count,
                "demucs_models": sorted(name for name, _ in self._demucs_models),
                "bandsplit_separators": len(self._bandsplit_separators),
            }

    def clear(self) -> int:
        """Drop all cached models; returns how many were resident.

        Called by the daemon's idle unload so a long-lived practice session does
        not pin gigabytes of weights in RAM forever; the next job pays the load
        cost again.
        """
        with self._lock:
            resident = len(self._demucs_models) + len(self._bandsplit_separators)
            self._demucs_models.clear()
            self._bandsplit_separators.clear()
            return resident
