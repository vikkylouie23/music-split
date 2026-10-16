from __future__ import annotations

import shutil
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
    resolved_url = resolve_short_url(url)
    options: dict[str, object] = {
        "format": "bestaudio[ext=m4a]/bestaudio/best",
        "outtmpl": str(output_dir / "%(title)s [%(id)s].%(ext)s"),
        "quiet": quiet,
        "no_warnings": quiet,
        "noprogress": quiet,
        "noplaylist": True,
        "restrictfilenames": True,
        "http_headers": default_http_headers(resolved_url),
    }
    if cookies_from_browser:
        options["cookiesfrombrowser"] = tuple(cookies_from_browser.split(":"))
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
        info = ydl.extract_info(resolved_url, download=True)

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
