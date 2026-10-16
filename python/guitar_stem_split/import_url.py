from __future__ import annotations

import shutil
from pathlib import Path


def download_audio_from_url(
    url: str,
    output_dir: Path,
    *,
    audio_format: str = "mp3",
    convert: bool = True,
    quiet: bool = True,
) -> Path:
    """Download a single track's audio via yt-dlp.

    Legal note: only import content you have the rights to process. The downloader
    respects `noplaylist` and only fetches audio; it is an explicit, opt-in import.

    With `convert=True` the downloaded stream is transcoded to `audio_format` with
    ffmpeg (required). With `convert=False` the best audio stream is kept as-is.
    """
    try:
        import yt_dlp
    except ImportError as exc:
        raise RuntimeError(
            "yt-dlp is not installed. Install it with: python -m pip install yt-dlp"
        ) from exc

    output_dir.mkdir(parents=True, exist_ok=True)
    options: dict[str, object] = {
        "format": "bestaudio[ext=m4a]/bestaudio/best",
        "outtmpl": str(output_dir / "%(title)s.%(ext)s"),
        "quiet": quiet,
        "no_warnings": quiet,
        "noprogress": quiet,
        "noplaylist": True,
        "restrictfilenames": True,
    }
    if convert:
        if shutil.which("ffmpeg") is None:
            raise RuntimeError(
                f"ffmpeg is required to convert the imported audio to {audio_format.upper()}. "
                "Install it with: brew install ffmpeg (or use --keep-original to download the source audio unchanged)."
            )
        options["postprocessors"] = [
            {
                "key": "FFmpegExtractAudio",
                "preferredcodec": audio_format,
                "preferredquality": "192" if audio_format == "mp3" else "0",
            }
        ]

    with yt_dlp.YoutubeDL(options) as ydl:
        info = ydl.extract_info(url, download=True)

    if "entries" in info:
        first = info["entries"][0]
        info = first if isinstance(first, dict) else {}

    title = str(info.get("title") or "download")
    if convert:
        # Postprocessing swaps the container extension, e.g. m4a -> mp3.
        candidate = output_dir / (title + "." + audio_format)
        if candidate.exists():
            return candidate

    candidates = sorted(
        (path for path in output_dir.iterdir() if path.is_file()),
        key=lambda path: path.stat().st_mtime,
        reverse=True,
    )
    if convert:
        for path in candidates:
            if path.suffix.lower() == f".{audio_format}":
                return path
    if candidates:
        return candidates[0]
    raise RuntimeError(f"yt-dlp finished but no output file appeared in {output_dir}.")
