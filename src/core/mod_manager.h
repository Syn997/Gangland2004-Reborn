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
//      Name_de, Description_de      the German texts (optional)
//      Priority    = 0              higher priority mods are mounted later and win conflicts
//      Enabled     = 1
//
//      [Option.StartWeather]        milestone T.7: a choice shown in the MODS screen, read by the mod's scripts
//      Label       = Start weather  (Label_de: German)
//      Values      = auto, clear, rain, snow   (Values_de: German names, same order)
//      Default     = auto
//
//  milestone T.7: a mod's scripts/*.lua run in every game (script/mod_scripts.h). What the player chose in the
//  MODS screen (enabled, priority, options) is kept in Reborn/mods/enabled.ini, so mod.ini stays as shipped:
//
//      [Enabled]   <id> = 0 | 1
//      [Priority]  <id> = n
//      [Options.<id>]  <option> = value
//
//  The original installation is never modified; removing the folder removes the mod.
//  Mods are mounted in (Priority, folder name) order on top of the game's files.
// =====================================================================================================
#pragma once

#include <string>
#include <vector>

namespace reborn {

/// A choice a mod offers (mod.ini [Option.<name>]).
struct ModOption {
    std::string name;                  // as in mod.ini (the scripts ask for it: modoption("StartWeather"))
    std::string label;
    std::vector<std::string> values;   // never empty
    std::string value;                 // the chosen one (one of values)
};

struct ModInfo {
    std::string folder;            // disk path
    std::string id;                // folder name
    std::string name, author, version, description;
    int priority = 0;
    bool enabled = true;
    bool enabledAtStart = true;    // as mounted at this start (a change takes effect after a restart)
    size_t fileCount = 0;          // files it provides (after mounting)
    std::vector<ModOption> options;
    std::string error;             // what failed when its scripts were loaded (shown in the MODS screen)

    std::string ScenarioDirectory() const;
    std::string ScriptDirectory() const;
    /// The chosen value of an option ("" if the mod has none of that name).
    std::string Option(const std::string& name) const;
};

class ModManager {
public:
    /// Scans `modsDirectory` (missing directory = no mods).
    void Discover(const std::string& modsDirectory);
    /// Adds every enabled mod as an override layer to GetVfs().
    void MountAll();
    const std::vector<ModInfo>& Mods() const { return mMods; }
    std::vector<ModInfo>& Mods() { return mMods; }
    /// Writes the player's choices (enabled, priority, options) to Reborn/mods/enabled.ini.
    bool SaveChoices() const;
    /// Puts the mods in mount order again after a priority changed.
    void Sort();

private:
    std::vector<ModInfo> mMods;   // sorted in mount order
    std::string mDirectory;
};

}  // namespace reborn
