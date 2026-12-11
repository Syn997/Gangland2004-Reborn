// SPDX-License-Identifier: GPL-3.0-or-later
// app/screens/app_player_screens.cpp - player (profile) selection, new profile, campaign (see app.h)
//
// The look follows the original "Select Profile" screens, with their artwork:
//   data/user_interface/preplay/profileview/title.png, titlecreate.png      headings
//   .../profileborder.png, profilebordermouseover.png, profilehighlightborder.png   profile cards
//   .../pic_mario.png, pic_angelo.png, pic_romano.png, pic_sonny.png        portraits (64 x 64)
//   .../herobackground.png                                                  the fire behind the portrait
//   data/user_interface/preplay/map/map_back.png, map_back_selected.png     chapter cards
//   data/user_interface/preplay/singleplayer/mapblocked.png                 "LOCKED"
//   data/user_interface/map_selection/conquest/*.png                        chapter pictures (from the levels)
#include "app/app.h"

#include "core/localization.h"
#include "core/log.h"
#include "core/original_text.h"
#include "core/strings.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace reborn {

namespace {

const UiColor kGold{1.f, 0.78f, 0.32f, 1.f};
const UiColor kText{0.92f, 0.9f, 0.86f, 1.f};
const UiColor kDim{0.65f, 0.63f, 0.6f, 1.f};
const UiColor kCyan{0.35f, 0.9f, 1.f, 1.f};
const UiColor kGreen{0.45f, 1.f, 0.35f, 1.f};

const char* const kHeadingFont = "impact";
const char* const kBodyFont = "impact";   // fonts.ini [PrePlayMenu] Text = 20 Impact
const std::string kProfileArt = "data/user_interface/preplay/profileview/";
const std::string kMapArt = "data/user_interface/preplay/map/";
const char* const kLockedArt = "data/user_interface/preplay/singleplayer/mapblocked.png";

// profile cards: two columns, four rows (eight slots, the last one creates a new profile)
constexpr float kCardW = 276, kCardH = 138, kCardGapX = 14, kCardGapY = 12, kCardsX = 34, kCardsY = 112;
constexpr int kCardColumns = 2, kCardRows = 4;

std::string Capitalised(std::string text) {
    if (!text.empty()) text[0] = (char)std::toupper((unsigned char)text[0]);
    return text;
}

}  // namespace

// ------------------------------------------------------------------------------------------ profiles

Profile* App::ActiveProfile() {
    return mProfileName.empty() ? nullptr : mProfiles.Find(mProfileName);
}

void App::SelectProfile(const std::string& name) {
    mProfileName = name;
    mProfiles.SetLastUsed(name);
    RefreshSaves(true);
}

void App::DrawProfileCard(const Profile* profile, int number, float x, float y, bool selected) {
    const bool hover = mUi->Pressable(x, y, kCardW, kCardH);
    const std::string frame = selected ? "profilehighlightborder.png" : hover ? "profilebordermouseover.png" : "profileborder.png";
    if (!profile) {   // the "new profile" slot
        mUi->Draw(mUi->Image(kProfileArt + frame), x, y, kCardW, kCardH, {1, 1, 1, 0.75f});
        mUi->TextCentered(mUi->Font(kHeadingFont, 50), "+", x + kCardW * 0.5f, y + 22, hover ? kGold : kCyan);
        mUi->TextCentered(mUi->Font(kHeadingFont, 21), Tr("CREATE PROFILE"), x + kCardW * 0.5f, y + 86, hover ? kGold : kText);
        return;
    }
    mUi->Draw(mUi->Image(kProfileArt + frame), x, y, kCardW, kCardH);
    // like the original cards: "1. Profile: Name" in cyan, portrait, stats in green
    char heading[64];
    std::snprintf(heading, sizeof(heading), "%d. %s", number, profile->name.c_str());
    mUi->Text(mUi->Font(kHeadingFont, 24), heading, x + 18, y + 10, kCyan);
    mUi->Draw(mUi->Image(PortraitImage(profile->portrait)), x + 16, y + 44, 72, 72);
    const UiFont* stats = mUi->Font(kHeadingFont, 17);
    mUi->Text(stats, TrF("Conquests: %1 / %2", {std::to_string(mCampaign.CompletedCount(*profile)), std::to_string(mCampaign.Missions().size())}),
              x + 100, y + 48, kGreen);
    mUi->Text(stats, TrF("Difficulty: %1", {Tr(DifficultyName(profile->difficulty))}), x + 100, y + 70, kGreen);
    mUi->Text(stats, TrF("Played: %1", {profile->lastPlayed.substr(0, 10)}), x + 100, y + 92, kGreen);
}

