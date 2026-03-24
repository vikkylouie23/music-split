#!/bin/zsh
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
RUNTIME_DIR="${GSS_RUNTIME_DIR:-${ROOT_DIR}/runtime}"
PYTHON_BIN="${RUNTIME_DIR}/bin/python"

if [[ ! -x "${PYTHON_BIN}" ]]; then
  echo "Runtime missing. Run ./scripts/build_macos.sh first."
  exit 1
fi

cd "${ROOT_DIR}"
PYTHONDONTWRITEBYTECODE=1 PYTHONPATH=python "${PYTHON_BIN}" -m unittest discover -s tests -p 'test_*.py'
