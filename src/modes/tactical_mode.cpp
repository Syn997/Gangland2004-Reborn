// modes/tactical_mode.cpp - see tactical_mode.h
#include "modes/tactical_mode.h"

#include "audio/audio.h"
#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"
#include "game/character_library.h"
#include "game/level.h"
#include "game/profiles.h"
#include "game/save_game.h"
#include "game/scenario.h"
#include "game/weapons.h"
#include "modes/view_helpers.h"
#include "render/camera.h"
#include "render/lighting.h"
#include "render/renderer.h"
#include "ui/ui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace reborn {

namespace {

const char* const kMoveMarkerModel = "data/models/general/cursor/cursor_move.mmo";
const char* const kOrderSound = "data/sound/ui/click.wav";
const char* const kCollectSound = "data/sound/fx/reward.wav";
const char* const kDealBackground = "data/user_interface/dialogs/dialog_npc_background.png";
constexpr float kDealDistance = 2.6f;    // a unit this close to the store manager starts talking
constexpr float kDealLeaveDistance = 6.f;
constexpr Uint32 kDoubleClickMs = 350;
constexpr int kDragThresholdPixels = 8;
constexpr float kMarkerSeconds = 1.2f;
constexpr float kMessageSeconds = 3.f;
constexpr float kDegrees = kPi / 180.f;

bool ParseXZ(const std::string& text, Vec3& out) {
    float v[2];
    if (ParseFloats(text, v, 2) != 2) return false;
    out = Vec3(v[0], 0, v[1]);
    return true;
}

const char* TeamName(Team team) {
    switch (team) {
    case Team::Player: return "player";
    case Team::Enemy: return "enemy";
    case Team::Ally: return "ally";
    default: return "civilian";
    }
}

Team ParseTeam(const std::string& text) {
    const std::string t = ToLower(text);
    return t == "player" ? Team::Player : t == "enemy" ? Team::Enemy : t == "ally" ? Team::Ally : Team::Civilian;
}

/// 10000 -> "$10,000"
std::string Dollars(int amount) {
    std::string digits = std::to_string(std::abs(amount));
    for (int i = (int)digits.size() - 3; i > 0; i -= 3) digits.insert((size_t)i, ",");
    return (amount < 0 ? "-$" : "$") + digits;
}

std::string KindLabel(BusinessKind kind) {
    switch (kind) {
    case BusinessKind::Safehouse: return "Safehouse";
    case BusinessKind::Restaurant: return "Restaurant";
    case BusinessKind::Factory: return "Factory";
    case BusinessKind::Church: return "Church";
    case BusinessKind::Residential: return "Residential";
    case BusinessKind::ArmsDealer: return "Arms dealer";
    case BusinessKind::Demolished: return "Demolished";
    case BusinessKind::PoliceStation: return "Police station";
    case BusinessKind::Bank: return "Bank";
    case BusinessKind::Museum: return "Museum";
    case BusinessKind::Parking: return "Parking";
    default: return "Business";
    }
}

std::vector<std::string> ListOrDefault(const std::string& value, const std::vector<std::string>& fallback) {
    std::vector<std::string> list = SplitList(value);
    return list.empty() ? fallback : list;
}

}  // namespace

REBORN_REGISTER_GAME_MODE("movement", TacticalMode);

// ================================================================================================ setup

bool TacticalMode::Start(GameContext& ctx) {
    const IniFile& ini = ctx.scenario.ini;
    mWorld.Init(ctx.level);
    OpenBuildings(ctx, ini);
    mFeatures = GameFeatures::FromScenario(ini);
    // a saved game remembers which systems the mission had switched on by then
    if (ctx.restore && ctx.restore->Find("features")) mFeatures = GameFeatures::FromScenario(*ctx.restore);
    if (mFeatures.family) {
        mFamily.InitFromScenario(ini);
        if (ctx.restore) mFamily.Read(*ctx.restore);
    }
    WorldTuning& tuning = mWorld.Tuning();
    tuning.damageScale = ini.GetFloat("combat", "damagescale", 1.f);
    const Difficulty difficulty = (Difficulty)std::clamp(ctx.difficulty, 0, 2);
    tuning.playerDamageTaken = PlayerDamageTaken(difficulty);
    tuning.enemyDamageTaken = EnemyDamageTaken(difficulty);

    if (ctx.restore) {   // a saved game: buildings opened during play, and ids above the saved ones
        for (const std::string& idText : SplitList(ctx.restore->Get("world", "openbuildings")))
            OpenBuildingNow(ctx, std::atoi(idText.c_str()));
        mWorld.SetNextId(ctx.restore->GetInt("world", "nextid", 1));
        mTime = ctx.restore->GetFloat("world", "time", 0);
        mWorldTime = ctx.restore->GetFloat("world", "worldtime", mTime);
    }
    if (mFeatures.economy) StartEconomy(ctx, ctx.restore);

    const uint32_t seed = (uint32_t)ini.GetInt("units", "seed", 7);
    const float poorPercentage = ctx.level.Info().GetFloat("environment", "poorpercentage", 20.f);
    mWorld.SpawnCivilians(ini.GetInt("units", "civilians", 40), seed, poorPercentage,
                          ListOrDefault(ini.Get("units", "civiliantypes"), World::DefaultCivilianTypes()));
    mWorld.SpawnTraffic(ini.GetInt("units", "traffic", 6), seed + 1, ctx.renderer.Models(),
                        ListOrDefault(ini.Get("units", "traffictypes"), World::DefaultTrafficTypes()));
    if (ctx.restore) {
        RestoreUnits(ctx, *ctx.restore);
    } else {
        SpawnPlayerUnits(ini);
        SpawnEnemies(ini);
        SpawnPlayerCar(ctx, ini);
    }

    mWorld.onBoard = [this](Agent& agent, Car& car) {
        if (agent.team != Team::Player) return;
        car.selected = true;
        Say(agent.name + " gets into the " + car.vehicle.type->id);
    };
    mWorld.onDeath = [this](Agent& victim, Agent*) {
        if (victim.team == Team::Player) Say(victim.name + " is down!");
    };
    if (ctx.automatedTest && !ctx.restore) StartTestSequence(ini);
    return true;
}

// ================================================================================================ saving

bool TacticalMode::CanSave(std::string& reason) const {
    if (!PlayerInputEnabled()) {
        reason = "You cannot save right now.";
        return false;
    }
    return true;
}

