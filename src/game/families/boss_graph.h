// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/families/boss_graph.h - The boss's chain of jobs (data/maps/conquest/<district>/<chapter>/_bossgraph.ini)
// =====================================================================================================
//  The original chapters are not single missions: the boss phones you with jobs, one after the other.
//  _bossgraph.ini lists them:
//
//      [Mission1]
//      Script         = data/lua/npcboss/extort_armsdealer.lua      the job (an original Lua script)
//      GuardScript    = data/lua/npcboss/extort_armsdealer_guard.lua returns true if it can be played now
//      Description    = Extort armsdealer
//      ExtraArguments = CheckOtherFamilies: 1                         handed to the script (arg[1])
//      Edge01_1       = ( Target = Mission2_1, Weight = 0.9, Locked = false )   the next jobs, by weight
//
//  The first job is the one no edge leads to (gangland.exe: the graph's root). Every job is played once per game;
//  after a job without a playable next job the boss goes back along the path to an earlier job and offers another
//  of its branches (EventEngine 0x5a1a20 / 0x5a1da0); when none is left the chain is over.
//
//  Locked edges (the parser 0x5a24ff..0x5a2745 sets the edge's flag, 0x5a6240) are never taken: advance (0x5a1b72)
//  skips them, retreat (0x5a1e35) locks the edge it goes back over. Only the scripts open one: mission.unlockedge
//  (0x5a3d80) / mission.lockedge (0x5a3c20) find the edge by its key name ("Edge02_1") - no shipped script calls
//  them, so the side jobs chapters 3 and 4 put behind locked edges never come in the original either.
//  mission.injectnode (0x5a4700 -> EventEngine::injectDynamicNode 0x5a2dc0) adds a job while one runs: a new node
//  with the given script, guard, arguments and an open edge of the given weight from the current job to it.
//  Unlocked / locked edges and injected jobs are game state (saved by the conquest mode).
// =====================================================================================================
#pragma once

#include "core/random.h"

#include <deque>
#include <string>
#include <vector>

namespace reborn {

struct BossJob {
    std::string id;            // section name ("Mission2_1")
    std::string script, guard, description, arguments;
    struct Edge {
        std::string name;      // the key ("edge02_1"), what mission.lockedge / unlockedge name
        std::string target;
        float weight = 0.5f;   // the edge's constructor 0x5a6080; below 0 it is 0 (0x5a6270)
        bool locked = false;
        bool lockedAtStart = false;   // as the file (or mission.injectnode) made it: a saved game keeps the changes
    };
    std::vector<Edge> edges;
};

class BossGraph {
public:
    bool Load(const std::string& vfsPath);
    bool Empty() const { return mJobs.empty(); }
    const BossJob* First() const { return mJobs.empty() ? nullptr : &mJobs.front(); }
    const BossJob* Find(const std::string& id) const;
    /// The next job after `job`, picked by the edge weights (null: the chain is over).
    const BossJob* Next(const BossJob& job, Random& random) const;
    /// gangland.exe 0x5a1a20: among the open edges, the one with the highest random(0..1) x weight / max weight.
    static const BossJob::Edge* Pick(const std::vector<const BossJob::Edge*>& edges, Random& random);
    const std::string& Name() const { return mName; }

    /// mission.lockedge / unlockedge (0x5a3c20 / 0x5a3d80): false if no edge has that name.
    bool SetLocked(const std::string& edge, bool locked);
    /// mission.injectnode (0x5a2dc0): a new job and an open edge from `from` to it; null if `from` is unknown.
    /// The new job's id is "injected<n>" (the original makes up a random name), so a saved game can name it.
    const BossJob* Inject(const std::string& from, const std::string& script, const std::string& guard,
                          const std::string& arguments, float weight);

    /// The changes made during play, for a saved game: "edge=0|1;..." and the injected jobs in order.
    std::string SavedLocks() const;
    std::string SavedInjections() const;
    /// Repeats them on the graph just loaded (injections first: their edges can be locked too).
    void Restore(const std::string& locks, const std::string& injections);

private:
    BossJob::Edge* FindEdge(const std::string& name);
    std::string mName;
    std::deque<BossJob> mJobs;   // a deque: injected jobs do not move the jobs the conquest mode points at
    struct Injection {
        std::string from, script, guard, arguments;
        float weight;
    };
    std::vector<Injection> mInjections;
};

}  // namespace reborn
