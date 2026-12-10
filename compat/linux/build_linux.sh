#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
REPO_BUILD_DIR="${REPO_BUILD_DIR:-$SCRIPT_DIR/build}"

mkdir -p "$REPO_BUILD_DIR"
WORK_PROBE="$REPO_BUILD_DIR/.exec_probe_$$"
CAN_EXEC_REPO_BUILD=0
if touch "$WORK_PROBE" 2>/dev/null && chmod 0755 "$WORK_PROBE" 2>/dev/null && [ -x "$WORK_PROBE" ]; then
    CAN_EXEC_REPO_BUILD=1
fi
rm -f "$WORK_PROBE" 2>/dev/null || true

if [ -n "${ZP_BUILD_WORK_DIR:-}" ]; then
    BUILD_DIR="$ZP_BUILD_WORK_DIR"
elif [ -n "${BUILD_DIR:-}" ]; then
    BUILD_DIR="$BUILD_DIR"
elif [ "$CAN_EXEC_REPO_BUILD" -eq 1 ]; then
    BUILD_DIR="$REPO_BUILD_DIR"
else
    BUILD_DIR="/tmp/zupather_linux_build"
    echo "[INFO] $REPO_BUILD_DIR does not preserve +x (e.g. NTFS mount); building in $BUILD_DIR"
fi
mkdir -p "$BUILD_DIR"

VERSION_TAG="$(grep -E '#define[[:space:]]+ZUPATHER_VERSION_STR' "$REPO_ROOT/src/zupather_state.h" | sed -E 's/.*"([^"]+)".*/\1/' | tr -d '\r\n')"
if [ -z "$VERSION_TAG" ]; then
    VERSION_TAG="v0.6.1.2"
fi

echo "=== [ZuPather Linux Build] Version: $VERSION_TAG ==="
echo "=== [ZuPather Linux Build] Build dir: $BUILD_DIR ==="

cmake -S "$REPO_ROOT" -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Release
cmake --build "$BUILD_DIR" --parallel

BIN_PATH="$BUILD_DIR/ZuPather"
if [ ! -f "$BIN_PATH" ]; then
    echo "[ERROR] Compiled binary not found at $BIN_PATH" >&2
    exit 1
fi
chmod 0755 "$BIN_PATH"

echo "=== [ZuPather Linux Build] Checking shared library dependencies ==="
ldd "$BIN_PATH"
if ldd "$BIN_PATH" | grep -q "not found"; then
    echo "[ERROR] Missing shared library dependency detected!" >&2
    exit 1
fi

extract_ico_to_png() {
    local ICO_PATH="$1"
    local OUT_PNG="$2"
    python3 - "$ICO_PATH" "$OUT_PNG" <<'PYEOF'
import struct, sys, zlib

ico_path, out_png = sys.argv[1], sys.argv[2]
with open(ico_path, "rb") as f:
    data = f.read()

reserved, typ, count = struct.unpack_from("<HHH", data, 0)
assert typ == 1 and count > 0, "Not a valid ICO"

best = None
best_score = -1
for i in range(count):
    w, h, cols, res, planes, bpp, size, off = struct.unpack_from("<BBBBHHII", data, 6 + i * 16)
    rw = 256 if w == 0 else w
    rh = 256 if h == 0 else h
    score = rw * rh * (bpp if bpp else 32)
    if score > best_score:
        best_score = score
        best = (rw, rh, data[off:off + size])

rw, rh, payload = best
if payload[:8] == b"\x89PNG\r\n\x1a\n":
    with open(out_png, "wb") as f:
        f.write(payload)
    sys.exit(0)

hdr_sz = struct.unpack_from("<I", payload, 0)[0]
bmp_w = struct.unpack_from("<i", payload, 4)[0]
bmp_h = struct.unpack_from("<i", payload, 8)[0] // 2
bpp = struct.unpack_from("<H", payload, 14)[0]
assert hdr_sz >= 40 and bpp == 32, f"Unsupported DIB bpp={bpp}"
px_off = hdr_sz
rows = []
row_bytes = bmp_w * 4
for y in range(bmp_h):
    src_y = bmp_h - 1 - y
    row_bgra = payload[px_off + src_y * row_bytes : px_off + (src_y + 1) * row_bytes]
    out_row = bytearray(1 + bmp_w * 4)
    for x in range(bmp_w):
        b, g, r, a = row_bgra[x*4 : x*4+4]
        out_row[1 + x*4 : 1 + x*4 + 4] = bytes((r, g, b, a))
    rows.append(bytes(out_row))

def chunk(tag, body):
    return struct.pack(">I", len(body)) + tag + body + struct.pack(">I", zlib.crc32(tag + body) & 0xFFFFFFFF)

ihdr = struct.pack(">IIBBBBB", bmp_w, bmp_h, 8, 6, 0, 0, 0)
idat = zlib.compress(b"".join(rows), 9)
with open(out_png, "wb") as f:
    f.write(b"\x89PNG\r\n\x1a\n")
    f.write(chunk(b"IHDR", ihdr))
    f.write(chunk(b"IDAT", idat))
    f.write(chunk(b"IEND", b""))
PYEOF
}

bundle_safe_libs() {
    local LIB_DIR="$1"
    shift
    mkdir -p "$LIB_DIR"

    local -a QUEUE=("$@")
    local -A SEEN=()
    local idx=0
    while [ "$idx" -lt "${#QUEUE[@]}" ]; do
        local target="${QUEUE[$idx]}"
        idx=$((idx + 1))
        [ -f "$target" ] || continue
        while IFS= read -r libpath; do
            [ -f "$libpath" ] || continue
            local bname
            bname="$(basename "$libpath")"
            if [ -n "${SEEN[$bname]:-}" ]; then
                continue
            fi
            SEEN["$bname"]=1
            case "$bname" in
                libwebp*.so*|libsharpyuv*.so*|libzstd*.so*|libjpeg*.so*|libturbojpeg*.so*|libpng16*.so*|libbz2*.so*|libbrotli*.so*|liblz4*.so*|liblzma*.so*)
                    cp -L "$libpath" "$LIB_DIR/$bname"
                    chmod 0755 "$LIB_DIR/$bname"
                    QUEUE+=("$libpath")
                    ;;
                *)
                    ;;
            esac
        done < <(ldd "$target" 2>/dev/null | awk '/=> \// {print $3}')
    done
}

