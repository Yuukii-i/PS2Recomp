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
#include <SDL3/SDL_vulkan.h>
#include <vulkan/vulkan.h>

#include "../render/rd_enhance.h" // FEAT-FSR2
#include "../render/rd_lamps.h" // FEAT-LAMP
#include "../dev/free_cam.h" // FEAT-FREECAM

#if defined(PS2X_HAS_IMGUI) // DBG1
#include "imgui.h"
#include "backends/imgui_impl_sdl3.h"
#include "backends/imgui_impl_vulkan.h"
#endif // DBG1

#include <algorithm>
#include <atomic> // FIX-RDG4Q
#include <cctype> // FIX-R1
#include <chrono> // FIX-RDG4Q
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

bool ps2xSdlWanted();
bool ps2xSdlInit(const char *title, int w, int h);
bool ps2xSdlActive();
bool ps2xSdlShouldClose();
void ps2xSdlForcePoll(); // FIX-RDG4Q
void ps2xSdlUploadFrame(const uint8_t *rgba, uint32_t w, uint32_t h, uint32_t strideBytes);
void ps2xSdlSetPresentRegion(uint32_t w, uint32_t h); // FIX-R5
void ps2xSdlPresent();
const uint8_t *ps2xSdlLastFrameRgba(uint32_t &w, uint32_t &h, uint32_t &strideBytes); // FXC1
void ps2xSdlSetTitle(const char *t);
void ps2xSdlShutdown();
bool ps2xSdlReadPad(uint16_t *btnsActiveLow, uint8_t *sticks);
void ps2xSdlGetGamepads(std::vector<std::string> &outIds,
                        std::vector<std::string> &outNames,
                        std::vector<std::string> &outTypes,
                        std::vector<uint8_t> &outActive,
                        std::vector<uint8_t> &outHasInput);
void ps2xSdlRefreshActivePad();
extern std::string ps2xPadDevice();
bool ps2xSdlAudioStart(void (*fill)(void *buffer, unsigned frames));
void ps2xSdlAudioStop();
bool ps2xSdlImGuiInit(); // FIX-DBG1C
void ps2xSdlImGuiNewFrame();
void ps2xSdlImGuiEndFrame();
void ps2xSdlImGuiShutdown();
bool ps2xSdlImGuiWantsKeyboard();
bool ps2xSdlImGuiWantsMouse(); // FEAT-FREECAM
bool ps2xSdlKeyPressedEdge(int sdlScancode);
#if defined(PS2X_HAS_IMGUI) // DBG1
bool ps2xSdlImGuiRecord(VkCommandBuffer cb, VkImage swapImage, VkImageView swapView, uint32_t w, uint32_t h);
#endif // DBG1

bool ps2xSdlGetFullscreen(); // FIX-P2
void ps2xSdlSetFullscreen(bool on); // FIX-P2
int  ps2xSdlGetPresentMode(); // FIX-P2
void ps2xSdlSetPresentMode(int mode); // FIX-P2
bool ps2xSdlPresentModeSupported(int mode); // FIX-P2
void ps2xSdlGetWindowPixelSize(int *w, int *h); // FIX-P2
extern void ps2xDumpEeRam(); // PROBE-DR1
extern void ps2xDevToggleMcChoice(); // FIX-DK
extern void ps2xKbmSetCaptured(bool captured); // FEAT-KBM1
extern bool ps2xKbmCaptured(); // FEAT-KBM1
extern void ps2xKbmAddMouse(float dx, float dy); // FEAT-KBM1
extern void ps2xKbmLeftClick(); // FEAT-KBM1
extern void ps2xKbmSetRight(bool down); // FEAT-KBM1
extern void ps2xPadMarker();         // FIX-DK
extern void ps2xSafeLog(const char *fmt, ...);
// FEAT-FSR2: rd_fsr_vk.cpp
bool ps2xFsrVkLoad();
const char *ps2xFsrVkUnavailableReason();
VkResult ps2xFsrVkCreateSwapchain(VkPhysicalDevice, VkDevice, const RdFsrQueues &, const VkSwapchainCreateInfoKHR *, VkSwapchainKHR *);
void ps2xFsrVkDestroySwapchain(VkSwapchainKHR);
void ps2xFsrVkShutdown();
VkResult ps2xFsrVkGetImages(VkDevice, VkSwapchainKHR, uint32_t *, VkImage *);
VkResult ps2xFsrVkAcquire(VkDevice, VkSwapchainKHR, uint64_t, VkSemaphore, VkFence, uint32_t *);
VkResult ps2xFsrVkPresent(VkQueue, const VkPresentInfoKHR *);
void ps2xFsrVkSetPacing(bool ok, float refreshHz);
std::atomic<bool> g_ps2xF1Pressed{false}; // FIX-WS3
static std::atomic<bool> s_imguiPanelOpen{false}; // FIX-INP2
extern int g_ps2xWsMode; // FIX-WS2
extern bool g_an1;           // PROBE-AN1b
extern void ps2xAn1Poll(bool f9, bool f10); // PROBE-AN1b
extern void ps2xAn1DumpAll();               // PROBE-AN1b
extern bool ps2xCadenceActive();            // PROBE-T85
extern std::atomic<bool> g_rd2dDumpReq; // PROBE-UI7
extern void ps2xCadenceMark();            // PROBE-T85
extern double ps2xGetPacerHz();             // PROBE-T85
extern void ps2xRdOrderToggle();            // FIX-T88

namespace
{
    constexpr uint32_t kMaxFramesInFlight = 2;

    using AudioFillFn = void (*)(void *buffer, unsigned frames);

    struct SdlPlatformState
    {
        bool active = false;
        bool shouldClose = false;
        bool framebufferResized = false;
        std::atomic<int32_t> presentDstX{0}, presentDstY{0}, presentDstW{0}, presentDstH{0}; // FEAT-PICK
        std::atomic<uint32_t> presentSwapW{0}, presentSwapH{0}; // FEAT-PICK
        std::atomic<bool> rdPresenting{false}; // FIX-PICKMAP

        SDL_Window *window = nullptr;
        std::atomic<bool> keys[SDL_SCANCODE_COUNT]{}; // FIX-RDG4Q: read from game thread without tearing
        bool prevKeys[SDL_SCANCODE_COUNT]{}; // DBG1

        SDL_AudioStream *audioStream = nullptr;
        AudioFillFn audioFill = nullptr;

        VkInstance instance = VK_NULL_HANDLE;
        VkDebugUtilsMessengerEXT debugMessenger = VK_NULL_HANDLE; // PROBE-RDG3B
        uint32_t vkValMsgCount = 0; // PROBE-RDG3B
        VkSurfaceKHR surface = VK_NULL_HANDLE;
        VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
        uint32_t queueFamily = UINT32_MAX;
        VkDevice device = VK_NULL_HANDLE;
        VkQueue queue = VK_NULL_HANDLE;

        VkSwapchainKHR swapchain = VK_NULL_HANDLE;
        VkFormat swapchainFormat = VK_FORMAT_B8G8R8A8_UNORM;
        VkExtent2D swapchainExtent{0, 0};
        std::vector<VkImage> swapchainImages;
        std::vector<VkImageView> swapchainImageViews;
        std::vector<VkSemaphore> renderFinishedSemaphores;

        VkCommandPool commandPool = VK_NULL_HANDLE;
        std::vector<VkCommandBuffer> commandBuffers;
        std::vector<VkSemaphore> imageAvailableSemaphores;
        std::vector<VkFence> inFlightFences;
        uint32_t frameInFlight = 0;

        VkBuffer stagingBuffer = VK_NULL_HANDLE;
        VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
        VkDeviceSize stagingSize = 0;
        void *stagingMapped = nullptr;

        VkImage srcImage = VK_NULL_HANDLE;
        VkDeviceMemory srcImageMemory = VK_NULL_HANDLE;
        uint32_t srcW = 0;
        uint32_t srcH = 0;

        uint32_t frameW = 0;
        uint32_t frameH = 0;
        uint32_t validW = 0; // FIX-R5
        uint32_t validH = 0; // FIX-R5
        bool hasFrame = false;
        std::vector<uint8_t> cpuFrame;

        std::string shotDir;
        uint32_t shotEvery = 60;
        uint32_t presentCount = 0;
        uint32_t shotIndex = 0;

        bool fsrDevice = false;    // FEAT-FSR2: device has the queues and features
        bool fsrSwapchain = false; // FEAT-FSR2: swapchain belongs to the frame generation context
        bool fsrLogged = false;    // FEAT-FSR2
        RdFsrQueues fsrQueues;     // FEAT-FSR2
        bool samplerAnisotropy = false; // FEAT-WATER4c

        uint32_t rdImageIndex = 0; // RDG2
        bool rdSuboptimal = false; // RDG2
        bool rdFrameOpen = false; // RDG2
        double rdLastBeginWaitMs = 0.0; // PROBE-RDG4P

#if defined(PS2X_HAS_IMGUI) // DBG1
        bool imguiInitialized = false;
        bool imguiDrawPending = false;
        VkDescriptorPool imguiPool = VK_NULL_HANDLE;
#endif // DBG1

        void reset()
        {
            active = false;
            shouldClose = false;
            framebufferResized = false;

            window = nullptr;
            for (auto &k : keys)
            {
                k.store(false, std::memory_order_relaxed);
            }
            std::memset(prevKeys, 0, sizeof(prevKeys)); // DBG1

            audioStream = nullptr;
            audioFill = nullptr;

            instance = VK_NULL_HANDLE;
            debugMessenger = VK_NULL_HANDLE;
            vkValMsgCount = 0;
            surface = VK_NULL_HANDLE;
            physicalDevice = VK_NULL_HANDLE;
            queueFamily = UINT32_MAX;
            device = VK_NULL_HANDLE;
            queue = VK_NULL_HANDLE;

            swapchain = VK_NULL_HANDLE;
            swapchainFormat = VK_FORMAT_B8G8R8A8_UNORM;
            swapchainExtent = {0, 0};
            swapchainImages.clear();
            swapchainImageViews.clear();
            renderFinishedSemaphores.clear();

            commandPool = VK_NULL_HANDLE;
            commandBuffers.clear();
            imageAvailableSemaphores.clear();
            inFlightFences.clear();
            frameInFlight = 0;

            stagingBuffer = VK_NULL_HANDLE;
            stagingMemory = VK_NULL_HANDLE;
            stagingSize = 0;
            stagingMapped = nullptr;

            srcImage = VK_NULL_HANDLE;
            srcImageMemory = VK_NULL_HANDLE;
            srcW = 0;
            srcH = 0;

            frameW = 0;
            frameH = 0;
            hasFrame = false;
            cpuFrame.clear();

            shotDir.clear();
            shotEvery = 60;
            presentCount = 0;
            shotIndex = 0;

            fsrDevice = false; // FEAT-FSR2
            fsrSwapchain = false;
            fsrLogged = false;
            fsrQueues = RdFsrQueues{};

            rdImageIndex = 0;
            rdSuboptimal = false;
            rdFrameOpen = false;
            rdLastBeginWaitMs = 0.0;
#if defined(PS2X_HAS_IMGUI) // DBG1
            imguiInitialized = false;
            imguiDrawPending = false;
            imguiPool = VK_NULL_HANDLE;
#endif // DBG1
        }
    };

    SdlPlatformState g_sdl;

    // PROBE-T91: late-present segment timing (always on when PS2X_PACE_LOG=1)
    bool sdlPaceLogEnabled()
    {
        static const bool s_on = []() {
            const char *e = std::getenv("PS2X_PACE_LOG");
            return e && e[0] == '1';
        }();
        return s_on;
    }
    int64_t sdlLateQpcNow()
    {
#ifdef _WIN32
        LARGE_INTEGER t{};
        QueryPerformanceCounter(&t);
        return static_cast<int64_t>(t.QuadPart);
#else
        return std::chrono::duration_cast<std::chrono::nanoseconds>(
                   std::chrono::steady_clock::now().time_since_epoch())
            .count();
#endif
    }
    struct SdlLateTicksState
    {
        int64_t sdlPoll = 0;
        int64_t fenceWait = 0;
        int64_t swpAcq = 0;
        int64_t cmdSub = 0;
        int64_t presCall = 0;
    };
    SdlLateTicksState s_sdlLateTicks;
    struct SdlLateScope
    {
        int64_t *dst;
        int64_t t0;
        explicit SdlLateScope(int64_t &target, bool on) : dst(on ? &target : nullptr), t0(on ? sdlLateQpcNow() : 0) {}
        ~SdlLateScope()
        {
            if (dst)
                *dst += (sdlLateQpcNow() - t0);
        }
        SdlLateScope(const SdlLateScope &) = delete;
        SdlLateScope &operator=(const SdlLateScope &) = delete;
    };

    // PROBE-RDG4P
    bool rdvkLogEnabled()
    {
        static const bool enabled = []()
        {
            const char *env = std::getenv("PS2X_RDVK_LOG");
            return env && env[0] == '1';
        }();
        return enabled;
    }

    struct ScopedBeginWaitQpc
    {
        bool active = false;
#ifdef _WIN32
        LARGE_INTEGER start{};
#endif
        ScopedBeginWaitQpc() : active(rdvkLogEnabled())
        {
#ifdef _WIN32
            if (active)
                QueryPerformanceCounter(&start);
#endif
        }
        ~ScopedBeginWaitQpc()
        {
#ifdef _WIN32
            if (!active)
                return;
            LARGE_INTEGER end{};
            QueryPerformanceCounter(&end);
            static const double invFreqMs = []()
            {
                LARGE_INTEGER freq{};
                QueryPerformanceFrequency(&freq);
                return freq.QuadPart > 0 ? (1000.0 / static_cast<double>(freq.QuadPart)) : 0.0;
            }();
            g_sdl.rdLastBeginWaitMs = static_cast<double>(end.QuadPart - start.QuadPart) * invFreqMs;
#endif
        }
    };

    uint32_t FindMemoryType(uint32_t typeFilter, VkMemoryPropertyFlags properties)
    {
        VkPhysicalDeviceMemoryProperties memProps{};
        vkGetPhysicalDeviceMemoryProperties(g_sdl.physicalDevice, &memProps);
        for (uint32_t i = 0; i < memProps.memoryTypeCount; ++i)
        {
            if ((typeFilter & (1u << i)) &&
                (memProps.memoryTypes[i].propertyFlags & properties) == properties)
            {
                return i;
            }
        }
        return UINT32_MAX;
    }

    void DestroyStagingBuffer()
    {
        if (g_sdl.stagingMapped && g_sdl.stagingMemory != VK_NULL_HANDLE)
        {
            vkUnmapMemory(g_sdl.device, g_sdl.stagingMemory);
            g_sdl.stagingMapped = nullptr;
        }
        if (g_sdl.stagingBuffer != VK_NULL_HANDLE)
        {
            vkDestroyBuffer(g_sdl.device, g_sdl.stagingBuffer, nullptr);
            g_sdl.stagingBuffer = VK_NULL_HANDLE;
        }
        if (g_sdl.stagingMemory != VK_NULL_HANDLE)
        {
            vkFreeMemory(g_sdl.device, g_sdl.stagingMemory, nullptr);
            g_sdl.stagingMemory = VK_NULL_HANDLE;
        }
        g_sdl.stagingSize = 0;
    }

