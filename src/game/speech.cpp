// game/speech.cpp - see speech.h
#include "game/speech.h"

#include "audio/audio.h"
#include "core/ini_file.h"
#include "core/strings.h"
#include "game/character_library.h"
#include "game/world.h"

#include <algorithm>
#include <cstdio>

namespace reborn {

namespace {

constexpr float kHearingDistance = 45.f;   // metres: beyond this a man is not heard (Reborn)
constexpr int kDialogPool = 4;

std::string TypeKey(std::string id) {
    id = ToUpper(id);
    id.erase(std::remove(id.begin(), id.end(), '_'), id.end());
    return id;
}

}  // namespace

Speech::Event& Speech::Load(int event) {
    Event& e = mEvents[event];
    if (e.loaded) return e;
    e.loaded = true;
    char path[48];
    std::snprintf(path, sizeof path, "data/text/speech/%02d.ini", event);
    IniFile ini;
    if (!ini.Load(path)) return e;
    e.present = true;
    e.priority = ini.GetInt("general", "priority", 10);
    e.pool = ini.GetInt("general", "pool", 0);
    e.playerOnly = ini.GetInt("general", "playeronly", 1) != 0;
    e.probability = ini.GetFloat("general", "probability", 1.f);
    e.minInterval = ini.GetFloat("general", "mininterval", 0.f);
    for (const IniFile::Section& s : ini.Sections()) {
        if (s.name.empty() || s.name == "general") continue;
        std::vector<Event::Line> lines;
        for (int n = 1; n <= 16; ++n) {
            const std::string sample = Trim(s.Get("sample" + std::to_string(n)));
            if (sample.empty()) continue;
            lines.push_back({sample, s.GetFloat("sample" + std::to_string(n) + "length", 1500.f) / 1000.f});
        }
        if (!lines.empty()) e.lines[TypeKey(s.name)] = std::move(lines);
    }
    return e;
}

const std::vector<Speech::Event::Line>* Speech::LinesFor(const Agent& speaker, Event& e) {
    if (!speaker.type) return nullptr;
    auto it = e.lines.find(TypeKey(speaker.type->Id()));
    return it == e.lines.end() ? nullptr : &it->second;
}

bool Speech::HasLine(const Agent& speaker, int event) {
    Event& e = Load(event);
    return e.present && LinesFor(speaker, e);
}

bool Speech::Say(const Agent& speaker, int event, bool forPlayer, const Vec3& listener, float now) {
    Event& e = Load(event);
    if (!e.present || (e.playerOnly && !forPlayer)) return false;
    const std::vector<Event::Line>* lines = LinesFor(speaker, e);
    if (!lines) return false;
    const long long key = (long long)speaker.id * 1000 + event;
    if (auto last = mLast.find(key); last != mLast.end() && now - last->second < e.minInterval) return false;
    if (auto busy = mBusyUntil.find(speaker.id); busy != mBusyUntil.end() && now < busy->second) return false;
    if (!mRandom.Chance(e.probability)) return false;
    // dialog lines are flat (pool 4); the others fade with the distance to where the camera looks
    float volume = 1.f;
    if (e.pool != kDialogPool) {
        const float distance = DistanceXZ(speaker.position, listener);
        if (distance > kHearingDistance) return false;
        volume = 1.f - distance / kHearingDistance;
    }
    const Event::Line& line = (*lines)[mRandom.Index((int)lines->size())];
    GetAudio().PlaySound("data/sound/voice/" + line.sample + ".ogg", volume);
    mLast[key] = now;
    mBusyUntil[speaker.id] = now + line.seconds;
    return true;
}

}  // namespace reborn
