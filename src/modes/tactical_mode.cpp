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
const char* const kForHireModel = "data/models/general/characters/for_hire/for_hire.mmo";
const char* const kShopBackground = "data/user_interface/buy_weapons/background.png";
const char* const kShopMarker = "data/user_interface/buy_weapons/weaponmarker.png";
const char* const kBeautyTypes[] = {"SPOUSESEDUCTIVE", "SPOUSEINTELLECTUAL", "SPOUSESPORTY"};
constexpr int kCrewPerCapo = 8;          // the original refuses a ninth soldier (FUN_004f4a80: list size > 7)
constexpr int kAmmoBoxRounds = 50;       // Reborn: the shop's ammunition box (the original delivers ammo packs)
constexpr int kAmmoBoxPrice = 1000;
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
    // automated runs only: [Test] PlayerDamageTaken scales what your men take, so a test can check a
    // mission's script flow (its end) without depending on how the autopilot fights
    if (ctx.automatedTest) {
        tuning.playerDamageTaken *= ini.GetFloat("test", "playerdamagetaken", 1.f);
        const std::vector<std::string> hurt = SplitList(ini.Get("test", "hurtleader"));
        if (hurt.size() == 2) {
            mTestHurtAt = (float)std::atof(hurt[0].c_str());
            mTestHurtDamage = (float)std::atof(hurt[1].c_str());
        }
        const std::vector<std::string> hurtType = SplitList(ini.Get("test", "hurttype"));
        if (hurtType.size() == 4) mTestHurtFamily = std::atoi(hurtType[3].c_str());   // optional: of this family
        if (hurtType.size() >= 3) {
            mTestHurtTypeAt = (float)std::atof(hurtType[0].c_str());
            mTestHurtType = ToUpper(hurtType[1]);
            mTestHurtTypeDamage = (float)std::atof(hurtType[2].c_str());
        }
    }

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
    if (mFeatures.dynasty) SpawnBeauties(ctx);   // before the traffic: it reseeds the world's dice again
    mWorld.SpawnTraffic(ini.GetInt("units", "traffic", 6), seed + 1, ctx.renderer.Models(),
                        ListOrDefault(ini.Get("units", "traffictypes"), World::DefaultTrafficTypes()));
    if (ctx.restore) {
        RestoreUnits(ctx, *ctx.restore);
    } else {
        SpawnPlayerUnits(ini);
        SpawnEnemies(ini);
        SpawnPlayerCar(ctx, ini);
    }
    if (mFeatures.dynasty) StartDynasty(ctx, ctx.restore);
    mTestDynasty = ctx.automatedTest && ini.GetInt("test", "dynasty", 0) != 0;

    mWorld.onBoard = [this](Agent& agent, Car& car) {
        if (agent.team != Team::Player) return;
        car.selected = true;
        Say(agent.name + " gets into the " + car.vehicle.type->id);
    };
    mWorld.onReload = [this](Agent& agent, const WeaponDef& weapon) { return ReloadFromStock(agent, weapon); };
    mWorld.onUseMedikit = [this](Agent& agent) {
        // your family's medikits (ammo pool 3) with the weapons system on; everybody else has his own
        if (!mFeatures.recruiting || agent.team != Team::Player) return true;
        int& medikits = mFamily.ammo[Family::kMedikitPool];
        if (medikits <= 0) return false;
        --medikits;
        return true;
    };
    mWorld.onDeath = [this](Agent& victim, Agent*) {
        if (victim.team == Team::Player) Say(victim.name + " is down!");
        if (mDynastyStarted) mDynasty.OnDeath(victim);
    };
    mWorld.onHit = [this](Agent& victim, Agent&) {
        if (mDynastyStarted) mDynasty.OnHit(victim, mWorldTime);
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
    if (mDynastyStarted) mDynasty.Write(out);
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
        out.Set("Family", a->family);
        out.Set("Stationary", a->stationary);
        out.Set("Xp", a->xp);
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
            mWorld.ChangeId(*a, section.GetInt("id", a->id));
            a->name = SaveValue(section, "name", a->name);
            a->health = std::min(a->maxHealth, section.GetFloat("health", a->health));
            mWorld.GiveWeapon(*a, SaveValue(section, "weapon"));
            a->ammo = section.GetInt("ammo", a->ammo);
            a->vehicleId = section.GetInt("vehicle", 0);
            a->skin = section.GetInt("skin", a->skin);
            a->selected = section.GetInt("selected", 0) != 0;
            a->idleState = SaveValue(section, "idle", "idle");
            a->family = section.GetInt("family", -1);
            a->stationary = section.GetInt("stationary", 0) != 0;
            a->xp = section.GetInt("xp", 0);
            const std::string list = SaveValue(section, "list");
            if (list == "player") mPlayerIds.push_back(a->id);
            if (list == "enemy") mEnemyIds.push_back(a->id);
        } else if (StartsWith(section.name, "car")) {
            const Vec3 position(section.GetFloat("x"), 0, section.GetFloat("z"));
            Car* car = mWorld.SpawnCar(SaveValue(section, "type"), position, section.GetFloat("yaw"), false,
                                       ctx.renderer.Models());
            if (!car) continue;
            mWorld.ChangeId(*car, section.GetInt("id", car->id));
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
        if (ToUpper(id) == "NONE") break;   // Player = NONE: no gang at the start (conquest: the map setup places it)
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
    if (mDynastyStarted && mFeatures.dynasty) UpdateDynasty(ctx);
    // ammunition arrived (shop, mission reward): units that ran dry can reload again
    for (Agent& a : mWorld.Agents())
        if (a.outOfAmmo && a.weapon && a.weapon->NeedsAmmo() &&
            mFamily.ammo[std::clamp(a.weapon->ammoPool, 0, Family::kAmmoTypes - 1)] >= a.weapon->ammoUsage)
            a.outOfAmmo = false;
    if (mTest.active) UpdateTestSequence(ctx);
    // [Test] HurtLeader = seconds, damage: the gang's first man gets hurt (automated runs: dying, healing)
    if (mTestHurtAt >= 0 && mWorldTime > mTestHurtAt && !mPlayerIds.empty()) {
        mTestHurtAt = -1;
        if (Agent* leader = mWorld.FindAgent(mPlayerIds.front())) mWorld.Hurt(*leader, mTestHurtDamage);
    }
    // [Test] HurtType = seconds, type, damage: the first living character of that type (e.g. the boss)
    if (mTestHurtTypeAt >= 0 && mWorldTime > mTestHurtTypeAt) {
        mTestHurtTypeAt = -1;
        for (Agent& a : mWorld.Agents())
            if (a.alive && ToUpper(a.type->Id()) == mTestHurtType && (mTestHurtFamily < 0 || a.family == mTestHurtFamily)) {
                mWorld.Hurt(a, mTestHurtTypeDamage);
                break;
            }
    }
    Renderer& renderer = ctx.renderer;
    mWorld.AppendDraws(renderer, IsNight(ctx.clock.hour), mTime);
    if (ActiveEconomy()) QueueRecruitMarkers(ctx);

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
        if (e.key.keysym.sym == SDLK_F1) {   // the original's "[F1] Use medic-kit"
            HealSelected();
            return true;
        }
        return false;
    default:
        return false;
    }
}

