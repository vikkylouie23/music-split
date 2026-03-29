from __future__ import annotations

import argparse
import json
import os
import traceback
from pathlib import Path

from .config import AppConfig, RuntimeOptions
from .history import append_history_entry, compute_file_md5, history_file, summarize_manifest_exports
from .logger import SessionLogger
from .models.mvsep_api import fetch_mvsep_user_info
from .pipeline import run_pipeline
from .status import StatusReporter


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(prog="guitar-stem-split", description="Offline guitar source separation backend.")
    subparsers = parser.add_subparsers(dest="command", required=True)

    separate = subparsers.add_parser("separate", help="Run the full 6-stem + guitar detail pipeline.")
    separate.add_argument("--input", required=True, type=Path, help="Input audio file.")
    separate.add_argument("--output", required=True, type=Path, help="Output directory.")
    separate.add_argument("--preset", default="ultra-clean", choices=["ultra-clean", "balanced", "faster"])
    separate.add_argument("--device", default="auto", choices=["auto", "cpu", "cuda", "mps"])
    separate.add_argument("--output-format", default="mp3", choices=["mp3", "wav", "flac"])
    separate.add_argument("--mp3-bitrate", type=int, default=192)
    separate.add_argument("--status-file", type=Path)
    separate.add_argument("--manifest-file", type=Path)
    separate.add_argument("--log-file", type=Path)
    separate.add_argument("--demucs-model", default="htdemucs_6s")
    separate.add_argument("--bandsplit-checkpoint", type=Path)
    separate.add_argument("--guitar-splitter", default="local", choices=["auto", "local", "mvsep"])
    separate.add_argument("--process-mode", default="stems-only", choices=["full", "stems-only", "guitar-only"])
    separate.add_argument("--keep-intermediate", action="store_true")
    separate.add_argument("--no-manifest", action="store_true")
    separate.add_argument("--mvsep-api-token")
    separate.add_argument("--mvsep-token-file", type=Path)
    separate.add_argument("--mvsep-model-type", type=int, default=0)
    separate.add_argument("--export-mid-side-debug", action="store_true")

    mvsep_user = subparsers.add_parser("mvsep-user", help="Fetch MVSep account information.")
    mvsep_user.add_argument("--mvsep-api-token")
    mvsep_user.add_argument("--mvsep-token-file", type=Path)

    return parser


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)

    if args.command == "separate":
        reporter = StatusReporter(args.status_file)
        logger = SessionLogger(args.log_file.resolve() if args.log_file else None)
        reporter.attach_log_file(args.log_file.resolve() if args.log_file else None)
        try:
            config = AppConfig()
            config.model.demucs_model_name = args.demucs_model
            if args.bandsplit_checkpoint is not None:
                config.model.bandsplit_checkpoint = args.bandsplit_checkpoint.resolve()
            if args.mvsep_token_file is not None:
                config.model.mvsep_api_token_file = args.mvsep_token_file.resolve()
            config.model.mvsep_lead_rhythm_model_type = args.mvsep_model_type
            if args.mvsep_api_token:
                os.environ[config.model.mvsep_api_token_env] = args.mvsep_api_token
            logger.log(f"Launching separation for {args.input.resolve()} -> {args.output.resolve()}")
            logger.log(
                f"runtime: preset={args.preset} device={args.device} output_format={args.output_format} "
                f"bitrate={args.mp3_bitrate} guitar_splitter={args.guitar_splitter} process_mode={args.process_mode} "
                f"keep_intermediate={args.keep_intermediate} write_manifest={not args.no_manifest}"
            )
            runtime = RuntimeOptions(
                device=args.device,
                output_format=args.output_format,
                mp3_bitrate_kbps=args.mp3_bitrate,
                one_click_preset=args.preset,
                export_mid_side_debug=args.export_mid_side_debug,
                guitar_splitter=args.guitar_splitter,
                process_mode=args.process_mode,
                keep_intermediate=args.keep_intermediate,
                write_manifest=not args.no_manifest,
            )
            manifest = run_pipeline(
                args.input.resolve(),
                args.output.resolve(),
                config=config,
                runtime=runtime,
                status_file=args.status_file.resolve() if args.status_file else None,
                manifest_file=args.manifest_file.resolve() if args.manifest_file else None,
                log_file=args.log_file.resolve() if args.log_file else None,
            )
            logger.log("Separation completed successfully.")
            try:
                input_md5 = compute_file_md5(args.input.resolve())
                export_summary = summarize_manifest_exports(manifest)
                append_history_entry(
                    {
                        "success": True,
                        "input_file": args.input.resolve().as_posix(),
                        "input_md5": input_md5,
                        "output_dir": args.output.resolve().as_posix(),
                        "log_file": args.log_file.resolve().as_posix() if args.log_file else "",
                        "manifest_file": (args.manifest_file.resolve() if args.manifest_file else args.output.resolve() / "manifest.json").as_posix()
                        if runtime.write_manifest
                        else "",
                        "guitar_splitter": args.guitar_splitter,
                        "process_mode": args.process_mode,
                        "output_format": args.output_format,
                        "mp3_bitrate_kbps": args.mp3_bitrate,
                        "summary": f"{args.process_mode} / {args.guitar_splitter} / {args.output_format} / {export_summary['export_count']} files",
                        "manifest": manifest,
                        **export_summary,
                    }
                )
            except Exception as history_exc:
                logger.log(f"History write skipped: {history_exc}")
            return 0
        except Exception as exc:
            logger.log(f"Separation failed: {exc}")
            logger.log(traceback.format_exc())
            try:
                input_md5 = compute_file_md5(args.input.resolve())
                append_history_entry(
                    {
                        "success": False,
                        "input_file": args.input.resolve().as_posix(),
                        "input_md5": input_md5,
                        "output_dir": args.output.resolve().as_posix(),
                        "log_file": args.log_file.resolve().as_posix() if args.log_file else "",
                        "manifest_file": "",
                        "guitar_splitter": args.guitar_splitter,
                        "process_mode": args.process_mode,
                        "output_format": args.output_format,
                        "mp3_bitrate_kbps": args.mp3_bitrate,
                        "summary": f"FAILED: {exc}",
                        "error": str(exc),
                        "export_records": [],
                        "export_count": 0,
                        "stem_count": 0,
                        "guitar_detail_count": 0,
                        "guitar_split_hash": "",
                    }
                )
            except Exception as history_exc:
                logger.log(f"History write skipped after failure: {history_exc}")
            reporter.write(
                phase="error",
                message="Separation failed",
                progress=1.0,
                running=False,
                finished=True,
                failed=True,
                error=f"{exc}\n{traceback.format_exc()}",
            )
            raise

    if args.command == "mvsep-user":
        config = AppConfig()
        if args.mvsep_token_file is not None:
            config.model.mvsep_api_token_file = args.mvsep_token_file.resolve()
        if args.mvsep_api_token:
            os.environ[config.model.mvsep_api_token_env] = args.mvsep_api_token
        payload = fetch_mvsep_user_info(config)
        print(json.dumps(payload, ensure_ascii=False))
        return 0

    parser.print_help()
    return 1
