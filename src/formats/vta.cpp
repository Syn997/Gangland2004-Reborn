#include "formats/vta.h"
#include <cstring>

namespace gl
{

    bool VtaAnim::Parse(const uint8_t *d, size_t size)
    {
        if (size < 4)
            return false;
        memcpy(&scale, d, 4);
        size_t p = 4;
        while (p + 12 <= size)
        {
            VtaFrame f;
            uint32_t n;
            memcpy(&f.number, d + p, 4);
            memcpy(&f.time, d + p + 4, 4);
            memcpy(&n, d + p + 8, 4);
            p += 12;
            if (n > 100000 || p + (size_t)n * 6 > size)
                return false;
            f.pos.resize((size_t)n * 3);
            for (size_t i = 0; i < (size_t)n * 3; ++i)
            {
                int16_t v;
                memcpy(&v, d + p + i * 2, 2);
                f.pos[i] = v * scale;
            }
            p += (size_t)n * 6;
            frames.push_back(std::move(f));
        }
        return !frames.empty();
    }

    bool CloneMap::Parse(const uint8_t *d, size_t size)
    {
        if (size < 4)
            return false;
        uint32_t n;
        memcpy(&n, d, 4);
        if (4 + (size_t)n > size)
            return false;
        counts.assign(d + 4, d + 4 + n);
        return true;
    }

} // namespace gl
