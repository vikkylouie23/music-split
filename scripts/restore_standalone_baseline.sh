#!/bin/zsh
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
TAG="standalone-baseline-2026-03-24"
STAMP="$(date +%Y%m%d-%H%M%S)"
BRANCH="${1:-restore/${TAG}-${STAMP}}"

cd "${ROOT_DIR}"

if ! git rev-parse --is-inside-work-tree >/dev/null 2>&1; then
  echo "This restore script requires the project to be a git repository."
  exit 1
fi

if [[ -n "$(git status --porcelain --untracked-files=no)" ]]; then
  echo "Tracked changes are present. Commit or stash them before restoring the baseline."
  exit 1
fi

git switch -c "${BRANCH}" "${TAG}"

echo "Checked out ${TAG} into branch ${BRANCH}"
echo "Rebuild with: zsh ./scripts/build_standalone.sh"
