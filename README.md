# ZuPather (v0.7.2)

> **Version:** 0.7.2 (Cross-Platform Windows, Linux & macOS Native Release — Win32 GDI, Linux GTK3/Cairo AppImage & macOS Cocoa/CoreGraphics App; desktop-only, no iOS)  
> **Target Game:** *Zuma Deluxe* v1.0.0.1 & *ZuCompleluxe* Multi-Curve Framework  
> **Project Scope:** High-Precision Vector Path Editor, Asset Composer & Direct-to-Engine Exporter  
> **Core Language:** Pure C (C11 / Win32 GDI, Linux GTK3/Cairo & macOS Cocoa/CoreGraphics)  
> **Repositories:** [GitHub](https://github.com/rizkybayuu/ZuPather) | [GitLab](https://gitlab.com/rizkybayuu/ZuPather)  
> **Website:** [rizkybayuu.github.io/projects/ZuPather](https://rizkybayuu.github.io/projects/ZuPather)  
> **Community Discord:** [discord.gg/8cgTdExQUJ](https://discord.gg/8cgTdExQUJ)  
> **Changelog:** [CHANGELOG.md](CHANGELOG.md)  
> **Security & Signing Policy:** [SECURITY.md](SECURITY.md)  
> **License:** [LICENSE.md](LICENSE.md) (GNU GPLv3)

**ZuPather** is an open-source, high-precision visual vector path creation suite, level asset composer, and binary curve compiler engineered specifically for *Zuma Deluxe* (v1.0.0.1) and the extended *ZuCompleluxe* multi-curve engine. It bridges professional vector graphic design suites (such as **Affinity**, **Canva**, and **Adobe Illustrator**) with the proprietary binary curve format (`.dat`, `CURV`) required by the 2003 PopCap engine.

Built entirely in standalone C11 using native Win32 GDI/User32 APIs on Windows, GTK3/Cairo/PangoCairo (`ZuPather.AppImage`) on Linux, and Cocoa/CoreGraphics/CoreText/ImageIO (`ZuPather.app`) on macOS, ZuPather operates with zero Electron/Qt/.NET overhead, providing sub-pixel accuracy, real-time physics roll simulation, multi-layer visual composition, **ExtraVar (`when="..."` / `<Variant>`)** conditional level authoring (`ZuCompleluxe v0.8.1+`), and direct-to-game level synchronization.

---

## Core Architecture & Engineering Philosophy

ZuPather is built around five foundational engineering principles:

### 1. Analytical Arc-Length Parameterization & Drift-Free Delta Quantization
In the *Zuma Deluxe* engine, rolling balls must traverse paths at a strictly uniform physical velocity. Standard parametric Bézier curves `B(t)` evaluated uniformly across parameter `t in [0, 1]` suffer from velocity distortions (`||B'(t)|| != const`), causing balls to accelerate on long spans and stall in sharp hairpin turns.
- **Continuous Numerical Integration**: ZuPather calculates cumulative curve arc length `S = integral(0..1) ||B'(t)|| dt` using adaptive numerical subdivision.
- **Equidistant Sub-Pixel Resampling**: Paths are resampled at exactly **`Δs = 1.0 pixel`** spacing across the entire trajectory.
- **Drift-Free Delta Accumulation**: Coordinates in Zuma's binary `.dat` files are serialized as signed 8-bit relative deltas:
  ```text
  dx_i = round((x_i - x_prev) * 100),    dy_i = round((y_i - y_prev) * 100)
  ```
  ZuPather maintains an internal fractional accumulator during rasterization, guaranteeing **zero cumulative floating-point rounding drift** across thousands of waypoints.

### 2. Standalone Single-Binary Architecture (Zero External Dependencies)
- **Native Win32, Linux GTK3/Cairo & macOS Cocoa/CoreGraphics Subsystems**: ZuPather compiles directly into a standalone binary (`~5 MB` on Windows, `~6 MB` `ZuPather.AppImage` on Linux, and a self-contained `ZuPather.app` bundle on macOS) with zero third-party GUI framework overhead (no Electron, no Qt, no .NET runtime).
- **Embedded Asset Pipeline**: All required UI fonts (Atkinson Hyperlegible, JetBrains Mono), graphical controls, and application icons are compiled directly into the executable via native resource scripts (`res/zupather.rc` on Windows, bundled `AppDir` resources on Linux, and `Contents/Resources/` on macOS).
- **System-RAM 32-bit DIB Rendering & Streaming WebP Playback**: Persistent 32-bit DIB backbuffer compositing, 16:16 fixed-point direct software blitting/rotation, lightweight RIFF `ANMF` streaming animated WebP decoding with SSE2 compositing and automatic hibernation when hidden or paused, and lazy active-theme overlay masking deliver low-RAM zero-stall interaction on Windows XP SP3 through Windows 11, Linux (`ZuPather.AppImage`), and macOS (`10.9+` Intel / `11.0+` Apple Silicon through `macOS 26 Tahoe`).

### 3. Non-Destructive Canvas Project Model (`.zupath`) & Live Layer Compositing
- **Lossless Project State**: Working designs are stored as structured JSON projects (`.zupath`), preserving original Bézier control anchors, tangent handles, Frog shooter anchors, Treasure Point coin waypoints, Cutout overlays, Sprites, and background Alpha masks, including non-destructive **Replace Image...** artwork swapping on existing overlays.
- **Multi-Curve Layout Support**: Native multi-track level definitions supporting from 1 path up to 10 independent concurrent active curves per level (`curve` through `curve10`), designed specifically to interface with the *ZuCompleluxe* extended engine.
- **Interactive View Toggles, Rolling Balls & Colorblind Symbols (`v0.7.3+`)**: Dedicated top **Views** sections across all `[F2]` HUD panels toggle **Rolling Balls (`Ctrl+L`)**, **3D Rolling Balls (`Ctrl+Shift+D`)**, **Colorblind Mode (`v0.7.3+`)**, **Animate WebP & Spritesheet**, individual element/overlay layers, and numbered `when="..."` variants (`Alt+1..9` / `Alt+0` majority-anchored toggle), with strict click/selection locking for hidden layers.

### 4. Live 33 Affinity Blend Modes Engine
- Direct mathematical and visual parity with **Affinity** and *ZuCompleluxe v0.6+*: Normal, Darken, Multiply, Color Burn, Linear Burn, Darker Color, Lighten, Screen, Color Dodge, Add, Lighter Color, Overlay, Soft Light, Hard Light, Vivid Light, Linear Light, Pin Light, Hard Mix, Difference, Exclusion, Subtract, Divide, Hue, Saturation, Color, Luminosity, Average, Negation, Reflect, Glow, Contrast Negate, and Erase.

### 5. Safe Engine Synchronizer & Core Game File Protection
- **Levels.xml Synchronization**: Automatically parses, generates, and injects `<Graphics>` declarations, track counts, and progression assignments directly into Zuma's `levels.xml` with high-precision (`0.001` clamp, `%.4f` trimmed XML floats).
- **Strict Reserved Engine & Directory ID Protection**: Blocks reserved Zuma engine/directory names (`cached_thumbnails`, `perm_thumbnails`, `zupather_thumbnails`, `levels`, `images`, `imagescustomres`, `properties`, `sounds`, `music`, `fonts`, `canvas`, `bak`, `random`, `none`, `sequence`, `default`, `null`, and Windows DOS device names) when creating, saving, exporting, or renaming levels.
- **Automated `levels/zupather_thumbnails/<id>.jpg` (`320x240`) Export & Sync**: Exporting a canvas to Zuma maps renders a `320x240` `4:3` cropped composite JPEG thumbnail (background color/image, `<Sprite>` layers `0..9` sorted by `(pri, xml_order)`, and rotated merged skulls) into `levels/zupather_thumbnails/<id>.jpg`, clears stale `cached_thumbnails/<id>.*`, and synchronizes thumbnails on map rename/delete.
- **Adaptive Rolling Ball Preview Palette (`6..256` Colors) & Live Folder Refresh**: Defaults to the 6 vanilla spheres and automatically adapts to all `baBall*` sprites discovered in the linked Zuma Deluxe folder (`resources.xml`, `resources_extra.xml`, `imagescustomres/`, `images/`, up to `256` colors), refreshing immediately when switching or toggling the linked folder.
- **Automatic Safety Backups**: Every write or export operation to the game directory automatically generates a timestamped `levels.xml.bak` fallback.
- **Vanilla Level Integrity Protection**: Official original Zuma Deluxe levels registered in `StageProgression` are strictly locked and protected against inadvertent renaming, deletion, or overwriting.

---

## Keyboard Shortcuts & Controls Reference

ZuPather features a streamlined, context-sensitive hotkey architecture strictly adhering to the **One Function = One Shortcut** standard across Windows, Linux, and macOS.

All shortcuts are documented interactively inside the application's 6-card reference dialog via **Help -> Keyboard Shortcuts...** (or by pressing **`Ctrl + H`**), covering editing tools, curve submodes, **Views & Layers**, and numbered **Variants (When)** toggles.

---

## Technical Specifications: Binary Curve Format (`.dat`)

*Zuma Deluxe* native `.dat` files store compiled trajectories as an arc-length resampled stream with relative 8-bit deltas:

### 1. Standard 16-Byte Header

```
Offset  Type      Field       Value / Description
+0x00   uint32_t  magic       0x56525543 ("CURV" in ASCII Little-Endian)
+0x04   int32_t   version     2 (Always 2 in retail Zuma Deluxe)
+0x08   int32_t   edit_type   0 = Raw control points, 1 = Dense equidistant waypoints
+0x0C   int32_t   num_points  Total point count N in the path stream
```

### 2. Dense Point Stream (N * 4 Bytes)

```
[Waypoint Record: Offset +0x10 onwards, 4 bytes each]
Byte 0: int8_t   delta_x     Relative X step * 100 (-128 .. 127)
Byte 1: int8_t   delta_y     Relative Y step * 100 (-128 .. 127)
Byte 2: uint8_t  flags       Bit 0: In-Tunnel flag (1 = under cutout bridge)
Byte 3: uint8_t  priority    Depth priority tier (0..4 = Vanilla Zuma Deluxe native layers, 5..20 = Extended layers in ZuCompleluxe v0.7+ / Max 20)
```

The starting coordinate `(x_0, y_0)` is reconstructed from the first delta record:
```text
x_0 = dx_0 / 100.0,    y_0 = dy_0 / 100.0
```
Subsequent coordinates are calculated iteratively:
```text
x_i = x_{i-1} + dx_i / 100.0,    y_i = y_{i-1} + dy_i / 100.0
```

### 3. Extended Hybrid `ZPV1` Unconstrained Float32 Trailer (Optional)

At EOF of standard `.dat` binaries, ZuPather appends an unconstrained 32-bit floating-point trailer recognized natively by *ZuCompleluxe v0.7+* (`zumapathattr.dll` & `zumapriority.dll`; originally introduced in v0.6.2):

```
Offset       Type       Field        Description
+0x00        char[4]    magic        "ZPV1" (0x3156505A)
+0x04        uint32_t   count        Total waypoint count (N)
[Waypoint Records: N * 10 Bytes]
+0x08 + i*10 float      x            Exact 32-bit IEEE-754 sub-pixel X coordinate
+0x0C + i*10 float      y            Exact 32-bit IEEE-754 sub-pixel Y coordinate
+0x10 + i*10 uint8_t    flags        Bit 0: Tunnel | Bit 7 (0x80): ZPV1_FLAG_TELEPORT
+0x11 + i*10 uint8_t    priority     Extended priority depth tier (1..20)
```

---

## Engine Compatibility Matrix

| Feature / Dynamic | Zuma Deluxe Retail (2003) | ZuCompleluxe <= v0.6.1.4 | ZuCompleluxe v0.7+ (`zumapathattr.dll`, `zumapriority.dll`, `zumablends.dll`) |
| :--- | :--- | :--- | :--- |
| **Active Curve Tracks** | Max 3 tracks | Max 3 tracks (or 4 with mod) | **Up to 10 active tracks** (`curve1` .. `curve10`) |
| **Max Ball Spacing** | **40.6 px** (Clamped to vanilla limit) | 40.6 px (Clamped to vanilla limit) | **Dynamic Loose Spacing** (`>= 40.7 px` up to `57.5 px`; introduced in v0.6.2) |
| **Portal Teleportation** | Unsupported (Falls back to max speed) | Unsupported (Falls back to max speed) | **Full Native Instant Portal Teleportation** (`+1.00`; `zumapathattr.dll`, introduced in v0.6.2) |
| **Depth Priority Layers** | Tiers `0 .. 4` only (Heap overflow on `>= 5`) | Tiers `0 .. 4` only (v0.6: `0..20` for Sprites/Cutouts) | **Extended Tiers `0 .. 20`** (Balls, Shadows, Holes, Sparkles, Sprites & Cutouts) |
| **Overlay Blend Modes** | 0 (Normal only) | Basic D3D7 Add/Multiply | **All 33 Affinity Blend Modes** (Zero-halo lock blending; introduced in v0.6) |
| **Animated Backgrounds** | Static images only (`.jpg` / `.png`) | Static images only | **Multi-Frame Animated WebP** (`zumawebploader.dll` & `zumawebpplayer.dll`) |

## Repository Structure

```
ZuPather/
├── assets/                       # Embedded application assets & typography
│   ├── fonts/                    # High-legibility UI fonts (SIL Open Font License)
│   │   ├── AtkinsonHyperlegible-Bold.ttf
│   │   ├── AtkinsonHyperlegible-Regular.ttf
│   │   ├── JetBrainsMono-Bold.ttf
│   │   ├── JetBrainsMono-Regular.ttf
│   │   └── OFL.txt               # SIL Open Font License v1.1
│   └── media/                    # Application icons, sprites & reference visuals
│       ├── baBall*.png           # 11 ball preview sprites
│       ├── COIN.png              # Coin waypoint icon
│       ├── SKULL.png             # Skull pit marker
│       ├── SMALLFROGonPAD.png    # Central frog shooter icon
│       └── ZUpather.ico          # Multi-resolution application icon
├── cmake/                        # Modular CMake build scripts
│   └── sources.cmake             # Source file manifests for Windows & Linux
├── docs/                         # Reverse engineering specifications & signing guides
│   ├── SIGNING_AND_TRUST.md      # SignPath Foundation, CI signing & verification guide
│   ├── ZUMA_CURV_ATTRIBUTE_MODE_DESIGN.md
│   ├── ZUMA_CURV_PATH_SPECIFICATION.md
│   ├── ZUMA_ENGINE_MECHANICS_AND_ZUPATHER_INTEGRATION_GUIDE.md
│   ├── ZUMA_EXE_DEEP_TRACE_AND_LAYOUT_SPECIFICATION.md
│   ├── ZUMA_LAYOUT_EDITOR_PARITY_GUIDE.md
│   ├── ZUMA_LAYOUT_XML_SPECIFICATION.md
│   ├── ZUMA_LEVELS_XML_SPECIFICATION.md
│   ├── ZUMA_OVERLAY_BLEND_MODES_SPECIFICATION.md
│   └── ZUMA_UNMAPPED_AND_EXTENDED_LAYOUT_ELEMENTS.md
├── compat/                       # Cross-platform compatibility layers (aligned with ZuCompleluxe)
│   ├── ARCHITECTURE.md           # Compatibility layer boundary & layout overview
│   ├── common/                   # Shared Win32 shim headers (non-Windows targets)
│   │   └── win32_posix_shim.h
│   ├── linux/                    # Linux GTK3/Cairo/PangoCairo/GdkPixbuf backend & AppImage builder
│   │   ├── README.md
│   │   ├── build_linux.sh
│   │   ├── sign_linux_artifacts.sh
│   │   ├── win32_linux_gdi.c
│   │   ├── win32_linux_io.c
│   │   └── win32_linux_user.c
│   ├── macos/                    # Native macOS Cocoa/CoreGraphics backend & .app packager
│   │   ├── README.md
│   │   ├── build_macos.command
│   │   ├── build_macos.sh
│   │   ├── win32_macos_gdi.m
│   │   ├── win32_macos_io.m
│   │   └── win32_macos_user.m
│   └── windows/                  # WinXP SP3 shims & embedded BearSSL TLS 1.2 client
│       ├── win32_tls12_http.c
│       ├── win32_tls12_http.h
│       ├── win32_tls12_trust_anchors.h
│       └── win32_xp_compat.c
├── res/                          # Win32 resource definitions & compiler scripts
│   ├── zupather.manifest         # Win32 UAC asInvoker & Common-Controls 6.0 manifest
│   └── zupather.rc               # Resource script (icons, fonts, manifests)
├── src/                          # Modular C11 source files & headers
│   ├── ui/                       # Modern declarative layout engine (Clay integration)
│   │   ├── clay.h                # Single-header declarative layout engine
│   │   ├── zupather_clay.c       # Symmetrical layout definitions (HUD, Settings, Modals)
│   │   └── zupather_clay.h       # Clay layout headers & geometry bindings
│   ├── ai_psd_path.c / .h        # Affinity, Adobe AI/EPS & Photoshop PSD vector parser
│   ├── bezier_path.c / .h        # Bézier math, arc-length integration & delta quantization
│   ├── canvas_render.c / .h      # High-performance GDI canvas renderer & 33 blend modes
│   ├── dialog_modals.c / .h      # Themed modal dialogs, Map Manager & Settings suite
│   ├── hud_overlay.c / .h        # Viewport navigation bar, tools, zoom & status indicators
│   ├── image_loader.c / .h       # Asset decoding pipeline (stb_image integration)
│   ├── layout_editor.c / .h      # Interactive layout editor, coordinate spaces & XML roundtrip
│   ├── level_io.c / .h           # Binary CURV (.dat) serializer & XML parser
│   ├── level_progression.c / .h  # Zuma Deluxe stage progression resolver & mapper
│   ├── svg_path.c / .h           # SVG vector command tokenizer & path generator
│   ├── undo_redo.c / .h          # Transactional history & undo/redo command stack
│   ├── zupather_error_report.c / .h # Clay diagnostic crash reporter & handler
│   ├── zupather_state.c / .h     # Global application state management & configuration
│   └── zupather_ui.c             # Win32 window procedure, message dispatcher & CLI entry
├── tests/                        # Automated regression and unit test suite
│   ├── run_tests.bat             # Standalone test runner script (21 unit tests)
│   ├── test_layout_roundtrip.c   # Regression test suite for layout roundtrip parity
│   └── test_teleport_roundtrip.c # Regression test suite for teleport & clamp safeguards
├── build_windows.bat             # Automated Windows 1-click build script
├── CMakeLists.txt                # Unified cross-platform CMake build configuration
├── CHANGELOG.md                  # Comprehensive version release notes
├── LICENSE.md                    # GNU GPLv3 license & third-party notices
└── README.md                     # Project documentation
```

---

## Download & Installation Instructions

ZuPather is a **desktop-only** application (**Windows**, **Linux**, and **macOS** -- no Android or iOS build). Download prebuilt releases from [GitHub Releases](https://github.com/rizkybayuu/ZuPather/releases) or [GitLab Releases](https://gitlab.com/rizkybayuu/ZuPather/-/releases).

### Option 1 (Recommended): Install via ZuLauncher (Desktop)
1. Install [**ZuLauncher**](https://github.com/rizkybayuu/ZuLauncher/releases) (`v0.2.3+`) on Windows, Linux, or macOS.
2. Open your *Zuma Deluxe* folder inside ZuLauncher and launch the **ZuPather** wizard to download and manage ZuPather automatically.

### Option 2: Standalone Installation

- **Windows (`Windows XP SP3+`, `x86` / `x64`):**
  1. Download and extract **`ZuPather-v0.7.2-windows-x86-32bit.zip`**.
  2. Run **`ZuPather.exe`** directly (no installer, Python, Qt, or .NET runtime required).
  3. Select your *Zuma Deluxe* folder inside ZuPather to preview balls/skins, edit curves/layouts, and export levels safely (with automatic `levels.xml.bak` backups).
- **Linux (`x86_64`, `GLIBC 2.35+`):**
  ```bash
  tar -xzf ZuPather-v0.7.2-linux-x86_64-64bit.tar.gz
  chmod +x ZuPather.AppImage
  ./ZuPather.AppImage
  ```
  On first launch, `ZuPather.AppImage` automatically registers desktop and icon entries under `~/.local/share/`.
- **macOS (`OS X 10.9+` Intel `x86_64` / `macOS 11.0+` Apple Silicon `arm64`):**
  1. Extract **`ZuPather-v0.7.2-macos-<arch>-64bit.tar.gz`** and move `ZuPather.app` to `/Applications` (or any folder).
  2. Clear quarantine for the ad-hoc signed bundle on first launch:
     ```bash
     xattr -dr com.apple.quarantine ZuPather.app
     ```
  3. Open `ZuPather.app` and link your *Zuma Deluxe* folder.

---

## Build Instructions

ZuPather builds out-of-the-box on both Windows and Linux using native compilers without external dependencies.

### 1. Windows Native Build (`build_windows.bat`)
Run the self-contained automated build script in a command prompt:
```cmd
build_windows.bat
```
*(Append `--no-pause` for automated pipelines or `--test` to execute unit tests automatically).*

The build script will:
1. Detect installed compilers adaptively (MinGW-w64 GCC, Clang, or MSVC).
2. Compile application resources via `windres.exe` (`res/zupather.rc`).
3. Compile all C source modules into the single unified binary: **`ZuPather.exe`** (~3.3 MB).
4. Perform binary verification and report compiled artifact size.

### 2. Windows CMake Build
```cmd
mkdir build
cd build
cmake -G "Visual Studio 17 2022" -A x64 ..
cmake --build . --config Release
```
*Or using MinGW Makefiles:*
```bash
cmake -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release ..
cmake --build . --config Release
```

### 3. Linux Native Build (`compat/linux/build_linux.sh`)
Run in Terminal:
```bash
bash compat/linux/build_linux.sh
```
Builds and signs **`compat/linux/build/ZuPather.AppImage`** plus **`compat/linux/build/ZuPather-v0.7.2-linux-x86_64-64bit.tar.gz`** (and mirrors a ready-to-launch copy to `~/ZuPather-Linux/ZuPather.AppImage`). On non-exec/NTFS mounts, compilation automatically stages in `/tmp/zupather_linux_build` before publishing into `compat/linux/build/`.

### 4. macOS Native Build (`compat/macos/build_macos.sh`)
Run in Terminal from repository root (requires CMake, Xcode Command Line Tools, `libwebp`, and `zstd`):
```bash
# Apple Silicon (arm64, min macOS 11.0)
bash compat/macos/build_macos.sh --arm64

# Intel (x86_64, min macOS 10.9)
bash compat/macos/build_macos.sh --x86_64 --minos 10.9

# Universal binary (arm64 + x86_64)
bash compat/macos/build_macos.sh --universal
```
Builds, audits (`otool -L`), ad-hoc signs, and packages **`compat/macos/build/ZuPather.app`** plus **`compat/macos/build/ZuPather-v0.7.2-macos-<arch>-64bit.tar.gz`**. A direct Clang fallback script is also provided at `compat/macos/build_macos.command --no-pause`.

---

## Supported Operating Systems & Minimum / Maximum Specifications

ZuPather targets **3 desktop operating systems only** (**Windows**, **Linux**, and **macOS** — no iOS/mobile build):

| Operating System | Minimum Specification | Maximum / Latest Supported | Official Package |
| :--- | :--- | :--- | :--- |
| **Windows** (`x86` / `x64`) | **Windows XP SP3** (32-bit `x86`, non-SSE2 `i686`, zero non-system DLLs) | **Windows 11** (`x64` / WoW64) | `ZuPather-v0.7.2-windows-x86-32bit.zip` (`ZuPather.exe`) |
| **Linux** (`x86_64`) | **64-bit `x86_64` distro with `GLIBC 2.35+`** (Ubuntu 22.04+, Debian 12+, Fedora 36+, Void, Arch, SteamOS) | **Current Rolling / Latest Linux `x86_64`** | `ZuPather-v0.7.2-linux-x86_64-64bit.tar.gz` (`ZuPather.AppImage`) |
| **macOS** (`x86_64` / `arm64`) | **OS X 10.9 Mavericks** (Intel `x86_64`) / **macOS 11.0 Big Sur** (Apple Silicon `arm64`) | **macOS 26 Tahoe** (`x86_64` & `arm64`) | `ZuPather-v0.7.2-macos-<arch>-64bit.tar.gz` (`ZuPather.app`) |

### Running Regression & Unit Tests
ZuPather includes an automated test runner validating layout roundtrip integrity, word-boundary preservation, and curve safeguards:
```cmd
tests\run_tests.bat
```

---

## Headless Command-Line Interface (CLI)

In addition to the interactive GUI, `ZuPather.exe` provides a comprehensive headless CLI:

### 1. Compile SVG Path to Zuma Binary `.dat`
```cmd
ZuPather.exe svg2dat track.svg track.dat --step 1.0
```

### 2. Decompile Zuma Binary `.dat` to SVG Vector Path
```cmd
ZuPather.exe dat2svg track.dat track.svg --res 640x480
```

### 3. Inspect Path Characteristics & Tunnel Density
```cmd
ZuPather.exe info "levels/coaster/coaster.dat"
```

### 4. Generate `levels.xml` Snippet from Project
```cmd
ZuPather.exe genxml my_project.zupath
```

---

## Third-Party Dependencies & Verified Sources

ZuPather links and utilizes the following verified open-source libraries and typefaces:

- **[Clay (High Performance UI Layout Engine)](https://github.com/nicbarker/clay)**: Authored by Nic Barker. Licensed under the [zlib License](https://github.com/nicbarker/clay/blob/main/LICENSE.md). Fast, declarative, single-header C99 flexbox-like layout engine powering ZuPather's proportional, symmetrical dialog architectures and modern GUI component layouts.
- **[Google libwebp (v1.4.0)](https://github.com/webmproject/libwebp)**: Developed by Google LLC and the WebM Project. Licensed under the [BSD 3-Clause License](https://github.com/webmproject/libwebp/blob/main/COPYING). Provides high-performance hardware/software decoding and animation demuxing for animated WebP overlays in ZuCompleluxe.
  - **Official Google WebM Distribution URL**: [`https://storage.googleapis.com/downloads.webmproject.org/releases/webp/libwebp-1.4.0-windows-x64.zip`](https://storage.googleapis.com/downloads.webmproject.org/releases/webp/libwebp-1.4.0-windows-x64.zip)
- **[Zstandard (zstd)](https://github.com/facebook/zstd)**: Developed by Yann Collet and Meta Platforms, Inc. Licensed under the [BSD 3-Clause License](https://github.com/facebook/zstd/blob/dev/LICENSE). Statically linked (`libzstd`) for fast decompression of Affinity binary chunk streams with zero runtime DLL footprint.
  - **Official Meta GitHub Release URL**: [`https://github.com/facebook/zstd/releases`](https://github.com/facebook/zstd/releases)
- **[Atkinson Hyperlegible](https://fonts.google.com/specimen/Atkinson+Hyperlegible)**: Copyright (c) 2020-2021, Braille Institute of America, Inc. Licensed under the [SIL Open Font License 1.1](assets/fonts/OFL.txt). Engineered to provide maximum character distinction for UI labels, menus, and viewport controls.
- **[JetBrains Mono](https://www.jetbrains.com/lp/mono/)**: Copyright (c) 2020 JetBrains s.r.o. Licensed under the [SIL Open Font License 1.1](assets/fonts/OFL.txt). Utilized for monospace coordinate readouts, attribute inspector tables, and numerical telemetry.
- **[stb_image & stb_image_write](https://github.com/nothings/stb)**: Authored by Sean T. Barrett (nothings) and contributors. Released into the Public Domain / MIT Dual License. Provides C99 image raster ingestion.
- **[BearSSL 0.6](https://www.bearssl.org/)**: Copyright (c) 2016 Thomas Pornin. Licensed under the [MIT License](third_party/bearssl/LICENSE.txt). Embedded TLS 1.2 HTTPS client (`third_party/bearssl/`) for Windows XP SP3 and unpatched Windows 7 updater compatibility.
- **Colorblind Overlay Symbols (`assets/media/_baSymbol.jpg`) & Extra Sphere Sprites**: Handcrafted by **JCB (Jacob / [JCB Game Studios](https://www.youtube.com/channel/UCBM_XH5JYb8zZi8RMLl6ysg))**, contributed under mutual agreement for free, non-commercial *ZuCompleluxe* and *ZuPather* community distribution and software preservation (see [LICENSE.md](LICENSE.md)).

---

## Code Signing, Digital Signatures & Binary Verification

> **Code Signing Status (Windows — SignPath Foundation):** **Planned / Pending Re-Application (not yet active).** Automated CI signing jobs are pre-wired in GitHub Actions and GitLab CI, but current Windows release binaries are unsigned while initial community-visibility criteria are met. Verify all downloads via `SHA256SUMS.txt` and GPG2 `.asc` signatures.

Full policy and OS trust verification instructions are documented in [SECURITY.md](SECURITY.md) and [docs/SIGNING_AND_TRUST.md](docs/SIGNING_AND_TRUST.md).

- **GPG Signing Key Fingerprint:** `6CC86944895CFB3EFF3BE21553A09B141189CCAA`
- **Verify Release Checksums & Signature:**
  ```bash
  gpg --import KEYS.asc
  sha256sum -c SHA256SUMS.txt
  gpg --verify SHA256SUMS.txt.asc SHA256SUMS.txt
  ```

| Platform | Artifact | Signature Authority & Scheme | Fingerprint / Verification Command |
| :--- | :--- | :--- | :--- |
| **Windows** (`x86` WinXP SP3+ / `x64`) | `ZuPather-v0.7.2-windows-x86-32bit.zip` (`ZuPather.exe`) | **Planned:** SignPath Foundation HSM Authenticode (*pending re-application, currently unsigned*); **Active:** SHA-256 + GPG2 `.asc` | `gpg --import KEYS.asc && gpg --verify SHA256SUMS.txt.asc SHA256SUMS.txt` *(future: `Get-AuthenticodeSignature .\ZuPather.exe`)* |
| **Linux** (`x86_64`) | `ZuPather-v0.7.2-linux-x86_64-64bit.tar.gz` (`ZuPather.AppImage`), `SHA256SUMS.txt` | **SHA-256**, **GPG2** (`.asc`, [KEYS.asc](KEYS.asc)), keyless **Sigstore `cosign`** (`.sigstore.json`) | `gpg --import KEYS.asc && sha256sum -c SHA256SUMS.txt && gpg --verify SHA256SUMS.txt.asc SHA256SUMS.txt`<br>`cosign verify-blob --bundle ZuPather-v0.7.2-linux-x86_64-64bit.tar.gz.sigstore.json --certificate-oidc-issuer https://gitlab.com --certificate-identity-regexp "^https://gitlab\.com/rizkybayuu/ZuPather//" ZuPather-v0.7.2-linux-x86_64-64bit.tar.gz` |
| **macOS** (`x86_64` 10.9+ / `arm64` 11.0+) | `ZuPather-v0.7.2-macos-<arch>-64bit.tar.gz` (`ZuPather.app`) | **Ad-hoc signature** (`codesign --sign -`, not Apple Developer ID notarized) + **SHA-256** / **GPG2** (`.asc`) | `codesign --verify --deep --strict ZuPather.app`<br>`xattr -dr com.apple.quarantine ZuPather.app` *(first launch if downloaded via browser)* |

**Security & Clean-Room Properties:**
- **Official AppImage & Auto-Desktop Integration:** `ZuPather.AppImage` automatically registers `~/.local/share/applications/zupather.desktop` and `~/.local/share/icons/hicolor/256x256/apps/zupather.png` on launch, and verifies `ELF64` + `AI\x02` headers before atomic POSIX self-updates.
- **Self-Contained macOS App Bundle:** `compat/macos/build_macos.sh` enforces strict `otool -L` auditing and ad-hoc signing across `Contents/MacOS/ZuPather` and any bundled `Contents/Frameworks/*.dylib`.
- **Zero Telemetry & Clean-Room Only:** Zero bundled commercial game files, zero external credential reading, zero ad/analytics SDKs.

---

## Documentation

- **Path & Curve Specs**: [ZUMA_CURV_PATH_SPECIFICATION.md](docs/ZUMA_CURV_PATH_SPECIFICATION.md) | [ZUMA_CURV_ATTRIBUTE_MODE_DESIGN.md](docs/ZUMA_CURV_ATTRIBUTE_MODE_DESIGN.md)
- **XML & Layout Specs**: [ZUMA_LAYOUT_XML_SPECIFICATION.md](docs/ZUMA_LAYOUT_XML_SPECIFICATION.md) | [ZUMA_LEVELS_XML_SPECIFICATION.md](docs/ZUMA_LEVELS_XML_SPECIFICATION.md) | [ZUMA_LAYOUT_EDITOR_PARITY_GUIDE.md](docs/ZUMA_LAYOUT_EDITOR_PARITY_GUIDE.md) | [ZUMA_UNMAPPED_AND_EXTENDED_LAYOUT_ELEMENTS.md](docs/ZUMA_UNMAPPED_AND_EXTENDED_LAYOUT_ELEMENTS.md)
- **Blend Modes & Engine Specs**: [ZUMA_OVERLAY_BLEND_MODES_SPECIFICATION.md](docs/ZUMA_OVERLAY_BLEND_MODES_SPECIFICATION.md) | [ZUMA_ENGINE_MECHANICS_AND_ZUPATHER_INTEGRATION_GUIDE.md](docs/ZUMA_ENGINE_MECHANICS_AND_ZUPATHER_INTEGRATION_GUIDE.md) | [ZUMA_EXE_DEEP_TRACE_AND_LAYOUT_SPECIFICATION.md](docs/ZUMA_EXE_DEEP_TRACE_AND_LAYOUT_SPECIFICATION.md)
- **Ports & Trust**: [compat/ARCHITECTURE.md](compat/ARCHITECTURE.md) | [compat/linux/README.md](compat/linux/README.md) | [compat/macos/README.md](compat/macos/README.md) | [docs/SIGNING_AND_TRUST.md](docs/SIGNING_AND_TRUST.md) | [SECURITY.md](SECURITY.md)

---

## Community & Related Projects

- **Discord Community:** [discord.gg/8cgTdExQUJ](https://discord.gg/8cgTdExQUJ)
- **ZuLauncher (Multi-Platform ModLoader):** [GitHub](https://github.com/rizkybayuu/ZuLauncher) | [GitLab](https://gitlab.com/rizkybayuu/ZuLauncher)
- **ZuCompleluxe (Full Edition, 24 DLLs):** [GitHub](https://github.com/rizkybayuu/ZuCompleluxe) | [GitLab](https://gitlab.com/rizkybayuu/ZuCompleluxe) | [Website](https://rizkybayuu.github.io/projects/ZuCompleluxe)
- **ZuCompleluxe Lite (20 DLLs, Zero WebP):** [GitHub](https://github.com/rizkybayuu/ZuCompleluxe-lite) | [GitLab](https://gitlab.com/rizkybayuu/ZuCompleluxe-lite)
- **ZuLuxer (Zuma Luxor Enhanced, 18 DLLs):** [GitHub](https://github.com/rizkybayuu/ZuLuxer) | [GitLab](https://gitlab.com/rizkybayuu/ZuLuxer)

---

## License & Legal Disclaimer

- **Trademarks & Copyrights**: *Zuma* and *Zuma Deluxe* are registered trademarks and copyrights of **PopCap Games, Inc.** (a subsidiary of **Electronic Arts Inc.**). Retail distributions analyzed represent releases through **GameHouse, Inc.** and **Steam**.
- **Non-Commercial Tooling & Research**: This repository is an independent reverse engineering and level tooling project conducted strictly for educational, preservation, and interoperability purposes under statutory exemptions (e.g., Title 17 U.S.C. § 1201(f)). It is not affiliated with or endorsed by PopCap Games, Electronic Arts, or GameHouse.
- **No Proprietary Assets Distributed**: This repository does not distribute proprietary game archives (`.pak`), vanilla background artwork, game music/soundtracks, or retail executables. Users must own an authentic retail copy of *Zuma Deluxe* to test and run exported levels in the game.
- **Source Code License**: All original code, tools, resources, and documentation in this repository are licensed under the [GNU General Public License v3 (GPLv3)](LICENSE.md) -- derivative works and distributions incorporating ZuPather code must also release complete source code under GPLv3.
