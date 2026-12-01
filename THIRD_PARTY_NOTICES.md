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

*Compliance note (LGPL v2.1+):*
- `NoxUI::Core` does **not** link FFmpeg and remains 100% MIT.
- The optional `NoxUI::VideoFFmpeg` backend uses FFmpeg built **without** `--enable-gpl` and **without** `--enable-nonfree` (pure LGPL v2.1+).
- When shipping a closed-source/commercial application with `NoxUI::VideoFFmpeg`, you **must**:
  1. Link FFmpeg **dynamically** (ship `avcodec-*.dll`, `avformat-*.dll`, `avutil-*.dll`, `swscale-*.dll` as shared libraries next to your executable rather than statically linking them).
  2. Include the LGPL v2.1 license text and credit FFmpeg in your application's notices/credits.
  3. Provide access to the exact FFmpeg source code version shipped (e.g., via https://ffmpeg.org/download.html if unmodified).
- Note on patented codecs: Decoding H.264/HEVC in software may carry patent considerations for large commercial distributions; royalty-free formats (AV1 via `dav1d`, VP9/WebM) carry no codec patent fees.

### dav1d (AV1 decoder used by FFmpeg) — BSD-2-Clause License
Copyright © 2018-2026, VideoLAN and dav1d authors.  
https://code.videolan.org/videolan/dav1d

### NoxRHI (`NoxUI::NoxRHI`) — MIT License
See `vendors/NoxRHI/LICENSE` and `NoxRHI/THIRD_PARTY_NOTICES.md` for graphics backend dependencies (Slang, D3D12MemoryAllocator, VMA-Hpp, NRD/NRI, Streamline).

---

## Bundled Fonts (`assets/fonts/`)

### Open Sans, Cinzel, Silkscreen — SIL Open Font License 1.1 (OFL-1.1)
Full license text is included in [assets/fonts/OFL.txt](assets/fonts/OFL.txt).  
*Compliance note:* Fonts may be freely bundled and distributed with commercial or open-source software, provided the OFL copyright/license notice is preserved and the fonts are not sold by themselves.
