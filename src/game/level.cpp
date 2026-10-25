#include "game/level.h"
#include "core/log.h"
#include "core/vfs.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>

namespace gl
{

    std::vector<std::string> ListLevels()
    {
        std::vector<std::string> out;
        std::set<std::string> seen;
        for (const char *list : {"data/maps/singleplayer.ini", "data/maps/multiplayer.ini"})
        {
            Ini ini;
            if (!ini.Load(list))
                continue;
            for (auto &s : ini.Sections())
            {
                std::string p = Vfs::Normalize(Ini::Get(s, "mapfile"));
                if (!p.empty() && GetVfs().Exists(p) && seen.insert(p).second)
                    out.push_back(p);
            }
        }
        for (auto &f : GetVfs().List("custom/"))
        {
            if (f.size() > 8 && f.compare(f.size() - 8, 8, "/map.ini") == 0 && seen.insert(f).second)
                out.push_back(f);
        }
        return out;
    }

    Vec3 Level::DaylightAt(float hour) const
    {
        if (mDaylight.empty())
            return {1, 1, 1};
        hour = std::fmod(std::fmod(hour, 24.f) + 24.f, 24.f);
        const DaylightKey *a = &mDaylight.back();
        const DaylightKey *b = &mDaylight.front();
        for (size_t i = 0; i + 1 < mDaylight.size(); ++i)
            if (hour >= mDaylight[i].hour && hour < mDaylight[i + 1].hour)
            {
                a = &mDaylight[i];
                b = &mDaylight[i + 1];
                break;
            }
        float span = b->hour - a->hour;
        if (span <= 0)
            span += 24.f;
        float t = hour - a->hour;
        if (t < 0)
            t += 24.f;
        t = std::clamp(t / span, 0.f, 1.f);
        return a->color * (1 - t) + b->color * t;
    }

    bool Level::Load(const std::string &levelIni)
    {
        mPath = Vfs::Normalize(levelIni);
        if (!mIni.Load(mPath))
        {
            LogError("level ini not found: %s", mPath.c_str());
            return false;
        }
        mName = mIni.Get("lobby", "area") + " - " + mIni.Get("lobby", "name");
        std::string tilemap = mIni.Get("maps", "tilemap");
        std::vector<uint8_t> buf;
        if (!GetVfs().Read(tilemap, buf))
        {
            LogError("tile map not found: %s", tilemap.c_str());
            return false;
        }
        std::string err;
        if (!mMap.Parse(buf.data(), buf.size(), &err))
        {
            LogError("tile map %s: %s", tilemap.c_str(), err.c_str());
            return false;
        }
        LogInfo("Level '%s': %s, %dx%d tiles", mName.c_str(), tilemap.c_str(), mMap.width, mMap.height);

        mCatalog.Load(mIni.Get("tileobjects", "groundarea"), mIni.Get("tileobjects", "streetaccessoriesarea"));
        mStartHour = mIni.GetFloat("environment", "starthour", 12.f);
        mCameraBorder = mIni.GetFloat("misc", "cameraborder", mIni.GetFloat("misc", "cameraBorderSize", 15.f));
        mDayMusic = mIni.Get("sound", "daymusic");
        mNightMusic = mIni.Get("sound", "nightmusic");

        // Day light colour curve
        Ini day;
        std::string dayPath = mIni.Get("environment", "daylightvalues", "data/text/tileengine/daylight.ini");
        if (day.Load(dayPath) || day.Load("data/text/tileengine/daylight.ini"))
        {
            if (auto *s = day.Find("daylight1"))
            {
                for (auto &kv : s->values)
                {
                    auto c = SplitWS(kv.second);
                    if (c.size() < 3)
                        continue;
                    mDaylight.push_back({(float)std::atof(kv.first.c_str()),
                                         Vec3((float)std::atof(c[0].c_str()), (float)std::atof(c[1].c_str()), (float)std::atof(c[2].c_str())) * (1.f / 255.f)});
                }
                std::sort(mDaylight.begin(), mDaylight.end(), [](auto &a, auto &b)
                          { return a.hour < b.hour; });
            }
        }

        for (auto &t : mMap.tiles)
        {
            if (t.cls == 0)
                BuildStreetTile(t);
            else if (t.ownerX < 0 && t.buildingId >= 0)
                BuildBuilding(t);
        }
        LogInfo("Level built: %zu render instances", mInstances.size());
        return true;
    }