ensure_appimage_runtime() {
    local CACHE_DIR="$REPO_BUILD_DIR/cache"
    local RUNTIME="$BUILD_DIR/cache/runtime-x86_64"
    mkdir -p "$CACHE_DIR" "$BUILD_DIR/cache"
    if [ -f "$CACHE_DIR/runtime-x86_64" ] && [ "$(stat -c %s "$CACHE_DIR/runtime-x86_64")" -gt 65536 ]; then
        cp "$CACHE_DIR/runtime-x86_64" "$RUNTIME"
        chmod 0755 "$RUNTIME" || true
        echo "$RUNTIME"
        return 0
    fi
    if [ -f "$RUNTIME" ] && [ "$(stat -c %s "$RUNTIME")" -gt 65536 ]; then
        cp "$RUNTIME" "$CACHE_DIR/runtime-x86_64" || true
        chmod 0755 "$RUNTIME" || true
        echo "$RUNTIME"
        return 0
    fi
    if [ -f "$REPO_ROOT/../ZuCompleluxe/compat/linux/build/cache/runtime-x86_64" ] && [ "$(stat -c %s "$REPO_ROOT/../ZuCompleluxe/compat/linux/build/cache/runtime-x86_64")" -gt 65536 ]; then
        cp "$REPO_ROOT/../ZuCompleluxe/compat/linux/build/cache/runtime-x86_64" "$CACHE_DIR/runtime-x86_64"
        cp "$CACHE_DIR/runtime-x86_64" "$RUNTIME"
        chmod 0755 "$RUNTIME"
        echo "$RUNTIME"
        return 0
    fi
    local URL="https://github.com/AppImage/type2-runtime/releases/download/continuous/runtime-x86_64"
    echo "[APPIMAGE] Downloading official type2 runtime-x86_64..." >&2
    if command -v curl >/dev/null 2>&1; then
        curl -fL --retry 3 --connect-timeout 20 -o "$RUNTIME.tmp" "$URL"
    elif command -v wget >/dev/null 2>&1; then
        wget -O "$RUNTIME.tmp" "$URL"
    else
        echo "[ERROR] Neither curl nor wget found to download runtime-x86_64" >&2
        return 1
    fi
    mv "$RUNTIME.tmp" "$RUNTIME"
    cp "$RUNTIME" "$CACHE_DIR/runtime-x86_64" || true
    chmod 0755 "$RUNTIME"
    echo "$RUNTIME"
}

