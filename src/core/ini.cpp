#include "core/ini.h"
#include "core/vfs.h"
#include <cctype>
#include <cstdlib>
#include <sstream>

namespace gl {

std::string ToLower(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

std::string Trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) ++a;
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}

std::vector<std::string> SplitWS(const std::string& s) {
    std::vector<std::string> r;
    std::istringstream is(s);
    std::string t;
    while (is >> t) r.push_back(t);
    return r;
}

bool Ini::Load(const std::string& vfsPath) {
    mPath = vfsPath;
    std::string text;
    if (!GetVfs().ReadText(vfsPath, text)) return false;
    Parse(text);
    return true;
}

void Ini::Parse(const std::string& text) {
    mSections.clear();
    mSections.push_back(Section{}); // values before the first [section]
    std::istringstream is(text);
    std::string line;
    while (std::getline(is, line)) {
        std::string t = Trim(line);
        if (t.empty() || t[0] == '#' || t[0] == ';' || t.rfind("//", 0) == 0) continue;
        if (t[0] == '[') {
            size_t e = t.find(']');
            Section s;
            s.name = ToLower(Trim(t.substr(1, e == std::string::npos ? std::string::npos : e - 1)));
            mSections.push_back(std::move(s));
            continue;
        }
        size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        std::string k = ToLower(Trim(t.substr(0, eq)));
        std::string v = t.substr(eq + 1);
        size_t c = v.find("//");
        if (c != std::string::npos) v = v.substr(0, c);
        mSections.back().values.emplace_back(k, Trim(v));
    }
}

const Ini::Section* Ini::Find(const std::string& section) const {
    std::string s = ToLower(section);
    for (auto& sec : mSections) if (sec.name == s) return &sec;
    return nullptr;
}

std::string Ini::Get(const Section& s, const std::string& key, const std::string& def) {
    std::string k = ToLower(key);
    for (auto& kv : s.values) if (kv.first == k) return kv.second;
    return def;
}
int Ini::GetInt(const Section& s, const std::string& key, int def) {
    std::string v = Get(s, key);
    return v.empty() ? def : std::atoi(v.c_str());
}
float Ini::GetFloat(const Section& s, const std::string& key, float def) {
    std::string v = Get(s, key);
    return v.empty() ? def : (float)std::atof(v.c_str());
}
std::string Ini::Get(const std::string& section, const std::string& key, const std::string& def) const {
    const Section* s = Find(section);
    return s ? Get(*s, key, def) : def;
}
int Ini::GetInt(const std::string& section, const std::string& key, int def) const {
    const Section* s = Find(section);
    return s ? GetInt(*s, key, def) : def;
}
float Ini::GetFloat(const std::string& section, const std::string& key, float def) const {
    const Section* s = Find(section);
    return s ? GetFloat(*s, key, def) : def;
}

} // namespace gl
