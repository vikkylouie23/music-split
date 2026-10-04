#!/bin/zsh
# Builds a relocatable Python runtime for bundling into the standalone app.
#
# Uses a python-build-standalone (PBS) install-only distribution instead of a
# virtualenv: venvs symlink to the creating interpreter and carry absolute
# paths, so an app bundle with a venv breaks on every other machine. PBS
# distributions are designed to be copied.
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
RUNTIME_DIR="${GSS_RUNTIME_DIR:-${ROOT_DIR}/runtime}"
PBS_RELEASE="${GSS_PBS_RELEASE:-20261003}"
PBS_PYTHON_VERSION="${GSS_PYTHON_VERSION:-3.12.15}"
# python-build-standalone no longer publishes universal2 darwin builds; the
# runtime is arch-specific, matching the machine that packages the app.
case "$(uname -m)" in
  arm64) PBS_ARCH="aarch64" ;;
  *) PBS_ARCH="$(uname -m)" ;;
esac
PBS_VARIANT="${PBS_ARCH}-apple-darwin-install_only_stripped"
PBS_TARBALL="cpython-${PBS_PYTHON_VERSION}+${PBS_RELEASE}-${PBS_VARIANT}.tar.gz"
PBS_URL="https://github.com/indygreg/python-build-standalone/releases/download/${PBS_RELEASE}/${PBS_TARBALL}"

install_python_build_standalone() {
  local workdir
  workdir="$(mktemp -d)"

  echo "Downloading ${PBS_URL}"
  curl -fSL --progress-bar -o "${workdir}/python.tar.gz" "${PBS_URL}"
  tar -xzf "${workdir}/python.tar.gz" -C "${workdir}"

  rm -rf "${RUNTIME_DIR}"
  mkdir -p "${RUNTIME_DIR}"
  mv "${workdir}/python/"* "${RUNTIME_DIR}/"
  rm -rf "${workdir}"

  "${RUNTIME_DIR}/bin/python3" --version
}

if [[ -f "${RUNTIME_DIR}/pyvenv.cfg" ]]; then
  echo "Runtime at ${RUNTIME_DIR} is a virtualenv and is not relocatable; rebuilding with python-build-standalone." >&2
  install_python_build_standalone
elif [[ ! -x "${RUNTIME_DIR}/bin/python3" ]]; then
  install_python_build_standalone
fi

"${RUNTIME_DIR}/bin/python3" -m pip install --upgrade -r "${ROOT_DIR}/requirements.txt"

echo "Runtime is ready under ${RUNTIME_DIR}"
