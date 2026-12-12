// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  modes/balance_mode.cpp - Type = balance: one man against one, every pair of types, measured (milestone T.5)
// =====================================================================================================
//  A development tool: the city of a tactical game with nobody in it, and duels at a few places far apart. Each
//  duel puts a man of type A (your family) and one of type B (the enemy) `Distance` metres apart, both attack,
//  and the time until one falls is noted (a draw after `Timeout` s). Every pair is fought `Rounds` times, half of
//  them with the sides swapped. When all are done the table goes into reborn.log:
//
//      balance: A vs B  A wins 7 of 10  mean 8.4 s  (A's health left 31 %)  price A $500  B $800
//
//      [Scenario]
//      Type  = balance
//      Level = data/maps/conquest/little_italy/con1/little_italy.ini
//      [Balance]
//      Types    = HERO, HENCHMAN, GUNMAN          ; default: the hero and every type with a RecruitCost
//      Weapons  = HERO=HANDGUN                    ; a type's weapon instead of its first (level 1)
//      Rounds   = 10
//      Distance = 12
//      Timeout  = 60
//      Speed    = 8                               ; simulation steps a frame (the table runs this much faster)
//      Arenas   = 60,60, 140,60, 60,140, 140,140  ; where the duels are fought (x,z; at least 50 m apart)
//      Balance  = reborn                          ; or original (game/world/balance.h)
//
//  Run it with --scenario <file> --seconds <long enough>; "balance: done" ends the table and the program.
// =====================================================================================================
#include "modes/tactical/tactical_mode.h"

#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"
#include "game/characters/character_library.h"
#include "game/characters/weapons.h"
#include "game/campaign/scenario.h"
#include "game/world/balance.h"

#include <algorithm>
#include <map>

#include <SDL.h>

namespace reborn {

class BalanceMode : public TacticalMode {
public:
    bool Start(GameContext& ctx) override {
        if (!TacticalMode::Start(ctx)) return false;
        const IniFile& ini = ctx.scenario.ini;
        mWorld.Tuning().playerDamageTaken = mWorld.Tuning().enemyDamageTaken = 1.f;
        for (Agent& a : mWorld.Agents())   // the squad the level starts with: only the duels' men fight here
            if (a.team == Team::Player || a.team == Team::Enemy) mWorld.Remove(a);
        SetRebornBalance(ToLower(ini.Get("balance", "balance", "reborn")) != "original");
        std::vector<std::string> types = SplitList(ini.Get("balance", "types"));
        if (types.empty()) {
            types.push_back("HERO");
            for (const std::string& id : GetCharacters().Ids())
                if (const CharacterType* t = GetCharacters().Get(id); t && t->Stats().recruitCost > 0 && ToUpper(id) != "HERO")
                    types.push_back(ToUpper(id));
        }
        for (const std::string& w : SplitList(ini.Get("balance", "weapons"))) {
            const size_t eq = w.find('=');
            if (eq != std::string::npos) mWeapons[ToUpper(Trim(w.substr(0, eq)))] = ToUpper(Trim(w.substr(eq + 1)));
        }
        mRounds = std::max(1, ini.GetInt("balance", "rounds", 10));
        mDistance = ini.GetFloat("balance", "distance", 12.f);
        mTimeout = ini.GetFloat("balance", "timeout", 60.f);
        mSpeed = std::clamp(ini.GetInt("balance", "speed", 8), 1, 64);
        const std::vector<std::string> arenas = SplitList(ini.Get("balance", "arenas", "60,60"));
        for (size_t i = 0; i + 1 < arenas.size(); i += 2)
            mArenas.push_back({Vec3((float)std::atof(arenas[i].c_str()), 0, (float)std::atof(arenas[i + 1].c_str()))});
        // each place's two men are families of their own, at war only with each other: a man who runs for
        // cover into the next place, or the squad the level starts with, does not join another duel
        std::vector<int> families = {0, 1};
        for (size_t i = 0; i < mArenas.size(); ++i) families.insert(families.end(), {FamilyOf(i, 0), FamilyOf(i, 1)});
        for (const int x : families)
            for (const int y : families)
                if (x < y && !(x >= kFirstFamily && (x - kFirstFamily) / 2 == (y - kFirstFamily) / 2))
                    mWorld.Relations().SetAllied(x, y, true);
        for (size_t a = 0; a < types.size(); ++a)
            for (size_t b = a; b < types.size(); ++b)
                for (int r = 0; r < mRounds; ++r) mJobs.push_back({types[a], types[b], r % 2 == 1});
        LogInfo("balance: %zu types, %zu duels at %zu places", types.size(), mJobs.size(), mArenas.size());
        return true;
    }

