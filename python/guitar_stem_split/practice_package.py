from __future__ import annotations

import json
from dataclasses import asdict
from pathlib import Path
from typing import Any

import torch

from .audio_io import load_audio, save_audio
from .config import SUPPORTED_INPUT_SUFFIXES

DEFAULT_TARGET = "guitar"

PLAYER_TEMPLATE = """<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>__PACKAGE_TITLE__</title>
<style>
  :root { color-scheme: dark; }
  body { margin: 0; font-family: -apple-system, "SF Pro Text", Inter, system-ui, sans-serif;
         background: #0b0f14; color: #e8edf3; display: flex; flex-direction: column; min-height: 100vh; }
  header { padding: 18px 22px 8px; }
  h1 { font-size: 17px; font-weight: 600; margin: 0 0 2px; }
  .sub { font-size: 12px; color: #8a97a5; }
  main { flex: 1; padding: 8px 22px 16px; }
  .tracks { display: flex; flex-direction: column; gap: 8px; }
  .track { display: flex; align-items: center; gap: 10px; background: #111821; border: 1px solid #1d2836;
           border-radius: 10px; padding: 10px 12px; }
  .track.on { border-color: #4f87c7; }
  .track button { width: 62px; padding: 6px 0; border: 0; border-radius: 7px; background: #263447;
                  color: #dfe7f0; font-size: 12px; cursor: pointer; }
  .track.on button { background: #3b6ea5; }
  .track .name { width: 110px; font-size: 13px; }
  .track input[type=range] { flex: 1; accent-color: #4f87c7; }
  .transport { display: flex; gap: 10px; align-items: center; margin: 14px 0; }
  .transport .cta { padding: 10px 22px; border: 0; border-radius: 9px; background: #3b6ea5; color: white;
                    font-size: 14px; cursor: pointer; }
  .transport .minor { background: #1c2836; }
  .transport label { font-size: 12px; color: #8a97a5; }
  .transport input[type=range] { width: 170px; accent-color: #4f87c7; }
  .speed-val { font-size: 12px; color: #c7d2de; width: 44px; }
  .loop-flag { font-size: 12px; color: #e2b95c; min-width: 86px; text-align: right; }
</style>
</head>
<body>
<header>
  <h1>__PACKAGE_TITLE__</h1>
  <div class="sub">Practice package · open this file by double-clicking it. Files must stay in this folder.</div>
</header>
<main>
  <div class="tracks" id="tracks"></div>
  <div class="transport">
    <button class="cta" id="playPause">Play</button>
    <button class="cta minor" id="stop">Stop</button>
    <button class="cta minor" id="markA">A</button>
    <button class="cta minor" id="markB">B</button>
    <label>Speed</label>
    <input type="range" id="speed" min="35" max="100" value="100" step="1">
    <span class="speed-val" id="speedVal">100%</span>
    <span class="loop-flag" id="loopFlag"></span>
  </div>
  <div class="sub" id="time">0:00</div>
</main>
<script>
const TRACKS = __TRACKS_JSON__;
const tracks = [];
const audioContext = new (window.AudioContext || window.webkitAudioContext)();
let loopA = null, loopB = null, syncTimer = null;

function buildTrack (definition) {
  const audio = new Audio (definition.src);
  audio.preload = "auto";
  let gainNode = null;
  try {
    const sourceNode = audioContext.createMediaElementSource (audio);
    gainNode = audioContext.createGain();
    sourceNode.connect (gainNode).connect (audioContext.destination);
    audio.preservesPitch = true;
  } catch (e) {
    gainNode = null;
  }
  return { definition, audio, gainNode, on: definition.defaultOn };
}

function renderTracks() {
  const container = document.getElementById ("tracks");
  container.innerHTML = "";
  for (const track of tracks) {
    const row = document.createElement ("div");
    row.className = "track" + (track.on ? " on" : "");
    const button = document.createElement ("button");
    button.textContent = track.on ? "On" : "Off";
    const name = document.createElement ("div");
    name.className = "name";
    name.textContent = track.definition.name;
    const volume = document.createElement ("input");
    volume.type = "range"; volume.min = 0; volume.max = 100; volume.value = 100;
    button.onclick = () => toggle (track);
    volume.oninput = () => {
      if (track.gainNode) track.gainNode.gain.value = Number (volume.value) / 100;
      track.audio.volume = Number (volume.value) / 100;
    };
    row.append (button, name, volume);
    container.appendChild (row);
    if (track.on) track.audio.play().catch (() => {});
  }
}

function toggle (track) {
  track.on = ! track.on;
  if (track.on) track.audio.play().catch (() => {});
  else track.audio.pause();
  renderTracks();
  syncAll();
}

function syncAll() {
  const leader = tracks.find ((t) => t.on);
  const position = leader ? leader.audio.currentTime : 0;
  for (const track of tracks)
    if (track.on && track.audio !== leader) {
      if (Math.abs (track.audio.currentTime - position) > 0.08) track.audio.currentTime = position;
      if (leader && ! leader.audio.paused && track.audio.paused) track.audio.play().catch (() => {});
      if (leader && leader.audio.paused && ! track.audio.paused) track.audio.pause();
    }
  document.getElementById ("time").textContent = formatTime (position);
}

function formatTime (seconds) {
  const s = Math.floor (seconds % 60), m = Math.floor (seconds / 60);
  return m + ":" + String (s).padStart (2, "0");
}

document.getElementById ("playPause").onclick = () => {
  const anyOn = tracks.some ((t) => t.on);
  if (! anyOn) return;
  const leader = tracks.find ((t) => t.on);
  if (leader.audio.paused) { leader.audio.play(); document.getElementById ("playPause").textContent = "Pause"; }
  else { leader.audio.pause(); document.getElementById ("playPause").textContent = "Play"; }
  syncAll();
};
document.getElementById ("stop").onclick = () => {
  for (const track of tracks) { track.audio.pause(); track.audio.currentTime = 0; }
  document.getElementById ("playPause").textContent = "Play";
  syncAll();
};
document.getElementById ("markA").onclick = () => setLoopA (currentLeader().audio.currentTime);
document.getElementById ("markB").onclick = () => setLoopB (currentLeader().audio.currentTime);
document.getElementById ("speed").oninput = (event) => {
  const percent = Number (event.target.value);
  document.getElementById ("speedVal").textContent = percent + "%";
  const rate = percent / 100;
  for (const track of tracks) {
    track.audio.playbackRate = rate;
    if (track.audio.preservesPitch) track.audio.preservesPitch = true;
  }
};
function currentLeader() { return tracks.find ((t) => t.on) || tracks[0]; }
function setLoopA (time) { loopA = time; updateLoop(); }
function setLoopB (time) { loopB = time; updateLoop(); }
function updateLoop() {
  const flag = document.getElementById ("loopFlag");
  if (loopA === null || loopB === null) { flag.textContent = ""; return; }
  const start = Math.min (loopA, loopB), end = Math.max (loopA, loopB);
  flag.textContent = "A-B " + formatTime (start) + " – " + formatTime (end);
  clearInterval (syncTimer);
  syncTimer = setInterval (() => {
    for (const track of tracks)
      if (track.on && track.audio.currentTime >= end) track.audio.currentTime = start;
  }, 100);
}

TRACKS.forEach ((definition) => tracks.push (buildTrack (definition)));
renderTracks();
syncAll();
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


def _encode(file_like: Path | str) -> str:
    return str(file_like)


def build_backing(stems: dict[str, Path], exclude: str, output_file: Path, *, sample_rate: int = 44_100, bitrate: int = 192) -> None:
    mix = None
    for name, path in stems.items():
        if name == exclude:
            continue
        audio, sr = load_audio(Path(path), sample_rate)
        mix = audio if mix is None else mix + audio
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
    if not isinstance(stems_raw, dict) or target not in stems_raw:
        raise ValueError(f"Manifest has no '{target}' stem; available stems: {sorted(stems_raw)}")
    stems = {str(name): Path(path) for name, path in stems_raw.items()}

    input_file = Path(manifest["input_file"])
    package_name = f"{input_file.stem}.{target}.practice-package"
    package_dir = (output_dir or manifest_path.parent / package_name).resolve()
    package_dir.mkdir(parents=True, exist_ok=True)

    exported: dict[str, str] = {}
    sample_rate = 44_100
    suffix = f".{output_format}"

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

    guitar_detail = manifest.get("guitar_detail", {})
    if target == "guitar" and isinstance(guitar_detail, dict):
        for name in ("lead_guitar", "rhythm_guitar"):
            path = guitar_detail.get(name)
            if not path:
                continue
            detail_file = package_dir / f"{input_file.stem}.{name}{suffix}"
            detail_audio, detail_sr = load_audio(Path(path), sample_rate)
            save_audio(detail_file, detail_audio, detail_sr, bitrate)
            exported[name] = detail_file.name

    tracks = [
        {"name": name, "src": file_name, "defaultOn": name in {"original", "guitar"}}
        for name, file_name in exported.items()
    ]
    player_html = PLAYER_TEMPLATE.replace("__PACKAGE_TITLE__", f"{input_file.stem} · {target} practice package")
    player_html = player_html.replace("__TRACKS_JSON__", json.dumps(tracks))
    player_path = package_dir / "player.html"
    player_path.write_text(player_html, encoding="utf-8")

    package_manifest = {
        "target": target,
        "input_file": input_file.as_posix(),
        "source_manifest": manifest_path.as_posix(),
        "files": exported,
        "player": player_path.name,
        "format": output_format,
        "bitrate_kbps": bitrate,
    }
    (package_dir / "package.json").write_text(json.dumps(package_manifest, indent=2), encoding="utf-8")
    return package_manifest
