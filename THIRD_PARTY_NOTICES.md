# Third-Party Notices — NoxUI

NoxUI itself is licensed under the **MIT License** (see [LICENSE](LICENSE)).  
This file lists the third-party libraries and assets used by NoxUI and its optional backends/tools, along with their licenses and redistribution requirements.

---

## Core Dependencies (`NoxUI::Core`)

### FreeType — FreeType License (FTL)
> Portions of this software are copyright © 2026 The FreeType Project (https://www.freetype.org). All rights reserved.

*Compliance note:* When distributing binaries built with FreeType under the FTL, include the credit line above in your documentation or credits screen.

- **zlib** — zlib License — Copyright (C) 1995-2026 Jean-loup Gailly and Mark Adler.
- **libpng** — PNG Reference Library License v2 — Copyright (c) 1995-2026 The PNG Reference Library Authors.
- **Brotli** — MIT License — Copyright (c) 2009, 2010, 2013-2016 by the Brotli Authors.
- **bzip2** — bzip2 License (BSD-style) — Copyright (C) 1996-2019 Julian R Seward.

### msdf-atlas-gen & msdfgen — MIT License
Copyright (c) 2020-2026 Viktor Chlumsky.  
https://github.com/Chlumsky/msdf-atlas-gen

### ThorVG — MIT License
Copyright (c) 2020-2026 ThorVG Project.  
https://github.com/thorvg/thorvg

### GLM (OpenGL Mathematics) — MIT License / The Happy Bunny License
Copyright (c) 2005-2026 G-Truc Creation.  
https://github.com/g-truc/glm

### yaml-cpp — MIT License
Copyright (c) 2008-2015 Jesse Beder.  
https://github.com/jbeder/yaml-cpp

---

## Optional Backends, Examples & Tools

### SDL3 (`NoxUI::SDL3`) — zlib License
Copyright (C) 1997-2026 Sam Lantinga <slouken@libsdl.org>.  
https://libsdl.org

### stb (`stb_image`, `stb_image_write`) — MIT License / Public Domain
Copyright (c) 2017 Sean Barrett.  
https://github.com/nothings/stb

### FFmpeg (`NoxUI::VideoFFmpeg`, optional backend) — LGPL v2.1 or later
Copyright (c) 2000-2026 the FFmpeg developers.  
https://ffmpeg.org

Full license text is included in [LICENSES/LGPL-2.1.txt](LICENSES/LGPL-2.1.txt).

*Compliance note (LGPL v2.1+):*
- `NoxUI::Core` does **not** link FFmpeg and remains 100% MIT.
- The optional `NoxUI::VideoFFmpeg` backend uses FFmpeg built **without** `--enable-gpl` and **without** `--enable-nonfree` (pure LGPL v2.1+).
- When shipping a closed-source/commercial application with `NoxUI::VideoFFmpeg`, you **must**:
  1. Link FFmpeg **dynamically** (ship `avcodec-*.dll`, `avformat-*.dll`, `avutil-*.dll`, `swscale-*.dll` as shared libraries next to your executable rather than statically linking them).
  2. Include `LICENSES/LGPL-2.1.txt` and this notice alongside your distribution.
  3. Provide access to the exact FFmpeg source code version shipped (e.g., via https://ffmpeg.org/download.html if unmodified).
- Note on patented codecs: Decoding H.264/HEVC in software may carry patent considerations for large commercial distributions; royalty-free formats (AV1 via `dav1d`, VP9/WebM) carry no codec patent fees.

### dav1d (AV1 decoder used by FFmpeg) — BSD-2-Clause License
Copyright © 2018-2026, VideoLAN and dav1d authors. All rights reserved.  
https://code.videolan.org/videolan/dav1d

### NoxRHI (`NoxUI::NoxRHI`) — MIT License
See `vendors/NoxRHI/LICENSE` and `NoxRHI/THIRD_PARTY_NOTICES.md` for graphics backend dependencies (Slang, D3D12MemoryAllocator, VMA-Hpp, NRD/NRI, Streamline).

---

## Bundled Fonts (`assets/fonts/`)

### Open Sans, Cinzel, Silkscreen — SIL Open Font License 1.1 (OFL-1.1)
- Copyright 2020 The Open Sans Project Authors (https://github.com/googlefonts/opensans)
- Copyright 2012 The Cinzel Project Authors (https://github.com/NDISCOVER/Cinzel), with Reserved Font Name Cinzel
- Copyright 2021 The Silkscreen Project Authors (https://github.com/googlefonts/silkscreen)

Full license text is included in [assets/fonts/OFL.txt](assets/fonts/OFL.txt).  
*Compliance note:* Fonts may be freely bundled and distributed with commercial or open-source software, provided the OFL copyright/license notice is preserved and the fonts are not sold by themselves.

---

## Standard License Texts

### MIT License (applies to msdf-atlas-gen, msdfgen, ThorVG, GLM, yaml-cpp, Brotli, stb)
Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

### BSD-2-Clause License (applies to dav1d)
Redistribution and use in source and binary forms, with or without modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the following disclaimer in the documentation and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, TORT OR OTHERWISE, ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

### zlib License (applies to SDL3, zlib)
This software is provided 'as-is', without any express or implied warranty. In no event will the authors be held liable for any damages arising from the use of this software. Permission is granted to anyone to use this software for any purpose, including commercial applications, and to alter it and redistribute it freely, subject to the following restrictions:

1. The origin of this software must not be misrepresented; you must not claim that you wrote the original software. If you use this software in a product, an acknowledgment in the product documentation would be appreciated but is not required.
2. Altered source versions must be plainly marked as such, and must not be misrepresented as being the original software.
3. This notice may not be removed or altered from any source distribution.