    bool EnsureStagingBuffer(VkDeviceSize needed)
    {
        if (needed <= g_sdl.stagingSize && g_sdl.stagingBuffer != VK_NULL_HANDLE)
        {
            return true;
        }
        ps2xFsrVkWaitPresents(); // FEAT-FSR2
        vkDeviceWaitIdle(g_sdl.device);
        DestroyStagingBuffer();

        VkBufferCreateInfo bci{};
        bci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        bci.size = needed;
        bci.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        if (vkCreateBuffer(g_sdl.device, &bci, nullptr, &g_sdl.stagingBuffer) != VK_SUCCESS)
        {
            return false;
        }

        VkMemoryRequirements req{};
        vkGetBufferMemoryRequirements(g_sdl.device, g_sdl.stagingBuffer, &req);
        uint32_t memType = FindMemoryType(
            req.memoryTypeBits,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        if (memType == UINT32_MAX)
        {
            DestroyStagingBuffer();
            return false;
        }

        VkMemoryAllocateInfo mai{};
        mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        mai.allocationSize = req.size;
        mai.memoryTypeIndex = memType;
        if (vkAllocateMemory(g_sdl.device, &mai, nullptr, &g_sdl.stagingMemory) != VK_SUCCESS)
        {
            DestroyStagingBuffer();
            return false;
        }
        if (vkBindBufferMemory(g_sdl.device, g_sdl.stagingBuffer, g_sdl.stagingMemory, 0) != VK_SUCCESS)
        {
            DestroyStagingBuffer();
            return false;
        }
        if (vkMapMemory(g_sdl.device, g_sdl.stagingMemory, 0, needed, 0, &g_sdl.stagingMapped) != VK_SUCCESS)
        {
            DestroyStagingBuffer();
            return false;
        }
        g_sdl.stagingSize = needed;
        return true;
    }

    void DestroySrcImage()
    {
        if (g_sdl.srcImage != VK_NULL_HANDLE)
        {
            vkDestroyImage(g_sdl.device, g_sdl.srcImage, nullptr);
            g_sdl.srcImage = VK_NULL_HANDLE;
        }
        if (g_sdl.srcImageMemory != VK_NULL_HANDLE)
        {
            vkFreeMemory(g_sdl.device, g_sdl.srcImageMemory, nullptr);
            g_sdl.srcImageMemory = VK_NULL_HANDLE;
        }
        g_sdl.srcW = 0;
        g_sdl.srcH = 0;
    }

    bool EnsureSrcImage(uint32_t w, uint32_t h)
    {
        if (g_sdl.srcImage != VK_NULL_HANDLE && g_sdl.srcW == w && g_sdl.srcH == h)
        {
            return true;
        }
        ps2xFsrVkWaitPresents(); // FEAT-FSR2
        vkDeviceWaitIdle(g_sdl.device);
        DestroySrcImage();

        VkImageCreateInfo ici{};
        ici.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        ici.imageType = VK_IMAGE_TYPE_2D;
        ici.format = VK_FORMAT_R8G8B8A8_UNORM;
        ici.extent = {w, h, 1};
        ici.mipLevels = 1;
        ici.arrayLayers = 1;
        ici.samples = VK_SAMPLE_COUNT_1_BIT;
        ici.tiling = VK_IMAGE_TILING_OPTIMAL;
        ici.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        ici.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        if (vkCreateImage(g_sdl.device, &ici, nullptr, &g_sdl.srcImage) != VK_SUCCESS)
        {
            return false;
        }

        VkMemoryRequirements req{};
        vkGetImageMemoryRequirements(g_sdl.device, g_sdl.srcImage, &req);
        uint32_t memType = FindMemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (memType == UINT32_MAX)
        {
            DestroySrcImage();
            return false;
        }

        VkMemoryAllocateInfo mai{};
        mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        mai.allocationSize = req.size;
        mai.memoryTypeIndex = memType;
        if (vkAllocateMemory(g_sdl.device, &mai, nullptr, &g_sdl.srcImageMemory) != VK_SUCCESS)
        {
            DestroySrcImage();
            return false;
        }
        if (vkBindImageMemory(g_sdl.device, g_sdl.srcImage, g_sdl.srcImageMemory, 0) != VK_SUCCESS)
        {
            DestroySrcImage();
            return false;
        }
        g_sdl.srcW = w;
        g_sdl.srcH = h;
        return true;
    }

    void DestroySwapchain()
    {
        if (g_sdl.fsrSwapchain) // FEAT-FSR2: stop generation and drain its presents first
        {
            ps2xFsrVkReleaseFrameContext();
            ps2xFsrVkWaitPresents();
        }

        for (VkSemaphore sem : g_sdl.renderFinishedSemaphores)
        {
            if (sem != VK_NULL_HANDLE)
                vkDestroySemaphore(g_sdl.device, sem, nullptr);
        }
        g_sdl.renderFinishedSemaphores.clear();

        for (VkImageView view : g_sdl.swapchainImageViews)
        {
            if (view != VK_NULL_HANDLE)
                vkDestroyImageView(g_sdl.device, view, nullptr);
        }
        g_sdl.swapchainImageViews.clear();
        g_sdl.swapchainImages.clear();

        if (g_sdl.swapchain != VK_NULL_HANDLE)
        {
            if (g_sdl.fsrSwapchain) // FEAT-FSR2
                ps2xFsrVkDestroySwapchain(g_sdl.swapchain);
            else
                vkDestroySwapchainKHR(g_sdl.device, g_sdl.swapchain, nullptr);
            g_sdl.swapchain = VK_NULL_HANDLE;
        }
        g_sdl.fsrSwapchain = false; // FEAT-FSR2
    }

    // FIX-P2: present mode state and helpers
    static int s_requestedPresentMode = -1;
    static int s_actualPresentMode = 0;

    static int parsePresentModeEnv()
    {
        const char *pmEnv = std::getenv("PS2X_VK_PRESENT");
        if (pmEnv && pmEnv[0])
        {
            std::string s = pmEnv;
            for (char &c : s)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (s == "mailbox") return 1;
            if (s == "immediate" || s == "off") return 2;
            if (s == "fifo_relaxed" || s == "relaxed") return 3;
        }
        return 0; // FIFO
    }

    static VkPresentModeKHR modeToVkPresentMode(int mode)
    {
        switch (mode)
        {
            case 1: return VK_PRESENT_MODE_MAILBOX_KHR;
            case 2: return VK_PRESENT_MODE_IMMEDIATE_KHR;
            case 3: return VK_PRESENT_MODE_FIFO_RELAXED_KHR;
            case 0:
            default: return VK_PRESENT_MODE_FIFO_KHR;
        }
    }

    static const char *presentModeName(int mode)
    {
        switch (mode)
        {
            case 1: return "MAILBOX";
            case 2: return "IMMEDIATE";
            case 3: return "FIFO_RELAXED";
            case 0:
            default: return "FIFO";
        }
    }

    bool CreateSwapchain(std::string &err)
    {
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(g_sdl.window, &w, &h);
        if (w <= 0 || h <= 0)
        {
            g_sdl.swapchainExtent = {0, 0};
            return true;
        }

        VkSurfaceCapabilitiesKHR caps{};
        if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(g_sdl.physicalDevice, g_sdl.surface, &caps) != VK_SUCCESS)
        {
            err = "vkGetPhysicalDeviceSurfaceCapabilitiesKHR failed";
            return false;
        }

        uint32_t fmtCount = 0;
        vkGetPhysicalDeviceSurfaceFormatsKHR(g_sdl.physicalDevice, g_sdl.surface, &fmtCount, nullptr);
        std::vector<VkSurfaceFormatKHR> formats(fmtCount);
        if (fmtCount > 0)
        {
            vkGetPhysicalDeviceSurfaceFormatsKHR(g_sdl.physicalDevice, g_sdl.surface, &fmtCount, formats.data());
        }
        if (formats.empty())
        {
            err = "no surface formats available";
            return false;
        }

        VkSurfaceFormatKHR chosenFormat = formats[0];
        for (const auto &f : formats)
        {
            if (f.format == VK_FORMAT_B8G8R8A8_UNORM && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
            {
                chosenFormat = f;
                break;
            }
            if (f.format == VK_FORMAT_B8G8R8A8_SRGB && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
            {
                chosenFormat = f;
            }
        }

        VkExtent2D extent{};
        if (caps.currentExtent.width != UINT32_MAX)
        {
            extent = caps.currentExtent;
        }
        else
        {
            extent.width = std::clamp(static_cast<uint32_t>(w), caps.minImageExtent.width, caps.maxImageExtent.width);
            extent.height = std::clamp(static_cast<uint32_t>(h), caps.minImageExtent.height, caps.maxImageExtent.height);
        }

        uint32_t imageCount = std::max(3u, caps.minImageCount);
        if (caps.maxImageCount > 0 && imageCount > caps.maxImageCount)
        {
            imageCount = caps.maxImageCount;
        }

        // FIX-P2: present mode selection from requested mode / env PS2X_VK_PRESENT
        if (s_requestedPresentMode < 0)
        {
            s_requestedPresentMode = parsePresentModeEnv();
        }
        const int reqMode = s_requestedPresentMode;
        VkPresentModeKHR desiredMode = modeToVkPresentMode(reqMode);
        const char *desiredName = presentModeName(reqMode);

        uint32_t modeCount = 0;
        vkGetPhysicalDeviceSurfacePresentModesKHR(g_sdl.physicalDevice, g_sdl.surface, &modeCount, nullptr);
        std::vector<VkPresentModeKHR> modes(modeCount);
        if (modeCount > 0)
        {
            vkGetPhysicalDeviceSurfacePresentModesKHR(g_sdl.physicalDevice, g_sdl.surface, &modeCount, modes.data());
        }

        bool supported = false;
        for (VkPresentModeKHR m : modes)
        {
            if (m == desiredMode)
            {
                supported = true;
                break;
            }
        }

        VkPresentModeKHR chosenMode = VK_PRESENT_MODE_FIFO_KHR;
        const char *chosenName = "FIFO";
        static bool s_loggedPresentMode = false;
        static int s_lastLoggedMode = -1;
        if (supported)
        {
            chosenMode = desiredMode;
            chosenName = desiredName;
            s_actualPresentMode = reqMode; // FIX-P2
        }
        else
        {
            if (!s_loggedPresentMode && reqMode != 0)
            {
                std::printf("[sdl] present mode %s unavailable, using FIFO\n", desiredName);
            }
            chosenMode = VK_PRESENT_MODE_FIFO_KHR;
            chosenName = "FIFO";
            s_actualPresentMode = 0; // FIX-P2
        }

        VkSwapchainCreateInfoKHR sci{};
        sci.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
        sci.surface = g_sdl.surface;
        sci.minImageCount = imageCount;
        sci.imageFormat = chosenFormat.format;
        sci.imageColorSpace = chosenFormat.colorSpace;
        sci.imageExtent = extent;
        sci.imageArrayLayers = 1;
        sci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        sci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
        sci.preTransform = caps.currentTransform;
        sci.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        sci.presentMode = chosenMode; // FIX-R1
        sci.clipped = VK_TRUE;
        sci.oldSwapchain = VK_NULL_HANDLE;

        if (g_sdl.fsrDevice) // FEAT-FSR2
        {
            if (ps2xFsrVkCreateSwapchain(g_sdl.physicalDevice, g_sdl.device, g_sdl.fsrQueues, &sci, &g_sdl.swapchain) == VK_SUCCESS)
            {
                g_sdl.fsrSwapchain = true;
                float hz = 0.0f;
                if (const SDL_DisplayMode *dm = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(g_sdl.window)))
                    hz = dm->refresh_rate;
                const bool vsynced = chosenMode == VK_PRESENT_MODE_FIFO_KHR || chosenMode == VK_PRESENT_MODE_FIFO_RELAXED_KHR;
                if (!g_sdl.fsrLogged)
                {
                    g_sdl.fsrLogged = true;
                    const RdFsrQueues &q = g_sdl.fsrQueues;
                    ps2xSafeLog("[fsr] enabled queues=game:%u compute:%u present:%u acquire:%u (families) display=%.0fHz\n",
                                q.family[0], q.family[1], q.family[2], q.family[3], hz);
                    ps2xFramegenSetStatus("FSR frame generation on");
                    ps2xEnhanceSetFgInputs(true);
                }
                ps2xFsrVkSetPacing(!vsynced || hz <= 0.0f || hz >= 100.0f, hz);
            }
            else
            {
                ps2xFsrVkShutdown();
                g_sdl.fsrDevice = false;
                ps2xSafeLog("[fsr] off: frame generation swapchain could not be created\n");
                ps2xFramegenSetStatus("off: swapchain creation failed");
            }
        }
        if (!g_sdl.fsrSwapchain && vkCreateSwapchainKHR(g_sdl.device, &sci, nullptr, &g_sdl.swapchain) != VK_SUCCESS)
        {
            err = "vkCreateSwapchainKHR failed";
            return false;
        }

        g_sdl.swapchainFormat = chosenFormat.format;
        g_sdl.swapchainExtent = extent;

        uint32_t actualCount = 0;
        const auto getImages = [](uint32_t *count, VkImage *images) // FEAT-FSR2
        {
            if (g_sdl.fsrSwapchain)
                ps2xFsrVkGetImages(g_sdl.device, g_sdl.swapchain, count, images);
            else
                vkGetSwapchainImagesKHR(g_sdl.device, g_sdl.swapchain, count, images);
        };
        getImages(&actualCount, nullptr);
        g_sdl.swapchainImages.resize(actualCount);
        getImages(&actualCount, g_sdl.swapchainImages.data());

        // FIX-R1 / FIX-P2: log chosen present mode once (or when mode changes)
        if (!s_loggedPresentMode || s_lastLoggedMode != s_actualPresentMode)
        {
            s_loggedPresentMode = true;
            s_lastLoggedMode = s_actualPresentMode;
            std::printf("[sdl] present mode=%s imageCount=%u\n", chosenName, actualCount);
        }

        g_sdl.swapchainImageViews.resize(actualCount, VK_NULL_HANDLE);
        for (uint32_t i = 0; i < actualCount; ++i)
        {
            VkImageViewCreateInfo ivci{};
            ivci.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
            ivci.image = g_sdl.swapchainImages[i];
            ivci.viewType = VK_IMAGE_VIEW_TYPE_2D;
            ivci.format = g_sdl.swapchainFormat;
            ivci.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            ivci.subresourceRange.levelCount = 1;
            ivci.subresourceRange.layerCount = 1;
            if (vkCreateImageView(g_sdl.device, &ivci, nullptr, &g_sdl.swapchainImageViews[i]) != VK_SUCCESS)
            {
                err = "vkCreateImageView failed";
                return false;
            }
        }

        g_sdl.renderFinishedSemaphores.resize(actualCount, VK_NULL_HANDLE);
        VkSemaphoreCreateInfo semInfo{};
        semInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        for (uint32_t i = 0; i < actualCount; ++i)
        {
            if (vkCreateSemaphore(g_sdl.device, &semInfo, nullptr, &g_sdl.renderFinishedSemaphores[i]) != VK_SUCCESS)
            {
                err = "vkCreateSemaphore (renderFinished) failed";
                return false;
            }
        }

        std::printf("[sdl] swapchain %ux%u\n", g_sdl.swapchainExtent.width, g_sdl.swapchainExtent.height);
        return true;
    }

    bool RecreateSwapchain(std::string &err)
    {
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(g_sdl.window, &w, &h);
        if (w <= 0 || h <= 0)
        {
            g_sdl.swapchainExtent = {0, 0};
            return true;
        }
        ps2xFsrVkWaitPresents(); // FEAT-FSR2
        vkDeviceWaitIdle(g_sdl.device);
        DestroySwapchain();
        return CreateSwapchain(err);
    }

    struct OpenGamepad
    {
        SDL_JoystickID instanceId = 0;
        SDL_Gamepad *gamepad = nullptr;
        std::string deviceId;
        std::string name;
        std::string typeName;
        bool over50[SDL_GAMEPAD_AXIS_COUNT]{};
        bool hasInput = false;
    };

    std::mutex g_padMutex;
    std::vector<OpenGamepad> g_openGamepads;
    SDL_JoystickID g_activeGamepadId = 0;
    SDL_JoystickID g_lastUsedGamepadId = 0;
    bool g_padLogInit = false;
    SDL_JoystickID g_lastLoggedActiveId = 0;
    std::string g_lastLoggedActiveName;

    const char *GamepadTypeName(SDL_GamepadType type)
    {
        switch (type)
        {
        case SDL_GAMEPAD_TYPE_STANDARD:
            return "Standard";
        case SDL_GAMEPAD_TYPE_XBOX360:
            return "Xbox 360";
        case SDL_GAMEPAD_TYPE_XBOXONE:
            return "Xbox One";
        case SDL_GAMEPAD_TYPE_PS3:
            return "PS3";
        case SDL_GAMEPAD_TYPE_PS4:
            return "PS4";
        case SDL_GAMEPAD_TYPE_PS5:
            return "PS5";
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
            return "Switch Pro";
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
            return "Switch Joy-Con (L)";
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
            return "Switch Joy-Con (R)";
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
            return "Switch Joy-Con Pair";
        default:
            return "Unknown";
        }
    }

    std::string SanitizePadField(const char *s)
    {
        if (!s)
            return {};
        std::string out(s);
        for (char &c : out)
        {
            if (c == '|' || c == '\r' || c == '\n')
                c = '_';
        }
        return out;
    }

    std::string BuildGamepadDeviceId(SDL_JoystickID id, SDL_Gamepad *gp, const char *name)
    {
        const SDL_GUID guid = SDL_GetGamepadGUIDForID(id);
        char guidBuf[64]{};
        SDL_GUIDToString(guid, guidBuf, sizeof(guidBuf));
        const char *serial = SDL_GetGamepadSerial(gp);
        const char *path = SDL_GetGamepadPath(gp);
        const char *unique = (serial && serial[0]) ? serial : ((path && path[0]) ? path : "");
        return std::string(guidBuf) + "|" + SanitizePadField(name) + "|" + SanitizePadField(unique);
    }

    bool IsGamepadAxisOver50(SDL_GamepadAxis axis, Sint16 raw)
    {
        switch (axis)
        {
        case SDL_GAMEPAD_AXIS_LEFT_TRIGGER:
        case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER:
            return raw > 16383;
        case SDL_GAMEPAD_AXIS_LEFTX:
        case SDL_GAMEPAD_AXIS_LEFTY:
        case SDL_GAMEPAD_AXIS_RIGHTX:
        case SDL_GAMEPAD_AXIS_RIGHTY:
            return std::abs(static_cast<int>(raw)) > 16384;
        default:
            return false;
        }
    }

    bool IsGamepadAxisBelow40(SDL_GamepadAxis axis, Sint16 raw)
    {
        switch (axis)
        {
        case SDL_GAMEPAD_AXIS_LEFT_TRIGGER:
        case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER:
            return raw < 13107;
        case SDL_GAMEPAD_AXIS_LEFTX:
        case SDL_GAMEPAD_AXIS_LEFTY:
        case SDL_GAMEPAD_AXIS_RIGHTX:
        case SDL_GAMEPAD_AXIS_RIGHTY:
            return std::abs(static_cast<int>(raw)) < 13107;
        default:
            return true;
        }
    }

    void RefreshGamepadInputStateLocked(OpenGamepad &pad)
    {
        bool active = false;
        for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; ++b)
        {
            if (SDL_GetGamepadButton(pad.gamepad, static_cast<SDL_GamepadButton>(b)))
            {
                active = true;
                break;
            }
        }
        if (!active)
        {
            const Sint16 lx = SDL_GetGamepadAxis(pad.gamepad, SDL_GAMEPAD_AXIS_LEFTX);
            const Sint16 ly = SDL_GetGamepadAxis(pad.gamepad, SDL_GAMEPAD_AXIS_LEFTY);
            const Sint16 rx = SDL_GetGamepadAxis(pad.gamepad, SDL_GAMEPAD_AXIS_RIGHTX);
            const Sint16 ry = SDL_GetGamepadAxis(pad.gamepad, SDL_GAMEPAD_AXIS_RIGHTY);
            const Sint16 lt = SDL_GetGamepadAxis(pad.gamepad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER);
            const Sint16 rt = SDL_GetGamepadAxis(pad.gamepad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
            if (std::abs(static_cast<int>(lx)) > 4915 ||
                std::abs(static_cast<int>(ly)) > 4915 ||
                std::abs(static_cast<int>(rx)) > 4915 ||
                std::abs(static_cast<int>(ry)) > 4915 ||
                lt > 4915 ||
                rt > 4915)
            {
                active = true;
            }
        }
        pad.hasInput = active;
    }

    void UpdateActivePadLocked()
    {
        const std::string choice = ps2xPadDevice();
        SDL_JoystickID nextActiveId = 0;
        std::string nextActiveName = "none";

        if (choice != "none")
        {
            if (!choice.empty() && choice != "auto")
            {
                for (const OpenGamepad &pad : g_openGamepads)
                {
                    if (pad.deviceId == choice)
                    {
                        nextActiveId = pad.instanceId;
                        nextActiveName = pad.name;
                        break;
                    }
                }
            }
            if (nextActiveId == 0)
            {
                if (g_lastUsedGamepadId != 0)
                {
                    bool foundLast = false;
                    for (const OpenGamepad &pad : g_openGamepads)
                    {
                        if (pad.instanceId == g_lastUsedGamepadId)
                        {
                            nextActiveId = pad.instanceId;
                            nextActiveName = pad.name;
                            foundLast = true;
                            break;
                        }
                    }
                    if (!foundLast)
                        g_lastUsedGamepadId = 0;
                }
                if (nextActiveId == 0 && !g_openGamepads.empty())
                {
                    nextActiveId = g_openGamepads[0].instanceId;
                    nextActiveName = g_openGamepads[0].name;
                }
            }
        }

        g_activeGamepadId = nextActiveId;
        if (!g_padLogInit || nextActiveId != g_lastLoggedActiveId || nextActiveName != g_lastLoggedActiveName)
        {
            g_padLogInit = true;
            g_lastLoggedActiveId = nextActiveId;
            g_lastLoggedActiveName = nextActiveName;
            ps2xSafeLog("[pad] active=%s choice=%s\n",
                        nextActiveName.c_str(),
                        choice.empty() ? "auto" : choice.c_str());
        }
    }

    void OpenGamepadByIdLocked(SDL_JoystickID id)
    {
        for (const OpenGamepad &existing : g_openGamepads)
        {
            if (existing.instanceId == id)
                return;
        }
        SDL_Gamepad *gp = SDL_OpenGamepad(id);
        if (!gp)
            return;

        OpenGamepad pad;
        pad.instanceId = id;
        pad.gamepad = gp;
        const char *rawName = SDL_GetGamepadName(gp);
        pad.name = (rawName && rawName[0]) ? rawName : "Unknown Gamepad";
        pad.typeName = GamepadTypeName(SDL_GetGamepadType(gp));
        pad.deviceId = BuildGamepadDeviceId(id, gp, pad.name.c_str());
        for (int a = 0; a < SDL_GAMEPAD_AXIS_COUNT; ++a)
        {
            const SDL_GamepadAxis axis = static_cast<SDL_GamepadAxis>(a);
            pad.over50[a] = IsGamepadAxisOver50(axis, SDL_GetGamepadAxis(gp, axis));
        }
        RefreshGamepadInputStateLocked(pad);
        std::printf("[sdl] pad %s (%s)\n", pad.name.c_str(), pad.typeName.c_str());
        g_openGamepads.push_back(std::move(pad));
    }

    void OpenAllGamepads()
    {
        int count = 0;
        SDL_JoystickID *ids = SDL_GetGamepads(&count);
        {
            std::lock_guard<std::mutex> lock(g_padMutex);
            if (ids)
            {
                for (int i = 0; i < count; ++i)
                    OpenGamepadByIdLocked(ids[i]);
            }
            UpdateActivePadLocked();
        }
        if (ids)
            SDL_free(ids);
    }

    void CloseAllGamepads()
    {
        std::lock_guard<std::mutex> lock(g_padMutex);
        for (OpenGamepad &pad : g_openGamepads)
        {
            if (pad.gamepad)
                SDL_CloseGamepad(pad.gamepad);
        }
        g_openGamepads.clear();
        g_activeGamepadId = 0;
        g_lastUsedGamepadId = 0;
        g_padLogInit = false;
        g_lastLoggedActiveId = 0;
        g_lastLoggedActiveName.clear();
    }

    // PROBE-RDG3B
    VKAPI_ATTR VkBool32 VKAPI_CALL VkValidationCallback(
        VkDebugUtilsMessageSeverityFlagBitsEXT severity,
        VkDebugUtilsMessageTypeFlagsEXT,
        const VkDebugUtilsMessengerCallbackDataEXT *callbackData,
        void *)
    {
        if ((severity & (VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
                         VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)) == 0)
        {
            return VK_FALSE;
        }
        const char *sevStr = (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) ? "ERROR" : "WARNING";
        ++g_sdl.vkValMsgCount;
        if (g_sdl.vkValMsgCount <= 200)
        {
            std::printf("[vkval] %s %s\n", sevStr, (callbackData && callbackData->pMessage) ? callbackData->pMessage : "");
        }
        else if (g_sdl.vkValMsgCount == 201)
        {
            std::printf("[vkval] ... message limit (200) reached, counting remaining\n");
        }
        return VK_FALSE;
    }

    // FEAT-FSR2: three extra queues and the features the FidelityFX shaders and swapchain use.
    // Returns false (nothing created) when this device cannot do it.
    bool CreateFsrDevice(std::string &why)
    {
        uint32_t qfCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(g_sdl.physicalDevice, &qfCount, nullptr);
        std::vector<VkQueueFamilyProperties> qfs(qfCount);
        vkGetPhysicalDeviceQueueFamilyProperties(g_sdl.physicalDevice, &qfCount, qfs.data());
        if (qfCount > 16 || g_sdl.queueFamily >= qfCount)
        {
            why = "unsupported queue family layout";
            return false;
        }

        std::vector<uint32_t> used(qfCount, 0u);
        uint32_t family[4] = {g_sdl.queueFamily, UINT32_MAX, UINT32_MAX, UINT32_MAX};
        uint32_t index[4] = {0, 0, 0, 0};
        used[g_sdl.queueFamily] = 1;
        const auto take = [&](int slot, uint32_t f, VkQueueFlags need, VkQueueFlags avoid, bool present)
        {
            if (family[slot] != UINT32_MAX || used[f] >= qfs[f].queueCount)
                return;
            if ((qfs[f].queueFlags & need) != need || (qfs[f].queueFlags & avoid) != 0)
                return;
            if (present)
            {
                VkBool32 ok = VK_FALSE;
                vkGetPhysicalDeviceSurfaceSupportKHR(g_sdl.physicalDevice, f, g_sdl.surface, &ok);
                if (!ok)
                    return;
            }
            family[slot] = f;
            index[slot] = used[f]++;
        };

        // present: graphics+compute (composition then stays off the game queue); same family preferred
        constexpr VkQueueFlags gc = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
        take(2, g_sdl.queueFamily, gc, 0, true);
        for (uint32_t f = 0; f < qfCount; ++f)
            take(2, f, gc, 0, true);
        for (uint32_t f = 0; f < qfCount; ++f)
            take(1, f, VK_QUEUE_COMPUTE_BIT, VK_QUEUE_GRAPHICS_BIT, false);
        for (uint32_t f = 0; f < qfCount; ++f)
            take(1, f, VK_QUEUE_COMPUTE_BIT, 0, false);
        // image acquire only passes semaphores on: prefer a family without graphics or compute
        for (uint32_t f = 0; f < qfCount; ++f)
            take(3, f, VK_QUEUE_TRANSFER_BIT, gc, false);
        for (uint32_t f = 0; f < qfCount; ++f)
            take(3, f, VK_QUEUE_COMPUTE_BIT, VK_QUEUE_GRAPHICS_BIT, false);
        for (uint32_t f = 0; f < qfCount; ++f)
            take(3, f, VK_QUEUE_GRAPHICS_BIT, 0, false);
        if (family[1] == UINT32_MAX || family[2] == UINT32_MAX || family[3] == UINT32_MAX)
        {
            why = "not enough queues (needs a second graphics+compute+present queue, compute and acquire queues)";
            return false;
        }

        VkPhysicalDeviceVulkan13Features have13{};
        have13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
        VkPhysicalDeviceVulkan12Features have12{};
        have12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
        have12.pNext = &have13;
        VkPhysicalDeviceVulkan11Features have11{};
        have11.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES;
        have11.pNext = &have12;
        VkPhysicalDeviceFeatures2 have{};
        have.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
        have.pNext = &have11;
        vkGetPhysicalDeviceFeatures2(g_sdl.physicalDevice, &have);
        if (!have12.timelineSemaphore || !have12.descriptorBindingPartiallyBound)
        {
            why = "timeline semaphores or partially bound descriptors unsupported";
            return false;
        }

        VkPhysicalDeviceVulkan13Features on13{};
        on13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
        on13.dynamicRendering = VK_TRUE;
        on13.synchronization2 = VK_TRUE;
        on13.subgroupSizeControl = have13.subgroupSizeControl;
        on13.computeFullSubgroups = have13.computeFullSubgroups;
        on13.maintenance4 = have13.maintenance4;
        on13.shaderDemoteToHelperInvocation = have13.shaderDemoteToHelperInvocation;
        VkPhysicalDeviceVulkan12Features on12{};
        on12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
        on12.pNext = &on13;
        on12.timelineSemaphore = VK_TRUE;
        on12.descriptorBindingPartiallyBound = VK_TRUE;
        on12.shaderFloat16 = have12.shaderFloat16;
        on12.shaderSubgroupExtendedTypes = have12.shaderSubgroupExtendedTypes;
        on12.shaderStorageBufferArrayNonUniformIndexing = have12.shaderStorageBufferArrayNonUniformIndexing;
        VkPhysicalDeviceVulkan11Features on11{};
        on11.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES;
        on11.pNext = &on12;
        on11.storageBuffer16BitAccess = have11.storageBuffer16BitAccess;
        VkPhysicalDeviceFeatures2 on{};
        on.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
        on.pNext = &on11;
        on.features.shaderImageGatherExtended = have.features.shaderImageGatherExtended;
        on.features.shaderInt16 = have.features.shaderInt16;
        on.features.shaderInt64 = have.features.shaderInt64;
        on.features.shaderStorageImageExtendedFormats = have.features.shaderStorageImageExtendedFormats;
        on.features.shaderStorageImageReadWithoutFormat = have.features.shaderStorageImageReadWithoutFormat;
        on.features.shaderStorageImageWriteWithoutFormat = have.features.shaderStorageImageWriteWithoutFormat;
        on.features.fragmentStoresAndAtomics = have.features.fragmentStoresAndAtomics;
        on.features.independentBlend = have.features.independentBlend;
        on.features.samplerAnisotropy = have.features.samplerAnisotropy; // FEAT-WATER4c

        const float priorities[4] = {1.0f, 1.0f, 1.0f, 1.0f};
        std::vector<VkDeviceQueueCreateInfo> queueInfos;
        for (uint32_t f = 0; f < qfCount; ++f)
        {
            if (used[f] == 0)
                continue;
            VkDeviceQueueCreateInfo qci{};
            qci.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
            qci.queueFamilyIndex = f;
            qci.queueCount = used[f];
            qci.pQueuePriorities = priorities;
            queueInfos.push_back(qci);
        }

        // The FidelityFX backend calls vkGetBufferMemoryRequirements2KHR by its extension name, which
        // is null unless the extension is enabled even though the function is core. Its other suffixed
        // calls are guarded (debug utils, HDR metadata) or only used by effects we do not create.
        uint32_t extCount = 0;
        vkEnumerateDeviceExtensionProperties(g_sdl.physicalDevice, nullptr, &extCount, nullptr);
        std::vector<VkExtensionProperties> exts(extCount);
        vkEnumerateDeviceExtensionProperties(g_sdl.physicalDevice, nullptr, &extCount, exts.data());
        const auto offered = [&exts](const char *name)
        {
            for (const VkExtensionProperties &e : exts)
                if (std::strcmp(e.extensionName, name) == 0)
                    return true;
            return false;
        };
        std::vector<const char *> deviceExts = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
        if (!offered(VK_KHR_GET_MEMORY_REQUIREMENTS_2_EXTENSION_NAME))
        {
            why = "device lacks " VK_KHR_GET_MEMORY_REQUIREMENTS_2_EXTENSION_NAME;
            return false;
        }
        deviceExts.push_back(VK_KHR_GET_MEMORY_REQUIREMENTS_2_EXTENSION_NAME);
        if (offered(VK_KHR_DEDICATED_ALLOCATION_EXTENSION_NAME))
            deviceExts.push_back(VK_KHR_DEDICATED_ALLOCATION_EXTENSION_NAME);

        VkDeviceCreateInfo dci{};
        dci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
        dci.pNext = &on;
        dci.queueCreateInfoCount = static_cast<uint32_t>(queueInfos.size());
        dci.pQueueCreateInfos = queueInfos.data();
        dci.enabledExtensionCount = static_cast<uint32_t>(deviceExts.size());
        dci.ppEnabledExtensionNames = deviceExts.data();
        if (vkCreateDevice(g_sdl.physicalDevice, &dci, nullptr, &g_sdl.device) != VK_SUCCESS)
        {
            g_sdl.device = VK_NULL_HANDLE;
            why = "vkCreateDevice with the extra queues failed";
            return false;
        }
        g_sdl.samplerAnisotropy = (on.features.samplerAnisotropy == VK_TRUE); // FEAT-WATER4c
        for (int i = 0; i < 4; ++i)
        {
            VkQueue q = VK_NULL_HANDLE;
            vkGetDeviceQueue(g_sdl.device, family[i], index[i], &q);
            g_sdl.fsrQueues.queue[i] = q;
            g_sdl.fsrQueues.family[i] = family[i];
        }
        return true;
    }

    bool InitVulkan(std::string &err)
    {
        Uint32 extCount = 0;
        char const *const *sdlExts = SDL_Vulkan_GetInstanceExtensions(&extCount);
        if (!sdlExts || extCount == 0)
        {
            err = std::string("SDL_Vulkan_GetInstanceExtensions failed: ") + SDL_GetError();
            return false;
        }

        // PROBE-RDG3B
        const char *valEnv = std::getenv("PS2X_VK_VALIDATE");
        const bool wantValidation = (valEnv && valEnv[0] == '1');
        std::vector<const char *> exts(sdlExts, sdlExts + extCount);
        std::vector<const char *> layers;
        bool hasDebugUtils = false;
        if (wantValidation)
        {
            uint32_t layerCount = 0;
            vkEnumerateInstanceLayerProperties(&layerCount, nullptr);
            std::vector<VkLayerProperties> availLayers(layerCount);
            vkEnumerateInstanceLayerProperties(&layerCount, availLayers.data());
            for (const auto &lp : availLayers)
            {
                if (std::strcmp(lp.layerName, "VK_LAYER_KHRONOS_validation") == 0)
                {
                    layers.push_back("VK_LAYER_KHRONOS_validation");
                    break;
                }
            }

            uint32_t instExtCount = 0;
            vkEnumerateInstanceExtensionProperties(nullptr, &instExtCount, nullptr);
            std::vector<VkExtensionProperties> availExts(instExtCount);
            vkEnumerateInstanceExtensionProperties(nullptr, &instExtCount, availExts.data());
            for (const auto &ep : availExts)
            {
                if (std::strcmp(ep.extensionName, VK_EXT_DEBUG_UTILS_EXTENSION_NAME) == 0)
                {
                    exts.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
                    hasDebugUtils = true;
                    break;
                }
            }
        }

        VkApplicationInfo appInfo{};
        appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
        appInfo.pApplicationName = "PS2Recomp";
        appInfo.applicationVersion = VK_MAKE_VERSION(1, 0, 0);
        appInfo.pEngineName = "PS2Recomp";
        appInfo.engineVersion = VK_MAKE_VERSION(1, 0, 0);
        appInfo.apiVersion = VK_API_VERSION_1_3;

        VkDebugUtilsMessengerCreateInfoEXT dbgCi{};
        dbgCi.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
        dbgCi.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
                                VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        dbgCi.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
                            VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                            VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
        dbgCi.pfnUserCallback = VkValidationCallback;

        VkInstanceCreateInfo ici{};
        ici.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
        ici.pApplicationInfo = &appInfo;
        ici.enabledExtensionCount = static_cast<uint32_t>(exts.size());
        ici.ppEnabledExtensionNames = exts.data();
        if (!layers.empty())
        {
            ici.enabledLayerCount = static_cast<uint32_t>(layers.size());
            ici.ppEnabledLayerNames = layers.data();
        }
        if (wantValidation && hasDebugUtils)
        {
            ici.pNext = &dbgCi;
        }

        if (vkCreateInstance(&ici, nullptr, &g_sdl.instance) != VK_SUCCESS)
        {
            err = "vkCreateInstance failed";
            return false;
        }

        if (wantValidation && hasDebugUtils)
        {
            auto createDbg = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
                vkGetInstanceProcAddr(g_sdl.instance, "vkCreateDebugUtilsMessengerEXT"));
            if (createDbg)
            {
                createDbg(g_sdl.instance, &dbgCi, nullptr, &g_sdl.debugMessenger);
            }
        }

        if (!SDL_Vulkan_CreateSurface(g_sdl.window, g_sdl.instance, nullptr, &g_sdl.surface))
        {
            err = std::string("SDL_Vulkan_CreateSurface failed: ") + SDL_GetError();
            return false;
        }

        uint32_t pdCount = 0;
        vkEnumeratePhysicalDevices(g_sdl.instance, &pdCount, nullptr);
        if (pdCount == 0)
        {
            err = "no Vulkan physical devices found";
            return false;
        }
        std::vector<VkPhysicalDevice> pds(pdCount);
        vkEnumeratePhysicalDevices(g_sdl.instance, &pdCount, pds.data());

        int bestScore = -1;
        VkPhysicalDeviceProperties bestProps{};
        for (VkPhysicalDevice pd : pds)
        {
            VkPhysicalDeviceProperties props{};
            vkGetPhysicalDeviceProperties(pd, &props);
            if (props.apiVersion < VK_API_VERSION_1_3)
            {
                continue;
            }

            uint32_t qfCount = 0;
            vkGetPhysicalDeviceQueueFamilyProperties(pd, &qfCount, nullptr);
            std::vector<VkQueueFamilyProperties> qfs(qfCount);
            vkGetPhysicalDeviceQueueFamilyProperties(pd, &qfCount, qfs.data());

            uint32_t chosenQf = UINT32_MAX;
            for (uint32_t i = 0; i < qfCount; ++i)
            {
                if ((qfs[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) == 0)
                    continue;
                VkBool32 presentSupport = VK_FALSE;
                vkGetPhysicalDeviceSurfaceSupportKHR(pd, i, g_sdl.surface, &presentSupport);
                if (presentSupport == VK_TRUE)
                {
                    chosenQf = i;
                    break;
                }
            }
            if (chosenQf == UINT32_MAX)
                continue;

            uint32_t devExtCount = 0;
            vkEnumerateDeviceExtensionProperties(pd, nullptr, &devExtCount, nullptr);
            std::vector<VkExtensionProperties> devExts(devExtCount);
            vkEnumerateDeviceExtensionProperties(pd, nullptr, &devExtCount, devExts.data());
            bool hasSwapchain = false;
            for (const auto &e : devExts)
            {
                if (std::strcmp(e.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0)
                {
                    hasSwapchain = true;
                    break;
                }
            }
            if (!hasSwapchain)
                continue;

            int score = (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) ? 100 : 10;
            if (score > bestScore)
            {
                bestScore = score;
                g_sdl.physicalDevice = pd;
                g_sdl.queueFamily = chosenQf;
                bestProps = props;
            }
        }

        if (g_sdl.physicalDevice == VK_NULL_HANDLE)
        {
            err = "no suitable Vulkan 1.3 physical device with graphics+present+swapchain";
            return false;
        }

        std::printf("[sdl] gpu=%s\n", bestProps.deviceName);

        float queuePriority = 1.0f;
        VkDeviceQueueCreateInfo qci{};
        qci.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
        qci.queueFamilyIndex = g_sdl.queueFamily;
        qci.queueCount = 1;
        qci.pQueuePriorities = &queuePriority;

        VkPhysicalDeviceVulkan13Features v13{};
        v13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
        v13.dynamicRendering = VK_TRUE;
        v13.synchronization2 = VK_TRUE;

        VkPhysicalDeviceFeatures pdFeats{}; // FEAT-WATER4c
        vkGetPhysicalDeviceFeatures(g_sdl.physicalDevice, &pdFeats);
        VkPhysicalDeviceFeatures enabledFeats{};
        enabledFeats.samplerAnisotropy = pdFeats.samplerAnisotropy;

        const char *deviceExts[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
        VkDeviceCreateInfo dci{};
        dci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
        dci.pNext = &v13;
        dci.queueCreateInfoCount = 1;
        dci.pQueueCreateInfos = &qci;
        dci.pEnabledFeatures = &enabledFeats;
        dci.enabledExtensionCount = 1;
        dci.ppEnabledExtensionNames = deviceExts;

        if (ps2xFramegenWanted()) // FEAT-FSR2
        {
            std::string why;
            if (!ps2xFsrVkLoad())
                why = ps2xFsrVkUnavailableReason();
            else
                g_sdl.fsrDevice = CreateFsrDevice(why);
            if (!g_sdl.fsrDevice)
            {
                ps2xSafeLog("[fsr] off: %s\n", why.c_str());
                ps2xFramegenSetStatus(("off: " + why).c_str());
            }
        }

        if (!g_sdl.fsrDevice && vkCreateDevice(g_sdl.physicalDevice, &dci, nullptr, &g_sdl.device) != VK_SUCCESS)
        {
            err = "vkCreateDevice failed";
            return false;
        }
        if (!g_sdl.fsrDevice)
            g_sdl.samplerAnisotropy = (enabledFeats.samplerAnisotropy == VK_TRUE); // FEAT-WATER4c
        vkGetDeviceQueue(g_sdl.device, g_sdl.queueFamily, 0, &g_sdl.queue);

        VkCommandPoolCreateInfo cpci{};
        cpci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        cpci.queueFamilyIndex = g_sdl.queueFamily;
        if (vkCreateCommandPool(g_sdl.device, &cpci, nullptr, &g_sdl.commandPool) != VK_SUCCESS)
        {
            err = "vkCreateCommandPool failed";
            return false;
        }

        g_sdl.commandBuffers.resize(kMaxFramesInFlight);
        VkCommandBufferAllocateInfo cbai{};
        cbai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        cbai.commandPool = g_sdl.commandPool;
        cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cbai.commandBufferCount = kMaxFramesInFlight;
        if (vkAllocateCommandBuffers(g_sdl.device, &cbai, g_sdl.commandBuffers.data()) != VK_SUCCESS)
        {
            err = "vkAllocateCommandBuffers failed";
            return false;
        }

        g_sdl.imageAvailableSemaphores.resize(kMaxFramesInFlight, VK_NULL_HANDLE);
        g_sdl.inFlightFences.resize(kMaxFramesInFlight, VK_NULL_HANDLE);
        VkSemaphoreCreateInfo sci{};
        sci.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        VkFenceCreateInfo fci{};
        fci.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        for (uint32_t i = 0; i < kMaxFramesInFlight; ++i)
        {
            if (vkCreateSemaphore(g_sdl.device, &sci, nullptr, &g_sdl.imageAvailableSemaphores[i]) != VK_SUCCESS ||
                vkCreateFence(g_sdl.device, &fci, nullptr, &g_sdl.inFlightFences[i]) != VK_SUCCESS)
            {
                err = "failed to create per-frame sync objects";
                return false;
            }
        }

        return CreateSwapchain(err);
    }

    void ImageBarrier(VkCommandBuffer cmd,
                      VkImage image,
                      VkPipelineStageFlags2 srcStage,
                      VkAccessFlags2 srcAccess,
                      VkPipelineStageFlags2 dstStage,
                      VkAccessFlags2 dstAccess,
                      VkImageLayout oldLayout,
                      VkImageLayout newLayout)
    {
        VkImageMemoryBarrier2 barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
        barrier.srcStageMask = srcStage;
        barrier.srcAccessMask = srcAccess;
        barrier.dstStageMask = dstStage;
        barrier.dstAccessMask = dstAccess;
        barrier.oldLayout = oldLayout;
        barrier.newLayout = newLayout;
        barrier.image = image;
        barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};

        VkDependencyInfo dep{};
        dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        dep.imageMemoryBarrierCount = 1;
        dep.pImageMemoryBarriers = &barrier;
        vkCmdPipelineBarrier2(cmd, &dep);
    }

    // FEAT-FSR2: the swapchain calls that differ with frame generation.
    VkResult AcquireSwapImage(VkSemaphore semaphore, uint32_t *imageIndex)
    {
        if (g_sdl.fsrSwapchain)
            return ps2xFsrVkAcquire(g_sdl.device, g_sdl.swapchain, UINT64_MAX, semaphore, VK_NULL_HANDLE, imageIndex);
        return vkAcquireNextImageKHR(g_sdl.device, g_sdl.swapchain, UINT64_MAX, semaphore, VK_NULL_HANDLE, imageIndex);
    }

    VkResult PresentSwapImage(const VkPresentInfoKHR *info)
    {
        if (g_sdl.fsrSwapchain)
            return ps2xFsrVkPresent(g_sdl.queue, info);
        return vkQueuePresentKHR(g_sdl.queue, info);
    }

    // The frame generation swapchain takes its images in SHADER_READ_ONLY, not PRESENT_SRC.
    void PresentBarrier(VkCommandBuffer cmd, VkImage image, VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess,
                        VkImageLayout oldLayout)
    {
        const bool fsr = g_sdl.fsrSwapchain;
        ImageBarrier(cmd, image, srcStage, srcAccess,
                     fsr ? VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT : VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT,
                     fsr ? VK_ACCESS_2_SHADER_READ_BIT : 0,
                     oldLayout, fsr ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    }

    void WriteBmp24(const std::string &path, const uint8_t *rgba, uint32_t w, uint32_t h)
    {
        if (!rgba || w == 0 || h == 0)
        {
            return;
        }
        const uint32_t rowBytes = w * 3;
        const uint32_t padBytes = (4 - (rowBytes % 4)) % 4;
        const uint32_t stride = rowBytes + padBytes;
        const uint32_t imgSize = stride * h;
        const uint32_t fileSize = 54 + imgSize;

        std::vector<uint8_t> bmp(fileSize, 0);
        bmp[0] = 'B';
        bmp[1] = 'M';
        std::memcpy(&bmp[2], &fileSize, 4);
        const uint32_t offset = 54;
        std::memcpy(&bmp[10], &offset, 4);
        const uint32_t dibSize = 40;
        std::memcpy(&bmp[14], &dibSize, 4);
        const int32_t bmpW = static_cast<int32_t>(w);
        const int32_t bmpH = static_cast<int32_t>(h);
        std::memcpy(&bmp[18], &bmpW, 4);
        std::memcpy(&bmp[22], &bmpH, 4);
        const uint16_t planes = 1;
        const uint16_t bpp = 24;
        std::memcpy(&bmp[26], &planes, 2);
        std::memcpy(&bmp[28], &bpp, 2);
        std::memcpy(&bmp[34], &imgSize, 4);

        for (uint32_t y = 0; y < h; ++y)
        {
            const uint8_t *srcRow = rgba + static_cast<size_t>(h - 1 - y) * w * 4;
            uint8_t *dstRow = bmp.data() + 54 + static_cast<size_t>(y) * stride;
            for (uint32_t x = 0; x < w; ++x)
            {
                dstRow[x * 3 + 0] = srcRow[x * 4 + 2];
                dstRow[x * 3 + 1] = srcRow[x * 4 + 1];
                dstRow[x * 3 + 2] = srcRow[x * 4 + 0];
            }
        }

        if (FILE *fp = std::fopen(path.c_str(), "wb"))
        {
            std::fwrite(bmp.data(), 1, bmp.size(), fp);
            std::fclose(fp);
        }
    }

    void logCadenceDisplayInfo() // PROBE-T85
    {
        if (!ps2xCadenceActive() || !g_sdl.window)
            return;
        const SDL_DisplayID dispId = SDL_GetDisplayForWindow(g_sdl.window);
        const SDL_DisplayMode *dm = dispId ? SDL_GetCurrentDisplayMode(dispId) : nullptr;
        const char *pmName = presentModeName(s_actualPresentMode);
        const double pacerHz = ps2xGetPacerHz();
        if (dm && dm->refresh_rate_numerator > 0 && dm->refresh_rate_denominator > 0)
        {
            const double hz = static_cast<double>(dm->refresh_rate_numerator) / static_cast<double>(dm->refresh_rate_denominator);
            ps2xSafeLog("[cad] display %u refresh=%.6f (%d/%d) (SDL current mode) present=%s pacer=%.2fHz\n",
                        static_cast<unsigned>(dispId), hz, dm->refresh_rate_numerator, dm->refresh_rate_denominator,
                        pmName, pacerHz);
        }
        else
        {
            const double hz = dm ? static_cast<double>(dm->refresh_rate) : 0.0;
            ps2xSafeLog("[cad] display %u refresh=%.6f (SDL current mode) present=%s pacer=%.2fHz\n",
                        static_cast<unsigned>(dispId), hz, pmName, pacerHz);
        }
    }

    void SDLCALL SdlAudioCallback(void * /*userdata*/, SDL_AudioStream *stream, int additionalAmount, int /*totalAmount*/)
    {
        if (!stream || additionalAmount <= 0 || !g_sdl.audioFill)
        {
            return;
        }
        int totalFrames = additionalAmount / 4;
        int16_t temp[1024 * 2];
        while (totalFrames > 0)
        {
            int chunk = std::min(totalFrames, 1024);
            g_sdl.audioFill(temp, static_cast<unsigned>(chunk));
            SDL_PutAudioStreamData(stream, temp, chunk * 4);
            totalFrames -= chunk;
        }
    }

} // namespace

bool ps2xSdlWanted()
{
    const char *v = std::getenv("PS2X_FRONTEND");
    return v && std::strcmp(v, "sdl") == 0;
}

bool ps2xSdlInit(const char *title, int w, int h)
{
    if (g_sdl.active)
    {
        return true;
    }

    g_sdl.reset();

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD))
    {
        std::printf("[sdl] init failed: %s\n", SDL_GetError());
        return false;
    }

    g_sdl.window = SDL_CreateWindow(title ? title : "PS2Recomp", w, h, SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE);
    if (!g_sdl.window)
    {
        std::printf("[sdl] init failed: %s\n", SDL_GetError());
        ps2xSdlShutdown();
        return false;
    }

    // FIX-SCR1: choose which monitor the game window opens on
    int n = 0;
    SDL_DisplayID *ids = SDL_GetDisplays(&n);
    if (ids)
    {
        for (int i = 0; i < n; ++i)
        {
            SDL_Rect r;
            if (SDL_GetDisplayBounds(ids[i], &r))
            {
                std::printf("[sdl] display %d bounds=%d,%d %dx%d\n", i + 1, r.x, r.y, r.w, r.h);
            }
        }
        if (const char *dispEnv = std::getenv("PS2X_DISPLAY"))
        {
            int k = std::atoi(dispEnv);
            SDL_Rect r;
            if (k >= 1 && k <= n && SDL_GetDisplayBounds(ids[k - 1], &r))
            {
                SDL_SetWindowPosition(g_sdl.window, SDL_WINDOWPOS_CENTERED_DISPLAY(ids[k - 1]), SDL_WINDOWPOS_CENTERED_DISPLAY(ids[k - 1]));
                SDL_SyncWindow(g_sdl.window);
                std::printf("[sdl] window on display %d\n", k);
            }
        }
        SDL_free(ids);
    }

    // FIX-R1: start fullscreen when env PS2X_FULLSCREEN=1
    if (const char *fsEnv = std::getenv("PS2X_FULLSCREEN"))
    {
        if (fsEnv[0] == '1')
        {
            SDL_SetWindowFullscreen(g_sdl.window, true);
        }
    }

    std::string vkErr;
    if (!InitVulkan(vkErr))
    {
        std::printf("[sdl] init failed: %s\n", vkErr.c_str());
        ps2xSdlShutdown();
        return false;
    }

    OpenAllGamepads();

    if (const char *shotEnv = std::getenv("PS2X_SDL_SHOT"))
    {
        if (shotEnv[0] != '\0')
        {
            g_sdl.shotDir = shotEnv;
        }
    }
    if (const char *everyEnv = std::getenv("PS2X_SDL_SHOT_EVERY"))
    {
        int parsed = std::atoi(everyEnv);
        if (parsed > 0)
        {
            g_sdl.shotEvery = static_cast<uint32_t>(parsed);
        }
    }

    g_sdl.active = true;
    logCadenceDisplayInfo(); // PROBE-T85
    return true;
}

bool ps2xSdlActive()
{
    return g_sdl.active && g_sdl.window != nullptr && g_sdl.device != VK_NULL_HANDLE;
}

namespace // FIX-RDG4Q
{
    std::chrono::steady_clock::time_point g_sdlLastPoll{};
    bool g_sdlHasPolled = false;

