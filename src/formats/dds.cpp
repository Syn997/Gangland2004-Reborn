#include "formats/dds.h"
#include <algorithm>
#include <cstring>

namespace gl
{

    static uint32_t U32(const uint8_t *p)
    {
        uint32_t v;
        memcpy(&v, p, 4);
        return v;
    }

    bool DdsImage::Parse(const uint8_t *d, size_t size)
    {
        if (size < 128 || memcmp(d, "DDS ", 4) != 0)
            return false;
        height = U32(d + 12);
        width = U32(d + 16);
        uint32_t mips = std::max<uint32_t>(1, U32(d + 28));
        uint32_t pfFlags = U32(d + 80);
        const uint8_t *fourcc = d + 84;
        uint32_t bpp = U32(d + 88);
        size_t blockBytes = 16;
        if (pfFlags & 4)
        {
            if (!memcmp(fourcc, "DXT1", 4))
            {
                format = DXT1;
                blockBytes = 8;
            }
            else if (!memcmp(fourcc, "DXT3", 4))
                format = DXT3;
            else if (!memcmp(fourcc, "DXT5", 4))
                format = DXT5;
            else
                return false;
        }
        else if (bpp == 32)
        {
            format = RGBA8; // assumes BGRA masks; swizzled on upload
        }
        else
            return false;
        size_t off = 128;
        uint32_t w = width, h = height;
        for (uint32_t i = 0; i < mips; ++i)
        {
            size_t sz = format == RGBA8 ? (size_t)w * h * 4 : (size_t)((w + 3) / 4) * ((h + 3) / 4) * blockBytes;
            if (off + sz > size)
                break;
            levels.push_back({w, h, d + off, sz});
            off += sz;
            w = std::max(1u, w / 2);
            h = std::max(1u, h / 2);
        }
        return !levels.empty();
    }

    static void Color565(uint16_t c, uint8_t *o)
    {
        o[0] = uint8_t(((c >> 11) & 31) * 255 / 31);
        o[1] = uint8_t(((c >> 5) & 63) * 255 / 63);
        o[2] = uint8_t((c & 31) * 255 / 31);
    }

    static void ColorBlock(const uint8_t *b, uint8_t pal[4][4], bool dxt1)
    {
        uint16_t c0, c1;
        memcpy(&c0, b, 2);
        memcpy(&c1, b + 2, 2);
        Color565(c0, pal[0]);
        Color565(c1, pal[1]);
        pal[0][3] = pal[1][3] = 255;
        if (!dxt1 || c0 > c1)
        {
            for (int k = 0; k < 3; ++k)
            {
                pal[2][k] = uint8_t((2 * pal[0][k] + pal[1][k]) / 3);
                pal[3][k] = uint8_t((pal[0][k] + 2 * pal[1][k]) / 3);
            }
            pal[2][3] = pal[3][3] = 255;
        }
        else
        {
            for (int k = 0; k < 3; ++k)
            {
                pal[2][k] = uint8_t((pal[0][k] + pal[1][k]) / 2);
                pal[3][k] = 0;
            }
            pal[2][3] = 255;
            pal[3][3] = 0;
        }
    }

    void DecodeDxt(DdsImage::Format f, uint32_t w, uint32_t h, const uint8_t *src, uint8_t *rgba)
    {
        uint32_t bw = (w + 3) / 4, bh = (h + 3) / 4;
        for (uint32_t by = 0; by < bh; ++by)
            for (uint32_t bx = 0; bx < bw; ++bx)
            {
                const uint8_t *blk = src;
                src += (f == DdsImage::DXT1) ? 8 : 16;
                uint8_t alpha[16];
                const uint8_t *cb = blk;
                if (f == DdsImage::DXT3)
                {
                    for (int i = 0; i < 16; ++i)
                    {
                        int a = (blk[i / 2] >> ((i & 1) * 4)) & 15;
                        alpha[i] = uint8_t(a * 17);
                    }
                    cb = blk + 8;
                }
                else if (f == DdsImage::DXT5)
                {
                    uint8_t a0 = blk[0], a1 = blk[1], ap[8];
                    ap[0] = a0;
                    ap[1] = a1;
                    if (a0 > a1)
                        for (int i = 1; i < 7; ++i)
                            ap[i + 1] = uint8_t(((7 - i) * a0 + i * a1) / 7);
                    else
                    {
                        for (int i = 1; i < 5; ++i)
                            ap[i + 1] = uint8_t(((5 - i) * a0 + i * a1) / 5);
                        ap[6] = 0;
                        ap[7] = 255;
                    }
                    uint64_t bits = 0;
                    for (int i = 0; i < 6; ++i)
                        bits |= uint64_t(blk[2 + i]) << (8 * i);
                    for (int i = 0; i < 16; ++i)
                        alpha[i] = ap[(bits >> (3 * i)) & 7];
                    cb = blk + 8;
                }
                uint8_t pal[4][4];
                ColorBlock(cb, pal, f == DdsImage::DXT1);
                uint32_t idx = U32(cb + 4);
                for (int i = 0; i < 16; ++i)
                {
                    uint32_t x = bx * 4 + (i & 3), y = by * 4 + (i >> 2);
                    if (x >= w || y >= h)
                        continue;
                    uint8_t *o = rgba + (y * w + x) * 4;
                    const uint8_t *c = pal[(idx >> (2 * i)) & 3];
                    o[0] = c[0];
                    o[1] = c[1];
                    o[2] = c[2];
                    o[3] = (f == DdsImage::DXT1) ? c[3] : alpha[i];
                }
            }
    }

} // namespace gl
