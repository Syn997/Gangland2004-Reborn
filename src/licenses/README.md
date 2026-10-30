# Third-party licenses

Gangland Reborn ships the source of these libraries in `src/third_party/` (see `src/third_party/README.md`).
Their licenses are collected here; every copy of Reborn, as source or as a built program, carries them.

| Library | Version | Used for | License | File |
|---|---|---|---|---|
| SDL2 | 2.30.9 | window, input, audio device, OpenGL context | zlib | `SDL2.txt` |
| SDL2: hidapi (inside SDL2) | as shipped with SDL 2.30.9 | game controllers | BSD (chosen of its three options) | `SDL2-hidapi.txt`, `SDL2-hidapi-bsd.txt` |
| SDL2: yuv2rgb (inside SDL2) | as shipped with SDL 2.30.9 | video colour conversion | BSD-style | `SDL2-yuv2rgb.txt` |
| Lua | 5.0 | running the original game's `.luac` scripts | MIT (Tecgraf, PUC-Rio) | `lua-5.0.txt` |
| stb_image, stb_vorbis | 2.x / 1.x | PNG/TGA pictures, OGG music and sounds | MIT or public domain (Unlicense), either | `stb.txt` |

Reborn's changes to Lua 5.0 are listed in `src/third_party/lua-5.0/REBORN_PATCHES.md`.
Gangland's own files (archives, executable, scripts, models, textures, maps, sounds, texts) are not part of
Reborn and not covered here: Reborn loads them from the player's own installation.
