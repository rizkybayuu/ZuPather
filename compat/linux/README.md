# Linux GTK3 / Cairo Shell & `.AppImage` (`compat/linux/`)

Native Linux GTK3 + Cairo + PangoCairo + Fontconfig + GdkPixbuf compatibility backend and standalone `ZuPather.AppImage` builder (`x86_64`), aligned with `ZuCompleluxe/compat/linux/`.

## Architecture
- **Win32 Shim (`win32_linux_gdi.c`, `win32_linux_user.c`, `win32_linux_io.c`)**:
  - Translates Win32 GDI, controls, menus, timers, file dialogs, clipboard, and process invocation (`--crash-report` / updater) onto native GTK3/Cairo/POSIX APIs using shared declarations from [`compat/common/win32_posix_shim.h`](../common/win32_posix_shim.h).
- **AppImage Builder (`build_linux.sh`)**:
  - Builds via CMake (`CMAKE_BUILD_TYPE=Release`) in `compat/linux/build/` (automatically falling back to `/tmp/zupather_linux_build` if the repository resides on a `noexec`/NTFS mount), caches `runtime-x86_64` in `compat/linux/build/cache/`, packages `compat/linux/build/ZuPather.AppImage` + `~/ZuPather-Linux/ZuPather.AppImage`, and invokes `sign_linux_artifacts.sh`.
- **Artifact Signing (`sign_linux_artifacts.sh`)**:
  - Generates & verifies `SHA256SUMS.txt` plus GPG detached signatures (`.asc`) and optional Sigstore `cosign` bundles (`.sigstore.json`) inside `compat/linux/build/` by default.

## Prerequisites
- **Void Linux**:
  ```bash
  sudo xbps-install -S gcc cmake pkg-config gtk+3-devel cairo-devel pango-devel gdk-pixbuf-devel fontconfig-devel libwebp-devel zstd-devel zlib-devel squashfs-tools
  ```
- **Debian / Ubuntu**:
  ```bash
  sudo apt install build-essential cmake pkg-config libgtk-3-dev libcairo2-dev libpango1.0-dev libgdk-pixbuf-2.0-dev libfontconfig1-dev libwebp-dev libzstd-dev zlib1g-dev squashfs-tools
  ```

## Usage
```bash
# Build & sign standalone AppImage -> compat/linux/build/ZuPather.AppImage (+ ~/ZuPather-Linux/ZuPather.AppImage)
bash compat/linux/build_linux.sh

# Launch
~/ZuPather-Linux/ZuPather.AppImage
```
