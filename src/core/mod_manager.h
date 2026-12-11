// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  core/mod_manager.h - Finds mods in Reborn/mods/ and mounts them into the virtual file system
// =====================================================================================================
//  A mod is a folder:
//
//      Reborn/mods/BetterNights/
//          mod.ini                  optional description (below)
//          data/...                 files that replace or add game files, same virtual paths
//          scenarios/*.ini          extra scenarios for the menu
//
//      [Mod]
//      Name        = Better Nights
//      Author      = you
//      Version     = 1.0
//      Description = Brighter street lamps.
//      Priority    = 0              higher priority mods are mounted later and win conflicts
//      Enabled     = 1
//
//  The original installation is never modified; removing the folder removes the mod.
//  Mods are mounted in (Priority, folder name) order on top of the game's files.
// =====================================================================================================
#pragma once

#include <string>
#include <vector>

namespace reborn {

struct ModInfo {
    std::string folder;            // disk path
    std::string id;                // folder name
    std::string name, author, version, description;
    int priority = 0;
    bool enabled = true;
    size_t fileCount = 0;          // files it provides (after mounting)

    std::string ScenarioDirectory() const;
};

class ModManager {
public:
    /// Scans `modsDirectory` (missing directory = no mods).
    void Discover(const std::string& modsDirectory);
    /// Adds every enabled mod as an override layer to GetVfs().
    void MountAll();
    const std::vector<ModInfo>& Mods() const { return mMods; }

private:
    std::vector<ModInfo> mMods;   // sorted in mount order
};

}  // namespace reborn
