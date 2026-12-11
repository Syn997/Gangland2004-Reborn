// SPDX-License-Identifier: GPL-3.0-or-later
// app/tools/texture_upscale.cpp - see texture_upscale.h
#include "app/tools/texture_upscale.h"

#include "core/log.h"
#include "core/vfs.h"
#include "formats/dds_image.h"
#include "render/assets/texture_pack.h"
#include "render/assets/texture_tools.h"

#include "stb_image.h"
#include "stb_image_write.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace reborn {

namespace {

constexpr int kScale = 4;
constexpr int kMaxSide = 2048;     // the pack's largest texture
constexpr int kSmallest = 16;      // smaller ones (gradients, single colours) are left as they are
constexpr size_t kChunk = 120;     // textures per run of the upscaler (keeps the temporary PNGs small)

/// Progress for the player: reborn.log and the console of UpscaleTextures.bat.
void Say(const char* format, ...) {
    char text[1024];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof text, format, args);
    va_end(args);
    LogInfo("%s", text);   // the log writes to the console too
}

void AttachToConsole() {
#ifdef _WIN32
    // the game is a windowed program: write into the console of the .bat that started it
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        std::freopen("CONOUT$", "w", stdout);
        std::freopen("CONOUT$", "w", stderr);
    }
#endif
}

bool ReadFile(const fs::path& path, std::vector<uint8_t>& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return true;
}

bool WriteFile(const fs::path& path, const std::vector<uint8_t>& data) {
    std::error_code error;
    fs::create_directories(path.parent_path(), error);
    std::ofstream out(path, std::ios::binary);
    out.write((const char*)data.data(), (std::streamsize)data.size());
    return (bool)out;
}

void AppendBytes(void* context, void* data, int size) {
    auto* out = (std::vector<uint8_t>*)context;
    out->insert(out->end(), (uint8_t*)data, (uint8_t*)data + size);
}

/// The picture continued `pad` pixels on every side as if it tiled.
Rgba Wrapped(const Rgba& image, int pad) {
    Rgba out;
    out.width = image.width + 2 * pad;
    out.height = image.height + 2 * pad;
    out.pixels.resize((size_t)out.width * out.height * 4);
    for (int y = 0; y < out.height; ++y)
        for (int x = 0; x < out.width; ++x) {
            const int sx = ((x - pad) % image.width + image.width) % image.width;
            const int sy = ((y - pad) % image.height + image.height) % image.height;
            std::copy_n(&image.pixels[((size_t)sy * image.width + sx) * 4], 4, &out.pixels[((size_t)y * out.width + x) * 4]);
        }
    return out;
}

/// The alpha of `image` scaled up `scale` times (bilinear, wrapping like the texture).
std::vector<uint8_t> ScaledAlpha(const Rgba& image, int scale) {
    const int w = image.width * scale, h = image.height * scale;
    std::vector<uint8_t> alpha((size_t)w * h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const float fx = (x + 0.5f) / scale - 0.5f, fy = (y + 0.5f) / scale - 0.5f;
            const int x0 = (int)std::floor(fx), y0 = (int)std::floor(fy);
            const float tx = fx - x0, ty = fy - y0;
            auto a = [&](int px, int py) {
                px = (px % image.width + image.width) % image.width;
                py = (py % image.height + image.height) % image.height;
                return (float)image.pixels[((size_t)py * image.width + px) * 4 + 3];
            };
            const float top = a(x0, y0) * (1 - tx) + a(x0 + 1, y0) * tx;
            const float bottom = a(x0, y0 + 1) * (1 - tx) + a(x0 + 1, y0 + 1) * tx;
            alpha[(size_t)y * w + x] = (uint8_t)std::lround(top * (1 - ty) + bottom * ty);
        }
    return alpha;
}

struct Job {
    std::string path;        // the game's path (normalized, after the language's moves)
    size_t sourceSize = 0;   // the game's file, for the pack's index
    Rgba image;              // level 0
    int pad = 0;
    bool alpha = false;
    std::string name;        // the temporary PNG's name
};

