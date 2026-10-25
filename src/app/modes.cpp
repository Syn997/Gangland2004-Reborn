// Gangland Reborn - game modes
#include "app/app.h"
#include "app/gamemode.h"
#include "core/log.h"
#include "game/characters.h"
#include "game/vehicles.h"
#include <algorithm>
#include <cmath>
#include <sstream>

namespace gl
{

    bool ProjectToUi(App &app, const Vec3 &p, float &x, float &y)
    {
        int w, h;
        SDL_GL_GetDrawableSize(app.Window(), &w, &h);
        Mat4 vp = app.Camera().Proj((float)w / std::max(1, h)) * app.Camera().View();
        float cx = vp.m[0] * p.x + vp.m[4] * p.y + vp.m[8] * p.z + vp.m[12];
        float cy = vp.m[1] * p.x + vp.m[5] * p.y + vp.m[9] * p.z + vp.m[13];
        float cw = vp.m[3] * p.x + vp.m[7] * p.y + vp.m[11] * p.z + vp.m[15];
        if (cw <= 0.01f)
            return false;
        float sx = (cx / cw * 0.5f + 0.5f) * w, sy = (1 - (cy / cw * 0.5f + 0.5f)) * h;
        Ui &ui = app.GetUi();
        x = (sx - ui.OffX()) / ui.Scale();
        y = (sy - ui.OffY()) / ui.Scale();
        return true;
    }

    namespace
    {

        class ViewerMode : public GameMode
        {
        };

        // Milestone 2 test: every character type in a line, cycling through its original animations,
        // plus a row of the game's vehicles.
        class GalleryMode : public GameMode
        {
        public:
            struct Entry
            {
                CharacterType *type;
                std::vector<std::string> states;
                int skin;
            };
            std::vector<Entry> entries;
            std::vector<Vehicle> cars;
            Vec3 origin;
            float time = 0, cycle = 3.5f, spacing = 2.2f;
            int perRow = 12;

            bool Start(App &app) override
            {
                const Ini &ini = app.CurrentScenario().ini;
                GetCharacters().Init();
                std::string list = ini.Get("gallery", "characters", "all");
                std::vector<std::string> ids;
                if (ToLower(list) == "all")
                    ids = GetCharacters().Ids();
                else
                {
                    std::istringstream is(list);
                    std::string t;
                    while (std::getline(is, t, ','))
                        ids.push_back(Trim(t));
                }
                sscanf(ini.Get("gallery", "position", "80,80").c_str(), "%f,%f", &origin.x, &origin.z);
                spacing = ini.GetFloat("gallery", "spacing", 2.2f);
                perRow = ini.GetInt("gallery", "perrow", 12);
                cycle = ini.GetFloat("gallery", "cycleseconds", 3.5f);
                int skin = 0;
                for (auto &id : ids)
                {
                    CharacterType *t = GetCharacters().Get(id);
                    if (!t)
                        continue;
                    Entry e{t, {}, skin++};
                    for (const char *pref : {"idle", "walk", "run", "walk2", "hands", "idle_window", "dance", "die"})
                        if (t->states.count(pref))
                            e.states.push_back(pref);
                    for (auto &kv : t->states)
                        if (std::find(e.states.begin(), e.states.end(), kv.first) == e.states.end() && e.states.size() < 10)
                            e.states.push_back(kv.first);
                    entries.push_back(e);
                }
                int rows = ((int)entries.size() + perRow - 1) / perRow;
                float carZ = origin.z + rows * spacing * 1.6f + 1.5f;
                std::string vlist = ini.Get("gallery", "vehicles", "");
                if (ToLower(vlist) == "all")
                {
                    vlist.clear();
                    for (auto &v : VehicleLibrary::Ids())
                        vlist += v + ",";
                }
                std::istringstream vs(vlist);
                std::string vid;
                float vx = 0;
                while (std::getline(vs, vid, ','))
                {
                    vid = Trim(vid);
                    if (vid.empty())
                        continue;
                    VehicleType *vt = GetVehicles().Get(vid, app.GetRenderer().Models());
                    if (!vt || !vt->gpu)
                        continue;
                    Vehicle v;
                    v.type = vt;
                    v.pos = Vec3(origin.x + vx, 0, carZ);
                    v.yaw = kPi / 2;
                    cars.push_back(v);
                    vx += vt->halfWidth * 2 + 2.2f;
                }
                LogInfo("Gallery: %zu characters, %zu vehicles", entries.size(), cars.size());
                return !entries.empty() || !cars.empty();
            }

            Vec3 SlotPos(size_t i) const
            {
                return origin + Vec3((float)(i % perRow) * spacing, 0, (float)(i / perRow) * spacing * 1.6f);
            }

            void Update(App &app, float dt) override
            {
                time += dt;
                Renderer &r = app.GetRenderer();
                r.characters.clear();
                r.dynamics.clear();
                bool night = app.Settings().hour < 6.5f || app.Settings().hour > 19.5f;
                for (size_t i = 0; i < entries.size(); ++i)
                {
                    auto &e = entries[i];
                    int si = e.states.empty() ? 0 : (int)(time / cycle) % (int)e.states.size();
                    CharacterDraw d;
                    d.type = e.type;
                    d.state = e.states.empty() ? nullptr : e.type->State(e.states[si]);
                    d.animTime = std::fmod(time, cycle);
                    d.pos = SlotPos(i);
                    d.yaw = kPi * 0.5f;
                    d.skin = e.skin;
                    r.characters.push_back(d);
                }
                for (auto &c : cars)
                {
                    c.wheelSpin += dt * 3.f; // show the wheel layers turning
                    c.steer = std::sin(time * 0.8f) * 25.f;
                    c.AppendDraws(r, night);
                }
            }

            void DrawHud(App &app) override
            {
                Ui &ui = app.GetUi();
                UiFont *f = ui.Font("impact", 17);
                for (size_t i = 0; i < entries.size(); ++i)
                {
                    float x, y;
                    if (!ProjectToUi(app, SlotPos(i) + Vec3(0, entries[i].type->height + 0.35f, 0), x, y))
                        continue;
                    int si = entries[i].states.empty() ? 0 : (int)(time / cycle) % (int)entries[i].states.size();
                    std::string label = entries[i].type->id;
                    ui.TextCentered(f, label, x, y - 18, {1, 0.85f, 0.4f, 1}, 0.8f);
                    if (!entries[i].states.empty())
                        ui.TextCentered(f, entries[i].states[si], x, y - 4, {0.85f, 0.85f, 0.85f, 0.9f}, 0.7f);
                }
            }
            std::string HelpLine() const override { return "Character gallery - every type cycles through its original animations  -  Esc menu"; }
        };

    } // namespace

    std::unique_ptr<GameMode> CreateGameMode(const std::string &type)
    {
        if (type == "gallery")
            return std::make_unique<GalleryMode>();
        return std::make_unique<ViewerMode>();
    }

} // namespace gl
