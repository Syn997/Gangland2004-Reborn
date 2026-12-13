// SPDX-License-Identifier: GPL-3.0-or-later
// game/world/speech.cpp - see speech.h
#include "game/world/speech.h"

#include "audio/audio.h"
#include "core/ini_file.h"
#include "core/localization.h"
#include "core/strings.h"
#include "game/characters/character_library.h"
#include "game/world/world.h"

#include <algorithm>
#include <cstdio>

namespace reborn {

namespace {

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
    e.alwaysText = ini.GetInt("general", "alwaystext", 0) != 0;
    for (const IniFile::Section& s : ini.Sections()) {
        if (s.name.empty() || s.name == "general") continue;
        std::vector<Event::Line> lines;
        for (int n = 1; n <= 16; ++n) {
            const std::string sample = Trim(s.Get("sample" + std::to_string(n)));
            if (sample.empty()) continue;
            lines.push_back({sample, Trim(s.Get("text" + std::to_string(n))),
                             s.GetFloat("sample" + std::to_string(n) + "length", 1500.f) / 1000.f});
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
    // dialog lines are flat (pool 4); the others are sounds in the world (0x50b720: type 2, not started more than
    // 20 m from where the camera looks, quieter with the distance)
    const bool placed = e.pool != kDialogPool;
    if (placed && DistanceXZ(speaker.position, listener) > Audio::kCullDistance) {
        if (e.alwaysText) {
            const Event::Line& line = (*lines)[mRandom.Index((int)lines->size())];
            ShowText(speaker.id, line.text, line.seconds, now);
        }
        return false;
    }
    const Event::Line& line = (*lines)[mRandom.Index((int)lines->size())];
    const std::string sample = "data/sound/voice/" + line.sample + ".ogg";
    if (placed) GetAudio().PlaySoundAt(sample, speaker.position.x, speaker.position.y + 1.6f, speaker.position.z, SoundKind::Speech);
    else GetAudio().PlaySound(sample, 1.f);
    mLast[key] = now;
    mBusyUntil[speaker.id] = now + line.seconds;
    // the dialogs (pool 4: the boss's greeting ...) have their own card with the text
    if (placed) ShowText(speaker.id, line.text, line.seconds, now);
    return true;
}

void Speech::ShowText(int speakerId, const std::string& text, float seconds, float now) {
    mCaptions.erase(std::remove_if(mCaptions.begin(), mCaptions.end(),
                                   [&](const Caption& c) { return c.until <= now || c.speakerId == speakerId; }),
                    mCaptions.end());
    if (text.empty()) return;
    mCaptions.push_back({speakerId, Tr(text), now + std::max(seconds, 1.5f) + 0.3f});   // short cries stay readable
}

}  // namespace reborn
