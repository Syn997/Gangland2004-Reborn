// SPDX-License-Identifier: GPL-3.0-or-later
// app/screens/app_skirmish_screen.cpp - the SKIRMISH screen (milestone 10.2, see app.h)
//
// The original's single player SKIRMISH (main menu 0x458d20, map window 0x45e420, lobby 0x45d850 / 0x41e4c0): one
// of the multiplayer conquest maps against computer families. The map list comes from data/maps/multiplayer.ini
// (game/campaign/scenario.h SkirmishMaps), each slot of the map ([Logic] NumPlayers) is you or a computer family -
// "Weak / Local / Normal / Hard Computer" or "NO CPU" - and you choose your boss, one of the four brothers, with
// the profile view's texts (0x46da40). The boss is the profile's hero, like the original's profile key Hero.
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
    // the FREE MODE tab (milestone X; its three numbered panels follow in X.B.4): the maps, the chosen map, the players
    using namespace menu;
    DrawMenuShell(MenuTab::FreeMode, "FREE MODE", {OriginalText(text::kSkirmish), "SANDBOX"}, 0, false, 1u << 1);
    Profile* profile = ActiveProfile();
    const UiFont* small = mUi->Font(kFont, 17);
    const UiFont* body = mUi->Font(kFont, 19);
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

    // --- the maps (left), by area
    constexpr float kTop = 172, kHeight = 366;   // the band, a little taller than the other tabs' panels
    const float lx = kLeft, ly = kTop, lw = 230, lh = kHeight, rowH = 24;
    mUi->Frame(lx, ly, lw, lh);
    struct Row {
        int map;            // -1: an area heading
        std::string text;
    };
    std::vector<Row> rows;
    std::string group;
    for (int i = 0; i < mapCount; ++i) {
        // a heading per area, and per setup where an area has both (Little Italy: Vincenzo's / your own safehouse)
        const SkirmishMap& m = mSkirmishMaps[i];
        const bool mixed = std::any_of(mSkirmishMaps.begin(), mSkirmishMaps.end(), [&](const SkirmishMap& o) {
            return o.area == m.area && o.setup != m.setup;
        });
        const std::string heading = ToUpper(Tr(m.area)) + (mixed && !m.setup.empty() ? "  -  " + ToUpper(Tr(m.setup)) : "");
        if (heading != group) {
            group = heading;
            rows.push_back({-1, heading});
        }
        rows.push_back({i, mSkirmishMaps[i].name});
    }
    const int visible = (int)((lh - 24) / rowH);
    if (mUi->Hover(lx, ly, lw, lh)) mSkirmishScroll -= (int)mWheel;
    mSkirmishScroll = std::clamp(mSkirmishScroll, 0, std::max(0, (int)rows.size() - visible));
    for (int r = 0; r < visible && mSkirmishScroll + r < (int)rows.size(); ++r) {
        const Row& row = rows[mSkirmishScroll + r];
        const float y = ly + 12 + r * rowH;
        if (row.map < 0) {
            mUi->TextRaw(small, row.text, lx + 14, y + 6, kCyan, std::min(1.f, (lw - 28) / std::max(1.f, mUi->TextWidthRaw(small, row.text))));
            continue;
        }
        const SkirmishMap& m = mSkirmishMaps[row.map];
        const std::string label = m.name + "  (" + std::to_string(m.numPlayers) + ")";
        if (mUi->ListItem(label, lx + 22, y, lw - 36, rowH - 2, row.map == mSkirmishMap)) mSkirmishMap = row.map;
    }

    // --- the map (middle): the lobby picture in the original's frame with its arrows, then the splash text
    const float mx = lx + lw + 14, my = kTop, mw = 300, mh = kHeight;
    mUi->Frame(mx, my, mw, mh);
    const float picW = 260, picH = 130, picX = mx + (mw - picW) * 0.5f, picY = my + 16;
    // the lobby picture brings its own rounded frame
    if (const UiImage* picture = map.image.empty() ? nullptr : mUi->Image(map.image))
        mUi->Draw(picture, picX, picY, picW, picH);
    const float arrowY = picY + picH * 0.5f - 24;
    if (mUi->Pressable(mx + 2, arrowY, 22, 48) && mUi->Clicked()) mSkirmishMap = (mSkirmishMap + mapCount - 1) % mapCount;
    if (mUi->Pressable(mx + mw - 24, arrowY, 22, 48) && mUi->Clicked()) mSkirmishMap = (mSkirmishMap + 1) % mapCount;
    mUi->Draw(mUi->Image(kMapArt + "arrow-left.png"), mx + 2, arrowY, 22, 48);
    mUi->Draw(mUi->Image(kMapArt + "arrow-right.png"), mx + mw - 24, arrowY, 22, 48);
    const float tx = mx + 22, tw = mw - 44;
    float ty = picY + picH + 14;
    mUi->TextFitRaw(mUi->Font(kFont, 26), map.headline.empty() ? ToUpper(map.area + " - " + map.name) : map.headline, tx,
                    ty, tw, kGold);
    ty += 32;
    mUi->Text(small, TrF("%1  -  %2 families", {Tr(map.setup), std::to_string(map.numPlayers)}), tx, ty, kCyan);
    ty += 26;
    // milestone 10.5: the Hall of Fame's four tabs (the original lobby, 0x42f4f0); a tab clicked again shows the story
    const float tabW = (mw - 24) / 4.f;
    for (int t = 0; t < 4; ++t) {
        const float bx = mx + 12 + t * tabW;
        const bool on = mFameTab == t, hover = mUi->Pressable(bx, ty, tabW - 4, 24);
        mUi->Rect(bx, ty, tabW - 4, 24, on ? UiColor{1, 0.82f, 0.3f, 0.25f} : hover ? UiColor{1, 1, 1, 0.1f} : UiColor{0, 0, 0, 0.4f});
        const std::string label = OriginalText(text::kFameTabs[t]);
        const float scale = std::min(1.f, (tabW - 12) / std::max(1.f, mUi->TextWidthRaw(small, label)));
        mUi->TextRaw(small, label, bx + (tabW - 4 - mUi->TextWidthRaw(small, label) * scale) * 0.5f, ty + 3,
                     on ? kGold : hover ? kText : kDim, scale);
        if (hover && mUi->Clicked()) mFameTab = on ? -1 : t;
    }
    ty += 32;
    if (mFameTab >= 0) {
        DrawHallOfFame(map.level, mx + 10, ty, mw - 20, my + mh - ty - 8);
    } else {
        std::string story = map.story;
        for (size_t p; (p = story.find("\\n")) != std::string::npos;) story.replace(p, 2, " ");
        mUi->TextBox(mUi->Font(kFont, 19), story, tx, ty, tw, kText, 0.85f, 0, (int)((my + mh - 8 - ty) / (19 * 1.25f * 0.85f)));
    }

    // --- the players (right): you and your boss, then the computer slots
    const float px = mx + mw + 14, py = kTop, pw = kRight - px, ph = kHeight;
    mUi->Frame(px, py, pw, ph);
    const text::BossTexts& boss = text::kBosses[mSkirmishBoss];
    mUi->Text(small, OriginalText(text::kSelectedBoss), px + 14, py + 8, kCyan);
    const float bx = px + 14, by = py + 32;
    mUi->Draw(mUi->Image(kProfileArt + "herobackground.png"), bx, by, 64, 64);
    mUi->Draw(mUi->Image(PortraitImage(ToLower(boss.id))), bx + 8, by + 8, 48, 48);
    if (profile) mUi->TextFitRaw(mUi->Font(kFont, 24), profile->name, bx + 74, by + 2, pw - 102, kGold);
    // < boss > to change him (stored as the profile's hero like the original's profile key Hero)
    const int step = Cycler(*mUi, OriginalText(boss.name), bx + 74, by + 34, pw - 102, 30);
    if (step) {
        mSkirmishBoss = (mSkirmishBoss + step + 4) % 4;
        if (profile) {
            profile->portrait = ToLower(text::kBosses[mSkirmishBoss].id);
            mProfiles.Save(*profile);
        }
    }
    float sy = by + 74;
    const std::pair<uint32_t, uint32_t> facts[] = {{text::kBestWeapon, boss.weapon},
                                                   {text::kPrimarySkill, boss.primary},
                                                   {text::kSecondarySkill, boss.secondary},
                                                   {text::kWeakness, boss.weakness}};
    for (const auto& [label, value] : facts) {
        mUi->TextFitRaw(small, OriginalText(label), bx, sy, 100, kDim);
        mUi->TextFitRaw(small, OriginalText(value), bx + 104, sy, pw - 132, kText);
        sy += 20;
    }
    // the description when the mouse is over the boss
    if (mUi->Hover(px, by, pw, sy - by)) {
        const float dx = mx + 10, dy = my + 150, dw = mw - 20;
        mUi->Rect(dx, dy, dw, mh - 160, {0, 0, 0, 0.92f});
        mUi->TextBox(body, OriginalText(boss.description), dx + 12, dy + 10, dw - 24, kText, 0.85f);
    }

    sy += 12;
    mUi->Text(small, "Computer families", px + 14, sy, kCyan);
    sy += 24;
    for (int i = 0; i < computerSlots; ++i) {
        const int level = mSkirmishSlots[i];
        mUi->TextRaw(small, std::to_string(i + 2) + ".", px + 12, sy + 7, kDim);
        const int change = Cycler(*mUi, SlotName(level), px + 32, sy, pw - 44, 30);
        if (change) mSkirmishSlots[i] = (level + change + 5) % 5;
        sy += 34;
    }
    const bool anyComputer = std::any_of(mSkirmishSlots.begin(), mSkirmishSlots.end(), [](int l) { return l > 0; });
    if (!anyComputer) mUi->TextFit(small, "Choose at least one computer family.", px + 14, py + ph - 26, pw - 28, {1, 0.4f, 0.3f, 1});

    // the strip: Reborn's own option - how the game ends (the original always plays to the last family) - and START
    static const char* const kVictory[3] = {"Defeat all bosses", "Endless", "No winner"};
    mUi->Frame(kLeft, kCardY, 300, kCardH, "Victory");
    if (const int change = Cycler(*mUi, Tr(kVictory[mSkirmishVictory]), kLeft + 16, kCardY + 22, 268, 32))
        mSkirmishVictory = (mSkirmishVictory + change + 3) % 3;
    if (mUi->Hover(kLeft, kCardY, 300, kCardH)) {
        static const char* const kHelp[3] = {
            "The last family standing wins.",
            "Beaten families are out, but the game never ends - play on after the last rival is gone.",
            "Nobody wins or loses: families stay in the game even when their capo dies."};
        mUi->TextBox(small, Tr(kHelp[mSkirmishVictory]), kLeft + 320, kHelpY - 10, kPrimaryX - kLeft - 340, kText);
    }
    if (mUi->PrimaryButton("START", kPrimaryX, kPrimaryY, kPrimaryW, kPrimaryH, anyComputer)) StartSkirmish();
}

void App::DrawHallOfFame(const std::string& map, float x, float y, float w, float h) {
    // the tables of all the profiles of this computer for the map (game/campaign/hall_of_fame.h)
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
            const float c0 = cx, c1 = cx + 30, c2 = cx + cw - 82, c3 = cx + cw - 38;
            cell(head, OriginalText(text::kFameRank), c0, cy + 22, 28, kCyan);
            cell(head, OriginalText(text::kFameName), c1, cy + 22, c2 - c1 - 4, kCyan);
            cell(head, OriginalText(t.valueHead), c2, cy + 22, 42, kCyan);
            cell(head, OriginalText(text::kFameGames), c3, cy + 22, 38, kCyan);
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
                cell(row, t.cash ? money(e.value) : std::to_string(e.value), c2, ry, 42, kText);
                cell(row, std::to_string(e.games), c3, ry, 38, kText);
            }
        }
    };
    switch (mFameTab) {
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
