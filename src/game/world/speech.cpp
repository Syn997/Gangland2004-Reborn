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

constexpr int kDialogPool = 4, kPools = 5;   // pools 0 battle .. 4 dialog (0x4b9586: 0 <= pool < 5)
constexpr int kBattleLines = 3;              // 0x50b8a0: battle lines at a time (every other pool: 1)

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
    // a named boss is an NPCBOSS with another type's look (chapter 5's Igor: RUSSIANBOSS) and speaks its lines
    if (!speaker.visualType.empty())
        if (auto look = e.lines.find(TypeKey(speaker.visualType)); look != e.lines.end()) return &look->second;
    auto it = e.lines.find(TypeKey(speaker.type->Id()));
    return it == e.lines.end() ? nullptr : &it->second;
}

bool Speech::HasLine(const Agent& speaker, int event) {
    Event& e = Load(event);
    return e.present && LinesFor(speaker, e);
}

int Speech::Running(int pool, float now) const {
    int n = 0;
    for (const auto& [id, line] : mCurrent) n += line.pool == pool && line.until > now ? 1 : 0;
    return n;
}

bool Speech::Say(const Agent& speaker, int event, bool forPlayer, const Vec3& listener, float now) {
    Event& e = Load(event);
    if (!e.present || e.pool < 0 || e.pool >= kPools) return false;
    const std::vector<Event::Line>* lines = LinesFor(speaker, e);
    if (!lines) return false;
    // 0x4b94f0: not while the event is on his MinInterval list, then the roll, then his last line's priority (while
    // it plays: Reborn, below), then a free place in the pool (0x50b8a0: 3 battle lines, 1 of each other pool)
    const long long key = (long long)speaker.id * 1000 + event;
    if (auto last = mLast.find(key); last != mLast.end() && now - last->second < e.minInterval) {
        ++mStats.interval;
        return false;
    }
    if (!mRandom.Chance(e.probability)) {
        ++mStats.roll;
        return false;
    }
    auto current = mCurrent.find(speaker.id);
    // Reborn: only while his line still plays - the original keeps the ended line's priority for good (0x4b95bc), so
    // a man who once said a hit (1000) or medikit line (1050) never takes an order aloud again (32 - 34: 100)
    if (current != mCurrent.end() && current->second.until > now && e.priority < current->second.priority) {
        ++mStats.priority;
        return false;
    }
    if (Running(e.pool, now) >= (e.pool == 0 ? kBattleLines : 1)) {
        ++mStats.poolFull;
        return false;
    }
    const Event::Line& line = (*lines)[mRandom.Index((int)lines->size())];
    // the new line replaces his last one and stops it if it still plays (0x4b976e)
    if (current != mCurrent.end() && current->second.voice && current->second.until > now) {
        GetAudio().StopSound(current->second.voice);
        mCaptions.erase(std::remove_if(mCaptions.begin(), mCaptions.end(),
                                       [&](const Caption& c) { return c.speakerId == speaker.id; }),
                        mCaptions.end());
    }
    Current& made = mCurrent[speaker.id];
    made = {e.priority, e.pool, now + line.seconds, 0};
    mLast[key] = now;
    // when it starts (0x4b9250): PlayerOnly needs the player's speaker or listener; the line keeps its place anyway
    if (e.playerOnly && !forPlayer) {
        ++mStats.notPlayers;
        return false;
    }
    const std::string sample = "data/sound/voice/" + line.sample + ".ogg";
    if (e.pool == kDialogPool) {   // flat (2D), never culled
        GetAudio().PlaySound(sample, 1.f, 0.f, &made.voice);
        ++mStats.heard;
        ++mStats.heardByEvent[event];
        return true;   // the dialogs (the boss's greeting ...) have their own card with the text
    }
    // a 3D sound at the man, 2 m up; not started more than 20 m from where the camera looks (0x50a740)
    if (DistanceXZ(speaker.position, listener) > Audio::kCullDistance) {
        if (e.alwaysText) ShowText(speaker.id, line.text, line.seconds, now);
        ++mStats.tooFar;
        ++mStats.tooFarByEvent[event];
        return false;
    }
    GetAudio().PlaySoundAt(sample, speaker.position.x, speaker.position.y + 2.f, speaker.position.z, SoundKind::Speech,
                           1.f, true, 1.f, &made.voice);
    ++mStats.heard;
    ++mStats.heardByEvent[event];
    ShowText(speaker.id, line.text, line.seconds, now);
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
