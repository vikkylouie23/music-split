#!/bin/zsh
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
BUILD_DIR="${GSS_BUILD_DIR:-${ROOT_DIR}/plugin_build}"
RUNTIME_DIR="${GSS_RUNTIME_DIR:-${ROOT_DIR}/runtime}"
PYTHON_BIN="${RUNTIME_DIR}/bin/python3"
USER_CMAKE_ARGS=("$@")

# Ensures a relocatable python-build-standalone runtime with all backend deps.
zsh "${ROOT_DIR}/scripts/package_runtime.sh"

if ! "${PYTHON_BIN}" -m pip show cmake >/dev/null 2>&1; then
  "${PYTHON_BIN}" -m pip install cmake
fi

mkdir -p "${BUILD_DIR}"

if command -v cmake >/dev/null 2>&1; then
  CMAKE_BIN="$(command -v cmake)"
else
  CMAKE_BIN="${RUNTIME_DIR}/bin/cmake"
fi

cmake_args=("${USER_CMAKE_ARGS[@]}")
cmake_args+=("-DGSS_RUNTIME_DIR=${RUNTIME_DIR}")
"${CMAKE_BIN}" -S "${ROOT_DIR}" -B "${BUILD_DIR}" "${cmake_args[@]}"
"${CMAKE_BIN}" --build "${BUILD_DIR}" --config Release

echo ""
echo "Build finished."
echo "Build directory: ${BUILD_DIR}"
echo "Runtime directory: ${RUNTIME_DIR}"
echo "Standalone app: ${BUILD_DIR}/GuitarStemSplit_artefacts/Standalone/Guitar Stem Split.app"
echo "Standalone-only build configured."
