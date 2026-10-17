from __future__ import annotations

import argparse
import json
import sys
import traceback
from pathlib import Path

from .config import AppConfig, RuntimeOptions
from .history import append_history_entry, compute_file_md5, history_file, summarize_manifest_exports
from .logger import SessionLogger
from .status import StatusReporter

# Heavy deps (pipeline -> torch stack, mvsep_api -> requests) are imported
# inside the commands that need them so lightweight commands (workspace-state,
# expand-url, search-urls) start without paying the model-import cost.

MODEL_PRESET_DEFAULT = "default"
MODEL_PRESET_MEL_BAND_ROFORMER_GUITAR = "mel-band-roformer-guitar"
DEFAULT_DEMUCS_MODEL = "htdemucs_6s"
DEFAULT_STEMS_BACKEND = "demucs"
DEFAULT_BS_ROFORMER_MODEL_TYPE = "bs_roformer"
DEFAULT_GUITAR_SPLITTER = "local"
DEFAULT_PROCESS_MODE = "stems-only"


def _append_run_history(
    args: argparse.Namespace,
    *,
    runtime: RuntimeOptions,
    process_mode: str,
    guitar_splitter: str,
    success: bool,
    summary: str,
    manifest: dict | None = None,
    export_summary: dict | None = None,
    error: str | None = None,
) -> None:
    input_path = args.input.resolve()
    entry: dict[str, object] = {
        "success": success,
        "input_file": input_path.as_posix(),
        "input_md5": compute_file_md5(input_path),
        "output_dir": args.output.resolve().as_posix(),
        "log_file": args.log_file.resolve().as_posix() if args.log_file else "",
        "manifest_file": "",
        "guitar_splitter": guitar_splitter,
        "process_mode": process_mode,
        "output_format": args.output_format,
        "mp3_bitrate_kbps": args.mp3_bitrate,
        "summary": summary,
    }

    if success:
        manifest_path = args.manifest_file.resolve() if args.manifest_file else args.output.resolve() / "manifest.json"
        entry["manifest_file"] = manifest_path.as_posix() if runtime.write_manifest else ""
        entry["manifest"] = manifest
        entry.update(export_summary or {})
    else:
        entry.update(
            {
                "error": error or "",
                "export_records": [],
                "export_count": 0,
                "stem_count": 0,
                "guitar_detail_count": 0,
                "guitar_split_hash": "",
            }
        )

    append_history_entry(entry)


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
    separate.add_argument(
        "--model-preset",
        default=MODEL_PRESET_DEFAULT,
        choices=[MODEL_PRESET_DEFAULT, MODEL_PRESET_MEL_BAND_ROFORMER_GUITAR],
        help="Convenience preset for known checkpoint/config bundles.",
    )
    separate.add_argument("--demucs-model", default=DEFAULT_DEMUCS_MODEL)
    separate.add_argument("--stems-backend", default=DEFAULT_STEMS_BACKEND, choices=["demucs", "bs-roformer"])
    separate.add_argument("--bs-roformer-repo", type=Path)
    separate.add_argument("--bs-roformer-config", type=Path)
    separate.add_argument("--bs-roformer-checkpoint", type=Path)
    separate.add_argument(
        "--bs-roformer-model-type",
        default=DEFAULT_BS_ROFORMER_MODEL_TYPE,
        choices=["bs_roformer", "mel_band_roformer"],
    )
    separate.add_argument("--bs-roformer-tta", action="store_true")
    separate.add_argument("--bandsplit-checkpoint", type=Path)
    separate.add_argument("--guitar-splitter", default=DEFAULT_GUITAR_SPLITTER, choices=["auto", "local", "mvsep"])
    separate.add_argument(
        "--guitar-stem-model",
        default="demucs",
        choices=["demucs", "becruily"],
        help=(
            "Which model produces the guitar lane when Demucs runs: 'demucs' uses the "
            "htdemucs_6s guitar stem; 'becruily' re-extracts guitar from the source mix with "
            "the becruily Mel-Band RoFormer (non-commercial license, see models/MODEL_LICENSES.md)."
        ),
    )
    separate.add_argument("--process-mode", default=DEFAULT_PROCESS_MODE, choices=["full", "stems-only", "guitar-only"])
    separate.add_argument("--keep-intermediate", action="store_true")
    separate.add_argument("--no-manifest", action="store_true")
    separate.add_argument("--mvsep-api-token")
    separate.add_argument("--mvsep-token-file", type=Path)
    separate.add_argument("--mvsep-model-type", type=int, default=0)
    separate.add_argument("--export-mid-side-debug", action="store_true")

    mvsep_user = subparsers.add_parser("mvsep-user", help="Fetch MVSep account information.")
    mvsep_user.add_argument("--mvsep-api-token")
    mvsep_user.add_argument("--mvsep-token-file", type=Path)

    serve = subparsers.add_parser(
        "serve",
        help="Run a persistent separation daemon that reuses loaded models across jobs.",
    )
    serve.add_argument("--host", default="127.0.0.1")
    serve.add_argument("--port", type=int, default=8331)
    serve.add_argument(
        "--jobs-dir",
        type=Path,
        default=Path.home() / ".guitar_stem_split" / "daemon-jobs",
    )

    package = subparsers.add_parser(
        "practice-package",
        help="Build an offline practice package (solo + backing + original + single-file HTML player).",
    )
    package.add_argument("--manifest-dir", required=True, type=Path, help="Directory containing manifest.json.")
    package.add_argument("--output", type=Path, help="Package output directory.")
    package.add_argument("--target", default="guitar", choices=["guitar", "vocals", "drums", "bass", "piano"])
    package.add_argument("--format", default="mp3", choices=["mp3", "wav", "flac"])
    package.add_argument("--bitrate", type=int, default=192)
    package.add_argument("--no-original", action="store_true")

    lr_split = subparsers.add_parser(
        "lr-split",
        help="Split a dual-panned guitar stem into left-only / right-only files.",
    )
    lr_split.add_argument("--guitar", required=True, type=Path, help="Guitar stem audio file.")
    lr_split.add_argument("--output", type=Path, help="Output directory (defaults to the stem's folder).")
    lr_split.add_argument("--format", default="wav", choices=["mp3", "wav", "flac"])
    lr_split.add_argument("--min-width", type=float, default=0.55)

    workspace = subparsers.add_parser("workspace-state", help="Save or load practice workspace state in history.")
    workspace.add_argument("action", choices=["save", "load"])
    workspace.add_argument("--entry", required=True, help="History entry id or input MD5.")
    workspace.add_argument("--state-file", type=Path, help="JSON file with the state to save (save only).")

    import_url = subparsers.add_parser(
        "import-url",
        help="Download one track's audio from a URL (only for content you have the rights to process).",
    )
    import_url.add_argument("--url", required=True)
    import_url.add_argument("--output", required=True, type=Path)
    import_url.add_argument("--format", default="mp3", choices=["mp3", "wav", "flac"])
    import_url.add_argument(
        "--keep-original",
        action="store_true",
        help="Download the source audio without ffmpeg conversion (no ffmpeg required).",
    )
    import_url.add_argument(
        "--cookies-from-browser",
        help="Reuse browser cookies (e.g. safari, chrome, 'chrome:Profile 1') for login-required content.",
    )

    search_urls = subparsers.add_parser(
        "search-urls",
        help="Search YouTube or Bilibili for tracks (metadata only, no download).",
    )
    search_urls.add_argument("--query", required=True)
    search_urls.add_argument("--source", default="youtube", choices=["youtube", "bilibili"])
    search_urls.add_argument("--limit", type=int, default=8)

    expand_url = subparsers.add_parser(
        "expand-url",
        help="List the entries behind a playlist / album / bilibili multi-P link (metadata only).",
    )
    expand_url.add_argument("--url", required=True)
    expand_url.add_argument("--limit", type=int, default=50)
    expand_url.add_argument("--cookies-from-browser")

    return parser


