#!/bin/zsh
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
BUILD_DIR="${GSS_BUILD_DIR:-${ROOT_DIR}/plugin_build}"
RUNTIME_DIR="${GSS_RUNTIME_DIR:-${ROOT_DIR}/runtime}"
ARTIFACTS_DIR="${GSS_ARTIFACTS_DIR:-${ROOT_DIR}/artifacts}"

usage() {
  cat <<EOF
Usage: zsh ./scripts/clean_generated.sh [--build] [--runtime] [--artifacts] [--repro-artifacts] [--all]

Options:
  --build            Remove the configured build directory (${BUILD_DIR})
  --runtime          Remove the configured runtime directory (${RUNTIME_DIR})
  --artifacts        Remove the configured artifacts directory (${ARTIFACTS_DIR})
  --repro-artifacts  Remove only artifacts/repro_* directories under ${ARTIFACTS_DIR}
  --all              Equivalent to --build --runtime --artifacts
  --help             Show this message
EOF
}

remove_dir() {
  local target="$1"

  if [[ -z "${target}" || "${target}" == "/" || "${target}" == "${ROOT_DIR}" ]]; then
    echo "Refusing to remove unsafe path: ${target}"
    exit 1
  fi

  if [[ -e "${target}" ]]; then
    rm -rf "${target}"
    echo "Removed ${target}"
  else
    echo "Skipped missing ${target}"
  fi
}

remove_repro_artifacts() {
  if [[ ! -d "${ARTIFACTS_DIR}" ]]; then
    echo "Skipped missing ${ARTIFACTS_DIR}"
    return
  fi

  local found=0
  for target in "${ARTIFACTS_DIR}"/repro_*; do
    if [[ -e "${target}" ]]; then
      found=1
      remove_dir "${target}"
    fi
  done

  if [[ "${found}" -eq 0 ]]; then
    echo "No repro artifacts found under ${ARTIFACTS_DIR}"
  fi
}

if [[ $# -eq 0 ]]; then
  usage
  exit 1
fi

for arg in "$@"; do
  case "${arg}" in
    --build)
      remove_dir "${BUILD_DIR}"
      ;;
    --runtime)
      remove_dir "${RUNTIME_DIR}"
      ;;
    --artifacts)
      remove_dir "${ARTIFACTS_DIR}"
      ;;
    --repro-artifacts)
      remove_repro_artifacts
      ;;
    --all)
      remove_dir "${BUILD_DIR}"
      remove_dir "${RUNTIME_DIR}"
      remove_dir "${ARTIFACTS_DIR}"
      ;;
    --help)
      usage
      exit 0
      ;;
    *)
      echo "Unknown option: ${arg}"
      usage
      exit 1
      ;;
  esac
done
