// game/ai_settings.cpp - see ai_settings.h
#include "game/ai_settings.h"

#include "core/log.h"

namespace reborn {

void AiSettings::Load(const std::string& settings, const std::string& modifier) {
    mSettings = IniFile();
    mModifier = IniFile();
    mModifierFile = modifier;
    if (!settings.empty() && !mSettings.Load(settings)) LogError("AI settings %s not found", settings.c_str());
    if (!modifier.empty() && !mModifier.Load(modifier)) LogError("AI modifier %s not found", modifier.c_str());
}

float AiSettings::Get(const char* section, const char* key) const {
    return mSettings.GetFloat(section, key, 1.f) * mModifier.GetFloat(section, key, 1.f);
}

}  // namespace reborn
