// SPDX-License-Identifier: GPL-3.0-or-later
// app/tools/character_export.cpp - see character_export.h
#include "app/tools/character_export.h"

#include "core/log.h"
#include "core/strings.h"
#include "core/vfs.h"
#include "formats/dds_image.h"
#include "game/characters/character_library.h"
#include "game/characters/character_skin.h"
#include "render/assets/texture_tools.h"

#include "stb_image_write.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace reborn {

namespace {

// ------------------------------------------------------------------------------------------- small maths

struct Rigid3 {   // rotation (row-major) and translation
    float r[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    float t[3] = {0, 0, 0};
};

Rigid3 FromPose(const SkinPose& pose) {
    float m[12];
    SkinPoseMatrix(pose, m);
    Rigid3 x;
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) x.r[i * 3 + j] = m[i * 4 + j];
        x.t[i] = m[i * 4 + 3];
    }
    return x;
}

void Rotate(const float* r, const float* v, float* o) {
    o[0] = r[0] * v[0] + r[1] * v[1] + r[2] * v[2];
    o[1] = r[3] * v[0] + r[4] * v[1] + r[5] * v[2];
    o[2] = r[6] * v[0] + r[7] * v[1] + r[8] * v[2];
}

/// The local transform of a joint: parent^-1 x joint (both rigid).
Rigid3 Relative(const Rigid3& parent, const Rigid3& joint) {
    Rigid3 local;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) {
            float v = 0;
            for (int k = 0; k < 3; ++k) v += parent.r[k * 3 + i] * joint.r[k * 3 + j];   // R_p^T R_j
            local.r[i * 3 + j] = v;
        }
    const float d[3] = {joint.t[0] - parent.t[0], joint.t[1] - parent.t[1], joint.t[2] - parent.t[2]};
    for (int i = 0; i < 3; ++i) local.t[i] = parent.r[0 * 3 + i] * d[0] + parent.r[1 * 3 + i] * d[1] + parent.r[2 * 3 + i] * d[2];
    return local;
}

void Quaternion(const float* m, float* q) {   // row-major rotation to x, y, z, w
    const float trace = m[0] + m[4] + m[8];
    if (trace > 0) {
        const float s = std::sqrt(trace + 1.f) * 2;
        q[3] = 0.25f * s, q[0] = (m[7] - m[5]) / s, q[1] = (m[2] - m[6]) / s, q[2] = (m[3] - m[1]) / s;
    } else if (m[0] > m[4] && m[0] > m[8]) {
        const float s = std::sqrt(1.f + m[0] - m[4] - m[8]) * 2;
        q[3] = (m[7] - m[5]) / s, q[0] = 0.25f * s, q[1] = (m[1] + m[3]) / s, q[2] = (m[2] + m[6]) / s;
    } else if (m[4] > m[8]) {
        const float s = std::sqrt(1.f + m[4] - m[0] - m[8]) * 2;
        q[3] = (m[2] - m[6]) / s, q[0] = (m[1] + m[3]) / s, q[1] = 0.25f * s, q[2] = (m[5] + m[7]) / s;
    } else {
        const float s = std::sqrt(1.f + m[8] - m[0] - m[4]) * 2;
        q[3] = (m[3] - m[1]) / s, q[0] = (m[2] + m[6]) / s, q[1] = (m[5] + m[7]) / s, q[2] = 0.25f * s;
    }
    const float l = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    for (int k = 0; k < 4; ++k) q[k] /= l;
}

/// x, y, z, w to a row-major rotation.
void FromQuaternion(const float* q, float* m) {
    SkinPose pose;
    std::memcpy(pose.rotation, q, sizeof(pose.rotation));
    float full[12];
    SkinPoseMatrix(pose, full);
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) m[i * 3 + j] = full[i * 4 + j];
}

/// parent x local (both rigid).
Rigid3 Compose(const Rigid3& parent, const Rigid3& local) {
    Rigid3 out;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) {
            float v = 0;
            for (int k = 0; k < 3; ++k) v += parent.r[i * 3 + k] * local.r[k * 3 + j];
            out.r[i * 3 + j] = v;
        }
    Rotate(parent.r, local.t, out.t);
    for (int i = 0; i < 3; ++i) out.t[i] += parent.t[i];
    return out;
}

// ------------------------------------------------------------------------------------------- glTF writer

