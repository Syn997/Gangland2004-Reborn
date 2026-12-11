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
// =====================================================================================================
#pragma once

#include "core/random.h"

#include <string>
#include <vector>

namespace reborn {

struct BossJob {
    std::string id;            // section name ("Mission2_1")
    std::string script, guard, description, arguments;
    struct Edge {
        std::string target;
        float weight = 1;
        bool locked = false;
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

private:
    std::string mName;
    std::vector<BossJob> mJobs;
};

}  // namespace reborn
