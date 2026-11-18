// app/app_skirmish_screen.cpp - the SKIRMISH screen (milestone 10.2, see app.h)
//
// The original's single player SKIRMISH (main menu 0x458d20, map window 0x45e420, lobby 0x45d850 / 0x41e4c0): one
// of the multiplayer conquest maps against computer families. The map list comes from data/maps/multiplayer.ini
// (game/scenario.h SkirmishMaps), each slot of the map ([Logic] NumPlayers) is you or a computer family -
// "Weak / Local / Normal / Hard Computer" or "NO CPU" - and you choose your boss, one of the four brothers, with
// the profile view's texts (0x46da40). The boss is the profile's hero, like the original's profile key Hero.
//
// Artwork of the original:
//   data/user_interface/preplay/map/arrow-left.png, arrow-right.png                  the arrows
//   data/user_interface/preplay/profileview/pic_*.png, herobackground.png            the boss
#include "app/app.h"

#include "core/localization.h"
#include "core/log.h"
#include "core/original_text.h"
#include "core/strings.h"

#include <algorithm>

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
    const bool hover = ui.Hover(x, y, w, h);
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
                                      text::kBosses[mSkirmishBoss].id, mSkirmishSlots);
    LogInfo("skirmish: %s as %s", mSkirmishMaps[mSkirmishMap].level.c_str(), text::kBosses[mSkirmishBoss].id);
    mCampaignMissionId.clear();
    StartScenario(s);
}

