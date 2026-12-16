from __future__ import annotations

import os
import shutil
import tempfile
from pathlib import Path

SHORT_LINK_HOSTS = {"b23.tv", "www.b23.tv"}
BROWSER_USER_AGENT = (
    "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/537.36 "
    "(KHTML, like Gecko) Chrome/126.0 Safari/537.36"
)


def default_http_headers(url: str) -> dict[str, str]:
    """Browser-like headers; bilibili rejects requests without them (HTTP 412)."""
    headers = {"User-Agent": BROWSER_USER_AGENT}
    if "bilibili.com" in url or "b23.tv" in url:
        headers["Referer"] = "https://www.bilibili.com/"
    return headers


def resolve_short_url(url: str, *, timeout_seconds: float = 10.0) -> str:
    """Resolve bilibili's b23.tv short links to the canonical video URL.

    Falls back to the original URL when the redirect cannot be resolved (the
    importer will surface yt-dlp's own error in that case).
    """
    try:
        from urllib.parse import urlparse

        host = (urlparse(url).hostname or "").lower()
        if host not in SHORT_LINK_HOSTS:
            return url

        import requests

        response = requests.get(url, allow_redirects=True, timeout=timeout_seconds, headers={"User-Agent": "Mozilla/5.0"})
        final_url = str(response.url)
        return final_url if final_url.startswith("http") else url
    except Exception:
        return url


def expand_url(
    url: str,
    *,
    limit: int = 50,
    cookies_from_browser: str | None = None,
) -> dict[str, object]:
    """List the playable entries behind a URL (playlist, album, bilibili multi-P, ...).

    Returns {"is_playlist": bool, "entries": [{"id", "title", "url", "uploader"}]}.
    Metadata only; nothing is downloaded.
    """
    try:
        import yt_dlp
    except ImportError as exc:
        raise RuntimeError("yt-dlp is not installed. Install it with: python -m pip install yt-dlp") from exc

    resolved_url = resolve_short_url(url)
    bounded_limit = max(1, min(int(limit), 200))
    options: dict[str, object] = {
        "quiet": True,
        "no_warnings": True,
        "skip_download": True,
        "extract_flat": True,
        "playlistend": bounded_limit,
        "http_headers": default_http_headers(resolved_url),
    }
    if cookies_from_browser:
        options["cookiesfrombrowser"] = tuple(cookies_from_browser.split(":"))

    with yt_dlp.YoutubeDL(options) as ydl:
        info = ydl.extract_info(resolved_url, download=False)

    if not isinstance(info, dict):
        raise RuntimeError(f"Unable to inspect {url}.")

    raw_entries = info.get("entries")
    is_playlist = isinstance(raw_entries, (list, tuple)) or str(info.get("_type") or "") == "playlist"

    entries: list[dict[str, str]] = []
    if is_playlist and raw_entries:
        for entry in raw_entries:
            if not isinstance(entry, dict):
                continue
            entry_url = str(entry.get("webpage_url") or entry.get("url") or "")
            if not entry_url.startswith("http"):
                continue
            entries.append(
                {
                    "id": str(entry.get("id") or ""),
                    "title": str(entry.get("title") or ""),
                    "url": entry_url,
                    "uploader": str(entry.get("uploader") or entry.get("channel") or ""),
                }
            )
    else:
        single_url = str(info.get("webpage_url") or resolved_url)
        entries.append(
            {
                "id": str(info.get("id") or ""),
                "title": str(info.get("title") or ""),
                "url": single_url,
                "uploader": str(info.get("uploader") or info.get("channel") or ""),
            }
        )
        is_playlist = False

    return {"is_playlist": is_playlist, "entries": entries}


def download_audio_from_url(
    url: str,
    output_dir: Path,
    *,
    audio_format: str = "mp3",
    convert: bool = True,
    cookies_from_browser: str | None = None,
    quiet: bool = True,
) -> Path:
    """Download a single track's audio via yt-dlp.

    Legal note: only import content you have the rights to process. The downloader
    respects `noplaylist` and only fetches audio; it is an explicit, opt-in import.

    With `convert=True` the downloaded stream is transcoded to `audio_format` with
    ffmpeg (required). With `convert=False` the best audio stream is kept as-is.

    `cookies_from_browser` accepts values like "safari", "chrome", or "chrome:Profile 1"
    and lets yt-dlp reuse a browser session for login-required content (bilibili,
    members-only YouTube videos, ...).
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
        "quiet": quiet,
        "no_warnings": quiet,
        "noprogress": quiet,
        "noplaylist": True,
        "restrictfilenames": False,
    }
    if cookies_from_browser:
        options["cookiesfrombrowser"] = tuple(cookies_from_browser.split(":"))
    if convert:
        ffmpeg = shutil.which("ffmpeg") or shutil.which("ffmpeg", path="/opt/homebrew/bin:/usr/local/bin")
        if ffmpeg is None:
            raise RuntimeError(
                f"ffmpeg is required to convert the imported audio to {audio_format.upper()}. "
                "Install it with: brew install ffmpeg (or use --keep-original to download the source audio unchanged)."
            )
        options["ffmpeg_location"] = ffmpeg
        options["postprocessors"] = [
            {
                "key": "FFmpegExtractAudio",
                "preferredcodec": audio_format,
                "preferredquality": "192" if audio_format == "mp3" else "0",
            }
        ]

    resolved_url = resolve_short_url(url)
    options["http_headers"] = default_http_headers(resolved_url)
    # yt-dlp may preserve server timestamps, so newest-in-directory is not a valid identity.
    # Keep partial files and any postprocessing intermediates private to this request.
    finished: list[str] = []
    options["post_hooks"] = [finished.append]
    with tempfile.TemporaryDirectory(prefix=".gss-import-", dir=output_dir) as scratch:
        folder = Path(scratch)
        # Limit metadata in bytes, never trim the absolute parent directory.
        options["outtmpl"] = str(folder).replace("%", "%%") + "/%(title).120B [%(id).40B].%(ext)s"
        with yt_dlp.YoutubeDL(options) as ydl:
            info = ydl.extract_info(resolved_url, download=True)

        if not isinstance(info, dict):
            raise RuntimeError("yt-dlp did not return a download result.")
        if "entries" in info:
            info = next((entry for entry in info["entries"] or [] if isinstance(entry, dict)), {})
        for item in info.get("requested_downloads") or [info]:
            if isinstance(item, dict) and item.get("filepath"):
                finished.append(item["filepath"])

        candidates = [
            path for path in folder.iterdir()
            if path.is_file() and not path.is_symlink() and path.stat().st_size
            and (path.suffix.lower() == "." + audio_format if convert
                 else path.suffix.lower() not in {".part", ".ytdl", ".json", ".tmp"})
        ]
        reported = {Path(name).resolve() for name in finished}
        matched = [path for path in candidates if path.resolve() in reported]
        if len(matched) == 1:
            candidates = matched
        if len(candidates) != 1:
            raise RuntimeError("yt-dlp did not produce one identifiable audio file for this URL.")

        source = candidates[0]
        # Reserve a new name even on volumes without hard link support (e.g. exFAT).
        destination = output_dir / source.name
        index = 1
        while True:
            try:
                destination.touch(exist_ok=False)
                break
            except FileExistsError:
                index += 1
                destination = output_dir / f"{source.stem} ({index}){source.suffix}"
        try:
            os.replace(source, destination)
            return destination
        except OSError:
            destination.unlink(missing_ok=True)
            raise
