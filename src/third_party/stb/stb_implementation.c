/* =====================================================================================================
 *  third_party/stb/stb_implementation.c - the single translation unit that compiles the stb libraries
 * =====================================================================================================
 *  stb libraries are header-only; exactly one file must define the implementation. Everything else
 *  includes the headers normally (stb_vorbis.c with STB_VORBIS_HEADER_ONLY).
 *
 *    stb_image   PNG/TGA decoding for the menu artwork  (data/user_interface/...)
 *    stb_vorbis  OGG decoding for music and sounds      (data/streams/..., data/sound/...)
 * ===================================================================================================== */

#define STBI_NO_STDIO          /* all files come through the virtual file system */
#define STBI_ONLY_PNG
#define STBI_ONLY_TGA
#define STBI_ONLY_BMP          /* save game thumbnails */
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#define STB_VORBIS_NO_STDIO
#include "stb_vorbis.c"
