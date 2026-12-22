// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  modes/conquest/conquest_sandbox.cpp - ConquestMode: the SANDBOX's rules in the game (milestone U.3 - U.6)
// =====================================================================================================
//  A sandbox game is a skirmish whose scenario has a [Sandbox] section (game/campaign/sandbox.h). This file gives
//  the families what the player set (after the map's own setup script has placed them), keeps the rivals' limits
//  and alliances, and watches the goals:
//
//    * every goal that is set must be reached at the same moment; then the Skirmish's win window comes up and the
//      game goes on (HostLevelEnd). With a time limit the game is lost when the time runs out first.
//    * a "day" of the Survive goal is 720 s of play - the original's day at its own clock - so the goal does not
//      depend on the Clock option.
//    * the goals and how far you are stand at the top of the screen.
// =====================================================================================================
#include "modes/conquest/conquest_mode.h"
#include "modes/conquest/conquest_internal.h"

#include "core/localization.h"
#include "core/log.h"
#include "core/original_text.h"
#include "core/strings.h"
#include "game/campaign/scenario.h"
#include "game/city/level.h"
#include "game/characters/character_levels.h"
#include "game/characters/character_library.h"
#include "game/characters/weapons.h"
#include "game/economy/economy.h"
#include "render/renderer.h"
#include "render/scene/camera.h"
#include "ui/ui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace reborn {

namespace {

constexpr float kTakedownDistance = 40.f;   // "Take him down": where you and your friends meet, metres from his door
constexpr float kDaySeconds = 720.f;   // a game day at the original's clock (game/city/daylight_curve.h)

std::string Money(int amount) { return "$" + std::to_string(amount); }

}  // namespace

