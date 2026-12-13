// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/characters/character_levels.h - Experience and levels (milestone 9.8)
// =====================================================================================================
//  The original (gangland.exe, Character::AddXp = vfunc +0x60, 0x4c9d60):
//      experience   Character+0xB8, from damage dealt (0x4aa180), men hired (0x4978f0), charactercmd.addcombatxp;
//                   the capo stops at his start + the map's MaxCapoXP
//      level        Character+0xA0, 0-based. Only a family's men level up: when the experience reaches the
//                   level's threshold (vfunc +0x5c) the level goes up; at the last level the experience stops at
//                   its threshold. Everybody has 3 levels (thresholds in 0x4b0070), the heroes 6 (their combat
//                   table, see game/families/leaders.h). Your men: a level gained / the hero: his new combat level, and
//                   his leadership and business levels are announced too, with data/sound/fx/reward.wav.
//      per level    characterproperties [Levels] AccuracyN / ArmorN / LoyaltyN / StealthN / RevealStealthN /
//                   StaminaIncreaseN / StaminaDecreaseN (N = level + 1; read by 0x4b4de0 into the type table
//                   0x6aa030, 0x41 values per type).
//                   Armor: percent of a hit's damage that hurts (0x4aa910). Accuracy: the size of the aim error -
//                   lower is better (0x4aaf60 multiplies it with the weapon's and the distance, 0x4ab520).
//                   Loyalty: how hard a man is to turn (0x4c0480: chance = power / (loyalty + power)).
//  The HUD shows the level as stars and the way to the next one as a yellow bar (0x4524c0).
// =====================================================================================================
#pragma once

#include <functional>
#include <string>

namespace reborn {

class CharacterType;
struct Agent;

namespace levels {

/// Number of levels of this character type: 3, heroes 6.
int LevelCount(const CharacterType* type);
/// Experience that ends level `level` (0-based); 0 when there is none.
int Threshold(const CharacterType* type, int level);
/// What a level-up is: which agent, which kind ("combat", "leadership", "business") and the new level (1-based).
using LevelUp = std::function<void(Agent& agent, const char* kind, int level)>;
/// Adds experience (the original's AddXp). `inFamily`: only a family's men level up. Calls `onLevelUp` for every
/// level gained (heroes also for leadership and business).
void AddXp(Agent& agent, float amount, bool inFamily, const LevelUp& onLevelUp);
/// The way from the current level to the next: experience since the level began, and needed in all (0 at the top).
void Progress(const Agent& agent, int& done, int& needed);

/// The character's values at his level (characterproperties [Levels]).
float Accuracy(const Agent& agent);   // aim error, percent (lower is better); Reborn: x 0.65 for your leaders
/// Reborn: how much harder his hits are (1.3 for your leaders - the boss and the capos - else 1).
float DamageFactor(const Agent& agent);
float Armor(const Agent& agent);      // percent of the damage that hurts
int Loyalty(const Agent& agent);
/// Stamina used per second while running / won back per second at rest (fractions of the full 1.0). Reborn: your
/// men and your leaders use only 2/3 of it running.
float StaminaDecrease(const Agent& agent);
float StaminaIncrease(const Agent& agent);
/// StealthN / RevealStealthN (0x4ca610 / 0x4ca5e0; World::Stealth adds the ninjas' rule).
int Stealth(const Agent& agent);
int RevealStealth(const Agent& agent);

}  // namespace levels
}  // namespace reborn
