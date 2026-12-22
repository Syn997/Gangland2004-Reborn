// SPDX-License-Identifier: GPL-3.0-or-later
// game/families/family_relations.cpp - see family_relations.h
#include "game/families/family_relations.h"

#include "core/strings.h"
#include "game/world/world.h"

#include <cstdlib>

namespace reborn {

void FamilyRelations::SetAllied(int a, int b, bool allied) {
    if (a == b || a < 0 || b < 0) return;
    const std::pair<int, int> key(std::min(a, b), std::max(a, b));
    if (allied) mAlliances.insert(key);
    else mAlliances.erase(key);
}

bool FamilyRelations::Allied(int a, int b) const {
    return mAlliances.count({std::min(a, b), std::max(a, b)}) != 0;
}

int FamilyRelations::CombatFamily(const Agent& agent) {
    if (agent.combatFamily >= 0) return agent.combatFamily;
    switch (agent.team) {
    case Team::Civilian: return kNone;
    case Team::Player:
    case Team::Ally: return agent.family >= 0 ? agent.family : 0;
    case Team::Enemy: return agent.family > 0 ? agent.family : 1;   // a rival is never the player's family
    }
    return kNone;
}

std::string FamilyRelations::Save() const {
    std::string out;
    for (const auto& [a, b] : mAlliances) out += (out.empty() ? "" : ",") + std::to_string(a) + "-" + std::to_string(b);
    return out;
}

void FamilyRelations::Load(const std::string& text) {
    mAlliances.clear();
    for (const std::string& pair : SplitList(text)) {
        const size_t dash = pair.find('-');
        if (dash == std::string::npos) continue;
        SetAllied(std::atoi(pair.c_str()), std::atoi(pair.c_str() + dash + 1), true);
    }
}

}  // namespace reborn