void App::DrawSkirmish() {
    DrawMenuBackground(0.6f);
    Profile* profile = ActiveProfile();
    const UiFont* small = mUi->Font(kFont, 17);
    const UiFont* body = mUi->Font(kFont, 19);
    mUi->Text(mUi->Font(kFont, 50), OriginalText(text::kSkirmish), 34, 22, kGold, 0.9f);
    if (mSkirmishMaps.empty()) {
        mUi->Text(small, "The multiplayer maps were not found in the game files.", 40, 120, kText);
        if (mUi->Button("BACK", 34, 700, 200, 48)) GoBack();
        return;
    }
    const int mapCount = (int)mSkirmishMaps.size();
    mSkirmishMap = std::clamp(mSkirmishMap, 0, mapCount - 1);
    const SkirmishMap& map = mSkirmishMaps[mSkirmishMap];
    // the computer slots of the map, "Normal Computer" each like the original's AutoAddComputerSlots
    const int computerSlots = map.numPlayers - 1;
    if ((int)mSkirmishSlots.size() != computerSlots) mSkirmishSlots.assign(computerSlots, 3);

    // --- the maps (left), by area
    const float lx = 30, ly = 92, lw = 300, lh = 590, rowH = 24;
    mUi->Panel(lx, ly, lw, lh);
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
    const float mx = 344, my = 92, mw = 380, mh = 590;
    mUi->Panel(mx, my, mw, mh);
    const float picW = 320, picH = 160, picX = mx + (mw - picW) * 0.5f, picY = my + 18;
    // the lobby picture brings its own rounded frame
    if (const UiImage* picture = map.image.empty() ? nullptr : mUi->Image(map.image))
        mUi->Draw(picture, picX, picY, picW, picH);
    const float arrowY = picY + picH * 0.5f - 24;
    if (mUi->Hover(mx + 2, arrowY, 22, 48) && mUi->Clicked()) mSkirmishMap = (mSkirmishMap + mapCount - 1) % mapCount;
    if (mUi->Hover(mx + mw - 24, arrowY, 22, 48) && mUi->Clicked()) mSkirmishMap = (mSkirmishMap + 1) % mapCount;
    mUi->Draw(mUi->Image(kMapArt + "arrow-left.png"), mx + 2, arrowY, 22, 48);
    mUi->Draw(mUi->Image(kMapArt + "arrow-right.png"), mx + mw - 24, arrowY, 22, 48);
    const float tx = mx + 22, tw = mw - 44;
    float ty = picY + picH + 22;
    mUi->TextRaw(mUi->Font(kFont, 26), map.headline.empty() ? ToUpper(map.area + " - " + map.name) : map.headline, tx,
                 ty, kGold);
    ty += 34;
    mUi->Text(small, TrF("%1  -  %2 families", {Tr(map.setup), std::to_string(map.numPlayers)}), tx, ty, kCyan);
    ty += 30;
    std::string story = map.story;
    for (size_t p; (p = story.find("\\n")) != std::string::npos;) story.replace(p, 2, " ");
    if (story.size() > 520) story = story.substr(0, story.rfind(' ', 520)) + " ...";
    mUi->TextBox(mUi->Font(kFont, 19), story, tx, ty, tw, kText, 0.85f);

    // --- the players (right): you and your boss, then the computer slots
    const float px = 738, py = 92, pw = 256, ph = 590;
    mUi->Panel(px, py, pw, ph);
    const text::BossTexts& boss = text::kBosses[mSkirmishBoss];
    mUi->Text(small, OriginalText(text::kSelectedBoss), px + 16, py + 14, kCyan);
    const float bx = px + 16, by = py + 40;
    mUi->Draw(mUi->Image(kProfileArt + "herobackground.png"), bx, by, 76, 76);
    mUi->Draw(mUi->Image(PortraitImage(ToLower(boss.id))), bx + 10, by + 10, 56, 56);
    if (profile) mUi->TextRaw(mUi->Font(kFont, 24), profile->name, bx + 88, by + 6, kGold);
    // < boss > to change him (stored as the profile's hero like the original's profile key Hero)
    const int step = Cycler(*mUi, OriginalText(boss.name), bx + 88, by + 42, pw - 120, 30);
    if (step) {
        mSkirmishBoss = (mSkirmishBoss + step + 4) % 4;
        if (profile) {
            profile->portrait = ToLower(text::kBosses[mSkirmishBoss].id);
            mProfiles.Save(*profile);
        }
    }
    float sy = by + 90;
    const std::pair<uint32_t, uint32_t> facts[] = {{text::kBestWeapon, boss.weapon},
                                                   {text::kPrimarySkill, boss.primary},
                                                   {text::kSecondarySkill, boss.secondary},
                                                   {text::kWeakness, boss.weakness}};
    for (const auto& [label, value] : facts) {
        mUi->TextRaw(small, OriginalText(label), bx, sy, kDim);
        mUi->TextRaw(small, OriginalText(value), bx + 112, sy, kText);
        sy += 21;
    }
    // the description when the mouse is over the boss
    if (mUi->Hover(px, by, pw, sy - by)) {
        const float dx = mx + 10, dy = my + 230, dw = mw - 20;
        mUi->Rect(dx, dy, dw, 250, {0, 0, 0, 0.92f});
        mUi->TextBox(body, OriginalText(boss.description), dx + 12, dy + 10, dw - 24, kText, 0.85f);
    }

    sy += 16;
    mUi->Text(small, "Computer families", px + 16, sy, kCyan);
    sy += 26;
    for (int i = 0; i < computerSlots; ++i) {
        const int level = mSkirmishSlots[i];
        mUi->TextRaw(small, std::to_string(i + 2) + ".", px + 14, sy + 7, kDim);
        const int change = Cycler(*mUi, SlotName(level), px + 36, sy, pw - 50, 32);
        if (change) mSkirmishSlots[i] = (level + change + 5) % 5;
        sy += 36;
    }

    const bool anyComputer = std::any_of(mSkirmishSlots.begin(), mSkirmishSlots.end(), [](int l) { return l > 0; });
    if (!anyComputer) mUi->Text(small, "Choose at least one computer family.", px + 16, py + ph - 24, {1, 0.4f, 0.3f, 1});
    if (mUi->Button("START", 994 - 220, 700, 220, 48, anyComputer)) StartSkirmish();
    if (mUi->Button("BACK", 34, 700, 200, 48)) GoBack();
}

}  // namespace reborn
