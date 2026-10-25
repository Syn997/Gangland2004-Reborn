// Gangland Reborn - INI reader matching the game's text files
// (sections in brackets, "Key = Value", comments starting with // # or ;, case-insensitive keys)
#pragma once
#include <string>
#include <vector>

namespace gl {

class Ini {
public:
    struct Section {
        std::string name;
        std::vector<std::pair<std::string, std::string>> values; // key lower-case
    };

    bool Load(const std::string& vfsPath);
    void Parse(const std::string& text);

    const Section* Find(const std::string& section) const;
    std::string Get(const std::string& section, const std::string& key, const std::string& def = "") const;
    int GetInt(const std::string& section, const std::string& key, int def = 0) const;
    float GetFloat(const std::string& section, const std::string& key, float def = 0.f) const;
    const std::vector<Section>& Sections() const { return mSections; }
    const std::string& Path() const { return mPath; }

    static std::string Get(const Section& s, const std::string& key, const std::string& def = "");
    static int GetInt(const Section& s, const std::string& key, int def = 0);
    static float GetFloat(const Section& s, const std::string& key, float def = 0.f);

private:
    std::string mPath;
    std::vector<Section> mSections;
};

std::string ToLower(std::string s);
std::string Trim(const std::string& s);
std::vector<std::string> SplitWS(const std::string& s);

} // namespace gl
