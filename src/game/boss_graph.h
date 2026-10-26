// =====================================================================================================
//  game/boss_graph.h - The boss's chain of jobs (data/maps/conquest/<district>/<chapter>/_bossgraph.ini)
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
//  The first section after [Graph] is the first job; a job without edges ends the chain.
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
    const std::string& Name() const { return mName; }

private:
    std::string mName;
    std::vector<BossJob> mJobs;
};

}  // namespace reborn