    static void ApplyType(LevelInstance &inst, const TileObjectDef &d)
    {
        if (d.type == "alpha" || d.type == "dropshadow" || d.type == "water")
            inst.blend = LevelInstance::Alpha;
        else if (d.type == "additive")
        {
            inst.blend = LevelInstance::Additive;
            inst.nightOnly = true;
        }
    }

    void Level::BuildStreetTile(const FmpTile &t)
    {
        for (auto &o : t.objects)
        {
            if (o.id < 0)
                continue;
            const TileObjectDef *d = mCatalog.Object(o.id);
            if (!d || d->model.empty())
                continue;
            LevelInstance inst;
            inst.model = d->model;
            inst.kind = (o.id / 1000 == 5 || o.id / 1000 == 6 || o.id / 1000 == 4) ? LevelInstance::Ground : LevelInstance::Accessory;
            inst.world = Mat4::Translate({t.x + o.dx, t.height, t.z + o.dz}) * Mat4::RotateY(o.rot);
            ApplyType(inst, *d);
            mInstances.push_back(std::move(inst));
        }
    }

    void Level::BuildBuilding(const FmpTile &a)
    {
        const TileObjectDef *b = mCatalog.Building(a.buildingId);
        if (!b || b->model.empty())
        {
            LogWarn("unknown building id %d at %d,%d", a.buildingId, a.tx, a.ty);
            return;
        }
        // footprint = every building tile that points at this anchor
        int minx = a.tx, maxx = a.tx, miny = a.ty, maxy = a.ty;
        for (auto &t : mMap.tiles)
        {
            if (t.cls != 1 || t.ownerX != a.tx || t.ownerY != a.ty)
                continue;
            minx = std::min(minx, t.tx);
            maxx = std::max(maxx, t.tx);
            miny = std::min(miny, t.ty);
            maxy = std::max(maxy, t.ty);
        }
        Vec3 centre((minx + maxx + 1) * 2.5f, a.height, (miny + maxy + 1) * 2.5f);
        float yaw = a.rotation * (kPi / 2.f);
        LevelInstance inst;
        inst.model = b->model;
        inst.kind = LevelInstance::Building;
        inst.wallVariant = a.top[6] >= 0 ? a.top[6] : a.top[0];
        inst.world = Mat4::Translate(centre) * Mat4::RotateY(yaw);
        mInstances.push_back(inst);

        for (auto &att : a.attachments)
        {
            if (att.id < 0)
                continue;
            const TileObjectDef *d = mCatalog.Object(att.id);
            if (!d || d->model.empty())
                continue;
            LevelInstance ai;
            ai.model = d->model;
            ai.kind = LevelInstance::Accessory;
            std::copy(att.matrix, att.matrix + 16, ai.world.m);
            ApplyType(ai, *d);
            mInstances.push_back(std::move(ai));
        }
        int sx = (a.rotation & 1) ? (maxy - miny + 1) : (maxx - minx + 1);
        int sy = (a.rotation & 1) ? (maxx - minx + 1) : (maxy - miny + 1);
        BuildTops(a, *b, centre, yaw, sx, sy);
    }

