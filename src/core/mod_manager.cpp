// SPDX-License-Identifier: GPL-3.0-or-later
// core/mod_manager.cpp - see mod_manager.h
#include "core/mod_manager.h"

#include "core/ini_file.h"
#include "core/localization.h"
#include "core/log.h"
#include "core/strings.h"
#include "core/vfs.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace reborn {

std::string ModInfo::ScenarioDirectory() const {
    return (fs::u8path(folder) / "scenarios").u8string();
}

std::string ModInfo::ScriptDirectory() const {
    return (fs::u8path(folder) / "scripts").u8string();
}

std::string ModInfo::Option(const std::string& wanted) const {
    for (const ModOption& o : options)
        if (ToLower(o.name) == ToLower(wanted)) return o.value;
    return "";
}

namespace {
/// mod.ini is usually saved as UTF-8; the game's texts are Latin-1 (like its own files). Text that is not UTF-8
/// stays as it is.
std::string Latin1(const std::string& text) {
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        const unsigned char c = (unsigned char)text[i];
        if (c < 0x80) out += (char)c;
        else if ((c == 0xC2 || c == 0xC3) && i + 1 < text.size() && ((unsigned char)text[i + 1] & 0xC0) == 0x80)
            out += (char)(((c & 0x03) << 6) | ((unsigned char)text[++i] & 0x3F));
        else if (c >= 0xC4 && c < 0xF8) {   // beyond Latin-1: one '?' for the whole character
            out += '?';
            while (i + 1 < text.size() && ((unsigned char)text[i + 1] & 0xC0) == 0x80) ++i;
        } else return text;   // not UTF-8: Latin-1 already
    }
    return out;
}

bool ReadDiskIni(const fs::path& path, IniFile& ini) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::stringstream text;
    text << in.rdbuf();
    ini.Parse(text.str());
    return true;
}
}  // namespace

void ModManager::Discover(const std::string& modsDirectory) {
    mMods.clear();
    mDirectory = modsDirectory;
    IniFile choices;   // the player's (MODS screen)
    ReadDiskIni(fs::u8path(modsDirectory) / "enabled.ini", choices);
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(fs::u8path(modsDirectory), ec)) {
        if (!entry.is_directory(ec)) continue;
        ModInfo mod;
        mod.folder = entry.path().u8string();
        mod.id = entry.path().filename().u8string();
        mod.name = mod.id;

        // mod.ini lives on disk next to the mod's files (not in the VFS)
        IniFile ini;
        if (ReadDiskIni(entry.path() / "mod.ini", ini)) {
            mod.name = Latin1(ini.Get("mod", "name", mod.id));
            mod.author = Latin1(ini.Get("mod", "author"));
            mod.version = ini.Get("mod", "version");
            mod.description = Latin1(ini.Get("mod", "description"));
            mod.priority = ini.GetInt("mod", "priority", 0);
            mod.enabled = ini.GetInt("mod", "enabled", 1) != 0;
            GetLocalization().AddGerman(mod.name, Latin1(ini.Get("mod", "name_de")));
            GetLocalization().AddGerman(mod.description, Latin1(ini.Get("mod", "description_de")));
            for (const IniFile::Section& section : ini.Sections()) {   // [Option.<name>]
                if (section.name.rfind("option.", 0) != 0) continue;
                ModOption option;
                option.name = section.name.substr(7);
                option.label = Latin1(section.Get("label", option.name));
                option.values = SplitList(section.Get("values"));
                if (option.values.empty()) continue;
                option.value = section.Get("default", option.values.front());
                GetLocalization().AddGerman(option.label, Latin1(section.Get("label_de")));
                const std::vector<std::string> german = SplitList(Latin1(section.Get("values_de")));
                for (size_t i = 0; i < german.size() && i < option.values.size(); ++i)
                    GetLocalization().AddGerman(option.values[i], german[i]);
                mod.options.push_back(std::move(option));
            }
        }
        // the player's choices win over mod.ini's
        const std::string key = ToLower(mod.id);
        if (const IniFile::Section* s = choices.Find("enabled"); s && s->Has(key)) mod.enabled = s->GetInt(key, 1) != 0;
        if (const IniFile::Section* s = choices.Find("priority"); s && s->Has(key)) mod.priority = s->GetInt(key, 0);
        if (const IniFile::Section* s = choices.Find("options." + key))
            for (ModOption& option : mod.options) {
                const std::string chosen = s->Get(ToLower(option.name));
                for (const std::string& v : option.values)
                    if (ToLower(v) == ToLower(chosen)) option.value = v;
            }
        mod.enabledAtStart = mod.enabled;
        mMods.push_back(std::move(mod));
    }
    Sort();
}

void ModManager::Sort() {
    std::stable_sort(mMods.begin(), mMods.end(), [](const ModInfo& a, const ModInfo& b) {
        return a.priority != b.priority ? a.priority < b.priority : a.id < b.id;
    });
}

bool ModManager::SaveChoices() const {
    if (mDirectory.empty()) return false;
    std::ofstream out(fs::u8path(mDirectory) / "enabled.ini", std::ios::binary);
    if (!out) {
        LogWarn("mods: cannot write %s/enabled.ini", mDirectory.c_str());
        return false;
    }
    out << "; Gangland Reborn: your choices in the MODS screen (written by the game; mod.ini stays as shipped)\n"
        << "[Enabled]\n";
    for (const ModInfo& m : mMods) out << m.id << " = " << (m.enabled ? 1 : 0) << "\n";
    out << "\n[Priority]\n";
    for (const ModInfo& m : mMods) out << m.id << " = " << m.priority << "\n";
    for (const ModInfo& m : mMods) {
        if (m.options.empty()) continue;
        out << "\n[Options." << m.id << "]\n";
        for (const ModOption& o : m.options) out << o.name << " = " << o.value << "\n";
    }
    return true;
}

void ModManager::MountAll() {
    for (ModInfo& mod : mMods) {
        if (!mod.enabled) {
            LogInfo("Mod '%s' is disabled", mod.name.c_str());
            continue;
        }
        mod.fileCount = GetVfs().AddOverrideDirectory(mod.folder, mod.name);
        LogInfo("Mod '%s' %s: %zu files", mod.name.c_str(), mod.version.c_str(), mod.fileCount);
    }
}

}  // namespace reborn
