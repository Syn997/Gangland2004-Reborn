// =====================================================================================================
//  game/campaign.h - The single player campaign: the original "Conquest" chapters
// =====================================================================================================
//  The chapter list comes from the game itself (data/maps/singleplayer.ini, every Conquest map, with
//  name, area, card picture and story text from each level's [Lobby] and [Startup]). Which chapters
//  can be played is decided by Reborn/campaign.ini, which assigns a Reborn mission scenario to a level:
//
//      [Mission1]
//      Level    = data/maps/conquest/little_italy/con1/little_italy.ini
//      Scenario = scenarios/10_meeting_vincenzo.ini        relative to the Reborn folder
//
//  A chapter without a scenario is shown as "coming soon"; one whose previous chapter is not completed
//  yet is locked. Progress is kept per profile (game/profiles.h).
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
    std::string area, name;      // "Little Italy", "Meeting Vincenzo"
    std::string headline, text;  // the level's prologue
    std::string cardImage;       // 256 x 128 map selection picture
    std::string splashImage;     // 1024 x 1024 prologue picture
    std::string scenarioFile;    // Reborn mission scenario on disk; empty = not available yet

    bool Available() const { return !scenarioFile.empty(); }
};

class Campaign {
public:
    /// Reads the chapters from the game and the Reborn assignments from `rebornRoot`/campaign.ini.
    void Load(const std::string& rebornRoot);

    const std::vector<CampaignMission>& Missions() const { return mMissions; }
    const CampaignMission* Find(const std::string& id) const;
    /// The districts in campaign order ("Little Italy", "The Docks" ...).
    std::vector<std::string> Areas() const;

    /// Available, and the chapter before it (if any) completed by `profile`.
    bool Unlocked(const CampaignMission& mission, const Profile& profile) const;
    int CompletedCount(const Profile& profile) const;

private:
    std::vector<CampaignMission> mMissions;
};

}  // namespace reborn
