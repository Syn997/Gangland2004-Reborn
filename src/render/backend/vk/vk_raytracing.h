// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/backend/vk/vk_raytracing.h - The scene for ray queries (milestone S.5)
// =====================================================================================================
//  On a card with ray queries (Device::HasRayQuery) the modern look's shaders trace their shadow rays against
//  the scene instead of reading shadow maps. The scene is made each frame from what the shadow pass would draw:
//
//      RayScene& rays = GetRayScene();
//      rays.BeginFrame();
//      int model = rays.FindModel(layer);                              // a model's layer, made once
//      if (model < 0) model = rays.MakeModel(layer, vbo, ibo, geometries);
//      rays.AddInstance(model, item.world, RayScene::kMaskWorld);
//      rays.AddMan(pose, world, RayScene::kMaskMen);                   // posed this frame (a compute shader)
//      rays.Build();                                                   // outside a pass, before the scene's
//
//  A model's layer is one bottom-level acceleration structure (one geometry per batch), kept for the run; a man
//  gets his own each frame from his pose. Build() poses the men, builds what is new and the frame's top level,
//  and fills the frame's descriptor set (set 1 of the programs that trace):
//      binding 0  the top level                    (accelerationStructureEXT uRayScene)
//      binding 1  three uvec4 per geometry: the address of its texture coordinates and of its first index; its
//                 texture's slot, the floats between two vertices, the uv's place in a vertex, flags; the address
//                 of its positions and the floats between two of them (RayGeometries)
//      binding 2  the cut-outs' textures           (sampler2D uRayTextures[])
//  Each instance's custom index is its first geometry's record: + the geometry's number = its record. Opaque
//  geometry ends a ray at once; a cut-out's (leaves, fences, railings) is tested against its texture's alpha
//  by the shader (world/raytrace.glsl). A reflection ray (S.5b) shades what it hits from the same records: the
//  texture at the hit, the triangle's normal from its positions; an instance's flags (kGlowWindow ...) say it glows.
// =====================================================================================================
#pragma once

