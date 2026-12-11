// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  core/lfm_archive.h - Reader for the original game's .lfm archives (Data/*.lfm)
// =====================================================================================================
//  All of Gangland's content (models, textures, maps, scripts, sounds ...) ships in 12 .lfm archives.
//  Five of them (lua, text, maps, characters, locale) are encrypted with a simple keystream XOR.
//  The full layout is documented in docs/formats.md ("LFM archive").
//
//  Usage (normally only the Vfs does this):
//      LfmArchive archive;
//      if (archive.Open("G:/Games/Gangland/Data/models.lfm"))
//          for (const auto& entry : archive.Entries()) {
//              std::vector<uint8_t> bytes;
//              archive.Read(entry, bytes);   // decrypted automatically
//          }
//
//  Read() is thread-safe (one file handle, guarded by a mutex).
// =====================================================================================================
#pragma once

#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <vector>

namespace reborn {

struct LfmEntry {
    std::string name;       // path inside the archive as stored, e.g. "buildings/garage_2x2.mmo"
    uint32_t offset = 0;    // absolute offset of the data in the archive file
    uint32_t size = 0;      // bytes
    uint8_t flags = 0;      // bit 0: data is encrypted
};

class LfmArchive {
public:
    LfmArchive() = default;
    ~LfmArchive();
    LfmArchive(const LfmArchive&) = delete;
    LfmArchive& operator=(const LfmArchive&) = delete;

    /// Opens the archive and reads (and decrypts) its directory.
    bool Open(const std::string& path);
    const std::vector<LfmEntry>& Entries() const { return mEntries; }
    /// Reads one file. Encrypted files are decrypted before returning.
    bool Read(const LfmEntry& entry, std::vector<uint8_t>& out);
    const std::string& Path() const { return mPath; }

    /// The archive cipher. Symmetric: applying it twice restores the input.
    static void XorCipher(uint32_t seed, uint8_t* data, size_t length);

private:
    std::string mPath;
    FILE* mFile = nullptr;
    std::mutex mMutex;
    std::vector<LfmEntry> mEntries;
};

}  // namespace reborn
