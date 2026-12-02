# Third-Party Notices

Banix incorporates or dynamically links the following open-source projects:

1. **libsoxr** (SoX Resampler library)
   - License: GNU Lesser General Public License v2.1 or later (LGPL-2.1-or-later)
   - Integration: Dynamically linked (`soxr.dll` on Windows, `libsoxr.so` on Linux) so users can inspect or relink `libsoxr` independently under LGPL terms.
   - Upstream: https://sourceforge.net/projects/soxr/

2. **nnnoiseless** (Rust port of Xiph/Mozilla RNNoise)
   - License: BSD-3-Clause
   - Copyright (c) Joe Neeman / Xiph.Org Foundation / Mozilla
   - Integration: Built as a static FFI library in `third_party/rnnoise_ffi` (`default-features = false`).

3. **nlohmann/json**
   - License: MIT
   - Integration: Used for MessagePack wire serialization/deserialization and JSON preset persistence.

4. **GoogleTest**
   - License: BSD-3-Clause
   - Integration: Test harness only (not shipped in runtime installer binaries).

5. **Tauri / Svelte / Vite**
   - Licenses: MIT / Apache-2.0 (`tauri`), MIT (`svelte`, `vite`).
   - Integration: Desktop UI shell (`banix-ui.exe`).

6. **Microsoft SysVAD Audio Sample Architecture**
   - License: Microsoft Public License (MS-PL)
   - Integration: Kernel virtual cable driver blueprint in `driver/` (for the upcoming kernel driver edition; `v0.2.0-preview` ships without kernel drivers).