void ConquestMode::StartSandbox(GameContext& ctx, bool restored) {
    bool present = false;
    mSandboxRules = SandboxRules::FromIni(ctx.scenario.ini, &present);
    mSandbox = present && mSkirmish;
    if (!mSandbox) return;
    const SandboxRules& rules = mSandboxRules;

    // --- the rivals: their limit of men, their alliance (kept in every game, also a loaded one)
    for (AiFamily& ai : mAi) ai.recruitLimit = std::max(1, ai.recruitLimit * std::clamp(rules.Int("rivalmen"), 1, 1000) / 100);
    if (rules.On("rivalsallied"))
        for (const ScriptFamily& a : mFamilies)
            for (const ScriptFamily& b : mFamilies)
                if (a.id > 0 && b.id > a.id) mWorld.Relations().SetAllied(a.id, b.id, true);
    if (restored) return;   // what the families own comes from the save

    // --- your start
    ScriptFamily& you = mFamilies.front();
    mFamily.money = std::max(0, rules.Int("money"));
    for (size_t pool = 0; pool < mFamily.ammo.size(); ++pool) {
        const int percent = std::clamp(rules.Int(pool == (size_t)Family::kMedikitPool ? "medikits" : "bullets"), 0, 1000);
        mFamily.ammo[pool] = mFamily.ammo[pool] * percent / 100;
    }
    const Agent* capo = mWorld.FindAgent(you.F().capo);
    Economy* economy = ActiveEconomy();
    Vec3 home = capo ? capo->position : Vec3();
    if (economy)
        for (const Business& b : economy->Businesses())
            if (b.owner == 0 && b.kind == BusinessKind::Safehouse) home = b.entrance;
    const std::string start = ToLower(rules.Text("start"));
    Vec3 gather = home;
    if (start == "takedown") {
        // at war with the boss from the first minute: you and your friends meet down the street, out of his men's sight
        you.F().bossMode = BossMode::War;
        SetHouseholdHostile(true);
        float best = 1e9f;
        for (const TileCoord& tile : mWorld.Nav().RoadTiles()) {
            const float off = std::abs(DistanceXZ(TileCentre(tile), home) - kTakedownDistance);
            if (off < best) {
                best = off;
                gather = TileCentre(tile);
            }
        }
        for (int id : mPlayerIds)
            if (Agent* a = mWorld.FindAgent(id); a && a->alive) a->position = mWorld.Nav().RandomWalkable(mRandom, gather, 3.f);
    }
    int men = 0;
    auto join = [&](const std::string& type, int count) {
        for (int i = 0; i < count; ++i) {
            const Vec3 at = mWorld.Nav().RandomWalkable(mRandom, gather, 4.f);
            const Agent* leader = mWorld.FindAgent(you.F().capo);
            const float yaw = leader ? leader->yaw : 0.f;
            Agent* a = mWorld.Spawn(type, Team::Player, at, yaw);
            if (!a) break;
            a->family = 0;
            you.F().members.push_back(a->id);
            you.F().group.push_back(a->id);
            mPlayerIds.push_back(a->id);
            ++men;
        }
    };
    if (start == "takedown") {
        // enough for the boss and the six men in his house: friends, bullets and medikits, and a gun for the capo (the
        // setup gives him none while he works for the boss)
        join("BOUNCER", 4);
        join("GUNMAN", 7);
        const Agent* friendly = mPlayerIds.empty() ? nullptr : mWorld.FindAgent(mPlayerIds.back());
        const std::string gun = friendly && friendly->weapon ? friendly->weapon->id : std::string();
        if (Agent* leader = mWorld.FindAgent(you.F().capo); leader && !gun.empty() && (!leader->weapon || !leader->weapon->NeedsAmmo()))
            mWorld.GiveWeapon(*leader, gun);
        for (int id : mPlayerIds)   // old friends, not beginners: at their top level, the gunmen with two pistols
            if (Agent* a = mWorld.FindAgent(id); a && id != you.F().capo) {
                for (int level = 0; level < levels::LevelCount(a->type); ++level) levels::AddXp(*a, 1e6f, true, nullptr);   // one a gain
                if (ToUpper(a->type->Id()) == "GUNMAN") mWorld.GiveWeapon(*a, "HANDGUN2X");
            }
        for (int& pool : mFamily.ammo) pool *= 3;
        ctx.camera.target = gather;
    } else if (start == "boss") {   // two guards (noboss.lua gives one)
        int guards = 0;
        for (int id : mPlayerIds) guards += id != you.F().capo;
        join("BOUNCER", 2 - guards);
    }
    join(ToUpper(rules.Text("mentype")), std::clamp(rules.Int("men"), 0, 20));
    int bought = 0;
    if (economy) {
        // the nearest businesses that can be owned and are nobody's
        std::vector<Business*> free;
        for (Business& b : economy->Businesses())
            if (b.owner == kNoFamily && b.extortioner == kNoFamily && b.CanBeOwned() && !b.destroyed && b.kind != BusinessKind::Safehouse)
                free.push_back(&b);
        std::sort(free.begin(), free.end(), [&](const Business* a, const Business* b) {
            return DistanceXZ(a->entrance, home) < DistanceXZ(b->entrance, home);
        });
        for (int i = 0; i < std::clamp(rules.Int("businesses"), 0, 50) && i < (int)free.size(); ++i, ++bought)
            economy->SetOwner(*free[i], 0);
    }
    bool car = false;
    if (const std::string type = ToLower(rules.Text("car")); !type.empty() && type != "none") {
        // on the street tile nearest to your door
        Vec3 at = home;
        float best = 1e9f;
        for (const TileCoord& tile : mWorld.Nav().RoadTiles())
            if (const float d = DistanceXZ(TileCentre(tile), home); d < best) {
                best = d;
                at = TileCentre(tile);
            }
        if (Car* c = mWorld.SpawnCar(type, at, 0.f, false, ctx.renderer.Models())) {
            c->parked = true;
            c->family = 0;
            car = true;
        }
    }
    // --- the rivals' money
    for (ScriptFamily& f : mFamilies)
        if (f.id != 0 && f.F().ai) f.F().money = std::max(0, rules.Int("rivalmoney"));
    LogInfo("sandbox: start %s, fog of war %s", start.c_str(), rules.Text("fogofwar").c_str());
    LogInfo("sandbox: $%d, %d men (%s), %d businesses%s; rivals $%d, %d %% men%s", mFamily.money, men, rules.Text("mentype").c_str(),
            bought, car ? ", a car" : "", rules.Int("rivalmoney"), rules.Int("rivalmen"), rules.On("rivalsallied") ? ", allied" : "");
}

