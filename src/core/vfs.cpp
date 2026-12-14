// SPDX-License-Identifier: GPL-3.0-or-later
// core/vfs.cpp - see vfs.h
#include "core/vfs.h"

#include "core/log.h"
#include "core/strings.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>

namespace fs = std::filesystem;

namespace reborn {

Vfs& GetVfs() {
    static Vfs instance;
    return instance;
}

std::string Vfs::Normalize(const std::string& path) {
    std::string out;
    out.reserve(path.size());
    for (char c : path) {
        c = (c == '\\') ? '/' : (char)std::tolower((unsigned char)c);
        if (c == '/' && !out.empty() && out.back() == '/') continue;   // collapse "//"
        out.push_back(c);
    }
    while (StartsWith(out, "./")) out.erase(0, 2);
    while (!out.empty() && out[0] == '/') out.erase(0, 1);
    // ini values sometimes carry trailing blanks
    while (!out.empty() && (out.back() == ' ' || out.back() == '\t' || out.back() == '\r')) out.pop_back();
    return out;
}

size_t Vfs::IndexDirectory(const std::string& root, Layer& layer, bool skipArchives) {
    std::error_code ec;
    if (!fs::exists(root, ec)) return 0;
    size_t count = 0;
    for (auto it = fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) break;
        if (!it->is_regular_file(ec)) continue;
        std::string key = Normalize(fs::relative(it->path(), root, ec).generic_string());
        if (StartsWith(key, "reborn/")) continue;                  // never serve our own folder
        if (skipArchives && EndsWith(key, ".lfm")) continue;      // archives are mounted separately
        layer.files[key] = Source{it->path().string(), nullptr, 0};
        ++count;
    }
    return count;
}

bool Vfs::MountGame(const std::string& gameRoot) {
    mGameRoot = gameRoot;
    std::error_code ec;

    // locate the "Data" folder regardless of its spelling
    fs::path dataDir;
    for (auto& e : fs::directory_iterator(gameRoot, ec))
        if (e.is_directory(ec) && Normalize(e.path().filename().string()) == "data") dataDir = e.path();
    if (dataDir.empty()) {
        LogError("No 'Data' folder in '%s'. Gangland Reborn needs the original installation.", gameRoot.c_str());
        return false;
    }

    Layer archives{"archives", {}};
    for (auto& e : fs::directory_iterator(dataDir, ec)) {
        std::string file = Normalize(e.path().filename().string());
        if (!EndsWith(file, ".lfm")) continue;
        auto archive = std::make_unique<LfmArchive>();
        if (!archive->Open(e.path().string())) {
            LogError("Failed to read %s", e.path().string().c_str());
            continue;
        }
        // "models.lfm" serves "data/models/..."
        std::string mountPoint = "data/" + file.substr(0, file.size() - 4) + "/";
        const auto& entries = archive->Entries();
        for (size_t i = 0; i < entries.size(); ++i)
            archives.files[Normalize(mountPoint + entries[i].name)] = Source{"", archive.get(), i};
        LogInfo("Mounted %-22s %5zu files", file.c_str(), entries.size());
        mArchives.push_back(std::move(archive));
    }
    if (mArchives.empty()) {
        LogError("No .lfm archives in '%s'. Gangland Reborn needs the original game data.", dataDir.string().c_str());
        return false;
    }
    mLayers.push_back(std::move(archives));

    Layer loose{"game folder", {}};
    IndexDirectory(gameRoot, loose, true);
    mLayers.push_back(std::move(loose));

    LogInfo("VFS: %zu archived files, %zu loose files", mLayers[0].files.size(), mLayers[1].files.size());
    return true;
}

size_t Vfs::AddOverrideDirectory(const std::string& directory, const std::string& label) {
    Layer layer{label, {}};
    size_t count = IndexDirectory(directory, layer, false);
    mLayers.push_back(std::move(layer));
    LogInfo("VFS: override layer '%s' with %zu files", label.c_str(), count);
    return count;
}

void Vfs::SetRedirects(const std::vector<std::pair<std::string, std::string>>& redirects) {
    mRedirects.clear();
    for (const auto& [from, to] : redirects) mRedirects.push_back({Normalize(from), Normalize(to)});
}

const Vfs::Source* Vfs::Lookup(const std::string& key, const Layer** layerOut) const {
    for (const auto& [from, to] : mRedirects) {
        // a file ("data/user_interface/winlose/winlarge.png") or a folder ("data/sound/voice/")
        const bool folder = !from.empty() && from.back() == '/';
        if (folder ? StartsWith(key, from) : key == from) {
            const std::string moved = folder ? to + key.substr(from.size()) : to;
            if (const Source* source = LookupLayers(moved, layerOut)) return source;
        }
    }
    return LookupLayers(key, layerOut);
}

const Vfs::Source* Vfs::LookupLayers(const std::string& key, const Layer** layerOut) const {
    for (auto layer = mLayers.rbegin(); layer != mLayers.rend(); ++layer) {
        auto it = layer->files.find(key);
        if (it != layer->files.end()) {
            if (layerOut) *layerOut = &*layer;
            return &it->second;
        }
    }
    return nullptr;
}

void Vfs::AddBuiltInFile(const std::string& path, const std::string& text) { mBuiltIn[Normalize(path)] = text; }

bool Vfs::Exists(const std::string& path) const {
    const std::string key = Normalize(path);
    return Lookup(key) != nullptr || mBuiltIn.count(key) != 0;
}

bool Vfs::Read(const std::string& path, std::vector<uint8_t>& out) const {
    const std::string key = Normalize(path);
    const Source* src = Lookup(key);
    if (!src) {
        const auto builtIn = mBuiltIn.find(key);
        if (builtIn == mBuiltIn.end()) return false;
        out.assign(builtIn->second.begin(), builtIn->second.end());
        return true;
    }
    if (src->archive) return src->archive->Read(src->archive->Entries()[src->entryIndex], out);

    FILE* f = fopen(src->diskPath.c_str(), "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    out.resize(size > 0 ? (size_t)size : 0);
    bool ok = size <= 0 || fread(out.data(), 1, (size_t)size, f) == (size_t)size;
    fclose(f);
    return ok;
}

bool Vfs::ReadText(const std::string& path, std::string& out) const {
    std::vector<uint8_t> bytes;
    if (!Read(path, bytes)) return false;
    out.assign(bytes.begin(), bytes.end());
    return true;
}

std::vector<std::string> Vfs::List(const std::string& prefix) const {
    std::string p = Normalize(prefix);
    std::vector<std::string> result;
    for (const auto& layer : mLayers)
        for (const auto& kv : layer.files)
            if (StartsWith(kv.first, p)) result.push_back(kv.first);
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}

std::string Vfs::Resolve(const std::string& path) const {
    const std::string key = Normalize(path);
    for (const auto& [from, to] : mRedirects) {
        const bool folder = !from.empty() && from.back() == '/';
        if (folder ? StartsWith(key, from) : key == from) {
            const std::string moved = folder ? to + key.substr(from.size()) : to;
            if (LookupLayers(moved, nullptr)) return moved;
        }
    }
    return LookupLayers(key, nullptr) || mBuiltIn.count(key) ? key : std::string();
}

std::string Vfs::Origin(const std::string& path) const {
    const Layer* layer = nullptr;
    const Source* src = Lookup(Normalize(path), &layer);
    if (!src) return mBuiltIn.count(Normalize(path)) ? "Reborn" : "";
    if (src->archive) return fs::path(src->archive->Path()).filename().string();
    return layer->label;
}

}  // namespace reborn
