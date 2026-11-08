# Legal Notice, Disclaimer & License

## 1. Intellectual Property & Trademark Acknowledgment

- **Zuma** and **Zuma Deluxe** are registered trademarks and copyrights of **PopCap Games, Inc.**, originally founded in 2000 and acquired in 2011 by **Electronic Arts Inc. (EA)**.
- Specific retail builds targeted and supported for level deployment represent the distribution release provided through **GameHouse, Inc.** (a subsidiary of **RealNetworks, Inc.**) and **Valve Corporation (Steam)**.
- All trademarks, service marks, trade names, product names, graphical assets, animations, sound effects, musical compositions, and characters referenced herein remain the exclusive intellectual property of their respective copyright and trademark holders: PopCap Games, Inc., Electronic Arts Inc., and GameHouse / RealNetworks, Inc.

Neither the authors of this repository nor the *ZuPather* project are affiliated with, endorsed by, sponsored by, or associated in any manner with PopCap Games, Inc., Electronic Arts Inc., GameHouse, Inc., or RealNetworks, Inc.

---

## 2. Non-Commercial Research, Tooling & Interoperability Purpose

This repository and the ZuPather software suite are engineered strictly for **non-commercial, educational, preservation, modding tooling, and interoperability purposes**, including:

1. **Software Interoperability**: Implementing analytical curve rasterization, arc-length resampling, and delta encoding to generate valid binary curve files (`.dat`, `CURV` format) and level descriptor blocks (`levels.xml`) compatible with the 2003 PopCap engine and the extended *ZuCompleluxe* multi-curve framework.
2. **Software Preservation & Community Modding**: Providing a modern, high-precision visual design toolchain on contemporary operating systems (Windows 7, 8, 10, and 11) to preserve and extend the creative lifecycle of legacy game architectures.
3. **Clean-Room Engineering & Reverse Engineering Protections**: Developed under statutory provisions recognizing reverse engineering for interoperability, including Title 17 U.S.C. § 1201(f) (Reverse Engineering exemption under the Digital Millennium Copyright Act) and Directive 2009/24/EC of the European Parliament on the legal protection of computer programs.

---

## 3. Strict Asset Non-Distribution Policy

- **No Proprietary Game Assets Distributed**: This repository does **NOT** host, mirror, repackage, or distribute any proprietary, copyrighted game assets belonging to PopCap Games, Electronic Arts, or GameHouse. This includes, without limitation:
  - Original PopCap resource archives (`.pak` files).
  - Original level path data (`.dat` CURV coordinate files from retail stages).
  - Original background art, textures, sprites, UI elements, and font sheets.
  - Original audio tracks, music files (`.mo3`, `.ogg`, `.wav`), and sound effects.
  - Original commercial game binaries (`Zuma.exe`, `bass.dll`, `zumares.dll`) or retail installers.
- **Requirement of Legitimate Copy**: To play or test levels authored in ZuPather, users **must independently own a legally acquired, authentic copy of *Zuma Deluxe* (v1.0.0.1)** obtained through authorized retail channels (e.g., PopCap, GameHouse, EA, or Steam).

---

## 4. License for Original Contributions

The original code, resources, build scripts, and documentation authored specifically as part of the *ZuPather* project—namely:
- Win32 UI framework, dark/light theme engine, and canvas compositor (`src/zupather_ui.c`, `src/canvas_render.c`, `src/dialog_modals.c`, `src/hud_overlay.c`)
- Bézier mathematics, arc-length numerical integration, and delta quantization engine (`src/bezier_path.c`, `src/bezier_path.h`)
- Binary CURV serializer, XML parser, and map management synchronizer (`src/level_io.c`, `src/level_progression.c`)
- SVG vector parser and path importer (`src/svg_path.c`)
- Undo/redo transactional history system (`src/undo_redo.c`)
- Resource definitions, application icons, and build pipeline (`res/zupather.rc`, `build.bat`)
- Technical specifications and memory maps in `docs/`

are distributed under the terms of the **MIT License**:

