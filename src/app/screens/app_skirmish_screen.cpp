// SPDX-License-Identifier: GPL-3.0-or-later
// app/screens/app_skirmish_screen.cpp - the FREE MODE tab: SKIRMISH (milestone 10.2, milestone X, see app.h)
//
// The original's single player SKIRMISH (main menu 0x458d20, map window 0x45e420, lobby 0x45d850 / 0x41e4c0): one
// of the multiplayer conquest maps against computer families. The map list comes from data/maps/multiplayer.ini
// (game/campaign/scenario.h SkirmishMaps), each slot of the map ([Logic] NumPlayers) is you or a computer family -
// "Weak / Local / Normal / Hard Computer" or "NO CPU" - and you choose your boss, one of the four brothers, with
// the profile view's texts (0x46da40). The boss is the profile's hero, like the original's profile key Hero.
//
// Milestone X puts it on the menu's stage as three numbered panels: 1 MAP (the lobby picture with arrows, the
// districts as chips, the district's maps), 2 FAMILIES (you and your boss, the computer families, and a help area at
// the foot where the hovered boss, map or slot is explained - nothing covers the map), 3 RULES (Victory; milestone
// U's settings join under the SANDBOX sub-tab). The strip shows the map's Hall of Fame in short; a click shows the
// four full tables instead of the panels. LOAD lists the saved FREE MODE games.
//
// Artwork of the original:
//   data/user_interface/preplay/map/arrow-left.png, arrow-right.png                  the arrows
//   data/user_interface/preplay/profileview/pic_*.png, herobackground.png            the boss
#include "app/app.h"
#include "app/screens/menu_layout.h"

#include "core/localization.h"
#include "core/log.h"
#include "core/original_text.h"
#include "core/strings.h"
#include "game/campaign/hall_of_fame.h"

#include <algorithm>
#include <cstdio>

