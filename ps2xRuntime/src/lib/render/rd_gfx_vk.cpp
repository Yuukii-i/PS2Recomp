// RDG2: Vulkan implementation of rdgfx:: interface.

#include "rd_gfx_vk.h"
#include "rd_enhance.h" // FEAT-ENH1
#include "rd_lamps.h" // FEAT-LAMP
#include "rd_emitters.h" // FEAT-T115
#include "rd_grass.h" // FEAT-GRASS
#include "rd_bounce.h" // FEAT-BOUNCE
#include "rd_scenery.h" // FEAT-SCN2
#include "../dev/free_cam.h" // FEAT-LAMP

#if defined(PS2X_HAS_SDL3)

#ifdef _WIN32 // PROBE-RDG4P
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include <SDL3/SDL.h>
#include <vulkan/vulkan.h>

#include <algorithm>
#include <array> // FEAT-T15
#include <atomic> // FEAT-PERFHUD
#include <chrono>
#include <cmath>
#include <condition_variable> // FEAT-T21
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream> // FEAT-T15
#include <memory>
#include <sstream> // FEAT-T32
#include <mutex> // FEAT-LIGHT1
#include <thread> // FEAT-WATER3e
#include <unordered_map>
#include <unordered_set> // FEAT-T15
#include <vector>

VkInstance ps2xSdlVkInstance();
VkPhysicalDevice ps2xSdlVkPhysicalDevice();
VkDevice ps2xSdlVkDevice();
bool ps2xSdlVkSamplerAnisotropy(); // FEAT-WATER4c
VkQueue ps2xSdlVkQueue();
uint32_t ps2xSdlVkQueueFamily();
VkFormat ps2xSdlVkSwapFormat();
uint32_t ps2xSdlVkFramesInFlight();
bool ps2xSdlVkBeginRdFrame(VkCommandBuffer *cb, VkImage *swapImage, uint32_t *w, uint32_t *h, uint32_t *frameIdx);
void ps2xSdlVkEndRdFrame();
double ps2xSdlVkLastBeginWaitMs(); // PROBE-RDG4P
VkImageView ps2xSdlVkCurrentSwapView();
bool ps2xSdlImGuiRecord(VkCommandBuffer cb, VkImage swapImage, VkImageView swapView, uint32_t w, uint32_t h);
extern int ps2xGfxGetAspectMode(); // FIX-P2
extern bool ps2xCsBlurWanted(); // FEAT-T222 (rd_view.cpp)
extern void ps2xLoadConfig(); // FEAT-T222
extern void ps2xSafeLog(const char *fmt, ...); // FEAT-ENH1: raw stderr is redirected to NUL
extern bool ps2xRdLookupTexMeta(uint32_t glId, uint64_t &outContentHash, uint32_t &outW, uint32_t &outH); // FEAT-T112
extern bool ps2xReadyLogEnabled(); // PROBE-T100
extern uint64_t ps2xReadyStageSeq(); // PROBE-T100
extern double ps2xReadySinceEntryMs(); // PROBE-T100
extern bool ps2xReadyIsLevel(); // PROBE-T102
extern void ps2xReadyLog(const char *stageOverride, const char *ev, const char *fmt, ...); // PROBE-T100
extern uint64_t ps2xSceneryStageSeq();
extern void ps2xSceneryNoteWaterDrawn(uint64_t stageSeq, uint64_t scnGen);
extern uint64_t ps2xLevelHoldCaptureSeq(); // FEAT-T108
extern const uint8_t *ps2xSdlLastFrameRgba(uint32_t &w, uint32_t &h, uint32_t &strideBytes); // FEAT-T108
extern "C" bool ps2xRdDrawProfIn3d(); // PROBE-FG5
extern "C" void ps2xRdDrawProfAddVk(int64_t stateBindTicks, int64_t uniformTicks, int64_t drawCallTicks,
                                    uint64_t nStateChanges, uint64_t nUniformUpdates, uint64_t nDraws); // PROBE-FG5
extern "C" void ps2xRdDrawProfAddFg6(uint64_t skippedState, uint64_t skippedUniform); // FEAT-FG6
extern "C" void ps2xRdDrawProfAddFg7Pc(uint64_t pcUpdates, uint64_t pcBytes); // PROBE-FG7
extern "C" void ps2xRdDrawProfAddFg8PcWord(uint32_t wordIdx, uint32_t oldVal, uint32_t newVal); // PROBE-FG8
extern "C" void ps2xRdDrawProfAddFg9Bind(int64_t pipeLookTicks, uint64_t pipeLookCnt, uint64_t pipeMissCnt,
                                         int64_t bindPipeTicks, uint64_t bindPipeCnt,
                                         int64_t bindDescTicks, uint64_t bindDescCnt,
                                         int64_t bindVbIbTicks, uint64_t bindVbIbCnt,
                                         int64_t dynStateTicks, uint64_t dynStateCnt,
                                         int64_t pushConstTicks, uint64_t pushConstCnt); // PROBE-FG9
// FIX-TV
extern void ps2xRdGetPresentSize(uint32_t &w, uint32_t &h);
static inline bool rdTvFxOn()
{
    static const bool s_on = []() {
        extern void ps2xLoadConfig();
        ps2xLoadConfig();
        const char *e = std::getenv("PS2X_RD_TVFX");
        return !(e && e[0] == '0');
    }();
    return s_on;
}
static inline bool fg6StateCacheEnabled() // FEAT-FG6
{
    static const bool s_on = []() {
        const char *e = std::getenv("PS2X_RD_STATECACHE");
        return e && e[0] == '1';
    }();
    return s_on;
}
static inline bool fg5ProfActive() // FEAT-FG6
{
    static const bool s_fg5On = []() {
        const char *e = std::getenv("PS2X_RD_DRAWPROF");
        return e && e[0] == '1';
    }();
    return s_fg5On && ps2xRdDrawProfIn3d();
}

// PROBE-V3B: Pause composite timing probe
namespace probe_v3b
{
    uint32_t n = 0;
    double aSum = 0.0, aMax = 0.0;
    double bSum = 0.0, bMax = 0.0;
    double cSum = 0.0, cMax = 0.0;
    double dSum = 0.0, dMax = 0.0;
    double eSum = 0.0, eMax = 0.0;
    double fSum = 0.0, fMax = 0.0;
    uint32_t waits = 0;
    double waitMs = 0.0;
    uint32_t allocs = 0;

    uint32_t cntQueueWait = 0, cntDevWait = 0, cntFenceWait = 0, cntMapMem = 0;
    double msQueueWait = 0.0, msDevWait = 0.0, msFenceWait = 0.0, msMapMem = 0.0;
    uint32_t cntAllocMem = 0, cntCrTex = 0;
    double msAllocMem = 0.0, msCrTex = 0.0;
    uint32_t cntAsyncUpload = 0; // FIX-V3D
} // PROBE-V3B

float ps2xLevelHoldOverlayAlpha(); // FEAT-T104
int ps2xToolGet(); // FEAT-T113

namespace rdgfx_vk
{
static std::atomic<int> s_cutoutDepthThresh{8}; // FEAT-T65: 0..96, default 8, 0 = off
namespace
{

// PROBE-T93: Vulkan memory allocation tracking
inline bool probeMemLogOn() // PROBE-T93
{
    static const bool s_on = []() {
        const char *e = std::getenv("PS2X_MEM_LOG");
        return e && e[0] == '1';
    }();
    return s_on;
}

struct ProbeVkMemInfo // PROBE-T93
{
    uint64_t bytes = 0;
    bool deviceLocal = false;
    const char *file = "";
};

struct ProbeVkSiteTotals // FIX-MEM2
{
    uint64_t bytes = 0;
    uint32_t count = 0;
    uint64_t devBytes = 0;
};

std::mutex s_probeVkMemMtx; // PROBE-T93
std::unordered_map<VkDeviceMemory, ProbeVkMemInfo> s_probeVkMemMap; // PROBE-T93
std::unordered_map<std::string, ProbeVkSiteTotals> s_probeVkSiteTotals; // FIX-MEM2

inline const char *probeBaseName(const char *path) // PROBE-T93
{
    if (!path)
        return "";
    const char *last = path;
    for (const char *p = path; *p; ++p)
    {
        if (*p == '/' || *p == '\\')
            last = p + 1;
    }
    return last;
}

VkResult probeVkAlloc(VkDevice dev, const VkMemoryAllocateInfo *pAllocInfo,
                      const VkAllocationCallbacks *pAlloc, VkDeviceMemory *pMem, const char *file) // PROBE-T93
{
    const VkResult res = vkAllocateMemory(dev, pAllocInfo, pAlloc, pMem);
    if (probeMemLogOn() && res == VK_SUCCESS && pAllocInfo && pMem && *pMem != VK_NULL_HANDLE)
    {
        static VkPhysicalDeviceMemoryProperties s_memProps{};
        static bool s_memPropsInit = false;
        bool devLocal = false;
        {
            std::lock_guard<std::mutex> lk(s_probeVkMemMtx);
            if (!s_memPropsInit)
            {
                VkPhysicalDevice pd = ps2xSdlVkPhysicalDevice();
                if (pd != VK_NULL_HANDLE)
                {
                    vkGetPhysicalDeviceMemoryProperties(pd, &s_memProps);
                    s_memPropsInit = true;
                }
            }
            if (s_memPropsInit && pAllocInfo->memoryTypeIndex < s_memProps.memoryTypeCount)
            {
                devLocal = (s_memProps.memoryTypes[pAllocInfo->memoryTypeIndex].propertyFlags &
                            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) != 0;
            }
            const char *site = probeBaseName(file); // FIX-MEM2
            const uint64_t allocBytes = static_cast<uint64_t>(pAllocInfo->allocationSize); // FIX-MEM2
            s_probeVkMemMap[*pMem] = ProbeVkMemInfo{
                allocBytes,
                devLocal,
                site}; // FIX-MEM2
            auto &siteTot = s_probeVkSiteTotals[site]; // FIX-MEM2
            siteTot.bytes += allocBytes; // FIX-MEM2
            ++siteTot.count; // FIX-MEM2
            if (devLocal) // FIX-MEM2
                siteTot.devBytes += allocBytes; // FIX-MEM2
        }
    }
    return res;
}

void probeVkFree(VkDevice dev, VkDeviceMemory mem, const VkAllocationCallbacks *pAlloc) // PROBE-T93
{
    if (probeMemLogOn() && mem != VK_NULL_HANDLE)
    {
        std::lock_guard<std::mutex> lk(s_probeVkMemMtx);
        auto it = s_probeVkMemMap.find(mem); // FIX-MEM2
        if (it != s_probeVkMemMap.end()) // FIX-MEM2
        {
            auto sit = s_probeVkSiteTotals.find(it->second.file); // FIX-MEM2
            if (sit != s_probeVkSiteTotals.end()) // FIX-MEM2
            {
                sit->second.bytes = (sit->second.bytes > it->second.bytes) ? (sit->second.bytes - it->second.bytes) : 0ull; // FIX-MEM2
                if (sit->second.count > 0u) // FIX-MEM2
                    --sit->second.count; // FIX-MEM2
                if (it->second.deviceLocal) // FIX-MEM2
                    sit->second.devBytes = (sit->second.devBytes > it->second.bytes) ? (sit->second.devBytes - it->second.bytes) : 0ull; // FIX-MEM2
                if (sit->second.count == 0u) // FIX-MEM2
                    s_probeVkSiteTotals.erase(sit); // FIX-MEM2
            }
            s_probeVkMemMap.erase(it); // FIX-MEM2
        }
    }
    vkFreeMemory(dev, mem, pAlloc);
}

#define PS2X_MEM2_STR_INNER(x) #x // FIX-MEM2
#define PS2X_MEM2_STR(x) PS2X_MEM2_STR_INNER(x) // FIX-MEM2
#define vkAllocateMemory(dev, pAi, pCb, pMem) probeVkAlloc((dev), (pAi), (pCb), (pMem), __FILE__ ":" PS2X_MEM2_STR(__LINE__)) // FIX-MEM2
#define vkFreeMemory(dev, mem, pCb) probeVkFree((dev), (mem), (pCb)) // PROBE-T93

VkResult probeVkCreateGraphicsPipelines(VkDevice dev, VkPipelineCache cache, uint32_t count,
                                        const VkGraphicsPipelineCreateInfo *pInfos,
                                        const VkAllocationCallbacks *pAlloc, VkPipeline *pPipes,
                                        const char *file, int line) // PROBE-T100
{
    const bool logOn = ps2xReadyLogEnabled();
    const auto t0 = logOn ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    const VkResult res = vkCreateGraphicsPipelines(dev, cache, count, pInfos, pAlloc, pPipes);
    if (logOn && res == VK_SUCCESS)
    {
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        const double sinceEntry = ps2xReadySinceEntryMs();
        if (ms > 2.0 && sinceEntry >= 0.0 && sinceEntry <= 10000.0)
        {
            ps2xReadyLog(nullptr, "pipe", "kind=gfx count=%u ms=%.2f loc=%s:%d",
                         count, ms, probeBaseName(file), line);
        }
    }
    return res;
}

VkResult probeVkCreateComputePipelines(VkDevice dev, VkPipelineCache cache, uint32_t count,
                                       const VkComputePipelineCreateInfo *pInfos,
                                       const VkAllocationCallbacks *pAlloc, VkPipeline *pPipes,
                                       const char *file, int line) // PROBE-T100
{
    const bool logOn = ps2xReadyLogEnabled();
    const auto t0 = logOn ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    const VkResult res = vkCreateComputePipelines(dev, cache, count, pInfos, pAlloc, pPipes);
    if (logOn && res == VK_SUCCESS)
    {
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        const double sinceEntry = ps2xReadySinceEntryMs();
        if (ms > 2.0 && sinceEntry >= 0.0 && sinceEntry <= 10000.0)
        {
            ps2xReadyLog(nullptr, "pipe", "kind=comp count=%u ms=%.2f loc=%s:%d",
                         count, ms, probeBaseName(file), line);
        }
    }
    return res;
}

#define vkCreateGraphicsPipelines(dev, cache, count, pInfos, pAlloc, pPipes) \
    probeVkCreateGraphicsPipelines((dev), (cache), (count), (pInfos), (pAlloc), (pPipes), __FILE__, __LINE__) // PROBE-T100
#define vkCreateComputePipelines(dev, cache, count, pInfos, pAlloc, pPipes) \
    probeVkCreateComputePipelines((dev), (cache), (count), (pInfos), (pAlloc), (pPipes), __FILE__, __LINE__) // PROBE-T100

struct PushConstants
{
    float uFlip[4];
    float uVpA[4];
    float uVpB[4];
    float uFbSize[2];
    float uVpZ[2];
    float uZBias;
    float uFixAlpha;
    int32_t uMode2d;
    int32_t uAtst;
    int32_t uAref;
    int32_t uAtInvert;
    int32_t uTex;
    int32_t uTfx;
    int32_t uTcc;
    int32_t uPalMode;
    int32_t uPalFallback;
    int32_t _pad0;
    float uFog[4]; // FIX-E1c
};
static_assert(sizeof(PushConstants) <= 128, "PushConstants must fit in 128 bytes");
static_assert(sizeof(PushConstants) == 128, "PushConstants must be 128 bytes"); // FIX-E1c

struct PipelineKey
{
    bool blendEnable = false;
    rdgfx::BlendFactor srcRgb = rdgfx::BlendFactor::One;
    rdgfx::BlendFactor dstRgb = rdgfx::BlendFactor::Zero;
    rdgfx::BlendFactor srcAlpha = rdgfx::BlendFactor::One;
    rdgfx::BlendFactor dstAlpha = rdgfx::BlendFactor::Zero;
    rdgfx::BlendEq eqRgb = rdgfx::BlendEq::Add;
    rdgfx::BlendEq eqAlpha = rdgfx::BlendEq::Add;
    uint8_t colorMask = 0x0Fu;
    bool depthTest = false;
    bool depthMask = true;
    rdgfx::DepthFunc depthFunc = rdgfx::DepthFunc::Lequal;
    bool cull = false;
    uint8_t samples = 1; // RDG2B

    uint64_t pack() const
    {
        uint64_t k = 0;
        k |= (blendEnable ? 1ull : 0ull);
        k |= (static_cast<uint64_t>(srcRgb) & 7ull) << 1;
        k |= (static_cast<uint64_t>(dstRgb) & 7ull) << 4;
        k |= (static_cast<uint64_t>(srcAlpha) & 7ull) << 7;
        k |= (static_cast<uint64_t>(dstAlpha) & 7ull) << 10;
        k |= (static_cast<uint64_t>(eqRgb) & 3ull) << 13;
        k |= (static_cast<uint64_t>(eqAlpha) & 3ull) << 15;
        k |= (static_cast<uint64_t>(colorMask) & 0xFull) << 17;
        k |= (depthTest ? 1ull : 0ull) << 21;
        k |= (depthMask ? 1ull : 0ull) << 22;
        k |= (static_cast<uint64_t>(depthFunc) & 3ull) << 23; // FIX-T221: 2 bits (23-24)
        k |= (cull ? 1ull : 0ull) << 25; // FIX-T221
        k |= (static_cast<uint64_t>(samples) & 0x7Full) << 26; // RDG2B // FIX-T221 (26-32)
        return k;
    }
};

struct SamplerKey
{
    rdgfx::TextureFilter minFilter = rdgfx::TextureFilter::Nearest;
    rdgfx::TextureFilter magFilter = rdgfx::TextureFilter::Nearest;
    rdgfx::TextureWrap wrapS = rdgfx::TextureWrap::Repeat;
    rdgfx::TextureWrap wrapT = rdgfx::TextureWrap::Repeat;

    uint32_t pack() const
    {
        uint32_t k = 0;
        k |= (static_cast<uint32_t>(minFilter) & 3u);
        k |= (static_cast<uint32_t>(magFilter) & 3u) << 2;
        k |= (static_cast<uint32_t>(wrapS) & 1u) << 4;
        k |= (static_cast<uint32_t>(wrapT) & 1u) << 5;
        return k;
    }
};

struct BufferCopy
{
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    void *mapped = nullptr;
};

struct PendingBufferWrite
{
    int offset = 0;
    int size = 0;
    std::shared_ptr<const uint8_t[]> data;
};

struct GpuBuffer
{
    int sizeBytes = 0;
    bool isIndex = false;
    std::vector<BufferCopy> copies;
    std::vector<std::vector<PendingBufferWrite>> pending;
};

struct GpuTexture
{
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    int width = 0;
    int height = 0;
    uint32_t mipLevels = 1;
    SamplerKey sampler;
    uint64_t memBytes = 0; // FIX-V3E
};

struct GarbageBuffer
{
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
};

// FIX-V3E: pool recycled texture images instead of create/alloc/destroy
struct PooledImage
{
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    uint32_t w = 0;
    uint32_t h = 0;
    uint32_t mips = 0;
    uint64_t bytes = 0;
    uint64_t lastUsedSerial = 0;
};

static inline uint64_t imagePoolKey(uint32_t w, uint32_t h, uint32_t mips)
{
    return (static_cast<uint64_t>(w) << 32) | (static_cast<uint64_t>(h) << 16) | (static_cast<uint64_t>(mips) & 0xFFFF);
}

struct GarbageTexture
{
    VkImageView view = VK_NULL_HANDLE;
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    uint32_t w = 0; // FIX-V3E
    uint32_t h = 0; // FIX-V3E
    uint32_t mips = 0; // FIX-V3E
    uint64_t bytes = 0; // FIX-V3E
};

// FIX-RDG3C / FIX-FG9
struct DescCacheKey
{
    uint32_t tex0 = 0;
    uint32_t tex1 = 0;
    uint32_t samp0 = 0;
    uint32_t samp1 = 0;
    uint64_t hash64 = 0; // FIX-FG9

    void computeHash() // FIX-FG9
    {
        uint64_t h1 = (static_cast<uint64_t>(tex0) << 32) | tex1;
        uint64_t h2 = (static_cast<uint64_t>(samp0) << 32) | samp1;
        h1 ^= h2 * 0x9e3779b97f4a7c15ull;
        h1 ^= h1 >> 30;
        h1 *= 0xbf58476d1ce4e5b9ull;
        h1 ^= h1 >> 27;
        hash64 = h1;
    }

    bool operator==(const DescCacheKey &o) const
    {
        return hash64 == o.hash64 && tex0 == o.tex0 && tex1 == o.tex1 && samp0 == o.samp0 && samp1 == o.samp1;
    }
};

struct DescCacheKeyHash
{
    size_t operator()(const DescCacheKey &k) const
    {
        return static_cast<size_t>(k.hash64); // FIX-FG9
    }
};

struct GpuVao
{
    uint32_t vbo = 0;
    uint32_t ebo = 0;
    VkDeviceSize vbOffset = 0;
};

// PERF-RDG4R: flat vector handle table with free-list (0 is always invalid).
template <typename T>
struct HandleTable
{
    struct Slot
    {
        bool alive = false;
        T value{};
    };
    std::vector<Slot> slots;
    std::vector<uint32_t> freeList;

    uint32_t allocate(T &&val)
    {
        uint32_t id = 0;
        if (!freeList.empty())
        {
            id = freeList.back();
            freeList.pop_back();
            slots[id].alive = true;
            slots[id].value = std::move(val);
        }
        else
        {
            if (slots.empty())
                slots.emplace_back(); // slot 0 reserved as invalid
            id = static_cast<uint32_t>(slots.size());
            slots.push_back(Slot{true, std::move(val)});
        }
        return id;
    }

    T *find(uint32_t id)
    {
        if (id == 0 || id >= slots.size() || !slots[id].alive)
            return nullptr;
        return &slots[id].value;
    }

    const T *find(uint32_t id) const
    {
        if (id == 0 || id >= slots.size() || !slots[id].alive)
            return nullptr;
        return &slots[id].value;
    }

    void erase(uint32_t id)
    {
        if (id == 0 || id >= slots.size() || !slots[id].alive)
            return;
        slots[id].alive = false;
        slots[id].value = T{};
        freeList.push_back(id);
    }
};

static std::atomic<bool> s_emitPickOn{false}; // FEAT-T112
static std::atomic<uint32_t> s_emitPickGen{0u}; // FEAT-T112
static std::atomic<bool> s_emitClickPending{false}; // FEAT-T112
static std::mutex s_emitMutex; // FEAT-T112
static float s_emitClickNormX = 0.0f; // FEAT-T112
static float s_emitClickNormY = 0.0f; // FEAT-T112
static std::string s_emitLastText; // FEAT-T112
static RdEmitClickInfo s_emitClickInfo{}; // FEAT-T115
static std::atomic<int> s_emitActiveCount{0}; // FEAT-T115
static std::atomic<int> s_emitCandidateCount{0}; // FEAT-T115

struct RdVkState
{
    bool initialized = false;
    bool shaderReady = false;

    VkDevice device = VK_NULL_HANDLE;
    VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t queueFamily = 0;
    uint32_t framesInFlight = 2;

    VkCommandPool uploadPool = VK_NULL_HANDLE;

    VkShaderModule vertModule = VK_NULL_HANDLE;
    VkShaderModule fragModule = VK_NULL_HANDLE;
    VkDescriptorSetLayout descSetLayout = VK_NULL_HANDLE;
    VkPipelineLayout pipelineLayout = VK_NULL_HANDLE;
    std::unordered_map<uint64_t, VkPipeline> pipelines;

    // FIX-RDG3C
    std::vector<std::vector<VkDescriptorPool>> descPools;
    std::vector<size_t> descPoolIdx;
    std::vector<std::unordered_map<DescCacheKey, VkDescriptorSet, DescCacheKeyHash>> descCaches;
    bool descAllocFailLogged = false;
    std::unordered_map<uint32_t, VkSampler> samplers;

    // Offscreen render targets
    uint32_t targetW = 0;
    uint32_t targetH = 0;
    uint32_t swapW = 0; // FIX-R2
    uint32_t swapH = 0; // FIX-R2
    VkImage colorImage = VK_NULL_HANDLE;
    VkDeviceMemory colorMem = VK_NULL_HANDLE;
    VkImageView colorView = VK_NULL_HANDLE;
    VkImageLayout colorLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    VkImage depthImage = VK_NULL_HANDLE;
    VkDeviceMemory depthMem = VK_NULL_HANDLE;
    VkImageView depthView = VK_NULL_HANDLE;
    VkImageLayout depthLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    // RDG2B: MSAA resolve target
    VkSampleCountFlagBits msaaSamples = VK_SAMPLE_COUNT_1_BIT;
    VkImage resolveImage = VK_NULL_HANDLE;
    VkDeviceMemory resolveMem = VK_NULL_HANDLE;
    VkImageView resolveView = VK_NULL_HANDLE;
    VkImageLayout resolveLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    // RDG2B: palette textures & overlay VBO
    std::vector<uint32_t> palTexIds;
    std::vector<std::vector<uint32_t>> palLastRgba;
    std::vector<bool> palHasData;
    uint32_t overlayVbo = 0;
    uint32_t overlayVertexCursor = 0;
    uint32_t classicTexId = 0; // FXC1
    int classicTexW = 0; // FXC1
    int classicTexH = 0; // FXC1

    // Frame state
    bool frameActive = false;
    bool inRenderPass = false;
    bool firstPassInFrame = true;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VkImage swapImage = VK_NULL_HANDLE;
    uint32_t curFrame = 0;

    // Dynamic render state
    PushConstants pc{};
    PipelineKey pipeKey{};
    VkPipeline boundPipeline = VK_NULL_HANDLE;
    int vpX = 0, vpY = 0, vpW = 0, vpH = 0;
    bool scissorTest = false;
    int scX = 0, scY = 0, scW = 0, scH = 0;
    uint32_t boundVbo = 0;
    uint32_t boundEbo = 0;
    uint32_t boundTex[2] = {0, 0};

    // PERF-RDG4R: dirty flags, cached resolved resources, and last-bound command-buffer state
    bool dirtyPipeline = true;
    bool dirtyViewport = true;
    bool dirtyScissor = true;
    bool dirtyTextures = true;
    bool dirtyPushConstants = true;
    bool dirtyVertexBuffer = true;
    bool dirtyIndexBuffer = true;