    void Update(GameContext& ctx, float dt) override {
        if (ctx.paused) return TacticalMode::Update(ctx, dt);   // T.4: P holds the duels
        for (int step = 0; step < mSpeed && !mDone; ++step) Step(ctx, dt);   // [Balance] Speed steps a frame
    }

private:
    void Step(GameContext& ctx, float dt) {
        TacticalMode::Update(ctx, dt);
        mClock += dt;
        for (Arena& arena : mArenas) {
            if (arena.job >= 0) Watch(arena);
            if (arena.job < 0 && !arena.dead && mNext < mJobs.size() && Begin(arena, mNext)) ++mNext;
        }
        const bool noPlace = std::all_of(mArenas.begin(), mArenas.end(), [](const Arena& a) { return a.dead; });
        if (!mDone && (mNext >= mJobs.size() || noPlace) &&
            std::all_of(mArenas.begin(), mArenas.end(), [](const Arena& a) { return a.job < 0; })) {
            mDone = true;
            Report();
            SDL_Event quit{};   // the table is written: end the run as a closed window would
            quit.type = SDL_QUIT;
            SDL_PushEvent(&quit);
        }
    }

    struct Job {
        std::string a, b;
        bool swapped;   // A is the enemy this time
    };
    struct Arena {
        Vec3 centre;
        int job = -1;
        bool dead = false;   // no room for a duel here: not used again
        int idA = 0, idB = 0;
        float started = 0;
    };
    struct Result {
        int winsA = 0, winsB = 0, draws = 0;
        float time = 0, healthLeftA = 0, healthLeftB = 0;
        float damageByA = 0, damageByB = 0;   // hit points taken off the other, over all rounds
    };

    static constexpr int kFirstFamily = 10;
    static int FamilyOf(size_t place, int side) { return kFirstFamily + 2 * (int)place + side; }

    Agent* SpawnFor(const std::string& type, Team team, const Vec3& at, float yaw) {
        Agent* a = mWorld.Spawn(type, team, at, yaw);
        if (!a) return nullptr;
        if (const auto w = mWeapons.find(type); w != mWeapons.end()) mWorld.GiveWeapon(*a, w->second);
        return a;
    }

    bool Begin(Arena& arena, size_t index) {
        const Job& job = mJobs[index];
        // two walkable points `Distance` apart that see each other
        Vec3 p, q;
        bool found = false;
        for (int attempt = 0; attempt < 60 && !found; ++attempt) {
            p = mWorld.Nav().RandomWalkable(mRandom, arena.centre, 15.f);
            const float angle = mRandom.Range(0.f, 6.2831853f);
            q = Vec3(p.x + std::cos(angle) * mDistance, p.y, p.z + std::sin(angle) * mDistance);
            found = mWorld.Nav().WalkableAt(q) && mWorld.Nav().LineOfSight(p, q);
        }
        if (!found) {
            LogWarn("balance: no place for a duel near %.0f,%.0f: that place is left out", arena.centre.x, arena.centre.z);
            arena.dead = true;   // the job stays for another place
            return false;
        }
        const Team teamA = job.swapped ? Team::Enemy : Team::Player, teamB = job.swapped ? Team::Player : Team::Enemy;
        Agent* a = SpawnFor(job.a, teamA, p, 0);
        Agent* b = SpawnFor(job.b, teamB, q, 0);
        if (!a || !b) {
            LogWarn("balance: cannot spawn %s or %s", job.a.c_str(), job.b.c_str());
            if (a) mWorld.Remove(*a);
            if (b) mWorld.Remove(*b);
            mResults[{job.a, job.b}].draws++;
            return true;
        }
        const size_t place = (size_t)(&arena - mArenas.data());
        a->family = FamilyOf(place, 0);
        b->family = FamilyOf(place, 1);
        if (teamA == Team::Player) mPlayerIds.push_back(a->id);
        else mEnemyIds.push_back(a->id);
        if (teamB == Team::Player) mPlayerIds.push_back(b->id);
        else mEnemyIds.push_back(b->id);
        mWorld.Attack(*a, *b, true);
        mWorld.Attack(*b, *a, true);
        arena.job = (int)index;
        arena.idA = a->id;
        arena.idB = b->id;
        arena.started = mClock;
        return true;
    }

