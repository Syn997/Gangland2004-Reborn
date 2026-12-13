# Third-party licenses

Reborn's own code is under the GNU General Public License v3.0 or later (`LICENSE` at the repository's root,
`LICENSE.txt` next to the exe), with one additional permission under its section 7: it may be combined with the
closed NVIDIA DLSS and Intel XeSS libraries (`LICENSE-ADDITIONAL-PERMISSION.txt`, in both places). The libraries below keep their own licenses, all of which allow this.

Gangland Reborn includes the source of these libraries in `src/third_party/` (see `src/third_party/README.md`).
Their licenses are collected here. Every copy of Reborn carries them, both the source and the built program (the
release puts this folder next to `GanglandReborn.exe`).

| What | Version | Used for | License | File |
|---|---|---|---|---|
| SDL2 | 2.30.9 | window, input, audio device, OpenGL context | zlib | `SDL2.txt` |
| SDL2: hidapi (inside SDL2) | as shipped with SDL 2.30.9 | game controllers | BSD (one of its three options) | `SDL2-hidapi.txt`, `SDL2-hidapi-bsd.txt` |
| SDL2: yuv2rgb (inside SDL2) | as shipped with SDL 2.30.9 | video colour conversion | BSD-style | `SDL2-yuv2rgb.txt` |
| SDL2: libm (inside SDL2) | FreeBSD msun / Sun fdlibm | maths functions | Sun's permissive notice | `SDL2-libm.txt` |
| SDL2: Khronos headers (inside SDL2) | as shipped with SDL 2.30.9 | OpenGL, EGL and Vulkan declarations | MIT (OpenGL, GLES2) and Apache-2.0 (EGL, Vulkan) | `SDL2-khronos-mit.txt`, `SDL2-khronos-apache-2.0.txt` |
| Lua | 5.0 | running the original game's `.luac` scripts | MIT (Tecgraf, PUC-Rio) | `lua-5.0.txt` |
| stb_image, stb_vorbis, stb_truetype, stb_dxt, stb_image_write | 2.x / 1.x / 1.28 / 1.13 / 1.19 | pictures, OGG music and sounds, sharp text from the system's fonts, the HD texture tool | MIT or public domain (Unlicense), either | `stb.txt` |
| glslang | 16.7.0 | turning the GLSL shaders into SPIR-V for Vulkan | BSD-3-Clause, BSD-2-Clause, MIT, Apache-2.0 and GPL-3.0 with the Bison exception (per file, listed in its notice) | `glslang.txt` |
| AMD FidelityFX Super Resolution 1.0 | 1.0 | upscaling in the Modern look (a GLSL port in `src/render/shaders/post/fsr_*.frag`) | MIT | `fsr1.txt` |
| AMD FidelityFX SDK (FSR 3.1) | 1.1.4 | FSR 3 on Vulkan: `amd_fidelityfx_vk.dll`, built from its source (`tools/build_fsr3.ps1`), next to the exe; its API headers in `src/third_party/ffx_api/` | MIT | `fidelityfx-sdk.txt` |
| Intel XeSS SDK: API headers | 3 (headers of commit de0fb9c) | XeSS on Vulkan: the declarations Reborn calls `libxess.dll` with (the DLL is not shipped) | MIT | `xess-headers.txt` |
| NVIDIA Streamline: API headers | 2.14.16 | DLSS on Vulkan: the declarations Reborn calls Streamline with (its DLLs and `nvngx_dlss.dll` are not shipped) | MIT | `streamline-headers.txt` |

Reborn's changes to Lua 5.0 are listed in `src/third_party/lua-5.0/REBORN_PATCHES.md`. SDL2 was trimmed (no tests,
docs or IDE projects) and is otherwise unchanged.

**Not part of Reborn, not shipped:**

* **Intel XeSS** (`libxess.dll`) and **NVIDIA DLSS** (`nvngx_dlss.dll`, Streamline's `sl.*.dll`): closed libraries
  of the GPU makers. Reborn uses them when the player puts them next to `GanglandReborn.exe`, and never ships them.

* **Real-ESRGAN** (`realesrgan-ncnn-vulkan`, BSD-3-Clause, by Xintao Wang). `UpscaleTextures.bat` downloads it from
  its official GitHub release onto the player's PC when the player asks for HD textures. Reborn only starts it.
* **System fonts.** Sharp text reads the TrueType fonts that Windows already has (`C:\Windows\Fonts\impact.ttf` ...)
  at run time. No font file is copied or shipped.
* **Gangland's own files** (archives, executable, scripts, models, textures, maps, sounds, texts). Reborn loads them
  from the player's own installation. They are not part of Reborn and are not covered here.

Ideas taken from papers, without their code: ground-truth ambient occlusion (Jimenez et al. 2016), GGX lighting.
