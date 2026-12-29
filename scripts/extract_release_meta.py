#!/usr/bin/env python3
"""Extract uniform ZuPather release title & release notes from CHANGELOG.md."""

import argparse
import os
import re
import sys

RELEASE_SUBTITLES = {
    "0.7.2": "OS X 10.9 Mavericks Minimum Target & Cocoa Compatibility Alignment",
    "0.7": "macOS Native Support Restored (10.9-26), Cocoa Parity Fixes & 3-OS Desktop CI",
    "0.6.1.2": "CCW Skull Rotation Engine Parity (Zuma Deluxe, ZuCompleluxe & Zuma's Revenge)",
    "0.6.1.1": "Portable GLIBC 2.35 Linux AppImage, Automated GLIBC CI Gate & Uniform Release Packaging",
    "0.6.1": "3D Rolling Balls, Uncapped Streaming WebP Export, Conflict-Free Shortcuts & Complete Views Settings",
    "0.6": "ExtraSkin Variants, Native Linux AppImage, WinXP TLS 1.2 & ZR Path Difficulty",
    "0.5.3": "Async WebP Engine, SSE2 Direct Blitter & BallSpeed Decade Control",
    "0.5.2": "Automated 320x240 Map Thumbnails & Reserved Engine ID Protection",
}


def synthesize_subtitle_from_bullets(section_lines):
    """Build a concise subtitle from top-level H3 bullet headlines in CHANGELOG.md."""
    headlines = []
    bullet_re = re.compile(r"^-\s+\*\*(.+?)\*\*:")
    for line in section_lines:
        m = bullet_re.match(line.strip())
        if not m:
            continue
        raw = m.group(1).strip()
        # Drop trailing parenthetical file/shortcut annotations: "Title (`...`)"
        cleaned = re.sub(r"\s*\([^)]*\)\s*$", "", raw).strip()
        # Strip inline backticks for clean release title text
        cleaned = cleaned.replace("`", "").strip()
        if cleaned and cleaned not in headlines:
            headlines.append(cleaned)
        if len(headlines) >= 3:
            break
    if not headlines:
        return "Cross-Platform Release"
    if len(headlines) == 1:
        return headlines[0]
    if len(headlines) == 2:
        return f"{headlines[0]} & {headlines[1]}"
    return f"{headlines[0]}, {headlines[1]} & {headlines[2]}"


def parse_changelog_section(changelog_path: str, tag: str):
    ver = tag.lstrip("vV").strip()
    subtitle = RELEASE_SUBTITLES.get(ver)

    if not os.path.isfile(changelog_path):
        final_sub = subtitle or "Cross-Platform Release"
        return f"ZuPather {tag} - {final_sub}", f"## Overview\n\nZuPather {tag} release.\n"

    with open(changelog_path, "r", encoding="utf-8") as f:
        lines = f.read().splitlines()

    hdr_re = re.compile(r"^##\s+\[" + re.escape(ver) + r"\]")
    start_idx = None
    for idx, line in enumerate(lines):
        if hdr_re.match(line.strip()):
            start_idx = idx + 1
            break

    if start_idx is None:
        final_sub = subtitle or "Cross-Platform Release"
        return f"ZuPather {tag} - {final_sub}", f"## Overview\n\nZuPather {tag} release.\n"

    end_idx = len(lines)
    for idx in range(start_idx, len(lines)):
        if re.match(r"^##\s+\[", lines[idx].strip()):
            end_idx = idx
            break

    body_lines = list(lines[start_idx:end_idx])
    while body_lines and not body_lines[0].strip():
        body_lines.pop(0)
    while body_lines and not body_lines[-1].strip():
        body_lines.pop()

    if not subtitle:
        subtitle = synthesize_subtitle_from_bullets(body_lines)

    title = f"ZuPather {tag} - {subtitle}"
    body = (
        f"## Overview\n\n"
        f"**{title}** (`{tag}`): {subtitle}.\n\n"
        f"## Detailed Changes\n\n"
        + ("\n".join(body_lines) if body_lines else f"- Cross-platform release `{tag}`.")
        + "\n\n## Verification & Compatibility\n\n"
        + "- **Windows x86 (WinXP SP3+ / Vista / 7 / 10 / 11)**: Verified static MinGW-w64 PE32 build (`os=5.1 sub=5.1`) importing Windows system DLLs only (`0` external runtime DLL leaks), plus MSVC x64 validation.\n"
        + "- **Linux x86_64 (`ZuPather.AppImage`)**: Packaged as standalone AppImage (GTK3 / Cairo / PangoCairo / GdkPixbuf / libwebp / zstd, GLIBC <= 2.35) with SHA-256 verification and GPG/Sigstore support.\n"
        + "- **macOS (`ZuPather.app`, Intel `x86_64` 10.9+ & Apple Silicon `arm64` 11.0+)**: Native Cocoa / CoreGraphics / CoreText / ImageIO app bundle with static/bundled `libwebp` + `libzstd`, `codesign --verify --deep --strict`, and zero Homebrew runtime refs.\n"
        + "- **Engine Compatibility**: Tested for **Zuma Deluxe** (`v1.0.0.1` / `v1.1.0.0`), **ZuCompleluxe** (`zumawebploader.dll`, `zumawebpplayer.dll`, `zumaextraskin.dll`, `zumacolorblind.dll`, `zumablends.dll`), and **Zuma's Revenge** (`CURV v3-v15` `.dat` / `.txt`).\n\n"
        + "---\nDocumentation: [README.md](README.md) | [CHANGELOG.md](CHANGELOG.md) | [LICENSE.md](LICENSE.md) | [SECURITY.md](SECURITY.md)\n"
    )
    return title, body


def main() -> int:
    parser = argparse.ArgumentParser(description="Extract uniform ZuPather release metadata.")
    parser.add_argument("tag", help="Release tag, e.g. v0.6 or v0.6.1")
    parser.add_argument("--changelog", default="CHANGELOG.md")
    parser.add_argument("--title-out", default=None)
    parser.add_argument("--body-out", default=None)
    args = parser.parse_args()

    title, body = parse_changelog_section(args.changelog, args.tag)
    if args.title_out:
        os.makedirs(os.path.dirname(os.path.abspath(args.title_out)), exist_ok=True)
        with open(args.title_out, "w", encoding="utf-8") as f:
            f.write(title + "\n")
    if args.body_out:
        os.makedirs(os.path.dirname(os.path.abspath(args.body_out)), exist_ok=True)
        with open(args.body_out, "w", encoding="utf-8") as f:
            f.write(body)
    print(title)
    return 0


if __name__ == "__main__":
    sys.exit(main())