void TacticalMode::WriteSave(SaveWriter& out) {
    out.Section("Features");
    out.Set("Family", mFeatures.family);
    out.Set("Economy", mFeatures.economy);
    out.Set("Recruiting", mFeatures.recruiting);
    out.Set("Phone", mFeatures.phone);
    out.Set("Dynasty", mFeatures.dynasty);
    if (mFeatures.family) mFamily.Write(out);
    if (mEconomy.Ready()) mEconomy.Write(out);
    out.Section("World");
    out.Set("NextId", mWorld.NextId());
    out.Set("Time", mTime);
    out.Set("WorldTime", mWorldTime);
    std::string open;
    for (int id : mOpenBuildings) open += (open.empty() ? "" : ",") + std::to_string(id);
    out.Set("OpenBuildings", open);

    // the gang first (in order: the first one leads), then everybody else who matters
    std::vector<const Agent*> units;
    for (int id : mPlayerIds)
        if (const Agent* a = mWorld.FindAgent(id)) units.push_back(a);
    for (const Agent& a : mWorld.Agents())
        if (a.team != Team::Civilian && std::find(units.begin(), units.end(), &a) == units.end()) units.push_back(&a);
    int n = 0;
    for (const Agent* a : units) {
        if (!a->alive) continue;
        out.Section("Unit" + std::to_string(++n));
        out.Set("Id", a->id);
        out.Set("Type", a->type->Id());
        out.Set("Team", TeamName(a->team));
        out.Set("Name", a->name);
        out.Set("X", a->position.x);
        out.Set("Z", a->position.z);
        out.Set("Yaw", a->yaw);
        out.Set("Health", a->health);
        out.Set("Weapon", a->weapon ? a->weapon->id : std::string());
        out.Set("Ammo", a->ammo);
        out.Set("Vehicle", a->vehicleId);
        out.Set("Skin", a->skin);
        out.Set("Selected", a->selected);
        out.Set("Idle", a->idleState);
        const bool gang = std::find(mPlayerIds.begin(), mPlayerIds.end(), a->id) != mPlayerIds.end();
        const bool enemy = std::find(mEnemyIds.begin(), mEnemyIds.end(), a->id) != mEnemyIds.end();
        out.Set("List", gang ? "player" : enemy ? "enemy" : "");
    }
    n = 0;
    for (const Car& car : mWorld.Cars()) {
        if (car.traffic) continue;
        out.Section("Car" + std::to_string(++n));
        out.Set("Id", car.id);
        out.Set("Type", car.vehicle.type->id);
        out.Set("X", car.vehicle.position.x);
        out.Set("Z", car.vehicle.position.z);
        out.Set("Yaw", car.vehicle.yaw);
        out.Set("Parked", car.parked);
        out.Set("Selected", car.selected);
        std::string passengers;
        for (int id : car.passengers) passengers += (passengers.empty() ? "" : ",") + std::to_string(id);
        out.Set("Passengers", passengers);
    }
}

void TacticalMode::RestoreUnits(GameContext& ctx, const IniFile& save) {
    for (const IniFile::Section& section : save.Sections()) {
        if (StartsWith(section.name, "unit")) {
            const Vec3 position(section.GetFloat("x"), 0, section.GetFloat("z"));
            Agent* a = mWorld.Spawn(SaveValue(section, "type"), ParseTeam(SaveValue(section, "team")), position,
                                    section.GetFloat("yaw"));
            if (!a) continue;
            a->id = section.GetInt("id", a->id);
            a->name = SaveValue(section, "name", a->name);
            a->health = std::min(a->maxHealth, section.GetFloat("health", a->health));
            mWorld.GiveWeapon(*a, SaveValue(section, "weapon"));
            a->ammo = section.GetInt("ammo", a->ammo);
            a->vehicleId = section.GetInt("vehicle", 0);
            a->skin = section.GetInt("skin", a->skin);
            a->selected = section.GetInt("selected", 0) != 0;
            a->idleState = SaveValue(section, "idle", "idle");
            const std::string list = SaveValue(section, "list");
            if (list == "player") mPlayerIds.push_back(a->id);
            if (list == "enemy") mEnemyIds.push_back(a->id);
        } else if (StartsWith(section.name, "car")) {
            const Vec3 position(section.GetFloat("x"), 0, section.GetFloat("z"));
            Car* car = mWorld.SpawnCar(SaveValue(section, "type"), position, section.GetFloat("yaw"), false,
                                       ctx.renderer.Models());
            if (!car) continue;
            car->id = section.GetInt("id", car->id);
            car->parked = section.GetInt("parked", 1) != 0;
            car->selected = section.GetInt("selected", 0) != 0;
            for (const std::string& id : SplitList(SaveValue(section, "passengers")))
                car->passengers.push_back(std::atoi(id.c_str()));
        }
    }
    LogInfo("restored %zu gang members, %zu enemies", mPlayerIds.size(), mEnemyIds.size());
}

void TacticalMode::OpenBuildings(GameContext& ctx, const IniFile& ini) {
    for (const std::string& idText : SplitList(ini.Get("city", "openbuildings")))
        OpenBuildingNow(ctx, std::atoi(idText.c_str()));
}

bool TacticalMode::OpenBuildingNow(GameContext& ctx, int buildingId) {
    const std::vector<LevelBuilding>& buildings = ctx.level.Buildings();
    if (buildingId < 0 || buildingId >= (int)buildings.size()) {
        LogWarn("OpenBuildings: no building %d in this level", buildingId);
        return false;
    }
    if (std::find(mOpenBuildings.begin(), mOpenBuildings.end(), buildingId) != mOpenBuildings.end()) return true;
    if (!mWorld.OpenBuilding(buildings[buildingId])) return false;
    mOpenBuildings.push_back(buildingId);
    return true;
}

void TacticalMode::AppendViewers(std::vector<Vec3>& out) const {
    for (const Agent& a : mWorld.Agents())
        if (a.team == Team::Player && a.alive && !a.InVehicle()) out.push_back(a.position);
}

void TacticalMode::SpawnPlayerUnits(const IniFile& ini) {
    Vec3 start(100, 0, 100);
    ParseXZ(ini.Get("units", "playerstart"), start);
    const float facing = ini.GetFloat("units", "playerfacing", 180.f) * kDegrees;
    const std::vector<std::string> weapons = SplitList(ini.Get("units", "playerweapons"));
    int placed = 0;
    for (const std::string& id : SplitList(ini.Get("units", "player", "HERO,HENCHMAN,HENCHMAN"))) {
        const Vec3 offset((float)(placed % 3) * 1.2f, 0, (float)(placed / 3) * 1.2f);   // three abreast
        Agent* a = mWorld.Spawn(id, Team::Player, start + offset, facing);
        if (!a) continue;
        if (placed < (int)weapons.size()) mWorld.GiveWeapon(*a, weapons[placed]);
        a->selected = true;
        mPlayerIds.push_back(a->id);
        ++placed;
    }
}

