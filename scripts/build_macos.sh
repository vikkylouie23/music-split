#!/bin/zsh
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
BUILD_DIR="${GSS_BUILD_DIR:-${ROOT_DIR}/plugin_build}"
RUNTIME_DIR="${GSS_RUNTIME_DIR:-${ROOT_DIR}/runtime}"
PYTHON_BIN="${RUNTIME_DIR}/bin/python3"
USER_CMAKE_ARGS=("$@")

if [[ ! -x "${PYTHON_BIN}" ]]; then
  /usr/bin/python3 -m venv "${RUNTIME_DIR}"
fi

source "${RUNTIME_DIR}/bin/activate"

if ! python -m pip show pip >/dev/null 2>&1; then
  python -m ensurepip --upgrade
fi

if ! python -m pip show cmake >/dev/null 2>&1; then
  python -m pip install cmake
fi

python -m pip install -r "${ROOT_DIR}/requirements.txt"

SITE_PACKAGES_DIR="$("${PYTHON_BIN}" -c 'import site; print(site.getsitepackages()[0])')"
mkdir -p "${SITE_PACKAGES_DIR}"
printf "%s\n" "${ROOT_DIR}/python" > "${SITE_PACKAGES_DIR}/guitar_stem_split_local.pth"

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
