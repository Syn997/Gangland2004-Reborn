// SPDX-License-Identifier: GPL-3.0-or-later
// app/game_mode.cpp - see game_mode.h
#include "app/game_mode.h"

#include "core/log.h"
#include "core/strings.h"

#include <map>

namespace reborn {

namespace {
/// Function-local so it exists before the first static registration runs.
std::map<std::string, GameModeRegistry::Factory>& Factories() {
    static std::map<std::string, GameModeRegistry::Factory> factories;
    return factories;
}
const char* const kFallbackMode = "viewer";
}  // namespace

void GameModeRegistry::Register(const std::string& name, Factory factory) {
    Factories()[ToLower(name)] = std::move(factory);
}

std::unique_ptr<GameMode> GameModeRegistry::Create(const std::string& name) {
    auto it = Factories().find(ToLower(name));
    if (it == Factories().end()) {
        LogWarn("unknown scenario type '%s', using %s", name.c_str(), kFallbackMode);
        it = Factories().find(kFallbackMode);
    }
    return it != Factories().end() ? it->second() : std::make_unique<GameMode>();
}

std::vector<std::string> GameModeRegistry::Names() {
    std::vector<std::string> names;
    for (const auto& entry : Factories()) names.push_back(entry.first);
    return names;
}

}  // namespace reborn
