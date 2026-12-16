#!/bin/zsh
# Render the real editor and drive the bundled CLI and worker on synthetic audio.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
build="${GSS_BUILD_DIR:-$root/plugin_build/verified}"
app="$build/GuitarStemSplit_artefacts/Release/Standalone/Guitar Stem Split.app"
[[ -d "$app" && -x "$build/gss_ui_snapshot" ]] || {
  echo "Build the standalone and gss_ui_snapshot targets first." >&2
  exit 1
}
work="$(mktemp -d "${TMPDIR:-/tmp}/gss-workstation.XXXXXXXX")"
work="$(cd "$work" && pwd -P)"
echo "Snapshots and test libraries in $work"
testBundle="$work/Editor.app/Contents"
mkdir -p "$testBundle/MacOS" "$work/tmp"
cp "$build/gss_ui_snapshot" "$testBundle/MacOS/editor"
ln -s "$app/Contents/Resources" "$testBundle/Resources"
unset MVSEP_API_TOKEN GSS_DAEMON_PORT GSS_DAEMON_TOKEN
export HF_HUB_OFFLINE=1 PYTHONDONTWRITEBYTECODE=1 NUMBA_CACHE_DIR="$work/numba" TMPDIR="$work/tmp/"
run_editor_test() {
  local out="$work/$1"
  shift
  mkdir -p "$out/home"
  HOME="$out/home" CFFIXED_USER_HOME="$out/home" "$testBundle/MacOS/editor" "$out" 1 "$@"
}
export GSS_LANG=zh GSS_DISABLE_DAEMON=0
run_editor_test zh
GSS_LANG=en run_editor_test en
run_editor_test cancelled cancel
run_editor_test full full
run_editor_test mel guitar-only
GSS_DISABLE_DAEMON=1 run_editor_test direct stems-only private
echo "Workstation checks passed."
