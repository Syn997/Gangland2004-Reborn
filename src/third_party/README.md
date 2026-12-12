# Third-party code

Shipped with the source so the engine builds without downloads. `CMakeLists.txt` in this folder turns them into the targets `reborn::sdl2`, `reborn::sdl2main`, `reborn::lua50`, `reborn::stb`, `reborn::glslang`, `reborn::vulkan_headers`, `reborn::ffx_api`, `reborn::xess` and `reborn::streamline`.

| Folder | Version | License | Used for | Changes |
|---|---|---|---|---|
| `SDL2/` | 2.30.9 | zlib | window, input, audio device, OpenGL context | trimmed to what the build needs (no tests, docs, Xcode/VS projects) |
| `lua-5.0/` | 5.0 | MIT | running the original `.luac` scripts | patched to load 32-bit bytecode on 64-bit builds, see `REBORN_PATCHES.md`; `lua.c`/`luac.c`/makefile removed |
| `stb/` | stb_image 2.x, stb_vorbis 1.x, stb_truetype 1.28, stb_dxt 1.13, stb_image_write 1.19 | public domain / MIT | PNG/TGA menu artwork, OGG music and sounds, sharp text from the system's fonts, the HD texture tool | none; `stb_implementation.c` compiles them all |
| `ffx_api/` | FidelityFX SDK 1.1.4 | MIT (its `LICENSE.txt`) | FSR 3.1 (milestone S.4): the C headers of AMD's FidelityFX API; `amd_fidelityfx_vk.dll` is loaded at run time (built from the same SDK by `tools/build_fsr3.ps1`) | only `ffx_api.h`, `ffx_api_types.h`, `ffx_upscale.h`, `vk/ffx_api_vk.h` |
| `xess/` | XeSS SDK 3 (headers of commit de0fb9c) | MIT (its `LICENSE.txt`, Intel's `inc/MIT.txt`) | XeSS super resolution (milestone S.4): the C headers of Intel's API; `libxess.dll` (Intel's, binary only) is loaded at run time when the player put it next to the exe, never shipped | only `xess.h`, `xess_vk.h` |
| `streamline/` | Streamline 2.14.16 | MIT (its `LICENSE.txt`) | NVIDIA DLSS (milestone S.4): the headers of Streamline's API; `sl.interposer.dll`, `sl.common.dll`, `sl.dlss.dll` and `nvngx_dlss.dll` (NVIDIA's, binary only) are loaded at run time when the player put them next to the exe, never shipped | only the `sl*.h` that `sl_dlss.h` needs |
| `glslang/` | 16.7.0 | BSD-3-Clause, BSD-2-Clause, MIT, Apache-2.0, GPL-3.0 with the Bison exception (its `LICENSE.txt`) | the shaders as SPIR-V for the Vulkan renderer (milestone S.3) | trimmed to the library (no tests, tools or `External/`); the HLSL front end is not built |

Gangland itself used Lua 5.0. Newer Lua versions cannot load its bytecode, so this exact version is required.

Set `-DREBORN_USE_SYSTEM_SDL2=ON` to link an installed SDL2 instead of `SDL2/`.
