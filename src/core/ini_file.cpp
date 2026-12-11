// SPDX-License-Identifier: GPL-3.0-or-later
// core/ini_file.cpp - see ini_file.h
#include "core/ini_file.h"

#include "core/strings.h"
#include "core/vfs.h"

#include <cstdlib>
#include <sstream>

namespace reborn {

std::string IniFile::Section::Get(const std::string& key, const std::string& fallback) const {
    std::string k = ToLower(key);
    for (const auto& kv : values)
        if (kv.first == k) return kv.second;
    return fallback;
}

int IniFile::Section::GetInt(const std::string& key, int fallback) const {
    std::string v = Get(key);
    return v.empty() ? fallback : std::atoi(v.c_str());
}

float IniFile::Section::GetFloat(const std::string& key, float fallback) const {
    std::string v = Get(key);
    return v.empty() ? fallback : (float)std::atof(v.c_str());
}

bool IniFile::Section::Has(const std::string& key) const {
    std::string k = ToLower(key);
    for (const auto& kv : values)
        if (kv.first == k) return true;
    return false;
}

bool IniFile::Load(const std::string& vfsPath) {
    mPath = vfsPath;
    std::string text;
    if (!GetVfs().ReadText(vfsPath, text)) return false;
    Parse(text);
    return true;
}

void IniFile::Parse(const std::string& text) {
    mSections.clear();
    mSections.push_back(Section{});   // keys before the first [section]

    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        std::string t = Trim(line);
        if (t.empty() || t[0] == '#' || t[0] == ';' || StartsWith(t, "//")) continue;

        if (t[0] == '[') {
            size_t close = t.find(']');
            Section section;
            section.name = ToLower(Trim(t.substr(1, close == std::string::npos ? std::string::npos : close - 1)));
            mSections.push_back(std::move(section));
            continue;
        }

        size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        std::string key = ToLower(Trim(t.substr(0, eq)));
        std::string value = t.substr(eq + 1);
        size_t comment = value.find("//");
        if (comment != std::string::npos) value = value.substr(0, comment);
        mSections.back().values.emplace_back(key, Trim(value));
    }
}

const IniFile::Section* IniFile::Find(const std::string& section) const {
    std::string name = ToLower(section);
    for (const auto& s : mSections)
        if (s.name == name) return &s;
    return nullptr;
}

std::string IniFile::Get(const std::string& section, const std::string& key, const std::string& fallback) const {
    const Section* s = Find(section);
    return s ? s->Get(key, fallback) : fallback;
}

int IniFile::GetInt(const std::string& section, const std::string& key, int fallback) const {
    const Section* s = Find(section);
    return s ? s->GetInt(key, fallback) : fallback;
}

float IniFile::GetFloat(const std::string& section, const std::string& key, float fallback) const {
    const Section* s = Find(section);
    return s ? s->GetFloat(key, fallback) : fallback;
}

}  // namespace reborn