    VkPipeline cachedPipeline = VK_NULL_HANDLE;
    const GpuTexture *cachedTex[2] = {nullptr, nullptr};
    VkSampler cachedSampler[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
    uint32_t cachedEffTexId[2] = {0, 0};
    VkDescriptorSet cachedDescSet = VK_NULL_HANDLE;
    uint64_t lastPipePacked = 0; // FIX-FG9
    VkPipeline lastPipeHandle = VK_NULL_HANDLE; // FIX-FG9
    bool lastPipeValid = false; // FIX-FG9
    DescCacheKey lastDescKey{}; // FIX-FG9
    VkDescriptorSet lastDescCacheSet = VK_NULL_HANDLE; // FIX-FG9
    uint32_t lastDescCacheFrame = UINT32_MAX; // FIX-FG9

    VkDescriptorSet lastBoundDescSet = VK_NULL_HANDLE;
    bool lastPcValid = false;
    PushConstants lastPc{};
    int32_t curAtInvert = 0; // FIX-FG8
    bool curDrawCutoutOverride = false; // FEAT-T65
    bool lastPcHadCutoutOverride = false; // FEAT-T65
    bool lastVpValid = false;
    VkViewport lastVp{};
    bool lastScValid = false;
    VkRect2D lastSc{};
    VkBuffer lastBoundVb = VK_NULL_HANDLE;
    VkDeviceSize lastBoundVbOffset = 0;
    VkBuffer lastBoundIb = VK_NULL_HANDLE;
    VkIndexType lastBoundIbType = VK_INDEX_TYPE_MAX_ENUM;

    // FIX-RDG3C / PERF-RDG4R
    uint32_t boundVao = 0;
    HandleTable<GpuVao> vaos;

    // Resource tables
    HandleTable<GpuBuffer> vbos;
    HandleTable<GpuBuffer> ebos;

    HandleTable<GpuTexture> textures;
    uint32_t defaultWhiteTex = 0;
    uint32_t holdCopyTexId = 0; // FEAT-T108
    int holdCopyW = 0;
    int holdCopyH = 0;
    bool holdCopyValid = false;
    bool hasLastLiveVkFrame = false;
    bool lastPresentWasVk = false;
    uint64_t holdCaptureSeenSeq = 0;
    bool holdCaptureFromVkPending = false;
    bool holdCaptureFromCpuPending = false;
    std::vector<uint8_t> holdPendingCpuRgba;
    int holdPendingCpuW = 0;
    int holdPendingCpuH = 0;

    std::vector<std::vector<GarbageBuffer>> garbageBuffers;
    std::vector<std::vector<GarbageTexture>> garbageTextures;
    // FIX-V3M: garbage destruction backlog
    std::vector<GarbageBuffer> garbageBufBacklog;
    std::vector<GarbageTexture> garbageTexBacklog;
    size_t statBacklogMax = 0;
    std::vector<std::vector<VkCommandBuffer>> garbageCmds; // FIX-V3D
    std::vector<VkCommandBuffer> frameUploadCmd; // FIX-V3G
    std::vector<BufferCopy> stagingRings; // FIX-V3D
    std::vector<VkDeviceSize> stagingCursors; // FIX-V3D

    // FIX-TV
    uint32_t tvSnapTexId = 0u;
    int tvSnapW = 0;
    int tvSnapH = 0;
    bool tvSnapValid = false;
    bool tvSnapCapture = false;

    // Debug stats
    bool logEnabled = false;
    uint64_t statFrames = 0;
    uint64_t statDraws = 0;
    uint64_t totalBufBytes = 0;
    std::chrono::steady_clock::time_point lastLogTime{};

    // PROBE-RDG3B
    uint64_t statDrawIdx = 0;
    uint64_t statDrawArr = 0;
    uint64_t statNoFrame = 0;
    uint64_t statNoPass = 0;
    uint64_t statNoPipeline = 0;
    uint64_t statNoVb = 0;
    uint64_t statNoIb = 0;
    uint64_t statNoDesc = 0;
    uint64_t statZeroCount = 0;
    uint64_t statClears = 0;
    uint64_t statBinds = 0;
    uint64_t statTexCreated = 0;
    uint64_t statVbUpd = 0;
    uint64_t statUniformSets = 0;
    uint64_t statPassBegun = 0;
    bool firstDrawLogged = false;

    // FEAT-ENH2: transform of this frame's largest 3D draw (tracked only with a debug view)
    bool enhTrack = false;
    uint32_t enh3dCount = 0;
    uint64_t ready3dTris = 0; // PROBE-T100
    bool readySceneryInView = false; // PROBE-T102
    bool readyHasOverlay = false; // PROBE-T102
    float readyOverlayAlpha = 0.0f; // PROBE-T102
    uint8_t readyOverlayRgb[3] = {0, 0, 0}; // PROBE-T102
    bool readyOverlayTex = false; // PROBE-T102
    float enhFlip[4] = {};
    float enhVpA[4] = {};
    float enhVpB[4] = {};
    float enhFbSize[2] = {};
    float enhZBias = 0.0f;
    VkViewport enh3dViewport{};
    uint64_t enhHostFrame = 0; // FEAT-FSR1

    struct SeeThroughDraw // FEAT-T60: blended / non-depth-writing 3D draws replayed for water occlusion
    {
        PushConstants pc{};
        VkDescriptorSet descSet = VK_NULL_HANDLE;
        VkBuffer vb = VK_NULL_HANDLE;
        VkDeviceSize vbOffset = 0;
        VkBuffer ib = VK_NULL_HANDLE;
        VkIndexType idxType = VK_INDEX_TYPE_UINT16;
        VkViewport vp{};
        VkRect2D sc{};
        rdgfx::DepthFunc depthFunc = rdgfx::DepthFunc::Lequal;
        rdgfx::BlendFactor srcRgb = rdgfx::BlendFactor::SrcAlpha; // FEAT-T62
        rdgfx::BlendEq eqRgb = rdgfx::BlendEq::Add; // FEAT-T62
        bool cull = false;
        bool indexed = false;
        uint32_t first = 0;
        uint32_t count = 0;
        uint32_t firstInst = 0;
    };
    bool enhRecordSeeThrough = false; // FEAT-T60
    bool enhRecordAdditive = false; // FEAT-T111
    bool enhEmitPick = false; // FEAT-T112
    bool enhEmitRuntime = false; // FEAT-T115
    int enhCutoutThresh = 0; // FEAT-T65
    std::vector<SeeThroughDraw> seeThroughDraws; // FEAT-T60
    std::vector<SeeThroughDraw> additiveDraws; // FEAT-T62
    struct EmitDrawRecord // FEAT-T112
    {
        PushConstants pc{};
        VkViewport vp{};
        VkRect2D sc{};
        uint32_t texId = 0;
        uint32_t vboId = 0;
        VkDeviceSize vbOffset = 0;
        uint32_t eboId = 0;
        VkIndexType idxType = VK_INDEX_TYPE_UINT16;
        bool indexed = false;
        uint32_t first = 0;
        uint32_t count = 0;
        bool depthTest = false;
        bool depthMask = true;
        rdgfx::DepthFunc depthFunc = rdgfx::DepthFunc::Lequal;
        bool blendEnable = false;
        bool isAdditive = false;
        bool isScreenGeo = false;
    };
    std::vector<EmitDrawRecord> emitDraws; // FEAT-T112
    uint32_t stStatIncluded = 0; // FEAT-T62
    uint32_t stStatAdditive = 0;
    uint32_t stStatLowAlpha = 0;
    uint32_t stStatScreen = 0;
    uint32_t stStatZWrite = 0; // FEAT-T65

    struct DrawOrderEntry // PROBE-T63: 1-frame 3D draw order dump entry
    {
        uint32_t idx = 0;
        uint32_t verts = 0;
        bool blendEnable = false;
        rdgfx::BlendEq eqRgb = rdgfx::BlendEq::Add;
        rdgfx::BlendFactor srcRgb = rdgfx::BlendFactor::One;
        rdgfx::BlendFactor dstRgb = rdgfx::BlendFactor::Zero;
        bool depthTest = false;
        bool depthMask = true;
        rdgfx::DepthFunc depthFunc = rdgfx::DepthFunc::Lequal;
        int32_t uAtst = 1;
        int32_t uAref = 0;
        int32_t uAtInvert = 0;
        int32_t uTex = 0;
        int32_t uTcc = 0;
        float uFixAlpha = -1.0f;
        bool persp = false;
        int32_t cutoutThresh = 0; // FEAT-T65
        const char *t62Class = "opaque";
    };
    uint32_t probe3dDrawIdx = 0; // PROBE-T63
    bool probeDumpingThisFrame = false; // PROBE-T63
    int probeEnhanceMarkerIdx = -1; // PROBE-T63
    std::vector<DrawOrderEntry> probeDrawOrder; // PROBE-T63

    // PROBE-RDG4P
    int probeDrawDepth = 0;
    int probeTexDepth = 0;
    int64_t recStartQpc = 0;
    double curFrameWaitMs = 0.0;
    double curFrameRecMs = 0.0;
    int64_t curFrameDrawTicks = 0;
    int64_t curFrameTexTicks = 0;
    double curFrameEndMs = 0.0;
    uint64_t curFrameDraws = 0;
    uint64_t curFrameDescHits = 0;
    uint64_t curFrameDescMisses = 0;

    uint64_t winFrames = 0;
    double winWaitSumMs = 0.0, winWaitMaxMs = 0.0;
    double winRecSumMs = 0.0, winRecMaxMs = 0.0;
    double winDrawSumMs = 0.0, winDrawMaxMs = 0.0;
    double winTexSumMs = 0.0, winTexMaxMs = 0.0;
    double winEndSumMs = 0.0, winEndMaxMs = 0.0;
    uint64_t winDrawsSum = 0, winDrawsMax = 0;
    uint64_t winDescHitsSum = 0, winDescHitsMax = 0;
    uint64_t winDescMissesSum = 0, winDescMissesMax = 0;

    // FIX-V3E: texture image recycling pool
    std::unordered_multimap<uint64_t, PooledImage> imagePool;
    uint64_t poolTotalBytes = 0;
    uint64_t poolSerial = 0;
    uint64_t statTexPoolHit = 0;
    uint64_t statTexPoolMiss = 0;

    void destroyImagePool() // FIX-V3E
    {
        if (device == VK_NULL_HANDLE)
            return;
        for (auto &pair : imagePool)
        {
            PooledImage &pi = pair.second;
            if (pi.view != VK_NULL_HANDLE)
            {
                vkDestroyImageView(device, pi.view, nullptr);
                pi.view = VK_NULL_HANDLE;
            }
            if (pi.image != VK_NULL_HANDLE)
            {
                vkDestroyImage(device, pi.image, nullptr);
                pi.image = VK_NULL_HANDLE;
            }
            if (pi.memory != VK_NULL_HANDLE)
            {
                vkFreeMemory(device, pi.memory, nullptr);
                pi.memory = VK_NULL_HANDLE;
            }
        }
        imagePool.clear();
        poolTotalBytes = 0;
    }

    void drainGarbageBacklog() // FIX-V3M
    {
        if (device == VK_NULL_HANDLE)
            return;
        for (const auto &gb : garbageBufBacklog)
        {
            if (gb.buffer != VK_NULL_HANDLE)
                vkDestroyBuffer(device, gb.buffer, nullptr);
            if (gb.memory != VK_NULL_HANDLE)
                vkFreeMemory(device, gb.memory, nullptr);
        }
        garbageBufBacklog.clear();

        for (const auto &gt : garbageTexBacklog)
        {
            if (gt.view != VK_NULL_HANDLE)
                vkDestroyImageView(device, gt.view, nullptr);
            if (gt.image != VK_NULL_HANDLE)
                vkDestroyImage(device, gt.image, nullptr);
            if (gt.memory != VK_NULL_HANDLE)
                vkFreeMemory(device, gt.memory, nullptr);
        }
        garbageTexBacklog.clear();
    }

    ~RdVkState() // FIX-V3E
    {
        drainGarbageBacklog(); // FIX-V3M
        destroyImagePool();
    }
};

RdVkState s_vk;

// PROBE-RDG4P
inline int64_t probeQpcNow()
{
#ifdef _WIN32
    LARGE_INTEGER li{};
    QueryPerformanceCounter(&li);
    return static_cast<int64_t>(li.QuadPart);
#else
    return 0;
#endif
}

inline double probeQpcToMs(int64_t ticks)
{
#ifdef _WIN32
    static const double invFreqMs = []()
    {
        LARGE_INTEGER freq{};
        QueryPerformanceFrequency(&freq);
        return freq.QuadPart > 0 ? (1000.0 / static_cast<double>(freq.QuadPart)) : 0.0;
    }();
    return static_cast<double>(ticks) * invFreqMs;
#else
    (void)ticks;
    return 0.0;
#endif
}

struct ProbeDrawScope
{
    bool top = false;
    int64_t t0 = 0;
    ProbeDrawScope()
    {
        if (s_vk.logEnabled && s_vk.probeDrawDepth++ == 0)
        {
            top = true;
            t0 = probeQpcNow();
        }
    }
    ~ProbeDrawScope()
    {
        if (s_vk.logEnabled)
        {
            if (top)
                s_vk.curFrameDrawTicks += (probeQpcNow() - t0);
            --s_vk.probeDrawDepth;
        }
    }
};

struct ProbeTexScope
{
    bool top = false;
    int64_t t0 = 0;
    ProbeTexScope()
    {
        if (s_vk.logEnabled && s_vk.probeTexDepth++ == 0)
        {
            top = true;
            t0 = probeQpcNow();
        }
    }
    ~ProbeTexScope()
    {
        if (s_vk.logEnabled)
        {
            if (top)
                s_vk.curFrameTexTicks += (probeQpcNow() - t0);
            --s_vk.probeTexDepth;
        }
    }
};

uint32_t findMemoryType(uint32_t typeFilter, VkMemoryPropertyFlags props)
{
    VkPhysicalDeviceMemoryProperties memProps{};
    vkGetPhysicalDeviceMemoryProperties(s_vk.physicalDevice, &memProps);
    for (uint32_t i = 0; i < memProps.memoryTypeCount; ++i)
    {
        if ((typeFilter & (1u << i)) &&
            (memProps.memoryTypes[i].propertyFlags & props) == props)
        {
            return i;
        }
    }
    return UINT32_MAX;
}

void imageBarrier(VkCommandBuffer cmd,
                  VkImage image,
                  VkImageAspectFlags aspect,
                  uint32_t baseMip,
                  uint32_t mipCount,
                  VkPipelineStageFlags2 srcStage,
                  VkAccessFlags2 srcAccess,
                  VkPipelineStageFlags2 dstStage,
                  VkAccessFlags2 dstAccess,
                  VkImageLayout oldLayout,
                  VkImageLayout newLayout)
{
    ProbeTexScope texProbe; // PROBE-RDG4P
    VkImageMemoryBarrier2 barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    barrier.srcStageMask = srcStage;
    barrier.srcAccessMask = srcAccess;
    barrier.dstStageMask = dstStage;
    barrier.dstAccessMask = dstAccess;
    barrier.oldLayout = oldLayout;
    barrier.newLayout = newLayout;
    barrier.image = image;
    barrier.subresourceRange = {aspect, baseMip, mipCount, 0, 1};

    VkDependencyInfo dep{};
    dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dep.imageMemoryBarrierCount = 1;
    dep.pImageMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(cmd, &dep);
}

VkCommandBuffer beginOneTimeCmd()
{
    VkCommandBufferAllocateInfo ai{};
    ai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    ai.commandPool = s_vk.uploadPool;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;

    VkCommandBuffer cmd = VK_NULL_HANDLE;
    if (vkAllocateCommandBuffers(s_vk.device, &ai, &cmd) != VK_SUCCESS)
        return VK_NULL_HANDLE;

    VkCommandBufferBeginInfo bi{};
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cmd, &bi);
    return cmd;
}

void endOneTimeCmd(VkCommandBuffer cmd)
{
    if (cmd == VK_NULL_HANDLE)
        return;
    vkEndCommandBuffer(cmd);
    VkSubmitInfo si{};
    si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd;
    vkQueueSubmit(s_vk.queue, 1, &si, VK_NULL_HANDLE);
    const auto t_w0 = std::chrono::steady_clock::now(); // PROBE-V3B
    vkQueueWaitIdle(s_vk.queue);
    const auto t_w1 = std::chrono::steady_clock::now(); // PROBE-V3B
    const double ms = std::chrono::duration<double, std::milli>(t_w1 - t_w0).count(); // PROBE-V3B
    probe_v3b::cntQueueWait++; // PROBE-V3B
    probe_v3b::msQueueWait += ms; // PROBE-V3B
    probe_v3b::waits++; // PROBE-V3B
    probe_v3b::waitMs += ms; // PROBE-V3B
    vkFreeCommandBuffers(s_vk.device, s_vk.uploadPool, 1, &cmd);
}

void endOneTimeCmdAsync(VkCommandBuffer cmd) // FIX-V3D
{
    if (cmd == VK_NULL_HANDLE)
        return;
    vkEndCommandBuffer(cmd);
    VkSubmitInfo si{};
    si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd;
    vkQueueSubmit(s_vk.queue, 1, &si, VK_NULL_HANDLE);
    probe_v3b::cntAsyncUpload++; // FIX-V3D
    s_vk.garbageCmds[s_vk.curFrame].push_back(cmd);
}

VkCommandBuffer beginUploadCmdBatched() // FIX-V3G
{
    if (!s_vk.frameActive)
        return beginOneTimeCmd();

    const uint32_t f = s_vk.curFrame;
    if (f < s_vk.frameUploadCmd.size() && s_vk.frameUploadCmd[f] != VK_NULL_HANDLE)
        return s_vk.frameUploadCmd[f];

    VkCommandBufferAllocateInfo ai{};
    ai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    ai.commandPool = s_vk.uploadPool;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;

    VkCommandBuffer cmd = VK_NULL_HANDLE;
    if (vkAllocateCommandBuffers(s_vk.device, &ai, &cmd) != VK_SUCCESS)
        return beginOneTimeCmd();

    VkCommandBufferBeginInfo bi{};
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (vkBeginCommandBuffer(cmd, &bi) != VK_SUCCESS)
    {
        vkFreeCommandBuffers(s_vk.device, s_vk.uploadPool, 1, &cmd);
        return beginOneTimeCmd();
    }

    if (f < s_vk.frameUploadCmd.size())
        s_vk.frameUploadCmd[f] = cmd;
    return cmd;
}

void endUploadCmdBatched(VkCommandBuffer cmd) // FIX-V3G
{
    if (cmd == VK_NULL_HANDLE)
        return;
    if (s_vk.frameActive && s_vk.curFrame < s_vk.frameUploadCmd.size() && cmd == s_vk.frameUploadCmd[s_vk.curFrame])
        return; // Keep open for batching across the frame
    endOneTimeCmd(cmd);
}

std::vector<uint8_t> readBinaryFile(const std::filesystem::path &path)
{
    FILE *fp = std::fopen(path.string().c_str(), "rb");
    if (!fp)
        return {};
    std::fseek(fp, 0, SEEK_END);
    long sz = std::ftell(fp);
    std::fseek(fp, 0, SEEK_SET);
    if (sz <= 0)
    {
        std::fclose(fp);
        return {};
    }
    std::vector<uint8_t> buf(static_cast<size_t>(sz));
    size_t n = std::fread(buf.data(), 1, buf.size(), fp);
    std::fclose(fp);
    if (n != buf.size())
        return {};
    return buf;
}

VkShaderModule createShaderModuleFromFile(const std::filesystem::path &path)
{
    auto bytes = readBinaryFile(path);
    if (bytes.empty() || (bytes.size() % 4) != 0)
        return VK_NULL_HANDLE;
    VkShaderModuleCreateInfo ci{};
    ci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    ci.codeSize = bytes.size();
    ci.pCode = reinterpret_cast<const uint32_t *>(bytes.data());
    VkShaderModule mod = VK_NULL_HANDLE;
    if (vkCreateShaderModule(s_vk.device, &ci, nullptr, &mod) != VK_SUCCESS)
        return VK_NULL_HANDLE;
    return mod;
}

std::filesystem::path getExeDir()
{
    const char *base = SDL_GetBasePath();
    if (base && base[0] != '\0')
        return std::filesystem::path(base);
    return std::filesystem::current_path();
}

void enhanceDestroyTargets(); // FEAT-ENH1 (rd_enhance_vk.inc)
void sceneryDestroy(); // FEAT-SCN2 (rd_scenery_vk.inc)
void reliefDestroy(); // FEAT-RELIEF (rd_relief_vk.inc)
void dofDestroy(); // FEAT-DOF1 (rd_dof_vk.inc)
void csBlurDestroy(); // FEAT-T222 (rd_csblur_vk.inc)
void waterDestroy(); // FEAT-WATER1 (rd_water_vk.inc)
bool waterCopyShoreGrid(float outBounds[4], uint32_t &outSize, std::vector<float> &outDist); // FEAT-T14 FEAT-T15 (rd_water_vk.inc)
void enhanceVerifyCollect(uint32_t frameIdx); // PROBE-ENH1

enum PerfTsSlot // FEAT-PERFHUD
{
    kPerfTsFrame0 = 0,
    kPerfTsFrame1 = 1,
    kPerfTsFx0 = 2,
    kPerfTsFx1 = 3,
    kPerfTsBloom0 = 4,
    kPerfTsBloom1 = 5,
    kPerfTsShadow0 = 6,
    kPerfTsShadow1 = 7,
    kPerfTsDof0 = 8, // FEAT-DOF1
    kPerfTsDof1 = 9, // FEAT-DOF1
    kPerfTsWater0 = 10, // FEAT-WATER2b
    kPerfTsWater1 = 11, // FEAT-WATER2b
    kPerfTsFog0 = 12, // FEAT-T8
    kPerfTsFog1 = 13, // FEAT-T8
    kPerfTsWaterSetup0 = 14, // FEAT-T68
    kPerfTsWaterSetup1 = 15, // FEAT-T68
    kPerfTsWaterRipple0 = 16, // FEAT-T68
    kPerfTsWaterRipple1 = 17, // FEAT-T68
    kPerfTsWaterFoam0 = 18, // FEAT-T68
    kPerfTsWaterFoam1 = 19, // FEAT-T68
    kPerfTsWaterSeeThrough0 = 20, // FEAT-T68
    kPerfTsWaterSeeThrough1 = 21, // FEAT-T68
    kPerfTsWaterSurf0 = 22, // FEAT-T68
    kPerfTsWaterSurf1 = 23, // FEAT-T68
    kPerfTsWaterSplash0 = 24, // FEAT-T68
    kPerfTsWaterSplash1 = 25, // FEAT-T68
    kPerfTsCount = 26
};

struct PerfHudState // FEAT-PERFHUD
{
    std::atomic<bool> enabled{[]() {
        const char *e = std::getenv("PS2X_PERFHUD");
        return e && (e[0] == '1' || std::strcmp(e, "true") == 0);
    }()};
    std::mutex mtx;
    bool queriesInit = false;
    bool gpuNa = false;
    float timestampPeriod = 0.0f;
    uint64_t tsMask = 0;
    std::vector<VkQueryPool> pools;
    std::vector<bool> frameWritten;
    bool curFrameActive = false;

    struct PresentSample
    {
        double tSec = 0.0;
        float dtMs = 0.0f;
        bool had3d = false;
    };
    static constexpr int kMaxHist = 512;
    PresentSample hist[kMaxHist]{};
    int histHead = 0;
    int histCount = 0;

    bool hasLastPresent = false;
    std::chrono::steady_clock::time_point lastPresentTp{};
    std::chrono::steady_clock::time_point t0{};
    std::chrono::steady_clock::time_point lastStatsTp{};
    std::chrono::steady_clock::time_point lastLogTp{};
    bool hasStatsTp = false;
    bool hasLogTp = false;

    float lastGpuFrameMs = 0.0f;
    float lastGpuFxMs = 0.0f;
    float lastGpuBloomMs = 0.0f;
    float lastGpuShadowMs = 0.0f;
    float lastGpuDofMs = 0.0f; // FEAT-DOF1
    float lastGpuWaterMs = 0.0f; // FEAT-WATER2b
    float lastGpuFogMs = 0.0f; // FEAT-T8
    bool lastGpuValid = false;
    int lastGrassBlades = 0; // FEAT-GRASS

    struct WaterPerfPublished // FEAT-T68
    {
        bool valid = false;
        float totalMs = 0.0f;
        float setupMs = 0.0f;
        float rippleMs = 0.0f;
        float foamMs = 0.0f;
        float seeThroughMs = 0.0f;
        float surfMs = 0.0f;
        float splashMs = 0.0f;
        float otherMs = 0.0f;
        float idlePct = 0.0f;
        uint32_t gridVerts = 0u;
        uint32_t gridTris = 0u;
        uint32_t resW = 0u;
        uint32_t resH = 0u;
    };
    uint32_t waterAccSamples = 0u;
    double waterAccTotalMs = 0.0;
    double waterAccSetupMs = 0.0;
    double waterAccRippleMs = 0.0;
    double waterAccFoamMs = 0.0;
    double waterAccSeeThroughMs = 0.0;
    double waterAccSurfMs = 0.0;
    double waterAccSplashMs = 0.0;
    uint32_t waterSimFrames = 0u;
    uint32_t waterIdleFrames = 0u;
    uint32_t curWaterGridVerts = 0u;
    uint32_t curWaterGridTris = 0u;
    uint32_t curWaterResW = 0u;
    uint32_t curWaterResH = 0u;
    WaterPerfPublished publishedWater{};

    RdPerfHudData published{};
} s_perf;

void perfHudDestroyQueries() // FEAT-PERFHUD
{
    if (s_vk.device != VK_NULL_HANDLE)
    {
        for (VkQueryPool p : s_perf.pools)
        {
            if (p != VK_NULL_HANDLE)
                vkDestroyQueryPool(s_vk.device, p, nullptr);
        }
    }
    s_perf.pools.clear();
    s_perf.frameWritten.clear();
    s_perf.queriesInit = false;
    s_perf.curFrameActive = false;
}

bool perfHudEnsureQueries() // FEAT-PERFHUD
{
    if (s_perf.queriesInit)
        return !s_perf.gpuNa;
    s_perf.queriesInit = true;
    if (s_vk.device == VK_NULL_HANDLE || s_vk.physicalDevice == VK_NULL_HANDLE)
    {
        s_perf.gpuNa = true;
        return false;
    }
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(s_vk.physicalDevice, &props);
    uint32_t qfCount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(s_vk.physicalDevice, &qfCount, nullptr);
    std::vector<VkQueueFamilyProperties> qfs(qfCount);
    if (qfCount > 0)
        vkGetPhysicalDeviceQueueFamilyProperties(s_vk.physicalDevice, &qfCount, qfs.data());
    const uint32_t qf = ps2xSdlVkQueueFamily();
    const uint32_t validBits = (qf < qfCount) ? qfs[qf].timestampValidBits : 0u;
    if (validBits == 0u || props.limits.timestampPeriod <= 0.0f)
    {
        s_perf.gpuNa = true;
        return false;
    }
    s_perf.gpuNa = false;
    s_perf.timestampPeriod = props.limits.timestampPeriod;
    s_perf.tsMask = (validBits >= 64u) ? ~0ULL : ((1ULL << validBits) - 1ULL);
    s_perf.pools.assign(s_vk.framesInFlight, VK_NULL_HANDLE);
    s_perf.frameWritten.assign(s_vk.framesInFlight, false);
    for (uint32_t i = 0; i < s_vk.framesInFlight; ++i)
    {
        VkQueryPoolCreateInfo qci{};
        qci.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
        qci.queryType = VK_QUERY_TYPE_TIMESTAMP;
        qci.queryCount = kPerfTsCount;
        if (vkCreateQueryPool(s_vk.device, &qci, nullptr, &s_perf.pools[i]) != VK_SUCCESS)
        {
            perfHudDestroyQueries();
            s_perf.gpuNa = true;
            s_perf.queriesInit = true;
            return false;
        }
    }
    return true;
}

void perfHudBeginFrame(uint32_t frameIdx, VkCommandBuffer cmd) // FEAT-PERFHUD
{
    s_perf.curFrameActive = false;
    if (!s_perf.enabled.load(std::memory_order_relaxed))
        return;
    if (!perfHudEnsureQueries() || frameIdx >= s_perf.pools.size() || s_perf.pools[frameIdx] == VK_NULL_HANDLE)
        return;

    if (s_perf.frameWritten[frameIdx])
    {
        uint64_t raw[kPerfTsCount][2]{};
        const VkResult res = vkGetQueryPoolResults(
            s_vk.device, s_perf.pools[frameIdx], 0, kPerfTsCount,
            sizeof(raw), raw, sizeof(uint64_t) * 2u,
            VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WITH_AVAILABILITY_BIT);
        if (res == VK_SUCCESS || res == VK_NOT_READY)
        {
            auto pairMs = [&](int a, int b, bool &ok) -> float {
                if (raw[a][1] == 0 || raw[b][1] == 0)
                {
                    ok = false;
                    return 0.0f;
                }
                ok = true;
                const uint64_t delta = (raw[b][0] - raw[a][0]) & s_perf.tsMask;
                return static_cast<float>(static_cast<double>(delta) * static_cast<double>(s_perf.timestampPeriod) * 1e-6);
            };
            bool frameOk = false, fxOk = false, bloomOk = false, shadowOk = false, dofOk = false, waterOk = false, fogOk = false;
            const float frameMs = pairMs(kPerfTsFrame0, kPerfTsFrame1, frameOk);
            const float fxMs = pairMs(kPerfTsFx0, kPerfTsFx1, fxOk);
            const float bloomMs = pairMs(kPerfTsBloom0, kPerfTsBloom1, bloomOk);
            const float shadowMs = pairMs(kPerfTsShadow0, kPerfTsShadow1, shadowOk);
            const float dofMs = pairMs(kPerfTsDof0, kPerfTsDof1, dofOk); // FEAT-DOF1
            const float waterMs = pairMs(kPerfTsWater0, kPerfTsWater1, waterOk); // FEAT-WATER2b
            const float fogMs = pairMs(kPerfTsFog0, kPerfTsFog1, fogOk); // FEAT-T8
            bool wSetupOk = false, wRippleOk = false, wFoamOk = false, wSeeThroughOk = false, wSurfOk = false, wSplashOk = false; // FEAT-T68
            const float wSetupMs = pairMs(kPerfTsWaterSetup0, kPerfTsWaterSetup1, wSetupOk);
            const float wRippleMs = pairMs(kPerfTsWaterRipple0, kPerfTsWaterRipple1, wRippleOk);
            const float wFoamMs = pairMs(kPerfTsWaterFoam0, kPerfTsWaterFoam1, wFoamOk);
            const float wSeeThroughMs = pairMs(kPerfTsWaterSeeThrough0, kPerfTsWaterSeeThrough1, wSeeThroughOk);
            const float wSurfMs = pairMs(kPerfTsWaterSurf0, kPerfTsWaterSurf1, wSurfOk);
            const float wSplashMs = pairMs(kPerfTsWaterSplash0, kPerfTsWaterSplash1, wSplashOk);
            if (frameOk)
            {
                std::lock_guard<std::mutex> lock(s_perf.mtx);
                s_perf.lastGpuFrameMs = frameMs;
                s_perf.lastGpuFxMs = fxOk ? fxMs : 0.0f;
                s_perf.lastGpuBloomMs = bloomOk ? bloomMs : 0.0f;
                s_perf.lastGpuShadowMs = shadowOk ? shadowMs : 0.0f;
                s_perf.lastGpuDofMs = dofOk ? dofMs : 0.0f; // FEAT-DOF1
                s_perf.lastGpuWaterMs = waterOk ? waterMs : 0.0f; // FEAT-WATER2b
                s_perf.lastGpuFogMs = fogOk ? fogMs : 0.0f; // FEAT-T8
                s_perf.lastGpuValid = true;
                if (waterOk) // FEAT-T68
                {
                    ++s_perf.waterAccSamples;
                    s_perf.waterAccTotalMs += static_cast<double>(waterMs);
                    s_perf.waterAccSetupMs += wSetupOk ? static_cast<double>(wSetupMs) : 0.0;
                    s_perf.waterAccRippleMs += wRippleOk ? static_cast<double>(wRippleMs) : 0.0;
                    s_perf.waterAccFoamMs += wFoamOk ? static_cast<double>(wFoamMs) : 0.0;
                    s_perf.waterAccSeeThroughMs += wSeeThroughOk ? static_cast<double>(wSeeThroughMs) : 0.0;
                    s_perf.waterAccSurfMs += wSurfOk ? static_cast<double>(wSurfMs) : 0.0;
                    s_perf.waterAccSplashMs += wSplashOk ? static_cast<double>(wSplashMs) : 0.0;
                }
            }
        }
    }

    vkCmdResetQueryPool(cmd, s_perf.pools[frameIdx], 0, kPerfTsCount);
    vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, s_perf.pools[frameIdx], kPerfTsFrame0);
    s_perf.frameWritten[frameIdx] = true;
    s_perf.curFrameActive = true;
}

void perfHudWriteTimestamp(VkPipelineStageFlagBits stage, PerfTsSlot slot) // FEAT-PERFHUD
{
    if (!s_perf.curFrameActive || s_vk.curFrame >= s_perf.pools.size())
        return;
    VkQueryPool pool = s_perf.pools[s_vk.curFrame];
    if (pool != VK_NULL_HANDLE)
        vkCmdWriteTimestamp(s_vk.cmd, stage, pool, static_cast<uint32_t>(slot));
}

void perfHudEndFrame(bool had3d) // FEAT-PERFHUD
{
    if (s_perf.curFrameActive)
    {
        perfHudWriteTimestamp(VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, kPerfTsFrame1);
        s_perf.curFrameActive = false;
    }
    if (!s_perf.enabled.load(std::memory_order_relaxed))
    {
        s_perf.hasLastPresent = false;
        s_perf.hasStatsTp = false;
        s_perf.hasLogTp = false;
        return;
    }

    const auto now = std::chrono::steady_clock::now();
    if (!s_perf.hasLastPresent)
    {
        s_perf.t0 = now;
        s_perf.lastPresentTp = now;
        s_perf.hasLastPresent = true;
        s_perf.lastStatsTp = now;
        s_perf.hasStatsTp = true;
        s_perf.lastLogTp = now;
        s_perf.hasLogTp = true;
        return;
    }
    const float dtMs = static_cast<float>(std::chrono::duration<double, std::milli>(now - s_perf.lastPresentTp).count());
    const double tSec = std::chrono::duration<double>(now - s_perf.t0).count();
    s_perf.lastPresentTp = now;

    s_perf.hist[s_perf.histHead] = {tSec, dtMs, had3d};
    s_perf.histHead = (s_perf.histHead + 1) % PerfHudState::kMaxHist;
    if (s_perf.histCount < PerfHudState::kMaxHist)
        ++s_perf.histCount;

    const double sinceStats = std::chrono::duration<double>(now - s_perf.lastStatsTp).count();
    if (!s_perf.hasStatsTp || sinceStats >= 0.25)
    {
        s_perf.lastStatsTp = now;
        s_perf.hasStatsTp = true;

        std::vector<float> winDt;
        winDt.reserve(static_cast<size_t>(s_perf.histCount));
        double sumDt = 0.0;
        float worstDt = 0.0f;
        int gameFrames = 0;
        double minT = tSec;

        const int oldest = (s_perf.histHead - s_perf.histCount + PerfHudState::kMaxHist) % PerfHudState::kMaxHist;
        for (int i = 0; i < s_perf.histCount; ++i)
        {
            const auto &smp = s_perf.hist[(oldest + i) % PerfHudState::kMaxHist];
            if (tSec - smp.tSec <= 2.0)
            {
                winDt.push_back(smp.dtMs);
                sumDt += smp.dtMs;
                if (smp.dtMs > worstDt)
                    worstDt = smp.dtMs;
                if (smp.had3d)
                    ++gameFrames;
                if (smp.tSec < minT)
                    minT = smp.tSec;
            }
        }

        RdPerfHudData next{};
        next.enabled = true;
        if (!winDt.empty())
        {
            next.avgMs = static_cast<float>(sumDt / static_cast<double>(winDt.size()));
            next.fps = (next.avgMs > 1e-4f) ? (1000.0f / next.avgMs) : 0.0f;
            next.worstMs = worstDt;
            std::sort(winDt.begin(), winDt.end(), std::greater<float>());
            const size_t kLow = std::max<size_t>(1u, winDt.size() / 100u);
            double lowSum = 0.0;
            for (size_t i = 0; i < kLow; ++i)
                lowSum += winDt[i];
            const float lowAvgMs = static_cast<float>(lowSum / static_cast<double>(kLow));
            next.low1Fps = (lowAvgMs > 1e-4f) ? (1000.0f / lowAvgMs) : 0.0f;
            const double spanSec = std::max(tSec - minT, static_cast<double>(next.avgMs) * 1e-3);
            next.hasGameFps = true;
            next.gameFps = (spanSec > 1e-4) ? static_cast<float>(static_cast<double>(gameFrames) / spanSec) : 0.0f;
        }

        const int graphN = std::min(s_perf.histCount, 200);
        next.frameTimeCount = graphN;
        const int gStart = (s_perf.histHead - graphN + PerfHudState::kMaxHist) % PerfHudState::kMaxHist;
        for (int i = 0; i < graphN; ++i)
            next.frameTimesMs[i] = s_perf.hist[(gStart + i) % PerfHudState::kMaxHist].dtMs;

        const RdLampSnapshot lampSnap = ps2xLampsSnapshot();
        next.lampCount = static_cast<int>(lampSnap.lamps.size());
        next.beamCount = static_cast<int>(lampSnap.beams.size());
        next.puffCount = static_cast<int>(lampSnap.puffs.size());

        {
            std::lock_guard<std::mutex> lock(s_perf.mtx);
            next.gpuNa = s_perf.gpuNa;
            next.gpuValid = !s_perf.gpuNa && s_perf.lastGpuValid;
            next.gpuFrameMs = s_perf.lastGpuFrameMs;
            next.gpuFxMs = s_perf.lastGpuFxMs;
            next.gpuBloomMs = s_perf.lastGpuBloomMs;
            next.gpuShadowMs = s_perf.lastGpuShadowMs;
            next.gpuDofMs = s_perf.lastGpuDofMs; // FEAT-DOF1
            next.gpuWaterMs = s_perf.lastGpuWaterMs; // FEAT-WATER2b
            next.gpuFogMs = s_perf.lastGpuFogMs; // FEAT-T8
            next.grassBladesDrawn = s_perf.lastGrassBlades; // FEAT-GRASS
            s_perf.published = next;

            if (s_perf.waterAccSamples > 0u) // FEAT-T68
            {
                const double invN = 1.0 / static_cast<double>(s_perf.waterAccSamples);
                auto &pw = s_perf.publishedWater;
                pw.valid = !s_perf.gpuNa && s_perf.lastGpuValid;
                pw.totalMs = static_cast<float>(s_perf.waterAccTotalMs * invN);
                pw.setupMs = static_cast<float>(s_perf.waterAccSetupMs * invN);
                pw.rippleMs = static_cast<float>(s_perf.waterAccRippleMs * invN);
                pw.foamMs = static_cast<float>(s_perf.waterAccFoamMs * invN);
                pw.seeThroughMs = static_cast<float>(s_perf.waterAccSeeThroughMs * invN);
                pw.surfMs = static_cast<float>(s_perf.waterAccSurfMs * invN);
                pw.splashMs = static_cast<float>(s_perf.waterAccSplashMs * invN);
                const float sumStages = pw.setupMs + pw.rippleMs + pw.foamMs + pw.seeThroughMs + pw.surfMs + pw.splashMs;
                pw.otherMs = std::max(0.0f, pw.totalMs - sumStages);
                pw.idlePct = (s_perf.waterSimFrames > 0u)
                                 ? (100.0f * static_cast<float>(s_perf.waterIdleFrames) / static_cast<float>(s_perf.waterSimFrames))
                                 : 0.0f;
                pw.gridVerts = s_perf.curWaterGridVerts;
                pw.gridTris = s_perf.curWaterGridTris;
                pw.resW = s_perf.curWaterResW;
                pw.resH = s_perf.curWaterResH;
            }
            else
            {
                s_perf.publishedWater.gridVerts = s_perf.curWaterGridVerts;
                s_perf.publishedWater.gridTris = s_perf.curWaterGridTris;
                s_perf.publishedWater.resW = s_perf.curWaterResW;
                s_perf.publishedWater.resH = s_perf.curWaterResH;
                if (s_perf.waterSimFrames > 0u)
                    s_perf.publishedWater.idlePct = 100.0f * static_cast<float>(s_perf.waterIdleFrames) / static_cast<float>(s_perf.waterSimFrames);
            }
        }

        const double sinceLog = std::chrono::duration<double>(now - s_perf.lastLogTp).count();
        if (!s_perf.hasLogTp || sinceLog >= 5.0)
        {
            s_perf.lastLogTp = now;
            s_perf.hasLogTp = true;
            PerfHudState::WaterPerfPublished wp{}; // FEAT-T68
            {
                std::lock_guard<std::mutex> lock(s_perf.mtx);
                wp = s_perf.publishedWater;
                s_perf.waterAccSamples = 0u;
                s_perf.waterAccTotalMs = 0.0;
                s_perf.waterAccSetupMs = 0.0;
                s_perf.waterAccRippleMs = 0.0;
                s_perf.waterAccFoamMs = 0.0;
                s_perf.waterAccSeeThroughMs = 0.0;
                s_perf.waterAccSurfMs = 0.0;
                s_perf.waterAccSplashMs = 0.0;
                s_perf.waterSimFrames = 0u;
                s_perf.waterIdleFrames = 0u;
            }
            if (next.gpuValid)
            {
                ps2xSafeLog("[perfhud] fps=%.1f worst=%.2f gpu=%.2f fx=%.2f bloom=%.2f shadow=%.2f dof=%.2f water=%.2f\n",
                            next.fps, next.worstMs, next.gpuFrameMs, next.gpuFxMs, next.gpuBloomMs, next.gpuShadowMs, next.gpuDofMs, next.gpuWaterMs);
                if (wp.valid) // FEAT-T68
                {
                    ps2xSafeLog("[waterperf] total=%.2f setup=%.2f ripple=%.2f foam=%.2f seethru=%.2f surf=%.2f splash=%.2f other=%.2f idle=%.0f%% verts=%u tris=%u res=%ux%u\n",
                                wp.totalMs, wp.setupMs, wp.rippleMs, wp.foamMs, wp.seeThroughMs, wp.surfMs, wp.splashMs, wp.otherMs,
                                wp.idlePct, wp.gridVerts, wp.gridTris, wp.resW, wp.resH);
                }
            }
            else
            {
                ps2xSafeLog("[perfhud] fps=%.1f worst=%.2f gpu=n/a fx=n/a bloom=n/a shadow=n/a dof=n/a water=n/a\n",
                            next.fps, next.worstMs);
                ps2xSafeLog("[waterperf] total=n/a idle=%.0f%% verts=%u tris=%u res=%ux%u\n",
                            wp.idlePct, wp.gridVerts, wp.gridTris, wp.resW, wp.resH);
            }
        }
    }
}

void destroyTargets()
{
    if (s_vk.device == VK_NULL_HANDLE)
        return;
    perfHudDestroyQueries(); // FEAT-PERFHUD
    enhanceDestroyTargets(); // FEAT-ENH1
    sceneryDestroy(); // FEAT-SCN2
    reliefDestroy(); // FEAT-RELIEF
    dofDestroy(); // FEAT-DOF1
    csBlurDestroy(); // FEAT-T222
    waterDestroy(); // FEAT-WATER1
    if (s_vk.colorView != VK_NULL_HANDLE)
    {
        vkDestroyImageView(s_vk.device, s_vk.colorView, nullptr);
        s_vk.colorView = VK_NULL_HANDLE;
    }
    if (s_vk.colorImage != VK_NULL_HANDLE)
    {
        vkDestroyImage(s_vk.device, s_vk.colorImage, nullptr);
        s_vk.colorImage = VK_NULL_HANDLE;
    }
    if (s_vk.colorMem != VK_NULL_HANDLE)
    {
        vkFreeMemory(s_vk.device, s_vk.colorMem, nullptr);
        s_vk.colorMem = VK_NULL_HANDLE;
    }
    if (s_vk.depthView != VK_NULL_HANDLE)
    {
        vkDestroyImageView(s_vk.device, s_vk.depthView, nullptr);
        s_vk.depthView = VK_NULL_HANDLE;
    }
    if (s_vk.depthImage != VK_NULL_HANDLE)
    {
        vkDestroyImage(s_vk.device, s_vk.depthImage, nullptr);
        s_vk.depthImage = VK_NULL_HANDLE;
    }
    if (s_vk.depthMem != VK_NULL_HANDLE)
    {
        vkFreeMemory(s_vk.device, s_vk.depthMem, nullptr);
        s_vk.depthMem = VK_NULL_HANDLE;
    }
    if (s_vk.resolveView != VK_NULL_HANDLE) // RDG2B
    {
        vkDestroyImageView(s_vk.device, s_vk.resolveView, nullptr);
        s_vk.resolveView = VK_NULL_HANDLE;
    }
    if (s_vk.resolveImage != VK_NULL_HANDLE) // RDG2B
    {
        vkDestroyImage(s_vk.device, s_vk.resolveImage, nullptr);
        s_vk.resolveImage = VK_NULL_HANDLE;
    }
    if (s_vk.resolveMem != VK_NULL_HANDLE) // RDG2B
    {
        vkFreeMemory(s_vk.device, s_vk.resolveMem, nullptr);
        s_vk.resolveMem = VK_NULL_HANDLE;
    }
    s_vk.colorLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    s_vk.depthLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    s_vk.resolveLayout = VK_IMAGE_LAYOUT_UNDEFINED; // RDG2B
    s_vk.targetW = 0;
    s_vk.targetH = 0;
    s_vk.swapW = 0; // FIX-R2
    s_vk.swapH = 0; // FIX-R2
}

bool createImageAndView(uint32_t w, uint32_t h, VkFormat fmt, VkSampleCountFlagBits samples, VkImageUsageFlags usage,
                        VkImageAspectFlags aspect, VkImage &outImg, VkDeviceMemory &outMem, VkImageView &outView)
{
    VkImageCreateInfo ici{};
    ici.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    ici.imageType = VK_IMAGE_TYPE_2D;
    ici.format = fmt;
    ici.extent = {w, h, 1};
    ici.mipLevels = 1;
    ici.arrayLayers = 1;
    ici.samples = samples; // RDG2B
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    ici.usage = usage;
    ici.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(s_vk.device, &ici, nullptr, &outImg) != VK_SUCCESS)
        return false;

