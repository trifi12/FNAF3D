#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
ANDROID_DIR="${ROOT_DIR}/android"
DIST_DIR="${ROOT_DIR}/dist-android"

echo "[FNAN Android] Building arm64-v8a Release APK & AAB..."
cd "${ANDROID_DIR}"

if [ -x "./gradlew" ]; then
    GRADLE_CMD="./gradlew"
else
    GRADLE_CMD="gradle"
fi

"${GRADLE_CMD}" assembleRelease bundleRelease --no-daemon

mkdir -p "${DIST_DIR}"
cp app/build/outputs/apk/release/app-release.apk "${DIST_DIR}/FNAN_Android_v1.0.apk"
cp app/build/outputs/bundle/release/app-release.aab "${DIST_DIR}/FNAN_Android_v1.0.aab"

echo "[FNAN Android] Build outputs ready in ${DIST_DIR}:"
ls -lh "${DIST_DIR}"
