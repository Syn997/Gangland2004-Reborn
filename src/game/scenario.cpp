#include "game/scenario.h"
#include "core/log.h"
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace gl
{

    bool LoadScenarioFile(const std::string &path, Scenario &s)
    {
        std::ifstream in(path, std::ios::binary);
        if (!in)
            return false;
        std::stringstream ss;
        ss << in.rdbuf();
        s.ini.Parse(ss.str());
        s.file = path;
        s.name = s.ini.Get("scenario", "name", fs::path(path).stem().string());
        s.description = s.ini.Get("scenario", "description");
        s.type = ToLower(s.ini.Get("scenario", "type", "viewer"));
        s.level = s.ini.Get("scenario", "level");
        s.music = s.ini.Get("scenario", "music");
        s.order = s.ini.GetInt("scenario", "order", 100);
        s.hour = s.ini.GetFloat("scenario", "hour", -1.f);
        s.timeSpeed = s.ini.GetFloat("scenario", "timespeed", 0.f);
        std::string cam = s.ini.Get("scenario", "camera");
        s.hasCamera = !cam.empty() && sscanf(cam.c_str(), "%f,%f,%f,%f,%f", &s.camera[0], &s.camera[1], &s.camera[2], &s.camera[3], &s.camera[4]) == 5;
        return !s.level.empty();
    }

    std::vector<Scenario> LoadScenarios(const std::string &dir)
    {
        std::vector<Scenario> out;
        std::error_code ec;
        for (auto &e : fs::directory_iterator(dir, ec))
        {
            if (e.path().extension() != ".ini")
                continue;
            Scenario s;
            if (LoadScenarioFile(e.path().string(), s))
                out.push_back(std::move(s));
            else
                LogWarn("scenario ignored (no Level=): %s", e.path().string().c_str());
        }
        std::sort(out.begin(), out.end(), [](const Scenario &a, const Scenario &b)
                  { return a.order != b.order ? a.order < b.order : a.name < b.name; });
        LogInfo("Scenarios: %zu found in %s", out.size(), dir.c_str());
        return out;
    }

} // namespace gl
