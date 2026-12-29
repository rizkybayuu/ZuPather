# Changelog

All notable changes to the **ZuPather** level design suite will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.0.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [v0.7.2] - 2026-12-29

### Changed
- Lowered Intel `x86_64` macOS minimum deployment target from `10.14` to **`10.9 Mavericks`** (`arm64` remains `11.0 Big Sur`).
- Guarded `NSFontWeightMedium` (macOS 10.11+) in `compat/macos/win32_macos_user.m` with `@available(macOS 10.11, *)` fallback.
- Added `-mmacosx-version-min` and updated `Info.plist` version (`0.7.2`) in `compat/macos/build_macos.command`.

## [v0.7.1] - 2026-12-29

### Added
- **Full ExtraVar v0.8.3+ / ExtraSkin Support (`src/zupather_state.{h,c}`, `src/level_io.c`, `src/dialog_modals.c`, `src/undo_redo.c`, `src/canvas_render.c`, `src/hud_overlay.c`, `src/zupather_ui.c`)**:
  - Added lossless parsing, serialization, undo/redo, import, and export of all `<Variant ... />` shorthand attributes (`leveldispname`, `dir`, `curve`/`curve2..16`, `gx`, `gy`, `skullrot`, `space`, `drawcurve`, `drawtunnels`, `destroyall`, `curvecolor`, `bgcolor`, `firespeed`, `reloaddelay`, `difficulty`, `huerot`, `treasurefreq`, `partime`) and conditional child tags (`<DispName>`, `<Image>`, `<Dir>`, `<Curve>`, `<Frog when="...">`, `<SkullRot>`, `<CurveStyle>`, `<Var>`).
  - Added **Active Skin Switcher** in Overlay Tools HUD and `View -> Variants` (`Alt+1..9` / `Alt+0`): switching skins live updates the background image, `space` starfield, `bgcolor`, slot-1 `.dat` curve, effective frog `(gx, gy)`, title badge in status bar, and `when`-filtered elements.
  - Added 3-choice confirmation dialog when exporting a canvas with ExtraVar/ExtraSkin rules onto an original Zuma Deluxe map (`Override Original Map` with automatic `levels.xml.bak`, `Rename & Export Custom`, or `Cancel`).
  - Upgraded per-variant thumbnail generation to apply resolved `space`, `bgcolor`, image, curve `.dat`, and frog `(gx, gy)` overrides.
  - Added full per-skin `dispname`, Map Attribute, and Developer Attribute editing, 3-field `Manage Variants` modal, per-skin Replace Background Image, and `<Graphics dispname>` precedence over `CanvasTitle:` comments.
- **Authentic `Zuma.exe` Space Engine & `Zuma Luxor Enhanced` Pyramid Engine (`src/zupather_state.{h,c}`, `src/canvas_render.c`, `src/hud_overlay.c`, `src/zupather_ui.c`)**:
  - Replaced placeholder space dots with exact PopCap `Zuma.exe` `space` rendering (`imagescustomres/nebula1.*` -> `images/nebula1.*` -> `cached_images/nebula1.*`, 1,000 3-tier stars @ 100 Hz, vertical scroll `mUpdateCnt >> 2`).
  - Added authentic `Zuma Luxor Enhanced` (`zumaluxorport.dll`) two-pass upright directional pyramid rendering (`hole_rot.png` 19-frame fixed-sun shadow / `hole.png` under rolling balls, `15/15` directional `pitcover_<dir>.png` over rolling balls), guarded so non-Luxor mods keep `g_luxor_pyramid_mode = false`.

### Fixed
- **Cross-Directory Alpha Masking & Native RGBA PNG Isolation (`src/zupather_state.c`)**:
  - Resolved cross-directory `_ballalpha.gif` masks with exact-width preference, bilinear scaling fallback, and premultiplied alpha so extra-color balls in `cached_images/` render with clean circular borders.
  - Restricted native-RGBA PNG mask search to its own directory so Vanilla `_Hole.gif`/`_pitcover.gif` 8-point star masks never bleed onto Luxor or custom RGBA PNG assets.
- **Mod-Adaptive Rolling Ball Discovery & Exact `Zuma.exe` Rolling Speed (`src/zupather_state.c`, `src/canvas_render.c`)**:
  - Added `zp_is_zuma_module_enabled_any()` and exclusive highest-priority `resources_extra.xml` parsing while excluding `cached_images/` from legacy directory scans so each mod strictly loads its own ball set (e.g., `7` balls on `Zuma Luxor Enhanced`, `12` on `Zuma Compleluxe`, `6` on `Vanilla`).
  - Matched PopCap `Zuma.exe` `Ball::DrawBase` (`0x00403e20`) rolling cel rate (`1` cel per `1` waypoint) across both 2D and 3D preview modes with colorblind emblem alignment.

### Changed
- **Raised Capacity Limits & Heap-Allocated Safety (`src/zupather_state.h`, `src/ui/zupather_clay.h`, `src/undo_redo.c`, `src/level_io.c`, `src/dialog_modals.c`)**:
  - Raised limits to `64` variants, `128` coins/cutouts/sprites/bgalphas, `256` ExtraVar rules, and `64` Clay HUD variant rows.
  - Heap-allocated `UndoMemorySnapshot` dynamic arrays, XML import/open temp buffers, and stale-file pruner whitelist (`2048` entries) to prevent BSS bloat and 32-bit Windows stack overflows.
  - Protected all variant `.dat` curves, variant images, `CREDIT.txt`, and `README.txt` from stale-file pruning and guarded base `.dat`/`.zupath` writes when saving while a non-base skin is active.
- **Version Sync & CI Speedup (`CMakeLists.txt`, `res/zupather.{manifest,rc}`, `README.md`, `compat/*`, `.github/workflows/build.yml`, `.gitlab-ci.yml`, `docs/SIGNING_AND_TRUST.md`)**:
  - Synchronized all version metadata and documentation to `v0.7.1`, switched macOS CI to `macos-15`, removed duplicate tag trigger, and added concurrency cancellation.

## [0.7] - 2026-12-28

### Added
- **ZuLauncher Synced Linked-Folder Mode & Layered Asset Resolution (`src/zupather_state.{h,c}`, `src/layout_editor.c`, `src/level_io.c`, `src/dialog_modals.c`, `src/ui/zupather_clay.{h,c}`)**:
  - Auto-detects ZuLauncher host environments (`ZULAUNCHER_ROOT` or parent directory walk up to 4 levels), adds a 2-mode **Link Mode** selector in Settings (**ZuLauncher (Synced)** with an `extras/mods/*` **Mod Target** dropdown vs **External Zuma Folder**), and persists both modes independently in `canvas/zupathconf.inf` (`LinkMode`, `ZuLauncherMod`, `ExternalLevelsDir`, `ExternalRootDir`).
  - Resolves sprites (`SMALLFROGonPAD`, `COIN`, balls, skull, `_baSymbol`, `_ballalpha`), dual manifests (`properties/resources.xml` + `properties/resources_extra.xml`), `cached_images/`, and `layout.xml` across the full layered stack (`Mod -> Patch -> Vanilla Base`).
- **Native macOS Support (`macOS 10.14+` Intel `x86_64` & `macOS 11.0+` Apple Silicon `arm64`, up to `macOS 26 Tahoe`) (`compat/macos/win32_macos_{gdi,user,io}.m`, `compat/common/win32_posix_shim.h`, `compat/macos/build_macos.sh`, `CMakeLists.txt`, `.github/workflows/build.yml`)**:
  - Restored full desktop macOS support using the native Cocoa, CoreGraphics, CoreText, and ImageIO backend (`ZuPather.app`) with an in-window menu bar, keyboard shortcuts, owned modal parent handling, and the `compat/macos/build_macos.sh` CMake packager (`--arm64`, `--x86_64`, `--universal`, `--minos`, `--deps-prefix`), automated `Info.plist` HiDPI/version stamping, non-system `.dylib` bundling with a strict `otool -L` audit gate, and ad-hoc code signing producing `ZuPather-v0.7-macos-<arch>-64bit.tar.gz`.
  - Added the `build-macos` GitHub Actions CI job (`macos-26`, `arm64`) verifying bundle metadata, standalone library linkage, `codesign --verify --deep --strict`, and `--version` execution.
  - Added `--version`/`-v`, `--help`/`-h`, and `--crash-report <log_path>` CLI flag handling on macOS.
- **Dual-Manifest (`resources_extra.xml` -> `resources.xml`) Asset Resolution (`src/zupather_state.{h,c}`, `src/layout_editor.c`)**:
  - Added `zp_is_zuma_module_enabled()` and `zp_find_resource_manifest_image()` to inspect `properties/resources_extra.xml` (respecting `requires="..."` active sidecar modules) before `properties/resources.xml`, probing `imagescustomres/` -> manifest subdir -> `images/` across canvas preview and Layout Editor.
- **3-OS Minimum & Maximum Specifications (`README.md`)**:
  - Documented supported desktop OS targets and minimum/maximum version requirements across Windows, Linux, and macOS (desktop 3-OS scope only; no iOS).

### Changed
- **Cross-Platform Glue, Updater & Release Metadata (`src/zupather_error_report.c`, `src/zupather_state.c`, `src/dialog_modals.c`, `src/zupather_state.h`, `res/zupather.rc`, `compat/linux/build_linux.sh`, `compat/macos/build_macos.command`, `scripts/extract_release_meta.py`, `.gitlab-ci.yml`)**:
  - Added macOS system Dark Mode detection, native clipboard export, crash reporter platform labeling (`macOS`), and architecture-aware macOS release asset scoring (`arm64` / `x86_64` / `universal`), and bumped version metadata from `v0.6.1.2` to `v0.7`.
- **SignPath Foundation Status Clarification (`README.md`, `SECURITY.md`, `docs/SIGNING_AND_TRUST.md`)**:
  - Clarified that **SignPath Foundation** HSM Authenticode signing for Windows is **planned / pending re-application** (not currently active); Windows releases currently remain unsigned and are verified via SHA-256 checksums and GPG2 signatures.

### Fixed
- **Pure-Delta `baDotz_extra` Support in Linked Zuma Folder (`src/layout_editor.c`)**:
  - Updated `baDotz_extra` metadata from `11` to `6` cols, added fallback to `baDotz` when `baDotz_extra` is absent on disk (Patch-Only linked folders), and derived `sp->cols = sp->img.width / sp->img.height` dynamically so `90x15` (6-col ZuCompleluxe pure-delta), `15x15` (1-col ZuLuxer pure-delta), and `180x15` (legacy 12-col) sheets all slice cleanly.
- **Dynamic Multi-Grid Coin Spritesheet Dimensions & Alignment (`src/zupather_state.{h,c}`, `src/canvas_render.c`, `src/zupather_ui.c`, `src/layout_editor.c`)**:
  - Replaced fixed `36x36` single-column coin assumptions with `zupather_get_coin_frame_dims()` and manifest-driven `g_coin_cols`/`g_coin_rows` (`finalize_coin_grid_dims`), fixing misaligned coin sprites, marquee selection bounds, hover hit-testing/badges, ghost placement, and `HelpScreen` coin previews for custom multi-column or non-square coin sheets.
- **Widescreen `HelpScreen` & `DevHelpScreen` Layout Scaling & Dynamic Element Positioning (`src/layout_editor.c`)**:
  - Aligned `HelpScreen` (`scr == 8`) widget-origin math (`update_all_elements_canvas_rects`, `LayoutCanvasProc` drag offsets) with `Zuma.exe` / `zumareshandler.dll`, wired `Skull`, `Coin`, `Frog`, `SwapMouse`, `DoneBtn`/`WhateverBtn`, and `DontShowCheckbox` to dynamic `layout.xml` rects, and switched `HelpScreen`/`DevHelpScreen` compartment and typography scaling from vertical `vscale` to horizontal `hscale` (`rw / 900.0f`) for non-4:3 aspect ratios.

## [0.6.1.2] - 2026-12-10

### Fixed
- **Skull Rotation Renderer Direction & ZD <-> ZR Angle Parity (`src/canvas_render.c`, `src/bezier_path.h`, `docs/ZUMA_CURV_PATH_SPECIFICATION.md`)**:
  - Fixed reversed fixed-angle skull rotation in `collect_merged_preview_skulls()` (live preview, exported map thumbnails, and curve edit mode) by negating explicit Zuma Deluxe (`skullrot`) and Zuma's Revenge (`skull_rotation`) angles before passing them to the clockwise `draw_rotated_image_fast()` blitter, matching PopCap `Sexy::Graphics::DrawImageRotated` counter-clockwise (CCW) screen rotation across vanilla Zuma Deluxe (`Zuma.exe`), `ZuCompleluxe`, and Zuma's Revenge.
  - Corrected `zr_skull_rot_to_zp()` and `zp_skull_rot_to_zr()` from `(180 - deg) mod 360` to `(deg + 180) mod 360` since both Zuma Deluxe (`0 deg` = upright) and Zuma's Revenge (`180 deg` = upright) use CCW rotation differing only by a 180-degree offset, while preserving auto-tangent (`-1`) alignment (`end_angle + PI/2`) and rolling ball rotation unchanged.

## [0.6.1.1] - 2026-12-06

### Fixed
- **Linux `AppImage` `GLIBC_2.43` Compatibility & Automated CI GLIBC Ceiling Gate (`.github/workflows/build.yml`, `.gitlab-ci.yml`)**:
  - Pinned Linux AppImage CI builds across both GitHub Actions (`container: ubuntu:22.04`) and GitLab CI (`image: ubuntu:22.04`) to `ubuntu:22.04` (`GLIBC <= 2.35`), eliminating `GLIBC_2.43 not found` startup failures on Void Linux (`glibc 2.41`), Ubuntu 22.04/24.04, Debian 12/13, Mint, and SteamOS.
  - Added an automated `objdump -p` GLIBC symbol ceiling gate in both CI pipelines that fails the build if any symbol newer than `GLIBC_2.35` is linked.

### Changed
- **Uniform `ZuCompleluxe`-Standard Release Packaging & CI Gate Workflow (`.github/workflows/build.yml`, `.gitlab-ci.yml`, `compat/linux/build_linux.sh`, `scripts/extract_release_meta.py`, `README.md`, `SECURITY.md`, `docs/SIGNING_AND_TRUST.md`)**:
  - Standardized release package naming across Windows and Linux to `ZuPather-<tag>-windows-x86-32bit.zip` and `ZuPather-<tag>-linux-x86_64-64bit.tar.gz` paired with `SHA256SUMS.txt`, detached GPG `.asc` signatures, and `KEYS.asc`.
  - Aligned GitHub Actions and GitLab CI as pure build, PE/GLIBC audit, and artifact verification gates matching `ZuCompleluxe` prior to GPG-signed and VirusTotal-verified dual-host release publishing.

## [0.6.1] - 2026-12-05