namespace reborn {

namespace {

const UiColor kGold{1.f, 0.78f, 0.32f, 1.f};
const UiColor kText{0.92f, 0.9f, 0.86f, 1.f};
const UiColor kDim{0.65f, 0.63f, 0.6f, 1.f};
const UiColor kCyan{0.35f, 0.9f, 1.f, 1.f};
const UiColor kGreen{0.22f, 1.f, 0.18f, 1.f};

const char* const kFont = "impact";
const std::string kMapArt = "data/user_interface/preplay/map/";
const std::string kProfileArt = "data/user_interface/preplay/profileview/";

/// The slot names of the original's lobby by AI level (0x41db00): 0 NO CPU, 1 weak ... 4 hard.
std::string SlotName(int level) {
    static const uint32_t kNames[] = {text::kSlotNoCpu, text::kSlotWeak, text::kSlotLocal, text::kSlotNormal,
                                      text::kSlotHard};
    return OriginalText(kNames[std::clamp(level, 0, 4)]);
}

int BossIndex(const std::string& portrait) {
    for (int i = 0; i < 4; ++i)
        if (ToUpper(portrait) == text::kBosses[i].id) return i;
    return 0;
}

/// A row "<  value  >" over its whole width: -1 / +1 when the left / right half was clicked.
int Cycler(Ui& ui, const std::string& value, float x, float y, float w, float h) {
    const bool hover = ui.Pressable(x, y, w, h);
    ui.Rect(x, y, w, h, hover ? UiColor{1, 1, 1, 0.09f} : UiColor{0, 0, 0, 0.35f});
    const float aw = h * 0.42f;
    const bool left = hover && ui.MouseX() < x + w * 0.5f;
    const UiColor lit{1, 0.85f, 0.4f, 1};
    ui.Draw(ui.Image(kMapArt + "arrow-left.png"), x + 4, y + h * 0.1f, aw, h * 0.8f, hover && left ? lit : UiColor{});
    ui.Draw(ui.Image(kMapArt + "arrow-right.png"), x + w - 4 - aw, y + h * 0.1f, aw, h * 0.8f,
            hover && !left ? lit : UiColor{});
    const UiFont* font = ui.Font(kFont, 19);
    ui.TextCentered(font, value, x + w * 0.5f, y + (h - 19 * 1.15f) * 0.5f, {1, 0.82f, 0.38f, 1});
    if (!hover || !ui.Clicked()) return 0;
    return left ? -1 : 1;
}

}  // namespace

void App::OpenSkirmish() {
    if (mSkirmishMaps.empty()) mSkirmishMaps = SkirmishMaps();
    if (const Profile* profile = ActiveProfile()) mSkirmishBoss = BossIndex(profile->portrait);
    mSkirmishMap = std::clamp(mSkirmishMap, 0, std::max(0, (int)mSkirmishMaps.size() - 1));
    mSkirmishSlots.clear();   // filled for the map below
    GoTo(Screen::Skirmish);
}

void App::StartSkirmish() {
    if (mSkirmishMap >= (int)mSkirmishMaps.size()) return;
    const Profile* profile = ActiveProfile();
    Scenario s = MakeSkirmishScenario(mSkirmishMaps[mSkirmishMap], profile ? profile->name : std::string(),
                                      text::kBosses[mSkirmishBoss].id, mSkirmishSlots, mSkirmishVictory);
    if (profile && !profile->superUnits.empty()) {   // the challenges' super units (world.getunlockedsuperunits)
        std::string units;
        for (const std::string& type : profile->superUnits) units += (units.empty() ? "" : ",") + type;
        IniFile unlocked;
        unlocked.Parse("[Conquest]\nSuperUnits = " + units + "\n");
        s.ini = OverlayIni(unlocked, s.ini);
    }
    LogInfo("skirmish: %s as %s", mSkirmishMaps[mSkirmishMap].level.c_str(), text::kBosses[mSkirmishBoss].id);
    mCampaignMissionId.clear();
    StartScenario(s);
}

void App::DrawSkirmish() {
    // the FREE MODE tab (milestone X): three numbered panels - 1 the map, 2 the families, 3 the rules - and in the
    // strip the map's Hall of Fame in short (a click shows the four full tables instead of the panels), LOAD, START
    using namespace menu;
    DrawMenuShell(MenuTab::FreeMode, "FREE MODE", {OriginalText(text::kSkirmish), "SANDBOX"}, 0, false, 1u << 1);   // SANDBOX: U.1
    Profile* profile = ActiveProfile();
    const UiFont* small = mUi->Font(kFont, 17);
    const UiFont* label = mUi->Font(kFont, 16);
    if (mSkirmishMaps.empty()) {
        mUi->Text(small, "The multiplayer maps were not found in the game files.", kLeft, kPanelTop, kText);
        return;
    }
    const int mapCount = (int)mSkirmishMaps.size();
    mSkirmishMap = std::clamp(mSkirmishMap, 0, mapCount - 1);
    const SkirmishMap& map = mSkirmishMaps[mSkirmishMap];
    // the computer slots of the map, "Normal Computer" each like the original's AutoAddComputerSlots
    const int computerSlots = map.numPlayers - 1;
    if ((int)mSkirmishSlots.size() != computerSlots) mSkirmishSlots.assign(computerSlots, 3);
    const bool anyComputer = std::any_of(mSkirmishSlots.begin(), mSkirmishSlots.end(), [](int l) { return l > 0; });
    const float panelH = kPanelBottom - kPanelTop;
    std::string help;   // the hovered thing's explanation, shown in panel 2's help area

    if (mFameTab >= 0) {
        // --- the four full tables instead of the three panels
        mUi->Frame(kLeft, kPanelTop, kWidth, panelH, "Hall of Fame");
        DrawFameTabs(mFameTab, kLeft + 16, kPanelTop + 18, 440);
        mUi->TextFitRaw(mUi->Font(kFont, 22), map.name, kLeft + 476, kPanelTop + 18, kWidth - 492, kGold);
        DrawHallOfFame(map.level, mFameTab, kLeft + 16, kPanelTop + 54, kWidth - 32, panelH - 62);
    } else {
        // --- 1 MAP: the lobby picture with arrows, its name, the district chips and the district's maps
        const float ax = kLeft, aw = 270;
        mUi->Frame(ax, kPanelTop, aw, panelH, "1  Map");
        const float picW = 206, picH = 103, picX = ax + 32, picY = kPanelTop + 22;
        if (const UiImage* picture = map.image.empty() ? nullptr : mUi->Image(map.image))
            mUi->Draw(picture, picX, picY, picW, picH);
        if (mUi->Hover(picX, picY, picW, picH)) {
            help = map.story;
            for (size_t p; (p = help.find("\\n")) != std::string::npos;) help.replace(p, 2, " ");
        }
        auto arrow = [&](const char* art, float x, int step) {
            const float y = picY + picH * 0.5f - 15;
            const bool hover = mUi->Pressable(x, y, 16, 30);
            mUi->Draw(mUi->Image(kMapArt + art), x, y, 14, 30, hover ? kGold : UiColor{});
            if (hover && mUi->Clicked()) mSkirmishMap = (mSkirmishMap + step + mapCount) % mapCount;
        };
        arrow("arrow-left.png", ax + 10, -1);
        arrow("arrow-right.png", ax + aw - 24, +1);
        mUi->TextFitRaw(mUi->Font(kFont, 22), map.name, ax + 16, kPanelTop + 132, aw - 32, kGold);
        mUi->TextFitRaw(label, TrF("%1  -  %2 families", {Tr(map.setup.empty() ? map.area : map.setup), std::to_string(map.numPlayers)}),
                     ax + 16, kPanelTop + 160, aw - 32, kCyan);
        // the districts as chips: a click picks the district's first map
        std::vector<std::string> areas;
        for (const SkirmishMap& m : mSkirmishMaps)
            if (std::find(areas.begin(), areas.end(), m.area) == areas.end()) areas.push_back(m.area);
        const UiFont* chipFont = mUi->Font(kFont, 12);
        float chipsW = 0;
        for (const std::string& area : areas) chipsW += mUi->TextWidthRaw(chipFont, ToUpper(Tr(area))) + 12 + 5;
        const float chipFit = std::min(1.f, (aw - 32 + 5) / std::max(1.f, chipsW));
        float cx = ax + 16;
        for (const std::string& area : areas) {
            const std::string text = ToUpper(Tr(area));
            const float w = (mUi->TextWidthRaw(chipFont, text) + 12 + 5) * chipFit - 5;
            const bool on = area == map.area, hover = mUi->Pressable(cx, kPanelTop + 188, w, 18);
            mUi->RoundRect(cx, kPanelTop + 188, w, 18, 4, on ? UiColor{0.12f, 0.5f, 0.68f, 1} : hover ? UiColor{0.3f, 0.38f, 0.42f, 1}
                                                                                                    : UiColor{0.21f, 0.26f, 0.29f, 1});
            mUi->TextFitRaw(chipFont, text, cx + 3, kPanelTop + 190, w - 6, on ? kText : UiColor{0.62f, 0.69f, 0.73f, 1}, 1.f, true);
            if (hover && mUi->Clicked() && !on)
                for (int i = 0; i < mapCount; ++i)
                    if (mSkirmishMaps[i].area == area) {
                        mSkirmishMap = i;
                        break;
                    }
            cx += w + 5;
        }
        // the district's maps; the list follows a map picked by the arrows or a chip
        std::vector<int> rows;
        for (int i = 0; i < mapCount; ++i)
            if (mSkirmishMaps[i].area == map.area) rows.push_back(i);
        const float listY = kPanelTop + 214, rowH = 26;
        const int visible = (int)((kPanelBottom - 8 - listY) / rowH);
        const int at = (int)(std::find(rows.begin(), rows.end(), mSkirmishMap) - rows.begin());
        if (mSkirmishListMap != mSkirmishMap) {
            mSkirmishListMap = mSkirmishMap;
            if (at < mSkirmishScroll || at >= mSkirmishScroll + visible) mSkirmishScroll = at - visible / 2;
        }
        if (mUi->Hover(ax, listY, aw, visible * rowH)) mSkirmishScroll -= (int)mWheel;
        mSkirmishScroll = std::clamp(mSkirmishScroll, 0, std::max(0, (int)rows.size() - visible));
        for (int r = 0; r < visible && mSkirmishScroll + r < (int)rows.size(); ++r) {
            const SkirmishMap& m = mSkirmishMaps[rows[mSkirmishScroll + r]];
            const std::string text = m.name + "  (" + std::to_string(m.numPlayers) + ")" +
                                     (m.setup.empty() || m.setup == map.setup ? "" : "  -  " + Tr(m.setup));
            if (mUi->ListItem(text, ax + 10, listY + r * rowH, aw - 24, rowH - 2, rows[mSkirmishScroll + r] == mSkirmishMap))
                mSkirmishMap = rows[mSkirmishScroll + r];
        }

        // --- 2 FAMILIES: you and your boss, the computer families, the help area at the foot
        const float fx = kLeft + 284, fw = 240;
        mUi->Frame(fx, kPanelTop, fw, panelH, "2  Families");
        const text::BossTexts& boss = text::kBosses[mSkirmishBoss];
        const float bx = fx + 14, by = kPanelTop + 20;
        mUi->Draw(mUi->Image(kProfileArt + "herobackground.png"), bx, by, 64, 64);
        mUi->Draw(mUi->Image(PortraitImage(ToLower(boss.id))), bx + 8, by + 8, 48, 48);
        mUi->TextFitRaw(mUi->Font(kFont, 20), profile ? profile->name : OriginalText(text::kSelectedBoss), bx + 76, by, fw - 104, kGold);
        // < boss > to change him (stored as the profile's hero like the original's profile key Hero)
        if (const int step = Cycler(*mUi, OriginalText(boss.name), bx + 76, by + 30, fw - 104, 30)) {
            mSkirmishBoss = (mSkirmishBoss + step + 4) % 4;
            if (profile) {
                profile->portrait = ToLower(text::kBosses[mSkirmishBoss].id);
                mProfiles.Save(*profile);
            }
        }
        if (mUi->Hover(bx, by, fw - 28, 64)) help = OriginalText(boss.description);
        float sy = kPanelTop + 104;
        mUi->Text(label, "Computer families", bx, sy, kCyan);
        sy += 26;
        const float slotStep = computerSlots > 4 ? 30.f : 34.f;
        for (int i = 0; i < computerSlots; ++i) {
            const int level = mSkirmishSlots[i];
            mUi->TextRaw(small, std::to_string(i + 2) + ".", bx, sy + 6, kDim);
            if (const int change = Cycler(*mUi, SlotName(level), bx + 22, sy, fw - 50, slotStep - 4))
                mSkirmishSlots[i] = (level + change + 5) % 5;
            if (mUi->Hover(bx, sy, fw - 28, slotStep - 4))
                help = Tr("How strong this computer family plays, from weak to hard. NO CPU leaves its place empty.");
            sy += slotStep;
        }
        // the help area: the hovered boss, map or setting; else the boss's four facts
        const float hy = std::max(kPanelTop + 244.f, sy + 8), hh = kPanelBottom - 10 - hy;
        mUi->Rect(bx, hy - 6, fw - 28, 1, {kCyan.r, kCyan.g, kCyan.b, 0.3f});
        const UiFont* helpFont = mUi->Font(kFont, 14);
        if (!anyComputer) {
            mUi->TextBox(helpFont, "Choose at least one computer family.", bx, hy, fw - 28, {1, 0.4f, 0.3f, 1});
        } else if (!help.empty()) {
            mUi->TextBox(helpFont, help, bx, hy, fw - 28, kText, 1.f, 16, std::max(1, (int)(hh / 16)));
        } else {
            const std::pair<uint32_t, uint32_t> facts[] = {{text::kBestWeapon, boss.weapon},
                                                           {text::kPrimarySkill, boss.primary},
                                                           {text::kSecondarySkill, boss.secondary},
                                                           {text::kWeakness, boss.weakness}};
            float y = hy;
            for (const auto& [name, value] : facts) {
                if (y + 16 > kPanelBottom - 8) break;
                mUi->TextFitRaw(helpFont, OriginalText(name), bx, y, 92, kDim);
                mUi->TextFitRaw(helpFont, OriginalText(value), bx + 96, y, fw - 124, kText);
                y += 18;
            }
        }

        // --- 3 RULES: how the game ends (Reborn's option: the original always plays to the last family); milestone
        // U's settings join here under the SANDBOX sub-tab
        const float rx = kLeft + 538, rw = kRight - rx;
        mUi->Frame(rx, kPanelTop, rw, panelH, "3  Rules");
        static const char* const kVictory[3] = {"Defeat all bosses", "Endless", "No winner"};
        static const char* const kVictoryHelp[3] = {
            "The last family standing wins.",
            "Beaten families are out, but the game never ends - play on after the last rival is gone.",
            "Nobody wins or loses: families stay in the game even when their capo dies."};
        mUi->Text(label, "Victory", rx + 14, kPanelTop + 20, kCyan);
        if (const int change = Cycler(*mUi, Tr(kVictory[mSkirmishVictory]), rx + 14, kPanelTop + 42, rw - 28, 30))
            mSkirmishVictory = (mSkirmishVictory + change + 3) % 3;
        mUi->TextBox(helpFont, kVictoryHelp[mSkirmishVictory], rx + 14, kPanelTop + 82, rw - 28, kDim, 1.f, 16, 4);
        mUi->TextBox(helpFont, "More rules come with the SANDBOX: start money, police, weather, goals.", rx + 14,
                     kPanelBottom - 60, rw - 28, {0.45f, 0.5f, 0.53f, 1}, 1.f, 16, 3);
    }

    // --- the strip: the map's Hall of Fame in short (click: the full tables), LOAD, START
    const float hw = 440;
    const bool fameHover = mUi->Pressable(kLeft, kCardY, hw, kCardH);
    mUi->Frame(kLeft, kCardY, hw, kCardH, "Hall of Fame - this map");
    if (fameHover) mUi->RoundFrame(kLeft, kCardY, hw, kCardH, 8, 2, {kGold.r, kGold.g, kGold.b, 0.6f});
    struct Short {
        uint32_t title;
        int stat;
        bool cash;
    };
    static const Short kShort[4] = {{text::kFameVictories, hof::kVictories, false},
                                    {text::kFameCashPeak, hof::kCashPeak, true},
                                    {text::kFameBossKills, hof::kBossKills, false},
                                    {text::kFameTakeOversPeak, hof::kTakeOversPeak, false}};
    const UiFont* fameFont = mUi->Font(kFont, 15);
    for (int i = 0; i < 4; ++i) {
        const float x = kLeft + 16 + (i / 2) * 214, y = kCardY + 18 + (i % 2) * 22;
        mUi->TextFitRaw(fameFont, OriginalText(kShort[i].title), x, y, 122, kCyan);
        const std::vector<hof::Entry> best = hof::Table(mProfiles, map.level, kShort[i].stat);
        const std::string value = best.empty() ? OriginalText(text::kFameNobody)
                                               : best[0].profile + "  " + (kShort[i].cash ? "$" : "") + std::to_string(best[0].value);
        mUi->TextFitRaw(fameFont, value, x + 126, y, 82, best.empty() ? kDim : kGreen);
    }
    mUi->TextFit(mUi->Font(kFont, 12), mFameTab >= 0 ? "click to show the three panels again" : "click for the four full tables",
                 kLeft + 16, kCardY + 64, hw - 32, kDim);
    if (fameHover && mUi->Clicked()) mFameTab = mFameTab >= 0 ? -1 : 0;
    if (mUi->Button("Load free mode game", kLeft + 454, kButtonY, 168, kButtonH)) GoTo(Screen::LoadGame);
    if (mUi->PrimaryButton("START", kPrimaryX, kPrimaryY, kPrimaryW, kPrimaryH, anyComputer)) StartSkirmish();
}

void App::DrawFameTabs(int& tab, float x, float y, float w) {
    // the original lobby's four tabs (0x42f4f0) as chips
    const UiFont* font = mUi->Font(kFont, 16);
    const float tabW = w / 4.f;
    for (int t = 0; t < 4; ++t) {
        const float bx = x + t * tabW;
        const bool on = tab == t, hover = mUi->Pressable(bx, y, tabW - 6, 26);
        mUi->RoundRect(bx, y, tabW - 6, 26, 5, on ? UiColor{1, 0.82f, 0.3f, 0.25f} : hover ? UiColor{1, 1, 1, 0.1f} : UiColor{0, 0, 0, 0.45f});
        mUi->RoundFrame(bx, y, tabW - 6, 26, 5, 1, on ? kGold : UiColor{kCyan.r, kCyan.g, kCyan.b, 0.35f});
        mUi->TextFitRaw(font, OriginalText(text::kFameTabs[t]), bx + 6, y + 3, tabW - 18, on ? kGold : hover ? kText : kDim, 1.f, true);
        if (hover && mUi->Clicked()) tab = t;
    }
}

void App::DrawHallOfFame(const std::string& map, int tab, float x, float y, float w, float h) {
    // the tables of all the profiles of this computer for the map, or over all maps (game/campaign/hall_of_fame.h)
    const UiFont* title = mUi->Font(kFont, 17);
    const UiFont* head = mUi->Font(kFont, 13);
    const UiFont* row = mUi->Font(kFont, 15);
    const std::string nobody = OriginalText(text::kFameNobody);
    auto fit = [&](const UiFont* font, const std::string& t, float width) {
        return std::min(1.f, width / std::max(1.f, mUi->TextWidthRaw(font, t)));
    };
    auto cell = [&](const UiFont* font, const std::string& t, float cx, float cy, float width, UiColor color) {
        mUi->TextRaw(font, t, cx, cy, color, fit(font, t, width));
    };
    auto money = [](int v) { return "$" + std::to_string(v); };
    // COMBAT / BUSINESS: four tables RANK NAME <value> GAMES (0x43b750 / 0x430880)
    struct Table {
        uint32_t title, valueHead;
        int stat;
        bool cash;
    };
    auto tables = [&](const Table (&list)[4]) {
        const float cw = (w - 12) / 2, ch = std::min(h / 2, 112.f);
        for (int i = 0; i < 4; ++i) {
            const Table& t = list[i];
            const float cx = x + (i % 2) * (cw + 12), cy = y + (i / 2) * ch;
            cell(title, OriginalText(t.title), cx, cy, cw, kGold);
            const float valueW = std::clamp(cw * 0.22f, 42.f, 90.f);   // wider tables: room for "$48200"
            const float c0 = cx, c1 = cx + 30, c3 = cx + cw - 44, c2 = c3 - valueW - 6;
            cell(head, OriginalText(text::kFameRank), c0, cy + 22, 28, kCyan);
            cell(head, OriginalText(text::kFameName), c1, cy + 22, c2 - c1 - 4, kCyan);
            cell(head, OriginalText(t.valueHead), c2, cy + 22, valueW, kCyan);
            cell(head, OriginalText(text::kFameGames), c3, cy + 22, 44, kCyan);
            const std::vector<hof::Entry> entries = hof::Table(mProfiles, map, t.stat);
            for (size_t r = 0; r < 4; ++r) {
                const float ry = cy + 38 + r * 17;
                cell(row, std::to_string(r + 1) + ".", c0, ry, 28, kDim);
                if (r >= entries.size()) {
                    cell(row, nobody, c1, ry, 20, kDim);
                    continue;
                }
                const hof::Entry& e = entries[r];
                const bool you = ActiveProfile() && ActiveProfile()->name == e.profile;
                cell(row, e.profile, c1, ry, c2 - c1 - 4, you ? kGold : kText);
                cell(row, t.cash ? money(e.value) : std::to_string(e.value), c2, ry, valueW, kText);
                cell(row, std::to_string(e.games), c3, ry, 44, kText);
            }
        }
    };
    switch (tab) {
    case 0: {
        static const Table kCombat[4] = {{text::kFameVictories, text::kFameWins, hof::kVictories, false},
                                         {text::kFameEnemyKills, text::kFameKills, hof::kEnemyKills, false},
                                         {text::kFameUnderbossKills, text::kFameKills, hof::kUnderbossKills, false},
                                         {text::kFameBossKills, text::kFameKills, hof::kBossKills, false}};
        tables(kCombat);
        break;
    }
    case 2: {
        static const Table kBusiness[4] = {{text::kFameCashPeak, text::kFameCash, hof::kCashPeak, true},
                                           {text::kFameTakeOversPeak, text::kFameTakeOvers, hof::kTakeOversPeak, false},
                                           {text::kFameIcm, text::kFameCompleted, hof::kIcmOffers, false},
                                           {text::kFameContracts, text::kFameCompleted, hof::kContracts, false}};
        tables(kBusiness);
        break;
    }
    case 1: {
        // KILLS'N'SKILLS (0x435330 / 0x435910): the best man of each unit type and whose he was
        static const int kFamily[] = {10, 0xb, 0xc, 0xd, 0xe, 0xf, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17};
        static const int kSuper[] = {0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x2b, 0x2c, 0x2d, 0x2e, 0x2f, 0x30, 0x31, 0x32};
        const float cw = (w - 12) / 2;
        const float step = std::min(16.f, (h - 26) / 14.f);
        const UiFont* unit = mUi->Font(kFont, 13);
        for (int column = 0; column < 2; ++column) {
            const float cx = x + column * (cw + 12);
            cell(title, OriginalText(column == 0 ? text::kFameFamilyUnits : text::kFameSuperUnits), cx, y, cw, kGold);
            const int* stats = column == 0 ? kFamily : kSuper;
            for (int r = 0; r < 14; ++r) {
                const int stat = stats[r];
                const float ry = y + 24 + r * step;
                cell(unit, Tr(hof::UnitName(stat)), cx, ry, cw * 0.5f, kDim);
                const std::vector<hof::Entry> best = hof::Table(mProfiles, map, stat);
                if (best.empty()) {
                    cell(unit, nobody, cx + cw * 0.53f, ry, 20, kDim);
                    continue;
                }
                const bool seduces = stat == 0x10 || stat == 0x11 || stat == 0x29;
                cell(unit, best[0].profile, cx + cw * 0.53f, ry, cw * 0.24f, kText);
                cell(unit, std::to_string(best[0].value) + " " + OriginalText(seduces ? text::kFameSeductions : text::kFameUnitKills),
                     cx + cw * 0.79f, ry, cw * 0.21f, kText);
            }
        }
        break;
    }
    case 3: {
        // HALL OF SHAME (0x43a300): the worst of all the profiles on each line
        const float step = std::min(24.f, h / 9.f);
        for (int r = 0; r < 9; ++r) {
            const int stat = hof::kCiviliansKilled + r;
            const float ry = y + r * step;
            cell(title, OriginalText(text::kFameShame[r]), x, ry, w * 0.48f, kDim);
            const std::vector<hof::Entry> worst = hof::Table(mProfiles, map, stat);
            if (worst.empty()) {
                cell(row, nobody, x + w * 0.5f, ry + 2, 20, kDim);
                continue;
            }
            std::string value = std::to_string(worst[0].value);
            if (stat == hof::kFastestDeath) {
                char clock[32];
                std::snprintf(clock, sizeof(clock), "%d:%02d", worst[0].value / 60, worst[0].value % 60);
                value = clock;
            } else if (stat == hof::kResourcesLost) {
                value = money(worst[0].value);
            }
            cell(row, worst[0].profile, x + w * 0.5f, ry + 2, w * 0.3f, kText);
            cell(row, value, x + w * 0.82f, ry + 2, w * 0.18f, kText);
        }
        break;
    }
    default: break;
    }
}

void App::RecordStatistics() {
    // gangland.exe records every game that stops (Game::StopGame 0x5b1d90 -> 0x5ad210) in the profile, by map
    if (!mMode || mScenario.chapter.empty()) return;
    const Profile* profile = ActiveProfile();
    hof::GameRecord record;
    if (!profile || !mMode->GameStatistics(record)) return;
    hof::RecordGame(profile->folder, mScenario.chapter, record);
}

}  // namespace reborn
