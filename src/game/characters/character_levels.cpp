// SPDX-License-Identifier: GPL-3.0-or-later
// game/characters/character_levels.cpp - see character_levels.h
#include "game/characters/character_levels.h"

#include "core/original_text.h"
#include "game/characters/character_library.h"
#include "game/families/leaders.h"
#include "game/world/world.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace reborn::levels {

namespace {

/// Everybody's thresholds: the three numbers 0x4b0070 returns for level 0, 1 and 2, read from the player's
/// gangland.exe (the immediates of its three "mov eax" at 0x4b0094 / 0x4b008c / 0x4b0084).
const std::array<int, 3>& CommonThresholds() {
    static const std::array<int, 3> table = [] {
        std::array<int, 3> t{};
        const uint32_t at[3] = {0x4b0095, 0x4b008d, 0x4b0085};
        for (int i = 0; i < 3; ++i) {
            const std::vector<int32_t> v = OriginalInts(at[i], 1);
            t[(size_t)i] = v.empty() ? (1 << 30) : v[0];   // no gangland.exe: nobody levels up
        }
        return t;
    }();
    return table;
}

bool Hero(const CharacterType* type) { return leaders::KindOf(type) == leaders::Kind::Hero; }

}  // namespace

int LevelCount(const CharacterType* type) { return Hero(type) ? 6 : 3; }

int Threshold(const CharacterType* type, int level) {
    if (level < 0 || level >= LevelCount(type)) return 0;
    if (Hero(type)) return std::max(0, leaders::HeroThreshold(type, 0, level));
    return CommonThresholds()[(size_t)level];
}

void AddXp(Agent& agent, float amount, bool inFamily, const LevelUp& onLevelUp) {
    const bool hero = Hero(agent.type);
    const int leadershipBefore = hero ? leaders::HeroLevel(agent, 1) : 0;
    const int businessBefore = hero ? leaders::HeroLevel(agent, 2) : 0;
    agent.xp += (int)std::lround(amount);
    if (agent.xp < 0) agent.xp = 0;
    if (agent.maxXp > 0 && agent.xp > agent.maxXp) agent.xp = agent.maxXp;   // the capo's limit comes first
    if (!inFamily) return;
    // 0x4c9d60: at most one level per gain; at the last level the experience stops at its threshold
    const int last = LevelCount(agent.type) - 1;
    const int threshold = Threshold(agent.type, agent.level);
    if (threshold > 0 && agent.xp >= threshold && agent.level <= last) {
        if (agent.level == last) {
            agent.xp = threshold;
        } else {
            ++agent.level;
            if (onLevelUp) onLevelUp(agent, "combat", agent.level + 1);
        }
    }
    if (!hero || !onLevelUp) return;
    if (const int b = leaders::HeroLevel(agent, 2); b > businessBefore) onLevelUp(agent, "business", b);
    if (const int l = leaders::HeroLevel(agent, 1); l > leadershipBefore) onLevelUp(agent, "leadership", l);
}

void Progress(const Agent& agent, int& done, int& needed) {
    const int from = agent.level > 0 ? Threshold(agent.type, agent.level - 1) : 0;
    const int to = Threshold(agent.type, agent.level);
    needed = std::max(0, to - from);
    done = std::clamp(agent.xp - from, 0, needed);
    if (agent.level >= LevelCount(agent.type) - 1 && agent.xp >= to) done = needed = 0;   // at the top
}

namespace {
// Reborn (the user's request, campaign review): your own leaders - the boss and the capos - are stronger than the
// original's: they aim better, hit harder and run half as long again (the rivals' leaders keep the original's values)
bool PlayerLeader(const Agent& agent) { return agent.team == Team::Player && leaders::CanLead(agent.type); }
constexpr float kPlayerLeaderAim = 0.65f;      // x the aim error (about one level better)
constexpr float kPlayerLeaderDamage = 1.3f;    // x the damage of his hits
}  // namespace

float Accuracy(const Agent& agent) {
    const CharacterStats& s = agent.type->Stats();
    return s.accuracyLevels[(size_t)std::clamp(agent.level, 0, 5)] * (PlayerLeader(agent) ? kPlayerLeaderAim : 1.f);
}

float DamageFactor(const Agent& agent) { return PlayerLeader(agent) ? kPlayerLeaderDamage : 1.f; }

float Armor(const Agent& agent) {
    const CharacterStats& s = agent.type->Stats();
    return s.armorLevels[(size_t)std::clamp(agent.level, 0, 5)];
}

int Stealth(const Agent& agent) {
    return agent.type->Stats().stealth[(size_t)std::clamp(agent.level, 0, 5)];
}

int RevealStealth(const Agent& agent) {
    return agent.type->Stats().revealStealth[(size_t)std::clamp(agent.level, 0, 5)];
}

int Loyalty(const Agent& agent) {
    const CharacterStats& s = agent.type->Stats();
    return s.loyaltyLevels[(size_t)std::clamp(agent.level, 0, 5)];
}

// 0x4ac8e0: stamina -= ms x StaminaDecreaseN x 0.00001 (+= ... StaminaIncreaseN) - per second x 0.01
// Reborn (the user's requests): your hired men and your leaders have half as much breath again as the original's,
// so running costs them only 2/3 of it; resting fills them up as fast as before
float StaminaDecrease(const Agent& agent) {
    constexpr float kPlayerCost = 2.f / 3.f;
    const bool yours = agent.team == Team::Player;
    return agent.type->Stats().staminaDecrease[(size_t)std::clamp(agent.level, 0, 5)] * 0.01f * (yours ? kPlayerCost : 1.f);
}

float StaminaIncrease(const Agent& agent) {
    return agent.type->Stats().staminaIncrease[(size_t)std::clamp(agent.level, 0, 5)] * 0.01f;
}

}  // namespace reborn::levels