### Added
- **`3D Rolling Balls` Engine Mode (`Ctrl+Shift+D`, Default OFF) (`src/zupather_state.{h,c}`, `src/canvas_render.c`, `src/hud_overlay.{h,c}`, `src/zupather_ui.c`, `src/ui/zupather_clay.{h,c}`, `src/dialog_modals.c`)**:
  - Added `3D Rolling Balls` (`RollingBalls3D` in `canvas/zupathconf.inf`, defaulting to `0` / OFF) across **Map Attribute -> Views**, **Curve Tools -> Views**, the **View** menu, **Settings & Preferences**, and **Keyboard Shortcuts**.
  - When OFF (default 2D mode), balls and Colorblind symbols render upright (`0 deg`) without 3D drop shadows; when ON, renders 3D drop shadows, 50-row sphere rolling animation strips (native Zuma `baBall*` strips or synthesized 50-row fallback strips), and path-tangent rotation for both rolling spheres and Colorblind symbols matching `ZuCompleluxe`.
- **Complete `VIEWS & LAYER VISIBILITY` Card & Scrollable `Settings & Preferences` Viewport (`src/ui/zupather_clay.{h,c}`, `src/dialog_modals.c`, `src/zupather_state.{h,c}`)**:
  - Added a symmetrical 6x2 `VIEWS & LAYER VISIBILITY` card containing all 12 view toggles synchronized 1:1 with the **View** menu and right-side `[F2]` HUD panels, wrapped Settings cards inside a scrollable viewport between pinned header and footer bars, and persisted `SettingsSafeguardIdx` (defaulting to rule `#1`: `1. Teleport Jump (+1.00 Hazard)`) and `SettingsScrollY` under `[UIState]` in `canvas/zupathconf.inf`.
- **Uniform Cross-Host CI/CD Release Metadata (`scripts/extract_release_meta.py`, `.github/workflows/build.yml`, `.gitlab-ci.yml`)**:
  - Added automated release-title and release-notes generation synchronized across both GitHub Releases and GitLab Releases.
- **Portable Vendored Image Header Integration (`third_party/stb/`, `src/image_loader.c`)**:
  - Bundled `stb_image.h` and `stb_image_write.h` inside the tracked `third_party/stb/` directory so clean-clone Windows and Linux builds compile reliably without local scratch directories.

### Changed
- **Uncapped Multi-Minute WebP Export, Streaming Re-Encode & Streaming RAM Telemetry (`src/image_loader.{h,c}`, `src/level_io.c`, `src/dialog_modals.{h,c}`, `README.md`)**:
  - Removed the legacy `512 MB` uncompressed frame-budget cap (`check_and_show_webp_limit_warning` / `max_export_frames`) and replaced **Save Canvas** RAM estimation with real-time `ZuCompleluxe` streaming RAM telemetry (`~3 canvas surfaces + 20 B/frame`), allowing multi-minute (`1–3+` minute) Animated WebPs and converted videos to export at 100% full duration.
  - Added streaming RIFF `ANMF` frame-by-frame WebP decoding during export, drift-free rational video frame timestamps, atomic temp-file writes (`zp_write_file_atomic`), unified `Keep original format` re-encoding/resaving across Background and overlay layers, and updated compatibility notices to reference `bin\modules\zumawebploader.dll` & `zumawebpplayer.dll`.
- **Unified Full HUD View Labels, Third-Party Attribution & Repository Cleanup (`src/hud_overlay.c`, `src/canvas_render.c`, `src/dialog_modals.c`, `src/zupather_ui.c`, `src/layout_editor.c`, `compat/linux/win32_linux_user.c`, `LICENSE.md`, `README.md`, `assets/`)**:
  - Expanded all abbreviated `"Animate WebP/Sheet"` checkboxes across the `[F2]` right-side HUD panels (`Map Attribute`, `Canvas Tools`, `Element Tools`, `Overlay Tools`) to `"Animate WebP & Spritesheet"` with literal `&` rendering (`DT_NOPREFIX` across HUD/tooltip/dialog GDI labels and escaped `&&` preservation in Linux GTK menus), added missing third-party & community asset notices (`JCB / JCB Game Studios` for `assets/media/_baSymbol.jpg` & extra ball sprites, and `BearSSL 0.6` MIT notice in `LICENSE.md` / `README.md`), and removed the stray `assets/outscreen.jpg` texture file from the repository.

### Fixed
- **Subpixel `1 px` Incremental Canvas Resize (`Affect Transform`) (`src/zupather_state.{h,c}`, `src/image_loader.{h,c}`, `src/undo_redo.c`, `src/level_io.c`, `src/zupather_ui.c`)**:
  - Preserved floating-point subpixel positions (`fx, fy`), overlay dimensions (`fw, fh`), and pristine source frame buffers (`orig_bits`) across MouseWheel `1 px` steps, handle drags, Arrow-key nudges, and Undo/Redo so slow `1 px` canvas resizing scales Frog, Coins, Cutouts, Sprites, and BackgroundAlphas accurately without integer rounding stagnation.
- **Direct Canvas Mouse Click-Drag Resize & `Ctrl` Handle Selection (`src/canvas_render.c`, `src/zupather_ui.c`)**:
  - Expanded `hit_test_canvas_handles()` across all 8 outward directional triangles, corners, center cross, and full-span 4 canvas border edges; fixed plain left-click drag to immediately select and resize/move canvas handles without holding `Ctrl`, while preserving `Ctrl+Click` / `Ctrl+Shift+Click` handle selection (`3 px` drag threshold) for Arrow-key nudging and `Ctrl+Drag` symmetric mirror-resizing from center.
- **Linux Zuma Folder Picker & Modal Destroy Use-After-Free Crash (`compat/linux/win32_linux_user.c`, `compat/linux/win32_linux_io.c`, `src/level_io.c`, `src/dialog_modals.c`)**:
  - Fixed a segmentation fault triggered after confirming or selecting a Zuma Deluxe folder in **Manage Maps** (`Change...` / `Set Zuma Folder`) or **Settings** on Linux: `zp_macos_pick_folder` now attaches cleanly to the validated parent GTK window with modal ownership locks (`gtk_window_set_modal`, `top->enabled` guard, `g_active_popup_menu_depth`), `on_win_delete_event` ignores parent close events while a native modal picker is open, `get_top_level_hwnd` and `CreateWindowExA` verify window handle validity via `is_valid_hwnd` (with main-window fallback), `DestroyWindow` defers handle memory release to the GTK idle loop (`idle_free_hwnd_cb`), and dialog callers re-verify `IsWindow(hwnd)` after returning from the folder picker.
- **Dynamic Splash Version Badge (`src/canvas_render.c`)**:
  - Measured the active version label dynamically with `GetTextExtentPoint32A` so multi-segment version strings never truncate inside the splash banner badge.
- **MSVC x64 Resource Linker Conflict & Documentation Math Rendering (`CMakeLists.txt`, `src/image_loader.c`, `README.md`, `CHANGELOG.md`, `docs/`)**:
  - Added explicit linker flags in `CMakeLists.txt` to prevent duplicate manifest resource conflicts on MSVC x64 builds and guarded SSE2 intrinsics cleanly across MSVC/GCC/Clang.
  - Replaced legacy inline/display math delimiters across all repository Markdown documents with native inline code spans and fenced formula blocks for clean rendering on both GitLab and GitHub.

- **Global OS & Linux Desktop Shortcut Conflict Fix (`src/zupather_ui.c`, `src/hud_overlay.c`, `src/dialog_modals.c`)**:
  - Replaced `v0.6`'s `Ctrl+Alt+<Key>` bindings (which conflicted with Linux global terminal hotkeys such as `Ctrl+Alt+T` in Konsole/GNOME/XFCE, KDE keyboard-layout and Klipper hotkeys, QEMU/VM grab bindings, and Windows `AltGr` / `.lnk` global hotkeys) with conflict-free `Ctrl+Shift+<Letter>` shortcuts (`Ctrl+Shift+T` Show Coin, `Ctrl+Shift+F` Show Frog, `Ctrl+Shift+X` Show Cutout, `Ctrl+Shift+P` Show Sprite, `Ctrl+Shift+G` Show BackgroundAlpha, `Ctrl+Shift+V` Show Curve, `Ctrl+Shift+K` Show Skull, `Ctrl+Shift+A` Animate WebP & Spritesheet, `Ctrl+Shift+N` Colorblind Mode, `Ctrl+Shift+R` Remove Background Image).

## [0.6] - 2026-12-05

### Added
- **ExtraSkin Conditional Level Variants (`when="..."`, `<Variant>`, Live Preview, `ZuCompleluxe v0.8.1+`) (`src/zupather_state.{h,c}`, `src/level_io.c`, `src/canvas_render.c`, `src/hud_overlay.{h,c}`, `src/dialog_modals.{h,c}`, `src/undo_redo.c`, `src/zupather_ui.c`)**:
  - Added conditional expression (`when="..."`) authoring, XML serialization/parsing, and live canvas variant filtering across `<BackgroundAlpha>`, `<Sprite>`, `<Cutout>`, and `<TreasurePoint>` elements with 1:1 semantics matching `zumaextraskin.dll` (omitted/`default`/`none`/`all` = always visible in every mode; specific skin IDs like `sunset`, `sunset,night`, `sunset|night`, or `!sunset` activate skin filtering).
  - Added `<Variant id="..." name="..." thumbnail="..." />` definitions and `vars="..."` / `variants="..."` discovery, interactive Edit Menu / Canvas HUD controls (**When:** & **Var:** preview selector + **Manage Variants** dialog), numbered ID-ordered Variant visibility shortcuts (`Alt+1..9` per-variant toggle, majority-anchored `Alt+0` Toggle All Variants Show/Hide), full Undo/Redo variant state snapshotting, hover tooltip badges, `ZuCompleluxe v0.8.1+` compatibility Safeguard (prompting on first `0 -> 1` variant addition and on Save Project unless muted), and 9th Settings Safeguard toggle (`SuppressExtraVar` persisted in `zuma_config.ini`).
- **Complete View Visibility Controls, Top HUD Views Category, Typed Opacity, Unsaved Guard & Close Canvas (`src/zupather_state.{h,c}`, `src/canvas_render.c`, `src/hud_overlay.{h,c}`, `src/ui/zupather_clay.{h,c}`, `src/undo_redo.{h,c}`, `src/zupather_ui.c`, `src/dialog_modals.{h,c}`, `assets/media/_baSymbol.jpg`, `res/zupather.rc`)**:
  - Added **File -> Close Canvas... (`Ctrl+Q`)** returning cleanly to the `"No Active Canvas"` empty workspace, plus **Unsaved Changes Detection** (`*` window title dirty indicator synchronized with the Undo/Redo baseline and a 3-button **Save / Discard / Cancel** confirmation modal before **Close Canvas...**, **Exit**, or loading another canvas).
  - Added dedicated layer/effect toggles synchronized across the **View** menu, keyboard shortcuts, `zupathconf.inf`, and all right-side HUDs: **Show Frog** (`Ctrl+Alt+F`), **Show Coin** (`Ctrl+Alt+T`), **Show Cutout** (`Ctrl+Alt+X`), **Show Sprite** (`Ctrl+Alt+S`), **Show BackgroundAlpha** (`Ctrl+Alt+G`), **Show Curve** (`Ctrl+Alt+U`), **Show Skull** (`Ctrl+Alt+K`), **Show Rolling Balls** (`Ctrl+L`, default OFF), **Animate WebP & Spritesheet** (`Ctrl+Alt+A`, default ON), and **Colorblind Mode** (`Ctrl+Alt+C`, overlaying centered emblems from bundled `_baSymbol.jpg` with an always-on Safeguard warning + `Mute this session` / `Mute permanently` and 10th Settings Safeguard `SuppressColorblind`).
  - Added a dedicated top **Views** category section inside every right-side `[F2]` HUD panel (`Map Attribute`, `Canvas Tools`, `Element Tools`, `Curve Tools`, `Overlay Tools` — including `Animate WebP & Spritesheet` and the majority-anchored `Show/Hide All Variants` toggle), unified **`[ ] Skull Rotation:`** Auto (unchecked, follows track tangent) vs fixed degree display, unified full-row boolean toggle hitboxes (auto-focusing the textbox when clicked on its value box) and MouseWheel + `Shift` fast multiplier (`Ctrl` super step) scrolling across **Map Attribute** (`BallSpeed`, `Skull Rotation`, `curvecolor`, `bgcolor`, `huerot`, `treasurefreq`, `partime`) and **Canvas Size** (`W x H`), a dual-control **0%..100% Opacity Slider + keyboard-editable percentage box** (drag, type `0-100%`, or `5%`/`Shift+1%` mousewheel, stored as `0.0..1.0` in `settings.xml`), and **Replace Image...** action for Cutout, Sprite, and BackgroundAlpha overlays.
  - Added unified floating hover tooltips (`g_hud_tool_tooltip`) across all five right-side HUD panels (`Map Attribute`, `Canvas Tools`, `Element Tools`, `Curve Tools`, `Overlay Tools`) and all six top-bar mode/manager buttons (`Canvas`, `Element`, `Curve`, `Overlay`, `Layout`, `Map`), including on the `"No Active Canvas"` empty workspace screen, with stationary control/group-midpoint anchoring, dynamic card sizing with non-truncating shortcut tag wrapping, and live control descriptions and keyboard shortcuts on hover.
  - Renamed `"Space Arena"` labels and warnings to **Scrolling Nebula (`space`)**, and standardized auto-naming for foreground overlays (`pri >= 10`) to `overlay` when 1 unique asset exists and `overlay1`, `overlay2`, ... when multiple unique overlays exist.
  - Expanded the **Help -> Keyboard Shortcuts (`Ctrl+H`)** dialog to 6 cards (`2x3`, including dedicated **Views & Layers** and **Variants (When)** reference cards).
- **Native Linux Compatibility & Official AppImage (`ZuPather.AppImage`, GTK3 / Cairo / PangoCairo / GdkPixbuf / Fontconfig) (`compat/linux/win32_linux_{io,gdi,user}.c`, `compat/common/win32_posix_shim.h`, `CMakeLists.txt`, `cmake/sources.cmake`, `compat/linux/build_linux.sh`)**:
  - Implemented pure C11 Linux compatibility backend pairing POSIX I/O, GdkPixbuf image decoding/encoding, Cairo 32-bit DIB rendering, PangoCairo/Fontconfig typography, GTK3 windows/menus/dialogs/clipboard, livelock-safe main-loop drains (`UpdateWindow`/`PeekMessageA`), popup/menubar focus restoration with `on_win_focus_out` modifier reset, `nFilterIndex` file dialog filter routing, automatic temp font cleanup, modifier-aware Win32 accelerator/key dispatch (`Tab`, `Ctrl+H`, shifted `Alt+1..9`, focus-visibility guard), and `curl`/`xdg-open` updater support alongside Windows.
  - Added `compat/linux/build_linux.sh` to package a standalone **type-2 SquashFS `ZuPather.AppImage`** and release archive **`ZuPather-v0.6-linux.tar.gz`** with `.desktop` integration, embedded icon/assets/docs, safe non-glibc library bundling, and writable `$APPIMAGE`-adjacent workspace support.
