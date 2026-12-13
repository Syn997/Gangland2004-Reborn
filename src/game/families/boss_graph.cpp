// SPDX-License-Identifier: GPL-3.0-or-later
// game/families/boss_graph.cpp - see boss_graph.h
#include "game/families/boss_graph.h"

#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace reborn {

bool BossGraph::Load(const std::string& vfsPath) {
    mJobs.clear();
    mInjections.clear();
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
            edge.name = ToLower(key);
            for (const std::string& item : SplitList(inner)) {
                const size_t eq = item.find('=');
                if (eq == std::string::npos) continue;
                const std::string k = ToLower(Trim(item.substr(0, eq))), v = Trim(item.substr(eq + 1));
                if (k == "target") edge.target = ToLower(v);
                else if (k == "weight") edge.weight = std::max(0.f, (float)std::atof(v.c_str()));
                else if (k == "locked") edge.locked = ToLower(v) == "true";
            }
            edge.lockedAtStart = edge.locked;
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

BossJob::Edge* BossGraph::FindEdge(const std::string& name) {
    const std::string key = ToLower(Trim(name));
    for (BossJob& job : mJobs)
        for (BossJob::Edge& e : job.edges)
            if (e.name == key) return &e;
    return nullptr;
}

bool BossGraph::SetLocked(const std::string& edge, bool locked) {
    // 0x5a3c20 / 0x5a3d80: the edge of that name in the family's graph (its edge list at +0x4c), flag set / cleared
    BossJob::Edge* e = FindEdge(edge);
    if (!e) return false;
    e->locked = locked;
    return true;
}

const BossJob* BossGraph::Inject(const std::string& from, const std::string& script, const std::string& guard,
                                 const std::string& arguments, float weight) {
    // EventEngine::injectDynamicNode (0x5a2dc0): a node (0x5a5650) with script, guard script and arguments, an edge
    // (0x5a6080, not locked) from the current node to it with the weight, both added to the graph's lists
    const std::string fromId = ToLower(Trim(from));
    BossJob* source = nullptr;
    for (BossJob& job : mJobs)
        if (job.id == fromId) source = &job;
    if (!source) return nullptr;
    BossJob job;
    job.id = "injected" + std::to_string(mInjections.size() + 1);
    job.script = Trim(script);
    job.guard = Trim(guard);
    job.arguments = Trim(arguments);
    job.description = job.script;   // the node has no description (only the logs show it)
    BossJob::Edge edge;
    edge.name = job.id + "_edge";
    edge.target = job.id;
    edge.weight = std::max(0.f, weight);
    source->edges.push_back(edge);
    mInjections.push_back({fromId, job.script, job.guard, job.arguments, weight});
    mJobs.push_back(std::move(job));
    LogInfo("Boss graph: job '%s' (%s) injected after '%s'", mJobs.back().id.c_str(), mJobs.back().script.c_str(),
            fromId.c_str());
    return &mJobs.back();
}

std::string BossGraph::SavedLocks() const {
    std::string text;
    for (const BossJob& job : mJobs)
        for (const BossJob::Edge& e : job.edges)
            if (e.locked != e.lockedAtStart) text += (text.empty() ? "" : ";") + e.name + "=" + (e.locked ? "1" : "0");
    return text;
}

std::string BossGraph::SavedInjections() const {
    std::string text;
    for (const Injection& i : mInjections) {
        char weight[32];
        std::snprintf(weight, sizeof weight, "%g", i.weight);
        text += (text.empty() ? "" : ";") + i.from + "|" + i.script + "|" + i.guard + "|" + i.arguments + "|" + weight;
    }
    return text;
}

void BossGraph::Restore(const std::string& locks, const std::string& injections) {
    for (const std::string& entry : SplitList(injections, ';')) {
        std::vector<std::string> f(1);   // empty fields count (a job without a guard script)
        for (char c : entry) {
            if (c == '|') f.emplace_back();
            else f.back() += c;
        }
        if (f.size() == 5) Inject(f[0], f[1], f[2], f[3], (float)std::atof(f[4].c_str()));
    }
    for (const std::string& entry : SplitList(locks, ';')) {
        const size_t eq = entry.find('=');
        if (eq != std::string::npos) SetLocked(entry.substr(0, eq), Trim(entry.substr(eq + 1)) == "1");
    }
}

}  // namespace reborn