    void checkF11FullscreenToggle(); // FIX-R1

    // FIX-T119
    bool devUiEnabled()
    {
        static const bool s_enabled = []() {
            const char *e = std::getenv("PS2X_DEV_UI");
            return e && std::strcmp(e, "1") == 0;
        }();
        return s_enabled;
    }

    void pollSdlEventsNow()
    {
        SdlLateScope latePollScope(s_sdlLateTicks.sdlPoll, sdlPaceLogEnabled()); // PROBE-T91
        SDL_Event ev{};
        bool an1F9 = false, an1F10 = false; // PROBE-AN1b
        struct An1PollGuard // PROBE-AN1b: runs after the event loop on every exit path
        {
            bool &f9;
            bool &f10;
            ~An1PollGuard()
            {
                ps2xAn1Poll(f9, f10);
            }
        } an1Guard{an1F9, an1F10}; // PROBE-AN1b
        enum { kBrushModalNone = 0, kBrushModalSize = 1, kBrushModalDensity = 2 }; // FEAT-GRASS3
        static int s_brushModal = kBrushModalNone;
        static bool s_modalIsGrass = false;
        static float s_modalStartX = 0.0f;
        static float s_modalSavedVal = 0.0f;
        while (SDL_PollEvent(&ev))
        {
#if defined(PS2X_HAS_IMGUI) // DBG1
            bool forImGui = g_sdl.imguiInitialized; // FIX-INP2
            if (!s_imguiPanelOpen.load()) // FIX-INP2: closed panel queues no input; window/focus/device events still pass
            {
                switch (ev.type) // FIX-INP2
                {
                case SDL_EVENT_KEY_DOWN:            // FIX-INP2
                case SDL_EVENT_KEY_UP:              // FIX-INP2
                case SDL_EVENT_TEXT_INPUT:          // FIX-INP2
                case SDL_EVENT_TEXT_EDITING:        // FIX-INP2
                case SDL_EVENT_MOUSE_MOTION:        // FIX-INP2
                case SDL_EVENT_MOUSE_BUTTON_DOWN:   // FIX-INP2
                case SDL_EVENT_MOUSE_BUTTON_UP:     // FIX-INP2
                case SDL_EVENT_MOUSE_WHEEL:         // FIX-INP2
                case SDL_EVENT_GAMEPAD_AXIS_MOTION: // FIX-INP2
                case SDL_EVENT_GAMEPAD_BUTTON_DOWN: // FIX-INP2
                case SDL_EVENT_GAMEPAD_BUTTON_UP:   // FIX-INP2
                    forImGui = false;               // FIX-INP2
                    break;                          // FIX-INP2
                default:                            // FIX-INP2
                    break;                          // FIX-INP2
                }
            }
            if (forImGui) // FIX-INP2
            {
                ImGui_ImplSDL3_ProcessEvent(&ev);
            }
#endif // DBG1
            switch (ev.type)
            {
            case SDL_EVENT_QUIT:
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                g_sdl.shouldClose = true;
                break;
            case SDL_EVENT_WINDOW_RESIZED:
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                g_sdl.framebufferResized = true;
                break;
            case SDL_EVENT_WINDOW_DISPLAY_CHANGED: // PROBE-T85
                logCadenceDisplayInfo();
                break;
            case SDL_EVENT_WINDOW_FOCUS_LOST: // FEAT-KBM1
                ps2xKbmSetCaptured(false); // FEAT-KBM1
                ps2xKbmSetRight(false); // FEAT-KBM1
                break; // FEAT-KBM1
            case SDL_EVENT_KEY_DOWN:
            case SDL_EVENT_KEY_UP:
                if (ev.key.scancode >= 0 && ev.key.scancode < SDL_SCANCODE_COUNT)
                {
                    g_sdl.keys[ev.key.scancode].store(ev.type == SDL_EVENT_KEY_DOWN, std::memory_order_relaxed);
                }
                if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat && ev.key.scancode == SDL_SCANCODE_ESCAPE) // FEAT-KBM1
                { // FEAT-KBM1
                    ps2xKbmSetCaptured(false); // FEAT-KBM1
                    ps2xKbmSetRight(false); // FEAT-KBM1
                } // FEAT-KBM1
                if (ev.type == SDL_EVENT_KEY_DOWN && ev.key.scancode == SDL_SCANCODE_F10 && !ev.key.repeat) // PROBE-DR1
                {
                    ps2xDumpEeRam(); // PROBE-DR1
                } // PROBE-DR1
                if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat && ev.key.scancode == SDL_SCANCODE_F8) // FIX-DK
                    ps2xDevToggleMcChoice(); // FIX-DK
                if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat && ev.key.scancode == SDL_SCANCODE_F7) // FIX-DK
                    ps2xPadMarker(); // FIX-DK
                if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat && ev.key.scancode == SDL_SCANCODE_F1) // FIX-WS3
                {
                    g_ps2xF1Pressed = true;
                }
                if (devUiEnabled() && ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat && ev.key.scancode == SDL_SCANCODE_F2 && !ps2xSdlImGuiWantsKeyboard()) // FEAT-FREECAM FIX-T119
                {
                    ps2xFreeCamToggle();
                    if (!ps2xFreeCamActive()) // FEAT-BEAMDRAFT
                        ps2xBeamDraftCancel();
                }
                if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat && ev.key.scancode == SDL_SCANCODE_F3 && !ps2xSdlImGuiWantsKeyboard()) // FEAT-PERFHUD
                {
                    ps2xPerfHudToggle();
                }
                if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat && ev.key.scancode == SDL_SCANCODE_L &&
                    !ps2xSdlImGuiWantsKeyboard() && ps2xFreeCamActive()) // FEAT-LAMP
                {
                    const Ps2FreeCamInfo fc = ps2xFreeCamGetInfo();
                    if (fc.active)
                        ps2xLampsAddAt(fc.pos);
                }
                if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat &&
                    !ps2xSdlImGuiWantsKeyboard() && ps2xFreeCamActive() &&
                    ev.key.scancode == SDL_SCANCODE_B) // FEAT-BEAMDRAFT
                {
                    const Ps2FreeCamInfo fc = ps2xFreeCamGetInfo();
                    if (fc.active)
                        ps2xBeamDraftStartFromCamera(fc.pos, fc.fwd);
                }
                if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat &&
                    !ps2xSdlImGuiWantsKeyboard() && ps2xFreeCamActive() && ps2xBeamDraftActive()) // FEAT-BEAMDRAFT FEAT-BEAMSUN
                {
                    if (ev.key.scancode == SDL_SCANCODE_RETURN || ev.key.scancode == SDL_SCANCODE_KP_ENTER)
                        ps2xBeamDraftConfirm();
                    else if (ev.key.scancode == SDL_SCANCODE_ESCAPE)
                        ps2xBeamDraftCancel();
                    else if (ev.key.scancode == SDL_SCANCODE_U) // FEAT-BEAMSUN
                        ps2xBeamDraftToggleFromSun();
                }
                if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat && ev.key.scancode == SDL_SCANCODE_G &&
                    !ps2xSdlImGuiWantsKeyboard() && ps2xFreeCamActive()) // FEAT-MIST
                {
                    ps2xMistBrushToggle();
                }
                if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat && ev.key.scancode == SDL_SCANCODE_H &&
                    !ps2xSdlImGuiWantsKeyboard() && ps2xFreeCamActive()) // FEAT-GRASS
                {
                    ps2xGrassBrushToggle();
                }
                if (ev.type == SDL_EVENT_KEY_DOWN && !ps2xSdlImGuiWantsKeyboard() &&
                    ps2xFreeCamActive() && (ps2xMistBrushActive() || ps2xGrassBrushActive())) // FEAT-MIST FEAT-GRASS FEAT-GRASS3
                {
                    const bool shift = (ev.key.mod & SDL_KMOD_SHIFT) != 0;
                    if (ev.key.scancode == SDL_SCANCODE_LEFTBRACKET)
                    {
                        if (ps2xGrassBrushActive() && shift) ps2xGrassAdjustSoftEdge(-0.05f);
                        else if (ps2xGrassBrushActive()) ps2xGrassBrushScaleRadius(1.0f / 1.25f);
                        else ps2xMistBrushScaleRadius(1.0f / 1.25f);
                    }
                    else if (ev.key.scancode == SDL_SCANCODE_RIGHTBRACKET)
                    {
                        if (ps2xGrassBrushActive() && shift) ps2xGrassAdjustSoftEdge(0.05f);
                        else if (ps2xGrassBrushActive()) ps2xGrassBrushScaleRadius(1.25f);
                        else ps2xMistBrushScaleRadius(1.25f);
                    }
                }
                if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat &&
                    !ps2xSdlImGuiWantsKeyboard() && ps2xFreeCamActive() &&
                    (ps2xGrassBrushActive() || (ps2xMistBrushActive() && ps2xAreaMode()))) // FEAT-GRASS2 FEAT-GRASS3 FEAT-AREA2
                {
                    if (ps2xGrassBrushActive() && ev.key.scancode >= SDL_SCANCODE_1 && ev.key.scancode <= SDL_SCANCODE_7)
                        ps2xGrassSetTool(1 + static_cast<int>(ev.key.scancode - SDL_SCANCODE_1));
                    else if (ps2xGrassBrushActive() && ev.key.scancode == SDL_SCANCODE_T)
                        ps2xGrassTogglePlaceOnce();
                    else if (ev.key.scancode == SDL_SCANCODE_V)
                        ps2xGrassToggleStayLevel();
                    else if (ps2xGrassBrushActive() && ev.key.scancode == SDL_SCANCODE_C) // FEAT-COLOR
                        ps2xGrassToggleMatchGround();
                    else if (ps2xGrassBrushActive() && ev.key.scancode == SDL_SCANCODE_J) // FEAT-GRASSPRESET
                        ps2xGrassCyclePreset();
                }
                if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat &&
                    !ps2xSdlImGuiWantsKeyboard() && ps2xFreeCamActive()) // FEAT-AIDS: N no-stack, M highlight fog
                {
                    if (ev.key.scancode == SDL_SCANCODE_N)
                    {
                        if (ps2xGrassBrushActive()) ps2xGrassToggleNoStack();
                        else if (ps2xMistBrushActive()) ps2xMistToggleNoStack();
                    }
                    else if (ev.key.scancode == SDL_SCANCODE_M)
                    {
                        ps2xMistToggleHighlight();
                    }
                    else if (ev.key.scancode == SDL_SCANCODE_O) // FEAT-OURSUN
                    {
                        ps2xToggleShowOurSun();
                    }
                    else if (ev.key.scancode == SDL_SCANCODE_R && (ps2xMistBrushActive() || ps2xGrassBrushActive())) // FEAT-SHAPE
                    {
                        ps2xBrushCycleShape();
                    }
                }
                if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat && !ps2xSdlImGuiWantsKeyboard()) // FEAT-GRASS3: F/Shift+F modal
                {
                    const bool brushAny = ps2xFreeCamActive() && (ps2xMistBrushActive() || ps2xGrassBrushActive());
                    if (!brushAny)
                        s_brushModal = kBrushModalNone;
                    if (brushAny && ev.key.scancode == SDL_SCANCODE_F)
                    {
                        if (s_brushModal != kBrushModalNone)
                        {
                            s_brushModal = kBrushModalNone;
                        }
                        else
                        {
                            const bool shift = (ev.key.mod & SDL_KMOD_SHIFT) != 0;
                            float mx = 0.0f, my = 0.0f;
                            SDL_GetMouseState(&mx, &my);
                            s_modalStartX = mx;
                            s_modalIsGrass = ps2xGrassBrushActive();
                            const RdLampSnapshot snap = ps2xLampsSnapshot();
                            s_brushModal = shift ? kBrushModalDensity : kBrushModalSize;
                            if (s_modalIsGrass)
                                s_modalSavedVal = shift ? snap.grassBrush.density : snap.grassBrush.radius;
                            else
                                s_modalSavedVal = shift ? snap.brush.density : snap.brush.radius;
                        }
                    }
                    else if (ev.key.scancode == SDL_SCANCODE_ESCAPE && s_brushModal != kBrushModalNone)
                    {
                        RdLampSnapshot snap = ps2xLampsSnapshot();
                        if (s_modalIsGrass)
                        {
                            if (s_brushModal == kBrushModalSize) snap.grassBrush.radius = s_modalSavedVal;
                            else snap.grassBrush.density = s_modalSavedVal;
                            ps2xGrassBrushSet(snap.grassBrush);
                        }
                        else
                        {
                            if (s_brushModal == kBrushModalSize) snap.brush.radius = s_modalSavedVal;
                            else snap.brush.density = s_modalSavedVal;
                            ps2xMistBrushSet(snap.brush);
                        }
                        s_brushModal = kBrushModalNone;
                    }
                    else if (brushAny && ev.key.scancode == SDL_SCANCODE_P) // FEAT-AREA
                    {
                        ps2xAreaToggleMode();
                    }
                    else if (brushAny && ps2xAreaMode()) // FEAT-AREA
                    {
                        if (ev.key.scancode == SDL_SCANCODE_BACKSPACE)
                            ps2xAreaPopPoint();
                        else if (ev.key.scancode == SDL_SCANCODE_RETURN || ev.key.scancode == SDL_SCANCODE_KP_ENTER)
                            ps2xAreaRequestFill();
                        else if (ev.key.scancode == SDL_SCANCODE_ESCAPE && s_brushModal == kBrushModalNone)
                            ps2xAreaClearPoints();
                    }
                }
                if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat &&
                    !ps2xSdlImGuiWantsKeyboard() && ps2xFreeCamActive() &&
                    (ev.key.mod & SDL_KMOD_CTRL) != 0) // FEAT-UNDO
                {
                    if (ev.key.scancode == SDL_SCANCODE_Z)
                        ps2xLampsUndo();
                    else if (ev.key.scancode == SDL_SCANCODE_Y)
                        ps2xLampsRedo();
                }
                if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat) // PROBE-AN1b
                {
                    an1F9 = an1F9 || ev.key.scancode == SDL_SCANCODE_F9;
                    an1F10 = an1F10 || ev.key.scancode == SDL_SCANCODE_F10;
                } // PROBE-AN1b
                if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat && ev.key.scancode == SDL_SCANCODE_F6 && !ps2xSdlImGuiWantsKeyboard()) // FIX-T88 (F11 taken by fullscreen)
                {
                    ps2xRdOrderToggle();
                }
                if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat && ev.key.scancode == SDL_SCANCODE_F12) // PROBE-T85 (F9 used by PROBE-AN1b/FEAT-PA1)
                {
                    ps2xCadenceMark();
                    g_rd2dDumpReq.store(true); // PROBE-UI7
                }
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN: // FEAT-FREECAM
            case SDL_EVENT_MOUSE_BUTTON_UP:
                if (ev.button.button == SDL_BUTTON_RIGHT)
                {
                    const bool down = (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
                    if (!down || !ps2xSdlImGuiWantsMouse())
                        ps2xFreeCamSetRmb(down);
                    if (!ps2xFreeCamActive() && ps2xKbmCaptured() && (!down || !ps2xSdlImGuiWantsMouse())) // FEAT-KBM1
                        ps2xKbmSetRight(down); // FEAT-KBM1
                }
                else if (ev.button.button == SDL_BUTTON_LEFT) // FEAT-PICK
                {
                    const bool down = (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
                    if (down && s_brushModal != kBrushModalNone) // FEAT-GRASS3: confirm modal without painting
                    {
                        s_brushModal = kBrushModalNone;
                    }
                    else if (!down)
                        ps2xLampsPushMouseButton(false);
                    else if (ps2xFreeCamActive() && !ps2xFreeCamWantsRelativeMouse() && !ps2xSdlImGuiWantsMouse())
                        ps2xLampsPushMouseButton(true);
                    else if (down && !ps2xFreeCamActive() && !ps2xSdlImGuiWantsMouse()) // FEAT-KBM1
                    { // FEAT-KBM1
                        if (!ps2xKbmCaptured()) // FEAT-KBM1
                            ps2xKbmSetCaptured(true); // FEAT-KBM1
                        else // FEAT-KBM1
                            ps2xKbmLeftClick(); // FEAT-KBM1
                    } // FEAT-KBM1
                }
                break;
            case SDL_EVENT_MOUSE_MOTION: // FEAT-FREECAM FEAT-GRASS3
                if (s_brushModal != kBrushModalNone)
                {
                    const bool brushAny = ps2xFreeCamActive() && (ps2xMistBrushActive() || ps2xGrassBrushActive());
                    if (!brushAny)
                    {
                        s_brushModal = kBrushModalNone;
                    }
                    else
                    {
                        float mx = 0.0f, my = 0.0f;
                        SDL_GetMouseState(&mx, &my);
                        const float dx = mx - s_modalStartX;
                        RdLampSnapshot snap = ps2xLampsSnapshot();
                        if (s_modalIsGrass)
                        {
                            if (s_brushModal == kBrushModalSize)
                                snap.grassBrush.radius = std::clamp(s_modalSavedVal * std::exp(dx * 0.006f), 3.0f, 1500.0f);
                            else
                                snap.grassBrush.density = std::clamp(s_modalSavedVal * std::exp(dx * 0.006f), 10.0f, 4000.0f); // FEAT-GRASSSOFT
                            ps2xGrassBrushSet(snap.grassBrush);
                        }
                        else
                        {
                            if (s_brushModal == kBrushModalSize)
                                snap.brush.radius = std::clamp(s_modalSavedVal * std::exp(dx * 0.006f), 30.0f, 1500.0f);
                            else
                                snap.brush.density = std::clamp(s_modalSavedVal + dx * 0.003f, 0.0f, 1.0f);
                            ps2xMistBrushSet(snap.brush);
                        }
                    }
                }
                if (ps2xFreeCamActive() && !ps2xSdlImGuiWantsMouse())
                    ps2xFreeCamAddMouseDelta(ev.motion.xrel, ev.motion.yrel);
                else if (ps2xKbmCaptured() && !ps2xFreeCamActive() && !ps2xSdlImGuiWantsMouse()) // FEAT-KBM1
                    ps2xKbmAddMouse(ev.motion.xrel, ev.motion.yrel); // FEAT-KBM1
                break;
            case SDL_EVENT_MOUSE_WHEEL: // FEAT-FREECAM FEAT-GRASS3 FEAT-BEAMDRAFT
                if (ps2xFreeCamActive() && !ps2xSdlImGuiWantsMouse())
                {
                    const SDL_Keymod mods = SDL_GetModState();
                    const bool draftActive = ps2xBeamDraftActive(); // FEAT-BEAMDRAFT
                    const bool brushAny = !draftActive && (ps2xMistBrushActive() || ps2xGrassBrushActive());
                    if (draftActive && (mods & SDL_KMOD_ALT) != 0) // FEAT-BEAMDRAFT
                    {
                        ps2xBeamDraftAdjustHeight(ev.wheel.y * 10.0f);
                    }
                    else if (draftActive && (mods & SDL_KMOD_CTRL) != 0) // FEAT-BEAMDRAFT
                    {
                        ps2xBeamDraftAdjustWidth((ev.wheel.y > 0.0f) ? 1.15f : (1.0f / 1.15f));
                    }
                    else if (draftActive && (mods & SDL_KMOD_SHIFT) != 0) // FEAT-BEAMDRAFT
                    {
                        ps2xBeamDraftAdjustSpread(ev.wheel.y * 0.1f);
                    }
                    else if (brushAny && (mods & SDL_KMOD_CTRL) != 0)
                    {
                        const float mul = (ev.wheel.y > 0.0f) ? 1.15f : (1.0f / 1.15f);
                        if (ps2xGrassBrushActive()) ps2xGrassBrushScaleRadius(mul);
                        else ps2xMistBrushScaleRadius(mul);
                    }
                    else if (brushAny && (mods & SDL_KMOD_ALT) != 0)
                    {
                        RdLampSnapshot snap = ps2xLampsSnapshot();
                        if (ps2xGrassBrushActive())
                        {
                            snap.grassBrush.height = std::clamp(snap.grassBrush.height + ev.wheel.y * 5.0f, 5.0f, 200.0f);
                            ps2xGrassBrushSet(snap.grassBrush);
                        }
                        else
                        {
                            snap.brush.height = std::clamp(snap.brush.height + ev.wheel.y * 10.0f, 10.0f, 800.0f);
                            ps2xMistBrushSet(snap.brush);
                        }
                    }
                    else if (brushAny && (mods & SDL_KMOD_SHIFT) != 0) // FEAT-SHAPE
                    {
                        ps2xBrushRotate(ev.wheel.y * 15.0f);
                    }
                    else
                    {
                        ps2xFreeCamAddWheel(ev.wheel.y);
                    }
                }
                break;
            case SDL_EVENT_GAMEPAD_ADDED:
                {
                    std::lock_guard<std::mutex> lock(g_padMutex);
                    OpenGamepadByIdLocked(ev.gdevice.which);
                    UpdateActivePadLocked();
                }
                break;
            case SDL_EVENT_GAMEPAD_REMOVED:
                {
                    std::lock_guard<std::mutex> lock(g_padMutex);
                    for (size_t i = 0; i < g_openGamepads.size(); ++i)
                    {
                        if (g_openGamepads[i].instanceId == ev.gdevice.which)
                        {
                            if (g_openGamepads[i].gamepad)
                                SDL_CloseGamepad(g_openGamepads[i].gamepad);
                            g_openGamepads.erase(g_openGamepads.begin() + static_cast<std::ptrdiff_t>(i));
                            break;
                        }
                    }
                    if (g_lastUsedGamepadId == ev.gdevice.which)
                        g_lastUsedGamepadId = 0;
                    UpdateActivePadLocked();
                }
                break;
            case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
                {
                    std::lock_guard<std::mutex> lock(g_padMutex);
                    for (const OpenGamepad &pad : g_openGamepads)
                    {
                        if (pad.instanceId == ev.gbutton.which)
                        {
                            g_lastUsedGamepadId = ev.gbutton.which;
                            UpdateActivePadLocked();
                            break;
                        }
                    }
                }
                break;
            case SDL_EVENT_GAMEPAD_AXIS_MOTION:
                {
                    std::lock_guard<std::mutex> lock(g_padMutex);
                    const int axisIdx = static_cast<int>(ev.gaxis.axis);
                    if (axisIdx >= 0 && axisIdx < SDL_GAMEPAD_AXIS_COUNT)
                    {
                        const SDL_GamepadAxis axis = static_cast<SDL_GamepadAxis>(axisIdx);
                        for (OpenGamepad &pad : g_openGamepads)
                        {
                            if (pad.instanceId == ev.gaxis.which)
                            {
                                if (!pad.over50[axisIdx] && IsGamepadAxisOver50(axis, ev.gaxis.value))
                                {
                                    pad.over50[axisIdx] = true;
                                    g_lastUsedGamepadId = ev.gaxis.which;
                                    UpdateActivePadLocked();
                                }
                                else if (pad.over50[axisIdx] && IsGamepadAxisBelow40(axis, ev.gaxis.value))
                                {
                                    pad.over50[axisIdx] = false;
                                }
                                break;
                            }
                        }
                    }
                }
                break;
            default:
                break;
            }
        }
        {
            std::lock_guard<std::mutex> lock(g_padMutex);
            for (OpenGamepad &pad : g_openGamepads)
            {
                RefreshGamepadInputStateLocked(pad);
            }
        }
        g_sdlLastPoll = std::chrono::steady_clock::now();
        g_sdlHasPolled = true;
        checkF11FullscreenToggle(); // FIX-R1
        static bool s_fcRelMouse = false; // FEAT-KBM1
        const bool wantRel = (ps2xFreeCamWantsRelativeMouse() || ps2xKbmCaptured()) && !ps2xSdlImGuiWantsMouse(); // FEAT-KBM1
        if (wantRel != s_fcRelMouse && g_sdl.window) // FEAT-KBM1
        { // FEAT-KBM1
            SDL_SetWindowRelativeMouseMode(g_sdl.window, wantRel); // FEAT-KBM1
            s_fcRelMouse = wantRel; // FEAT-KBM1
            if (!wantRel) // FEAT-KBM1
                SDL_ShowCursor(); // FEAT-PICK FEAT-KBM1
        } // FEAT-KBM1
        if (ps2xFreeCamEnabled()) // FEAT-FREECAM
        {
            if (ps2xFreeCamActive() && !ps2xSdlImGuiWantsKeyboard())
            {
                const bool w = g_sdl.keys[SDL_SCANCODE_W].load(std::memory_order_relaxed);
                const bool s = g_sdl.keys[SDL_SCANCODE_S].load(std::memory_order_relaxed);
                const bool a = g_sdl.keys[SDL_SCANCODE_A].load(std::memory_order_relaxed);
                const bool d = g_sdl.keys[SDL_SCANCODE_D].load(std::memory_order_relaxed);
                const bool q = g_sdl.keys[SDL_SCANCODE_Q].load(std::memory_order_relaxed);
                const bool e = g_sdl.keys[SDL_SCANCODE_E].load(std::memory_order_relaxed);
                const bool sh = g_sdl.keys[SDL_SCANCODE_LSHIFT].load(std::memory_order_relaxed) ||
                                g_sdl.keys[SDL_SCANCODE_RSHIFT].load(std::memory_order_relaxed);
                ps2xFreeCamSetKeys(w, s, a, d, q, e, sh);
            }
            else
            {
                ps2xFreeCamSetKeys(false, false, false, false, false, false, false);
            }
            if (ps2xFreeCamActive() && !wantRel && !ps2xSdlImGuiWantsMouse() && g_sdl.window) // FEAT-PICK
            {
                const bool ctrl = (g_sdl.keys[SDL_SCANCODE_LCTRL].load(std::memory_order_relaxed) ||
                                   g_sdl.keys[SDL_SCANCODE_RCTRL].load(std::memory_order_relaxed)) &&
                                  !ps2xSdlImGuiWantsKeyboard(); // FEAT-MIST
                ps2xMistSetCtrl(ctrl); // FEAT-MIST
                const bool alt = (g_sdl.keys[SDL_SCANCODE_LALT].load(std::memory_order_relaxed) ||
                                  g_sdl.keys[SDL_SCANCODE_RALT].load(std::memory_order_relaxed)) &&
                                 !ps2xSdlImGuiWantsKeyboard(); // FEAT-COLOR
                ps2xMistSetAlt(alt); // FEAT-COLOR
                SDL_ShowCursor();
                const int32_t dstW = g_sdl.presentDstW.load(std::memory_order_relaxed);
                const int32_t dstH = g_sdl.presentDstH.load(std::memory_order_relaxed);
                const uint32_t swapW = g_sdl.presentSwapW.load(std::memory_order_relaxed);
                const uint32_t swapH = g_sdl.presentSwapH.load(std::memory_order_relaxed);
                int winW = 0, winH = 0;
                SDL_GetWindowSize(g_sdl.window, &winW, &winH);
                if (g_sdl.rdPresenting.load(std::memory_order_relaxed)) // FIX-PICKMAP
                {
                    if (winW > 0 && winH > 0)
                    {
                        float mx = 0.0f, my = 0.0f;
                        SDL_GetMouseState(&mx, &my);
                        const float u = mx / static_cast<float>(winW);
                        const float v = my / static_cast<float>(winH);
                        ps2xLampsSetPointer(u >= 0.0f && u <= 1.0f && v >= 0.0f && v <= 1.0f, u, v);
                    }
                    else
                    {
                        ps2xLampsSetPointer(false, 0.0f, 0.0f);
                    }
                }
                else if (dstW > 0 && dstH > 0 && winW > 0 && winH > 0 && swapW > 0 && swapH > 0)
                {
                    float mx = 0.0f, my = 0.0f;
                    SDL_GetMouseState(&mx, &my);
                    const float px = mx * (static_cast<float>(swapW) / static_cast<float>(winW));
                    const float py = my * (static_cast<float>(swapH) / static_cast<float>(winH));
                    const float u = (px - static_cast<float>(g_sdl.presentDstX.load(std::memory_order_relaxed))) / static_cast<float>(dstW);
                    const float v = (py - static_cast<float>(g_sdl.presentDstY.load(std::memory_order_relaxed))) / static_cast<float>(dstH);
                    ps2xLampsSetPointer(u >= 0.0f && u <= 1.0f && v >= 0.0f && v <= 1.0f, u, v);
                }
                else
                {
                    ps2xLampsSetPointer(false, 0.0f, 0.0f);
                }
            }
            else
            {
                ps2xLampsSetPointer(false, 0.0f, 0.0f);
            }
        }
    }

    // FIX-R1: toggle borderless fullscreen on F11 key edge
    void checkF11FullscreenToggle()
    {
        if (g_sdl.window && ps2xSdlKeyPressedEdge(SDL_SCANCODE_F11) && !ps2xSdlImGuiWantsKeyboard())
        {
            ps2xSdlSetFullscreen(!ps2xSdlGetFullscreen()); // FIX-P2
            g_sdl.prevKeys[SDL_SCANCODE_F11] = true;
        }
    }
} // namespace

