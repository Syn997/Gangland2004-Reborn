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
#include <functional>
#include <string>
#include <unordered_map>
#include <utility>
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
    /// The GPU stopped (VK_ERROR_DEVICE_LOST, or a submit failed): nothing more is drawn and the game quits.
    bool Lost() const { return mLost; }
    std::string Describe() const { return mDescription; }

    // ---- frames
    void BeginFrame(int width, int height);
    bool InFrame() const { return mRendering; }
    VkCommandBuffer Commands() const { return mSlots[mSlot].commands; }
    int FrameWidth() const { return mTargetWidth; }
    int FrameHeight() const { return mTargetHeight; }
    VkFormat FrameFormat() const { return VK_FORMAT_R8G8B8A8_UNORM; }
    VkFormat DepthFormat() const { return VK_FORMAT_D32_SFLOAT; }
    /// The 3D scene on the frame (the original look): from here the frame's draws also test and write a depth
    /// buffer (cleared to 1, the far end), the colour cleared to clearColor; `samples` > 1: multisampled, resolved
    /// into the frame. EndScenePass goes back to drawing without depth (the interface on top).
    void BeginScenePass(const float clearColor[4], int samples = 1);
    void EndScenePass();

    // ---- render targets (vk_targets.cpp): texture ids drawn into by a target pass, then read like textures. A
    // target pass draws y up with rows as OpenGL's render to texture (row 0 = the bottom of the picture).
    /// storage: also written by compute shaders (an upscaler's output, milestone S.4).
    uint32_t CreateColorTarget(int width, int height, VkFormat format, int samples = 1, bool nearest = false,
                               bool storage = false);
    /// compare: read as sampler2DShadow (the shadow maps); else as the depth itself, nearest (the rain map's heights).
    uint32_t CreateDepthTarget(int width, int height, bool compare = true, int samples = 1);
    /// `cubes` depth cubes read as samplerCubeArrayShadow; drawn one face (layer cube * 6 + face) at a time.
    uint32_t CreateDepthCubeArray(int size, int cubes);
    bool IsDepthTarget(uint32_t id) const {
        auto it = mTextures.find(id);
        return it != mTextures.end() && it->second.depth;
    }
    struct TargetPass {
        uint32_t color[2] = {0, 0};     // up to two colour targets (0: none)
        uint32_t resolve[2] = {0, 0};   // multisampled colour: the single-sample targets it resolves into
        uint32_t depth = 0;
        uint32_t depthResolve = 0;      // multisampled depth: resolved into this (sample 0, as OpenGL's blit)
        int depthLayer = -1;            // a layer of a depth cube array
        bool clearColor = false, clearDepth = false;
        float clear[4] = {0, 0, 0, 0};  // colour 0's (colour 1 is cleared to 0)
    };
    /// Ends the frame's pass (or another target pass) and draws into the targets until EndTargetPass.
    void BeginTargetPass(const TargetPass& pass);
    /// The targets can now be read; back to the frame (drawn on where it was).
    void EndTargetPass();
    bool InTargetPass() const { return mInTargetPass; }
    /// As glClear inside the pass being drawn: colour 0 to `color`, the others to 0, depth to 1.
    void ClearAttachments(const float color[4], bool clearColor, bool clearDepth);
    /// A colour target onto the frame (stretched to it), turned right side up.
    void BlitToFrame(uint32_t color);
    /// Depth only into a depth target: cleared to 1 or, with copyFrom, starting from that target's depth
    /// (copyFrom = target: what it holds). EndDepthPass = EndTargetPass.
    void BeginDepthPass(uint32_t target, uint32_t copyFrom = 0);
    void EndDepthPass() { EndTargetPass(); }

    /// What the pass being recorded draws into (the pipelines are made for it).
    struct PassFormats {
        uint32_t colorCount = 1;
        VkFormat color[2] = {VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_UNDEFINED};
        VkFormat depth = VK_FORMAT_UNDEFINED;
        VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
        // the frame's viewport is flipped (row 0 its top) and a target's is not: what faces the camera turns the
        // other way round in the target's coordinates
        bool flipped = true;
    };
    const PassFormats& Pass() const { return mPassFormats; }
    /// Counts the passes begun: what a command buffer had bound is not assumed past a new one.
    uint64_t PassSerial() const { return mPassSerial; }
    /// Counts the frames begun: per-frame memory from an older one is not reused.
    uint64_t FrameSerial() const { return mFrameSerial; }
    void ReadFrame(int width, int height, std::vector<uint8_t>& rgba);
    void Present(SDL_Window* window);
    void WaitIdle();
    /// No frame is recorded but uploads were (a test run's undrawn frame): they are submitted and the next slot is
    /// taken, so their staging memory is freed when this slot comes round again, as after a shown frame.
    void FinishUndrawnFrame();
    /// What the frame has recorded so far, done on the GPU; the frame goes on (draws next land on top). For the
    /// test runs' frame times, which are to include the GPU's work as OpenGL's glFinish does.
    void Finish();
    /// 0 off, 1 vsync, -1 adaptive (as SDL_GL_SetSwapInterval); false when the screen cannot do it.
    bool SetSwapInterval(int interval);

    // ---- per-frame memory: valid until the slot comes round again
    /// Host-visible vertex memory; buffer and offset to bind.
    void* AllocateVertices(size_t bytes, VkBuffer& buffer, VkDeviceSize& offset);
    /// Uniform memory (aligned for a uniform buffer binding).
    void* AllocateUniforms(size_t bytes, VkBuffer& buffer, VkDeviceSize& offset);
    VkDescriptorSet AllocateDescriptorSet(VkDescriptorSetLayout layout);
    /// The programs' set 1 when they trace no rays (nothing in it), and set 2: the material texture alone.
    VkDescriptorSetLayout EmptySetLayout() const { return mEmptySetLayout; }
    VkDescriptorSetLayout MaterialSetLayout() const { return mMaterialSetLayout; }
    /// The material set reading this view with this sampler: made once, kept while its textures live (a texture
    /// deleted or replaced: all are made anew, the old ones go when the frames that used them are done).
    VkDescriptorSet MaterialSet(VkImageView view, VkSampler sampler);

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
    VkInstance InstanceHandle() const { return mInstance; }
    VkPhysicalDevice PhysicalHandle() const { return mPhysical; }
    VkQueue Queue() const { return mQueue; }
    uint32_t QueueFamily() const { return mQueueFamily; }

    // ---- work others record into the frame (milestone S.4: the upscalers)
    struct ImageInfo {
        VkImage image = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        VkFormat format = VK_FORMAT_UNDEFINED;
        int width = 0, height = 0;
        VkImageUsageFlags usage = 0;
        VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
    };
    bool GetImage(uint32_t id, ImageInfo& out) const;
    /// The frame's command buffer outside any pass (the pass being drawn is finished).
    VkCommandBuffer BeginExternal();
    /// Moves a target to `layout` (waiting for what used it); SetLayout: others moved it there.
    void TransitionTexture(uint32_t id, VkImageLayout layout);
    void SetLayout(uint32_t id, VkImageLayout layout);
    /// The card reads DXT (BC1-3) itself (else the cache decodes them, as on OpenGL without S3TC).
    bool HasBc() const { return mHasBc; }
    /// Cube map arrays can be read (the lamps' shadows).
    bool HasCubeArrays() const { return mHasCubeArrays; }

    // ---- milestone S.5: ray tracing (render/backend/vk/vk_raytracing.h)
    /// The device was made with acceleration structures, ray queries and buffer addresses; then every buffer of
    /// CreateBuffer can be read by its address and built into an acceleration structure.
    bool HasRayQuery() const { return mHasRayQuery; }
    VkDeviceAddress BufferAddress(uint32_t id) const;
    VkDeviceSize BufferSize(uint32_t id) const;
    /// A buffer in memory the CPU writes (instances, geometry records): `mapped` points at it until DeleteBuffer.
    uint32_t CreateMappedBuffer(VkBufferUsageFlags usage, size_t bytes, void** mapped);
    const VkPhysicalDeviceProperties& Properties() const { return mProperties; }
    /// The frame slot being recorded (0 .. kSlots - 1): what a slot held is free again when it comes round.
    int SlotIndex() const { return mSlot; }
    static constexpr int kSlots = 2;
    static constexpr uint32_t kMaxMarks = 2048;   // timestamps per frame (REBORN_VK_PROFILE)