/// JSON text and one binary buffer; accessors each get a buffer view of their own (4-byte aligned).
class Gltf {
public:
    int View(const void* data, size_t size, int target = 0) {
        while (mBin.size() % 4) mBin.push_back(0);
        const size_t offset = mBin.size();
        mBin.insert(mBin.end(), (const uint8_t*)data, (const uint8_t*)data + size);
        char text[160];
        std::snprintf(text, sizeof(text), "{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":%zu%s}", offset, size,
                      target == 34962 ? ",\"target\":34962" : target == 34963 ? ",\"target\":34963" : "");
        mViews.push_back(text);
        return (int)mViews.size() - 1;
    }
    /// componentType 5121 ubyte, 5123 ushort, 5125 uint, 5126 float; type "SCALAR", "VEC3" ...
    int Accessor(const void* data, size_t count, int componentType, const char* type, size_t componentBytes, int target = 0,
                 const std::vector<float>* minMax = nullptr) {
        size_t components = 1;
        if (!std::strcmp(type, "VEC2")) components = 2;
        if (!std::strcmp(type, "VEC3")) components = 3;
        if (!std::strcmp(type, "VEC4")) components = 4;
        if (!std::strcmp(type, "MAT4")) components = 16;
        const int view = View(data, count * components * componentBytes, target);
        std::string text = "{\"bufferView\":" + std::to_string(view) + ",\"componentType\":" + std::to_string(componentType) +
                           ",\"count\":" + std::to_string(count) + ",\"type\":\"" + type + "\"";
        if (minMax) {   // first half min, second half max
            const size_t n = minMax->size() / 2;
            text += ",\"min\":[";
            for (size_t k = 0; k < n; ++k) text += (k ? "," : "") + Number((*minMax)[k]);
            text += "],\"max\":[";
            for (size_t k = 0; k < n; ++k) text += (k ? "," : "") + Number((*minMax)[n + k]);
            text += "]";
        }
        mAccessors.push_back(text + "}");
        return (int)mAccessors.size() - 1;
    }
    int Floats(const std::vector<float>& v, const char* type, bool withMinMax = false, int target = 0) {
        size_t components = !std::strcmp(type, "SCALAR") ? 1 : !std::strcmp(type, "VEC2") ? 2 : !std::strcmp(type, "VEC3") ? 3 : 4;
        if (!std::strcmp(type, "MAT4")) components = 16;
        std::vector<float> minMax;
        if (withMinMax) {
            minMax.assign(components * 2, 0.f);
            for (size_t c = 0; c < components; ++c) minMax[c] = 1e30f, minMax[components + c] = -1e30f;
            for (size_t i = 0; i < v.size(); ++i) {
                const size_t c = i % components;
                minMax[c] = std::min(minMax[c], v[i]);
                minMax[components + c] = std::max(minMax[components + c], v[i]);
            }
        }
        return Accessor(v.data(), v.size() / components, 5126, type, 4, target, withMinMax ? &minMax : nullptr);
    }

    static std::string Number(float v) {
        char text[32];
        std::snprintf(text, sizeof(text), "%.9g", (double)v);
        return text;
    }
    static std::string Quote(const std::string& s) {
        std::string out = "\"";
        for (char c : s) {
            if (c == '"' || c == '\\') out += '\\';
            if ((unsigned char)c < 0x20) continue;
            out += c;
        }
        return out + "\"";
    }

    std::vector<std::string> nodes, meshes, materials, textures, images, skins, animations;
    std::string asset;

    bool Write(const fs::path& path) const {
        auto list = [](const char* name, const std::vector<std::string>& items) {
            if (items.empty()) return std::string();
            std::string text = std::string(",\"") + name + "\":[";
            for (size_t i = 0; i < items.size(); ++i) text += (i ? "," : "") + items[i];
            return text + "]";
        };
        std::string json = "{\"asset\":" + asset + ",\"scene\":0,\"scenes\":[{\"nodes\":[0]}]";
        json += list("nodes", nodes) + list("meshes", meshes) + list("materials", materials) + list("textures", textures);
        json += list("images", images) + list("skins", skins) + list("animations", animations);
        json += list("accessors", mAccessors) + list("bufferViews", mViews);
        if (!textures.empty()) json += ",\"samplers\":[{\"magFilter\":9729,\"minFilter\":9987,\"wrapS\":10497,\"wrapT\":10497}]";
        json += ",\"buffers\":[{\"byteLength\":" + std::to_string(mBin.size()) + "}]}";
        while (json.size() % 4) json += ' ';
        std::vector<uint8_t> bin = mBin;
        while (bin.size() % 4) bin.push_back(0);

        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        if (!file) return false;
        auto u32 = [&](uint32_t v) { file.write((const char*)&v, 4); };
        u32(0x46546C67);   // "glTF"
        u32(2);
        u32((uint32_t)(12 + 8 + json.size() + 8 + bin.size()));
        u32((uint32_t)json.size());
        u32(0x4E4F534A);   // "JSON"
        file.write(json.data(), (std::streamsize)json.size());
        u32((uint32_t)bin.size());
        u32(0x004E4942);   // "BIN\0"
        file.write((const char*)bin.data(), (std::streamsize)bin.size());
        return (bool)file;
    }