void App::DrawPlayerSelect() {
    DrawMenuBackground(0.6f);
    mUi->Draw(mUi->Image(kProfileArt + "title.png"), 30, 26, 448, 56);   // "SELECTED PROFILE"

    // --- cards (left)
    const std::vector<Profile>& profiles = mProfiles.Profiles();
    const int slots = kCardColumns * kCardRows;
    const int shown = std::min((int)profiles.size(), slots - 1);
    for (int i = 0; i <= shown; ++i) {
        const float x = kCardsX + (i % kCardColumns) * (kCardW + kCardGapX);
        const float y = kCardsY + (i / kCardColumns) * (kCardH + kCardGapY);
        const Profile* p = i < shown ? &profiles[i] : nullptr;
        if (!p && (int)profiles.size() >= slots - 1 && i == shown) break;   // all slots used
        DrawProfileCard(p, i + 1, x, y, p && ToLower(p->name) == ToLower(mProfileName));
        if (mUi->Hover(x, y, kCardW, kCardH) && mUi->Clicked()) {
            if (p) SelectProfile(p->name);
            else GoTo(Screen::CreateProfile);
        }
    }

    // --- the selected player (right)
    const float px = 640, py = 112, pw = 350, ph = 560;
    mUi->Panel(px, py, pw, ph);
    Profile* active = ActiveProfile();
    if (!active) {
        mUi->TextBox(mUi->Font(kBodyFont, 20), "Create a profile to play the campaign. Your progress and saved games "
                     "are kept with it.", px + 28, py + 40, pw - 56, kText);
        if (mUi->Button("CREATE PROFILE", px + 45, py + ph - 70, pw - 90, 48)) GoTo(Screen::CreateProfile);
    } else {
        // the portrait in front of the original fire background
        mUi->Draw(mUi->Image(kProfileArt + "herobackground.png"), px + 55, py + 22, 240, 240);
        mUi->Draw(mUi->Image(PortraitImage(active->portrait)), px + 95, py + 62, 160, 160);
        mUi->TextCentered(mUi->Font(kHeadingFont, 36), active->name, px + pw * 0.5f, py + 272, kGold);
        const UiFont* body = mUi->Font(kHeadingFont, 19);
        mUi->TextCentered(body, TrF("Campaign: %1 of %2 chapters", {std::to_string(mCampaign.CompletedCount(*active)),
                                                                      std::to_string(mCampaign.Missions().size())}),
                          px + pw * 0.5f, py + 310, kText);
        mUi->TextCentered(body, TrF("Difficulty: %1", {Tr(DifficultyName(active->difficulty))}), px + pw * 0.5f, py + 332, kText);
        const size_t saveCount = mSaves.size();   // the active player's saves (refreshed on selection)
        mUi->TextCentered(body, TrF("Saved games: %1", {std::to_string(saveCount)}), px + pw * 0.5f, py + 354, kText);

        // the original's single player menu: CAMPAIGN and SKIRMISH (0x458d20)
        if (mUi->Button("CAMPAIGN", px + 45, py + 384, pw - 90, 44)) GoTo(Screen::Campaign);
        if (mUi->Button(OriginalText(text::kSkirmish), px + 45, py + 434, pw - 90, 44)) OpenSkirmish();
        if (mUi->Button("LOAD GAME", px + 45, py + 482, pw - 90, 34, saveCount > 0)) GoTo(Screen::LoadGame);
        if (mUi->Button("DELETE", px + pw - 130, py + ph - 42, 110, 32)) {
            const std::string name = active->name;
            Confirm(TrF("Delete the profile %1 with all its saved games? This cannot be undone.", {name}), [this, name] {
                mProfiles.Delete(name);
                SelectProfile(mProfiles.LastUsed());
                Toast("Profile deleted");
            });
        }
    }
    if (mUi->Button("BACK", 34, 700, 200, 48)) GoBack();
}

void App::CreateProfileFromInput() {
    std::string error;
    const std::vector<std::string>& portraits = ProfilePortraits();
    if (Profile* p = mProfiles.Create(mNameInput, portraits[mPortraitChoice % portraits.size()], mNewDifficulty, error)) {
        SelectProfile(p->name);
        Toast(TrF("Welcome, %1", {p->name}));
        GoTo(Screen::PlayerSelect);
    } else {
        mCreateError = error;
    }
}