bool ps2xSdlShouldClose()
{
    // DBG1: snapshot previous key states once per frame before polling new events.
    for (int i = 0; i < SDL_SCANCODE_COUNT; ++i)
    {
        g_sdl.prevKeys[i] = g_sdl.keys[i].load(std::memory_order_relaxed);
    }

    // FIX-RDG4Q: throttle SDL_PollEvent on the ~1 kHz main loop (matching PS2X_IDLE_POLL_MS).
    if (g_sdl.shouldClose)
        return true;

    static const int64_t s_pollUs = []() {
        const char *e = std::getenv("PS2X_SDL_POLL_MS");
        const long v = e ? std::atol(e) : 4;
        return static_cast<int64_t>(v < 0 ? 0 : v) * 1000;
    }();
    const auto now = std::chrono::steady_clock::now();
    if (g_sdlHasPolled &&
        std::chrono::duration_cast<std::chrono::microseconds>(now - g_sdlLastPoll).count() < s_pollUs)
    {
        return g_sdl.shouldClose;
    }
    pollSdlEventsNow();
    checkF11FullscreenToggle(); // FIX-R1
    return g_sdl.shouldClose;
}

void ps2xSdlForcePoll() // FIX-RDG4Q
{
    if (!ps2xSdlActive())
        return;
    pollSdlEventsNow();
}