private:
    std::vector<uint8_t> mBin;
    std::vector<std::string> mViews, mAccessors;
};

void AppendBytes(void* context, void* data, int size) {
    auto* out = (std::vector<uint8_t>*)context;
    out->insert(out->end(), (uint8_t*)data, (uint8_t*)data + size);
}

std::vector<uint8_t> Png(const Rgba& image) {
    std::vector<uint8_t> png;
    stbi_write_png_to_func(AppendBytes, &png, image.width, image.height, 4, image.pixels.data(), image.width * 4);
    return png;
}

bool WriteBytes(const fs::path& path, const std::vector<uint8_t>& bytes) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    return file && file.write((const char*)bytes.data(), (std::streamsize)bytes.size());
}

// ------------------------------------------------------------------------------------------- the mesh

/// The texture of clothing variant 0, as CharacterType::SkinTexturePath finds it ("<name>_.tga" -> "<name>_00_.dds").
std::string TexturePath(const std::string& texture) {
    if (texture.empty()) return texture;
    const size_t dot = texture.find_last_of('.');
    const std::string stem = dot == std::string::npos ? texture : texture.substr(0, dot);
    std::vector<std::string> candidates;
    if (!stem.empty() && stem.back() == '_') candidates.push_back(stem.substr(0, stem.size() - 1) + "_00_.dds");
    candidates.push_back(stem + ".dds");
    candidates.push_back(texture);
    for (const std::string& c : candidates)
        if (GetVfs().Exists(c)) return c;
    return {};
}

struct ExportMesh {
    std::vector<float> positions, normals, uvs;   // per vertex
    std::vector<uint32_t> position;               // per vertex: its stored position
    struct Part {
        int material;
        std::vector<uint32_t> indices;
    };
    std::vector<Part> parts;
};

/// The model's visible triangles (not the sockets, not untextured helpers), in the skin's rest pose.
ExportMesh BuildMesh(const CharacterSkinSource& source, const std::vector<float>& rest, const std::vector<bool>& hidden) {
    ExportMesh mesh;
    const MmoLayer& layer = source.model.layers[0];
    // smooth normals over everything that shares a stored position, as the game's
    std::vector<float> normalOf(source.Positions() * 3, 0.f);
    for (const MmoFace& f : layer.faces) {
        if (f.material >= hidden.size() || hidden[f.material]) continue;
        const float* p[3];
        for (int k = 0; k < 3; ++k) p[k] = &rest[source.positionOfVertex[f.index[k]] * 3];
        const float e1[3] = {p[1][0] - p[0][0], p[1][1] - p[0][1], p[1][2] - p[0][2]};
        const float e2[3] = {p[2][0] - p[0][0], p[2][1] - p[0][1], p[2][2] - p[0][2]};
        const float n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
        for (int k = 0; k < 3; ++k)
            for (int c = 0; c < 3; ++c) normalOf[source.positionOfVertex[f.index[k]] * 3 + c] += n[c];
    }
    std::vector<int> newIndex(layer.vertices.size(), -1);
    for (const MmoFace& f : layer.faces) {
        if (f.material >= hidden.size() || hidden[f.material]) continue;
        auto part = std::find_if(mesh.parts.begin(), mesh.parts.end(), [&](const ExportMesh::Part& p) { return p.material == (int)f.material; });
        if (part == mesh.parts.end()) {
            mesh.parts.push_back({(int)f.material, {}});
            part = mesh.parts.end() - 1;
        }
        for (uint16_t v : f.index) {
            if (newIndex[v] < 0) {
                newIndex[v] = (int)mesh.position.size();
                const uint32_t p = source.positionOfVertex[v];
                mesh.position.push_back(p);
                mesh.positions.insert(mesh.positions.end(), &rest[p * 3], &rest[p * 3] + 3);
                float n[3] = {normalOf[p * 3], normalOf[p * 3 + 1], normalOf[p * 3 + 2]};
                const float l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                for (float& c : n) c = l > 1e-12f ? c / l : 0.f;
                if (l <= 1e-12f) n[1] = 1;
                mesh.normals.insert(mesh.normals.end(), n, n + 3);
                mesh.uvs.insert(mesh.uvs.end(), layer.vertices[v].uv, layer.vertices[v].uv + 2);
            }
            part->indices.push_back((uint32_t)newIndex[v]);
        }
    }
    return mesh;
}

// ------------------------------------------------------------------------------------------- pictures

