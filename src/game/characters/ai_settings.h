// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/characters/ai_settings.h - The AI families' settings (data/text/aisettings, milestone 9.4)
// =====================================================================================================
//  Every AI family reads two files (gangland.exe 0x56d310): the settings, [AIPlayers] DefaultSettings of the map's
//  ini (data/text/aisettings/normal.ini when it has none), and its personality, [AIPlayers] PlayerN_Modifiers
//  (or Modifiers), e.g. weakpassive_modifier.ini. Every value is  settings x modifier, both 1.0 when missing
//  (0x58f720 and the other managers' setup):
//
//      [AttackManager]  PersonScale = 1.2      x   [AttackManager]  PersonScale = 0.6     ->  0.72
//
//  [AIPlayers] also has CapoPassive, RecruitLimit, ICMSimulatorSettings, ExplorationCenterX / Y / Radius,
//  DistanceModifier (read by the game modes, modes/conquest/conquest_ai.cpp).
// =====================================================================================================
#pragma once

#include "core/ini_file.h"

#include <string>

namespace reborn {

class AiSettings {
public:
    /// The settings and the modifier file (VFS paths; a missing file counts as all 1.0).
    void Load(const std::string& settings, const std::string& modifier);
    /// settings x modifier.
    float Get(const char* section, const char* key) const;
    const std::string& ModifierFile() const { return mModifierFile; }

private:
    IniFile mSettings, mModifier;
    std::string mModifierFile;
};

}  // namespace reborn
