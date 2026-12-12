// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  modes/tactical/tactical_roster.cpp - Your men and your businesses as lists, the game speed (milestones T.3 and
//  T.4, a part of TacticalMode)
// =====================================================================================================
//  The management overview the original never had (Reborn's own):
//
//      Tab (Settings, Keys and mouse)   the roster: every man of yours - type, level, health, weapon, bullets (in the
//                                       magazine | the family's stock of his kind), where he is, his order. A click
//                                       selects him (Shift: adds him), a double click sends the camera to him. "Only
//                                       idle men" leaves out those with an order. Tab again: the empire - every
//                                       business you own or extort: what you hold of it, customers, your takings of
//                                       the last game day, guards, the last attack on it, the police. Tab once more
//                                       or Esc closes it; the wheel and the arrow keys scroll, a click on a column's
//                                       title sorts by it (again: the other way).
//      period                           the next man without an order is selected and the camera goes to him
//      + / -                            game speed 1x / 2x / 3x (the keypad's too)
//
//  The game runs on behind the lists (P still pauses) and the HUD is not drawn while they are open, as for the city
//  map. The HUD's strip under the minimap shows the speed (- 2x +) and opens the two pages.
//
//  What the economy tracks for the empire:
//      income a day    your share of what the customers spent there (Economy::Credit's events) in the last 12 minutes
//                      of world time: the original's game day (its clock runs 1/30 hour a second). The economy's own
//                      statistics period (the business panel's "Made (10 min)") restarts every 10 minutes, so the
//                      empire keeps its own 24 slots of 30 s.
//      last attack     one of your men in it or at its door (8 m), its store manager, his muscle or its workers hit by
//                      a man of another family or the police (World::onHit); a guard counts for the business he
//                      guards wherever he is.
//      police          the Chief of Police's visit (tactical_police.cpp): coming to / waiting in your safehouse, a
//                      raid on the business. The original keeps no police heat per business or district - only the
//                      family's wanted level (Family+0x160, 0-999), shown with the totals.
//  Both are saved with the game ([World] Attacked, Income, IncomeSlot).
//
//  Game speed (T.4): the App runs the whole simulation two or three times a frame (GameMode::GameSpeed), each step at
//  most 0.1 s as always, so fights, paths and scripts behave as at 1x. The speed is not saved (a loaded game runs at
//  1x). During cut scenes and dialogs the game runs at 1x.
// =====================================================================================================
#include "modes/tactical/tactical_mode.h"
#include "modes/tactical/tactical_internal.h"

#include "core/keys.h"
#include "core/localization.h"
#include "core/log.h"
#include "core/strings.h"
#include "game/campaign/save_game.h"
#include "game/characters/character_library.h"
#include "game/characters/weapons.h"
#include "game/city/level.h"
#include "render/scene/camera.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unordered_map>

