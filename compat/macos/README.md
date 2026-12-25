# macOS Native Shell (`compat/macos/`)

Native Cocoa / CoreGraphics / CoreText / ImageIO Win32 translation layer (`win32_macos_*.m`) for **ZuPather** targeting **macOS 10.14 Mojave (`x86_64`)** and **macOS 11.0 Big Sur (`arm64`)** through **macOS 26 Tahoe**.

## Automated Build & Package (Recommended)

From the repository root (requires CMake, Xcode Command Line Tools, `libwebp`, and `zstd`):

```bash
# Apple Silicon (arm64, min macOS 11.0)
bash compat/macos/build_macos.sh --arm64

# Intel (x86_64, min macOS 10.14)
bash compat/macos/build_macos.sh --x86_64 --minos 10.14

# Universal binary (arm64 + x86_64)
bash compat/macos/build_macos.sh --universal
```

Outputs:
- `compat/macos/build/ZuPather.app` (ad-hoc signed, self-contained bundle with `otool -L` audit)
- `compat/macos/build/ZuPather-v0.6.2-macos-<arch>-64bit.tar.gz`

You can pass `--deps-prefix <dir>` when linking against custom static `libwebp`/`zstd` builds (for example when targeting `macOS 10.14` from a newer host).

## Direct Clang Script (Fallback)

```bash
bash compat/macos/build_macos.command --no-pause
```

Outputs `compat/macos/build/ZuPather.app`.

## First Launch (Unsigned / Ad-hoc Signed)

Because official macOS builds are currently ad-hoc signed rather than Apple Developer ID notarized, remove the quarantine attribute once if downloaded via browser:

```bash
xattr -dr com.apple.quarantine ZuPather.app
open ZuPather.app
```
