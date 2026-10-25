#include "game/vehicles.h"
#include "core/ini.h"
#include "core/log.h"
#include "core/vfs.h"
#include "formats/mmo.h"
#include <cmath>

namespace gl
{

    VehicleLibrary &GetVehicles()
    {
        static VehicleLibrary v;
        return v;
    }

    std::vector<std::string> VehicleLibrary::Ids()
    {
        return {"chrysler", "towncar", "yellowcab", "policecruiser", "mini", "viper", "truck_01", "humvee"};
    }

    static Vec3 LayerCentre(const MmoModel &m, const std::string &layer, float *radius)
    {
        const MmoLayer *L = m.FindLayer(layer);
        if (!L || L->verts.empty())
            return {};
        float mn[3] = {1e9f, 1e9f, 1e9f}, mx[3] = {-1e9f, -1e9f, -1e9f};
        for (auto &v : L->verts)
            for (int k = 0; k < 3; ++k)
            {
                mn[k] = std::fmin(mn[k], v.pos[k]);
                mx[k] = std::fmax(mx[k], v.pos[k]);
            }
        if (radius)
            *radius = (mx[1] - mn[1]) * 0.5f;
        return {(mn[0] + mx[0]) * 0.5f, (mn[1] + mx[1]) * 0.5f, (mn[2] + mx[2]) * 0.5f};
    }

    VehicleType *VehicleLibrary::Get(const std::string &id, ModelCache &models)
    {
        auto it = mTypes.find(id);
        if (it != mTypes.end())
            return it->second.get();
        auto t = std::make_unique<VehicleType>();
        t->id = id;
        Ini ini;
        if (ini.Load("data/text/vehicleproperties/" + id + ".ini"))
        {
            t->model = ini.Get("visual", "objectfile");
            t->maxSpeed = ini.GetFloat("engine", "maxenginespeed", 9);
            t->minSpeed = ini.GetFloat("engine", "minenginespeed", -4.5f);
            t->accel = ini.GetFloat("engine", "engineacceleration", 7);
            t->slowDown = ini.GetFloat("engine", "engineslowdown", 3.5f);
            t->maxSteer = ini.GetFloat("steering", "maxsteerangle", 60);
            t->turnSpeed = ini.GetFloat("steering", "turnspeed", 50);
        }
        if (t->model.empty())
            t->model = "data/models/vehicles/" + id + ".mmo";
        t->gpu = models.Get(t->model);
        std::vector<uint8_t> buf;
        MmoModel m;
        if (GetVfs().Read(t->model, buf) && m.Parse(buf.data(), buf.size()))
        {
            t->frontLeftPivot = LayerCentre(m, "frontwheelleft", &t->wheelRadius);
            t->frontRightPivot = LayerCentre(m, "frontwheelright", nullptr);
            t->rearPivot = LayerCentre(m, "rearwheels", nullptr);
            t->halfLength = std::fmax(std::fabs(m.bmin[0]), std::fabs(m.bmax[0]));
            if (const MmoLayer *c = m.FindLayer("collisioncar"))
            {
                float mn = 1e9f, mx = -1e9f;
                for (auto &v : c->verts)
                {
                    mn = std::fmin(mn, v.pos[2]);
                    mx = std::fmax(mx, v.pos[2]);
                }
                t->halfWidth = (mx - mn) * 0.5f;
            }
        }
        if (!t->gpu)
        {
            LogWarn("vehicle %s has no model", id.c_str());
        }
        VehicleType *r = t.get();
        mTypes[id] = std::move(t);
        return r;
    }

    void Vehicle::Integrate(float dt)
    {
        if (!type)
            return;
        // simple bicycle model: yaw rate from steering angle and speed
        float wheelBase = std::fmax(1.f, type->frontLeftPivot.x - type->rearPivot.x);
        float steerRad = steer * kPi / 180.f;
        yaw += speed * std::tan(steerRad) / wheelBase * dt;
        pos += Forward() * (speed * dt);
        wheelSpin -= speed / std::fmax(0.1f, type->wheelRadius) * dt;
    }

    void Vehicle::AppendDraws(Renderer &r, bool night) const
    {
        if (!type || !type->gpu)
            return;
        const GpuModel *g = type->gpu;
        Mat4 body = Mat4::Translate(pos) * Mat4::RotateY(yaw);
        DynamicDraw d;
        d.model = g;
        d.world = body;
        d.tint = tint;
        if (auto *L = g->Layer(night ? "night" : "day"))
            d.layers.push_back(L);
        else if (auto *L2 = g->Layer("day"))
            d.layers.push_back(L2);
        r.dynamics.push_back(d);
        auto wheel = [&](const char *layer, const Vec3 &pivot, float steerDeg)
        {
            const GpuLayer *L = g->Layer(layer);
            if (!L)
                return;
            // rotate around the axle (Z axis) through the wheel centre, plus steering around Y
            Mat4 spin = Mat4::Identity();
            float c = std::cos(wheelSpin), s = std::sin(wheelSpin);
            spin.m[0] = c;
            spin.m[1] = s;
            spin.m[4] = -s;
            spin.m[5] = c;
            DynamicDraw w;
            w.model = g;
            w.layers = {L};
            w.world = body * Mat4::Translate(pivot) * Mat4::RotateY(steerDeg * kPi / 180.f) * spin * Mat4::Translate(pivot * -1.f);
            r.dynamics.push_back(w);
        };
        wheel("frontwheelleft", type->frontLeftPivot, steer);
        wheel("frontwheelright", type->frontRightPivot, steer);
        wheel("rearwheels", type->rearPivot, 0);
        if (night || lightsOn)
        {
            if (auto *L = g->Layer("light"))
            {
                DynamicDraw l;
                l.model = g;
                l.layers = {L};
                l.world = body;
                l.blend = 2;
                r.dynamics.push_back(l);
            }
            if (auto *L = g->Layer("lightcar"))
            {
                DynamicDraw l;
                l.model = g;
                l.layers = {L};
                l.world = body;
                l.blend = 2;
                l.emissive = 1;
                r.dynamics.push_back(l);
            }
        }
    }

} // namespace gl
