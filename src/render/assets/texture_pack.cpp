// SPDX-License-Identifier: GPL-3.0-or-later
// render/assets/texture_pack.cpp - see texture_pack.h
#include "render/assets/texture_pack.h"

#include "core/log.h"

#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace reborn {

std::string TexturePackFolder(const std::string& rebornRoot) {
    return (fs::u8path(rebornRoot) / "textures" / "hd").u8string();
}

bool TexturePack::Open(const std::string& folder) {
    mFolder = folder;
    mEntries.clear();
    std::ifstream in(fs::u8path(folder) / "index.txt");
    if (!in) return false;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t tab = line.find('\t');
        if (line.empty() || line[0] == ';' || tab == std::string::npos) continue;
        mEntries[line.substr(0, tab)] = (size_t)std::stoull(line.substr(tab + 1));
    }
    if (!mEntries.empty()) LogInfo("HD textures: %zu in %s", mEntries.size(), folder.c_str());
    return !mEntries.empty();
}

std::string TexturePack::Find(const std::string& gamePath, size_t sourceSize) const {
    auto it = mEntries.find(gamePath);
    if (it == mEntries.end() || it->second != sourceSize) return {};
    return (fs::u8path(mFolder) / fs::u8path(gamePath)).u8string();
}

}  // namespace reborn
