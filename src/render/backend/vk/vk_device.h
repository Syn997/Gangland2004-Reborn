// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/backend/vk/vk_device.h - The Vulkan device, its frames and its textures (milestone S.3)
// =====================================================================================================
//  One per run, made by the app when it starts with --renderer vulkan (vk::GetDevice()). Vulkan 1.3 is
//  required (dynamic rendering, synchronization 2); without it the app keeps OpenGL.
//
//  A frame is drawn into an image of its own (RGBA8, the drawable's size), not straight into the window:
//
//      BeginFrame(w, h)    waits for the frame two before, clears the image black and starts drawing into it
//      ... draws ...       Commands() inside vkCmdBeginRendering; the viewport is flipped (negative height), so
//                          y points up as in OpenGL and the same shaders and matrices work unchanged
//      ReadFrame(...)      (screenshots, tests) copies the image out, waits, and lets the frame go on
//      Present(window)     takes a swap chain image, copies the frame into it and shows it
//
//  A BeginFrame without a Present before it (automated tests draw frames they never show) just submits the
//  previous frame. Two frames are in flight; what a frame needs only while the card reads it (vertices,
//  uniforms, descriptor sets, staging buffers, deleted textures) lives in its slot until the slot comes round
//  again. Texture uploads are recorded into the slot's upload commands, submitted just before its drawing.
// =====================================================================================================
#pragma once

#include "render/backend/vk/vk_api.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

struct SDL_Window;

namespace reborn::vk {

enum class TextureFormat { Rgba8, R8, Bc1, Bc2, Bc3 };   // Bc1..3 = DXT1 (with 1-bit alpha), DXT3, DXT5

/// One mip level's data as stored (block-compressed formats: their blocks).
struct TextureLevel {
    int width = 0, height = 0;
    const void* data = nullptr;
    size_t bytes = 0;
};

/// How a texture is read: what glTexParameter sets on OpenGL.
struct Sampling {
    bool repeat = false;      // GL_REPEAT, else clamped to the edge
    bool nearest = false;     // GL_NEAREST
    int maxLevel = 0;         // the last mip level read (GL_TEXTURE_MAX_LEVEL; 0: none, GL_LINEAR)
    float anisotropy = 1.f;   // GL_TEXTURE_MAX_ANISOTROPY
    bool operator==(const Sampling& o) const {
        return repeat == o.repeat && nearest == o.nearest && maxLevel == o.maxLevel && anisotropy == o.anisotropy;
    }
};

class Device {
public:
    bool Init(SDL_Window* window);
    void Shutdown();
    bool Ready() const { return mDevice != VK_NULL_HANDLE; }
    std::string Describe() const { return mDescription; }

    // ---- frames
    void BeginFrame(int width, int height);
    bool InFrame() const { return mRendering; }
    VkCommandBuffer Commands() const { return mSlots[mSlot].commands; }
    int FrameWidth() const { return mTargetWidth; }
    int FrameHeight() const { return mTargetHeight; }
    VkFormat FrameFormat() const { return VK_FORMAT_R8G8B8A8_UNORM; }
    VkFormat DepthFormat() const { return VK_FORMAT_D32_SFLOAT; }
    /// The 3D scene: from here the frame's draws also test and write the depth buffer (cleared to 1, the far end),
    /// the colour cleared to clearColor;
    /// EndScenePass goes back to drawing without one (the interface on top).
    void BeginScenePass(const float clearColor[4]);
    void EndScenePass();
    /// The depth format of the pass being recorded (VK_FORMAT_UNDEFINED outside the scene pass).
    VkFormat PassDepthFormat() const { return mScenePass || mDepthPass ? DepthFormat() : VK_FORMAT_UNDEFINED; }
    /// The colour format of the pass being recorded (VK_FORMAT_UNDEFINED in a depth pass: no colour).
    VkFormat PassColorFormat() const { return mDepthPass ? VK_FORMAT_UNDEFINED : FrameFormat(); }