void TacticalMode::SpawnEnemies(const IniFile& ini) {
    for (int n = 1;; ++n) {
        const std::vector<std::string> parts = SplitList(ini.Get("units", "enemy" + std::to_string(n)));
        if (parts.size() < 3) break;
        const Vec3 position((float)std::atof(parts[1].c_str()), 0, (float)std::atof(parts[2].c_str()));
        const float facing = parts.size() > 3 ? (float)std::atof(parts[3].c_str()) * kDegrees : 0.f;
        Agent* a = mWorld.Spawn(parts[0], Team::Enemy, position, facing);
        if (!a) continue;
        if (parts.size() > 4) mWorld.GiveWeapon(*a, parts[4]);
        mEnemyIds.push_back(a->id);
    }
}

void TacticalMode::SpawnPlayerCar(GameContext& ctx, const IniFile& ini) {
    const std::vector<std::string> parts = SplitList(ini.Get("units", "playercar"));
    if (parts.size() < 3) return;
    const float x = (float)std::atof(parts[1].c_str()), z = (float)std::atof(parts[2].c_str());
    const float yawDegrees = parts.size() > 3 ? (float)std::atof(parts[3].c_str()) : 0.f;
    if (Car* car = mWorld.SpawnCar(parts[0], Vec3(x, 0, z), yawDegrees * kDegrees, false, ctx.renderer.Models()))
        car->parked = true;
}

// ================================================================================================ frame

void TacticalMode::Update(GameContext& ctx, float dt) {
    mTime += dt;
    mWorldTime += dt * TimeScale();
    mWorld.Update(dt * TimeScale());
    if (ActiveEconomy()) UpdateEconomy(ctx, dt * TimeScale());
    if (mTest.active) UpdateTestSequence(ctx);
    Renderer& renderer = ctx.renderer;
    mWorld.AppendDraws(renderer, IsNight(ctx.clock.hour), mTime);

    // the order marker grows and fades
    if (mTime - mMarkerTime < kMarkerSeconds) {
        if (const GpuModel* marker = renderer.Models().Get(kMoveMarkerModel)) {
            DynamicDraw d;
            d.model = marker;
            for (const GpuLayer& layer : marker->layers) d.layers.push_back(&layer);
            d.world = Mat4::Translate(mMarker + Vec3(0, 0.08f, 0)) * Mat4::Scale(1.f + (mTime - mMarkerTime) * 0.4f);
            d.blend = BlendMode::Additive;
            d.emissive = 1;
            d.tint = mMarkerTint;
            renderer.dynamics.push_back(d);
        }
    }
}

bool TacticalMode::HandleEvent(GameContext& ctx, const SDL_Event& e) {
    if (!PlayerInputEnabled()) return false;
    switch (e.type) {
    case SDL_MOUSEBUTTONDOWN:
        if (OverEconomyPanel(ctx, e.button.x, e.button.y)) return false;   // the panel's buttons get it
        if (e.button.button == SDL_BUTTON_LEFT) {
            mDragging = true;
            mDragStartX = mDragEndX = e.button.x;
            mDragStartY = mDragEndY = e.button.y;
        } else if (e.button.button == SDL_BUTTON_RIGHT) {
            mRightDownX = e.button.x;
            mRightDownY = e.button.y;
        }
        return false;   // the App still tracks the mouse
    case SDL_MOUSEMOTION:
        if (mDragging) {
            mDragEndX = e.motion.x;
            mDragEndY = e.motion.y;
        }
        return false;
    case SDL_MOUSEBUTTONUP:
        if (e.button.button == SDL_BUTTON_LEFT && mDragging) {
            mDragging = false;
            if (IsDragBox()) BoxSelect(ctx);
            else ClickSelect(ctx, e.button.x, e.button.y, (SDL_GetModState() & KMOD_SHIFT) != 0);
        } else if (e.button.button == SDL_BUTTON_RIGHT) {
            // a right drag rotates the camera; only a right click gives an order
            if (std::abs(e.button.x - mRightDownX) + std::abs(e.button.y - mRightDownY) < 6) {
                const Uint32 now = SDL_GetTicks();
                const bool run = now - mLastRightClick < kDoubleClickMs || (SDL_GetModState() & KMOD_CTRL);
                mLastRightClick = now;
                GiveOrder(ctx, e.button.x, e.button.y, run);
            }
        }
        return false;
    case SDL_KEYDOWN:
        if (e.key.keysym.sym == SDLK_SPACE) {
            Vec3 centre;
            if (SelectionCentre(centre)) ctx.camera.target = centre;
            return true;
        }
        if (e.key.keysym.sym == SDLK_x) {
            UnloadSelectedCars();
            return true;
        }
        return false;
    default:
        return false;
    }
}

std::string TacticalMode::HelpLine() const {
    return "Left click / drag: select  -  right click: move, attack, get in  -  double right click: run  -  "
           "X: get out  -  Space: centre";
}

// ================================================================================================ HUD

void TacticalMode::DrawHud(GameContext& ctx) {
    Ui& ui = ctx.ui;
    const UiFont* font = ui.Font("impact", 19);
    const UiFont* small = ui.Font("impact", 17);
    DrawHealthBars(ctx);
    if (mDragging && IsDragBox()) DrawSelectionBox(ctx);
    if (PlayerInputEnabled()) DrawSelectionPanel(ctx);
    if (mFeatures.family) DrawFamilyHud(ctx);
    mInfoRect = mDealRect = Rect{};
    if (ActiveEconomy()) {
        DrawMoneyPops(ctx);
        if (mDealBusiness < 0 || !PlayerInputEnabled()) DrawBusinessPanel(ctx);   // the dialog shows it all
        if (PlayerInputEnabled()) DrawDealDialog(ctx);
    }

    const long civilians = std::count_if(mWorld.Agents().begin(), mWorld.Agents().end(), [this](const Agent& a) {
        return a.team == Team::Civilian && !(mEconomy.Ready() && mEconomy.ManagedBy(a.id));
    });
    char info[96];
    std::snprintf(info, sizeof(info), "%ld civilians  -  %zu cars", civilians, mWorld.Cars().size());
    ui.Text(small, info, 12, 36, {0.85f, 0.85f, 0.85f, 0.9f});

    const float age = mTime - mMessageTime;
    if (age < kMessageSeconds)
        ui.TextCentered(font, mMessage, 512, 80, {1, 0.9f, 0.5f, 1.f - std::max(0.f, age - (kMessageSeconds - 1))});
}