    VkMemoryRequirements req{};
    vkGetImageMemoryRequirements(s_vk.device, outImg, &req);
    uint32_t memType = findMemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (memType == UINT32_MAX)
        return false;

    VkMemoryAllocateInfo mai{};
    mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = memType;
    if (vkAllocateMemory(s_vk.device, &mai, nullptr, &outMem) != VK_SUCCESS)
        return false;
    if (vkBindImageMemory(s_vk.device, outImg, outMem, 0) != VK_SUCCESS)
        return false;

    VkImageViewCreateInfo ivci{};
    ivci.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    ivci.image = outImg;
    ivci.viewType = VK_IMAGE_VIEW_TYPE_2D;
    ivci.format = fmt;
    ivci.subresourceRange = {aspect, 0, 1, 0, 1};
    return vkCreateImageView(s_vk.device, &ivci, nullptr, &outView) == VK_SUCCESS;
}

bool ensureTargets(uint32_t w, uint32_t h)
{
    if (w == 0 || h == 0)
        return false;
    if (s_vk.colorImage != VK_NULL_HANDLE && s_vk.targetW == w && s_vk.targetH == h)
        return true;

    const auto t_dw0 = std::chrono::steady_clock::now(); // PROBE-V3B
    ::ps2xFsrVkReleaseFrameContext(); // FEAT-FSR2: its inputs are about to be destroyed; no-op when off
    vkDeviceWaitIdle(s_vk.device);
    const auto t_dw1 = std::chrono::steady_clock::now(); // PROBE-V3B
    const double dwMs = std::chrono::duration<double, std::milli>(t_dw1 - t_dw0).count(); // PROBE-V3B
    probe_v3b::cntDevWait++; // PROBE-V3B
    probe_v3b::msDevWait += dwMs; // PROBE-V3B
    probe_v3b::waits++; // PROBE-V3B
    probe_v3b::waitMs += dwMs; // PROBE-V3B
    s_vk.drainGarbageBacklog(); // FIX-V3M
    destroyTargets();

    const bool useMsaa = (s_vk.msaaSamples > VK_SAMPLE_COUNT_1_BIT); // RDG2B
    const VkImageUsageFlags colorUsage = useMsaa
                                             ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT
                                             : (VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT); // FIX-SUN4

    if (!createImageAndView(w, h, VK_FORMAT_R8G8B8A8_UNORM, s_vk.msaaSamples, colorUsage,
                            VK_IMAGE_ASPECT_COLOR_BIT, s_vk.colorImage, s_vk.colorMem, s_vk.colorView))
    {
        destroyTargets();
        return false;
    }

    if (!createImageAndView(w, h, VK_FORMAT_D32_SFLOAT, s_vk.msaaSamples,
                            VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, // FEAT-ENH1
                            VK_IMAGE_ASPECT_DEPTH_BIT, s_vk.depthImage, s_vk.depthMem, s_vk.depthView))
    {
        destroyTargets();
        return false;
    }

    if (useMsaa) // RDG2B
    {
        if (!createImageAndView(w, h, VK_FORMAT_R8G8B8A8_UNORM, VK_SAMPLE_COUNT_1_BIT,
                                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, // FIX-SUN4
                                VK_IMAGE_ASPECT_COLOR_BIT, s_vk.resolveImage, s_vk.resolveMem, s_vk.resolveView))
        {
            destroyTargets();
            return false;
        }
    }

    s_vk.targetW = w;
    s_vk.targetH = h;
    s_vk.colorLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    s_vk.depthLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    s_vk.resolveLayout = VK_IMAGE_LAYOUT_UNDEFINED; // RDG2B
    s_vk.vpX = 0;
    s_vk.vpY = 0;
    s_vk.vpW = static_cast<int>(w);
    s_vk.vpH = static_cast<int>(h);
    return true;
}

VkRect2D computeVkScissor()
{
    const int tw = static_cast<int>(s_vk.targetW);
    const int th = static_cast<int>(s_vk.targetH);
    if (!s_vk.scissorTest)
        return {{0, 0}, {s_vk.targetW, s_vk.targetH}};

    int x = s_vk.scX;
    int y = th - (s_vk.scY + s_vk.scH);
    int w = s_vk.scW;
    int h = s_vk.scH;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > tw) w = tw - x;
    if (y + h > th) h = th - y;
    if (w < 0) w = 0;
    if (h < 0) h = 0;
    return {{x, y}, {static_cast<uint32_t>(w), static_cast<uint32_t>(h)}};
}

// PERF-RDG4R: invalidate all command-buffer tracked state and mark all dirty flags.
void invalidateCommandBufferState()
{
    s_vk.boundPipeline = VK_NULL_HANDLE;
    s_vk.lastBoundDescSet = VK_NULL_HANDLE;
    s_vk.lastPcValid = false;
    s_vk.lastVpValid = false;
    s_vk.lastScValid = false;
    s_vk.lastBoundVb = VK_NULL_HANDLE;
    s_vk.lastBoundVbOffset = 0;
    s_vk.lastBoundIb = VK_NULL_HANDLE;
    s_vk.lastBoundIbType = VK_INDEX_TYPE_MAX_ENUM;

    s_vk.dirtyPipeline = true;
    s_vk.dirtyViewport = true;
    s_vk.dirtyScissor = true;
    s_vk.dirtyTextures = true;
    s_vk.dirtyPushConstants = true;
    s_vk.curAtInvert = 0; // FIX-FG8
    s_vk.lastPcHadCutoutOverride = false; // FEAT-T65
    s_vk.dirtyVertexBuffer = true;
    s_vk.dirtyIndexBuffer = true;
}

void applyViewportAndScissorIfDirty(uint64_t *outCalls = nullptr) // PROBE-FG9
{
    if (!s_vk.frameActive)
        return;
    if (s_vk.dirtyViewport || !s_vk.lastVpValid)
    {
        const int th = static_cast<int>(s_vk.targetH);
        VkViewport vp{};
        vp.x = static_cast<float>(s_vk.vpX);
        vp.y = static_cast<float>(th - (s_vk.vpY + s_vk.vpH));
        vp.width = static_cast<float>(s_vk.vpW);
        vp.height = static_cast<float>(s_vk.vpH);
        vp.minDepth = 0.0f;
        vp.maxDepth = 1.0f;
        if (!s_vk.lastVpValid || std::memcmp(&vp, &s_vk.lastVp, sizeof(VkViewport)) != 0)
        {
            vkCmdSetViewport(s_vk.cmd, 0, 1, &vp);
            s_vk.lastVp = vp;
            s_vk.lastVpValid = true;
            if (outCalls) ++(*outCalls); // PROBE-FG9
        }
        s_vk.dirtyViewport = false;
    }

    if (s_vk.dirtyScissor || !s_vk.lastScValid)
    {
        VkRect2D sc = computeVkScissor();
        if (!s_vk.lastScValid ||
            sc.offset.x != s_vk.lastSc.offset.x || sc.offset.y != s_vk.lastSc.offset.y ||
            sc.extent.width != s_vk.lastSc.extent.width || sc.extent.height != s_vk.lastSc.extent.height)
        {
            vkCmdSetScissor(s_vk.cmd, 0, 1, &sc);
            s_vk.lastSc = sc;
            s_vk.lastScValid = true;
            if (outCalls) ++(*outCalls); // PROBE-FG9
        }
        s_vk.dirtyScissor = false;
    }
}

void ensureRenderPass(bool forceClear, float r, float g, float b, float a)
{
    if (!s_vk.frameActive || s_vk.inRenderPass)
        return;

    if (s_vk.colorLayout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)
    {
        imageBarrier(s_vk.cmd, s_vk.colorImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                     VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                     VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                     s_vk.colorLayout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        s_vk.colorLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }

    if (s_vk.depthLayout != VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL)
    {
        imageBarrier(s_vk.cmd, s_vk.depthImage, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                     VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                     VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                     s_vk.depthLayout, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
        s_vk.depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    }

    const bool useMsaa = (s_vk.msaaSamples > VK_SAMPLE_COUNT_1_BIT && s_vk.resolveView != VK_NULL_HANDLE); // RDG2B
    if (useMsaa && s_vk.resolveLayout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)
    {
        imageBarrier(s_vk.cmd, s_vk.resolveImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                     VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                     VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                     s_vk.resolveLayout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        s_vk.resolveLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }

    const bool doClear = s_vk.firstPassInFrame || forceClear;

    VkRenderingAttachmentInfo colorAtt{};
    colorAtt.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colorAtt.imageView = s_vk.colorView;
    colorAtt.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colorAtt.loadOp = doClear ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
    colorAtt.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    colorAtt.clearValue.color.float32[0] = r;
    colorAtt.clearValue.color.float32[1] = g;
    colorAtt.clearValue.color.float32[2] = b;
    colorAtt.clearValue.color.float32[3] = a;
    if (useMsaa) // RDG2B
    {
        colorAtt.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
        colorAtt.resolveImageView = s_vk.resolveView;
        colorAtt.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }

    VkRenderingAttachmentInfo depthAtt{};
    depthAtt.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    depthAtt.imageView = s_vk.depthView;
    depthAtt.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    depthAtt.loadOp = doClear ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
    depthAtt.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    depthAtt.clearValue.depthStencil = {1.0f, 0};

    VkRenderingInfo ri{};
    ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    ri.renderArea = {{0, 0}, {s_vk.targetW, s_vk.targetH}};
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &colorAtt;
    ri.pDepthAttachment = &depthAtt;

    vkCmdBeginRendering(s_vk.cmd, &ri);
    ++s_vk.statPassBegun; // PROBE-RDG3B
    s_vk.inRenderPass = true;
    s_vk.firstPassInFrame = false;
    invalidateCommandBufferState(); // PERF-RDG4R
}

VkBlendFactor toVkBlendFactor(rdgfx::BlendFactor f)
{
    switch (f)
    {
    case rdgfx::BlendFactor::Zero: return VK_BLEND_FACTOR_ZERO;
    case rdgfx::BlendFactor::One: return VK_BLEND_FACTOR_ONE;
    case rdgfx::BlendFactor::SrcAlpha: return VK_BLEND_FACTOR_SRC_ALPHA;
    case rdgfx::BlendFactor::OneMinusSrcAlpha: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case rdgfx::BlendFactor::DstAlpha: return VK_BLEND_FACTOR_DST_ALPHA;
    case rdgfx::BlendFactor::OneMinusDstAlpha: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    }
    return VK_BLEND_FACTOR_ONE;
}

VkBlendOp toVkBlendOp(rdgfx::BlendEq eq)
{
    switch (eq)
    {
    case rdgfx::BlendEq::Add: return VK_BLEND_OP_ADD;
    case rdgfx::BlendEq::Subtract: return VK_BLEND_OP_SUBTRACT;
    case rdgfx::BlendEq::ReverseSubtract: return VK_BLEND_OP_REVERSE_SUBTRACT;
    }
    return VK_BLEND_OP_ADD;
}

VkPipeline getOrCreatePipeline(const PipelineKey &key, bool *outMiss = nullptr) // PROBE-FG9
{
    const uint64_t packed = key.pack();
    if (fg6StateCacheEnabled() && s_vk.lastPipeValid && s_vk.lastPipePacked == packed) // FIX-FG9
        return s_vk.lastPipeHandle;
    auto it = s_vk.pipelines.find(packed);
    if (it != s_vk.pipelines.end())
    {
        if (fg6StateCacheEnabled()) // FIX-FG9
        {
            s_vk.lastPipePacked = packed;
            s_vk.lastPipeHandle = it->second;
            s_vk.lastPipeValid = true;
        }
        return it->second;
    }
    if (outMiss) *outMiss = true; // PROBE-FG9

    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = s_vk.vertModule;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = s_vk.fragModule;
    stages[1].pName = "main";

    VkVertexInputBindingDescription binding{};
    binding.binding = 0;
    binding.stride = 32; // FIX-E1b
    binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

    VkVertexInputAttributeDescription attrs[4]{}; // FIX-E1b
    attrs[0] = {0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0};
    attrs[1] = {1, 0, VK_FORMAT_R8G8B8A8_UNORM, 16};
    attrs[2] = {2, 0, VK_FORMAT_R32G32_SFLOAT, 20};
    attrs[3] = {3, 0, VK_FORMAT_R32_SFLOAT, 28}; // FIX-E1b

    VkPipelineVertexInputStateCreateInfo vi{};
    vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vi.vertexBindingDescriptionCount = 1;
    vi.pVertexBindingDescriptions = &binding;
    vi.vertexAttributeDescriptionCount = 4; // FIX-E1b
    vi.pVertexAttributeDescriptions = attrs;

    VkPipelineInputAssemblyStateCreateInfo ia{};
    ia.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineViewportStateCreateInfo vp{};
    vp.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    vp.viewportCount = 1;
    vp.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rs{};
    rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = key.cull ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE;
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo ms{};
    ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    ms.rasterizationSamples = static_cast<VkSampleCountFlagBits>(key.samples ? key.samples : 1); // RDG2B

    VkPipelineDepthStencilStateCreateInfo ds{};
    ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    ds.depthTestEnable = key.depthTest ? VK_TRUE : VK_FALSE;
    ds.depthWriteEnable = key.depthMask ? VK_TRUE : VK_FALSE;
    ds.depthCompareOp = (key.depthFunc == rdgfx::DepthFunc::Always) ? VK_COMPARE_OP_ALWAYS
                      : (key.depthFunc == rdgfx::DepthFunc::Less) ? VK_COMPARE_OP_LESS : VK_COMPARE_OP_LESS_OR_EQUAL; // FIX-T221

    VkPipelineColorBlendAttachmentState cbAtt{};
    cbAtt.blendEnable = key.blendEnable ? VK_TRUE : VK_FALSE;
    cbAtt.srcColorBlendFactor = toVkBlendFactor(key.srcRgb);
    cbAtt.dstColorBlendFactor = toVkBlendFactor(key.dstRgb);
    cbAtt.colorBlendOp = toVkBlendOp(key.eqRgb);
    cbAtt.srcAlphaBlendFactor = toVkBlendFactor(key.srcAlpha);
    cbAtt.dstAlphaBlendFactor = toVkBlendFactor(key.dstAlpha);
    cbAtt.alphaBlendOp = toVkBlendOp(key.eqAlpha);
    cbAtt.colorWriteMask = static_cast<VkColorComponentFlags>(key.colorMask & 0xFu);

    VkPipelineColorBlendStateCreateInfo cb{};
    cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    cb.attachmentCount = 1;
    cb.pAttachments = &cbAtt;

    VkDynamicState dynStates[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dyn{};
    dyn.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dyn.dynamicStateCount = 2;
    dyn.pDynamicStates = dynStates;

    VkFormat colorFmt = VK_FORMAT_R8G8B8A8_UNORM;
    VkPipelineRenderingCreateInfo rend{};
    rend.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    rend.colorAttachmentCount = 1;
    rend.pColorAttachmentFormats = &colorFmt;
    rend.depthAttachmentFormat = VK_FORMAT_D32_SFLOAT;

    VkGraphicsPipelineCreateInfo pci{};
    pci.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pci.pNext = &rend;
    pci.stageCount = 2;
    pci.pStages = stages;
    pci.pVertexInputState = &vi;
    pci.pInputAssemblyState = &ia;
    pci.pViewportState = &vp;
    pci.pRasterizationState = &rs;
    pci.pMultisampleState = &ms;
    pci.pDepthStencilState = &ds;
    pci.pColorBlendState = &cb;
    pci.pDynamicState = &dyn;
    pci.layout = s_vk.pipelineLayout;

    VkPipeline pipe = VK_NULL_HANDLE;
    if (vkCreateGraphicsPipelines(s_vk.device, VK_NULL_HANDLE, 1, &pci, nullptr, &pipe) != VK_SUCCESS)
        return VK_NULL_HANDLE;

    s_vk.pipelines[packed] = pipe;
    if (fg6StateCacheEnabled()) // FIX-FG9
    {
        s_vk.lastPipePacked = packed;
        s_vk.lastPipeHandle = pipe;
        s_vk.lastPipeValid = true;
    }
    return pipe;
}

VkSampler getOrCreateSampler(const SamplerKey &key)
{
    const uint32_t packed = key.pack();
    auto it = s_vk.samplers.find(packed);
    if (it != s_vk.samplers.end())
        return it->second;

    VkSamplerCreateInfo sci{};
    sci.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sci.magFilter = (key.magFilter == rdgfx::TextureFilter::Nearest) ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    sci.minFilter = (key.minFilter == rdgfx::TextureFilter::Nearest) ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    sci.mipmapMode = (key.minFilter == rdgfx::TextureFilter::MipLinear)
                         ? VK_SAMPLER_MIPMAP_MODE_LINEAR
                         : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sci.addressModeU = (key.wrapS == rdgfx::TextureWrap::Clamp)
                           ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE
                           : VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sci.addressModeV = (key.wrapT == rdgfx::TextureWrap::Clamp)
                           ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE
                           : VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sci.maxLod = (key.minFilter == rdgfx::TextureFilter::MipLinear) ? 16.0f : 0.0f;

    VkSampler samp = VK_NULL_HANDLE;
    if (vkCreateSampler(s_vk.device, &sci, nullptr, &samp) != VK_SUCCESS)
        return VK_NULL_HANDLE;

    s_vk.samplers[packed] = samp;
    return samp;
}

bool createHostBuffer(VkDeviceSize size, VkBufferUsageFlags usage, BufferCopy &out)
{
    VkBufferCreateInfo bci{};
    bci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bci.size = size;
    bci.usage = usage;
    bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(s_vk.device, &bci, nullptr, &out.buffer) != VK_SUCCESS)
        return false;

    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(s_vk.device, out.buffer, &req);
    uint32_t memType = findMemoryType(
        req.memoryTypeBits,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (memType == UINT32_MAX)
        return false;

    VkMemoryAllocateInfo mai{};
    mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = memType;
    const auto t_am0 = std::chrono::steady_clock::now(); // PROBE-V3B
    const VkResult allocRes = vkAllocateMemory(s_vk.device, &mai, nullptr, &out.memory); // PROBE-V3B
    const auto t_am1 = std::chrono::steady_clock::now(); // PROBE-V3B
    const double amMs = std::chrono::duration<double, std::milli>(t_am1 - t_am0).count(); // PROBE-V3B
    probe_v3b::cntAllocMem++; // PROBE-V3B
    probe_v3b::msAllocMem += amMs; // PROBE-V3B
    probe_v3b::allocs++; // PROBE-V3B
    if (allocRes != VK_SUCCESS)
        return false;
    if (vkBindBufferMemory(s_vk.device, out.buffer, out.memory, 0) != VK_SUCCESS)
        return false;
    const auto t_mm0 = std::chrono::steady_clock::now(); // PROBE-V3B
    const VkResult mapRes = vkMapMemory(s_vk.device, out.memory, 0, size, 0, &out.mapped); // PROBE-V3B
    const auto t_mm1 = std::chrono::steady_clock::now(); // PROBE-V3B
    const double mmMs = std::chrono::duration<double, std::milli>(t_mm1 - t_mm0).count(); // PROBE-V3B
    probe_v3b::cntMapMem++; // PROBE-V3B
    probe_v3b::msMapMem += mmMs; // PROBE-V3B
    probe_v3b::waits++; // PROBE-V3B
    probe_v3b::waitMs += mmMs; // PROBE-V3B
    if (mapRes != VK_SUCCESS)
        return false;
    return true;
}

uint32_t createDynBuffer(const void *data, int sizeBytes, bool isIndex)
{
    if (!s_vk.initialized || sizeBytes <= 0)
        return 0;

    GpuBuffer buf;
    buf.sizeBytes = sizeBytes;
    buf.isIndex = isIndex;
    buf.copies.resize(s_vk.framesInFlight);
    buf.pending.resize(s_vk.framesInFlight);

    const VkBufferUsageFlags usage = isIndex ? VK_BUFFER_USAGE_INDEX_BUFFER_BIT : VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    for (uint32_t i = 0; i < s_vk.framesInFlight; ++i)
    {
        if (!createHostBuffer(static_cast<VkDeviceSize>(sizeBytes), usage, buf.copies[i]))
        {
            for (uint32_t j = 0; j <= i; ++j)
            {
                if (buf.copies[j].mapped && buf.copies[j].memory != VK_NULL_HANDLE)
                    vkUnmapMemory(s_vk.device, buf.copies[j].memory);
                if (buf.copies[j].buffer != VK_NULL_HANDLE)
                    vkDestroyBuffer(s_vk.device, buf.copies[j].buffer, nullptr);
                if (buf.copies[j].memory != VK_NULL_HANDLE)
                    vkFreeMemory(s_vk.device, buf.copies[j].memory, nullptr);
            }
            return 0;
        }
        if (data)
            std::memcpy(buf.copies[i].mapped, data, static_cast<size_t>(sizeBytes));
    }

    s_vk.totalBufBytes += static_cast<uint64_t>(sizeBytes) * s_vk.framesInFlight;
    if (isIndex)
        return s_vk.ebos.allocate(std::move(buf)); // PERF-RDG4R
    return s_vk.vbos.allocate(std::move(buf));     // PERF-RDG4R
}

void updateDynBuffer(HandleTable<GpuBuffer> &table, uint32_t id, const void *data, int sizeBytes, int offsetBytes)
{
    if (!data || sizeBytes <= 0 || offsetBytes < 0)
        return;
    GpuBuffer *bufPtr = table.find(id);
    if (!bufPtr)
        return;
    GpuBuffer &buf = *bufPtr;
    if (offsetBytes + sizeBytes > buf.sizeBytes)
        return;

    const uint32_t cur = s_vk.curFrame;
    if (cur < buf.copies.size() && buf.copies[cur].mapped)
    {
        std::memcpy(static_cast<uint8_t *>(buf.copies[cur].mapped) + offsetBytes, data, static_cast<size_t>(sizeBytes));
    }

    if (s_vk.framesInFlight <= 1)
        return;

    auto shared = std::make_shared_for_overwrite<uint8_t[]>(static_cast<size_t>(sizeBytes));
    std::memcpy(shared.get(), data, static_cast<size_t>(sizeBytes));
    PendingBufferWrite w{offsetBytes, sizeBytes, std::move(shared)};
    const int newEnd = offsetBytes + sizeBytes;
    for (uint32_t i = 0; i < s_vk.framesInFlight; ++i)
    {
        if (i == cur)
            continue;
        auto &list = buf.pending[i];
        const auto tailBegin = list.size() > 8 ? list.end() - 8 : list.begin();
        list.erase(std::remove_if(tailBegin, list.end(),
                                  [offsetBytes, newEnd](const PendingBufferWrite &pw) {
                                      return pw.offset >= offsetBytes && (pw.offset + pw.size) <= newEnd;
                                  }),
                   list.end());
        list.push_back(w);
    }
}

void freeDynBuffer(HandleTable<GpuBuffer> &table, uint32_t id)
{
    GpuBuffer *bufPtr = table.find(id);
    if (!bufPtr)
        return;
    GpuBuffer &buf = *bufPtr;
    if (s_vk.totalBufBytes >= static_cast<uint64_t>(buf.sizeBytes) * s_vk.framesInFlight)
        s_vk.totalBufBytes -= static_cast<uint64_t>(buf.sizeBytes) * s_vk.framesInFlight;

    for (auto &c : buf.copies)
    {
        if (c.mapped && c.memory != VK_NULL_HANDLE)
            vkUnmapMemory(s_vk.device, c.memory);
        if (s_vk.frameActive)
            s_vk.garbageBuffers[s_vk.curFrame].push_back({c.buffer, c.memory});
        else
        {
            if (c.buffer != VK_NULL_HANDLE)
                vkDestroyBuffer(s_vk.device, c.buffer, nullptr);
            if (c.memory != VK_NULL_HANDLE)
                vkFreeMemory(s_vk.device, c.memory, nullptr);
        }
    }
    table.erase(id);
}

void flushGarbage(uint32_t frameIdx)
{
    if (frameIdx >= s_vk.framesInFlight)
        return;
    // FIX-V3D: free async upload command buffers
    if (frameIdx < s_vk.garbageCmds.size() && !s_vk.garbageCmds[frameIdx].empty())
    {
        vkFreeCommandBuffers(s_vk.device, s_vk.uploadPool,
                             static_cast<uint32_t>(s_vk.garbageCmds[frameIdx].size()),
                             s_vk.garbageCmds[frameIdx].data());
        s_vk.garbageCmds[frameIdx].clear();
    }

    // FIX-V3M: move this frame's buffer garbage into backlog
    if (!s_vk.garbageBuffers[frameIdx].empty())
    {
        s_vk.garbageBufBacklog.insert(s_vk.garbageBufBacklog.end(),
                                     s_vk.garbageBuffers[frameIdx].begin(),
                                     s_vk.garbageBuffers[frameIdx].end());
        s_vk.garbageBuffers[frameIdx].clear();
    }

    // FIX-V3E: pool recycled texture images instead of destroy/alloc
    const uint64_t MAX_POOL_BYTES = 256ULL * 1024 * 1024;
    for (const auto &gt : s_vk.garbageTextures[frameIdx])
    {
        if (gt.w > 0 && gt.h > 0 && gt.mips > 0 && gt.image != VK_NULL_HANDLE && gt.memory != VK_NULL_HANDLE && gt.view != VK_NULL_HANDLE)
        {
            const uint64_t bytes = gt.bytes > 0 ? gt.bytes : (static_cast<uint64_t>(gt.w) * gt.h * 4);
            while (!s_vk.imagePool.empty() && (s_vk.poolTotalBytes + bytes > MAX_POOL_BYTES))
            {
                auto oldest = s_vk.imagePool.begin();
                for (auto it = s_vk.imagePool.begin(); it != s_vk.imagePool.end(); ++it)
                {
                    if (it->second.lastUsedSerial < oldest->second.lastUsedSerial)
                        oldest = it;
                }
                // FIX-V3M: push evicted image into backlog instead of destroying inline
                s_vk.garbageTexBacklog.push_back({oldest->second.view, oldest->second.image, oldest->second.memory, 0, 0, 0, 0});
                if (s_vk.poolTotalBytes >= oldest->second.bytes)
                    s_vk.poolTotalBytes -= oldest->second.bytes;
                else
                    s_vk.poolTotalBytes = 0;
                s_vk.imagePool.erase(oldest);
            }

            if (s_vk.poolTotalBytes + bytes <= MAX_POOL_BYTES)
            {
                PooledImage pi;
                pi.image = gt.image;
                pi.memory = gt.memory;
                pi.view = gt.view;
                pi.w = gt.w;
                pi.h = gt.h;
                pi.mips = gt.mips;
                pi.bytes = bytes;
                pi.lastUsedSerial = ++s_vk.poolSerial;
                s_vk.poolTotalBytes += bytes;
                s_vk.imagePool.emplace(imagePoolKey(gt.w, gt.h, gt.mips), pi);
                continue;
            }
        }

        // FIX-V3M: push unpooled texture garbage to backlog instead of destroying inline
        s_vk.garbageTexBacklog.push_back(gt);
    }
    s_vk.garbageTextures[frameIdx].clear();

    const size_t totalBacklog = s_vk.garbageBufBacklog.size() + s_vk.garbageTexBacklog.size(); // FIX-V3M
    if (totalBacklog > s_vk.statBacklogMax) // FIX-V3M
        s_vk.statBacklogMax = totalBacklog;

    // FIX-V3M: process backlog FIFO with budget of 1.0 ms, checking clock every 4 items
    const auto tBudgetStart = std::chrono::steady_clock::now();
    const double budgetMs = 1.0;
    size_t processedCount = 0;

    size_t bufProcessed = 0;
    while (bufProcessed < s_vk.garbageBufBacklog.size())
    {
        const auto &gb = s_vk.garbageBufBacklog[bufProcessed];
        if (gb.buffer != VK_NULL_HANDLE)
            vkDestroyBuffer(s_vk.device, gb.buffer, nullptr);
        if (gb.memory != VK_NULL_HANDLE)
            vkFreeMemory(s_vk.device, gb.memory, nullptr);
        bufProcessed++;
        processedCount++;

        if (processedCount >= 4 && (processedCount % 4) == 0)
        {
            if (std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tBudgetStart).count() >= budgetMs)
                break;
        }
    }
    if (bufProcessed > 0)
    {
        s_vk.garbageBufBacklog.erase(s_vk.garbageBufBacklog.begin(), s_vk.garbageBufBacklog.begin() + bufProcessed);
    }

    if (s_vk.garbageBufBacklog.empty() &&
        (processedCount < 4 || std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tBudgetStart).count() < budgetMs))
    {
        size_t texProcessed = 0;
        while (texProcessed < s_vk.garbageTexBacklog.size())
        {
            const auto &gt = s_vk.garbageTexBacklog[texProcessed];
            if (gt.view != VK_NULL_HANDLE)
                vkDestroyImageView(s_vk.device, gt.view, nullptr);
            if (gt.image != VK_NULL_HANDLE)
                vkDestroyImage(s_vk.device, gt.image, nullptr);
            if (gt.memory != VK_NULL_HANDLE)
                vkFreeMemory(s_vk.device, gt.memory, nullptr);
            texProcessed++;
            processedCount++;

            if (processedCount >= 4 && (processedCount % 4) == 0)
            {
                if (std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tBudgetStart).count() >= budgetMs)
                    break;
            }
        }
        if (texProcessed > 0)
        {
            s_vk.garbageTexBacklog.erase(s_vk.garbageTexBacklog.begin(), s_vk.garbageTexBacklog.begin() + texProcessed);
        }
    }
}

void applyPendingBufferWrites(uint32_t frameIdx)
{
    auto applyTable = [frameIdx](HandleTable<GpuBuffer> &table) // PERF-RDG4R
    {
        for (auto &slot : table.slots)
        {
            if (!slot.alive)
                continue;
            GpuBuffer &buf = slot.value;
            if (frameIdx >= buf.pending.size() || buf.pending[frameIdx].empty())
                continue;
            uint8_t *dst = static_cast<uint8_t *>(buf.copies[frameIdx].mapped);
            for (const auto &pw : buf.pending[frameIdx])
            {
                std::memcpy(dst + pw.offset, pw.data.get(), static_cast<size_t>(pw.size));
            }
            buf.pending[frameIdx].clear();
        }
    };
    applyTable(s_vk.vbos);
    applyTable(s_vk.ebos);
}

// FIX-RDG3C
VkDescriptorPool createDescriptorPool()
{
    VkDescriptorPoolSize poolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 16384u * 2u};
    VkDescriptorPoolCreateInfo dpci{};
    dpci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    dpci.maxSets = 16384u;
    dpci.poolSizeCount = 1;
    dpci.pPoolSizes = &poolSize;
    VkDescriptorPool pool = VK_NULL_HANDLE;
    if (vkCreateDescriptorPool(s_vk.device, &dpci, nullptr, &pool) != VK_SUCCESS)
        return VK_NULL_HANDLE;
    return pool;
}

