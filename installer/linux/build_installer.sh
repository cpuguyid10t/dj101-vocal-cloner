#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/../.." && pwd)"
ARTEFACTS="$ROOT_DIR/build/VocalCloner_artefacts/Release"
STAGE="$ROOT_DIR/build/linux_installer_stage"
OUT_DIR="$ROOT_DIR/dist"
OUT_FILE="$OUT_DIR/DJ101-VocalCloner-Linux-x64-Installer.run"

rm -rf "$STAGE"
mkdir -p "$STAGE/payload" "$OUT_DIR"

cp "$ARTEFACTS/Standalone/DJ 101 VocalCloner" "$STAGE/payload/DJ 101 VocalCloner"
cp -R "$ARTEFACTS/VST3/DJ 101 VocalCloner.vst3" "$STAGE/payload/"
cp "$ROOT_DIR/assets/dj101_logo.png" "$STAGE/payload/dj101_logo.png"

tar -C "$STAGE/payload" -czf "$STAGE/payload.tar.gz" .

cat > "$OUT_FILE" << 'INSTALLER_EOF'
#!/usr/bin/env bash
set -euo pipefail

echo "=================================================="
echo "  DJ 101 VocalCloner - Unified Linux Installer"
echo "  Installs: Standalone Studio App + VST3 Plugin"
echo "=================================================="

TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"' EXIT

ARCHIVE_LINE=$(awk '/^__ARCHIVE_BELOW__$/ {print NR + 1; exit 0;}' "$0")
tail -n +"$ARCHIVE_LINE" "$0" | tar -xzf - -C "$TMP_DIR"

BIN_DIR="${HOME}/.local/bin"
APP_DIR="${HOME}/.local/share/applications"
ICON_DIR="${HOME}/.local/share/icons/hicolor/512x512/apps"
VST3_DIR="${HOME}/.vst3"

mkdir -p "$BIN_DIR" "$APP_DIR" "$ICON_DIR" "$VST3_DIR"

# 1. Install Standalone Studio App
install -m 755 "$TMP_DIR/DJ 101 VocalCloner" "$BIN_DIR/dj101-vocal-cloner"
install -m 644 "$TMP_DIR/dj101_logo.png" "$ICON_DIR/dj101-vocal-cloner.png"

cat > "$APP_DIR/dj101-vocal-cloner.desktop" << DESKTOP_EOF
[Desktop Entry]
Name=DJ 101 VocalCloner
Comment=Singing Voice Cloning, Punch-In & Auto-Pitch Studio
Exec=${BIN_DIR}/dj101-vocal-cloner
Icon=dj101-vocal-cloner
Terminal=false
Type=Application
Categories=AudioVideo;Audio;Music;
DESKTOP_EOF

# 2. Install VST3 Plugin
rm -rf "$VST3_DIR/DJ 101 VocalCloner.vst3"
cp -R "$TMP_DIR/DJ 101 VocalCloner.vst3" "$VST3_DIR/"

echo ""
echo "[OK] Standalone Studio App installed to: $BIN_DIR/dj101-vocal-cloner"
echo "[OK] Desktop launcher created at:        $APP_DIR/dj101-vocal-cloner.desktop"
echo "[OK] VST3 Plugin installed to:           $VST3_DIR/DJ 101 VocalCloner.vst3"
echo ""
echo "Done! Launch 'DJ 101 VocalCloner' from your app menu or rescan VST3 plugins in your DAW."
exit 0
__ARCHIVE_BELOW__
INSTALLER_EOF

cat "$STAGE/payload.tar.gz" >> "$OUT_FILE"
chmod +x "$OUT_FILE"

echo "Built unified Linux installer: $OUT_FILE"