void App::DrawCreateProfile() {
    DrawMenuBackground(0.6f);
    mUi->Draw(mUi->Image(kProfileArt + "titlecreate.png"), 30, 26, 448, 56);   // "CREATE PROFILE"
    const float x = 212, y = 120, w = 600, h = 540;
    mUi->Panel(x, y, w, h);
    const UiFont* label = mUi->Font(kHeadingFont, 21);

    mUi->Text(label, Tr("NAME"), x + 40, y + 34, kCyan);
    const bool caret = std::fmod(mTime, 1.f) < 0.55f;
    mUi->TextField(mNameInput, x + 40, y + 64, w - 80, 46, true, caret);

    mUi->Text(label, Tr("PORTRAIT"), x + 40, y + 140, kCyan);
    const std::vector<std::string>& portraits = ProfilePortraits();
    const float size = 104, gap = (w - 80 - size * 4) / 3;
    for (size_t i = 0; i < portraits.size(); ++i) {
        const float px = x + 40 + i * (size + gap), py = y + 172;
        const bool chosen = (int)i == mPortraitChoice;
        const bool hover = mUi->Pressable(px, py, size, size);
        mUi->Rect(px - 4, py - 4, size + 8, size + 8, chosen ? kGold : hover ? UiColor{1, 1, 1, 0.35f} : UiColor{0, 0, 0, 0.5f});
        mUi->Draw(mUi->Image(PortraitImage(portraits[i])), px, py, size, size);
        mUi->TextCentered(mUi->Font(kHeadingFont, 17), Capitalised(portraits[i]), px + size * 0.5f, py + size + 8,
                          chosen ? kGold : kDim);
        if (hover && mUi->Clicked()) mPortraitChoice = (int)i;
    }

    mUi->Text(label, Tr("DIFFICULTY"), x + 40, y + 330, kCyan);
    const int step = mUi->Selector("Difficulty", DifficultyName(mNewDifficulty), x + 40, y + 362, w - 80, 44);
    if (step) mNewDifficulty = (Difficulty)(((int)mNewDifficulty + step + 3) % 3);
    const char* explanation = mNewDifficulty == Difficulty::Easy   ? "Your gang takes less damage, enemies go down faster."
                              : mNewDifficulty == Difficulty::Hard ? "Your gang takes more damage, enemies are tougher."
                                                                   : "The game as it was meant to be played.";
    mUi->Text(mUi->Font(kHeadingFont, 17), explanation, x + 40, y + 414, kDim);
    if (!mCreateError.empty()) mUi->Text(mUi->Font(kHeadingFont, 17), mCreateError, x + 40, y + 440, {1, 0.4f, 0.3f, 1});

    if (mUi->Button("CREATE", x + w - 240, y + h - 70, 200, 48, !Trim(mNameInput).empty())) CreateProfileFromInput();
    if (mUi->Button("CANCEL", x + 40, y + h - 70, 200, 48)) GoBack();
}

// ------------------------------------------------------------------------------------------ campaign

