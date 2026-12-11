// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/campaign/campaign.h - The single player campaign: the original "Conquest" chapters
// =====================================================================================================
//  The chapter list comes from the game itself (data/maps/singleplayer.ini, every Conquest map, with
//  name, area, card picture and story text from each level's [Lobby] and [Startup]). A chapter is played
//  straight from those files: its level ini names the original scripts that run it ([Logic] Setup,
//  WorldScript, BossGraph; game/campaign/scenario.h MakeChapterScenario). Reborn adds no file of its own.
//
//  A chapter without scripts is shown as "coming soon"; one whose previous chapter is not completed yet is
//  locked. Progress is kept per profile (game/campaign/profiles.h).
// =====================================================================================================
#pragma once

#include <string>
#include <vector>

namespace reborn {

struct Profile;

struct CampaignMission {
    int number = 0;              // 1 = CONQUEST 1
    std::string id;              // level ini path, lower case
    std::string level;           // level ini path as listed by the game
    std::string area, name;      // district and chapter name ([Lobby] Area / Name of the level ini)
    std::string headline, text;  // the level's prologue
    std::string cardImage;       // 256 x 128 map selection picture
    std::string splashImage;     // 1024 x 1024 prologue picture
    bool playable = false;       // the level names the original scripts that run it
    bool challenge = false;      // one of the twelve challenges between the chapters ([Lobby] Type = CHALLENGE n)
    int index = 0;               // CONQUEST index / CHALLENGE index (1 based)

    bool Available() const { return playable; }
};

class Campaign {
public:
    /// Reads the chapters from the game (data/maps/singleplayer.ini and the level inis).
    void Load();

    const std::vector<CampaignMission>& Missions() const { return mMissions; }
    const CampaignMission* Find(const std::string& id) const;
    /// The districts in campaign order (as data/maps/singleplayer.ini orders them).
    std::vector<std::string> Areas() const;

    /// Available, and the chapter before it (if any) completed by `profile`.
    bool Unlocked(const CampaignMission& mission, const Profile& profile) const;
    int CompletedCount(const Profile& profile) const;

private:
    std::vector<CampaignMission> mMissions;
};

}  // namespace reborn