// The family's resource bar (money with the original's spinning coin) and leader bar (the boss and the
// capos with their health; the original's frames from data/user_interface/leaderbar/).
void TacticalMode::DrawFamilyHud(GameContext& ctx) {
    Ui& ui = ctx.ui;
    const float right = ui.VisibleLeft() + ui.VisibleWidth();

    // --- resource bar: money (top right, under the clock)
    char money[32];
    std::snprintf(money, sizeof(money), "$ %d", mFamily.money);
    const UiFont* font = ui.Font("impact", 23);
    const float moneyW = ui.TextWidth(font, money) + 46;
    ui.Rect(right - moneyW - 10, 32, moneyW, 30, {0, 0, 0, 0.55f});
    if (const UiImage* coins = ui.Image("data/user_interface/leaderbar/coinanim.png")) {
        const int frame = (int)(mTime * 12) % 16;   // 16 frames of 16 x 16 in a row
        ui.Draw(coins, right - moneyW - 4, 39, 16, 16, {}, frame / 16.f, 0, (frame + 1) / 16.f, 1);
    }
    ui.Text(font, money, right - moneyW + 18, 34, {1, 0.85f, 0.35f, 1});

    // --- leader bar (right edge): the boss, then the player's leaders
    std::vector<const Agent*> leaders;
    if (const Agent* boss = mWorld.FindAgent(mFamily.bossId); boss && boss->alive) leaders.push_back(boss);
    if (!mPlayerIds.empty())
        if (const Agent* capo = mWorld.FindAgent(mPlayerIds.front()); capo && capo->alive) leaders.push_back(capo);
    const float slot = 84, x = right - slot - 8;
    float y = 72;
    const UiFont* name = ui.Font("impact", 15);
    for (const Agent* a : leaders) {
        const bool isBoss = a->id == mFamily.bossId;
        ui.Draw(ui.Image("data/user_interface/leaderbar/boss_background.png"), x, y, slot, slot);
        if (a->selected) ui.Draw(ui.Image("data/user_interface/leaderbar/boss_selected.png"), x, y, slot, slot);
        ui.TextCentered(name, isBoss ? "BOSS" : "CAPO", x + slot * 0.5f, y + 12, {0.35f, 0.9f, 1, 1});
        ui.TextCentered(name, a->name, x + slot * 0.5f, y + 34, {1, 0.85f, 0.4f, 1});
        // health in the black strip at the bottom of the frame
        const float h = std::clamp(a->health / std::max(1.f, a->maxHealth), 0.f, 1.f);
        ui.Rect(x + 10, y + slot - 16, (slot - 20) * h, 5, {0.2f + 0.8f * (1 - h), 0.9f * h, 0.15f, 1});
        if (ui.Hover(x, y, slot, slot) && ui.Clicked()) ctx.camera.target = a->position;   // look at him
        y += slot + 6;
    }
}

void TacticalMode::DrawHealthBars(GameContext& ctx) {
    Ui& ui = ctx.ui;
    for (const Agent& a : mWorld.Agents()) {
        if (!a.alive || a.InVehicle() || a.team == Team::Civilian) continue;
        const bool interesting = a.selected || a.targetId || a.health < a.maxHealth;
        if (!interesting) continue;
        float x, y;
        if (!ProjectToCanvas(ctx, a.position + Vec3(0, a.type->Height() + 0.35f, 0), x, y)) continue;
        const float fraction = std::clamp(a.health / std::max(1.f, a.maxHealth), 0.f, 1.f);
        const float w = 34, h = 4;
        ui.Rect(x - w / 2 - 1, y - 1, w + 2, h + 2, {0, 0, 0, 0.7f});
        const UiColor color = a.team == Team::Enemy ? UiColor{0.9f, 0.2f, 0.15f, 1}
                                                    : UiColor{1.f - fraction, 0.35f + 0.6f * fraction, 0.2f, 1};
        ui.Rect(x - w / 2, y, w * fraction, h, color);
    }
}

void TacticalMode::DrawSelectionPanel(GameContext& ctx) {
    Ui& ui = ctx.ui;
    const UiFont* font = ui.Font("impact", 19);
    const UiFont* small = ui.Font("impact", 17);

    // selected units (bottom left): name, what they do, health, ammo
    std::vector<const Agent*> selected;
    for (const Agent& a : mWorld.Agents())
        if (a.selected) selected.push_back(&a);
    const size_t shown = std::min<size_t>(selected.size(), 4);
    const float panelY = 640;
    if (shown > 0) {
        ui.Rect(10, panelY - 6, 390, 22.f * shown + 12, {0, 0, 0, 0.55f});
        for (size_t i = 0; i < shown; ++i) {
            const Agent& a = *selected[i];
            const char* state = a.targetId ? (a.reloading ? "reloading" : "fighting")
                                : !a.IsMoving() ? "standing" : a.running ? "running" : "walking";
            char stats[64];
            if (a.Armed() && a.weapon->magazine > 0)
                std::snprintf(stats, sizeof(stats), "%d hp  %s %d/%d", (int)a.health, a.weapon->name.c_str(), a.ammo, a.weapon->magazine);
            else
                std::snprintf(stats, sizeof(stats), "%d hp", (int)a.health);
            ui.Text(font, a.name, 20, panelY + i * 22.f, {1, 0.85f, 0.4f, 1});
            ui.Text(small, state, 150, panelY + 2 + i * 22.f, {0.85f, 0.85f, 0.85f, 1});
            ui.Text(small, stats, 240, panelY + 2 + i * 22.f, {0.75f, 0.75f, 0.75f, 1});
        }
    }

    // selected car (bottom right): who is inside
    for (const Car& car : mWorld.Cars()) {
        if (!car.selected || car.traffic) continue;
        const float x = 714, y = 640 - 22.f * std::max<size_t>(car.passengers.size(), 1);
        ui.Rect(x - 10, y - 6, 310, 22.f * (car.passengers.size() + 1) + 12, {0, 0, 0, 0.55f});
        const char* state = !car.HasDriver() ? "parked - nobody inside"
                            : car.routeIndex < car.route.size() ? "driving" : "waiting";
        ui.Text(font, car.vehicle.type->id, x, y, {1, 0.85f, 0.4f, 1});
        ui.Text(small, state, x + 120, y + 2, {0.85f, 0.85f, 0.85f, 1});
        float row = y + 22;
        for (int id : car.passengers)
            if (const Agent* a = mWorld.FindAgent(id)) {
                ui.Text(small, "  " + a->name, x, row, {0.85f, 0.85f, 0.85f, 1});
                row += 22;
            }
        break;
    }
}

