// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  formats/binary_reader.h - Bounds-checked little-endian reader shared by the format decoders
// =====================================================================================================
//  Reading past the end never crashes: it sets ok = false and returns zeros, so a decoder can read a
//  whole record and check `ok` once afterwards.
//
//      BinaryReader r(data, size);
//      uint32_t count = r.U32();
//      std::string name = r.CString();
//      if (!r.ok) return false;
// =====================================================================================================
#pragma once

#include <cstdint>
#include <cstring>
#include <string>

namespace reborn {

struct BinaryReader {
    const uint8_t* p;
    const uint8_t* end;
    bool ok = true;

    BinaryReader(const uint8_t* data, size_t size) : p(data), end(data + size) {}

    size_t Remaining() const { return (size_t)(end - p); }
    bool Need(size_t n) { if (Remaining() < n) ok = false; return ok; }

    template <typename T>
    T Read() {
        T v{};
        if (!Need(sizeof(T))) return v;
        std::memcpy(&v, p, sizeof(T));
        p += sizeof(T);
        return v;
    }
    uint8_t U8() { return Read<uint8_t>(); }
    uint16_t U16() { return Read<uint16_t>(); }
    int16_t I16() { return Read<int16_t>(); }
    uint32_t U32() { return Read<uint32_t>(); }
    int32_t I32() { return Read<int32_t>(); }
    float F32() { return Read<float>(); }

    /// Zero-terminated string.
    std::string CString() {
        const uint8_t* start = p;
        while (p < end && *p) ++p;
        if (p >= end) { ok = false; return {}; }
        std::string s((const char*)start, (size_t)(p - start));
        ++p;
        return s;
    }

    /// u32 length followed by that many bytes.
    std::string LengthPrefixed() {
        int32_t n = I32();
        if (n < 0 || !Need((size_t)n)) { ok = false; return {}; }
        std::string s((const char*)p, (size_t)n);
        p += n;
        return s;
    }
};

}  // namespace reborn
