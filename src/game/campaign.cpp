// game/campaign.cpp - see campaign.h
#include "game/campaign.h"

#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"
#include "game/profiles.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace reborn {

void Campaign::Load(const std::string& rebornRoot) {
    mMissions.clear();
    IniFile list;
    if (!list.Load("data/maps/singleplayer.ini")) {
        LogWarn("campaign: data/maps/singleplayer.ini not found");
        return;
    }
    // the game lists its single player maps in numbered sections; the campaign are the Conquest maps
    for (const IniFile::Section& section : list.Sections()) {
        const std::string level = section.Get("mapfile");
        if (level.empty() || ToLower(level).find("/conquest/") == std::string::npos) continue;
        IniFile info;
        if (!info.Load(level)) continue;
        CampaignMission m;
        m.number = (int)mMissions.size() + 1;
        m.level = level;
        m.id = ToLower(level);
        m.area = info.Get("lobby", "area");
        m.name = info.Get("lobby", "name", "Chapter " + std::to_string(m.number));
        m.cardImage = info.Get("lobby", "image");
        m.splashImage = info.Get("startup", "splashimage");
        m.headline = info.Get("startup", "splashheadline");
        m.text = info.Get("startup", "splashtext");
        mMissions.push_back(std::move(m));
    }

    // Reborn's mission scenarios for them
    std::ifstream in(fs::u8path(rebornRoot) / "campaign.ini", std::ios::binary);
    if (in) {
        std::stringstream text;
        text << in.rdbuf();
        IniFile assignments;
        assignments.Parse(text.str());
        for (const IniFile::Section& section : assignments.Sections()) {
            const std::string level = ToLower(section.Get("level"));
            const std::string scenario = section.Get("scenario");
            if (level.empty() || scenario.empty()) continue;
            for (CampaignMission& m : mMissions)
                if (m.id == level) m.scenarioFile = (fs::u8path(rebornRoot) / fs::u8path(scenario)).u8string();
        }
    }
    const long available = std::count_if(mMissions.begin(), mMissions.end(),
                                         [](const CampaignMission& m) { return m.Available(); });
    LogInfo("Campaign: %zu chapters, %ld playable", mMissions.size(), available);
}

const CampaignMission* Campaign::Find(const std::string& id) const {
    for (const CampaignMission& m : mMissions)
        if (m.id == ToLower(id)) return &m;
    return nullptr;
}

std::vector<std::string> Campaign::Areas() const {
    std::vector<std::string> areas;
    for (const CampaignMission& m : mMissions)
        if (std::find(areas.begin(), areas.end(), m.area) == areas.end()) areas.push_back(m.area);
    return areas;
}

bool Campaign::Unlocked(const CampaignMission& mission, const Profile& profile) const {
    if (!mission.Available()) return false;
    if (mission.number <= 1) return true;
    return profile.HasCompleted(mMissions[mission.number - 2].id);
}

int Campaign::CompletedCount(const Profile& profile) const {
    return (int)std::count_if(mMissions.begin(), mMissions.end(),
                              [&](const CampaignMission& m) { return profile.HasCompleted(m.id); });
}

}  // namespace reborn
