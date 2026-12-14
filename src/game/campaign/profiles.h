// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/campaign/profiles.h - Player profiles (like the original "Select Profile" screen)
// =====================================================================================================
//  A profile is a player: name, portrait (the original profile pictures of Mario, Angelo, Romano and
//  Sonny), difficulty and campaign progress. Profiles live in Reborn/savefiles, each in its own folder
//  together with its saved games:
//
//      Reborn/savefiles/
//          profiles.ini                    [Profiles] Last = <name of the profile used last>
//                                          Tab = <the main menu's tab used last: player | campaign | ...>
//          Mario/profile.ini               the profile itself
//          Mario/save_20261025_171502.sav  saved games (+ .bmp thumbnails), see game/campaign/save_game.h
//          Mario/quicksave.sav, Mario/autosave.sav
//
//  profile.ini:
//      [Profile]
//      Name = Mario
//      Portrait = mario                    mario | angelo | romano | sonny
//      Difficulty = normal                 easy | normal | hard
//      Created = 2026-10-25 17:15
//      LastPlayed = 2026-10-25 18:02
//      [Campaign]
//      Completed = data/maps/conquest/little_italy/con1/little_italy.ini, ...
// =====================================================================================================
#pragma once

#include <map>
#include <string>
#include <vector>

namespace reborn {

enum class Difficulty { Easy, Normal, Hard };

const char* DifficultyName(Difficulty difficulty);
/// Damage multipliers of a difficulty: what the player's units take and what enemies take.
float PlayerDamageTaken(Difficulty difficulty);
float EnemyDamageTaken(Difficulty difficulty);
/// The chance that a man who dies leaves a crate (gangland.exe 0x4ccc40).
float CrateChance(Difficulty difficulty);

struct Profile {
    std::string name;
    std::string portrait = "mario";
    Difficulty difficulty = Difficulty::Normal;
    std::vector<std::string> completed;   // campaign mission ids (level ini paths, lower case)
    /// The experience the hero earned in each chapter (mission id -> XP), like the original's profile
    /// ([level_N_D] hero_xp, 0x5095c0): a chapter starts the hero with the sum of the chapters before it.
    std::map<std::string, int> heroXp;
    /// Milestone 12: the capo's wife and grown children at the end of the last chapter won (the original's profile
    /// keys per level, EndOfLevel 0x5095c0: the spouse, three child slots with character type and XP - children
    /// still small are turned into the men they grow into). They come along into the next chapter.
    std::string spouseType;                              // empty: none (or she was killed)
    std::vector<std::pair<std::string, int>> children;   // grown character type, XP
    std::string carriedFrom;                             // the chapter they were saved after
    std::vector<std::string> superUnits;                 // unlocked by the challenges (world.addunlockedsuperunit)
    std::string sandboxRules;                            // milestone U: the SANDBOX's rules as set last (SandboxRules::Serialize)
    std::string created, lastPlayed;
    std::string folder;                   // disk folder of the profile and its saves

    bool HasCompleted(const std::string& missionId) const;
};

/// The original profile pictures (64 x 64): "mario" -> data/user_interface/preplay/profileview/pic_mario.png
const std::vector<std::string>& ProfilePortraits();
std::string PortraitImage(const std::string& portrait);

/// Local time as "2026-10-25 17:03:12" (sorts as text) and "20261025_170312" for file names.
std::string NowText();
std::string NowFileStamp();

class ProfileStore {
public:
    /// Reads every profile below `savefilesDirectory` (created if missing).
    void Open(const std::string& savefilesDirectory);
    const std::string& Directory() const { return mDirectory; }

    const std::vector<Profile>& Profiles() const { return mProfiles; }
    Profile* Find(const std::string& name);

    /// Creates and saves a new profile. Fails (with a message) on an empty, invalid or taken name.
    Profile* Create(const std::string& name, const std::string& portrait, Difficulty difficulty,
                    std::string& error);
    /// Deletes the profile with all its saved games.
    bool Delete(const std::string& name);
    bool Save(const Profile& profile) const;

    /// The profile chosen last (remembered across runs); empty if none.
    const std::string& LastUsed() const { return mLastUsed; }
    void SetLastUsed(const std::string& name);
    /// The main menu's tab used last (milestone X; "" before the first): the menu opens on it.
    const std::string& LastTab() const { return mLastTab; }
    void SetLastTab(const std::string& tab);

    /// Allowed in names: letters, digits, space, '-' and '_' (they become folder names), up to 16.
    static bool ValidName(const std::string& name);
    static constexpr size_t kMaxNameLength = 16;

private:
    bool LoadProfile(const std::string& folder, Profile& out) const;

    std::string mDirectory;
    std::vector<Profile> mProfiles;
    std::string mLastUsed;
    std::string mLastTab;
    void WriteIndex() const;
};

}  // namespace reborn