void App::DrawCampaign() {
    DrawMenuBackground(0.6f);
    Profile* profile = ActiveProfile();
    if (!profile) {
        GoTo(Screen::PlayerSelect);
        return;
    }
    const std::vector<CampaignMission>& missions = mCampaign.Missions();
    mUi->Text(mUi->Font(kHeadingFont, 50), Tr("CAMPAIGN"), 34, 22, kGold, 0.9f);
    const std::string progress = TrF("%1  -  %2  -  %3 / %4 chapters", {profile->name, Tr(DifficultyName(profile->difficulty)),
                                                                         std::to_string(mCampaign.CompletedCount(*profile)),
                                                                         std::to_string(missions.size())});
    const UiFont* small = mUi->Font(kHeadingFont, 17);
    mUi->Text(small, progress, 990 - mUi->TextWidth(small, progress), 44, kText);
    if (missions.empty()) {
        mUi->Text(small, "The campaign maps were not found in the game files.", 40, 120, kText);
        if (mUi->Button("BACK", 34, 700, 200, 48)) GoBack();
        return;
    }

    // --- district tabs
    const std::vector<std::string> areas = mCampaign.Areas();
    mSelectedArea = std::clamp(mSelectedArea, 0, (int)areas.size() - 1);
    const float tabW = 952.f / areas.size();
    for (size_t i = 0; i < areas.size(); ++i) {
        const float tx = 36 + i * tabW;
        const bool selected = (int)i == mSelectedArea;
        if (mUi->ListItem(ToUpper(Tr(areas[i])), tx, 92, tabW - 6, 34, selected)) {
            mSelectedArea = (int)i;
            for (const CampaignMission& m : missions)
                if (m.area == areas[i]) {
                    mSelectedMission = m.number - 1;
                    break;
                }
        }
    }

    // --- chapter cards of the district
    std::vector<const CampaignMission*> chapters;
    for (const CampaignMission& m : missions)
        if (m.area == areas[mSelectedArea]) chapters.push_back(&m);
    // one row of cards; the challenges' tab has twelve: two rows of smaller cards
    const int perRow = chapters.size() > 6 ? 6 : (int)chapters.size();
    const int rows = ((int)chapters.size() + perRow - 1) / std::max(1, perRow);
    const float cardW = rows > 1 ? 140.f : 176.f, cardH = cardW * 0.5f, gap = 16;
    const float rowW = perRow * (cardW + gap) - gap;
    int cardIndex = 0;
    float cx = 512 - rowW * 0.5f;
    for (const CampaignMission* m : chapters) {
        if (cardIndex > 0 && cardIndex % perRow == 0) cx = 512 - rowW * 0.5f;
        const float cy = 142 + (float)(cardIndex++ / perRow) * (cardH + 34);
        const bool selected = m->number - 1 == mSelectedMission;
        const bool unlocked = mCampaign.Unlocked(*m, *profile);
        const bool hover = mUi->Pressable(cx, cy, cardW, cardH + 26);
        mUi->Draw(mUi->Image(kMapArt + (selected || hover ? "map_back_selected.png" : "map_back.png")), cx - 6, cy - 6,
                  cardW + 12, cardH + 12);
        const UiColor tint = unlocked ? UiColor{} : UiColor{0.45f, 0.45f, 0.45f, 1};
        mUi->Draw(mUi->Image(m->cardImage), cx + 4, cy + 4, cardW - 8, cardH - 8, tint);
        if (profile->HasCompleted(m->id)) {
            mUi->Rect(cx + 4, cy + cardH - 28, cardW - 8, 24, {0, 0, 0, 0.6f});
            mUi->TextCentered(mUi->Font(kHeadingFont, 17), Tr("COMPLETED"), cx + cardW * 0.5f, cy + cardH - 26, kGreen);
        } else if (m->Available() && !unlocked) {
            mUi->Draw(mUi->Image(kLockedArt), cx + 18, cy + 10, cardW - 36, cardH - 20);
        } else if (!m->Available()) {
            mUi->Rect(cx + 4, cy + cardH - 28, cardW - 8, 24, {0, 0, 0, 0.6f});
            mUi->TextCentered(mUi->Font(kHeadingFont, 17), Tr("COMING SOON"), cx + cardW * 0.5f, cy + cardH - 26, kDim);
        }
        char caption[64];
        std::snprintf(caption, sizeof(caption), "%d. %s", m->index, m->name.c_str());
        const UiFont* captionFont = mUi->Font(kHeadingFont, 17);
        mUi->TextRaw(captionFont, caption, cx + (cardW - std::min(cardW, mUi->TextWidthRaw(captionFont, caption))) * 0.5f, cy + cardH + 10,
                     selected ? kGold : unlocked ? kText : kDim, std::min(1.f, cardW / std::max(1.f, mUi->TextWidthRaw(captionFont, caption))));
        if (hover && mUi->Clicked()) mSelectedMission = m->number - 1;
        cx += cardW + gap;
    }

    // --- the selected chapter: prologue picture and text
    mSelectedMission = std::clamp(mSelectedMission, 0, (int)missions.size() - 1);
    const CampaignMission& m = missions[mSelectedMission];
    const float dy = rows > 1 ? 142 + rows * (cardH + 34) + 8 : 282;
    mUi->Panel(30, dy, 964, 682 - dy);
    if (const UiImage* splash = m.splashImage.empty() ? nullptr : mUi->Image(m.splashImage))
        mUi->Draw(splash, 46, dy + 16, (682 - dy - 64) * 448.f / 336.f, 682 - dy - 64, {}, 0, 0, 1, 768.f / 1024.f);
    const float tx = 516, tw = 456;
    mUi->Text(small, std::string(m.challenge ? "CHALLENGE " : "CONQUEST ") + std::to_string(m.index) + "  -  " + ToUpper(Tr(m.area)), tx, dy + 20,
              kCyan);
    mUi->Text(mUi->Font(kHeadingFont, 32), m.name, tx, dy + 44, kGold);
    std::string story = m.text;
    const size_t most = rows > 1 ? 330 : 520;
    if (story.size() > most) story = story.substr(0, story.rfind(' ', most)) + " ...";
    mUi->TextBox(mUi->Font(kBodyFont, 20), story, tx, dy + 92, tw, kText, 0.82f);

    const bool unlocked = mCampaign.Unlocked(m, *profile);
    const char* state = profile->HasCompleted(m.id) ? "Completed - play it again any time."
                        : unlocked                  ? "Ready."
                        : m.Available()             ? "Locked - complete the previous chapter first."
                                                    : "This chapter is not rebuilt for Reborn yet.";
    mUi->Text(small, state, tx, 682 - 80, unlocked ? kGreen : kDim);
    if (mUi->Button(profile->HasCompleted(m.id) ? "PLAY AGAIN" : "PLAY", tx + tw - 220, 682 - 60, 220, 48, unlocked))
        StartCampaignMission(m);
    if (mUi->Button("BACK", 34, 700, 200, 48)) GoBack();
}