#ifdef _WIN32
std::string Quote(const std::string& s) { return "\"" + s + "\""; }
#else
std::string Quote(const std::string& s) {
    std::string out = "'";
    for (char c : s) out += c == '\'' ? std::string("'\\''") : std::string(1, c);
    return out + "'";
}
#endif

}  // namespace

int UpscaleTextures(const AppOptions& options) {
    AttachToConsole();
    Say("Gangland Reborn - HD textures");
    const fs::path root = fs::u8path(options.rebornRoot);
    fs::path upscaler = options.upscaler.empty() ? root / "tools" / "realesrgan" /
#ifdef _WIN32
                                                       "realesrgan-ncnn-vulkan.exe"
#else
                                                       "realesrgan-ncnn-vulkan"
#endif
                                                 : fs::u8path(options.upscaler);
    if (!fs::exists(upscaler)) {
        Say("Real-ESRGAN not found: %s", upscaler.u8string().c_str());
        Say("Start UpscaleTextures.bat (it downloads it), or pass --upscaler <path to realesrgan-ncnn-vulkan>.");
        return 1;
    }
    const fs::path models = upscaler.parent_path() / "models";

    // every texture of the game's archives (a mod's own textures are left to the mod)
    std::vector<std::string> paths;
    for (const std::string& path : GetVfs().List("")) {
        if (path.size() < 5 || path.compare(path.size() - 4, 4, ".dds") != 0) continue;
        const std::string origin = GetVfs().Origin(path);
        if (origin.size() >= 4 && origin.compare(origin.size() - 4, 4, ".lfm") == 0) paths.push_back(path);
    }
    const fs::path packFolder = fs::u8path(TexturePackFolder(options.rebornRoot));
    const fs::path indexPath = packFolder / "index.txt";
    std::set<std::string> done;
    {
        TexturePack existing;
        std::ifstream in(indexPath);
        std::string line;
        while (std::getline(in, line))
            if (line.find('\t') != std::string::npos) done.insert(line.substr(0, line.find('\t')));
    }
    if (options.upscaleLimit > 0 && (int)paths.size() > options.upscaleLimit) paths.resize(options.upscaleLimit);
    Say("%zu textures in the game, %zu already made, model %s", paths.size(), done.size(), options.upscaleModel.c_str());

    std::error_code error;
    fs::create_directories(packFolder, error);
    const fs::path work = root / "textures" / "work";
    std::ofstream index(indexPath, std::ios::app);
    if (!index) {
        Say("Cannot write %s", indexPath.u8string().c_str());
        return 2;
    }
    std::mutex indexLock;
    size_t made = 0, kept = 0, failed = 0, position = 0;

    std::vector<std::string> todo;
    for (const std::string& path : paths)
        if (!done.count(path)) todo.push_back(path);

    for (size_t start = 0; start < todo.size(); start += kChunk) {
        const size_t end = std::min(todo.size(), start + kChunk);
        fs::remove_all(work, error);
        fs::create_directories(work / "in", error);
        fs::create_directories(work / "out", error);

        // the chunk's pictures as PNGs, wrapped around
        std::vector<Job> jobs;
        for (size_t i = start; i < end; ++i) {
            Job job;
            job.path = todo[i];
            std::vector<uint8_t> bytes;
            DdsImage dds;
            if (!GetVfs().Read(job.path, bytes) || !dds.Parse(bytes.data(), bytes.size()) || !DecodeLevel(dds, 0, job.image)) {
                ++failed;
                continue;
            }
            job.sourceSize = bytes.size();
            const int side = std::max(job.image.width, job.image.height);
            if (side < kSmallest || side * kScale > kMaxSide * 2 || std::min(job.image.width, job.image.height) < 4) {
                ++kept;   // too small to gain, or already large: the original stays
                continue;
            }
            for (size_t p = 3; p < job.image.pixels.size(); p += 4) job.alpha |= job.image.pixels[p] < 250;
            job.pad = std::clamp(side / 8, 4, 32);
            Rgba padded = Wrapped(job.image, job.pad);
            std::vector<uint8_t> rgb((size_t)padded.width * padded.height * 3);
            for (size_t p = 0, n = (size_t)padded.width * padded.height; p < n; ++p)
                std::copy_n(&padded.pixels[p * 4], 3, &rgb[p * 3]);
            char name[32];
            std::snprintf(name, sizeof name, "%05zu.png", i);
            job.name = name;
            std::vector<uint8_t> png;
            stbi_write_png_to_func(AppendBytes, &png, padded.width, padded.height, 3, rgb.data(), padded.width * 3);
            WriteFile(work / "in" / name, png);
            jobs.push_back(std::move(job));
        }
        position = end;
        if (jobs.empty()) continue;

        Say("[%zu / %zu] upscaling %zu textures ...", position, todo.size(), jobs.size());
        std::string command = Quote(upscaler.u8string()) + " -i " + Quote((work / "in").u8string()) + " -o " +
                              Quote((work / "out").u8string()) + " -n " + options.upscaleModel + " -s 4 -f png";
        if (fs::exists(models)) command += " -m " + Quote(models.u8string());
#ifdef _WIN32
        command = "\"" + command + "\"";   // cmd /c strips one pair of quotes around the whole line
#else
        command += " >/dev/null 2>&1";
#endif
        const int status = std::system(command.c_str());
        if (status != 0) Say("Real-ESRGAN returned %d (textures it did not make keep the original)", status);

        // back: cut, alpha, at most 2048, mips, DXT
        std::atomic<size_t> next{0};
        auto worker = [&] {
            for (size_t j; (j = next++) < jobs.size();) {
                const Job& job = jobs[j];
                std::vector<uint8_t> png;
                int w = 0, h = 0, channels = 0;
                uint8_t* pixels = nullptr;
                if (ReadFile(work / "out" / job.name, png))
                    pixels = stbi_load_from_memory(png.data(), (int)png.size(), &w, &h, &channels, 4);
                const int wantW = (job.image.width + 2 * job.pad) * kScale, wantH = (job.image.height + 2 * job.pad) * kScale;
                if (!pixels || w != wantW || h != wantH) {
                    if (pixels) stbi_image_free(pixels);
                    std::lock_guard<std::mutex> lock(indexLock);
                    ++failed;
                    continue;
                }
                Rgba big;
                big.width = job.image.width * kScale;
                big.height = job.image.height * kScale;
                big.pixels.resize((size_t)big.width * big.height * 4);
                const int cut = job.pad * kScale;
                for (int y = 0; y < big.height; ++y)
                    std::copy_n(&pixels[((size_t)(y + cut) * w + cut) * 4], (size_t)big.width * 4,
                                &big.pixels[(size_t)y * big.width * 4]);
                stbi_image_free(pixels);
                const std::vector<uint8_t> alpha = job.alpha ? ScaledAlpha(job.image, kScale) : std::vector<uint8_t>();
                for (size_t p = 0, n = (size_t)big.width * big.height; p < n; ++p)
                    big.pixels[p * 4 + 3] = job.alpha ? alpha[p] : 255;
                while (std::max(big.width, big.height) > kMaxSide) big = Half(big);
                const std::vector<uint8_t> dds =
                    MakeDdsWithMips(big, job.alpha ? DdsImage::Format::DXT5 : DdsImage::Format::DXT1);
                const bool written = WriteFile(packFolder / fs::u8path(job.path), dds);
                std::lock_guard<std::mutex> lock(indexLock);
                if (!written) {
                    ++failed;
                    continue;
                }
                index << job.path << '\t' << job.sourceSize << '\n';
                ++made;
            }
        };
        std::vector<std::thread> threads;
        const unsigned count = std::max(1u, std::min(8u, std::thread::hardware_concurrency()));
        for (unsigned t = 0; t < count; ++t) threads.emplace_back(worker);
        for (auto& t : threads) t.join();
        index.flush();
        Say("[%zu / %zu] %zu made, %zu kept as they are, %zu failed", position, todo.size(), made, kept, failed);
    }
    fs::remove_all(work, error);
    Say("Done: %zu HD textures made (%zu in the pack), %zu kept as they are, %zu failed.", made, made + done.size(), kept,
        failed);
    Say("Start the game: Settings - Graphics - HD textures.");
    return made + done.size() > 0 ? 0 : 1;
}

}  // namespace reborn