void ConquestMode::UpdateSandbox() {
    if (!mSandbox || mFamilies.empty() || mGameTime < mNextSandboxCheck) return;
    mNextSandboxCheck = mGameTime + 0.5f;
    const SandboxRules& rules = mSandboxRules;
    ScriptFamily& you = mFamilies.front();
    mSandboxGoals.clear();
    auto goal = [&](const std::string& text, const std::string& state, bool done) { mSandboxGoals.push_back({text, state, done}); };

    if (you.F().bossMode == BossMode::War && BossAgent())   // no goal of the game's: it does not count for the win
        goal(TrF("Take down %1", {mBossName}), std::string(), false);
    const size_t firstGoal = mSandboxGoals.size();
    if (rules.On("goalfamilies")) {
        int rivals = 0;
        for (const ScriptFamily& f : mFamilies) rivals += f.id != 0 && !f.lost;
        goal(Tr("Wipe out the rivals"), TrF("%1 left", {std::to_string(rivals)}), rivals == 0);
    }
    if (const Economy* economy = ActiveEconomy()) {
        // the businesses that count: those a family can own (not the safehouses - losing yours is another matter)
        const std::vector<LevelDistrict>& districts = mContext->level.Districts();
        std::vector<int> owned(districts.size() + 1, 0), all(districts.size() + 1, 0);
        int ownedTotal = 0, total = 0;
        for (const Business& b : economy->Businesses()) {
            if (!b.CanBeOwned() || b.destroyed || b.kind == BusinessKind::Safehouse) continue;
            const int district = mContext->level.DistrictAt(b.entrance);
            const size_t slot = district < 0 ? districts.size() : (size_t)district;
            ++all[slot];
            ++total;
            if (b.owner == 0) {
                ++owned[slot];
                ++ownedTotal;
            }
        }
        if (const int wanted = rules.Int("goalbusinesses"); wanted > 0)
            goal(Tr("Own businesses"), std::to_string(ownedTotal) + " / " + std::to_string(wanted), ownedTotal >= wanted);
        if (rules.On("goaldistrict")) {
            // the district you are nearest to owning
            size_t best = 0;
            for (size_t d = 0; d < districts.size(); ++d)
                if (all[d] > 0 && (all[best] == 0 || owned[d] * all[best] > owned[best] * all[d])) best = d;
            const bool done = !districts.empty() && all[best] > 0 && owned[best] == all[best];
            goal(Tr("Own a district"),
                 districts.empty() ? std::string() : Tr(districts[best].name) + "  " + std::to_string(owned[best]) + " / " + std::to_string(all[best]),
                 done);
        }
        if (rules.On("goalcity")) goal(Tr("Own the city"), std::to_string(ownedTotal) + " / " + std::to_string(total), total > 0 && ownedTotal == total);
    }
    if (const int wanted = rules.Int("goalmoney"); wanted > 0)
        goal(Tr("Reach money"), Money(you.Money()) + " / " + Money(wanted), you.Money() >= wanted);
    if (const int days = rules.Int("goaldays"); days > 0) {
        const int day = (int)(mGameTime / kDaySeconds);
        goal(Tr("Survive days"), TrF("Day %1 of %2", {std::to_string(std::min(day + 1, days)), std::to_string(days)}), day >= days);
    }
    if (you.won || you.lost) return;   // decided: the lines stay, the game goes on

    const bool reached = mSandboxGoals.size() > firstGoal &&
                         std::all_of(mSandboxGoals.begin() + (std::ptrdiff_t)firstGoal, mSandboxGoals.end(), [](const SandboxGoal& g) { return g.done; });
    const int limit = rules.Int("timelimit");
    if (reached) {
        LogInfo("sandbox: every goal reached after %.0f s", mGameTime);
        const bool onlyRivals = mSandboxGoals.size() == firstGoal + 1 && rules.On("goalfamilies");
        HostLevelEnd(true, onlyRivals ? OriginalTextRaw(text::kOtherBossesDied) : Tr("You have reached your goals!"));
    } else if (limit > 0 && mGameTime >= limit * 60.f) {
        LogInfo("sandbox: the time limit of %d minutes is over", limit);
        HostLevelEnd(false, Tr("The time is up!"));
    }
}

