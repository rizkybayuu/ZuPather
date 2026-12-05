# macOS Legacy Shell (`compat/macos/`)

> **Deprecated starting v0.6**: Official macOS CI builds and notarization are no longer maintained. These Cocoa / CoreGraphics / CoreText / ImageIO translation sources (`win32_macos_*.m`) remain archived for reference and best-effort manual compilation.

## Manual Build (macOS)

From the repository root:

```bash
bash compat/macos/build_macos.command --no-pause
```

Outputs `compat/macos/build/ZuPather.app`.