```text
Copyright (c) 2026 ZuPather Project Contributors / Rizky Bayuu

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

---

## 5. Third-Party Software, Fonts & Asset Notices

### Atkinson Hyperlegible Font
- **Copyright**: Copyright (c) 2020-2021, Braille Institute of America, Inc., with Reserved Font Name "Atkinson Hyperlegible".
- **License**: [SIL Open Font License (OFL), Version 1.1](assets/fonts/OFL.txt) (http://scripts.sil.org/OFL).
- **Official Source**: [Google Fonts: Atkinson Hyperlegible](https://fonts.google.com/specimen/Atkinson+Hyperlegible) / [Braille Institute](https://brailleinstitute.org/freefont/)
- **Role in ZuPather**: Primary user interface typography utilized across menus, dialogs, buttons, and HUD indicators. Specifically chosen for high character distinction and optimal legibility in low-contrast, dark/light modding environments.

### JetBrains Mono Font
- **Copyright**: Copyright (c) 2020 JetBrains s.r.o., with Reserved Font Name "JetBrains Mono".
- **License**: [SIL Open Font License (OFL), Version 1.1](assets/fonts/OFL.txt) (http://scripts.sil.org/OFL).
- **Official Source**: [JetBrains Mono](https://www.jetbrains.com/lp/mono/)
- **Role in ZuPather**: Fixed-pitch monospace typography employed for numeric coordinate inspection, delta telemetry, curve point metrics, and command-line interfaces.

### stb_image & stb_image_write
- **Author**: Sean T. Barrett (nothings) and community contributors.
- **License**: Public Domain / MIT License (Dual-licensed).
- **Official Source**: [stb single-file public domain libraries](https://github.com/nothings/stb)
- **Role in ZuPather**: Embedded C99 image parsing for level background art, tunnel cutouts, sprites, and alpha masks.

### Google libwebp (v1.4.0)
- **Copyright**: Copyright (c) 2010, Google Inc. All rights reserved.
- **License**: [BSD 3-Clause License](https://github.com/webmproject/libwebp/blob/main/COPYING)
- **Official Source**: [Google WebM Project - libwebp](https://storage.googleapis.com/downloads.webmproject.org/releases/webp/)
- **Role in ZuPather**: High-performance software/hardware decoding and demuxing of animated WebP image streams for *ZuCompleluxe* overlays.
- **License Terms**:
  ```text
  Copyright (c) 2010, Google Inc. All rights reserved.

  Redistribution and use in source and binary forms, with or without
  modification, are permitted provided that the following conditions are
  met:

    * Redistributions of source code must retain the above copyright
      notice, this list of conditions and the following disclaimer.

    * Redistributions in binary form must reproduce the above copyright
      notice, this list of conditions and the following disclaimer in
      the documentation and/or other materials provided with the
      distribution.

    * Neither the name of Google nor the names of its contributors may
      be used to endorse or promote products derived from this software
      without specific prior written permission.

  THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
  "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
  LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
  A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
  HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
  SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
  LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
  DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
  THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
  (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
  OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
  ```

### Meta Zstandard / zstd (v1.5.6)
- **Copyright**: Copyright (c) 2016-present, Meta Platforms, Inc. and affiliates. All rights reserved.
- **License**: [BSD 3-Clause License](https://github.com/facebook/zstd/blob/dev/LICENSE)
- **Official Source**: [Zstandard (zstd)](https://github.com/facebook/zstd/releases)
- **Role in ZuPather**: Fast decompression of Affinity binary chunk streams and archive segments with zero external runtime footprint.
- **License Terms**:
  ```text
  BSD License

  For Zstandard software

  Copyright (c) 2016-present, Meta Platforms, Inc. and affiliates. All rights reserved.

  Redistribution and use in source and binary forms, with or without modification,
  are permitted provided that the following conditions are met:

   * Redistributions of source code must retain the above copyright notice, this
     list of conditions and the following disclaimer.

   * Redistributions in binary form must reproduce the above copyright notice,
     this list of conditions and the following disclaimer in the documentation
     and/or other materials provided with the distribution.

   * Neither the name Facebook, Meta, nor the names of its contributors may be used
     to endorse or promote products derived from this software without specific
     prior written permission.

  THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
  ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
  WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
  DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
  ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
  (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
  LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
  ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
  (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
  SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
  ```


### Clay (High Performance UI Layout Engine)
- **Author**: Nic Barker (`nicbarker/clay`)
- **License**: [zlib License](https://github.com/nicbarker/clay/blob/main/LICENSE.md)
- **Official Source**: [https://github.com/nicbarker/clay](https://github.com/nicbarker/clay)
- **Role in ZuPather**: Declarative, flexbox-like high-performance layout engine powering proportional modal dialogs and modern GUI component placement.
- **License Terms**:
  ```text
  zlib License

  Copyright (c) 2024 Nic Barker

  This software is provided 'as-is', without any express or implied
  warranty. In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.
  ```

### Reverse Engineering Specifications
- Documents in `docs/` contain independent technical descriptions derived from clean-room static and dynamic analysis of binary formats (`.dat`, `CURV`, `levels.xml`) conducted strictly for the purpose of software interoperability.
