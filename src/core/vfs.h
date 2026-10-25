// Gangland Reborn - virtual file system over the ORIGINAL game install.
//
// Lookup order for a path such as "data/models/buildings/bank.mmo":
//   1. <reborn>/mods/<path>           (your modifications)
//   2. <game>/<path>                  (loose files: data/streams, custom maps, ...)
//   3. <game>/Data/<archive>.lfm      (archive "models" serves "data/models/...")
// Paths are case-insensitive and accept '\' or '/'.
#pragma once
#include "core/lfm.h"
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace gl {

class Vfs {
public:
    bool Mount(const std::string& gameRoot, const std::string& modsRoot);
    bool Exists(const std::string& path) const;
    bool Read(const std::string& path, std::vector<uint8_t>& out) const;
    bool ReadText(const std::string& path, std::string& out) const;
    // All known files whose normalised path starts with prefix.
    std::vector<std::string> List(const std::string& prefix) const;
    const std::string& GameRoot() const { return mGameRoot; }

    static std::string Normalize(const std::string& path);

private:
    struct ArchRef { LfmArchive* arch; size_t index; };
    std::string mGameRoot, mModsRoot;
    std::vector<std::unique_ptr<LfmArchive>> mArchives;
    std::unordered_map<std::string, ArchRef> mArchiveFiles;
    std::unordered_map<std::string, std::string> mLooseFiles; // normalised -> real path
    std::unordered_map<std::string, std::string> mModFiles;
};

Vfs& GetVfs();

} // namespace gl
