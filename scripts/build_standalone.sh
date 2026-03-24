#!/bin/zsh
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
exec zsh "${ROOT_DIR}/scripts/build_macos.sh" --standalone-only "$@"