void ConquestMode::AppendRivalActions(GameContext& ctx, std::vector<RivalAction>& actions) {
    (void)ctx;
    for (const AiFamily& ai : mAi)
        for (const AiTask& t : ai.tasks) {
            const Agent* man = nullptr;   // the line starts at the leader, else at the first man who still lives
            if (const Agent* leader = t.leader ? mWorld.FindAgent(t.leader) : nullptr; leader && leader->alive) man = leader;
            for (size_t i = 0; i < t.men.size() && !man; ++i)
                if (const Agent* a = mWorld.FindAgent(t.men[i]); a && a->alive && !a->removed) man = a;
            if (!man) continue;
            const char* text = t.kind == AiTask::Kind::Attack    ? "Attack"
                               : t.kind == AiTask::Kind::Defend  ? "Defend"
                               : t.kind == AiTask::Kind::Explore ? "Scout"
                               : t.kind == AiTask::Kind::Recruit ? "Recruit"
                               : t.takeOver                      ? "Takeover"
                                                                 : "Extort";
            actions.push_back({ai.id, man->position, t.where, text});
        }
}

void ConquestMode::DrawSandboxGoals(GameContext& ctx) {
    if (!mSandbox || Modal() || (mSandboxGoals.empty() && mSandboxRules.Int("timelimit") <= 0)) return;
    Ui& ui = ctx.ui;
    const ScriptFamily& you = mFamilies.front();
    const UiFont* font = ui.Font("impact", 14);
    const float w = 250, line = 16, x = (Ui::kCanvasWidth - w) * 0.5f, y = ui.VisibleTop() + 4;
    const int limit = mSandboxRules.Int("timelimit");
    const bool clock = limit > 0 && !you.won && !you.lost;
    const float h = (mSandboxGoals.size() + (clock ? 1 : 0)) * line + 8;
    ui.RoundRect(x, y, w, h, 5, {0, 0, 0, 0.5f});
    float ty = y + 4;
    const UiColor open{0.93f, 0.9f, 0.84f, 1}, done{0.35f, 1.f, 0.3f, 1}, value{1.f, 0.82f, 0.38f, 1};
    for (const SandboxGoal& g : mSandboxGoals) {
        ui.TextFitRaw(font, g.text, x + 8, ty, w * 0.5f - 10, g.done ? done : open);
        const float stateW = ui.TextWidthRaw(font, g.state);
        const float scale = std::min(1.f, (w * 0.5f - 8) / std::max(1.f, stateW));
        ui.TextRaw(font, g.state, x + w - 8 - stateW * scale, ty, g.done ? done : value, scale);
        ty += line;
    }
    if (clock) {
        const int left = std::max(0, (int)(limit * 60.f - mGameTime));
        char text[32];
        std::snprintf(text, sizeof text, "%d:%02d", left / 60, left % 60);
        ui.TextFit(font, "Time left", x + 8, ty, w * 0.5f - 10, open);
        const float stateW = ui.TextWidthRaw(font, text);
        ui.TextRaw(font, text, x + w - 8 - stateW, ty, left < 120 ? UiColor{1, 0.35f, 0.3f, 1} : value);
    }
}

}  // namespace reborn
