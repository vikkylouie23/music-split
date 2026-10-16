from __future__ import annotations

from typing import Any

from .import_url import default_http_headers

SUPPORTED_SOURCES = ("youtube", "bilibili")


def search_tracks(query: str, *, source: str = "youtube", limit: int = 8) -> list[dict[str, Any]]:
    """Search YouTube or Bilibili via yt-dlp's search pseudo-URLs (metadata only, no download)."""
    try:
        import yt_dlp
    except ImportError as exc:
        raise RuntimeError("yt-dlp is not installed. Install it with: python -m pip install yt-dlp") from exc

    cleaned = query.strip()
    if not cleaned:
        return []
    if source not in SUPPORTED_SOURCES:
        raise ValueError(f"Unsupported search source: {source}")

    bounded_limit = max(1, min(int(limit), 25))
    target = f"{'yt' if source == 'youtube' else 'bili'}search{bounded_limit}:{cleaned}"
    options = {
        "quiet": True,
        "no_warnings": True,
        "skip_download": True,
        "extract_flat": True,
        "noplaylist": True,
    }
    if source == "bilibili":
        # Bilibili returns HTTP 412 without browser-like headers.
        options["http_headers"] = default_http_headers("https://www.bilibili.com/")

    with yt_dlp.YoutubeDL(options) as ydl:
        info = ydl.extract_info(target, download=False)

        entries = [entry for entry in (info or {}).get("entries") or [] if isinstance(entry, dict)]
        if source == "bilibili":
            # Flat bilibili search entries only carry ids/urls; resolve titles lazily.
            for entry in entries:
                entry_url = str(entry.get("webpage_url") or entry.get("url") or "")
                if not entry_url.startswith("http"):
                    continue
                try:
                    raw = ydl.extract_info(entry_url, download=False, process=False)
                    if isinstance(raw, dict):
                        entry.setdefault("title", raw.get("title"))
                        entry.setdefault("uploader", raw.get("uploader"))
                except Exception:
                    continue

    results: list[dict[str, Any]] = []
    for entry in entries:
        video_id = str(entry.get("id") or "")
        url = str(entry.get("webpage_url") or entry.get("url") or "")
        if not url.startswith("http") and video_id:
            if source == "youtube":
                url = f"https://www.youtube.com/watch?v={video_id}"
            else:
                url = f"https://www.bilibili.com/video/{video_id}"
        if not url.startswith("http"):
            continue
        if url.startswith("http://www.bilibili.com"):
            url = "https://" + url[len("http://") :]

        duration = entry.get("duration")
        results.append(
            {
                "id": video_id,
                "title": str(entry.get("title") or video_id or url),
                "url": url,
                "uploader": str(entry.get("uploader") or entry.get("channel") or ""),
                "duration_seconds": float(duration) if isinstance(duration, (int, float)) else None,
                "source": source,
            }
        )
    return results