/// The rest pose drawn without a window: orthographic, depth-buffered, textured, softly shaded, on a transparent
/// background; 2 x 2 supersampled. `side`: seen from +X (the figure's right), else from the front (-Z).
Rgba Draw(const ExportMesh& mesh, const std::vector<const Rgba*>& textures, bool side, int size) {
    const int big = size * 2;
    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
    for (size_t i = 0; i < mesh.positions.size(); ++i) lo[i % 3] = std::min(lo[i % 3], mesh.positions[i]), hi[i % 3] = std::max(hi[i % 3], mesh.positions[i]);
    // screen x = -x (front) or -z (side, the face looks to the right), up = y; depth: nearer is smaller
    auto screen = [&](const float* p, float& x, float& y, float& depth) {
        const float across = side ? -p[2] : -p[0];
        depth = side ? -p[0] : p[2];
        const float centre = side ? -(lo[2] + hi[2]) * 0.5f : -(lo[0] + hi[0]) * 0.5f;
        const float scale = big * 0.9f / std::max(std::max(hi[1] - lo[1], side ? hi[2] - lo[2] : hi[0] - lo[0]), 0.1f);
        x = big * 0.5f + (across - centre) * scale;
        y = big * 0.5f - (p[1] - (lo[1] + hi[1]) * 0.5f) * scale;
    };
    const float view[3] = {side ? 1.f : 0.f, 0.f, side ? 0.f : -1.f};   // towards the camera
    std::vector<float> depthBuffer((size_t)big * big, 1e30f);
    std::vector<float> colour((size_t)big * big * 4, 0.f);
    for (const ExportMesh::Part& part : mesh.parts) {
        const Rgba* texture = part.material < (int)textures.size() ? textures[(size_t)part.material] : nullptr;
        for (size_t t = 0; t + 2 < part.indices.size(); t += 3) {
            float sx[3], sy[3], sz[3];
            const uint32_t* v = &part.indices[t];
            for (int k = 0; k < 3; ++k) screen(&mesh.positions[v[k] * 3], sx[k], sy[k], sz[k]);
            const float area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0]);
            if (std::fabs(area) < 1e-6f) continue;
            const int x0 = std::max(0, (int)std::floor(std::min({sx[0], sx[1], sx[2]})));
            const int x1 = std::min(big - 1, (int)std::ceil(std::max({sx[0], sx[1], sx[2]})));
            const int y0 = std::max(0, (int)std::floor(std::min({sy[0], sy[1], sy[2]})));
            const int y1 = std::min(big - 1, (int)std::ceil(std::max({sy[0], sy[1], sy[2]})));
            for (int y = y0; y <= y1; ++y)
                for (int x = x0; x <= x1; ++x) {
                    const float px = x + 0.5f, py = y + 0.5f;
                    float b[3];
                    b[0] = ((sx[1] - px) * (sy[2] - py) - (sx[2] - px) * (sy[1] - py)) / area;
                    b[1] = ((sx[2] - px) * (sy[0] - py) - (sx[0] - px) * (sy[2] - py)) / area;
                    b[2] = 1 - b[0] - b[1];
                    if (b[0] < 0 || b[1] < 0 || b[2] < 0) continue;
                    const float depth = b[0] * sz[0] + b[1] * sz[1] + b[2] * sz[2];
                    const size_t pixel = (size_t)y * big + (size_t)x;
                    if (depth >= depthBuffer[pixel]) continue;
                    float rgba[4] = {0.75f, 0.75f, 0.75f, 1};
                    if (texture && texture->width > 0) {
                        float u = 0, w = 0;
                        for (int k = 0; k < 3; ++k) u += b[k] * mesh.uvs[v[k] * 2], w += b[k] * mesh.uvs[v[k] * 2 + 1];
                        u -= std::floor(u), w -= std::floor(w);
                        const int tx = std::min(texture->width - 1, (int)(u * texture->width));
                        const int ty = std::min(texture->height - 1, (int)(w * texture->height));
                        const uint8_t* c = texture->At(tx, ty);
                        if (c[3] < kAlphaTestByte) continue;
                        for (int k = 0; k < 3; ++k) rgba[k] = c[k] / 255.f;
                    }
                    float n[3] = {0, 0, 0};
                    for (int k = 0; k < 3; ++k)
                        for (int c = 0; c < 3; ++c) n[c] += b[k] * mesh.normals[v[k] * 3 + c];
                    const float l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                    const float facing = l > 0 ? std::fabs(n[0] * view[0] + n[1] * view[1] + n[2] * view[2]) / l : 1.f;
                    const float shade = 0.7f + 0.3f * facing;
                    depthBuffer[pixel] = depth;
                    for (int k = 0; k < 3; ++k) colour[pixel * 4 + (size_t)k] = rgba[k] * shade;
                    colour[pixel * 4 + 3] = 1;
                }
        }
    }
    Rgba out;
    out.width = out.height = size;
    out.pixels.assign((size_t)size * size * 4, 0);
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) {
            float sum[4] = {0, 0, 0, 0};   // colour is premultiplied (alpha 0 where nothing was drawn)
            for (int dy = 0; dy < 2; ++dy)
                for (int dx = 0; dx < 2; ++dx)
                    for (int k = 0; k < 4; ++k) sum[k] += colour[((size_t)(y * 2 + dy) * big + (size_t)(x * 2 + dx)) * 4 + (size_t)k];
            uint8_t* o = &out.pixels[((size_t)y * size + (size_t)x) * 4];
            const float alpha = sum[3] / 4;
            for (int k = 0; k < 3; ++k) o[k] = (uint8_t)std::lround(std::clamp(alpha > 0 ? sum[k] / sum[3] : 0.f, 0.f, 1.f) * 255);
            o[3] = (uint8_t)std::lround(alpha * 255);
        }
    return out;
}

}  // namespace

