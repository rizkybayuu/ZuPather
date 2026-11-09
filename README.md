# ZuPather (v0.4.2)

> **Version:** 0.4.2 (Cross-Platform Windows & macOS Native Release, Cocoa/CoreGraphics Subsystem)  
> **Target Game:** *Zuma Deluxe* v1.0.0.1 & *ZuCompleluxe* Multi-Curve Framework  
> **Project Scope:** High-Precision Vector Path Editor, Asset Composer & Direct-to-Engine Exporter  
> **Core Language:** Pure C (C99 / Win32 GDI & macOS Cocoa/CoreGraphics)  
> **Changelog:** [CHANGELOG.md](CHANGELOG.md)  
> **License:** [LICENSE.md](LICENSE.md) (MIT License)

**ZuPather** is an open-source, high-precision visual vector path creation suite, level asset composer, and binary curve compiler engineered specifically for *Zuma Deluxe* (v1.0.0.1) and the extended *ZuCompleluxe* multi-curve engine. It bridges professional vector graphic design suites (such as **Affinity**, **Canva**, and **Adobe Illustrator**) with the proprietary binary curve format (`.dat`, `CURV`) required by the 2003 PopCap engine.

Built entirely in standalone C99 using native Win32 GDI/User32 APIs on Windows and Cocoa/CoreGraphics on macOS, ZuPather operates as a single unified executable with zero external runtime DLL dependencies, providing sub-pixel accuracy, real-time physics roll simulation, multi-layer visual composition, and direct-to-game level synchronization.

---

## Core Architecture & Engineering Philosophy

ZuPather is built around five foundational engineering principles:

### 1. Analytical Arc-Length Parameterization & Drift-Free Delta Quantization
In the *Zuma Deluxe* engine, rolling balls must traverse paths at a strictly uniform physical velocity. Standard parametric Bézier curves $B(t)$ evaluated uniformly across parameter $t \in [0, 1]$ suffer from velocity distortions ($\|B'(t)\| \neq \text{const}$), causing balls to accelerate on long spans and stall in sharp hairpin turns.
- **Continuous Numerical Integration**: ZuPather calculates cumulative curve arc length $S = \int_0^1 \|B'(t)\| dt$ using adaptive numerical subdivision.
- **Equidistant Sub-Pixel Resampling**: Paths are resampled at exactly **$\Delta s = 1.0\text{ pixel}$** spacing across the entire trajectory.
- **Drift-Free Delta Accumulation**: Coordinates in Zuma's binary `.dat` files are serialized as signed 8-bit relative deltas:
  $$\Delta x_i = \text{round}\left((x_i - x_{\text{prev}}) \times 100\right), \quad \Delta y_i = \text{round}\left((y_i - y_{\text{prev}}) \times 100\right)$$
  ZuPather maintains an internal fractional accumulator during rasterization, guaranteeing **zero cumulative floating-point rounding drift** across thousands of waypoints.

### 2. Standalone Single-Binary Architecture (Zero External Dependencies)
- **Native Win32 & macOS Subsystems**: ZuPather compiles directly into a standalone ~3.2 MB binary with zero third-party GUI framework overhead (no Electron, no Qt, no .NET runtime).
- **Embedded Asset Pipeline**: All required UI fonts (Atkinson Hyperlegible, JetBrains Mono), graphical controls, and application icons are compiled directly into the executable via native resource scripts (`res/zupather.rc` / macOS asset bundle).
- **High-Performance Double Buffering**: Smooth, flicker-free rendering on Windows 7, 8, 10, and 11 and macOS with instantaneous pan, zoom, and coordinate transform calculations.

### 3. Non-Destructive Canvas Project Model (`.zupath`)
- **Lossless Project State**: Working designs are stored as structured JSON projects (`.zupath`), preserving original Bézier control anchors, tangent handles, Frog shooter anchors, Treasure Point coin waypoints, Cutout overlays, Sprites, and background Alpha masks.
- **Multi-Curve Layout Support**: Native multi-track level definitions supporting from 1 path up to 10 independent concurrent active curves per level (`curve` through `curve10`), designed specifically to interface with the *ZuCompleluxe* extended engine.

### 4. Live 33 Affinity Blend Modes Engine
- Direct mathematical and visual parity with **Affinity** and *ZuCompleluxe v0.6+*: Normal, Darken, Multiply, Color Burn, Linear Burn, Darker Color, Lighten, Screen, Color Dodge, Add, Lighter Color, Overlay, Soft Light, Hard Light, Vivid Light, Linear Light, Pin Light, Hard Mix, Difference, Exclusion, Subtract, Divide, Hue, Saturation, Color, Luminosity, Average, Negation, Reflect, Glow, Contrast Negate, and Erase.

### 5. Safe Engine Synchronizer & Core Game File Protection
- **Levels.xml Synchronization**: Automatically parses, generates, and injects `<Graphics>` declarations, track counts, and progression assignments directly into Zuma's `levels.xml`.
- **Automatic Safety Backups**: Every write or export operation to the game directory automatically generates a timestamped `levels.xml.bak` fallback.
- **Vanilla Level Integrity Protection**: Official original Zuma Deluxe levels registered in `StageProgression` are strictly locked and protected against inadvertent renaming, deletion, or overwriting.

---

## Complete Keyboard Shortcuts & Controls Reference

ZuPather features dedicated context-sensitive hotkeys and mouse actions across its primary workflows. Press **`F1`** at any time to toggle the on-screen Clay HUD guide overlay.

### General & Viewport Controls (All Modes)

| Shortcut | Action | Description |
| :--- | :--- | :--- |
| `Ctrl + N` | New Canvas Project | Creates a blank project with custom resolution (default: 640x480). |
| `Ctrl + O` | Open Project / Import | Opens a saved `.zupath` project or imports external vector formats. |
| `Ctrl + S` | Save Canvas Project | Opens the Save Canvas dialog with asset packaging & hazard safeguards. |
| `Ctrl + Z` | Undo Action | Reverts the last operation in the transactional snapshot history. |
| `Ctrl + Y` / `Ctrl + Shift + Z` | Redo Action | Re-applies the next action in the history ring buffer. |
| `Ctrl + P` | Toggle Simulation | Enters or exits the real-time dynamic ball roll simulation mode. |
| `Ctrl + ,` | Settings & Preferences | Configures GPU direct blit, HUD surface cache, theme, and safeguards. |
| `Ctrl + M` | Zuma Deluxe Map Manager | Opens the dual-pane level synchronizer and `levels.xml` bridge. |
| `Ctrl + L` | Layout Editor | Opens the interactive 134-element UI layout positioning editor. |
| `F1` | Toggle Guide HUD | Shows or hides the mode-specific on-screen guide overlay. |
| `F2` | Toggle Telemetry HUD | Shows or hides real-time coordinates, zoom level, and memory info. |
| `F11` | Toggle Borderless Fullscreen | Switches viewport between windowed mode and borderless fullscreen. |
| `Space + LMB Drag` | Pan Viewport | Smoothly pans the working canvas across any zoom tier. |
| `Mouse Wheel` | Viewport Zoom | Seamlessly zooms in or out centered at cursor position (0.25x - 8.0x). |

### 1. Curve Path Mode (Vector Pen Tool)

| Shortcut / Input | Action | Description |
| :--- | :--- | :--- |
| `LMB Click` (Empty Canvas) | Place Anchor Node | Appends a new Bézier anchor node to the active curve. |
| `LMB Drag` (Node Placement) | Extrude Tangents | Pulls out smooth continuous cubic Bézier tangent handles. |
| `LMB Click + Drag` (Node/Handle) | Move Element | Translates the clicked anchor node or individual tangent handle. |
| `Shift + LMB Drag` | Angle-Snap Tangent | Snaps tangent handles to exact 15-degree angular increments. |
| `Alt + LMB Click` (Handle) | Break Tangent Symmetry | Converts smooth continuous tangents into independent sharp corner handles. |
| `RMB Click` (on Node) | Delete Node | Removes the clicked anchor node and heals adjacent curve segment. |
| `Insert` / `Subdivide` | Subdivide Segment | Inserts a midpoint node into the active curve segment with arc preservation. |
| `Ctrl + R` | Reverse Path Direction | Reverses path start and skull pit endpoints for opposite roll direction. |
| `1 .. 9, 0` | Switch Active Track | Selects curve path #1 through #10 for multi-track editing (*ZuCompleluxe*). |

### 2. Curve Attribute & Clump Mode

| Shortcut / Input | Action | Description |
| :--- | :--- | :--- |
| `LMB Drag along Curve` | Paint Attribute Span | Paints the active attribute (Tunnel, Clump, Priority) onto curve intervals. |
| `T` | Toggle Tunnel Flag | Toggles in-tunnel bridge occlusion flag (`in_tunnel = 1`) on active span. |
| `C` | Toggle Clump Mode | Activates variable ball spacing and speed modifier editing. |
| `Mouse Wheel` (over Clump HUD) | Adjust Clump / Spacing | Modifies spacing from -1.00 (0.0 px freeze trap) to +1.00 (teleport jump). |
| `P` | Cycle Depth Priority | Increments rendering depth priority tier (`1 .. 20`). |
| `Delete` | Erase Attribute Span | Clears custom attribute spans on the selected curve interval. |

### 3. Level Asset Composer & Elements Mode

| Shortcut / Input | Action | Description |
| :--- | :--- | :--- |
| `F` | Select Frog Anchor | Activates central shooter placement mode (`gx`, `gy`). |
| `C` | Select Coin Placer | Activates Treasure Point coin waypoint positioning mode. |
| `LMB Click + Drag` (Frog/Coin) | Move Game Anchor | Repositions the frog shooter pad or treasure coin anchor interactively. |
| `B` | Cycle Blend Modes | Cycles through 33 Affinity blend modes on selected overlay sprite. |
| `RMB Click` (Overlay Sprite) | Blend Context Menu | Opens categorized 8-tier popup menu to choose exact blend mode. |
| `[ / ]` | Adjust Sprite Layer | Adjusts z-ordering of selected sprite or cutout layer. |

### 4. Live Game Simulation Preview Mode (`Ctrl + P`)

| Shortcut / Input | Action | Description |
| :--- | :--- | :--- |
| `Space` | Pause / Resume Roll | Pauses or unpauses real-time ball physics roll simulation. |
| `Mouse Wheel` | Adjust Roll Speed | Dynamically accelerates or decelerates simulated ball rolling speed. |
| `R` | Reset Simulation | Rewinds rolling marble chains back to the starting curve origin. |
| `1 .. 4` | Switch Layer View | Toggles preview layers (Full Composite, Tunnel Only, Balls Only, Wireframe). |
| `Esc` | Exit Preview | Returns immediately to interactive vector canvas editing mode. |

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

The starting coordinate $(x_0, y_0)$ is reconstructed from the first delta record:
$$x_0 = \frac{\Delta x_0}{100.0}, \quad y_0 = \frac{\Delta y_0}{100.0}$$
Subsequent coordinates are calculated iteratively:
$$x_i = x_{i-1} + \frac{\Delta x_i}{100.0}, \quad y_i = y_{i-1} + \frac{\Delta y_i}{100.0}$$

### 3. Extended Hybrid `ZPV1` Unconstrained Float32 Trailer (Optional)

At EOF of standard `.dat` binaries, ZuPather appends an unconstrained 32-bit floating-point trailer recognized natively by *ZuCompleluxe v0.6.2* (introduced `zumateleport.dll`) and *ZuCompleluxe v0.7+* (renamed to `zumapathattr.dll` & paired with `zumapriolayer.dll`):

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

| Feature / Dynamic | Zuma Deluxe Retail (2003) | ZuCompleluxe <= v0.6.1.4 | ZuCompleluxe v0.7+ (`zumapathattr.dll` & `zumapriolayer.dll`) |
| :--- | :--- | :--- | :--- |
| **Active Curve Tracks** | Max 3 tracks | Max 3 tracks (or 4 with mod) | **Up to 10 active tracks** (`curve1` .. `curve10`) |
| **Max Ball Spacing** | **40.6 px** (Clamped to vanilla limit) | 40.6 px (Clamped to vanilla limit) | **Dynamic Loose Spacing** ($\ge 40.7\text{ px}$ up to 57.5 px; introduced in v0.6.2) |
| **Portal Teleportation** | Unsupported (Falls back to max speed) | Unsupported (Falls back to max speed) | **Full Native Instant Portal Teleportation** (`+1.00`; introduced in v0.6.2 `zumateleport.dll`) |
| **Depth Priority Layers** | Tiers `0 .. 4` only (Heap overflow on $\ge 5$) | Tiers `0 .. 4` only (v0.6: `0..20` for Sprites/Cutouts) | **Extended Tiers `0 .. 20`** (Balls, Shadows, Holes, Sparkles, Sprites & Cutouts) |
| **Overlay Blend Modes** | 0 (Normal only) | Basic D3D7 Add/Multiply | **All 33 Affinity Blend Modes** (Zero-halo lock blending; introduced in v0.6) |
| **Animated Backgrounds** | Static images only (`.jpg` / `.png`) | Static images only | **Multi-Frame Animated WebP** (`zumawebpbg.dll`) |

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
│   └── sources.cmake             # Source file manifests for Windows & macOS
├── docs/                         # Reverse engineering specifications & architecture
│   ├── ZUMA_CURV_ATTRIBUTE_MODE_DESIGN.md
│   ├── ZUMA_CURV_PATH_SPECIFICATION.md
│   ├── ZUMA_ENGINE_MECHANICS_AND_ZUPATHER_INTEGRATION_GUIDE.md
│   ├── ZUMA_EXE_DEEP_TRACE_AND_LAYOUT_SPECIFICATION.md
│   ├── ZUMA_LAYOUT_EDITOR_PARITY_GUIDE.md
│   ├── ZUMA_LAYOUT_XML_SPECIFICATION.md
│   ├── ZUMA_LEVELS_XML_SPECIFICATION.md
│   ├── ZUMA_OVERLAY_BLEND_MODES_SPECIFICATION.md
│   └── ZUMA_UNMAPPED_AND_EXTENDED_LAYOUT_ELEMENTS.md
├── res/                          # Win32 resource definitions & compiler scripts
│   └── zupather.rc               # Resource script (icons, fonts, manifests)
├── src/                          # Modular C99 source files & headers
│   ├── compat/                   # macOS Cocoa & CoreGraphics compatibility layer
│   │   ├── win32_macos_gdi.m     # CoreGraphics & CoreText 2D vector renderer
│   │   ├── win32_macos_io.m      # ImageIO asset decoder/encoder & resolver
│   │   ├── win32_macos_shim.h    # Win32 API translation headers for macOS
│   │   └── win32_macos_user.m    # Cocoa windowing, NSView & event loop translation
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
│   ├── zupather_state.c / .h     # Global application state management & configuration
│   └── zupather_ui.c             # Win32 window procedure, message dispatcher & CLI entry
├── tests/                        # Automated regression and unit test suite
│   ├── run_tests.bat             # Standalone test runner script (21 unit tests)
│   ├── test_layout_roundtrip.c   # Regression test suite for layout roundtrip parity
│   └── test_teleport_roundtrip.c # Regression test suite for teleport & clamp safeguards
├── build_windows.bat             # Automated Windows 1-click build script
├── build_macos.command           # Automated macOS double-clickable console builder
├── CMakeLists.txt                # Unified cross-platform CMake build configuration
├── CHANGELOG.md                  # Comprehensive version release notes
├── LICENSE.md                    # MIT License notices & disclaimers
└── README.md                     # Project documentation
```

---

## Build Instructions

ZuPather builds out-of-the-box on both Windows and macOS using native compilers without external dependencies.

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

### 3. macOS Native Build (`build_macos.command`)
Double-click `build_macos.command` in Finder or run in Terminal:
```bash
./build_macos.command
```
Builds a universal macOS application bundle: **`ZuPather.app`** supporting Apple Silicon (ARM64) and Intel (x86_64) using Apple Clang and native Cocoa/CoreGraphics frameworks.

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

---

## License & Legal Disclaimer

- **Trademarks & Copyrights**: *Zuma* and *Zuma Deluxe* are registered trademarks and copyrights of **PopCap Games, Inc.** (a subsidiary of **Electronic Arts Inc.**). Retail distributions analyzed represent releases through **GameHouse, Inc.** and **Steam**.
- **Non-Commercial Tooling & Research**: This repository is an independent reverse engineering and level tooling project conducted strictly for educational, preservation, and interoperability purposes under statutory exemptions (e.g., Title 17 U.S.C. § 1201(f)). It is not affiliated with or endorsed by PopCap Games, Electronic Arts, or GameHouse.
- **No Proprietary Assets Distributed**: This repository does not distribute proprietary game archives (`.pak`), vanilla background artwork, game music/soundtracks, or retail executables. Users must own an authentic retail copy of *Zuma Deluxe* to test and run exported levels in the game.
- **Source Code License**: All original code, tools, resources, and documentation in this repository are licensed under the [MIT License](LICENSE.md).