bool allocDescriptorSet(uint32_t frameIdx, VkDescriptorSet &outDs)
{
    if (frameIdx >= s_vk.descPools.size() || s_vk.descPools[frameIdx].empty())
        return false;

    auto tryAlloc = [&](VkDescriptorPool pool, VkResult &outRes) -> bool
    {
        VkDescriptorSetAllocateInfo dsai{};
        dsai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        dsai.descriptorPool = pool;
        dsai.descriptorSetCount = 1;
        dsai.pSetLayouts = &s_vk.descSetLayout;
        outRes = vkAllocateDescriptorSets(s_vk.device, &dsai, &outDs);
        return outRes == VK_SUCCESS;
    };

    size_t &idx = s_vk.descPoolIdx[frameIdx];
    VkResult res = VK_SUCCESS;
    if (tryAlloc(s_vk.descPools[frameIdx][idx], res))
        return true;

    if (!s_vk.descAllocFailLogged)
    {
        s_vk.descAllocFailLogged = true;
        std::printf("[rdvk] descAlloc failed: %d\n", static_cast<int>(res));
    }

    ++idx;
    if (idx >= s_vk.descPools[frameIdx].size())
    {
        VkDescriptorPool newPool = createDescriptorPool();
        if (newPool == VK_NULL_HANDLE)
            return false;
        s_vk.descPools[frameIdx].push_back(newPool);
    }
    return tryAlloc(s_vk.descPools[frameIdx][idx], res);
}

uint32_t resolveBoundVbo(VkDeviceSize *outOffset = nullptr)
{
    if (outOffset)
        *outOffset = 0;
    if (s_vk.boundVao != 0)
    {
        if (const GpuVao *vao = s_vk.vaos.find(s_vk.boundVao); vao && vao->vbo != 0) // PERF-RDG4R
        {
            if (outOffset)
                *outOffset = vao->vbOffset;
            return vao->vbo;
        }
    }
    return s_vk.boundVbo;
}

uint32_t resolveBoundEbo()
{
    if (s_vk.boundVao != 0)
    {
        if (const GpuVao *vao = s_vk.vaos.find(s_vk.boundVao); vao && vao->ebo != 0) // PERF-RDG4R
            return vao->ebo;
    }
    return s_vk.boundEbo;
}

// FEAT-ENH2
void enhTrackDraw(uint32_t count)
{
    const PushConstants &pc = s_vk.pc;
    if (pc.uMode2d != 0 || !(pc.uVpB[3] > 0.5f) || count <= s_vk.enh3dCount || !s_vk.lastVpValid)
        return;
    s_vk.enh3dCount = count;
    std::memcpy(s_vk.enhFlip, pc.uFlip, sizeof(s_vk.enhFlip));
    std::memcpy(s_vk.enhVpA, pc.uVpA, sizeof(s_vk.enhVpA));
    std::memcpy(s_vk.enhVpB, pc.uVpB, sizeof(s_vk.enhVpB));
    std::memcpy(s_vk.enhFbSize, pc.uFbSize, sizeof(s_vk.enhFbSize));
    s_vk.enhZBias = pc.uZBias;
    s_vk.enh3dViewport = s_vk.lastVp;
}

