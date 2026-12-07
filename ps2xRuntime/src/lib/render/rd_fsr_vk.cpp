// FEAT-FSR2: FSR frame generation (FidelityFX SDK 1.1.4, Vulkan, DLL loaded at runtime).
// All calls come from the render thread, which is also the presenting thread; the FFX contexts
// are therefore never entered concurrently (the dispatch callback runs inside our present call).
#if defined(PS2X_HAS_SDL3)

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include <vulkan/vulkan.h>

#include "rd_enhance.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>

extern void ps2xSafeLog(const char *fmt, ...);

#if defined(PS2X_HAS_FFX) && defined(_WIN32)

#include <ffx_api/ffx_api_loader.h>
#include <ffx_api/ffx_framegeneration.h>
#include <ffx_api/vk/ffx_api_vk.h>

namespace
{
    // Formats of the images described by RdEnhanceFgImages.
    constexpr VkFormat kMotionFormat = VK_FORMAT_R16G16_SFLOAT;
    constexpr VkFormat kDepthFormat = VK_FORMAT_R32_SFLOAT;

    struct FsrState
    {
        bool loadTried = false;
        HMODULE dll = nullptr;
        ffxFunctions fn{};

        VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
        VkDevice device = VK_NULL_HANDLE;

        // Frame generation swapchain context: lives until shutdown.
        ffxContext swapCtx = nullptr;
        ffxQueryDescSwapchainReplacementFunctionsVK rep{};
        VkSwapchainKHR swapchain = VK_NULL_HANDLE;
        VkFormat swapFormat = VK_FORMAT_UNDEFINED;
        VkExtent2D extent{0, 0};
        bool pacingOk = true;

        // Frame generation context: lives as long as display and render size do.
        ffxContext fgCtx = nullptr;
        uint32_t fgRenderW = 0, fgRenderH = 0;
        uint32_t failedW = 0, failedH = 0; // do not retry a failed creation every frame

        VkImage hudless = VK_NULL_HANDLE;
        VkDeviceMemory hudlessMem = VK_NULL_HANDLE;
        VkImageCreateInfo hudlessInfo{};

        uint64_t frameId = 0;
        bool configured = false; // generation was configured on for the present being built
        bool enabled = false;    // last configured state
        bool reset = true;       // next generated frame must not use history
        std::chrono::steady_clock::time_point lastWorld{};

        uint32_t statReal = 0;
        uint64_t statPresentBase = 0;
        std::chrono::steady_clock::time_point statStart{};
        bool errorLogged = false;

        bool sawWorld = false; // a usable world frame arrived since the last present
        uint32_t streak = 0;   // consecutive presents with one
        bool dispatchBroken = false; // the swapchain would present undefined images: stop generating
    };

    FsrState s_fsr;

    // Enabling or disabling stalls the GPU and restarts the FFX threads, so wait for a steady world.
    constexpr uint32_t kWarmupFrames = 4;

    // Counters of one second; render thread only (the dispatch callback runs inside our present).
    struct FsrDiag
    {
        uint32_t events[kRdFsrEventCount] = {};
        uint32_t world = 0, pacing = 0, repeat = 0, context = 0, warmup = 0, nogen = 0, configFail = 0, prepareFail = 0;
        uint32_t prepared = 0, dispatch = 0, dispatchFail = 0, toggles = 0, swapchains = 0;
        uint32_t acquires = 0, acquireNotOk = 0, presents = 0, presentNotOk = 0;
        int lastAcquireError = 0, lastPresentError = 0;
        double acquireSum = 0.0, acquireMax = 0.0, presentSum = 0.0, presentMax = 0.0;
    };

    FsrDiag s_diag;

    bool fsrEnvOn(const char *name)
    {
        const char *e = std::getenv(name);
        return e && e[0] == '1';
    }

    // Per-second lines, watchdog and PS2X_FSR_NOGEN exist only with PS2X_FSR_DIAG=1.
    bool fsrDiagOn()
    {
        static const bool on = fsrEnvOn("PS2X_FSR_DIAG");
        return on;
    }