int App::HeroXpBefore(const std::string& missionId) {
    // the original sums the hero_xp of every chapter before this one (0x509140)
    const Profile* profile = ActiveProfile();
    if (!profile) return 0;
    int xp = 0;
    for (const CampaignMission& m : mCampaign.Missions()) {
        if (m.id == ToLower(missionId)) break;
        if (auto it = profile->heroXp.find(m.id); it != profile->heroXp.end()) xp += it->second;
    }
    return xp;
}

Scenario App::ChapterScenario(const std::string& level) {
    const Profile* profile = ActiveProfile();
    Scenario s = MakeChapterScenario(level, profile ? profile->name : std::string(), HeroXpBefore(level));
    if (profile && !profile->superUnits.empty()) {   // the super units unlocked so far (world.getunlockedsuperunits)
        std::string units;
        for (const std::string& type : profile->superUnits) units += (units.empty() ? "" : ",") + type;
        IniFile unlocked;
        unlocked.Parse("[Conquest]\nSuperUnits = " + units + "\n");
        s.ini = OverlayIni(unlocked, s.ini);
    }
    // milestone 12: the wife and children of the chapter before this one come along (only into a later chapter of
    // the campaign - replaying an earlier one starts without them)
    if (profile && !profile->carriedFrom.empty()) {
        int from = -1, to = -1, i = 0;
        for (const CampaignMission& m : mCampaign.Missions()) {
            if (m.id == profile->carriedFrom) from = i;
            if (m.id == ToLower(level)) to = i;
            ++i;
        }
        if (from >= 0 && to > from) {
            std::string children;
            for (const auto& [type, xp] : profile->children) children += (children.empty() ? "" : ",") + type + ":" + std::to_string(xp);
            IniFile carried;
            carried.Parse("[Carried]\nSpouse = " + profile->spouseType + "\nChildren = " + children + "\n");
            s.ini = OverlayIni(carried, s.ini);
        }
    }
    return s;
}

void App::StartCampaignMission(const CampaignMission& mission) {
    // the chapter straight from the original files; your family carries your profile's name and the hero what he
    // learnt in the chapters before
    Scenario scenario = ChapterScenario(mission.level);
    mCampaignMissionId = mission.id;
    StartScenario(scenario);
}

void App::ReportMissionResult(bool won) {
    Profile* profile = ActiveProfile();
    if (!won || !profile || mCampaignMissionId.empty()) return;
    // what the hero learnt in this chapter is kept for the next ones (the original's EndOfLevel, 0x5095c0)
    if (mMode && mMode->HeroExperience() >= 0) {
        const int earned = std::max(0, mMode->HeroExperience() - HeroXpBefore(mCampaignMissionId));
        profile->heroXp[ToLower(mCampaignMissionId)] = earned;
        LogInfo("campaign: the hero earned %d XP in %s", earned, mCampaignMissionId.c_str());
    }
    // the wife and the children come along into the next chapter (milestone 12)
    if (mMode && mMode->CarriedFamily(profile->spouseType, profile->children)) {
        profile->carriedFrom = ToLower(mCampaignMissionId);
        LogInfo("campaign: carried into the next chapter: wife %s, %zu children", profile->spouseType.empty() ? "-" : profile->spouseType.c_str(),
                profile->children.size());
    }
    if (mMode)   // the super units a challenge unlocked (the original keeps them in the profile, 0x508900)
        for (const std::string& type : mMode->UnlockedSuperUnits())
            if (std::find(profile->superUnits.begin(), profile->superUnits.end(), type) == profile->superUnits.end()) {
                profile->superUnits.push_back(type);
                LogInfo("campaign: %s unlocked", type.c_str());
            }
    if (!profile->HasCompleted(mCampaignMissionId)) profile->completed.push_back(ToLower(mCampaignMissionId));
    mProfiles.Save(*profile);
    LogInfo("campaign: %s completed %s", profile->name.c_str(), mCampaignMissionId.c_str());
}

}  // namespace reborn
