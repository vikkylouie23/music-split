from __future__ import annotations

import json
from html import escape
from pathlib import Path
from typing import Any
from urllib.parse import quote

import torch

from .audio_io import load_audio, save_audio

DEFAULT_TARGET = "guitar"

PLAYER_TEMPLATE = """<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>__PACKAGE_TITLE__</title>
<style>
:root { color-scheme: dark; font: 16px/1.5 -apple-system, system-ui, sans-serif;
        background: #0b1116; color: #edf4f7; accent-color: #6de3d1; }
body { max-width: 760px; margin: 5vh auto; padding: 0 4vw; }
h1 { font-size: clamp(20px, 5vw, 30px); line-height: 1.25; overflow-wrap: anywhere; margin: .25em 0; }
small { color: #71d9cd; font-size: 12px; letter-spacing: .1em; font-weight: 650; }
p { margin: 6px 0 22px; color: #aebdca; font-size: 14px; }
button { color: inherit; font: inherit; border: 1px solid #435365; background: #19242f;
         padding: 6px 14px; min-height: 40px; border-radius: 8px; cursor: pointer; }
button:hover { border-color: #94efdf; }
button:disabled { opacity: .55; cursor: default; }
:focus-visible { outline: 3px solid #b1fcef; outline-offset: 3px; }
#playPause, button[aria-pressed=true] { color: #042522; background: #6de3d1; border-color: #6de3d1; }
#playPause { min-width: 92px; font-weight: 650; }
#tracks { background: #121c25; padding: 4px 16px; border-radius: 14px; }
.track, .row { display: flex; align-items: center; gap: 12px; }
.row { flex-wrap: wrap; margin-top: 18px; }
.track { padding: 11px 0; gap: 8px; }
.track + .track { border-top: 1px solid #293542; }
.track button { width: 145px; text-align: left; }
input { min-width: 50px; flex: 1; cursor: pointer; min-height: 30px; }
output { width: 54px; text-align: right; }
output, #time { font-variant-numeric: tabular-nums; color: #cedfe7; font-size: 14px; }
#loopFlag { color: #efd199; }
#status { color: #fec7a4; }
@media (max-width: 460px) { button { font-size: 14px; padding: 5px 8px; }
.track button { width: 105px; } .row { gap: 8px; } #playPause { min-width: 72px; } }
</style>
</head>
<body>
<main>
<small>GUITAR STEM SPLIT · OFFLINE PRACTICE</small>
<h1>__PACKAGE_TITLE__</h1>
<p>Switch parts or mix them together. Keep the audio files in this folder.</p>
<div id="tracks"></div>
<div class="row">
  <input id="seek" aria-label="Position" type="range" min="0" max="0" value="0" step="0.01" disabled>
  <span id="time">0:00 / 0:00</span>
</div>
<div class="row">
  <button id="playPause">Play</button>
  <button id="stop">Stop</button>
  <button id="markA">Set A</button>
  <button id="markB">Set B</button>
  <button id="clearLoop" disabled>Clear</button>
  <span id="loopFlag" role="status"></span>
</div>
<div class="row">
  <label for="speed">Speed</label>
  <input type="range" id="speed" min="35" max="100" value="100" step="1">
  <output id="speedVal" for="speed">100%</output>
</div>
<p id="status" role="alert"></p>
</main>
<script>
const TRACKS = __TRACKS_JSON__;
const el = id => document.getElementById(id);
const tracks = TRACKS.map(def => {
  const audio = new Audio(def.src);
  audio.preload = "auto";
  audio.preservesPitch = true;
  return { ...def, audio };
});
// A fixed clock keeps running when its channel is muted. Using media elements
// directly also supports local file playback without a Web Audio origin check.
const clock = tracks[0].audio;
let playing = false, generation = 0, loopA = null, loopB = null;

for (const [index, track] of tracks.entries()) {
  const row = document.createElement("div");
  row.className = "track";
  const toggle = document.createElement("button");
  toggle.textContent = track.name.replaceAll("_", " ").replace(/^./, ch => ch.toUpperCase());
  function enable(on) {
    track.audio.muted = !on;
    toggle.setAttribute("aria-pressed", String(on));
  }
  enable(track.defaultOn);
  toggle.onclick = () => enable(track.audio.muted);
  const volume = document.createElement("input");
  volume.type = "range";
  volume.id = "gain" + index;
  volume.value = 100;
  volume.setAttribute("aria-label", toggle.textContent + " volume");
  const value = document.createElement("output");
  value.setAttribute("for", volume.id);
  volume.oninput = () => {
    track.audio.volume = Number(volume.value) / 100;
    value.value = volume.value + "%";
  };
  volume.oninput();
  row.append(toggle, volume, value);
  el("tracks").append(row);
}

function stamp(t) {
  const s = Math.floor(t || 0);
  return Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0");
}
function updatePosition() {
  const duration = Number.isFinite(clock.duration) ? clock.duration : 0;
  el("seek").max = duration;
  el("seek").disabled = !duration;
  el("seek").value = clock.currentTime;
  el("time").textContent = stamp(clock.currentTime) + " / " + stamp(duration);
}
function seek(t) {
  for (const {audio} of tracks) audio.currentTime = t;
  updatePosition();
}
function pause() {
  generation++;
  playing = false;
  for (const {audio} of tracks) audio.pause();
  el("playPause").textContent = "Play";
  updatePosition();
}
function hasLoop() {
  return loopA !== null && loopB !== null && loopB - loopA >= 0.1;
}
async function play() {
  const request = ++generation;
  el("status").textContent = "";
  if (hasLoop() && (clock.currentTime >= loopB || clock.currentTime < loopA)) seek(loopA);
  else if (clock.ended || clock.currentTime >= clock.duration) seek(0);
  playing = true;
  el("playPause").textContent = "Pause";
  try {
    await Promise.all(tracks.map(({audio}) => audio.play()));
  } catch (error) {
    if (request !== generation) return;
    pause();
    const missing = tracks.find(t => t.audio.error);
    el("status").textContent = missing ? "Cannot open " + missing.name + ". Check the audio files."
                                      : "Playback failed. Press Play to retry.";
  }
}
function showLoop() {
  el("clearLoop").disabled = loopA === null && loopB === null;
  el("loopFlag").textContent = el("clearLoop").disabled ? "" :
    "A " + (loopA === null ? "—" : loopA.toFixed(2)) + " · B " + (loopB === null ? "—" : loopB.toFixed(2))
    + (hasLoop() ? " · Loop on" : "");
}
el("playPause").onclick = () => playing ? pause() : play();
el("stop").onclick = () => { pause(); seek(0); };
el("seek").oninput = e => seek(Number(e.target.value));
el("markA").onclick = () => {
  loopA = clock.currentTime;
  if (!hasLoop()) loopB = null;
  showLoop();
};
el("markB").onclick = () => {
  loopA ??= 0;
  loopB = clock.currentTime;
  if (loopB < loopA) [loopA, loopB] = [loopB, loopA];
  if (!hasLoop()) loopB = null;
  showLoop();
};
el("clearLoop").onclick = () => { loopA = loopB = null; showLoop(); };
el("speed").oninput = e => {
  el("speedVal").value = e.target.value + "%";
  for (const {audio} of tracks) audio.playbackRate = Number(e.target.value) / 100;
};
clock.onloadedmetadata = updatePosition;
clock.onended = () => {
  if (!playing) return;
  if (hasLoop()) { seek(loopA); play(); }
  else pause();
};
setInterval(() => {
  if (!playing || clock.seeking) return;
  if (hasLoop() && clock.currentTime >= loopB) seek(loopA);
  for (const {audio} of tracks) {
    if (!audio.seeking && !audio.ended && Math.abs(audio.currentTime - clock.currentTime) > 0.06)
      audio.currentTime = clock.currentTime;
  }
  updatePosition();
}, 40);
updatePosition();
</script>
</body>
</html>
"""


