#include <functional>
#include <atomic>
#include <intrin.h> // PROBE-STALL1
extern std::atomic<uint64_t> g_stallTicks[8]; // PROBE-STALL1
std::atomic<uint16_t> g_hostPadButtons{0};
extern bool g_ps2Ft2On; extern "C" void ps2_ft2_ev(uint32_t type, uint64_t arg); // PROBE-FT2
#ifdef _WIN32
#include <io.h>
#endif
#include "render/rd_enhance.h" // FEAT-ENH3
#include "render/rd_scenery.h" // FEAT-SCN1
#include "render/rd_bounce.h" // FEAT-BOUNCE
#include "render/rd_emitters.h" // FEAT-T115b
#include "dev/free_cam.h" // FEAT-FREECAM
#include "platform/ps2x_discord.h" // FEAT-DRP
#include "ps2_runtime.h"
void ps2xAn1DumpAll(); // PROBE-AN1c
extern void ps2xEeGfxDecompInstall(PS2Runtime &); // DECOMP-BM
extern void ps2xNativeModelInstall(PS2Runtime &); // NATIVE-SKIN1B
extern void ps2xDevConsoleInstall(PS2Runtime &); // FEAT-DF
extern bool ps2xRdViewOn(); // FEAT-RD1
extern bool ps2xRdActive(); // FEAT-RD49
extern bool ps2xRdTakeoverOn(); // FEAT-RD12
extern bool ps2xRdDraw(float x, float y, float w, float h); // FEAT-RD1
extern void ps2xRdTexTickClassicFrame(); // FIX-MEM1b
extern bool ps2xRdInterpActive(); // FEAT-FG4
extern void ps2xRdInterpSetT(float t); // FEAT-FG4
extern bool ps2xRdInterpCanExtraPresent(const char **reasonOut); // FEAT-FG4
extern void ps2xRdFg4TakeUploadStats(double *msOut, uint64_t *vertsOut); // FIX-FG4c
extern bool ps2xRdFg10ReplayAvailable(); // FIX-FG10b
extern void ps2xRdFg10SetPrevOverrunSkipped(bool skipped); // FIX-FG10c
extern bool ps2xRdFg10LastExtraReplayed(); // FIX-FG10b
extern "C" void ps2xRdPace2Take(int64_t *out6); // PROBE-PACE2
extern "C" __declspec(dllimport) void __stdcall glReadPixels(int, int, int, int, unsigned int, unsigned int, void *); // PROBE-RD35
extern void ps2xRdSetPresentSize(uint32_t w, uint32_t h); // FEAT-RD8
extern void ps2xRdGetPresentSize(uint32_t &w, uint32_t &h); // FEAT-RD12
extern std::atomic<bool> g_rdFrameIsClassic; // FEAT-RD18
extern std::atomic<bool> g_rdFrameIsFx; // FXC1
extern bool ps2xRdGetPrevFrame(uint32_t &texId, int &w, int &h); // FXC1
extern void ps2xPadMarker(); // PROBE-MK
extern bool ps2xIpuIdecJob(uint8_t *rdram, uint32_t jobAddr);
extern std::atomic<int> g_mcPendingChoice; // FEAT-DE
void ps2xDevToggleMcChoice(); // FIX-DK
extern void ps2xMcInit(); // FEAT-DE
extern float ps2xLevelHoldOverlayAlpha(); // FEAT-T108
extern bool ps2xLoadScreenActive();     // FEAT-LS2 (dev/loading_screen.cpp)
extern int ps2xLoadScreenPresentKind(); // FEAT-LS2: 0 none, 1 cover alone, 2 redraw the game picture
extern void ps2xLoadScreenNoteFrame();  // FEAT-LS2
extern void ps2xLoadScreenGapClock(bool hasNewFrame); // FEAT-LS4
extern "C" bool ps2_gt_enabled(); // PROBE-GT
extern "C" void ps2_gt_count(int what, uint64_t n); // PROBE-GT
extern "C" void ps2_gt_take_counts(uint64_t *out); // PROBE-GT
extern "C" void ps2_gt_vk_take(double *outFrameAvg, double *outFrameMax, double *outPresAvg, double *outPresMax, double *outFenceMs, bool *outTsOk, double *outTsPeriodNs); // PROBE-GT
#if defined(PS2X_HAS_SDL3) // SDL-FE
#include "render/rd_gfx_vk.h" // RDG3
extern bool ps2xSdlWanted();
extern bool ps2xSdlInit(const char *title, int w, int h);
extern bool ps2xSdlActive();
extern bool ps2xSdlShouldClose();
extern void ps2xSdlForcePoll(); // FIX-RDG4Q
extern void ps2xSdlUploadFrame(const uint8_t *rgba, uint32_t w, uint32_t h, uint32_t strideBytes);
extern void ps2xSdlSetPresentRegion(uint32_t w, uint32_t h); // FIX-R5
extern void ps2xSdlPresent();
extern const uint8_t *ps2xSdlLastFrameRgba(uint32_t &w, uint32_t &h, uint32_t &strideBytes); // FXC1
extern void ps2xSdlSetTitle(const char *t);
extern void ps2xSdlShutdown();
extern int ps2xSdlGetPresentMode(); // FEAT-FG4

// PROBE-V3B: Pause composite timing probe
namespace probe_v3b
{
    extern uint32_t n;
    extern double aSum, aMax;
    extern double bSum, bMax;
    extern double cSum, cMax;
    extern double dSum, dMax;
    extern double eSum, eMax;
    extern double fSum, fMax;
    extern uint32_t waits;
    extern double waitMs;
    extern uint32_t allocs;
} // PROBE-V3B
#else
inline bool ps2xSdlWanted() { return false; }
inline bool ps2xSdlInit(const char *, int, int) { return false; }
inline bool ps2xSdlActive() { return false; }
inline bool ps2xSdlShouldClose() { return false; }
inline void ps2xSdlForcePoll() {} // FIX-RDG4Q
inline void ps2xSdlUploadFrame(const uint8_t *, uint32_t, uint32_t, uint32_t) {}
inline void ps2xSdlSetPresentRegion(uint32_t, uint32_t) {} // FIX-R5
inline void ps2xSdlPresent() {}
inline const uint8_t *ps2xSdlLastFrameRgba(uint32_t &, uint32_t &, uint32_t &) { return nullptr; } // FXC1
inline void ps2xSdlSetTitle(const char *) {}
inline void ps2xSdlShutdown() {}
inline int ps2xSdlGetPresentMode() { return 0; } // FEAT-FG4
#endif
#include "probe_ae.h"
#include "probe_ae.cpp"
#include "diag/DiagSampler.h"
std::atomic<uint32_t> g_diagMscalCount{0};
std::atomic<uint32_t> g_diagGifPacketCount{0};
// PERF-HN: async VIF1 worker glue (see ps2_memory.cpp)
std::function<uint32_t()> g_vif1FbrstProvider;
std::function<void()> g_vif1ApplyVpuStat;
thread_local uint32_t g_vif1JobFbrst = ~0u;
std::atomic<uint32_t> g_vifVpuStatBits{~0u};

extern "C" {
void push_trace(const char* msg) { (void)msg; }
void dump_trace() {}
}
#include "ps2_log.h"

namespace ps2x::audio
{
    // PERF-AU2: Host SPU2 audio stream lifecycle (header-rule safe).
    void startSpu2Output();
    void stopSpu2Output();
}

#if AGRESSIVE_LOGS
namespace {
    struct Ps2LogDisabler {
        Ps2LogDisabler() {
            if (!std::getenv("PS2X_TRACE_LOG")) {
                ps2_log::log_stream().setstate(std::ios_base::badbit | std::ios_base::failbit);
            }
        }
    } s_ps2LogDisabler;
}
#endif
#include "ps2_stubs.h"
#include "ps2_syscalls.h"
#include "game_overrides.h"
#include "ps2_runtime_macros.h"
#include "runtime/gs/gs_frontend.h"
#include "runtime/ee_scheduler.h"
#include "ThreadNaming.h"
#include "Kernel/Stubs/Audio.h"
#include "Kernel/Stubs/GS.h"
#include "Kernel/Stubs/MPEG.h"
#include "Kernel/Stubs/IsoDisc.h"
#include "Stubs/CD.h"
#include "ps2_host_backend.h"
#include "rlgl.h" // FEAT-RD1
#include "ps2_iop_host.h"
#include "ps2x/iop/iop_subsystem.h"

#include <iostream>
#include <stdexcept>
#include <fstream>
#include <filesystem>
#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <chrono>
#include <atomic>
#include <thread>
#include <unordered_map>
#include <sstream>
#include <mutex>
#include <condition_variable> // FEAT-FT3
#include <set>
#include <map>
#include <cstdarg>
#include <cmath>
extern "C" uint32_t ps2_getDuDecodesSinceLast();
extern "C" void ps2_onDuPresent();
#ifdef _WIN32
// FEAT-BGWIN: manual decl, windows.h clashes with raylib names
extern "C" __declspec(dllimport) int __stdcall SetWindowPos(void *hWnd, void *hWndInsertAfter, int X, int Y, int cx, int cy, unsigned int uFlags);
static inline int ps2x_bgSetWindowPos(void *h, void *after, int x, int y, int cx, int cy, unsigned int f) { return SetWindowPos(h, after, x, y, cx, cy, f); } // FEAT-BGWIN
extern "C" __declspec(dllimport) int __stdcall QueryPerformanceCounter(long long *lpPerformanceCount); // FEAT-FT3
extern "C" __declspec(dllimport) int __stdcall QueryPerformanceFrequency(long long *lpFrequency); // FEAT-FT3
extern "C" __declspec(dllimport) unsigned long __stdcall GetCurrentProcessId(void); // FEAT-FT3
extern "C" __declspec(dllimport) short __stdcall GetAsyncKeyState(int vKey); // PROBE-AN1c
extern "C" __declspec(dllimport) void *__stdcall CreateWaitableTimerExW(void *lpTimerAttributes, const wchar_t *lpTimerName, unsigned long dwFlags, unsigned long dwDesiredAccess); // FIX-PACE1
extern "C" __declspec(dllimport) int __stdcall SetWaitableTimer(void *hTimer, const long long *lpDueTime, long lPeriod, void *pfnCompletionRoutine, void *lpArgToCompletionRoutine, int fResume); // FIX-PACE1
extern "C" __declspec(dllimport) unsigned long __stdcall WaitForSingleObject(void *hHandle, unsigned long dwMilliseconds); // FIX-PACE1
extern "C" __declspec(dllimport) void __stdcall Sleep(unsigned long dwMilliseconds); // FIX-PACE1
extern "C" __declspec(dllimport) unsigned int __stdcall timeBeginPeriod(unsigned int uPeriod); // FIX-V3F
extern "C" __declspec(dllimport) void *__stdcall GetDC(void *hWnd); // FEAT-FG4
extern "C" __declspec(dllimport) int __stdcall ReleaseDC(void *hWnd, void *hDC); // FEAT-FG4
extern "C" __declspec(dllimport) int __stdcall GetDeviceCaps(void *hdc, int index); // FEAT-FG4
#endif

// FIX-PACE1 / FIX-PACE4: swap-time frame pacing & telemetry helpers
static inline bool isPaceEnabled()
{
    static const bool s_pace = []() {
        const char *e = std::getenv("PS2X_PACE");
        return !(e && e[0] == '0'); // FIX-PACE4: default ON unless '0'
    }();
    return s_pace;
}

static inline double getPaceHz()
{
    static const double s_hz = []() {
        const char *e = std::getenv("PS2X_PACE_HZ");
        if (!e || !*e) return 60.0;
        const double v = std::atof(e);
        return (v > 1.0 && v <= 1000.0) ? v : 60.0;
    }();
    return s_hz;
}

static inline bool isPaceLogEnabled()
{
    static const bool s_log = []() {
        const char *e = std::getenv("PS2X_PACE_LOG"); // FIX-PACE4: telemetry stays default off
        return e && e[0] == '1';
    }();
    return s_log;
}

static inline bool isPaceNowaitEnabled() // PROBE-PACE5
{
    static const bool s_nowait = []() {
        const char *e = std::getenv("PS2X_PACE_NOWAIT");
        return e && e[0] == '1';
    }();
    return s_nowait;
}

static inline int getPaceRlFps() // PROBE-PACE5
{
    static const int s_rlfps = []() {
        const char *e = std::getenv("PS2X_PACE_RLFPS");
        if (!e || !*e) return 0;
        const int v = std::atoi(e);
        return (v > 0) ? v : 0;
    }();
    return s_rlfps;
}

static inline bool isPaceYieldEnabled() // PROBE-PACE5
{
    static const bool s_yield = []() {
        const char *e = std::getenv("PS2X_PACE_YIELD");
        return e && e[0] == '1';
    }();
    return s_yield;
}

static inline int64_t paceQpcNow()
{
#ifdef _WIN32
    long long t = 0;
    QueryPerformanceCounter(&t);
    return static_cast<int64_t>(t);
#else
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
#endif
}

static inline int64_t paceQpcFreq()
{
    static const int64_t s_freq = []() -> int64_t {
#ifdef _WIN32
        long long f = 0;
        QueryPerformanceFrequency(&f);
        return (f > 0) ? static_cast<int64_t>(f) : 10000000LL;
#else
        return 1000000000LL;
#endif
    }();
    return s_freq;
}

// PROBE-PACE2
static inline bool isPace2Enabled()
{
    static const bool s_on = []() {
        const char *e = std::getenv("PS2X_PACE_LOG");
        return e && e[0] == '1';
    }();
    return s_on;
}

struct Pace2Scope
{
    int64_t *dst;
    int64_t t0;
    explicit Pace2Scope(int64_t &target, bool on) : dst(on ? &target : nullptr), t0(on ? paceQpcNow() : 0) {}
    ~Pace2Scope()
    {
        if (dst)
            *dst += (paceQpcNow() - t0);
    }
    Pace2Scope(const Pace2Scope &) = delete;
    Pace2Scope &operator=(const Pace2Scope &) = delete;
};

// FIX-V3F: SDL branch frame pacer
extern void ps2xSafeLog(const char *fmt, ...);
extern std::atomic<int> g_ps2xPause;
#if defined(_WIN32) || defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
#include <immintrin.h>
#endif

static int64_t s_sdlNextSwapQpc = 0;
static int64_t s_sdlPrevSwapStampQpc = 0;
static int64_t s_sdlPaceLogLastQpc = 0;
static std::vector<double> s_sdlPaceSwapMs;
static std::vector<double> s_sdlPaceDrawMs;
static double s_sdlPaceWaitSumMs = 0.0;
static uint32_t s_sdlPaceWaitCount = 0;
static uint32_t s_sdlPaceResyncs = 0;
static uint32_t s_sdlPaceLate2ms = 0;
static int64_t s_sdlPrevNextSwapQpc = 0;
static int64_t s_sdlPeriodTicks = 0;
static int64_t s_sdlMinAdvanceTicks = 0;
static bool s_sdlSkipPace = false;
static bool s_sdlHasNewFrame = false;
static int64_t s_sdlLateReqWaitTicks = 0; // PROBE-T91
static int64_t s_sdlLateActWaitTicks = 0; // PROBE-T91
static std::atomic<uint64_t> s_lateGameFrames{0}; // PROBE-T91

static inline void paceBeforeSwapSdl(bool hasNewFrame, int64_t presT0Qpc)
{
    const bool paceOn = isPaceEnabled();
    const bool paceLogOn = isPaceLogEnabled();
    const bool isPaused = (g_ps2xPause.load(std::memory_order_relaxed) != 0);
    const bool skipPace = isPaused;
    s_sdlSkipPace = skipPace;
    s_sdlHasNewFrame = hasNewFrame;

    const int64_t qpcFreq = (paceOn || paceLogOn) ? paceQpcFreq() : 0;
    const int64_t periodTicks = paceOn ? static_cast<int64_t>(std::llround(static_cast<double>(qpcFreq) / getPaceHz())) : 0;
    const int64_t minAdvanceTicks = paceOn ? static_cast<int64_t>(std::llround(0.7 * static_cast<double>(qpcFreq) / getPaceHz())) : 0;
    s_sdlPeriodTicks = periodTicks;
    s_sdlMinAdvanceTicks = minAdvanceTicks;

    int64_t prevNextSwapQpc = 0;
    bool resyncedThisFrame = false;
    double waitMsThisFrame = 0.0;
    s_sdlLateReqWaitTicks = 0; // PROBE-T91
    s_sdlLateActWaitTicks = 0; // PROBE-T91

    if (paceOn && !skipPace && hasNewFrame)
    {
        const bool paceNowait = isPaceNowaitEnabled();
        const bool paceYield = isPaceYieldEnabled();
        bool didWait = false;
        int64_t nowQpc = paceQpcNow();
        if (s_sdlNextSwapQpc == 0)
        {
            s_sdlNextSwapQpc = nowQpc;
        }
        else if (nowQpc > s_sdlNextSwapQpc + periodTicks)
        {
            s_sdlNextSwapQpc = nowQpc;
            ++s_sdlPaceResyncs;
            resyncedThisFrame = true;
        }
        else if (nowQpc < s_sdlNextSwapQpc)
        {
            if ((s_sdlNextSwapQpc - nowQpc) > periodTicks)
                s_sdlNextSwapQpc = nowQpc + periodTicks;
            if (!paceNowait)
            {
                didWait = true;
                s_sdlLateReqWaitTicks = s_sdlNextSwapQpc - nowQpc; // PROBE-T91
                const int64_t waitStartQpc = nowQpc;
                const int64_t coarseMarginTicks = qpcFreq / 1000;
                const int64_t coarseTargetQpc = s_sdlNextSwapQpc - coarseMarginTicks;
                if (nowQpc < coarseTargetQpc)
                {
#ifdef _WIN32
                    static void *s_hiResTimer = []() -> void * {
                        void *h = CreateWaitableTimerExW(nullptr, nullptr, 0x2u, 0x1F0003u);
                        if (!h)
                            timeBeginPeriod(1);
                        return h;
                    }();
                    if (s_hiResTimer)
                    {
                        const double remSec = static_cast<double>(coarseTargetQpc - nowQpc) / static_cast<double>(qpcFreq);
                        long long due100ns = -static_cast<long long>(remSec * 10000000.0);
                        const unsigned long maxWaitMs = static_cast<unsigned long>((periodTicks * 1000LL) / qpcFreq) + 2ul;
                        if (due100ns < 0 && SetWaitableTimer(s_hiResTimer, &due100ns, 0, nullptr, nullptr, 0))
                            WaitForSingleObject(s_hiResTimer, maxWaitMs);
                    }
                    else
                    {
                        const unsigned long ms = static_cast<unsigned long>((coarseTargetQpc - nowQpc) * 1000LL / qpcFreq);
                        if (ms > 0)
                            Sleep(ms);
                    }
#else
                    const auto targetTp = std::chrono::steady_clock::time_point(std::chrono::nanoseconds(coarseTargetQpc));
                    std::this_thread::sleep_until(targetTp);
#endif
                }
                while (paceQpcNow() < s_sdlNextSwapQpc && (paceQpcNow() - waitStartQpc) < periodTicks)
                {
#if defined(_WIN32) || defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
                    _mm_pause();
#else
                    std::this_thread::yield();
#endif
                }
                const int64_t waitEndQpc = paceQpcNow(); // PROBE-T91
                s_sdlLateActWaitTicks = waitEndQpc - waitStartQpc; // PROBE-T91
                waitMsThisFrame = static_cast<double>(waitEndQpc - waitStartQpc) * 1000.0 / static_cast<double>(qpcFreq);
            }
        }
        if (paceYield && !didWait)
        {
#ifdef _WIN32
            Sleep(1);
#else
            std::this_thread::yield();
#endif
        }
        prevNextSwapQpc = s_sdlNextSwapQpc;
    }
    s_sdlPrevNextSwapQpc = prevNextSwapQpc;

    if (paceLogOn)
    {
        const int64_t swapStampQpc = paceQpcNow();
        if (s_sdlPaceLogLastQpc == 0)
            s_sdlPaceLogLastQpc = swapStampQpc;
        if (s_sdlPrevSwapStampQpc != 0)
        {
            const int64_t diffTicks = swapStampQpc - s_sdlPrevSwapStampQpc;
            if (diffTicks > 0 && diffTicks <= qpcFreq)
                s_sdlPaceSwapMs.push_back(static_cast<double>(diffTicks) * 1000.0 / static_cast<double>(qpcFreq));
        }
        s_sdlPrevSwapStampQpc = swapStampQpc;
        const double drawMs = static_cast<double>(swapStampQpc - presT0Qpc) * 1000.0 / static_cast<double>(qpcFreq) - waitMsThisFrame;
        s_sdlPaceDrawMs.push_back(drawMs > 0.0 ? drawMs : 0.0);
        s_sdlPaceWaitSumMs += waitMsThisFrame;
        ++s_sdlPaceWaitCount;
        if (paceOn && !skipPace && hasNewFrame && !resyncedThisFrame && prevNextSwapQpc != 0)
        {
            const int64_t lateTicks = swapStampQpc - prevNextSwapQpc;
            if (lateTicks > (2 * qpcFreq / 1000))
                ++s_sdlPaceLate2ms;
        }
        if ((swapStampQpc - s_sdlPaceLogLastQpc) >= (5 * qpcFreq) && !s_sdlPaceSwapMs.empty())
        {
            std::vector<double> sv(s_sdlPaceSwapMs);
            std::sort(sv.begin(), sv.end());
            const auto sat = [&](double q) { return sv[std::min<size_t>(sv.size() - 1, static_cast<size_t>(q * static_cast<double>(sv.size())))]; };
            double sum = 0.0;
            for (double x : sv) sum += x;
            const double mean = sum / static_cast<double>(sv.size());
            double var = 0.0;
            for (double x : sv) { const double d = x - mean; var += d * d; }
            const double stdev = std::sqrt(var / static_cast<double>(sv.size()));
            std::vector<double> dv(s_sdlPaceDrawMs);
            std::sort(dv.begin(), dv.end());
            const auto dat = [&](double q) { return dv[std::min<size_t>(dv.size() - 1, static_cast<size_t>(q * static_cast<double>(dv.size())))]; };
            const double waitAvg = s_sdlPaceWaitCount ? (s_sdlPaceWaitSumMs / static_cast<double>(s_sdlPaceWaitCount)) : 0.0;
            ps2xSafeLog("[pace] n=%u swap p50=%.2f p95=%.2f p99=%.2f max=%.2f ms stdev=%.2f | draw p50=%.2f p95=%.2f max=%.2f | waitAvg=%.2f resyncs=%u late>2ms=%u pace=%d\n",
                        static_cast<unsigned>(sv.size()), sat(0.50), sat(0.95), sat(0.99), sv.back(), stdev,
                        dat(0.50), dat(0.95), dv.back(), waitAvg, s_sdlPaceResyncs, s_sdlPaceLate2ms, paceOn ? 1 : 0);
            s_sdlPaceSwapMs.clear();
            s_sdlPaceDrawMs.clear();
            s_sdlPaceWaitSumMs = 0.0;
            s_sdlPaceWaitCount = 0;
            s_sdlPaceResyncs = 0;
            s_sdlPaceLate2ms = 0;
            s_sdlPaceLogLastQpc = swapStampQpc;
        }
    }
}

// FEAT-FG4: display-rate pacing helpers for interpolation
static inline uint32_t fg4GetRate()
{
    static const uint32_t s_rate = []() -> uint32_t {
        const char *e = std::getenv("PS2X_RD_INTERP_RATE");
        if (!e || !*e) return 2u;
        const int v = std::atoi(e);
        if (v < 2) return 2u;
        if (v > 4) return 4u;
        return static_cast<uint32_t>(v);
    }();
    return s_rate;
}

static inline int fg4GetDisplayHz()
{
#ifdef _WIN32
    void *hdc = GetDC(nullptr);
    if (hdc)
    {
        const int hz = GetDeviceCaps(hdc, 116); // VREFRESH
        ReleaseDC(nullptr, hdc);
        if (hz > 1)
            return hz;
    }
#endif
    return 60;
}

template <typename EarlyFn>
static inline bool fg4WaitUntilQpc(int64_t targetQpc, int64_t maxWaitTicks, int64_t qpcFreq, EarlyFn &&earlyArrived,
                                   int64_t *waitTicksOut = nullptr, int64_t *spinTicksOut = nullptr) // FIX-FG4c
{
    const int64_t entryQpc = paceQpcNow(); // FIX-FG4c
    int64_t nowQpc = entryQpc;
    if (nowQpc >= targetQpc)
    {
        if (waitTicksOut) *waitTicksOut = 0; // FIX-FG4c
        if (spinTicksOut) *spinTicksOut = 0; // FIX-FG4c
        return true;
    }
    const int64_t startQpc = nowQpc;
    const int64_t coarseMarginTicks = (qpcFreq * 7) / 10000; // FIX-FG4c: ~0.7 ms before target
    const int64_t maxSpinTicks = std::max<int64_t>(1, qpcFreq / 1000); // FIX-FG4c: never spin > 1 ms per wait
    const int64_t coarseTargetQpc = targetQpc - coarseMarginTicks;
    if (nowQpc < coarseTargetQpc && !earlyArrived())
    {
#ifdef _WIN32
        static void *s_fg4Timer = []() -> void * {
            void *h = CreateWaitableTimerExW(nullptr, nullptr, 0x2u, 0x1F0003u);
            if (!h)
                timeBeginPeriod(1);
            return h;
        }();
        const int64_t remTicks = std::min(coarseTargetQpc - nowQpc, maxWaitTicks);
        if (s_fg4Timer)
        {
            const double remSec = static_cast<double>(remTicks) / static_cast<double>(qpcFreq);
            long long due100ns = -static_cast<long long>(remSec * 10000000.0);
            const unsigned long maxWaitMs = static_cast<unsigned long>((maxWaitTicks * 1000LL) / qpcFreq) + 2ul;
            if (due100ns < 0 && SetWaitableTimer(s_fg4Timer, &due100ns, 0, nullptr, nullptr, 0))
                WaitForSingleObject(s_fg4Timer, maxWaitMs);
        }
        else
        {
            const unsigned long ms = static_cast<unsigned long>(remTicks * 1000LL / qpcFreq);
            if (ms > 0)
                Sleep(ms);
        }
#else
        const int64_t remTicks = std::min(coarseTargetQpc - nowQpc, maxWaitTicks); // FIX-FG4c
        const long long remNs = static_cast<long long>((static_cast<double>(remTicks) / static_cast<double>(qpcFreq)) * 1000000000.0); // FIX-FG4c
        if (remNs > 0) // FIX-FG4c
            std::this_thread::sleep_for(std::chrono::nanoseconds(remNs)); // FIX-FG4c
#endif
    }
    const int64_t spinStartQpc = paceQpcNow(); // FIX-FG4c
    bool early = false; // FIX-FG4c
    while (true)
    {
        const int64_t curQpc = paceQpcNow(); // FIX-FG4c
        if (curQpc >= targetQpc || (curQpc - startQpc) >= maxWaitTicks)
            break;
        if (earlyArrived())
        {
            early = true; // FIX-FG4c
            break;
        }
        if ((curQpc - spinStartQpc) >= maxSpinTicks) // FIX-FG4c: cap spin at 1 ms per wait
            break;
#if defined(_WIN32) || defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
        _mm_pause();
#else
        std::this_thread::yield();
#endif
    }
    const int64_t exitQpc = paceQpcNow(); // FIX-FG4c
    if (waitTicksOut) *waitTicksOut = exitQpc - entryQpc; // FIX-FG4c
    if (spinTicksOut) *spinTicksOut = exitQpc - spinStartQpc; // FIX-FG4c
    return !early && !earlyArrived();
}

static inline void paceAfterSwapSdl()
{
    const bool paceOn = isPaceEnabled();
    if (paceOn)
    {
        if (!s_sdlSkipPace && s_sdlHasNewFrame)
        {
            const int64_t afterSwapQpc = paceQpcNow();
            const int64_t cand1 = s_sdlPrevNextSwapQpc + s_sdlPeriodTicks;
            const int64_t cand2 = afterSwapQpc + s_sdlMinAdvanceTicks;
            s_sdlNextSwapQpc = (cand1 > cand2) ? cand1 : cand2;
        }
        else
        {
            s_sdlNextSwapQpc = 0;
        }
    }
}

#if defined(PS2X_HAS_SDL3) // PROBE-T91
extern "C" void ps2xSdlLateProbeTake(int64_t *out5);
static int64_t s_latePrevSwapQpc = 0;
static int64_t s_lateFirstSwapQpc = 0;
static int64_t s_lateWinStartQpc = 0;
static uint32_t s_lateWinCount = 0u;
static uint64_t s_latePrevGameFrames = 0ull;

static inline void lateProbeOnSdlSwap(int64_t curSwapQpc, int64_t drawTicks, const int64_t rdB6[6],
                                        int64_t &idleTicks, int64_t &latchTicks, int64_t &uiTicks)
{
    int64_t sdl5[5] = {};
    ps2xSdlLateProbeTake(sdl5);
    const uint64_t curGf = s_lateGameFrames.load(std::memory_order_relaxed);
    if (s_lateFirstSwapQpc == 0)
        s_lateFirstSwapQpc = curSwapQpc;
    if (s_latePrevSwapQpc != 0)
    {
        const int64_t qpcFreq = paceQpcFreq();
        const double toMs = (qpcFreq > 0) ? (1000.0 / static_cast<double>(qpcFreq)) : 0.0;
        const double intervalMs = static_cast<double>(curSwapQpc - s_latePrevSwapQpc) * toMs;
        if (intervalMs > 22.0 && intervalMs < 150.0)
        {
            if (s_lateWinStartQpc == 0 || (curSwapQpc - s_lateWinStartQpc) >= qpcFreq)
            {
                s_lateWinStartQpc = curSwapQpc;
                s_lateWinCount = 0u;
            }
            if (s_lateWinCount < 10u)
            {
                ++s_lateWinCount;
                const double tSec = static_cast<double>(curSwapQpc - s_lateFirstSwapQpc) * 0.001 * toMs;
                const double idleMs = static_cast<double>(idleTicks) * toMs;
                const double pollMs = static_cast<double>(sdl5[0]) * toMs;
                const double latchMs = static_cast<double>(latchTicks) * toMs;
                const double fenceMs = static_cast<double>(sdl5[1]) * toMs;
                const double acqMs = static_cast<double>(sdl5[2]) * toMs;
                const double drawMs = static_cast<double>(drawTicks) * toMs;
                const double uiMs = static_cast<double>(uiTicks) * toMs;
                const double paceMs = static_cast<double>(s_sdlLateActWaitTicks) * toMs;
                const double reqMs = static_cast<double>(s_sdlLateReqWaitTicks) * toMs;
                const double subMs = static_cast<double>(sdl5[3]) * toMs;
                const double presMs = static_cast<double>(sdl5[4]) * toMs;
                const double accounted = idleMs + pollMs + latchMs + fenceMs + acqMs + drawMs + uiMs + paceMs + subMs + presMs;
                const double otherMs = intervalMs - accounted;
                const uint32_t gfDelta = static_cast<uint32_t>(curGf - s_latePrevGameFrames);
                ps2xSafeLog("[late] t=%.3f interval=%.2f gf=%u | idle=%.2f poll=%.2f latch=%.2f fence=%.2f acq=%.2f draw=%.2f(B=%.2f/%.2f/%.2f/%.2f/%.2f/%.2f) ui=%.2f pace=%.2f(req=%.2f) sub=%.2f pres=%.2f other=%.2f\n",
                            tSec, intervalMs, gfDelta,
                            idleMs, pollMs, latchMs, fenceMs, acqMs,
                            drawMs,
                            static_cast<double>(rdB6[0]) * toMs,
                            static_cast<double>(rdB6[1]) * toMs,
                            static_cast<double>(rdB6[2]) * toMs,
                            static_cast<double>(rdB6[3]) * toMs,
                            static_cast<double>(rdB6[4]) * toMs,
                            static_cast<double>(rdB6[5]) * toMs,
                            uiMs, paceMs, reqMs, subMs, presMs, otherMs);
            }
        }
    }
    s_latePrevSwapQpc = curSwapQpc;
    s_latePrevGameFrames = curGf;
    idleTicks = 0;
    latchTicks = 0;
    uiTicks = 0;
    s_sdlLateReqWaitTicks = 0;
    s_sdlLateActWaitTicks = 0;
}
#endif

// PROBE-T85: frame cadence probe (always on when PS2X_PERFHUD=1, PS2X_CADENCE=1, or PS2X_CADENCE_CSV is set)
static inline bool ps2xCadenceEnabled() // PROBE-T85
{
    static const bool s_on = []() {
        const char *ph = std::getenv("PS2X_PERFHUD");
        if (ph && (ph[0] == '1' || std::strcmp(ph, "true") == 0))
            return true;
        const char *cad = std::getenv("PS2X_CADENCE");
        if (cad && (cad[0] == '1' || std::strcmp(cad, "true") == 0))
            return true;
        const char *csv = std::getenv("PS2X_CADENCE_CSV");
        if (csv && csv[0] != '\0')
            return true;
        return false;
    }();
    return s_on;
}

bool ps2xCadenceActive() { return ps2xCadenceEnabled(); } // PROBE-T85
double ps2xGetPacerHz() { return isPaceEnabled() ? getPaceHz() : 0.0; } // PROBE-T85

namespace // PROBE-T85
{
    struct CadenceState
    {
        std::mutex mtx;
        bool hasT0 = false;
        std::chrono::steady_clock::time_point t0{};
        std::chrono::steady_clock::time_point lastLogTp{};

        // Game-frame (0x51E198) state
        bool havePrevCall = false;
        uint64_t prevVblTick = 0;
        std::chrono::steady_clock::time_point prevCallTp{};
        uint32_t gameFramesSincePresent = 0;
        uint32_t lastVblDelta = 0;
        bool lastHalfActive = false;

        uint32_t secGameCalls = 0;
        uint32_t secVbl[5] = {};
        uint32_t secHalfCalls = 0;
        std::vector<float> secGms;

        // Present state
        bool havePrevPresent = false;
        std::chrono::steady_clock::time_point prevPresentTp{};
        uint32_t secPresent = 0;
        uint32_t secRep = 0;
        uint32_t secOne = 0;
        uint32_t secSkip = 0;
        std::vector<float> secPms;

        // Last-second published HUD values
        uint32_t hudGame = 0;
        uint32_t hudSlow = 0;
        uint32_t hudHalf = 0;
        uint32_t hudRep = 0;
        uint32_t hudSkip = 0;

        // FIX-T88: renderer picture order probe
        uint32_t secPicStep[4] = {}; // 0=back, 1=0(rep), 2=1, 3=2+(skip)
        uint32_t secPicWhy[5] = {};  // 0=new, 1=prev, 2=partial, 3=keep, 4=empty
        uint32_t hudPicRep = 0;
        uint32_t hudPicSkip = 0;
        bool csvHasPendingRow = false;
        double csvPendingTMs = 0.0;
        float csvPendingPms = 0.0f;
        uint32_t csvPendingGf = 0;
        uint32_t csvPendingVblDelta = 0;
        uint8_t csvPendingHalf = 0;

        // Mark & CSV
        uint32_t markSeq = 0;
        uint32_t csvPendingMark = 0;
        bool csvInitDone = false;
        FILE *csvFp = nullptr;
        std::string csvBuf;
    } s_cad;

    static void cadCalcPercentiles(std::vector<float> &v, float &p50, float &p99, float &mx)
    {
        if (v.empty())
        {
            p50 = p99 = mx = 0.0f;
            return;
        }
        std::sort(v.begin(), v.end());
        const size_t n = v.size();
        p50 = v[std::min<size_t>(n - 1, static_cast<size_t>(0.50 * static_cast<double>(n)))];
        p99 = v[std::min<size_t>(n - 1, static_cast<size_t>(0.99 * static_cast<double>(n)))];
        mx = v.back();
    }

    static void cadEnsureCsvOpenLocked()
    {
        if (s_cad.csvInitDone)
            return;
        s_cad.csvInitDone = true;
        const char *csvPath = std::getenv("PS2X_CADENCE_CSV");
        if (!csvPath || csvPath[0] == '\0')
            return;
        std::error_code ec;
        std::filesystem::path p(csvPath);
        if (!p.parent_path().empty())
            std::filesystem::create_directories(p.parent_path(), ec);
        s_cad.csvFp = std::fopen(csvPath, "w");
        if (s_cad.csvFp)
        {
            s_cad.csvBuf.reserve(8192);
            s_cad.csvBuf += "t_ms,present_ms,game_frames_since_last,last_vbl_delta,half,mark,pic_seq,pic_step\n"; // FIX-T88
        }
        else
        {
            ps2xSafeLog("[cad] failed to open CSV '%s'\n", csvPath);
        }
    }

    static void cadAppendCsvRowLocked(double tMs, float pms, uint32_t gf, uint32_t vblDelta, uint8_t half, uint32_t mark, uint64_t picSeq, int64_t picStep) // FIX-T88
    {
        if (!s_cad.csvFp)
            return;
        char row[200];
        const int n = std::snprintf(row, sizeof(row), "%.3f,%.3f,%u,%u,%u,%u,%llu,%lld\n",
                                    tMs, static_cast<double>(pms), gf, vblDelta,
                                    static_cast<unsigned>(half), mark,
                                    static_cast<unsigned long long>(picSeq),
                                    static_cast<long long>(picStep));
        if (n > 0)
            s_cad.csvBuf.append(row, static_cast<size_t>(n));
    }

    static void cadFlushCsvLocked()
    {
        if (s_cad.csvFp && !s_cad.csvBuf.empty())
        {
            std::fwrite(s_cad.csvBuf.data(), 1, s_cad.csvBuf.size(), s_cad.csvFp);
            std::fflush(s_cad.csvFp);
            s_cad.csvBuf.clear();
        }
    }

    static void cadOnGameFrame(uint64_t vblTick, uint8_t halfActive)
    {
        s_lateGameFrames.fetch_add(1, std::memory_order_relaxed); // PROBE-T91
        if (!ps2xCadenceEnabled())
            return;
        const auto now = std::chrono::steady_clock::now();
        std::lock_guard<std::mutex> lock(s_cad.mtx);
        if (!s_cad.hasT0)
        {
            s_cad.t0 = now;
            s_cad.lastLogTp = now;
            s_cad.hasT0 = true;
        }
        ++s_cad.gameFramesSincePresent;
        ++s_cad.secGameCalls;
        if (s_cad.havePrevCall)
        {
            const uint64_t vd = (vblTick >= s_cad.prevVblTick) ? (vblTick - s_cad.prevVblTick) : 0ull;
            const size_t bucket = (vd >= 4ull) ? 4u : static_cast<size_t>(vd);
            ++s_cad.secVbl[bucket];
            s_cad.lastVblDelta = static_cast<uint32_t>(vd);
            const float gms = std::chrono::duration<float, std::milli>(now - s_cad.prevCallTp).count();
            s_cad.secGms.push_back(gms);
        }
        s_cad.lastHalfActive = (halfActive != 0);
        if (halfActive != 0)
            ++s_cad.secHalfCalls;
        s_cad.prevVblTick = vblTick;
        s_cad.prevCallTp = now;
        s_cad.havePrevCall = true;
    }

    static void cadOnPresent(std::chrono::steady_clock::time_point now)
    {
        if (!ps2xCadenceEnabled())
            return;
        std::lock_guard<std::mutex> lock(s_cad.mtx);
        if (!s_cad.hasT0)
        {
            s_cad.t0 = now;
            s_cad.lastLogTp = now;
            s_cad.hasT0 = true;
        }
        const uint32_t gf = s_cad.gameFramesSincePresent;
        s_cad.gameFramesSincePresent = 0;
        ++s_cad.secPresent;
        if (gf == 0u)
            ++s_cad.secRep;
        else if (gf == 1u)
            ++s_cad.secOne;
        else
            ++s_cad.secSkip;

        float pms = 0.0f;
        if (s_cad.havePrevPresent)
        {
            pms = std::chrono::duration<float, std::milli>(now - s_cad.prevPresentTp).count();
            s_cad.secPms.push_back(pms);
        }
        s_cad.prevPresentTp = now;
        s_cad.havePrevPresent = true;

        cadEnsureCsvOpenLocked();
        if (s_cad.csvFp)
        {
            if (s_cad.csvHasPendingRow) // FIX-T88: flush previous present if ps2xRdDraw did not run (e.g. classic frame)
            {
                cadAppendCsvRowLocked(s_cad.csvPendingTMs, s_cad.csvPendingPms, s_cad.csvPendingGf,
                                      s_cad.csvPendingVblDelta, s_cad.csvPendingHalf, s_cad.csvPendingMark, 0ull, 0ll);
                s_cad.csvPendingMark = 0;
                s_cad.csvHasPendingRow = false;
            }
            const double tMs = std::chrono::duration<double, std::milli>(now - s_cad.t0).count();
            s_cad.csvPendingTMs = tMs; // FIX-T88: completed when ps2xCadenceRecordPic runs
            s_cad.csvPendingPms = pms;
            s_cad.csvPendingGf = gf;
            s_cad.csvPendingVblDelta = s_cad.lastVblDelta;
            s_cad.csvPendingHalf = s_cad.lastHalfActive ? 1u : 0u;
            s_cad.csvHasPendingRow = true;
        }
    }

    static void cadTick1s(std::chrono::steady_clock::time_point now)
    {
        if (!ps2xCadenceEnabled())
            return;
        bool doLog = false;
        double tSec = 0.0;
        uint32_t game = 0, vbl[5]{}, half = 0, present = 0, rep = 0, one = 0, skip = 0;
        uint32_t picStep[4]{}, picWhy[5]{}; // FIX-T88
        float g50 = 0.0f, g99 = 0.0f, gMax = 0.0f;
        float p50 = 0.0f, p99 = 0.0f, pMax = 0.0f;
        {
            std::lock_guard<std::mutex> lock(s_cad.mtx);
            if (!s_cad.hasT0)
            {
                s_cad.t0 = now;
                s_cad.lastLogTp = now;
                s_cad.hasT0 = true;
                return;
            }
            if (std::chrono::duration_cast<std::chrono::milliseconds>(now - s_cad.lastLogTp).count() < 1000)
                return;

            doLog = true;
            tSec = std::chrono::duration<double>(now - s_cad.t0).count();
            game = s_cad.secGameCalls;
            for (int i = 0; i < 5; ++i)
                vbl[i] = s_cad.secVbl[i];
            half = s_cad.secHalfCalls;
            present = s_cad.secPresent;
            rep = s_cad.secRep;
            one = s_cad.secOne;
            skip = s_cad.secSkip;

            cadCalcPercentiles(s_cad.secGms, g50, g99, gMax);
            cadCalcPercentiles(s_cad.secPms, p50, p99, pMax);

            s_cad.hudGame = game;
            s_cad.hudSlow = vbl[2] + vbl[3] + vbl[4];
            s_cad.hudHalf = half;
            s_cad.hudRep = rep;
            s_cad.hudSkip = skip;
            for (int i = 0; i < 4; ++i) // FIX-T88
            {
                picStep[i] = s_cad.secPicStep[i];
                s_cad.secPicStep[i] = 0;
            }
            for (int i = 0; i < 5; ++i) // FIX-T88
            {
                picWhy[i] = s_cad.secPicWhy[i];
                s_cad.secPicWhy[i] = 0;
            }
            s_cad.hudPicRep = picStep[1]; // FIX-T88
            s_cad.hudPicSkip = picStep[3]; // FIX-T88

            s_cad.secGameCalls = 0;
            for (int i = 0; i < 5; ++i)
                s_cad.secVbl[i] = 0;
            s_cad.secHalfCalls = 0;
            s_cad.secGms.clear();
            s_cad.secPresent = 0;
            s_cad.secRep = 0;
            s_cad.secOne = 0;
            s_cad.secSkip = 0;
            s_cad.secPms.clear();
            s_cad.lastLogTp = now;

            cadFlushCsvLocked();
        }
        if (doLog)
        {
            ps2xSafeLog("[cad] t=%.1f game=%u vbl %u/%u/%u/%u/%u half=%u gms %.2f/%.2f/%.2f | present=%u rep=%u one=%u skip=%u pms %.2f/%.2f/%.2f | pic step b/0/1/2+=%u/%u/%u/%u why new/prev/partial/keep/empty=%u/%u/%u/%u/%u\n",
                        tSec, game, vbl[0], vbl[1], vbl[2], vbl[3], vbl[4], half,
                        g50, g99, gMax, present, rep, one, skip, p50, p99, pMax,
                        picStep[0], picStep[1], picStep[2], picStep[3],
                        picWhy[0], picWhy[1], picWhy[2], picWhy[3], picWhy[4]); // FIX-T88
        }
    }

    static void cadShutdown()
    {
        if (!ps2xCadenceEnabled())
            return;
        std::lock_guard<std::mutex> lock(s_cad.mtx);
        if (s_cad.csvFp && s_cad.csvHasPendingRow) // FIX-T88
        {
            cadAppendCsvRowLocked(s_cad.csvPendingTMs, s_cad.csvPendingPms, s_cad.csvPendingGf,
                                  s_cad.csvPendingVblDelta, s_cad.csvPendingHalf, s_cad.csvPendingMark, 0ull, 0ll);
            s_cad.csvPendingMark = 0;
            s_cad.csvHasPendingRow = false;
        }
        cadFlushCsvLocked();
        if (s_cad.csvFp)
        {
            std::fclose(s_cad.csvFp);
            s_cad.csvFp = nullptr;
        }
    }
} // namespace

void ps2xCadenceMark() // PROBE-T85
{
    if (!ps2xCadenceEnabled())
        return;
    const auto now = std::chrono::steady_clock::now();
    uint32_t seq = 0;
    double tSec = 0.0;
    {
        std::lock_guard<std::mutex> lock(s_cad.mtx);
        if (!s_cad.hasT0)
        {
            s_cad.t0 = now;
            s_cad.lastLogTp = now;
            s_cad.hasT0 = true;
        }
        seq = ++s_cad.markSeq;
        s_cad.csvPendingMark = seq;
        tSec = std::chrono::duration<double>(now - s_cad.t0).count();
    }
    ps2xSafeLog("[cad] MARK %u t=%.2f\n", seq, tSec);
}

void ps2xCadenceHudGet(uint32_t &game, uint32_t &slow, uint32_t &half, uint32_t &rep, uint32_t &skip) // PROBE-T85
{
    std::lock_guard<std::mutex> lock(s_cad.mtx);
    game = s_cad.hudGame;
    slow = s_cad.hudSlow;
    half = s_cad.hudHalf;
    rep = s_cad.hudRep;
    skip = s_cad.hudSkip;
}

void ps2xCadenceRecordPic(uint64_t seq, uint64_t seq3d, uint64_t seq2d, int64_t step, int stepBucket, int why) // FIX-T88
{
    (void)seq3d;
    (void)seq2d;
    if (!ps2xCadenceEnabled())
        return;
    std::lock_guard<std::mutex> lock(s_cad.mtx);
    const int sb = (stepBucket < 0) ? 0 : ((stepBucket > 3) ? 3 : stepBucket);
    const int wb = (why < 0) ? 4 : ((why > 4) ? 4 : why);
    ++s_cad.secPicStep[sb];
    ++s_cad.secPicWhy[wb];
    if (s_cad.csvFp && s_cad.csvHasPendingRow)
    {
        cadAppendCsvRowLocked(s_cad.csvPendingTMs, s_cad.csvPendingPms, s_cad.csvPendingGf,
                              s_cad.csvPendingVblDelta, s_cad.csvPendingHalf, s_cad.csvPendingMark, seq, step);
        s_cad.csvPendingMark = 0;
        s_cad.csvHasPendingRow = false;
    }
}

void ps2xCadencePicHudGet(uint32_t &picRep, uint32_t &picSkip) // FIX-T88
{
    std::lock_guard<std::mutex> lock(s_cad.mtx);
    picRep = s_cad.hudPicRep;
    picSkip = s_cad.hudPicSkip;
}


static std::mutex s_logMutex;

std::mutex &ps2xLogMutex()
{
    return s_logMutex;
}

static FILE *s_realStderrFile = nullptr;

static inline bool isVerboseLog()
{
    static int s_verbose = -1;
    if (s_verbose == -1)
    {
        const char *v = std::getenv("PS2X_VERBOSE_LOG");
        s_verbose = (v && (v[0] == '1' || v[0] == 't')) ? 1 : 0;
    }
    return s_verbose == 1;
}

class FilteredCoutStreambuf : public std::streambuf
{
    std::streambuf *m_orig = nullptr;
    std::string m_line;
    std::string m_lastMcLine;
    std::mutex m_mutex;

public:
    FilteredCoutStreambuf(std::streambuf *orig) : m_orig(orig) {}

    int overflow(int c) override
    {
        if (c == EOF) return !EOF;
        std::lock_guard<std::mutex> lock(m_mutex);
        if (c == '\n')
        {
            processLine(m_line);
            m_line.clear();
        }
        else
        {
            m_line.push_back(static_cast<char>(c));
        }
        return c;
    }

    void processLine(const std::string &line)
    {
        // 1. [MC] line: print only when its values change
        if (line.rfind("[MC]", 0) == 0)
        {
            size_t dmaPos = line.find("[sceDmaSend");
            std::string mcPart = (dmaPos != std::string::npos) ? line.substr(0, dmaPos) : line;
            if (mcPart != m_lastMcLine)
            {
                m_lastMcLine = mcPart;
                if (m_orig)
                {
                    m_orig->sputn(mcPart.c_str(), mcPart.size());
                    if (isVerboseLog() && dmaPos != std::string::npos)
                    {
                        m_orig->sputn(line.c_str() + dmaPos, line.size() - dmaPos);
                    }
                    m_orig->sputc('\n');
                    m_orig->pubsync();
                }
            }
            else if (isVerboseLog() && dmaPos != std::string::npos && m_orig)
            {
                m_orig->sputn(line.c_str() + dmaPos, line.size() - dmaPos);
                m_orig->sputc('\n');
                m_orig->pubsync();
            }
            return;
        }

        // 2. [sceDmaSend] / [sceDmaSend:head]: gate behind PS2X_VERBOSE_LOG
        if (line.rfind("[sceDmaSend", 0) == 0)
        {
            if (isVerboseLog() && m_orig)
            {
                m_orig->sputn(line.c_str(), line.size());
                m_orig->sputc('\n');
                m_orig->pubsync();
            }
            return;
        }

        // Other cout lines: output normally
        if (m_orig)
        {
            m_orig->sputn(line.c_str(), line.size());
            m_orig->sputc('\n');
            m_orig->pubsync();
        }
    }

    int sync() override
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_line.empty())
        {
            processLine(m_line);
            m_line.clear();
        }
        return m_orig ? m_orig->pubsync() : 0;
    }
};

static void initCoutFilter()
{
    static bool s_init = false;
    if (s_init) return;
    s_init = true;
    static FilteredCoutStreambuf s_filteredCout(std::cout.rdbuf());
    std::cout.rdbuf(&s_filteredCout);
}

// Global stall diagnostics tracking
static std::array<uint32_t, 5> g_lastDistinctFns = {};
extern "C" uint32_t probe_getNewestDistinctFn() {
    return g_lastDistinctFns[0];
}
static std::atomic<PS2Runtime*> s_activeRuntime{nullptr}; // PROBE-E8a
extern "C" void ps2_getEeDebugRegs(uint32_t *pc, uint32_t *ra, uint32_t *sp, uint32_t *gp) // PROBE-E8a
{ // PROBE-E8a
    PS2Runtime *rt = s_activeRuntime.load(std::memory_order_relaxed); // PROBE-E8a
    uint32_t curPc = 0, curRa = 0, curSp = 0, curGp = 0; // PROBE-E8a
    if (rt) // PROBE-E8a
    { // PROBE-E8a
        curPc = rt->m_debugPc.load(std::memory_order_relaxed); // PROBE-E8a
        curRa = rt->m_debugRa.load(std::memory_order_relaxed); // PROBE-E8a
        curSp = rt->m_debugSp.load(std::memory_order_relaxed); // PROBE-E8a
        curGp = rt->m_debugGp.load(std::memory_order_relaxed); // PROBE-E8a
        const uint32_t liveRa = static_cast<uint32_t>(_mm_extract_epi32(rt->cpu().r[31], 0)); // PROBE-E8a
        const uint32_t liveSp = static_cast<uint32_t>(_mm_extract_epi32(rt->cpu().r[29], 0)); // PROBE-E8a
        const uint32_t liveGp = static_cast<uint32_t>(_mm_extract_epi32(rt->cpu().r[28], 0)); // PROBE-E8a
        if (liveRa) curRa = liveRa; // PROBE-E8a
        if (liveSp) curSp = liveSp; // PROBE-E8a
        if (liveGp) curGp = liveGp; // PROBE-E8a
    } // PROBE-E8a
    const uint32_t fn = probe_getNewestDistinctFn(); // PROBE-E8a
    if (fn != 0u) // PROBE-E8a
        curPc = fn; // PROBE-E8a
    if (pc) *pc = curPc; // PROBE-E8a
    if (ra) *ra = curRa; // PROBE-E8a
    if (sp) *sp = curSp; // PROBE-E8a
    if (gp) *gp = curGp; // PROBE-E8a
} // PROBE-E8a
static std::atomic<bool> g_mpegFunctionCalled{false};
std::atomic<uint32_t> g_trackedCurScene{0};
std::atomic<uint32_t> g_trackedCurVtable{0};
std::atomic<bool> g_movieSeekDone{false};
std::atomic<uint32_t> g_movieReadsCount{0};
std::atomic<uint32_t> g_movieGetPictureCount{0};
std::atomic<uint32_t> g_probe_319f38{0};
std::atomic<uint32_t> g_probe_F{0};
std::atomic<uint32_t> g_probe_G{0};
std::atomic<uint32_t> g_probe_24bdc8{0};
std::atomic<uint32_t> g_probe_31a240{0};
std::atomic<uint32_t> g_probe_408e90{0};
std::atomic<uint32_t> g_probe_408f68{0};
std::atomic<uint32_t> g_probe_408fe0{0};
std::atomic<uint32_t> g_probe_319e0c{0};
std::atomic<uint32_t> g_probe_31a1b4{0};
std::atomic<uint32_t> g_probe_4e2730{0};
std::atomic<uint32_t> g_probe_H{0};
std::atomic<uint32_t> g_probe_31a514{0};
std::atomic<uint32_t> g_probe_31a514_ret{0};


std::atomic<uint32_t> g_movieIsEndCount{0};
std::atomic<bool> g_movieFallbackTriggered{false};
std::atomic<uint32_t> g_movieSceneFrames{0};
extern std::atomic<uint64_t> g_profGsUs;
extern std::atomic<uint64_t> g_profXferUs;
extern std::atomic<uint64_t> g_profPrims;
extern std::atomic<uint64_t> g_profPixels;
std::atomic<uint64_t> g_profEeUs{0};
// PROBE-IJ: per-second EE-thread event counts, printed as [prof3] (PS2X_PROF_COUNTS=1). Plain counters: written by the EE thread
// only, read/reset by the fps logger (approximate by design).
#include <intrin.h>
extern const bool g_profCounts = []() { const char *e = std::getenv("PS2X_PROF_COUNTS"); return e && e[0] == '1'; }();
uint64_t g_pcDispatch[5] = {}, g_pcCkpt = 0, g_pcCkptTrue = 0, g_pcSlowLd[6] = {}, g_pcSlowSt[6] = {};
uint64_t g_pcAcctCalls = 0, g_pcAcctTicks = 0, g_pcIopTicks = 0;
static inline int pcRegion(uint32_t a) // 0 SPR, 1 uncached/accel RAM mirror, 2 kseg RAM, 3 IO+VU, 4 GS priv, 5 other
{
    if (a >= 0x70000000u && a < 0x70004000u) return 0;
    if (a >= 0x20000000u && a < 0x40000000u) return 1;
    if (a >= 0x80000000u && (a & 0x1FFFFFFFu) < PS2_RAM_SIZE) return 2;
    if (a >= 0x10000000u && a < 0x12000000u) return 3;
    if (a >= 0x12000000u && a < 0x14000000u) return 4;
    return 5;
}
static uint64_t s_profPresentUs = 0;
static auto g_lastSceneTransitionTime = std::chrono::steady_clock::now();

// =========================================================================
// Task EW & EX: VU0 microprogram, region scan, bad store & rings
// =========================================================================
static inline bool isVu3dProbeEnabled()
{
    static int s_vu3d = -1;
    if (s_vu3d == -1)
    {
        const char *v = std::getenv("PS2X_PROBE_VU3D");
        s_vu3d = (v && std::strcmp(v, "1") == 0) ? 1 : 0;
    }
    return s_vu3d == 1;
}

static inline bool isBadExitLane(uint32_t w)
{
    if (w == 0x7F7FFFFFu || w == 0xFF7FFFFFu || w == 0xFF7FFFFEu)
    {
        return true;
    }
    float f = 0.0f;
    std::memcpy(&f, &w, sizeof(f));
    if (std::isnan(f) || std::isinf(f) || std::fabs(f) > 1.0e20f)
    {
        return true;
    }
    return false;
}

static uint8_t *s_exGlobalRdram = nullptr;

static std::mutex s_vcallmsRingMutex;
static char s_vcallmsRing[8][512];
static uint64_t s_vcallmsRingTotal = 0;

extern "C" void ps2x_recordVcallmsCall(const char *msg)
{
    std::lock_guard<std::mutex> lock(s_vcallmsRingMutex);
    uint32_t idx = static_cast<uint32_t>(s_vcallmsRingTotal % 8ULL);
    std::strncpy(s_vcallmsRing[idx], msg, sizeof(s_vcallmsRing[idx]) - 1);
    s_vcallmsRing[idx][sizeof(s_vcallmsRing[idx]) - 1] = '\0';
    s_vcallmsRingTotal++;
}

extern "C" void ps2x_dumpVcallmsRing()
{
    std::lock_guard<std::mutex> lock(s_vcallmsRingMutex);
    uint64_t total = s_vcallmsRingTotal;
    uint32_t count = static_cast<uint32_t>(std::min<uint64_t>(8ULL, total));
    uint64_t start = (total > 8ULL) ? (total - 8ULL) : 0ULL;
    for (uint32_t i = 0; i < count; ++i)
    {
        uint32_t idx = static_cast<uint32_t>((start + i) % 8ULL);
        std::printf("[probe] ex prev_vcallms[%u]: %s\n", i, s_vcallmsRing[idx]);
    }
}

static void dumpCameraRegion76(uint8_t *rdram)
{
    if (!rdram) return;
    std::printf("[probe] ex dump 0x785AF0..0x785C20 (76 words):\n");
    const uint32_t *w = reinterpret_cast<const uint32_t *>(rdram + 0x00785AF0u);
    for (uint32_t line = 0; line < 19u; ++line)
    {
        uint32_t addr = 0x00785AF0u + line * 16u;
        std::printf("[probe] ex dump line=%02u 0x%08X: %08X %08X %08X %08X\n",
                    line, addr, w[line * 4 + 0], w[line * 4 + 1], w[line * 4 + 2], w[line * 4 + 3]);
    }
    std::fflush(stdout);
}

extern "C" void ps2x_dumpHleRing();

extern "C" void ps2x_probeBadStore(uint32_t addr, uint64_t lo, uint64_t hi, uint32_t pc, uint32_t ra)
{
    if (!isVu3dProbeEnabled()) return;
    static std::atomic<uint32_t> s_badStoreCount{0};
    uint32_t idx = s_badStoreCount.fetch_add(1, std::memory_order_relaxed);
    if (idx < 60u)
    {
        std::printf("[probe] ex badstore addr=0x%08X val=0x%016llX_0x%016llX pc=0x%08X ra=0x%08X\n",
                    addr, (unsigned long long)hi, (unsigned long long)lo, pc, ra);
        if (idx == 0u)
        {
            dumpCameraRegion76(s_exGlobalRdram);
            ps2x_dumpHleRing();
            ps2x_dumpVcallmsRing();
        }
        std::fflush(stdout);
    }
}

extern "C" void ps2_scanCameraRegion(const char *caller, uint64_t callIndex, uint32_t ra)
{
    if (!isVu3dProbeEnabled() || !s_exGlobalRdram) return;
    const uint32_t *w = reinterpret_cast<const uint32_t *>(s_exGlobalRdram + 0x00785AF0u);
    for (uint32_t i = 0; i < 76u; ++i)
    {
        if (isBadExitLane(w[i]))
        {
            static std::atomic<uint32_t> s_firstBadPrinted{0};
            if (s_firstBadPrinted.fetch_add(1, std::memory_order_relaxed) < 10u)
            {
                std::printf("[probe] ex first_bad caller=%s call#=%llu ra=0x%08X off=0x%X addr=0x%08X val=0x%08X\n",
                            caller ? caller : "unknown", (unsigned long long)callIndex, ra, i * 4u, 0x00785AF0u + i * 4u, w[i]);
                std::fflush(stdout);
            }
            break;
        }
    }
}

static void dumpRegionSnapshot(uint64_t callIndex)
{
    if (!s_exGlobalRdram) return;
    for (uint32_t line = 0; line < 19u; ++line)
    {
        uint32_t addr = 0x00785AF0u + line * 16u;
        const uint32_t *w = reinterpret_cast<const uint32_t *>(s_exGlobalRdram + addr);
        std::printf("[probe] ex snap call=%llu line=%u addr=0x%08X qw=%08X %08X %08X %08X\n",
                    (unsigned long long)callIndex, line, addr, w[0], w[1], w[2], w[3]);
    }
    std::fflush(stdout);
}

static std::atomic<uint64_t> s_ewTotalCalls{0};
static std::atomic<uint64_t> s_ewBadCalls{0};
static std::atomic<uint64_t> s_ewIdleCalls{0};
static std::atomic<uint32_t> s_ewSanePrintCount{0};
static std::atomic<uint32_t> s_ewBadPrintCount{0};
static std::atomic<uint32_t> s_ewVu0CodePrintCount{0};
static uint32_t s_ewLastVu0CodeHash = 0;
static bool s_ewHasVu0CodeHash = false;
static std::mutex s_ewMutex;
static std::chrono::steady_clock::time_point s_ewLastCountsTime{};


static void initStderrRedirection()
{
    static bool s_init = false;
    if (s_init) return;
    s_init = true;
    initCoutFilter();
#ifdef _WIN32
    if (!isVerboseLog())
    {
        int realStderrFd = _dup(2);
        if (realStderrFd >= 0)
        {
            s_realStderrFile = _fdopen(realStderrFd, "w");
            FILE *nul = std::fopen("NUL", "w");
            if (nul)
            {
                _dup2(_fileno(nul), 2);
                std::fclose(nul);
            }
        }
    }
#endif
}

// PERF-LG: buffered log target, periodic background flush, flush on exit/crash. PS2X_LOG_SYNC=1 = old per-line fflush.
extern "C" void ps2xFlushLog();
static bool s_logSync = false;
static void ps2xLogSetup(FILE *target) // called under s_logMutex
{
    static bool s_done = false;
    if (s_done) return;
    s_done = true;
    const char *e = std::getenv("PS2X_LOG_SYNC");
    s_logSync = (e && e[0] == '1');
    if (s_logSync) return;
    if (target != stderr) // fresh dup'd stream, no I/O yet: setvbuf legal
        std::setvbuf(target, nullptr, _IOFBF, 256 * 1024);
    std::atexit([]() { ps2xFlushLog(); });
    std::thread([]() {
        for (;;)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            ps2xFlushLog();
        }
    }).detach();
}

void ps2xSafeLog(const char *fmt, ...)
{
    initStderrRedirection();
    char buf[4096];
    va_list args;
    va_start(args, fmt);
    int len = std::vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    if (len > 0)
    {
        size_t writeLen = (len < static_cast<int>(sizeof(buf))) ? static_cast<size_t>(len) : (sizeof(buf) - 1);
        std::lock_guard<std::mutex> lock(s_logMutex);
        FILE *target = s_realStderrFile ? s_realStderrFile : stderr;
        ps2xLogSetup(target); // PERF-LG
        std::fwrite(buf, 1, writeLen, target);
        if (s_logSync) // PERF-LG
            std::fflush(target);
    }
}

extern "C" void ps2xFlushLog() // PERF-LG
{
    std::lock_guard<std::mutex> lock(s_logMutex);
    if (s_realStderrFile)
        std::fflush(s_realStderrFile);
    std::fflush(stderr);
}

#ifdef _WIN32
extern "C" __declspec(dllimport) unsigned long __stdcall GetModuleFileNameA(void *hModule, char *lpFilename, unsigned long nSize);
extern "C" __declspec(dllimport) unsigned int __stdcall timeBeginPeriod(unsigned int uPeriod); // PERF-KN (winmm, already linked by raylib)
#endif
extern "C" void ps2x_sched_apply(int flags); // PERF-LU: probe_prof.cpp (flags: 1 process, 2 current thread)

namespace ps2_stubs
{
    void resetSifState();
}

#define ELF_MAGIC 0x464C457F // "\x7FELF" in little endian
#define ET_EXEC 2            // Executable file
#define EM_MIPS 8            // MIPS architecture
#define PT_LOAD 1            // Loadable segment

static constexpr int FB_WIDTH = 640;
static constexpr int FB_HEIGHT = 512;
static constexpr int DEFAULT_DISPLAY_HEIGHT = 448;
static constexpr uint32_t DEFAULT_FB_SIZE = FB_WIDTH * FB_HEIGHT * 4;
static constexpr uint32_t DEFAULT_FB_ADDR = (PS2_RAM_SIZE - DEFAULT_FB_SIZE - 0x10000u);
#if defined(PLATFORM_VITA)
static constexpr int HOST_WINDOW_WIDTH = 960;
static constexpr int HOST_WINDOW_HEIGHT = 544;
#else
static constexpr int HOST_WINDOW_WIDTH = FB_WIDTH;
static constexpr int HOST_WINDOW_HEIGHT = DEFAULT_DISPLAY_HEIGHT;
#endif
struct ElfHeader
{
    uint32_t magic;
    uint8_t elf_class;
    uint8_t endianness;
    uint8_t version;
    uint8_t os_abi;
    uint8_t abi_version;
    uint8_t padding[7];
    uint16_t type;
    uint16_t machine;
    uint32_t version2;
    uint32_t entry;
    uint32_t phoff;
    uint32_t shoff;
    uint32_t flags;
    uint16_t ehsize;
    uint16_t phentsize;
    uint16_t phnum;
    uint16_t shentsize;
    uint16_t shnum;
    uint16_t shstrndx;
};

struct ProgramHeader
{
    uint32_t type;
    uint32_t offset;
    uint32_t vaddr;
    uint32_t paddr;
    uint32_t filesz;
    uint32_t memsz;
    uint32_t flags;
    uint32_t align;
};

namespace
{
    constexpr uint32_t kGuestHeapDefaultBase = 0x00100000u;
    constexpr uint32_t kGuestHeapDefaultAlignment = 16u;
    constexpr uint32_t kGuestHeapSafetyPad = 0x1000u;
    constexpr uint32_t kGuestHeapHardLimit = 0x01F00000u;

    constexpr uint32_t COP0_CAUSE_EXCCODE_MASK = 0x0000007Cu;
    constexpr uint32_t COP0_CAUSE_BD = 0x80000000u;
    constexpr uint32_t COP0_STATUS_EXL = 0x00000002u;
    constexpr uint32_t COP0_STATUS_BEV = 0x00400000u;
    constexpr uint32_t EXCEPTION_VECTOR_GENERAL = 0x80000080u;
    constexpr uint32_t EXCEPTION_VECTOR_TLB_REFILL = 0x80000000u;
    constexpr uint32_t EXCEPTION_VECTOR_BOOT = 0xBFC00200u;

    struct DispatchHistory
    {
        std::array<uint32_t, 64> pcs{};
        uint32_t next = 0u;
        bool wrapped = false;
    };

    thread_local DispatchHistory g_dispatchHistory;

    bool computeFileCrc32(const std::string &path, uint32_t &crcOut)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file.is_open())
        {
            return false;
        }

        static const std::array<uint32_t, 256> table = []
        {
            std::array<uint32_t, 256> values{};
            for (uint32_t i = 0; i < values.size(); ++i)
            {
                uint32_t value = i;
                for (uint32_t bit = 0; bit < 8; ++bit)
                {
                    value = (value & 1u) ? (0xEDB88320u ^ (value >> 1u)) : (value >> 1u);
                }
                values[i] = value;
            }
            return values;
        }();

        uint32_t crc = 0xFFFFFFFFu;
        std::array<uint8_t, 16 * 1024> buffer{};
        while (file.good())
        {
            file.read(reinterpret_cast<char *>(buffer.data()), static_cast<std::streamsize>(buffer.size()));
            const std::streamsize count = file.gcount();
            for (std::streamsize i = 0; i < count; ++i)
            {
                crc = table[(crc ^ buffer[static_cast<size_t>(i)]) & 0xFFu] ^ (crc >> 8u);
            }
        }
        if (file.bad())
        {
            return false;
        }
        crcOut = ~crc;
        return true;
    }

    void pushDispatchPc(uint32_t pc)
    {
        DispatchHistory &h = g_dispatchHistory;
        h.pcs[h.next] = pc;
        h.next = (h.next + 1u) % static_cast<uint32_t>(h.pcs.size());
        if (h.next == 0u)
        {
            h.wrapped = true;
        }
    }

    std::string formatDispatchHistory()
    {
        const DispatchHistory &h = g_dispatchHistory;
        const uint32_t count = h.wrapped ? static_cast<uint32_t>(h.pcs.size()) : h.next;
        if (count == 0u)
        {
            return "(empty)";
        }

        std::ostringstream oss;
        bool first = true;
        for (uint32_t i = 0u; i < count; ++i)
        {
            const uint32_t idx = (h.next + h.pcs.size() - count + i) % static_cast<uint32_t>(h.pcs.size());
            if (!first)
            {
                oss << " -> ";
            }
            first = false;
            oss << "0x" << std::hex << h.pcs[idx];
        }
        return oss.str();
    }

    uint32_t selectExceptionVector(const R5900Context *ctx, bool tlbRefill)
    {
        if (ctx->cop0_status & COP0_STATUS_BEV)
        {
            return EXCEPTION_VECTOR_BOOT;
        }
        return tlbRefill ? EXCEPTION_VECTOR_TLB_REFILL : EXCEPTION_VECTOR_GENERAL;
    }

    void seedVu0IdleSuccess(R5900Context *ctx)
    {
        if (!ctx)
        {
            return;
        }

        ctx->vu0_clip_flags = 0;
        ctx->vu0_clip_flags2 = 0;
        ctx->vu0_mac_flags = 0;
        ctx->vu0_status = 0;
        ctx->vu0_q = 1.0f;
        ctx->vu0_r = _mm_castsi128_ps(_mm_set1_epi32(0x3F800000));
        ctx->vu0_vpu_stat = 0;
        ctx->vu0_vpu_stat2 = 0;
    }

    void copyVu0ContextToState(const R5900Context *ctx, VU1State &state)
    {
        std::memset(&state, 0, sizeof(state));

        for (uint32_t i = 0; i < 32u; ++i)
        {
            _mm_storeu_ps(state.vf[i], ctx->vu0_vf[i]);
        }
        for (uint32_t i = 0; i < 16u; ++i)
        {
            state.vi[i] = static_cast<int16_t>(ctx->vi[i]);
        }

        _mm_storeu_ps(state.acc, ctx->vu0_acc);
        state.q = ctx->vu0_q;
        state.p = ctx->vu0_p;
        state.i = ctx->vu0_i;
        alignas(16) uint32_t rWords[4]{};
        _mm_storeu_si128(reinterpret_cast<__m128i *>(rWords), _mm_castps_si128(ctx->vu0_r));
        state.r = 0x3F800000u | (rWords[0] & 0x007FFFFFu);
        state.pc = ctx->vu0_pc;
        state.mac = ctx->vu0_mac_flags;
        state.clip = ctx->vu0_clip_flags;
        state.status = ctx->vu0_status;
        state.itop = ctx->vu0_itop;
        state.dBitEnabled = (ctx->vu0_fbrst & (1u << 2)) != 0u;
        state.tBitEnabled = (ctx->vu0_fbrst & (1u << 3)) != 0u;

        state.vf[0][0] = 0.0f;
        state.vf[0][1] = 0.0f;
        state.vf[0][2] = 0.0f;
        state.vf[0][3] = 1.0f;
        state.vi[0] = 0;
    }

    void copyVu0StateToContext(const VU1State &state, R5900Context *ctx)
    {
        for (uint32_t i = 0; i < 32u; ++i)
        {
            ctx->vu0_vf[i] = _mm_loadu_ps(state.vf[i]);
        }
        for (uint32_t i = 0; i < 16u; ++i)
        {
            ctx->vi[i] = static_cast<uint16_t>(state.vi[i]);
        }

        ctx->vu0_acc = _mm_loadu_ps(state.acc);
        ctx->vu0_q = state.q;
        ctx->vu0_p = state.p;
        ctx->vu0_i = state.i;
        ctx->vu0_r = _mm_castsi128_ps(_mm_set1_epi32(static_cast<int32_t>(state.r)));
        ctx->vu0_mac_flags = state.mac;
        ctx->vu0_clip_flags = state.clip;
        ctx->vu0_clip_flags2 = state.clip;
        ctx->vu0_status = static_cast<uint16_t>(state.status);
        ctx->vu0_itop = state.itop;
        ctx->vu0_pc = state.pc;
        ctx->vu0_tpc = state.pc;
        ctx->vu0_vpu_stat = (ctx->vu0_vpu_stat & 0xFF00u) | (state.stoppedByD ? (1u << 1) : 0u) | (state.stoppedByT ? (1u << 2) : 0u);
        ctx->vu0_vpu_stat2 = 0;

        ctx->vu0_vf[0] = _mm_set_ps(1.0f, 0.0f, 0.0f, 0.0f);
        ctx->vi[0] = 0;
    }

    void raiseCop0Exception(R5900Context *ctx, uint32_t exceptionCode, bool tlbRefill = false)
    {
        if (ctx->in_delay_slot)
        {
            ctx->cop0_epc = ctx->branch_pc;
            ctx->cop0_cause = (ctx->cop0_cause & ~COP0_CAUSE_EXCCODE_MASK) |
                              ((exceptionCode << 2) & COP0_CAUSE_EXCCODE_MASK) |
                              COP0_CAUSE_BD;
        }
        else
        {
            ctx->cop0_epc = ctx->pc;
            ctx->cop0_cause = (ctx->cop0_cause & ~(COP0_CAUSE_EXCCODE_MASK | COP0_CAUSE_BD)) |
                              ((exceptionCode << 2) & COP0_CAUSE_EXCCODE_MASK);
        }

        ctx->cop0_status |= COP0_STATUS_EXL;
        ctx->pc = selectExceptionVector(ctx, tlbRefill);
        ctx->in_delay_slot = false;
    }

    std::filesystem::path normalizeAbsolutePath(const std::filesystem::path &path)
    {
        if (path.empty())
        {
            return {};
        }

#if defined(PLATFORM_VITA)
        const std::string generic = path.generic_string();
        const std::size_t colon = generic.find(':');
        if (colon != std::string::npos && colon != 0u)
        {
            const std::size_t slash = generic.find_first_of("/\\");
            if (slash == std::string::npos || colon < slash)
            {
                return path.lexically_normal();
            }
        }
#endif

        std::error_code ec;
        const std::filesystem::path absolute = std::filesystem::absolute(path, ec);
        if (ec)
        {
            return path.lexically_normal();
        }
        return absolute.lexically_normal();
    }

    PS2Runtime::IoPaths &runtimeIoPaths()
    {
        static PS2Runtime::IoPaths paths = []()
        {
            PS2Runtime::IoPaths defaults;
            std::error_code ec;
            const std::filesystem::path cwd = std::filesystem::current_path(ec);
            defaults.elfDirectory = ec ? std::filesystem::path(".") : cwd.lexically_normal();
            defaults.hostRoot = defaults.elfDirectory;
            defaults.cdRoot = defaults.elfDirectory;
            defaults.mcRoot = defaults.elfDirectory / "mc0";
            return defaults;
        }();

        return paths;
    }

    std::string readGuestPrintableString(const uint8_t *rdram, uint32_t addr, size_t maxLen)
    {
        std::string out;
        if (!rdram || maxLen == 0)
        {
            return out;
        }

        out.reserve(std::min<size_t>(maxLen, 64));
        for (size_t i = 0; i < maxLen; ++i)
        {
            const char ch = static_cast<char>(rdram[(addr + static_cast<uint32_t>(i)) & PS2_RAM_MASK]);
            if (ch == '\0')
            {
                break;
            }
            if (ch >= 0x20 && ch < 0x7F)
            {
                out.push_back(ch);
            }
            else
            {
                out.push_back('.');
            }
        }
        return out;
    }
}

namespace ps2_stubs
{
    void setPadOverrideState(uint16_t buttons, uint8_t lx, uint8_t ly, uint8_t rx, uint8_t ry);
    void clearPadOverrideState();
}


extern bool ps2xVblankLatchEnabled(); // FIX-VL3

static bool isVblankLatchEnabled() // FIX-VL3
{
    return ps2xVblankLatchEnabled(); // FIX-VL3
}

static void UploadFrame(Texture2D &tex, PS2Runtime *rt, uint32_t &outWidth, uint32_t &outHeight, uint64_t renderTick = 0u, bool skipLatch = false) // FEAT-RD18
{
    static uint64_t s_lastPresentationTick = std::numeric_limits<uint64_t>::max();
    static bool s_hasLatchedInitialFrame = false;
    static uint32_t s_lastDisplayFbp = std::numeric_limits<uint32_t>::max();
    static uint32_t s_lastSourceFbp = std::numeric_limits<uint32_t>::max();
    static bool s_lastPreferred = false;
    static uint32_t s_lastWidth = 0u;
    static uint32_t s_lastHeight = 0u;
    static bool s_hasUploadedFrame = false;
    static std::vector<uint8_t> s_scratch;
    static std::vector<uint8_t> s_uploadBuffer(DEFAULT_FB_SIZE, 0u);

    const uint64_t currentTick = rt->eeScheduler().currentVSyncTick();
    const uint64_t dumpTick = (renderTick != 0u) ? renderTick : currentTick;

    // Pad injection for headless progression / automated runs (executed unconditionally every frame)
    {
        struct PadInj {
            std::string button;
            uint16_t mask = 0;
            uint64_t startMs = 0;
            uint64_t durMs = 0;
            bool active = false;
        };
        static std::vector<PadInj> s_injections;
        static bool s_parsed = false;
        static auto s_bootTime = std::chrono::steady_clock::now();
        if (!s_parsed) {
            s_parsed = true;
            const char *env = std::getenv("PS2X_INJECT_PAD");
            if (env && env[0] != '\0') {
                std::string str(env);
                size_t pos = 0;
                while (pos < str.size()) {
                    size_t comma = str.find(',', pos);
                    std::string item = str.substr(pos, (comma == std::string::npos) ? std::string::npos : (comma - pos));
                    pos = (comma == std::string::npos) ? str.size() : (comma + 1);
                    size_t c1 = item.find(':');
                    size_t c2 = (c1 != std::string::npos) ? item.find(':', c1 + 1) : std::string::npos;
                    if (c1 != std::string::npos && c2 != std::string::npos) {
                        PadInj inj;
                        inj.button = item.substr(0, c1);
                        try {
                            inj.startMs = std::stoull(item.substr(c1 + 1, c2 - c1 - 1));
                            inj.durMs = std::stoull(item.substr(c2 + 1));
                        } catch (...) { continue; }
                        if (inj.button == "START") inj.mask = 1u << 3;
                        else if (inj.button == "CROSS") inj.mask = 1u << 14;
                        else if (inj.button == "CIRCLE") inj.mask = 1u << 13;
                        else if (inj.button == "TRIANGLE") inj.mask = 1u << 12;
                        else if (inj.button == "SQUARE") inj.mask = 1u << 15;
                        if (inj.mask != 0) s_injections.push_back(inj);
                    }
                }
            }
        }

        uint16_t activeMask = 0;
        if (!s_injections.empty()) {
            const uint64_t nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - s_bootTime).count();
            for (auto &inj : s_injections) {
                bool shouldBeActive = (nowMs >= inj.startMs && nowMs < (inj.startMs + inj.durMs));
                if (shouldBeActive != inj.active) {
                    inj.active = shouldBeActive;
                    ps2xSafeLog("[pad:inject] %s %s at %llums (tick=%llu)\n",
                                inj.button.c_str(), shouldBeActive ? "DOWN" : "UP",
                                (unsigned long long)nowMs, (unsigned long long)currentTick);
                    std::fflush(stderr);
                }
                if (inj.active) activeMask |= inj.mask;
            }
        } else {
            static int s_autoPadUpload = -1;
            if (s_autoPadUpload == -1) {
                const char *env = std::getenv("PS2X_AUTO_PAD");
                s_autoPadUpload = (env && (env[0] == '1' || env[0] == 't')) ? 1 : 0;
            }
            if (s_autoPadUpload && currentTick >= 68 && currentTick < 300) {
                bool pressConfirm = ((currentTick % 20) < 10);
                if (pressConfirm) {
                    activeMask |= (1u << 14) | (1u << 13); // CROSS + CIRCLE
                }
            }
        }

        if (activeMask != 0) {
            ps2_stubs::setPadOverrideState(static_cast<uint16_t>(~activeMask), 0x80, 0x80, 0x80, 0x80);
        }
    }

    int dumpInterval = 0;
    const char *dumpFramesCheck = std::getenv("PS2X_DUMP_FRAMES");
    if (dumpFramesCheck && dumpFramesCheck[0] != '\0')
    {
        try { dumpInterval = std::stoi(dumpFramesCheck); } catch (...) { dumpInterval = 0; }
    }
    const bool isDumpScheduled = (dumpTick == 1u || dumpTick == 10u || dumpTick == 100u || (dumpInterval > 0 && (dumpTick % static_cast<uint64_t>(dumpInterval) == 0u)));

    extern std::atomic<uint64_t> g_hostPresentSeq;
    static uint64_t s_lastUploadedSeq = ~0ull;
    const bool vblankLatchOn = isVblankLatchEnabled();

    if (skipLatch) // FEAT-RD18: caller already latched (takeover classic fallback)
    {
        uint64_t curSeq = g_hostPresentSeq.load(std::memory_order_acquire);
        if (curSeq == s_lastUploadedSeq && s_hasUploadedFrame)
        {
            outWidth = (s_lastWidth != 0u) ? s_lastWidth : FB_WIDTH;
            outHeight = (s_lastHeight != 0u) ? s_lastHeight : DEFAULT_DISPLAY_HEIGHT;
            return;
        }
        s_lastUploadedSeq = curSeq;
    }
    else if (vblankLatchOn)
    {
        if (!s_hasLatchedInitialFrame)
        {
            rt->gs().latchHostPresentationFrame();
            s_hasLatchedInitialFrame = true;
        }
        uint64_t curSeq = g_hostPresentSeq.load(std::memory_order_acquire);
        if (curSeq == s_lastUploadedSeq && s_hasUploadedFrame)
        {
            outWidth = (s_lastWidth != 0u) ? s_lastWidth : FB_WIDTH;
            outHeight = (s_lastHeight != 0u) ? s_lastHeight : DEFAULT_DISPLAY_HEIGHT;
            return;
        }
        s_lastUploadedSeq = curSeq;
    }
    else
    {
        const bool needsLatch = !s_hasLatchedInitialFrame || currentTick != s_lastPresentationTick || isDumpScheduled;
        if (needsLatch)
        {
            rt->gs().latchHostPresentationFrame();
            s_lastPresentationTick = currentTick;
            s_hasLatchedInitialFrame = true;
        }
        else if (s_hasUploadedFrame)
        {
            outWidth = (s_lastWidth != 0u) ? s_lastWidth : FB_WIDTH;
            outHeight = (s_lastHeight != 0u) ? s_lastHeight : DEFAULT_DISPLAY_HEIGHT;
            return;
        }
    }

    s_scratch.clear();
    uint32_t width = 0u;
    uint32_t height = 0u;
    uint32_t displayFbp = 0u;
    uint32_t sourceFbp = 0u;
    bool usedPreferredDisplaySource = false;
    if (!rt->gs().copyLatchedHostPresentationFrame(s_scratch,
                                                   width,
                                                   height,
                                                   &displayFbp,
                                                   &sourceFbp,
                                                   &usedPreferredDisplaySource))
    {
        if (ps2xSdlActive()) // SDL-FE
        {
            std::vector<uint8_t> magenta(static_cast<size_t>(FB_WIDTH) * FB_HEIGHT * 4u);
            for (size_t i = 0; i < magenta.size(); i += 4u)
            {
                magenta[i + 0] = 255u;
                magenta[i + 1] = 0u;
                magenta[i + 2] = 255u;
                magenta[i + 3] = 255u;
            }
            ps2xSdlUploadFrame(magenta.data(), FB_WIDTH, FB_HEIGHT, FB_WIDTH * 4u);
        }
        else
        {
            Image blank = GenImageColor(FB_WIDTH, FB_HEIGHT, MAGENTA);
            UpdateTexture(tex, blank.data);
            UnloadImage(blank);
        }
        outWidth = FB_WIDTH;
        outHeight = DEFAULT_DISPLAY_HEIGHT;
        s_lastWidth = outWidth;
        s_lastHeight = outHeight;
        s_hasUploadedFrame = true;
        return;
    }

    uint32_t frameHash = 2166136261u;
    bool hasNonZeroPixels = false;
    for (size_t bi = 0; bi < s_scratch.size(); bi += 32)
    {
        frameHash = (frameHash ^ s_scratch[bi]) * 16777619u;
        if (s_scratch[bi] != 0 || (bi + 1 < s_scratch.size() && s_scratch[bi + 1] != 0) || (bi + 2 < s_scratch.size() && s_scratch[bi + 2] != 0))
        {
            hasNonZeroPixels = true;
        }
    }

    // Task DU: dc13 present logging & PNG dump
    if (probe_ae::isDcProbeEnabled())
    {
        ps2_onDuPresent();
        uint32_t decodesSinceLast = ps2_getDuDecodesSinceLast();
        static auto s_duLastTime = std::chrono::steady_clock::now();
        auto duNow = std::chrono::steady_clock::now();
        double hostMsSinceLast = std::chrono::duration<double, std::milli>(duNow - s_duLastTime).count();
        s_duLastTime = duNow;

        static uint32_t s_duDumpCount = 0;
        if (currentTick >= 1500 && s_duDumpCount < 24)
        {
            uint32_t n = s_duDumpCount++;
            char filename[128];
            std::snprintf(filename, sizeof(filename), "frames/dbg_%02u_t%llu.png", n, (unsigned long long)currentTick);
            std::filesystem::create_directories("frames");
            extern void writeUncompressedPng(uint32_t w, uint32_t h, const uint8_t *rgba, const char *filename);
            writeUncompressedPng(width, height, s_scratch.data(), filename);

            std::printf("[probe] dc13 present n=%u tick=%llu hash=0x%08X fbp=%u src=%u disp_copies_since_last=0 decodes_since_last=%u host_ms_since_last=%.2f\n",
                        n, (unsigned long long)currentTick, frameHash, displayFbp, sourceFbp, decodesSinceLast, hostMsSinceLast);
            std::fflush(stdout);
        }
    }


    if ((currentTick >= 68 && currentTick <= 75) || frameHash == 0xefb69dc5u)
    {
        static bool s_tick70Dumped = false;
        if (!s_tick70Dumped && !s_scratch.empty() && width != 0 && height != 0)
        {
            s_tick70Dumped = true;
            extern void writeUncompressedPng(uint32_t w, uint32_t h, const uint8_t *rgba, const char *filename);
            std::filesystem::create_directories("frames");
            writeUncompressedPng(width, height, s_scratch.data(), "frames/frame_tick70.png");
            ps2xSafeLog("[frame:dump] Dumped frame at tick=%llu hash=0x%08x to frames/frame_tick70.png\n",
                        (unsigned long long)currentTick, frameHash);
        }
    }

    static uint32_t s_publogoHash = 0;
    const char *dumpFramesEnv = std::getenv("PS2X_DUMP_FRAMES");
    const bool allowDumpFrames = (dumpFramesEnv && std::strcmp(dumpFramesEnv, "1") == 0);
    if (allowDumpFrames && hasNonZeroPixels && !s_scratch.empty() && width != 0 && height != 0)
    {
        static uint64_t s_lastLiveDumpTick = 0;
        if (currentTick != s_lastLiveDumpTick && currentTick >= 120 && currentTick <= 170)
        {
            s_lastLiveDumpTick = currentTick;
            extern void writeUncompressedPng(uint32_t w, uint32_t h, const uint8_t *rgba, const char *filename);
            std::filesystem::create_directories("frames");
            std::string name = "frames/frame_live_" + std::to_string(currentTick) + ".png";
            writeUncompressedPng(width, height, s_scratch.data(), name.c_str());
            ps2xSafeLog("[frame:dump] Dumped live frame at tick=%llu hash=0x%08x to %s\n",
                        (unsigned long long)currentTick, frameHash, name.c_str());
        }
    }

    if (currentTick >= 85 && currentTick <= 250)
    {
        static bool s_publogoDumped = false;
        if (!s_publogoDumped && !s_scratch.empty() && width != 0 && height != 0 && hasNonZeroPixels)
        {
            s_publogoDumped = true;
            s_publogoHash = frameHash;
            extern void writeUncompressedPng(uint32_t w, uint32_t h, const uint8_t *rgba, const char *filename);
            std::filesystem::create_directories("frames");
            writeUncompressedPng(width, height, s_scratch.data(), "frames/frame_publogo.png");
            ps2xSafeLog("[frame:dump] Dumped publogo at tick=%llu hash=0x%08x to frames/frame_publogo.png\n",
                        (unsigned long long)currentTick, frameHash);
        }
    }

    if (currentTick >= 380)
    {
        static uint64_t s_lastPostSceaDump = 0;
        if (allowDumpFrames && currentTick >= s_lastPostSceaDump + 30 && !s_scratch.empty() && width != 0 && height != 0 && hasNonZeroPixels)
        {
            s_lastPostSceaDump = currentTick;
            extern void writeUncompressedPng(uint32_t w, uint32_t h, const uint8_t *rgba, const char *filename);
            std::filesystem::create_directories("frames");
            std::string name = "frames/frame_post_scea_" + std::to_string(currentTick) + ".png";
            writeUncompressedPng(width, height, s_scratch.data(), name.c_str());
            ps2xSafeLog("[frame:dump] Dumped post-SCEA frame at tick=%llu hash=0x%08x to %s\n",
                        (unsigned long long)currentTick, frameHash, name.c_str());
        }
    }
    if (currentTick >= 400)
    {
        static uint32_t s_lastTitleHash = 0;
        if (allowDumpFrames && frameHash != s_publogoHash && frameHash != s_lastTitleHash && !s_scratch.empty() && width != 0 && height != 0 && hasNonZeroPixels)
        {
            s_lastTitleHash = frameHash;
            extern void writeUncompressedPng(uint32_t w, uint32_t h, const uint8_t *rgba, const char *filename);
            std::filesystem::create_directories("frames");
            writeUncompressedPng(width, height, s_scratch.data(), "frames/frame_title.png");
            ps2xSafeLog("[frame:dump] Dumped title screen at tick=%llu (hasNonZero=%d) hash=0x%08x to frames/frame_title.png\n",
                        (unsigned long long)currentTick, hasNonZeroPixels ? 1 : 0, frameHash);
        }
    }

    PS2_IF_AGRESSIVE_LOGS({
        static uint32_t s_uploadDebugCount = 0u;
        if (isVerboseLog() && (s_uploadDebugCount < 128u ||
            displayFbp != s_lastDisplayFbp ||
            sourceFbp != s_lastSourceFbp ||
            usedPreferredDisplaySource != s_lastPreferred ||
            width != s_lastWidth ||
            height != s_lastHeight))
        {
            ps2xSafeLog("[frame:upload] idx=%u tick=%llu displayFbp=%u sourceFbp=%u size=%ux%u preferred=%u hash=0x%08x\n",
                        s_uploadDebugCount,
                        (unsigned long long)currentTick,
                        displayFbp,
                        sourceFbp,
                        width,
                        height,
                        usedPreferredDisplaySource ? 1u : 0u,
                        frameHash);
        }
        ++s_uploadDebugCount;
        if (isVerboseLog() && s_uploadDebugCount == 128u)
        {
            ps2xSafeLog("[log] cap reached for tag frame:upload at idx 128\n");
            std::fflush(stderr);
        }
    });
    probe_ae::onBxPresentFrame(currentTick, displayFbp, sourceFbp, usedPreferredDisplaySource,
                               width, height, s_scratch.data(), currentTick);
    s_lastDisplayFbp = displayFbp;
    s_lastSourceFbp = sourceFbp;
    s_lastPreferred = usedPreferredDisplaySource;
    s_lastWidth = width;
    s_lastHeight = height;

    // Task BQ: Present crop / active DISPLAY area
    uint64_t dispfb64 = rt->memory().read64(0x12001000u + 0x0070u);
    uint64_t display64 = rt->memory().read64(0x12001000u + 0x0080u);
    if (!dispfb64 && !display64)
    {
        dispfb64 = rt->memory().read64(0x12001000u + 0x0090u);
        display64 = rt->memory().read64(0x12001000u + 0x00A0u);
    }
    uint32_t dw_bq = static_cast<uint32_t>((display64 >> 32) & 0x0FFFu);
    uint32_t dh_bq = static_cast<uint32_t>((display64 >> 44) & 0x07FFu);
    uint32_t magh_bq = static_cast<uint32_t>((display64 >> 23) & 0x0Fu);
    uint32_t dispW_bq = (magh_bq + 1u > 0) ? (dw_bq + 1u) / (magh_bq + 1u) : 640u;
    uint32_t dispH_bq = dh_bq + 1u;
    if (dispH_bq > 448u && dispH_bq <= 896u) dispH_bq = (dispH_bq + 1u) / 2u;
    if (dispW_bq < 64u || dispH_bq < 64u) { dispW_bq = 640u; dispH_bq = 448u; }
    uint32_t fbw_bq = static_cast<uint32_t>((dispfb64 >> 9) & 0x3Fu);
    uint32_t psm_bq = static_cast<uint32_t>((dispfb64 >> 15) & 0x1Fu);

    static bool s_bqDisplayLogged = false;
    if (!s_bqDisplayLogged && (dispfb64 != 0 || display64 != 0))
    {
        s_bqDisplayLogged = true;
        ps2xSafeLog("[probe] bq display DISPFB=0x%016llX DISPLAY=0x%016llX -> w=%u h=%u fbw=%u psm=%u\n",
                    (unsigned long long)dispfb64, (unsigned long long)display64, dispW_bq, dispH_bq, fbw_bq, psm_bq);
    }

    const char *cropEnv = std::getenv("PS2X_CROP_PRESENT");
    const bool doCrop = (!cropEnv || std::strcmp(cropEnv, "0") != 0);
    if (doCrop)
    {
        if (height > dispH_bq) height = dispH_bq;
        if (!s_scratch.empty() && s_scratch.size() >= static_cast<size_t>(FB_WIDTH) * dispH_bq * 4u)
        {
            size_t validBytes = static_cast<size_t>(FB_WIDTH) * dispH_bq * 4u;
            if (validBytes < s_scratch.size())
            {
                std::memset(s_scratch.data() + validBytes, 0, s_scratch.size() - validBytes);
            }
        }
    }

    std::fill(s_uploadBuffer.begin(), s_uploadBuffer.end(), 0u);
    if (!s_scratch.empty() && width != 0u && height != 0u)
    {
        const uint32_t copyWidth = std::min<uint32_t>(width, FB_WIDTH);
        const uint32_t copyHeight = std::min<uint32_t>(height, FB_HEIGHT);
        const size_t srcRowBytes = static_cast<size_t>(width) * 4u;
        const size_t dstRowBytes = static_cast<size_t>(FB_WIDTH) * 4u;
        const size_t copyRowBytes = static_cast<size_t>(copyWidth) * 4u;
        for (uint32_t y = 0; y < copyHeight; ++y)
        {
            const size_t srcOffset = static_cast<size_t>(y) * srcRowBytes;
            const size_t dstOffset = static_cast<size_t>(y) * dstRowBytes;
            if (srcOffset + copyRowBytes > s_scratch.size() ||
                dstOffset + copyRowBytes > s_uploadBuffer.size())
            {
                break;
            }
            std::memcpy(s_uploadBuffer.data() + dstOffset, s_scratch.data() + srcOffset, copyRowBytes);
        }
    }

    if (ps2xSdlActive()) // SDL-FE
        ps2xSdlUploadFrame(s_uploadBuffer.data(), FB_WIDTH, FB_HEIGHT, FB_WIDTH * 4u);
    else
        UpdateTexture(tex, s_uploadBuffer.data());
    probe_ae::onBwFramePresented(width, height, s_uploadBuffer.data(), rt ? rt->memory().getRDRAM() : nullptr, rt);
    outWidth = width;
    outHeight = height;
    s_hasUploadedFrame = true;
    ps2_diag::DiagSampler::onFrame(rt, currentTick, s_uploadBuffer, displayFbp, sourceFbp, width, height);

    static uint64_t s_lastDumpTick = std::numeric_limits<uint64_t>::max();
    static uint32_t s_frameDumpCount = 0u;
    static uint32_t s_vramDumpCount = 0u;

    if (dumpTick != s_lastDumpTick)
    {
        s_lastDumpTick = dumpTick;
        const char *dumpFramesEnv = std::getenv("PS2X_DUMP_FRAMES");
        if (dumpFramesEnv && dumpFramesEnv[0] != '\0' && s_frameDumpCount < 20u)
        {
            int n = 0;
            try { n = std::stoi(dumpFramesEnv); } catch (...) { n = 0; }
            if (dumpTick == 1u || dumpTick == 10u || dumpTick == 100u || (n > 0 && (dumpTick % static_cast<uint64_t>(n) == 0u)))
            {
                std::filesystem::create_directories("frames");
                const std::string framePath = "frames/frame_" + std::to_string(dumpTick) + ".png";
                const uint32_t dumpW = FB_WIDTH;
                const uint32_t dumpH = (height != 0u) ? std::min<uint32_t>(height, FB_HEIGHT) : DEFAULT_DISPLAY_HEIGHT;

                uint32_t nonBlackPixels = 0u;
                std::vector<uint8_t> dumpPixels(dumpW * dumpH * 4u);
                for (uint32_t y = 0; y < dumpH; ++y)
                {
                    const uint8_t *srcRow = s_uploadBuffer.data() + y * FB_WIDTH * 4u;
                    uint8_t *dstRow = dumpPixels.data() + y * dumpW * 4u;
                    for (uint32_t x = 0; x < dumpW; ++x)
                    {
                        const uint8_t r = srcRow[x * 4u + 0];
                        const uint8_t g = srcRow[x * 4u + 1];
                        const uint8_t b = srcRow[x * 4u + 2];
                        const uint8_t a = srcRow[x * 4u + 3];
                        dstRow[x * 4u + 0] = r;
                        dstRow[x * 4u + 1] = g;
                        dstRow[x * 4u + 2] = b;
                        dstRow[x * 4u + 3] = (a != 0u) ? a : 255u;
                        if (r != 0u || g != 0u || b != 0u)
                        {
                            ++nonBlackPixels;
                        }
                    }
                }
                Image frameImg{};
                frameImg.data = dumpPixels.data();
                frameImg.width = static_cast<int>(dumpW);
                frameImg.height = static_cast<int>(dumpH);
                frameImg.mipmaps = 1;
                frameImg.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
                ExportImage(frameImg, framePath.c_str());

                const auto &regs = rt->memory().gs();
                ps2xSafeLog( "[frame-dump] tick=%llu width=%u height=%u non_black=%u DISPFB1=0x%016llx DISPLAY1=0x%016llx DISPFB2=0x%016llx DISPLAY2=0x%016llx\n",
                             static_cast<unsigned long long>(dumpTick),
                             dumpW,
                             dumpH,
                             nonBlackPixels,
                             static_cast<unsigned long long>(regs.dispfb1),
                             static_cast<unsigned long long>(regs.display1),
                             static_cast<unsigned long long>(regs.dispfb2),
                             static_cast<unsigned long long>(regs.display2));
                std::fflush(stderr);
                ++s_frameDumpCount;
            }
        }

        const char *dumpVramEnv = std::getenv("PS2X_DUMP_VRAM");
        if (dumpVramEnv && std::strcmp(dumpVramEnv, "1") == 0 && s_vramDumpCount < 20u)
        {
            int n = 0;
            const char *dumpFramesEnv = std::getenv("PS2X_DUMP_FRAMES");
            if (dumpFramesEnv && dumpFramesEnv[0] != '\0')
            {
                try { n = std::stoi(dumpFramesEnv); } catch (...) { n = 0; }
            }
            if (dumpTick == 1u || dumpTick == 10u || dumpTick == 100u || (n > 0 && (dumpTick % static_cast<uint64_t>(n) == 0u)))
            {
                std::filesystem::create_directories("frames");
                const std::string vramPath = "frames/vram_" + std::to_string(dumpTick) + ".png";
                std::vector<uint8_t> vramRgba(1024 * 1024 * 4, 255);
                uint32_t vramNonBlack = 0u;
                const uint32_t baseBlock = displayFbp * 32u;
                for (uint32_t vy = 0; vy < 1024; ++vy)
                {
                    for (uint32_t vx = 0; vx < 1024; ++vx)
                    {
                        const uint32_t val = rt->gs().ReadVram(GS_PSM_CT32, baseBlock, 16u, vx, vy);
                        const uint8_t r = static_cast<uint8_t>(val & 0xFFu);
                        const uint8_t g = static_cast<uint8_t>((val >> 8u) & 0xFFu);
                        const uint8_t b = static_cast<uint8_t>((val >> 16u) & 0xFFu);
                        const size_t idx = (static_cast<size_t>(vy) * 1024u + vx) * 4u;
                        vramRgba[idx + 0] = r;
                        vramRgba[idx + 1] = g;
                        vramRgba[idx + 2] = b;
                        vramRgba[idx + 3] = 255u;
                        if (r != 0u || g != 0u || b != 0u)
                        {
                            ++vramNonBlack;
                        }
                    }
                }
                Image vramImg{};
                vramImg.data = vramRgba.data();
                vramImg.width = 1024;
                vramImg.height = 1024;
                vramImg.mipmaps = 1;
                vramImg.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
                ExportImage(vramImg, vramPath.c_str());

                ps2xSafeLog( "[vram-dump] tick=%llu displayFbp=%u baseBlock=%u non_black=%u path=%s\n",
                             static_cast<unsigned long long>(dumpTick),
                             displayFbp,
                             baseBlock,
                             vramNonBlack,
                             vramPath.c_str());
                std::fflush(stderr);
                ++s_vramDumpCount;
            }
        }
    }
}

extern void ps2xLoadConfig(); // FEAT-CFG
PS2Runtime::PS2Runtime()
{
    s_activeRuntime.store(this, std::memory_order_release); // PROBE-E8a
    ps2xLoadConfig(); // FEAT-CFG
    m_iopHost = std::make_unique<PS2IopHostAdapter>(*this);
    m_iopSubsystem = std::make_unique<ps2x::iop::IopSubsystem>(*m_iopHost);

    m_eeScheduler = std::make_unique<EeScheduler>(*this);

    // Assign rather than memset: R5900Context's constructor zeroes itself and
    // then applies the COP0 reset values, which a memset here would discard.
    m_cpuContext = R5900Context{};

    // R0 is always zero in MIPS
    m_cpuContext.r[0] = _mm_set1_epi32(0);
    m_cpuContext.vu0_vf[0] = _mm_set_ps(1.0f, 0.0f, 0.0f, 0.0f);
    m_cpuContext.vu0_q = 1.0f;
    m_cpuContext.vu0_r = _mm_castsi128_ps(_mm_set1_epi32(0x3F800000));

    // Stack pointer (SP) and global pointer (GP) will be set by the loaded ELF

    m_loadedModules.clear();
    m_guestHeapBlocks.clear();
    s_exGlobalRdram = m_memory.getRDRAM();

    if (isVu3dProbeEnabled())
    {
        static bool s_fpuTestDone = false;
        if (!s_fpuTestDone)
        {
            s_fpuTestDone = true;
            auto p_f = [](const char *op, const char *in_str, float val) {
                uint32_t u = std::bit_cast<uint32_t>(val);
                std::printf("[probe] ex fpu %s in=%s out=0x%08X\n", op, in_str, u);
            };
            auto p_i = [](const char *op, const char *in_str, int32_t val) {
                uint32_t u = static_cast<uint32_t>(val);
                std::printf("[probe] ex fpu %s in=%s out=0x%08X\n", op, in_str, u);
            };

            p_f("div.s", "0/0", FPU_DIV_S(0.0f, 0.0f));
            p_f("div.s", "1/0", FPU_DIV_S(1.0f, 0.0f));
            p_f("div.s", "-1/0", FPU_DIV_S(-1.0f, 0.0f));
            p_f("sqrt.s", "0", FPU_SQRT_S(0.0f));
            p_f("sqrt.s", "-1", FPU_SQRT_S(-1.0f));
            p_f("rsqrt.s", "1/sqrt(0)", FPU_RSQRT_S(1.0f, 0.0f));
            p_f("mul.s", "1e30*1e30", FPU_MUL_S(1e30f, 1e30f));
            p_f("add.s", "1e30+1e30", FPU_ADD_S(1e30f, 1e30f));
            p_i("cvt.w.s", "1e20", FPU_CVT_W_S(1e20f));
            p_i("cvt.w.s", "NaN", FPU_CVT_W_S(std::numeric_limits<float>::quiet_NaN()));
            p_f("cvt.s.w", "0x7FFFFFFF", FPU_CVT_S_W(0x7FFFFFFF));
            std::fflush(stdout);
        }

        static bool s_eyTestDone = false;
        if (!s_eyTestDone)
        {
            s_eyTestDone = true;
            __m128 test_vf0 = _mm_set_ps(1.0f, 0.0f, 0.0f, 0.0f);
            __m128 test_vf2 = _mm_castsi128_ps(_mm_set1_epi32(0x12345678));

            // 0x169144: vsub.xzw $vf2, $vf0, $vf0
            {
                __m128 res = PS2_VSUB(test_vf0, test_vf0);
                __m128i mask = _mm_set_epi32(-1, -1, 0, -1);
                test_vf2 = PS2_VBLEND(test_vf2, res, _mm_castsi128_ps(mask));
            }

            // 0x16915c: vaddw.y $vf2, $vf0, $vf0w
            {
                __m128 res = PS2_VADD(test_vf0, _mm_shuffle_ps(test_vf0, test_vf0, _MM_SHUFFLE(3, 3, 3, 3)));
                __m128i mask = _mm_set_epi32(0, 0, -1, 0);
                test_vf2 = _mm_blendv_ps(test_vf2, res, _mm_castsi128_ps(mask));
            }

            alignas(16) uint32_t outWords[4]{};
            _mm_storeu_si128(reinterpret_cast<__m128i *>(outWords), _mm_castps_si128(test_vf2));

            std::printf("[probe] ey vuop vf2=%08X %08X %08X %08X\n",
                        outWords[0], outWords[1], outWords[2], outWords[3]);
            std::fflush(stdout);
        }
    }
    m_guestHeapBase = kGuestHeapDefaultBase;
    m_guestHeapEnd = kGuestHeapDefaultBase;
    m_guestHeapLimit = std::min(kGuestHeapHardLimit, PS2_RAM_SIZE);
    m_guestHeapSuggestedBase = kGuestHeapDefaultBase;
    m_guestHeapConfigured = false;
    // The main thread stack occupies [0x01FA0000, 0x02000000] (SetupThread: stack base=0x01FA0000, size=0x60000).
    // Async callback stacks MUST NOT collide with the main thread's live stack frames.
    // They are placed below the main stack in [0x01F00000, 0x01FA0000].
    // C333: async callback stacks used to be carved below 0x01FA0000, on top of the game's staged files (character.pck.sz
    // tail, monkeydb). They now live in the otherwise unused EE kernel area [0x000C8000, 0x000F8000) (12 x 16 KB).
    constexpr uint32_t kDefaultAsyncCallbackStackTop = 0x000F8000u;
    m_asyncCallbackStackFloor = 0x000C8000u;
    m_asyncCallbackStackTop = kDefaultAsyncCallbackStackTop;
}

void PS2Runtime::setDebugUiCallbacks(DebugUiCallback initCallback,
                                     DebugUiCallback drawCallback,
                                     DebugUiCallback shutdownCallback,
                                     void *userData)
{
    if (m_debugUiInitialized && m_debugUiShutdownCallback)
    {
        m_debugUiShutdownCallback(*this, m_debugUiUserData);
        m_debugUiInitialized = false;
    }

    m_debugUiInitCallback = initCallback;
    m_debugUiDrawCallback = drawCallback;
    m_debugUiShutdownCallback = shutdownCallback;
    m_debugUiUserData = userData;
}

static void stopIopWorker(); // PERF-IOP1

PS2Runtime::~PS2Runtime()
{
    s_activeRuntime.store(nullptr, std::memory_order_release); // PROBE-E8a
    try
    {
        extern void ps2xLevelHoldShutdown(); // FEAT-T104
    ps2xLevelHoldShutdown(); // FEAT-T104
    requestStop();
        stopIopWorker(); // PERF-IOP1
        m_iopSubsystem.reset();
        m_iopHost.reset();
#if defined(PLATFORM_VITA)
        m_audioBackend.stopAll();
        m_audioBackend.setAudioReady(false);
#else
        ps2x::audio::stopSpu2Output(); // PERF-AU2
        if (ps2xSdlActive()) // SDL-FE
        {
            m_audioBackend.setAudioReady(false);
        }
        else if (IsAudioDeviceReady())
        {
            CloseAudioDevice();
            m_audioBackend.setAudioReady(false);
        }
#endif
        if (m_debugUiInitialized && m_debugUiShutdownCallback)
        {
            m_debugUiShutdownCallback(*this, m_debugUiUserData);
            m_debugUiInitialized = false;
        }

        if (ps2xSdlActive()) // SDL-FE
        {
            ps2xSdlShutdown();
        }
        else if (IsWindowReady())
        {
            CloseWindow();
        }

        m_loadedModules.clear();
        ps2xDiscordStop(); // FEAT-DRP
    }
    catch (const std::exception &e)
    {
        std::cerr << "[~PS2Runtime] cleanup exception: " << e.what() << std::endl;
    }
    catch (...)
    {
        std::cerr << "[~PS2Runtime] cleanup exception: unknown" << std::endl;
    }
}

enum class IopClock // PERF-IOP1
{ // PERF-IOP1
    Ee, // PERF-IOP1
    RealTime // PERF-IOP1
}; // PERF-IOP1

static bool isIopThreadEnabled() noexcept // PERF-IOP1
{ // PERF-IOP1
    static const bool enabled = []() -> bool { // PERF-IOP1
        const char *env = std::getenv("PS2X_IOP_THREAD"); // PERF-IOP1
        return !env || env[0] == '\0' || std::strcmp(env, "0") != 0; // PERF-IOP1
    }(); // PERF-IOP1
    return enabled; // PERF-IOP1
} // PERF-IOP1

static IopClock getIopClockMode() noexcept // PERF-IOP1
{ // PERF-IOP1
    static const IopClock mode = []() -> IopClock { // PERF-IOP1
        const char *env = std::getenv("PS2X_IOP_CLOCK"); // PERF-IOP1
        return (env && std::strcmp(env, "realtime") == 0) ? IopClock::RealTime : IopClock::Ee; // PERF-IOP1
    }(); // PERF-IOP1
    return mode; // PERF-IOP1
} // PERF-IOP1

struct IopWorker // PERF-IOP1
{ // PERF-IOP1
    std::thread th; // PERF-IOP1
    std::recursive_mutex mtx; // PERF-IOP1
    std::condition_variable_any cv; // PERF-IOP1
    std::atomic<uint64_t> credit{0}; // PERF-IOP1
    std::atomic<bool> stop{false}; // PERF-IOP1
    bool started = false; // PERF-IOP1
}; // PERF-IOP1
static IopWorker s_iopWorker; // PERF-IOP1

static void startIopWorker(ps2x::iop::IopSubsystem *iop) // PERF-IOP1
{ // PERF-IOP1
    if (s_iopWorker.started || !iop) // PERF-IOP1
        return; // PERF-IOP1
    s_iopWorker.stop.store(false, std::memory_order_relaxed); // PERF-IOP1
    s_iopWorker.started = true; // PERF-IOP1
    s_iopWorker.th = std::thread([iop]() { // PERF-IOP1
        ThreadNaming::SetCurrentThreadName("IOP"); // PERF-IOP1
        const IopClock clockMode = getIopClockMode(); // PERF-IOP1
        auto lastTime = std::chrono::steady_clock::now(); // PERF-IOP1
        while (!s_iopWorker.stop.load(std::memory_order_acquire)) // PERF-IOP1
        { // PERF-IOP1
            { // PERF-IOP1
                std::unique_lock<std::recursive_mutex> lk(s_iopWorker.mtx); // PERF-IOP1
                const uint64_t stallT0 = __rdtsc(); // PROBE-STALL1
                s_iopWorker.cv.wait_for(lk, std::chrono::milliseconds(1), [&]() { // PERF-IOP1
                    return s_iopWorker.stop.load(std::memory_order_acquire) || // PERF-IOP1
                           (clockMode == IopClock::Ee && s_iopWorker.credit.load(std::memory_order_relaxed) >= 16384ull); // PERF-IOP1
                }); // PERF-IOP1
                g_stallTicks[3].fetch_add(__rdtsc() - stallT0, std::memory_order_relaxed); // PROBE-STALL1
            } // PERF-IOP1
            if (s_iopWorker.stop.load(std::memory_order_acquire)) // PERF-IOP1
                break; // PERF-IOP1
            uint64_t c = 0; // PERF-IOP1
            if (clockMode == IopClock::RealTime) // PERF-IOP1
            { // PERF-IOP1
                s_iopWorker.credit.store(0, std::memory_order_relaxed); // PERF-IOP1
                const auto now = std::chrono::steady_clock::now(); // PERF-IOP1
                const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(now - lastTime).count(); // PERF-IOP1
                lastTime = now; // PERF-IOP1
                if (ns > 0) // PERF-IOP1
                { // PERF-IOP1
                    c = static_cast<uint64_t>((static_cast<double>(ns) * 294912000.0) / 1e9); // PERF-IOP1
                } // PERF-IOP1
            } // PERF-IOP1
            else // PERF-IOP1
            { // PERF-IOP1
                c = s_iopWorker.credit.exchange(0, std::memory_order_acq_rel); // PERF-IOP1
            } // PERF-IOP1
            constexpr uint64_t kChunk = 16384ull; // PERF-IOP1
            while (c > 0 && !s_iopWorker.stop.load(std::memory_order_acquire)) // PERF-IOP1
            { // PERF-IOP1
                const uint64_t step = (c > kChunk) ? kChunk : c; // PERF-IOP1
                c -= step; // PERF-IOP1
                std::lock_guard<std::recursive_mutex> lk(s_iopWorker.mtx); // PERF-IOP1
                iop->runEeCycles(step); // PERF-IOP1
            } // PERF-IOP1
        } // PERF-IOP1
    }); // PERF-IOP1
} // PERF-IOP1

static void stopIopWorker() // PERF-IOP1
{ // PERF-IOP1
    if (!s_iopWorker.started) // PERF-IOP1
        return; // PERF-IOP1
    { // PERF-IOP1
        std::lock_guard<std::recursive_mutex> lk(s_iopWorker.mtx); // PERF-IOP1
        s_iopWorker.stop.store(true, std::memory_order_release); // PERF-IOP1
    } // PERF-IOP1
    s_iopWorker.cv.notify_all(); // PERF-IOP1
    if (s_iopWorker.th.joinable()) // PERF-IOP1
    { // PERF-IOP1
        s_iopWorker.th.join(); // PERF-IOP1
    } // PERF-IOP1
    s_iopWorker.credit.store(0, std::memory_order_relaxed); // PERF-IOP1
    s_iopWorker.stop.store(false, std::memory_order_relaxed); // PERF-IOP1
    s_iopWorker.started = false; // PERF-IOP1
} // PERF-IOP1

ps2x::iop::ModuleLoadResult PS2Runtime::loadIopModule(std::string_view path, const void *arguments, uint32_t argumentSize)
{
    std::unique_lock<std::recursive_mutex> iopLock(s_iopWorker.mtx, std::defer_lock); // PERF-IOP1
    if (isIopThreadEnabled()) iopLock.lock(); // PERF-IOP1
    auto scope = m_iopHost->enterCall(nullptr, m_memory.getRDRAM());
    return m_iopSubsystem->loadModule(path, arguments, argumentSize);
}

ps2x::iop::ModuleLoadResult PS2Runtime::loadIopModuleBuffer(uint32_t guestAddress, const void *arguments, uint32_t argumentSize)
{
    std::unique_lock<std::recursive_mutex> iopLock(s_iopWorker.mtx, std::defer_lock); // PERF-IOP1
    if (isIopThreadEnabled()) iopLock.lock(); // PERF-IOP1
    auto scope = m_iopHost->enterCall(nullptr, m_memory.getRDRAM());
    return m_iopSubsystem->loadModuleBuffer(guestAddress, arguments, argumentSize);
}

bool PS2Runtime::stopIopModule(int32_t moduleId, int32_t *result)
{
    std::unique_lock<std::recursive_mutex> iopLock(s_iopWorker.mtx, std::defer_lock); // PERF-IOP1
    if (isIopThreadEnabled()) iopLock.lock(); // PERF-IOP1
    auto scope = m_iopHost->enterCall(nullptr, m_memory.getRDRAM());
    return m_iopSubsystem->stopModule(moduleId, result);
}

ps2x::iop::RpcAbi PS2Runtime::selectIopRpcAbi(const ps2x::iop::RpcAbiRequest &request) const
{
    std::unique_lock<std::recursive_mutex> iopLock(s_iopWorker.mtx, std::defer_lock); // PERF-IOP1
    if (isIopThreadEnabled()) iopLock.lock(); // PERF-IOP1
    return m_iopSubsystem->selectRpcAbi(request);
}

bool PS2Runtime::canBindIopRpc(uint32_t sid) const noexcept
{
    std::unique_lock<std::recursive_mutex> iopLock(s_iopWorker.mtx, std::defer_lock); // PERF-IOP1
    if (isIopThreadEnabled()) iopLock.lock(); // PERF-IOP1
    return m_iopSubsystem->canBindRpc(sid);
}

ps2x::iop::RpcResult PS2Runtime::handleIopRpc(uint8_t *rdram, R5900Context *ctx, ps2x::iop::RpcRequest request)
{
    std::unique_lock<std::recursive_mutex> iopLock(s_iopWorker.mtx, std::defer_lock); // PERF-IOP1
    if (isIopThreadEnabled()) // PERF-IOP1
    { // PERF-IOP1
        iopLock.lock(); // PERF-IOP1
        const uint64_t pending = s_iopWorker.credit.exchange(0, std::memory_order_acq_rel); // PERF-IOP1
        if (pending > 0 && m_iopSubsystem) // PERF-IOP1
        { // PERF-IOP1
            m_iopSubsystem->runEeCycles(pending); // PERF-IOP1
        } // PERF-IOP1
    } // PERF-IOP1
    auto scope = m_iopHost->enterCall(ctx, rdram);
    request.callToken = scope.token();
    return m_iopSubsystem->handleRpc(request);
}

void PS2Runtime::notifyIopSifTransfer(uint8_t *rdram, const ps2x::iop::SifTransfer &transfer)
{
    std::unique_lock<std::recursive_mutex> iopLock(s_iopWorker.mtx, std::defer_lock); // PERF-IOP1
    if (isIopThreadEnabled()) // PERF-IOP1
    { // PERF-IOP1
        iopLock.lock(); // PERF-IOP1
        const uint64_t pending = s_iopWorker.credit.exchange(0, std::memory_order_acq_rel); // PERF-IOP1
        if (pending > 0 && m_iopSubsystem) // PERF-IOP1
        { // PERF-IOP1
            m_iopSubsystem->runEeCycles(pending); // PERF-IOP1
        } // PERF-IOP1
    } // PERF-IOP1
    auto scope = m_iopHost->enterCall(nullptr, rdram);
    m_iopSubsystem->onSifTransfer(transfer);
}

void PS2Runtime::advanceIopEeCycles(uint64_t eeCycles) noexcept
{
    if (!isIopThreadEnabled()) // PERF-IOP1
    { // PERF-IOP1
        m_iopSubsystem->runEeCycles(eeCycles); // PERF-IOP1
        return; // PERF-IOP1
    } // PERF-IOP1
    if (!s_iopWorker.started) // PERF-IOP1
    { // PERF-IOP1
        startIopWorker(m_iopSubsystem.get()); // PERF-IOP1
    } // PERF-IOP1
    const uint64_t prev = s_iopWorker.credit.fetch_add(eeCycles, std::memory_order_relaxed); // PERF-IOP1
    if (prev < 16384ull && prev + eeCycles >= 16384ull) // PERF-IOP1
    { // PERF-IOP1
        s_iopWorker.cv.notify_one(); // PERF-IOP1
    } // PERF-IOP1
}

void PS2Runtime::resetIop()
{
    stopIopWorker(); // PERF-IOP1
    std::unique_lock<std::recursive_mutex> iopLock(s_iopWorker.mtx, std::defer_lock); // PERF-IOP1
    if (isIopThreadEnabled()) iopLock.lock(); // PERF-IOP1
    m_iopSubsystem->reset();
}

ps2x::iop::DebugSnapshot PS2Runtime::iopDebugSnapshot() const
{
    std::unique_lock<std::recursive_mutex> iopLock(s_iopWorker.mtx, std::defer_lock); // PERF-IOP1
    if (isIopThreadEnabled()) iopLock.lock(); // PERF-IOP1
    return m_iopSubsystem->debugSnapshot();
}

uint32_t PS2Runtime::allocateIopMemory(uint32_t size, uint32_t alignment)
{
    std::unique_lock<std::recursive_mutex> iopLock(s_iopWorker.mtx, std::defer_lock); // PERF-IOP1
    if (isIopThreadEnabled()) iopLock.lock(); // PERF-IOP1
    return m_iopSubsystem ? m_iopSubsystem->allocateMemory(size, alignment) : 0u;
}

bool PS2Runtime::freeIopMemory(uint32_t address)
{
    std::unique_lock<std::recursive_mutex> iopLock(s_iopWorker.mtx, std::defer_lock); // PERF-IOP1
    if (isIopThreadEnabled()) iopLock.lock(); // PERF-IOP1
    return m_iopSubsystem && m_iopSubsystem->freeMemory(address);
}

bool PS2Runtime::readIopMemory(uint32_t address, void *destination, size_t size) const
{
    std::unique_lock<std::recursive_mutex> iopLock(s_iopWorker.mtx, std::defer_lock); // PERF-IOP1
    if (isIopThreadEnabled()) iopLock.lock(); // PERF-IOP1
    return m_iopSubsystem && m_iopSubsystem->readMemory(address, destination, size);
}

bool PS2Runtime::writeIopMemory(uint32_t address, const void *source, size_t size)
{
    std::unique_lock<std::recursive_mutex> iopLock(s_iopWorker.mtx, std::defer_lock); // PERF-IOP1
    if (isIopThreadEnabled()) iopLock.lock(); // PERF-IOP1
    return m_iopSubsystem && m_iopSubsystem->writeMemory(address, source, size);
}

bool PS2Runtime::zeroIopMemory(uint32_t address, size_t size)
{
    std::unique_lock<std::recursive_mutex> iopLock(s_iopWorker.mtx, std::defer_lock); // PERF-IOP1
    if (isIopThreadEnabled()) iopLock.lock(); // PERF-IOP1
    return m_iopSubsystem && m_iopSubsystem->zeroMemory(address, size);
}

bool PS2Runtime::isIopMemoryRange(uint32_t address, size_t size) const
{
    std::unique_lock<std::recursive_mutex> iopLock(s_iopWorker.mtx, std::defer_lock); // PERF-IOP1
    if (isIopThreadEnabled()) iopLock.lock(); // PERF-IOP1
    return m_iopSubsystem && m_iopSubsystem->isMemoryRange(address, size);
}

static VU1Interpreter s_vu1B(VU1Interpreter::Unit::VU1);
std::function<void(uint32_t startPC, uint32_t top, uint32_t itop, uint8_t *vuData)> g_vu1MscalCallbackB;

extern void ps2xRdSetVram(const uint8_t *vram); // FEAT-RD3

bool PS2Runtime::syncCoreSubsystems()
{
    uint8_t *const rdram = m_memory.getRDRAM();
    uint8_t *const gsVram = m_memory.getGSVRAM();
    ps2xRdSetVram(gsVram); // FEAT-RD3
    if (!rdram || !gsVram)
    {
        return false;
    }

    if (m_boundRdram == rdram && m_boundGSVram == gsVram)
    {
        return true;
    }

    m_gs.init(gsVram, static_cast<uint32_t>(PS2_GS_VRAM_SIZE), &m_memory.gs());
    m_gifArbiter.setProcessPacketFn([this](const uint8_t *data, uint32_t size)
                                    { g_diagGifPacketCount.fetch_add(1, std::memory_order_relaxed); m_gs.processGIFPacket(data, size); });
    m_memory.setGifArbiter(&m_gifArbiter);
    // PERF-HN: with PS2X_VIF1_ASYNC the MSCAL/MSCNT callbacks run on the VIF1 worker: FBRST comes from the job snapshot
    // and the VPU_STAT stop bits reach the EE context through g_vifVpuStatBits (merged at VIF1 fences).
    g_vif1FbrstProvider = [this]() -> uint32_t
    {
        R5900Context *c = m_eeScheduler ? m_eeScheduler->currentContext() : nullptr;
        if (!c)
            c = &m_cpuContext;
        return c->vu0_fbrst & 0xFFFFu;
    };
    g_vif1ApplyVpuStat = [this]()
    {
        const uint32_t bits = g_vifVpuStatBits.load(std::memory_order_acquire);
        if (bits == ~0u)
            return;
        R5900Context *c = m_eeScheduler ? m_eeScheduler->currentContext() : nullptr;
        if (!c)
            c = &m_cpuContext;
        c->vu0_vpu_stat = (c->vu0_vpu_stat & ~0x0600u) | (bits & 0x0600u);
    };
    m_memory.setVu1MscalCallback([this](uint32_t startPC, uint32_t top, uint32_t itop)
                                 {
                                     g_diagMscalCount.fetch_add(1, std::memory_order_relaxed);
                                     const bool onWorker = g_vif1JobFbrst != ~0u;
                                     R5900Context *cpuContext = nullptr;
                                     uint32_t fbrst = g_vif1JobFbrst;
                                     if (!onWorker)
                                     {
                                         cpuContext = m_eeScheduler ? m_eeScheduler->currentContext() : nullptr;
                                         if (!cpuContext)
                                         {
                                             cpuContext = &m_cpuContext;
                                         }
                                         fbrst = cpuContext->vu0_fbrst;
                                     }
                                     m_vu1.state().dBitEnabled = (fbrst & (1u << 10)) != 0u;
                                     m_vu1.state().tBitEnabled = (fbrst & (1u << 11)) != 0u;
                                     m_vu1.execute(m_memory.getVU1Code(), PS2_VU1_CODE_SIZE,
                                                   m_memory.getVU1Data(), PS2_VU1_DATA_SIZE,
                                                   m_gs, &m_memory, startPC, top, itop, 65536);
                                     const uint32_t stopBits = (m_vu1.state().stoppedByD ? 0x0200u : 0u) |
                                                               (m_vu1.state().stoppedByT ? 0x0400u : 0u);
                                     if (onWorker)
                                         g_vifVpuStatBits.store(stopBits, std::memory_order_release);
                                     else
                                         cpuContext->vu0_vpu_stat = (cpuContext->vu0_vpu_stat & ~0x0600u) | stopBits; });
    g_vu1MscalCallbackB = [this](uint32_t startPC, uint32_t top, uint32_t itop, uint8_t *vuData)
    {
        g_diagMscalCount.fetch_add(1, std::memory_order_relaxed);
        const bool onWorker = g_vif1JobFbrst != ~0u;
        R5900Context *cpuContext = nullptr;
        uint32_t fbrst = g_vif1JobFbrst;
        if (!onWorker)
        {
            cpuContext = m_eeScheduler ? m_eeScheduler->currentContext() : nullptr;
            if (!cpuContext)
            {
                cpuContext = &m_cpuContext;
            }
            fbrst = cpuContext->vu0_fbrst;
        }
        s_vu1B.state().dBitEnabled = (fbrst & (1u << 10)) != 0u;
        s_vu1B.state().tBitEnabled = (fbrst & (1u << 11)) != 0u;
        s_vu1B.execute(m_memory.getVU1Code(), PS2_VU1_CODE_SIZE,
                      vuData, PS2_VU1_DATA_SIZE,
                      m_gs, &m_memory, startPC, top, itop, 65536);
    };
    m_memory.setVu1MscntCallback([this](uint32_t top, uint32_t itop)
                                 {
                                     const bool onWorker = g_vif1JobFbrst != ~0u;
                                     R5900Context *cpuContext = nullptr;
                                     uint32_t fbrst = g_vif1JobFbrst;
                                     if (!onWorker)
                                     {
                                         cpuContext = m_eeScheduler ? m_eeScheduler->currentContext() : nullptr;
                                         if (!cpuContext)
                                         {
                                             cpuContext = &m_cpuContext;
                                         }
                                         fbrst = cpuContext->vu0_fbrst;
                                     }
                                     m_vu1.state().dBitEnabled = (fbrst & (1u << 10)) != 0u;
                                     m_vu1.state().tBitEnabled = (fbrst & (1u << 11)) != 0u;
                                     m_vu1.resume(m_memory.getVU1Code(), PS2_VU1_CODE_SIZE,
                                                  m_memory.getVU1Data(), PS2_VU1_DATA_SIZE,
                                                  m_gs, &m_memory, top, itop, 65536);
                                     const uint32_t stopBits = (m_vu1.state().stoppedByD ? 0x0200u : 0u) |
                                                               (m_vu1.state().stoppedByT ? 0x0400u : 0u);
                                     if (onWorker)
                                         g_vifVpuStatBits.store(stopBits, std::memory_order_release);
                                     else
                                         cpuContext->vu0_vpu_stat = (cpuContext->vu0_vpu_stat & ~0x0600u) | stopBits; });
    resetIop();
    m_vu0.reset();
    m_vu1.reset();

    m_boundRdram = rdram;
    m_boundGSVram = gsVram;
    return true;
}

extern "C" void ps2xPerfPtOptOut(); // PERF-PT (defined in probe_prof.cpp)
bool PS2Runtime::initialize(const char *title)
{
    ps2xPerfPtOptOut(); // PERF-PT
    try
    {
        if (!m_memory.initialize())
        {
            std::cerr << "Failed to initialize PS2 memory" << std::endl;
            return false;
        }

        if (!syncCoreSubsystems())
        {
            std::cerr << "Failed to bind runtime core subsystems" << std::endl;
            return false;
        }

        probe_ae::bhInitStartup();
        ps2xMcInit(); // FEAT-DE
        const bool sdlMode = ps2xSdlWanted(); // SDL-FE
#if defined(PLATFORM_VITA)
        InitWindow(HOST_WINDOW_WIDTH, HOST_WINDOW_HEIGHT, title); // raylib vita does not support audio
#else
        int winW = HOST_WINDOW_WIDTH, winH = HOST_WINDOW_HEIGHT; // FEAT-CFG
        if (const char *ws = std::getenv("PS2X_WINDOW_SIZE"))    // FEAT-CFG
        {
            int w = 0, h = 0;
            if (std::sscanf(ws, "%dx%d", &w, &h) == 2 && w > 0 && h > 0)
            {
                winW = w;
                winH = h;
            }
        }
        if (sdlMode) // SDL-FE
        {
            if (!ps2xSdlInit(title, winW, winH))
                return false;
#if defined(PS2X_HAS_SDL3) // RDG3
            const char *sdlRd = std::getenv("PS2X_SDL_RD"); // RDG3
            if (sdlRd && sdlRd[0] == '1') // RDG3
            {
                if (rdgfx_vk::init()) // RDG3
                    std::printf("[rdvk] active\n"); // RDG3
                else // RDG3
                    std::printf("[rdvk] init failed, using classic\n"); // RDG3
            }
#endif // RDG3
            m_audioBackend.setAudioReady(true);
            ps2x::audio::startSpu2Output();
        }
        else
        {
            const char *bgWinEnv = std::getenv("PS2X_WINDOW_BACKGROUND"); // FEAT-BGWIN
            const bool bgWin = bgWinEnv && bgWinEnv[0] == '1';            // FEAT-BGWIN
            if (bgWin)                                                    // FEAT-BGWIN
            {
                std::cerr << "[win] background window mode" << std::endl; // FEAT-BGWIN
                SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_WINDOW_UNFOCUSED); // FEAT-BGWIN
            }
            else
            {
                SetConfigFlags(FLAG_WINDOW_RESIZABLE);
            }
            { // FEAT-CFG
                int msaaReq = 0;
                if (const char *m = std::getenv("PS2X_MSAA"))
                    msaaReq = std::atoi(m);
                const int msaaEff = (msaaReq >= 2) ? 4 : 0;
                if (msaaEff)
                    SetConfigFlags(FLAG_MSAA_4X_HINT);
                std::cerr << "[cfg] msaa requested=" << msaaReq << " effective=" << msaaEff << std::endl;
            }
            InitWindow(winW, winH, title); // FEAT-CFG
#ifdef _WIN32
            if (bgWin) // FEAT-BGWIN
            {
                void *const kBgHwndBottom = (void *)(intptr_t)1;
                constexpr unsigned int kBgSwpNoSize = 0x0001u, kBgSwpNoMove = 0x0002u, kBgSwpNoActivate = 0x0010u;
                ps2x_bgSetWindowPos(GetWindowHandle(), kBgHwndBottom, 0, 0, 0, 0,
                                    kBgSwpNoMove | kBgSwpNoSize | kBgSwpNoActivate); // FEAT-BGWIN
            }
#endif
            InitAudioDevice();
            m_audioBackend.setAudioReady(IsAudioDeviceReady());
            ps2x::audio::startSpu2Output(); // PERF-AU2
        }
#endif
        if (!sdlMode) // SDL-FE
        {
            SetTargetFPS(isPaceEnabled() ? getPaceRlFps() : 60); // FIX-PACE1 // PROBE-PACE5
        }
        const char *sdlUi = sdlMode ? std::getenv("PS2X_SDL_UI") : nullptr; // DBG1
        const bool debugUiWanted = !sdlMode || !(sdlUi && sdlUi[0] == '0'); // DBG1
        if (debugUiWanted && m_debugUiInitCallback) // DBG1
        {
            m_debugUiInitCallback(*this, m_debugUiUserData);
            m_debugUiInitialized = true;
        }

        return true;
    }
    catch (const std::exception &e)
    {
        std::cerr << "Failed to initialize PS2 runtime: " << e.what() << std::endl;
    }
    catch (...)
    {
        std::cerr << "Failed to initialize PS2 runtime: unknown exception" << std::endl;
    }

    return false;
}

static void registerConfigStubs(PS2Runtime &runtime, const std::string &configPath);

namespace probe_ae {
    void onBrFunctionEntry(uint32_t addr, const R5900Context *ctx);
    void onBrFunctionExit(uint32_t addr, const R5900Context *ctx);
    void onBtFunctionEntry(uint32_t addr, const R5900Context *ctx, const uint8_t *rdram);
    void onDc4DEntry(const struct R5900Context *ctx, const uint8_t *rdram);
    void onDc4DecEntry();
}

template<uint32_t Addr>
struct BtProbeWrapper {
    static PS2Runtime::RecompiledFunction s_orig;
    static void thunk(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        probe_ae::onBtFunctionEntry(Addr, ctx, rdram);
        if (s_orig) {
            s_orig(rdram, ctx, runtime);
        }
    }
};
template<uint32_t Addr>
PS2Runtime::RecompiledFunction BtProbeWrapper<Addr>::s_orig = nullptr;

template<uint32_t Addr>
static void installBtProbe(PS2Runtime *rt) {
    if (Addr >= g_ps2RecompiledFunctionTableBase && Addr < g_ps2RecompiledFunctionTableEnd) {
        const uint32_t slot = (Addr - g_ps2RecompiledFunctionTableBase) >> 2;
        BtProbeWrapper<Addr>::s_orig = g_ps2RecompiledFunctionTable[slot];
        if (BtProbeWrapper<Addr>::s_orig) {
            rt->replaceFunction(Addr, &BtProbeWrapper<Addr>::thunk);
        }
    }
}

template<uint32_t Addr>
struct BuPumpWrapper {
    static PS2Runtime::RecompiledFunction s_orig;
    static void thunk(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        probe_ae::BuPreState pre{};
        probe_ae::CbPumpPre cbPre{};
        probe_ae::onBuPumpEntry(ctx, rdram, &pre);
        probe_ae::onCbPumpEntry(ctx, rdram, &cbPre);
        if (s_orig) {
            s_orig(rdram, ctx, runtime);
        }
        probe_ae::onBuPumpExit(ctx, rdram, &pre);
        probe_ae::onCbPumpExit(ctx, rdram, &cbPre);
    }
};
template<uint32_t Addr>
PS2Runtime::RecompiledFunction BuPumpWrapper<Addr>::s_orig = nullptr;

template<uint32_t Addr>
static void installBuPumpProbe(PS2Runtime *rt) {
    if (Addr >= g_ps2RecompiledFunctionTableBase && Addr < g_ps2RecompiledFunctionTableEnd) {
        const uint32_t slot = (Addr - g_ps2RecompiledFunctionTableBase) >> 2;
        BuPumpWrapper<Addr>::s_orig = g_ps2RecompiledFunctionTable[slot];
        if (BuPumpWrapper<Addr>::s_orig) {
            rt->replaceFunction(Addr, &BuPumpWrapper<Addr>::thunk);
        }
    }
}

template<uint32_t Addr>
struct BvReadSubmitWrapper {
    static PS2Runtime::RecompiledFunction s_orig;
    static void thunk(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        probe_ae::onBvReadSubmit(ctx, rdram);
        probe_ae::onCbRingCall(ctx, rdram);
        if (s_orig) {
            s_orig(rdram, ctx, runtime);
        }
    }
};
template<uint32_t Addr>
PS2Runtime::RecompiledFunction BvReadSubmitWrapper<Addr>::s_orig = nullptr;

template<uint32_t Addr>
static void installBvReadSubmitProbe(PS2Runtime *rt) {
    if (Addr >= g_ps2RecompiledFunctionTableBase && Addr < g_ps2RecompiledFunctionTableEnd) {
        const uint32_t slot = (Addr - g_ps2RecompiledFunctionTableBase) >> 2;
        BvReadSubmitWrapper<Addr>::s_orig = g_ps2RecompiledFunctionTable[slot];
        if (BvReadSubmitWrapper<Addr>::s_orig) {
            rt->replaceFunction(Addr, &BvReadSubmitWrapper<Addr>::thunk);
        }
    }
}

template<uint32_t Addr>
struct BzInitWrapper {
    static PS2Runtime::RecompiledFunction s_orig;
    static void thunk(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        probe_ae::onBzInitEntry(ctx, rdram);
        if (s_orig) {
            s_orig(rdram, ctx, runtime);
        }
        probe_ae::onBzInitExit(ctx, rdram);
    }
};
template<uint32_t Addr>
PS2Runtime::RecompiledFunction BzInitWrapper<Addr>::s_orig = nullptr;

template<uint32_t Addr>
static void installBzInitProbe(PS2Runtime *rt) {
    if (Addr >= g_ps2RecompiledFunctionTableBase && Addr < g_ps2RecompiledFunctionTableEnd) {
        const uint32_t slot = (Addr - g_ps2RecompiledFunctionTableBase) >> 2;
        BzInitWrapper<Addr>::s_orig = g_ps2RecompiledFunctionTable[slot];
        if (BzInitWrapper<Addr>::s_orig) {
            rt->replaceFunction(Addr, &BzInitWrapper<Addr>::thunk);
        }
    }
}

template<uint32_t Addr>
struct CbDispWrapper {
    static PS2Runtime::RecompiledFunction s_orig;
    static void thunk(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        probe_ae::CbDispPre pre{};
        probe_ae::onCbDispEntry(ctx, rdram, &pre);
        if (s_orig) {
            s_orig(rdram, ctx, runtime);
        }
        probe_ae::onCbDispExit(ctx, rdram, &pre);
    }
};
template<uint32_t Addr>
PS2Runtime::RecompiledFunction CbDispWrapper<Addr>::s_orig = nullptr;

template<uint32_t Addr>
static void installCbDispProbe(PS2Runtime *rt) {
    if (Addr >= g_ps2RecompiledFunctionTableBase && Addr < g_ps2RecompiledFunctionTableEnd) {
        const uint32_t slot = (Addr - g_ps2RecompiledFunctionTableBase) >> 2;
        CbDispWrapper<Addr>::s_orig = g_ps2RecompiledFunctionTable[slot];
        if (CbDispWrapper<Addr>::s_orig) {
            rt->replaceFunction(Addr, &CbDispWrapper<Addr>::thunk);
        }
    }
}

template<uint32_t Addr>
struct Cc3F7780Wrapper {
    static PS2Runtime::RecompiledFunction s_orig;
    static void thunk(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        uint32_t a0 = getRegU32(ctx, 4);
        if (s_orig) {
            s_orig(rdram, ctx, runtime);
        }
        probe_ae::onCc3F7780Exit(ctx, rdram, a0);
    }
};
template<uint32_t Addr>
PS2Runtime::RecompiledFunction Cc3F7780Wrapper<Addr>::s_orig = nullptr;

template<uint32_t Addr>
struct Cc3F7850Wrapper {
    static PS2Runtime::RecompiledFunction s_orig;
    static void thunk(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        probe_ae::onCc3F7850Entry(ctx, rdram);
        if (s_orig) {
            s_orig(rdram, ctx, runtime);
        }
    }
};
template<uint32_t Addr>
PS2Runtime::RecompiledFunction Cc3F7850Wrapper<Addr>::s_orig = nullptr;

template<uint32_t Addr>
static void installCcProbes(PS2Runtime *rt) {
    if constexpr (Addr == 0x003F7780u) {
        const uint32_t slot = (Addr - g_ps2RecompiledFunctionTableBase) >> 2;
        Cc3F7780Wrapper<Addr>::s_orig = g_ps2RecompiledFunctionTable[slot];
        if (Cc3F7780Wrapper<Addr>::s_orig) {
            rt->replaceFunction(Addr, &Cc3F7780Wrapper<Addr>::thunk);
        }
    } else if constexpr (Addr == 0x003F7850u) {
        const uint32_t slot = (Addr - g_ps2RecompiledFunctionTableBase) >> 2;
        Cc3F7850Wrapper<Addr>::s_orig = g_ps2RecompiledFunctionTable[slot];
        if (Cc3F7850Wrapper<Addr>::s_orig) {
            rt->replaceFunction(Addr, &Cc3F7850Wrapper<Addr>::thunk);
        }
    }
}
template<uint32_t Addr>
struct CbGenericCallWrapper {
    static PS2Runtime::RecompiledFunction s_orig;
    static void thunk(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        if constexpr (Addr == 0x001DB31Cu) {
            probe_ae::onCbCid1Submit(ctx, rdram);
        }
        if (s_orig) {
            s_orig(rdram, ctx, runtime);
        }
    }
};
template<uint32_t Addr>
PS2Runtime::RecompiledFunction CbGenericCallWrapper<Addr>::s_orig = nullptr;

template<uint32_t Addr>
static void installCbGenericCallProbe(PS2Runtime *rt) {
    if (Addr >= g_ps2RecompiledFunctionTableBase && Addr < g_ps2RecompiledFunctionTableEnd) {
        const uint32_t slot = (Addr - g_ps2RecompiledFunctionTableBase) >> 2;
        CbGenericCallWrapper<Addr>::s_orig = g_ps2RecompiledFunctionTable[slot];
        if (CbGenericCallWrapper<Addr>::s_orig) {
            rt->replaceFunction(Addr, &CbGenericCallWrapper<Addr>::thunk);
        }
    }
}

template<uint32_t Addr>
struct BrProbeWrapper {
    static PS2Runtime::RecompiledFunction s_orig;
    static void thunk(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        probe_ae::onBrFunctionEntry(Addr, ctx);
        if (s_orig) {
            s_orig(rdram, ctx, runtime);
        }
        probe_ae::onBrFunctionExit(Addr, ctx);
    }
};
template<uint32_t Addr>
PS2Runtime::RecompiledFunction BrProbeWrapper<Addr>::s_orig = nullptr;

template<uint32_t Addr>
static void installBrProbe(PS2Runtime *rt) {
    if (Addr >= g_ps2RecompiledFunctionTableBase && Addr < g_ps2RecompiledFunctionTableEnd) {
        const uint32_t slot = (Addr - g_ps2RecompiledFunctionTableBase) >> 2;
        BrProbeWrapper<Addr>::s_orig = g_ps2RecompiledFunctionTable[slot];
        if (BrProbeWrapper<Addr>::s_orig) {
            rt->replaceFunction(Addr, &BrProbeWrapper<Addr>::thunk);
        }
    }
}


bool PS2Runtime::loadELF(const std::string &elfPath)
{
    configureIoPathsFromElf(elfPath);

    std::ifstream file(elfPath, std::ios::binary);
    if (!file)
    {
        std::cerr << "Failed to open ELF file: " << elfPath << std::endl;
        return false;
    }

    file.seekg(0, std::ios::end);
    const std::streamoff fileSize = file.tellg();
    if (fileSize < static_cast<std::streamoff>(sizeof(ElfHeader)))
    {
        std::cerr << "ELF file is too small: " << elfPath << std::endl;
        return false;
    }
    file.seekg(0, std::ios::beg);

    ElfHeader header{};
    if (!file.read(reinterpret_cast<char *>(&header), sizeof(header)))
    {
        std::cerr << "Failed to read ELF header from: " << elfPath << std::endl;
        return false;
    }

    if (header.magic != ELF_MAGIC)
    {
        std::cerr << "Invalid ELF magic number" << std::endl;
        return false;
    }

    if (header.elf_class != 1u || header.endianness != 1u)
    {
        std::cerr << "Unsupported ELF format (expected 32-bit little-endian)." << std::endl;
        return false;
    }

    if (header.machine != EM_MIPS || header.type != ET_EXEC)
    {
        std::cerr << "Not a MIPS executable ELF file" << std::endl;
        return false;
    }

    if (header.phnum != 0u && header.phentsize < sizeof(ProgramHeader))
    {
        std::cerr << "Unsupported ELF program-header entry size: " << header.phentsize << std::endl;
        return false;
    }

    const uint64_t programHeaderTableEnd =
        static_cast<uint64_t>(header.phoff) +
        static_cast<uint64_t>(header.phnum) * static_cast<uint64_t>(header.phentsize);
    if (programHeaderTableEnd > static_cast<uint64_t>(fileSize))
    {
        std::cerr << "ELF program-header table is out of range." << std::endl;
        return false;
    }

    m_cpuContext.pc = header.entry;
    m_debugPc.store(m_cpuContext.pc, std::memory_order_relaxed);

    uint32_t maxLoadedRdramEnd = kGuestHeapDefaultBase;
    uint32_t moduleBase = std::numeric_limits<uint32_t>::max();
    uint32_t moduleEnd = 0u;
    bool loadedAnySegment = false;

    for (uint16_t i = 0; i < header.phnum; i++)
    {
        const uint64_t phOffset =
            static_cast<uint64_t>(header.phoff) +
            static_cast<uint64_t>(i) * static_cast<uint64_t>(header.phentsize);
        if (phOffset + sizeof(ProgramHeader) > static_cast<uint64_t>(fileSize))
        {
            std::cerr << "ELF program header " << i << " is out of range." << std::endl;
            return false;
        }

        ProgramHeader ph{};
        file.seekg(static_cast<std::streamoff>(phOffset), std::ios::beg);
        if (!file.read(reinterpret_cast<char *>(&ph), sizeof(ph)))
        {
            std::cerr << "Failed to read ELF program header " << i << std::endl;
            return false;
        }

        if (ph.type != PT_LOAD || ph.memsz == 0u)
        {
            continue;
        }

        if (ph.filesz > ph.memsz)
        {
            std::cerr << "ELF segment " << i << " has filesz > memsz." << std::endl;
            return false;
        }

        const uint64_t segmentFileEnd = static_cast<uint64_t>(ph.offset) + static_cast<uint64_t>(ph.filesz);
        if (segmentFileEnd > static_cast<uint64_t>(fileSize))
        {
            std::cerr << "ELF segment " << i << " exceeds file bounds." << std::endl;
            return false;
        }

        const bool scratch =
            ph.vaddr >= PS2_SCRATCHPAD_BASE &&
            ph.vaddr < (PS2_SCRATCHPAD_BASE + PS2_SCRATCHPAD_SIZE);

        uint32_t physAddr = 0u;
        try
        {
            physAddr = m_memory.translateAddress(ph.vaddr);
        }
        catch (const std::exception &e)
        {
            std::cerr << "Failed to translate ELF segment " << i
                      << " virtual address 0x" << std::hex << ph.vaddr
                      << std::dec << ": " << e.what() << std::endl;
            return false;
        }
        const uint64_t regionSize = scratch ? static_cast<uint64_t>(PS2_SCRATCHPAD_SIZE)
                                            : static_cast<uint64_t>(PS2_RAM_SIZE);
        const uint64_t segmentMemEnd = static_cast<uint64_t>(physAddr) + static_cast<uint64_t>(ph.memsz);
        if (segmentMemEnd > regionSize)
        {
            std::cerr << "ELF segment " << i << " exceeds "
                      << (scratch ? "scratchpad" : "RDRAM")
                      << " bounds (vaddr=0x" << std::hex << ph.vaddr
                      << " memsz=0x" << ph.memsz << std::dec << ")." << std::endl;
            return false;
        }

        uint8_t *destBase = scratch ? m_memory.getScratchpad() : m_memory.getRDRAM();
        if (!destBase)
        {
            std::cerr << "ELF segment " << i << " has no destination memory backing." << std::endl;
            return false;
        }

        uint8_t *dest = destBase + physAddr;
        if (ph.filesz > 0u)
        {
            file.seekg(static_cast<std::streamoff>(ph.offset), std::ios::beg);
            if (!file.read(reinterpret_cast<char *>(dest), ph.filesz))
            {
                std::cerr << "Failed to read ELF segment " << i << " payload." << std::endl;
                return false;
            }
        }

        if (ph.memsz > ph.filesz)
        {
            std::memset(dest + ph.filesz, 0, ph.memsz - ph.filesz);
        }

        RUNTIME_LOG("Loading segment: 0x" << std::hex << ph.vaddr
                                          << " - 0x" << (static_cast<uint64_t>(ph.vaddr) + static_cast<uint64_t>(ph.memsz))
                                          << " (filesz: 0x" << ph.filesz
                                          << ", memsz: 0x" << ph.memsz << ")"
                                          << std::dec << std::endl);

        if (!scratch)
        {
            maxLoadedRdramEnd = std::max(maxLoadedRdramEnd, static_cast<uint32_t>(segmentMemEnd));
        }

        if (ph.flags & 0x1u) // PF_X
        {
            const uint64_t execEnd = static_cast<uint64_t>(ph.vaddr) + static_cast<uint64_t>(ph.filesz);
            if (execEnd <= std::numeric_limits<uint32_t>::max())
            {
                m_memory.registerCodeRegion(ph.vaddr, static_cast<uint32_t>(execEnd));
            }
        }

        loadedAnySegment = true;
        moduleBase = std::min(moduleBase, ph.vaddr);
        const uint64_t segmentVirtualEnd = static_cast<uint64_t>(ph.vaddr) + static_cast<uint64_t>(ph.memsz);
        const uint32_t clampedVirtualEnd =
            (segmentVirtualEnd > std::numeric_limits<uint32_t>::max())
                ? std::numeric_limits<uint32_t>::max()
                : static_cast<uint32_t>(segmentVirtualEnd);
        moduleEnd = std::max(moduleEnd, clampedVirtualEnd);
    }

    if (!loadedAnySegment)
    {
        std::cerr << "ELF contains no loadable PT_LOAD segments." << std::endl;
        return false;
    }

    if (maxLoadedRdramEnd > PS2_RAM_SIZE)
    {
        maxLoadedRdramEnd = PS2_RAM_SIZE;
    }

    const uint32_t paddedEnd = (maxLoadedRdramEnd > (PS2_RAM_SIZE - kGuestHeapSafetyPad))
                                   ? PS2_RAM_SIZE
                                   : (maxLoadedRdramEnd + kGuestHeapSafetyPad);
    const uint32_t suggestedHeapBase = alignGuestHeapValue(paddedEnd, kGuestHeapDefaultAlignment);
    {
        std::lock_guard<std::mutex> lock(m_guestHeapMutex);
        if (!m_guestHeapConfigured)
        {
            const uint32_t hardLimit = std::min(kGuestHeapHardLimit, PS2_RAM_SIZE);
            m_guestHeapSuggestedBase = std::min(suggestedHeapBase, hardLimit);
            m_guestHeapBase = m_guestHeapSuggestedBase;
            m_guestHeapEnd = m_guestHeapSuggestedBase;
            m_guestHeapLimit = hardLimit;
        }
    }
    {
        std::lock_guard<std::mutex> lock(m_asyncCallbackStackMutex);
        m_asyncCallbackStackFloor = 0x000C8000u; // C333 (see constructor)
        m_asyncCallbackStackTop = 0x000F8000u;
    }

    LoadedModule module;
    module.name = elfPath.substr(elfPath.find_last_of("/\\") + 1);
    module.baseAddress = (moduleBase == std::numeric_limits<uint32_t>::max()) ? 0x00100000u : moduleBase;
    module.size = (moduleEnd > module.baseAddress) ? static_cast<size_t>(moduleEnd - module.baseAddress) : 0u;
    module.active = true;

    m_loadedModules.push_back(module);

    uint32_t elfCrc32 = 0u;
    const bool elfCrc32Valid = computeFileCrc32(elfPath, elfCrc32);
    if (!elfCrc32Valid)
    {
        std::cerr << "[ps2xIOP] failed to compute ELF CRC32 for '" << elfPath << "'" << std::endl;
    }
    ps2x::iop::GameIdentity identity;
    identity.elfName = module.name;
    identity.entryPoint = m_cpuContext.pc;
    identity.crc32 = elfCrc32;
    std::string romError;
    if (!m_romDevice.configure(identity, &romError))
    {
        std::cerr << "[ROM0] failed to configure profile: " << romError << std::endl;
        return false;
    }

    stopIopWorker(); // PERF-IOP1
    m_iopSubsystem->reset();

    ps2_game_overrides::applyMatching(*this,
                                      elfPath,
                                      m_cpuContext.pc,
                                      elfCrc32,
                                      elfCrc32Valid);

    // 1. Generic config.toml stub registration
    registerConfigStubs(*this, "config.toml");

    // PERF-GG1: functions the generator folded into neighbours (no table entry) were run by the slow fallback interpreter
    // (log gz: 0x3AB9F0 ~203k entries). Exact native versions of the hot tiny ones (disassembly checked in PCSX2).
    {
        struct GgHost { static uint8_t *p(uint8_t *rdram, uint32_t addr) { return rdram + (addr & 0x01FFFFFFu); } };
        // 0x003AB9F0: if (!(*(float*)0x720240 < f12)) *(q128*)a0 = *(q128*)(a1 + (a2<<4));  (delay slot a1 += a2<<4 always runs)
        replaceFunction(0x003AB9F0u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *) {
            const uint32_t a2s = getRegU32(ctx, 6) << 4;
            const uint32_t a1n = getRegU32(ctx, 5) + a2s;
            float lim = 0.0f;
            std::memcpy(&lim, GgHost::p(rdram, 0x00720240u), 4);
            ctx->f[0] = lim;
            SET_GPR_S32(ctx, 6, static_cast<int32_t>(a2s));
            SET_GPR_U32(ctx, 5, a1n);
            if (!(lim < ctx->f[12]))
            {
                __m128i q = _mm_loadu_si128(reinterpret_cast<const __m128i *>(GgHost::p(rdram, a1n & ~0xFu)));
                _mm_storeu_si128(reinterpret_cast<__m128i *>(GgHost::p(rdram, getRegU32(ctx, 4) & ~0xFu)), q);
                ctx->r[15] = q;
            }
            else
            {
                SET_GPR_U32(ctx, 15, 0x00720240u);
            }
            ctx->pc = getRegU32(ctx, 31);
        });
        // 0x0049EAA8: f0 = f12
        replaceFunction(0x0049EAA8u, [](uint8_t *, R5900Context *ctx, PS2Runtime *) {
            ctx->f[0] = ctx->f[12];
            ctx->pc = getRegU32(ctx, 31);
        });
        // 0x0049EAB0: f0 = f12*f12
        replaceFunction(0x0049EAB0u, [](uint8_t *, R5900Context *ctx, PS2Runtime *) {
            ctx->f[0] = FPU_MUL_S(ctx->f[12], ctx->f[12]);
            ctx->pc = getRegU32(ctx, 31);
        });
        // 0x0049EAB8: ACC = f12+f12; f0 = ACC - f12*f12
        replaceFunction(0x0049EAB8u, [](uint8_t *, R5900Context *ctx, PS2Runtime *) {
            FPU_SET_ACC(ctx, FPU_ADD_S(ctx->f[12], ctx->f[12]));
            ctx->f[0] = FPU_SUB_S(ctx->f_acc, FPU_MUL_S(ctx->f[12], ctx->f[12]));
            ctx->pc = getRegU32(ctx, 31);
        });
        // 0x0049EAC4: f1 = f12*f12; f0 = (f12 - f1) * *(float*)0x6CDAA8; f1 = that float
        replaceFunction(0x0049EAC4u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *) {
            ctx->f[1] = FPU_MUL_S(ctx->f[12], ctx->f[12]);
            SET_GPR_U32(ctx, 15, 0x006CDAA8u);
            ctx->f[0] = FPU_SUB_S(ctx->f[12], ctx->f[1]);
            float k = 0.0f;
            std::memcpy(&k, GgHost::p(rdram, 0x006CDAA8u), 4);
            ctx->f[1] = k;
            ctx->f[0] = FPU_MUL_S(ctx->f[0], ctx->f[1]);
            ctx->pc = getRegU32(ctx, 31);
        });
        // 0x0057F2A0: ring push into 32 entries of {a2,a3} at 0x696D88, index at 0x696E88
        replaceFunction(0x0057F2A0u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *) {
            uint32_t idx = 0;
            std::memcpy(&idx, GgHost::p(rdram, 0x00696E88u), 4);
            uint32_t next = idx + 1u;
            const uint32_t slotAddr = (idx << 3) + 0x00696D88u;
            const uint32_t t4 = (static_cast<int32_t>(next) < 0x20) ? 1u : 0u;
            if (!t4)
                next = 0u;
            const uint32_t a2 = getRegU32(ctx, 6);
            const uint32_t a3 = getRegU32(ctx, 7);
            std::memcpy(GgHost::p(rdram, slotAddr + 4u), &a3, 4);
            std::memcpy(GgHost::p(rdram, slotAddr), &a2, 4);
            std::memcpy(GgHost::p(rdram, 0x00696E88u), &next, 4);
            SET_GPR_U32(ctx, 11, 0x00690000u);
            SET_GPR_U32(ctx, 15, 0x00696D88u);
            SET_GPR_U32(ctx, 14, slotAddr);
            SET_GPR_U32(ctx, 13, next);
            SET_GPR_U32(ctx, 12, t4);
            ctx->pc = getRegU32(ctx, 31);
        });
    }

    ps2xEeGfxDecompInstall(*this); // DECOMP-BM
    ps2xNativeModelInstall(*this); // NATIVE-SKIN1B
    ps2xFreeCamInstall(*this); // FEAT-FREECAM

    // FEAT-SCN5: skip game's drawn shadow overlays while our scenery shadows are active
    {
        static RecompiledFunction s_modelDrawOrig = nullptr;
        s_modelDrawOrig = lookupFunction(0x003B45E8u);
        if (s_modelDrawOrig)
        {
            registerFunction(0x003B45E8u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
                if (ctx->pc == 0x003B45E8u && ps2xSceneryIsShadowModel(GPR_U32(ctx, 5)))
                {
                    if (ps2xEnhanceOn() && !ps2xSceneryKeepGameShadows())
                    {
                        const RdEnhanceSettings enh = ps2xEnhanceSettings();
                        const float sunLen2 = enh.sunDir[0] * enh.sunDir[0] +
                                              enh.sunDir[1] * enh.sunDir[1] +
                                              enh.sunDir[2] * enh.sunDir[2];
                        if (enh.shadows.on && enh.shadows.strength > 0.0f && sunLen2 > 1e-8f)
                        {
                            static std::atomic<uint32_t> s_skipCount{0};
                            static std::atomic<int64_t> s_lastLogMs{0};
                            const uint32_t n = s_skipCount.fetch_add(1u, std::memory_order_relaxed) + 1u;
                            const int64_t nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                                      std::chrono::steady_clock::now().time_since_epoch())
                                                      .count();
                            int64_t prevMs = s_lastLogMs.load(std::memory_order_relaxed);
                            if (nowMs - prevMs >= 1000 && s_lastLogMs.compare_exchange_strong(prevMs, nowMs))
                            {
                                ps2xSafeLog("[scenery] overlay skipped n=%u\n", n);
                            }
                            ctx->pc = GPR_U32(ctx, 31);
                            return;
                        }
                    }
                }
                s_modelDrawOrig(rdram, ctx, runtime);
            });
        }
    }

    // FIX-UI5: tag game UI quads with their layer in PRIM's unused upper bits
    if (const char *uiEnv = std::getenv("PS2X_UI_TAG"); !(uiEnv && uiEnv[0] == '0'))
    {
        static RecompiledFunction s_uiOrig = nullptr;
        s_uiOrig = lookupFunction(0x003B7798u);
        if (s_uiOrig)
        {
            registerFunction(0x003B7798u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
                if (GPR_U32(ctx, 31) == 0x00508D94u)
                {
                    auto host = [rdram](uint32_t a) -> uint8_t * { return rdram + (a & 0x01FFFFF8u) + (a & 7u); };
                    uint32_t base = 0u;
                    std::memcpy(&base, host(0x006AF340u), 4);
                    const uint32_t s3 = GPR_U32(ctx, 19), s2 = GPR_U32(ctx, 18), end = GPR_U32(ctx, 5);
                    const uint32_t layer = (s3 - base) / 0x20u;
                    const uint32_t trailers = (*host(s2 + 1u) != 0 ? 1u : 0u) + ((*host(s2) & 1u) ? 1u : 0u);
                    const uint32_t prim = end - 0x70u - 0x30u * trailers;
                    uint64_t v = 0ull;
                    std::memcpy(&v, host(prim), 8);
                    if (layer < 35u && (v == 0x14Cull || v == 0x15Cull))
                    {
                        v |= static_cast<uint64_t>(0xA500u | layer) << 32;
                        std::memcpy(host(prim), &v, 8);
                    }
                }
                else if (GPR_U32(ctx, 31) == 0x001DF85Cu) // FIX-UI4
                {
                    auto host = [rdram](uint32_t a) -> uint8_t * { return rdram + (a & 0x01FFFFF8u) + (a & 7u); };
                    const uint32_t end = GPR_U32(ctx, 5) & 0x01FFFFFFu;
                    if (end >= 0x100000u)
                    {
                        const uint32_t floorA = (end >= 0x4000u ? (end - 0x4000u) : 0x100000u);
                        const uint32_t minA = floorA > 0x100000u ? floorA : 0x100000u;
                        for (uint32_t a = (end & ~0xFu) - 16u; a >= minA; a -= 16u)
                        {
                            uint64_t v = 0ull, g = 0ull;
                            std::memcpy(&v, host(a), 8);
                            std::memcpy(&g, host(a - 16u), 8);
                            if (g == 0x6400000000008001ull)
                            {
                                if (v == 0x156ull)
                                {
                                    v |= (static_cast<uint64_t>(0xA5FEu) << 32);
                                    std::memcpy(host(a), &v, 8);
                                }
                                else if (v == (0x156ull | (static_cast<uint64_t>(0xA5FEu) << 32)))
                                {
                                    break; // reached an already-tagged earlier run
                                }
                            }
                        }
                    }
                }
                s_uiOrig(rdram, ctx, runtime);
            });
        }
    }
    ps2xDevConsoleInstall(*this); // FEAT-DF

    // 0x003703D4: Early exit check returning non-zero error code -> force return 0
    replaceFunction(0x003703D4u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        const char *exdb = std::getenv("PS2X_TRACE_EXDB");
        if (exdb && std::strcmp(exdb, "1") == 0) {
            ps2xSafeLog("[override] 0x003703D4 called (ra=0x%08x) -> returning 0\n", getRegU32(ctx, 31));
        }
        setReturnS32(ctx, 0);
        ctx->pc = getRegU32(ctx, 31);
    });

    // 0x003DF928: UTF-8 BOM/3-byte check helper (missing secondary entry in sub_003DF728)
    replaceFunction(0x003DF928u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        (void)runtime;
        const uint32_t a1 = getRegU32(ctx, 5);
        const uint8_t *p = getMemPtr(rdram, a1);
        if (!p)
        {
            setReturnU32(ctx, 0);
            ctx->pc = getRegU32(ctx, 31);
            return;
        }
        const uint8_t b0 = p[0];
        const uint8_t b1 = p[1];
        const uint8_t b2 = p[2];

        if ((b2 & 0x80u) == 0)
        {
            setReturnU32(ctx, 1);
            ctx->pc = getRegU32(ctx, 31);
            return;
        }

        uint32_t res = 0;
        const uint8_t t6_c0 = b2 & 0xC0u;

        if (b0 == 0xEFu && b1 == 0xBFu)
        {
            if (b2 >= 0xBEu)
            {
                setReturnU32(ctx, 1);
                ctx->pc = getRegU32(ctx, 31);
                return;
            }
        }
        else if (t6_c0 == 0xC0u)
        {
            setReturnU32(ctx, 1);
            ctx->pc = getRegU32(ctx, 31);
            return;
        }

        if (b0 == 0xE0u)
        {
            if (b1 < 0xA0u || (b1 & 0xC0u) == 0xC0u)
                res = 1;
        }
        else
        {
            if ((b1 & 0x80u) == 0)
            {
                res = 1;
            }
            else if (b0 == 0xEDu)
            {
                if (b1 >= 0xA0u)
                    res = 1;
            }
            else
            {
                if ((b1 & 0xC0u) == 0xC0u)
                    res = 1;
            }
        }

        setReturnU32(ctx, res);
        ctx->pc = getRegU32(ctx, 31);
    });

    // 0x003DFA08: UTF-8 4-byte check helper (missing secondary entry in sub_003DF728)
    replaceFunction(0x003DFA08u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        (void)runtime;
        const uint32_t a1 = getRegU32(ctx, 5);
        const uint8_t *p = getMemPtr(rdram, a1);
        if (!p)
        {
            setReturnU32(ctx, 0);
            ctx->pc = getRegU32(ctx, 31);
            return;
        }
        const uint8_t b0 = p[0];
        const uint8_t b1 = p[1];
        const uint8_t b2 = p[2];
        const uint8_t b3 = p[3];

        if ((b3 & 0x80u) == 0 || (b3 & 0xC0u) == 0xC0u ||
            (b2 & 0x80u) == 0 || (b2 & 0xC0u) == 0xC0u)
        {
            setReturnU32(ctx, 1);
            ctx->pc = getRegU32(ctx, 31);
            return;
        }

        uint32_t res = 0;
        if (b0 == 0xF0u)
        {
            if (b1 < 0x90u || (b1 & 0xC0u) == 0xC0u)
                res = 1;
        }
        else
        {
            if ((b1 & 0x80u) == 0)
            {
                res = 1;
            }
            else if (b0 != 0xF4u)
            {
                if ((b1 & 0xC0u) == 0xC0u)
                    res = 1;
            }
            else
            {
                if (b1 < 0x90u || (b1 & 0xC0u) == 0xC0u)
                    res = 1;
            }
        }

        setReturnU32(ctx, res);
        ctx->pc = getRegU32(ctx, 31);
    });

    // 0x003DF4B8: Exit/tail-call stub calling 0x003DF700 and deallocating 16 bytes stack
    replaceFunction(0x003DF4B8u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        uint32_t sp = getRegU32(ctx, 29);
        uint32_t a0 = getRegU32(ctx, 4);
        uint32_t ra = getRegU32(ctx, 31);
        ctx->r[29] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(sp + 16))); // $sp += 16
        ctx->r[15] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(0x003DF6F8u))); // $t7 = 0x003df6f8
        ctx->r[2] = _mm_set_epi64x(0, static_cast<int64_t>(-1)); // $v0 = -1
        if (a0 != 0 && (a0 + 4) <= PS2_RAM_SIZE) {
            *reinterpret_cast<uint32_t*>(rdram + (a0 & PS2_RAM_MASK)) = 0x003DF6F8u;
        }
        ctx->pc = ra;
    });

    // 0x003DF6F8: Return 0 stub
    replaceFunction(0x003DF6F8u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        (void)rdram; (void)runtime;
        setReturnS32(ctx, 0);
        ctx->pc = getRegU32(ctx, 31);
    });

    // 0x003DF700: Stub setting v0=-1, writing 0x003DF6F8 to 0($a0), jr $ra
    replaceFunction(0x003DF700u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        (void)runtime;
        uint32_t a0 = getRegU32(ctx, 4);
        uint32_t ra = getRegU32(ctx, 31);
        ctx->r[15] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(0x003DF6F8u))); // $t7 = 0x003df6f8
        ctx->r[2] = _mm_set_epi64x(0, static_cast<int64_t>(-1)); // $v0 = -1
        if (a0 != 0 && (a0 + 4) <= PS2_RAM_SIZE) {
            *reinterpret_cast<uint32_t*>(rdram + (a0 & PS2_RAM_MASK)) = 0x003DF6F8u;
        }
        ctx->pc = ra;
    });

    // 0x001E39D4: Native replacement for secondary entry in sub_001E39CC (color unpacking)
    replaceFunction(0x001E39D4u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        (void)runtime;
        const uint32_t a0 = getRegU32(ctx, 4);
        const uint32_t ra = getRegU32(ctx, 31);
        if (a0 != 0 && (a0 + 0x90) <= PS2_RAM_SIZE) {
            const uint32_t t6 = *reinterpret_cast<const uint32_t *>(rdram + (a0 + 0x5Cu));
            const uint32_t t4 = (t6 >> 24) & 0xFFu;
            const uint32_t t5 = (t6 >> 16) & 0xFFu;
            const uint32_t t7 = (t6 >> 8) & 0xFFu;
            const uint32_t t6_b = t6 & 0xFFu;
            *reinterpret_cast<uint32_t *>(rdram + (a0 + 0x88u)) = 0x80u;
            *reinterpret_cast<uint32_t *>(rdram + (a0 + 0x64u)) = t4;
            *reinterpret_cast<uint32_t *>(rdram + (a0 + 0x84u)) = t4;
            *reinterpret_cast<uint32_t *>(rdram + (a0 + 0x7Cu)) = t7;
            *reinterpret_cast<uint32_t *>(rdram + (a0 + 0x80u)) = t5;
            *reinterpret_cast<uint32_t *>(rdram + (a0 + 0x78u)) = t6_b;
            ctx->r[12] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(t4)));
            ctx->r[13] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(t5)));
            ctx->r[14] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(t6_b)));
            ctx->r[15] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(t7)));
        }
        ctx->pc = ra;
    });

    // 0x00408E90: sceMpegIsEnd in game ELF (called by sub_0031A1B4:264 to test movie end)
    if (0x00408E90u >= g_ps2RecompiledFunctionTableBase && 0x00408E90u < g_ps2RecompiledFunctionTableEnd)
    {
        const uint32_t slot408e90 = (0x00408E90u - g_ps2RecompiledFunctionTableBase) >> 2;
        static RecompiledFunction s_orig408e90 = g_ps2RecompiledFunctionTable[slot408e90];
        replaceFunction(0x00408E90u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
            probe_ae::onDc4DecEntry();
            g_movieIsEndCount.fetch_add(1, std::memory_order_relaxed);
            g_probe_408e90.fetch_add(1, std::memory_order_relaxed);
            static const char *fallbackEnv = std::getenv("PS2X_MOVIE_FALLBACK");
            static const bool s_movieFallback = (fallbackEnv && (fallbackEnv[0] == '1' || fallbackEnv[0] == 't'));
            if (s_movieFallback && g_trackedCurVtable.load(std::memory_order_relaxed) == 0x006adfa8u && g_movieSceneFrames.load(std::memory_order_relaxed) >= 120) {
                g_movieFallbackTriggered.store(true, std::memory_order_relaxed);
                static bool s_warned = false;
                if (!s_warned) {
                    s_warned = true;
                    ps2xSafeLog("[movie] PS2X_MOVIE_FALLBACK triggered at frame %u: 0x00408E90 returning 1\n", g_movieSceneFrames.load());
                }
                setReturnS32(ctx, 1);
                ctx->pc = getRegU32(ctx, 31);
                return;
            }
            if (s_orig408e90)
            {
                s_orig408e90(rdram, ctx, runtime);
            }
            else
            {
                setReturnS32(ctx, 0);
                ctx->pc = getRegU32(ctx, 31);
            }
        });
    }



    
    // TASK AB Probes (Stateless lambdas for function pointer compatibility)
#define INSTALL_STATENESS_PROBE(addr, counter) \
    do { \
        constexpr uint32_t probeAddr = (addr); \
        if (probeAddr >= g_ps2RecompiledFunctionTableBase && probeAddr < g_ps2RecompiledFunctionTableEnd) { \
            const uint32_t slot = (probeAddr - g_ps2RecompiledFunctionTableBase) >> 2; \
            static RecompiledFunction s_origFunc = g_ps2RecompiledFunctionTable[slot]; \
            if (s_origFunc) { \
                replaceFunction(probeAddr, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) { \
                    counter.fetch_add(1, std::memory_order_relaxed); \
                    s_origFunc(rdram, ctx, runtime); \
                }); \
            } \
        } \
    } while (0)

    INSTALL_STATENESS_PROBE(0x00319F38u, g_probe_319f38);
    INSTALL_STATENESS_PROBE(0x0024C164u, g_probe_F);
    INSTALL_STATENESS_PROBE(0x0024CE28u, g_probe_G);
    INSTALL_STATENESS_PROBE(0x0024BDC8u, g_probe_24bdc8);
    INSTALL_STATENESS_PROBE(0x0031A240u, g_probe_31a240);
    INSTALL_STATENESS_PROBE(0x00408F68u, g_probe_408f68);
    INSTALL_STATENESS_PROBE(0x00408FE0u, g_probe_408fe0);
    INSTALL_STATENESS_PROBE(0x00319E0Cu, g_probe_319e0c);
    INSTALL_STATENESS_PROBE(0x0031A1B4u, g_probe_31a1b4);
    INSTALL_STATENESS_PROBE(0x004E2730u, g_probe_4e2730);
    INSTALL_STATENESS_PROBE(0x0024C64Cu, g_probe_H);
#undef INSTALL_STATENESS_PROBE

    // Task BR: Scene 0x852F20 (vtable 0x6AE6E0) method probes
    installBrProbe<0x004F131Cu>(this);
    installBrProbe<0x004F14B0u>(this);
    installBrProbe<0x004F1534u>(this);
    installBrProbe<0x004F17B4u>(this);
    installBrProbe<0x004F1818u>(this);
    installBrProbe<0x00497E64u>(this);
    installBrProbe<0x00497E6Cu>(this);
    installBrProbe<0x004F12B0u>(this);
    installBrProbe<0x004F12D4u>(this);
    installBrProbe<0x00497E74u>(this);
    installBrProbe<0x004F1300u>(this);
    installBrProbe<0x004F12A0u>(this);
    installBrProbe<0x004F1280u>(this);
    installBrProbe<0x004F1200u>(this);
    installBrProbe<0x004F1208u>(this);
    installBrProbe<0x004F126Cu>(this);
    installBrProbe<0x004F11F0u>(this);
    installBrProbe<0x004F11D0u>(this);
    installBrProbe<0x004F10B4u>(this);
    installBrProbe<0x004F11B4u>(this);
    installBrProbe<0x004F1100u>(this);
    installBrProbe<0x004F1144u>(this);
    installBrProbe<0x004F1178u>(this);
    installBrProbe<0x004F10A4u>(this);
    installBrProbe<0x004F1084u>(this);

    // Task BT Probes
    // installBtProbe<0x0024CD04u>(this); replaced by Task CB CbDispProbe
    installBtProbe<0x0024C164u>(this);
    installBtProbe<0x0024CE28u>(this);
    installBtProbe<0x0024C2D4u>(this);
    installBtProbe<0x0024CB10u>(this);

    // Task BU Probe
    installBuPumpProbe<0x0024C7DCu>(this);

    // Task BV Probe
    installBvReadSubmitProbe<0x0024CA3Cu>(this);

    // Task BZ Probe
    installBzInitProbe<0x00319F38u>(this);

    // Task CB Probes
    installCbDispProbe<0x0024CD04u>(this);
    installCbGenericCallProbe<0x001DB31Cu>(this);

    // Task CC Probes
    installCcProbes<0x003F7780u>(this);
    installCcProbes<0x003F7850u>(this);
    installBtProbe<0x003F7BA8u>(this);
    installBtProbe<0x00402888u>(this);
    installBtProbe<0x003F7A18u>(this);
    installBtProbe<0x0024CBFCu>(this);
    installBtProbe<0x001DA880u>(this);
    installBtProbe<0x001DD010u>(this);
    installBtProbe<0x0024C690u>(this);
    installBtProbe<0x0024CE0Cu>(this);
    installBtProbe<0x0024CD58u>(this);
    installBtProbe<0x0024CDACu>(this);
    installBtProbe<0x0024C1DCu>(this);

    if (0x0031A514u >= g_ps2RecompiledFunctionTableBase && 0x0031A514u < g_ps2RecompiledFunctionTableEnd) {
        const uint32_t slot31a514 = (0x0031A514u - g_ps2RecompiledFunctionTableBase) >> 2;
        static RecompiledFunction s_orig31a514 = g_ps2RecompiledFunctionTable[slot31a514];
        if (s_orig31a514) {
            replaceFunction(0x0031A514u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
                g_probe_31a514.fetch_add(1, std::memory_order_relaxed);
                s_orig31a514(rdram, ctx, runtime);
                g_probe_31a514_ret.store(getRegU32(ctx, 2), std::memory_order_relaxed);
            });
        }
    }

    // Trace sub_0052DFA8 (Update method of 0x006B0110 container)
    if (0x0052DFA8u >= g_ps2RecompiledFunctionTableBase && 0x0052DFA8u < g_ps2RecompiledFunctionTableEnd)
    {
        const uint32_t slot52dfa8 = (0x0052DFA8u - g_ps2RecompiledFunctionTableBase) >> 2;
        static RecompiledFunction s_orig52dfa8 = g_ps2RecompiledFunctionTable[slot52dfa8];
        replaceFunction(0x0052DFA8u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
            static int s_count = 0;
            if (++s_count <= 5 || s_count % 60 == 0)
            {
                uint32_t a0 = getRegU32(ctx, 4);
                uint32_t child = (a0 != 0 && a0 + 0x34 <= PS2_RAM_SIZE) ? *reinterpret_cast<const uint32_t *>(rdram + a0 + 0x30) : 0;
                uint32_t childVtable = (child != 0 && child + 4 <= PS2_RAM_SIZE) ? *reinterpret_cast<const uint32_t *>(rdram + child) : 0;
                ps2xSafeLog("[scene] sub_0052DFA8 called #%d a0=0x%08x child=0x%08x (vtable=0x%08x)\n", s_count, a0, child, childVtable);
            }
            if (s_orig52dfa8) s_orig52dfa8(rdram, ctx, runtime);
        });
    }

    // Trace sub_004E914C (Publogo update)
    if (0x004E914Cu >= g_ps2RecompiledFunctionTableBase && 0x004E914Cu < g_ps2RecompiledFunctionTableEnd)
    {
        const uint32_t slot4e914c = (0x004E914Cu - g_ps2RecompiledFunctionTableBase) >> 2;
        static RecompiledFunction s_orig4e914c = g_ps2RecompiledFunctionTable[slot4e914c];
        replaceFunction(0x004E914Cu, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
            static int s_count = 0;
            if (++s_count <= 5 || s_count % 60 == 0)
            {
                ps2xSafeLog("[scene] sub_004E914C called #%d\n", s_count);
            }
            if (s_orig4e914c) s_orig4e914c(rdram, ctx, runtime);
        });
    }

    // Publogo timer acceleration (behind env PS2X_HACK_FF_PUBLOGO=1, default OFF)
    if (0x004E9278u >= g_ps2RecompiledFunctionTableBase && 0x004E9278u < g_ps2RecompiledFunctionTableEnd)
    {
        const uint32_t slot4e9278 = (0x004E9278u - g_ps2RecompiledFunctionTableBase) >> 2;
        static RecompiledFunction s_orig4e9278 = g_ps2RecompiledFunctionTable[slot4e9278];
        replaceFunction(0x004E9278u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
            static int s_publogoFrames = 0;
            s_publogoFrames++;
            uint32_t a0 = getRegU32(ctx, 4);
            const char *ffEnv = std::getenv("PS2X_HACK_FF_PUBLOGO");
            if (ffEnv && std::strcmp(ffEnv, "1") == 0)
            {
                if (s_publogoFrames >= 3 && a0 != 0 && a0 + 8 <= PS2_RAM_SIZE)
                {
                    ps2xSafeLog("[scene] Fast-forwarding Publogo timer at frame %d (a0=0x%08x)...\n", s_publogoFrames, a0);
                    *reinterpret_cast<float *>(rdram + a0 + 4) = 6.25f;
                }
            }
            if (s_orig4e9278) s_orig4e9278(rdram, ctx, runtime);
        });
    }

    // Diagnostics for movie functions (sub_0031A1B4, 0x0031A240)
    if (0x0031A1B4u >= g_ps2RecompiledFunctionTableBase && 0x0031A1B4u < g_ps2RecompiledFunctionTableEnd)
    {
        const uint32_t slot = (0x0031A1B4u - g_ps2RecompiledFunctionTableBase) >> 2;
        static RecompiledFunction s_orig31a1b4 = g_ps2RecompiledFunctionTable[slot];
        replaceFunction(0x0031A1B4u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
            static bool s_logged = false;
            if (!s_logged) { s_logged = true; ps2xSafeLog("[movie:diag] sub_0031A1B4 called!\n"); }
            g_mpegFunctionCalled.store(true, std::memory_order_relaxed);
            if (s_orig31a1b4) s_orig31a1b4(rdram, ctx, runtime);
        });
    }
    if (0x0031A240u >= g_ps2RecompiledFunctionTableBase && 0x0031A240u < g_ps2RecompiledFunctionTableEnd)
    {
        const uint32_t slot = (0x0031A240u - g_ps2RecompiledFunctionTableBase) >> 2;
        static RecompiledFunction s_orig31a240 = g_ps2RecompiledFunctionTable[slot];
        replaceFunction(0x0031A240u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
            probe_ae::onDc4DEntry(ctx, rdram);
            static bool s_logged = false;
            if (!s_logged) { s_logged = true; ps2xSafeLog("[movie:diag] 0x0031A240 called!\n"); }
            g_mpegFunctionCalled.store(true, std::memory_order_relaxed);
            if (s_orig31a240) s_orig31a240(rdram, ctx, runtime);
        });
    }

    // SceneManager (sub_0015A488) transition tracker
    if (0x0015A488u >= g_ps2RecompiledFunctionTableBase && 0x0015A488u < g_ps2RecompiledFunctionTableEnd)
    {
        const uint32_t slot15a488 = (0x0015A488u - g_ps2RecompiledFunctionTableBase) >> 2;
        static RecompiledFunction s_orig15a488 = g_ps2RecompiledFunctionTable[slot15a488];
        replaceFunction(0x0015A488u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
            uint32_t sm = getRegU32(ctx, 4); // a0 = SceneManager
            static uint32_t s_lastCur = 0;
            static uint32_t s_lastNext = 0;
            if (sm != 0 && sm + 8 <= PS2_RAM_SIZE)
            {
                uint32_t curScene = *reinterpret_cast<const uint32_t *>(rdram + sm);
                uint32_t nextScene = *reinterpret_cast<const uint32_t *>(rdram + sm + 4);
                if (curScene != s_lastCur || nextScene != s_lastNext)
                {
                    uint32_t curVtable = (curScene != 0 && curScene + 4 <= PS2_RAM_SIZE) ? *reinterpret_cast<const uint32_t *>(rdram + curScene) : 0;
                    uint32_t nextVtable = (nextScene != 0 && nextScene + 4 <= PS2_RAM_SIZE) ? *reinterpret_cast<const uint32_t *>(rdram + nextScene) : 0;
                    ps2xSafeLog("[scene] SceneManager transition: sm=0x%08x cur=0x%08x (vtable=0x%08x) next=0x%08x (vtable=0x%08x)\n",
                                sm, curScene, curVtable, nextScene, nextVtable);
                    s_lastCur = curScene;
                    s_lastNext = nextScene;
                    g_trackedCurScene.store(curScene, std::memory_order_relaxed);
                    g_trackedCurVtable.store(curVtable, std::memory_order_relaxed);
                    g_lastSceneTransitionTime = std::chrono::steady_clock::now();
                    if (curVtable == 0x006adfa8u) {
                        g_movieSceneFrames.store(0, std::memory_order_relaxed);
                        g_movieFallbackTriggered.store(false, std::memory_order_relaxed);
                    }
                }
            }
            if (s_orig15a488) s_orig15a488(rdram, ctx, runtime);
        });
    }

    // C332: IPU job queue (0x100E64 starts a toIPU/fromIPU DMA + IDEC job; the DMA-end interrupt 0x100F7C retires it).
    // The IDEC picture job is now decoded via ps2xIpuIdecJob; then 0x100F7C is dispatched to retire the job.
    // Hack Ledger: PS2X_IPU_HLE=0 disables the whole override, PS2X_IPU_DECODE=0 only the decoding.
    if (0x00100E64u >= g_ps2RecompiledFunctionTableBase && 0x00100E64u < g_ps2RecompiledFunctionTableEnd)
    {
        const char *ipuHle = std::getenv("PS2X_IPU_HLE");
        if (!(ipuHle && ipuHle[0] == '0'))
        {
            replaceFunction(0x00100E64u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
                const uint32_t job = getRegU32(ctx, 4);
                ps2xIpuIdecJob(rdram, job);
                const uint32_t ra = getRegU32(ctx, 31);
                (void)runtime->dispatchGuestBranch(rdram, ctx, 0x100F7Cu, 0x100E64u, ra, PS2Runtime::GuestBranchKind::DirectCall, "JAL");
            });
        }
    }

    // Logging for sub_0015993C:
    if (0x0015993Cu >= g_ps2RecompiledFunctionTableBase && 0x0015993Cu < g_ps2RecompiledFunctionTableEnd)
    {
        const uint32_t sub15993cSlot = (0x0015993Cu - g_ps2RecompiledFunctionTableBase) >> 2;
        static RecompiledFunction s_origSub15993c = g_ps2RecompiledFunctionTable[sub15993cSlot];
        replaceFunction(0x0015993Cu, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
            static bool s_firstLogged = false;
            if (!s_firstLogged)
            {
                s_firstLogged = true;
                const uint8_t val69981c = *reinterpret_cast<const uint8_t *>(rdram + 0x0069981Cu);
                const uint32_t val649714 = *reinterpret_cast<const uint32_t *>(rdram + 0x00649714u);
                ps2xSafeLog( "[sub_0015993C:first_call] *(u8*)0x0069981C=0x%02x, *(u32*)0x00649714=0x%08x\n",
                        val69981c, val649714);
                fflush(stderr);
            }
            if (s_origSub15993c)
            {
                s_origSub15993c(rdram, ctx, runtime);
            }
        });
    }

    // FIX-BLUR1 (Hack Ledger): PS2X_DROPBLUR=1 and PS2X_DROPGUARD=0 restore the game's behaviour.
    if (0x0051E198u >= g_ps2RecompiledFunctionTableBase && 0x0051E198u < g_ps2RecompiledFunctionTableEnd)
    {
        const uint32_t slot51e198 = (0x0051E198u - g_ps2RecompiledFunctionTableBase) >> 2;
        static RecompiledFunction s_orig51e198 = g_ps2RecompiledFunctionTable[slot51e198];
        static const bool s_dropBlurOriginal = []() { const char *e = std::getenv("PS2X_DROPBLUR"); return e && std::strcmp(e, "1") == 0; }();
        static const bool s_dropGuard = []() { const char *e = std::getenv("PS2X_DROPGUARD"); return !(e && std::strcmp(e, "0") == 0); }();
        if (s_orig51e198)
        {
            replaceFunction(0x0051E198u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
                cadOnGameFrame(runtime->eeScheduler().currentVSyncTick(), rdram[0x00784A70u]); // PROBE-T85
                static bool s_slowRing[20] = {};
                static uint32_t s_ringPos = 0;
                static uint32_t s_slowCount = 0;
                static uint64_t s_prevTick = 0;
                static bool s_havePrevTick = false;
                static bool s_forced = false;
                static uint32_t s_savedWord = 0;
                static uint32_t s_calls = 0;
                static uint32_t s_forcedCalls = 0;
                static uint32_t s_sustainedCalls = 0;
                static uint32_t s_returnedCalls = 0;

                uint8_t *const halfRateByte = rdram + 0x00649DD8u;
                const auto readWord = [rdram]() {
                    uint32_t v;
                    std::memcpy(&v, rdram + 0x00649DD0u, sizeof(v));
                    return v;
                };
                const auto restoreForced = [&]() {
                    if (*halfRateByte == 0 && readWord() == s_savedWord)
                    {
                        *halfRateByte = 1;
                        s_forced = false;
                    }
                };

                ++s_calls;
                if (!s_dropBlurOriginal)
                {
                    const uint32_t zero = 0;
                    std::memcpy(rdram + 0x0072D498u, &zero, sizeof(zero));
                }

                if (s_dropGuard)
                {
                    const uint64_t tick = runtime->eeScheduler().currentVSyncTick();
                    if (s_havePrevTick)
                    {
                        const bool slow = (tick - s_prevTick) >= 2;
                        s_slowCount -= s_slowRing[s_ringPos] ? 1u : 0u;
                        s_slowRing[s_ringPos] = slow;
                        s_slowCount += slow ? 1u : 0u;
                        s_ringPos = (s_ringPos + 1) % 20;
                    }
                    s_prevTick = tick;
                    s_havePrevTick = true;

                    const bool sustained = s_slowCount >= 10;
                    if (sustained)
                        ++s_sustainedCalls;

                    if (s_forced)
                        restoreForced();
                    if (!sustained && *halfRateByte == 1)
                    {
                        s_savedWord = readWord();
                        *halfRateByte = 0;
                        s_forced = true;
                        ++s_forcedCalls;
                    }
                }

                // Logged at entry: the code after the original call is often not reached.
                if (s_calls % 600 == 0)
                    ps2xSafeLog("[dropblur] calls=%u forced=%u sustained=%u returned=%u\n", s_calls, s_forcedCalls, s_sustainedCalls, s_returnedCalls);

                const uint32_t ra = getRegU32(ctx, 31);
                s_orig51e198(rdram, ctx, runtime);

                // Only restore once the routine has actually returned to its caller.
                if (ctx->pc == ra)
                {
                    ++s_returnedCalls;
                    if (s_forced)
                        restoreForced();
                }
            });
            ps2xSafeLog("[dropblur] override on blur=%d guard=%d\n", s_dropBlurOriginal ? 1 : 0, s_dropGuard ? 1 : 0);
        }
    }

    // FIX-EYES1: correct palette-blend function at guest 0x00100400.
    if (0x00100400u >= g_ps2RecompiledFunctionTableBase && 0x00100400u < g_ps2RecompiledFunctionTableEnd)
    {
        const uint32_t slot100400 = (0x00100400u - g_ps2RecompiledFunctionTableBase) >> 2;
        static RecompiledFunction s_orig100400 = g_ps2RecompiledFunctionTable[slot100400];
        static const bool s_clutBlendFix = []() { const char *e = std::getenv("PS2X_CLUTBLEND_FIX"); return !(e && std::strcmp(e, "0") == 0); }();
        if (s_clutBlendFix)
        {
            replaceFunction(0x00100400u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
                const uint32_t dst = getRegU32(ctx, 4);
                const uint32_t src1 = getRegU32(ctx, 5);
                const uint32_t src2 = getRegU32(ctx, 6);
                const uint32_t byteCount = getRegU32(ctx, 7);
                const uint32_t weights = getRegU32(ctx, 8);
                const int16_t f = static_cast<int16_t>(weights & 0xFFFFu);
                const int16_t g = static_cast<int16_t>((weights >> 16) & 0xFFFFu);

                uint32_t offset = 0;
                do
                {
                    uint8_t s1[16];
                    uint8_t s2[16];
                    for (uint32_t j = 0; j < 16; ++j)
                    {
                        s1[j] = runtime->Load8(rdram, ctx, src1 + offset + j);
                        s2[j] = runtime->Load8(rdram, ctx, src2 + offset + j);
                    }
                    for (uint32_t j = 0; j < 16; ++j)
                    {
                        const uint8_t blended = static_cast<uint8_t>(((static_cast<int>(s1[j]) * f + static_cast<int>(s2[j]) * g) >> 8));
                        runtime->Store8(rdram, ctx, dst + offset + j, blended);
                    }
                    offset += 16;
                } while (offset < byteCount);

                ctx->pc = getRegU32(ctx, 31);
            });
        }
    }

    // Syscall wrappers called via jump (J) instructions not emitted into recompiled table:
    static auto wrapperSyscall2 = [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        ps2xSafeLog( "[syscall-wrapper] Dispatching syscall 2 at pc=0x%08x (ra=0x%08x)\n", ctx->pc, getRegU32(ctx, 31));
        fflush(stderr);
        ps2_syscalls::dispatchNumericSyscall(2, rdram, ctx, runtime);
        ctx->pc = getRegU32(ctx, 31);
    };
    static auto wrapperSyscall4 = [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        uint32_t sp = getRegU32(ctx, 29);
        uint32_t ra = getRegU32(ctx, 31);
        uint32_t a0 = getRegU32(ctx, 4);
        uint32_t a1 = getRegU32(ctx, 5);
        uint32_t v0 = getRegU32(ctx, 2);
        ps2xSafeLog("[syscall-wrapper] Dispatching syscall 4 (ExitThread) at pc=0x%08x ra=0x%08x sp=0x%08x a0=0x%08x a1=0x%08x v0=0x%08x\n",
                    ctx->pc, ra, sp, a0, a1, v0);
        if (sp >= 0x100000 && sp < 0x01fffe00) {
            uint32_t dumpEnd = std::min(sp + 0x2000, 0x01fffe00u);
            for (uint32_t off = sp; off < dumpEnd; off += 16) {
                uint32_t w0 = *reinterpret_cast<const uint32_t *>(rdram + off);
                uint32_t w1 = *reinterpret_cast<const uint32_t *>(rdram + off + 4);
                uint32_t w2 = *reinterpret_cast<const uint32_t *>(rdram + off + 8);
                uint32_t w3 = *reinterpret_cast<const uint32_t *>(rdram + off + 12);
                if (w0 != 0 || w1 != 0 || w2 != 0 || w3 != 0) {
                    ps2xSafeLog("  [stack 0x%08x] 0x%08x 0x%08x 0x%08x 0x%08x\n", off, w0, w1, w2, w3);
                }
            }
        }
        fflush(stderr);
        ps2_syscalls::dispatchNumericSyscall(4, rdram, ctx, runtime);
        ctx->pc = getRegU32(ctx, 31);
    };
    static auto wrapperSyscall6 = [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        ps2xSafeLog( "[syscall-wrapper] Dispatching syscall 6 at pc=0x%08x (ra=0x%08x)\n", ctx->pc, getRegU32(ctx, 31));
        fflush(stderr);
        ps2_syscalls::dispatchNumericSyscall(6, rdram, ctx, runtime);
        ctx->pc = getRegU32(ctx, 31);
    };
    replaceFunction(0x004356E0u, wrapperSyscall2);
    replaceFunction(0x00435700u, wrapperSyscall4);
    replaceFunction(0x00435720u, wrapperSyscall6);

    const char *traceExdbEnv = std::getenv("PS2X_TRACE_EXDB");
    if (traceExdbEnv && std::strcmp(traceExdbEnv, "1") == 0)
    {
    const uint32_t slot36ef00 = (0x0036EF00u - g_ps2RecompiledFunctionTableBase) >> 2;
    static RecompiledFunction s_orig36ef00 = g_ps2RecompiledFunctionTable[slot36ef00];
    replaceFunction(0x0036EF00u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        uint32_t size = getRegU32(ctx, 4);
        uint32_t ra = getRegU32(ctx, 31);
        if (s_orig36ef00) s_orig36ef00(rdram, ctx, runtime);
        uint32_t ret = getRegU32(ctx, 2);
        ps2xSafeLog("[MemoryManager:allocate_dlmalloc] size=0x%x (%u) ra=0x%08x -> ret=0x%08x\n", size, size, ra, ret);
        fflush(stderr);
    });

    const uint32_t slot36edac = (0x0036EDACu - g_ps2RecompiledFunctionTableBase) >> 2;
    static RecompiledFunction s_orig36edac = g_ps2RecompiledFunctionTable[slot36edac];
    replaceFunction(0x0036EDACu, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        uint32_t a0 = getRegU32(ctx, 4);
        uint32_t a1 = getRegU32(ctx, 5);
        uint32_t a2 = getRegU32(ctx, 6);
        uint32_t ra = getRegU32(ctx, 31);
        if (s_orig36edac) s_orig36edac(rdram, ctx, runtime);
        uint32_t ret = getRegU32(ctx, 2);
        ps2xSafeLog("[func_36EDAC] a0=0x%x a1=0x%x a2=0x%x ra=0x%08x -> ret=0x%08x\n", a0, a1, a2, ra, ret);
        fflush(stderr);
    });

    const uint32_t slot36ed64 = (0x0036ED64u - g_ps2RecompiledFunctionTableBase) >> 2;
    static RecompiledFunction s_orig36ed64 = g_ps2RecompiledFunctionTable[slot36ed64];
    replaceFunction(0x0036ED64u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        uint32_t a0 = getRegU32(ctx, 4);
        uint32_t ra = getRegU32(ctx, 31);
        if (s_orig36ed64) s_orig36ed64(rdram, ctx, runtime);
        uint32_t ret = getRegU32(ctx, 2);
        ps2xSafeLog("[func_36ED64] a0=0x%x ra=0x%08x -> ret=0x%08x\n", a0, ra, ret);
        fflush(stderr);
    });

    const uint32_t slot36e368 = (0x0036E368u - g_ps2RecompiledFunctionTableBase) >> 2;
    static RecompiledFunction s_orig36e368 = g_ps2RecompiledFunctionTable[slot36e368];
    replaceFunction(0x0036E368u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        uint32_t a0 = getRegU32(ctx, 4);
        uint32_t ra = getRegU32(ctx, 31);
        if (s_orig36e368) s_orig36e368(rdram, ctx, runtime);
        uint32_t ret = getRegU32(ctx, 2);
        ps2xSafeLog("[func_36E368] a0=0x%x ra=0x%08x -> ret=0x%08x\n", a0, ra, ret);
        fflush(stderr);
    });

    const uint32_t slot36ee4c = (0x0036EE4Cu - g_ps2RecompiledFunctionTableBase) >> 2;
    static RecompiledFunction s_orig36ee4c = g_ps2RecompiledFunctionTable[slot36ee4c];
    replaceFunction(0x0036EE4Cu, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        uint32_t a0 = getRegU32(ctx, 4);
        uint32_t ra = getRegU32(ctx, 31);
        if (s_orig36ee4c) s_orig36ee4c(rdram, ctx, runtime);
        uint32_t ret = getRegU32(ctx, 2);
        ps2xSafeLog("[func_36EE4C] a0=0x%x ra=0x%08x -> ret=0x%08x\n", a0, ra, ret);
        fflush(stderr);
    });

    const uint32_t slot36e178 = (0x0036E178u - g_ps2RecompiledFunctionTableBase) >> 2;
    static RecompiledFunction s_orig36e178 = g_ps2RecompiledFunctionTable[slot36e178];
    replaceFunction(0x0036E178u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        uint32_t a0 = getRegU32(ctx, 4);
        uint32_t a1 = getRegU32(ctx, 5);
        uint32_t a2 = getRegU32(ctx, 6);
        uint32_t ra = getRegU32(ctx, 31);
        if (s_orig36e178) s_orig36e178(rdram, ctx, runtime);
        uint32_t ret = getRegU32(ctx, 2);
        ps2xSafeLog("[func_36E178] a0=0x%x a1=0x%x a2=0x%x ra=0x%08x -> ret=0x%08x\n", a0, a1, a2, ra, ret);
        fflush(stderr);
    });

    const uint32_t slot1014a8 = (0x001014A8u - g_ps2RecompiledFunctionTableBase) >> 2;
    static RecompiledFunction s_orig1014a8 = g_ps2RecompiledFunctionTable[slot1014a8];
    replaceFunction(0x001014A8u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        uint32_t incr = getRegU32(ctx, 4);
        uint32_t ra = getRegU32(ctx, 31);
        if (s_orig1014a8) s_orig1014a8(rdram, ctx, runtime);
        uint32_t ret = getRegU32(ctx, 2);
        ps2xSafeLog("[dlmalloc:MORECORE] incr=0x%x (%d) ra=0x%08x -> ret=0x%08x\n", incr, (int32_t)incr, ra, ret);
        fflush(stderr);
    });

    const uint32_t slot41b800 = (0x0041B800u - g_ps2RecompiledFunctionTableBase) >> 2;
    static RecompiledFunction s_orig41b800 = g_ps2RecompiledFunctionTable[slot41b800];
    replaceFunction(0x0041B800u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        uint32_t size = getRegU32(ctx, 4);
        uint32_t ra = getRegU32(ctx, 31);
        if (s_orig41b800) s_orig41b800(rdram, ctx, runtime);
        uint32_t ret = getRegU32(ctx, 2);
        if (ret == 0) {
            ps2xSafeLog("[operator_new:FAILED] size=0x%x (%u) ra=0x%08x -> ret=0x%08x\n", size, size, ra, ret);
            fflush(stderr);
        }
    });

    const uint32_t slot41b6a8 = (0x0041B6A8u - g_ps2RecompiledFunctionTableBase) >> 2;
    static RecompiledFunction s_orig41b6a8 = g_ps2RecompiledFunctionTable[slot41b6a8];
    replaceFunction(0x0041B6A8u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        uint32_t a0 = getRegU32(ctx, 4);
        uint32_t a1 = getRegU32(ctx, 5);
        uint32_t a2 = getRegU32(ctx, 6);
        uint32_t ra = getRegU32(ctx, 31);
        uint32_t sp = getRegU32(ctx, 29);
        ps2xSafeLog("[cxa_throw:ENTER] obj=0x%08x typeinfo=0x%08x dtor=0x%08x ra=0x%08x sp=0x%08x\n", a0, a1, a2, ra, sp);
        fflush(stderr);
        if (s_orig41b6a8) s_orig41b6a8(rdram, ctx, runtime);
    });

    const uint32_t slot4159f8 = (0x004159F8u - g_ps2RecompiledFunctionTableBase) >> 2;
    static RecompiledFunction s_orig4159f8 = g_ps2RecompiledFunctionTable[slot4159f8];
    replaceFunction(0x004159F8u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        uint32_t strAddr = getRegU32(ctx, 4);
        uint32_t ra = getRegU32(ctx, 31);
        uint32_t sp = getRegU32(ctx, 29);
        const char *msg = strAddr ? reinterpret_cast<const char *>(rdram + (strAddr & 0x01FFFFFFu)) : "<null>";
        ps2xSafeLog("[throw_exception:ENTER] msg=\"%s\" (strAddr=0x%08x) ra=0x%08x sp=0x%08x\n", msg, strAddr, ra, sp);
        fflush(stderr);
        if (s_orig4159f8) s_orig4159f8(rdram, ctx, runtime);
    });

    const uint32_t slot428b28 = (0x00428B28u - g_ps2RecompiledFunctionTableBase) >> 2;
    static RecompiledFunction s_orig428b28 = g_ps2RecompiledFunctionTable[slot428b28];
    replaceFunction(0x00428B28u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        uint32_t ra = getRegU32(ctx, 31);
        uint32_t sp = getRegU32(ctx, 29);
        ps2xSafeLog("[std::terminate:ENTER] ra=0x%08x sp=0x%08x\n", ra, sp);
        fflush(stderr);
        if (s_orig428b28) s_orig428b28(rdram, ctx, runtime);
    });

    const uint32_t slot1f28c4 = (0x001F28C4u - g_ps2RecompiledFunctionTableBase) >> 2;
    static RecompiledFunction s_orig1f28c4 = g_ps2RecompiledFunctionTable[slot1f28c4];
    replaceFunction(0x001F28C4u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        uint32_t a0 = getRegU32(ctx, 4); // vector<string>*
        uint32_t a1 = getRegU32(ctx, 5); // string*
        uint32_t a2 = getRegU32(ctx, 6); // delimiter char
        uint32_t ra = getRegU32(ctx, 31);
        uint32_t sp = getRegU32(ctx, 29);
        const char *strData = "<null>";
        if (a1 && (a1 & 0x01FFFFFFu) < 0x02000000u - 4) {
            uint32_t charPtr = *reinterpret_cast<const uint32_t *>(rdram + (a1 & 0x01FFFFFFu));
            if (charPtr && (charPtr & 0x01FFFFFFu) < 0x02000000u) {
                strData = reinterpret_cast<const char *>(rdram + (charPtr & 0x01FFFFFFu));
            }
        }
        ps2xSafeLog("[func_1F28C4:ENTER] vec=0x%08x strPtr=0x%08x (\"%s\") delim='%c'(0x%x) ra=0x%08x sp=0x%08x\n",
                    a0, a1, strData, (char)a2, a2, ra, sp);
        fflush(stderr);
        if (s_orig1f28c4) s_orig1f28c4(rdram, ctx, runtime);
        uint32_t v_begin = *reinterpret_cast<const uint32_t *>(rdram + (a0 & 0x01FFFFFFu));
        uint32_t v_end = *reinterpret_cast<const uint32_t *>(rdram + ((a0 + 4) & 0x01FFFFFFu));
        uint32_t v_cap = *reinterpret_cast<const uint32_t *>(rdram + ((a0 + 8) & 0x01FFFFFFu));
        uint32_t count = (v_end >= v_begin) ? (v_end - v_begin) / 4 : 0;
        ps2xSafeLog("[func_1F28C4:EXIT] vector: begin=0x%08x end=0x%08x cap=0x%08x count=%u\n",
                    v_begin, v_end, v_cap, count);
        fflush(stderr);
    });

    const uint32_t slot360f00 = (0x00360F00u - g_ps2RecompiledFunctionTableBase) >> 2;
    static RecompiledFunction s_orig360f00 = g_ps2RecompiledFunctionTable[slot360f00];
    replaceFunction(0x00360F00u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        uint32_t a0 = getRegU32(ctx, 4);
        uint32_t a1 = getRegU32(ctx, 5);
        uint32_t ra = getRegU32(ctx, 31);
        const char *s0 = (a0 && (a0 & 0x01FFFFFFu) < 0x02000000u) ? reinterpret_cast<const char *>(rdram + (a0 & 0x01FFFFFFu)) : "<null>";
        const char *s1 = (a1 && (a1 & 0x01FFFFFFu) < 0x02000000u) ? reinterpret_cast<const char *>(rdram + (a1 & 0x01FFFFFFu)) : "<null>";
        ps2xSafeLog("[sub_00360F00:ENTER] a0=0x%08x(\"%s\") a1=0x%08x(\"%s\") ra=0x%08x\n", a0, s0, a1, s1, ra);
        fflush(stderr);
        if (s_orig360f00) s_orig360f00(rdram, ctx, runtime);
        ps2xSafeLog("[sub_00360F00:EXIT] v0=0x%08x\n", getRegU32(ctx, 2));
        fflush(stderr);
    });

    const uint32_t slot35ab88 = (0x0035AB88u - g_ps2RecompiledFunctionTableBase) >> 2;
    static RecompiledFunction s_orig35ab88 = g_ps2RecompiledFunctionTable[slot35ab88];
    replaceFunction(0x0035AB88u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        uint32_t a0 = getRegU32(ctx, 4);
        uint32_t a1 = getRegU32(ctx, 5);
        uint32_t ra = getRegU32(ctx, 31);
        const char *s1 = (a1 && (a1 & 0x01FFFFFFu) < 0x02000000u) ? reinterpret_cast<const char *>(rdram + (a1 & 0x01FFFFFFu)) : "<null>";
        if (s_orig35ab88) s_orig35ab88(rdram, ctx, runtime);
        if (a0 && (a0 & 0x01FFFFFFu) < 0x02000000u - 32) {
            const uint8_t *k = rdram + (a0 & 0x01FFFFFFu);
            ps2xSafeLog("[func_35AB88] str=\"%s\" (0x%08x) -> key=[%02x %02x %02x %02x %02x %02x %02x %02x ...] (ra=0x%08x)\n",
                        s1, a1, k[0], k[1], k[2], k[3], k[4], k[5], k[6], k[7], ra);
            fflush(stderr);
        }
    });

    const uint32_t slot1bb508 = (0x001BB508u - g_ps2RecompiledFunctionTableBase) >> 2;
    static RecompiledFunction s_orig1bb508 = g_ps2RecompiledFunctionTable[slot1bb508];
    replaceFunction(0x001BB508u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        uint32_t a0 = getRegU32(ctx, 4); // map
        uint32_t a1 = getRegU32(ctx, 5); // key
        uint32_t ra = getRegU32(ctx, 31);
        uint8_t k[32] = {};
        if (a1 && (a1 & 0x01FFFFFFu) < 0x02000000u - 32) {
            std::memcpy(k, rdram + (a1 & 0x01FFFFFFu), 32);
        }
        uint32_t inner = 0;
        if (a0 && (a0 & 0x01FFFFFFu) < 0x02000000u - 4) {
            std::memcpy(&inner, rdram + (a0 & 0x01FFFFFFu), 4);
        }
        if (s_orig1bb508) s_orig1bb508(rdram, ctx, runtime);
        uint32_t ret = getRegU32(ctx, 2);
        ps2xSafeLog("[func_1BB508] map=0x%08x (inner=0x%08x) key=[%02x %02x %02x %02x %02x %02x %02x %02x ...] (str=\"%s\") ra=0x%08x -> ret=0x%08x\n",
                    a0, inner, k[0], k[1], k[2], k[3], k[4], k[5], k[6], k[7], (char*)k, ra, ret);
        uint32_t bucketArray = 0;
        if (inner && (inner & 0x01FFFFFFu) < 0x02000000u - 20) {
            std::memcpy(&bucketArray, rdram + ((inner + 16) & 0x01FFFFFFu), 4);
        }
        if (bucketArray && (bucketArray & 0x01FFFFFFu) < 0x02000000u - 512) {
            int totalNodes = 0;
            for (int b = 0; b < 128; ++b) {
                uint32_t node = 0;
                std::memcpy(&node, rdram + ((bucketArray + b * 4) & 0x01FFFFFFu), 4);
                while (node && (node & 0x01FFFFFFu) < 0x02000000u - 40) {
                    totalNodes++;
                    char nodeKey[33] = {};
                    std::memcpy(nodeKey, rdram + (node & 0x01FFFFFFu), 32);
                    uint32_t valPtr = 0, nextNode = 0;
                    std::memcpy(&valPtr, rdram + ((node + 0x20) & 0x01FFFFFFu), 4);
                    std::memcpy(&nextNode, rdram + ((node + 0x24) & 0x01FFFFFFu), 4);
                    if (std::strcmp(nodeKey, "p_3") == 0 || b < 3) {
                        ps2xSafeLog("  [bucket %d] node=0x%08x key=\"%s\" val=0x%08x next=0x%08x\n",
                                    b, node, nodeKey, valPtr, nextNode);
                    }
                    node = nextNode;
                }
            }
            ps2xSafeLog("[func_1BB508] total nodes in real map: %d (bucketArray=0x%08x)\n", totalNodes, bucketArray);
        }
        fflush(stderr);
    });

    const uint32_t slot2bb03c = (0x002BB03Cu - g_ps2RecompiledFunctionTableBase) >> 2;
    static RecompiledFunction s_orig2bb03c = g_ps2RecompiledFunctionTable[slot2bb03c];
    replaceFunction(0x002BB03Cu, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        uint32_t buf = getRegU32(ctx, 4);
        uint32_t sz = getRegU32(ctx, 5);
        uint32_t ra = getRegU32(ctx, 31);
        char preview[65] = {};
        if (buf && (buf & 0x01FFFFFFu) < 0x02000000u - 64) {
            for (int i = 0; i < 64; ++i) {
                uint8_t b = rdram[(buf & 0x01FFFFFFu) + i];
                preview[i] = (b >= 32 && b < 127) ? (char)b : '.';
            }
        }
        ps2xSafeLog("[sub_002BB03C:ENTER] buf=0x%08x size=%u ra=0x%08x preview=\"%.64s\"\n", buf, sz, ra, preview);
        fflush(stderr);
        if (s_orig2bb03c) s_orig2bb03c(rdram, ctx, runtime);
    });

    const uint32_t slot2ba584 = (0x002BA584u - g_ps2RecompiledFunctionTableBase) >> 2;
    static RecompiledFunction s_orig2ba584 = g_ps2RecompiledFunctionTable[slot2ba584];
    replaceFunction(0x002BA584u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        uint32_t a0 = getRegU32(ctx, 4);
        uint32_t ra = getRegU32(ctx, 31);
        uint32_t bufBefore = *reinterpret_cast<const uint32_t *>(rdram + (0x007406A8u & 0x01FFFFFFu));
        uint32_t szBefore = *reinterpret_cast<const uint32_t *>(rdram + (0x007406B0u & 0x01FFFFFFu));
        ps2xSafeLog("[sub_002BA584:ENTER] a0=0x%08x ra=0x%08x (buf=0x%08x sz=%u)\n", a0, ra, bufBefore, szBefore);
        fflush(stderr);
        if (s_orig2ba584) s_orig2ba584(rdram, ctx, runtime);
        uint32_t buf = *reinterpret_cast<const uint32_t *>(rdram + (0x007406A8u & 0x01FFFFFFu));
        uint32_t dataPtr = *reinterpret_cast<const uint32_t *>(rdram + (0x007406ACu & 0x01FFFFFFu));
        uint32_t linesStart = *reinterpret_cast<const uint32_t *>(rdram + (0x007406B4u & 0x01FFFFFFu));
        uint32_t linesEnd = *reinterpret_cast<const uint32_t *>(rdram + (0x007406B8u & 0x01FFFFFFu));
        uint32_t numFields = *reinterpret_cast<const uint32_t *>(rdram + (0x007406C4u & 0x01FFFFFFu));
        uint32_t numRecords = *reinterpret_cast<const uint32_t *>(rdram + (0x007406C8u & 0x01FFFFFFu));
        uint32_t recordSize = *reinterpret_cast<const uint32_t *>(rdram + (0x007406CCu & 0x01FFFFFFu));
        uint32_t nLines = (linesEnd >= linesStart) ? (linesEnd - linesStart) / 4 : 0;
        ps2xSafeLog("[sub_002BA584:EXIT] buf=0x%08x dataPtr=0x%08x lines=%u fields=%u records=%u recSize=%u\n",
                    buf, dataPtr, nLines, numFields, numRecords, recordSize);
        fflush(stderr);
    });

    const uint32_t slot2bb0d0 = (0x002BB0D0u - g_ps2RecompiledFunctionTableBase) >> 2;
    static RecompiledFunction s_orig2bb0d0 = g_ps2RecompiledFunctionTable[slot2bb0d0];
    replaceFunction(0x002BB0D0u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        uint32_t ra = getRegU32(ctx, 31);
        uint32_t curVal = *reinterpret_cast<const uint32_t *>(rdram + (0x007406C8u & 0x01FFFFFFu));
        if (s_orig2bb0d0) s_orig2bb0d0(rdram, ctx, runtime);
        uint32_t ret = getRegU32(ctx, 2);
        ps2xSafeLog("[sub_002BB0D0] ra=0x%08x [0x7406C8]=%u -> v0=%u\n", ra, curVal, ret);
        fflush(stderr);
    });

    const uint32_t slot428c48 = (0x00428C48u - g_ps2RecompiledFunctionTableBase) >> 2;
    static RecompiledFunction s_orig428c48 = g_ps2RecompiledFunctionTable[slot428c48];
    replaceFunction(0x00428C48u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        uint32_t a0 = getRegU32(ctx, 4);
        uint32_t ra = getRegU32(ctx, 31);
        if (ra == 0x002BA6F8u || ra == 0x002BA6ACu || ra == 0x002BAA98u || ra == 0x002BAB48u) {
            const char *str = (a0 && (a0 & 0x01FFFFFFu) < 0x02000000u) ? reinterpret_cast<const char *>(rdram + (a0 & 0x01FFFFFFu)) : "<null>";
            if (s_orig428c48) s_orig428c48(rdram, ctx, runtime);
            uint32_t ret = getRegU32(ctx, 2);
            ps2xSafeLog("[atoi@0x%08x] str=\"%s\" (0x%08x) -> ret=%u\n", ra, str, a0, ret);
            fflush(stderr);
            return;
        }
        if (s_orig428c48) s_orig428c48(rdram, ctx, runtime);
    });
    }



    const uint32_t slot4369a8 = (0x004369A8u - g_ps2RecompiledFunctionTableBase) >> 2;
    static RecompiledFunction s_orig4369a8 = g_ps2RecompiledFunctionTable[slot4369a8];
    replaceFunction(0x004369A8u, [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        const char *env = std::getenv("PS2X_TRACE_SYNC");
        if (env && std::strcmp(env, "1") == 0)
        {
            ps2xSafeLog("[sync:direct_iWakeupThread@0x4369A8] targetTid=%d ra=0x%08x\n",
                        (int32_t)getRegU32(ctx, 4), getRegU32(ctx, 31));
            fflush(stderr);
        }
        if (s_orig4369a8) s_orig4369a8(rdram, ctx, runtime);
    });

    static auto stub_sceSifGetSreg = [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
        const uint32_t reg = getRegU32(ctx, 4);
        uint32_t val = 0;
        if (reg < 32)
        {
            if (const uint8_t *mem = getMemPtr(rdram, 0x0076A6C0u + reg * 4))
            {
                std::memcpy(&val, mem, 4);
            }
        }
        if (reg == 30 || reg == 31)
        {
            ps2xSafeLog( "[sreg] EE queried sreg[%u] -> 0x%x (ra=0x%08x)\n", reg, val, getRegU32(ctx, 31));
            fflush(stderr);
        }
        setReturnU32(ctx, val);
        ctx->pc = getRegU32(ctx, 31);
    };
    replaceFunction(0x004388F8u, stub_sceSifGetSreg);
    ps2xSafeLog( "[override] 0x004388F8 (sceSifGetSreg) registered with runtime stub\n");
    fflush(stderr);

    IsoDisc::instance().open();

    RUNTIME_LOG("ELF file loaded successfully. Entry point: 0x" << std::hex << m_cpuContext.pc << std::dec);
    return true;
}

const PS2Runtime::IoPaths &PS2Runtime::getIoPaths()
{
    return runtimeIoPaths();
}

void PS2Runtime::setIoPaths(const IoPaths &paths)
{
    IoPaths normalized = paths;
    normalized.elfPath = normalizeAbsolutePath(normalized.elfPath);
    normalized.elfDirectory = normalizeAbsolutePath(normalized.elfDirectory);
    normalized.hostRoot = normalizeAbsolutePath(normalized.hostRoot);
    normalized.cdRoot = normalizeAbsolutePath(normalized.cdRoot);
    normalized.mcRoot = normalizeAbsolutePath(normalized.mcRoot);
    normalized.cdImage = normalizeAbsolutePath(normalized.cdImage);

    if (normalized.elfDirectory.empty() && !normalized.elfPath.empty())
    {
        normalized.elfDirectory = normalized.elfPath.parent_path();
    }

    if (normalized.hostRoot.empty())
    {
        normalized.hostRoot = normalized.elfDirectory;
    }
    if (normalized.cdRoot.empty())
    {
        normalized.cdRoot = normalized.elfDirectory;
    }
    if (normalized.mcRoot.empty())
    {
        normalized.mcRoot = normalized.elfDirectory / "mc0";
    }

    runtimeIoPaths() = normalized;
}

void PS2Runtime::configureIoPathsFromElf(const std::string &elfPath)
{
    IoPaths paths = runtimeIoPaths();
    paths.elfPath = normalizeAbsolutePath(std::filesystem::path(elfPath));
    if (!paths.elfPath.empty())
    {
        paths.elfDirectory = paths.elfPath.parent_path();
    }

    if (!paths.elfDirectory.empty())
    {
        paths.hostRoot = paths.elfDirectory;
        paths.cdRoot = paths.elfDirectory;
        paths.mcRoot = paths.elfDirectory / "mc0";
    }

    setIoPaths(paths);
}

namespace
{
    bool generatedFunctionTableSlot(uint32_t address, uint32_t &slot)
    {
        if ((address & 3u) != 0u || g_ps2RecompiledFunctionTableSlotCount == 0u)
        {
            return false;
        }

        if (address < g_ps2RecompiledFunctionTableBase || address >= g_ps2RecompiledFunctionTableEnd)
        {
            return false;
        }

        const uint32_t offset = address - g_ps2RecompiledFunctionTableBase;
        slot = offset >> 2;
        return slot < g_ps2RecompiledFunctionTableSlotCount;
    }
}

bool PS2Runtime::replaceFunction(uint32_t address, RecompiledFunction func)
{
    uint32_t slot = 0u;
    if (!generatedFunctionTableSlot(address, slot))
    {
        std::cerr << "[function-table] cannot replace guest PC 0x" << std::hex << address
                  << ": outside generated dense table [0x" << g_ps2RecompiledFunctionTableBase
                  << ", 0x" << g_ps2RecompiledFunctionTableEnd << ")"
                  << std::dec << std::endl;
        return false;
    }

    g_ps2RecompiledFunctionTable[slot] = func;
    return true;
}

bool PS2Runtime::registerFunction(uint32_t address, RecompiledFunction func)
{
    return replaceFunction(address, func);
}

namespace
{
    struct BoundConfigStub
    {
        std::string name;
        void (*handler)(uint8_t*, R5900Context*, PS2Runtime*);
        bool traceNewline = false;
    };

    static std::unordered_map<uint32_t, BoundConfigStub> s_boundConfigStubs;
    static std::vector<const BoundConfigStub *> s_boundConfigStubTable; // PERF-OPT1
    static const bool s_tracePrintf = []() { // PERF-OPT1
        const char *env = std::getenv("PS2X_TRACE_PRINTF");
        return env && (std::strcmp(env, "1") == 0 || std::strcmp(env, "true") == 0);
    }();

    static const std::unordered_map<std::string, void (*)(uint8_t*, R5900Context*, PS2Runtime*)> &getAvailableRuntimeStubs()
    {
        static const std::unordered_map<std::string, void (*)(uint8_t*, R5900Context*, PS2Runtime*)> s_stubs = []{
            std::unordered_map<std::string, void (*)(uint8_t*, R5900Context*, PS2Runtime*)> m;
#define REG_STUB(name) m[#name] = &ps2_stubs::name;
            PS2_STUB_LIST(REG_STUB)
#undef REG_STUB
#define REG_SYSCALL(name) m[#name] = &ps2_syscalls::name;
            PS2_SYSCALL_LIST(REG_SYSCALL)
#undef REG_SYSCALL
            return m;
        }();
        return s_stubs;
    }

    static void genericConfigStubThunk(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t pc = ctx->pc;
        const uint32_t ra = getRegU32(ctx, 31);
        ctx->pc = ra;
        const BoundConfigStub *stub = nullptr; // PERF-OPT1
        if ((pc & 3u) == 0u && pc >= 0x100000u && pc < PS2_RAM_SIZE) [[likely]] // PERF-OPT1
        {
            const size_t idx = (pc - 0x100000u) >> 2;
            if (idx < s_boundConfigStubTable.size()) [[likely]]
            {
                stub = s_boundConfigStubTable[idx];
            }
        }
        else // PERF-OPT1
        {
            auto it = s_boundConfigStubs.find(pc);
            if (it != s_boundConfigStubs.end())
            {
                stub = &it->second;
            }
        }
        if (stub != nullptr) // PERF-OPT1
        {
            stub->handler(rdram, ctx, runtime); // PERF-OPT1
            if (s_tracePrintf && stub->traceNewline) [[unlikely]] // PERF-OPT1
            {
                std::lock_guard<std::mutex> lock(s_logMutex);
                std::fputc('\n', stderr);
                std::fflush(stderr);
            }
        }
        else
        {
            ps2xSafeLog( "[stub] genericConfigStubThunk: unbound stub at pc=0x%08x\n", pc);
            fflush(stderr);
        }
        if (ctx->pc == pc)
        {
            ctx->pc = ra;
        }
    }

    static std::unordered_map<uint32_t, std::string> s_unimplementedConfigStubs;

    static void unimplementedConfigStubThunk(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t pc = ctx->pc;
        const uint32_t ra = getRegU32(ctx, 31);
        auto it = s_unimplementedConfigStubs.find(pc);
        const char *name = (it != s_unimplementedConfigStubs.end()) ? it->second.c_str() : "unknown";
        ps2xSafeLog( "\n[FATAL] Called unimplemented config stub '%s' at 0x%08x (ra=0x%08x)!\n", name, pc, ra);
        fflush(stderr);
        ps2xFlushLog(); std::abort(); // PERF-LG
    }
}

static void registerConfigStubs(PS2Runtime &runtime, const std::string &configPath)
{
    std::ifstream file;
    std::string resolvedPath;

    std::vector<std::string> candidates;
    candidates.push_back(configPath);
    candidates.push_back("../" + configPath);
    candidates.push_back("../../" + configPath);

#ifdef _WIN32
    char exeBuf[1024] = {0};
    if (GetModuleFileNameA(NULL, exeBuf, static_cast<unsigned long>(sizeof(exeBuf))) > 0)
    {
        std::filesystem::path exeDir = std::filesystem::path(exeBuf).parent_path();
        candidates.push_back((exeDir / configPath).string());
        candidates.push_back((exeDir / ".." / configPath).string());
        candidates.push_back((exeDir / ".." / ".." / configPath).string());
        candidates.push_back((exeDir / ".." / ".." / ".." / configPath).string());
    }
#endif
    candidates.push_back("c:/ApeEscape3_Recomp/" + configPath);

    for (const auto &cand : candidates)
    {
        file.open(cand);
        if (file.is_open())
        {
            resolvedPath = cand;
            break;
        }
    }

    if (!file.is_open())
    {
        ps2xSafeLog( "\n[config-stubs] FATAL: Could not open %s in any searched location!\n", configPath.c_str());
        fflush(stderr);
        ps2xFlushLog(); std::abort(); // PERF-LG
    }

    const auto &available = getAvailableRuntimeStubs();
    size_t matchedCount = 0;
    size_t unmatchedCount = 0;

    std::string line;
    while (std::getline(file, line))
    {
        const size_t atPos = line.find("@0x");
        if (atPos == std::string::npos)
        {
            continue;
        }

        size_t startPos = line.find_first_not_of(" \t\"'");
        if (startPos == std::string::npos || startPos >= atPos)
        {
            continue;
        }
        std::string name = line.substr(startPos, atPos - startPos);
        while (!name.empty() && (name.back() == '\"' || name.back() == '\'' || name.back() == ' ' || name.back() == '\t'))
        {
            name.pop_back();
        }

        std::string addrStr = line.substr(atPos + 3);
        size_t endHex = addrStr.find_first_not_of("0123456789abcdefABCDEF");
        if (endHex != std::string::npos)
        {
            addrStr = addrStr.substr(0, endHex);
        }
        if (addrStr.empty())
        {
            continue;
        }

        uint32_t addr = 0;
        try {
            addr = static_cast<uint32_t>(std::stoul(addrStr, nullptr, 16));
        } catch (...) {
            continue;
        }

        auto it = available.find(name);
        if (it != available.end())
        {
            const bool traceNewline = (name == "vfprintf" || name == "_vfprintf_r" ||
                                       name == "sprintf" || name == "_sprintf_r" ||
                                       name == "printf" || name == "_printf_r");
            s_boundConfigStubs[addr] = {name, it->second, traceNewline};
            if ((addr & 3u) == 0u && addr >= 0x100000u && addr < PS2_RAM_SIZE) // PERF-OPT1
            {
                const size_t idx = (addr - 0x100000u) >> 2;
                if (idx >= s_boundConfigStubTable.size())
                    s_boundConfigStubTable.resize(idx + 1u, nullptr);
                s_boundConfigStubTable[idx] = &s_boundConfigStubs[addr];
            }
            runtime.replaceFunction(addr, genericConfigStubThunk);
            ++matchedCount;
        }
        else
        {
            ++unmatchedCount;
            if (!runtime.hasFunction(addr))
            {
                s_unimplementedConfigStubs[addr] = name;
                runtime.replaceFunction(addr, unimplementedConfigStubThunk);
            }
        }
    }

    if (matchedCount == 0)
    {
        ps2xSafeLog( "\n[config-stubs] FATAL: 0 stubs matched from %s!\n", resolvedPath.c_str());
        fflush(stderr);
        ps2xFlushLog(); std::abort(); // PERF-LG
    }

    ps2xSafeLog( "[config-stubs] Registered %zu stubs from %s into function table (%zu stubs unmatched in runtime)\n",
            matchedCount, resolvedPath.c_str(), unmatchedCount);
    fflush(stderr);
}

bool PS2Runtime::hasFunction(uint32_t address) const
{
    uint32_t slot = 0u;
    return generatedFunctionTableSlot(address, slot) && g_ps2RecompiledFunctionTable[slot] != nullptr;
}

const char *describeGuestBranchKind(PS2Runtime::GuestBranchKind kind)
{
    switch (kind)
    {
    case PS2Runtime::GuestBranchKind::DirectJump:
        return "DirectJump";
    case PS2Runtime::GuestBranchKind::DirectCall:
        return "DirectCall";
    case PS2Runtime::GuestBranchKind::IndirectJump:
        return "IndirectJump";
    case PS2Runtime::GuestBranchKind::IndirectCall:
        return "IndirectCall";
    case PS2Runtime::GuestBranchKind::Return:
        return "Return";
    default:
        return "Unknown";
    }
}

PS2Runtime::RecompiledFunction PS2Runtime::lookupFunction(uint32_t address)
{
    pushDispatchPc(address);

    uint32_t slot = 0u;
    if (generatedFunctionTableSlot(address, slot))
    {
        RecompiledFunction fn = g_ps2RecompiledFunctionTable[slot];
        if (fn != nullptr)
        {
            return fn;
        }
    }

    std::cerr << "Error: No exact recompiled function for guest PC 0x" << std::hex << address
              << " tableBase=0x" << g_ps2RecompiledFunctionTableBase
              << " tableEnd=0x" << g_ps2RecompiledFunctionTableEnd
              << " codeRegion=" << (m_memory.isCodeAddress(address) ? "yes" : "no")
              << " trace=" << formatDispatchHistory()
              << std::dec << std::endl;

    static RecompiledFunction missingFunction = [](uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t badPc = ctx->pc;
        runtime->reportMissingFunction(rdram,
                                       ctx,
                                       badPc,
                                       0u,
                                       PS2Runtime::GuestBranchKind::IndirectJump,
                                       "dispatch");
    };

    return missingFunction;
}

void PS2Runtime::setMissingFunctionPolicy(MissingFunctionPolicy policy)
{
    m_missingFunctionPolicy.store(static_cast<uint32_t>(policy), std::memory_order_release);
}

PS2Runtime::MissingFunctionPolicy PS2Runtime::missingFunctionPolicy() const
{
    return static_cast<MissingFunctionPolicy>(m_missingFunctionPolicy.load(std::memory_order_acquire));
}

void PS2Runtime::resetMissingFunctionReportOnce()
{
    m_missingFunctionReported.store(false, std::memory_order_release);
}

void PS2Runtime::reportMissingFunction(uint8_t *rdram,
                                       R5900Context *ctx,
                                       uint32_t targetPc,
                                       uint32_t sourcePc,
                                       GuestBranchKind kind,
                                       const char *debugName)
{
    const MissingFunctionPolicy policy = missingFunctionPolicy();
    const bool firstReport = !m_missingFunctionReported.exchange(true, std::memory_order_acq_rel);

    const uint32_t pc = ctx->pc;
    const uint32_t ra = static_cast<uint32_t>(_mm_extract_epi32(ctx->r[31], 0));
    const uint32_t sp = static_cast<uint32_t>(_mm_extract_epi32(ctx->r[29], 0));
    const uint32_t gp = static_cast<uint32_t>(_mm_extract_epi32(ctx->r[28], 0));
    const uint32_t a0 = static_cast<uint32_t>(_mm_extract_epi32(ctx->r[4], 0));
    const uint32_t a1 = static_cast<uint32_t>(_mm_extract_epi32(ctx->r[5], 0));
    const uint32_t a2 = static_cast<uint32_t>(_mm_extract_epi32(ctx->r[6], 0));
    const uint32_t a3 = static_cast<uint32_t>(_mm_extract_epi32(ctx->r[7], 0));
    const uint32_t s0 = static_cast<uint32_t>(_mm_extract_epi32(ctx->r[16], 0));
    const uint32_t s1 = static_cast<uint32_t>(_mm_extract_epi32(ctx->r[17], 0));
    const uint32_t v0 = static_cast<uint32_t>(_mm_extract_epi32(ctx->r[2], 0));
    const uint32_t v1 = static_cast<uint32_t>(_mm_extract_epi32(ctx->r[3], 0));

    auto readGuestU32At = [rdram](uint32_t addr, uint32_t &out) -> bool
    {
        // TODO this !rdram exist only because of test fix those test later
        if (!rdram || addr > PS2_RAM_SIZE - sizeof(uint32_t))
        {
            out = 0u;
            return false;
        }

        std::memcpy(&out, rdram + addr, sizeof(uint32_t));
        return true;
    };

    auto readGuestU32Offset = [&readGuestU32At](uint32_t base, uint32_t offset, uint32_t &out) -> bool
    {
        if (base > PS2_RAM_SIZE - sizeof(uint32_t) || offset > PS2_RAM_SIZE - sizeof(uint32_t) - base)
        {
            out = 0u;
            return false;
        }

        return readGuestU32At(base + offset, out);
    };

    uint32_t a0Word0 = 0u;
    uint32_t a0Word4 = 0u;
    uint32_t a0Word8 = 0u;
    uint32_t a0WordC = 0u;
    const bool a0Readable =
        readGuestU32Offset(a0, 0x00u, a0Word0) &&
        readGuestU32Offset(a0, 0x04u, a0Word4) &&
        readGuestU32Offset(a0, 0x08u, a0Word8) &&
        readGuestU32Offset(a0, 0x0cu, a0WordC);

    uint32_t s0Word0 = 0u;
    uint32_t s0Word4 = 0u;
    uint32_t s0Word8 = 0u;
    uint32_t s0WordC = 0u;
    const bool s0Readable =
        readGuestU32Offset(s0, 0x00u, s0Word0) &&
        readGuestU32Offset(s0, 0x04u, s0Word4) &&
        readGuestU32Offset(s0, 0x08u, s0Word8) &&
        readGuestU32Offset(s0, 0x0cu, s0WordC);

    uint32_t recordWord0 = 0u;
    uint32_t recordWord4 = 0u;
    uint32_t recordWord8 = 0u;
    uint32_t recordWordC = 0u;
    const bool recordReadable =
        s0Readable && s0Word4 != 0u &&
        readGuestU32Offset(s0Word4, 0x00u, recordWord0) &&
        readGuestU32Offset(s0Word4, 0x04u, recordWord4) &&
        readGuestU32Offset(s0Word4, 0x08u, recordWord8) &&
        readGuestU32Offset(s0Word4, 0x0cu, recordWordC);

    uint32_t vtableSlot0 = 0u;
    uint32_t vtableSlot4 = 0u;
    uint32_t vtableSlot8 = 0u;
    uint32_t vtableSlotC = 0u;
    const bool vtableReadable =
        a0Readable && a0Word0 != 0u &&
        readGuestU32Offset(a0Word0, 0x00u, vtableSlot0) &&
        readGuestU32Offset(a0Word0, 0x04u, vtableSlot4) &&
        readGuestU32Offset(a0Word0, 0x08u, vtableSlot8) &&
        readGuestU32Offset(a0Word0, 0x0cu, vtableSlotC);

    if (firstReport)
    {
        std::ostringstream oss;
        oss << "[guest-branch:missing-target] kind=" << describeGuestBranchKind(kind)
            << " op=" << (debugName ? debugName : "<unknown>")
            << " source=0x" << std::hex << sourcePc
            << " target=0x" << targetPc
            << " pc=0x" << pc
            << " ra=0x" << ra
            << " sp=0x" << sp
            << " gp=0x" << gp
            << " a0=0x" << a0
            << " a1=0x" << a1
            << " a2=0x" << a2
            << " a3=0x" << a3
            << " s0=0x" << s0
            << " s1=0x" << s1
            << " v0=0x" << v0
            << " v1=0x" << v1
            << " a0Readable=" << (a0Readable ? "yes" : "no")
            << " a0[0]=0x" << a0Word0
            << " a0[4]=0x" << a0Word4
            << " a0[8]=0x" << a0Word8
            << " a0[c]=0x" << a0WordC
            << " s0Readable=" << (s0Readable ? "yes" : "no")
            << " s0[0]=0x" << s0Word0
            << " s0[4]=0x" << s0Word4
            << " s0[8]=0x" << s0Word8
            << " s0[c]=0x" << s0WordC
            << " recordReadable=" << (recordReadable ? "yes" : "no")
            << " record[0]=0x" << recordWord0
            << " record[4]=0x" << recordWord4
            << " record[8]=0x" << recordWord8
            << " record[c]=0x" << recordWordC
            << " vtableReadable=" << (vtableReadable ? "yes" : "no")
            << " vtbl[0]=0x" << vtableSlot0
            << " vtbl[4]=0x" << vtableSlot4
            << " vtbl[8]=0x" << vtableSlot8
            << " vtbl[c]=0x" << vtableSlotC
            << " codeRegion=" << (m_memory.isCodeAddress(targetPc) ? "yes" : "no")
            << " policy=" << static_cast<uint32_t>(policy)
            << " trace=" << formatDispatchHistory()
            << std::dec;

        static std::mutex s_missingFunctionLogMutex;
        {
            std::lock_guard<std::mutex> lock(s_missingFunctionLogMutex);
            ps2xSafeLog("%s\n", oss.str().c_str()); // FIX-CR3
        }
    }

    if (firstReport && policy == MissingFunctionPolicy::BreakOnce)
    {
#if defined(_MSC_VER)
        __debugbreak();
#endif // TODO others breakpoints
    }

    if (ctx)
    {
        ctx->pc = targetPc;
    }

    if (policy == MissingFunctionPolicy::Stop)
    {
        extern void ps2xLevelHoldShutdown(); // FEAT-T104
    ps2xLevelHoldShutdown(); // FEAT-T104
    requestStop();
    }
}

static void reportUnimplementedInterp(uint32_t pc, uint32_t inst) // FIX-CR6
{ // FIX-CR6
    static std::mutex s_unimplMutex; // FIX-CR6
    static std::set<uint32_t> s_unimplSeen; // FIX-CR6
    { // FIX-CR6
        std::lock_guard<std::mutex> lock(s_unimplMutex); // FIX-CR6
        if (s_unimplSeen.size() >= 200 || !s_unimplSeen.insert(pc).second) // FIX-CR6
        { // FIX-CR6
            return; // FIX-CR6
        } // FIX-CR6
    } // FIX-CR6
    ps2xSafeLog("[guest-fallback-interp] UNIMPLEMENTED pc=0x%08x inst=0x%08x op=0x%02x funct=0x%02x\n", // FIX-CR6
                pc, inst, inst >> 26, inst & 0x3Fu); // FIX-CR6
} // FIX-CR6

static bool executeUnrecompiledCode(uint8_t *rdram,
                                    R5900Context *ctx,
                                    uint32_t targetPc,
                                    uint32_t sourcePc,
                                    uint32_t fallthroughPc,
                                    PS2Runtime::GuestBranchKind kind,
                                    const char *debugName,
                                    PS2Runtime *runtime)
{
    const bool isCall = (kind == PS2Runtime::GuestBranchKind::DirectCall || kind == PS2Runtime::GuestBranchKind::IndirectCall);
    uint32_t pc = targetPc;
    const uint32_t initialRa = static_cast<uint32_t>(_mm_extract_epi32(ctx->r[31], 0));

    static uint32_t s_interpCount = 0;
    // C334: log every distinct fallback target once (these are real functions the recompiler hid; the fallback interpreter has no MMI/lq)
    static std::mutex s_interpSeenMutex;
    static std::set<uint32_t> s_interpSeen;
    bool newTarget = false;
    {
        std::lock_guard<std::mutex> lock(s_interpSeenMutex);
        newTarget = s_interpSeen.insert(targetPc).second;
    }
    if (newTarget || ++s_interpCount <= 20 || (s_interpCount % 1000) == 0)
    {
        ps2xSafeLog("[guest-fallback-interp] entry #%u targetPc=0x%08x from sourcePc=0x%08x kind=%s ra=0x%08x\n",
                    s_interpCount, targetPc, sourcePc, describeGuestBranchKind(kind), initialRa);
        fflush(stderr);
    }

    auto readGPR = [ctx](int r) -> uint64_t {
        if (r == 0) return 0;
        return static_cast<uint64_t>(_mm_cvtsi128_si64(ctx->r[r]));
    };
    auto readGPR32 = [ctx](int r) -> uint32_t {
        if (r == 0) return 0;
        return static_cast<uint32_t>(_mm_extract_epi32(ctx->r[r], 0));
    };
    auto writeGPR32 = [ctx](int r, uint32_t val) {
        if (r != 0) {
            ctx->r[r] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(val)));
        }
    };
    auto writeGPR64 = [ctx](int r, uint64_t val) {
        if (r != 0) {
            ctx->r[r] = _mm_set_epi64x(0, static_cast<int64_t>(val));
        }
    };

    auto read8 = [rdram](uint32_t a) -> uint8_t {
        return *reinterpret_cast<const uint8_t *>(rdram + (a & PS2_RAM_MASK));
    };
    auto read16 = [rdram](uint32_t a) -> uint16_t {
        return *reinterpret_cast<const uint16_t *>(rdram + (a & PS2_RAM_MASK));
    };
    auto read32 = [rdram](uint32_t a) -> uint32_t {
        return *reinterpret_cast<const uint32_t *>(rdram + (a & PS2_RAM_MASK));
    };
    auto read64 = [rdram](uint32_t a) -> uint64_t {
        return *reinterpret_cast<const uint64_t *>(rdram + (a & PS2_RAM_MASK));
    };
    auto write8 = [rdram](uint32_t a, uint8_t v) {
        *reinterpret_cast<uint8_t *>(rdram + (a & PS2_RAM_MASK)) = v;
    };
    auto write16 = [rdram](uint32_t a, uint16_t v) {
        *reinterpret_cast<uint16_t *>(rdram + (a & PS2_RAM_MASK)) = v;
    };
    auto write32 = [rdram](uint32_t a, uint32_t v) {
        *reinterpret_cast<uint32_t *>(rdram + (a & PS2_RAM_MASK)) = v;
    };
    auto write64 = [rdram](uint32_t a, uint64_t v) {
        *reinterpret_cast<uint64_t *>(rdram + (a & PS2_RAM_MASK)) = v;
    };

    uint32_t stepLimit = 50000;
    while (stepLimit-- > 0 && !runtime->isStopRequested())
    {
        if (pc != targetPc && runtime->hasFunction(pc))
        {
            ctx->pc = pc;
            PS2Runtime::RecompiledFunction fn = runtime->lookupFunction(pc);
            fn(rdram, ctx, runtime);
            if (isCall && (ctx->pc == initialRa || ctx->pc == fallthroughPc || ctx->pc == 0))
            {
                return true;
            }
            pc = ctx->pc;
            if (pc == 0 || pc == initialRa || pc == fallthroughPc)
            {
                break;
            }
            continue;
        }

        if (pc < 0x00100000u || pc >= PS2_RAM_SIZE)
        {
            ps2xSafeLog("[guest-fallback-interp] PC out of range: 0x%08x\n", pc);
            break;
        }

        uint32_t inst = read32(pc);
        uint32_t op = inst >> 26;
        uint32_t rs = (inst >> 21) & 0x1F;
        uint32_t rt = (inst >> 16) & 0x1F;
        uint32_t rd = (inst >> 11) & 0x1F;
        uint32_t shamt = (inst >> 6) & 0x1F;
        uint32_t funct = inst & 0x3F;
        int16_t imm16 = static_cast<int16_t>(inst & 0xFFFF);
        uint16_t uimm16 = static_cast<uint16_t>(inst & 0xFFFF);
        uint32_t signImm32 = static_cast<uint32_t>(static_cast<int32_t>(imm16));

        auto execInst = [&](uint32_t i_pc, uint32_t i_inst) {
            uint32_t i_op = i_inst >> 26;
            uint32_t i_rs = (i_inst >> 21) & 0x1F;
            uint32_t i_rt = (i_inst >> 16) & 0x1F;
            uint32_t i_rd = (i_inst >> 11) & 0x1F;
            uint32_t i_shamt = (i_inst >> 6) & 0x1F;
            uint32_t i_funct = i_inst & 0x3F;
            int16_t i_imm16 = static_cast<int16_t>(i_inst & 0xFFFF);
            uint16_t i_uimm16 = static_cast<uint16_t>(i_inst & 0xFFFF);
            uint32_t i_signImm32 = static_cast<uint32_t>(static_cast<int32_t>(i_imm16));

            if (i_op == 0) // SPECIAL
            {
                switch (i_funct)
                {
                case 0x00: writeGPR32(i_rd, readGPR32(i_rt) << i_shamt); break; // SLL
                case 0x02: writeGPR32(i_rd, readGPR32(i_rt) >> i_shamt); break; // SRL
                case 0x03: writeGPR32(i_rd, static_cast<int32_t>(readGPR32(i_rt)) >> i_shamt); break; // SRA
                case 0x04: writeGPR32(i_rd, readGPR32(i_rt) << (readGPR32(i_rs) & 0x1F)); break; // SLLV
                case 0x06: writeGPR32(i_rd, readGPR32(i_rt) >> (readGPR32(i_rs) & 0x1F)); break; // SRLV
                case 0x07: writeGPR32(i_rd, static_cast<int32_t>(readGPR32(i_rt)) >> (readGPR32(i_rs) & 0x1F)); break; // SRAV
                case 0x0A: if (readGPR32(i_rt) == 0) writeGPR64(i_rd, readGPR(i_rs)); break; // MOVZ
                case 0x0B: if (readGPR32(i_rt) != 0) writeGPR64(i_rd, readGPR(i_rs)); break; // MOVN
                case 0x0F: break; // SYNC
                case 0x14: writeGPR64(i_rd, readGPR(i_rt) << (readGPR32(i_rs) & 0x3F)); break; // DSLLV
                case 0x16: writeGPR64(i_rd, readGPR(i_rt) >> (readGPR32(i_rs) & 0x3F)); break; // DSRLV
                case 0x17: writeGPR64(i_rd, static_cast<int64_t>(readGPR(i_rt)) >> (readGPR32(i_rs) & 0x3F)); break; // DSRAV
                case 0x20: // ADD
                case 0x21: writeGPR32(i_rd, readGPR32(i_rs) + readGPR32(i_rt)); break; // ADDU
                case 0x22: // SUB
                case 0x23: writeGPR32(i_rd, readGPR32(i_rs) - readGPR32(i_rt)); break; // SUBU
                case 0x24: writeGPR64(i_rd, readGPR(i_rs) & readGPR(i_rt)); break; // AND
                case 0x25: writeGPR64(i_rd, readGPR(i_rs) | readGPR(i_rt)); break; // OR
                case 0x26: writeGPR64(i_rd, readGPR(i_rs) ^ readGPR(i_rt)); break; // XOR
                case 0x27: writeGPR64(i_rd, ~(readGPR(i_rs) | readGPR(i_rt))); break; // NOR
                case 0x2A: writeGPR32(i_rd, (static_cast<int32_t>(readGPR32(i_rs)) < static_cast<int32_t>(readGPR32(i_rt))) ? 1 : 0); break; // SLT
                case 0x2B: writeGPR32(i_rd, (readGPR32(i_rs) < readGPR32(i_rt)) ? 1 : 0); break; // SLTU
                case 0x2C: // DADD
                case 0x2D: writeGPR64(i_rd, readGPR(i_rs) + readGPR(i_rt)); break; // DADDU
                case 0x2E: // DSUB
                case 0x2F: writeGPR64(i_rd, readGPR(i_rs) - readGPR(i_rt)); break; // DSUBU
                case 0x38: writeGPR64(i_rd, readGPR(i_rt) << i_shamt); break; // DSLL
                case 0x3A: writeGPR64(i_rd, readGPR(i_rt) >> i_shamt); break; // DSRL
                case 0x3B: writeGPR64(i_rd, static_cast<int64_t>(readGPR(i_rt)) >> i_shamt); break; // DSRA
                case 0x3C: writeGPR64(i_rd, readGPR(i_rt) << (i_shamt + 32)); break; // DSLL32
                case 0x3E: writeGPR64(i_rd, readGPR(i_rt) >> (i_shamt + 32)); break; // DSRL32
                case 0x3F: writeGPR64(i_rd, static_cast<int64_t>(readGPR(i_rt)) >> (i_shamt + 32)); break; // DSRA32
                default: reportUnimplementedInterp(i_pc, i_inst); break; // FIX-CR6
                }
            }
            else
            {
                switch (i_op)
                {
                case 0x08: // ADDI
                case 0x09: writeGPR32(i_rt, readGPR32(i_rs) + i_signImm32); break; // ADDIU
                case 0x0A: writeGPR32(i_rt, (static_cast<int32_t>(readGPR32(i_rs)) < static_cast<int32_t>(i_signImm32)) ? 1 : 0); break; // SLTI
                case 0x0B: writeGPR32(i_rt, (readGPR32(i_rs) < i_signImm32) ? 1 : 0); break; // SLTIU
                case 0x0C: writeGPR64(i_rt, readGPR(i_rs) & static_cast<uint64_t>(i_uimm16)); break; // ANDI
                case 0x0D: writeGPR64(i_rt, readGPR(i_rs) | static_cast<uint64_t>(i_uimm16)); break; // ORI
                case 0x0E: writeGPR64(i_rt, readGPR(i_rs) ^ static_cast<uint64_t>(i_uimm16)); break; // XORI
                case 0x0F: writeGPR32(i_rt, static_cast<uint32_t>(i_uimm16) << 16); break; // LUI
                case 0x19: writeGPR64(i_rt, readGPR(i_rs) + static_cast<int64_t>(i_imm16)); break; // DADDIU
                case 0x20: { uint32_t ea = readGPR32(i_rs) + i_signImm32; writeGPR32(i_rt, static_cast<int8_t>(read8(ea))); break; } // LB
                case 0x21: { uint32_t ea = readGPR32(i_rs) + i_signImm32; writeGPR32(i_rt, static_cast<int16_t>(read16(ea))); break; } // LH
                case 0x23: { uint32_t ea = readGPR32(i_rs) + i_signImm32; writeGPR32(i_rt, read32(ea)); break; } // LW
                case 0x24: { uint32_t ea = readGPR32(i_rs) + i_signImm32; writeGPR32(i_rt, read8(ea)); break; } // LBU
                case 0x25: { uint32_t ea = readGPR32(i_rs) + i_signImm32; writeGPR32(i_rt, read16(ea)); break; } // LHU
                case 0x27: { uint32_t ea = readGPR32(i_rs) + i_signImm32; writeGPR64(i_rt, read32(ea)); break; } // LWU
                case 0x37: { uint32_t ea = readGPR32(i_rs) + i_signImm32; writeGPR64(i_rt, read64(ea)); break; } // LD
                case 0x28: { uint32_t ea = readGPR32(i_rs) + i_signImm32; write8(ea, static_cast<uint8_t>(readGPR32(i_rt))); break; } // SB
                case 0x29: { uint32_t ea = readGPR32(i_rs) + i_signImm32; write16(ea, static_cast<uint16_t>(readGPR32(i_rt))); break; } // SH
                case 0x2B: { uint32_t ea = readGPR32(i_rs) + i_signImm32; write32(ea, readGPR32(i_rt)); break; } // SW
                case 0x3F: { uint32_t ea = readGPR32(i_rs) + i_signImm32; write64(ea, readGPR(i_rt)); break; } // SD
                default: reportUnimplementedInterp(i_pc, i_inst); break; // FIX-CR6
                }
            }
        };

        if (op == 0 && funct == 0x08) // JR rs
        {
            uint32_t jumpTarget = readGPR32(rs);
            execInst(pc + 4, read32(pc + 4));
            ctx->pc = jumpTarget;
            if (isCall && (jumpTarget == initialRa || jumpTarget == fallthroughPc || rs == 31))
            {
                return true;
            }
            pc = jumpTarget;
            continue;
        }
        else if (op == 0 && funct == 0x09) // JALR rd, rs
        {
            uint32_t callTarget = readGPR32(rs);
            uint32_t returnAddr = pc + 8;
            writeGPR32(rd, returnAddr);
            execInst(pc + 4, read32(pc + 4));
            if (runtime->hasFunction(callTarget))
            {
                ctx->pc = callTarget;
                PS2Runtime::RecompiledFunction fn = runtime->lookupFunction(callTarget);
                fn(rdram, ctx, runtime);
                pc = returnAddr;
            }
            else
            {
                pc = callTarget;
            }
            continue;
        }
        else if (op == 0x02) // J target
        {
            uint32_t jumpTarget = (pc & 0xF0000000u) | ((inst & 0x03FFFFFFu) << 2);
            execInst(pc + 4, read32(pc + 4));
            pc = jumpTarget;
            continue;
        }
        else if (op == 0x03) // JAL target
        {
            uint32_t callTarget = (pc & 0xF0000000u) | ((inst & 0x03FFFFFFu) << 2);
            uint32_t returnAddr = pc + 8;
            writeGPR32(31, returnAddr);
            execInst(pc + 4, read32(pc + 4));
            if (runtime->hasFunction(callTarget))
            {
                ctx->pc = callTarget;
                PS2Runtime::RecompiledFunction fn = runtime->lookupFunction(callTarget);
                fn(rdram, ctx, runtime);
                pc = returnAddr;
            }
            else
            {
                pc = callTarget;
            }
            continue;
        }
        else if (op == 0x04 || op == 0x05 || op == 0x06 || op == 0x07 || op == 0x01) // Branches
        {
            bool taken = false;
            if (op == 0x04) taken = (readGPR(rs) == readGPR(rt)); // BEQ
            else if (op == 0x05) taken = (readGPR(rs) != readGPR(rt)); // BNE
            else if (op == 0x06) taken = (static_cast<int64_t>(readGPR(rs)) <= 0); // BLEZ
            else if (op == 0x07) taken = (static_cast<int64_t>(readGPR(rs)) > 0); // BGTZ
            else if (op == 0x01) { // REGIMM
                if (rt == 0x00) taken = (static_cast<int64_t>(readGPR(rs)) < 0); // BLTZ
                else if (rt == 0x01) taken = (static_cast<int64_t>(readGPR(rs)) >= 0); // BGEZ
            }
            uint32_t branchTarget = pc + 4 + (static_cast<int32_t>(imm16) << 2);
            execInst(pc + 4, read32(pc + 4)); // delay slot
            pc = taken ? branchTarget : (pc + 8);
            continue;
        }
        else
        {
            execInst(pc, inst);
            pc += 4;
        }
    }

    ctx->pc = pc;
    return true;
}

struct EeProfilerScope {
    static inline thread_local int s_depth = 0;
    // PERF-IR: rdtsc ticks instead of two steady_clock reads (QPC) per outermost dispatch (~7% of the EE thread in kb); g_profEeUs holds TSC ticks, converted to us at the [prof] line.
    static inline thread_local uint64_t s_start = 0;
    EeProfilerScope() {
        if (s_depth++ == 0) {
            s_start = __rdtsc();
        }
    }
    ~EeProfilerScope() {
        if (--s_depth == 0) {
            g_profEeUs.fetch_add(__rdtsc() - s_start, std::memory_order_relaxed);
        }
    }
};

// PERF-LM (PS2X_ACCT_BATCH=1): guest-call dispatch cycles are accumulated and applied via EeScheduler::accountCycles in steps of >= 256.
// EeScheduler::accountCycles merges g_acctPending into every other caller's count (so checkpoint/preemption, syscalls always see exact time);
// the slow Load/Store paths flush before any IO-region access (timers, INTC, DMAC...).
constinit thread_local uint32_t g_acctPending = 0; // BIG1
constinit thread_local int32_t g_ckptLeft = 0, g_ckptArmed = 0; // BIG1
bool g_fnReplayActive = false; // PROBE-FR1d
bool g_fnReplaySuppressDcall = false; // PROBE-FR2
uint32_t g_fnReplayStopPc = 0u; // PROBE-FR3
bool g_fnReplayBlocked = false; // PROBE-FR3
struct FnReplaySkipEntry // PROBE-FR5
{
    uint32_t pc;
    uint64_t v0;
};
static constexpr size_t kFnReplayMaxSkip = 8u; // PROBE-FR5
static FnReplaySkipEntry g_fnReplaySkips[kFnReplayMaxSkip]{}; // PROBE-FR5
size_t g_fnReplaySkipCount = 0u; // PROBE-FR5
static uint32_t g_fnReplayCurrentIter = 0u; // PROBE-FR6
static uint32_t g_fnReplaySkipHitCount = 0u; // PROBE-FR6
static uint8_t *g_fr7Ram = nullptr; // PROBE-FR7
static uint32_t g_fr7VsyncAddr = 0x00649DE4u; // PROBE-FR7
static void fr7SetVsyncWord() // PROBE-FR7
{
    if (!g_fr7Ram)
        return;
    const uint32_t one = 1u;
    std::memcpy(g_fr7Ram + (g_fr7VsyncAddr & 0x01FFFFFFu), &one, sizeof(one));
}
static uint32_t g_fr7SkipRa[12]{}; // PROBE-FR7
static uint32_t g_fr7SkipRaN[12]{}; // PROBE-FR7
static uint32_t g_fr7SkipRaCount = 0u; // PROBE-FR7
static uint32_t g_fr7SkipCtxLogs = 0u; // PROBE-FR7
static uint32_t g_fr7Entries[8]{}; // PROBE-FR7
static uint32_t g_fr7EntryCount = 0u; // PROBE-FR7
bool ps2xFnReplayTrySkip(R5900Context *ctx, uint32_t targetPc) // PROBE-FR5 // PROBE-FR6
{
    const size_t count = g_fnReplaySkipCount;
    for (size_t i = 0u; i < count; ++i)
    {
        if (g_fnReplaySkips[i].pc == targetPc)
        {
            fr7SetVsyncWord(); // PROBE-FR7
            { // PROBE-FR7
                const uint32_t ra7 =static_cast<uint32_t>(_mm_extract_epi32(ctx->r[31], 0));
                uint32_t k = 0u;
                while (k < g_fr7SkipRaCount && g_fr7SkipRa[k] != ra7)
                    ++k;
                if (k == g_fr7SkipRaCount && k < 12u)
                {
                    g_fr7SkipRa[k] = ra7;
                    g_fr7SkipRaN[k] = 0u;
                    ++g_fr7SkipRaCount;
                }
                if (k < 12u)
                    ++g_fr7SkipRaN[k];
                if (g_fr7SkipCtxLogs < 3u)
                {
                    ++g_fr7SkipCtxLogs;
                    ps2xSafeLog("[fnreplay] skipctx pc=0x%08x ra=0x%08x a0=0x%08x a1=0x%08x sp=0x%08x s0=0x%08x s1=0x%08x\n", targetPc, ra7,
                                static_cast<uint32_t>(_mm_extract_epi32(ctx->r[4], 0)), static_cast<uint32_t>(_mm_extract_epi32(ctx->r[5], 0)),
                                static_cast<uint32_t>(_mm_extract_epi32(ctx->r[29], 0)), static_cast<uint32_t>(_mm_extract_epi32(ctx->r[16], 0)),
                                static_cast<uint32_t>(_mm_extract_epi32(ctx->r[17], 0)));
                }
            }
            if (g_fnReplaySkipHitCount < 5u) // PROBE-FR6
            {
                ps2xSafeLog("[fnreplay] skip hit pc=0x%08x iter=%u\n", targetPc, g_fnReplayCurrentIter);
                ++g_fnReplaySkipHitCount;
            }
            ctx->r[2] = _mm_set_epi64x(0, static_cast<int64_t>(g_fnReplaySkips[i].v0));
            ctx->pc = static_cast<uint32_t>(_mm_extract_epi32(ctx->r[31], 0));
            return true;
        }
    }
    return false;
}
static uint32_t g_fnReplayBlockedPc = 0u; // PROBE-FR3
static uint64_t g_fnReplaySteps = 0u; // PROBE-FR3
static std::chrono::steady_clock::time_point g_fnReplayIterStart{}; // PROBE-FR3
static constexpr uint64_t kFnReplayMaxSteps = 50000000ull; // PROBE-FR3
static EeScheduler *g_acctSched = nullptr;
static inline bool acctBatchEnabled()
{
    static const bool s_on = []() {
        const char *e = std::getenv("PS2X_ACCT_BATCH");
        // REVERSAL: PS2X_ACCT_BATCH=0 restores per-call accountCycles (docs/REVERSAL_MEMO.md)
        const bool on = !(e && e[0] == '0');
        if (on) { ::ps2xSafeLog("[acctbatch] ON\n"); fflush(stderr); }
        return on;
    }();
    return s_on;
}
// PROBE-FR7: replay-virtual EE timer: advances PS2Memory EE timers deterministically, emulates timer1 overflow IRQ handler (RAM 0x6A2E20 += 1)
static PS2Memory *g_fnReplayMem = nullptr; // PROBE-FR7
static uint8_t *g_fnReplayRdram = nullptr; // PROBE-FR7
static uint64_t g_fnReplayPendCycles = 0u; // PROBE-FR7
static bool g_fnReplayOvfLogged = false; // PROBE-FR7
static uint32_t g_fnReplayT1ReadLogs = 0u; // PROBE-FR7
static uint64_t g_replayCycles = 0u; // PROBE-FR7
static uint64_t g_fnReplayT1Reads = 0u; // PROBE-FR7
static bool g_fnReplayOvfFlag = false; // PROBE-FR7
static uint32_t g_fnReplayOvfLogs = 0u; // PROBE-FR7
static void fnReplayTickTimers(uint64_t cycles) // PROBE-FR7: bypass virtual timer (count = cycles>>8)
{
    if (!g_fnReplayRdram || cycles == 0u)
        return;
    const uint64_t oldEpoch = g_replayCycles >> 24;
    g_replayCycles += cycles;
    const uint64_t newEpoch = g_replayCycles >> 24;
    for (uint64_t e = oldEpoch; e < newEpoch; ++e)
    {
        uint64_t v = 0u;
        std::memcpy(&v, g_fnReplayRdram + 0x006A2E20u, sizeof(v));
        ++v;
        std::memcpy(g_fnReplayRdram + 0x006A2E20u, &v, sizeof(v));
        g_fnReplayOvfFlag = true;
        if (g_fnReplayOvfLogs++ < 5u)
            ps2xSafeLog("[fnreplay] timer1 ovf -> %llu\n", static_cast<unsigned long long>(v));
    }
}
// PROBE-FR7: returns true and sets out if vaddr is a replay-served timer register read
static bool fnReplayTimerRead(uint32_t vaddr, uint32_t &out)
{
    const uint32_t a = vaddr & 0x1FFFFFFFu;
    if (a != 0x10001000u && a != 0x10001010u)
        return false;
    if (g_fnReplayPendCycles != 0u)
    {
        const uint64_t c = g_fnReplayPendCycles;
        g_fnReplayPendCycles = 0u;
        fnReplayTickTimers(c);
    }
    if (a == 0x10001000u)
    {
        static const uint64_t s_readTick = []() {
            const char *e = std::getenv("PS2X_FNREPLAY_READTICK");
            return e ? std::strtoull(e, nullptr, 10) : 20000ull;
        }();
        ++g_fnReplayT1Reads;
        fnReplayTickTimers(s_readTick);
        out =static_cast<uint32_t>((g_replayCycles >> 8) & 0xFFFFu);
        if (g_fnReplayT1ReadLogs < 3u)
        {
            ++g_fnReplayT1ReadLogs;
            ps2xSafeLog("[fnreplay] t1read=0x%x\n", out);
        }
    }
    else
    {
        out = 0x0282u | (g_fnReplayOvfFlag ? 0x0800u : 0u);
        g_fnReplayOvfFlag = false;
    }
    return true;
}
static inline void acctDispatch(EeScheduler *s)
{
    if (g_fnReplayActive) // PROBE-FR1d
    {
        g_fnReplayPendCycles += EeScheduler::kGuestDispatchCycles; // PROBE-FR7
        return;
    }
    if (acctBatchEnabled())
    {
        g_acctSched = s;
        g_acctPending += EeScheduler::kGuestDispatchCycles;
        if (g_acctPending >= 256u)
        {
            const uint32_t p = g_acctPending;
            g_acctPending = 0;
            s->accountCycles(p);
        }
    }
    else
    {
        s->accountCycles(EeScheduler::kGuestDispatchCycles);
    }
}
static inline void acctFlushForIo(uint32_t vaddr)
{
    if (g_fnReplayActive) // PROBE-FR1d
    {
        g_acctPending = 0u;
        return;
    }
    if (g_acctPending != 0u && (vaddr & 0x1FFFFFFFu) >= 0x10000000u && g_acctSched)
    {
        const uint32_t p = g_acctPending;
        g_acctPending = 0;
        g_acctSched->accountCycles(p);
    }
}

// PERF-LL: cold probe blocks of dispatchGuestBranch, moved verbatim (same order, run only when a probe is enabled)
static bool dispatchAnyProbeEnabled()
{
    static const bool s_any = isVu3dProbeEnabled() || (std::getenv("PS2X_DISPATCH_PROBES") != nullptr);
    return s_any;
}
__declspec(noinline) static void dispatchGuestBranchProbes(uint8_t *rdram, R5900Context *ctx, uint32_t targetPc, uint32_t sourcePc, bool isCall)
{
    if (isVu3dProbeEnabled())
    {
        if (targetPc == 0x002540E4u || targetPc == 0x00359EFCu || targetPc == 0x00254280u)
        {
            static std::atomic<uint32_t> s_eyTgtCount_2540E4{0};
            static std::atomic<uint32_t> s_eyTgtCount_359EFC{0};
            static std::atomic<uint32_t> s_eyTgtCount_254280{0};

            uint32_t count = 0;
            if (targetPc == 0x002540E4u) count = s_eyTgtCount_2540E4.fetch_add(1, std::memory_order_relaxed);
            else if (targetPc == 0x00359EFCu) count = s_eyTgtCount_359EFC.fetch_add(1, std::memory_order_relaxed);
            else if (targetPc == 0x00254280u) count = s_eyTgtCount_254280.fetch_add(1, std::memory_order_relaxed);

            if (count < 40u)
            {
                alignas(16) uint32_t a3w[4]{};
                _mm_storeu_si128(reinterpret_cast<__m128i *>(a3w), ctx->r[7]);

                alignas(16) uint32_t vf0w[4]{}, vf1w[4]{}, vf2w[4]{};
                _mm_storeu_si128(reinterpret_cast<__m128i *>(vf0w), _mm_castps_si128(ctx->vu0_vf[0]));
                _mm_storeu_si128(reinterpret_cast<__m128i *>(vf1w), _mm_castps_si128(ctx->vu0_vf[1]));
                _mm_storeu_si128(reinterpret_cast<__m128i *>(vf2w), _mm_castps_si128(ctx->vu0_vf[2]));

                uint32_t f12w = std::bit_cast<uint32_t>(ctx->f[12]);

                std::printf("[probe] ey call tgt=0x%X a3w=%08X %08X %08X %08X vf0=%08X %08X %08X %08X vf1=%08X %08X %08X %08X vf2=%08X %08X %08X %08X f12=%08X\n",
                            targetPc,
                            a3w[0], a3w[1], a3w[2], a3w[3],
                            vf0w[0], vf0w[1], vf0w[2], vf0w[3],
                            vf1w[0], vf1w[1], vf1w[2], vf1w[3],
                            vf2w[0], vf2w[1], vf2w[2], vf2w[3],
                            f12w);
                std::fflush(stdout);
            }
        }

        if (isCall)
        {
            alignas(16) uint32_t curVf0[4]{};
            _mm_storeu_si128(reinterpret_cast<__m128i *>(curVf0), _mm_castps_si128(ctx->vu0_vf[0]));
            if (curVf0[0] != 0u || curVf0[1] != 0u || curVf0[2] != 0u || curVf0[3] != 0x3F800000u)
            {
                static std::atomic<uint64_t> s_eyClobberedTotal{0};
                static std::atomic<uint32_t> s_eyClobberedPrints{0};
                uint64_t total = s_eyClobberedTotal.fetch_add(1, std::memory_order_relaxed);
                if ((total % 100ULL) == 0ULL)
                {
                    uint32_t p = s_eyClobberedPrints.fetch_add(1, std::memory_order_relaxed);
                    if (p < 30u)
                    {
                        uint32_t ra = getRegU32(ctx, 31);
                        std::printf("[probe] ey vf0 CLOBBERED words=%08X %08X %08X %08X tgt=0x%X ra=0x%X\n",
                                    curVf0[0], curVf0[1], curVf0[2], curVf0[3], targetPc, ra);
                        std::fflush(stdout);
                    }
                }
            }
        }
    }
    // PERF-IG: the FQ/FM/FZ2/GX/GY debug probes below ran on every guest call (FM took a mutex + std::map lookup per call in the
    // model-draw ranges). They are now opt-in: PS2X_DISPATCH_PROBES=1 restores them.
    static const bool s_dispatchProbes = std::getenv("PS2X_DISPATCH_PROBES") != nullptr;
    if (s_dispatchProbes && rdram && targetPc == 0x003B45E8u)
    {
        // Task FQ: dump EE RAM at the 1st and 2000th model draw, to diff against a PCSX2 savestate (eeMemory.bin)
        static std::atomic<uint32_t> s_fqDraws{0};
        const uint32_t n = s_fqDraws.fetch_add(1, std::memory_order_relaxed);
        if (n == 0u || n == 60u || n == 300u || n == 1200u)
        {
            char path[64];
            std::snprintf(path, sizeof(path), "logs/ram_ours_%u.bin", n);
            if (FILE *f = std::fopen(path, "wb"))
            {
                std::fwrite(rdram, 1, PS2_RAM_SIZE, f);
                std::fclose(f);
                std::printf("[probe] fq ramdump %s draw#%u\n", path, n);
                std::fflush(stdout);
            }
        }
    }
    if (s_dispatchProbes && ctx && ((targetPc >= 0x003B1000u && targetPc < 0x003B2600u) || (targetPc >= 0x00254500u && targetPc < 0x00254900u) || targetPc == 0x003BA680u || targetPc == 0x003B45E8u || targetPc == 0x003BA090u))
    {
        // Task FM: batch builders take a2 = vertex count; PCSX2 shows a2=4 at every call seen so far
        static std::atomic<uint32_t> s_fmCount{0};
        static std::mutex s_fmMutex;
        static std::map<uint32_t, uint32_t> s_fmSeen;
        bool fmPrint = false;
        {
            std::lock_guard<std::mutex> fmLock(s_fmMutex);
            uint32_t &seen = s_fmSeen[targetPc ^ ((getRegU32(ctx, 6) > 4u) ? 0x80000000u : 0u)];
            static std::map<uint32_t, uint32_t> s_fmLib;
            const bool fmLibTgt = (targetPc == 0x003BA680u || targetPc == 0x003B45E8u || targetPc == 0x003BA090u);
            if (fmLibTgt ? (s_fmLib[targetPc]++ < 16u) : (seen++ < 2u))
                fmPrint = true;
        }
        if (fmPrint && s_fmCount.fetch_add(1, std::memory_order_relaxed) < 200u)
        {
            std::printf("[probe] fm call tgt=0x%X ra=0x%X a0=0x%X a1=0x%X a2=0x%X a3=0x%X t0=0x%X t1=0x%X t2=0x%X t3=0x%X s3=0x%X s4=0x%X fp=0x%X sp=0x%X\n",
                        targetPc, getRegU32(ctx, 31), getRegU32(ctx, 4), getRegU32(ctx, 5), getRegU32(ctx, 6), getRegU32(ctx, 7),
                        getRegU32(ctx, 8), getRegU32(ctx, 9), getRegU32(ctx, 10), getRegU32(ctx, 11),
                        getRegU32(ctx, 19), getRegU32(ctx, 20), getRegU32(ctx, 30), getRegU32(ctx, 29));
            std::fflush(stdout);
        }
    }
    if (s_dispatchProbes && ctx && (targetPc == 0x003B3C60u || targetPc == 0x003B45E8u)) // PROBE-FZ2
    {
        // Task FZ2: draw gate at 0x268724 requires free space > 0x3FFFF in the packet ring (obj at *0x64942C)
        static std::atomic<uint32_t> s_gateCalls{0}, s_gateLow{0}, s_drawCalls{0}, s_gateLines{0};
        if (targetPc == 0x003B45E8u)
            s_drawCalls.fetch_add(1, std::memory_order_relaxed);
        else if (([&]{ uint32_t gp = 0; std::memcpy(&gp, rdram + 0x64942Cu, 4); return (gp & 0x01FFFFFFu) == (getRegU32(ctx, 4) & 0x01FFFFFFu); })())
        {
            const uint32_t n = s_gateCalls.fetch_add(1, std::memory_order_relaxed);
            const uint32_t obj = getRegU32(ctx, 4) & 0x01FFFFFFu;
            uint32_t w14 = 0, w18 = 0;
            std::memcpy(&w14, rdram + obj + 0x14, 4);
            std::memcpy(&w18, rdram + obj + 0x18, 4);
            const int32_t freeSp = (int32_t)((w18 & 0x0FFFFFFFu) - (w14 & 0x0FFFFFFFu));
            if (freeSp <= 0x3FFFF)
                s_gateLow.fetch_add(1, std::memory_order_relaxed);
            if ((n % 25u) == 0u && s_gateLines.fetch_add(1, std::memory_order_relaxed) < 80u)
            {
                std::printf("[probe] fz2 gate n=%u low=%u draws=%u obj=0x%X w14=0x%X w18=0x%X free=%d\n",
                            n, s_gateLow.load(), s_drawCalls.load(), obj, w14, w18, freeSp);
                std::fflush(stdout);
            }
        }
    }
    if (s_dispatchProbes && ctx && (targetPc == 0x0034A890u || targetPc == 0x003327B0u || targetPc == 0x00350C18u || targetPc == 0x0034A7FCu)) // PROBE-GX
    {
        static std::atomic<uint32_t> s_gxLines{0};
        if (s_gxLines.fetch_add(1, std::memory_order_relaxed) < 700u)
        {
            auto gxStr = [&](uint32_t addr) -> std::string {
                std::string s;
                const uint32_t p = addr & 0x01FFFFFFu;
                if (addr < 0x00100000u || p + 48u >= PS2_RAM_SIZE)
                    return s;
                for (uint32_t i = 0; i < 40u; ++i)
                {
                    const char c = static_cast<char>(rdram[p + i]);
                    if (c == 0)
                        break;
                    s.push_back((c >= 0x20 && c < 0x7F) ? c : '.');
                }
                return s;
            };
            std::printf("[probe] gx call tgt=0x%X ra=0x%X a0=0x%X a1=0x%X a2=0x%X a3=0x%X t0=0x%X a1s=\"%s\" t0s=\"%s\"\n",
                        targetPc, getRegU32(ctx, 31), getRegU32(ctx, 4), getRegU32(ctx, 5), getRegU32(ctx, 6), getRegU32(ctx, 7),
                        getRegU32(ctx, 8), gxStr(getRegU32(ctx, 5)).c_str(), gxStr(getRegU32(ctx, 8)).c_str());
            std::fflush(stdout);
        }
    }
    if (s_dispatchProbes && ctx) // PROBE-GY: who changes the player-name record at 0x742250 / 0x742280 (log first changes with call context)
    {
        static uint64_t s_gyLast[3] = {0, 0, 0};
        static std::atomic<uint32_t> s_gyLines{0};
        static const uint32_t s_gyAddrs[3] = {0x742250u, 0x742258u, 0x742280u};
        for (int gi = 0; gi < 3; ++gi)
        {
            uint64_t cur = 0;
            std::memcpy(&cur, rdram + s_gyAddrs[gi], 8);
            if (cur != s_gyLast[gi])
            {
                if (s_gyLines.fetch_add(1, std::memory_order_relaxed) < 40u)
                {
                    std::printf("[probe] gy change addr=0x%X old=%016llX new=%016llX tgt=0x%X src=0x%X ra=0x%X pc=0x%X prev=0x%X/0x%X\n",
                                s_gyAddrs[gi], (unsigned long long)s_gyLast[gi], (unsigned long long)cur, targetPc, sourcePc,
                                getRegU32(ctx, 31), ctx->pc, g_lastDistinctFns[0], g_lastDistinctFns[1]);
                    std::fflush(stdout);
                }
                s_gyLast[gi] = cur;
            }
        }
    }
}

extern const bool g_callRecEnabled; // DEV-REC1

namespace // DEV-REC1
{
constexpr size_t kCallRecMaxEntries = 400000u;

struct CallRecSample
{
    uint32_t src = 0u;
    uint32_t ra = 0u;
    uint32_t a0 = 0u;
    uint32_t a1 = 0u;
    uint32_t a2 = 0u;
    uint32_t a3 = 0u;
    uint32_t vt = 0u;
    bool hasVt = false;
};

struct CallRecFnEntry
{
    uint64_t count = 0u;
    uint64_t firstOrder = 0u;
    int kind = 0;
    uint8_t sampleCount = 0u;
    CallRecSample samples[6]{};
};

struct CallRecEdgeEntry
{
    uint64_t count = 0u;
    uint64_t firstOrder = 0u;
};

std::atomic<bool> s_callRecStartPending{false};
std::atomic<bool> s_callRecStopPending{false};
std::mutex s_callRecNameMutex;
std::string s_callRecStopName;

bool s_callRecActive = false;
uint64_t s_callRecTotalCalls = 0u;
bool s_callRecFnCapLogged = false;
bool s_callRecEdgeCapLogged = false;
std::unordered_map<uint32_t, CallRecFnEntry> s_callRecFns;
std::unordered_map<uint64_t, CallRecEdgeEntry> s_callRecEdges;

std::thread s_callRecWriterThread;
struct CallRecWriterGuard
{
    ~CallRecWriterGuard()
    {
        if (s_callRecWriterThread.joinable())
        {
            s_callRecWriterThread.join();
        }
    }
};
CallRecWriterGuard s_callRecWriterGuard;

void ps2xCallRecWriteFiles(std::string name,
                           std::unordered_map<uint32_t, CallRecFnEntry> fns,
                           std::unordered_map<uint64_t, CallRecEdgeEntry> edges)
{
    std::error_code ec;
    std::filesystem::create_directories("logs/callrec", ec);

    std::vector<std::pair<uint32_t, CallRecFnEntry>> fnList;
    fnList.reserve(fns.size());
    for (auto &kv : fns)
    {
        fnList.emplace_back(kv.first, kv.second);
    }
    std::sort(fnList.begin(), fnList.end(),
              [](const auto &a, const auto &b) {
                  return a.second.firstOrder < b.second.firstOrder;
              });

    std::vector<std::pair<uint64_t, CallRecEdgeEntry>> edgeList;
    edgeList.reserve(edges.size());
    for (auto &kv : edges)
    {
        edgeList.emplace_back(kv.first, kv.second);
    }
    std::sort(edgeList.begin(), edgeList.end(),
              [](const auto &a, const auto &b) {
                  return a.second.firstOrder < b.second.firstOrder;
              });

    const std::string fnPath = "logs/callrec/" + name + "_fn.csv";
    if (FILE *f = std::fopen(fnPath.c_str(), "wb"))
    {
        std::fprintf(f,
                     "target,count,first_order,kind"
                     ",src1,ra1,a0_1,a1_1,a2_1,a3_1,vt_1"
                     ",src2,ra2,a0_2,a1_2,a2_2,a3_2,vt_2"
                     ",src3,ra3,a0_3,a1_3,a2_3,a3_3,vt_3"
                     ",src4,ra4,a0_4,a1_4,a2_4,a3_4,vt_4"
                     ",src5,ra5,a0_5,a1_5,a2_5,a3_5,vt_5"
                     ",src6,ra6,a0_6,a1_6,a2_6,a3_6,vt_6\n");
        for (const auto &kv : fnList)
        {
            const uint32_t target = kv.first;
            const CallRecFnEntry &e = kv.second;
            std::fprintf(f, "%08x,%llu,%llu,%d",
                         target,
                         static_cast<unsigned long long>(e.count),
                         static_cast<unsigned long long>(e.firstOrder),
                         e.kind);
            for (uint8_t i = 0u; i < 6u; ++i)
            {
                if (i < e.sampleCount)
                {
                    const CallRecSample &s = e.samples[i];
                    if (s.hasVt)
                    {
                        std::fprintf(f, ",%08x,%08x,%08x,%08x,%08x,%08x,%08x",
                                     s.src, s.ra, s.a0, s.a1, s.a2, s.a3, s.vt);
                    }
                    else
                    {
                        std::fprintf(f, ",%08x,%08x,%08x,%08x,%08x,%08x,",
                                     s.src, s.ra, s.a0, s.a1, s.a2, s.a3);
                    }
                }
                else
                {
                    std::fputs(",,,,,,,", f);
                }
            }
            std::fputc('\n', f);
        }
        std::fclose(f);
        ps2xSafeLog("[rec] written %s\n", fnPath.c_str());
    }
    else
    {
        ps2xSafeLog("[rec] failed to open %s\n", fnPath.c_str());
    }

    const std::string edgePath = "logs/callrec/" + name + "_edge.csv";
    if (FILE *f = std::fopen(edgePath.c_str(), "wb"))
    {
        std::fprintf(f, "source,target,count,first_order\n");
        for (const auto &kv : edgeList)
        {
            const uint32_t src = static_cast<uint32_t>(kv.first >> 32);
            const uint32_t tgt = static_cast<uint32_t>(kv.first & 0xFFFFFFFFu);
            const CallRecEdgeEntry &e = kv.second;
            std::fprintf(f, "%08x,%08x,%llu,%llu\n",
                         src, tgt,
                         static_cast<unsigned long long>(e.count),
                         static_cast<unsigned long long>(e.firstOrder));
        }
        std::fclose(f);
        ps2xSafeLog("[rec] written %s\n", edgePath.c_str());
    }
    else
    {
        ps2xSafeLog("[rec] failed to open %s\n", edgePath.c_str());
    }
}

void ps2xCallRecProcessPending()
{
    if (s_callRecStartPending.exchange(false, std::memory_order_acq_rel))
    {
        s_callRecFns.clear();
        s_callRecFns.reserve(65536u);
        s_callRecEdges.clear();
        s_callRecEdges.reserve(65536u);
        s_callRecTotalCalls = 0u;
        s_callRecFnCapLogged = false;
        s_callRecEdgeCapLogged = false;
        s_callRecActive = true;
        ps2xSafeLog("[rec] started\n");
    }

    if (s_callRecStopPending.exchange(false, std::memory_order_acq_rel))
    {
        std::string name;
        {
            std::lock_guard<std::mutex> lock(s_callRecNameMutex);
            name = s_callRecStopName;
        }
        if (name.empty())
        {
            name = "rec";
        }
        s_callRecActive = false;
        const uint64_t calls = s_callRecTotalCalls;
        const size_t fnCount = s_callRecFns.size();
        const size_t edgeCount = s_callRecEdges.size();
        ps2xSafeLog("[rec] stopped name=%s calls=%llu functions=%zu edges=%zu\n",
                    name.c_str(),
                    static_cast<unsigned long long>(calls),
                    fnCount,
                    edgeCount);

        if (s_callRecWriterThread.joinable())
        {
            s_callRecWriterThread.join();
        }
        auto movedFns = std::move(s_callRecFns);
        auto movedEdges = std::move(s_callRecEdges);
        s_callRecFns.clear();
        s_callRecEdges.clear();
        s_callRecWriterThread = std::thread(ps2xCallRecWriteFiles,
                                            std::move(name),
                                            std::move(movedFns),
                                            std::move(movedEdges));
    }
}

void ps2xCallRecNote(uint32_t targetPc, uint32_t sourcePc, int kind, const R5900Context *ctx, const uint8_t *rdram)
{
    const uint64_t order = ++s_callRecTotalCalls;

    auto makeSample = [&]() -> CallRecSample {
        CallRecSample s{};
        s.src = sourcePc;
        if (ctx)
        {
            s.ra = getRegU32(ctx, 31);
            s.a0 = getRegU32(ctx, 4);
            s.a1 = getRegU32(ctx, 5);
            s.a2 = getRegU32(ctx, 6);
            s.a3 = getRegU32(ctx, 7);
            if (rdram && s.a0 != 0u && (s.a0 & 3u) == 0u)
            {
                const uint32_t phys = s.a0 & 0x1FFFFFFFu;
                if (phys < 0x02000000u)
                {
                    std::memcpy(&s.vt, rdram + phys, sizeof(s.vt));
                    s.hasVt = true;
                }
            }
        }
        return s;
    };

    auto it = s_callRecFns.find(targetPc);
    if (it != s_callRecFns.end())
    {
        CallRecFnEntry &e = it->second;
        if (e.sampleCount < 6u)
        {
            e.samples[e.sampleCount++] = makeSample();
        }
        ++e.count;
    }
    else if (s_callRecFns.size() < kCallRecMaxEntries)
    {
        CallRecFnEntry e{};
        e.count = 1u;
        e.firstOrder = order;
        e.kind = kind;
        e.sampleCount = 1u;
        e.samples[0] = makeSample();
        s_callRecFns.emplace(targetPc, e);
    }
    else if (!s_callRecFnCapLogged)
    {
        s_callRecFnCapLogged = true;
        ps2xSafeLog("[rec] function map cap (%zu) hit\n", kCallRecMaxEntries);
    }

    const uint64_t edgeKey = (static_cast<uint64_t>(sourcePc) << 32) | static_cast<uint64_t>(targetPc);
    auto eit = s_callRecEdges.find(edgeKey);
    if (eit != s_callRecEdges.end())
    {
        ++eit->second.count;
    }
    else if (s_callRecEdges.size() < kCallRecMaxEntries)
    {
        s_callRecEdges.emplace(edgeKey, CallRecEdgeEntry{1u, order});
    }
    else if (!s_callRecEdgeCapLogged)
    {
        s_callRecEdgeCapLogged = true;
        ps2xSafeLog("[rec] edge map cap (%zu) hit\n", kCallRecMaxEntries);
    }
}
} // namespace

void ps2xCallRecRequestStart() // DEV-REC1
{
    s_callRecStartPending.store(true, std::memory_order_release);
}

void ps2xCallRecRequestStop(const std::string &name) // DEV-REC1
{
    {
        std::lock_guard<std::mutex> lock(s_callRecNameMutex);
        s_callRecStopName = name;
    }
    s_callRecStopPending.store(true, std::memory_order_release);
}

__declspec(noinline) static bool dispatchGuestBranchRare(uint8_t *rdram, // PERF-OPT1
                                                       R5900Context *ctx,
                                                       uint32_t targetPc,
                                                       uint32_t sourcePc,
                                                       uint32_t fallthroughPc,
                                                       PS2Runtime::GuestBranchKind kind,
                                                       bool isCall,
                                                       bool &outRet)
{
    if (g_callRecEnabled) [[unlikely]] // DEV-REC1
    {
        ps2xCallRecProcessPending();
        if (s_callRecActive)
        {
            ps2xCallRecNote(targetPc, sourcePc, static_cast<int>(kind), ctx, rdram);
        }
    }
    if (g_profCounts) [[unlikely]] // PROBE-IJ, PERF-EX2
        ++g_pcDispatch[static_cast<int>(kind) % 5];
    if (g_fnReplayActive) [[unlikely]] // PROBE-FR3
    {
        if (g_fnReplayBlocked || (g_fnReplayStopPc != 0u && targetPc == g_fnReplayStopPc))
        {
            outRet = false;
            return true;
        }
        ++g_fnReplaySteps;
        if (g_fnReplayCurrentIter == 1u && g_fr7EntryCount < 8u && isCall) // PROBE-FR7
        {
            bool seen = false;
            for (uint32_t q = 0u; q < g_fr7EntryCount; ++q)
                seen = seen || g_fr7Entries[q] == targetPc;
            if (!seen)
                g_fr7Entries[g_fr7EntryCount++] = targetPc;
        }
        if (g_fnReplaySteps > kFnReplayMaxSteps ||
            ((g_fnReplaySteps & 0x3FFu) == 0u &&
             (std::chrono::steady_clock::now() - g_fnReplayIterStart) > std::chrono::seconds(20)))
        {
            g_fnReplayBlocked = true;
            g_fnReplayBlockedPc = targetPc;
            outRet = false;
            return true;
        }
    }
    if (g_fnReplayActive && ps2xFnReplayTrySkip(ctx, targetPc)) [[unlikely]] // PROBE-FR5
    {
        if (g_fnReplayStopPc != 0u && ctx->pc == g_fnReplayStopPc)
        {
            outRet = false;
            return true;
        }
        outRet = isCall && (ctx->pc == fallthroughPc);
        return true;
    }
    if (g_fnReplayActive && !g_fnReplaySuppressDcall && isCall) [[unlikely]] // PROBE-FR1e // PROBE-FR2
    {
        static uint32_t s_fnReplayDcallCount = 0u;
        static const uint32_t s_fr8DcallMax = []() { const char *e = std::getenv("PS2X_FNREPLAY_DCALLMAX"); return e ? static_cast<uint32_t>(std::strtoul(e, nullptr, 10)) : 400u; }(); // PROBE-FR8
        if (s_fnReplayDcallCount < s_fr8DcallMax) // PROBE-FR8
        {
            ++s_fnReplayDcallCount;
            const uint32_t sp = ctx ? static_cast<uint32_t>(_mm_extract_epi32(ctx->r[29], 0)) : 0u;
            ps2xSafeLog("[fnreplay] dcall target=0x%08x ret=0x%08x sp=0x%08x from=0x%08x\n", // PROBE-FR8
                        targetPc, fallthroughPc, sp, ctx ? ctx->pc : 0u); // PROBE-FR8
        }
    }
    if (dispatchAnyProbeEnabled()) [[unlikely]] // PERF-EX2
        dispatchGuestBranchProbes(rdram, ctx, targetPc, sourcePc, isCall);
    return false;
}

__declspec(noinline) static void dispatchGuestBranch120kReport(uint32_t targetPc, uint32_t sourcePc, bool &done) // PERF-OPT1
{
    static uint32_t s_range120kBranchHitCount = 0;
    s_range120kBranchHitCount++;
    static bool s_reported120kBranch = false;
    if (!s_reported120kBranch)
    {
        s_reported120kBranch = true;
        ps2xSafeLog( "[region-0x120000:branch] First branch into 0x120000..0x13F800 at targetPc=0x%08x from sourcePc=0x%08x (total hits: %u)\n",
                targetPc, sourcePc, s_range120kBranchHitCount);
        fflush(stderr);
    }
    if (ps2_stubs::g_hasReadInto120000.load(std::memory_order_acquire))
    {
        static uint32_t s_branchPostReadCount = 0;
        s_branchPostReadCount++;
        static bool s_reportedBranchPostRead = false;
        if (!s_reportedBranchPostRead)
        {
            s_reportedBranchPostRead = true;
            ps2xSafeLog( "[region-0x120000:post-read-branch] First branch into 0x120000..0x13F800 post-sceCdRead at targetPc=0x%08x from sourcePc=0x%08x (count=%u)\n",
                    targetPc, sourcePc, s_branchPostReadCount);
            fflush(stderr);
        }
        if (s_reported120kBranch && s_reportedBranchPostRead)
            done = true;
    }
}

bool PS2Runtime::dispatchGuestBranch(uint8_t *rdram,
                                     R5900Context *ctx,
                                     uint32_t targetPc,
                                     uint32_t sourcePc,
                                     uint32_t fallthroughPc,
                                     GuestBranchKind kind,
                                     const char *debugName)
{
    EeProfilerScope eeScope;
    ctx->pc = targetPc;
    const bool isCall = (kind == GuestBranchKind::DirectCall || kind == GuestBranchKind::IndirectCall);
    const bool anyRare = g_fnReplayActive || g_profCounts || dispatchAnyProbeEnabled() || g_callRecEnabled; // PERF-OPT1 // DEV-REC1
    if (anyRare) [[unlikely]] // PERF-OPT1
    {
        bool outRet = false;
        if (dispatchGuestBranchRare(rdram, ctx, targetPc, sourcePc, fallthroughPc, kind, isCall, outRet))
            return outRet;
    }
    // vf0 is hardwired {0,0,0,1}; contexts built via R5900Context() start with it zeroed. (Hack Ledger: HW-faithful backstop)
    if (ctx) [[likely]] // PERF-EX2
        ctx->vu0_vf[0] = _mm_set_ps(1.0f, 0.0f, 0.0f, 0.0f);
    static bool s_reported120kDone = false; // PERF-OPT1
    if (!s_reported120kDone && (targetPc - 0x00120000u) < (0x0013F800u - 0x00120000u)) [[unlikely]] // PERF-EX2 // PERF-OPT1
    {
        dispatchGuestBranch120kReport(targetPc, sourcePc, s_reported120kDone); // PERF-OPT1
    }

    // Every inter-function transfer accounts cycles.
    // Never return false here for calls/transfers, as that unwinds host C++ frames and breaks main loop.
    if (m_eeScheduler)
    {
        acctDispatch(m_eeScheduler.get());
    }

    if (!isCall)
    {
        if ((kind == GuestBranchKind::DirectJump || kind == GuestBranchKind::IndirectJump) && hasFunction(targetPc))
        {
            RecompiledFunction targetFn = lookupFunction(targetPc);
            ctx->pc = targetPc;
            targetFn(rdram, ctx, this);
            return false;
        }

        if (!hasFunction(targetPc))
        {
            if (m_memory.isCodeAddress(targetPc) || (targetPc >= 0x00100000u && targetPc < 0x00628248u))
            {
                return executeUnrecompiledCode(rdram, ctx, targetPc, sourcePc, 0u, kind, debugName, this);
            }
            reportMissingFunction(rdram, ctx, targetPc, sourcePc, kind, debugName);
        }

        ctx->pc = targetPc;
        return false;
    }

    // PERF-LL (PS2X_DISPATCH_LEAN=1): single slot lookup for the call path; same side effects and order as the generic code below.
    static const bool s_dispatchLean = []() {
        const char *e = std::getenv("PS2X_DISPATCH_LEAN");
        const bool on = !(e && e[0] == '0'); // PERF-LM: default ON
        if (on) { ::ps2xSafeLog("[dispatchlean] ON\n"); fflush(stderr); }
        return on;
    }();
    if (s_dispatchLean)
    {
        uint32_t leanSlot = 0u;
        RecompiledFunction leanFn = nullptr;
        if (generatedFunctionTableSlot(targetPc, leanSlot))
            leanFn = g_ps2RecompiledFunctionTable[leanSlot];
        if (leanFn != nullptr)
        {
            extern constinit thread_local uint32_t g_currentExecutingFunction; // BIG1
            const uint32_t prevExecutingFn = g_currentExecutingFunction;
            g_currentExecutingFunction = targetPc;

            if (targetPc == 0x0031A1B4u || targetPc == 0x0031A240u ||
                (targetPc >= 0x00408000u && targetPc <= 0x00413000u))
            {
                g_mpegFunctionCalled.store(true, std::memory_order_relaxed);
            }
            if (targetPc != g_lastDistinctFns[0])
            {
                g_lastDistinctFns[4] = g_lastDistinctFns[3];
                g_lastDistinctFns[3] = g_lastDistinctFns[2];
                g_lastDistinctFns[2] = g_lastDistinctFns[1];
                g_lastDistinctFns[1] = g_lastDistinctFns[0];
                g_lastDistinctFns[0] = targetPc;
            }

            pushDispatchPc(targetPc);
            const uint32_t entryPc = ctx->pc;
            leanFn(rdram, ctx, this);
            g_currentExecutingFunction = prevExecutingFn;

            if (targetPc == 0x001037E8u)
            {
                while (!isStopRequested() && ctx->pc != 0u)
                {
                    if (g_fnReplayActive && (g_fnReplayBlocked || (g_fnReplayStopPc != 0u && ctx->pc == g_fnReplayStopPc))) [[unlikely]] // PROBE-FR3
                        return false;
                    const uint32_t currentPc = ctx->pc;
                    uint32_t s = 0u;
                    if (!generatedFunctionTableSlot(currentPc, s) || g_ps2RecompiledFunctionTable[s] == nullptr)
                        break;
                    pushDispatchPc(currentPc);
                    g_ps2RecompiledFunctionTable[s](rdram, ctx, this);
                    if (ctx->pc == currentPc)
                        break;
                }
                return true;
            }

            if (ctx->pc == entryPc)
                ctx->pc = fallthroughPc;

            uint32_t leanChainSteps = 0;
            while (ctx->pc != fallthroughPc && !isStopRequested() && ctx->pc != 0u)
            {
                const uint32_t nextPc = ctx->pc;
                if (g_fnReplayActive && (g_fnReplayBlocked || (g_fnReplayStopPc != 0u && nextPc == g_fnReplayStopPc))) [[unlikely]] // PROBE-FR3
                    return false;
                if (g_fnReplayActive && ps2xFnReplayTrySkip(ctx, nextPc)) [[unlikely]] // PROBE-FR5
                    continue;
                uint32_t s = 0u;
                if (!generatedFunctionTableSlot(nextPc, s) || g_ps2RecompiledFunctionTable[s] == nullptr)
                    break;
                if (++leanChainSteps > 1000)
                    break;
                if (m_eeScheduler)
                    acctDispatch(m_eeScheduler.get());
                pushDispatchPc(nextPc);
                g_ps2RecompiledFunctionTable[s](rdram, ctx, this);
                if (ctx->pc == nextPc)
                    break;
            }

            if (isStopRequested() || ctx->pc == 0u ||
                (g_fnReplayActive && (g_fnReplayBlocked || (g_fnReplayStopPc != 0u && ctx->pc == g_fnReplayStopPc)))) // PROBE-FR3
                return false;
            return ctx->pc == fallthroughPc;
        }
    }

    if (!hasFunction(targetPc))
    {
        if (m_memory.isCodeAddress(targetPc) || (targetPc >= 0x00100000u && targetPc < 0x00628248u))
        {
            return executeUnrecompiledCode(rdram, ctx, targetPc, sourcePc, fallthroughPc, kind, debugName, this);
        }

        ps2xSafeLog( "[abort] dispatchGuestBranch: missing target at targetPc=0x%08x, sourcePc=0x%08x, kind=%s, op=%s, ra=0x%08x, sp=0x%08x\n",
                targetPc, sourcePc, describeGuestBranchKind(kind), (debugName ? debugName : "<unknown>"),
                (uint32_t)_mm_extract_epi32(ctx->r[31], 0),
                (uint32_t)_mm_extract_epi32(ctx->r[29], 0));
        fflush(stderr);
        reportMissingFunction(rdram, ctx, targetPc, sourcePc, kind, debugName);
        ps2xFlushLog(); std::abort(); // PERF-LG
    }

    extern constinit thread_local uint32_t g_currentExecutingFunction; // BIG1
    const uint32_t prevExecutingFn = g_currentExecutingFunction;
    g_currentExecutingFunction = targetPc;

    // Track for movie/MPEG calls:
    if (targetPc == 0x0031A1B4u || targetPc == 0x0031A240u ||
        (targetPc >= 0x00408000u && targetPc <= 0x00413000u))
    {
        g_mpegFunctionCalled.store(true, std::memory_order_relaxed);
    }
    // Track last 5 distinct function entry addresses:
    if (targetPc != g_lastDistinctFns[0])
    {
        g_lastDistinctFns[4] = g_lastDistinctFns[3];
        g_lastDistinctFns[3] = g_lastDistinctFns[2];
        g_lastDistinctFns[2] = g_lastDistinctFns[1];
        g_lastDistinctFns[1] = g_lastDistinctFns[0];
        g_lastDistinctFns[0] = targetPc;
    }

    RecompiledFunction targetFn = lookupFunction(targetPc);
    const uint32_t entryPc = ctx->pc;
    targetFn(rdram, ctx, this);
    g_currentExecutingFunction = prevExecutingFn;

    if (targetPc == 0x001037E8u)
    {
        while (!isStopRequested() && ctx->pc != 0u && hasFunction(ctx->pc))
        {
            if (g_fnReplayActive && (g_fnReplayBlocked || (g_fnReplayStopPc != 0u && ctx->pc == g_fnReplayStopPc))) [[unlikely]] // PROBE-FR3
                return false;
            const uint32_t currentPc = ctx->pc;
            RecompiledFunction fn = lookupFunction(currentPc);
            fn(rdram, ctx, this);
            if (ctx->pc == currentPc)
            {
                break;
            }
        }
        return true;
    }

    if (ctx->pc == entryPc)
    {
        ctx->pc = fallthroughPc;
    }

    // If the target function fell through or tail-jumped to another function,
    // continue dispatching chained functions until it returns to fallthroughPc.
    uint32_t dispatchChainSteps = 0;
    while (ctx->pc != fallthroughPc && !isStopRequested() && ctx->pc != 0u && hasFunction(ctx->pc))
    {
        if (g_fnReplayActive && (g_fnReplayBlocked || (g_fnReplayStopPc != 0u && ctx->pc == g_fnReplayStopPc))) [[unlikely]] // PROBE-FR3
        {
            return false;
        }
        if (g_fnReplayActive && ps2xFnReplayTrySkip(ctx, ctx->pc)) [[unlikely]] // PROBE-FR5
        {
            continue;
        }
        if (++dispatchChainSteps > 1000)
        {
            // Safety bound against runaway dispatch chains
            break;
        }
        if (m_eeScheduler)
        {
            acctDispatch(m_eeScheduler.get());
        }
        const uint32_t nextPc = ctx->pc;
        RecompiledFunction nextFn = lookupFunction(nextPc);
        nextFn(rdram, ctx, this);
        if (ctx->pc == nextPc)
        {
            break;
        }
    }

    if (isStopRequested() || ctx->pc == 0u ||
        (g_fnReplayActive && (g_fnReplayBlocked || (g_fnReplayStopPc != 0u && ctx->pc == g_fnReplayStopPc)))) // PROBE-FR3
    {
        return false;
    }

    return ctx->pc == fallthroughPc;
}

void PS2Runtime::SignalException(R5900Context *ctx, PS2Exception exception)
{
    if (exception == EXCEPTION_INTEGER_OVERFLOW)
    {
        HandleIntegerOverflow(ctx);
        return;
    }

    raiseCop0Exception(ctx, static_cast<uint32_t>(exception),
                       exception == EXCEPTION_TLB_REFILL);
}

#include "vu/vu0_fast.inc"
#include "vu/vu0_func.inc" // PERF-V0G

// PROBE-M4: VU0 microprogram tracer + end-of-run register scan (PS2X_VU0_PROG=1)
static const bool s_vu0Prog = []() { // PERF-OPT1
    const char *e = std::getenv("PS2X_VU0_PROG");
    return e && e[0] == '1';
}();

struct Vu0MicroProbeState // PERF-OPT1
{
    uint32_t vu0NonzeroWords;
    uint32_t raVal;
    uint64_t callIndex;
    alignas(16) uint32_t inVf[8][4];
};

__declspec(noinline) static void vu0MicroProbePre(uint8_t *rdram, const R5900Context *ctx, const uint8_t *vu0Code, uint32_t startPC, Vu0MicroProbeState &st) // PERF-OPT1
{
    st.vu0NonzeroWords = 0;
    st.raVal = 0;
    st.callIndex = 0;
    if (vu0Code)
    {
        const uint32_t vu0TotalWords = PS2_VU0_CODE_SIZE / 4u;
        uint32_t vu0First8[8]{};
        const uint32_t *codeWords = reinterpret_cast<const uint32_t *>(vu0Code);
        for (uint32_t i = 0; i < 8u && i < vu0TotalWords; ++i)
        {
            vu0First8[i] = codeWords[i];
        }
        uint32_t h = 2166136261u;
        for (uint32_t i = 0; i < vu0TotalWords; ++i)
        {
            uint32_t w = codeWords[i];
            if (w != 0u)
            {
                st.vu0NonzeroWords++;
            }
            h ^= (w & 0xFFu); h *= 16777619u;
            h ^= ((w >> 8) & 0xFFu); h *= 16777619u;
            h ^= ((w >> 16) & 0xFFu); h *= 16777619u;
            h ^= ((w >> 24) & 0xFFu); h *= 16777619u;
        }

        std::unique_lock<std::mutex> lock(s_ewMutex);
        if (!s_ewHasVu0CodeHash || h != s_ewLastVu0CodeHash)
        {
            s_ewHasVu0CodeHash = true;
            s_ewLastVu0CodeHash = h;
            if (s_ewVu0CodePrintCount.load(std::memory_order_relaxed) < 10u)
            {
                s_ewVu0CodePrintCount.fetch_add(1, std::memory_order_relaxed);
                std::printf("[probe] ew vu0code hash=%08X first8=%08X %08X %08X %08X %08X %08X %08X %08X nonzero_words=%u of %u\n",
                            h,
                            vu0First8[0], vu0First8[1], vu0First8[2], vu0First8[3],
                            vu0First8[4], vu0First8[5], vu0First8[6], vu0First8[7],
                            st.vu0NonzeroWords, vu0TotalWords);
                std::fflush(stdout);
            }
        }
    }

    if (rdram) s_exGlobalRdram = rdram;
    if (startPC == 0u)
    {
        st.callIndex = s_ewTotalCalls.fetch_add(1, std::memory_order_relaxed) + 1u;
        if (st.callIndex == 1u || st.callIndex == 1000u || st.callIndex == 2000u)
        {
            dumpRegionSnapshot(st.callIndex);
        }
        ps2_scanCameraRegion("vcallms", st.callIndex, st.raVal);
        st.raVal = ctx ? getRegU32(ctx, 31) : 0u;
        if (ctx)
        {
            for (uint32_t i = 0; i < 8u; ++i)
            {
                _mm_storeu_si128(reinterpret_cast<__m128i *>(st.inVf[i]), _mm_castps_si128(ctx->vu0_vf[4u + i]));
            }
        }
        else
        {
            std::memset(st.inVf, 0, sizeof(st.inVf));
        }
    }
}

__declspec(noinline) static void vu0MicroProbePost(const R5900Context *ctx, uint32_t startPC, int seededIdle, const Vu0MicroProbeState &st) // PERF-OPT1
{
    if (startPC == 0u)
    {
        if (seededIdle)
        {
            s_ewIdleCalls.fetch_add(1, std::memory_order_relaxed);
        }

        alignas(16) uint32_t outVf[4][4]{};
        if (ctx)
        {
            for (uint32_t i = 0; i < 4u; ++i)
            {
                _mm_storeu_si128(reinterpret_cast<__m128i *>(outVf[i]), _mm_castps_si128(ctx->vu0_vf[8u + i]));
            }
        }

        bool isBad = false;
        for (uint32_t i = 0; i < 4u; ++i)
        {
            for (uint32_t l = 0; l < 4u; ++l)
            {
                if (isBadExitLane(outVf[i][l]))
                {
                    isBad = true;
                    break;
                }
            }
            if (isBad) break;
        }

        if (isBad)
        {
            s_ewBadCalls.fetch_add(1, std::memory_order_relaxed);
        }

        bool shouldPrint = false;
        if (isBad)
        {
            if (s_ewBadPrintCount.fetch_add(1, std::memory_order_relaxed) < 6u)
            {
                shouldPrint = true;
            }
        }
        else
        {
            if (s_ewSanePrintCount.fetch_add(1, std::memory_order_relaxed) < 6u)
            {
                shouldPrint = true;
            }
        }

        if (shouldPrint)
        {
            char inWordsBuf[32 * 9 + 1];
            char *pIn = inWordsBuf;
            for (uint32_t i = 0; i < 8u; ++i)
            {
                for (uint32_t l = 0; l < 4u; ++l)
                {
                    pIn += std::snprintf(pIn, 10, (i == 0 && l == 0) ? "%08X" : " %08X", st.inVf[i][l]);
                }
            }

            char outWordsBuf[16 * 9 + 1];
            char *pOut = outWordsBuf;
            for (uint32_t i = 0; i < 4u; ++i)
            {
                for (uint32_t l = 0; l < 4u; ++l)
                {
                    pOut += std::snprintf(pOut, 10, (i == 0 && l == 0) ? "%08X" : " %08X", outVf[i][l]);
                }
            }

            const int vu0codeNonzero = (st.vu0NonzeroWords > 0u) ? 1 : 0;

            char ewBuf[512];
            std::snprintf(ewBuf, sizeof(ewBuf),
                          "[probe] ew vcallms#%llu ra=0x%08X in vf4..vf11=%s out vf8..vf11=%s vu0code_nonzero=%d seededIdle=%d",
                          (unsigned long long)st.callIndex,
                          st.raVal,
                          inWordsBuf,
                          outWordsBuf,
                          vu0codeNonzero,
                          seededIdle);
            ps2x_recordVcallmsCall(ewBuf);

            std::printf("%s\n", ewBuf);

            if (ctx)
            {
                alignas(16) uint32_t vf0Words[4]{};
                _mm_storeu_si128(reinterpret_cast<__m128i *>(vf0Words), _mm_castps_si128(ctx->vu0_vf[0]));

                alignas(16) uint32_t extraVf[4][4]{};
                for (uint32_t i = 0; i < 4u; ++i)
                {
                    _mm_storeu_si128(reinterpret_cast<__m128i *>(extraVf[i]), _mm_castps_si128(ctx->vu0_vf[12u + i]));
                }

                char extraWordsBuf[16 * 9 + 1];
                char *pExtra = extraWordsBuf;
                for (uint32_t i = 0; i < 4u; ++i)
                {
                    for (uint32_t l = 0; l < 4u; ++l)
                    {
                        pExtra += std::snprintf(pExtra, 10, (i == 0 && l == 0) ? "%08X" : " %08X", extraVf[i][l]);
                    }
                }

                std::printf("[probe] ew extra vf0=%08X %08X %08X %08X vf12..vf15=%s\n",
                            vf0Words[0], vf0Words[1], vf0Words[2], vf0Words[3],
                            extraWordsBuf);
            }
            std::fflush(stdout);
        }
    }

    auto now = std::chrono::steady_clock::now();
    static std::mutex s_ewCountsMutex;
    std::unique_lock<std::mutex> countsLock(s_ewCountsMutex, std::try_to_lock);
    if (countsLock.owns_lock())
    {
        if (s_ewLastCountsTime == std::chrono::steady_clock::time_point{})
        {
            s_ewLastCountsTime = now;
        }
        else if (std::chrono::duration_cast<std::chrono::seconds>(now - s_ewLastCountsTime).count() >= 5)
        {
            s_ewLastCountsTime = now;
            std::printf("[probe] ew counts calls=%llu bad=%llu idle=%llu\n",
                        (unsigned long long)s_ewTotalCalls.load(std::memory_order_relaxed),
                        (unsigned long long)s_ewBadCalls.load(std::memory_order_relaxed),
                        (unsigned long long)s_ewIdleCalls.load(std::memory_order_relaxed));
            std::fflush(stdout);
        }
    }
}

__declspec(noinline) static void vu0ProgTracePost(const R5900Context *ctx, uint32_t startPC, const char *m4Engine, int32_t m4SizeEst) // PERF-OPT1
{
    struct M4CallEntry
    {
        uint32_t pc = 0;
        uint32_t calls = 0;
        bool used = false;
        bool seenMap = false;
    };
    struct M4BadEntry
    {
        uint32_t pc = 0;
        uint32_t count = 0;
        int regIdx = 0;
        int lane = 0;
        float val = 0.0f;
        float first[4]{};
    };
    static std::mutex s_m4Mutex;
    static M4CallEntry s_m4Calls[256]{};
    static M4BadEntry s_m4Bad[256]{};
    static uint32_t s_m4TotalCalls = 0;
    static uint32_t s_m4TotalBad = 0;
    static uint32_t s_m4BadEvtPrinted = 0;
    static auto s_m4LastPrint = std::chrono::steady_clock::now();
    static const auto s_m4Start = s_m4LastPrint;

    auto fmtRegName = [](int regIdx, char *buf, size_t sz) {
        if (regIdx < 32)
            std::snprintf(buf, sz, "vf%d", regIdx);
        else if (regIdx == 32)
            std::snprintf(buf, sz, "acc");
        else if (regIdx == 33)
            std::snprintf(buf, sz, "I");
        else if (regIdx == 34)
            std::snprintf(buf, sz, "Q");
        else
            std::snprintf(buf, sz, "P");
    };

    std::lock_guard<std::mutex> m4Lock(s_m4Mutex);
    ++s_m4TotalCalls;

    const uint32_t callHash = ((startPC >> 3) * 2654435761u) & 255u;
    for (uint32_t p = 0; p < 256u; ++p)
    {
        M4CallEntry &ce = s_m4Calls[(callHash + p) & 255u];
        if (!ce.used || ce.pc == startPC)
        {
            if (!ce.used)
            {
                ce.used = true;
                ce.pc = startPC;
                ce.calls = 0;
                ce.seenMap = false;
            }
            ++ce.calls;
            if (!ce.seenMap)
            {
                ce.seenMap = true;
                char sizeBuf[24];
                if (m4SizeEst >= 0)
                    std::snprintf(sizeBuf, sizeof(sizeBuf), "%d", m4SizeEst);
                else
                    std::snprintf(sizeBuf, sizeof(sizeBuf), "?");
                std::fprintf(stderr, "[vu0prog-map] pc=0x%04x engine=%s size_estimate=%s\n",
                             startPC, m4Engine, sizeBuf);
            }
            break;
        }
    }

    if (ctx)
    {
        auto isBadLane = [](float v) { return !std::isfinite(v) || std::fabs(v) > 1.0e7f; };
        bool foundBad = false;
        int badReg = 0;
        int badLane = 0;
        float badVal = 0.0f;
        alignas(16) float badVec[4]{};

        for (int r = 0; r < 32 && !foundBad; ++r)
        {
            alignas(16) float v[4];
            _mm_storeu_ps(v, ctx->vu0_vf[r]);
            for (int l = 0; l < 4; ++l)
            {
                if (isBadLane(v[l]))
                {
                    foundBad = true;
                    badReg = r;
                    badLane = l;
                    badVal = v[l];
                    std::memcpy(badVec, v, sizeof(badVec));
                    break;
                }
            }
        }
        if (!foundBad)
        {
            alignas(16) float v[4];
            _mm_storeu_ps(v, ctx->vu0_acc);
            for (int l = 0; l < 4; ++l)
            {
                if (isBadLane(v[l]))
                {
                    foundBad = true;
                    badReg = 32;
                    badLane = l;
                    badVal = v[l];
                    std::memcpy(badVec, v, sizeof(badVec));
                    break;
                }
            }
        }
        if (!foundBad)
        {
            const float scalars[3] = {ctx->vu0_i, ctx->vu0_q, ctx->vu0_p};
            for (int s = 0; s < 3; ++s)
            {
                if (isBadLane(scalars[s]))
                {
                    foundBad = true;
                    badReg = 33 + s;
                    badLane = 0;
                    badVal = scalars[s];
                    badVec[0] = scalars[s];
                    badVec[1] = 0.0f;
                    badVec[2] = 0.0f;
                    badVec[3] = 0.0f;
                    break;
                }
            }
        }

        if (foundBad)
        {
            ++s_m4TotalBad;
            for (uint32_t p = 0; p < 256u; ++p)
            {
                M4BadEntry &be = s_m4Bad[(callHash + p) & 255u];
                if (be.count == 0u)
                {
                    be.pc = startPC;
                    be.count = 1u;
                    be.regIdx = badReg;
                    be.lane = badLane;
                    be.val = badVal;
                    std::memcpy(be.first, badVec, sizeof(be.first));
                    break;
                }
                if (be.pc == startPC)
                {
                    ++be.count;
                    break;
                }
            }

            if (s_m4BadEvtPrinted < 100u)
            {
                ++s_m4BadEvtPrinted;
                char regBuf[16];
                fmtRegName(badReg, regBuf, sizeof(regBuf));
                const uint64_t vbl = static_cast<uint64_t>(
                    std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - s_m4Start).count());
                std::fprintf(stderr, "[vu0prog-bad-evt] startPc=0x%04x reg=%s (%g,%g,%g,%g) vbl=%llu\n",
                             startPC, regBuf, badVec[0], badVec[1], badVec[2], badVec[3],
                             static_cast<unsigned long long>(vbl));
            }
        }
    }

    const auto now = std::chrono::steady_clock::now();
    if (std::chrono::duration_cast<std::chrono::seconds>(now - s_m4LastPrint).count() >= 5)
    {
        s_m4LastPrint = now;

        M4CallEntry topCalls[256];
        uint32_t nCalls = 0;
        for (const auto &ce : s_m4Calls)
        {
            if (ce.used && ce.calls > 0u)
                topCalls[nCalls++] = ce;
        }
        std::sort(topCalls, topCalls + nCalls,
                  [](const M4CallEntry &a, const M4CallEntry &b) { return a.calls > b.calls; });

        std::fprintf(stderr, "[vu0prog] n=%u top:", s_m4TotalCalls);
        const uint32_t showCalls = nCalls < 8u ? nCalls : 8u;
        for (uint32_t i = 0; i < showCalls; ++i)
        {
            std::fprintf(stderr, "%s pc=0x%04x calls=%u",
                         (i == 0u) ? "" : " ;", topCalls[i].pc, topCalls[i].calls);
        }
        std::fprintf(stderr, "\n");

        M4BadEntry topBad[256];
        uint32_t nBad = 0;
        for (const auto &be : s_m4Bad)
        {
            if (be.count > 0u)
                topBad[nBad++] = be;
        }
        std::sort(topBad, topBad + nBad,
                  [](const M4BadEntry &a, const M4BadEntry &b) { return a.count > b.count; });

        std::fprintf(stderr, "[vu0prog-bad] total=%u", s_m4TotalBad);
        if (nBad > 0u)
        {
            std::fprintf(stderr, " top:");
            const uint32_t showBad = nBad < 8u ? nBad : 8u;
            for (uint32_t i = 0; i < showBad; ++i)
            {
                char regBuf[16];
                fmtRegName(topBad[i].regIdx, regBuf, sizeof(regBuf));
                std::fprintf(stderr, "%s pc=0x%04x n=%u reg=%s lane=%d val=%g (vf=%g,%g,%g,%g)",
                             (i == 0u) ? "" : " ;",
                             topBad[i].pc, topBad[i].count, regBuf, topBad[i].lane, topBad[i].val,
                             topBad[i].first[0], topBad[i].first[1], topBad[i].first[2], topBad[i].first[3]);
            }
        }
        std::fprintf(stderr, "\n");
        std::fflush(stderr);

        s_m4TotalCalls = 0;
        for (auto &ce : s_m4Calls)
            ce.calls = 0;
        s_m4TotalBad = 0;
        for (auto &be : s_m4Bad)
            be = M4BadEntry{};
    }
}

void PS2Runtime::executeVU0Microprogram(uint8_t *rdram, R5900Context *ctx, uint32_t address)
{
    uint8_t *const vu0Code = m_memory.getVU0Code();
    uint8_t *const vu0Data = m_memory.getVU0Data();
    const uint32_t startPC = address & ~0x7u;

    const char *m4Engine = "interp";
    int32_t m4SizeEst = -1;

    const bool probeOn = isVu3dProbeEnabled();
    Vu0MicroProbeState probeState; // PERF-OPT1: uninitialized unless probeOn
    if (probeOn) [[unlikely]] // PERF-OPT1
    {
        vu0MicroProbePre(rdram, ctx, vu0Code, startPC, probeState);
    }
    else if (rdram) // PERF-OPT1
    {
        s_exGlobalRdram = rdram;
    }

    int seededIdle = 0;
    if (!vu0Code || !vu0Data || startPC + 8u > PS2_VU0_CODE_SIZE)
    {
        seedVu0IdleSuccess(ctx);
        seededIdle = 1;
    }
    else
    {
        const bool fastAllow = ctx && !probeOn && !vu0fast::isAnyVerifyOrProfEnabled();
        const bool funcCheckOn = fastAllow && vu0func::isFuncCheckEnabled(); // PERF-V0G
        const bool funcOn = fastAllow && vu0func::isFuncEnabled();           // PERF-V0G
        const vu0func::FuncHandler funcHandler =                             // PERF-V0G
            (funcOn || funcCheckOn)
                ? vu0func::lookupHandler(vu0Code, m_memory.getVU0CodeGeneration(), startPC)
                : nullptr;
        const bool checkOn = fastAllow && vu0fast::isCheckEnabled();
        const bool fastOn = fastAllow && vu0fast::isFastEnabled();
        const vu0fast::FastProg *fastProg =
            (!funcOn && (fastOn || checkOn || (funcCheckOn && funcHandler)))
                ? vu0fast::lookupOrClassify(vu0Code, m_memory.getVU0CodeGeneration(), startPC)
                : nullptr;

        if (funcCheckOn && funcHandler) // PERF-V0G
        {
            if (s_vu0Prog) m4Engine = "func"; // PROBE-M4
            R5900Context funcCtx = *ctx;
            funcHandler(&funcCtx);

            if (fastProg)
            {
                vu0fast::executeFast(*fastProg, ctx);
            }
            else
            {
                m_vu0.reset();
                copyVu0ContextToState(ctx, m_vu0.state());
                m_vu0.execute(vu0Code, PS2_VU0_CODE_SIZE,
                              vu0Data, PS2_VU0_DATA_SIZE,
                              m_gs, &m_memory,
                              startPC, 0u, ctx->vu0_itop, 4096);
                copyVu0StateToContext(m_vu0.state(), ctx);
            }

            vu0func::compareAndRecord(startPC, funcCtx, *ctx);
            vu0func::maybePrintCheckStats();
        }
        else if (funcOn && funcHandler) // PERF-V0G
        {
            if (s_vu0Prog) m4Engine = "func"; // PROBE-M4
            extern bool ps2xV0ProfOn();
            extern void ps2xV0ProfRecordFunc(uint32_t, uint64_t);
            const bool v0pFunc = ps2xV0ProfOn();
            const uint64_t v0pFuncT0 = v0pFunc ? __rdtsc() : 0u;
            funcHandler(ctx);
            if (v0pFunc) ps2xV0ProfRecordFunc(startPC, __rdtsc() - v0pFuncT0);
        }
        else if (checkOn && fastProg)
        {
            if (s_vu0Prog) // PROBE-M4
            {
                m4Engine = "fast";
                m4SizeEst = static_cast<int32_t>(fastProg->numResolvedPairs ? fastProg->numResolvedPairs : fastProg->numOps);
            }
            R5900Context fastCtx = *ctx;
            vu0fast::executeFast(*fastProg, &fastCtx);

            m_vu0.reset();
            copyVu0ContextToState(ctx, m_vu0.state());
            m_vu0.execute(vu0Code, PS2_VU0_CODE_SIZE,
                          vu0Data, PS2_VU0_DATA_SIZE,
                          m_gs, &m_memory,
                          startPC, 0u, ctx->vu0_itop, 4096);
            copyVu0StateToContext(m_vu0.state(), ctx);

            vu0fast::compareAndRecord(startPC, fastCtx, *ctx);
            vu0fast::maybePrintCheckStats(false);
        }
        else if (fastOn && fastProg)
        {
            if (s_vu0Prog) // PROBE-M4
            {
                m4Engine = "fast";
                m4SizeEst = static_cast<int32_t>(fastProg->numResolvedPairs ? fastProg->numResolvedPairs : fastProg->numOps);
            }
            extern bool ps2xV0ProfOn();                                      // PROBE-V0P
            extern void ps2xV0ProfRecordFast(uint32_t, uint64_t);            // PROBE-V0P
            const bool v0pFast = ps2xV0ProfOn();                             // PROBE-V0P
            const uint64_t v0pFastT0 = v0pFast ? __rdtsc() : 0u;             // PROBE-V0P
            vu0fast::executeFast(*fastProg, ctx);
            if (v0pFast) ps2xV0ProfRecordFast(startPC, __rdtsc() - v0pFastT0); // PROBE-V0P
        }
        else
        {
            m_vu0.reset();
            copyVu0ContextToState(ctx, m_vu0.state());
            m_vu0.execute(vu0Code, PS2_VU0_CODE_SIZE,
                          vu0Data, PS2_VU0_DATA_SIZE,
                          m_gs, &m_memory,
                          startPC, 0u, ctx->vu0_itop, 4096);
            copyVu0StateToContext(m_vu0.state(), ctx);
            if (checkOn)
            {
                vu0fast::maybePrintCheckStats(true);
            }
        }
    }

    if (probeOn) [[unlikely]] // PERF-OPT1
    {
        vu0MicroProbePost(ctx, startPC, seededIdle, probeState);
    }

    if (s_vu0Prog) [[unlikely]] // PERF-OPT1
    {
        vu0ProgTracePost(ctx, startPC, m4Engine, m4SizeEst);
    }
}

void PS2Runtime::vu0StartMicroProgram(uint8_t *rdram, R5900Context *ctx, uint32_t address)
{
    // VCALLMS and VCALLMSR both route here.
    executeVU0Microprogram(rdram, ctx, address);
}

void PS2Runtime::handleSyscall(uint8_t *rdram, R5900Context *ctx)
{
    handleSyscall(rdram, ctx, 0);
}

void PS2Runtime::handleSyscall(uint8_t *rdram, R5900Context *ctx, uint32_t encodedSyscallId)
{
    if (ctx->in_delay_slot)
    {
        throw std::runtime_error("Attempted to execute a syscall inside a branch delay slot! "
                                 "This breaks the atomic basic block model and is structurally unsupported by the emulator.");
    }


    const uint32_t syscallId = (encodedSyscallId != 0u)
                                   ? encodedSyscallId
                                   : getRegU32(ctx, 3); // $v1 / $3 is the EE kernel syscall number

    static int s_traceSync = -1;
    if (s_traceSync == -1)
    {
        const char *env = std::getenv("PS2X_TRACE_SYNC");
        s_traceSync = (env && std::strcmp(env, "1") == 0) ? 1 : 0;
    }
    if (s_traceSync == 1)
    {
        if (syscallId == 0x20u)
        {
            uint32_t param = getRegU32(ctx, 4);
            uint32_t entry = *reinterpret_cast<const uint32_t *>(rdram + ((param + 4) & 0x01FFFFFFu));
            uint32_t stack = *reinterpret_cast<const uint32_t *>(rdram + ((param + 8) & 0x01FFFFFFu));
            uint32_t stackSize = *reinterpret_cast<const uint32_t *>(rdram + ((param + 12) & 0x01FFFFFFu));
            uint32_t prio = *reinterpret_cast<const uint32_t *>(rdram + ((param + 20) & 0x01FFFFFFu));
            ps2xSafeLog("[sync:CreateThread] param=0x%08x entry=0x%08x stack=0x%08x size=0x%x prio=%u ra=0x%08x\n",
                        param, entry, stack, stackSize, prio, getRegU32(ctx, 31));
            fflush(stderr);
        }
        else if (syscallId == 0x32u)
        {
            static uint32_t s_sleepCount = 0;
            if (s_sleepCount++ < 30 || (s_sleepCount % 500) == 0)
            {
                ps2xSafeLog("[sync:SleepThread #%u] pc=0x%08x ra=0x%08x sp=0x%08x\n",
                            s_sleepCount, ctx->pc, getRegU32(ctx, 31), getRegU32(ctx, 29));
                fflush(stderr);
            }
        }
        else if (syscallId == 0x33u)
        {
            ps2xSafeLog("[sync:WakeupThread] targetTid=%d ra=0x%08x\n",
                        (int32_t)getRegU32(ctx, 4), getRegU32(ctx, 31));
            fflush(stderr);
        }
        else if (syscallId == (uint32_t)-52 || syscallId == 0xFFFFFFCCu)
        {
            ps2xSafeLog("[sync:iWakeupThread] targetTid=%d ra=0x%08x\n",
                        (int32_t)getRegU32(ctx, 4), getRegU32(ctx, 31));
            fflush(stderr);
        }
    }

    if (ps2_syscalls::dispatchNumericSyscall(syscallId, rdram, ctx, this))
    {
        return;
    }

    // God help you
    ps2_syscalls::TODO(rdram, ctx, this, encodedSyscallId);
}

void PS2Runtime::handleBreak(uint8_t *rdram, R5900Context *ctx)
{
    raiseCop0Exception(ctx, EXCEPTION_BREAKPOINT);
}

extern std::vector<uint32_t> consumeCompletedIntcCauses();

void PS2Runtime::drainCompletedDmacHandlers(uint8_t *rdram)
{
    // PROBE-FR4: allow DMAC/INTC completion draining during fnreplay (scheduler switches/timers stay gated in eeCheckpointDue/acctDispatch)
    for (uint32_t cause : m_memory.consumeCompletedDmacCauses())
    {
        ps2_syscalls::dispatchDmacHandlersForCause(rdram, this, cause);
    }
    for (uint32_t cause : consumeCompletedIntcCauses())
    {
        m_eeScheduler->dispatchIrq(false, cause);
    }
}

void PS2Runtime::handleTrap(uint8_t *rdram, R5900Context *ctx)
{
    raiseCop0Exception(ctx, EXCEPTION_TRAP);
}

void PS2Runtime::handleTLBR(uint8_t *rdram, R5900Context *ctx)
{
    uint32_t vpn = 0;
    uint32_t pfn = 0;
    uint32_t mask = 0;
    bool valid = false;

    const uint32_t index = ctx->cop0_index & 0x3Fu;
    if (!m_memory.tlbRead(index, vpn, pfn, mask, valid))
    {
        raiseCop0Exception(ctx, EXCEPTION_RESERVED_INSTRUCTION);
        return;
    }

    // Preserve low ASID bits in EntryHi.
    ctx->cop0_entryhi = (ctx->cop0_entryhi & 0x00000FFFu) | (vpn & 0xFFFFF000u);
    ctx->cop0_entrylo0 = (ctx->cop0_entrylo0 & ~0x03FFFFC2u) |
                         ((pfn & 0x000FFFFFu) << 6) |
                         (valid ? 0x2u : 0u);
    ctx->cop0_pagemask = mask & 0x01FFE000u;
}

void PS2Runtime::handleTLBWI(uint8_t *rdram, R5900Context *ctx)
{
    const uint32_t index = ctx->cop0_index & 0x3Fu;
    const uint32_t vpn = ctx->cop0_entryhi & 0xFFFFF000u;
    const uint32_t pfn = (ctx->cop0_entrylo0 >> 6) & 0x000FFFFFu;
    const uint32_t mask = ctx->cop0_pagemask & 0x01FFE000u;
    const bool valid = (ctx->cop0_entrylo0 & 0x2u) != 0u;

    if (!m_memory.tlbWrite(index, vpn, pfn, mask, valid))
    {
        raiseCop0Exception(ctx, EXCEPTION_RESERVED_INSTRUCTION);
    }
}

void PS2Runtime::handleTLBWR(uint8_t *rdram, R5900Context *ctx)
{
    const uint32_t entryCount = static_cast<uint32_t>(m_memory.tlbEntryCount());
    if (entryCount == 0)
    {
        raiseCop0Exception(ctx, EXCEPTION_RESERVED_INSTRUCTION);
        return;
    }

    const uint32_t wired = std::min(ctx->cop0_wired, entryCount - 1);
    uint32_t random = ctx->cop0_random % entryCount;
    if (random < wired)
    {
        random = wired;
    }

    const uint32_t vpn = ctx->cop0_entryhi & 0xFFFFF000u;
    const uint32_t pfn = (ctx->cop0_entrylo0 >> 6) & 0x000FFFFFu;
    const uint32_t mask = ctx->cop0_pagemask & 0x01FFE000u;
    const bool valid = (ctx->cop0_entrylo0 & 0x2u) != 0u;

    if (!m_memory.tlbWrite(random, vpn, pfn, mask, valid))
    {
        raiseCop0Exception(ctx, EXCEPTION_RESERVED_INSTRUCTION);
        return;
    }

    // Keep COP0 bookkeeping in sync with the selected slot.
    ctx->cop0_index = (ctx->cop0_index & ~0x3Fu) | (random & 0x3Fu);
    ctx->cop0_random = (random <= wired) ? (entryCount - 1) : (random - 1);
}

void PS2Runtime::handleTLBP(uint8_t *rdram, R5900Context *ctx)
{
    const int32_t index = m_memory.tlbProbe(ctx->cop0_entryhi & 0xFFFFF000u);
    if (index >= 0)
    {
        ctx->cop0_index = (ctx->cop0_index & ~0x8000003Fu) |
                          (static_cast<uint32_t>(index) & 0x3Fu);
    }
    else
    {
        // MIPS sets probe failure bit (P) in Index[31].
        ctx->cop0_index |= 0x80000000u;
    }
}

void PS2Runtime::clearLLBit(R5900Context *ctx)
{
    // LL/SC reservation is tracked separately from COP0 Status.
    ctx->llbit = 0;
    ctx->lladdr = 0;
}

uint32_t PS2Runtime::alignGuestHeapValue(uint32_t value, uint32_t alignment)
{
    if (alignment == 0)
    {
        return value;
    }

    const uint32_t mask = alignment - 1u;
    if (value > (std::numeric_limits<uint32_t>::max() - mask))
    {
        return std::numeric_limits<uint32_t>::max();
    }
    return (value + mask) & ~mask;
}

bool PS2Runtime::isGuestHeapAlignmentValid(uint32_t alignment)
{
    return alignment != 0u && (alignment & (alignment - 1u)) == 0u;
}

uint32_t PS2Runtime::normalizeGuestHeapAlignment(uint32_t alignment)
{
    if (!isGuestHeapAlignmentValid(alignment))
    {
        return kGuestHeapDefaultAlignment;
    }
    return std::max(alignment, kGuestHeapDefaultAlignment);
}

uint32_t PS2Runtime::clampGuestHeapBase(uint32_t guestBase) const
{
    uint32_t normalized = guestBase;
    if (normalized >= PS2_RAM_SIZE)
    {
        normalized &= PS2_RAM_MASK;
    }
    const uint32_t hardLimit = std::min(kGuestHeapHardLimit, PS2_RAM_SIZE);
    return std::min(normalized, hardLimit);
}

uint32_t PS2Runtime::clampGuestHeapLimit(uint32_t guestLimit) const
{
    const uint32_t hardLimit = std::min(kGuestHeapHardLimit, PS2_RAM_SIZE);
    if (guestLimit == 0u || guestLimit > hardLimit)
    {
        return hardLimit;
    }
    return guestLimit;
}

void PS2Runtime::resetGuestHeapLocked(uint32_t guestBase, uint32_t guestLimit)
{
    uint32_t base = alignGuestHeapValue(clampGuestHeapBase(guestBase), kGuestHeapDefaultAlignment);
    uint32_t limit = clampGuestHeapLimit(guestLimit);
    if (base == 0u)
    {
        const uint32_t fallbackBase = (m_guestHeapSuggestedBase != 0u) ? m_guestHeapSuggestedBase : kGuestHeapDefaultBase;
        base = alignGuestHeapValue(clampGuestHeapBase(fallbackBase), kGuestHeapDefaultAlignment);
    }

    if (limit <= base)
    {
        base = alignGuestHeapValue(clampGuestHeapBase(m_guestHeapSuggestedBase), kGuestHeapDefaultAlignment);
        limit = clampGuestHeapLimit(0u);
    }

    if (limit <= base)
    {
        base = 0u;
        limit = 0u;
    }

    m_guestHeapBlocks.clear();
    if (limit > base)
    {
        m_guestHeapBlocks.push_back({base, limit - base, true});
    }

    m_guestHeapBase = base;
    m_guestHeapEnd = base;
    m_guestHeapLimit = limit;
    m_guestHeapConfigured = true;
}

void PS2Runtime::ensureGuestHeapInitializedLocked()
{
    if (m_guestHeapConfigured)
    {
        return;
    }

    const uint32_t suggested = (m_guestHeapSuggestedBase == 0u) ? kGuestHeapDefaultBase : m_guestHeapSuggestedBase;
    resetGuestHeapLocked(suggested, clampGuestHeapLimit(0u));
}

int32_t PS2Runtime::findGuestHeapBlockIndexLocked(uint32_t guestAddr) const
{
    const uint32_t normalizedAddr = guestAddr & PS2_RAM_MASK;
    for (size_t i = 0; i < m_guestHeapBlocks.size(); ++i)
    {
        const GuestHeapBlock &block = m_guestHeapBlocks[i];
        if (!block.free && block.addr == normalizedAddr)
        {
            return static_cast<int32_t>(i);
        }
    }
    return -1;
}

uint32_t PS2Runtime::allocateGuestBlockLocked(uint32_t size, uint32_t alignment)
{
    if (size == 0u)
    {
        return 0u;
    }

    const uint32_t normalizedAlignment = normalizeGuestHeapAlignment(alignment);
    if (size > (std::numeric_limits<uint32_t>::max() - (kGuestHeapDefaultAlignment - 1u)))
    {
        return 0u;
    }

    const uint32_t allocSize = alignGuestHeapValue(size, kGuestHeapDefaultAlignment);
    if (allocSize == 0u)
    {
        return 0u;
    }

    for (size_t i = 0; i < m_guestHeapBlocks.size(); ++i)
    {
        const GuestHeapBlock block = m_guestHeapBlocks[i];
        if (!block.free)
        {
            continue;
        }

        const uint64_t blockStart = block.addr;
        const uint64_t blockEnd = blockStart + static_cast<uint64_t>(block.size);
        const uint32_t alignedAddr = alignGuestHeapValue(block.addr, normalizedAlignment);
        if (alignedAddr < block.addr)
        {
            continue;
        }

        const uint64_t alignedStart = alignedAddr;
        if (alignedStart > blockEnd)
        {
            continue;
        }

        const uint64_t allocEnd = alignedStart + static_cast<uint64_t>(allocSize);
        if (allocEnd > blockEnd)
        {
            continue;
        }

        const uint32_t prefixSize = static_cast<uint32_t>(alignedStart - blockStart);
        const uint32_t suffixSize = static_cast<uint32_t>(blockEnd - allocEnd);

        std::vector<GuestHeapBlock> replacement;
        replacement.reserve(3);
        if (prefixSize > 0u)
        {
            replacement.push_back({block.addr, prefixSize, true});
        }
        replacement.push_back({alignedAddr, allocSize, false});
        if (suffixSize > 0u)
        {
            replacement.push_back({static_cast<uint32_t>(allocEnd), suffixSize, true});
        }

        m_guestHeapBlocks.erase(m_guestHeapBlocks.begin() + static_cast<std::ptrdiff_t>(i));
        m_guestHeapBlocks.insert(m_guestHeapBlocks.begin() + static_cast<std::ptrdiff_t>(i),
                                 replacement.begin(),
                                 replacement.end());

        m_guestHeapEnd = std::max(m_guestHeapEnd, static_cast<uint32_t>(allocEnd));
        return alignedAddr;
    }

    return 0u;
}

void PS2Runtime::coalesceGuestHeapLocked()
{
    if (m_guestHeapBlocks.empty())
    {
        return;
    }

    size_t i = 1;
    while (i < m_guestHeapBlocks.size())
    {
        GuestHeapBlock &prev = m_guestHeapBlocks[i - 1];
        GuestHeapBlock &curr = m_guestHeapBlocks[i];
        const uint64_t prevEnd = static_cast<uint64_t>(prev.addr) + static_cast<uint64_t>(prev.size);
        if (prev.free && curr.free && prevEnd == curr.addr)
        {
            prev.size += curr.size;
            m_guestHeapBlocks.erase(m_guestHeapBlocks.begin() + static_cast<std::ptrdiff_t>(i));
            continue;
        }
        ++i;
    }
}

void PS2Runtime::freeGuestBlockLocked(uint32_t guestAddr)
{
    const int32_t index = findGuestHeapBlockIndexLocked(guestAddr);
    if (index < 0)
    {
        return;
    }

    m_guestHeapBlocks[static_cast<size_t>(index)].free = true;
    coalesceGuestHeapLocked();
}

void PS2Runtime::configureGuestHeap(uint32_t guestBase, uint32_t guestLimit)
{
    std::lock_guard<std::mutex> lock(m_guestHeapMutex);
    uint32_t normalizedBase = alignGuestHeapValue(clampGuestHeapBase(guestBase), kGuestHeapDefaultAlignment);
    if (normalizedBase == 0u)
    {
        normalizedBase = (m_guestHeapSuggestedBase != 0u) ? m_guestHeapSuggestedBase : kGuestHeapDefaultBase;
    }
    m_guestHeapSuggestedBase = normalizedBase;
    resetGuestHeapLocked(normalizedBase, guestLimit);
}

uint32_t PS2Runtime::guestMalloc(uint32_t size, uint32_t alignment)
{
    std::lock_guard<std::mutex> lock(m_guestHeapMutex);
    ensureGuestHeapInitializedLocked();
    return allocateGuestBlockLocked(size, alignment);
}

uint32_t PS2Runtime::guestCalloc(uint32_t count, uint32_t size, uint32_t alignment)
{
    if (count == 0u || size == 0u)
    {
        return 0u;
    }
    if (count > (std::numeric_limits<uint32_t>::max() / size))
    {
        return 0u;
    }

    const uint32_t totalSize = count * size;
    const uint32_t guestAddr = guestMalloc(totalSize, alignment);
    if (guestAddr != 0u)
    {
        uint8_t *rdram = m_memory.getRDRAM();
        if (rdram)
        {
            uint32_t physAddr = guestAddr & PS2_RAM_MASK;
            if (physAddr + totalSize <= PS2_RAM_SIZE)
                std::memset(rdram + physAddr, 0, totalSize);
        }
    }

    return guestAddr;
}

uint32_t PS2Runtime::guestRealloc(uint32_t guestAddr, uint32_t newSize, uint32_t alignment)
{
    if (guestAddr == 0u)
    {
        return guestMalloc(newSize, alignment);
    }
    if (newSize == 0u)
    {
        guestFree(guestAddr);
        return 0u;
    }

    if (newSize > (std::numeric_limits<uint32_t>::max() - (kGuestHeapDefaultAlignment - 1u)))
    {
        return 0u;
    }

    const uint32_t normalizedAlignment = normalizeGuestHeapAlignment(alignment);
    const uint32_t requestedSize = alignGuestHeapValue(newSize, kGuestHeapDefaultAlignment);

    std::lock_guard<std::mutex> lock(m_guestHeapMutex);
    ensureGuestHeapInitializedLocked();

    const int32_t index = findGuestHeapBlockIndexLocked(guestAddr);
    if (index < 0)
    {
        return 0u;
    }

    const size_t blockIndex = static_cast<size_t>(index);
    const uint32_t oldAddr = m_guestHeapBlocks[blockIndex].addr;
    const uint32_t oldSize = m_guestHeapBlocks[blockIndex].size;

    if (requestedSize <= oldSize)
    {
        if (requestedSize < oldSize)
        {
            const uint32_t tailAddr = oldAddr + requestedSize;
            const uint32_t tailSize = oldSize - requestedSize;
            m_guestHeapBlocks[blockIndex].size = requestedSize;
            m_guestHeapBlocks.insert(m_guestHeapBlocks.begin() + static_cast<std::ptrdiff_t>(blockIndex + 1u),
                                     GuestHeapBlock{tailAddr, tailSize, true});
            coalesceGuestHeapLocked();
        }
        return oldAddr;
    }

    if (blockIndex + 1u < m_guestHeapBlocks.size())
    {
        GuestHeapBlock &next = m_guestHeapBlocks[blockIndex + 1u];
        const uint64_t blockEnd = static_cast<uint64_t>(m_guestHeapBlocks[blockIndex].addr) +
                                  static_cast<uint64_t>(m_guestHeapBlocks[blockIndex].size);
        if (next.free && blockEnd == next.addr)
        {
            const uint64_t combined = static_cast<uint64_t>(m_guestHeapBlocks[blockIndex].size) +
                                      static_cast<uint64_t>(next.size);
            if (combined >= requestedSize)
            {
                const uint32_t extraNeeded = requestedSize - m_guestHeapBlocks[blockIndex].size;
                m_guestHeapBlocks[blockIndex].size = requestedSize;
                if (next.size == extraNeeded)
                {
                    m_guestHeapBlocks.erase(m_guestHeapBlocks.begin() + static_cast<std::ptrdiff_t>(blockIndex + 1u));
                }
                else
                {
                    next.addr += extraNeeded;
                    next.size -= extraNeeded;
                }
                m_guestHeapEnd = std::max(m_guestHeapEnd, oldAddr + requestedSize);
                return oldAddr;
            }
        }
    }

    const uint32_t newAddr = allocateGuestBlockLocked(newSize, normalizedAlignment);
    if (newAddr == 0u)
    {
        return 0u;
    }

    uint8_t *rdram = m_memory.getRDRAM();
    if (rdram)
    {
        const uint32_t copyBytes = std::min(oldSize, newSize);
        uint32_t dstPhys = newAddr & PS2_RAM_MASK;
        uint32_t srcPhys = oldAddr & PS2_RAM_MASK;
        if (dstPhys + copyBytes <= PS2_RAM_SIZE && srcPhys + copyBytes <= PS2_RAM_SIZE)
            std::memmove(rdram + dstPhys, rdram + srcPhys, copyBytes);
    }

    freeGuestBlockLocked(oldAddr);
    return newAddr;
}

void PS2Runtime::guestFree(uint32_t guestAddr)
{
    if (guestAddr == 0u)
    {
        return;
    }

    std::lock_guard<std::mutex> lock(m_guestHeapMutex);
    ensureGuestHeapInitializedLocked();
    freeGuestBlockLocked(guestAddr);
}

uint32_t PS2Runtime::guestHeapBase() const
{
    std::lock_guard<std::mutex> lock(m_guestHeapMutex);
    return m_guestHeapConfigured ? m_guestHeapBase : m_guestHeapSuggestedBase;
}

uint32_t PS2Runtime::guestHeapEnd() const
{
    std::lock_guard<std::mutex> lock(m_guestHeapMutex);
    return m_guestHeapConfigured ? m_guestHeapEnd : m_guestHeapSuggestedBase;
}

uint32_t PS2Runtime::guestHeapLimit() const
{
    std::lock_guard<std::mutex> lock(m_guestHeapMutex);
    return m_guestHeapConfigured ? m_guestHeapLimit : m_guestHeapSuggestedBase;
}

uint32_t PS2Runtime::reserveAsyncCallbackStack(uint32_t size, uint32_t alignment)
{
    if (size == 0u)
    {
        return 0u;
    }

    const uint32_t normalizedAlignment = normalizeGuestHeapAlignment(alignment);
    const uint32_t allocSize = alignGuestHeapValue(size, kGuestHeapDefaultAlignment);
    if (allocSize == 0u)
    {
        return 0u;
    }

    std::lock_guard<std::mutex> lock(m_asyncCallbackStackMutex);
    uint32_t top = m_asyncCallbackStackTop;
    constexpr uint32_t kMainThreadStackBottom = 0x01FA0000u;
    if (top > kMainThreadStackBottom)
    {
        top = kMainThreadStackBottom;
    }
    top &= ~(kGuestHeapDefaultAlignment - 1u);

    if (top <= allocSize)
    {
        return 0u;
    }

    uint32_t base = top - allocSize;
    base &= ~(normalizedAlignment - 1u);
    if (base < m_asyncCallbackStackFloor || base >= top)
    {
        return 0u;
    }

    m_asyncCallbackStackTop = base;
    const uint32_t stackPointer = top - 0x10u;
    const uint32_t poolRemaining = (base >= m_asyncCallbackStackFloor) ? (base - m_asyncCallbackStackFloor) : 0u;
    ps2xSafeLog( "[reserveAsyncCallbackStack] Reserved async stack [0x%08x..0x%08x], sp=0x%08x (floor=0x%08x, poolRemaining=%u bytes)\n",
                 base, top, stackPointer, m_asyncCallbackStackFloor, poolRemaining);
    std::fflush(stderr);
    return stackPointer;
}

// PERF-IK: the scratchpad is plain memory without load/store side effects. Aligned SPR accesses are served here directly
// instead of PS2Memory's GS/IO dispatch + try/catch and, for stores, the DMAC/INTC drain (two mutexes + vector swaps).
template <typename T>
static inline bool sprFastAddr(uint32_t vaddr)
{
    return (vaddr & 0xFFFFC000u) == PS2_SCRATCHPAD_BASE && (vaddr & (sizeof(T) - 1u)) == 0u;
}

uint8_t PS2Runtime::Load8(uint8_t *rdram, R5900Context *ctx, uint32_t vaddr)
{
    if (g_profCounts) ++g_pcSlowLd[pcRegion(vaddr)]; // PROBE-IJ
    if (sprFastAddr<uint8_t>(vaddr)) // PERF-OPT4
    { // PERF-OPT4
        uint8_t v; // PERF-OPT4
        std::memcpy(&v, m_memory.getScratchpad() + (vaddr & 0x3FFFu), sizeof(v)); // PERF-OPT4
        return v; // PERF-OPT4
    } // PERF-OPT4
    acctFlushForIo(vaddr); // PERF-LM // PERF-OPT4
    try
    {
        return m_memory.read8(vaddr);
    }
    catch (const std::exception &)
    {
        SignalException(ctx, EXCEPTION_ADDRESS_ERROR_LOAD);
        return 0;
    }
}

uint16_t PS2Runtime::Load16(uint8_t *rdram, R5900Context *ctx, uint32_t vaddr)
{
    if (g_profCounts) ++g_pcSlowLd[pcRegion(vaddr)]; // PROBE-IJ
    if (sprFastAddr<uint16_t>(vaddr)) // PERF-OPT4
    { // PERF-OPT4
        uint16_t v; // PERF-OPT4
        std::memcpy(&v, m_memory.getScratchpad() + (vaddr & 0x3FFFu), sizeof(v)); // PERF-OPT4
        return v; // PERF-OPT4
    } // PERF-OPT4
    acctFlushForIo(vaddr); // PERF-LM // PERF-OPT4
    try
    {
        return m_memory.read16(vaddr);
    }
    catch (const std::exception &)
    {
        SignalException(ctx, EXCEPTION_ADDRESS_ERROR_LOAD);
        return 0;
    }
}

uint32_t PS2Runtime::Load32(uint8_t *rdram, R5900Context *ctx, uint32_t vaddr)
{
    (void)rdram;
    if (sprFastAddr<uint32_t>(vaddr)) // PERF-OPT4
    { // PERF-OPT4
        uint32_t v; // PERF-OPT4
        std::memcpy(&v, m_memory.getScratchpad() + (vaddr & 0x3FFFu), sizeof(v)); // PERF-OPT4
        return v; // PERF-OPT4
    } // PERF-OPT4
    acctFlushForIo(vaddr); // PERF-LM // PERF-OPT4
    struct Slow // PERF-OPT1
    {
        __declspec(noinline) static uint32_t run(PS2Runtime *self, R5900Context *ctx, uint32_t vaddr)
        {
            if (g_profCounts) [[unlikely]] ++g_pcSlowLd[pcRegion(vaddr)]; // PROBE-IJ
            if (g_fnReplayActive) [[unlikely]] { uint32_t tv; if (fnReplayTimerRead(vaddr, tv)) return tv; } // PROBE-FR7
            try
            {
                return self->m_memory.read32(vaddr);
            }
            catch (const std::exception &)
            {
                self->SignalException(ctx, EXCEPTION_ADDRESS_ERROR_LOAD);
                return 0;
            }
        }
    };
    return Slow::run(this, ctx, vaddr); // PERF-OPT1
}

uint64_t PS2Runtime::Load64(uint8_t *rdram, R5900Context *ctx, uint32_t vaddr)
{
    (void)rdram;
    if (sprFastAddr<uint64_t>(vaddr)) // PERF-OPT4
    { // PERF-OPT4
        uint64_t v; // PERF-OPT4
        std::memcpy(&v, m_memory.getScratchpad() + (vaddr & 0x3FFFu), sizeof(v)); // PERF-OPT4
        return v; // PERF-OPT4
    } // PERF-OPT4
    acctFlushForIo(vaddr); // PERF-LM // PERF-OPT4
    struct Slow // PERF-OPT1
    {
        __declspec(noinline) static uint64_t run(PS2Runtime *self, R5900Context *ctx, uint32_t vaddr)
        {
            if (g_profCounts) [[unlikely]] ++g_pcSlowLd[pcRegion(vaddr)]; // PROBE-IJ
            try
            {
                return self->m_memory.read64(vaddr);
            }
            catch (const std::exception &)
            {
                self->SignalException(ctx, EXCEPTION_ADDRESS_ERROR_LOAD);
                return 0;
            }
        }
    };
    return Slow::run(this, ctx, vaddr); // PERF-OPT1
}

__m128i PS2Runtime::Load128(uint8_t *rdram, R5900Context *ctx, uint32_t vaddr)
{
    struct Slow // PERF-OPT1
    {
        __declspec(noinline) static void logUnaligned(uint32_t vaddr, const R5900Context *ctx)
        {
            static std::atomic<int> s_n{0};
            if (s_n.load(std::memory_order_relaxed) < 5 && s_n.fetch_add(1, std::memory_order_relaxed) < 5) // PERF-EX3
                std::fprintf(stderr, "[probe] lq unaligned vaddr=0x%08X pc=0x%X ra=0x%llX\n", vaddr, ctx->pc, (unsigned long long)_mm_cvtsi128_si64(ctx->r[31]));
        }

        __declspec(noinline) static __m128i run(PS2Runtime *self, uint8_t *rdram, R5900Context *ctx, uint32_t vaddr)
        {
            if (g_profCounts) [[unlikely]] ++g_pcSlowLd[pcRegion(vaddr)]; // PROBE-IJ // PERF-EX3
            {
                static std::atomic<int> s_q{0}; // PROBE-JB: first slow-path 128-bit loads (non-fast addresses only)
                if (s_q.load(std::memory_order_relaxed) < 12 && s_q.fetch_add(1, std::memory_order_relaxed) < 12) [[unlikely]] // PERF-EX3
                    std::fprintf(stderr, "[probe] Load128 slow vaddr=0x%08X ctx=%p pc=0x%X this=%p\n", vaddr, (void *)ctx, ctx->pc, (void *)self);
            }
            try
            {
                return self->m_memory.read128(vaddr);
            }
            catch (const std::exception &ex)
            {
                std::fprintf(stderr, "[probe] Load128 throw vaddr=0x%08X ctx=%p rdram=%p pc=0x%X what=%s\n", vaddr, (void *)ctx, (void *)rdram, ctx->pc, ex.what()); // PROBE-IZ
                self->SignalException(ctx, EXCEPTION_ADDRESS_ERROR_LOAD);
                return _mm_setzero_si128();
            }
        }
    };

    if (vaddr & 15u) [[unlikely]] // PROBE-IZ: R5900 lq ignores the low 4 address bits // PERF-EX3 // PERF-OPT4
    {
        Slow::logUnaligned(vaddr, ctx); // PERF-OPT1
        vaddr &= ~15u;
    }
    if (sprFastAddr<__m128i>(vaddr)) // PERF-OPT4
    { // PERF-OPT4
        __m128i v; // PERF-OPT4
        std::memcpy(&v, m_memory.getScratchpad() + (vaddr & 0x3FFFu), sizeof(v)); // PERF-OPT4
        return v; // PERF-OPT4
    } // PERF-OPT4
    acctFlushForIo(vaddr); // PERF-LM // PERF-OPT4
    return Slow::run(this, rdram, ctx, vaddr); // PERF-OPT1
}

// PERF-JC: void-returning entry for clang-cl compiled guest code (MSVC/clang disagree on how a member function returns __m128i).
extern "C" void ps2x_Load128Out(PS2Runtime *rt, uint8_t *rdram, R5900Context *ctx, uint32_t vaddr, __m128i *out)
{
    *out = rt->Load128(rdram, ctx, vaddr);
}

// PROBE-M3: VU0 result watchdog (PS2X_VU0_WATCH=1) // PERF-OPT4
static const bool g_vu0Watch = []() { // PERF-OPT4
    const char *e = std::getenv("PS2X_VU0_WATCH"); // PERF-OPT4
    return e && e[0] == '1'; // PERF-OPT4
}(); // PERF-OPT4

static __declspec(noinline) void vu0FlagsWatchCold(R5900Context *ctx, __m128 res, int laneMask) // PERF-OPT4
{ // PERF-OPT4
    alignas(16) float v[4]; // PERF-OPT4
    _mm_store_ps(v, res); // PERF-OPT4
    bool bad = false; // PERF-OPT4
    float maxAbs = 0.0f; // PERF-OPT4
    for (int i = 0; i < 4; ++i) // PERF-OPT4
    { // PERF-OPT4
        if ((laneMask & (1 << i)) == 0) // PERF-OPT4
            continue; // PERF-OPT4
        const float af = std::fabs(v[i]); // PERF-OPT4
        if (!std::isfinite(v[i]) || af > 1.0e7f) // PERF-OPT4
        { // PERF-OPT4
            bad = true; // PERF-OPT4
            if (!(af <= maxAbs)) // PERF-OPT4
                maxAbs = af; // PERF-OPT4
        } // PERF-OPT4
    } // PERF-OPT4

    static std::atomic<uint32_t> s_watchTicks{0}; // PERF-OPT4
    const bool checkTimer = bad || ((s_watchTicks.fetch_add(1, std::memory_order_relaxed) & 0x3FFFu) == 0u); // PERF-OPT4
    if (checkTimer) // PERF-OPT4
    { // PERF-OPT4
        struct Vu0BadEntry // PERF-OPT4
        { // PERF-OPT4
            uint32_t pc; // PERF-OPT4
            uint32_t count; // PERF-OPT4
            float first[4]; // PERF-OPT4
            float maxAbs; // PERF-OPT4
        }; // PERF-OPT4
        static std::mutex s_watchMutex; // PERF-OPT4
        static Vu0BadEntry s_table[256]{}; // PERF-OPT4
        static uint32_t s_totalBad = 0; // PERF-OPT4
        static uint32_t s_printedEvents = 0; // PERF-OPT4
        static uint32_t s_seenPcs[512]{}; // PERF-OPT4
        static bool s_seenUsed[512]{}; // PERF-OPT4
        static uint32_t s_newPrinted = 0; // PERF-OPT4
        static auto s_lastSumTime = std::chrono::steady_clock::now(); // PERF-OPT4
        static const auto s_watchStart = s_lastSumTime; // PERF-OPT4

        std::lock_guard<std::mutex> lock(s_watchMutex); // PERF-OPT4
        if (bad) // PERF-OPT4
        { // PERF-OPT4
            const uint32_t pc = ctx->pc; // PERF-OPT4
            ++s_totalBad; // PERF-OPT4

            const uint32_t startIdx = ((pc >> 2) * 2654435761u) & 255u; // PERF-OPT4
            for (uint32_t probe = 0; probe < 256u; ++probe) // PERF-OPT4
            { // PERF-OPT4
                Vu0BadEntry &e = s_table[(startIdx + probe) & 255u]; // PERF-OPT4
                if (e.count == 0) // PERF-OPT4
                { // PERF-OPT4
                    e.pc = pc; // PERF-OPT4
                    e.count = 1; // PERF-OPT4
                    e.first[0] = v[0]; // PERF-OPT4
                    e.first[1] = v[1]; // PERF-OPT4
                    e.first[2] = v[2]; // PERF-OPT4
                    e.first[3] = v[3]; // PERF-OPT4
                    e.maxAbs = maxAbs; // PERF-OPT4
                    break; // PERF-OPT4
                } // PERF-OPT4
                if (e.pc == pc) // PERF-OPT4
                { // PERF-OPT4
                    ++e.count; // PERF-OPT4
                    if (!(maxAbs <= e.maxAbs)) // PERF-OPT4
                        e.maxAbs = maxAbs; // PERF-OPT4
                    break; // PERF-OPT4
                } // PERF-OPT4
            } // PERF-OPT4

            const uint64_t vbl = static_cast<uint64_t>( // PERF-OPT4
                std::chrono::duration_cast<std::chrono::milliseconds>( // PERF-OPT4
                    std::chrono::steady_clock::now() - s_watchStart).count()); // PERF-OPT4
            if (s_printedEvents < 100u) // PERF-OPT4
            { // PERF-OPT4
                ++s_printedEvents; // PERF-OPT4
                std::fprintf(stderr, "[vu0bad] pc=0x%08x res=(%g,%g,%g,%g) mask=%d vbl=%llu\n", // PERF-OPT4
                             pc, v[0], v[1], v[2], v[3], laneMask, static_cast<unsigned long long>(vbl)); // PERF-OPT4
            } // PERF-OPT4

            if (s_newPrinted < 200u) // PERF-OPT4
            { // PERF-OPT4
                const uint32_t seenStart = ((pc >> 2) * 2654435761u) & 511u; // PERF-OPT4
                bool isNew = false; // PERF-OPT4
                for (uint32_t probe = 0; probe < 512u; ++probe) // PERF-OPT4
                { // PERF-OPT4
                    const uint32_t slot = (seenStart + probe) & 511u; // PERF-OPT4
                    if (!s_seenUsed[slot]) // PERF-OPT4
                    { // PERF-OPT4
                        s_seenUsed[slot] = true; // PERF-OPT4
                        s_seenPcs[slot] = pc; // PERF-OPT4
                        isNew = true; // PERF-OPT4
                        break; // PERF-OPT4
                    } // PERF-OPT4
                    if (s_seenPcs[slot] == pc) // PERF-OPT4
                        break; // PERF-OPT4
                } // PERF-OPT4
                if (isNew) // PERF-OPT4
                { // PERF-OPT4
                    ++s_newPrinted; // PERF-OPT4
                    std::fprintf(stderr, "[vu0bad-new] pc=0x%08x res=(%g,%g,%g,%g) mask=%d vbl=%llu\n", // PERF-OPT4
                                 pc, v[0], v[1], v[2], v[3], laneMask, static_cast<unsigned long long>(vbl)); // PERF-OPT4
                } // PERF-OPT4
            } // PERF-OPT4
        } // PERF-OPT4

        const auto nowTp = std::chrono::steady_clock::now(); // PERF-OPT4
        if (nowTp - s_lastSumTime >= std::chrono::seconds(5)) // PERF-OPT4
        { // PERF-OPT4
            s_lastSumTime = nowTp; // PERF-OPT4
            if (s_totalBad > 0) // PERF-OPT4
            { // PERF-OPT4
                Vu0BadEntry entries[256]; // PERF-OPT4
                uint32_t nEntries = 0; // PERF-OPT4
                for (const Vu0BadEntry &e : s_table) // PERF-OPT4
                { // PERF-OPT4
                    if (e.count > 0) // PERF-OPT4
                        entries[nEntries++] = e; // PERF-OPT4
                } // PERF-OPT4
                std::sort(entries, entries + nEntries, [](const Vu0BadEntry &a, const Vu0BadEntry &b) { // PERF-OPT4
                    return a.count > b.count; // PERF-OPT4
                }); // PERF-OPT4
                const uint32_t topN = std::min(nEntries, 8u); // PERF-OPT4
                std::fprintf(stderr, "[vu0bad-sum] top pcs:"); // PERF-OPT4
                for (uint32_t i = 0; i < topN; ++i) // PERF-OPT4
                { // PERF-OPT4
                    const Vu0BadEntry &e = entries[i]; // PERF-OPT4
                    std::fprintf(stderr, "%s pc=0x%08x n=%u first=(%g,%g,%g,%g) max=%g", // PERF-OPT4
                                 (i == 0 ? "" : " ;"), e.pc, e.count, // PERF-OPT4
                                 e.first[0], e.first[1], e.first[2], e.first[3], e.maxAbs); // PERF-OPT4
                } // PERF-OPT4
                std::fprintf(stderr, "\n"); // PERF-OPT4
            } // PERF-OPT4
            std::fprintf(stderr, "[vu0bad-sum] total=%u\n", s_totalBad); // PERF-OPT4
            std::memset(s_table, 0, sizeof(s_table)); // PERF-OPT4
            s_totalBad = 0; // PERF-OPT4
        } // PERF-OPT4
    } // PERF-OPT4
} // PERF-OPT4

// C311: VU0 macro-mode FMAC ops must update MAC/Status (generated code calls this after each flag-producing op, mask = written lanes x=1 y=2 z=4 w=8)
extern "C" void ps2x_vu0_flags(R5900Context *ctx, __m128 res, int laneMask)
{
    const int sg = _mm_movemask_ps(res) & laneMask;
    const int zr = _mm_movemask_ps(_mm_cmpeq_ps(res, _mm_setzero_ps())) & laneMask;
    static constexpr uint8_t kRv[16] = {0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15}; // PERF-OPT4
    ctx->vu0_mac_flags = (static_cast<uint32_t>(kRv[sg]) << 4) | static_cast<uint32_t>(kRv[zr]); // PERF-OPT4
    const uint32_t now = (zr ? 1u : 0u) | (sg ? 2u : 0u); // Z, S (U/O not modelled)
    ctx->vu0_status = static_cast<uint16_t>((ctx->vu0_status & ~0xFu) | now | (now << 6) | (ctx->vu0_status & 0xFC0u));

    if (g_vu0Watch) [[unlikely]] // PERF-OPT4
        vu0FlagsWatchCold(ctx, res, laneMask); // PERF-OPT4
}

// C317: VU0 macro-mode Q operations with hardware semantics (PCSX2 _vuDIV/_vuSQRT/_vuRSQRT):
// x/0 -> +-FLT_MAX (sign = sign(fs) ^ sign(ft)), sqrt(negative) uses |x|. PS2X_VU0_HWQ=0 restores the old behaviour (0 / clamped).
static bool ps2xVu0HwQ()
{
    static const bool s_on = []() { const char *e = std::getenv("PS2X_VU0_HWQ"); return !(e && e[0] == '0'); }();
    return s_on;
}
static float ps2xVu0Max(uint32_t signBits)
{
    const uint32_t b = (signBits & 0x80000000u) | 0x7F7FFFFFu;
    float f;
    std::memcpy(&f, &b, sizeof(f));
    return f;
}
// PROBE-AN1: Q-operation events (div by 0, sqrt of negative, Q Inf/NaN/huge).
static void ps2xAn1Q(int op, float fs, float ft, float q)
{
    uint32_t a, b, r;
    std::memcpy(&a, &fs, 4);
    std::memcpy(&b, &ft, 4);
    std::memcpy(&r, &q, 4);
    if (op != 1 && (b & 0x7F800000u) == 0u) // div / rsqrt by zero (or denormal)
        ps2xAn1Ev(AN1_Q_DIV0, a, b, r);
    if (op != 0 && (b & 0x80000000u) && (b & 0x7F800000u) != 0u) // sqrt/rsqrt of negative
        ps2xAn1Ev(AN1_Q_SQRTNEG, a, b, r);
    if (!std::isfinite(q) || std::fabs(q) > 1.0e9f)
        ps2xAn1Ev(AN1_Q_BAD, a, b, r);
    if ((a & 0x7F800000u) == 0x7F800000u || (b & 0x7F800000u) == 0x7F800000u)
        ps2xAn1Ev(AN1_V_IN_NANHUGE, a, b, r);
}
static float ps2xVu0DivImpl(float fs, float ft);
static float ps2xVu0SqrtImpl(float ft);
static float ps2xVu0RsqrtImpl(float fs, float ft);
extern "C" float ps2x_vu0_div(float fs, float ft) // PROBE-AN1 wrapper
{
    const float q = ps2xVu0DivImpl(fs, ft);
    if (g_an1) [[unlikely]] ps2xAn1Q(0, fs, ft, q);
    return q;
}
extern "C" float ps2x_vu0_sqrt(float ft) // PROBE-AN1 wrapper
{
    const float q = ps2xVu0SqrtImpl(ft);
    if (g_an1) [[unlikely]] ps2xAn1Q(1, 0.0f, ft, q);
    return q;
}
extern "C" float ps2x_vu0_rsqrt(float fs, float ft) // PROBE-AN1 wrapper
{
    const float q = ps2xVu0RsqrtImpl(fs, ft);
    if (g_an1) [[unlikely]] ps2xAn1Q(2, fs, ft, q);
    return q;
}
static bool ps2xVu0Exp255(float f) // FIX-VUQ1
{ // FIX-VUQ1
    uint32_t b; // FIX-VUQ1
    std::memcpy(&b, &f, sizeof(b)); // FIX-VUQ1
    return (b & 0x7F800000u) == 0x7F800000u; // FIX-VUQ1
} // FIX-VUQ1
static bool ps2xVu0QWide() // FIX-VUQ1
{ // FIX-VUQ1
    static const bool s_on = []() { const char *e = std::getenv("PS2X_VU0_QWIDE"); return !(e && e[0] == '0'); }(); // FIX-VUQ1
    return s_on; // FIX-VUQ1
} // FIX-VUQ1
static float ps2xVu0DivImpl(float fs, float ft)
{
    if (!ps2xVu0HwQ())
        return (ft != 0.0f) ? (fs / ft) : 0.0f;
    uint32_t sb, tb;
    std::memcpy(&sb, &fs, sizeof(sb));
    std::memcpy(&tb, &ft, sizeof(tb));
    // FIX-VUQ1: must stay before the zero test: under /fp:fast a NaN pattern compares equal to 0.0f.
    if (ps2xVu0QWide() && (ps2xVu0Exp255(fs) || ps2xVu0Exp255(ft))) // FIX-VUQ1
    { // FIX-VUQ1
        const double d = ps2_to_double(ft); // FIX-VUQ1
        if (d == 0.0) // FIX-VUQ1
            return ps2xVu0Max(sb ^ tb); // FIX-VUQ1
        return ps2_from_double(ps2_to_double(fs) / d); // FIX-VUQ1
    } // FIX-VUQ1
    if (ft == 0.0f)
        return ps2xVu0Max(sb ^ tb);
    const float q = fs / ft;
    return std::isfinite(q) ? q : ps2xVu0Max(sb ^ tb);
}
static float ps2xVu0SqrtImpl(float ft)
{
    if (!ps2xVu0HwQ())
        return std::sqrt(std::max(0.0f, ft));
    if (ps2xVu0QWide() && ps2xVu0Exp255(ft)) // FIX-VUQ1
        return ps2_from_double(std::sqrt(std::fabs(ps2_to_double(ft)))); // FIX-VUQ1
    return std::sqrt(std::fabs(ft));
}
static float ps2xVu0RsqrtImpl(float fs, float ft)
{
    if (!ps2xVu0HwQ())
        return (ft > 0.0f) ? (fs / std::sqrt(ft)) : 0.0f;
    uint32_t sb, tb;
    std::memcpy(&sb, &fs, sizeof(sb));
    std::memcpy(&tb, &ft, sizeof(tb));
    // FIX-VUQ1: must stay before the zero test: under /fp:fast a NaN pattern compares equal to 0.0f.
    if (ps2xVu0QWide() && (ps2xVu0Exp255(fs) || ps2xVu0Exp255(ft))) // FIX-VUQ1
    { // FIX-VUQ1
        const double d = ps2_to_double(ft); // FIX-VUQ1
        if (d == 0.0) // FIX-VUQ1
            return ps2xVu0Max(sb ^ tb); // FIX-VUQ1
        return ps2_from_double(ps2_to_double(fs) / std::sqrt(std::fabs(d))); // FIX-VUQ1
    } // FIX-VUQ1
    if (ft == 0.0f)
        return ps2xVu0Max(sb ^ tb);
    const float q = fs / std::sqrt(std::fabs(ft));
    return std::isfinite(q) ? q : ps2xVu0Max(sb);
}

// C320: VU R register = 23-bit LFSR kept as a float in [1,2) (0x3F800000 | 23 bits), stored in lane 0 of ctx->vu0_r.
// The old vrinit/vrnext/vrxor/vrget were invented (vrnext never wrote its vf dest), so every game random was garbage.
static inline uint32_t ps2xVu0RBits(const R5900Context *ctx)
{
    return static_cast<uint32_t>(_mm_cvtsi128_si32(_mm_castps_si128(ctx->vu0_r)));
}
static inline void ps2xVu0RSet(R5900Context *ctx, uint32_t bits)
{
    ctx->vu0_r = _mm_castsi128_ps(_mm_cvtsi32_si128(static_cast<int>((bits & 0x7FFFFFu) | 0x3F800000u)));
}
extern "C" void ps2x_vu0_rinit(R5900Context *ctx, float fs)
{
    uint32_t b;
    std::memcpy(&b, &fs, sizeof(b));
    ps2xVu0RSet(ctx, b);
}
extern "C" void ps2x_vu0_rxor(R5900Context *ctx, float fs)
{
    uint32_t b;
    std::memcpy(&b, &fs, sizeof(b));
    ps2xVu0RSet(ctx, ps2xVu0RBits(ctx) ^ b);
}
extern "C" float ps2x_vu0_rget(R5900Context *ctx)
{
    const uint32_t b = ps2xVu0RBits(ctx);
    float f;
    std::memcpy(&f, &b, sizeof(f));
    return f;
}
extern "C" float ps2x_vu0_rnext(R5900Context *ctx)
{
    const uint32_t r = ps2xVu0RBits(ctx);
    ps2xVu0RSet(ctx, (r << 1) ^ (((r >> 4) ^ (r >> 22)) & 1u));
    return ps2x_vu0_rget(ctx);
}

void PS2Runtime::Store8(uint8_t *rdram, R5900Context *ctx, uint32_t vaddr, uint8_t value)
{
    if (g_profCounts) ++g_pcSlowSt[pcRegion(vaddr)]; // PROBE-IJ
    if (sprFastAddr<uint8_t>(vaddr)) // PERF-OPT4
    { // PERF-OPT4
        std::memcpy(m_memory.getScratchpad() + (vaddr & 0x3FFFu), &value, sizeof(value)); // PERF-OPT4
        return; // PERF-OPT4
    } // PERF-OPT4
    acctFlushForIo(vaddr); // PERF-LM // PERF-OPT4
    ps2TraceGuestWrite(rdram, vaddr, 1u, value, 0u, "WRITE8", ctx);
    try
    {
        m_memory.write8(vaddr, value);
    }
    catch (const std::exception &)
    {
        SignalException(ctx, EXCEPTION_ADDRESS_ERROR_STORE);
    }
}

void PS2Runtime::Store16(uint8_t *rdram, R5900Context *ctx, uint32_t vaddr, uint16_t value)
{
    if (g_profCounts) ++g_pcSlowSt[pcRegion(vaddr)]; // PROBE-IJ
    if (sprFastAddr<uint16_t>(vaddr)) // PERF-OPT4
    { // PERF-OPT4
        std::memcpy(m_memory.getScratchpad() + (vaddr & 0x3FFFu), &value, sizeof(value)); // PERF-OPT4
        return; // PERF-OPT4
    } // PERF-OPT4
    acctFlushForIo(vaddr); // PERF-LM // PERF-OPT4
    ps2TraceGuestWrite(rdram, vaddr, 2u, value, 0u, "WRITE16", ctx);
    try
    {
        m_memory.write16(vaddr, value);
    }
    catch (const std::exception &)
    {
        SignalException(ctx, EXCEPTION_ADDRESS_ERROR_STORE);
    }
}

void PS2Runtime::Store32(uint8_t *rdram, R5900Context *ctx, uint32_t vaddr, uint32_t value)
{
    if (sprFastAddr<uint32_t>(vaddr)) // PERF-OPT4
    { // PERF-OPT4
        std::memcpy(m_memory.getScratchpad() + (vaddr & 0x3FFFu), &value, sizeof(value)); // PERF-OPT4
        return; // PERF-OPT4
    } // PERF-OPT4
    acctFlushForIo(vaddr); // PERF-LM // PERF-OPT4
    struct Slow // PERF-OPT1
    {
        __declspec(noinline) static void run(PS2Runtime *self, uint8_t *rdram, R5900Context *ctx, uint32_t vaddr, uint32_t value)
        {
            if (g_fnReplayActive) [[unlikely]] { const uint32_t pa = vaddr & 0x1FFFFFFFu; if (pa == 0x10001000u || pa == 0x10001010u || pa == 0x10001020u) return; } // PROBE-FR7
            if (g_profCounts) [[unlikely]] ++g_pcSlowSt[pcRegion(vaddr)]; // PROBE-IJ
            ps2TraceGuestWrite(rdram, vaddr, 4u, value, 0u, "WRITE32", ctx);
            try
            {
                self->m_memory.write32(vaddr, value);
                self->drainCompletedDmacHandlers(rdram);
            }
            catch (const std::exception &)
            {
                { static int s_bad = 0; if (s_bad < 6) { ++s_bad; ps2xSafeLog("[store32-fail] vaddr=0x%08x value=0x%08x pc=0x%08x ra=0x%08x sp=0x%08x a0=0x%08x s0=0x%08x\n", vaddr, value, ctx->pc, getRegU32(ctx, 31), getRegU32(ctx, 29), getRegU32(ctx, 4), getRegU32(ctx, 16)); } } // PROBE-KY
                self->SignalException(ctx, EXCEPTION_ADDRESS_ERROR_STORE);
            }
        }
    };
    Slow::run(this, rdram, ctx, vaddr, value); // PERF-OPT1
}

void PS2Runtime::Store64(uint8_t *rdram, R5900Context *ctx, uint32_t vaddr, uint64_t value)
{
    if (sprFastAddr<uint64_t>(vaddr)) // PERF-OPT4
    { // PERF-OPT4
        std::memcpy(m_memory.getScratchpad() + (vaddr & 0x3FFFu), &value, sizeof(value)); // PERF-OPT4
        return; // PERF-OPT4
    } // PERF-OPT4
    acctFlushForIo(vaddr); // PERF-LM // PERF-OPT4
    struct Slow // PERF-OPT1
    {
        __declspec(noinline) static void run(PS2Runtime *self, uint8_t *rdram, R5900Context *ctx, uint32_t vaddr, uint64_t value)
        {
            if (g_profCounts) [[unlikely]] ++g_pcSlowSt[pcRegion(vaddr)]; // PROBE-IJ
            ps2TraceGuestWrite(rdram, vaddr, 8u, value, 0u, "WRITE64", ctx);
            try
            {
                self->m_memory.write64(vaddr, value);
            }
            catch (const std::exception &)
            {
                self->SignalException(ctx, EXCEPTION_ADDRESS_ERROR_STORE);
            }
        }
    };
    Slow::run(this, rdram, ctx, vaddr, value); // PERF-OPT1
}

void PS2Runtime::Store128(uint8_t *rdram, R5900Context *ctx, uint32_t vaddr, __m128i value)
{
    vaddr &= ~15u; // PROBE-IZ: R5900 sq ignores the low 4 address bits
    if (sprFastAddr<__m128i>(vaddr)) // PERF-OPT4
    { // PERF-OPT4
        std::memcpy(m_memory.getScratchpad() + (vaddr & 0x3FFFu), &value, sizeof(value)); // PERF-OPT4
        return; // PERF-OPT4
    } // PERF-OPT4
    acctFlushForIo(vaddr); // PERF-LM // PERF-OPT4
    struct Slow // PERF-OPT1
    {
        __declspec(noinline) static void run(PS2Runtime *self, uint8_t *rdram, R5900Context *ctx, uint32_t vaddr, __m128i value)
        {
            if (g_profCounts) [[unlikely]] ++g_pcSlowSt[pcRegion(vaddr)]; // PROBE-IJ
            alignas(16) uint64_t _parts[2];
            _mm_storeu_si128(reinterpret_cast<__m128i *>(_parts), value);
            ps2TraceGuestWrite(rdram, vaddr, 16u, _parts[0], _parts[1], "WRITE128", ctx);
            try
            {
                self->m_memory.write128(vaddr, value);
            }
            catch (const std::exception &)
            {
                self->SignalException(ctx, EXCEPTION_ADDRESS_ERROR_STORE);
            }
        }
    };
    Slow::run(this, rdram, ctx, vaddr, value); // PERF-OPT1
}

void PS2Runtime::kickGifDmaChainFromMMIO(uint8_t *rdram,
                                         R5900Context *ctx,
                                         uint32_t dPcrValue,
                                         uint32_t dStatValue,
                                         uint32_t tadr,
                                         uint32_t chcr)
{
    constexpr uint32_t D_PCR = 0x1000E020u;
    constexpr uint32_t D_STAT = 0x1000E010u;
    constexpr uint32_t GIF_TADR = 0x1000A030u;
    constexpr uint32_t GIF_CHCR = 0x1000A000u;

    ps2TraceGuestWrite(rdram, D_PCR, 4u, dPcrValue, 0u, "WRITE32", ctx);
    m_memory.writeIORegister(D_PCR, dPcrValue);
    ps2TraceGuestWrite(rdram, D_STAT, 4u, dStatValue, 0u, "WRITE32", ctx);
    m_memory.writeIORegister(D_STAT, dStatValue);
    ps2TraceGuestWrite(rdram, GIF_TADR, 4u, tadr, 0u, "WRITE32", ctx);
    m_memory.writeIORegister(GIF_TADR, tadr);
    ps2TraceGuestWrite(rdram, GIF_CHCR, 4u, chcr, 0u, "WRITE32", ctx);
    if (m_memory.tryProcessNativeGifImageUploadChain(m_gs, tadr, chcr))
    {
        drainCompletedDmacHandlers(rdram);
        return;
    }
    if (m_memory.tryProcessNativeGifPackedChain(m_gs, tadr, chcr))
    {
        drainCompletedDmacHandlers(rdram);
        return;
    }
    m_memory.writeIORegister(GIF_CHCR, chcr);
    m_memory.processPendingTransfers();
    drainCompletedDmacHandlers(rdram);
}

void PS2Runtime::requestStop()
{
    m_stopRequested.store(true, std::memory_order_relaxed);
    if (m_eeScheduler)
    {
        m_eeScheduler->requestStop();
    }
}

bool PS2Runtime::isStopRequested() const
{
    return m_stopRequested.load(std::memory_order_relaxed);
}

EeScheduler &PS2Runtime::eeScheduler()
{
    return *m_eeScheduler;
}

const EeScheduler &PS2Runtime::eeScheduler() const
{
    return *m_eeScheduler;
}

void PS2Runtime::postEeEvent(EeEvent event)
{
    m_eeScheduler->postEvent(event);
}

thread_local bool g_ps2xSuppressCheckpoint = false; // DECOMP-CM
thread_local uint64_t g_ps2xCheckpointYields = 0;   // DECOMP-CT

__declspec(noinline) static bool eeCheckpointDueSlow(bool due) noexcept // PERF-OPT1
{
    if (due)
    {
        ++g_ps2xCheckpointYields; // DECOMP-CT
    }
    if (g_profCounts) // PROBE-IJ
    {
        ++g_pcCkpt;
        g_pcCkptTrue += due ? 1u : 0u;
    }
    return due;
}

bool PS2Runtime::eeCheckpointDueFull(uint32_t cycles) noexcept // BIG1
{
    if (g_fnReplayActive || g_ps2xSuppressCheckpoint) [[unlikely]] // PROBE-FR1d // DECOMP-CM // PERF-OPT1
    {
        g_ckptArmed = (g_ckptArmed - g_ckptLeft) - static_cast<int32_t>(cycles); // BIG1
        g_ckptLeft = 0;
        return false;
    }
    if (!m_eeScheduler) [[unlikely]]
    {
        g_ckptArmed = 0;
        g_ckptLeft = 0;
        return g_profCounts ? eeCheckpointDueSlow(false) : false;
    }
    const bool due = m_eeScheduler->checkpointDue(cycles);
    if (due || g_profCounts) [[unlikely]] // PERF-OPT1
    {
        return eeCheckpointDueSlow(due);
    }
    return false;
}

[[noreturn]] void PS2Runtime::eeWaitVSyncTicks(uint32_t ticks, uint32_t resumePc)
{
    const uint64_t currentTick = m_eeScheduler->currentVSyncTick();
    const uint64_t waitTicks = std::max<uint64_t>(1u, ticks);
    m_eeScheduler->waitVSync(currentTick + waitTicks - 1u,
                             0,
                             [resumePc](R5900Context &context)
                             {
                                 context.pc = resumePc;
                             });
}

void PS2Runtime::addEeExitHandler(int threadId, uint32_t function, uint32_t argument)
{
    std::lock_guard lock(m_eeKernelStateMutex);
    m_eeExitHandlers[threadId].push_back({function, argument});
}

std::vector<PS2Runtime::EeExitHandlerRegistration> PS2Runtime::takeEeExitHandlers(int threadId)
{
    std::lock_guard lock(m_eeKernelStateMutex);
    auto it = m_eeExitHandlers.find(threadId);
    if (it == m_eeExitHandlers.end())
    {
        return {};
    }
    auto handlers = std::move(it->second);
    m_eeExitHandlers.erase(it);
    return handlers;
}

void PS2Runtime::removeEeExitHandlers(int threadId)
{
    std::lock_guard lock(m_eeKernelStateMutex);
    m_eeExitHandlers.erase(threadId);
}

bool PS2Runtime::findEeSyscallOverride(uint32_t syscallNumber, uint32_t &handler) const
{
    std::lock_guard lock(m_eeKernelStateMutex);
    const auto it = m_eeSyscallOverrides.find(syscallNumber);
    if (it == m_eeSyscallOverrides.end())
    {
        return false;
    }
    handler = it->second;
    return true;
}

void PS2Runtime::setEeSyscallOverride(uint8_t *rdram, uint32_t syscallNumber, uint32_t handler)
{
    constexpr uint32_t kTableBase = 0x80011F80u & 0x1FFFFFFFu;
    constexpr uint32_t kMirrorLimit = 0x00080000u;
    const int64_t offset = static_cast<int64_t>(static_cast<int32_t>(syscallNumber)) * 4;
    const int64_t address = static_cast<int64_t>(kTableBase) + offset;

    std::lock_guard lock(m_eeKernelStateMutex);
    if (handler == 0u)
    {
        m_eeSyscallOverrides.erase(syscallNumber);
    }
    else
    {
        m_eeSyscallOverrides[syscallNumber] = handler;
    }
    if (!rdram || address < 0 || address + 4 > kMirrorLimit)
    {
        return;
    }
    const uint32_t guestAddress = static_cast<uint32_t>(address);
    std::memcpy(rdram + guestAddress, &handler, sizeof(handler));
    if (handler == 0u)
    {
        m_eeSyscallMirrorAddresses.erase(guestAddress);
    }
    else
    {
        m_eeSyscallMirrorAddresses.insert(guestAddress);
    }
}

void PS2Runtime::initializeEeKernelState(uint8_t *rdram)
{
    if (!rdram)
    {
        return;
    }
    constexpr uint32_t kTableGuestBase = 0x80011F80u;
    constexpr uint32_t kTableBase = kTableGuestBase & 0x1FFFFFFFu;
    constexpr uint32_t kMirrorLimit = 0x00080000u;
    constexpr uint32_t kProbeBase = 0x000002F0u;

    std::lock_guard lock(m_eeKernelStateMutex);
    for (const uint32_t address : m_eeSyscallMirrorAddresses)
    {
        const uint32_t zero = 0u;
        std::memcpy(rdram + address, &zero, sizeof(zero));
    }
    m_eeSyscallMirrorAddresses.clear();
    const uint32_t high = kTableGuestBase >> 16;
    const uint32_t low = kTableGuestBase & 0xFFFFu;
    std::memcpy(rdram + kProbeBase, &high, sizeof(high));
    std::memcpy(rdram + kProbeBase + 8u, &low, sizeof(low));
    m_eeSyscallMirrorAddresses.insert(kProbeBase);
    m_eeSyscallMirrorAddresses.insert(kProbeBase + 8u);

    for (const auto &[syscallNumber, handler] : m_eeSyscallOverrides)
    {
        const int64_t offset = static_cast<int64_t>(static_cast<int32_t>(syscallNumber)) * 4;
        const int64_t address = static_cast<int64_t>(kTableBase) + offset;
        if (address < 0 || address + 4 > kMirrorLimit)
        {
            continue;
        }
        const uint32_t guestAddress = static_cast<uint32_t>(address);
        std::memcpy(rdram + guestAddress, &handler, sizeof(handler));
        m_eeSyscallMirrorAddresses.insert(guestAddress);
    }
}

void PS2Runtime::HandleIntegerOverflow(R5900Context *ctx)
{
    raiseCop0Exception(ctx, EXCEPTION_INTEGER_OVERFLOW);
}

// PROBE-RW1: generic EE-RAM range printer & wildcard scanner
namespace
{
    struct Rw1Range
    {
        uint32_t addr = 0;
        uint32_t len = 0;
    };

    struct Rw1ScanPat
    {
        std::array<uint8_t, 128> bytes{};
        std::array<bool, 128> exact{};
        size_t len = 0;
        size_t firstConcrete = 0;
        bool valid = false;
    };

    struct Rw1Config
    {
        std::array<Rw1Range, 8> ranges{};
        size_t rangeCount = 0;
        Rw1ScanPat scan{};
        bool enabled = false;
    };

    int rw1HexVal(char c)
    {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    Rw1Config parseRw1Config()
    {
        Rw1Config cfg;
        constexpr uint32_t kEeRamSize = 32u * 1024u * 1024u;
        constexpr uint32_t kMaxRangeLen = 1024u * 1024u;

        if (const char *env = std::getenv("PS2X_RAMWATCH"); env && env[0] != '\0')
        {
            const char *p = env;
            while (*p && cfg.rangeCount < cfg.ranges.size())
            {
                while (*p == ',' || *p == ' ' || *p == '\t')
                    ++p;
                if (!*p)
                    break;
                char *endAddr = nullptr;
                unsigned long rawAddr = std::strtoul(p, &endAddr, 0);
                if (endAddr == p || *endAddr != ':')
                {
                    while (*p && *p != ',')
                        ++p;
                    continue;
                }
                char *endLen = nullptr;
                unsigned long rawLen = std::strtoul(endAddr + 1, &endLen, 0);
                p = endLen;
                if (endLen == endAddr + 1)
                    continue;

                uint32_t addr = static_cast<uint32_t>(rawAddr) & 0x1FFFFFFFu;
                if (addr >= kEeRamSize || rawLen == 0)
                    continue;
                uint32_t len = (rawLen > kMaxRangeLen) ? kMaxRangeLen : static_cast<uint32_t>(rawLen);
                if (len > kEeRamSize - addr)
                    len = kEeRamSize - addr;
                if (len > 0)
                    cfg.ranges[cfg.rangeCount++] = {addr, len};
            }
        }

        if (const char *scanEnv = std::getenv("PS2X_RAMWATCH_SCAN"); scanEnv && scanEnv[0] != '\0')
        {
            const char *p = scanEnv;
            while (*p && cfg.scan.len < cfg.scan.bytes.size())
            {
                if (*p == ' ' || *p == '\t' || *p == ',')
                {
                    ++p;
                    continue;
                }
                if (p[0] == '?')
                {
                    cfg.scan.bytes[cfg.scan.len] = 0;
                    cfg.scan.exact[cfg.scan.len] = false;
                    ++cfg.scan.len;
                    p += (p[1] == '?') ? 2 : 1;
                    continue;
                }
                int hi = rw1HexVal(p[0]);
                int lo = p[1] ? rw1HexVal(p[1]) : -1;
                if (hi < 0 || lo < 0)
                {
                    cfg.scan.len = 0;
                    break;
                }
                cfg.scan.bytes[cfg.scan.len] = static_cast<uint8_t>((hi << 4) | lo);
                cfg.scan.exact[cfg.scan.len] = true;
                ++cfg.scan.len;
                p += 2;
            }
            for (size_t i = 0; i < cfg.scan.len; ++i)
            {
                if (cfg.scan.exact[i])
                {
                    cfg.scan.firstConcrete = i;
                    cfg.scan.valid = true;
                    break;
                }
            }
        }

        cfg.enabled = (cfg.rangeCount > 0) || cfg.scan.valid;
        return cfg;
    }

    void rw1Tick(const uint8_t *rdram, std::chrono::steady_clock::time_point now)
    {
        static const Rw1Config s_cfg = parseRw1Config();
        if (!s_cfg.enabled || !rdram)
            return;

        static const auto s_t0 = now;
        const unsigned long long tMs = static_cast<unsigned long long>(
            std::chrono::duration_cast<std::chrono::milliseconds>(now - s_t0).count());

        for (size_t r = 0; r < s_cfg.rangeCount; ++r)
        {
            const uint32_t addr = s_cfg.ranges[r].addr;
            const uint32_t len = s_cfg.ranges[r].len;
            const uint8_t *ptr = rdram + addr;

            uint32_t nonzero = 0;
            uint32_t sum = 0;
            uint8_t minB = 0xFFu;
            uint8_t maxB = 0x00u;
            for (uint32_t i = 0; i < len; ++i)
            {
                const uint8_t b = ptr[i];
                if (b != 0)
                    ++nonzero;
                sum += b;
                if (b < minB) minB = b;
                if (b > maxB) maxB = b;
            }

            char hexBuf[32 * 3 + 4]{};
            size_t pos = 0;
            const uint32_t preview = (len < 32u) ? len : 32u;
            for (uint32_t i = 0; i < preview; ++i)
            {
                int n = std::snprintf(hexBuf + pos, sizeof(hexBuf) - pos, i ? " %02x" : "%02x", ptr[i]);
                if (n > 0)
                    pos += static_cast<size_t>(n);
            }

            if (len > 32u)
            {
                ps2xSafeLog("[ramwatch] t=%llums addr=0x%08x len=%u nonzero=%u sum=0x%08x first32=%s min=0x%02x max=0x%02x\n",
                            tMs, addr, len, nonzero, sum, hexBuf, minB, maxB);
            }
            else
            {
                ps2xSafeLog("[ramwatch] t=%llums addr=0x%08x len=%u nonzero=%u sum=0x%08x first32=%s\n",
                            tMs, addr, len, nonzero, sum, hexBuf);
            }
        }

        if (s_cfg.scan.valid)
        {
            static uint32_t s_scanDiv = 0;
            if ((s_scanDiv++ & 1u) == 0u)
            {
                constexpr uint32_t kScanStart = 0x100000u;
                constexpr uint32_t kScanEnd = 0x2000000u;
                const size_t patLen = s_cfg.scan.len;
                const size_t fc = s_cfg.scan.firstConcrete;
                const uint8_t firstByte = s_cfg.scan.bytes[fc];

                uint32_t hits = 0;
                std::array<uint32_t, 8> hitAddrs{};
                size_t hitShown = 0;

                if (kScanEnd - kScanStart >= patLen)
                {
                    const auto scanT0 = std::chrono::steady_clock::now();
                    uint32_t cur = kScanStart + static_cast<uint32_t>(fc);
                    const uint32_t limit = kScanEnd - static_cast<uint32_t>(patLen - 1u - fc);
                    uint32_t checks = 0;

                    while (cur < limit)
                    {
                        const uint32_t chunkEnd = (limit - cur > 65536u) ? (cur + 65536u) : limit;
                        const void *found = std::memchr(rdram + cur, firstByte, chunkEnd - cur);
                        if (!found)
                        {
                            cur = chunkEnd;
                            if (std::chrono::steady_clock::now() - scanT0 >= std::chrono::milliseconds(4))
                                break;
                            continue;
                        }

                        const uint32_t pos = static_cast<uint32_t>(static_cast<const uint8_t *>(found) - rdram);
                        const uint32_t cand = pos - static_cast<uint32_t>(fc);
                        bool match = true;
                        for (size_t k = 0; k < patLen; ++k)
                        {
                            if (s_cfg.scan.exact[k] && rdram[cand + k] != s_cfg.scan.bytes[k])
                            {
                                match = false;
                                break;
                            }
                        }
                        if (match)
                        {
                            ++hits;
                            if (hitShown < hitAddrs.size())
                                hitAddrs[hitShown++] = cand;
                        }
                        cur = pos + 1u;
                        if ((++checks & 255u) == 0u &&
                            std::chrono::steady_clock::now() - scanT0 >= std::chrono::milliseconds(4))
                        {
                            break;
                        }
                    }
                }

                char hitBuf[128]{};
                if (hitShown == 0)
                {
                    std::snprintf(hitBuf, sizeof(hitBuf), "none");
                }
                else
                {
                    size_t hp = 0;
                    for (size_t i = 0; i < hitShown; ++i)
                    {
                        int n = std::snprintf(hitBuf + hp, sizeof(hitBuf) - hp, i ? ",0x%08x" : "0x%08x", hitAddrs[i]);
                        if (n > 0)
                            hp += static_cast<size_t>(n);
                    }
                }
                ps2xSafeLog("[ramscan] hits=%u first=%s\n", hits, hitBuf);
            }
        }
    }
} // PROBE-RW1

extern "C" void ps2_vif1_fence(); // PROBE-FR4

// PROBE-FR1: single-function replay harness (PS2X_FNREPLAY=<spec_path>)
static std::atomic<R5900Context *> g_fnReplayCtx{nullptr}; // PROBE-WW4
static void ps2xFnReplay(uint8_t *rdram, R5900Context *ctx, PS2Runtime *rt, const char *specPath)
{
    g_fnReplayCtx.store(ctx, std::memory_order_release); // PROBE-WW4
    FILE *sf = std::fopen(specPath, "r");
    if (!sf)
    {
        ps2xSafeLog("[fnreplay] ERROR: failed to open spec '%s'\n", specPath);
        std::quick_exit(2);
    }

    std::memset(ctx, 0, sizeof(*ctx));

    std::string ramPath;
    std::string outRamPath;
    std::string outRegsPath;
    uint32_t pc = 0;
    uint32_t ra = 0;
    uint32_t stopPc = 0; // PROBE-FR3
    FnReplaySkipEntry skipEntries[kFnReplayMaxSkip]{}; // PROBE-FR5
    size_t skipCount = 0u; // PROBE-FR5
    bool hasPc = false;

    auto parseHex32 = [](const char *s) -> uint32_t {
        return static_cast<uint32_t>(std::strtoul(s, nullptr, 16));
    };
    auto parseHex64 = [](const char *s) -> uint64_t { // PROBE-FR5
        return static_cast<uint64_t>(std::strtoull(s, nullptr, 16));
    };

    char line[1024];
    while (std::fgets(line, sizeof(line), sf))
    {
        size_t len = std::strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
            line[--len] = '\0';
        if (len == 0 || line[0] == '#')
            continue;

        char *saveptr = nullptr;
#ifdef _WIN32
        char *cmd = strtok_s(line, " \t", &saveptr);
#else
        char *cmd = strtok_r(line, " \t", &saveptr);
#endif
        if (!cmd)
            continue;

        auto nextTok = [&]() -> char * {
#ifdef _WIN32
            return strtok_s(nullptr, " \t", &saveptr);
#else
            return strtok_r(nullptr, " \t", &saveptr);
#endif
        };

        if (std::strcmp(cmd, "ram") == 0)
        {
            if (char *p = nextTok())
                ramPath = p;
        }
        else if (std::strcmp(cmd, "out_ram") == 0)
        {
            if (char *p = nextTok())
                outRamPath = p;
        }
        else if (std::strcmp(cmd, "out_regs") == 0)
        {
            if (char *p = nextTok())
                outRegsPath = p;
        }
        else if (std::strcmp(cmd, "pc") == 0)
        {
            if (char *p = nextTok())
            {
                pc = parseHex32(p);
                hasPc = true;
            }
        }
        else if (std::strcmp(cmd, "ra") == 0)
        {
            if (char *p = nextTok())
            {
                ra = parseHex32(p);
                ctx->r[31] = _mm_set_epi32(0, 0, 0, static_cast<int32_t>(ra));
            }
        }
        else if (std::strcmp(cmd, "stop_pc") == 0) // PROBE-FR3
        {
            if (char *p = nextTok())
                stopPc = parseHex32(p);
        }
        else if (std::strcmp(cmd, "skip_pc") == 0) // PROBE-FR5
        {
            if (char *pPc = nextTok())
            {
                if (skipCount < kFnReplayMaxSkip)
                {
                    uint64_t v0 = 0ull;
                    if (char *pV0 = nextTok())
                        v0 = parseHex64(pV0);
                    skipEntries[skipCount++] = { parseHex32(pPc), v0 };
                }
            }
        }
        else if (std::strcmp(cmd, "gpr") == 0)
        {
            char *ti = nextTok();
            char *t3 = nextTok();
            char *t2 = nextTok();
            char *t1 = nextTok();
            char *t0 = nextTok();
            if (ti && t3 && t2 && t1 && t0)
            {
                int idx = std::atoi(ti);
                if (idx >= 0 && idx < 32)
                {
                    ctx->r[idx] = _mm_set_epi32(
                        static_cast<int32_t>(parseHex32(t3)),
                        static_cast<int32_t>(parseHex32(t2)),
                        static_cast<int32_t>(parseHex32(t1)),
                        static_cast<int32_t>(parseHex32(t0)));
                }
            }
        }
        else if (std::strcmp(cmd, "hi") == 0)
        {
            char *t3 = nextTok();
            char *t2 = nextTok();
            char *t1 = nextTok();
            char *t0 = nextTok();
            if (t3 && t2 && t1 && t0)
            {
                ctx->hi = (static_cast<uint64_t>(parseHex32(t1)) << 32) | static_cast<uint64_t>(parseHex32(t0));
                ctx->hi1 = (static_cast<uint64_t>(parseHex32(t3)) << 32) | static_cast<uint64_t>(parseHex32(t2));
            }
        }
        else if (std::strcmp(cmd, "lo") == 0)
        {
            char *t3 = nextTok();
            char *t2 = nextTok();
            char *t1 = nextTok();
            char *t0 = nextTok();
            if (t3 && t2 && t1 && t0)
            {
                ctx->lo = (static_cast<uint64_t>(parseHex32(t1)) << 32) | static_cast<uint64_t>(parseHex32(t0));
                ctx->lo1 = (static_cast<uint64_t>(parseHex32(t3)) << 32) | static_cast<uint64_t>(parseHex32(t2));
            }
        }
        else if (std::strcmp(cmd, "fcr31") == 0)
        {
            if (char *p = nextTok())
                ctx->fcr31 = parseHex32(p);
        }
        else if (std::strcmp(cmd, "fpr") == 0)
        {
            char *ti = nextTok();
            char *tv = nextTok();
            if (ti && tv)
            {
                int idx = std::atoi(ti);
                if (idx >= 0 && idx < 32)
                {
                    uint32_t bits = parseHex32(tv);
                    std::memcpy(&ctx->f[idx], &bits, sizeof(float));
                }
            }
        }
        else if (std::strcmp(cmd, "vf") == 0)
        {
            char *ti = nextTok();
            char *t3 = nextTok();
            char *t2 = nextTok();
            char *t1 = nextTok();
            char *t0 = nextTok();
            if (ti && t3 && t2 && t1 && t0)
            {
                int idx = std::atoi(ti);
                if (idx >= 0 && idx < 32)
                {
                    __m128i iv = _mm_set_epi32(
                        static_cast<int32_t>(parseHex32(t3)),
                        static_cast<int32_t>(parseHex32(t2)),
                        static_cast<int32_t>(parseHex32(t1)),
                        static_cast<int32_t>(parseHex32(t0)));
                    ctx->vu0_vf[idx] = _mm_castsi128_ps(iv);
                }
            }
        }
        else if (std::strcmp(cmd, "acc") == 0)
        {
            char *t3 = nextTok();
            char *t2 = nextTok();
            char *t1 = nextTok();
            char *t0 = nextTok();
            if (t3 && t2 && t1 && t0)
            {
                __m128i iv = _mm_set_epi32(
                    static_cast<int32_t>(parseHex32(t3)),
                    static_cast<int32_t>(parseHex32(t2)),
                    static_cast<int32_t>(parseHex32(t1)),
                    static_cast<int32_t>(parseHex32(t0)));
                ctx->vu0_acc = _mm_castsi128_ps(iv);
            }
        }
    }
    std::fclose(sf);

    if (!hasPc || ramPath.empty())
    {
        ps2xSafeLog("[fnreplay] ERROR: spec missing pc or ram path\n");
        std::quick_exit(2);
    }

    constexpr size_t kRamBytes = PS2_RAM_SIZE;
    FILE *rf = std::fopen(ramPath.c_str(), "rb");
    if (!rf)
    {
        ps2xSafeLog("[fnreplay] ERROR: failed to open ram '%s'\n", ramPath.c_str());
        std::quick_exit(2);
    }
    size_t nread = std::fread(rdram, 1, kRamBytes, rf);
    std::fclose(rf);
    if (nread != kRamBytes)
    {
        ps2xSafeLog("[fnreplay] ERROR: short ram read %zu/%zu from '%s'\n", nread, kRamBytes, ramPath.c_str());
        std::quick_exit(2);
    }
    ps2xSafeLog("[fnreplay] loaded ram=%s (%zu bytes) pc=0x%08x ra=0x%08x\n", ramPath.c_str(), nread, pc, ra);

    ctx->pc = pc;
    const R5900Context initialCtx = *ctx; // PROBE-FR2
    PS2Runtime::RecompiledFunction fn = rt->lookupFunction(pc);
    if (!fn)
    {
        ps2xSafeLog("[fnreplay] ERROR: lookupFunction(0x%08x) returned null\n", pc);
        std::fprintf(stderr, "[fnreplay] ERROR: lookupFunction(0x%08x) returned null\n", pc);
        std::quick_exit(2);
    }

    // PROBE-FR2: repeat count and watch address list
    uint32_t repeatCount = 1u;
    if (const char *repEnv = std::getenv("PS2X_FNREPLAY_REPEAT"))
    {
        long v = std::strtol(repEnv, nullptr, 10);
        if (v < 1L)
            v = 1L;
        else if (v > 100000L)
            v = 100000L;
        repeatCount = static_cast<uint32_t>(v);
    }
    std::vector<uint32_t> watchAddrs;
    if (const char *watchEnv = std::getenv("PS2X_FNREPLAY_WATCH"))
    {
        const char *p = watchEnv;
        while (*p && watchAddrs.size() < 16u)
        {
            while (*p == ' ' || *p == '\t' || *p == ',')
                ++p;
            if (!*p)
                break;
            char *end = nullptr;
            uint32_t addr = static_cast<uint32_t>(std::strtoul(p, &end, 16));
            if (end == p)
                break;
            watchAddrs.push_back(addr);
            p = end;
        }
    }

    int64_t dumpIter = -1; // PROBE-FR3
    if (const char *dumpEnv = std::getenv("PS2X_FNREPLAY_DUMPITER"))
    {
        if (*dumpEnv)
        {
            char *end = nullptr;
            long v = std::strtol(dumpEnv, &end, 10);
            if (end != dumpEnv && v >= 0L)
                dumpIter = static_cast<int64_t>(v);
        }
    }

    auto writeRamDump = [&](const std::string &path) { // PROBE-FR3
        FILE *orf = std::fopen(path.c_str(), "wb");
        if (!orf)
        {
            ps2xSafeLog("[fnreplay] ERROR: failed to open out_ram '%s'\n", path.c_str());
            std::quick_exit(2);
        }
        size_t nwritten = std::fwrite(rdram, 1, kRamBytes, orf);
        std::fclose(orf);
        if (nwritten != kRamBytes)
        {
            ps2xSafeLog("[fnreplay] ERROR: short out_ram write %zu/%zu\n", nwritten, kRamBytes);
            std::quick_exit(2);
        }
    };

    // Replicate GameThread MXCSR round-toward-zero setup (C310/C316) before running guest code
    {
        const char *rtz = std::getenv("PS2X_EE_RTZ");
        if (!(rtz && rtz[0] == '0'))
            _mm_setcsr(_mm_getcsr() | 0x6000u);
    }

    g_acctPending = 0u; // PROBE-FR1d
    g_fnReplayStopPc = stopPc; // PROBE-FR3
    for (size_t i = 0u; i < skipCount; ++i) // PROBE-FR5
        g_fnReplaySkips[i] = skipEntries[i];
    g_fnReplaySkipCount = skipCount; // PROBE-FR5
    g_fnReplaySkipHitCount = 0u; // PROBE-FR6
    g_fnReplayActive = true; // PROBE-FR1d
    const uint32_t entrySp = static_cast<uint32_t>(_mm_extract_epi32(initialCtx.r[29], 0)); // PROBE-FR1f // PROBE-FR2

    // PROBE-FR6: install wrapper in g_ps2RecompiledFunctionTable for each skip_pc during replay
    PS2Runtime::RecompiledFunction origSkipFns[kFnReplayMaxSkip]{};
    uint32_t origSkipSlots[kFnReplayMaxSkip]{};
    bool skipSlotValid[kFnReplayMaxSkip]{};
    for (size_t i = 0u; i < skipCount; ++i)
    {
        uint32_t s = 0u;
        if (generatedFunctionTableSlot(skipEntries[i].pc, s))
        {
            origSkipSlots[i] = s;
            origSkipFns[i] = g_ps2RecompiledFunctionTable[s];
            skipSlotValid[i] = true;
            g_ps2RecompiledFunctionTable[s] = [](uint8_t *, R5900Context *c, PS2Runtime *) {
                ps2xFnReplayTrySkip(c, c->pc);
            };
        }
    }

    for (uint32_t iter = 0u; iter < repeatCount; ++iter) // PROBE-FR2
    {
        g_fnReplayCurrentIter = iter; // PROBE-FR6
        *ctx = initialCtx;
        const bool logIterDetails = (iter == 0u);
        static const uint32_t s_fr8DcallIter = []() { const char *e = std::getenv("PS2X_FNREPLAY_DCALLITER"); return e ? static_cast<uint32_t>(std::strtoul(e, nullptr, 10)) : 0u; }(); // PROBE-FR8
        g_fnReplaySuppressDcall = (iter != s_fr8DcallIter); // PROBE-FR8
        g_fnReplayBlocked = false; // PROBE-FR3
        g_fnReplayBlockedPc = 0u; // PROBE-FR3
        g_fnReplaySteps = 0u; // PROBE-FR3
        g_fnReplayIterStart = std::chrono::steady_clock::now(); // PROBE-FR3

        // PROBE-FR7: advance virtual EE timers at iteration start
        {
            PS2Memory &tmem = rt->memory();
            g_fnReplayT1ReadLogs = 0u;
            if (iter == 0u)
            {
                if (const char *ve = std::getenv("PS2X_FNREPLAY_VSYNCWORD"))
                    g_fr7VsyncAddr = static_cast<uint32_t>(std::strtoul(ve, nullptr, 16));
                g_fr7Ram = rdram;
                ps2xSafeLog("[fnreplay] vsyncword set addr=0x%x\n", g_fr7VsyncAddr);
            }
            fr7SetVsyncWord();
            g_fnReplayMem = &tmem;
            g_fnReplayRdram = rdram;
            if (iter == 0u)
            {
                uint64_t base = 0u, ovfw = 0u;
                std::memcpy(&base, rdram + 0x0072D490u, sizeof(base));
                std::memcpy(&ovfw, rdram + 0x006A2E20u, sizeof(ovfw));
                uint64_t seedAdd = 3080000ull;
                if (const char *ce = std::getenv("PS2X_FNREPLAY_CYCLES"))
                    seedAdd = std::strtoull(ce, nullptr, 10);
                if (const char *se = std::getenv("PS2X_FNREPLAY_SEEDADD"))
                    seedAdd = std::strtoull(se, nullptr, 10);
                g_replayCycles = (base != 0u ? base : (ovfw << 24)) + seedAdd;
                ps2xSafeLog("[fnreplay] seeded replay cycles=0x%llx\n", static_cast<unsigned long long>(g_replayCycles));
            }
            else
            {
                uint64_t cyc = 3080000ull;
                if (const char *ce = std::getenv("PS2X_FNREPLAY_CYCLES"))
                    cyc = std::strtoull(ce, nullptr, 10);
                g_fnReplayPendCycles = 0u;
                fnReplayTickTimers(cyc);
            }
            if (iter < 5u)
            {
                uint64_t ovf = 0u;
                std::memcpy(&ovf, rdram + 0x006A2E20u, sizeof(ovf));
                uint64_t baseNow = 0u;
                std::memcpy(&baseNow, rdram + 0x0072D490u, sizeof(baseNow));
                ps2xSafeLog("[fnreplay] iter=%u elapsed=%lld\n", iter, static_cast<long long>(g_replayCycles - baseNow));
                ps2xSafeLog("[fnreplay] iter=%u timer1=0x%04x ovf=%llu\n", iter, static_cast<uint32_t>((g_replayCycles >> 8) & 0xFFFFu), static_cast<unsigned long long>(ovf));
            }
        }

        // PROBE-FR6: log DMA CHCR values at the start of each iteration (first 5)
        if (iter < 5u)
        {
            PS2Memory &mem = rt->memory();
            auto getChcrVal = [&](uint32_t chBase) -> uint32_t {
                auto it = mem.m_ioRegisters.find(chBase);
                return (it != mem.m_ioRegisters.end()) ? it->second : 0u;
            };
            ps2xSafeLog("[fnreplay] iter %u CHCR 9000=0x%08x a000=0x%08x b400=0x%08x dstat=0x%08x\n",
                        iter, getChcrVal(0x10009000u), getChcrVal(0x1000A000u), getChcrVal(0x1000B400u), getChcrVal(0x1000E010u));
        }

        if (logIterDetails)
            ps2xSafeLog("[fnreplay] calling fn=0x%08x\n", pc);
        if (!ps2xFnReplayTrySkip(ctx, pc)) // PROBE-FR5
            fn(rdram, ctx, rt);
        if (logIterDetails)
            ps2xSafeLog("[fnreplay] returned from fn=0x%08x pc=0x%08x\n", pc, ctx->pc);

        // PROBE-FR1b: emulate the runtime dispatch loop until ra, pc==0, or step cap
        // PROBE-FR1c: trace steps (first 300 + final), log stop reason + last 8 dispatch PCs
        uint32_t steps = 1u;
        constexpr uint32_t kHangRepeatCap = 50000u; // PROBE-FR1f
        uint32_t prevHangPc = 0u, prevHangSp = 0u, samePcSpCount = 0u; // PROBE-FR1f
        uint32_t lastStepNum = 0u;
        uint32_t lastPrePc = 0u, lastPreSp = 0u, lastPreRa = 0u, lastPostPc = 0u, lastPostSp = 0u;
        auto isIterDone = [&]() -> bool { // PROBE-FR3
            if (g_fnReplayStopPc != 0u)
                return ctx->pc == g_fnReplayStopPc;
            return ctx->pc == ra && static_cast<uint32_t>(_mm_extract_epi32(ctx->r[29], 0)) == entrySp;
        };
        auto logRecentDispatch8 = [&]() {
            const DispatchHistory &h = g_dispatchHistory;
            const uint32_t total = h.wrapped ? static_cast<uint32_t>(h.pcs.size()) : h.next;
            const uint32_t count = (total < 8u) ? total : 8u;
            char buf[128] = {};
            size_t pos = 0;
            for (uint32_t i = 0u; i < count && pos + 12 < sizeof(buf); ++i)
            {
                const uint32_t idx = (h.next + static_cast<uint32_t>(h.pcs.size()) - count + i) % static_cast<uint32_t>(h.pcs.size());
                int n = std::snprintf(buf + pos, sizeof(buf) - pos, "%s0x%08x", (i ? " -> " : ""), h.pcs[idx]);
                if (n > 0)
                    pos += static_cast<size_t>(n);
            }
            ps2xSafeLog("[fnreplay] recent8(%u): %s\n", count, count ? buf : "(empty)");
        };
        while (!g_fnReplayBlocked && !isIterDone() && ctx->pc != 0u && !rt->isStopRequested()) // PROBE-FR1f // PROBE-FR3
        {
            if (static_cast<uint64_t>(steps) + g_fnReplaySteps > kFnReplayMaxSteps) // PROBE-FR1f // PROBE-FR3
            {
                g_fnReplayBlocked = true;
                g_fnReplayBlockedPc = ctx->pc;
                break;
            }
            if ((steps & 0x3FFu) == 0u &&
                (std::chrono::steady_clock::now() - g_fnReplayIterStart) > std::chrono::seconds(20)) // PROBE-FR3
            {
                g_fnReplayBlocked = true;
                g_fnReplayBlockedPc = ctx->pc;
                break;
            }
            const uint32_t nextPc = ctx->pc;
            if (ps2xFnReplayTrySkip(ctx, nextPc)) [[unlikely]] // PROBE-FR5
            {
                ++steps;
                continue;
            }
            uint32_t s = 0u;
            if (!generatedFunctionTableSlot(nextPc, s) || g_ps2RecompiledFunctionTable[s] == nullptr)
            {
                ps2xSafeLog("[fnreplay] stop: no generated function at pc=0x%08x (slot_ok=%d)\n",
                            nextPc, generatedFunctionTableSlot(nextPc, s) ? 1 : 0);
                logRecentDispatch8();
                break;
            }
            const uint32_t preSp = static_cast<uint32_t>(_mm_extract_epi32(ctx->r[29], 0));
            if (nextPc == prevHangPc && preSp == prevHangSp) // PROBE-FR1f
            {
                if (++samePcSpCount >= kHangRepeatCap)
                {
                    ps2xSafeLog("[fnreplay] hang at pc=0x%08x sp=0x%08x\n", nextPc, preSp);
                    logRecentDispatch8();
                    break;
                }
            }
            else
            {
                prevHangPc = nextPc;
                prevHangSp = preSp;
                samePcSpCount = 1u;
            }
            const uint32_t preRa = static_cast<uint32_t>(_mm_extract_epi32(ctx->r[31], 0));
            if (logIterDetails && steps <= 300u)
                ps2xSafeLog("[fnreplay] step %u pc=0x%08x sp=0x%08x ra=0x%08x\n", steps, nextPc, preSp, preRa);
            pushDispatchPc(nextPc);
            g_ps2RecompiledFunctionTable[s](rdram, ctx, rt);
            const uint32_t postSp = static_cast<uint32_t>(_mm_extract_epi32(ctx->r[29], 0));
            if (logIterDetails && steps <= 300u)
                ps2xSafeLog("[fnreplay]   -> pc=0x%08x sp=0x%08x\n", ctx->pc, postSp);
            lastStepNum = steps;
            lastPrePc = nextPc;
            lastPreSp = preSp;
            lastPreRa = preRa;
            lastPostPc = ctx->pc;
            lastPostSp = postSp;
            ++steps;
        }
        if (logIterDetails && lastStepNum > 300u)
        {
            ps2xSafeLog("[fnreplay] step %u pc=0x%08x sp=0x%08x ra=0x%08x\n", lastStepNum, lastPrePc, lastPreSp, lastPreRa);
            ps2xSafeLog("[fnreplay]   -> pc=0x%08x sp=0x%08x\n", lastPostPc, lastPostSp);
        }
        const uint32_t finalSp = static_cast<uint32_t>(_mm_extract_epi32(ctx->r[29], 0));
        if (logIterDetails)
        {
            ps2xSafeLog("[fnreplay] finished pc=0x%08x sp=0x%08x steps=%u\n", ctx->pc, finalSp, steps); // PROBE-FR1c
            const DispatchHistory &h = g_dispatchHistory; // PROBE-FR1e
            const uint32_t cap = static_cast<uint32_t>(h.pcs.size());
            const uint32_t start = h.wrapped ? h.next : 0u;
            for (uint32_t i = 0u; i < cap; ++i)
            {
                const uint32_t idx = (start + i) % cap;
                ps2xSafeLog("[fnreplay] hist i=%u pc=0x%08x\n", i, h.pcs[idx]);
            }
        }

        if (!watchAddrs.empty()) // PROBE-FR2
        {
            char wbuf[1024];
            int pos = std::snprintf(wbuf, sizeof(wbuf), "[fnreplay] iter %u w", iter);
            for (size_t wi = 0; wi < watchAddrs.size() && pos > 0 && static_cast<size_t>(pos) < sizeof(wbuf); ++wi)
            {
                const uint32_t addr = watchAddrs[wi];
                const uint32_t phys = addr & 0x1FFFFFFFu;
                uint32_t raw = 0u;
                float fval = 0.0f;
                if (phys + sizeof(uint32_t) <= kRamBytes)
                {
                    std::memcpy(&raw, rdram + phys, sizeof(raw));
                    std::memcpy(&fval, &raw, sizeof(fval));
                }
                int n = std::snprintf(wbuf + pos, sizeof(wbuf) - static_cast<size_t>(pos),
                                      " 0x%x=%g(0x%08x)", addr, static_cast<double>(fval), raw);
                if (n > 0)
                    pos += n;
            }
            ps2xSafeLog("%s\n", wbuf);
        }

        if (dumpIter >= 0 && static_cast<uint32_t>(dumpIter) == iter && !outRamPath.empty()) // PROBE-FR3
        {
            const std::string iterRamPath = outRamPath + ".iter" + std::to_string(iter);
            writeRamDump(iterRamPath);
            ps2xSafeLog("[fnreplay] iter %u dumped %s\n", iter, iterRamPath.c_str());
        }

        if (g_fnReplayBlocked) // PROBE-FR3
        {
            ps2xSafeLog("[fnreplay] BLOCKED in 0x%08x\n", g_fnReplayBlockedPc ? g_fnReplayBlockedPc : ctx->pc);
            ps2xSafeLog("[fnreplay] t1reads=%llu cycles=0x%llx\n", static_cast<unsigned long long>(g_fnReplayT1Reads), static_cast<unsigned long long>(g_replayCycles)); // PROBE-FR7
            { // PROBE-FR7
                const long long ms = static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - g_fnReplayIterStart).count());
                ps2xSafeLog("[fnreplay] blocked iter=%u limit=%s steps=%llu elapsed_ms=%lld\n", iter,
                            (g_fnReplaySteps + steps > kFnReplayMaxSteps) ? "steps" : "timer20s",
                            static_cast<unsigned long long>(g_fnReplaySteps + steps), ms);
                const DispatchHistory &h7 = g_dispatchHistory;
                const uint32_t n7 = static_cast<uint32_t>(h7.pcs.size());
                const uint32_t tot7 = h7.wrapped ? n7 : h7.next;
                char line[128];
                size_t pos = 0u;
                for (uint32_t i = 0u; i < tot7; ++i)
                {
                    const uint32_t idx = (h7.next + n7 - tot7 + i) % n7;
                    pos += static_cast<size_t>(std::snprintf(line + pos, sizeof(line) - pos, "%08x ", h7.pcs[idx]));
                    if ((i & 7u) == 7u || i + 1u == tot7)
                    {
                        ps2xSafeLog("[fnreplay] ring: %s\n", line);
                        pos = 0u;
                        line[0] = '\0';
                    }
                }
                for (uint32_t k = 0u; k < g_fr7SkipRaCount; ++k)
                    ps2xSafeLog("[fnreplay] skip ra=0x%08x n=%u\n", g_fr7SkipRa[k], g_fr7SkipRaN[k]);
                for (uint32_t k = 0u; k < g_fr7EntryCount; ++k)
                    ps2xSafeLog("[fnreplay] iter1 entry[%u]=0x%08x\n", k, g_fr7Entries[k]);
            }
            break;
        }

        if (!isIterDone()) // PROBE-FR2 // PROBE-FR3
        {
            ps2xSafeLog("[fnreplay] iter %u INCOMPLETE pc=0x%08x sp=0x%08x\n", iter, ctx->pc, finalSp);
            break;
        }
        if (g_fnReplayStopPc != 0u) // PROBE-FR3
        {
            ps2xSafeLog("[fnreplay] iter %u reached stop_pc=0x%08x sp=0x%08x\n", iter, ctx->pc, finalSp);
        }

        { // PROBE-FR4: synchronously complete all pending DMA and drain VIF1/GIF queues between iterations
            PS2Memory &mem = rt->memory();
            uint32_t drained = static_cast<uint32_t>(
                mem.m_pendingGifTransfers.size() +
                mem.m_pendingVif0Transfers.size() +
                mem.m_pendingVif1Transfers.size());
            mem.processPendingTransfers();
            ps2_vif1_fence();
            (void)mem.readIORegister(0x10009000u);
            if (mem.m_gifArbiter)
                rt->gifArbiter().drain();
            mem.m_pendingGifTransfers.clear();
            mem.m_pendingVif0Transfers.clear();
            mem.m_pendingVif1Transfers.clear();
            mem.m_path3MaskedFifo.clear();
            static constexpr uint32_t kDmaChannels[10] = {
                0x10008000u, 0x10009000u, 0x1000A000u, 0x1000B000u, 0x1000B400u,
                0x1000C000u, 0x1000C400u, 0x1000C800u, 0x1000D000u, 0x1000D400u
            };
            for (size_t ci = 0; ci < 10; ++ci)
            {
                auto it = mem.m_ioRegisters.find(kDmaChannels[ci]);
                if (it != mem.m_ioRegisters.end()) // PROBE-FR6: unconditionally ensure bit 0x100 is clear in all DMA CHCR regs
                {
                    if ((it->second & 0x100u) != 0u)
                    {
                        it->second &= ~0x100u;
                        mem.m_ioRegisters[kDmaChannels[ci] + 0x20u] = 0u;
                        ++drained;
                    }
                }
                mem.dma_regs[ci].chcr &= ~0x100u;
                mem.dma_regs[ci].qwc = 0u;
            }
            mem.vif1_regs.stat &= ~0x1F000003u;
            if (auto git = mem.m_ioRegisters.find(0x10003020u); git != mem.m_ioRegisters.end())
                git->second &= ~0xC00u;
            rt->drainCompletedDmacHandlers(rdram);
            if (iter < 5u)
                ps2xSafeLog("[fnreplay] dma drained n=%u\n", drained);
        }
    }
    // PROBE-FR6: restore wrapped table functions
    for (size_t i = 0u; i < skipCount; ++i)
    {
        if (skipSlotValid[i])
            g_ps2RecompiledFunctionTable[origSkipSlots[i]] = origSkipFns[i];
    }
    g_fnReplaySuppressDcall = false; // PROBE-FR2
    g_fnReplayStopPc = 0u; // PROBE-FR3
    g_fnReplaySkipCount = 0u; // PROBE-FR5
    g_fnReplayBlocked = false; // PROBE-FR3
    g_fnReplayActive = false; // PROBE-FR2

    if (!outRamPath.empty())
    {
        writeRamDump(outRamPath);
    }

    if (!outRegsPath.empty())
    {
        FILE *ogf = std::fopen(outRegsPath.c_str(), "w");
        if (!ogf)
        {
            ps2xSafeLog("[fnreplay] ERROR: failed to open out_regs '%s'\n", outRegsPath.c_str());
            std::quick_exit(2);
        }
        std::fprintf(ogf, "pc 0x%08X\n", ctx->pc);
        for (int i = 0; i < 32; ++i)
        {
            std::fprintf(ogf, "gpr %d %08X %08X %08X %08X\n", i,
                         static_cast<uint32_t>(_mm_extract_epi32(ctx->r[i], 3)),
                         static_cast<uint32_t>(_mm_extract_epi32(ctx->r[i], 2)),
                         static_cast<uint32_t>(_mm_extract_epi32(ctx->r[i], 1)),
                         static_cast<uint32_t>(_mm_extract_epi32(ctx->r[i], 0)));
        }
        std::fprintf(ogf, "hi 0x%08X 0x%08X 0x%08X 0x%08X\n",
                     static_cast<uint32_t>(ctx->hi1 >> 32), static_cast<uint32_t>(ctx->hi1),
                     static_cast<uint32_t>(ctx->hi >> 32), static_cast<uint32_t>(ctx->hi));
        std::fprintf(ogf, "lo 0x%08X 0x%08X 0x%08X 0x%08X\n",
                     static_cast<uint32_t>(ctx->lo1 >> 32), static_cast<uint32_t>(ctx->lo1),
                     static_cast<uint32_t>(ctx->lo >> 32), static_cast<uint32_t>(ctx->lo));
        std::fprintf(ogf, "fcr31 0x%08X\n", ctx->fcr31);
        for (int i = 0; i < 32; ++i)
        {
            uint32_t bits = 0;
            std::memcpy(&bits, &ctx->f[i], sizeof(bits));
            std::fprintf(ogf, "fpr %d 0x%08x\n", i, bits);
        }
        for (int i = 0; i < 32; ++i)
        {
            __m128i iv = _mm_castps_si128(ctx->vu0_vf[i]);
            std::fprintf(ogf, "vf %d %08X %08X %08X %08X\n", i,
                         static_cast<uint32_t>(_mm_extract_epi32(iv, 3)),
                         static_cast<uint32_t>(_mm_extract_epi32(iv, 2)),
                         static_cast<uint32_t>(_mm_extract_epi32(iv, 1)),
                         static_cast<uint32_t>(_mm_extract_epi32(iv, 0)));
        }
        {
            __m128i iv = _mm_castps_si128(ctx->vu0_acc);
            std::fprintf(ogf, "acc %08X %08X %08X %08X\n",
                         static_cast<uint32_t>(_mm_extract_epi32(iv, 3)),
                         static_cast<uint32_t>(_mm_extract_epi32(iv, 2)),
                         static_cast<uint32_t>(_mm_extract_epi32(iv, 1)),
                         static_cast<uint32_t>(_mm_extract_epi32(iv, 0)));
        }
        std::fprintf(ogf, "done pc=0x%08x\n", ctx->pc);
        std::fclose(ogf);
    }

    ps2xSafeLog("[fnreplay] wrote outputs out_ram=%s out_regs=%s\n", outRamPath.c_str(), outRegsPath.c_str());
    std::fflush(nullptr);
} // PROBE-FR1

void PS2Runtime::run()
{
    if (const char *spec = std::getenv("PS2X_FNREPLAY")) // PROBE-FR1
    {
        ps2xFnReplay(m_memory.getRDRAM(), &m_cpuContext, this, spec);
        if (g_an1) ps2xAn1DumpAll(); // PROBE-AN1c
        std::quick_exit(0);
    } // PROBE-FR1
    if (const char *abDir = std::getenv("PS2X_LEANAB"); abDir && abDir[0] != '\0') // DEV-TP1
    {
        extern void ps2xLeanAbRun(PS2Runtime &);
        ps2xLeanAbRun(*this);
        if (g_an1) ps2xAn1DumpAll();
        std::quick_exit(0);
    } // DEV-TP1
    extern void ps2xLeanInstall(PS2Runtime &); ps2xLeanInstall(*this); // DEV-LEAN3
    m_stopRequested.store(false, std::memory_order_relaxed);
    ps2xDiscordStart(); // FEAT-DRP
    ps2_stubs::resetSifState();
    resetIop();
    ps2_stubs::resetAudioStubState();
    ps2_stubs::resetMpegStubState();
    initializeEeKernelState(m_memory.getRDRAM());
    m_cpuContext.r[4] = _mm_setzero_si128();
    m_cpuContext.r[5] = _mm_setzero_si128();
    m_cpuContext.r[29] = _mm_set_epi64x(0, static_cast<int64_t>(PS2_RAM_SIZE - 0x10u));
    m_debugPc.store(m_cpuContext.pc, std::memory_order_relaxed);
    m_debugRa.store(static_cast<uint32_t>(_mm_extract_epi32(m_cpuContext.r[31], 0)), std::memory_order_relaxed);
    m_debugSp.store(static_cast<uint32_t>(_mm_extract_epi32(m_cpuContext.r[29], 0)), std::memory_order_relaxed);
    m_debugGp.store(static_cast<uint32_t>(_mm_extract_epi32(m_cpuContext.r[28], 0)), std::memory_order_relaxed);

    RUNTIME_LOG("Starting execution at address 0x" << std::hex << m_cpuContext.pc << std::dec);

#if AGRESSIVE_LOGS
    if (!std::getenv("PS2X_ENABLE_CALL_TRACE"))
    {
        ps2_log::log_stream().setstate(std::ios_base::badbit | std::ios_base::failbit);
    }
#endif

    // A blank image to use as a framebuffer
    const bool sdlMode = ps2xSdlActive(); // SDL-FE
    Texture2D frameTex{};                 // SDL-FE
    if (!sdlMode)                         // SDL-FE
    {
        Image blank = GenImageColor(FB_WIDTH, FB_HEIGHT, BLANK);
        frameTex = LoadTextureFromImage(blank);
        UnloadImage(blank);
    }

    ThreadNaming::SetCurrentThreadName("MainLoop"); // PERF-MB
#ifdef _WIN32
    // PERF-LU (PS2X_SCHED=1): process priority + power-throttling opt-out + 1 ms timer resolution, once at start
    static const bool s_schedOn = []() {
        const char *e = std::getenv("PS2X_SCHED");
        const bool on = e && e[0] == '1';
        if (on)
        {
            ps2x_sched_apply(1);
            timeBeginPeriod(1);
            ps2xSafeLog("[sched] ON process\n");
            std::fflush(stderr);
        }
        return on;
    }();
#else
    static const bool s_schedOn = false;
#endif
    std::atomic<bool> gameThreadFinished{false};

    std::thread gameThread([&]()
                           {
        ThreadNaming::SetCurrentThreadName("GameThread");
        if (s_schedOn)
        {
            ps2x_sched_apply(2);
            ps2xSafeLog("[sched] ON GameThread\n");
            std::fflush(stderr);
        }
        // C310: the EE FPU always rounds toward zero; FPU_CVT_W_S/ROUND_W_S use nearbyintf, which follows MXCSR.RC
        {
            // default ON (C316: fixes animation tilt, eye lids); PS2X_EE_RTZ=0 restores round-to-nearest
            const char *rtz = getenv("PS2X_EE_RTZ");
            if (!(rtz && rtz[0] == '0'))
                _mm_setcsr(_mm_getcsr() | 0x6000u);        }
        try
        {
            m_eeScheduler->reset(m_memory.getRDRAM(), m_cpuContext);
            m_eeScheduler->run();
            uint32_t pc = m_debugPc.load(std::memory_order_relaxed);
            RUNTIME_LOG("Game thread returned. PC=0x" << std::hex << pc
                      << " RA=0x" << static_cast<uint32_t>(_mm_extract_epi32(m_cpuContext.r[31], 0)) << std::dec << std::endl);
        }
        catch (const std::exception &e)
        {
            std::cerr << "Error during program execution: " << e.what() << std::endl;
        }
        catch (...)
        {
            std::cerr << "Error during program execution: unknown exception" << std::endl;
        }
        gameThreadFinished.store(true, std::memory_order_release); });

    extern void dumpEeDiagnostics(const EeScheduler *scheduler, uint32_t stuckPc);
    uint64_t tick = 0;
    probe_ae::bhInitStartup();
    if (isVerboseLog()) {
        fprintf(stderr, "=== MAIN THREAD RUN LOOP STARTING ===\n");
        fflush(stderr);
    }
    // FEAT-FT3: in-game frame-time recorder (PS2X_FT=<prefix>)
    struct Ft3Entry { int64_t qpc; int64_t epochMs; uint8_t tag; uint64_t seq; uint64_t kicks; uint8_t phase; float seenGap; float work; float wait; float pres; float draw; float texDecMs; uint32_t texDecN; float b1Ms; float b2Ms; float b3Ms; float b4Ms; float b5Ms; float beginMs; float totalMs; uint64_t pub3d; uint64_t pub2d; uint32_t drawFlags; uint64_t gen3d; uint64_t gen2d; int32_t chosen2d; uint32_t coverFail; }; // PROBE-V3L // PROBE-V3N // PROBE-V3O
    constexpr size_t kFt3Cap = 1u << 20;
    static const char *s_ft3Env = std::getenv("PS2X_FT");
    static const bool s_ft3On = (s_ft3Env && s_ft3Env[0] != '\0');
    uint8_t ft3Tag = 0;
    std::vector<Ft3Entry> ft3Ring;
    std::atomic<uint64_t> ft3WriteCount{0};
    std::mutex ft3Mutex;
    std::condition_variable ft3Cv;
    bool ft3Stop = false;
    std::thread ft3Thread;
    if (s_ft3On)
    {
        ft3Ring.resize(kFt3Cap);
        std::string outPath = std::string(s_ft3Env) + "_presents.csv";
        std::error_code ec;
        std::filesystem::path p(outPath);
        if (!p.parent_path().empty())
            std::filesystem::create_directories(p.parent_path(), ec);
        long long qpcFreq = 0;
#ifdef _WIN32
        QueryPerformanceFrequency(&qpcFreq);
        const unsigned long pid = GetCurrentProcessId();
#else
        qpcFreq = 1000000000LL;
        const unsigned long pid = 0;
#endif
        ft3Thread = std::thread([&ft3Ring, &ft3WriteCount, &ft3Mutex, &ft3Cv, &ft3Stop, outPath, qpcFreq, pid, kFt3Cap]() {
            std::vector<Ft3Entry> snap;
            snap.reserve(4096);
            FILE *fp = std::fopen(outPath.c_str(), "w");
            if (fp)
            {
                std::fprintf(fp, "Application,ProcessID,SwapChainAddress,TimeInSeconds,msBetweenPresents,Tag,EpochMs,Seq,Kicks,Phase,SeenGapMs,WorkMs,WaitMs,PresMs,DrawMs,TexDecMs,TexDecN,B1Ms,B2Ms,B3Ms,B4Ms,B5Ms,BeginMs,TotalMs,Pub3D,Pub2D,DrawFlags,Gen3D,Gen2D,Chosen,CoverFail\n"); // PROBE-V3L // PROBE-V3N // PROBE-V3O
                std::fflush(fp);
            }
            uint64_t flushed = 0;
            int64_t qpc0 = 0;
            int64_t prevQpc = 0;
            const double invFreqSec = (qpcFreq > 0) ? (1.0 / static_cast<double>(qpcFreq)) : 0.0;
            const double invFreqMs = invFreqSec * 1000.0;
            auto flushBatch = [&]() {
                const uint64_t cur = ft3WriteCount.load(std::memory_order_acquire);
                if (cur <= flushed || !fp)
                    return;
                uint64_t start = flushed;
                if (cur - start > kFt3Cap)
                    start = cur - kFt3Cap;
                snap.clear();
                for (uint64_t i = start; i < cur; ++i)
                    snap.push_back(ft3Ring[static_cast<size_t>(i & (kFt3Cap - 1))]);
                for (size_t idx = 0; idx < snap.size(); ++idx)
                {
                    const Ft3Entry &e = snap[idx];
                    if (flushed == 0 && idx == 0)
                    {
                        qpc0 = e.qpc;
                        prevQpc = e.qpc;
                    }
                    const double tSec = static_cast<double>(e.qpc - qpc0) * invFreqSec;
                    const double dtMs = (flushed == 0 && idx == 0) ? 0.0 : static_cast<double>(e.qpc - prevQpc) * invFreqMs;
                    prevQpc = e.qpc;
                    std::fprintf(fp, "ApeEscape3.exe,%lu,0x1,%.6f,%.4f,%u,%lld,%llu,%llu,%u,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%u,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%llu,%llu,%u,%llu,%llu,%d,%u\n", pid, tSec, dtMs, static_cast<unsigned>(e.tag), static_cast<long long>(e.epochMs), static_cast<unsigned long long>(e.seq), static_cast<unsigned long long>(e.kicks), static_cast<unsigned>(e.phase), e.seenGap, e.work, e.wait, e.pres, e.draw, e.texDecMs, static_cast<unsigned>(e.texDecN), e.b1Ms, e.b2Ms, e.b3Ms, e.b4Ms, e.b5Ms, e.beginMs, e.totalMs, static_cast<unsigned long long>(e.pub3d), static_cast<unsigned long long>(e.pub2d), static_cast<unsigned>(e.drawFlags), static_cast<unsigned long long>(e.gen3d), static_cast<unsigned long long>(e.gen2d), static_cast<int>(e.chosen2d), static_cast<unsigned>(e.coverFail)); // PROBE-V3L // PROBE-V3N // PROBE-V3O
                }
                std::fflush(fp);
                flushed = cur;
            };
            for (;;)
            {
                std::unique_lock<std::mutex> lk(ft3Mutex);
                ft3Cv.wait_for(lk, std::chrono::seconds(10), [&]() { return ft3Stop; });
                const bool done = ft3Stop;
                lk.unlock();
                flushBatch();
                if (done)
                    break;
            }
            if (fp)
                std::fclose(fp);
        });
    }
    // PROBE-V3H: helper to compute phase bitmask and append Ft3Entry
    // PROBE-V3I: stage timing helper and ft3Record taking 4 stage timing floats (ms)
    struct Ft3Stages { float seenGap; float work; float wait; float pres; }; // PROBE-V3I
    static int64_t s_ft3PrevSeenQpc = 0; // PROBE-V3I
    auto calcFt3Stages = [&](int64_t tSeen, int64_t tWorkEnd, int64_t tWaitEnd, int64_t tPresEnd) -> Ft3Stages { // PROBE-V3I
        const double qpcFreqD = static_cast<double>(paceQpcFreq());
        const float seenGap = (s_ft3PrevSeenQpc != 0 && qpcFreqD > 0.0) ? static_cast<float>((tSeen - s_ft3PrevSeenQpc) * 1000.0 / qpcFreqD) : 0.0f;
        s_ft3PrevSeenQpc = tSeen;
        const float work = (qpcFreqD > 0.0) ? static_cast<float>((tWorkEnd - tSeen) * 1000.0 / qpcFreqD) : 0.0f;
        const float wait = (qpcFreqD > 0.0) ? static_cast<float>((tWaitEnd - tWorkEnd) * 1000.0 / qpcFreqD) : 0.0f;
        const float pres = (qpcFreqD > 0.0) ? static_cast<float>((tPresEnd - tWaitEnd) * 1000.0 / qpcFreqD) : 0.0f;
        return {seenGap, work, wait, pres};
    };
    auto ft3Record = [&](uint8_t tag, uint64_t seq, uint64_t kicks, float seenGap = 0.0f, float work = 0.0f, float wait = 0.0f, float pres = 0.0f, float draw = 0.0f, float texDecMs = 0.0f, uint32_t texDecN = 0, float b1Ms = 0.0f, float b2Ms = 0.0f, float b3Ms = 0.0f, float b4Ms = 0.0f, float b5Ms = 0.0f, float beginMs = 0.0f, float totalMs = 0.0f, uint64_t pub3d = 0, uint64_t pub2d = 0, uint32_t drawFlags = 0, uint64_t gen3d = 0, uint64_t gen2d = 0, int32_t chosen2d = 0, uint32_t coverFail = 0) { // PROBE-V3L // PROBE-V3N // PROBE-V3O
        if (!s_ft3On)
            return;
        long long qpcNow = 0;
#ifdef _WIN32
        QueryPerformanceCounter(&qpcNow);
#else
        qpcNow = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
#endif
        const int64_t epochMsNow = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        uint8_t phase = 0;
        if (g_ps2xPause.load(std::memory_order_relaxed) != 0)
            phase |= (1u << 0);
        if (g_rdFrameIsFx.load(std::memory_order_relaxed))
            phase |= (1u << 1);
        if (probe_ae::isMovieActive(m_memory.getRDRAM()))
            phase |= (1u << 2);
        const auto nowSteady = std::chrono::steady_clock::now();
        const auto diffMs = std::chrono::duration_cast<std::chrono::milliseconds>(nowSteady - g_lastSceneTransitionTime).count();
        if (diffMs >= 0 && diffMs < 4000)
            phase |= (1u << 3);

        const uint64_t idx = ft3WriteCount.load(std::memory_order_relaxed);
        ft3Ring[static_cast<size_t>(idx & (kFt3Cap - 1))] = Ft3Entry{static_cast<int64_t>(qpcNow), epochMsNow, tag, seq, kicks, phase, seenGap, work, wait, pres, draw, texDecMs, texDecN, b1Ms, b2Ms, b3Ms, b4Ms, b5Ms, beginMs, totalMs, pub3d, pub2d, drawFlags, gen3d, gen2d, chosen2d, coverFail}; // PROBE-V3L // PROBE-V3N // PROBE-V3O
        ft3WriteCount.store(idx + 1, std::memory_order_release);
    };
    while (!isStopRequested() && !gameThreadFinished.load(std::memory_order_acquire))
    {
        tick++;
        if (isVerboseLog() && (tick <= 5 || (tick % 60) == 0))
        {
            fprintf(stderr, "=== TICK %llu ===\n", (unsigned long long)tick);
            fflush(stderr);
        }

        if (isVerboseLog() && ((tick % 60) == 0))
        {
            extern std::string ps2xGetIntcSummary();
            ps2xSafeLog("[run:sec] tick=%llu dma=%llu gif=%llu vif=%llu intc:[%s]\n",
                        (unsigned long long)tick,
                        (unsigned long long)m_memory.dmaStartCount(),
                        (unsigned long long)m_memory.gifCopyCount(),
                        (unsigned long long)m_memory.vifWriteCount(),
                        ps2xGetIntcSummary().c_str());
        }

        if (tick == 300 || tick == 900 || tick == 1500)
        {
            extern void dumpEeDiagnostics(const EeScheduler *scheduler, uint32_t stuckPc);
            const uint32_t curPc = m_debugPc.load(std::memory_order_relaxed);
            dumpEeDiagnostics(m_eeScheduler.get(), curPc);
        }
        if (isVerboseLog() && ((tick % 120) == 0))
        {
            const uint32_t dbgPc = m_debugPc.load(std::memory_order_relaxed);
            const uint32_t dbgRa = m_debugRa.load(std::memory_order_relaxed);
            const uint32_t dbgSp = m_debugSp.load(std::memory_order_relaxed);
            const uint32_t dbgGp = m_debugGp.load(std::memory_order_relaxed);
            const uint64_t curDma = m_memory.dmaStartCount();
            const uint64_t curGif = m_memory.gifCopyCount();
            const uint64_t curGs = m_memory.gsWriteCount();
            const uint64_t curVif = m_memory.vifWriteCount();
            const auto eeSnapshot = m_eeScheduler->snapshot();
            ps2xSafeLog("[run:tick] tick=%llu pc=0x%08x ra=0x%08x sp=0x%08x gp=0x%08x activeThreads=%zu dma=%llu gif=%llu gsw=%llu vif=%llu\n",
                        (unsigned long long)tick, dbgPc, dbgRa, dbgSp, dbgGp, eeSnapshot.threads.size(),
                        (unsigned long long)curDma, (unsigned long long)curGif, (unsigned long long)curGs, (unsigned long long)curVif);

            static std::vector<uint32_t> s_watchAddrs;
            static bool s_watchParsed = false;
            if (!s_watchParsed)
            {
                s_watchParsed = true;
                if (const char *envWatch = std::getenv("PS2X_WATCH"))
                {
                    std::string envStr(envWatch);
                    size_t start = 0;
                    while (start < envStr.size())
                    {
                        size_t comma = envStr.find(',', start);
                        std::string token = envStr.substr(start, (comma == std::string::npos) ? std::string::npos : (comma - start));
                        if (!token.empty())
                        {
                            try {
                                s_watchAddrs.push_back(std::stoul(token, nullptr, 0));
                            } catch (...) {}
                        }
                        if (comma == std::string::npos) break;
                        start = comma + 1;
                    }
                }
            }
            if (!s_watchAddrs.empty())
            {
                uint8_t *rdram = m_memory.getRDRAM();
                std::string watchLine = "[run:watch]";
                char buf[64];
                for (uint32_t addr : s_watchAddrs)
                {
                    if (addr + 4 <= PS2_RAM_SIZE)
                    {
                        uint32_t val32 = *reinterpret_cast<const uint32_t *>(rdram + addr);
                        uint8_t val8 = *reinterpret_cast<const uint8_t *>(rdram + addr);
                        std::snprintf(buf, sizeof(buf), " 0x%08x=0x%08x(u8=0x%02x)", addr, val32, val8);
                        watchLine += buf;
                    }
                }
                watchLine += "\n";
                ps2xSafeLog("%s", watchLine.c_str());
            }


            static uint32_t s_lastPc = 0;
            static int s_consecutiveSamePc = 0;
            static bool s_dumpDone = false;
            const bool inStuckLoop = (dbgPc >= 0x0024FA40u && dbgPc <= 0x0024FA60u) || (dbgPc == 0x0035f4b4u);
            if (inStuckLoop)
            {
                s_consecutiveSamePc++;
                if (s_consecutiveSamePc >= 5 && !s_dumpDone)
                {
                    s_dumpDone = true;
                    if (const char *dumpEnv = std::getenv("PS2X_THREAD_DUMP"))
                    {
                        if (std::strcmp(dumpEnv, "1") == 0)
                        {
                            dumpEeDiagnostics(m_eeScheduler.get(), dbgPc);

                            const GuestThread *th1 = m_eeScheduler->thread(1);
                            if (th1)
                            {
                                const R5900Context &c1 = th1->activeContext();
                                uint32_t s7 = getRegU32(&c1, 23);
                                uint32_t s3 = getRegU32(&c1, 19);
                                uint32_t t6 = getRegU32(&c1, 14);
                                uint32_t t7 = getRegU32(&c1, 15);
                                uint32_t a0 = getRegU32(&c1, 4);
                                uint32_t a1 = getRegU32(&c1, 5);
                                uint32_t v0 = getRegU32(&c1, 2);
                                uint8_t *rdram = m_memory.getRDRAM();
                                std::string stallMsg;
                                char sbuf[256];
                                std::snprintf(sbuf, sizeof(sbuf), "\n[STALL_DIAG] Thread 1 regs: s7=0x%08x s3=0x%08x t6=0x%08x t7=0x%08x a0=0x%08x a1=0x%08x v0=0x%08x\n",
                                             s7, s3, t6, t7, a0, a1, v0);
                                stallMsg += sbuf;
                                if (s7 != 0 && s7 + 0x30 <= PS2_RAM_SIZE)
                                {
                                    uint32_t iterCur = *reinterpret_cast<const uint32_t *>(rdram + s7 + 0x1C);
                                    uint32_t iterEnd = *reinterpret_cast<const uint32_t *>(rdram + s7 + 0x2C);
                                    std::snprintf(sbuf, sizeof(sbuf), "[STALL_DIAG] Container at 0x%08x: iterCur=0x%08x iterEnd=0x%08x (diff=%d)\n",
                                                 s7, iterCur, iterEnd, static_cast<int>(iterEnd - iterCur));
                                    stallMsg += sbuf;
                                }
                                if (s3 != 0 && s3 + 0x64 <= PS2_RAM_SIZE)
                                {
                                    uint32_t taskId = *reinterpret_cast<const uint32_t *>(rdram + s3 + 0x14);
                                    uint32_t state = *reinterpret_cast<const uint32_t *>(rdram + s3 + 0x18);
                                    uint32_t ptr1c = *reinterpret_cast<const uint32_t *>(rdram + s3 + 0x1C);
                                    uint32_t err5c = *reinterpret_cast<const uint32_t *>(rdram + s3 + 0x5C);
                                    std::snprintf(sbuf, sizeof(sbuf), "[STALL_DIAG] Element at 0x%08x: taskId=0x%08x state=%u ptr1c=0x%08x err5c=0x%08x\n",
                                                 s3, taskId, state, ptr1c, err5c);
                                    stallMsg += sbuf;
                                    if (ptr1c != 0 && ptr1c < PS2_RAM_SIZE)
                                    {
                                        const char *str = reinterpret_cast<const char *>(rdram + ptr1c);
                                        std::snprintf(sbuf, sizeof(sbuf), "[STALL_DIAG] Element string at ptr1c: '%.64s'\n", str);
                                        stallMsg += sbuf;
                                    }
                                }
                                constexpr uint32_t kFile3Base = 0x00771798u;
                                if (kFile3Base + 0x40 <= PS2_RAM_SIZE)
                                {
                                    std::snprintf(sbuf, sizeof(sbuf), "[STALL_DIAG] file3 at 0x%08x:\n", kFile3Base);
                                    stallMsg += sbuf;
                                    for (uint32_t i = 0; i < 32; i += 4)
                                    {
                                        uint32_t val = *reinterpret_cast<const uint32_t *>(rdram + kFile3Base + i);
                                        std::snprintf(sbuf, sizeof(sbuf), "  +0x%02x: 0x%08x\n", i, val);
                                        stallMsg += sbuf;
                                    }
                                }
                                ps2xSafeLog("%s", stallMsg.c_str());
                            }
                        }
                    }
                }
            }
            else
            {
                s_lastPc = dbgPc;
                s_consecutiveSamePc = 1;
            }
        }
        // C312: F9 dumps all EE RAM (32 MB) to logs/ram_f9.bin for diffing against a PCSX2 save state
        if (s_ft3On) // FEAT-FT3
        {
            if (IsKeyPressed(KEY_F1)) ft3Tag = 1;
            else if (IsKeyPressed(KEY_F2)) ft3Tag = 2;
            else if (IsKeyPressed(KEY_F3)) ft3Tag = 3;
            else if (IsKeyPressed(KEY_F4)) ft3Tag = 4;
            else if (IsKeyPressed(KEY_F5)) ft3Tag = 5;
            else if (IsKeyPressed(KEY_F6)) ft3Tag = 6;
        }
        if (IsKeyPressed(KEY_F7)) ps2xPadMarker(); // PROBE-MK
        if (IsKeyPressed(KEY_F8)) ps2xDevToggleMcChoice(); // FEAT-DE // FIX-DK
        { // FEAT-DE2: detect game-set MC value and override with pending choice
            const int mcPend = g_mcPendingChoice.load(std::memory_order_relaxed);
            if (mcPend == 0 || mcPend == 1)
            {
                static uint32_t s_mcLastSeen = 0xFFFFFFFFu;
                if (uint8_t *mcRam = m_memory.getRDRAM())
                {
                    uint32_t cur = 0;
                    std::memcpy(&cur, mcRam + 0x00649910u, sizeof(uint32_t));
                    const uint32_t want = static_cast<uint32_t>(mcPend);
                    if ((cur == 0u || cur == 1u) && cur != s_mcLastSeen && cur != want)
                    {
                        std::memcpy(mcRam + 0x00649910u, &want, sizeof(uint32_t));
                        ps2xSafeLog("[mc] applied=%s (game set %u)\n", (want == 0u) ? "boy" : "girl", cur);
                    }
                    std::memcpy(&s_mcLastSeen, mcRam + 0x00649910u, sizeof(uint32_t));
                }
            }
        }
        if (g_an1) // PROBE-AN1
        {
            extern void ps2xAn1Poll(bool f9, bool f10);
            ps2xAn1Poll(IsKeyPressed(KEY_F9), IsKeyPressed(KEY_F10));
        }
        extern std::atomic<int> g_ps2xPause;      // FEAT-PA1
        extern std::atomic<int> g_ps2xStepTokens; // FEAT-PA1
        static const bool s_pauseKeysOn = []() {  // FEAT-PA1
            const char *e = std::getenv("PS2X_PAUSE_KEYS");
            return !(e && e[0] == '0');
        }();
        bool pauseToggled = false; // FEAT-PA1
        if (s_pauseKeysOn) // FEAT-PA1
        {
            if (IsKeyPressed(KEY_F9))
            {
                const int next = (g_ps2xPause.load(std::memory_order_relaxed) == 0) ? 1 : 0;
                g_ps2xPause.store(next, std::memory_order_release);
                if (next == 0)
                    g_ps2xStepTokens.store(0, std::memory_order_release);
                pauseToggled = true;
                ps2xSafeLog("[pause] %s\n", next ? "PAUSED" : "RESUMED");
            }
            if (IsKeyPressed(KEY_F10) && g_ps2xPause.load(std::memory_order_relaxed) != 0)
            {
                g_ps2xStepTokens.fetch_add(1, std::memory_order_acq_rel);
                ps2xSafeLog("[pause] step 1 frame\n");
            }
        }
        else
        {
        if (IsKeyPressed(KEY_F9))
        {
            FILE *rf = std::fopen("logs/ram_f9.bin", "wb");
            if (!rf)
                rf = std::fopen("ram_f9.bin", "wb");
            if (rf)
            {
                std::fwrite(m_memory.getRDRAM(), 1, PS2_RAM_SIZE, rf);
                std::fclose(rf);
                ps2xSafeLog("[ramdump] wrote ram_f9.bin\n");
            }
        }
        // C313: F10 captures 16 snapshots of EE RAM 0x600000..0xD00000 (7 MB each) ~20 ms apart -> logs/ram_seq.bin (to find words that flicker per frame)
        {
            constexpr uint32_t kSeqBase = 0x600000u, kSeqLen = 0x700000u, kSeqCount = 16u;
            static std::vector<uint8_t> s_seqBuf;
            static uint32_t s_seqDone = kSeqCount;
            static std::chrono::steady_clock::time_point s_seqLast;
            const auto seqNow = std::chrono::steady_clock::now();
            if (s_seqDone >= kSeqCount && IsKeyPressed(KEY_F10))
            {
                s_seqBuf.assign(static_cast<size_t>(kSeqLen) * kSeqCount, 0);
                s_seqDone = 0;
                s_seqLast = seqNow - std::chrono::milliseconds(100);
            }
            if (s_seqDone < kSeqCount && std::chrono::duration_cast<std::chrono::milliseconds>(seqNow - s_seqLast).count() >= 20)
            {
                s_seqLast = seqNow;
                std::memcpy(s_seqBuf.data() + static_cast<size_t>(s_seqDone) * kSeqLen, m_memory.getRDRAM() + kSeqBase, kSeqLen);
                if (++s_seqDone == kSeqCount)
                {
                    FILE *sf = std::fopen("logs/ram_seq.bin", "wb");
                    if (!sf)
                        sf = std::fopen("ram_seq.bin", "wb");
                    if (sf)
                    {
                        std::fwrite(s_seqBuf.data(), 1, s_seqBuf.size(), sf);
                        std::fclose(sf);
                        ps2xSafeLog("[ramdump] wrote ram_seq.bin\n");
                    }
                    s_seqBuf.clear();
                    s_seqBuf.shrink_to_fit();
                }
            }
        }
        }
        // Sample real keyboard state from Raylib window thread
        uint16_t activeButtons = 0;
        if (IsKeyDown(KEY_ENTER)) activeButtons |= (1u << 3); // START
        if (IsKeyDown(KEY_RIGHT_SHIFT) || IsKeyDown(KEY_BACKSPACE)) activeButtons |= (1u << 0); // SELECT
        if (IsKeyDown(KEY_X) || IsKeyDown(KEY_K)) activeButtons |= (1u << 14); // CROSS
        if (IsKeyDown(KEY_Z) || IsKeyDown(KEY_L) || IsKeyDown(KEY_SPACE)) activeButtons |= (1u << 13); // CIRCLE
        if (IsKeyDown(KEY_A) || IsKeyDown(KEY_J)) activeButtons |= (1u << 15); // SQUARE
        if (IsKeyDown(KEY_S) || IsKeyDown(KEY_I)) activeButtons |= (1u << 12); // TRIANGLE
        if (IsKeyDown(KEY_UP)) activeButtons |= (1u << 4); // UP
        if (IsKeyDown(KEY_RIGHT)) activeButtons |= (1u << 5); // RIGHT
        if (IsKeyDown(KEY_DOWN)) activeButtons |= (1u << 6); // DOWN
        if (IsKeyDown(KEY_LEFT)) activeButtons |= (1u << 7); // LEFT
        if (IsKeyDown(KEY_Q)) activeButtons |= (1u << 10); // L1
        if (IsKeyDown(KEY_W)) activeButtons |= (1u << 8); // L2
        if (IsKeyDown(KEY_E)) activeButtons |= (1u << 11); // R1
        if (IsKeyDown(KEY_R)) activeButtons |= (1u << 9); // R2
        g_hostPadButtons.store(activeButtons, std::memory_order_release);

        extern std::atomic<uint64_t> g_gsFrameKicks;
        extern std::atomic<uint64_t> g_hostPresentSeq;
        static uint64_t s_gtPresentWaitNs = 0; // PROBE-GT
        static uint64_t s_lastPresentedGsKicks = std::numeric_limits<uint64_t>::max();
        static uint64_t s_lastPresentedSeq = std::numeric_limits<uint64_t>::max();
        static auto s_lastPresentTime = std::chrono::steady_clock::now();
        static uint32_t s_fpsCounter = 0;
        static auto s_lastFpsLogTime = std::chrono::steady_clock::now();

        const uint64_t currentGsKicks = g_gsFrameKicks.load(std::memory_order_acquire);
        const uint64_t currentPresentSeq = g_hostPresentSeq.load(std::memory_order_acquire);
        const auto now = std::chrono::steady_clock::now();
        const auto timeSinceLastPresent = std::chrono::duration_cast<std::chrono::milliseconds>(now - s_lastPresentTime).count();
        const bool vblankLatchOn = isVblankLatchEnabled();
        constexpr int64_t kIdleRepresentMs = 250; // PERF-IR2: re-present an unchanged frame only every 250 ms (was 33 ms: ~25 redundant sync+de-swizzle presents/s at the title, kd)
        const bool hasNewFrame = vblankLatchOn ? (currentPresentSeq != s_lastPresentedSeq) : (currentGsKicks != s_lastPresentedGsKicks); // FIX-PACE1
        const int64_t tSeen = paceQpcNow(); // PROBE-V3I
        extern bool ps2xLevelHoldActive(); // FEAT-T104
        extern float ps2xLevelHoldOverlayAlpha(); // FEAT-T108
        extern void ps2xLevelHoldTick(bool hasNewGuestFrame, bool enhanceOn); // FEAT-T104
        const bool levelHoldNow = ps2xLevelHoldActive(); // FEAT-T104
        const float holdAlphaNow = ps2xLevelHoldOverlayAlpha(); // FEAT-T108
        // FEAT-LS2: keep the window moving under the loading screen while the game gives no new frame.
        ps2xLoadScreenGapClock(hasNewFrame);         // FEAT-LS4: logs long pauses between game frames
        const bool loadOn = ps2xLoadScreenActive(); // one atomic read when there is no loading screen
        int loadPresent = 0;
        if (loadOn && !hasNewFrame && !pauseToggled && ps2xSdlActive() && m_debugUiInitialized && m_debugUiDrawCallback)
            loadPresent = ps2xLoadScreenPresentKind();
        bool loadCoverOnly = false; // present the cover alone, without the game drawing branches
#if defined(PS2X_HAS_SDL3)
        loadCoverOnly = loadPresent == 1 && rdgfx_vk::active();
#endif
        const bool shouldPresent = pauseToggled || hasNewFrame || levelHoldNow || (holdAlphaNow > 0.001f && holdAlphaNow < 0.999f) || (timeSinceLastPresent >= kIdleRepresentMs) || (loadPresent == 2 && timeSinceLastPresent >= 15); // FEAT-PA1 // FIX-PACE1 // FEAT-T104 // FEAT-T108 // FEAT-LS2
        static int64_t s_lateIdleTicks = 0; // PROBE-T91
        static int64_t s_lateLatchTicks = 0; // PROBE-T91
        static int64_t s_lateUiTicks = 0; // PROBE-T91

        if (loadCoverOnly && timeSinceLastPresent >= 15) // FEAT-LS2: no pacing or frame-generation state is touched
        {
#if defined(PS2X_HAS_SDL3)
            rdgfx_vk::beginFrame();
            rdgfx::clearScreenBuffers(0.0f, 0.0f, 0.0f, 1.0f);
            m_debugUiDrawCallback(*this, m_debugUiUserData);
            rdgfx_vk::endFrame();
            ps2xSdlForcePoll();
#endif
            s_lastPresentTime = now;
        }
        else if (shouldPresent && !loadCoverOnly) // FEAT-LS2
        {
            if (ps2xEnhanceOn() || ps2xFramegenWanted()) // FEAT-ENH3 FEAT-FSR2
            {
                ps2xEnhanceProfileTick(m_memory.getRDRAM()); // FEAT-ENH3
                ps2xSceneryTick(m_memory.getRDRAM()); // FEAT-SCN1
            }
            ps2xLevelHoldTick(hasNewFrame, ps2xEnhanceOn()); // FEAT-T104
#if defined(PS2X_HAS_SDL3)
            extern void ps2xLevelHoldVkCheckCapture(); // FEAT-T108
            ps2xLevelHoldVkCheckCapture();
#endif
            // PERF-MB: delivered-frame cadence ([ft] line every 5 s). A locked 60 means p99 well under 16.7 ms and no interval over 20 ms.
            if (currentPresentSeq != s_lastPresentedSeq)
            {
                cadOnPresent(now); // PROBE-T85
                if (ps2_gt_enabled() && s_lastPresentedSeq != std::numeric_limits<uint64_t>::max() && currentPresentSeq > s_lastPresentedSeq + 1u) // PROBE-GT
                    ps2_gt_count(3, currentPresentSeq - s_lastPresentedSeq - 1u);
                static std::vector<float> s_ft;
                static auto s_ftPrev = now;
                static auto s_ftLog = now;
                static uint32_t s_ftOver17 = 0, s_ftOver20 = 0, s_ftOver34 = 0;
                const float ms = std::chrono::duration<float, std::milli>(now - s_ftPrev).count();
                if (g_ps2Ft2On) ps2_ft2_ev(13, currentPresentSeq); // PROBE-FT2: PRESENT
                s_ftPrev = now;
                if (ms < 1000.0f)
                {
                    s_ft.push_back(ms);
                    s_ftOver17 += ms > 16.7f;
                    s_ftOver20 += ms > 20.0f;
                    s_ftOver34 += ms > 33.4f;
                }
                if (std::chrono::duration_cast<std::chrono::milliseconds>(now - s_ftLog).count() >= 5000 && !s_ft.empty())
                {
                    std::vector<float> v(s_ft);
                    std::sort(v.begin(), v.end());
                    const auto at = [&](double q) { return v[std::min<size_t>(v.size() - 1, static_cast<size_t>(q * static_cast<double>(v.size())))]; };
                    ps2xSafeLog("[ft] n=%zu p50=%.1f p95=%.1f p99=%.1f max=%.1f ms | over16.7=%u over20=%u over33.4=%u\n", v.size(), at(0.50), at(0.95), at(0.99), v.back(),
                                s_ftOver17, s_ftOver20, s_ftOver34);
                    s_ft.clear();
                    s_ftOver17 = s_ftOver20 = s_ftOver34 = 0;
                    s_ftLog = now;
                }
            }
            s_lastPresentedGsKicks = currentGsKicks;
            s_lastPresentedSeq = currentPresentSeq;
            s_lastPresentTime = now;
            s_fpsCounter++;
            if (loadOn && hasNewFrame)
                ps2xLoadScreenNoteFrame(); // FEAT-LS2
            if (g_trackedCurVtable.load(std::memory_order_relaxed) == 0x006adfa8u)
            {
                g_movieSceneFrames.fetch_add(1, std::memory_order_relaxed);
            }

            const auto presT0 = std::chrono::steady_clock::now();
            const int64_t presT0Qpc = (isPaceLogEnabled() || isPaceEnabled()) ? paceQpcNow() : 0; // FIX-PACE1
            const bool pace2On = isPace2Enabled(); // PROBE-PACE2
            int64_t pace2A = 0, pace2C = 0, pace2C1 = 0; // PROBE-PACE2
            const int64_t pace2AStart = pace2On ? presT0Qpc : 0; // PROBE-PACE2
            uint32_t presentWidth = FB_WIDTH;
            uint32_t presentHeight = DEFAULT_DISPLAY_HEIGHT;
            bool rdClassic = false; // FEAT-RD18
            bool rdFx = false; // PROBE-FXC2
            if (ps2xRdTakeoverOn()) // FEAT-RD12: skip UploadFrame / GS readback
            {
                if (!vblankLatchOn)
                {
                    static uint64_t s_takeoverLastTick = std::numeric_limits<uint64_t>::max();
                    const uint64_t curTick = eeScheduler().currentVSyncTick();
                    if (curTick != s_takeoverLastTick)
                    {
                        Pace2Scope lateLatchScope(s_lateLatchTicks, pace2On && ps2xSdlActive()); // PROBE-T91
                        gs().latchHostPresentationFrame();
                        s_takeoverLastTick = curTick;
                    }
                }
                rdClassic = g_rdFrameIsClassic.load(std::memory_order_acquire); // FEAT-RD18
                rdFx = rdClassic && g_rdFrameIsFx.load(std::memory_order_acquire); // PROBE-FXC2
                if (rdClassic) // FEAT-RD18: classic fallback for non-geometry frames
                {
                    UploadFrame(frameTex, this, presentWidth, presentHeight, tick, true);
                }
                else
                {
                    ps2xRdGetPresentSize(presentWidth, presentHeight);
                    if (presentWidth == 0u) presentWidth = 640u;
                    if (presentHeight == 0u) presentHeight = 448u;
                }
            }
            else
            {
                UploadFrame(frameTex, this, presentWidth, presentHeight, tick);
                if (ps2xRdActive()) // FEAT-RD8 // FEAT-RD49
                    ps2xRdSetPresentSize(presentWidth, presentHeight);
            }

            std::chrono::steady_clock::time_point gtEd0{}; // SDL-FE
            if (!ps2xSdlActive())                         // SDL-FE
            {
                BeginDrawing();
            ClearBackground(BLACK);
            const float srcWidth = static_cast<float>(std::max<uint32_t>(1u, presentWidth));
            const float srcHeight = static_cast<float>(std::max<uint32_t>(1u, presentHeight));
            const float screenWidth = static_cast<float>(GetScreenWidth());
            const float screenHeight = static_cast<float>(GetScreenHeight());
            // PS2X_ASPECT=16:9 | 4:3 | fill | native: shape of the displayed box. Default 4:3: the console stretches its
            // 512x448 / 640x448 frame over the whole 4:3 screen (non-square pixels), as PCSX2 does.
            static const float s_aspect = []() {
                const char *a = getenv("PS2X_ASPECT");
                if (!a || !*a) return 4.0f / 3.0f;
                if (!std::strcmp(a, "native")) return 0.0f;
                if (!std::strcmp(a, "16:9")) return 16.0f / 9.0f;
                if (!std::strcmp(a, "16:10")) return 1.6f;
                if (!std::strcmp(a, "4:3")) return 4.0f / 3.0f;
                if (!std::strcmp(a, "fill")) return -1.0f;
                return 0.0f;
            }();
            static const float s_aspectMax = []() { // FIX-R6
                const char *a = getenv("PS2X_ASPECT_MAX"); // FIX-R6
                if (!a || !*a) return 21.0f / 9.0f; // FIX-R6
                if (!std::strcmp(a, "21:9")) return 21.0f / 9.0f; // FIX-R6
                if (!std::strcmp(a, "32:9")) return 32.0f / 9.0f; // FIX-R6
                if (!std::strcmp(a, "16:9")) return 16.0f / 9.0f; // FIX-R6
                if (!std::strcmp(a, "16:10")) return 1.6f; // FIX-R6
                if (!std::strcmp(a, "4:3")) return 4.0f / 3.0f; // FIX-R6
                if (!std::strcmp(a, "none") || !std::strcmp(a, "NONE")) return 0.0f; // FIX-R6
                const char *colon = std::strchr(a, ':'); // FIX-R6
                if (colon) { // FIX-R6
                    float num = std::strtof(a, nullptr); // FIX-R6
                    float den = std::strtof(colon + 1, nullptr); // FIX-R6
                    if (num > 0.0f && den > 0.0f) return num / den; // FIX-R6
                } // FIX-R6
                char *end = nullptr; // FIX-R6
                float v = std::strtof(a, &end); // FIX-R6
                if (end != a && v > 0.0f) return v; // FIX-R6
                return 21.0f / 9.0f; // FIX-R6
            }(); // FIX-R6
            float dstWidth, dstHeight;
            extern float g_rdAspectK; // FEAT-RD16
            if (s_aspect > 0.0f || s_aspect < 0.0f)
            {
                const float winAspect = (screenHeight > 0.0f) ? (screenWidth / screenHeight) : (4.0f / 3.0f);
                const float k = winAspect / (4.0f / 3.0f);
                float boxAspect = (s_aspect > 0.0f) ? s_aspect : winAspect;
                if (s_aspect < 0.0f && ps2xRdTakeoverOn()) // FEAT-RD16
                {
                    if (s_aspectMax > 0.0f && winAspect > s_aspectMax) // FIX-R6
                    {
                        boxAspect = s_aspectMax; // FIX-R6
                        g_rdAspectK = s_aspectMax / (4.0f / 3.0f); // FIX-R6
                        static bool s_aspectCapLogged = false; // FIX-R6
                        if (!s_aspectCapLogged) // FIX-R6
                        {
                            s_aspectCapLogged = true; // FIX-R6
                            ps2xSafeLog("[aspect] fill capped at %.2f (window %.2f)\n", s_aspectMax, winAspect); // FIX-R6
                        }
                    }
                    else if (k >= 1.0f)
                    {
                        boxAspect = winAspect;
                        g_rdAspectK = k;
                    }
                    else
                    {
                        boxAspect = 4.0f / 3.0f;
                        g_rdAspectK = 1.0f;
                    }
                    static bool s_aspectLogged = false;
                    if (!s_aspectLogged)
                    {
                        s_aspectLogged = true;
                        ps2xSafeLog("[aspect] fill k=%.3f\n", k);
                    }
                }
                else
                {
                    g_rdAspectK = 1.0f;
                }
                dstWidth = std::min(screenWidth, screenHeight * boxAspect);
                dstHeight = dstWidth / boxAspect;
            }
            else
            {
                g_rdAspectK = 1.0f; // FEAT-RD16
                const float scale = std::min(screenWidth / srcWidth, screenHeight / srcHeight);
                dstWidth = srcWidth * scale;
                dstHeight = srcHeight * scale;
            }
            const Rectangle srcRect{0.0f, 0.0f, srcWidth, srcHeight};
            const Rectangle dstRect{
                (screenWidth - dstWidth) * 0.5f,
                (screenHeight - dstHeight) * 0.5f,
                dstWidth,
                dstHeight};
            static bool s_rdShow = true; // FEAT-RD1
            if (ps2xRdActive() && IsKeyPressed(KEY_F11)) // FEAT-RD1 // FEAT-RD49
                s_rdShow = !s_rdShow;
            char rd35Path = 'd'; // PROBE-RD35
            const bool rd35Upload = rdClassic || !ps2xRdTakeoverOn(); // UploadFrame ran this frame
            if (ps2xRdActive() && (s_rdShow || ps2xRdTakeoverOn()) && !rdClassic) // FEAT-RD1 // FEAT-RD12 // FEAT-RD18 // FEAT-RD49
            {
                rlClearScreenBuffers();
                if (pace2On) pace2A = paceQpcNow() - pace2AStart; // PROBE-PACE2
                if (!ps2xRdDraw(dstRect.x, dstRect.y, dstRect.width, dstRect.height))
                {
                    DrawTexturePro(frameTex, srcRect, dstRect, Vector2{0.0f, 0.0f}, 0.0f, WHITE);
                    rd35Path = 'b'; // PROBE-RD35
                }
                else
                    rd35Path = 'a'; // PROBE-RD35
            }
            else
            {
                if (pace2On) pace2A = paceQpcNow() - pace2AStart; // PROBE-PACE2
                DrawTexturePro(frameTex, srcRect, dstRect, Vector2{0.0f, 0.0f}, 0.0f, WHITE);
                rd35Path = rdClassic ? 'c' : 'd'; // PROBE-RD35
            }
            { // PROBE-PACE2
                Pace2Scope pace2CScope(pace2C, pace2On); // PROBE-PACE2
                static const bool s_rdBlackProbe = []() { // FIX-PACE3
                    const char *e = std::getenv("PS2X_RD_BLACKPROBE");
                    return e && e[0] == '1';
                }();
                if (s_rdBlackProbe && ps2xRdActive()) // FIX-PACE3 // PROBE-RD35 // FEAT-RD49
                {
                    Pace2Scope pace2C1Scope(pace2C1, pace2On); // PROBE-PACE2
                    extern void ps2xRd35Describe(char *buf, size_t cap);
                    static uint32_t s_rb35Frames = 0u, s_rb35Black = 0u, s_rb35A = 0u, s_rb35B = 0u, s_rb35C = 0u, s_rb35Detail = 0u;
                    static auto s_rb35Last = std::chrono::steady_clock::now();
                    rlDrawRenderBatchActive();
                    ++s_rb35Frames;
                    if (rd35Path == 'a') ++s_rb35A; else if (rd35Path == 'b') ++s_rb35B; else if (rd35Path == 'c') ++s_rb35C;
                    unsigned sum = 0u;
                    unsigned maxv = 0u;
                    for (int gy = 0; gy < 8; ++gy)
                        for (int gx = 0; gx < 8; ++gx)
                        {
                            unsigned char px[4] = {0, 0, 0, 0};
                            const int sx = static_cast<int>(dstRect.x + dstRect.width * ((static_cast<float>(gx) + 0.5f) / 8.0f));
                            const int sy = static_cast<int>(screenHeight - (dstRect.y + dstRect.height * ((static_cast<float>(gy) + 0.5f) / 8.0f)));
                            glReadPixels(sx, sy, 1, 1, 0x1908u, 0x1401u, px);
                            sum += px[0] + px[1] + px[2];
                            maxv = std::max<unsigned>(maxv, std::max<unsigned>(px[0], std::max<unsigned>(px[1], px[2])));
                        }
                    if (maxv < 12u)
                    {
                        ++s_rb35Black;
                        if (s_rb35Frames > 600u && s_rb35Detail < 8u)
                        {
                            ++s_rb35Detail;
                            char d[1024];
                            ps2xRd35Describe(d, sizeof(d));
                            ps2xSafeLog("[rdblack] #%u path=%c uploadFrame=%d classic=%d takeover=%d sum=%u max=%u frame=%u %s\n", s_rb35Black, rd35Path,
                                        rd35Upload ? 1 : 0, rdClassic ? 1 : 0, ps2xRdTakeoverOn() ? 1 : 0, sum, maxv, s_rb35Frames, d);
                        }
                    }
                    const auto nowRb = std::chrono::steady_clock::now();
                    if (std::chrono::duration_cast<std::chrono::milliseconds>(nowRb - s_rb35Last).count() >= 5000)
                    {
                        s_rb35Last = nowRb;
                        ps2xSafeLog("[rdblack] frames=%u black=%u pathA=%u pathB=%u pathC=%u\n", s_rb35Frames, s_rb35Black, s_rb35A, s_rb35B, s_rb35C);
                    }
                }
                if (m_debugUiInitialized && m_debugUiDrawCallback)
                {
                    m_debugUiDrawCallback(*this, m_debugUiUserData);
                }
                if (g_ps2xPause.load(std::memory_order_relaxed) != 0) // FEAT-PA1
                {
                    DrawRectangle(8, 8, 220, 28, Color{0, 0, 0, 180});
                    DrawText("PAUSED (F10 = step)", 16, 14, 16, YELLOW);
                }
            } // PROBE-PACE2
            // FIX-PACE1 / FIX-PACE4: swap-time frame pacing + real swap-interval telemetry
            const bool paceOn = isPaceEnabled();
            const bool paceLogOn = isPaceLogEnabled();
            const bool isPaused = (g_ps2xPause.load(std::memory_order_relaxed) != 0);
            const bool skipPace = isPaused || !IsWindowFocused() || IsWindowMinimized(); // FIX-PACE4
            static int64_t s_nextSwapQpc = 0;
            static int64_t s_prevSwapStampQpc = 0;
            static int64_t s_paceLogLastQpc = 0;
            static std::vector<double> s_paceSwapMs;
            static std::vector<double> s_paceDrawMs;
            static double s_paceWaitSumMs = 0.0;
            static uint32_t s_paceWaitCount = 0;
            static uint32_t s_paceResyncs = 0;
            static uint32_t s_paceLate2ms = 0;
            const int64_t qpcFreq = (paceOn || paceLogOn) ? paceQpcFreq() : 0;
            const int64_t periodTicks = paceOn ? static_cast<int64_t>(std::llround(static_cast<double>(qpcFreq) / getPaceHz())) : 0;
            const int64_t minAdvanceTicks = paceOn ? static_cast<int64_t>(std::llround(0.7 * static_cast<double>(qpcFreq) / getPaceHz())) : 0;
            int64_t prevNextSwapQpc = 0;
            bool resyncedThisFrame = false;
            double waitMsThisFrame = 0.0;
            if (paceOn && !skipPace && hasNewFrame) // FIX-PACE4
            {
                const bool paceNowait = isPaceNowaitEnabled(); // PROBE-PACE5
                const bool paceYield = isPaceYieldEnabled(); // PROBE-PACE5
                bool didWait = false; // PROBE-PACE5
                rlDrawRenderBatchActive();
                int64_t nowQpc = paceQpcNow();
                if (s_nextSwapQpc == 0)
                {
                    s_nextSwapQpc = nowQpc;
                }
                else if (nowQpc > s_nextSwapQpc + periodTicks)
                {
                    s_nextSwapQpc = nowQpc;
                    ++s_paceResyncs;
                    resyncedThisFrame = true;
                }
                else if (nowQpc < s_nextSwapQpc)
                {
                    if ((s_nextSwapQpc - nowQpc) > periodTicks) // FIX-PACE4: never block longer than one period
                        s_nextSwapQpc = nowQpc + periodTicks;
                    if (!paceNowait) // PROBE-PACE5
                    {
                        didWait = true; // PROBE-PACE5
                        const int64_t waitStartQpc = nowQpc;
                        const int64_t coarseMarginTicks = qpcFreq / 1000;
                        const int64_t coarseTargetQpc = s_nextSwapQpc - coarseMarginTicks;
                        if (nowQpc < coarseTargetQpc)
                        {
#ifdef _WIN32
                            static void *s_hiResTimer = []() -> void * {
                                void *h = CreateWaitableTimerExW(nullptr, nullptr, 0x2u, 0x1F0003u);
                                if (!h)
                                    timeBeginPeriod(1);
                                return h;
                            }();
                            if (s_hiResTimer)
                            {
                                const double remSec = static_cast<double>(coarseTargetQpc - nowQpc) / static_cast<double>(qpcFreq);
                                long long due100ns = -static_cast<long long>(remSec * 10000000.0);
                                const unsigned long maxWaitMs = static_cast<unsigned long>((periodTicks * 1000LL) / qpcFreq) + 2ul; // FIX-PACE4
                                if (due100ns < 0 && SetWaitableTimer(s_hiResTimer, &due100ns, 0, nullptr, nullptr, 0))
                                    WaitForSingleObject(s_hiResTimer, maxWaitMs); // FIX-PACE4
                            }
                            else
                            {
                                const unsigned long ms = static_cast<unsigned long>((coarseTargetQpc - nowQpc) * 1000LL / qpcFreq);
                                if (ms > 0)
                                    Sleep(ms);
                            }
#else
                            const auto targetTp = std::chrono::steady_clock::time_point(std::chrono::nanoseconds(coarseTargetQpc));
                            std::this_thread::sleep_until(targetTp);
#endif
                        }
                        while (paceQpcNow() < s_nextSwapQpc && (paceQpcNow() - waitStartQpc) < periodTicks) // FIX-PACE4
                        {
#if defined(_WIN32) || defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
                            _mm_pause();
#else
                            std::this_thread::yield();
#endif
                        }
                        const int64_t waitEndQpc = paceQpcNow(); // PROBE-T91
                s_sdlLateActWaitTicks = waitEndQpc - waitStartQpc; // PROBE-T91
                waitMsThisFrame = static_cast<double>(waitEndQpc - waitStartQpc) * 1000.0 / static_cast<double>(qpcFreq);
                    }
                }
                if (paceYield && !didWait) // PROBE-PACE5
                {
#ifdef _WIN32
                    Sleep(1);
#else
                    std::this_thread::yield();
#endif
                }
                prevNextSwapQpc = s_nextSwapQpc;
            }
            if (paceLogOn)
            {
                static std::array<std::vector<double>, 9> s_pace2Ms; // PROBE-PACE2
                if (pace2On) // PROBE-PACE2
                {
                    int64_t b[6] = {};
                    ps2xRdPace2Take(b);
                    const int64_t bSum = b[1] + b[2] + b[3] + b[4] + b[5];
                    const int64_t b6 = (b[0] > bSum) ? (b[0] - bSum) : 0;
                    const double toMs = 1000.0 / static_cast<double>(qpcFreq);
                    const int64_t ticks[9] = {pace2A, b[1], b[2], b[3], b[4], b[5], b6, pace2C, pace2C1};
                    for (size_t i = 0; i < 9; ++i)
                        s_pace2Ms[i].push_back(static_cast<double>(ticks[i]) * toMs);
                }
                const int64_t swapStampQpc = paceQpcNow();
                if (s_paceLogLastQpc == 0)
                    s_paceLogLastQpc = swapStampQpc;
                if (s_prevSwapStampQpc != 0)
                {
                    const int64_t diffTicks = swapStampQpc - s_prevSwapStampQpc;
                    if (diffTicks > 0 && diffTicks <= qpcFreq)
                        s_paceSwapMs.push_back(static_cast<double>(diffTicks) * 1000.0 / static_cast<double>(qpcFreq));
                }
                s_prevSwapStampQpc = swapStampQpc;
                const double drawMs = static_cast<double>(swapStampQpc - presT0Qpc) * 1000.0 / static_cast<double>(qpcFreq) - waitMsThisFrame;
                s_paceDrawMs.push_back(drawMs > 0.0 ? drawMs : 0.0);
                s_paceWaitSumMs += waitMsThisFrame;
                ++s_paceWaitCount;
                if (paceOn && !skipPace && hasNewFrame && !resyncedThisFrame && prevNextSwapQpc != 0) // FIX-PACE4
                {
                    const int64_t lateTicks = swapStampQpc - prevNextSwapQpc;
                    if (lateTicks > (2 * qpcFreq / 1000))
                        ++s_paceLate2ms;
                }
                if ((swapStampQpc - s_paceLogLastQpc) >= (5 * qpcFreq) && !s_paceSwapMs.empty())
                {
                    std::vector<double> sv(s_paceSwapMs);
                    std::sort(sv.begin(), sv.end());
                    const auto sat = [&](double q) { return sv[std::min<size_t>(sv.size() - 1, static_cast<size_t>(q * static_cast<double>(sv.size())))]; };
                    double sum = 0.0;
                    for (double x : sv) sum += x;
                    const double mean = sum / static_cast<double>(sv.size());
                    double var = 0.0;
                    for (double x : sv) { const double d = x - mean; var += d * d; }
                    const double stdev = std::sqrt(var / static_cast<double>(sv.size()));
                    std::vector<double> dv(s_paceDrawMs);
                    std::sort(dv.begin(), dv.end());
                    const auto dat = [&](double q) { return dv[std::min<size_t>(dv.size() - 1, static_cast<size_t>(q * static_cast<double>(dv.size())))]; };
                    const double waitAvg = s_paceWaitCount ? (s_paceWaitSumMs / static_cast<double>(s_paceWaitCount)) : 0.0;
                    ps2xSafeLog("[pace] n=%u swap p50=%.2f p95=%.2f p99=%.2f max=%.2f ms stdev=%.2f | draw p50=%.2f p95=%.2f max=%.2f | waitAvg=%.2f resyncs=%u late>2ms=%u pace=%d\n",
                                static_cast<unsigned>(sv.size()), sat(0.50), sat(0.95), sat(0.99), sv.back(), stdev,
                                dat(0.50), dat(0.95), dv.back(), waitAvg, s_paceResyncs, s_paceLate2ms, paceOn ? 1 : 0);
                    if (pace2On && !s_pace2Ms[0].empty()) // PROBE-PACE2
                    {
                        double p50[9] = {}, p95[9] = {};
                        for (size_t i = 0; i < 9; ++i)
                        {
                            std::sort(s_pace2Ms[i].begin(), s_pace2Ms[i].end());
                            const size_t n = s_pace2Ms[i].size();
                            p50[i] = s_pace2Ms[i][std::min<size_t>(n - 1, static_cast<size_t>(0.50 * static_cast<double>(n)))];
                            p95[i] = s_pace2Ms[i][std::min<size_t>(n - 1, static_cast<size_t>(0.95 * static_cast<double>(n)))];
                            s_pace2Ms[i].clear();
                        }
                        ps2xSafeLog("[pace2] A=%.2f/%.2f B1=%.2f/%.2f B2=%.2f/%.2f B3=%.2f/%.2f B4=%.2f/%.2f B5=%.2f/%.2f B6=%.2f/%.2f C=%.2f/%.2f C1=%.2f/%.2f (p50/p95 ms)\n",
                                    p50[0], p95[0], p50[1], p95[1], p50[2], p95[2], p50[3], p95[3],
                                    p50[4], p95[4], p50[5], p95[5], p50[6], p95[6], p50[7], p95[7], p50[8], p95[8]);
                    }
                    s_paceSwapMs.clear();
                    s_paceDrawMs.clear();
                    s_paceWaitSumMs = 0.0;
                    s_paceWaitCount = 0;
                    s_paceResyncs = 0;
                    s_paceLate2ms = 0;
                    s_paceLogLastQpc = swapStampQpc;
                }
            }
                gtEd0 = ps2_gt_enabled() ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{}; // PROBE-GT // SDL-FE
                EndDrawing();
                if (paceOn) // FIX-PACE1
                {
                    if (!skipPace && hasNewFrame) // FIX-PACE4
                    {
                        const int64_t afterSwapQpc = paceQpcNow();
                        const int64_t cand1 = prevNextSwapQpc + periodTicks;
                        const int64_t cand2 = afterSwapQpc + minAdvanceTicks;
                        s_nextSwapQpc = (cand1 > cand2) ? cand1 : cand2;
                    }
                    else
                    {
                        s_nextSwapQpc = 0;
                    }
                }
                ft3Record(ft3Tag, currentPresentSeq, currentGsKicks); // PROBE-V3H
            }
            else // SDL-FE
            {
#if defined(PS2X_HAS_SDL3) // RDG3
                if (rdgfx_vk::active() && ps2xRdTakeoverOn() && !rdClassic) // RDG3
                {
                    const int64_t tDraw0 = paceQpcNow(); // PROBE-V3J
                    rdgfx_vk::beginFrame(); // RDG3
                    rdgfx::clearScreenBuffers(0.0f, 0.0f, 0.0f, 1.0f); // RDG3
                    const int64_t tBegin1 = paceQpcNow(); // PROBE-V3L
                    int rw = 0, rh = 0; // RDG3
                    rdgfx::getBackbufferSize(rw, rh); // RDG3
                    const float srcWidth = static_cast<float>(std::max<uint32_t>(1u, presentWidth)); // RDG3
                    const float srcHeight = static_cast<float>(std::max<uint32_t>(1u, presentHeight)); // RDG3
                    const float screenWidth = static_cast<float>(rw); // RDG3
                    const float screenHeight = static_cast<float>(rh); // RDG3
                    // FIX-P1: live graphics settings getters
                    extern int ps2xGfxGetAspectMode(); // FIX-P1
                    extern float ps2xGfxGetAspectMax(); // FIX-P1
                    const int s_aspectMode = ps2xGfxGetAspectMode(); // FIX-P1
                    float s_aspect = 4.0f / 3.0f; // FIX-P1
                    switch (s_aspectMode) // FIX-P1
                    {
                        case 0: s_aspect = 4.0f / 3.0f; break; // 4:3
                        case 1: s_aspect = -1.0f; break;       // fill
                        case 2: s_aspect = 16.0f / 9.0f; break;// 16:9
                        case 3: s_aspect = 1.6f; break;        // 16:10
                        case 4: s_aspect = 0.0f; break;        // native
                        default: s_aspect = 4.0f / 3.0f; break;
                    }
                    const float s_aspectMax = ps2xGfxGetAspectMax(); // FIX-P1
                    static float s_lastAspectLogged = 999.0f; // FIX-P1
                    static float s_lastCapLogged = -999.0f;   // FIX-P1
                    static float s_lastLoggedK = -999.0f;     // FIX-P1
                    if (s_lastAspectLogged != s_aspect)       // FIX-P1
                    {
                        s_lastAspectLogged = s_aspect;        // FIX-P1
                        s_lastCapLogged = -999.0f;            // FIX-P1
                        s_lastLoggedK = -999.0f;              // FIX-P1
                    }
                    float dstWidth, dstHeight; // RDG3
                    extern float g_rdAspectK; // RDG3
                    if (s_aspect > 0.0f || s_aspect < 0.0f) // RDG3
                    {
                        const float winAspect = (screenHeight > 0.0f) ? (screenWidth / screenHeight) : (4.0f / 3.0f);
                        const float k = winAspect / (4.0f / 3.0f);
                        float boxAspect = (s_aspect > 0.0f) ? s_aspect : winAspect;
                        if (s_aspect < 0.0f && ps2xRdTakeoverOn())
                        {
                            if (s_aspectMax > 0.0f && winAspect > s_aspectMax) // FIX-R6
                            {
                                boxAspect = s_aspectMax; // FIX-R6
                                g_rdAspectK = s_aspectMax / (4.0f / 3.0f); // FIX-R6
                                s_lastLoggedK = -999.0f; // FIX-P1
                                if (std::abs(s_lastCapLogged - s_aspectMax) > 0.001f) // FIX-P1
                                {
                                    s_lastCapLogged = s_aspectMax; // FIX-P1
                                    ps2xSafeLog("[aspect] fill capped at %.2f (window %.2f)\n", s_aspectMax, winAspect); // FIX-R6
                                }
                            }
                            else
                            {
                                s_lastCapLogged = -999.0f; // FIX-P1
                                if (k >= 1.0f)
                                {
                                    boxAspect = winAspect;
                                    g_rdAspectK = k;
                                }
                                else
                                {
                                    boxAspect = 4.0f / 3.0f;
                                    g_rdAspectK = 1.0f;
                                }
                                if (std::abs(s_lastLoggedK - k) > 0.001f) // FIX-P1
                                {
                                    s_lastLoggedK = k; // FIX-P1
                                    ps2xSafeLog("[aspect] fill k=%.3f\n", k); // FIX-P1
                                }
                            }
                        }
                        else
                        {
                            s_lastCapLogged = -999.0f; // FIX-P1
                            s_lastLoggedK = -999.0f;   // FIX-P1
                            g_rdAspectK = 1.0f;
                        }
                        dstWidth = std::min(screenWidth, screenHeight * boxAspect);
                        dstHeight = dstWidth / boxAspect;
                    }
                    else
                    {
                        g_rdAspectK = 1.0f;
                        const float scale = std::min(screenWidth / srcWidth, screenHeight / srcHeight);
                        dstWidth = srcWidth * scale;
                        dstHeight = srcHeight * scale;
                    }
                    const float dstX = (screenWidth - dstWidth) * 0.5f; // RDG3
                    const float dstY = (screenHeight - dstHeight) * 0.5f; // RDG3
                    const int64_t fg4RealDrawT0 = ps2xRdInterpActive() ? paceQpcNow() : 0; // FIX-FG4c
                    const int64_t lateDrawT0 = pace2On ? paceQpcNow() : 0; // PROBE-T91
                    (void)ps2xRdDraw(dstX, dstY, dstWidth, dstHeight); // RDG3
                    const int64_t lateDrawT1 = pace2On ? paceQpcNow() : 0; // PROBE-T91
                    const int64_t fg4RealDrawT1 = ps2xRdInterpActive() ? paceQpcNow() : 0; // FIX-FG4c
                    extern void ps2xRdGetDrawSeqs(uint64_t *seq3d, uint64_t *seq2d, uint32_t *flags); // PROBE-V3N
                    uint64_t pub3d = 0, pub2d = 0; // PROBE-V3N
                    uint32_t drawFlags = 0; // PROBE-V3N
                    ps2xRdGetDrawSeqs(&pub3d, &pub2d, &drawFlags); // PROBE-V3N
                    extern void ps2xRdGetPublishedSeqs(uint64_t *gen3d, uint64_t *gen2d); // PROBE-V3O
                    uint64_t gen3d = 0, gen2d = 0; // PROBE-V3O
                    ps2xRdGetPublishedSeqs(&gen3d, &gen2d); // PROBE-V3O
                    extern void ps2xRdGetDrawSeqs2(int32_t *chosen2d, uint32_t *coverFail); // PROBE-V3O
                    int32_t chosen2d = -1; // PROBE-V3O
                    uint32_t coverFail = 0; // PROBE-V3O
                    ps2xRdGetDrawSeqs2(&chosen2d, &coverFail); // PROBE-V3O
                    const int64_t tDraw1 = paceQpcNow(); // PROBE-V3J
                    const double qpcFreqDraw = static_cast<double>(paceQpcFreq()); // PROBE-V3J
                    const float drawMs = (qpcFreqDraw > 0.0) ? static_cast<float>((tDraw1 - tDraw0) * 1000.0 / qpcFreqDraw) : 0.0f; // PROBE-V3J
                    const float beginMs = (qpcFreqDraw > 0.0) ? static_cast<float>((tBegin1 - tDraw0) * 1000.0 / qpcFreqDraw) : 0.0f; // PROBE-V3L
                    float b1Ms = 0.0f, b2Ms = 0.0f, b3Ms = 0.0f, b4Ms = 0.0f, b5Ms = 0.0f; // PROBE-V3K
                    float totalMs = 0.0f; // PROBE-V3L
                    int64_t lateRdB6[6] = {}; // PROBE-T91
                    if (isPace2Enabled()) // PROBE-V3K
                    {
                        int64_t b[6] = {};
                        ps2xRdPace2Take(b);
                        const int64_t bSum = b[1] + b[2] + b[3] + b[4] + b[5]; // PROBE-T91
                        lateRdB6[0] = b[1];
                        lateRdB6[1] = b[2];
                        lateRdB6[2] = b[3];
                        lateRdB6[3] = b[4];
                        lateRdB6[4] = b[5];
                        lateRdB6[5] = (b[0] > bSum) ? (b[0] - bSum) : 0;
                        if (qpcFreqDraw > 0.0)
                        {
                            const double toMs = 1000.0 / qpcFreqDraw;
                            totalMs = static_cast<float>(b[0] * toMs); // PROBE-V3L
                            b1Ms = static_cast<float>(b[1] * toMs);
                            b2Ms = static_cast<float>(b[2] * toMs);
                            b3Ms = static_cast<float>(b[3] * toMs);
                            b4Ms = static_cast<float>(b[4] * toMs);
                            b5Ms = static_cast<float>(b[5] * toMs);
                        }
                    }
                    if (m_debugUiInitialized && m_debugUiDrawCallback) // DBG1
                    {
                        Pace2Scope lateUiScope(s_lateUiTicks, pace2On); // PROBE-T91
                        m_debugUiDrawCallback(*this, m_debugUiUserData); // DBG1
                    }
                    // FIX-FG4b: check FG4 enablement before real-present pacing so real presents do not block until the next 60 Hz boundary
                    static bool s_fg4Checked = false; // FIX-FG4b
                    static bool s_fg4Enabled = false; // FIX-FG4b
                    static int s_fg4Hz = 0; // FIX-FG4b
                    static int s_fg4Pm = 0; // FIX-FG4b
                    if (ps2xRdInterpActive() && !s_fg4Checked) // FIX-FG4b
                    {
                        s_fg4Checked = true;
                        s_fg4Pm = ps2xSdlGetPresentMode();
                        s_fg4Hz = fg4GetDisplayHz();
                        const uint32_t fg4RateInit = fg4GetRate();
                        if ((s_fg4Pm == 0 || s_fg4Pm == 3) && s_fg4Hz < static_cast<int>(fg4RateInit * 60u))
                        {
                            ps2xSafeLog("[fg4] disabled: display is locked to %d Hz, need >= %u x 60\n", s_fg4Hz, fg4RateInit);
                            ps2xSafeLog("[fg4] fifo-locked hz=%d\n", s_fg4Hz); // FIX-FG4b
                            s_fg4Enabled = false;
                        }
                        else
                        {
                            s_fg4Enabled = true;
                        }
                    }
                    const bool fg4BypassPace = ps2xRdInterpActive() && s_fg4Enabled; // FIX-FG4b
                    const int64_t tWorkEnd = paceQpcNow(); // PROBE-V3I
                    const int64_t fg4BlockT0 = ps2xRdInterpActive() ? tWorkEnd : 0; // FIX-FG4b
                    paceBeforeSwapSdl(hasNewFrame && !fg4BypassPace, presT0Qpc); // FIX-V3F // FIX-FG4b
                    const int64_t tWaitEnd = paceQpcNow(); // PROBE-V3I
                    rdgfx_vk::endFrame(); // RDG3
                    if (pace2On) // PROBE-T91
                        lateProbeOnSdlSwap(paceQpcNow(), lateDrawT1 - lateDrawT0, lateRdB6, s_lateIdleTicks, s_lateLatchTicks, s_lateUiTicks);
                    ps2xSdlForcePoll(); // FIX-RDG4Q
                    const int64_t tPresEnd = paceQpcNow(); // PROBE-V3I
                    paceAfterSwapSdl(); // FIX-V3F
                    const int64_t fg4BlockT1 = ps2xRdInterpActive() ? paceQpcNow() : 0; // FIX-FG4b
                    const auto st = calcFt3Stages(tSeen, tWorkEnd, tWaitEnd, tPresEnd); // PROBE-V3I
                    extern double ps2xRdTexTakeDecodeMs(uint32_t *countOut); // PROBE-V3J
                    uint32_t texDecN = 0; // PROBE-V3J
                    const float texDecMs = static_cast<float>(ps2xRdTexTakeDecodeMs(&texDecN)); // PROBE-V3J
                    ft3Record(ft3Tag, currentPresentSeq, currentGsKicks, st.seenGap, st.work, st.wait, st.pres, drawMs, texDecMs, texDecN, b1Ms, b2Ms, b3Ms, b4Ms, b5Ms, beginMs, totalMs, pub3d, pub2d, drawFlags, gen3d, gen2d, chosen2d, coverFail); // PROBE-V3L // PROBE-V3N // PROBE-V3O

                    // FEAT-FG4: display-rate pacing for interpolation (extra presents with varying t)
                    if (ps2xRdInterpActive())
                    {
                        const uint32_t fg4Rate = fg4GetRate();
                        static int64_t s_fg4LastArrivalQpc = 0;
                        static double s_fg4SmoothedDMs = 0.0;
                        static int64_t s_fg4LogLastQpc = 0;
                        static uint32_t s_fg4RealPresents = 0u;
                        static uint32_t s_fg4ExtraPresents = 0u;
                        static uint32_t s_fg4Skipped = 0u;
                        static uint32_t s_fg4LateExtras = 0u;
                        static uint32_t s_fg4BreakEarly = 0u; // FIX-FG4b
                        static uint32_t s_fg4BreakWait = 0u; // FIX-FG4b
                        static double s_fg4BlockMsSum = 0.0; // FIX-FG4b
                        static uint32_t s_fg4BlockCount = 0u; // FIX-FG4b
                        static double s_fg4RealDrawMsSum = 0.0; // FIX-FG4c
                        static uint32_t s_fg4RealDrawCount = 0u; // FIX-FG4c
                        static double s_fg4ExtraDrawMsSum = 0.0; // FIX-FG4c
                        static uint32_t s_fg4ExtraDrawCount = 0u; // FIX-FG4c
                        static double s_fg4WaitMsSum = 0.0; // FIX-FG4c
                        static double s_fg4SpinMsSum = 0.0; // FIX-FG4c
                        static uint32_t s_fg4WaitCount = 0u; // FIX-FG4c
                        static double s_fg4ExtraSwapMsSum = 0.0; // FIX-FG4c
                        static uint32_t s_fg4Overrun = 0u; // FIX-FG4c
                        static int64_t s_fg4EstReplayTicks = 0; // FIX-FG10b
                        static int64_t s_fg4EstFullTicks = 0; // FIX-FG10b
                        static uint32_t s_fg4SkipLoggedMask = 0u;

                        const int64_t qpcFreqFg4 = paceQpcFreq();
                        if (s_fg4Enabled && hasNewFrame && qpcFreqFg4 > 0)
                        {
                            s_fg4BlockMsSum += static_cast<double>(fg4BlockT1 - fg4BlockT0) * 1000.0 / static_cast<double>(qpcFreqFg4); // FIX-FG4b
                            ++s_fg4BlockCount; // FIX-FG4b
                            s_fg4RealDrawMsSum += static_cast<double>(fg4RealDrawT1 - fg4RealDrawT0) * 1000.0 / static_cast<double>(qpcFreqFg4); // FIX-FG4c
                            ++s_fg4RealDrawCount; // FIX-FG4c
                            if (s_fg4LastArrivalQpc != 0)
                            {
                                const double rawDMs = static_cast<double>(tSeen - s_fg4LastArrivalQpc) * 1000.0 / static_cast<double>(qpcFreqFg4);
                                const double clampedDMs = std::max(8.0, std::min(40.0, rawDMs));
                                s_fg4SmoothedDMs = (s_fg4SmoothedDMs <= 0.0) ? clampedDMs : std::max(8.0, std::min(40.0, 0.2 * clampedDMs + 0.8 * s_fg4SmoothedDMs));
                            }
                            s_fg4LastArrivalQpc = tSeen;
                            ++s_fg4RealPresents;

                            if (s_fg4SmoothedDMs > 0.0 && !ps2xSdlShouldClose())
                            {
                                const char *skipReason = nullptr;
                                if (!ps2xRdInterpCanExtraPresent(&skipReason))
                                {
                                    ps2xRdFg10SetPrevOverrunSkipped(false); // FIX-FG10c
                                    ++s_fg4Skipped;
                                    const uint32_t bit = (skipReason && skipReason[0] == 't') ? 1u : ((skipReason && skipReason[0] == 'n' && skipReason[1] == 'o' && skipReason[2] == 't') ? 2u : 4u);
                                    if ((s_fg4SkipLoggedMask & bit) == 0u)
                                    {
                                        s_fg4SkipLoggedMask |= bit;
                                        ps2xSafeLog("[fg4] skip reason=%s\n", skipReason ? skipReason : "unknown");
                                    }
                                }
                                else
                                {
                                    const int64_t dTicks = static_cast<int64_t>(std::llround(s_fg4SmoothedDMs * static_cast<double>(qpcFreqFg4) / 1000.0));
                                    const int64_t estArrivalQpc = tSeen + dTicks; // FIX-FG4c
                                    const int64_t marginTicks = qpcFreqFg4 / 2000; // FIX-FG10b: 0.5 ms waitMs margin
                                    const bool replayAvail = ps2xRdFg10ReplayAvailable(); // FIX-FG10b
                                    const int64_t estExtraTicks = replayAvail
                                        ? ((s_fg4EstReplayTicks > 0) ? (s_fg4EstReplayTicks + marginTicks) : marginTicks)
                                        : s_fg4EstFullTicks; // FIX-FG10b
                                    const int64_t earlyMarginTicks = dTicks / 4; // FIX-FG4b: abandon only if next frame arrived > D*0.25 before planned extra time
                                    const auto newFrameArrived = [&]() -> bool { // FIX-FG4b
                                        return vblankLatchOn ? (g_hostPresentSeq.load(std::memory_order_acquire) != currentPresentSeq)
                                                             : (g_gsFrameKicks.load(std::memory_order_acquire) != currentGsKicks);
                                    };
                                    int64_t nextArrivalQpc = 0; // FIX-FG4b
                                    bool intervalOverrunSkipped = false; // FIX-FG10c
                                    for (uint32_t k = 1u; k < fg4Rate; ++k)
                                    {
                                        const int64_t targetQpc = tSeen + (dTicks * static_cast<int64_t>(k)) / static_cast<int64_t>(fg4Rate);
                                        const auto earlyArrived = [&]() -> bool { // FIX-FG4b
                                            if (ps2xSdlShouldClose())
                                                return true;
                                            if (newFrameArrived())
                                            {
                                                if (nextArrivalQpc == 0)
                                                    nextArrivalQpc = paceQpcNow();
                                                if (nextArrivalQpc < (targetQpc - earlyMarginTicks))
                                                    return true;
                                            }
                                            return false;
                                        };
                                        if (earlyArrived())
                                        {
                                            if (k == 1u)
                                                ++s_fg4BreakEarly; // FIX-FG4b
                                            break;
                                        }
                                        if (std::max(paceQpcNow(), targetQpc) + estExtraTicks > estArrivalQpc) // FIX-FG4c // FIX-FG10b
                                        {
                                            s_fg4Skipped += (fg4Rate - k);
                                            ++s_fg4Overrun;
                                            intervalOverrunSkipped = true; // FIX-FG10c
                                            break;
                                        }
                                        int64_t waitTicks = 0; // FIX-FG4c
                                        int64_t spinTicks = 0; // FIX-FG4c
                                        const bool waitOk = fg4WaitUntilQpc(targetQpc, dTicks, qpcFreqFg4, earlyArrived, &waitTicks, &spinTicks); // FIX-FG4c
                                        s_fg4WaitMsSum += static_cast<double>(waitTicks) * 1000.0 / static_cast<double>(qpcFreqFg4); // FIX-FG4c
                                        s_fg4SpinMsSum += static_cast<double>(spinTicks) * 1000.0 / static_cast<double>(qpcFreqFg4); // FIX-FG4c
                                        ++s_fg4WaitCount; // FIX-FG4c
                                        if (!waitOk)
                                        {
                                            ++s_fg4BreakWait; // FIX-FG4b
                                            break;
                                        }
                                        const int64_t afterWaitQpc = paceQpcNow(); // FIX-FG4c
                                        if (afterWaitQpc + estExtraTicks > estArrivalQpc) // FIX-FG4c // FIX-FG10b
                                        {
                                            s_fg4Skipped += (fg4Rate - k);
                                            ++s_fg4Overrun;
                                            intervalOverrunSkipped = true; // FIX-FG10c
                                            break;
                                        }
                                        if (afterWaitQpc > targetQpc + (2 * qpcFreqFg4 / 1000))
                                            ++s_fg4LateExtras;
                                        ps2xRdInterpSetT(static_cast<float>(k) / static_cast<float>(fg4Rate));
                                        const int64_t extraT0Qpc = paceQpcNow();
                                        rdgfx_vk::beginFrame();
                                        rdgfx::clearScreenBuffers(0.0f, 0.0f, 0.0f, 1.0f);
                                        const int64_t extraDrawT0 = paceQpcNow(); // FIX-FG4c
                                        (void)ps2xRdDraw(dstX, dstY, dstWidth, dstHeight);
                                        const int64_t extraDrawT1 = paceQpcNow(); // FIX-FG4c
                                        int64_t extraRdB6[6] = {}; // PROBE-T91
                                        if (pace2On)
                                        {
                                            int64_t eb[6] = {};
                                            ps2xRdPace2Take(eb);
                                            const int64_t ebSum = eb[1] + eb[2] + eb[3] + eb[4] + eb[5];
                                            extraRdB6[0] = eb[1]; extraRdB6[1] = eb[2]; extraRdB6[2] = eb[3];
                                            extraRdB6[3] = eb[4]; extraRdB6[4] = eb[5];
                                            extraRdB6[5] = (eb[0] > ebSum) ? (eb[0] - ebSum) : 0;
                                        }
                                        s_fg4ExtraDrawMsSum += static_cast<double>(extraDrawT1 - extraDrawT0) * 1000.0 / static_cast<double>(qpcFreqFg4); // FIX-FG4c
                                        ++s_fg4ExtraDrawCount; // FIX-FG4c
                                        if (m_debugUiInitialized && m_debugUiDrawCallback)
                                        {
                                            Pace2Scope lateUiScope(s_lateUiTicks, pace2On); // PROBE-T91
                                            m_debugUiDrawCallback(*this, m_debugUiUserData);
                                        }
                                        const int64_t extraSwapT0 = paceQpcNow(); // FIX-FG4c
                                        paceBeforeSwapSdl(false, extraT0Qpc);
                                        rdgfx_vk::endFrame();
                                        if (pace2On) // PROBE-T91
                                            lateProbeOnSdlSwap(paceQpcNow(), extraDrawT1 - extraDrawT0, extraRdB6, s_lateIdleTicks, s_lateLatchTicks, s_lateUiTicks);
                                        ps2xSdlForcePoll();
                                        paceAfterSwapSdl();
                                        const int64_t extraSwapT1 = paceQpcNow(); // FIX-FG4c
                                        s_fg4ExtraSwapMsSum += static_cast<double>(extraSwapT1 - extraSwapT0) * 1000.0 / static_cast<double>(qpcFreqFg4); // FIX-FG4c
                                        const int64_t thisExtraTicks = (extraDrawT1 - extraDrawT0) + (extraSwapT1 - extraSwapT0); // FIX-FG4c
                                        if (ps2xRdFg10LastExtraReplayed()) // FIX-FG10b
                                            s_fg4EstReplayTicks = (s_fg4EstReplayTicks == 0) ? thisExtraTicks : ((s_fg4EstReplayTicks * 3 + thisExtraTicks) / 4);
                                        else
                                            s_fg4EstFullTicks = (s_fg4EstFullTicks == 0) ? thisExtraTicks : ((s_fg4EstFullTicks * 3 + thisExtraTicks) / 4);
                                        ++s_fg4ExtraPresents;
                                        if (extraSwapT1 > estArrivalQpc && (k + 1u) < fg4Rate) // FIX-FG4c
                                        {
                                            s_fg4Skipped += (fg4Rate - 1u - k);
                                            ++s_fg4Overrun;
                                            intervalOverrunSkipped = true; // FIX-FG10c
                                            break;
                                        }
                                    }
                                    ps2xRdFg10SetPrevOverrunSkipped(intervalOverrunSkipped); // FIX-FG10c
                                }
                            }
                        }

                        if (s_fg4Enabled && qpcFreqFg4 > 0)
                        {
                            const int64_t nowFg4 = paceQpcNow();
                            if (s_fg4LogLastQpc == 0)
                                s_fg4LogLastQpc = nowFg4;
                            else if ((nowFg4 - s_fg4LogLastQpc) >= qpcFreqFg4)
                            {
                                const double avgBlockMs = s_fg4BlockCount ? (s_fg4BlockMsSum / static_cast<double>(s_fg4BlockCount)) : 0.0; // FIX-FG4b
                                const double avgDrawRealMs = s_fg4RealDrawCount ? (s_fg4RealDrawMsSum / static_cast<double>(s_fg4RealDrawCount)) : 0.0; // FIX-FG4c
                                const double avgDrawExtraMs = s_fg4ExtraDrawCount ? (s_fg4ExtraDrawMsSum / static_cast<double>(s_fg4ExtraDrawCount)) : 0.0; // FIX-FG4c
                                const double avgWaitMs = s_fg4WaitCount ? (s_fg4WaitMsSum / static_cast<double>(s_fg4WaitCount)) : 0.0; // FIX-FG4c
                                const double avgCpuSpinMs = s_fg4WaitCount ? (s_fg4SpinMsSum / static_cast<double>(s_fg4WaitCount)) : 0.0; // FIX-FG4c
                                const double avgSwapMs = s_fg4ExtraPresents ? (s_fg4ExtraSwapMsSum / static_cast<double>(s_fg4ExtraPresents)) : 0.0; // FIX-FG4c
                                double extraUploadMsSum = 0.0; // FIX-FG4c
                                uint64_t extraUploadVertsSum = 0u; // FIX-FG4c
                                ps2xRdFg4TakeUploadStats(&extraUploadMsSum, &extraUploadVertsSum); // FIX-FG4c
                                const double avgUploadMs = s_fg4ExtraPresents ? (extraUploadMsSum / static_cast<double>(s_fg4ExtraPresents)) : 0.0; // FIX-FG4c
                                const double avgUploadVerts = s_fg4ExtraPresents ? (static_cast<double>(extraUploadVertsSum) / static_cast<double>(s_fg4ExtraPresents)) : 0.0; // FIX-FG4c
                                ps2xSafeLog("[fg4] rate=%u D=%.2fms realPresents=%u extraPresents=%u skipped=%u lateExtras=%u breakEarly=%u breakWait=%u hz=%d pm=%d blockMs=%.2f drawRealMs=%.2f drawExtraMs=%.2f waitMs=%.2f swapMs=%.2f uploadMs=%.2f cpuSpinMs=%.2f uploadVerts=%.0f overrun=%u\n",
                                            fg4Rate, s_fg4SmoothedDMs, s_fg4RealPresents, s_fg4ExtraPresents, s_fg4Skipped, s_fg4LateExtras,
                                            s_fg4BreakEarly, s_fg4BreakWait, s_fg4Hz, s_fg4Pm, avgBlockMs,
                                            avgDrawRealMs, avgDrawExtraMs, avgWaitMs, avgSwapMs, avgUploadMs, avgCpuSpinMs, avgUploadVerts, s_fg4Overrun); // FIX-FG4b // FIX-FG4c
                                s_fg4RealPresents = 0u;
                                s_fg4ExtraPresents = 0u;
                                s_fg4Skipped = 0u;
                                s_fg4LateExtras = 0u;
                                s_fg4BreakEarly = 0u; // FIX-FG4b
                                s_fg4BreakWait = 0u; // FIX-FG4b
                                s_fg4BlockMsSum = 0.0; // FIX-FG4b
                                s_fg4BlockCount = 0u; // FIX-FG4b
                                s_fg4RealDrawMsSum = 0.0; // FIX-FG4c
                                s_fg4RealDrawCount = 0u; // FIX-FG4c
                                s_fg4ExtraDrawMsSum = 0.0; // FIX-FG4c
                                s_fg4ExtraDrawCount = 0u; // FIX-FG4c
                                s_fg4WaitMsSum = 0.0; // FIX-FG4c
                                s_fg4SpinMsSum = 0.0; // FIX-FG4c
                                s_fg4WaitCount = 0u; // FIX-FG4c
                                s_fg4ExtraSwapMsSum = 0.0; // FIX-FG4c
                                s_fg4Overrun = 0u; // FIX-FG4c
                                s_fg4LogLastQpc = nowFg4;
                            }
                        }
                    }
                }
                else // RDG3
                {
                    ps2xRdTexTickClassicFrame(); // FIX-MEM1b
                    uint32_t prevTex = 0u; // FXC1
                    int prevW = 0, prevH = 0; // FXC1
                    uint32_t fxW = 0u, fxH = 0u, fxStride = 0u; // FXC1
                    const uint8_t *fxRgba = nullptr; // FXC1
                    const auto t_a0 = std::chrono::steady_clock::now(); // PROBE-V3B
                    const bool hasPrev = ps2xRdGetPrevFrame(prevTex, prevW, prevH); // PROBE-FXC2
                    fxRgba = ps2xSdlLastFrameRgba(fxW, fxH, fxStride); // PROBE-FXC2
                    const auto t_a1 = std::chrono::steady_clock::now(); // PROBE-V3B
                    const double cur_aMs = std::chrono::duration<double, std::milli>(t_a1 - t_a0).count(); // PROBE-V3B
                    const bool hasRgba = (fxRgba != nullptr); // PROBE-FXC2
                    static uint32_t s_fxcClassicFrames = 0u, s_fxcFxFlag = 0u, s_fxcPrevOk = 0u, s_fxcRgbaOk = 0u, s_fxcComposited = 0u; // PROBE-FXC2
                    static auto s_fxcLastLog = std::chrono::steady_clock::now(); // PROBE-FXC2
                    static auto s_fxtLastLog = std::chrono::steady_clock::now(); // PROBE-V3B
                    ++s_fxcClassicFrames; // PROBE-FXC2
                    if (rdFx) ++s_fxcFxFlag; // PROBE-FXC2
                    if (hasPrev) ++s_fxcPrevOk; // PROBE-FXC2
                    if (hasRgba) ++s_fxcRgbaOk; // PROBE-FXC2
                    if (rdgfx_vk::active() && rdFx && hasPrev && hasRgba) // FXC1 // PROBE-FXC2
                    {
                        ++s_fxcComposited; // PROBE-FXC2
                        const auto t_e0 = std::chrono::steady_clock::now(); // PROBE-V3B
                        rdgfx_vk::beginFrame(); // FXC1
                        rdgfx::clearScreenBuffers(0.0f, 0.0f, 0.0f, 1.0f); // FXC1
                        const auto t_e1 = std::chrono::steady_clock::now(); // PROBE-V3B
                        const double cur_eMs = std::chrono::duration<double, std::milli>(t_e1 - t_e0).count(); // PROBE-V3B

                        const auto t_d0 = std::chrono::steady_clock::now(); // PROBE-V3B
                        rdgfx_vk::drawFxBackground(prevTex, prevW, prevH); // FXC1
                        const auto t_d1 = std::chrono::steady_clock::now(); // PROBE-V3B
                        const double cur_dMs = std::chrono::duration<double, std::milli>(t_d1 - t_d0).count(); // PROBE-V3B

                        rdgfx_vk::drawClassicAdditive(fxRgba, static_cast<int>(fxW), static_cast<int>(fxH), static_cast<int>(fxStride)); // FXC1
                        if (m_debugUiInitialized && m_debugUiDrawCallback) // DBG1
                        {
                            Pace2Scope lateUiScope(s_lateUiTicks, pace2On); // PROBE-T91
                            m_debugUiDrawCallback(*this, m_debugUiUserData); // DBG1
                        }
                        const int64_t tWorkEnd = paceQpcNow(); // PROBE-V3I
                        paceBeforeSwapSdl(hasNewFrame, presT0Qpc); // FIX-V3F
                        const int64_t tWaitEnd = paceQpcNow(); // PROBE-V3I
                        const auto t_f0 = std::chrono::steady_clock::now(); // PROBE-V3B
                        rdgfx_vk::endFrame(); // FXC1
                        if (pace2On) // PROBE-T91
                        {
                            const int64_t zeroB6[6] = {};
                            lateProbeOnSdlSwap(paceQpcNow(), 0, zeroB6, s_lateIdleTicks, s_lateLatchTicks, s_lateUiTicks);
                        }
                        ps2xSdlForcePoll(); // FXC1
                        const int64_t tPresEnd = paceQpcNow(); // PROBE-V3I
                        const auto t_f1 = std::chrono::steady_clock::now(); // PROBE-V3B
                        const double cur_fMs = std::chrono::duration<double, std::milli>(t_f1 - t_f0).count(); // PROBE-V3B
                        paceAfterSwapSdl(); // FIX-V3F
                        const auto st = calcFt3Stages(tSeen, tWorkEnd, tWaitEnd, tPresEnd); // PROBE-V3I
                        ft3Record(ft3Tag, currentPresentSeq, currentGsKicks, st.seenGap, st.work, st.wait, st.pres); // PROBE-V3I

                        ++probe_v3b::n; // PROBE-V3B
                        probe_v3b::aSum += cur_aMs; // PROBE-V3B
                        if (cur_aMs > probe_v3b::aMax) probe_v3b::aMax = cur_aMs; // PROBE-V3B
                        probe_v3b::dSum += cur_dMs; // PROBE-V3B
                        if (cur_dMs > probe_v3b::dMax) probe_v3b::dMax = cur_dMs; // PROBE-V3B
                        probe_v3b::eSum += cur_eMs; // PROBE-V3B
                        if (cur_eMs > probe_v3b::eMax) probe_v3b::eMax = cur_eMs; // PROBE-V3B
                        probe_v3b::fSum += cur_fMs; // PROBE-V3B
                        if (cur_fMs > probe_v3b::fMax) probe_v3b::fMax = cur_fMs; // PROBE-V3B
                    }
                    else
                    {
                        extern bool ps2xLevelHoldVkHasCopyOrPending(); // FEAT-T108
                        extern void ps2xLevelHoldVkNoteClassicPresent(); // FEAT-T108
                        if (rdgfx_vk::active() && ::ps2xLevelHoldOverlayAlpha() > 0.001f && ps2xLevelHoldVkHasCopyOrPending()) // FEAT-T108
                        {
                            rdgfx_vk::beginFrame();
                            rdgfx::clearScreenBuffers(0.0f, 0.0f, 0.0f, 1.0f);
                            if (m_debugUiInitialized && m_debugUiDrawCallback)
                            {
                                Pace2Scope lateUiScope(s_lateUiTicks, pace2On);
                                m_debugUiDrawCallback(*this, m_debugUiUserData);
                            }
                            const int64_t tWorkEnd = paceQpcNow();
                            paceBeforeSwapSdl(hasNewFrame, presT0Qpc);
                            const int64_t tWaitEnd = paceQpcNow();
                            rdgfx_vk::endFrame();
                            if (pace2On)
                            {
                                const int64_t zeroB6[6] = {};
                                lateProbeOnSdlSwap(paceQpcNow(), 0, zeroB6, s_lateIdleTicks, s_lateLatchTicks, s_lateUiTicks);
                            }
                            ps2xSdlForcePoll();
                            const int64_t tPresEnd = paceQpcNow();
                            paceAfterSwapSdl();
                            const auto st = calcFt3Stages(tSeen, tWorkEnd, tWaitEnd, tPresEnd);
                            ft3Record(ft3Tag, currentPresentSeq, currentGsKicks, st.seenGap, st.work, st.wait, st.pres);
                        }
                        else
                        {
                            if (m_debugUiInitialized && m_debugUiDrawCallback) // DBG1
                            {
                                Pace2Scope lateUiScope(s_lateUiTicks, pace2On); // PROBE-T91
                                m_debugUiDrawCallback(*this, m_debugUiUserData); // DBG1
                            }
                            const int64_t tWorkEnd = paceQpcNow(); // PROBE-V3I
                            paceBeforeSwapSdl(hasNewFrame, presT0Qpc); // FIX-V3F
                            const int64_t tWaitEnd = paceQpcNow(); // PROBE-V3I
                            ps2xSdlSetPresentRegion(presentWidth, presentHeight); // FIX-R5
                            ps2xSdlPresent();
                            ps2xLevelHoldVkNoteClassicPresent(); // FEAT-T108
                            if (pace2On) // PROBE-T91
                            {
                                const int64_t zeroB6[6] = {};
                                lateProbeOnSdlSwap(paceQpcNow(), 0, zeroB6, s_lateIdleTicks, s_lateLatchTicks, s_lateUiTicks);
                            }
                            ps2xSdlForcePoll(); // FIX-RDG4Q
                            const int64_t tPresEnd = paceQpcNow(); // PROBE-V3I
                            paceAfterSwapSdl(); // FIX-V3F
                            const auto st = calcFt3Stages(tSeen, tWorkEnd, tWaitEnd, tPresEnd); // PROBE-V3I
                            ft3Record(ft3Tag, currentPresentSeq, currentGsKicks, st.seenGap, st.work, st.wait, st.pres); // PROBE-V3I
                        }
                    }
                    const auto fxcNow = std::chrono::steady_clock::now(); // PROBE-FXC2
                    if (std::chrono::duration_cast<std::chrono::milliseconds>(fxcNow - s_fxcLastLog).count() >= 1000) // PROBE-FXC2
                    {
                        s_fxcLastLog = fxcNow; // PROBE-FXC2
                        ps2xSafeLog("[fxc] classicFrames=%u fxFlag=%u prevOk=%u rgbaOk=%u composited=%u\n",
                                    s_fxcClassicFrames, s_fxcFxFlag, s_fxcPrevOk, s_fxcRgbaOk, s_fxcComposited); // PROBE-FXC2
                    }
                    static const bool s_probeV3bLogOn = []() { // PROBE-V3B
                        const char *e = std::getenv("PS2X_RDVK_LOG"); // PROBE-V3B
                        return (e && std::strcmp(e, "1") == 0); // PROBE-V3B
                    }(); // PROBE-V3B
                    if (s_probeV3bLogOn && std::chrono::duration_cast<std::chrono::milliseconds>(fxcNow - s_fxtLastLog).count() >= 1000) // PROBE-V3B
                    {
                        s_fxtLastLog = fxcNow; // PROBE-V3B
                        const uint32_t cnt = probe_v3b::n; // PROBE-V3B
                        const double invN = (cnt > 0) ? (1.0 / static_cast<double>(cnt)) : 0.0; // PROBE-V3B
                        ps2xSafeLog("[fxt] n=%u a=%.2f/%.2f b=%.2f/%.2f c=%.2f/%.2f d=%.2f/%.2f e=%.2f/%.2f f=%.2f/%.2f waits=%u waitMs=%.2f  allocs=%u\n",
                                    cnt,
                                    probe_v3b::aSum * invN, probe_v3b::aMax,
                                    probe_v3b::bSum * invN, probe_v3b::bMax,
                                    probe_v3b::cSum * invN, probe_v3b::cMax,
                                    probe_v3b::dSum * invN, probe_v3b::dMax,
                                    probe_v3b::eSum * invN, probe_v3b::eMax,
                                    probe_v3b::fSum * invN, probe_v3b::fMax,
                                    probe_v3b::waits, probe_v3b::waitMs, probe_v3b::allocs); // PROBE-V3B
                    } // PROBE-V3B
                }
#endif // RDG3
                gtEd0 = ps2_gt_enabled() ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
            }
            const auto presT1 = std::chrono::steady_clock::now();
            if (ps2_gt_enabled()) // PROBE-GT
                s_gtPresentWaitNs += static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(presT1 - gtEd0).count());
            s_profPresentUs += static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(presT1 - presT0).count());
        }
        else
        {
            // PERF-MB: the idle loop polled the window system ~1000 times/s; each poll costs ~0.35 ms of CPU (about 8 ms per frame at 43 fps in
            // tools/cpu_per_frame.ps1), PCSX2 has no such cost. Poll at most every PS2X_IDLE_POLL_MS (default 4; 1 = old behaviour). EndDrawing polls once per presented frame anyway.
            static const int64_t s_idlePollUs = []() { const char *e = std::getenv("PS2X_IDLE_POLL_MS"); const long v = e ? std::atol(e) : 4; return static_cast<int64_t>(v < 1 ? 1 : v) * 1000; }();
            static auto s_lastPoll = std::chrono::steady_clock::now() - std::chrono::seconds(1);
            if (!ps2xSdlActive() && std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - s_lastPoll).count() >= s_idlePollUs - 100) // SDL-FE
            {
                PollInputEvents();
                s_lastPoll = std::chrono::steady_clock::now();
            }
            auto tYield0 = std::chrono::steady_clock::now();
            {
                Pace2Scope lateIdleScope(s_lateIdleTicks, isPace2Enabled() && ps2xSdlActive()); // PROBE-T91
                // PERF-KN: this loop used to spin PollInputEvents()+yield() at full speed whenever there was no new frame to present, burning a whole
                // logical core (uProf: ~35% of the process's cycles; it competes with the EE thread for SMT/power budget). Sleep ~1 ms instead
                // (input is still polled at ~1 kHz; a new frame waits <=1 ms). PS2X_IDLE_SPIN=1 restores the busy loop.
                static const bool s_idleSpin = []() { const char *e = std::getenv("PS2X_IDLE_SPIN"); return e && e[0] == '1'; }();
                if (s_idleSpin)
                    std::this_thread::yield();
                else
                {
#if defined(_WIN32)
                    static const bool s_timerRes = []() { timeBeginPeriod(1); return true; }();
                    (void)s_timerRes;
#endif
                    std::this_thread::sleep_for(std::chrono::microseconds(900));
                }
            }
            auto tYield1 = std::chrono::steady_clock::now();
            probe_ae::onBhSleepSiteHit(0, std::chrono::duration_cast<std::chrono::microseconds>(tYield1 - tYield0).count());
        }

        cadTick1s(now); // PROBE-T85
        const auto timeSinceLastFpsLog = std::chrono::duration_cast<std::chrono::milliseconds>(now - s_lastFpsLogTime).count();
        if (timeSinceLastFpsLog >= 1000)
        {
            uint32_t currentFps = static_cast<uint32_t>(s_fpsCounter * 1000.0 / timeSinceLastFpsLog);
            ps2xSafeLog("[fps] FPS: %u (GS frames/sec), kicks=%llu, vsyncTick=%llu\n",
                        currentFps, (unsigned long long)currentGsKicks, (unsigned long long)(m_eeScheduler ? m_eeScheduler->currentVSyncTick() : 0));
            if (ps2_gt_enabled()) // PROBE-GT
            {
                static bool s_gtHeaderPrinted = false;
                static uint64_t s_gtLastKicks = 0;
                const uint64_t produced = (currentGsKicks >= s_gtLastKicks) ? (currentGsKicks - s_gtLastKicks) : 0ull;
                s_gtLastKicks = currentGsKicks;
                double frameAvg = 0.0, frameMax = 0.0, presAvg = 0.0, presMax = 0.0, fenceMs = 0.0, tsPeriodNs = 0.0;
                bool tsOk = false;
                ps2_gt_vk_take(&frameAvg, &frameMax, &presAvg, &presMax, &fenceMs, &tsOk, &tsPeriodNs);
                uint64_t gtCnt[5]{};
                ps2_gt_take_counts(gtCnt);
                const double presentWaitMs = static_cast<double>(s_gtPresentWaitNs) * 1e-6;
                s_gtPresentWaitNs = 0;
                if (!s_gtHeaderPrinted)
                {
                    s_gtHeaderPrinted = true;
                    ps2xSafeLog("[gt] swapchain: host_present=raylib_gl (no VkSwapchainKHR, present_mode=n/a, image_count=n/a, target_fps=60); vk_ts=%s period=%.2fns\n",
                                tsOk ? "on" : "off", tsPeriodNs);
                }
                ps2xSafeLog("[gt] gpu_ms avg/max frame=%.2f/%.2f present=%.2f/%.2f | produced=%llu latched=%llu presented=%u | drops: skip_nokick=%llu coalesce_latch=%llu skip_empty=%llu coalesce_main=%llu | wait_ms acquire=0.00 present=%.2f fence=%.2f\n",
                            frameAvg, frameMax, presAvg, presMax,
                            (unsigned long long)produced, (unsigned long long)gtCnt[4], s_fpsCounter,
                            (unsigned long long)gtCnt[0], (unsigned long long)gtCnt[1],
                            (unsigned long long)gtCnt[2], (unsigned long long)gtCnt[3],
                            presentWaitMs, fenceMs);
            }

            uint64_t eeUs = g_profEeUs.exchange(0, std::memory_order_relaxed); // PERF-IR: TSC ticks -> us over this window
            {
                static uint64_t s_eeLastTsc = 0;
                const uint64_t tscNow = __rdtsc();
                const uint64_t winUs = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(now - s_lastFpsLogTime).count());
                eeUs = (s_eeLastTsc != 0 && tscNow > s_eeLastTsc) ? static_cast<uint64_t>(static_cast<double>(eeUs) * winUs / static_cast<double>(tscNow - s_eeLastTsc)) : 0u;
                s_eeLastTsc = tscNow;
            }
            uint64_t gsUs = g_profGsUs.exchange(0, std::memory_order_relaxed);
            uint64_t xferUs = g_profXferUs.exchange(0, std::memory_order_relaxed);
            uint64_t presentUs = s_profPresentUs;
            s_profPresentUs = 0;
            uint64_t prims = g_profPrims.exchange(0, std::memory_order_relaxed);
            uint64_t pixels = g_profPixels.exchange(0, std::memory_order_relaxed);

            double ee_ms = eeUs / 1000.0;
            double gs_ms = gsUs / 1000.0;
            double xfer_ms = xferUs / 1000.0;
            double present_ms = presentUs / 1000.0;

            ps2xSafeLog("[prof] fps=%u ee_ms=%.2f gs_ms=%.2f xfer_ms=%.2f present_ms=%.2f prims=%llu pixels=%llu\n",
                        currentFps, ee_ms, gs_ms, xfer_ms, present_ms,
                        (unsigned long long)prims, (unsigned long long)pixels);
            if (g_profCounts) // PROBE-IJ
            {
                static uint64_t s_lastTsc = __rdtsc();
                const uint64_t tsc = __rdtsc();
                const double ticksPerMs = double(tsc - s_lastTsc) / double(timeSinceLastFpsLog);
                s_lastTsc = tsc;
                const auto u = [](uint64_t v) { return (unsigned long long)v; };
                ps2xSafeLog("[prof3] dj=%llu dc=%llu ij=%llu ic=%llu ret=%llu ckpt=%llu ckptTrue=%llu "
                            "slowLd[spr/mir/kseg/io/gs/oth]=%llu/%llu/%llu/%llu/%llu/%llu slowSt=%llu/%llu/%llu/%llu/%llu/%llu "
                            "acct=%llu acct_ms=%.1f iop_ms=%.1f vsync=%llu\n",
                            u(g_pcDispatch[0]), u(g_pcDispatch[1]), u(g_pcDispatch[2]), u(g_pcDispatch[3]), u(g_pcDispatch[4]),
                            u(g_pcCkpt), u(g_pcCkptTrue),
                            u(g_pcSlowLd[0]), u(g_pcSlowLd[1]), u(g_pcSlowLd[2]), u(g_pcSlowLd[3]), u(g_pcSlowLd[4]), u(g_pcSlowLd[5]),
                            u(g_pcSlowSt[0]), u(g_pcSlowSt[1]), u(g_pcSlowSt[2]), u(g_pcSlowSt[3]), u(g_pcSlowSt[4]), u(g_pcSlowSt[5]),
                            u(g_pcAcctCalls), ticksPerMs > 0.0 ? g_pcAcctTicks / ticksPerMs : 0.0,
                            ticksPerMs > 0.0 ? g_pcIopTicks / ticksPerMs : 0.0,
                            u(m_eeScheduler ? m_eeScheduler->currentVSyncTick() : 0));
                for (auto &v : g_pcDispatch) v = 0;
                for (auto &v : g_pcSlowLd) v = 0;
                for (auto &v : g_pcSlowSt) v = 0;
                g_pcCkpt = g_pcCkptTrue = g_pcAcctCalls = g_pcAcctTicks = g_pcIopTicks = 0;
            }

            probe_ae::onBqTickSec(m_memory.getRDRAM(), ee_ms);
            probe_ae::bhTickCheckPerSec(m_memory.getRDRAM());
            rw1Tick(m_memory.getRDRAM(), now); // PROBE-RW1

            if (g_trackedCurVtable.load(std::memory_order_relaxed) == 0x006adfa8u)
            {
                const uint8_t *rdram = m_memory.getRDRAM();
                uint32_t s3 = g_trackedCurScene.load(std::memory_order_relaxed);
                uint32_t s3_state = 0;
                float s3_timer = 0.0f;
                uint32_t flag771bb8 = 0;
                char desc6e3890[17] = {0};
                if (rdram)
                {
                    if (s3 != 0 && s3 < PS2_RAM_SIZE - 0x200)
                    {
                        std::memcpy(&s3_state, rdram + ((s3 + 0xF4) & PS2_RAM_MASK), sizeof(s3_state));
                        std::memcpy(&s3_timer, rdram + ((s3 + 0x118) & PS2_RAM_MASK), sizeof(s3_timer));
                    }
                    std::memcpy(&flag771bb8, rdram + (0x00771bb8u & PS2_RAM_MASK), sizeof(flag771bb8));
                    std::memcpy(desc6e3890, rdram + (0x006e3890u & PS2_RAM_MASK), 16);
                }
                static uint32_t s_last_s3_state = 0xFFFFFFFF;
                if (s3_state != s_last_s3_state) {
                    ps2xSafeLog("[movie:state] s3=0x%08x state %u -> %u\n", s3, s_last_s3_state, s3_state);
                    s_last_s3_state = s3_state;
                }
                uint32_t c_319f38 = g_probe_319f38.exchange(0, std::memory_order_relaxed);
                uint32_t c_F = g_probe_F.exchange(0, std::memory_order_relaxed);
                uint32_t c_G = g_probe_G.exchange(0, std::memory_order_relaxed);
                uint32_t c_24bdc8 = g_probe_24bdc8.exchange(0, std::memory_order_relaxed);
                uint32_t c_31a240 = g_probe_31a240.exchange(0, std::memory_order_relaxed);
                uint32_t c_408e90 = g_probe_408e90.exchange(0, std::memory_order_relaxed);
                uint32_t c_408f68 = g_probe_408f68.exchange(0, std::memory_order_relaxed);
                uint32_t c_408fe0 = g_probe_408fe0.exchange(0, std::memory_order_relaxed);
                uint32_t c_319e0c = g_probe_319e0c.exchange(0, std::memory_order_relaxed);
                uint32_t c_31a1b4 = g_probe_31a1b4.exchange(0, std::memory_order_relaxed);
                uint32_t c_4e2730 = g_probe_4e2730.exchange(0, std::memory_order_relaxed);
                uint32_t c_H = g_probe_H.exchange(0, std::memory_order_relaxed);
                uint32_t c_31a514 = g_probe_31a514.exchange(0, std::memory_order_relaxed);
                uint32_t ret_31a514 = g_probe_31a514_ret.load(std::memory_order_relaxed);
                uint32_t s3_100 = 0;
                if (rdram && s3 != 0 && s3 < PS2_RAM_SIZE - 0x200) {
                    std::memcpy(&s3_100, rdram + ((s3 + 0x100) & PS2_RAM_MASK), sizeof(s3_100));
                }

                ps2xSafeLog("[movie] seekDone=%d reads=%u gp_stub_hits=%u isEnd=%u 319f38=%u F=%u G=%u H_hook=%u 24bdc8=%u 31a240=%u 408e90=%u 408f68=%u 408fe0=%u 319e0c=%u 31a1b4=%u 4e2730=%u 31a514=%u ret31a514=%u s3_100=%u s3=0x%08x state=%u timer=%.2f\n",
                            g_movieSeekDone.load() ? 1 : 0,
                            g_movieReadsCount.load(),
                            g_movieGetPictureCount.load(),
                            g_movieIsEndCount.load(),
                            c_319f38, c_F, c_G, c_H, c_24bdc8, c_31a240, c_408e90, c_408f68, c_408fe0, c_319e0c, c_31a1b4, c_4e2730, c_31a514,
                            ret_31a514, s3_100, s3, s3_state, s3_timer);
            }

            
            const auto timeInScene = std::chrono::duration_cast<std::chrono::seconds>(now - g_lastSceneTransitionTime).count();
            if (probe_ae::isEnabled()) {
                probe_ae::printOncePerSec(static_cast<uint32_t>(timeInScene), m_memory.getRDRAM());
            }
            static long long s_lastStallReported10s = 0;
            if (timeInScene >= 10 && (timeInScene / 10 != s_lastStallReported10s))
            {
                s_lastStallReported10s = timeInScene / 10;
                ps2xSafeLog("[stall:diag] Same scene for %llds: cur=0x%08x (vtable=0x%08x) FPS=%u. Last 5 distinct fns: 0x%08x 0x%08x 0x%08x 0x%08x 0x%08x.\n",
                            (long long)timeInScene, g_trackedCurScene.load(), g_trackedCurVtable.load(), currentFps,
                            g_lastDistinctFns[0], g_lastDistinctFns[1], g_lastDistinctFns[2], g_lastDistinctFns[3], g_lastDistinctFns[4]);
                probe_ae::onBlStallDiag(m_memory.getRDRAM(), m_eeScheduler.get(), static_cast<uint32_t>(timeInScene), g_trackedCurScene.load());
            }
            if (timeInScene >= 10)
            {
                uint32_t mainPc = 0, mainRa = 0;
                const GuestThread *th1 = m_eeScheduler ? m_eeScheduler->thread(1) : nullptr;
                if (th1) {
                    const R5900Context &c1 = th1->activeContext();
                    mainPc = c1.pc;
                    mainRa = getRegU32(&c1, 31);
                }
                probe_ae::onBlStuckSec(static_cast<uint32_t>(timeInScene), mainPc, mainRa);
            }
            char titleBuf[128];
            std::snprintf(titleBuf, sizeof(titleBuf), "Ape Escape 3 Recomp - FPS: %u (GS %llu)", currentFps, (unsigned long long)currentGsKicks);
            if (ps2xSdlActive()) // SDL-FE
                ps2xSdlSetTitle(titleBuf);
            else
                SetWindowTitle(titleBuf);
            s_fpsCounter = 0;
            s_lastFpsLogTime = now;
        }

        if (ps2xSdlActive() ? ps2xSdlShouldClose() : WindowShouldClose()) // SDL-FE
        {
            RUNTIME_LOG("[run] window close requested, breaking out of loop");
            extern void ps2xLevelHoldShutdown(); // FEAT-T104
    ps2xLevelHoldShutdown(); // FEAT-T104
    requestStop();
            break;
        }
    }

    if (s_ft3On) // FEAT-FT3
    {
        {
            std::lock_guard<std::mutex> lk(ft3Mutex);
            ft3Stop = true;
        }
        ft3Cv.notify_one();
        if (ft3Thread.joinable())
            ft3Thread.join();
    }

    extern void ps2xLevelHoldShutdown(); // FEAT-T104
    ps2xLevelHoldShutdown(); // FEAT-T104
    requestStop();
    if (gameThread.joinable())
    {
        gameThread.join();
    }

    if (m_debugUiInitialized && m_debugUiShutdownCallback)
    {
        m_debugUiShutdownCallback(*this, m_debugUiUserData);
        m_debugUiInitialized = false;
    }
    if (sdlMode) // SDL-FE
    {
        ps2xSdlShutdown();
    }
    else
    {
        UnloadTexture(frameTex);
        CloseWindow();
    }

    ps2xSceneryShutdown(); // FEAT-SCN1
    ps2xBounceShutdown(); // FEAT-BOUNCE
    ps2xEmittersShutdown(); // FEAT-T115b
    ps2xDiscordStop(); // FEAT-DRP
    cadShutdown(); // PROBE-T85
    RUNTIME_LOG("[run] exiting loop");
}

// PROBE-M14
#ifdef _WIN32
#include <intrin.h> // PROBE-WW1
extern "C" __declspec(dllimport) void *__stdcall GetCurrentProcess(void);
extern "C" __declspec(dllimport) unsigned long __stdcall GetModuleFileNameA(void *hModule, char *lpFilename, unsigned long nSize);
extern "C" __declspec(dllimport) int __stdcall SymInitialize(void *hProcess, const char *UserSearchPath, int fInvadeProcess);
extern "C" __declspec(dllimport) int __stdcall SymFromAddr(void *hProcess, uint64_t Address, uint64_t *Displacement, void *Symbol);

static void *ps2xDbgHelpProc() // PROBE-WW1
{
    static void *s_proc = []() {
        void *proc = GetCurrentProcess();
        char exePath[1024]{};
        unsigned long len = GetModuleFileNameA(nullptr, exePath, sizeof(exePath) - 1);
        for (unsigned long i = len; i > 0; --i)
        {
            if (exePath[i - 1] == '\\' || exePath[i - 1] == '/')
            {
                exePath[i - 1] = '\0';
                break;
            }
        }
        SymInitialize(proc, len > 0 ? exePath : nullptr, 1);
        return proc;
    }();
    return s_proc;
}

static const char *ps2xResolveHostSym(void *addr, char *outName, size_t outNameSz, unsigned int &outOff) // PROBE-WW1
{
    struct Ps2xSymbolInfo
    {
        uint32_t SizeOfStruct;
        uint32_t TypeIndex;
        uint64_t Reserved[2];
        uint32_t Index;
        uint32_t Size;
        uint64_t ModBase;
        uint32_t Flags;
        uint64_t Value;
        uint64_t Address;
        uint32_t Register;
        uint32_t Scope;
        uint32_t Tag;
        uint32_t NameLen;
        uint32_t MaxNameLen;
        char Name[1];
    };
    static_assert(sizeof(Ps2xSymbolInfo) == 88);
    static_assert(offsetof(Ps2xSymbolInfo, Name) == 84);

    outOff = 0;
    alignas(8) char buf[sizeof(Ps2xSymbolInfo) + 256]{};
    auto *sym = reinterpret_cast<Ps2xSymbolInfo *>(buf);
    sym->SizeOfStruct = sizeof(Ps2xSymbolInfo);
    sym->MaxNameLen = 256;
    uint64_t disp = 0;
    if (SymFromAddr(ps2xDbgHelpProc(), reinterpret_cast<uint64_t>(addr), &disp, sym))
    {
        std::snprintf(outName, outNameSz, "%s", sym->Name);
        outOff = static_cast<unsigned int>(disp);
        return outName;
    }
    return "?";
}
#endif

static std::mutex g_fpuProbeMtx;
static std::unordered_map<void *, std::array<uint64_t, 3>> g_fpuProbeCounts;
static std::chrono::steady_clock::time_point g_fpuProbeLastDump;
static bool g_fpuProbeRegistered = false;

static void ps2xFpuProbeDumpLocked()
{
    if (g_fpuProbeCounts.empty())
        return;

    struct Entry
    {
        void *ra;
        uint64_t total;
        std::array<uint64_t, 3> c;
    };
    std::vector<Entry> entries;
    entries.reserve(g_fpuProbeCounts.size());
    for (const auto &kv : g_fpuProbeCounts)
    {
        uint64_t tot = kv.second[0] + kv.second[1] + kv.second[2];
        entries.push_back({kv.first, tot, kv.second});
    }
    const size_t n = std::min<size_t>(20, entries.size());
    std::partial_sort(entries.begin(), entries.begin() + n, entries.end(),
                      [](const Entry &a, const Entry &b) { return a.total > b.total; });

    for (size_t i = 0; i < n; ++i)
    {
        const Entry &e = entries[i];
        const char *symName = "?";
        unsigned int symOff = 0;
#ifdef _WIN32
        char nameBuf[256]{};
        symName = ps2xResolveHostSym(e.ra, nameBuf, sizeof(nameBuf), symOff);
#endif
        std::fprintf(stderr, "[fpuprobe] n=%llu div0=%llu rsqrt0=%llu sat=%llu ra=%p sym=%s+0x%x\n",
                     static_cast<unsigned long long>(e.total),
                     static_cast<unsigned long long>(e.c[0]),
                     static_cast<unsigned long long>(e.c[1]),
                     static_cast<unsigned long long>(e.c[2]),
                     e.ra, symName, symOff);
    }
    std::fflush(stderr);
}

static void ps2xFpuProbeAtExit()
{
    std::lock_guard<std::mutex> lk(g_fpuProbeMtx);
    ps2xFpuProbeDumpLocked();
}

bool ps2xFpuProbeEnabled()
{
    static const bool s_on = []() {
        const char *e = std::getenv("PS2X_FPU_PROBE");
        return e && e[0] == '1' && e[1] == '\0';
    }();
    return s_on;
}

void ps2xFpuProbe(void *ra, int kind)
{
    if (kind < 0 || kind > 2)
        return;
    std::lock_guard<std::mutex> lk(g_fpuProbeMtx);
    if (!g_fpuProbeRegistered)
    {
        g_fpuProbeRegistered = true;
        g_fpuProbeLastDump = std::chrono::steady_clock::now();
        std::atexit(ps2xFpuProbeAtExit);
    }
    g_fpuProbeCounts[ra][static_cast<size_t>(kind)]++;
    const auto now = std::chrono::steady_clock::now();
    if (now - g_fpuProbeLastDump >= std::chrono::seconds(5))
    {
        g_fpuProbeLastDump = now;
        ps2xFpuProbeDumpLocked();
    }
} // PROBE-M14

// ---- PROBE-AN1: EE anomaly probe ------------------------------------------------------------------------------
void ps2xAn1DumpAll(); // PROBE-AN1b (non-static, used from the SDL platform)
static void ps2xAn1StartWatcher(); // PROBE-AN1c
static uint64_t g_an1Seq = 0; // PROBE-AN1c: bumped on every recorded event (read racy on purpose, probe only)
static bool ps2xAn1Init()
{
    const char *e = std::getenv("PS2X_AN1");
    const bool on = e && e[0] == '1' && e[1] == '\0';
    if (on)
    {
        std::atexit([]() { ps2xAn1DumpAll(); std::fflush(stderr); }); // PROBE-AN1b
        std::at_quick_exit([]() { ps2xAn1DumpAll(); std::fflush(stderr); }); // PROBE-AN1c
        ps2xAn1StartWatcher(); // PROBE-AN1c
        std::fprintf(stderr, "[an1] enabled\n"); // PROBE-AN1b
        std::fflush(stderr);
    }
    return on;
}
bool g_an1 = ps2xAn1Init(); // PROBE-AN1

namespace
{
struct An1Entry // PROBE-AN1
{
    uint64_t count = 0;
    uint32_t nfirst = 0;
};
struct An1First // PROBE-AN1
{
    uint32_t pc, a, b, r;
    int kind;
};
std::mutex g_an1Mtx;
std::unordered_map<uint64_t, An1Entry> g_an1Map;
std::vector<An1First> g_an1First;
const char *const kAn1Names[AN1_KIND_COUNT] = {
    "fpu_slowpath", "f_result_nan", "f_result_inf", "f_result_denorm", "f_input_denorm", "f_expgap24", "f_div0", "f_sqrt_neg", "f_huge",
    "v_result_nan", "v_result_inf", "v_result_denorm", "v_input_denorm", "v_expgap24", "v_huge", "f_input_exp255",
    "q_div0", "q_sqrt_neg", "q_bad_result", "store_nan_or_huge", "v_slowpath", "f_rsqrt0", "v_input_exp255"};
static_assert(sizeof(kAn1Names) / sizeof(kAn1Names[0]) == AN1_KIND_COUNT);

inline uint32_t an1Bits(float f)
{
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}
} // namespace

uint32_t ps2xAn1CurPc() // PROBE-AN1: last pushDispatchPc of this thread (0 when none)
{
    const DispatchHistory &h = g_dispatchHistory;
    if (!h.wrapped && h.next == 0u)
        return 0u;
    return h.pcs[(h.next + static_cast<uint32_t>(h.pcs.size()) - 1u) % static_cast<uint32_t>(h.pcs.size())];
}

void ps2xAn1Ev(int kind, uint32_t a, uint32_t b, uint32_t r) // PROBE-AN1
{
    const uint32_t pc = ps2xAn1CurPc();
    std::lock_guard<std::mutex> lk(g_an1Mtx);
    An1Entry &e = g_an1Map[(static_cast<uint64_t>(pc) << 8) | static_cast<uint64_t>(kind & 0xFF)];
    ++e.count;
    ++g_an1Seq; // PROBE-AN1c
    if (e.nfirst < 3u && g_an1First.size() < 400u)
    {
        ++e.nfirst;
        g_an1First.push_back({pc, a, b, r, kind});
    }
}

// Classify one scalar (FPU or one VU0 lane). a,b = inputs, r = final value returned to the guest.
static void ps2xAn1Lane(bool vu, int op, float a, float b, float r)
{
    const uint32_t ua = an1Bits(a), ub = an1Bits(b), ur = an1Bits(r);
    const uint32_t ea = (ua >> 23) & 0xFFu, eb = (ub >> 23) & 0xFFu, er = (ur >> 23) & 0xFFu;
    const bool two = (op <= 3 || op == 5);
    if (ea == 0xFFu || (two && eb == 0xFFu))
        ps2xAn1Ev(vu ? AN1_V_IN_NANHUGE : AN1_IN_NANHUGE, ua, ub, ur);
    if (er == 0xFFu)
        ps2xAn1Ev(vu ? ((ur & 0x7FFFFFu) ? AN1_V_NAN : AN1_V_INF) : ((ur & 0x7FFFFFu) ? AN1_F_NAN : AN1_F_INF), ua, ub, ur);
    else if (std::fabs(r) > 1.0e9f)
        ps2xAn1Ev(vu ? AN1_V_HUGE : AN1_F_HUGE, ua, ub, ur);
    if ((ea == 0u && (ua & 0x7FFFFFu)) || (two && eb == 0u && (ub & 0x7FFFFFu)))
        ps2xAn1Ev(vu ? AN1_V_DENORM_IN : AN1_F_DENORM_IN, ua, ub, ur);
    // Host result before the PS2 flush: a denormal means the guest result was flushed to zero.
    float hr;
    switch (op)
    {
    case 0: hr = a + b; break;
    case 1: hr = a - b; break;
    case 2: hr = a * b; break;
    case 3: hr = (b != 0.0f) ? a / b : 1.0f; break;
    case 4: hr = std::sqrt(std::fabs(a)); break;
    default: hr = (b != 0.0f) ? a / std::sqrt(std::fabs(b)) : 1.0f; break;
    }
    const uint32_t uh = an1Bits(hr);
    if (((uh >> 23) & 0xFFu) == 0u && (uh & 0x7FFFFFu))
        ps2xAn1Ev(vu ? AN1_V_DENORM_RES : AN1_F_DENORM_RES, ua, ub, ur);
    if ((op == 0 || op == 1) && ea != 0u && eb != 0u)
    {
        const int gap = static_cast<int>(ea) - static_cast<int>(eb);
        if (gap >= 24 || gap <= -24)
            ps2xAn1Ev(vu ? AN1_V_CANCEL : AN1_F_CANCEL, ua, ub, ur);
    }
    if (!vu)
    {
        if (op == 3 && eb == 0u)
            ps2xAn1Ev(AN1_F_DIV0, ua, ub, ur);
        if (op == 5 && eb == 0u)
            ps2xAn1Ev(AN1_F_RSQRT0, ua, ub, ur);
        if ((op == 4 && (ua & 0x80000000u) && ea != 0u) || (op == 5 && (ub & 0x80000000u) && eb != 0u))
            ps2xAn1Ev(AN1_F_SQRTNEG, ua, ub, ur);
    }
}

void ps2xAn1Fpu(int op, float a, float b, float r) // PROBE-AN1
{
    ps2xAn1Lane(false, op, a, b, r);
}

void ps2xAn1Vec(int op, __m128 a, __m128 b, __m128 r) // PROBE-AN1
{
    alignas(16) float la[4], lb[4], lr[4];
    _mm_store_ps(la, a);
    _mm_store_ps(lb, b);
    _mm_store_ps(lr, r);
    for (int i = 0; i < 4; ++i)
        ps2xAn1Lane(true, op, la[i], lb[i], lr[i]);
}

void ps2xAn1Store(uint32_t addr, const void *p, int bytes) // PROBE-AN1: key = guest pc of the store, a = address, b = lane index, r = bad lane bits
{
    uint32_t w[4];
    std::memcpy(w, p, static_cast<size_t>(bytes));
    for (int i = 0; i < bytes / 4; ++i)
    {
        const uint32_t m = w[i] & 0x7FFFFFFFu;
        const bool nan = m > 0x7F800000u && (w[i] >> 16) != 0xFFFFu && (w[i] >> 16) != 0x7FFFu;
        const bool huge = m >= 0x4E6E6B28u && m < 0x7F800000u; // |x| >= 1e9
        if (nan || huge)
        {
            ps2xAn1Ev(AN1_ST_BAD, addr, static_cast<uint32_t>(i), w[i]);
            return;
        }
    }
}

void ps2xAn1DumpAll() // PROBE-AN1
{
    std::lock_guard<std::mutex> lk(g_an1Mtx);
    std::vector<std::pair<uint64_t, uint64_t>> v; // count, key
    v.reserve(g_an1Map.size());
    for (const auto &kv : g_an1Map)
        v.emplace_back(kv.second.count, kv.first);
    std::sort(v.begin(), v.end(), [](const auto &x, const auto &y) { return x.first > y.first; });
    ps2xSafeLog("[an1] dump begin entries=%zu\n", v.size()); // PROBE-AN1d
    ps2xSafeLog("[an1] top 40 (pc, kind, count) of %zu\n", v.size());
    for (size_t i = 0; i < v.size() && i < 40; ++i)
        ps2xSafeLog("[an1] pc=0x%08x kind=%s count=%llu\n", static_cast<uint32_t>(v[i].second >> 8),
                    kAn1Names[(v[i].second & 0xFF) < AN1_KIND_COUNT ? (v[i].second & 0xFF) : 0], static_cast<unsigned long long>(v[i].first));
    for (const An1First &f : g_an1First)
        ps2xSafeLog("[an1-first] pc=0x%08x kind=%s a=%08x b=%08x r=%08x\n", f.pc,
                    kAn1Names[f.kind < AN1_KIND_COUNT ? f.kind : 0], f.a, f.b, f.r);
    ps2xSafeLog("[an1] dump end\n"); // PROBE-AN1d
    ps2xFlushLog(); // PROBE-AN1d
}

// PROBE-AN1c: frame-loop independent watcher (keys via GetAsyncKeyState, trigger files, 20 s auto dump when counters changed).
static void ps2xAn1Reset()
{
    {
        std::lock_guard<std::mutex> lk(g_an1Mtx);
        g_an1Map.clear();
        g_an1First.clear();
    }
    ps2xSafeLog("[an1] reset\n"); // PROBE-AN1d
    ps2xFlushLog();
}
static void ps2xAn1StartWatcher()
{
    std::thread([]() {
        const auto t0 = std::chrono::steady_clock::now();
        auto lastDump = t0;
        uint64_t lastSeq = 0;
        bool d9 = false, d10 = false;
        for (;;)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            const auto now = std::chrono::steady_clock::now();
#ifdef _WIN32
            const bool k9 = (GetAsyncKeyState(0x78) & 0x8000) != 0;  // VK_F9
            const bool k10 = (GetAsyncKeyState(0x79) & 0x8000) != 0; // VK_F10
            if (k9 && !d9)
                ps2xAn1Reset();
            if (k10 && !d10)
            {
                ps2xAn1DumpAll();
                lastDump = now;
                lastSeq = g_an1Seq;
            }
            d9 = k9;
            d10 = k10;
#endif
            std::error_code ec;
            if (std::filesystem::exists("an1_reset.txt", ec))
            {
                std::filesystem::remove("an1_reset.txt", ec);
                ps2xAn1Reset();
            }
            if (std::filesystem::exists("an1_dump.txt", ec))
            {
                std::filesystem::remove("an1_dump.txt", ec);
                ps2xAn1DumpAll();
                lastDump = now;
                lastSeq = g_an1Seq;
            }
            if (now - lastDump >= std::chrono::seconds(20))
            {
                lastDump = now;
                if (g_an1Seq != lastSeq)
                {
                    lastSeq = g_an1Seq;
                    ps2xSafeLog("[an1] auto dump t=%u s\n", // PROBE-AN1d
                                static_cast<unsigned>(std::chrono::duration_cast<std::chrono::seconds>(now - t0).count()));
                    ps2xAn1DumpAll();
                }
            }
        }
    }).detach();
}

// Called once per frame from the main loop: F10 dumps, F9 (PS2X_AN1_RESET=F9) or a file an1_reset.txt in cwd clears.
void ps2xAn1Poll(bool f9, bool f10)
{
    if (!g_an1)
        return;
    static const bool s_f9Reset = []() { const char *e = std::getenv("PS2X_AN1_RESET"); return e && e[0] == 'F' && e[1] == '9'; }();
    bool reset = s_f9Reset && f9;
    // PROBE-AN1b: callable from the raylib frame loop and from the SDL event poll (~1 kHz), so everything is time based.
    static auto s_lastFile = std::chrono::steady_clock::now();
    static auto s_lastDump = std::chrono::steady_clock::now();
    const auto now = std::chrono::steady_clock::now();
    if (now - s_lastFile >= std::chrono::milliseconds(250))
    {
        s_lastFile = now;
        std::error_code ec0;
        if (std::filesystem::exists("an1_reset.txt", ec0))
        {
            reset = true;
            std::error_code ec;
            std::filesystem::remove("an1_reset.txt", ec);
        }
    }
    if (f10 || now - s_lastDump >= std::chrono::seconds(30))
    {
        s_lastDump = now;
        ps2xAn1DumpAll();
    }
    if (reset)
    {
        std::lock_guard<std::mutex> lk(g_an1Mtx);
        g_an1Map.clear();
        g_an1First.clear();
        ps2xSafeLog("[an1] reset\n"); // PROBE-AN1d
        ps2xFlushLog();
    }
}
// ---- end PROBE-AN1 --------------------------------------------------------------------------------------------

void ps2xDevToggleMcChoice() // FIX-DK (FEAT-DE body, callable from SDL frontend)
{
    PS2Runtime *rt = s_activeRuntime.load(std::memory_order_acquire);
    int cur = g_mcPendingChoice.load(std::memory_order_relaxed);
    int next = 0;
    if (cur == 0 || cur == 1)
    {
        next = (cur == 0) ? 1 : 0;
    }
    else
    {
        uint32_t guestVal = 0;
        if (const uint8_t *rdram = rt ? rt->memory().getRDRAM() : nullptr)
        {
            std::memcpy(&guestVal, rdram + 0x00649910u, sizeof(uint32_t));
        }
        next = (guestVal == 0u) ? 1 : 0;
    }
    g_mcPendingChoice.store(next, std::memory_order_relaxed);
    ps2xSafeLog("[mc] pending=%s\n", (next == 0) ? "boy" : "girl");
}

void ps2xDumpEeRam() // PROBE-DR1
{
    PS2Runtime *rt = s_activeRuntime.load(std::memory_order_acquire);
    const uint8_t *rdram = rt ? rt->memory().getRDRAM() : nullptr;
    if (!rdram)
        return;

    static std::atomic<uint32_t> s_counter{0};
    const uint32_t n = s_counter.fetch_add(1, std::memory_order_relaxed) + 1u;

    std::error_code ec;
    std::filesystem::create_directories("logs", ec);

    char path[64];
    std::snprintf(path, sizeof(path), "logs/ramdump_%u.bin", n);
    if (FILE *f = std::fopen(path, "wb"))
    {
        std::fwrite(rdram, 1, PS2_RAM_SIZE, f);
        std::fclose(f);
        ps2xSafeLog("[ramdump] wrote %s\n", path);
    }
} // PROBE-DR1

// PROBE-WW1
uint32_t g_ps2wwBase = 0u;
uint32_t g_ps2wwLen = 0u;

static const bool g_ps2wwInit = []() {
    const char *env = std::getenv("PS2X_WWATCH");
    if (!env || !env[0])
        return false;
    char *end = nullptr;
    unsigned long base = std::strtoul(env, &end, 0);
    if (end == env || !end || *end != ':')
        return false;
    char *lenEnd = nullptr;
    unsigned long len = std::strtoul(end + 1, &lenEnd, 0);
    if (lenEnd == end + 1 || len == 0)
        return false;
    constexpr unsigned long kMaxLen = 0x100000ul;
    if (len > kMaxLen)
        len = kMaxLen;
    g_ps2wwBase = static_cast<uint32_t>(base) & 0x01FFFFFFu;
    g_ps2wwLen = static_cast<uint32_t>(len);
    return true;
}();

static std::mutex g_wwMtx;
static uint32_t g_wwHits = 0u;
static uint32_t g_wwLogged = 0u;
static std::unordered_map<std::string, uint32_t> g_wwSymHits;
static std::unordered_map<uint32_t, uint32_t> g_wwFn0Hits; // PROBE-WW3
static std::chrono::steady_clock::time_point g_wwLastSummary;
static bool g_wwAtExitRegistered = false;

// PROBE-WW2
static const uint32_t g_wwAfter = []() {
    const char *env = std::getenv("PS2X_WWATCH_AFTER");
    if (!env || !env[0])
        return 0u;
    char *end = nullptr;
    unsigned long v = std::strtoul(env, &end, 0);
    return (end != env) ? static_cast<uint32_t>(v) : 0u;
}();

static const uint32_t g_wwMax = []() {
    const char *env = std::getenv("PS2X_WWATCH_MAX");
    if (!env || !env[0])
        return 400u;
    char *end = nullptr;
    unsigned long v = std::strtoul(env, &end, 0);
    if (end == env)
        return 400u;
    if (v < 1ul)
        v = 1ul;
    if (v > 200000ul)
        v = 200000ul;
    return static_cast<uint32_t>(v);
}();

static const bool g_wwSize4 = []() {
    const char *env = std::getenv("PS2X_WWATCH_SIZE4");
    return env && std::strcmp(env, "1") == 0;
}(); // PROBE-WW2

static void ps2xWwatchDumpSummaryLocked()
{
    for (const auto &kv : g_wwSymHits)
    {
        ps2xSafeLog("[wwatch] summary sym=%s hits=%u\n", kv.first.c_str(), kv.second);
    }
    for (const auto &kv : g_wwFn0Hits) // PROBE-WW3
    {
        ps2xSafeLog("[wwatch] summary fn0=0x%08x hits=%u\n", kv.first, kv.second);
    }
}

static void ps2xWwatchAtExit()
{
    std::lock_guard<std::mutex> lk(g_wwMtx);
    ps2xWwatchDumpSummaryLocked();
}

#ifdef _MSC_VER
__declspec(noinline)
#else
__attribute__((noinline))
#endif
void ps2xGuestWriteHit(uint32_t addr, uint32_t size, uint64_t val)
{
    if (g_wwSize4 && size != 4u) // PROBE-WW2
        return;

    PS2Runtime *rt = s_activeRuntime.load(std::memory_order_acquire); // PROBE-WW2
    const uint32_t vbl = rt ? static_cast<uint32_t>(rt->eeScheduler().currentVSyncTick()) : 0u;
    if (vbl < g_wwAfter) // PROBE-WW2
        return;

#ifdef _MSC_VER
    void *ra = _ReturnAddress();
#else
    void *ra = __builtin_return_address(0);
#endif
    char nameBuf[256]{};
    unsigned int symOff = 0u;
#ifdef _WIN32
    const char *symName = ps2xResolveHostSym(ra, nameBuf, sizeof(nameBuf), symOff);
#else
    const char *symName = "?";
#endif

    float fval = 0.0f;
    const uint32_t u32 = static_cast<uint32_t>(val);
    std::memcpy(&fval, &u32, sizeof(fval));

    // PROBE-WW3: 3 most recent entries of thread_local g_dispatchHistory (newest first) + guest sp/ra
    const DispatchHistory &dh = g_dispatchHistory;
    const uint32_t dhCap = static_cast<uint32_t>(dh.pcs.size());
    const uint32_t dhCount = dh.wrapped ? dhCap : dh.next;
    auto recentFn = [&](uint32_t ago) -> uint32_t {
        return (ago < dhCount) ? dh.pcs[(dh.next + dhCap - 1u - ago) % dhCap] : 0u;
    };
    const uint32_t fn0 = recentFn(0u);
    const uint32_t fn1 = recentFn(1u);
    const uint32_t fn2 = recentFn(2u);
    uint32_t guestSp = 0u;
    uint32_t guestRa = 0u;
    uint32_t gPc = 0u, gA0 = 0u, gA1 = 0u, gA2 = 0u, gA3 = 0u; // PROBE-WW4
    R5900Context *wwCtx = g_fnReplayCtx.load(std::memory_order_acquire); // PROBE-WW4
    if (!wwCtx && rt) wwCtx = rt->eeScheduler().currentContext(); // PROBE-WW4
    if (R5900Context *ctx = wwCtx)
    {
        guestSp = static_cast<uint32_t>(_mm_extract_epi32(ctx->r[29], 0));
        guestRa = static_cast<uint32_t>(_mm_extract_epi32(ctx->r[31], 0));
        gPc = ctx->pc; // PROBE-WW4
        gA0 = static_cast<uint32_t>(_mm_extract_epi32(ctx->r[4], 0)); // PROBE-WW4
        gA1 = static_cast<uint32_t>(_mm_extract_epi32(ctx->r[5], 0)); // PROBE-WW4
        gA2 = static_cast<uint32_t>(_mm_extract_epi32(ctx->r[6], 0)); // PROBE-WW4
        gA3 = static_cast<uint32_t>(_mm_extract_epi32(ctx->r[7], 0)); // PROBE-WW4
    }

    std::lock_guard<std::mutex> lk(g_wwMtx);
    if (!g_wwAtExitRegistered)
    {
        g_wwAtExitRegistered = true;
        g_wwLastSummary = std::chrono::steady_clock::now();
        std::atexit(ps2xWwatchAtExit);
    }
    const uint32_t hitIdx = ++g_wwHits;
    const uint32_t symHitIdx = ++g_wwSymHits[symName]; // PROBE-WW2
    ++g_wwFn0Hits[fn0]; // PROBE-WW3
    if (g_wwLogged < g_wwMax) // PROBE-WW2
    {
        ++g_wwLogged;
        ps2xSafeLog("[wwatch] #%u addr=0x%08x size=%u val=0x%llx float=%g sym=%s+0x%x hostra=%p vbl=%u n=%u fn0=0x%08x fn1=0x%08x fn2=0x%08x sp=0x%08x ra=0x%08x pc=0x%08x a0=0x%08x a1=0x%08x a2=0x%08x a3=0x%08x\n", // PROBE-WW2 // PROBE-WW3 // PROBE-WW4
                    hitIdx, addr, size, static_cast<unsigned long long>(val),
                    static_cast<double>(fval), symName, symOff, ra, vbl, symHitIdx,
                    fn0, fn1, fn2, guestSp, guestRa, gPc, gA0, gA1, gA2, gA3);
    }
    const auto now = std::chrono::steady_clock::now();
    if (now - g_wwLastSummary >= std::chrono::seconds(10))
    {
        g_wwLastSummary = now;
        ps2xWwatchDumpSummaryLocked();
    }
} // PROBE-WW1

