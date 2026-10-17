#!/bin/zsh
# Assemble a source-and-app release for Guitar Stem Split (standalone only).
#
# What it does:
#   1. Verifies the Release build of the standalone app exists (build first:
#      zsh scripts/build_standalone.sh).
#   2. Sanity-checks bundled model weights; warns (does not fail) when the
#      optional ones are missing.
#   3. Ad-hoc re-signs the app (a plain zip breaks the original signature).
#   4. Stages the app plus CREDITS.md / RELEASE_NOTES.md / model licenses and
#      zips it into releases/.
#
# The zip is unsigned/notarized on purpose for now; see RELEASE_NOTES.md for
# the signing decision that is still open.
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
APP_NAME="Guitar Stem Split.app"
APP_PATH="${ROOT_DIR}/plugin_build/GuitarStemSplit_artefacts/Standalone/${APP_NAME}"
RELEASES_DIR="${ROOT_DIR}/releases"

fail() { echo "package_release: $*" >&2; exit 1; }
warn() { echo "package_release: WARNING: $*" >&2; }

[[ -d "${APP_PATH}" ]] || fail "standalone app not found at ${APP_PATH}; run zsh scripts/build_standalone.sh first"

echo "== Checking bundled models =="
DEMUCS_6S="${ROOT_DIR}/models/demucs/torch-cache/hub/checkpoints/e51eebcc-9d3ea8ce.th"
if [[ ! -f "${DEMUCS_6S}" ]]; then
  # The hash-named file is what the loader looks for; fall back to any large checkpoint.
  found=$(find "${ROOT_DIR}/models/demucs/torch-cache" -name '*.th' -size +40M 2>/dev/null | head -1)
  [[ -n "${found}" ]] || fail "no Demucs checkpoint found; run scripts/bootstrap_models.py"
  DEMUCS_6S="${found}"
fi
echo "  demucs checkpoint: ${DEMUCS_6S:t}"

[[ -f "${ROOT_DIR}/models/bandsplit/bandsplit_lead_rhythm.ckpt" ]] \
  || warn "bandsplit checkpoint missing; Lead/Rhythm split will use the deterministic fallback"
[[ -d "${ROOT_DIR}/third_party/Music-Source-Separation-Training" ]] \
  || warn "MSST repo missing; the becruily Mel preset will not be usable"
[[ -f "${ROOT_DIR}/CREDITS.md" && -f "${ROOT_DIR}/RELEASE_NOTES.md" ]] \
  || fail "CREDITS.md / RELEASE_NOTES.md are required in a release"

VERSION="$(cd "${ROOT_DIR}" && git describe --tags --always 2>/dev/null || echo unversioned)"
STAGE="$(mktemp -d)/GuitarStemSplit-${VERSION}-macOS"
mkdir -p "${STAGE}"
OUT_ZIP="${RELEASES_DIR}/GuitarStemSplit-${VERSION}-macOS.zip"

echo "== Staging (v${VERSION}) =="
ditto "${APP_PATH}" "${STAGE}/${APP_NAME}"
cp "${ROOT_DIR}/CREDITS.md" "${STAGE}/"
cp "${ROOT_DIR}/RELEASE_NOTES.md" "${STAGE}/"
cp "${ROOT_DIR}/models/MODEL_LICENSES.md" "${STAGE}/" 2>/dev/null || warn "models/MODEL_LICENSES.md missing from stage"

echo "== Ad-hoc re-signing (zip invalidates the build signature) =="
codesign --force --deep --sign - "${STAGE}/${APP_NAME}" >/dev/null 2>&1 \
  || warn "ad-hoc codesign failed; Gatekeeper may reject the app after unzip"
codesign --verify --verbose=1 "${STAGE}/${APP_NAME}" 2>&1 | tail -1

mkdir -p "${RELEASES_DIR}"
rm -f "${OUT_ZIP}"
ditto -c -k --keepParent "${STAGE}" "${OUT_ZIP}"

echo "== Done =="
ls -lh "${OUT_ZIP}"
shasum -a 256 "${OUT_ZIP}"
echo
echo "Before publishing, complete the checklist in RELEASE_NOTES.md"
echo "(license pick, becruily decision, clean-machine install test, git tag)."
