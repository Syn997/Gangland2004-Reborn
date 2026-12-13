// SPDX-License-Identifier: GPL-3.0-or-later
// app/screens/app_player_screens.cpp - the PROFILE and CAMPAIGN tabs of the menu, new profile (see app.h)
//
// Both are drawn on the menu's stage (app_menu_shell.cpp, milestone X): panels in the band, cards in the strip. The
// look follows the original "Select Profile" and map screens, with their artwork:
//   data/user_interface/preplay/profileview/pic_mario.png, pic_angelo.png, pic_romano.png, pic_sonny.png
//                                                                           portraits (64 x 64)
//   .../herobackground.png                                                  the fire behind the boss
//   .../profileclosewindow2.png                                             the x that deletes a profile
//   data/user_interface/functionbar/character_icons_32x32/<type>.png       the super units
//   data/user_interface/preplay/map/map_back.png, map_back_selected.png     chapter cards
//   data/user_interface/preplay/map/arrow-left.png, arrow-right.png         the profile row's arrows
//   data/user_interface/preplay/singleplayer/mapblocked.png                 "LOCKED"
//   data/user_interface/map_selection/conquest/*.png                        chapter pictures (from the levels)
#include "app/app.h"
#include "app/screens/menu_layout.h"

#include "core/localization.h"
#include "core/log.h"
#include "core/original_text.h"
#include "core/strings.h"
#include "game/campaign/hall_of_fame.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace reborn {

