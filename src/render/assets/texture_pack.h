// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/assets/texture_pack.h - HD textures made on the player's PC from the game's own (milestone M.1)
// =====================================================================================================
//  Reborn ships no game art. `GanglandReborn --upscale-textures` (UpscaleTextures.bat) reads the copy's textures,
//  has Real-ESRGAN upscale them 4x on the player's graphics card and writes them, compressed with their mipmaps, to
//
//      Reborn/textures/hd/index.txt              one line per texture: <game path> TAB <size of the game's file>
//      Reborn/textures/hd/<game path>.dds        e.g. textures/hd/data/textures/city/wall_01.dds
//
//  The texture cache takes a texture from here when the game's file has the recorded size (another language or
//  version of the file keeps the original) and it comes from the game's archives (a mod's texture wins).
//  Setting "HD textures" (settings.ini [Graphics] HdTextures).
// =====================================================================================================
#pragma once

#include <cstddef>
#include <string>
#include <unordered_map>

namespace reborn {

class TexturePack {
public:
    /// Reads `folder`/index.txt; false when there is no pack.
    bool Open(const std::string& folder);
    bool Empty() const { return mEntries.empty(); }
    size_t Count() const { return mEntries.size(); }
    /// The pack's file for a game texture (normalized path, size of the game's file), or "".
    std::string Find(const std::string& gamePath, size_t sourceSize) const;
    const std::string& Folder() const { return mFolder; }

private:
    std::string mFolder;
    std::unordered_map<std::string, size_t> mEntries;
};

/// The pack's folder under the Reborn folder.
std::string TexturePackFolder(const std::string& rebornRoot);

}  // namespace reborn
