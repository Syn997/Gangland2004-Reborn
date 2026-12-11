// SPDX-License-Identifier: GPL-3.0-or-later
// core/original_text.cpp - see original_text.h
#include "core/original_text.h"

#include "core/localization.h"
#include "core/log.h"
#include "core/vfs.h"

#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>

namespace reborn {

namespace {

/// gangland.exe as loaded: the file and its sections (virtual address -> file offset).
struct Executable {
    struct Section {
        uint32_t address = 0, size = 0, offset = 0;
    };
    std::vector<uint8_t> bytes;
    std::vector<Section> sections;
    uint32_t imageBase = 0;

    uint32_t U32(size_t at) const {
        uint32_t v = 0;
        if (at + 4 <= bytes.size()) std::memcpy(&v, &bytes[at], 4);
        return v;
    }
    uint16_t U16(size_t at) const {
        uint16_t v = 0;
        if (at + 2 <= bytes.size()) std::memcpy(&v, &bytes[at], 2);
        return v;
    }
    bool Parse() {
        if (bytes.size() < 0x40 || bytes[0] != 'M' || bytes[1] != 'Z') return false;
        const uint32_t pe = U32(0x3c);
        if (U32(pe) != 0x00004550) return false;   // "PE\0\0"
        const uint16_t count = U16(pe + 6), optional = U16(pe + 20);
        imageBase = U32(pe + 24 + 28);
        const size_t table = pe + 24 + optional;
        for (uint16_t i = 0; i < count; ++i) {
            const size_t s = table + 40u * i;
            Section sec;
            const uint32_t virtualSize = U32(s + 8), rawSize = U32(s + 16);
            sec.address = imageBase + U32(s + 12);
            sec.size = virtualSize > rawSize ? rawSize : virtualSize;
            if (sec.size == 0) sec.size = rawSize;
            sec.offset = U32(s + 20);
            sections.push_back(sec);
        }
        return !sections.empty();
    }
    bool IntsAt(uint32_t address, int count, std::vector<int32_t>& out) const {
        for (const Section& s : sections) {
            if (address < s.address || address + 4u * (uint32_t)count > s.address + s.size) continue;
            const size_t at = s.offset + (address - s.address);
            out.resize((size_t)count);
            for (int i = 0; i < count; ++i) out[(size_t)i] = (int32_t)U32(at + 4u * (size_t)i);
            return true;
        }
        return false;
    }
    std::string TextAt(uint32_t address) const {
        for (const Section& s : sections) {
            if (address < s.address || address >= s.address + s.size) continue;
            size_t at = s.offset + (address - s.address);
            std::string out;
            while (at < bytes.size() && bytes[at] != 0 && out.size() < 4096) out.push_back((char)bytes[at++]);
            return out;
        }
        return {};
    }
};

const Executable& Exe() {
    static Executable exe;
    static std::once_flag once;
    std::call_once(once, [] {
        const std::string root = GetVfs().GameRoot();
        for (const char* name : {"gangland.exe", "Gangland.exe", "GangLand.exe", "GANGLAND.EXE"}) {
            std::ifstream in(root + "/" + name, std::ios::binary);
            if (!in) continue;
            exe.bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            if (exe.Parse()) return;
            exe = Executable();
        }
        LogWarn("original texts: gangland.exe not found in %s - the game's own messages stay empty", root.c_str());
    });
    return exe;
}

}  // namespace

std::string OriginalTextRaw(uint32_t address) { return Exe().TextAt(address); }

std::vector<int32_t> OriginalInts(uint32_t address, int count) {
    std::vector<int32_t> out;
    if (count > 0 && !Exe().IntsAt(address, count, out)) out.clear();
    return out;
}

std::string OriginalText(uint32_t address) {
    const std::string english = OriginalTextRaw(address);
    return english.empty() ? english : Tr(english);
}

std::string OriginalFormat(uint32_t address, const std::vector<std::string>& args) {
    const std::string text = OriginalText(address);
    std::string out;
    size_t next = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%' && i + 1 < text.size()) {
            const char c = text[i + 1];
            if (c == '%') {
                out.push_back('%');
                ++i;
                continue;
            }
            if (c == 'd' || c == 's' || c == 'i') {
                if (next < args.size()) out += args[next++];
                ++i;
                continue;
            }
        }
        out.push_back(text[i]);
    }
    return out;
}

}  // namespace reborn
