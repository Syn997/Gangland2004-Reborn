// SPDX-License-Identifier: GPL-3.0-or-later
// game/characters/ai_settings.cpp - see ai_settings.h
#include "game/characters/ai_settings.h"

#include "core/log.h"

namespace reborn {

void AiSettings::Load(const std::string& settings, const std::string& modifier) {
    mSettings = IniFile();
    mModifier = IniFile();
    mModifierFile = modifier;
    if (!settings.empty() && !mSettings.Load(settings)) LogError("AI settings %s not found", settings.c_str());
    // a few chapters name a modifier the game files do not have (passive.ini): everything stays 1.0, as in gangland.exe
    if (!modifier.empty() && !mModifier.Load(modifier)) LogWarn("AI modifier %s not found - using the settings alone", modifier.c_str());
}

float AiSettings::Get(const char* section, const char* key) const {
    return mSettings.GetFloat(section, key, 1.f) * mModifier.GetFloat(section, key, 1.f);
}

}  // namespace reborn