    int64_t fsrNowMs()
    {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    double fsrMsSince(std::chrono::steady_clock::time_point start)
    {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    }

    // A hang leaves no per-second line, so a second thread names the call the render thread is in.
    std::atomic<const char *> s_step{nullptr};
    std::atomic<int64_t> s_stepStartMs{0};
    std::atomic<int64_t> s_lastPresentMs{0};
    std::atomic<bool> s_watch{false};

    const char *fsrEnter(const char *step)
    {
        if (!fsrDiagOn())
            return nullptr;
        s_stepStartMs.store(fsrNowMs());
        return s_step.exchange(step);
    }

    struct FsrStep
    {
        const char *previous;
        explicit FsrStep(const char *step) : previous(fsrEnter(step)) {}
        ~FsrStep() { fsrEnter(previous); }
    };

    void fsrStartWatchdog()
    {
        if (!fsrDiagOn() || s_watch.exchange(true))
            return;
        std::thread([] {
            int64_t lastReport = 0;
            while (s_watch.load())
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(500));
                const int64_t now = fsrNowMs();
                if (now - lastReport < 2000)
                    continue;
                const char *step = s_step.load();
                const int64_t stepMs = now - s_stepStartMs.load();
                const int64_t last = s_lastPresentMs.load();
                if (step && stepMs > 2000)
                    ps2xSafeLog("[fsr] watchdog: render thread in '%s' for %lld ms\n", step, static_cast<long long>(stepMs));
                else if (last != 0 && now - last > 3000)
                    ps2xSafeLog("[fsr] watchdog: no present for %lld ms (not inside a marked call)\n",
                                static_cast<long long>(now - last));
                else
                    continue;
                lastReport = now;
            }
        }).detach();
    }

    void fsrLogError(const char *what, unsigned code)
    {
        if (s_fsr.errorLogged)
            return;
        s_fsr.errorLogged = true;
        ps2xSafeLog("[fsr] %s failed code=%u\n", what, code);
    }

    // The DLL calls these without a null check.
    bool fsrDeviceFunctionsPresent(VkDevice device)
    {
        static const char *const names[] = {
            "vkGetBufferMemoryRequirements2KHR", "vkGetBufferMemoryRequirements", "vkGetImageMemoryRequirements",
            "vkFlushMappedMemoryRanges", "vkCreateDescriptorPool", "vkDestroyDescriptorPool", "vkCreateSampler",
            "vkDestroySampler", "vkCreateDescriptorSetLayout", "vkDestroyDescriptorSetLayout", "vkAllocateDescriptorSets",
            "vkFreeDescriptorSets", "vkUpdateDescriptorSets", "vkCreateBuffer", "vkDestroyBuffer", "vkCreateBufferView",
            "vkDestroyBufferView", "vkCreateImage", "vkDestroyImage", "vkCreateImageView", "vkDestroyImageView",
            "vkCreateShaderModule", "vkDestroyShaderModule", "vkCreatePipelineLayout", "vkDestroyPipelineLayout",
            "vkCreateComputePipelines", "vkDestroyPipeline", "vkAllocateMemory", "vkFreeMemory", "vkMapMemory",
            "vkUnmapMemory", "vkBindBufferMemory", "vkBindImageMemory", "vkCmdPipelineBarrier", "vkCmdBindPipeline",
            "vkCmdBindDescriptorSets", "vkCmdDispatch", "vkCmdDispatchIndirect", "vkCmdCopyBuffer", "vkCmdCopyImage",
            "vkCmdCopyBufferToImage", "vkCmdClearColorImage", "vkCmdFillBuffer", "vkCreateSwapchainKHR",
            "vkDestroySwapchainKHR", "vkGetSwapchainImagesKHR", "vkAcquireNextImageKHR", "vkQueuePresentKHR"};
        bool ok = true;
        for (const char *name : names)
        {
            if (!vkGetDeviceProcAddr(device, name))
            {
                ps2xSafeLog("[fsr] device function %s is missing\n", name);
                ok = false;
            }
        }
        return ok;
    }

    uint32_t fsrMemoryType(uint32_t bits)
    {
        VkPhysicalDeviceMemoryProperties props{};
        vkGetPhysicalDeviceMemoryProperties(s_fsr.physicalDevice, &props);
        for (uint32_t i = 0; i < props.memoryTypeCount; ++i)
            if ((bits & (1u << i)) && (props.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))
                return i;
        return UINT32_MAX;
    }

    void fsrDestroyHudless()
    {
        if (s_fsr.hudless != VK_NULL_HANDLE)
            vkDestroyImage(s_fsr.device, s_fsr.hudless, nullptr);
        if (s_fsr.hudlessMem != VK_NULL_HANDLE)
            vkFreeMemory(s_fsr.device, s_fsr.hudlessMem, nullptr);
        s_fsr.hudless = VK_NULL_HANDLE;
        s_fsr.hudlessMem = VK_NULL_HANDLE;
    }

    // Same size and format as the swapchain. One image is enough: allowAsyncWorkloads is false, so
    // generation runs on the game queue ahead of the next frame's writes.
    bool fsrCreateHudless()
    {
        VkImageCreateInfo &ici = s_fsr.hudlessInfo;
        ici = VkImageCreateInfo{};
        ici.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        ici.imageType = VK_IMAGE_TYPE_2D;
        ici.format = s_fsr.swapFormat;
        ici.extent = {s_fsr.extent.width, s_fsr.extent.height, 1};
        ici.mipLevels = 1;
        ici.arrayLayers = 1;
        ici.samples = VK_SAMPLE_COUNT_1_BIT;
        ici.tiling = VK_IMAGE_TILING_OPTIMAL;
        ici.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        ici.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        if (vkCreateImage(s_fsr.device, &ici, nullptr, &s_fsr.hudless) != VK_SUCCESS)
            return false;
        VkMemoryRequirements req{};
        vkGetImageMemoryRequirements(s_fsr.device, s_fsr.hudless, &req);
        VkMemoryAllocateInfo mai{};
        mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        mai.allocationSize = req.size;
        mai.memoryTypeIndex = fsrMemoryType(req.memoryTypeBits);
        if (mai.memoryTypeIndex == UINT32_MAX ||
            vkAllocateMemory(s_fsr.device, &mai, nullptr, &s_fsr.hudlessMem) != VK_SUCCESS)
            return false;
        return vkBindImageMemory(s_fsr.device, s_fsr.hudless, s_fsr.hudlessMem, 0) == VK_SUCCESS;
    }

    ffxReturnCode_t fsrDispatchCallback(ffxDispatchDescFrameGeneration *params, void *user)
    {
        if (s_fsr.reset)
        {
            params->reset = true;
            s_fsr.reset = false;
        }
        FsrStep step("frame generation dispatch");
        const ffxReturnCode_t rc = s_fsr.fn.Dispatch(static_cast<ffxContext *>(user), &params->header);
        ++s_diag.dispatch;
        if (rc != FFX_API_RETURN_OK)
        {
            ++s_diag.dispatchFail;
            s_fsr.dispatchBroken = true;
            fsrLogError("frame generation dispatch", rc);
        }
        return rc;
    }

    // detach: remove our callback from the swapchain before the context goes away.
    bool fsrConfigure(bool enable, const FfxApiResource &hudless, bool detach)
    {
        ffxConfigureDescFrameGeneration desc{};
        desc.header.type = FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION;
        desc.swapChain = reinterpret_cast<void *>(s_fsr.swapchain);
        desc.frameGenerationCallback = detach ? nullptr : &fsrDispatchCallback;
        desc.frameGenerationCallbackUserContext = detach ? nullptr : static_cast<void *>(&s_fsr.fgCtx);
        desc.frameGenerationEnabled = enable;
        desc.allowAsyncWorkloads = false;
        desc.HUDLessColor = hudless;
        desc.generationRect = {0, 0, static_cast<int32_t>(s_fsr.extent.width), static_cast<int32_t>(s_fsr.extent.height)};
        desc.frameID = ++s_fsr.frameId;
        if (enable != s_fsr.enabled)
            ++s_diag.toggles;
        FsrStep step(enable ? "configure on" : "configure off");
        const ffxReturnCode_t rc = s_fsr.fn.Configure(&s_fsr.fgCtx, &desc.header);
        if (rc != FFX_API_RETURN_OK)
        {
            fsrLogError("configure", rc);
            return false;
        }
        s_fsr.enabled = enable;
        if (!enable)
            s_fsr.reset = true;
        return true;
    }

    bool fsrEnsureFrameContext(uint32_t renderW, uint32_t renderH)
    {
        if (s_fsr.fgCtx && s_fsr.fgRenderW == renderW && s_fsr.fgRenderH == renderH)
            return true;
        if (s_fsr.failedW == renderW && s_fsr.failedH == renderH)
            return false;
        ps2xFsrVkReleaseFrameContext();

        const uint32_t format = ffxApiGetSurfaceFormatVK(s_fsr.swapFormat);

        ffxCreateBackendVKDesc backend{};
        backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK;
        backend.vkDevice = s_fsr.device;
        backend.vkPhysicalDevice = s_fsr.physicalDevice;
        backend.vkDeviceProcAddr = vkGetDeviceProcAddr;

        ffxCreateContextDescFrameGeneration desc{};
        desc.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION;
        desc.header.pNext = &backend.header;
        desc.flags = 0; // depth 0 near .. 1 far, finite; LDR; motion at render size without jitter
        desc.displaySize = {s_fsr.extent.width, s_fsr.extent.height};
        desc.maxRenderSize = {renderW, renderH};
        desc.backBufferFormat = format;

        ffxReturnCode_t rc = FFX_API_RETURN_ERROR;
        FsrStep step("create frame generation context");
        if (format != FFX_API_SURFACE_FORMAT_UNKNOWN && fsrCreateHudless())
            rc = s_fsr.fn.CreateContext(&s_fsr.fgCtx, &desc.header, nullptr);
        if (rc != FFX_API_RETURN_OK)
        {
            s_fsr.fgCtx = nullptr;
            fsrDestroyHudless();
            s_fsr.failedW = renderW;
            s_fsr.failedH = renderH;
            ps2xSafeLog("[fsr] frame generation context failed code=%u display=%ux%u render=%ux%u\n",
                        static_cast<unsigned>(rc), s_fsr.extent.width, s_fsr.extent.height, renderW, renderH);
            return false;
        }
        s_fsr.fgRenderW = renderW;
        s_fsr.fgRenderH = renderH;
        s_fsr.enabled = false;
        s_fsr.reset = true;
        if (fsrDiagOn())
            ps2xSafeLog("[fsr] frame generation context display=%ux%u render=%ux%u\n",
                    s_fsr.extent.width, s_fsr.extent.height, renderW, renderH);
        return true;
    }

    void fsrBarrier(VkCommandBuffer cmd, VkImage image, VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess,
                    VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess, VkImageLayout oldLayout, VkImageLayout newLayout)
    {
        VkImageMemoryBarrier2 b{};
        b.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
        b.srcStageMask = srcStage;
        b.srcAccessMask = srcAccess;
        b.dstStageMask = dstStage;
        b.dstAccessMask = dstAccess;
        b.oldLayout = oldLayout;
        b.newLayout = newLayout;
        b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = image;
        b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        VkDependencyInfo dep{};
        dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        dep.imageMemoryBarrierCount = 1;
        dep.pImageMemoryBarriers = &b;
        vkCmdPipelineBarrier2(cmd, &dep);
    }

    FfxApiResource fsrInput(void *image, VkFormat format, uint32_t w, uint32_t h)
    {
        VkImageCreateInfo ici{};
        ici.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        ici.imageType = VK_IMAGE_TYPE_2D;
        ici.format = format;
        ici.extent = {w, h, 1};
        ici.mipLevels = 1;
        ici.arrayLayers = 1;
        ici.usage = VK_IMAGE_USAGE_SAMPLED_BIT;
        return ffxApiGetResourceVK(image, ffxApiGetImageResourceDescriptionVK(static_cast<VkImage>(image), ici, 0),
                                   FFX_API_RESOURCE_STATE_COMPUTE_READ);
    }

    // presented: the FFX count of vkQueuePresentKHR calls on the real swapchain (passthrough, real and
    // generated alike, failed ones too; made by the FFX presenter thread while generating, so it lags
    // and replaced pacing entries never reach it).
    // generated: successful generation dispatches, i.e. frames actually computed.
    void fsrStats()
    {
        if (!fsrDiagOn())
            return;
        const auto now = std::chrono::steady_clock::now();
        const uint64_t count = s_fsr.rep.pOutGetLastPresentCountFFXAPI(s_fsr.swapchain);
        if (s_fsr.statStart == std::chrono::steady_clock::time_point{})
        {
            s_fsr.statStart = now;
            s_fsr.statPresentBase = count;
            s_fsr.statReal = 0;
        }
        if (now - s_fsr.statStart >= std::chrono::seconds(1))
        {
            const uint64_t presented = count >= s_fsr.statPresentBase ? count - s_fsr.statPresentBase : 0;
            const FsrDiag &d = s_diag;
            ps2xSafeLog("[fsr] real=%u generated=%u presented=%llu\n", s_fsr.statReal, d.dispatch - d.dispatchFail,
                        static_cast<unsigned long long>(presented));
            ps2xSafeLog("[fsr] diag hook=%u world=%u prepared=%u dispatch=%u dispatchFail=%u toggles=%u swapchains=%u ffxCount=%llu "
                        "skip: norender=%u motion=%u redraw=%u inputs=%u matrices=%u repeat=%u pacing=%u warmup=%u nogen=%u "
                        "context=%u configure=%u prepare=%u\n",
                        d.events[kRdFsrHook], d.world, d.prepared, d.dispatch, d.dispatchFail, d.toggles, d.swapchains,
                        static_cast<unsigned long long>(count), d.events[kRdFsrSkipNoRender], d.events[kRdFsrSkipMotion],
                        d.events[kRdFsrSkipRedraw], d.events[kRdFsrSkipInputs], d.events[kRdFsrSkipMatrices], d.repeat,
                        d.pacing, d.warmup, d.nogen, d.context, d.configFail, d.prepareFail);
            ps2xSafeLog("[fsr] diag acquire n=%u bad=%u(last %d) avg=%.2f max=%.1fms present n=%u bad=%u(last %d) avg=%.2f max=%.1fms\n",
                        d.acquires, d.acquireNotOk, d.lastAcquireError, d.acquires ? d.acquireSum / d.acquires : 0.0,
                        d.acquireMax, d.presents, d.presentNotOk, d.lastPresentError,
                        d.presents ? d.presentSum / d.presents : 0.0, d.presentMax);
            s_diag = FsrDiag{};
            s_fsr.statStart = now;
            s_fsr.statPresentBase = count;
            s_fsr.statReal = 0;
        }
        ++s_fsr.statReal;
    }
} // namespace

