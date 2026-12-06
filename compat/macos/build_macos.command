#!/bin/bash
# ==============================================================================
# ZuPather - macOS Native Build Script (Apple Silicon M1/M2/M3/M4 & Intel x86_64)
# ==============================================================================
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
BUILD_DIR="$SCRIPT_DIR/build"
mkdir -p "$BUILD_DIR"
cd "$REPO_ROOT"

echo "======================================================="
echo "   ZuPather - Zuma Path Editor - macOS Native Builder"
echo "   Target: compat/macos/build/ZuPather.app (Universal / Native Bundle)"
echo "======================================================="

# 1. Detect Architecture and Homebrew paths
ARCH="$(uname -m)"
echo "[INFO] Detected CPU Architecture: $ARCH"

BREW_PREFIX=""
if [ -d "/opt/homebrew" ]; then
    BREW_PREFIX="/opt/homebrew"
elif [ -d "/usr/local" ]; then
    BREW_PREFIX="/usr/local"
elif command -v brew &> /dev/null; then
    BREW_PREFIX="$(brew --prefix)"
fi

BREW_CFLAGS=""
BREW_LDFLAGS=""
if [ -n "$BREW_PREFIX" ]; then
    echo "[INFO] Using Homebrew prefix: $BREW_PREFIX"
    if [ -d "$BREW_PREFIX/include" ]; then
        BREW_CFLAGS="-I$BREW_PREFIX/include"
    fi
    if [ -d "$BREW_PREFIX/lib" ]; then
        BREW_LDFLAGS="-L$BREW_PREFIX/lib"
    fi
fi

# 2. Check dependencies (libwebp, zstd)
HAS_WEBP=0
HAS_ZSTD=0
if brew list webp &>/dev/null || [ -f "$BREW_PREFIX/include/webp/decode.h" ]; then HAS_WEBP=1; fi
if brew list zstd &>/dev/null || [ -f "$BREW_PREFIX/include/zstd.h" ]; then HAS_ZSTD=1; fi

if [ $HAS_WEBP -eq 0 ] || [ $HAS_ZSTD -eq 0 ]; then
    echo "[WARN] Optional dependencies missing. To install: brew install webp zstd"
fi

STATIC_DEPS=""
if [ -n "$BREW_PREFIX" ] && [ -f "$BREW_PREFIX/lib/libwebp.a" ]; then
    echo "[INFO] Preferring static libraries (.a) for standalone bundle..."
    STATIC_DEPS="$BREW_PREFIX/lib/libwebpmux.a $BREW_PREFIX/lib/libwebpdemux.a $BREW_PREFIX/lib/libwebp.a"
    if [ -f "$BREW_PREFIX/lib/libsharpyuv.a" ]; then
        STATIC_DEPS="$STATIC_DEPS $BREW_PREFIX/lib/libsharpyuv.a"
    fi
    if [ -f "$BREW_PREFIX/lib/libzstd.a" ]; then
        STATIC_DEPS="$STATIC_DEPS $BREW_PREFIX/lib/libzstd.a"
    else
        STATIC_DEPS="$STATIC_DEPS -lzstd"
    fi
else
    STATIC_DEPS="-lwebp -lwebpmux -lwebpdemux -lsharpyuv -lzstd"
fi

# 3. Create .app Bundle Directory Structure
APP_DIR="$BUILD_DIR/ZuPather.app"
CONTENTS_DIR="$APP_DIR/Contents"
MACOS_DIR="$CONTENTS_DIR/MacOS"
RESOURCES_DIR="$CONTENTS_DIR/Resources"

echo "[SETUP] Creating macOS Application Bundle layout..."
mkdir -p "$MACOS_DIR"
mkdir -p "$RESOURCES_DIR"

# 4. Generate Info.plist
cat << 'EOF' > "$CONTENTS_DIR/Info.plist"
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleExecutable</key>
    <string>ZuPather</string>
    <key>CFBundleIdentifier</key>
    <string>com.rizkybayuu.zupather</string>
    <key>CFBundleName</key>
    <string>ZuPather</string>
    <key>CFBundleDisplayName</key>
    <string>ZuPather</string>
    <key>CFBundlePackageType</key>
    <string>APPL</string>
    <key>CFBundleShortVersionString</key>
    <string>0.6.1.1</string>
    <key>CFBundleVersion</key>
    <string>0.6.1.1</string>
    <key>LSMinimumSystemVersion</key>
    <string>10.15</string>
    <key>NSHighResolutionCapable</key>
    <true/>
    <key>NSSupportsAutomaticGraphicsSwitching</key>
    <true/>
    <key>CFBundleIconFile</key>
    <string>ZuPather</string>
</dict>
</plist>
EOF

# Copy app resources if present (both structured and flattened for FindResourceA)
if [ -d "$REPO_ROOT/assets" ]; then
    cp -R "$REPO_ROOT/assets" "$RESOURCES_DIR/"
    if [ -d "$REPO_ROOT/assets/media" ]; then
        cp -f "$REPO_ROOT/assets/media/"* "$RESOURCES_DIR/" 2>/dev/null || true
    fi
    if [ -d "$REPO_ROOT/assets/fonts" ]; then
        cp -f "$REPO_ROOT/assets/fonts/"*.ttf "$RESOURCES_DIR/" 2>/dev/null || true
    fi
