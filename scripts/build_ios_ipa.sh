#!/usr/bin/env bash
set -euo pipefail

# Build unsigned arm64 iOS .app bundle and package FNAN_iOS.ipa (sideload-ready for AltStore / SideStore / TrollStore)
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
BUILD_DIR="${PROJECT_DIR}/build-ios"
OUT_DIR="${PROJECT_DIR}/dist-ios"
IPA_PATH="${OUT_DIR}/FNAN_iOS.ipa"

echo "=== [1/4] Configuring Xcode iOS (arm64) project with CMake ==="
cmake -S "${PROJECT_DIR}" -B "${BUILD_DIR}" \
  -G Xcode \
  -DCMAKE_SYSTEM_NAME=iOS \
  -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 \
  -DCMAKE_BUILD_TYPE=Release

echo "=== [2/4] Building Release arm64 FNAN.app (unsigned) ==="
xcodebuild \
  -project "${BUILD_DIR}/FiveNightsAtNightmares.xcodeproj" \
  -scheme FiveNightsAtNightmares \
  -configuration Release \
  -sdk iphoneos \
  -arch arm64 \
  ONLY_ACTIVE_ARCH=NO \
  CODE_SIGNING_ALLOWED=NO \
  CODE_SIGNING_REQUIRED=NO \
  CODE_SIGN_IDENTITY="" \
  AD_HOC_CODE_SIGNING_ALLOWED=YES \
  build

APP_BUNDLE="${BUILD_DIR}/Release-iphoneos/FNAN.app"
if [ ! -d "${APP_BUNDLE}" ]; then
  APP_BUNDLE="$(find "${BUILD_DIR}" -maxdepth 3 -name 'FNAN.app' -type d | head -n 1)"
fi
if [ ! -d "${APP_BUNDLE}" ]; then
  echo "ERROR: FNAN.app bundle not found after xcodebuild!" >&2
  exit 1
fi

echo "=== [3/4] Verifying FNAN.app resources ==="
if [ ! -d "${APP_BUNDLE}/assets" ]; then
  cp -R "${PROJECT_DIR}/assets" "${APP_BUNDLE}/assets"
fi
ls -la "${APP_BUNDLE}"

echo "=== [4/4] Packaging Payload/FNAN.app -> ${IPA_PATH} ==="
rm -rf "${OUT_DIR}"
mkdir -p "${OUT_DIR}/Payload"
cp -R "${APP_BUNDLE}" "${OUT_DIR}/Payload/FNAN.app"
(
  cd "${OUT_DIR}"
  zip -qry "${IPA_PATH}" Payload
)
rm -rf "${OUT_DIR}/Payload"

echo "SUCCESS: Built ${IPA_PATH}"
ls -lh "${IPA_PATH}"
