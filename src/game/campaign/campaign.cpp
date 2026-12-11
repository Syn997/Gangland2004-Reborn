// SPDX-License-Identifier: GPL-3.0-or-later
// game/campaign/campaign.cpp - see campaign.h
#include "game/campaign/campaign.h"

#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"
#include "game/campaign/profiles.h"

#include <algorithm>

namespace reborn {

void Campaign::Load() {
    mMissions.clear();
    IniFile list;
    if (!list.Load("data/maps/singleplayer.ini")) {
        LogWarn("campaign: data/maps/singleplayer.ini not found");
        return;
    }
    // the game lists its single player maps in numbered sections: the Conquest chapters and, between them, the
    // challenges (milestone 12)
    for (const IniFile::Section& section : list.Sections()) {
        const std::string level = section.Get("mapfile");
        const std::string lower = ToLower(level);
        if (level.empty() || (lower.find("/conquest/") == std::string::npos && lower.find("/challenge/") == std::string::npos)) continue;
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
        m.playable = !info.Get("logic", "setup").empty() && !info.Get("logic", "worldscript").empty();
        m.challenge = ToLower(level).find("/challenge/") != std::string::npos;
        m.index = 1 + (int)std::count_if(mMissions.begin(), mMissions.end(), [&](const CampaignMission& o) { return o.challenge == m.challenge; });
        if (m.challenge) m.area = "Challenges";   // their own tab (their maps belong to several districts)
        mMissions.push_back(std::move(m));
    }

    const long available = (long)std::count_if(mMissions.begin(), mMissions.end(),
                                         [](const CampaignMission& m) { return m.Available(); });
    const long challenges = (long)std::count_if(mMissions.begin(), mMissions.end(), [](const CampaignMission& m) { return m.challenge; });
    LogInfo("Campaign: %zu chapters and %ld challenges, %ld playable", mMissions.size() - challenges, challenges, available);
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
    // the chapter before it must be won; the challenges are a bonus on the way, nothing waits for them
    for (int i = mission.number - 2; i >= 0; --i)
        if (!mMissions[(size_t)i].challenge) return profile.HasCompleted(mMissions[(size_t)i].id);
    return true;
}

int Campaign::CompletedCount(const Profile& profile) const {
    return (int)std::count_if(mMissions.begin(), mMissions.end(),
                              [&](const CampaignMission& m) { return profile.HasCompleted(m.id); });
}

}  // namespace reborn
