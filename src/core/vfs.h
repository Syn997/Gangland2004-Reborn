// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  core/vfs.h - Virtual file system over the ORIGINAL game installation, with override layers
// =====================================================================================================
//  Every asset the engine loads goes through the Vfs, addressed by the game's own virtual paths, e.g.
//      data/models/buildings/garage_2x2.mmo
//      data/maps/conquest/little_italy/con1/little_italy.ini
//
//  Layers (searched from the top down; the first hit wins):
//
//      +-------------------------------------------+
//      | override layers (mods), last added on top  |   AddOverrideDirectory("Reborn/mods/MyMod", "MyMod")
//      +-------------------------------------------+
//      | loose files of the install                 |   <game>/data/streams/..., <game>/Custom/...
//      +-------------------------------------------+
//      | archives  <game>/Data/<name>.lfm           |   "models.lfm" serves "data/models/..."
//      +-------------------------------------------+
//
//  So a mod replaces any original file by shipping a file with the same virtual path, and the
//  original install is never modified. Paths are case-insensitive and accept '\' or '/'.
//
//  Usage:
//      Vfs& vfs = GetVfs();
//      vfs.MountGame("G:/gangland/GangLand");
//      vfs.AddOverrideDirectory("G:/gangland/GangLand/Reborn/mods/BetterLights", "BetterLights");
//      std::vector<uint8_t> bytes;
//      if (vfs.Read("data/text/tileengine/con01.ini", bytes)) ...
//      LogInfo("served by %s", vfs.Origin("data/text/tileengine/con01.ini").c_str());
// =====================================================================================================
#pragma once

#include "core/lfm_archive.h"

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace reborn {

class Vfs {
public:
    /// Mounts the original game: every Data/*.lfm archive plus the loose files of the install.
    /// Returns false when no archives were found (the original game files are required).
    bool MountGame(const std::string& gameRoot);

    /// Adds a directory that mirrors virtual paths (e.g. <dir>/data/models/...). It overrides
    /// everything mounted before it. Used for mods; returns the number of files it provides.
    size_t AddOverrideDirectory(const std::string& directory, const std::string& label);

    /// A file of Reborn's own that exists only in memory (e.g. the level ini of the joined city, game/city/city_join.h).
    /// Every layer comes before it: a mod or the install replaces it by shipping a file with the same path.
    void AddBuiltInFile(const std::string& path, const std::string& text);

    bool Exists(const std::string& path) const;
    bool Read(const std::string& path, std::vector<uint8_t>& out) const;
    bool ReadText(const std::string& path, std::string& out) const;

    /// All virtual paths starting with `prefix` (merged over all layers, sorted, unique).
    std::vector<std::string> List(const std::string& prefix) const;
    /// The path that is really read for `path` (after the language's redirects), normalized; "" if missing.
    std::string Resolve(const std::string& path) const;
    /// Which layer serves a path ("models.lfm", "game folder", a mod label, or "" if missing).
    std::string Origin(const std::string& path) const;

    const std::string& GameRoot() const { return mGameRoot; }

    /// The language's file redirects (core/localization.h: the .lcl "filename" entries, e.g.
    /// data/sound/voice/ -> data/locale/speech/). A path that starts with a redirected file or folder is read
    /// from the new place when a file exists there; otherwise from the original one. Replaces the old list.
    void SetRedirects(const std::vector<std::pair<std::string, std::string>>& redirects);

    /// Canonical form of a path: lower case, forward slashes, no "./", no leading "/".
    static std::string Normalize(const std::string& path);

private:
    // Where a file physically lives: on disk, or inside an archive.
    struct Source {
        std::string diskPath;            // set for loose files
        LfmArchive* archive = nullptr;   // set for archived files
        size_t entryIndex = 0;
    };
    struct Layer {
        std::string label;
        std::unordered_map<std::string, Source> files;
    };

    const Source* Lookup(const std::string& normalizedPath, const Layer** layer = nullptr) const;
    const Source* LookupLayers(const std::string& normalizedPath, const Layer** layer) const;
    static size_t IndexDirectory(const std::string& root, Layer& layer, bool skipArchives);

    std::string mGameRoot;
    std::vector<std::unique_ptr<LfmArchive>> mArchives;
    std::vector<Layer> mLayers;   // index 0 = lowest priority
    std::unordered_map<std::string, std::string> mBuiltIn;   // normalized path -> text (below every layer)
    std::vector<std::pair<std::string, std::string>> mRedirects;   // normalized from -> to
};

/// The engine-wide file system instance.
Vfs& GetVfs();

}  // namespace reborn
