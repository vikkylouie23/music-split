#!/bin/zsh
# Local packaging only. Ad-hoc signing is not notarization.
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
APP_NAME="Guitar Stem Split.app"
BUILD_DIR="${GSS_BUILD_DIR:-${ROOT_DIR}/plugin_build/verified}"
APP_PATH="${BUILD_DIR}/GuitarStemSplit_artefacts/Release/Standalone/${APP_NAME}"
RELEASES_DIR="${GSS_RELEASES_DIR:-${ROOT_DIR}/releases}"
[[ -d "${APP_PATH}" ]] || { echo "Missing ${APP_PATH}. Run scripts/build_standalone.sh first." >&2; exit 1; }

VERSION="$(git -C "${ROOT_DIR}" describe --tags --always --dirty 2>/dev/null || echo unversioned)"
VERSION="${VERSION//\//-}"
mkdir -p "${RELEASES_DIR}"
WORK="$(mktemp -d "${RELEASES_DIR}/.packaging-XXXXXXXX")"
trap 'rm -rf -- "${WORK}"' EXIT
STAGE="${WORK}/GuitarStemSplit-${VERSION}-macOS"
mkdir "${STAGE}"
ditto "${APP_PATH}" "${STAGE}/${APP_NAME}"
cp "${ROOT_DIR}/CREDITS.md" "${ROOT_DIR}/RELEASE_NOTES.md" "${ROOT_DIR}/models/MODEL_LICENSES.md" "${STAGE}/"

echo "Signing and checking staged app"
codesign --force --deep --sign - "${STAGE}/${APP_NAME}"
/usr/bin/python3 -B "${ROOT_DIR}/scripts/verify_bundle.py" "${STAGE}/${APP_NAME}"
codesign --verify --strict --deep --verbose=1 "${STAGE}/${APP_NAME}"

ditto -c -k --keepParent "${STAGE}" "${WORK}/package.zip"
unzip -tq "${WORK}/package.zip"
OUT_ZIP="${RELEASES_DIR}/${STAGE:t}-$(date -u +%Y%m%dT%H%M%SZ)-${WORK[-8,-1]}.zip"
# A hard link publishes the entire archive at once and refuses collisions.
ln "${WORK}/package.zip" "${OUT_ZIP}"
ls -lh "${OUT_ZIP}"
shasum -a 256 "${OUT_ZIP}"
echo "Local ad-hoc package only. Review RELEASE_NOTES.md and model licensing before distribution."
