#!/bin/zsh
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
BUILD_DIR="${GSS_BUILD_DIR:-${ROOT_DIR}/plugin_build/verified}"
RUNTIME_DIR="${GSS_RUNTIME_DIR:-${ROOT_DIR}/runtime}"
if [[ ! -x "${RUNTIME_DIR}/bin/python3" ]]; then
  zsh "${ROOT_DIR}/scripts/package_runtime.sh"
fi
if [[ -f "${RUNTIME_DIR}/pyvenv.cfg" ]]; then
  echo "Use a relocatable runtime. Set GSS_RUNTIME_DIR to a standalone Python installation." >&2
  exit 1
fi

CMAKE_BIN="$(command -v cmake || echo "${RUNTIME_DIR}/bin/cmake")"
if [[ ! -x "${CMAKE_BIN}" ]]; then
  echo "Install CMake 3.22+ before building." >&2
  exit 1
fi
cmake_args=()
if [[ -f "${ROOT_DIR}/plugin_build/_deps/juce-src/CMakeLists.txt" && ! -f "${BUILD_DIR}/CMakeCache.txt" ]]; then
  cmake_args+=("-DJUCE_DIR=${ROOT_DIR}/plugin_build/_deps/juce-src")
fi
"${CMAKE_BIN}" -S "${ROOT_DIR}" -B "${BUILD_DIR}" "${cmake_args[@]}" "$@" \
  "-DGSS_RUNTIME_DIR=${RUNTIME_DIR}" -DCMAKE_BUILD_TYPE=Release
"${CMAKE_BIN}" --build "${BUILD_DIR}" --config Release --target GuitarStemSplit_Standalone
/usr/bin/python3 -B "${ROOT_DIR}/scripts/verify_bundle.py" \
  "${BUILD_DIR}/GuitarStemSplit_artefacts/Release/Standalone/Guitar Stem Split.app"