    // Upper floors + roof, following the original TopGenerator rules (see docs/formats.md, "TopGenerator"):
    //  * footprint = building ShopSize (w x h tiles), shape = ShopShape (0 standard, 1 right corner, 2 left corner)
    //  * tile fields: top[0] wall style, top[1] floors (max 5), top[2] roof, top[3] windows
    //  * every floor adds one wall segment per side; the back side uses the "<n>nowindow" variant
    //  * the roof "<a>x<b>[left|right]corner" sits at floors * HeightOfWall, rotated 90 deg when w > h
    void Level::BuildTops(const FmpTile &a, const TileObjectDef &b, const Vec3 &centre, float yaw, int, int)
    {
        int wallId = a.top[0], floors = a.top[1], roofId = a.top[2], windowsId = a.top[3];
        if (wallId < 0 && roofId < 0)
        { // editor left the defaults
            roofId = b.defaultRoofId;
            floors = 0;
            if (roofId < 0 && b.defaultWallId >= 0)
            {
                wallId = b.defaultWallId;
                floors = 3;
            }
        }
        const TileObjectDef *wall = wallId >= 0 ? mCatalog.TopWall(wallId) : nullptr;
        if (wall)
        {
            if (roofId < 0)
                roofId = wall->roofId;
            if (windowsId < 0)
                windowsId = wall->windowsId;
        }
        if (floors > 5)
            floors = 5;
        if (floors < 0)
            floors = 0;
        int w = std::max(1, b.shopSizeX), h = std::max(1, b.shopSizeY), shape = b.shopShape;
        float wallH = wall ? wall->wallHeight : 3.f;
        Mat4 base = Mat4::Translate(centre) * Mat4::RotateY(yaw) * Mat4::Translate({0, a.topOffset > 0 ? a.topOffset : b.topOffset, 0});

        struct Side
        {
            float x, z, rot;
            std::string layer;
            int len;
            bool windows;
        };
        std::vector<Side> sides;
        auto num = [](int n)
        { return std::to_string(std::max(1, std::min(n, 4))); };
        if (shape == 1 || shape == 2)
        {
            float sg = shape == 2 ? -1.f : 1.f;
            sides.push_back({sg * 2.5f, -h * 2.5f, 0, num(w - 1), w - 1, true});
            sides.push_back({-w * sg * 2.5f, 2.5f, sg * kPi / 2, num(h - 1), h - 1, true});
            sides.push_back({w * sg * 2.5f, 0, -sg * kPi / 2, num(h), h, true});
            sides.push_back({0, h * 2.5f, kPi, num(w) + "nowindow", w, false});
            if (shape == 2)
                sides.push_back({(w - 2) * 2.5f, (2 - h) * 2.5f, -kPi / 2, "corner", 0, false});
            else
                sides.push_back({(2 - w) * 2.5f, (2 - h) * 2.5f, 0, "corner", 0, false});
        }
        else
        {
            sides.push_back({0, -h * 2.5f, 0, num(w), w, true});
            sides.push_back({0, h * 2.5f, kPi, num(w) + "nowindow", w, false});
            sides.push_back({w * 2.5f, 0, -kPi / 2, num(h), h, true});
            sides.push_back({-w * 2.5f, 0, kPi / 2, num(h), h, true});
        }
        // Matrices compose like the original (translate, then rotate in the translated frame).
        const TileObjectDef *win = windowsId >= 0 ? mCatalog.Windows(windowsId) : nullptr;
        if (wall && !wall->model.empty())
        {
            for (int f = 0; f < floors; ++f)
            {
                for (auto &sd : sides)
                {
                    Mat4 m = base * Mat4::Translate({sd.x, f * wallH, sd.z}) * Mat4::RotateY(sd.rot);
                    LevelInstance wi;
                    wi.model = wall->model;
                    wi.kind = LevelInstance::BuildingTop;
                    wi.layers = {sd.layer};
                    wi.world = m;
                    mInstances.push_back(wi);
                    if (!win || win->model.empty() || !sd.windows)
                        continue;
                    for (int night = 0; night < 2; ++night)
                        for (int k = 0; k < sd.len; ++k)
                        {
                            LevelInstance dr;
                            dr.model = win->model;
                            dr.kind = LevelInstance::BuildingTop;
                            dr.layers = {std::to_string(1 + ((k + f + a.tx) % 4)) + (night ? "n" : "d")};
                            dr.nightOnly = night;
                            dr.dayOnly = !night;
                            float off = (k - (sd.len - 1) * 0.5f) * 5.f;
                            dr.world = m * Mat4::Translate({off, 0, 0}) * Mat4::RotateY(kPi);
                            mInstances.push_back(dr);
                        }
                }
            }
        }
        if (const TileObjectDef *roof = roofId >= 0 ? mCatalog.Roof(roofId) : nullptr)
        {
            if (!roof->model.empty())
            {
                bool swapped = h < w;
                std::string suffix;
                float rot = 0;
                if (shape == 1)
                {
                    suffix = swapped ? "leftcorner" : "rightcorner";
                    rot = swapped ? kPi / 2 : 0;
                }
                else if (shape == 2)
                {
                    suffix = swapped ? "rightcorner" : "leftcorner";
                    rot = swapped ? -kPi / 2 : 0;
                }
                else if (swapped)
                    rot = kPi / 2;
                char nm[48];
                snprintf(nm, sizeof(nm), "%dx%d%s", std::min(w, h), std::max(w, h), suffix.c_str());
                LevelInstance r;
                r.model = roof->model;
                r.kind = LevelInstance::BuildingTop;
                r.layers = {nm};
                Mat4 m = base * Mat4::Translate({0, floors * wallH, 0});
                if (roof->mirror || roof->specialBack)
                    m = m * Mat4::RotateY(kPi);
                r.world = m * Mat4::RotateY(rot);
                mInstances.push_back(r);
            }
        }
    }

} // namespace gl
