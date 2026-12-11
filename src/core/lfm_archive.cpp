// SPDX-License-Identifier: GPL-3.0-or-later
// core/lfm_archive.cpp - see lfm_archive.h and docs/formats.md ("LFM archive")
#include "core/lfm_archive.h"

#include "core/log.h"

namespace reborn {

namespace {

// Header flags (byte 4 of the file)
constexpr uint8_t kDirectoryEncrypted = 0x04;
constexpr uint8_t kEntriesHaveFlags = 0x02;
// Entry flags
constexpr uint8_t kEntryEncrypted = 0x01;
// Seed constant for the directory keystream
constexpr uint32_t kDirectorySeedOffset = 0xE6C2CF;

uint32_t ReadBigEndian32(const uint8_t* p) {
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}

}  // namespace

LfmArchive::~LfmArchive() {
    if (mFile) fclose(mFile);
}

void LfmArchive::XorCipher(uint32_t seed, uint8_t* data, size_t length) {
    // Linear-congruential keystream; four key bytes per state, remaining bytes use the low byte.
    uint32_t multiplier = seed * 0x10001u + 0x4D3B1949u;
    uint32_t state = seed * 0x1001u + 0x90F4CB27u;
    uint32_t increment = (seed << 8) ^ seed ^ 0xE08ADA15u;

    size_t i = 0;
    for (size_t block = 0; block < length / 4; ++block, i += 4) {
        data[i + 0] ^= uint8_t(state >> 4);
        data[i + 1] ^= uint8_t(state >> 10);
        data[i + 2] ^= uint8_t(state >> 16);
        data[i + 3] ^= uint8_t(state >> 22);
        state = state * multiplier + increment;
    }
    for (; i < length; ++i) data[i] ^= uint8_t(state);
}

bool LfmArchive::Open(const std::string& path) {
    mPath = path;
    mFile = fopen(path.c_str(), "rb");
    if (!mFile) {
        LogError("cannot open archive %s", path.c_str());
        return false;
    }

    uint8_t header[5];
    if (fread(header, 1, 5, mFile) != 5) return false;
    const uint32_t dataStart = ReadBigEndian32(header);
    const uint8_t flags = header[4];
    if (dataStart < 7) return false;

    // The directory spans [5, dataStart). The original decrypts dataStart-1 bytes from offset 5,
    // so read 4 bytes more to keep the keystream of the last directory bytes identical.
    std::vector<uint8_t> dir(dataStart - 1, 0);
    size_t got = fread(dir.data(), 1, dir.size(), mFile);
    if (got < dataStart - 5) return false;
    if (flags & kDirectoryEncrypted) XorCipher(dataStart + kDirectorySeedOffset, dir.data(), dir.size());
    dir.resize(dataStart - 5);

    size_t p = 0;
    auto have = [&](size_t n) { return p + n <= dir.size(); };
    if (!have(2)) return false;
    const unsigned count = (dir[0] << 8) | dir[1];
    p = 2;

    uint32_t offset = dataStart;   // files are stored back to back in directory order
    mEntries.reserve(count);
    for (unsigned i = 0; i < count; ++i) {
        LfmEntry entry;
        size_t nameStart = p;
        while (p < dir.size() && dir[p]) ++p;
        if (!have(1)) return false;
        entry.name.assign((const char*)&dir[nameStart], p - nameStart);
        ++p;   // terminating zero
        if (!have(4)) return false;
        entry.size = ReadBigEndian32(&dir[p]);
        p += 4;
        if (flags & kEntriesHaveFlags) {
            if (!have(1)) return false;
            entry.flags = dir[p++];
        }
        entry.offset = offset;
        offset += entry.size;
        mEntries.push_back(std::move(entry));
    }
    return true;
}

bool LfmArchive::Read(const LfmEntry& entry, std::vector<uint8_t>& out) {
    out.resize(entry.size);
    {
        std::lock_guard<std::mutex> lock(mMutex);
        if (fseek(mFile, (long)entry.offset, SEEK_SET) != 0) return false;
        if (entry.size && fread(out.data(), 1, entry.size, mFile) != entry.size) return false;
    }
    if (entry.flags & kEntryEncrypted) XorCipher(entry.offset + 7u * entry.size, out.data(), out.size());
    return true;
}

}  // namespace reborn