void ps2xSdlUploadFrame(const uint8_t *rgba, uint32_t w, uint32_t h, uint32_t strideBytes)
{
    if (!ps2xSdlActive() || !rgba || w == 0 || h == 0)
    {
        return;
    }

    const uint32_t rowBytes = w * 4;
    const uint32_t srcStride = (strideBytes == 0) ? rowBytes : strideBytes;
    const VkDeviceSize totalBytes = static_cast<VkDeviceSize>(rowBytes) * h;

    if (!EnsureStagingBuffer(totalBytes))
    {
        return;
    }

    g_sdl.cpuFrame.resize(static_cast<size_t>(totalBytes));
    auto *dstStaging = static_cast<uint8_t *>(g_sdl.stagingMapped);
    if (srcStride == rowBytes)
    {
        std::memcpy(dstStaging, rgba, static_cast<size_t>(totalBytes));
        std::memcpy(g_sdl.cpuFrame.data(), rgba, static_cast<size_t>(totalBytes));
    }
    else
    {
        for (uint32_t y = 0; y < h; ++y)
        {
            const uint8_t *srcRow = rgba + static_cast<size_t>(y) * srcStride;
            std::memcpy(dstStaging + static_cast<size_t>(y) * rowBytes, srcRow, rowBytes);
            std::memcpy(g_sdl.cpuFrame.data() + static_cast<size_t>(y) * rowBytes, srcRow, rowBytes);
        }
    }

    g_sdl.frameW = w;
    g_sdl.frameH = h;
    g_sdl.hasFrame = true;
}