    // ---- depth targets (the sun's shadow map): texture ids, read with a compare sampler as sampler2DShadow
    /// compare: read as sampler2DShadow (the shadow maps); else as the depth itself, nearest (the rain map's heights).
    uint32_t CreateDepthTarget(int width, int height, bool compare = true);
    bool IsDepthTarget(uint32_t id) const {
        auto it = mTextures.find(id);
        return it != mTextures.end() && it->second.depth;
    }
    /// Draws into the target, depth only, y up with rows as OpenGL's textures (row 0 = the bottom of the picture):
    /// cleared to 1 or, with copyFrom, starting from that target's depth (copyFrom = target: what it holds). Ends
    /// the frame's pass until EndDepthPass.
    void BeginDepthPass(uint32_t target, uint32_t copyFrom = 0);
    /// Back to the frame (drawn on where it was); the target can now be read.
    void EndDepthPass();
    /// Counts the passes begun: what a command buffer had bound is not assumed past a new one.
    uint64_t PassSerial() const { return mPassSerial; }
    /// Counts the frames begun: per-frame memory from an older one is not reused.
    uint64_t FrameSerial() const { return mFrameSerial; }
    void ReadFrame(int width, int height, std::vector<uint8_t>& rgba);
    void Present(SDL_Window* window);
    void WaitIdle();
    /// 0 off, 1 vsync, -1 adaptive (as SDL_GL_SetSwapInterval); false when the screen cannot do it.
    bool SetSwapInterval(int interval);

    // ---- per-frame memory: valid until the slot comes round again
    /// Host-visible vertex memory; buffer and offset to bind.
    void* AllocateVertices(size_t bytes, VkBuffer& buffer, VkDeviceSize& offset);
    /// Uniform memory (aligned for a uniform buffer binding).
    void* AllocateUniforms(size_t bytes, VkBuffer& buffer, VkDeviceSize& offset);
    VkDescriptorSet AllocateDescriptorSet(VkDescriptorSetLayout layout);

    // ---- textures (ids as gpu::Texture; 0 = none, read as opaque black like OpenGL's texture 0)
    uint32_t CreateTexture(TextureFormat format, int width, int height, const void* pixels);
    void UpdateTexture(uint32_t id, TextureFormat format, int width, int height, const void* pixels);
    /// New pixels for part of a texture (Rgba8 or R8, mip 0): w x h from x, y; `pixels` rows are rowPixels apart.
    void UpdateTextureRegion(uint32_t id, TextureFormat format, int x, int y, int w, int h, const void* pixels,
                             int rowPixels);
    void DeleteTexture(uint32_t id);
    VkImageView TextureView(uint32_t id) const;
    VkSampler LinearClampSampler() const { return mSampler; }
    /// What an unbound sampler2DShadow reads: a 1 x 1 depth image at the far end, with a compare sampler (lit).
    void ShadowDummy(VkImageView& view, VkSampler& sampler);
    /// A texture with its mip levels (the world's: DDS, the HD pack, Reborn's own levels), read as `sampling`.
    uint32_t CreateTextureLevels(TextureFormat format, const std::vector<TextureLevel>& levels, const Sampling& sampling);
    void SetSampling(uint32_t id, const Sampling& sampling);
    /// The sampler the texture is read with (cached per Sampling).
    VkSampler TextureSampler(uint32_t id);

    // ---- buffers that stay (models' vertices and indices): uploaded once, deleted after the frames using them
    /// With a texelFormat the buffer is also read as a texel buffer (BufferView; a samplerBuffer in the shaders).
    uint32_t CreateBuffer(VkBufferUsageFlags usage, const void* data, size_t bytes,
                          VkFormat texelFormat = VK_FORMAT_UNDEFINED);
    void DeleteBuffer(uint32_t id);
    VkBuffer BufferHandle(uint32_t id) const;
    VkBufferView BufferView(uint32_t id) const;
    /// The most elements a texel buffer may have (GL_MAX_TEXTURE_BUFFER_SIZE).
    uint32_t MaxTexelBufferElements() const { return mProperties.limits.maxTexelBufferElements; }

    VkDevice Handle() const { return mDevice; }
    /// The card reads DXT (BC1-3) itself (else the cache decodes them, as on OpenGL without S3TC).
    bool HasBc() const { return mHasBc; }

private:
    struct DeviceBuffer {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkBufferView view = VK_NULL_HANDLE;
    };
    struct Image {
        VkImage image = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        int width = 0, height = 0;
        bool depth = false;                                // a depth target (CreateDepthTarget)
        bool compare = false;                              // ... read with the compare sampler
        VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;   // a depth target's, as last recorded
    };
    struct HostBuffer {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        uint8_t* mapped = nullptr;
        VkDeviceSize size = 0, used = 0;
    };
    struct Slot {
        VkCommandPool pool = VK_NULL_HANDLE;
        VkCommandBuffer commands = VK_NULL_HANDLE, uploads = VK_NULL_HANDLE;
        VkFence done = VK_NULL_HANDLE;
        VkSemaphore acquired = VK_NULL_HANDLE;
        bool recordingCommands = false, recordingUploads = false;
        std::vector<HostBuffer> vertexChunks, uniformChunks, staging;
        std::vector<VkDescriptorPool> descriptorPools;
        size_t descriptorPool = 0;
        std::vector<Image> deadImages;
        std::vector<DeviceBuffer> deadBuffers;
    };