void TacticalMode::DrawSelectionBox(GameContext& ctx) {
    float ax, ay, bx, by;
    WindowToCanvas(ctx, std::min(mDragStartX, mDragEndX), std::min(mDragStartY, mDragEndY), ax, ay);
    WindowToCanvas(ctx, std::max(mDragStartX, mDragEndX), std::max(mDragStartY, mDragEndY), bx, by);
    const UiColor fill{0.3f, 1.f, 0.3f, 0.12f}, edge{0.4f, 1, 0.4f, 0.9f};
    Ui& ui = ctx.ui;
    ui.Rect(ax, ay, bx - ax, by - ay, fill);
    ui.Rect(ax, ay, bx - ax, 1.5f, edge);
    ui.Rect(ax, by, bx - ax, 1.5f, edge);
    ui.Rect(ax, ay, 1.5f, by - ay, edge);
    ui.Rect(bx, ay, 1.5f, by - ay, edge);
}

// ================================================================================================ selection

void TacticalMode::Say(const std::string& message) {
    mMessage = message;
    mMessageTime = mTime;
}

bool TacticalMode::IsDragBox() const {
    return std::abs(mDragEndX - mDragStartX) + std::abs(mDragEndY - mDragStartY) > kDragThresholdPixels;
}

void TacticalMode::ClearSelection() {
    for (Agent& a : mWorld.Agents()) a.selected = false;
    for (Car& c : mWorld.Cars()) c.selected = false;
}

Agent* TacticalMode::AgentUnderCursor(GameContext& ctx, int windowX, int windowY) {
    Vec3 ground;
    if (!PickGround(ctx, windowX, windowY, ground)) return nullptr;
    // people are clicked on their bodies, above the ground point: also test a bit lower on screen
    Agent* agent = mWorld.AgentAt(ground, 1.2f);
    Vec3 below;
    if (!agent && PickGround(ctx, windowX, windowY + 25, below)) agent = mWorld.AgentAt(below, 1.0f);
    return agent && agent->alive ? agent : nullptr;
}

void TacticalMode::ClickSelect(GameContext& ctx, int windowX, int windowY, bool addToSelection) {
    Vec3 ground;
    if (!PickGround(ctx, windowX, windowY, ground)) return;
    if (!addToSelection) ClearSelection();
    Economy* economy = ActiveEconomy();
    if (Agent* agent = AgentUnderCursor(ctx, windowX, windowY)) {
        agent->selected = true;
        Say(agent->name + (agent->team == Team::Player ? "" : "  (not your unit)"));
        if (economy)
            if (const Business* b = economy->ManagedBy(agent->id)) mInfoBusiness = b->index;
        return;
    }
    if (Car* car = mWorld.CarAt(ground)) {
        car->selected = true;
        Say("Vehicle: " + car->vehicle.type->id + " - right click a street to drive there");
        return;
    }
    // a click on a business shows what it is worth
    if (economy) {
        const Business* b = economy->At(ground);
        mInfoBusiness = b ? b->index : -1;
    }
}

void TacticalMode::BoxSelect(GameContext& ctx) {
    const int x0 = std::min(mDragStartX, mDragEndX), x1 = std::max(mDragStartX, mDragEndX);
    const int y0 = std::min(mDragStartY, mDragEndY), y1 = std::max(mDragStartY, mDragEndY);
    ClearSelection();
    int count = 0;
    for (Agent& a : mWorld.Agents()) {
        if (a.team != Team::Player || !a.alive || a.InVehicle()) continue;
        float cx, cy, wx, wy;
        if (!ProjectToCanvas(ctx, a.position + Vec3(0, 0.9f, 0), cx, cy)) continue;   // body centre
        CanvasToWindow(ctx, cx, cy, wx, wy);
        if (wx >= x0 && wx <= x1 && wy >= y0 && wy <= y1) {
            a.selected = true;
            ++count;
        }
    }
    Say(std::to_string(count) + " units selected");
}

void TacticalMode::GiveOrder(GameContext& ctx, int windowX, int windowY, bool run) {
    Vec3 target;
    if (!PickGround(ctx, windowX, windowY, target)) return;
    if (OverEconomyPanel(ctx, windowX, windowY)) return;
    std::vector<Agent*> units;
    for (Agent& a : mWorld.Agents())
        if (a.selected && a.team == Team::Player && a.alive) units.push_back(&a);
    GetAudio().PlaySound(kOrderSound, 0.5f);
    mPendingDeal = -1;   // any new order ends a walk to a store manager

    // right click on an enemy: attack
    Agent* clicked = AgentUnderCursor(ctx, windowX, windowY);
    if (clicked && clicked->team == Team::Enemy && !units.empty()) {
        for (Agent* a : units) mWorld.Attack(*a, *clicked, true);
        mMarker = clicked->position;
        mMarkerTime = mTime;
        mMarkerTint = Vec3(1.f, 0.3f, 0.2f);
        Say("Attack " + clicked->name + "!");
        return;
    }

    // right click on a store manager: go and talk to him (the EXTORT / TAKE OVER dialog)
    if (Economy* economy = ActiveEconomy(); economy && clicked && !units.empty())
        if (const Business* b = economy->ManagedBy(clicked->id)) {
            mDealUnits.clear();
            for (size_t i = 0; i < units.size(); ++i) {
                units[i]->targetId = 0;
                // in front of his counter, on the customers' side
                const float angle = i * 2.39996f, radius = i == 0 ? 0.f : 0.9f * std::sqrt((float)i);
                mWorld.MoveTo(*units[i], b->customerSpot + Vec3(std::cos(angle) * radius, 0, std::sin(angle) * radius), run);
                mDealUnits.push_back(units[i]->id);
            }
            mPendingDeal = b->index;
            mInfoBusiness = b->index;
            mMarker = clicked->position;
            mMarkerTime = mTime;
            mMarkerTint = Vec3(1.f, 0.85f, 0.3f);
            Say("Go and talk to the store manager");
            return;
        }

    // right click on your own car: get in
    Car* clickedCar = mWorld.CarAt(target);
    if (clickedCar && !clickedCar->traffic && !units.empty()) {
        for (Agent* a : units) mWorld.Board(*a, *clickedCar);
        Say("Get in the car!");
        return;
    }

    int accepted = 0;
    for (size_t i = 0; i < units.size(); ++i) {
        units[i]->targetId = 0;   // a move order ends an attack
        units[i]->orderedAttack = false;
        // spread the group on a sunflower spiral around the target so they do not bunch up
        const float angle = i * 2.39996f, radius = i == 0 ? 0.f : 1.1f * std::sqrt((float)i);
        mWorld.MoveTo(*units[i], target + Vec3(std::cos(angle) * radius, 0, std::sin(angle) * radius), run);
        if (!units[i]->path.empty()) ++accepted;
    }
    for (Car& c : mWorld.Cars())
        if (c.selected) {
            if (!c.HasDriver()) {
                Say("Nobody is in the car - select your men and right click the car");
                continue;
            }
            mWorld.DriveTo(c, target);
            if (!c.route.empty()) ++accepted;
        }
    mMarker = target;
    mMarkerTime = mTime;
    mMarkerTint = Vec3(0.4f, 1.f, 0.4f);
    if (accepted == 0 && !units.empty()) Say("Can't go there");
}

