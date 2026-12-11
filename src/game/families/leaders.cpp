// SPDX-License-Identifier: GPL-3.0-or-later
// game/families/leaders.cpp - see leaders.h
#include "game/families/leaders.h"

#include "core/log.h"
#include "core/original_text.h"
#include "core/strings.h"
#include "game/characters/character_library.h"
#include "game/world/world.h"

#include <algorithm>
#include <cstring>

namespace reborn::leaders {

namespace {

// The heroes' experience tables in gangland.exe: (track, threshold) pairs that each hero's constructor adds in
// order (0x4a7270 MARIO, 0x4a5a20 ANGELO, 0x4a77e0 ROMANO, 0x4a7af0 SONNY); track 0 combat (+0x2a0, vfunc
// +0x5c), 1 leadership (+0x2b8, vfunc +0xc8), 2 business (+0x2d0, vfunc +0xc4).
struct HeroTable {
    const char* type;
    uint32_t pairs;   // address of the first pair
    int count;        // number of pairs
    std::array<std::array<int, 6>, 3> tracks{};
    bool loaded = false;
};
HeroTable kHeroes[] = {
    {"MARIO", 0x68a80c, 18},
    {"ANGELO", 0x68a750, 18},
    {"ROMANO", 0x68a8ec, 18},
    {"SONNY", 0x68a97c, 18},
};

void LoadTable(HeroTable& h) {
    if (h.loaded) return;
    h.loaded = true;
    const std::vector<int32_t> pairs = OriginalInts(h.pairs, 2 * h.count);
    std::array<size_t, 3> n{};
    for (size_t i = 0; i + 1 < pairs.size(); i += 2) {
        const int track = pairs[i];
        if (track >= 0 && track < 3 && n[(size_t)track] < 6) h.tracks[(size_t)track][n[(size_t)track]++] = pairs[i + 1];
    }
    for (size_t t = 0; t < 3; ++t)
        if (n[t] < 6) {   // no gangland.exe: the hero never passes a threshold
            LogWarn("leaders: %s's experience table %zu not found in gangland.exe", h.type, t);
            h.tracks[t].fill(1 << 30);
        }
}

// the heirs (vtables 0x670ee0 FAMILYHENCHMAN, 0x671074 LAWYER, 0x671390 SEDUCTRESS, 0x671204 NPCBOSS)
constexpr const char* kHeirs[] = {"FAMILYHENCHMAN", "LAWYER", "SEDUCTRESS", "NPCBOSS"};
// character types 0x16-0x23 (FUN_0050c770)
constexpr const char* kSuperUnits[] = {"ASSASSIN",   "BOMBER", "SNIPER",     "THIEF",      "INFILTRATOR",
                                       "STOREMANAGER", "SUPERBOUNCER", "BODYGUARD", "BLACKWIDOW", "BAZOOKAUNIT",
                                       "NINJA",      "SUPERNINJA", "BUSINESSMAN", "FAKECOP"};

std::string Upper(const CharacterType* type) { return type ? ToUpper(type->Id()) : std::string(); }

const HeroTable* HeroOf(const CharacterType* type) {
    std::string id = Upper(type);
    if (id == "HERO" || id == "HERO_1" || id == "HERO_2") id = "MARIO";   // Reborn's stand-in for the hero
    for (HeroTable& h : kHeroes)
        if (id == h.type) {
            LoadTable(h);
            return &h;
        }
    return nullptr;
}

bool Active(const Agent* a) { return a && a->alive && !a->removed; }

}  // namespace

Kind KindOf(const CharacterType* type) {
    if (HeroOf(type)) return Kind::Hero;
    const std::string id = Upper(type);
    for (const char* heir : kHeirs)
        if (id == heir) return Kind::Heir;
    return Kind::None;
}

bool IsSuperUnit(const std::string& typeId) {
    const std::string id = ToUpper(typeId);
    return std::any_of(std::begin(kSuperUnits), std::end(kSuperUnits), [&](const char* s) { return id == s; });
}

bool IsSuperUnit(const CharacterType* type) { return type && IsSuperUnit(type->Id()); }

int LeadershipLevel(const Agent& agent) {
    const HeroTable* hero = HeroOf(agent.type);
    if (!hero) return 0;
    int level = 0;
    while (level < 6 && agent.xp >= hero->tracks[1][(size_t)level]) ++level;
    return level;
}

int HeroThreshold(const CharacterType* type, int track, int index) {
    const HeroTable* hero = HeroOf(type);
    if (!hero || track < 0 || track > 2 || index < 0 || index > 5) return -1;
    return hero->tracks[(size_t)track][(size_t)index];
}

int HeroLevel(const Agent& agent, int track) {
    const HeroTable* hero = HeroOf(agent.type);
    if (!hero || track < 0 || track > 2) return 0;
    int level = 0;
    while (level < 6 && agent.xp >= hero->tracks[(size_t)track][(size_t)level]) ++level;
    return level;
}

int LeadershipXp(const CharacterType* type, int level) {
    const HeroTable* hero = HeroOf(type);
    if (!hero || level < 0 || level > 6) return -1;
    return level == 0 ? 0 : hero->tracks[1][(size_t)level - 1];
}

int MenLedBy(const Agent& leader, bool asCapo, BossMode mode) {
    switch (KindOf(leader.type)) {
    case Kind::Hero: return 2 + LeadershipLevel(leader);   // 0x4a6500: level 0 -> 2 ... 6 -> 8
    case Kind::Heir: break;
    case Kind::None:
        // Reborn: a capo of any other type (scenarios, mods) leads like an heir
        if (!asCapo) return 0;
        break;
    }
    if (!asCapo) return 2;
    return mode == BossMode::NoBoss ? 12 : mode == BossMode::All ? 4 : 6;
}

bool IsLeader(const Family& family, int capo, int agentId) {
    if (agentId == 0) return false;
    if (agentId == capo) return true;
    return std::find(family.caposottos.begin(), family.caposottos.end(), agentId) != family.caposottos.end();
}

int Update(Family& family, const World& world, int capo, const std::vector<int>& group) {
    // leaders who died or were taken out free their slot (FUN_004f2e60)
    for (int& id : family.caposottos) {
        const Agent* a = id ? world.FindAgent(id) : nullptr;
        if (!Active(a) || id == capo || std::find(group.begin(), group.end(), id) == group.end()) id = 0;
    }
    // no capo: a caposotto takes over (0x4f6020, role 4)
    if (capo == 0)
        for (int& id : family.caposottos)
            if (id) {
                capo = id;
                id = 0;
                LogInfo("leaders: family %d: caposotto %d is the capo now", family.id, capo);
                break;
            }
    // soldiers who can lead fill the free slots (0x4ccba0 / 0x4f6020, role 5)
    for (int id : group) {
        if (IsLeader(family, capo, id)) continue;
        const Agent* a = world.FindAgent(id);
        if (!Active(a) || !CanLead(a->type)) continue;
        auto slot = std::find(family.caposottos.begin(), family.caposottos.end(), 0);
        if (slot == family.caposottos.end()) break;
        *slot = id;
        LogInfo("leaders: family %d: %s (%s) leads men as caposotto", family.id, a->name.c_str(), a->type->Id().c_str());
    }
    return capo;
}

Count Tally(const Family& family, const World& world, int capo, const std::vector<int>& group) {
    Count count;
    // FUN_004f7610: the capo and the caposottos who are still standing
    if (const Agent* c = capo ? world.FindAgent(capo) : nullptr; Active(c))
        count.capacity += MenLedBy(*c, true, family.bossMode);
    for (int id : family.caposottos)
        if (const Agent* a = id ? world.FindAgent(id) : nullptr; Active(a))
            count.capacity += MenLedBy(*a, false, family.bossMode);
    for (int id : group) {
        if (IsLeader(family, capo, id)) continue;
        const Agent* a = world.FindAgent(id);
        if (!Active(a)) continue;
        if (IsSuperUnit(a->type)) ++count.superUnits;
        else ++count.men;
    }
    return count;
}

void SetCapoMen(Agent& capo, int men) {
    // 0x58cb00 searches the experience in steps of 1000, halving; the result is the threshold itself
    const int level = std::clamp(std::max(men, 2) - 2, 0, 6);
    if (KindOf(capo.type) != Kind::Hero || LeadershipLevel(capo) == level) return;
    if (level == 0) capo.xp = std::min(capo.xp, LeadershipXp(capo.type, 1) - 1);
    else capo.xp = LeadershipXp(capo.type, level);
}

}  // namespace reborn::leaders
