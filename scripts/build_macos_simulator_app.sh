#!/usr/bin/env bash
set -euo pipefail

if [[ "$(uname -s)" != "Darwin" ]]; then
  echo "error: build_macos_simulator_app.sh builds a macOS .app bundle and can only run on macOS (Darwin)." >&2
  echo "       On Linux/WSL, use 'pio run -e simulator_x4_pro' and run .pio/build/simulator_x4_pro/program instead." >&2
  exit 1
fi

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"

SOURCES=(
  "$ROOT_DIR/macos/main.swift"
  "$ROOT_DIR/macos/AppDelegate.swift"
  "$ROOT_DIR/macos/RunningProcess.swift"
)

for source in "${SOURCES[@]}"; do
  if [[ ! -f "$source" ]]; then
    echo "error: missing Swift source: $source" >&2
    exit 1
  fi
done

if ! command -v swiftc >/dev/null 2>&1; then
  echo "error: swiftc not found. Install Xcode Command Line Tools with: xcode-select --install" >&2
  exit 1
fi

if ! command -v codesign >/dev/null 2>&1; then
  echo "error: codesign not found. Install Xcode Command Line Tools with: xcode-select --install" >&2
  exit 1
fi

OUTPUT_DIR="$ROOT_DIR/build/macos"
APP_NAME="CrossPoint Simulator"
APP_BUNDLE="$OUTPUT_DIR/$APP_NAME.app"
CONTENTS_DIR="$APP_BUNDLE/Contents"
MACOS_DIR="$CONTENTS_DIR/MacOS"
RESOURCES_DIR="$CONTENTS_DIR/Resources"
EXECUTABLE_NAME="CrossPointSimulator"
MIN_MACOS_VERSION="${MACOSX_DEPLOYMENT_TARGET:-12.0}"
ARCH="$(uname -m)"
TARGET="$ARCH-apple-macos$MIN_MACOS_VERSION"

mkdir -p "$OUTPUT_DIR"
rm -rf "$APP_BUNDLE"
mkdir -p "$MACOS_DIR" "$RESOURCES_DIR"

echo "Compiling $APP_NAME..."
swiftc \
  -O \
  -target "$TARGET" \
  -framework AppKit \
  -framework Foundation \
  -o "$MACOS_DIR/$EXECUTABLE_NAME" \
  "${SOURCES[@]}"

cat > "$CONTENTS_DIR/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleDevelopmentRegion</key>
    <string>en</string>
    <key>CFBundleDisplayName</key>
    <string>CrossPoint Simulator</string>
    <key>CFBundleExecutable</key>
    <string>$EXECUTABLE_NAME</string>
    <key>CFBundleIdentifier</key>
    <string>com.crosspoint.simulator</string>
    <key>CFBundleInfoDictionaryVersion</key>
    <string>6.0</string>
    <key>CFBundleName</key>
    <string>CrossPoint Simulator</string>
    <key>CFBundlePackageType</key>
    <string>APPL</string>
    <key>CFBundleShortVersionString</key>
    <string>1.0</string>
    <key>CFBundleVersion</key>
    <string>1</string>
    <key>LSMinimumSystemVersion</key>
    <string>$MIN_MACOS_VERSION</string>
    <key>NSHighResolutionCapable</key>
    <true/>
    <key>NSPrincipalClass</key>
    <string>NSApplication</string>
</dict>
</plist>
PLIST

if command -v plutil >/dev/null 2>&1; then
  plutil -lint "$CONTENTS_DIR/Info.plist"
fi

chmod +x "$MACOS_DIR/$EXECUTABLE_NAME"
codesign --force --deep --sign - "$APP_BUNDLE"
codesign --verify --deep --strict "$APP_BUNDLE"

echo "Built $APP_BUNDLE"
echo "Launch with: open \"$APP_BUNDLE\""