bool ps2xFsrVkLoad()
{
    if (s_fsr.loadTried)
        return s_fsr.dll != nullptr;
    s_fsr.loadTried = true;

    // Only the copy next to the executable.
    std::wstring path(32768, L'\0');
    const DWORD n = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    path.resize(n);
    const size_t slash = path.find_last_of(L"\\/");
    if (n == 0 || slash == std::wstring::npos)
        return false;
    path.resize(slash + 1);
    path += L"amd_fidelityfx_vk.dll";

    HMODULE dll = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!dll)
        return false;
    ffxLoadFunctions(&s_fsr.fn, dll);
    if (!s_fsr.fn.CreateContext || !s_fsr.fn.DestroyContext || !s_fsr.fn.Configure || !s_fsr.fn.Query || !s_fsr.fn.Dispatch)
    {
        FreeLibrary(dll);
        return false;
    }
    s_fsr.dll = dll;
    return true;
}

const char *ps2xFsrVkUnavailableReason()
{
    return "amd_fidelityfx_vk.dll missing next to the executable";
}

bool ps2xFsrVkActive()
{
    return s_fsr.swapCtx != nullptr && s_fsr.swapchain != VK_NULL_HANDLE;
}

VkResult ps2xFsrVkCreateSwapchain(VkPhysicalDevice physicalDevice, VkDevice device, const RdFsrQueues &queues,
                                  const VkSwapchainCreateInfoKHR *createInfo, VkSwapchainKHR *outSwapchain)
{
    if (!s_fsr.dll)
        return VK_ERROR_INITIALIZATION_FAILED;
    if (!s_fsr.swapCtx && !fsrDeviceFunctionsPresent(device)) // before any FFX context exists
        return VK_ERROR_INITIALIZATION_FAILED;
    s_fsr.physicalDevice = physicalDevice;
    s_fsr.device = device;

    VkSwapchainKHR swapchain = VK_NULL_HANDLE;
    if (!s_fsr.swapCtx)
    {
        auto queue = [&queues](int i) {
            VkQueueInfoFFXAPI q{};
            q.queue = static_cast<VkQueue>(queues.queue[i]);
            q.familyIndex = queues.family[i];
            q.submitFunc = nullptr; // no other thread of ours submits to these queues
            return q;
        };
        ffxCreateContextDescFrameGenerationSwapChainVK desc{};
        desc.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FGSWAPCHAIN_VK;
        desc.physicalDevice = physicalDevice;
        desc.device = device;
        desc.swapchain = &swapchain;
        desc.allocator = nullptr;
        desc.createInfo = *createInfo;
        desc.gameQueue = queue(0);
        desc.asyncComputeQueue = queue(1);
        desc.presentQueue = queue(2);
        desc.imageAcquireQueue = queue(3);
        const ffxReturnCode_t rc = s_fsr.fn.CreateContext(&s_fsr.swapCtx, &desc.header, nullptr);
        if (rc != FFX_API_RETURN_OK || swapchain == VK_NULL_HANDLE)
        {
            ps2xSafeLog("[fsr] swapchain context failed code=%u\n", static_cast<unsigned>(rc));
            s_fsr.swapCtx = nullptr;
            return VK_ERROR_INITIALIZATION_FAILED;
        }
        s_fsr.rep = ffxQueryDescSwapchainReplacementFunctionsVK{};
        s_fsr.rep.header.type = FFX_API_QUERY_DESC_TYPE_FGSWAPCHAIN_FUNCTIONS_VK;
        const ffxReturnCode_t qrc = s_fsr.fn.Query(&s_fsr.swapCtx, &s_fsr.rep.header);
        if (qrc != FFX_API_RETURN_OK || !s_fsr.rep.pOutCreateSwapchainFFXAPI || !s_fsr.rep.pOutDestroySwapchainFFXAPI ||
            !s_fsr.rep.pOutGetSwapchainImagesKHR || !s_fsr.rep.pOutAcquireNextImageKHR ||
            !s_fsr.rep.pOutQueuePresentKHR || !s_fsr.rep.pOutGetLastPresentCountFFXAPI)
        {
            ps2xSafeLog("[fsr] replacement functions query failed code=%u\n", static_cast<unsigned>(qrc));
            s_fsr.fn.DestroyContext(&s_fsr.swapCtx, nullptr); // also destroys the swapchain
            s_fsr.swapCtx = nullptr;
            return VK_ERROR_INITIALIZATION_FAILED;
        }
    }
    else
    {
        const VkResult res = s_fsr.rep.pOutCreateSwapchainFFXAPI(device, createInfo, nullptr, &swapchain, s_fsr.swapCtx);
        if (res != VK_SUCCESS)
            return res;
    }

    s_fsr.swapchain = swapchain;
    s_fsr.swapFormat = createInfo->imageFormat;
    s_fsr.extent = createInfo->imageExtent;
    s_fsr.configured = false;
    s_fsr.enabled = false;
    s_fsr.reset = true;
    s_fsr.failedW = s_fsr.failedH = 0;
    s_fsr.statStart = {};
    s_fsr.streak = 0;
    ++s_diag.swapchains;
    s_lastPresentMs.store(0);
    fsrStartWatchdog();
    *outSwapchain = swapchain;
    return VK_SUCCESS;
}

