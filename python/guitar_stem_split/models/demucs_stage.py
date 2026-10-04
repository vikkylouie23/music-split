from __future__ import annotations

import os
import time
from pathlib import Path

import torch
from ..audio_io import save_audio
from ..config import AppConfig, RuntimeOptions
from ..status import StatusReporter
from .stem_separator import StemSeparationResult, requires_lossless_processing_stems


class DemucsStage:
    def __init__(self, config: AppConfig, runtime: RuntimeOptions, reporter: StatusReporter) -> None:
        self.config = config
        self.runtime = runtime
        self.reporter = reporter

    def _resolve_device(self) -> str:
        if self.runtime.device != "auto":
            return self.runtime.device
        try:
            import torch

            if torch.cuda.is_available():
                return "cuda"
            if getattr(torch.backends, "mps", None) and torch.backends.mps.is_available():
                return "mps"
        except Exception:
            pass
        return "cpu"

    def separate(self, input_file: Path, output_dir: Path) -> StemSeparationResult:
        output_dir.mkdir(parents=True, exist_ok=True)
        keep_raw = self.runtime.keep_intermediate
        temp_output_root = output_dir / "_demucs_raw"
        demucs_folder = temp_output_root / self.config.model.demucs_model_name / input_file.stem
        needs_lossless_processing = requires_lossless_processing_stems(self.runtime)
        if keep_raw or needs_lossless_processing:
            demucs_folder.mkdir(parents=True, exist_ok=True)

        os.environ["TORCH_HOME"] = self.config.model.demucs_cache_dir.as_posix()

        device = self._resolve_device()
        segment_seconds = self.config.model.demucs_segment_seconds
        # HTDemucs transformer checkpoints reject overly long segments.
        if "htdemucs" in self.config.model.demucs_model_name:
            segment_seconds = min(segment_seconds, 7.0)

        from demucs.apply import apply_model, tensor_chunk
        from demucs.pretrained import get_model
        from demucs.separate import load_track

        self.reporter.write(
            phase="stage-1",
            message=f"Stage 2/4: Starting {self.config.model.demucs_model_name} on {input_file.name}",
            progress=0.10,
        )

        model = get_model(self.config.model.demucs_model_name)
        mix_audio = load_track(input_file, model.audio_channels, model.samplerate)
        mix_audio = mix_audio.unsqueeze(0)
        num_frames = mix_audio.shape[-1]
        sr = model.samplerate

        model_segment = getattr(model, "segment", None)
        if model_segment is not None:
            segment_seconds = min(segment_seconds, float(model_segment))

        segment_length = int(sr * segment_seconds)
        stride = max(1, int((1.0 - self.config.model.demucs_overlap) * segment_length))
        offsets = list(range(0, num_frames, stride))
        estimated = torch.zeros(1, len(model.sources), mix_audio.shape[1], num_frames)
        sum_weight = torch.zeros(num_frames)

        weight = torch.cat(
            [
                torch.arange(1, segment_length // 2 + 1),
                torch.arange(segment_length - segment_length // 2, 0, -1),
            ]
        ).float()
        weight = weight / weight.max()

        start = time.time()
        for index, offset in enumerate(offsets):
            chunk = tensor_chunk(mix_audio)
            chunk = type(chunk)(chunk, offset, segment_length)
            chunk_out = apply_model(
                model,
                chunk,
                shifts=0,
                split=False,
                overlap=self.config.model.demucs_overlap,
                progress=False,
                device=device,
                segment=segment_seconds,
            )
            chunk_out = chunk_out.cpu()
            chunk_length = chunk_out.shape[-1]
            estimated[..., offset : offset + segment_length] += weight[:chunk_length] * chunk_out
            sum_weight[offset : offset + segment_length] += weight[:chunk_length]

            elapsed = time.time() - start
            elapsed_text = time.strftime("%M:%S", time.gmtime(int(elapsed)))
            stage_progress = 0.10 + 0.44 * ((index + 1) / max(len(offsets), 1))
            self.reporter.write(
                phase="stage-1",
                message=f"Stage 2/4: Demucs chunk {index + 1}/{len(offsets)} complete... elapsed {elapsed_text}",
                progress=stage_progress,
            )

        sum_weight = torch.clamp(sum_weight, min=1e-8)
        estimated /= sum_weight

        exported_files: dict[str, Path] = {}
        processing_files: dict[str, Path] = {}
        suffix = f".{self.runtime.output_format}"
        export_start_progress = 0.54
        export_end_progress = 0.90 if self.runtime.process_mode == "stems-only" else 0.55
        for stem_index, stem_name in enumerate(self.config.stems):
            out_file = output_dir / f"{input_file.stem}_{stem_name}{suffix}"
            stem_audio = estimated[0, stem_index]
            processing_file = out_file
            if keep_raw or needs_lossless_processing:
                raw_file = demucs_folder / f"{stem_name}.wav"
                save_audio(raw_file, stem_audio, sr, self.runtime.mp3_bitrate_kbps)
                if needs_lossless_processing:
                    processing_file = raw_file
            save_audio(out_file, stem_audio, sr, self.runtime.mp3_bitrate_kbps)
            exported_files[stem_name] = out_file
            processing_files[stem_name] = processing_file

            export_progress = export_start_progress + (export_end_progress - export_start_progress) * ((stem_index + 1) / len(self.config.stems))
            self.reporter.write(
                phase="stage-1",
                message=f"Stage 2/4: Exporting stem {stem_index + 1}/{len(self.config.stems)} ({stem_name})",
                progress=export_progress,
            )

        if self.reporter.log_file is not None:
            from ..logger import SessionLogger

            SessionLogger(self.reporter.log_file).log(
                f"Demucs finished with output_format={self.runtime.output_format} "
                f"processing_format={'wav' if needs_lossless_processing else self.runtime.output_format} "
                f"segment={max(1, int(round(segment_seconds)))}"
            )

        return StemSeparationResult(exported_files=exported_files, processing_files=processing_files)