fi

# Generate ZuPather.icns application icon if sips & iconutil are available
if [ -f "$REPO_ROOT/assets/media/SMALLFROGonPAD.png" ] && command -v sips &> /dev/null && command -v iconutil &> /dev/null; then
    ICONSET_DIR="$BUILD_DIR/.ZuPather.iconset"
    rm -rf "$ICONSET_DIR"
    mkdir -p "$ICONSET_DIR"
    sips -z 16 16     "$REPO_ROOT/assets/media/SMALLFROGonPAD.png" --out "$ICONSET_DIR/icon_16x16.png" >/dev/null 2>&1 || true
    sips -z 32 32     "$REPO_ROOT/assets/media/SMALLFROGonPAD.png" --out "$ICONSET_DIR/icon_16x16@2x.png" >/dev/null 2>&1 || true
    sips -z 32 32     "$REPO_ROOT/assets/media/SMALLFROGonPAD.png" --out "$ICONSET_DIR/icon_32x32.png" >/dev/null 2>&1 || true
    sips -z 64 64     "$REPO_ROOT/assets/media/SMALLFROGonPAD.png" --out "$ICONSET_DIR/icon_32x32@2x.png" >/dev/null 2>&1 || true
    sips -z 128 128   "$REPO_ROOT/assets/media/SMALLFROGonPAD.png" --out "$ICONSET_DIR/icon_128x128.png" >/dev/null 2>&1 || true
    sips -z 256 256   "$REPO_ROOT/assets/media/SMALLFROGonPAD.png" --out "$ICONSET_DIR/icon_128x128@2x.png" >/dev/null 2>&1 || true
    sips -z 256 256   "$REPO_ROOT/assets/media/SMALLFROGonPAD.png" --out "$ICONSET_DIR/icon_256x256.png" >/dev/null 2>&1 || true
    sips -z 512 512   "$REPO_ROOT/assets/media/SMALLFROGonPAD.png" --out "$ICONSET_DIR/icon_256x256@2x.png" >/dev/null 2>&1 || true
    iconutil -c icns "$ICONSET_DIR" -o "$RESOURCES_DIR/ZuPather.icns" >/dev/null 2>&1 || true
    rm -rf "$ICONSET_DIR"
fi

# 5. Compile directly via Apple Clang
echo "[COMPILING] Building native binary with Apple Clang..."

clang -O2 \
    -D__APPLE__ \
    -D_stricmp=strcasecmp \
    -D_strnicmp=strncasecmp \
    -D_strdup=strdup \
    -I"$REPO_ROOT" \
    -I"$REPO_ROOT/src" \
    -I"$REPO_ROOT/compat/common" \
    $BREW_CFLAGS \
    "$REPO_ROOT/src/zupather_ui.c" \
    "$REPO_ROOT/src/zupather_state.c" \
    "$REPO_ROOT/src/zupather_error_report.c" \
    "$REPO_ROOT/src/undo_redo.c" \
    "$REPO_ROOT/src/level_io.c" \
    "$REPO_ROOT/src/dialog_modals.c" \
    "$REPO_ROOT/src/layout_editor.c" \
    "$REPO_ROOT/src/hud_overlay.c" \
    "$REPO_ROOT/src/canvas_render.c" \
    "$REPO_ROOT/src/image_loader.c" \
    "$REPO_ROOT/src/bezier_path.c" \
    "$REPO_ROOT/src/svg_path.c" \
    "$REPO_ROOT/src/level_progression.c" \
    "$REPO_ROOT/src/ai_psd_path.c" \
    "$REPO_ROOT/src/ui/zupather_clay.c" \
    "$SCRIPT_DIR/win32_macos_user.m" \
    "$SCRIPT_DIR/win32_macos_gdi.m" \
    "$SCRIPT_DIR/win32_macos_io.m" \
    -framework Cocoa \
    -framework Carbon \
    -framework QuartzCore \
    -framework CoreGraphics \
    -framework CoreText \
    -framework ImageIO \
    -framework UniformTypeIdentifiers \
    $BREW_LDFLAGS \
    $STATIC_DEPS -lz -lm -lpthread \
    -o "$MACOS_DIR/ZuPather"

# 6. Ad-hoc codesign for immediate execution on macOS Gatekeeper
if command -v codesign &> /dev/null; then
    echo "[CODESIGN] Applying ad-hoc local signature..."
    codesign --force --deep --sign - "$APP_DIR" 2>/dev/null || true
fi

echo "======================================================="
echo "[SUCCESS] ZuPather.app successfully built!"
echo "Bundle Location: $APP_DIR"
echo "Launch with    : open \"$APP_DIR\""
echo "======================================================="

# Pause if running interactively
if [ "$1" != "--no-pause" ]; then
    echo ""
    echo "Press Enter to exit..."
    read -r
fi