const uint8_t *ps2xSdlLastFrameRgba(uint32_t &w, uint32_t &h, uint32_t &strideBytes) // FXC1
{
    if (!ps2xSdlActive() || !g_sdl.hasFrame || g_sdl.cpuFrame.empty() || g_sdl.frameW == 0 || g_sdl.frameH == 0)
    {
        w = 0;
        h = 0;
        strideBytes = 0;
        return nullptr;
    }
    w = g_sdl.frameW;
    h = g_sdl.frameH;
    strideBytes = g_sdl.frameW * 4u;
    return g_sdl.cpuFrame.data();
}

void ps2xSdlSetPresentRegion(uint32_t w, uint32_t h) // FIX-R5
{
    g_sdl.validW = w;
    g_sdl.validH = h;
}

void ps2xSdlPresent()
{
    if (!ps2xSdlActive())
    {
        return;
    }
    g_sdl.rdPresenting.store(false, std::memory_order_relaxed); // FIX-PICKMAP

    if (g_sdl.framebufferResized || g_sdl.swapchainExtent.width == 0 || g_sdl.swapchainExtent.height == 0)
    {
        g_sdl.framebufferResized = false;
        std::string err;
        if (!RecreateSwapchain(err))
        {
            return;
        }
        if (g_sdl.swapchainExtent.width == 0 || g_sdl.swapchainExtent.height == 0)
        {
            return;
        }
    }

    const uint32_t frameIdx = g_sdl.frameInFlight;
    ps2xFsrVkMark("frame fence wait"); // FEAT-FSR2
    vkWaitForFences(g_sdl.device, 1, &g_sdl.inFlightFences[frameIdx], VK_TRUE, UINT64_MAX);
    ps2xFsrVkMark(nullptr); // FEAT-FSR2

    uint32_t imageIndex = 0;
    VkResult acqRes = AcquireSwapImage(g_sdl.imageAvailableSemaphores[frameIdx], &imageIndex); // FEAT-FSR2
    if (acqRes == VK_ERROR_OUT_OF_DATE_KHR)
    {
        g_sdl.framebufferResized = true;
        return;
    }
    if (acqRes != VK_SUCCESS && acqRes != VK_SUBOPTIMAL_KHR)
    {
        return;
    }

    const bool drawFrame = g_sdl.hasFrame && g_sdl.frameW > 0 && g_sdl.frameH > 0 &&
                           g_sdl.stagingBuffer != VK_NULL_HANDLE &&
                           EnsureSrcImage(g_sdl.frameW, g_sdl.frameH);

    vkResetFences(g_sdl.device, 1, &g_sdl.inFlightFences[frameIdx]);
    VkCommandBuffer cmd = g_sdl.commandBuffers[frameIdx];
    vkResetCommandBuffer(cmd, 0);

    VkCommandBufferBeginInfo bi{};
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    vkBeginCommandBuffer(cmd, &bi);

    VkImage swapImg = g_sdl.swapchainImages[imageIndex];

    if (!drawFrame)
    {
        ImageBarrier(cmd, swapImg,
                     VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                     VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

        VkRenderingAttachmentInfo colorAtt{};
        colorAtt.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        colorAtt.imageView = g_sdl.swapchainImageViews[imageIndex];
        colorAtt.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        colorAtt.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        colorAtt.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        colorAtt.clearValue.color.float32[0] = 0.0f;
        colorAtt.clearValue.color.float32[1] = 0.0f;
        colorAtt.clearValue.color.float32[2] = 0.0f;
        colorAtt.clearValue.color.float32[3] = 1.0f;

        VkRenderingInfo ri{};
        ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
        ri.renderArea = {{0, 0}, g_sdl.swapchainExtent};
        ri.layerCount = 1;
        ri.colorAttachmentCount = 1;
        ri.pColorAttachments = &colorAtt;

        vkCmdBeginRendering(cmd, &ri);
        vkCmdEndRendering(cmd);

#if defined(PS2X_HAS_IMGUI) // DBG1
        ImageBarrier(cmd, swapImg,
                     VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        ps2xSdlImGuiRecord(cmd, swapImg, g_sdl.swapchainImageViews[imageIndex],
                          g_sdl.swapchainExtent.width, g_sdl.swapchainExtent.height);
        PresentBarrier(cmd, swapImg, // FEAT-FSR2
                       VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
#else
        PresentBarrier(cmd, swapImg, // FEAT-FSR2
                       VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                       VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
#endif
    }
    else
    {
        ImageBarrier(cmd, g_sdl.srcImage,
                     VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);

        VkBufferImageCopy region{};
        region.bufferOffset = 0;
        region.bufferRowLength = 0;
        region.bufferImageHeight = 0;
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.imageOffset = {0, 0, 0};
        region.imageExtent = {g_sdl.frameW, g_sdl.frameH, 1};
        vkCmdCopyBufferToImage(cmd, g_sdl.stagingBuffer, g_sdl.srcImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

        ImageBarrier(cmd, g_sdl.srcImage,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);

        ImageBarrier(cmd, swapImg,
                     VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);

        VkClearColorValue black{};
        black.float32[3] = 1.0f;
        VkImageSubresourceRange clearRange{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdClearColorImage(cmd, swapImg, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &clearRange);

        const uint32_t cropW = (g_sdl.validW > 0) ? std::min(g_sdl.validW, g_sdl.frameW) : g_sdl.frameW; // FIX-R5
        const uint32_t cropH = (g_sdl.validH > 0) ? std::min(g_sdl.validH, g_sdl.frameH) : g_sdl.frameH; // FIX-R5
        const float srcWidth = static_cast<float>(std::max<uint32_t>(1u, cropW)); // FIX-R5
        const float srcHeight = static_cast<float>(std::max<uint32_t>(1u, cropH)); // FIX-R5
        const float screenWidth = static_cast<float>(g_sdl.swapchainExtent.width); // FIX-R5
        const float screenHeight = static_cast<float>(g_sdl.swapchainExtent.height); // FIX-R5

        // FIX-P2: read aspect mode every frame from ps2xGfxGetAspectMode()
        extern int ps2xGfxGetAspectMode();
        const int aspectMode = ps2xGfxGetAspectMode();
        float curAspect = 4.0f / 3.0f;
        if (aspectMode == 2)
            curAspect = 16.0f / 9.0f;
        else if (aspectMode == 3)
            curAspect = 1.6f;
        else if (aspectMode == 4)
            curAspect = 0.0f; // source region aspect
        else
            curAspect = 4.0f / 3.0f; // mode 0 and 1 => 4:3 box

        float dstWidth, dstHeight; // FIX-P2
        if (curAspect > 0.0f) // FIX-P2
        {
            dstWidth = std::min(screenWidth, screenHeight * curAspect);
            dstHeight = dstWidth / curAspect;
        }
        else // FIX-P2
        {
            const float scale = std::min(screenWidth / srcWidth, screenHeight / srcHeight);
            dstWidth = srcWidth * scale;
            dstHeight = srcHeight * scale;
        }
        const int32_t dstW = static_cast<int32_t>(dstWidth); // FIX-P2
        const int32_t dstH = static_cast<int32_t>(dstHeight); // FIX-P2
        const int32_t dstX = (static_cast<int32_t>(screenWidth) - dstW) / 2; // FIX-P2
        const int32_t dstY = (static_cast<int32_t>(screenHeight) - dstH) / 2; // FIX-P2
        g_sdl.presentDstX.store(dstX, std::memory_order_relaxed); // FEAT-PICK
        g_sdl.presentDstY.store(dstY, std::memory_order_relaxed); // FEAT-PICK
        g_sdl.presentDstW.store(dstW, std::memory_order_relaxed); // FEAT-PICK
        g_sdl.presentDstH.store(dstH, std::memory_order_relaxed); // FEAT-PICK
        g_sdl.presentSwapW.store(g_sdl.swapchainExtent.width, std::memory_order_relaxed); // FEAT-PICK
        g_sdl.presentSwapH.store(g_sdl.swapchainExtent.height, std::memory_order_relaxed); // FEAT-PICK

        VkImageBlit blit{};
        blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        blit.srcOffsets[0] = {0, 0, 0};
        blit.srcOffsets[1] = {static_cast<int32_t>(cropW), static_cast<int32_t>(cropH), 1}; // FIX-R5
        blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        blit.dstOffsets[0] = {dstX, dstY, 0};
        blit.dstOffsets[1] = {dstX + dstW, dstY + dstH, 1};
        vkCmdBlitImage(cmd,
                       g_sdl.srcImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       swapImg, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                       1, &blit, VK_FILTER_LINEAR);

#if defined(PS2X_HAS_IMGUI) // DBG1
        ps2xSdlImGuiRecord(cmd, swapImg, g_sdl.swapchainImageViews[imageIndex],
                          g_sdl.swapchainExtent.width, g_sdl.swapchainExtent.height);
#endif // DBG1

        PresentBarrier(cmd, swapImg, // FEAT-FSR2
                       VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    }

    vkEndCommandBuffer(cmd);

    VkSemaphoreSubmitInfo waitSem{};
    waitSem.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    waitSem.semaphore = g_sdl.imageAvailableSemaphores[frameIdx];
    waitSem.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;

    VkCommandBufferSubmitInfo cmdInfo{};
    cmdInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
    cmdInfo.commandBuffer = cmd;

    VkSemaphoreSubmitInfo sigSem{};
    sigSem.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    sigSem.semaphore = g_sdl.renderFinishedSemaphores[imageIndex];
    sigSem.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;

    VkSubmitInfo2 submitInfo{};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
    submitInfo.waitSemaphoreInfoCount = 1;
    submitInfo.pWaitSemaphoreInfos = &waitSem;
    submitInfo.commandBufferInfoCount = 1;
    submitInfo.pCommandBufferInfos = &cmdInfo;
    submitInfo.signalSemaphoreInfoCount = 1;
    submitInfo.pSignalSemaphoreInfos = &sigSem;

    if (vkQueueSubmit2(g_sdl.queue, 1, &submitInfo, g_sdl.inFlightFences[frameIdx]) != VK_SUCCESS)
    {
        return;
    }

    VkPresentInfoKHR presentInfo{};
    presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    presentInfo.waitSemaphoreCount = 1;
    presentInfo.pWaitSemaphores = &g_sdl.renderFinishedSemaphores[imageIndex];
    presentInfo.swapchainCount = 1;
    presentInfo.pSwapchains = &g_sdl.swapchain;
    presentInfo.pImageIndices = &imageIndex;

    VkResult presRes = PresentSwapImage(&presentInfo); // FEAT-FSR2
    if (presRes == VK_ERROR_OUT_OF_DATE_KHR || presRes == VK_SUBOPTIMAL_KHR || acqRes == VK_SUBOPTIMAL_KHR)
    {
        g_sdl.framebufferResized = true;
    }

    g_sdl.frameInFlight = (g_sdl.frameInFlight + 1) % kMaxFramesInFlight;
    ++g_sdl.presentCount;

    if (!g_sdl.shotDir.empty() && g_sdl.hasFrame && !g_sdl.cpuFrame.empty() &&
        (g_sdl.presentCount % g_sdl.shotEvery) == 0)
    {
        std::error_code ec;
        std::filesystem::create_directories(g_sdl.shotDir, ec);
        char fname[64];
        std::snprintf(fname, sizeof(fname), "f%06u.bmp", g_sdl.shotIndex++);
        std::filesystem::path outPath = std::filesystem::path(g_sdl.shotDir) / fname;
        WriteBmp24(outPath.string(), g_sdl.cpuFrame.data(), g_sdl.frameW, g_sdl.frameH);
    }
}

void ps2xSdlSetTitle(const char *t)
{
    if (g_sdl.window && t)
    {
        SDL_SetWindowTitle(g_sdl.window, t);
    }
}

void ps2xSdlShutdown()
{
    { // PROBE-AN1b
        if (g_an1)
        {
            ps2xAn1DumpAll();
            std::fflush(stderr);
        }
    } // PROBE-AN1b
    if (g_sdl.audioStream)
    {
        SDL_DestroyAudioStream(g_sdl.audioStream);
        g_sdl.audioStream = nullptr;
    }
    g_sdl.audioFill = nullptr;

    if (g_sdl.device != VK_NULL_HANDLE)
    {
        ps2xFsrVkReleaseFrameContext(); // FEAT-FSR2
        ps2xFsrVkWaitPresents();        // FEAT-FSR2
        vkDeviceWaitIdle(g_sdl.device);
#if defined(PS2X_HAS_IMGUI) // DBG1
        ps2xSdlImGuiShutdown();
#endif // DBG1
        DestroySrcImage();
        DestroyStagingBuffer();
        DestroySwapchain();
        ps2xFsrVkShutdown(); // FEAT-FSR2: before the device goes

        for (VkFence fence : g_sdl.inFlightFences)
        {
            if (fence != VK_NULL_HANDLE)
                vkDestroyFence(g_sdl.device, fence, nullptr);
        }
        g_sdl.inFlightFences.clear();

        for (VkSemaphore sem : g_sdl.imageAvailableSemaphores)
        {
            if (sem != VK_NULL_HANDLE)
                vkDestroySemaphore(g_sdl.device, sem, nullptr);
        }
        g_sdl.imageAvailableSemaphores.clear();

        if (g_sdl.commandPool != VK_NULL_HANDLE)
        {
            vkDestroyCommandPool(g_sdl.device, g_sdl.commandPool, nullptr);
            g_sdl.commandPool = VK_NULL_HANDLE;
        }

        vkDestroyDevice(g_sdl.device, nullptr);
        g_sdl.device = VK_NULL_HANDLE;
    }

    if (g_sdl.surface != VK_NULL_HANDLE && g_sdl.instance != VK_NULL_HANDLE)
    {
        SDL_Vulkan_DestroySurface(g_sdl.instance, g_sdl.surface, nullptr);
        g_sdl.surface = VK_NULL_HANDLE;
    }

    if (g_sdl.instance != VK_NULL_HANDLE)
    {
        // PROBE-RDG3B
        if (g_sdl.vkValMsgCount > 200)
        {
            std::printf("[vkval] total=%u suppressed=%u\n", g_sdl.vkValMsgCount, g_sdl.vkValMsgCount - 200);
        }
        if (g_sdl.debugMessenger != VK_NULL_HANDLE)
        {
            auto destroyDbg = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
                vkGetInstanceProcAddr(g_sdl.instance, "vkDestroyDebugUtilsMessengerEXT"));
            if (destroyDbg)
            {
                destroyDbg(g_sdl.instance, g_sdl.debugMessenger, nullptr);
            }
            g_sdl.debugMessenger = VK_NULL_HANDLE;
        }
        vkDestroyInstance(g_sdl.instance, nullptr);
        g_sdl.instance = VK_NULL_HANDLE;
    }

    CloseAllGamepads();

    if (g_sdl.window)
    {
        SDL_DestroyWindow(g_sdl.window);
        g_sdl.window = nullptr;
    }

    SDL_Quit();
    g_sdl.active = false;
    g_sdl.shouldClose = false;
    g_sdlHasPolled = false; // FIX-RDG4Q
    g_sdl.hasFrame = false;
    g_sdl.cpuFrame.clear();
}

bool ps2xSdlReadPad(uint16_t *btnsActiveLow, uint8_t *sticks)
{
    constexpr uint16_t PAD_LEFT = 0x0080u;
    constexpr uint16_t PAD_DOWN = 0x0040u;
    constexpr uint16_t PAD_RIGHT = 0x0020u;
    constexpr uint16_t PAD_UP = 0x0010u;
    constexpr uint16_t PAD_START = 0x0008u;
    constexpr uint16_t PAD_R3 = 0x0004u;
    constexpr uint16_t PAD_L3 = 0x0002u;
    constexpr uint16_t PAD_SELECT = 0x0001u;
    constexpr uint16_t PAD_SQUARE = 0x8000u;
    constexpr uint16_t PAD_CROSS = 0x4000u;
    constexpr uint16_t PAD_CIRCLE = 0x2000u;
    constexpr uint16_t PAD_TRIANGLE = 0x1000u;
    constexpr uint16_t PAD_R1 = 0x0800u;
    constexpr uint16_t PAD_L1 = 0x0400u;
    constexpr uint16_t PAD_R2 = 0x0200u;
    constexpr uint16_t PAD_L2 = 0x0100u;

    uint16_t btns = 0xFFFFu;
    uint8_t localSticks[4] = {0x80, 0x80, 0x80, 0x80};
    auto clearBit = [&btns](uint16_t mask)
    { btns &= ~mask; };

    {
        std::lock_guard<std::mutex> lock(g_padMutex);
        SDL_Gamepad *activeGp = nullptr;
        if (g_activeGamepadId != 0)
        {
            for (const OpenGamepad &pad : g_openGamepads)
            {
                if (pad.instanceId == g_activeGamepadId)
                {
                    activeGp = pad.gamepad;
                    break;
                }
            }
        }
        if (activeGp)
        {
            if (SDL_GetGamepadButton(activeGp, SDL_GAMEPAD_BUTTON_DPAD_UP))
                clearBit(PAD_UP);
            if (SDL_GetGamepadButton(activeGp, SDL_GAMEPAD_BUTTON_DPAD_DOWN))
                clearBit(PAD_DOWN);
            if (SDL_GetGamepadButton(activeGp, SDL_GAMEPAD_BUTTON_DPAD_LEFT))
                clearBit(PAD_LEFT);
            if (SDL_GetGamepadButton(activeGp, SDL_GAMEPAD_BUTTON_DPAD_RIGHT))
                clearBit(PAD_RIGHT);
            if (SDL_GetGamepadButton(activeGp, SDL_GAMEPAD_BUTTON_SOUTH))
                clearBit(PAD_CROSS);
            if (SDL_GetGamepadButton(activeGp, SDL_GAMEPAD_BUTTON_EAST))
                clearBit(PAD_CIRCLE);
            if (SDL_GetGamepadButton(activeGp, SDL_GAMEPAD_BUTTON_WEST))
                clearBit(PAD_SQUARE);
            if (SDL_GetGamepadButton(activeGp, SDL_GAMEPAD_BUTTON_NORTH))
                clearBit(PAD_TRIANGLE);
            if (SDL_GetGamepadButton(activeGp, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER))
                clearBit(PAD_L1);
            if (SDL_GetGamepadButton(activeGp, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER))
                clearBit(PAD_R1);
            if (SDL_GetGamepadAxis(activeGp, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 16383)
                clearBit(PAD_L2);
            if (SDL_GetGamepadAxis(activeGp, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 16383)
                clearBit(PAD_R2);
            if (SDL_GetGamepadButton(activeGp, SDL_GAMEPAD_BUTTON_START))
                clearBit(PAD_START);
            if (SDL_GetGamepadButton(activeGp, SDL_GAMEPAD_BUTTON_BACK))
                clearBit(PAD_SELECT);
            if (SDL_GetGamepadButton(activeGp, SDL_GAMEPAD_BUTTON_LEFT_STICK))
                clearBit(PAD_L3);
            if (SDL_GetGamepadButton(activeGp, SDL_GAMEPAD_BUTTON_RIGHT_STICK))
                clearBit(PAD_R3);

            auto normAxis = [](Sint16 raw) -> float
            {
                float f = static_cast<float>(raw) / 32767.0f;
                return std::clamp(f, -1.0f, 1.0f);
            };
            auto stick = [](float v) -> uint8_t
            {
                constexpr float kDead = 0.15f;
                if (v > -kDead && v < kDead)
                    return 128;
                const float s = (v > 0.0f ? v - kDead : v + kDead) / (1.0f - kDead);
                const float o = 128.0f + s * 127.0f;
                return static_cast<uint8_t>(o < 0.0f ? 0.0f : (o > 255.0f ? 255.0f : o));
            };

            localSticks[0] = stick(normAxis(SDL_GetGamepadAxis(activeGp, SDL_GAMEPAD_AXIS_RIGHTX)));
            localSticks[1] = stick(normAxis(SDL_GetGamepadAxis(activeGp, SDL_GAMEPAD_AXIS_RIGHTY)));
            localSticks[2] = stick(normAxis(SDL_GetGamepadAxis(activeGp, SDL_GAMEPAD_AXIS_LEFTX)));
            localSticks[3] = stick(normAxis(SDL_GetGamepadAxis(activeGp, SDL_GAMEPAD_AXIS_LEFTY)));
        }
    }

#if defined(PS2X_HAS_IMGUI) // DBG1
    const bool ignoreKeyboard = ps2xSdlImGuiWantsKeyboard();
#else
    const bool ignoreKeyboard = false;
#endif
    if (!ignoreKeyboard)
    {
        auto keyAxis = [](uint8_t &out, SDL_Scancode neg, SDL_Scancode pos)
        {
            if (g_sdl.keys[neg])
                out = 0;
            else if (g_sdl.keys[pos])
                out = 255;
        };
        keyAxis(localSticks[2], SDL_SCANCODE_A, SDL_SCANCODE_D);
        keyAxis(localSticks[3], SDL_SCANCODE_W, SDL_SCANCODE_S);
        keyAxis(localSticks[0], SDL_SCANCODE_J, SDL_SCANCODE_L);
        keyAxis(localSticks[1], SDL_SCANCODE_I, SDL_SCANCODE_K);

        if (g_sdl.keys[SDL_SCANCODE_UP])
            clearBit(PAD_UP);
        if (g_sdl.keys[SDL_SCANCODE_DOWN])
            clearBit(PAD_DOWN);
        if (g_sdl.keys[SDL_SCANCODE_LEFT])
            clearBit(PAD_LEFT);
        if (g_sdl.keys[SDL_SCANCODE_RIGHT])
            clearBit(PAD_RIGHT);
        if (g_sdl.keys[SDL_SCANCODE_X] || g_sdl.keys[SDL_SCANCODE_SPACE])
            clearBit(PAD_CROSS);
        if (g_sdl.keys[SDL_SCANCODE_C] || g_sdl.keys[SDL_SCANCODE_ESCAPE])
            clearBit(PAD_CIRCLE);
        if (g_sdl.keys[SDL_SCANCODE_Z] || g_sdl.keys[SDL_SCANCODE_KP_0])
            clearBit(PAD_SQUARE);
        if (g_sdl.keys[SDL_SCANCODE_V] || g_sdl.keys[SDL_SCANCODE_KP_1])
            clearBit(PAD_TRIANGLE);
        if (g_sdl.keys[SDL_SCANCODE_Q])
            clearBit(PAD_L1);
        if (g_sdl.keys[SDL_SCANCODE_E])
            clearBit(PAD_R1);
        if (g_sdl.keys[SDL_SCANCODE_LSHIFT])
            clearBit(PAD_L2);
        if (g_sdl.keys[SDL_SCANCODE_RSHIFT])
            clearBit(PAD_R2);
        if (g_sdl.keys[SDL_SCANCODE_RETURN])
            clearBit(PAD_START);
        if (g_sdl.keys[SDL_SCANCODE_TAB])
            clearBit(PAD_SELECT);
    }

    if (btnsActiveLow)
        *btnsActiveLow = btns;
    if (sticks)
        std::memcpy(sticks, localSticks, 4);
    return true;
}

void ps2xSdlGetGamepads(std::vector<std::string> &outIds,
                        std::vector<std::string> &outNames,
                        std::vector<std::string> &outTypes,
                        std::vector<uint8_t> &outActive,
                        std::vector<uint8_t> &outHasInput)
{
    outIds.clear();
    outNames.clear();
    outTypes.clear();
    outActive.clear();
    outHasInput.clear();

    std::lock_guard<std::mutex> lock(g_padMutex);
    outIds.reserve(g_openGamepads.size());
    outNames.reserve(g_openGamepads.size());
    outTypes.reserve(g_openGamepads.size());
    outActive.reserve(g_openGamepads.size());
    outHasInput.reserve(g_openGamepads.size());

    for (const OpenGamepad &pad : g_openGamepads)
    {
        outIds.push_back(pad.deviceId);
        outNames.push_back(pad.name);
        outTypes.push_back(pad.typeName);
        outActive.push_back(pad.instanceId == g_activeGamepadId ? 1u : 0u);
        outHasInput.push_back(pad.hasInput ? 1u : 0u);
    }
}

void ps2xSdlRefreshActivePad()
{
    std::lock_guard<std::mutex> lock(g_padMutex);
    UpdateActivePadLocked();
}

bool ps2xSdlAudioStart(void (*fill)(void *buffer, unsigned frames))
{
    if (!ps2xSdlActive() || !fill)
    {
        return false;
    }
    ps2xSdlAudioStop();

    g_sdl.audioFill = fill;
    SDL_AudioSpec spec{};
    spec.format = SDL_AUDIO_S16;
    spec.channels = 2;
    spec.freq = 48000;

    g_sdl.audioStream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, SdlAudioCallback, nullptr);
    if (!g_sdl.audioStream)
    {
        g_sdl.audioFill = nullptr;
        return false;
    }
    if (!SDL_ResumeAudioStreamDevice(g_sdl.audioStream))
    {
        SDL_DestroyAudioStream(g_sdl.audioStream);
        g_sdl.audioStream = nullptr;
        g_sdl.audioFill = nullptr;
        return false;
    }
    std::printf("[sdl] audio started\n");
    return true;
}

void ps2xSdlAudioStop()
{
    if (g_sdl.audioStream)
    {
        SDL_DestroyAudioStream(g_sdl.audioStream);
        g_sdl.audioStream = nullptr;
    }
    g_sdl.audioFill = nullptr;
}

// RDG2: Vulkan accessors and frame protocol for rd_gfx_vk.
VkInstance ps2xSdlVkInstance() { return g_sdl.instance; }
VkPhysicalDevice ps2xSdlVkPhysicalDevice() { return g_sdl.physicalDevice; }
VkDevice ps2xSdlVkDevice() { return g_sdl.device; }
bool ps2xSdlVkSamplerAnisotropy() { return g_sdl.samplerAnisotropy; } // FEAT-WATER4c
VkQueue ps2xSdlVkQueue() { return g_sdl.queue; }
uint32_t ps2xSdlVkQueueFamily() { return g_sdl.queueFamily; }
VkFormat ps2xSdlVkSwapFormat() { return g_sdl.swapchainFormat; }
uint32_t ps2xSdlVkFramesInFlight() { return kMaxFramesInFlight; }
double ps2xSdlVkLastBeginWaitMs() { return g_sdl.rdLastBeginWaitMs; } // PROBE-RDG4P
extern "C" void ps2xSdlLateProbeTake(int64_t *out5) // PROBE-T91
{
    out5[0] = s_sdlLateTicks.sdlPoll;
    out5[1] = s_sdlLateTicks.fenceWait;
    out5[2] = s_sdlLateTicks.swpAcq;
    out5[3] = s_sdlLateTicks.cmdSub;
    out5[4] = s_sdlLateTicks.presCall;
    s_sdlLateTicks = SdlLateTicksState{};
}

bool ps2xSdlVkBeginRdFrame(VkCommandBuffer *cb, VkImage *swapImage, uint32_t *w, uint32_t *h, uint32_t *frameIdx)
{
    ScopedBeginWaitQpc waitProbe; // PROBE-RDG4P
    if (!ps2xSdlActive())
    {
        return false;
    }

    if (g_sdl.framebufferResized || g_sdl.swapchainExtent.width == 0 || g_sdl.swapchainExtent.height == 0)
    {
        g_sdl.framebufferResized = false;
        std::string err;
        if (!RecreateSwapchain(err))
        {
            return false;
        }
        if (g_sdl.swapchainExtent.width == 0 || g_sdl.swapchainExtent.height == 0)
        {
            return false;
        }
    }

    const uint32_t curFrame = g_sdl.frameInFlight;
    g_sdl.rdPresenting.store(true, std::memory_order_relaxed); // FIX-PICKMAP
    ps2xFsrVkMark("frame fence wait"); // FEAT-FSR2
    {
        SdlLateScope lateFenceScope(s_sdlLateTicks.fenceWait, sdlPaceLogEnabled()); // PROBE-T91
        vkWaitForFences(g_sdl.device, 1, &g_sdl.inFlightFences[curFrame], VK_TRUE, UINT64_MAX);
    }
    ps2xFsrVkMark(nullptr); // FEAT-FSR2

    uint32_t imageIndex = 0;
    VkResult acqRes = VK_SUCCESS;
    {
        SdlLateScope lateAcqScope(s_sdlLateTicks.swpAcq, sdlPaceLogEnabled()); // PROBE-T91
        acqRes = AcquireSwapImage(g_sdl.imageAvailableSemaphores[curFrame], &imageIndex); // FEAT-FSR2
    }
    if (acqRes == VK_ERROR_OUT_OF_DATE_KHR)
    {
        g_sdl.framebufferResized = true;
        return false;
    }
    if (acqRes != VK_SUCCESS && acqRes != VK_SUBOPTIMAL_KHR)
    {
        return false;
    }

    vkResetFences(g_sdl.device, 1, &g_sdl.inFlightFences[curFrame]);
    VkCommandBuffer cmd = g_sdl.commandBuffers[curFrame];
    vkResetCommandBuffer(cmd, 0);

    VkCommandBufferBeginInfo bi{};
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    if (vkBeginCommandBuffer(cmd, &bi) != VK_SUCCESS)
    {
        return false;
    }

    g_sdl.rdImageIndex = imageIndex;
    g_sdl.rdSuboptimal = (acqRes == VK_SUBOPTIMAL_KHR);
    g_sdl.rdFrameOpen = true;

    if (cb)
        *cb = cmd;
    if (swapImage)
        *swapImage = g_sdl.swapchainImages[imageIndex];
    if (w)
        *w = g_sdl.swapchainExtent.width;
    if (h)
        *h = g_sdl.swapchainExtent.height;
    if (frameIdx)
        *frameIdx = curFrame;

    return true;
}

void ps2xSdlVkEndRdFrame()
{
    if (!ps2xSdlActive() || !g_sdl.rdFrameOpen)
    {
        return;
    }
    g_sdl.rdFrameOpen = false;

    const uint32_t curFrame = g_sdl.frameInFlight;
    const uint32_t imageIndex = g_sdl.rdImageIndex;
    VkCommandBuffer cmd = g_sdl.commandBuffers[curFrame];

    bool subOk = false;
    {
        SdlLateScope lateSubScope(s_sdlLateTicks.cmdSub, sdlPaceLogEnabled()); // PROBE-T91
        vkEndCommandBuffer(cmd);

        VkSemaphoreSubmitInfo waitSem{};
        waitSem.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
        waitSem.semaphore = g_sdl.imageAvailableSemaphores[curFrame];
        waitSem.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;

        VkCommandBufferSubmitInfo cmdInfo{};
        cmdInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
        cmdInfo.commandBuffer = cmd;

        VkSemaphoreSubmitInfo sigSem{};
        sigSem.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
        sigSem.semaphore = g_sdl.renderFinishedSemaphores[imageIndex];
        sigSem.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;

        VkSubmitInfo2 submitInfo{};
        submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
        submitInfo.waitSemaphoreInfoCount = 1;
        submitInfo.pWaitSemaphoreInfos = &waitSem;
        submitInfo.commandBufferInfoCount = 1;
        submitInfo.pCommandBufferInfos = &cmdInfo;
        submitInfo.signalSemaphoreInfoCount = 1;
        submitInfo.pSignalSemaphoreInfos = &sigSem;

        subOk = (vkQueueSubmit2(g_sdl.queue, 1, &submitInfo, g_sdl.inFlightFences[curFrame]) == VK_SUCCESS);
    }
    if (!subOk)
    {
        return;
    }

    VkPresentInfoKHR presentInfo{};
    presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    presentInfo.waitSemaphoreCount = 1;
    presentInfo.pWaitSemaphores = &g_sdl.renderFinishedSemaphores[imageIndex];
    presentInfo.swapchainCount = 1;
    presentInfo.pSwapchains = &g_sdl.swapchain;
    presentInfo.pImageIndices = &imageIndex;

    VkResult presRes = VK_SUCCESS;
    {
        SdlLateScope latePresScope(s_sdlLateTicks.presCall, sdlPaceLogEnabled()); // PROBE-T91
        presRes = PresentSwapImage(&presentInfo); // FEAT-FSR2
    }
    if (presRes == VK_ERROR_OUT_OF_DATE_KHR || presRes == VK_SUBOPTIMAL_KHR || g_sdl.rdSuboptimal)
    {
        g_sdl.framebufferResized = true;
    }

    g_sdl.frameInFlight = (g_sdl.frameInFlight + 1) % kMaxFramesInFlight;
    ++g_sdl.presentCount;
}

VkImageView ps2xSdlVkCurrentSwapView() // DBG1
{
    if (!g_sdl.rdFrameOpen || g_sdl.rdImageIndex >= g_sdl.swapchainImageViews.size())
        return VK_NULL_HANDLE;
    return g_sdl.swapchainImageViews[g_sdl.rdImageIndex];
}

#if defined(PS2X_HAS_IMGUI) // DBG1
bool ps2xSdlImGuiInit()
{
    if (!ps2xSdlActive())
        return false;
    if (g_sdl.imguiInitialized)
        return true;

    if (!ImGui::GetCurrentContext())
    {
        ImGui::CreateContext();
    }
    ImGuiIO &io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ImGui::StyleColorsDark();

    VkDescriptorPoolSize poolSize{};
    poolSize.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    poolSize.descriptorCount = 64;

    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    poolInfo.maxSets = 64;
    poolInfo.poolSizeCount = 1;
    poolInfo.pPoolSizes = &poolSize;

    if (vkCreateDescriptorPool(g_sdl.device, &poolInfo, nullptr, &g_sdl.imguiPool) != VK_SUCCESS)
    {
        g_sdl.imguiPool = VK_NULL_HANDLE;
        return false;
    }

    if (!ImGui_ImplSDL3_InitForVulkan(g_sdl.window))
    {
        vkDestroyDescriptorPool(g_sdl.device, g_sdl.imguiPool, nullptr);
        g_sdl.imguiPool = VK_NULL_HANDLE;
        return false;
    }

    const uint32_t imgCount = std::max<uint32_t>(2u, static_cast<uint32_t>(g_sdl.swapchainImages.size()));
    VkPipelineRenderingCreateInfoKHR prci{};
    prci.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO_KHR;
    prci.colorAttachmentCount = 1;
    prci.pColorAttachmentFormats = &g_sdl.swapchainFormat;

    ImGui_ImplVulkan_InitInfo initInfo{};
    initInfo.ApiVersion = VK_API_VERSION_1_3;
    initInfo.Instance = g_sdl.instance;
    initInfo.PhysicalDevice = g_sdl.physicalDevice;
    initInfo.Device = g_sdl.device;
    initInfo.QueueFamily = g_sdl.queueFamily;
    initInfo.Queue = g_sdl.queue;
    initInfo.DescriptorPool = g_sdl.imguiPool;
    initInfo.MinImageCount = imgCount;
    initInfo.ImageCount = imgCount;
    initInfo.UseDynamicRendering = true;
    initInfo.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
    initInfo.PipelineInfoMain.PipelineRenderingCreateInfo = prci;

    if (!ImGui_ImplVulkan_Init(&initInfo))
    {
        ImGui_ImplSDL3_Shutdown();
        vkDestroyDescriptorPool(g_sdl.device, g_sdl.imguiPool, nullptr);
        g_sdl.imguiPool = VK_NULL_HANDLE;
        return false;
    }

    // ImGui v1.92+ uses ImGuiBackendFlags_RendererHasTextures; font atlas textures are uploaded automatically.
    g_sdl.imguiInitialized = true;
    g_sdl.imguiDrawPending = false;
    return true;
}

void ps2xSdlImGuiNewFrame()
{
    if (!g_sdl.imguiInitialized)
        return;
    ImGui_ImplVulkan_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
}

void ps2xSdlImGuiEndFrame()
{
    if (!g_sdl.imguiInitialized)
        return;
    ImGui::Render();
    g_sdl.imguiDrawPending = true;
}

// Layout contract: expects swapImage in VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL on entry
// and transitions it back to VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL on exit.
bool ps2xSdlImGuiRecord(VkCommandBuffer cb, VkImage swapImage, VkImageView swapView, uint32_t w, uint32_t h)
{
    if (!g_sdl.imguiInitialized || !g_sdl.imguiDrawPending || cb == VK_NULL_HANDLE || swapImage == VK_NULL_HANDLE || w == 0 || h == 0)
    {
        g_sdl.imguiDrawPending = false;
        return false;
    }
    g_sdl.imguiDrawPending = false;

    if (swapView == VK_NULL_HANDLE)
    {
        swapView = ps2xSdlVkCurrentSwapView();
    }
    if (swapView == VK_NULL_HANDLE)
        return false;

    ImDrawData *drawData = ImGui::GetDrawData();
    if (!drawData || drawData->TotalVtxCount <= 0)
        return false;

    ImageBarrier(cb, swapImage,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                 VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

    VkRenderingAttachmentInfo colorAtt{};
    colorAtt.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colorAtt.imageView = swapView;
    colorAtt.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colorAtt.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    colorAtt.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

    VkRenderingInfo ri{};
    ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    ri.renderArea = {{0, 0}, {w, h}};
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &colorAtt;

    vkCmdBeginRendering(cb, &ri);
    ImGui_ImplVulkan_RenderDrawData(drawData, cb);
    vkCmdEndRendering(cb);

    ImageBarrier(cb, swapImage,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                 VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);

    return true;
}

void ps2xSdlImGuiShutdown()
{
    if (!g_sdl.imguiInitialized)
        return;
    if (g_sdl.device != VK_NULL_HANDLE)
    {
        vkDeviceWaitIdle(g_sdl.device);
    }
    ImGui_ImplVulkan_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    if (ImGui::GetCurrentContext())
    {
        ImGui::DestroyContext();
    }
    if (g_sdl.imguiPool != VK_NULL_HANDLE && g_sdl.device != VK_NULL_HANDLE)
    {
        vkDestroyDescriptorPool(g_sdl.device, g_sdl.imguiPool, nullptr);
        g_sdl.imguiPool = VK_NULL_HANDLE;
    }
    g_sdl.imguiInitialized = false;
    g_sdl.imguiDrawPending = false;
}

// ImGui's WantCapture flags keep their last value while no frames run, so they only count while the panel is open. // FIX-INP2
void ps2xSdlImGuiSetPanelOpen(bool open) // FIX-INP2: call on the thread that runs ImGui frames
{
    if (s_imguiPanelOpen.exchange(open) == open) // FIX-INP2
        return; // FIX-INP2
    if (open && g_sdl.imguiInitialized && ImGui::GetCurrentContext()) // FIX-INP2
    {
        ImGuiIO &io = ImGui::GetIO(); // FIX-INP2
        io.ClearEventsQueue(); // FIX-INP2: drop what was queued while closed
        io.ClearInputKeys();   // FIX-INP2
        io.ClearInputMouse();  // FIX-INP2
    }
    ps2xSafeLog("[input] settings panel %s\n", open ? "open" : "closed"); // FIX-INP2
}
bool ps2xSdlImGuiWantsKeyboard()
{
    if (!s_imguiPanelOpen.load()) // FIX-INP2
        return false;
    if (!g_sdl.imguiInitialized || !ImGui::GetCurrentContext())
        return false;
    return ImGui::GetIO().WantCaptureKeyboard;
}
bool ps2xSdlImGuiWantsMouse() // FEAT-FREECAM
{
    if (!s_imguiPanelOpen.load()) // FIX-INP2
        return false;
    if (!g_sdl.imguiInitialized || !ImGui::GetCurrentContext())
        return false;
    return ImGui::GetIO().WantCaptureMouse;
}
#else // FIX-DBG1C
bool ps2xSdlImGuiInit() { return false; }
void ps2xSdlImGuiNewFrame() {}
void ps2xSdlImGuiEndFrame() {}
void ps2xSdlImGuiShutdown() {}
void ps2xSdlImGuiSetPanelOpen(bool) {} // FIX-INP2
bool ps2xSdlImGuiWantsKeyboard() { return false; }
bool ps2xSdlImGuiWantsMouse() { return false; } // FEAT-FREECAM
#endif // DBG1

bool ps2xSdlKeyPressedEdge(int sdlScancode) // FIX-DBG1C
{
    if (sdlScancode < 0 || sdlScancode >= SDL_SCANCODE_COUNT)
        return false;
    return g_sdl.keys[sdlScancode].load(std::memory_order_relaxed) && !g_sdl.prevKeys[sdlScancode];
}

bool ps2xSdlGetFullscreen() // FIX-P2
{
    if (!g_sdl.window)
        return false;
    return (SDL_GetWindowFlags(g_sdl.window) & SDL_WINDOW_FULLSCREEN) != 0;
}

void ps2xSdlSetFullscreen(bool on) // FIX-P2
{
    if (!g_sdl.window)
        return;
    bool isFs = (SDL_GetWindowFlags(g_sdl.window) & SDL_WINDOW_FULLSCREEN) != 0;
    if (isFs != on)
    {
        SDL_SetWindowFullscreen(g_sdl.window, on);
        g_sdl.framebufferResized = true;
    }
}

int ps2xSdlGetPresentMode() // FIX-P2
{
    if (s_requestedPresentMode < 0)
        s_requestedPresentMode = parsePresentModeEnv();
    return s_actualPresentMode;
}

void ps2xSdlSetPresentMode(int mode) // FIX-P2
{
    if (mode < 0 || mode > 3)
        return;
    if (s_requestedPresentMode != mode)
    {
        s_requestedPresentMode = mode;
        g_sdl.framebufferResized = true;
    }
}

bool ps2xSdlPresentModeSupported(int mode) // FIX-P2
{
    if (mode == 0)
        return true;
    if (mode < 0 || mode > 3)
        return false;
    if (!g_sdl.physicalDevice || !g_sdl.surface)
        return false;
    uint32_t modeCount = 0;
    if (vkGetPhysicalDeviceSurfacePresentModesKHR(g_sdl.physicalDevice, g_sdl.surface, &modeCount, nullptr) != VK_SUCCESS || modeCount == 0)
        return false;
    std::vector<VkPresentModeKHR> modes(modeCount);
    if (vkGetPhysicalDeviceSurfacePresentModesKHR(g_sdl.physicalDevice, g_sdl.surface, &modeCount, modes.data()) != VK_SUCCESS)
        return false;
    VkPresentModeKHR target = modeToVkPresentMode(mode);
    for (VkPresentModeKHR m : modes)
    {
        if (m == target)
            return true;
    }
    return false;
}

void ps2xSdlGetWindowPixelSize(int *w, int *h) // FIX-P2
{
    int width = static_cast<int>(g_sdl.swapchainExtent.width);
    int height = static_cast<int>(g_sdl.swapchainExtent.height);
    if ((width <= 0 || height <= 0) && g_sdl.window)
    {
        SDL_GetWindowSizeInPixels(g_sdl.window, &width, &height);
    }
    if (w)
        *w = width;
    if (h)
        *h = height;
}

#endif // PS2X_HAS_SDL3
