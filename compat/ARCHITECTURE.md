# ZuPather Cross-Platform Compatibility Layer (`compat/`)

`compat/` isolates all OS-specific shims, POSIX/Win32 translation layers, and platform packagers from the shared core codebase (`src/`, `CMakeLists.txt`, `build_windows.bat`, `res/`).

## Directory Layout

- **`compat/common/`**: Shared cross-platform Win32 API shim headers (`win32_posix_shim.h`) included by non-Windows backends and UI/editor headers.
- **`compat/linux/`**:
  - GTK3 + Cairo + PangoCairo + Fontconfig + GdkPixbuf Win32 translation layer (`win32_linux_gdi.c`, `win32_linux_user.c`, `win32_linux_io.c`).
  - Standalone `ZuPather.AppImage` builder (`build_linux.sh`) outputting into `compat/linux/build/` (auto-falling back to `/tmp/zupather_linux_build` on non-exec/NTFS mounts and mirroring to `~/ZuPather-Linux/`), plus SHA-256 / GPG / Sigstore signing script (`sign_linux_artifacts.sh`).
- **`compat/windows/`**:
  - Windows XP SP3 compatibility shims (`win32_xp_compat.c`) and embedded BearSSL TLS 1.2 + WinInet fallback HTTP client (`win32_tls12_http.c`, `win32_tls12_http.h`, `win32_tls12_trust_anchors.h`) used by the auto-updater on legacy Windows systems.
- **`compat/macos/`**:
  - Native Cocoa / CoreGraphics / CoreText / ImageIO shim (`win32_macos_gdi.m`, `win32_macos_user.m`, `win32_macos_io.m`) supporting `OS X 10.9 Mavericks+` (`x86_64`) and `macOS 11.0+` (`arm64` up to `macOS 26 Tahoe`).
  - Automated CMake bundle packager (`build_macos.sh`) and legacy direct Clang launcher (`build_macos.command`) outputting `compat/macos/build/ZuPather.app` and `ZuPather-<tag>-macos-<arch>-64bit.tar.gz`.

## Build & Staging Layout (Aligned with ZuCompleluxe)

- **Windows**: `build_windows.bat` writes intermediate objects (`.build\`) in the repo root and outputs `ZuPather.exe` in the repo root.
- **Linux**: `compat/linux/build_linux.sh` outputs `compat/linux/build/ZuPather.AppImage`, `SHA256SUMS.txt`, `.asc` signatures, and `cache/runtime-x86_64`.
- **macOS**: `compat/macos/build_macos.sh` outputs `compat/macos/build/ZuPather.app` and `compat/macos/build/ZuPather-<tag>-macos-<arch>-64bit.tar.gz`.
- **CI Packaging**: `.gitlab-ci.yml` and `.github/workflows/build.yml` build and audit Windows, Linux, and macOS artifacts cleanly during pipeline runs.
