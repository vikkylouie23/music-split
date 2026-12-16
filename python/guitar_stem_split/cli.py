from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

from .config import AppConfig
from .jobs import MODEL_PRESET_MEL_BAND_ROFORMER_GUITAR, apply_model_preset as resolve_preset_options, build_config, execute_job
from .status import PipelineCancelledError

# Heavy deps (pipeline -> torch stack, mvsep_api -> requests) are imported
# inside the commands that need them so lightweight commands (workspace-state,
# expand-url, search-urls) start without paying the model-import cost.

MODEL_PRESET_DEFAULT = "default"
DEFAULT_DEMUCS_MODEL = "htdemucs_6s"
DEFAULT_STEMS_BACKEND = "demucs"
DEFAULT_BS_ROFORMER_MODEL_TYPE = "bs_roformer"
DEFAULT_GUITAR_SPLITTER = "local"
DEFAULT_PROCESS_MODE = "stems-only"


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
    separate.add_argument("--job-id", help="Optional unique ID shared with the app.")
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
    payload = vars(args).copy()
    resolve_preset_options(payload)
    build_config(payload, config)
    return payload["process_mode"], payload["guitar_splitter"]


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)

    if args.command == "separate":
        payload = dict(vars(args), one_click_preset=args.preset, mp3_bitrate_kbps=args.mp3_bitrate,
                       write_manifest=not args.no_manifest)
        try:
            result = execute_job(payload, status_file=args.status_file, log_file=args.log_file,
                                 manifest_file=args.manifest_file)
        except PipelineCancelledError:
            return 130
        except Exception as exc:
            print(f"Separation failed: {exc}", file=sys.stderr)
            return 1
        print(json.dumps({name: result[name] for name in ("job_id", "output_dir", "manifest_file")}))
        return 0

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
