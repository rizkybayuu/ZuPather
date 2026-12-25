#!/usr/bin/env bash
# ==============================================================================
# ZuPather - macOS Build, Bundle & Package Script (macOS 10.14+ x86_64 / 11.0+ arm64)
# Supports: --arm64, --x86_64, --universal, --minos <ver>, --deps-prefix <dir>
# ==============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
VERSION_TAG="${ZP_VERSION_TAG:-v0.6.2}"
VERSION_NUM="${VERSION_TAG#v}"

TARGET_MODE=""
MINOS=""
DEPS_PREFIX=""

while [ $# -gt 0 ]; do
    case "$1" in
        --arm64)
            TARGET_MODE="arm64"
            ;;
        --x86_64)
            TARGET_MODE="x86_64"
            ;;
        --universal)
            TARGET_MODE="universal"
            ;;
        --minos)
            shift
            MINOS="${1:-}"
            ;;
        --deps-prefix)
            shift
            DEPS_PREFIX="${1:-}"
            ;;
        -h|--help)
            echo "Usage: $0 [--arm64 | --x86_64 | --universal] [--minos <ver>] [--deps-prefix <dir>]"
            exit 0
            ;;
        *)
            echo "[ERROR] Unknown argument: $1" >&2
            exit 1
            ;;
    esac
    shift
done

HOST_ARCH="$(uname -m)"
if [ -z "$TARGET_MODE" ]; then
    if [ "$HOST_ARCH" = "arm64" ] || [ "$HOST_ARCH" = "aarch64" ]; then
        TARGET_MODE="arm64"
    else
        TARGET_MODE="x86_64"
    fi
fi

if [ -z "$MINOS" ]; then
    if [ "$TARGET_MODE" = "arm64" ]; then
        MINOS="11.0"
    else
        MINOS="10.14"
    fi
fi

if [ "$TARGET_MODE" = "universal" ]; then
    CMAKE_ARCHS="arm64;x86_64"
    PKG_ARCH="universal"
else
    CMAKE_ARCHS="$TARGET_MODE"
    PKG_ARCH="$TARGET_MODE"
fi

if [ -z "$DEPS_PREFIX" ]; then
    if [ -d "/opt/homebrew" ] && [ "$TARGET_MODE" = "arm64" ]; then
        DEPS_PREFIX="/opt/homebrew"
    elif [ -d "/usr/local" ]; then
        DEPS_PREFIX="/usr/local"
    elif command -v brew >/dev/null 2>&1; then
        DEPS_PREFIX="$(brew --prefix)"
    fi
fi

BUILD_ROOT="$SCRIPT_DIR/build"
CMAKE_DIR="$BUILD_ROOT/cmake-$PKG_ARCH"
APP_BUNDLE="$BUILD_ROOT/ZuPather.app"
PKG_TAR="$BUILD_ROOT/ZuPather-${VERSION_TAG}-macos-${PKG_ARCH}-64bit.tar.gz"
STAGE_DIR="$BUILD_ROOT/pkg-$PKG_ARCH"

echo "======================================================="
echo "  ZuPather ${VERSION_TAG} - macOS Builder"
echo "  Target Arch : $CMAKE_ARCHS"
echo "  Min macOS   : $MINOS"
echo "  Deps Prefix : ${DEPS_PREFIX:-<system>}"
echo "======================================================="

rm -rf "$CMAKE_DIR" "$APP_BUNDLE" "$STAGE_DIR" "$PKG_TAR"
mkdir -p "$CMAKE_DIR" "$BUILD_ROOT"

CMAKE_ARGS=(
    -S "$REPO_ROOT"
    -B "$CMAKE_DIR"
    -DCMAKE_BUILD_TYPE=Release
    -DCMAKE_OSX_ARCHITECTURES="$CMAKE_ARCHS"
    -DCMAKE_OSX_DEPLOYMENT_TARGET="$MINOS"
)

if [ -n "$DEPS_PREFIX" ]; then
    PREFIX_LIST="$DEPS_PREFIX"
    for sub in opt/webp opt/zstd opt/libsharpyuv; do
        if [ -d "$DEPS_PREFIX/$sub" ]; then
            PREFIX_LIST="$DEPS_PREFIX/$sub;$PREFIX_LIST"
        fi
    done
    CMAKE_ARGS+=(-DCMAKE_PREFIX_PATH="$PREFIX_LIST")
fi

cmake "${CMAKE_ARGS[@]}"
cmake --build "$CMAKE_DIR" --config Release -j "$(sysctl -n hw.ncpu 2>/dev/null || echo 4)"

BUILT_APP="$CMAKE_DIR/ZuPather.app"
if [ ! -d "$BUILT_APP" ]; then
    echo "[ERROR] Expected app bundle not found at: $BUILT_APP" >&2
    exit 1
fi
cp -R "$BUILT_APP" "$APP_BUNDLE"

CONTENTS_DIR="$APP_BUNDLE/Contents"
MACOS_BIN="$CONTENTS_DIR/MacOS/ZuPather"
FW_DIR="$CONTENTS_DIR/Frameworks"
PLIST="$CONTENTS_DIR/Info.plist"

if [ ! -x "$MACOS_BIN" ]; then
    echo "[ERROR] Binary not executable: $MACOS_BIN" >&2
    exit 1
fi

# Ensure runtime resources are present both under assets/ and flattened in Resources/
mkdir -p "$CONTENTS_DIR/Resources"
if [ -d "$REPO_ROOT/assets" ]; then
    rm -rf "$CONTENTS_DIR/Resources/assets"
    cp -R "$REPO_ROOT/assets" "$CONTENTS_DIR/Resources/assets"