    void Watch(Arena& arena) {
        const Job& job = mJobs[(size_t)arena.job];
        Agent* a = mWorld.FindAgent(arena.idA);
        Agent* b = mWorld.FindAgent(arena.idB);
        const bool aDown = !a || !a->alive, bDown = !b || !b->alive;
        const float time = mClock - arena.started;
        if (!aDown && !bDown && time < mTimeout) {
            // keep them at it - but a man who hid is not seen (stealth types): the other loses him, as he would
            // a man he found himself, until he shows himself again (World::UpdateStealth)
            if (b->hidden && a->targetId == b->id) a->targetId = 0;
            if (a->hidden && b->targetId == a->id) b->targetId = 0;
            if (a->targetId == 0 && !a->Paralyzed() && !b->hidden) mWorld.Attack(*a, *b, true);
            if (b->targetId == 0 && !b->Paralyzed() && !a->hidden) mWorld.Attack(*b, *a, true);
            return;
        }
        Result& r = mResults[{job.a, job.b}];
        if (aDown && !bDown) ++r.winsB;
        else if (bDown && !aDown) ++r.winsA;
        else ++r.draws;
        r.time += time;
        if (b) r.damageByA += std::min(b->maxHealth, b->maxHealth - std::max(0.f, b->health));
        if (a) r.damageByB += std::min(a->maxHealth, a->maxHealth - std::max(0.f, a->health));
        if (bDown && !aDown) r.healthLeftA += a->health / std::max(1.f, a->maxHealth);   // the winner's, averaged over wins
        if (aDown && !bDown) r.healthLeftB += b->health / std::max(1.f, b->maxHealth);
        if (a) mWorld.Remove(*a);
        if (b) mWorld.Remove(*b);
        arena.job = -1;
    }

    void Report() {
        for (const auto& [pair, r] : mResults) {
            const int n = r.winsA + r.winsB + r.draws;
            const CharacterType* ta = GetCharacters().Get(pair.first);
            const CharacterType* tb = GetCharacters().Get(pair.second);
            // damage per second each way, and from it the time one would need to kill the other (both at full health)
            const float dpsA = r.time > 0 ? r.damageByA / r.time : 0, dpsB = r.time > 0 ? r.damageByB / r.time : 0;
            const float hpA = ta ? ta->Stats().hitPoints : 0, hpB = tb ? tb->Stats().hitPoints : 0;
            LogInfo("balance: %-18s vs %-18s  A wins %2d  B wins %2d  draws %2d  mean %5.1f s  dps A %5.2f B %5.2f  "
                    "kill A->B %6.0f s B->A %6.0f s  hp A %.0f B %.0f  price A $%d B $%d",
                    pair.first.c_str(), pair.second.c_str(), r.winsA, r.winsB, r.draws, n ? r.time / n : 0.f, dpsA, dpsB,
                    dpsA > 0 ? hpB / dpsA : 9999.f, dpsB > 0 ? hpA / dpsB : 9999.f, hpA, hpB,
                    ta ? ta->Stats().recruitCost : 0, tb ? tb->Stats().recruitCost : 0);
        }
        LogInfo("balance: done (%s rules)", GetBalance().reborn ? "Reborn" : "original");
    }

    std::map<std::string, std::string> mWeapons;
    std::vector<Job> mJobs;
    std::vector<Arena> mArenas;
    std::map<std::pair<std::string, std::string>, Result> mResults;
    size_t mNext = 0;
    int mRounds = 10, mSpeed = 8;
    float mDistance = 12, mTimeout = 60, mClock = 0;
    bool mDone = false;
    Random mRandom{4711};
};

REBORN_REGISTER_GAME_MODE("balance", BalanceMode);

}  // namespace reborn
