#!/bin/zsh
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
RUNTIME_DIR="${GSS_RUNTIME_DIR:-${ROOT_DIR}/runtime}"

if [[ ! -x "${RUNTIME_DIR}/bin/python3" ]]; then
  echo "Runtime missing. Run ./scripts/build_macos.sh first."
  exit 1
fi

source "${RUNTIME_DIR}/bin/activate"
python -m pip install -r "${ROOT_DIR}/requirements.txt"

SITE_PACKAGES_DIR="$("${RUNTIME_DIR}/bin/python3" -c 'import site; print(site.getsitepackages()[0])')"
mkdir -p "${SITE_PACKAGES_DIR}"
printf "%s\n" "${ROOT_DIR}/python" > "${SITE_PACKAGES_DIR}/guitar_stem_split_local.pth"

echo "Runtime is ready under ${RUNTIME_DIR}"
