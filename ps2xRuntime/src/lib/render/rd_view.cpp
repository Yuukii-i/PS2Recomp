// FEAT-RD1: Direct geometry view from the VU1 scene buffer via OpenGL/rlgl.
#include <unordered_map>
#include <cstring>
#include "raylib.h"
#include "rd_gfx.h" // RDG1
#include "rd_enhance.h" // FEAT-ENH1
#include "rd_scenery.h" // FEAT-SCN7
#ifdef _WIN32
extern "C" __declspec(dllimport) int __stdcall QueryPerformanceCounter(long long *lpPerformanceCount); // FIX-RD90
extern "C" __declspec(dllimport) int __stdcall QueryPerformanceFrequency(long long *lpFrequency); // FIX-RD90
#endif
#include <cstdlib> // FIX-T221
static int g_rdAlwaysFunc = 0; // FEAT-RD20 // FIX-T221: 0 = LEQUAL, 1 = ALWAYS, 2 = LESS (was bool)
static bool rdT221GreaterOn() // FIX-T221
{
    static const bool on = [] { const char *e = std::getenv("PS2X_RD_2DGREATER"); return !(e && e[0] == '0'); }();
    return on;
}

#include <algorithm>
#include <atomic> // FEAT-RD8
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstdio> // PROBE-RD24
#include <string> // PROBE-RD24
#include <map> // PROBE-RD26
#include <tuple> // PROBE-RD29
#include <algorithm> // PROBE-RD26
#include <cmath> // FIX-P1
#include <deque> // FIX-T88
#include <mutex>
#include <vector>

extern void ps2xSafeLog(const char *fmt, ...); // FEAT-RD1
extern "C" double ps2xProbeNowMs(); // PROBE-STALL2
extern std::atomic<uint64_t> g_mem4CpuShrinks; // FIX-MEM4
static uint64_t g_mem4GpuShrinks = 0ull; // FIX-MEM4
static inline bool ringShrinkOn() // FIX-MEM4
{
    static const bool s_on = []() { // FIX-MEM4
        const char *e = std::getenv("PS2X_RING_SHRINK"); // FIX-MEM4
        return !(e && e[0] == '0' && e[1] == '\0'); // FIX-MEM4
    }(); // FIX-MEM4
    return s_on; // FIX-MEM4
}
extern void ps2xCadenceRecordPic(uint64_t seq, uint64_t seq3d, uint64_t seq2d, int64_t step, int stepBucket, int why); // FIX-T88
extern unsigned int ps2xRdGetTextureForBatch(uint32_t serial, uint64_t tex0, uint64_t texa); // FEAT-RD5
extern bool ps2xRdIsUniformBlackTex(uint32_t serial); // FIX-T217
extern const uint8_t *ps2xEeRdram(); // FIX-T201d
#if defined(PS2X_HAS_SDL3)
namespace rdgfx_vk
{
bool active();
void setFog(float, float, float, float);
// FIX-TV: Vulkan end-of-frame snapshot helpers
void setTvSnapCapture(bool capture);
bool getTvSnapTex(uint32_t &outTexId, int &outW, int &outH);
void clearTvSnapValid();
void resetTvSnap();
}
namespace rdgfx // FIX-T191
{
bool drawHybridDof(const float *maskDepths, const float *maskAlphas, const uint8_t *maskAlways, uint32_t maskCount,
                   const float *compDepths, const float *compFixes, const uint8_t *compAlways, uint32_t compCount,
                   uint32_t comp44Count, float comp44Alpha, bool zLessEqual, int levels,
                   int vx, int vy, int vw, int vh); // FIX-T194
bool drawCsBlur(const RdEnhanceFrame &frame); // FEAT-T222
} // namespace rdgfx
#else
// FEAT-ENH1: no-op fallback for non-Vulkan builds
void ps2xEnhanceApply(const RdEnhanceFrame &frame) { (void)frame; }
bool ps2xEnhanceFgImages(RdEnhanceFgImages &out) { out = RdEnhanceFgImages{}; return false; } // FEAT-FSR1
bool ps2xRdSunLastDir(float outDir[3], float outCam[3]) { (void)outDir; (void)outCam; return false; } // FEAT-LIGHT1
void ps2xRdProbeTexSamples(uint32_t, uint32_t, uint64_t) {} // DIAG-PSUN1
bool ps2xRdProbeTexPop(uint64_t *, uint32_t *, uint8_t *) { return false; } // DIAG-PSUN1
namespace rdgfx // FIX-T191
{
static inline bool drawHybridDof(const float *, const float *, const uint8_t *, uint32_t,
                                 const float *, const float *, const uint8_t *, uint32_t,
                                 uint32_t, float, bool, int, int, int, int, int) { return false; } // FIX-T194
static inline bool drawCsBlur(const RdEnhanceFrame &) { return false; } // FEAT-T222
} // namespace rdgfx
#endif

// FEAT-T222: cutscene motion blur wanted this frame (feature on AND a story cutscene is active, or forced for tests)
bool ps2xCsBlurWanted()
{
    static const bool s_on = []() {
        extern void ps2xLoadConfig();
        ps2xLoadConfig();
        const char *e = std::getenv("PS2X_CS_BLUR");
        return !(e && e[0] == '0');
    }();
    if (!s_on)
        return false;
    static const bool s_force = []() {
        const char *e = std::getenv("PS2X_CS_BLUR_FORCE");
        return e && e[0] == '1';
    }();
    if (s_force)
        return true;
    const uint8_t *const rdram = ps2xEeRdram();
    if (rdram == nullptr)
        return false;
    const uint8_t b1 = *reinterpret_cast<const volatile uint8_t *>(rdram + 0x74B226u);
    const uint8_t b2 = *reinterpret_cast<const volatile uint8_t *>(rdram + 0x6493C0u);
    return b1 != 0u && b2 != 0u; // same signal as cutsceneActive
}

// PROBE-PACE2
static inline bool pace2Enabled()
{
    static const bool s_on = []() {
        const char *e = std::getenv("PS2X_PACE_LOG");
        return e && e[0] == '1';
    }();
    return s_on;
}
static inline int64_t pace2QpcNow()
{
#ifdef _WIN32
    long long t = 0;
    QueryPerformanceCounter(&t);
    return static_cast<int64_t>(t);
#else
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
#endif
}
struct Pace2Scope
{
    int64_t *dst;
    int64_t t0;
    explicit Pace2Scope(int64_t &target, bool on) : dst(on ? &target : nullptr), t0(on ? pace2QpcNow() : 0) {}
    ~Pace2Scope()
    {
        if (dst)
            *dst += (pace2QpcNow() - t0);
    }
    Pace2Scope(const Pace2Scope &) = delete;
    Pace2Scope &operator=(const Pace2Scope &) = delete;
};
static struct Pace2RdState
{
    int64_t total = 0;
    int64_t b1 = 0;
    int64_t b2 = 0;
    int64_t b3 = 0;
    int64_t b4 = 0;
    int64_t b5 = 0;
} g_pace2Rd;
extern "C" void ps2xRdPace2Take(int64_t *out6)
{
    out6[0] = g_pace2Rd.total;
    out6[1] = g_pace2Rd.b1;
    out6[2] = g_pace2Rd.b2;
    out6[3] = g_pace2Rd.b3;
    out6[4] = g_pace2Rd.b4;
    out6[5] = g_pace2Rd.b5;
    g_pace2Rd = Pace2RdState{};
}
static inline bool fg6StateCacheEnabled() // FEAT-FG6
{
    static const bool s_on = []() {
        const char *e = std::getenv("PS2X_RD_STATECACHE");
        return e && e[0] == '1';
    }();
    return s_on;
}
// PROBE-FG5
static inline bool fg5DrawProfEnabled()
{
    static const bool s_on = []() {
        const char *e = std::getenv("PS2X_RD_DRAWPROF");
        return e && e[0] == '1';
    }();
    return s_on;
}
static inline int64_t fg5QpcNow()
{
#ifdef _WIN32
    long long t = 0;
    QueryPerformanceCounter(&t);
    return static_cast<int64_t>(t);
#else
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
#endif
}
static inline double fg5QpcToMs(int64_t ticks)
{
#ifdef _WIN32
    static const double s_invFreqMs = []() {
        long long f = 0;
        QueryPerformanceFrequency(&f);
        return (f > 0) ? (1000.0 / static_cast<double>(f)) : 1.0;
    }();
    return static_cast<double>(ticks) * s_invFreqMs;
#else
    return static_cast<double>(ticks) * 1e-6;
#endif
}
struct Fg5DrawProfAcc
{
    uint32_t frames = 0;
    int64_t totalTicks = 0;
    int64_t uploadTicks = 0;
    int64_t prepTicks = 0; // FEAT-FG6
    int64_t texLookupTicks = 0;
    int64_t stateBindTicks = 0;
    int64_t uniformsTicks = 0;
    int64_t drawCallsTicks = 0;
    int64_t other2DTicks = 0;
    int64_t submitTicks = 0;
    uint64_t nBatches = 0;
    uint64_t nDraws = 0;
    uint64_t nTexBinds = 0;
    uint64_t nStateChanges = 0;
    uint64_t nUniformUpdates = 0;
    uint64_t skippedState = 0; // FEAT-FG6
    uint64_t skippedUniform = 0; // FEAT-FG6
    uint64_t mergedDraws = 0; // FEAT-FG6
    uint64_t chgTex = 0;
    uint64_t chgAlpha = 0;
    uint64_t chgTest = 0;
    uint64_t chgPrim = 0;
    uint64_t chgZbuf = 0;
    uint64_t chgFog = 0;
    uint64_t chgFrame = 0; // PROBE-FG7
    uint64_t chgClamp = 0; // PROBE-FG7
    uint64_t chgTex1 = 0; // PROBE-FG7
    uint64_t chgTexa = 0; // PROBE-FG7
    uint64_t chgVpS0 = 0; // PROBE-FG7
    uint64_t chgVpS1 = 0; // PROBE-FG7
    uint64_t chgVpO0 = 0; // PROBE-FG7
    uint64_t chgVpO1 = 0; // PROBE-FG7
    uint64_t chgCamHash = 0; // PROBE-FG7
    uint64_t chgDisc = 0; // PROBE-FG7
    uint64_t chgPipeKey = 0; // PROBE-FG7
    uint64_t chgBlend = 0; // PROBE-FG7
    uint64_t chgDepthFunc = 0; // PROBE-FG7
    uint64_t chgScissor = 0; // PROBE-FG7
    uint64_t chgPcUpdates = 0; // PROBE-FG7
    uint64_t chgPcBytes = 0; // PROBE-FG7
    int64_t prepFiltersTicks = 0; // PROBE-FG7
    int64_t prepTexKeyTicks = 0; // PROBE-FG7
    int64_t prepVertexFixTicks = 0; // PROBE-FG7
    uint64_t fg8PcWordHist[32] = {}; // PROBE-FG8
    int64_t fg9PipeLookTicks = 0; // PROBE-FG9
    int64_t fg9BindPipeTicks = 0; // PROBE-FG9
    int64_t fg9BindDescTicks = 0; // PROBE-FG9
    int64_t fg9BindVbIbTicks = 0; // PROBE-FG9
    int64_t fg9DynStateTicks = 0; // PROBE-FG9
    int64_t fg9PushConstTicks = 0; // PROBE-FG9
    uint64_t fg9PipeLookCnt = 0; // PROBE-FG9
    uint64_t fg9PipeMissCnt = 0; // PROBE-FG9
    uint64_t fg9BindPipeCnt = 0; // PROBE-FG9
    uint64_t fg9BindDescCnt = 0; // PROBE-FG9
    uint64_t fg9BindVbIbCnt = 0; // PROBE-FG9
    uint64_t fg9DynStateCnt = 0; // PROBE-FG9
    uint64_t fg9PushConstCnt = 0; // PROBE-FG9
    uint32_t fg10ExtraReplay = 0; // FEAT-FG10
    uint32_t fg10ExtraFull = 0; // FEAT-FG10
    int64_t fg10ReplayTicks = 0; // FEAT-FG10
    int64_t fg10RecordTicks = 0; // FIX-FG10c
    std::chrono::steady_clock::time_point secStart{};
};
static Fg5DrawProfAcc g_fg5Prof;
static bool g_fg5In3d = false;
struct Fg7FieldPairs // PROBE-FG7
{
    uint64_t count = 0;
    uint64_t oldV[8] = {};
    uint64_t newV[8] = {};
    uint8_t nPairs = 0;
    void record(uint64_t o, uint64_t n)
    {
        ++count;
        if (nPairs >= 8) return;
        for (uint8_t i = 0; i < nPairs; ++i)
            if (oldV[i] == o && newV[i] == n) return;
        oldV[nPairs] = o;
        newV[nPairs] = n;
        ++nPairs;
    }
};
enum Fg7ChgId // PROBE-FG7
{
    FG7_TEX0 = 0, FG7_ALPHA, FG7_TEST, FG7_FRAME, FG7_ZBUF, FG7_PRIM,
    FG7_CLAMP, FG7_TEX1, FG7_TEXA, FG7_VPS0, FG7_VPS1, FG7_VPO0, FG7_VPO1,
    FG7_CAMHASH, FG7_FOGCOL, FG7_DISC, FG7_PIPEKEY, FG7_BLEND, FG7_DEPTHFUNC, FG7_SCISSOR,
    FG7_NUM_FIELDS
};
static const char *const kFg7FieldNames[FG7_NUM_FIELDS] = { // PROBE-FG7
    "tex0", "alpha", "test", "frame", "zbuf", "prim",
    "clamp", "tex1", "texa", "vpS0", "vpS1", "vpO0", "vpO1",
    "camHash", "fogcol", "disc", "pipeKey", "blend", "depthFunc", "scissor"
};
struct Fg7Top3Tracker // PROBE-FG7
{
    Fg7FieldPairs fields[FG7_NUM_FIELDS];
    std::chrono::steady_clock::time_point winStart{};
};
static Fg7Top3Tracker g_fg7Top3;
extern "C" void ps2xRdDrawProfAddFg7Pc(uint64_t pcUpdates, uint64_t pcBytes) // PROBE-FG7
{
    g_fg5Prof.chgPcUpdates += pcUpdates;
    g_fg5Prof.chgPcBytes += pcBytes;
}
static const char *const kFg8PcWordNames[32] = { // PROBE-FG8
    "uFlip[0]", "uFlip[1]", "uFlip[2]", "uFlip[3]",
    "uVpA[0]", "uVpA[1]", "uVpA[2]", "uVpA[3]",
    "uVpB[0]", "uVpB[1]", "uVpB[2]", "uVpB[3]",
    "uFbSize[0]", "uFbSize[1]", "uVpZ[0]", "uVpZ[1]",
    "uZBias", "uFixAlpha", "uMode2d", "uAtst",
    "uAref", "uAtInvert", "uTex", "uTfx",
    "uTcc", "uPalMode", "uPalFallback", "_pad0",
    "uFog[0]", "uFog[1]", "uFog[2]", "uFog[3]"
};
struct Fg8PcWordPairs // PROBE-FG8
{
    uint64_t count = 0;
    uint32_t oldV[6] = {};
    uint32_t newV[6] = {};
    uint8_t nPairs = 0;
    void record(uint32_t o, uint32_t n)
    {
        ++count;
        if (nPairs >= 6) return;
        for (uint8_t i = 0; i < nPairs; ++i)
            if (oldV[i] == o && newV[i] == n) return;
        oldV[nPairs] = o;
        newV[nPairs] = n;
        ++nPairs;
    }
};
static Fg8PcWordPairs g_fg8Pc5s[32]; // PROBE-FG8
extern "C" void ps2xRdDrawProfAddFg8PcWord(uint32_t wordIdx, uint32_t oldVal, uint32_t newVal) // PROBE-FG8
{
    if (wordIdx >= 32u) return;
    ++g_fg5Prof.fg8PcWordHist[wordIdx];
    g_fg8Pc5s[wordIdx].record(oldVal, newVal);
}
extern "C" bool ps2xRdDrawProfIn3d()
{
    return g_fg5In3d;
}
extern "C" void ps2xRdDrawProfAddVk(int64_t stateBindTicks, int64_t uniformTicks, int64_t drawCallTicks,
                                    uint64_t nStateChanges, uint64_t nUniformUpdates, uint64_t nDraws)
{
    g_fg5Prof.stateBindTicks += stateBindTicks;
    g_fg5Prof.uniformsTicks += uniformTicks;
    g_fg5Prof.drawCallsTicks += drawCallTicks;
    g_fg5Prof.nStateChanges += nStateChanges;
    g_fg5Prof.nUniformUpdates += nUniformUpdates;
    g_fg5Prof.nDraws += nDraws;
}
extern "C" void ps2xRdDrawProfAddFg6(uint64_t skippedState, uint64_t skippedUniform) // FEAT-FG6
{
    g_fg5Prof.skippedState += skippedState;
    g_fg5Prof.skippedUniform += skippedUniform;
}
extern "C" void ps2xRdDrawProfAddFg9Bind(int64_t pipeLookTicks, uint64_t pipeLookCnt, uint64_t pipeMissCnt,
                                         int64_t bindPipeTicks, uint64_t bindPipeCnt,
                                         int64_t bindDescTicks, uint64_t bindDescCnt,
                                         int64_t bindVbIbTicks, uint64_t bindVbIbCnt,
                                         int64_t dynStateTicks, uint64_t dynStateCnt,
                                         int64_t pushConstTicks, uint64_t pushConstCnt) // PROBE-FG9
{
    g_fg5Prof.fg9PipeLookTicks += pipeLookTicks;
    g_fg5Prof.fg9PipeLookCnt += pipeLookCnt;
    g_fg5Prof.fg9PipeMissCnt += pipeMissCnt;
    g_fg5Prof.fg9BindPipeTicks += bindPipeTicks;
    g_fg5Prof.fg9BindPipeCnt += bindPipeCnt;
    g_fg5Prof.fg9BindDescTicks += bindDescTicks;
    g_fg5Prof.fg9BindDescCnt += bindDescCnt;
    g_fg5Prof.fg9BindVbIbTicks += bindVbIbTicks;
    g_fg5Prof.fg9BindVbIbCnt += bindVbIbCnt;
    g_fg5Prof.fg9DynStateTicks += dynStateTicks;
    g_fg5Prof.fg9DynStateCnt += dynStateCnt;
    g_fg5Prof.fg9PushConstTicks += pushConstTicks;
    g_fg5Prof.fg9PushConstCnt += pushConstCnt;
}
extern void ps2xRdBt2SetKind(int kind); // PROBE-BT2
extern bool ps2xRdIsDisplayFbp(uint32_t fbp); // FEAT-RD19
extern bool ps2xRdHasDisplayFbp(); // FEAT-RD19
enum RdDofKind { kDofNone = 0, kDofCopy = 1, kDofMask = 2, kDofComposite = 3 }; // FIX-T181
static inline RdDofKind rdClassifyDofBatch(uint64_t prim, uint64_t tex0, uint64_t frame, uint64_t alpha, uint64_t test) // FIX-T181
{
    if (((prim >> 4) & 1ull) == 0ull)
    {
        const bool isMask = (((prim >> 6) & 1ull) != 0ull) &&
                            ((alpha & 0xFFull) == 0x64ull) &&
                            (((alpha >> 32) & 0xFFull) == 0ull) &&
                            ((test & 0x300Full) == 0x1001ull);
        return isMask ? kDofMask : kDofNone;
    }
    const uint32_t psm = static_cast<uint32_t>((tex0 >> 20) & 0x3Full);
    if (psm != 0u)
        return kDofNone;
    const uint32_t fbp = static_cast<uint32_t>(frame & 0x1FFull);
    const uint32_t tbp0 = static_cast<uint32_t>(tex0 & 0x3FFFull);
    const uint32_t tw = static_cast<uint32_t>((tex0 >> 26) & 0xFull);
    const uint32_t th = static_cast<uint32_t>((tex0 >> 30) & 0xFull);
    if (fbp == 0x150u)
    {
        if (tbp0 == 0x2A00u && tw == 10u && th == 10u)
            return kDofCopy;
        if ((tbp0 & 31u) == 0u)
        {
            const uint32_t srcFbp = tbp0 >> 5;
            if (srcFbp != 0x150u && ps2xRdIsDisplayFbp(srcFbp))
                return kDofCopy;
        }
        return kDofNone;
    }
    if (tbp0 == 0x2A00u && tw == 10u && th == 10u)
        return kDofComposite;
    return kDofNone;
}
// FIX-T191: convert GS sprite Z to rd [0,1] depth using the exact rd.vert uMode2d==2 mapping
static inline float rdGsZToDepth(float gsZ, float vpScaleZ, float vpOffsetZ, float flipZ)
{
    if (std::fabs(vpScaleZ) <= 1e-6f)
        return 0.5f;
    const float ndcZ = std::clamp(((gsZ - vpOffsetZ) / vpScaleZ) * flipZ, -1.0f, 1.0f);
    return (ndcZ + 1.0f) * 0.5f;
}
static inline bool rdDofNativeOn() // FIX-T181
{
    static const bool s_on = []() {
        extern void ps2xLoadConfig();
        ps2xLoadConfig();
        const char *e = std::getenv("PS2X_RD_DOF");
        return !(e && e[0] == '0');
    }();
    return s_on;
}
static inline bool rdDofNative2dOn() // FIX-T181
{
    return rdDofNativeOn();
}

static inline bool rdDofSkipOn() // T144: default ON, PS2X_RD_DOFSKIP=0 disables
{
    static const bool s_on = []() {
        const char *e = std::getenv("PS2X_RD_DOFSKIP");
        return !(e && e[0] == '0');
    }();
    return s_on;
}

static inline bool rdIsDofSkipBatch(uint64_t prim, uint64_t tex0, uint64_t frame, uint64_t alpha, uint64_t test) // T144 // FIX-T146
{
    if (((prim >> 4) & 1ull) == 0ull)
    {
        return (((prim >> 6) & 1ull) != 0ull) &&
               ((alpha & 0xFFull) == 0x64ull) &&
               (((alpha >> 32) & 0xFFull) == 0ull) &&
               ((test & 0x300Full) == 0x1001ull); // FIX-T146
    }
    const uint32_t psm = static_cast<uint32_t>((tex0 >> 20) & 0x3Full);
    if (psm != 0u)
        return false;
    const uint32_t tbp0 = static_cast<uint32_t>(tex0 & 0x3FFFull);
    const uint32_t tw = static_cast<uint32_t>((tex0 >> 26) & 0xFull);
    const uint32_t th = static_cast<uint32_t>((tex0 >> 30) & 0xFull);
    if (tbp0 == 0x2A00u && tw == 10u && th == 10u)
        return true;
    const uint32_t fbp = static_cast<uint32_t>(frame & 0x1FFull);
    if (fbp == 0x150u && (tbp0 & 31u) == 0u)
    {
        const uint32_t srcFbp = tbp0 >> 5;
        if (srcFbp != 0x150u && ps2xRdIsDisplayFbp(srcFbp))
            return true;
    }
    return false;
}

extern bool ps2xRdLookupState(uint32_t serial, uint64_t &prim, uint64_t &alpha, uint64_t &test, uint64_t &frame,
                              uint64_t &zbuf, uint64_t &tex0, uint64_t &tex1, uint64_t &clamp, uint64_t &texa, uint64_t &fba); // FEAT-RD17
extern bool ps2xRdLookupXyoff(uint32_t serial, uint64_t &xyoff); // FEAT-RD21
extern bool ps2xRdLookupScissor(uint32_t serial, uint64_t &scis); // FEAT-RD22
extern bool ps2xRdIsMainPass(uint32_t fbp, uint64_t xyoffset); // FEAT-RD23
extern uint64_t ps2xRdMainXyoff(); // FEAT-RD23
extern void ps2xRdSunSampleRect(float x0, float y0, float x1, float y1, float fbW, float fbH); // FIX-SUN1
extern void ps2xRdSunApplyAlpha(); // FIX-SUN1
extern void ps2xRdSunApplyAlphaForce(); // PROBE-SUN
extern bool ps2xRdIsFbFeedback(uint32_t serial); // FEAT-RD28b
extern uint32_t ps2xRdFbPageRanges(uint32_t *first, uint32_t *last); // FIX-RD79
extern bool ps2xRdGetClutRgba256(uint64_t tex0, uint64_t texa, uint32_t out[256]); // FIX-RD82B
extern uint32_t ps2xRdE8eStateHead(uint32_t *writesOut); // PROBE-E8e
extern uint32_t ps2xRdE8eSlotSerial(uint32_t serial); // PROBE-E8e
static const bool s_stateLogOn = []{ // PROBE-E8e
    const char *e = std::getenv("PS2X_RD_STATELOG");
    return e && e[0] == '1';
}();
static uint32_t s_e8eBatches3d = 0u; // PROBE-E8e
static uint32_t s_e8eNoState = 0u; // PROBE-E8e
static uint32_t s_e8eGsOkFalse = 0u; // PROBE-E8e
static uint32_t s_e8eWrapped = 0u; // PROBE-E8e
static uint32_t s_e8eNeverWritten = 0u; // PROBE-E8e
static uint32_t s_e8eZero = 0u; // PROBE-E8e
static uint32_t s_e8eMinKick = ~0u; // PROBE-E8e
static uint32_t s_e8eMaxKick = 0u; // PROBE-E8e
extern uint64_t g_ps2xGuestFlipSeq; // PROBE-E7b
static uint32_t s_fbFeedbackSkipped = 0u; // FEAT-RD28b
static uint32_t s_fbTexUsed = 0u; // FIX-RD79
static uint32_t s_fbTexCopies = 0u; // FIX-RD79
static uint32_t s_fbTexFrozen = 0u; // FIX-RD86
static uint32_t s_fbCopySkip = 0u; // FIX-RD87
static unsigned int s_prevTexId = 0u; // FIX-RD79
static unsigned int s_sceneTexId = 0u, s_sceneFbo = 0u; // FIX-PA5
static int s_sceneW = 0, s_sceneH = 0; // FIX-PA5
static bool s_sceneFilled = false; // FIX-PA5
static int s_prevW = 0, s_prevH = 0; // FXC1
static bool s_prevFilled = false; // FXC1
static uint64_t s_prevFlipSeq = 0ull; // PROBE-E7b
static uint64_t s_publishedSinceFill = 0ull; // PROBE-E7b
static unsigned int s_lastSceneTexId = 0u; // FIX-RD85
static bool s_lastSceneFilled = false; // FIX-RD85
static uint32_t s_fbTexLastCopies = 0u; // FIX-RD85
static uint32_t s_fbTexBlendCount = 0u; // FIX-RD80
static float s_fbTexLastF = 1.0f; // FIX-RD80
static uint32_t s_fbTexPal = 0u; // FIX-RD82B
static uint32_t s_fbTexPalFail = 0u; // FIX-RD82B
static uint32_t s_fbTexPalFb = 0u; // FIX-RD84
static uint32_t s_fbTexAlphaFix = 0u; // FIX-RD82J
static uint32_t s_psm27WhyOff = 0u; // PROBE-RD82C
static uint32_t s_psm27WhyNoPrev = 0u; // PROBE-RD82C
static uint32_t s_psm27WhyNotFb = 0u; // PROBE-RD82C
static uint32_t s_psm27WhyDispFbp = 0u; // PROBE-RD82C
static uint32_t s_psm27WhyBadPsm = 0u; // PROBE-RD82C
static uint32_t s_psm27WhyNoRange = 0u; // PROBE-RD82C
static uint32_t s_psm27Ok = 0u; // PROBE-RD82C
static uint32_t s_nextFrameTrim = 0u; // FIX-RD88
static uint32_t s_nextFrameSkip = 0u; // FIX-RD88B
static std::atomic<uint32_t> s_rdDisplayBlendBits{0x3F800000u}; // FIX-RD80

void ps2xRdSetDisplayBlend(float f) // FIX-RD80
{
    uint32_t bits = 0x3F800000u;
    std::memcpy(&bits, &f, sizeof(bits));
    s_rdDisplayBlendBits.store(bits, std::memory_order_release);
}

static float rdGetDisplayBlend() // FIX-RD80
{
    const uint32_t bits = s_rdDisplayBlendBits.load(std::memory_order_acquire);
    float f = 1.0f;
    std::memcpy(&f, &bits, sizeof(f));
    return f;
}

static bool rdFbTexOn() // FIX-RD79
{
    static const bool s_on = []() {
        extern void ps2xLoadConfig();
        ps2xLoadConfig();
        const char *e = std::getenv("PS2X_RD_FBTEX");
        return e && e[0] == '1';
    }();
    return s_on;
}

static bool rdFbTexSubstOn() // FIX-RD80
{
    static const bool s_on = []() {
        extern void ps2xLoadConfig();
        ps2xLoadConfig();
        const char *e = std::getenv("PS2X_RD_FBTEX_SUBST");
        return !(e && e[0] == '0');
    }();
    return s_on;
}
static bool rdFbTexAnyPsmOn() // FIX-RD82
{
    static const bool s_on = []() {
        extern void ps2xLoadConfig();
        ps2xLoadConfig();
        const char *e = std::getenv("PS2X_RD_FBTEX_ANYPSM");
        return !(e && e[0] == '0');
    }();
    return s_on;
}
static bool rdFbTexPalOn() // FIX-RD82B
{
    static const bool s_on = []() {
        extern void ps2xLoadConfig();
        ps2xLoadConfig();
        const char *e = std::getenv("PS2X_RD_FBTEX_PAL");
        return !(e && e[0] == '0');
    }();
    return s_on;
}
static bool rdFbTexPalFbOn() // FIX-RD84B
{
    static const bool s_on = []() {
        extern void ps2xLoadConfig();
        ps2xLoadConfig();
        const char *e = std::getenv("PS2X_RD_FBTEX_PALFB");
        return !(e && e[0] == '0');
    }();
    return s_on;
}
static bool rdFbTexCtOn() // FIX-RD82H
{
    static const bool s_on = []() {
        extern void ps2xLoadConfig();
        ps2xLoadConfig();
        const char *e = std::getenv("PS2X_RD_FBTEX_CT");
        return e && e[0] == '1';
    }();
    return s_on;
}
static bool rdFbTexLastOn() // FIX-RD85 // FIX-RD86
{
    static const bool s_on = []() {
        extern void ps2xLoadConfig();
        ps2xLoadConfig();
        const char *e = std::getenv("PS2X_RD_FBTEX_LAST");
        return e && e[0] == '1'; // FIX-RD86: default 0 (LASTSCENE off)
    }();
    return s_on;
}
static uint32_t rdFbTexLast3dMin() // FIX-RD85B
{
    static const uint32_t s_min = []() -> uint32_t {
        extern void ps2xLoadConfig();
        ps2xLoadConfig();
        const char *e = std::getenv("PS2X_RD_LAST3D");
        if (e && e[0] != '\0')
        {
            const long v = std::strtol(e, nullptr, 10);
            if (v >= 0)
                return static_cast<uint32_t>(v);
        }
        return 12u;
    }();
    return s_min;
}
static unsigned int rdFbTexSelectId(uint64_t tex0) // FIX-RD85
{
    const uint32_t psm = static_cast<uint32_t>((tex0 >> 20) & 0x3Full);
    const bool isPalPsm = (psm == 0x1Bu || psm == 0x24u || psm == 0x2Cu);
    if (rdFbTexLastOn() && isPalPsm && s_lastSceneFilled && s_lastSceneTexId != 0u)
        return s_lastSceneTexId;
    return s_prevTexId;
}
bool ps2xRdGetPrevFrame(uint32_t &texId, int &w, int &h) // FXC1
{
    if (!s_prevFilled || s_prevTexId == 0u || s_prevW <= 0 || s_prevH <= 0)
        return false;
    texId = s_prevTexId;
    w = s_prevW;
    h = s_prevH;
    return true;
}
static bool rdSnapOn() // FIX-RD81
{
    static const bool s_on = []() {
        if (!rdFbTexOn())
            return false;
        const char *e = std::getenv("PS2X_RD_SNAP");
        return !(e && e[0] == '0');
    }();
    return s_on;
}
static bool rdCopySkipOn() // FIX-RD87
{
    static const bool s_on = []() {
        extern void ps2xLoadConfig();
        ps2xLoadConfig();
        const char *e = std::getenv("PS2X_RD_COPYSKIP");
        return !(e && e[0] == '0');
    }();
    return s_on;
}
struct RdCopyBufEntry // FIX-RD87
{
    uint32_t destFbp = 0xFFFFFFFFu;
    uint64_t lastSeenFrame = 0ull;
};
struct RdSnapReq // FIX-RD81
{
    uint32_t destFbp = 0xFFFFFFFFu;
    int w = 0;
    int h = 0;
};
struct RdSnapSlot // FIX-RD81
{
    uint32_t destFbp = 0xFFFFFFFFu;
    unsigned int texId = 0u;
    unsigned int fbo = 0u;
    int w = 0;
    int h = 0;
    bool valid = false;
    uint64_t lastUsedFrame = 0ull;
    int reqW = 0; // PROBE-V3A
    int reqH = 0; // PROBE-V3A
    int dstW = 0; // PROBE-V3A
    int dstH = 0; // PROBE-V3A
};
static constexpr size_t kRdSnapSlots = 4u; // FIX-RD81
static std::mutex s_snapMutex; // FIX-RD81
static std::vector<RdSnapReq> s_snapPending; // FIX-RD81
static std::atomic<bool> s_snapNeedReset{false}; // FIX-RD81
static RdSnapSlot s_snapSlots[kRdSnapSlots]; // FIX-RD81
static std::vector<RdCopyBufEntry> copyBufFbps; // FIX-RD87
static std::atomic<uint64_t> s_snapFrameSeq{0ull}; // FIX-RD81 // FIX-RD87
static uint32_t s_snapCount = 0u; // FIX-RD81
static uint32_t s_snapUsedCount = 0u; // FIX-RD81
static uint32_t s_snapSkippedNoGeom = 0u; // FIX-RD81b

void ps2xRdNoteSnapshot(uint32_t destFbp, int w, int h) // FIX-RD81
{
    if (!rdSnapOn() || destFbp == 0xFFFFFFFFu || w <= 0 || h <= 0)
        return;
    const uint64_t curFrame = s_snapFrameSeq.load(std::memory_order_relaxed); // FIX-RD87
    std::lock_guard<std::mutex> lock(s_snapMutex);
    bool foundCopy = false; // FIX-RD87
    for (RdCopyBufEntry &cb : copyBufFbps) // FIX-RD87
    {
        if (cb.destFbp == destFbp)
        {
            cb.lastSeenFrame = curFrame;
            foundCopy = true;
            break;
        }
    }
    if (!foundCopy) // FIX-RD87
    {
        if (copyBufFbps.size() >= 16u)
        {
            size_t oldest = 0u;
            for (size_t i = 1u; i < copyBufFbps.size(); ++i)
                if (copyBufFbps[i].lastSeenFrame < copyBufFbps[oldest].lastSeenFrame)
                    oldest = i;
            copyBufFbps[oldest] = {destFbp, curFrame};
        }
        else
        {
            copyBufFbps.push_back({destFbp, curFrame});
        }
    }
    for (RdSnapReq &req : s_snapPending)
    {
        if (req.destFbp == destFbp)
        {
            req.w = w;
            req.h = h;
            return;
        }
    }
    if (s_snapPending.size() < kRdSnapSlots)
        s_snapPending.push_back({destFbp, w, h});
}
extern std::atomic<uint32_t> g_rdStateChangesInKick; // FEAT-RD17
extern std::atomic<uint32_t> g_rdMergedSpan;        // FEAT-RD17
extern void ps2xRdTexTickFrame(); // FEAT-RD3

struct RdVert // FEAT-RD1
{
    float pos[4];
    uint8_t rgba[4];
    float uv[2]; // FEAT-RD3
    float fog;   // FIX-E1b
};
static_assert(sizeof(RdVert) == 32, "RdVert size"); // FEAT-RD3 // FIX-E1b

struct RdBatch // FEAT-RD2 // FEAT-RD14
{
    uint32_t first;
    uint32_t count;
    uint32_t baseVertex; // FEAT-RD14
    uint64_t alpha;
    uint64_t test;
    uint64_t frame;
    uint64_t zbuf;
    uint64_t prim;
    uint64_t tex0;  // FEAT-RD3
    uint64_t clamp; // FEAT-RD3
    uint64_t tex1;  // FEAT-RD3
    uint64_t texa;  // FEAT-RD3
    uint32_t kickSerial; // FEAT-RD5
    float vpS[2]; // FEAT-RD21
    float vpO[2]; // FEAT-RD21
    uint32_t camHash; // PROBE-RD26
    uint32_t fogcol; // FIX-E1c
    uint32_t caster; // FEAT-SCN7
    float casterBbox; // FIX-SCN19
};

struct Rd2DBatch // FEAT-RD8
{
    uint32_t first;
    uint32_t count;
    uint32_t afterSerial;
    uint32_t texSerial;
    uint64_t prim;
    uint64_t tex0;
    uint64_t texa;
    uint64_t clamp;
    uint64_t tex1;
    uint64_t alpha;
    uint64_t test;
    uint64_t frame;
    uint64_t zbuf;
    uint64_t scissor; // FEAT-RD22
};

struct Rd3DFrame // FEAT-RD13 // FEAT-RD14
{
    std::vector<RdVert> verts;
    std::vector<uint32_t> indices; // FEAT-RD14
    std::vector<RdBatch> batches;
    uint64_t seq = 0; // FEAT-RD14
    uint32_t skipped = 0;
    uint32_t masked = 0;
    float vpScaleZ = 0.0f;
    float vpOffsetZ = 0.0f;
    float camera[16] = {};    // FEAT-ENH2
    bool cameraValid = false; // FEAT-ENH2
    uint32_t sMin = 0;
    uint32_t sMax = 0;
};

struct RdSerialRange // FEAT-RD33
{
    uint32_t first = 0;
    uint32_t last = 0;
};
static bool rdRingCoversRanges(uint32_t ringMin, uint32_t ringMax, const std::vector<RdSerialRange> &ranges); // FIX-T91

struct Rd2DFrame // FEAT-RD13
{
    std::vector<RdVert> verts;
    std::vector<Rd2DBatch> batches;
    std::vector<RdSerialRange> mainRanges; // FEAT-RD33
    uint32_t mainSerialCount = 0;          // FEAT-RD33
    uint32_t rtSkipped = 0;
    uint32_t pointLineSkipped = 0;
    uint32_t gMin = 0;
    uint32_t gMax = 0;
    uint64_t seq = 0; // FIX-T88: monotonically increasing game-frame publish seq
    uint64_t guestFlip = 0; // FIX-TV
    bool hasTv = false; // FIX-TV
    bool valid = false;
};

static bool rdIdx32On(); // FIX-RD90

namespace
{
constexpr size_t kRdSlotCount = 24u; // FEAT-RD34 // FIX-E8g
std::mutex g_rdMutex;
Rd3DFrame g_rd3dRing[kRdSlotCount]; // FEAT-RD13 // FEAT-RD34
bool g_rdPinnedSlots[kRdSlotCount] = {}; // FEAT-RD34
uint32_t g_rd3dEvictedMaxSerial = 0u; // FEAT-RD34
size_t g_rd3dWriteIdx = 0; // FEAT-RD13
size_t g_rd3dCount = 0; // FEAT-RD13
uint64_t g_rd3dSeq = 0; // FEAT-RD13
float g_rdLastVpScaleZ = 0.0f;  // FEAT-RD11
float g_rdLastVpOffsetZ = 0.0f; // FEAT-RD11
float g_rdPendingCamera[16] = {};    // FEAT-ENH2
bool g_rdPendingCameraValid = false; // FEAT-ENH2
float g_rdLastCamera[16] = {};       // FEAT-ENH2
bool g_rdLastCameraValid = false;    // FEAT-ENH2
bool g_rdEverPublished = false;

Rd2DFrame g_rd2dFrames[2]; // FEAT-RD13: [0]=newest, [1]=previous
uint64_t g_rd2dSeq = 0; // FEAT-RD13
std::deque<Rd2DFrame> g_rdOrderQueue; // FIX-T88: strict in-order complete composition queue
std::deque<Rd2DFrame> g_rdOrderPendingQueue; // FIX-T91: pending 2D publishes waiting for 3D serials (never overwrite uncovered first)
uint64_t g_rdOrderLastQueuedSeq = 0;  // FIX-T88

// FIX-TV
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

// FIX-TV
static bool rdIsNonFullE00Batch(const Rd2DBatch &b, const std::vector<RdVert> &verts,
                                 float vpW, float vpH, bool requirePsm0,
                                 float &outX0, float &outY0, float &outX1, float &outY1)
{
    if (b.count == 0u || ((b.prim >> 4) & 1ull) == 0ull)
        return false;
    if (static_cast<uint32_t>(b.tex0 & 0x3FFFull) != 0xE00u)
        return false;
    if (requirePsm0 && static_cast<uint32_t>((b.tex0 >> 20) & 0x3Full) != 0u)
        return false;
    const uint32_t tw = static_cast<uint32_t>((b.tex0 >> 26) & 0xFull);
    const uint32_t th = static_cast<uint32_t>((b.tex0 >> 30) & 0xFull);
    if (tw != 9u || th != 9u)
        return false;
    if ((b.frame & 0x1FFull) == 0x70ull)
        return false;
    const float w = (vpW > 0.0f) ? vpW : 512.0f;
    const float h = (vpH > 0.0f) ? vpH : 448.0f;
    float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
    const size_t endV = std::min<size_t>(static_cast<size_t>(b.first) + b.count, verts.size());
    for (size_t vi = b.first; vi < endV; ++vi)
    {
        const RdVert &v = verts[vi];
        x0 = std::min(x0, v.pos[0]); x1 = std::max(x1, v.pos[0]);
        y0 = std::min(y0, v.pos[1]); y1 = std::max(y1, v.pos[1]);
    }
    if (x1 < x0 || y1 < y0)
        return false;
    if ((x1 - x0) < 8.0f)
        return false;
    if (std::fabs(0.5f * (x0 + x1) - 0.5f * w) > 24.0f ||
        std::fabs(0.5f * (y0 + y1) - 0.5f * h) > 24.0f)
        return false;
    const float cx0 = std::max(0.0f, std::min(x0, w));
    const float cx1 = std::max(0.0f, std::min(x1, w));
    const float cy0 = std::max(0.0f, std::min(y0, h));
    const float cy1 = std::max(0.0f, std::min(y1, h));
    if ((cx1 - cx0) < 0.98f * w || (cy1 - cy0) < 0.98f * h)
    {
        outX0 = x0; outY0 = y0; outX1 = x1; outY1 = y1;
        return true;
    }
    return false;
}

// FIX-TV
static bool rdFindNonFullE00Batch(const std::vector<Rd2DBatch> &batches, const std::vector<RdVert> &verts,
                                  float vpW, float vpH, bool requirePsm0,
                                  float &outX0, float &outY0, float &outX1, float &outY1)
{
    for (const Rd2DBatch &b : batches)
    {
        if (rdIsNonFullE00Batch(b, verts, vpW, vpH, requirePsm0, outX0, outY0, outX1, outY1))
            return true;
    }
    return false;
}

// FIX-TV
static uint32_t s_tvSnapTexId = 0u;
static int s_tvSnapW = 0;
static int s_tvSnapH = 0;
static bool s_tvSnapFilled = false;
static bool s_tvRunActive = false;
static uint32_t s_tvSnapMissCount = 0u;
static uint32_t s_tvWaitCount = 0u;

// FIX-TV
static void rdReleaseTvRun()
{
    s_tvRunActive = false;
    s_tvSnapFilled = false;
    s_tvSnapMissCount = 0u;
    s_tvWaitCount = 0u;
#if defined(PS2X_HAS_SDL3)
    if (rdgfx_vk::active())
        rdgfx_vk::clearTvSnapValid();
#endif
}

std::atomic<uint32_t> g_rdPresentW{640u}; // FEAT-RD8
std::atomic<uint32_t> g_rdPresentH{448u}; // FEAT-RD8

void drainRdOrderPendingLocked() // FIX-T91
{
    if (g_rdOrderPendingQueue.empty())
        return;
    uint32_t pRingMin = 0u, pRingMax = 0u;
    for (size_t idx = 0; idx < kRdSlotCount; ++idx)
    {
        const Rd3DFrame &rf = g_rd3dRing[idx];
        if (rf.seq == 0u || rf.sMin == 0u)
            continue;
        if (pRingMin == 0u || rf.sMin < pRingMin)
            pRingMin = rf.sMin;
        if (rf.sMax > pRingMax)
            pRingMax = rf.sMax;
    }
    while (!g_rdOrderPendingQueue.empty())
    {
        Rd2DFrame &front = g_rdOrderPendingQueue.front();
        if (front.seq <= g_rdOrderLastQueuedSeq)
        {
            g_rdOrderPendingQueue.pop_front();
            continue;
        }
        if (rdRingCoversRanges(pRingMin, pRingMax, front.mainRanges))
        {
            g_rdOrderLastQueuedSeq = front.seq;
            g_rdOrderQueue.push_back(std::move(front));
            g_rdOrderPendingQueue.pop_front();
            while (g_rdOrderQueue.size() > 3u)
                g_rdOrderQueue.pop_front();
            continue;
        }
        if (pRingMin != 0u && !front.mainRanges.empty() && front.mainRanges.front().first < pRingMin)
        {
            g_rdOrderPendingQueue.pop_front();
            continue;
        }
        break;
    }
}
std::atomic<bool> g_rdOrderMode{[]() { // FIX-T88: default ON, PS2X_RD_ORDER=0 = old behaviour
    const char *e = std::getenv("PS2X_RD_ORDER");
    return !(e && e[0] == '0' && e[1] == '\0');
}()};
std::atomic<bool> g_rdOrderResetPending{false}; // FIX-T88

struct RdGpuSlot // FEAT-RD14
{
    unsigned int vao = 0;
    unsigned int vbo = 0;
    unsigned int ebo = 0;
    size_t vboCapVerts = 0;
    size_t eboCapIndices = 0;
    size_t peakVerts = 0, peakIdx = 0; // FIX-MEM4
    size_t vertCount = 0;
    size_t indexCount = 0;
    uint64_t seq = 0;
    uint32_t skipped = 0;
    uint32_t masked = 0;
    float vpScaleZ = 0.0f;
    float vpOffsetZ = 0.0f;
    float camera[16] = {};    // FEAT-ENH2
    bool cameraValid = false; // FEAT-ENH2
    uint32_t sMin = 0;
    uint32_t sMax = 0;
    uint32_t curBaseVertex = 0;
    std::vector<RdBatch> batches;
};

struct RdDrawBatch // FEAT-RD14
{
    RdBatch batch;
    uint32_t slotIdx = 0;
};

struct RdGpuState
{
    bool init = false;
    bool everUploaded = false;
    RdGpuSlot slots[kRdSlotCount]; // FEAT-RD14 // FEAT-RD34
    size_t activeOrder[kRdSlotCount] = {}; // FEAT-RD14 // FEAT-RD34 // FIX-E8g
    std::vector<RdVert> pendingVerts[kRdSlotCount]; // FEAT-RD14 // FEAT-RD34
    std::vector<uint32_t> pendingIndices[kRdSlotCount]; // FEAT-RD14 // FEAT-RD34
    std::vector<uint16_t> idx16Scratch; // FEAT-RD14
    std::vector<RdBatch> splitBatchScratch; // FEAT-RD14
    unsigned int vao2d = 0; // FEAT-RD8
    unsigned int vbo2d = 0; // FEAT-RD8
    size_t vbo2dCapVerts = 0; // FEAT-RD8
    size_t gpu2dVertCount = 0; // FEAT-RD8
    uint32_t lastSkippedDraws = 0;
    uint32_t lastMaskedDraws = 0; // FEAT-RD2
    uint32_t lastRtSkipped = 0; // FEAT-RD8
    uint32_t lastPointLineSkipped = 0; // FEAT-RD8
    bool shaderReady = false; // RDG1
    float flip[3] = {1.0f, -1.0f, 1.0f}; // FEAT-RD2
    std::vector<RdDrawBatch> drawBatches; // FEAT-RD14
    std::vector<RdVert> local2dScratch; // FEAT-RD8
    std::vector<Rd2DBatch> local2dBatches; // FEAT-RD8
    size_t ring3dCount = 0; // FEAT-RD13
    uint64_t last3dSeq = 0; // FEAT-RD13
    Rd2DFrame frames2d[2]; // FEAT-RD13
    uint64_t last2dSeq = 0; // FEAT-RD13
    uint32_t activeGMin = 0; // FEAT-RD13
    bool hasCompleteComposition = false; // FEAT-RD33
    uint32_t lastMainSerialCount = 0;    // FEAT-RD33
    uint32_t composedFrames = 0;         // FEAT-RD33
    uint32_t redrawPrevFrames = 0;       // FEAT-RD33
    uint32_t noMainFrames = 0;           // FEAT-RD33b
    uint32_t usedPrev2dFrames = 0;       // FEAT-RD33
    uint64_t totalMainSerials = 0;       // FEAT-RD33
    uint32_t prevDrawn3dCount = 0;       // FEAT-RD34
    int lastEmptyReason = 0;             // FEAT-RD34: 1=Sempty, 2=missing, 3=overwritten, 4=skipped
    uint32_t drawsNew = 0;               // FEAT-RD34
    uint32_t drawsPrev = 0;              // FEAT-RD34
    uint32_t drawsEmpty = 0;             // FEAT-RD34
    uint32_t drawsEmptySempty = 0;       // FEAT-RD34
    uint32_t drawsEmptyMissing = 0;      // FEAT-RD34
    uint32_t drawsEmptyOverwritten = 0;  // FEAT-RD34
    uint32_t drawsEmptySkipped = 0;      // FEAT-RD34
    uint32_t gsStateCount = 0;        // FEAT-RD17
    uint32_t rtSkipped3d = 0;         // FEAT-RD19
    uint32_t parsedFallbackCount = 0; // FEAT-RD17
    uint32_t frames = 0;
    uint64_t frameVerts = 0;   // FEAT-RD14
    uint64_t frameIndices = 0; // FEAT-RD14
    uint64_t frameTris = 0;    // FEAT-RD14
    uint64_t totalVerts = 0;   // FEAT-RD14
    uint64_t totalIndices = 0; // FEAT-RD14
    uint64_t totalTris = 0;
    uint64_t totalSkippedDraws = 0;
    uint64_t totalMaskedDraws = 0; // FEAT-RD2
    uint64_t totalUnsupportedBlend = 0; // FEAT-RD2
    uint64_t totalApproxAd = 0; // FEAT-RD7
    uint64_t total2dDraws = 0; // FEAT-RD8
    uint64_t total2dZtested = 0; // FEAT-RD11
    uint64_t total2dZclears = 0; // FEAT-RD20
    uint64_t total2dTris = 0; // FEAT-RD8
    uint64_t totalRtSkipped = 0; // FEAT-RD8
    uint64_t totalPointLineSkipped = 0; // FEAT-RD8
    float vpScaleZ = 0.0f;  // FEAT-RD11
    float vpOffsetZ = 0.0f; // FEAT-RD11
    float camera[16] = {};    // FEAT-ENH2
    bool cameraValid = false; // FEAT-ENH2
    double totalUploadMs = 0.0; // FIX-RD90
    std::chrono::steady_clock::time_point lastLog = std::chrono::steady_clock::now();
};
RdGpuState g_rdGpu;

struct Fg2bKeys // PROBE-FG2b // FEAT-FG3
{
    uint64_t k[3];
};

static inline void rdFnvMixBytes(uint64_t &h, const void *data, size_t len) // PROBE-FG2b // FEAT-FG3
{
    const uint8_t *p = static_cast<const uint8_t *>(data);
    for (size_t i = 0; i < len; ++i)
    {
        h ^= static_cast<uint64_t>(p[i]);
        h *= 1099511628211ull;
    }
}

static inline Fg2bKeys rdComputeBatchKeys(const RdBatch &b, const std::vector<RdVert> &vList, const std::vector<uint32_t> &iList) // PROBE-FG2b // FEAT-FG3
{
    Fg2bKeys out{};
    uint64_t h3 = 14695981039346656037ull;
    rdFnvMixBytes(h3, &b.tex0, sizeof(b.tex0));
    rdFnvMixBytes(h3, &b.prim, sizeof(b.prim));
    rdFnvMixBytes(h3, &b.count, sizeof(b.count));
    out.k[2] = h3;

    uint64_t hBase = h3;
    rdFnvMixBytes(hBase, &b.alpha, sizeof(b.alpha));
    rdFnvMixBytes(hBase, &b.test, sizeof(b.test));
    uint64_t h1 = hBase;
    uint64_t h2 = hBase;
    if (b.count > 0u)
    {
        const bool useIdx = !iList.empty() && static_cast<size_t>(b.first) + b.count <= iList.size();
        const uint32_t viFirst = (useIdx ? iList[b.first] : b.first) + b.baseVertex;
        const uint32_t viLast = (useIdx ? iList[b.first + b.count - 1u] : (b.first + b.count - 1u)) + b.baseVertex;
        if (viFirst < vList.size())
        {
            rdFnvMixBytes(h1, vList[viFirst].rgba, sizeof(vList[viFirst].rgba));
            rdFnvMixBytes(h1, vList[viFirst].uv, sizeof(vList[viFirst].uv));
            rdFnvMixBytes(h2, vList[viFirst].uv, sizeof(vList[viFirst].uv));
        }
        if (viLast < vList.size())
        {
            rdFnvMixBytes(h1, vList[viLast].rgba, sizeof(vList[viLast].rgba));
            rdFnvMixBytes(h1, vList[viLast].uv, sizeof(vList[viLast].uv));
            rdFnvMixBytes(h2, vList[viLast].uv, sizeof(vList[viLast].uv));
        }
    }
    out.k[0] = h1;
    out.k[1] = h2;
    return out;
}

static const bool s_rdInterpOn = []() { // FEAT-FG3
    const char *e = std::getenv("PS2X_RD_INTERP");
    return e && e[0] == '1';
}();
static const uint32_t s_fg4Rate = []() -> uint32_t { // FEAT-FG4
    if (!s_rdInterpOn)
        return 1u;
    const char *e = std::getenv("PS2X_RD_INTERP_RATE");
    if (!e || !*e)
        return 2u;
    const int v = std::atoi(e);
    if (v < 2) return 2u;
    if (v > 4) return 4u;
    return static_cast<uint32_t>(v);
}();
static float s_fg3T = []() { // FEAT-FG3
    const char *e = std::getenv("PS2X_RD_INTERP_T");
    return (e && *e) ? static_cast<float>(std::atof(e)) : 0.5f;
}();
static float s_fg4LastAppliedT = -1.0f; // FEAT-FG4
static uint32_t s_fg4LastGenBatches = 0u; // FEAT-FG4
static uint32_t s_fg4LastGenTeleportSkipped = 0u; // FEAT-FG4
static bool s_fg4HasInterpData = false; // FEAT-FG4
static bool s_fg10InterpTSet = false; // FEAT-FG10
static const bool s_fg10InterpCheckOn = []() { // FEAT-FG10
    const char *e = std::getenv("PS2X_RD_INTERP_CHECK");
    return e && e[0] == '1';
}();
struct Fg10DrawRec // FEAT-FG10
{
    uint32_t kickSerial = 0u;
    uint32_t slotIdx = 0u;
    uint32_t first = 0u;
    uint32_t count = 0u;
    uint32_t baseVertex = 0u;
    uint32_t batchCount = 1u;
    bool depthTest = false;
    bool depthMask = false;
    float zBias = 0.0f;
    int colorMask = 15;
    int blendState = 0;
    int atstVal = 1;
    int arefVal = 0;
    float fixAlpha = -1.0f;
    int afail = 0;
    uint32_t atst = 1u;
    bool zOff = false;
    bool scOk = false;
    uint64_t scRaw = 0ull;
    float vpA[4] = {};
    float vpB[4] = {};
    unsigned int texId = 0u;
    uint32_t texParams = 0u;
    int texVal = 0;
    int tfxVal = 0;
    int tccVal = 0;
    float fog[4] = {};
};
struct Fg10DrawCache // FEAT-FG10
{
    bool valid = false;
    uint64_t gen3d = 0u;
    uint64_t gen2d = 0u;
    int rw = 0;
    int rh = 0;
    int vx = 0;
    int vy = 0;
    int vw = 0;
    int vh = 0;
    float flip[3] = {};
    float aspectK = 1.0f;
    uint32_t min3dSerial = 0xFFFFFFFFu;
    uint32_t max3dSerial = 0u;
    uint64_t slotSeq[kRdSlotCount] = {}; // FIX-FG10b
    std::vector<Fg10DrawRec> draws;
};
static Fg10DrawCache s_fg10Caches[2]; // FIX-FG10c
static uint32_t s_fg10ReadIdx = 0u;   // FIX-FG10c
static bool s_fg10PrevOverrunSkipped = false; // FIX-FG10c
static bool s_fg10bLastExtraReplayed = false; // FIX-FG10b
struct Fg3BatchPos // FEAT-FG3 // FIX-FG3b
{
    uint64_t k1 = 0;
    uint64_t k2 = 0;
    uint32_t vertCount = 0;
    uint32_t xyzOffset = 0; // FIX-FG3b: offset into flat s_fg3PrevGenXyz
};
static std::vector<Fg3BatchPos> s_fg3PrevGen; // FEAT-FG3
static std::vector<float> s_fg3PrevGenXyz; // FIX-FG3b
static std::vector<RdVert> s_fg3BaseVerts[kRdSlotCount]; // FEAT-FG3
static std::vector<float> s_fg3PrevPos[kRdSlotCount]; // FEAT-FG3
static std::vector<uint8_t> s_fg3VertMatched[kRdSlotCount]; // FIX-FG3b
static bool s_fg4SlotMoved[kRdSlotCount] = {}; // FIX-FG4c
static double s_fg4ExtraUploadMsSum = 0.0; // FIX-FG4c
static uint64_t s_fg4ExtraUploadVertsSum = 0u; // FIX-FG4c
static double s_fg3LastApplyUs = 0.0; // FEAT-FG3
static std::chrono::steady_clock::time_point s_fg3SecStart{}; // FEAT-FG3
static uint32_t s_fg3Slots = 0u; // FEAT-FG3
static uint32_t s_fg3Batches = 0u; // FEAT-FG3
static uint32_t s_fg3Matched = 0u; // FEAT-FG3
static uint32_t s_fg3TeleportSkipped = 0u; // FEAT-FG3
static uint32_t s_fg3InterpVerts = 0u; // FEAT-FG3
static uint32_t s_fg3TotalVerts = 0u; // FEAT-FG3

static void rdInterpApply(float t, const bool uploadedThisGen[kRdSlotCount]) // FEAT-FG3 // FIX-FG3b
{
    const auto t0 = std::chrono::steady_clock::now();
    for (size_t idx = 0; idx < kRdSlotCount; ++idx)
    {
        if (!uploadedThisGen[idx])
            continue;
        const size_t n = s_fg3BaseVerts[idx].size();
        if (n == 0u || s_fg3PrevPos[idx].size() != n * 3u || g_rdGpu.pendingVerts[idx].size() != n)
            continue;
        RdVert * __restrict dst = g_rdGpu.pendingVerts[idx].data();
        const RdVert * __restrict base = s_fg3BaseVerts[idx].data();
        if (t == 1.0f) // FEAT-FG10: restore exact base positions for t=1 extras
        {
            for (size_t vi = 0; vi < n; ++vi)
            {
                dst[vi].pos[0] = base[vi].pos[0];
                dst[vi].pos[1] = base[vi].pos[1];
                dst[vi].pos[2] = base[vi].pos[2];
            }
        }
        else
        {
            const float * __restrict prev = s_fg3PrevPos[idx].data();
            for (size_t vi = 0; vi < n; ++vi)
            {
                const float px = prev[vi * 3u + 0u];
                const float py = prev[vi * 3u + 1u];
                const float pz = prev[vi * 3u + 2u];
                dst[vi].pos[0] = px + (base[vi].pos[0] - px) * t;
                dst[vi].pos[1] = py + (base[vi].pos[1] - py) * t;
                dst[vi].pos[2] = pz + (base[vi].pos[2] - pz) * t;
            }
        }
    }
    const auto t1 = std::chrono::steady_clock::now();
    s_fg3LastApplyUs = static_cast<double>(std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count()) * 0.001;
}

// FEAT-RD8: Shared RD7 blend state decoder for 3D and 2D batches.
int computeRdBlend(uint64_t prim, uint64_t alpha, uint64_t &unsupBlend, uint64_t &approxAd, float &fixAlpha)
{
    int blendState = 0;
    fixAlpha = -1.0f;
    if (!((prim >> 6) & 1ull))
        return 0;
    uint32_t a = static_cast<uint32_t>((alpha >> 0) & 3ull);
    uint32_t b = static_cast<uint32_t>((alpha >> 2) & 3ull);
    const uint32_t c = static_cast<uint32_t>((alpha >> 4) & 3ull);
    uint32_t d = static_cast<uint32_t>((alpha >> 6) & 3ull);
    if (a == 3u) a = 2u;
    if (b == 3u) b = 2u;
    if (d == 3u) d = 2u;
    int sfk = -1, dfk = -1, eqk = 0; // eqk 0 add, 1 subtract, 2 reverse subtract
    if (a == b)
    {
        sfk = (d == 0u) ? 1 : 0;
        dfk = (d == 1u) ? 1 : 0;
    }
    else if (a == 0u && b == 1u && d == 1u) { sfk = 2; dfk = 3; }
    else if (a == 0u && b == 2u && d == 1u) { sfk = 2; dfk = 1; }
    else if (a == 2u && b == 0u && d == 1u) { sfk = 2; dfk = 1; eqk = 2; }
    else if (a == 0u && b == 2u && d == 2u) { sfk = 2; dfk = 0; }
    else if (a == 0u && b == 1u && d == 2u) { sfk = 2; dfk = 2; eqk = 1; }
    else if (a == 1u && b == 0u && d == 0u) { sfk = 3; dfk = 2; }
    else if (a == 1u && b == 2u && d == 2u) { sfk = 0; dfk = 2; }
    else if (a == 1u && b == 2u && d == 0u) { sfk = 1; dfk = 2; }
    else if (a == 2u && b == 1u && d == 1u) { sfk = 0; dfk = 3; }
    if (sfk < 0 || c == 3u)
    {
        ++unsupBlend;
        static uint64_t s_unsupSeen[8];
        static int s_unsupN = 0;
        bool seen = false;
        for (int i = 0; i < s_unsupN; ++i)
            if (s_unsupSeen[i] == alpha)
                seen = true;
        if (!seen && s_unsupN < 8)
        {
            s_unsupSeen[s_unsupN++] = alpha;
            ps2xSafeLog("[rd] unsupported ALPHA=0x%016llx\n", static_cast<unsigned long long>(alpha));
        }
    }
    else
    {
        const bool usesC = (sfk >= 2 || dfk >= 2);
        (void)approxAd; // FEAT-RD9: Ad now uses GL DST_ALPHA
        if (usesC && c == 2u)
            fixAlpha = std::min(static_cast<float>((alpha >> 32) & 0xFFull) / 128.0f, 1.0f);
        // FEAT-RD9: kinds 0 ZERO,1 ONE,2 As,3 1-As,4 Ad,5 1-Ad; encoding 1 + sk*128 + dk*16 + eq
        int sk = sfk, dk = dfk;
        if (c == 1u)
        {
            if (sk == 2) sk = 4; else if (sk == 3) sk = 5;
            if (dk == 2) dk = 4; else if (dk == 3) dk = 5;
        }
        blendState = 1 + sk * 128 + dk * 16 + eqk;
    }
    return blendState;
}

// FEAT-RD25: DATE approximation. States: sk=6 (DATM0: SRC 1-Ad, DST Ad), sk=7 (DATM1: SRC Ad, DST 1-Ad)
uint64_t g_rdDateCount = 0, g_rdDateAbeCount = 0; // FEAT-RD25
int applyRdDate(uint64_t test, uint64_t prim, int blendState) // FEAT-RD25
{
    if (!((test >> 14) & 1ull))
        return blendState;
    ++g_rdDateCount;
    if ((prim >> 6) & 1ull)
    {
        ++g_rdDateAbeCount;
        return blendState; // FEAT-RD31: DATE with ABE uses the batch's own blend
    }
    return 1 + (((test >> 15) & 1ull) ? 7 : 6) * 128;
}

// FEAT-RD15: GL state cache (redundant call elimination)
struct RdGlCache
{
    static constexpr unsigned int kFastTexCap = 16384u; // PERF-EX5
    std::vector<uint32_t> texParamsVec;                 // PERF-EX5: direct lookup for normal GL texIds
    std::unordered_map<unsigned int, uint32_t> texParams;
    unsigned int bound = 0u;
    int depthTest = -1, depthMask = -1;
    uint64_t calls = 0, totalCalls = 0;
    uint32_t uni[64][2];
    bool uniValid[64];
    float fogR = 0.0f, fogG = 0.0f, fogB = 0.0f, fogEn = 0.0f; // FEAT-FG6
    bool fogValid = false; // FEAT-FG6
    uint32_t frame = 0;
    void reset()
    {
        bound = 0u; depthTest = -1; depthMask = -1;
        fogValid = false; // FEAT-FG6
        std::memset(uniValid, 0, sizeof(uniValid));
        if ((++frame % 600u) == 0u)
        {
            std::fill(texParamsVec.begin(), texParamsVec.end(), 0u); // PERF-EX5
            texParams.clear();
        }
    }
    void invalidateTex(unsigned int texId) // FIX-RD85B
    {
        if (texId == 0u)
            return;
        if (bound == texId)
            bound = 0u;
        if (texId < kFastTexCap)
        {
            if (texId < texParamsVec.size())
                texParamsVec[texId] = 0u;
        }
        else
        {
            texParams.erase(texId);
        }
    }
} g_rdc; // FEAT-RD15

static inline void rdSetFog(float r, float g, float b, float enable) // FIX-E1c
{
    if (fg6StateCacheEnabled()) // FEAT-FG6
    {
        if (g_rdc.fogValid && g_rdc.fogR == r && g_rdc.fogG == g && g_rdc.fogB == b && g_rdc.fogEn == enable)
        {
            if (fg5DrawProfEnabled() && g_fg5In3d) ++g_fg5Prof.skippedUniform;
            return;
        }
        g_rdc.fogR = r; g_rdc.fogG = g; g_rdc.fogB = b; g_rdc.fogEn = enable;
        g_rdc.fogValid = true;
    }
#if defined(PS2X_HAS_SDL3)
    if (rdgfx_vk::active())
        rdgfx_vk::setFog(r, g, b, enable);
#else
    (void)r; (void)g; (void)b; (void)enable;
#endif
}

static inline bool rdFogEnvEnabled() // FIX-E1c
{
    static const bool s_fogEnabled = []{
        const char *e = std::getenv("PS2X_RD_FOG");
        return !(e && e[0] == '0');
    }();
    return s_fogEnabled;
}

static inline bool rdFogZeroEnvEnabled() // FIX-E1d // FIX-TR12
{
    static const bool s_fogZero = []{
        const char *e = std::getenv("PS2X_RD_FOG_ZERO");
        return !(e && e[0] == '0'); // FIX-TR12
    }();
    return s_fogZero;
}

void rdSetUniformInt(rdgfx::Uniform u, int v) // FEAT-RD15 // RDG1
{
    const int loc = static_cast<int>(u);
    uint32_t w = 0u;
    std::memcpy(&w, &v, 4);
    if (loc >= 0 && loc < 64)
    {
        if (g_rdc.uniValid[loc] && g_rdc.uni[loc][0] == w && g_rdc.uni[loc][1] == 0u)
        {
            if (fg6StateCacheEnabled() && fg5DrawProfEnabled() && g_fg5In3d) ++g_fg5Prof.skippedUniform; // FEAT-FG6
            return;
        }
        g_rdc.uni[loc][0] = w; g_rdc.uni[loc][1] = 0u; g_rdc.uniValid[loc] = true;
    }
    ++g_rdc.calls;
    rdgfx::setUniformInt(u, v);
}
void rdSetUniformFloat(rdgfx::Uniform u, float v) // FEAT-RD15 // RDG1
{
    const int loc = static_cast<int>(u);
    uint32_t w = 0u;
    std::memcpy(&w, &v, 4);
    if (loc >= 0 && loc < 64)
    {
        if (g_rdc.uniValid[loc] && g_rdc.uni[loc][0] == w && g_rdc.uni[loc][1] == 0u)
        {
            if (fg6StateCacheEnabled() && fg5DrawProfEnabled() && g_fg5In3d) ++g_fg5Prof.skippedUniform; // FEAT-FG6
            return;
        }
        g_rdc.uni[loc][0] = w; g_rdc.uni[loc][1] = 0u; g_rdc.uniValid[loc] = true;
    }
    ++g_rdc.calls;
    rdgfx::setUniformFloat(u, v);
}
void rdSetUniformVec2(rdgfx::Uniform u, const float *v) // FEAT-RD15 // RDG1
{
    const int loc = static_cast<int>(u);
    uint32_t w[2] = {0u, 0u};
    std::memcpy(w, v, 8);
    if (loc >= 0 && loc < 64)
    {
        if (g_rdc.uniValid[loc] && g_rdc.uni[loc][0] == w[0] && g_rdc.uni[loc][1] == w[1])
        {
            if (fg6StateCacheEnabled() && fg5DrawProfEnabled() && g_fg5In3d) ++g_fg5Prof.skippedUniform; // FEAT-FG6
            return;
        }
        g_rdc.uni[loc][0] = w[0]; g_rdc.uni[loc][1] = w[1]; g_rdc.uniValid[loc] = true;
    }
    ++g_rdc.calls;
    rdgfx::setUniformVec2(u, v);
}
void rdDepthTest(bool on) // FEAT-RD15
{
    if (g_rdc.depthTest == (on ? 1 : 0))
    {
        if (fg6StateCacheEnabled() && fg5DrawProfEnabled() && g_fg5In3d) ++g_fg5Prof.skippedState; // FEAT-FG6
        return;
    }
    g_rdc.depthTest = on ? 1 : 0; ++g_rdc.calls;
    rdgfx::setDepthTest(on); // RDG1
}
void rdDepthMask(bool on) // FEAT-RD15
{
    if (g_rdc.depthMask == (on ? 1 : 0))
    {
        if (fg6StateCacheEnabled() && fg5DrawProfEnabled() && g_fg5In3d) ++g_fg5Prof.skippedState; // FEAT-FG6
        return;
    }
    g_rdc.depthMask = on ? 1 : 0; ++g_rdc.calls;
    rdgfx::setDepthMask(on); // RDG1
}
void rdBindTex(unsigned int texId, uint32_t params) // FEAT-RD15
{
    uint32_t *cachedPtr = nullptr; // PERF-EX5
    if (texId < RdGlCache::kFastTexCap)
    {
        if (texId >= g_rdc.texParamsVec.size())
            g_rdc.texParamsVec.resize(texId + 1u, 0u);
        cachedPtr = &g_rdc.texParamsVec[texId];
    }
    else
    {
        cachedPtr = &g_rdc.texParams[texId];
    }
    uint32_t &cached = *cachedPtr;
    const uint32_t want = params | 0x80000000u;
    if (cached != want)
    {
        const uint32_t old = cached;
        const bool fresh = !(old & 0x80000000u);
        const rdgfx::TextureWrap wrapS = (params & 1u) ? rdgfx::TextureWrap::Clamp : rdgfx::TextureWrap::Repeat; // RDG1
        const rdgfx::TextureWrap wrapT = (params & 2u) ? rdgfx::TextureWrap::Clamp : rdgfx::TextureWrap::Repeat; // RDG1
        const rdgfx::TextureFilter mag = (params & 4u) ? rdgfx::TextureFilter::Linear : rdgfx::TextureFilter::Nearest; // RDG1
        const rdgfx::TextureFilter mn = (params & 8u) ? rdgfx::TextureFilter::Linear : rdgfx::TextureFilter::Nearest; // RDG1
        if (fresh || ((old ^ want) & 1u)) { rdgfx::setTextureWrap(texId, false, wrapS); ++g_rdc.calls; } // RDG1
        if (fresh || ((old ^ want) & 2u)) { rdgfx::setTextureWrap(texId, true, wrapT); ++g_rdc.calls; } // RDG1
        if (fresh || ((old ^ want) & 4u)) { rdgfx::setTextureFilter(texId, false, mag); ++g_rdc.calls; } // RDG1
        if (fresh || ((old ^ want) & 8u)) { rdgfx::setTextureFilter(texId, true, mn); ++g_rdc.calls; } // RDG1
        cached = want;
    }
    if (g_rdc.bound != texId)
    {
        rdgfx::bindTexture(0u, texId); // RDG1
        g_rdc.bound = texId;
        g_rdc.calls += 2;
    }
    else if (fg6StateCacheEnabled() && fg5DrawProfEnabled() && g_fg5In3d) // FEAT-FG6
    {
        ++g_fg5Prof.skippedState;
    }
}

// FEAT-RD9: FBMSK (frame>>32) -> GL colour mask; logs first 8 distinct values per class
int g_rdMaskCur = 15; // FEAT-RD9
void applyRdFbmsk(uint64_t frame, bool is2d, uint64_t &partialMask)
{
    static uint32_t s_seen[2][8];
    static int s_n[2] = {0, 0};
    const uint32_t fbmsk = static_cast<uint32_t>(frame >> 32);
    const int cls = is2d ? 1 : 0;
    bool seen = false;
    for (int i = 0; i < s_n[cls]; ++i)
        if (s_seen[cls][i] == fbmsk)
            seen = true;
    if (!seen && s_n[cls] < 8)
    {
        s_seen[cls][s_n[cls]++] = fbmsk;
        ps2xSafeLog("[rd] fbmsk%s=0x%08x (n3d=%d n2d=%d)\n", is2d ? "2d" : "3d", fbmsk, s_n[0], s_n[1]);
    }
    bool ch[4];
    bool partial = false;
    for (int c = 0; c < 4; ++c)
    {
        const uint32_t m = (fbmsk >> (8 * c)) & 0xFFu;
        ch[c] = (m != 0xFFu);
        if (m != 0u && m != 0xFFu)
            partial = true;
    }
    if (partial)
        ++partialMask;
    const int packed = (ch[0] ? 1 : 0) | (ch[1] ? 2 : 0) | (ch[2] ? 4 : 0) | (ch[3] ? 8 : 0);
    if (packed != g_rdMaskCur)
    {
        rdgfx::setColorMask(ch[0], ch[1], ch[2], ch[3]); // RDG1
        ++g_rdc.calls; // FEAT-RD15
        g_rdMaskCur = packed;
    }
    else if (fg6StateCacheEnabled() && fg5DrawProfEnabled() && g_fg5In3d) // FEAT-FG6
    {
        ++g_fg5Prof.skippedState;
    }
}

// FEAT-RD30: AFAIL (TEST bits 12-13) write rules for fragments failing the alpha test
uint64_t g_rdAfail2Pass = 0, g_rdAfailNever = 0; // FEAT-RD30
void rdSetMaskPacked(int packed)                 // FEAT-RD30
{
    if (packed == g_rdMaskCur)
    {
        if (fg6StateCacheEnabled() && fg5DrawProfEnabled() && g_fg5In3d) ++g_fg5Prof.skippedState; // FEAT-FG6
        return;
    }
    rdgfx::setColorMask((packed & 1) != 0, (packed & 2) != 0, (packed & 4) != 0, (packed & 8) != 0); // RDG1
    ++g_rdc.calls;
    g_rdMaskCur = packed;
}
void rdApplyAfailWrites(int afail, bool zmskOff, int baseMask) // FEAT-RD30
{
    if (afail == 1) // FB_ONLY
    {
        rdSetMaskPacked(baseMask);
        rdDepthMask(false);
    }
    else if (afail == 2) // ZB_ONLY
    {
        rdSetMaskPacked(0);
        rdDepthMask(zmskOff);
    }
    else // RGB_ONLY
    {
        rdSetMaskPacked(baseMask & 7);
        rdDepthMask(false);
    }
}

void applyRdBlend(int blendState, unsigned int vao) // FEAT-RD8
{
    if (blendState == 0)
        rdgfx::setBlend(false); // RDG1
    else
    {
        const int code = blendState - 1;
        const int sk = code / 128, dk = (code / 16) & 7, ek = code & 3; // FEAT-RD9
        auto glf = [](int k) { return k == 0 ? rdgfx::BlendFactor::Zero : k == 1 ? rdgfx::BlendFactor::One : k == 2 ? rdgfx::BlendFactor::SrcAlpha : k == 3 ? rdgfx::BlendFactor::OneMinusSrcAlpha : k == 4 ? rdgfx::BlendFactor::DstAlpha : rdgfx::BlendFactor::OneMinusDstAlpha; }; // RDG1
        if (sk >= 6) // FEAT-RD25: DATE approximation
            rdgfx::setBlend(true, sk == 6 ? rdgfx::BlendFactor::OneMinusDstAlpha : rdgfx::BlendFactor::DstAlpha, sk == 6 ? rdgfx::BlendFactor::DstAlpha : rdgfx::BlendFactor::OneMinusDstAlpha, rdgfx::BlendFactor::One, rdgfx::BlendFactor::Zero, rdgfx::BlendEq::Add, rdgfx::BlendEq::Add); // FEAT-RD31 // RDG1
        else
            rdgfx::setBlend(true, glf(sk), glf(dk), rdgfx::BlendFactor::One, rdgfx::BlendFactor::Zero, ek == 0 ? rdgfx::BlendEq::Add : ek == 1 ? rdgfx::BlendEq::Subtract : rdgfx::BlendEq::ReverseSubtract, rdgfx::BlendEq::Add); // FEAT-RD31: GS writes source alpha // RDG1
    }
    rdgfx::enableShader(); // RDG1
    rdgfx::bindVertexArray(vao); // RDG1
    if (!fg6StateCacheEnabled()) // FEAT-FG6
        g_rdc.bound = 0u; // FEAT-RD15: raylib flush may rebind default texture
    g_rdc.calls += 4;
}

void uploadRdVbo(unsigned int vao, unsigned int &vbo, size_t &capVerts, const std::vector<RdVert> &verts) // FEAT-RD8
{
    const size_t n = verts.size();
    if (n == 0)
        return;
    if (n > capVerts)
    {
        if (vbo != 0)
            rdgfx::freeVertexBuffer(vbo); // RDG1
        const size_t newCap = std::max<size_t>(n, capVerts ? capVerts * 2 : 4096);
        vbo = rdgfx::createVertexBuffer(nullptr, static_cast<int>(newCap * sizeof(RdVert)), true); // RDG1
        capVerts = newCap;

        rdgfx::bindVertexArray(vao); // RDG1
        rdgfx::bindVertexBuffer(vbo); // RDG1
        rdgfx::setVertexAttribute(0, 4, rdgfx::VertexAttrFormat::Float, false, sizeof(RdVert), 0); // RDG1
        rdgfx::enableVertexAttribute(0); // RDG1
        rdgfx::setVertexAttribute(1, 4, rdgfx::VertexAttrFormat::UnsignedByte, true, sizeof(RdVert), 16); // RDG1
        rdgfx::enableVertexAttribute(1); // RDG1
        rdgfx::setVertexAttribute(2, 2, rdgfx::VertexAttrFormat::Float, false, sizeof(RdVert), 20); // RDG1
        rdgfx::enableVertexAttribute(2); // RDG1
        rdgfx::setVertexAttribute(3, 1, rdgfx::VertexAttrFormat::Float, false, sizeof(RdVert), 28); // FIX-E1b
        rdgfx::enableVertexAttribute(3); // FIX-E1b
        rdgfx::bindVertexBuffer(0u); // RDG1
        rdgfx::bindVertexArray(0u); // RDG1
    }
    rdgfx::updateVertexBuffer(vbo, verts.data(), static_cast<int>(n * sizeof(RdVert)), 0); // RDG1
}

void uploadRdSlot(RdGpuSlot &slot, const std::vector<RdVert> &verts, const std::vector<uint32_t> &indices, std::vector<RdBatch> &batches) // FEAT-RD14
{
    const size_t nv = verts.size();
    const size_t ni = indices.size();
    if (nv == 0 || ni == 0)
    {
        slot.vertCount = 0;
        slot.indexCount = 0;
        return;
    }

#ifdef _WIN32 // FIX-RD90
    static const long long s_qpcFreq = []() {
        long long f = 0;
        QueryPerformanceFrequency(&f);
        return f > 0 ? f : 1;
    }();
    long long t0 = 0;
    QueryPerformanceCounter(&t0);
#endif

    const bool idx32 = rdIdx32On(); // FIX-RD90
    size_t nIdx = 0;
    const void *idxPtr = nullptr;
    if (idx32) // FIX-RD90
    {
        for (RdBatch &b : batches)
            b.baseVertex = 0u;
        nIdx = ni;
        idxPtr = indices.data();
    }
    else
    {
        auto &idx16 = g_rdGpu.idx16Scratch;
        if (nv <= 65536u)
        {
            idx16.resize(ni);
            const uint32_t *src = indices.data();
            uint16_t *dst = idx16.data();
            for (size_t i = 0; i < ni; ++i)
                dst[i] = static_cast<uint16_t>(src[i]);
            for (RdBatch &b : batches) // FEAT-RD14b
                b.baseVertex = 0u;
        }
        else
        {
            idx16.clear();
            idx16.reserve(ni);
            auto &split = g_rdGpu.splitBatchScratch;
            split.clear();
            split.reserve(batches.size() + 8u);
            for (const RdBatch &b : batches)
            {
                if (b.count < 3u)
                    continue;
                const uint32_t end = b.first + b.count;
                uint32_t chunkStartTri = b.first;
                uint32_t minV = indices[b.first];
                uint32_t maxV = indices[b.first];
                for (uint32_t t = b.first; t + 2u < end; t += 3u)
                {
                    const uint32_t i0 = indices[t];
                    const uint32_t i1 = indices[t + 1u];
                    const uint32_t i2 = indices[t + 2u];
                    const uint32_t tMin = std::min(i0, std::min(i1, i2));
                    const uint32_t tMax = std::max(i0, std::max(i1, i2));
                    const uint32_t nextMin = std::min(minV, tMin);
                    const uint32_t nextMax = std::max(maxV, tMax);
                    if (nextMax - nextMin >= 65536u && t > chunkStartTri)
                    {
                        RdBatch nb = b;
                        nb.first = static_cast<uint32_t>(idx16.size());
                        nb.count = t - chunkStartTri;
                        nb.baseVertex = minV;
                        for (uint32_t k = chunkStartTri; k < t; ++k)
                            idx16.push_back(static_cast<uint16_t>(indices[k] - minV));
                        split.push_back(nb);
                        chunkStartTri = t;
                        minV = tMin;
                        maxV = tMax;
                    }
                    else
                    {
                        minV = nextMin;
                        maxV = nextMax;
                    }
                }
                if (chunkStartTri < end)
                {
                    RdBatch nb = b;
                    nb.first = static_cast<uint32_t>(idx16.size());
                    nb.count = end - chunkStartTri;
                    nb.baseVertex = minV;
                    for (uint32_t k = chunkStartTri; k < end; ++k)
                        idx16.push_back(static_cast<uint16_t>(indices[k] - minV));
                    split.push_back(nb);
                }
            }
            batches.swap(split);
        }
        nIdx = idx16.size();
        idxPtr = idx16.data();
    }

    const size_t idxElemSize = idx32 ? sizeof(uint32_t) : sizeof(uint16_t); // FIX-RD90
    const bool shrinkOn = ringShrinkOn(); // FIX-MEM4
    if (shrinkOn) // FIX-MEM4
    {
        slot.peakVerts = std::max(nv, slot.peakVerts - slot.peakVerts / 128u); // FIX-MEM4
        slot.peakIdx = std::max(nIdx, slot.peakIdx - slot.peakIdx / 128u); // FIX-MEM4
    }
    bool rebindVao = false;
    if (nv > slot.vboCapVerts)
    {
        if (slot.vbo != 0)
            rdgfx::freeVertexBuffer(slot.vbo); // RDG1
        const size_t newCap = shrinkOn // FIX-MEM4
            ? std::max<size_t>(nv + nv / 4u, 4096u) // FIX-MEM4
            : std::max<size_t>(nv, slot.vboCapVerts ? slot.vboCapVerts * 2 : 4096);
        slot.vbo = rdgfx::createVertexBuffer(nullptr, static_cast<int>(newCap * sizeof(RdVert)), true); // RDG1
        slot.vboCapVerts = newCap;
        rebindVao = true;
    }
    else if (shrinkOn && slot.vboCapVerts > 2u * slot.peakVerts + 16384u) // FIX-MEM4
    {
        if (slot.vbo != 0) // FIX-MEM4
            rdgfx::freeVertexBuffer(slot.vbo); // FIX-MEM4
        const size_t newCap = std::max(nv, slot.peakVerts + slot.peakVerts / 4u); // FIX-MEM4
        slot.vbo = rdgfx::createVertexBuffer(nullptr, static_cast<int>(newCap * sizeof(RdVert)), true); // FIX-MEM4
        slot.vboCapVerts = newCap; // FIX-MEM4
        rebindVao = true; // FIX-MEM4
        ++g_mem4GpuShrinks; // FIX-MEM4
    }
    if (nIdx > slot.eboCapIndices)
    {
        if (slot.ebo != 0)
            rdgfx::freeIndexBuffer(slot.ebo); // RDG1
        const size_t newCap = shrinkOn // FIX-MEM4
            ? std::max<size_t>(nIdx + nIdx / 4u, 8192u) // FIX-MEM4
            : std::max<size_t>(nIdx, slot.eboCapIndices ? slot.eboCapIndices * 2 : 8192);
        slot.ebo = rdgfx::createIndexBuffer(nullptr, static_cast<int>(newCap * idxElemSize), true); // FIX-RD90 // RDG1
        slot.eboCapIndices = newCap;
        rebindVao = true;
    }
    else if (shrinkOn && slot.eboCapIndices > 2u * slot.peakIdx + 32768u) // FIX-MEM4
    {
        if (slot.ebo != 0) // FIX-MEM4
            rdgfx::freeIndexBuffer(slot.ebo); // FIX-MEM4
        const size_t newCap = std::max(nIdx, slot.peakIdx + slot.peakIdx / 4u); // FIX-MEM4
        slot.ebo = rdgfx::createIndexBuffer(nullptr, static_cast<int>(newCap * idxElemSize), true); // FIX-MEM4
        slot.eboCapIndices = newCap; // FIX-MEM4
        rebindVao = true; // FIX-MEM4
        ++g_mem4GpuShrinks; // FIX-MEM4
    }
    static const bool s_memLog = []() { // FIX-MEM4
        const char *e = std::getenv("PS2X_MEM_LOG"); // FIX-MEM4
        return e && e[0] == '1'; // FIX-MEM4
    }(); // FIX-MEM4
    if (s_memLog) // FIX-MEM4
    {
        static auto s_lastLog = std::chrono::steady_clock::now(); // FIX-MEM4
        const auto now = std::chrono::steady_clock::now(); // FIX-MEM4
        if (std::chrono::duration_cast<std::chrono::seconds>(now - s_lastLog).count() >= 30) // FIX-MEM4
        {
            s_lastLog = now; // FIX-MEM4
            size_t totalBytes = 0u; // FIX-MEM4
            for (size_t i = 0u; i < kRdSlotCount; ++i) // FIX-MEM4
                totalBytes += g_rdGpu.slots[i].vboCapVerts * sizeof(RdVert) + g_rdGpu.slots[i].eboCapIndices * 4u; // FIX-MEM4
            const double gpuCapMB = static_cast<double>(totalBytes) / (1024.0 * 1024.0); // FIX-MEM4
            ps2xSafeLog("[mem] ring: cpuShrinks=%llu gpuShrinks=%llu gpuCapMB=%.1f\n", // FIX-MEM4
                        static_cast<unsigned long long>(g_mem4CpuShrinks.load(std::memory_order_relaxed)), // FIX-MEM4
                        static_cast<unsigned long long>(g_mem4GpuShrinks), // FIX-MEM4
                        gpuCapMB); // FIX-MEM4
        }
    }
    if (rebindVao)
    {
        rdgfx::bindVertexArray(slot.vao); // RDG1
        rdgfx::bindVertexBuffer(slot.vbo); // RDG1
        rdgfx::setVertexAttribute(0, 4, rdgfx::VertexAttrFormat::Float, false, sizeof(RdVert), 0); // RDG1
        rdgfx::enableVertexAttribute(0); // RDG1
        rdgfx::setVertexAttribute(1, 4, rdgfx::VertexAttrFormat::UnsignedByte, true, sizeof(RdVert), 16); // RDG1
        rdgfx::enableVertexAttribute(1); // RDG1
        rdgfx::setVertexAttribute(2, 2, rdgfx::VertexAttrFormat::Float, false, sizeof(RdVert), 20); // RDG1
        rdgfx::enableVertexAttribute(2); // RDG1
        rdgfx::setVertexAttribute(3, 1, rdgfx::VertexAttrFormat::Float, false, sizeof(RdVert), 28); // FIX-E1b
        rdgfx::enableVertexAttribute(3); // FIX-E1b
        rdgfx::bindIndexBuffer(slot.ebo); // RDG1
        rdgfx::bindVertexArray(0u); // RDG1
        rdgfx::bindVertexBuffer(0u); // RDG1
        rdgfx::bindIndexBuffer(0u); // RDG1
        slot.curBaseVertex = 0u; // FEAT-RD14b: attributes re-pointed at offset 0
    }
    rdgfx::updateVertexBuffer(slot.vbo, verts.data(), static_cast<int>(nv * sizeof(RdVert)), 0); // RDG1
    if (nIdx > 0)
        rdgfx::updateIndexBuffer(slot.ebo, idxPtr, static_cast<int>(nIdx * idxElemSize), 0); // FIX-RD90 // RDG1
    slot.vertCount = nv;
    slot.indexCount = nIdx;

#ifdef _WIN32 // FIX-RD90
    long long t1 = 0;
    QueryPerformanceCounter(&t1);
    g_rdGpu.totalUploadMs += static_cast<double>(t1 - t0) * 1000.0 / static_cast<double>(s_qpcFreq);
#endif
}
} // namespace
void rdForgetTexParams(unsigned int texId) // FIX-MEM2b
{ // FIX-MEM2b
    g_rdc.invalidateTex(texId); // FIX-MEM2b
} // FIX-MEM2b

static std::atomic<int8_t> s_rdViewOnCache{-1}; // PERF-PF1
bool ps2xRdViewOn() // FEAT-RD1
{
    int8_t v = s_rdViewOnCache.load(std::memory_order_relaxed);
    if (v < 0)
    {
        extern void ps2xLoadConfig(); // FIX-CFG1
        ps2xLoadConfig(); // FIX-CFG1
        const char *e = std::getenv("PS2X_RD_VIEW");
        v = (e && e[0] == '1') ? 1 : 0;
        s_rdViewOnCache.store(v, std::memory_order_relaxed);
    }
    return v != 0;
}

extern bool ps2xRdForceClassic(); // FEAT-RD49

bool ps2xRdActive() // FEAT-RD49
{
    return ps2xRdViewOn() && !ps2xRdForceClassic();
}

static std::atomic<bool> g_rdNeedGpuReset{false}; // FEAT-RD49

void ps2xRdResetState() // FEAT-RD49
{
    std::lock_guard<std::mutex> lock(g_rdMutex);
    for (size_t i = 0; i < kRdSlotCount; ++i)
    {
        g_rdPinnedSlots[i] = false;
        g_rd3dRing[i].seq = 0u;
        g_rd3dRing[i].sMin = 0u;
        g_rd3dRing[i].sMax = 0u;
        g_rd3dRing[i].verts.clear();
        g_rd3dRing[i].indices.clear();
        g_rd3dRing[i].batches.clear();
        if (s_rdInterpOn) // FIX-FG3b
        {
            s_fg3BaseVerts[i].clear();
            s_fg3PrevPos[i].clear();
            s_fg3VertMatched[i].clear();
        }
    }
    if (s_rdInterpOn) // FIX-FG3b
    {
        s_fg3PrevGen.clear();
        s_fg3PrevGenXyz.clear();
    }
    g_rd3dEvictedMaxSerial = 0u;
    g_rd3dWriteIdx = 0u;
    g_rd3dCount = 0u;
    g_rdEverPublished = false;
    g_rd2dFrames[0] = Rd2DFrame{};
    g_rd2dFrames[1] = Rd2DFrame{};
    g_rdNeedGpuReset.store(true, std::memory_order_release);
    ps2xRdSetDisplayBlend(1.0f); // FIX-RD80
    { // FIX-RD81
        std::lock_guard<std::mutex> snapLock(s_snapMutex);
        s_snapPending.clear();
        copyBufFbps.clear(); // FIX-RD87
        s_snapNeedReset.store(true, std::memory_order_release);
    }
}

float g_rdAspectK = 1.0f; // FEAT-RD16: published each frame by present loop when PS2X_ASPECT=fill & takeover
int g_ps2xWsMode = 1; // FIX-WS2

bool ps2xRdTakeoverOn() // FEAT-RD12
{
    static const bool v = []() {
        extern void ps2xLoadConfig(); // FIX-CFG1
        ps2xLoadConfig(); // FIX-CFG1
        if (!ps2xRdViewOn())
            return false;
        const char *e = std::getenv("PS2X_RD_TAKEOVER");
        if (e && e[0] == '1')
        {
            ps2xSafeLog("[rd] TAKEOVER on: GS raster + readback skipped\n");
            return true;
        }
        return false;
    }();
    return v && ps2xRdActive(); // FEAT-RD49: takeover implies active
}

static inline bool rdSpikeWatchOn() // PROBE-M7
{
    static const bool s_on = []() {
        const char *e = std::getenv("PS2X_SPIKE_WATCH");
        return e && e[0] == '1';
    }();
    return s_on;
}

extern bool ps2xVu1SpikeLookupDraw(uint32_t serial, uint16_t &handlerPc, uint16_t &mscal,
                                   uint8_t &clipRan, uint32_t &nVertsIn, uint32_t &nVertsOut,
                                   float &minW, float &maxW, float &maxAbsXY); // PROBE-M8
extern bool ps2xVu1SpikeLookupGif16(uint32_t serial, uint32_t vertIdx, int32_t &outXpx, int32_t &outYpx); // PROBE-M8

namespace // PROBE-M7
{
struct SpikeVu1BadEntry
{
    uint32_t serial = 0u;
    uint32_t nVerts = 0u;
};

struct SpikeTopEntry
{
    uint64_t tex0 = 0ull;
    uint32_t n = 0u;
    uint32_t serial = 0u;
};

struct SpikeHandlerEntry // PROBE-M8
{
    uint16_t handlerPc = 0u;
    uint32_t n = 0u;
};

static std::mutex s_spikeMtx;
static uint64_t s_spikeVbl = 0ull;
static uint32_t s_spikePrinted = 0u;
static uint32_t s_spikeLinkPrinted = 0u;
static uint32_t s_spikeSumBatches = 0u;
static uint32_t s_spikeSumSpikeBatches = 0u;
static uint32_t s_spikeSumSpikeTris = 0u;
static constexpr size_t kSpikeMaxTop = 64u;
static SpikeTopEntry s_spikeTop[kSpikeMaxTop] = {};
static size_t s_spikeTopCount = 0u;
static constexpr size_t kSpikeMaxHandlers = 32u; // PROBE-M8
static SpikeHandlerEntry s_spikeHandlers[kSpikeMaxHandlers] = {}; // PROBE-M8
static size_t s_spikeHandlerCount = 0u; // PROBE-M8
static std::vector<SpikeVu1BadEntry> s_spikeVu1Bad;
static std::chrono::steady_clock::time_point s_spikeLastSum = std::chrono::steady_clock::now();

static void rdSpikeCheckFrame(const std::vector<RdVert> &verts, const std::vector<uint32_t> &indices,
                              const std::vector<RdBatch> &batches, uint32_t sMin, uint32_t sMax)
{
    (void)sMin;
    std::lock_guard<std::mutex> lk(s_spikeMtx);
    ++s_spikeVbl;
    const uint64_t vbl = s_spikeVbl;
    s_spikeSumBatches += static_cast<uint32_t>(batches.size());

    auto toScreenPx = [](const RdVert &v, const RdBatch &b, float &ox, float &oy) -> bool {
        // PROBE-M7: RdVert.pos[0..3] are homogeneous clip-space (x*w, y*w, z*w, w);
        // dividing by pos[3] and applying RdBatch.vpS/vpO converts to screen pixels.
        for (int c = 0; c < 4; ++c)
        {
            if (!std::isfinite(v.pos[c]))
                return false;
        }
        if (b.vpS[0] != 0.0f && b.vpS[1] != 0.0f && std::fabs(v.pos[3]) > 1e-6f)
        {
            const float invW = 1.0f / v.pos[3];
            ox = v.pos[0] * invW * b.vpS[0] + b.vpO[0];
            oy = v.pos[1] * invW * b.vpS[1] + b.vpO[1];
        }
        else
        {
            ox = v.pos[0];
            oy = v.pos[1];
        }
        return std::isfinite(ox) && std::isfinite(oy);
    };

    constexpr float kMaxCoord = 6000.0f;
    constexpr float kMaxArea = 20.0f * 640.0f * 448.0f;

    for (const RdBatch &batch : batches)
    {
        const uint32_t tris = batch.count / 3u;
        uint32_t spikeTris = 0u;
        RdVert sv0{}, sv1{}, sv2{};
        uint32_t spikeVertRelIdx = 0u; // PROBE-M8
        float spikeRendX = 0.0f, spikeRendY = 0.0f; // PROBE-M8
        const uint32_t batchV0 = (batch.count > 0u && batch.first < indices.size())
                                     ? (batch.baseVertex + indices[batch.first])
                                     : 0u; // PROBE-M8

        for (uint32_t t = 0u; t < tris; ++t)
        {
            const size_t ii = static_cast<size_t>(batch.first) + static_cast<size_t>(t) * 3u;
            if (ii + 2u >= indices.size())
                break;
            const uint32_t i0 = batch.baseVertex + indices[ii];
            const uint32_t i1 = batch.baseVertex + indices[ii + 1u];
            const uint32_t i2 = batch.baseVertex + indices[ii + 2u];
            if (i0 >= verts.size() || i1 >= verts.size() || i2 >= verts.size())
                continue;

            const RdVert &v0 = verts[i0];
            const RdVert &v1 = verts[i1];
            const RdVert &v2 = verts[i2];

            float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f, x2 = 0.0f, y2 = 0.0f;
            const bool ok0 = toScreenPx(v0, batch, x0, y0);
            const bool ok1 = toScreenPx(v1, batch, x1, y1);
            const bool ok2 = toScreenPx(v2, batch, x2, y2);
            bool isSpike = !ok0 || !ok1 || !ok2;
            uint32_t badGlobalIdx = !ok0 ? i0 : (!ok1 ? i1 : i2); // PROBE-M8
            float badRx = !ok0 ? x0 : (!ok1 ? x1 : x2); // PROBE-M8
            float badRy = !ok0 ? y0 : (!ok1 ? y1 : y2); // PROBE-M8
            if (!isSpike)
            {
                if (std::fabs(x0) > kMaxCoord || std::fabs(y0) > kMaxCoord)
                {
                    isSpike = true; badGlobalIdx = i0; badRx = x0; badRy = y0;
                }
                else if (std::fabs(x1) > kMaxCoord || std::fabs(y1) > kMaxCoord)
                {
                    isSpike = true; badGlobalIdx = i1; badRx = x1; badRy = y1;
                }
                else if (std::fabs(x2) > kMaxCoord || std::fabs(y2) > kMaxCoord)
                {
                    isSpike = true; badGlobalIdx = i2; badRx = x2; badRy = y2;
                }
                else
                {
                    const float minX = std::min(x0, std::min(x1, x2));
                    const float maxX = std::max(x0, std::max(x1, x2));
                    const float minY = std::min(y0, std::min(y1, y2));
                    const float maxY = std::max(y0, std::max(y1, y2));
                    const float area = (maxX - minX) * (maxY - minY);
                    if (!std::isfinite(area) || area > kMaxArea)
                    {
                        isSpike = true; badGlobalIdx = i0; badRx = x0; badRy = y0;
                    }
                }
            }
            if (isSpike)
            {
                if (spikeTris == 0u)
                {
                    sv0 = v0;
                    sv1 = v1;
                    sv2 = v2;
                    spikeVertRelIdx = (badGlobalIdx >= batchV0) ? (badGlobalIdx - batchV0) : 0u; // PROBE-M8
                    spikeRendX = badRx; // PROBE-M8
                    spikeRendY = badRy; // PROBE-M8
                }
                ++spikeTris;
            }
        }

        if (spikeTris > 0u)
        {
            const uint32_t batchSerial = batch.kickSerial & 0x3FFFFFFFu;
            ++s_spikeSumSpikeBatches;
            s_spikeSumSpikeTris += spikeTris;

            uint16_t m8Handler = 0u, m8Mscal = 0u; // PROBE-M8
            uint8_t m8ClipRan = 0u; // PROBE-M8
            uint32_t m8Vin = 0u, m8Vout = 0u; // PROBE-M8
            float m8MinW = 0.0f, m8MaxW = 0.0f, m8MaxAbsXY = 0.0f; // PROBE-M8
            (void)ps2xVu1SpikeLookupDraw(batchSerial, m8Handler, m8Mscal, m8ClipRan,
                                         m8Vin, m8Vout, m8MinW, m8MaxW, m8MaxAbsXY); // PROBE-M8

            bool foundH = false; // PROBE-M8
            for (size_t k = 0u; k < s_spikeHandlerCount; ++k)
            {
                if (s_spikeHandlers[k].handlerPc == m8Handler)
                {
                    ++s_spikeHandlers[k].n;
                    foundH = true;
                    break;
                }
            }
            if (!foundH && s_spikeHandlerCount < kSpikeMaxHandlers)
                s_spikeHandlers[s_spikeHandlerCount++] = SpikeHandlerEntry{m8Handler, 1u};

            bool foundTop = false;
            for (size_t k = 0u; k < s_spikeTopCount; ++k)
            {
                if (s_spikeTop[k].tex0 == batch.tex0)
                {
                    ++s_spikeTop[k].n;
                    foundTop = true;
                    break;
                }
            }
            if (!foundTop && s_spikeTopCount < kSpikeMaxTop)
                s_spikeTop[s_spikeTopCount++] = SpikeTopEntry{batch.tex0, 1u, batchSerial};

            if (s_spikePrinted < 150u)
            {
                ++s_spikePrinted;
                int32_t gifXpx = 0, gifYpx = 0; // PROBE-M8
                (void)ps2xVu1SpikeLookupGif16(batchSerial, spikeVertRelIdx, gifXpx, gifYpx); // PROBE-M8
                ps2xSafeLog("[spike] batchSerial=%u prim=%llx tex0=%llx tris=%u spikeTris=%u "
                            "v0=(%g,%g,%g,%g) v1=(%g,%g,%g,%g) v2=(%g,%g,%g,%g) vbl=%llu "
                            "gif16=(%d,%d)px renderer=(%g,%g) "
                            "handler=0x%04x mscal=0x%04x clipRan=%d vin=%u vout=%u minW=%g maxW=%g\n",
                            batchSerial,
                            static_cast<unsigned long long>(batch.prim),
                            static_cast<unsigned long long>(batch.tex0),
                            tris, spikeTris,
                            sv0.pos[0], sv0.pos[1], sv0.pos[2], sv0.pos[3],
                            sv1.pos[0], sv1.pos[1], sv1.pos[2], sv1.pos[3],
                            sv2.pos[0], sv2.pos[1], sv2.pos[2], sv2.pos[3],
                            static_cast<unsigned long long>(vbl),
                            gifXpx, gifYpx, spikeRendX, spikeRendY,
                            m8Handler, m8Mscal, static_cast<int>(m8ClipRan),
                            m8Vin, m8Vout, m8MinW, m8MaxW);
            }
        }
    }

    if (!s_spikeVu1Bad.empty())
    {
        size_t keep = 0u;
        for (size_t i = 0u; i < s_spikeVu1Bad.size(); ++i)
        {
            const SpikeVu1BadEntry &e = s_spikeVu1Bad[i];
            bool inRenderer = false;
            for (const RdBatch &b : batches)
            {
                if ((b.kickSerial & 0x3FFFFFFFu) == e.serial)
                {
                    inRenderer = true;
                    break;
                }
            }
            const bool resolved = inRenderer || (sMax != 0u && e.serial <= sMax);
            if (resolved)
            {
                if (s_spikeLinkPrinted < 100u)
                {
                    ++s_spikeLinkPrinted;
                    ps2xSafeLog("[spike-link] serial=%u vu1bad=1 inRenderer=%d\n",
                                e.serial, inRenderer ? 1 : 0);
                }
            }
            else
            {
                s_spikeVu1Bad[keep++] = e;
            }
        }
        s_spikeVu1Bad.resize(keep);
    }

    const auto now = std::chrono::steady_clock::now();
    if (std::chrono::duration<double>(now - s_spikeLastSum).count() >= 5.0)
    {
        char topBuf[512];
        int pos = 0;
        bool used[kSpikeMaxTop] = {};
        for (int t = 0; t < 6; ++t)
        {
            size_t best = kSpikeMaxTop;
            for (size_t i = 0u; i < s_spikeTopCount; ++i)
            {
                if (!used[i] && (best == kSpikeMaxTop || s_spikeTop[i].n > s_spikeTop[best].n))
                    best = i;
            }
            if (best == kSpikeMaxTop)
                break;
            used[best] = true;
            pos += std::snprintf(topBuf + pos, sizeof(topBuf) - static_cast<size_t>(pos),
                                 "%stex0=%llx n=%u serial=%u",
                                 t == 0 ? "" : " ; ",
                                 static_cast<unsigned long long>(s_spikeTop[best].tex0),
                                 s_spikeTop[best].n, s_spikeTop[best].serial);
        }
        if (pos == 0)
            std::snprintf(topBuf, sizeof(topBuf), "none");
        ps2xSafeLog("[spike-sum] batches=%u spikeBatches=%u spikeTris=%u top: %s\n",
                    s_spikeSumBatches, s_spikeSumSpikeBatches, s_spikeSumSpikeTris, topBuf);
        char hBuf[512]; // PROBE-M8
        int hPos = 0;
        for (size_t i = 0u; i < s_spikeHandlerCount; ++i)
        {
            hPos += std::snprintf(hBuf + hPos, sizeof(hBuf) - static_cast<size_t>(hPos),
                                  "%s0x%04x->%u", i == 0u ? "" : " ",
                                  s_spikeHandlers[i].handlerPc, s_spikeHandlers[i].n);
        }
        if (hPos == 0)
            std::snprintf(hBuf, sizeof(hBuf), "none");
        ps2xSafeLog("[spike-h] %s\n", hBuf); // PROBE-M8
        s_spikeSumBatches = 0u;
        s_spikeSumSpikeBatches = 0u;
        s_spikeSumSpikeTris = 0u;
        s_spikeTopCount = 0u;
        s_spikeHandlerCount = 0u; // PROBE-M8
        s_spikeLastSum = now;
    }
}
} // namespace

void ps2xRdSpikeNoteVu1Bad(uint32_t kickSerial, uint32_t nVerts) // PROBE-M7
{
    if (!rdSpikeWatchOn() || kickSerial == 0u)
        return;
    std::lock_guard<std::mutex> lk(s_spikeMtx);
    if (s_spikeVu1Bad.size() < 1024u)
        s_spikeVu1Bad.push_back(SpikeVu1BadEntry{kickSerial & 0x3FFFFFFFu, nVerts});
}

// FEAT-ENH2: camera of the frame the next ps2xRdPublishLean call publishes
void ps2xRdPublishCamera(const float *camera)
{
    std::lock_guard<std::mutex> lock(g_rdMutex);
    g_rdPendingCameraValid = camera != nullptr;
    if (camera)
        std::memcpy(g_rdPendingCamera, camera, sizeof(g_rdPendingCamera));
}

void ps2xRdPublishLean(std::vector<RdVert> &verts, std::vector<uint32_t> &indices, std::vector<RdBatch> &batches, uint32_t skippedDraws, uint32_t maskedDraws, float vpScaleZ, float vpOffsetZ) // FEAT-RD14
{
    uint32_t sMin = 0u; // FEAT-RD13
    uint32_t sMax = 0u; // FEAT-RD13
    for (const RdBatch &batch : batches)
    {
        const uint32_t ms = batch.kickSerial & 0x3FFFFFFFu;
        if (ms != 0u)
        {
            if (sMin == 0u || ms < sMin)
                sMin = ms;
            if (ms > sMax)
                sMax = ms;
        }
    }
    if (rdSpikeWatchOn()) // PROBE-M7
        rdSpikeCheckFrame(verts, indices, batches, sMin, sMax);

    std::lock_guard<std::mutex> lock(g_rdMutex);
    static const bool s_fg1Stats = []() { // PROBE-FG1
        extern void ps2xLoadConfig();
        ps2xLoadConfig();
        const char *e = std::getenv("PS2X_RD_INTERP_STATS");
        return e && e[0] == '1';
    }(); // PROBE-FG1
    static const bool s_fg2Stats = []() { // PROBE-FG2
        extern void ps2xLoadConfig();
        ps2xLoadConfig();
        const char *e = std::getenv("PS2X_RD_INTERP_STATS2");
        return e && e[0] == '1';
    }(); // PROBE-FG2
    if (vpScaleZ != 0.0f) // FEAT-RD11
    {
        g_rdLastVpScaleZ = vpScaleZ;
        g_rdLastVpOffsetZ = vpOffsetZ;
    }
    if (g_rdPendingCameraValid) // FEAT-ENH2
    {
        std::memcpy(g_rdLastCamera, g_rdPendingCamera, sizeof(g_rdLastCamera));
        g_rdLastCameraValid = true;
    }
    size_t chosen = kRdSlotCount; // FEAT-RD34: never overwrite a pinned slot
    for (size_t step = 0; step < kRdSlotCount; ++step)
    {
        const size_t cand = (g_rd3dWriteIdx + step) % kRdSlotCount;
        if (!g_rdPinnedSlots[cand] && g_rd3dRing[cand].seq == 0u)
        {
            chosen = cand;
            break;
        }
    }
    if (chosen == kRdSlotCount)
    {
        uint64_t bestSeq = ~0ull;
        for (size_t cand = 0; cand < kRdSlotCount; ++cand)
        {
            if (!g_rdPinnedSlots[cand] && g_rd3dRing[cand].seq < bestSeq)
            {
                bestSeq = g_rd3dRing[cand].seq;
                chosen = cand;
            }
        }
    }
    if (chosen == kRdSlotCount) // FEAT-RD34: all slots pinned/busy -> drop incoming 3D frame
        return;
    Rd3DFrame &slot = g_rd3dRing[chosen]; // FEAT-RD13 // FEAT-RD34
    if (slot.seq != 0u && slot.sMax > g_rd3dEvictedMaxSerial)
        g_rd3dEvictedMaxSerial = slot.sMax;
    if (s_fg1Stats) // PROBE-FG1
    {
        static Rd3DFrame s_fg1Prev;
        static bool s_fg1HasPrev = false;
        static std::chrono::steady_clock::time_point s_fg1SecStart{};
        static uint32_t s_fg1Frames = 0u;
        static uint32_t s_fg1Batches = 0u;
        static uint32_t s_fg1PosMatch = 0u;
        static uint32_t s_fg1GreedyMatch = 0u;
        static uint32_t s_fg1Unmatched = 0u;
        static uint32_t s_fg1Verts = 0u;
        static double s_fg1SumD = 0.0;
        static float s_fg1MaxD = 0.0f;
        static uint32_t s_fg1TeleportBatches = 0u;
        static uint32_t s_fg1CamHashChanged = 0u;
        static std::vector<float> s_fg1Deltas;

        // RdVert.pos[0..1] are homogeneous clip-space (x_ndc * w, y_ndc * w), neither pixels nor GS 12.4.
        // Dividing by pos[3] and applying RdBatch.vpS/vpO converts to screen pixels (xyoffset cancels in |x1 - x0|).
        auto toScreenPx = [](const RdVert &v, const RdBatch &b, float &ox, float &oy) {
            if (b.vpS[0] != 0.0f && b.vpS[1] != 0.0f && std::fabs(v.pos[3]) > 1e-6f)
            {
                const float invW = 1.0f / v.pos[3];
                ox = v.pos[0] * invW * b.vpS[0] + b.vpO[0];
                oy = v.pos[1] * invW * b.vpS[1] + b.vpO[1];
            }
            else
            {
                ox = v.pos[0];
                oy = v.pos[1];
            }
        };

        ++s_fg1Frames;
        s_fg1Batches += static_cast<uint32_t>(batches.size());
        if (s_fg1HasPrev)
        {
            const size_t nNew = batches.size();
            const size_t nPrev = s_fg1Prev.batches.size();
            for (size_t i = 0; i < nNew; ++i)
            {
                const RdBatch &bNew = batches[i];
                size_t matchIdx = nPrev;
                if (i < nPrev)
                {
                    const RdBatch &bPrev = s_fg1Prev.batches[i];
                    if (bNew.count == bPrev.count && bNew.prim == bPrev.prim && bNew.tex0 == bPrev.tex0 &&
                        bNew.alpha == bPrev.alpha && bNew.test == bPrev.test)
                    {
                        matchIdx = i;
                        ++s_fg1PosMatch;
                    }
                }
                if (matchIdx == nPrev)
                {
                    const size_t winEnd = std::min(nPrev, i + 16u);
                    for (size_t j = i; j < winEnd; ++j)
                    {
                        const RdBatch &bPrev = s_fg1Prev.batches[j];
                        if (bNew.count == bPrev.count && bNew.prim == bPrev.prim && bNew.tex0 == bPrev.tex0)
                        {
                            matchIdx = j;
                            ++s_fg1GreedyMatch;
                            break;
                        }
                    }
                }
                if (matchIdx == nPrev)
                {
                    ++s_fg1Unmatched;
                    continue;
                }
                const RdBatch &bPrev = s_fg1Prev.batches[matchIdx];
                if (bNew.camHash != bPrev.camHash)
                    ++s_fg1CamHashChanged;

                float batchMaxD = 0.0f;
                const bool useNewIdx = !indices.empty() && static_cast<size_t>(bNew.first) + bNew.count <= indices.size();
                const bool usePrevIdx = !s_fg1Prev.indices.empty() && static_cast<size_t>(bPrev.first) + bPrev.count <= s_fg1Prev.indices.size();
                for (uint32_t k = 0; k < bNew.count; ++k)
                {
                    const uint32_t vi1 = (useNewIdx ? indices[bNew.first + k] : (bNew.first + k)) + bNew.baseVertex;
                    const uint32_t vi0 = (usePrevIdx ? s_fg1Prev.indices[bPrev.first + k] : (bPrev.first + k)) + bPrev.baseVertex;
                    if (vi1 >= verts.size() || vi0 >= s_fg1Prev.verts.size())
                        continue;
                    float x1 = 0.0f, y1 = 0.0f, x0 = 0.0f, y0 = 0.0f;
                    toScreenPx(verts[vi1], bNew, x1, y1);
                    toScreenPx(s_fg1Prev.verts[vi0], bPrev, x0, y0);
                    const float d = std::max(std::fabs(x1 - x0), std::fabs(y1 - y0));
                    s_fg1SumD += static_cast<double>(d);
                    if (d > s_fg1MaxD)
                        s_fg1MaxD = d;
                    if (d > batchMaxD)
                        batchMaxD = d;
                    s_fg1Deltas.push_back(d);
                    ++s_fg1Verts;
                }
                if (batchMaxD > 64.0f)
                    ++s_fg1TeleportBatches;
            }
        }
        s_fg1Prev.verts = verts;
        s_fg1Prev.indices = indices;
        s_fg1Prev.batches = batches;
        s_fg1HasPrev = true;

        const auto nowFg1 = std::chrono::steady_clock::now();
        if (s_fg1SecStart.time_since_epoch().count() == 0)
        {
            s_fg1SecStart = nowFg1;
        }
        else if (nowFg1 - s_fg1SecStart >= std::chrono::seconds(1))
        {
            const double meanD = (s_fg1Verts > 0u) ? (s_fg1SumD / static_cast<double>(s_fg1Verts)) : 0.0;
            float p95D = 0.0f;
            if (!s_fg1Deltas.empty())
            {
                const size_t p95Idx = std::min(s_fg1Deltas.size() - 1u, static_cast<size_t>(0.95 * static_cast<double>(s_fg1Deltas.size() - 1u)));
                std::nth_element(s_fg1Deltas.begin(), s_fg1Deltas.begin() + p95Idx, s_fg1Deltas.end());
                p95D = s_fg1Deltas[p95Idx];
            }
            ps2xSafeLog("[fg1] frames=%u batches=%u posMatch=%u greedyMatch=%u unmatched=%u verts=%u meanD=%.2f p95D=%.2f maxD=%.1f teleportBatches=%u camHashChanged=%u\n",
                        s_fg1Frames, s_fg1Batches, s_fg1PosMatch, s_fg1GreedyMatch, s_fg1Unmatched,
                        s_fg1Verts, meanD, static_cast<double>(p95D), static_cast<double>(s_fg1MaxD),
                        s_fg1TeleportBatches, s_fg1CamHashChanged);
            s_fg1Frames = 0u;
            s_fg1Batches = 0u;
            s_fg1PosMatch = 0u;
            s_fg1GreedyMatch = 0u;
            s_fg1Unmatched = 0u;
            s_fg1Verts = 0u;
            s_fg1SumD = 0.0;
            s_fg1MaxD = 0.0f;
            s_fg1TeleportBatches = 0u;
            s_fg1CamHashChanged = 0u;
            s_fg1Deltas.clear();
            s_fg1SecStart = nowFg1;
        }
    } // PROBE-FG1
    if (s_fg2Stats) // PROBE-FG2b
    {
        static Rd3DFrame s_fg2Prev;
        static bool s_fg2HasPrev = false;
        static std::vector<Fg2bKeys> s_fg2PrevKeys;
        static std::chrono::steady_clock::time_point s_fg2SecStart{};
        static uint32_t s_fg2Frames = 0u;
        static uint32_t s_fg2CheckedFrames = 0u;
        static uint32_t s_fg2StillFrames = 0u;
        static uint32_t s_fg2Hist = 0u;
        static uint32_t s_fg2T1 = 0u;
        static uint32_t s_fg2T2 = 0u;
        static uint32_t s_fg2T3 = 0u;
        static uint32_t s_fg2Unmatched = 0u;
        static uint64_t s_fg2TotalBatchVerts = 0u;
        static uint64_t s_fg2UnmatchedVerts = 0u;
        static uint32_t s_fg2Verts = 0u;
        static double s_fg2SumD = 0.0;
        static float s_fg2MaxD = 0.0f;
        static uint32_t s_fg2TeleportBatches = 0u;
        static std::vector<float> s_fg2Deltas;

        auto toScreenPx = [](const RdVert &v, const RdBatch &b, float &ox, float &oy) {
            if (b.vpS[0] != 0.0f && b.vpS[1] != 0.0f && std::fabs(v.pos[3]) > 1e-6f)
            {
                const float invW = 1.0f / v.pos[3];
                ox = v.pos[0] * invW * b.vpS[0] + b.vpO[0];
                oy = v.pos[1] * invW * b.vpS[1] + b.vpO[1];
            }
            else
            {
                ox = v.pos[0];
                oy = v.pos[1];
            }
        };

        const auto nowFg2 = std::chrono::steady_clock::now();
        ++s_fg2Frames;
        const size_t nNew = batches.size();
        std::vector<Fg2bKeys> newKeys(nNew);
        for (size_t i = 0; i < nNew; ++i)
            newKeys[i] = rdComputeBatchKeys(batches[i], verts, indices);

        if (s_fg2HasPrev)
        {
            const size_t nPrev = s_fg2Prev.batches.size();
            std::vector<uint8_t> newMatched(nNew, 0u);
            std::vector<uint8_t> prevMatched(nPrev, 0u);
            std::vector<size_t> matchPrevIdx(nNew, 0u);
            std::vector<uint8_t> matchTier(nNew, 0u);

            for (size_t tier = 0; tier < 3; ++tier)
            {
                std::unordered_map<uint64_t, std::vector<size_t>> prevMap;
                prevMap.reserve(nPrev);
                for (size_t j = 0; j < nPrev; ++j)
                {
                    if (!prevMatched[j])
                        prevMap[s_fg2PrevKeys[j].k[tier]].push_back(j);
                }
                std::unordered_map<uint64_t, size_t> seenCount;
                seenCount.reserve(nNew);
                for (size_t i = 0; i < nNew; ++i)
                {
                    if (newMatched[i])
                        continue;
                    const uint64_t key = newKeys[i].k[tier];
                    const size_t occ = seenCount[key]++;
                    const auto it = prevMap.find(key);
                    if (it != prevMap.end() && occ < it->second.size())
                    {
                        const size_t j = it->second[occ];
                        newMatched[i] = 1u;
                        prevMatched[j] = 1u;
                        matchPrevIdx[i] = j;
                        matchTier[i] = static_cast<uint8_t>(tier + 1u);
                    }
                }
            }

            uint32_t movers = 0u;
            for (size_t i = 0; i < nNew; ++i)
            {
                const RdBatch &bNew = batches[i];
                s_fg2TotalBatchVerts += static_cast<uint64_t>(bNew.count);
                if (!newMatched[i])
                {
                    ++s_fg2Unmatched;
                    s_fg2UnmatchedVerts += static_cast<uint64_t>(bNew.count);
                    continue;
                }
                if (matchTier[i] == 1u)
                    ++s_fg2T1;
                else if (matchTier[i] == 2u)
                    ++s_fg2T2;
                else
                {
                    ++s_fg2T3;
                    continue;
                }

                const RdBatch &bPrev = s_fg2Prev.batches[matchPrevIdx[i]];
                float batchMaxD = 0.0f;
                const bool useNewIdx = !indices.empty() && static_cast<size_t>(bNew.first) + bNew.count <= indices.size();
                const bool usePrevIdx = !s_fg2Prev.indices.empty() && static_cast<size_t>(bPrev.first) + bPrev.count <= s_fg2Prev.indices.size();
                const uint32_t vCount = std::min(bNew.count, bPrev.count);
                for (uint32_t k = 0; k < vCount; ++k)
                {
                    const uint32_t vi1 = (useNewIdx ? indices[bNew.first + k] : (bNew.first + k)) + bNew.baseVertex;
                    const uint32_t vi0 = (usePrevIdx ? s_fg2Prev.indices[bPrev.first + k] : (bPrev.first + k)) + bPrev.baseVertex;
                    if (vi1 >= verts.size() || vi0 >= s_fg2Prev.verts.size())
                        continue;
                    float x1 = 0.0f, y1 = 0.0f, x0 = 0.0f, y0 = 0.0f;
                    toScreenPx(verts[vi1], bNew, x1, y1);
                    toScreenPx(s_fg2Prev.verts[vi0], bPrev, x0, y0);
                    const float d = std::max(std::fabs(x1 - x0), std::fabs(y1 - y0));
                    s_fg2SumD += static_cast<double>(d);
                    if (d > s_fg2MaxD)
                        s_fg2MaxD = d;
                    if (d > batchMaxD)
                        batchMaxD = d;
                    if (d >= 0.05f)
                        ++movers;
                    s_fg2Deltas.push_back(d);
                    ++s_fg2Verts;
                }
                if (batchMaxD > 64.0f)
                    ++s_fg2TeleportBatches;
            }

            const bool isStill = (movers == 0u);
            s_fg2Hist = (s_fg2Hist << 1) | (isStill ? 1u : 0u);
            ++s_fg2CheckedFrames;
            if (isStill)
                ++s_fg2StillFrames;
        }
        s_fg2Prev.verts = verts;
        s_fg2Prev.indices = indices;
        s_fg2Prev.batches = batches;
        s_fg2PrevKeys.swap(newKeys);
        s_fg2HasPrev = true;

        if (s_fg2SecStart.time_since_epoch().count() == 0)
        {
            s_fg2SecStart = nowFg2;
        }
        else if (nowFg2 - s_fg2SecStart >= std::chrono::seconds(1))
        {
            const uint32_t totalMatched = s_fg2T1 + s_fg2T2 + s_fg2T3;
            const uint32_t totalChecked = totalMatched + s_fg2Unmatched;
            const double matchedPct = (totalChecked > 0u) ? (100.0 * static_cast<double>(totalMatched) / static_cast<double>(totalChecked)) : 0.0;
            const double unmatchedVertPct = (s_fg2TotalBatchVerts > 0u) ? (100.0 * static_cast<double>(s_fg2UnmatchedVerts) / static_cast<double>(s_fg2TotalBatchVerts)) : 0.0;
            const double meanD = (s_fg2Verts > 0u) ? (s_fg2SumD / static_cast<double>(s_fg2Verts)) : 0.0;
            float p95D = 0.0f;
            if (!s_fg2Deltas.empty())
            {
                const size_t p95Idx = std::min(s_fg2Deltas.size() - 1u, static_cast<size_t>(0.95 * static_cast<double>(s_fg2Deltas.size() - 1u)));
                std::nth_element(s_fg2Deltas.begin(), s_fg2Deltas.begin() + p95Idx, s_fg2Deltas.end());
                p95D = s_fg2Deltas[p95Idx];
            }
            const double stillPct = (s_fg2CheckedFrames > 0u) ? (100.0 * static_cast<double>(s_fg2StillFrames) / static_cast<double>(s_fg2CheckedFrames)) : 0.0;
            char histStr[33];
            for (int b = 0; b < 32; ++b)
            {
                const uint32_t bit = (s_fg2Hist >> (31 - b)) & 1u;
                histStr[b] = bit ? 'S' : 'M';
            }
            histStr[32] = '\0';
            ps2xSafeLog("[fg2b] frames=%u matchedPct=%.1f t1=%u t2=%u t3=%u unmatched=%u unmatchedVertPct=%.1f meanD=%.3f p95D=%.2f maxD=%.1f teleport=%u stillPct=%.0f hist=%s\n",
                        s_fg2Frames, matchedPct, s_fg2T1, s_fg2T2, s_fg2T3, s_fg2Unmatched,
                        unmatchedVertPct, meanD, static_cast<double>(p95D), static_cast<double>(s_fg2MaxD),
                        s_fg2TeleportBatches, stillPct, histStr);
            s_fg2Frames = 0u;
            s_fg2CheckedFrames = 0u;
            s_fg2StillFrames = 0u;
            s_fg2T1 = 0u;
            s_fg2T2 = 0u;
            s_fg2T3 = 0u;
            s_fg2Unmatched = 0u;
            s_fg2TotalBatchVerts = 0u;
            s_fg2UnmatchedVerts = 0u;
            s_fg2Verts = 0u;
            s_fg2SumD = 0.0;
            s_fg2MaxD = 0.0f;
            s_fg2TeleportBatches = 0u;
            s_fg2Deltas.clear();
            s_fg2SecStart = nowFg2;
        }
    } // PROBE-FG2b
    slot.verts.swap(verts);
    slot.indices.swap(indices);
    slot.batches.swap(batches);
    slot.skipped = skippedDraws;
    slot.masked = maskedDraws;
    slot.vpScaleZ = g_rdLastVpScaleZ;
    slot.vpOffsetZ = g_rdLastVpOffsetZ;
    std::memcpy(slot.camera, g_rdLastCamera, sizeof(slot.camera)); // FEAT-ENH2
    slot.cameraValid = g_rdLastCameraValid; // FEAT-ENH2
    slot.sMin = sMin;
    slot.sMax = sMax;
    slot.seq = ++g_rd3dSeq;
    g_rd3dWriteIdx = (chosen + 1u) % kRdSlotCount;
    if (g_rd3dCount < kRdSlotCount)
        ++g_rd3dCount;
    g_rdEverPublished = true;
    ++s_publishedSinceFill; // PROBE-E7b
    drainRdOrderPendingLocked(); // FIX-T91
}

void ps2xRdPublish(const RdVert *v, size_t n, const RdBatch *b, size_t nb, uint32_t skippedDraws, uint32_t maskedDraws, float vpScaleZ, float vpOffsetZ) // FEAT-RD2 // FEAT-RD11
{
    static thread_local std::vector<RdVert> t_staging;
    static thread_local std::vector<uint32_t> t_idxStaging; // FEAT-RD14
    static thread_local std::vector<RdBatch> t_batchStaging;
    if (v && n > 0)
    {
        t_staging.assign(v, v + n);
        t_idxStaging.resize(n);
        for (size_t i = 0; i < n; ++i)
            t_idxStaging[i] = static_cast<uint32_t>(i);
    }
    else
    {
        t_staging.clear();
        t_idxStaging.clear();
    }
    if (b && nb > 0)
        t_batchStaging.assign(b, b + nb);
    else
        t_batchStaging.clear();
    ps2xRdPublishLean(t_staging, t_idxStaging, t_batchStaging, skippedDraws, maskedDraws, vpScaleZ, vpOffsetZ);
}

static bool rdSerialInRanges(uint32_t s, const std::vector<RdSerialRange> &ranges) // FEAT-RD33
{
    if (s == 0u || ranges.empty())
        return false;
    size_t lo = 0u, hi = ranges.size();
    while (lo < hi)
    {
        const size_t mid = lo + (hi - lo) / 2u;
        if (ranges[mid].last < s)
            lo = mid + 1u;
        else if (ranges[mid].first > s)
            hi = mid;
        else
            return true;
    }
    return false;
}

// FIX-V3R: env-gated tail tolerance for 2D/3D cover chooser
static const uint32_t s_coverTol = []{
    extern void ps2xLoadConfig();
    ps2xLoadConfig();
    const char *e = std::getenv("PS2X_RD_COVER_TOL");
    return (e && *e) ? static_cast<uint32_t>(std::strtoul(e, nullptr, 0)) : 0u;
}(); // FIX-V3R

static bool rdRingCoversRanges(uint32_t ringMin, uint32_t ringMax, const std::vector<RdSerialRange> &ranges) // FEAT-RD33 // FIX-V3R
{
    if (ranges.empty())
        return true;
    if (ringMin == 0u)
        return false;
    if (s_coverTol == 0u)
        return ringMin <= ranges.front().first && ranges.back().last <= ringMax;
    for (const RdSerialRange &r : ranges) // FIX-V3R
    {
        if (r.first < ringMin)
            return false;
        if (static_cast<uint64_t>(r.last) > static_cast<uint64_t>(ringMax) + s_coverTol)
            return false;
    }
    return true;
}

void ps2xRdPublish2D(const RdVert *v, size_t n, const Rd2DBatch *b, size_t nb, uint32_t rtSkipped, uint32_t pointLineSkipped, uint32_t gMin, uint32_t gMax, const uint32_t *mainRangePairs, size_t numMainRanges) // FEAT-RD8 // FEAT-RD13 // FEAT-RD33
{
    static thread_local std::vector<RdVert> t_staging2d;
    static thread_local std::vector<Rd2DBatch> t_batchStaging2d;
    static thread_local std::vector<RdSerialRange> t_rangeStaging; // FEAT-RD33
    if (v && n > 0)
        t_staging2d.assign(v, v + n);
    else
        t_staging2d.clear();
    if (b && nb > 0)
        t_batchStaging2d.assign(b, b + nb);
    else
        t_batchStaging2d.clear();
    t_rangeStaging.clear();
    uint32_t serialCnt = 0u;
    if (mainRangePairs && numMainRanges > 0)
    {
        t_rangeStaging.reserve(numMainRanges);
        for (size_t i = 0; i < numMainRanges; ++i)
        {
            const uint32_t a = mainRangePairs[i * 2u];
            const uint32_t bEnd = mainRangePairs[i * 2u + 1u];
            t_rangeStaging.push_back(RdSerialRange{a, bEnd});
            if (bEnd >= a)
                serialCnt += (bEnd - a + 1u);
        }
    }

    std::lock_guard<std::mutex> lock(g_rdMutex);
    if (serialCnt == 0u) ++g_rdGpu.noMainFrames; // FEAT-RD33b
    { // PROBE-STALL2
        static const bool s_blkStallLogOn = []() { const char *e = std::getenv("PS2X_STALL_LOG"); return e && e[0] == '1'; }(); // PROBE-STALL2
        if (s_blkStallLogOn) { // PROBE-STALL2
            static bool s_blkInRun = false; // PROBE-STALL2
            static double s_blkStartMs = 0.0; // PROBE-STALL2
            static uint32_t s_blkFrames = 0u; // PROBE-STALL2
            static size_t s_blkFirst2d = 0u; // PROBE-STALL2
            if (serialCnt == 0u) { // PROBE-STALL2
                if (!s_blkInRun) { // PROBE-STALL2
                    s_blkInRun = true; // PROBE-STALL2
                    s_blkStartMs = ps2xProbeNowMs(); // PROBE-STALL2
                    s_blkFrames = 1u; // PROBE-STALL2
                    s_blkFirst2d = n; // PROBE-STALL2
                    static uint32_t s_blkDumps = 0u; // PROBE-BLK1
                    if (s_blkDumps < 6u) { // PROBE-BLK1
                        ++s_blkDumps; // PROBE-BLK1
                        ::ps2xSafeLog("[blkdump] t=%.0f nverts=%zu nbatches=%zu\n", s_blkStartMs, n, nb); // PROBE-BLK1
                        for (size_t bi = 0; b && bi < nb && bi < 8u; ++bi) { // PROBE-BLK1
                            const Rd2DBatch &bb = b[bi]; // PROBE-BLK1
                            float mnx = 1e30f, mny = 1e30f, mxx = -1e30f, mxy = -1e30f; // PROBE-BLK1
                            for (uint32_t vi = bb.first; v && vi < bb.first + bb.count && vi < n; ++vi) { // PROBE-BLK1
                                if (v[vi].pos[0] < mnx) mnx = v[vi].pos[0]; // PROBE-BLK1
                                if (v[vi].pos[0] > mxx) mxx = v[vi].pos[0]; // PROBE-BLK1
                                if (v[vi].pos[1] < mny) mny = v[vi].pos[1]; // PROBE-BLK1
                                if (v[vi].pos[1] > mxy) mxy = v[vi].pos[1]; // PROBE-BLK1
                            } // PROBE-BLK1
                            ::ps2xSafeLog("[blkdump] b%zu first=%u count=%u primtype=%u prim=0x%llx tbp0=0x%x tex_psm=0x%x fbp=0x%x fb_psm=0x%x alpha=0x%llx abe=%u tex0=0x%llx frame=0x%llx x=[%.1f,%.1f] y=[%.1f,%.1f]\n", // PROBE-BLK1
                                          bi, bb.first, bb.count, static_cast<unsigned>(bb.prim & 7ull), static_cast<unsigned long long>(bb.prim), // PROBE-BLK1
                                          static_cast<unsigned>(bb.tex0 & 0x3FFFull), static_cast<unsigned>((bb.tex0 >> 20) & 0x3Full), // PROBE-BLK1
                                          static_cast<unsigned>(bb.frame & 0x1FFull), static_cast<unsigned>((bb.frame >> 24) & 0x3Full), // PROBE-BLK1
                                          static_cast<unsigned long long>(bb.alpha), static_cast<unsigned>((bb.prim >> 6) & 1ull), // PROBE-BLK1
                                          static_cast<unsigned long long>(bb.tex0), static_cast<unsigned long long>(bb.frame), // PROBE-BLK1
                                          mnx, mxx, mny, mxy); // PROBE-BLK1
                        } // PROBE-BLK1
                    } // PROBE-BLK1
                } else { // PROBE-STALL2
                    ++s_blkFrames; // PROBE-STALL2
                } // PROBE-STALL2
            } else if (s_blkInRun) { // PROBE-STALL2
                if (s_blkFrames <= 120u) { // PROBE-STALL2
                    ::ps2xSafeLog("[blk] t=%.0f frames=%u 2d=%zu\n", s_blkStartMs, s_blkFrames, s_blkFirst2d); // PROBE-STALL2
                } else { // PROBE-STALL2
                    ::ps2xSafeLog("[blk] long t=%.0f frames=%u\n", s_blkStartMs, s_blkFrames); // PROBE-STALL2
                } // PROBE-STALL2
                s_blkInRun = false; // PROBE-STALL2
                s_blkFrames = 0u; // PROBE-STALL2
            } // PROBE-STALL2
        } // PROBE-STALL2
    } // PROBE-STALL2
    std::swap(g_rd2dFrames[1], g_rd2dFrames[0]); // FEAT-RD13: previous <- newest
    g_rd2dFrames[0].verts.swap(t_staging2d);
    g_rd2dFrames[0].batches.swap(t_batchStaging2d);
    g_rd2dFrames[0].mainRanges.swap(t_rangeStaging); // FEAT-RD33
    g_rd2dFrames[0].mainSerialCount = serialCnt;     // FEAT-RD33
    g_rd2dFrames[0].rtSkipped = rtSkipped;
    g_rd2dFrames[0].pointLineSkipped = pointLineSkipped;
    g_rd2dFrames[0].gMin = gMin;
    g_rd2dFrames[0].gMax = gMax;
    g_rd2dFrames[0].seq = ++g_rd2dSeq; // FIX-T88
    g_rd2dFrames[0].guestFlip = g_ps2xGuestFlipSeq; // FIX-TV
    g_rd2dFrames[0].valid = true;
    g_rdEverPublished = true;
    ++s_publishedSinceFill; // PROBE-E7b
    { // FIX-TV
        const float tvVpW = static_cast<float>(g_rdPresentW.load(std::memory_order_relaxed));
        const float tvVpH = static_cast<float>(g_rdPresentH.load(std::memory_order_relaxed));
        float tvX0 = 0.0f, tvY0 = 0.0f, tvX1 = 0.0f, tvY1 = 0.0f;
        g_rd2dFrames[0].hasTv = rdFindNonFullE00Batch(g_rd2dFrames[0].batches, g_rd2dFrames[0].verts,
                                                      tvVpW, tvVpH, true, tvX0, tvY0, tvX1, tvY1);
    }
    // FIX-T88 / FIX-T91: enqueue complete publish for strict in-order mode without overwriting uncovered pending publishes
    g_rdOrderPendingQueue.push_back(g_rd2dFrames[0]);
    while (g_rdOrderPendingQueue.size() > 6u)
        g_rdOrderPendingQueue.pop_front();
    drainRdOrderPendingLocked();
}

void ps2xRdSetPresentSize(uint32_t w, uint32_t h) // FEAT-RD8
{
    if (w > 0u)
        g_rdPresentW.store(w, std::memory_order_relaxed);
    if (h > 0u)
        g_rdPresentH.store(h, std::memory_order_relaxed);
}

void ps2xRdGetPresentSize(uint32_t &w, uint32_t &h) // FEAT-RD12
{
    w = g_rdPresentW.load(std::memory_order_relaxed);
    h = g_rdPresentH.load(std::memory_order_relaxed);
}

static const bool g_rdCamOn = []{ const char *e = std::getenv("PS2X_RD_CAMLOG"); return e && e[0] == '1'; }(); // PROBE-RD26
struct RdCamTl // PROBE-RD26
{
    std::vector<std::string> lines;
    std::map<uint32_t, uint32_t> hist;
    bool open = false;
    uint32_t hash = 0u, s0 = 0u, s1 = 0u, batches = 0u, tris = 0u, small2d = 0u, pendSmall = 0u;
    float bx0 = 0, by0 = 0, bx1 = 0, by1 = 0;
    void begin() { lines.clear(); hist.clear(); open = false; pendSmall = 0u; }
    void push(const char *b) { if (lines.size() < 56u) lines.emplace_back(b); }
    void flush()
    {
        if (!open) return;
        char b[256];
        std::snprintf(b, sizeof(b), "[rdcam] 3D cam=%08x serial=%08x..%08x batches=%u tris=%u bbox=%d,%d-%d,%d small2d=%u\n",
                      hash, s0, s1, batches, tris, (int)bx0, (int)by0, (int)bx1, (int)by1, small2d);
        push(b);
        open = false;
    }
    void add3d(uint32_t h, uint32_t serial, uint32_t t, float x0, float y0, float x1, float y1, bool hasBox)
    {
        ++hist[h];
        if (open && hash != h) flush();
        if (!open)
        {
            open = true; hash = h; s0 = serial; batches = 0u; tris = 0u; small2d = pendSmall; pendSmall = 0u;
            bx0 = 1e30f; by0 = 1e30f; bx1 = -1e30f; by1 = -1e30f;
        }
        s1 = serial; ++batches; tris += t;
        if (hasBox) { bx0 = std::min(bx0, x0); by0 = std::min(by0, y0); bx1 = std::max(bx1, x1); by1 = std::max(by1, y1); }
    }
    void add2d(bool big, uint32_t after, uint32_t t, float x0, float y0, float x1, float y1, uint64_t zbuf, uint64_t test, uint64_t frame, uint64_t alpha, uint64_t prim)
    {
        if (!big)
        {
            if (open) ++small2d; else ++pendSmall;
            return;
        }
        flush();
        char b[320];
        std::snprintf(b, sizeof(b), "[rdcam] 2D after=%08x tris=%u bbox=%d,%d-%d,%d zmsk=%u zte=%u ztst=%u fbmsk=%08x alpha=%llx prim=%llx\n",
                      after, t, (int)x0, (int)y0, (int)x1, (int)y1, (unsigned)((zbuf >> 32) & 1ull), (unsigned)((test >> 16) & 1ull),
                      (unsigned)((test >> 17) & 3ull), (unsigned)(frame >> 32), (unsigned long long)alpha, (unsigned long long)prim);
        push(b);
    }
    void finish()
    {
        flush();
        for (const std::string &l : lines) ps2xSafeLog("%s", l.c_str());
        std::vector<std::pair<uint32_t, uint32_t>> v(hist.begin(), hist.end());
        std::sort(v.begin(), v.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
        char b[256];
        int n = std::snprintf(b, sizeof(b), "[rdcam] hist cams=%u:", (unsigned)v.size());
        for (size_t i = 0; i < v.size() && i < 4u; ++i)
            n += std::snprintf(b + n, sizeof(b) - n, " %08x=%u", v[i].first, v[i].second);
        ps2xSafeLog("%s\n", b);
    }
};
static RdCamTl g_camTl; // PROBE-RD26
static const bool g_rd24On = []{ const char *e = std::getenv("PS2X_RD_BIGLOG"); return e && e[0] == '1'; }(); // PROBE-RD24
static std::vector<RdVert> g_rd24Verts[kRdSlotCount]; // PROBE-RD24 // FEAT-RD34
static std::vector<uint16_t> g_rd24Idx[kRdSlotCount]; // PROBE-RD24 // FEAT-RD34
static const bool g_rdBlendOn = []{ const char *e = std::getenv("PS2X_RD_BLENDLOG"); return e && e[0] == '1'; }(); // PROBE-RD29
static const bool g_rdReasonOn = []{ const char *e = std::getenv("PS2X_RD_DRAWREASON"); return e && e[0] == '1'; }(); // PROBE-RD59
static const bool g_rdFogLog = []{ const char *e = std::getenv("PS2X_RD_FOGLOG"); return e && e[0] == '1'; }(); // PROBE-E1c
static bool rdIdx32On() // FIX-RD90
{
    static const bool s_on = []() {
        if (g_rd24On || g_rdCamOn || g_rdBlendOn || g_rdReasonOn || g_rdFogLog) // PROBE-E1c
            return false;
        extern void ps2xLoadConfig();
        ps2xLoadConfig();
        const char *e = std::getenv("PS2X_RD_IDX32");
        return !(e && e[0] == '0');
    }();
    return s_on;
}
static inline void rdDrawElems(uint32_t first, uint32_t count) // FIX-RD90
{
    rdgfx::drawIndexed(rdgfx::PrimitiveTopology::Triangles, first, count, rdIdx32On()); // RDG1
}
static const float g_rdZBias = []{ const char *e = std::getenv("PS2X_RD_ZBIAS"); return (e && *e) ? static_cast<float>(std::atof(e)) : 0.0f; }(); // PROBE-RD59

std::atomic<bool> g_rd2dDumpReq{false}; // PROBE-UI7
extern std::atomic<uint32_t> g_ps2xLselTick; // FIX-UI12
static const bool g_rd2dReasonOn = []{ const char *e = std::getenv("PS2X_RD_2DREASON"); return e && e[0] == '1'; }(); // PROBE-RD62
static const bool g_rd2dReasonBig = []{ const char *e = std::getenv("PS2X_RD_2DREASON_BIG"); return e && e[0] == '1'; }(); // PROBE-RD62B
static const int g_rd2dMax = []{ const char *e = std::getenv("PS2X_RD_2DMAX"); return (e && *e) ? std::atoi(e) : 0; }(); // PROBE-RD83
static const int g_rd2dOnly = []{ const char *e = std::getenv("PS2X_RD_2DONLY"); return (e && *e) ? std::atoi(e) : -1; }(); // PROBE-RD83
static inline bool g_rd2dLateOn() // FIX-CFG2
{
    static const bool s_on = [] { extern void ps2xLoadConfig(); ps2xLoadConfig(); const char *e = std::getenv("PS2X_RD_2DLATE"); return e && e[0] == '1'; }(); // FIX-RD63 // FIX-CFG2
    return s_on;
}
static const bool g_rdDimLateOn = []{ const char *e = std::getenv("PS2X_RD_DIMLATE"); return !(e && e[0] == '0'); }(); // FIX-RD66
static const bool g_rdNoZTest = []{ const char *e = std::getenv("PS2X_RD_NOZTEST"); return e && e[0] == '1'; }(); // PROBE-RD59
// PROBE-E3a: ABE debug filter configuration and counters
struct AbeFilterConfig
{
    bool active = false;
    int inv = 0;
    std::string listStr;
    std::vector<uint64_t> values;

    bool contains(uint64_t v) const
    {
        for (uint64_t x : values)
            if (x == v)
                return true;
        return false;
    }
};

static const AbeFilterConfig &getAbeFilter() // PROBE-E3a
{
    static const AbeFilterConfig cfg = []() {
        AbeFilterConfig c;
        extern void ps2xLoadConfig();
        ps2xLoadConfig();
        const char *e = std::getenv("PS2X_RD_ABEFILTER");
        if (!e || !*e)
            return c;
        c.listStr = e;
        const char *invE = std::getenv("PS2X_RD_ABEFILTER_INV");
        c.inv = (invE && invE[0] == '1') ? 1 : 0;
        const char *p = e;
        while (*p)
        {
            while (*p == ' ' || *p == '\t' || *p == ',')
                ++p;
            if (!*p)
                break;
            char *endp = nullptr;
            uint64_t val = std::strtoull(p, &endp, 16);
            if (endp && endp != p)
            {
                c.values.push_back(val);
                p = endp;
            }
            else
            {
                ++p;
            }
        }
        if (!c.values.empty())
        {
            c.active = true;
            ps2xSafeLog("[abefilter] list=%s inv=%d\n", c.listStr.c_str(), c.inv);
        }
        return c;
    }();
    return cfg;
}
static const AbeFilterConfig &s_abeFilter = getAbeFilter(); // PROBE-E3a
static uint64_t s_abeDrawn3dSec = 0; // PROBE-E3a
static uint64_t s_abeDrawn2dSec = 0; // PROBE-E3a
static uint64_t s_abeSkippedSec = 0; // PROBE-E3a
// PROBE-E3d: TEX debug filter configuration and counters
struct TexFilterConfig
{
    bool active = false;
    int inv = 0;
    std::string listStr;
    std::vector<uint64_t> values;

    bool contains(uint64_t v) const
    {
        for (uint64_t x : values)
            if (x == v)
                return true;
        return false;
    }
};

static const TexFilterConfig &getTexFilter() // PROBE-E3d
{
    static const TexFilterConfig cfg = []() {
        TexFilterConfig c;
        extern void ps2xLoadConfig();
        ps2xLoadConfig();
        const char *e = std::getenv("PS2X_RD_TEXFILTER");
        if (!e || !*e)
            return c;
        c.listStr = e;
        const char *invE = std::getenv("PS2X_RD_TEXFILTER_INV");
        c.inv = (invE && invE[0] == '1') ? 1 : 0;
        const char *p = e;
        while (*p)
        {
            while (*p == ' ' || *p == '\t' || *p == ',')
                ++p;
            if (!*p)
                break;
            char *endp = nullptr;
            uint64_t val = std::strtoull(p, &endp, 16);
            if (endp && endp != p)
            {
                c.values.push_back(val);
                p = endp;
            }
            else
            {
                ++p;
            }
        }
        if (!c.values.empty())
        {
            c.active = true;
            ps2xSafeLog("[texfilter] n=%u inv=%d\n", static_cast<unsigned>(c.values.size()), c.inv);
        }
        return c;
    }();
    return cfg;
}
static const TexFilterConfig &s_texFilter = getTexFilter(); // PROBE-E3d
static uint64_t s_texDrawn3dSec = 0; // PROBE-E3d
static uint64_t s_texDrawn2dSec = 0; // PROBE-E3d
static uint64_t s_texSkippedSec = 0; // PROBE-E3d
// RDG1: g_rdZBiasLoc moved to rdgfx::Uniform::ZBias
struct RdBlendCensus // PROBE-RD29
{
    typedef std::tuple<int, uint64_t, uint64_t, uint32_t, uint64_t, uint64_t, int> Key; // path, prim, alpha, fbmsk, test, tex0, reason
    struct Val { uint32_t n = 0, tris = 0; float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f; int blend = 0; };
    std::map<Key, Val> m;
    static const char *reasonName(int r)
    {
        static const char *n[] = {"none", "feedback", "rtPass", "noState", "atstNever", "ztstNever", "fbmskAll", "scissor"};
        return (r >= 0 && r < 8) ? n[r] : "?";
    }
    void add(int path, uint64_t prim, uint64_t alpha, uint64_t frame, uint64_t test, uint64_t tex0, int reason, uint32_t tris,
             bool hasBox, float x0, float y0, float x1, float y1, int blend)
    {
        if (reason == 0 && static_cast<uint32_t>(frame >> 32) == 0xFFFFFFFFu)
            reason = 6;
        Val &v = m[Key(path, prim & 0x7FFull, alpha, static_cast<uint32_t>(frame >> 32), test, tex0 & 0x3FFFFFFFFull, reason)];
        ++v.n; v.tris += tris; v.blend = blend;
        if (hasBox) { v.x0 = std::min(v.x0, x0); v.y0 = std::min(v.y0, y0); v.x1 = std::max(v.x1, x1); v.y1 = std::max(v.y1, y1); }
    }
    void dump()
    {
        std::vector<std::pair<Key, Val>> v(m.begin(), m.end());
        auto isStd = [](const Key &k) { const uint64_t a = std::get<2>(k); return a == 0x44ull || a == 0x8000000044ull; };
        std::sort(v.begin(), v.end(), [&](const auto &a, const auto &b) {
            const bool sa = isStd(a.first), sb = isStd(b.first);
            if (sa != sb) return !sa;
            return a.second.n > b.second.n;
        });
        ps2xSafeLog("[rdblend] census distinct=%u\n", static_cast<unsigned>(v.size()));
        for (size_t i = 0; i < v.size() && i < 50u; ++i)
        {
            const Key &k = v[i].first; const Val &s = v[i].second;
            ps2xSafeLog("[rdblend] %s prim=%03llx alpha=%llx fbmsk=%08x test=%llx tex0=%09llx skip=%s n=%u tris=%u bbox=%d,%d-%d,%d blend=%d\n",
                        std::get<0>(k) ? "2D" : "3D", (unsigned long long)std::get<1>(k), (unsigned long long)std::get<2>(k),
                        std::get<3>(k), (unsigned long long)std::get<4>(k), (unsigned long long)std::get<5>(k),
                        reasonName(std::get<6>(k)), s.n, s.tris,
                        s.x1 >= s.x0 ? (int)s.x0 : 0, s.y1 >= s.y0 ? (int)s.y0 : 0, s.x1 >= s.x0 ? (int)s.x1 : 0, s.y1 >= s.y0 ? (int)s.y1 : 0, s.blend);
        }
        m.clear();
    }
};
static RdBlendCensus g_rdbCensus; // PROBE-RD29

std::atomic<uint32_t> g_rdRepeatFrames{0};       // FEAT-RD33c
std::atomic<uint32_t> g_rdClassicFramesTotal{0}; // FEAT-RD33c

bool isRdScissorVisible(uint64_t packed, bool have, float fbW, float fbH) // FEAT-RD34
{
    if (have && packed != 0ull && fbW > 0.0f && fbH > 0.0f)
    {
        const float x0 = static_cast<float>(packed & 0x7FFull);
        const float x1 = static_cast<float>((packed >> 16) & 0x7FFull);
        const float y0 = static_cast<float>((packed >> 32) & 0x7FFull);
        const float y1 = static_cast<float>((packed >> 48) & 0x7FFull);
        if (x0 >= fbW || y0 >= fbH || x1 < x0 || y1 < y0)
            return false;
    }
    return true;
}

struct Rd35Rec { uint64_t prim, alpha, frame, tex0; float bb[4]; }; // PROBE-RD35
struct Rd35Stats { Rd35Rec last[3]; uint32_t n2d = 0, n3d = 0; bool usedNew = false, valid = false; int chosen2d = -1; uint32_t draws2d = 0, mainSerials = 0, glErr = 0; }; // PROBE-RD35 // RDG1
extern Rd35Stats g_rd35;

bool isRd3dBatchDrawable(const RdBatch &batch, const RdGpuSlot &slot, float fbW, float fbH) // FEAT-RD34
{
    if (batch.count == 0u || slot.vao == 0u)
        return false;
    uint64_t gsPrim = 0ull, gsAlpha = 0ull, gsTest = 0ull, gsFrame = 0ull, gsZbuf = 0ull;
    uint64_t gsTex0 = 0ull, gsTex1 = 0ull, gsClamp = 0ull, gsTexa = 0ull, gsFba = 0ull;
    const bool gsOk = ps2xRdLookupState(batch.kickSerial, gsPrim, gsAlpha, gsTest, gsFrame,
                                        gsZbuf, gsTex0, gsTex1, gsClamp, gsTexa, gsFba);
    uint64_t xoMp = 0ull;
    if (!gsOk || !ps2xRdLookupXyoff(batch.kickSerial, xoMp))
        return false;
    const uint64_t frame = gsFrame;
    if (ps2xRdHasDisplayFbp() && !ps2xRdIsDisplayFbp(static_cast<uint32_t>(frame & 0x1FFull)))
        return false;
    constexpr uint64_t kPrimAbeTmeMask = (1ull << 6) | (1ull << 4);
    const uint64_t prim = (batch.prim & ~kPrimAbeTmeMask) | (gsPrim & kPrimAbeTmeMask);
    if (((prim >> 4) & 1ull) && ps2xRdIsFbFeedback(batch.kickSerial))
        return false;
    if (rdDofSkipOn() && rdIsDofSkipBatch(prim, gsTex0, frame, gsAlpha, gsTest)) // T144 // FIX-T146
        return false;
    const uint32_t ate = static_cast<uint32_t>(gsTest & 1ull);
    const uint32_t atst = ate ? static_cast<uint32_t>((gsTest >> 1) & 7ull) : 1u;
    const int afail = (ate && atst != 1u) ? static_cast<int>((gsTest >> 12) & 3ull) : 0;
    if (atst == 0u && afail == 0)
        return false;
    const uint32_t zte = static_cast<uint32_t>((gsTest >> 16) & 1ull);
    const uint32_t ztst = static_cast<uint32_t>((gsTest >> 17) & 3ull);
    if (zte && ztst == 0u)
        return false;
    uint64_t sc = 0ull;
    const bool scOk = ps2xRdLookupScissor(batch.kickSerial, sc);
    return isRdScissorVisible(sc, scOk, fbW, fbH);
}

Rd35Stats g_rd35; // PROBE-RD35

static bool isRdFbTexDisplayBatch(const Rd2DBatch &b) // FIX-RD79
{
    const uint32_t psm = static_cast<uint32_t>((b.tex0 >> 20) & 0x3Full); // PROBE-RD82C
    const bool isPsm27 = (psm == 0x1Bu); // PROBE-RD82C
    if (!rdFbTexOn() || !rdFbTexSubstOn()) // FIX-RD80 // PROBE-RD82C
    {
        if (isPsm27) ++s_psm27WhyOff; // PROBE-RD82C
        return false;
    }
    if (s_prevTexId == 0u) // FIX-RD80 // PROBE-RD82C
    {
        if (isPsm27) ++s_psm27WhyNoPrev; // PROBE-RD82C
        return false;
    }
    if (((b.prim >> 4) & 1ull) == 0ull || !ps2xRdIsFbFeedback(b.texSerial))
    {
        if (isPsm27) ++s_psm27WhyNotFb; // PROBE-RD82C
        return false;
    }
    const bool okPsm = (rdFbTexCtOn() && (psm == 0u || psm == 1u || psm == 2u || psm == 10u)) || // FIX-RD82H: CT32, CT24, CT16, CT16S
                       (rdFbTexAnyPsmOn() && (psm == 0x1Bu || psm == 0x24u || psm == 0x2Cu)); // FIX-RD82: PSMT8H, PSMT4HL, PSMT4HH
    if (!okPsm)
    {
        if (isPsm27) ++s_psm27WhyBadPsm; // PROBE-RD82C
        return false;
    }
    const uint32_t page = static_cast<uint32_t>(b.tex0 & 0x3FFFull) / 32u;
    const uint32_t dstFbp = static_cast<uint32_t>(b.frame & 0x1FFull); // FIX-RD82D
    uint32_t fbF[8], fbL[8];
    const uint32_t nfb = ps2xRdFbPageRanges(fbF, fbL);
    for (uint32_t k = 0u; k < nfb; ++k)
    {
        if (ps2xRdIsDisplayFbp(fbF[k]) && page >= fbF[k] && page <= fbL[k])
        {
            if (dstFbp == page) // FIX-RD82E
            {
                if (isPsm27) ++s_psm27WhyDispFbp; // PROBE-RD82C
                return false;
            }
            if (isPsm27) ++s_psm27Ok; // PROBE-RD82C
            return true;
        }
    }
    if (isPsm27) // PROBE-RD82C
    {
        ++s_psm27WhyNoRange;
        static uint32_t s_rangeMissLogs = 0u;
        if (s_rangeMissLogs < 5u)
        {
            ++s_rangeMissLogs;
            if (nfb == 0u)
                ps2xSafeLog("[rdfb] range-miss page=%x nfb=0 first=0..0 isDisp=0\n", page);
            for (uint32_t k = 0u; k < nfb; ++k)
                ps2xSafeLog("[rdfb] range-miss page=%x nfb=%u first=%x..%x isDisp=%d\n",
                            page, nfb, fbF[k], fbL[k], ps2xRdIsDisplayFbp(fbF[k]) ? 1 : 0);
        }
    }
    return false;
}

static unsigned int findRdSnapTex(const Rd2DBatch &b, bool touch) // FIX-RD81
{
    if (!rdSnapOn() || ((b.prim >> 4) & 1ull) == 0ull)
        return 0u;
    const uint32_t psm = static_cast<uint32_t>((b.tex0 >> 20) & 0x3Full);
    if (psm != 0u && psm != 1u && psm != 2u && psm != 10u)
        return 0u;
    const uint32_t startPage = static_cast<uint32_t>(b.tex0 & 0x3FFFull) / 32u;
    for (size_t i = 0u; i < kRdSnapSlots; ++i)
    {
        RdSnapSlot &slot = s_snapSlots[i];
        if (!slot.valid || slot.texId == 0u || slot.destFbp == 0xFFFFFFFFu)
            continue;
        if (startPage >= slot.destFbp && startPage <= slot.destFbp + 0x1Bu)
        {
            if (touch)
            {
                slot.lastUsedFrame = s_snapFrameSeq;
                ++s_snapUsedCount;
            }
            return slot.texId;
        }
    }
    return 0u;
}

static bool isRdCopyBufSkip(const Rd2DBatch &b) // FIX-RD87 // FIX-RD87B
{
    if (!rdFbTexOn() || !rdCopySkipOn() || ((b.prim >> 4) & 1ull) == 0ull)
        return false;
    const uint32_t tw = static_cast<uint32_t>((b.tex0 >> 26) & 0xFull); // FIX-RD87B
    const uint32_t th = static_cast<uint32_t>((b.tex0 >> 30) & 0xFull); // FIX-RD87B
    if (tw != 9u || th != 9u) // FIX-RD87B
        return false;
    const float rawW = static_cast<float>(g_rdPresentW.load(std::memory_order_relaxed)); // FIX-RD87B
    const float rawH = static_cast<float>(g_rdPresentH.load(std::memory_order_relaxed)); // FIX-RD87B
    const float vpW = (rawW > 0.0f) ? rawW : 512.0f; // FIX-RD87B
    const float vpH = (rawH > 0.0f) ? rawH : 448.0f; // FIX-RD87B
    float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f; // FIX-RD87B
    const size_t e2 = std::min<size_t>(static_cast<size_t>(b.first) + b.count, g_rdGpu.local2dScratch.size()); // FIX-RD87B
    for (size_t vi = b.first; vi < e2; ++vi) // FIX-RD87B
    {
        const RdVert &v = g_rdGpu.local2dScratch[vi];
        x0 = std::min(x0, v.pos[0]); x1 = std::max(x1, v.pos[0]);
        y0 = std::min(y0, v.pos[1]); y1 = std::max(y1, v.pos[1]);
    }
    if (x1 < x0 || y1 < y0) // FIX-RD87B
        return false;
    x0 = std::max(0.0f, std::min(x0, vpW)); x1 = std::max(0.0f, std::min(x1, vpW)); // FIX-RD87B
    y0 = std::max(0.0f, std::min(y0, vpH)); y1 = std::max(0.0f, std::min(y1, vpH)); // FIX-RD87B
    if ((x1 - x0) * (y1 - y0) < 0.80f * vpW * vpH) // FIX-RD87B
        return false;
    const uint32_t tbp0 = static_cast<uint32_t>(b.tex0 & 0x3FFFull); // FIX-RD87B
    const uint64_t curFrame = s_snapFrameSeq.load(std::memory_order_relaxed);
    bool registered = false;
    {
        std::lock_guard<std::mutex> lock(s_snapMutex);
        for (const RdCopyBufEntry &cb : copyBufFbps)
        {
            if ((curFrame - cb.lastSeenFrame) < 900ull && tbp0 == cb.destFbp * 32u) // FIX-RD87B
            {
                registered = true;
                break;
            }
        }
    }
    if (!registered)
        return false;
    return findRdSnapTex(b, false) == 0u;
}

// FEAT-E4a: Swirl transition alpha mask detection and drawing state
static bool g_rdSwirlMaskDraw = false; // FEAT-E4a

static bool isRdSwirlMask(const Rd2DBatch &b) // FEAT-E4a
{
    const bool tme = ((b.prim >> 4) & 1ull) != 0ull;
    const bool abe = ((b.prim >> 6) & 1ull) != 0ull;
    return !tme && abe && ((b.alpha & 0x000000FF000000FFull) == 0x64ull);
}

static bool writesNoColour(uint64_t test, uint64_t frameMaskBits) // FIX-E8b
{
    const bool ate = (test & 1ull) != 0ull;
    const uint64_t atst = (test >> 1ull) & 7ull;
    const uint64_t afail = (test >> 12ull) & 3ull;
    return (ate && atst == 0ull && (afail == 0ull || afail == 2ull)) ||
           ((frameMaskBits & 0xFFFFFFFFull) == 0xFFFFFFFFull);
}

// PROBE-V3N: draw sequence tracking
static uint64_t s_v3nLast3dSeq = 0; // PROBE-V3N
static uint64_t s_v3nLast2dSeq = 0; // PROBE-V3N
static uint32_t s_v3nLastFlags = 0; // PROBE-V3N

void ps2xRdGetDrawSeqs(uint64_t *seq3d, uint64_t *seq2d, uint32_t *flags) // PROBE-V3N
{
    if (seq3d)
        *seq3d = s_v3nLast3dSeq;
    if (seq2d)
        *seq2d = s_v3nLast2dSeq;
    if (flags)
        *flags = s_v3nLastFlags;
}

// PROBE-V3O: published sequences and chooser probe
static int32_t s_v3oLastChosen2d = -1;  // PROBE-V3O
static uint32_t s_v3oLastCoverFail = 0; // PROBE-V3O

void ps2xRdGetPublishedSeqs(uint64_t *gen3d, uint64_t *gen2d) // PROBE-V3O
{
    std::lock_guard<std::mutex> lock(g_rdMutex);
    if (gen3d)
        *gen3d = g_rd3dSeq;
    if (gen2d)
        *gen2d = g_rd2dSeq;
}

void ps2xRdGetDrawSeqs2(int32_t *chosen2d, uint32_t *coverFail) // PROBE-V3O
{
    if (chosen2d)
        *chosen2d = s_v3oLastChosen2d;
    if (coverFail)
        *coverFail = s_v3oLastCoverFail;
}

// PROBE-V3Q: cover probe for rdRingCoversRanges failures
static const bool s_coverLog = []{
    extern void ps2xLoadConfig();
    ps2xLoadConfig();
    const char *e = std::getenv("PS2X_RD_COVERLOG");
    return e && e[0] == '1';
}(); // PROBE-V3Q
static uint32_t s_coverLogLines = 0;  // PROBE-V3Q
static uint32_t s_coverFailCount = 0; // PROBE-V3Q

// FIX-V3S: env-gated constant one-flip pairing lag in 2D/3D chooser
static const bool s_pairLag = []{
    extern void ps2xLoadConfig();
    ps2xLoadConfig();
    const char *e = std::getenv("PS2X_RD_PAIRLAG");
    return e && e[0] == '1';
}(); // FIX-V3S

void ps2xRdInterpSetT(float t) // FEAT-FG3
{
    s_fg3T = t;
    s_fg10InterpTSet = true; // FEAT-FG10
}

bool ps2xRdInterpActive() // FEAT-FG4
{
    return s_rdInterpOn;
}

bool ps2xRdFg10ReplayAvailable() // FIX-FG10b
{
    const Fg10DrawCache &readCache = s_fg10Caches[s_fg10ReadIdx]; // FIX-FG10c
    return s_rdInterpOn && readCache.valid && g_rdGpu.hasCompleteComposition && !g_rdGpu.drawBatches.empty();
}

void ps2xRdFg10SetPrevOverrunSkipped(bool skipped) // FIX-FG10c
{
    s_fg10PrevOverrunSkipped = skipped;
}

bool ps2xRdFg10LastExtraReplayed() // FIX-FG10b
{
    return s_fg10bLastExtraReplayed;
}

void ps2xRdFg4TakeUploadStats(double *msOut, uint64_t *vertsOut) // FIX-FG4c
{
    if (msOut) *msOut = s_fg4ExtraUploadMsSum;
    if (vertsOut) *vertsOut = s_fg4ExtraUploadVertsSum;
    s_fg4ExtraUploadMsSum = 0.0;
    s_fg4ExtraUploadVertsSum = 0u;
}

bool ps2xRdInterpCanExtraPresent(const char **reasonOut) // FEAT-FG4
{
    if (!s_rdInterpOn || !s_fg4HasInterpData)
    {
        if (reasonOut) *reasonOut = "no_interp_data";
        return false;
    }
    if (!g_rdGpu.hasCompleteComposition || g_rdGpu.drawBatches.empty())
    {
        if (reasonOut) *reasonOut = "not_main_pass";
        return false;
    }
    if (s_fg4LastGenBatches > 0u && s_fg4LastGenTeleportSkipped * 4u > s_fg4LastGenBatches)
    {
        if (reasonOut) *reasonOut = "teleport_cut";
        return false;
    }
    return true;
}

static inline bool t1TransLogOn() // PROBE-T1
{
    static const bool s_on = []() {
        const char *e = std::getenv("PS2X_RD_TRANSLOG");
        return e && e[0] == '1';
    }();
    return s_on;
}

static void t1CountUsedFades(const std::vector<Rd2DBatch> &batches, const std::vector<RdVert> &verts, uint32_t &outCount, uint32_t &outAlphaMax) // PROBE-T1
{
    outCount = 0u;
    outAlphaMax = 0u;
    for (const Rd2DBatch &b : batches)
    {
        if (b.count == 0u || (b.prim & 7ull) != 6ull || ((b.prim >> 4) & 1ull) != 0ull || ((b.prim >> 6) & 1ull) == 0ull)
            continue;
        const size_t endV = std::min<size_t>(verts.size(), static_cast<size_t>(b.first) + b.count);
        if (b.first >= endV)
            continue;
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        uint32_t maxA = 0u;
        for (size_t vi = b.first; vi < endV; ++vi)
        {
            const float px = verts[vi].pos[0];
            const float py = verts[vi].pos[1];
            if (px < x0) x0 = px;
            if (py < y0) y0 = py;
            if (px > x1) x1 = px;
            if (py > y1) y1 = py;
            if (verts[vi].rgba[3] > maxA) maxA = verts[vi].rgba[3];
        }
        if ((x1 - x0) >= 512.0f * 0.95f && (y1 - y0) >= 448.0f * 0.95f)
        {
            ++outCount;
            if (maxA > outAlphaMax) outAlphaMax = maxA;
        }
    }
}

// FEAT-LS4: the strongest full-screen fade in the 2D list of the picture now shown (window thread).
// alpha: 0..128, how much of the screen the fade decides; rgb: the colour it turns the screen into.
extern std::atomic<bool> g_rdFrameIsClassic; // FEAT-LS4
bool ps2xRdShownFade(int &alpha, int rgb[3])
{
    alpha = 0;
    rgb[0] = rgb[1] = rgb[2] = 0;
    // A classic frame does not come from this list, which then still holds an older picture.
    if (!ps2xRdTakeoverOn() || g_rdFrameIsClassic.load(std::memory_order_acquire))
        return false;
    const std::vector<RdVert> &verts = g_rdGpu.local2dScratch;
    for (const Rd2DBatch &b : g_rdGpu.local2dBatches)
    {
        // untextured, blended sprite covering the screen (same test as t1CountUsedFades)
        if (b.count == 0u || (b.prim & 7ull) != 6ull || ((b.prim >> 4) & 1ull) != 0ull || ((b.prim >> 6) & 1ull) == 0ull)
            continue;
        const size_t endV = std::min<size_t>(verts.size(), static_cast<size_t>(b.first) + b.count);
        if (b.first >= endV)
            continue;
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        size_t strongest = b.first;
        for (size_t vi = b.first; vi < endV; ++vi)
        {
            x0 = std::min(x0, static_cast<float>(verts[vi].pos[0]));
            y0 = std::min(y0, static_cast<float>(verts[vi].pos[1]));
            x1 = std::max(x1, static_cast<float>(verts[vi].pos[0]));
            y1 = std::max(y1, static_cast<float>(verts[vi].pos[1]));
            if (verts[vi].rgba[3] >= verts[strongest].rgba[3])
                strongest = vi;
        }
        if ((x1 - x0) < 512.0f * 0.95f || (y1 - y0) < 448.0f * 0.95f)
            continue;
        // GS blend: ((A - B) * C >> 7) + D, A/B/D = source, destination or 0, C = source alpha, dest alpha or FIX.
        const unsigned selA = static_cast<unsigned>(b.alpha & 3ull), selB = static_cast<unsigned>((b.alpha >> 2) & 3ull);
        const unsigned selC = static_cast<unsigned>((b.alpha >> 4) & 3ull), selD = static_cast<unsigned>((b.alpha >> 6) & 3ull);
        if (selC == 1u)
            continue;
        const float k = static_cast<float>(selC == 0u ? static_cast<unsigned>(verts[strongest].rgba[3])
                                                      : static_cast<unsigned>((b.alpha >> 32) & 0xFFull)) / 128.0f;
        float spread = 0.0f;
        int out[3] = {0, 0, 0};
        for (int c = 0; c < 3; ++c)
        {
            const float cs = static_cast<float>(verts[strongest].rgba[c]);
            const auto over = [&](float cd) {
                const auto pick = [&](unsigned sel) { return sel == 0u ? cs : sel == 1u ? cd : 0.0f; };
                return std::clamp((pick(selA) - pick(selB)) * k + pick(selD), 0.0f, 255.0f);
            };
            const float onBlack = over(0.0f), onWhite = over(255.0f);
            spread += std::fabs(onWhite - onBlack);
            out[c] = static_cast<int>((onBlack + onWhite) * 0.5f + 0.5f);
        }
        const float cover = std::clamp(1.0f - spread / (3.0f * 255.0f), 0.0f, 1.0f);
        const int a = static_cast<int>(cover * 128.0f + 0.5f);
        if (a > 0 && a >= alpha)
        {
            alpha = a;
            rgb[0] = out[0];
            rgb[1] = out[1];
            rgb[2] = out[2];
        }
    }
    return alpha > 0;
}

static void t1LogCompAndHold(uint32_t present, bool new3d, bool new2d, int chosen2d, uint32_t coverFail, bool reuse, uint64_t g2dSeq, uint64_t used2dSeq, uint32_t used2dN, uint32_t usedFades, uint32_t usedFadeAlpha, uint32_t age2d) // PROBE-T1
{
    static auto s_lastCompSec = std::chrono::steady_clock::now();
    static auto s_lastHoldSec = std::chrono::steady_clock::now();
    static uint32_t s_holdPresents = 0u;
    static int s_holdLastChosen2d = -1;
    if (!new3d && !new2d)
    {
        ++s_holdPresents;
        s_holdLastChosen2d = chosen2d;
    }
    const auto now = std::chrono::steady_clock::now();
    const bool secComp = std::chrono::duration_cast<std::chrono::milliseconds>(now - s_lastCompSec).count() >= 1000;
    if (usedFades > 0u || usedFadeAlpha > 0u || secComp)
    {
        if (secComp) s_lastCompSec = now;
        ps2xSafeLog("[t1-comp] present=%u new3d=%d new2d=%d chosen2d=%d coverFail=%u reuse=%d g2dSeq=%llu used2dSeq=%llu used2dN=%u usedFades=%u usedFadeAlpha=%u age2d=%u\n",
                    present, new3d ? 1 : 0, new2d ? 1 : 0, chosen2d, coverFail, reuse ? 1 : 0,
                    static_cast<unsigned long long>(g2dSeq),
                    static_cast<unsigned long long>(used2dSeq),
                    used2dN, usedFades, usedFadeAlpha, age2d);
    }
    if (std::chrono::duration_cast<std::chrono::milliseconds>(now - s_lastHoldSec).count() >= 1000)
    {
        s_lastHoldSec = now;
        ps2xSafeLog("[t1-hold] presentsNoNew=%u drawn2dIdx=%d\n", s_holdPresents, s_holdLastChosen2d);
        s_holdPresents = 0u;
    }
}

bool ps2xRdOrderGet() // FIX-T88
{
    return g_rdOrderMode.load(std::memory_order_acquire);
}

void ps2xRdOrderToggle() // FIX-T88
{
    const bool next = !g_rdOrderMode.load(std::memory_order_acquire);
    g_rdOrderMode.store(next, std::memory_order_release);
    g_rdOrderResetPending.store(true, std::memory_order_release);
    ps2xSafeLog("[rdorder] %s\n", next ? "on" : "off");
}

// DIAG-PSUN1 begin: pause-background diagnostic (PS2X_PAUSE_DIAG=1)
namespace // DIAG-PSUN1
{
bool rdPsunOn() // DIAG-PSUN1
{
    static const bool s_on = []() {
        const char *e = std::getenv("PS2X_PAUSE_DIAG");
        const bool on = e && e[0] == '1';
        if (on)
            ps2xSafeLog("[psun] on\n");
        return on;
    }();
    return s_on;
}
struct PsunRec // DIAG-PSUN1
{
    uint64_t frame = 0;
    size_t n2dBatches = 0;
    uint32_t d3dEnd = 0;
    bool hasTint = false, hasBlur = false, pause = false, sunStep2 = false, sunApplied = false;
    int calls = 0;
    int tagOk = -1; // -1 not called from the tag site, 0 copy failed, 1 ok
    long long tagI2d = -1;
    uint32_t tagD3d = 0;
    int endOk = -1;
    uint32_t endD3d = 0;
    bool filled = false;
    int wantW = 0, wantH = 0, sceneW = 0, sceneH = 0, vx = 0, vy = 0, vw = 0, vh = 0;
    int nTargets = 0;       // DIAG-PSUN1
    uint16_t targets[32]{}; // DIAG-PSUN1
    int tintSrc = 0; // 0 tint not drawn through the fb-texture path, 1 scene copy, 2 s_prevTexId fallback
    unsigned int tintTex = 0, sceneTex = 0, prevTex = 0;
    bool has1 = false, has2 = false;
    uint8_t k1[36]{}, k2[36]{};
};
constexpr int kPsunRing = 40, kPsunPause = 10, kPsunDelay = 6, kPsunMaxEntries = 20;
struct PsunState // DIAG-PSUN1
{
    PsunRec ring[kPsunRing];
    PsunRec snap[kPsunRing];
    PsunRec pauseRecs[kPsunPause];
    int ringCount = 0, ringHead = 0, snapCount = 0, pauseCount = 0, pausePrinted = 0, entries = 0, pauseFrames = 0;
    bool active = false, snapPrinted = false, endPending = false, prevPause = false;
    uint64_t frameCounter = 0, entryFrame = 0;
    bool prevTint = false;              // DIAG-PSUN1
    int tintPhases = 0, tintFrames = 0; // DIAG-PSUN1
    std::chrono::steady_clock::time_point lastK2{};
};
PsunState g_psun; // DIAG-PSUN1

void rdPsunSamples(char *buf, size_t cap, bool has, const uint8_t *s) // DIAG-PSUN1
{
    if (!has)
    {
        std::snprintf(buf, cap, "none");
        return;
    }
    int lum[9];
    int alpha = 0;
    for (int i = 0; i < 9; ++i)
    {
        const uint8_t *p = s + i * 4;
        lum[i] = (p[0] * 299 + p[1] * 587 + p[2] * 114) / 1000;
        alpha += p[3];
    }
    std::snprintf(buf, cap, "%d,%d,%d,%d,%d,%d,%d,%d,%d a=%d",
                  lum[0], lum[1], lum[2], lum[3], lum[4], lum[5], lum[6], lum[7], lum[8], alpha / 9);
}

void rdPsunPrintRec(const PsunRec &r, int pauseIdx) // DIAG-PSUN1: pauseIdx < 0 = ring line (kind 1), else pause line (kind 2)
{
    char s[96];
    rdPsunSamples(s, sizeof(s), pauseIdx < 0 ? r.has1 : r.has2, pauseIdx < 0 ? r.k1 : r.k2);
    char tg[32 * 4 + 2] = "-"; // hex list of copyTargets (fbp <= 0x1FF)
    for (int i = 0, off = 0; i < r.nTargets && off < static_cast<int>(sizeof(tg)) - 1; ++i)
        off += std::snprintf(tg + off, sizeof(tg) - static_cast<size_t>(off), i ? ",%x" : "%x", static_cast<unsigned int>(r.targets[i]));
    ps2xSafeLog("[psun] %s%d f=%llu n2d=%zu d3d=%u tint=%d blur=%d pause=%d sun=%d/%d take=%d tag=%d(i2d=%lld d3d=%u) end=%d(d3d=%u) "
                "targets=%s filled=%d want=%dx%d scene=%dx%d vp=%d,%d,%dx%d tintsrc=%d tintTex=%u sceneTex=%u prevTex=%u %s=%s\n",
                pauseIdx < 0 ? "r" : "p", pauseIdx < 0 ? 0 : pauseIdx,
                static_cast<unsigned long long>(r.frame), r.n2dBatches, r.d3dEnd, r.hasTint ? 1 : 0, r.hasBlur ? 1 : 0, r.pause ? 1 : 0,
                r.sunStep2 ? 1 : 0, r.sunApplied ? 1 : 0, r.calls, r.tagOk, r.tagI2d, r.tagD3d, r.endOk, r.endD3d,
                tg, r.filled ? 1 : 0, r.wantW, r.wantH, r.sceneW, r.sceneH, r.vx, r.vy, r.vw, r.vh,
                r.tintSrc, r.tintTex, r.sceneTex, r.prevTex, pauseIdx < 0 ? "k1" : "k2", s);
}

void rdPsunFlush(uint64_t now, bool force) // DIAG-PSUN1
{
    PsunState &p = g_psun;
    if (!p.active)
        return;
    if (!p.snapPrinted && (force || now >= p.entryFrame + kPsunDelay))
    {
        ps2xSafeLog("[psun] pause entry %d at f=%llu, %d frames follow\n", p.entries,
                    static_cast<unsigned long long>(p.entryFrame), p.snapCount);
        for (int i = 0; i < p.snapCount; ++i)
            rdPsunPrintRec(p.snap[i], -1);
        p.snapPrinted = true;
    }
    if (!p.snapPrinted)
        return;
    while (p.pausePrinted < p.pauseCount && (force || now >= p.pauseRecs[p.pausePrinted].frame + kPsunDelay))
    {
        rdPsunPrintRec(p.pauseRecs[p.pausePrinted], p.pausePrinted);
        ++p.pausePrinted;
    }
    if (p.endPending && p.pausePrinted == p.pauseCount)
    {
        ps2xSafeLog("[psun] end\n");
        p.active = false;
        p.endPending = false;
    }
}

void rdPsunApplySample(PsunRec &r, uint64_t frame, uint32_t kind, const uint8_t *rgba) // DIAG-PSUN1
{
    if (r.frame != frame)
        return;
    if (kind == 1u)
    {
        std::memcpy(r.k1, rgba, 36);
        r.has1 = true;
    }
    else
    {
        std::memcpy(r.k2, rgba, 36);
        r.has2 = true;
    }
}
} // namespace // DIAG-PSUN1

extern void ps2xRdProbeTexSamples(uint32_t texId, uint32_t kind, uint64_t frame); // DIAG-PSUN1
extern bool ps2xRdProbeTexPop(uint64_t *frame, uint32_t *kind, uint8_t *rgba36); // DIAG-PSUN1

static void rdPsunEndFrame(const PsunRec &rec) // DIAG-PSUN1
{
    PsunState &p = g_psun;
    uint64_t sFrame = 0;
    uint32_t sKind = 0;
    uint8_t sRgba[36];
    while (ps2xRdProbeTexPop(&sFrame, &sKind, sRgba))
    {
        for (int i = 0; i < kPsunRing; ++i)
        {
            rdPsunApplySample(p.ring[i], sFrame, sKind, sRgba);
            rdPsunApplySample(p.snap[i], sFrame, sKind, sRgba);
        }
        for (int i = 0; i < kPsunPause; ++i)
            rdPsunApplySample(p.pauseRecs[i], sFrame, sKind, sRgba);
    }

    p.ring[p.ringHead] = rec;
    p.ringHead = (p.ringHead + 1) % kPsunRing;
    if (p.ringCount < kPsunRing)
        ++p.ringCount;

    if (rec.pause && !p.prevPause)
    {
        if (p.active)
            rdPsunFlush(rec.frame, true); // quick re-entry: print what is pending first
        if (p.entries < kPsunMaxEntries)
        {
            ++p.entries;
            p.snapCount = p.ringCount;
            for (int i = 0; i < p.snapCount; ++i) // oldest first
                p.snap[i] = p.ring[(p.ringHead + kPsunRing - p.snapCount + i) % kPsunRing];
            p.entryFrame = rec.frame;
            p.pauseCount = 0;
            p.pausePrinted = 0;
            p.snapPrinted = false;
            p.endPending = false;
            p.active = true;
        }
    }
    if (p.active && rec.pause && !p.endPending && p.pauseCount < kPsunPause)
        p.pauseRecs[p.pauseCount++] = rec;
    if (p.active && !rec.pause && p.prevPause)
        p.endPending = true;
    p.prevPause = rec.pause;
    rdPsunFlush(rec.frame, false);
}
// DIAG-PSUN1 end

bool ps2xRdDraw(float x, float y, float w, float h) // FEAT-RD1
{
    const bool psunOn = rdPsunOn(); // DIAG-PSUN1
    PsunRec psunRec; // DIAG-PSUN1
    if (psunOn) // DIAG-PSUN1
        psunRec.frame = ++g_psun.frameCounter;
    bool texTicked = false; // FIX-MEM1
    struct RdTexTickGuard // FIX-MEM1
    { // FIX-MEM1
        bool &ticked; // FIX-MEM1
        ~RdTexTickGuard() // FIX-MEM1
        { // FIX-MEM1
            if (!ticked) // FIX-MEM1
            { // FIX-MEM1
                ticked = true; // FIX-MEM1
                ps2xRdTexTickFrame(); // FIX-MEM1
            } // FIX-MEM1
        } // FIX-MEM1
    } texTickGuard{texTicked}; // FIX-MEM1
    const bool orderOn = ps2xRdOrderGet(); // FIX-T88
    enum { kPicWhyNew = 0, kPicWhyPrev = 1, kPicWhyPartial = 2, kPicWhyKeep = 3, kPicWhyEmpty = 4 }; // FIX-T88
    static uint64_t s_drawn2dSeq = 0; // FIX-T88
    static uint64_t s_drawn3dSeq = 0; // FIX-T88
    static uint64_t s_prevReportedPicSeq = 0; // FIX-T88
    static bool s_hasReportedPicSeq = false; // FIX-T88
    static uint32_t s_orderRepeatPresents = 0u; // FIX-T90
    int picWhy = g_rdGpu.hasCompleteComposition ? kPicWhyKeep : kPicWhyEmpty; // FIX-T88
    uint64_t pic3dSeq = s_drawn3dSeq; // FIX-T88
    uint64_t pic2dSeq = s_drawn2dSeq; // FIX-T88
    auto recordPicOrder = [&](uint64_t seq, uint64_t seq3d, uint64_t seq2d, int why) { // FIX-T88
        int64_t picStep = 0;
        int stepBucket = 1; // 0=back, 1=0(rep), 2=1, 3=2+(skip)
        if (seq > 0)
        {
            if (!s_hasReportedPicSeq)
            {
                s_hasReportedPicSeq = true;
                s_prevReportedPicSeq = seq;
                picStep = 1;
                stepBucket = 2;
            }
            else
            {
                picStep = static_cast<int64_t>(seq) - static_cast<int64_t>(s_prevReportedPicSeq);
                s_prevReportedPicSeq = seq;
                if (picStep < 0) stepBucket = 0;
                else if (picStep == 0) stepBucket = 1;
                else if (picStep == 1) stepBucket = 2;
                else stepBucket = 3;
            }
        }
        else if (s_hasReportedPicSeq)
        {
            picStep = -static_cast<int64_t>(s_prevReportedPicSeq);
            stepBucket = 0;
        }
        ps2xCadenceRecordPic(seq, seq3d, seq2d, picStep, stepBucket, why);
    };
    const bool fg10ExtraReq = s_rdInterpOn && s_fg10InterpTSet; // FEAT-FG10
    s_fg10InterpTSet = false; // FEAT-FG10
    const bool drawProfOn = fg5DrawProfEnabled(); // PROBE-FG5
    const int64_t fg5TotalT0 = drawProfOn ? fg5QpcNow() : 0; // PROBE-FG5
    rdSetFog(0.0f, 0.0f, 0.0f, 0.0f); // FIX-E1c
    const bool pace2On = pace2Enabled(); // PROBE-PACE2
    if (pace2On) // PROBE-PACE2
        g_pace2Rd = Pace2RdState{};
    Pace2Scope pace2TotalScope(g_pace2Rd.total, pace2On); // PROBE-PACE2
    g_rd35.valid = false; // PROBE-RD35
    g_rd35.n2d = 0u;
    g_rd35.n3d = 0u;
    g_rd35.usedNew = false;
    g_rd35.chosen2d = -1;
    bool hasNew2d = false; // FEAT-RD8
    bool needRealign = false; // FEAT-RD13
    int chosen2dIdx = -1;     // FEAT-RD33
    uint32_t coverFail = 0;   // PROBE-V3O
    bool pendingUpload[kRdSlotCount] = {}; // FEAT-RD14 // FEAT-RD34
    bool extraVertUpload[kRdSlotCount] = {}; // FIX-FG4c
    uint32_t evictedMaxSnap = 0u; // FEAT-RD34
    bool v3nNew3d = false; // PROBE-V3N
    bool v3nNew2d = false; // PROBE-V3N
    bool selfHeal = false; // FIX-T90
    static uint32_t s_t1Present = 0u; // PROBE-T1
    const uint32_t t1Present = ++s_t1Present; // PROBE-T1
    static uint64_t s_t1LastG2dSeq = 0ull; // PROBE-T1
    static uint32_t s_t1G2dPubPresent = 0u; // PROBE-T1
    static uint32_t s_t1Used2dPubPresent = 0u; // PROBE-T1
    static int s_t1LastChosen2d = -1; // PROBE-T1
    {
        Pace2Scope pace2B1Scope(g_pace2Rd.b1, pace2On); // PROBE-PACE2
        std::lock_guard<std::mutex> lock(g_rdMutex);
        if (g_rdOrderResetPending.exchange(false, std::memory_order_acq_rel)) // FIX-T88
        {
            g_rdOrderQueue.clear();
            g_rdOrderPendingQueue.clear(); // FIX-T91
            s_orderRepeatPresents = 0u; // FIX-T90
        }
        if (g_rd2dSeq != s_t1LastG2dSeq) // PROBE-T1
        {
            s_t1LastG2dSeq = g_rd2dSeq;
            s_t1G2dPubPresent = t1Present;
        }
        if (!g_rdEverPublished && !g_rdGpu.everUploaded)
        {
            ++g_rdGpu.drawsEmpty;
            ++g_rdGpu.drawsEmptySempty;
            s_v3nLast3dSeq = g_rdGpu.last3dSeq; // PROBE-V3N
            s_v3nLast2dSeq = g_rdGpu.last2dSeq; // PROBE-V3N
            s_v3nLastFlags = (1u << 2);         // PROBE-V3N
            s_v3oLastChosen2d = -1;             // PROBE-V3O
            s_v3oLastCoverFail = 0;             // PROBE-V3O
            if (t1TransLogOn()) // PROBE-T1
                t1LogCompAndHold(t1Present, false, false, -1, 0u, false, g_rd2dSeq, g_rdGpu.last2dSeq, 0u, 0u, 0u, 0u);
            recordPicOrder(0, 0, 0, kPicWhyEmpty); // FIX-T88
            return ps2xRdTakeoverOn(); // FEAT-RD12: clear to black instead of drawing stale GS texture
        }
        evictedMaxSnap = g_rd3dEvictedMaxSerial;
        if ((!fg10ExtraReq || !g_rdGpu.hasCompleteComposition) && (orderOn || g_rd3dSeq != g_rdGpu.last3dSeq || g_rd2dSeq != g_rdGpu.last2dSeq)) // FEAT-RD13 // FEAT-RD33 // FIX-FG10b // FIX-T90
        {
            uint32_t ringMin = 0u;
            uint32_t ringMax = 0u;
            for (size_t idx = 0; idx < kRdSlotCount; ++idx) // FEAT-RD34
            {
                const Rd3DFrame &rf = g_rd3dRing[idx];
                const RdGpuSlot &gs = g_rdGpu.slots[idx];
                if (rf.seq == 0u && gs.seq == 0u)
                    continue;
                const uint32_t sMin = (rf.seq != 0u) ? rf.sMin : gs.sMin;
                const uint32_t sMax = (rf.seq != 0u) ? rf.sMax : gs.sMax;
                if (sMin == 0u)
                    continue;
                if (ringMin == 0u || sMin < ringMin)
                    ringMin = sMin;
                if (sMax > ringMax)
                    ringMax = sMax;
            }
            auto pickOldMode = [&]() { // FIX-T90
                const int firstTry = s_pairLag ? 1 : 0;   // FIX-V3S
                const int secondTry = s_pairLag ? 0 : 1;  // FIX-V3S
                if (g_rd2dFrames[firstTry].valid && rdRingCoversRanges(ringMin, ringMax, g_rd2dFrames[firstTry].mainRanges)) // FIX-V3S
                    chosen2dIdx = firstTry; // FIX-V3S
                else if (g_rd2dFrames[secondTry].valid && rdRingCoversRanges(ringMin, ringMax, g_rd2dFrames[secondTry].mainRanges)) // FIX-V3S
                    chosen2dIdx = secondTry; // FIX-V3S
                else if (g_rd2dFrames[0].valid || g_rd2dFrames[1].valid) // PROBE-V3O
                {
                    coverFail = 1; // PROBE-V3O
                    if (s_coverLog && s_coverLogLines < 400u) // PROBE-V3Q
                    {
                        const uint32_t counter = s_coverFailCount++; // PROBE-V3Q
                        if (counter < 40u || (counter % 5u) == 0u) // PROBE-V3Q
                        {
                            ++s_coverLogLines; // PROBE-V3Q
                            std::string slotsStr = "["; // PROBE-V3Q
                            bool firstSlot = true; // PROBE-V3Q
                            for (size_t idx = 0; idx < kRdSlotCount; ++idx) // PROBE-V3Q
                            {
                                const Rd3DFrame &rf = g_rd3dRing[idx]; // PROBE-V3Q
                                const RdGpuSlot &gs = g_rdGpu.slots[idx]; // PROBE-V3Q
                                const uint64_t seq = (rf.seq != 0u) ? rf.seq : gs.seq; // PROBE-V3Q
                                if (seq == 0u) // PROBE-V3Q
                                    continue; // PROBE-V3Q
                                const uint32_t sMin = (rf.seq != 0u) ? rf.sMin : gs.sMin; // PROBE-V3Q
                                const uint32_t sMax = (rf.seq != 0u) ? rf.sMax : gs.sMax; // PROBE-V3Q
                                if (!firstSlot) // PROBE-V3Q
                                    slotsStr += ","; // PROBE-V3Q
                                char sbuf[64]; // PROBE-V3Q
                                std::snprintf(sbuf, sizeof(sbuf), "%llu:%u-%u", // PROBE-V3Q
                                              static_cast<unsigned long long>(seq), sMin, sMax); // PROBE-V3Q
                                slotsStr += sbuf; // PROBE-V3Q
                                firstSlot = false; // PROBE-V3Q
                            }
                            slotsStr += "]"; // PROBE-V3Q
                            const uint32_t f0First = g_rd2dFrames[0].mainRanges.empty() ? 0u : g_rd2dFrames[0].mainRanges.front().first; // PROBE-V3Q
                            const uint32_t f0Last = g_rd2dFrames[0].mainRanges.empty() ? 0u : g_rd2dFrames[0].mainRanges.back().last; // PROBE-V3Q
                            const uint32_t f1First = g_rd2dFrames[1].mainRanges.empty() ? 0u : g_rd2dFrames[1].mainRanges.front().first; // PROBE-V3Q
                            const uint32_t f1Last = g_rd2dFrames[1].mainRanges.empty() ? 0u : g_rd2dFrames[1].mainRanges.back().last; // PROBE-V3Q
                            uint32_t missing0 = 0u; // PROBE-V3Q
                            for (const RdSerialRange &r : g_rd2dFrames[0].mainRanges) // PROBE-V3Q
                            {
                                if (r.last >= r.first) // PROBE-V3Q
                                {
                                    const uint32_t total = r.last - r.first + 1u; // PROBE-V3Q
                                    if (ringMin != 0u && ringMin <= ringMax) // PROBE-V3Q
                                    {
                                        const uint32_t ovFirst = std::max(r.first, ringMin); // PROBE-V3Q
                                        const uint32_t ovLast = std::min(r.last, ringMax); // PROBE-V3Q
                                        const uint32_t inside = (ovFirst <= ovLast) ? (ovLast - ovFirst + 1u) : 0u; // PROBE-V3Q
                                        missing0 += (total - inside); // PROBE-V3Q
                                    }
                                    else // PROBE-V3Q
                                    {
                                        missing0 += total; // PROBE-V3Q
                                    }
                                }
                            }
                            ps2xSafeLog("[cover] g3=%llu g2=%llu ringMin=%u ringMax=%u slots=%s f0.valid=%d f0.ranges=%zu f0.first=%u f0.last=%u f0.n=%u f1.valid=%d f1.ranges=%zu f1.first=%u f1.last=%u f1.n=%u missing0=%u\n", // PROBE-V3Q
                                        static_cast<unsigned long long>(g_rd3dSeq), // PROBE-V3Q
                                        static_cast<unsigned long long>(g_rd2dSeq), // PROBE-V3Q
                                        ringMin, ringMax, slotsStr.c_str(), // PROBE-V3Q
                                        g_rd2dFrames[0].valid ? 1 : 0, // PROBE-V3Q
                                        g_rd2dFrames[0].mainRanges.size(), // PROBE-V3Q
                                        f0First, f0Last, g_rd2dFrames[0].mainSerialCount, // PROBE-V3Q
                                        g_rd2dFrames[1].valid ? 1 : 0, // PROBE-V3Q
                                        g_rd2dFrames[1].mainRanges.size(), // PROBE-V3Q
                                        f1First, f1Last, g_rd2dFrames[1].mainSerialCount, // PROBE-V3Q
                                        missing0); // PROBE-V3Q
                        }
                    }
                }
            };
            if (orderOn) // FIX-T88 // FIX-T90: strict in-order queue consumption
            {
                while (!g_rdOrderQueue.empty() && g_rdOrderQueue.front().seq <= s_drawn2dSeq)
                    g_rdOrderQueue.pop_front();
                if (g_rdOrderQueue.size() > 2u && !(rdTvFxOn() && g_rdOrderQueue.front().hasTv)) // FIX-TV
                    g_rdOrderQueue.pop_front(); // drop oldest once to catch up
                while (!g_rdOrderQueue.empty() &&
                       !rdRingCoversRanges(ringMin, ringMax, g_rdOrderQueue.front().mainRanges)) // FIX-T90
                {
                    coverFail = 1;
                    g_rdOrderQueue.pop_front();
                }
                if (!g_rdOrderQueue.empty())
                {
                    coverFail = 0;
                    const Rd2DFrame &frontN = g_rdOrderQueue.front();
                    char tvSkipRule = 0; // FIX-TV
                    if (rdTvFxOn() && g_rdGpu.hasCompleteComposition && !frontN.hasTv) // FIX-TV
                    {
                        if (g_rdOrderQueue.size() >= 2u && g_rdOrderQueue[1].hasTv &&
                            g_rdOrderQueue[1].guestFlip == frontN.guestFlip)
                        {
                            tvSkipRule = 'a';
                        }
                        else if (s_tvRunActive && s_tvSnapMissCount < 6u && !frontN.mainRanges.empty())
                        {
                            bool nHas3d = false;
                            const uint32_t sFirst = frontN.mainRanges.front().first;
                            const uint32_t sLast = frontN.mainRanges.back().last;
                            for (size_t idx = 0; idx < kRdSlotCount && !nHas3d; ++idx)
                            {
                                const Rd3DFrame &rf = g_rd3dRing[idx];
                                const RdGpuSlot &gs = g_rdGpu.slots[idx];
                                const std::vector<RdBatch> *batches = nullptr;
                                uint32_t sMin = 0u, sMax = 0u;
                                if (rf.seq != 0u)
                                {
                                    batches = &rf.batches;
                                    sMin = rf.sMin;
                                    sMax = rf.sMax;
                                }
                                else if (gs.seq != 0u)
                                {
                                    batches = &gs.batches;
                                    sMin = gs.sMin;
                                    sMax = gs.sMax;
                                }
                                if (!batches || batches->empty() || sMin == 0u || sMax < sFirst || sMin > sLast)
                                    continue;
                                for (const RdBatch &b3 : *batches)
                                {
                                    if (rdSerialInRanges(b3.kickSerial & 0x3FFFFFFFu, frontN.mainRanges))
                                    {
                                        nHas3d = true;
                                        break;
                                    }
                                }
                            }
                            if (nHas3d) // FIX-TV
                                tvSkipRule = 'b';
                        }
                    }
                    bool tvWait = false; // FIX-TV
                    if (tvSkipRule == 0 && rdTvFxOn() && g_rdGpu.hasCompleteComposition && !frontN.hasTv &&
                        s_tvRunActive && g_rdOrderQueue.size() == 1u && s_tvWaitCount < 2u)
                    {
                        tvWait = true;
                        ++s_tvWaitCount;
                    }
                    if (tvSkipRule == 'a') // FIX-TV
                    {
                        s_tvWaitCount = 0u;
                        g_rdOrderQueue.pop_front(); // pop N
                        g_rdGpu.frames2d[0] = std::move(g_rdOrderQueue.front()); // adopt M
                        g_rdOrderQueue.pop_front();
                        chosen2dIdx = 0;
                        v3nNew2d = true;
                        s_orderRepeatPresents = 0u;
                    }
                    else if (tvSkipRule != 0)
                    {
                        s_tvWaitCount = 0u;
                        g_rdOrderQueue.pop_front();
                    }
                    else if (!tvWait)
                    {
                        s_tvWaitCount = 0u;
                        g_rdGpu.frames2d[0] = std::move(g_rdOrderQueue.front());
                        g_rdOrderQueue.pop_front();
                        chosen2dIdx = 0;
                        v3nNew2d = true;
                        s_orderRepeatPresents = 0u;
                    }
                }
                else if (g_rd2dSeq != g_rdGpu.last2dSeq) // FIX-T90: self-heal after >8 repeat presents while new publishes arrive
                {
                    ++s_orderRepeatPresents;
                    if (s_orderRepeatPresents > 8u)
                    {
                        pickOldMode();
                        if (chosen2dIdx >= 0)
                        {
                            selfHeal = true;
                            s_orderRepeatPresents = 0u;
                        }
                    }
                }
                else
                {
                    s_orderRepeatPresents = 0u;
                }
            }
            else
            {
                s_orderRepeatPresents = 0u; // FIX-T90
                pickOldMode();
            }

            if (chosen2dIdx >= 0)
            {
                if (g_rd3dSeq != g_rdGpu.last3dSeq) // FEAT-RD13 // FEAT-RD14
                {
                    size_t orderCount = 0u;
                    uint64_t orderSeq[kRdSlotCount] = {};
                    for (size_t idx = 0; idx < kRdSlotCount; ++idx) // FEAT-RD34
                    {
                        const uint64_t s = (g_rd3dRing[idx].seq != 0u) ? g_rd3dRing[idx].seq : g_rdGpu.slots[idx].seq;
                        if (s == 0u)
                            continue;
                        size_t pos = orderCount;
                        while (pos > 0u && orderSeq[pos - 1u] > s)
                        {
                            g_rdGpu.activeOrder[pos] = g_rdGpu.activeOrder[pos - 1u];
                            orderSeq[pos] = orderSeq[pos - 1u];
                            --pos;
                        }
                        g_rdGpu.activeOrder[pos] = idx;
                        orderSeq[pos] = s;
                        ++orderCount;
                    }
                    g_rdGpu.ring3dCount = orderCount;
                    struct Fg3CurRef // FEAT-FG3
                    {
                        size_t slotIdx;
                        size_t batchIdx;
                        uint64_t k1;
                        uint64_t k2;
                    };
                    static std::vector<Fg3CurRef> fg3CurRefs; // FEAT-FG3 // FIX-FG3b: reuse static buffers
                    static std::vector<Fg3BatchPos> fg3NextGen; // FEAT-FG3 // FIX-FG3b
                    static std::vector<float> fg3NextGenXyz; // FIX-FG3b
                    fg3CurRefs.clear();
                    fg3NextGen.clear();
                    fg3NextGenXyz.clear();
                    for (size_t i = 0; i < orderCount; ++i)
                    {
                        const size_t idx = g_rdGpu.activeOrder[i];
                        Rd3DFrame &rf = g_rd3dRing[idx];
                        RdGpuSlot &gs = g_rdGpu.slots[idx];
                        if (!g_rdPinnedSlots[idx] && rf.seq != 0u && rf.seq != gs.seq) // FEAT-RD34
                        {
                            if (s_rdInterpOn) // FEAT-FG3
                                s_fg3BaseVerts[idx].assign(rf.verts.begin(), rf.verts.end()); // FIX-FG3b
                            g_rdGpu.pendingVerts[idx].swap(rf.verts);
                            g_rdGpu.pendingIndices[idx].swap(rf.indices);
                            gs.batches = rf.batches;
                            gs.seq = rf.seq;
                            gs.skipped = rf.skipped;
                            gs.masked = rf.masked;
                            gs.vpScaleZ = rf.vpScaleZ;
                            gs.vpOffsetZ = rf.vpOffsetZ;
                            std::memcpy(gs.camera, rf.camera, sizeof(gs.camera)); // FEAT-ENH2
                            gs.cameraValid = rf.cameraValid; // FEAT-ENH2
                            gs.sMin = rf.sMin;
                            gs.sMax = rf.sMax;
                            pendingUpload[idx] = true;
                            if (s_rdInterpOn) // FEAT-FG3
                            {
                                s_fg4SlotMoved[idx] = false; // FIX-FG4c
                                const std::vector<RdVert> &bv = s_fg3BaseVerts[idx];
                                const std::vector<uint32_t> &biList = g_rdGpu.pendingIndices[idx];
                                const size_t bvSize = bv.size();
                                s_fg3PrevPos[idx].resize(bvSize * 3u);
                                s_fg3VertMatched[idx].assign(bvSize, 0u); // FIX-FG3b
                                float * __restrict pp = s_fg3PrevPos[idx].data();
                                const RdVert * __restrict bvp = bv.data();
                                for (size_t vi = 0; vi < bvSize; ++vi)
                                {
                                    pp[vi * 3u + 0u] = bvp[vi].pos[0];
                                    pp[vi * 3u + 1u] = bvp[vi].pos[1];
                                    pp[vi * 3u + 2u] = bvp[vi].pos[2];
                                }
                                ++s_fg3Slots;
                                s_fg3TotalVerts += static_cast<uint32_t>(bvSize);
                                for (size_t bi = 0; bi < gs.batches.size(); ++bi)
                                {
                                    const RdBatch &b = gs.batches[bi];
                                    const Fg2bKeys keys = rdComputeBatchKeys(b, bv, biList);
                                    fg3CurRefs.push_back(Fg3CurRef{idx, bi, keys.k[0], keys.k[1]});
                                    Fg3BatchPos bp;
                                    bp.k1 = keys.k[0];
                                    bp.k2 = keys.k[1];
                                    bp.vertCount = b.count;
                                    bp.xyzOffset = static_cast<uint32_t>(fg3NextGenXyz.size());
                                    fg3NextGenXyz.resize(fg3NextGenXyz.size() + static_cast<size_t>(b.count) * 3u, 0.0f);
                                    float * __restrict dstXyz = fg3NextGenXyz.data() + bp.xyzOffset;
                                    const bool useIdx = !biList.empty() && static_cast<size_t>(b.first) + b.count <= biList.size();
                                    for (uint32_t k = 0; k < b.count; ++k)
                                    {
                                        const uint32_t vi = (useIdx ? biList[b.first + k] : (b.first + k)) + b.baseVertex;
                                        if (vi < bvSize)
                                        {
                                            dstXyz[static_cast<size_t>(k) * 3u + 0u] = bvp[vi].pos[0];
                                            dstXyz[static_cast<size_t>(k) * 3u + 1u] = bvp[vi].pos[1];
                                            dstXyz[static_cast<size_t>(k) * 3u + 2u] = bvp[vi].pos[2];
                                        }
                                    }
                                    fg3NextGen.push_back(bp);
                                }
                            }
                        }
                    }
                    if (s_rdInterpOn && !fg3CurRefs.empty()) // FEAT-FG3
                    {
                        const size_t nCur = fg3CurRefs.size();
                        const size_t nPrev = s_fg3PrevGen.size();
                        s_fg3Batches += static_cast<uint32_t>(nCur);
                        uint32_t fg4GenTeleport = 0u; // FEAT-FG4
                        if (nPrev > 0u)
                        {
                            static std::vector<uint8_t> curMatched; // FIX-FG3b: reuse static buffers
                            static std::vector<uint8_t> prevMatched; // FIX-FG3b
                            static std::vector<size_t> matchPrevIdx; // FIX-FG3b
                            static std::unordered_map<uint64_t, std::vector<size_t>> prevMap; // FIX-FG3b
                            static std::unordered_map<uint64_t, size_t> seenCount; // FIX-FG3b
                            curMatched.assign(nCur, 0u);
                            prevMatched.assign(nPrev, 0u);
                            matchPrevIdx.assign(nCur, 0u);
                            for (int tier = 0; tier < 2; ++tier)
                            {
                                prevMap.clear();
                                prevMap.reserve(nPrev);
                                for (size_t j = 0; j < nPrev; ++j)
                                {
                                    if (!prevMatched[j])
                                        prevMap[tier == 0 ? s_fg3PrevGen[j].k1 : s_fg3PrevGen[j].k2].push_back(j);
                                }
                                seenCount.clear();
                                seenCount.reserve(nCur);
                                for (size_t i = 0; i < nCur; ++i)
                                {
                                    if (curMatched[i])
                                        continue;
                                    const uint64_t key = (tier == 0) ? fg3CurRefs[i].k1 : fg3CurRefs[i].k2;
                                    const size_t occ = seenCount[key]++;
                                    const auto it = prevMap.find(key);
                                    if (it != prevMap.end() && occ < it->second.size())
                                    {
                                        const size_t j = it->second[occ];
                                        curMatched[i] = 1u;
                                        prevMatched[j] = 1u;
                                        matchPrevIdx[i] = j;
                                    }
                                }
                            }
                            for (size_t i = 0; i < nCur; ++i)
                            {
                                if (!curMatched[i])
                                    continue;
                                const Fg3CurRef &cr = fg3CurRefs[i];
                                const Fg3BatchPos &pr = s_fg3PrevGen[matchPrevIdx[i]];
                                const RdBatch &bNew = g_rdGpu.slots[cr.slotIdx].batches[cr.batchIdx];
                                if (bNew.count != pr.vertCount || static_cast<size_t>(pr.xyzOffset) + static_cast<size_t>(bNew.count) * 3u > s_fg3PrevGenXyz.size())
                                    continue;
                                ++s_fg3Matched;
                                const std::vector<RdVert> &bv = s_fg3BaseVerts[cr.slotIdx];
                                const std::vector<uint32_t> &biList = g_rdGpu.pendingIndices[cr.slotIdx];
                                const float * __restrict prXyz = s_fg3PrevGenXyz.data() + pr.xyzOffset;
                                const bool useIdx = !biList.empty() && static_cast<size_t>(bNew.first) + bNew.count <= biList.size();
                                const bool useVp = (bNew.vpS[0] != 0.0f && bNew.vpS[1] != 0.0f);
                                bool teleport = false;
                                for (uint32_t k = 0; k < bNew.count; ++k)
                                {
                                    const uint32_t vi = (useIdx ? biList[bNew.first + k] : (bNew.first + k)) + bNew.baseVertex;
                                    if (vi >= bv.size())
                                        continue;
                                    const float px = prXyz[static_cast<size_t>(k) * 3u + 0u];
                                    const float py = prXyz[static_cast<size_t>(k) * 3u + 1u];
                                    const float pz = prXyz[static_cast<size_t>(k) * 3u + 2u];
                                    float dx = std::fabs(bv[vi].pos[0] - px);
                                    float dy = std::fabs(bv[vi].pos[1] - py);
                                    if (useVp && std::fabs(bv[vi].pos[3]) > 1e-6f)
                                    {
                                        const float invW = 1.0f / bv[vi].pos[3];
                                        dx *= std::fabs(invW * bNew.vpS[0]);
                                        dy *= std::fabs(invW * bNew.vpS[1]);
                                    }
                                    const float dz = std::fabs(bv[vi].pos[2] - pz);
                                    if (dx > 64.0f || dy > 64.0f || dz > 1e5f)
                                    {
                                        teleport = true;
                                        break;
                                    }
                                }
                                if (teleport)
                                {
                                    ++s_fg3TeleportSkipped;
                                    ++fg4GenTeleport; // FEAT-FG4
                                    continue;
                                }
                                float * __restrict pp = s_fg3PrevPos[cr.slotIdx].data();
                                uint8_t * __restrict vm = s_fg3VertMatched[cr.slotIdx].data();
                                const size_t bvSize = bv.size();
                                for (uint32_t k = 0; k < bNew.count; ++k)
                                {
                                    const uint32_t vi = (useIdx ? biList[bNew.first + k] : (bNew.first + k)) + bNew.baseVertex;
                                    if (vi >= bvSize)
                                        continue;
                                    const float px = prXyz[static_cast<size_t>(k) * 3u + 0u]; // FIX-FG4c
                                    const float py = prXyz[static_cast<size_t>(k) * 3u + 1u]; // FIX-FG4c
                                    const float pz = prXyz[static_cast<size_t>(k) * 3u + 2u]; // FIX-FG4c
                                    pp[static_cast<size_t>(vi) * 3u + 0u] = px;
                                    pp[static_cast<size_t>(vi) * 3u + 1u] = py;
                                    pp[static_cast<size_t>(vi) * 3u + 2u] = pz;
                                    if (px != bv[vi].pos[0] || py != bv[vi].pos[1] || pz != bv[vi].pos[2]) // FIX-FG4c
                                        s_fg4SlotMoved[cr.slotIdx] = true;
                                    if (vm[vi] == 0u) // FIX-FG3b: count unique interpolated vertices
                                    {
                                        vm[vi] = 1u;
                                        ++s_fg3InterpVerts;
                                    }
                                }
                            }
                        }
                        s_fg3PrevGen.swap(fg3NextGen);
                        s_fg3PrevGenXyz.swap(fg3NextGenXyz);
                        s_fg4LastGenBatches = static_cast<uint32_t>(nCur); // FEAT-FG4
                        s_fg4LastGenTeleportSkipped = fg4GenTeleport; // FEAT-FG4
                        s_fg4HasInterpData = (nPrev > 0u); // FEAT-FG4
                        if (s_fg4Rate >= 2u) // FEAT-FG4: apply t=0 on arrival in RATE mode
                            s_fg3T = 0.0f;
                        rdInterpApply(s_fg3T, pendingUpload); // FIX-FG3b
                        s_fg4LastAppliedT = s_fg3T; // FEAT-FG4
                        const auto nowFg3 = std::chrono::steady_clock::now();
                        if (s_fg3SecStart.time_since_epoch().count() == 0)
                        {
                            s_fg3SecStart = nowFg3;
                        }
                        else if (nowFg3 - s_fg3SecStart >= std::chrono::seconds(1))
                        {
                            ps2xSafeLog("[fg3] on=1 t=%.2f slots=%u batches=%u matched=%u teleportSkipped=%u interpVerts=%u totalVerts=%u applyUs=%.0f\n",
                                        static_cast<double>(s_fg3T), s_fg3Slots, s_fg3Batches, s_fg3Matched,
                                        s_fg3TeleportSkipped, s_fg3InterpVerts, s_fg3TotalVerts, s_fg3LastApplyUs);
                            s_fg3Slots = 0u;
                            s_fg3Batches = 0u;
                            s_fg3Matched = 0u;
                            s_fg3TeleportSkipped = 0u;
                            s_fg3InterpVerts = 0u;
                            s_fg3TotalVerts = 0u;
                            s_fg3SecStart = nowFg3;
                        }
                    }
                    g_rdGpu.last3dSeq = g_rd3dSeq;
                    v3nNew3d = true; // PROBE-V3N
                }
                if (g_rd2dSeq != g_rdGpu.last2dSeq) // FEAT-RD13
                {
                    if (!orderOn || selfHeal) // FIX-T88 // FIX-T90: strict mode already populated frames2d[0] from queue unless self-healing
                    {
                        g_rdGpu.frames2d[0] = g_rd2dFrames[0];
                        g_rdGpu.frames2d[1] = g_rd2dFrames[1];
                    }
                    g_rdGpu.last2dSeq = g_rd2dSeq;
                    v3nNew2d = true; // PROBE-V3N
                }
                needRealign = true;
            }
            else if (!g_rdGpu.hasCompleteComposition)
            {
                ++g_rdGpu.drawsEmpty;
                ++g_rdGpu.drawsEmptyMissing;
                s_v3nLast3dSeq = g_rdGpu.last3dSeq; // PROBE-V3N
                s_v3nLast2dSeq = g_rdGpu.last2dSeq; // PROBE-V3N
                s_v3nLastFlags = (1u << 2);         // PROBE-V3N
                s_v3oLastChosen2d = chosen2dIdx;    // PROBE-V3O
                s_v3oLastCoverFail = coverFail;     // PROBE-V3O
                if (t1TransLogOn()) // PROBE-T1
                    t1LogCompAndHold(t1Present, v3nNew3d, v3nNew2d, chosen2dIdx, coverFail, false, g_rd2dSeq, g_rdGpu.last2dSeq, 0u, 0u, 0u, 0u);
                recordPicOrder(0, 0, 0, kPicWhyEmpty); // FIX-T88
                return ps2xRdTakeoverOn();
            }
        }
        if (s_rdInterpOn && g_rdGpu.hasCompleteComposition && s_fg3T != s_fg4LastAppliedT) // FEAT-FG4
        {
            bool reuploadSlots[kRdSlotCount] = {};
            bool anyReupload = false;
            for (const RdDrawBatch &db : g_rdGpu.drawBatches)
            {
                if (db.slotIdx < kRdSlotCount && !pendingUpload[db.slotIdx] &&
                    !extraVertUpload[db.slotIdx] && s_fg4SlotMoved[db.slotIdx] && // FIX-FG4c
                    !s_fg3BaseVerts[db.slotIdx].empty() &&
                    s_fg3PrevPos[db.slotIdx].size() == s_fg3BaseVerts[db.slotIdx].size() * 3u &&
                    g_rdGpu.pendingVerts[db.slotIdx].size() == s_fg3BaseVerts[db.slotIdx].size())
                {
                    reuploadSlots[db.slotIdx] = true;
                    extraVertUpload[db.slotIdx] = true; // FIX-FG4c
                    anyReupload = true;
                }
            }
            if (anyReupload)
                rdInterpApply(s_fg3T, reuploadSlots);
            s_fg4LastAppliedT = s_fg3T; // FIX-FG4c
        }
    }

    if (!g_rdGpu.init)
    {
        g_rdGpu.init = true;
        g_rdGpu.shaderReady = rdgfx::initShader(); // RDG1
        const char *fe = std::getenv("PS2X_RD_FLIP");
        const int flipBits = (fe && *fe) ? std::atoi(fe) : 0;
        g_rdGpu.flip[0] = 1.0f;
        g_rdGpu.flip[1] = (flipBits & 1) ? 1.0f : -1.0f; // FEAT-RD2: y flip default; bit 1 = do NOT flip y
        g_rdGpu.flip[2] = (flipBits & 2) ? -1.0f : 1.0f;
        if (rdgfx::hasUniform(rdgfx::Uniform::Flip)) // RDG1
            rdgfx::setUniformVec3Immediate(rdgfx::Uniform::Flip, g_rdGpu.flip); // RDG1
        for (size_t i = 0; i < kRdSlotCount; ++i) // FEAT-RD14 // FEAT-RD34
            g_rdGpu.slots[i].vao = rdgfx::createVertexArray(); // RDG1
        g_rdGpu.vao2d = rdgfx::createVertexArray(); // FEAT-RD8 // RDG1
    }

    { // PROBE-PACE2
        Pace2Scope pace2B2Scope(g_pace2Rd.b2, pace2On); // PROBE-PACE2
        const int64_t fg5UpT0 = drawProfOn ? fg5QpcNow() : 0; // PROBE-FG5
        for (size_t idx = 0; idx < kRdSlotCount; ++idx) // FEAT-RD14 // FEAT-RD34
        {
            if (pendingUpload[idx])
            {
                g_rdGpu.everUploaded = true;
                uploadRdSlot(g_rdGpu.slots[idx], g_rdGpu.pendingVerts[idx], g_rdGpu.pendingIndices[idx], g_rdGpu.slots[idx].batches);
                if (g_rd24On || g_rdCamOn || g_rdBlendOn || g_rdReasonOn || g_rdFogLog) // PROBE-RD24 // PROBE-RD29 // PROBE-RD26 // PROBE-RD59 // PROBE-E1c: CPU copy of uploaded verts + final 16-bit indices (relative to batch.baseVertex)
                {
                    g_rd24Verts[idx] = g_rdGpu.pendingVerts[idx];
                    if (g_rdGpu.slots[idx].indexCount != 0)
                        g_rd24Idx[idx] = g_rdGpu.idx16Scratch;
                    else
                        g_rd24Idx[idx].clear();
                }
            }
            else if (extraVertUpload[idx]) // FIX-FG4c: single VBO sub-update per moved slot, no index/batch re-upload
            {
                const auto upT0 = std::chrono::steady_clock::now();
                RdGpuSlot &slot = g_rdGpu.slots[idx];
                const std::vector<RdVert> &verts = g_rdGpu.pendingVerts[idx];
                const size_t nv = verts.size();
                if (nv > 0u)
                {
                    if (slot.vbo != 0u && nv <= slot.vboCapVerts)
                        rdgfx::updateVertexBuffer(slot.vbo, verts.data(), static_cast<int>(nv * sizeof(RdVert)), 0);
                    else
                        uploadRdSlot(slot, verts, g_rdGpu.pendingIndices[idx], slot.batches);
                    s_fg4ExtraUploadVertsSum += static_cast<uint64_t>(nv);
                }
                const auto upT1 = std::chrono::steady_clock::now();
                s_fg4ExtraUploadMsSum += static_cast<double>(std::chrono::duration_cast<std::chrono::nanoseconds>(upT1 - upT0).count()) * 1e-6;
            }
        }
        if (drawProfOn) // PROBE-FG5
            g_fg5Prof.uploadTicks += (fg5QpcNow() - fg5UpT0);
    }

    const float fbW = static_cast<float>(g_rdPresentW.load(std::memory_order_relaxed)); // FEAT-RD34
    const float fbH = static_cast<float>(g_rdPresentH.load(std::memory_order_relaxed)); // FEAT-RD34
    bool usedNewComposition = false; // FEAT-RD34
    uint32_t candDrawable3d = 0u;    // FEAT-RD34
    static double s_avgMainSerials = 0.0; // FEAT-RD37
    static uint32_t s_consecPartial = 0u; // FEAT-RD37
    static uint32_t s_partialFrames = 0u; // FEAT-RD37
    static uint32_t s_consecKeptPrev = 0u; // FIX-E8g
    static uint32_t s_e8gKeepCapped = 0u; // FIX-E8g
    static uint32_t s_e8gStaleRejected = 0u; // FIX-E8g
    if (g_rdNeedGpuReset.exchange(false, std::memory_order_acq_rel)) // FEAT-RD49: clear stale composition/EMA/slot state after reset
    {
        s_avgMainSerials = 0.0;
        s_consecPartial = 0u;
        s_consecKeptPrev = 0u; // FIX-E8g
        s_drawn2dSeq = 0; // FIX-T88
        s_drawn3dSeq = 0; // FIX-T88
        s_hasReportedPicSeq = false; // FIX-T88
        s_orderRepeatPresents = 0u; // FIX-T90
        pic3dSeq = 0; // FIX-T88
        pic2dSeq = 0; // FIX-T88
        picWhy = kPicWhyEmpty; // FIX-T88
        {
            std::lock_guard<std::mutex> lock(g_rdMutex); // FIX-T88
            g_rdOrderQueue.clear();
            g_rdOrderPendingQueue.clear(); // FIX-T91
        }
        g_rdGpu.hasCompleteComposition = false;
        g_rdGpu.prevDrawn3dCount = 0u;
        g_rdGpu.lastMainSerialCount = 0u;
        g_rdGpu.activeGMin = 0u;
        g_rdGpu.ring3dCount = 0u;
        g_rdGpu.last3dSeq = 0u;
        g_rdGpu.last2dSeq = 0u;
        g_rdGpu.everUploaded = false;
        g_rdGpu.drawBatches.clear();
        g_rdGpu.local2dScratch.clear();
        g_rdGpu.local2dBatches.clear();
        g_rdGpu.frames2d[0] = Rd2DFrame{};
        g_rdGpu.frames2d[1] = Rd2DFrame{};
        if (s_tvSnapTexId != 0u) // FIX-TV
        {
            g_rdc.invalidateTex(s_tvSnapTexId);
            s_tvSnapTexId = 0u;
        }
#if defined(PS2X_HAS_SDL3)
        if (rdgfx_vk::active())
            rdgfx_vk::resetTvSnap();
#endif
        s_tvSnapW = 0;
        s_tvSnapH = 0;
        s_tvSnapFilled = false;
        s_tvRunActive = false;
        s_tvSnapMissCount = 0u;
        s_tvWaitCount = 0u;
        if (s_rdInterpOn) // FEAT-FG3
        {
            s_fg3PrevGen.clear();
            s_fg3PrevGenXyz.clear(); // FIX-FG3b
            s_fg4LastAppliedT = -1.0f; // FEAT-FG4
            s_fg4LastGenBatches = 0u; // FEAT-FG4
            s_fg4LastGenTeleportSkipped = 0u; // FEAT-FG4
            s_fg4HasInterpData = false; // FEAT-FG4
            for (Fg10DrawCache &c : s_fg10Caches) // FIX-FG10c
            {
                c.valid = false;
                c.draws.clear();
            }
            s_fg10InterpTSet = false; // FEAT-FG10
        }
        for (size_t i = 0; i < kRdSlotCount; ++i)
        {
            g_rdGpu.slots[i].seq = 0u;
            g_rdGpu.slots[i].batches.clear();
            g_rdGpu.pendingVerts[i].clear();
            g_rdGpu.pendingIndices[i].clear();
            if (s_rdInterpOn) // FEAT-FG3
            {
                s_fg3BaseVerts[i].clear();
                s_fg3PrevPos[i].clear();
                s_fg3VertMatched[i].clear(); // FIX-FG3b
                s_fg4SlotMoved[i] = false; // FIX-FG4c
            }
        }
    }
    if (needRealign && chosen2dIdx >= 0) // FEAT-RD13 // FEAT-RD14 // FEAT-RD33
    {
        const Rd2DFrame &chosen2d = g_rdGpu.frames2d[chosen2dIdx];
        std::vector<RdDrawBatch> candBatches; // FEAT-RD34
        uint64_t fVerts = 0u;
        uint64_t fIndices = 0u;
        uint32_t candSkipped = g_rdGpu.lastSkippedDraws;
        uint32_t candMasked = g_rdGpu.lastMaskedDraws;
        float candVpScaleZ = g_rdGpu.vpScaleZ;
        float candVpOffsetZ = g_rdGpu.vpOffsetZ;
        float candCamera[16]; // FEAT-ENH2
        std::memcpy(candCamera, g_rdGpu.camera, sizeof(candCamera)); // FEAT-ENH2
        bool candCameraValid = g_rdGpu.cameraValid; // FEAT-ENH2
        if (!chosen2d.mainRanges.empty())
        {
            const uint32_t sFirst = chosen2d.mainRanges.front().first;
            const uint32_t sLast = chosen2d.mainRanges.back().last;
            for (size_t i = 0; i < g_rdGpu.ring3dCount; ++i)
            {
                const uint32_t slotIdx = static_cast<uint32_t>(g_rdGpu.activeOrder[i]);
                const RdGpuSlot &f3 = g_rdGpu.slots[slotIdx];
                if (f3.batches.empty() || f3.sMin == 0u || f3.sMax < sFirst || f3.sMin > sLast)
                    continue;
                bool anyFromFrame = false;
                for (const RdBatch &b : f3.batches)
                {
                    const uint32_t ms = b.kickSerial & 0x3FFFFFFFu;
                    if (rdSerialInRanges(ms, chosen2d.mainRanges))
                    {
                        if (!anyFromFrame)
                        {
                            anyFromFrame = true;
                            fVerts += f3.vertCount;
                            candSkipped = f3.skipped;
                            candMasked = f3.masked;
                            if (f3.vpScaleZ != 0.0f)
                            {
                                candVpScaleZ = f3.vpScaleZ;
                                candVpOffsetZ = f3.vpOffsetZ;
                            }
                            if (f3.cameraValid) // FEAT-ENH2
                            {
                                std::memcpy(candCamera, f3.camera, sizeof(candCamera));
                                candCameraValid = true;
                            }
                        }
                        candBatches.push_back(RdDrawBatch{b, slotIdx});
                        fIndices += b.count;
                    }
                }
            }
        }

        // PROBE-E8f: candidate 3D batches histogram and composition rejection probe
        static const bool s_e8fPassLog = []{
            const char *e = std::getenv("PS2X_RD_PASSLOG");
            return e && e[0] == '1';
        }();
        struct HistEntryE8f { uint64_t key; uint32_t count; }; // PROBE-E8f
        static std::vector<HistEntryE8f> s_e8fComp3dHist; // PROBE-E8f
        static uint32_t s_e8fR0 = 0u, s_e8fR1 = 0u, s_e8fR2 = 0u, s_e8fR3 = 0u, s_e8fR4 = 0u, s_e8fKeptPrev = 0u; // PROBE-E8f
        static auto s_e8fCompLast = std::chrono::steady_clock::now(); // PROBE-E8f
        if (s_e8fPassLog)
        {
            for (const RdDrawBatch &db : candBatches)
            {
                uint64_t gsPrim = 0ull, gsAlpha = 0ull, gsTest = 0ull, gsFrame = 0ull, gsZbuf = 0ull;
                uint64_t gsTex0 = 0ull, gsTex1 = 0ull, gsClamp = 0ull, gsTexa = 0ull, gsFba = 0ull;
                uint32_t fbp = 0u;
                if (ps2xRdLookupState(db.batch.kickSerial, gsPrim, gsAlpha, gsTest, gsFrame,
                                      gsZbuf, gsTex0, gsTex1, gsClamp, gsTexa, gsFba))
                {
                    fbp = static_cast<uint32_t>(gsFrame & 0x1FFull);
                }
                uint64_t xo = 0ull;
                ps2xRdLookupXyoff(db.batch.kickSerial, xo);
                const uint32_t ofx = static_cast<uint32_t>(xo & 0xFFFFull);
                const uint32_t ofy = static_cast<uint32_t>((xo >> 32) & 0xFFFFull);
                const uint64_t k = (static_cast<uint64_t>(fbp & 0x1FFu) << 32) | ((static_cast<uint64_t>(ofx) & 0xFFFFull) << 16) | (static_cast<uint64_t>(ofy) & 0xFFFFull);

                bool found = false;
                for (auto &entry : s_e8fComp3dHist)
                {
                    if (entry.key == k)
                    {
                        ++entry.count;
                        found = true;
                        break;
                    }
                }
                if (!found)
                    s_e8fComp3dHist.push_back({k, 1u});
            }
        }

        int candEmptyReason = 0; // FEAT-RD34: 1=Sempty, 2=missing, 3=overwritten, 4=skipped
        if (chosen2d.mainRanges.empty())
            candEmptyReason = 1;
        else if (candBatches.empty())
            candEmptyReason = (evictedMaxSnap >= chosen2d.mainRanges.front().first) ? 3 : 2;
        else
        {
            for (const RdDrawBatch &db : candBatches)
            {
                if (isRd3dBatchDrawable(db.batch, g_rdGpu.slots[db.slotIdx], fbW, fbH))
                    ++candDrawable3d;
            }
            if (candDrawable3d == 0u)
                candEmptyReason = 4;
        }

        if (s_e8fPassLog) // PROBE-E8f
        {
            if (candEmptyReason == 0) ++s_e8fR0;
            else if (candEmptyReason == 1) ++s_e8fR1;
            else if (candEmptyReason == 2) ++s_e8fR2;
            else if (candEmptyReason == 3) ++s_e8fR3;
            else if (candEmptyReason == 4) ++s_e8fR4;
        }

        // FEAT-RD37: reject partially captured compositions (< 0.6 * exponential average), adapting after 4 consecutive
        // FIX-T88: in strict order mode, completeness is decided by boundary at queue time, so never reject complete frames here.
        float tvCompX0 = 0.0f, tvCompY0 = 0.0f, tvCompX1 = 0.0f, tvCompY1 = 0.0f; // FIX-TV
        const bool isTvComp = rdTvFxOn() && rdFindNonFullE00Batch(chosen2d.batches, chosen2d.verts, fbW, fbH, true,
                                                                  tvCompX0, tvCompY0, tvCompX1, tvCompY1);
        const uint32_t candSerials = chosen2d.mainSerialCount; // FEAT-RD37
        bool rejectPartial = false; // FEAT-RD37
        if (!isTvComp && !orderOn && !(candDrawable3d == 0u && g_rdGpu.prevDrawn3dCount > 0u) &&
            g_rdGpu.hasCompleteComposition && s_avgMainSerials > 0.0 &&
            static_cast<double>(candSerials) < 0.6 * s_avgMainSerials) // FEAT-RD37
        {
            ++s_consecPartial; // FEAT-RD37
            if (s_consecPartial < 4u) // FEAT-RD37
                rejectPartial = true; // FEAT-RD37
        }

        // FEAT-RD34(b): if a composition would draw 0 3D batches while the previous had > 0, present the previous instead
        bool wantKeepPrev = !isTvComp && ((candDrawable3d == 0u && g_rdGpu.prevDrawn3dCount > 0u) || rejectPartial); // FEAT-RD34 // FEAT-RD37 // FIX-TV
        bool keepCapped = false; // FIX-E8g
        if (wantKeepPrev) // FIX-E8g
        {
            bool stale = false; // FIX-E8g: state aged out check on first and last batch
            if (!g_rdGpu.drawBatches.empty())
            {
                uint64_t dummyXo = 0ull;
                if (!ps2xRdLookupXyoff(g_rdGpu.drawBatches.front().batch.kickSerial, dummyXo) ||
                    !ps2xRdLookupXyoff(g_rdGpu.drawBatches.back().batch.kickSerial, dummyXo))
                {
                    stale = true;
                }
            }
            if (stale)
            {
                ++s_e8gStaleRejected; // FIX-E8g
                wantKeepPrev = false; // FIX-E8g
            }
            else if (s_consecKeptPrev >= 3u) // FIX-E8g: cap consecutive keep-previous hold at 3
            {
                ++s_e8gKeepCapped; // FIX-E8g
                wantKeepPrev = false; // FIX-E8g
                keepCapped = true; // FIX-E8g
            }
            else
            {
                ++s_consecKeptPrev; // FIX-E8g
            }
        }

        if (wantKeepPrev)
        {
            if (s_e8fPassLog) // PROBE-E8f
                ++s_e8fKeptPrev;
            if (rejectPartial) // FEAT-RD37
                ++s_partialFrames; // FEAT-RD37
            picWhy = rejectPartial ? kPicWhyPartial : kPicWhyKeep; // FIX-T88
            pic3dSeq = s_drawn3dSeq; // FIX-T88
            pic2dSeq = s_drawn2dSeq; // FIX-T88
            needRealign = false;
        }
        else
        {
            s_consecKeptPrev = 0u; // FIX-E8g: reset counter whenever a new composition is accepted
            if (!g_rdGpu.hasCompleteComposition || s_avgMainSerials <= 0.0 || s_consecPartial >= 4u) // FEAT-RD37
                s_avgMainSerials = static_cast<double>(candSerials); // FEAT-RD37
            else // FEAT-RD37
                s_avgMainSerials = 0.1 * static_cast<double>(candSerials) + 0.9 * s_avgMainSerials; // FEAT-RD37
            s_consecPartial = 0u; // FEAT-RD37

            usedNewComposition = true;
            s_drawn2dSeq = chosen2d.seq; // FIX-T88
            s_drawn3dSeq = candBatches.empty() ? 0ull : chosen2d.seq; // FIX-T88
            pic2dSeq = s_drawn2dSeq; // FIX-T88
            pic3dSeq = s_drawn3dSeq; // FIX-T88
            picWhy = selfHeal ? kPicWhyKeep : ((chosen2dIdx == 0) ? kPicWhyNew : kPicWhyPrev); // FIX-T88 // FIX-T90
            s_t1Used2dPubPresent = s_t1G2dPubPresent; // PROBE-T1
            s_t1LastChosen2d = chosen2dIdx; // PROBE-T1
            g_rdGpu.lastEmptyReason = candEmptyReason;
            g_rdGpu.local2dScratch = chosen2d.verts;
            g_rdGpu.local2dBatches = chosen2d.batches;
            g_rdGpu.lastRtSkipped = chosen2d.rtSkipped;
            g_rdGpu.lastPointLineSkipped = chosen2d.pointLineSkipped;
            g_rdGpu.activeGMin = chosen2d.mainRanges.empty() ? 0u : chosen2d.mainRanges.front().first;
            hasNew2d = true;

            g_rdGpu.drawBatches.swap(candBatches);
            g_rdGpu.frameVerts = fVerts;
            g_rdGpu.frameIndices = fIndices;
            g_rdGpu.frameTris = fIndices / 3u;
            g_rdGpu.lastSkippedDraws = candSkipped;
            g_rdGpu.lastMaskedDraws = candMasked;
            g_rdGpu.vpScaleZ = candVpScaleZ;
            g_rdGpu.vpOffsetZ = candVpOffsetZ;
            std::memcpy(g_rdGpu.camera, candCamera, sizeof(g_rdGpu.camera)); // FEAT-ENH2
            g_rdGpu.cameraValid = candCameraValid; // FEAT-ENH2
            g_rdGpu.lastMainSerialCount = chosen2d.mainSerialCount;
            g_rdGpu.hasCompleteComposition = true;

            std::lock_guard<std::mutex> lock(g_rdMutex); // FEAT-RD34(a): pin slots referenced by last presented composition
            for (size_t i = 0; i < kRdSlotCount; ++i)
                g_rdPinnedSlots[i] = false;
            if (!keepCapped) // FIX-E8g: unpin all slots on keep cap
            {
                for (const RdDrawBatch &db : g_rdGpu.drawBatches)
                {
                    if (db.slotIdx < kRdSlotCount)
                        g_rdPinnedSlots[db.slotIdx] = true;
                }
            }
        }

        if (s_e8fPassLog) // PROBE-E8f
        {
            const auto now = std::chrono::steady_clock::now();
            if (now - s_e8fCompLast >= std::chrono::seconds(1))
            {
                std::sort(s_e8fComp3dHist.begin(), s_e8fComp3dHist.end(), [](const HistEntryE8f &a, const HistEntryE8f &b) {
                    return a.count > b.count;
                });
                struct KeyDec { uint32_t fbp = 0, ofx = 0, ofy = 0, n = 0; };
                KeyDec top[3];
                for (size_t i = 0; i < 3 && i < s_e8fComp3dHist.size(); ++i)
                {
                    top[i].fbp = static_cast<uint32_t>((s_e8fComp3dHist[i].key >> 32) & 0x1FFull);
                    top[i].ofx = static_cast<uint32_t>((s_e8fComp3dHist[i].key >> 16) & 0xFFFFull);
                    top[i].ofy = static_cast<uint32_t>(s_e8fComp3dHist[i].key & 0xFFFFull);
                    top[i].n = s_e8fComp3dHist[i].count;
                }
                ps2xSafeLog("[e8f-comp] r0=%u r1=%u r2=%u r3=%u r4=%u keptPrev=%u | 3d k0 fbp=%u ofx=%u ofy=%u n=%u | k1 fbp=%u ofx=%u ofy=%u n=%u | k2 fbp=%u ofx=%u ofy=%u n=%u\n",
                            s_e8fR0, s_e8fR1, s_e8fR2, s_e8fR3, s_e8fR4, s_e8fKeptPrev,
                            top[0].fbp, top[0].ofx, top[0].ofy, top[0].n,
                            top[1].fbp, top[1].ofx, top[1].ofy, top[1].n,
                            top[2].fbp, top[2].ofx, top[2].ofy, top[2].n);
                s_e8fR0 = 0u;
                s_e8fR1 = 0u;
                s_e8fR2 = 0u;
                s_e8fR3 = 0u;
                s_e8fR4 = 0u;
                s_e8fKeptPrev = 0u;
                s_e8fComp3dHist.clear();
                s_e8fCompLast = now;
            }
        }
        if (s_e8fPassLog) // FIX-E8g
        {
            static auto s_e8gLastLog = std::chrono::steady_clock::now();
            const auto nowE8g = std::chrono::steady_clock::now();
            if (nowE8g - s_e8gLastLog >= std::chrono::seconds(1))
            {
                uint32_t slotsPinned = 0u;
                {
                    std::lock_guard<std::mutex> lock(g_rdMutex);
                    for (size_t i = 0; i < kRdSlotCount; ++i)
                    {
                        if (g_rdPinnedSlots[i])
                            ++slotsPinned;
                    }
                }
                ps2xSafeLog("[e8g] keepCapped=%u staleRejected=%u slotsPinned=%u\n",
                            s_e8gKeepCapped, s_e8gStaleRejected, slotsPinned);
                s_e8gKeepCapped = 0u;
                s_e8gStaleRejected = 0u;
                s_e8gLastLog = nowE8g;
            }
        }
    }

    uint32_t first3dSerial30 = 0x3FFFFFFFu; // FIX-RD66 // FIX-RD65c
    for (const auto &db : g_rdGpu.drawBatches)
    {
        const uint32_t s30 = db.batch.kickSerial & 0x3FFFFFFFu;
        if (s30 < first3dSerial30)
            first3dSerial30 = s30;
    }
    bool has2dFbp[512]{}; // FIX-RD66 // FIX-RD65c
    for (const auto &b2 : g_rdGpu.local2dBatches)
        has2dFbp[b2.frame & 0x1FFull] = true;
    auto isRdDimOverlay = [&](const Rd2DBatch &b, float vpW, float vpH) -> bool // FIX-RD66 // FIX-RD65c
    {
        if (!g_rdDimLateOn || g_rdGpu.drawBatches.empty())
            return false;
        if (((b.prim >> 4) & 1ull) == 0ull || ((b.prim >> 6) & 1ull) == 0ull)
            return false;
        if ((b.afterSerial & 0x3FFFFFFFu) >= first3dSerial30)
            return false;
        const uint32_t tbp0 = static_cast<uint32_t>(b.tex0 & 0x3FFFull);
        if (((tbp0 & 31u) == 0u) && has2dFbp[tbp0 >> 5])
            return false;
        const float cw = (vpW > 0.0f) ? vpW : 512.0f;
        const float ch = (vpH > 0.0f) ? vpH : 448.0f;
        float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
        const size_t e2 = std::min<size_t>(static_cast<size_t>(b.first) + b.count, g_rdGpu.local2dScratch.size());
        for (size_t vi = b.first; vi < e2; ++vi)
        {
            const RdVert &v = g_rdGpu.local2dScratch[vi];
            x0 = std::min(x0, v.pos[0]); x1 = std::max(x1, v.pos[0]);
            y0 = std::min(y0, v.pos[1]); y1 = std::max(y1, v.pos[1]);
        }
        if (x1 < x0 || y1 < y0)
            return false;
        x0 = std::max(0.0f, std::min(x0, cw)); x1 = std::max(0.0f, std::min(x1, cw));
        y0 = std::max(0.0f, std::min(y0, ch)); y1 = std::max(0.0f, std::min(y1, ch));
        return (x1 - x0) * (y1 - y0) >= 0.90f * cw * ch;
    };

    if (hasNew2d) // FEAT-RD8
    {
        if (rdTvFxOn() && fbW > 0.0f && fbH > 0.0f) // FIX-TV
        {
            float tvBx0 = 0.0f, tvBy0 = 0.0f, tvBx1 = 0.0f, tvBy1 = 0.0f;
            for (const Rd2DBatch &b : g_rdGpu.local2dBatches)
            {
                if (!rdIsNonFullE00Batch(b, g_rdGpu.local2dScratch, fbW, fbH, true, tvBx0, tvBy0, tvBx1, tvBy1))
                    continue;
                const uint32_t tw = static_cast<uint32_t>((b.tex0 >> 26) & 0xFull);
                const uint32_t th = static_cast<uint32_t>((b.tex0 >> 30) & 0xFull);
                const float texW = (tw <= 10u) ? static_cast<float>(1u << tw) : 512.0f;
                const float texH = (th <= 10u) ? static_cast<float>(1u << th) : 512.0f;
                const size_t endV = std::min<size_t>(static_cast<size_t>(b.first) + b.count, g_rdGpu.local2dScratch.size());
                for (size_t vi = b.first; vi < endV; ++vi)
                {
                    RdVert &vt = g_rdGpu.local2dScratch[vi];
                    vt.uv[0] = (vt.uv[0] * texW) / fbW;
                    vt.uv[1] = (vt.uv[1] * texH) / fbH;
                }
            }
        }
        // FEAT-RD16: Hor+ 2D HUD layout when PS2X_ASPECT=fill (g_rdAspectK > 1)
        static const bool s_hudCenter = []{ const char *e = std::getenv("PS2X_RD_HUDCENTER"); return !(e && e[0] == '0'); }(); // FIX-RD64
        static const bool s_menuLayer = []{ const char *e = std::getenv("PS2X_RD_MENULAYER"); return !(e && e[0] == '0'); }(); // FIX-RD65
        static uint32_t s_menuLatch = 0u; // FIX-RD65
        static bool s_menuLayerActive = false; // FIX-RD65
        static const char *s_menuTrigger = "none"; // FIX-RD65c
        if (g_rdAspectK > 1.0f && fbW > 0.0f && fbH > 0.0f && w > 0.0f && h > 0.0f)
        {
            const auto batchBounds = [&](const Rd2DBatch &b, float &minX, float &maxX, float &minY, float &maxY) -> bool {
                if (b.count == 0u || static_cast<size_t>(b.first) + b.count > g_rdGpu.local2dScratch.size())
                    return false;
                minX = maxX = g_rdGpu.local2dScratch[b.first].pos[0];
                minY = maxY = g_rdGpu.local2dScratch[b.first].pos[1];
                for (uint32_t k = 1u; k < b.count; ++k)
                {
                    const float vx2 = g_rdGpu.local2dScratch[b.first + k].pos[0];
                    const float vy2 = g_rdGpu.local2dScratch[b.first + k].pos[1];
                    if (vx2 < minX) minX = vx2;
                    if (vx2 > maxX) maxX = vx2;
                    if (vy2 < minY) minY = vy2;
                    if (vy2 > maxY) maxY = vy2;
                }
                return true;
            };
            bool tallHit = false; // FIX-RD65 // FIX-RD65c
            bool dimHit = false; // FIX-RD65c
            size_t triggerIdx = SIZE_MAX;
            float trigMinX = 0.0f, trigMaxX = 0.0f, trigMinY = 0.0f, trigMaxY = 0.0f;
            if (s_menuLayer) // FIX-RD65
            {
                for (size_t bi = 0; bi < g_rdGpu.local2dBatches.size(); ++bi)
                {
                    const Rd2DBatch &b = g_rdGpu.local2dBatches[bi];
                    float minX, maxX, minY, maxY;
                    if (!batchBounds(b, minX, maxX, minY, maxY))
                        continue;
                    const float bw = maxX - minX;
                    const float bh = maxY - minY;
                    const float dc = 0.5f * (minX + maxX) - 0.5f * fbW;
                    static const bool s_t220NoAdd = []() { const char *e = std::getenv("PS2X_RD_MENU_NOADD"); return !(e && e[0] == '0'); }(); // FIX-T220
                    const bool t220Additive = s_t220NoAdd && ((b.prim >> 6) & 1ull) && (((b.alpha >> 2) & 3ull) == 2ull) && (((b.alpha >> 6) & 3ull) == 1ull); // FIX-T220: Cs*Ad + Cd flare, not a panel
                    if (!t220Additive && bw >= 0.35f * fbW && bh >= 0.2f * fbH && bh < 0.9f * fbH && dc >= -0.1f * fbW && dc <= 0.1f * fbW) // FIX-RD65b // FIX-T220
                    {
                        tallHit = true;
                        triggerIdx = bi;
                        trigMinX = minX;
                        trigMaxX = maxX;
                        trigMinY = minY;
                        trigMaxY = maxY;
                        break;
                    }
                    if (!dimHit && isRdDimOverlay(b, fbW, fbH)) // FIX-RD65c
                    {
                        dimHit = true;
                        triggerIdx = bi;
                        trigMinX = minX;
                        trigMaxX = maxX;
                        trigMinY = minY;
                        trigMaxY = maxY;
                    }
                }
            }
            const bool menuHit = tallHit || dimHit; // FIX-RD65 // FIX-RD65c
            const bool latched = (s_menuLatch > 0u); // FIX-RD65
            if (tallHit) // FIX-RD65
            {
                s_menuLatch = 45u;
                s_menuTrigger = "tall"; // FIX-RD65c
            }
            else if (dimHit) // FIX-RD65c
            {
                s_menuLatch = (s_menuLatch > 8u) ? (s_menuLatch - 1u) : 8u;
                s_menuTrigger = "dim";
            }
            else if (s_menuLatch > 0u)
                --s_menuLatch;
            const bool menuFrame = menuHit || latched; // FIX-RD65
            if (menuFrame != s_menuLayerActive) // FIX-RD65
            {
                s_menuLayerActive = menuFrame;
                ps2xSafeLog("[rd] menuLayer %s (%s)\n", menuFrame ? "on" : "off", s_menuTrigger); // FIX-RD65c
                if (menuFrame && triggerIdx < g_rdGpu.local2dBatches.size())
                {
                    const Rd2DBatch &tb = g_rdGpu.local2dBatches[triggerIdx];
                    ps2xSafeLog("[rd] menuLayer trigger bbox=%d,%d-%d,%d tex=%d abe=%d tex0=%llx fbp=%x\n",
                                static_cast<int>(trigMinX), static_cast<int>(trigMinY),
                                static_cast<int>(trigMaxX), static_cast<int>(trigMaxY),
                                static_cast<int>((tb.prim >> 4) & 1ull),
                                static_cast<int>((tb.prim >> 6) & 1ull),
                                static_cast<unsigned long long>(tb.tex0),
                                static_cast<unsigned int>(tb.frame & 0x1FFull));
                    int otherLogged = 0;
                    for (size_t bi = 0; bi < g_rdGpu.local2dBatches.size() && otherLogged < 8; ++bi)
                    {
                        if (bi == triggerIdx)
                            continue;
                        const Rd2DBatch &b = g_rdGpu.local2dBatches[bi];
                        float minX, maxX, minY, maxY;
                        if (!batchBounds(b, minX, maxX, minY, maxY))
                            continue;
                        const float bw = maxX - minX;
                        const float bh = maxY - minY;
                        if (bw >= 0.8f * fbW && bh >= 0.9f * fbH)
                            continue;
                        ps2xSafeLog("[rd] menuLayer other bbox=%d,%d-%d,%d tex=%d abe=%d tex0=%llx\n",
                                    static_cast<int>(minX), static_cast<int>(minY),
                                    static_cast<int>(maxX), static_cast<int>(maxY),
                                    static_cast<int>((b.prim >> 4) & 1ull),
                                    static_cast<int>((b.prim >> 6) & 1ull),
                                    static_cast<unsigned long long>(b.tex0));
                        ++otherLogged;
                    }
                }
            }
            const float s = h / fbH;
            const float scaleToShader = (s * fbW) / w;
            // FIX-P1: live HUD safe area anchor mode
            extern float ps2xGfxGetHudSafeAspect(); // FIX-P1
            const float hudSafeAspect = ps2xGfxGetHudSafeAspect(); // FIX-P1
            const bool isEdge = (hudSafeAspect <= 0.0f); // FIX-P1
            const float safeW = isEdge ? w : std::min(w, h * hudSafeAspect); // FIX-P1
            const float m = (isEdge || safeW >= w) ? 0.0f : (0.5f * fbW * (1.0f - safeW / w)); // FIX-P1
            static float s_lastHudSafeAspect = -999.0f; // FIX-P1
            if (std::abs(s_lastHudSafeAspect - hudSafeAspect) > 0.001f) // FIX-P1
            {
                s_lastHudSafeAspect = hudSafeAspect; // FIX-P1
                const char *modeStr = "edge"; // FIX-P1
                char modeBuf[32]; // FIX-P1
                if (hudSafeAspect <= 0.0f)
                {
                    modeStr = "edge"; // FIX-P1
                }
                else if (std::abs(hudSafeAspect - 16.0f / 9.0f) < 0.01f)
                {
                    modeStr = "16:9"; // FIX-P1
                }
                else if (std::abs(hudSafeAspect - 4.0f / 3.0f) < 0.01f)
                {
                    modeStr = "4:3"; // FIX-P1
                }
                else
                {
                    std::snprintf(modeBuf, sizeof(modeBuf), "safe=%.2f", hudSafeAspect); // FIX-P1
                    modeStr = modeBuf; // FIX-P1
                }
                ps2xSafeLog("[hud] anchor=%s margin=%.1f fb px\n", modeStr, m); // FIX-P1
            }
            // FIX-SNOW1: many small 64x64-textured UI sprites (snow) keep their position over the full width
            static const bool s_snowWide = []{ const char *e = std::getenv("PS2X_SNOW_WIDE"); return !(e && e[0] == '0'); }(); // FIX-SNOW1
            const auto isFlakeBatch = [&](const Rd2DBatch &b) -> bool { // FIX-SNOW1
                return ((b.prim >> 4) & 1ull) != 0ull &&
                       ((b.tex0 >> 26) & 0xFull) == 6ull && ((b.tex0 >> 30) & 0xFull) == 6ull &&
                       static_cast<size_t>(b.first) + b.count <= g_rdGpu.local2dScratch.size();
            };
            const auto isFlakeQuad = [&](size_t first) -> bool { // FIX-SNOW1
                const RdVert *v = &g_rdGpu.local2dScratch[first];
                float x0 = v[0].pos[0], x1 = x0, y0 = v[0].pos[1], y1 = y0;
                for (int k = 1; k < 6; ++k)
                {
                    x0 = std::min(x0, v[k].pos[0]); x1 = std::max(x1, v[k].pos[0]);
                    y0 = std::min(y0, v[k].pos[1]); y1 = std::max(y1, v[k].pos[1]);
                }
                return x1 - x0 <= 32.0f && y1 - y0 <= 32.0f;
            };
            uint32_t flakeCount = 0u; // FIX-SNOW1
            uint32_t flakeTag = 0u;   // FIX-SNOW1
            if (s_snowWide)
            {
                for (const Rd2DBatch &b : g_rdGpu.local2dBatches)
                {
                    if (!isFlakeBatch(b))
                        continue;
                    for (uint32_t k = 0u; k + 6u <= b.count; k += 6u)
                    {
                        if (!isFlakeQuad(static_cast<size_t>(b.first) + k))
                            continue;
                        ++flakeCount;
                        flakeTag = static_cast<uint32_t>((b.prim >> 48) & 0xFFull);
                    }
                }
            }
            const bool snowFrame = flakeCount >= 100u; // FIX-SNOW1
            static bool s_snowLogged = false;          // FIX-SNOW1
            if (snowFrame && !s_snowLogged)
            {
                s_snowLogged = true;
                ps2xSafeLog("[snow] tag=%u quads=%u\n", flakeTag, flakeCount);
            }
            bool ui8Lsel = false, ui8Morph = false, ui8Hud = false; // FIX-UI8
            bool ui9Any17 = false; // FIX-UI9
            static const bool s_ui9Latch = []{ const char *e = std::getenv("PS2X_UI_LSELLATCH"); return !(e && e[0] == '0'); }(); // FIX-UI9
            static const bool s_ui12Hook = []{ const char *e = std::getenv("PS2X_UI_LSELHOOK"); return !(e && e[0] == '0'); }(); // FIX-UI12
            static const bool s_ui17Name = []{ const char *e = std::getenv("PS2X_UI_NAMELEFT"); return !(e && e[0] == '0'); }(); // FIX-UI17
            bool ui17On = false; // FIX-UI17
            float ui17X0 = 0.0f, ui17Y0 = 0.0f, ui17Y1 = 0.0f; // FIX-UI17
            for (const Rd2DBatch &pb : g_rdGpu.local2dBatches) // FIX-UI8 pre-pass on original positions
            {
                const uint32_t pt = static_cast<uint32_t>((pb.prim >> 48) & 0xFFull); // FIX-UI8
                if (pt != 17u && pt != 7u && pt != 12u && !(s_ui17Name && pt == 9u)) continue; // FIX-UI8 // FIX-UI17
                if (ps2xRdHasDisplayFbp() && !ps2xRdIsDisplayFbp(static_cast<uint32_t>(pb.frame & 0x1FFull))) continue; // FIX-UI8
                if (pt == 17u) ui9Any17 = true; // FIX-UI9
                float pnx, pxx, pny, pxy; // FIX-UI8
                if (!batchBounds(pb, pnx, pxx, pny, pxy)) continue; // FIX-UI8
                if (pt == 9u) // FIX-UI17: caught-monkey face icon (left side, middle height); tag 9 also draws the top counter
                { // FIX-UI17
                    const float iw = pxx - pnx, ih = pxy - pny, cyc = 0.5f * (pny + pxy); // FIX-UI17
                    if (iw >= 24.0f && iw <= 80.0f && ih >= 24.0f && ih <= 80.0f && 0.5f * (pnx + pxx) < 0.2f * fbW && // FIX-UI17
                        cyc > 0.35f * fbH && cyc < 0.75f * fbH) // FIX-UI17
                    { // FIX-UI17
                        ui17X0 = ui17On ? std::min(ui17X0, pnx) : pnx; // FIX-UI17
                        ui17Y0 = ui17On ? std::min(ui17Y0, pny) : pny; // FIX-UI17
                        ui17Y1 = ui17On ? std::max(ui17Y1, pxy) : pxy; // FIX-UI17
                        ui17On = true; // FIX-UI17
                    } // FIX-UI17
                    continue; // FIX-UI17
                } // FIX-UI17
                if (pt == 17u && s_ui9Latch && (pb.prim & 0x10ull)) // FIX-UI9
                {
                    const uint32_t ptbp = static_cast<uint32_t>(pb.tex0 & 0x3FFFull); // FIX-UI9
                    if (ptbp == 0x2e00u || ptbp == 0x2d20u || ptbp == 0x2d60u || ptbp == 0x2dc0u) ui8Lsel = true; // FIX-UI9
                    static const bool s_ui10Tbp = []{ const char *e = std::getenv("PS2X_UI_LSELTBP"); return !(e && e[0] == '0'); }(); // FIX-UI10
                    if (s_ui10Tbp && ptbp >= 0x2a00u && ptbp <= 0x2e7fu) ui8Lsel = true; // FIX-UI10
                }
                if (pt == 17u && pny >= 370.0f && (pnx <= 10.0f || pxx >= 500.0f)) ui8Lsel = true; // FIX-UI8
                else if (pt == 7u) ui8Morph = true; // FIX-UI8
                else if (pt == 12u) ui8Hud = true; // FIX-UI8
            }
            { // FIX-UI17
                static bool s_ui17Prev = false; // FIX-UI17
                static int s_ui17Cnt = 0; // FIX-UI17
                if (ui17On != s_ui17Prev) // FIX-UI17
                { // FIX-UI17
                    s_ui17Prev = ui17On; // FIX-UI17
                    if (s_ui17Cnt < 40) // FIX-UI17
                    { // FIX-UI17
                        ++s_ui17Cnt; // FIX-UI17
                        ps2xSafeLog("[ui17] name=%d icon=%.0f y=%.0f-%.0f\n", ui17On ? 1 : 0, ui17X0, ui17Y0, ui17Y1); // FIX-UI17
                    } // FIX-UI17
                } // FIX-UI17
            } // FIX-UI17
            if (s_ui9Latch) // FIX-UI9 latch: on by raw detection, off after 30 frames without any tag-17 batch
            {
                static bool s_ui9Lsel = false; // FIX-UI9
                static int s_ui9Idle = 0; // FIX-UI9
                static const bool s_ui10Dump = []{ const char *e = std::getenv("PS2X_UI_AUTODUMP"); return !(e && e[0] == '0'); }(); // FIX-UI10
                static int s_ui10Cnt = 0; // FIX-UI10
                if (s_ui10Dump && ui9Any17 && s_ui9Idle >= 30) { s_ui10Cnt = 3; ps2xSafeLog("[ui10] autodump tag17 start\n"); } // FIX-UI10
                if (s_ui10Dump && s_ui10Cnt > 0) { g_rd2dDumpReq.store(true); --s_ui10Cnt; } // FIX-UI10
                if (ui9Any17) s_ui9Idle = 0; else if (s_ui9Idle < 1000000) ++s_ui9Idle; // FIX-UI9
                if (ui8Lsel) s_ui9Lsel = true; // FIX-UI9
                else if (s_ui9Idle >= 30) s_ui9Lsel = false; // FIX-UI9
                ui8Lsel = s_ui9Lsel; // FIX-UI9
            }
            if (s_ui12Hook) // FIX-UI12
            { // FIX-UI12
                static uint32_t s_ui12Last = 0; // FIX-UI12
                static int s_ui12Hold = 0; // FIX-UI12
                const uint32_t t12 = g_ps2xLselTick.load(std::memory_order_relaxed); // FIX-UI12
                if (t12 != s_ui12Last) { s_ui12Last = t12; s_ui12Hold = 6; } // FIX-UI12
                else if (s_ui12Hold > 0) --s_ui12Hold; // FIX-UI12
                ui8Lsel = (s_ui12Hold > 0); // FIX-UI12
            } // FIX-UI12
            {
                static bool s_p8L = false, s_p8M = false, s_p8H = false; // FIX-UI8
                if (ui8Lsel != s_p8L || ui8Morph != s_p8M || ui8Hud != s_p8H) // FIX-UI8
                {
                    s_p8L = ui8Lsel; s_p8M = ui8Morph; s_p8H = ui8Hud; // FIX-UI8
                    ps2xSafeLog("[ui8] lsel=%d morph=%d hud=%d\n", ui8Lsel ? 1 : 0, ui8Morph ? 1 : 0, ui8Hud ? 1 : 0); // FIX-UI8
                }
            }
            bool layoutSunStep1 = false, layoutSunStep2 = false; // FIX-SUN4
            float layoutSunRect[4]{}; // FIX-SUN4
            for (Rd2DBatch &b : g_rdGpu.local2dBatches)
            {
                if (ps2xRdHasDisplayFbp() && !ps2xRdIsDisplayFbp(static_cast<uint32_t>(b.frame & 0x1FFull))) // FIX-T183
                    continue;
                float tvBx0 = 0.0f, tvBy0 = 0.0f, tvBx1 = 0.0f, tvBy1 = 0.0f; // FIX-TV
                if (rdTvFxOn() && rdIsNonFullE00Batch(b, g_rdGpu.local2dScratch, fbW, fbH, true, tvBx0, tvBy0, tvBx1, tvBy1))
                {
                    if (b.scissor != 0ull)
                    {
                        const float n1 = std::max(0.0f, std::min(2047.0f, fbW - 1.0f));
                        b.scissor = (b.scissor & ~(0x7FFull | (0x7FFull << 16))) | (static_cast<uint64_t>(n1) << 16);
                    }
                    continue;
                }
                float minX, maxX, minY, maxY;
                if (!batchBounds(b, minX, maxX, minY, maxY))
                    continue;
                const float bw = maxX - minX; // FIX-RD64
                const float bh = maxY - minY; // FIX-RD64
                const float cx = 0.5f * (minX + maxX);
                const float dc = cx - 0.5f * fbW; // FIX-RD64
                const bool sunTextured = ((b.prim >> 4) & 1ull) != 0ull; // FIX-SUN4
                const bool sunAbe = ((b.prim >> 6) & 1ull) != 0ull; // FIX-SUN4
                bool isSunItem = false; // FIX-SUN4
                if (!sunTextured) // FIX-SUN4: detect sun mask steps 1 & 2
                {
                    if ((b.test & 0x7300Full) == 0x31001ull && bw <= 96.0f && bh <= 96.0f &&
                        g_rdGpu.local2dScratch[b.first].rgba[3] == 0u)
                    {
                        layoutSunStep1 = true;
                        layoutSunStep2 = false;
                        layoutSunRect[0] = minX; layoutSunRect[1] = minY;
                        layoutSunRect[2] = maxX; layoutSunRect[3] = maxY;
                        isSunItem = true;
                    }
                    else if (layoutSunStep1 && (b.test & 0x7300Full) == 0x51001ull &&
                             std::fabs(minX - layoutSunRect[0]) < 2.0f && std::fabs(minY - layoutSunRect[1]) < 2.0f &&
                             std::fabs(maxX - layoutSunRect[2]) < 2.0f && std::fabs(maxY - layoutSunRect[3]) < 2.0f &&
                             g_rdGpu.local2dScratch[b.first].rgba[3] >= 128u)
                    {
                        layoutSunStep2 = true;
                        isSunItem = true;
                    }
                    else if (layoutSunStep2 && sunAbe && (b.alpha & 0xFFull) == 0x01ull && b.test == 0x31001ull &&
                             minX <= 1.0f && maxX >= fbW - 1.0f && bh >= 0.9f * fbH) // FIX-SUN5: closing full-screen sprite ends sun state
                    {
                        layoutSunStep1 = false;
                        layoutSunStep2 = false;
                    }
                }
                else if (layoutSunStep2 && sunAbe && (b.alpha & 0xFFull) == 0x58ull &&
                         ((b.alpha >> 32) & 0xFFull) == 128ull && b.test == 0x33001ull) // FIX-SUN5: flare sprites only when TEST == 0x33001
                {
                    isSunItem = true;
                }
                static const bool s_uiLayout = []{ const char *e = std::getenv("PS2X_UI_LAYOUT"); return !(e && e[0] == '0'); }(); // FIX-UI5
                const uint32_t uiTag = static_cast<uint32_t>((b.prim >> 48) & 0xFFull);
                static const bool s_ui19Inset = []{ const char *e = std::getenv("PS2X_UI_EDGEINSET"); return !(e && e[0] == '0'); }(); // FIX-UI19: half-texel UV inset on UI sprites
                if (s_ui19Inset && uiTag >= 1u && uiTag <= 35u && ((b.prim >> 4) & 1ull) != 0ull && // FIX-UI19
                    b.count >= 3u && b.count <= 6u && !isSunItem && !ps2xRdIsFbFeedback(b.texSerial)) // FIX-UI19
                { // FIX-UI19
                    for (uint32_t axis = 0u; axis < 2u; ++axis) // FIX-UI19
                    { // FIX-UI19
                        const uint32_t tl = static_cast<uint32_t>((b.tex0 >> (axis == 0u ? 26 : 30)) & 0xFull); // FIX-UI19
                        const float size = static_cast<float>(1u << std::min<uint32_t>(tl, 10u)); // FIX-UI19: same cap as the uv normalisation
                        float lo = g_rdGpu.local2dScratch[b.first].uv[axis], hi = lo; // FIX-UI19
                        for (uint32_t k = 1u; k < b.count; ++k) // FIX-UI19
                        { // FIX-UI19
                            lo = std::min(lo, g_rdGpu.local2dScratch[b.first + k].uv[axis]); // FIX-UI19
                            hi = std::max(hi, g_rdGpu.local2dScratch[b.first + k].uv[axis]); // FIX-UI19
                        } // FIX-UI19
                        if ((hi - lo) * size <= 2.0f) // FIX-UI19: 2 texels or less, leave the axis alone
                            continue; // FIX-UI19
                        const float cLo = lo + 0.5f / size, cHi = hi - 0.5f / size; // FIX-UI19
                        for (uint32_t k = 0u; k < b.count; ++k) // FIX-UI19
                        { // FIX-UI19
                            float &t = g_rdGpu.local2dScratch[b.first + k].uv[axis]; // FIX-UI19
                            t = std::max(cLo, std::min(t, cHi)); // FIX-UI19
                        } // FIX-UI19
                    } // FIX-UI19
                } // FIX-UI19
                if (snowFrame && b.count % 6u == 0u && isFlakeBatch(b)) // FIX-SNOW1: any uiTag; before the full-screen test and the anchoring below
                {
                    bool allFlakes = true;
                    for (uint32_t k = 0u; k < b.count && allFlakes; k += 6u)
                        allFlakes = isFlakeQuad(static_cast<size_t>(b.first) + k);
                    if (allFlakes)
                    {
                        for (uint32_t k = 0u; k < b.count; k += 6u)
                        {
                            RdVert *v = &g_rdGpu.local2dScratch[static_cast<size_t>(b.first) + k];
                            float x0 = v[0].pos[0], x1 = x0;
                            for (int j = 1; j < 6; ++j)
                            {
                                x0 = std::min(x0, v[j].pos[0]); x1 = std::max(x1, v[j].pos[0]);
                            }
                            const float qc = 0.5f * (x0 + x1);
                            for (int j = 0; j < 6; ++j)
                                v[j].pos[0] = qc + (v[j].pos[0] - qc) * scaleToShader;
                        }
                        if (b.scissor != 0ull)
                        {
                            const float n1 = std::max(0.0f, std::min(2047.0f, fbW - 1.0f));
                            b.scissor = (b.scissor & ~(0x7FFull | (0x7FFull << 16))) | (static_cast<uint64_t>(n1) << 16);
                        }
                        continue;
                    }
                }
                if (s_uiLayout && uiTag != 0u) // FIX-UI5
                {
                    if (minX <= 1.0f && maxX >= fbW - 1.0f && bh >= 0.9f * fbH)
                        continue; // full-screen fade/fill stretches
                    const uint32_t q = uiTag - 1u;
                    const float c = 0.5f * fbW;
                    static const bool s_shopWide = []{ const char *e = std::getenv("PS2X_SHOP_WIDE"); return !(e && e[0] == '0'); }(); // FIX-T120
                    static const bool s_uiWide = []{ const char *e = std::getenv("PS2X_UI_WIDE"); return !(e && e[0] == '0'); }(); // FIX-T124
                    if (s_shopWide && scaleToShader < 0.999f && uiTag == 26u && // FIX-T120b: shop backdrop strip spans full width
                        ((b.prim >> 4) & 1ull) != 0ull && minX <= 1.0f && maxX >= fbW - 1.0f)
                    {
                        if (b.scissor != 0ull)
                        {
                            const float n1 = std::max(0.0f, std::min(2047.0f, fbW - 1.0f));
                            b.scissor = (b.scissor & ~(0x7FFull | (0x7FFull << 16))) | (static_cast<uint64_t>(n1) << 16);
                        }
                        continue;
                    }
                    int anchor = 0; // 0 centre (menus, text, everything else), 1 left, 2 right
                    if (!isSunItem) // FIX-SUN4: world-positioned sun/flare/mask keep centre scaling, never edge-anchored
                    {
                        static const bool s_ui15CoinRow = []{ const char *e = std::getenv("PS2X_UI_COINROW"); return !(e && e[0] == '0'); }(); // FIX-UI15: coin counter ones digit (num3, from 1000 coins) sits ~66 px from centre; keep the top row together
                        const float ui15Win = (s_ui15CoinRow && maxY < 0.3f * fbH) ? 0.15f : 0.1f; // FIX-UI15
                        if (q == 11u) anchor = 1;                     // health cookies
                        else if (q == 10u) anchor = 2;                // gadget ring
                        else if (q == 5u && !(bw >= 0.8f * fbW) && !(dc >= -ui15Win * fbW && dc <= ui15Win * fbW)) // FIX-UI15
                            anchor = (cx < c) ? 1 : 2;                // mixed HUD layer
                        static const bool s_ui8Morph = []{ const char *e = std::getenv("PS2X_UI_MORPHCENTER"); return !(e && e[0] == '0'); }(); // FIX-UI8
                        static const bool s_ui8CarHud = []{ const char *e = std::getenv("PS2X_UI_CARHUD"); return !(e && e[0] == '0'); }(); // FIX-UI8
                        if (s_ui8Morph && ui8Morph && uiTag == 6u) anchor = 0; // FIX-UI8
                        if (s_ui8CarHud && ui8Hud && uiTag == 26u && !(bw >= 0.8f * fbW) && !(dc >= -0.1f * fbW && dc <= 0.1f * fbW)) // FIX-UI8
                            anchor = (cx < c) ? 1 : 2; // FIX-UI8
                        if (s_ui17Name && ui17On && (uiTag == 9u || uiTag == 255u)) // FIX-UI17: caught-monkey name row stays with its icon on the left edge
                        { // FIX-UI17
                            const float cyc = 0.5f * (minY + maxY); // FIX-UI17
                            if (cyc >= ui17Y0 - 4.0f && cyc <= ui17Y1 + 4.0f && minX >= ui17X0 - 4.0f && cx < 0.7f * fbW) // FIX-UI17
                                anchor = 1; // FIX-UI17
                        } // FIX-UI17
                    }
                    static const bool s_lselWide = []{ const char *e = std::getenv("PS2X_LSEL_WIDE"); return !(e && e[0] == '0'); }(); // FIX-LSEL1
                    float lselOffset = 0.0f; // FIX-LSEL3
                    bool isLselBand = false; // FIX-LSEL3
                    static const bool s_ui14Sun = []{ const char *e = std::getenv("PS2X_UI_LSELSUN"); return !(e && e[0] == '0'); }(); // FIX-UI14
                    static const bool s_ui13Size = []{ const char *e = std::getenv("PS2X_UI_LSELSIZE"); return !(e && e[0] == '0'); }(); // FIX-UI13
                    static const bool s_ui9BarTbp = []{ const char *e = std::getenv("PS2X_UI_BARTBP"); return !(e && e[0] == '0'); }(); // FIX-UI9
                    static const bool s_ui8LselScope = []{ const char *e = std::getenv("PS2X_UI_LSELSCOPE"); return (e && e[0] == '1'); }(); // FIX-UI8 // FIX-UI11 default off
                    static const bool s_ui8ArrowY = []{ const char *e = std::getenv("PS2X_UI_ARROWY"); return !(e && e[0] == '0'); }(); // FIX-UI8
                    if (s_lselWide && uiTag == 17u && !isSunItem && (s_ui12Hook ? ui8Lsel : (!s_ui8LselScope || ui8Lsel))) // FIX-LSEL3 // FIX-SUN4 // FIX-UI8 // FIX-UI12
                    {
                        const float areaPx = std::min(w, h * 16.0f / 9.0f);
                        const float halfFb = 0.5f * fbW * areaPx / w;
                        const float d = std::max(0.0f, halfFb / scaleToShader - 0.5f * fbW);
                        const float dS = std::max(0.0f, 0.5f * fbW / scaleToShader - 0.5f * fbW);
                        const bool textured = ((b.prim >> 4) & 1) != 0; // FIX-LSEL4
                        const uint32_t tbp = static_cast<uint32_t>(b.tex0 & 0x3FFFull); // FIX-LSEL4
                        const bool ui13 = s_ui12Hook && s_ui13Size; // FIX-UI13
                        if ((ui13 && s_ui14Sun) ? (cx > 330.0f && minY < 150.0f) : ((textured && tbp == 0x3ec0u && minY < 200.0f) || (cx > 330.0f && minY < 150.0f && maxY < 210.0f))) // a) "Level Complete" band // FIX-LSEL4 // FIX-UI14
                        {
                            lselOffset = dS;
                            isLselBand = true;
                        }
                        else if (minY >= 372.0f && (ui13 || !s_ui9BarTbp || (textured && (tbp == 0x2d20u || tbp == 0x2d60u || tbp == 0x2dc0u)))) // b) bottom bars // FIX-UI9
                        {
                            lselOffset = (cx < 200.0f) ? -d : d;
                        }
                        else if (minY >= 200.0f && minY <= 245.0f && maxY <= 275.0f) // c) counter / best-time row
                        {
                            lselOffset = (cx < 256.0f) ? -d : d;
                        }
                        else if (textured && (ui13 ? (bw >= 17.0f && bw <= 27.0f && bh >= 29.0f && bh <= 40.0f) : (tbp == 0x2e00u)) && minY >= (s_ui8ArrowY ? 230.0f : 255.0f) && minY <= (s_ui8ArrowY ? 340.0f : 300.0f)) // d) arrows // FIX-LSEL4 // FIX-UI8
                        {
                            lselOffset = (cx < 256.0f) ? -d : d;
                        }
                        if (ui13 && !isLselBand && cx > 280.0f && minY < 160.0f) // PROBE-UI14 // FIX-UI14
                        {
                            static int s_ui14Cnt = 0; // PROBE-UI14 // FIX-UI14
                            if (s_ui14Cnt < 60) // PROBE-UI14 // FIX-UI14
                            {
                                ++s_ui14Cnt; // PROBE-UI14 // FIX-UI14
                                ps2xSafeLog("[ui14] miss tbp=%x bb=%.0f,%.0f-%.0f,%.0f tex=%d off=%.1f\n", tbp, minX, minY, maxX, maxY, textured ? 1 : 0, lselOffset); // PROBE-UI14 // FIX-UI14
                            }
                        }
                    }
                    static const bool s_ui16Slide = []{ const char *e = std::getenv("PS2X_UI_SLIDEOUT"); return !(e && e[0] == '0'); }(); // FIX-UI16
                    if (s_ui16Slide && s_ui12Hook && uiTag == 17u && !ui8Lsel && !isSunItem && anchor == 0 && scaleToShader < 0.999f && bw > 1.0f) // FIX-UI16
                    { // FIX-UI16: words parked just off the game picture would show in the wider window; push them
                      // FIX-UI16: out further, continuously while they cross the old edge, so fully out stays fully out.
                        const float outR = maxX - fbW; // FIX-UI16
                        const float outL = -minX; // FIX-UI16
                        const float push = 0.5f * fbW / scaleToShader - 0.5f * fbW + 2.0f; // FIX-UI16: game pixels, old edge to window edge
                        if (outR > 0.0f && outL <= 0.0f) lselOffset = push * std::min(1.0f, outR / bw); // FIX-UI16
                        else if (outL > 0.0f && outR <= 0.0f) lselOffset = -push * std::min(1.0f, outL / bw); // FIX-UI16
                        if (lselOffset != 0.0f) // FIX-UI16
                        {
                            static int s_ui16Cnt = 0; // FIX-UI16
                            if (s_ui16Cnt < 40) // FIX-UI16
                            {
                                ++s_ui16Cnt; // FIX-UI16
                                ps2xSafeLog("[ui16] bb=%.0f,%.0f-%.0f,%.0f off=%.1f\n", minX, minY, maxX, maxY, lselOffset); // FIX-UI16
                            } // FIX-UI16
                        } // FIX-UI16
                    } // FIX-UI16
                    const auto mapX = [&](float v) -> float {
                        if (anchor == 1) return m + v * scaleToShader;
                        if (anchor == 2) return fbW - m - (fbW - v) * scaleToShader;
                        return c + (v - c) * scaleToShader;
                    };
                    static const bool s_cutinStretch = []{ const char *e = std::getenv("PS2X_RD_CUTIN_STRETCH"); return !(e && e[0] == '0'); }(); // FIX-T217
                    bool t217L = false, t217R = false; // FIX-T217
                    if (s_cutinStretch && uiTag == 21u && scaleToShader < 0.999f && b.count > 0u && !isSunItem) // FIX-T217
                    {
                        const bool t217Tex = ((b.prim >> 4) & 1ull) != 0ull; // FIX-T217
                        const uint8_t *t217c = g_rdGpu.local2dScratch[b.first].rgba; // FIX-T217
                        const bool t217Black = t217Tex ? (!ps2xRdIsFbFeedback(b.texSerial) && ps2xRdIsUniformBlackTex(b.texSerial))
                                                       : (t217c[0] == 0u && t217c[1] == 0u && t217c[2] == 0u); // FIX-T217
                        if (t217Black && (maxX - minX) >= 300.0f) // FIX-T217b: wide tiles only (not the ~103 wide jagged join tile)
                        {
                            t217L = minX <= 1.5f && maxX > 0.0f; // FIX-T217b: edge at or past the 4:3 left edge
                            t217R = maxX >= fbW - 1.5f && minX < fbW; // FIX-T217b
                        }
                    }
                    static const bool s_ui18Live = []{ const char *e = std::getenv("PS2X_UI_LIVELINE"); return !(e && e[0] == '0'); }(); // FIX-UI18: results screen line under LIVE spans the window
                    bool live18L = false, live18R = false, live18Glint = false; // FIX-UI18
                    if (s_ui18Live && uiTag == 19u && anchor == 0 && !isSunItem && scaleToShader < 0.999f && b.count > 0u && // FIX-UI18
                        std::fabs(bh - 40.0f) <= 2.0f && (std::fabs(minY - 24.0f) <= 2.0f || std::fabs(minY - 28.0f) <= 2.0f)) // FIX-UI18
                    { // FIX-UI18
                        const bool live18Add = (b.alpha & 0xFFull) == 0x58ull; // FIX-UI18
                        live18L = !live18Add && minX <= 1.5f && std::fabs(maxX - 312.0f) <= 4.0f; // FIX-UI18
                        live18R = !live18Add && maxX >= fbW - 2.5f && std::fabs(minX - 376.0f) <= 4.0f; // FIX-UI18
                        live18Glint = live18Add && std::fabs(minY - 24.0f) <= 2.0f; // FIX-UI18
                        if (live18L || live18R || live18Glint) // FIX-UI18
                        { // FIX-UI18
                            static int s_ui18Cnt = 0; // FIX-UI18
                            if (s_ui18Cnt < 20) // FIX-UI18
                            { // FIX-UI18
                                ++s_ui18Cnt; // FIX-UI18
                                ps2xSafeLog("[ui18] %s x=%.0f..%.0f y=%.0f..%.0f\n", live18L ? "L" : (live18R ? "R" : "glint"), minX, maxX, minY, maxY); // FIX-UI18
                            } // FIX-UI18
                        } // FIX-UI18
                    } // FIX-UI18
                    for (uint32_t k = 0u; k < b.count; ++k)
                    {
                        float &vx2 = g_rdGpu.local2dScratch[b.first + k].pos[0];
                        if (live18Glint) continue; // FIX-UI18: identity, the original width covers the whole window
                        if (t217L && std::fabs(vx2 - minX) < 0.01f) vx2 = 0.0f; // FIX-T217
                        else if (t217R && std::fabs(vx2 - maxX) < 0.01f) vx2 = fbW; // FIX-T217
                        else if (live18L && std::fabs(vx2 - minX) < 0.01f) vx2 = 0.0f; // FIX-UI18
                        else if (live18R && std::fabs(vx2 - maxX) < 0.01f) vx2 = fbW; // FIX-UI18
                        else vx2 = mapX(vx2 + lselOffset); // FIX-LSEL3
                    }
                    if (t217L || t217R || live18L || live18R || live18Glint) // FIX-T217 // FIX-UI18
                    {
                        if (b.scissor != 0ull) // FIX-T217: scissor spans whole frame so the stretched edge is not clipped
                        {
                            const float n1 = std::max(0.0f, std::min(2047.0f, fbW - 1.0f)); // FIX-T217
                            b.scissor = (b.scissor & ~(0x7FFull | (0x7FFull << 16))) | (static_cast<uint64_t>(n1) << 16); // FIX-T217
                        }
                        continue; // FIX-T217: skip per-item scissor mapping below
                    }
                    if (isSunItem && b.scissor != 0ull) // FIX-SUN5: sun/flare scissor spans whole widened view (x: 0..fbW-1, y unchanged)
                    {
                        const float n1 = std::max(0.0f, std::min(2047.0f, fbW - 1.0f));
                        b.scissor = (b.scissor & ~(0x7FFull | (0x7FFull << 16))) | (static_cast<uint64_t>(n1) << 16);
                    }
                    else if (anchor == 0 && b.scissor != 0ull) // keep off-frame items hidden
                    {
                        const float sx0 = static_cast<float>(b.scissor & 0x7FFull);
                        const float sx1 = static_cast<float>((b.scissor >> 16) & 0x7FFull);
                        float n0, n1;
                        const bool offGame = uiTag != 26u && (minX + lselOffset >= fbW - 0.5f || maxX + lselOffset <= 0.5f); // FIX-T125
                        if (s_lselWide && uiTag == 17u && isLselBand) // FIX-LSEL3: band scissor spans whole frame
                        {
                            n0 = 0.0f;
                            n1 = fbW - 1.0f;
                        }
                        else if (s_lselWide && uiTag == 17u && sx0 <= 1.0f && sx1 >= fbW - 2.0f) // FIX-LSEL1: level select shows up to 16:9 of its carousel
                        {
                            const float areaPx = std::min(w, h * 16.0f / 9.0f);
                            const float halfFb = 0.5f * fbW * areaPx / w;
                            n0 = std::floor(0.5f * fbW - halfFb);
                            n1 = std::ceil(0.5f * fbW + halfFb) - 1.0f;
                        }
                        else if (!offGame && ((uiTag == 26u) ? s_shopWide : s_uiWide) && scaleToShader < 0.999f && (sx1 - sx0) >= 0.85f * fbW) // FIX-T124: wide UI scissor spans 0..fbW-1
                        {
                            n0 = 0.0f;
                            n1 = fbW - 1.0f;
                        }
                        else
                        {
                            n0 = std::floor(mapX(sx0));
                            n1 = std::ceil(mapX(sx1 + 1.0f)) - 1.0f;
                        }
                        n0 = std::max(0.0f, std::min(2047.0f, n0));
                        n1 = std::max(0.0f, std::min(2047.0f, n1));
                        b.scissor = (b.scissor & ~(0x7FFull | (0x7FFull << 16))) |
                                    static_cast<uint64_t>(n0) | (static_cast<uint64_t>(n1) << 16);
                    }
                    else if (anchor != 0 && m > 0.0f && b.scissor != 0ull) // FIX-UI6: off-frame HUD stays hidden in the side margins
                    {
                        const float n0 = std::min(2047.0f, std::floor(m));
                        const float n1 = std::max(n0, std::min(2047.0f, std::ceil(fbW - m) - 1.0f));
                        b.scissor = (b.scissor & ~(0x7FFull | (0x7FFull << 16))) |
                                    static_cast<uint64_t>(n0) | (static_cast<uint64_t>(n1) << 16);
                    }
                    continue;
                }
                static const bool s_fxStretch = []{ const char *e = std::getenv("PS2X_FX_STRETCH"); return !(e && e[0] == '0'); }(); // FIX-TR3
                if (!isSunItem && s_fxStretch && uiTag == 0u && ((b.prim >> 4) & 1ull) == 0ull) continue; // FIX-TR3 untextured effects stretch // FIX-SUN4
                const bool isWide = (bw >= 0.8f * fbW); // FIX-RD64
                if (!isSunItem && isWide && (bh >= 0.9f * fbH || (!menuFrame && !s_hudCenter))) // FIX-RD64 / FIX-RD65 // FIX-SUN4
                    continue; // full-width draw stretches to full window
                if (isSunItem || menuFrame || (s_hudCenter && (isWide || (dc >= -0.1f * fbW && dc <= 0.1f * fbW)))) // FIX-RD64 / FIX-RD65 // FIX-SUN4
                {
                    for (uint32_t k = 0u; k < b.count; ++k)
                    {
                        float &vx2 = g_rdGpu.local2dScratch[b.first + k].pos[0];
                        vx2 = 0.5f * fbW + (vx2 - 0.5f * fbW) * scaleToShader;
                    }
                    if (isSunItem && b.scissor != 0ull) // FIX-SUN5: sun/flare scissor spans whole widened view (x: 0..fbW-1, y unchanged)
                    {
                        const float n1 = std::max(0.0f, std::min(2047.0f, fbW - 1.0f));
                        b.scissor = (b.scissor & ~(0x7FFull | (0x7FFull << 16))) | (static_cast<uint64_t>(n1) << 16);
                    }
                }
                else if (cx < 0.5f * fbW)
                {
                    for (uint32_t k = 0u; k < b.count; ++k)
                    {
                        float &vx2 = g_rdGpu.local2dScratch[b.first + k].pos[0]; // FIX-R8
                        vx2 = m + vx2 * scaleToShader; // FIX-R8
                    }
                }
                else
                {
                    for (uint32_t k = 0u; k < b.count; ++k)
                    {
                        float &vx2 = g_rdGpu.local2dScratch[b.first + k].pos[0];
                        vx2 = fbW - m - (fbW - vx2) * scaleToShader; // FIX-R8
                    }
                }
            }
        }
        g_rdGpu.everUploaded = true;
        g_rdGpu.gpu2dVertCount = g_rdGpu.local2dScratch.size();
        uploadRdVbo(g_rdGpu.vao2d, g_rdGpu.vbo2d, g_rdGpu.vbo2dCapVerts, g_rdGpu.local2dScratch);
    }

    static const bool s_draw2d = []{ const char *e = std::getenv("PS2X_RD_2D"); return !(e && e[0] == '0'); }(); // FEAT-RD9
    const bool hasDrawable3d = usedNewComposition ? (candDrawable3d > 0u) : (g_rdGpu.prevDrawn3dCount > 0u); // FEAT-RD34
    const bool hasDrawable2d = (s_draw2d && g_rdGpu.gpu2dVertCount > 0 && g_rdGpu.vao2d != 0 && !g_rdGpu.local2dBatches.empty()); // FEAT-RD34
    if (!g_rdGpu.shaderReady || (!hasDrawable3d && !hasDrawable2d)) // FEAT-RD34(c): never call the clear without drawing something // RDG1
    {
        ++g_rdGpu.drawsEmpty;
        if (g_rdGpu.lastEmptyReason == 1) ++g_rdGpu.drawsEmptySempty;
        else if (g_rdGpu.lastEmptyReason == 2) ++g_rdGpu.drawsEmptyMissing;
        else if (g_rdGpu.lastEmptyReason == 3) ++g_rdGpu.drawsEmptyOverwritten;
        else if (g_rdGpu.lastEmptyReason == 4) ++g_rdGpu.drawsEmptySkipped;
        else ++g_rdGpu.drawsEmptySempty;
        s_v3nLast3dSeq = g_rdGpu.last3dSeq; // PROBE-V3N
        s_v3nLast2dSeq = g_rdGpu.last2dSeq; // PROBE-V3N
        s_v3nLastFlags = (1u << 2);         // PROBE-V3N
        s_v3oLastChosen2d = chosen2dIdx;    // PROBE-V3O
        s_v3oLastCoverFail = coverFail;     // PROBE-V3O
        if (t1TransLogOn()) // PROBE-T1
        {
            uint32_t uf = 0u, ua = 0u;
            t1CountUsedFades(g_rdGpu.local2dBatches, g_rdGpu.local2dScratch, uf, ua);
            const uint32_t age2d = (s_t1Used2dPubPresent > 0u && t1Present >= s_t1Used2dPubPresent) ? (t1Present - s_t1Used2dPubPresent) : 0u;
            t1LogCompAndHold(t1Present, v3nNew3d, v3nNew2d, chosen2dIdx >= 0 ? chosen2dIdx : s_t1LastChosen2d, coverFail, !usedNewComposition && g_rdGpu.hasCompleteComposition, g_rd2dSeq, g_rdGpu.last2dSeq, static_cast<uint32_t>(g_rdGpu.local2dBatches.size()), uf, ua, age2d);
        }
        if (s_tvRunActive) // FIX-TV
        {
            ++s_tvSnapMissCount;
            if (s_tvSnapMissCount >= 10u)
                rdReleaseTvRun();
        }
        return ps2xRdTakeoverOn();
    }

    rdgfx::flushBatch(); // RDG1
    if (!texTicked) // FIX-MEM1
    { // FIX-MEM1
        texTicked = true; // FIX-MEM1
        ps2xRdTexTickFrame(); // FEAT-RD3 // FIX-MEM1
    } // FIX-MEM1

    int rw = 0, rh = 0;
    rdgfx::getBackbufferSize(rw, rh); // RDG1
    int sw = 0, sh = 0; // FIX-RDG3D
    rdgfx::getWindowSize(sw, sh); // FIX-RDG3D
    const float scaleX = (sw > 0) ? (static_cast<float>(rw) / static_cast<float>(sw)) : 1.0f;
    const float scaleY = (sh > 0) ? (static_cast<float>(rh) / static_cast<float>(sh)) : 1.0f;
    const int vx = static_cast<int>(x * scaleX);
    const int vy = static_cast<int>((static_cast<float>(sh) - y - h) * scaleY);
    const int vw = static_cast<int>(w * scaleX);
    const int vh = static_cast<int>(h * scaleY);
    const bool boxClipped = (vw < rw || vh < rh); // FIX-R7
    const float fg10AspectK = (g_rdAspectK > 1.0f) ? g_rdAspectK : 1.0f; // FEAT-FG10
    const bool tvFxOn = rdTvFxOn(); // FIX-TV
#if defined(PS2X_HAS_SDL3)
    if (rdgfx_vk::active())
    {
        rdgfx_vk::setTvSnapCapture(usedNewComposition); // FIX-TV
        if (tvFxOn)
        {
            uint32_t snapId = 0u;
            int snapW = 0, snapH = 0;
            if (rdgfx_vk::getTvSnapTex(snapId, snapW, snapH))
            {
                if (s_tvSnapTexId != snapId)
                {
                    if (s_tvSnapTexId != 0u)
                        g_rdc.invalidateTex(s_tvSnapTexId);
                    s_tvSnapTexId = snapId;
                    g_rdc.invalidateTex(s_tvSnapTexId);
                }
                s_tvSnapW = snapW;
                s_tvSnapH = snapH;
                s_tvSnapFilled = true;
            }
        }
    }
#endif
    { // FIX-TV
        float tvSnapBx0 = 0.0f, tvSnapBy0 = 0.0f, tvSnapBx1 = 0.0f, tvSnapBy1 = 0.0f;
        const bool isTvCompThisFrame = tvFxOn && usedNewComposition &&
                                       rdFindNonFullE00Batch(g_rdGpu.local2dBatches, g_rdGpu.local2dScratch,
                                                             fbW, fbH, true,
                                                             tvSnapBx0, tvSnapBy0, tvSnapBx1, tvSnapBy1);
        if (isTvCompThisFrame)
        {
            s_tvRunActive = true;
            s_tvSnapMissCount = 0u;
        }
        else if (s_tvRunActive)
        {
            ++s_tvSnapMissCount;
            if (s_tvSnapMissCount >= 10u)
                rdReleaseTvRun();
        }
    }
    const Fg10DrawCache &fg10ReadCache = s_fg10Caches[s_fg10ReadIdx]; // FIX-FG10c
    Fg10DrawCache &fg10RecCache = s_fg10Caches[s_fg10ReadIdx ^ 1u]; // FIX-FG10c
    bool fg10bSlotsMatch = true; // FIX-FG10b
    bool fg10bAnyPending = false; // FIX-FG10b
    for (size_t i = 0; i < kRdSlotCount; ++i) // FIX-FG10b
    {
        if (fg10ReadCache.slotSeq[i] != g_rdGpu.slots[i].seq)
            fg10bSlotsMatch = false;
        if (pendingUpload[i])
            fg10bAnyPending = true;
    }
    const bool fg10bNoCache = !fg10ReadCache.valid; // FIX-FG10b
    const bool fg10bNewGen = !fg10bNoCache && (fg10ReadCache.gen3d != g_rdGpu.last3dSeq); // FIX-FG10b
    const bool fg10bSeq2d = !fg10bNoCache && (fg10ReadCache.gen2d != g_rdGpu.last2dSeq); // FIX-FG10b
    const bool fg10bSize = !fg10bNoCache && (fg10ReadCache.rw != rw || fg10ReadCache.rh != rh ||
        fg10ReadCache.vx != vx || fg10ReadCache.vy != vy || fg10ReadCache.vw != vw || fg10ReadCache.vh != vh); // FIX-FG10b
    const bool fg10bFlip = !fg10bNoCache && (std::memcmp(fg10ReadCache.flip, g_rdGpu.flip, sizeof(g_rdGpu.flip)) != 0 ||
        fg10ReadCache.aspectK != fg10AspectK); // FIX-FG10b
    const bool fg10bSlotsChanged = !fg10bNoCache && !fg10bSlotsMatch; // FIX-FG10b
    const bool fg10Replay = fg10ExtraReq && !needRealign && !g_rdGpu.drawBatches.empty() && // FEAT-FG10
        g_rdGpu.hasCompleteComposition && !fg10bNoCache && !fg10bNewGen && !fg10bSeq2d &&
        !fg10bSize && !fg10bFlip && fg10bSlotsMatch && !fg10bAnyPending; // FIX-FG10b
    const bool fg10Record = s_rdInterpOn && (s_fg4Rate >= 2u) && !s_fg10PrevOverrunSkipped &&
        !fg10ExtraReq && !fg10Replay && !g_rdGpu.drawBatches.empty() && g_rdGpu.hasCompleteComposition; // FEAT-FG10 // FIX-FG10c
    if (s_rdInterpOn) // FIX-FG10b
    {
        static uint32_t s_fg10bNoCache = 0u, s_fg10bNewGen = 0u, s_fg10bSeq2d = 0u, s_fg10bSize = 0u;
        static uint32_t s_fg10bFlip = 0u, s_fg10bSlotsChanged = 0u, s_fg10bPending = 0u, s_fg10bOther = 0u, s_fg10bHit = 0u;
        static std::chrono::steady_clock::time_point s_fg10bSecStart{};
        if (fg10ExtraReq)
        {
            s_fg10bLastExtraReplayed = fg10Replay;
            if (fg10Replay) ++s_fg10bHit;
            else if (fg10bNoCache) ++s_fg10bNoCache;
            else if (fg10bNewGen) ++s_fg10bNewGen;
            else if (fg10bSeq2d) ++s_fg10bSeq2d;
            else if (fg10bSize) ++s_fg10bSize;
            else if (fg10bFlip) ++s_fg10bFlip;
            else if (fg10bSlotsChanged) ++s_fg10bSlotsChanged;
            else if (fg10bAnyPending) ++s_fg10bPending;
            else ++s_fg10bOther;
        }
        const auto nowFg10b = std::chrono::steady_clock::now();
        if (s_fg10bSecStart.time_since_epoch().count() == 0)
            s_fg10bSecStart = nowFg10b;
        else if (nowFg10b - s_fg10bSecStart >= std::chrono::seconds(1))
        {
            ps2xSafeLog("[fg10b] reject: noCache=%u newGen=%u seq2d=%u size=%u flip=%u slotsChanged=%u pending=%u other=%u hit=%u\n",
                        s_fg10bNoCache, s_fg10bNewGen, s_fg10bSeq2d, s_fg10bSize, s_fg10bFlip,
                        s_fg10bSlotsChanged, s_fg10bPending, s_fg10bOther, s_fg10bHit);
            s_fg10bNoCache = s_fg10bNewGen = s_fg10bSeq2d = s_fg10bSize = s_fg10bFlip = 0u;
            s_fg10bSlotsChanged = s_fg10bPending = s_fg10bOther = s_fg10bHit = 0u;
            s_fg10bSecStart = nowFg10b;
        }
    }
    if (drawProfOn && fg10ExtraReq) // FEAT-FG10
    {
        if (fg10Replay)
            ++g_fg5Prof.fg10ExtraReplay;
        else
            ++g_fg5Prof.fg10ExtraFull;
    }
    if (s_fg10InterpCheckOn && fg10ExtraReq && std::fabs(s_fg3T - 1.0f) < 1e-6f) // FEAT-FG10
    {
        uint32_t posMismatch = 0u;
        for (size_t idx = 0; idx < kRdSlotCount; ++idx)
        {
            if (g_rdGpu.slots[idx].seq == 0u || s_fg3BaseVerts[idx].empty())
                continue;
            const std::vector<RdVert> &pv = g_rdGpu.pendingVerts[idx];
            const std::vector<RdVert> &bv = s_fg3BaseVerts[idx];
            if (pv.size() != bv.size())
            {
                posMismatch += static_cast<uint32_t>(bv.size());
                continue;
            }
            for (size_t vi = 0; vi < bv.size(); ++vi)
            {
                if (pv[vi].pos[0] != bv[vi].pos[0] || pv[vi].pos[1] != bv[vi].pos[1] ||
                    pv[vi].pos[2] != bv[vi].pos[2] || pv[vi].pos[3] != bv[vi].pos[3])
                    ++posMismatch;
            }
        }
        ps2xSafeLog("[fg10] posMismatch=%u\n", posMismatch);
    }

    rdgfx::setViewport(vx, vy, vw, vh); // RDG1
    // FEAT-RD34b: force known GL state (raylib/ImGui may have changed it since our last frame)
    if (boxClipped) // FIX-R7
    {
        rdgfx::setScissorTest(true);
        rdgfx::setScissorRect(vx, vy, vw, vh);
    }
    else
        rdgfx::setScissorTest(false); // RDG1
    rdgfx::setColorMask(true, true, true, true); // RDG1
    g_rdMaskCur = 15;
    rdgfx::setDepthMask(true); // RDG1
    rdgfx::setBlendAlpha(); // RDG1
    rdgfx::bindVertexArray(0u); // RDG1
    { // FEAT-RD9: clear box alpha to 0 (colour untouched via mask)
        rdgfx::setScissorTest(true); // RDG1
        rdgfx::setScissorRect(vx, vy, vw, vh); // RDG1
        rdgfx::setColorMask(false, false, false, true); // RDG1
        rdgfx::clearScreenBuffers(0.0f, 0.0f, 0.0f, 0.0f); // RDG1
        rdgfx::setColorMask(true, true, true, true); // RDG1
        if (boxClipped) // FIX-R7
        {
            rdgfx::setScissorTest(true);
            rdgfx::setScissorRect(vx, vy, vw, vh);
        }
        else
            rdgfx::setScissorTest(false); // RDG1
    }
    rdgfx::setDepthTest(true); // RDG1
    g_rdc.reset(); g_rdc.calls = 0; g_rdc.depthTest = 1; g_rdc.depthMask = 1; // FEAT-RD15 // FEAT-RD34b
    rdgfx::setBackfaceCulling(false); // RDG1

    uint64_t unsupBlend = 0; // FEAT-RD2
    uint64_t approxAd = 0;   // FEAT-RD7
    uint64_t partialMask = 0; // FEAT-RD9
    static const bool s_2dDepth = []{ const char *e = std::getenv("PS2X_RD_2DZ"); return !(e && e[0] == '0'); }(); // FEAT-RD11
    uint64_t draws2dThisFrame = 0; // FEAT-RD8
    uint32_t drawn3dThisFrame = 0u; // FEAT-RD34
    bool palDrawnThisFrame = false; // FIX-RD86
    static const bool pauseBgOn = []() { const char *e = std::getenv("PS2X_PAUSE_BG"); return !e || !*e || e[0] != '0'; }(); // FIX-PA5
    bool pauseFrame = false; // FIX-PA5
    bool sceneSnapped = false; // FIX-PA5
    bool psunDumpB = false;         // DIAG-PSUN1
    uint32_t psunDumpLines = 0u;    // DIAG-PSUN1
    auto takeScene = [&]() { // FIX-PA5
        const int wantW = vw; // FIX-PA5
        const int wantH = static_cast<int>((static_cast<int64_t>(vh) * 512 + 224) / 448); // FIX-PA5
        ++psunRec.calls; // DIAG-PSUN1
        psunRec.wantW = wantW; psunRec.wantH = wantH; // DIAG-PSUN1
        bool psunCopied = false; // DIAG-PSUN1
        rdgfx::BackbufferCopyState copyState{}; // FIX-PA5
        rdgfx::beginBackbufferCopy(copyState); // FIX-PA5
        const bool willResize = (s_sceneTexId == 0u || s_sceneW != wantW || s_sceneH != wantH); // FIX-PA5
        if (willResize) // FIX-PA5
        { // FIX-PA5
            if (s_sceneTexId != 0u) // FIX-PA5
                g_rdc.invalidateTex(s_sceneTexId); // FIX-PA5
            s_sceneFilled = false; // FIX-PA5
        } // FIX-PA5
        if (rdgfx::copyBackbufferToTexture(copyState, s_sceneTexId, s_sceneFbo, s_sceneW, s_sceneH, // FIX-PA5
                                           wantW, wantH, vx, vy, vw, vh, vw, vh, false)) // FIX-PA5
        { // FIX-PA5
            if (willResize && s_sceneTexId != 0u) // FIX-PA5
                g_rdc.invalidateTex(s_sceneTexId); // FIX-PA5
            s_sceneFilled = true; // FIX-PA5
            sceneSnapped = true; // FIX-PA5
            psunCopied = true; // DIAG-PSUN1
        } // FIX-PA5
        else if (willResize && s_sceneTexId != 0u) // FIX-PA5
        { // FIX-PA5
            g_rdc.invalidateTex(s_sceneTexId); // FIX-PA5
        } // FIX-PA5
        rdgfx::endBackbufferCopy(copyState); // FIX-PA5
        if (psunOn && psunCopied && g_psun.entries < kPsunMaxEntries) // DIAG-PSUN1
            ps2xRdProbeTexSamples(s_sceneTexId, 1u, psunRec.frame);
        return psunCopied; // DIAG-PSUN1
    }; // FIX-PA5
    uint64_t ztested2dThisFrame = 0; // FEAT-RD11
    uint64_t zclears2dThisFrame = 0; // FEAT-RD20
    struct RdPassEnt { uint32_t fbp, xo, yo, sx0, sy0, sx1, sy1; float vox, voy; uint32_t n; }; // FEAT-RD22
    RdPassEnt passEnts[8]; // FEAT-RD22
    int passN = 0;         // FEAT-RD22
    static const bool s_passLog = []{ const char *e = std::getenv("PS2X_RD_PASSLOG"); return e && e[0] == '1'; }(); // FEAT-RD22
    static uint64_t s_scissorSkipped = 0; // FEAT-RD22
    static uint64_t s_noState3dTotal = 0, s_rtPass3dTotal = 0; // FEAT-RD23
    static uint32_t s_tailClearsDropped = 0u; // FEAT-RD36
    // PROBE-E5a: fade-quad probe
    static const bool s_fadeLog = []{
        extern void ps2xLoadConfig();
        ps2xLoadConfig();
        const char *e = std::getenv("PS2X_RD_FADELOG");
        return e && e[0] == '1';
    }();
    static uint32_t s_fadeDrawCall = 0;
    static std::chrono::steady_clock::time_point s_fadeSecStart{};
    static uint32_t s_fadeLinesSec = 0;
    static uint32_t s_fadeSpritesSec = 0;
    static uint32_t s_fadeCandidatesSec = 0;
    if (s_fadeLog)
    {
        ++s_fadeDrawCall;
        const auto nowFade = std::chrono::steady_clock::now();
        if (s_fadeSecStart.time_since_epoch().count() == 0)
        {
            s_fadeSecStart = nowFade;
        }
        else if (nowFade - s_fadeSecStart >= std::chrono::seconds(1))
        {
            ps2xSafeLog("[fadeq-sum] sprites=%u candidates=%u\n", s_fadeSpritesSec, s_fadeCandidatesSec);
            s_fadeSecStart = nowFade;
            s_fadeLinesSec = 0;
            s_fadeSpritesSec = 0;
            s_fadeCandidatesSec = 0;
        }
    }
    // PROBE-E5b: feedback / display buffer 2D batch probe
    static const bool s_fbLog = []{
        extern void ps2xLoadConfig();
        ps2xLoadConfig();
        const char *e = std::getenv("PS2X_RD_FBLOG");
        return e && e[0] == '1';
    }();
    static uint32_t s_fbDrawCall = 0;
    static std::chrono::steady_clock::time_point s_fbSecStart{};
    static uint32_t s_fbLinesSec = 0;
    static uint32_t s_prevAgeMin = 0u; // PROBE-E7b
    static uint32_t s_prevAgeMax = 0u; // PROBE-E7b
    static uint64_t s_prevAgeSum = 0ull; // PROBE-E7b
    static uint32_t s_prevAgeCount = 0u; // PROBE-E7b
    if (s_fbLog)
    {
        ++s_fbDrawCall;
        const auto nowFb = std::chrono::steady_clock::now();
        if (s_fbSecStart.time_since_epoch().count() == 0)
        {
            s_fbSecStart = nowFb;
        }
        else if (nowFb - s_fbSecStart >= std::chrono::seconds(1))
        {
            const double avgAge = (s_prevAgeCount > 0u) ? (static_cast<double>(s_prevAgeSum) / static_cast<double>(s_prevAgeCount)) : 0.0; // PROBE-E7b
            ps2xSafeLog("[prevage] min=%u avg=%.1f max=%u n=%u\n", // PROBE-E7b
                        s_prevAgeMin, avgAge, s_prevAgeMax, s_prevAgeCount); // PROBE-E7b
            s_prevAgeMin = 0u; // PROBE-E7b
            s_prevAgeMax = 0u; // PROBE-E7b
            s_prevAgeSum = 0ull; // PROBE-E7b
            s_prevAgeCount = 0u; // PROBE-E7b
            s_fbSecStart = nowFb;
            s_fbLinesSec = 0;
        }
    }
    // PROBE-E9a: hub panorama batch probe
    static const bool s_panoLog = []{
        extern void ps2xLoadConfig();
        ps2xLoadConfig();
        const char *e = std::getenv("PS2X_RD_PANOLOG");
        return e && e[0] == '1';
    }();
    static std::chrono::steady_clock::time_point s_panoSecStart{}; // PROBE-E9a
    static uint32_t s_panoLinesSec = 0; // PROBE-E9a
    static std::vector<std::tuple<uint32_t, uint64_t, uint64_t, uint32_t>> s_panoSeenThisSec; // PROBE-E9a
    if (s_panoLog) // PROBE-E9a
    {
        static bool s_panoShaderLogged = false;
        if (!s_panoShaderLogged)
        {
            s_panoShaderLogged = true;
            ps2xSafeLog("[pano-shader] if (!pass) discard;\n");
            ps2xSafeLog("[pano-shader] a_ps2 = (uTcc != 0) ? (t_a_ps2 * vc_a / 128.0) : vc_a;\n");
            ps2xSafeLog("[pano-shader] finalColor = vec4(rgb, (uFixAlpha >= 0.0) ? min(uFixAlpha, 1.0) : min(a_ps2 / 128.0, 1.0));\n");
        }
    }
    static const bool s_rdBarsOn = []() { // FIX-T199b // FIX-T201c
        extern void ps2xLoadConfig();
        ps2xLoadConfig();
        const char *e = std::getenv("PS2X_RD_BARS");
        return !e || e[0] != '0';
    }();
    const uint8_t *const rdram = ps2xEeRdram(); // FIX-T201e
    const uint8_t cutByte = rdram ? *reinterpret_cast<const volatile uint8_t *>(rdram + 0x74B226u) : 0u; // FIX-T201e
    const uint8_t cutByte2 = rdram ? *reinterpret_cast<const volatile uint8_t *>(rdram + 0x6493C0u) : 0u; // FIX-T201f
    const bool cutsceneActive = (rdram != nullptr && cutByte != 0u && cutByte2 != 0u); // FIX-T201f
    if ((!g_rdGpu.drawBatches.empty() || g_rdGpu.gpu2dVertCount > 0) && g_rdGpu.shaderReady) // FEAT-RD8 // FEAT-RD14 // RDG1
    {
        rdgfx::enableShader(); // RDG1
        int mode2d = 0; // FEAT-RD8
        if (rdgfx::hasUniform(rdgfx::Uniform::Mode2d)) // RDG1
            rdSetUniformInt(rdgfx::Uniform::Mode2d, mode2d); // RDG1
        const float fbSize[2] = {
            static_cast<float>(g_rdPresentW.load(std::memory_order_relaxed)),
            static_cast<float>(g_rdPresentH.load(std::memory_order_relaxed))
        };
        auto isFadeCandidate = [&](const Rd2DBatch &b) -> int // PROBE-E5a // PROBE-E7a
        {
            if (b.count == 0u)
                return 0;
            if (((b.prim >> 4) & 1ull) != 0ull)
                return 0;
            const float screenArea = (fbSize[0] > 0.0f && fbSize[1] > 0.0f) ? (fbSize[0] * fbSize[1]) : 0.0f;
            if (screenArea <= 0.0f || fbSize[0] <= 0.0f || fbSize[1] <= 0.0f)
                return 0;
            float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
            const size_t e2 = std::min<size_t>(static_cast<size_t>(b.first) + b.count, g_rdGpu.local2dScratch.size());
            for (size_t vi = b.first; vi < e2; ++vi)
            {
                const RdVert &v = g_rdGpu.local2dScratch[vi];
                x0 = std::min(x0, v.pos[0]); x1 = std::max(x1, v.pos[0]);
                y0 = std::min(y0, v.pos[1]); y1 = std::max(y1, v.pos[1]);
            }
            if (x1 < x0 || y1 < y0)
                return 0;
            const float cx0 = std::max(0.0f, std::min(x0, fbSize[0]));
            const float cx1 = std::max(0.0f, std::min(x1, fbSize[0]));
            const float cy0 = std::max(0.0f, std::min(y0, fbSize[1]));
            const float cy1 = std::max(0.0f, std::min(y1, fbSize[1]));
            const float clampedW = (cx1 >= cx0) ? (cx1 - cx0) : 0.0f;
            const float clampedH = (cy1 >= cy0) ? (cy1 - cy0) : 0.0f;
            const float clampedArea = clampedW * clampedH;
            const uint64_t primType = b.prim & 7ull;
            if ((primType == 6ull || b.count == 6u) && clampedArea >= 0.85f * screenArea)
                return 1;
            const bool abe = ((b.prim >> 6) & 1ull) != 0ull;
            const bool coversW = (clampedW >= 0.85f * fbSize[0]) || (fbSize[0] >= 512.0f && clampedW >= 0.85f * 512.0f);
            const bool coversH = (clampedH >= 0.04f * fbSize[1]) || (fbSize[1] >= 448.0f && clampedH >= 0.04f * 448.0f);
            if (abe && coversW && coversH)
                return 2; // PROBE-E7a: cinematic letterbox bars candidate
            return 0;
        };
        auto logFadeCandidate = [&](size_t idx, const Rd2DBatch &b, int cand = 0) // PROBE-E5a // PROBE-E7a
        {
            if (cand == 0) // PROBE-E7a
                cand = isFadeCandidate(b); // PROBE-E7a
            if (s_fadeLinesSec < 120u)
            {
                ++s_fadeLinesSec;
                uint32_t col = 0u;
                if (b.first < g_rdGpu.local2dScratch.size())
                {
                    const RdVert &v0 = g_rdGpu.local2dScratch[b.first];
                    col = (static_cast<uint32_t>(v0.rgba[3]) << 24) |
                          (static_cast<uint32_t>(v0.rgba[2]) << 16) |
                          (static_cast<uint32_t>(v0.rgba[1]) << 8) |
                          static_cast<uint32_t>(v0.rgba[0]);
                }
                const unsigned int abe = static_cast<unsigned int>((b.prim >> 6) & 1ull);
                if (cand == 2) // PROBE-E7a
                {
                    ps2xSafeLog("[fadeq] call=%u i=%zu abe=%u alpha=0x%llx col=0x%08x test=0x%llx zbuf=0x%llx frame=0x%llx bar=1 fate=?\n",
                                s_fadeDrawCall, idx, abe,
                                static_cast<unsigned long long>(b.alpha),
                                col,
                                static_cast<unsigned long long>(b.test),
                                static_cast<unsigned long long>(b.zbuf),
                                static_cast<unsigned long long>(b.frame));
                }
                else
                {
                    ps2xSafeLog("[fadeq] call=%u i=%zu abe=%u alpha=0x%llx col=0x%08x test=0x%llx zbuf=0x%llx frame=0x%llx fate=?\n",
                                s_fadeDrawCall, idx, abe,
                                static_cast<unsigned long long>(b.alpha),
                                col,
                                static_cast<unsigned long long>(b.test),
                                static_cast<unsigned long long>(b.zbuf),
                                static_cast<unsigned long long>(b.frame));
                }
            }
        };
        auto isFbCandidate = [](const Rd2DBatch &b) -> bool // PROBE-E5b
        {
            const bool tme = ((b.prim >> 4) & 1ull) != 0ull;
            if (!tme)
                return false;
            const uint32_t tbp0 = static_cast<uint32_t>(b.tex0 & 0x3FFFull);
            const uint32_t psm = static_cast<uint32_t>((b.tex0 >> 20) & 0x3Full);
            return ps2xRdIsFbFeedback(b.texSerial) || (tbp0 == 0xE00u && psm == 0u);
        };
        auto logFbCandidate = [&](size_t idx, const Rd2DBatch &b) // PROBE-E5b
        {
            const unsigned int fix = static_cast<unsigned int>((b.alpha >> 32) & 0xFFull);
            const uint64_t prevAge = g_ps2xGuestFlipSeq - s_prevFlipSeq; // PROBE-E7b
            if ((b.alpha & 0xFFull) == 0x64ull && fix != 0u) // PROBE-E7b
            {
                const uint32_t age = static_cast<uint32_t>(prevAge); // PROBE-E7b
                if (s_prevAgeCount == 0u || age < s_prevAgeMin) s_prevAgeMin = age; // PROBE-E7b
                if (s_prevAgeCount == 0u || age > s_prevAgeMax) s_prevAgeMax = age; // PROBE-E7b
                s_prevAgeSum += age; // PROBE-E7b
                ++s_prevAgeCount; // PROBE-E7b
            }
            if (s_fbLinesSec < 100u)
            {
                ++s_fbLinesSec;
                float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
                const size_t e2 = std::min<size_t>(static_cast<size_t>(b.first) + b.count, g_rdGpu.local2dScratch.size());
                for (size_t vi = b.first; vi < e2; ++vi)
                {
                    const RdVert &v = g_rdGpu.local2dScratch[vi];
                    x0 = std::min(x0, v.pos[0]); x1 = std::max(x1, v.pos[0]);
                    y0 = std::min(y0, v.pos[1]); y1 = std::max(y1, v.pos[1]);
                }
                const int bx0 = (x1 >= x0) ? static_cast<int>(x0) : 0;
                const int by0 = (y1 >= y0) ? static_cast<int>(y0) : 0;
                const int bx1 = (x1 >= x0) ? static_cast<int>(x1) : 0;
                const int by1 = (y1 >= y0) ? static_cast<int>(y1) : 0;
                uint32_t col0 = 0u;
                if (b.count > 0u && b.first < g_rdGpu.local2dScratch.size())
                {
                    const RdVert &v0 = g_rdGpu.local2dScratch[b.first];
                    col0 = (static_cast<uint32_t>(v0.rgba[3]) << 24) |
                           (static_cast<uint32_t>(v0.rgba[2]) << 16) |
                           (static_cast<uint32_t>(v0.rgba[1]) << 8) |
                           static_cast<uint32_t>(v0.rgba[0]);
                }
                const uint64_t mode = b.alpha & 0xFF000000FFull;
                const uint32_t psm = static_cast<uint32_t>((b.tex0 >> 20) & 0x3Full);
                const uint32_t tw = static_cast<uint32_t>((b.tex0 >> 26) & 0xFull);
                const uint32_t th = static_cast<uint32_t>((b.tex0 >> 30) & 0xFull);
                const uint32_t ate = static_cast<uint32_t>(b.test & 1ull);
                const uint32_t atst = ate ? static_cast<uint32_t>((b.test >> 1) & 7ull) : 1u;
                const int afail = (ate && atst != 1u) ? static_cast<int>((b.test >> 12) & 3ull) : 0;
                const uint32_t zte = static_cast<uint32_t>((b.test >> 16) & 1ull);
                const uint32_t ztst = static_cast<uint32_t>((b.test >> 17) & 3ull);
                ps2xSafeLog("[fbq] call=%u i=%zu cnt=%u alpha=0x%llx FIX=0x%02x mode=0x%llx tex0=0x%llx psm=%u tw=%u th=%u test=0x%llx atst=%u afail=%d zte/ztst=%u/%u frame=0x%llx bbox=%d,%d-%d,%d col0=0x%08x prevAge=%llu flip=%llu fate=?\n",
                            s_fbDrawCall, idx, static_cast<unsigned int>(b.count),
                            static_cast<unsigned long long>(b.alpha),
                            fix,
                            static_cast<unsigned long long>(mode),
                            static_cast<unsigned long long>(b.tex0),
                            psm, tw, th,
                            static_cast<unsigned long long>(b.test),
                            atst, afail, zte, ztst,
                            static_cast<unsigned long long>(b.frame),
                            bx0, by0, bx1, by1,
                            col0,
                            static_cast<unsigned long long>(prevAge), // PROBE-E7b
                            static_cast<unsigned long long>(g_ps2xGuestFlipSeq)); // PROBE-E7b
            }
        };
        if (rdgfx::hasUniform(rdgfx::Uniform::FbSize)) // RDG1
            rdSetUniformVec2(rdgfx::Uniform::FbSize, fbSize); // RDG1
        const float vpZ[2] = { g_rdGpu.vpScaleZ, g_rdGpu.vpOffsetZ }; // FEAT-RD11
        if (rdgfx::hasUniform(rdgfx::Uniform::VpZ)) // RDG1
            rdSetUniformVec2(rdgfx::Uniform::VpZ, vpZ); // RDG1
        unsigned int curVao = 0u; // FEAT-RD14
        int prevBlend = -1; // FEAT-RD2b
        size_t n2d = (s_draw2d && g_rdGpu.gpu2dVertCount > 0 && g_rdGpu.vao2d != 0) ? g_rdGpu.local2dBatches.size() : 0; // FEAT-RD36
        size_t startIdx = 0; // FIX-RD88B
        static const bool s_nfTrimOn = []() { // FIX-RD88
            extern void ps2xLoadConfig();
            ps2xLoadConfig();
            const char *e = std::getenv("PS2X_RD_NFTRIM");
            return !e || e[0] != '0';
        }();
        static const bool s_nfDirOn = []() { // FIX-T216
            extern void ps2xLoadConfig(); // FIX-T216
            ps2xLoadConfig(); // FIX-T216
            const char *e = std::getenv("PS2X_RD_NFTRIM_DIR"); // FIX-T216
            return !e || e[0] != '0'; // FIX-T216
        }(); // FIX-T216
        static const bool s_nfStartOn = []() { // FIX-RD88B // FIX-RD88C
            extern void ps2xLoadConfig();
            ps2xLoadConfig();
            const char *e = std::getenv("PS2X_RD_NFSTART");
            return e && e[0] == '1'; // FIX-RD88C: opt-in (default 0)
        }();
        if (s_nfTrimOn && n2d > 0) // FIX-RD88
        {
            const float vpW = (fbSize[0] > 0.0f) ? fbSize[0] : 512.0f;
            const float vpH = (fbSize[1] > 0.0f) ? fbSize[1] : 448.0f;
            auto isFrameStartCopy = [&](const Rd2DBatch &b) -> bool {
                if (b.count == 0u)
                    return false;
                if (((b.prim >> 4) & 1ull) == 0ull || !ps2xRdIsFbFeedback(b.texSerial))
                    return false;
                const uint32_t dstFbp = static_cast<uint32_t>(b.frame & 0x1FFull);
                const uint32_t srcFbp = static_cast<uint32_t>(b.tex0 & 0x3FFFull) / 32u;
                if (dstFbp == srcFbp)
                    return false;
                float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
                const size_t e2 = std::min<size_t>(static_cast<size_t>(b.first) + b.count, g_rdGpu.local2dScratch.size());
                for (size_t vi = b.first; vi < e2; ++vi)
                {
                    const RdVert &v = g_rdGpu.local2dScratch[vi];
                    x0 = std::min(x0, v.pos[0]); x1 = std::max(x1, v.pos[0]);
                    y0 = std::min(y0, v.pos[1]); y1 = std::max(y1, v.pos[1]);
                }
                if (x1 < x0 || y1 < y0)
                    return false;
                x0 = std::max(0.0f, std::min(x0, vpW)); x1 = std::max(0.0f, std::min(x1, vpW));
                y0 = std::max(0.0f, std::min(y0, vpH)); y1 = std::max(0.0f, std::min(y1, vpH));
                return (x1 - x0) * (y1 - y0) >= 0.90f * vpW * vpH;
            };
            size_t lastCopy = n2d;
            for (size_t k = n2d; k > 0; --k)
            {
                if (isFrameStartCopy(g_rdGpu.local2dBatches[k - 1]))
                {
                    lastCopy = k - 1;
                    break;
                }
            }
            if (lastCopy < n2d && (n2d - 1 - lastCopy) < 80u)
            {
                size_t prevCopy = n2d; // FIX-RD88B
                for (size_t k = lastCopy; k > 0; --k)
                {
                    if (isFrameStartCopy(g_rdGpu.local2dBatches[k - 1]))
                    {
                        prevCopy = k - 1;
                        break;
                    }
                }
                bool dirOk = true; // FIX-T216
                if (s_nfDirOn && prevCopy < lastCopy) // FIX-T216
                {
                    const Rd2DBatch &bl = g_rdGpu.local2dBatches[lastCopy]; // FIX-T216
                    const Rd2DBatch &bp = g_rdGpu.local2dBatches[prevCopy]; // FIX-T216
                    dirOk = ((bl.frame & 0x1FFull) == (bp.frame & 0x1FFull)) && // FIX-T216
                            (((bl.tex0 & 0x3FFFull) / 32u) == ((bp.tex0 & 0x3FFFull) / 32u)); // FIX-T216
                } // FIX-T216
                if (prevCopy < lastCopy && dirOk) // FIX-T216
                {
                    n2d = lastCopy;
                    ++s_nextFrameTrim;
                    if (s_nfStartOn && prevCopy > 0) // FIX-RD88B
                    {
                        startIdx = prevCopy;
                        s_nextFrameSkip += static_cast<uint32_t>(startIdx);
                    }
                }
            }
        }
        size_t i2d = startIdx; // FEAT-RD8 // FIX-RD88B
        bool rd2dReasonDump = false; // PROBE-RD62
        bool rd2dHotkey = false; // PROBE-UI7
        int rd2dReasonPrinted = 0;
        uint32_t min3dSerial = 0xFFFFFFFFu, max3dSerial = 0u;
        std::vector<size_t> deferred2d; // FIX-RD63
        std::vector<size_t> swirlMask2d; // FEAT-E4a
        static const bool s_sunFlareOn = []() { // FIX-SUN1
            const char *e = std::getenv("PS2X_RD_SUNFLARE");
            return !(e && e[0] == '0');
        }();
        static const bool s_sunFlareForce = []() { // PROBE-SUN
            const char *e = std::getenv("PS2X_RD_SUNFLARE");
            return e && std::strcmp(e, "force") == 0;
        }();
        const float sunFbW = (fbSize[0] > 0.0f) ? fbSize[0] : 512.0f; // FIX-SUN2
        const float sunFbH = (fbSize[1] > 0.0f) ? fbSize[1] : 448.0f; // FIX-SUN2
        bool sunStep1Valid = false, sunStep2Valid = false, sunApplied = false; // FIX-SUN1
        float sunStep1Rect[4]{}, sunStep2Rect[4]{}; // FIX-SUN1
        auto get2dBbox = [&](const Rd2DBatch &b, float &x0, float &y0, float &x1, float &y1) -> bool { // FIX-SUN1
            if (b.count == 0u || static_cast<size_t>(b.first) + b.count > g_rdGpu.local2dScratch.size())
                return false;
            x0 = 1e30f; y0 = 1e30f; x1 = -1e30f; y1 = -1e30f;
            for (uint32_t k = 0; k < b.count; ++k)
            {
                const RdVert &v = g_rdGpu.local2dScratch[b.first + k];
                x0 = std::min(x0, v.pos[0]); y0 = std::min(y0, v.pos[1]);
                x1 = std::max(x1, v.pos[0]); y1 = std::max(y1, v.pos[1]);
            }
            return x1 > x0 && y1 > y0;
        };
        if (g_rd2dReasonOn)
        {
            static int s_rd2dReasonPrints = 0;
            static std::chrono::steady_clock::time_point s_rd2dReasonLast{};
            static std::chrono::steady_clock::time_point s_rd2dReasonFlagLast{};
            static bool s_rd2dReasonGo = false;
            if (s_rd2dReasonPrints < 4)
            {
                const auto now2dR = std::chrono::steady_clock::now();
                if (s_rd2dReasonFlagLast.time_since_epoch().count() == 0 || now2dR - s_rd2dReasonFlagLast >= std::chrono::seconds(1))
                {
                    s_rd2dReasonFlagLast = now2dR;
                    if (std::FILE *f = std::fopen("logs\\gslog_go.flag", "rb"))
                    {
                        std::fclose(f);
                        s_rd2dReasonGo = true;
                    }
                    else
                    {
                        s_rd2dReasonGo = false;
                    }
                }
                if (s_rd2dReasonGo && (s_rd2dReasonLast.time_since_epoch().count() == 0 || now2dR - s_rd2dReasonLast >= std::chrono::seconds(2)))
                {
                    s_rd2dReasonLast = now2dR;
                    ++s_rd2dReasonPrints;
                    rd2dReasonDump = true;
                }
            }
            if (g_rd2dDumpReq.exchange(false)) // PROBE-UI7
            {
                static int s_hotkeyN = 0; // PROBE-UI7
                rd2dReasonDump = true; // PROBE-UI7
                rd2dHotkey = true; // PROBE-UI7
                ps2xSafeLog("[rd2dr] hotkey dump n=%d fb=%.0fx%.0f\n", ++s_hotkeyN, fbSize[0], fbSize[1]); // PROBE-UI7
            }
        }
        auto log2dReason = [&](size_t idx, const Rd2DBatch &b, const char *fate) // PROBE-RD62 // PROBE-RD62B
        {
            if (psunDumpB && psunDumpLines < 80u && ((b.prim >> 48) & 0xFFull) == 0ull) // DIAG-PSUN1
            {
                ++psunDumpLines;
                float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
                const size_t e2 = std::min<size_t>(static_cast<size_t>(b.first) + b.count, g_rdGpu.local2dScratch.size());
                for (size_t k = b.first; k < e2; ++k)
                {
                    const float *pp = g_rdGpu.local2dScratch[k].pos;
                    x0 = std::min(x0, pp[0]); x1 = std::max(x1, pp[0]);
                    y0 = std::min(y0, pp[1]); y1 = std::max(y1, pp[1]);
                }
                if (x1 < x0 || y1 < y0)
                    x0 = y0 = x1 = y1 = 0.0f;
                unsigned int c0 = 0u, c1 = 0u, c2 = 0u, c3 = 0u;
                if (b.first < g_rdGpu.local2dScratch.size())
                {
                    const RdVert &v = g_rdGpu.local2dScratch[b.first];
                    c0 = v.rgba[0]; c1 = v.rgba[1]; c2 = v.rgba[2]; c3 = v.rgba[3];
                }
                ps2xSafeLog("[psun] b f=%llu i=%zu tme=%d abe=%d bbox=%.0f,%.0f-%.0f,%.0f frame=%llx tex0=%llx alpha=%llx test=%llx rgba=%u,%u,%u,%u n=%u after=%u 3d=%x..%x fate=%s\n",
                            static_cast<unsigned long long>(psunRec.frame), idx,
                            static_cast<int>((b.prim >> 4) & 1ull), static_cast<int>((b.prim >> 6) & 1ull), x0, y0, x1, y1,
                            static_cast<unsigned long long>(b.frame), static_cast<unsigned long long>(b.tex0),
                            static_cast<unsigned long long>(b.alpha), static_cast<unsigned long long>(b.test),
                            c0, c1, c2, c3, static_cast<unsigned int>(b.count), static_cast<unsigned int>(b.afterSerial),
                            drawn3dThisFrame ? min3dSerial : 0u, drawn3dThisFrame ? max3dSerial : 0u, fate);
            }
            if (s_fadeLog && isFadeCandidate(b)) // PROBE-E5a
            {
                if (std::strncmp(fate, "drawn", 5) != 0 && s_fadeLinesSec < 120u)
                {
                    ++s_fadeLinesSec;
                    ps2xSafeLog("[fadeq-fate] i=%zu fate=%s\n", idx, fate);
                }
            }
            if (s_fbLog && isFbCandidate(b)) // PROBE-E5b
            {
                if (std::strncmp(fate, "drawn", 5) != 0 && s_fbLinesSec < 100u)
                {
                    ++s_fbLinesSec;
                    ps2xSafeLog("[fbq-fate] i=%zu fate=%s\n", idx, fate);
                }
            }
            const int cap = rd2dHotkey ? 600 : (g_rd2dReasonBig ? 400 : 60); // PROBE-RD62B // PROBE-UI7
            if (!rd2dReasonDump || rd2dReasonPrinted >= cap)
                return;
            float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
            const size_t e2 = std::min<size_t>(static_cast<size_t>(b.first) + b.count, g_rdGpu.local2dScratch.size());
            for (size_t k = b.first; k < e2; ++k)
            {
                const float *pp = g_rdGpu.local2dScratch[k].pos;
                x0 = std::min(x0, pp[0]); x1 = std::max(x1, pp[0]);
                y0 = std::min(y0, pp[1]); y1 = std::max(y1, pp[1]);
            }
            if (g_rd2dReasonBig) // PROBE-RD62B
            {
                const float screenArea = (fbSize[0] > 0.0f && fbSize[1] > 0.0f) ? (fbSize[0] * fbSize[1]) : 0.0f;
                const float cx0 = std::max(0.0f, std::min(x0, fbSize[0]));
                const float cx1 = std::max(0.0f, std::min(x1, fbSize[0]));
                const float cy0 = std::max(0.0f, std::min(y0, fbSize[1]));
                const float cy1 = std::max(0.0f, std::min(y1, fbSize[1]));
                const float bboxArea = (x1 >= x0 && y1 >= y0) ? (cx1 - cx0) * (cy1 - cy0) : 0.0f;
                const bool bigBox = (screenArea > 0.0f) && (bboxArea >= 0.15f * screenArea);
                const bool boringFate = (std::strcmp(fate, "deferred-late") == 0 || std::strcmp(fate, "merged") == 0);
                if (!bigBox && boringFate && !rd2dHotkey) // PROBE-UI7
                    return;
            }
            ++rd2dReasonPrinted;
            const int bx0 = (x1 >= x0) ? static_cast<int>(x0) : 0;
            const int by0 = (y1 >= y0) ? static_cast<int>(y0) : 0;
            const int bx1 = (x1 >= x0) ? static_cast<int>(x1) : 0;
            const int by1 = (y1 >= y0) ? static_cast<int>(y1) : 0;
            const unsigned int zte = static_cast<unsigned int>((b.test >> 16) & 1ull); // PROBE-RD62B
            const unsigned int ztst = static_cast<unsigned int>((b.test >> 17) & 3ull);
            const unsigned int zmsk = static_cast<unsigned int>((b.zbuf >> 32) & 1ull);
            float u0 = 0.0f, v0 = 0.0f, u1 = 0.0f, v1 = 0.0f; // FIX-UI19
            for (size_t k = b.first; k < e2; ++k) // FIX-UI19
            { // FIX-UI19
                const float *tp = g_rdGpu.local2dScratch[k].uv; // FIX-UI19
                u0 = (k == b.first) ? tp[0] : std::min(u0, tp[0]); u1 = (k == b.first) ? tp[0] : std::max(u1, tp[0]); // FIX-UI19
                v0 = (k == b.first) ? tp[1] : std::min(v0, tp[1]); v1 = (k == b.first) ? tp[1] : std::max(v1, tp[1]); // FIX-UI19
            } // FIX-UI19
            ps2xSafeLog("[rd2dr] i=%zu fbp=%x count=%u tex=%d abe=%d afterSerial=%u bbox=%d,%d-%d,%d tex0=%llx alpha=%llx frame=%llx test=%llx zbuf=%llx prim=%llx zte=%u ztst=%u zmsk=%u 3d=%x..%x uv=%.4f,%.4f-%.4f,%.4f clamp=%llx tex1=%llx fate=%s\n", // FIX-UI19
                        idx, static_cast<unsigned int>(b.frame & 0x1FFull), static_cast<unsigned int>(b.count),
                        static_cast<int>((b.prim >> 4) & 1ull), static_cast<int>((b.prim >> 6) & 1ull),
                        static_cast<unsigned int>(b.afterSerial), bx0, by0, bx1, by1,
                        static_cast<unsigned long long>(b.tex0), static_cast<unsigned long long>(b.alpha),
                        static_cast<unsigned long long>(b.frame), static_cast<unsigned long long>(b.test),
                        static_cast<unsigned long long>(b.zbuf), static_cast<unsigned long long>(b.prim),
                        zte, ztst, zmsk,
                        drawn3dThisFrame ? min3dSerial : 0u, drawn3dThisFrame ? max3dSerial : 0u, // FIX-UI19
                        u0, v0, u1, v1, static_cast<unsigned long long>(b.clamp), static_cast<unsigned long long>(b.tex1), fate); // FIX-UI19
        };
        bool barsHaveBand = false; // FIX-T199b
        float barsY0 = 0.0f, barsY1 = 0.0f;
        auto record3dBarScissor = [&](uint64_t packed, bool have) { // FIX-T199b
            if (!s_rdBarsOn || !have || packed == 0ull || fbSize[0] <= 0.0f || fbSize[1] <= 0.0f)
                return;
            const float x0 = static_cast<float>(packed & 0x7FFull);
            const float x1 = static_cast<float>((packed >> 16) & 0x7FFull);
            const float y0 = static_cast<float>((packed >> 32) & 0x7FFull);
            const float y1 = static_cast<float>((packed >> 48) & 0x7FFull);
            if (x0 <= 8.0f && x1 >= fbSize[0] - 9.0f && (y0 >= 8.0f || y1 <= fbSize[1] - 9.0f))
            {
                if (!barsHaveBand)
                {
                    barsHaveBand = true;
                    barsY0 = y0;
                    barsY1 = y1;
                }
                else
                {
                    barsY0 = std::min(barsY0, y0);
                    barsY1 = std::max(barsY1, y1);
                }
            }
        };
        bool scisOn = false; // FEAT-RD22
        int scisRect[4] = {0, 0, 0, 0};
        auto applyScissor = [&](uint64_t packed, bool have) -> bool // FEAT-RD22: false = batch fully outside, skip
        {
            if (!isRdScissorVisible(packed, have, fbSize[0], fbSize[1])) // FEAT-RD34
                return false;
            bool on = false;
            int r[4] = {0, 0, 0, 0};
            if (have && packed != 0ull && fbSize[0] > 0.0f && fbSize[1] > 0.0f)
            {
                const float x0 = static_cast<float>(packed & 0x7FFull);
                const float x1 = static_cast<float>((packed >> 16) & 0x7FFull);
                const float y0 = static_cast<float>((packed >> 32) & 0x7FFull);
                const float y1 = static_cast<float>((packed >> 48) & 0x7FFull);
                const float k = (g_ps2xWsMode != 1 && g_rdAspectK > 1.0f) ? g_rdAspectK : 1.0f;
                const float xe = std::min(x1 + 1.0f, fbSize[0]);
                const float ye = std::min(y1 + 1.0f, fbSize[1]);
                float l = static_cast<float>(vx), rr = static_cast<float>(vx + vw);
                if (!(x0 <= 0.0f && xe >= fbSize[0])) // full-width scissor = whole box
                {
                    l = static_cast<float>(vx) + (((2.0f * x0 / fbSize[0] - 1.0f) / k + 1.0f) * 0.5f) * static_cast<float>(vw);
                    rr = static_cast<float>(vx) + (((2.0f * xe / fbSize[0] - 1.0f) / k + 1.0f) * 0.5f) * static_cast<float>(vw);
                }
                const float bt = static_cast<float>(vy) + (1.0f - ye / fbSize[1]) * static_cast<float>(vh);
                const float tp = static_cast<float>(vy) + (1.0f - y0 / fbSize[1]) * static_cast<float>(vh);
                r[0] = static_cast<int>(std::floor(l));
                r[1] = static_cast<int>(std::floor(bt));
                r[2] = std::max(0, static_cast<int>(std::ceil(rr)) - r[0]);
                r[3] = std::max(0, static_cast<int>(std::ceil(tp)) - r[1]);
                if (boxClipped) // FIX-R7: intersect GS scissor with display box
                {
                    const int ix0 = std::max(r[0], vx);
                    const int ix1 = std::min(r[0] + r[2], vx + vw);
                    const int iy0 = std::max(r[1], vy);
                    const int iy1 = std::min(r[1] + r[3], vy + vh);
                    if (ix1 <= ix0 || iy1 <= iy0)
                        return false;
                    r[0] = ix0;
                    r[1] = iy0;
                    r[2] = ix1 - ix0;
                    r[3] = iy1 - iy0;
                }
                on = true;
            }
            if (on != scisOn || (on && std::memcmp(r, scisRect, sizeof(r)) != 0))
            {
                if (on)
                {
                    if (!scisOn)
                        rdgfx::setScissorTest(true); // RDG1
                    // FEAT-RD34b: always issue the rectangle
                    rdgfx::setScissorRect(r[0], r[1], r[2], r[3]); // RDG1
                    std::memcpy(scisRect, r, sizeof(r));
                }
                else
                {
                    if (boxClipped) // FIX-R7
                    {
                        rdgfx::setScissorTest(true);
                        rdgfx::setScissorRect(vx, vy, vw, vh);
                    }
                    else
                        rdgfx::setScissorTest(false); // RDG1
                }
                scisOn = on;
                ++g_rdc.calls;
            }
            return true;
        };

        bool camDump = false; // PROBE-RD26
        if (g_rdCamOn)
        {
            static std::chrono::steady_clock::time_point s_camLast{};
            const auto nowC = std::chrono::steady_clock::now();
            if (s_camLast.time_since_epoch().count() == 0 || nowC - s_camLast >= std::chrono::seconds(5))
            {
                s_camLast = nowC;
                camDump = true;
                g_camTl.begin();
            }
        }
        bool rdbDump = false; // PROBE-RD29
        if (g_rdBlendOn)
        {
            static std::chrono::steady_clock::time_point s_rdbLast{};
            const auto nowB = std::chrono::steady_clock::now();
            if (s_rdbLast.time_since_epoch().count() == 0 || nowB - s_rdbLast >= std::chrono::seconds(5))
            {
                s_rdbLast = nowB;
                rdbDump = true;
                g_rdbCensus.m.clear();
            }
        }
        auto rdb2d = [&](const Rd2DBatch &b, int reason, uint32_t cnt) // PROBE-RD29
        {
            float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
            const size_t e2 = std::min<size_t>(static_cast<size_t>(b.first) + cnt, g_rdGpu.local2dScratch.size());
            for (size_t k = b.first; k < e2; ++k)
            {
                const float *pp = g_rdGpu.local2dScratch[k].pos;
                x0 = std::min(x0, pp[0]); x1 = std::max(x1, pp[0]);
                y0 = std::min(y0, pp[1]); y1 = std::max(y1, pp[1]);
            }
            uint64_t ub = 0, aa = 0; float fa = -1.0f;
            int bl = computeRdBlend(b.prim, b.alpha, ub, aa, fa);
            bl = applyRdDate(b.test, b.prim, bl);
            g_rdbCensus.add(1, b.prim, b.alpha, b.frame, b.test, b.tex0, reason, cnt / 3u, x1 >= x0, x0, y0, x1, y1, bl);
        };
        auto shouldDefer2d = [&](const Rd2DBatch &b, bool *isDim) -> bool // FIX-RD63 // FIX-RD66
        {
            if (isDim)
                *isDim = false;
            float tvBx0 = 0.0f, tvBy0 = 0.0f, tvBx1 = 0.0f, tvBy1 = 0.0f; // FIX-TV
            if (rdTvFxOn() && rdIsNonFullE00Batch(b, g_rdGpu.local2dScratch, fbSize[0], fbSize[1], true, tvBx0, tvBy0, tvBx1, tvBy1))
                return false;
            if (!g_rd2dLateOn() || g_rdGpu.drawBatches.empty() || drawn3dThisFrame != 0u) // FIX-CFG2
                return false;
            if (((b.prim >> 4) & 1ull) == 0ull || ((b.prim >> 6) & 1ull) == 0ull)
                return false;
            const float vpW = (fbSize[0] > 0.0f) ? fbSize[0] : 512.0f;
            const float vpH = (fbSize[1] > 0.0f) ? fbSize[1] : 448.0f;
            if (isRdDimOverlay(b, vpW, vpH)) // FIX-RD65c
            {
                if (isDim)
                    *isDim = true;
                return true;
            }
            float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
            const size_t e2 = std::min<size_t>(static_cast<size_t>(b.first) + b.count, g_rdGpu.local2dScratch.size());
            for (size_t vi = b.first; vi < e2; ++vi)
            {
                const RdVert &v = g_rdGpu.local2dScratch[vi];
                x0 = std::min(x0, v.pos[0]); x1 = std::max(x1, v.pos[0]);
                y0 = std::min(y0, v.pos[1]); y1 = std::max(y1, v.pos[1]);
            }
            if (x1 < x0 || y1 < y0)
                return true;
            x0 = std::max(0.0f, std::min(x0, vpW)); x1 = std::max(0.0f, std::min(x1, vpW));
            y0 = std::max(0.0f, std::min(y0, vpH)); y1 = std::max(0.0f, std::min(y1, vpH));
            if ((x1 - x0) * (y1 - y0) < 0.90f * vpW * vpH)
                return true;
            return false;
        };
        auto allow2dIdx = [&](size_t idx) -> bool { // PROBE-RD83 // FIX-RD88B
            if (idx < startIdx) // FIX-RD88B
                return false;
            if (g_rd2dMax > 0 && idx >= static_cast<size_t>(g_rd2dMax))
                return false;
            if (g_rd2dOnly >= 0 && idx != static_cast<size_t>(g_rd2dOnly))
                return false;
            return true;
        };
        bool frameHasDofComposite = false; // FIX-T193
        if (rdDofNative2dOn()) // FIX-T193
        {
            for (const Rd2DBatch &b : g_rdGpu.local2dBatches)
            {
                if (b.count != 0u && rdClassifyDofBatch(b.prim, b.tex0, b.frame, b.alpha, b.test) == kDofComposite)
                {
                    frameHasDofComposite = true;
                    break;
                }
            }
        }
        static const bool s_dofZLog = []() { // DOF_ZLOG
            const char *e = std::getenv("PS2X_DOF_ZLOG");
            return e && e[0] == '1';
        }();
        static const float s_dofZScale = []() { // FIX-T198
            const char *e = std::getenv("PS2X_DOF_ZSCALE");
            if (!e || !e[0])
                return 16.0f;
            char *end = nullptr;
            const float v = std::strtof(e, &end);
            return (end != e && std::isfinite(v)) ? v : 16.0f;
        }();
        struct ZLogOp { const char *kind; float gsZ; float dVal; float val; uint8_t always; }; // DOF_ZLOG
        struct HybridDofState // FIX-T191 // FIX-T196
        {
            std::vector<float> opDepths;
            std::vector<float> opVals;
            std::vector<uint8_t> opPacked; // bit0=always, bits1..2=kind (0=MASK, 1=C44, 2=FIX)
            std::vector<ZLogOp> zlogOps; // DOF_ZLOG
            int levels = 0;
            bool hasAnyComposite = false;
            bool ranThisFrame = false;
        } hybridDof;
        static double s_dofPerfCurFrameUs = 0.0; // DOF_ZLOG
        static double s_dofPerfSumUs = 0.0; // DOF_ZLOG
        static double s_dofPerfMaxUs = 0.0; // DOF_ZLOG
        static uint32_t s_dofPerfFrames = 0u; // DOF_ZLOG
        static uint32_t s_dofPerfRuns = 0u; // DOF_ZLOG
        if (s_dofZLog) // DOF_ZLOG
        {
            if (s_dofPerfFrames > 0u)
            {
                s_dofPerfSumUs += s_dofPerfCurFrameUs;
                if (s_dofPerfCurFrameUs > s_dofPerfMaxUs)
                    s_dofPerfMaxUs = s_dofPerfCurFrameUs;
                if ((s_dofPerfFrames % 60u) == 0u)
                {
                    ps2xSafeLog("[dofperf] frames=%u dofRuns=%u meanUs=%.1f maxUs=%.1f\n",
                                s_dofPerfFrames, s_dofPerfRuns, s_dofPerfSumUs / 60.0, s_dofPerfMaxUs);
                    s_dofPerfSumUs = 0.0;
                    s_dofPerfMaxUs = 0.0;
                    s_dofPerfRuns = 0u;
                }
            }
            s_dofPerfCurFrameUs = 0.0;
            ++s_dofPerfFrames;
        }
        const auto tDofCollect0 = s_dofZLog ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{}; // DOF_ZLOG
        if (rdDofNative2dOn() && n2d > startIdx) // FIX-T191
        {
            struct CopyLvlKey { uint8_t fromV; int wq; int hq; };
            CopyLvlKey lvlKeys[8]{};
            int lvlCount = 0;
            for (size_t k = startIdx; k < n2d; ++k)
            {
                if (!allow2dIdx(k))
                    continue;
                const Rd2DBatch &b = g_rdGpu.local2dBatches[k];
                if (b.count == 0u)
                    continue;
                const RdDofKind dk = rdClassifyDofBatch(b.prim, b.tex0, b.frame, b.alpha, b.test);
                if (dk == kDofMask)
                {
                    const uint32_t zte = static_cast<uint32_t>((b.test >> 16) & 1ull);
                    const uint32_t ztst = static_cast<uint32_t>((b.test >> 17) & 3ull);
                    if (zte && ztst == 0u)
                        continue;
                    const uint8_t isAlways = (!zte || ztst == 1u) ? 1u : 0u;
                    const uint8_t aByte = (b.first < g_rdGpu.local2dScratch.size()) ? g_rdGpu.local2dScratch[b.first].rgba[3] : 0u;
                    const float aVal = std::min(static_cast<float>(aByte) / 128.0f, 1.0f);
                    const float gsZ = (b.first < g_rdGpu.local2dScratch.size()) ? g_rdGpu.local2dScratch[b.first].pos[2] : 0.0f;
                    const float dVal = rdGsZToDepth(gsZ, g_rdGpu.vpScaleZ * s_dofZScale, g_rdGpu.vpOffsetZ * s_dofZScale, g_rdGpu.flip[2]); // FIX-T198
                    hybridDof.opDepths.push_back(dVal); // FIX-T196
                    hybridDof.opVals.push_back(aVal);
                    hybridDof.opPacked.push_back(static_cast<uint8_t>((0u << 1) | (isAlways ? 1u : 0u)));
                    if (s_dofZLog) // DOF_ZLOG
                        hybridDof.zlogOps.push_back(ZLogOp{"M", gsZ, dVal, aVal, isAlways});
                }
                else if (dk == kDofCopy)
                {
                    float bx0 = 0.0f, by0 = 0.0f, bx1 = 0.0f, by1 = 0.0f;
                    if (get2dBbox(b, bx0, by0, bx1, by1))
                    {
                        const uint8_t fromV = (static_cast<uint32_t>(b.tex0 & 0x3FFFull) == 0x2A00u) ? 1u : 0u;
                        const int wq = static_cast<int>(std::lround((bx1 - bx0) * 0.25f));
                        const int hq = static_cast<int>(std::lround((by1 - by0) * 0.25f));
                        bool seen = false;
                        for (int li = 0; li < lvlCount; ++li)
                        {
                            if (lvlKeys[li].fromV == fromV && lvlKeys[li].wq == wq && lvlKeys[li].hq == hq)
                            {
                                seen = true;
                                break;
                            }
                        }
                        if (!seen && lvlCount < 8)
                            lvlKeys[lvlCount++] = CopyLvlKey{fromV, wq, hq};
                    }
                }
                else if (dk == kDofComposite)
                {
                    hybridDof.hasAnyComposite = true;
                    if ((b.alpha & 0xFFull) == 0x44ull)
                    {
                        const uint32_t zte = static_cast<uint32_t>((b.test >> 16) & 1ull); // FIX-T194
                        const uint32_t ztst = static_cast<uint32_t>((b.test >> 17) & 3ull); // FIX-T194
                        if (!(zte && ztst == 0u))
                        {
                            const uint8_t isAlways = (!zte || ztst == 1u) ? 1u : 0u; // DOF_ZLOG
                            const uint8_t aByte = (b.first < g_rdGpu.local2dScratch.size()) ? g_rdGpu.local2dScratch[b.first].rgba[3] : 0u;
                            const float aVal = std::clamp(static_cast<float>(aByte) / 128.0f, 0.0f, 1.0f);
                            const float gsZ = (b.first < g_rdGpu.local2dScratch.size()) ? g_rdGpu.local2dScratch[b.first].pos[2] : 0.0f; // DOF_ZLOG
                            const float dVal = rdGsZToDepth(gsZ, g_rdGpu.vpScaleZ * s_dofZScale, g_rdGpu.vpOffsetZ * s_dofZScale, g_rdGpu.flip[2]); // DOF_ZLOG // FIX-T198
                            hybridDof.opDepths.push_back(dVal); // FIX-T196
                            hybridDof.opVals.push_back(aVal);
                            hybridDof.opPacked.push_back(static_cast<uint8_t>((1u << 1) | (isAlways ? 1u : 0u)));
                            if (s_dofZLog) // DOF_ZLOG
                                hybridDof.zlogOps.push_back(ZLogOp{"C44", gsZ, dVal, aVal, isAlways});
                        }
                    }
                    else if ((b.alpha & 0xFFull) == 0x64ull)
                    {
                        const uint32_t zte = static_cast<uint32_t>((b.test >> 16) & 1ull);
                        const uint32_t ztst = static_cast<uint32_t>((b.test >> 17) & 3ull);
                        if (!(zte && ztst == 0u))
                        {
                            const uint8_t isAlways = (!zte || ztst == 1u) ? 1u : 0u;
                            const float fixVal = std::min(static_cast<float>((b.alpha >> 32) & 0xFFull) / 128.0f, 1.0f);
                            const float gsZ = (b.first < g_rdGpu.local2dScratch.size()) ? g_rdGpu.local2dScratch[b.first].pos[2] : 0.0f;
                            const float dVal = rdGsZToDepth(gsZ, g_rdGpu.vpScaleZ * s_dofZScale, g_rdGpu.vpOffsetZ * s_dofZScale, g_rdGpu.flip[2]); // FIX-T198
                            hybridDof.opDepths.push_back(dVal); // FIX-T196
                            hybridDof.opVals.push_back(fixVal);
                            hybridDof.opPacked.push_back(static_cast<uint8_t>((2u << 1) | (isAlways ? 1u : 0u)));
                            if (s_dofZLog) // DOF_ZLOG
                                hybridDof.zlogOps.push_back(ZLogOp{"F", gsZ, dVal, fixVal, isAlways});
                        }
                    }
                }
            }
            hybridDof.levels = std::min(3, lvlCount);
        }
        if (s_dofZLog) // DOF_ZLOG
            s_dofPerfCurFrameUs += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - tDofCollect0).count();
        auto runHybridDofIfFirst = [&]() { // FIX-T191
            if (hybridDof.ranThisFrame)
                return;
            hybridDof.ranThisFrame = true;
            const auto tRun0 = s_dofZLog ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{}; // DOF_ZLOG
            const bool zLessEq = (g_rdGpu.vpScaleZ * g_rdGpu.flip[2] < 0.0f);
            if (s_dofZLog) // DOF_ZLOG
            {
                static uint32_t s_dofZFrame = 0u;
                static uint32_t s_dofZLines = 0u;
                if ((s_dofZFrame < 3u || (s_dofZFrame % 120u) == 0u) && s_dofZLines < 60u)
                {
                    ++s_dofZLines;
                    std::string opsStr;
                    char buf[96];
                    for (size_t oi = 0; oi < hybridDof.zlogOps.size() && oi < 32u; ++oi)
                    {
                        const ZLogOp &op = hybridDof.zlogOps[oi];
                        std::snprintf(buf, sizeof(buf), " %s(gsZ=%.6g d=%.6g v=%.3f alw=%u)",
                                      op.kind, op.gsZ, op.dVal, op.val, static_cast<unsigned>(op.always));
                        opsStr += buf;
                    }
                    ps2xSafeLog("[dofz] frame=%u dofFrame=%u vpScaleZ=%.6g vpOffsetZ=%.6g flip2=%.3g zScale=%.6g zLessEq=%d ops=%zu%s\n",
                                g_rdGpu.frames, s_dofZFrame, g_rdGpu.vpScaleZ, g_rdGpu.vpOffsetZ, g_rdGpu.flip[2],
                                s_dofZScale, zLessEq ? 1 : 0, hybridDof.zlogOps.size(), opsStr.c_str()); // FIX-T198
                }
                ++s_dofZFrame;
            }
            const int effLevels = std::clamp(hybridDof.levels, 1, 3);
            rdgfx::drawHybridDof( // FIX-T196
                hybridDof.opDepths.data(), hybridDof.opVals.data(), hybridDof.opPacked.data(),
                static_cast<uint32_t>(hybridDof.opDepths.size()),
                nullptr, nullptr, nullptr, 0u,
                0u, 0.0f, zLessEq, effLevels,
                vx, vy, vw, vh);
            rdgfx::enableShader();
            rdgfx::bindVertexArray(g_rdGpu.vao2d);
            prevBlend = -1;
            curVao = g_rdGpu.vao2d;
            g_rdc.bound = 0u;
            if (s_dofZLog) // DOF_ZLOG
            {
                s_dofPerfCurFrameUs += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - tRun0).count();
                ++s_dofPerfRuns;
            }
        };
        static const bool s_pauseSunFix = []() { const char *e = std::getenv("PS2X_PAUSE_SUN"); return !(e && e[0] == '0'); }(); // FIX-PSUN3
        // FIX-PSUN3: ABE with (Cs - Cd) * 0 + Cd leaves colour unchanged (the sun's alpha writeback), so it is neither a copy nor a blur
        auto isAlphaOnlyWriteback = [&](const Rd2DBatch &b) -> bool { // FIX-PSUN3
            return s_pauseSunFix && ((b.prim >> 6) & 1ull) != 0ull && (b.alpha & 0x000000FF000000FFull) == 0x64ull;
        };
        uint32_t copyTargets[32]; // FIX-PA5
        size_t copyTargetCount = 0; // FIX-PA5
        for (const auto &b : g_rdGpu.local2dBatches) // FIX-PA5
        { // FIX-PA5
            const bool tme = ((b.prim >> 4) & 1ull) != 0ull; // FIX-PA5
            if (tme && ps2xRdIsFbFeedback(b.texSerial) && !isRdFbTexDisplayBatch(b) && !isAlphaOnlyWriteback(b)) // FIX-PA5 // FIX-PSUN3
            { // FIX-PA5
                const uint32_t targetFbp = static_cast<uint32_t>(b.frame & 0x1FFull); // FIX-PA5
                bool found = false; // FIX-PA5
                for (size_t ci = 0; ci < copyTargetCount; ++ci) // FIX-PA5
                { // FIX-PA5
                    if (copyTargets[ci] == targetFbp) { found = true; break; } // FIX-PA5
                } // FIX-PA5
                if (!found && copyTargetCount < sizeof(copyTargets) / sizeof(copyTargets[0])) // FIX-PA5
                    copyTargets[copyTargetCount++] = targetFbp; // FIX-PA5
            } // FIX-PA5
        } // FIX-PA5
        auto inCopyTargets = [&](uint32_t fbp) -> bool { // FIX-PA5
            for (size_t ci = 0; ci < copyTargetCount; ++ci) // FIX-PA5
                if (copyTargets[ci] == fbp) return true; // FIX-PA5
            return false; // FIX-PA5
        }; // FIX-PA5
        auto isPauseTint = [&](const Rd2DBatch &b) -> bool { // FIX-PA5
            const bool tme = ((b.prim >> 4) & 1ull) != 0ull; // FIX-PA5
            const uint32_t tbp0 = static_cast<uint32_t>(b.tex0 & 0x3FFFull); // FIX-PA5
            const uint32_t psm = static_cast<uint32_t>((b.tex0 >> 20) & 0x3Full); // FIX-PA5
            const bool fromTarget = (tbp0 & 31u) == 0u && inCopyTargets(tbp0 >> 5); // FIX-PA5
            return tme && psm == 0x1Bu && fromTarget; // FIX-PA5
        }; // FIX-PA5
        auto isPauseBlur = [&](const Rd2DBatch &b) -> bool { // FIX-PA5
            const bool tme = ((b.prim >> 4) & 1ull) != 0ull; // FIX-PA5
            const uint32_t tbp0 = static_cast<uint32_t>(b.tex0 & 0x3FFFull); // FIX-PA5
            const uint32_t psm = static_cast<uint32_t>((b.tex0 >> 20) & 0x3Full); // FIX-PA5
            const bool fromTarget = (tbp0 & 31u) == 0u && inCopyTargets(tbp0 >> 5); // FIX-PA5
            return tme && psm == 0u && fromTarget && !inCopyTargets(static_cast<uint32_t>(b.frame & 0x1FFull)) && !isAlphaOnlyWriteback(b); // FIX-PA5 // FIX-PSUN3
        }; // FIX-PA5
        bool hasPauseTint = false, hasPauseBlur = false; // FIX-PA5
        for (const auto &b : g_rdGpu.local2dBatches) // FIX-PA5
        { // FIX-PA5
            if (isPauseTint(b)) hasPauseTint = true; // FIX-PA5
            if (isPauseBlur(b)) hasPauseBlur = true; // FIX-PA5
        } // FIX-PA5
        pauseFrame = pauseBgOn && hasPauseTint && hasPauseBlur; // FIX-PA5
        if (psunOn) // DIAG-PSUN1
        {
            psunRec.nTargets = static_cast<int>(copyTargetCount);
            for (size_t ci = 0; ci < copyTargetCount; ++ci)
                psunRec.targets[ci] = static_cast<uint16_t>(copyTargets[ci]);
            if (hasPauseTint)
            {
                if (!g_psun.prevTint)
                {
                    ++g_psun.tintPhases;
                    g_psun.tintFrames = 0;
                }
                ++g_psun.tintFrames;
                psunDumpB = g_psun.tintPhases <= 6 && g_psun.tintFrames <= 2;
            }
            g_psun.prevTint = hasPauseTint;
        }
        if (psunOn) // DIAG-PSUN1
        {
            psunRec.hasTint = hasPauseTint;
            psunRec.hasBlur = hasPauseBlur;
            if (pauseFrame)
            {
                // kind 2: the copy the tint is about to use (neither texture is rewritten by this pause frame before the tint draw)
                const auto psunNow = std::chrono::steady_clock::now();
                if (!g_psun.prevPause)
                    g_psun.pauseFrames = 0;
                ++g_psun.pauseFrames;
                if (g_psun.entries < kPsunMaxEntries &&
                    (g_psun.pauseFrames <= 5 || psunNow - g_psun.lastK2 >= std::chrono::seconds(1)))
                {
                    g_psun.lastK2 = psunNow;
                    ps2xRdProbeTexSamples((s_sceneFilled && s_sceneTexId != 0u) ? s_sceneTexId : s_prevTexId, 2u, psunRec.frame);
                }
            }
        }
        static unsigned int s_rdBars2dVao = 0u; // FIX-T199d // FIX-T200d
        static unsigned int s_rdBars2dVbo = 0u; // FIX-T199d // FIX-T200d
        auto drawLetterboxRects = [&](float y0, float y1, float fbW, float fbH) { // FIX-T199d // FIX-T200d
            const float cy0 = std::max(0.0f, std::min(y0, fbH));
            const float cy1 = std::max(0.0f, std::min(y1, fbH));
            const float bt = static_cast<float>(vy) + (1.0f - cy1 / fbH) * static_cast<float>(vh);
            const float tp = static_cast<float>(vy) + (1.0f - cy0 / fbH) * static_cast<float>(vh);
            const int rBt = std::max(0, std::min(rh, static_cast<int>(std::floor(bt))));
            const int rTp = std::max(0, std::min(rh, static_cast<int>(std::ceil(tp))));
            const bool needTop = (cy0 >= 8.0f && rTp < rh);
            const bool needBot = (cy1 <= fbH - 8.0f && rBt > 0);
            if (!needTop && !needBot)
            {
                return;
            }
            if (s_rdBars2dVao == 0u)
            {
                s_rdBars2dVao = rdgfx::createVertexArray();
                s_rdBars2dVbo = rdgfx::createVertexBuffer(nullptr, static_cast<int>(6 * sizeof(RdVert)), true);
                rdgfx::bindVertexArray(s_rdBars2dVao);
                rdgfx::bindVertexBuffer(s_rdBars2dVbo);
                rdgfx::setVertexAttribute(0, 4, rdgfx::VertexAttrFormat::Float, false, sizeof(RdVert), 0);
                rdgfx::enableVertexAttribute(0);
                rdgfx::setVertexAttribute(1, 4, rdgfx::VertexAttrFormat::UnsignedByte, true, sizeof(RdVert), 16);
                rdgfx::enableVertexAttribute(1);
                rdgfx::setVertexAttribute(2, 2, rdgfx::VertexAttrFormat::Float, false, sizeof(RdVert), 20);
                rdgfx::enableVertexAttribute(2);
                rdgfx::setVertexAttribute(3, 1, rdgfx::VertexAttrFormat::Float, false, sizeof(RdVert), 28);
                rdgfx::enableVertexAttribute(3);
                rdgfx::bindVertexBuffer(0u);
                rdgfx::bindVertexArray(0u);
            }
            const RdVert barVerts[6] = {
                {{0.0f, 0.0f, 0.0f, 1.0f}, {0, 0, 0, 255}, {0.0f, 0.0f}, 0.0f},
                {{fbW, 0.0f, 0.0f, 1.0f}, {0, 0, 0, 255}, {1.0f, 0.0f}, 0.0f},
                {{0.0f, fbH, 0.0f, 1.0f}, {0, 0, 0, 255}, {0.0f, 1.0f}, 0.0f},
                {{fbW, 0.0f, 0.0f, 1.0f}, {0, 0, 0, 255}, {1.0f, 0.0f}, 0.0f},
                {{fbW, fbH, 0.0f, 1.0f}, {0, 0, 0, 255}, {1.0f, 1.0f}, 0.0f},
                {{0.0f, fbH, 0.0f, 1.0f}, {0, 0, 0, 255}, {0.0f, 1.0f}, 0.0f},
            };
            rdgfx::updateVertexBuffer(s_rdBars2dVbo, barVerts, static_cast<int>(sizeof(barVerts)), 0);
            rdgfx::setViewport(0, 0, rw, rh);
            rdgfx::setScissorTest(true);
            rdDepthTest(false);
            rdDepthMask(false);
            rdgfx::setBlend(false);
            prevBlend = -1;
            rdgfx::setColorMask(true, true, true, true);
            g_rdMaskCur = 15;
            if (rdgfx::hasUniform(rdgfx::Uniform::Tex)) rdSetUniformInt(rdgfx::Uniform::Tex, 0);
            if (rdgfx::hasUniform(rdgfx::Uniform::Atst)) rdSetUniformInt(rdgfx::Uniform::Atst, 1);
            if (rdgfx::hasUniform(rdgfx::Uniform::FixAlpha)) rdSetUniformFloat(rdgfx::Uniform::FixAlpha, -1.0f);
            rdSetFog(0.0f, 0.0f, 0.0f, 0.0f);
            mode2d = 1;
            if (rdgfx::hasUniform(rdgfx::Uniform::Mode2d)) rdSetUniformInt(rdgfx::Uniform::Mode2d, 1);
            rdgfx::bindVertexArray(s_rdBars2dVao);
            if (needTop)
            {
                rdgfx::setScissorRect(0, rTp, rw, rh - rTp);
                rdgfx::drawArrays(rdgfx::PrimitiveTopology::Triangles, 0, 6);
            }
            if (needBot)
            {
                rdgfx::setScissorRect(0, 0, rw, rBt);
                rdgfx::drawArrays(rdgfx::PrimitiveTopology::Triangles, 0, 6);
            }
            rdgfx::bindVertexArray(g_rdGpu.vao2d);
            curVao = g_rdGpu.vao2d;
            rdgfx::setViewport(vx, vy, vw, vh);
            if (boxClipped)
                rdgfx::setScissorRect(vx, vy, vw, vh);
            else
                rdgfx::setScissorTest(false);
            scisOn = false;
        };
        auto drawLetterboxBarsIfCopy = [&](const Rd2DBatch &b) { // FIX-T199d // FIX-T199e
            if (!s_rdBarsOn || !cutsceneActive || rw <= 0 || rh <= 0 || fbSize[1] <= 0.0f) // FIX-T201d
                return;
            if ((b.prim & 7ull) != 6ull || ((b.prim >> 4) & 1ull) == 0ull || ((b.tex0 >> 20) & 0x3Full) != 0ull) // FIX-T200c
                return;
            const uint32_t dstFbp = static_cast<uint32_t>(b.frame & 0x1FFull);
            const uint32_t tbp0 = static_cast<uint32_t>(b.tex0 & 0x3FFFull);
            if ((tbp0 >> 5) == dstFbp)
                return;
            const float fbW = (fbSize[0] > 0.0f) ? fbSize[0] : 512.0f;
            const float fbH = fbSize[1];
            float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
            if (!get2dBbox(b, x0, y0, x1, y1))
                return;
            if (x0 > 1.0f || x1 < fbW - 1.0f)
                return;
            if (y0 < 8.0f || y0 > 96.0f || y1 > fbH - 8.0f || y1 < fbH - 96.0f) // FIX-T200c
                return;
            drawLetterboxRects(y0, y1, fbW, fbH);
        };
        auto emit2dBatch = [&](size_t idx, const Rd2DBatch &b0, uint32_t totalCount, size_t jEnd, bool forceNoZ, bool logReason) // FIX-RD63
        {
            if (!allow2dIdx(idx)) // PROBE-RD83
                return;
            if (g_rdSwirlMaskDraw) // FEAT-E4a
            {
                rdDepthTest(false);
                rdDepthMask(false);
                rdgfx::setBlend(false);
                prevBlend = -1;
                rdgfx::setColorMask(false, false, false, true);
                g_rdMaskCur = 8;
                if (rdgfx::hasUniform(rdgfx::Uniform::Atst))
                    rdSetUniformInt(rdgfx::Uniform::Atst, 1);
                if (rdgfx::hasUniform(rdgfx::Uniform::FixAlpha))
                    rdSetUniformFloat(rdgfx::Uniform::FixAlpha, -1.0f);
                if (rdgfx::hasUniform(rdgfx::Uniform::Tex))
                    rdSetUniformInt(rdgfx::Uniform::Tex, 0);
                rdSetFog(0.0f, 0.0f, 0.0f, 0.0f);
                rdgfx::drawArrays(rdgfx::PrimitiveTopology::Triangles, static_cast<int>(b0.first), static_cast<int>(totalCount));
                ++draws2dThisFrame;
                return;
            }
            const uint32_t ate = static_cast<uint32_t>(b0.test & 1ull);
            const uint32_t atst = ate ? static_cast<uint32_t>((b0.test >> 1) & 7ull) : 1u;
            const int afail = (ate && atst != 1u) ? static_cast<int>((b0.test >> 12) & 3ull) : 0; // FEAT-RD30
            const uint32_t zte = static_cast<uint32_t>((b0.test >> 16) & 1ull); // FEAT-RD11
            const uint32_t ztst = static_cast<uint32_t>((b0.test >> 17) & 3ull);
            const bool use2dZ = !forceNoZ && s_2dDepth && zte && (ztst == 2u || ztst == 3u) && (g_rdGpu.vpScaleZ != 0.0f);
            const bool zWrite2d = !forceNoZ && s_2dDepth && !((b0.zbuf >> 32) & 1ull) && (g_rdGpu.vpScaleZ != 0.0f); // FEAT-RD20
            const bool zAlways2d = zWrite2d && !use2dZ; // FEAT-RD20: ZTE=0 or ZTST=1 with Z writes -> ALWAYS + write
            const int wantMode2d = (use2dZ || zAlways2d) ? 2 : 1;
            if (wantMode2d != mode2d)
            {
                mode2d = wantMode2d;
                if (rdgfx::hasUniform(rdgfx::Uniform::Mode2d)) // RDG1
                    rdSetUniformInt(rdgfx::Uniform::Mode2d, mode2d); // RDG1
            }
            if (use2dZ)
            {
                rdDepthTest(true);
                if ((b0.zbuf >> 32) & 1ull)
                    rdDepthMask(false);
                else
                    rdDepthMask(true);
            }
            else if (zAlways2d) // FEAT-RD20
            {
                rdDepthTest(true);
                rdDepthMask(true);
            }
            else
            {
                rdDepthTest(false);
                rdDepthMask(false);
            }
#ifdef _WIN32
            const int wantFunc2d = zAlways2d ? 1 : ((use2dZ && ztst == 3u && rdT221GreaterOn()) ? 2 : 0); // FIX-T221
            if (g_rdAlwaysFunc != wantFunc2d) // FEAT-RD20
            {
                rdgfx::setDepthFunc(wantFunc2d == 1 ? rdgfx::DepthFunc::Always : (wantFunc2d == 2 ? rdgfx::DepthFunc::Less : rdgfx::DepthFunc::Lequal)); // RDG1 // FIX-T221
                g_rdAlwaysFunc = wantFunc2d;
            }
#endif
            applyRdFbmsk(b0.frame, true, partialMask); // FEAT-RD9
            const bool alphaOnlyFix0 = (((b0.prim >> 6) & 1ull) != 0ull) &&
                                       (((b0.alpha & 0xFFull) == 0x68ull) ||
                                        (rdDofNative2dOn() && (b0.alpha & 0xFFull) == 0x64ull)) &&
                                       (((b0.alpha >> 32) & 0xFFull) == 0ull); // FIX-SUN3 // FIX-T181
            const int savedMaskFix0 = g_rdMaskCur; // FIX-SUN3
            float fixAlpha = -1.0f;
            int blendState = computeRdBlend(b0.prim, b0.alpha, unsupBlend, approxAd, fixAlpha);
            blendState = applyRdDate(b0.test, b0.prim, blendState); // FEAT-RD25
            if (alphaOnlyFix0) // FIX-SUN3: colour provably unchanged (Cd + (Cs - 0)*0); write As/128 to alpha only
            {
                rdSetMaskPacked(savedMaskFix0 & 8);
                if (rdDofNative2dOn() && (b0.alpha & 0xFFull) == 0x64ull && b0.first < g_rdGpu.local2dScratch.size()) // FIX-T181
                    fixAlpha = std::min(static_cast<float>(g_rdGpu.local2dScratch[b0.first].rgba[3]) / 128.0f, 1.0f);
                else
                    fixAlpha = -1.0f;
                blendState = 0;
            }
            else if (blendState >= 1 + 6 * 128 && g_rdMaskCur != (g_rdMaskCur & 7)) // FEAT-RD25: no alpha write
            {
                g_rdMaskCur &= 7;
                rdgfx::setColorMask((g_rdMaskCur & 1) != 0, (g_rdMaskCur & 2) != 0, (g_rdMaskCur & 4) != 0, false); // RDG1
            }
            if (blendState != prevBlend)
            {
                applyRdBlend(blendState, g_rdGpu.vao2d);
                prevBlend = blendState;
            }
            if (s_fadeLog && isFadeCandidate(b0)) // PROBE-E5a
            {
                if (s_fadeLinesSec < 120u)
                {
                    ++s_fadeLinesSec;
                    ps2xSafeLog("[fadeq-fate] i=%zu fate=drawn blend=%d atst=%u\n", idx, blendState, atst);
                }
            }
            int atstVal = (atst == 0u) ? 1 : static_cast<int>(atst); // FEAT-RD30
            int arefVal = static_cast<int>((b0.test >> 4) & 0xFFull);
            if (rdgfx::hasUniform(rdgfx::Uniform::Atst)) // RDG1
                rdSetUniformInt(rdgfx::Uniform::Atst, atstVal); // RDG1
            if (rdgfx::hasUniform(rdgfx::Uniform::Aref)) // RDG1
                rdSetUniformInt(rdgfx::Uniform::Aref, arefVal); // RDG1
            if (rdgfx::hasUniform(rdgfx::Uniform::FixAlpha)) // RDG1
                rdSetUniformFloat(rdgfx::Uniform::FixAlpha, fixAlpha); // RDG1

            int texVal = 0, tfxVal = 0, tccVal = 0;
            int palMode = 0; // FIX-RD82B
            bool pauseSceneSub = false; // FIX-PA5
            int palFallback = 0; // FIX-RD84
            unsigned int texId = 0u;
            bool tvSnapSub = false; // FIX-TV
            if ((b0.prim >> 4) & 1ull)
            {
                float tvBx0 = 0.0f, tvBy0 = 0.0f, tvBx1 = 0.0f, tvBy1 = 0.0f;
                if (rdTvFxOn() && s_tvSnapFilled && s_tvSnapTexId != 0u &&
                    rdIsNonFullE00Batch(b0, g_rdGpu.local2dScratch, fbSize[0], fbSize[1], true, tvBx0, tvBy0, tvBx1, tvBy1))
                {
                    texId = s_tvSnapTexId;
                    tvSnapSub = true;
                }
                else if (isRdFbTexDisplayBatch(b0)) // FIX-RD79
                {
                    texId = rdFbTexSelectId(b0.tex0); // FIX-RD85
                    if (pauseFrame && isPauseTint(b0) && s_sceneFilled && s_sceneTexId != 0u) // FIX-PA5
                    { // FIX-PA5
                        texId = s_sceneTexId; // FIX-PA5
                        pauseSceneSub = true; // FIX-PA5
                        palDrawnThisFrame = true; // FIX-PA5
                    } // FIX-PA5
                    if (psunOn && pauseFrame && isPauseTint(b0)) // DIAG-PSUN1
                    {
                        psunRec.tintSrc = pauseSceneSub ? 1 : 2;
                        psunRec.tintTex = texId;
                    }
                    ++s_fbTexUsed;
                    palMode = 2; // FIX-RD82J
                    ++s_fbTexAlphaFix; // FIX-RD82J
                    const uint32_t psm = static_cast<uint32_t>((b0.tex0 >> 20) & 0x3Full); // FIX-RD82B
                    if (texId != 0u && texId == s_prevTexId && (psm == 0x1Bu || psm == 0x24u || psm == 0x2Cu)) // FIX-RD86
                        palDrawnThisFrame = true; // FIX-RD86
#ifdef _WIN32
                    if (rdFbTexOn() && rdFbTexPalOn() && psm == 27u) // FIX-RD82B // FIX-RD82G
                    {
                        if (rdFbTexPalFbOn()) // FIX-RD84B
                        {
                            palMode = 1;
                            palFallback = 1;
                            ++s_fbTexPalFb;
                        }
                        else
                        {
                        uint32_t palRgba[256];
                        if (rdgfx::isPaletteTextureSupported() && rdgfx::hasUniform(rdgfx::Uniform::PalMode) && rdgfx::hasUniform(rdgfx::Uniform::PalTex) && ps2xRdGetClutRgba256(b0.tex0, b0.texa, palRgba)) // RDG1
                        {
                            uint32_t maxRgb = 0u; // FIX-RD84
                            const uint32_t firstRgb = palRgba[0] & 0x00FFFFFFu; // FIX-RD84
                            bool rgbVaries = false; // FIX-RD84
                            for (int pi = 0; pi < 256; ++pi) // FIX-RD84
                            {
                                const uint32_t c = palRgba[pi];
                                const uint32_t r = c & 0xFFu;
                                const uint32_t g = (c >> 8) & 0xFFu;
                                const uint32_t b = (c >> 16) & 0xFFu;
                                if (r > maxRgb) maxRgb = r;
                                if (g > maxRgb) maxRgb = g;
                                if (b > maxRgb) maxRgb = b;
                                if ((c & 0x00FFFFFFu) != firstRgb)
                                    rgbVaries = true;
                            }
                            if (maxRgb < 40u || !rgbVaries) // FIX-RD84
                            {
                                palMode = 1;
                                palFallback = 1;
                                ++s_fbTexPalFb;
                            }
                            else
                            {
                            const bool palOk = rdgfx::uploadPaletteTexture(palRgba); // RDG1
                            g_rdc.bound = 0u;
                            if (palOk)
                            {
                                palMode = 1;
                                ++s_fbTexPal;
                            }
                            else
                            {
                                ++s_fbTexPalFail;
                            }
                            }
                        }
                        else
                        {
                            ++s_fbTexPalFail;
                        }
                        }
                    }
#endif
                }
                else if (const unsigned int snapTexId = findRdSnapTex(b0, true)) // FIX-RD81
                {
                    texId = snapTexId;
                }
                else
                {
                    ps2xRdBt2SetKind(1); // PROBE-BT2
                    texId = ps2xRdGetTextureForBatch(b0.texSerial, b0.tex0, b0.texa);
                }
                if (texId != 0u)
                {
                    const uint32_t wms = static_cast<uint32_t>(b0.clamp & 3ull);
                    const uint32_t wmt = static_cast<uint32_t>((b0.clamp >> 2) & 3ull);
                    const uint32_t bindFlags = tvSnapSub // FIX-TV
                        ? (1u | 2u | 4u | 8u)
                        : ((wms != 0u ? 1u : 0u) | (wmt != 0u ? 2u : 0u) | ((((b0.tex1 >> 5) & 1ull) != 0ull) ? 4u : 0u) | ((((b0.tex1 >> 6) & 7ull) != 0ull) ? 8u : 0u));
                    rdBindTex(texId, bindFlags); // FEAT-RD15 // FIX-TV
                    texVal = 1;
                    tfxVal = static_cast<int>((b0.tex0 >> 35) & 3ull);
                    if (pauseSceneSub) tfxVal = 1; // FIX-PA5
                    tccVal = tvSnapSub ? 0 : static_cast<int>((b0.tex0 >> 34) & 1ull); // FIX-TV
                }
            }
            if (rdgfx::hasUniform(rdgfx::Uniform::Tex)) // RDG1
                rdSetUniformInt(rdgfx::Uniform::Tex, texVal); // RDG1
            if (rdgfx::hasUniform(rdgfx::Uniform::Tfx)) // RDG1
                rdSetUniformInt(rdgfx::Uniform::Tfx, tfxVal); // RDG1
            if (rdgfx::hasUniform(rdgfx::Uniform::Tcc)) // RDG1
                rdSetUniformInt(rdgfx::Uniform::Tcc, tccVal); // RDG1
            if (s_fbLog && isFbCandidate(b0)) // PROBE-E5b
            {
                if (s_fbLinesSec < 100u)
                {
                    ++s_fbLinesSec;
                    ps2xSafeLog("[fbq-fate] i=%zu fate=drawn texId=%u prevTexId=%u isDisplayBatch=%d\n",
                                idx, texId, s_prevTexId, isRdFbTexDisplayBatch(b0) ? 1 : 0);
                }
            }

            rdSetFog(0.0f, 0.0f, 0.0f, 0.0f); // FIX-E1c: no fog on 2D batches
            if (palMode != 0 && rdgfx::hasUniform(rdgfx::Uniform::PalMode)) // FIX-RD82I // RDG1
            {
                static bool s_palTexSet = false;
                if (!s_palTexSet && rdgfx::hasUniform(rdgfx::Uniform::PalTex)) // RDG1
                {
                    rdSetUniformInt(rdgfx::Uniform::PalTex, 1); // RDG1
                    s_palTexSet = true;
                }
                rdSetUniformInt(rdgfx::Uniform::PalMode, palMode); // RDG1
                if (palMode == 1 && rdgfx::hasUniform(rdgfx::Uniform::PalFallback)) // FIX-RD84 // RDG1
                    rdSetUniformInt(rdgfx::Uniform::PalFallback, palFallback); // RDG1
            }

            if (rdbDump) rdb2d(b0, 0, totalCount); // PROBE-RD29
            if (camDump) // PROBE-RD26
            {
                float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
                const size_t e2 = std::min<size_t>(static_cast<size_t>(b0.first) + totalCount, g_rdGpu.local2dScratch.size());
                for (size_t k = b0.first; k < e2; ++k)
                {
                    const float *pp = g_rdGpu.local2dScratch[k].pos;
                    x0 = std::min(x0, pp[0]); x1 = std::max(x1, pp[0]);
                    y0 = std::min(y0, pp[1]); y1 = std::max(y1, pp[1]);
                }
                x0 = std::max(0.0f, std::min(x0, fbSize[0])); x1 = std::max(0.0f, std::min(x1, fbSize[0]));
                y0 = std::max(0.0f, std::min(y0, fbSize[1])); y1 = std::max(0.0f, std::min(y1, fbSize[1]));
                const bool big2 = (x1 - x0) * (y1 - y0) > 0.20f * fbSize[0] * fbSize[1];
                g_camTl.add2d(big2, b0.afterSerial, totalCount / 3u, x0, y0, x1, y1, b0.zbuf, b0.test, b0.frame, b0.alpha, b0.prim);
            }
            if (afail != 0) // FEAT-RD30
            {
                const int sMask = g_rdMaskCur;
                const int sDepth = g_rdc.depthMask;
                const bool zOff = ((b0.zbuf >> 32) & 1ull) == 0ull;
                const int zero = 0, one = 1;
                if (atst == 0u)
                {
                    rdApplyAfailWrites(afail, zOff, sMask);
                    rdgfx::drawArrays(rdgfx::PrimitiveTopology::Triangles, static_cast<int>(b0.first), static_cast<int>(totalCount)); // RDG1
                    ++g_rdAfailNever;
                }
                else
                {
                    rdgfx::drawArrays(rdgfx::PrimitiveTopology::Triangles, static_cast<int>(b0.first), static_cast<int>(totalCount)); // RDG1
                    if (rdgfx::hasUniform(rdgfx::Uniform::AtInvert)) // RDG1
                        rdSetUniformInt(rdgfx::Uniform::AtInvert, one); // RDG1
                    rdApplyAfailWrites(afail, zOff, sMask);
                    rdgfx::drawArrays(rdgfx::PrimitiveTopology::Triangles, static_cast<int>(b0.first), static_cast<int>(totalCount)); // RDG1
                    if (rdgfx::hasUniform(rdgfx::Uniform::AtInvert)) // RDG1
                        rdSetUniformInt(rdgfx::Uniform::AtInvert, zero); // RDG1
                    ++g_rdAfail2Pass;
                }
                rdSetMaskPacked(sMask);
                rdDepthMask(sDepth != 0);
            }
            else
                rdgfx::drawArrays(rdgfx::PrimitiveTopology::Triangles, static_cast<int>(b0.first), static_cast<int>(totalCount)); // RDG1
            if (alphaOnlyFix0) // FIX-SUN3
            {
                rdSetMaskPacked(savedMaskFix0);
                prevBlend = -1;
            }
            if (palMode != 0) // FIX-RD82B // FIX-RD82G // FIX-RD82I
            {
                if (rdgfx::hasUniform(rdgfx::Uniform::PalMode)) // RDG1
                    rdSetUniformInt(rdgfx::Uniform::PalMode, 0); // RDG1
                if (palMode == 1 && palFallback != 0 && rdgfx::hasUniform(rdgfx::Uniform::PalFallback)) // FIX-RD84 // RDG1
                    rdSetUniformInt(rdgfx::Uniform::PalFallback, 0); // RDG1
#ifdef _WIN32
                rdgfx::unbindPaletteTexture(); // RDG1
#endif
                g_rdc.bound = 0u;
            }
            ++draws2dThisFrame;
            if (s_abeFilter.active) // PROBE-E3a
                ++s_abeDrawn2dSec;
            if (s_texFilter.active) // PROBE-E3d
                ++s_texDrawn2dSec;
            if (logReason && (rd2dReasonDump || s_fadeLog || s_fbLog || psunDumpB)) // PROBE-RD62 // PROBE-E5a // PROBE-E5b // DIAG-PSUN1
            {
                const bool texUnres = (((b0.prim >> 4) & 1ull) != 0ull) && (texId == 0u);
                log2dReason(idx, b0, texUnres ? "drawn-texUnresolved" : "drawn");
                for (size_t m = idx + 1; m < jEnd; ++m)
                    log2dReason(m, g_rdGpu.local2dBatches[m], "merged");
            }
            { // PROBE-RD35
                Rd35Rec &r = g_rd35.last[g_rd35.n2d % 3u];
                r.prim = b0.prim; r.alpha = b0.alpha; r.frame = b0.frame; r.tex0 = b0.tex0;
                float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
                const size_t e = std::min<size_t>(g_rdGpu.local2dScratch.size(), static_cast<size_t>(b0.first) + b0.count);
                for (size_t vi = b0.first; vi < e; ++vi)
                {
                    const RdVert &v = g_rdGpu.local2dScratch[vi];
                    x0 = std::min(x0, v.pos[0]); x1 = std::max(x1, v.pos[0]);
                    y0 = std::min(y0, v.pos[1]); y1 = std::max(y1, v.pos[1]);
                }
                r.bb[0] = x0; r.bb[1] = y0; r.bb[2] = x1; r.bb[3] = y1;
                ++g_rd35.n2d;
            }
            if (use2dZ) // FEAT-RD11
                ++ztested2dThisFrame;
            if (zWrite2d) // FEAT-RD20
                ++zclears2dThisFrame;
        };
        auto draw2dUntil = [&](uint32_t maxSerial, bool drawAll) // FEAT-RD8
        {
            const uint32_t maxS = maxSerial & 0x3FFFFFFFu; // FEAT-RD10
            if (i2d >= n2d || (!drawAll && (g_rdGpu.local2dBatches[i2d].afterSerial & 0x3FFFFFFFu) >= maxS))
                return;
            Pace2Scope pace2B4Scope(g_pace2Rd.b4, pace2On); // PROBE-PACE2
            mode2d = 1;
            if (rdgfx::hasUniform(rdgfx::Uniform::Mode2d)) // RDG1
                rdSetUniformInt(rdgfx::Uniform::Mode2d, mode2d); // RDG1
            rdDepthTest(false);
            rdDepthMask(false);
            rdSetFog(0.0f, 0.0f, 0.0f, 0.0f); // FIX-E1c
            rdgfx::bindVertexArray(g_rdGpu.vao2d); // RDG1

            while (i2d < n2d && (drawAll || (g_rdGpu.local2dBatches[i2d].afterSerial & 0x3FFFFFFFu) < maxS))
            {
                const Rd2DBatch &b0 = g_rdGpu.local2dBatches[i2d];
                drawLetterboxBarsIfCopy(b0); // FIX-T199e
                if (((b0.prim >> 57) & 1ull) != 0ull) // FIX-T199e: kept only for bar detection; skip drawing copy
                {
                    if (psunDumpB) // DIAG-PSUN1
                        log2dReason(i2d, b0, "skip-barCopy");
                    ++i2d;
                    continue;
                }
                const int dofKindRaw = static_cast<int>(rdClassifyDofBatch(b0.prim, b0.tex0, b0.frame, b0.alpha, b0.test)); // FIX-T181
                // PROBE-E5a: fade-quad probe // PROBE-E7a
                if (s_fadeLog)
                {
                    const uint64_t primType = b0.prim & 7ull;
                    if (primType == 6ull)
                        ++s_fadeSpritesSec;
                    const int cand = isFadeCandidate(b0); // PROBE-E7a
                    if (cand != 0) // PROBE-E7a
                    {
                        ++s_fadeCandidatesSec;
                        logFadeCandidate(i2d, b0, cand); // PROBE-E7a
                    }
                }
                // PROBE-E5b: fb-quad probe
                if (s_fbLog && isFbCandidate(b0))
                {
                    logFbCandidate(i2d, b0);
                }
                if (!allow2dIdx(i2d)) // PROBE-RD83
                {
                    log2dReason(i2d, b0, "skip-allow2dIdx"); // PROBE-E5a
                    ++i2d;
                    continue;
                }
                // PROBE-E3a: ABE debug filter for 2D batches
                if (s_abeFilter.active)
                {
                    const bool abe = ((b0.prim >> 6) & 1ull) != 0ull;
                    const uint64_t maskedAlpha = b0.alpha & 0x000000FF000000FFull;
                    const bool match = abe && s_abeFilter.contains(maskedAlpha);
                    const bool draw = s_abeFilter.inv ? !match : match;
                    if (!draw)
                    {
                        log2dReason(i2d, b0, "skip-abeFilter"); // PROBE-E5a
                        ++s_abeSkippedSec;
                        ++i2d;
                        continue;
                    }
                }
                // PROBE-E3d: TEX debug filter for 2D batches
                if (s_texFilter.active)
                {
                    const bool tme = ((b0.prim >> 4) & 1ull) != 0ull;
                    const bool match = tme && s_texFilter.contains(b0.tex0);
                    const bool draw = s_texFilter.inv ? !match : match;
                    if (!draw)
                    {
                        log2dReason(i2d, b0, "skip-texFilter"); // PROBE-E5a
                        ++s_texSkippedSec;
                        ++i2d;
                        continue;
                    }
                }
                if (b0.count == 0u)
                {
                    log2dReason(i2d, b0, "skip-count0"); // PROBE-RD62
                    ++i2d;
                    continue;
                }
                const bool exclDofSwirl = rdDofNative2dOn() && frameHasDofComposite && (dofKindRaw == kDofMask); // FIX-T193
                if (isRdSwirlMask(b0) && !exclDofSwirl) // FEAT-E4a // FIX-T193
                {
                    if (allow2dIdx(i2d))
                        swirlMask2d.push_back(i2d);
                    log2dReason(i2d, b0, "swirl-mask");
                    ++i2d;
                    continue;
                }
                if (s_sunFlareOn && sunStep2Valid && !sunApplied && allow2dIdx(i2d)) // FIX-SUN1: Step 5 alpha-only writeback
                {
                    const bool tme = ((b0.prim >> 4) & 1ull) != 0ull;
                    const bool abe = ((b0.prim >> 6) & 1ull) != 0ull;
                    const uint32_t fix = static_cast<uint32_t>((b0.alpha >> 32) & 0xFFull);
                    float bx0 = 0.0f, by0 = 0.0f, bx1 = 0.0f, by1 = 0.0f;
                    if (tme && abe && (b0.alpha & 0xFFull) == 0x64ull && fix == 0u &&
                        get2dBbox(b0, bx0, by0, bx1, by1) && (bx1 - bx0) >= 0.75f * sunFbW && (by1 - by0) >= 0.75f * sunFbH) // FIX-SUN2
                    {
                        if (s_sunFlareForce) // PROBE-SUN
                            ps2xRdSunApplyAlphaForce();
                        else
                            ps2xRdSunApplyAlpha();
                        sunApplied = true;
                        psunRec.sunApplied = true; // DIAG-PSUN1
                        static uint32_t s_sunSeen = 0u, s_sunApplied = 0u;
                        static auto s_sunLast = std::chrono::steady_clock::now();
                        static bool s_sunHasLog = false;
                        s_sunSeen++;
                        s_sunApplied++;
                        const auto nowS = std::chrono::steady_clock::now();
                        if (!s_sunHasLog || std::chrono::duration_cast<std::chrono::seconds>(nowS - s_sunLast).count() >= 1)
                        {
                            s_sunHasLog = true;
                            s_sunLast = nowS;
                            float dir[3]{}, cam[3]{}; // FEAT-LIGHT1
                            if (ps2xRdSunLastDir(dir, cam))
                            {
                                ps2xSafeLog("[sun] seen=%u applied=%u rect=%.0f,%.0f-%.0f,%.0f dir=%.3f,%.3f,%.3f cam=%.1f,%.1f,%.1f\n",
                                            s_sunSeen, s_sunApplied, sunStep2Rect[0], sunStep2Rect[1], sunStep2Rect[2], sunStep2Rect[3],
                                            dir[0], dir[1], dir[2], cam[0], cam[1], cam[2]);
                            }
                            else
                            {
                                ps2xSafeLog("[sun] seen=%u applied=%u rect=%.0f,%.0f-%.0f,%.0f dir=none cam=none\n",
                                            s_sunSeen, s_sunApplied, sunStep2Rect[0], sunStep2Rect[1], sunStep2Rect[2], sunStep2Rect[3]);
                            }
                        }
                        ++i2d;
                        continue;
                    }
                }
                float tvFbX0 = 0.0f, tvFbY0 = 0.0f, tvFbX1 = 0.0f, tvFbY1 = 0.0f; // FIX-TV
                const bool isTvBatch0 = rdTvFxOn() && s_tvSnapFilled && s_tvSnapTexId != 0u &&
                                        rdIsNonFullE00Batch(b0, g_rdGpu.local2dScratch, fbSize[0], fbSize[1], true, tvFbX0, tvFbY0, tvFbX1, tvFbY1);
                const RdDofKind dofKind0 = rdDofNative2dOn() ? static_cast<RdDofKind>(dofKindRaw) : kDofNone; // FIX-T181
                if (!isTvBatch0 && dofKind0 == kDofNone && ((b0.prim >> 4) & 1ull) && ps2xRdIsFbFeedback(b0.texSerial) && !isRdFbTexDisplayBatch(b0)) // FEAT-RD28b // FIX-RD79 // FIX-TV // FIX-T181
                {
                    if (rdbDump) rdb2d(b0, 1, b0.count); // PROBE-RD29
                    log2dReason(i2d, b0, "skip-fbFeedback"); // PROBE-RD62
                    ++s_fbFeedbackSkipped;
                    ++i2d;
                    continue;
                }
                if (rdDofSkipOn() && !rdDofNative2dOn() && rdIsDofSkipBatch(b0.prim, b0.tex0, b0.frame, b0.alpha, b0.test)) // FIX-T146 // FIX-T181
                {
                    log2dReason(i2d, b0, "skip-dof");
                    ++i2d;
                    continue;
                }
                if (dofKind0 != kDofNone) // FIX-T191: PS2X_RD_DOF!=0 skips MASK/COPY/COMPOSITE; runs blur at first COMPOSITE
                {
                    if (dofKind0 == kDofComposite)
                        runHybridDofIfFirst();
                    if (psunDumpB) // DIAG-PSUN1
                        log2dReason(i2d, b0, "dof-native");
                    ++i2d;
                    continue;
                }
                if (isRdCopyBufSkip(b0)) // FIX-RD87
                {
                    log2dReason(i2d, b0, "skip-copybuf"); // PROBE-RD62
                    ++s_fbCopySkip;
                    ++i2d;
                    continue;
                }
                if (pauseFrame && isPauseBlur(b0)) // FIX-PA5
                { // FIX-PA5
                    log2dReason(i2d, b0, "skip-pauseBlur"); // FIX-PA5
                    ++i2d; // FIX-PA5
                    continue; // FIX-PA5
                } // FIX-PA5
                if (pauseBgOn && !pauseFrame && !sceneSnapped && drawn3dThisFrame > 0u && ((b0.prim >> 48) & 0xFFull) != 0ull) // FIX-PA5
                { // DIAG-PSUN1
                    psunRec.tagI2d = static_cast<long long>(i2d);
                    psunRec.tagD3d = drawn3dThisFrame;
                    psunRec.tagOk = takeScene() ? 1 : 0; // FIX-PA5
                }
                const uint32_t ate = static_cast<uint32_t>(b0.test & 1ull);
                const uint32_t atst = ate ? static_cast<uint32_t>((b0.test >> 1) & 7ull) : 1u;
                const int afail = (ate && atst != 1u) ? static_cast<int>((b0.test >> 12) & 3ull) : 0; // FEAT-RD30
                if (atst == 0u && afail == 0)
                {
                    if (rdbDump) rdb2d(b0, 4, b0.count); // PROBE-RD29
                    log2dReason(i2d, b0, "skip-atstNever"); // PROBE-RD62
                    ++i2d;
                    continue;
                }
                const uint32_t zte = static_cast<uint32_t>((b0.test >> 16) & 1ull); // FEAT-RD11
                const uint32_t ztst = static_cast<uint32_t>((b0.test >> 17) & 3ull);
                if (zte && ztst == 0u)
                {
                    if (rdbDump) rdb2d(b0, 5, b0.count); // PROBE-RD29
                    log2dReason(i2d, b0, "skip-ztstNever"); // PROBE-RD62
                    ++i2d;
                    continue;
                }
                if (!applyScissor(b0.scissor, true)) // FEAT-RD22
                {
                    if (rdbDump) rdb2d(b0, 7, b0.count); // PROBE-RD29
                    log2dReason(i2d, b0, "skip-scissor"); // PROBE-RD62
                    ++s_scissorSkipped;
                    ++i2d;
                    continue;
                }
                bool deferDim = false; // FIX-RD66
                if (shouldDefer2d(b0, &deferDim)) // FIX-RD63
                {
                    log2dReason(i2d, b0, deferDim ? "deferred-late-dim" : "deferred-late");
                    deferred2d.push_back(i2d);
                    ++i2d;
                    continue;
                }
                auto resolve2dTexId = [&](const Rd2DBatch &b) -> unsigned int { // FIX-RD79
                    if (((b.prim >> 4) & 1ull) == 0ull)
                        return 0u;
                    float tvRx0 = 0.0f, tvRy0 = 0.0f, tvRx1 = 0.0f, tvRy1 = 0.0f; // FIX-TV
                    if (rdTvFxOn() && s_tvSnapFilled && s_tvSnapTexId != 0u &&
                        rdIsNonFullE00Batch(b, g_rdGpu.local2dScratch, fbSize[0], fbSize[1], true, tvRx0, tvRy0, tvRx1, tvRy1))
                        return s_tvSnapTexId;
                    if (isRdFbTexDisplayBatch(b))
                        return rdFbTexSelectId(b.tex0); // FIX-RD85
                    if (const unsigned int snapTexId = findRdSnapTex(b, false)) // FIX-RD81
                        return snapTexId;
                    ps2xRdBt2SetKind(1); // PROBE-BT2
                    return ps2xRdGetTextureForBatch(b.texSerial, b.tex0, b.texa);
                };
                const unsigned int texId0 = resolve2dTexId(b0); // FIX-RD79
                uint32_t totalCount = b0.count;
                size_t j = i2d + 1;
                while (j < n2d && (drawAll || (g_rdGpu.local2dBatches[j].afterSerial & 0x3FFFFFFFu) < maxS)) // FEAT-RD10
                {
                    if (!allow2dIdx(j)) // PROBE-RD83
                        break;
                    const Rd2DBatch &bn = g_rdGpu.local2dBatches[j];
                    if (shouldDefer2d(bn, nullptr)) // FIX-RD63
                        break;
                    if (bn.first != b0.first + totalCount ||
                        bn.prim != b0.prim || bn.tex0 != b0.tex0 || bn.texa != b0.texa ||
                        bn.clamp != b0.clamp || bn.tex1 != b0.tex1 || bn.alpha != b0.alpha ||
                        bn.test != b0.test || bn.frame != b0.frame || bn.zbuf != b0.zbuf || bn.scissor != b0.scissor) // FEAT-RD22
                        break;
                    float tvMx0 = 0.0f, tvMy0 = 0.0f, tvMx1 = 0.0f, tvMy1 = 0.0f; // FIX-TV
                    const bool isTvBatchN = rdTvFxOn() && s_tvSnapFilled && s_tvSnapTexId != 0u &&
                                            rdIsNonFullE00Batch(bn, g_rdGpu.local2dScratch, fbSize[0], fbSize[1], true, tvMx0, tvMy0, tvMx1, tvMy1);
                    const RdDofKind dofKindN = rdDofNative2dOn() ? rdClassifyDofBatch(bn.prim, bn.tex0, bn.frame, bn.alpha, bn.test) : kDofNone; // FIX-T181
                    if (!isTvBatchN && dofKindN == kDofNone && ((bn.prim >> 4) & 1ull) && ps2xRdIsFbFeedback(bn.texSerial) && !isRdFbTexDisplayBatch(bn)) // FIX-RD79 // FIX-TV // FIX-T181
                        break;
                    if (texId0 != 0u && resolve2dTexId(bn) != texId0) // PROBE-BT2 // FIX-RD79
                        break;
                    totalCount += bn.count;
                    ++j;
                }
                emit2dBatch(i2d, b0, totalCount, j, false, true);
                if (s_sunFlareOn && ((b0.prim >> 4) & 1ull) == 0ull && allow2dIdx(i2d)) // FIX-SUN1: detect Step 1 & Step 2
                {
                    float bx0 = 0.0f, by0 = 0.0f, bx1 = 0.0f, by1 = 0.0f;
                    if ((b0.test & 0x7300Full) == 0x31001ull && get2dBbox(b0, bx0, by0, bx1, by1) &&
                        (bx1 - bx0) <= 96.0f && (by1 - by0) <= 96.0f &&
                        g_rdGpu.local2dScratch[b0.first].rgba[3] == 0u)
                    {
                        sunStep1Valid = true;
                        sunStep2Valid = false;
                        sunApplied = false;
                        sunStep1Rect[0] = bx0; sunStep1Rect[1] = by0; sunStep1Rect[2] = bx1; sunStep1Rect[3] = by1;
                    }
                    else if (sunStep1Valid && (b0.test & 0x7300Full) == 0x51001ull && get2dBbox(b0, bx0, by0, bx1, by1) &&
                             std::fabs(bx0 - sunStep1Rect[0]) < 2.0f && std::fabs(by0 - sunStep1Rect[1]) < 2.0f &&
                             std::fabs(bx1 - sunStep1Rect[2]) < 2.0f && std::fabs(by1 - sunStep1Rect[3]) < 2.0f &&
                             g_rdGpu.local2dScratch[b0.first].rgba[3] >= 128u)
                    {
                        sunStep2Valid = true;
                        psunRec.sunStep2 = true; // DIAG-PSUN1
                        sunStep2Rect[0] = bx0; sunStep2Rect[1] = by0; sunStep2Rect[2] = bx1; sunStep2Rect[3] = by1;
                        ps2xRdSunSampleRect(bx0, by0, bx1, by1, sunFbW, sunFbH); // FIX-SUN2
                    }
                }
                i2d = j;
            }
#ifdef _WIN32
            if (g_rdAlwaysFunc) // FEAT-RD20: restore LEQUAL
            {
                rdgfx::setDepthFunc(rdgfx::DepthFunc::Lequal); // RDG1
                g_rdAlwaysFunc = 0; // FIX-T221
            }
#endif

            mode2d = 0;
            if (rdgfx::hasUniform(rdgfx::Uniform::Mode2d)) // RDG1
                rdSetUniformInt(rdgfx::Uniform::Mode2d, mode2d); // RDG1
            curVao = 0u; // FEAT-RD14
        };

        if (g_rdGpu.activeGMin > 0u) // FEAT-RD13: draw frame-start 2D draws (clears/backgrounds) first
        {
            const int64_t fg52dT0 = drawProfOn ? fg5QpcNow() : 0; // PROBE-FG5
            draw2dUntil(g_rdGpu.activeGMin, false);
            if (drawProfOn) // PROBE-FG5
                g_fg5Prof.other2DTicks += (fg5QpcNow() - fg52dT0);
        }
        bool rd24Dump = false; // PROBE-RD24
        int rd24BigN = 0;
        std::vector<std::string> rd24Ref;
        if (g_rd24On)
        {
            static std::chrono::steady_clock::time_point s_rd24Last{};
            const auto now24 = std::chrono::steady_clock::now();
            if (s_rd24Last.time_since_epoch().count() == 0 || now24 - s_rd24Last >= std::chrono::seconds(5))
            {
                s_rd24Last = now24;
                rd24Dump = true;
            }
        }
        bool reasonDump = false; // PROBE-RD59
        int reasonPrinted = 0;
        if (g_rdReasonOn)
        {
            static int s_reasonPrints = 0;
            static std::chrono::steady_clock::time_point s_reasonLast{};
            const auto nowR = std::chrono::steady_clock::now();
            if (s_reasonPrints < 4 && (s_reasonLast.time_since_epoch().count() == 0 || nowR - s_reasonLast >= std::chrono::seconds(2)))
            {
                s_reasonLast = nowR;
                ++s_reasonPrints;
                reasonDump = true;
            }
        }
        float prevZBias = 0.0f; // PROBE-RD59
        const int64_t pace2B4Before3d = pace2On ? g_pace2Rd.b4 : 0; // PROBE-PACE2
        bool fg5PrevValid = false; // PROBE-FG5
        uint64_t fg5PrevTex0 = 0, fg5PrevAlpha = 0, fg5PrevTest = 0, fg5PrevPrim = 0, fg5PrevZbuf = 0, fg5PrevFog = 0; // PROBE-FG5
        uint64_t fg7PrevFrame = 0, fg7PrevClamp = 0, fg7PrevTex1 = 0, fg7PrevTexa = 0; // PROBE-FG7
        uint32_t fg7PrevVpS0 = 0, fg7PrevVpS1 = 0, fg7PrevVpO0 = 0, fg7PrevVpO1 = 0, fg7PrevCamHash = 0; // PROBE-FG7
        uint32_t fg7PrevVao = 0, fg7PrevBaseVertex = 0, fg7PrevFirst = 0, fg7PrevCount = 0; // PROBE-FG7
        uint64_t fg7PrevPipeKey = 0, fg7PrevScissor = 0; // PROBE-FG7
        int fg7PrevBlend = 0, fg7PrevDepthFunc = 0; // PROBE-FG7
        const bool hasDisplayFbp = ps2xRdHasDisplayFbp(); // FIX-FG7
        uint64_t prevBlendPrim = 0, prevBlendAlpha = 0, prevBlendTest = 0; // FIX-FG7
        int prevBlendVal = 0; float prevBlendFixAlpha = -1.0f; bool prevBlendValid = false; // FIX-FG7
        uint64_t prevFbmskFrame = 0; bool prevFbmskValid = false; // FIX-FG7
        const bool stateCacheOn = fg6StateCacheEnabled(); // FEAT-FG6
        const bool fogEnvOn = rdFogEnvEnabled(); // FEAT-FG6
        const bool fogZeroOn = rdFogZeroEnvEnabled(); // FEAT-FG6
        struct Pending3dDraw // FEAT-FG6
        {
            bool active = false;
            uint32_t first = 0;
            uint32_t count = 0;
            uint32_t vao = 0;
            uint32_t baseVertex = 0;
            uint32_t kickSerial = 0u; // FEAT-FG10
            uint32_t slotIdx = 0u; // FEAT-FG10
            uint32_t batchCount = 0u; // FEAT-FG10
            bool depthTest = false;
            bool depthMask = false;
            float zBias = 0.0f;
            int colorMask = 0;
            int blendState = 0;
            int atst = 0;
            int aref = 0;
            float fixAlpha = 0.0f;
            bool scOk = false;
            uint64_t scRaw = 0ull;
            float vpA[4] = {};
            float vpB[4] = {};
            unsigned int texId = 0u;
            uint32_t texParams = 0u;
            int texVal = 0;
            int tfxVal = 0;
            int tccVal = 0;
            float fog[4] = {};
        } pending3d;
        auto flushPending3d = [&]() { // FEAT-FG6
            if (!pending3d.active)
                return;
            if (fg10Record) // FEAT-FG10 // FIX-FG10c
            {
                const int64_t fg10RecT0 = drawProfOn ? fg5QpcNow() : 0;
                fg10RecCache.draws.emplace_back();
                Fg10DrawRec &rec = fg10RecCache.draws.back();
                rec.kickSerial = pending3d.kickSerial;
                rec.slotIdx = pending3d.slotIdx;
                rec.first = pending3d.first;
                rec.count = pending3d.count;
                rec.baseVertex = pending3d.baseVertex;
                rec.batchCount = pending3d.batchCount;
                rec.depthTest = pending3d.depthTest;
                rec.depthMask = pending3d.depthMask;
                rec.zBias = pending3d.zBias;
                rec.colorMask = pending3d.colorMask;
                rec.blendState = pending3d.blendState;
                rec.atstVal = pending3d.atst;
                rec.arefVal = pending3d.aref;
                rec.fixAlpha = pending3d.fixAlpha;
                rec.afail = 0;
                rec.atst = 1u;
                rec.zOff = false;
                rec.scOk = pending3d.scOk;
                rec.scRaw = pending3d.scRaw;
                std::memcpy(rec.vpA, pending3d.vpA, sizeof(rec.vpA));
                std::memcpy(rec.vpB, pending3d.vpB, sizeof(rec.vpB));
                rec.texId = pending3d.texId;
                rec.texParams = pending3d.texParams;
                rec.texVal = pending3d.texVal;
                rec.tfxVal = pending3d.tfxVal;
                rec.tccVal = pending3d.tccVal;
                std::memcpy(rec.fog, pending3d.fog, sizeof(rec.fog));
                if (drawProfOn)
                    g_fg5Prof.fg10RecordTicks += (fg5QpcNow() - fg10RecT0);
            }
            if (drawProfOn) g_fg5In3d = true;
            rdDrawElems(pending3d.first, pending3d.count);
            g_fg5In3d = false;
            pending3d.active = false;
        };
        struct Fg5PrepScope // FEAT-FG6
        {
            bool on;
            int64_t t0;
            int64_t sub0;
            Fg5PrepScope(bool enabled)
                : on(enabled),
                  t0(enabled ? fg5QpcNow() : 0),
                  sub0(enabled ? (g_fg5Prof.other2DTicks + g_fg5Prof.texLookupTicks + g_fg5Prof.stateBindTicks + g_fg5Prof.uniformsTicks + g_fg5Prof.drawCallsTicks) : 0) {}
            ~Fg5PrepScope()
            {
                if (on)
                {
                    const int64_t sub1 = g_fg5Prof.other2DTicks + g_fg5Prof.texLookupTicks + g_fg5Prof.stateBindTicks + g_fg5Prof.uniformsTicks + g_fg5Prof.drawCallsTicks;
                    const int64_t dt = (fg5QpcNow() - t0) - (sub1 - sub0);
                    if (dt > 0)
                        g_fg5Prof.prepTicks += dt;
                }
            }
        };
        bool fg6VpReset = stateCacheOn; // FEAT-FG6

    { // PROBE-PACE2
            Pace2Scope pace2B3Scope(g_pace2Rd.b3, pace2On); // PROBE-PACE2
            if (fg10Replay) // FEAT-FG10
            {
                const int64_t fg10RepT0 = drawProfOn ? fg5QpcNow() : 0;
                float prevVpA[4] = {}, prevVpB[4] = {};
                bool prevVpValid = false;
                for (const Fg10DrawRec &rec : fg10ReadCache.draws)
                {
                    if (drawProfOn)
                    {
                        const int64_t fg52dT0 = fg5QpcNow();
                        draw2dUntil(rec.kickSerial, false);
                        g_fg5Prof.other2DTicks += (fg5QpcNow() - fg52dT0);
                    }
                    else
                    {
                        draw2dUntil(rec.kickSerial, false);
                    }
                    RdGpuSlot &slot = g_rdGpu.slots[rec.slotIdx];
                    if (rec.count == 0u || slot.vao == 0u)
                        continue;
                    const int64_t fg5StT0 = drawProfOn ? fg5QpcNow() : 0;
                    rdDepthTest(rec.depthTest);
                    rdDepthMask(rec.depthMask);
                    if (drawProfOn) g_fg5Prof.stateBindTicks += (fg5QpcNow() - fg5StT0);
                    if (g_rdZBias != 0.0f && rdgfx::hasUniform(rdgfx::Uniform::ZBias))
                    {
                        const int64_t fg5UT0 = drawProfOn ? fg5QpcNow() : 0;
                        if (rec.zBias != prevZBias)
                        {
                            rdSetUniformFloat(rdgfx::Uniform::ZBias, rec.zBias);
                            prevZBias = rec.zBias;
                        }
                        else if (drawProfOn)
                            ++g_fg5Prof.skippedUniform;
                        if (drawProfOn) g_fg5Prof.uniformsTicks += (fg5QpcNow() - fg5UT0);
                    }
                    const int64_t fg5St2T0 = drawProfOn ? fg5QpcNow() : 0;
                    rdSetMaskPacked(rec.colorMask);
                    if (rec.blendState != prevBlend)
                    {
                        applyRdBlend(rec.blendState, slot.vao);
                        prevBlend = rec.blendState;
                        curVao = slot.vao;
                    }
                    else
                    {
                        if (drawProfOn) ++g_fg5Prof.skippedState;
                        if (curVao != slot.vao)
                        {
                            rdgfx::bindVertexArray(slot.vao);
                            curVao = slot.vao;
                        }
                    }
                    if (rec.baseVertex != slot.curBaseVertex)
                    {
                        rdgfx::bindVertexBuffer(slot.vbo);
                        const int byteOff = static_cast<int>(static_cast<size_t>(rec.baseVertex) * sizeof(RdVert));
                        rdgfx::setVertexAttribute(0, 4, rdgfx::VertexAttrFormat::Float, false, sizeof(RdVert), byteOff + 0);
                        rdgfx::setVertexAttribute(1, 4, rdgfx::VertexAttrFormat::UnsignedByte, true, sizeof(RdVert), byteOff + 16);
                        rdgfx::setVertexAttribute(2, 2, rdgfx::VertexAttrFormat::Float, false, sizeof(RdVert), byteOff + 20);
                        rdgfx::setVertexAttribute(3, 1, rdgfx::VertexAttrFormat::Float, false, sizeof(RdVert), byteOff + 28);
                        rdgfx::bindVertexBuffer(0u);
                        slot.curBaseVertex = rec.baseVertex;
                    }
                    if (drawProfOn) g_fg5Prof.stateBindTicks += (fg5QpcNow() - fg5St2T0);
                    const int64_t fg5U2T0 = drawProfOn ? fg5QpcNow() : 0;
                    if (rdgfx::hasUniform(rdgfx::Uniform::Atst)) rdSetUniformInt(rdgfx::Uniform::Atst, rec.atstVal);
                    if (rdgfx::hasUniform(rdgfx::Uniform::Aref)) rdSetUniformInt(rdgfx::Uniform::Aref, rec.arefVal);
                    if (rdgfx::hasUniform(rdgfx::Uniform::FixAlpha)) rdSetUniformFloat(rdgfx::Uniform::FixAlpha, rec.fixAlpha);
                    if (drawProfOn) g_fg5Prof.uniformsTicks += (fg5QpcNow() - fg5U2T0);
                    {
                        const int64_t fg5ScT0 = drawProfOn ? fg5QpcNow() : 0;
                        applyScissor(rec.scRaw, rec.scOk);
                        record3dBarScissor(rec.scRaw, rec.scOk); // FIX-T199b
                        if (drawProfOn) g_fg5Prof.stateBindTicks += (fg5QpcNow() - fg5ScT0);
                    }
                    if (rdgfx::hasUniform(rdgfx::Uniform::VpA) && rdgfx::hasUniform(rdgfx::Uniform::VpB))
                    {
                        const int64_t fg5VpT0 = drawProfOn ? fg5QpcNow() : 0;
                        if (!prevVpValid || std::memcmp(prevVpA, rec.vpA, sizeof(rec.vpA)) != 0 || std::memcmp(prevVpB, rec.vpB, sizeof(rec.vpB)) != 0)
                        {
                            rdgfx::setUniformVec4(rdgfx::Uniform::VpA, rec.vpA);
                            rdgfx::setUniformVec4(rdgfx::Uniform::VpB, rec.vpB);
                            std::memcpy(prevVpA, rec.vpA, sizeof(rec.vpA));
                            std::memcpy(prevVpB, rec.vpB, sizeof(rec.vpB));
                            prevVpValid = true;
                            g_rdc.calls += 2;
                        }
                        else if (drawProfOn)
                            g_fg5Prof.skippedUniform += 2;
                        if (drawProfOn) g_fg5Prof.uniformsTicks += (fg5QpcNow() - fg5VpT0);
                    }
                    if (rec.texId != 0u)
                    {
                        const int64_t fg5TbT0 = drawProfOn ? fg5QpcNow() : 0;
                        if (drawProfOn && g_rdc.bound != rec.texId) ++g_fg5Prof.nTexBinds;
                        rdBindTex(rec.texId, rec.texParams);
                        if (drawProfOn) g_fg5Prof.stateBindTicks += (fg5QpcNow() - fg5TbT0);
                    }
                    {
                        const int64_t fg5U3T0 = drawProfOn ? fg5QpcNow() : 0;
                        if (rdgfx::hasUniform(rdgfx::Uniform::Tex)) rdSetUniformInt(rdgfx::Uniform::Tex, rec.texVal);
                        if (rdgfx::hasUniform(rdgfx::Uniform::Tfx)) rdSetUniformInt(rdgfx::Uniform::Tfx, rec.tfxVal);
                        if (rdgfx::hasUniform(rdgfx::Uniform::Tcc)) rdSetUniformInt(rdgfx::Uniform::Tcc, rec.tccVal);
                        if (drawProfOn) g_fg5Prof.uniformsTicks += (fg5QpcNow() - fg5U3T0);
                    }
                    {
                        const int64_t fg5UT0 = drawProfOn ? fg5QpcNow() : 0;
                        if (drawProfOn) g_fg5In3d = true;
                        rdSetFog(rec.fog[0], rec.fog[1], rec.fog[2], rec.fog[3]);
                        g_fg5In3d = false;
                        if (drawProfOn) g_fg5Prof.uniformsTicks += (fg5QpcNow() - fg5UT0);
                    }
                    drawn3dThisFrame += rec.batchCount;
                    if (drawProfOn)
                    {
                        g_fg5Prof.nBatches += rec.batchCount;
                        g_fg5In3d = true;
                    }
                    if (rec.afail != 0)
                    {
                        const int sMask = g_rdMaskCur;
                        const int sDepth = g_rdc.depthMask;
                        const int zero = 0, one = 1;
                        if (rec.atst == 0u)
                        {
                            rdApplyAfailWrites(rec.afail, rec.zOff, sMask);
                            rdDrawElems(rec.first, rec.count);
                            ++g_rdAfailNever;
                        }
                        else
                        {
                            rdDrawElems(rec.first, rec.count);
                            if (rdgfx::hasUniform(rdgfx::Uniform::AtInvert)) rdSetUniformInt(rdgfx::Uniform::AtInvert, one);
                            rdApplyAfailWrites(rec.afail, rec.zOff, sMask);
                            rdDrawElems(rec.first, rec.count);
                            if (rdgfx::hasUniform(rdgfx::Uniform::AtInvert)) rdSetUniformInt(rdgfx::Uniform::AtInvert, zero);
                            ++g_rdAfail2Pass;
                        }
                        rdSetMaskPacked(sMask);
                        rdDepthMask(sDepth != 0);
                    }
                    else
                    {
                        rdDrawElems(rec.first, rec.count);
                    }
                    g_fg5In3d = false;
                }
                min3dSerial = fg10ReadCache.min3dSerial;
                max3dSerial = fg10ReadCache.max3dSerial;
                if (drawProfOn)
                    g_fg5Prof.fg10ReplayTicks += (fg5QpcNow() - fg10RepT0);
            }
            else
            {
            if (fg10Record) // FEAT-FG10 // FIX-FG10c
            {
                const int64_t fg10RecT0 = drawProfOn ? fg5QpcNow() : 0;
                if (fg10RecCache.draws.capacity() < 8192u)
                    fg10RecCache.draws.reserve(std::max<size_t>(8192u, g_rdGpu.drawBatches.size()));
                fg10RecCache.draws.clear();
                fg10RecCache.valid = false;
                if (drawProfOn)
                    g_fg5Prof.fg10RecordTicks += (fg5QpcNow() - fg10RecT0);
            }
            for (const RdDrawBatch &db : g_rdGpu.drawBatches) // FEAT-RD2 // FEAT-RD14
        {
            Fg5PrepScope fg5PrepScope(drawProfOn); // FEAT-FG6
            const RdBatch &batch = db.batch;
            if (stateCacheOn && pending3d.active) // FEAT-FG6
            {
                const uint32_t maxS = batch.kickSerial & 0x3FFFFFFFu;
                if (i2d < n2d && (g_rdGpu.local2dBatches[i2d].afterSerial & 0x3FFFFFFFu) < maxS)
                    flushPending3d();
            }
            if (drawProfOn) // PROBE-FG5
            {
                const int64_t fg52dT0 = fg5QpcNow();
                draw2dUntil(batch.kickSerial, false); // FEAT-RD8
                g_fg5Prof.other2DTicks += (fg5QpcNow() - fg52dT0);
            }
            else
                draw2dUntil(batch.kickSerial, false); // FEAT-RD8
            struct Fg7FiltScope { bool on; int64_t t0; bool done = false; Fg7FiltScope(bool e) : on(e), t0(e ? fg5QpcNow() : 0) {} void stop() { if (on && !done) { g_fg5Prof.prepFiltersTicks += (fg5QpcNow() - t0); done = true; } } ~Fg7FiltScope() { stop(); } } fg7FiltScope(drawProfOn); // PROBE-FG7
            RdGpuSlot &slot = g_rdGpu.slots[db.slotIdx]; // FEAT-RD14
            if (batch.count == 0u || slot.vao == 0u)
                continue;
            if (s_stateLogOn) // PROBE-E8e
            {
                ++s_e8eBatches3d;
                if (batch.kickSerial < s_e8eMinKick)
                    s_e8eMinKick = batch.kickSerial;
                if (batch.kickSerial > s_e8eMaxKick)
                    s_e8eMaxKick = batch.kickSerial;
            }
            uint64_t gsPrim = 0ull, gsAlpha = 0ull, gsTest = 0ull, gsFrame = 0ull, gsZbuf = 0ull; // FEAT-RD17
            uint64_t gsTex0 = 0ull, gsTex1 = 0ull, gsClamp = 0ull, gsTexa = 0ull, gsFba = 0ull;   // FEAT-RD17
            const bool gsOk = ps2xRdLookupState(batch.kickSerial, gsPrim, gsAlpha, gsTest, gsFrame,
                                                gsZbuf, gsTex0, gsTex1, gsClamp, gsTexa, gsFba); // FEAT-RD17
            if (gsOk)
                ++g_rdGpu.gsStateCount;
            else
                ++g_rdGpu.parsedFallbackCount;
            const uint64_t test = gsOk ? gsTest : batch.test;
            const uint64_t zbuf = gsOk ? gsZbuf : batch.zbuf;
            const uint64_t frame = gsOk ? gsFrame : batch.frame;
            auto rdb3d = [&](int reason) // PROBE-RD29
            {
                constexpr uint64_t kM = (1ull << 6) | (1ull << 4);
                const uint64_t cPrim = gsOk ? ((batch.prim & ~kM) | (gsPrim & kM)) : batch.prim;
                const uint64_t cAlpha = gsOk ? gsAlpha : batch.alpha;
                const uint64_t cTex0 = gsOk ? gsTex0 : batch.tex0;
                const std::vector<RdVert> &pv = g_rd24Verts[db.slotIdx];
                const std::vector<uint16_t> &pi = g_rd24Idx[db.slotIdx];
                uint64_t xoB = 0ull;
                ps2xRdLookupXyoff(batch.kickSerial, xoB);
                const float offx = static_cast<float>(xoB & 0xFFFFull);
                const float offy = static_cast<float>((xoB >> 32) & 0xFFFFull);
                float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
                const size_t endI = static_cast<size_t>(batch.first) + batch.count;
                if (endI <= pi.size() && batch.vpS[0] != 0.0f && batch.vpS[1] != 0.0f)
                {
                    for (size_t k = batch.first; k < endI; ++k)
                    {
                        const uint32_t vi = static_cast<uint32_t>(pi[k]) + batch.baseVertex;
                        if (vi >= pv.size())
                            continue;
                        const float *pp = pv[vi].pos;
                        const float pw = pp[3];
                        if (pw <= 0.0f)
                            continue;
                        const float px = (pp[0] * batch.vpS[0] + pw * batch.vpO[0] - pw * offx * (1.0f / 16.0f)) / pw;
                        const float py = (pp[1] * batch.vpS[1] + pw * batch.vpO[1] - pw * offy * (1.0f / 16.0f)) / pw;
                        x0 = std::min(x0, px); x1 = std::max(x1, px);
                        y0 = std::min(y0, py); y1 = std::max(y1, py);
                    }
                }
                uint64_t ub = 0, aa = 0; float fa = -1.0f;
                int bl = computeRdBlend(cPrim, cAlpha, ub, aa, fa);
                bl = applyRdDate(test, cPrim, bl);
                g_rdbCensus.add(0, cPrim, cAlpha, frame, test, cTex0, reason, batch.count / 3u, x1 >= x0, x0, y0, x1, y1, bl);
            };
            auto rdReasonLog = [&](int reason) // PROBE-RD59
            {
                constexpr uint64_t kM = (1ull << 6) | (1ull << 4);
                const uint64_t cPrim = gsOk ? ((batch.prim & ~kM) | (gsPrim & kM)) : batch.prim;
                if (((cPrim >> 4) & 1ull) == 0ull)
                    return;
                const uint64_t cTex0 = gsOk ? gsTex0 : batch.tex0;
                const std::vector<RdVert> &pv = g_rd24Verts[db.slotIdx];
                const std::vector<uint16_t> &pi = g_rd24Idx[db.slotIdx];
                uint64_t xoR = 0ull;
                ps2xRdLookupXyoff(batch.kickSerial, xoR);
                const float offx = static_cast<float>(xoR & 0xFFFFull);
                const float offy = static_cast<float>((xoR >> 32) & 0xFFFFull);
                float bx0 = 1e30f, by0 = 1e30f, bx1 = -1e30f, by1 = -1e30f;
                float zmin = 1e30f, zmax = -1e30f;
                const size_t endI = static_cast<size_t>(batch.first) + batch.count;
                if (endI <= pi.size() && batch.vpS[0] != 0.0f && batch.vpS[1] != 0.0f)
                {
                    for (size_t k = batch.first; k < endI; ++k)
                    {
                        const uint32_t vi = static_cast<uint32_t>(pi[k]) + batch.baseVertex;
                        if (vi >= pv.size())
                            continue;
                        const float *p = pv[vi].pos;
                        const float pw = p[3];
                        if (pw <= 0.0f)
                            continue;
                        const float px = (p[0] * batch.vpS[0] + pw * batch.vpO[0] - pw * offx * (1.0f / 16.0f)) / pw;
                        const float py = (p[1] * batch.vpS[1] + pw * batch.vpO[1] - pw * offy * (1.0f / 16.0f)) / pw;
                        bx0 = std::min(bx0, px); bx1 = std::max(bx1, px);
                        by0 = std::min(by0, py); by1 = std::max(by1, py);
                        const float zw = p[2] / pw;
                        zmin = std::min(zmin, zw); zmax = std::max(zmax, zw);
                    }
                }
                if (bx1 < bx0 || by1 < by0)
                    return;
                bx0 = std::max(0.0f, std::min(bx0, fbSize[0])); bx1 = std::max(0.0f, std::min(bx1, fbSize[0]));
                by0 = std::max(0.0f, std::min(by0, fbSize[1])); by1 = std::max(0.0f, std::min(by1, fbSize[1]));
                if ((bx1 - bx0) < 100.0f)
                    return;
                ++reasonPrinted;
                const char *rname = RdBlendCensus::reasonName(reason);
                ps2xSafeLog("[rdreason] serial=%x bbox=%d,%d-%d,%d tex0=%llx test=%x zmin=%.5f zmax=%.5f drawn=%d reason=%s%s\n",
                            batch.kickSerial,
                            static_cast<int>(bx0), static_cast<int>(by0), static_cast<int>(bx1), static_cast<int>(by1),
                            static_cast<unsigned long long>(cTex0), static_cast<unsigned int>(test),
                            (zmin <= zmax) ? zmin : 0.0f, (zmin <= zmax) ? zmax : 0.0f,
                            (reason == 0) ? 1 : 0,
                            (reason == 0) ? "" : "skipped-",
                            (reason == 0) ? "none" : rname);
            };
            if (hasDisplayFbp && !ps2xRdIsDisplayFbp(static_cast<uint32_t>(frame & 0x1FFull))) // FEAT-RD19 // FIX-FG7
            {
                if (rdbDump) rdb3d(2); // PROBE-RD29
                if (reasonDump && reasonPrinted < 30) rdReasonLog(2); // PROBE-RD59
                ++g_rdGpu.rtSkipped3d;
                continue;
            }
            uint64_t xoMp = 0ull; // FEAT-FG6
            { // FEAT-RD23 // FEAT-RD33: only batches with GS-thread state are drawn (S already encodes main pass)
                if (!gsOk || !ps2xRdLookupXyoff(batch.kickSerial, xoMp))
                {
                    if (rdbDump) rdb3d(3); // PROBE-RD29
                    if (reasonDump && reasonPrinted < 30) rdReasonLog(3); // PROBE-RD59
                    ++s_noState3dTotal;
                    if (s_stateLogOn) // PROBE-E8e
                    {
                        ++s_e8eNoState;
                        if (!gsOk)
                            ++s_e8eGsOkFalse;
                        if (batch.kickSerial == 0u)
                        {
                            ++s_e8eZero;
                        }
                        else
                        {
                            const uint32_t head = ps2xRdE8eStateHead(nullptr);
                            const uint32_t slotSerial = ps2xRdE8eSlotSerial(batch.kickSerial);
                            if (slotSerial != batch.kickSerial)
                            {
                                if (head >= batch.kickSerial && (head - batch.kickSerial >= 65536u))
                                    ++s_e8eWrapped;
                                else
                                    ++s_e8eNeverWritten;
                            }
                        }
                    }
                    continue;
                }
            }
            const uint64_t alpha = gsOk ? gsAlpha : batch.alpha;
            constexpr uint64_t kPrimAbeTmeMask = (1ull << 6) | (1ull << 4);
            const uint64_t prim = gsOk ? ((batch.prim & ~kPrimAbeTmeMask) | (gsPrim & kPrimAbeTmeMask)) : batch.prim;
            // PROBE-E3a: ABE debug filter for 3D batches
            if (s_abeFilter.active)
            {
                const bool abe = ((prim >> 6) & 1ull) != 0ull;
                const uint64_t maskedAlpha = alpha & 0x000000FF000000FFull;
                const bool match = abe && s_abeFilter.contains(maskedAlpha);
                const bool draw = s_abeFilter.inv ? !match : match;
                if (!draw)
                {
                    ++s_abeSkippedSec;
                    continue;
                }
            }
            const uint64_t tex0 = gsOk ? gsTex0 : batch.tex0; // PROBE-E3d
            // PROBE-E3d: TEX debug filter for 3D batches
            if (s_texFilter.active)
            {
                const bool tme = ((prim >> 4) & 1ull) != 0ull;
                const bool match = tme && s_texFilter.contains(tex0);
                const bool draw = s_texFilter.inv ? !match : match;
                if (!draw)
                {
                    ++s_texSkippedSec;
                    continue;
                }
            }
            if (((prim >> 4) & 1ull) && ps2xRdIsFbFeedback(batch.kickSerial)) // FEAT-RD28b
            {
                if (rdbDump) rdb3d(1); // PROBE-RD29
                if (reasonDump && reasonPrinted < 30) rdReasonLog(1); // PROBE-RD59
                ++s_fbFeedbackSkipped;
                continue;
            }
            if (rdDofSkipOn() && rdIsDofSkipBatch(prim, tex0, frame, alpha, test)) // T144 // FIX-T146
                continue;
            const uint64_t tex1 = gsOk ? gsTex1 : batch.tex1;
            const uint64_t clamp = gsOk ? gsClamp : batch.clamp;
            const uint64_t texa = gsOk ? gsTexa : batch.texa;
            (void)gsFba;
            const uint32_t ate = static_cast<uint32_t>(test & 1ull);
            const uint32_t atst = ate ? static_cast<uint32_t>((test >> 1) & 7ull) : 1u;
            const int afail = (ate && atst != 1u) ? static_cast<int>((test >> 12) & 3ull) : 0; // FEAT-RD30
            if (atst == 0u && afail == 0)
            {
                if (rdbDump) rdb3d(4); // PROBE-RD29
                if (reasonDump && reasonPrinted < 30) rdReasonLog(4); // PROBE-RD59
                continue;
            }
            const uint32_t zte = static_cast<uint32_t>((test >> 16) & 1ull);
            const uint32_t ztst = static_cast<uint32_t>((test >> 17) & 3ull);
            if (zte && ztst == 0u)
            {
                if (rdbDump) rdb3d(5); // PROBE-RD29
                if (reasonDump && reasonPrinted < 30) rdReasonLog(5); // PROBE-RD59
                continue;
            }
            if (stateCacheOn) // FEAT-FG6
            {
                const bool wantDepthTest = !(g_rdNoZTest || !zte || ztst == 1u);
                const bool wantDepthMask = !((zbuf >> 32) & 1ull);
                const float wantZBias = (g_rdZBias != 0.0f && rdgfx::hasUniform(rdgfx::Uniform::ZBias)) ? ((ztst == 2u) ? g_rdZBias : 0.0f) : 0.0f;
                float fixAlpha = -1.0f;
                int blendState = 0;
                if (prevBlendValid && prim == prevBlendPrim && alpha == prevBlendAlpha && test == prevBlendTest) // FIX-FG7
                {
                    blendState = prevBlendVal;
                    fixAlpha = prevBlendFixAlpha;
                }
                else
                {
                    blendState = computeRdBlend(prim, alpha, unsupBlend, approxAd, fixAlpha);
                    blendState = applyRdDate(test, prim, blendState);
                    prevBlendPrim = prim; prevBlendAlpha = alpha; prevBlendTest = test;
                    prevBlendVal = blendState; prevBlendFixAlpha = fixAlpha; prevBlendValid = true;
                }
                const uint32_t fbmsk = static_cast<uint32_t>(frame >> 32);
                int wantColorMask = (((fbmsk & 0xFFu) != 0xFFu) ? 1 : 0) |
                                    ((((fbmsk >> 8) & 0xFFu) != 0xFFu) ? 2 : 0) |
                                    ((((fbmsk >> 16) & 0xFFu) != 0xFFu) ? 4 : 0) |
                                    ((((fbmsk >> 24) & 0xFFu) != 0xFFu) ? 8 : 0);
                if (blendState >= 1 + 6 * 128)
                    wantColorMask &= 7;
                int atstVal = (atst == 0u) ? 1 : static_cast<int>(atst);
                int arefVal = static_cast<int>((test >> 4) & 0xFFull);
                uint64_t sc = 0ull;
                const bool scOk = ps2xRdLookupScissor(batch.kickSerial, sc);
                if (!isRdScissorVisible(sc, scOk, fbSize[0], fbSize[1]))
                {
                    if (rdbDump) rdb3d(7);
                    if (reasonDump && reasonPrinted < 30) rdReasonLog(7);
                    ++s_scissorSkipped;
                    continue;
                }
                const float ofx = static_cast<float>(xoMp & 0xFFFFull);
                const float ofy = static_cast<float>((xoMp >> 32) & 0xFFFFull);
                const bool vpOk = (batch.vpS[0] != 0.0f && batch.vpS[1] != 0.0f);
                const float vpA[4] = {batch.vpS[0], batch.vpS[1], batch.vpO[0], batch.vpO[1]};
                const float vpB[4] = {ofx, ofy, (g_ps2xWsMode != 1 && g_rdAspectK > 1.0f) ? g_rdAspectK : 1.0f, vpOk ? 1.0f : 0.0f};
                fg7FiltScope.stop(); // PROBE-FG7
                const int64_t fg7TexT0 = drawProfOn ? fg5QpcNow() : 0; // PROBE-FG7
                const int64_t fg7TexLookup0 = drawProfOn ? g_fg5Prof.texLookupTicks : 0; // PROBE-FG7
                int texVal = 0, tfxVal = 0, tccVal = 0;
                unsigned int texId = 0u;
                uint32_t texParams = 0u;
                if ((prim >> 4) & 1ull)
                {
                    ps2xRdBt2SetKind(0);
                    const int64_t fg5TxT0 = drawProfOn ? fg5QpcNow() : 0;
                    texId = ps2xRdGetTextureForBatch(batch.kickSerial, tex0, texa);
                    if (drawProfOn)
                        g_fg5Prof.texLookupTicks += (fg5QpcNow() - fg5TxT0);
                    if (texId != 0u)
                    {
                        const uint32_t wms = static_cast<uint32_t>(clamp & 3ull);
                        const uint32_t wmt = static_cast<uint32_t>((clamp >> 2) & 3ull);
                        texParams = (wms != 0u ? 1u : 0u) | (wmt != 0u ? 2u : 0u) | ((((tex1 >> 5) & 1ull) != 0ull) ? 4u : 0u) | ((((tex1 >> 6) & 7ull) != 0ull) ? 8u : 0u);
                        texVal = 1;
                        tfxVal = static_cast<int>((tex0 >> 35) & 3ull);
                        tccVal = static_cast<int>((tex0 >> 34) & 1ull);
                    }
                }
                if (drawProfOn) // PROBE-FG7
                {
                    const int64_t dtTex = (fg5QpcNow() - fg7TexT0) - (g_fg5Prof.texLookupTicks - fg7TexLookup0);
                    if (dtTex > 0) g_fg5Prof.prepTexKeyTicks += dtTex;
                }
                const int64_t fg7VfT0 = drawProfOn ? fg5QpcNow() : 0; // PROBE-FG7
                const uint32_t fge = static_cast<uint32_t>((batch.prim >> 5) & 1ull);
                float minFog = 1e30f, maxFog = -1e30f, meanFog = 0.0f;
                uint32_t sampleCount = 0;
                if (fge && fogEnvOn) // FIX-FG7
                {
                    const std::vector<RdVert> &pv = !g_rd24Verts[db.slotIdx].empty() ? g_rd24Verts[db.slotIdx] : g_rdGpu.pendingVerts[db.slotIdx];
                    const std::vector<uint16_t> &pi = g_rd24Idx[db.slotIdx];
                    const std::vector<uint32_t> &pind = g_rdGpu.pendingIndices[db.slotIdx];
                    const size_t endI = static_cast<size_t>(batch.first) + batch.count;
                    if (!g_rdFogLog && !fogZeroOn)
                    {
                        if (!pi.empty() && endI <= pi.size())
                        {
                            for (size_t k = batch.first; k < endI; ++k)
                            {
                                const uint32_t vi = static_cast<uint32_t>(pi[k]) + batch.baseVertex;
                                if (vi < pv.size() && pv[vi].fog > 0.0f) { maxFog = pv[vi].fog; break; }
                            }
                        }
                        else if (!pind.empty() && endI <= pind.size())
                        {
                            for (size_t k = batch.first; k < endI; ++k)
                            {
                                const uint32_t vi = pind[k] + batch.baseVertex;
                                if (vi < pv.size() && pv[vi].fog > 0.0f) { maxFog = pv[vi].fog; break; }
                            }
                        }
                        else if (endI <= pv.size())
                        {
                            for (size_t k = batch.first; k < endI; ++k)
                            {
                                if (pv[k].fog > 0.0f) { maxFog = pv[k].fog; break; }
                            }
                        }
                    }
                }
                float fogCol[4] = {0.0f, 0.0f, 0.0f, 0.0f};
                if (fogEnvOn && fge && (maxFog > 0.0f || fogZeroOn))
                {
                    fogCol[0] = static_cast<float>(batch.fogcol & 0xFFu) / 255.0f;
                    fogCol[1] = static_cast<float>((batch.fogcol >> 8) & 0xFFu) / 255.0f;
                    fogCol[2] = static_cast<float>((batch.fogcol >> 16) & 0xFFu) / 255.0f;
                    fogCol[3] = 1.0f;
                }
                const bool canMerge = pending3d.active && afail == 0 &&
                    pending3d.vao == slot.vao &&
                    pending3d.baseVertex == batch.baseVertex &&
                    pending3d.first + pending3d.count == batch.first &&
                    pending3d.depthTest == wantDepthTest &&
                    pending3d.depthMask == wantDepthMask &&
                    pending3d.zBias == wantZBias &&
                    pending3d.colorMask == wantColorMask &&
                    pending3d.blendState == blendState &&
                    pending3d.atst == atstVal &&
                    pending3d.aref == arefVal &&
                    pending3d.fixAlpha == fixAlpha &&
                    pending3d.scOk == scOk &&
                    (!scOk || pending3d.scRaw == sc) &&
                    std::memcmp(pending3d.vpA, vpA, sizeof(vpA)) == 0 &&
                    std::memcmp(pending3d.vpB, vpB, sizeof(vpB)) == 0 &&
                    pending3d.texId == texId &&
                    (texId == 0u || pending3d.texParams == texParams) &&
                    pending3d.texVal == texVal &&
                    pending3d.tfxVal == tfxVal &&
                    pending3d.tccVal == tccVal &&
                    std::memcmp(pending3d.fog, fogCol, sizeof(fogCol)) == 0;
                if (drawProfOn) g_fg5Prof.prepVertexFixTicks += (fg5QpcNow() - fg7VfT0); // PROBE-FG7
                if (canMerge)
                {
                    record3dBarScissor(sc, scOk); // FIX-T199b
                    pending3d.count += batch.count;
                    ++pending3d.batchCount; // FEAT-FG10
                    if (drawProfOn)
                    {
                        ++g_fg5Prof.mergedDraws;
                        ++g_fg5Prof.nBatches;
                    }
                    ++drawn3dThisFrame;
                    if (s_abeFilter.active) ++s_abeDrawn3dSec;
                    if (s_texFilter.active) ++s_texDrawn3dSec;
                    if (batch.kickSerial < min3dSerial) min3dSerial = batch.kickSerial;
                    if (batch.kickSerial > max3dSerial) max3dSerial = batch.kickSerial;
                    continue;
                }
                flushPending3d();
                const int64_t fg5StT0 = drawProfOn ? fg5QpcNow() : 0;
                rdDepthTest(wantDepthTest);
                rdDepthMask(wantDepthMask);
                if (drawProfOn) g_fg5Prof.stateBindTicks += (fg5QpcNow() - fg5StT0);
                if (g_rdZBias != 0.0f && rdgfx::hasUniform(rdgfx::Uniform::ZBias))
                {
                    const int64_t fg5UT0 = drawProfOn ? fg5QpcNow() : 0;
                    if (wantZBias != prevZBias)
                    {
                        rdSetUniformFloat(rdgfx::Uniform::ZBias, wantZBias);
                        prevZBias = wantZBias;
                    }
                    else if (drawProfOn)
                        ++g_fg5Prof.skippedUniform;
                    if (drawProfOn) g_fg5Prof.uniformsTicks += (fg5QpcNow() - fg5UT0);
                }
                const int64_t fg5St2T0 = drawProfOn ? fg5QpcNow() : 0;
                if (!prevFbmskValid || ((frame ^ prevFbmskFrame) >> 32) != 0ull) // FIX-FG7
                {
                    applyRdFbmsk(frame, false, partialMask);
                    prevFbmskFrame = frame;
                    prevFbmskValid = true;
                }
                else if (drawProfOn)
                    ++g_fg5Prof.skippedState;
                if (blendState >= 1 + 6 * 128 && g_rdMaskCur != (g_rdMaskCur & 7))
                {
                    g_rdMaskCur &= 7;
                    rdgfx::setColorMask((g_rdMaskCur & 1) != 0, (g_rdMaskCur & 2) != 0, (g_rdMaskCur & 4) != 0, false);
                }
                if (blendState != prevBlend)
                {
                    applyRdBlend(blendState, slot.vao);
                    prevBlend = blendState;
                    curVao = slot.vao;
                }
                else
                {
                    if (drawProfOn) ++g_fg5Prof.skippedState;
                    if (curVao != slot.vao)
                    {
                        rdgfx::bindVertexArray(slot.vao);
                        curVao = slot.vao;
                    }
                }
                if (batch.baseVertex != slot.curBaseVertex)
                {
                    rdgfx::bindVertexBuffer(slot.vbo);
                    const int byteOff = static_cast<int>(static_cast<size_t>(batch.baseVertex) * sizeof(RdVert));
                    rdgfx::setVertexAttribute(0, 4, rdgfx::VertexAttrFormat::Float, false, sizeof(RdVert), byteOff + 0);
                    rdgfx::setVertexAttribute(1, 4, rdgfx::VertexAttrFormat::UnsignedByte, true, sizeof(RdVert), byteOff + 16);
                    rdgfx::setVertexAttribute(2, 2, rdgfx::VertexAttrFormat::Float, false, sizeof(RdVert), byteOff + 20);
                    rdgfx::setVertexAttribute(3, 1, rdgfx::VertexAttrFormat::Float, false, sizeof(RdVert), byteOff + 28);
                    rdgfx::bindVertexBuffer(0u);
                    slot.curBaseVertex = batch.baseVertex;
                }
                if (drawProfOn) g_fg5Prof.stateBindTicks += (fg5QpcNow() - fg5St2T0);
                const int64_t fg5U2T0 = drawProfOn ? fg5QpcNow() : 0;
                if (rdgfx::hasUniform(rdgfx::Uniform::Atst)) rdSetUniformInt(rdgfx::Uniform::Atst, atstVal);
                if (rdgfx::hasUniform(rdgfx::Uniform::Aref)) rdSetUniformInt(rdgfx::Uniform::Aref, arefVal);
                if (rdgfx::hasUniform(rdgfx::Uniform::FixAlpha)) rdSetUniformFloat(rdgfx::Uniform::FixAlpha, fixAlpha);
                if (drawProfOn) g_fg5Prof.uniformsTicks += (fg5QpcNow() - fg5U2T0);
                {
                    const int64_t fg5ScT0 = drawProfOn ? fg5QpcNow() : 0;
                    const bool scVis = applyScissor(sc, scOk);
                    if (drawProfOn) g_fg5Prof.stateBindTicks += (fg5QpcNow() - fg5ScT0);
                    if (!scVis)
                    {
                        if (rdbDump) rdb3d(7);
                        if (reasonDump && reasonPrinted < 30) rdReasonLog(7);
                        ++s_scissorSkipped;
                        continue;
                    }
                    record3dBarScissor(sc, scOk); // FIX-T199b
                }
                if (rdgfx::hasUniform(rdgfx::Uniform::VpA) && rdgfx::hasUniform(rdgfx::Uniform::VpB))
                {
                    const int64_t fg5VpT0 = drawProfOn ? fg5QpcNow() : 0;
                    static float s_prevA[4] = {}, s_prevB[4] = {};
                    static bool s_prevValid = false;
                    if (fg6VpReset) { s_prevValid = false; fg6VpReset = false; }
                    if (!s_prevValid || std::memcmp(s_prevA, vpA, sizeof(vpA)) != 0 || std::memcmp(s_prevB, vpB, sizeof(vpB)) != 0)
                    {
                        rdgfx::setUniformVec4(rdgfx::Uniform::VpA, vpA);
                        rdgfx::setUniformVec4(rdgfx::Uniform::VpB, vpB);
                        std::memcpy(s_prevA, vpA, sizeof(vpA));
                        std::memcpy(s_prevB, vpB, sizeof(vpB));
                        s_prevValid = true;
                        g_rdc.calls += 2;
                    }
                    else if (drawProfOn)
                        g_fg5Prof.skippedUniform += 2;
                    if (drawProfOn) g_fg5Prof.uniformsTicks += (fg5QpcNow() - fg5VpT0);
                }
                if (texId != 0u)
                {
                    const int64_t fg5TbT0 = drawProfOn ? fg5QpcNow() : 0;
                    if (drawProfOn && g_rdc.bound != texId) ++g_fg5Prof.nTexBinds;
                    rdBindTex(texId, texParams);
                    if (drawProfOn) g_fg5Prof.stateBindTicks += (fg5QpcNow() - fg5TbT0);
                }
                {
                    const int64_t fg5U3T0 = drawProfOn ? fg5QpcNow() : 0;
                    if (rdgfx::hasUniform(rdgfx::Uniform::Tex)) rdSetUniformInt(rdgfx::Uniform::Tex, texVal);
                    if (rdgfx::hasUniform(rdgfx::Uniform::Tfx)) rdSetUniformInt(rdgfx::Uniform::Tfx, tfxVal);
                    if (rdgfx::hasUniform(rdgfx::Uniform::Tcc)) rdSetUniformInt(rdgfx::Uniform::Tcc, tccVal);
                    if (drawProfOn) g_fg5Prof.uniformsTicks += (fg5QpcNow() - fg5U3T0);
                }
                {
                    const int64_t fg5UT0 = drawProfOn ? fg5QpcNow() : 0;
                    if (drawProfOn) g_fg5In3d = true;
                    rdSetFog(fogCol[0], fogCol[1], fogCol[2], fogCol[3]);
                    g_fg5In3d = false;
                    if (drawProfOn) g_fg5Prof.uniformsTicks += (fg5QpcNow() - fg5UT0);
                }
                ++drawn3dThisFrame;
                if (s_abeFilter.active) ++s_abeDrawn3dSec;
                if (s_texFilter.active) ++s_texDrawn3dSec;
                if (batch.kickSerial < min3dSerial) min3dSerial = batch.kickSerial;
                if (batch.kickSerial > max3dSerial) max3dSerial = batch.kickSerial;
                if (drawProfOn)
                {
                    ++g_fg5Prof.nBatches;
                    const uint64_t fg5FogKey = fge ? (0x1000000ull | (static_cast<uint64_t>(batch.fogcol) & 0xFFFFFFull)) : 0ull;
                    uint32_t vpS0Bits = 0, vpS1Bits = 0, vpO0Bits = 0, vpO1Bits = 0; // PROBE-FG7
                    std::memcpy(&vpS0Bits, &batch.vpS[0], 4); std::memcpy(&vpS1Bits, &batch.vpS[1], 4);
                    std::memcpy(&vpO0Bits, &batch.vpO[0], 4); std::memcpy(&vpO1Bits, &batch.vpO[1], 4);
                    const uint64_t fg7PipeKey = (static_cast<uint64_t>(wantDepthTest ? 1 : 0)) |
                        (static_cast<uint64_t>(wantDepthMask ? 1 : 0) << 1) |
                        (static_cast<uint64_t>(wantColorMask & 0xF) << 2) |
                        (static_cast<uint64_t>(blendState & 0xFFFF) << 6) |
                        (static_cast<uint64_t>(ztst & 3u) << 22);
                    const int fg7DepthFunc = static_cast<int>(ztst);
                    const uint64_t fg7ScissorKey = scOk ? (0x8000000000000000ull | (sc & 0x7FFFFFFFFFFFFFFFull)) : 0ull;
                    const bool fg7Disc = fg5PrevValid && (fg7PrevVao != slot.vao || fg7PrevBaseVertex != batch.baseVertex || (fg7PrevFirst + fg7PrevCount) != batch.first);
                    if (fg5PrevValid)
                    {
                        if (tex0 != fg5PrevTex0) { ++g_fg5Prof.chgTex; g_fg7Top3.fields[FG7_TEX0].record(fg5PrevTex0, tex0); }
                        if (alpha != fg5PrevAlpha) { ++g_fg5Prof.chgAlpha; g_fg7Top3.fields[FG7_ALPHA].record(fg5PrevAlpha, alpha); }
                        if (test != fg5PrevTest) { ++g_fg5Prof.chgTest; g_fg7Top3.fields[FG7_TEST].record(fg5PrevTest, test); }
                        if (frame != fg7PrevFrame) { ++g_fg5Prof.chgFrame; g_fg7Top3.fields[FG7_FRAME].record(fg7PrevFrame, frame); }
                        if (zbuf != fg5PrevZbuf) { ++g_fg5Prof.chgZbuf; g_fg7Top3.fields[FG7_ZBUF].record(fg5PrevZbuf, zbuf); }
                        if (prim != fg5PrevPrim) { ++g_fg5Prof.chgPrim; g_fg7Top3.fields[FG7_PRIM].record(fg5PrevPrim, prim); }
                        if (clamp != fg7PrevClamp) { ++g_fg5Prof.chgClamp; g_fg7Top3.fields[FG7_CLAMP].record(fg7PrevClamp, clamp); }
                        if (tex1 != fg7PrevTex1) { ++g_fg5Prof.chgTex1; g_fg7Top3.fields[FG7_TEX1].record(fg7PrevTex1, tex1); }
                        if (texa != fg7PrevTexa) { ++g_fg5Prof.chgTexa; g_fg7Top3.fields[FG7_TEXA].record(fg7PrevTexa, texa); }
                        if (vpS0Bits != fg7PrevVpS0) { ++g_fg5Prof.chgVpS0; g_fg7Top3.fields[FG7_VPS0].record(fg7PrevVpS0, vpS0Bits); }
                        if (vpS1Bits != fg7PrevVpS1) { ++g_fg5Prof.chgVpS1; g_fg7Top3.fields[FG7_VPS1].record(fg7PrevVpS1, vpS1Bits); }
                        if (vpO0Bits != fg7PrevVpO0) { ++g_fg5Prof.chgVpO0; g_fg7Top3.fields[FG7_VPO0].record(fg7PrevVpO0, vpO0Bits); }
                        if (vpO1Bits != fg7PrevVpO1) { ++g_fg5Prof.chgVpO1; g_fg7Top3.fields[FG7_VPO1].record(fg7PrevVpO1, vpO1Bits); }
                        if (batch.camHash != fg7PrevCamHash) { ++g_fg5Prof.chgCamHash; g_fg7Top3.fields[FG7_CAMHASH].record(fg7PrevCamHash, batch.camHash); }
                        if (fg5FogKey != fg5PrevFog) { ++g_fg5Prof.chgFog; g_fg7Top3.fields[FG7_FOGCOL].record(fg5PrevFog, fg5FogKey); }
                        if (fg7Disc) { ++g_fg5Prof.chgDisc; g_fg7Top3.fields[FG7_DISC].record(fg7PrevFirst + fg7PrevCount, batch.first); }
                        if (fg7PipeKey != fg7PrevPipeKey) { ++g_fg5Prof.chgPipeKey; g_fg7Top3.fields[FG7_PIPEKEY].record(fg7PrevPipeKey, fg7PipeKey); }
                        if (blendState != fg7PrevBlend) { ++g_fg5Prof.chgBlend; g_fg7Top3.fields[FG7_BLEND].record(static_cast<uint64_t>(fg7PrevBlend), static_cast<uint64_t>(blendState)); }
                        if (fg7DepthFunc != fg7PrevDepthFunc) { ++g_fg5Prof.chgDepthFunc; g_fg7Top3.fields[FG7_DEPTHFUNC].record(static_cast<uint64_t>(fg7PrevDepthFunc), static_cast<uint64_t>(fg7DepthFunc)); }
                        if (fg7ScissorKey != fg7PrevScissor) { ++g_fg5Prof.chgScissor; g_fg7Top3.fields[FG7_SCISSOR].record(fg7PrevScissor, fg7ScissorKey); }
                    }
                    fg5PrevValid = true;
                    fg5PrevTex0 = tex0; fg5PrevAlpha = alpha; fg5PrevTest = test;
                    fg5PrevPrim = prim; fg5PrevZbuf = zbuf; fg5PrevFog = fg5FogKey;
                    fg7PrevFrame = frame; fg7PrevClamp = clamp; fg7PrevTex1 = tex1; fg7PrevTexa = texa;
                    fg7PrevVpS0 = vpS0Bits; fg7PrevVpS1 = vpS1Bits; fg7PrevVpO0 = vpO0Bits; fg7PrevVpO1 = vpO1Bits;
                    fg7PrevCamHash = batch.camHash; fg7PrevVao = slot.vao; fg7PrevBaseVertex = batch.baseVertex;
                    fg7PrevFirst = batch.first; fg7PrevCount = batch.count;
                    fg7PrevPipeKey = fg7PipeKey; fg7PrevBlend = blendState; fg7PrevDepthFunc = fg7DepthFunc; fg7PrevScissor = fg7ScissorKey;
                    g_fg5In3d = true;
                }
                if (afail != 0)
                {
                    if (fg10Record) // FEAT-FG10 // FIX-FG10c
                    {
                        const int64_t fg10RecT0 = drawProfOn ? fg5QpcNow() : 0;
                        fg10RecCache.draws.emplace_back();
                        Fg10DrawRec &rec = fg10RecCache.draws.back();
                        rec.kickSerial = batch.kickSerial;
                        rec.slotIdx = db.slotIdx;
                        rec.first = batch.first;
                        rec.count = batch.count;
                        rec.baseVertex = batch.baseVertex;
                        rec.batchCount = 1u;
                        rec.depthTest = wantDepthTest;
                        rec.depthMask = wantDepthMask;
                        rec.zBias = wantZBias;
                        rec.colorMask = wantColorMask;
                        rec.blendState = blendState;
                        rec.atstVal = atstVal;
                        rec.arefVal = arefVal;
                        rec.fixAlpha = fixAlpha;
                        rec.afail = afail;
                        rec.atst = atst;
                        rec.zOff = ((zbuf >> 32) & 1ull) == 0ull;
                        rec.scOk = scOk;
                        rec.scRaw = sc;
                        std::memcpy(rec.vpA, vpA, sizeof(rec.vpA));
                        std::memcpy(rec.vpB, vpB, sizeof(rec.vpB));
                        rec.texId = texId;
                        rec.texParams = texParams;
                        rec.texVal = texVal;
                        rec.tfxVal = tfxVal;
                        rec.tccVal = tccVal;
                        std::memcpy(rec.fog, fogCol, sizeof(rec.fog));
                        if (drawProfOn)
                            g_fg5Prof.fg10RecordTicks += (fg5QpcNow() - fg10RecT0);
                    }
                    const int sMask = g_rdMaskCur;
                    const int sDepth = g_rdc.depthMask;
                    const bool zOff = ((zbuf >> 32) & 1ull) == 0ull;
                    const int zero = 0, one = 1;
                    if (atst == 0u)
                    {
                        rdApplyAfailWrites(afail, zOff, sMask);
                        rdDrawElems(batch.first, batch.count);
                        ++g_rdAfailNever;
                    }
                    else
                    {
                        rdDrawElems(batch.first, batch.count);
                        if (rdgfx::hasUniform(rdgfx::Uniform::AtInvert)) rdSetUniformInt(rdgfx::Uniform::AtInvert, one);
                        rdApplyAfailWrites(afail, zOff, sMask);
                        rdDrawElems(batch.first, batch.count);
                        if (rdgfx::hasUniform(rdgfx::Uniform::AtInvert)) rdSetUniformInt(rdgfx::Uniform::AtInvert, zero);
                        ++g_rdAfail2Pass;
                    }
                    rdSetMaskPacked(sMask);
                    rdDepthMask(sDepth != 0);
                }
                else
                {
                    pending3d.active = true;
                    pending3d.first = batch.first;
                    pending3d.count = batch.count;
                    pending3d.vao = slot.vao;
                    pending3d.baseVertex = batch.baseVertex;
                    pending3d.kickSerial = batch.kickSerial; // FEAT-FG10
                    pending3d.slotIdx = db.slotIdx; // FEAT-FG10
                    pending3d.batchCount = 1u; // FEAT-FG10
                    pending3d.depthTest = wantDepthTest;
                    pending3d.depthMask = wantDepthMask;
                    pending3d.zBias = wantZBias;
                    pending3d.colorMask = wantColorMask;
                    pending3d.blendState = blendState;
                    pending3d.atst = atstVal;
                    pending3d.aref = arefVal;
                    pending3d.fixAlpha = fixAlpha;
                    pending3d.scOk = scOk;
                    pending3d.scRaw = sc;
                    std::memcpy(pending3d.vpA, vpA, sizeof(vpA));
                    std::memcpy(pending3d.vpB, vpB, sizeof(vpB));
                    pending3d.texId = texId;
                    pending3d.texParams = texParams;
                    pending3d.texVal = texVal;
                    pending3d.tfxVal = tfxVal;
                    pending3d.tccVal = tccVal;
                    std::memcpy(pending3d.fog, fogCol, sizeof(fogCol));
                }
                g_fg5In3d = false;
                continue;
            }
            const int64_t fg5StT0 = drawProfOn ? fg5QpcNow() : 0; // PROBE-FG5
            if (g_rdNoZTest || !zte || ztst == 1u) // PROBE-RD59
                rdDepthTest(false);
            else
                rdDepthTest(true);
            if ((zbuf >> 32) & 1ull)
                rdDepthMask(false);
            else
                rdDepthMask(true);
            if (drawProfOn) // PROBE-FG5
                g_fg5Prof.stateBindTicks += (fg5QpcNow() - fg5StT0);
            if (g_rdZBias != 0.0f && rdgfx::hasUniform(rdgfx::Uniform::ZBias)) // PROBE-RD59 // RDG1
            {
                const int64_t fg5UT0 = drawProfOn ? fg5QpcNow() : 0; // PROBE-FG5
                const float zb = (ztst == 2u) ? g_rdZBias : 0.0f;
                if (zb != prevZBias)
                {
                    rdSetUniformFloat(rdgfx::Uniform::ZBias, zb); // RDG1
                    prevZBias = zb;
                }
                if (drawProfOn) // PROBE-FG5
                    g_fg5Prof.uniformsTicks += (fg5QpcNow() - fg5UT0);
            }

            const int64_t fg5St2T0 = drawProfOn ? fg5QpcNow() : 0; // PROBE-FG5
            // FEAT-RD7: blendState 0 = off, else 1 + sfk*64 + dfk*16 + eqk (factor kinds: 0 ZERO, 1 ONE, 2 C, 3 1-C)
            applyRdFbmsk(frame, false, partialMask); // FEAT-RD9
            float fixAlpha = -1.0f;
            int blendState = computeRdBlend(prim, alpha, unsupBlend, approxAd, fixAlpha); // FEAT-RD8
            blendState = applyRdDate(test, prim, blendState); // FEAT-RD25
            if (blendState >= 1 + 6 * 128 && g_rdMaskCur != (g_rdMaskCur & 7)) // FEAT-RD25: no alpha write
            {
                g_rdMaskCur &= 7;
                rdgfx::setColorMask((g_rdMaskCur & 1) != 0, (g_rdMaskCur & 2) != 0, (g_rdMaskCur & 4) != 0, false); // RDG1
            }
            if (blendState != prevBlend) // FEAT-RD2b: blend calls flush raylib batch and unbind shader/VAO
            {
                applyRdBlend(blendState, slot.vao); // FEAT-RD8 // FEAT-RD14
                prevBlend = blendState;
                curVao = slot.vao;
            }
            else if (curVao != slot.vao) // FEAT-RD14
            {
                rdgfx::bindVertexArray(slot.vao); // RDG1
                curVao = slot.vao;
            }
            if (batch.baseVertex != slot.curBaseVertex) // FEAT-RD14: >65536 vertex split path
            {
                rdgfx::bindVertexBuffer(slot.vbo); // RDG1
                const int byteOff = static_cast<int>(static_cast<size_t>(batch.baseVertex) * sizeof(RdVert));
                rdgfx::setVertexAttribute(0, 4, rdgfx::VertexAttrFormat::Float, false, sizeof(RdVert), byteOff + 0); // RDG1
                rdgfx::setVertexAttribute(1, 4, rdgfx::VertexAttrFormat::UnsignedByte, true, sizeof(RdVert), byteOff + 16); // RDG1
                rdgfx::setVertexAttribute(2, 2, rdgfx::VertexAttrFormat::Float, false, sizeof(RdVert), byteOff + 20); // RDG1
                rdgfx::setVertexAttribute(3, 1, rdgfx::VertexAttrFormat::Float, false, sizeof(RdVert), byteOff + 28); // FIX-E1b
                rdgfx::bindVertexBuffer(0u); // RDG1
                slot.curBaseVertex = batch.baseVertex;
            }
            if (drawProfOn) // PROBE-FG5
                g_fg5Prof.stateBindTicks += (fg5QpcNow() - fg5St2T0);
            const int64_t fg5U2T0 = drawProfOn ? fg5QpcNow() : 0; // PROBE-FG5
            int atstVal = (atst == 0u) ? 1 : static_cast<int>(atst); // FEAT-RD30: NEVER+AFAIL = single pass without discard
            int arefVal = static_cast<int>((test >> 4) & 0xFFull);
            if (rdgfx::hasUniform(rdgfx::Uniform::Atst)) // RDG1
                rdSetUniformInt(rdgfx::Uniform::Atst, atstVal); // RDG1
            if (rdgfx::hasUniform(rdgfx::Uniform::Aref)) // RDG1
                rdSetUniformInt(rdgfx::Uniform::Aref, arefVal); // RDG1
            if (rdgfx::hasUniform(rdgfx::Uniform::FixAlpha)) // FEAT-RD7 // RDG1
                rdSetUniformFloat(rdgfx::Uniform::FixAlpha, fixAlpha); // RDG1
            if (drawProfOn) // PROBE-FG5
                g_fg5Prof.uniformsTicks += (fg5QpcNow() - fg5U2T0);

            Fg10DrawRec *fg10RecPtr = nullptr; // FIX-FG10c
            if (fg10Record)
            {
                const int64_t fg10RecT0 = drawProfOn ? fg5QpcNow() : 0;
                fg10RecCache.draws.emplace_back();
                fg10RecPtr = &fg10RecCache.draws.back();
                fg10RecPtr->kickSerial = batch.kickSerial;
                fg10RecPtr->slotIdx = db.slotIdx;
                fg10RecPtr->first = batch.first;
                fg10RecPtr->count = batch.count;
                fg10RecPtr->baseVertex = batch.baseVertex;
                fg10RecPtr->batchCount = 1u;
                fg10RecPtr->depthTest = !(g_rdNoZTest || !zte || ztst == 1u);
                fg10RecPtr->depthMask = !((zbuf >> 32) & 1ull);
                fg10RecPtr->zBias = (g_rdZBias != 0.0f && rdgfx::hasUniform(rdgfx::Uniform::ZBias)) ? prevZBias : 0.0f;
                fg10RecPtr->colorMask = g_rdMaskCur;
                fg10RecPtr->blendState = blendState;
                fg10RecPtr->atstVal = atstVal;
                fg10RecPtr->arefVal = arefVal;
                fg10RecPtr->fixAlpha = fixAlpha;
                fg10RecPtr->afail = afail;
                fg10RecPtr->atst = atst;
                fg10RecPtr->zOff = ((zbuf >> 32) & 1ull) == 0ull;
                if (drawProfOn)
                    g_fg5Prof.fg10RecordTicks += (fg5QpcNow() - fg10RecT0);
            }
            { // FEAT-RD22
                const int64_t fg5ScT0 = drawProfOn ? fg5QpcNow() : 0; // PROBE-FG5
                uint64_t sc = 0ull;
                const bool scOk = ps2xRdLookupScissor(batch.kickSerial, sc);
                if (fg10RecPtr) { fg10RecPtr->scOk = scOk; fg10RecPtr->scRaw = sc; } // FEAT-FG10 // FIX-FG10c
                const bool scVis = applyScissor(sc, scOk);
                if (drawProfOn) // PROBE-FG5
                    g_fg5Prof.stateBindTicks += (fg5QpcNow() - fg5ScT0);
                if (!scVis)
                {
                    if (fg10RecPtr) fg10RecCache.draws.pop_back(); // FIX-FG10c
                    if (rdbDump) rdb3d(7); // PROBE-RD29
                    if (reasonDump && reasonPrinted < 30) rdReasonLog(7); // PROBE-RD59
                    ++s_scissorSkipped;
                    continue;
                }
                record3dBarScissor(sc, scOk); // FIX-T199b
                if (s_passLog)
                {
                    uint64_t xo2 = 0ull;
                    ps2xRdLookupXyoff(batch.kickSerial, xo2);
                    RdPassEnt e{};
                    e.fbp = static_cast<uint32_t>(frame & 0x1FFull);
                    e.xo = static_cast<uint32_t>(xo2 & 0xFFFFull);
                    e.yo = static_cast<uint32_t>((xo2 >> 32) & 0xFFFFull);
                    e.sx0 = static_cast<uint32_t>(sc & 0x7FFull);
                    e.sx1 = static_cast<uint32_t>((sc >> 16) & 0x7FFull);
                    e.sy0 = static_cast<uint32_t>((sc >> 32) & 0x7FFull);
                    e.sy1 = static_cast<uint32_t>((sc >> 48) & 0x7FFull);
                    e.vox = batch.vpO[0];
                    e.voy = batch.vpO[1];
                    int found = -1;
                    for (int pi = 0; pi < passN; ++pi)
                        if (passEnts[pi].fbp == e.fbp && passEnts[pi].xo == e.xo && passEnts[pi].yo == e.yo &&
                            passEnts[pi].sx0 == e.sx0 && passEnts[pi].sx1 == e.sx1 && passEnts[pi].sy0 == e.sy0 &&
                            passEnts[pi].sy1 == e.sy1 && passEnts[pi].vox == e.vox && passEnts[pi].voy == e.voy)
                        {
                            found = pi;
                            break;
                        }
                    if (found >= 0)
                        ++passEnts[found].n;
                    else if (passN < 8)
                    {
                        e.n = 1u;
                        passEnts[passN++] = e;
                    }
                }
            }
            if (rdgfx::hasUniform(rdgfx::Uniform::VpA) && rdgfx::hasUniform(rdgfx::Uniform::VpB)) // FEAT-RD21 // RDG1
            {
                const int64_t fg5VpT0 = drawProfOn ? fg5QpcNow() : 0; // PROBE-FG5
                static float s_lastOfx = 0.0f, s_lastOfy = 0.0f;
                static bool s_haveOff = false, s_loggedNoOff = false;
                uint64_t xo = 0ull;
                if (ps2xRdLookupXyoff(batch.kickSerial, xo))
                {
                    s_lastOfx = static_cast<float>(xo & 0xFFFFull);
                    s_lastOfy = static_cast<float>((xo >> 32) & 0xFFFFull);
                    s_haveOff = true;
                }
                else if (!s_haveOff && !s_loggedNoOff)
                {
                    s_loggedNoOff = true;
                    ps2xSafeLog("[rd] FEAT-RD21: no XYOFFSET for serial, using 0\n");
                }
                const bool vpOk = (batch.vpS[0] != 0.0f && batch.vpS[1] != 0.0f);
                const float vpA[4] = {batch.vpS[0], batch.vpS[1], batch.vpO[0], batch.vpO[1]};
                const float vpB[4] = {s_lastOfx, s_lastOfy, (g_ps2xWsMode != 1 && g_rdAspectK > 1.0f) ? g_rdAspectK : 1.0f, vpOk ? 1.0f : 0.0f};
                if (fg10RecPtr) { std::memcpy(fg10RecPtr->vpA, vpA, sizeof(vpA)); std::memcpy(fg10RecPtr->vpB, vpB, sizeof(vpB)); } // FEAT-FG10 // FIX-FG10c
                static float s_prevA[4] = {}, s_prevB[4] = {};
                static bool s_prevValid = false;
                if (!s_prevValid || std::memcmp(s_prevA, vpA, sizeof(vpA)) != 0 || std::memcmp(s_prevB, vpB, sizeof(vpB)) != 0)
                {
                    rdgfx::setUniformVec4(rdgfx::Uniform::VpA, vpA); // RDG1
                    rdgfx::setUniformVec4(rdgfx::Uniform::VpB, vpB); // RDG1
                    std::memcpy(s_prevA, vpA, sizeof(vpA));
                    std::memcpy(s_prevB, vpB, sizeof(vpB));
                    s_prevValid = true;
                    g_rdc.calls += 2;
                }
                if (drawProfOn) // PROBE-FG5
                    g_fg5Prof.uniformsTicks += (fg5QpcNow() - fg5VpT0);
            }

            int texVal = 0; // FEAT-RD3
            int tfxVal = 0;
            int tccVal = 0;
            if ((prim >> 4) & 1ull)
            {
                ps2xRdBt2SetKind(0); // PROBE-BT2
                const int64_t fg5TxT0 = drawProfOn ? fg5QpcNow() : 0; // PROBE-FG5
                const unsigned int texId = ps2xRdGetTextureForBatch(batch.kickSerial, tex0, texa); // FEAT-RD5
                if (drawProfOn) // PROBE-FG5
                    g_fg5Prof.texLookupTicks += (fg5QpcNow() - fg5TxT0);
                if (texId != 0u)
                {
                    const int64_t fg5TbT0 = drawProfOn ? fg5QpcNow() : 0; // PROBE-FG5
                    if (drawProfOn && g_rdc.bound != texId) // PROBE-FG5
                        ++g_fg5Prof.nTexBinds;
                    const uint32_t wms = static_cast<uint32_t>(clamp & 3ull);
                    const uint32_t wmt = static_cast<uint32_t>((clamp >> 2) & 3ull);
                    const uint32_t texP = (wms != 0u ? 1u : 0u) | (wmt != 0u ? 2u : 0u) | ((((tex1 >> 5) & 1ull) != 0ull) ? 4u : 0u) | ((((tex1 >> 6) & 7ull) != 0ull) ? 8u : 0u); // FEAT-FG10
                    rdBindTex(texId, texP); // FEAT-RD15
                    if (drawProfOn) // PROBE-FG5
                        g_fg5Prof.stateBindTicks += (fg5QpcNow() - fg5TbT0);
                    texVal = 1;
                    tfxVal = static_cast<int>((tex0 >> 35) & 3ull);
                    tccVal = static_cast<int>((tex0 >> 34) & 1ull);
                    if (fg10RecPtr) { fg10RecPtr->texId = texId; fg10RecPtr->texParams = texP; fg10RecPtr->texVal = texVal; fg10RecPtr->tfxVal = tfxVal; fg10RecPtr->tccVal = tccVal; } // FEAT-FG10 // FIX-FG10c
                }
            }
            {
                const int64_t fg5U3T0 = drawProfOn ? fg5QpcNow() : 0; // PROBE-FG5
                if (rdgfx::hasUniform(rdgfx::Uniform::Tex)) // RDG1
                    rdSetUniformInt(rdgfx::Uniform::Tex, texVal); // RDG1
                if (rdgfx::hasUniform(rdgfx::Uniform::Tfx)) // RDG1
                    rdSetUniformInt(rdgfx::Uniform::Tfx, tfxVal); // RDG1
                if (rdgfx::hasUniform(rdgfx::Uniform::Tcc)) // RDG1
                    rdSetUniformInt(rdgfx::Uniform::Tcc, tccVal); // RDG1
                if (drawProfOn) // PROBE-FG5
                    g_fg5Prof.uniformsTicks += (fg5QpcNow() - fg5U3T0);
            }

            const uint32_t fge = static_cast<uint32_t>((batch.prim >> 5) & 1ull); // FIX-E1c
            float minFog = 1e30f; // FIX-E1d
            float maxFog = -1e30f; // FIX-E1d
            float meanFog = 0.0f; // FIX-E1d
            uint32_t sampleCount = 0; // FIX-E1d

            if (fge) // FIX-E1d
            {
                const std::vector<RdVert> &pv = !g_rd24Verts[db.slotIdx].empty() ? g_rd24Verts[db.slotIdx] : g_rdGpu.pendingVerts[db.slotIdx];
                const std::vector<uint16_t> &pi = g_rd24Idx[db.slotIdx];
                const std::vector<uint32_t> &pind = g_rdGpu.pendingIndices[db.slotIdx];
                const size_t endI = static_cast<size_t>(batch.first) + batch.count;
                double sumFog = 0.0;

                if (g_rdFogLog)
                {
                    if (!pi.empty() && endI <= pi.size())
                    {
                        for (size_t k = batch.first; k < endI; ++k)
                        {
                            const uint32_t vi = static_cast<uint32_t>(pi[k]) + batch.baseVertex;
                            if (vi < pv.size())
                            {
                                const float f = pv[vi].fog;
                                if (f < minFog) minFog = f;
                                if (f > maxFog) maxFog = f;
                                sumFog += f;
                                ++sampleCount;
                            }
                        }
                    }
                    else if (!pind.empty() && endI <= pind.size())
                    {
                        for (size_t k = batch.first; k < endI; ++k)
                        {
                            const uint32_t vi = pind[k] + batch.baseVertex;
                            if (vi < pv.size())
                            {
                                const float f = pv[vi].fog;
                                if (f < minFog) minFog = f;
                                if (f > maxFog) maxFog = f;
                                sumFog += f;
                                ++sampleCount;
                            }
                        }
                    }
                    else if (endI <= pv.size())
                    {
                        for (size_t k = batch.first; k < endI; ++k)
                        {
                            const float f = pv[k].fog;
                            if (f < minFog) minFog = f;
                            if (f > maxFog) maxFog = f;
                            sumFog += f;
                            ++sampleCount;
                        }
                    }
                    if (sampleCount > 0)
                        meanFog = static_cast<float>(sumFog / sampleCount);
                }
                else if (!rdFogZeroEnvEnabled())
                {
                    if (!pi.empty() && endI <= pi.size())
                    {
                        for (size_t k = batch.first; k < endI; ++k)
                        {
                            const uint32_t vi = static_cast<uint32_t>(pi[k]) + batch.baseVertex;
                            if (vi < pv.size() && pv[vi].fog > 0.0f)
                            {
                                maxFog = pv[vi].fog;
                                break;
                            }
                        }
                    }
                    else if (!pind.empty() && endI <= pind.size())
                    {
                        for (size_t k = batch.first; k < endI; ++k)
                        {
                            const uint32_t vi = pind[k] + batch.baseVertex;
                            if (vi < pv.size() && pv[vi].fog > 0.0f)
                            {
                                maxFog = pv[vi].fog;
                                break;
                            }
                        }
                    }
                    else if (endI <= pv.size())
                    {
                        for (size_t k = batch.first; k < endI; ++k)
                        {
                            if (pv[k].fog > 0.0f)
                            {
                                maxFog = pv[k].fog;
                                break;
                            }
                        }
                    }
                }
            }

            if (rdFogEnvEnabled() && fge && (maxFog > 0.0f || rdFogZeroEnvEnabled())) // FIX-E1d
            {
                const float r = static_cast<float>(batch.fogcol & 0xFFu) / 255.0f;
                const float g = static_cast<float>((batch.fogcol >> 8) & 0xFFu) / 255.0f;
                const float b = static_cast<float>((batch.fogcol >> 16) & 0xFFu) / 255.0f;
                rdSetFog(r, g, b, 1.0f);
                if (fg10RecPtr) { fg10RecPtr->fog[0] = r; fg10RecPtr->fog[1] = g; fg10RecPtr->fog[2] = b; fg10RecPtr->fog[3] = 1.0f; } // FEAT-FG10 // FIX-FG10c
            }
            else
            {
                rdSetFog(0.0f, 0.0f, 0.0f, 0.0f);
            }

            if (g_rdFogLog) // PROBE-E1c
            {
                struct FogTopBatch {
                    uint32_t idx = 0;
                    uint32_t verts = 0;
                    float minFog = 0.0f;
                    float maxFog = 0.0f;
                    float meanFog = 0.0f;
                    uint64_t prim = 0;
                    uint32_t tex0low = 0;
                };
                static uint32_t s_fogBatches = 0;
                static uint32_t s_fogAllZero = 0;
                static uint32_t s_fogAllOne = 0;
                static uint32_t s_fogVarying = 0;
                static FogTopBatch s_fogTop[6]{};
                static uint32_t s_fogTopCount = 0;
                static std::chrono::steady_clock::time_point s_fogLastTime{};

                if (fge && sampleCount > 0) // FIX-E1d
                {
                    ++s_fogBatches;
                    if (maxFog <= 0.0f)
                        ++s_fogAllZero;
                    if (minFog >= 1.0f)
                        ++s_fogAllOne;
                    if (minFog < maxFog)
                        ++s_fogVarying;

                    FogTopBatch cur;
                    cur.idx = static_cast<uint32_t>(&db - g_rdGpu.drawBatches.data());
                    cur.verts = batch.count;
                    cur.minFog = minFog;
                    cur.maxFog = maxFog;
                    cur.meanFog = meanFog;
                    cur.prim = prim;
                    cur.tex0low = static_cast<uint32_t>(tex0 & 0xFFFFFFFFull);

                    if (s_fogTopCount < 6)
                    {
                        s_fogTop[s_fogTopCount++] = cur;
                        std::sort(s_fogTop, s_fogTop + s_fogTopCount, [](const FogTopBatch &a, const FogTopBatch &b) {
                            return a.verts > b.verts;
                        });
                    }
                    else if (cur.verts > s_fogTop[5].verts)
                    {
                        s_fogTop[5] = cur;
                        std::sort(s_fogTop, s_fogTop + 6, [](const FogTopBatch &a, const FogTopBatch &b) {
                            return a.verts > b.verts;
                        });
                    }
                }

                const auto nowFog = std::chrono::steady_clock::now();
                if (s_fogLastTime.time_since_epoch().count() == 0)
                {
                    s_fogLastTime = nowFog;
                }
                else if (nowFog - s_fogLastTime >= std::chrono::seconds(1))
                {
                    char topBuf[512] = "";
                    int topLen = 0;
                    for (uint32_t i = 0; i < s_fogTopCount; ++i)
                    {
                        const FogTopBatch &tb = s_fogTop[i];
                        topLen += std::snprintf(topBuf + topLen, sizeof(topBuf) - topLen,
                                                "%s%u:%u:%.2f/%.2f/%.2f:%llx:%x",
                                                (i == 0 ? "" : ", "),
                                                tb.idx, tb.verts, tb.minFog, tb.maxFog, tb.meanFog,
                                                static_cast<unsigned long long>(tb.prim), tb.tex0low);
                    }
                    ps2xSafeLog("[foglog] fgeBatches=%u allZero=%u allOne=%u varying=%u top=[%s]\n",
                                s_fogBatches, s_fogAllZero, s_fogAllOne, s_fogVarying, topBuf);
                    s_fogBatches = 0;
                    s_fogAllZero = 0;
                    s_fogAllOne = 0;
                    s_fogVarying = 0;
                    s_fogTopCount = 0;
                    s_fogLastTime = nowFog;
                }
            }

            if (rd24Dump) // PROBE-RD24
            {
                const std::vector<RdVert> &pv = g_rd24Verts[db.slotIdx];
                const std::vector<uint16_t> &pi = g_rd24Idx[db.slotIdx];
                const float fbWf = fbSize[0], fbHf = fbSize[1];
                uint64_t xo24 = 0ull, sc24 = 0ull;
                ps2xRdLookupXyoff(batch.kickSerial, xo24);
                ps2xRdLookupScissor(batch.kickSerial, sc24);
                const float offx = static_cast<float>(xo24 & 0xFFFFull);
                const float offy = static_cast<float>((xo24 >> 32) & 0xFFFFull);
                float bx0 = 1e30f, by0 = 1e30f, bx1 = -1e30f, by1 = -1e30f;
                float zmin = 1e30f, zmax = -1e30f, wmin = 1e30f;
                uint32_t vmin = 0xFFFFFFFFu, vmax = 0u;
                const size_t endI = static_cast<size_t>(batch.first) + batch.count;
                if (endI <= pi.size() && batch.vpS[0] != 0.0f && batch.vpS[1] != 0.0f)
                {
                    for (size_t k = batch.first; k < endI; ++k)
                    {
                        const uint32_t vi = static_cast<uint32_t>(pi[k]) + batch.baseVertex;
                        if (vi >= pv.size())
                            continue;
                        vmin = std::min(vmin, vi);
                        vmax = std::max(vmax, vi);
                        const float *p = pv[vi].pos;
                        const float pw = p[3];
                        if (pw <= 0.0f)
                            continue;
                        const float px = (p[0] * batch.vpS[0] + pw * batch.vpO[0] - pw * offx * (1.0f / 16.0f)) / pw;
                        const float py = (p[1] * batch.vpS[1] + pw * batch.vpO[1] - pw * offy * (1.0f / 16.0f)) / pw;
                        bx0 = std::min(bx0, px); bx1 = std::max(bx1, px);
                        by0 = std::min(by0, py); by1 = std::max(by1, py);
                        const float zw = p[2] / pw;
                        zmin = std::min(zmin, zw); zmax = std::max(zmax, zw);
                        wmin = std::min(wmin, pw);
                    }
                }
                if (bx1 >= bx0 && by1 >= by0)
                {
                    bx0 = std::max(0.0f, std::min(bx0, fbWf)); bx1 = std::max(0.0f, std::min(bx1, fbWf));
                    by0 = std::max(0.0f, std::min(by0, fbHf)); by1 = std::max(0.0f, std::min(by1, fbHf));
                    const float area = (bx1 - bx0) * (by1 - by0);
                    const bool big = area > 0.30f * fbWf * fbHf;
                    char buf[512];
                    std::snprintf(buf, sizeof(buf),
                                  "[%s] serial=%08x verts=%u tris=%u bbox=%d,%d-%d,%d prim=%llx test=%llx alpha=%llx frame=%llx zbuf=%llx tex0=%llx xyoff=%llx scis=%llx zmin=%.4f zmax=%.4f wmin=%.3f\n",
                                  big ? "rdbig" : "rdref", batch.kickSerial,
                                  (vmax >= vmin && vmin != 0xFFFFFFFFu) ? (vmax - vmin + 1u) : 0u, batch.count / 3u,
                                  static_cast<int>(bx0), static_cast<int>(by0), static_cast<int>(bx1), static_cast<int>(by1),
                                  (unsigned long long)prim, (unsigned long long)test, (unsigned long long)alpha,
                                  (unsigned long long)frame, (unsigned long long)zbuf, (unsigned long long)tex0,
                                  (unsigned long long)xo24, (unsigned long long)sc24,
                                  zmin, zmax, wmin);
                    if (big)
                    {
                        if (rd24BigN < 12)
                        {
                            ++rd24BigN;
                            ps2xSafeLog("%s", buf);
                        }
                    }
                    else
                        rd24Ref.emplace_back(buf);
                }
            }
            if (rdbDump) rdb3d(0); // PROBE-RD29
            if (reasonDump && reasonPrinted < 30) rdReasonLog(0); // PROBE-RD59
            if (camDump) // PROBE-RD26
            {
                const std::vector<RdVert> &pv = g_rd24Verts[db.slotIdx];
                const std::vector<uint16_t> &pi = g_rd24Idx[db.slotIdx];
                uint64_t xoC = 0ull;
                ps2xRdLookupXyoff(batch.kickSerial, xoC);
                const float offx = static_cast<float>(xoC & 0xFFFFull);
                const float offy = static_cast<float>((xoC >> 32) & 0xFFFFull);
                float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
                const size_t endI = static_cast<size_t>(batch.first) + batch.count;
                if (endI <= pi.size() && batch.vpS[0] != 0.0f && batch.vpS[1] != 0.0f)
                {
                    for (size_t k = batch.first; k < endI; ++k)
                    {
                        const uint32_t vi = static_cast<uint32_t>(pi[k]) + batch.baseVertex;
                        if (vi >= pv.size())
                            continue;
                        const float *pp = pv[vi].pos;
                        const float pw = pp[3];
                        if (pw <= 0.0f)
                            continue;
                        const float px = (pp[0] * batch.vpS[0] + pw * batch.vpO[0] - pw * offx * (1.0f / 16.0f)) / pw;
                        const float py = (pp[1] * batch.vpS[1] + pw * batch.vpO[1] - pw * offy * (1.0f / 16.0f)) / pw;
                        x0 = std::min(x0, px); x1 = std::max(x1, px);
                        y0 = std::min(y0, py); y1 = std::max(y1, py);
                    }
                }
                const bool hb = (x1 >= x0 && y1 >= y0);
                if (hb)
                {
                    x0 = std::max(0.0f, std::min(x0, fbSize[0])); x1 = std::max(0.0f, std::min(x1, fbSize[0]));
                    y0 = std::max(0.0f, std::min(y0, fbSize[1])); y1 = std::max(0.0f, std::min(y1, fbSize[1]));
                }
                g_camTl.add3d(batch.camHash, batch.kickSerial, batch.count / 3u, x0, y0, x1, y1, hb);
            }
            ++drawn3dThisFrame; // FEAT-RD34
            if (s_abeFilter.active) // PROBE-E3a
                ++s_abeDrawn3dSec;
            if (s_texFilter.active) // PROBE-E3d
                ++s_texDrawn3dSec;
            if (batch.kickSerial < min3dSerial) min3dSerial = batch.kickSerial; // PROBE-RD62
            if (batch.kickSerial > max3dSerial) max3dSerial = batch.kickSerial; // PROBE-RD62
            auto probeE9aLog = [&]() { // PROBE-E9a
                if (!s_panoLog)
                    return;
                const uint32_t curTbp = static_cast<uint32_t>(tex0 & 0x3FFFull);
                const uint32_t bTbp = static_cast<uint32_t>(batch.tex0 & 0x3FFFull);
                const uint32_t curTexW = 1u << ((tex0 >> 26) & 0xFull);
                const uint32_t bTexW = 1u << ((batch.tex0 >> 26) & 0xFull);
                const bool isTbpMatch = (curTbp == 0x3300u || bTbp == 0x3300u);
                const bool isAlphaMatch = (((alpha & 0xFFull) == 0x44ull || (batch.alpha & 0xFFull) == 0x44ull) &&
                                           (curTexW == 256u || bTexW == 256u) && atst == 0u && ate == 1u);
                if (!isTbpMatch && !isAlphaMatch)
                    return;

                const auto now = std::chrono::steady_clock::now();
                if (s_panoSecStart.time_since_epoch().count() == 0)
                {
                    s_panoSecStart = now;
                }
                else if (now - s_panoSecStart >= std::chrono::seconds(1))
                {
                    s_panoSecStart = now;
                    s_panoLinesSec = 0;
                    s_panoSeenThisSec.clear();
                }
                if (s_panoLinesSec >= 40u)
                    return;

                const auto key = std::make_tuple(curTbp, test, alpha, batch.count);
                for (const auto &k : s_panoSeenThisSec)
                {
                    if (k == key)
                        return;
                }
                s_panoSeenThisSec.push_back(key);
                ++s_panoLinesSec;

                int sk = -1, dk = -1, eq = -1;
                if (blendState > 0)
                {
                    const int code = blendState - 1;
                    sk = code / 128;
                    dk = (code / 16) & 7;
                    eq = code & 3;
                }

                const std::vector<RdVert> &pv = !g_rd24Verts[db.slotIdx].empty() ? g_rd24Verts[db.slotIdx] : g_rdGpu.pendingVerts[db.slotIdx];
                const std::vector<uint16_t> &pi = g_rd24Idx[db.slotIdx];
                const std::vector<uint32_t> &pind = g_rdGpu.pendingIndices[db.slotIdx];
                uint32_t vi0 = 0, vi1 = 0;
                bool haveV0 = false, haveV1 = false;
                if (!pi.empty())
                {
                    if (batch.first < pi.size())
                    {
                        vi0 = static_cast<uint32_t>(pi[batch.first]) + batch.baseVertex;
                        haveV0 = (vi0 < pv.size());
                    }
                    if (batch.first + 1 < pi.size())
                    {
                        vi1 = static_cast<uint32_t>(pi[batch.first + 1]) + batch.baseVertex;
                        haveV1 = (vi1 < pv.size());
                    }
                }
                else if (!pind.empty())
                {
                    if (batch.first < pind.size())
                    {
                        vi0 = pind[batch.first] + batch.baseVertex;
                        haveV0 = (vi0 < pv.size());
                    }
                    if (batch.first + 1 < pind.size())
                    {
                        vi1 = pind[batch.first + 1] + batch.baseVertex;
                        haveV1 = (vi1 < pv.size());
                    }
                }
                else
                {
                    if (batch.first < pv.size())
                    {
                        vi0 = batch.first;
                        haveV0 = true;
                    }
                    if (batch.first + 1 < pv.size())
                    {
                        vi1 = batch.first + 1;
                        haveV1 = true;
                    }
                }

                auto getFogU8 = [](float f) -> uint32_t {
                    if (f <= 0.0f) return 0u;
                    if (f <= 1.0f) return static_cast<uint32_t>(f * 255.0f + 0.5f);
                    return static_cast<uint32_t>(f + 0.5f);
                };
                const uint32_t F0 = haveV0 ? getFogU8(pv[vi0].fog) : 0u;
                const uint32_t F1 = haveV1 ? getFogU8(pv[vi1].fog) : 0u;
                const uint8_t r0 = haveV0 ? pv[vi0].rgba[0] : 0;
                const uint8_t g0 = haveV0 ? pv[vi0].rgba[1] : 0;
                const uint8_t b0 = haveV0 ? pv[vi0].rgba[2] : 0;
                const uint8_t a0 = haveV0 ? pv[vi0].rgba[3] : 0;
                const int fogOn = (haveV0 && F0 < 255u) || (haveV1 && F1 < 255u) ? 1 : 0;

                ps2xSafeLog("[pano] tbp=%x test=%llx atst=%u afail=%u ate=%u blendState=%d sk=%d dk=%d eq=%d fixAlpha=%f maskPacked=%x depthMask=%d fogOn=%d fogcol=%x fogNearFar=none verts=%u F0=%u F1=%u texAlphaMode=tcc%d_tfx%d uAtst=%d uAref=%d uAfail=%u uFixAlpha=%f uTex=%d uTfx=%d uTcc=%d rgba0=%02x%02x%02x%02x\n",
                            curTbp,
                            static_cast<unsigned long long>(test),
                            atst,
                            static_cast<unsigned int>(afail),
                            ate,
                            blendState,
                            sk, dk, eq,
                            fixAlpha,
                            static_cast<unsigned int>(g_rdMaskCur),
                            g_rdc.depthMask,
                            fogOn,
                            static_cast<unsigned int>(batch.fogcol),
                            batch.count,
                            F0, F1,
                            tccVal, tfxVal,
                            atstVal, arefVal,
                            static_cast<unsigned int>(afail),
                            fixAlpha,
                            texVal, tfxVal, tccVal,
                            r0, g0, b0, a0);
            };

            if (drawProfOn) // PROBE-FG5
            {
                ++g_fg5Prof.nBatches;
                const uint64_t fg5FogKey = fge ? (0x1000000ull | (static_cast<uint64_t>(batch.fogcol) & 0xFFFFFFull)) : 0ull;
                if (fg5PrevValid)
                {
                    if (tex0 != fg5PrevTex0) ++g_fg5Prof.chgTex;
                    if (alpha != fg5PrevAlpha) ++g_fg5Prof.chgAlpha;
                    if (test != fg5PrevTest) ++g_fg5Prof.chgTest;
                    if (prim != fg5PrevPrim) ++g_fg5Prof.chgPrim;
                    if (zbuf != fg5PrevZbuf) ++g_fg5Prof.chgZbuf;
                    if (fg5FogKey != fg5PrevFog) ++g_fg5Prof.chgFog;
                }
                fg5PrevValid = true;
                fg5PrevTex0 = tex0;
                fg5PrevAlpha = alpha;
                fg5PrevTest = test;
                fg5PrevPrim = prim;
                fg5PrevZbuf = zbuf;
                fg5PrevFog = fg5FogKey;
                g_fg5In3d = true;
            }
            if (afail != 0) // FEAT-RD30
            {
                const int sMask = g_rdMaskCur;
                const int sDepth = g_rdc.depthMask;
                const bool zOff = ((zbuf >> 32) & 1ull) == 0ull;
                const int zero = 0, one = 1;
                if (atst == 0u)
                {
                    rdApplyAfailWrites(afail, zOff, sMask);
                    probeE9aLog(); // PROBE-E9a
                    rdDrawElems(batch.first, batch.count); // FIX-RD90
                    ++g_rdAfailNever;
                }
                else
                {
                    probeE9aLog(); // PROBE-E9a
                    rdDrawElems(batch.first, batch.count); // FIX-RD90
                    if (rdgfx::hasUniform(rdgfx::Uniform::AtInvert)) // RDG1
                        rdSetUniformInt(rdgfx::Uniform::AtInvert, one); // RDG1
                    rdApplyAfailWrites(afail, zOff, sMask);
                    probeE9aLog(); // PROBE-E9a
                    rdDrawElems(batch.first, batch.count); // FIX-RD90
                    if (rdgfx::hasUniform(rdgfx::Uniform::AtInvert)) // RDG1
                        rdSetUniformInt(rdgfx::Uniform::AtInvert, zero); // RDG1
                    ++g_rdAfail2Pass;
                }
                rdSetMaskPacked(sMask);
                rdDepthMask(sDepth != 0);
            }
            else
            {
                probeE9aLog(); // PROBE-E9a
                rdDrawElems(batch.first, batch.count); // FEAT-RD14 // FIX-RD90
            }
            g_fg5In3d = false; // PROBE-FG5
            }
            if (stateCacheOn) flushPending3d(); // FEAT-FG6
            if (fg10Record) // FEAT-FG10 // FIX-FG10c
            {
                const int64_t fg10RecT0 = drawProfOn ? fg5QpcNow() : 0;
                fg10RecCache.gen3d = g_rdGpu.last3dSeq;
                fg10RecCache.gen2d = g_rdGpu.last2dSeq;
                fg10RecCache.rw = rw;
                fg10RecCache.rh = rh;
                fg10RecCache.vx = vx;
                fg10RecCache.vy = vy;
                fg10RecCache.vw = vw;
                fg10RecCache.vh = vh;
                std::memcpy(fg10RecCache.flip, g_rdGpu.flip, sizeof(g_rdGpu.flip));
                fg10RecCache.aspectK = fg10AspectK;
                fg10RecCache.min3dSerial = min3dSerial;
                fg10RecCache.max3dSerial = max3dSerial;
                for (size_t i = 0; i < kRdSlotCount; ++i) // FIX-FG10b
                    fg10RecCache.slotSeq[i] = g_rdGpu.slots[i].seq;
                fg10RecCache.valid = true;
                s_fg10ReadIdx ^= 1u;
                if (drawProfOn)
                    g_fg5Prof.fg10RecordTicks += (fg5QpcNow() - fg10RecT0);
            }
            }
        }
        if (pace2On) // PROBE-PACE2
            g_pace2Rd.b3 -= (g_pace2Rd.b4 - pace2B4Before3d);
        if (rd24Dump) // PROBE-RD24
        {
            const size_t nRef = std::min<size_t>(3u, rd24Ref.size());
            for (size_t r = 0; r < nRef; ++r)
            {
                const size_t pick = r + static_cast<size_t>(std::rand()) % (rd24Ref.size() - r);
                std::swap(rd24Ref[r], rd24Ref[pick]);
                ps2xSafeLog("%s", rd24Ref[r].c_str());
            }
        }
        { // FEAT-RD36: drop next frame's full-screen clear from the 2D tail
            const bool tvFxOn = rdTvFxOn(); // FIX-TV
            const float vpW = (fbSize[0] > 0.0f) ? fbSize[0] : 512.0f;
            const float vpH = (fbSize[1] > 0.0f) ? fbSize[1] : 448.0f;
            for (size_t k = i2d; k < n2d; ++k)
            {
                const Rd2DBatch &b = g_rdGpu.local2dBatches[k];
                if (b.count == 0u)
                    continue;
                if (((b.prim >> 4) & 1ull) != 0ull)
                    continue;
                const uint64_t ptype = b.prim & 7ull;
                if (ptype != 6ull && ptype != 3ull && ptype != 4ull && ptype != 5ull)
                    continue;
                if (((b.frame >> 32) & 0xFFFFFFull) != 0ull)
                    continue;
                if (writesNoColour(b.test, (b.frame >> 32) & 0xFFFFFFFFull)) // FIX-E8b
                    continue;
                const bool abeOff = ((b.prim >> 6) & 1ull) == 0ull;
                static const bool s_tailFadeFix = [] { const char *e = std::getenv("PS2X_RD_TAILFADE_FIX"); return !e || e[0] != '0'; }(); // FIX-T210
                if (s_tailFadeFix && !abeOff) // FIX-T210
                    continue;
                const bool alphaReplace = (b.alpha & 0xFFull) == 0x44ull;
                if (!abeOff && !alphaReplace)
                    continue;
                static const bool s_keepFade = [] { const char *e = std::getenv("PS2X_RD_KEEPFADE"); return !e || e[0] != '0'; }();
                const bool isFadeQuad = ((b.prim >> 6) & 1ull) && (b.test & 1ull) && (((b.test >> 1) & 7ull) == 6ull) &&
                                        (((b.test >> 4) & 0xFFull) == 0ull);
                if (s_keepFade && isFadeQuad) continue; // FIX-TR11
                float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
                uint8_t maxA = 0u;
                const size_t e2 = std::min<size_t>(static_cast<size_t>(b.first) + b.count, g_rdGpu.local2dScratch.size());
                for (size_t vi = b.first; vi < e2; ++vi)
                {
                    const RdVert &v = g_rdGpu.local2dScratch[vi];
                    x0 = std::min(x0, v.pos[0]); x1 = std::max(x1, v.pos[0]);
                    y0 = std::min(y0, v.pos[1]); y1 = std::max(y1, v.pos[1]);
                    if (v.rgba[3] > maxA)
                        maxA = v.rgba[3];
                }
                if (x1 < x0 || y1 < y0)
                    continue;
                x0 = std::max(0.0f, std::min(x0, vpW)); x1 = std::max(0.0f, std::min(x1, vpW));
                y0 = std::max(0.0f, std::min(y0, vpH)); y1 = std::max(0.0f, std::min(y1, vpH));
                if ((x1 - x0) * (y1 - y0) < 0.90f * vpW * vpH)
                    continue;
                if (!abeOff && maxA < 0x80u)
                    continue;
                if (tvFxOn) // FIX-TV
                {
                    bool hasTvQuadAfter = false;
                    for (size_t m = k + 1u; m < n2d; ++m)
                    {
                        const Rd2DBatch &bt = g_rdGpu.local2dBatches[m];
                        float tx0 = 0.0f, ty0 = 0.0f, tx1 = 0.0f, ty1 = 0.0f;
                        if (rdIsNonFullE00Batch(bt, g_rdGpu.local2dScratch, vpW, vpH, true, tx0, ty0, tx1, ty1))
                        {
                            hasTvQuadAfter = true;
                            break;
                        }
                    }
                    if (hasTvQuadAfter)
                        continue;
                }
                const bool sparedByT210 = s_tailFadeFix && !abeOff; // FIX-T210
                if (sparedByT210) // FIX-T210
                    continue;
                n2d = k;
                ++s_tailClearsDropped;
                break;
            }
        }
        if (s_rdBarsOn && cutsceneActive && barsHaveBand && rw > 0 && rh > 0 && fbSize[1] > 0.0f) // FIX-T199b // FIX-T201d
        {
            const float ye = std::min(barsY1 + 1.0f, fbSize[1]);
            const float bt = static_cast<float>(vy) + (1.0f - ye / fbSize[1]) * static_cast<float>(vh);
            const float tp = static_cast<float>(vy) + (1.0f - barsY0 / fbSize[1]) * static_cast<float>(vh);
            const int rBt = std::max(0, std::min(rh, static_cast<int>(std::floor(bt))));
            const int rTp = std::max(0, std::min(rh, static_cast<int>(std::ceil(tp))));
            const bool needTop = (barsY0 >= 8.0f && rTp < rh);
            const bool needBot = (barsY1 <= fbSize[1] - 9.0f && rBt > 0);
            if (needTop || needBot)
            {
                static unsigned int s_rdBarsVao = 0u;
                static unsigned int s_rdBarsVbo = 0u;
                if (s_rdBarsVao == 0u)
                {
                    s_rdBarsVao = rdgfx::createVertexArray();
                    s_rdBarsVbo = rdgfx::createVertexBuffer(nullptr, static_cast<int>(6 * sizeof(RdVert)), true);
                    rdgfx::bindVertexArray(s_rdBarsVao);
                    rdgfx::bindVertexBuffer(s_rdBarsVbo);
                    rdgfx::setVertexAttribute(0, 4, rdgfx::VertexAttrFormat::Float, false, sizeof(RdVert), 0);
                    rdgfx::enableVertexAttribute(0);
                    rdgfx::setVertexAttribute(1, 4, rdgfx::VertexAttrFormat::UnsignedByte, true, sizeof(RdVert), 16);
                    rdgfx::enableVertexAttribute(1);
                    rdgfx::setVertexAttribute(2, 2, rdgfx::VertexAttrFormat::Float, false, sizeof(RdVert), 20);
                    rdgfx::enableVertexAttribute(2);
                    rdgfx::setVertexAttribute(3, 1, rdgfx::VertexAttrFormat::Float, false, sizeof(RdVert), 28);
                    rdgfx::enableVertexAttribute(3);
                    rdgfx::bindVertexBuffer(0u);
                    rdgfx::bindVertexArray(0u);
                }
                const float qw = (fbSize[0] > 0.0f) ? fbSize[0] : 512.0f;
                const float qh = fbSize[1];
                const RdVert barVerts[6] = {
                    {{0.0f, 0.0f, 0.0f, 1.0f}, {0, 0, 0, 255}, {0.0f, 0.0f}, 0.0f},
                    {{qw, 0.0f, 0.0f, 1.0f}, {0, 0, 0, 255}, {1.0f, 0.0f}, 0.0f},
                    {{0.0f, qh, 0.0f, 1.0f}, {0, 0, 0, 255}, {0.0f, 1.0f}, 0.0f},
                    {{qw, 0.0f, 0.0f, 1.0f}, {0, 0, 0, 255}, {1.0f, 0.0f}, 0.0f},
                    {{qw, qh, 0.0f, 1.0f}, {0, 0, 0, 255}, {1.0f, 1.0f}, 0.0f},
                    {{0.0f, qh, 0.0f, 1.0f}, {0, 0, 0, 255}, {0.0f, 1.0f}, 0.0f},
                };
                rdgfx::updateVertexBuffer(s_rdBarsVbo, barVerts, static_cast<int>(sizeof(barVerts)), 0);
                rdgfx::setViewport(0, 0, rw, rh);
                rdgfx::setScissorTest(true);
                rdDepthTest(false);
                rdDepthMask(false);
                rdgfx::setBlend(false);
                prevBlend = -1;
                rdgfx::setColorMask(true, true, true, true);
                g_rdMaskCur = 15;
                if (rdgfx::hasUniform(rdgfx::Uniform::Tex)) rdSetUniformInt(rdgfx::Uniform::Tex, 0);
                if (rdgfx::hasUniform(rdgfx::Uniform::Atst)) rdSetUniformInt(rdgfx::Uniform::Atst, 1);
                if (rdgfx::hasUniform(rdgfx::Uniform::FixAlpha)) rdSetUniformFloat(rdgfx::Uniform::FixAlpha, -1.0f);
                rdSetFog(0.0f, 0.0f, 0.0f, 0.0f);
                mode2d = 1;
                if (rdgfx::hasUniform(rdgfx::Uniform::Mode2d)) rdSetUniformInt(rdgfx::Uniform::Mode2d, 1);
                rdgfx::bindVertexArray(s_rdBarsVao);
                if (needTop)
                {
                    rdgfx::setScissorRect(0, rTp, rw, rh - rTp);
                    rdgfx::drawArrays(rdgfx::PrimitiveTopology::Triangles, 0, 6);
                }
                if (needBot)
                {
                    rdgfx::setScissorRect(0, 0, rw, rBt);
                    rdgfx::drawArrays(rdgfx::PrimitiveTopology::Triangles, 0, 6);
                }
                rdgfx::bindVertexArray(0u);
                curVao = 0u;
                mode2d = 0;
                if (rdgfx::hasUniform(rdgfx::Uniform::Mode2d)) rdSetUniformInt(rdgfx::Uniform::Mode2d, 0);
                rdgfx::setViewport(vx, vy, vw, vh);
                if (boxClipped)
                    rdgfx::setScissorRect(vx, vy, vw, vh);
                else
                    rdgfx::setScissorTest(false);
                scisOn = false;
            }
        }
        if (g_rdZBias != 0.0f && rdgfx::hasUniform(rdgfx::Uniform::ZBias) && prevZBias != 0.0f) // PROBE-RD59 // RDG1
        {
            prevZBias = 0.0f;
            rdSetUniformFloat(rdgfx::Uniform::ZBias, prevZBias); // RDG1
        }
        const int64_t fg5Tail2dT0 = drawProfOn ? fg5QpcNow() : 0; // PROBE-FG5
        if (!deferred2d.empty()) // FIX-RD63
        {
            Pace2Scope pace2B4DefScope(g_pace2Rd.b4, pace2On); // PROBE-PACE2
            mode2d = 1;
            if (rdgfx::hasUniform(rdgfx::Uniform::Mode2d)) // RDG1
                rdSetUniformInt(rdgfx::Uniform::Mode2d, mode2d); // RDG1
            rdDepthTest(false);
            rdDepthMask(false);
            rdSetFog(0.0f, 0.0f, 0.0f, 0.0f); // FIX-E1c
            rdgfx::bindVertexArray(g_rdGpu.vao2d); // RDG1
            for (size_t idx : deferred2d)
            {
                const Rd2DBatch &b0 = g_rdGpu.local2dBatches[idx];
                drawLetterboxBarsIfCopy(b0); // FIX-T199e
                if (((b0.prim >> 57) & 1ull) != 0ull) // FIX-T199e: kept only for bar detection; skip drawing copy
                    continue;
                if (!allow2dIdx(idx)) // PROBE-RD83
                    continue;
                const RdDofKind dofKindDef = rdDofNative2dOn() ? rdClassifyDofBatch(b0.prim, b0.tex0, b0.frame, b0.alpha, b0.test) : kDofNone; // FIX-T181
                if (rdDofSkipOn() && !rdDofNative2dOn() && rdIsDofSkipBatch(b0.prim, b0.tex0, b0.frame, b0.alpha, b0.test)) // FIX-T146 // FIX-T181
                {
                    continue;
                }
                if (dofKindDef != kDofNone) // FIX-T191: PS2X_RD_DOF!=0 skips MASK/COPY/COMPOSITE; runs blur at first COMPOSITE
                {
                    if (dofKindDef == kDofComposite)
                        runHybridDofIfFirst();
                    continue;
                }
                if (!applyScissor(b0.scissor, true))
                    continue;
                emit2dBatch(idx, b0, b0.count, idx + 1, true, false);
            }
#ifdef _WIN32
            if (g_rdAlwaysFunc)
            {
                rdgfx::setDepthFunc(rdgfx::DepthFunc::Lequal); // RDG1
                g_rdAlwaysFunc = 0; // FIX-T221
            }
#endif
            mode2d = 0;
            if (rdgfx::hasUniform(rdgfx::Uniform::Mode2d)) // RDG1
                rdSetUniformInt(rdgfx::Uniform::Mode2d, mode2d); // RDG1
            curVao = 0u;
        }
        swirlMask2d.clear(); // FIX-TR14: all masks of this frame, not only those already walked
        for (size_t k = 0; k < n2d; ++k) { const Rd2DBatch &b = g_rdGpu.local2dBatches[k];
            if (b.count != 0u && allow2dIdx(k) && isRdSwirlMask(b)) // FIX-T193
            {
                if (rdDofNative2dOn() && frameHasDofComposite &&
                    rdClassifyDofBatch(b.prim, b.tex0, b.frame, b.alpha, b.test) == kDofMask) // FIX-T193
                {
                    continue; // FIX-T193
                }
                swirlMask2d.push_back(k);
            }
        }
        if (!swirlMask2d.empty()) // FEAT-E4a
        {
            uint32_t numSprites = 0;
            uint32_t numTris = 0;
            for (size_t idx : swirlMask2d)
            {
                const Rd2DBatch &b = g_rdGpu.local2dBatches[idx];
                const uint64_t ptype = b.prim & 7ull;
                if (ptype == 6ull)
                    numSprites += (b.count >= 6u ? b.count / 6u : 1u);
                else
                    numTris += b.count / 3u;
            }
            static std::chrono::steady_clock::time_point s_swirlLastLog{};
            const auto nowSwirl = std::chrono::steady_clock::now();
            if (s_swirlLastLog.time_since_epoch().count() == 0 || nowSwirl - s_swirlLastLog >= std::chrono::seconds(1))
            {
                s_swirlLastLog = nowSwirl;
                ps2xSafeLog("[swirl] masks=%u sprites=%u tris=%u\n",
                            static_cast<unsigned int>(swirlMask2d.size()),
                            numSprites, numTris);
            }

            mode2d = 1;
            if (rdgfx::hasUniform(rdgfx::Uniform::Mode2d))
                rdSetUniformInt(rdgfx::Uniform::Mode2d, mode2d);
            rdDepthTest(false);
            rdDepthMask(false);
            rdSetFog(0.0f, 0.0f, 0.0f, 0.0f);

            // FIX-E4b: Hoist swirl quad VAO/VBO for alpha-only clear quad and modulate quad
            static unsigned int s_rdSwirlVao = 0;
            static unsigned int s_rdSwirlVbo = 0;
            if (s_rdSwirlVao == 0)
            {
                s_rdSwirlVao = rdgfx::createVertexArray();
                s_rdSwirlVbo = rdgfx::createVertexBuffer(nullptr, static_cast<int>(6 * sizeof(RdVert)), true);
                rdgfx::bindVertexArray(s_rdSwirlVao);
                rdgfx::bindVertexBuffer(s_rdSwirlVbo);
                rdgfx::setVertexAttribute(0, 4, rdgfx::VertexAttrFormat::Float, false, sizeof(RdVert), 0);
                rdgfx::enableVertexAttribute(0);
                rdgfx::setVertexAttribute(1, 4, rdgfx::VertexAttrFormat::UnsignedByte, true, sizeof(RdVert), 16);
                rdgfx::enableVertexAttribute(1);
                rdgfx::setVertexAttribute(2, 2, rdgfx::VertexAttrFormat::Float, false, sizeof(RdVert), 20);
                rdgfx::enableVertexAttribute(2);
                rdgfx::setVertexAttribute(3, 1, rdgfx::VertexAttrFormat::Float, false, sizeof(RdVert), 28);
                rdgfx::enableVertexAttribute(3);
                rdgfx::bindVertexBuffer(0u);
                rdgfx::bindVertexArray(0u);
            }
            const float quadW = (fbSize[0] > 0.0f) ? fbSize[0] : 512.0f;
            const float quadH = (fbSize[1] > 0.0f) ? fbSize[1] : 448.0f;

            // (ii) Alpha-only clear of WHOLE target to 0 via full-target quad (FIX-E4b: avoids clearScreenBuffers which wiped RGB in Vulkan)
            rdgfx::setViewport(0, 0, rw, rh);
            rdgfx::setScissorTest(false);
            rdDepthTest(false);
            rdDepthMask(false);
            rdgfx::setBlend(false);
            prevBlend = -1;
            rdgfx::setColorMask(false, false, false, true);
            g_rdMaskCur = 8;
            if (rdgfx::hasUniform(rdgfx::Uniform::Tex))
                rdSetUniformInt(rdgfx::Uniform::Tex, 0);
            if (rdgfx::hasUniform(rdgfx::Uniform::Atst))
                rdSetUniformInt(rdgfx::Uniform::Atst, 1);
            if (rdgfx::hasUniform(rdgfx::Uniform::FixAlpha))
                rdSetUniformFloat(rdgfx::Uniform::FixAlpha, -1.0f);
            rdSetFog(0.0f, 0.0f, 0.0f, 0.0f);
            mode2d = 1;
            if (rdgfx::hasUniform(rdgfx::Uniform::Mode2d))
                rdSetUniformInt(rdgfx::Uniform::Mode2d, 1);

            const RdVert clearVerts[6] = { // FIX-E4b
                {{0.0f, 0.0f, 0.0f, 1.0f}, {255, 255, 255, 0}, {0.0f, 0.0f}, 0.0f},
                {{quadW, 0.0f, 0.0f, 1.0f}, {255, 255, 255, 0}, {1.0f, 0.0f}, 0.0f},
                {{0.0f, quadH, 0.0f, 1.0f}, {255, 255, 255, 0}, {0.0f, 1.0f}, 0.0f},
                {{quadW, 0.0f, 0.0f, 1.0f}, {255, 255, 255, 0}, {1.0f, 0.0f}, 0.0f},
                {{quadW, quadH, 0.0f, 1.0f}, {255, 255, 255, 0}, {1.0f, 1.0f}, 0.0f},
                {{0.0f, quadH, 0.0f, 1.0f}, {255, 255, 255, 0}, {0.0f, 1.0f}, 0.0f},
            };
            rdgfx::updateVertexBuffer(s_rdSwirlVbo, clearVerts, static_cast<int>(sizeof(clearVerts)), 0);
            rdgfx::bindVertexArray(s_rdSwirlVao);
            rdgfx::drawArrays(rdgfx::PrimitiveTopology::Triangles, 0, 6);
            rdgfx::bindVertexArray(0u);

            rdgfx::setColorMask(true, true, true, true);
            g_rdMaskCur = 15;
            rdgfx::setBlendAlpha();
            prevBlend = -1;

            // Restore viewport to 4:3 box (+scissor box if boxClipped)
            rdgfx::setViewport(vx, vy, vw, vh);
            if (boxClipped)
            {
                rdgfx::setScissorTest(true);
                rdgfx::setScissorRect(vx, vy, vw, vh);
            }
            else
            {
                rdgfx::setScissorTest(false);
            }

            // (iii) Draw every mask batch in order
            rdgfx::bindVertexArray(g_rdGpu.vao2d);
            g_rdSwirlMaskDraw = true;
            for (size_t idx : swirlMask2d)
            {
                if (!allow2dIdx(idx))
                    continue;
                const Rd2DBatch &b = g_rdGpu.local2dBatches[idx];
                applyScissor(b.scissor, true);
                emit2dBatch(idx, b, b.count, idx + 1, true, false);
            }
            g_rdSwirlMaskDraw = false;
            rdgfx::setColorMask(true, true, true, true);
            g_rdMaskCur = 15;
            rdgfx::setBlendAlpha();
            prevBlend = -1;

            // (C) Modulate: full-target untextured quad with Result RGB = Dst.rgb * Dst.alpha
            rdgfx::setViewport(0, 0, rw, rh);
            rdgfx::setScissorTest(false);
            rdDepthTest(false);
            rdDepthMask(false);
            rdSetFog(0.0f, 0.0f, 0.0f, 0.0f);
            rdgfx::setColorMask(true, true, true, false);
            g_rdMaskCur = 7;
            rdgfx::setBlend(true, rdgfx::BlendFactor::Zero, rdgfx::BlendFactor::DstAlpha, rdgfx::BlendFactor::Zero, rdgfx::BlendFactor::One, rdgfx::BlendEq::Add, rdgfx::BlendEq::Add);
            prevBlend = -1;
            if (rdgfx::hasUniform(rdgfx::Uniform::Mode2d))
                rdSetUniformInt(rdgfx::Uniform::Mode2d, 1);
            if (rdgfx::hasUniform(rdgfx::Uniform::Tex))
                rdSetUniformInt(rdgfx::Uniform::Tex, 0);
            if (rdgfx::hasUniform(rdgfx::Uniform::Atst))
                rdSetUniformInt(rdgfx::Uniform::Atst, 1);
            if (rdgfx::hasUniform(rdgfx::Uniform::FixAlpha))
                rdSetUniformFloat(rdgfx::Uniform::FixAlpha, -1.0f);

            const RdVert quadVerts[6] = {
                {{0.0f, 0.0f, 0.0f, 1.0f}, {255, 255, 255, 255}, {0.0f, 0.0f}, 0.0f},
                {{quadW, 0.0f, 0.0f, 1.0f}, {255, 255, 255, 255}, {1.0f, 0.0f}, 0.0f},
                {{0.0f, quadH, 0.0f, 1.0f}, {255, 255, 255, 255}, {0.0f, 1.0f}, 0.0f},
                {{quadW, 0.0f, 0.0f, 1.0f}, {255, 255, 255, 255}, {1.0f, 0.0f}, 0.0f},
                {{quadW, quadH, 0.0f, 1.0f}, {255, 255, 255, 255}, {1.0f, 1.0f}, 0.0f},
                {{0.0f, quadH, 0.0f, 1.0f}, {255, 255, 255, 255}, {0.0f, 1.0f}, 0.0f},
            };
            rdgfx::updateVertexBuffer(s_rdSwirlVbo, quadVerts, static_cast<int>(sizeof(quadVerts)), 0);
            rdgfx::bindVertexArray(s_rdSwirlVao);
            rdgfx::drawArrays(rdgfx::PrimitiveTopology::Triangles, 0, 6);
            rdgfx::bindVertexArray(0u);

            rdgfx::setColorMask(true, true, true, true);
            g_rdMaskCur = 15;
            rdgfx::setBlendAlpha();
            prevBlend = -1;

            rdgfx::setViewport(vx, vy, vw, vh);
            if (boxClipped)
            {
                rdgfx::setScissorTest(true);
                rdgfx::setScissorRect(vx, vy, vw, vh);
            }
            else
            {
                rdgfx::setScissorTest(false);
            }
            mode2d = 0;
            if (rdgfx::hasUniform(rdgfx::Uniform::Mode2d))
                rdSetUniformInt(rdgfx::Uniform::Mode2d, mode2d);
            curVao = 0u;
        }
        const bool csBlurNow = ps2xCsBlurWanted(); // FEAT-T222
        struct CamVote { uint32_t hash = 0; uint64_t sum = 0; size_t lastIdx = 0; }; // FIX-SCN21
        static std::vector<CamVote> s_camVotes; // FIX-SCN13 FIX-SCN21
        uint32_t chosenCamHash = 0u; // FIX-SCN21
        bool hasChosenCam = false; // FIX-SCN21
        uint64_t camMaxSum = 0u; // FIX-SCN21
        uint32_t flashDistinctCams = 0u; // FIX-SCN19
        uint64_t flashTop1Sum = 0u; // FIX-SCN19
        uint64_t flashTop2Sum = 0u; // FIX-SCN19
        if ((ps2xEnhanceOn() || ps2xEnhanceFgInputsOn() || csBlurNow) && !g_rdGpu.drawBatches.empty()) // FIX-SCN21 // FEAT-T222
        {
            s_camVotes.clear();
            for (size_t bi = 0; bi < g_rdGpu.drawBatches.size(); ++bi)
            {
                const RdDrawBatch &db = g_rdGpu.drawBatches[bi];
                if (db.batch.count == 0u)
                    continue;
                bool found = false;
                for (CamVote &v : s_camVotes)
                {
                    if (v.hash == db.batch.camHash)
                    {
                        v.sum += db.batch.count;
                        v.lastIdx = bi;
                        found = true;
                        break;
                    }
                }
                if (!found)
                    s_camVotes.push_back(CamVote{db.batch.camHash, db.batch.count, bi});
            }
            flashDistinctCams = static_cast<uint32_t>(s_camVotes.size());
            if (!s_camVotes.empty())
            {
                uint32_t oldBestHash = s_camVotes[0].hash;
                uint64_t oldBestSum = s_camVotes[0].sum;
                for (size_t i = 1; i < s_camVotes.size(); ++i)
                {
                    if (s_camVotes[i].sum > oldBestSum)
                    {
                        flashTop2Sum = oldBestSum;
                        oldBestSum = s_camVotes[i].sum;
                        oldBestHash = s_camVotes[i].hash;
                    }
                    else if (s_camVotes[i].sum > flashTop2Sum)
                    {
                        flashTop2Sum = s_camVotes[i].sum;
                    }
                }
                flashTop1Sum = oldBestSum;
                camMaxSum = oldBestSum;

                // Major cameras = sum >= 50% of largest; pick the one whose LAST batch is latest in draw order.
                size_t bestLastIdx = 0;
                uint32_t majorCount = 0u;
                for (const CamVote &v : s_camVotes)
                {
                    if (v.sum * 2ull >= camMaxSum)
                    {
                        if (majorCount == 0u || v.lastIdx > bestLastIdx)
                        {
                            bestLastIdx = v.lastIdx;
                            chosenCamHash = v.hash;
                            hasChosenCam = true;
                        }
                        majorCount++;
                    }
                }
                if (ps2xEnhanceOn())
                {
                    static uint32_t s_tfComps = 0u, s_tfTwo = 0u, s_tfNotLast = 0u;
                    static auto s_tfLastLog = std::chrono::steady_clock::now();
                    static bool s_tfHasLog = false;
                    s_tfComps++;
                    if (majorCount >= 2u) s_tfTwo++;
                    if (hasChosenCam && chosenCamHash != oldBestHash) s_tfNotLast++;
                    const auto now = std::chrono::steady_clock::now();
                    if (!s_tfHasLog || std::chrono::duration_cast<std::chrono::seconds>(now - s_tfLastLog).count() >= 1)
                    {
                        s_tfHasLog = true;
                        s_tfLastLog = now;
                        ps2xSafeLog("[twoframe] comps=%u two=%u notlast=%u\n", s_tfComps, s_tfTwo, s_tfNotLast);
                    }
                }
            }
        }
        uint32_t flashTotalCasterTris = 0u; // FIX-SCN19
        uint32_t flashLargestCasterTris = 0u; // FIX-SCN19
        float flashLargestCasterBbox = 0.0f; // FIX-SCN19
        if (ps2xEnhanceOn() && !g_rdGpu.drawBatches.empty()) // FEAT-SCN7 FIX-SCN12
        {
            static std::vector<RdCasterRange> s_casterScratch;
            s_casterScratch.clear();
            const bool idx32 = rdIdx32On();
            uint32_t cachedCamHash = 0u;
            bool hasCachedCam = false;
            bool cachedCamOk = false;
            float cachedWorldFromClip[16]{};
            bool anyFlagged = false; // FIX-SCN14
            bool anyKnownCam = false; // FIX-SCN14
            for (const RdDrawBatch &db : g_rdGpu.drawBatches)
            {
                if (db.batch.caster != 1u || db.batch.count == 0u)
                    continue;
                if (hasChosenCam && db.batch.camHash != chosenCamHash) // FIX-SCN21: drop stale major-camera casters
                {
                    bool staleMajor = false;
                    for (const CamVote &v : s_camVotes)
                    {
                        if (v.hash == db.batch.camHash)
                        {
                            staleMajor = (v.sum * 2ull >= camMaxSum);
                            break;
                        }
                    }
                    if (staleMajor)
                        continue;
                }
                const uint32_t bTris = db.batch.count / 3u; // FIX-SCN19
                flashTotalCasterTris += bTris;
                if (bTris > flashLargestCasterTris ||
                    (bTris == flashLargestCasterTris && db.batch.casterBbox > flashLargestCasterBbox))
                {
                    flashLargestCasterTris = bTris;
                    flashLargestCasterBbox = db.batch.casterBbox;
                }
                anyFlagged = true; // FIX-SCN14
                const RdGpuSlot &slot = g_rdGpu.slots[db.slotIdx];
                if (slot.vbo == 0u || slot.ebo == 0u)
                    continue;
                if (!hasCachedCam || db.batch.camHash != cachedCamHash)
                {
                    cachedCamHash = db.batch.camHash;
                    hasCachedCam = true;
                    cachedCamOk = ps2xSceneryLookupCamera(cachedCamHash, cachedWorldFromClip);
                }
                if (!cachedCamOk)
                    continue;
                anyKnownCam = true; // FIX-SCN14
                if (!s_casterScratch.empty())
                {
                    RdCasterRange &prev = s_casterScratch.back();
                    if (prev.vbo == slot.vbo && prev.ebo == slot.ebo &&
                        prev.baseVertex == db.batch.baseVertex && prev.idx32 == idx32 &&
                        prev.camHash == db.batch.camHash &&
                        std::memcmp(prev.worldFromClip, cachedWorldFromClip, 64u) == 0 &&
                        prev.first + prev.count == db.batch.first)
                    {
                        prev.count += db.batch.count;
                        continue;
                    }
                }
                RdCasterRange r{};
                r.vbo = slot.vbo;
                r.ebo = slot.ebo;
                r.first = db.batch.first;
                r.count = db.batch.count;
                r.baseVertex = db.batch.baseVertex;
                r.idx32 = idx32;
                r.camHash = db.batch.camHash;
                std::memcpy(r.worldFromClip, cachedWorldFromClip, 64u);
                s_casterScratch.push_back(r);
            }
            ps2xScenerySetCasters(s_casterScratch.data(), s_casterScratch.size(), !anyFlagged, anyFlagged && !anyKnownCam); // FIX-SCN14
        }
        else
        {
            ps2xScenerySetCasters(nullptr, 0u, true, false); // FIX-SCN14
        }
        if (csBlurNow && g_rdGpu.drawBatches.empty()) // FIX-T222b
        {
            static auto s_nbLast = std::chrono::steady_clock::time_point{};
            const auto nbNow = std::chrono::steady_clock::now();
            if (s_nbLast == std::chrono::steady_clock::time_point{} || nbNow - s_nbLast >= std::chrono::seconds(1))
            {
                s_nbLast = nbNow;
                ps2xSafeLog("[csblur] skip reason=nobatches\n");
            }
        }
        if ((ps2xEnhanceOn() || ps2xEnhanceFgInputsOn() || csBlurNow) && !g_rdGpu.drawBatches.empty()) // FEAT-ENH1 FEAT-FSR1 FEAT-FSR2 FIX-SCN13 // FEAT-T222
        {
            RdEnhanceFrame f;
            f.vpScaleZ = g_rdGpu.vpScaleZ;
            f.vpOffsetZ = g_rdGpu.vpOffsetZ;
            std::memcpy(f.camera, g_rdGpu.camera, sizeof(f.camera));
            f.cameraValid = g_rdGpu.cameraValid;
            f.newComposition = usedNewComposition;

            if (hasChosenCam) // FIX-SCN21
            {
                float bestCam[16]{};
                if (ps2xSceneryLookupLeanCamera(chosenCamHash, bestCam))
                {
                    const bool mismatched = !g_rdGpu.cameraValid || (std::memcmp(bestCam, g_rdGpu.camera, sizeof(bestCam)) != 0);
                    std::memcpy(f.camera, bestCam, sizeof(f.camera));
                    f.cameraValid = true;
                    ps2xSceneryNoteCamFix(mismatched, false);
                }
                else
                {
                    ps2xSceneryNoteCamFix(false, true);
                }
            }
            if (ps2xEnhanceOn() || ps2xEnhanceFgInputsOn()) // FEAT-T222: the blur alone must not feed the Enhanced pipeline
            {
                ps2xScenerySetFlashInputs(flashTotalCasterTris, flashLargestCasterTris, flashLargestCasterBbox,
                                          flashDistinctCams, flashTop1Sum, flashTop2Sum); // FIX-SCN19
                ps2xEnhanceApply(f);
            }
            if (csBlurNow) // FEAT-T222
                rdgfx::drawCsBlur(f);
        }
        draw2dUntil(0u, true); // FEAT-RD8
        if (drawProfOn) // PROBE-FG5
            g_fg5Prof.other2DTicks += (fg5QpcNow() - fg5Tail2dT0);
        // PROBE-E4c: per-frame swirl probe
        static const bool s_swirlLog = []{
            extern void ps2xLoadConfig();
            ps2xLoadConfig();
            const char *e = std::getenv("PS2X_RD_SWIRLLOG");
            return e && e[0] == '1';
        }();
        if (s_swirlLog)
        {
            static uint32_t s_callCounter = 0;
            static uint32_t s_lastActiveCall = 0;
            ++s_callCounter;
            const uint32_t masks = static_cast<uint32_t>(swirlMask2d.size());
            const bool active = (masks > 0);
            if (active)
                s_lastActiveCall = s_callCounter;
            const bool inTail = (!active && s_lastActiveCall != 0 && (s_callCounter - s_lastActiveCall <= 8));
            if (active || inTail)
            {
                uint32_t tris = 0;
                uint32_t sprites = 0;
                uint32_t firstTriVertCount = 0;
                float x0 = 0.0f, x1 = 0.0f, y0 = 0.0f, y1 = 0.0f;
                uint32_t afterSerialFirst = 0;
                uint32_t afterSerialLast = 0;
                if (active)
                {
                    afterSerialFirst = g_rdGpu.local2dBatches[swirlMask2d.front()].afterSerial;
                    afterSerialLast = g_rdGpu.local2dBatches[swirlMask2d.back()].afterSerial;
                    bool hasTri = false;
                    float bx0 = 1e30f, bx1 = -1e30f, by0 = 1e30f, by1 = -1e30f;
                    for (size_t idx : swirlMask2d)
                    {
                        const Rd2DBatch &b = g_rdGpu.local2dBatches[idx];
                        const uint64_t ptype = b.prim & 7ull;
                        if (ptype == 6ull)
                        {
                            sprites += (b.count >= 6u ? b.count / 6u : 1u);
                        }
                        else
                        {
                            tris += b.count / 3u;
                            if (!hasTri)
                            {
                                firstTriVertCount = b.count;
                                hasTri = true;
                            }
                            const size_t e2 = std::min<size_t>(static_cast<size_t>(b.first) + b.count, g_rdGpu.local2dScratch.size());
                            for (size_t vi = b.first; vi < e2; ++vi)
                            {
                                const RdVert &v = g_rdGpu.local2dScratch[vi];
                                if (v.pos[0] < bx0) bx0 = v.pos[0];
                                if (v.pos[0] > bx1) bx1 = v.pos[0];
                                if (v.pos[1] < by0) by0 = v.pos[1];
                                if (v.pos[1] > by1) by1 = v.pos[1];
                            }
                        }
                    }
                    if (hasTri && bx1 >= bx0 && by1 >= by0)
                    {
                        x0 = bx0;
                        x1 = bx1;
                        y0 = by0;
                        y1 = by1;
                    }
                }
                ps2xSafeLog("[swirlf] call=%u masks=%u tris=%u sprites=%u firstTriVertCount=%u bboxX=%.1f..%.1f bboxY=%.1f..%.1f afterSerialFirst=%u afterSerialLast=%u 3d=%u\n",
                            s_callCounter, masks, tris, sprites, firstTriVertCount,
                            static_cast<double>(x0), static_cast<double>(x1),
                            static_cast<double>(y0), static_cast<double>(y1),
                            afterSerialFirst, afterSerialLast, drawn3dThisFrame);
            }
        }
        if (rd2dReasonDump || s_fadeLog || s_fbLog) // PROBE-RD62 // PROBE-E5a // PROBE-E5b
        {
            const char *remReason = (!s_draw2d || g_rdGpu.gpu2dVertCount == 0 || g_rdGpu.vao2d == 0) ? "skip-2dDisabled" : "skip-tailClearDrop";
            for (size_t k = i2d; k < g_rdGpu.local2dBatches.size(); ++k)
            {
                const Rd2DBatch &bk = g_rdGpu.local2dBatches[k];
                const int cand = isFadeCandidate(bk); // PROBE-E7a
                if (s_fadeLog && cand != 0) // PROBE-E5a // PROBE-E7a
                {
                    const uint64_t ptype = bk.prim & 7ull;
                    if (ptype == 6ull)
                        ++s_fadeSpritesSec;
                    ++s_fadeCandidatesSec;
                    logFadeCandidate(k, bk, cand); // PROBE-E7a
                }
                if (s_fbLog && isFbCandidate(bk)) // PROBE-E5b
                {
                    logFbCandidate(k, bk);
                }
                log2dReason(k, bk, remReason);
            }
            if (rd2dReasonDump)
            {
                ps2xSafeLog("[rd2dr] summary total2d=%zu n2d=%zu drawn2d=%llu drawn3d=%u 3dSerial=%x..%x activeGMin=%u\n",
                            g_rdGpu.local2dBatches.size(), n2d, static_cast<unsigned long long>(draws2dThisFrame),
                            drawn3dThisFrame, drawn3dThisFrame ? min3dSerial : 0u, drawn3dThisFrame ? max3dSerial : 0u,
                            g_rdGpu.activeGMin);
            }
        }
        if (rdbDump) // PROBE-RD29
            g_rdbCensus.dump();
        if (camDump) // PROBE-RD26
            g_camTl.finish();
        if (scisOn) // FEAT-RD22
        {
            if (boxClipped) // FIX-R7
            {
                rdgfx::setScissorTest(true);
                rdgfx::setScissorRect(vx, vy, vw, vh);
            }
            else
                rdgfx::setScissorTest(false); // RDG1
            scisOn = false;
        }
        rdgfx::bindTexture(0u, 0u); // FEAT-RD3 // RDG1
        g_rdc.bound = 0u; // FEAT-RD15
        rdgfx::bindVertexArray(0u); // RDG1
        rdgfx::disableShader(); // RDG1
    }

    rdgfx::setScissorTest(false); // FEAT-RD34b // RDG1
    rdgfx::setColorMask(true, true, true, true); // FEAT-RD9 // RDG1
    g_rdMaskCur = 15;
    (void)partialMask;
    rdgfx::setDepthMask(true); // RDG1
    rdgfx::setBlendAlpha(); // FEAT-RD2b // RDG1
    rdgfx::setDepthTest(false); // RDG1
    rdgfx::setBackfaceCulling(true); // RDG1
    rdgfx::setViewport(0, 0, rw, rh); // RDG1
    rdSetFog(0.0f, 0.0f, 0.0f, 0.0f); // FIX-E1c

    if (rdFbTexOn() && vw > 0 && vh > 0) // FIX-RD79 // FIX-RD80 // FIX-RD81
    {
        const int64_t fg5SubT0 = drawProfOn ? fg5QpcNow() : 0; // PROBE-FG5
        Pace2Scope pace2B5Scope(g_pace2Rd.b5, pace2On); // PROBE-PACE2
        static int s_lastW = 0, s_lastH = 0; // FIX-RD85 // FXC1
        const int wantW = vw;
        const int wantH = static_cast<int>((static_cast<int64_t>(vh) * 512 + 224) / 448);
        static unsigned int s_prevFbo = 0u, s_lastSceneFbo = 0u; // FIX-RD85
        rdgfx::BackbufferCopyState copyState{}; // RDG1
        rdgfx::beginBackbufferCopy(copyState); // RDG1
        if (rdSnapOn()) // FIX-RD81: capture finished frame before RD80 blend
        {
            const uint64_t curSnapFrame = ++s_snapFrameSeq; // FIX-RD87
            if (s_snapNeedReset.exchange(false, std::memory_order_acquire))
            {
                for (size_t si = 0u; si < kRdSnapSlots; ++si)
                {
                    s_snapSlots[si].valid = false;
                    s_snapSlots[si].destFbp = 0xFFFFFFFFu;
                }
            }
            for (size_t si = 0u; si < kRdSnapSlots; ++si)
            {
                if (s_snapSlots[si].valid && (curSnapFrame - s_snapSlots[si].lastUsedFrame) >= 600ull)
                {
                    s_snapSlots[si].valid = false;
                    s_snapSlots[si].destFbp = 0xFFFFFFFFu;
                }
            }
            std::vector<RdSnapReq> snapReqs;
            {
                std::lock_guard<std::mutex> snapLock(s_snapMutex);
                snapReqs.swap(s_snapPending);
                copyBufFbps.erase( // FIX-RD87
                    std::remove_if(copyBufFbps.begin(), copyBufFbps.end(),
                                   [curSnapFrame](const RdCopyBufEntry &cb) { return (curSnapFrame - cb.lastSeenFrame) >= 900ull; }),
                    copyBufFbps.end());
            }
            if (!snapReqs.empty())
            {
                if (drawn3dThisFrame == 0u || palDrawnThisFrame) // FIX-RD81b // FIX-RD86
                {
                    if (drawn3dThisFrame == 0u)
                        s_snapSkippedNoGeom += static_cast<uint32_t>(snapReqs.size());
                }
                else if (copyState.valid) // RDG1
                {
                    for (const RdSnapReq &req : snapReqs)
                    {
                        size_t chosen = kRdSnapSlots;
                        for (size_t si = 0u; si < kRdSnapSlots; ++si)
                        {
                            if (s_snapSlots[si].valid && s_snapSlots[si].destFbp == req.destFbp)
                            {
                                chosen = si;
                                break;
                            }
                        }
                        if (chosen == kRdSnapSlots)
                        {
                            for (size_t si = 0u; si < kRdSnapSlots; ++si)
                            {
                                if (!s_snapSlots[si].valid)
                                {
                                    chosen = si;
                                    break;
                                }
                            }
                        }
                        if (chosen == kRdSnapSlots)
                        {
                            chosen = 0u;
                            for (size_t si = 1u; si < kRdSnapSlots; ++si)
                            {
                                if (s_snapSlots[si].lastUsedFrame < s_snapSlots[chosen].lastUsedFrame)
                                    chosen = si;
                            }
                        }
                        RdSnapSlot &slot = s_snapSlots[chosen];
                        const int dstW = std::max(1, std::min(wantW, static_cast<int>((static_cast<int64_t>(wantW) * req.w + 256) / 512)));
                        const int dstH = std::max(1, std::min(wantH, static_cast<int>((static_cast<int64_t>(vh) * req.h + 224) / 448)));
                        if (rdgfx::copyBackbufferToTexture(copyState, slot.texId, slot.fbo, slot.w, slot.h,
                                                           wantW, wantH, vx, vy, vw, vh, dstW, dstH, true)) // RDG1
                        {
                            slot.destFbp = req.destFbp;
                            slot.valid = true;
                            slot.lastUsedFrame = s_snapFrameSeq;
                            slot.reqW = req.w; // PROBE-V3A
                            slot.reqH = req.h; // PROBE-V3A
                            slot.dstW = dstW; // PROBE-V3A
                            slot.dstH = dstH; // PROBE-V3A
                            ++s_snapCount;
                        }
                    }
                    rdgfx::endBackbufferCopy(copyState); // RDG1
                    copyState.msaaResolved = false; // RDG1
                }
            }
        }
        const float dispF = rdGetDisplayBlend(); // FIX-RD80
        s_fbTexLastF = dispF; // FIX-RD80
        if (dispF < 0.999f && s_prevFilled && s_prevTexId != 0u && s_prevW == wantW && s_prevH == wantH) // FIX-RD80
        {
            const float clampedF = (dispF < 0.0f) ? 0.0f : dispF;
            const int aInt = static_cast<int>((1.0f - clampedF) * 255.0f + 0.5f);
            const unsigned char alphaByte = static_cast<unsigned char>(aInt < 0 ? 0 : (aInt > 255 ? 255 : aInt));
            rdSetFog(0.0f, 0.0f, 0.0f, 0.0f); // FIX-E1c
            rdgfx::drawTextureOverlay(s_prevTexId, s_prevW, s_prevH,
                                      0.0f, 0.0f, static_cast<float>(s_prevW), static_cast<float>(s_prevH) * (448.0f / 512.0f),
                                      x, y, w, h, alphaByte); // RDG1
            ++s_fbTexBlendCount;
        }
        static const bool s_snapShowOn = []() { // PROBE-V3A
            const char *e = std::getenv("PS2X_RD_SNAPSHOW"); // PROBE-V3A
            return e && e[0] == '1'; // PROBE-V3A
        }(); // PROBE-V3A
        if (s_snapShowOn) // PROBE-V3A
        {
            static uint32_t s_snapShowFrames = 0u; // PROBE-V3A
            const bool logThisFrame = (++s_snapShowFrames % 60u) == 1u; // PROBE-V3A
            for (size_t si = 0u; si < kRdSnapSlots; ++si) // PROBE-V3A
            {
                const RdSnapSlot &slot = s_snapSlots[si]; // PROBE-V3A
                if (!slot.valid || slot.texId == 0u) // PROBE-V3A
                    continue; // PROBE-V3A
                rdSetFog(0.0f, 0.0f, 0.0f, 0.0f); // FIX-E1c
                rdgfx::drawTextureOverlay(slot.texId, slot.w, slot.h, // PROBE-V3A
                                          0.0f, 0.0f, static_cast<float>(slot.w), static_cast<float>(slot.h), // PROBE-V3A
                                          x + static_cast<float>(si) * (w / 4.0f), y, w / 4.0f, h / 4.0f, 255); // PROBE-V3A
                if (logThisFrame) // PROBE-V3A
                {
                    ps2xSafeLog("[snapshow] si=%u fbp=0x%x texId=%u slot=%dx%d want=%dx%d dst=%dx%d reqWH=%dx%d\n", // PROBE-V3A
                                static_cast<unsigned int>(si), slot.destFbp, slot.texId, // PROBE-V3A
                                slot.w, slot.h, wantW, wantH, slot.dstW, slot.dstH, slot.reqW, slot.reqH); // PROBE-V3A
                }
            }
        }
        if (copyState.valid) // RDG1
        {
            auto copyToFbTarget = [&](unsigned int &texId, unsigned int &fbo, int &texW, int &texH, bool &filled, uint32_t &copies) { // FIX-RD85B
                const bool willResize = (texId == 0u || texW != wantW || texH != wantH);
                if (willResize)
                {
                    if (texId != 0u)
                        g_rdc.invalidateTex(texId);
                    filled = false;
                }
                if (rdgfx::copyBackbufferToTexture(copyState, texId, fbo, texW, texH,
                                                   wantW, wantH, vx, vy, vw, vh, vw, vh, false)) // RDG1
                {
                    if (willResize && texId != 0u)
                        g_rdc.invalidateTex(texId);
                    ++copies;
                    filled = true;
                }
                else if (willResize && texId != 0u)
                {
                    g_rdc.invalidateTex(texId);
                }
                rdgfx::endBackbufferCopy(copyState); // RDG1
            };
            if (pauseBgOn && !pauseFrame && !sceneSnapped && drawn3dThisFrame > 0u) // FIX-PA5
            { // DIAG-PSUN1
                psunRec.endD3d = drawn3dThisFrame;
                psunRec.endOk = takeScene() ? 1 : 0; // FIX-PA5
            }
            if (!palDrawnThisFrame) // FIX-RD86
            {
                copyToFbTarget(s_prevTexId, s_prevFbo, s_prevW, s_prevH, s_prevFilled, s_fbTexCopies); // FIX-RD85B
                s_prevFlipSeq = g_ps2xGuestFlipSeq; // PROBE-E7b
                s_publishedSinceFill = 0ull; // PROBE-E7b
            }
            else // FIX-RD86
                ++s_fbTexFrozen; // FIX-RD86
            if (rdFbTexLastOn() && drawn3dThisFrame >= rdFbTexLast3dMin()) // FIX-RD85 // FIX-RD85B
                copyToFbTarget(s_lastSceneTexId, s_lastSceneFbo, s_lastW, s_lastH, s_lastSceneFilled, s_fbTexLastCopies); // FIX-RD85B
        }
        if (drawProfOn) // PROBE-FG5
            g_fg5Prof.submitTicks += (fg5QpcNow() - fg5SubT0);
    }

    if (psunOn) // DIAG-PSUN1
    {
        psunRec.n2dBatches = g_rdGpu.local2dBatches.size();
        psunRec.d3dEnd = drawn3dThisFrame;
        psunRec.pause = pauseFrame;
        psunRec.filled = s_sceneFilled;
        psunRec.sceneW = s_sceneW; psunRec.sceneH = s_sceneH;
        psunRec.vx = vx; psunRec.vy = vy; psunRec.vw = vw; psunRec.vh = vh;
        psunRec.sceneTex = s_sceneTexId;
        psunRec.prevTex = s_prevTexId;
        rdPsunEndFrame(psunRec);
    }

    { // FIX-T201c // FIX-T201d: draw letterbox bars once per frame as the very last draw into the presented backbuffer
        const bool lbSigActive = s_rdBarsOn && cutsceneActive; // FIX-T201d
        static const uint32_t s_barsRows = []() -> uint32_t { // FIX-T201f
            extern void ps2xLoadConfig();
            ps2xLoadConfig();
            const char *e = std::getenv("PS2X_BARS_ROWS");
            if (!e || !e[0])
                return 48u;
            char *end = nullptr;
            const long v = std::strtol(e, &end, 10);
            if (end == e)
                return 48u;
            return static_cast<uint32_t>(std::clamp(v, 0L, 120L));
        }();
        const uint32_t lbSigY0 = s_barsRows; // FIX-T201f
        const uint32_t lbSigY1 = 448u - s_barsRows; // FIX-T201f
        if (lbSigActive && g_rdGpu.shaderReady && rw > 0 && rh > 0 && vh > 0)
        {
            const int presW = g_rdPresentW.load(std::memory_order_relaxed);
            const float fbW = (presW > 0) ? static_cast<float>(presW) : 512.0f;
            constexpr float fbH = 448.0f;
            const float cy0 = std::max(0.0f, std::min(static_cast<float>(lbSigY0), fbH));
            const float cy1 = std::max(0.0f, std::min(static_cast<float>(lbSigY1), fbH));
            const float bt = static_cast<float>(vy) + (1.0f - cy1 / fbH) * static_cast<float>(vh);
            const float tp = static_cast<float>(vy) + (1.0f - cy0 / fbH) * static_cast<float>(vh);
            const int rBt = std::max(0, std::min(rh, static_cast<int>(std::floor(bt))));
            const int rTp = std::max(0, std::min(rh, static_cast<int>(std::ceil(tp))));
            const bool needTop = (cy0 > 0.0f && rTp < rh); // FIX-T201f
            const bool needBot = (cy1 < fbH && rBt > 0); // FIX-T201f
            if (needTop || needBot)
            {
                static unsigned int s_rdBarsFinalVao = 0u;
                static unsigned int s_rdBarsFinalVbo = 0u;
                if (s_rdBarsFinalVao == 0u)
                {
                    s_rdBarsFinalVao = rdgfx::createVertexArray();
                    s_rdBarsFinalVbo = rdgfx::createVertexBuffer(nullptr, static_cast<int>(12 * sizeof(RdVert)), true);
                    rdgfx::bindVertexArray(s_rdBarsFinalVao);
                    rdgfx::bindVertexBuffer(s_rdBarsFinalVbo);
                    rdgfx::setVertexAttribute(0, 4, rdgfx::VertexAttrFormat::Float, false, sizeof(RdVert), 0);
                    rdgfx::enableVertexAttribute(0);
                    rdgfx::setVertexAttribute(1, 4, rdgfx::VertexAttrFormat::UnsignedByte, true, sizeof(RdVert), 16);
                    rdgfx::enableVertexAttribute(1);
                    rdgfx::setVertexAttribute(2, 2, rdgfx::VertexAttrFormat::Float, false, sizeof(RdVert), 20);
                    rdgfx::enableVertexAttribute(2);
                    rdgfx::setVertexAttribute(3, 1, rdgfx::VertexAttrFormat::Float, false, sizeof(RdVert), 28);
                    rdgfx::enableVertexAttribute(3);
                    rdgfx::bindVertexBuffer(0u);
                    rdgfx::bindVertexArray(0u);
                }
                RdVert barVerts[12]{};
                int vCount = 0;
                auto pushQuad = [&](float qy0, float qy1) {
                    barVerts[vCount + 0] = {{0.0f, qy0, 0.0f, 1.0f}, {0, 0, 0, 255}, {0.0f, 0.0f}, 0.0f};
                    barVerts[vCount + 1] = {{fbW, qy0, 0.0f, 1.0f}, {0, 0, 0, 255}, {1.0f, 0.0f}, 0.0f};
                    barVerts[vCount + 2] = {{0.0f, qy1, 0.0f, 1.0f}, {0, 0, 0, 255}, {0.0f, 1.0f}, 0.0f};
                    barVerts[vCount + 3] = {{fbW, qy0, 0.0f, 1.0f}, {0, 0, 0, 255}, {1.0f, 0.0f}, 0.0f};
                    barVerts[vCount + 4] = {{fbW, qy1, 0.0f, 1.0f}, {0, 0, 0, 255}, {1.0f, 1.0f}, 0.0f};
                    barVerts[vCount + 5] = {{0.0f, qy1, 0.0f, 1.0f}, {0, 0, 0, 255}, {0.0f, 1.0f}, 0.0f};
                    vCount += 6;
                };
                if (needTop)
                {
                    const float topEndY = (1.0f - static_cast<float>(rTp) / static_cast<float>(rh)) * fbH;
                    pushQuad(0.0f, topEndY);
                }
                if (needBot)
                {
                    const float botStartY = (1.0f - static_cast<float>(rBt) / static_cast<float>(rh)) * fbH;
                    pushQuad(botStartY, fbH);
                }
                rdgfx::enableShader();
                const float fbSizeVec[2] = { fbW, fbH };
                if (rdgfx::hasUniform(rdgfx::Uniform::FbSize)) rdSetUniformVec2(rdgfx::Uniform::FbSize, fbSizeVec);
                if (rdgfx::hasUniform(rdgfx::Uniform::Tex)) rdSetUniformInt(rdgfx::Uniform::Tex, 0);
                if (rdgfx::hasUniform(rdgfx::Uniform::Atst)) rdSetUniformInt(rdgfx::Uniform::Atst, 1);
                if (rdgfx::hasUniform(rdgfx::Uniform::FixAlpha)) rdSetUniformFloat(rdgfx::Uniform::FixAlpha, -1.0f);
                rdSetFog(0.0f, 0.0f, 0.0f, 0.0f);
                if (rdgfx::hasUniform(rdgfx::Uniform::Mode2d)) rdSetUniformInt(rdgfx::Uniform::Mode2d, 1);
                rdgfx::setViewport(0, 0, rw, rh);
                rdgfx::setScissorTest(false);
                rdgfx::setDepthTest(false);
                rdgfx::setDepthMask(false);
                rdgfx::setBlend(false);
                rdgfx::setColorMask(true, true, true, true);
                g_rdMaskCur = 15;
                rdgfx::setBackfaceCulling(false);
                rdgfx::updateVertexBuffer(s_rdBarsFinalVbo, barVerts, static_cast<int>(vCount * sizeof(RdVert)), 0);
                rdgfx::bindVertexArray(s_rdBarsFinalVao);
                rdgfx::drawArrays(rdgfx::PrimitiveTopology::Triangles, 0, vCount);
                rdgfx::bindVertexArray(0u);
                rdgfx::disableShader();
                rdgfx::setDepthMask(true);
                rdgfx::setBlendAlpha();
                rdgfx::setBackfaceCulling(true);
            }
        }
    }

    if (s_passLog) // FEAT-RD22
    {
        static std::chrono::steady_clock::time_point s_lastPass{};
        const auto nowP = std::chrono::steady_clock::now();
        if (std::chrono::duration_cast<std::chrono::milliseconds>(nowP - s_lastPass).count() >= 5000)
        {
            s_lastPass = nowP;
            for (int pi = 0; pi < passN; ++pi)
            {
                const RdPassEnt &e = passEnts[pi];
                ps2xSafeLog("[rdpass] fbp=%u xyoff=%u,%u scis=%u,%u-%u,%u vpo=%.1f,%.1f n=%u\n",
                            e.fbp, e.xo, e.yo, e.sx0, e.sy0, e.sx1, e.sy1,
                            static_cast<double>(e.vox), static_cast<double>(e.voy), e.n);
            }
            ps2xSafeLog("[rdpass] scissorSkipped(total)=%llu\n", static_cast<unsigned long long>(s_scissorSkipped));
        }
    }

    g_rd35.n3d = drawn3dThisFrame; // PROBE-RD35
    g_rd35.usedNew = usedNewComposition;
    g_rd35.chosen2d = chosen2dIdx;
    g_rd35.draws2d = draws2dThisFrame; // PROBE-RD35
    g_rd35.mainSerials = 0u;
    if (chosen2dIdx >= 0)
        for (const auto &mr : g_rdGpu.frames2d[chosen2dIdx].mainRanges)
            g_rd35.mainSerials += mr.last - mr.first + 1u;
    g_rd35.glErr = rdgfx::getLastError(); // RDG1
    g_rd35.valid = true;
    ++g_rdGpu.frames;
    if (drawn3dThisFrame > 0u) // FEAT-RD34
    {
        g_rdGpu.prevDrawn3dCount = drawn3dThisFrame;
        if (usedNewComposition)
            ++g_rdGpu.drawsNew;
        else
            ++g_rdGpu.drawsPrev;
    }
    else
    {
        ++g_rdGpu.drawsEmpty;
        if (g_rdGpu.lastEmptyReason == 1) ++g_rdGpu.drawsEmptySempty;
        else if (g_rdGpu.lastEmptyReason == 2) ++g_rdGpu.drawsEmptyMissing;
        else if (g_rdGpu.lastEmptyReason == 3) ++g_rdGpu.drawsEmptyOverwritten;
        else if (g_rdGpu.lastEmptyReason == 4) ++g_rdGpu.drawsEmptySkipped;
        else ++g_rdGpu.drawsEmptySempty;
    }
    if (usedNewComposition && chosen2dIdx >= 0) // FEAT-RD33 // FEAT-RD34
    {
        ++g_rdGpu.composedFrames;
        if (chosen2dIdx == 1)
            ++g_rdGpu.usedPrev2dFrames;
    }
    else
    {
        ++g_rdGpu.redrawPrevFrames;
    }
    g_rdGpu.totalMainSerials += static_cast<uint64_t>(g_rdGpu.lastMainSerialCount); // FEAT-RD33
    g_rdGpu.totalTris += g_rdGpu.frameTris; // FEAT-RD14
    g_rdGpu.totalVerts += g_rdGpu.frameVerts; // FEAT-RD14
    g_rdGpu.totalIndices += g_rdGpu.frameIndices; // FEAT-RD14
    g_rdGpu.totalSkippedDraws += static_cast<uint64_t>(g_rdGpu.lastSkippedDraws);
    g_rdGpu.totalMaskedDraws += static_cast<uint64_t>(g_rdGpu.lastMaskedDraws); // FEAT-RD2
    g_rdGpu.totalUnsupportedBlend += unsupBlend; // FEAT-RD2
    g_rdGpu.totalApproxAd += approxAd; // FEAT-RD7
    g_rdGpu.total2dDraws += draws2dThisFrame; // FEAT-RD8
    g_rdGpu.total2dZtested += ztested2dThisFrame; // FEAT-RD11
    g_rdGpu.total2dZclears += zclears2dThisFrame; // FEAT-RD20
    g_rdGpu.total2dTris += static_cast<uint64_t>(g_rdGpu.gpu2dVertCount / 3u); // FEAT-RD8
    g_rdGpu.totalRtSkipped += static_cast<uint64_t>(g_rdGpu.lastRtSkipped); // FEAT-RD8
    g_rdGpu.totalPointLineSkipped += static_cast<uint64_t>(g_rdGpu.lastPointLineSkipped); // FEAT-RD8
    g_rdc.totalCalls += g_rdc.calls; // FEAT-RD15
    const auto now = std::chrono::steady_clock::now();
    if (drawProfOn) // PROBE-FG5
    {
        ++g_fg5Prof.frames;
        g_fg5Prof.totalTicks += (fg5QpcNow() - fg5TotalT0);
        if (g_fg5Prof.secStart.time_since_epoch().count() == 0)
            g_fg5Prof.secStart = now;
        else if (now - g_fg5Prof.secStart >= std::chrono::seconds(1) && g_fg5Prof.frames > 0)
        {
            const uint32_t f = g_fg5Prof.frames;
            const double invF = 1.0 / static_cast<double>(f);
            ps2xSafeLog("[drawprof] frames=%u total=%.2f upload=%.2f prep=%.2f texLookup=%.2f stateBind=%.2f uniforms=%.2f drawCalls=%.2f other2D=%.2f submit=%.2f nBatches=%.0f nDraws=%.0f nTexBinds=%.0f nStateChanges=%.0f nUniformUpdates=%.0f chg=tex:%u alpha:%u test:%u prim:%u zbuf:%u fog:%u extraReplay=%u extraFull=%u replayMs=%.2f recordMs=%.2f\n",
                        f,
                        fg5QpcToMs(g_fg5Prof.totalTicks) * invF,
                        fg5QpcToMs(g_fg5Prof.uploadTicks) * invF,
                        fg5QpcToMs(g_fg5Prof.prepTicks) * invF,
                        fg5QpcToMs(g_fg5Prof.texLookupTicks) * invF,
                        fg5QpcToMs(g_fg5Prof.stateBindTicks) * invF,
                        fg5QpcToMs(g_fg5Prof.uniformsTicks) * invF,
                        fg5QpcToMs(g_fg5Prof.drawCallsTicks) * invF,
                        fg5QpcToMs(g_fg5Prof.other2DTicks) * invF,
                        fg5QpcToMs(g_fg5Prof.submitTicks) * invF,
                        static_cast<double>(g_fg5Prof.nBatches) * invF,
                        static_cast<double>(g_fg5Prof.nDraws) * invF,
                        static_cast<double>(g_fg5Prof.nTexBinds) * invF,
                        static_cast<double>(g_fg5Prof.nStateChanges) * invF,
                        static_cast<double>(g_fg5Prof.nUniformUpdates) * invF,
                        static_cast<unsigned int>(g_fg5Prof.chgTex / f),
                        static_cast<unsigned int>(g_fg5Prof.chgAlpha / f),
                        static_cast<unsigned int>(g_fg5Prof.chgTest / f),
                        static_cast<unsigned int>(g_fg5Prof.chgPrim / f),
                        static_cast<unsigned int>(g_fg5Prof.chgZbuf / f),
                        static_cast<unsigned int>(g_fg5Prof.chgFog / f),
                        g_fg5Prof.fg10ExtraReplay,
                        g_fg5Prof.fg10ExtraFull,
                        fg5QpcToMs(g_fg5Prof.fg10ReplayTicks) * invF,
                        fg5QpcToMs(g_fg5Prof.fg10RecordTicks) * invF);
            ps2xSafeLog("[drawprof2] skippedState=%u skippedUniform=%u merged=%u prepFilters=%.2f prepTexKey=%.2f prepVertexFix=%.2f prepMisc=%.2f\n", // FEAT-FG6 // PROBE-FG7
                        static_cast<unsigned int>(g_fg5Prof.skippedState / f),
                        static_cast<unsigned int>(g_fg5Prof.skippedUniform / f),
                        static_cast<unsigned int>(g_fg5Prof.mergedDraws / f),
                        fg5QpcToMs(g_fg5Prof.prepFiltersTicks) * invF,
                        fg5QpcToMs(g_fg5Prof.prepTexKeyTicks) * invF,
                        fg5QpcToMs(g_fg5Prof.prepVertexFixTicks) * invF,
                        fg5QpcToMs(std::max<int64_t>(0, g_fg5Prof.prepTicks - g_fg5Prof.prepFiltersTicks - g_fg5Prof.prepTexKeyTicks - g_fg5Prof.prepVertexFixTicks)) * invF);
            ps2xSafeLog("[drawprof-bind] pipeLook=%.2f(%u,miss=%u) bindPipe=%.2f(%u) bindDesc=%.2f(%u) bindVbIb=%.2f(%u) dynState=%.2f(%u) pushConst=%.2f(%u)\n", // PROBE-FG9
                        fg5QpcToMs(g_fg5Prof.fg9PipeLookTicks) * invF,
                        static_cast<unsigned int>(g_fg5Prof.fg9PipeLookCnt / f),
                        static_cast<unsigned int>(g_fg5Prof.fg9PipeMissCnt / f),
                        fg5QpcToMs(g_fg5Prof.fg9BindPipeTicks) * invF,
                        static_cast<unsigned int>(g_fg5Prof.fg9BindPipeCnt / f),
                        fg5QpcToMs(g_fg5Prof.fg9BindDescTicks) * invF,
                        static_cast<unsigned int>(g_fg5Prof.fg9BindDescCnt / f),
                        fg5QpcToMs(g_fg5Prof.fg9BindVbIbTicks) * invF,
                        static_cast<unsigned int>(g_fg5Prof.fg9BindVbIbCnt / f),
                        fg5QpcToMs(g_fg5Prof.fg9DynStateTicks) * invF,
                        static_cast<unsigned int>(g_fg5Prof.fg9DynStateCnt / f),
                        fg5QpcToMs(g_fg5Prof.fg9PushConstTicks) * invF,
                        static_cast<unsigned int>(g_fg5Prof.fg9PushConstCnt / f));
            ps2xSafeLog("[drawprof-chg] frame:%u clamp:%u tex1:%u texa:%u vpS:%u/%u vpO:%u/%u camHash:%u disc:%u pipe:%u blend:%u depth:%u scis:%u pcUpd:%u pcBytes:%u\n", // PROBE-FG7
                        static_cast<unsigned int>(g_fg5Prof.chgFrame / f),
                        static_cast<unsigned int>(g_fg5Prof.chgClamp / f),
                        static_cast<unsigned int>(g_fg5Prof.chgTex1 / f),
                        static_cast<unsigned int>(g_fg5Prof.chgTexa / f),
                        static_cast<unsigned int>(g_fg5Prof.chgVpS0 / f),
                        static_cast<unsigned int>(g_fg5Prof.chgVpS1 / f),
                        static_cast<unsigned int>(g_fg5Prof.chgVpO0 / f),
                        static_cast<unsigned int>(g_fg5Prof.chgVpO1 / f),
                        static_cast<unsigned int>(g_fg5Prof.chgCamHash / f),
                        static_cast<unsigned int>(g_fg5Prof.chgDisc / f),
                        static_cast<unsigned int>(g_fg5Prof.chgPipeKey / f),
                        static_cast<unsigned int>(g_fg5Prof.chgBlend / f),
                        static_cast<unsigned int>(g_fg5Prof.chgDepthFunc / f),
                        static_cast<unsigned int>(g_fg5Prof.chgScissor / f),
                        static_cast<unsigned int>(g_fg5Prof.chgPcUpdates / f),
                        static_cast<unsigned int>(g_fg5Prof.chgPcBytes / f));
            { // PROBE-FG8: per-frame PushConstants changed byte-offset histogram
                std::string pcHistLine;
                for (uint32_t w = 0u; w < 32u; ++w)
                {
                    const unsigned int cnt = static_cast<unsigned int>(g_fg5Prof.fg8PcWordHist[w] / f);
                    if (cnt == 0u) continue;
                    char buf[64];
                    std::snprintf(buf, sizeof(buf), " %u(%s)=%u", w * 4u, kFg8PcWordNames[w], cnt);
                    pcHistLine += buf;
                }
                if (!pcHistLine.empty())
                    ps2xSafeLog("[drawprof-pc]%s\n", pcHistLine.c_str());
            }
            if (g_fg7Top3.winStart.time_since_epoch().count() == 0) // PROBE-FG7
                g_fg7Top3.winStart = now;
            else if (now - g_fg7Top3.winStart >= std::chrono::seconds(5))
            {
                int top[3] = {-1, -1, -1};
                for (int i = 0; i < FG7_NUM_FIELDS; ++i)
                {
                    const uint64_t c = g_fg7Top3.fields[i].count;
                    if (c == 0) continue;
                    if (top[0] < 0 || c > g_fg7Top3.fields[top[0]].count) { top[2] = top[1]; top[1] = top[0]; top[0] = i; }
                    else if (top[1] < 0 || c > g_fg7Top3.fields[top[1]].count) { top[2] = top[1]; top[1] = i; }
                    else if (top[2] < 0 || c > g_fg7Top3.fields[top[2]].count) { top[2] = i; }
                }
                for (int k = 0; k < 3; ++k)
                {
                    if (top[k] < 0) break;
                    const Fg7FieldPairs &fp = g_fg7Top3.fields[top[k]];
                    ps2xSafeLog("[drawprof-top3] #%d %s=%llu pairs(%u): %llx->%llx %llx->%llx %llx->%llx %llx->%llx %llx->%llx %llx->%llx %llx->%llx %llx->%llx\n",
                                k + 1, kFg7FieldNames[top[k]], static_cast<unsigned long long>(fp.count), static_cast<unsigned int>(fp.nPairs),
                                static_cast<unsigned long long>(fp.oldV[0]), static_cast<unsigned long long>(fp.newV[0]),
                                static_cast<unsigned long long>(fp.oldV[1]), static_cast<unsigned long long>(fp.newV[1]),
                                static_cast<unsigned long long>(fp.oldV[2]), static_cast<unsigned long long>(fp.newV[2]),
                                static_cast<unsigned long long>(fp.oldV[3]), static_cast<unsigned long long>(fp.newV[3]),
                                static_cast<unsigned long long>(fp.oldV[4]), static_cast<unsigned long long>(fp.newV[4]),
                                static_cast<unsigned long long>(fp.oldV[5]), static_cast<unsigned long long>(fp.newV[5]),
                                static_cast<unsigned long long>(fp.oldV[6]), static_cast<unsigned long long>(fp.newV[6]),
                                static_cast<unsigned long long>(fp.oldV[7]), static_cast<unsigned long long>(fp.newV[7]));
                }
                g_fg7Top3 = Fg7Top3Tracker{};
                g_fg7Top3.winStart = now;
                for (uint32_t w = 0u; w < 32u; ++w) // PROBE-FG8
                {
                    const Fg8PcWordPairs &wp = g_fg8Pc5s[w];
                    if (wp.count == 0) continue;
                    ps2xSafeLog("[drawprof-pc5s] off=%u(%s)=%llu pairs(%u): %x->%x %x->%x %x->%x %x->%x %x->%x %x->%x\n",
                                w * 4u, kFg8PcWordNames[w], static_cast<unsigned long long>(wp.count), static_cast<unsigned int>(wp.nPairs),
                                wp.oldV[0], wp.newV[0], wp.oldV[1], wp.newV[1], wp.oldV[2], wp.newV[2],
                                wp.oldV[3], wp.newV[3], wp.oldV[4], wp.newV[4], wp.oldV[5], wp.newV[5]);
                }
                std::memset(g_fg8Pc5s, 0, sizeof(g_fg8Pc5s));
            }
            g_fg5Prof = Fg5DrawProfAcc{};
            g_fg5Prof.secStart = now;
        }
    }
    // PROBE-E3a: periodic 1-second ABE filter logging
    if (s_abeFilter.active)
    {
        static auto s_abeLastLog = std::chrono::steady_clock::now();
        if (now - s_abeLastLog >= std::chrono::seconds(1))
        {
            ps2xSafeLog("[abefilter] drawn3d=%llu drawn2d=%llu skipped=%llu\n",
                        static_cast<unsigned long long>(s_abeDrawn3dSec),
                        static_cast<unsigned long long>(s_abeDrawn2dSec),
                        static_cast<unsigned long long>(s_abeSkippedSec));
            s_abeDrawn3dSec = 0;
            s_abeDrawn2dSec = 0;
            s_abeSkippedSec = 0;
            s_abeLastLog = now;
        }
    }
    // PROBE-E3d: periodic 1-second TEX filter logging
    if (s_texFilter.active)
    {
        static auto s_texLastLog = std::chrono::steady_clock::now();
        if (now - s_texLastLog >= std::chrono::seconds(1))
        {
            ps2xSafeLog("[texfilter] drawn3d=%llu drawn2d=%llu skipped=%llu\n",
                        static_cast<unsigned long long>(s_texDrawn3dSec),
                        static_cast<unsigned long long>(s_texDrawn2dSec),
                        static_cast<unsigned long long>(s_texSkippedSec));
            s_texDrawn3dSec = 0;
            s_texDrawn2dSec = 0;
            s_texSkippedSec = 0;
            s_texLastLog = now;
        }
    }
    // PROBE-E8e: periodic 1-second state ring probe
    if (s_stateLogOn)
    {
        static auto s_e8eLastLog = std::chrono::steady_clock::now();
        if (now - s_e8eLastLog >= std::chrono::seconds(1))
        {
            uint32_t writesSec = 0u;
            const uint32_t head = ps2xRdE8eStateHead(&writesSec);
            const uint32_t minK = (s_e8eBatches3d > 0u) ? s_e8eMinKick : 0u;
            const uint32_t maxK = (s_e8eBatches3d > 0u) ? s_e8eMaxKick : 0u;
            ps2xSafeLog("[e8e] head=%u writes/s=%u batches3d/s=%u noState=%u gsOkFalse=%u wrapped=%u neverWritten=%u zero=%u minKick=%u maxKick=%u\n",
                        head, writesSec, s_e8eBatches3d, s_e8eNoState, s_e8eGsOkFalse,
                        s_e8eWrapped, s_e8eNeverWritten, s_e8eZero, minK, maxK);
            s_e8eBatches3d = 0u;
            s_e8eNoState = 0u;
            s_e8eGsOkFalse = 0u;
            s_e8eWrapped = 0u;
            s_e8eNeverWritten = 0u;
            s_e8eZero = 0u;
            s_e8eMinKick = ~0u;
            s_e8eMaxKick = 0u;
            s_e8eLastLog = now;
        }
    }
    if (std::chrono::duration_cast<std::chrono::milliseconds>(now - g_rdGpu.lastLog).count() >= 5000)
    {
        g_rdGpu.lastLog = now;
        const double fr = g_rdGpu.frames ? static_cast<double>(g_rdGpu.frames) : 1.0;
        ps2xSafeLog("[rd] frames=%u tris/frame=%.0f verts/frame=%.0f indices/frame=%.0f skippedDraws/frame=%.1f maskedDraws/frame=%.1f unsupBlend/frame=%.1f approxAd/frame=%.1f\n",
                    g_rdGpu.frames,
                    static_cast<double>(g_rdGpu.totalTris) / fr,
                    static_cast<double>(g_rdGpu.totalVerts) / fr,
                    static_cast<double>(g_rdGpu.totalIndices) / fr,
                    static_cast<double>(g_rdGpu.totalSkippedDraws) / fr,
                    static_cast<double>(g_rdGpu.totalMaskedDraws) / fr,
                    static_cast<double>(g_rdGpu.totalUnsupportedBlend) / fr,
                    static_cast<double>(g_rdGpu.totalApproxAd) / fr); // FEAT-RD7 // FEAT-RD14
        ps2xSafeLog("[rd] glcalls/frame=%.0f idx32=%d uploadMs=%.2f\n", static_cast<double>(g_rdc.totalCalls) / fr, rdIdx32On() ? 1 : 0, g_rdGpu.totalUploadMs / fr); // FEAT-RD15 // FIX-RD90
        ps2xSafeLog("[rd] afail2pass/frame=%.1f afailNever/frame=%.1f\n", static_cast<double>(g_rdAfail2Pass) / fr, static_cast<double>(g_rdAfailNever) / fr); // FEAT-RD30
        ps2xSafeLog("[rd] date/frame=%.1f dateWithAbe/frame=%.1f\n", static_cast<double>(g_rdDateCount) / fr, static_cast<double>(g_rdDateAbeCount) / fr); // FEAT-RD25
        { // FEAT-RD23
            const uint64_t mx = ps2xRdMainXyoff();
            ps2xSafeLog("[rd] noState3d/frame=%.1f rtPass3d/frame=%.1f mainXyoff=%lld,%lld\n",
                        static_cast<double>(s_noState3dTotal) / fr, static_cast<double>(s_rtPass3dTotal) / fr,
                        mx == ~0ull ? -1ll : static_cast<long long>(mx & 0xFFFFull),
                        mx == ~0ull ? -1ll : static_cast<long long>((mx >> 32) & 0xFFFFull));
        }
        ps2xSafeLog("[rd2d] draws/frame=%.1f tris/frame=%.1f rtSkipped=%.1f pointLineSkipped=%.1f\n",
                    static_cast<double>(g_rdGpu.total2dDraws) / fr,
                    static_cast<double>(g_rdGpu.total2dTris) / fr,
                    static_cast<double>(g_rdGpu.totalRtSkipped) / fr,
                    static_cast<double>(g_rdGpu.totalPointLineSkipped) / fr); // FEAT-RD8
        ps2xSafeLog("[rd2d] ztested/frame=%.1f zclears2d/frame=%.2f vpZ=%f,%f\n",
                    static_cast<double>(g_rdGpu.total2dZtested) / fr,
                    static_cast<double>(g_rdGpu.total2dZclears) / fr, // FEAT-RD20
                    g_rdGpu.vpScaleZ,
                    g_rdGpu.vpOffsetZ); // FEAT-RD11
        ps2xSafeLog("[rd] composed=%u redrawPrev=%u usedPrev2d=%u mainSerials/frame=%.0f noMainFrames=%u repeatFrames=%u classicFrames=%u tailClears=%u partial=%u\n",
                    g_rdGpu.composedFrames,
                    g_rdGpu.redrawPrevFrames,
                    g_rdGpu.usedPrev2dFrames,
                    static_cast<double>(g_rdGpu.totalMainSerials) / fr,
                    g_rdGpu.noMainFrames,
                    g_rdRepeatFrames.load(std::memory_order_relaxed),
                    g_rdClassicFramesTotal.load(std::memory_order_relaxed),
                    s_tailClearsDropped,
                    s_partialFrames); // FEAT-RD33 // FEAT-RD33b // FEAT-RD33c // FEAT-RD36 // FEAT-RD37
        ps2xSafeLog("[rd] draws: new=%u prev=%u empty=%u (Sempty=%u missing=%u overwritten=%u skipped=%u)\n",
                    g_rdGpu.drawsNew,
                    g_rdGpu.drawsPrev,
                    g_rdGpu.drawsEmpty,
                    g_rdGpu.drawsEmptySempty,
                    g_rdGpu.drawsEmptyMissing,
                    g_rdGpu.drawsEmptyOverwritten,
                    g_rdGpu.drawsEmptySkipped); // FEAT-RD34
        ps2xSafeLog("[rd] gsState=%u parsedFallback=%u stateChangesInKick=%u mergedSpan=%u\n",
                    g_rdGpu.gsStateCount,
                    g_rdGpu.parsedFallbackCount,
                    g_rdStateChangesInKick.exchange(0u, std::memory_order_relaxed),
                    g_rdMergedSpan.exchange(0u, std::memory_order_relaxed)); // FEAT-RD17
        ps2xSafeLog("[rd] rtSkipped3d/frame=%.1f\n", static_cast<double>(g_rdGpu.rtSkipped3d) / fr); // FEAT-RD19
        ps2xSafeLog("[rd] fbFeedbackSkipped/frame=%.1f\n", static_cast<double>(s_fbFeedbackSkipped) / fr); // FEAT-RD28b
        s_fbFeedbackSkipped = 0u;
        g_rdGpu.rtSkipped3d = 0u;
        g_rdGpu.gsStateCount = 0u;
        g_rdGpu.parsedFallbackCount = 0u;
    }
    if (rdFbTexOn()) // FIX-RD79
    {
        static auto s_fbTexLastLog = std::chrono::steady_clock::now();
        if (std::chrono::duration_cast<std::chrono::milliseconds>(now - s_fbTexLastLog).count() >= 2000)
        {
            s_fbTexLastLog = now;
            ps2xSafeLog("[rdfb] used=%u copies=%u frozen=%u last=%u blend=%u lastf=%.3f snaps=%u snapUsed=%u snapSkippedNoGeom=%u copyskip=%u pal=%u palFail=%u palFb=%u a1=%u psm27why=%u/%u/%u/%u/%u/%u/ok=%u lastValid=%d lastId=%u prevId=%u nftrim=%u nfskip=%u\n", s_fbTexUsed, s_fbTexCopies, s_fbTexFrozen, s_fbTexLastCopies, s_fbTexBlendCount, s_fbTexLastF, s_snapCount, s_snapUsedCount, s_snapSkippedNoGeom, s_fbCopySkip, s_fbTexPal, s_fbTexPalFail, s_fbTexPalFb, s_fbTexAlphaFix, s_psm27WhyOff, s_psm27WhyNoPrev, s_psm27WhyNotFb, s_psm27WhyDispFbp, s_psm27WhyBadPsm, s_psm27WhyNoRange, s_psm27Ok, s_lastSceneFilled ? 1 : 0, s_lastSceneTexId, s_prevTexId, s_nextFrameTrim, s_nextFrameSkip); // FIX-RD79 // FIX-RD80 // FIX-RD81 // FIX-RD81b // FIX-RD82B // PROBE-RD82C // FIX-RD82J // FIX-RD84 // FIX-RD85 // FIX-RD85B // FIX-RD86 // FIX-RD87 // FIX-RD88 // FIX-RD88B
        }
    }
    s_v3nLast3dSeq = g_rdGpu.last3dSeq; // PROBE-V3N
    s_v3nLast2dSeq = g_rdGpu.last2dSeq; // PROBE-V3N
    uint32_t v3nFlags = 0; // PROBE-V3N
    if (v3nNew3d) v3nFlags |= (1u << 0); // PROBE-V3N
    if (v3nNew2d) v3nFlags |= (1u << 1); // PROBE-V3N
    if (!v3nNew3d && !v3nNew2d) v3nFlags |= (1u << 2); // PROBE-V3N
    s_v3nLastFlags = v3nFlags;       // PROBE-V3N
    s_v3oLastChosen2d = chosen2dIdx; // PROBE-V3O
    s_v3oLastCoverFail = coverFail;  // PROBE-V3O
    if (t1TransLogOn()) // PROBE-T1
    {
        uint32_t uf = 0u, ua = 0u;
        t1CountUsedFades(g_rdGpu.local2dBatches, g_rdGpu.local2dScratch, uf, ua);
        const uint32_t age2d = (s_t1Used2dPubPresent > 0u && t1Present >= s_t1Used2dPubPresent) ? (t1Present - s_t1Used2dPubPresent) : 0u;
        t1LogCompAndHold(t1Present, v3nNew3d, v3nNew2d, chosen2dIdx >= 0 ? chosen2dIdx : s_t1LastChosen2d, coverFail, !usedNewComposition && g_rdGpu.hasCompleteComposition, g_rd2dSeq, g_rdGpu.last2dSeq, static_cast<uint32_t>(g_rdGpu.local2dBatches.size()), uf, ua, age2d);
    }
    recordPicOrder(pic2dSeq, pic3dSeq, pic2dSeq, picWhy); // FIX-T88
    return true;
}

void ps2xRd35Describe(char *buf, size_t cap) // PROBE-RD35
{
    int o = std::snprintf(buf, cap, "valid=%d drawn3d=%u drawn2d=%u n2d=%u usedNewComp=%d redrawPrev=%d chosen2d=%d mainSerials=%u glErr=0x%x",
                          g_rd35.valid ? 1 : 0, g_rd35.n3d, g_rd35.draws2d, g_rd35.n2d, g_rd35.usedNew ? 1 : 0, g_rd35.usedNew ? 0 : 1, g_rd35.chosen2d,
                          g_rd35.mainSerials, g_rd35.glErr);
    const uint32_t cnt = g_rd35.n2d < 3u ? g_rd35.n2d : 3u;
    for (uint32_t k = 0; k < cnt && o > 0 && static_cast<size_t>(o) < cap; ++k)
    {
        const Rd35Rec &r = g_rd35.last[(g_rd35.n2d - 1u - k) % 3u];
        o += std::snprintf(buf + o, cap - static_cast<size_t>(o), " | 2d[-%u] prim=%llx alpha=%llx frame=%llx tex0=%llx bb=%.0f,%.0f-%.0f,%.0f",
                           k, static_cast<unsigned long long>(r.prim), static_cast<unsigned long long>(r.alpha),
                           static_cast<unsigned long long>(r.frame), static_cast<unsigned long long>(r.tex0),
                           static_cast<double>(r.bb[0]), static_cast<double>(r.bb[1]), static_cast<double>(r.bb[2]), static_cast<double>(r.bb[3]));
    }
}