namespace reborn {

using namespace tactical;

namespace {

constexpr float kRowHeight = 24.f;            // canvas units
constexpr float kDoubleClick = 0.4f;          // seconds (real time)
constexpr float kNearMetres = 30.f;           // "Near the Bar": a business's door this close
constexpr float kRecentAttack = 60.f;         // world seconds: the last attack is shown red
constexpr float kAtTheDoor = 8.f;             // metres: a man of yours hit this close to a business's door defends it
const UiColor kTitle{0.95f, 0.85f, 0.55f, 1};
const UiColor kText{0.92f, 0.92f, 0.92f, 1};
const UiColor kDim{0.62f, 0.62f, 0.62f, 1};
const UiColor kGreen{0.45f, 1.f, 0.45f, 1};
const UiColor kRed{1.f, 0.4f, 0.35f, 1};

void Frame(Ui& ui, float x, float y, float w, float h, float t, UiColor c) {
    ui.Rect(x, y, w, t, c);
    ui.Rect(x, y + h - t, w, t, c);
    ui.Rect(x, y, t, h, c);
    ui.Rect(x + w - t, y, t, h, c);
}

/// The text cut to fit `width` ("Restaurant / Sp..").
std::string Clip(Ui& ui, const UiFont* font, std::string text, float width) {
    if (ui.TextWidthRaw(font, text) <= width) return text;
    while (!text.empty() && ui.TextWidthRaw(font, text + "..") > width) text.pop_back();
    return text + "..";
}

/// A column of a list: its title and its share of the list's width.
struct Column {
    const char* title;
    float share;
    bool number;   // sorted biggest first
};

// the roster: name, type, level, health, weapon, bullets, where, order
const Column kManColumns[] = {{"Name", 0.15f, false},   {"Type", 0.12f, false},   {"Level", 0.055f, true},
                              {"Health", 0.125f, true}, {"Weapon", 0.12f, false}, {"Bullets", 0.08f, true},
                              {"Where", 0.17f, false},  {"Order", 0.18f, false}};
// the empire: business, what you hold of it, customers, income a day, guards, last attack, police
const Column kBusinessColumns[] = {{"Business", 0.24f, false},    {"Holding", 0.17f, false}, {"Customers", 0.09f, true},
                                   {"Income a day", 0.12f, true}, {"Guards", 0.08f, true},   {"Last attack", 0.14f, true},
                                   {"Police", 0.16f, false}};

/// One row of either list: the texts of its cells and a number per cell to sort by.
struct Row {
    int id = 0;                      // agent id / business index
    std::vector<std::string> cells;
    std::vector<float> keys;
    std::vector<UiColor> colours;
    float health = -1;               // the men: health 0..1 (the bar)
    std::string icon;                // the men: their 32 x 32 icon
    bool marked = false;             // selected man
};

/// The 32 x 32 icon of a character type (Hud::CharacterIcon looks for the file; asked once a type).
const std::string& IconOf(const CharacterType* type) {
    static std::unordered_map<const CharacterType*, std::string> icons;
    auto it = icons.find(type);
    if (it == icons.end()) it = icons.emplace(type, Hud::CharacterIcon(type)).first;
    return it->second;
}

}  // namespace

// ================================================================================================ the speed (T.4)

int TacticalMode::GameSpeed() const {
    // cut scenes and dialogs at 1x (the world stands still behind a dialog anyway)
    return PlayerInputEnabled() && !DialogOpen() ? mGameSpeed : 1;
}

void TacticalMode::SetGameSpeed(int speed) {
    speed = std::clamp(speed, 1, 3);
    if (speed == mGameSpeed) return;
    mGameSpeed = speed;
    Say(TrF("Game speed %1x", {std::to_string(speed)}));
}

bool TacticalMode::SpeedKey(SDL_Keycode key) {
    // (on a US keyboard + is Shift and =: that key counts while + is bound)
    if (KeyIs(KeyAction::SpeedUp, key) || (key == SDLK_EQUALS && BoundKey(KeyAction::SpeedUp) == SDLK_PLUS)) {
        SetGameSpeed(mGameSpeed + 1);
        return true;
    }
    if (KeyIs(KeyAction::SpeedDown, key)) {
        SetGameSpeed(mGameSpeed - 1);
        return true;
    }
    return false;
}

void TacticalMode::DrawTimeBar(GameContext& ctx) {
    HudLayout& hud = mHud.Layout();
    const FontSpec font{"impact", 17};
    auto button = [&](const HudBox& box, const std::string& text, bool lit) {
        const bool hover = hud.Pressable(box);
        hud.Rect(box, hover ? UiColor{0.3f, 0.25f, 0.15f, 0.9f} : UiColor{0, 0, 0, 0.65f});
        const HudLayout::CanvasRect r = hud.ToCanvas(box);
        Frame(ctx.ui, r.x, r.y, r.w, r.h, 1.f, {0.85f, 0.7f, 0.4f, hover ? 0.9f : 0.45f});
        hud.Text(font, text, box.Moved(box.w * 0.5f, 3), HudAlign::Centre, lit ? kTitle : kText);
        return hover && ctx.ui.Clicked();
    };
    // - 2x +
    const HudBox minus = hud.Box("SpeedDown"), label = hud.Box("SpeedLabel"), plus = hud.Box("SpeedUp");
    if (button(minus, "-", false)) SetGameSpeed(mGameSpeed - 1);
    hud.Rect(label, {0, 0, 0, 0.65f});
    const std::string speed = mPaused ? "||" : std::to_string(mGameSpeed) + "x";
    hud.Text(font, speed, label.Moved(label.w * 0.5f, 3), HudAlign::Centre, mPaused || mGameSpeed > 1 ? kTitle : kText);
    if (button(plus, "+", false)) SetGameSpeed(mGameSpeed + 1);
    // the two pages
    if (button(hud.Box("RosterButton"), "MEN", false)) OpenRoster(RosterPage::Men);
    if (button(hud.Box("EmpireButton"), "EMPIRE", false)) OpenRoster(RosterPage::Empire);
}

// ================================================================================================ the men (T.3)

bool TacticalMode::IdleMan(const Agent& a) const {
    if (!a.alive || a.removed || a.InVehicle() || a.boardingVehicleId || a.busy || a.guardOf >= 0 || a.guarding ||
        a.patrolling || a.IsMoving() || a.targetId || a.healing)
        return false;
    const auto has = [&](const auto& jobs) {
        return std::any_of(jobs.begin(), jobs.end(), [&](const auto& job) { return job.agentId == a.id; });
    };
    return !has(mOfficeJobs) && !has(mBribeJobs) && !has(mBombJobs) && !has(mCrateJobs);
}

std::string TacticalMode::OrderText(const Agent& a) const {
    const auto has = [&](const auto& jobs) {
        return std::any_of(jobs.begin(), jobs.end(), [&](const auto& job) { return job.agentId == a.id; });
    };
    if (a.InVehicle()) return Tr("In a car");
    if (a.boardingVehicleId) return Tr("Getting into a car");
    if (a.busy) return Tr("Busy");
    if (a.guardOf >= 0) {
        if (const Economy* economy = mFeatures.economy && mEconomy.Ready() ? &mEconomy : nullptr;
            economy && a.guardOf < (int)economy->Businesses().size())
            return TrF("Guards %1", {Tr(economy->Businesses()[(size_t)a.guardOf].Name())});
        return Tr("Guard post");
    }
    if (a.guarding) return Tr("Guard post");
    if (a.patrolling && a.route.size() >= 2) return TrF("Patrol (%1 stops)", {std::to_string(a.route.size())});
    if (a.patrolling) return Tr("Patrol");
    if (has(mOfficeJobs)) return Tr("In the office");
    if (has(mBribeJobs)) return Tr("Bribing");
    if (has(mBombJobs)) return Tr("Bomb job");
    if (has(mCrateJobs)) return Tr("Fetching a crate");
    if (a.healing) return Tr("Healing");
    if (a.targetId) return Tr("Fighting");
    if (a.IsMoving()) return a.wantsRun ? Tr("Running") : Tr("Walking");
    return Tr("Idle");
}

std::string TacticalMode::WhereText(const Agent& a) {
    Economy* economy = ActiveEconomy();
    if (!economy) return "-";
    Vec3 at = a.position;
    if (const Car* car = a.InVehicle() ? mWorld.FindCar(a.vehicleId) : nullptr) at = car->vehicle.position;
    if (const Business* b = economy->At(at)) return Tr(b->Name());
    const Business* nearest = nullptr;
    float best = kNearMetres;
    for (const Business& b : economy->Businesses()) {
        if (b.destroyed || (!b.CanBeOwned() && b.kind != BusinessKind::PoliceStation && b.kind != BusinessKind::ArmsDealer)) continue;
        if (const float d = DistanceXZ(b.entrance, at); d < best) {
            best = d;
            nearest = &b;
        }
    }
    return nearest ? TrF("Near %1", {Tr(nearest->Name())}) : Tr("Street");
}

void TacticalMode::NextIdleMan(GameContext& ctx) {
    if (mPlayerIds.empty()) return;
    // after the one found last, round the gang (the capo included)
    const auto last = std::find(mPlayerIds.begin(), mPlayerIds.end(), mLastIdleMan);
    const size_t start = last == mPlayerIds.end() ? 0 : (size_t)(last - mPlayerIds.begin()) + 1;
    for (size_t i = 0; i < mPlayerIds.size(); ++i) {
        Agent* a = mWorld.FindAgent(mPlayerIds[(start + i) % mPlayerIds.size()]);
        if (!a || !IdleMan(*a)) continue;
        ClearSelection();
        a->selected = true;
        mLastIdleMan = a->id;
        ctx.camera.LookAtMan(a->position);
        return;
    }
    Say("Every man has an order");
}

// ================================================================================================ the empire (T.3)

void TacticalMode::RotateIncome() {
    const int now = (int)std::floor(mWorldTime / kIncomeSlotSeconds);
    if (now <= mIncomeSlot) return;
    const int passed = std::min(now - mIncomeSlot, kIncomeSlots);
    for (auto& entry : mIncome)
        for (int i = 1; i <= passed; ++i) entry.second[(size_t)((mIncomeSlot + i) % kIncomeSlots)] = 0;
    mIncomeSlot = now;
}

void TacticalMode::NoteIncome(int business, int amount) {
    if (business < 0 || amount <= 0) return;
    RotateIncome();
    auto it = mIncome.find(business);
    if (it == mIncome.end()) it = mIncome.emplace(business, std::array<int, kIncomeSlots>{}).first;
    it->second[(size_t)(mIncomeSlot % kIncomeSlots)] += amount;
}

int TacticalMode::IncomePerDay(int business) {
    RotateIncome();
    const auto it = mIncome.find(business);
    if (it == mIncome.end()) return 0;
    int sum = 0;
    for (int v : it->second) sum += v;
    return sum;
}

void TacticalMode::NoteAttack(const Agent& victim, const Agent& attacker) {
    Economy* economy = ActiveEconomy();
    if (!economy || attacker.team == Team::Player || Economy::FamilyOf(attacker) == kPlayerFamily) return;
    std::vector<Business>& businesses = economy->Businesses();
    const auto at = [&](int index) { return index >= 0 && index < (int)businesses.size() ? &businesses[(size_t)index] : nullptr; };
    Business* b = nullptr;
    const auto ours = [](const Business* x) { return x && (x->owner == kPlayerFamily || x->extortioner == kPlayerFamily); };
    if (victim.team == Team::Player) {
        b = victim.guardOf >= 0 ? at(victim.guardOf) : economy->At(victim.position);
        if (!ours(b))   // in front of it: within a few metres of its door
            for (Business& other : businesses)
                if (ours(&other) && !other.destroyed && DistanceXZ(other.entrance, victim.position) < kAtTheDoor) {
                    b = &other;
                    break;
                }
    } else if (victim.muscleOf >= 0) b = at(victim.muscleOf);
    else if (victim.workerOf >= 0) b = at(victim.workerOf);
    else b = economy->ManagedBy(victim.id);
    if (!ours(b)) return;
    float& last = mAttackedAt[b->index];
    if (last <= 0 || mWorldTime - last > 30.f)   // (the log hears of a fight once)
        LogInfo("empire: %s (business %d) is attacked by %s at %.0f s", b->Name().c_str(), b->index, attacker.name.c_str(), mWorldTime);
    last = mWorldTime;
}

void TacticalMode::WriteEmpire(SaveWriter& out) const {
    // "business:world time,..." and "business:slot/slot/...,..." (only businesses that earned something)
    std::string attacked, income;
    for (const auto& [business, time] : mAttackedAt) {
        char text[64];
        std::snprintf(text, sizeof text, "%.1f", time);
        attacked += (attacked.empty() ? "" : ",") + std::to_string(business) + ":" + text;
    }
    for (const auto& [business, slots] : mIncome) {
        if (std::all_of(slots.begin(), slots.end(), [](int v) { return v == 0; })) continue;
        income += (income.empty() ? "" : ",") + std::to_string(business) + ":";
        for (size_t i = 0; i < slots.size(); ++i) income += (i ? "/" : "") + std::to_string(slots[i]);
    }
    out.Set("Attacked", attacked);
    out.Set("Income", income);
    out.Set("IncomeSlot", mIncomeSlot);
}

void TacticalMode::RestoreEmpire(const IniFile& save) {
    mAttackedAt.clear();
    mIncome.clear();
    for (const std::string& entry : SplitList(SaveValue(save, "world", "attacked"))) {
        const size_t colon = entry.find(':');
        if (colon != std::string::npos) mAttackedAt[std::atoi(entry.c_str())] = (float)std::atof(entry.c_str() + colon + 1);
    }
    for (const std::string& entry : SplitList(SaveValue(save, "world", "income"))) {
        const size_t colon = entry.find(':');
        if (colon == std::string::npos) continue;
        std::array<int, kIncomeSlots>& slots = mIncome[std::atoi(entry.c_str())];
        slots.fill(0);
        const std::vector<std::string> values = SplitList(entry.substr(colon + 1), '/');
        for (size_t i = 0; i < values.size() && i < slots.size(); ++i) slots[i] = std::atoi(values[i].c_str());
    }
    // games saved before T.3 have none: the ring starts at the saved world time
    mIncomeSlot = save.GetInt("world", "incomeslot", (int)std::floor(mWorldTime / kIncomeSlotSeconds));
}

// ================================================================================================ the lists (T.3)

void TacticalMode::OpenRoster(RosterPage page) {
    if (page == RosterPage::Closed) {
        mRoster = page;
        return;
    }
    if (mRoster != page) mRosterScroll = 0;
    mRoster = mRosterLast = page;
    mCityMapOpen = false;
}

bool TacticalMode::RosterEvent(GameContext& ctx, const SDL_Event& e) {
    (void)ctx;
    switch (e.type) {
    case SDL_KEYDOWN: {
        const SDL_Keycode key = e.key.keysym.sym;
        if (KeyIs(KeyAction::Pause, key)) return false;   // the game behind the lists pauses as always
        const int page = std::max(1, mRosterFits - 1);
        if (key == SDLK_ESCAPE) mRoster = RosterPage::Closed;
        else if (KeyIs(KeyAction::Roster, key)) mRoster = mRoster == RosterPage::Men ? RosterPage::Empire : RosterPage::Closed;
        else if (key == SDLK_UP) --mRosterScroll;
        else if (key == SDLK_DOWN) ++mRosterScroll;
        else if (key == SDLK_PAGEUP) mRosterScroll -= page;
        else if (key == SDLK_PAGEDOWN) mRosterScroll += page;
        else if (key == SDLK_HOME) mRosterScroll = 0;
        else if (key == SDLK_END) mRosterScroll = mRosterRows;
        if (mRoster != RosterPage::Closed && KeyIs(KeyAction::Roster, key)) {
            mRosterLast = mRoster;
            mRosterScroll = 0;
        }
        return true;
    }
    case SDL_MOUSEWHEEL:
        mRosterScroll -= e.wheel.y * 3;
        return true;
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
        // the left button goes on to the Ui (the lists are its buttons); the others would turn the camera
        return e.button.button != SDL_BUTTON_LEFT;
    default:
        return false;   // the App still tracks the mouse
    }
}

void TacticalMode::DrawRoster(GameContext& ctx) {
    Ui& ui = ctx.ui;
    const float left = ui.VisibleLeft(), top = ui.VisibleTop(), width = ui.VisibleWidth(), height = ui.VisibleHeight();
    ui.Rect(left, top, width, height, {0, 0, 0, 0.45f});   // the game runs on, darker
    const float w = std::min(width - 40.f, 1180.f), h = height - 56.f;
    const float x = left + (width - w) * 0.5f, y = top + 28.f;
    ui.Rect(x, y, w, h, {0.03f, 0.03f, 0.04f, 0.94f});
    Frame(ui, x, y, w, h, 1.5f, {0.85f, 0.7f, 0.4f, 0.8f});

    // --- the two pages as tabs, the speed, close
    const UiFont* tabFont = ui.Font("impact", 24);
    const UiFont* font = ui.Font("impact", 17);
    int men = 0, idle = 0, businesses = 0;
    for (int id : mPlayerIds)
        if (const Agent* a = mWorld.FindAgent(id); a && a->alive && !a->removed) {
            ++men;
            idle += IdleMan(*a);
        }
    if (const Economy* economy = ActiveEconomy())
        for (const Business& b : economy->Businesses())
            businesses += !b.destroyed && (b.owner == kPlayerFamily || b.extortioner == kPlayerFamily);
    float tx = x + 14;
    const auto tab = [&](RosterPage page, const std::string& text) {
        const float tw = ui.TextWidthRaw(tabFont, text) + 24;
        const bool active = mRoster == page, hover = ui.Pressable(tx, y + 6, tw, 34);
        if (active) ui.Rect(tx, y + 6, tw, 34, {0.85f, 0.7f, 0.4f, 0.16f});
        ui.TextRaw(tabFont, text, tx + 12, y + 9, active ? kTitle : hover ? kText : kDim);
        if (active) ui.Rect(tx, y + 38, tw, 2, kTitle);
        if (hover && ui.Clicked() && !active) OpenRoster(page);
        tx += tw + 10;
    };
    tab(RosterPage::Men, TrF("YOUR MEN (%1)", {std::to_string(men)}));
    tab(RosterPage::Empire, TrF("YOUR EMPIRE (%1)", {std::to_string(businesses)}));
    {   // close
        const float cx = x + w - 34, cy = y + 10;
        const bool hover = ui.Pressable(cx, cy, 24, 24);
        ui.Rect(cx, cy, 24, 24, hover ? UiColor{0.5f, 0.15f, 0.1f, 0.9f} : UiColor{0, 0, 0, 0.6f});
        ui.TextRaw(font, "X", cx + 12 - ui.TextWidthRaw(font, "X") * 0.5f, cy + 2, kText);
        if (hover && ui.Clicked()) mRoster = RosterPage::Closed;
    }
    {   // the speed (the HUD's strip is hidden behind the lists)
        const std::string speed = mPaused ? Tr("Paused") : TrF("Speed %1x", {std::to_string(mGameSpeed)});
        ui.TextRaw(font, speed, x + w - 50 - ui.TextWidthRaw(font, speed), y + 13, mPaused || mGameSpeed > 1 ? kTitle : kDim);
    }
    if (mRoster == RosterPage::Men) {   // the filter, left of the speed
        const std::string text = TrF("Only idle men (%1)", {std::to_string(idle)});
        const float fw = ui.TextWidthRaw(font, text) + 30, fx = x + w - 170 - fw, fy = y + 11;
        const bool hover = ui.Pressable(fx, fy, fw, 24);
        ui.Rect(fx + 4, fy + 5, 14, 14, {0, 0, 0, 0.8f});
        Frame(ui, fx + 4, fy + 5, 14, 14, 1.f, hover ? kTitle : kDim);
        if (mRosterIdleOnly) ui.Rect(fx + 7, fy + 8, 8, 8, kGreen);
        ui.TextRaw(font, text, fx + 26, fy + 2, hover ? kText : kDim);
        if (hover && ui.Clicked()) {
            mRosterIdleOnly = !mRosterIdleOnly;
            mRosterScroll = 0;
        }
    }

    // --- the list, then the help line
    const float listY = y + 48, listH = h - 48 - 30;
    if (mRoster == RosterPage::Men) DrawRosterMen(ctx, x + 10, listY, w - 20, listH);
    else DrawRosterEmpire(ctx, x + 10, listY, w - 20, listH);
    const std::string help = mRoster == RosterPage::Men
                                 ? TrF("Click: select (Shift: add)  -  double click: go there  -  wheel: scroll  -  "
                                       "%1: your businesses  -  Esc: close",
                                       {KeyName(BoundKey(KeyAction::Roster))})
                                 : TrF("Double click: go there  -  click a title: sort  -  wheel: scroll  -  %1 / Esc: close",
                                       {KeyName(BoundKey(KeyAction::Roster))});
    ui.TextRaw(font, Clip(ui, font, help, w - 28), x + 14, y + h - 25, {0.75f, 0.75f, 0.75f, 1});
}

namespace {

/// Draws a list (the titles, the rows from `scroll`, a scroll bar); returns the row double clicked (its id), else -1.
/// `sort` / `down`: the column sorted by; a click on a title changes them. `picked` / `pickedAt`: the last click.
struct ListResult {
    int clicked = -1;        // a row clicked once (its id)
    bool doubleClick = false;
};

ListResult DrawList(Ui& ui, const Column* columns, int columnCount, std::vector<Row>& rows, float x, float y, float w,
                    float h, int& scroll, int& fits, int& sort, bool& down, float now, int& picked, float& pickedAt) {
    ListResult result;
    const UiFont* font = ui.Font("impact", 17);
    const UiFont* title = ui.Font("impact", 18);
    // sorting: numbers biggest first, texts A to Z; a second click on the title turns it round
    if (sort >= 0 && sort < columnCount) {
        const bool number = columns[sort].number;
        std::stable_sort(rows.begin(), rows.end(), [&](const Row& a, const Row& b) {
            const bool less = number ? a.keys[(size_t)sort] > b.keys[(size_t)sort]
                                     : ToLower(a.cells[(size_t)sort]) < ToLower(b.cells[(size_t)sort]);
            const bool more = number ? b.keys[(size_t)sort] > a.keys[(size_t)sort]
                                     : ToLower(b.cells[(size_t)sort]) < ToLower(a.cells[(size_t)sort]);
            return down ? more : less;
        });
    }
    const float iconW = 28;   // the men's icons (the businesses leave it empty)
    std::vector<float> cx((size_t)columnCount), cw((size_t)columnCount);
    float at = x + iconW;
    for (int c = 0; c < columnCount; ++c) {
        cx[(size_t)c] = at;
        cw[(size_t)c] = (w - iconW - 14) * columns[c].share;
        at += cw[(size_t)c];
    }
    // the titles
    ui.Rect(x, y, w, kRowHeight + 2, {0.85f, 0.7f, 0.4f, 0.12f});
    for (int c = 0; c < columnCount; ++c) {
        const std::string text = Tr(columns[c].title);
        const bool hover = ui.Hover(cx[(size_t)c], y, cw[(size_t)c], kRowHeight + 2);
        ui.TextRaw(title, Clip(ui, title, text, cw[(size_t)c] - 16), cx[(size_t)c] + 4, y + 2,
                   c == sort ? UiColor{1, 0.95f, 0.7f, 1} : hover ? kText : kTitle);
        if (c == sort) {   // a little wedge: up (A-Z / biggest first) or down
            const float wx = cx[(size_t)c] + 8 + std::min(ui.TextWidthRaw(title, text), cw[(size_t)c] - 16), wy = y + 9;
            for (int i = 0; i < 4; ++i) {
                const float row = down ? (float)(3 - i) : (float)i;
                ui.Rect(wx + 3 - (float)i, wy + row * 2, 1 + 2 * (float)i, 2, {1, 0.95f, 0.7f, 1});
            }
        }
        if (hover && ui.Clicked()) {
            if (sort == c) down = !down;
            else {
                sort = c;
                down = false;
            }
        }
    }
    // the rows
    const float rowsY = y + kRowHeight + 6;
    fits = std::max(1, (int)((h - (rowsY - y)) / kRowHeight));
    scroll = std::clamp(scroll, 0, std::max(0, (int)rows.size() - fits));
    for (int i = 0; i < fits && scroll + i < (int)rows.size(); ++i) {
        const Row& row = rows[(size_t)(scroll + i)];
        const float ry = rowsY + (float)i * kRowHeight;
        const bool hover = ui.Hover(x, ry, w - 14, kRowHeight);
        UiColor back = (scroll + i) % 2 ? UiColor{1, 1, 1, 0.035f} : UiColor{0, 0, 0, 0};
        if (row.marked) back = {0.35f, 0.86f, 0.35f, 0.18f};
        if (row.id == picked && !row.marked) back = {0.85f, 0.7f, 0.4f, 0.16f};
        if (hover) back = {1, 1, 1, 0.1f};
        if (back.a > 0) ui.Rect(x, ry, w - 14, kRowHeight - 1, back);
        if (!row.icon.empty())
            if (const UiImage* icon = ui.Image(row.icon)) ui.Draw(icon, x + 3, ry + 1, 21, 21);
        for (int c = 0; c < columnCount; ++c) {
            const float tx = cx[(size_t)c] + 4, tw = cw[(size_t)c] - 8;
            if (row.health >= 0 && c == 3) {   // health: a bar and the number
                const float bw = std::min(54.f, tw * 0.45f);
                const UiColor bar = row.health > 0.5f ? kGreen : row.health > 0.25f ? UiColor{1, 0.85f, 0.3f, 1} : kRed;
                ui.Rect(tx, ry + 9, bw, 6, {0, 0, 0, 0.8f});
                ui.Rect(tx, ry + 9, bw * std::clamp(row.health, 0.f, 1.f), 6, bar);
                ui.TextRaw(font, Clip(ui, font, row.cells[(size_t)c], tw - bw - 6), tx + bw + 6, ry + 2, kText);
                continue;
            }
            ui.TextRaw(font, Clip(ui, font, row.cells[(size_t)c], tw), tx, ry + 2, row.colours[(size_t)c]);
        }
        if (hover && ui.Clicked()) {
            result.clicked = row.id;
            result.doubleClick = picked == row.id && now - pickedAt < kDoubleClick;
            picked = row.id;
            pickedAt = now;
        }
    }
    if (rows.empty()) ui.Text(font, "Nobody here", x + iconW + 4, rowsY + 4, kDim);
    // the scroll bar
    if ((int)rows.size() > fits) {
        const float barH = h - (rowsY - y), knobH = std::max(20.f, barH * (float)fits / (float)rows.size());
        const float knobY = rowsY + (barH - knobH) * (float)scroll / (float)std::max(1, (int)rows.size() - fits);
        ui.Rect(x + w - 8, rowsY, 6, barH, {1, 1, 1, 0.08f});
        ui.Rect(x + w - 8, knobY, 6, knobH, {0.85f, 0.7f, 0.4f, 0.7f});
    }
    return result;
}

}  // namespace

void TacticalMode::DrawRosterMen(GameContext& ctx, float x, float y, float w, float h) {
    Ui& ui = ctx.ui;
    std::vector<Row> rows;
    int wounded = 0, shown = 0;
    for (int id : mPlayerIds) {
        const Agent* a = mWorld.FindAgent(id);
        if (!a || !a->alive || a->removed) continue;
        ++shown;
        wounded += a->health < a->maxHealth * 0.5f;
        if (mRosterIdleOnly && !IdleMan(*a)) continue;
        Row row;
        row.id = a->id;
        row.marked = a->selected;
        row.icon = IconOf(a->type);
        row.health = a->maxHealth > 0 ? a->health / a->maxHealth : 0.f;
        const std::string type = a->type ? (a->type->Stats().uiName.empty() ? a->type->Name() : a->type->Stats().uiName) : "";
        std::string weapon = Tr("Unarmed"), bullets = "-";
        float bulletCount = -1;
        if (a->weapon) {
            weapon = Tr(a->weapon->name.empty() ? a->weapon->id : a->weapon->name);
            if (a->weapon->NeedsAmmo()) {   // in the magazine | the family's stock of his kind
                const int pool = AmmoPoolOf(*a);
                const int stock = mFeatures.family && pool >= 0 && pool < Family::kAmmoTypes ? mFamily.ammo[(size_t)pool] : -1;
                bullets = std::to_string(a->ammo) + (stock >= 0 ? " | " + std::to_string(stock) : "");
                bulletCount = (float)a->ammo;
            }
        }
        const std::string order = OrderText(*a);
        const bool idle = IdleMan(*a);
        row.cells = {Tr(a->name), Tr(type), std::to_string(a->level + 1),
                     std::to_string((int)std::ceil(a->health)) + " / " + std::to_string((int)a->maxHealth), weapon, bullets,
                     WhereText(*a), order};
        row.keys = {0, 0, (float)a->level, a->health, 0, bulletCount, 0, 0};
        row.colours.assign(row.cells.size(), kText);
        row.colours[1] = row.colours[4] = row.colours[6] = kDim;
        row.colours[7] = idle ? kTitle : a->targetId ? kRed : kGreen;
        if (a->weapon && a->weapon->NeedsAmmo() && a->outOfAmmo) row.colours[5] = kRed;
        rows.push_back(row);
    }
    mRosterRows = (int)rows.size();
    const float listH = h - 26;
    const ListResult result = DrawList(ui, kManColumns, (int)(sizeof(kManColumns) / sizeof(kManColumns[0])), rows, x, y, w,
                                       listH, mRosterScroll, mRosterFits, mRosterSort[0], mRosterSortDown[0], mTime,
                                       mRosterPicked, mRosterPickedAt);
    if (result.clicked > 0) {
        if (Agent* a = mWorld.FindAgent(result.clicked); a && a->alive && !a->busy) {
            const bool add = (SDL_GetModState() & KMOD_SHIFT) != 0 || KeyHeld(KeyAction::ToggleSelect);
            if (!add) ClearSelection();
            a->selected = add ? !a->selected : true;
            if (result.doubleClick) {   // the camera goes to him, the list closes
                a->selected = true;
                ctx.camera.LookAtMan(a->position);
                mRoster = RosterPage::Closed;
            }
        }
    }
    // the totals
    const UiFont* font = ui.Font("impact", 17);
    ui.Rect(x, y + h - 24, w, 1, {0.85f, 0.7f, 0.4f, 0.4f});
    ui.TextRaw(font,
               TrF("%1 men  -  %2 idle  -  %3 badly wounded  -  key %4: the next idle man",
                   {std::to_string(shown), std::to_string((int)std::count_if(mPlayerIds.begin(), mPlayerIds.end(), [&](int id) {
                        const Agent* a = mWorld.FindAgent(id);
                        return a && IdleMan(*a);
                    })),
                    std::to_string(wounded), KeyName(BoundKey(KeyAction::IdleMan))}),
               x + 4, y + h - 21, kDim);
}

void TacticalMode::DrawRosterEmpire(GameContext& ctx, float x, float y, float w, float h) {
    Ui& ui = ctx.ui;
    Economy* economy = ActiveEconomy();
    std::vector<Row> rows;
    int customers = 0, income = 0, guards = 0, holes = 0;
    if (economy) {
        for (const Business& b : economy->Businesses()) {
            if (b.destroyed || (b.owner != kPlayerFamily && b.extortioner != kPlayerFamily)) continue;
            Row row;
            row.id = b.index;
            const auto who = [&](int family) { return family == kNoFamily ? Tr("Nobody") : economy->FamilyName(family); };
            std::string holding;
            if (b.owner == kPlayerFamily && b.extortioner != kNoFamily && b.extortioner != kPlayerFamily)
                holding = TrF("Owned, extorted by %1", {who(b.extortioner)});
            else if (b.owner == kPlayerFamily) holding = Tr(b.kind == BusinessKind::Safehouse ? "Safehouse" : "Owned");
            else holding = TrF("Extorted (%1%)", {std::to_string(b.extortShare)});
            const int there = economy->Customers(b.index), made = IncomePerDay(b.index);
            int alive = 0, posted = 0;
            GuardCount(b.index, alive, posted);
            std::string attack = "-";
            float attackAge = 1e9f;
            UiColor attackColour = kDim;
            if (const auto it = mAttackedAt.find(b.index); it != mAttackedAt.end()) {
                attackAge = std::max(0.f, mWorldTime - it->second);
                const int minutes = (int)(attackAge / 60.f);
                attack = attackAge < kRecentAttack ? Tr("Now") : TrF("%1 min ago", {std::to_string(minutes)});
                attackColour = attackAge < kRecentAttack ? kRed : attackAge < 600.f ? UiColor{1, 0.85f, 0.3f, 1} : kText;
            }
            std::string police = "-";
            UiColor policeColour = kDim;
            for (const ChiefVisit& v : mChiefs) {
                if (v.family != kPlayerFamily) continue;
                if ((v.state == ChiefVisit::State::Raiding || v.state == ChiefVisit::State::ToBusiness) && v.target == b.index)
                    police = Tr("Police raid");
                else if (v.state == ChiefVisit::State::Waiting && v.safehouse == b.index) police = Tr("The chief waits");
                else if (v.state == ChiefVisit::State::ToSafehouse && v.safehouse == b.index) police = Tr("The chief is coming");
                else continue;
                policeColour = kRed;
            }
            row.cells = {Tr(b.Name()), holding, std::to_string(there), b.MakesMoney() || made > 0 ? Dollars(made) : "-",
                         posted > alive ? TrF("%1 of %2", {std::to_string(alive), std::to_string(posted)}) : std::to_string(alive),
                         attack, police};
            row.keys = {0, 0, (float)there, (float)made, (float)alive, -attackAge, 0};
            row.colours = {kText, kDim, kText, made > 0 ? kGreen : kDim, posted > alive ? kRed : alive > 0 ? kText : kDim,
                           attackColour, policeColour};
            customers += there;
            income += made;
            guards += alive;
            holes += posted - alive;
            rows.push_back(row);
        }
    }
    mRosterRows = (int)rows.size();
    const float listH = h - 50;
    const ListResult result = DrawList(ui, kBusinessColumns, (int)(sizeof(kBusinessColumns) / sizeof(kBusinessColumns[0])),
                                       rows, x, y, w, listH, mRosterScroll, mRosterFits, mRosterSort[1], mRosterSortDown[1],
                                       mTime, mRosterPicked, mRosterPickedAt);
    if (result.doubleClick && economy && result.clicked >= 0 && result.clicked < (int)economy->Businesses().size()) {
        const Business& b = economy->Businesses()[(size_t)result.clicked];
        if (const Level* level = economy->GetLevel(); level && b.front >= 0 && b.front < (int)level->Buildings().size())
            ctx.camera.LookAtMan(level->Buildings()[(size_t)b.front].centre);
        else
            ctx.camera.LookAtMan(b.entrance);
        mRoster = RosterPage::Closed;
    }
    // the totals: the sums of the columns, the family's money and the police's wanted level of your family
    const UiFont* font = ui.Font("impact", 17);
    const float ty = y + h - 48;
    ui.Rect(x, ty, w, 1, {0.85f, 0.7f, 0.4f, 0.4f});
    std::string guardText = std::to_string(guards);
    if (holes > 0) guardText = TrF("%1 (%2 dead)", {guardText, std::to_string(holes)});
    ui.TextRaw(font,
               TrF("Total: %1 businesses  -  %2 customers  -  income %3 a day  -  %4 guards",
                   {std::to_string(rows.size()), std::to_string(customers), Dollars(income), guardText}),
               x + 4, ty + 3, kText);
    const int wanted = (int)std::lround(mWorld.Wanted(kPlayerFamily));
    ui.TextRaw(font,
               TrF("Money: %1  -  wanted by the police: %2 of 999  -  a day: the last 12 minutes",
                   {Dollars(mFamily.money), std::to_string(wanted)}),
               x + 4, ty + 25, wanted >= 500 ? kRed : kDim);
}

}  // namespace reborn
