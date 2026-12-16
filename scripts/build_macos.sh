#!/bin/zsh
# The full macOS build shares the standalone runtime and configuration.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
build="${GSS_BUILD_DIR:-$root/plugin_build/verified}"
runtime="${GSS_RUNTIME_DIR:-$root/runtime}"
zsh "$root/scripts/build_standalone.sh" "$@"
cmake_bin="$(command -v cmake || echo "$runtime/bin/cmake")"
"$cmake_bin" --build "$build" --config Release --target GuitarStemSplit_All
release="$build/GuitarStemSplit_artefacts/Release"
/usr/bin/python3 -B "$root/scripts/verify_bundle.py" \
  "$release/VST3/Guitar Stem Split.vst3" "$release/AU/Guitar Stem Split.component"
echo "Local builds verified in $release"
