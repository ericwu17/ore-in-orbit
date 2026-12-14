#!/bin/sh
# make_app.sh — package the game binary as a self-contained macOS .app.
#
# Usage: tools/macos/make_app.sh EXE APP_DIR      (normally via `make app`)
#
# Assets are compiled into the binary, SDL3 is linked into it statically
# (tools/macos/build_sdl.sh) and saves live in SDL's pref path, so the bundle
# only needs the binary, an icon and an Info.plist.
#
# The bundle runs on the oldest macOS the binary supports (its "minos", from
# MACOSX_DEPLOYMENT_TARGET in Makefile.macos). That becomes
# LSMinimumSystemVersion, and the script prints it.
#
# Environment: APP_VERSION (default 0.1.0) sets the version in the Info.plist.

set -eu

EXE=${1:?usage: $0 EXE APP_DIR}
APP=${2:?usage: $0 EXE APP_DIR}
REPO=$(cd "$(dirname "$0")/../.." && pwd)

EXE_NAME=$(basename "$EXE")
CONTENTS="$APP/Contents"

# --- lay out the bundle ----------------------------------------------------
rm -rf "$APP"
mkdir -p "$CONTENTS/MacOS" "$CONTENTS/Resources"
BIN="$CONTENTS/MacOS/$EXE_NAME"
cp "$EXE" "$BIN"

# --- check what we built ---------------------------------------------------
# The binary may use only the OS's own libraries: anything else (a Homebrew
# dylib, say) wouldn't be there on another Mac.
stray=$(otool -L "$BIN" | tail -n +2 | awk '{ print $1 }' | grep -vE '^(/System/Library/|/usr/lib/)' || true)
if [ -n "$stray" ]; then
    echo "make_app.sh: the binary links libraries that aren't part of macOS:" >&2
    echo "$stray" >&2
    exit 1
fi

min_macos=$(otool -l "$BIN" | awk '/LC_BUILD_VERSION/ { b = 1 } b && $1 == "minos" { print $2; exit }')

# --- icon ------------------------------------------------------------------
# The logo isn't square: pad it to a transparent square rather than stretching.
ICONSET=$(mktemp -d)/AppIcon.iconset
mkdir -p "$ICONSET"
LOGO="$REPO/assets/logo.png"
w=$(sips -g pixelWidth "$LOGO" | awk '/pixelWidth/ { print $2 }')
h=$(sips -g pixelHeight "$LOGO" | awk '/pixelHeight/ { print $2 }')
side=$(( w > h ? w : h ))
sips -p "$side" "$side" "$LOGO" --out "$ICONSET/square.png" >/dev/null
for s in 16 32 128 256 512; do
    sips -z "$s" "$s" "$ICONSET/square.png" --out "$ICONSET/icon_${s}x${s}.png" >/dev/null
    sips -z $((s * 2)) $((s * 2)) "$ICONSET/square.png" --out "$ICONSET/icon_${s}x${s}@2x.png" >/dev/null
done
rm "$ICONSET/square.png"
iconutil -c icns "$ICONSET" -o "$CONTENTS/Resources/AppIcon.icns"
rm -rf "$(dirname "$ICONSET")"

# --- Info.plist ------------------------------------------------------------
version=${APP_VERSION:-0.1.0}
cat > "$CONTENTS/Info.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleName</key>               <string>Ore in Orbit</string>
    <key>CFBundleDisplayName</key>        <string>Ore in Orbit</string>
    <key>CFBundleIdentifier</key>         <string>io.github.ericwu17.ore-in-orbit</string>
    <key>CFBundleExecutable</key>         <string>$EXE_NAME</string>
    <key>CFBundleIconFile</key>           <string>AppIcon</string>
    <key>CFBundlePackageType</key>        <string>APPL</string>
    <key>CFBundleShortVersionString</key> <string>$version</string>
    <key>CFBundleVersion</key>            <string>$version</string>
    <key>LSMinimumSystemVersion</key>     <string>$min_macos</string>
    <key>LSApplicationCategoryType</key>  <string>public.app-category.strategy-games</string>
    <key>NSHighResolutionCapable</key>    <true/>
</dict>
</plist>
EOF
plutil -lint "$CONTENTS/Info.plist" >/dev/null

# --- sign ------------------------------------------------------------------
# Ad-hoc ("-"): Apple Silicon refuses to run unsigned code. This is not a
# Developer ID signature, so Gatekeeper still blocks the first launch on
# other Macs (System Settings > Privacy & Security > Open Anyway).
codesign --force --sign - "$APP"
codesign --verify --strict "$APP"

echo "Built $APP (macOS $min_macos or later, $(lipo -archs "$BIN"))"