void TacticalMode::UnloadSelectedCars() {
    for (Car& car : mWorld.Cars()) {
        if (!car.selected || car.passengers.empty()) continue;
        const std::vector<int> passengers = car.passengers;
        mWorld.Unload(car);
        car.selected = false;
        for (int id : passengers)
            if (Agent* a = mWorld.FindAgent(id)) a->selected = true;
        Say("Everybody out");
    }
}

// ================================================================================================ features

bool TacticalMode::HasFeature(const std::string& nameIn) const {
    const std::string name = ToLower(Trim(nameIn));
    return name == "family" ? mFeatures.family : name == "economy" ? mFeatures.economy
           : name == "recruiting" ? mFeatures.recruiting : name == "phone" ? mFeatures.phone
           : name == "dynasty" ? mFeatures.dynasty : false;
}

bool TacticalMode::SetFeature(GameContext& ctx, const std::string& nameIn, bool on) {
    const std::string name = ToLower(Trim(nameIn));
    bool* flag = name == "family" ? &mFeatures.family : name == "economy" ? &mFeatures.economy
                 : name == "recruiting" ? &mFeatures.recruiting : name == "phone" ? &mFeatures.phone
                 : name == "dynasty" ? &mFeatures.dynasty : nullptr;
    if (!flag) {
        LogWarn("setfeature: unknown feature '%s'", nameIn.c_str());
        return false;
    }
    *flag = on;
    if (on && !mFeatures.family) {   // every system builds on the family
        mFeatures.family = true;
        mFamily.InitFromScenario(ctx.scenario.ini);
    }
    if (mFeatures.economy && !mEconomy.Ready()) StartEconomy(ctx, nullptr);
    LogInfo("feature %s %s", name.c_str(), on ? "on" : "off");
    return true;
}

// ================================================================================================ economy

void TacticalMode::StartEconomy(GameContext& ctx, const IniFile* save) {
    mEconomy.Init(ctx.level, mWorld, (uint32_t)ctx.scenario.ini.GetInt("units", "seed", 7) + 11);
    for (int id : mEconomy.BuildingsToOpen()) OpenBuildingNow(ctx, id);
    mEconomy.SetFamilyName(kPlayerFamily, mFamily.name);
    mEconomy.onCollect = [this](int family, int amount) {
        if (family == kPlayerFamily) mFamily.money += amount;
    };
    if (save) mEconomy.Read(*save);
}

void TacticalMode::UpdateEconomy(GameContext& ctx, float dt) {
    (void)ctx;
    const float before = mWorldTime - dt;
    mEconomy.Update(dt, mWorldTime);
    if ((int)(before / 30.f) != (int)(mWorldTime / 30.f)) {   // a line in the log every 30 s (tests read it)
        int owned = 0, extorted = 0, ours = 0, made = 0;
        for (const Business& b : mEconomy.Businesses()) {
            owned += b.owner == kPlayerFamily;
            extorted += b.extortioner == kPlayerFamily;
            if (b.owner == kPlayerFamily || b.extortioner == kPlayerFamily) {
                ours += mEconomy.Customers(b.index);
                made += b.earnedTotal;
            }
        }
        LogInfo("economy: %d customers (%d in your businesses), family money %d, %d owned, %d extorted, made %d",
                mEconomy.CustomersTotal(), ours, mFamily.money, owned, extorted, made);
    }
    for (const EconomyEvent& e : mEconomy.TakeEvents()) {
        if (e.family != kPlayerFamily) continue;
        const bool big = e.kind == EconomyEvent::Kind::Collected;
        mMoneyPops.push_back({e.position + Vec3(0, big ? 2.4f : 2.0f, 0), "+" + Dollars(e.amount), mTime, big});
        if (big) {
            GetAudio().PlaySound(kCollectSound, 0.7f);
            Say("Collected " + Dollars(e.amount));
        }
    }
    mMoneyPops.erase(std::remove_if(mMoneyPops.begin(), mMoneyPops.end(),
                                    [&](const MoneyPop& p) { return mTime - p.born > (p.big ? 2.5f : 1.4f); }),
                     mMoneyPops.end());

    std::vector<Business>& businesses = mEconomy.Businesses();
    auto manager = [&](int business) -> Agent* {
        if (business < 0 || business >= (int)businesses.size()) return nullptr;
        Agent* m = mWorld.FindAgent(businesses[business].storeManagerId);
        return m && m->alive ? m : nullptr;
    };
    // near the store manager: next to him, or at his counter (he usually stands behind a bar)
    auto unitsNear = [&](const Agent& m, float radius) {
        const Vec3 spot = businesses[mPendingDeal >= 0 ? mPendingDeal : mDealBusiness].customerSpot;
        for (int id : mDealUnits)
            if (const Agent* a = mWorld.FindAgent(id); a && a->alive && !a->InVehicle() &&
                (DistanceXZ(a->position, m.position) < radius || DistanceXZ(a->position, spot) < radius - 1.f))
                return true;
        return false;
    };
    // the men walk to the store manager; the dialog opens when one of them is there
    if (mPendingDeal >= 0) {
        Agent* m = manager(mPendingDeal);
        if (!m) {
            mPendingDeal = -1;
        } else if (unitsNear(*m, kDealDistance)) {
            mDealBusiness = mPendingDeal;
            mPendingDeal = -1;
            for (int id : mDealUnits)
                if (Agent* a = mWorld.FindAgent(id); a && DistanceXZ(a->position, m->position) < kDealDistance + 2.f) {
                    a->path.clear();
                    a->pathIndex = 0;
                }
        } else if (std::none_of(mDealUnits.begin(), mDealUnits.end(), [&](int id) {
                       const Agent* a = mWorld.FindAgent(id);
                       return a && a->alive && a->IsMoving();
                   })) {
            mPendingDeal = -1;
            Say("Can't get to the store manager");
        }
    }
    if (mDealBusiness >= 0) {
        Agent* m = manager(mDealBusiness);
        if (!m || !unitsNear(*m, kDealLeaveDistance)) mDealBusiness = -1;   // he is gone, or so are we
    }
}