// ------------------------------------------------------------------------------------------- export

int ExportCharacter(const AppOptions& options) {
    const std::string id = ToUpper(options.exportCharacter);
    const fs::path out = fs::u8path(options.exportPath);
    if (id.empty() || options.exportPath.empty()) {
        LogError("export: --export-character TYPE out.glb");
        return 1;
    }
    CharacterSkinSource source;
    if (!LoadCharacterSkinSource(id, source)) {
        LogError("export: unknown or broken character type %s", id.c_str());
        return 1;
    }
    const CharacterSkin* skin = GetCharacterSkin(id);
    if (!skin || skin->skin.rest.size() != source.rest.size()) {
        LogError("export: %s has no skeleton", id.c_str());
        return 1;
    }
    const RecoveredSkin& s = skin->skin;
    const size_t bones = s.bones.size();

    // --- joints: the skin's bones; each hand socket is a joint "hand_r" / "hand_l": a rigid one is its own bone,
    // a stretching one (V.0) gets one more joint, fitted to its triangle in every frame, under the bone it follows most
    std::vector<std::string> names(bones);
    std::vector<int> parents(bones);
    std::vector<std::array<float, 3>> restPositions(bones);
    for (size_t b = 0; b < bones; ++b) {
        char name[32];   // room for any size_t (gcc checks the format against the buffer)
        std::snprintf(name, sizeof(name), "bone_%02zu", b);
        names[b] = name;
        parents[b] = s.bones[b].parent;
        restPositions[b] = {s.bones[b].restPosition[0], s.bones[b].restPosition[1], s.bones[b].restPosition[2]};
    }
    struct ExtraJoint {
        size_t socket;
    };
    std::vector<ExtraJoint> extra;
    for (size_t k = 0; k < skin->sockets.size() && k < source.sockets.size(); ++k) {
        const CharacterSkin::Socket& socket = skin->sockets[k];
        const char* name = socket.right ? "hand_r" : "hand_l";
        if (std::find(names.begin(), names.end(), name) != names.end()) continue;   // two sockets on one side
        if (socket.rigid) {
            names[(size_t)socket.bone] = name;
            continue;
        }
        names.push_back(name);
        parents.push_back(socket.bone);
        float centre[3] = {0, 0, 0};
        for (uint32_t p : source.sockets[k])
            for (int c = 0; c < 3; ++c) centre[c] += s.rest[p * 3 + c] / 3.f;
        restPositions.push_back({centre[0], centre[1], centre[2]});
        extra.push_back({k});
    }
    const size_t joints = names.size();

    // --- the global transform of every joint in a key frame (rest model space to the frame's model space, applied
    // to the joint's rest frame, which is a translation to its rest position)
    auto globals = [&](size_t frame, size_t clip, size_t key, std::vector<Rigid3>& out) {
        out.resize(joints);
        for (size_t b = 0; b < bones; ++b) out[b] = FromPose(s.poses[frame * bones + b]);
        for (size_t e = 0; e < extra.size(); ++e) {
            const std::vector<uint32_t>& triangle = source.sockets[extra[e].socket];
            out[bones + e] = FromPose(FitRigidPose(s.rest.data(), source.clips[clip].vta.frames[key].positions.data(),
                                                   triangle.data(), triangle.size()));
        }
        for (size_t j = 0; j < joints; ++j) {
            float moved[3];
            Rotate(out[j].r, restPositions[j].data(), moved);
            for (int c = 0; c < 3; ++c) out[j].t[c] += moved[c];
        }
    };

    Gltf gltf;
    char assetText[256];
    std::snprintf(assetText, sizeof(assetText),
                  "{\"version\":\"2.0\",\"generator\":\"Gangland Reborn --export-character\",\"extras\":{\"type\":%s,"
                  "\"rmsErrorMm\":%.2f,\"maxErrorMm\":%.2f}}",
                  Gltf::Quote(id).c_str(), s.rmsError * 1000.0, s.maxError * 1000.0);
    gltf.asset = assetText;

    // --- materials and textures
    std::vector<bool> hidden;
    std::vector<Rgba> decoded(source.model.materials.size());
    std::vector<const Rgba*> texturesForPictures(source.model.materials.size(), nullptr);
    std::vector<int> materialIndex(source.model.materials.size(), -1);
    for (size_t m = 0; m < source.model.materials.size(); ++m) {
        const MmoMaterial& material = source.model.materials[m];
        const bool isHidden = material.texture.empty() || ToLower(material.name).find("socket") != std::string::npos;
        hidden.push_back(isHidden);
        if (isHidden) continue;
        const std::string path = TexturePath(material.texture);
        std::vector<uint8_t> bytes;
        DdsImage dds;
        bool alpha = false;
        if (!path.empty() && GetVfs().Read(path, bytes) && dds.Parse(bytes.data(), bytes.size()) && DecodeLevel(dds, 0, decoded[m])) {
            texturesForPictures[m] = &decoded[m];
            for (size_t p = 3; p < decoded[m].pixels.size(); p += 4) alpha |= decoded[m].pixels[p] < 255;
        } else {
            LogWarn("export: texture %s not found", material.texture.c_str());
        }
        std::string image;
        if (texturesForPictures[m] && options.embedTextures) {
            const std::vector<uint8_t> png = Png(decoded[m]);
            image = "{\"bufferView\":" + std::to_string(gltf.View(png.data(), png.size())) + ",\"mimeType\":\"image/png\"}";
        } else if (!path.empty()) {
            // Referenced by name: the decoded texture goes next to the .glb, where Blender looks for it.
            const std::string name = fs::u8path(path).stem().u8string() + ".png";
            if (texturesForPictures[m]) {
                const fs::path file = out.parent_path() / fs::u8path(name);
                if (!WriteBytes(file, Png(decoded[m]))) {
                    LogError("export: cannot write %s", file.u8string().c_str());
                    return 1;
                }
                LogInfo("export: %s", file.u8string().c_str());
            }
            image = "{\"uri\":" + Gltf::Quote(name) + "}";
        }
        std::string text = "{\"name\":" + Gltf::Quote(material.name) + ",\"pbrMetallicRoughness\":{";
        if (!image.empty()) {
            gltf.images.push_back(image);
            gltf.textures.push_back("{\"sampler\":0,\"source\":" + std::to_string(gltf.images.size() - 1) + "}");
            text += "\"baseColorTexture\":{\"index\":" + std::to_string(gltf.textures.size() - 1) + "},";
        }
        text += "\"metallicFactor\":0,\"roughnessFactor\":1}";
        if (alpha) text += ",\"alphaMode\":\"MASK\",\"alphaCutoff\":0.45";
        gltf.materials.push_back(text + "}");
        materialIndex[m] = (int)gltf.materials.size() - 1;
    }

    // --- the mesh in the rest pose, its weights
    const ExportMesh mesh = BuildMesh(source, s.rest, hidden);
    const size_t vertices = mesh.position.size();
    std::vector<uint8_t> jointIndex(vertices * 4, 0);
    std::vector<float> weights(vertices * 4, 0.f);
    for (size_t v = 0; v < vertices; ++v)
        for (int k = 0; k < 4; ++k) {
            const size_t from = (size_t)mesh.position[v] * 4 + (size_t)k;
            jointIndex[v * 4 + (size_t)k] = s.boneWeight[from] > 0 ? s.boneIndex[from] : 0;
            weights[v * 4 + (size_t)k] = s.boneWeight[from];
        }
    const int positionAccessor = gltf.Floats(mesh.positions, "VEC3", true, 34962);
    const int normalAccessor = gltf.Floats(mesh.normals, "VEC3", false, 34962);
    const int uvAccessor = gltf.Floats(mesh.uvs, "VEC2", false, 34962);
    const int jointAccessor = gltf.Accessor(jointIndex.data(), vertices, 5121, "VEC4", 1, 34962);
    const int weightAccessor = gltf.Floats(weights, "VEC4", false, 34962);
    std::string primitives;
    for (const ExportMesh::Part& part : mesh.parts) {
        int indices;
        if (vertices < 65536) {
            std::vector<uint16_t> shortIndices(part.indices.begin(), part.indices.end());
            indices = gltf.Accessor(shortIndices.data(), shortIndices.size(), 5123, "SCALAR", 2, 34963);
        } else {
            indices = gltf.Accessor(part.indices.data(), part.indices.size(), 5125, "SCALAR", 4, 34963);
        }
        char text[256];
        std::snprintf(text, sizeof(text),
                      "{\"attributes\":{\"POSITION\":%d,\"NORMAL\":%d,\"TEXCOORD_0\":%d,\"JOINTS_0\":%d,\"WEIGHTS_0\":%d},"
                      "\"indices\":%d,\"material\":%d}",
                      positionAccessor, normalAccessor, uvAccessor, jointAccessor, weightAccessor, indices,
                      materialIndex[(size_t)part.material]);
        primitives += (primitives.empty() ? "" : ",") + std::string(text);
    }
    gltf.meshes.push_back("{\"name\":" + Gltf::Quote(id) + ",\"primitives\":[" + primitives + "]}");

    // --- nodes: 0 the figure, 1 the mesh, 2 + j the joints
    std::vector<std::vector<size_t>> children(joints);
    std::vector<size_t> roots;
    for (size_t j = 0; j < joints; ++j) (parents[j] < 0 ? roots : children[(size_t)parents[j]]).push_back(j);
    std::string rootChildren = "1";
    for (size_t r : roots) rootChildren += "," + std::to_string(2 + r);
    gltf.nodes.push_back("{\"name\":" + Gltf::Quote(id) + ",\"children\":[" + rootChildren + "]}");
    gltf.nodes.push_back("{\"name\":" + Gltf::Quote(ToLower(id) + "_mesh") + ",\"mesh\":0,\"skin\":0}");
    std::vector<float> inverseBind;
    std::string jointList;
    for (size_t j = 0; j < joints; ++j) {
        const std::array<float, 3>& p = restPositions[j];
        float local[3] = {p[0], p[1], p[2]};
        if (parents[j] >= 0)
            for (int c = 0; c < 3; ++c) local[c] -= restPositions[(size_t)parents[j]][(size_t)c];
        std::string text = "{\"name\":" + Gltf::Quote(names[j]) + ",\"translation\":[" + Gltf::Number(local[0]) + "," +
                           Gltf::Number(local[1]) + "," + Gltf::Number(local[2]) + "]";
        if (!children[j].empty()) {
            text += ",\"children\":[";
            for (size_t c = 0; c < children[j].size(); ++c) text += (c ? "," : "") + std::to_string(2 + children[j][c]);
            text += "]";
        }
        gltf.nodes.push_back(text + "}");
        // column-major translation by -rest
        const float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -p[0], -p[1], -p[2], 1};
        inverseBind.insert(inverseBind.end(), m, m + 16);
        jointList += (j ? "," : "") + std::to_string(2 + j);
    }
    const int inverseBindAccessor = gltf.Floats(inverseBind, "MAT4");
    gltf.skins.push_back("{\"name\":" + Gltf::Quote(ToLower(id) + "_skeleton") + ",\"inverseBindMatrices\":" +
                         std::to_string(inverseBindAccessor) + ",\"skeleton\":" + std::to_string(2 + (roots.empty() ? 0 : roots[0])) +
                         ",\"joints\":[" + jointList + "]}");

    // --- every clip: the joints' local rotation and translation per key frame (shared by every state that plays
    // it), one animation per character.ini state with the times at that state's fps
    size_t animationCount = 0;
    std::vector<Rigid3> global, rebuilt(joints);
    double checkSum = 0, checkMax = 0;   // the file's animation, played back here, against the original's key frames
    size_t checkCount = 0;
    std::vector<size_t> order;           // parents before children
    for (size_t r : roots) order.push_back(r);
    for (size_t i = 0; i < order.size(); ++i)
        for (size_t c : children[order[i]]) order.push_back(c);
    for (size_t c = 0; c < source.clips.size(); ++c) {
        const CharacterSkinSource::Clip& clip = source.clips[c];
        const CharacterSkin::ClipRange* range = skin->Clip(clip.file);
        if (!range || range->frames != clip.vta.frames.size()) continue;
        std::vector<size_t> keys;   // strictly increasing frame numbers (glTF needs them so)
        for (size_t k = 0; k < clip.vta.frames.size(); ++k)
            if (keys.empty() || clip.vta.frames[k].number > clip.vta.frames[keys.back()].number) keys.push_back(k);
        std::vector<std::vector<float>> rotations(joints), translations(joints);
        for (size_t k : keys) {
            globals(range->firstFrame + k, c, k, global);
            for (size_t j = 0; j < joints; ++j) {
                const Rigid3 local = parents[j] < 0 ? global[j] : Relative(global[(size_t)parents[j]], global[j]);
                float q[4];
                Quaternion(local.r, q);
                std::vector<float>& r = rotations[j];
                if (r.size() >= 4 && q[0] * r[r.size() - 4] + q[1] * r[r.size() - 3] + q[2] * r[r.size() - 2] + q[3] * r[r.size() - 1] < 0)
                    for (float& x : q) x = -x;   // the shorter way from the key before
                r.insert(r.end(), q, q + 4);
                translations[j].insert(translations[j].end(), local.t, local.t + 3);
            }
            // check: the joints from the stored rotations and translations, as a glTF reader builds them, skin the
            // rest pose (joint matrix = global x inverse bind) and compare with the clip's key frame
            for (size_t j : order) {
                Rigid3 local;
                const size_t at = rotations[j].size() - 4;
                FromQuaternion(&rotations[j][at], local.r);
                std::memcpy(local.t, &translations[j][translations[j].size() - 3], sizeof(local.t));
                rebuilt[j] = parents[j] < 0 ? local : Compose(rebuilt[(size_t)parents[j]], local);
            }
            const std::vector<float>& target = clip.vta.frames[k].positions;
            for (size_t p = 0; p < source.Positions(); ++p) {
                float o[3] = {0, 0, 0};
                for (int i = 0; i < 4; ++i) {
                    const float w = s.boneWeight[p * 4 + (size_t)i];
                    if (w <= 0) continue;
                    const size_t j = s.boneIndex[p * 4 + (size_t)i];
                    const float d[3] = {s.rest[p * 3] - restPositions[j][0], s.rest[p * 3 + 1] - restPositions[j][1],
                                        s.rest[p * 3 + 2] - restPositions[j][2]};
                    float moved[3];
                    Rotate(rebuilt[j].r, d, moved);
                    for (int axis = 0; axis < 3; ++axis) o[axis] += w * (moved[axis] + rebuilt[j].t[axis]);
                }
                const double e = (o[0] - target[p * 3]) * (o[0] - target[p * 3]) + (o[1] - target[p * 3 + 1]) * (o[1] - target[p * 3 + 1]) +
                                 (o[2] - target[p * 3 + 2]) * (o[2] - target[p * 3 + 2]);
                checkSum += e;
                checkMax = std::max(checkMax, e);
                ++checkCount;
            }
        }
        std::vector<int> rotationAccessor(joints), translationAccessor(joints);
        for (size_t j = 0; j < joints; ++j) {
            rotationAccessor[j] = gltf.Floats(rotations[j], "VEC4");
            translationAccessor[j] = gltf.Floats(translations[j], "VEC3");
        }
        for (size_t st = 0; st < clip.states.size(); ++st) {
            const float fps = st < clip.stateFps.size() ? std::max(1.f, clip.stateFps[st]) : 25.f;
            std::vector<float> times;
            for (size_t k : keys) times.push_back((float)(clip.vta.frames[k].number - clip.vta.frames[keys[0]].number) / fps);
            const int timeAccessor = gltf.Floats(times, "SCALAR", true);
            std::string samplers, channels;
            for (size_t j = 0; j < joints; ++j) {
                const std::string node = std::to_string(2 + j);
                for (int path = 0; path < 2; ++path) {
                    const size_t sampler = j * 2 + (size_t)path;
                    samplers += (sampler ? "," : "") + std::string("{\"input\":") + std::to_string(timeAccessor) + ",\"output\":" +
                                std::to_string(path ? translationAccessor[j] : rotationAccessor[j]) + ",\"interpolation\":\"LINEAR\"}";
                    channels += (sampler ? "," : "") + std::string("{\"sampler\":") + std::to_string(sampler) +
                                ",\"target\":{\"node\":" + node + ",\"path\":\"" + (path ? "translation" : "rotation") + "\"}}";
                }
            }
            gltf.animations.push_back("{\"name\":" + Gltf::Quote(clip.states[st]) + ",\"samplers\":[" + samplers +
                                      "],\"channels\":[" + channels + "]}");
            ++animationCount;
        }
    }

    std::error_code ec;
    if (out.has_parent_path()) fs::create_directories(out.parent_path(), ec);
    if (!gltf.Write(out)) {
        LogError("export: cannot write %s", out.u8string().c_str());
        return 1;
    }
    LogInfo("export: the file's animations against the original's key frames: rms %.2f mm, worst %.2f mm",
            std::sqrt(checkSum / (double)std::max<size_t>(1, checkCount)) * 1000, std::sqrt(checkMax) * 1000);
    LogInfo("export: %s -> %s: %zu vertices, %zu triangles, %zu joints (%zu bones), %zu animations, textures %s",
            id.c_str(), out.u8string().c_str(), vertices, [&] {
                size_t n = 0;
                for (const ExportMesh::Part& p : mesh.parts) n += p.indices.size() / 3;
                return n;
            }(), joints, bones, animationCount, options.embedTextures ? "embedded" : "written next to the file");

    // --- the pictures for modelling (V.5)
    const fs::path stem = out.parent_path() / out.stem();
    for (int side = 0; side < 2; ++side) {
        const fs::path picture = stem.u8string() + (side ? "_side.png" : "_front.png");
        if (!WriteBytes(picture, Png(Draw(mesh, texturesForPictures, side != 0, 1024)))) {
            LogError("export: cannot write %s", picture.u8string().c_str());
            return 1;
        }
        LogInfo("export: %s", picture.u8string().c_str());
    }
    return 0;
}

}  // namespace reborn
