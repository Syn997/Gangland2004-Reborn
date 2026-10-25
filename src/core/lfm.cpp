#include "core/lfm.h"
#include "core/log.h"
#include <cstring>

namespace gl {

LfmArchive::~LfmArchive() {
    if (mFile) fclose(mFile);
}

void LfmArchive::Xor(uint32_t s, uint8_t* b, size_t len) {
    uint32_t mul = s * 0x10001u + 0x4D3B1949u;
    uint32_t st  = s * 0x1001u + 0x90F4CB27u;
    uint32_t add = (s << 8) ^ s ^ 0xE08ADA15u;
    size_t blocks = len / 4, i = 0;
    for (size_t k = 0; k < blocks; ++k, i += 4) {
        b[i + 0] ^= uint8_t(st >> 4);
        b[i + 1] ^= uint8_t(st >> 10);
        b[i + 2] ^= uint8_t(st >> 16);
        b[i + 3] ^= uint8_t(st >> 22);
        st = st * mul + add;
    }
    for (; i < len; ++i) b[i] ^= uint8_t(st);
}

static uint32_t BE32(const uint8_t* p) { return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3]; }

bool LfmArchive::Open(const std::string& path) {
    mPath = path;
    mFile = fopen(path.c_str(), "rb");
    if (!mFile) { LogError("cannot open archive %s", path.c_str()); return false; }
    uint8_t h[5];
    if (fread(h, 1, 5, mFile) != 5) return false;
    uint32_t dataStart = BE32(h);
    uint8_t flags = h[4];
    if (dataStart < 7) return false;
    // The directory spans [5, dataStart). When encrypted, the keystream covers dataStart-1 bytes
    // starting at offset 5, so read 4 extra bytes to keep the tail bytes' keystream aligned.
    std::vector<uint8_t> dir(dataStart - 1, 0);
    size_t got = fread(dir.data(), 1, dir.size(), mFile);
    if (got < dataStart - 5) return false;
    if (flags & 4) Xor(dataStart + 0xE6C2CFu, dir.data(), dir.size());
    dir.resize(dataStart - 5);

    size_t p = 0;
    auto need = [&](size_t n) { return p + n <= dir.size(); };
    if (!need(2)) return false;
    unsigned count = (dir[0] << 8) | dir[1];
    p = 2;
    uint32_t off = dataStart;
    mEntries.reserve(count);
    for (unsigned i = 0; i < count; ++i) {
        LfmEntry e;
        size_t start = p;
        while (p < dir.size() && dir[p]) ++p;
        if (!need(1)) return false;
        e.name.assign((const char*)&dir[start], p - start);
        ++p;
        if (!need(4)) return false;
        e.size = BE32(&dir[p]); p += 4;
        if (flags & 2) { if (!need(1)) return false; e.flags = dir[p++]; }
        e.offset = off;
        off += e.size;
        mEntries.push_back(std::move(e));
    }
    return true;
}

bool LfmArchive::Read(const LfmEntry& e, std::vector<uint8_t>& out) {
    out.resize(e.size);
    {
        std::lock_guard<std::mutex> lock(mMutex);
        if (fseek(mFile, (long)e.offset, SEEK_SET) != 0) return false;
        if (e.size && fread(out.data(), 1, e.size, mFile) != e.size) return false;
    }
    if (e.flags & 1) Xor(e.offset + 7u * e.size, out.data(), out.size());
    return true;
}

} // namespace gl