std::string TacticalMode::HelpLine() const {
    return "Left click / drag: select  -  right click: move, attack, get in  -  double right click: run  -  "
           "X: get out  -  F1: medikit  -  Space: centre";
}

void TacticalMode::HealSelected() {
    int started = 0, wounded = 0;
    for (int id : mPlayerIds)
        if (Agent* a = mWorld.FindAgent(id); a && a->alive && a->selected && a->health < a->maxHealth) {
            ++wounded;
            if (mWorld.StartHealing(*a)) ++started;
        }
    if (started > 0) Say(started == 1 ? "Using a medikit" : std::to_string(started) + " men use medikits");
    else if (wounded == 0) Say("Nobody selected is hurt");
    else Say("No medikits left");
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
    mInfoRect = mDealRect = mHireRect = mShopRect = mProposalRect = Rect{};
    if (mDynastyStarted && mFeatures.dynasty && PlayerInputEnabled()) {
        DrawBeautyHint(ctx);
        DrawProposal(ctx);
    }
    if (ActiveEconomy()) {
        DrawRecruitLabels(ctx);
        DrawMoneyPops(ctx);
        if (PlayerInputEnabled()) {
            DrawHireDialog(ctx);
            DrawWeaponShop(ctx);
        }
        // the dialogs show it all
        if ((mDealBusiness < 0 && mShopBusiness < 0) || !PlayerInputEnabled()) DrawBusinessPanel(ctx);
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

    // --- ammunition stocks (Recruiting): bullets, medikits, explosives, chemicals
    if (mFeatures.recruiting) {
        static const struct { int pool; const char* icon; } kPools[] = {
            {0, "data/user_interface/ammobar/bulletlo.png"}, {3, "data/user_interface/ammobar/medkit.png"},
            {4, "data/user_interface/ammobar/grenade.png"},  {5, "data/user_interface/ammobar/gasgrenade.png"}};
        const UiFont* small = ui.Font("impact", 17);
        float x = right - 10;
        for (int i = 3; i >= 0; --i) {
            const std::string count = std::to_string(mFamily.ammo[kPools[i].pool]);
            const float w = ui.TextWidth(small, count) + 26;
            x -= w + 6;
            ui.Rect(x, 64, w + 4, 22, {0, 0, 0, 0.55f});
            ui.Draw(ui.Image(kPools[i].icon), x + 2, 66, 18, 18);
            ui.Text(small, count, x + 23, 65, {0.9f, 0.9f, 0.9f, 1});
        }
    }

    // --- leader bar (right edge): the boss, the capo, leaders grown from his children, then the children
    //     (the original's frames from data/user_interface/leaderbar/: boss_*, child_*, donotdisturb)
    struct Slot {
        const Agent* agent;
        const char* label;
        bool child;
    };
    std::vector<Slot> leaders;
    if (const Agent* boss = mWorld.FindAgent(mFamily.bossId); boss && boss->alive) leaders.push_back({boss, "BOSS", false});
    if (const Agent* capo = mWorld.FindAgent(CapoId()); capo && capo->alive && capo->id != mFamily.bossId)
        leaders.push_back({capo, "CAPO", false});
    if (mDynastyStarted) {
        for (int id : mDynasty.Grown())
            if (const Agent* a = mWorld.FindAgent(id); a && a->alive) leaders.push_back({a, "LEADER", false});
        for (const Dynasty::Child& c : mDynasty.Children())
            if (const Agent* a = mWorld.FindAgent(c.id); a && a->alive) leaders.push_back({a, "CHILD", true});
    }
    const float slot = 84, x = right - slot - 8;
    float y = mFeatures.recruiting ? 94 : 72;
    const UiFont* name = ui.Font("impact", 15);
    for (const Slot& s : leaders) {
        const Agent* a = s.agent;
        const std::string frame = s.child ? "child" : "boss";
        ui.Draw(ui.Image("data/user_interface/leaderbar/" + frame + "_background.png"), x, y, slot, slot);
        if (a->selected) ui.Draw(ui.Image("data/user_interface/leaderbar/" + frame + "_selected.png"), x, y, slot, slot);
        ui.TextCentered(name, s.label, x + slot * 0.5f, y + 12, {0.35f, 0.9f, 1, 1});
        ui.TextCentered(name, a->name, x + slot * 0.5f, y + 34, {1, 0.85f, 0.4f, 1});
        // health in the black strip at the bottom of the frame
        const float h = std::clamp(a->health / std::max(1.f, a->maxHealth), 0.f, 1.f);
        ui.Rect(x + 10, y + slot - 16, (slot - 20) * h, 5, {0.2f + 0.8f * (1 - h), 0.9f * h, 0.15f, 1});
        if (a->busy) {   // with his wife: do not disturb (and how long it still takes)
            ui.Draw(ui.Image("data/user_interface/leaderbar/donotdisturb.png"), x, y, slot, slot);
            const int left = (int)std::ceil(mDynasty.ChildSecondsLeft(mWorldTime));
            ui.TextCentered(name, std::to_string(std::max(0, left)) + " s", x + slot * 0.5f, y + slot - 34, {1, 1, 1, 1});
        }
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
        if (agent->busy) {   // the capo with his wife: the original's "do not disturb" sign
            Say("Do not disturb!");
            return;
        }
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
        if (a.team != Team::Player || !a.alive || a.InVehicle() || a.busy) continue;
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
        if (a.selected && a.team == Team::Player && a.alive && !a.busy) units.push_back(&a);
    GetAudio().PlaySound(kOrderSound, 0.5f);
    mPendingDeal = -1;   // any new order ends a walk to a store manager
    if (mDynastyStarted && std::any_of(units.begin(), units.end(), [&](const Agent* a) { return a->id == CapoId(); })) {
        mDynasty.CapoOrdered();   // ... and the capo's walk to a beauty, the priest or home
        mPendingBeauty = 0;
    }

    // right click on an enemy: attack
    Agent* clicked = AgentUnderCursor(ctx, windowX, windowY);
    if (mDynastyStarted && mFeatures.dynasty && clicked && DynastyOrder(clicked, units, run)) return;
    // right click on a man for hire: the "hire" dialog
    if (Economy* economy = ActiveEconomy(); economy && mFeatures.recruiting && clicked && economy->HiringAt(clicked->id)) {
        mHireAgent = clicked->id;
        return;
    }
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
    if (mFeatures.dynasty && !mDynastyStarted) StartDynasty(ctx, nullptr);
    LogInfo("feature %s %s", name.c_str(), on ? "on" : "off");
    return true;
}

// ================================================================================================ economy

void TacticalMode::StartEconomy(GameContext& ctx, const IniFile* save) {
    mEconomy.Init(ctx.level, mWorld, (uint32_t)ctx.scenario.ini.GetInt("units", "seed", 7) + 11);
    for (int id : mEconomy.BuildingsToOpen()) OpenBuildingNow(ctx, id);
    mEconomy.SetFamilyName(kPlayerFamily, mFamily.name);
    mEconomy.onCollect = [this](int family, int amount) {
        if (family != kPlayerFamily) return amount;
        const int kept = mFeatures.family ? mFamily.Share(amount) : amount;   // under Vincenzo: his money
        mFamily.money += kept;
        return kept;
    };
    if (save) {
        mEconomy.Read(*save);
    } else {
        // [Family] Owns = 24,92: businesses (any of their building ids) the family owns from the start
        for (const std::string& idText : SplitList(ctx.scenario.ini.Get("family", "owns")))
            if (Business* b = mEconomy.OfBuilding(std::atoi(idText.c_str()))) mEconomy.SetOwner(*b, kPlayerFamily);
    }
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
        int recruits = 0;
        for (const Business& b : mEconomy.Businesses()) recruits += (int)b.recruits.size();
        LogInfo("economy: %d customers (%d in your businesses), family money %d, %d owned, %d extorted, made %d, "
                "%d for hire, ammo %d", mEconomy.CustomersTotal(), ours, mFamily.money, owned, extorted, made, recruits,
                mFamily.ammo[0]);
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
    if (!mFeatures.economy && mProposalRect.w <= 0) return false;
    float x, y;
    WindowToCanvas(ctx, windowX, windowY, x, y);
    for (const Rect& r : {mInfoRect, mDealRect, mHireRect, mShopRect, mProposalRect})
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
    // an arms dealer you own sells you weapons ("TAKE OVER - lets you buy weapons")
    const bool shop = b.kind == BusinessKind::ArmsDealer && b.owner == kPlayerFamily && mFeatures.recruiting;
    if (shop) takeOverCaption = "BUY WEAPONS";
    if (card(takeOverImage, 350, takeOver == DealState::Possible || shop, takeOverCaption)) {
        if (shop) {
            mShopBusiness = b.index;
            mShopUnit = 0;
            for (int id : mDealUnits)
                if (const Agent* a = mWorld.FindAgent(id); a && a->alive && a->team == Team::Player) {
                    mShopUnit = id;
                    break;
                }
            mShopPage = mShopSelected = 0;
            mDealBusiness = -1;
            return;
        }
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

// ================================================================================================ recruiting

int TacticalMode::ReloadFromStock(Agent& agent, const WeaponDef& weapon) {
    // only your family pays, and only with the weapons system switched on
    if (!mFeatures.recruiting || agent.team != Team::Player || !weapon.NeedsAmmo()) return weapon.magazine;
    int& stock = mFamily.ammo[std::clamp(weapon.ammoPool, 0, Family::kAmmoTypes - 1)];
    const int rounds = std::min(weapon.magazine, stock / weapon.ammoUsage);
    stock -= rounds * weapon.ammoUsage;
    if (rounds <= 0 && !agent.outOfAmmo) Say(agent.name + " is out of ammunition!");
    return rounds;
}

void TacticalMode::QueueRecruitMarkers(GameContext& ctx) {
    if (!mFeatures.recruiting) return;
    const GpuModel* marker = ctx.renderer.Models().Get(kForHireModel);
    if (!marker) return;
    for (const Business& b : mEconomy.Businesses())
        for (const Business::Recruit& r : b.recruits) {
            const Agent* a = mWorld.FindAgent(r.agentId);
            if (!a || !a->alive) continue;
            DynamicDraw d;
            d.model = marker;
            for (const GpuLayer& layer : marker->layers) d.layers.push_back(&layer);
            const float bob = 0.08f * std::sin(mTime * 3.f + a->id);
            d.world = Mat4::Translate(a->position + Vec3(0, a->type->Height() + 0.35f + bob, 0)) * Mat4::RotateY(mTime * 1.5f);
            d.emissive = 1;
            ctx.renderer.dynamics.push_back(d);
        }
}

void TacticalMode::DrawRecruitLabels(GameContext& ctx) {
    if (!mFeatures.recruiting) return;
    Ui& ui = ctx.ui;
    const UiFont* font = ui.Font("impact", 15);
    for (const Business& b : mEconomy.Businesses())
        for (const Business::Recruit& r : b.recruits) {
            const Agent* a = mWorld.FindAgent(r.agentId);
            float x, y;
            if (!a || !a->alive || !ProjectToCanvas(ctx, a->position + Vec3(0, a->type->Height() + 0.9f, 0), x, y)) continue;
            const std::string text = "FOR HIRE " + Dollars(a->type->Stats().recruitCost);
            const float w = ui.TextWidth(font, text) + 10;
            ui.Rect(x - w * 0.5f, y - 2, w, 19, {0, 0, 0, 0.55f});
            ui.TextCentered(font, text, x, y, {1, 0.85f, 0.35f, 1});
        }
}

void TacticalMode::DrawHireDialog(GameContext& ctx) {
    if (mHireAgent == 0) return;
    Agent* recruit = mWorld.FindAgent(mHireAgent);
    if (!recruit || !recruit->alive || !mEconomy.HiringAt(mHireAgent)) {
        mHireAgent = 0;
        return;
    }
    Ui& ui = ctx.ui;
    const CharacterStats& stats = recruit->type->Stats();
    const std::string name = stats.uiName.empty() ? recruit->name : stats.uiName;
    const int cost = stats.recruitCost;
    const float w = 460, h = 176, x = (Ui::kCanvasWidth - w) * 0.5f, y = Ui::kCanvasHeight - h - 60;
    mHireRect = {x, y, w, h};
    // "Hire %s - Cost: $%d" (the original's tooltip)
    ui.Panel(x, y, w, h, "Hire " + name + " - Cost: " + Dollars(cost));
    const UiFont* font = ui.Font("palatinolinotype", 19);
    int soldiers = 0;
    for (int id : mPlayerIds)
        if (const Agent* a = mWorld.FindAgent(id); a && a->alive) ++soldiers;
    soldiers = std::max(0, soldiers - 1);   // the first one is the capo
    char line[160];
    std::snprintf(line, sizeof(line), "%d hit points, upkeep %d food%s.  Your men: %d of %d.", (int)stats.hitPoints,
                  stats.foodUpkeep, stats.liquorCost > 0 ? (", " + std::to_string(stats.liquorCost) + " liquor").c_str() : "",
                  soldiers, kCrewPerCapo);
    ui.Text(font, line, x + 18, y + 48, {0.92f, 0.92f, 0.9f, 1}, 0.9f);
    const bool full = soldiers >= kCrewPerCapo, poor = mFamily.money < cost;
    const std::string why = full ? "Your capo cannot lead more men." : poor ? "Not enough money." : "";
    if (!why.empty()) ui.Text(font, why, x + 18, y + 74, {1, 0.45f, 0.35f, 1}, 0.9f);
    if (ui.Button("HIRE", x + 30, y + h - 58, 180, 40, !full && !poor)) {
        mFamily.money -= cost;
        mEconomy.TakeRecruit(recruit->id);
        recruit->team = Team::Player;
        recruit->stationary = false;
        recruit->selected = true;
        recruit->name = name;
        mPlayerIds.push_back(recruit->id);
        GetAudio().PlaySound(kCollectSound, 0.6f);
        Say(name + " joins your gang");
        mHireAgent = 0;
        return;
    }
    if (ui.Button("NOT NOW", x + w - 210, y + h - 58, 180, 40)) mHireAgent = 0;
}

void TacticalMode::DrawWeaponShop(GameContext& ctx) {
    std::vector<Business>& businesses = mEconomy.Businesses();
    if (mShopBusiness < 0 || mShopBusiness >= (int)businesses.size()) return;
    Agent* unit = mWorld.FindAgent(mShopUnit);
    if (!unit || !unit->alive) {
        mShopBusiness = -1;
        return;
    }
    Ui& ui = ctx.ui;
    // what this man can carry ([AvailableWeapons] of his character) and the arms dealer sells (Cost > 0)
    std::vector<const WeaponDef*> offers;
    for (const std::string& id : unit->type->Stats().availableWeapons)
        if (const WeaponDef* w = GetWeapons().Get(id); w && w->cost > 0) offers.push_back(w);
    const int perPage = 3, pages = std::max(1, ((int)offers.size() + perPage - 1) / perPage);
    mShopPage = std::clamp(mShopPage, 0, pages - 1);
    mShopSelected = std::clamp(mShopSelected, 0, std::max(0, (int)offers.size() - 1));

    // the original window (512 x 512 artwork): portrait box, info box, description box, three weapon cards
    const float scale = 1.3f, w = 512 * scale, h = 456 * scale;
    const float x = (Ui::kCanvasWidth - w) * 0.5f, y = (Ui::kCanvasHeight - h) * 0.5f;
    mShopRect = {x, y, w, h};
    auto px = [&](float v) { return x + v * scale; };
    auto py = [&](float v) { return y + v * scale; };
    ui.Draw(ui.Image(kShopBackground), x, y, w, 512 * scale, {}, 0, 0, 1, 1);
    const UiFont* title = ui.Font("impact", 22);
    const UiFont* font = ui.Font("palatinolinotype", 18);
    const UiColor gold{1, 0.82f, 0.38f, 1}, text{0.92f, 0.94f, 0.96f, 1}, grey{0.7f, 0.75f, 0.8f, 1};

    // portrait box: who is buying
    ui.TextCentered(title, unit->name, px(105), py(30), gold);
    ui.TextCentered(font, "carries", px(105), py(70), grey);
    ui.TextCentered(font, unit->weapon ? unit->weapon->name : "nothing", px(105), py(92), text);
    ui.TextCentered(font, "Your money", px(105), py(150), grey);
    ui.TextCentered(title, Dollars(mFamily.money), px(105), py(172), gold);

    // info + description of the selected weapon
    const WeaponDef* selected = offers.empty() ? nullptr : offers[mShopSelected];
    if (selected) {
        ui.Text(title, selected->name, px(222), py(26), gold);
        ui.Text(font, selected->description, px(222), py(56), text, 0.9f);
        char stats[160];
        if (selected->magazine > 0)
            std::snprintf(stats, sizeof(stats), "Damage %d   Range %d m   Magazine %d", (int)selected->damage,
                          (int)selected->range, selected->magazine);
        else
            std::snprintf(stats, sizeof(stats), "Damage %d   close combat", (int)selected->damage);
        ui.Text(font, stats, px(222), py(82), text, 0.9f);
        ui.Text(title, Dollars(selected->cost), px(222), py(106), gold);
        ui.TextBox(font, selected->usedBy.empty() ? "" : "Used by " + selected->usedBy, px(222), py(166), 270 * scale, grey, 0.85f);
        if (selected->NeedsAmmo())
            ui.Text(font, "Family stock: " + std::to_string(mFamily.ammo[std::clamp(selected->ammoPool, 0, 5)]) + " rounds",
                    px(222), py(214), text, 0.85f);
    } else {
        ui.TextBox(font, unit->name + " cannot use the weapons sold here.", px(222), py(30), 270 * scale, text);
    }

    // the three cards of this page
    for (int i = 0; i < perPage; ++i) {
        const int index = mShopPage * perPage + i;
        if (index >= (int)offers.size()) break;
        const float cx = px(24 + i * 158.f), cy = py(256), cw = 154 * scale, ch = 154 * scale;
        const bool hover = ui.Hover(cx, cy, cw, ch);
        if (index == mShopSelected) ui.Draw(ui.Image(kShopMarker), cx, cy, cw, ch, {1, 0.85f, 0.35f, 1}, 0, 0, 156.f / 256.f, 156.f / 256.f);
        ui.TextBox(title, offers[index]->name, cx + 8, cy + 40, cw - 16, hover ? gold : text, 0.95f);
        ui.TextCentered(title, Dollars(offers[index]->cost), cx + cw * 0.5f, cy + ch - 30, gold);
        if (hover && ui.Clicked()) mShopSelected = index;
    }

    // buttons: < > pages, buy, ammunition box, exit
    const float by = py(418);
    if (pages > 1) {
        if (ui.Button("<", px(24), by, 50, 36, mShopPage > 0)) --mShopPage;
        if (ui.Button(">", px(24) + 58, by, 50, 36, mShopPage + 1 < pages)) ++mShopPage;
    }
    const bool canBuy = selected && mFamily.money >= selected->cost && unit->weapon != selected;
    if (ui.Button("BUY", px(150), by, 150, 36, canBuy)) {
        mFamily.money -= selected->cost;
        mWorld.GiveWeapon(*unit, selected->id);
        GetAudio().PlaySound(kCollectSound, 0.6f);
        Say(unit->name + " takes the " + selected->name);
    }
    if (ui.Button("AMMO +" + std::to_string(kAmmoBoxRounds) + "  " + Dollars(kAmmoBoxPrice), px(150) + 160, by, 200, 36,
                  mFamily.money >= kAmmoBoxPrice)) {
        mFamily.money -= kAmmoBoxPrice;
        mFamily.ammo[0] += kAmmoBoxRounds;
        for (Agent& a : mWorld.Agents()) a.outOfAmmo = a.outOfAmmo && a.team != Team::Player;
        Say("Ammunition delivered: " + std::to_string(kAmmoBoxRounds) + " rounds");
    }
    if (ui.Button("EXIT", px(400), by, 110, 36)) mShopBusiness = -1;
}

// ================================================================================================ dynasty

void TacticalMode::StartDynasty(GameContext& ctx, const IniFile* save) {
    const IniFile& ini = ctx.scenario.ini;
    // the map's [Logic] switches (World::Init 0x5ba1a0), the scenario's [Dynasty] on top
    const bool engagement = ini.GetInt("dynasty", "wifeengagement", ctx.level.Info().GetInt("logic", "wifeengagement", 1)) == 1;
    const bool growUp = ini.GetInt("dynasty", "childrengrowup", ctx.level.Info().GetInt("logic", "childrengrowup", 1)) == 1;
    const uint32_t seed = (uint32_t)ini.GetInt("units", "seed", 7);
    mDynasty.Init(mWorld, seed + 23, engagement, growUp);
    if (!mBeautiesSpawned) SpawnBeauties(ctx);   // switched on during play
    mDynasty.AdoptBeauties();
    if (save) mDynasty.Read(*save);
    mDynasty.onGrownUp = [this](Agent& grown) {
        mPlayerIds.push_back(grown.id);
        grown.selected = false;
    };
    mDynastyStarted = true;
}

void TacticalMode::SpawnBeauties(GameContext& ctx) {
    const IniFile& ini = ctx.scenario.ini;
    mBeautiesSpawned = true;
    if (ini.GetInt("dynasty", "wifeengagement", ctx.level.Info().GetInt("logic", "wifeengagement", 1)) != 1) return;
    // the city's beauties: 7.4 % of its civilians (World::ActivateCivilian), at least one
    const uint32_t seed = (uint32_t)ini.GetInt("units", "seed", 7);
    const int civilians = ini.GetInt("units", "civilians", 40);
    const int count = std::max(1, ini.GetInt("dynasty", "beauties", (int)std::lround(civilians * Dynasty::kBeautyShare)));
    Random pick(seed + 29);
    std::vector<std::string> types;
    for (int i = 0; i < count; ++i) types.push_back(kBeautyTypes[pick.Index(3)]);   // 1/3 each look
    mWorld.SpawnCivilians(count, seed + 31, 0.f, types);
}

Dynasty::FamilyView TacticalMode::DynastyView() {
    Dynasty::FamilyView view;
    view.capoId = CapoId();
    view.money = &mFamily.money;
    view.isBoss = mFamily.bossMode == BossMode::NoBoss;
    view.economy = ActiveEconomy();
    view.family = kPlayerFamily;
    return view;
}

bool TacticalMode::DynastyOrder(Agent* clicked, const std::vector<Agent*>& units, bool run) {
    Agent* capo = nullptr;
    for (Agent* a : units)
        if (a->id == CapoId()) capo = a;
    const bool beauty = mDynasty.BeautyOf(clicked->id) != nullptr;
    const bool priest = ToUpper(clicked->type->Id()) == "PRIEST" && !mDynasty.Married() && mDynasty.SpouseId() != 0;
    const bool wife = mDynasty.IsSpouse(clicked->id) && mDynasty.Married();
    if (!beauty && !priest && !wife) return false;
    if (!capo) {
        Say("Only your capo can do that - select him");
        return true;
    }
    if (beauty) {
        ApproachBeauty(*capo, *clicked, run);
        return true;
    }
    const std::string why = priest ? mDynasty.StartWedding(clicked->id, DynastyView()) : mDynasty.StartChild(DynastyView());
    Say(!why.empty() ? why : priest ? "To the priest!" : "Home to the safehouse...");
    mMarker = clicked->position;
    mMarkerTime = mTime;
    mMarkerTint = Vec3(1.f, 0.5f, 0.75f);
    return true;
}

void TacticalMode::ApproachBeauty(Agent& capo, Agent& beauty, bool run) {
    // the capo walks up to her; she waits (FUN_004ba5b0 opens her dialog when he is there)
    capo.targetId = 0;
    capo.orderedAttack = false;
    mWorld.MoveTo(capo, beauty.position, run);
    beauty.path.clear();
    beauty.pathIndex = 0;
    beauty.stationary = true;
    mPendingBeauty = beauty.id;
    mMarker = beauty.position;
    mMarkerTime = mTime;
    mMarkerTint = Vec3(1.f, 0.5f, 0.75f);
    Say("Go and talk to her");
}

void TacticalMode::UpdateDynasty(GameContext& ctx) {
    (void)ctx;
    if (mPendingBeauty) {
        Agent* her = mWorld.FindAgent(mPendingBeauty);
        Agent* capo = mWorld.FindAgent(CapoId());
        if (!her || !her->alive || !capo || !capo->alive || !mDynasty.BeautyOf(her->id)) {
            mPendingBeauty = 0;
        } else if (DistanceXZ(capo->position, her->position) < Dynasty::kTalkDistance - 1.f) {
            capo->path.clear();
            capo->pathIndex = 0;
            capo->yaw = std::atan2(-(her->position.x - capo->position.x), -(her->position.z - capo->position.z));
            mProposalBeauty = mPendingBeauty;
            mProposalOpenedAt = mWorldTime;
            mPendingBeauty = 0;
        } else if (!capo->IsMoving()) {
            mWorld.MoveTo(*capo, her->position, false);
        }
    }
    if (mProposalBeauty) {   // the dialog closes when she or the capo is gone
        const Agent* her = mWorld.FindAgent(mProposalBeauty);
        const Agent* capo = mWorld.FindAgent(CapoId());
        if (!her || !her->alive || !capo || !capo->alive || !mDynasty.BeautyOf(her->id) ||
            DistanceXZ(capo->position, her->position) > Dynasty::kTalkDistance + 2.f) {
            if (Agent* h = mWorld.FindAgent(mProposalBeauty); h && h->team == Team::Civilian) h->stationary = false;
            mProposalBeauty = 0;
        }
    }
    mDynasty.Update(mWorldTime, DynastyView());
    for (const Dynasty::Note& note : mDynasty.TakeNotes()) {
        if (note.big) Notice(note.text);
        else Say(note.text);
        if (note.reward) GetAudio().PlaySound(kCollectSound, 0.8f);
    }
    if (mTestDynasty) TestDynasty();
}

void TacticalMode::AcceptProposal() {
    const std::string why = mDynasty.Engage(mProposalBeauty, DynastyView());
    if (!why.empty()) {
        Say(why);
        if (why != "Not enough money.") mProposalBeauty = 0;
        return;
    }
    mProposalBeauty = 0;
}

void TacticalMode::DrawProposal(GameContext& ctx) {
    const Dynasty::Beauty* beauty = mProposalBeauty ? mDynasty.BeautyOf(mProposalBeauty) : nullptr;
    if (!beauty) return;
    Ui& ui = ctx.ui;
    // the original's proposal (FUN_00492620): "Civilian Beauty", her wish and price, two answers
    const float w = 560, h = 250, x = (Ui::kCanvasWidth - w) * 0.5f, y = Ui::kCanvasHeight - h - 60;
    mProposalRect = {x, y, w, h};
    ui.Panel(x, y, w, h, "Civilian Beauty");
    ui.TextBox(ui.Font("palatinolinotype", 19), Dynasty::ProposalText(*beauty), x + 20, y + 46, w - 40,
               {0.95f, 0.93f, 0.9f, 1}, 0.9f);
    const bool poor = mFamily.money < beauty->price;
    if (poor) ui.Text(ui.Font("impact", 17), "Not enough money.", x + 20, y + h - 82, {1, 0.45f, 0.35f, 1});
    if (ui.Button(Dynasty::AcceptLabel(*beauty), x + 30, y + h - 56, 220, 40, !poor)) {
        AcceptProposal();
        return;
    }
    if (ui.Button("Forget it baby!", x + w - 250, y + h - 56, 220, 40)) {
        if (Agent* her = mWorld.FindAgent(mProposalBeauty)) her->stationary = false;
        mProposalBeauty = 0;
    }
}

void TacticalMode::DrawBeautyHint(GameContext& ctx) {
    // the original's cursor text over a beauty: "Marry Me" (with your capo selected)
    const Agent* capo = mWorld.FindAgent(CapoId());
    if (!capo || !capo->selected || mProposalBeauty) return;
    int mx = 0, my = 0;
    SDL_GetMouseState(&mx, &my);
    const Agent* a = AgentUnderCursor(ctx, mx, my);
    if (!a) return;
    const Dynasty::Beauty* beauty = mDynasty.BeautyOf(a->id);
    std::string text = beauty ? "Marry Me" : "";
    if (!beauty && ToUpper(a->type->Id()) == "PRIEST" && mDynasty.SpouseId() && !mDynasty.Married()) text = "Get married";
    if (!beauty && mDynasty.IsSpouse(a->id) && mDynasty.Married()) text = "Have a child";
    float x, y;
    if (text.empty() || !ProjectToCanvas(ctx, a->position + Vec3(0, a->type->Height() + 0.6f, 0), x, y)) return;
    const UiFont* font = ctx.ui.Font("impact", 17);
    const float w = ctx.ui.TextWidth(font, text) + 12;
    ctx.ui.Rect(x - w * 0.5f, y - 2, w, 21, {0, 0, 0, 0.6f});
    ctx.ui.TextCentered(font, text, x, y, {1, 0.6f, 0.8f, 1});
}

/// [Test] Dynasty = 1 (automated runs): the capo engages the nearest beauty, marries her at the nearest
/// priest and has a child with her - the whole chain without a player.
void TacticalMode::TestDynasty() {
    if (mWorldTime - mTestDynastyAt < 2.f) return;
    mTestDynastyAt = mWorldTime;
    Agent* capo = mWorld.FindAgent(CapoId());
    if (!capo || !capo->alive || capo->busy) return;
    if (mProposalBeauty) {
        if (mWorldTime - mProposalOpenedAt < 3.f) return;   // (long enough for a screenshot)
        LogInfo("autotest dynasty: accepting the proposal");
        AcceptProposal();
        return;
    }
    auto nearest = [&](auto predicate) {
        Agent* best = nullptr;
        float d = 1e9f;
        for (Agent& a : mWorld.Agents())
            if (a.alive && predicate(a) && DistanceXZ(a.position, capo->position) < d) d = DistanceXZ(a.position, capo->position), best = &a;
        return best;
    };
    if (!mDynasty.SpouseId()) {
        if (mPendingBeauty) return;
        if (Agent* her = nearest([&](const Agent& a) { return mDynasty.BeautyOf(a.id) != nullptr; })) {
            LogInfo("autotest dynasty: walking to a beauty %.0f m away", DistanceXZ(her->position, capo->position));
            ApproachBeauty(*capo, *her, true);
        }
    } else if (!mDynasty.Married()) {
        Agent* priest = nearest([](const Agent& a) { return ToUpper(a.type->Id()) == "PRIEST"; });
        if (!priest || mDynasty.InCeremony(priest->id) || capo->IsMoving()) return;
        if (DistanceXZ(capo->position, priest->position) < Dynasty::kCeremonyDistance) return;   // the blessing
        const std::string why = mDynasty.StartWedding(priest->id, DynastyView());
        LogInfo("autotest dynasty: wedding %s", why.empty() ? "started" : why.c_str());
    } else if (mDynasty.Children().empty() && mDynasty.Grown().empty() && !capo->IsMoving()) {
        const std::string why = mDynasty.StartChild(DynastyView());
        if (!why.empty() && why != "Do not disturb!") LogInfo("autotest dynasty: child: %s", why.c_str());
    }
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
