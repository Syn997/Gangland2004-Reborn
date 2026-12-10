/* =====================================================================================================
 *  third_party/stb/stb_implementation.c - the single translation unit that compiles the stb libraries
 * =====================================================================================================
 *  stb libraries are header-only; exactly one file must define the implementation. Everything else
 *  includes the headers normally (stb_vorbis.c with STB_VORBIS_HEADER_ONLY).
 *
 *    stb_image   PNG/TGA decoding for the menu artwork  (data/user_interface/...)
 *    stb_vorbis  OGG decoding for music and sounds      (data/streams/..., data/sound/...)
 *    stb_dxt / stb_image_write  the HD texture tool (DXT1 / DXT5 blocks, PNG for the upscaler; milestone M.1)
 *    stb_truetype  sharp text: the system's TrueType font of a face the game ships as a bitmap (ui/ui.cpp)
 * ===================================================================================================== */

#define STBI_NO_STDIO          /* all files come through the virtual file system */
#define STBI_ONLY_PNG
#define STBI_ONLY_TGA
#define STBI_ONLY_BMP          /* save game thumbnails */
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#define STB_VORBIS_NO_STDIO
#include "stb_vorbis.c"

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

#define STB_DXT_IMPLEMENTATION
#include "stb_dxt.h"

#define STBI_WRITE_NO_STDIO
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
