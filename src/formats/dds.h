// Gangland Reborn - DDS textures (the game ships DXT3; DXT1/DXT5/RGBA also handled)
#pragma once
#include <cstdint>
#include <vector>

namespace gl
{

    struct DdsImage
    {
        enum Format
        {
            DXT1,
            DXT3,
            DXT5,
            RGBA8
        } format = DXT3;
        uint32_t width = 0, height = 0;
        struct Level
        {
            uint32_t w, h;
            const uint8_t *data;
            size_t size;
        };
        std::vector<Level> levels; // points into the source buffer

        bool Parse(const uint8_t *data, size_t size);
    };

    // Decode one mip level into RGBA8 (fallback when the GPU lacks S3TC).
    void DecodeDxt(DdsImage::Format f, uint32_t w, uint32_t h, const uint8_t *src, uint8_t *rgba);

} // namespace gl
