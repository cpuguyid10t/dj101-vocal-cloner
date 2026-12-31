#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/../.." && pwd)"
ARTEFACTS="$ROOT_DIR/build/VocalCloner_artefacts/Release"
STAGE="$ROOT_DIR/build/pkg_stage"
OUT_DIR="$ROOT_DIR/dist"
VERSION="1.0.0"

rm -rf "$STAGE"
mkdir -p "$STAGE/standalone" "$STAGE/vst3" "$STAGE/au" "$STAGE/pkgs" "$OUT_DIR"

# Copy built universal bundles
cp -R "$ARTEFACTS/Standalone/DJ 101 VocalCloner.app" "$STAGE/standalone/"
cp -R "$ARTEFACTS/VST3/DJ 101 VocalCloner.vst3" "$STAGE/vst3/"
cp -R "$ARTEFACTS/AU/DJ 101 VocalCloner.component" "$STAGE/au/"

# Generate non-relocatable component plist for the .app so macOS always installs to /Applications
pkgbuild --analyze --root "$STAGE/standalone" "$STAGE/standalone.plist"
/usr/libexec/PlistBuddy -c "Set :0:BundleIsRelocatable false" "$STAGE/standalone.plist"

pkgbuild \
  --root "$STAGE/standalone" \
  --component-plist "$STAGE/standalone.plist" \
  --identifier "com.dj101.vocalcloner.standalone" \
  --version "$VERSION" \
  --install-location "/Applications" \
  "$STAGE/pkgs/standalone.pkg"

pkgbuild \
  --root "$STAGE/vst3" \
  --identifier "com.dj101.vocalcloner.vst3" \
  --version "$VERSION" \
  --install-location "/Library/Audio/Plug-Ins/VST3" \
  "$STAGE/pkgs/vst3.pkg"

pkgbuild \
  --root "$STAGE/au" \
  --identifier "com.dj101.vocalcloner.au" \
  --version "$VERSION" \
  --install-location "/Library/Audio/Plug-Ins/Components" \
  "$STAGE/pkgs/au.pkg"

productbuild \
  --distribution "$ROOT_DIR/installer/macos/distribution.xml" \
  --package-path "$STAGE/pkgs" \
  "$OUT_DIR/DJ101-VocalCloner-macOS-Universal-Installer.pkg"

echo "Built unified macOS installer: $OUT_DIR/DJ101-VocalCloner-macOS-Universal-Installer.pkg"