void TacticalMode::OpenBusinessPanel(int business, const std::vector<int>* dealUnits) {
    mInfoBusiness = business;
    if (dealUnits && business >= 0) {
        mDealBusiness = business;
        mDealUnits = *dealUnits;
    }
}

bool TacticalMode::OverEconomyPanel(GameContext& ctx, int windowX, int windowY) const {
    if (!mFeatures.economy) return false;
    float x, y;
    WindowToCanvas(ctx, windowX, windowY, x, y);
    for (const Rect& r : {mInfoRect, mDealRect})
        if (r.w > 0 && x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h) return true;
    return false;
}

void TacticalMode::DrawMoneyPops(GameContext& ctx) {
    Ui& ui = ctx.ui;
    for (const MoneyPop& p : mMoneyPops) {
        const float age = mTime - p.born, life = p.big ? 2.5f : 1.4f;
        float x, y;
        if (!ProjectToCanvas(ctx, p.position + Vec3(0, age * (p.big ? 0.8f : 1.2f), 0), x, y)) continue;
        const float alpha = std::clamp((life - age) / 0.5f, 0.f, 1.f);
        const UiFont* font = ui.Font("impact", p.big ? 26 : 18);
        ui.TextCentered(font, p.text, x + 1.5f, y + 1.5f, {0, 0, 0, alpha * 0.7f});
        ui.TextCentered(font, p.text, x, y, p.big ? UiColor{0.45f, 1.f, 0.4f, alpha} : UiColor{1.f, 0.85f, 0.3f, alpha});
    }
}

void TacticalMode::DrawBusinessPanel(GameContext& ctx) {
    std::vector<Business>& businesses = mEconomy.Businesses();
    if (mInfoBusiness < 0 || mInfoBusiness >= (int)businesses.size()) return;
    const Business& b = businesses[mInfoBusiness];
    Ui& ui = ctx.ui;
    const float w = 360, h = 262;
    const float x = ui.VisibleLeft() + ui.VisibleWidth() - w - 12, y = 268;
    mInfoRect = {x, y, w, h};
    ui.Panel(x, y, w, h, b.Name());
    const UiFont* font = ui.Font("palatinolinotype", 19);
    const UiFont* small = ui.Font("impact", 16);
    const UiColor label{0.6f, 0.8f, 0.9f, 1}, value{0.95f, 0.93f, 0.88f, 1}, gold{1, 0.82f, 0.35f, 1};
    float row = y + 46;
    auto line = [&](const std::string& name, const std::string& text, UiColor color) {
        ui.Text(font, name, x + 16, row, label, 0.9f);
        ui.Text(font, text, x + 168, row, color, 0.9f);
        row += 23;
    };
    line("Kind", KindLabel(b.kind), value);
    if (b.MakesMoney()) {
        std::string spend = Dollars(b.frontPart->baseRevenue);
        if (b.backPart && b.backPart->baseRevenue > 0) spend += " / " + Dollars(b.backPart->baseRevenue) + " back";
        line("Customers spend", spend, value);
    } else {
        line("Customers", "none - makes no money", value);
    }
    line("Owner", b.owner == kNoFamily ? "nobody" : mEconomy.FamilyName(b.owner), b.owner == kPlayerFamily ? gold : value);
    line("Extorted by",
         b.extortioner == kNoFamily ? "nobody" : mEconomy.FamilyName(b.extortioner) + " (" + std::to_string(b.extortShare) + "%)",
         b.extortioner == kPlayerFamily ? gold : value);
    line("Take over", b.CanBeOwned() ? Dollars(b.Cost()) : "not possible", value);
    line("Made (10 min)", Dollars(b.earnedPeriod) + "   (" + std::to_string(mEconomy.Customers(b.index)) + " customers)", value);
    const int waiting = (b.owner == kPlayerFamily ? b.ownerTill : 0) + (b.extortioner == kPlayerFamily ? b.extortTill : 0);
    if (b.owner == kPlayerFamily || b.extortioner == kPlayerFamily)
        line("To collect", Dollars(waiting) + (waiting > 0 ? "  - send a man in" : ""), gold);
    const std::string hint = b.hasCounter ? "Right click the store manager with your men to deal with him"
                                          : "Nobody here to deal with";
    ui.Text(small, hint, x + 16, y + h - 30, {0.85f, 0.85f, 0.85f, 0.8f});
    // close (x) in the corner
    const float cx = x + w - 30, cy = y + 8;
    const bool hover = ui.Hover(cx, cy, 22, 22);
    ui.TextCentered(ui.Font("impact", 21), "X", cx + 11, cy, hover ? gold : value);
    if (hover && ui.Clicked()) mInfoBusiness = -1;
}