namespace {

const UiColor kGold{1.f, 0.78f, 0.32f, 1.f};
const UiColor kText{0.92f, 0.9f, 0.86f, 1.f};
const UiColor kDim{0.65f, 0.63f, 0.6f, 1.f};
const UiColor kCyan{0.15f, 0.77f, 1.f, 1.f};
const UiColor kGreen{0.22f, 1.f, 0.18f, 1.f};
const UiColor kBody{0.37f, 0.78f, 1.f, 1.f};      // the boss's description, as the original's profile view

const char* const kHeadingFont = "impact";
const char* const kBodyFont = "impact";   // fonts.ini [PrePlayMenu] Text = 20 Impact
const std::string kProfileArt = "data/user_interface/preplay/profileview/";
const std::string kMapArt = "data/user_interface/preplay/map/";
const std::string kUnitIcons = "data/user_interface/functionbar/character_icons_32x32/";
const char* const kLockedArt = "data/user_interface/preplay/singleplayer/mapblocked.png";

// the strip's profile cards: three in view between the arrows, the last card creates a profile
constexpr float kProfileCardW = 226, kProfileCardGap = 14, kProfileCardsX = 158;
constexpr int kProfileCardsShown = 3;

std::string Capitalised(std::string text) {
    if (!text.empty()) text[0] = (char)std::toupper((unsigned char)text[0]);
    return text;
}

int BossOf(const Profile& profile) {
    for (int i = 0; i < 4; ++i)
        if (ToUpper(profile.portrait) == text::kBosses[i].id) return i;
    return 0;
}

/// How far a profile is: the conquests and the challenges it won, of how many.
struct ProfileProgress {
    int conquests = 0, conquestCount = 0, challenges = 0, challengeCount = 0;
};

ProfileProgress ProgressOf(const Campaign& campaign, const Profile& profile) {
    ProfileProgress p;
    for (const CampaignMission& m : campaign.Missions()) {
        (m.challenge ? p.challengeCount : p.conquestCount) += 1;
        if (profile.HasCompleted(m.id)) (m.challenge ? p.challenges : p.conquests) += 1;
    }
    return p;
}

/// A slot of the PROFILE tab's "Unlocked super units": the unit a challenge unlocks (its folder in
/// data/maps/challenge/), its icon in data/user_interface/functionbar/character_icons_32x32/ and its Hall of Fame
/// statistic (for the name).
struct SuperUnitSlot {
    std::string type, icon;
    int stat = -1;
    const CampaignMission* mission = nullptr;   // the challenge (null when the campaign has none)
};

std::vector<SuperUnitSlot> SuperUnitSlots(const Campaign& campaign) {
    struct Unit {
        const char* folder;
        const char* type;
    };
    static const Unit kUnits[12] = {{"assassin", "ASSASSIN"},       {"bazooka", "BAZOOKAUNIT"},   {"big_mamma", "STOREMANAGER"},
                                    {"black_widow", "BLACKWIDOW"},  {"bodyguard", "BODYGUARD"},   {"bomber", "BOMBER"},
                                    {"businessman", "BUSINESSMAN"}, {"infiltrator", "INFILTRATOR"}, {"ninja", "NINJA"},
                                    {"sniper", "SNIPER"},           {"super_bouncer", "SUPERBOUNCER"}, {"thief", "THIEF"}};
    auto slotOf = [](const Unit& unit, const CampaignMission* mission) {
        SuperUnitSlot slot;
        slot.type = unit.type;
        slot.icon = ToLower(unit.type);
        // Big Mamma is the store manager; the Hall of Fame keeps her as "BigMamma"
        slot.stat = slot.type == "STOREMANAGER" ? 0x27 : hof::UnitStat(slot.type);
        slot.mission = mission;
        return slot;
    };
    std::vector<const CampaignMission*> challenges;   // in the campaign's order
    for (const CampaignMission& m : campaign.Missions())
        if (m.challenge) challenges.push_back(&m);
    std::stable_sort(challenges.begin(), challenges.end(),
                     [](const CampaignMission* a, const CampaignMission* b) { return a->index < b->index; });
    std::vector<SuperUnitSlot> slots;
    for (const CampaignMission* m : challenges)
        for (const Unit& unit : kUnits)
            if (m->id.find(std::string("/challenge/") + unit.folder + "/") != std::string::npos) slots.push_back(slotOf(unit, m));
    if (slots.empty())
        for (const Unit& unit : kUnits) slots.push_back(slotOf(unit, nullptr));
    return slots;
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
    float lift = 0;
    const bool clicked = mUi->Card(x, y, kProfileCardW, menu::kCardH, selected, true, &lift);
    y += lift;
    if (!profile) {   // the "new profile" card
        mUi->TextCentered(mUi->Font(kHeadingFont, 36), "+", x + kProfileCardW * 0.5f, y + 4, kCyan);
        mUi->TextFit(mUi->Font(kHeadingFont, 17), "CREATE PROFILE", x + 10, y + 52, kProfileCardW - 20, kText, 1.f, true);
        if (clicked) GoTo(Screen::CreateProfile);
        return;
    }
    // like the original cards: "1. Name", portrait, the progress in green
    char heading[64];
    std::snprintf(heading, sizeof(heading), "%d. %s", number, profile->name.c_str());
    mUi->TextFitRaw(mUi->Font(kHeadingFont, 20), heading, x + 14, y + 6, kProfileCardW - (selected ? 52 : 28), selected ? kGreen : kCyan);
    mUi->Draw(mUi->Image(PortraitImage(profile->portrait)), x + 14, y + 34, 44, 44);
    const UiFont* stats = mUi->Font(kHeadingFont, 14);
    const float valueRight = x + kProfileCardW - 14;
    auto stat = [&](const char* label, const std::string& value, float rowY) {
        mUi->TextFit(stats, label, x + 70, rowY, valueRight - x - 70 - mUi->TextWidthRaw(stats, value) - 6, kCyan);
        mUi->TextRaw(stats, value, valueRight - mUi->TextWidthRaw(stats, value), rowY, kGreen);
    };
    const ProfileProgress progress = ProgressOf(mCampaign, *profile);
    stat("Conquests", std::to_string(progress.conquests) + " / " + std::to_string(progress.conquestCount), y + 36);
    stat("Played", profile->lastPlayed.substr(0, 10), y + 56);
    // the selected card's x deletes the profile (the original's profileclosewindow art), after asking
    bool remove = false;
    if (selected) {
        const float bx = x + kProfileCardW - 30, by = y + 6;
        const bool hover = mUi->Pressable(bx, by, 22, 22);
        if (hover) mUi->RoundRect(bx, by, 22, 22, 4, {1, 0.3f, 0.2f, 0.25f});
        mUi->Draw(mUi->Image(kProfileArt + "profileclosewindow2.png"), bx + 3, by + 3, 16, 16,
                  hover ? UiColor{} : UiColor{1, 1, 1, 0.7f});
        if (hover) mUi->TextFit(mUi->Font(kHeadingFont, 13), "Delete profile", x + 70, y + 72, kProfileCardW - 84, {1, 0.45f, 0.35f, 1});
        remove = hover && mUi->Clicked();
    }
    if (remove) {
        const std::string name = profile->name;
        Confirm(TrF("Delete the profile %1 with all its saved games? This cannot be undone.", {name}), [this, name] {
            mProfiles.Delete(name);
            SelectProfile(mProfiles.LastUsed());
            Toast("Profile deleted");
        });
    } else if (clicked) {
        SelectProfile(profile->name);
    }
}

void App::DrawPlayerSelect() {
    // the PROFILE tab: GENERAL - the chosen profile, its super units and its boss in the band; HALL OF FAME - the
    // four tables over all maps; every profile as a card in the strip
    using namespace menu;
    Profile* active = ActiveProfile();
    if (!active) mProfilePage = 0;
    const int sub = DrawMenuShell(MenuTab::Profile, "PROFILE", {"GENERAL", "HALL OF FAME"}, mProfilePage, false, active ? 0u : 2u);
    if (sub >= 0) mProfilePage = sub;
    const UiFont* label = mUi->Font(kHeadingFont, 16);
    std::string tip;   // the hovered super unit, drawn last (over the panels)
    float tipX = 0, tipY = 0;
    if (!active) {
        mUi->Frame(kLeft, kPanelTop, kWidth, 120);
        mUi->TextBox(mUi->Font(kBodyFont, 20), "Create a profile to play the campaign. Your progress and saved games "
                     "are kept with it.", kLeft + 24, kPanelTop + 24, kWidth - 48, kText);
    } else if (mProfilePage == 1) {
        // --- HALL OF FAME: the tables of all the profiles over all the maps they played
        mUi->Frame(kLeft, kPanelTop, kWidth, kPanelBottom - kPanelTop, "Hall of Fame - all maps");
        DrawFameTabs(mProfileFameTab, kLeft + 16, kPanelTop + 18, 440);
        DrawHallOfFame("", mProfileFameTab, kLeft + 16, kPanelTop + 54, kWidth - 32, kPanelBottom - kPanelTop - 62);
    } else {
        // --- the profile: its name, the super units the challenges unlocked, the progress
        const float lx = kLeft, lw = 236;
        mUi->Frame(lx, kPanelTop, lw, 62, "Profile name");
        mUi->RoundRect(lx + 10, kPanelTop + 16, lw - 20, 32, 5, {0, 0, 0, 0.55f});
        mUi->RoundFrame(lx + 10, kPanelTop + 16, lw - 20, 32, 5, 1, {kCyan.r, kCyan.g, kCyan.b, 0.4f});
        mUi->TextFitRaw(mUi->Font(kHeadingFont, 22), active->name, lx + 20, kPanelTop + 19, lw - 40, kGreen);
        const float uy = kPanelTop + 80, uh = kPanelBottom - uy;
        mUi->Frame(lx, uy, lw, uh, "Unlocked super units");
        const std::vector<SuperUnitSlot> slots = SuperUnitSlots(mCampaign);
        for (size_t i = 0; i < slots.size() && i < 12; ++i) {
            const SuperUnitSlot& slot = slots[i];
            const float sx = lx + 26 + (i % 4) * 48, sy = uy + 26 + (i / 4) * 48;
            const bool unlocked = (slot.mission && active->HasCompleted(slot.mission->id)) ||
                                  std::find(active->superUnits.begin(), active->superUnits.end(), slot.type) != active->superUnits.end();
            mUi->RoundRect(sx, sy, 40, 40, 5, unlocked ? UiColor{0.05f, 0.2f, 0.08f, 0.9f} : UiColor{0, 0, 0, 0.55f});
            mUi->RoundFrame(sx, sy, 40, 40, 5, unlocked ? 2.f : 1.f, unlocked ? kGreen : UiColor{0.4f, 0.45f, 0.48f, 0.6f});
            mUi->Draw(mUi->Image(kUnitIcons + slot.icon + ".png"), sx + 4, sy + 4, 32, 32,
                      unlocked ? UiColor{} : UiColor{0.3f, 0.3f, 0.3f, 0.7f});
            if (mUi->Hover(sx, sy, 40, 40)) {
                tip = Tr(hof::UnitName(slot.stat)) + "  -  " +
                      (unlocked ? Tr("unlocked")
                                : slot.mission ? TrF("win challenge %1", {std::to_string(slot.mission->index)}) : Tr("locked"));
                tipX = sx;
                tipY = sy + 44;
            }
        }
        const ProfileProgress progress = ProgressOf(mCampaign, *active);
        auto line = [&](const char* text, int done, int count, float y) {
            const std::string value = std::to_string(done) + " / " + std::to_string(count);
            const float valueW = mUi->TextWidthRaw(label, value);
            mUi->TextFit(label, text, lx + 26, y, lw - 58 - valueW, kCyan);
            mUi->TextRaw(label, value, lx + lw - 26 - valueW, y, kGreen);
        };
        line("Conquests", progress.conquests, progress.conquestCount, uy + 176);
        line("Challenges", progress.challenges, progress.challengeCount, uy + 198);
        static const UiColor kDifficultyEdge[3] = {{0.22f, 1.f, 0.18f, 1}, {1.f, 0.78f, 0.32f, 1}, {1.f, 0.16f, 0.16f, 1}};
        static const char* const kDifficultyLabel[3] = {"Easy campaign", "Normal campaign", "Hard campaign"};
        const int difficulty = std::clamp((int)active->difficulty, 0, 2);
        mUi->Pill(kDifficultyLabel[difficulty], lx + 26, uy + 224, lw - 52, 22, kDifficultyEdge[difficulty], true);

        // --- the boss: the portrait large in front of the original's fire (the original shows a posed 3D figure),
        // the arrows change him (the profile's hero, like the original's profile key Hero)
        const int bossIndex = BossOf(*active);
        const text::BossTexts& boss = text::kBosses[bossIndex];
        const float bx = kLeft + 252, bw = 250, bh = kPanelBottom - kPanelTop;
        mUi->Frame(bx, kPanelTop, bw, bh, "Your boss");
        const float fireW = bw - 32, fireH = bh - 38;
        mUi->Draw(mUi->Image(kProfileArt + "herobackground.png"), bx + 14, kPanelTop + 18, fireW, fireH);
        const float face = fireW * 0.72f;   // the 64 x 64 portrait, standing on the fire's lower edge
        mUi->Draw(mUi->Image(PortraitImage(active->portrait)), bx + 14 + (fireW - face) * 0.5f, kPanelTop + 18 + fireH - face - 14,
                  face, face);
        const UiFont* nameFont = mUi->Font(kHeadingFont, 26);
        mUi->TextRaw(nameFont, OriginalText(boss.name), bx + bw - 26 - mUi->TextWidthRaw(nameFont, OriginalText(boss.name)),
                     kPanelTop + 24, {1.f, 0.35f, 0.12f, 1});
        int step = 0;
        auto arrow = [&](const char* art, float x, int direction) {
            const float y = kPanelTop + 250;
            const bool hover = mUi->Pressable(x, y, 24, 48);
            mUi->Draw(mUi->Image(kMapArt + art), x, y, 22, 48, hover ? kGold : UiColor{});
            if (hover && mUi->Clicked()) step = direction;
        };
        arrow("arrow-left.png", bx + 22, -1);
        arrow("arrow-right.png", bx + bw - 44, +1);
        if (step) {
            active->portrait = ToLower(text::kBosses[(bossIndex + step + 4) % 4].id);
            mProfiles.Save(*active);
        }

        // --- his description and four facts
        const float dx = bx + bw + 16, dw = kRight - dx;
        mUi->Frame(dx, kPanelTop, dw, bh);
        mUi->TextBox(mUi->Font(kBodyFont, 18), OriginalText(boss.description), dx + 20, kPanelTop + 20, dw - 40, kBody, 0.85f, 0, 10);
        const std::pair<uint32_t, uint32_t> facts[] = {{text::kBestWeapon, boss.weapon},
                                                       {text::kPrimarySkill, boss.primary},
                                                       {text::kSecondarySkill, boss.secondary},
                                                       {text::kWeakness, boss.weakness}};
        float fy = kPanelTop + 226;
        for (const auto& [name, value] : facts) {
            mUi->TextFitRaw(label, OriginalText(name), dx + 20, fy, 104, kCyan);
            mUi->TextFitRaw(label, OriginalText(value), dx + 130, fy, dw - 150, kGreen);
            fy += 22;
        }
    }

    // --- the strip: the profiles as cards with arrows; CREATE PROFILE is the last card
    const std::vector<Profile>& profiles = mProfiles.Profiles();
    const int cards = (int)profiles.size() + 1;
    mScroll = std::clamp(mScroll, 0, std::max(0, cards - kProfileCardsShown));
    for (int slot = 0; slot < kProfileCardsShown && mScroll + slot < cards; ++slot) {
        const int i = mScroll + slot;
        const Profile* p = i < (int)profiles.size() ? &profiles[i] : nullptr;
        DrawProfileCard(p, i + 1, kProfileCardsX + slot * (kProfileCardW + kProfileCardGap), kCardY,
                        p && ToLower(p->name) == ToLower(mProfileName));
    }
    auto arrow = [&](const char* art, float x, int step, bool enabled) {
        const bool hover = mUi->Pressable(x, kCardY + 20, 26, 48, enabled);
        mUi->Draw(mUi->Image(kMapArt + art), x, kCardY + 20, 22, 48,
                  !enabled ? UiColor{1, 1, 1, 0.25f} : hover ? kGold : UiColor{});
        if (hover && mUi->Clicked()) mScroll += step;
    };
    arrow("arrow-left.png", kLeft + 6, -1, mScroll > 0);
    arrow("arrow-right.png", kRight - 28, +1, mScroll + kProfileCardsShown < cards);

    if (!tip.empty()) {   // the hovered super unit's name, over everything
        const UiFont* font = mUi->Font(kHeadingFont, 15);
        const float w = mUi->TextWidthRaw(font, tip) + 16;
        mUi->RoundRect(tipX, tipY, w, 24, 5, {0.02f, 0.05f, 0.07f, 0.96f});
        mUi->RoundFrame(tipX, tipY, w, 24, 5, 1, kCyan);
        mUi->TextRaw(font, tip, tipX + 8, tipY + 3, kText);
    }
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
    // a sub-screen of the PROFILE tab: name and difficulty left, the boss's portrait right
    using namespace menu;
    DrawMenuShell(MenuTab::Profile, "CREATE PROFILE");
    const float x = kLeft, y = kPanelTop, w = kWidth, h = kPanelBottom - kPanelTop;
    mUi->Frame(x, y, w, h);
    const UiFont* label = mUi->Font(kHeadingFont, 21);
    const float leftW = 340;

    mUi->Text(label, "NAME", x + 24, y + 18, kCyan);
    const bool caret = std::fmod(mTime, 1.f) < 0.55f;
    mUi->TextField(mNameInput, x + 24, y + 48, leftW, 44, true, caret);

    mUi->Text(label, "DIFFICULTY", x + 24, y + 118, kCyan);
    const int step = mUi->Selector("Difficulty", DifficultyName(mNewDifficulty), x + 24, y + 148, leftW, 40);
    if (step) mNewDifficulty = (Difficulty)(((int)mNewDifficulty + step + 3) % 3);
    const char* explanation = mNewDifficulty == Difficulty::Easy   ? "Your gang takes less damage, enemies go down faster."
                              : mNewDifficulty == Difficulty::Hard ? "Your gang takes more damage, enemies are tougher."
                                                                   : "The game as it was meant to be played.";
    mUi->TextBox(mUi->Font(kHeadingFont, 17), explanation, x + 24, y + 198, leftW, kDim);
    if (!mCreateError.empty())
        mUi->TextBox(mUi->Font(kHeadingFont, 17), mCreateError, x + 24, y + 250, leftW, {1, 0.4f, 0.3f, 1});

    const float rx = x + leftW + 70, rw = x + w - 24 - rx;
    mUi->Text(label, "PORTRAIT", rx, y + 18, kCyan);
    const std::vector<std::string>& portraits = ProfilePortraits();
    const float size = 82, gap = (rw - size * 4) / 3;
    for (size_t i = 0; i < portraits.size(); ++i) {
        const float px = rx + i * (size + gap), py = y + 52;
        const bool chosen = (int)i == mPortraitChoice;
        const bool hover = mUi->Pressable(px, py, size, size);
        mUi->Rect(px - 4, py - 4, size + 8, size + 8, chosen ? kGold : hover ? UiColor{1, 1, 1, 0.35f} : UiColor{0, 0, 0, 0.5f});
        mUi->Draw(mUi->Image(PortraitImage(portraits[i])), px, py, size, size);
        mUi->TextCentered(mUi->Font(kHeadingFont, 17), Capitalised(portraits[i]), px + size * 0.5f, py + size + 8,
                          chosen ? kGold : kDim);
        if (hover && mUi->Clicked()) mPortraitChoice = (int)i;
    }

    // the strip: CANCEL is this screen's BACK, CREATE its primary action
    if (mUi->Button("CANCEL", kLeft, kButtonY, 144, kButtonH)) GoBack();
    if (mUi->PrimaryButton("CREATE", kPrimaryX, kPrimaryY, kPrimaryW, kPrimaryH, !Trim(mNameInput).empty())) CreateProfileFromInput();
}

// ------------------------------------------------------------------------------------------ campaign

void App::DrawCampaign() {
    // the CAMPAIGN tab: the districts as sub-tabs, their chapters as cards, the chosen chapter's picture and story in
    // the band; difficulty, CONTINUE, LOAD GAME and PLAY in the strip
    using namespace menu;
    const std::vector<CampaignMission>& missions = mCampaign.Missions();
    const std::vector<std::string> areas = mCampaign.Areas();
    std::vector<std::string> areaTabs;
    for (const std::string& area : areas) areaTabs.push_back(ToUpper(Tr(area)));
    mSelectedArea = std::clamp(mSelectedArea, 0, std::max(0, (int)areas.size() - 1));
    const int clickedArea = DrawMenuShell(MenuTab::Campaign, "CAMPAIGN", areaTabs, mSelectedArea);
    const UiFont* small = mUi->Font(kHeadingFont, 17);
    Profile* profile = ActiveProfile();
    if (!profile || missions.empty()) {
        mUi->Frame(kLeft, kPanelTop, kWidth, 120);
        mUi->TextBox(mUi->Font(kBodyFont, 20), !profile ? "Create a profile to play the campaign. Your progress and saved games "
                                                          "are kept with it."
                                                        : "The campaign maps were not found in the game files.",
                     kLeft + 24, kPanelTop + 24, kWidth - 48, kText);
        if (!profile && mUi->PrimaryButton("CREATE PROFILE", kPrimaryX - 60, kPrimaryY, kPrimaryW + 60, kPrimaryH))
            GoTo(Screen::CreateProfile);
        return;
    }
    if (clickedArea >= 0) {   // a district: its first chapter
        mSelectedArea = clickedArea;
        for (const CampaignMission& m : missions)
            if (m.area == areas[clickedArea]) {
                mSelectedMission = m.number - 1;
                break;
            }
    }

    // --- the district's chapters as cards; the challenges' tab has twelve: two rows
    std::vector<const CampaignMission*> chapters;
    for (const CampaignMission& m : missions)
        if (m.area == areas[mSelectedArea]) chapters.push_back(&m);
    const int perRow = std::max(1, std::min(6, (int)chapters.size()));
    const int rows = ((int)chapters.size() + perRow - 1) / perRow;
    constexpr float kChapterW = 120, kChapterGap = 12, kPictureH = 60, kRowStep = 84;
    const float firstY = rows > 1 ? kPanelTop - 10 : kPanelTop - 6;
    int cardIndex = 0;
    for (const CampaignMission* m : chapters) {
        const float cx = kLeft + (cardIndex % perRow) * (kChapterW + kChapterGap);
        float cy = firstY + (float)(cardIndex / perRow) * kRowStep;
        ++cardIndex;
        const bool selected = m->number - 1 == mSelectedMission;
        const bool unlocked = mCampaign.Unlocked(*m, *profile);
        const bool hover = mUi->Pressable(cx, cy, kChapterW, kPictureH + 20);
        if (hover) cy -= 2;   // a card under the mouse rises
        mUi->Draw(mUi->Image(kMapArt + (selected || hover ? "map_back_selected.png" : "map_back.png")), cx - 4, cy - 4,
                  kChapterW + 8, kPictureH + 8);
        const UiColor tint = unlocked ? UiColor{} : UiColor{0.45f, 0.45f, 0.45f, 1};
        mUi->Draw(mUi->Image(m->cardImage), cx + 3, cy + 3, kChapterW - 6, kPictureH - 6, tint);
        const UiFont* stamp = mUi->Font(kHeadingFont, 13);
        if (profile->HasCompleted(m->id)) {
            mUi->Rect(cx + 3, cy + kPictureH - 19, kChapterW - 6, 16, {0, 0, 0, 0.65f});
            mUi->TextFit(stamp, "COMPLETED", cx + 4, cy + kPictureH - 19, kChapterW - 8, kGreen, 1.f, true);
        } else if (m->Available() && !unlocked) {
            mUi->Draw(mUi->Image(kLockedArt), cx + 14, cy + 8, kChapterW - 28, kPictureH - 16);
        } else if (!m->Available()) {
            mUi->Rect(cx + 3, cy + kPictureH - 19, kChapterW - 6, 16, {0, 0, 0, 0.65f});
            mUi->TextFit(stamp, "COMING SOON", cx + 4, cy + kPictureH - 19, kChapterW - 8, kDim, 1.f, true);
        }
        const std::string caption = std::to_string(m->index) + ". " + Tr(m->name);
        mUi->TextFitRaw(mUi->Font(kHeadingFont, 14), caption, cx - 4, cy + kPictureH + 4, kChapterW + 8,
                        selected ? kGold : unlocked ? kText : kDim, 1.f, true);
        if (hover && mUi->Clicked()) mSelectedMission = m->number - 1;
    }

    // --- the chosen chapter: its prologue picture and story
    mSelectedMission = std::clamp(mSelectedMission, 0, (int)missions.size() - 1);
    const CampaignMission& m = missions[mSelectedMission];
    const float dy = firstY + rows * kRowStep + 10, dh = kPanelBottom + 4 - dy;
    mUi->Frame(kLeft, dy, kWidth, dh);
    const float picH = dh - 32, picW = picH * 4.f / 3.f;
    if (const UiImage* splash = m.splashImage.empty() ? nullptr : mUi->Image(m.splashImage))
        mUi->Draw(splash, kLeft + 16, dy + 16, picW, picH, {}, 0, 0, 1, 768.f / 1024.f);
    else
        mUi->Rect(kLeft + 16, dy + 16, picW, picH, {0, 0, 0, 0.6f});
    const float tx = kLeft + 16 + picW + 20, tw = kRight - 20 - tx;
    const std::string kind = TrF(m.challenge ? "CHALLENGE %1  -  %2" : "CONQUEST %1  -  %2", {std::to_string(m.index), ToUpper(Tr(m.area))});
    mUi->TextRaw(mUi->Font(kHeadingFont, 15), kind, tx, dy + 16, kCyan);
    mUi->TextFit(mUi->Font(kHeadingFont, 30), m.name, tx, dy + 36, tw, kGold);
    const UiFont* body = mUi->Font(kBodyFont, 18);
    const float lineH = 19, storyY = dy + 80, stateY = dy + dh - 36;
    mUi->TextBox(body, m.text, tx, storyY, tw, kText, 0.85f, lineH, std::max(1, (int)((stateY - 6 - storyY) / lineH)));
    const bool unlocked = mCampaign.Unlocked(m, *profile);
    const bool completed = profile->HasCompleted(m.id);
    const char* state = completed     ? "Completed - play it again any time."
                        : unlocked    ? "Ready."
                        : m.Available() ? "Locked - complete the previous chapter first."
                                        : "This chapter is not rebuilt for Reborn yet.";
    mUi->Text(small, state, tx, stateY, unlocked ? kGreen : kDim);

    // --- the strip: difficulty, CONTINUE (the newest save), LOAD GAME, PLAY
    mUi->Frame(kLeft, kCardY, 190, kCardH);
    static const UiColor kDifficultyEdge[3] = {{0.22f, 1.f, 0.18f, 1}, {1.f, 0.78f, 0.32f, 1}, {1.f, 0.16f, 0.16f, 1}};
    static const char* const kDifficultyLabel[3] = {"Easy campaign", "Normal campaign", "Hard campaign"};
    for (int d = 0; d < 3; ++d)
        if (mUi->Pill(kDifficultyLabel[d], kLeft + 14, kCardY + 6 + d * 26, 162, 22, kDifficultyEdge[d], (int)profile->difficulty == d)) {
            profile->difficulty = (Difficulty)d;
            mProfiles.Save(*profile);
        }

    const float cx = kLeft + 204, cw = 300;
    const SaveInfo* newest = mSaves.empty() ? nullptr : &mSaves.front();
    float lift = 0;
    if (mUi->Card(cx, kCardY, cw, kCardH, false, newest != nullptr, &lift) && newest) LoadSavedGame(newest->path);
    const float cy = kCardY + lift;
    const UiImage* thumb = newest ? mUi->ImageFile(newest->thumbnail) : nullptr;
    if (thumb) mUi->Draw(thumb, cx + 10, cy + 12, 86, 64);
    else mUi->Rect(cx + 10, cy + 12, 86, 64, {0.1f, 0.12f, 0.13f, 1});
    mUi->Text(mUi->Font(kHeadingFont, 15), "CONTINUE", cx + 108, cy + 10, newest ? kCyan : kDim);
    if (newest) {
        mUi->TextFitRaw(mUi->Font(kHeadingFont, 17), newest->title, cx + 108, cy + 32, cw - 120, kGreen);
        mUi->TextRaw(mUi->Font(kHeadingFont, 14), newest->created.substr(0, 16), cx + 108, cy + 56, kDim);
    } else {
        mUi->TextFit(mUi->Font(kHeadingFont, 15), "No saved game yet.", cx + 108, cy + 34, cw - 120, kDim);
    }

    if (mUi->Button("LOAD GAME", kLeft + 518, kButtonY, 104, kButtonH)) GoTo(Screen::LoadGame);
    if (mUi->PrimaryButton(completed ? "PLAY AGAIN" : "PLAY", kPrimaryX, kPrimaryY, kPrimaryW, kPrimaryH, unlocked))
        StartCampaignMission(m);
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