void ps2xFsrVkWaitPresents()
{
    if (!ps2xFsrVkActive())
        return;
    ffxDispatchDescFrameGenerationSwapChainWaitForPresentsVK desc{};
    desc.header.type = FFX_API_DISPATCH_DESC_TYPE_FGSWAPCHAIN_WAIT_FOR_PRESENTS_VK;
    FsrStep step("wait for presents");
    s_fsr.fn.Dispatch(&s_fsr.swapCtx, &desc.header);
}

void ps2xFsrVkReleaseFrameContext()
{
    if (!s_fsr.fgCtx)
        return;
    if (ps2xFsrVkActive())
        fsrConfigure(false, FfxApiResource{}, true);
    ps2xFsrVkWaitPresents();
    FsrStep step("destroy frame generation context");
    vkDeviceWaitIdle(s_fsr.device);
    s_fsr.fn.DestroyContext(&s_fsr.fgCtx, nullptr);
    s_fsr.fgCtx = nullptr;
    s_fsr.fgRenderW = s_fsr.fgRenderH = 0;
    s_fsr.configured = false;
    s_fsr.enabled = false;
    s_fsr.reset = true;
    fsrDestroyHudless();
}

void ps2xFsrVkDestroySwapchain(VkSwapchainKHR swapchain)
{
    if (!s_fsr.swapCtx || swapchain == VK_NULL_HANDLE)
        return;
    ps2xFsrVkReleaseFrameContext();
    ps2xFsrVkWaitPresents();
    s_fsr.rep.pOutDestroySwapchainFFXAPI(s_fsr.device, swapchain, nullptr, s_fsr.swapCtx);
    s_fsr.swapchain = VK_NULL_HANDLE;
}

