// SPDX-License-Identifier: GPL-3.0-or-later
// game/families/boss_graph.cpp - see boss_graph.h
#include "game/families/boss_graph.h"

#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace reborn {

bool BossGraph::Load(const std::string& vfsPath) {
    mJobs.clear();
    IniFile ini;
    if (!ini.Load(vfsPath)) {
        LogError("boss graph not found: %s", vfsPath.c_str());
        return false;
    }
    mName = ini.Get("graph", "name");
    for (const IniFile::Section& s : ini.Sections()) {
        if (s.name == "graph") continue;
        BossJob job;
        job.id = s.name;
        job.script = Trim(s.Get("script"));
        job.guard = Trim(s.Get("guardscript"));
        job.description = Trim(s.Get("description"));
        job.arguments = Trim(s.Get("extraarguments"));
        for (const auto& [key, value] : s.values) {
            if (!StartsWith(key, "edge")) continue;
            // ( Target = Mission2_1, Weight = 0.9, Locked = false )
            std::string inner = Trim(value);
            if (!inner.empty() && inner.front() == '(') inner.erase(0, 1);
            if (!inner.empty() && inner.back() == ')') inner.pop_back();
            BossJob::Edge edge;
            for (const std::string& item : SplitList(inner)) {
                const size_t eq = item.find('=');
                if (eq == std::string::npos) continue;
                const std::string k = ToLower(Trim(item.substr(0, eq))), v = Trim(item.substr(eq + 1));
                if (k == "target") edge.target = ToLower(v);
                else if (k == "weight") edge.weight = (float)std::atof(v.c_str());
                else if (k == "locked") edge.locked = ToLower(v) == "true";
            }
            if (!edge.target.empty()) job.edges.push_back(edge);
        }
        if (!job.script.empty()) mJobs.push_back(std::move(job));
    }
    LogInfo("Boss graph '%s': %zu jobs", mName.c_str(), mJobs.size());
    return !mJobs.empty();
}

const BossJob* BossGraph::Find(const std::string& id) const {
    const std::string key = ToLower(id);
    for (const BossJob& job : mJobs)
        if (job.id == key) return &job;
    return nullptr;
}

const BossJob::Edge* BossGraph::Pick(const std::vector<const BossJob::Edge*>& edges, Random& random) {
    float maxWeight = 0;
    for (const BossJob::Edge* e : edges) maxWeight = std::max(maxWeight, std::fabs(e->weight));
    const BossJob::Edge* best = nullptr;
    float bestScore = -1;
    for (const BossJob::Edge* e : edges) {
        const float w = maxWeight > 0 ? std::fabs(e->weight) / maxWeight : std::fabs(e->weight);
        const float score = random.Range(0, 1) * w;
        if (score > bestScore) {
            bestScore = score;
            best = e;
        }
    }
    return best;
}

const BossJob* BossGraph::Next(const BossJob& job, Random& random) const {
    float total = 0;
    for (const BossJob::Edge& e : job.edges)
        if (!e.locked && Find(e.target)) total += e.weight;
    if (total <= 0) return nullptr;
    float pick = random.Range(0, total);
    for (const BossJob::Edge& e : job.edges) {
        if (e.locked || !Find(e.target)) continue;
        pick -= e.weight;
        if (pick <= 0) return Find(e.target);
    }
    return Find(job.edges.back().target);
}

}  // namespace reborn