    bool CreateInstance(SDL_Window* window);
    bool PickPhysicalDevice();
    bool CreateDevice();
    bool CreateSwapchain(SDL_Window* window);
    void DestroySwapchain();
    void CreateTarget(int width, int height);
    void DestroyImage(Image& image);
    bool CreateHostBuffer(VkDeviceSize size, VkBufferUsageFlags usage, HostBuffer& out);
    void DestroyHostBuffer(HostBuffer& buffer);
    uint32_t MemoryType(uint32_t bits, VkMemoryPropertyFlags flags) const;
    Image MakeTexture(TextureFormat format, int width, int height, const void* pixels);
    Image MakeImage(TextureFormat format, const std::vector<TextureLevel>& levels);
    Image MakeDepthImage(int width, int height, VkImageUsageFlags usage);
    void DestroyBuffer(DeviceBuffer& buffer);
    VkCommandBuffer UploadCommands();
    void BeginCommands();
    void BeginRendering(bool clear);
    void EndRendering();
    /// Ends the slot's command buffers and submits them (waiting for / signalling the given semaphores).
    void Submit(VkSemaphore wait, VkSemaphore signal);
    /// The next slot: waits for its fence and frees what it held.
    void Advance();
    void ReleaseSlot(Slot& slot);
    /// Waits for the slot's last submission and frees what it held.
    void PrepareSlot(Slot& slot);
    void* AllocateFrom(std::vector<HostBuffer>& chunks, VkBufferUsageFlags usage, size_t bytes, VkDeviceSize align,
                       VkBuffer& buffer, VkDeviceSize& offset);

    VkInstance mInstance = VK_NULL_HANDLE;
    VkSurfaceKHR mSurface = VK_NULL_HANDLE;
    VkPhysicalDevice mPhysical = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties mProperties{};
    VkPhysicalDeviceMemoryProperties mMemory{};
    VkDevice mDevice = VK_NULL_HANDLE;
    VkQueue mQueue = VK_NULL_HANDLE;
    uint32_t mQueueFamily = 0;
    std::string mDescription;
    bool mHasBc = false;

    VkSwapchainKHR mSwapchain = VK_NULL_HANDLE;
    VkFormat mSwapchainFormat = VK_FORMAT_UNDEFINED;
    VkExtent2D mSwapchainExtent{};
    std::vector<VkImage> mSwapchainImages;
    std::vector<VkSemaphore> mRendered;   // one per swap chain image
    int mSwapInterval = 1;
    bool mSwapchainStale = false;
    std::vector<VkPresentModeKHR> mPresentModes;

    Image mTarget, mDepth;
    bool mScenePass = false, mDepthCleared = false, mColorClearPending = false;
    bool mDepthPass = false;
    uint32_t mDepthTarget = 0;
    VkSampler CompareSampler();
    void DepthLayout(Image& image, VkImageLayout to);
    float mClearColor[4] = {0.f, 0.f, 0.f, 1.f};
    uint64_t mPassSerial = 0, mFrameSerial = 0;
    Image mShadowDummy;
    VkSampler mShadowSampler = VK_NULL_HANDLE;
    int mTargetWidth = 0, mTargetHeight = 0;
    bool mRendering = false;

    static constexpr int kSlots = 2;
    Slot mSlots[kSlots];
    int mSlot = 0;

    VkSampler mSampler = VK_NULL_HANDLE;
    std::unordered_map<uint32_t, Image> mTextures;
    std::unordered_map<uint32_t, Sampling> mSamplingOf;   // textures from CreateTextureLevels
    std::vector<std::pair<Sampling, VkSampler>> mSamplers;
    std::unordered_map<uint32_t, DeviceBuffer> mBuffers;
    uint32_t mNextBuffer = 1;
    uint32_t mNextTexture = 1;
    Image mBlack;
};

/// The run's device (Ready() only with --renderer vulkan).
Device& GetDevice();

}  // namespace reborn::vk
