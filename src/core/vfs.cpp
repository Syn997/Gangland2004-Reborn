#include "core/vfs.h"
#include "core/log.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>

namespace fs = std::filesystem;

namespace gl {

Vfs& GetVfs() { static Vfs v; return v; }

std::string Vfs::Normalize(const std::string& in) {
    std::string s;
    s.reserve(in.size());
    for (char c : in) {
        if (c == '\\') c = '/';
        s.push_back((char)std::tolower((unsigned char)c));
    }
    // collapse "//" and strip "./" and leading "/"
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '/' && !out.empty() && out.back() == '/') continue;
        out.push_back(s[i]);
    }
    while (out.rfind("./", 0) == 0) out.erase(0, 2);
    while (!out.empty() && out[0] == '/') out.erase(0, 1);
    // trim spaces (ini values sometimes carry trailing blanks)
    while (!out.empty() && (out.back() == ' ' || out.back() == '\t' || out.back() == '\r')) out.pop_back();
    return out;
}

static void IndexTree(const fs::path& root, std::unordered_map<std::string, std::string>& out, bool skipLfm) {
    std::error_code ec;
    if (!fs::exists(root, ec)) return;
    for (auto it = fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) break;
        if (!it->is_regular_file(ec)) continue;
        fs::path rel = fs::relative(it->path(), root, ec);
        std::string key = Vfs::Normalize(rel.generic_string());
        if (key.rfind("reborn/", 0) == 0) continue; // never index ourselves
        if (skipLfm && key.size() > 4 && key.compare(key.size() - 4, 4, ".lfm") == 0) continue;
        out[key] = it->path().string();
    }
}

bool Vfs::Mount(const std::string& gameRoot, const std::string& modsRoot) {
    mGameRoot = gameRoot;
    mModsRoot = modsRoot;
    std::error_code ec;
    fs::path data;
    for (auto& e : fs::directory_iterator(gameRoot, ec)) {
        std::string n = Normalize(e.path().filename().string());
        if (n == "data" && e.is_directory()) data = e.path();
    }
    if (data.empty()) {
        LogError("No 'Data' folder found in '%s'. Reborn needs the original Gangland installation.", gameRoot.c_str());
        return false;
    }
    int archives = 0;
    for (auto& e : fs::directory_iterator(data, ec)) {
        std::string fname = Normalize(e.path().filename().string());
        if (fname.size() < 5 || fname.compare(fname.size() - 4, 4, ".lfm") != 0) continue;
        auto arch = std::make_unique<LfmArchive>();
        if (!arch->Open(e.path().string())) { LogError("Failed to read %s", e.path().string().c_str()); continue; }
        std::string mount = "data/" + fname.substr(0, fname.size() - 4) + "/";
        const auto& ents = arch->Entries();
        for (size_t i = 0; i < ents.size(); ++i)
            mArchiveFiles[Normalize(mount + ents[i].name)] = ArchRef{arch.get(), i};
        LogInfo("Mounted %-22s %5zu files", fname.c_str(), ents.size());
        mArchives.push_back(std::move(arch));
        ++archives;
    }
    if (archives == 0) {
        LogError("No .lfm archives in '%s'. Reborn needs the original Gangland data files.", data.string().c_str());
        return false;
    }
    IndexTree(gameRoot, mLooseFiles, true);
    if (!modsRoot.empty()) IndexTree(modsRoot, mModFiles, false);
    LogInfo("VFS: %zu archived files, %zu loose files, %zu mod files", mArchiveFiles.size(), mLooseFiles.size(), mModFiles.size());
    return true;
}

static bool ReadDisk(const std::string& real, std::vector<uint8_t>& out) {
    FILE* f = fopen(real.c_str(), "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    out.resize(n > 0 ? (size_t)n : 0);
    bool ok = n <= 0 || fread(out.data(), 1, (size_t)n, f) == (size_t)n;
    fclose(f);
    return ok;
}

bool Vfs::Exists(const std::string& path) const {
    std::string k = Normalize(path);
    return mModFiles.count(k) || mLooseFiles.count(k) || mArchiveFiles.count(k);
}

bool Vfs::Read(const std::string& path, std::vector<uint8_t>& out) const {
    std::string k = Normalize(path);
    if (auto it = mModFiles.find(k); it != mModFiles.end()) return ReadDisk(it->second, out);
    if (auto it = mLooseFiles.find(k); it != mLooseFiles.end()) return ReadDisk(it->second, out);
    if (auto it = mArchiveFiles.find(k); it != mArchiveFiles.end())
        return it->second.arch->Read(it->second.arch->Entries()[it->second.index], out);
    return false;
}

bool Vfs::ReadText(const std::string& path, std::string& out) const {
    std::vector<uint8_t> b;
    if (!Read(path, b)) return false;
    out.assign(b.begin(), b.end());
    return true;
}

std::vector<std::string> Vfs::List(const std::string& prefix) const {
    std::string p = Normalize(prefix);
    std::vector<std::string> r;
    for (auto* m : {&mModFiles, &mLooseFiles})
        for (auto& kv : *m) if (kv.first.rfind(p, 0) == 0) r.push_back(kv.first);
    for (auto& kv : mArchiveFiles) if (kv.first.rfind(p, 0) == 0) r.push_back(kv.first);
    std::sort(r.begin(), r.end());
    r.erase(std::unique(r.begin(), r.end()), r.end());
    return r;
}

} // namespace gl
