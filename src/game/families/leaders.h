// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/families/leaders.h - Who leads a family's men and how many men they can lead (milestone 9.3)
// =====================================================================================================
//  The original (gangland.exe, Family object):
//      capo          Family+0x168   the leader in the field (the player's hero), role 2
//      caposottos    Family+0x170   five slots, role 4; the leader bar shows the first three (0x4524c0)
//      soldiers      Family+0x184   role 5: everybody who joined (family.addsoldier, hired men)
//      members       Family+0xD0    the men the leaders command (family.addmember) - limited, see below
//      super units   Family+0xCC    assassins, snipers ... (character types 0x16-0x23), at most 8 (0x4f6840)
//
//  Who can lead (vfunc +0x90 true): the heroes MARIO, ANGELO, SONNY, ROMANO and the heirs FAMILYHENCHMAN
//  ("Enforcer"), LAWYER, SEDUCTRESS (grown-up children), NPCBOSS. Reborn's HERO stands in for Mario.
//  A soldier who can lead takes a free caposotto slot by himself (0x4ccba0 / 0x4f6020); a caposotto becomes
//  capo when the family has none (a dead capo stays capo - the family has lost by then).
//
//  How many men a leader commands (vfunc +0xbc):
//      heroes   2 + leadership level (0x4a6500): the level counts the thresholds his experience has passed,
//               each hero his own six, read from gangland.exe at run time (tables at 0x68a750 ...)
//      heirs    as capo 12 without a boss, 4 under a boss (ALL), 6 otherwise (0x4bcc10); as caposotto 2
//  A family may add a member while it has fewer than its leaders can command (FUN_004f7610 / 0x4f6960):
//  recruiting (0x4978f0) and family.addmember check it, family.addsoldier does not.
//
//  Experience (Agent::xp, Character+0xB8, vfunc +0x60): damage dealt (0x4aa180, at most what the victim had
//  left) and hiring a man (0x4978f0: the recruiter gets the recruit's hit points). The levels it gives besides
//  leadership (accuracy, armour) come with milestone 9.8.
// =====================================================================================================
#pragma once

#include "game/families/family.h"

#include <array>
#include <string>
#include <vector>

namespace reborn {

class CharacterType;
class World;
struct Agent;

namespace leaders {

inline constexpr int kCaposottos = 5;        // Family+0x170 .. +0x180
inline constexpr int kShownCaposottos = 3;   // the leader bar's three child panels (0x44ff60)
inline constexpr int kMaxSuperUnits = 8;     // FUN_004f6840: list size < 8

enum class Kind { None, Hero, Heir };

/// What kind of leader this character type is (None: he cannot lead).
Kind KindOf(const CharacterType* type);
inline bool CanLead(const CharacterType* type) { return KindOf(type) != Kind::None; }
/// Assassin, bomber, sniper ... (character types 0x16-0x23, FUN_0050c770).
bool IsSuperUnit(const CharacterType* type);
bool IsSuperUnit(const std::string& typeId);
/// A hero's leadership level 0-6 from his experience (other characters: 0).
int LeadershipLevel(const Agent& agent);
/// A hero's threshold `index` (0-5) of experience table `track` (0 combat, 1 leadership, 2 business); -1 for others.
int HeroThreshold(const CharacterType* type, int track, int index);
/// How many thresholds of `track` the hero's experience has passed (0-6; others: 0).
int HeroLevel(const Agent& agent, int track);
/// The experience a hero needs for this leadership level (0 for level 0, -1 if he cannot reach it).
int LeadershipXp(const CharacterType* type, int level);
/// How many men this leader commands; `asCapo`: he is the family's capo (heirs lead more then).
int MenLedBy(const Agent& leader, bool asCapo, BossMode mode);

/// A family's leaders against its men.
struct Count {
    int capacity = 0;     // men the capo and the caposottos can command
    int men = 0;          // members who are neither leaders nor super units
    int superUnits = 0;
    bool CanAddMan() const { return men < capacity; }
    bool CanAddSuperUnit() const { return superUnits < kMaxSuperUnits; }
};

/// Keeps the family's caposotto slots: leaders who died or left free their slot, soldiers in `group` (in their
/// order) who can lead fill free slots; `capo` is the family's capo (0: the first caposotto becomes capo and
/// the new capo's id is returned, else `capo`).
int Update(Family& family, const World& world, int capo, const std::vector<int>& group);
/// Counts the family's leaders and the men of `group` they command.
Count Tally(const Family& family, const World& world, int capo, const std::vector<int>& group);
/// True if the agent is the capo or one of the caposottos.
bool IsLeader(const Family& family, int capo, int agentId);

/// world.setherocontrollableunits: gives the capo the experience that makes him command `men` (at least 2).
void SetCapoMen(Agent& capo, int men);

}  // namespace leaders
}  // namespace reborn
