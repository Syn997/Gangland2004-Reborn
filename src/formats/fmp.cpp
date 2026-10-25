#include "formats/fmp.h"
#include <cstring>

namespace gl
{

    namespace
    {
        struct Reader
        {
            const uint8_t *p;
            const uint8_t *end;
            bool ok = true;
            bool Need(size_t n)
            {
                if ((size_t)(end - p) < n)
                    ok = false;
                return ok;
            }
            int32_t I32()
            {
                if (!Need(4))
                    return 0;
                int32_t v;
                memcpy(&v, p, 4);
                p += 4;
                return v;
            }
            uint16_t U16()
            {
                if (!Need(2))
                    return 0;
                uint16_t v;
                memcpy(&v, p, 2);
                p += 2;
                return v;
            }
            float F32()
            {
                if (!Need(4))
                    return 0;
                float v;
                memcpy(&v, p, 4);
                p += 4;
                return v;
            }
            std::string Blob()
            {
                int32_t n = I32();
                if (n < 0 || !Need((size_t)n))
                {
                    ok = false;
                    return {};
                }
                std::string s((const char *)p, (size_t)n);
                p += n;
                return s;
            }
        };
    }

    bool FmpMap::Parse(const uint8_t *data, size_t size, std::string *err)
    {
        Reader r{data, data + size};
        if (r.Blob() != "FWMP")
        {
            if (err)
                *err = "not an FWMP tile map";
            return false;
        }
        iniPath = r.Blob();
        height = r.I32(); // rows (z)
        width = r.I32();  // columns (x)
        if (!r.ok || width <= 0 || height <= 0 || width > 1024 || height > 1024)
        {
            if (err)
                *err = "bad map size";
            return false;
        }
        size_t n = (size_t)width * height;
        tiles.resize(n);
        for (auto &t : tiles)
            t.cls = r.I32();

        for (auto &t : tiles)
        {
            // common part
            t.tx = r.I32();
            t.ty = r.I32();
            t.rotation = r.I32();
            t.x = r.F32();
            t.z = r.F32();
            t.height = r.F32();
            t.ownerX = r.I32();
            t.ownerY = r.I32();
            int32_t nh = r.I32();
            if (nh < 0 || nh > 4096)
            {
                r.ok = false;
                break;
            }
            t.helpers.resize((size_t)nh);
            for (auto &h : t.helpers)
            {
                h.a = r.I32();
                h.b = r.I32();
                h.c = r.I32();
            }
            t.extra = r.I32();
            // the game recomputes the tile centre from its grid position
            t.x = t.tx * 5.f + 2.5f;
            t.z = t.ty * 5.f + 2.5f;

            if (t.cls == 1)
            {
                for (auto &v : t.bparams)
                    v = r.I32();
                t.topOffset = r.F32();
                t.buildingId = r.I32();
                for (auto &v : t.top)
                    v = r.I32();
                int32_t na = r.I32();
                if (na < 0 || na > 64)
                {
                    r.ok = false;
                    break;
                }
                t.attachments.resize((size_t)na);
                for (auto &a : t.attachments)
                {
                    a.id = r.I32();
                    for (float &f : a.params)
                        f = r.F32();
                    for (float &f : a.matrix)
                        f = r.F32();
                }
                for (auto &v : t.tail)
                    v = r.U16();
            }
            else
            {
                int32_t no = r.I32();
                if (no < 0 || no > 64)
                {
                    r.ok = false;
                    break;
                }
                t.objects.resize((size_t)no);
                for (auto &o : t.objects)
                {
                    o.id = r.I32();
                    o.dx = r.F32();
                    o.dz = r.F32();
                    o.rot = r.F32();
                }
            }
            if (!r.ok)
                break;
        }
        if (!r.ok)
        {
            if (err)
                *err = "truncated tile map";
            return false;
        }
        helperData.assign(r.p, r.end);
        return true;
    }

} // namespace gl