bool prepareDraw()
{
    ProbeDrawScope drawProbe; // PROBE-RDG4P
    const bool fg5On = fg5ProfActive(); // PROBE-FG5 // FEAT-FG6
    const int64_t fg5PrepT0 = fg5On ? probeQpcNow() : 0; // PROBE-FG5
    int64_t fg5UniformTicks = 0; // PROBE-FG5
    uint64_t fg5StateChanges = 0; // PROBE-FG5
    uint64_t fg5UniformUpdates = 0; // PROBE-FG5
    int64_t fg9PipeLookT = 0, fg9BindPipeT = 0, fg9BindDescT = 0, fg9BindVbT = 0, fg9DynStateT = 0; // PROBE-FG9
    uint64_t fg9PipeLookC = 0, fg9PipeMissC = 0, fg9BindPipeC = 0, fg9BindDescC = 0, fg9BindVbC = 0, fg9DynStateC = 0; // PROBE-FG9
    if (!s_vk.frameActive || !s_vk.shaderReady || s_vk.cmd == VK_NULL_HANDLE)
    {
        ++s_vk.statNoFrame; // PROBE-RDG3B
        return false;
    }

    ensureRenderPass(false, 0.0f, 0.0f, 0.0f, 1.0f);
    if (!s_vk.inRenderPass)
    {
        ++s_vk.statNoPass; // PROBE-RDG3B
        return false;
    }

    // PERF-RDG4R: only re-resolve pipeline when pipeKey / msaaSamples changed.
    const uint8_t curSamples = static_cast<uint8_t>(s_vk.msaaSamples); // RDG2B
    if (s_vk.pipeKey.samples != curSamples)
    {
        s_vk.pipeKey.samples = curSamples;
        s_vk.dirtyPipeline = true;
    }
    if (s_vk.dirtyPipeline || s_vk.cachedPipeline == VK_NULL_HANDLE)
    {
        const int64_t t0 = fg5On ? probeQpcNow() : 0; // PROBE-FG9
        bool pipeMiss = false; // PROBE-FG9
        s_vk.cachedPipeline = getOrCreatePipeline(s_vk.pipeKey, fg5On ? &pipeMiss : nullptr);
        s_vk.dirtyPipeline = false;
        if (fg5On) // PROBE-FG9
        {
            fg9PipeLookT += (probeQpcNow() - t0);
            ++fg9PipeLookC;
            if (pipeMiss) ++fg9PipeMissC;
        }
    }
    if (s_vk.cachedPipeline == VK_NULL_HANDLE)
    {
        ++s_vk.statNoPipeline; // PROBE-RDG3B
        return false;
    }
    if (s_vk.cachedPipeline != s_vk.boundPipeline)
    {
        const int64_t t0 = fg5On ? probeQpcNow() : 0; // PROBE-FG9
        vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_vk.cachedPipeline);
        s_vk.boundPipeline = s_vk.cachedPipeline;
        if (fg5On) // PROBE-FG5 / PROBE-FG9
        {
            ++fg5StateChanges;
            fg9BindPipeT += (probeQpcNow() - t0);
            ++fg9BindPipeC;
        }
    }

    // PERF-RDG4R: only emit vkCmdSetViewport / vkCmdSetScissor when effective state changed.
    if (fg5On && (s_vk.dirtyViewport || s_vk.dirtyScissor)) ++fg5StateChanges; // PROBE-FG5
    {
        const int64_t t0 = fg5On ? probeQpcNow() : 0; // PROBE-FG9
        applyViewportAndScissorIfDirty(fg5On ? &fg9DynStateC : nullptr);
        if (fg5On) fg9DynStateT += (probeQpcNow() - t0); // PROBE-FG9
    }

    // FIX-RDG3C / PERF-RDG4R: only resolve textures, samplers, and hash DescCacheKey when dirty.
    const int64_t fg9DescT0 = fg5On ? probeQpcNow() : 0; // PROBE-FG9
    if (s_vk.dirtyTextures || s_vk.cachedDescSet == VK_NULL_HANDLE ||
        !s_vk.cachedTex[0] || !s_vk.cachedTex[1])
    {
        auto resolveTex = [](uint32_t id, uint32_t &outId) -> const GpuTexture *
        {
            if (const GpuTexture *t = s_vk.textures.find(id))
            {
                outId = id;
                return t;
            }
            if (const GpuTexture *def = s_vk.textures.find(s_vk.defaultWhiteTex))
            {
                outId = s_vk.defaultWhiteTex;
                return def;
            }
            outId = 0;
            return nullptr;
        };

        uint32_t effId0 = 0, effId1 = 0;
        const GpuTexture *tex0 = resolveTex(s_vk.boundTex[0], effId0);
        const GpuTexture *tex1 = resolveTex(s_vk.boundTex[1], effId1);
        if (!tex0 || !tex1 || tex0->view == VK_NULL_HANDLE || tex1->view == VK_NULL_HANDLE)
        {
            s_vk.cachedDescSet = VK_NULL_HANDLE;
            ++s_vk.statNoDesc; // PROBE-RDG3B
            return false;
        }

        VkSampler samp0 = getOrCreateSampler(tex0->sampler);
        VkSampler samp1 = getOrCreateSampler(tex1->sampler);
        if (samp0 == VK_NULL_HANDLE || samp1 == VK_NULL_HANDLE)
        {
            s_vk.cachedDescSet = VK_NULL_HANDLE;
            ++s_vk.statNoDesc; // PROBE-RDG3B
            return false;
        }

        s_vk.cachedTex[0] = tex0;
        s_vk.cachedTex[1] = tex1;
        s_vk.cachedEffTexId[0] = effId0;
        s_vk.cachedEffTexId[1] = effId1;
        s_vk.cachedSampler[0] = samp0;
        s_vk.cachedSampler[1] = samp1;

        DescCacheKey cacheKey{effId0, effId1, tex0->sampler.pack(), tex1->sampler.pack(), 0}; // FIX-FG9
        cacheKey.computeHash(); // FIX-FG9
        VkDescriptorSet ds = VK_NULL_HANDLE;
        if (fg6StateCacheEnabled() && s_vk.lastDescCacheFrame == s_vk.curFrame &&
            s_vk.lastDescCacheSet != VK_NULL_HANDLE && cacheKey == s_vk.lastDescKey) // FIX-FG9
        {
            ds = s_vk.lastDescCacheSet;
        }
        else
        {
            auto &cache = s_vk.descCaches[s_vk.curFrame];
            if (auto cit = cache.find(cacheKey); cit != cache.end())
            {
                ds = cit->second;
                if (s_vk.logEnabled) // PROBE-RDG4P
                    ++s_vk.curFrameDescHits;
            }
            else
            {
                if (!allocDescriptorSet(s_vk.curFrame, ds))
                {
                    s_vk.cachedDescSet = VK_NULL_HANDLE;
                    ++s_vk.statNoDesc; // PROBE-RDG3B
                    return false;
                }
                if (s_vk.logEnabled) // PROBE-RDG4P
                    ++s_vk.curFrameDescMisses;

                VkDescriptorImageInfo imgInfos[2]{};
                imgInfos[0] = {samp0, tex0->view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
                imgInfos[1] = {samp1, tex1->view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};

                VkWriteDescriptorSet writes[2]{};
                writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                writes[0].dstSet = ds;
                writes[0].dstBinding = 0;
                writes[0].descriptorCount = 1;
                writes[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                writes[0].pImageInfo = &imgInfos[0];

                writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                writes[1].dstSet = ds;
                writes[1].dstBinding = 1;
                writes[1].descriptorCount = 1;
                writes[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                writes[1].pImageInfo = &imgInfos[1];

                vkUpdateDescriptorSets(s_vk.device, 2, writes, 0, nullptr);
                cache.emplace(cacheKey, ds);
            }
            if (fg6StateCacheEnabled()) // FIX-FG9
            {
                s_vk.lastDescKey = cacheKey;
                s_vk.lastDescCacheSet = ds;
                s_vk.lastDescCacheFrame = s_vk.curFrame;
            }
        }

        s_vk.cachedDescSet = ds;
        s_vk.dirtyTextures = false;
    }

    if (s_vk.cachedDescSet != s_vk.lastBoundDescSet)
    {
        vkCmdBindDescriptorSets(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_vk.pipelineLayout, 0, 1, &s_vk.cachedDescSet, 0, nullptr);
        s_vk.lastBoundDescSet = s_vk.cachedDescSet;
        if (fg5On) // PROBE-FG5 / PROBE-FG9
        {
            ++fg5StateChanges;
            ++fg9BindDescC;
        }
    }
    if (fg5On) fg9BindDescT += (probeQpcNow() - fg9DescT0); // PROBE-FG9

    // FEAT-T65: discard sub-threshold alpha on depth-writing blended 3D draws (e.g. monkey nets) while water see-through is active
    const bool cutoutOverride =
        (s_vk.enhCutoutThresh > 0) &&
        (s_vk.pc.uMode2d == 0) &&
        (s_vk.pc.uTex != 0) &&
        (s_vk.pc.uTcc == 1) &&
        (s_vk.pc.uFixAlpha < 0.0f) &&
        (s_vk.pc.uVpB[3] > 0.5f) &&
        s_vk.pipeKey.blendEnable &&
        (s_vk.pipeKey.eqRgb == rdgfx::BlendEq::Add) &&
        (s_vk.pipeKey.srcRgb == rdgfx::BlendFactor::SrcAlpha) &&
        (s_vk.pipeKey.dstRgb == rdgfx::BlendFactor::OneMinusSrcAlpha) &&
        s_vk.pipeKey.depthTest &&
        s_vk.pipeKey.depthMask &&
        (s_vk.pc.uAtst == 1);
    s_vk.curDrawCutoutOverride = cutoutOverride;

    // PERF-RDG4R / FIX-FG7 / FEAT-T65: only push the changed 4-byte-aligned push-constant span.
    if (s_vk.dirtyPushConstants || !s_vk.lastPcValid || cutoutOverride || s_vk.lastPcHadCutoutOverride)
    {
        PushConstants effectivePc = s_vk.pc; // FEAT-T65: do not mutate saved GS state
        if (cutoutOverride)
        {
            effectivePc.uAtst = 5; // GEQUAL
            effectivePc.uAref = s_vk.enhCutoutThresh;
            effectivePc.uAtInvert = 0;
        }
        uint32_t byteOff = 0u;
        uint32_t byteSize = 0u;
        if (!s_vk.lastPcValid)
        {
            byteOff = 0u;
            byteSize = static_cast<uint32_t>(sizeof(PushConstants));
        }
        else
        {
            const uint32_t *curW = reinterpret_cast<const uint32_t *>(&effectivePc);
            const uint32_t *oldW = reinterpret_cast<const uint32_t *>(&s_vk.lastPc);
            constexpr uint32_t kWords = static_cast<uint32_t>(sizeof(PushConstants) / 4u);
            uint32_t firstW = kWords;
            uint32_t lastW = 0u;
            for (uint32_t w = 0u; w < kWords; ++w)
            {
                if (curW[w] != oldW[w])
                {
                    if (firstW == kWords) firstW = w;
                    lastW = w;
                    if (fg5On) ps2xRdDrawProfAddFg8PcWord(w, oldW[w], curW[w]); // PROBE-FG8
                }
            }
            if (firstW < kWords)
            {
                byteOff = firstW * 4u;
                byteSize = (lastW - firstW + 1u) * 4u;
            }
        }
        if (byteSize > 0u)
        {
            const int64_t fg5UT0 = fg5On ? probeQpcNow() : 0; // PROBE-FG5
            vkCmdPushConstants(s_vk.cmd, s_vk.pipelineLayout,
                               VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                               byteOff, byteSize, reinterpret_cast<const uint8_t *>(&effectivePc) + byteOff);
            if (fg5On) // PROBE-FG5 / PROBE-FG7
            {
                fg5UniformTicks += (probeQpcNow() - fg5UT0);
                ++fg5UniformUpdates;
                ps2xRdDrawProfAddFg7Pc(1, byteSize);
            }
            s_vk.lastPc = effectivePc;
            s_vk.lastPcValid = true;
        }
        s_vk.lastPcHadCutoutOverride = cutoutOverride;
        s_vk.dirtyPushConstants = false;
    }

    // FIX-RDG3C / PERF-RDG4R: resolve VBO only when vertex binding is dirty.
    if (s_vk.dirtyVertexBuffer || s_vk.lastBoundVb == VK_NULL_HANDLE)
    {
        const int64_t t0 = fg5On ? probeQpcNow() : 0; // PROBE-FG9
        VkDeviceSize offset = 0;
        const uint32_t activeVbo = resolveBoundVbo(&offset);
        const GpuBuffer *vbo = s_vk.vbos.find(activeVbo);
        if (!vbo)
        {
            ++s_vk.statNoVb; // PROBE-RDG3B
            return false;
        }
        VkBuffer vb = vbo->copies[s_vk.curFrame].buffer;
        if (vb != s_vk.lastBoundVb || offset != s_vk.lastBoundVbOffset)
        {
            vkCmdBindVertexBuffers(s_vk.cmd, 0, 1, &vb, &offset);
            s_vk.lastBoundVb = vb;
            s_vk.lastBoundVbOffset = offset;
            if (fg5On) // PROBE-FG5 / PROBE-FG9
            {
                ++fg5StateChanges;
                ++fg9BindVbC;
            }
        }
        s_vk.dirtyVertexBuffer = false;
        if (fg5On) fg9BindVbT += (probeQpcNow() - t0); // PROBE-FG9
    }

    ++s_vk.statDraws;
    if (s_vk.logEnabled) // PROBE-RDG4P
        ++s_vk.curFrameDraws;
    if (fg5On) // PROBE-FG5 / PROBE-FG9
    {
        const int64_t prepTicks = (probeQpcNow() - fg5PrepT0) - fg5UniformTicks;
        ps2xRdDrawProfAddVk(prepTicks > 0 ? prepTicks : 0, fg5UniformTicks, 0, fg5StateChanges, fg5UniformUpdates, 0);
        ps2xRdDrawProfAddFg9Bind(fg9PipeLookT, fg9PipeLookC, fg9PipeMissC,
                                 fg9BindPipeT, fg9BindPipeC,
                                 fg9BindDescT, fg9BindDescC,
                                 fg9BindVbT, fg9BindVbC,
                                 fg9DynStateT, fg9DynStateC,
                                 fg5UniformTicks, fg5UniformUpdates);
    }
    return true;
}

} // namespace

uint32_t createTexture2DInternal(const void *data, int w, int h, uint32_t mipLevels, const SamplerKey &sampler, bool clearBlackOpaque); // FEAT-T105
void drawTextureOverlay(uint32_t texId, int texW, int texH,
                        float srcX, float srcY, float srcW, float srcH,
                        float dstX, float dstY, float dstW, float dstH,
                        uint8_t alpha); // FEAT-T105

bool active()
{
    return s_vk.initialized;
}

bool waterGetPerfStats(float outMs[8], float &outIdlePct, uint32_t outCounts[4]) // FEAT-T68 FEAT-T69
{
    std::lock_guard<std::mutex> lock(s_perf.mtx);
    const auto &w = s_perf.publishedWater;
    if (outMs)
    {
        outMs[0] = w.totalMs;
        outMs[1] = w.setupMs;
        outMs[2] = w.rippleMs;
        outMs[3] = w.foamMs;
        outMs[4] = w.seeThroughMs;
        outMs[5] = w.surfMs;
        outMs[6] = w.splashMs;
        outMs[7] = w.otherMs;
    }
    outIdlePct = w.idlePct;
    if (outCounts)
    {
        outCounts[0] = w.gridVerts;
        outCounts[1] = w.gridTris;
        outCounts[2] = w.resW;
        outCounts[3] = w.resH;
    }
    return w.valid;
}

bool init()
{
    if (s_vk.initialized)
        return true;

    s_vk.device = ps2xSdlVkDevice();
    s_vk.physicalDevice = ps2xSdlVkPhysicalDevice();
    s_vk.queue = ps2xSdlVkQueue();
    s_vk.queueFamily = ps2xSdlVkQueueFamily();
    s_vk.framesInFlight = std::max(1u, ps2xSdlVkFramesInFlight());

    if (s_vk.device == VK_NULL_HANDLE || s_vk.physicalDevice == VK_NULL_HANDLE || s_vk.queue == VK_NULL_HANDLE)
        return false;

    const std::filesystem::path shaderDir = getExeDir() / "shaders";
    s_vk.vertModule = createShaderModuleFromFile(shaderDir / "rd.vert.spv");
    s_vk.fragModule = createShaderModuleFromFile(shaderDir / "rd.frag.spv");
    if (s_vk.vertModule == VK_NULL_HANDLE || s_vk.fragModule == VK_NULL_HANDLE)
    {
        std::printf("[rdvk] shader load failed\n");
        if (s_vk.vertModule != VK_NULL_HANDLE) { vkDestroyShaderModule(s_vk.device, s_vk.vertModule, nullptr); s_vk.vertModule = VK_NULL_HANDLE; }
        if (s_vk.fragModule != VK_NULL_HANDLE) { vkDestroyShaderModule(s_vk.device, s_vk.fragModule, nullptr); s_vk.fragModule = VK_NULL_HANDLE; }
        return false;
    }

    VkCommandPoolCreateInfo cpci{};
    cpci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    cpci.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT | VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    cpci.queueFamilyIndex = s_vk.queueFamily;
    if (vkCreateCommandPool(s_vk.device, &cpci, nullptr, &s_vk.uploadPool) != VK_SUCCESS)
        return false;

    VkDescriptorSetLayoutBinding bindings[2]{};
    bindings[0] = {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    bindings[1] = {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo dslci{};
    dslci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    dslci.bindingCount = 2;
    dslci.pBindings = bindings;
    if (vkCreateDescriptorSetLayout(s_vk.device, &dslci, nullptr, &s_vk.descSetLayout) != VK_SUCCESS)
        return false;

    VkPushConstantRange pcr{};
    pcr.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    pcr.offset = 0;
    pcr.size = sizeof(PushConstants);

    VkPipelineLayoutCreateInfo plci{};
    plci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    plci.setLayoutCount = 1;
    plci.pSetLayouts = &s_vk.descSetLayout;
    plci.pushConstantRangeCount = 1;
    plci.pPushConstantRanges = &pcr;
    if (vkCreatePipelineLayout(s_vk.device, &plci, nullptr, &s_vk.pipelineLayout) != VK_SUCCESS)
        return false;

    // FIX-RDG3C
    s_vk.descPools.resize(s_vk.framesInFlight);
    s_vk.descPoolIdx.assign(s_vk.framesInFlight, 0);
    s_vk.descCaches.resize(s_vk.framesInFlight);
    for (uint32_t i = 0; i < s_vk.framesInFlight; ++i)
    {
        VkDescriptorPool pool = createDescriptorPool();
        if (pool == VK_NULL_HANDLE)
            return false;
        s_vk.descPools[i].push_back(pool);
    }

    s_vk.garbageBuffers.resize(s_vk.framesInFlight);
    s_vk.garbageTextures.resize(s_vk.framesInFlight);
    s_vk.garbageCmds.resize(s_vk.framesInFlight); // FIX-V3D
    s_vk.frameUploadCmd.assign(s_vk.framesInFlight, VK_NULL_HANDLE); // FIX-V3G
    s_vk.stagingRings.resize(s_vk.framesInFlight); // FIX-V3D
    s_vk.stagingCursors.assign(s_vk.framesInFlight, 0); // FIX-V3D

    // RDG2B: MSAA setup (PS2X_MSAA >= 2 -> 4x)
    s_vk.msaaSamples = VK_SAMPLE_COUNT_1_BIT;
    if (const char *msaaEnv = std::getenv("PS2X_MSAA"))
    {
        if (std::atoi(msaaEnv) >= 2)
        {
            VkPhysicalDeviceProperties props{};
            vkGetPhysicalDeviceProperties(s_vk.physicalDevice, &props);
            const VkSampleCountFlags supported =
                props.limits.framebufferColorSampleCounts & props.limits.framebufferDepthSampleCounts;
            if (supported & VK_SAMPLE_COUNT_4_BIT)
                s_vk.msaaSamples = VK_SAMPLE_COUNT_4_BIT;
            else
                std::printf("[rdvk] PS2X_MSAA=4x not supported by device, falling back to 1x\n");
        }
    }

    // RDG2B: per-frame palette state
    s_vk.palTexIds.assign(s_vk.framesInFlight, 0u);
    s_vk.palLastRgba.assign(s_vk.framesInFlight, std::vector<uint32_t>(256u, 0u));
    s_vk.palHasData.assign(s_vk.framesInFlight, false);

    s_vk.pc = PushConstants{};
    s_vk.pipeKey.samples = static_cast<uint8_t>(s_vk.msaaSamples); // RDG2B
    s_vk.pc.uFlip[0] = 1.0f;
    s_vk.pc.uFlip[1] = 1.0f;
    s_vk.pc.uFlip[2] = 1.0f;
    s_vk.pc.uFixAlpha = -1.0f;
    s_vk.pc.uAtst = 1;

    if (const char *logEnv = std::getenv("PS2X_RDVK_LOG"))
        s_vk.logEnabled = (logEnv[0] == '1');
    s_vk.lastLogTime = std::chrono::steady_clock::now();

    s_vk.initialized = true;
    s_vk.shaderReady = true;

    const uint32_t whitePixel = 0xFFFFFFFFu;
    s_vk.defaultWhiteTex = rdgfx_vk::createTextureRGBA8(&whitePixel, 1, 1);

    return true;
}

// FIX-R2: render scale support
static int s_renderScalePercent = -1;

int getRenderScalePercent()
{
    if (s_renderScalePercent < 0)
    {
        s_renderScalePercent = 100;
        if (const char *env = std::getenv("PS2X_RENDER_SCALE"))
        {
            char *end = nullptr;
            long val = std::strtol(env, &end, 10);
            if (end != env)
            {
                while (*end == ' ' || *end == '\t') ++end;
                if (*end == '%') ++end;
                while (*end == ' ' || *end == '\t') ++end;
                if (*end == '\0')
                {
                    if (val < 25) val = 25;
                    if (val > 400) val = 400;
                    s_renderScalePercent = static_cast<int>(val);
                }
            }
        }
    }
    return s_renderScalePercent;
}

void setRenderScalePercent(int percent)
{
    if (percent < 25) percent = 25;
    if (percent > 400) percent = 400;
    s_renderScalePercent = percent;
}

static std::atomic<int> s_probeDrawLimit{0}; // PROBE-T63
static std::atomic<bool> s_probeDumpReq{false}; // PROBE-T63
static std::atomic<uint32_t> s_probeLast3dCount{0}; // PROBE-T63

// DIAG-PSUN1 begin: 3x3 grid of 4x4 pixel blocks copied from a sampled texture, read back after the slot fence
constexpr uint32_t kPsunSlots = 4u;                        // DIAG-PSUN1: upper bound on frames in flight
constexpr uint32_t kPsunPerSlot = 8u;                      // DIAG-PSUN1
constexpr VkDeviceSize kPsunBlockBytes = 4u * 4u * 4u;     // DIAG-PSUN1
constexpr VkDeviceSize kPsunProbeBytes = 9u * kPsunBlockBytes; // DIAG-PSUN1
struct PsunSlot // DIAG-PSUN1
{
    BufferCopy buf;
    uint32_t count = 0;
    uint64_t frame[kPsunPerSlot]{};
    uint32_t kind[kPsunPerSlot]{};
};
struct PsunResult // DIAG-PSUN1
{
    uint64_t frame = 0;
    uint32_t kind = 0;
    uint8_t rgba[36]{};
};
static PsunSlot s_psunSlots[kPsunSlots];                   // DIAG-PSUN1
static PsunResult s_psunResults[kPsunSlots * kPsunPerSlot]; // DIAG-PSUN1
static uint32_t s_psunResultCount = 0u;                    // DIAG-PSUN1

void psunCollect(uint32_t frameIdx) // DIAG-PSUN1: call only after this slot's fence has completed
{
    if (frameIdx >= kPsunSlots)
        return;
    PsunSlot &slot = s_psunSlots[frameIdx];
    for (uint32_t i = 0; i < slot.count && s_psunResultCount < kPsunSlots * kPsunPerSlot; ++i)
    {
        PsunResult &r = s_psunResults[s_psunResultCount++];
        r.frame = slot.frame[i];
        r.kind = slot.kind[i];
        const uint8_t *src = static_cast<const uint8_t *>(slot.buf.mapped) + i * kPsunProbeBytes;
        for (uint32_t b = 0; b < 9u; ++b)
        {
            uint32_t sum[4] = {0u, 0u, 0u, 0u};
            for (uint32_t px = 0; px < 16u; ++px)
                for (uint32_t c = 0; c < 4u; ++c)
                    sum[c] += src[b * kPsunBlockBytes + px * 4u + c];
            for (uint32_t c = 0; c < 4u; ++c)
                r.rgba[b * 4u + c] = static_cast<uint8_t>(sum[c] / 16u);
        }
    }
    slot.count = 0u;
}

bool psunPop(uint64_t *frame, uint32_t *kind, uint8_t *rgba36) // DIAG-PSUN1
{
    if (s_psunResultCount == 0u)
        return false;
    const PsunResult &r = s_psunResults[--s_psunResultCount];
    *frame = r.frame;
    *kind = r.kind;
    std::memcpy(rgba36, r.rgba, 36);
    return true;
}

void psunProbeTex(uint32_t texId, uint32_t kind, uint64_t frame) // DIAG-PSUN1
{
    if (!s_vk.initialized || !s_vk.frameActive || s_vk.cmd == VK_NULL_HANDLE || texId == 0u || s_vk.curFrame >= kPsunSlots)
        return;
    PsunSlot &slot = s_psunSlots[s_vk.curFrame];
    if (slot.count >= kPsunPerSlot)
        return;
    const GpuTexture *tex = s_vk.textures.find(texId);
    if (!tex || tex->width < 8 || tex->height < 8)
        return;
    if (slot.buf.mapped == nullptr &&
        (!createHostBuffer(kPsunProbeBytes * kPsunPerSlot, VK_BUFFER_USAGE_TRANSFER_DST_BIT, slot.buf) || slot.buf.mapped == nullptr))
        return;

    if (s_vk.inRenderPass)
    {
        vkCmdEndRendering(s_vk.cmd);
        s_vk.inRenderPass = false;
        invalidateCommandBufferState();
    }

    imageBarrier(s_vk.cmd, tex->image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT,
                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);

    VkBufferImageCopy regions[9]{};
    for (uint32_t b = 0; b < 9u; ++b)
    {
        const int cx = static_cast<int>(tex->width * (1u + 2u * (b % 3u)) / 6);
        const int cy = static_cast<int>(tex->height * (1u + 2u * (b / 3u)) / 6);
        regions[b].bufferOffset = slot.count * kPsunProbeBytes + b * kPsunBlockBytes;
        regions[b].imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        regions[b].imageOffset = {std::max(0, std::min(cx - 2, tex->width - 4)), std::max(0, std::min(cy - 2, tex->height - 4)), 0};
        regions[b].imageExtent = {4u, 4u, 1u};
    }
    vkCmdCopyImageToBuffer(s_vk.cmd, tex->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, slot.buf.buffer, 9u, regions);

    imageBarrier(s_vk.cmd, tex->image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

    VkMemoryBarrier2 hostBarrier{};
    hostBarrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    hostBarrier.srcStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
    hostBarrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    hostBarrier.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
    hostBarrier.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
    VkDependencyInfo dep{};
    dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dep.memoryBarrierCount = 1;
    dep.pMemoryBarriers = &hostBarrier;
    vkCmdPipelineBarrier2(s_vk.cmd, &dep);

    slot.frame[slot.count] = frame;
    slot.kind[slot.count] = kind;
    ++slot.count;
}
// DIAG-PSUN1 end

void beginFrame()
{
    if (!s_vk.initialized)
        return;

    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VkImage swapImg = VK_NULL_HANDLE;
    uint32_t w = 0, h = 0, frameIdx = 0;
    if (!ps2xSdlVkBeginRdFrame(&cmd, &swapImg, &w, &h, &frameIdx))
    {
        s_vk.frameActive = false;
        return;
    }

    if (s_vk.logEnabled) // PROBE-RDG4P
    {
        s_vk.curFrameWaitMs = ps2xSdlVkLastBeginWaitMs();
        s_vk.curFrameRecMs = 0.0;
        s_vk.curFrameDrawTicks = 0;
        s_vk.curFrameTexTicks = 0;
        s_vk.curFrameEndMs = 0.0;
        s_vk.curFrameDraws = 0;
        s_vk.curFrameDescHits = 0;
        s_vk.curFrameDescMisses = 0;
    }

    enhanceVerifyCollect(frameIdx); // PROBE-ENH1: this slot's fence has completed
    perfHudBeginFrame(frameIdx, cmd); // FEAT-PERFHUD
    psunCollect(frameIdx); // DIAG-PSUN1: this slot's fence has completed (no-op unless probes were recorded)

    s_vk.cmd = cmd;
    s_vk.swapImage = swapImg;
    s_vk.swapW = w; // FIX-R2
    s_vk.swapH = h; // FIX-R2
    s_vk.curFrame = frameIdx;
    s_vk.inRenderPass = false;
    s_vk.firstPassInFrame = true;
    s_vk.enhEmitPick = s_emitPickOn.load(std::memory_order_relaxed); // FEAT-T112
    s_vk.enhEmitRuntime = ps2xEnhanceOn() && ps2xEmittersHasEnabled(); // FEAT-T115
    s_vk.enhTrack = ps2xEnhanceOn() || ps2xEnhanceFgInputsOn() || s_vk.enhEmitPick || s_vk.enhEmitRuntime || ps2xCsBlurWanted(); // FEAT-ENH2 FEAT-ENH4 FEAT-FSR1 FEAT-T112 FEAT-T115 // FEAT-T222
    s_vk.seeThroughDraws.clear(); // FEAT-T60
    s_vk.additiveDraws.clear(); // FEAT-T62
    if (s_vk.enhEmitPick || s_vk.enhEmitRuntime || !s_vk.emitDraws.empty()) // FEAT-T112 FEAT-T115
        s_vk.emitDraws.clear();
    s_vk.stStatIncluded = 0;
    s_vk.stStatAdditive = 0;
    s_vk.stStatLowAlpha = 0;
    s_vk.stStatScreen = 0;
    s_vk.stStatZWrite = 0; // FEAT-T65
    s_vk.probe3dDrawIdx = 0; // PROBE-T63
    s_vk.ready3dTris = 0; // PROBE-T100
    s_vk.readySceneryInView = false; // PROBE-T102
    s_vk.readyHasOverlay = false; // PROBE-T102
    s_vk.readyOverlayAlpha = 0.0f; // PROBE-T102
    s_vk.readyOverlayRgb[0] = s_vk.readyOverlayRgb[1] = s_vk.readyOverlayRgb[2] = 0u; // PROBE-T102
    s_vk.readyOverlayTex = false; // PROBE-T102
    s_vk.probeEnhanceMarkerIdx = -1;
    s_vk.probeDrawOrder.clear();
    s_vk.probeDumpingThisFrame = s_probeDumpReq.exchange(false, std::memory_order_relaxed);
    {
        const RdEnhanceSettings stEnh = ps2xEnhanceSettings();
        s_vk.enhRecordSeeThrough = s_vk.enhTrack && stEnh.water.on && stEnh.water.seethrough;
        s_vk.enhRecordAdditive = s_vk.enhTrack && stEnh.dark.on; // FEAT-T111
        const int thresh = s_cutoutDepthThresh.load(std::memory_order_relaxed); // FEAT-T65
        s_vk.enhCutoutThresh = s_vk.enhRecordSeeThrough ? std::clamp(thresh, 0, 96) : 0; // FEAT-T65
    }
    ++s_vk.enhHostFrame; // FEAT-FSR1
    s_vk.enh3dCount = 0; // FEAT-ENH2
    s_vk.tvSnapCapture = false; // FIX-TV
    invalidateCommandBufferState(); // PERF-RDG4R
    s_vk.cachedDescSet = VK_NULL_HANDLE;

    // FIX-R2: compute scaled target size
    const int scalePct = getRenderScalePercent();
    const double scale = static_cast<double>(scalePct) / 100.0;
    uint32_t targetW = static_cast<uint32_t>(std::max(64.0, std::round(static_cast<double>(w) * scale)));
    uint32_t targetH = static_cast<uint32_t>(std::max(64.0, std::round(static_cast<double>(h) * scale)));

    VkPhysicalDeviceProperties devProps{};
    vkGetPhysicalDeviceProperties(s_vk.physicalDevice, &devProps);
    const uint32_t maxDim = devProps.limits.maxImageDimension2D;
    double factor = 1.0;
    if (maxDim > 0 && targetW > maxDim)
        factor = std::min(factor, static_cast<double>(maxDim) / static_cast<double>(targetW));
    if (maxDim > 0 && targetH > maxDim)
        factor = std::min(factor, static_cast<double>(maxDim) / static_cast<double>(targetH));
    const double pixelBudget = 8192.0 * 8192.0;
    const double currentPixels = static_cast<double>(targetW) * static_cast<double>(targetH);
    if (currentPixels > pixelBudget)
        factor = std::min(factor, std::sqrt(pixelBudget / currentPixels));

    if (factor < 1.0)
    {
        targetW = static_cast<uint32_t>(std::max(64.0, std::floor(static_cast<double>(targetW) * factor)));
        targetH = static_cast<uint32_t>(std::max(64.0, std::floor(static_cast<double>(targetH) * factor)));
        const int clampedPct = static_cast<int>(std::round((static_cast<double>(targetW) / static_cast<double>(w)) * 100.0));
        static bool s_clampedLogged = false;
        if (!s_clampedLogged)
        {
            s_clampedLogged = true;
            std::printf("[rdvk] render scale %d%% clamped to %d%%\n", scalePct, clampedPct);
        }
    }

    static bool s_initScaleLogged = false;
    if (!s_initScaleLogged)
    {
        s_initScaleLogged = true;
        std::printf("[rdvk] render scale=%d%% target %ux%u swapchain %ux%u\n",
                    scalePct, targetW, targetH, w, h);
    }

    if (!ensureTargets(targetW, targetH))
    {
        s_vk.frameActive = false;
        return;
    }

    // FIX-RDG3C: reset all per-frame descriptor pools and clear per-frame cache after the frame fence.
    for (VkDescriptorPool pool : s_vk.descPools[frameIdx])
        vkResetDescriptorPool(s_vk.device, pool, 0);
    s_vk.descPoolIdx[frameIdx] = 0;
    s_vk.descCaches[frameIdx].clear();
    if (s_vk.lastDescCacheFrame == frameIdx) // FIX-FG9
    {
        s_vk.lastDescCacheSet = VK_NULL_HANDLE;
        s_vk.lastDescCacheFrame = UINT32_MAX;
    }
    // FIX-V3G: safe discard unsubmitted batch cmds if frame was aborted
    for (uint32_t i = 0; i < s_vk.frameUploadCmd.size(); ++i)
    {
        if (s_vk.frameUploadCmd[i] != VK_NULL_HANDLE)
        {
            vkEndCommandBuffer(s_vk.frameUploadCmd[i]);
            s_vk.garbageCmds[i].push_back(s_vk.frameUploadCmd[i]);
            s_vk.frameUploadCmd[i] = VK_NULL_HANDLE;
        }
    }
    flushGarbage(frameIdx);
    s_vk.stagingCursors[frameIdx] = 0; // FIX-V3D
    applyPendingBufferWrites(frameIdx);
    s_vk.overlayVertexCursor = 0; // RDG2B

    if (s_vk.holdCaptureFromVkPending) // FEAT-T108
    {
        s_vk.holdCaptureFromVkPending = false;
        const bool useMsaa = (s_vk.msaaSamples > VK_SAMPLE_COUNT_1_BIT && s_vk.resolveImage != VK_NULL_HANDLE);
        VkImage srcImage = useMsaa ? s_vk.resolveImage : s_vk.colorImage;
        VkImageLayout &srcLayout = useMsaa ? s_vk.resolveLayout : s_vk.colorLayout;
        if (srcImage != VK_NULL_HANDLE && srcLayout != VK_IMAGE_LAYOUT_UNDEFINED && s_vk.targetW != 0u && s_vk.targetH != 0u)
        {
            const int wantW = static_cast<int>(s_vk.targetW);
            const int wantH = static_cast<int>(s_vk.targetH);
            if (s_vk.holdCopyTexId == 0u || s_vk.holdCopyW != wantW || s_vk.holdCopyH != wantH)
            {
                if (s_vk.holdCopyTexId != 0u)
                {
                    rdgfx_vk::freeTexture(s_vk.holdCopyTexId);
                    s_vk.holdCopyTexId = 0u;
                }
                SamplerKey samp{rdgfx::TextureFilter::Linear, rdgfx::TextureFilter::Linear,
                                rdgfx::TextureWrap::Clamp, rdgfx::TextureWrap::Clamp};
                s_vk.holdCopyTexId = createTexture2DInternal(nullptr, wantW, wantH, 1u, samp, false);
                s_vk.holdCopyW = wantW;
                s_vk.holdCopyH = wantH;
            }
            if (const GpuTexture *tex = s_vk.textures.find(s_vk.holdCopyTexId))
            {
                if (srcLayout != VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL)
                {
                    imageBarrier(cmd, srcImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT,
                                 srcLayout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
                }
                imageBarrier(cmd, tex->image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                             VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                             VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                             VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
                VkImageBlit blit{};
                blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                blit.srcOffsets[0] = {0, 0, 0};
                blit.srcOffsets[1] = {wantW, wantH, 1};
                blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                blit.dstOffsets[0] = {0, 0, 0};
                blit.dstOffsets[1] = {wantW, wantH, 1};
                vkCmdBlitImage(cmd,
                               srcImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                               tex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                               1, &blit, VK_FILTER_NEAREST);
                imageBarrier(cmd, tex->image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                             VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                             VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                             VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                imageBarrier(cmd, srcImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                             VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT,
                             VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                             VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                             VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
                srcLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
                s_vk.holdCopyValid = true;
            }
        }
    }
    else if (s_vk.holdCaptureFromCpuPending) // FEAT-T108
    {
        s_vk.holdCaptureFromCpuPending = false;
        if (s_vk.holdPendingCpuW > 0 && s_vk.holdPendingCpuH > 0 &&
            s_vk.holdPendingCpuRgba.size() == static_cast<size_t>(s_vk.holdPendingCpuW) * static_cast<size_t>(s_vk.holdPendingCpuH) * 4u)
        {
            if (s_vk.holdCopyTexId != 0u)
            {
                rdgfx_vk::freeTexture(s_vk.holdCopyTexId);
                s_vk.holdCopyTexId = 0u;
            }
            SamplerKey samp{rdgfx::TextureFilter::Linear, rdgfx::TextureFilter::Linear,
                            rdgfx::TextureWrap::Clamp, rdgfx::TextureWrap::Clamp};
            s_vk.holdCopyTexId = createTexture2DInternal(s_vk.holdPendingCpuRgba.data(),
                                                         s_vk.holdPendingCpuW, s_vk.holdPendingCpuH, 1u, samp, false);
            s_vk.holdCopyW = s_vk.holdPendingCpuW;
            s_vk.holdCopyH = s_vk.holdPendingCpuH;
            s_vk.holdCopyValid = (s_vk.holdCopyTexId != 0u);
        }
        s_vk.holdPendingCpuRgba.clear();
        s_vk.holdPendingCpuRgba.shrink_to_fit();
    }

    s_vk.frameActive = true;
    if (s_vk.logEnabled) // PROBE-RDG4P
        s_vk.recStartQpc = probeQpcNow();
}

void endFrame()
{
    if (!s_vk.initialized || !s_vk.frameActive)
        return;
    s_probeLast3dCount.store(s_vk.probe3dDrawIdx, std::memory_order_relaxed); // PROBE-T63
    if (ps2xReadyLogEnabled()) // PROBE-T100 PROBE-T102
    {
        const auto nowTp = std::chrono::steady_clock::now();
        static bool s_hasPrevFrameTp = false;
        static std::chrono::steady_clock::time_point s_prevFrameTp{};
        if (s_hasPrevFrameTp)
        {
            const double dtMs = std::chrono::duration<double, std::milli>(nowTp - s_prevFrameTp).count();
            if (dtMs > 200.0)
            {
                ps2xReadyLog(nullptr, "gamestall", "dt=%.1f", dtMs);
            }
        }
        s_prevFrameTp = nowTp;
        s_hasPrevFrameTp = true;

        static bool s_readyHas3d = false;
        static uint32_t s_readyPrevBatches = 0;
        static uint64_t s_readyPrevTris = 0;
        const bool has3d = (s_vk.probe3dDrawIdx > 0u);
        if (has3d != s_readyHas3d)
        {
            if (has3d)
            {
                ps2xReadyLog(nullptr, "view3d", "state=resume batches=%u tris=%llu",
                             s_vk.probe3dDrawIdx, static_cast<unsigned long long>(s_vk.ready3dTris));
            }
            else
            {
                ps2xReadyLog(nullptr, "view3d", "state=stop batches=0 tris=0 prevBatches=%u prevTris=%llu",
                             s_readyPrevBatches, static_cast<unsigned long long>(s_readyPrevTris));
            }
            s_readyHas3d = has3d;
        }
        if (has3d)
        {
            s_readyPrevBatches = s_vk.probe3dDrawIdx;
            s_readyPrevTris = s_vk.ready3dTris;
        }

        if (ps2xReadyIsLevel())
        {
            const uint64_t rseq = ps2xReadyStageSeq();
            const double sinceMs = ps2xReadySinceEntryMs();
            if (rseq != 0 && sinceMs >= 0.0 && sinceMs <= 8000.0)
            {
                static uint64_t s_frameSeq = 0;
                static uint32_t s_frameLines = 0;
                static bool s_hasPrev = false;
                static uint32_t s_prevBatches = 0;
                static uint64_t s_prevTris = 0;
                static bool s_prevScnView = false;
                static int s_prevAlphaPct = -1;
                static uint8_t s_prevRgb[3] = {0, 0, 0};
                static bool s_prevTex = false;

                if (rseq != s_frameSeq)
                {
                    s_frameSeq = rseq;
                    s_frameLines = 0;
                    s_hasPrev = false;
                }

                if (s_frameLines < 400u)
                {
                    const uint32_t batches = s_vk.probe3dDrawIdx;
                    const uint64_t tris = s_vk.ready3dTris;
                    const bool scnView = s_vk.readySceneryInView;
                    const float alpha = s_vk.readyHasOverlay ? s_vk.readyOverlayAlpha : 0.0f;
                    const int alphaPct = static_cast<int>(std::lround(alpha * 100.0f));
                    const uint8_t r = s_vk.readyHasOverlay ? s_vk.readyOverlayRgb[0] : 0u;
                    const uint8_t g = s_vk.readyHasOverlay ? s_vk.readyOverlayRgb[1] : 0u;
                    const uint8_t b = s_vk.readyHasOverlay ? s_vk.readyOverlayRgb[2] : 0u;
                    const bool ftex = s_vk.readyHasOverlay && s_vk.readyOverlayTex;

                    const bool changed = !s_hasPrev ||
                                         batches != s_prevBatches ||
                                         tris != s_prevTris ||
                                         scnView != s_prevScnView ||
                                         alphaPct != s_prevAlphaPct ||
                                         r != s_prevRgb[0] || g != s_prevRgb[1] || b != s_prevRgb[2] ||
                                         ftex != s_prevTex;
                    if (changed)
                    {
                        s_hasPrev = true;
                        s_prevBatches = batches;
                        s_prevTris = tris;
                        s_prevScnView = scnView;
                        s_prevAlphaPct = alphaPct;
                        s_prevRgb[0] = r; s_prevRgb[1] = g; s_prevRgb[2] = b;
                        s_prevTex = ftex;
                        ++s_frameLines;
                        ps2xReadyLog(nullptr, "frame",
                                     "batches=%u tris=%llu scnView=%d fadeA=%.2f fadeRgb=%u,%u,%u fadeTex=%d",
                                     batches,
                                     static_cast<unsigned long long>(tris),
                                     scnView ? 1 : 0,
                                     alpha,
                                     static_cast<unsigned>(r),
                                     static_cast<unsigned>(g),
                                     static_cast<unsigned>(b),
                                     ftex ? 1 : 0);
                    }
                }
            }
        }
    }
    if (s_vk.probeDumpingThisFrame)
    {
        s_vk.probeDumpingThisFrame = false;
        std::error_code ec;
        std::filesystem::create_directories("logs", ec);
        std::ofstream f("logs/draw_order.txt", std::ios::trunc);
        uint32_t runs = 0;
        if (f.is_open())
        {
            auto sameState = [](const RdVkState::DrawOrderEntry &a, const RdVkState::DrawOrderEntry &b) {
                return a.blendEnable == b.blendEnable && a.eqRgb == b.eqRgb &&
                       a.srcRgb == b.srcRgb && a.dstRgb == b.dstRgb &&
                       a.depthTest == b.depthTest && a.depthMask == b.depthMask &&
                       a.depthFunc == b.depthFunc && a.uAtst == b.uAtst &&
                       a.uAref == b.uAref && a.uAtInvert == b.uAtInvert &&
                       a.uTex == b.uTex && a.uTcc == b.uTcc &&
                       a.uFixAlpha == b.uFixAlpha && a.persp == b.persp &&
                       a.cutoutThresh == b.cutoutThresh &&
                       std::strcmp(a.t62Class, b.t62Class) == 0;
            };
            bool markerWritten = false;
            const size_t n = s_vk.probeDrawOrder.size();
            size_t i = 0;
            while (i < n)
            {
                const auto &e0 = s_vk.probeDrawOrder[i];
                size_t j = i + 1;
                uint64_t sumVerts = e0.verts;
                while (j < n && sameState(e0, s_vk.probeDrawOrder[j]))
                {
                    sumVerts += s_vk.probeDrawOrder[j].verts;
                    ++j;
                }
                const uint32_t firstIdx = e0.idx;
                const uint32_t lastIdx = s_vk.probeDrawOrder[j - 1].idx;
                const uint32_t drawCount = static_cast<uint32_t>(j - i);
                if (!markerWritten && s_vk.probeEnhanceMarkerIdx >= 0 &&
                    static_cast<int>(firstIdx) > s_vk.probeEnhanceMarkerIdx)
                {
                    f << "--- ENHANCE / waterDraw after 3D draw " << s_vk.probeEnhanceMarkerIdx << " ---\n";
                    markerWritten = true;
                }
                f << firstIdx << "-" << lastIdx
                  << " draws=" << drawCount
                  << " verts=" << sumVerts
                  << " class=" << e0.t62Class
                  << " blend=" << (e0.blendEnable ? 1 : 0)
                  << " eq=" << static_cast<int>(e0.eqRgb)
                  << " src=" << static_cast<int>(e0.srcRgb)
                  << " dst=" << static_cast<int>(e0.dstRgb)
                  << " zTest=" << (e0.depthTest ? 1 : 0)
                  << " zMask=" << (e0.depthMask ? 1 : 0)
                  << " zFunc=" << static_cast<int>(e0.depthFunc)
                  << " atst=" << e0.uAtst
                  << " aref=" << e0.uAref
                  << " atInv=" << e0.uAtInvert
                  << " tex=" << e0.uTex
                  << " tcc=" << e0.uTcc
                  << " fixA=" << e0.uFixAlpha
                  << " persp=" << (e0.persp ? 1 : 0)
                  << " cutout=" << e0.cutoutThresh
                  << "\n";
                ++runs;
                if (!markerWritten && s_vk.probeEnhanceMarkerIdx >= 0 &&
                    static_cast<int>(lastIdx) >= s_vk.probeEnhanceMarkerIdx)
                {
                    f << "--- ENHANCE / waterDraw after 3D draw " << s_vk.probeEnhanceMarkerIdx << " ---\n";
                    markerWritten = true;
                }
                i = j;
            }
            if (!markerWritten && s_vk.probeEnhanceMarkerIdx >= 0)
                f << "--- ENHANCE / waterDraw after 3D draw " << s_vk.probeEnhanceMarkerIdx << " ---\n";
        }
        ps2xSafeLog("[probe] draw order written: %u draws, %u runs\n",
                    static_cast<unsigned>(s_vk.probeDrawOrder.size()), runs);
    }

    // FIX-TV
    if (rdTvFxOn() && s_vk.tvSnapCapture && s_vk.targetW != 0u && s_vk.targetH != 0u)
    {
        uint32_t pw = 0u, ph = 0u;
        ::ps2xRdGetPresentSize(pw, ph);
        const int wantW = (pw > 0u) ? static_cast<int>(pw * 2u) : 1024;
        const int wantH = (ph > 0u) ? static_cast<int>(ph * 2u) : 896;
        if (s_vk.tvSnapTexId == 0u || s_vk.tvSnapW != wantW || s_vk.tvSnapH != wantH)
        {
            if (s_vk.tvSnapTexId != 0u)
            {
                rdgfx_vk::freeTexture(s_vk.tvSnapTexId);
                s_vk.tvSnapTexId = 0u;
            }
            SamplerKey copySamp{rdgfx::TextureFilter::Linear, rdgfx::TextureFilter::Linear,
                                rdgfx::TextureWrap::Clamp, rdgfx::TextureWrap::Clamp};
            s_vk.tvSnapTexId = createTexture2DInternal(nullptr, wantW, wantH, 1u, copySamp, false);
            s_vk.tvSnapW = (s_vk.tvSnapTexId != 0u) ? wantW : 0;
            s_vk.tvSnapH = (s_vk.tvSnapTexId != 0u) ? wantH : 0;
        }
    }

    // FIX-V3G: submit batched upload commands before main frame command buffer
    if (s_vk.curFrame < s_vk.frameUploadCmd.size() && s_vk.frameUploadCmd[s_vk.curFrame] != VK_NULL_HANDLE)
    {
        VkCommandBuffer ucmd = s_vk.frameUploadCmd[s_vk.curFrame];
        vkEndCommandBuffer(ucmd);
        VkSubmitInfo si{};
        si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        si.commandBufferCount = 1;
        si.pCommandBuffers = &ucmd;
        vkQueueSubmit(s_vk.queue, 1, &si, VK_NULL_HANDLE);
        probe_v3b::cntAsyncUpload++;
        s_vk.garbageCmds[s_vk.curFrame].push_back(ucmd);
        s_vk.frameUploadCmd[s_vk.curFrame] = VK_NULL_HANDLE;
    }

    int64_t endStartQpc = 0; // PROBE-RDG4P
    if (s_vk.logEnabled)
    {
        endStartQpc = probeQpcNow();
        s_vk.curFrameRecMs = (s_vk.recStartQpc != 0) ? probeQpcToMs(endStartQpc - s_vk.recStartQpc) : 0.0;
    }

    const float holdOverlayAlpha = ::ps2xLevelHoldOverlayAlpha(); // FEAT-T104 FEAT-T108
    if (holdOverlayAlpha > 0.001f && s_vk.holdCopyValid && s_vk.holdCopyTexId != 0u &&
        s_vk.holdCopyW > 0 && s_vk.holdCopyH > 0 && s_vk.targetW != 0u && s_vk.targetH != 0u)
    {
        const uint8_t aByte = static_cast<uint8_t>(std::clamp(std::lround(holdOverlayAlpha * 255.0f), 1L, 255L));
        drawTextureOverlay(s_vk.holdCopyTexId, s_vk.holdCopyW, s_vk.holdCopyH,
                           0.0f, 0.0f, static_cast<float>(s_vk.holdCopyW), static_cast<float>(s_vk.holdCopyH),
                           0.0f, 0.0f, static_cast<float>(s_vk.targetW), static_cast<float>(s_vk.targetH), aByte);
    }

    if (s_vk.inRenderPass)
    {
        vkCmdEndRendering(s_vk.cmd);
        s_vk.inRenderPass = false;
        invalidateCommandBufferState(); // PERF-RDG4R
    }
    else if (s_vk.firstPassInFrame)
    {
        const bool useMsaa = (s_vk.msaaSamples > VK_SAMPLE_COUNT_1_BIT && s_vk.resolveImage != VK_NULL_HANDLE);
        const VkImageLayout curLayout = useMsaa ? s_vk.resolveLayout : s_vk.colorLayout;
        if (curLayout == VK_IMAGE_LAYOUT_UNDEFINED)
        {
            ensureRenderPass(true, 0.0f, 0.0f, 0.0f, 1.0f);
            vkCmdEndRendering(s_vk.cmd);
            s_vk.inRenderPass = false;
            invalidateCommandBufferState(); // PERF-RDG4R
        }
    }

    const bool useMsaa = (s_vk.msaaSamples > VK_SAMPLE_COUNT_1_BIT && s_vk.resolveImage != VK_NULL_HANDLE); // RDG2B
    VkImage srcImage = useMsaa ? s_vk.resolveImage : s_vk.colorImage;
    VkImageLayout &srcLayout = useMsaa ? s_vk.resolveLayout : s_vk.colorLayout;

    imageBarrier(s_vk.cmd, srcImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT,
                 srcLayout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    srcLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;

    // FIX-TV
    if (rdTvFxOn() && s_vk.tvSnapCapture)
    {
        const GpuTexture *snapTex = (s_vk.tvSnapTexId != 0u) ? s_vk.textures.find(s_vk.tvSnapTexId) : nullptr;
        if (snapTex && srcImage != VK_NULL_HANDLE && s_vk.targetW != 0u && s_vk.targetH != 0u &&
            s_vk.tvSnapW > 0 && s_vk.tvSnapH > 0)
        {
            imageBarrier(s_vk.cmd, snapTex->image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                         VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                         VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);

            VkImageBlit snapBlit{};
            snapBlit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            snapBlit.srcOffsets[0] = {0, 0, 0};
            snapBlit.srcOffsets[1] = {static_cast<int32_t>(s_vk.targetW), static_cast<int32_t>(s_vk.targetH), 1};
            snapBlit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            snapBlit.dstOffsets[0] = {0, 0, 0};
            snapBlit.dstOffsets[1] = {s_vk.tvSnapW, s_vk.tvSnapH, 1};
            vkCmdBlitImage(s_vk.cmd,
                           srcImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           snapTex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                           1, &snapBlit, VK_FILTER_LINEAR);

            imageBarrier(s_vk.cmd, snapTex->image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                         VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

            s_vk.tvSnapValid = true;
        }
    }

    imageBarrier(s_vk.cmd, s_vk.swapImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                 VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);

    // FIX-R2b: guard against zero-extent blit before swapchain exists
    if (s_vk.swapW != 0 && s_vk.swapH != 0 && s_vk.targetW != 0 && s_vk.targetH != 0)
    {
        VkImageBlit blit{};
        blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        blit.srcOffsets[0] = {0, 0, 0};
        blit.srcOffsets[1] = {static_cast<int32_t>(s_vk.targetW), static_cast<int32_t>(s_vk.targetH), 1};
        blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        blit.dstOffsets[0] = {0, 0, 0};
        blit.dstOffsets[1] = {static_cast<int32_t>(s_vk.swapW), static_cast<int32_t>(s_vk.swapH), 1}; // FIX-R2
        const VkFilter blitFilter = (s_vk.targetW == s_vk.swapW && s_vk.targetH == s_vk.swapH) // FIX-R2
                                        ? VK_FILTER_NEAREST
                                        : VK_FILTER_LINEAR;
        vkCmdBlitImage(s_vk.cmd,
                       srcImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       s_vk.swapImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                       1, &blit, blitFilter); // FIX-R2
    }

#if defined(PS2X_HAS_IMGUI) // DBG1
    ps2xSdlImGuiRecord(s_vk.cmd, s_vk.swapImage, ps2xSdlVkCurrentSwapView(), s_vk.swapW, s_vk.swapH); // FIX-R2
#endif // DBG1

    // FEAT-FSR2: the frame generation swapchain takes its images in SHADER_READ_ONLY, not PRESENT_SRC.
    const bool fsrSwap = ::ps2xFsrVkActive();
    imageBarrier(s_vk.cmd, s_vk.swapImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                 fsrSwap ? VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT : VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT,
                 fsrSwap ? VK_ACCESS_2_SHADER_READ_BIT : 0,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                 fsrSwap ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);

    perfHudEndFrame(s_vk.enh3dCount > 0u); // FEAT-PERFHUD
    ps2xSdlVkEndRdFrame();
    s_vk.frameActive = false;
    s_vk.lastPresentWasVk = true; // FEAT-T108
    if (holdOverlayAlpha <= 0.001f)
        s_vk.hasLastLiveVkFrame = true;

    ++s_vk.statFrames;
    if (s_vk.logEnabled)
    {
        // PROBE-RDG4P
        s_vk.curFrameEndMs = probeQpcToMs(probeQpcNow() - endStartQpc);
        const double curDrawMs = probeQpcToMs(s_vk.curFrameDrawTicks);
        const double curTexMs = probeQpcToMs(s_vk.curFrameTexTicks);

        ++s_vk.winFrames;
        s_vk.winWaitSumMs += s_vk.curFrameWaitMs;
        s_vk.winWaitMaxMs = std::max(s_vk.winWaitMaxMs, s_vk.curFrameWaitMs);
        s_vk.winRecSumMs += s_vk.curFrameRecMs;
        s_vk.winRecMaxMs = std::max(s_vk.winRecMaxMs, s_vk.curFrameRecMs);
        s_vk.winDrawSumMs += curDrawMs;
        s_vk.winDrawMaxMs = std::max(s_vk.winDrawMaxMs, curDrawMs);
        s_vk.winTexSumMs += curTexMs;
        s_vk.winTexMaxMs = std::max(s_vk.winTexMaxMs, curTexMs);
        s_vk.winEndSumMs += s_vk.curFrameEndMs;
        s_vk.winEndMaxMs = std::max(s_vk.winEndMaxMs, s_vk.curFrameEndMs);
        s_vk.winDrawsSum += s_vk.curFrameDraws;
        s_vk.winDrawsMax = std::max(s_vk.winDrawsMax, s_vk.curFrameDraws);
        s_vk.winDescHitsSum += s_vk.curFrameDescHits;
        s_vk.winDescHitsMax = std::max(s_vk.winDescHitsMax, s_vk.curFrameDescHits);
        s_vk.winDescMissesSum += s_vk.curFrameDescMisses;
        s_vk.winDescMissesMax = std::max(s_vk.winDescMissesMax, s_vk.curFrameDescMisses);

        auto now = std::chrono::steady_clock::now();
        if (std::chrono::duration_cast<std::chrono::seconds>(now - s_vk.lastLogTime).count() >= 1)
        {
            double bufMB = static_cast<double>(s_vk.totalBufBytes) / (1024.0 * 1024.0);
            const double invFrames = s_vk.winFrames > 0 ? (1.0 / static_cast<double>(s_vk.winFrames)) : 0.0; // PROBE-RDG4P
            std::printf("[rdvk] frames=%llu draws=%llu pipelines=%zu bufMB=%.2f"
                        " dIdx=%llu dArr=%llu noFrame=%llu noPass=%llu noPipeline=%llu noVb=%llu noIb=%llu noDesc=%llu zeroCount=%llu"
                        " clears=%llu binds=%llu texCreated=%llu vbUpd=%llu uniformSets=%llu passBegun=%llu asyncUp=%u"
                        " t_wait=%.2f/%.2f t_rec=%.2f/%.2f t_draw=%.2f/%.2f t_tex=%.2f/%.2f t_end=%.2f/%.2f"
                        " draws/f=%.1f/%llu descSets/f=%.1f+%.1f(max=%llu+%llu) pool=%llu/%llu backlog=%llu\n", // FIX-V3M
                        static_cast<unsigned long long>(s_vk.statFrames),
                        static_cast<unsigned long long>(s_vk.statDraws),
                        s_vk.pipelines.size(),
                        bufMB,
                        static_cast<unsigned long long>(s_vk.statDrawIdx),
                        static_cast<unsigned long long>(s_vk.statDrawArr),
                        static_cast<unsigned long long>(s_vk.statNoFrame),
                        static_cast<unsigned long long>(s_vk.statNoPass),
                        static_cast<unsigned long long>(s_vk.statNoPipeline),
                        static_cast<unsigned long long>(s_vk.statNoVb),
                        static_cast<unsigned long long>(s_vk.statNoIb),
                        static_cast<unsigned long long>(s_vk.statNoDesc),
                        static_cast<unsigned long long>(s_vk.statZeroCount),
                        static_cast<unsigned long long>(s_vk.statClears),
                        static_cast<unsigned long long>(s_vk.statBinds),
                        static_cast<unsigned long long>(s_vk.statTexCreated),
                        static_cast<unsigned long long>(s_vk.statVbUpd),
                        static_cast<unsigned long long>(s_vk.statUniformSets),
                        static_cast<unsigned long long>(s_vk.statPassBegun),
                        probe_v3b::cntAsyncUpload, // FIX-V3D
                        s_vk.winWaitSumMs * invFrames, s_vk.winWaitMaxMs,
                        s_vk.winRecSumMs * invFrames, s_vk.winRecMaxMs,
                        s_vk.winDrawSumMs * invFrames, s_vk.winDrawMaxMs,
                        s_vk.winTexSumMs * invFrames, s_vk.winTexMaxMs,
                        s_vk.winEndSumMs * invFrames, s_vk.winEndMaxMs,
                        static_cast<double>(s_vk.winDrawsSum) * invFrames,
                        static_cast<unsigned long long>(s_vk.winDrawsMax),
                        static_cast<double>(s_vk.winDescHitsSum) * invFrames,
                        static_cast<double>(s_vk.winDescMissesSum) * invFrames,
                        static_cast<unsigned long long>(s_vk.winDescHitsMax),
                        static_cast<unsigned long long>(s_vk.winDescMissesMax),
                        static_cast<unsigned long long>(s_vk.statTexPoolHit), // FIX-V3E
                        static_cast<unsigned long long>(s_vk.statTexPoolMiss), // FIX-V3E
                        static_cast<unsigned long long>(s_vk.statBacklogMax)); // FIX-V3M
            s_vk.winFrames = 0;
            s_vk.winWaitSumMs = s_vk.winWaitMaxMs = 0.0;
            s_vk.winRecSumMs = s_vk.winRecMaxMs = 0.0;
            s_vk.winDrawSumMs = s_vk.winDrawMaxMs = 0.0;
            s_vk.winTexSumMs = s_vk.winTexMaxMs = 0.0;
            s_vk.winEndSumMs = s_vk.winEndMaxMs = 0.0;
            s_vk.winDrawsSum = s_vk.winDrawsMax = 0;
            s_vk.winDescHitsSum = s_vk.winDescHitsMax = 0;
            s_vk.winDescMissesSum = s_vk.winDescMissesMax = 0;
            s_vk.statBacklogMax = s_vk.garbageBufBacklog.size() + s_vk.garbageTexBacklog.size(); // FIX-V3M
            s_vk.lastLogTime = now;
        }
    }
}

bool initShader() { return init(); }
bool isShaderReady() { return s_vk.shaderReady; }
void enableShader() {}
void disableShader() {}

bool hasUniform(rdgfx::Uniform) { return true; }

void setUniformInt(rdgfx::Uniform u, int v)
{
    if (u == rdgfx::Uniform::AtInvert && fg6StateCacheEnabled()) // FIX-FG8: pass via firstInstance
    {
        if (s_vk.lastPcValid && s_vk.curAtInvert == v)
        {
            if (fg5ProfActive()) ps2xRdDrawProfAddFg6(0, 1);
            return;
        }
        ++s_vk.statUniformSets;
        s_vk.curAtInvert = v;
        return;
    }
    if (fg6StateCacheEnabled() && s_vk.lastPcValid) // FEAT-FG6
    {
        bool same = false;
        switch (u)
        {
        case rdgfx::Uniform::Mode2d: same = (s_vk.pc.uMode2d == v); break;
        case rdgfx::Uniform::Atst: same = (s_vk.pc.uAtst == v); break;
        case rdgfx::Uniform::Aref: same = (s_vk.pc.uAref == v); break;
        case rdgfx::Uniform::AtInvert: same = (s_vk.pc.uAtInvert == v); break;
        case rdgfx::Uniform::PalMode: same = (s_vk.pc.uPalMode == v); break;
        case rdgfx::Uniform::PalFallback: same = (s_vk.pc.uPalFallback == v); break;
        case rdgfx::Uniform::Tex: same = (s_vk.pc.uTex == v); break;
        case rdgfx::Uniform::Tfx: same = (s_vk.pc.uTfx == v); break;
        case rdgfx::Uniform::Tcc: same = (s_vk.pc.uTcc == v); break;
        default: break;
        }
        if (same)
        {
            if (fg5ProfActive()) ps2xRdDrawProfAddFg6(0, 1);
            return;
        }
    }
    ++s_vk.statUniformSets; // PROBE-RDG3B
    s_vk.dirtyPushConstants = true;
    s_vk.curAtInvert = 0; // FIX-FG8
    s_vk.lastPcHadCutoutOverride = false; // FEAT-T65 // PERF-RDG4R
    switch (u)
    {
    case rdgfx::Uniform::Mode2d: s_vk.pc.uMode2d = v; break;
    case rdgfx::Uniform::Atst: s_vk.pc.uAtst = v; break;
    case rdgfx::Uniform::Aref: s_vk.pc.uAref = v; break;
    case rdgfx::Uniform::AtInvert: s_vk.pc.uAtInvert = v; break;
    case rdgfx::Uniform::PalMode: s_vk.pc.uPalMode = v; break;
    case rdgfx::Uniform::PalFallback: s_vk.pc.uPalFallback = v; break;
    case rdgfx::Uniform::Tex: s_vk.pc.uTex = v; break;
    case rdgfx::Uniform::Tfx: s_vk.pc.uTfx = v; break;
    case rdgfx::Uniform::Tcc: s_vk.pc.uTcc = v; break;
    default: break;
    }
}

void setUniformFloat(rdgfx::Uniform u, float v)
{
    if (fg6StateCacheEnabled() && s_vk.lastPcValid) // FEAT-FG6
    {
        bool same = false;
        switch (u)
        {
        case rdgfx::Uniform::ZBias: same = (s_vk.pc.uZBias == v); break;
        case rdgfx::Uniform::FixAlpha: same = (s_vk.pc.uFixAlpha == v); break;
        default: break;
        }
        if (same)
        {
            if (fg5ProfActive()) ps2xRdDrawProfAddFg6(0, 1);
            return;
        }
    }
    ++s_vk.statUniformSets; // PROBE-RDG3B
    s_vk.dirtyPushConstants = true;
    s_vk.curAtInvert = 0; // FIX-FG8
    s_vk.lastPcHadCutoutOverride = false; // FEAT-T65 // PERF-RDG4R
    switch (u)
    {
    case rdgfx::Uniform::ZBias: s_vk.pc.uZBias = v; break;
    case rdgfx::Uniform::FixAlpha: s_vk.pc.uFixAlpha = v; break;
    default: break;
    }
}

void setUniformVec2(rdgfx::Uniform u, const float *v)
{
    if (!v) return;
    if (fg6StateCacheEnabled() && s_vk.lastPcValid) // FEAT-FG6
    {
        bool same = false;
        if (u == rdgfx::Uniform::FbSize)
            same = (s_vk.pc.uFbSize[0] == v[0] && s_vk.pc.uFbSize[1] == v[1]);
        else if (u == rdgfx::Uniform::VpZ)
            same = (s_vk.pc.uVpZ[0] == v[0] && s_vk.pc.uVpZ[1] == v[1]);
        if (same)
        {
            if (fg5ProfActive()) ps2xRdDrawProfAddFg6(0, 1);
            return;
        }
    }
    ++s_vk.statUniformSets; // PROBE-RDG3B
    s_vk.dirtyPushConstants = true;
    s_vk.curAtInvert = 0; // FIX-FG8
    s_vk.lastPcHadCutoutOverride = false; // FEAT-T65 // PERF-RDG4R
    if (u == rdgfx::Uniform::FbSize)
    {
        s_vk.pc.uFbSize[0] = v[0];
        s_vk.pc.uFbSize[1] = v[1];
    }
    else if (u == rdgfx::Uniform::VpZ)
    {
        s_vk.pc.uVpZ[0] = v[0];
        s_vk.pc.uVpZ[1] = v[1];
    }
}

void setUniformVec3Immediate(rdgfx::Uniform u, const float *v)
{
    if (!v) return;
    if (fg6StateCacheEnabled() && s_vk.lastPcValid && u == rdgfx::Uniform::Flip) // FEAT-FG6
    {
        if (s_vk.pc.uFlip[0] == v[0] && s_vk.pc.uFlip[1] == v[1] && s_vk.pc.uFlip[2] == v[2])
        {
            if (fg5ProfActive()) ps2xRdDrawProfAddFg6(0, 1);
            return;
        }
    }
    ++s_vk.statUniformSets; // PROBE-RDG3B
    s_vk.dirtyPushConstants = true;
    s_vk.curAtInvert = 0; // FIX-FG8
    s_vk.lastPcHadCutoutOverride = false; // FEAT-T65 // PERF-RDG4R
    if (u == rdgfx::Uniform::Flip)
    {
        s_vk.pc.uFlip[0] = v[0];
        s_vk.pc.uFlip[1] = v[1];
        s_vk.pc.uFlip[2] = v[2];
        s_vk.pc.uFlip[3] = 0.0f;
    }
}

void setUniformVec4(rdgfx::Uniform u, const float *v)
{
    if (!v) return;
    if (fg6StateCacheEnabled() && s_vk.lastPcValid) // FEAT-FG6
    {
        bool same = false;
        if (u == rdgfx::Uniform::VpA)
            same = (std::memcmp(s_vk.pc.uVpA, v, 4 * sizeof(float)) == 0);
        else if (u == rdgfx::Uniform::VpB)
            same = (std::memcmp(s_vk.pc.uVpB, v, 4 * sizeof(float)) == 0);
        if (same)
        {
            if (fg5ProfActive()) ps2xRdDrawProfAddFg6(0, 1);
            return;
        }
    }
    ++s_vk.statUniformSets; // PROBE-RDG3B
    s_vk.dirtyPushConstants = true;
    s_vk.curAtInvert = 0; // FIX-FG8
    s_vk.lastPcHadCutoutOverride = false; // FEAT-T65 // PERF-RDG4R
    if (u == rdgfx::Uniform::VpA)
        std::memcpy(s_vk.pc.uVpA, v, 4 * sizeof(float));
    else if (u == rdgfx::Uniform::VpB)
        std::memcpy(s_vk.pc.uVpB, v, 4 * sizeof(float));
}

void setFog(float r, float g, float b, float enable) // FIX-E1c
{
    if (s_vk.pc.uFog[0] == r && s_vk.pc.uFog[1] == g && s_vk.pc.uFog[2] == b && s_vk.pc.uFog[3] == enable)
        return;
    s_vk.pc.uFog[0] = r;
    s_vk.pc.uFog[1] = g;
    s_vk.pc.uFog[2] = b;
    s_vk.pc.uFog[3] = enable;
    s_vk.dirtyPushConstants = true;
    s_vk.curAtInvert = 0; // FIX-FG8
    s_vk.lastPcHadCutoutOverride = false; // FEAT-T65
}

void flushBatch() {}

void getBackbufferSize(int &rw, int &rh)
{
    rw = static_cast<int>(s_vk.targetW);
    rh = static_cast<int>(s_vk.targetH);
}

void getWindowSize(int &w, int &h) // FIX-RDG3D
{
    w = static_cast<int>(s_vk.targetW);
    h = static_cast<int>(s_vk.targetH);
}

void setViewport(int x, int y, int w, int h)
{
    if (s_vk.vpX != x || s_vk.vpY != y || s_vk.vpW != w || s_vk.vpH != h) // PERF-RDG4R
    {
        s_vk.vpX = x;
        s_vk.vpY = y;
        s_vk.vpW = w;
        s_vk.vpH = h;
        s_vk.dirtyViewport = true;
    }
}

void setScissorTest(bool on)
{
    if (s_vk.scissorTest != on) // PERF-RDG4R
    {
        s_vk.scissorTest = on;
        s_vk.dirtyScissor = true;
    }
}

void setScissorRect(int x, int y, int w, int h)
{
    if (s_vk.scX != x || s_vk.scY != y || s_vk.scW != w || s_vk.scH != h) // PERF-RDG4R
    {
        s_vk.scX = x;
        s_vk.scY = y;
        s_vk.scW = w;
        s_vk.scH = h;
        s_vk.dirtyScissor = true;
    }
}

void setColorMask(bool r, bool g, bool b, bool a)
{
    uint8_t m = 0;
    if (r) m |= VK_COLOR_COMPONENT_R_BIT;
    if (g) m |= VK_COLOR_COMPONENT_G_BIT;
    if (b) m |= VK_COLOR_COMPONENT_B_BIT;
    if (a) m |= VK_COLOR_COMPONENT_A_BIT;
    if (s_vk.pipeKey.colorMask != m) // PERF-RDG4R
    {
        s_vk.pipeKey.colorMask = m;
        s_vk.dirtyPipeline = true;
    }
}

void setDepthTest(bool on)
{
    if (s_vk.pipeKey.depthTest != on) // PERF-RDG4R
    {
        s_vk.pipeKey.depthTest = on;
        s_vk.dirtyPipeline = true;
    }
}
void setDepthMask(bool on)
{
    if (s_vk.pipeKey.depthMask != on) // PERF-RDG4R
    {
        s_vk.pipeKey.depthMask = on;
        s_vk.dirtyPipeline = true;
    }
}
void setDepthFunc(rdgfx::DepthFunc func)
{
    if (s_vk.pipeKey.depthFunc != func) // PERF-RDG4R
    {
        s_vk.pipeKey.depthFunc = func;
        s_vk.dirtyPipeline = true;
    }
}

void setBlendAlpha()
{
    rdgfx_vk::setBlend(true,
             rdgfx::BlendFactor::SrcAlpha, rdgfx::BlendFactor::OneMinusSrcAlpha,
             rdgfx::BlendFactor::SrcAlpha, rdgfx::BlendFactor::OneMinusSrcAlpha,
             rdgfx::BlendEq::Add, rdgfx::BlendEq::Add);
}

void setBlend(bool enable,
              rdgfx::BlendFactor srcRgb,
              rdgfx::BlendFactor dstRgb,
              rdgfx::BlendFactor srcAlpha,
              rdgfx::BlendFactor dstAlpha,
              rdgfx::BlendEq eqRgb,
              rdgfx::BlendEq eqAlpha)
{
    if (s_vk.pipeKey.blendEnable != enable ||
        s_vk.pipeKey.srcRgb != srcRgb ||
        s_vk.pipeKey.dstRgb != dstRgb ||
        s_vk.pipeKey.srcAlpha != srcAlpha ||
        s_vk.pipeKey.dstAlpha != dstAlpha ||
        s_vk.pipeKey.eqRgb != eqRgb ||
        s_vk.pipeKey.eqAlpha != eqAlpha) // PERF-RDG4R
    {
        s_vk.pipeKey.blendEnable = enable;
        s_vk.pipeKey.srcRgb = srcRgb;
        s_vk.pipeKey.dstRgb = dstRgb;
        s_vk.pipeKey.srcAlpha = srcAlpha;
        s_vk.pipeKey.dstAlpha = dstAlpha;
        s_vk.pipeKey.eqRgb = eqRgb;
        s_vk.pipeKey.eqAlpha = eqAlpha;
        s_vk.dirtyPipeline = true;
    }
}

void setBackfaceCulling(bool on)
{
    if (s_vk.pipeKey.cull != on) // PERF-RDG4R
    {
        s_vk.pipeKey.cull = on;
        s_vk.dirtyPipeline = true;
    }
}

void clearScreenBuffers(float r, float g, float b, float a)
{
    ++s_vk.statClears; // PROBE-RDG3B
    if (!s_vk.frameActive)
        return;
    if (!s_vk.inRenderPass)
    {
        ensureRenderPass(true, r, g, b, a);
        return;
    }

    VkClearAttachment atts[2]{};
    atts[0].aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    atts[0].colorAttachment = 0;
    atts[0].clearValue.color.float32[0] = r;
    atts[0].clearValue.color.float32[1] = g;
    atts[0].clearValue.color.float32[2] = b;
    atts[0].clearValue.color.float32[3] = a;

    atts[1].aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    atts[1].clearValue.depthStencil = {1.0f, 0};

    VkClearRect rect{};
    rect.rect = computeVkScissor();
    rect.baseArrayLayer = 0;
    rect.layerCount = 1;
    if (rect.rect.extent.width > 0 && rect.rect.extent.height > 0)
        vkCmdClearAttachments(s_vk.cmd, 2, atts, 1, &rect);
}

// FIX-RDG3C: emulate GL VAO state (stores VBO on set/enableVertexAttribute and EBO on bindIndexBuffer).
uint32_t createVertexArray()
{
    return s_vk.vaos.allocate(GpuVao{}); // PERF-RDG4R
}

void bindVertexArray(uint32_t vao)
{
    if (s_vk.boundVao != vao) // PERF-RDG4R
    {
        s_vk.boundVao = vao;
        s_vk.dirtyVertexBuffer = true;
        s_vk.dirtyIndexBuffer = true;
    }
}

uint32_t createVertexBuffer(const void *data, int sizeBytes, bool)
{
    return createDynBuffer(data, sizeBytes, false);
}

void updateVertexBuffer(uint32_t vbo, const void *data, int sizeBytes, int offsetBytes)
{
    ++s_vk.statVbUpd; // PROBE-RDG3B
    updateDynBuffer(s_vk.vbos, vbo, data, sizeBytes, offsetBytes);
    s_vk.dirtyVertexBuffer = true; // PERF-RDG4R
}

void freeVertexBuffer(uint32_t vbo)
{
    freeDynBuffer(s_vk.vbos, vbo);
    s_vk.dirtyVertexBuffer = true; // PERF-RDG4R
}

uint32_t createIndexBuffer(const void *data, int sizeBytes, bool)
{
    return createDynBuffer(data, sizeBytes, true);
}

void updateIndexBuffer(uint32_t ebo, const void *data, int sizeBytes, int offsetBytes)
{
    updateDynBuffer(s_vk.ebos, ebo, data, sizeBytes, offsetBytes);
    s_vk.dirtyIndexBuffer = true; // PERF-RDG4R
}

void freeIndexBuffer(uint32_t ebo)
{
    freeDynBuffer(s_vk.ebos, ebo);
    s_vk.dirtyIndexBuffer = true; // PERF-RDG4R
}

void bindVertexBuffer(uint32_t vbo)
{
    if (s_vk.boundVbo != vbo) // PERF-RDG4R
    {
        s_vk.boundVbo = vbo;
        s_vk.dirtyVertexBuffer = true;
    }
}

// FIX-RDG3C
void bindIndexBuffer(uint32_t ebo)
{
    if (s_vk.boundEbo != ebo) // PERF-RDG4R
    {
        s_vk.boundEbo = ebo;
        s_vk.dirtyIndexBuffer = true;
    }
    if (s_vk.boundVao != 0)
    {
        if (GpuVao *vao = s_vk.vaos.find(s_vk.boundVao)) // PERF-RDG4R
        {
            if (vao->ebo != ebo)
            {
                vao->ebo = ebo;
                s_vk.dirtyIndexBuffer = true;
            }
        }
    }
}

void setVertexAttribute(uint32_t index, int, rdgfx::VertexAttrFormat, bool, int, int offsetBytes)
{
    if (s_vk.boundVao != 0 && s_vk.boundVbo != 0)
    {
        if (GpuVao *vao = s_vk.vaos.find(s_vk.boundVao)) // PERF-RDG4R
        {
            vao->vbo = s_vk.boundVbo;
            if (index == 0)
                vao->vbOffset = static_cast<VkDeviceSize>(std::max(0, offsetBytes));
            s_vk.dirtyVertexBuffer = true;
        }
    }
}

void enableVertexAttribute(uint32_t)
{
    if (s_vk.boundVao != 0 && s_vk.boundVbo != 0)
    {
        if (GpuVao *vao = s_vk.vaos.find(s_vk.boundVao)) // PERF-RDG4R
        {
            if (vao->vbo != s_vk.boundVbo)
            {
                vao->vbo = s_vk.boundVbo;
                s_vk.dirtyVertexBuffer = true;
            }
        }
    }
}

    // PROBE-RDG3B
    auto logFirstDraw = [](const char *kind, uint32_t first, uint32_t count)
    {
        if (!s_vk.logEnabled || s_vk.firstDrawLogged)
            return;
        s_vk.firstDrawLogged = true;
        VkRect2D vkSc = computeVkScissor();
        const uint32_t activeVbo = resolveBoundVbo(); // FIX-RDG3C
        const uint32_t activeEbo = resolveBoundEbo(); // FIX-RDG3C
        uint64_t vbHandle = 0;
        int vbSize = 0;
        if (const GpuBuffer *vbo = s_vk.vbos.find(activeVbo); vbo && s_vk.curFrame < vbo->copies.size())
        {
            vbHandle = reinterpret_cast<uint64_t>(vbo->copies[s_vk.curFrame].buffer);
            vbSize = vbo->sizeBytes;
        }
        uint64_t ibHandle = 0;
        int ibSize = 0;
        if (const GpuBuffer *ebo = s_vk.ebos.find(activeEbo); ebo && s_vk.curFrame < ebo->copies.size())
        {
            ibHandle = reinterpret_cast<uint64_t>(ebo->copies[s_vk.curFrame].buffer);
            ibSize = ebo->sizeBytes;
        }
        std::printf("[rdvk] firstDraw=%s target=%ux%u vp=(%d,%d,%d,%d) scOn=%d sc=(%d,%d,%d,%d) vkSc=(%d,%d,%u,%u)"
                    " vbId=%u vb=0x%llx vbSize=%d ibId=%u ib=0x%llx ibSize=%d first=%u count=%u\n",
                    kind,
                    s_vk.targetW, s_vk.targetH,
                    s_vk.vpX, s_vk.vpY, s_vk.vpW, s_vk.vpH,
                    s_vk.scissorTest ? 1 : 0,
                    s_vk.scX, s_vk.scY, s_vk.scW, s_vk.scH,
                    vkSc.offset.x, vkSc.offset.y, vkSc.extent.width, vkSc.extent.height,
                    activeVbo, static_cast<unsigned long long>(vbHandle), vbSize,
                    activeEbo, static_cast<unsigned long long>(ibHandle), ibSize,
                    first, count);
    };

bool probeHandle3dDraw(uint32_t vertCount) // PROBE-T63: count, optionally dump, and enforce 3D draw limit
{
    const bool is3d = (s_vk.pc.uMode2d == 0) && (((s_vk.pipeKey.colorMask & 0x07u) != 0u) || s_vk.pipeKey.depthMask);
    if (!is3d)
        return true;
    const uint32_t drawIdx = ++s_vk.probe3dDrawIdx;
    s_vk.ready3dTris += vertCount / 3u; // PROBE-T100
    if (s_vk.probeDumpingThisFrame)
    {
        RdVkState::DrawOrderEntry e{};
        e.idx = drawIdx;
        e.verts = vertCount;
        e.blendEnable = s_vk.pipeKey.blendEnable;
        e.eqRgb = s_vk.pipeKey.eqRgb;
        e.srcRgb = s_vk.pipeKey.srcRgb;
        e.dstRgb = s_vk.pipeKey.dstRgb;
        e.depthTest = s_vk.pipeKey.depthTest;
        e.depthMask = s_vk.pipeKey.depthMask;
        e.depthFunc = s_vk.pipeKey.depthFunc;
        e.uAtst = s_vk.pc.uAtst;
        e.uAref = s_vk.pc.uAref;
        e.uAtInvert = s_vk.pc.uAtInvert;
        e.uTex = s_vk.pc.uTex;
        e.uTcc = s_vk.pc.uTcc;
        e.uFixAlpha = s_vk.pc.uFixAlpha;
        e.persp = (s_vk.pc.uVpB[3] > 0.5f);
        e.cutoutThresh = s_vk.curDrawCutoutOverride ? s_vk.enhCutoutThresh : 0; // FEAT-T65
        if (!e.blendEnable && e.depthMask)
            e.t62Class = "opaque";
        else if (!e.depthTest || e.depthFunc == rdgfx::DepthFunc::Always || !e.persp || e.uTex == 0)
            e.t62Class = "screen";
        else if (e.blendEnable && (e.eqRgb != rdgfx::BlendEq::Add || e.dstRgb == rdgfx::BlendFactor::One))
            e.t62Class = "additive";
        else if (e.uFixAlpha >= 0.0f || e.uTcc == 0)
            e.t62Class = "lowalpha";
        else if (e.depthMask) // FEAT-T65
            e.t62Class = "zwrite";
        else
            e.t62Class = "included";
        s_vk.probeDrawOrder.push_back(e);
    }
    const int limit = s_probeDrawLimit.load(std::memory_order_relaxed);
    if (limit > 0 && static_cast<int>(drawIdx) > limit)
        return false;
    return true;
}

void probeTrack2dOverlay(bool indexed, uint32_t first, uint32_t count, VkIndexType idxType) // PROBE-T102
{
    if (s_vk.pc.uMode2d == 0 || (s_vk.pipeKey.colorMask & 0x07u) == 0u || count < 3u || count > 64u)
        return;
    if (!ps2xReadyIsLevel())
        return;
    const double sinceMs = ps2xReadySinceEntryMs();
    if (sinceMs < 0.0 || sinceMs > 8000.0)
        return;

    VkDeviceSize vbOff = 0;
    const uint32_t activeVbo = resolveBoundVbo(&vbOff);
    const GpuBuffer *vbo = s_vk.vbos.find(activeVbo);
    if (!vbo || s_vk.curFrame >= vbo->copies.size() || !vbo->copies[s_vk.curFrame].mapped)
        return;
    const uint8_t *vbBase = static_cast<const uint8_t *>(vbo->copies[s_vk.curFrame].mapped);

    const uint8_t *ibBase = nullptr;
    size_t ibSize = 0;
    if (indexed)
    {
        const uint32_t activeEbo = resolveBoundEbo();
        const GpuBuffer *ebo = s_vk.ebos.find(activeEbo);
        if (!ebo || s_vk.curFrame >= ebo->copies.size() || !ebo->copies[s_vk.curFrame].mapped)
            return;
        ibBase = static_cast<const uint8_t *>(ebo->copies[s_vk.curFrame].mapped);
        ibSize = static_cast<size_t>(ebo->sizeBytes);
    }

    float minX = 1e30f, minY = 1e30f, maxX = -1e30f, maxY = -1e30f;
    uint8_t maxA = 0u, bestR = 0u, bestG = 0u, bestB = 0u;
    for (uint32_t i = 0; i < count; ++i)
    {
        uint32_t vIdx = first + i;
        if (indexed)
        {
            if (idxType == VK_INDEX_TYPE_UINT32)
            {
                const size_t ioff = static_cast<size_t>(first + i) * 4u;
                if (ioff + 4u > ibSize) return;
                std::memcpy(&vIdx, ibBase + ioff, 4u);
            }
            else
            {
                const size_t ioff = static_cast<size_t>(first + i) * 2u;
                if (ioff + 2u > ibSize) return;
                uint16_t idx16 = 0;
                std::memcpy(&idx16, ibBase + ioff, 2u);
                vIdx = idx16;
            }
        }
        const size_t vByteOff = static_cast<size_t>(vbOff) + static_cast<size_t>(vIdx) * 32u;
        if (vByteOff + 32u > static_cast<size_t>(vbo->sizeBytes))
            return;
        float pos[2]{};
        uint8_t col[4]{};
        std::memcpy(pos, vbBase + vByteOff, 8u);
        std::memcpy(col, vbBase + vByteOff + 16u, 4u);
        minX = std::min(minX, pos[0]); maxX = std::max(maxX, pos[0]);
        minY = std::min(minY, pos[1]); maxY = std::max(maxY, pos[1]);
        if (i == 0u || col[3] >= maxA)
        {
            maxA = col[3];
            bestR = col[0];
            bestG = col[1];
            bestB = col[2];
        }
    }

    const float fbW = (s_vk.pc.uFbSize[0] > 1.0f) ? s_vk.pc.uFbSize[0] : static_cast<float>(s_vk.vpW > 0 ? s_vk.vpW : s_vk.targetW);
    const float fbH = (s_vk.pc.uFbSize[1] > 1.0f) ? s_vk.pc.uFbSize[1] : static_cast<float>(s_vk.vpH > 0 ? s_vk.vpH : s_vk.targetH);
    if (fbW <= 1.0f || fbH <= 1.0f)
        return;
    if ((maxX - minX) < fbW * 0.85f || (maxY - minY) < fbH * 0.85f)
        return;

    float effAlpha = 1.0f;
    if (s_vk.pipeKey.blendEnable)
    {
        if (s_vk.pc.uFixAlpha >= 0.0f)
            effAlpha = std::clamp(s_vk.pc.uFixAlpha, 0.0f, 1.0f);
        else
            effAlpha = std::clamp(static_cast<float>(maxA) / 255.0f, 0.0f, 1.0f);
    }
    if (!s_vk.readyHasOverlay || effAlpha >= s_vk.readyOverlayAlpha)
    {
        s_vk.readyHasOverlay = true;
        s_vk.readyOverlayAlpha = effAlpha;
        s_vk.readyOverlayRgb[0] = bestR;
        s_vk.readyOverlayRgb[1] = bestG;
        s_vk.readyOverlayRgb[2] = bestB;
        s_vk.readyOverlayTex = (s_vk.pc.uTex != 0);
    }
}

static void recordSeeThroughDraw(bool indexed, uint32_t first, uint32_t count, uint32_t firstInst, VkIndexType idxType) // FEAT-T60 FEAT-T62 FEAT-T65 FEAT-T111
{
    if ((!s_vk.enhRecordSeeThrough && !s_vk.enhRecordAdditive) || s_vk.pc.uMode2d != 0 ||
        (!s_vk.pipeKey.blendEnable && s_vk.pipeKey.depthMask) ||
        (s_vk.pipeKey.colorMask & 0x07u) == 0u ||
        s_vk.lastBoundVb == VK_NULL_HANDLE || s_vk.lastBoundDescSet == VK_NULL_HANDLE || !s_vk.lastVpValid)
        return;

    const bool isScreen = !s_vk.pipeKey.depthTest || s_vk.pipeKey.depthFunc == rdgfx::DepthFunc::Always ||
                          !(s_vk.pc.uVpB[3] > 0.5f) || s_vk.pc.uTex == 0;
    const bool isScreenGeo = !s_vk.pipeKey.depthTest || s_vk.pipeKey.depthFunc == rdgfx::DepthFunc::Always ||
                             !(s_vk.pc.uVpB[3] > 0.5f);
    const bool isAdditive = s_vk.pipeKey.blendEnable &&
                            (s_vk.pipeKey.eqRgb != rdgfx::BlendEq::Add || s_vk.pipeKey.dstRgb == rdgfx::BlendFactor::One);
    const bool isLowAlpha = (s_vk.pc.uFixAlpha >= 0.0f) || (s_vk.pc.uTcc == 0);
    if (isAdditive && !isScreenGeo && (!isScreen || s_vk.enhRecordAdditive))
    {
        ++s_vk.stStatAdditive;
        RdVkState::SeeThroughDraw d{};
        d.pc = s_vk.pc;
        d.descSet = s_vk.lastBoundDescSet;
        d.vb = s_vk.lastBoundVb;
        d.vbOffset = s_vk.lastBoundVbOffset;
        if (indexed)
        {
            d.ib = s_vk.lastBoundIb;
            d.idxType = idxType;
        }
        d.vp = s_vk.lastVp;
        d.sc = computeVkScissor();
        d.depthFunc = s_vk.pipeKey.depthFunc;
        d.srcRgb = s_vk.pipeKey.srcRgb;
        d.eqRgb = s_vk.pipeKey.eqRgb;
        d.cull = s_vk.pipeKey.cull;
        d.indexed = indexed;
        d.first = first;
        d.count = count;
        d.firstInst = firstInst;
        s_vk.additiveDraws.push_back(d);
    }
    else if (!s_vk.enhRecordSeeThrough)
    {
        return;
    }
    else if (isScreen)
    {
        ++s_vk.stStatScreen;
    }
    else if (isLowAlpha)
    {
        ++s_vk.stStatLowAlpha;
    }
    else if (s_vk.pipeKey.depthMask) // FEAT-T65: depth-writing draws are already in scene depth
    {
        ++s_vk.stStatZWrite;
    }
    else
    {
        ++s_vk.stStatIncluded;
        RdVkState::SeeThroughDraw d{}; // FEAT-T61
        d.pc = s_vk.pc;
        d.descSet = s_vk.lastBoundDescSet;
        d.vb = s_vk.lastBoundVb;
        d.vbOffset = s_vk.lastBoundVbOffset;
        if (indexed)
        {
            d.ib = s_vk.lastBoundIb;
            d.idxType = idxType;
        }
        d.vp = s_vk.lastVp;
        d.sc = computeVkScissor();
        d.depthFunc = s_vk.pipeKey.depthFunc;
        d.cull = s_vk.pipeKey.cull;
        d.indexed = indexed;
        d.first = first;
        d.count = count;
        d.firstInst = firstInst;
        s_vk.seeThroughDraws.push_back(d);
    }
}

static void recordEmitDraw(bool indexed, uint32_t first, uint32_t count, VkIndexType idxType) // FEAT-T112 FEAT-T115
{
    if ((!s_vk.enhEmitPick && !s_vk.enhEmitRuntime) || s_vk.pc.uMode2d != 0 ||
        ((s_vk.pipeKey.colorMask & 0x07u) == 0u && !s_vk.pipeKey.depthMask) ||
        !s_vk.lastVpValid || count < 3u)
        return;

    const bool isAdditive = s_vk.pipeKey.blendEnable &&
                            (s_vk.pipeKey.eqRgb != rdgfx::BlendEq::Add || s_vk.pipeKey.dstRgb == rdgfx::BlendFactor::One);
    const bool isScreenGeo = !s_vk.pipeKey.depthTest || s_vk.pipeKey.depthFunc == rdgfx::DepthFunc::Always ||
                             !(s_vk.pc.uVpB[3] > 0.5f);
    if (!s_vk.enhEmitPick && (!isAdditive || isScreenGeo || s_vk.pipeKey.depthMask || s_vk.pc.uTex == 0))
        return;

    RdVkState::EmitDrawRecord d{};
    d.pc = s_vk.pc;
    d.vp = s_vk.lastVp;
    d.sc = computeVkScissor();
    d.texId = (s_vk.pc.uTex != 0) ? s_vk.boundTex[0] : 0u;
    d.vboId = resolveBoundVbo(&d.vbOffset);
    if (d.vboId == 0u)
        return;
    if (indexed)
    {
        d.eboId = resolveBoundEbo();
        if (d.eboId == 0u)
            return;
        d.idxType = idxType;
    }
    d.indexed = indexed;
    d.first = first;
    d.count = count;
    d.depthTest = s_vk.pipeKey.depthTest;
    d.depthMask = s_vk.pipeKey.depthMask;
    d.depthFunc = s_vk.pipeKey.depthFunc;
    d.blendEnable = s_vk.pipeKey.blendEnable;
    d.isAdditive = isAdditive;
    d.isScreenGeo = isScreenGeo;
    s_vk.emitDraws.push_back(d);
}

void drawArrays(rdgfx::PrimitiveTopology, int first, int count)
{
    ProbeDrawScope drawProbe; // PROBE-RDG4P
    ++s_vk.statDrawArr; // PROBE-RDG3B
    logFirstDraw("drawArrays", static_cast<uint32_t>(first), static_cast<uint32_t>(std::max(0, count)));
    if (count <= 0)
    {
        ++s_vk.statZeroCount; // PROBE-RDG3B
        return;
    }
    if (!prepareDraw())
        return;
    if (!probeHandle3dDraw(static_cast<uint32_t>(count))) // PROBE-T63
        return;
    if (s_vk.pc.uMode2d != 0 && ps2xReadyLogEnabled()) // PROBE-T102
        probeTrack2dOverlay(false, static_cast<uint32_t>(first), static_cast<uint32_t>(count), VK_INDEX_TYPE_UINT16);
    const bool fg5On = fg5ProfActive(); // PROBE-FG5 // FEAT-FG6
    const int64_t fg5DrawT0 = fg5On ? probeQpcNow() : 0; // PROBE-FG5
    const uint32_t firstInst = (fg6StateCacheEnabled() && !s_vk.curDrawCutoutOverride) ? (s_vk.curAtInvert != 0 ? 1u : 0u) : 0u; // FIX-FG8 FEAT-T65
    vkCmdDraw(s_vk.cmd, static_cast<uint32_t>(count), 1, static_cast<uint32_t>(first), firstInst); // FIX-FG8
    recordSeeThroughDraw(false, static_cast<uint32_t>(first), static_cast<uint32_t>(count), firstInst, VK_INDEX_TYPE_UINT16); // FEAT-T60 FEAT-T62 FEAT-T65
    if (s_vk.enhEmitPick || s_vk.enhEmitRuntime) // FEAT-T112 FEAT-T115
        recordEmitDraw(false, static_cast<uint32_t>(first), static_cast<uint32_t>(count), VK_INDEX_TYPE_UINT16);
    if (s_vk.enhTrack) // FEAT-ENH2
        enhTrackDraw(count);
    if (fg5On) // PROBE-FG5
        ps2xRdDrawProfAddVk(0, 0, probeQpcNow() - fg5DrawT0, 0, 0, 1);
}

void drawIndexed(rdgfx::PrimitiveTopology, uint32_t first, uint32_t count, bool idx32)
{
    ProbeDrawScope drawProbe; // PROBE-RDG4P
    ++s_vk.statDrawIdx; // PROBE-RDG3B
    logFirstDraw("drawIndexed", first, count);
    if (count == 0)
    {
        ++s_vk.statZeroCount; // PROBE-RDG3B
        return;
    }
    if (!prepareDraw())
        return;
    if (!probeHandle3dDraw(count)) // PROBE-T63
        return;
    const bool fg5On = fg5ProfActive(); // PROBE-FG5 // FEAT-FG6
    const int64_t fg5IbT0 = fg5On ? probeQpcNow() : 0; // PROBE-FG5
    uint64_t fg5IbChg = 0; // PROBE-FG5
    // PERF-RDG4R: only resolve and bind index buffer when dirty or index type changed.
    const VkIndexType idxType = idx32 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16;
    if (s_vk.pc.uMode2d != 0 && ps2xReadyLogEnabled()) // PROBE-T102
        probeTrack2dOverlay(true, first, count, idxType);
    if (s_vk.dirtyIndexBuffer || s_vk.lastBoundIb == VK_NULL_HANDLE || idxType != s_vk.lastBoundIbType)
    {
        const uint32_t activeEbo = resolveBoundEbo(); // FIX-RDG3C
        const GpuBuffer *ebo = s_vk.ebos.find(activeEbo);
        if (!ebo)
        {
            ++s_vk.statNoIb; // PROBE-RDG3B
            return;
        }
        VkBuffer eb = ebo->copies[s_vk.curFrame].buffer;
        if (eb != s_vk.lastBoundIb || idxType != s_vk.lastBoundIbType)
        {
            vkCmdBindIndexBuffer(s_vk.cmd, eb, 0, idxType);
            s_vk.lastBoundIb = eb;
            s_vk.lastBoundIbType = idxType;
            if (fg5On) fg5IbChg = 1; // PROBE-FG5
        }
        s_vk.dirtyIndexBuffer = false;
    }
    const int64_t fg5DrawT0 = fg5On ? probeQpcNow() : 0; // PROBE-FG5
    const uint32_t firstInst = (fg6StateCacheEnabled() && !s_vk.curDrawCutoutOverride) ? (s_vk.curAtInvert != 0 ? 1u : 0u) : 0u; // FIX-FG8 FEAT-T65
    vkCmdDrawIndexed(s_vk.cmd, count, 1, first, 0, firstInst); // FIX-FG8
    recordSeeThroughDraw(true, first, count, firstInst, idxType); // FEAT-T60 FEAT-T62 FEAT-T65
    if (s_vk.enhEmitPick || s_vk.enhEmitRuntime) // FEAT-T112 FEAT-T115
        recordEmitDraw(true, first, count, idxType);
    if (s_vk.enhTrack) // FEAT-ENH2
        enhTrackDraw(count);
    if (fg5On) // PROBE-FG5 / PROBE-FG9
    {
        const int64_t fg5T1 = probeQpcNow();
        ps2xRdDrawProfAddVk(fg5DrawT0 - fg5IbT0, 0, fg5T1 - fg5DrawT0, fg5IbChg, 0, 1);
        if (fg5DrawT0 > fg5IbT0 || fg5IbChg != 0)
            ps2xRdDrawProfAddFg9Bind(0, 0, 0, 0, 0, 0, 0, fg5DrawT0 - fg5IbT0, fg5IbChg, 0, 0, 0, 0);
    }
}

uint32_t createTexture2DInternal(const void *data, int w, int h, uint32_t mipLevels, const SamplerKey &sampler, bool clearBlackOpaque) // RDG2B
{
    ProbeTexScope texProbe; // PROBE-RDG4P
    if (!s_vk.initialized || w <= 0 || h <= 0 || mipLevels == 0)
        return 0;

    GpuTexture tex;
    tex.width = w;
    tex.height = h;
    tex.mipLevels = mipLevels;
    tex.sampler = sampler;

    // FIX-V3E: check pool before creating image
    const uint64_t poolKey = imagePoolKey(static_cast<uint32_t>(w), static_cast<uint32_t>(h), mipLevels);
    auto poolIt = s_vk.imagePool.find(poolKey);
    if (poolIt != s_vk.imagePool.end())
    {
        tex.image = poolIt->second.image;
        tex.memory = poolIt->second.memory;
        tex.view = poolIt->second.view;
        tex.memBytes = poolIt->second.bytes;
        if (s_vk.poolTotalBytes >= poolIt->second.bytes)
            s_vk.poolTotalBytes -= poolIt->second.bytes;
        else
            s_vk.poolTotalBytes = 0;
        s_vk.imagePool.erase(poolIt);
        ++s_vk.statTexPoolHit;
    }
    else
    {
        ++s_vk.statTexPoolMiss;
        VkImageCreateInfo ici{};
        ici.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        ici.imageType = VK_IMAGE_TYPE_2D;
        ici.format = VK_FORMAT_R8G8B8A8_UNORM;
        ici.extent = {static_cast<uint32_t>(w), static_cast<uint32_t>(h), 1};
        ici.mipLevels = mipLevels;
        ici.arrayLayers = 1;
        ici.samples = VK_SAMPLE_COUNT_1_BIT;
        ici.tiling = VK_IMAGE_TILING_OPTIMAL;
        ici.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        ici.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        if (vkCreateImage(s_vk.device, &ici, nullptr, &tex.image) != VK_SUCCESS)
            return 0;

        VkMemoryRequirements req{};
        vkGetImageMemoryRequirements(s_vk.device, tex.image, &req);
        uint32_t memType = findMemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (memType == UINT32_MAX)
        {
            vkDestroyImage(s_vk.device, tex.image, nullptr);
            return 0;
        }

        VkMemoryAllocateInfo mai{};
        mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        mai.allocationSize = req.size;
        mai.memoryTypeIndex = memType;
        if (vkAllocateMemory(s_vk.device, &mai, nullptr, &tex.memory) != VK_SUCCESS ||
            vkBindImageMemory(s_vk.device, tex.image, tex.memory, 0) != VK_SUCCESS)
        {
            if (tex.memory != VK_NULL_HANDLE) vkFreeMemory(s_vk.device, tex.memory, nullptr);
            vkDestroyImage(s_vk.device, tex.image, nullptr);
            return 0;
        }

        VkImageViewCreateInfo ivci{};
        ivci.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        ivci.image = tex.image;
        ivci.viewType = VK_IMAGE_VIEW_TYPE_2D;
        ivci.format = VK_FORMAT_R8G8B8A8_UNORM;
        ivci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, mipLevels, 0, 1};
        if (vkCreateImageView(s_vk.device, &ivci, nullptr, &tex.view) != VK_SUCCESS)
        {
            vkFreeMemory(s_vk.device, tex.memory, nullptr);
            vkDestroyImage(s_vk.device, tex.image, nullptr);
            return 0;
        }
        tex.memBytes = req.size;
    }

    // FIX-V3D: Staging ring with fallback
    const VkDeviceSize byteSize = static_cast<VkDeviceSize>(w) * h * 4;
    VkBuffer uploadBuf = VK_NULL_HANDLE;
    VkDeviceSize uploadOffset = 0;
    BufferCopy fallbackStaging{};
    bool usedRing = false;

    if (data)
    {
        if (s_vk.frameActive)
        {
            const VkDeviceSize ringSize = 64ULL * 1024 * 1024;
            BufferCopy &ring = s_vk.stagingRings[s_vk.curFrame];
            if (ring.buffer == VK_NULL_HANDLE)
                createHostBuffer(ringSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, ring);

            const VkDeviceSize align = 16;
            const VkDeviceSize aligned = (s_vk.stagingCursors[s_vk.curFrame] + (align - 1)) & ~(align - 1);
            if (ring.buffer != VK_NULL_HANDLE && ring.mapped != nullptr && aligned + byteSize <= ringSize)
            {
                usedRing = true;
                uploadBuf = ring.buffer;
                uploadOffset = aligned;
                std::memcpy(static_cast<uint8_t *>(ring.mapped) + aligned, data, static_cast<size_t>(byteSize));
                s_vk.stagingCursors[s_vk.curFrame] = aligned + byteSize;
            }
        }

        if (!usedRing)
        {
            if (!createHostBuffer(byteSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, fallbackStaging))
            {
                vkDestroyImageView(s_vk.device, tex.view, nullptr);
                vkFreeMemory(s_vk.device, tex.memory, nullptr);
                vkDestroyImage(s_vk.device, tex.image, nullptr);
                return 0;
            }
            uploadBuf = fallbackStaging.buffer;
            uploadOffset = 0;
            std::memcpy(fallbackStaging.mapped, data, static_cast<size_t>(byteSize));
        }
    }

    VkCommandBuffer cmd = beginUploadCmdBatched(); // FIX-V3G
    if (data)
    {
        imageBarrier(cmd, tex.image, VK_IMAGE_ASPECT_COLOR_BIT, 0, mipLevels,
                     VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);

        VkBufferImageCopy region{};
        region.bufferOffset = uploadOffset;
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.imageExtent = {static_cast<uint32_t>(w), static_cast<uint32_t>(h), 1};
        vkCmdCopyBufferToImage(cmd, uploadBuf, tex.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

        imageBarrier(cmd, tex.image, VK_IMAGE_ASPECT_COLOR_BIT, 0, mipLevels,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
    else if (clearBlackOpaque)
    {
        imageBarrier(cmd, tex.image, VK_IMAGE_ASPECT_COLOR_BIT, 0, mipLevels,
                     VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);

        VkClearColorValue cv{{0.0f, 0.0f, 0.0f, 1.0f}};
        VkImageSubresourceRange rng{VK_IMAGE_ASPECT_COLOR_BIT, 0, mipLevels, 0, 1};
        vkCmdClearColorImage(cmd, tex.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &cv, 1, &rng);

        imageBarrier(cmd, tex.image, VK_IMAGE_ASPECT_COLOR_BIT, 0, mipLevels,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
    else
    {
        imageBarrier(cmd, tex.image, VK_IMAGE_ASPECT_COLOR_BIT, 0, mipLevels,
                     VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }

    endUploadCmdBatched(cmd); // FIX-V3G

    if (data && !usedRing)
    {
        vkUnmapMemory(s_vk.device, fallbackStaging.memory);
        if (s_vk.frameActive)
        {
            s_vk.garbageBuffers[s_vk.curFrame].push_back({fallbackStaging.buffer, fallbackStaging.memory}); // FIX-V3D
        }
        else
        {
            vkDestroyBuffer(s_vk.device, fallbackStaging.buffer, nullptr);
            vkFreeMemory(s_vk.device, fallbackStaging.memory, nullptr);
        }
    }

    const uint32_t id = s_vk.textures.allocate(std::move(tex)); // PERF-RDG4R
    // Vector reallocation can move GpuTexture slots, so invalidate cached texture pointers.
    s_vk.cachedTex[0] = nullptr;
    s_vk.cachedTex[1] = nullptr;
    s_vk.dirtyTextures = true;
    ++s_vk.statTexCreated; // PROBE-RDG3B
    return id;
}

uint32_t createTextureRGBA8(const void *data, int w, int h)
{
    ProbeTexScope texProbe; // PROBE-RDG4P
    if (!s_vk.initialized || w <= 0 || h <= 0)
        return 0;

    const uint32_t maxDim = static_cast<uint32_t>(std::max(w, h));
    const uint32_t mipLevels = static_cast<uint32_t>(std::floor(std::log2(static_cast<double>(maxDim)))) + 1u;
    return createTexture2DInternal(data, w, h, mipLevels, SamplerKey{}, false);
}

void freeTexture(uint32_t texId)
{
    const GpuTexture *tex = s_vk.textures.find(texId); // PERF-RDG4R
    if (!tex)
        return;
    if (s_vk.frameActive)
    {
        // FIX-V3E: preserve w, h, mips, bytes for recycling in imagePool
        const uint64_t bytes = tex->memBytes > 0 ? tex->memBytes : (static_cast<uint64_t>(std::max(0, tex->width)) * std::max(0, tex->height) * 4);
        s_vk.garbageTextures[s_vk.curFrame].push_back({tex->view, tex->image, tex->memory,
                                                       static_cast<uint32_t>(std::max(0, tex->width)),
                                                       static_cast<uint32_t>(std::max(0, tex->height)),
                                                       tex->mipLevels,
                                                       bytes});
    }
    else
    {
        if (tex->view != VK_NULL_HANDLE) vkDestroyImageView(s_vk.device, tex->view, nullptr);
        if (tex->image != VK_NULL_HANDLE) vkDestroyImage(s_vk.device, tex->image, nullptr);
        if (tex->memory != VK_NULL_HANDLE) vkFreeMemory(s_vk.device, tex->memory, nullptr);
    }
    s_vk.textures.erase(texId);
    if (texId == s_vk.boundTex[0] || texId == s_vk.boundTex[1] ||
        texId == s_vk.cachedEffTexId[0] || texId == s_vk.cachedEffTexId[1])
    {
        s_vk.cachedTex[0] = nullptr;
        s_vk.cachedTex[1] = nullptr;
        s_vk.dirtyTextures = true;
    }
}

void generateMipmaps(uint32_t texId, int w, int h)
{
    ProbeTexScope texProbe; // PROBE-RDG4P
    GpuTexture *texPtr = s_vk.textures.find(texId); // PERF-RDG4R
    if (!texPtr)
        return;
    GpuTexture &tex = *texPtr;
    if (tex.mipLevels <= 1)
        return;

    VkCommandBuffer cmd = beginUploadCmdBatched(); // FIX-V3G
    imageBarrier(cmd, tex.image, VK_IMAGE_ASPECT_COLOR_BIT, 0, tex.mipLevels,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);

    int32_t mipW = w > 0 ? w : tex.width;
    int32_t mipH = h > 0 ? h : tex.height;
    for (uint32_t i = 1; i < tex.mipLevels; ++i)
    {
        imageBarrier(cmd, tex.image, VK_IMAGE_ASPECT_COLOR_BIT, i - 1, 1,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);

        int32_t nextW = std::max(1, mipW / 2);
        int32_t nextH = std::max(1, mipH / 2);
        VkImageBlit blit{};
        blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i - 1, 0, 1};
        blit.srcOffsets[1] = {mipW, mipH, 1};
        blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i, 0, 1};
        blit.dstOffsets[1] = {nextW, nextH, 1};
        vkCmdBlitImage(cmd,
                       tex.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       tex.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                       1, &blit, VK_FILTER_LINEAR);

        imageBarrier(cmd, tex.image, VK_IMAGE_ASPECT_COLOR_BIT, i - 1, 1,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

        mipW = nextW;
        mipH = nextH;
    }

    imageBarrier(cmd, tex.image, VK_IMAGE_ASPECT_COLOR_BIT, tex.mipLevels - 1, 1,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

    endUploadCmdBatched(cmd); // FIX-V3G
}

void setTextureWrap(uint32_t texId, bool isT, rdgfx::TextureWrap wrap)
{
    GpuTexture *tex = s_vk.textures.find(texId); // PERF-RDG4R
    if (!tex)
        return;
    bool changed = false;
    if (isT)
    {
        if (tex->sampler.wrapT != wrap)
        {
            tex->sampler.wrapT = wrap;
            changed = true;
        }
    }
    else
    {
        if (tex->sampler.wrapS != wrap)
        {
            tex->sampler.wrapS = wrap;
            changed = true;
        }
    }
    if (changed && (texId == s_vk.boundTex[0] || texId == s_vk.boundTex[1] ||
                    texId == s_vk.cachedEffTexId[0] || texId == s_vk.cachedEffTexId[1]))
    {
        s_vk.dirtyTextures = true;
    }
}

void setTextureFilter(uint32_t texId, bool isMin, rdgfx::TextureFilter filter)
{
    GpuTexture *tex = s_vk.textures.find(texId); // PERF-RDG4R
    if (!tex)
        return;
    bool changed = false;
    if (isMin)
    {
        if (tex->sampler.minFilter != filter)
        {
            tex->sampler.minFilter = filter;
            changed = true;
        }
    }
    else
    {
        if (tex->sampler.magFilter != filter)
        {
            tex->sampler.magFilter = filter;
            changed = true;
        }
    }
    if (changed && (texId == s_vk.boundTex[0] || texId == s_vk.boundTex[1] ||
                    texId == s_vk.cachedEffTexId[0] || texId == s_vk.cachedEffTexId[1]))
    {
        s_vk.dirtyTextures = true;
    }
}

void bindTexture(uint32_t unit, uint32_t texId)
{
    ++s_vk.statBinds; // PROBE-RDG3B
    if (unit < 2 && s_vk.boundTex[unit] != texId) // PERF-RDG4R
    {
        s_vk.boundTex[unit] = texId;
        s_vk.dirtyTextures = true;
    }
}

// RDG2B: palette textures, overlay quad, backbuffer copy
bool isPaletteTextureSupported() { return s_vk.initialized; }

bool uploadPaletteTexture(const uint32_t *rgba256)
{
    ProbeTexScope texProbe; // PROBE-RDG4P
    if (!s_vk.initialized || !rgba256)
        return false;

    const uint32_t fi = (s_vk.curFrame < s_vk.framesInFlight) ? s_vk.curFrame : 0u;
    uint32_t &palId = s_vk.palTexIds[fi];
    constexpr size_t kPalBytes = 256u * sizeof(uint32_t);

    if (palId == 0u)
    {
        SamplerKey palSamp{rdgfx::TextureFilter::Nearest, rdgfx::TextureFilter::Nearest,
                           rdgfx::TextureWrap::Clamp, rdgfx::TextureWrap::Clamp};
        palId = createTexture2DInternal(rgba256, 256, 1, 1, palSamp, false);
        if (palId == 0u)
            return false;
        std::memcpy(s_vk.palLastRgba[fi].data(), rgba256, kPalBytes);
        s_vk.palHasData[fi] = true;
    }
    else if (!s_vk.palHasData[fi] || std::memcmp(s_vk.palLastRgba[fi].data(), rgba256, kPalBytes) != 0)
    {
        const GpuTexture *tex = s_vk.textures.find(palId); // PERF-RDG4R
        if (!tex)
            return false;

        BufferCopy staging{};
        if (!createHostBuffer(static_cast<VkDeviceSize>(kPalBytes), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, staging))
            return false;
        std::memcpy(staging.mapped, rgba256, kPalBytes);

        if (s_vk.frameActive && s_vk.cmd != VK_NULL_HANDLE)
        {
            if (s_vk.inRenderPass)
            {
                vkCmdEndRendering(s_vk.cmd);
                s_vk.inRenderPass = false;
                invalidateCommandBufferState(); // PERF-RDG4R
            }
            imageBarrier(s_vk.cmd, tex->image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                         VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                         VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);

            VkBufferImageCopy region{};
            region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            region.imageExtent = {256u, 1u, 1u};
            vkCmdCopyBufferToImage(s_vk.cmd, staging.buffer, tex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

            imageBarrier(s_vk.cmd, tex->image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                         VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

            vkUnmapMemory(s_vk.device, staging.memory);
            s_vk.garbageBuffers[s_vk.curFrame].push_back({staging.buffer, staging.memory});
        }
        else
        {
            VkCommandBuffer cmd = beginOneTimeCmd();
            imageBarrier(cmd, tex->image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                         VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                         VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);

            VkBufferImageCopy region{};
            region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            region.imageExtent = {256u, 1u, 1u};
            vkCmdCopyBufferToImage(cmd, staging.buffer, tex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

            imageBarrier(cmd, tex->image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                         VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            endOneTimeCmd(cmd);

            vkUnmapMemory(s_vk.device, staging.memory);
            vkDestroyBuffer(s_vk.device, staging.buffer, nullptr);
            vkFreeMemory(s_vk.device, staging.memory, nullptr);
        }

        std::memcpy(s_vk.palLastRgba[fi].data(), rgba256, kPalBytes);
        s_vk.palHasData[fi] = true;
    }

    if (s_vk.boundTex[1] != palId) // PERF-RDG4R
    {
        s_vk.boundTex[1] = palId;
        s_vk.dirtyTextures = true;
    }
    return true;
}

void unbindPaletteTexture()
{
    if (s_vk.boundTex[1] != 0u) // PERF-RDG4R
    {
        s_vk.boundTex[1] = 0u;
        s_vk.dirtyTextures = true;
    }
}

void drawTextureOverlay(uint32_t texId, int texW, int texH,
                        float srcX, float srcY, float srcW, float srcH,
                        float dstX, float dstY, float dstW, float dstH,
                        uint8_t alpha)
{
    if (!s_vk.initialized || !s_vk.frameActive || s_vk.cmd == VK_NULL_HANDLE ||
        texId == 0u || texW <= 0 || texH <= 0 || dstW == 0.0f || dstH == 0.0f)
        return;
    if (!s_vk.textures.find(texId)) // PERF-RDG4R
        return;

    struct OverlayVertex
    {
        float pos[4];
        uint8_t col[4];
        float uv[2];
        float fog; // FIX-E1b
    };
    static_assert(sizeof(OverlayVertex) == 32, "OverlayVertex must match 32-byte stride"); // FIX-E1b
    constexpr uint32_t kMaxOverlayQuads = 64u;
    constexpr uint32_t kMaxOverlayVerts = kMaxOverlayQuads * 6u;

    if (s_vk.overlayVbo == 0u)
    {
        s_vk.overlayVbo = createDynBuffer(nullptr, static_cast<int>(kMaxOverlayVerts * sizeof(OverlayVertex)), false);
        if (s_vk.overlayVbo == 0u)
            return;
    }
    if (s_vk.overlayVertexCursor + 6u > kMaxOverlayVerts)
        return;

    const GpuBuffer *ovVbo = s_vk.vbos.find(s_vk.overlayVbo); // PERF-RDG4R
    if (!ovVbo || s_vk.curFrame >= ovVbo->copies.size() || !ovVbo->copies[s_vk.curFrame].mapped)
        return;

    const float u0 = srcX / static_cast<float>(texW);
    const float v0 = srcY / static_cast<float>(texH);
    const float u1 = (srcX + srcW) / static_cast<float>(texW);
    const float v1 = (srcY + srcH) / static_cast<float>(texH);
    const float x0 = dstX;
    const float y0 = dstY;
    const float x1 = dstX + dstW;
    const float y1 = dstY + dstH;

    const OverlayVertex quad[6] = {
        {{x0, y0, 0.0f, 1.0f}, {255, 255, 255, 255}, {u0, v0}, 1.0f}, // FIX-E1b
        {{x1, y0, 0.0f, 1.0f}, {255, 255, 255, 255}, {u1, v0}, 1.0f}, // FIX-E1b
        {{x1, y1, 0.0f, 1.0f}, {255, 255, 255, 255}, {u1, v1}, 1.0f}, // FIX-E1b
        {{x0, y0, 0.0f, 1.0f}, {255, 255, 255, 255}, {u0, v0}, 1.0f}, // FIX-E1b
        {{x1, y1, 0.0f, 1.0f}, {255, 255, 255, 255}, {u1, v1}, 1.0f}, // FIX-E1b
        {{x0, y1, 0.0f, 1.0f}, {255, 255, 255, 255}, {u0, v1}, 1.0f}, // FIX-E1b
    };

    const uint32_t firstVertex = s_vk.overlayVertexCursor;
    uint8_t *dstPtr = static_cast<uint8_t *>(ovVbo->copies[s_vk.curFrame].mapped) + firstVertex * sizeof(OverlayVertex);
    std::memcpy(dstPtr, quad, sizeof(quad));

    // Save state
    const PushConstants savedPc = s_vk.pc;
    const PipelineKey savedPipeKey = s_vk.pipeKey;
    const int savedVpX = s_vk.vpX, savedVpY = s_vk.vpY, savedVpW = s_vk.vpW, savedVpH = s_vk.vpH;
    const bool savedScissor = s_vk.scissorTest;
    const uint32_t savedVao = s_vk.boundVao;
    const uint32_t savedVbo = s_vk.boundVbo;
    const uint32_t savedTex0 = s_vk.boundTex[0];
    const uint32_t savedTex1 = s_vk.boundTex[1];

    // Set 2D overlay state
    s_vk.pc = PushConstants{};
    s_vk.pc.uFlip[0] = 1.0f;
    s_vk.pc.uFlip[1] = 1.0f;
    s_vk.pc.uFlip[2] = 1.0f;
    s_vk.pc.uMode2d = 1;
    s_vk.pc.uFbSize[0] = static_cast<float>(s_vk.targetW);
    s_vk.pc.uFbSize[1] = static_cast<float>(s_vk.targetH);
    s_vk.pc.uTex = 1;
    s_vk.pc.uTfx = 1;
    s_vk.pc.uTcc = 0;
    s_vk.pc.uAtst = 1;
    s_vk.pc.uFixAlpha = static_cast<float>(alpha) / 255.0f;

    s_vk.pipeKey.blendEnable = true;
    s_vk.pipeKey.srcRgb = rdgfx::BlendFactor::SrcAlpha;
    s_vk.pipeKey.dstRgb = rdgfx::BlendFactor::OneMinusSrcAlpha;
    s_vk.pipeKey.srcAlpha = rdgfx::BlendFactor::SrcAlpha;
    s_vk.pipeKey.dstAlpha = rdgfx::BlendFactor::OneMinusSrcAlpha;
    s_vk.pipeKey.eqRgb = rdgfx::BlendEq::Add;
    s_vk.pipeKey.eqAlpha = rdgfx::BlendEq::Add;
    s_vk.pipeKey.colorMask = 0x0Fu;
    s_vk.pipeKey.depthTest = false;
    s_vk.pipeKey.depthMask = false;
    s_vk.pipeKey.cull = false;

    s_vk.vpX = 0;
    s_vk.vpY = 0;
    s_vk.vpW = static_cast<int>(s_vk.targetW);
    s_vk.vpH = static_cast<int>(s_vk.targetH);
    s_vk.scissorTest = false;
    s_vk.boundVao = 0u;
    s_vk.boundVbo = s_vk.overlayVbo;
    s_vk.boundTex[0] = texId;
    s_vk.boundTex[1] = 0u;
    // PERF-RDG4R: mark dirty before overlay draw
    s_vk.dirtyPushConstants = true;
    s_vk.curAtInvert = 0; // FIX-FG8
    s_vk.lastPcHadCutoutOverride = false; // FEAT-T65
    s_vk.dirtyPipeline = true;
    s_vk.dirtyViewport = true;
    s_vk.dirtyScissor = true;
    s_vk.dirtyVertexBuffer = true;
    s_vk.dirtyTextures = true;

    if (prepareDraw())
    {
        vkCmdDraw(s_vk.cmd, 6u, 1u, firstVertex, 0u);
        s_vk.overlayVertexCursor += 6u;
    }

    // Restore state
    s_vk.pc = savedPc;
    s_vk.pipeKey = savedPipeKey;
    s_vk.vpX = savedVpX;
    s_vk.vpY = savedVpY;
    s_vk.vpW = savedVpW;
    s_vk.vpH = savedVpH;
    s_vk.scissorTest = savedScissor;
    s_vk.boundVao = savedVao;
    s_vk.boundVbo = savedVbo;
    s_vk.boundTex[0] = savedTex0;
    s_vk.boundTex[1] = savedTex1;
    // PERF-RDG4R: mark dirty after restoring state
    s_vk.dirtyPushConstants = true;
    s_vk.curAtInvert = 0; // FIX-FG8
    s_vk.lastPcHadCutoutOverride = false; // FEAT-T65
    s_vk.dirtyPipeline = true;
    s_vk.dirtyViewport = true;
    s_vk.dirtyScissor = true;
    s_vk.dirtyVertexBuffer = true;
    s_vk.dirtyTextures = true;
}

static void drawQuad2d(uint32_t texId,
                       float u0, float v0, float u1, float v1,
                       float dstX, float dstY, float dstW, float dstH,
                       const PushConstants &pc,
                       bool blendEnable,
                       rdgfx::BlendFactor srcRgb, rdgfx::BlendFactor dstRgb,
                       rdgfx::BlendFactor srcAlpha, rdgfx::BlendFactor dstAlpha) // FXC1
{
    if (!s_vk.initialized || !s_vk.frameActive || s_vk.cmd == VK_NULL_HANDLE ||
        texId == 0u || dstW == 0.0f || dstH == 0.0f || !s_vk.textures.find(texId))
        return;

    struct OverlayVertex
    {
        float pos[4];
        uint8_t col[4];
        float uv[2];
        float fog; // FIX-PA2
    };
    static_assert(sizeof(OverlayVertex) == 32, "OverlayVertex must match 32-byte stride"); // FIX-PA2
    constexpr uint32_t kMaxOverlayVerts = 64u * 6u;
    if (s_vk.overlayVbo == 0u)
    {
        s_vk.overlayVbo = createDynBuffer(nullptr, static_cast<int>(kMaxOverlayVerts * sizeof(OverlayVertex)), false);
        if (s_vk.overlayVbo == 0u)
            return;
    }
    if (s_vk.overlayVertexCursor + 6u > kMaxOverlayVerts)
        return;

    const GpuBuffer *ovVbo = s_vk.vbos.find(s_vk.overlayVbo);
    if (!ovVbo || s_vk.curFrame >= ovVbo->copies.size() || !ovVbo->copies[s_vk.curFrame].mapped)
        return;

    const float x0 = dstX;
    const float y0 = dstY;
    const float x1 = dstX + dstW;
    const float y1 = dstY + dstH;
    const OverlayVertex quad[6] = {
        {{x0, y0, 0.0f, 1.0f}, {255, 255, 255, 255}, {u0, v0}, 1.0f}, // FIX-PA2
        {{x1, y0, 0.0f, 1.0f}, {255, 255, 255, 255}, {u1, v0}, 1.0f}, // FIX-PA2
        {{x1, y1, 0.0f, 1.0f}, {255, 255, 255, 255}, {u1, v1}, 1.0f}, // FIX-PA2
        {{x0, y0, 0.0f, 1.0f}, {255, 255, 255, 255}, {u0, v0}, 1.0f}, // FIX-PA2
        {{x1, y1, 0.0f, 1.0f}, {255, 255, 255, 255}, {u1, v1}, 1.0f}, // FIX-PA2
        {{x0, y1, 0.0f, 1.0f}, {255, 255, 255, 255}, {u0, v1}, 1.0f}, // FIX-PA2
    };

    const uint32_t firstVertex = s_vk.overlayVertexCursor;
    uint8_t *dstPtr = static_cast<uint8_t *>(ovVbo->copies[s_vk.curFrame].mapped) + firstVertex * sizeof(OverlayVertex);
    std::memcpy(dstPtr, quad, sizeof(quad));

    const PushConstants savedPc = s_vk.pc;
    const PipelineKey savedPipeKey = s_vk.pipeKey;
    const int savedVpX = s_vk.vpX, savedVpY = s_vk.vpY, savedVpW = s_vk.vpW, savedVpH = s_vk.vpH;
    const bool savedScissor = s_vk.scissorTest;
    const uint32_t savedVao = s_vk.boundVao;
    const uint32_t savedVbo = s_vk.boundVbo;
    const uint32_t savedTex0 = s_vk.boundTex[0];
    const uint32_t savedTex1 = s_vk.boundTex[1];

    s_vk.pc = pc;
    s_vk.pipeKey.blendEnable = blendEnable;
    s_vk.pipeKey.srcRgb = srcRgb;
    s_vk.pipeKey.dstRgb = dstRgb;
    s_vk.pipeKey.srcAlpha = srcAlpha;
    s_vk.pipeKey.dstAlpha = dstAlpha;
    s_vk.pipeKey.eqRgb = rdgfx::BlendEq::Add;
    s_vk.pipeKey.eqAlpha = rdgfx::BlendEq::Add;
    s_vk.pipeKey.colorMask = 0x0Fu;
    s_vk.pipeKey.depthTest = false;
    s_vk.pipeKey.depthMask = false;
    s_vk.pipeKey.cull = false;

    s_vk.vpX = 0;
    s_vk.vpY = 0;
    s_vk.vpW = static_cast<int>(s_vk.targetW);
    s_vk.vpH = static_cast<int>(s_vk.targetH);
    s_vk.scissorTest = false;
    s_vk.boundVao = 0u;
    s_vk.boundVbo = s_vk.overlayVbo;
    s_vk.boundTex[0] = texId;
    s_vk.boundTex[1] = 0u;
    s_vk.dirtyPushConstants = true;
    s_vk.curAtInvert = 0; // FIX-FG8
    s_vk.lastPcHadCutoutOverride = false; // FEAT-T65
    s_vk.dirtyPipeline = true;
    s_vk.dirtyViewport = true;
    s_vk.dirtyScissor = true;
    s_vk.dirtyVertexBuffer = true;
    s_vk.dirtyTextures = true;

    if (prepareDraw())
    {
        vkCmdDraw(s_vk.cmd, 6u, 1u, firstVertex, 0u);
        s_vk.overlayVertexCursor += 6u;
    }

    s_vk.pc = savedPc;
    s_vk.pipeKey = savedPipeKey;
    s_vk.vpX = savedVpX;
    s_vk.vpY = savedVpY;
    s_vk.vpW = savedVpW;
    s_vk.vpH = savedVpH;
    s_vk.scissorTest = savedScissor;
    s_vk.boundVao = savedVao;
    s_vk.boundVbo = savedVbo;
    s_vk.boundTex[0] = savedTex0;
    s_vk.boundTex[1] = savedTex1;
    s_vk.dirtyPushConstants = true;
    s_vk.curAtInvert = 0; // FIX-FG8
    s_vk.lastPcHadCutoutOverride = false; // FEAT-T65
    s_vk.dirtyPipeline = true;
    s_vk.dirtyViewport = true;
    s_vk.dirtyScissor = true;
    s_vk.dirtyVertexBuffer = true;
    s_vk.dirtyTextures = true;
}

static PushConstants makeCompositePc(float fbW, float fbH, int32_t palMode, int32_t palFallback) // FIX-FXC4
{
    static const struct FlipCfg {
        float x, y, z;
    } s_flip = []() {
        const char *fe = std::getenv("PS2X_RD_FLIP");
        const int flipBits = (fe && *fe) ? std::atoi(fe) : 0;
        return FlipCfg{
            1.0f,
            (flipBits & 1) ? 1.0f : -1.0f,
            (flipBits & 2) ? -1.0f : 1.0f,
        };
    }();
    PushConstants pc{};
    pc.uFlip[0] = s_flip.x;
    pc.uFlip[1] = s_flip.y;
    pc.uFlip[2] = s_flip.z;
    pc.uFlip[3] = 0.0f;
    pc.uMode2d = 1;
    pc.uFbSize[0] = fbW;
    pc.uFbSize[1] = fbH;
    pc.uZBias = 0.0f;
    pc.uVpB[3] = 0.0f;
    pc.uAtst = 1;
    pc.uAtInvert = 0;
    pc.uFixAlpha = -1.0f;
    pc.uTex = 1;
    pc.uTfx = 1;
    pc.uTcc = 0;
    pc.uPalMode = palMode;
    pc.uPalFallback = palFallback;
    return pc;
}

static void prepareCompositeState(int tw, int th,
                                  bool blendEnable,
                                  rdgfx::BlendFactor srcRgb, rdgfx::BlendFactor dstRgb,
                                  rdgfx::BlendFactor srcAlpha, rdgfx::BlendFactor dstAlpha) // FIX-FXC4
{
    rdgfx_vk::setViewport(0, 0, tw, th);
    rdgfx_vk::setScissorTest(false);
    rdgfx_vk::setScissorRect(0, 0, tw, th);
    rdgfx_vk::setColorMask(true, true, true, true);
    rdgfx_vk::setDepthTest(false);
    rdgfx_vk::setDepthMask(false);
    rdgfx_vk::setBackfaceCulling(false);
    rdgfx_vk::setBlend(blendEnable, srcRgb, dstRgb, srcAlpha, dstAlpha, rdgfx::BlendEq::Add, rdgfx::BlendEq::Add);
    rdgfx_vk::bindVertexArray(0u);
    s_vk.dirtyPipeline = true;
    s_vk.dirtyViewport = true;
    s_vk.dirtyScissor = true;
    s_vk.dirtyTextures = true;
    s_vk.dirtyPushConstants = true;
    s_vk.curAtInvert = 0; // FIX-FG8
    s_vk.lastPcHadCutoutOverride = false; // FEAT-T65
    s_vk.dirtyVertexBuffer = true;
    s_vk.dirtyIndexBuffer = true;
}

void drawFxBackground(uint32_t texId, int texW, int texH) // FXC1
{
    if (!s_vk.initialized || !s_vk.frameActive || s_vk.cmd == VK_NULL_HANDLE ||
        texId == 0u || texW <= 0 || texH <= 0 || s_vk.targetW == 0u || s_vk.targetH == 0u)
        return;

    const int tw = static_cast<int>(s_vk.targetW);
    const int th = static_cast<int>(s_vk.targetH);
    prepareCompositeState(tw, th, false,
                          rdgfx::BlendFactor::One, rdgfx::BlendFactor::Zero,
                          rdgfx::BlendFactor::One, rdgfx::BlendFactor::Zero); // FIX-FXC4

    const PushConstants pc = makeCompositePc(static_cast<float>(tw), static_cast<float>(th), 1, 1); // FIX-FXC4

    drawQuad2d(texId,
               0.0f, 0.0f, 1.0f, 448.0f / 512.0f,
               0.0f, 0.0f, static_cast<float>(tw), static_cast<float>(th),
               pc,
               false,
               rdgfx::BlendFactor::One, rdgfx::BlendFactor::Zero,
               rdgfx::BlendFactor::One, rdgfx::BlendFactor::Zero);
}

void drawClassicAdditive(const uint8_t *rgba, int w, int h, int strideBytes) // FXC1
{
    if (!s_vk.initialized || !s_vk.frameActive || s_vk.cmd == VK_NULL_HANDLE ||
        !rgba || w <= 0 || h <= 0 || s_vk.targetW == 0u || s_vk.targetH == 0u)
        return;

    const int tw = static_cast<int>(s_vk.targetW);
    const int th = static_cast<int>(s_vk.targetH);
    prepareCompositeState(tw, th, true,
                          rdgfx::BlendFactor::SrcAlpha, rdgfx::BlendFactor::OneMinusSrcAlpha,
                          rdgfx::BlendFactor::SrcAlpha, rdgfx::BlendFactor::OneMinusSrcAlpha); // FIX-FXC5

    if (s_vk.classicTexId == 0u || s_vk.classicTexW != w || s_vk.classicTexH != h)
    {
        if (s_vk.classicTexId != 0u)
        {
            rdgfx_vk::freeTexture(s_vk.classicTexId);
            s_vk.classicTexId = 0u;
        }
        SamplerKey samp{rdgfx::TextureFilter::Linear, rdgfx::TextureFilter::Linear,
                        rdgfx::TextureWrap::Clamp, rdgfx::TextureWrap::Clamp};
        const auto t_ct0 = std::chrono::steady_clock::now(); // PROBE-V3B
        s_vk.classicTexId = createTexture2DInternal(nullptr, w, h, 1u, samp, false);
        const auto t_ct1 = std::chrono::steady_clock::now(); // PROBE-V3B
        const double ctMs = std::chrono::duration<double, std::milli>(t_ct1 - t_ct0).count(); // PROBE-V3B
        probe_v3b::cntCrTex++; // PROBE-V3B
        probe_v3b::msCrTex += ctMs; // PROBE-V3B
        probe_v3b::allocs++; // PROBE-V3B
        if (s_vk.classicTexId == 0u)
            return;
        s_vk.classicTexW = w;
        s_vk.classicTexH = h;
    }

    const GpuTexture *tex = s_vk.textures.find(s_vk.classicTexId);
    if (!tex)
        return;

    const uint32_t rowBytes = static_cast<uint32_t>(w) * 4u;
    const uint32_t srcStride = (strideBytes > 0) ? static_cast<uint32_t>(strideBytes) : rowBytes;
    const VkDeviceSize totalBytes = static_cast<VkDeviceSize>(rowBytes) * static_cast<uint32_t>(h);

    const auto t_c0 = std::chrono::steady_clock::now(); // PROBE-V3B
    BufferCopy staging{};
    if (!createHostBuffer(totalBytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, staging))
        return;
    const auto t_c1 = std::chrono::steady_clock::now(); // PROBE-V3B

    const auto t_b0 = std::chrono::steady_clock::now(); // PROBE-V3B
    auto *dst = static_cast<uint8_t *>(staging.mapped); // FIX-V3C
    for (int y = 0; y < h; ++y)
    {
        const uint8_t *srcRow = rgba + static_cast<size_t>(y) * srcStride;
        auto *dstRow = reinterpret_cast<uint32_t *>(dst + static_cast<size_t>(y) * rowBytes);
        for (int x = 0; x < w; ++x)
        {
            const uint8_t r = srcRow[x * 4 + 0];
            const uint8_t g = srcRow[x * 4 + 1];
            const uint8_t b = srcRow[x * 4 + 2];
            const uint8_t a = (std::max(r, std::max(g, b)) > 6u) ? 255u : 0u;
            dstRow[x] = static_cast<uint32_t>(r) |
                        (static_cast<uint32_t>(g) << 8) |
                        (static_cast<uint32_t>(b) << 16) |
                        (static_cast<uint32_t>(a) << 24);
        }
    }
    const auto t_b1 = std::chrono::steady_clock::now(); // PROBE-V3B
    const double cur_bMs = std::chrono::duration<double, std::milli>(t_b1 - t_b0).count(); // PROBE-V3B
    probe_v3b::bSum += cur_bMs; // PROBE-V3B
    if (cur_bMs > probe_v3b::bMax) probe_v3b::bMax = cur_bMs; // PROBE-V3B

    const auto t_c2 = std::chrono::steady_clock::now(); // PROBE-V3B

    if (s_vk.inRenderPass)
    {
        vkCmdEndRendering(s_vk.cmd);
        s_vk.inRenderPass = false;
        invalidateCommandBufferState();
    }

    imageBarrier(s_vk.cmd, tex->image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);

    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {static_cast<uint32_t>(w), static_cast<uint32_t>(h), 1u};
    vkCmdCopyBufferToImage(s_vk.cmd, staging.buffer, tex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

    imageBarrier(s_vk.cmd, tex->image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

    vkUnmapMemory(s_vk.device, staging.memory);
    s_vk.garbageBuffers[s_vk.curFrame].push_back({staging.buffer, staging.memory});
    const auto t_c3 = std::chrono::steady_clock::now(); // PROBE-V3B
    const double cur_cMs = std::chrono::duration<double, std::milli>((t_c1 - t_c0) + (t_c3 - t_c2)).count(); // PROBE-V3B
    probe_v3b::cSum += cur_cMs; // PROBE-V3B
    if (cur_cMs > probe_v3b::cMax) probe_v3b::cMax = cur_cMs; // PROBE-V3B

    const float srcWidth = static_cast<float>(w);
    const float srcHeight = static_cast<float>(h);
    const float screenWidth = static_cast<float>(s_vk.targetW);
    const float screenHeight = static_cast<float>(s_vk.targetH);
    // FIX-P2: read aspect mode every frame from ps2xGfxGetAspectMode()
    const int aspectMode = ::ps2xGfxGetAspectMode();
    float aspect = 4.0f / 3.0f;
    if (aspectMode == 2)
        aspect = 16.0f / 9.0f;
    else if (aspectMode == 3)
        aspect = 1.6f;
    else if (aspectMode == 4)
        aspect = 0.0f; // native/source
    else
        aspect = 4.0f / 3.0f; // 0 and 1(fill) => 4/3 for this CPU frame

    float dstWidth, dstHeight; // FIX-P2
    if (aspect > 0.0f) // FIX-P2
    {
        dstWidth = std::min(screenWidth, screenHeight * aspect);
        dstHeight = dstWidth / aspect;
    }
    else // FIX-P2
    {
        const float scale = std::min(screenWidth / srcWidth, screenHeight / srcHeight);
        dstWidth = srcWidth * scale;
        dstHeight = srcHeight * scale;
    }
    const float dstX = (screenWidth - dstWidth) * 0.5f;
    const float dstY = (screenHeight - dstHeight) * 0.5f;

    PushConstants pc = makeCompositePc(screenWidth, screenHeight, 0, 0); // FIX-FXC5
    pc.uTcc = 1; // FIX-FXC5

    drawQuad2d(s_vk.classicTexId,
               0.0f, 0.0f, 1.0f, 1.0f,
               dstX, dstY, dstWidth, dstHeight,
               pc,
               true,
               rdgfx::BlendFactor::SrcAlpha, rdgfx::BlendFactor::OneMinusSrcAlpha,
               rdgfx::BlendFactor::SrcAlpha, rdgfx::BlendFactor::OneMinusSrcAlpha); // FIX-FXC5
}

bool canCopyBackbuffer() { return s_vk.initialized; }

bool beginBackbufferCopy(rdgfx::BackbufferCopyState &state)
{
    state = rdgfx::BackbufferCopyState{};
    if (!s_vk.initialized || !s_vk.frameActive || s_vk.cmd == VK_NULL_HANDLE)
        return false;
    state.valid = true;
    return true;
}

bool copyBackbufferToTexture(rdgfx::BackbufferCopyState &state,
                             uint32_t &texId, uint32_t &auxId,
                             int &texW, int &texH,
                             int wantW, int wantH,
                             int vx, int vy, int vw, int vh,
                             int dstW, int dstH,
                             bool linearFilter)
{
    ProbeTexScope texProbe; // PROBE-RDG4P
    (void)auxId;
    if (!state.valid || !s_vk.initialized || !s_vk.frameActive || s_vk.cmd == VK_NULL_HANDLE)
        return false;
    if (wantW <= 0 || wantH <= 0 || vw <= 0 || vh <= 0 || dstW <= 0 || dstH <= 0)
        return false;

    if (texId == 0u || texW != wantW || texH != wantH)
    {
        if (texId != 0u)
        {
            rdgfx_vk::freeTexture(texId);
            texId = 0u;
        }
        SamplerKey copySamp{rdgfx::TextureFilter::Linear, rdgfx::TextureFilter::Linear,
                            rdgfx::TextureWrap::Clamp, rdgfx::TextureWrap::Clamp};
        texId = createTexture2DInternal(nullptr, wantW, wantH, 1u, copySamp, true);
        if (texId == 0u)
            return false;
        texW = wantW;
        texH = wantH;
    }

    const GpuTexture *tex = s_vk.textures.find(texId); // PERF-RDG4R
    if (!tex)
        return false;

    const int tw = static_cast<int>(s_vk.targetW);
    const int th = static_cast<int>(s_vk.targetH);
    const int sx0 = std::max(0, std::min(tw, vx));
    const int sx1 = std::max(0, std::min(tw, vx + vw));
    const int sy0 = std::max(0, std::min(th, th - (vy + vh)));
    const int sy1 = std::max(0, std::min(th, th - vy));
    if (sx1 <= sx0 || sy1 <= sy0)
        return false;

    if (s_vk.inRenderPass)
    {
        vkCmdEndRendering(s_vk.cmd);
        s_vk.inRenderPass = false;
        invalidateCommandBufferState(); // PERF-RDG4R
    }
    else if (s_vk.firstPassInFrame)
    {
        const bool useMsaa = (s_vk.msaaSamples > VK_SAMPLE_COUNT_1_BIT && s_vk.resolveImage != VK_NULL_HANDLE);
        const VkImageLayout curLayout = useMsaa ? s_vk.resolveLayout : s_vk.colorLayout;
        if (curLayout == VK_IMAGE_LAYOUT_UNDEFINED)
        {
            ensureRenderPass(true, 0.0f, 0.0f, 0.0f, 1.0f);
            vkCmdEndRendering(s_vk.cmd);
            s_vk.inRenderPass = false;
            invalidateCommandBufferState(); // PERF-RDG4R
        }
    }

    const bool useMsaa = (s_vk.msaaSamples > VK_SAMPLE_COUNT_1_BIT && s_vk.resolveImage != VK_NULL_HANDLE);
    VkImage srcImage = useMsaa ? s_vk.resolveImage : s_vk.colorImage;
    VkImageLayout &srcLayout = useMsaa ? s_vk.resolveLayout : s_vk.colorLayout;

    imageBarrier(s_vk.cmd, srcImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT,
                 srcLayout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    srcLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;

    imageBarrier(s_vk.cmd, tex->image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);

    VkImageBlit blit{};
    blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    blit.srcOffsets[0] = {sx0, sy0, 0};
    blit.srcOffsets[1] = {sx1, sy1, 1};
    blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    blit.dstOffsets[0] = {0, 0, 0};
    blit.dstOffsets[1] = {std::min(dstW, texW), std::min(dstH, texH), 1};
    vkCmdBlitImage(s_vk.cmd,
                   srcImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   tex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   1, &blit, linearFilter ? VK_FILTER_LINEAR : VK_FILTER_NEAREST);

    imageBarrier(s_vk.cmd, srcImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                 VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    srcLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    imageBarrier(s_vk.cmd, tex->image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

    return true;
}

void endBackbufferCopy(const rdgfx::BackbufferCopyState &) {}

// FIX-TV
void setTvSnapCapture(bool capture)
{
    s_vk.tvSnapCapture = capture;
}

bool getTvSnapTex(uint32_t &outTexId, int &outW, int &outH)
{
    if (!s_vk.tvSnapValid || s_vk.tvSnapTexId == 0u || s_vk.tvSnapW <= 0 || s_vk.tvSnapH <= 0)
        return false;
    outTexId = s_vk.tvSnapTexId;
    outW = s_vk.tvSnapW;
    outH = s_vk.tvSnapH;
    return true;
}

void clearTvSnapValid()
{
    s_vk.tvSnapValid = false;
}

void resetTvSnap()
{
    s_vk.tvSnapValid = false;
    s_vk.tvSnapCapture = false;
}

uint32_t getLastError() { return 0u; }

namespace { // FIX-SCN3
bool sceneryEnsureBuffers(); // FEAT-SCN2
void sceneryDrawLines(const float clipFromWorld[16]); // FEAT-SCN2
void sceneryDrawClones(const RdEnhanceFrame &frame, bool useMsaa); // FEAT-T5
bool waterGetCausticsInfo(float outBounds[4], float &outBaseY, VkImageView &outWaterHeight, VkImageView &outShoreDist,
                          VkImageView &outSparkle, VkImageView &outWaveGrad, VkSampler &outRepeatSampler); // FEAT-T7
bool sceneryEnsureSunResources(); // FEAT-SCN4
bool sceneryUpdateSunMap(const float camPos[3], const float camFwd[3], const float sunDir[3]); // FEAT-SCN4 FIX-SCN14
void scenerySunUniforms(float sunFromWorld[16], float params[4]); // FEAT-SCN4
VkImageView scenerySunView(); // FEAT-SCN4
bool sceneryUpdateFarMap(const float camPos[3], const float sunDir[3]); // FIX-SCN14
void sceneryFarUniforms(float farFromWorld[16], float params[4]); // FIX-SCN14
VkImageView sceneryFarView(); // FIX-SCN14
VkSampler scenerySunSampler(); // FEAT-SCN4
void sceneryDrawCastersDebug(const float camera[16], const double clipFromWorld[4][4], const double invClip[4][4], const float sunDir[3]); // FEAT-SCN7
bool sceneryUpdateCharMap(const float camPos[3], const float camFwd[3], const float sunDir[3], const float camera[16]); // FEAT-SCN10
void sceneryCharUniforms(float charFromWorld[16], float params[4]); // FEAT-SCN10
VkImageView sceneryCharView(); // FEAT-SCN10
void sceneryCharFarUniforms(float charFarFromWorld[16], float params[4]); // FIX-SCN16
VkImageView sceneryCharFarView(); // FIX-SCN16
void sceneryGetFlashMapInfo(bool &nearValid, bool &farValid, bool &charValid, bool &charFarValid,
                            int64_t &nearSnapX, int64_t &nearSnapY, uint64_t &sceneryGen); // FIX-SCN19
VkImageView reliefView(); // FEAT-RELIEF
VkImageView reliefGeoView(); // FEAT-RELIEF2
void reliefDraw(const RdEnhanceFrame &frame, bool needed, float depth, float distance, float smooth, float flat); // FEAT-RELIEF FEAT-RELIEF2b FEAT-RELIEF2d
void dofDraw(const RdEnhanceFrame &frame, bool useMsaa, bool debugFocus); // FEAT-DOF1
bool dofDrawHybrid(const float *maskDepths, const float *maskAlphas, const uint8_t *maskAlways, uint32_t maskCount,
                   const float *compDepths, const float *compFixes, const uint8_t *compAlways, uint32_t compCount,
                   uint32_t comp44Count, float comp44Alpha, bool zLessEqual, int levels,
                   int vx, int vy, int vw, int vh); // FIX-T191
bool csBlurDraw(const RdEnhanceFrame &frame); // FEAT-T222
void waterDraw(const RdEnhanceFrame &frame, bool useMsaa); // FEAT-WATER2
void waterDrawDebug(const RdEnhanceFrame &frame, bool useMsaa); // FEAT-WATER1
} // namespace // FIX-SCN3
#include "rd_enhance_vk.inc" // FEAT-ENH1
#include "rd_scenery_vk.inc" // FEAT-SCN2
#include "rd_relief_vk.inc" // FEAT-RELIEF
#include "rd_dof_vk.inc" // FEAT-DOF1
#include "rd_csblur_vk.inc" // FEAT-T222
#include "rd_water_vk.inc" // FEAT-WATER1

#undef vkAllocateMemory // PROBE-T93
#undef vkFreeMemory // PROBE-T93
#undef vkCreateGraphicsPipelines // PROBE-T100
#undef vkCreateComputePipelines // PROBE-T100

void logVkMemStatsInternal() // PROBE-T93
{
    if (!probeMemLogOn())
        return;
    uint64_t totalBytes = 0;
    uint64_t devBytes = 0;
    uint64_t hostBytes = 0;
    size_t totalCount = 0;
    std::vector<std::pair<std::string, ProbeVkSiteTotals>> sortedSites; // FIX-MEM2
    {
        std::lock_guard<std::mutex> lk(s_probeVkMemMtx);
        totalCount = s_probeVkMemMap.size();
        for (const auto &kv : s_probeVkMemMap)
        {
            const ProbeVkMemInfo &info = kv.second;
            totalBytes += info.bytes;
            if (info.deviceLocal)
                devBytes += info.bytes;
            else
                hostBytes += info.bytes;
        }
        sortedSites.assign(s_probeVkSiteTotals.begin(), s_probeVkSiteTotals.end()); // FIX-MEM2
    }
    std::sort(sortedSites.begin(), sortedSites.end(), [](const auto &a, const auto &b) { // FIX-MEM2
        return a.second.bytes > b.second.bytes; // FIX-MEM2
    }); // FIX-MEM2
    std::string detail;
    const size_t maxSites = sortedSites.size() < 6u ? sortedSites.size() : 6u; // FIX-MEM2
    for (size_t i = 0u; i < maxSites; ++i) // FIX-MEM2
    {
        const auto &kv = sortedSites[i]; // FIX-MEM2
        char buf[128]; // FIX-MEM2
        std::snprintf(buf, sizeof(buf), " site=%s:%.2fMB(%u)", // FIX-MEM2
                      kv.first.c_str(), // FIX-MEM2
                      static_cast<double>(kv.second.bytes) / (1024.0 * 1024.0), // FIX-MEM2
                      kv.second.count); // FIX-MEM2
        detail += buf; // FIX-MEM2
    }
    ps2xSafeLog("[mem] vk: total=%.2fMB dev=%.2fMB host=%.2fMB cnt=%zu%s\n",
                static_cast<double>(totalBytes) / (1024.0 * 1024.0),
                static_cast<double>(devBytes) / (1024.0 * 1024.0),
                static_cast<double>(hostBytes) / (1024.0 * 1024.0),
                totalCount,
                detail.c_str());
}

} // namespace rdgfx_vk

// FEAT-ENH1
void ps2xEnhanceApply(const RdEnhanceFrame &frame)
{
    if (rdgfx_vk::active())
        rdgfx_vk::enhanceApply(frame);
}

void ps2xLevelHoldQueryReady(uint64_t scnGen, const char *stage,
                             bool &outScnGpu, bool &outShadows, bool &outWater, bool &outBounce, bool &outHasSun) // FEAT-T104
{
    outScnGpu = false;
    outShadows = false;
    outWater = false;
    outBounce = false;
    outHasSun = false;
    if (!rdgfx_vk::active() || scnGen == 0u)
        return;
    using namespace rdgfx_vk;
    outScnGpu = (s_scn.uploadedGen == scnGen) && (s_scn.vertexBuffer.buffer != VK_NULL_HANDLE);
    outHasSun = stage && (s_enh.fx.lastSunStage == stage) && s_enh.fx.lastHasSun;
    const bool sunReady = s_scn.sunMapValid && (s_scn.sunCachedGen == scnGen);
    const bool farReady = s_scn.farMapValid && (s_scn.farCachedGen == scnGen);
    outShadows = outScnGpu && sunReady && farReady;
    outWater = (s_water.holdAppliedGen == scnGen) && (s_water.seabedView != VK_NULL_HANDLE);
    const std::shared_ptr<const RdBounceGrid> bg = ps2xBounceCurrent();
    outBounce = bg && !bg->probes.empty() &&
                (s_enh.fx.bounceBuf.buffer != VK_NULL_HANDLE) &&
                (s_enh.fx.bounceUploadedGen == bg->generation);
}

void ps2xLevelHoldQueryWaterDiag(uint64_t &outHoldAppliedGen, bool &outHasSeabedView) // FEAT-T108
{
    outHoldAppliedGen = 0;
    outHasSeabedView = false;
    if (!rdgfx_vk::active())
        return;
    using namespace rdgfx_vk;
    outHoldAppliedGen = s_water.holdAppliedGen;
    outHasSeabedView = (s_water.seabedView != VK_NULL_HANDLE);
}

void ps2xLevelHoldVkCheckCapture() // FEAT-T108
{
    if (!rdgfx_vk::active())
        return;
    using namespace rdgfx_vk;
    const uint64_t seq = ::ps2xLevelHoldCaptureSeq();
    if (seq == 0u || seq == s_vk.holdCaptureSeenSeq)
        return;
    s_vk.holdCaptureSeenSeq = seq;
    s_vk.holdCopyValid = false;
    s_vk.holdCaptureFromVkPending = false;
    s_vk.holdCaptureFromCpuPending = false;
    if (s_vk.lastPresentWasVk && s_vk.hasLastLiveVkFrame)
    {
        s_vk.holdCaptureFromVkPending = true;
        return;
    }
    uint32_t cw = 0u, ch = 0u, cstride = 0u;
    const uint8_t *rgba = ::ps2xSdlLastFrameRgba(cw, ch, cstride);
    if (rgba && cw > 0u && ch > 0u)
    {
        const size_t rowBytes = static_cast<size_t>(cw) * 4u;
        const size_t srcStride = (cstride >= rowBytes) ? static_cast<size_t>(cstride) : rowBytes;
        s_vk.holdPendingCpuRgba.resize(rowBytes * static_cast<size_t>(ch));
        for (uint32_t y = 0u; y < ch; ++y)
            std::memcpy(s_vk.holdPendingCpuRgba.data() + static_cast<size_t>(y) * rowBytes,
                        rgba + static_cast<size_t>(y) * srcStride, rowBytes);
        s_vk.holdPendingCpuW = static_cast<int>(cw);
        s_vk.holdPendingCpuH = static_cast<int>(ch);
        s_vk.holdCaptureFromCpuPending = true;
    }
}

void ps2xLevelHoldVkNoteClassicPresent() // FEAT-T108
{
    rdgfx_vk::s_vk.lastPresentWasVk = false;
}

bool ps2xLevelHoldVkHasCopyOrPending() // FEAT-T108
{
    if (!rdgfx_vk::active())
        return false;
    using namespace rdgfx_vk;
    return s_vk.holdCopyValid || s_vk.holdCaptureFromVkPending || s_vk.holdCaptureFromCpuPending;
}

// FEAT-FSR1
bool ps2xEnhanceFgImages(RdEnhanceFgImages &out)
{
    out = RdEnhanceFgImages{};
    return rdgfx_vk::active() && rdgfx_vk::enhanceFgImages(out);
}

void ps2xRdSunSampleRect(float x0, float y0, float x1, float y1, float fbW, float fbH) // FIX-SUN1
{
    if (rdgfx_vk::active())
        rdgfx_vk::sunSampleRect(x0, y0, x1, y1, fbW, fbH);
}

void ps2xRdSunApplyAlpha() // FIX-SUN1
{
    if (rdgfx_vk::active())
        rdgfx_vk::sunApplyAlpha(false);
}

void ps2xRdProbeTexSamples(uint32_t texId, uint32_t kind, uint64_t frame) // DIAG-PSUN1
{
    if (rdgfx_vk::active())
        rdgfx_vk::psunProbeTex(texId, kind, frame);
}

bool ps2xRdProbeTexPop(uint64_t *frame, uint32_t *kind, uint8_t *rgba36) // DIAG-PSUN1
{
    return rdgfx_vk::psunPop(frame, kind, rgba36);
}

void ps2xRdSunApplyAlphaForce() // PROBE-SUN
{
    if (rdgfx_vk::active())
        rdgfx_vk::sunApplyAlpha(true);
}

bool ps2xRdSunLastDir(float outDir[3], float outCam[3]) // FEAT-LIGHT1
{
    if (!rdgfx_vk::active())
        return false;
    return rdgfx_vk::sunGetLastDir(outDir, outCam);
}

bool ps2xPerfHudEnabled() // FEAT-PERFHUD
{
    return rdgfx_vk::s_perf.enabled.load(std::memory_order_relaxed);
}

void ps2xPerfHudToggle() // FEAT-PERFHUD
{
    const bool next = !rdgfx_vk::s_perf.enabled.load(std::memory_order_relaxed);
    rdgfx_vk::s_perf.enabled.store(next, std::memory_order_relaxed);
    ps2xSafeLog("[perfhud] %s\n", next ? "on" : "off");
}

void ps2xPerfHudGet(RdPerfHudData &out) // FEAT-PERFHUD
{
    std::lock_guard<std::mutex> lock(rdgfx_vk::s_perf.mtx);
    out = rdgfx_vk::s_perf.published;
    out.enabled = rdgfx_vk::s_perf.enabled.load(std::memory_order_relaxed);
}

void ps2xPerfHudSetGrassBlades(int n) // FEAT-GRASS
{
    rdgfx_vk::s_perf.lastGrassBlades = n;
}

// FEAT-T10 FEAT-T11 FEAT-T12 FEAT-T14 FEAT-T16: expose ToD, Weather, and Gloss symbols at global scope
void ps2xTodOnStageChanged(const char *stage) { rdgfx_vk::ps2xTodOnStageChanged(stage); }
float ps2xTodCurrentHour() { return rdgfx_vk::ps2xTodCurrentHour(); }
void ps2xTodSetCurrentHour(float hour) { rdgfx_vk::ps2xTodSetCurrentHour(hour); }
void ps2xWeatherOnStageChanged(const char *stage) { rdgfx_vk::ps2xWeatherOnStageChanged(stage); }
int ps2xWeatherEffectiveType(bool zoneAllow) { return rdgfx_vk::ps2xWeatherEffectiveType(zoneAllow); }
float ps2xWeatherEffectiveIntensity(bool zoneAllow) { return rdgfx_vk::ps2xWeatherEffectiveIntensity(zoneAllow); }
RdGlossBrush ps2xGlossBrushGet() { return rdgfx_vk::ps2xGlossBrushGet(); }
void ps2xGlossBrushSet(const RdGlossBrush &b) { rdgfx_vk::ps2xGlossBrushSet(b); }
void ps2xGlossFill(uint8_t value) { rdgfx_vk::ps2xGlossFill(value); }
void ps2xGlossPresetWetShore() { rdgfx_vk::ps2xGlossPresetWetShore(); }
bool ps2xGlossSave() { return rdgfx_vk::ps2xGlossSave(); }
bool ps2xGlossUnsaved() { return rdgfx_vk::ps2xGlossUnsaved(); }

// FEAT-T30 FEAT-T31: expose water obstacle & projection symbols once at global scope
std::vector<WaterObstacleShape> ps2xWaterObstaclesGet() { return rdgfx_vk::waterObstaclesGet(); }
void ps2xWaterObstaclesSet(const std::vector<WaterObstacleShape> &shapes) { rdgfx_vk::waterObstaclesSet(shapes); }
bool ps2xWaterObstaclesSaveForZone() { return rdgfx_vk::waterObstaclesSaveForZone(); }
bool ps2xWaterObstaclesLoadForZone() { return rdgfx_vk::waterObstaclesLoadForZone(); }
bool ps2xWaterUnprojectToPlane(float normX, float normY, float outXz[2]) { return rdgfx_vk::waterUnprojectToPlane(normX, normY, outXz); }
bool ps2xWaterProjectWorld(const float worldXyz[3], float outNormXy[2]) { return rdgfx_vk::waterProjectWorld(worldXyz, outNormXy); }
float ps2xWaterGetBaseY() { return rdgfx_vk::waterGetBaseY(); }

// FEAT-T39: runtime-only water layer debug mask & show mode
namespace rdgfx_vk
{
    static std::atomic<uint32_t> s_waterDbgMask{0x1FFFFu};
    static std::atomic<int> s_waterDbgShow{0};
}
uint32_t ps2xWaterDebugMask() { return rdgfx_vk::s_waterDbgMask.load(std::memory_order_relaxed); }
void ps2xWaterDebugSetMask(uint32_t mask) { rdgfx_vk::s_waterDbgMask.store(mask & 0x1FFFFu, std::memory_order_relaxed); }
int ps2xWaterDebugShowMode() { return rdgfx_vk::s_waterDbgShow.load(std::memory_order_relaxed); }
void ps2xWaterDebugSetShowMode(int mode) { rdgfx_vk::s_waterDbgShow.store(std::clamp(mode, 0, 11), std::memory_order_relaxed); } // FEAT-T43 FEAT-T44 FEAT-T45 FEAT-T49
const char *ps2xWaterFoamStatsText() { return rdgfx_vk::s_waterFoamStatsBuf; } // FEAT-T52 FEAT-T53

// PROBE-T63: 3D draw order dump & draw limit probe
void ps2xProbeRequestDrawOrderDump() { rdgfx_vk::s_probeDumpReq.store(true, std::memory_order_relaxed); }
int ps2xProbeGetDrawLimit() { return rdgfx_vk::s_probeDrawLimit.load(std::memory_order_relaxed); }
void ps2xProbeSetDrawLimit(int limit) { rdgfx_vk::s_probeDrawLimit.store(std::clamp(limit, 0, 4000), std::memory_order_relaxed); }
uint32_t ps2xProbeGetLast3dDrawCount() { return rdgfx_vk::s_probeLast3dCount.load(std::memory_order_relaxed); }

// FEAT-T65: runtime-only cutout depth threshold (0..96, default 8, 0 = off)
int ps2xWaterCutoutDepthThreshold() { return rdgfx_vk::s_cutoutDepthThresh.load(std::memory_order_relaxed); }
void ps2xWaterSetCutoutDepthThreshold(int v) { rdgfx_vk::s_cutoutDepthThresh.store(std::clamp(v, 0, 96), std::memory_order_relaxed); }

void ps2xRdVkLogMemStats() { rdgfx_vk::logVkMemStatsInternal(); } // PROBE-T93

// FEAT-T112: Emitter pick runtime-only state
bool ps2xEmitPickGet() { return rdgfx_vk::s_emitPickOn.load(std::memory_order_relaxed); }
void ps2xEmitPickSet(bool on)
{
    const bool prev = rdgfx_vk::s_emitPickOn.exchange(on, std::memory_order_relaxed);
    if (on && !prev)
        rdgfx_vk::s_emitPickGen.fetch_add(1u, std::memory_order_relaxed);
    if (!on)
        rdgfx_vk::s_emitClickPending.store(false, std::memory_order_relaxed);
}
void ps2xEmitPickClick(float normX, float normY)
{
    if (!rdgfx_vk::s_emitPickOn.load(std::memory_order_relaxed))
        return;
    std::lock_guard<std::mutex> lk(rdgfx_vk::s_emitMutex);
    rdgfx_vk::s_emitClickNormX = normX;
    rdgfx_vk::s_emitClickNormY = normY;
    rdgfx_vk::s_emitClickPending.store(true, std::memory_order_release);
}
std::string ps2xEmitPickLastText()
{
    std::lock_guard<std::mutex> lk(rdgfx_vk::s_emitMutex);
    return rdgfx_vk::s_emitLastText;
}
RdEmitClickInfo ps2xEmitPickLastClick() // FEAT-T115
{
    std::lock_guard<std::mutex> lk(rdgfx_vk::s_emitMutex);
    return rdgfx_vk::s_emitClickInfo;
}
void ps2xEmitLightsStats(int &outActive, int &outCandidates) // FEAT-T115
{
    outActive = rdgfx_vk::s_emitActiveCount.load(std::memory_order_relaxed);
    outCandidates = rdgfx_vk::s_emitCandidateCount.load(std::memory_order_relaxed);
}

namespace rdgfx // FIX-T191
{
bool drawHybridDof(const float *maskDepths, const float *maskAlphas, const uint8_t *maskAlways, uint32_t maskCount,
                   const float *compDepths, const float *compFixes, const uint8_t *compAlways, uint32_t compCount,
                   uint32_t comp44Count, float comp44Alpha, bool zLessEqual, int levels,
                   int vx, int vy, int vw, int vh) // FIX-T191 // FIX-T194
{
    return rdgfx_vk::dofDrawHybrid(maskDepths, maskAlphas, maskAlways, maskCount,
                                   compDepths, compFixes, compAlways, compCount,
                                   comp44Count, comp44Alpha, zLessEqual, levels, vx, vy, vw, vh);
}
bool drawCsBlur(const RdEnhanceFrame &frame) // FEAT-T222
{
    return rdgfx_vk::csBlurDraw(frame);
}
} // namespace rdgfx

#else
void ps2xRdVkLogMemStats() {} // PROBE-T93
void ps2xLevelHoldQueryWaterDiag(uint64_t &outHoldAppliedGen, bool &outHasSeabedView) { outHoldAppliedGen = 0; outHasSeabedView = false; } // FEAT-T108
void ps2xLevelHoldVkCheckCapture() {} // FEAT-T108
void ps2xLevelHoldVkNoteClassicPresent() {} // FEAT-T108
bool ps2xLevelHoldVkHasCopyOrPending() { return false; } // FEAT-T108
bool ps2xEmitPickGet() { return false; } // FEAT-T112
void ps2xEmitPickSet(bool) {} // FEAT-T112
void ps2xEmitPickClick(float, float) {} // FEAT-T112
std::string ps2xEmitPickLastText() { return {}; } // FEAT-T112
RdEmitClickInfo ps2xEmitPickLastClick() { return {}; } // FEAT-T115
void ps2xEmitLightsStats(int &outActive, int &outCandidates) { outActive = 0; outCandidates = 0; } // FEAT-T115
namespace rdgfx // FIX-T191
{
bool drawHybridDof(const float *, const float *, const uint8_t *, uint32_t,
                   const float *, const float *, const uint8_t *, uint32_t,
                   uint32_t, float, bool, int, int, int, int, int) { return false; } // FIX-T191 // FIX-T194
} // namespace rdgfx
#endif // PS2X_HAS_SDL3
