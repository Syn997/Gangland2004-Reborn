# Third-party code

Shipped with the source so the engine builds without downloads. `CMakeLists.txt` in this folder turns them into the targets `reborn::sdl2`, `reborn::sdl2main`, `reborn::lua50` and `reborn::stb`.

| Folder | Version | License | Used for | Changes |
|---|---|---|---|---|
| `SDL2/` | 2.30.9 | zlib | window, input, audio device, OpenGL context | trimmed to what the build needs (no tests, docs, Xcode/VS projects) |
| `lua-5.0/` | 5.0 | MIT | running the original `.luac` scripts | patched to load 32-bit bytecode on 64-bit builds, see `REBORN_PATCHES.md`; `lua.c`/`luac.c`/makefile removed |
| `stb/` | stb_image 2.x, stb_vorbis 1.x, stb_truetype 1.28, stb_dxt 1.13, stb_image_write 1.19 | public domain / MIT | PNG/TGA menu artwork, OGG music and sounds, sharp text from the system's fonts, the HD texture tool | none; `stb_implementation.c` compiles them all |

Gangland itself used Lua 5.0. Newer Lua versions cannot load its bytecode, so this exact version is required.

Set `-DREBORN_USE_SYSTEM_SDL2=ON` to link an installed SDL2 instead of `SDL2/`.