MKSQUASH_BIN="$(command -v mksquashfs || true)"
if [ -z "$MKSQUASH_BIN" ]; then
    echo "[ERROR] mksquashfs not found (install squashfs-tools)" >&2
    exit 1
fi
RUNTIME_BIN="$(ensure_appimage_runtime)"

APPDIR="$BUILD_DIR/ZuPather.AppDir"
SQUASH="$BUILD_DIR/ZuPather.squashfs"
OUT_APPIMAGE="$BUILD_DIR/ZuPather.AppImage"
rm -rf "$APPDIR" "$SQUASH" "$OUT_APPIMAGE"

mkdir -p "$APPDIR/usr/bin" "$APPDIR/usr/lib" "$APPDIR/usr/share/zupather/docs"
cp "$BIN_PATH" "$APPDIR/usr/bin/ZuPather"
chmod 0755 "$APPDIR/usr/bin/ZuPather"

cp -r "$REPO_ROOT/assets" "$APPDIR/usr/share/zupather/assets"
if [ -f "$REPO_ROOT/LICENSE.md" ]; then
    cp "$REPO_ROOT/LICENSE.md" "$APPDIR/usr/share/zupather/docs/LICENSE.md"
fi

bundle_safe_libs "$APPDIR/usr/lib" "$APPDIR/usr/bin/ZuPather"
extract_ico_to_png "$REPO_ROOT/assets/media/ZUpather.ico" "$APPDIR/zupather.png"
cp "$APPDIR/zupather.png" "$APPDIR/.DirIcon"

cat > "$APPDIR/zupather.desktop" <<'EOF'
[Desktop Entry]
Type=Application
Name=ZuPather
Comment=High-Precision Vector Path Editor & Level Asset Composer for Zuma Deluxe / ZuCompleluxe
Exec=AppRun
Icon=zupather
Terminal=false
Categories=Graphics;2DGraphics;VectorGraphics;Development;
StartupNotify=true
EOF

