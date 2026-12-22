// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/families/family_relations.h - Who fights whom: the families and their alliances
// =====================================================================================================
//  In Gangland every armed person belongs to a family; families are at war with each other unless they
//  made an alliance (the original's Lua: family.makealliance / breakalliance / checkforalliance, used from
//  chapter 5 on). Civilians belong to nobody and never fight.
//
//      A man's family   Agent::family when the scripts set it (0 = the player's), else from his team:
//                       Player / Ally = 0 (the gang and the boss's household), Enemy = 1, Civilian = none
//                       (Agent::combatFamily, when set, goes first: the boss's household at war with you)
//      Hostile(a, b)    two different families without an alliance
//
//  Before milestone 9 every rival was on one side ("Enemy"), so rival families never fought each other.
//  World::AreEnemies now asks this table. The relations are saved with the game ([Families] Alliances).
// =====================================================================================================
#pragma once

#include <set>
#include <string>
#include <utility>

namespace reborn {

struct Agent;

class FamilyRelations {
public:
    static constexpr int kNone = -1;
    /// Your NPC boss's side once you are at war with him (Agent::combatFamily): his men stay members of your family
    /// for the scripts, but fight you.
    static constexpr int kBossSide = 100;

    void Clear() { mAlliances.clear(); }
    void SetAllied(int a, int b, bool allied);
    bool Allied(int a, int b) const;
    /// Two armed families at war (a family is never hostile to itself; kNone never fights).
    bool Hostile(int a, int b) const { return a >= 0 && b >= 0 && a != b && !Allied(a, b); }

    /// The family a man fights for (kNone for civilians).
    static int CombatFamily(const Agent& agent);

    /// "1-2,3-4" and back (saved games).
    std::string Save() const;
    void Load(const std::string& text);

private:
    std::set<std::pair<int, int>> mAlliances;   // (low, high)
};

}  // namespace reborn