fi

# Stamp Info.plist metadata deterministically
/usr/libexec/PlistBuddy -c "Set :CFBundleShortVersionString $VERSION_NUM" "$PLIST" 2>/dev/null || \
    /usr/libexec/PlistBuddy -c "Add :CFBundleShortVersionString string $VERSION_NUM" "$PLIST"
/usr/libexec/PlistBuddy -c "Set :CFBundleVersion $VERSION_NUM" "$PLIST" 2>/dev/null || \
    /usr/libexec/PlistBuddy -c "Add :CFBundleVersion string $VERSION_NUM" "$PLIST"
/usr/libexec/PlistBuddy -c "Set :LSMinimumSystemVersion $MINOS" "$PLIST" 2>/dev/null || \
    /usr/libexec/PlistBuddy -c "Add :LSMinimumSystemVersion string $MINOS" "$PLIST"
/usr/libexec/PlistBuddy -c "Set :NSHighResolutionCapable true" "$PLIST" 2>/dev/null || \
    /usr/libexec/PlistBuddy -c "Add :NSHighResolutionCapable bool true" "$PLIST"
/usr/libexec/PlistBuddy -c "Set :NSSupportsAutomaticGraphicsSwitching true" "$PLIST" 2>/dev/null || \
    /usr/libexec/PlistBuddy -c "Add :NSSupportsAutomaticGraphicsSwitching bool true" "$PLIST"

# Bundle any non-system dynamic libraries into Contents/Frameworks/
bundle_non_system_dylibs() {
    local target="$1"
    local is_main="$2"
    local deps
    deps="$(otool -L "$target" | tail -n +2 | awk '{print $1}')"
    for dep in $deps; do
        case "$dep" in
            /System/*|/usr/lib/*|@rpath/*|@executable_path/*|@loader_path/*)
                continue
                ;;
        esac
        if [ ! -f "$dep" ]; then
            continue
        fi
        mkdir -p "$FW_DIR"
        local base
        base="$(basename "$dep")"
        local dest="$FW_DIR/$base"
        if [ ! -f "$dest" ]; then
            cp -L "$dep" "$dest"
            chmod 644 "$dest"
            install_name_tool -id "@rpath/$base" "$dest"
            bundle_non_system_dylibs "$dest" 0
        fi
        install_name_tool -change "$dep" "@rpath/$base" "$target"
        if [ "$is_main" = "1" ]; then
            echo "[BUNDLE] Rewrote $dep -> @rpath/$base"
        fi
    done
}

bundle_non_system_dylibs "$MACOS_BIN" 1

if [ -d "$FW_DIR" ]; then
    if ! otool -l "$MACOS_BIN" | grep -q "@executable_path/../Frameworks"; then
        install_name_tool -add_rpath "@executable_path/../Frameworks" "$MACOS_BIN"
    fi
fi

# Strict non-system dylib gate (must only reference /System, /usr/lib, or @rpath)
echo "[AUDIT] Checking otool -L dependencies..."
otool -L "$MACOS_BIN"
BAD_DEPS=0
audit_binary() {
    local bin="$1"
    while IFS= read -r dep; do
        [ -z "$dep" ] && continue
        case "$dep" in
            /System/*|/usr/lib/*|@executable_path/*|@loader_path/*)
                ;;
            @rpath/*)
                local name="${dep#@rpath/}"
                if [ ! -f "$FW_DIR/$name" ]; then
                    echo "[ERROR] Missing bundled @rpath library for $bin: $dep" >&2
                    BAD_DEPS=1
                fi
                ;;
            *)
                echo "[ERROR] Non-system unbundled dependency in $bin: $dep" >&2
                BAD_DEPS=1
                ;;
        esac
    done < <(otool -L "$bin" | tail -n +2 | awk '{print $1}')
}
audit_binary "$MACOS_BIN"
if [ -d "$FW_DIR" ]; then
    for f in "$FW_DIR"/*.dylib; do
        [ -f "$f" ] && audit_binary "$f"
    done
fi
if [ "$BAD_DEPS" -ne 0 ]; then
    exit 1
fi

# Ad-hoc codesign bundle (Frameworks first, then full bundle)
if command -v codesign >/dev/null 2>&1; then
    echo "[CODESIGN] Signing bundle with ad-hoc signature..."
    if [ -d "$FW_DIR" ]; then
        for f in "$FW_DIR"/*.dylib; do
            [ -f "$f" ] && codesign --force --sign - "$f"
        done
    fi
    codesign --force --deep --sign - "$APP_BUNDLE"
    codesign --verify --deep --strict "$APP_BUNDLE"
fi

# Package clean tarball
mkdir -p "$STAGE_DIR"
cp -R "$APP_BUNDLE" "$STAGE_DIR/ZuPather.app"
for doc in README.md CHANGELOG.md LICENSE.md SECURITY.md; do
    if [ -f "$REPO_ROOT/$doc" ]; then
        cp -f "$REPO_ROOT/$doc" "$STAGE_DIR/$doc"
    fi
done

COPYFILE_DISABLE=1 tar -czf "$PKG_TAR" -C "$STAGE_DIR" .
rm -rf "$STAGE_DIR"

echo "======================================================="
echo "[SUCCESS] Built: $APP_BUNDLE"
echo "[SUCCESS] Packaged: $PKG_TAR"
file "$MACOS_BIN"
echo "======================================================="