def load_manifest(manifest_path: Path) -> dict[str, Any]:
    with manifest_path.open("r", encoding="utf-8") as handle:
        data = json.load(handle)
    if not isinstance(data, dict):
        raise ValueError(f"Manifest at {manifest_path} is not a JSON object.")
    return data


def build_backing(stems: dict[str, Path], exclude: str, output_file: Path, *, sample_rate: int = 44_100, bitrate: int = 192) -> None:
    mix = None
    for name, path in stems.items():
        if name == exclude:
            continue
        audio, sr = load_audio(Path(path), sample_rate)
        if mix is None:
            mix = audio
        else:
            # Encoded stems may differ by codec padding at the tail.
            length = min(mix.shape[-1], audio.shape[-1])
            mix = mix[:, :length] + audio[:, :length]
    if mix is None:
        raise ValueError(f"No stems available to build a backing track for {exclude}.")
    save_audio(output_file, torch.clamp(mix, -1.0, 1.0), sample_rate, bitrate)


def build_practice_package(
    manifest_path: Path,
    *,
    output_dir: Path | None = None,
    target: str = DEFAULT_TARGET,
    output_format: str = "mp3",
    bitrate: int = 192,
    include_original: bool = True,
) -> dict[str, Any]:
    manifest = load_manifest(manifest_path)
    stems_raw = manifest.get("stems", {})
    if target not in {"guitar", "vocals", "drums", "bass", "piano", "other"} or output_format not in {"wav", "mp3", "flac"}:
        raise ValueError("Unsupported package target or format.")
    guitar_detail = manifest.get("guitar_detail", {})
    detail_only = (target == "guitar" and not stems_raw and isinstance(guitar_detail, dict)
                   and all(guitar_detail.get(name) for name in ("lead_guitar", "rhythm_guitar")))
    if not isinstance(stems_raw, dict):
        raise ValueError("Manifest stems must be an object.")
    if not detail_only and target not in stems_raw:
        raise ValueError(f"Manifest has no '{target}' stem; available stems: {sorted(stems_raw)}")
    stems = {str(name): Path(path) for name, path in stems_raw.items()}

    input_file = Path(manifest["input_file"])
    package_name = f"{input_file.stem}.{target}.practice-package"
    package_dir = (output_dir or manifest_path.parent / package_name).resolve()
    package_dir.mkdir(parents=True, exist_ok=True)
    # In particular, a second export with --no-original must never distribute
    # an original left behind by a previous run.
    if any(package_dir.iterdir()):
        raise FileExistsError("Choose an empty directory for the practice package.")

    exported: dict[str, str] = {}
    sample_rate = 44_100
    suffix = f".{output_format}"

    if not detail_only:
        guitar_audio, sample_rate = load_audio(stems[target], sample_rate)
        guitar_file = package_dir / f"{input_file.stem}.{target}{suffix}"
        save_audio(guitar_file, guitar_audio, sample_rate, bitrate)
        exported[target] = guitar_file.name

        backing_file = package_dir / f"{input_file.stem}.backing{suffix}"
        build_backing(stems, target, backing_file, sample_rate=sample_rate, bitrate=bitrate)
        exported["backing"] = backing_file.name

    if include_original and input_file.exists():
        original_file = package_dir / f"{input_file.stem}.original{suffix}"
        original_audio, original_sr = load_audio(input_file, sample_rate)
        save_audio(original_file, original_audio, original_sr, bitrate)
        exported["original"] = original_file.name

    if target == "guitar" and isinstance(guitar_detail, dict):
        for name in ("lead_guitar", "rhythm_guitar"):
            path = guitar_detail.get(name)
            if not path:
                continue
            detail_file = package_dir / f"{input_file.stem}.{name}{suffix}"
            detail_audio, detail_sr = load_audio(Path(path), sample_rate)
            save_audio(detail_file, detail_audio, detail_sr, bitrate)
            exported[name] = detail_file.name

    default_track = "lead_guitar" if detail_only else target
    tracks = [
        {"name": name, "src": quote(file_name), "defaultOn": name == default_track}
        for name, file_name in exported.items()
    ]
    player_html = PLAYER_TEMPLATE.replace("__PACKAGE_TITLE__", escape(f"{input_file.stem} · {target} practice package"))
    player_html = json.dumps(tracks).join(player_html.rsplit("__TRACKS_JSON__", 1))
    player_path = package_dir / "player.html"
    player_path.write_text(player_html, encoding="utf-8")

    package_manifest = {
        "target": target,
        "input_file": input_file.name,
        "files": exported,
        "player": player_path.name,
        "format": output_format,
        "bitrate_kbps": bitrate,
    }
    (package_dir / "package.json").write_text(json.dumps(package_manifest, indent=2), encoding="utf-8")
    return package_manifest