void TacticalMode::DrawDealDialog(GameContext& ctx) {
    std::vector<Business>& businesses = mEconomy.Businesses();
    if (mDealBusiness < 0 || mDealBusiness >= (int)businesses.size()) return;
    Business& b = businesses[mDealBusiness];
    Ui& ui = ctx.ui;
    // the original store manager dialog (512 x 256 artwork): picture on the left, the two offers as
    // cards, the red "never mind" bar at the bottom. Coordinates are in the artwork's pixels.
    const float scale = 1.5f, w = 512 * scale, h = 256 * scale;
    const float x = (Ui::kCanvasWidth - w) * 0.5f, y = Ui::kCanvasHeight - h - 30;
    mDealRect = {x, y, w, h};
    auto px = [&](float v) { return x + v * scale; };
    auto py = [&](float v) { return y + v * scale; };
    ui.Draw(ui.Image(kDealBackground), x, y, w, h);
    const UiFont* title = ui.Font("impact", 22);
    ui.TextCentered(title, b.frontPart->name.empty() ? "Store Manager" : b.frontPart->name, px(102), py(30), {1, 0.82f, 0.38f, 1});
    ui.TextCentered(title, "Store Manager", px(102), py(200), {0.95f, 0.95f, 0.95f, 1});

    // the two cards; the 256 x 256 card images hold the card in their upper left 148 x 188 pixels
    const DealState extort = mEconomy.CanExtort(b, kPlayerFamily);
    const DealState takeOver = mEconomy.CanTakeOver(b, kPlayerFamily, mFamily.money);
    const char* extortImage = extort == DealState::Possible      ? "dialog_npc_extort.png"
                              : extort == DealState::AlreadyDone ? "dialog_npc_alreadyextorted.png"
                                                                 : "dialog_npc_notpossibleextort.png";
    const char* takeOverImage = b.kind == BusinessKind::ArmsDealer    ? "dialog_npc_adtakeover.png"
                                : b.kind == BusinessKind::Residential ? "dialog_npc_retakeover.png"
                                                                      : "dialog_npc_takeover.png";
    const std::string folder = "data/user_interface/dialogs/";
    auto card = [&](const char* image, float cardX, bool enabled, const std::string& caption) {
        const float cx = px(cardX), cy = py(20), cw = 146 * scale, ch = 186 * scale;
        const bool hover = enabled && ui.Hover(cx, cy, cw, ch);
        const float shade = enabled ? (hover ? 1.f : 0.88f) : 0.45f;
        ui.Draw(ui.Image(folder + image), cx, cy, cw, ch, {shade, shade, shade, 1}, 0, 0, 148.f / 256.f, 188.f / 256.f);
        if (!caption.empty()) {
            ui.Rect(cx + 8, cy + ch - 34, cw - 16, 26, {0, 0, 0, 0.7f});
            ui.TextCentered(ui.Font("impact", 20), caption, cx + cw * 0.5f, cy + ch - 33, {1, 0.85f, 0.35f, 1});
        }
        if (hover) {
            const UiColor edge{1, 0.85f, 0.35f, 1};
            ui.Rect(cx, cy, cw, 2, edge);
            ui.Rect(cx, cy + ch - 2, cw, 2, edge);
            ui.Rect(cx, cy, 2, ch, edge);
            ui.Rect(cx + cw - 2, cy, 2, ch, edge);
        }
        return hover && ui.Clicked();
    };
    const std::string extortCaption = extort == DealState::Possible ? "25% of the takings" : "";
    std::string takeOverCaption = takeOver == DealState::AlreadyDone ? "YOURS"
                                  : takeOver == DealState::NotPossible ? "NOT POSSIBLE"
                                                                       : Dollars(b.Cost());
    if (takeOver == DealState::TooExpensive) takeOverCaption += " - too much";
    if (card(extortImage, 196, extort == DealState::Possible, extortCaption)) {
        mEconomy.StartExtortion(b, kPlayerFamily, 25);
        GetAudio().PlaySound(kOrderSound, 0.6f);
        Say("\"Alright, alright! 25% - you'll get it.\"  " + b.Name() + " pays you now");
        mDealBusiness = -1;
        return;
    }
    if (card(takeOverImage, 350, takeOver == DealState::Possible, takeOverCaption)) {
        mFamily.money -= b.Cost();
        mEconomy.SetOwner(b, kPlayerFamily);
        GetAudio().PlaySound(kCollectSound, 0.6f);
        Say("You are a partner in the " + b.Name() + " now (50%)");
        mDealBusiness = -1;
        return;
    }
    // "Never mind, I'm leaving!"
    const float bx = px(231), by = py(214), bw = 216 * scale, bh = 26 * scale;
    const bool hover = ui.Hover(bx, by, bw, bh);
    ui.TextCentered(ui.Font("palatinolinotype", 22), "Never mind, I'm leaving!", bx + bw * 0.5f, by + 7,
                    hover ? UiColor{1, 0.9f, 0.5f, 1} : UiColor{1, 1, 1, 1});
    if (hover && ui.Clicked()) mDealBusiness = -1;
}

// ================================================================================================ helpers

Car* TacticalMode::PlayerCar() {
    for (Car& c : mWorld.Cars())
        if (!c.traffic) return &c;
    return nullptr;
}

bool TacticalMode::SelectionCentre(Vec3& centre, bool allPlayerUnits) {
    Vec3 sum;
    int count = 0;
    for (const Agent& a : mWorld.Agents())
        if (a.alive && !a.InVehicle() && (allPlayerUnits ? a.team == Team::Player : a.selected)) {
            sum += a.position;
            ++count;
        }
    if (count) {
        centre = sum * (1.f / count);
        return true;
    }
    for (const Car& c : mWorld.Cars())
        if (c.selected) {
            centre = c.vehicle.position;
            return true;
        }
    return false;
}

Agent* TacticalMode::UnitByName(const std::string& nameIn) {
    const std::string name = ToLower(Trim(nameIn));
    auto pick = [&](const std::vector<int>& ids, const char* prefix) -> Agent* {
        if (!StartsWith(name, prefix)) return nullptr;
        const int index = std::atoi(name.c_str() + std::string(prefix).size()) - 1;
        return index >= 0 && index < (int)ids.size() ? mWorld.FindAgent(ids[index]) : nullptr;
    };
    if (Agent* a = pick(mPlayerIds, "player")) return a;
    return pick(mEnemyIds, "enemy");
}

// ================================================================================================ test sequence

void TacticalMode::StartTestSequence(const IniFile& ini) {
    mTest.active = true;
    mTest.hasMove = ParseXZ(ini.Get("test", "moveto"), mTest.moveTo);
    mTest.run = ini.GetInt("test", "run", 0) != 0;
    mTest.board = ini.GetInt("test", "board", 0) != 0;
    mTest.hasDrive = ParseXZ(ini.Get("test", "driveto"), mTest.driveTo);
    mTest.unload = ini.GetInt("test", "unload", 0) != 0;
    mTest.follow = ini.GetInt("test", "followcamera", 0) != 0;
    mTest.step = TestStep::Walk;
    if (mTest.hasMove)
        for (Agent& a : mWorld.Agents())
            if (a.team == Team::Player) mWorld.MoveTo(a, mTest.moveTo, mTest.run);
}

void TacticalMode::UpdateTestSequence(GameContext& ctx) {
    std::vector<Agent*> gang;
    for (Agent& a : mWorld.Agents())
        if (a.team == Team::Player && a.alive) gang.push_back(&a);
    Car* car = PlayerCar();
    auto everyone = [&](auto predicate) { return std::all_of(gang.begin(), gang.end(), predicate); };

    if (mTest.step == TestStep::Walk && everyone([](Agent* a) { return !a->IsMoving(); })) {
        mTest.step = TestStep::Board;
        if (mTest.board && car)
            for (Agent* a : gang) mWorld.Board(*a, *car);
    } else if (mTest.step == TestStep::Board &&
               everyone([](Agent* a) { return a->InVehicle() || (!a->IsMoving() && !a->boardingVehicleId); })) {
        mTest.step = TestStep::Drive;
        if (mTest.hasDrive && car) mWorld.DriveTo(*car, mTest.driveTo);
    } else if (mTest.step == TestStep::Drive && car && car->routeIndex >= car->route.size() &&
               std::fabs(car->vehicle.speed) < 0.1f) {
        mTest.step = TestStep::Done;
        if (mTest.unload) {
            car->selected = true;
            UnloadSelectedCars();
        }
    }
    if (mTest.follow) {
        Vec3 centre;
        if (car && !car->passengers.empty()) ctx.camera.target = car->vehicle.position;
        else if (SelectionCentre(centre, true)) ctx.camera.target = centre;
    }
}

}  // namespace reborn
