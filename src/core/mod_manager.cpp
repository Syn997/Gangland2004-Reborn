// SPDX-License-Identifier: GPL-3.0-or-later
// core/mod_manager.cpp - see mod_manager.h
#include "core/mod_manager.h"

#include "core/ini_file.h"
#include "core/log.h"
#include "core/vfs.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace reborn {

std::string ModInfo::ScenarioDirectory() const {
    return (fs::u8path(folder) / "scenarios").u8string();
}

void ModManager::Discover(const std::string& modsDirectory) {
    mMods.clear();
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(fs::u8path(modsDirectory), ec)) {
        if (!entry.is_directory(ec)) continue;
        ModInfo mod;
        mod.folder = entry.path().u8string();
        mod.id = entry.path().filename().u8string();
        mod.name = mod.id;

        // mod.ini lives on disk next to the mod's files (not in the VFS)
        std::ifstream in(entry.path() / "mod.ini", std::ios::binary);
        if (in) {
            std::stringstream text;
            text << in.rdbuf();
            IniFile ini;
            ini.Parse(text.str());
            mod.name = ini.Get("mod", "name", mod.id);
            mod.author = ini.Get("mod", "author");
            mod.version = ini.Get("mod", "version");
            mod.description = ini.Get("mod", "description");
            mod.priority = ini.GetInt("mod", "priority", 0);
            mod.enabled = ini.GetInt("mod", "enabled", 1) != 0;
        }
        mMods.push_back(std::move(mod));
    }
    std::sort(mMods.begin(), mMods.end(), [](const ModInfo& a, const ModInfo& b) {
        return a.priority != b.priority ? a.priority < b.priority : a.id < b.id;
    });
}

void ModManager::MountAll() {
    for (ModInfo& mod : mMods) {
        if (!mod.enabled) {
            LogInfo("Mod '%s' is disabled", mod.name.c_str());
            continue;
        }
        mod.fileCount = GetVfs().AddOverrideDirectory(mod.folder, mod.name);
        LogInfo("Mod '%s' %s: %zu files", mod.name.c_str(), mod.version.c_str(), mod.fileCount);
    }
}

}  // namespace reborn
