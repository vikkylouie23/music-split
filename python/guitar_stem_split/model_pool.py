from __future__ import annotations

import threading
from pathlib import Path
from typing import TYPE_CHECKING, Any

if TYPE_CHECKING:
    from .config import AppConfig
    from .models.bandsplit_rnn import BandSplitSeparator
    from .one_click import OneClickPreset
    from .status import StatusReporter


class ModelPool:
    """Reusable model instances for a long-lived process.

    Loading Demucs or BandSplitRNN weights dominates job latency (StemDeck measured a
    35-42% speedup on the separation stage just from keeping its Demucs worker alive).
    This pool keeps loaded models keyed by their inputs so consecutive jobs in one process
    skip weight loading entirely.
    """

    def __init__(self) -> None:
        self._lock = threading.Lock()
        self._demucs_models: dict[str, Any] = {}
        self._bandsplit_separators: dict[tuple[Any, ...], "BandSplitSeparator"] = {}
        self._load_count = 0

    @property
    def load_count(self) -> int:
        return self._load_count

    def get_demucs_model(self, model_name: str) -> Any:
        with self._lock:
            if model_name not in self._demucs_models:
                from demucs.pretrained import get_model

                self._demucs_models[model_name] = get_model(model_name)
                self._load_count += 1
            return self._demucs_models[model_name]

    def get_bandsplit_separator(
        self,
        config: "AppConfig",
        preset: "OneClickPreset",
        reporter: "StatusReporter",
        device: str,
        output_format: str,
        mp3_bitrate_kbps: int,
    ) -> "BandSplitSeparator":
        key = (
            str(config.model.bandsplit_checkpoint),
            device,
            output_format,
            mp3_bitrate_kbps,
            config.model.bandsplit_fft_size,
            config.model.bandsplit_hop_length,
        )
        with self._lock:
            if key not in self._bandsplit_separators:
                from .models.bandsplit_rnn import BandSplitSeparator

                self._bandsplit_separators[key] = BandSplitSeparator(
                    config, preset, reporter, device, output_format, mp3_bitrate_kbps
                )
                self._load_count += 1
            return self._bandsplit_separators[key]

    def stats(self) -> dict[str, Any]:
        with self._lock:
            return {
                "load_count": self._load_count,
                "demucs_models": sorted(self._demucs_models.keys()),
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