void ps2xFsrVkShutdown()
{
    ps2xFsrVkReleaseFrameContext();
    s_watch.store(false);
    if (s_fsr.swapCtx)
    {
        s_fsr.fn.DestroyContext(&s_fsr.swapCtx, nullptr);
        s_fsr.swapCtx = nullptr;
    }
    s_fsr.swapchain = VK_NULL_HANDLE;
    s_fsr.device = VK_NULL_HANDLE;
    s_fsr.physicalDevice = VK_NULL_HANDLE;
}

VkResult ps2xFsrVkGetImages(VkDevice device, VkSwapchainKHR swapchain, uint32_t *count, VkImage *images)
{
    return s_fsr.rep.pOutGetSwapchainImagesKHR(device, swapchain, count, images);
}

VkResult ps2xFsrVkAcquire(VkDevice device, VkSwapchainKHR swapchain, uint64_t timeout, VkSemaphore semaphore,
                          VkFence fence, uint32_t *imageIndex)
{
    FsrStep step("acquire");
    const auto start = std::chrono::steady_clock::now();
    const VkResult res = s_fsr.rep.pOutAcquireNextImageKHR(device, swapchain, timeout, semaphore, fence, imageIndex);
    const double ms = fsrMsSince(start);
    ++s_diag.acquires;
    s_diag.acquireSum += ms;
    s_diag.acquireMax = std::max(s_diag.acquireMax, ms);
    if (res != VK_SUCCESS)
    {
        ++s_diag.acquireNotOk;
        s_diag.lastAcquireError = static_cast<int>(res);
    }
    return res;
}