#include "core/math_types.h"
#include "render/backend/vk/vk_api.h"
#include "render/backend/vk/vk_ray_geometry.h"

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace reborn::vk {

class RayScene {
public:
    // instance masks: the sun's rays see all but the glass, the lamps' rays leave the lamps' switched heads out too,
    // the reflections see everything (milestone S.5b: glass casts no shadow but shows in a mirror)
    static constexpr uint8_t kMaskWorld = 1, kMaskLamp = 2, kMaskMen = 4, kMaskGlass = 8;
    static constexpr uint32_t kMaxTextures = 8192;   // fewer where the card's limits are lower (mTextureLimit)
    // instance flags (the shaders read them as the instance's shader binding table offset)
    // (milestone X.A.3: kGlowSign, an unlit item - the neon signs - mirrored at its texture's colour)
    static constexpr uint32_t kGlowWindow = 1, kGlowLamp = 2, kGlowSign = 3, kGlowAdditive = 4;

    using Geometry = RayGeometry;
    /// A man's pose as the crowd's vertex shader makes it: key frames A to B, faded into C to D by oldWeight.
    struct ManPose {
        uint32_t frameBuffer = 0, uvBuffer = 0, indexBuffer = 0;   // device buffer ids of his type
        uint32_t vertexCount = 0;
        uint32_t frameA = 0, frameB = 0, frameC = 0, frameD = 0;
        float lerp = 0.f, oldLerp = 0.f, oldWeight = 0.f;
        const std::vector<Geometry>* geometries = nullptr;
    };

    /// After the device (with ray queries): the descriptor set layout and the posing shader. False: no ray tracing.
    bool Init();
    /// Frees everything (before the device goes).
    void Release();
    bool Ready() const { return mReady; }
    VkDescriptorSetLayout SetLayout() const { return mSetLayout; }

    void BeginFrame();
    int FindModel(const void* key) const;
    /// A model's batches over its buffers (MmoVertex: 8 floats, the uv at 6); -1 when it cannot be made.
    int MakeModel(const void* key, uint32_t vertexBuffer, uint32_t indexBuffer, const std::vector<Geometry>& geometries);
    void AddInstance(int model, const Mat4& world, uint8_t mask, uint32_t flags = 0);
    void AddMan(const ManPose& pose, const Mat4& world, uint8_t mask);
    /// Records the frame's builds into the frame's command buffer (ends the pass being drawn). False: nothing to trace.
    bool Build();
    /// The frame's set 1 (VK_NULL_HANDLE until Build() made it this frame).
    VkDescriptorSet FrameSet() const;

    size_t Instances() const { return mInstances.size(); }
    size_t Models() const { return mModels.size(); }
    size_t Men() const { return mMen.size(); }

private:
    struct Record {   // as the shaders read it: three uvec4
        uint32_t uvLo, uvHi, indexLo, indexHi;
        uint32_t textureSlot, stride, uvOffset, flags;   // flags: kRecordNoTexture, kRecordGlass, ... kRecordCutOut
        uint32_t positionLo, positionHi, positionStride, opacity;   // opacity: the batch's (float bits)
    };
    // milestone X.A: glass (the reflections pass through it), and whether it is a see-through item's (RayModel kind 2)
    // (milestone X.A.4: kRecordCutOut, tested against its texture's alpha - built without the opaque bit; the lamps'
    // shadow rays take every triangle as a candidate and must know which ones to test)
    static constexpr uint32_t kRecordNoTexture = 1, kRecordGlass = 2, kRecordSeeThroughItem = 4, kRecordCutOut = 8;
    struct Blas {
        VkAccelerationStructureKHR handle = VK_NULL_HANDLE;
        VkDeviceAddress address = 0;
        uint32_t firstRecord = 0;
    };
    struct Arena {   // device memory handed out in order (acceleration structures, posed vertices, scratch)
        uint32_t buffer = 0;
        VkDeviceSize size = 0, used = 0;
    };
    struct PendingBuild {
        VkAccelerationStructureKHR handle = VK_NULL_HANDLE;
        VkBuildAccelerationStructureFlagsKHR flags = 0;
        std::vector<VkAccelerationStructureGeometryKHR> geometries;
        std::vector<VkAccelerationStructureBuildRangeInfoKHR> ranges;
        VkDeviceSize scratch = 0;
    };
    struct Man {
        ManPose pose;
        VkTransformMatrixKHR transform{};
        uint8_t mask = 0;
        uint32_t firstRecord = 0;
    };
    struct Slot {
        uint32_t instanceBuffer = 0, recordBuffer = 0;
        void* instances = nullptr;
        void* records = nullptr;
        size_t instanceCapacity = 0, recordCapacity = 0;
        VkAccelerationStructureKHR tlas = VK_NULL_HANDLE;
        uint32_t tlasBuffer = 0;
        size_t tlasCapacity = 0;   // instances it was sized for
        VkDeviceSize tlasScratch = 0;
        Arena men, scratch;        // posed vertices + the men's structures; the builds' scratch
        std::vector<VkAccelerationStructureKHR> menHandles;   // this slot's men (gone when it comes round)
        VkDescriptorPool pool = VK_NULL_HANDLE;
        VkDescriptorSet set = VK_NULL_HANDLE;
        uint64_t frame = 0;
    };

    /// Room in a chain of arenas (new buffers as needed); the address of the room, 0 when none.
    VkDeviceAddress Take(std::vector<Arena>& arenas, VkDeviceSize bytes, VkDeviceSize align, VkBufferUsageFlags usage,
                         VkDeviceSize chunk, uint32_t& buffer, VkDeviceSize& offset);
    VkDeviceAddress TakeSlot(Arena& arena, VkDeviceSize bytes, VkDeviceSize align, VkBufferUsageFlags usage,
                             uint32_t& buffer, VkDeviceSize& offset);
    uint32_t TextureSlot(uint32_t texture);
    VkAccelerationStructureKHR MakeStructure(uint32_t buffer, VkDeviceSize offset, VkDeviceSize size,
                                             VkAccelerationStructureTypeKHR type);
    void ReleaseSlot(Slot& slot);

    bool mReady = false;
    VkDescriptorSetLayout mSetLayout = VK_NULL_HANDLE;
    VkPipelineLayout mPoseLayout = VK_NULL_HANDLE;
    VkPipeline mPosePipeline = VK_NULL_HANDLE;
    VkShaderModule mPoseModule = VK_NULL_HANDLE;
    VkDeviceSize mScratchAlign = 256;
    uint32_t mTextureLimit = kMaxTextures;

    std::vector<Blas> mModels;
    std::unordered_map<const void*, int> mModelOf;
    std::vector<Arena> mModelArenas;
    std::vector<Record> mStaticRecords;
    std::vector<PendingBuild> mPending;
    std::vector<uint32_t> mTextureOf;   // slot -> device texture id
    std::unordered_map<uint32_t, uint32_t> mSlotOf;

    std::vector<VkAccelerationStructureInstanceKHR> mInstances;
    std::vector<Man> mMen;
    std::vector<Record> mManRecords;
    Slot mSlots[2];
    bool mBuilt = false;
};

RayScene& GetRayScene();

}  // namespace reborn::vk