cat > "$BUILD_DIR/AppRun.c" <<'EOF'
#define _GNU_SOURCE
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char **argv) {
    (void)argc;
    char self[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", self, sizeof(self) - 1);
    if (n <= 0) return 127;
    self[n] = '\0';
    char *slash = strrchr(self, '/');
    if (!slash) return 127;
    *slash = '\0';

    setenv("APPDIR", self, 1);

    const char *old_ld = getenv("LD_LIBRARY_PATH");
    char ld_buf[PATH_MAX * 2];
    if (old_ld && old_ld[0]) {
        snprintf(ld_buf, sizeof(ld_buf), "%s/usr/lib:%s", self, old_ld);
    } else {
        snprintf(ld_buf, sizeof(ld_buf), "%s/usr/lib", self);
    }
    setenv("LD_LIBRARY_PATH", ld_buf, 1);

    char bin[PATH_MAX + 32];
    snprintf(bin, sizeof(bin), "%s/usr/bin/ZuPather", self);
    execv(bin, argv);
    return 127;
}
EOF
gcc -O2 -s -Wl,-z,relro,-z,now "$BUILD_DIR/AppRun.c" -o "$APPDIR/AppRun"
rm -f "$BUILD_DIR/AppRun.c"
chmod 0755 "$APPDIR/AppRun"

mksquashfs "$APPDIR" "$SQUASH" -root-owned -noappend -no-xattrs -comp zstd -Xcompression-level 12 -b 256K >/dev/null
cat "$RUNTIME_BIN" "$SQUASH" > "$OUT_APPIMAGE"
chmod 0755 "$OUT_APPIMAGE"
rm -f "$SQUASH"
(
    cd "$BUILD_DIR"
    rm -rf squashfs-root
    "$OUT_APPIMAGE" --appimage-extract >/dev/null
    test -x squashfs-root/usr/bin/ZuPather
    rm -rf squashfs-root
)

echo "=== [ZuPather Linux Build] Packaged AppImage: $OUT_APPIMAGE ($(du -h "$OUT_APPIMAGE" | awk '{print $1}')) ==="

ZP_VER="$(sed -n 's/^[[:space:]]*#[[:space:]]*define[[:space:]]\+ZUPATHER_VERSION_STR[[:space:]]\+"\(v[^"]*\)".*/\1/p' "$REPO_ROOT/src/zupather_state.h" | head -n1 | tr -d '\r')"
[ -n "$ZP_VER" ] || ZP_VER="v0.6.1.2"

mkdir -p "$REPO_BUILD_DIR"
rm -rf "$REPO_BUILD_DIR/ZuPather-linux" "$REPO_BUILD_DIR"/ZuPather-*-linux*.tar.gz* "$REPO_BUILD_DIR/SHA256SUMS.txt"*
if [ "$BUILD_DIR" != "$REPO_BUILD_DIR" ]; then
    cp -f "$OUT_APPIMAGE" "$REPO_BUILD_DIR/ZuPather.AppImage.tmp"
    mv -f "$REPO_BUILD_DIR/ZuPather.AppImage.tmp" "$REPO_BUILD_DIR/ZuPather.AppImage"
fi
chmod 0755 "$REPO_BUILD_DIR/ZuPather.AppImage" || true
if [ -f "$REPO_ROOT/KEYS.asc" ]; then
    cp -f "$REPO_ROOT/KEYS.asc" "$REPO_BUILD_DIR/KEYS.asc"
fi

if [ -n "${HOME:-}" ] && [ -w "$HOME" ]; then
    mkdir -p "$HOME/ZuPather-Linux"
    cp -f "$OUT_APPIMAGE" "$HOME/ZuPather-Linux/ZuPather.AppImage.tmp"
    mv -f "$HOME/ZuPather-Linux/ZuPather.AppImage.tmp" "$HOME/ZuPather-Linux/ZuPather.AppImage"
    chmod 0755 "$HOME/ZuPather-Linux/ZuPather.AppImage"
fi

TAR_STAGE="$BUILD_DIR/tar_stage"
OUT_TAR="$REPO_BUILD_DIR/ZuPather-${ZP_VER}-linux-x86_64-64bit.tar.gz"
rm -rf "$TAR_STAGE"
mkdir -p "$TAR_STAGE"
cp -f "$OUT_APPIMAGE" "$TAR_STAGE/ZuPather.AppImage"
chmod 0755 "$TAR_STAGE/ZuPather.AppImage"
for doc in README.md CHANGELOG.md LICENSE.md SECURITY.md; do
    if [ -f "$REPO_ROOT/$doc" ]; then
        cp -f "$REPO_ROOT/$doc" "$TAR_STAGE/$doc"
    fi
done
tar --owner=0 --group=0 -C "$TAR_STAGE" -czf "$OUT_TAR" .
rm -rf "$TAR_STAGE"
echo "=== [ZuPather Linux Build] Packaged Tarball: $OUT_TAR ($(du -h "$OUT_TAR" | awk '{print $1}')) ==="

if [ -f "$SCRIPT_DIR/sign_linux_artifacts.sh" ]; then
    bash "$SCRIPT_DIR/sign_linux_artifacts.sh" "$REPO_BUILD_DIR"
fi

echo "=== [ZuPather Linux Build] Output: $REPO_BUILD_DIR/ZuPather.AppImage & $OUT_TAR ==="
echo "ZUPATHER_LINUX_BUILD_DONE"