// Every present goes through here: without a world frame generation is configured off.
VkResult ps2xFsrVkPresent(VkQueue queue, const VkPresentInfoKHR *info)
{
    if (!s_fsr.configured && s_fsr.fgCtx)
        fsrConfigure(false, FfxApiResource{}, false);
    s_fsr.configured = false;
    if (!s_fsr.sawWorld)
        s_fsr.streak = 0;
    s_fsr.sawWorld = false;
    fsrStats();
    FsrStep step("present");
    const auto start = std::chrono::steady_clock::now();
    const VkResult res = s_fsr.rep.pOutQueuePresentKHR(queue, info);
    const double ms = fsrMsSince(start);
    ++s_diag.presents;
    s_diag.presentSum += ms;
    s_diag.presentMax = std::max(s_diag.presentMax, ms);
    if (res != VK_SUCCESS)
    {
        ++s_diag.presentNotOk;
        s_diag.lastPresentError = static_cast<int>(res);
    }
    s_lastPresentMs.store(fsrNowMs());
    return res;
}

void ps2xFsrVkSetPacing(bool ok, float refreshHz)
{
    if (!ok)
    {
        ps2xSafeLog("[fsr] generation off: vsync on a %.0f Hz display (needs >= 100 Hz, or vsync off/mailbox)\n", refreshHz);
        ps2xFramegenSetStatus("swapchain on, generation off: display too slow for vsync");
    }
    else if (!s_fsr.pacingOk)
    {
        ps2xFramegenSetStatus("FSR frame generation on");
    }
    s_fsr.pacingOk = ok;
}

