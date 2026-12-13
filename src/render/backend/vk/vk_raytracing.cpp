// SPDX-License-Identifier: GPL-3.0-or-later
// render/backend/vk/vk_raytracing.cpp - see vk_raytracing.h
#include "render/backend/vk/vk_raytracing.h"

#include "core/log.h"
#include "render/backend/vk/spirv_compiler.h"
#include "render/backend/vk/vk_device.h"
#include "render/shaders/shader_sources.h"

#include <algorithm>
#include <cstring>

namespace reborn::vk {

namespace {

constexpr VkDeviceSize kModelArenaBytes = 64ull << 20;
constexpr VkBufferUsageFlags kStructureUsage = VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR |
                                               VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
constexpr VkBufferUsageFlags kMenUsage = kStructureUsage | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                                         VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;
constexpr VkBufferUsageFlags kScratchUsage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;

// the posing shader's push constants (raytrace/pose.comp)
struct PoseJob {
    uint32_t framesLo, framesHi, targetLo, targetHi;
    uint32_t vertexCount, frameA, frameB, frameC, frameD;
    float lerp, oldLerp, oldWeight;
};
static_assert(sizeof(PoseJob) == 48, "pose.comp's push constants");

VkDeviceSize AlignUp(VkDeviceSize value, VkDeviceSize align) { return (value + align - 1) / align * align; }

void Barrier(VkCommandBuffer cmd, VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess, VkPipelineStageFlags2 dstStage,
             VkAccessFlags2 dstAccess) {
    VkMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    barrier.srcStageMask = srcStage;
    barrier.srcAccessMask = srcAccess;
    barrier.dstStageMask = dstStage;
    barrier.dstAccessMask = dstAccess;
    VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dependency.memoryBarrierCount = 1;
    dependency.pMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(cmd, &dependency);
}

VkTransformMatrixKHR ToTransform(const Mat4& m) {   // column-major 4 x 4 -> rows of 3 x 4
    VkTransformMatrixKHR t{};
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 4; ++column) t.matrix[row][column] = m.m[column * 4 + row];
    return t;
}

}  // namespace

RayScene& GetRayScene() {
    static RayScene scene;
    return scene;
}