def apply_model_preset(args: argparse.Namespace, config: AppConfig) -> tuple[str, str]:
    process_mode = args.process_mode
    guitar_splitter = args.guitar_splitter
    stems_backend = args.stems_backend

    config.model.demucs_model_name = args.demucs_model
    if args.bs_roformer_repo is not None:
        config.model.bs_roformer_repo_dir = args.bs_roformer_repo.resolve()

    if args.model_preset == MODEL_PRESET_MEL_BAND_ROFORMER_GUITAR:
        if process_mode == DEFAULT_PROCESS_MODE:
            process_mode = "guitar-only"
        if guitar_splitter == DEFAULT_GUITAR_SPLITTER:
            guitar_splitter = "local"
        if stems_backend == DEFAULT_STEMS_BACKEND:
            stems_backend = "bs-roformer"

        if process_mode != "guitar-only":
            raise ValueError("model preset 'mel-band-roformer-guitar' only supports --process-mode guitar-only")
        if guitar_splitter != "local":
            raise ValueError("model preset 'mel-band-roformer-guitar' requires --guitar-splitter local")
        if stems_backend != "bs-roformer":
            raise ValueError("model preset 'mel-band-roformer-guitar' requires --stems-backend bs-roformer")
        if args.bs_roformer_model_type not in {DEFAULT_BS_ROFORMER_MODEL_TYPE, "mel_band_roformer"}:
            raise ValueError(
                "model preset 'mel-band-roformer-guitar' requires --bs-roformer-model-type mel_band_roformer"
            )

        config.model.bs_roformer_model_type = "mel_band_roformer"
        config.model.bs_roformer_config_path = (
            args.bs_roformer_config.resolve()
            if args.bs_roformer_config is not None
            else config.model.mel_band_roformer_guitar_config_path
        )
        config.model.bs_roformer_checkpoint = (
            args.bs_roformer_checkpoint.resolve()
            if args.bs_roformer_checkpoint is not None
            else config.model.mel_band_roformer_guitar_checkpoint
        )
    else:
        config.model.bs_roformer_model_type = args.bs_roformer_model_type
        if args.bs_roformer_config is not None:
            config.model.bs_roformer_config_path = args.bs_roformer_config.resolve()
        if args.bs_roformer_checkpoint is not None:
            config.model.bs_roformer_checkpoint = args.bs_roformer_checkpoint.resolve()

    config.model.stem_separator_backend = stems_backend
    config.model.bs_roformer_use_tta = args.bs_roformer_tta

    return process_mode, guitar_splitter


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)

    if args.command == "separate":
        from .pipeline import run_pipeline

        reporter = StatusReporter(args.status_file)
        logger = SessionLogger(args.log_file.resolve() if args.log_file else None)
        reporter.attach_log_file(args.log_file.resolve() if args.log_file else None)
        resolved_process_mode = args.process_mode
        resolved_guitar_splitter = args.guitar_splitter
        try:
            config = AppConfig()
            resolved_process_mode, resolved_guitar_splitter = apply_model_preset(args, config)
            if args.bandsplit_checkpoint is not None:
                config.model.bandsplit_checkpoint = args.bandsplit_checkpoint.resolve()
            if args.mvsep_token_file is not None:
                config.model.mvsep_api_token_file = args.mvsep_token_file.resolve()
            config.model.mvsep_lead_rhythm_model_type = args.mvsep_model_type
            if args.mvsep_api_token:
                config.model.mvsep_api_token = args.mvsep_api_token
            logger.log(f"Launching separation for {args.input.resolve()} -> {args.output.resolve()}")
            logger.log(
                f"runtime: preset={args.preset} device={args.device} output_format={args.output_format} "
                f"bitrate={args.mp3_bitrate} guitar_splitter={resolved_guitar_splitter} process_mode={resolved_process_mode} "
                f"keep_intermediate={args.keep_intermediate} write_manifest={not args.no_manifest} "
                f"stems_backend={config.model.stem_separator_backend} model_preset={args.model_preset}"
            )
            runtime = RuntimeOptions(
                device=args.device,
                output_format=args.output_format,
                mp3_bitrate_kbps=args.mp3_bitrate,
                one_click_preset=args.preset,
                export_mid_side_debug=args.export_mid_side_debug,
                guitar_splitter=resolved_guitar_splitter,
                guitar_stem_model=args.guitar_stem_model,
                process_mode=resolved_process_mode,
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
                export_summary = summarize_manifest_exports(manifest)
                _append_run_history(
                    args,
                    runtime=runtime,
                    process_mode=resolved_process_mode,
                    guitar_splitter=resolved_guitar_splitter,
                    success=True,
                    summary=f"{resolved_process_mode} / {resolved_guitar_splitter} / {args.output_format} / {export_summary['export_count']} files",
                    manifest=manifest,
                    export_summary=export_summary,
                )
            except Exception as history_exc:
                logger.log(f"History write skipped: {history_exc}")
            return 0
        except Exception as exc:
            logger.log(f"Separation failed: {exc}")
            logger.log(traceback.format_exc())
            try:
                _append_run_history(
                    args,
                    runtime=runtime,
                    process_mode=resolved_process_mode,
                    guitar_splitter=resolved_guitar_splitter,
                    success=False,
                    summary=f"FAILED: {exc}",
                    error=str(exc),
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
        from .models.mvsep_api import fetch_mvsep_user_info

        config = AppConfig()
        if args.mvsep_token_file is not None:
            config.model.mvsep_api_token_file = args.mvsep_token_file.resolve()
        if args.mvsep_api_token:
            config.model.mvsep_api_token = args.mvsep_api_token
        payload = fetch_mvsep_user_info(config)
        print(json.dumps(payload, ensure_ascii=False))
        return 0

    if args.command == "serve":
        from .worker import serve_forever

        print(f"Separation daemon listening on http://{args.host}:{args.port} (jobs dir: {args.jobs_dir})")
        serve_forever(args.host, args.port, args.jobs_dir)
        return 0

    if args.command == "practice-package":
        from .practice_package import build_practice_package

        manifest_dir = args.manifest_dir.resolve()
        manifest_path = manifest_dir / "manifest.json"
        if not manifest_path.exists():
            print(f"No manifest.json found in {manifest_dir}")
            return 1
        package_manifest = build_practice_package(
            manifest_path,
            output_dir=args.output,
            target=args.target,
            output_format=args.format,
            bitrate=args.bitrate,
            include_original=not args.no_original,
        )
        print(json.dumps(package_manifest, indent=2, ensure_ascii=False))
        return 0

    if args.command == "lr-split":
        from .lr_split import split_guitar_lr

        guitar_file = args.guitar.resolve()
        output_dir = (args.output or guitar_file.parent).resolve()
        result = split_guitar_lr(
            guitar_file,
            output_dir,
            min_width=args.min_width,
            output_format=args.format,
        )
        print(json.dumps(
            {
                "produced": result.produced,
                "reason": result.reason,
                "stereo_width": result.stereo_width,
                "files": {name: path.as_posix() for name, path in result.files.items()},
            },
            indent=2,
        ))
        return 0

    if args.command == "workspace-state":
        from .history import load_workspace_state, upsert_workspace_state

        if args.action == "save":
            if args.state_file is None:
                print("--state-file is required for save.")
                return 1
            state = json.loads(args.state_file.read_text(encoding="utf-8"))
            merged = upsert_workspace_state(args.entry, state)
            print(json.dumps(merged, indent=2, ensure_ascii=False))
            return 0 if merged is not None else 1

        state = load_workspace_state(args.entry)
        print(json.dumps(state or {}, indent=2, ensure_ascii=False))
        return 0

    if args.command == "import-url":
        from .import_url import download_audio_from_url

        try:
            downloaded = download_audio_from_url(
                args.url,
                args.output.resolve(),
                audio_format=args.format,
                convert=not args.keep_original,
                cookies_from_browser=args.cookies_from_browser,
            )
        except RuntimeError as exc:
            print(f"Import failed: {exc}", file=sys.stderr)
            return 2
        print(json.dumps({"file": downloaded.as_posix()}, indent=2))
        return 0

    if args.command == "search-urls":
        from .search_urls import search_tracks

        try:
            results = search_tracks(args.query, source=args.source, limit=args.limit)
        except (RuntimeError, ValueError) as exc:
            print(f"Search failed: {exc}", file=sys.stderr)
            return 2
        print(json.dumps(results, ensure_ascii=False, indent=2))
        return 0

    if args.command == "expand-url":
        from .import_url import expand_url

        try:
            payload = expand_url(
                args.url,
                limit=args.limit,
                cookies_from_browser=args.cookies_from_browser,
            )
        except (RuntimeError, ValueError) as exc:
            print(f"Expand failed: {exc}", file=sys.stderr)
            return 2
        print(json.dumps(payload, ensure_ascii=False, indent=2))
        return 0

    parser.print_help()
    return 1