void ps2xFsrVkCount(RdFsrEvent event)
{
    if (event >= 0 && event < kRdFsrEventCount)
        ++s_diag.events[event];
}

void ps2xFsrVkMark(const char *step)
{
    fsrEnter(step);
}

bool ps2xFsrVkWorldFrame(const RdFsrWorldFrame &f)
{
    static const bool s_noGen = fsrDiagOn() && fsrEnvOn("PS2X_FSR_NOGEN"); // swapchain only, to isolate a stall
    if (!ps2xFsrVkActive())
        return false;
    ++s_diag.world;
    if (s_fsr.configured)
    {
        ++s_diag.repeat;
        return false;
    }
    if (!s_fsr.pacingOk)
    {
        ++s_diag.pacing;
        return false;
    }
    if (!f.cmd || !f.colorImage || !f.inputs.valid || f.inputs.width == 0 || f.inputs.height == 0)
    {
        ++s_diag.events[kRdFsrSkipInputs];
        return false;
    }
    if (s_noGen || s_fsr.dispatchBroken)
    {
        ++s_diag.nogen;
        return false;
    }
    if (!s_fsr.sawWorld)
    {
        s_fsr.sawWorld = true;
        ++s_fsr.streak;
    }
    if (!s_fsr.enabled && s_fsr.streak < kWarmupFrames)
    {
        ++s_diag.warmup;
        return false;
    }
    if (!fsrEnsureFrameContext(f.inputs.width, f.inputs.height))
    {
        ++s_diag.context;
        return false;
    }

    const VkCommandBuffer cmd = static_cast<VkCommandBuffer>(f.cmd);

    // HUD-less colour: the same blit endFrame() uses, taken before the HUD is drawn.
    fsrBarrier(cmd, s_fsr.hudless, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT,
               VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
               VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkImageBlit blit{};
    blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    blit.srcOffsets[1] = {static_cast<int32_t>(f.colorWidth), static_cast<int32_t>(f.colorHeight), 1};
    blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    blit.dstOffsets[1] = {static_cast<int32_t>(s_fsr.extent.width), static_cast<int32_t>(s_fsr.extent.height), 1};
    const VkFilter filter = (f.colorWidth == s_fsr.extent.width && f.colorHeight == s_fsr.extent.height)
                                ? VK_FILTER_NEAREST
                                : VK_FILTER_LINEAR;
    vkCmdBlitImage(cmd, static_cast<VkImage>(f.colorImage), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   s_fsr.hudless, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, filter);
    fsrBarrier(cmd, s_fsr.hudless, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
               VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
               VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

    const auto now = std::chrono::steady_clock::now();
    float deltaMs = std::chrono::duration<float, std::milli>(now - s_fsr.lastWorld).count();
    if (s_fsr.lastWorld == std::chrono::steady_clock::time_point{} || !(deltaMs > 1.0f) || deltaMs > 100.0f)
        deltaMs = 1000.0f / 60.0f;
    s_fsr.lastWorld = now;

    if (f.reset)
        s_fsr.reset = true;

    const FfxApiResource hudless = ffxApiGetResourceVK(
        s_fsr.hudless, ffxApiGetImageResourceDescriptionVK(s_fsr.hudless, s_fsr.hudlessInfo, 0),
        FFX_API_RESOURCE_STATE_COMPUTE_READ);
    if (!fsrConfigure(true, hudless, false))
    {
        ++s_diag.configFail;
        return false;
    }

    ffxDispatchDescFrameGenerationPrepareCameraInfo camera{};
    camera.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE_CAMERAINFO;
    for (int i = 0; i < 3; ++i)
    {
        camera.cameraPosition[i] = f.cameraPosition[i];
        camera.cameraUp[i] = f.cameraUp[i];
        camera.cameraRight[i] = f.cameraRight[i];
        camera.cameraForward[i] = f.cameraForward[i];
    }

    ffxDispatchDescFrameGenerationPrepare prepare{};
    prepare.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE;
    prepare.header.pNext = &camera.header;
    prepare.frameID = s_fsr.frameId;
    prepare.commandList = f.cmd;
    prepare.renderSize = {f.inputs.width, f.inputs.height};
    prepare.jitterOffset = {0.0f, 0.0f};
    prepare.motionVectorScale = {1.0f, 1.0f}; // already previous - current in render pixels, y down
    prepare.frameTimeDelta = deltaMs;
    prepare.cameraNear = f.cameraNear;
    prepare.cameraFar = f.cameraFar;
    prepare.cameraFovAngleVertical = f.cameraFovY;
    prepare.viewSpaceToMetersFactor = 1.0f; // world unit unknown
    prepare.depth = fsrInput(f.inputs.depthImage, kDepthFormat, f.inputs.width, f.inputs.height);
    prepare.motionVectors = fsrInput(f.inputs.motionImage, kMotionFormat, f.inputs.width, f.inputs.height);
    FsrStep step("prepare");
    const ffxReturnCode_t rc = s_fsr.fn.Dispatch(&s_fsr.fgCtx, &prepare.header);
    if (rc != FFX_API_RETURN_OK)
    {
        ++s_diag.prepareFail;
        fsrLogError("prepare", rc);
        return false; // the present configures generation off
    }
    ++s_diag.prepared;
    s_fsr.configured = true;
    return true;
}

#else // no SDK: everything stays off

bool ps2xFsrVkLoad() { return false; }
const char *ps2xFsrVkUnavailableReason() { return "built without the FidelityFX SDK"; }
bool ps2xFsrVkActive() { return false; }
VkResult ps2xFsrVkCreateSwapchain(VkPhysicalDevice, VkDevice, const RdFsrQueues &, const VkSwapchainCreateInfoKHR *,
                                  VkSwapchainKHR *)
{
    return VK_ERROR_INITIALIZATION_FAILED;
}
void ps2xFsrVkWaitPresents() {}
void ps2xFsrVkReleaseFrameContext() {}
void ps2xFsrVkDestroySwapchain(VkSwapchainKHR) {}
void ps2xFsrVkShutdown() {}
VkResult ps2xFsrVkGetImages(VkDevice, VkSwapchainKHR, uint32_t *, VkImage *) { return VK_ERROR_INITIALIZATION_FAILED; }
VkResult ps2xFsrVkAcquire(VkDevice, VkSwapchainKHR, uint64_t, VkSemaphore, VkFence, uint32_t *)
{
    return VK_ERROR_INITIALIZATION_FAILED;
}
VkResult ps2xFsrVkPresent(VkQueue, const VkPresentInfoKHR *) { return VK_ERROR_INITIALIZATION_FAILED; }
void ps2xFsrVkSetPacing(bool, float) {}
bool ps2xFsrVkWorldFrame(const RdFsrWorldFrame &) { return false; }
void ps2xFsrVkCount(RdFsrEvent) {}
void ps2xFsrVkMark(const char *) {}

#endif

#endif // PS2X_HAS_SDL3