bool RayScene::Init() {
    Device& device = GetDevice();
    if (mReady || !device.Ready() || !device.HasRayQuery()) return mReady;
    const VkDevice d = device.Handle();

    VkPhysicalDeviceAccelerationStructurePropertiesKHR structureProps{
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR};
    VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    props.pNext = &structureProps;
    vkGetPhysicalDeviceProperties2(device.PhysicalHandle(), &props);
    mScratchAlign = std::max<VkDeviceSize>(structureProps.minAccelerationStructureScratchOffsetAlignment, 16);
    // every texture the rays may hit in one array: as many as the card's limits leave room for (set 0 has a few)
    const VkPhysicalDeviceLimits& limits = props.properties.limits;
    mTextureLimit = std::min({kMaxTextures, limits.maxPerStageDescriptorSampledImages - 64,
                              limits.maxPerStageDescriptorSamplers - 64, limits.maxDescriptorSetSampledImages - 64,
                              limits.maxDescriptorSetSamplers - 64});

    VkDescriptorSetLayoutBinding bindings[3]{};
    bindings[0].binding = 0;
    bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
    bindings[1].binding = 1;
    bindings[1].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[2].binding = 2;
    bindings[2].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    for (int i = 0; i < 3; ++i) {
        bindings[i].descriptorCount = i == 2 ? mTextureLimit : 1;
        bindings[i].stageFlags = VK_SHADER_STAGE_ALL_GRAPHICS;
    }
    const VkDescriptorBindingFlags flags[3] = {0, 0, VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT};
    VkDescriptorSetLayoutBindingFlagsCreateInfo flagInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO};
    flagInfo.bindingCount = 3;
    flagInfo.pBindingFlags = flags;
    VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    setInfo.pNext = &flagInfo;
    setInfo.bindingCount = 3;
    setInfo.pBindings = bindings;
    if (vkCreateDescriptorSetLayout(d, &setInfo, nullptr, &mSetLayout) != VK_SUCCESS) {
        Release();
        return false;
    }
    for (Slot& slot : mSlots) {
        const VkDescriptorPoolSize sizes[3] = {{VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 1},
                                               {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
                                               {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, mTextureLimit}};
        VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        poolInfo.maxSets = 1;
        poolInfo.poolSizeCount = 3;
        poolInfo.pPoolSizes = sizes;
        if (vkCreateDescriptorPool(d, &poolInfo, nullptr, &slot.pool) != VK_SUCCESS) {
            Release();
            return false;
        }
    }

    // the men's poses: a compute shader writes each one's vertices (raytrace/pose.comp)
    std::vector<uint32_t> code;
    std::string log;
    if (!CompileCompute("ray pose", shaders::kRayPoseCompute, code, log)) {
        LogError("ray tracing: the posing shader did not build: %s", log.c_str());
        Release();
        return false;
    }
    VkShaderModuleCreateInfo moduleInfo{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    moduleInfo.codeSize = code.size() * sizeof(uint32_t);
    moduleInfo.pCode = code.data();
    VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(PoseJob)};
    VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    layoutInfo.pushConstantRangeCount = 1;
    layoutInfo.pPushConstantRanges = &range;
    if (vkCreateShaderModule(d, &moduleInfo, nullptr, &mPoseModule) != VK_SUCCESS ||
        vkCreatePipelineLayout(d, &layoutInfo, nullptr, &mPoseLayout) != VK_SUCCESS) {
        Release();
        return false;
    }
    VkComputePipelineCreateInfo pipelineInfo{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    pipelineInfo.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    pipelineInfo.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    pipelineInfo.stage.module = mPoseModule;
    pipelineInfo.stage.pName = "main";
    pipelineInfo.layout = mPoseLayout;
    if (vkCreateComputePipelines(d, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &mPosePipeline) != VK_SUCCESS) {
        Release();
        return false;
    }
    mReady = true;
    LogInfo("ray tracing: ray queries available (scratch alignment %u)", (unsigned)mScratchAlign);
    return true;
}

void RayScene::ReleaseSlot(Slot& slot) {
    const VkDevice d = GetDevice().Handle();
    for (VkAccelerationStructureKHR handle : slot.menHandles) vkDestroyAccelerationStructureKHR(d, handle, nullptr);
    slot.menHandles.clear();
}

void RayScene::Release() {
    Device& device = GetDevice();
    if (!device.Ready()) {
        *this = RayScene{};
        return;
    }
    const VkDevice d = device.Handle();
    vkDeviceWaitIdle(d);
    if (mReady || mSetLayout) {
        for (Blas& b : mModels)
            if (b.handle) vkDestroyAccelerationStructureKHR(d, b.handle, nullptr);
        for (Slot& slot : mSlots) {
            ReleaseSlot(slot);
            if (slot.tlas) vkDestroyAccelerationStructureKHR(d, slot.tlas, nullptr);
            for (uint32_t id : {slot.instanceBuffer, slot.recordBuffer, slot.tlasBuffer, slot.men.buffer, slot.scratch.buffer})
                if (id) device.DeleteBuffer(id);
            if (slot.pool) vkDestroyDescriptorPool(d, slot.pool, nullptr);
        }
        for (Arena& a : mModelArenas) device.DeleteBuffer(a.buffer);
        if (mPosePipeline) vkDestroyPipeline(d, mPosePipeline, nullptr);
        if (mPoseLayout) vkDestroyPipelineLayout(d, mPoseLayout, nullptr);
        if (mPoseModule) vkDestroyShaderModule(d, mPoseModule, nullptr);
        if (mSetLayout) vkDestroyDescriptorSetLayout(d, mSetLayout, nullptr);
    }
    *this = RayScene{};
}

VkDeviceAddress RayScene::Take(std::vector<Arena>& arenas, VkDeviceSize bytes, VkDeviceSize align,
                               VkBufferUsageFlags usage, VkDeviceSize chunk, uint32_t& buffer, VkDeviceSize& offset) {
    Device& device = GetDevice();
    for (Arena& a : arenas) {
        const VkDeviceSize at = AlignUp(a.used, align);
        if (at + bytes <= a.size) {
            a.used = at + bytes;
            buffer = a.buffer;
            offset = at;
            return device.BufferAddress(a.buffer) + at;
        }
    }
    Arena a;
    a.size = std::max(chunk, AlignUp(bytes, align));
    a.buffer = device.CreateBuffer(usage, nullptr, (size_t)a.size);
    if (!a.buffer) return 0;
    a.used = bytes;
    arenas.push_back(a);
    buffer = a.buffer;
    offset = 0;
    return device.BufferAddress(a.buffer);
}

VkDeviceAddress RayScene::TakeSlot(Arena& arena, VkDeviceSize bytes, VkDeviceSize align, VkBufferUsageFlags usage,
                                   uint32_t& buffer, VkDeviceSize& offset) {
    Device& device = GetDevice();
    VkDeviceSize at = AlignUp(arena.used, align);
    if (!arena.buffer || at + bytes > arena.size) {
        // a bigger one; the old one stays until this slot comes round (what was taken from it this frame is still read)
        if (arena.buffer) device.DeleteBuffer(arena.buffer);
        arena.size = std::max<VkDeviceSize>(AlignUp((arena.size + bytes) * 2, 1 << 20), 4 << 20);
        arena.buffer = device.CreateBuffer(usage, nullptr, (size_t)arena.size);
        arena.used = 0;
        at = 0;
        if (!arena.buffer) {
            arena.size = 0;
            return 0;
        }
    }
    arena.used = at + bytes;
    buffer = arena.buffer;
    offset = at;
    return device.BufferAddress(arena.buffer) + at;
}

VkAccelerationStructureKHR RayScene::MakeStructure(uint32_t buffer, VkDeviceSize offset, VkDeviceSize size,
                                                   VkAccelerationStructureTypeKHR type) {
    Device& device = GetDevice();
    VkAccelerationStructureCreateInfoKHR info{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR};
    info.buffer = device.BufferHandle(buffer);
    info.offset = offset;
    info.size = size;
    info.type = type;
    VkAccelerationStructureKHR handle = VK_NULL_HANDLE;
    if (vkCreateAccelerationStructureKHR(device.Handle(), &info, nullptr, &handle) != VK_SUCCESS) return VK_NULL_HANDLE;
    return handle;
}

uint32_t RayScene::TextureSlot(uint32_t texture) {
    auto it = mSlotOf.find(texture);
    if (it != mSlotOf.end()) return it->second;
    if (mTextureOf.size() >= mTextureLimit) return UINT32_MAX;
    const uint32_t slot = (uint32_t)mTextureOf.size();
    mTextureOf.push_back(texture);
    mSlotOf[texture] = slot;
    return slot;
}

void RayScene::BeginFrame() {
    mInstances.clear();
    mMen.clear();
    mManRecords.clear();
    mBuilt = false;
}

int RayScene::FindModel(const void* key) const {
    auto it = mModelOf.find(key);
    return it == mModelOf.end() ? -2 : it->second;   // -2: not made yet; -1: cannot be made
}

int RayScene::MakeModel(const void* key, uint32_t vertexBuffer, uint32_t indexBuffer,
                        const std::vector<Geometry>& geometries) {
    if (!mReady) return -1;
    Device& device = GetDevice();
    const VkDeviceAddress vertices = device.BufferAddress(vertexBuffer), indices = device.BufferAddress(indexBuffer);
    const VkDeviceSize vertexBytes = device.BufferSize(vertexBuffer);
    constexpr uint32_t kStride = 8 * sizeof(float);   // MmoVertex
    PendingBuild build;
    std::vector<Record> records;
    std::vector<uint32_t> counts;
    for (const Geometry& g : geometries) {
        if (g.indexCount < 3) continue;
        // every geometry's texture (the reflections show it); more than the array holds: solid and grey
        uint32_t slot = TextureSlot(g.texture), flags = 0;
        bool cutOut = g.cutOut;
        if (slot == UINT32_MAX) cutOut = false, slot = 0, flags = kRecordNoTexture;
        if (g.glass) flags |= kRecordGlass | (g.glass == 2 ? kRecordSeeThroughItem : 0u);
        if (cutOut && !g.glass) flags |= kRecordCutOut;
        uint32_t opacity;
        std::memcpy(&opacity, &g.opacity, sizeof(opacity));
        VkAccelerationStructureGeometryKHR geometry{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
        geometry.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
        geometry.flags = cutOut || g.glass ? 0 : VK_GEOMETRY_OPAQUE_BIT_KHR;   // (X.A.2: glass is passed through)
        auto& t = geometry.geometry.triangles;
        t.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
        t.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
        t.vertexData.deviceAddress = vertices;
        t.vertexStride = kStride;
        t.maxVertex = (uint32_t)(vertexBytes / kStride) - 1;
        t.indexType = VK_INDEX_TYPE_UINT32;
        t.indexData.deviceAddress = indices;
        build.geometries.push_back(geometry);
        VkAccelerationStructureBuildRangeInfoKHR range{};
        range.primitiveCount = g.indexCount / 3;
        range.primitiveOffset = g.firstIndex * (uint32_t)sizeof(uint32_t);
        build.ranges.push_back(range);
        counts.push_back(range.primitiveCount);
        const VkDeviceAddress first = indices + (VkDeviceAddress)g.firstIndex * sizeof(uint32_t);
        records.push_back({(uint32_t)vertices, (uint32_t)(vertices >> 32), (uint32_t)first, (uint32_t)(first >> 32),
                           slot, 8u, 6u, flags, (uint32_t)vertices, (uint32_t)(vertices >> 32), 8u, opacity});
    }
    if (!vertices || !indices || vertexBytes < kStride || build.geometries.empty()) {
        mModelOf[key] = -1;
        return -1;
    }
    build.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
    VkAccelerationStructureBuildGeometryInfoKHR info{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
    info.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
    info.flags = build.flags;
    info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
    info.geometryCount = (uint32_t)build.geometries.size();
    info.pGeometries = build.geometries.data();
    VkAccelerationStructureBuildSizesInfoKHR sizes{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
    vkGetAccelerationStructureBuildSizesKHR(device.Handle(), VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &info,
                                            counts.data(), &sizes);
    uint32_t buffer = 0;
    VkDeviceSize offset = 0;
    if (!Take(mModelArenas, sizes.accelerationStructureSize, 256, kStructureUsage, kModelArenaBytes, buffer, offset)) {
        mModelOf[key] = -1;
        return -1;
    }
    build.handle = MakeStructure(buffer, offset, sizes.accelerationStructureSize, VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR);
    if (!build.handle) {
        mModelOf[key] = -1;
        return -1;
    }
    build.scratch = sizes.buildScratchSize;
    Blas blas;
    blas.handle = build.handle;
    VkAccelerationStructureDeviceAddressInfoKHR where{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR};
    where.accelerationStructure = build.handle;
    blas.address = vkGetAccelerationStructureDeviceAddressKHR(device.Handle(), &where);
    blas.firstRecord = (uint32_t)mStaticRecords.size();
    mStaticRecords.insert(mStaticRecords.end(), records.begin(), records.end());
    mPending.push_back(std::move(build));
    const int index = (int)mModels.size();
    mModels.push_back(blas);
    mModelOf[key] = index;
    return index;
}

void RayScene::AddInstance(int model, const Mat4& world, uint8_t mask, uint32_t flags) {
    if (model < 0 || model >= (int)mModels.size()) return;
    const Blas& b = mModels[(size_t)model];
    VkAccelerationStructureInstanceKHR instance{};
    instance.transform = ToTransform(world);
    instance.instanceCustomIndex = b.firstRecord;
    instance.mask = mask;
    instance.instanceShaderBindingTableRecordOffset = flags;
    instance.flags = VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR;   // the data mixes winding orders
    instance.accelerationStructureReference = b.address;
    mInstances.push_back(instance);
}

void RayScene::AddMan(const ManPose& pose, const Mat4& world, uint8_t mask) {
    if (!mReady || !pose.geometries || pose.vertexCount == 0) return;
    Device& device = GetDevice();
    const VkDeviceAddress uvs = device.BufferAddress(pose.uvBuffer), indices = device.BufferAddress(pose.indexBuffer);
    if (!uvs || !indices || !device.BufferAddress(pose.frameBuffer)) return;
    Man man;
    man.pose = pose;
    man.transform = ToTransform(world);
    man.mask = mask;
    man.firstRecord = (uint32_t)mManRecords.size();
    for (const Geometry& g : *pose.geometries) {
        if (g.indexCount < 3) continue;
        uint32_t slot = TextureSlot(g.texture), flags = 0;
        if (slot == UINT32_MAX) slot = 0, flags = kRecordNoTexture;
        if (g.cutOut) flags |= kRecordCutOut;   // (as Build makes his geometry: not opaque)
        const VkDeviceAddress first = indices + (VkDeviceAddress)g.firstIndex * sizeof(uint32_t);
        // (his positions: where Build poses him)
        mManRecords.push_back({(uint32_t)uvs, (uint32_t)(uvs >> 32), (uint32_t)first, (uint32_t)(first >> 32), slot, 2u, 0u,
                               flags, 0u, 0u, 3u, 0x3F800000u});   // (opacity 1.0)
    }
    if ((uint32_t)mManRecords.size() == man.firstRecord) return;
    mMen.push_back(man);
}

bool RayScene::Build() {
    Device& device = GetDevice();
    if (!mReady || mBuilt) return mBuilt;
    Slot& slot = mSlots[device.SlotIndex()];
    const VkDevice d = device.Handle();
    if (slot.frame != device.FrameSerial()) {   // the slot came round: its last frame is done on the card
        ReleaseSlot(slot);
        slot.men.used = slot.scratch.used = 0;
        vkResetDescriptorPool(d, slot.pool, 0);
        slot.set = VK_NULL_HANDLE;
        slot.frame = device.FrameSerial();
    }
    VkCommandBuffer cmd = device.BeginExternal();
    if (!cmd) return false;

    // 1. the men's vertices in their poses
    const uint32_t staticRecords = (uint32_t)mStaticRecords.size();
    std::vector<PendingBuild> builds = std::move(mPending);
    mPending.clear();
    std::vector<size_t> manBuild(mMen.size(), SIZE_MAX);
    bool posed = false;
    for (size_t i = 0; i < mMen.size(); ++i) {
        const Man& man = mMen[i];
        const ManPose& p = man.pose;
        uint32_t buffer = 0;
        VkDeviceSize offset = 0;
        const VkDeviceAddress target = TakeSlot(slot.men, (VkDeviceSize)p.vertexCount * 12, 256, kMenUsage, buffer, offset);
        if (!target) continue;
        for (uint32_t r = man.firstRecord; r < (uint32_t)mManRecords.size(); ++r) {
            if (i + 1 < mMen.size() && r >= mMen[i + 1].firstRecord) break;
            mManRecords[r].positionLo = (uint32_t)target;
            mManRecords[r].positionHi = (uint32_t)(target >> 32);
        }
        if (!posed) vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, mPosePipeline);
        posed = true;
        const VkDeviceAddress frames = device.BufferAddress(p.frameBuffer);
        PoseJob job{(uint32_t)frames, (uint32_t)(frames >> 32), (uint32_t)target, (uint32_t)(target >> 32),
                    p.vertexCount, p.frameA, p.frameB, p.frameC, p.frameD, p.lerp, p.oldLerp, p.oldWeight};
        vkCmdPushConstants(cmd, mPoseLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(job), &job);
        vkCmdDispatch(cmd, (p.vertexCount + 63) / 64, 1, 1);

        PendingBuild build;
        build.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR;
        std::vector<uint32_t> counts;
        const VkDeviceAddress indices = device.BufferAddress(p.indexBuffer);
        for (const Geometry& g : *p.geometries) {
            if (g.indexCount < 3) continue;
            VkAccelerationStructureGeometryKHR geometry{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
            geometry.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
            geometry.flags = g.cutOut ? 0 : VK_GEOMETRY_OPAQUE_BIT_KHR;
            auto& t = geometry.geometry.triangles;
            t.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
            t.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
            t.vertexData.deviceAddress = target;
            t.vertexStride = 12;
            t.maxVertex = p.vertexCount - 1;
            t.indexType = VK_INDEX_TYPE_UINT32;
            t.indexData.deviceAddress = indices;
            build.geometries.push_back(geometry);
            VkAccelerationStructureBuildRangeInfoKHR range{};
            range.primitiveCount = g.indexCount / 3;
            range.primitiveOffset = g.firstIndex * (uint32_t)sizeof(uint32_t);
            build.ranges.push_back(range);
            counts.push_back(range.primitiveCount);
        }
        VkAccelerationStructureBuildGeometryInfoKHR info{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
        info.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
        info.flags = build.flags;
        info.geometryCount = (uint32_t)build.geometries.size();
        info.pGeometries = build.geometries.data();
        VkAccelerationStructureBuildSizesInfoKHR sizes{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
        vkGetAccelerationStructureBuildSizesKHR(d, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &info, counts.data(), &sizes);
        if (!TakeSlot(slot.men, sizes.accelerationStructureSize, 256, kMenUsage, buffer, offset)) continue;
        build.handle = MakeStructure(buffer, offset, sizes.accelerationStructureSize, VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR);
        if (!build.handle) continue;
        slot.menHandles.push_back(build.handle);
        build.scratch = sizes.buildScratchSize;
        manBuild[i] = builds.size();
        builds.push_back(std::move(build));
    }
    if (posed)
        Barrier(cmd, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_SHADER_READ_BIT);

    // 2. the new models' structures and the men's, all in one go (each with its own scratch)
    if (!builds.empty()) {
        std::vector<VkAccelerationStructureBuildGeometryInfoKHR> infos;
        std::vector<const VkAccelerationStructureBuildRangeInfoKHR*> ranges;
        for (PendingBuild& b : builds) {
            uint32_t buffer = 0;
            VkDeviceSize offset = 0;
            const VkDeviceAddress scratch = TakeSlot(slot.scratch, b.scratch, mScratchAlign, kScratchUsage, buffer, offset);
            if (!scratch) continue;
            VkAccelerationStructureBuildGeometryInfoKHR info{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
            info.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
            info.flags = b.flags;
            info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
            info.dstAccelerationStructure = b.handle;
            info.geometryCount = (uint32_t)b.geometries.size();
            info.pGeometries = b.geometries.data();
            info.scratchData.deviceAddress = scratch;
            infos.push_back(info);
            ranges.push_back(b.ranges.data());
        }
        // (a scratch arena that grew in this loop: what was taken before is still a valid buffer until the slot
        // comes round, so the builds may read either)
        if (!infos.empty()) vkCmdBuildAccelerationStructuresKHR(cmd, (uint32_t)infos.size(), infos.data(), ranges.data());
        Barrier(cmd, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
                VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR);
    }

    // 3. the men as instances, their records after the models'
    for (size_t i = 0; i < mMen.size(); ++i) {
        if (manBuild[i] == SIZE_MAX) continue;
        VkAccelerationStructureDeviceAddressInfoKHR where{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR};
        where.accelerationStructure = builds[manBuild[i]].handle;
        VkAccelerationStructureInstanceKHR instance{};
        instance.transform = mMen[i].transform;
        instance.instanceCustomIndex = staticRecords + mMen[i].firstRecord;
        instance.mask = mMen[i].mask;
        instance.flags = VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR;
        instance.accelerationStructureReference = vkGetAccelerationStructureDeviceAddressKHR(d, &where);
        mInstances.push_back(instance);
    }

    // 4. the top level over this frame's instances
    const size_t count = mInstances.size();
    if (slot.instanceCapacity < std::max<size_t>(count, 1)) {
        if (slot.instanceBuffer) device.DeleteBuffer(slot.instanceBuffer);
        slot.instanceCapacity = std::max<size_t>(count + count / 2, 1024);
        slot.instanceBuffer = device.CreateMappedBuffer(
            VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
            slot.instanceCapacity * sizeof(VkAccelerationStructureInstanceKHR), &slot.instances);
        if (!slot.instanceBuffer) {
            slot.instanceCapacity = 0;
            return false;
        }
    }
    if (count) std::memcpy(slot.instances, mInstances.data(), count * sizeof(VkAccelerationStructureInstanceKHR));
    VkAccelerationStructureGeometryKHR geometry{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
    geometry.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
    geometry.geometry.instances.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
    geometry.geometry.instances.data.deviceAddress = device.BufferAddress(slot.instanceBuffer);
    VkAccelerationStructureBuildGeometryInfoKHR info{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
    info.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
    info.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
    info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
    info.geometryCount = 1;
    info.pGeometries = &geometry;
    if (slot.tlasCapacity < std::max<size_t>(count, 1) || !slot.tlas) {
        if (slot.tlas) vkDestroyAccelerationStructureKHR(d, slot.tlas, nullptr);   // its frame is done
        slot.tlas = VK_NULL_HANDLE;
        if (slot.tlasBuffer) device.DeleteBuffer(slot.tlasBuffer);
        slot.tlasCapacity = std::max<size_t>(count + count / 2, 1024);
        const uint32_t capacity = (uint32_t)slot.tlasCapacity;
        VkAccelerationStructureBuildSizesInfoKHR sizes{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
        vkGetAccelerationStructureBuildSizesKHR(d, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &info, &capacity, &sizes);
        slot.tlasBuffer = device.CreateBuffer(kStructureUsage, nullptr, (size_t)sizes.accelerationStructureSize);
        slot.tlasScratch = sizes.buildScratchSize;
        if (slot.tlasBuffer)
            slot.tlas = MakeStructure(slot.tlasBuffer, 0, sizes.accelerationStructureSize, VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR);
        if (!slot.tlas) {
            slot.tlasCapacity = 0;
            return false;
        }
    }
    {
        uint32_t buffer = 0;
        VkDeviceSize offset = 0;
        const VkDeviceAddress scratch = TakeSlot(slot.scratch, slot.tlasScratch, mScratchAlign, kScratchUsage, buffer, offset);
        if (!scratch) return false;
        info.dstAccelerationStructure = slot.tlas;
        info.scratchData.deviceAddress = scratch;
        VkAccelerationStructureBuildRangeInfoKHR range{};
        range.primitiveCount = (uint32_t)count;
        const VkAccelerationStructureBuildRangeInfoKHR* ranges = &range;
        vkCmdBuildAccelerationStructuresKHR(cmd, 1, &info, &ranges);
        Barrier(cmd, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
                VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR);
    }

    // 5. the records (the models', then the men's) and the set
    const size_t records = std::max<size_t>(staticRecords + mManRecords.size(), 1);
    if (slot.recordCapacity < records) {
        if (slot.recordBuffer) device.DeleteBuffer(slot.recordBuffer);
        slot.recordCapacity = records + records / 2 + 256;
        slot.recordBuffer = device.CreateMappedBuffer(VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, slot.recordCapacity * sizeof(Record),
                                                      &slot.records);
        if (!slot.recordBuffer) {
            slot.recordCapacity = 0;
            return false;
        }
    }
    auto* out = static_cast<Record*>(slot.records);
    if (staticRecords) std::memcpy(out, mStaticRecords.data(), staticRecords * sizeof(Record));
    if (!mManRecords.empty()) std::memcpy(out + staticRecords, mManRecords.data(), mManRecords.size() * sizeof(Record));

    VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    allocate.descriptorPool = slot.pool;
    allocate.descriptorSetCount = 1;
    allocate.pSetLayouts = &mSetLayout;
    if (vkAllocateDescriptorSets(d, &allocate, &slot.set) != VK_SUCCESS) {
        slot.set = VK_NULL_HANDLE;
        return false;
    }
    VkWriteDescriptorSetAccelerationStructureKHR structureWrite{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR};
    structureWrite.accelerationStructureCount = 1;
    structureWrite.pAccelerationStructures = &slot.tlas;
    VkDescriptorBufferInfo recordInfo{device.BufferHandle(slot.recordBuffer), 0, VK_WHOLE_SIZE};
    std::vector<VkDescriptorImageInfo> images;
    images.reserve(mTextureOf.size());
    std::vector<uint32_t> imageSlots;
    for (uint32_t i = 0; i < (uint32_t)mTextureOf.size(); ++i) {
        const VkImageView view = device.TextureView(mTextureOf[i]);
        if (!view) continue;   // gone (its geometry is not traced any more)
        images.push_back({device.TextureSampler(mTextureOf[i]), view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL});
        imageSlots.push_back(i);
    }
    std::vector<VkWriteDescriptorSet> writes;
    VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    w.dstSet = slot.set;
    w.descriptorCount = 1;
    w.dstBinding = 0;
    w.descriptorType = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
    w.pNext = &structureWrite;
    writes.push_back(w);
    w.pNext = nullptr;
    w.dstBinding = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    w.pBufferInfo = &recordInfo;
    writes.push_back(w);
    w.pBufferInfo = nullptr;
    w.dstBinding = 2;
    w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    for (size_t i = 0; i < images.size(); ++i) {   // runs of consecutive slots in one write each
        size_t end = i + 1;
        while (end < images.size() && imageSlots[end] == imageSlots[end - 1] + 1) ++end;
        w.dstArrayElement = imageSlots[i];
        w.descriptorCount = (uint32_t)(end - i);
        w.pImageInfo = &images[i];
        writes.push_back(w);
        i = end - 1;
    }
    vkUpdateDescriptorSets(d, (uint32_t)writes.size(), writes.data(), 0, nullptr);
    mBuilt = true;
    return true;
}

VkDescriptorSet RayScene::FrameSet() const {
    if (!mBuilt) return VK_NULL_HANDLE;
    const Slot& slot = mSlots[GetDevice().SlotIndex()];
    return slot.frame == GetDevice().FrameSerial() ? slot.set : VK_NULL_HANDLE;
}

}  // namespace reborn::vk