- **Zuma's Revenge (`CURV v3-v15` `.dat`), Zuma Curve Editor (`.txt`) & ZR Difficulty Submode (`src/bezier_path.{h,c}`, `src/level_io.c`, `src/undo_redo.c`, `src/hud_overlay.{h,c}`, `src/zupather_state.{h,c}`, `src/zupather_ui.c`, `src/dialog_modals.c`, `docs/ZUMA_CURV_PATH_SPECIFICATION.md`)**:
  - Added full binary import for Zuma's Revenge `CURV v3-v15` `.dat` files (including `small_ver`, `CurveDesc` metadata, `no_edit`/`has_tunnels`, PopCap edit CPs with `flags & 0x02` warp slices, tolerance for `ZumaCurveEditor`-written edit blobs, tunnel/priority decoding, native warp keyframe segmentation, and automatic `800x600` canvas creation on empty workspaces) plus strict zero-trailing-bytes `CURV v15` export compatible with both Zuma's Revenge and `ZumaCurveEditor`.
  - Added bidirectional `GScienceStudio` `ZumaCurveEditor` `.txt` import and export supporting `zd`/`zr` headers, `z`-prefixed metadata (`g_preview_ball_speed` sync when unpopulated), centi-pixel integer delta compression, `"======="` warp teleport separators, and optional **Chain as Warp** vs **Separate Tracks** multi-track export across `.dat` and `.txt`.
  - Added a 5th Curve Tools submode (**`ZR Difficulty Submode`** alongside standardized `Draw` / `Priority` / `Tunnel` / `Clump Submode` guide headers and tooltips, optional for Zuma's Revenge and ignored by Zuma Deluxe) featuring a unified `* ZR Path Difficulty` toggle pill gated by Safeguard #11 (`SuppressZrDiff`), a Nic Barker Clay responsive layout with wrapped subtitle and active-curve display, **Easy / Normal / Hard / Iron** empirical retail presets, 14 `CurveDesc` attribute rows styled consistently with **Map Attribute** (keyboard-editable numeric boxes + MouseWheel/`Shift` 5x/`Ctrl` 20x stepping without stepper buttons: `speed`, `num_colors` `1..6` with live Rolling Balls color preview parity, `score_target`, `ball_repeat`, `max_single`, `max_clump_size`, `start_distance`, `danger_distance` including negative values, `zuma_back`, `zuma_slow`, `slow_factor`, `global_powerup_freq`, powerup profile `Off`/`Basic 4`/`Std 7`/`Heroic 7`/`Custom`, and a **`[ ] Skull Angle:`** Auto/Fixed boolean checkbox displaying `"Auto"` when unchecked or editable `0..359` ZR degrees when checked — bijectively mapped via `180 - deg` and overriding Zuma Deluxe `Map Attribute -> Skull Rotation` whenever ZR Path Difficulty is active), 3 default-OFF per-curve modifiers (**`Auto-Destroy`**, **`Hide Skull Pit`**, **`Invincible`**, while preserving retail `draw_curve`/`draw_tunnels = 1` in `.dat`), `[Sync Difficulty to All Curves]`, and retail Adventure Normal defaults (`zr_curve_params_init_defaults()`).
  - Preserved `ZrCurveParams` (`ZR_META` / `ZR_POW`) and `SKULLROT` across Undo/Redo snapshots and `.zupath` sidecar persistence, with C-locale float parsing/formatting and full documentation of Zuma's Revenge's native clump bounds (`0.0 .. ~40.6-57.5 px` continuous `int8_t` centi-pixel delta limit and native `+1.00` warp keyframes, displaying Safeguard #3/#11 and export notices when exporting `>= 40.7 px` loose spans).
- **Clay Diagnostic Console Crash Reporter (`src/zupather_error_report.{h,c}`, `src/zupather_ui.c`, `cmake/sources.cmake`)**:
  - Added a `656x540` adaptive Dark/Light Nic Barker Clay diagnostic crash reporter modal with syntax-highlighted fault, CPU register, stack backtrace, and active canvas state reporting, 2-axis `6px` scrollbars, **Copy Report**, **Open Log Folder**, and pre-filled **GitHub / GitLab New Issue** links, capturing fatal WOW64 window-callback faults on Windows while ignoring handled third-party overlay exceptions.
- **SignPath Foundation Code Signing, Verification & Security Policy (`SECURITY.md`, `docs/SIGNING_AND_TRUST.md`, `.gitlab-ci.yml`, `.github/workflows/build.yml`, `compat/linux/sign_linux_artifacts.sh`, `KEYS.asc`)**:
  - Added official [SignPath Foundation](https://signpath.org/) HSM Authenticode signing pipeline integration for Windows (`ZuPather-v0.6-windows.zip` / `ZuPather.exe`) across GitLab CI and GitHub Actions, automated PE Import Table clean-system-DLL validation, and `SHA256SUMS.txt` + GPG2 (`.asc`) + keyless Sigstore `cosign` (`.sigstore.json`) verification for `ZuPather-v0.6-linux.tar.gz` (`ZuPather.AppImage`).
- **Windows XP SP3 Full Compatibility & Embedded BearSSL TLS 1.2 Auto-Updater (`compat/windows/win32_xp_compat.c`, `compat/windows/win32_tls12_http.{h,c}`, `compat/windows/win32_tls12_trust_anchors.h`, `third_party/bearssl/`, `res/zupather.manifest`, `src/image_loader.c`, `src/level_io.c`, `src/zupather_ui.c`, `src/zupather_state.{h,c}`)**:
  - Added a static WinXP compatibility shim for modern archive synchronization primitives (`libwebp`/`libzstd`), dynamic `ntdll.dll!RtlCaptureStackBackTrace`, `stb_image`/`stb_image_write` decode/encode fallbacks when WIC is unavailable, Explorer File Manager folder picker fallback (`GetOpenFileNameA` with `OFN_EXPLORER | OFN_ENABLEHOOK` + upgraded `OleInitialize`/`BIF_EDITBOX` `SHBrowseForFolderA`), Common-Controls 6.0 application manifest (`res/zupather.manifest`), and `MF_OWNERDRAW` Atkinson Hyperlegible top-level menu bar rendering (`File`, `View`, `Edit`, `Settings`, `Help`) for pre-Windows 10 systems.
  - Embedded **BearSSL 0.6** (TLS 1.2 + bundled Mozilla Root CA anchors over `ws2_32` + `advapi32`) as a self-contained HTTPS client used natively on Windows XP and as automatic WinINet fallback on unpatched Windows 7, enabling full GitHub/GitLab Auto-Update checks, `SHA256SUMS.txt` verification, and binary downloads without OS Schannel TLS 1.2 support.
- **High-Contrast Modal Selection, ListBox/Dropdown Scrolling, HUD Scroll Accuracy & Cross-OS UI State Persistence (`src/dialog_modals.c`, `src/ui/zupather_clay.c`, `compat/linux/win32_linux_{io,user}.c`, `compat/common/win32_posix_shim.h`, `src/zupather_state.{h,c}`, `src/zupather_ui.c`)**:
  - Added `draw_zp_listbox_row_bg()` with high-contrast focus-aware selection fills, 4px left accent bars, outer `FrameRect` selection frames, and hover highlights across **Open Canvas**, **Map Manager**, **Save Canvas** asset cards/difficulty dropdown, **Settings** dropdowns, and **Manage Level Variants** (`LBS_OWNERDRAWFIXED`), widened the **Settings** `Theme` dropdown (`150px`) for unclipped `"Use System Default"`, paired modals with `WS_CLIPCHILDREN` and double-buffered `WM_PAINT` rendering, and added dynamic horizontal button sizing (`calc_confirm_btn_width`) in themed confirmation/choice modals.
  - Added MouseWheel selection cycling on **Settings** and **Save Canvas** dropdown combo boxes (`Theme`, `Auto-Update`, `Safeguard Rule`, `File Format`, `Level Difficulty`) plus `1` / `Shift 8` / `Ctrl 16` wheel stepping on `Snapshot History Limit`, and upgraded the Linux compatibility ListBox (`zp_builtin_listbox_proc`) with themed scrollbars, thumb/track dragging, integral-height row rendering, `WM_MEASUREITEM` support, hover tracking (`ODS_HOTLIGHT`), focus forwarding (`ODS_FOCUS`), auto-scroll on `LB_SETCURSEL`, full keyboard navigation (`Up`/`Down`/`PgUp`/`PgDn`/`Home`/`End`/`Return`), and deterministic alphabetical directory sorting in **Open Canvas** and **Map Manager**.
  - Added accurate Linux `WM_MOUSEWHEEL` screen-coordinate dispatch, smooth/legacy scroll event deduplication, consistent `GetCursorPos`/`ScreenToClient` synchronization (`zp_sync_cursor_pos()`), and HUD scroll consumption so scrolling the left **Guide** and right **Tools** panels stays isolated from curve and overlay priority edits.
  - Added shared Windows/Linux `[UIState]` persistence in `canvas/zupathconf.inf` for modal selections, focused pane, ListBox/strip scroll positions, and all 10 Canvas HUD scroll offsets (`g_hud_*_scroll_y`) with exact INI section header matching in `GetPrivateProfileStringA` and `WritePrivateProfileStringA`.
- **Window Placement Persistence, Canvas-Centered Dual-Repo Splash & System Default Theme (`src/zupather_state.{h,c}`, `src/canvas_render.c`, `src/dialog_modals.c`, `src/zupather_ui.c`, `compat/linux/win32_linux_user.c`)**:
  - Added `[Window]` geometry and maximized state persistence in `canvas/zupathconf.inf` across Windows and Linux sessions, centered the startup Splash Screen inside the canvas workspace area with separate **GitHub** and **GitLab** repository buttons, unified Linux top menubar styling in **Atkinson Hyperlegible**, and enforced **`Use System Default`** (`THEME_PREF_SYSTEM`) as the default application theme.

### Changed
- **ZuCompleluxe-Parity Streaming RIFF WebP Player & Automatic Hibernation (`src/image_loader.{h,c}`, `src/zupather_ui.c`)**:
  - Replaced full-file `WebPAnimDecoder` buffering and eager `first_frame_hbm` / `orig_bits` duplicates with a lightweight RIFF `ANMF` frame-indexed streaming decoder, runtime-dispatched SSE2 Porter-Duff alpha blending and BGRA->PBGRA conversion, a 1:1 opaque direct-backbuffer fast-path, keyframe-skipping wall-clock timing, and automatic worker/file/buffer hibernation (`image_hibernate_webp()`) whenever an animated WebP is paused or hidden by **View** or `when="..."` variant filters.
- **High-FPS 2D Software Compositor, Non-Exclusive Rolling Balls & Unified 268px F2 HUDs (`src/canvas_render.c`, `compat/linux/win32_linux_{gdi,user}.c`, `src/hud_overlay.{h,c}`, `src/ui/zupather_clay.{h,c}`, `src/zupather_ui.c`, `src/zupather_state.c`)**:
  - Replaced GDI/Cairo per-primitive overhead in hot paths with direct 32bpp BGRA RAM writes (`fill_rect_bgra_direct`, curve tunnel dots/halos), batched `Polyline` spans, branch-hoisted SSE2 alpha composition (`blend_row_sse2`, `blit_span_scaled_premul_sse2`) across a 4-thread POSIX horizontal-strip pool (`zp_blend_dispatch_mt`), direct `BitBlt` scanline `memcpy` fast paths, and zero-idle-redraw GTK/Cairo gating for steady 60+ FPS viewport smoothness.
  - Replaced modal Level Preview lockout with non-exclusive **Show Rolling Balls (`Ctrl+L`)** and decoupled Treasure Coin animation so placed coins animate continuously at 25 fps whenever **Animate WebP & Spritesheet** is enabled.
  - Standardized all five right-side `[F2]` HUD panels (`Map Attribute`, `Canvas Tools`, `Element Tools`, `Curve Tools`, `Overlay Tools`) at a unified `268px` (`180px` collapsed) width with proportional controls, consistent `20px` View rows, uniform `4px` button row gaps, visible `[F2 to hide]` hints, aligned button/label fonts and borders, and Views/Variant shortcuts surfaced cleanly inside floating hover tooltips.
  - Enforced strict visibility-coupled selection and editing: objects hidden by **View** toggles or **`when="..."`** variant filters are unclickable, unhovered, and excluded from marquee selection and **Select All**.
- **Cross-Platform `compat/` Modularization & Explicit Build Manifest (`compat/ARCHITECTURE.md`, `compat/common/win32_posix_shim.h`, `compat/linux/`, `compat/windows/`, `compat/macos/`, `cmake/sources.cmake`, `CMakeLists.txt`)**:
  - Consolidated OS-specific shims, POSIX/Win32 translation layers, and platform packagers from `src/compat/` and the repository root into `compat/{common,linux,windows,macos}/` paired with `cmake/sources.cmake` so `src/` stays strictly shared core C11 code.

### Deprecated
- **macOS Platform Builds (`.github/workflows/build.yml`, `README.md`, `SECURITY.md`, `docs/SIGNING_AND_TRUST.md`, `compat/macos/`)**:
  - Deprecated official macOS builds and CI packaging starting in v0.6; legacy Cocoa compatibility sources (`win32_macos_{gdi,io,user}.m`) and `build_macos.command` remain archived under `compat/macos/` without active support.

### Fixed
- **Curve Hover Brush Depth Layering & Off-Canvas Indicators (`src/canvas_render.c`)**:
  - Moved active curve hover brushes (`Priority`, `Tunnel`, `Clump`) cleanly above `pri >= 10` overlays so hover targets are never occluded by foreground art, and extended red off-canvas reticles with `" (Off-Canvas)"` badges across all curve submodes and element/overlay placement ghosts.
- **Curve Draw Submode `Ctrl + LMB` Anchor Drag & Handle Hit-Test Priority (`src/canvas_render.c`, `src/zupather_ui.c`)**:
  - Fixed `hit_test_bezier()` testing active tangent handles before anchor nodes (including handles collapsed within `< 6 px` of their anchor) and removed handle-drag branches from `CURVE_SUBMODE_DRAW`'s `Ctrl` selection path so holding `Ctrl + LMB` drag strictly selects/translates anchor points or marquee-selects without deforming curve handles, while ensuring `undo_ensure_baseline()` is captured before dragging anchors or handles.
- **Independent Curve Clump, Teleport & Priority Safeguard Prompts (`src/dialog_modals.c`, `src/level_io.c`, `src/zupather_ui.c`)**:
  - Fixed `else if` and existing-span shadowing in `check_first_draw_clamp_warning()` where an existing `+1.00` teleport span re-triggered the `+1.00` warning or suppressed `-1.00` trap and `>= 40.7 px` loose-spacing safeguards, and aligned `check_extreme_export_warnings()` so multiple active curve hazards prompt independently across ZD `.dat`, ZR `.dat`, and `.txt` exports without duplicate `-1.00` dialogs.

## [0.5.3] - 2026-11-24

### Added
- **Level Preview `BallSpeed` Decade-Scaled Control (`src/zupather_state.{h,c}`, `src/hud_overlay.{h,c}`, `src/zupather_ui.c`)**:
  - Added a compact **BallSpeed** numeric input (`0.00..100.00`) directly below `[Play/Stop Level Preview]` inside the **Map Attribute** Preview HUD (`Ctrl+L`) with decade-scaled `WM_MOUSEWHEEL` stepping (`step_preview_ball_speed_decade()`: `0.01` across `0.00..0.10`, `0.1` across `0.10..1.00`, `1` across `1.00..10.00`, `10` across `10.00..100.00`) both when focused and on hover, styled cleanly for Light and Dark themes with hover tooltip card and status bar help (`MAP_ATTR_HOVER_BALL_SPEED`).

### Changed
- **GNU GPLv3 Licensing Upgrade (`LICENSE.md`, `README.md`, `res/zupather.rc`, `src/dialog_modals.c`)**:
  - Upgraded *ZuPather* original source code, resources, build scripts, and documentation licensing to **GNU General Public License Version 3, 29 June 2007 (GPLv3)** while maintaining GPLv3-compatible upstream notices (updated `zstd` notice to `v1.5.7`).
- **Asynchronous Background-Thread Animated WebP Engine & 60 FPS Paced Loop (`src/image_loader.{h,c}`, `src/zupather_ui.c`)**:
  - Moved `WebPAnimDecoderGetNext` and real-time bilinear scaling off the UI thread onto a dedicated double-buffered background worker (`webp_worker_run_loop()` using Win32 `CRITICAL_SECTION`/Events on Windows and POSIX `pthread` mutex/condvar on macOS), performing an O(1) DIB pointer/handle swap (`front_* <-> back_*`) in `image_advance_animation()` with zero UI-thread decode stalls.
  - Added `CanvasImage::is_opaque` detection across WebP, WIC, Media Foundation, and macOS image loaders, plus packed RB/GA thread-safe `scale_bgra_realtime_bilinear_ctx()` and `timeGetTime()`/`QueryPerformanceCounter` sub-millisecond timing.
  - Upgraded Windows `WinMain` during active Level Preview or animated media playback to a jitter-free 60 FPS `QueryPerformanceCounter` + `MsgWaitForMultipleObjectsEx` loop calling `step_realtime_animations()` with workspace-only invalidation (`InvalidateRect(hwnd, &rc_ws, FALSE)`) while keeping 0% CPU `GetMessage` when idle.
- **SSE2 Direct Blitter, Dirty-Tracked Flush & Cached Map Attribute Preview HUD (`src/canvas_render.c`, `src/hud_overlay.c`)**:
  - Upgraded `blit_pbgra_scaled_direct_ex()` with 1:1 `memcpy` (opaque), runtime-dispatched SSE2 `blit_span_1to1_premul_sse2()` (4 px/iter alpha blending), 4x-unrolled 32-bit `16:16` opaque scaled loops, packed RB/GA bilinear rotation math in `draw_rotated_image_fast_cel()`, direct System-RAM blitting in `render_placed_coins()` and `render_placed_frog()`, and sorted active-priority binning in `render_level_preview_simulation()`.
  - Eliminated 100+ redundant per-object `GdiFlush()` calls per frame via dirty-tracked `scene_flush_gdi_if_needed()`, and added an offscreen FNV-1a state-hashed bitmap cache (`s_preview_tr_cache`, `get_preview_hud_title_box_y()`) for `render_preview_hud()`.
- **Zero-Allocation Lazy Active-Theme Overlay Mask Engine (`src/zupather_state.h`, `src/zupather_state.c`, `src/zupather_ui.c`, `src/canvas_render.c`)**:
  - Replaced eager dual-theme mask regeneration in `WM_TIMER` (`GetDIBits`, 3x `malloc`/`free`, `CreateDIBSection`) with dirty flags (`mask_dirty_light`, `mask_dirty_dark`) and on-demand in-place updates (`cutout_ensure_active_mask()`, `bgalpha_ensure_active_mask()`) reading `img.bits` directly with integer LUT math only for unhovered overlays matching the active theme.
- **O(log N) PathCache Lookup, Lazy Resampling & Persistent HUD/UI Buffers (`src/bezier_path.{h,c}`, `src/canvas_render.c`, `src/hud_overlay.c`, `src/zupather_state.c`)**:
  - Replaced all `O(N)` linear scans from index `0` in `sample_path_point_and_tangent()`, `draw_curve_span_arc()`, `draw_curve_span_dots()`, `get_curve_screen_point_at_s()`, `draw_curve_span_halo()`, `draw_curve_directional_arrows()`, and `polyline_point_at_s()` with `O(log N)` binary search (`path_cache_find_idx()`, `polyline_find_idx()`) and monotonic cursors, plus `HPEN`/`HBRUSH` caching across arrows and a persistent reusable DIBSection in `render_coord_badge_alpha()`.
  - Deferred `bezier_path_resample()` out of `path_cache_update()` via `PathCache::resampled_dirty` + `path_cache_ensure_resampled()`, eliminating expensive 1 px resampling during anchor/handle mouse dragging while refreshing lazily in `render_level_preview_simulation()`.
  - Replaced repeated per-frame `CreateCompatibleBitmap`/`DeleteDC` HUD allocations with persistent `hud_acquire_tr_dc()` / `hud_acquire_preview_tr_dc()`, guarded child edit controls in `WM_PAINT` via `position_hud_edit_control()` (removing synchronous `RedrawWindow(..., RDW_UPDATENOW)`), and deduplicated `update_status_bar()` (`sb_set_pane_if_changed()`) to avoid redundant `SB_SETTEXTA` owner-draw messages on every `WM_MOUSEMOVE`.

### Fixed
- **Clump-Aware Physical Rolling Ball Animation Parity & Coin Timing (`src/canvas_render.c`, `src/zupather_ui.c`, `src/zupather_state.{h,c}`)**:
  - Updated `render_level_preview_simulation()` to drive ball rolling animation frame indexing (`cel`) from physical cumulative pixel arc-length (`ball_s`, `1.0 cel / px`) rather than raw waypoint index (`ball_w`), matching `ZuCompleluxe`'s `zumapathattr.dll` clump-aware physical rolling hook 1:1 (tight clumps no longer overspin and loose clumps no longer under-roll).
  - Synchronized Level Preview progression to PopCap's `100 Hz` (`10 ms/tick`) waypoint clock (`g_preview_ball_speed * 0.1` waypoints/ms) and updated Treasure Coin animation in `render_placed_coins()` to match `Board::DrawTreasure` (`25 fps` / `40 ms` per frame via `g_preview_elapsed_ms`).
- **Mask Transfer & Cleanup State Consistency (`src/zupather_ui.c`, `src/zupather_state.c`)**:
  - Synchronized `mask_light_bits`, `mask_dark_bits`, `mask_w`, `mask_h`, and dirty state fields across `free_cutout()`, `free_bgalpha()`, cutout placement, and overlay pick-up transfers.

## [0.5.2] - 2026-11-20

### Added
- **Automated `levels/zupather_thumbnails/<id>.jpg` (`320x240`) Export & Lifecycle Sync (`src/canvas_render.c`, `src/dialog_modals.c`, `src/zupather_state.h`)**:
  - Implemented `render_zupather_level_thumbnail_to_file()` and `render_exported_map_zupather_thumbnail()` to composite canvas background color/artwork, `<Sprite>` layers (`pri <= 9`, sorted by `(pri, xml_order)`), and merged rotated curve skulls (`collect_merged_preview_skulls()`), center-crop to `4:3`, and encode a `320x240` JPEG thumbnail (`IMG_EXPORT_JPG`) to `levels/zupather_thumbnails/<id>.jpg` whenever a canvas is exported to Zuma maps (`export_canvas_to_zuma_map()`), while clearing stale `cached_thumbnails/<id>.*` entries.
  - Synchronized thumbnail lifecycle across Map Manager operations (`delete_dir_level_thumbs()`, `rename_dir_level_thumbs()`) so renaming or deleting an exported map updates/removes matching files in both `zupather_thumbnails/` and `cached_thumbnails/`.
- **Strict Reserved Engine & Directory ID Protection (`src/level_io.c`, `src/dialog_modals.c`, `src/zupather_state.h`)**:
  - Added `is_forbidden_zuma_level_id()` and `show_reserved_level_id_warning()` to block reserved thumbnail directories (`cached_thumbnails`, `perm_thumbnails`, `zupather_thumbnails` and singular forms), game subdirectories (`levels`, `images`, `imagescustomres`, `properties`, `sounds`, `music`, `fonts`, `canvas`), engine keywords (`random`, `none`, `sequence`, `default`, `null`, `bak`), and Windows DOS device names (`con`, `prn`, `aux`, `nul`, `com1..9`, `lpt1..9`).
  - Enforced across New Canvas (`NewCanvasModalProc`), Save Canvas (`SaveCanvasModalProc` & `execute_save_canvas_with_plan()`), Rename Canvas / Rename Export / Rename Zuma Map (`RenameCanvasModalProc`, `RenameCanvasExportModalProc`, `RenameZumaMapModalProc`), `sanitize_canvas_names_from_image()`, and `is_valid_zuma_level_id()`.
- **Adaptive Rolling Ball Preview Palette (`6..256` Colors) & Real-Time Folder Refresh (`src/zupather_state.c`, `src/zupather_state.h`, `src/canvas_render.c`, `src/dialog_modals.c`, `src/level_io.c`)**:
  - Replaced hardcoded 11-ball simulation arrays with dynamic `g_preview_ball_color_count` (`DEFAULT_PREVIEW_BALL_COLORS = 6`, up to `MAX_PREVIEW_BALL_COLORS = 256`) and expanded `s_sim_balls` to `8192` slots in `render_level_preview_simulation()`.
  - Added XML & directory ball discovery (`parse_ball_candidates_from_xml()`, `scan_ball_dir_candidates()`, `compare_ball_candidates_qsort()`) reading `properties/resources.xml`, `resources_extra.xml`, `imagescustomres/`, and `images/` (`baBall*`) while falling back to the 6 vanilla spheres when unlinked.
  - Triggered automatic cache invalidation and `reload_all_game_assets()` whenever the linked Zuma folder or asset toggle changes (`load_level_preview_assets()`, `handle_set_zuma_folder()`, `SettingsModalWndProc`).
- **Dual-Provider GitHub/GitLab Auto-Update & About Links (`src/dialog_modals.c`, `src/zupather_state.h`, `src/ui/zupather_clay.{h,c}`, `tools/capture_dialogs.c`)**:
  - Added `zp_fetch_release_from_provider()` with automatic GitHub -> GitLab failover against public mirror `rizkybayuu/ZuPather` (GitLab Releases API v4) and newer-semver selection across Windows (`WinInet`) and macOS (`curl`).
  - Updated `select_best_release_asset()` to parse GitLab `assets.links` (`direct_asset_url` / `url` with `+5` preference for `/packages/generic/` binaries) while ignoring source `/-/archive/` URLs, and added a side-by-side **`GitLab`** repository button alongside **`GitHub`** in the `580px`-wide **About ZuPather** modal and dialog capture tool.

### Fixed & Changed
- **Sub-Pixel Curve Attribute & XML Floating-Point Precision (`src/bezier_path.c`, `src/level_io.c`, `src/level_progression.c`, `src/dialog_modals.c`, `src/zupather_ui.c`)**:
  - Refined segment span minimum thresholds (`seg_len < 0.05`, `clip_d - clip_c < 0.05`, boundary snap tolerance `0.1`), removed `round()` truncation in `project_s_window()`, and snapped resampled waypoints (`bezier_path_resample()`) at all active span boundaries (`has_clamp`, `has_prio`, `has_tunnel`) plus `0.25 px` brush drag spans (`WndProc`).
  - Increased `.dat` decompilation speed/clamp precision in `bezier_path_import_dat_ex()` (`step > 1.005 || step < 0.995`, rounding clamps to `0.001` steps and `<= 0.01` run-merging tolerance) to prevent attribute drift against `Zuma.exe`.
  - Enforced `0..20` priority range clamping across both Overlay and Curve modes in `ID_EDIT_PRIO` (`WndProc` & `EditSubclassProc`), `format_xml_float()` (`%.4f` trailing-zero trimmed formatting for `huerot`, `speed`, `slowfactor`), integer `[0..359]` normalization for `skullrot`, and preserved XML `speed`/`slowfactor` precision (`>= 0.0001`).

## [0.5.1] - 2026-11-15

### Fixed & Changed
- **Equal `<Cutout>` & `<Sprite>` Draw/Occlusion Hierarchy Parity with *Zuma Deluxe* (`src/zupather_state.h`, `src/zupather_state.c`, `src/canvas_render.c`, `src/level_io.c`, `src/dialog_modals.c`, `src/undo_redo.c`, `src/zupather_ui.c`, `src/hud_overlay.c`)**:
  - Aligned Cutout and Sprite layering 1:1 with *Zuma Deluxe* (`HoleMgr::mSlots[pri]`) and *ZuCompleluxe*, where `<Cutout>` and `<Sprite>` share equal draw priority sorted primarily by `pri` (`0..99`) and secondarily by unified XML declaration order (`xml_order`).
  - Added `xml_order` tracking to `LevelCutout`, `LevelSprite`, and undo/redo snapshots (`UndoCutoutSnapshot`, `UndoSpriteSnapshot`), preserving exact declaration sequence across XML load, save, batch resize, undo/redo, and pick-up/re-drop repositioning.
  - Replaced hardcoded Sprite-before-Cutout rendering in Edit Mode with unified `render_placed_overlays_prio()`, interleaving Cutouts and Sprites in ascending `(pri, xml_order)` order for both background (`0..9`) and overhead (`>= 10`) layers.
  - Updated `apply_cutout_mask_to_buffer()`, `draw_sprite_blended()`, and `render_level_preview_simulation()` so a Cutout only masks a Sprite when the Cutout has higher priority or equal priority with a higher `xml_order` (`overlay_cutout_covers_sprite()`), allowing later/higher Sprites to cleanly overlap Cutouts just like in-game.
  - Fixed implicit `pri=0 -> 1` clamping via `overlay_effective_pri()`, ensuring explicit `pri="0"` (and omitted `pri`, matching `Zuma.exe`'s default `0` on XML load) sits properly beneath `pri="0"` balls and `pri="1"` overlays.
  - Updated `WM_MOUSEMOVE` hover detection and `Ctrl + Alt + LMB` cycling (`cycle_overlay_selection_at()`) to respect unified `(pri, xml_order)` Z-order rather than always preferring Cutouts over Sprites.
  - Added `[` and `]` hotkeys (`overlay_shift_selected_z_order()`) in Overlay Mode to shift the active Cutout/Sprite backward or forward within its Priority tier's XML declaration order, and documented the shortcut in `g_overlay_guide_lines`.

## [0.5] - 2026-11-13

### Added
- **Interactive Keyboard Shortcuts Modal & Strict "One Function = One Shortcut" Standard (`src/dialog_modals.c`, `src/dialog_modals.h`, `src/zupather_ui.c`, `src/ui/zupather_clay.c`, `src/ui/zupather_clay.h`, `src/compat/win32_macos_user.m`)**:
  - Implemented `show_keyboard_shortcuts_dialog()` powered by the `nicbarker/clay` UI engine, accessible via toolbar menu **Help -> Keyboard Shortcuts...** and the **`Ctrl + H`** (`Cmd + H` on macOS) shortcut, restoring **`F1`** exclusively for HUD Guide minimize/maximize.
  - Symmetrical 2x2 grid layout across 4 balanced categories: *General & Project*, *Viewport & Simulation*, *Curve Path Mode (Pen Tool)*, and *Overlays, Elements & Layout*.
  - Uniform key badge width (120 px) and dynamic window height calculation (`AdjustWindowRectEx`), eliminating text clipping and bottom dead space.
  - Enforced a strict **One Function = One Shortcut** standard with platform-adaptive modifier labels (`Ctrl` / `Alt` on Windows, `Cmd` / `Opt` on macOS):
    - Removed competing redundant shortcuts (e.g. Redo is exclusively `Ctrl + Y`; Delete is exclusively `Delete`).
    - Unified Mac delete keycode mapping (`case 51: vk = VK_DELETE`) for 1:1 cross-platform parity.
    - Moved complete controls reference from `README.md` into the in-app interactive dialog for a cleaner repository presentation.
- **Third-Party Attribution & About Dialog Expansion (`src/dialog_modals.c`, `src/ui/zupather_clay.c`, `src/ui/zupather_clay.h`, `LICENSE.md`)**:
  - Prominently integrated Nic Barker's **Clay UI Layout Engine (`nicbarker/clay`)** attribution and zlib license notice into `LICENSE.md`, `README.md`, and an 8th dedicated information row inside the **About ZuPather** dialog.
- **Declarative UI Modernization via `nicbarker/clay` (v0.13) & GDI Backend (`src/ui/clay.h`, `src/ui/zupather_clay.h`, `src/ui/zupather_clay.c`, `src/hud_overlay.c`)**:
  - Integrated Nic Barker's Clay high-performance declarative layout engine into ZuPather's core build architecture.
  - Implemented 8 MB static arena allocator, GDI sub-pixel font measurement callback (`zupather_clay_measure_text` via `DT_CALCRECT`), and custom GDI rendering pipeline supporting rounded rectangles, themed borders, anti-aliased typography, and clipping scissors.
  - Implemented `zupather_clay_layout_guide()` in `src/ui/zupather_clay.c` returning exact declarative bounding boxes (`ZupatherClayGuideLayout`) for root panel, header bar, title, shortcut hints, chevron toggles, separator lines, and dynamic content bounds across all HUD panels.
  - Registered Clay source files in `build_windows.bat`, `CMakeLists.txt`, `cmake/sources.cmake`, and `build_macos.command`.
- **Standardized 0.75x HUD Width (330 px) Across All Guide Panels (`src/hud_overlay.h`, `src/hud_overlay.c`, `tools/capture_dialogs.c`)**:
  - Reduced standard expanded guide HUD width by 0.75x (440 x 0.75 = 330 px) defined globally as `#define GUIDE_HUD_EXPANDED_WIDTH 330` (with collapsed width remaining 135 px).
  - Synchronized all 5 Top-Left Guide HUDs (`get_top_left_hud_rect`, `get_top_left_canvas_guide_hud_rect`, `get_top_left_element_guide_hud_rect`, `get_top_left_overlay_guide_hud_rect`, `get_top_left_preview_guide_hud_rect`) to use unified 330 px geometry and Clay layout calculation.
- **Dynamic Word-Wrapping & Elimination of Bottom Dead Space (`src/hud_overlay.c`)**:
  - Implemented `calculate_text_guide_content_height()` and `render_text_guide_lines()` with synchronized text measurement and render boundaries (`text_w = panel_w - 24 = 306 px`), eliminating the measurement mismatch that previously generated massive bottom dead space.
  - Formatted paragraph separation lines to take compact 8 px height instead of oversized 21 px row heights.
  - Eliminated static height caching (`s_cached_*_guide_h`) to guarantee pixel-perfect dynamic recalculation on font and viewport changes with an exact 8 px bottom margin.
- **Symmetrical V3 Proportional Dialog Architecture (`src/dialog_modals.c`, `src/dialog_modals.h`)**:
  - Redesigned themed notice and choice modal dialogs with strict symmetrical 20px padding (left, right, bottom margins).
  - Standardized vertical rhythm: 8px header-to-body, 14px body-to-checkboxes, 4px tightly coupled inter-checkbox spacing, 16px checkbox-to-button, and 28px standard action button height.
  - Implemented dual inline checkboxes for granular warning prompt suppression:
    - `[ ] Don't show this warning again this session` (in-memory session state)
    - `[ ] Don't show this warning again permanently` (persisted to `canvas\zupathconf.inf` under `[DismissedWarnings]`)
  - Cleaned action button row: strictly standard actions (`[ Proceed ]` / `[ Cancel ]` or `[ OK ]`), eliminating redundant third dismiss buttons.
- **Dual-Trigger Curve Hazard Safeguards (`src/dialog_modals.c`, `src/zupather_ui.c`)**:
  - *First-Draw & Slider Safeguard*: Automatically intercepts extreme curve values during mouse drag release (`WM_LBUTTONUP`), quick preset buttons (`-1`, `0`, `+1`), and edit box commits:
    - *Teleport Clump Hazard (+1.00)*: Warns against instant ball teleportation into skull pit.
    - *Clump Trap Hazard (-1.00 / 0.0 px)*: Warns against infinite practical curve length and permanent ball freezing.
    - *Extended Loose Spacing (> 40.7 px)*: Warns against ball spacing exceeding Zuma Deluxe's 40.7 px engine limits.
    - *Multi-Track Level Limit (> 3 Paths)*: Warns on adding Path #4 to #10 regarding vanilla engine limits and ZuCompleluxe requirements.
    - *WebP Format Compatibility*: Warns when selecting Animated WebP assets regarding ZuCompleluxe patching requirements.
  - *Pre-Save Universal Curve Hazard Verification*: Rigorously validates all waypoints (`resampled_pts`), baked spans, and curve points in `SaveCanvasModalProc` and `export_level()` for teleport portals (`+1.00`), extreme clump traps (`-1.00`), extended loose spacing (>= 40.7 px), and extended priority depth layers (>= 5), displaying full native engine compatibility text comparing ZuCompleluxe v0.6.2 (introduced `zumateleport.dll`) / v0.7+ (renamed to `zumapathattr.dll` & paired with `zumapriolayer.dll`) with Zuma Deluxe Vanilla (40.6 px spacing limit & 5-layer 0..4 priority limit).
- **Extended Curve Priority Safeguard & Engine Compatibility Warnings (`src/dialog_modals.c`, `src/dialog_modals.h`, `src/zupather_state.c`, `src/zupather_state.h`, `src/level_io.c`, `src/zupather_ui.c`, `src/hud_overlay.c`)**:
  - Implemented `show_priority_warning_dialog()` triggered during project save (`SaveCanvasModalProc`) and binary track export (`handle_export_path`) whenever curve spans or waypoints utilize extended priority depth layers (`priority >= 5`).
  - Enforced maximum supported priority limit (`Max 20`, layers `0..20`) across `ID_EDIT_PRIO`, mouse wheel scrolling, and `+`/`-` key stepping, clamping out-of-bounds inputs with informative `show_edit_warning_popup()` notifications.
  - Comprehensive engine compatibility disclosure:
    - *Zuma Deluxe Vanilla (Max Priority 4)*: Native engine allocates 5 layers (0..4) across BallDrawer, HoleMgr, CurveMgr, and SparkleMgr with zero bounds checking (PopCap retail levels only used 0 and 1). Running curves with priority >= 5 in vanilla Zuma corrupts heap structures and triggers an immediate 0xC0000005 Access Violation crash.
    - *ZuCompleluxe v0.6*: Introduced `zumapriolayer.dll` for extended priority layers (0..20) for sprites and cutouts (high-priority 10..19 above Frog) and 33 Affinity blend modes.
    - *ZuCompleluxe v0.6.2*: Introduced `zumateleport.dll` for instant portal teleportation (+1.00), extended loose ball spacing (>= 40.7 px), PopCap Curve v1 memory typo fix, and ZPV1 float32 curve trailers.
    - *ZuCompleluxe v0.7+*: Superseded and consolidated `zumateleport.dll` into `zumapathattr.dll`, and with `zumapriolayer.dll` expanded curve priority (rolling marbles, shadows, cutouts, and path preview sparkles) across all layers 0..20 (Max 20).
  - Added session and permanent warning prompt suppression (`[DismissedWarnings] SuppressPriority=1` in `canvas\zupathconf.inf`).
  - Synchronized `show_teleport_warning_dialog` and `show_clump_loose_warning_dialog` compatibility strings to explicitly document the module transition from `v0.6.2 (zumateleport.dll)` to `v0.7+ (zumapathattr.dll)`.
- **Clay UI Action History Stepper (`src/ui/zupather_clay.h`, `src/ui/zupather_clay.c`, `src/dialog_modals.c`)**:
  - Replaced raw text input with a modern Clay numeric stepper: `[-] [ 64 ] [+] actions` (with 16-step increments/decrements, mouse wheel support, and clean owner-drawn buttons), eliminating Win32 edit box border artifacts and cursor distractions.
- **Dismissed Warnings Management in Settings (`src/dialog_modals.c`, `src/zupather_state.h`, `src/zupather_state.c`)**:
  - Added single-row control in Settings Modal Card 3 (Workspace & Environment): `"Dismissed Warning Prompts:"` paired with `[ Reset Session ]` and `[ Reset All ]` action buttons (24px height).
  - Silent INI persistence under section `[DismissedWarnings]` in `canvas\zupathconf.inf`.
- **Immediate Real-Time Zuma Asset Auto-Loading (`src/dialog_modals.c`, `src/level_io.c`)**:
  - Selecting a Zuma Deluxe directory via `handle_set_zuma_folder` or toggling `Use Assets from Linked Zuma Folder` immediately synchronizes `g_use_zuma_assets`, reloads all game assets via `reload_all_game_assets()`, and repaints `g_hwnd_main` in real time.

### Fixed
- **Global Modal Card Header Separator Lines (`src/dialog_modals.c`)**:
  - Added thin horizontal separator lines beneath section card headers in `Preferences` and related modal dialogs for consistent visual hierarchy.
- **Teleportation Path Directional Arrow & Halo Deselection Opacity (`src/canvas_render.c`)**:
  - Synchronized teleportation directional flow arrows and clamping/loose halo colors and opacity scaling (`select_state`) when paths are unselected or hovered.
- **Auto-Updater Asset Selector Hardening (`src/dialog_modals.c`)**:
  - Removed the brittle `strchr(..., ']')` bound in `select_best_release_asset` (using the full JSON buffer limit) and prioritized `.zip` release archives (`+70`) over bare `.exe` assets (`+50`) on Windows.
- **Portable Relative Asset & Capture Paths (`src/zupather_state.c`, `src/layout_editor.c`, `tools/capture_dialogs.c`)**:
  - Removed developer-specific absolute fallback paths in favor of executable-relative and workspace-relative paths for clean portability across clones.
- **macOS Compatibility, Cocoa Input, CoreGraphics Clipping & Self-Contained Static Linking (`src/ui/zupather_clay.h`, `src/compat/win32_macos_shim.h`, `src/compat/win32_macos_gdi.m`, `src/compat/win32_macos_user.m`, `src/dialog_modals.c`, `CMakeLists.txt`, `build_macos.command`, `.github/workflows/build.yml`)**:
  - Guarded `<windows.h>` with `#if defined(_WIN32) && !defined(__APPLE__)` in `src/ui/zupather_clay.h` and added missing Win32 shim declarations (`NCCALCSIZE_PARAMS`, `WVR_REDRAW`, `EM_SETMARGINS`, `EC_*MARGIN`, `DWMWA_*`, `DWMWCP_ROUNDSMALL`, `IDC_WAIT`, `LoadCursorA`, `OutputDebugStringA`).
  - Replaced private `CGContextResetClip` with explicit `clipSaveDepth` `CGContextSaveGState`/`CGContextRestoreGState` tracking, clamped `RoundRect` corner radii, and upgraded `DrawTextA` to CoreText `CTTypesetter` multi-line wrapping and ellipsis truncation (`DT_WORDBREAK`, `DT_END_ELLIPSIS`, `DT_PATH_ELLIPSIS`).
  - Implemented `CREATESTRUCTA` `WM_CREATE` payloads, `SWP_NOMOVE`/`SWP_NOSIZE` guards in `SetWindowPos`, `Edit` child text/backspace/`EN_CHANGE` handling, `A-Z`/`0-9` key mapping, child `WM_MOUSEWHEEL` routing, `TranslateAcceleratorA`, and `performKeyEquivalent:` so `Cmd+H` and editor shortcuts bypass AppKit menu interception cleanly.
  - Configured `CMakeLists.txt` and `build_macos.command` to prefer static WebP/Zstd archives (`.a`), bundle generated `ZuPather.icns`, link `-lz`, and verify zero dynamic Homebrew dependencies via `otool -L` in CI (`build-macos`), while clarifying macOS browser-download prompt wording in the auto-updater.


## [0.4.1.1] - 2026-11-08

### Fixed
- **In-App Auto-Update & JSON Parsing Robustness (`src/dialog_modals.c`)**:
  - Corrected output index increment in `extract_json_value` (`out[out_idx++] = *p;`) fixing a critical bug where non-escaped JSON characters failed to advance the buffer pointer, causing `tag_name`, release titles, and download URLs to terminate as empty strings and falsely reporting "ZuPather is Up to Date".
  - Introduced smart 3-attempt connection retry loop (`INTERNET_OPEN_TYPE_DIRECT` on attempts 1 & 3, `INTERNET_OPEN_TYPE_PRECONFIG` on attempt 2) with dynamic backoff sleep, eliminating false "Unable to Connect to GitHub" failures caused by Windows WPAD proxy auto-discovery latency and transient ISP network resets (`ECONNRESET`).
  - Added visual live progress & status modal popup (`ZuPatherUpdateStatusModal`) displaying real-time connection state (`"Connecting to GitHub Releases..."` -> `"Connection slow, retrying (Attempt %d of 3)..."`), interactive download progress bar with KB counter, and in-memory extraction/integrity verification steps.
  - Implemented anti-spam UI guard locking the "Check for Updates" button (`"Checking..."` disabled state) during background update checks.

## [0.4.1] - 2026-11-08

### Added
- **Hybrid ZPV1 Trailer Engine & Sub-Pixel Waypoint Reconstruction (`src/bezier_path.c`, `src/bezier_path.h`)**:
  - Implemented lossless `ZPV1` EOF trailer serialization appended to CURV Version 2 containers, embedding unconstrained IEEE 754 32-bit float coordinates (`x`, `y`), tunnel flags, visual layer priorities, and departure portal flags (`ZPV1_FLAG_TELEPORT` = `0x80`).
  - Added continuous Bezier curve reconstruction across portal gaps during `bezier_path_import_dat_ex`, dynamically reconstructing smooth control points and tangent handles directly from the primary CURV stream when a trailer is detected.
  - Implemented sub-pixel arc-length (`S`) coordinate projection along cached path waypoints (`path->cache.S`), ensuring portal exit points on short spans (such as 10 px intervals) roundtrip with sub-pixel precision.
- **Instant Portal Teleportation Authoring & Clump Integration (`src/canvas_render.c`, `src/hud_overlay.c`, `src/zupather_state.c`)**:
  - Added instant portal teleportation authoring via dedicated Clump `+1.00` mode (`[1] Button` in HUD, Clump Brush, and property edit boxes).
  - Integrated ZuCompleluxe v0.6.2+ detection badges and canvas tooltips informing users that portal teleportation is active.
- **Testing-Only Extreme Curve Warning Safeguards (`src/dialog_modals.c`)**:
  - Added modal warning dialog (`SaveCanvasModalProc`) detecting extreme chaos/testing configurations: Clump `-1.00` (Ball Trap / 0.0 px spacing where balls stall permanently) and 100% Full-Path Teleportation (instant loss where path start and end collide immediately).
- **macOS Atomic Shims (`src/compat/win32_macos_shim.h`)**:
  - Defined Win32 atomic intrinsic emulations (`MemoryBarrier`, `InterlockedIncrement`, `InterlockedDecrement`, `InterlockedCompareExchange`) via GCC/Clang `__sync_*` built-ins to maintain seamless compilation on macOS Apple Silicon and Intel targets.

### Changed
- **Asynchronous Canvas I/O Thread Safety & Animation Suppression (`src/dialog_modals.c`, `src/zupather_ui.c`)**:
  - Introduced global atomic counter `g_bg_canvas_io_busy` safeguarding background save/open worker threads (`SaveWorkerThread`, `OpenWorkerThread`).
  - Suppressed media animation timer ticks (`IDT_MEDIA_ANIMATION`) while background I/O operations are active, eliminating race conditions and rendering jitter.
- **WebP Memory Safety & Decoupled Threading (`src/image_loader.c`)**:
  - Added 64-byte zero-initialized SIMD padding across raw WebP file and premultiplied image allocations to eliminate potential out-of-bounds reads during multi-threaded rasterization.
  - Set `dec_opt.use_threads = 0` during animated WebP export to guarantee deterministic single-threaded decoding stability.
  - Placed explicit `MemoryBarrier()` calls prior to freeing animated WebP context memory in `image_free`.

## [0.4] - 2026-11-07

Major performance and architecture milestone introducing the **Viewport GPU Acceleration & 60+ FPS Surface Caching Engine**, **Canvas & Bezier Coordinate Clamping Safeguards**, dedicated **Settings & Preferences (`Ctrl+,`)**, **In-App Asynchronous Update Checker**, a redesigned symmetrical **About ZuPather Modal Dialog**, and cross-platform **macOS Cocoa/CoreGraphics parity**.

### Added
- **Viewport GPU Acceleration & 60+ FPS Surface Caching Engine (`src/canvas_render.c`, `src/hud_overlay.c`, `src/zupather_state.c`)**:
  - *Direct Blit Fast-Path (`g_perf_direct_blit`)*: Implemented hardware block transfer (`BitBlt`) bypassing CPU-bound `AlphaBlend` loops on fully opaque HUDs and overlays.
  - *Offscreen HUD Surface Caching (`g_perf_hud_cache`)*: Dedicated DIB offscreen caching for rendered HUD elements, eliminating repetitive CPU rasterization cycles and achieving sustained zero-lag 60+ FPS viewport panning and zooming.
  - *Smooth Mouse Wheel & Precision Event Coalescing (`g_perf_smooth_scroll`)*: High-frequency scroll wheel event coalescing smoothly absorbing precision ticks from gaming mice and macOS touchpads.
- **Dedicated Settings & Preferences Modal (`Ctrl+,`, `src/dialog_modals.c`)**:
  - Modern, dark-themed 3-section dialog (`528 x 532 px`) providing live toggleable control over:
    - *Performance & GPU Acceleration*: Direct Blit, HUD Caching, and Smooth Mouse Wheel.
    - *Action History*: Configurable in-memory undo/redo snapshot capacity (10 to 256 actions, default: 64).
    - *Workspace & Environment*: Three-way runtime theme selector (`Light`, `Dark`, `Use System Default`), Auto-Update policy (`Off`, `Always Ask`, `Update Automatically`), Canvas Coordinate Grid toggle, and Linked Zuma Assets synchronization.
- **In-App Asynchronous Update Checker (`src/dialog_modals.c`, `src/zupather_ui.c`)**:
  - Non-blocking background worker thread (`UpdateCheckThreadProc`) querying GitHub Releases API via WinINet on Windows and `curl` on macOS.
  - Smart platform asset selector matching official versioned packages (`ZuPather-*-windows.zip` on Windows and `ZuPather-*-macos.zip` on macOS).
  - Pure native C in-memory ZIP extractor with DEFLATE decompression, CRC-32 integrity verification, and PE signature validation.
  - Kernel-level NTFS atomic self-swap (`MoveFileExA`) with instant automated rollback protection, completely eliminating external `.bat` files and PowerShell execution.
- **Redesigned About ZuPather Modal Dialog (`src/dialog_modals.c`)**:
  - Redesigned 520x372 px modal with strictly symmetrical 18 px outer margins on all four sides.
  - 7-row *Software Information* card detailing Author, Target Game, Curve & Vector formats (`Zuma .dat, SVG, AI, EPS, PSD, PDF, Affinity (.af)`), Image Formats (`PNG, JPG, WebP, GIF, BMP, TIFF, ICO, PopCap .img`), Video & Config (`MP4, MKV, WebM, AVI, MOV, WMV, levels.xml`), MIT License, and Copyright.
  - Dynamic architecture label indicating platform runtime (`(32-bit x86)`, `(64-bit x64)`, `(macOS ARM64)`, or `(macOS x86_64)`).
  - Quick action buttons: *Check for Updates*, *Buy Me a Coffee*, *GitHub*, and *Close*.
- **Cross-Platform macOS Parity (`src/compat/`)**:
  - Added `DrawIconEx`, `LoadIconA`, and `DestroyIcon` emulation in `win32_macos_gdi.m` with cached `.ico` bundle decoding.
  - Implemented full `BS_AUTOCHECKBOX` custom rendering, theme-adaptive `Edit` control rendering with `ES_CENTER` alignment, and themed `ComboBox` drawing with native arrow indicators in `win32_macos_user.m`.
  - Added checkbox click toggle handling in `win32_macos_user.m` and `SettingsModalWndProc` for macOS.

### Changed
- **Canvas & Bezier Coordinate Clamping Safeguards (`src/bezier_path.c`, `src/canvas_render.c`, `src/zupather_ui.c`)**:
  - Enforced strict coordinate bounding and boundary clamping when manipulating Bezier anchor nodes, tangent control handles, Frog pad anchors, Treasure Point coins, and Cutout/Sprite/BackgroundAlpha layers to prevent out-of-canvas coordinate drift and rendering anomalies.
- **Build Pipelines & Version Metadata**:
  - Bumped version to `v0.4` across Windows PE resource descriptors (`res/zupather.rc`), macOS bundle definitions (`build_macos.command`), and CMake targets (`CMakeLists.txt`).
  - Added `wininet` link dependency in `build_windows.bat` and `CMakeLists.txt`.

## [0.3.0.2] - 2026-11-03

Maintenance update enforcing pure static linking across all build toolchains (MinGW & Apple Clang) to completely eliminate external DLL/dylib runtime dependencies, preventing `libwebpdemux-2.dll` missing errors on Windows and dylib missing errors on macOS.

### Changed
- **Static Linking & Zero Runtime DLL Footprint (`CMakeLists.txt`, `build_macos.command`, `.github/workflows/build.yml`)**:
  - Enforced pure static archive linking (`-static -static-libgcc -Wl,-Bstatic -lwebpmux -lwebpdemux -lwebp -lsharpyuv -lzstd -Wl,-Bdynamic`) under MinGW on Windows, embedding all WebP and Zstd routines directly into the `ZuPather.exe` binary.
  - Configured macOS build pipeline (`build_macos.command`) to prioritize static archive files (`libwebp*.a`, `libzstd.a`) from Homebrew, producing a 100% self-contained `ZuPather.app` bundle that runs without external dependencies or package managers.
  - Updated GitHub Actions CI workflow to build with `-static -static-libgcc` and automatically bundle verified official Google WebM Project Windows binaries (`libwebp-1.4.0-windows-x64.zip`) directly into release packages without committing any DLLs into the Git repository.
- **Third-Party Dependency Documentation (`README.md`)**:
  - Added dedicated **Third-Party Dependencies & Verified Sources** section clearly documenting Google libwebp (v1.4.0) with official WebM project distribution URLs and BSD 3-Clause licensing.

## [0.3.0.1] - 2026-11-03

Critical hotfix addressing an Access Violation (`0xC0000005`) crash during software sprite blending, an image loader I/O loop on missing default assets, and test suite alignment with canonical layout spaces.

### Fixed
- **Fatal Exception `0xC0000005` in Blended Sprite Rasterizer (`src/canvas_render.c`)**:
  - Replaced thread-transient memory Device Contexts with permanent screen-compatible DCs (`CreateCompatibleDC(NULL)`) in `draw_sprite_blended` and `draw_rotated_image_fast_cel`, preventing orphaned DC handles upon frame teardown.
  - Resolved GDI bitmap object locking leaks by saving and restoring the initial stock bitmap (`s_blend_old_bm`, `s_sp_old_bm`, `s_rot_old_bm`) prior to `DeleteDC` and `DeleteObject`.
  - Corrected dynamic capacity sizing (`ZP_IMAX(dim + 64, cap)`) to guarantee buffer boundaries across all window resize and canvas zoom operations.
  - Added strict allocation validation and boundary clamping with graceful fallback to `GdiAlphaBlend` if DIB section memory allocation fails.
- **Disk I/O Storm & Error Log Flooding on Missing Default Assets (`src/zupather_state.c`)**:
  - Added one-time execution attempt guards (`s_attempted`) to `load_default_cutout_sprite()`, `load_default_sprite_sprite()`, and `load_default_bgalpha_sprite()`, eliminating redundant disk queries and log writes per second when default assets are absent.
- **Regression Test Suite Compatibility (`tests/test_layout_roundtrip.c`)**:
  - Updated assertions across Tests 8, 10, 14, and 15 to seamlessly accept both canonical 640x480 coordinates and 1200x675 representations from `ZuCompleluxe`, bringing all 16 regression tests to 100% PASS.

## [0.3.0] - 2026-11-03

Major update introducing the **33 Affinity Blend Modes Engine for Overlay Tools**, full **Map Manager integration**, Zuma game assets synchronization, and cross-platform version alignment across Windows and macOS.

### Added
- **33 Affinity Blend Modes Engine for Overlay Tools (`src/canvas_render.c`, `src/zupather_state.h`, `src/zupather_ui.c`)**:
  - Implemented the complete suite of 33 industry-standard Affinity blend modes across 7 categories:
    - *Normal*: Normal, Pigment
    - *Darken*: Darken, Multiply, Color Burn, Linear Burn, Darker Color
    - *Lighten*: Lighten, Screen, Color Dodge, Add, Lighter Color
    - *Contrast*: Overlay, Soft Light, Hard Light, Vivid Light, Linear Light, Pin Light, Hard Mix
    - *Comparative*: Difference, Exclusion, Subtract, Divide
    - *Component*: Hue, Saturation, Color, Luminosity
    - *Special / Artistic*: Average, Negation, Reflect, Glow, Contrast Negate, Erase
  - Direct per-pixel live software blending in 100% mathematical parity with `zumapriolayer.dll` and the *ZuCompleluxe v0.6* engine specification.
  - Interactive overlay controls: categorized 7-tier popup context menu (`show_blend_mode_popup_menu`) for selected `<Sprite>` and `<Cutout>` elements.
  - Real-time mouse-wheel and keyboard cycling through blend modes with live viewport compositing and transactional undo/redo history support (`undo_snapshot_capture`).
  - Seamless XML roundtripping of `blend="..."` attributes across `.zupath` canvas projects and Zuma Deluxe `levels.xml`.
- **Map Manager & Level Synchronization (`src/dialog_modals.c`, `src/level_io.c`)**:
  - Integrated full **Map Manager** interface (`Ctrl+Shift+M` / Toolbar `Map`) enabling direct inspection, import, export, and deletion of custom Zuma Deluxe levels.
  - Real-time synchronization between active canvas projects and Zuma Deluxe installation directories (`levels.xml` and `settings.xml`).
  - Validation safeguards for level names, asset paths, and XML structure integrity.
- **Widescreen & Layout Foundation Parity**:
  - Added widescreen layout verification and coordinate conversion foundations aligned with `ZuCompleluxe v0.6`.
  - Added themed notification dialog for the Layout Editor directing manual modifications to `properties/layout.xml` during ongoing stability improvements.
- **Cross-Platform Metadata & Build Synchronization**:
  - Bumped version metadata to `v0.3.0` across Windows PE resource descriptors (`res/zupather.rc`), CMake configurations (`CMakeLists.txt`), and native macOS App bundle definitions (`build_macos.command`).

### Changed
- Temporarily disabled the Layout Editor button on the main toolbar with an informative notice dialog directing users to direct `properties/layout.xml` configuration while the visual layout system undergoes stabilization.

---

## [0.2.0] - 2026-10-27

Major milestone architecture release establishing native **macOS compatibility** (Apple Silicon M1/M2/M3/M4 & Intel x86_64) alongside Windows, introducing a dedicated zero-dependency **Win32-to-Cocoa/CoreGraphics/CoreText shim layer**, a decoupled **dual-OS build pipeline** (`build_windows.bat` and `build_macos.command`), **pixel-identical rendering**, and **persistence of canvas progression difficulty** across project Save and Open sessions.

### Added
- **Native macOS Port & Cocoa Compatibility Layer (`src/compat/`)**:
  - Engineered an in-house translation subsystem translating Win32 User32/GDI API calls into Apple Native Cocoa, CoreGraphics, and CoreText primitives with zero external GUI framework bloat.
  - **Windowing & Message Loop (`src/compat/win32_macos_user.m`)**:
    - Translates `NSWindow`, `NSView` (`ZPContentView`), and Cocoa run-loop events into Win32 messages (`WM_PAINT`, `WM_COMMAND`, `WM_LBUTTONDOWN`, `WM_MOUSEMOVE`, `WM_TIMER`, `WM_KEYDOWN`, etc.).
    - Implemented virtual child window management, owner-drawn controls (`BS_OWNERDRAW`, `WM_DRAWITEM`), status bar (`STATUSCLASSNAME`), and property system (`SetPropA`, `GetPropA`, `RemovePropA`).
    - Added native Cocoa ListBox and ComboBox subsystems with complete `LB_*` and `CB_*` message dispatch, themed rendering, and native macOS `NSMenu` popups for dropdown selection.
    - Implemented multi-monitor geometry query shims (`MonitorFromWindow`, `GetMonitorInfoA`) mapped to `NSScreen`.
  - **CoreGraphics & CoreText 2D Vector Rendering Subsystem (`src/compat/win32_macos_gdi.m`)**:
    - Provides high-performance 32-bit BGRA DIB memory device contexts (`CreateCompatibleDC`, `CreateDIBSection`, `BitBlt`, `AlphaBlend`).
    - Fully typed GDI object management (`ZP_GDIOBJ__`) supporting pens, solid brushes, CoreText fonts (`CTFontRef`), and clipping regions (`CombineRgn`, `SelectClipRgn`, `ExcludeClipRect`).
    - Fixed GDI object type dispatch in `GetCurrentObject` to return exact selected pen, brush, font, or bitmap handles.
    - Implemented encapsulated off-screen framebuffer blitting via `zp_macos_create_hdc_image(HDC hdc)`.
  - **ImageIO Image Loading, Saving & Resource Management (`src/compat/win32_macos_io.m`)**:
    - Decodes and encodes PNG, JPEG, BMP, and GIF via native Apple ImageIO frameworks using modern non-deprecated UTI literals (`CFSTR("public.png")`, etc.).
    - Robust embedded resource lookup engine (`FindResourceA`) supporting both flattened and nested bundle layout schemes (`Resources/`, `Resources/assets/media/`, `Resources/assets/fonts/`).
    - Path normalization helper automatically resolving Windows backslashes (`\`) to POSIX forward slashes (`/`).
- **Decoupled Dual-OS Build Pipeline**:
  - `build_windows.bat`: Standalone, auto-adaptive Windows builder supporting MSVC and MinGW-w64 with icon resource compilation.
  - `build_macos.command`: Double-clickable terminal runner enabling one-click builds directly from macOS Finder.
- **Cross-Platform CMake Architecture (`CMakeLists.txt`)**:
  - Added native conditional platform branches (`if(WIN32)` vs `elseif(APPLE)`) compiling Objective-C (`.m`) sources and linking Cocoa, Carbon, QuartzCore, CoreGraphics, CoreText, ImageIO, and UniformTypeIdentifiers frameworks on macOS.

### Fixed
- **Canvas Progression Difficulty Reset on Project Open (`src/level_io.c`, `src/zupather_state.c`, `src/dialog_modals.c`)**:
  - Fixed a critical bug where opening any existing canvas reset the level progression difficulty back to `Medium` (`zupather-medium`).
  - Removed the hardcoded difficulty reset from `reset_map_and_dev_attributes()`.
  - Ensured `load_canvas_settings_xml` accurately preserves saved difficulties (`extreme`, `hard`, `easy`, `dev-test`, or `medium`) when loading into the active editor.
  - Guaranteed that newly created canvases from `New Canvas Setup` default to `Medium`, while reopened canvases faithfully restore and display their saved difficulty in the `Save Canvas` dialog.
- **Header Boundary Isolations (`src/image_loader.c`, `src/level_io.c`, `src/zupather_state.c`)**:
  - Enclosed platform-specific Win32 Windows Imaging Component (WIC) and Windows Media Foundation (MF) code inside `#if defined(_WIN32) && !defined(__APPLE__)` boundary guards.

### Changed
- **Version & Metadata Alignment**:
  - Updated application version string `ZUPATHER_VERSION_STR` to `v0.2.0`.
  - Updated Windows PE resource metadata (`res/zupather.rc`) to File Version `0.2.0.0` and Product Version `0.2.0`.
  - Updated CMake project configuration to `0.2.0`.
  - Updated macOS bundle short version string and bundle version to `0.2.0`.
  - Updated `README.md` documentation to `v0.2.0`.

## [0.1.6] - 2026-10-26

Major vector interoperability, stability, and diagnostic logging release introducing native **Serif Affinity compound document parsing** (`.af`, `.afdesign`, `.afphoto`, `.afpub`), **Adobe Illustrator PostScript parsing** (`.ai`, `.eps` / Photoshop "Paths to Illustrator..."), **Adobe Photoshop Document WorkPath knot extraction** (`.psd`), direct **Adobe Illustrator curve export** (`.ai`), **Animated WebP canvas resize crash elimination**, and **per-session diagnostic error logging** (`error.txt`).

### Added
- **Native Serif Affinity Compound Document Parser (`src/ai_psd_path.c`, `src/ai_psd_path.h`)**:
  - Implemented a native parser for Serif Affinity binary compound archives (`.af`, `.afdesign`, `.afphoto`, `.afpub`) with signature `\0\xFFKA`.
  - Decompresses internal document object model (DOM) streams using statically linked Zstandard (`libzstd`) with zero external runtime DLL dependencies.
  - Automatically detects and parses Artboard bounds and canvas dimensions (e.g. 1200 × 675 in `spiralof8.af`).
  - Extracts PolyCurve geometry blocks (`svrC\x01DvCP` / `PCrv`), reading 18-byte knot triplets (incoming control handle `0x0200`, anchor point `0x0002`/`0x0001`, outgoing control handle `0x0100`).
  - Decodes row-major 2D affine transformation matrices `(mrfX` (`Xfrm(` `[a, c, tx, b, d, ty]`), applying scaling, rotation, and translation directly to anchors and Bézier tangent handles without distortion.
- **Adobe Illustrator (.ai, .eps) & Photoshop "Paths to Illustrator" Parser (`src/ai_psd_path.c`, `src/ai_psd_path.h`)**:
  - Added support for Adobe Illustrator PostScript formats and Photoshop's *Export > Paths to Illustrator...*.
  - Parses header bounding boxes (`%%BoundingBox`, `%%HiResBoundingBox`, `%AI3_Cropmarks`) for canvas dimension initialization.
  - Supports PostScript path operators: `m` (moveto), `l` (lineto), `c` (curveto), `v` (smooth curveto with start coinciding), `y` (curveto with end coinciding), `h` (closepath), `cm` (concatmatrix 2D affine transform), and path strokers/terminators `S`, `s`, `F`, `f`, `B`, `b`, `N`, `n`.
  - Accurately converts bottom-up PostScript coordinate space to top-down canvas coordinate space: `y_canvas = y_bbox_top - y_ps`.
- **Adobe Photoshop Document (.psd) WorkPath Knot Extraction (`src/ai_psd_path.c`, `src/ai_psd_path.h`)**:
  - Added native reading of Adobe Photoshop `.psd` documents with magic `8BPS`.
  - Scans Image Resource Blocks for IDs 2000 through 2998 (*WorkPath* and *Vector Masks*).
  - Parses 26-byte path records and 32-bit fixed-point coordinates (24-bit fraction, normalized to image dimensions).
- **Adobe Illustrator (.ai) Curve Exporter (`src/ai_psd_path.c`, `src/level_io.c`)**:
  - Added `Adobe Illustrator Path (*.ai;*.eps)` export filter in the **Export Curve Path** dialog.
  - Generates standard EPSF-3.0 Adobe Illustrator PostScript format with layer separation, fully compatible with Adobe Illustrator, Photoshop, Affinity, and Inkscape.
- **Per-Session Diagnostic Error Logging (`src/zupather_state.c`, `src/zupather_state.h`, `src/zupather_ui.c`, `src/dialog_modals.c`)**:
  - Implemented an automated single-file per-session error log (`error.txt`) created adjacent to the executable.
  - Replaces the log cleanly upon each application run without appending stale logs across sessions.
  - Captures structured warnings, modal failure dialogs, image decoding failures, and unhandled Win32 SEH exceptions with CPU register dumps and stack backtraces.
- **Build System Static ZSTD Integration (`build.bat`, `cmake/sources.cmake`, `.gitignore`)**:
  - Statically links `libzstd` (`-Wl,-Bstatic -lzstd -Wl,-Bdynamic`) to preserve the single-binary zero-dependency architecture.
  - Added `error.txt` to `.gitignore`.

### Fixed
- **Animated WebP Resize Crash in Canvas Affect Transform (`src/image_loader.c`)**:
  - Fixed an unhandled memory access violation / crash when resizing animated WebP background images in Canvas Mode with *Affect Transform* enabled.
  - Implemented frame-by-frame bilinear resampling allocating dedicated pre-multiplied decode buffers (`premul_buf`) matched to canvas dimensions.

### Changed
- **Version & Metadata Alignment**:
  - Updated in-app splash screen version indicator badge to `v0.1.6`.
  - Updated Windows PE resource metadata (`res/zupather.rc`) to File Version `0.1.6.0` and Product Version `0.1.6`.
  - Updated CMake project configuration to `0.1.6`.
  - Updated `README.md` documentation and version header to `v0.1.6`.

## [0.1.5] - 2026-10-23

Major maintenance and feature release introducing the **Hierarchical SVG Transform Engine** with full 2D affine matrix transformation support (`matrix`, `translate`, `scale`, `rotate`, `skewX`, `skewY`), nested group `<g transform="...">` tree propagation, sub-pixel floating-point curve ingestion, a dedicated **Settings & Preferences Suite** (`Ctrl+,`), **Viewport GPU Acceleration & 60+ FPS Surface Caching**, **Three-Way Color Theme Architecture** (`Light`, `Dark`, `Use System Default`), and configurable **Action History Limit**.

### Added
- **Settings & Preferences Architecture (`src/dialog_modals.c`, `src/zupather_ui.c`)**:
  - Added dedicated top-level `Settings` menu bar between `Edit` and `View` with shortcut `Ctrl+,`.
  - Added quick-toggle menu items for direct hardware blit, HUD surface caching, and smooth wheel throttling without opening the dialog modal.
  - Symmetrically balanced modal dialog design with flat container cards (`PERFORMANCE & GPU ACCELERATION`, `ACTION HISTORY`, `WORKSPACE & ENVIRONMENT`), eliminating redundant horizontal divider lines.
  - Enforced uniform 20px margins across all four boundaries (top, bottom, left, and right) for bottom action buttons (*Reset Defaults*, *Cancel*, *Save & Apply*).
- **Performance & Viewport GPU Acceleration (`src/canvas_render.c`, `src/zupather_state.c`)**:
  - **Direct Blit (Hardware Optimization)**: Fast-path GDI `BitBlt` block transfers bypassing CPU AlphaBlend loops on fully opaque HUD surfaces and background buffers.
  - **Offscreen HUD Surface Caching**: Pre-renders and caches HUD elements and overlays into offscreen DIB surfaces, eliminating redundant per-frame drawing for zero-lag 60+ FPS zoom, pan, and scroll operations.
  - **Smooth Mouse Wheel & Precision Event Coalescing**: Smooth handling of high-frequency mouse wheel ticks on gaming and precision mice, preventing event queue backlog during rapid zooming.
- **Three-Way Color Theme System (`src/zupather_state.c`, `src/zupather_ui.c`)**:
  - Implemented 3 theme choices: `Light`, `Dark`, and `Use System Default` (serving as default on initial launch when no configuration exists).
  - Implemented real-time bi-directional synchronization between the live application theme and the Settings modal, ensuring the dropdown always accurately displays the active theme.
  - Custom owner-drawn combobox with 150px width accommodating full text `Use System Default` without clipping and 24px height matching numeric inputs.
  - Persistent theme configuration saved to `zupathconf.inf` under `Theme=`.
- **Configurable Action History Capacity (`src/undo_redo.c`, `src/dialog_modals.c`)**:
  - Added configurable undo/redo snapshot limit (default: 64 actions) via a compact numeric input box with memory boundary validation.
  - Maintained zero disk cache overhead with pure in-memory state retention.

### Fixed
- **SVG Transform Hierarchy & Matrix Stacking (`src/svg_path.c`)**:
  - Re-architected SVG path ingestion from a flat `<path>` scanner into a stack-based XML tree walker (supporting up to 64 levels of nested `<g>` elements).
  - Implemented 2D affine transformation matrices (3x3 homogeneous coordinates) with full parent-to-child matrix concatenation (M_eff = M_parent * M_child).
  - Added support for all SVG 1.1/2.0 transform operations: `matrix(a,b,c,d,e,f)`, `translate(tx[, ty])`, `scale(sx[, sy])`, `rotate(angle[, cx, cy])` with custom rotation centers, `skewX(angle)`, and `skewY(angle)`, including multi-transform chains within a single attribute.
  - Resolved an issue where cloned, rotated, or translated paths exported from vector suites like **Affinity** and **Adobe Illustrator** (such as radial pinwheels or multi-spiral tracks in `spiralof8.svg`) were stripped of their transforms and stacked directly on top of each other.
  - Resolved coordinate offset distortion in artboard-relative SVG exports (e.g. `longrangetest.svg`), ensuring artboard translations correctly map paths into project canvas world coordinates.
- **Bézier Node & Handle Vector Transformation**:
  - Transformed both anchor positions (x, y) as spatial points and tangent handles (`hin_x, hin_y`, `hout_x, hout_y`) as relative direction vectors under any affine mapping (including non-uniform scaling, reflection, and rotation).
  - Maintained full sub-pixel floating-point precision throughout parser stages without premature integer truncation.
- **Non-Renderable Block Isolation**:
  - Added parsing filters to automatically skip paths declared inside definition blocks (`<defs>`, `<clipPath>`, `<mask>`, `<style>`, and `<metadata>`), preventing masks or clip geometries from being erroneously imported as playable Zuma curve tracks.

### Changed
- **Version & Metadata Alignment**:
  - Updated in-app splash screen version indicator badge to `v0.1.5`.
  - Updated Windows PE resource metadata (`res/zupather.rc`) to File Version `0.1.5` and Product Version `0.1.5`.
  - Updated CMake project configuration to `0.1.5`.
  - Updated `README.md` documentation and version header to `v0.1.5`.

---

## [0.1.4.1] - 2026-10-20

Targeted maintenance hotfix aligning compatibility notices and dialog modals with the **ZuCompleluxe** engine patcher framework (`modules\zumaextrapath.dll`, `modules\zumawebp.dll`) and the upcoming **Zuma Compleluxe** total conversion mod, accurately reflecting vanilla Zuma Deluxe curve limits.

### Fixed
- **ZuCompleluxe Framework & Compatibility Dialog Alignment**:
  - Clarified the distinction between the **ZuCompleluxe** engine patcher framework (`modules\zumaextrapath.dll`, `modules\zumawebp.dll`) and the upcoming **Zuma Compleluxe** total conversion mod across all in-app dialog modals.
  - Corrected the multi-track level warning dialog (`show_extra_paths_warning_ex`): accurately noted that vanilla `Zuma.exe` natively only reads up to 3 curve paths (`curve`, `curve2`, `curve3`) and completely ignores any 4th curve or beyond, rather than crashing or failing to load.
  - Clarified that levels utilizing 4 to 10 curve tracks require Zuma Deluxe patched with the ZuCompleluxe framework (`modules\zumaextrapath.dll`) or running under the Zuma Compleluxe mod.
  - Updated the 10-path limit warning dialogs (`show_path_limit_warning_ex` and `show_import_path_limit_warning`) to reflect that the 10-path allocation ceiling is defined by the ZuCompleluxe engine framework.
  - Clarified the WebP and Video animation notice dialogs (`show_webp_patch_warning_ex` and `show_video_load_warning`) to specify that Animated WebP playback is powered by `modules\zumawebp.dll` under ZuCompleluxe / Zuma Compleluxe.

### Changed
- **Version & Metadata Alignment**:
  - Updated in-app splash screen version indicator badge to `v0.1.4.1`.
  - Updated Windows PE resource metadata (`res/zupather.rc`) to File Version `0.1.4.1` and Product Version `0.1.4.1`.
  - Updated CMake project configuration to `0.1.4.1`.

---

## [0.1.4] - 2026-10-19

Targeted engine release introducing the adaptive Zuma engine `.dat` curve importer with automatic least-squares Bézier curve reconstruction, full compatibility with custom level editors and mod formats (including *Zuma Glitched Remake*), multi-track XML level parser robustness, and sub-pixel curve fidelity.

### Added
- **Adaptive Zuma Engine `.dat` Curve Importer (`src/bezier_path.c`)**:
  - Re-engineered `bezier_path_import_dat_ex` based on decompiled `Zuma.exe` engine runtime logic (`CurveMgr::LoadCurve`), decoupling discrete waypoint ingestion from rigid PopCap editor control-point structures.
  - Added support for `.dat` files authored with non-standard, modified, or custom tool headers (such as "DeathKnight Zuma Bessel Generator", "GScienceStudio", or custom mod signatures found in *Zuma Glitched Remake*), eliminating erroneous `DAT_ERR_INVALID_CP_COUNT` rejections.
  - Implemented analytical least-squares cubic Bézier curve fitting (`fit_bezier_segment_points`, `extract_adaptive_control_points`) with recursive subdivision when standard PopCap control points are absent or custom, guaranteeing sub-pixel curve deviation (< 1.0 px) while yielding clean, intuitive, and fully editable Bézier anchors.
  - Maintained 100% bitwise parity and control point integrity for official vanilla PopCap `.dat` curve files.
- **Multi-Track Zuma Level Importer Robustness (`src/dialog_modals.c`)**:
  - Enhanced Zuma level XML parser in `import_zuma_level_to_canvas` and `show_zuma_level_attributes_dialog` to support both `curve` and `curve1` attribute keys in `<Graphics>` tags.
  - Fixed an issue where custom mod levels declaring track 1 as `curve1` (e.g. `betawings`, `final`, `longpit`) failed to load their first curve.

### Fixed
- **Attribute Span Half-Open Interval Boundary**:
  - Corrected `attrs_at` boundary evaluation (`s < (b[k].s_d - 1e-5)`) to strictly conform to half-open interval `[s_c, s_d)`, preventing false attribute overlaps at segment transition boundaries.

### Changed
- **Version & Metadata Alignment**:
  - Updated in-app splash screen version indicator badge to `v0.1.4`.
  - Updated Windows PE resource metadata (`res/zupather.rc`) to File Version `0.1.4.0` and Product Version `0.1.4`.
  - Updated CMake project configuration to `0.1.4`.

---

## [0.1.3] - 2026-10-17

Major feature release introducing Canvas Affect Transform, enabling proportional, synchronized transformation of level elements, curves, and overlay assets during canvas resizing and panning, backed by non-destructive image resampling and full undo/redo dimensions tracking.

### Added
- **Canvas Mode "Affect Transform" Subsystem**:
  - Added new dedicated controls section directly below **Image Alignment** in the Top-Right Canvas Tools HUD.
  - Provided three toggleable boolean options:
    1. `[x] Include Element (Frog & Coin)`: Proportionally scales Frog shooter anchor and Treasure Point coin waypoints with the canvas.
    2. `[x] Include Curve (Paths & Attrs)`: Proportionally scales all path anchor coordinates (x, y), tangent handles (h_in, h_out), and curve attribute spans (`CurveSpan` tunnel and priority offsets off_c, off_d) according to exact arc-length stretch ratios.
    3. `[x] Include Overlay (Cutout/Sprite)`: Proportionally transforms both placement coordinates (x, y) and image dimensions (w, h) of Cutouts, Sprites, and Background Alpha masks.
  - Integrated with all canvas resize pathways: 8 interactive drag handles, Center Move handle, HUD Apply button, HUD/Menu preset buttons (640x480, 800x600, 1024x768, 1280x720), and keyboard arrow key handle nudging.
  - Documented Affect Transform shortcuts and behavior in the in-app Canvas Guide HUD (<kbd>F1</kbd>).
- **Non-Destructive Image Resampling (`orig_bits`)**:
  - Implemented pristine original bitmap retention in `CanvasImage` (`orig_bits`, `orig_width`, `orig_height`).
  - Added `image_resize_in_place()` which performs bilinear resampling directly from pristine unscaled source pixels, preventing generational quality degradation or blurring during continuous 60 FPS viewport resizing.

### Fixed
- **Dimension-Aware Level Export**:
  - Updated asset exporter in `level_io.c` to detect dimension modifications (`is_resized`) on Cutouts, Sprites, and Background Alphas.
  - Resized assets are cleanly re-encoded and exported to target directories rather than bypassing resizing via raw file copies.
- **Undo / Redo Overlay Dimension Synchronization**:
  - Extended memory undo snapshots (`UndoCutoutSnapshot`, `UndoSpriteSnapshot`, `UndoBgAlphaSnapshot`) with image width and height tracking.
  - Restoring state via <kbd>Ctrl</kbd>+<kbd>Z</kbd> / <kbd>Ctrl</kbd>+<kbd>Y</kbd> now accurately restores previous asset dimensions via non-destructive resampling.
- **Keyboard Arrow Key Canvas Nudging**:
  - Connected keyboard arrow keys in Canvas Mode to `apply_canvas_transform()`.
  - Added baseline protection and automatic `"Nudge Canvas Resize"` / `"Nudge Canvas Move"` undo snapshot recording.

### Changed
- **Version & Metadata Alignment**:
  - Updated in-app splash screen version indicator badge to `v0.1.3`.
  - Updated Windows PE resource metadata to File Version `0.1.3.0` and Product Version `0.1.3`.

---

## [0.1.2] - 2026-10-17

Major feature and stability release introducing cross-toolchain CMake and GitHub Actions CI, curve segment subdivision and node insertion in Draw Mode, stacked overlay layer cycling, and complete Undo/Redo hardening across all editor modules.

### Added
- **CMake Build System & GitHub Actions CI**:
  - Added root `CMakeLists.txt` and explicit source manifest `cmake/sources.cmake` supporting cross-toolchain compilation with MSVC (Visual Studio 2022) and MinGW-w64 (MSYS2 / GCC).
  - Added multi-platform GitHub Actions CI workflow (`.github/workflows/build.yml`) with matrix testing for MSVC (x64) and MinGW (x64) and automatic binary artifact publishing.
  - Embedded Windows PE resource script (`res/zupather.rc`) automatically across both MSVC (`rc.exe`) and MinGW (`windres.exe`).
  - Added comprehensive build instructions in `README.md` covering automated `build.bat` and CMake commands.
- **Draw Mode Bézier Segment Subdivision & Insertion**:
  - Added segment insertion: split any curve segment at arbitrary parameter `t` using De Casteljau subdivision while mathematically preserving 100% of the curve's curvature geometry.
  - Enforced strict modifier condition: holding <kbd>Alt</kbd> (or <kbd>Ctrl</kbd>+<kbd>Alt</kbd>) over a curve segment displays an interactive cyan target reticle and floating badge `+Insert Node (Alt+LMB) [X, Y]`.
  - Pure Left Click (LMB) remains strictly reserved for drawing curves and adding new anchor nodes without any interruption or hijacking.
  - Enforced strict <kbd>Ctrl</kbd> requirement for selecting anchor nodes (`Ctrl + Click` / `Ctrl + Drag Marquee`).
  - Added <kbd>Insert</kbd> keyboard shortcut to subdivide the segment between the active selected node (`k`) and the previous node on the path (`k-1`) at midpoint (`t = 0.5`).
- **Overlay Mode Stacked Layer Cycling**:
  - Added <kbd>Ctrl</kbd>+<kbd>Alt</kbd>+Left Click to cycle selections through overlapping/stacked overlay objects (Cutouts, Sprites, Alpha Masks) from top layer to bottom layer with circular wrap-around.

### Fixed
- **Comprehensive Undo / Redo Hardening**:
  - Implemented `undo_ensure_baseline()` across all editing operations to guarantee an initial reference snapshot before the first mutation.
  - Fixed Cutout and Sprite deletion undo: deleting an overlay cutout now cleanly records an undo snapshot and restores properly on <kbd>Ctrl</kbd>+<kbd>Z</kbd>.
  - Fixed Coin deletion and Frog position edit undo tracking.
  - Fixed Canvas resize undo capture upon drag handle release.
  - Fully integrated curve node insertion into the undo/redo stack (`"Insert Curve Node"`).

### Changed
- **Version & Metadata Alignment**:
  - Updated in-app splash screen version indicator badge to `v0.1.2`.
  - Updated Windows PE resource metadata to File Version `0.1.2.0` and Product Version `0.1.2`.

---

## [0.1.1.1] - 2026-10-16

Minor maintenance patch resolving layout clipping in the Attribute Mode guide panel and updating the splash screen version badge.

### Fixed
- **HUD Guide Layout**:
  - Fixed an issue where shortcut rows in Attribute Mode were truncated at the bottom of the floating guide panel.
  - Updated `get_guide_content_height()` to dynamically calculate the panel height from shortcut entries, ensuring all items remain fully visible.

### Changed
- **Splash Screen Version Badge**:
  - Updated version indicator to `v0.1.1.1`.
  - Added adaptive styling for Dark and Light themes.

---

## [0.1.1] - 2026-10-16

Comprehensive portability update embedding all typography fonts and gameplay sprites directly into the unified executable, alongside Space Arena attribute safeguards and dialog interaction fixes.

### Added
- **Embedded Asset Pipeline (100% Standalone Self-Contained Binary)**:
  - Embedded all 4 application font files (`AtkinsonHyperlegible-Regular.ttf` ~53 KB, `AtkinsonHyperlegible-Bold.ttf`, `JetBrainsMono-Regular.ttf`, `JetBrainsMono-Bold.ttf`) directly as Win32 PE resources (`IDR_FONT_*`). ZuPather dynamically mounts them in memory via `AddFontMemResourceEx`, ensuring custom UI typography renders on any Windows system with zero external font files or installation.
  - Embedded all 14 gameplay and preview sprites (`SMALLFROGonPAD.png`, `COIN.png`, `SKULL.png`, and 11 `baBall*.png` colored ball textures) as Win32 binary resources (`IDR_SPRITE_*`) stream-loaded into GDI+ via `SHCreateMemStream` with disk fallback.
  - Embedded application splash image (`ZuSPLASHscreen.jpg`), vector GitHub brand logo (`github.svg`), and high-resolution icon (`ZUpather.ico`).
  - Integrated official Windows PE `VERSIONINFO` metadata resource directly into the executable (File Version 0.1.1.0, Product Version 0.1.1).
- **Space Arena Safeguards & Explanatory Feedback**:
  - Integrated dedicated `[SPACE ARENA]` badge beside the dialog title and `[Overridden by Space]` asset header indicators when `space="true"` (`g_map_is_space`).
  - Added an informative confirmation notice when saving a Space map or toggling the Space checkbox, detailing the 6 visual layers and engine attributes overridden by Zuma's procedural starfield.

### Changed
- **Save Canvas Modal Refinement**:
  - Maintained clean, non-intrusive subtitle `Saves canvas folder and settings.xml to ./canvas/<name>/` across all modes, perfectly harmonized with live animation RAM budget telemetry.
  - Polished themed confirmation modals by removing unnecessary horizontal divider lines for a cleaner modern aesthetic.
- **Splash Screen Version Alignment**:
  - Updated in-app splash screen version indicator badge to `v0.1.1`.

### Fixed
- **State & XML Persistence**:
  - Fixed `load_canvas_settings_xml()` attribute reset behavior during folder scans to ensure `g_map_is_space` state is never inadvertently cleared.
  - Preserved `map_is_space` and `map_has_skullrot` in `UndoSnapshot` during undo/redo history operations.
- **Progression Difficulty Combobox Freezing**:
  - Resolved an interaction freeze where clicking the Progression Difficulty dropdown on levels with zero cutout/sprite assets became unresponsive by providing an independent window subclass procedure (`g_orig_save_combo_diff_proc`).

---

## [0.1.0.1] - 2026-10-16

Maintenance update establishing pure portable configuration isolation and visual splash version alignment.

### Changed
- **Pure Portable Architecture & Config Isolation**:
  - Eliminated Windows Registry fallback (`HKCU\Software\ZuPather`) in favor of strict, isolated file persistence via `canvas/zupathconf.inf`.
  - Deleting `zupathconf.inf` now completely and reliably resets ZuPather to a clean factory state with zero residual path caches.
  - Updated in-app splash screen version indicator badge to `v0.1.0.1`.

---

## [0.1.0] - 2026-10-16

Initial milestone release establishing the complete, standalone vector path editor, level asset composer, and binary curve compiler for *Zuma Deluxe* and the *ZuCompleluxe* engine.

### Added

- **Vector Bézier Core & Arc-Length Parameterization**:
  - High-precision cubic Bézier curve calculation with analytical tangent and curvature derivatives.
  - Numerical arc-length integration with uniform equidistant resampling (`Δs = 1.0 px`) guaranteeing uniform ball rolling speed in-game.
  - Drift-free delta quantization tracking cumulative fractional sub-pixel errors to eliminate positional drift across thousands of path waypoints.
  - Multi-track curve architecture supporting from 1 path up to 10 independent active curves per level (`curve` through `curve10`), fully compatible with the *ZuCompleluxe* multi-curve engine.

- **Visual Win32 WYSIWYG Editor**:
  - Standalone single-binary Win32 architecture with zero external runtime DLL dependencies.
  - Real-time double-buffered GDI canvas supporting smooth panning, zooming, coordinate grids, and pixel-precise layout measurements.
  - Adaptive Dark and Light theme engine with instant runtime switching, custom owner-drawn menus, title bar integration, and cohesive high-contrast UI palettes.

- **Interactive Level Authoring Tools**:
  - **Pen Tool**: Dynamic vector point addition, continuous tangent control handle manipulation, anchor node insertion, and path closing.
  - **Selection & Node Editing**: Click-and-drag node translation, tangent handle modification, snapping guides, and multi-node inspection.
  - **Frog Shooter Placement**: Interactive frog anchor placement (`gx`, `gy`) with real-time visual pad rendering and coordinate synchronization.
  - **Treasure Point Coin Placer**: Interactive coin waypoint positioning with automatic curve proximity indexing.
  - **Attribute Spans Subsystem**: Interactive segment tagging for In-Tunnel flags, speed/acceleration modifiers, and rendering priority layers (`0..4`).
  - **Cutout, Sprite & Alpha Mask Orchestrator**: Multi-layer visual composition previewing under-track and over-track geometry with transparency.

- **Live Physics & Ball Roll Simulation**:
  - Real-time interactive ball train simulation executing at authentic Zuma Deluxe physical speed.
  - Dynamic 11-color ball visualization with correct spacing, tunnel occlusion, and skull terminus deceleration.

- **Zuma Deluxe Map Manager & Direct Engine Exporter**:
  - Dual-pane level manager displaying local ZuPather Canvas Projects alongside detected Zuma Deluxe Game Maps.
  - Tri-state color-coded map classification:
    - **White**: Protected vanilla Zuma Deluxe original maps registered in official `StageProgression`. Modification, deletion, or overwriting is strictly blocked.
    - **Orange**: Unregistered / Misc maps present in `levels.xml` but unassigned in progression (rename and delete enabled).
    - **Green**: Custom ZuPather maps utilizing extended progression formats (rename and delete enabled).
  - Safe direct-to-engine exporter: automatically updates `<Graphics>` definitions, writes track `.dat` files, configures progression IDs (`zupath[n]-[diff]`), and creates automatic timestamped safety backups (`levels.xml.bak`).

- **Vector Exchange & Headless CLI Tooling**:
  - Bi-directional SVG vector import/export compatible with professional design suites (Affinity, Canva, Adobe Illustrator).
  - Integrated command-line interface for batch conversion and headless pipelines (`svg2dat`, `dat2svg`, `genxml`, `info`).

- **Automated Build Pipeline**:
  - Unified one-click master builder (`build.bat`) supporting MinGW-w64 (GCC), Clang, and MSVC toolchains.
  - Automatic Windows resource compilation embedding icons, fonts, and manifest data.
