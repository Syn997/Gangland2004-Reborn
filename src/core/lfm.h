// Gangland Reborn - reader for the original game's .lfm archives (see docs/formats.md)
#pragma once
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
#include <mutex>

namespace gl {

struct LfmEntry {
    std::string name;     // path inside archive as stored (original case)
    uint32_t offset = 0;  // absolute offset in archive file
    uint32_t size = 0;
    uint8_t flags = 0;    // bit0: data encrypted
};

class LfmArchive {
public:
    ~LfmArchive();
    bool Open(const std::string& path);
    const std::vector<LfmEntry>& Entries() const { return mEntries; }
    bool Read(const LfmEntry& e, std::vector<uint8_t>& out);
    const std::string& Path() const { return mPath; }

    // Keystream XOR used by the archive format. Symmetric (encrypt == decrypt).
    static void Xor(uint32_t seed, uint8_t* data, size_t len);

private:
    std::string mPath;
    FILE* mFile = nullptr;
    std::mutex mMutex;
    std::vector<LfmEntry> mEntries;
};

} // namespace gl