private:
    struct DeviceBuffer {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkBufferView view = VK_NULL_HANDLE;
        VkDeviceAddress address = 0;   // milestone S.5 (0: none)
        VkDeviceSize size = 0;
        VkFormat texelFormat = VK_FORMAT_UNDEFINED;
        bool spare = false;            // to mSpareLists when deleted, not freed
    };
    /// Memory for a buffer (device-local or mapped), with an address when the usage asks for one.
    bool AllocateBuffer(DeviceBuffer& out, VkBufferUsageFlags usage, size_t bytes, VkMemoryPropertyFlags flags);
    struct Image {
        VkImage image = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        int width = 0, height = 0;
        bool depth = false;                                // a depth target (CreateDepthTarget)
        bool compare = false;                              // ... read with the compare sampler
        VkFormat format = VK_FORMAT_UNDEFINED;
        VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
        uint32_t layers = 1;
        uint32_t levels = 1;
        std::vector<VkImageView> layerViews;               // one per layer (cube arrays: drawn a face at a time)
        VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;   // a depth target's, as last recorded
        VkImageUsageFlags usage = 0;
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
        std::vector<VkDescriptorPool> deadPools;   // material sets retired
        // REBORN_VK_PROFILE=1: the GPU's timestamps at the frame's passes, and what each began
        VkQueryPool queries = VK_NULL_HANDLE;
        std::vector<std::string> marks;
    };
    /// REBORN_VK_PROFILE=1: a timestamp for the GPU's time from here to the next mark, summed under label.
    void Mark(const char* label);
    void ReadMarks(Slot& slot);
    void ReportMarks();
    void RetireMaterialSets(VkImageView view);
    VkDescriptorSetLayout mEmptySetLayout = VK_NULL_HANDLE, mMaterialSetLayout = VK_NULL_HANDLE;
    struct ViewSampler {
        VkImageView view;
        VkSampler sampler;
        bool operator==(const ViewSampler& o) const { return view == o.view && sampler == o.sampler; }
    };
    struct ViewSamplerHash {
        size_t operator()(const ViewSampler& k) const {
            return std::hash<const void*>()((const void*)k.view) * 31u ^ std::hash<const void*>()((const void*)k.sampler);
        }
    };
    std::unordered_map<ViewSampler, VkDescriptorSet, ViewSamplerHash> mMaterialSets;
    std::unordered_map<VkImageView, int> mMaterialViews;   // the views the sets read
    std::vector<VkDescriptorPool> mMaterialPools;
    uint32_t mMaterialPoolUsed = 0;   // sets taken from the last pool
    uint64_t mMaterialRetired = 0;    // (counted for the profile)
    bool mProfile = false;
    bool mLost = false;
    SDL_Window* mWindow = nullptr;
    std::unordered_map<std::string, double> mMarkTotals;   // ms
    uint64_t mMarkedFrames = 0;
    double mSubmitMs = 0, mWaitMs = 0, mPresentMs = 0, mSlotWaitMs = 0, mAcquireMs = 0;   // the CPU's time in vkQueueSubmit and waiting for SubmitAndWait (profile)

    bool CreateInstance(SDL_Window* window);
    bool PickPhysicalDevice();
    /// The device with what the upscalers ask for and ray tracing; failing that, without the one, then the other.
    bool CreateDevice();
    /// One try; false: vkCreateDevice refused it.
    bool TryCreateDevice(bool withUpscalers, bool withRayTracing);
    bool LoadDeviceFunctions();
    bool CreateSwapchain(SDL_Window* window);
    void DestroySwapchain();
    void CreateTarget(int width, int height);
    void DestroyImage(Image& image);
    /// Mapped memory; inVideoMemory: the card's own where the CPU can write it (the BAR), for what the GPU reads
    /// every frame (uniforms, vertices); else, or where there is none, the PC's.
    bool CreateHostBuffer(VkDeviceSize size, VkBufferUsageFlags usage, HostBuffer& out, bool inVideoMemory = false);
    void DestroyHostBuffer(HostBuffer& buffer);
    /// What every frame uploads and drops again (staging memory, the lights' lists) is kept and taken again: giving
    /// memory back to the driver took 15-140 ms now and then.
    bool TakeStaging(VkDeviceSize size, HostBuffer& out);
    void KeepStaging(HostBuffer& buffer);
    std::vector<HostBuffer> mSpareStaging;
    std::vector<DeviceBuffer> mSpareLists;
    uint32_t MemoryType(uint32_t bits, VkMemoryPropertyFlags flags) const;
    Image MakeTexture(TextureFormat format, int width, int height, const void* pixels);
    Image MakeImage(TextureFormat format, const std::vector<TextureLevel>& levels);
    /// An image to draw into (vk_targets.cpp): 2D or a cube array, its views.
    Image MakeTargetImage(int width, int height, VkFormat format, bool depth, int samples, int layers, bool cube,
                          VkImageUsageFlags usage);
    /// Moves the image (all its layers) to `to`, waiting for what used it as it was.
    void Transition(Image& image, VkImageLayout to);
    void Hold(Image& image);
    void FinishTargetPass();
    void DestroyBuffer(DeviceBuffer& buffer);
    VkCommandBuffer UploadCommands();
    void BeginCommands();
    void BeginRendering(bool clear);
    void EndRendering();
    /// Ends the slot's command buffers and submits them (waiting for / signalling the given semaphores).
    void SubmitAndWait();   // the slot's commands so far, run and waited for (ReadFrame, Finish)
    void Submit(VkSemaphore wait, VkSemaphore signal);
    /// A call that should not fail did (result): logged; the device is lost: told once and the game quits.
    bool Check(VkResult result, const char* what);
    /// Waits for a slot's fence; false when the device is lost (nothing waited for).
    bool WaitFence(VkFence fence, double& ms);
    /// The next slot: waits for its fence and frees what it held.
    void Advance();
    void ReleaseSlot(Slot& slot);
    /// Waits for the slot's last submission and frees what it held.
    void PrepareSlot(Slot& slot);
    void* AllocateFrom(std::vector<HostBuffer>& chunks, VkBufferUsageFlags usage, size_t bytes, VkDeviceSize align,
                       VkBuffer& buffer, VkDeviceSize& offset);

    VkInstance mInstance = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT mMessenger = VK_NULL_HANDLE;   // REBORN_VK_VALIDATION: the layer's reports into the log
    VkSurfaceKHR mSurface = VK_NULL_HANDLE;
    VkPhysicalDevice mPhysical = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties mProperties{};
    VkPhysicalDeviceMemoryProperties mMemory{};
    VkDevice mDevice = VK_NULL_HANDLE;
    VkQueue mQueue = VK_NULL_HANDLE;
    uint32_t mQueueFamily = 0;
    std::string mDescription;
    bool mHasBc = false, mHasCubeArrays = false, mHasRayQuery = false;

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
    VkSampler CompareSampler();
    // target passes
    bool mInTargetPass = false;
    TargetPass mTargetPass;
    PassFormats mPassFormats;
    int mPassWidth = 0, mPassHeight = 0;
    // the frame's scene multisampled (the original look's smooth edges), resolved into mTarget
    Image mMsaaColor, mMsaaDepth;
    int mSceneSamples = 1;
    float mClearColor[4] = {0.f, 0.f, 0.f, 1.f};
    uint64_t mPassSerial = 0, mFrameSerial = 0;
    Image mShadowDummy;
    VkSampler mShadowSampler = VK_NULL_HANDLE;
    int mTargetWidth = 0, mTargetHeight = 0;
    bool mRendering = false;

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
