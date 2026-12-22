#include "runtime/gs/gs_frontend.h"
#include "runtime/gs/gs_cpu_backend.h"
#include "ps2_log.h"
#include "runtime/ps2_memory.h"
#include "probe_ae.h"
void ps2xSafeLog(const char *fmt, ...); // stderr is routed to NUL unless PS2X_VERBOSE_LOG=1
namespace probe_ae {
    void bhLog(const char *fmt, ...);
}
#include <atomic>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <sstream>
#include <vector>
#include <unordered_map>
#include <cstdlib>
#include <chrono>
#include <intrin.h>
#include <atomic>
std::atomic<uint64_t> g_gqBuild{0}, g_gqSubmit{0}, g_gqDraws{0}; // PROBE-GQ2
// PROBE-RDP: per-site rdtsc accounting (GS thread only; 0 noteDraw, 1 noteClut, 2 markDest, 3 0x7F nop)
#include <cstdlib> // PROBE-RDP
extern std::atomic<uint64_t> g_hostPresentSeq; // PROBE-RDP
bool g_rdpOn = []() { const char *e = std::getenv("PS2X_RD_PROF"); return e && e[0] == '1'; }(); // PROBE-RDP
uint64_t g_rdpCyc[4] = {0, 0, 0, 0}; // PROBE-RDP
uint32_t g_rdpCnt[4] = {0, 0, 0, 0}; // PROBE-RDP
static uint32_t s_rdpQueueDraws = 0u; // PROBE-RDP
struct RdpScope // PROBE-RDP
{
    int id; uint64_t t0;
    explicit RdpScope(int i) : id(i), t0(g_rdpOn ? __rdtsc() : 0ull) {} // PROBE-RDP
    ~RdpScope() { if (g_rdpOn) { g_rdpCyc[id] += __rdtsc() - t0; ++g_rdpCnt[id]; } } // PROBE-RDP
};
extern void ps2xSafeLog(const char *fmt, ...); // PROBE-RDP
extern uint64_t g_rdpNoteSubCyc[6]; // FEAT-RD45: 0=rt, 1=fast, 2=clut, 3=quickKey, 4=rawCrc, 5=decode
extern uint64_t g_rdpRtSubCyc[4];   // FEAT-RD46: 0=rt_a(fb), 1=rt_b(mask), 2=rt_c(mutex), 3=rt_d(sync)
static void rdpMaybeReport() // PROBE-RDP
{
    static uint64_t s_cyc0 = 0, s_seq0 = 0;
    static std::chrono::steady_clock::time_point s_t0;
    static bool s_init = false;
    const auto now = std::chrono::steady_clock::now();
    if (!s_init)
    {
        s_init = true; s_t0 = now; s_cyc0 = __rdtsc(); s_seq0 = g_hostPresentSeq.load(std::memory_order_relaxed);
        return;
    }
    const double dms = std::chrono::duration<double, std::milli>(now - s_t0).count();
    if (dms < 5000.0)
        return;
    const uint64_t cyc = __rdtsc() - s_cyc0;
    const uint64_t seq = g_hostPresentSeq.load(std::memory_order_relaxed);
    const double frames = static_cast<double>(seq - s_seq0 ? seq - s_seq0 : 1);
    const double cpm = static_cast<double>(cyc) / dms; // cycles per ms
    auto ms = [&](int i) { return static_cast<double>(g_rdpCyc[i]) / cpm / frames; };
    auto cn = [&](int i) { return static_cast<unsigned>(static_cast<double>(g_rdpCnt[i]) / frames); };
    auto subMs = [&](int i) { return static_cast<double>(g_rdpNoteSubCyc[i]) / cpm / frames; }; // FEAT-RD45
    auto rtSubMs = [&](int i) { return static_cast<double>(g_rdpRtSubCyc[i]) / cpm / frames; }; // FEAT-RD46
    ps2xSafeLog("[rdprof] per-frame ms: noteDraw=%.2f(%u) noteClut=%.2f(%u) markDest=%.2f(%u) nop=%.2f(%u) queueDraws=%u noteSub[rt=%.2f(rt_a=%.2f rt_b=%.2f rt_c=%.2f rt_d=%.2f) fast=%.2f clut=%.2f qk=%.2f crc=%.2f dec=%.2f]\n",
                ms(0), cn(0), ms(1), cn(1), ms(2), cn(2), ms(3), cn(3),
                static_cast<unsigned>(static_cast<double>(s_rdpQueueDraws) / frames),
                subMs(0), rtSubMs(0), rtSubMs(1), rtSubMs(2), rtSubMs(3), subMs(1), subMs(2), subMs(3), subMs(4), subMs(5));
    for (int i = 0; i < 4; ++i) { g_rdpCyc[i] = 0; g_rdpCnt[i] = 0; }
    for (int i = 0; i < 6; ++i) { g_rdpNoteSubCyc[i] = 0; } // FEAT-RD45
    for (int i = 0; i < 4; ++i) { g_rdpRtSubCyc[i] = 0; }   // FEAT-RD46
    s_rdpQueueDraws = 0u; s_t0 = now; s_cyc0 = __rdtsc(); s_seq0 = seq;
}
extern bool ps2xRdViewOn(); // FEAT-RD5
extern bool ps2xRdActive(); // FEAT-RD49
extern bool ps2xRdTakeoverOn(); // FEAT-RD12
extern void ps2xRdResetState(); // FEAT-RD49
extern void ps2xRdSetPresentSize(uint32_t w, uint32_t h); // FEAT-RD12
extern void ps2xRdSetDisplayBlend(float f); // FIX-RD80
extern void ps2xRdNoteSnapshot(uint32_t destFbp, int w, int h); // FIX-RD81
static bool rd80FbTexOn() // FIX-RD80
{
    static const bool s_on = []() {
        extern void ps2xLoadConfig();
        ps2xLoadConfig();
        const char *e = std::getenv("PS2X_RD_FBTEX");
        return e && e[0] == '1';
    }();
    return s_on;
}
static bool rd81SnapOn() // FIX-RD81
{
    static const bool s_on = []() {
        if (!rd80FbTexOn())
            return false;
        const char *e = std::getenv("PS2X_RD_SNAP");
        return !(e && e[0] == '0');
    }();
    return s_on;
}
extern void ps2xRdNoteDraw(uint32_t serial, uint64_t tex0, uint64_t texa, const uint8_t *vram, const uint16_t *clut512); // FEAT-RD5
extern void ps2xRdNoteState(uint32_t serial, uint64_t prim, uint64_t alpha, uint64_t test, uint64_t frame,
                            uint64_t zbuf, uint64_t tex0, uint64_t tex1, uint64_t clamp, uint64_t texa, uint64_t fba); // FEAT-RD17
extern std::atomic<uint32_t> g_rdStateChangesInKick; // FEAT-RD17
extern void ps2xRdNoteXyoff(uint32_t serial, uint64_t xyoff); // FEAT-RD21
extern void ps2xRdNoteScissor(uint32_t serial, uint64_t scis); // FEAT-RD22
extern const uint16_t *ps2xRdActiveClut(); // FEAT-RD5
extern bool ps2xRdIsFbFeedback(uint32_t serial); // PROBE-RD78
extern std::atomic<uint32_t> g_devWarpSeq; // PROBE-RD78
static const int s_rd78TrLogMode = []() { // PROBE-RD78C
    const char *e = std::getenv("PS2X_RD_TRLOG");
    if (!e) return 0;
    if (e[0] == '2') return 2;
    if (e[0] == '1') return 1;
    return 0;
}();
static const bool s_rd78TrLogOn = (s_rd78TrLogMode == 1); // PROBE-RD78
struct Rd78GeomRec // PROBE-RD78
{
    uint32_t fbp;
    uint8_t kept;
    uint8_t tme;
    uint8_t abe;
    uint8_t prim;
    uint64_t alpha;
    uint64_t tex0;
    uint64_t test;
    uint32_t count;
    int x0, y0, x1, y1;
    uint32_t rgba0;
    uint32_t tbw; // PROBE-RD78C
    uint32_t serial; // PROBE-RD78C
    uint8_t isFb; // PROBE-RD78C
    uint32_t vtxCnt; // PROBE-RD78C
    float vx[3], vy[3], vu[3], vv[3]; // PROBE-RD78C
    uint32_t fbmsk; // PROBE-RD78D
    uint8_t fpsm; // PROBE-RD78D
    uint8_t fba; // PROBE-RD78D
    uint8_t zmsk; // PROBE-RD78D
    uint32_t zbp; // PROBE-RD78D
    uint32_t rgba1; // PROBE-RD78D
    uint32_t rgba2; // PROBE-RD78D
};
static std::atomic<bool> s_rd78Armed{false}; // PROBE-RD78
static std::vector<Rd78GeomRec> s_rd78GeomRecs; // PROBE-RD78
static uint32_t s_rdCurSerial = 0u;       // FEAT-RD5
static uint32_t s_rdLastNotedSerial = 0u; // FEAT-RD5
static uint32_t s_rdLastStateSerial = 0u; // FEAT-RD17
static uint64_t s_rdFirstAlpha = 0ull;    // FEAT-RD17
static uint64_t s_rdFirstFrame = 0ull;    // FEAT-RD17
static uint64_t s_rdFirstTest = 0ull;     // FEAT-RD17
static bool s_rdKickStateChanged = false; // FEAT-RD17
static uint32_t s_rdLastNonZeroSerial = 0u; // FEAT-RD8
static uint32_t s_rdMainFbp = 0xFFFFFFFFu;  // FEAT-RD8b
static uint32_t s_rd2dTexCounter = 1u;      // FEAT-RD8
static uint32_t s_uiCurLayer = 0xFFu; // FIX-UI2
bool g_rdCurDrawIsGeom = false;             // FEAT-RD18
std::atomic<bool> g_rdForceClassic{false};  // FEAT-RD48
std::atomic<uint64_t> g_rdFrameRtSyncCyc{0ull}; // FEAT-RD48
static std::atomic<uint32_t> s_rdLatchPrims{0u}; // FEAT-RD50
static std::atomic<int8_t> s_rdForceClassicModeCache{-1}; // PERF-PF1
static inline int rdForceClassicMode() // FEAT-RD48: 0=never, 1=always, 2=auto
{
    int8_t v = s_rdForceClassicModeCache.load(std::memory_order_relaxed);
    if (v < 0)
    {
        const char *e = std::getenv("PS2X_RD_FORCECLASSIC");
        if (e && e[0] == '0') v = 0;
        else if (e && e[0] == '1') v = 1;
        else v = 2;
        s_rdForceClassicModeCache.store(v, std::memory_order_relaxed);
    }
    return v;
}
static std::atomic<int8_t> s_rdViewOnCache{-1}; // PERF-PF1
static inline bool rdViewOnFast()
{
    int8_t v = s_rdViewOnCache.load(std::memory_order_relaxed);
    if (v < 0)
    {
        extern void ps2xLoadConfig(); // FIX-CFG1
        ps2xLoadConfig(); // FIX-CFG1
        v = ps2xRdViewOn() ? 1 : 0;
        s_rdViewOnCache.store(v, std::memory_order_relaxed);
    }
    return v != 0;
}
bool ps2xRdForceClassic() // FEAT-RD48
{
    const int mode = rdForceClassicMode();
    if (mode == 0) return false;
    if (mode == 1) return true;
    return g_rdForceClassic.load(std::memory_order_acquire);
}
static std::atomic<uint64_t> s_rdFastGeomQwords{0ull}; // FEAT-RD38
static uint32_t s_rdFastGeomLastSerial = 0u;           // FEAT-RD38
static inline bool rdFastGeomOn()                      // FEAT-RD38
{
    static const bool enabled = []() {
        const char *e = std::getenv("PS2X_RD_FASTGEOM");
        return !(e && e[0] == '0'); // FEAT-RD38: default ON, PS2X_RD_FASTGEOM=0 disables
    }();
    return enabled && ps2xRdTakeoverOn() && !ps2xRdForceClassic(); // FEAT-RD48
}
bool ps2xRdFastGeomOn() // FEAT-RD40
{
    return rdFastGeomOn();
}
static inline bool rdFrameCutOn() // FEAT-RD54: frame-boundary aware 2D publishing (PS2X_RD_FRAMECUT=0 disables)
{
    static const bool enabled = []() {
        const char *e = std::getenv("PS2X_RD_FRAMECUT");
        return !(e && e[0] == '0');
    }();
    return enabled;
}
static inline bool rdIsPureVertexPackedReg(uint8_t reg) // FEAT-RD38
{
    return (reg >= 0x01u && reg <= 0x05u) || reg == 0x0Au || reg == 0x0Cu || reg == 0x0Du || reg == 0x0Fu;
}
bool g_rdClassicPresentRequested = false;   // FEAT-RD18
std::atomic<bool> g_rdFrameIsClassic{false}; // FEAT-RD18
std::atomic<bool> g_rdFrameIsFx{false};      // FXC1
std::atomic<bool> g_rdLastFrameClassic{true}; // FIX-VL1
bool ps2xRdLastFrameClassic()                 // FIX-VL1
{
    return g_rdLastFrameClassic.load(std::memory_order_acquire);
}
extern std::atomic<uint32_t> g_rdRepeatFrames;       // FEAT-RD33c
extern std::atomic<uint32_t> g_rdClassicFramesTotal; // FEAT-RD33c
static std::atomic<bool> s_rdFrameHasGeom{false}; // FEAT-RD18
static std::atomic<uint32_t> s_rdFrameGeomFbp{0xFFFFFFFFu}; // FEAT-RD18b
static std::atomic<uint32_t> s_rdDispFbps[4] = {{0xFFFFFFFFu}, {0xFFFFFFFFu}, {0xFFFFFFFFu}, {0xFFFFFFFFu}}; // FEAT-RD19
static std::atomic<uint32_t> s_rdDispFbpNext{0u}; // FEAT-RD19
static std::atomic<uint32_t> s_rdDispFbw[4] = {{10u}, {10u}, {10u}, {10u}}; // FEAT-RD28b
static void rdNoteDispFbp(uint64_t dispfb) // FEAT-RD19
{
    const uint32_t fbp = static_cast<uint32_t>(dispfb & 0x1FFull);
    for (int i = 0; i < 4; ++i)
        if (s_rdDispFbps[i].load(std::memory_order_relaxed) == fbp)
            return;
    const uint32_t slot = s_rdDispFbpNext.fetch_add(1u, std::memory_order_relaxed) & 3u;
    s_rdDispFbw[slot].store(static_cast<uint32_t>((dispfb >> 9) & 0x3Full), std::memory_order_relaxed); // FEAT-RD28b
    s_rdDispFbps[slot].store(fbp, std::memory_order_relaxed);
}
bool ps2xRdIsDisplayFbp(uint32_t fbp) // FEAT-RD19
{
    for (int i = 0; i < 4; ++i)
        if (s_rdDispFbps[i].load(std::memory_order_relaxed) == fbp)
            return true;
    return false;
}
bool ps2xRdHasDisplayFbp() // FEAT-RD19
{
    for (int i = 0; i < 4; ++i)
        if (s_rdDispFbps[i].load(std::memory_order_relaxed) != 0xFFFFFFFFu)
            return true;
    return false;
}
static bool s_rdRunIsGeom = false;         // FEAT-RD18
// FEAT-RD23: main 3D pass = (FBP, XYOFFSET) with most geometry kicks in the previous frame
static std::atomic<uint64_t> s_rdPassKey[8] = {{~0ull}, {~0ull}, {~0ull}, {~0ull}, {~0ull}, {~0ull}, {~0ull}, {~0ull}}; // FEAT-RD23
static std::atomic<uint32_t> s_rdPassCnt[8]; // FEAT-RD23
static std::atomic<uint64_t> s_rdMainKey{~0ull}; // FEAT-RD23
static uint64_t rdPassKey(uint32_t fbp, uint64_t ofx, uint64_t ofy) // FEAT-RD23
{
    return (static_cast<uint64_t>(fbp & 0x1FFu) << 32) | ((ofx & 0xFFFFull) << 16) | (ofy & 0xFFFFull);
}
static void rdNotePassKick(uint32_t fbp, uint64_t ofx, uint64_t ofy) // FEAT-RD23
{
    const uint64_t k = rdPassKey(fbp, ofx, ofy);
    for (int i = 0; i < 8; ++i)
    {
        const uint64_t cur = s_rdPassKey[i].load(std::memory_order_relaxed);
        if (cur == k)
        {
            s_rdPassCnt[i].fetch_add(1u, std::memory_order_relaxed);
            return;
        }
        if (cur == ~0ull)
        {
            uint64_t exp = ~0ull;
            s_rdPassKey[i].compare_exchange_strong(exp, k, std::memory_order_relaxed);
            if (exp == ~0ull || exp == k)
            {
                s_rdPassCnt[i].fetch_add(1u, std::memory_order_relaxed);
                return;
            }
        }
    }
}
static void rdRollPassFrame() // FEAT-RD23: called once per presented frame
{
    uint32_t best = 0u;
    uint64_t bestKey = ~0ull;
    struct E8fSlot { uint64_t k; uint32_t n; }; // PROBE-E8f
    E8fSlot seenSlots[8]; // PROBE-E8f
    for (int i = 0; i < 8; ++i)
    {
        const uint32_t n = s_rdPassCnt[i].exchange(0u, std::memory_order_relaxed);
        const uint64_t k = s_rdPassKey[i].exchange(~0ull, std::memory_order_relaxed);
        seenSlots[i] = {k, n}; // PROBE-E8f
        if (k != ~0ull && n > best)
        {
            best = n;
            bestKey = k;
        }
    }
    if (best > 0u)
        s_rdMainKey.store(bestKey, std::memory_order_relaxed);

    // PROBE-E8f: accumulate pass statistics per second
    static const bool s_e8fPassLog = []{
        const char *e = std::getenv("PS2X_RD_PASSLOG");
        return e && e[0] == '1';
    }();
    if (s_e8fPassLog)
    {
        struct PassAcc { uint64_t key; uint32_t n; uint32_t won; };
        static std::vector<PassAcc> s_acc;
        static auto s_lastLog = std::chrono::steady_clock::now();

        for (int i = 0; i < 8; ++i)
        {
            const uint64_t k = seenSlots[i].k;
            const uint32_t n = seenSlots[i].n;
            if (k == ~0ull || n == 0u)
                continue;
            bool found = false;
            for (auto &entry : s_acc)
            {
                if (entry.key == k)
                {
                    entry.n += n;
                    found = true;
                    break;
                }
            }
            if (!found)
                s_acc.push_back({k, n, 0u});
        }
        if (best > 0u && bestKey != ~0ull)
        {
            for (auto &entry : s_acc)
            {
                if (entry.key == bestKey)
                {
                    entry.won += 1u;
                    break;
                }
            }
        }

        const auto now = std::chrono::steady_clock::now();
        if (now - s_lastLog >= std::chrono::seconds(1))
        {
            std::sort(s_acc.begin(), s_acc.end(), [](const PassAcc &a, const PassAcc &b) {
                return a.n > b.n;
            });
            const uint64_t chKey = s_rdMainKey.load(std::memory_order_relaxed);
            const uint32_t chFbp = (chKey != ~0ull) ? static_cast<uint32_t>((chKey >> 32) & 0x1FFull) : 0u;
            const uint32_t chOfx = (chKey != ~0ull) ? static_cast<uint32_t>((chKey >> 16) & 0xFFFFull) : 0u;
            const uint32_t chOfy = (chKey != ~0ull) ? static_cast<uint32_t>(chKey & 0xFFFFull) : 0u;

            struct KeyDec { uint32_t fbp = 0, ofx = 0, ofy = 0, n = 0, won = 0; };
            KeyDec top[3];
            for (size_t i = 0; i < 3 && i < s_acc.size(); ++i)
            {
                top[i].fbp = static_cast<uint32_t>((s_acc[i].key >> 32) & 0x1FFull);
                top[i].ofx = static_cast<uint32_t>((s_acc[i].key >> 16) & 0xFFFFull);
                top[i].ofy = static_cast<uint32_t>(s_acc[i].key & 0xFFFFull);
                top[i].n = s_acc[i].n;
                top[i].won = s_acc[i].won;
            }
            ps2xSafeLog("[e8f-pass] chosen fbp=%u ofx=%u ofy=%u | k0 fbp=%u ofx=%u ofy=%u n=%u won=%u | k1 fbp=%u ofx=%u ofy=%u n=%u won=%u | k2 fbp=%u ofx=%u ofy=%u n=%u won=%u\n",
                        chFbp, chOfx, chOfy,
                        top[0].fbp, top[0].ofx, top[0].ofy, top[0].n, top[0].won,
                        top[1].fbp, top[1].ofx, top[1].ofy, top[1].n, top[1].won,
                        top[2].fbp, top[2].ofx, top[2].ofy, top[2].n, top[2].won);
            s_acc.clear();
            s_lastLog = now;
        }
    }
}
bool ps2xRdIsMainPass(uint32_t fbp, uint64_t xyoffset) // FEAT-RD23: xyoffset = ofx | ofy<<32
{
    const uint64_t m = s_rdMainKey.load(std::memory_order_relaxed);
    if (m == ~0ull)
        return true;
    return rdPassKey(fbp, xyoffset & 0xFFFFull, (xyoffset >> 32) & 0xFFFFull) == m;
}
uint64_t ps2xRdMainXyoff() // FEAT-RD23: ofx | ofy<<32, or ~0 if unknown
{
    const uint64_t m = s_rdMainKey.load(std::memory_order_relaxed);
    if (m == ~0ull)
        return ~0ull;
    return ((m >> 16) & 0xFFFFull) | ((m & 0xFFFFull) << 32);
}
uint32_t ps2xRdFbPageRanges(uint32_t *first, uint32_t *last) // FEAT-RD28b: up to 5 framebuffer page ranges (display FBPs + main pass FBP)
{
    uint32_t n = 0u;
    auto add = [&](uint32_t fbp, uint32_t fbw)
    {
        if (fbw == 0u)
            fbw = 10u;
        first[n] = fbp;
        last[n] = fbp + fbw * 16u - 1u; // fbw*64 px * 512 rows * 4 B / 8192
        if (last[n] > 511u)
            last[n] = 511u;
        ++n;
    };
    for (int i = 0; i < 4; ++i)
    {
        const uint32_t f = s_rdDispFbps[i].load(std::memory_order_relaxed);
        if (f != 0xFFFFFFFFu)
            add(f, s_rdDispFbw[i].load(std::memory_order_relaxed));
    }
    const uint64_t m = s_rdMainKey.load(std::memory_order_relaxed);
    if (m != ~0ull)
    {
        const uint32_t mf = static_cast<uint32_t>((m >> 32) & 0x1FFull);
        bool have = false;
        for (uint32_t i = 0; i < n; ++i)
            have = have || first[i] == mf;
        if (!have)
            add(mf, 10u);
    }
    return n;
}

struct RdVert // FEAT-RD8
{
    float pos[4];
    uint8_t rgba[4];
    float uv[2];
    float fog; // FIX-E1b
};
static_assert(sizeof(RdVert) == 32, "RdVert size"); // FIX-E1b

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

extern void ps2xRdPublish2D(const RdVert *v, size_t n, const Rd2DBatch *b, size_t nb, uint32_t rtSkipped, uint32_t pointLineSkipped, uint32_t gMin, uint32_t gMax, const uint32_t *mainRangePairs, size_t numMainRanges); // FEAT-RD8 // FEAT-RD13 // FEAT-RD33

static inline bool rdDofSkipOn() // T144: default ON, PS2X_RD_DOFSKIP=0 disables
{
    static const bool s_on = []() {
        const char *e = std::getenv("PS2X_RD_DOFSKIP");
        return !(e && e[0] == '0');
    }();
    return s_on;
}

static inline bool rdDofNativeOn() // FIX-T181
{
    static const bool s_on = []() {
        const char *e = std::getenv("PS2X_RD_DOF");
        return !(e && e[0] == '0');
    }();
    return s_on;
}

static inline uint32_t rdClassifyDofBatch(uint64_t prim, uint64_t tex0, uint64_t frame, uint64_t alpha, uint64_t test, uint32_t flipDispFbp, uint32_t privDisp1, uint32_t privDisp2) // FIX-T192
{
    if (((prim >> 4) & 1ull) == 0ull)
    {
        const bool isMask = (((prim >> 6) & 1ull) != 0ull) &&
                            ((alpha & 0xFFull) == 0x64ull) &&
                            (((alpha >> 32) & 0xFFull) == 0ull) &&
                            ((test & 0x300Full) == 0x1001ull); // FIX-T146
        return isMask ? 4u : 0u;
    }
    const uint32_t psm = static_cast<uint32_t>((tex0 >> 20) & 0x3Full);
    if (psm != 0u)
        return 0u;
    const uint32_t tbp0 = static_cast<uint32_t>(tex0 & 0x3FFFull);
    const uint32_t tw = static_cast<uint32_t>((tex0 >> 26) & 0xFull);
    const uint32_t th = static_cast<uint32_t>((tex0 >> 30) & 0xFull);
    if (tbp0 == 0x2A00u && tw == 10u && th == 10u)
        return 2u;
    const uint32_t fbp = static_cast<uint32_t>(frame & 0x1FFull);
    if (fbp == 0x150u && (tbp0 & 31u) == 0u)
    {
        const uint32_t srcFbp = tbp0 >> 5;
        if (srcFbp != 0x150u &&
            ((flipDispFbp != 0xFFFFFFFFu && srcFbp == flipDispFbp) ||
             (privDisp1 != 0xFFFFFFFFu && srcFbp == privDisp1) ||
             (privDisp2 != 0xFFFFFFFFu && srcFbp == privDisp2) ||
             ps2xRdIsDisplayFbp(srcFbp)))
        {
            return 1u;
        }
    }
    return 0u;
}

static inline bool rdIsDofSkipBatch(uint64_t prim, uint64_t tex0, uint64_t frame, uint64_t alpha, uint64_t test, uint32_t flipDispFbp, uint32_t privDisp1, uint32_t privDisp2) // T144 // FIX-T146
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
        if (srcFbp != 0x150u &&
            ((flipDispFbp != 0xFFFFFFFFu && srcFbp == flipDispFbp) ||
             (privDisp1 != 0xFFFFFFFFu && srcFbp == privDisp1) ||
             (privDisp2 != 0xFFFFFFFFu && srcFbp == privDisp2) ||
             ps2xRdIsDisplayFbp(srcFbp)))
        {
            return true;
        }
    }
    return false;
}

static inline bool t1TransLogOn() // PROBE-T1
{
    static const bool s_on = []() {
        const char *e = std::getenv("PS2X_RD_TRANSLOG");
        return e && e[0] == '1';
    }();
    return s_on;
}

static bool t1IsFadeBatch(const Rd2DBatch &b, const std::vector<RdVert> &verts, uint32_t &outMaxA, int &x0i, int &y0i, int &x1i, int &y1i) // PROBE-T1
{
    outMaxA = 0u;
    x0i = y0i = x1i = y1i = 0;
    if (b.count == 0u || b.first >= verts.size())
        return false;
    const size_t endV = std::min<size_t>(verts.size(), static_cast<size_t>(b.first) + b.count);
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (size_t vi = b.first; vi < endV; ++vi)
    {
        const float px = verts[vi].pos[0];
        const float py = verts[vi].pos[1];
        if (px < x0) x0 = px;
        if (py < y0) y0 = py;
        if (px > x1) x1 = px;
        if (py > y1) y1 = py;
        if (verts[vi].rgba[3] > outMaxA) outMaxA = verts[vi].rgba[3];
    }
    x0i = static_cast<int>(x0);
    y0i = static_cast<int>(y0);
    x1i = static_cast<int>(x1);
    y1i = static_cast<int>(y1);
    const bool untexSpriteAbe = ((b.prim & 7ull) == 6ull) && (((b.prim >> 4) & 1ull) == 0ull) && (((b.prim >> 6) & 1ull) != 0ull);
    return untexSpriteAbe && (x1 - x0) >= 512.0f * 0.95f && (y1 - y0) >= 448.0f * 0.95f;
}

static void t1LogDropCounts(const char *reason, uint32_t n2d, uint32_t fades) // PROBE-T1
{
    if (!t1TransLogOn() || n2d == 0u)
        return;
    static auto s_lastDropSec = std::chrono::steady_clock::now();
    const auto now = std::chrono::steady_clock::now();
    const bool sec = std::chrono::duration_cast<std::chrono::milliseconds>(now - s_lastDropSec).count() >= 1000;
    if (fades > 0u || sec)
    {
        if (sec) s_lastDropSec = now;
        ps2xSafeLog("[t1-drop] reason=%s n2d=%u fades=%u\n", reason, n2d, fades);
    }
}

static void t1LogDropVec(const char *reason, const std::vector<Rd2DBatch> &batches, const std::vector<RdVert> &verts) // PROBE-T1
{
    if (!t1TransLogOn() || batches.empty())
        return;
    uint32_t fades = 0u;
    for (const Rd2DBatch &b : batches)
    {
        uint32_t maxA = 0u; int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        if (t1IsFadeBatch(b, verts, maxA, x0, y0, x1, y1))
            ++fades;
    }
    t1LogDropCounts(reason, static_cast<uint32_t>(batches.size()), fades);
}

static void t1LogPub(uint64_t seq2d, const std::vector<Rd2DBatch> &batches, const std::vector<RdVert> &verts, const char *cutReason) // PROBE-T1
{
    if (!t1TransLogOn())
        return;
    uint32_t fadeCount = 0u, fadeAlphaMax = 0u;
    for (const Rd2DBatch &b : batches)
    {
        uint32_t maxA = 0u; int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        if (t1IsFadeBatch(b, verts, maxA, x0, y0, x1, y1))
        {
            ++fadeCount;
            if (maxA > fadeAlphaMax) fadeAlphaMax = maxA;
        }
    }
    static auto s_lastPubSec = std::chrono::steady_clock::now();
    const auto now = std::chrono::steady_clock::now();
    const bool sec = std::chrono::duration_cast<std::chrono::milliseconds>(now - s_lastPubSec).count() >= 1000;
    if (fadeCount == 0u && fadeAlphaMax == 0u && !sec)
        return;
    if (sec) s_lastPubSec = now;
    uint64_t lPrim = 0ull, lAlpha = 0ull, lTest = 0ull;
    int lTex = 0, lx0 = 0, ly0 = 0, lx1 = 0, ly1 = 0;
    uint32_t lRgba0 = 0u;
    if (!batches.empty())
    {
        const Rd2DBatch &lb = batches.back();
        lPrim = lb.prim; lAlpha = lb.alpha; lTest = lb.test;
        lTex = ((lb.prim >> 4) & 1ull) ? 1 : 0;
        uint32_t dummyA = 0u;
        t1IsFadeBatch(lb, verts, dummyA, lx0, ly0, lx1, ly1);
        if (lb.count > 0u && lb.first < verts.size())
        {
            const uint8_t *c = verts[lb.first].rgba;
            lRgba0 = (static_cast<uint32_t>(c[0]) << 24) | (static_cast<uint32_t>(c[1]) << 16) | (static_cast<uint32_t>(c[2]) << 8) | static_cast<uint32_t>(c[3]);
        }
    }
    ps2xSafeLog("[t1-pub] seq2d=%llu n2d=%u lastBatch{prim=%llx alpha=%llx test=%llx tex=%d bbox=%d,%d-%d,%d rgba0=%08x} fullscreenFadeCount=%u fadeAlphaMax=%u cutReason=%s\n",
                static_cast<unsigned long long>(seq2d), static_cast<unsigned>(batches.size()),
                static_cast<unsigned long long>(lPrim), static_cast<unsigned long long>(lAlpha), static_cast<unsigned long long>(lTest),
                lTex, lx0, ly0, lx1, ly1, lRgba0, fadeCount, fadeAlphaMax, cutReason);
}

struct RdKickRec // FEAT-RD33
{
    uint32_t serial;
    uint32_t fbp;
    uint64_t xyoff;
    uint32_t scW; // FEAT-RD33b
    uint32_t scH; // FEAT-RD33b
};
static bool rdScissorQualifies(uint32_t w, uint32_t h) // FEAT-RD33b: >=90% of 512x448 (fallback thresholds 500x400)
{
    return w >= 500u && h >= 400u;
}

static const bool s_rdGsDrawLogOn = []() { // PROBE-RD60
    const char *e = std::getenv("PS2X_RD_GSDRAWLOG");
    return e && e[0] == '1';
}();
struct RdGsDrawAgg // PROBE-RD60
{
    uint32_t n = 0u;
    uint32_t v = 0u;
    float minX = 1e9f;
    float minY = 1e9f;
    float maxX = -1e9f;
    float maxY = -1e9f;
    bool hasBbox = false;
};
static std::mutex s_rdGsDrawLogMutex; // PROBE-RD60
static std::unordered_map<uint64_t, RdGsDrawAgg> s_rdGsDrawAgg; // PROBE-RD60
static std::atomic<bool> s_rdGsDrawLogDone{false}; // PROBE-RD60
static const auto s_rdGsDrawLogStart = std::chrono::steady_clock::now(); // PROBE-RD60

static void rdGsDrawLogRecord(const GSContext &ctx, const GSPrimReg &prim, const GSVertex *vtxQueue,
                              uint8_t vertexCount, uint32_t curSerial, bool isGeomKick) // PROBE-RD60
{
    if (s_rdGsDrawLogDone.load(std::memory_order_relaxed))
        return;
    const uint8_t srcCode = ((curSerial & 0x40000000u) != 0u) ? 0u : ((curSerial == 0u) ? 1u : 2u);
    bool captured = false;
    if (isGeomKick)
    {
        const uint32_t maskedS = curSerial & 0x3FFFFFFFu;
        const uint32_t scW = (ctx.scissor.x1 >= ctx.scissor.x0) ? (static_cast<uint32_t>(ctx.scissor.x1) + 1u - ctx.scissor.x0) : 0u;
        const uint32_t scH = (ctx.scissor.y1 >= ctx.scissor.y0) ? (static_cast<uint32_t>(ctx.scissor.y1) + 1u - ctx.scissor.y0) : 0u;
        captured = (maskedS != 0u && rdViewOnFast() && rdScissorQualifies(scW, scH));
    }
    else if (ps2xRdActive())
    {
        captured = (prim.type == GS_PRIM_SPRITE && vertexCount >= 2u) ||
                   ((prim.type == GS_PRIM_TRIANGLE || prim.type == GS_PRIM_TRISTRIP || prim.type == GS_PRIM_TRIFAN) && vertexCount >= 3u);
    }
    const uint64_t key =
        (static_cast<uint64_t>(ctx.frame.fbp & 0x1FFu)) |
        (static_cast<uint64_t>(ctx.tex0.tbp0 & 0x3FFFu) << 9) |
        (static_cast<uint64_t>(ctx.tex0.psm & 0x3Fu) << 23) |
        (static_cast<uint64_t>(prim.type & 0x7u) << 29) |
        (static_cast<uint64_t>(prim.tme ? 1u : 0u) << 32) |
        (static_cast<uint64_t>(prim.abe ? 1u : 0u) << 33) |
        (static_cast<uint64_t>(srcCode & 0x3u) << 34) |
        (static_cast<uint64_t>(captured ? 1u : 0u) << 36);
    const float ofx = static_cast<float>(ctx.xyoffset.ofx) * (1.0f / 16.0f);
    const float ofy = static_cast<float>(ctx.xyoffset.ofy) * (1.0f / 16.0f);
    std::lock_guard<std::mutex> lk(s_rdGsDrawLogMutex);
    RdGsDrawAgg &agg = s_rdGsDrawAgg[key];
    ++agg.n;
    agg.v += vertexCount;
    for (uint8_t i = 0u; i < vertexCount; ++i)
    {
        const float sx = vtxQueue[i].x - ofx;
        const float sy = vtxQueue[i].y - ofy;
        agg.minX = std::min(agg.minX, sx);
        agg.minY = std::min(agg.minY, sy);
        agg.maxX = std::max(agg.maxX, sx);
        agg.maxY = std::max(agg.maxY, sy);
        agg.hasBbox = true;
    }
}

static void rdGsDrawLogOnFrame() // PROBE-RD60
{
    if (s_rdGsDrawLogDone.load(std::memory_order_relaxed))
        return;
    std::unordered_map<uint64_t, RdGsDrawAgg> frameMap;
    {
        std::lock_guard<std::mutex> lk(s_rdGsDrawLogMutex);
        frameMap.swap(s_rdGsDrawAgg);
    }
    static int s_printed = 0;
    static std::chrono::steady_clock::time_point s_lastPrint;
    const auto now = std::chrono::steady_clock::now();
    const double elapsedS = std::chrono::duration<double>(now - s_rdGsDrawLogStart).count();
    if (s_printed == 0)
    {
        static std::chrono::steady_clock::time_point s_lastCheck;
        static bool s_hasChecked = false;
        if (s_hasChecked && std::chrono::duration<double>(now - s_lastCheck).count() < 1.0)
            return;
        s_hasChecked = true;
        s_lastCheck = now;
        FILE *f = std::fopen("logs\\gslog_go.flag", "rb");
        if (!f)
            return;
        std::fclose(f);
    }
    else if (s_printed == 1)
    {
        if (std::chrono::duration<double>(now - s_lastPrint).count() < 1.0)
            return;
    }
    else
    {
        return;
    }
    ++s_printed;
    s_lastPrint = now;
    if (s_printed >= 2)
        s_rdGsDrawLogDone.store(true, std::memory_order_relaxed);
    std::vector<std::pair<uint64_t, RdGsDrawAgg>> rows(frameMap.begin(), frameMap.end());
    std::sort(rows.begin(), rows.end(), [](const auto &a, const auto &b) {
        return a.second.n > b.second.n;
    });
    const size_t limit = std::min<size_t>(rows.size(), 40u);
    ps2xSafeLog("[rdgs] frame=%d t=%.1fs keys=%zu\n", s_printed, elapsedS, rows.size());
    static const char *const kSrcNames[3] = {"vu1kick", "direct", "other"};
    for (size_t i = 0u; i < limit; ++i)
    {
        const uint64_t k = rows[i].first;
        const RdGsDrawAgg &a = rows[i].second;
        const unsigned fbp = static_cast<unsigned>(k & 0x1FFull);
        const unsigned tbp = static_cast<unsigned>((k >> 9) & 0x3FFFull);
        const int psm = static_cast<int>((k >> 23) & 0x3Full);
        const int prim = static_cast<int>((k >> 29) & 0x7ull);
        const int tme = static_cast<int>((k >> 32) & 0x1ull);
        const int abe = static_cast<int>((k >> 33) & 0x1ull);
        const unsigned srcIdx = static_cast<unsigned>((k >> 34) & 0x3ull);
        const int cap = static_cast<int>((k >> 36) & 0x1ull);
        const int x0 = a.hasBbox ? static_cast<int>(std::floor(a.minX)) : 0;
        const int y0 = a.hasBbox ? static_cast<int>(std::floor(a.minY)) : 0;
        const int x1 = a.hasBbox ? static_cast<int>(std::ceil(a.maxX)) : 0;
        const int y1 = a.hasBbox ? static_cast<int>(std::ceil(a.maxY)) : 0;
        ps2xSafeLog("[rdgs] fbp=%x tbp=%x psm=%d prim=%d tme=%d abe=%d src=%s cap=%d n=%u v=%u bbox=%d,%d-%d,%d\n",
                    fbp, tbp, psm, prim, tme, abe, kSrcNames[srcIdx < 3u ? srcIdx : 2u], cap,
                    a.n, a.v, x0, y0, x1, y1);
    }
}

// PROBE-RTT0: off-screen RT + consumer + L2H/L2L census (PS2X_RD_RTTLOG=1 + logs\gslog_go.flag, <=4 blocks, <=40 lines each)
static const bool s_rtt0LogOn = []() { // PROBE-RTT0
    const char *e = std::getenv("PS2X_RD_RTTLOG");
    return e && e[0] == '1';
}();
static std::mutex s_rtt0Mutex; // PROBE-RTT0
static std::atomic<bool> s_rtt0Done{false}; // PROBE-RTT0
struct Rtt0ActiveRt { uint32_t fbp, fpFirst, fpLast; }; // PROBE-RTT0
struct Rtt0RtAgg // PROBE-RTT0
{
    uint64_t draws = 0u, prims = 0u;
    int minX = 0x7fffffff, minY = 0x7fffffff, maxX = -0x7fffffff, maxY = -0x7fffffff;
    uint32_t zt = 0u;
};
struct Rtt0L2hEntry // PROBE-RTT0
{
    uint32_t sbp, sbw, rrw, rrh, ssax, ssay;
    uint8_t spsm, overlapsRt;
    uint64_t count = 0u;
};
struct Rtt0L2lEntry // PROBE-RTT0
{
    uint32_t sbp, sbw, dbp, dbw, rrw, rrh, ssax, ssay, dsax, dsay;
    uint8_t spsm, dpsm, overlapsRt;
    uint64_t count = 0u;
};
static std::vector<Rtt0ActiveRt> s_rtt0CurRts, s_rtt0PrevRts; // PROBE-RTT0
static std::unordered_map<uint64_t, Rtt0RtAgg> s_rtt0RtAgg; // PROBE-RTT0
static std::unordered_map<uint64_t, uint64_t> s_rtt0UseAgg; // PROBE-RTT0
static std::vector<Rtt0L2hEntry> s_rtt0L2h; // PROBE-RTT0
static std::vector<Rtt0L2lEntry> s_rtt0L2l; // PROBE-RTT0
static uint32_t s_rtt0WindowFrames = 0u; // PROBE-RTT0
static int s_rtt0BlocksPrinted = 0; // PROBE-RTT0
static const auto s_rtt0Start = std::chrono::steady_clock::now(); // PROBE-RTT0

static void rtt0PageRange(uint32_t baseBlocks, uint32_t bw, uint8_t psm, uint32_t w, uint32_t h, uint32_t &fpFirst, uint32_t &fpLast) // PROBE-RTT0
{
    uint32_t pageH = 32u, bppNum = 4u, bppDen = 1u;
    switch (psm)
    {
    case 2u: case 10u: case 50u: case 58u: pageH = 64u; bppNum = 2u; break;
    case 19u: case 27u: pageH = 64u; bppNum = 1u; break;
    case 20u: case 36u: case 44u: pageH = 128u; bppNum = 1u; bppDen = 2u; break;
    default: break;
    }
    const uint32_t rows = std::min<uint32_t>(((std::max<uint32_t>(h, 1u) + pageH - 1u) / pageH) * pageH, 2048u);
    const uint32_t widthPx = std::max<uint32_t>(std::max<uint32_t>(bw, 1u) * 64u, std::max<uint32_t>(w, 1u));
    const uint64_t bytes = (static_cast<uint64_t>(widthPx) * rows * bppNum + bppDen - 1u) / bppDen;
    fpFirst = std::min<uint32_t>((baseBlocks * 256u) / 8192u, 511u);
    fpLast = std::min<uint32_t>(static_cast<uint32_t>((static_cast<uint64_t>(baseBlocks) * 256u + (bytes > 0u ? bytes - 1u : 0u)) / 8192u), 511u);
    if (fpLast < fpFirst) fpLast = fpFirst;
}

static void rtt0AddActiveRtLocked(uint32_t fbp, uint32_t fpFirst, uint32_t fpLast) // PROBE-RTT0
{
    for (auto &rt : s_rtt0CurRts)
    {
        if (rt.fbp == fbp)
        {
            rt.fpFirst = std::min(rt.fpFirst, fpFirst);
            rt.fpLast = std::max(rt.fpLast, fpLast);
            return;
        }
    }
    s_rtt0CurRts.push_back({fbp, fpFirst, fpLast});
}

static bool rtt0OverlapsAnyRtLocked(uint32_t fpFirst, uint32_t fpLast) // PROBE-RTT0
{
    for (const auto &rt : s_rtt0CurRts)
        if (fpFirst <= rt.fpLast && fpLast >= rt.fpFirst) return true;
    for (const auto &rt : s_rtt0PrevRts)
        if (fpFirst <= rt.fpLast && fpLast >= rt.fpFirst) return true;
    return false;
}

static void rtt0RecordDraw(const GSContext &ctx, const GSPrimReg &prim) // PROBE-RTT0
{
    if (s_rtt0Done.load(std::memory_order_relaxed))
        return;
    std::lock_guard<std::mutex> lk(s_rtt0Mutex);
    if (!ps2xRdIsDisplayFbp(ctx.frame.fbp))
    {
        uint32_t fpFirst = 0u, fpLast = 0u;
        const uint32_t rtW = static_cast<uint32_t>(ctx.scissor.x1) + 1u;
        const uint32_t rtH = static_cast<uint32_t>(ctx.scissor.y1) + 1u;
        rtt0PageRange(ctx.frame.fbp * 32u, ctx.frame.fbw, ctx.frame.psm, rtW, rtH, fpFirst, fpLast);
        rtt0AddActiveRtLocked(ctx.frame.fbp, fpFirst, fpLast);

        const uint64_t rtKey =
            (static_cast<uint64_t>(ctx.frame.fbp & 0x1FFu)) |
            (static_cast<uint64_t>(ctx.frame.fbw & 0x3Fu) << 9) |
            (static_cast<uint64_t>(ctx.frame.psm & 0x3Fu) << 15) |
            (static_cast<uint64_t>(ctx.zbuf.zbp & 0x1FFu) << 21) |
            (static_cast<uint64_t>(ctx.zbuf.psm & 0xFu) << 30);
        Rtt0RtAgg &agg = s_rtt0RtAgg[rtKey];
        ++agg.draws;
        ++agg.prims;
        agg.minX = std::min<int>(agg.minX, ctx.scissor.x0);
        agg.minY = std::min<int>(agg.minY, ctx.scissor.y0);
        agg.maxX = std::max<int>(agg.maxX, ctx.scissor.x1);
        agg.maxY = std::max<int>(agg.maxY, ctx.scissor.y1);
        const uint32_t zte = static_cast<uint32_t>((ctx.test >> 16u) & 1u);
        const uint32_t ztst = static_cast<uint32_t>((ctx.test >> 17u) & 3u);
        agg.zt |= ((zte != 0u && ztst != 1u) ? 1u : 0u) | (ctx.zbuf.zmask == 0u ? 2u : 0u);
    }

    if (prim.tme)
    {
        uint32_t texFirst = 0u, texLast = 0u;
        const uint32_t w = 1u << std::min<uint32_t>(ctx.tex0.tw, 10u);
        const uint32_t h = 1u << std::min<uint32_t>(ctx.tex0.th, 10u);
        rtt0PageRange(ctx.tex0.tbp0, ctx.tex0.tbw, ctx.tex0.psm, w, h, texFirst, texLast);

        uint32_t matched[16]{};
        size_t nMatched = 0u;
        auto tryMatch = [&](const std::vector<Rtt0ActiveRt> &rts) {
            for (const auto &rt : rts)
            {
                if (texFirst <= rt.fpLast && texLast >= rt.fpFirst)
                {
                    bool dup = false;
                    for (size_t i = 0u; i < nMatched; ++i)
                        if (matched[i] == rt.fbp) { dup = true; break; }
                    if (!dup && nMatched < 16u)
                        matched[nMatched++] = rt.fbp;
                }
            }
        };
        tryMatch(s_rtt0CurRts);
        tryMatch(s_rtt0PrevRts);

        const uint8_t tpsm = ctx.tex0.psm;
        const uint32_t idx = (tpsm == 0x13u || tpsm == 0x14u || tpsm == 0x1Bu || tpsm == 0x24u || tpsm == 0x2Cu) ? 1u : 0u;
        for (size_t i = 0u; i < nMatched; ++i)
        {
            const uint32_t rtFbp = matched[i];
            const uint32_t off = (ctx.tex0.tbp0 >= rtFbp * 32u) ? (ctx.tex0.tbp0 - rtFbp * 32u) : 0u;
            const uint64_t useKey =
                (static_cast<uint64_t>(rtFbp & 0x1FFu)) |
                (static_cast<uint64_t>(off & 0x3FFFu) << 9) |
                (static_cast<uint64_t>(tpsm & 0x3Fu) << 23) |
                (static_cast<uint64_t>(ctx.tex0.tw & 0xFu) << 29) |
                (static_cast<uint64_t>(ctx.tex0.th & 0xFu) << 33) |
                (static_cast<uint64_t>(idx & 0x1u) << 37) |
                (static_cast<uint64_t>(ctx.frame.fbp & 0x1FFu) << 38);
            ++s_rtt0UseAgg[useKey];
        }
    }
}

extern "C" void ps2x_rtt0_record_l2h(uint32_t sbp, uint32_t sbw, uint8_t spsm, uint32_t ssax, uint32_t ssay, uint32_t rrw, uint32_t rrh) // PROBE-RTT0
{
    if (!s_rtt0LogOn || s_rtt0Done.load(std::memory_order_relaxed))
        return;
    std::lock_guard<std::mutex> lk(s_rtt0Mutex);
    uint32_t fpFirst = 0u, fpLast = 0u;
    rtt0PageRange(sbp, sbw, spsm, ssax + rrw, ssay + rrh, fpFirst, fpLast);
    const uint8_t ov = rtt0OverlapsAnyRtLocked(fpFirst, fpLast) ? 1u : 0u;
    for (auto &e : s_rtt0L2h)
    {
        if (e.sbp == sbp && e.sbw == sbw && e.spsm == spsm && e.rrw == rrw && e.rrh == rrh &&
            e.ssax == ssax && e.ssay == ssay && e.overlapsRt == ov)
        {
            ++e.count;
            return;
        }
    }
    s_rtt0L2h.push_back({sbp, sbw, rrw, rrh, ssax, ssay, spsm, ov, 1u});
}

extern "C" void ps2x_rtt0_record_l2l(uint32_t sbp, uint32_t sbw, uint8_t spsm, uint32_t dbp, uint32_t dbw, uint8_t dpsm,
                                      uint32_t ssax, uint32_t ssay, uint32_t dsax, uint32_t dsay, uint32_t rrw, uint32_t rrh) // PROBE-RTT0
{
    if (!s_rtt0LogOn || s_rtt0Done.load(std::memory_order_relaxed))
        return;
    std::lock_guard<std::mutex> lk(s_rtt0Mutex);
    uint32_t fpFirst = 0u, fpLast = 0u;
    rtt0PageRange(sbp, sbw, spsm, ssax + rrw, ssay + rrh, fpFirst, fpLast);
    const uint8_t ov = rtt0OverlapsAnyRtLocked(fpFirst, fpLast) ? 1u : 0u;
    for (auto &e : s_rtt0L2l)
    {
        if (e.sbp == sbp && e.sbw == sbw && e.spsm == spsm && e.dbp == dbp && e.dbw == dbw && e.dpsm == dpsm &&
            e.rrw == rrw && e.rrh == rrh && e.ssax == ssax && e.ssay == ssay && e.dsax == dsax && e.dsay == dsay && e.overlapsRt == ov)
        {
            ++e.count;
            return;
        }
    }
    s_rtt0L2l.push_back({sbp, sbw, dbp, dbw, rrw, rrh, ssax, ssay, dsax, dsay, spsm, dpsm, ov, 1u});
}

static void rtt0OnFrame() // PROBE-RTT0
{
    if (s_rtt0Done.load(std::memory_order_relaxed))
        return;
    std::unordered_map<uint64_t, Rtt0RtAgg> rtMap;
    std::unordered_map<uint64_t, uint64_t> useMap;
    std::vector<Rtt0L2hEntry> l2hVec;
    std::vector<Rtt0L2lEntry> l2lVec;
    uint32_t frames = 0u;
    int blockNum = 0;
    const auto now = std::chrono::steady_clock::now();
    {
        std::lock_guard<std::mutex> lk(s_rtt0Mutex);
        s_rtt0PrevRts.swap(s_rtt0CurRts);
        s_rtt0CurRts.clear();
        ++s_rtt0WindowFrames;
        static std::chrono::steady_clock::time_point s_lastReport = s_rtt0Start;
        if (std::chrono::duration<double>(now - s_lastReport).count() < 1.0)
            return;
        s_lastReport = now;
        FILE *f = std::fopen("logs\\gslog_go.flag", "rb");
        if (!f)
        {
            s_rtt0RtAgg.clear();
            s_rtt0UseAgg.clear();
            s_rtt0L2h.clear();
            s_rtt0L2l.clear();
            s_rtt0WindowFrames = 0u;
            return;
        }
        std::fclose(f);
        rtMap.swap(s_rtt0RtAgg);
        useMap.swap(s_rtt0UseAgg);
        l2hVec.swap(s_rtt0L2h);
        l2lVec.swap(s_rtt0L2l);
        frames = s_rtt0WindowFrames ? s_rtt0WindowFrames : 1u;
        s_rtt0WindowFrames = 0u;
        blockNum = ++s_rtt0BlocksPrinted;
        if (s_rtt0BlocksPrinted >= 4)
            s_rtt0Done.store(true, std::memory_order_relaxed);
    }

    const double invF = 1.0 / static_cast<double>(frames);
    const double elapsedS = std::chrono::duration<double>(now - s_rtt0Start).count();
    ps2xSafeLog("[rtt0] block=%d t=%.1fs frames=%u\n", blockNum, elapsedS, frames);

    std::vector<std::pair<uint64_t, Rtt0RtAgg>> rtRows(rtMap.begin(), rtMap.end());
    std::sort(rtRows.begin(), rtRows.end(), [](const auto &a, const auto &b) { return a.second.draws > b.second.draws; });
    for (size_t i = 0u; i < std::min<size_t>(rtRows.size(), 8u); ++i)
    {
        const uint64_t k = rtRows[i].first;
        const Rtt0RtAgg &a = rtRows[i].second;
        ps2xSafeLog("[rtt0] RT fbp=%x fbw=%u fpsm=%u zbp=%x draws=%.0f prims=%.0f bbox=%d,%d-%d,%d zt=%d\n",
                    static_cast<unsigned>(k & 0x1FFull), static_cast<unsigned>((k >> 9) & 0x3Full),
                    static_cast<unsigned>((k >> 15) & 0x3Full), static_cast<unsigned>((k >> 21) & 0x1FFull),
                    static_cast<double>(a.draws) * invF, static_cast<double>(a.prims) * invF,
                    a.minX, a.minY, a.maxX, a.maxY, static_cast<int>(a.zt));
    }

    std::vector<std::pair<uint64_t, uint64_t>> useRows(useMap.begin(), useMap.end());
    std::sort(useRows.begin(), useRows.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
    for (size_t i = 0u; i < std::min<size_t>(useRows.size(), 8u); ++i)
    {
        const uint64_t k = useRows[i].first;
        ps2xSafeLog("[rtt0] USE rt=fbp%x off=%x tpsm=%u tw=%u th=%u idx=%d draws=%.0f dstfbp=%x\n",
                    static_cast<unsigned>(k & 0x1FFull), static_cast<unsigned>((k >> 9) & 0x3FFFull),
                    static_cast<unsigned>((k >> 23) & 0x3Full), static_cast<unsigned>((k >> 29) & 0xFull),
                    static_cast<unsigned>((k >> 33) & 0xFull), static_cast<int>((k >> 37) & 0x1ull),
                    static_cast<double>(useRows[i].second) * invF, static_cast<unsigned>((k >> 38) & 0x1FFull));
    }

    std::sort(l2hVec.begin(), l2hVec.end(), [](const auto &a, const auto &b) { return a.count > b.count; });
    for (size_t i = 0u; i < std::min<size_t>(l2hVec.size(), 8u); ++i)
    {
        const auto &e = l2hVec[i];
        ps2xSafeLog("[rtt0] L2H sbp=%x sbw=%u spsm=%u %ux%u at %u,%u n=%.1f overlapsRT=%d\n",
                    e.sbp, e.sbw, static_cast<unsigned>(e.spsm), e.rrw, e.rrh, e.ssax, e.ssay,
                    static_cast<double>(e.count) * invF, static_cast<int>(e.overlapsRt));
    }

    std::sort(l2lVec.begin(), l2lVec.end(), [](const auto &a, const auto &b) { return a.count > b.count; });
    for (size_t i = 0u; i < std::min<size_t>(l2lVec.size(), 8u); ++i)
    {
        const auto &e = l2lVec[i];
        ps2xSafeLog("[rtt0] L2L sbp=%x sbw=%u spsm=%u dbp=%x dbw=%u dpsm=%u %ux%u at %u,%u->%u,%u n=%.1f overlapsRT=%d\n",
                    e.sbp, e.sbw, static_cast<unsigned>(e.spsm), e.dbp, e.dbw, static_cast<unsigned>(e.dpsm),
                    e.rrw, e.rrh, e.ssax, e.ssay, e.dsax, e.dsay,
                    static_cast<double>(e.count) * invF, static_cast<int>(e.overlapsRt));
    }
}

static std::mutex s_rd2dCapMutex; // FEAT-RD8

// PROBE-E0: Draw census probe (PS2X_RD_CENSUS=1)
static const bool s_rdCensusOn = []() {
    const char *e = std::getenv("PS2X_RD_CENSUS");
    return e && e[0] == '1';
}(); // PROBE-E0

struct CensusRtEntry { // PROBE-E0
    uint32_t fbp = 0;
    uint32_t fbw = 0;
    uint8_t psm = 0;
    uint32_t n = 0;
};
struct CensusFbReadEntry { // PROBE-E0
    uint32_t tbp0 = 0;
    uint8_t psm = 0;
    uint32_t n = 0;
};
struct CensusAbeEntry { // PROBE-E0
    uint64_t mode = 0;
    uint32_t n = 0;
};

struct Census2Entry { // PROBE-E3b
    uint64_t mode = 0;
    uint32_t n = 0;
    uint64_t vertsTotal = 0;
    uint32_t spriteCount = 0;
    uint32_t tmeCount = 0;
    uint32_t fgeCount = 0;
    uint32_t fbmskNonzeroCount = 0;
    uint32_t fbmskVals[4]{};
    uint32_t fbmskCounts[4]{};
    uint32_t ztstHist[4]{};
    uint32_t zmskCount = 0;
    uint32_t ateCount = 0;
    uint16_t ateVals[4]{};
    uint32_t ateCounts[4]{};
    uint32_t frameVals[4]{};
    uint32_t frameCounts[4]{};
    uint16_t texVals[4]{};
    uint32_t texCounts[4]{};
    double bboxWSum = 0.0;
    double bboxHSum = 0.0;
    uint32_t dispCount = 0;
};

static Census2Entry s_census2[8]{}; // PROBE-E3b
static size_t s_census2Count = 0u;  // PROBE-E3b

template <typename T, size_t N>
static inline void recordTop(T val, T (&vals)[N], uint32_t (&counts)[N]) // PROBE-E3b
{
    for (size_t i = 0; i < N; ++i)
    {
        if (counts[i] > 0 && vals[i] == val)
        {
            ++counts[i];
            return;
        }
    }
    for (size_t i = 0; i < N; ++i)
    {
        if (counts[i] == 0)
        {
            vals[i] = val;
            counts[i] = 1;
            return;
        }
    }
}

template <typename T, size_t N>
static inline T getTop(const T (&vals)[N], const uint32_t (&counts)[N], T defaultVal = T{}) // PROBE-E3b
{
    T bestVal = defaultVal;
    uint32_t bestCount = 0;
    for (size_t i = 0; i < N; ++i)
    {
        if (counts[i] > bestCount)
        {
            bestCount = counts[i];
            bestVal = vals[i];
        }
    }
    return bestVal;
}

static std::atomic<uint32_t> s_censusDisplayFbp{0xFFFFFFFFu}; // PROBE-E0
static uint32_t s_censusPrims = 0u; // PROBE-E0
static uint32_t s_censusTri = 0u; // PROBE-E0
static uint32_t s_censusSprite = 0u; // PROBE-E0
static uint32_t s_censusLine = 0u; // PROBE-E0
static uint32_t s_censusPoint = 0u; // PROBE-E0
static uint32_t s_censusTme = 0u; // PROBE-E0
static uint32_t s_censusAbeDraws = 0u; // PROBE-E0
static uint32_t s_censusFge = 0u; // PROBE-E0
static uint32_t s_censusLastFogcol = 0u; // PROBE-E0
static uint32_t s_censusFogMin = 255u; // PROBE-E1a
static uint32_t s_censusFogMax = 0u;   // PROBE-E1a
static uint64_t s_censusFogSum = 0ull; // PROBE-E1a
static uint32_t s_censusFogCount = 0u; // PROBE-E1a
static uint32_t s_censusFogHist[8]{};  // PROBE-E1a
static uint32_t s_censusAtst = 0u; // PROBE-E0
static uint32_t s_censusZteOff = 0u; // PROBE-E0
static uint32_t s_censusFbmskNonzero = 0u; // PROBE-E0
static uint32_t s_censusFba = 0u; // PROBE-E0
static uint32_t s_censusAa1 = 0u; // PROBE-E0

static CensusRtEntry s_censusRt[16]{}; // PROBE-E0
static size_t s_censusRtCount = 0u; // PROBE-E0

static CensusFbReadEntry s_censusFbRead[16]{}; // PROBE-E0
static size_t s_censusFbReadCount = 0u; // PROBE-E0

static CensusAbeEntry s_censusAbe[16]{}; // PROBE-E0
static size_t s_censusAbeCount = 0u; // PROBE-E0

static uint32_t s_censusSeenRtFbps[16]{}; // PROBE-E0
static size_t s_censusSeenRtFbpCount = 0u; // PROBE-E0

static void rdCensusRecordDraw(const GSPrimitiveBatch &batch, const GSVertex *vtxQueue = nullptr) // PROBE-E0 // PROBE-E1a
{
    const GSContext &ctx = batch.state.context;
    const GSPrimReg &prim = batch.state.prim;

    std::lock_guard<std::mutex> lock(s_rd2dCapMutex);

    ++s_censusPrims;

    switch (prim.type)
    {
    case GS_PRIM_TRIANGLE:
    case GS_PRIM_TRISTRIP:
    case GS_PRIM_TRIFAN:
        ++s_censusTri;
        break;
    case GS_PRIM_SPRITE:
        ++s_censusSprite;
        break;
    case GS_PRIM_LINE:
    case GS_PRIM_LINESTRIP:
        ++s_censusLine;
        break;
    case GS_PRIM_POINT:
        ++s_censusPoint;
        break;
    default:
        break;
    }

    if (prim.tme) ++s_censusTme;
    if (prim.abe) ++s_censusAbeDraws;
    if (prim.fge)
    {
        ++s_censusFge;
        const GSVertex *verts = vtxQueue ? vtxQueue : batch.vertices.data(); // PROBE-E1a
        for (uint8_t i = 0; i < batch.vertexCount; ++i)                      // PROBE-E1a
        {
            const uint32_t f = verts[i].fog;
            if (f < s_censusFogMin) s_censusFogMin = f;
            if (f > s_censusFogMax) s_censusFogMax = f;
            s_censusFogSum += f;
            ++s_censusFogCount;
            const uint32_t bin = std::min<uint32_t>(f / 32u, 7u);
            ++s_censusFogHist[bin];
        }
    }
    if (prim.aa1) ++s_censusAa1;

    s_censusLastFogcol = static_cast<uint32_t>(batch.state.fogR) |
                         (static_cast<uint32_t>(batch.state.fogG) << 8) |
                         (static_cast<uint32_t>(batch.state.fogB) << 16);

    // atst: count where alpha test does not always pass (ATE=1 and ATST!=1/ALWAYS)
    if ((ctx.test & 1ull) != 0ull && ((ctx.test >> 1) & 7ull) != 1ull)
        ++s_censusAtst;

    // zte_off: ZTE is bit 16; off when 0
    if ((ctx.test & (1ull << 16)) == 0ull)
        ++s_censusZteOff;

    if (ctx.frame.fbmsk != 0u)
        ++s_censusFbmskNonzero;

    if ((ctx.fba & 1ull) != 0ull)
        ++s_censusFba;

    const uint32_t dispFbp = s_censusDisplayFbp.load(std::memory_order_relaxed);
    const bool isDisplay = (dispFbp != 0xFFFFFFFFu && ctx.frame.fbp == dispFbp) || ps2xRdIsDisplayFbp(ctx.frame.fbp);

    // rt: frame regs whose FBP != current display fbp
    if (!isDisplay)
    {
        const uint32_t fbp = ctx.frame.fbp & 0x1FFu;
        const uint32_t fbw = ctx.frame.fbw;
        const uint8_t psm = ctx.frame.psm;

        bool foundRtFbp = false;
        for (size_t i = 0; i < s_censusSeenRtFbpCount; ++i)
        {
            if (s_censusSeenRtFbps[i] == fbp)
            {
                foundRtFbp = true;
                break;
            }
        }
        if (!foundRtFbp && s_censusSeenRtFbpCount < 16)
        {
            s_censusSeenRtFbps[s_censusSeenRtFbpCount++] = fbp;
        }

        bool foundRt = false;
        for (size_t i = 0; i < s_censusRtCount; ++i)
        {
            if (s_censusRt[i].fbp == fbp && s_censusRt[i].psm == psm && s_censusRt[i].fbw == fbw)
            {
                ++s_censusRt[i].n;
                foundRt = true;
                break;
            }
        }
        if (!foundRt && s_censusRtCount < 16)
        {
            s_censusRt[s_censusRtCount++] = {fbp, fbw, psm, 1u};
        }
    }

    // fbread: tex0 whose address range overlaps any frame buffer base (display fbp or an rt fbp seen this second)
    if (prim.tme)
    {
        uint32_t texFirst = 0u, texLast = 0u;
        const uint32_t w = 1u << std::min<uint32_t>(ctx.tex0.tw, 10u);
        const uint32_t h = 1u << std::min<uint32_t>(ctx.tex0.th, 10u);
        rtt0PageRange(ctx.tex0.tbp0, ctx.tex0.tbw, ctx.tex0.psm, w, h, texFirst, texLast);

        auto overlapsFb = [&](uint32_t baseFbp) -> bool {
            if (baseFbp == 0xFFFFFFFFu) return false;
            return (texFirst <= baseFbp && texLast >= baseFbp) ||
                   (ctx.tex0.tbp0 / 32u == baseFbp) ||
                   (texFirst >= baseFbp && texFirst < baseFbp + 32u);
        };

        bool overlaps = overlapsFb(dispFbp);
        if (!overlaps)
        {
            for (int d = 0; d < 4; ++d)
            {
                const uint32_t df = s_rdDispFbps[d].load(std::memory_order_relaxed);
                if (overlapsFb(df)) { overlaps = true; break; }
            }
        }
        if (!overlaps)
        {
            for (size_t r = 0; r < s_censusSeenRtFbpCount; ++r)
            {
                if (overlapsFb(s_censusSeenRtFbps[r])) { overlaps = true; break; }
            }
        }

        if (overlaps)
        {
            const uint32_t tbp0 = ctx.tex0.tbp0;
            const uint8_t psm = ctx.tex0.psm;
            bool foundFbRead = false;
            for (size_t i = 0; i < s_censusFbReadCount; ++i)
            {
                if (s_censusFbRead[i].tbp0 == tbp0 && s_censusFbRead[i].psm == psm)
                {
                    ++s_censusFbRead[i].n;
                    foundFbRead = true;
                    break;
                }
            }
            if (!foundFbRead && s_censusFbReadCount < 16)
            {
                s_censusFbRead[s_censusFbReadCount++] = {tbp0, psm, 1u};
            }
        }
    }

    // abe: distinct alpha register values (A,B,C,D,FIX) as hex
    if (prim.abe)
    {
        const uint64_t mode = ctx.alpha & 0x000000FF000000FFull;
        bool foundAbe = false;
        for (size_t i = 0; i < s_censusAbeCount; ++i)
        {
            if (s_censusAbe[i].mode == mode)
            {
                ++s_censusAbe[i].n;
                foundAbe = true;
                break;
            }
        }
        if (!foundAbe && s_censusAbeCount < 16)
        {
            s_censusAbe[s_censusAbeCount++] = {mode, 1u};
        }

        // PROBE-E3b: census detail per alpha mode
        Census2Entry *c2 = nullptr;
        for (size_t i = 0; i < s_census2Count; ++i)
        {
            if (s_census2[i].mode == mode)
            {
                c2 = &s_census2[i];
                break;
            }
        }
        if (!c2 && s_census2Count < 8)
        {
            c2 = &s_census2[s_census2Count++];
            c2->mode = mode;
        }
        if (c2)
        {
            ++c2->n;
            c2->vertsTotal += batch.vertexCount;
            if (prim.type == GS_PRIM_SPRITE) ++c2->spriteCount;
            if (prim.tme) ++c2->tmeCount;
            if (prim.fge) ++c2->fgeCount;
            if (ctx.frame.fbmsk != 0u) ++c2->fbmskNonzeroCount;
            recordTop(ctx.frame.fbmsk, c2->fbmskVals, c2->fbmskCounts);
            const uint32_t ztst = static_cast<uint32_t>((ctx.test >> 17u) & 3u);
            ++c2->ztstHist[ztst];
            if (ctx.zbuf.zmask) ++c2->zmskCount;
            if ((ctx.test & 1ull) != 0ull)
            {
                ++c2->ateCount;
                const uint8_t atst = static_cast<uint8_t>((ctx.test >> 1u) & 7ull);
                const uint8_t aref = static_cast<uint8_t>((ctx.test >> 4u) & 0xFFull);
                const uint16_t ateCombo = static_cast<uint16_t>((static_cast<uint16_t>(atst) << 8) | aref);
                recordTop(ateCombo, c2->ateVals, c2->ateCounts);
            }
            const uint8_t fpsm = ctx.frame.psm;
            const uint32_t fbp = ctx.frame.fbp & 0x1FFu;
            const uint32_t frameCombo = (static_cast<uint32_t>(fpsm) << 16) | (fbp & 0xFFFFu);
            recordTop(frameCombo, c2->frameVals, c2->frameCounts);
            if (prim.tme)
            {
                const uint8_t tpsm = ctx.tex0.psm;
                const uint8_t tw = ctx.tex0.tw;
                const uint8_t th = ctx.tex0.th;
                const uint16_t texCombo = static_cast<uint16_t>((static_cast<uint16_t>(tpsm) << 8) | (static_cast<uint16_t>(tw & 0xFu) << 4) | (th & 0xFu));
                recordTop(texCombo, c2->texVals, c2->texCounts);
            }
            float bw = 0.0f, bh = 0.0f;
            const GSVertex *verts = vtxQueue ? vtxQueue : batch.vertices.data();
            if (verts && batch.vertexCount > 0)
            {
                float minX = verts[0].x, maxX = verts[0].x;
                float minY = verts[0].y, maxY = verts[0].y;
                for (uint8_t vi = 1; vi < batch.vertexCount; ++vi)
                {
                    const float vx = verts[vi].x;
                    const float vy = verts[vi].y;
                    if (vx < minX) minX = vx;
                    if (vx > maxX) maxX = vx;
                    if (vy < minY) minY = vy;
                    if (vy > maxY) maxY = vy;
                }
                bw = (maxX >= minX) ? (maxX - minX) : 0.0f;
                bh = (maxY >= minY) ? (maxY - minY) : 0.0f;
            }
            else
            {
                bw = (ctx.scissor.x1 >= ctx.scissor.x0) ? static_cast<float>(ctx.scissor.x1 + 1u - ctx.scissor.x0) : 0.0f;
                bh = (ctx.scissor.y1 >= ctx.scissor.y0) ? static_cast<float>(ctx.scissor.y1 + 1u - ctx.scissor.y0) : 0.0f;
            }
            c2->bboxWSum += bw;
            c2->bboxHSum += bh;
            if (isDisplay) ++c2->dispCount;
        }
    }
}

static void rdCensusFlip(uint32_t displayFbp) // PROBE-E0
{
    if (displayFbp != 0xFFFFFFFFu)
        s_censusDisplayFbp.store(displayFbp, std::memory_order_relaxed);

    static auto s_lastCensusT = std::chrono::steady_clock::now();
    const auto now = std::chrono::steady_clock::now();
    if (std::chrono::duration_cast<std::chrono::milliseconds>(now - s_lastCensusT).count() < 1000)
        return;
    s_lastCensusT = now;

    std::lock_guard<std::mutex> lock(s_rd2dCapMutex);

    std::sort(s_censusRt, s_censusRt + s_censusRtCount, [](const CensusRtEntry &a, const CensusRtEntry &b) {
        return a.n > b.n;
    });
    char rtBuf[256] = "";
    int rtPos = 0;
    const size_t rtTop = std::min<size_t>(s_censusRtCount, 5u);
    for (size_t i = 0; i < rtTop; ++i)
    {
        const int rem = static_cast<int>(sizeof(rtBuf)) - rtPos;
        if (rem <= 1) break;
        const int written = std::snprintf(rtBuf + rtPos, static_cast<size_t>(rem), "%s%x:%u:%u:%u",
                                          (i > 0 ? "," : ""), s_censusRt[i].fbp, s_censusRt[i].psm, s_censusRt[i].fbw, s_censusRt[i].n);
        if (written > 0) rtPos += std::min(written, rem - 1);
    }

    std::sort(s_censusFbRead, s_censusFbRead + s_censusFbReadCount, [](const CensusFbReadEntry &a, const CensusFbReadEntry &b) {
        return a.n > b.n;
    });
    char fbreadBuf[256] = "";
    int fbPos = 0;
    const size_t fbTop = std::min<size_t>(s_censusFbReadCount, 5u);
    for (size_t i = 0; i < fbTop; ++i)
    {
        const int rem = static_cast<int>(sizeof(fbreadBuf)) - fbPos;
        if (rem <= 1) break;
        const int written = std::snprintf(fbreadBuf + fbPos, static_cast<size_t>(rem), "%s%x:%u:%u",
                                          (i > 0 ? "," : ""), s_censusFbRead[i].tbp0, s_censusFbRead[i].psm, s_censusFbRead[i].n);
        if (written > 0) fbPos += std::min(written, rem - 1);
    }

    std::sort(s_censusAbe, s_censusAbe + s_censusAbeCount, [](const CensusAbeEntry &a, const CensusAbeEntry &b) {
        return a.n > b.n;
    });
    char abeBuf[256] = "";
    int abePos = 0;
    const size_t abeTop = std::min<size_t>(s_censusAbeCount, 6u);
    for (size_t i = 0; i < abeTop; ++i)
    {
        const int rem = static_cast<int>(sizeof(abeBuf)) - abePos;
        if (rem <= 1) break;
        const int written = std::snprintf(abeBuf + abePos, static_cast<size_t>(rem), "%s%llx:%u",
                                          (i > 0 ? "," : ""), static_cast<unsigned long long>(s_censusAbe[i].mode), s_censusAbe[i].n);
        if (written > 0) abePos += std::min(written, rem - 1);
    }

    uint32_t dispVal = displayFbp;
    if (dispVal == 0xFFFFFFFFu)
    {
        dispVal = s_censusDisplayFbp.load(std::memory_order_relaxed);
        if (dispVal == 0xFFFFFFFFu && ps2xRdHasDisplayFbp())
            dispVal = s_rdDispFbps[0].load(std::memory_order_relaxed);
        if (dispVal == 0xFFFFFFFFu)
            dispVal = 0u;
    }

    const uint32_t fogMin = (s_censusFogCount > 0u) ? s_censusFogMin : 0u; // PROBE-E1a
    const uint32_t fogMax = (s_censusFogCount > 0u) ? s_censusFogMax : 0u; // PROBE-E1a
    const double fogMean = (s_censusFogCount > 0u) ? (static_cast<double>(s_censusFogSum) / static_cast<double>(s_censusFogCount)) : 0.0; // PROBE-E1a

    ps2xSafeLog("[census] prims=%u tri=%u sprite=%u line=%u point=%u tme=%u abe=%u fge=%u fogcol=0x%06X fog={%u,%u,%.1f,hist:%u/%u/%u/%u/%u/%u/%u/%u} atst=%u zte_off=%u fbmsk_nonzero=%u fba=%u aa1=%u rt={%s} fbread={%s} abe={%s} disp=0x%X\n",
                s_censusPrims, s_censusTri, s_censusSprite, s_censusLine, s_censusPoint,
                s_censusTme, s_censusAbeDraws, s_censusFge, s_censusLastFogcol,
                fogMin, fogMax, fogMean,
                s_censusFogHist[0], s_censusFogHist[1], s_censusFogHist[2], s_censusFogHist[3],
                s_censusFogHist[4], s_censusFogHist[5], s_censusFogHist[6], s_censusFogHist[7],
                s_censusAtst, s_censusZteOff, s_censusFbmskNonzero, s_censusFba, s_censusAa1,
                rtBuf, fbreadBuf, abeBuf, dispVal);

    // PROBE-E3b: print top 4 alpha modes detail
    std::sort(s_census2, s_census2 + s_census2Count, [](const Census2Entry &a, const Census2Entry &b) {
        return a.n > b.n;
    });
    const size_t topCensus2 = std::min<size_t>(s_census2Count, 4u);
    for (size_t i = 0; i < topCensus2; ++i)
    {
        const Census2Entry &e = s_census2[i];
        const double avgv = (e.n > 0u) ? (static_cast<double>(e.vertsTotal) / static_cast<double>(e.n)) : 0.0;
        const uint32_t topFbmsk = getTop(e.fbmskVals, e.fbmskCounts, 0u);
        const uint16_t topAte = getTop(e.ateVals, e.ateCounts, static_cast<uint16_t>(0));
        const uint32_t topAtst = static_cast<uint32_t>((topAte >> 8) & 0x7);
        const uint32_t topAref = static_cast<uint32_t>(topAte & 0xFF);
        const uint32_t topFrame = getTop(e.frameVals, e.frameCounts, 0u);
        const uint32_t topFpsm = topFrame >> 16;
        const uint32_t topFbp = topFrame & 0xFFFFu;
        const uint16_t topTex = getTop(e.texVals, e.texCounts, static_cast<uint16_t>(0));
        const uint32_t topTexPsm = static_cast<uint32_t>((topTex >> 8) & 0x3F);
        const uint32_t topTw = static_cast<uint32_t>((topTex >> 4) & 0xF);
        const uint32_t topTh = static_cast<uint32_t>(topTex & 0xF);
        const double avgBboxW = (e.n > 0u) ? (e.bboxWSum / static_cast<double>(e.n)) : 0.0;
        const double avgBboxH = (e.n > 0u) ? (e.bboxHSum / static_cast<double>(e.n)) : 0.0;

        ps2xSafeLog("[census2] mode=%llx n=%u avgv=%.1f sprite=%u tme=%u fge=%u fbmsk=%u(%08x) ztst=%u/%u/%u/%u zmsk=%u ate=%u(atst=%u aref=%02x) fpsm=%u fbp=%x tex=psm%u,%ux%u bbox=%.0fx%.0f disp=%u\n",
                    static_cast<unsigned long long>(e.mode), e.n, avgv,
                    e.spriteCount, e.tmeCount, e.fgeCount,
                    e.fbmskNonzeroCount, topFbmsk,
                    e.ztstHist[0], e.ztstHist[1], e.ztstHist[2], e.ztstHist[3],
                    e.zmskCount,
                    e.ateCount, topAtst, topAref,
                    topFpsm, topFbp,
                    topTexPsm, topTw, topTh,
                    avgBboxW, avgBboxH,
                    e.dispCount);
    }

    s_censusPrims = 0u;
    s_censusTri = 0u;
    s_censusSprite = 0u;
    s_censusLine = 0u;
    s_censusPoint = 0u;
    s_censusTme = 0u;
    s_censusAbeDraws = 0u;
    s_censusFge = 0u;
    s_censusFogMin = 255u; // PROBE-E1a
    s_censusFogMax = 0u;   // PROBE-E1a
    s_censusFogSum = 0ull; // PROBE-E1a
    s_censusFogCount = 0u; // PROBE-E1a
    std::memset(s_censusFogHist, 0, sizeof(s_censusFogHist)); // PROBE-E1a
    s_censusAtst = 0u;
    s_censusZteOff = 0u;
    s_censusFbmskNonzero = 0u;
    s_censusFba = 0u;
    s_censusAa1 = 0u;
    s_censusRtCount = 0u;
    s_censusFbReadCount = 0u;
    s_censusAbeCount = 0u;
    s_censusSeenRtFbpCount = 0u;
    s_census2Count = 0u; // PROBE-E3b
    std::memset(s_census2, 0, sizeof(s_census2)); // PROBE-E3b
}
static std::vector<RdVert> s_rd2dVerts; // FEAT-RD8
static std::vector<Rd2DBatch> s_rd2dBatches; // FEAT-RD8
static std::vector<uint8_t> s_rd2dFba; // PROBE-RD78D
static const int s_rdCutLogMode = []() -> int { // PROBE-PA1c
    const char *v = std::getenv("PS2X_RD_CUTLOG");
    if (!v) return 0;
    if (v[0] == '2') return 2;
    if (v[0] == '1') return 1;
    return 0;
}();
struct RdCutSeqRec // PROBE-PA1c
{
    bool wantClear = false;
    bool clr = false;
    bool fade = false;
    bool wantCopy = false;
    bool copy = false;
    bool full = false;
    bool dispFbp = false;
    bool noColour = false;
};
static std::vector<RdCutSeqRec> s_rdCutSeqRecs; // PROBE-PA1c
static uint32_t s_rd2dRtSkipped = 0u; // FEAT-RD8
static uint32_t s_rd2dPointLineSkipped = 0u; // FEAT-RD8
static uint32_t s_rd2dGMin = 0u; // FEAT-RD13
static uint32_t s_rd2dGMax = 0u; // FEAT-RD13
static std::vector<RdKickRec> s_rdKickRecs; // FEAT-RD33
static uint32_t s_rdLastKickRecSerial = 0u; // FEAT-RD33
static std::vector<std::pair<uint32_t, uint32_t>> s_rdBoundaries; // FEAT-RD54: (batchIdx, serial)
static uint32_t s_rdLastBoundarySerial = 0u; // FEAT-RD54
static bool s_rdHasLastBoundary = false; // FEAT-RD54
static double s_rdBoundaryEma = 1500.0; // FEAT-RD54
static uint32_t s_rdBoundariesTotal = 0u; // FEAT-RD54
static uint32_t s_rdCutHoldStreak = 0u; // FEAT-RD54
static uint32_t s_rdCutPub = 0u; // FEAT-RD54
static uint32_t s_rdCutHold = 0u; // FEAT-RD54
static uint32_t s_rdCutFlush = 0u; // FEAT-RD54
static const bool s_rdSplitOn = []() { const char *e = std::getenv("PS2X_RD_SPLIT"); return !(e && e[0] == '0' && e[1] == '\0'); }(); // FIX-T91
static const bool s_rdSplit2dMergeOn = []() { const char *e = std::getenv("PS2X_RD_SPLIT2D_MERGE"); return !(e && e[0] == '0' && e[1] == '\0'); }(); // FIX-BLK2
static uint32_t s_rdCutFlipsB0 = 0u; // PROBE-T91
static uint32_t s_rdCutFlipsB1 = 0u; // PROBE-T91
static uint32_t s_rdCutFlipsB2p = 0u; // PROBE-T91
static uint32_t s_rdCutSplitPubs = 0u; // PROBE-T91
static uint32_t s_rdCutBlkMerged = 0u; // FIX-BLK2
static uint32_t s_rdCutRej = 0u; // PROBE-CUT1
static uint32_t s_rdRejSinceLastPub = 0u; // PROBE-CUT1
static uint32_t s_rdHoldRej = 0u; // PROBE-CUT1
static uint32_t s_rdHoldNoClear = 0u; // PROBE-CUT1
static uint32_t s_rdRejGapMin = UINT32_MAX; // PROBE-CUT1
static uint32_t s_rdRejGapMax = 0u; // PROBE-CUT1
static uint64_t s_rdRejGapSum = 0ull; // PROBE-CUT1
static uint32_t s_rdRejGapCnt = 0u; // PROBE-CUT1
static uint32_t s_rdRejRing[3] = {0u, 0u, 0u}; // FIX-CUT1
static uint32_t s_rdRejRingHead = 0u; // FIX-CUT1
static uint32_t s_rdRejRingCnt = 0u; // FIX-CUT1
static const bool s_rdCutAdapt = []() { const char *e = std::getenv("PS2X_RD_CUT_ADAPT"); return e && e[0] == '1'; }(); // FIX-CUT1
static const bool s_rdCutCopy = []() { const char *e = std::getenv("PS2X_RD_CUT_COPY"); return e && e[0] == '1'; }(); // FIX-CUT2
static const bool s_rdPauseFixOn = []() { const char *e = std::getenv("PS2X_RD_PAUSEFIX"); return !e || !*e || e[0] != '0'; }(); // FIX-PA1
static uint32_t s_rdCopyB = 0u; // FIX-CUT2 // FIX-CUT3: copies seen
static uint32_t s_rdCopyRej = 0u; // FIX-CUT2D
static uint32_t s_rdLastCopyBIdx = 0xFFFFFFFFu; // FIX-CUT2E
static uint32_t s_rdFlipsSinceCopy = 0u; // FIX-CUT2
static bool s_rdCopyArmed = false; // FIX-CUT3
static uint32_t s_rdArmedAcc = 0u; // FIX-CUT3
static uint32_t s_rdClearIgnored = 0u; // FIX-CUT3
static uint32_t s_rdNoCutStreak = 0u; // FIX-PA1b
static uint32_t s_rdHighGapStreak = 0u; // FIX-PA1d
static uint32_t s_rdAccGapRing[8] = {}; // FIX-PA1b
static uint32_t s_rdAccGapHead = 0u; // FIX-PA1b
static uint32_t s_rdAccGapCnt = 0u; // FIX-PA1b
static const char *s_rdCutWhyReason = "no-clear"; // FIX-PA1b
static uint32_t s_rdCutWhyGap = 0u; // FIX-PA1b
static uint32_t s_rdCutWhyMinGap = 0u; // FIX-PA1b
static void rdRecordAcceptedGapLocked(uint32_t gap) // FIX-PA1b
{
    if (s_rdPauseFixOn && static_cast<double>(gap) > 2.0 * s_rdBoundaryEma) // FIX-PA1d
    {
        ++s_rdHighGapStreak;
        if (s_rdHighGapStreak >= 3u)
        {
            s_rdBoundaryEma = 0.5 * s_rdBoundaryEma + 0.5 * static_cast<double>(gap);
            s_rdAccGapRing[s_rdAccGapHead] = gap;
            s_rdAccGapHead = (s_rdAccGapHead + 1u) & 7u;
            if (s_rdAccGapCnt < 8u) ++s_rdAccGapCnt;
            s_rdHighGapStreak = 0u;
            return;
        }
    }
    else
    {
        s_rdHighGapStreak = 0u;
    }
    const double clamped = std::clamp(static_cast<double>(gap), 0.5 * s_rdBoundaryEma, 2.0 * s_rdBoundaryEma);
    s_rdBoundaryEma = 0.8 * s_rdBoundaryEma + 0.2 * clamped;
    s_rdAccGapRing[s_rdAccGapHead] = static_cast<uint32_t>(clamped);
    s_rdAccGapHead = (s_rdAccGapHead + 1u) & 7u;
    if (s_rdAccGapCnt < 8u) ++s_rdAccGapCnt;
}
static void rdResetEmaToMeanLocked() // FIX-PA1b
{
    if (s_rdAccGapCnt == 0u) { s_rdBoundaryEma = 1500.0; return; }
    uint64_t sum = 0ull;
    for (uint32_t i = 0u; i < s_rdAccGapCnt; ++i) sum += s_rdAccGapRing[i];
    s_rdBoundaryEma = std::max(300.0, static_cast<double>(sum) / static_cast<double>(s_rdAccGapCnt));
}
static uint32_t s_rdCg0 = 0u, s_rdCg1 = 0u, s_rdCg2 = 0u, s_rdCg3 = 0u, s_rdCg4 = 0u, s_rdCg5 = 0u; // PROBE-CUT2B
static uint32_t s_rdCgLastFbp = 0u, s_rdCgLastPsm = 0u; // PROBE-CUT2B
static uint32_t s_rdCgLastScX0 = 0u, s_rdCgLastScX1 = 0u, s_rdCgLastScY0 = 0u, s_rdCgLastScY1 = 0u; // PROBE-CUT2B
static uint32_t s_rdCgLastScW = 0u, s_rdCgLastScH = 0u; // PROBE-CUT2B
static float s_rdCgLastBbW = 0.0f, s_rdCgLastBbH = 0.0f; // PROBE-CUT2B
static const bool s_rdFxOn = []() { const char *e = std::getenv("PS2X_RD_FXCLASSIC"); return e && e[0] == '1'; }(); // FIX-PA5
static const bool s_rdFxPause = []() { const char *e = std::getenv("PS2X_RD_FXPAUSE"); return !e || !*e || e[0] != '0'; }(); // FIX-FX2
static std::atomic<bool> s_rdFxPending{false}; // FIX-FX1
static uint32_t s_rdFxMarkers = 0u; // FIX-FX1
static uint32_t s_rdFxClassic = 0u; // FIX-FX1
static uint32_t s_rdFxTintFrames = 0u; // FIX-FX2
static uint32_t s_rdFxBlurFrames = 0u; // FIX-FX2
static bool s_rdFxSawTint = false; // FIX-FX2
static bool s_rdFxSawBlur = false; // FIX-FX2
static uint32_t s_rdFxDispCopyFbp = 0xFFFFFFFFu; // FIX-FX2
static uint32_t s_rdFxHold = 0u; // FIX-FX3
static uint32_t s_rdFxHeld = 0u; // FIX-FX3
static const uint32_t s_rdFxHoldMax = []() -> uint32_t { // FIX-FX3
    const char *e = std::getenv("PS2X_RD_FXHOLD");
    if (!e || !*e) return 12u;
    const unsigned long v = std::strtoul(e, nullptr, 10);
    return v > 120ul ? 120u : static_cast<uint32_t>(v);
}();
static uint32_t s_rdFxWrittenFbps[8] = {}; // FIX-FX1
static uint32_t s_rdFxWrittenFbpCnt = 0u; // FIX-FX1
static void rdResetBoundariesLocked() // FEAT-RD54
{
    s_rdBoundaries.clear();
    s_rdLastBoundarySerial = 0u;
    s_rdHasLastBoundary = false;
    s_rdLastCopyBIdx = 0xFFFFFFFFu; // FIX-CUT2E
    s_rdCopyArmed = false; // FIX-CUT3
    s_rdBoundaryEma = 1500.0;
    s_rdCutHoldStreak = 0u;
    s_rdRejSinceLastPub = 0u; // PROBE-CUT1
    s_rdRejRingHead = 0u; // FIX-CUT1
    s_rdRejRingCnt = 0u; // FIX-CUT1
    s_rdFlipsSinceCopy = 0u; // FIX-CUT2
    s_rdNoCutStreak = 0u; // FIX-PA1b
    s_rdHighGapStreak = 0u; // FIX-PA1d
    s_rdCutWhyReason = "no-clear"; // FIX-PA1b
    s_rdCutWhyGap = 0u; // FIX-PA1b
    s_rdCutWhyMinGap = 0u; // FIX-PA1b
}
static bool rdNoteKickBookkeeping(const GSContext &ctx, const GSPrimReg &prim, const GSTexaReg &texa, const uint8_t *localMem); // FEAT-RD42

static uint64_t rdPackTex0(const GSTex0Reg &t) // FEAT-RD8
{
    return (static_cast<uint64_t>(t.tbp0) & 0x3FFFull) |
           ((static_cast<uint64_t>(t.tbw) & 0x3Full) << 14) |
           ((static_cast<uint64_t>(t.psm) & 0x3Full) << 20) |
           ((static_cast<uint64_t>(t.tw) & 0xFull) << 26) |
           ((static_cast<uint64_t>(t.th) & 0xFull) << 30) |
           ((static_cast<uint64_t>(t.tcc) & 0x1ull) << 34) |
           ((static_cast<uint64_t>(t.tfx) & 0x3ull) << 35) |
           ((static_cast<uint64_t>(t.cbp) & 0x3FFFull) << 37) |
           ((static_cast<uint64_t>(t.cpsm) & 0xFull) << 51) |
           ((static_cast<uint64_t>(t.csm) & 0x1ull) << 55) |
           ((static_cast<uint64_t>(t.csa) & 0x1Full) << 56) |
           ((static_cast<uint64_t>(t.cld) & 0x7ull) << 61);
}

static uint64_t rdPackTexa(const GSTexaReg &texa) // FEAT-RD8
{
    return static_cast<uint64_t>(texa.ta0) |
           (texa.aem ? (1ull << 15) : 0ull) |
           (static_cast<uint64_t>(texa.ta1) << 32);
}

static uint64_t rdPackPrim(const GSPrimReg &p) // FEAT-RD8
{
    return (static_cast<uint64_t>(p.type) & 7ull) |
           (p.iip ? (1ull << 3) : 0ull) |
           (p.tme ? (1ull << 4) : 0ull) |
           (p.fge ? (1ull << 5) : 0ull) |
           (p.abe ? (1ull << 6) : 0ull) |
           (p.aa1 ? (1ull << 7) : 0ull) |
           (p.fst ? (1ull << 8) : 0ull) |
           (p.ctxt ? (1ull << 9) : 0ull) |
           (p.fix ? (1ull << 10) : 0ull);
}

static uint64_t rdPackFrame(const GSFrameReg &f) // FEAT-RD8
{
    return (static_cast<uint64_t>(f.fbp) & 0x1FFull) |
           ((static_cast<uint64_t>(f.fbw) & 0x3Full) << 16) |
           ((static_cast<uint64_t>(f.psm) & 0x3Full) << 24) |
           (static_cast<uint64_t>(f.fbmsk) << 32);
}

static uint64_t rdPackScissor(const GSContext &c) // FEAT-RD22
{
    return static_cast<uint64_t>(c.scissor.x0 & 0x7FF) | (static_cast<uint64_t>(c.scissor.x1 & 0x7FF) << 16) |
           (static_cast<uint64_t>(c.scissor.y0 & 0x7FF) << 32) | (static_cast<uint64_t>(c.scissor.y1 & 0x7FF) << 48);
}

static uint64_t rdPackZbuf(const GSZbufReg &z) // FEAT-RD8
{
    return (static_cast<uint64_t>(z.zbp) & 0x1FFull) |
           ((static_cast<uint64_t>(z.psm) & 0xFull) << 24) |
           (z.zmask ? (1ull << 32) : 0ull);
}
extern void ps2xRdMarkVramWrite(uint32_t firstByte, uint32_t byteCount); // FEAT-RD5b
static void rdMarkDest(uint32_t psm, uint32_t dbp, uint32_t dbw, uint32_t dsax, uint32_t dsay, uint32_t rrw, uint32_t rrh) // FEAT-RD5b
{
    uint32_t pageH = 32u, bppNum = 4u, bppDen = 1u; // CT32/CT24 and unknown (conservative)
    switch (psm)
    {
    case 2u: case 10u: case 50u: case 58u: pageH = 64u; bppNum = 2u; break; // CT16/CT16S/Z16
    case 19u: pageH = 64u; bppNum = 1u; break;                              // T8
    case 20u: pageH = 128u; bppNum = 1u; bppDen = 2u; break;                // T4
    default: break;
    }
    const uint32_t rows = std::min<uint32_t>(((dsay + rrh + pageH - 1u) / pageH) * pageH, 2048u);
    const uint32_t widthPx = std::max<uint32_t>(std::max<uint32_t>(dbw, 1u) * 64u, dsax + rrw);
    const uint64_t bytes = (static_cast<uint64_t>(widthPx) * rows * bppNum + bppDen - 1u) / bppDen;
    const uint64_t pages = (bytes + 8191u) / 8192u + 1u;
    ps2xRdMarkVramWrite(dbp * 256u, static_cast<uint32_t>(std::min<uint64_t>(pages * 8192u, 0x400000u)));
}
extern "C" void ps2_gs_front_stats(uint64_t *out) { out[0] = g_gqBuild.exchange(0); out[1] = g_gqSubmit.exchange(0); out[2] = g_gqDraws.exchange(0); }

// PROBE-GW: GsWorker CPU-time split (PS2X_GW=1). Exclusive time per category via a category switch; only the thread that called ps2_gw_mark() accounts.
bool g_gwOn = []() { const char *e = std::getenv("PS2X_GW"); return e && e[0] == '1'; }(); // PROBE-GW
std::atomic<uint64_t> g_gwFrames{0}, g_gwPresentT{0}; // PROBE-GW: presents (any thread), present latch ticks (any thread)
namespace gwimpl // PROBE-GW
{
enum { cOther, cIdle, cRegs, cKick, cImage, cPrim, cState, cVkrec, cSubmit, cSync, cPresent, cN };
static thread_local bool t_mark = false;
static int s_cur = cOther;
static uint64_t s_last = 0, s_T[cN] = {}, s_prims = 0, s_imgBytes = 0, s_runs = 0, s_brk = 0, s_redund = 0, s_f0 = 0, s_p0 = 0, s_tsc0 = 0; // PERF-GB
static std::chrono::steady_clock::time_point s_t0{};
} // namespace gwimpl
extern "C" void ps2_gw_mark() // PROBE-GW: call once on the GsWorker thread
{
    using namespace gwimpl;
    t_mark = true;
    s_last = s_tsc0 = __rdtsc();
    s_t0 = std::chrono::steady_clock::now();
    s_cur = cOther;
}
extern "C" int ps2_gw_sw(int cat) // PROBE-GW: returns previous category, -1 if not the GsWorker thread
{
    using namespace gwimpl;
    if (!t_mark)
        return -1;
    const uint64_t now = __rdtsc();
    s_T[s_cur] += now - s_last;
    s_last = now;
    const int prev = s_cur;
    s_cur = cat;
    return prev;
}
extern "C" void ps2_gw_count(int what, uint64_t n) // PROBE-GW: 0 prims, 1 image bytes, 2 runs, 3 state-serial breaks, 4 redundant state breaks
{
    using namespace gwimpl;
    if (!t_mark)
        return;
    switch (what) { case 0: s_prims += n; break; case 1: s_imgBytes += n; break; case 2: s_runs += n; break; case 3: s_brk += n; break; default: s_redund += n; break; } // PERF-GB
}
namespace gwimpl { static uint64_t s_iuT[14] = {}, s_iuB[14] = {}, s_iuX = 0, s_iuXB = 0, s_iuGT = 0, s_iuGB = 0; } // PROBE-IU
extern "C" void ps2_iu_rec(int kind, uint64_t bytes, uint64_t ticks) // PROBE-IU: kind 0 CT32 1 CT24 2 CT16 3 CT16S 4 T8 5 T8H 6 T4 7 T4HL 8 T4HH 9-12 Z 13 other
{
    using namespace gwimpl;
    if (!t_mark) return;
    if (kind < 0 || kind > 13) kind = 13;
    s_iuT[kind] += ticks; s_iuB[kind] += bytes;
}
extern "C" void ps2_iu_gpu(uint64_t bytes, uint64_t ticks) // PROBE-IU: GPU page upload (ensureUpload)
{
    using namespace gwimpl;
    if (!t_mark) return;
    s_iuGT += ticks; s_iuGB += bytes;
}
extern "C" void ps2_iu_xfer(uint64_t bytes) // PROBE-IU
{
    using namespace gwimpl;
    if (!t_mark) return;
    ++s_iuX; s_iuXB += bytes;
}
extern "C" void ps2_gw_tick() // PROBE-GW: call from the GsWorker loop (outside the idle wait); prints about every 5 s
{
    using namespace gwimpl;
    if (!t_mark)
        return;
    const auto nowT = std::chrono::steady_clock::now();
    const double ms = std::chrono::duration<double, std::milli>(nowT - s_t0).count();
    if (ms < 5000.0)
        return;
    const uint64_t now = __rdtsc();
    s_T[s_cur] += now - s_last;
    s_last = now;
    const double tpm = static_cast<double>(now - s_tsc0) / ms; // ticks per ms
    const uint64_t fr = g_gwFrames.load(std::memory_order_relaxed), pt = g_gwPresentT.load(std::memory_order_relaxed);
    const uint64_t frames = fr - s_f0;
    const double f = frames ? static_cast<double>(frames) : 1.0;
    auto pf = [&](uint64_t t) { return static_cast<double>(t) / tpm / f; };
    const uint64_t idle = s_T[cIdle];
    uint64_t tot = 0;
    for (int i = 0; i < cN; ++i)
        tot += s_T[i];
    const double presentPf = static_cast<double>(pt - s_p0) / tpm / f; // present latch wall time on whatever thread ran it
    ::ps2xSafeLog(
                 "[gw] frames=%llu ms/frame: busy=%.2f idle=%.2f | regs=%.2f kicks=%.2f(%.0f prims/frame) image=%.2f(%.1f KB/frame) primbuild=%.2f statechg=%.2f(%.0f runs/frame brk=%.0f redund=%.0f) vkrec=%.2f submit=%.2f sync=%.2f present=%.2f(latch %.2f) other=%.2f\n",
                 static_cast<unsigned long long>(frames), pf(tot - idle), pf(idle), pf(s_T[cRegs]), pf(s_T[cKick]), static_cast<double>(s_prims) / f,
                 pf(s_T[cImage]), static_cast<double>(s_imgBytes) / 1024.0 / f, pf(s_T[cPrim]), pf(s_T[cState]), static_cast<double>(s_runs) / f,
                 static_cast<double>(s_brk) / f, static_cast<double>(s_redund) / f, pf(s_T[cVkrec]), pf(s_T[cSubmit]), pf(s_T[cSync]), pf(s_T[cPresent]), presentPf, pf(s_T[cOther]));
    { // PROBE-IU
        auto ms1 = [&](int k) { return pf(s_iuT[k]); };
        auto kb = [&](int k) { return static_cast<double>(s_iuB[k]) / 1024.0 / f; };
        const double zT = pf(s_iuT[9] + s_iuT[10] + s_iuT[11] + s_iuT[12]), zB = (static_cast<double>(s_iuB[9] + s_iuB[10] + s_iuB[11] + s_iuB[12])) / 1024.0 / f;
        ::ps2xSafeLog("[iu] ms/frame: swz CT32=%.2f(%.0fKB) CT24=%.2f(%.0fKB) CT16=%.2f(%.0fKB) CT16S=%.2f(%.0fKB) T8=%.2f(%.0fKB) T4=%.2f(%.0fKB) T8H=%.2f(%.0fKB) T4HL/HH=%.2f(%.0fKB) Z=%.2f(%.0fKB) other=%.2f(%.0fKB) | xfers/frame=%.1f avg=%lluB | gpuup=%.2fms (%.0fKB/frame)\n",
                      ms1(0), kb(0), ms1(1), kb(1), ms1(2), kb(2), ms1(3), kb(3), ms1(4), kb(4), ms1(6), kb(6), ms1(5), kb(5),
                      ms1(7) + ms1(8), kb(7) + kb(8), zT, zB, ms1(13), kb(13), static_cast<double>(s_iuX) / f,
                      static_cast<unsigned long long>(s_iuX ? s_iuXB / s_iuX : 0ull), pf(s_iuGT), static_cast<double>(s_iuGB) / 1024.0 / f);
        for (int i = 0; i < 14; ++i) s_iuT[i] = s_iuB[i] = 0;
        s_iuX = s_iuXB = s_iuGT = s_iuGB = 0;
    }
    for (int i = 0; i < cN; ++i)
        s_T[i] = 0;
    s_prims =s_imgBytes = s_runs = s_brk = s_redund = 0;
    s_f0 = fr;
    s_p0 = pt;
    s_t0 = nowT;
    s_tsc0 = now;
}
namespace
{
struct GwScope // PROBE-GW
{
    int p;
    explicit GwScope(int c) : p(g_gwOn ? ps2_gw_sw(c) : -1) {}
    ~GwScope() { if (p >= 0) ps2_gw_sw(p); }
};
} // namespace

uint64_t g_ps2xGuestFlipSeq = 0ull; // PROBE-E7b
std::atomic<uint64_t> g_hostPresentSeq{0};
// PROBE-GT: present-path accounting (0=skip_nokick, 1=coalesce_latch, 2=skip_empty, 3=coalesce_main, 4=latched)
extern "C" bool ps2_gt_enabled();
static std::atomic<uint64_t> g_gtCounts[5]{};
extern "C" void ps2_gt_count(int what, uint64_t n)
{
    if (what >= 0 && what < 5 && ps2_gt_enabled())
        g_gtCounts[what].fetch_add(n, std::memory_order_relaxed);
}
extern "C" void ps2_gt_take_counts(uint64_t *out)
{
    for (int i = 0; i < 5; ++i)
        out[i] = g_gtCounts[i].exchange(0, std::memory_order_relaxed);
}
// PERF-JD: rdtsc ticks per stage of the vblank present latch: 0 total, 1 Flush+Sync, 2 backend Present, 3 Vk syncPages (in Present), 4 VRAM snapshot, 5 CPU de-swizzle, 7 count
std::atomic<uint64_t> g_presTicks[8]{};

// PERF-LN (PS2X_FT2=1): frame-time metric measured where the frame is produced + hitch dump of what the late frame waited for.
extern bool g_ps2Ft2On; extern "C" void ps2_ft2_ev(uint32_t type, uint64_t arg); // PROBE-FT2
extern "C" uint64_t ps2x_ft2_waitTicks(int idx); // ps2_memory.cpp (g_waitTicks[idx], non-resetting)
extern "C" uint64_t ps2x_ft2_gsBusy();           // gs/ps2_gif_arbiter.cpp (g_gsqBusy, non-resetting)
extern "C" uint64_t ps2x_ft2_presentHold();      // gs/ps2_vk_gs_backend.cpp (g_gqPresentHold, non-resetting)
void ps2xSafeLog(const char *fmt, ...);
static void ft2OnPresent()
{
    static const bool s_on = []() { const char *e = std::getenv("PS2X_FT2"); return e && e[0] == '1'; }();
    if (!s_on)
        return;
    using clk = std::chrono::steady_clock;
    static double s_tpm = 0.0;
    static clk::time_point s_last{};
    static clk::time_point s_winStart{};
    static bool s_have = false;
    static std::vector<double> s_dts;
    static uint32_t s_over20 = 0, s_over25 = 0, s_hitches = 0;
    static uint64_t s_prev[5]{}; // fence ticks, vif busy, gs busy, present hold, fence count
    if (s_tpm == 0.0)
    {
        const auto c0 = clk::now();
        const uint64_t t0 = __rdtsc();
        while (std::chrono::duration<double, std::milli>(clk::now() - c0).count() < 100.0) {}
        const uint64_t t1 = __rdtsc();
        s_tpm = static_cast<double>(t1 - t0) / std::chrono::duration<double, std::milli>(clk::now() - c0).count();
        if (s_tpm <= 0.0) s_tpm = 1.0;
    }
    const auto now = clk::now();
    const uint64_t cur[5] = {ps2x_ft2_waitTicks(0), ps2x_ft2_waitTicks(4), ps2x_ft2_gsBusy(), ps2x_ft2_presentHold(), ps2x_ft2_waitTicks(5)};
    double d[5];
    for (int i = 0; i < 5; ++i)
    {
        d[i] = static_cast<double>(cur[i] >= s_prev[i] ? cur[i] - s_prev[i] : cur[i]); // other reporters may reset the shared counters
        s_prev[i] = cur[i];
    }
    if (!s_have)
    {
        s_have = true;
        s_last = now;
        s_winStart = now;
        return;
    }
    const double dt = std::chrono::duration<double, std::milli>(now - s_last).count();
    s_last = now;
    s_dts.push_back(dt);
    if (dt > 20.0) ++s_over20;
    if (dt > 25.0) ++s_over25;
    if (dt > 22.0 && s_hitches < 400u)
    {
        ++s_hitches;
        ::ps2xSafeLog("[hitch] dt=%.1f ee_wait=%.1f vif_busy=%.1f gs_busy=%.1f present_hold=%.1f fence_n=%llu\n",
                      dt, d[0] / s_tpm, d[1] / s_tpm, d[2] / s_tpm, d[3] / s_tpm, static_cast<unsigned long long>(d[4]));
        std::fflush(stderr);
    }
    if (std::chrono::duration<double, std::milli>(now - s_winStart).count() >= 5000.0 && !s_dts.empty())
    {
        std::vector<double> v = s_dts;
        std::sort(v.begin(), v.end());
        auto pct = [&](double p) { return v[std::min(v.size() - 1, static_cast<size_t>(p * static_cast<double>(v.size())))]; };
        ::ps2xSafeLog("[ft2] n=%zu p50=%.2f p95=%.2f p99=%.2f max=%.2f ms | over20=%u over25=%u\n",
                      v.size(), pct(0.50), pct(0.95), pct(0.99), v.back(), s_over20, s_over25);
        std::fflush(stderr);
        s_dts.clear();
        s_over20 = s_over25 = 0;
        s_winStart = now;
    }
}
namespace
{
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

    static constexpr uint32_t kHostFrameWidth = 640u;

    GSPrimReg decodePrimRegister(uint64_t value)
    {
        GSPrimReg prim{};
        prim.type = static_cast<GSPrimType>(value & 0x7u);
        prim.iip = ((value >> 3) & 1u) != 0u;
        prim.tme = ((value >> 4) & 1u) != 0u;
        prim.fge = ((value >> 5) & 1u) != 0u;
        prim.abe = ((value >> 6) & 1u) != 0u;
        prim.aa1 = ((value >> 7) & 1u) != 0u;
        prim.fst = ((value >> 8) & 1u) != 0u;
        prim.ctxt = ((value >> 9) & 1u) != 0u;
        prim.fix = ((value >> 10) & 1u) != 0u;
        return prim;
    }

    static inline uint64_t loadLE64(const uint8_t *p)
    {
        uint64_t v;
        std::memcpy(&v, p, 8);
        return v;
    }

    static inline bool isSkipDisplayCopyEnabled()
    {
        static int s_val = -1;
        if (s_val == -1)
        {
            const char *env = std::getenv("PS2X_GS_SKIP_DISPLAY_COPY");
            s_val = (env && (env[0] == '1' || env[0] == 't' || env[0] == 'T')) ? 1 : 0;
        }
        return s_val == 1;
    }

    static std::atomic<uint64_t> s_coRecognised{0};
    static std::atomic<uint64_t> s_coSkipped{0};
    static std::atomic<uint64_t> s_coFlushed{0};
    static std::atomic<uint32_t> s_coAlphaLogged{0};
    static auto s_coLastSecLog = std::chrono::steady_clock::now();

    static bool s_hasDeferredDisplayCopy = false;
    static GSPrimitiveBatch s_deferredDisplayCopyBatch{};

    static inline void checkPeriodicCoLog()
    {
        static uint32_t s_coCalls = 0; // PERF-GD: one clock read per sprite draw -> one per 256 (the log is per second anyway)
        if ((++s_coCalls & 0xFFu) != 0u)
            return;
        auto now = std::chrono::steady_clock::now();
        if (std::chrono::duration_cast<std::chrono::seconds>(now - s_coLastSecLog).count() >= 1)
        {
            s_coLastSecLog = now;
            s_coAlphaLogged.store(0, std::memory_order_relaxed);
            probe_ae::bhLog("[probe] co disp recognised=%llu skipped=%llu flushed=%llu\n",
                            (unsigned long long)s_coRecognised.load(std::memory_order_relaxed),
                            (unsigned long long)s_coSkipped.load(std::memory_order_relaxed),
                            (unsigned long long)s_coFlushed.load(std::memory_order_relaxed));
        }
    }

    static inline void flushDeferredDisplayCopy(GSRasterBackend *backend)
    {
        if (s_hasDeferredDisplayCopy && backend)
        {
            s_hasDeferredDisplayCopy = false;
            s_coFlushed.fetch_add(1u, std::memory_order_relaxed);
            g_rdCurDrawIsGeom = false; // FEAT-RD18
            backend->Submit(s_deferredDisplayCopyBatch);
        }
        else
        {
            s_hasDeferredDisplayCopy = false;
        }
    }

    static inline bool frameOverlaps(uint32_t fbpA, uint32_t fbwA, uint32_t fbpB, uint32_t fbwB)
    {
        uint32_t startA = fbpA;
        uint32_t endA = fbpA + std::max(fbwA, 1u) * 32u;
        uint32_t startB = fbpB;
        uint32_t endB = fbpB + std::max(fbwB, 1u) * 32u;
        return (startA < endB) && (startB < endA);
    }

    struct PackedGifPacketTag
    {
        uint64_t lo = 0u;
        uint64_t hi = 0u;
        uint32_t payloadOffset = 0u;
        uint32_t nloop = 0u;
        uint32_t nreg = 0u;
        uint8_t regs[16]{};
    };

    template <typename Visitor>
    bool visitPackedGifPacket(const uint8_t *data, uint32_t sizeBytes, Visitor &&visitor)
    {
        uint32_t offset = 0u;
        while (offset + 16u <= sizeBytes)
        {
            PackedGifPacketTag tag{};
            tag.lo = loadLE64(data + offset);
            tag.hi = loadLE64(data + offset + 8u);

            const uint8_t flg = static_cast<uint8_t>((tag.lo >> 58u) & 0x3u);
            if (flg != GIF_FMT_PACKED)
                return false;

            tag.nloop = static_cast<uint32_t>(tag.lo & 0x7FFFu);
            tag.nreg = static_cast<uint32_t>((tag.lo >> 60u) & 0xFu);
            if (tag.nreg == 0u)
                tag.nreg = 16u;

            const uint64_t payloadBytes64 =
                static_cast<uint64_t>(tag.nloop) * static_cast<uint64_t>(tag.nreg) * 16ull;
            if (payloadBytes64 > 0xFFFFFFFFull)
                return false;

            offset += 16u;
            const uint32_t payloadBytes = static_cast<uint32_t>(payloadBytes64);
            if (payloadBytes > sizeBytes - offset)
                return false;

            tag.payloadOffset = offset;
            for (uint32_t i = 0u; i < tag.nreg; ++i)
                tag.regs[i] = static_cast<uint8_t>((tag.hi >> (i * 4u)) & 0xFu);

            if (!visitor(tag))
                return false;

            offset += payloadBytes;
        }

        return offset == sizeBytes;
    }

    bool validatePackedGifPacket(const uint8_t *data, uint32_t sizeBytes)
    {
        return visitPackedGifPacket(data, sizeBytes, [](const PackedGifPacketTag &)
                                    { return true; });
    }

    std::atomic<uint32_t> s_debugGifPacketCount{0};
    std::atomic<uint32_t> s_debugGsRegisterCount{0};
    std::atomic<uint32_t> s_debugGsPackedVertexCount{0};
    std::atomic<uint32_t> s_debugGsVertexKickCount{0};
    std::atomic<uint32_t> s_debugCopyRegCount{0};
    std::atomic<uint32_t> s_debugTexaWriteCount{0};
    std::atomic<uint32_t> s_debugCvFontUploadCount{0};
    std::atomic<uint32_t> s_debugLocalCopyCount{0};

    // Task LW: lean per-triangle path (PS2X_GS_LEAN=1, PS2X_GS_LEAN_VERIFY=1)
    static inline bool isGsLeanEnabled()
    {
        static const bool s_on = []() {
            const char *e = std::getenv("PS2X_GS_LEAN");
            const bool on = !(e && e[0] == '0');
            if (on)
            {
                ::ps2xSafeLog("[gslean] ON\n");
                std::fflush(stderr);
            }
            return on;
        }();
        return s_on;
    }

    static inline bool isGsLeanVerifyEnabled()
    {
        static const bool s_verify = []() {
            if (!isGsLeanEnabled())
                return false;
            const char *e = std::getenv("PS2X_GS_LEAN_VERIFY");
            return (e && e[0] == '1');
        }();
        return s_verify;
    }

    struct LeanVerifyKick
    {
        bool drawing;
        GSVertex vtx;
    };
    static std::vector<LeanVerifyKick> *s_leanVerifyRecord = nullptr;

    // PROBE-INTERP: per-draw log for the frame-interpolation feasibility study (PS2X_GS_INTERP_PROBE=1, file logs/interp_probe.txt)
    static FILE *s_ip = nullptr;
    static const bool s_interpProbeActive = []() -> bool {
        const char *e = std::getenv("PS2X_GS_INTERP_PROBE");
        if (e && e[0] == '1')
        {
            s_ip = std::fopen("logs/interp_probe.txt", "w");
            return s_ip != nullptr;
        }
        return false;
    }();

    // Task LV: GIF packet shape statistics (PS2X_GIFSTAT=1)
    static const bool s_gifStatOn = []() {
        const char *e = std::getenv("PS2X_GIFSTAT");
        return e && e[0] == '1';
    }();

    static uint64_t s_gifStatRegCounts[256]{};

    struct GifShapeKey
    {
        uint64_t regs;
        uint32_t nloop;
        uint16_t prim;
        uint8_t flg;
        uint8_t nreg;
        uint8_t pre;
        uint8_t eop;

        bool operator==(const GifShapeKey &o) const
        {
            return regs == o.regs &&
                   nloop == o.nloop &&
                   prim == o.prim &&
                   flg == o.flg &&
                   nreg == o.nreg &&
                   pre == o.pre &&
                   eop == o.eop;
        }
    };

    struct GifShapeKeyHash
    {
        size_t operator()(const GifShapeKey &k) const
        {
            uint64_t h = k.regs;
            h ^= (static_cast<uint64_t>(k.nloop) << 32) |
                 (static_cast<uint64_t>(k.prim) << 16) |
                 (static_cast<uint64_t>(k.flg) << 10) |
                 (static_cast<uint64_t>(k.nreg) << 4) |
                 (static_cast<uint64_t>(k.pre) << 1) |
                 (static_cast<uint64_t>(k.eop));
            h ^= h >> 33;
            h *= 0xff51afd7ed558ccdull;
            h ^= h >> 33;
            h *= 0xc4ceb9fe1a85ec53ull;
            h ^= h >> 33;
            return static_cast<size_t>(h);
        }
    };

    struct GifShapeVal
    {
        uint64_t count = 0;
        uint64_t qwords = 0;
        uint64_t ticks = 0;
    };

    static void recordGifStatTag(uint64_t tagLo, uint64_t tagHi,
                                 uint32_t nloop, uint8_t flg, uint32_t nreg,
                                 bool pre, uint32_t qwords, uint64_t ticks,
                                 uint64_t curTsc)
    {
        static std::unordered_map<GifShapeKey, GifShapeVal, GifShapeKeyHash> s_shapes;
        static uint64_t s_totalTags = 0;
        static uint64_t s_totalQwords = 0;
        static uint64_t s_totalTicks = 0;
        static auto s_winStart = std::chrono::steady_clock::now();
        static uint64_t s_winStartTsc = curTsc;
        static uint64_t s_lastCheckTsc = curTsc;
        static bool s_initialized = false;

        if (!s_initialized)
        {
            s_winStart = std::chrono::steady_clock::now();
            s_winStartTsc = curTsc;
            s_lastCheckTsc = curTsc;
            s_initialized = true;
        }

        const uint8_t eop = static_cast<uint8_t>((tagLo >> 15) & 1);
        const uint16_t prim = pre ? static_cast<uint16_t>((tagLo >> 47) & 0x7FF) : 0u;

        GifShapeKey key;
        key.regs = tagHi;
        key.nloop = nloop;
        key.prim = prim;
        key.flg = flg;
        key.nreg = static_cast<uint8_t>(nreg);
        key.pre = pre ? 1u : 0u;
        key.eop = eop;

        auto &val = s_shapes[key];
        val.count++;
        val.qwords += qwords;
        val.ticks += ticks;

        s_totalTags++;
        s_totalQwords += qwords;
        s_totalTicks += ticks;

        if (curTsc > s_lastCheckTsc && curTsc - s_lastCheckTsc >= 10000000ull)
        {
            s_lastCheckTsc = curTsc;
            const auto now = std::chrono::steady_clock::now();
            const double winMs = std::chrono::duration<double, std::milli>(now - s_winStart).count();
            if (winMs >= 5000.0)
            {
                const double sec = winMs / 1000.0;
                const double ticksPerMs = winMs > 0.0 ? static_cast<double>(curTsc - s_winStartTsc) / winMs : 1.0;
                const double msInTags = ticksPerMs > 0.0 ? (static_cast<double>(s_totalTicks) / ticksPerMs) / sec : 0.0;

                ::ps2xSafeLog("[gifstat] window_ms=%.0f tags/s=%.0f qwords/s=%.0f ms/s_in_tags=%.1f\n",
                              winMs,
                              static_cast<double>(s_totalTags) / sec,
                              static_cast<double>(s_totalQwords) / sec,
                              msInTags);

                std::vector<std::pair<GifShapeKey, GifShapeVal>> shapeList;
                shapeList.reserve(s_shapes.size());
                for (const auto &kv : s_shapes)
                {
                    shapeList.push_back(kv);
                }
                std::sort(shapeList.begin(), shapeList.end(), [](const auto &a, const auto &b) {
                    return a.second.ticks > b.second.ticks;
                });

                const size_t printShapeCount = std::min<size_t>(10, shapeList.size());
                for (size_t i = 0; i < printShapeCount; ++i)
                {
                    const auto &k = shapeList[i].first;
                    const auto &v = shapeList[i].second;
                    const double tagsPerSec = static_cast<double>(v.count) / sec;
                    const double qwPerTag = v.count > 0 ? static_cast<double>(v.qwords) / static_cast<double>(v.count) : 0.0;
                    const double nsPerTag = (v.count > 0 && ticksPerMs > 0.0) ? (static_cast<double>(v.ticks) / static_cast<double>(v.count) / ticksPerMs) * 1e6 : 0.0;
                    const double msPerSec = ticksPerMs > 0.0 ? (static_cast<double>(v.ticks) / ticksPerMs) / sec : 0.0;
                    ::ps2xSafeLog("[gifstat] flg=%u nloop=%u nreg=%u regs=%016llX pre=%u prim=%X eop=%u | tags/s=%.0f qw/tag=%.1f ns/tag=%.0f ms/s=%.1f\n",
                                  static_cast<unsigned>(k.flg),
                                  static_cast<unsigned>(k.nloop),
                                  static_cast<unsigned>(k.nreg),
                                  static_cast<unsigned long long>(k.regs),
                                  static_cast<unsigned>(k.pre),
                                  static_cast<unsigned>(k.prim),
                                  static_cast<unsigned>(k.eop),
                                  tagsPerSec, qwPerTag, nsPerTag, msPerSec);
                }

                struct RegStat
                {
                    uint8_t id;
                    uint64_t count;
                };
                std::vector<RegStat> regList;
                regList.reserve(256);
                for (uint32_t r = 0; r < 256; ++r)
                {
                    if (s_gifStatRegCounts[r] > 0)
                    {
                        regList.push_back({static_cast<uint8_t>(r), s_gifStatRegCounts[r]});
                    }
                }
                std::sort(regList.begin(), regList.end(), [](const RegStat &a, const RegStat &b) {
                    return a.count > b.count;
                });

                const size_t printRegCount = std::min<size_t>(10, regList.size());
                for (size_t i = 0; i < printRegCount; ++i)
                {
                    const double nPerSec = static_cast<double>(regList[i].count) / sec;
                    ::ps2xSafeLog("[gifstat] reg=%02X n/s=%.0f\n",
                                  static_cast<unsigned>(regList[i].id),
                                  nPerSec);
                }

                std::fflush(stderr);

                s_shapes.clear();
                std::memset(s_gifStatRegCounts, 0, sizeof(s_gifStatRegCounts));
                s_totalTags = 0;
                s_totalQwords = 0;
                s_totalTicks = 0;
                s_winStart = now;
                s_winStartTsc = curTsc;
            }
        }
    }
}


std::unique_ptr<GSRasterBackend> ps2x_vk_make_backend(); // PERF-VK (ps2_vk_gs_backend.cpp)

static std::unique_ptr<GSRasterBackend> makeDefaultRasterBackend()
{
    const char *v = std::getenv("PS2X_GS_VULKAN");
    if (v && v[0] == '1')
        return ps2x_vk_make_backend();
    return std::make_unique<GSCpuBackend>();
}

GS::GS()
    : m_backend(makeDefaultRasterBackend())
{
    reset();
}

void GS::init(uint8_t *vram, uint32_t vramSize, GSRegisters *privRegs)
{
    m_localMemoryStorage = vram;
    m_localMemorySize = vramSize;
    m_privRegs = privRegs;
    if (!m_backend)
        m_backend = makeDefaultRasterBackend();
    m_backend->Initialize(vram, vramSize);
    reset();
}

void GS::reset()
{
    std::lock_guard<std::recursive_mutex> lock(m_stateMutex);
    flushDeferredOrdered();
    std::memset(m_ctx, 0, sizeof(m_ctx));
    m_stateDirty = true; // PERF-GR
    m_prim = {};
    m_primRegister = {};
    m_prmodeRegister = {};
    m_curR = 0x80;
    m_curG = 0x80;
    m_curB = 0x80;
    m_curA = 0x80;
    m_curQ = 1.0f;
    m_curS = 0.0f;
    m_curT = 0.0f;
    m_curU = 0;
    m_curV = 0;
    m_curFog = 0;
    m_fogR = 0;
    m_fogG = 0;
    m_fogB = 0;
    m_prmodecont = true;
    m_pabe = false;
    m_scanmsk = 0u;
    m_dimx = 0u;
    m_dthe = 0u;
    m_colclamp = 0u;
    m_texa = {0u, false, 0u};
    m_texclut = {0u, 0u, 0u};
    m_bitbltbuf = {};
    m_trxpos = {};
    m_trxreg = {};
    m_trxdir = 3;
    m_vtxCount = 0;
    m_vtxIndex = 0;
    m_preferredDisplaySourceFrame = {};
    m_preferredDisplayDestFbp = 0;
    m_hasPreferredDisplaySource = false;
    if (m_backend)
    {
        (flushPendingDraws(), m_backend.get())->Flush();
        m_backend->Sync(GSSyncReason::Reset);
        m_backend->Reset();
        m_stateDirty = true;
    }
    {
        std::lock_guard<std::mutex> presentationLock(m_presentationMutex);
        m_hostPresentationFrame.clear();
        m_hostPresentationWidth = 0u;
        m_hostPresentationHeight = 0u;
        m_hostPresentationDisplayFbp = 0u;
        m_hostPresentationSourceFbp = 0u;
        m_hostPresentationUsedPreferred = false;
        m_hasHostPresentationFrame = false;
    }

    m_debugHistoryWrite = 0;
    m_debugHistoryCount = 0;
    m_debugNextSeq = 1;
    m_debugFrameIndex = 0;
    m_debugLastVsyncTick = UINT64_MAX;

    for (int i = 0; i < 2; ++i)
    {
        m_ctx[i].frame.fbw = 10;
        m_ctx[i].scissor = {0, 639, 0, 447};
        m_ctx[i].xyoffset = {0, 0};
    }
}

GSContext &GS::activeContext()
{
    return m_ctx[m_prim.ctxt ? 1 : 0];
}

void GS::snapshotVRAM()
{
    // Presentation/debug snapshots run outside m_stateMutex so the EE can keep
    // feeding the GS while a backend performs host-side conversion. Keep the
    // selected backend alive and unswappable for the duration of the call.
    std::lock_guard<std::mutex> backendLock(m_backendLifetimeMutex);
    if (!m_backend)
        return;
    flushDeferredDisplayCopy(m_backend.get()); // outside m_stateMutex: no pending run here
    std::vector<uint8_t> snapshot;
    m_backend->Sync(GSSyncReason::DebugReadback);
    m_backend->SnapshotVram(snapshot);
    std::lock_guard<std::mutex> lock(m_snapshotMutex);
    m_displaySnapshot.swap(snapshot);
}

const uint8_t *GS::lockDisplaySnapshot(uint32_t &outSize)
{
    m_snapshotMutex.lock();
    if (m_displaySnapshot.empty())
    {
        outSize = 0;
        return nullptr;
    }

    outSize = static_cast<uint32_t>(m_displaySnapshot.size());
    return m_displaySnapshot.data();
}

GSDebugSnapshot GS::getDebugSnapshot() const
{
    std::lock_guard<std::recursive_mutex> lock(m_stateMutex);

    GSDebugSnapshot snapshot{};
    snapshot.ctx[0] = m_ctx[0];
    snapshot.ctx[1] = m_ctx[1];
    snapshot.prim = m_prim;
    snapshot.texa = m_texa;
    snapshot.texclut = m_texclut;
    snapshot.scanmsk = m_scanmsk;
    snapshot.dimx = m_dimx;
    snapshot.dthe = m_dthe;
    snapshot.colclamp = m_colclamp;
    snapshot.bitbltbuf = m_bitbltbuf;
    snapshot.trxpos = m_trxpos;
    snapshot.trxreg = m_trxreg;
    const GSTransferSnapshot transfer = m_backend ? m_backend->GetTransferSnapshot() : GSTransferSnapshot{};
    snapshot.trxdir = transfer.direction;
    snapshot.transferX = transfer.x;
    snapshot.transferY = transfer.y;
    snapshot.transferTotalPixels = transfer.totalPixels;
    snapshot.transferCopiedPixels = transfer.copiedPixels;
    snapshot.lastDisplayBaseBytes = m_lastDisplayBaseBytes;
    snapshot.preferredDisplaySourceFrame = m_preferredDisplaySourceFrame;
    snapshot.preferredDisplayDestFbp = m_preferredDisplayDestFbp;
    snapshot.hasPreferredDisplaySource = m_hasPreferredDisplaySource;
    {
        std::lock_guard<std::mutex> presentationLock(m_presentationMutex);
        snapshot.hostPresentationWidth = m_hostPresentationWidth;
        snapshot.hostPresentationHeight = m_hostPresentationHeight;
        snapshot.hostPresentationDisplayFbp = m_hostPresentationDisplayFbp;
        snapshot.hostPresentationSourceFbp = m_hostPresentationSourceFbp;
        snapshot.hostPresentationUsedPreferred = m_hostPresentationUsedPreferred;
        snapshot.hasHostPresentationFrame = m_hasHostPresentationFrame;
    }
    snapshot.localToHostPendingBytes = transfer.localToHostPendingBytes;
    return snapshot;
}

std::vector<GSDebugHistoryEntry> GS::getDebugHistory() const
{
    std::lock_guard<std::recursive_mutex> lock(m_stateMutex);

    std::vector<GSDebugHistoryEntry> out;
    out.reserve(m_debugHistoryCount);
    const size_t first = (m_debugHistoryWrite + kDebugHistoryCapacity - m_debugHistoryCount) % kDebugHistoryCapacity;
    for (size_t i = 0; i < m_debugHistoryCount; ++i)
    {
        out.push_back(m_debugHistory[(first + i) % kDebugHistoryCapacity]);
    }
    return out;
}

void GS::clearDebugHistory()
{
    std::lock_guard<std::recursive_mutex> lock(m_stateMutex);
    m_debugHistoryWrite = 0;
    m_debugHistoryCount = 0;
    m_debugNextSeq = 1;
    m_debugFrameIndex = 0;
    m_debugLastVsyncTick = UINT64_MAX;
}

bool GS::isDebugHistoryPaused() const
{
    std::lock_guard<std::recursive_mutex> lock(m_stateMutex);
    return m_debugHistoryPaused;
}

void GS::setDebugHistoryPaused(bool paused)
{
    std::lock_guard<std::recursive_mutex> lock(m_stateMutex);
    m_debugHistoryPaused = paused;
}

// PERF-GD: the GS debug history (debug panel, GS tab) was recorded for every GIF tag, register write and draw, each time taking the backend mutex
// (GetTransferSnapshot) and copying a ~300 byte entry twice: ~100-200 ns per draw on the GS thread. It does not influence emulation. Opt in with
// PS2X_GS_DEBUG_HISTORY=1 when the panel's history is wanted.
static inline bool gsDebugHistoryEnabled()
{
    static const bool on = []() { const char *e = std::getenv("PS2X_GS_DEBUG_HISTORY"); return e && e[0] == '1'; }();
    return on;
}

GSDebugHistoryEntry GS::makeDebugEventUnlocked(GSDebugEventKind kind) const
{
    GSDebugHistoryEntry entry{};
    entry.kind = kind;
    entry.prim = m_prim;
    const uint32_t ci = m_prim.ctxt ? 1u : 0u;
    entry.frame = m_ctx[ci].frame;
    entry.zbuf = m_ctx[ci].zbuf;
    entry.tex0 = m_ctx[ci].tex0;
    entry.scissor = m_ctx[ci].scissor;
    entry.test = m_ctx[ci].test;
    entry.alpha = m_ctx[ci].alpha;
    entry.bitbltbuf = m_bitbltbuf;
    entry.trxpos = m_trxpos;
    entry.trxreg = m_trxreg;
    const GSTransferSnapshot transfer = m_backend ? m_backend->GetTransferSnapshot() : GSTransferSnapshot{};
    entry.trxdir = transfer.direction;
    entry.transferPixels = transfer.totalPixels;
    return entry;
}

void GS::recordDebugEventUnlocked(GSDebugHistoryEntry entry)
{
    if (m_debugHistoryPaused || !gsDebugHistoryEnabled())
    {
        return;
    }

    const uint64_t tick = m_privRegs ? m_privRegs->vsyncTick.load(std::memory_order_acquire) : 0u;
    if (m_debugLastVsyncTick == UINT64_MAX)
    {
        m_debugLastVsyncTick = tick;
    }
    else if (tick != m_debugLastVsyncTick)
    {
        ++m_debugFrameIndex;
        m_debugLastVsyncTick = tick;
    }

    entry.seq = m_debugNextSeq++;
    entry.vsyncTick = tick;
    entry.frameIndex = m_debugFrameIndex;

    m_debugHistory[m_debugHistoryWrite] = entry;
    m_debugHistoryWrite = (m_debugHistoryWrite + 1u) % kDebugHistoryCapacity;
    if (m_debugHistoryCount < kDebugHistoryCapacity)
    {
        ++m_debugHistoryCount;
    }
}

void GS::recordGifTagDebugEventUnlocked(uint32_t sizeBytes, uint32_t nloop, uint8_t flg, uint32_t nreg)
{
    if (m_debugHistoryPaused || !gsDebugHistoryEnabled())
    {
        return;
    }

    GSDebugHistoryEntry entry = makeDebugEventUnlocked(GSDebugEventKind::GifTag);
    entry.gifSizeBytes = sizeBytes;
    entry.gifNloop = nloop;
    entry.gifFlg = flg;
    entry.gifNreg = static_cast<uint8_t>(std::min<uint32_t>(nreg, 16u));
    recordDebugEventUnlocked(entry);
}

void GS::recordRegisterDebugEventUnlocked(uint8_t regAddr, uint64_t value)
{
    if (m_debugHistoryPaused || !gsDebugHistoryEnabled())
    {
        return;
    }

    switch (regAddr)
    {
    case GS_REG_PRIM:
    case GS_REG_TEX0_1:
    case GS_REG_TEX0_2:
    case GS_REG_TEX2_1:
    case GS_REG_TEX2_2:
    case GS_REG_TEXA:
    case GS_REG_TEXCLUT:
    case GS_REG_FRAME_1:
    case GS_REG_FRAME_2:
    case GS_REG_ZBUF_1:
    case GS_REG_ZBUF_2:
    case GS_REG_ALPHA_1:
    case GS_REG_ALPHA_2:
    case GS_REG_TEST_1:
    case GS_REG_TEST_2:
    case GS_REG_SCISSOR_1:
    case GS_REG_SCISSOR_2:
    case GS_REG_XYOFFSET_1:
    case GS_REG_XYOFFSET_2:
    case GS_REG_BITBLTBUF:
    case GS_REG_TRXPOS:
    case GS_REG_TRXREG:
    case GS_REG_TRXDIR:
        break;
    default:
        return;
    }

    GSDebugHistoryEntry entry = makeDebugEventUnlocked(GSDebugEventKind::Register);
    entry.reg = regAddr;
    entry.regValue = value;
    recordDebugEventUnlocked(entry);
}

void GS::recordDrawDebugEventUnlocked(int vertexCount)
{
    if (m_debugHistoryPaused || !gsDebugHistoryEnabled())
    {
        return;
    }

    if (vertexCount <= 0)
    {
        return;
    }

    GSDebugHistoryEntry entry = makeDebugEventUnlocked(GSDebugEventKind::Draw);
    entry.vertexCount = static_cast<uint32_t>(vertexCount);

    const int count = std::min(vertexCount, kMaxVerts);
    entry.xMin = entry.xMax = m_vtxQueue[0].x;
    entry.yMin = entry.yMax = m_vtxQueue[0].y;
    entry.zMin = entry.zMax = m_vtxQueue[0].z;
    entry.aMin = entry.aMax = m_vtxQueue[0].a;

    for (int i = 1; i < count; ++i)
    {
        const GSVertex &v = m_vtxQueue[i];
        entry.xMin = std::min(entry.xMin, v.x);
        entry.xMax = std::max(entry.xMax, v.x);
        entry.yMin = std::min(entry.yMin, v.y);
        entry.yMax = std::max(entry.yMax, v.y);
        entry.zMin = std::min(entry.zMin, v.z);
        entry.zMax = std::max(entry.zMax, v.z);
        entry.aMin = std::min(entry.aMin, v.a);
        entry.aMax = std::max(entry.aMax, v.a);
    }

    recordDebugEventUnlocked(entry);
}

void GS::recordTransferDebugEventUnlocked()
{
    if (m_debugHistoryPaused || !gsDebugHistoryEnabled())
    {
        return;
    }

    GSDebugHistoryEntry entry = makeDebugEventUnlocked(GSDebugEventKind::Transfer);
    entry.transferPixels = m_backend ? m_backend->GetTransferSnapshot().totalPixels : 0u;
    recordDebugEventUnlocked(entry);
}

void GS::recordPresentDebugEventUnlocked(uint32_t displayFbp, uint32_t sourceFbp, uint32_t width, uint32_t height, bool usedPreferred)
{
    if (m_debugHistoryPaused || !gsDebugHistoryEnabled())
    {
        return;
    }

    GSDebugHistoryEntry entry = makeDebugEventUnlocked(GSDebugEventKind::Present);
    entry.displayFbp = displayFbp;
    entry.sourceFbp = sourceFbp;
    entry.width = width;
    entry.height = height;
    entry.usedPreferred = usedPreferred;
    recordDebugEventUnlocked(entry);
}

bool GS::getPreferredDisplaySource(GSFrameReg &outSource, uint32_t &outDestFbp) const
{
    std::lock_guard<std::recursive_mutex> lock(m_stateMutex);
    if (!m_hasPreferredDisplaySource)
    {
        outSource = {};
        outDestFbp = 0u;
        return false;
    }

    outSource = m_preferredDisplaySourceFrame;
    outDestFbp = m_preferredDisplayDestFbp;
    return true;
}

void GS::unlockDisplaySnapshot()
{
    m_snapshotMutex.unlock();
}

uint32_t GS::getLastDisplayBaseBytes() const
{
    return m_lastDisplayBaseBytes;
}

void GS::refreshDisplaySnapshot()
{
    snapshotVRAM();
}

GSPresentationRequest GS::buildPresentationRequestUnlocked() const
{
    GSPresentationRequest request{};
    if (!m_privRegs)
        return request;
    request.pmode = m_privRegs->pmode;
    request.smode2 = m_privRegs->smode2;
    request.dispfb1 = m_privRegs->dispfb1;
    request.display1 = m_privRegs->display1;
    request.dispfb2 = m_privRegs->dispfb2;
    request.display2 = m_privRegs->display2;
    request.bgcolor = m_privRegs->bgcolor;
    request.vsyncTick = m_privRegs->vsyncTick.load(std::memory_order_acquire);
    request.contextFrames[0] = m_ctx[0].frame;
    request.contextFrames[1] = m_ctx[1].frame;
    request.preferredSource = m_preferredDisplaySourceFrame;
    request.preferredDestFbp = m_preferredDisplayDestFbp;
    request.hasPreferredSource = m_hasPreferredDisplaySource;
    return request;
}

void GS::latchHostPresentationFrame()
{
    GSPresentationRequest request{};
    {
        std::lock_guard<std::recursive_mutex> lock(m_stateMutex);
        if (!m_backend || !m_privRegs)
        {
            std::lock_guard<std::mutex> presentationLock(m_presentationMutex);
            m_hostPresentationFrame.clear();
            m_hasHostPresentationFrame = false;
            m_hostPresentationWidth = m_hostPresentationHeight = 0u;
            ps2_gt_count(2, 1); // PROBE-GT: skip_empty
            return;
        }
        request = buildPresentationRequestUnlocked();
    }

    PresentationFrame frame{};
    const uint64_t pjStart = __rdtsc(); // PERF-JD
    struct GwPres { uint64_t t0; ~GwPres() { if (g_gwOn) { g_gwPresentT.fetch_add(__rdtsc() - t0, std::memory_order_relaxed); g_gwFrames.fetch_add(1, std::memory_order_relaxed); } } } gwPres{pjStart}; // PROBE-GW
    const bool takeover = ps2xRdTakeoverOn(); // FEAT-RD12
    if (s_rdGsDrawLogOn) rdGsDrawLogOnFrame(); // PROBE-RD60
    if (s_rtt0LogOn) rtt0OnFrame(); // PROBE-RTT0
    const bool frameHasGeom = s_rdFrameHasGeom.exchange(false, std::memory_order_acq_rel); // FEAT-RD18
    rdRollPassFrame(); // FEAT-RD23
    static uint32_t s_rdEmptyLatches = 0u; // FEAT-RD33c
    extern std::atomic<uint64_t> g_gsFrameKicks; // FIX-T203
    const uint64_t t203Kicks = g_gsFrameKicks.load(std::memory_order_relaxed); // FIX-T203
    static uint64_t s_t203LastKicks = 0ull; // FIX-T203
    const bool guestDrew = (t203Kicks != s_t203LastKicks); // FIX-T203
    s_t203LastKicks = t203Kicks; // FIX-T203
    static const bool s_t203IdleFixOn = []() { // FIX-T203
        const char *e = std::getenv("PS2X_RD_IDLE_FIX");
        return !(e && e[0] == '0');
    }();
    if (frameHasGeom) s_rdEmptyLatches = 0u; else if ((!s_t203IdleFixOn || guestDrew) && s_rdEmptyLatches < 1000000u) ++s_rdEmptyLatches; // FEAT-RD33c // FIX-T203
    const uint32_t latchPrims = s_rdLatchPrims.exchange(0u, std::memory_order_acq_rel); // FEAT-RD50
    static uint32_t s_rdLowPrimLatches = 0u; // FEAT-RD50
    if (latchPrims < 64u) { if (s_rdLowPrimLatches < 1000000u) ++s_rdLowPrimLatches; } // FEAT-RD50
    else s_rdLowPrimLatches = 0u; // FEAT-RD50
    static uint32_t s_rdResetCooldown = 0u; // FEAT-RD50
    if (s_rdResetCooldown > 0u) --s_rdResetCooldown; // FEAT-RD50
    static double s_rdRtSyncEma = 0.0;       // FEAT-RD48
    static uint32_t s_rdRtSyncHighCnt = 0u;  // FEAT-RD48
    static uint32_t s_rdForceWarmup = 0u;    // FEAT-RD48
    static double s_rdSyncCpm = 0.0;         // FEAT-RD48
    static uint64_t s_rdSyncTsc0 = 0ull;     // FEAT-RD48
    static std::chrono::steady_clock::time_point s_rdSyncT0; // FEAT-RD48
    static bool s_rdSyncInit = false;        // FEAT-RD48
    const auto rdSyncNow = std::chrono::steady_clock::now(); // FEAT-RD48
    if (!s_rdSyncInit) { s_rdSyncInit = true; s_rdSyncT0 = rdSyncNow; s_rdSyncTsc0 = pjStart; } // FEAT-RD48
    else {
        const double dms = std::chrono::duration<double, std::milli>(rdSyncNow - s_rdSyncT0).count();
        if (dms >= 50.0) { s_rdSyncCpm = static_cast<double>(pjStart - s_rdSyncTsc0) / dms; s_rdSyncT0 = rdSyncNow; s_rdSyncTsc0 = pjStart; }
    }
    const uint64_t frameSyncCyc = g_rdFrameRtSyncCyc.exchange(0ull, std::memory_order_acq_rel); // FEAT-RD48
    const double rtSyncMs = (s_rdSyncCpm > 0.0) ? (static_cast<double>(frameSyncCyc) / s_rdSyncCpm) : 0.0; // FEAT-RD48
    const bool wasForced = g_rdForceClassic.load(std::memory_order_acquire); // FEAT-RD49 // FEAT-RD50
    const bool doStageReset = wasForced ? (s_rdLowPrimLatches >= 8u) // FEAT-RD50: never use s_rdEmptyLatches while forced
                                        : (s_rdEmptyLatches >= 8u && (s_rdRtSyncEma != 0.0 || s_rdRtSyncHighCnt != 0u)); // FEAT-RD48
    if (doStageReset) // FEAT-RD48 // FEAT-RD50: stage-transition reset
    {
        g_rdForceClassic.store(false, std::memory_order_release);
        s_rdRtSyncEma = 0.0;
        s_rdRtSyncHighCnt = 0u;
        s_rdForceWarmup = 0u;
        if (wasForced) // FEAT-RD49 // FEAT-RD50: clear stale per-frame & rd_view state before resuming
        {
            s_rdLowPrimLatches = 0u;
            s_rdResetCooldown = 120u;
            {
                std::lock_guard<std::mutex> capLock(s_rd2dCapMutex);
                t1LogDropVec("force-classic-off", s_rd2dBatches, s_rd2dVerts); // PROBE-T1
                s_rd2dVerts.clear();
                s_rd2dBatches.clear();
                s_rd2dFba.clear(); // PROBE-RD78D
                s_rdCutSeqRecs.clear(); // PROBE-PA1c
                s_rdKickRecs.clear();
                s_rdLastKickRecSerial = 0u;
                s_rdCurSerial = 0u;
                s_rdLastNotedSerial = 0u;
                s_rdLastStateSerial = 0u;
                rdResetBoundariesLocked(); // FEAT-RD54
                ps2xRdResetState();
                if (rd80FbTexOn()) ps2xRdSetDisplayBlend(1.0f); // FIX-RD80
            }
            ps2xSafeLog("[rd] forceClassic OFF (stage transition, prims/latch=%u)\n", latchPrims);
        }
    }
    bool fxNow = false; // FIX-FX1
    if (takeover && s_rdFxOn) // FIX-FX1 // FIX-FX4
    {
        std::lock_guard<std::mutex> capLock(s_rd2dCapMutex); // FIX-FX3
        const bool fxPending = s_rdFxPending.exchange(false); // FIX-FX3
        const bool fxHeld = !fxPending && s_rdFxHold > 0u; // FIX-FX3
        fxNow = fxPending || s_rdFxHold > 0u; // FIX-FX3 // FIX-FX4
        if (fxHeld) { --s_rdFxHold; ++s_rdFxHeld; } // FIX-FX3
        if (fxNow) ++s_rdFxClassic;
        s_rdFxWrittenFbpCnt = 0u;
        s_rdFxSawTint = false; // FIX-FX2
        s_rdFxSawBlur = false; // FIX-FX2
        s_rdFxDispCopyFbp = 0xFFFFFFFFu; // FIX-FX2
    }
    const bool forcedNow = ps2xRdForceClassic(); // FEAT-RD48
    const bool useClassicForced = forcedNow && (s_rdForceWarmup == 0u); // FEAT-RD48
    if (s_rdForceWarmup > 0u) --s_rdForceWarmup; // FEAT-RD48
    const bool useRepeat = takeover && !fxNow && !useClassicForced && !frameHasGeom && s_rdEmptyLatches < 8u; // FEAT-RD33c // FEAT-RD48 // FIX-FX1
    const bool useClassic = takeover && (fxNow || useClassicForced || (!frameHasGeom && !useRepeat)); // FEAT-RD18 // FEAT-RD33c // FEAT-RD48 // FIX-FX1
    if (takeover && rdForceClassicMode() == 2 && !forcedNow) // FEAT-RD48
    {
        // FIX-RD71: measured with the vblank latch gone, the new renderer beats classic in every stage even at an rtSync EMA of 9.5 ms (ciscocity_c on 4 cores: new 52.5 fps vs classic 43.6), so the guard is only a safety valve for pathological sync cost.
        static const double s_classicSyncMs = []() {
            const char *e = std::getenv("PS2X_RD_CLASSIC_SYNC_MS");
            if (e && *e)
            {
                char *end = nullptr;
                const double v = std::strtod(e, &end);
                if (end != e && std::isfinite(v) && v > 0.0)
                    return v;
            }
            return 16.0;
        }();
        static const uint32_t s_classicSyncFrames = []() {
            const char *e = std::getenv("PS2X_RD_CLASSIC_SYNC_FRAMES");
            if (e && *e)
            {
                char *end = nullptr;
                const unsigned long v = std::strtoul(e, &end, 10);
                if (end != e && v > 0ul)
                    return static_cast<uint32_t>(v);
            }
            return 60u;
        }();
        s_rdRtSyncEma = 0.9 * s_rdRtSyncEma + 0.1 * rtSyncMs;
        if (s_rdRtSyncEma > s_classicSyncMs) ++s_rdRtSyncHighCnt; else s_rdRtSyncHighCnt = 0u;
        if (s_rdRtSyncHighCnt >= s_classicSyncFrames && s_rdResetCooldown == 0u) // FEAT-RD50
        {
            g_rdForceClassic.store(true, std::memory_order_release);
            s_rdForceWarmup = 1u; // FEAT-RD48: wait 1 latch for in-flight kicks to finish full raster
            {
                std::lock_guard<std::mutex> capLock(s_rd2dCapMutex); // FEAT-RD49
                t1LogDropVec("force-classic-on", s_rd2dBatches, s_rd2dVerts); // PROBE-T1
                s_rd2dVerts.clear();
                s_rd2dBatches.clear();
                s_rd2dFba.clear(); // PROBE-RD78D
                s_rdCutSeqRecs.clear(); // PROBE-PA1c
                s_rdKickRecs.clear();
                s_rdLastKickRecSerial = 0u;
                s_rdCurSerial = 0u;
                s_rdLastNotedSerial = 0u;
                s_rdLastStateSerial = 0u;
                rdResetBoundariesLocked(); // FEAT-RD54
                ps2xRdResetState();
                if (rd80FbTexOn()) ps2xRdSetDisplayBlend(1.0f); // FIX-RD80
            }
            ps2xSafeLog("[rd] forceClassic ON (rtSync ema=%.1f ms)\n", s_rdRtSyncEma);
        }
    }
    if (useRepeat) g_rdRepeatFrames.fetch_add(1, std::memory_order_relaxed); // FEAT-RD33c
    if (useClassic) // FEAT-RD33c // FEAT-RD54
    {
        g_rdClassicFramesTotal.fetch_add(1, std::memory_order_relaxed);
        if (rd80FbTexOn()) ps2xRdSetDisplayBlend(1.0f); // FIX-RD80
        std::lock_guard<std::mutex> capLock(s_rd2dCapMutex);
        rdResetBoundariesLocked();
    }
    const uint32_t frameGeomFbp = s_rdFrameGeomFbp.exchange(0xFFFFFFFFu, std::memory_order_acq_rel); // FEAT-RD18b
    if (!takeover || useClassic) // FEAT-RD18
    {
        std::lock_guard<std::mutex> backendLock(m_backendLifetimeMutex);
        if (m_backend)
        {
            m_backend->Flush();
            m_backend->Sync(GSSyncReason::Presentation);
            const uint64_t pjMid = __rdtsc();
            g_rdClassicPresentRequested = useClassic; // FEAT-RD18
            frame = m_backend->Present(request);
            g_rdClassicPresentRequested = false; // FEAT-RD18
            g_presTicks[1].fetch_add(pjMid - pjStart, std::memory_order_relaxed);
            g_presTicks[2].fetch_add(__rdtsc() - pjMid, std::memory_order_relaxed);
        }
    }

    bool hasFrame = static_cast<bool>(frame);
    uint32_t displayFbp = hasFrame ? frame.displayFbp : 0xFFFFFFFFu; // FEAT-RD18
    const uint32_t sourceFbp = frame.sourceFbp;
    uint32_t width = frame.width;
    uint32_t height = frame.height;
    const bool usedPreferred = frame.usedPreferred;
    if (takeover && !useClassic) // FEAT-RD12 // FEAT-RD18: compute display size & FBP from DISPLAY1/2 without GPU/CPU readback
    {
        auto circuitValid = [](uint64_t disp, uint64_t fb) -> bool {
            const uint32_t dw = static_cast<uint32_t>((disp >> 32) & 0x0FFFu);
            const uint32_t dh = static_cast<uint32_t>((disp >> 44) & 0x07FFu);
            const uint32_t magh = static_cast<uint32_t>((disp >> 23) & 0x0Fu);
            return ((fb >> 9) & 0x3Fu) != 0u || dw != 0u || dh != 0u || magh != 0u;
        };
        const bool v1 = (request.pmode & 1ull) != 0ull && circuitValid(request.display1, request.dispfb1);
        const bool v2 = (request.pmode & 2ull) != 0ull && circuitValid(request.display2, request.dispfb2);
        if (v1)
            displayFbp = static_cast<uint32_t>(request.dispfb1 & 0x1FFu);
        else if (v2)
            displayFbp = static_cast<uint32_t>(request.dispfb2 & 0x1FFu);
        if (v1 || v2)
        {
            const uint64_t d = v1 ? request.display1 : request.display2;
            const uint32_t dw = static_cast<uint32_t>((d >> 32) & 0x0FFFu);
            const uint32_t dh = static_cast<uint32_t>((d >> 44) & 0x07FFu);
            const uint32_t magh = static_cast<uint32_t>((d >> 23) & 0x0Fu);
            width = (dw + 1u) / (magh + 1u);
            height = dh + 1u;
            if (height > 448u && height <= 896u)
                height = (height + 1u) / 2u;
            if (width < 64u || height < 64u)
            {
                width = 640u;
                height = 448u;
            }
            width = std::min<uint32_t>(width, 640u);
            height = std::min<uint32_t>(height, 512u);
        }
        else
        {
            std::lock_guard<std::mutex> presentationLock(m_presentationMutex);
            width = (m_hostPresentationWidth != 0u) ? m_hostPresentationWidth : 640u;
            height = (m_hostPresentationHeight != 0u) ? m_hostPresentationHeight : 448u;
        }
        ps2xRdSetPresentSize(width, height);
        hasFrame = true;
    }
    else if (useClassic && hasFrame) // FEAT-RD18
    {
        ps2xRdSetPresentSize(width, height);
    }
    g_rdFrameIsClassic.store(useClassic, std::memory_order_release); // FEAT-RD18
    g_rdFrameIsFx.store(useClassic && fxNow, std::memory_order_release); // FXC1
    g_rdLastFrameClassic.store(useClassic, std::memory_order_release); // FIX-VL1
    {
        std::lock_guard<std::mutex> presentationLock(m_presentationMutex);
        m_hostPresentationFrame = std::move(frame.pixels);
        m_hostPresentationWidth = width;
        m_hostPresentationHeight = height;
        if (displayFbp != 0xFFFFFFFFu)
            m_hostPresentationDisplayFbp = displayFbp;
        m_hostPresentationSourceFbp = sourceFbp;
        m_hostPresentationUsedPreferred = usedPreferred;
        m_hasHostPresentationFrame = hasFrame;
    }

    if (hasFrame)
    {
        std::lock_guard<std::recursive_mutex> lock(m_stateMutex);
        recordPresentDebugEventUnlocked(displayFbp != 0xFFFFFFFFu ? displayFbp : 0u, sourceFbp, width, height, usedPreferred);
        g_hostPresentSeq.fetch_add(1, std::memory_order_release);
        static uint32_t s_rd78LastWarpSeq = 0u; // PROBE-RD78
        static uint32_t s_rd78FramesLeft = 0u; // PROBE-RD78
        static uint32_t s_rd78ArmFrame = 0u; // PROBE-RD78
        static uint32_t s_rd78LinesTotal = 0u; // PROBE-RD78
        static std::chrono::steady_clock::time_point s_rd78LastSecPrint{}; // PROBE-RD78
        static bool s_rd78HasSecPrint = false; // PROBE-RD78
        if (s_rd78TrLogOn) // PROBE-RD78
        {
            const uint32_t dwNow = g_devWarpSeq.load(std::memory_order_acquire);
            if (dwNow != s_rd78LastWarpSeq)
            {
                s_rd78LastWarpSeq = dwNow;
                s_rd78FramesLeft = 420u;
                s_rd78ArmFrame = 0u;
                s_rd78LinesTotal = 0u;
                s_rd78HasSecPrint = false;
                s_rd78Armed.store(true, std::memory_order_release);
            }
            if (s_rd78FramesLeft > 0u)
            {
                const auto trNow = std::chrono::steady_clock::now();
                if (!s_rd78HasSecPrint || std::chrono::duration_cast<std::chrono::milliseconds>(trNow - s_rd78LastSecPrint).count() >= 1000)
                {
                    s_rd78HasSecPrint = true;
                    s_rd78LastSecPrint = trNow;
                    ps2xSafeLog("[rd78] frame f=%u presented=%d classic=%d forced=%d empty=%u disp=%x geom=%x\n",
                                s_rd78ArmFrame, hasFrame ? 1 : 0, useClassic ? 1 : 0, forcedNow ? 1 : 0, s_rdEmptyLatches,
                                displayFbp, frameGeomFbp); // PROBE-RD78B
                }
            }
            else
            {
                s_rd78Armed.store(false, std::memory_order_release);
            }
        }
        static uint32_t s_rd78cLastWarpSeq = 0u; // PROBE-RD78C
        if (s_rd78TrLogMode == 2) // PROBE-RD78C
        {
            const uint32_t dwNow = g_devWarpSeq.load(std::memory_order_acquire);
            if (dwNow != s_rd78cLastWarpSeq)
            {
                s_rd78cLastWarpSeq = dwNow;
                ps2xSafeLog("[rd78c] MARK warp g=%u\n",
                            static_cast<unsigned>(g_hostPresentSeq.load(std::memory_order_relaxed)));
            }
        }
        std::vector<Rd78GeomRec> rd78PubGeoms; // PROBE-RD78
        if ((s_rd78TrLogOn && s_rd78FramesLeft > 0u) || s_rd78TrLogMode == 2) // PROBE-RD78 // PROBE-RD78C
        {
            std::lock_guard<std::mutex> capLock(s_rd2dCapMutex);
            rd78PubGeoms.swap(s_rd78GeomRecs);
        }
        else if (!s_rd78GeomRecs.empty())
        {
            std::lock_guard<std::mutex> capLock(s_rd2dCapMutex);
            s_rd78GeomRecs.clear();
        }
        if (ps2xRdActive() && !useRepeat) // FEAT-RD8 // FEAT-RD18 // FEAT-RD33c // FEAT-RD49: repeat frames publish nothing (previous composition + 2D list redrawn)
        {
            struct RdPubFrameData // FIX-T91
            {
                std::vector<RdVert> verts;
                std::vector<Rd2DBatch> batches;
                std::vector<uint8_t> fba;
                std::vector<RdCutSeqRec> cutSeqRecs;
                std::vector<RdKickRec> kickRecs;
                uint32_t rtSk = 0u;
                uint32_t plSk = 0u;
                uint32_t gMin = 0u;
                uint32_t gMax = 0u;
                const char *t1CutReason = "no-framecut";
            };
            static std::vector<RdPubFrameData> s_pubFrames; // FIX-T91
            static std::vector<std::pair<uint32_t, uint32_t>> s_qualBounds; // FIX-T91
            static std::vector<RdVert> s_pubVerts;
            static std::vector<Rd2DBatch> s_pubBatches;
            static std::vector<uint8_t> s_pubFba; // PROBE-RD78D
            static std::vector<RdCutSeqRec> s_pubCutSeqRecs; // PROBE-PA1c
            static std::vector<RdKickRec> s_pubKickRecs; // FEAT-RD33
            static std::vector<uint32_t> s_pubSerials;   // FEAT-RD33
            static std::vector<uint32_t> s_pubRanges;    // FEAT-RD33
            size_t pubFrameCount = 0u; // FIX-T91
            auto pushSinglePubFrame = [&](const char *reason, uint32_t rt, uint32_t pl, uint32_t mn, uint32_t mx) { // FIX-T91
                if (pubFrameCount >= s_pubFrames.size())
                    s_pubFrames.resize(pubFrameCount + 1u);
                RdPubFrameData &pf = s_pubFrames[pubFrameCount++];
                pf.verts.swap(s_pubVerts);
                pf.batches.swap(s_pubBatches);
                pf.fba.swap(s_pubFba);
                pf.cutSeqRecs.swap(s_pubCutSeqRecs);
                pf.kickRecs.swap(s_pubKickRecs);
                pf.rtSk = rt;
                pf.plSk = pl;
                pf.gMin = mn;
                pf.gMax = mx;
                pf.t1CutReason = reason;
            };
            uint32_t rtSk = 0u, plSk = 0u;
            uint32_t gMin = 0u, gMax = 0u; // FEAT-RD13
            bool skipPublishHold = false; // FEAT-RD54
            const char *t1CutReason = "no-framecut"; // PROBE-T1
            uint32_t logBoundariesTotal = 0u; // FEAT-RD54
            double logEmaSpacing = 1500.0; // FEAT-RD54
            {
                std::lock_guard<std::mutex> capLock(s_rd2dCapMutex);
                logBoundariesTotal = s_rdBoundariesTotal; // FEAT-RD54
                logEmaSpacing = s_rdBoundaryEma; // FEAT-RD54
                if (rdFrameCutOn()) // FEAT-RD54: frame-boundary aware publishing
                {
                    if (s_rdCutCopy) ++s_rdFlipsSinceCopy; // FIX-CUT2
                    s_qualBounds.clear(); // FIX-T91 / PROBE-T91: collect qualifying boundaries in this flip
                    const size_t totalBatches = s_rd2dBatches.size();
                    uint32_t prevQualKb = 0u;
                    for (const auto &bnd : s_rdBoundaries)
                    {
                        if (bnd.first > prevQualKb && bnd.first <= totalBatches)
                        {
                            s_qualBounds.push_back(bnd);
                            prevQualKb = bnd.first;
                        }
                    }
                    const size_t nQualBounds = s_qualBounds.size();
                    if (nQualBounds == 0u) ++s_rdCutFlipsB0; // PROBE-T91
                    else if (nQualBounds == 1u) ++s_rdCutFlipsB1; // PROBE-T91
                    else ++s_rdCutFlipsB2p; // PROBE-T91
                    const bool noCut = (nQualBounds == 0u);
                    // PROBE-V3P: cutlog probe in frame-cut publisher
                    if (s_rdCutLogMode >= 1) // PROBE-PA1c
                    {
                        static uint32_t s_cutLogFlip = 0u;
                        static uint32_t s_cutLogLines = 0u;
                        static uint64_t s_cutLogLastKicks = 0u;
                        extern std::atomic<uint64_t> g_gsFrameKicks;
                        const uint64_t curKicks = g_gsFrameKicks.load(std::memory_order_relaxed);
                        const uint32_t kicksSinceLast = static_cast<uint32_t>(curKicks - s_cutLogLastKicks);
                        s_cutLogLastKicks = curKicks;
                        const uint32_t flip = ++s_cutLogFlip;
                        const uint32_t streak = noCut ? (s_rdCutHoldStreak + 1u) : 0u;
                        bool hasE0 = false; // PROBE-PA1c
                        char drawFbpsBuf[64] = "";
                        uint32_t distinctFbps[6];
                        size_t numDistinct = 0u;
                        for (const Rd2DBatch &b : s_rd2dBatches)
                        {
                            const uint32_t bfbp = static_cast<uint32_t>(b.frame & 0x1FFu);
                            if (bfbp == 0xE0u) hasE0 = true; // PROBE-PA1c
                            bool found = false;
                            for (size_t di = 0u; di < numDistinct; ++di)
                            {
                                if (distinctFbps[di] == bfbp) { found = true; break; }
                            }
                            if (!found && numDistinct < 6u)
                                distinctFbps[numDistinct++] = bfbp;
                        }
                        if (s_cutLogLines < 30000u) // FIX-PA1b
                        {
                            ++s_cutLogLines;
                            int pos = 0;
                            for (size_t di = 0u; di < numDistinct; ++di)
                            {
                                const int rem = static_cast<int>(sizeof(drawFbpsBuf)) - pos;
                                if (rem <= 1) break;
                                const int n = std::snprintf(drawFbpsBuf + pos, static_cast<size_t>(rem), "%s%x", (di > 0u ? "," : ""), distinctFbps[di]);
                                if (n > 0) pos += std::min(n, rem - 1);
                            }
                            const uint32_t drawFbpFirst = s_rd2dBatches.empty() ? 0xFFFFFFFFu : static_cast<uint32_t>(s_rd2dBatches.front().frame & 0x1FFu);
                            const uint32_t drawFbpLast = s_rd2dBatches.empty() ? 0xFFFFFFFFu : static_cast<uint32_t>(s_rd2dBatches.back().frame & 0x1FFu);
                            ps2xSafeLog("[cutlog] flip=%u noCut=%d streak=%u batches=%zu verts=%zu nB=%zu disp=%x drawFbps=%s drawFbpFirst=%x drawFbpLast=%x kicksSinceLast=%u\n",
                                        flip, noCut ? 1 : 0, streak,
                                        s_rd2dBatches.size(), s_rd2dVerts.size(), s_rdBoundaries.size(),
                                        displayFbp, drawFbpsBuf, drawFbpFirst, drawFbpLast, kicksSinceLast);
                            if (noCut && s_cutLogLines < 30000u) // FIX-PA1b
                            {
                                ++s_cutLogLines;
                                ps2xSafeLog("[cutwhy] flip=%u rejected: reason=%s gap=%u minGap=%u ema=%.0f armed=%d copyIdx=%u\n",
                                            flip, s_rdCutWhyReason, s_rdCutWhyGap, s_rdCutWhyMinGap,
                                            s_rdBoundaryEma, s_rdCopyArmed ? 1 : 0, s_rdLastCopyBIdx);
                            }
                        }
                        if (s_rdCutLogMode == 2) // PROBE-PA1c
                        {
                            static uint32_t s_cutSeqFlips = 0u;
                            static uint32_t s_cutSeqNoCut1 = 0u;
                            static uint32_t s_cutSeqNoCut0 = 0u;
                            bool dumpSeq = false;
                            if (s_cutSeqFlips < 12u)
                            {
                                if (hasE0)
                                    dumpSeq = true;
                                else if (noCut && s_cutSeqNoCut1 < 6u)
                                {
                                    dumpSeq = true;
                                    ++s_cutSeqNoCut1;
                                }
                                else if (!noCut && s_cutSeqNoCut0 < 3u)
                                {
                                    dumpSeq = true;
                                    ++s_cutSeqNoCut0;
                                }
                            }
                            if (dumpSeq)
                            {
                                ++s_cutSeqFlips;
                                const uint32_t drawFbpCopy = s_rd2dBatches.empty() ? 0xFFFFFFFFu : static_cast<uint32_t>(s_rd2dBatches.back().frame & 0x1FFu);
                                ps2xSafeLog("[cutseq] flip=%u noCut=%d nB=%zu batches=%zu disp=%x geom=%x drawFbp=%x dispCopyFbp=%x armed=%d lastCopyIdx=%u ema=%.1f adapt=%d\n",
                                            flip, noCut ? 1 : 0, s_rdBoundaries.size(), s_rd2dBatches.size(),
                                            displayFbp, frameGeomFbp, drawFbpCopy, s_rdFxDispCopyFbp,
                                            s_rdCopyArmed ? 1 : 0, s_rdLastCopyBIdx, s_rdBoundaryEma, s_rdCutAdapt ? 1 : 0);
                                const size_t maxBatches = std::min<size_t>(s_rd2dBatches.size(), 80u);
                                for (size_t i = 0u; i < maxBatches; ++i)
                                {
                                    const Rd2DBatch &b = s_rd2dBatches[i];
                                    const RdCutSeqRec rec = (i < s_rdCutSeqRecs.size()) ? s_rdCutSeqRecs[i] : RdCutSeqRec{};
                                    const int tme = ((b.prim & (1ull << 4)) != 0ull) ? 1 : 0;
                                    const int abe = ((b.prim & (1ull << 6)) != 0ull) ? 1 : 0;
                                    const uint32_t bfbp = static_cast<uint32_t>(b.frame & 0x1FFull);
                                    const uint32_t bfbmsk = static_cast<uint32_t>((b.frame >> 32) & 0xFFFFFFFFull);
                                    const uint32_t btbp = static_cast<uint32_t>(b.tex0 & 0x3FFFull);
                                    const uint32_t bpsm = static_cast<uint32_t>((b.tex0 >> 20) & 0x3Full);
                                    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
                                    if (b.count > 0u && static_cast<size_t>(b.first) + b.count <= s_rd2dVerts.size())
                                    {
                                        float fminX = s_rd2dVerts[b.first].pos[0], fmaxX = fminX;
                                        float fminY = s_rd2dVerts[b.first].pos[1], fmaxY = fminY;
                                        for (uint32_t k = 1u; k < b.count; ++k)
                                        {
                                            const float px = s_rd2dVerts[b.first + k].pos[0];
                                            const float py = s_rd2dVerts[b.first + k].pos[1];
                                            fminX = std::min(fminX, px); fmaxX = std::max(fmaxX, px);
                                            fminY = std::min(fminY, py); fmaxY = std::max(fmaxY, py);
                                        }
                                        x0 = static_cast<int>(fminX); y0 = static_cast<int>(fminY);
                                        x1 = static_cast<int>(fmaxX); y1 = static_cast<int>(fmaxY);
                                    }
                                    ps2xSafeLog("[cutseq] flip=%u i=%zu prim=0x%llx tme=%d abe=%d alpha=0x%llx test=0x%llx fbp=0x%x fbmsk=0x%08x tex=0x%x/%u zbuf=0x%llx bbox=(%d,%d,%d,%d) count=%u afterSerial=%u wantClear=%d clr=%d fade=%d wantCopy=%d copy=%d full=%d dispFbp=%d noColour=%d\n",
                                                flip, i, static_cast<unsigned long long>(b.prim), tme, abe,
                                                static_cast<unsigned long long>(b.alpha), static_cast<unsigned long long>(b.test),
                                                bfbp, bfbmsk, btbp, bpsm, static_cast<unsigned long long>(b.zbuf),
                                                x0, y0, x1, y1, b.count, b.afterSerial,
                                                rec.wantClear ? 1 : 0, rec.clr ? 1 : 0, rec.fade ? 1 : 0,
                                                rec.wantCopy ? 1 : 0, rec.copy ? 1 : 0, rec.full ? 1 : 0,
                                                rec.dispFbp ? 1 : 0, rec.noColour ? 1 : 0);
                                }
                            }
                        }
                    }
                    s_rdCutWhyReason = "no-clear"; // FIX-PA1b
                    s_rdCutWhyGap = 0u; // FIX-PA1b
                    s_rdCutWhyMinGap = 0u; // FIX-PA1b
                    if (noCut)
                    {
                        ++s_rdNoCutStreak; // FIX-PA1b
                        if (!s_rdPauseFixOn && s_rdNoCutStreak > 8u) // FIX-PA1b // FIX-PA1d
                        {
                            rdResetEmaToMeanLocked();
                            s_rdNoCutStreak = 0u;
                        }
                        ++s_rdCutHoldStreak;
                        if (s_rdCutHoldStreak < 4u)
                        {
                            ++s_rdCutHold;
                            if (s_rdRejSinceLastPub > 0u) ++s_rdHoldRej; else ++s_rdHoldNoClear; // PROBE-CUT1
                            skipPublishHold = true;
                            t1LogDropVec("hold-no-cut", s_rd2dBatches, s_rd2dVerts); // PROBE-T1
                        }
                        else
                        {
                            t1CutReason = "nocut-flush"; // PROBE-T1
                            ++s_rdCutFlush;
                            s_rdCutHoldStreak = 0u;
                            s_rdRejSinceLastPub = 0u; // PROBE-CUT1
                            s_rdBoundaries.clear();
                            s_rdLastCopyBIdx = 0xFFFFFFFFu; // FIX-CUT2E
                            s_rdCopyArmed = false; // FIX-CUT3
                            s_pubVerts.swap(s_rd2dVerts);
                            s_pubBatches.swap(s_rd2dBatches);
                            s_pubFba.swap(s_rd2dFba); // PROBE-RD78D
                            s_pubCutSeqRecs.swap(s_rdCutSeqRecs); // PROBE-PA1c
                            s_pubKickRecs.swap(s_rdKickRecs);
                            s_rdLastKickRecSerial = 0u;
                            rtSk = s_rd2dRtSkipped;
                            plSk = s_rd2dPointLineSkipped;
                            gMin = s_rd2dGMin;
                            gMax = s_rd2dGMax;
                            s_rd2dRtSkipped = 0u;
                            s_rd2dPointLineSkipped = 0u;
                            s_rd2dGMin = 0u;
                            s_rd2dGMax = 0u;
                            pushSinglePubFrame(t1CutReason, rtSk, plSk, gMin, gMax); // FIX-T91
                        }
                    }
                    else if (s_rdSplitOn && nQualBounds >= 2u) // FIX-T91: split multi-boundary flip into separate per-frame publishes in order
                    {
                        s_rdNoCutStreak = 0u;
                        s_rdCutHoldStreak = 0u;
                        s_rdRejSinceLastPub = 0u;
                        const size_t totalVerts = s_rd2dVerts.size();
                        const bool hasFba = (s_rd2dFba.size() >= totalBatches);
                        const bool hasCutSeq = (s_rdCutSeqRecs.size() >= totalBatches);
                        size_t startB = 0u;
                        size_t startV = 0u;
                        uint32_t remGMin = s_rd2dGMin;
                        uint32_t remGMax = s_rd2dGMax;
                        size_t kickCursor = 0u;
                        for (size_t bi = 0u; bi < nQualBounds; ++bi)
                        {
                            const uint32_t endB = s_qualBounds[bi].first;
                            const uint32_t sb = s_qualBounds[bi].second;
                            const size_t endV = (endB < totalBatches) ? static_cast<size_t>(s_rd2dBatches[endB].first) : totalVerts;
                            if (endB <= startB || endV < startV || endV > totalVerts)
                            {
                                startB = endB;
                                startV = std::min(endV, totalVerts);
                                continue;
                            }
                            if (pubFrameCount >= s_pubFrames.size())
                                s_pubFrames.resize(pubFrameCount + 1u);
                            RdPubFrameData &pf = s_pubFrames[pubFrameCount++];
                            const size_t vCnt = endV - startV;
                            pf.verts.resize(vCnt);
                            if (vCnt > 0u)
                                std::memcpy(pf.verts.data(), s_rd2dVerts.data() + startV, vCnt * sizeof(RdVert));
                            const size_t bCnt = static_cast<size_t>(endB) - startB;
                            pf.batches.resize(bCnt);
                            for (size_t i = 0u; i < bCnt; ++i)
                            {
                                Rd2DBatch b = s_rd2dBatches[startB + i];
                                b.first -= static_cast<uint32_t>(startV);
                                pf.batches[i] = b;
                            }
                            if (hasFba)
                            {
                                pf.fba.resize(bCnt);
                                for (size_t i = 0u; i < bCnt; ++i)
                                    pf.fba[i] = s_rd2dFba[startB + i];
                            }
                            else
                            {
                                pf.fba.clear();
                            }
                            if (hasCutSeq)
                            {
                                pf.cutSeqRecs.resize(bCnt);
                                for (size_t i = 0u; i < bCnt; ++i)
                                    pf.cutSeqRecs[i] = s_rdCutSeqRecs[startB + i];
                            }
                            else
                            {
                                pf.cutSeqRecs.clear();
                            }
                            pf.kickRecs.clear();
                            for (size_t i = kickCursor; i < s_rdKickRecs.size(); ++i)
                            {
                                if (s_rdKickRecs[i].serial < sb)
                                    pf.kickRecs.push_back(s_rdKickRecs[i]);
                            }
                            // Only advance kickCursor if serials are monotonic; otherwise scan remaining in next loop
                            // (Filter s_rdKickRecs below using a consumed flag or serial >= lastSb)
                            pf.rtSk = (bi == 0u) ? s_rd2dRtSkipped : 0u;
                            pf.plSk = (bi == 0u) ? s_rd2dPointLineSkipped : 0u;
                            pf.gMin = remGMin;
                            pf.gMax = (sb > 0u && remGMax >= sb) ? (sb - 1u) : remGMax;
                            if (pf.gMin > pf.gMax) pf.gMin = pf.gMax;
                            if (remGMax >= sb)
                                remGMin = sb;
                            else
                            {
                                remGMin = 0u;
                                remGMax = 0u;
                            }
                            pf.t1CutReason = "boundary-cut-split";
                            ++s_rdCutPub;
                            ++s_rdCutSplitPubs;
                            startB = endB;
                            startV = endV;
                        }
                        // Re-partition s_rdKickRecs cleanly across emitted split frames by serial intervals [prevSb, sb)
                        if (!s_rdKickRecs.empty())
                        {
                            const size_t emitted = pubFrameCount;
                            for (size_t fi = 0u; fi < emitted; ++fi)
                                s_pubFrames[fi].kickRecs.clear();
                            static std::vector<RdKickRec> s_keptKicks;
                            s_keptKicks.clear();
                            const uint32_t lastSb = s_qualBounds.back().second;
                            for (const RdKickRec &kr : s_rdKickRecs)
                            {
                                if (kr.serial >= lastSb)
                                {
                                    s_keptKicks.push_back(kr);
                                    continue;
                                }
                                for (size_t bi = 0u; bi < nQualBounds && bi < emitted; ++bi)
                                {
                                    if (kr.serial < s_qualBounds[bi].second)
                                    {
                                        s_pubFrames[bi].kickRecs.push_back(kr);
                                        break;
                                    }
                                }
                            }
                            s_rdKickRecs.swap(s_keptKicks);
                            if (s_rdKickRecs.empty())
                                s_rdLastKickRecSerial = 0u;
                        }
                        if (s_rdSplit2dMergeOn && pubFrameCount > 1u) // FIX-BLK2
                        { // FIX-BLK2
                            auto segHasMain3D = [&](const RdPubFrameData &pf) -> bool { // FIX-BLK2
                                const bool hasDisp = ps2xRdHasDisplayFbp(); // FIX-BLK2
                                for (const RdKickRec &rec : pf.kickRecs) // FIX-BLK2
                                { // FIX-BLK2
                                    if (hasDisp && !ps2xRdIsDisplayFbp(rec.fbp)) // FIX-BLK2
                                        continue; // FIX-BLK2
                                    if (!rdScissorQualifies(rec.scW, rec.scH)) // FIX-BLK2
                                        continue; // FIX-BLK2
                                    return true; // FIX-BLK2
                                } // FIX-BLK2
                                return false; // FIX-BLK2
                            }; // FIX-BLK2
                            size_t firstMain = pubFrameCount; // FIX-BLK2
                            for (size_t fi = 0u; fi < pubFrameCount; ++fi) // FIX-BLK2
                            { // FIX-BLK2
                                if (segHasMain3D(s_pubFrames[fi])) // FIX-BLK2
                                { // FIX-BLK2
                                    firstMain = fi; // FIX-BLK2
                                    break; // FIX-BLK2
                                } // FIX-BLK2
                            } // FIX-BLK2
                            if (firstMain < pubFrameCount) // FIX-BLK2
                            { // FIX-BLK2
                                auto mergeSegs = [](RdPubFrameData &dst, RdPubFrameData &src, bool prepend) { // FIX-BLK2
                                    const size_t dstOldB = dst.batches.size(); // FIX-BLK2
                                    const size_t srcOldB = src.batches.size(); // FIX-BLK2
                                    const bool anyFba = !dst.fba.empty() || !src.fba.empty(); // FIX-BLK2
                                    const bool anyCutSeq = !dst.cutSeqRecs.empty() || !src.cutSeqRecs.empty(); // FIX-BLK2
                                    if (anyFba) // FIX-BLK2
                                    { // FIX-BLK2
                                        if (dst.fba.size() < dstOldB) dst.fba.resize(dstOldB, 0u); // FIX-BLK2
                                        if (src.fba.size() < srcOldB) src.fba.resize(srcOldB, 0u); // FIX-BLK2
                                    } // FIX-BLK2
                                    if (anyCutSeq) // FIX-BLK2
                                    { // FIX-BLK2
                                        if (dst.cutSeqRecs.size() < dstOldB) dst.cutSeqRecs.resize(dstOldB); // FIX-BLK2
                                        if (src.cutSeqRecs.size() < srcOldB) src.cutSeqRecs.resize(srcOldB); // FIX-BLK2
                                    } // FIX-BLK2
                                    if (prepend) // FIX-BLK2
                                    { // FIX-BLK2
                                        const uint32_t vOff = static_cast<uint32_t>(src.verts.size()); // FIX-BLK2
                                        for (Rd2DBatch &b : dst.batches) // FIX-BLK2
                                            b.first += vOff; // FIX-BLK2
                                        src.verts.insert(src.verts.end(), dst.verts.begin(), dst.verts.end()); // FIX-BLK2
                                        dst.verts.swap(src.verts); // FIX-BLK2
                                        src.batches.insert(src.batches.end(), dst.batches.begin(), dst.batches.end()); // FIX-BLK2
                                        dst.batches.swap(src.batches); // FIX-BLK2
                                        if (anyFba) // FIX-BLK2
                                        { // FIX-BLK2
                                            src.fba.insert(src.fba.end(), dst.fba.begin(), dst.fba.end()); // FIX-BLK2
                                            dst.fba.swap(src.fba); // FIX-BLK2
                                        } // FIX-BLK2
                                        if (anyCutSeq) // FIX-BLK2
                                        { // FIX-BLK2
                                            src.cutSeqRecs.insert(src.cutSeqRecs.end(), dst.cutSeqRecs.begin(), dst.cutSeqRecs.end()); // FIX-BLK2
                                            dst.cutSeqRecs.swap(src.cutSeqRecs); // FIX-BLK2
                                        } // FIX-BLK2
                                        src.kickRecs.insert(src.kickRecs.end(), dst.kickRecs.begin(), dst.kickRecs.end()); // FIX-BLK2
                                        dst.kickRecs.swap(src.kickRecs); // FIX-BLK2
                                    } // FIX-BLK2
                                    else // FIX-BLK2
                                    { // FIX-BLK2
                                        const uint32_t vOff = static_cast<uint32_t>(dst.verts.size()); // FIX-BLK2
                                        dst.verts.insert(dst.verts.end(), src.verts.begin(), src.verts.end()); // FIX-BLK2
                                        dst.batches.reserve(dstOldB + srcOldB); // FIX-BLK2
                                        for (Rd2DBatch b : src.batches) // FIX-BLK2
                                        { // FIX-BLK2
                                            b.first += vOff; // FIX-BLK2
                                            dst.batches.push_back(b); // FIX-BLK2
                                        } // FIX-BLK2
                                        if (anyFba) // FIX-BLK2
                                            dst.fba.insert(dst.fba.end(), src.fba.begin(), src.fba.end()); // FIX-BLK2
                                        if (anyCutSeq) // FIX-BLK2
                                            dst.cutSeqRecs.insert(dst.cutSeqRecs.end(), src.cutSeqRecs.begin(), src.cutSeqRecs.end()); // FIX-BLK2
                                        dst.kickRecs.insert(dst.kickRecs.end(), src.kickRecs.begin(), src.kickRecs.end()); // FIX-BLK2
                                    } // FIX-BLK2
                                    dst.rtSk += src.rtSk; // FIX-BLK2
                                    dst.plSk += src.plSk; // FIX-BLK2
                                    if (src.gMax > 0u || src.gMin > 0u) // FIX-BLK2
                                    { // FIX-BLK2
                                        if (dst.gMax == 0u && dst.gMin == 0u) // FIX-BLK2
                                        { // FIX-BLK2
                                            dst.gMin = src.gMin; // FIX-BLK2
                                            dst.gMax = src.gMax; // FIX-BLK2
                                        } // FIX-BLK2
                                        else // FIX-BLK2
                                        { // FIX-BLK2
                                            dst.gMin = std::min(dst.gMin, src.gMin); // FIX-BLK2
                                            dst.gMax = std::max(dst.gMax, src.gMax); // FIX-BLK2
                                        } // FIX-BLK2
                                    } // FIX-BLK2
                                }; // FIX-BLK2
                                uint32_t mergedCount = 0u; // FIX-BLK2
                                if (firstMain > 0u) // FIX-BLK2
                                { // FIX-BLK2
                                    for (size_t fi = firstMain; fi > 0u; --fi) // FIX-BLK2
                                    { // FIX-BLK2
                                        mergeSegs(s_pubFrames[firstMain], s_pubFrames[fi - 1u], true); // FIX-BLK2
                                        ++mergedCount; // FIX-BLK2
                                    } // FIX-BLK2
                                } // FIX-BLK2
                                if (firstMain != 0u) // FIX-BLK2
                                    s_pubFrames[0u] = std::move(s_pubFrames[firstMain]); // FIX-BLK2
                                size_t writeIdx = 1u; // FIX-BLK2
                                for (size_t fi = firstMain + 1u; fi < pubFrameCount; ++fi) // FIX-BLK2
                                { // FIX-BLK2
                                    if (segHasMain3D(s_pubFrames[fi])) // FIX-BLK2
                                    { // FIX-BLK2
                                        if (writeIdx != fi) // FIX-BLK2
                                            s_pubFrames[writeIdx] = std::move(s_pubFrames[fi]); // FIX-BLK2
                                        ++writeIdx; // FIX-BLK2
                                    } // FIX-BLK2
                                    else // FIX-BLK2
                                    { // FIX-BLK2
                                        mergeSegs(s_pubFrames[writeIdx - 1u], s_pubFrames[fi], false); // FIX-BLK2
                                        ++mergedCount; // FIX-BLK2
                                    } // FIX-BLK2
                                } // FIX-BLK2
                                pubFrameCount = writeIdx; // FIX-BLK2
                                s_rdCutBlkMerged += mergedCount; // FIX-BLK2
                                if (s_rdCutPub >= mergedCount) s_rdCutPub -= mergedCount; // FIX-BLK2
                                if (s_rdCutSplitPubs >= mergedCount) s_rdCutSplitPubs -= mergedCount; // FIX-BLK2
                            } // FIX-BLK2
                        } // FIX-BLK2
                        // Keep tail [startB .. totalBatches) for the next flip
                        const size_t keptVertCnt = (totalVerts > startV) ? (totalVerts - startV) : 0u;
                        if (keptVertCnt > 0u && startV > 0u)
                            std::memmove(s_rd2dVerts.data(), s_rd2dVerts.data() + startV, keptVertCnt * sizeof(RdVert));
                        s_rd2dVerts.resize(keptVertCnt);
                        const size_t keptBatchCnt = (totalBatches > startB) ? (totalBatches - startB) : 0u;
                        if (keptBatchCnt > 0u)
                        {
                            for (size_t i = 0u; i < keptBatchCnt; ++i)
                            {
                                Rd2DBatch b = s_rd2dBatches[startB + i];
                                b.first -= static_cast<uint32_t>(startV);
                                s_rd2dBatches[i] = b;
                            }
                        }
                        s_rd2dBatches.resize(keptBatchCnt);
                        if (keptBatchCnt > 0u && hasFba)
                        {
                            for (size_t i = 0u; i < keptBatchCnt; ++i)
                                s_rd2dFba[i] = s_rd2dFba[startB + i];
                            s_rd2dFba.resize(keptBatchCnt);
                        }
                        else
                        {
                            s_rd2dFba.clear();
                        }
                        if (keptBatchCnt > 0u && hasCutSeq)
                        {
                            for (size_t i = 0u; i < keptBatchCnt; ++i)
                                s_rdCutSeqRecs[i] = s_rdCutSeqRecs[startB + i];
                            s_rdCutSeqRecs.resize(keptBatchCnt);
                        }
                        else
                        {
                            s_rdCutSeqRecs.clear();
                        }
                        s_rdBoundaries.clear();
                        s_rdLastCopyBIdx = 0xFFFFFFFFu;
                        s_rdCopyArmed = false;
                        s_rdBoundaries.push_back({0u, s_qualBounds.back().second});
                        s_rd2dRtSkipped = 0u;
                        s_rd2dPointLineSkipped = 0u;
                        s_rd2dGMin = remGMin;
                        s_rd2dGMax = remGMax;
                    }
                    else
                    {
                        s_rdNoCutStreak = 0u; // FIX-PA1b
                        t1CutReason = "boundary-cut"; // PROBE-T1
                        const uint32_t kb = s_rdBoundaries.back().first;
                        const uint32_t sb = s_rdBoundaries.back().second;
                        s_rdCutHoldStreak = 0u;
                        ++s_rdCutPub;
                        s_rdRejSinceLastPub = 0u; // PROBE-CUT1
                        const size_t splitVert = (kb < s_rd2dBatches.size()) ? static_cast<size_t>(s_rd2dBatches[kb].first) : s_rd2dVerts.size();
                        // FEAT-RD55: swap buffers and copy only the kept tail back (avoids double-copying the published prefix)
                        s_pubVerts.swap(s_rd2dVerts);
                        const size_t keptVertCnt = s_pubVerts.size() - splitVert;
                        if (keptVertCnt > 0u)
                        {
                            s_rd2dVerts.resize(keptVertCnt);
                            std::memcpy(s_rd2dVerts.data(), s_pubVerts.data() + splitVert, keptVertCnt * sizeof(RdVert));
                        }
                        s_pubVerts.resize(splitVert);

                        s_pubBatches.swap(s_rd2dBatches);
                        const size_t keptBatchCnt = s_pubBatches.size() - kb;
                        if (keptBatchCnt > 0u)
                        {
                            s_rd2dBatches.resize(keptBatchCnt);
                            for (size_t i = 0u; i < keptBatchCnt; ++i)
                            {
                                Rd2DBatch b = s_pubBatches[kb + i];
                                b.first -= static_cast<uint32_t>(splitVert);
                                s_rd2dBatches[i] = b;
                            }
                        }
                        s_pubBatches.resize(kb);
                        s_pubFba.swap(s_rd2dFba); // PROBE-RD78D
                        if (keptBatchCnt > 0u && s_pubFba.size() >= kb + keptBatchCnt) // PROBE-RD78D
                        {
                            s_rd2dFba.resize(keptBatchCnt);
                            for (size_t i = 0u; i < keptBatchCnt; ++i)
                                s_rd2dFba[i] = s_pubFba[kb + i];
                        }
                        else
                            s_rd2dFba.clear();
                        if (s_pubFba.size() > kb) s_pubFba.resize(kb); // PROBE-RD78D
                        s_pubCutSeqRecs.swap(s_rdCutSeqRecs); // PROBE-PA1c
                        if (keptBatchCnt > 0u && s_pubCutSeqRecs.size() >= kb + keptBatchCnt)
                        {
                            s_rdCutSeqRecs.resize(keptBatchCnt);
                            for (size_t i = 0u; i < keptBatchCnt; ++i)
                                s_rdCutSeqRecs[i] = s_pubCutSeqRecs[kb + i];
                        }
                        else
                            s_rdCutSeqRecs.clear();
                        if (s_pubCutSeqRecs.size() > kb) s_pubCutSeqRecs.resize(kb);

                        s_pubKickRecs.swap(s_rdKickRecs);
                        s_rdKickRecs.clear();
                        size_t pubKickCnt = 0u;
                        for (size_t i = 0u; i < s_pubKickRecs.size(); ++i)
                        {
                            if (s_pubKickRecs[i].serial < sb)
                                s_pubKickRecs[pubKickCnt++] = s_pubKickRecs[i];
                            else
                                s_rdKickRecs.push_back(s_pubKickRecs[i]);
                        }
                        s_pubKickRecs.resize(pubKickCnt);
                        if (s_rdKickRecs.empty())
                            s_rdLastKickRecSerial = 0u;

                        s_rdBoundaries.clear();
                        s_rdLastCopyBIdx = 0xFFFFFFFFu; // FIX-CUT2E
                        s_rdCopyArmed = false; // FIX-CUT3
                        s_rdBoundaries.push_back({0u, sb});

                        rtSk = s_rd2dRtSkipped;
                        plSk = s_rd2dPointLineSkipped;
                        s_rd2dRtSkipped = 0u;
                        s_rd2dPointLineSkipped = 0u;
                        gMin = s_rd2dGMin;
                        gMax = (sb > 0u && s_rd2dGMax >= sb) ? (sb - 1u) : s_rd2dGMax;
                        if (gMin > gMax) gMin = gMax;
                        if (s_rd2dGMax >= sb)
                            s_rd2dGMin = sb;
                        else
                        {
                            s_rd2dGMin = 0u;
                            s_rd2dGMax = 0u;
                        }
                        pushSinglePubFrame(t1CutReason, rtSk, plSk, gMin, gMax); // FIX-T91
                    }
                }
                else
                {
                    s_rdBoundaries.clear();
                    s_rdLastCopyBIdx = 0xFFFFFFFFu; // FIX-CUT2E
                    s_rdCopyArmed = false; // FIX-CUT3
                    s_pubVerts.swap(s_rd2dVerts);
                    s_pubBatches.swap(s_rd2dBatches);
                    s_pubFba.swap(s_rd2dFba); // PROBE-RD78D
                    s_pubCutSeqRecs.swap(s_rdCutSeqRecs); // PROBE-PA1c
                    s_pubKickRecs.swap(s_rdKickRecs); // FEAT-RD33
                    s_rdLastKickRecSerial = 0u;       // FEAT-RD33
                    rtSk = s_rd2dRtSkipped;
                    plSk = s_rd2dPointLineSkipped;
                    gMin = s_rd2dGMin; // FEAT-RD13
                    gMax = s_rd2dGMax; // FEAT-RD13
                    s_rd2dRtSkipped = 0u;
                    s_rd2dPointLineSkipped = 0u;
                    s_rd2dGMin = 0u; // FEAT-RD13
                    s_rd2dGMax = 0u; // FEAT-RD13
                    pushSinglePubFrame(t1CutReason, rtSk, plSk, gMin, gMax); // FIX-T91
                }
            }
            uint32_t keptAtFlip = 0u;
            uint32_t droppedAtFlip = 0u;
            if (!skipPublishHold) // FEAT-RD54
            for (size_t pubIdx = 0u; pubIdx < pubFrameCount; ++pubIdx) // FIX-T91
            {
                RdPubFrameData &curPf = s_pubFrames[pubIdx];
                s_pubVerts.swap(curPf.verts);
                s_pubBatches.swap(curPf.batches);
                s_pubFba.swap(curPf.fba);
                s_pubCutSeqRecs.swap(curPf.cutSeqRecs);
                s_pubKickRecs.swap(curPf.kickRecs);
                rtSk = curPf.rtSk;
                plSk = curPf.plSk;
                gMin = curPf.gMin;
                gMax = curPf.gMax;
                t1CutReason = curPf.t1CutReason;
            // FEAT-RD33: pick main pass of THIS frame = (display FBP, XYOFFSET) with most draws
            s_pubSerials.clear();
            s_pubRanges.clear();
            if (!s_pubKickRecs.empty())
            {
                const bool hasDisp = ps2xRdHasDisplayFbp();
                struct PassCnt { uint64_t key; uint32_t count; };
                static std::vector<PassCnt> s_pubPassCounts; // FEAT-RD55: reuse static vectors
                static std::vector<std::pair<uint32_t, uint32_t>> s_pubKickPassSerials; // FEAT-RD55: (passIdx, serial)
                s_pubPassCounts.clear();
                s_pubKickPassSerials.clear();
                s_pubKickPassSerials.reserve(s_pubKickRecs.size());
                for (const RdKickRec &rec : s_pubKickRecs)
                {
                    if (hasDisp && !ps2xRdIsDisplayFbp(rec.fbp))
                        continue;
                    if (!rdScissorQualifies(rec.scW, rec.scH)) // FEAT-RD33b
                        continue;
                    const uint64_t k = rdPassKey(rec.fbp, rec.xyoff & 0xFFFFull, (rec.xyoff >> 32) & 0xFFFFull);
                    uint32_t passIdx = UINT32_MAX;
                    for (uint32_t p = 0u; p < static_cast<uint32_t>(s_pubPassCounts.size()); ++p)
                    {
                        if (s_pubPassCounts[p].key == k)
                        {
                            ++s_pubPassCounts[p].count;
                            passIdx = p;
                            break;
                        }
                    }
                    if (passIdx == UINT32_MAX)
                    {
                        passIdx = static_cast<uint32_t>(s_pubPassCounts.size());
                        s_pubPassCounts.push_back({k, 1u});
                    }
                    s_pubKickPassSerials.push_back({passIdx, rec.serial});
                }
                uint32_t bestIdx = 0u;
                uint32_t bestCnt = 0u;
                for (uint32_t p = 0u; p < static_cast<uint32_t>(s_pubPassCounts.size()); ++p)
                {
                    if (s_pubPassCounts[p].count > bestCnt)
                    {
                        bestCnt = s_pubPassCounts[p].count;
                        bestIdx = p;
                    }
                }
                if (bestCnt > 0u)
                {
                    s_pubSerials.reserve(bestCnt);
                    for (const auto &ps : s_pubKickPassSerials)
                    {
                        if (ps.first == bestIdx)
                            s_pubSerials.push_back(ps.second);
                    }
                    std::sort(s_pubSerials.begin(), s_pubSerials.end());
                    s_pubSerials.erase(std::unique(s_pubSerials.begin(), s_pubSerials.end()), s_pubSerials.end());
                    for (uint32_t s : s_pubSerials)
                    {
                        if (s_pubRanges.empty() || s > s_pubRanges.back() + 1u)
                        {
                            s_pubRanges.push_back(s);
                            s_pubRanges.push_back(s);
                        }
                        else
                        {
                            s_pubRanges.back() = s;
                        }
                    }
                }
                s_pubKickRecs.clear();
            }
            // PROBE-E8f: count published frames, frames with numMainRanges==0, and total main serials
            static const bool s_e8fPubLog = []{
                const char *e = std::getenv("PS2X_RD_PASSLOG");
                return e && e[0] == '1';
            }();
            if (s_e8fPubLog)
            {
                static uint32_t s_e8fPubFrames = 0u;
                static uint32_t s_e8fPubNoMain = 0u;
                static uint32_t s_e8fPubMainSerials = 0u;
                static auto s_e8fPubLast = std::chrono::steady_clock::now();

                ++s_e8fPubFrames;
                const size_t numRanges = s_pubRanges.size() / 2u;
                if (numRanges == 0u)
                    ++s_e8fPubNoMain;
                for (size_t ri = 0; ri < numRanges; ++ri)
                    s_e8fPubMainSerials += (s_pubRanges[ri * 2u + 1u] - s_pubRanges[ri * 2u] + 1u);

                const auto now = std::chrono::steady_clock::now();
                if (now - s_e8fPubLast >= std::chrono::seconds(1))
                {
                    ps2xSafeLog("[e8f-pub] frames=%u noMain=%u mainSerials=%u\n",
                                s_e8fPubFrames, s_e8fPubNoMain, s_e8fPubMainSerials);
                    s_e8fPubFrames = 0u;
                    s_e8fPubNoMain = 0u;
                    s_e8fPubMainSerials = 0u;
                    s_e8fPubLast = now;
                }
            }
            const uint32_t filterFbp = (frameHasGeom && frameGeomFbp != 0xFFFFFFFFu) ? frameGeomFbp : ((displayFbp != 0xFFFFFFFFu) ? displayFbp : s_rdMainFbp); // FEAT-RD18b
            // PROBE-RD57: 2D batch filter logging & keep-all test switch
            static const bool s_rd2dLog = []() { const char *e = std::getenv("PS2X_RD_2DLOG"); return e && e[0] == '1'; }();
            static const bool s_rd2dKeepAll = []() { const char *e = std::getenv("PS2X_RD_2DKEEPALL"); return e && e[0] == '1'; }();
            static const bool s_rd2dKeepSmall = []() { const char *e = std::getenv("PS2X_RD_2DKEEPSMALL"); return e && e[0] == '1'; }(); // FIX-RD58
            static const bool s_rd2dFeedback = []() { extern void ps2xLoadConfig(); ps2xLoadConfig(); const char *e = std::getenv("PS2X_RD_2DFEEDBACK"); return e && e[0] == '1'; }(); // FIX-RD61 // FIX-CFG2
            static uint32_t s_rd2dLogPrints = 0u;
            static std::chrono::steady_clock::time_point s_rd2dLogLast{};
            bool do2dLog = false;
            std::chrono::steady_clock::time_point logNow{};
            if (s_rd2dLog && s_rd2dLogPrints < 6u)
            {
                logNow = std::chrono::steady_clock::now();
                if (s_rd2dLogPrints == 0u || std::chrono::duration_cast<std::chrono::milliseconds>(logNow - s_rd2dLogLast).count() >= 2000)
                    do2dLog = true;
            }
            struct Rd2dLogRow
            {
                bool kept;
                size_t idx;
                uint32_t fbp;
                uint32_t count;
                float x0, y0, x1, y1;
                int tex;
                int abe;
                uint32_t afterSerial;
            };
            std::vector<Rd2dLogRow> logRows;
            if (do2dLog)
                logRows.reserve(39u);

            auto computeBatchBbox = [&](const Rd2DBatch &batch, float &x0, float &y0, float &x1, float &y1) -> bool
            {
                if (batch.count == 0u || static_cast<size_t>(batch.first) >= s_pubVerts.size())
                    return false;
                x0 = x1 = s_pubVerts[batch.first].pos[0];
                y0 = y1 = s_pubVerts[batch.first].pos[1];
                const size_t vEnd = std::min(s_pubVerts.size(), static_cast<size_t>(batch.first) + static_cast<size_t>(batch.count));
                for (size_t vi = static_cast<size_t>(batch.first) + 1u; vi < vEnd; ++vi)
                {
                    x0 = std::min(x0, s_pubVerts[vi].pos[0]);
                    x1 = std::max(x1, s_pubVerts[vi].pos[0]);
                    y0 = std::min(y0, s_pubVerts[vi].pos[1]);
                    y1 = std::max(y1, s_pubVerts[vi].pos[1]);
                }
                return true;
            };

            static std::vector<uint32_t> s_copySrcFbps; // FIX-RD61
            s_copySrcFbps.clear();
            if (s_rd2dFeedback && filterFbp != 0xFFFFFFFFu) // FIX-RD61
            {
                constexpr float kCopyMinArea = 0.9f * 512.0f * 448.0f;
                for (const Rd2DBatch &cb : s_pubBatches)
                {
                    const uint32_t cbFbp = static_cast<uint32_t>(cb.frame & 0x1FFull);
                    const int cTex = static_cast<int>((cb.prim >> 4) & 1ull);
                    if (cbFbp != filterFbp || cTex != 1)
                        continue;
                    float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
                    if (!computeBatchBbox(cb, x0, y0, x1, y1))
                        continue;
                    const float area = (x1 > x0 && y1 > y0) ? ((x1 - x0) * (y1 - y0)) : 0.0f;
                    if (area < kCopyMinArea)
                        continue;
                    const uint32_t tbp0 = static_cast<uint32_t>(cb.tex0 & 0x3FFFull);
                    if ((tbp0 % 32u) == 0u)
                    {
                        const uint32_t srcFbp = tbp0 / 32u;
                        if (srcFbp != filterFbp &&
                            std::find(s_copySrcFbps.begin(), s_copySrcFbps.end(), srcFbp) == s_copySrcFbps.end())
                        {
                            s_copySrcFbps.push_back(srcFbp);
                        }
                    }
                }
            }

            size_t keptVerts = 0u;
            size_t keptBatches = 0u;
            const bool rd78LogFrame = s_rd78TrLogOn && s_rd78FramesLeft > 0u && s_rd78LinesTotal < 500u; // PROBE-RD78
            static uint32_t s_rd78cLinesTotal = 0u; // PROBE-RD78C
            const bool rd78cFrame = (s_rd78TrLogMode == 2) && (s_rd78cLinesTotal < 600u); // PROBE-RD78C // PROBE-RD78D
            struct Rd78cSig // PROBE-RD78C
            {
                uint32_t fbp;
                uint8_t whyId;
                uint8_t tme;
                uint8_t abe;
                uint32_t alphaLo;
                uint8_t fix;
                uint32_t tbp0;
                uint8_t psm;
                uint8_t tw;
                uint8_t th;
                uint8_t prim;
                uint8_t nBucket;
                uint8_t areaBucket;
                uint32_t fbmsk; // PROBE-RD78D
                uint64_t test;  // PROBE-RD78D
                uint8_t fba;    // PROBE-RD78D
                uint8_t zmsk;   // PROBE-RD78D
                uint8_t fpsm;   // PROBE-RD78D
                uint32_t zbp;   // PROBE-RD78D
                bool operator==(const Rd78cSig &o) const
                {
                    return fbp == o.fbp && whyId == o.whyId && tme == o.tme && abe == o.abe &&
                           alphaLo == o.alphaLo && fix == o.fix && tbp0 == o.tbp0 && psm == o.psm &&
                           tw == o.tw && th == o.th && prim == o.prim && nBucket == o.nBucket &&
                           areaBucket == o.areaBucket &&
                           fbmsk == o.fbmsk && test == o.test && fba == o.fba &&
                           zmsk == o.zmsk && fpsm == o.fpsm && zbp == o.zbp; // PROBE-RD78D
                }
            };
            struct Rd78cSigHash // PROBE-RD78C
            {
                size_t operator()(const Rd78cSig &s) const
                {
                    uint64_t h = 14695981039346656037ull;
                    auto mix = [&](uint64_t v) { h ^= v; h *= 1099511628211ull; };
                    mix(s.fbp); mix(s.whyId); mix(s.tme); mix(s.abe);
                    mix(s.alphaLo); mix(s.fix); mix(s.tbp0); mix(s.psm);
                    mix(s.tw); mix(s.th); mix(s.prim); mix(s.nBucket); mix(s.areaBucket);
                    mix(s.fbmsk); mix(s.test); mix(s.fba); mix(s.zmsk); mix(s.fpsm); mix(s.zbp); // PROBE-RD78D
                    return static_cast<size_t>(h);
                }
            };
            static std::unordered_map<Rd78cSig, uint8_t, Rd78cSigHash> s_rd78cSeen; // PROBE-RD78C
            auto rd78cWhyId = [](const char *w) -> uint8_t { // PROBE-RD78C
                if (std::strcmp(w, "kept-all") == 0) return 0u;
                if (std::strcmp(w, "kept-main") == 0) return 1u;
                if (std::strcmp(w, "kept-feedback") == 0) return 2u;
                if (std::strcmp(w, "kept-small") == 0) return 3u;
                if (std::strcmp(w, "dropped-feedback") == 0) return 4u;
                if (std::strcmp(w, "dropped-offscreen-fbp") == 0) return 5u;
                if (std::strcmp(w, "dropped-other") == 0) return 6u;
                if (std::strcmp(w, "kept-3d") == 0) return 7u;
                if (std::strcmp(w, "dropped-3d") == 0) return 8u;
                return 9u;
            };
            auto rd78cLogSig = [&](uint32_t fbp, int kept, const char *why, int tme, int abe,
                                   uint64_t alpha, uint32_t tbp0, uint8_t psm, uint32_t tw, uint32_t th,
                                   uint32_t prim, uint32_t n, int x0, int y0, int x1, int y1, float area,
                                   int fb, uint32_t fbmsk, int fba, uint64_t test,
                                   int zmsk, uint32_t fpsm, uint32_t zbp,
                                   uint32_t rgba0, uint32_t rgba1, uint32_t rgba2,
                                   const float *vx, const float *vy,
                                   const float *vu, const float *vv, uint32_t vcnt) // PROBE-RD78C // PROBE-RD78D
            {
                if (s_rd78cLinesTotal >= 600u) // PROBE-RD78D
                    return;
                const uint8_t nBkt = (n <= 6u) ? 0u : ((n <= 24u) ? 1u : ((n <= 100u) ? 2u : 3u));
                const float pct = (area / (640.0f * 448.0f)) * 100.0f;
                const uint8_t aBkt = static_cast<uint8_t>(std::min(10, std::max(0, static_cast<int>(pct / 10.0f))));
                const uint8_t fix = static_cast<uint8_t>((alpha >> 32) & 0xFFull);
                const Rd78cSig sig{
                    fbp, rd78cWhyId(why), static_cast<uint8_t>(tme), static_cast<uint8_t>(abe),
                    static_cast<uint32_t>(alpha & 0xFFFFFFFFull), fix, tbp0, psm,
                    static_cast<uint8_t>(tw), static_cast<uint8_t>(th), static_cast<uint8_t>(prim),
                    nBkt, aBkt,
                    fbmsk, test, static_cast<uint8_t>(fba & 1), static_cast<uint8_t>(zmsk & 1),
                    static_cast<uint8_t>(fpsm & 0x3Fu), zbp // PROBE-RD78D
                };
                if (s_rd78cSeen.find(sig) != s_rd78cSeen.end())
                    return;
                s_rd78cSeen.emplace(sig, 1u);
                ++s_rd78cLinesTotal;
                const int date = static_cast<int>((test >> 14) & 1ull); // PROBE-RD78D
                const int datm = static_cast<int>((test >> 15) & 1ull); // PROBE-RD78D
                const int atst = static_cast<int>((test >> 1) & 7ull);  // PROBE-RD78D
                const unsigned aref = static_cast<unsigned>((test >> 4) & 0xFFull); // PROBE-RD78D
                const int afail = static_cast<int>((test >> 12) & 3ull); // PROBE-RD78D
                const int ztest = static_cast<int>((test >> 16) & 1ull); // PROBE-RD78D
                const float x0v = (vcnt > 0u) ? vx[0] : 0.0f, y0v = (vcnt > 0u) ? vy[0] : 0.0f, u0v = (vcnt > 0u) ? vu[0] : 0.0f, v0v = (vcnt > 0u) ? vv[0] : 0.0f;
                const float x1v = (vcnt > 1u) ? vx[1] : 0.0f, y1v = (vcnt > 1u) ? vy[1] : 0.0f, u1v = (vcnt > 1u) ? vu[1] : 0.0f, v1v = (vcnt > 1u) ? vv[1] : 0.0f;
                const float x2v = (vcnt > 2u) ? vx[2] : 0.0f, y2v = (vcnt > 2u) ? vy[2] : 0.0f, u2v = (vcnt > 2u) ? vu[2] : 0.0f, v2v = (vcnt > 2u) ? vv[2] : 0.0f;
                ps2xSafeLog("[rd78c] g=%u disp=%x geom=%x fbp=%x kept=%d why=%s tme=%d abe=%d alpha=%016llx fix=%02x tbp0=%x psm=%u %ux%u prim=%u n=%u bbox=%d,%d-%d,%d fb=%d fbmsk=%08x fba=%d test=%016llx date=%d datm=%d atst=%d aref=%02x afail=%d zmsk=%d fpsm=%u zbp=%x ztest=%d rgba0=%08x rgba1=%08x rgba2=%08x v0=(%.1f,%.1f,%.1f,%.1f) v1=(%.1f,%.1f,%.1f,%.1f) v2=(%.1f,%.1f,%.1f,%.1f)\n",
                            static_cast<unsigned>(g_hostPresentSeq.load(std::memory_order_relaxed)),
                            displayFbp, frameGeomFbp, fbp, kept, why, tme, abe,
                            static_cast<unsigned long long>(alpha), static_cast<unsigned>(fix),
                            tbp0, static_cast<unsigned>(psm), tw, th, prim, n,
                            x0, y0, x1, y1, fb,
                            fbmsk, fba, static_cast<unsigned long long>(test),
                            date, datm, atst, aref, afail, zmsk, fpsm, zbp, ztest,
                            rgba0, rgba1, rgba2,
                            x0v, y0v, u0v, v0v, x1v, y1v, u1v, v1v, x2v, y2v, u2v, v2v); // PROBE-RD78D
            };
            uint32_t rd78FrameLines = 0u; // PROBE-RD78
            uint32_t rd78FbFirst[5]{}; // PROBE-RD78
            uint32_t rd78FbLast[5]{}; // PROBE-RD78
            const uint32_t rd78FbCnt = (rd78LogFrame || rd78cFrame || rd80FbTexOn()) ? ps2xRdFbPageRanges(rd78FbFirst, rd78FbLast) : 0u; // PROBE-RD78 // PROBE-RD78C // FIX-RD80
            float rd80DisplayBlend = 1.0f; // FIX-RD80
            struct Rd78BatchRec // PROBE-RD78B
            {
                uint32_t fbp;
                bool keepBatch;
                const char *why;
                int tex, abe;
                uint64_t alpha;
                uint32_t tbp0;
                uint8_t psm;
                uint32_t tw, th, prim, count;
                int x0, y0, x1, y1;
                uint32_t rgba0;
                int isFb, zte, ztst;
                uint32_t cnt;
                uint32_t vtxCnt;
                float vx[4], vy[4], vu[4], vv[4];
            };
            std::vector<Rd78BatchRec> rd78BatchRecs; // PROBE-RD78B
            if (rd78LogFrame) // PROBE-RD78B
            {
                ps2xSafeLog("[rd78] disp=%x geom=%x filt=%x frameHasGeom=%d dispfb1=%016llx dispfb2=%016llx pmode=%016llx\n",
                            displayFbp, frameGeomFbp, filterFbp, frameHasGeom ? 1 : 0,
                            static_cast<unsigned long long>(request.dispfb1),
                            static_cast<unsigned long long>(request.dispfb2),
                            static_cast<unsigned long long>(request.pmode));
                ++s_rd78LinesTotal;
            }
            for (size_t i = 0u; i < s_pubBatches.size(); ++i)
            {
                Rd2DBatch b = s_pubBatches[i];
                const uint32_t bFbp = static_cast<uint32_t>(b.frame & 0x1FFull);
                const int tex = static_cast<int>((b.prim >> 4) & 1ull);
                const int abe = static_cast<int>((b.prim >> 6) & 1ull);
                const char *rd78Why = "dropped-other"; // PROBE-RD78
                bool keepBatch = false;
                if (s_rd2dKeepAll) // PROBE-RD57
                {
                    keepBatch = true;
                    rd78Why = "kept-all"; // PROBE-RD78
                }
                else if (filterFbp != 0xFFFFFFFFu && bFbp == filterFbp)
                {
                    keepBatch = true;
                    rd78Why = "kept-main"; // PROBE-RD78
                }
                if (!keepBatch && ((b.prim >> 56) & 1ull) != 0ull) // FIX-T199: always keep bar candidates
                {
                    keepBatch = true;
                    rd78Why = "kept-bar";
                }
                if (!keepBatch && s_rd2dFeedback && !s_copySrcFbps.empty() &&
                    (tex == 1 || abe == 1) &&
                    std::find(s_copySrcFbps.begin(), s_copySrcFbps.end(), bFbp) != s_copySrcFbps.end()) // FIX-RD61
                {
                    keepBatch = true;
                    rd78Why = "kept-feedback"; // PROBE-RD78
                }
                static const bool s_rdBarsFeOn = []() { const char *e = std::getenv("PS2X_RD_BARS"); return !e || e[0] != '0'; }(); // FIX-T199e
                const bool isBarCopyCandidate = s_rdBarsFeOn && (b.prim & 7ull) == 6ull && tex == 1; // FIX-T199e // FIX-T200
                const bool needBbox = rd78LogFrame || rd78cFrame || (do2dLog && logRows.size() < 39u) || (!keepBatch && s_rd2dKeepSmall && tex == 1) || isBarCopyCandidate; // FIX-RD58 // PROBE-RD78 // PROBE-RD78C // FIX-T199e
                float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
                if (needBbox)
                    computeBatchBbox(b, x0, y0, x1, y1);
                if (isBarCopyCandidate) // FIX-T199e // FIX-T200c: keep letterbox copy batch for rd bar detection, mark bit 57 so rd skips drawing copy
                {
                    const uint32_t tbp0 = static_cast<uint32_t>(b.tex0 & 0x3FFFull);
                    const uint32_t psm = static_cast<uint32_t>((b.tex0 >> 20) & 0x3Full);
                    if (psm == 0u && (tbp0 >> 5) != bFbp)
                    {
                        constexpr float fbW = 512.0f;
                        constexpr float fbH = 448.0f;
                        if (x0 <= 1.0f && x1 >= fbW - 1.0f &&
                            y0 >= 8.0f && y0 <= 96.0f && y1 <= fbH - 8.0f && y1 >= fbH - 96.0f)
                        {
                            b.prim |= (1ull << 57);
                            keepBatch = true;
                            rd78Why = "kept-bar-copy";
                        }
                    }
                }
                if (rd81SnapOn() && frameHasGeom && tex == 1 && b.count >= 3u &&
                    bFbp != displayFbp && bFbp != frameGeomFbp && bFbp != 0xFFFFFFFFu) // FIX-RD81 // FIX-RD81b
                {
                    const uint32_t dofPriv1 = ((request.pmode & 1ull) != 0ull) ? static_cast<uint32_t>(request.dispfb1 & 0x1FFull) : 0xFFFFFFFFu; // FIX-T196b
                    const uint32_t dofPriv2 = ((request.pmode & 2ull) != 0ull) ? static_cast<uint32_t>(request.dispfb2 & 0x1FFull) : 0xFFFFFFFFu; // FIX-T196b
                    const bool isDofSkipSnap = rdDofNativeOn() &&
                        ((rdClassifyDofBatch(b.prim, b.tex0, b.frame, b.alpha, b.test, displayFbp, dofPriv1, dofPriv2) != 0u) ||
                         rdIsDofSkipBatch(b.prim, b.tex0, b.frame, b.alpha, b.test, displayFbp, dofPriv1, dofPriv2)); // FIX-T196b
                    if (!isDofSkipSnap) // FIX-T196b: the game's own DoF composite is skipped, so its source needs no snapshot
                    {
                        const uint32_t tbp0 = static_cast<uint32_t>(b.tex0 & 0x3FFFull);
                        const uint32_t tbw = static_cast<uint32_t>((b.tex0 >> 14) & 0x3Full);
                        const uint8_t psm = static_cast<uint8_t>((b.tex0 >> 20) & 0x3Full);
                        const uint32_t tw = static_cast<uint32_t>((b.tex0 >> 26) & 0xFull);
                        const uint32_t th = static_cast<uint32_t>((b.tex0 >> 30) & 0xFull);
                        bool fbOverlap = false;
                        if (rd78FbCnt > 0u)
                        {
                            uint32_t tf = 0u, tl = 0u;
                            rtt0PageRange(tbp0, tbw, psm, 1u << std::min<uint32_t>(tw, 10u), 1u << std::min<uint32_t>(th, 10u), tf, tl);
                            for (uint32_t fi = 0u; fi < rd78FbCnt; ++fi)
                            {
                                if (tf <= rd78FbLast[fi] && tl >= rd78FbFirst[fi]) { fbOverlap = true; break; }
                            }
                        }
                        if (fbOverlap || ps2xRdIsFbFeedback(b.texSerial))
                        {
                            if (!needBbox)
                                computeBatchBbox(b, x0, y0, x1, y1);
                            const float bw = (x1 > x0) ? (x1 - x0) : 0.0f;
                            const float bh = (y1 > y0) ? (y1 - y0) : 0.0f;
                            if (bw * bh >= 2000.0f)
                            {
                                const int snapW = std::max(1, static_cast<int>(std::lround(bw)));
                                const int snapH = std::max(1, static_cast<int>(std::lround(bh)));
                                ps2xRdNoteSnapshot(bFbp, snapW, snapH);
                            }
                        }
                    }
                }
                if (!keepBatch && s_rd2dKeepSmall && tex == 1 && b.count > 0u) // FIX-RD58
                {
                    const float area = (x1 - x0) * (y1 - y0);
                    constexpr float kMaxSmallArea = 0.25f * 512.0f * 448.0f;
                    if (area <= kMaxSmallArea)
                    {
                        keepBatch = true;
                        rd78Why = "kept-small"; // PROBE-RD78
                    }
                }
                if (!keepBatch && rd80FbTexOn() && displayFbp != 0xFFFFFFFFu && bFbp == displayFbp &&
                    tex == 1 && abe == 1 && (b.alpha & 0xFFull) == 0x64ull) // FIX-RD80
                {
                    const uint32_t tbp0 = static_cast<uint32_t>(b.tex0 & 0x3FFFull);
                    const uint32_t tbw = static_cast<uint32_t>((b.tex0 >> 14) & 0x3Full);
                    const uint8_t psm = static_cast<uint8_t>((b.tex0 >> 20) & 0x3Full);
                    const uint32_t tw = static_cast<uint32_t>((b.tex0 >> 26) & 0xFull);
                    const uint32_t th = static_cast<uint32_t>((b.tex0 >> 30) & 0xFull);
                    bool fbOverlap = false;
                    if (rd78FbCnt > 0u)
                    {
                        uint32_t tf = 0u, tl = 0u;
                        rtt0PageRange(tbp0, tbw, psm, 1u << std::min<uint32_t>(tw, 10u), 1u << std::min<uint32_t>(th, 10u), tf, tl);
                        for (uint32_t fi = 0u; fi < rd78FbCnt; ++fi)
                        {
                            if (tf <= rd78FbLast[fi] && tl >= rd78FbFirst[fi]) { fbOverlap = true; break; }
                        }
                    }
                    if (fbOverlap || ps2xRdIsFbFeedback(b.texSerial))
                    {
                        if (!needBbox)
                            computeBatchBbox(b, x0, y0, x1, y1);
                        const float area = (x1 > x0 && y1 > y0) ? ((x1 - x0) * (y1 - y0)) : 0.0f;
                        if (area >= (0.90f * 512.0f * 448.0f))
                        {
                            const uint32_t fix = static_cast<uint32_t>((b.alpha >> 32) & 0xFFull);
                            rd80DisplayBlend = static_cast<float>(std::min<uint32_t>(fix, 128u)) / 128.0f;
                        }
                    }
                }
                if (rd78LogFrame) // PROBE-RD78 // PROBE-RD78B
                {
                    const float area = (x1 > x0 && y1 > y0) ? ((x1 - x0) * (y1 - y0)) : 0.0f;
                    const bool bigArea = area >= (0.25f * 640.0f * 448.0f);
                    const uint32_t tbp0 = static_cast<uint32_t>(b.tex0 & 0x3FFFull);
                    const uint32_t tbw = static_cast<uint32_t>((b.tex0 >> 14) & 0x3Full);
                    const uint8_t psm = static_cast<uint8_t>((b.tex0 >> 20) & 0x3Full);
                    const uint32_t tw = static_cast<uint32_t>((b.tex0 >> 26) & 0xFull);
                    const uint32_t th = static_cast<uint32_t>((b.tex0 >> 30) & 0xFull);
                    bool fbOverlap = false;
                    if (tex == 1 && rd78FbCnt > 0u)
                    {
                        uint32_t tf = 0u, tl = 0u;
                        rtt0PageRange(tbp0, tbw, psm, 1u << std::min<uint32_t>(tw, 10u), 1u << std::min<uint32_t>(th, 10u), tf, tl);
                        for (uint32_t fi = 0u; fi < rd78FbCnt; ++fi)
                        {
                            if (tf <= rd78FbLast[fi] && tl >= rd78FbFirst[fi])
                            {
                                fbOverlap = true;
                                break;
                            }
                        }
                    }
                    const int isFb = (tex == 1 && (fbOverlap || ps2xRdIsFbFeedback(b.texSerial))) ? 1 : 0; // PROBE-RD78B
                    if (bigArea || isFb != 0 || (tex == 0 && abe == 1))
                    {
                        if (!keepBatch)
                        {
                            if (isFb != 0) rd78Why = "dropped-feedback";
                            else if (bFbp != filterFbp) rd78Why = "dropped-offscreen-fbp";
                        }
                        bool found = false;
                        for (Rd78BatchRec &rec : rd78BatchRecs)
                        {
                            if (rec.fbp == bFbp && rec.count == b.count && rec.alpha == b.alpha && rec.isFb == isFb)
                            {
                                ++rec.cnt;
                                found = true;
                                break;
                            }
                        }
                        if (!found && rd78BatchRecs.size() < 64u)
                        {
                            Rd78BatchRec rec{};
                            rec.fbp = bFbp;
                            rec.keepBatch = keepBatch;
                            rec.why = rd78Why;
                            rec.tex = tex;
                            rec.abe = abe;
                            rec.alpha = b.alpha;
                            rec.tbp0 = tbp0;
                            rec.psm = psm;
                            rec.tw = tw;
                            rec.th = th;
                            rec.prim = static_cast<uint32_t>(b.prim & 0x7ull);
                            rec.count = b.count;
                            rec.x0 = static_cast<int>(std::floor(x0));
                            rec.y0 = static_cast<int>(std::floor(y0));
                            rec.x1 = static_cast<int>(std::ceil(x1));
                            rec.y1 = static_cast<int>(std::ceil(y1));
                            if (b.count > 0u && static_cast<size_t>(b.first) < s_pubVerts.size())
                            {
                                const RdVert &v0 = s_pubVerts[b.first];
                                rec.rgba0 = (static_cast<uint32_t>(v0.rgba[0]) << 24) |
                                            (static_cast<uint32_t>(v0.rgba[1]) << 16) |
                                            (static_cast<uint32_t>(v0.rgba[2]) << 8) |
                                            static_cast<uint32_t>(v0.rgba[3]);
                                if (isFb != 0)
                                {
                                    const size_t avail = s_pubVerts.size() - static_cast<size_t>(b.first);
                                    rec.vtxCnt = static_cast<uint32_t>(std::min<size_t>(4u, std::min<size_t>(b.count, avail)));
                                    for (uint32_t vi = 0u; vi < rec.vtxCnt; ++vi)
                                    {
                                        const RdVert &rv = s_pubVerts[static_cast<size_t>(b.first) + vi];
                                        rec.vx[vi] = rv.pos[0];
                                        rec.vy[vi] = rv.pos[1];
                                        rec.vu[vi] = rv.uv[0];
                                        rec.vv[vi] = rv.uv[1];
                                    }
                                }
                            }
                            rec.isFb = isFb;
                            rec.zte = static_cast<int>((b.test >> 16) & 1ull);
                            rec.ztst = static_cast<int>((b.test >> 17) & 3ull);
                            rec.cnt = 1u;
                            rd78BatchRecs.push_back(rec);
                        }
                    }
                }
                if (rd78cFrame) // PROBE-RD78C
                {
                    const float area = (x1 > x0 && y1 > y0) ? ((x1 - x0) * (y1 - y0)) : 0.0f;
                    const uint32_t tbp0 = static_cast<uint32_t>(b.tex0 & 0x3FFFull);
                    const uint32_t tbw = static_cast<uint32_t>((b.tex0 >> 14) & 0x3Full);
                    const uint8_t psm = static_cast<uint8_t>((b.tex0 >> 20) & 0x3Full);
                    const uint32_t tw = static_cast<uint32_t>((b.tex0 >> 26) & 0xFull);
                    const uint32_t th = static_cast<uint32_t>((b.tex0 >> 30) & 0xFull);
                    bool fbOverlap = false;
                    if (tex == 1 && rd78FbCnt > 0u)
                    {
                        uint32_t tf = 0u, tl = 0u;
                        rtt0PageRange(tbp0, tbw, psm, 1u << std::min<uint32_t>(tw, 10u), 1u << std::min<uint32_t>(th, 10u), tf, tl);
                        for (uint32_t fi = 0u; fi < rd78FbCnt; ++fi)
                        {
                            if (tf <= rd78FbLast[fi] && tl >= rd78FbFirst[fi]) { fbOverlap = true; break; }
                        }
                    }
                    const int isFb = (tex == 1 && (fbOverlap || ps2xRdIsFbFeedback(b.texSerial))) ? 1 : 0;
                    const bool qualifies = (area >= (0.08f * 640.0f * 448.0f)) || (isFb != 0) ||
                                           (tex == 1 && b.count >= 24u && area >= (0.03f * 640.0f * 448.0f));
                    if (qualifies)
                    {
                        const char *why = rd78Why;
                        if (!keepBatch)
                        {
                            if (isFb != 0) why = "dropped-feedback";
                            else if (bFbp != filterFbp) why = "dropped-offscreen-fbp";
                        }
                        uint32_t rgba[3]{}; // PROBE-RD78D
                        float vx[3]{}, vy[3]{}, vu[3]{}, vv[3]{};
                        uint32_t vcnt = 0u;
                        if (b.count > 0u && static_cast<size_t>(b.first) < s_pubVerts.size())
                        {
                            const size_t avail = s_pubVerts.size() - static_cast<size_t>(b.first);
                            vcnt = static_cast<uint32_t>(std::min<size_t>(3u, std::min<size_t>(b.count, avail)));
                            for (uint32_t vi = 0u; vi < vcnt; ++vi)
                            {
                                const RdVert &rv = s_pubVerts[static_cast<size_t>(b.first) + vi];
                                rgba[vi] = (static_cast<uint32_t>(rv.rgba[0]) << 24) |
                                           (static_cast<uint32_t>(rv.rgba[1]) << 16) |
                                           (static_cast<uint32_t>(rv.rgba[2]) << 8) |
                                           static_cast<uint32_t>(rv.rgba[3]); // PROBE-RD78D
                                vx[vi] = rv.pos[0]; vy[vi] = rv.pos[1];
                                vu[vi] = rv.uv[0]; vv[vi] = rv.uv[1];
                            }
                        }
                        const uint32_t bFbmsk = static_cast<uint32_t>((b.frame >> 32) & 0xFFFFFFFFull); // PROBE-RD78D
                        const int bFba = (i < s_pubFba.size()) ? static_cast<int>(s_pubFba[i]) : 0; // PROBE-RD78D
                        const int bZmsk = static_cast<int>((b.zbuf >> 32) & 1ull); // PROBE-RD78D
                        const uint32_t bFpsm = static_cast<uint32_t>((b.frame >> 24) & 0x3Full); // PROBE-RD78D
                        const uint32_t bZbp = static_cast<uint32_t>(b.zbuf & 0x1FFull); // PROBE-RD78D
                        rd78cLogSig(bFbp, keepBatch ? 1 : 0, why, tex, abe, b.alpha,
                                    tbp0, psm, tw, th, static_cast<uint32_t>(b.prim & 0x7ull),
                                    b.count, static_cast<int>(std::floor(x0)), static_cast<int>(std::floor(y0)),
                                    static_cast<int>(std::ceil(x1)), static_cast<int>(std::ceil(y1)),
                                    area, isFb, bFbmsk, bFba, b.test, bZmsk, bFpsm, bZbp,
                                    rgba[0], rgba[1], rgba[2], vx, vy, vu, vv, vcnt); // PROBE-RD78D
                    }
                }
                if (do2dLog && logRows.size() < 39u) // PROBE-RD57
                {
                    logRows.push_back({
                        keepBatch,
                        i,
                        bFbp,
                        b.count,
                        x0, y0, x1, y1,
                        tex,
                        abe,
                        b.afterSerial
                    });
                }
                if (keepBatch)
                {
                    if (keptVerts != b.first && b.count > 0u)
                        std::memmove(&s_pubVerts[keptVerts], &s_pubVerts[b.first], b.count * sizeof(RdVert));
                    b.first = static_cast<uint32_t>(keptVerts);
                    keptVerts += b.count;
                    s_pubBatches[keptBatches++] = b;
                    ++keptAtFlip;
                }
                else
                {
                    ++droppedAtFlip;
                    ++rtSk;
                }
            }
            if (do2dLog) // PROBE-RD57
            {
                s_rd2dLogLast = logNow;
                ++s_rd2dLogPrints;
                ps2xSafeLog("[rd2d] filterFbp=%x displayFbp=%x geomFbp=%x mainFbp=%x kept=%u dropped=%u\n",
                            filterFbp, displayFbp, frameGeomFbp, s_rdMainFbp, keptAtFlip, droppedAtFlip);
                for (const Rd2dLogRow &r : logRows)
                {
                    ps2xSafeLog("[rd2d] %s i=%zu fbp=%x count=%u bbox=%.1f,%.1f,%.1f,%.1f tex=%d abe=%d afterSerial=%u\n",
                                r.kept ? "keep" : "drop",
                                r.idx, r.fbp, r.count,
                                r.x0, r.y0, r.x1, r.y1,
                                r.tex, r.abe, r.afterSerial);
                }
            }
            if (rd78LogFrame && !rd78BatchRecs.empty()) // PROBE-RD78B
            {
                for (int pass = 0; pass < 2; ++pass)
                {
                    const int wantFb = (pass == 0) ? 1 : 0;
                    for (const Rd78BatchRec &r : rd78BatchRecs)
                    {
                        if (r.isFb != wantFb)
                            continue;
                        if (rd78FrameLines >= 6u || s_rd78LinesTotal >= 500u)
                            break;
                        char vbuf[256] = "";
                        if (r.isFb != 0 && r.vtxCnt > 0u)
                        {
                            int pos = 0;
                            for (uint32_t vi = 0u; vi < r.vtxCnt; ++vi)
                            {
                                const int rem = static_cast<int>(sizeof(vbuf)) - pos;
                                if (rem <= 1) break;
                                const int n = std::snprintf(vbuf + pos, static_cast<size_t>(rem), " v%u=(%.1f,%.1f,%.1f,%.1f)",
                                                            vi, r.vx[vi], r.vy[vi], r.vu[vi], r.vv[vi]);
                                if (n > 0) pos += std::min(n, rem - 1);
                            }
                        }
                        ps2xSafeLog("[rd78] f=%u dw=%u fbp=%x filt=%x disp=%x geom=%x kept=%d why=%s cnt=%u tme=%d abe=%d alpha=%016llx fix=%02x tbp0=%x psm=%u tw=%u th=%u prim=%u n=%u bbox=%d,%d-%d,%d rgba0=%08x fb=%d zte=%d ztst=%d%s\n",
                                    s_rd78ArmFrame, s_rd78LastWarpSeq, r.fbp, filterFbp, displayFbp, frameGeomFbp,
                                    r.keepBatch ? 1 : 0, r.why, r.cnt,
                                    r.tex, r.abe, static_cast<unsigned long long>(r.alpha),
                                    static_cast<unsigned>((r.alpha >> 32) & 0xFFull),
                                    r.tbp0, static_cast<unsigned>(r.psm), r.tw, r.th,
                                    r.prim, r.count,
                                    r.x0, r.y0, r.x1, r.y1,
                                    r.rgba0, r.isFb, r.zte, r.ztst, vbuf);
                        ++rd78FrameLines;
                        ++s_rd78LinesTotal;
                    }
                }
            }
            if (rd78LogFrame && !rd78PubGeoms.empty()) // PROBE-RD78
            {
                for (const Rd78GeomRec &g : rd78PubGeoms)
                {
                    if (rd78FrameLines >= 6u || s_rd78LinesTotal >= 500u)
                        break;
                    const uint32_t tbp0 = static_cast<uint32_t>(g.tex0 & 0x3FFFull);
                    const uint32_t psm = static_cast<uint32_t>((g.tex0 >> 20) & 0x3Full);
                    const uint32_t tw = static_cast<uint32_t>((g.tex0 >> 26) & 0xFull);
                    const uint32_t th = static_cast<uint32_t>((g.tex0 >> 30) & 0xFull);
                    ps2xSafeLog("[rd78] f=%u dw=%u fbp=%x filt=%x disp=%x geom=%x kept=%d why=%s tme=%d abe=%d alpha=%016llx fix=%02x tbp0=%x psm=%u tw=%u th=%u prim=%u n=%u bbox=%d,%d-%d,%d rgba0=%08x fb=%d zte=%d ztst=%d\n",
                                s_rd78ArmFrame, s_rd78LastWarpSeq, g.fbp, filterFbp, displayFbp, frameGeomFbp,
                                static_cast<int>(g.kept),
                                g.kept ? "kept-3d" : "dropped-3d",
                                static_cast<int>(g.tme), static_cast<int>(g.abe),
                                static_cast<unsigned long long>(g.alpha),
                                static_cast<unsigned>((g.alpha >> 32) & 0xFFull),
                                tbp0, psm, tw, th, static_cast<unsigned>(g.prim), g.count,
                                g.x0, g.y0, g.x1, g.y1, g.rgba0, 0,
                                static_cast<int>((g.test >> 16) & 1ull), static_cast<int>((g.test >> 17) & 3ull)); // PROBE-RD78B
                    ++rd78FrameLines;
                    ++s_rd78LinesTotal;
                }
            }
            if (rd78cFrame && !rd78PubGeoms.empty()) // PROBE-RD78C
            {
                for (const Rd78GeomRec &g : rd78PubGeoms)
                {
                    const uint32_t tbp0 = static_cast<uint32_t>(g.tex0 & 0x3FFFull);
                    const uint8_t psm = static_cast<uint8_t>((g.tex0 >> 20) & 0x3Full);
                    const uint32_t tw = static_cast<uint32_t>((g.tex0 >> 26) & 0xFull);
                    const uint32_t th = static_cast<uint32_t>((g.tex0 >> 30) & 0xFull);
                    const float gw = (g.x1 > g.x0) ? static_cast<float>(g.x1 - g.x0) : 0.0f;
                    const float gh = (g.y1 > g.y0) ? static_cast<float>(g.y1 - g.y0) : 0.0f;
                    rd78cLogSig(g.fbp, static_cast<int>(g.kept), g.kept ? "kept-3d" : "dropped-3d",
                                static_cast<int>(g.tme), static_cast<int>(g.abe), g.alpha,
                                tbp0, psm, tw, th, static_cast<uint32_t>(g.prim), g.count,
                                g.x0, g.y0, g.x1, g.y1, gw * gh, static_cast<int>(g.isFb),
                                g.fbmsk, static_cast<int>(g.fba), g.test,
                                static_cast<int>(g.zmsk), static_cast<uint32_t>(g.fpsm), g.zbp,
                                g.rgba0, g.rgba1, g.rgba2, g.vx, g.vy, g.vu, g.vv, g.vtxCnt); // PROBE-RD78D
                }
            }
            s_pubVerts.resize(keptVerts);
            s_pubBatches.resize(keptBatches);
            if (droppedAtFlip > 0u && t1TransLogOn()) // PROBE-T1
                t1LogDropCounts("fbp-filter", droppedAtFlip, 0u);
            if (rd80FbTexOn()) // FIX-RD80
                ps2xRdSetDisplayBlend(rd80DisplayBlend);
            static uint64_t s_t1PubSeq2d = 0ull; // PROBE-T1
            t1LogPub(++s_t1PubSeq2d, s_pubBatches, s_pubVerts, t1CutReason); // PROBE-T1
            ps2xRdPublish2D(s_pubVerts.data(), s_pubVerts.size(), s_pubBatches.data(), s_pubBatches.size(), rtSk, plSk, gMin, gMax, s_pubRanges.data(), s_pubRanges.size() / 2u); // FEAT-RD13 // FEAT-RD33
            s_pubVerts.clear();
            s_pubBatches.clear();
            s_pubFba.clear(); // PROBE-RD78D
            s_pubRanges.clear();
            } // FEAT-RD54: end if (!skipPublishHold)
            else if (t1TransLogOn() && !skipPublishHold) // PROBE-T1
            {
                std::lock_guard<std::mutex> capLock(s_rd2dCapMutex);
                t1LogDropVec("not-published", s_rd2dBatches, s_rd2dVerts);
            }

            static uint32_t s_rdClassicFrames = 0u;
            static uint32_t s_rdRdFrames = 0u;
            static uint64_t s_rd2dKeptAtFlip = 0ull;
            static uint64_t s_rd2dDroppedAtFlip = 0ull;
            if (useClassic)
                ++s_rdClassicFrames;
            else
                ++s_rdRdFrames;
            s_rd2dKeptAtFlip += keptAtFlip;
            s_rd2dDroppedAtFlip += droppedAtFlip;
            static auto s_rdFlipLogT = std::chrono::steady_clock::now();
            const auto flipNow = std::chrono::steady_clock::now();
            const long long flipElapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(flipNow - s_rdFlipLogT).count();
            if (flipElapsedMs >= 5000)
            {
                const double cutWinSec = std::max(0.001, static_cast<double>(flipElapsedMs) / 1000.0); // PROBE-T91
                s_rdFlipLogT = flipNow;
                const uint32_t totF = s_rdClassicFrames + s_rdRdFrames;
                const double fr = totF ? static_cast<double>(totF) : 1.0;
                const uint32_t fgQwords = static_cast<uint32_t>(s_rdFastGeomQwords.exchange(0ull, std::memory_order_relaxed)); // FEAT-RD38
                ps2xSafeLog("[rd] classicFrames=%u rdFrames=%u 2dKeptAtFlip=%.1f 2dDroppedAtFlip=%.1f fastGeomQwords=%u forceClassic=%d rtSyncEma=%.2f cutPub=%u cutHold=%u cutFlush=%u boundaries=%u emaSpacing=%.0f\n",
                            s_rdClassicFrames,
                            s_rdRdFrames,
                            static_cast<double>(s_rd2dKeptAtFlip) / fr,
                            static_cast<double>(s_rd2dDroppedAtFlip) / fr,
                            fgQwords,
                            forcedNow ? 1 : 0,
                            s_rdRtSyncEma,
                            s_rdCutPub,
                            s_rdCutHold,
                            s_rdCutFlush,
                            logBoundariesTotal,
                            logEmaSpacing); // FEAT-RD48 // FEAT-RD54
                { // PROBE-CUT1
                    uint32_t cutRej = 0u, holdRej = 0u, holdNoClear = 0u;
                    uint32_t gMin = 0u, gAvg = 0u, gMax = 0u;
                    uint32_t copyB = 0u, copyRej = 0u; // FIX-CUT2 // FIX-CUT2D
                    uint32_t armedAcc = 0u, clrIgn = 0u; // FIX-CUT3
                    uint32_t cg0 = 0u, cg1 = 0u, cg2 = 0u, cg3 = 0u, cg4 = 0u, cg5 = 0u; // PROBE-CUT2B
                    uint32_t cgFbp = 0u, cgPsm = 0u, cgScX0 = 0u, cgScX1 = 0u, cgScY0 = 0u, cgScY1 = 0u, cgScW = 0u, cgScH = 0u; // PROBE-CUT2B
                    float cgBbW = 0.0f, cgBbH = 0.0f; // PROBE-CUT2B
                    uint32_t fxMark = 0u; // FIX-FX1
                    uint32_t fxTint = 0u, fxBlur = 0u; // FIX-FX2
                    uint32_t cutB0 = 0u, cutB1 = 0u, cutB2p = 0u, cutSplitPub = 0u, cutBlkMerged = 0u; // PROBE-T91 // FIX-BLK2
                    size_t batchesSz = 0u;
                    {
                        std::lock_guard<std::mutex> capLock(s_rd2dCapMutex);
                        cutRej = s_rdCutRej;
                        holdRej = s_rdHoldRej;
                        holdNoClear = s_rdHoldNoClear;
                        copyB = s_rdCopyB; // FIX-CUT2
                        copyRej = s_rdCopyRej; // FIX-CUT2D
                        armedAcc = s_rdArmedAcc; // FIX-CUT3
                        clrIgn = s_rdClearIgnored; // FIX-CUT3
                        fxMark = s_rdFxMarkers; // FIX-FX1
                        fxTint = s_rdFxTintFrames; // FIX-FX2
                        fxBlur = s_rdFxBlurFrames; // FIX-FX2
                        cg0 = s_rdCg0; cg1 = s_rdCg1; cg2 = s_rdCg2; cg3 = s_rdCg3; cg4 = s_rdCg4; cg5 = s_rdCg5; // PROBE-CUT2B
                        cgFbp = s_rdCgLastFbp; cgPsm = s_rdCgLastPsm; // PROBE-CUT2B
                        cgScX0 = s_rdCgLastScX0; cgScX1 = s_rdCgLastScX1; cgScY0 = s_rdCgLastScY0; cgScY1 = s_rdCgLastScY1; // PROBE-CUT2B
                        cgScW = s_rdCgLastScW; cgScH = s_rdCgLastScH; cgBbW = s_rdCgLastBbW; cgBbH = s_rdCgLastBbH; // PROBE-CUT2B
                        if (s_rdRejGapCnt > 0u)
                        {
                            gMin = s_rdRejGapMin;
                            gAvg = static_cast<uint32_t>(s_rdRejGapSum / s_rdRejGapCnt);
                            gMax = s_rdRejGapMax;
                        }
                        s_rdRejGapMin = UINT32_MAX;
                        s_rdRejGapMax = 0u;
                        s_rdRejGapSum = 0ull;
                        s_rdRejGapCnt = 0u;
                        batchesSz = s_rd2dBatches.size();
                        cutB0 = s_rdCutFlipsB0; s_rdCutFlipsB0 = 0u; // PROBE-T91
                        cutB1 = s_rdCutFlipsB1; s_rdCutFlipsB1 = 0u; // PROBE-T91
                        cutB2p = s_rdCutFlipsB2p; s_rdCutFlipsB2p = 0u; // PROBE-T91
                        cutSplitPub = s_rdCutSplitPubs; s_rdCutSplitPubs = 0u; // PROBE-T91
                        cutBlkMerged = s_rdCutBlkMerged; s_rdCutBlkMerged = 0u; // FIX-BLK2
                    }
                    ps2xSafeLog("[cut] rej=%u holdRej=%u holdNoClear=%u rejGap min/avg/max=%u/%u/%u ema=%.0f batches=%zu copyB=%u copyRej=%u armedAcc=%u clrIgn=%u cg=%u/%u/%u/%u/%u/%u last{fbp=%u psm=%u sc=%u,%u,%u,%u scWH=%ux%u bb=%.0fx%.0f} fxMark=%u fxClassic=%u fxTint=%u fxBlur=%u fxHeld=%u b0=%.1f/s b1=%.1f/s b2p=%.1f/s splitPub=%.1f/s blkMerged=%.1f/s\n", // FIX-CUT2 // PROBE-CUT2B // FIX-CUT2D // FIX-CUT3 // FIX-FX1 // FIX-FX2 // FIX-FX3 // PROBE-T91 // FIX-BLK2
                                cutRej, holdRej, holdNoClear, gMin, gAvg, gMax, logEmaSpacing, batchesSz, copyB, copyRej, armedAcc, clrIgn,
                                cg0, cg1, cg2, cg3, cg4, cg5, cgFbp, cgPsm, cgScX0, cgScX1, cgScY0, cgScY1, cgScW, cgScH, cgBbW, cgBbH,
                                fxMark, s_rdFxClassic, fxTint, fxBlur, s_rdFxHeld,
                                static_cast<double>(cutB0) / cutWinSec,
                                static_cast<double>(cutB1) / cutWinSec,
                                static_cast<double>(cutB2p) / cutWinSec,
                                static_cast<double>(cutSplitPub) / cutWinSec,
                                static_cast<double>(cutBlkMerged) / cutWinSec); // FIX-BLK2
                }
            }
        }
        ps2_gt_count(4, 1); // PROBE-GT: latched
        ft2OnPresent(); // PERF-LN
        if (g_ps2Ft2On) ps2_ft2_ev(12, g_hostPresentSeq.load(std::memory_order_relaxed)); // PROBE-FT2: GS_FRAME_DONE
        if (s_rd78TrLogOn && s_rd78FramesLeft > 0u) // PROBE-RD78
        {
            ++s_rd78ArmFrame;
            if (--s_rd78FramesLeft == 0u)
                s_rd78Armed.store(false, std::memory_order_release);
        }
    }
    else
    {
        if (rd80FbTexOn()) ps2xRdSetDisplayBlend(1.0f); // FIX-RD80
        ps2_gt_count(2, 1); // PROBE-GT: skip_empty
    }

    ++g_ps2xGuestFlipSeq; // PROBE-E7b
    if (displayFbp != 0xFFFFFFFFu) // FIX-PA1e
        s_censusDisplayFbp.store(displayFbp, std::memory_order_relaxed);
    if (s_rdCensusOn) // PROBE-E0
        rdCensusFlip(displayFbp);

    // PERF-JD: every 128 latches print the average ms per latch for each stage
    g_presTicks[0].fetch_add(__rdtsc() - pjStart, std::memory_order_relaxed);
    if ((g_presTicks[7].fetch_add(1, std::memory_order_relaxed) + 1u) % 128u == 0u)
    {
        static uint64_t s_prev[6]{};
        static uint64_t s_prevTsc = __rdtsc();
        static auto s_prevT = std::chrono::steady_clock::now();
        const uint64_t nowTsc = __rdtsc();
        const auto nowT = std::chrono::steady_clock::now();
        const double ms = std::chrono::duration<double, std::milli>(nowT - s_prevT).count();
        const double ticksPerMs = ms > 0.0 ? static_cast<double>(nowTsc - s_prevTsc) / ms : 1.0;
        double v[6];
        for (int i = 0; i < 6; ++i)
        {
            const uint64_t cur = g_presTicks[i].load(std::memory_order_relaxed);
            v[i] = static_cast<double>(cur - s_prev[i]) / ticksPerMs / 128.0;
            s_prev[i] = cur;
        }
        extern void ps2xSafeLog(const char *fmt, ...); // stderr is routed to NUL unless PS2X_VERBOSE_LOG=1
        ps2xSafeLog("[present] n=128 window_ms=%.0f per-latch ms: total=%.2f flushsync=%.2f present=%.2f vksync=%.2f snapshot=%.2f deswizzle=%.2f\n",
                     ms, v[0], v[1], v[2], v[3], v[4], v[5]);
        s_prevTsc = nowTsc;
        s_prevT = nowT;
    }
}

bool GS::copyLatchedHostPresentationFrame(std::vector<uint8_t> &outPixels,
                                          uint32_t &outWidth,
                                          uint32_t &outHeight,
                                          uint32_t *outDisplayFbp,
                                          uint32_t *outSourceFbp,
                                          bool *outUsedPreferred) const
{
    std::lock_guard<std::mutex> lock(m_presentationMutex);
    if (!m_hasHostPresentationFrame || m_hostPresentationFrame.empty())
    {
        outPixels.clear();
        outWidth = 0u;
        outHeight = 0u;
        if (outDisplayFbp)
            *outDisplayFbp = 0u;
        if (outSourceFbp)
            *outSourceFbp = 0u;
        if (outUsedPreferred)
            *outUsedPreferred = false;
        return false;
    }

    outWidth = m_hostPresentationWidth;
    outHeight = m_hostPresentationHeight;
    if (outDisplayFbp)
        *outDisplayFbp = m_hostPresentationDisplayFbp;
    if (outSourceFbp)
        *outSourceFbp = m_hostPresentationSourceFbp;
    if (outUsedPreferred)
        *outUsedPreferred = m_hostPresentationUsedPreferred;

    const size_t packedRowBytes = static_cast<size_t>(outWidth) * 4u;
    outPixels.resize(packedRowBytes * static_cast<size_t>(outHeight));
    if (outWidth != 0u && outHeight != 0u)
    {
        const size_t sourceRowBytes = static_cast<size_t>(kHostFrameWidth) * 4u;
        for (uint32_t y = 0; y < outHeight; ++y)
        {
            const size_t srcOffset = static_cast<size_t>(y) * sourceRowBytes;
            const size_t dstOffset = static_cast<size_t>(y) * packedRowBytes;
            if (srcOffset + packedRowBytes > m_hostPresentationFrame.size() ||
                dstOffset + packedRowBytes > outPixels.size())
            {
                outPixels.clear();
                outWidth = 0u;
                outHeight = 0u;
                if (outDisplayFbp)
                    *outDisplayFbp = 0u;
                if (outSourceFbp)
                    *outSourceFbp = 0u;
                if (outUsedPreferred)
                    *outUsedPreferred = false;
                return false;
            }

            std::memcpy(outPixels.data() + dstOffset,
                        m_hostPresentationFrame.data() + srcOffset,
                        packedRowBytes);
        }
    }
    return true;
}

void GS::processGIFPacket(const uint8_t *data, uint32_t sizeBytes)
{
    // Task FV: capture ~3 game frames of GIF traffic into logs/ours.gs (PCSX2 GS-dump format) for replay in PCSX2.
    {
        extern std::atomic<uint64_t> g_gsFrameKicks;
        static const bool s_fvOn = []() { const char *v = std::getenv("PS2X_GSDUMP"); return v && v[0] == '1'; }();
        static std::vector<uint8_t> s_fvBuf;
        static bool s_fvDone = false;
        static uint64_t s_fvStartKick = 0;
        static bool s_fvStarted = false;
        static uint64_t s_fvLastKick = 0;
        static auto s_fvT0 = std::chrono::steady_clock::now();
        if (s_fvOn && !s_fvDone && data && sizeBytes >= 16)
        {
            const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - s_fvT0).count();
            const uint64_t kick = g_gsFrameKicks.load(std::memory_order_relaxed);
            if (!s_fvStarted && secs > 45.0)
            {
                s_fvStarted = true;
                s_fvStartKick = kick;
                s_fvLastKick = kick;
            }
            if (s_fvStarted)
            {
                if (kick != s_fvLastKick)
                {
                    s_fvBuf.push_back(1u); s_fvBuf.push_back(0u);  // VSync, field 0
                    s_fvLastKick = kick;
                }
                const uint8_t hdr[6] = {0u, 3u, static_cast<uint8_t>(sizeBytes), static_cast<uint8_t>(sizeBytes >> 8),
                                        static_cast<uint8_t>(sizeBytes >> 16), static_cast<uint8_t>(sizeBytes >> 24)};
                s_fvBuf.insert(s_fvBuf.end(), hdr, hdr + 6);
                s_fvBuf.insert(s_fvBuf.end(), data, data + sizeBytes);
                if (kick >= s_fvStartKick + 3u || s_fvBuf.size() > (48u << 20))
                {
                    s_fvBuf.push_back(1u); s_fvBuf.push_back(0u);
                    s_fvDone = true;
                    std::vector<uint8_t> prelude;
                    if (FILE *pf = std::fopen("pcsx2dumps/prelude.bin", "rb"))
                    {
                        std::fseek(pf, 0, SEEK_END); const long pl = std::ftell(pf); std::fseek(pf, 0, SEEK_SET);
                        prelude.resize(static_cast<size_t>(pl));
                        if (std::fread(prelude.data(), 1, prelude.size(), pf) != prelude.size()) prelude.clear();
                        std::fclose(pf);
                    }
                    if (FILE *of = std::fopen("logs/ours.gs", "wb"))
                    {
                        std::fwrite(prelude.data(), 1, prelude.size(), of);
                        std::fwrite(s_fvBuf.data(), 1, s_fvBuf.size(), of);
                        std::fclose(of);
                    }
                    std::printf("[probe] fv gsdump written prelude=%zu stream=%zu bytes kicks=%llu..%llu\n", prelude.size(), s_fvBuf.size(),
                                static_cast<unsigned long long>(s_fvStartKick), static_cast<unsigned long long>(kick));
                    std::fflush(stdout);
                }
            }
        }
    }
    const bool probeActive = probe_ae::isEnabled();
    std::chrono::steady_clock::time_point tLockWaitStart;
    if (probeActive) {
        tLockWaitStart = std::chrono::steady_clock::now();
    }

    std::unique_lock<std::recursive_mutex> lock(m_stateMutex);
    struct RunFlush { const GS *g; ~RunFlush() { g->flushPendingDraws(); } } runFlush{this}; // PERF-GR

    if (probeActive) {
        auto tLockAcquired = std::chrono::steady_clock::now();
        uint64_t waitUs = std::chrono::duration_cast<std::chrono::microseconds>(tLockAcquired - tLockWaitStart).count();
        if (waitUs > 0) {
            probe_ae::onBhGsBlockWait(waitUs);
        }
    }

    if (!data || sizeBytes < 16 || !m_backend)
        return;

    if (tryProcessNativeImageUploadPacket(data, sizeBytes))
        return;

    PS2_IF_AGRESSIVE_LOGS({
        const uint32_t packetIndex = s_debugGifPacketCount.fetch_add(1, std::memory_order_relaxed);
        if (packetIndex < 48u)
        {
            const uint64_t tagLo = loadLE64(data);
            const uint32_t nloop = static_cast<uint32_t>(tagLo & 0x7FFFu);
            const uint8_t flg = static_cast<uint8_t>((tagLo >> 58) & 0x3u);
            uint32_t nreg = static_cast<uint32_t>((tagLo >> 60) & 0xFu);
            if (nreg == 0u)
                nreg = 16u;
            RUNTIME_LOG("[gs:gif] idx=" << packetIndex
                                        << " size=" << sizeBytes
                                        << " nloop=" << nloop
                                        << " flg=" << static_cast<uint32_t>(flg)
                                        << " nreg=" << nreg
                                        << " ctx0fbp=" << m_ctx[0].frame.fbp
                                        << " ctx1fbp=" << m_ctx[1].frame.fbp
                                        << std::endl);
        }
    });

    uint32_t offset = 0;
    while (offset + 16 <= sizeBytes)
    {
        uint64_t tagLo = loadLE64(data + offset);
        uint64_t tagHi = loadLE64(data + offset + 8);
        offset += 16;

        m_curQ = 1.0f;

        uint32_t nloop = static_cast<uint32_t>(tagLo & 0x7FFF);
        uint8_t flg = static_cast<uint8_t>((tagLo >> 58) & 0x3);
        uint32_t nreg = static_cast<uint32_t>((tagLo >> 60) & 0xF);
        if (nreg == 0)
            nreg = 16;

        recordGifTagDebugEventUnlocked(sizeBytes, nloop, flg, nreg);

        bool pre = ((tagLo >> 46) & 1) != 0;
        if (pre)
        {
            writeRegisterUnlocked(GS_REG_PRIM, (tagLo >> 47) & 0x7FF);
        }

        if (nloop == 0u && (s_rdCurSerial & 0x40000000u) != 0u) // FEAT-RD42
        {
            rdNoteKickBookkeeping(m_ctx[m_prim.ctxt ? 1 : 0], m_prim, m_texa, m_localMemoryStorage);
        }

        uint8_t regs[16];
        for (uint32_t i = 0; i < nreg; ++i)
            regs[i] = static_cast<uint8_t>((tagHi >> (i * 4)) & 0xF);

        const uint32_t gifStatDataOffset = offset;
        const uint64_t gifStatTsc0 = s_gifStatOn ? __rdtsc() : 0ull;

        bool fastGeomEligible = false; // FEAT-RD38
        if (nloop > 0u && rdFastGeomOn() && (s_rdCurSerial & 0x40000000u) != 0u &&
            (flg == GIF_FMT_PACKED || flg == GIF_FMT_REGLIST))
        {
            const GSContext &fgCtx = m_ctx[m_prim.ctxt ? 1 : 0];
            const uint32_t fgScW = static_cast<uint32_t>(fgCtx.scissor.x1) + 1u - fgCtx.scissor.x0;
            const uint32_t fgScH = static_cast<uint32_t>(fgCtx.scissor.y1) + 1u - fgCtx.scissor.y0;
            const uint64_t fgXyoff = static_cast<uint64_t>(fgCtx.xyoffset.ofx) |
                                     (static_cast<uint64_t>(fgCtx.xyoffset.ofy) << 32);
            fastGeomEligible = (!ps2xRdHasDisplayFbp() || ps2xRdIsDisplayFbp(fgCtx.frame.fbp)) &&
                               rdScissorQualifies(fgScW, fgScH) &&
                               ps2xRdIsMainPass(fgCtx.frame.fbp, fgXyoff);
        }

        if (flg == GIF_FMT_PACKED)
        {
            if (fastGeomEligible) // FEAT-RD38
            {
                bool allVertexOnly = true;
                bool hasVertexKick = false;
                for (uint32_t r = 0; r < nreg; ++r)
                {
                    const uint8_t reg = regs[r];
                    if (!rdIsPureVertexPackedReg(reg))
                        allVertexOnly = false;
                    if (reg == 0x04u || reg == 0x05u)
                        hasVertexKick = true;
                }
                if (allVertexOnly)
                {
                    const uint32_t qwords = nloop * nreg;
                    const uint32_t skipBytes = qwords * 16u;
                    if (offset + skipBytes > sizeBytes)
                        return;
                    offset += skipBytes;
                    s_rdFastGeomQwords.fetch_add(qwords, std::memory_order_relaxed);
                    if (hasVertexKick && (s_rdFastGeomLastSerial != s_rdCurSerial || m_stateDirty))
                    {
                        s_rdFastGeomLastSerial = s_rdCurSerial;
                        refreshDrawBatch(0);
                        queueDraw(m_drawBatch);
                    }
                }
                else
                {
                    uint64_t skippedQwords = 0ull;
                    for (uint32_t loop = 0; loop < nloop; ++loop)
                    {
                        for (uint32_t r = 0; r < nreg; ++r)
                        {
                            if (offset + 16 > sizeBytes)
                                return;
                            const uint8_t reg = regs[r];
                            if (rdIsPureVertexPackedReg(reg))
                            {
                                offset += 16;
                                ++skippedQwords;
                            }
                            else
                            {
                                uint64_t lo = loadLE64(data + offset);
                                uint64_t hi = loadLE64(data + offset + 8);
                                offset += 16;
                                writeRegisterPacked(reg, lo, hi);
                            }
                        }
                    }
                    if (skippedQwords != 0ull)
                        s_rdFastGeomQwords.fetch_add(skippedQwords, std::memory_order_relaxed);
                    if (hasVertexKick && (s_rdFastGeomLastSerial != s_rdCurSerial || m_stateDirty))
                    {
                        s_rdFastGeomLastSerial = s_rdCurSerial;
                        refreshDrawBatch(0);
                        queueDraw(m_drawBatch);
                    }
                }
            }
            else
            {
            const bool isDominantShape = (nreg == 4u) &&
                (((tagHi & 0xFFFFull) == 0x512Aull) || ((tagHi & 0xFFFFull) == 0x412Aull));

            if (isGsLeanEnabled() && isDominantShape)
            {
                static uint64_t s_leanTagIndex = 0;
                static uint64_t s_leanVerifiedCount = 0;
                static uint64_t s_leanMismatchCount = 0;
                const uint64_t tagIdx = s_leanTagIndex++;
                const bool doVerify = isGsLeanVerifyEnabled() && ((tagIdx & 63u) == 0u);

                if (doVerify)
                {
                    const uint8_t initR = m_curR;
                    const uint8_t initG = m_curG;
                    const uint8_t initB = m_curB;
                    const uint8_t initA = m_curA;
                    const float initS = m_curS;
                    const float initT = m_curT;
                    const float initQ = m_curQ;
                    const uint16_t initU = m_curU;
                    const uint16_t initV = m_curV;
                    const uint8_t initFog = m_curFog;
                    const uint32_t tagPayloadOffset = offset;

                    std::vector<LeanVerifyKick> recordedGeneric;
                    recordedGeneric.reserve(nloop);
                    s_leanVerifyRecord = &recordedGeneric;

                    for (uint32_t loop = 0; loop < nloop; ++loop)
                    {
                        for (uint32_t r = 0; r < nreg; ++r)
                        {
                            if (offset + 16 > sizeBytes)
                            {
                                s_leanVerifyRecord = nullptr;
                                return;
                            }
                            uint64_t lo = loadLE64(data + offset);
                            uint64_t hi = loadLE64(data + offset + 8);
                            offset += 16;
                            writeRegisterPacked(regs[r], lo, hi);
                        }
                    }
                    s_leanVerifyRecord = nullptr;

                    const uint8_t genR = m_curR;
                    const uint8_t genG = m_curG;
                    const uint8_t genB = m_curB;
                    const uint8_t genA = m_curA;
                    const float genS = m_curS;
                    const float genT = m_curT;
                    const float genQ = m_curQ;
                    const uint16_t genU = m_curU;
                    const uint16_t genV = m_curV;
                    const uint8_t genFog = m_curFog;

                    uint8_t curR = initR;
                    uint8_t curG = initG;
                    uint8_t curB = initB;
                    uint8_t curA = initA;
                    float curS = initS;
                    float curT = initT;
                    float curQ = initQ;
                    uint16_t curU = initU;
                    uint16_t curV = initV;
                    uint8_t curFog = initFog;

                    std::vector<LeanVerifyKick> scratchKicks;
                    scratchKicks.reserve(nloop);

                    const bool isXYZF2 = ((tagHi >> 12u) & 0xFu) == 0x04u;
                    uint32_t verifyOff = tagPayloadOffset;
                    for (uint32_t loop = 0; loop < nloop; ++loop)
                    {
                        if (verifyOff + 64u > sizeBytes)
                            break;
                        const uint64_t lo0 = loadLE64(data + verifyOff);
                        const uint64_t hi0 = loadLE64(data + verifyOff + 8u);
                        const uint64_t lo1 = loadLE64(data + verifyOff + 16u);
                        const uint64_t hi1 = loadLE64(data + verifyOff + 24u);
                        const uint64_t lo2 = loadLE64(data + verifyOff + 32u);
                        const uint64_t hi2 = loadLE64(data + verifyOff + 40u);
                        const uint64_t lo3 = loadLE64(data + verifyOff + 48u);
                        const uint64_t hi3 = loadLE64(data + verifyOff + 56u);
                        verifyOff += 64u;

                        curFog = static_cast<uint8_t>((hi0 >> 36u) & 0xFFu);

                        const uint32_t sBits = static_cast<uint32_t>(lo1 & 0xFFFFFFFFu);
                        const uint32_t tBits = static_cast<uint32_t>((lo1 >> 32u) & 0xFFFFFFFFu);
                        const uint32_t qBits = static_cast<uint32_t>(hi1 & 0xFFFFFFFFu);
                        std::memcpy(&curS, &sBits, 4);
                        std::memcpy(&curT, &tBits, 4);
                        std::memcpy(&curQ, &qBits, 4);
                        if (curQ == 0.0f)
                            curQ = 1.0f;

                        curR = static_cast<uint8_t>(lo2 & 0xFFu);
                        curG = static_cast<uint8_t>((lo2 >> 32u) & 0xFFu);
                        curB = static_cast<uint8_t>(hi2 & 0xFFu);
                        curA = static_cast<uint8_t>((hi2 >> 32u) & 0xFFu);

                        const uint16_t x = static_cast<uint16_t>(lo3 & 0xFFFFu);
                        const uint16_t y = static_cast<uint16_t>((lo3 >> 32u) & 0xFFFFu);
                        const uint32_t z = isXYZF2 ? static_cast<uint32_t>((hi3 >> 4u) & 0xFFFFFFu)
                                                   : static_cast<uint32_t>(hi3 & 0xFFFFFFFFu);
                        const uint8_t f = isXYZF2 ? static_cast<uint8_t>((hi3 >> 36u) & 0xFFu)
                                                  : curFog;
                        const bool adk = ((hi3 >> 47u) & 1u) != 0u;

                        GSVertex vtx{};
                        vtx.x = static_cast<float>(x) / 16.0f;
                        vtx.y = static_cast<float>(y) / 16.0f;
                        vtx.z = static_cast<float>(z);
                        vtx.r = curR;
                        vtx.g = curG;
                        vtx.b = curB;
                        vtx.a = curA;
                        vtx.q = curQ;
                        vtx.s = curS;
                        vtx.t = curT;
                        vtx.u = curU;
                        vtx.v = curV;
                        vtx.fog = f;

                        scratchKicks.push_back({!adk, vtx});
                    }

                    bool mismatch = false;
                    if (scratchKicks.size() != recordedGeneric.size())
                    {
                        mismatch = true;
                    }
                    else
                    {
                        for (size_t i = 0; i < scratchKicks.size(); ++i)
                        {
                            const auto &sk = scratchKicks[i];
                            const auto &gk = recordedGeneric[i];
                            if (sk.drawing != gk.drawing ||
                                sk.vtx.x != gk.vtx.x ||
                                sk.vtx.y != gk.vtx.y ||
                                sk.vtx.z != gk.vtx.z ||
                                sk.vtx.r != gk.vtx.r ||
                                sk.vtx.g != gk.vtx.g ||
                                sk.vtx.b != gk.vtx.b ||
                                sk.vtx.a != gk.vtx.a ||
                                sk.vtx.q != gk.vtx.q ||
                                sk.vtx.s != gk.vtx.s ||
                                sk.vtx.t != gk.vtx.t ||
                                sk.vtx.u != gk.vtx.u ||
                                sk.vtx.v != gk.vtx.v ||
                                sk.vtx.fog != gk.vtx.fog)
                            {
                                mismatch = true;
                                break;
                            }
                        }
                    }

                    if (curR != genR || curG != genG || curB != genB || curA != genA ||
                        curS != genS || curT != genT || curQ != genQ ||
                        curU != genU || curV != genV || curFog != genFog)
                    {
                        mismatch = true;
                    }

                    if (mismatch)
                    {
                        s_leanMismatchCount++;
                        if (s_leanMismatchCount <= 20u)
                        {
                            ::ps2xSafeLog("[gslean] MISMATCH tag#%llu ...\n", static_cast<unsigned long long>(tagIdx));
                            std::fflush(stderr);
                        }
                    }
                    s_leanVerifiedCount++;
                    if ((s_leanVerifiedCount & 4095u) == 0u)
                    {
                        ::ps2xSafeLog("[gslean] verified=%llu mismatches=%llu\n",
                                      static_cast<unsigned long long>(s_leanVerifiedCount),
                                      static_cast<unsigned long long>(s_leanMismatchCount));
                        std::fflush(stderr);
                    }
                }
                else
                {
                    const bool isXYZF2 = ((tagHi >> 12u) & 0xFu) == 0x04u;
                    for (uint32_t loop = 0; loop < nloop; ++loop)
                    {
                        if (offset + 64u > sizeBytes)
                            return;
                        const uint64_t lo0 = loadLE64(data + offset);
                        const uint64_t hi0 = loadLE64(data + offset + 8u);
                        const uint64_t lo1 = loadLE64(data + offset + 16u);
                        const uint64_t hi1 = loadLE64(data + offset + 24u);
                        const uint64_t lo2 = loadLE64(data + offset + 32u);
                        const uint64_t hi2 = loadLE64(data + offset + 40u);
                        const uint64_t lo3 = loadLE64(data + offset + 48u);
                        const uint64_t hi3 = loadLE64(data + offset + 56u);
                        offset += 64u;

                        m_curFog = static_cast<uint8_t>((hi0 >> 36u) & 0xFFu);

                        const uint32_t sBits = static_cast<uint32_t>(lo1 & 0xFFFFFFFFu);
                        const uint32_t tBits = static_cast<uint32_t>((lo1 >> 32u) & 0xFFFFFFFFu);
                        const uint32_t qBits = static_cast<uint32_t>(hi1 & 0xFFFFFFFFu);
                        std::memcpy(&m_curS, &sBits, 4);
                        std::memcpy(&m_curT, &tBits, 4);
                        std::memcpy(&m_curQ, &qBits, 4);
                        if (m_curQ == 0.0f)
                            m_curQ = 1.0f;

                        m_curR = static_cast<uint8_t>(lo2 & 0xFFu);
                        m_curG = static_cast<uint8_t>((lo2 >> 32u) & 0xFFu);
                        m_curB = static_cast<uint8_t>(hi2 & 0xFFu);
                        m_curA = static_cast<uint8_t>((hi2 >> 32u) & 0xFFu);

                        const uint16_t x = static_cast<uint16_t>(lo3 & 0xFFFFu);
                        const uint16_t y = static_cast<uint16_t>((lo3 >> 32u) & 0xFFFFu);
                        const uint32_t z = isXYZF2 ? static_cast<uint32_t>((hi3 >> 4u) & 0xFFFFFFu)
                                                   : static_cast<uint32_t>(hi3 & 0xFFFFFFFFu);
                        const uint8_t f = isXYZF2 ? static_cast<uint8_t>((hi3 >> 36u) & 0xFFu)
                                                  : m_curFog;
                        const bool adk = ((hi3 >> 47u) & 1u) != 0u;

                        GSVertex &vtx = m_vtxQueue[m_vtxCount % kMaxVerts];
                        vtx.x = static_cast<float>(x) / 16.0f;
                        vtx.y = static_cast<float>(y) / 16.0f;
                        vtx.z = static_cast<float>(z);
                        vtx.r = m_curR;
                        vtx.g = m_curG;
                        vtx.b = m_curB;
                        vtx.a = m_curA;
                        vtx.q = m_curQ;
                        vtx.s = m_curS;
                        vtx.t = m_curT;
                        vtx.u = m_curU;
                        vtx.v = m_curV;
                        vtx.fog = f;
                        vertexKick(!adk);
                    }
                }
            }
            else
            {
                for (uint32_t loop = 0; loop < nloop; ++loop)
                {
                    for (uint32_t r = 0; r < nreg; ++r)
                    {
                        if (offset + 16 > sizeBytes)
                            return;
                        uint64_t lo = loadLE64(data + offset);
                        uint64_t hi = loadLE64(data + offset + 8);
                        offset += 16;
                        writeRegisterPacked(regs[r], lo, hi);
                    }
                }
            }
            }
        }
        else if (flg == GIF_FMT_REGLIST)
        {
            if (fastGeomEligible) // FEAT-RD38
            {
                bool allVertexOnly = true;
                bool hasVertexKick = false;
                for (uint32_t r = 0; r < nreg; ++r)
                {
                    const uint8_t reg = regs[r];
                    if (!rdIsPureVertexPackedReg(reg))
                        allVertexOnly = false;
                    if (reg == 0x04u || reg == 0x05u)
                        hasVertexKick = true;
                }
                const uint32_t totalItems = nloop * nreg;
                if (allVertexOnly)
                {
                    const uint32_t payloadBytes = totalItems * 8u;
                    const uint32_t padBytes = (totalItems & 1u) ? 8u : 0u;
                    if (offset + payloadBytes + padBytes > sizeBytes)
                        return;
                    offset += payloadBytes + padBytes;
                    s_rdFastGeomQwords.fetch_add((payloadBytes + padBytes) / 16u, std::memory_order_relaxed);
                }
                else
                {
                    uint64_t skippedItems = 0ull;
                    for (uint32_t loop = 0; loop < nloop; ++loop)
                    {
                        for (uint32_t r = 0; r < nreg; ++r)
                        {
                            if (offset + 8 > sizeBytes)
                                return;
                            const uint8_t reg = regs[r];
                            if (rdIsPureVertexPackedReg(reg))
                            {
                                offset += 8;
                                ++skippedItems;
                            }
                            else
                            {
                                writeRegisterUnlocked(reg, loadLE64(data + offset));
                                offset += 8;
                            }
                        }
                    }
                    if (totalItems & 1u)
                        offset += 8;
                    if (skippedItems != 0ull)
                        s_rdFastGeomQwords.fetch_add(skippedItems / 2ull, std::memory_order_relaxed);
                }
                if (hasVertexKick && (s_rdFastGeomLastSerial != s_rdCurSerial || m_stateDirty))
                {
                    s_rdFastGeomLastSerial = s_rdCurSerial;
                    refreshDrawBatch(0);
                    queueDraw(m_drawBatch);
                }
            }
            else
            {
            for (uint32_t loop = 0; loop < nloop; ++loop)
            {
                for (uint32_t r = 0; r < nreg; ++r)
                {
                    if (offset + 8 > sizeBytes)
                        return;
                    writeRegisterUnlocked(regs[r], loadLE64(data + offset));
                    offset += 8;
                }
            }
            if ((nloop * nreg) & 1)
                offset += 8;
            }
        }
        else if (flg == GIF_FMT_IMAGE)
        {
            uint32_t imageBytes = nloop * 16;
            if (offset + imageBytes > sizeBytes)
                imageBytes = sizeBytes - offset;
            processImageData(data + offset, imageBytes);
            offset += imageBytes;
        }

        if (ps2xRdActive() && ((tagLo >> 15) & 1ull) != 0ull) // FEAT-RD5 // FEAT-RD49
        {
            s_rdCurSerial = 0u;
            s_rdFastGeomLastSerial = 0u; // FEAT-RD38
        }

        if (s_gifStatOn)
        {
            const uint64_t gifStatTsc1 = __rdtsc();
            const uint32_t gifStatQwords = (offset - gifStatDataOffset) / 16u;
            recordGifStatTag(tagLo, tagHi, nloop, flg, nreg, pre, gifStatQwords, gifStatTsc1 - gifStatTsc0, gifStatTsc1);
        }
    }
}

bool GS::processNativePackedGIFPacket(const uint8_t *data, uint32_t sizeBytes)
{
    std::lock_guard<std::recursive_mutex> lock(m_stateMutex);
    if (!data || sizeBytes < 16u || !m_backend)
        return false;

    if (!validatePackedGifPacket(data, sizeBytes))
        return false;

    const bool processed = visitPackedGifPacket(data, sizeBytes, [&](const PackedGifPacketTag &tag)
                                                {
        m_curQ = 1.0f;

        recordGifTagDebugEventUnlocked(sizeBytes, tag.nloop, GIF_FMT_PACKED, tag.nreg);

        const bool pre = ((tag.lo >> 46u) & 1u) != 0u;
        if (pre)
            writeRegisterUnlocked(GS_REG_PRIM, (tag.lo >> 47u) & 0x7FFu);

        uint32_t offset = tag.payloadOffset;
        for (uint32_t loop = 0u; loop < tag.nloop; ++loop)
        {
            for (uint32_t r = 0u; r < tag.nreg; ++r)
            {
                const uint64_t lo = loadLE64(data + offset);
                const uint64_t hi = loadLE64(data + offset + 8u);
                offset += 16u;
                writeRegisterPacked(tag.regs[r], lo, hi);
            }
        }

        if (ps2xRdActive() && ((tag.lo >> 15u) & 1ull) != 0ull) // FEAT-RD5 // FEAT-RD49
            s_rdCurSerial = 0u;

        return true; });

    if (!processed)
        return false;

    ++m_nativePackedGIFPacketCount;
    return true;
}

void GS::uploadImageNative(uint64_t bitbltbuf,
                           uint64_t trxpos,
                           uint64_t trxreg,
                           uint64_t trxdir,
                           const uint8_t *data,
                           uint32_t sizeBytes)
{
    std::lock_guard<std::recursive_mutex> lock(m_stateMutex);
    uploadImageNativeUnlocked(bitbltbuf, trxpos, trxreg, trxdir, data, sizeBytes);
}

void GS::uploadImageNativeUnlocked(uint64_t bitbltbuf,
                                   uint64_t trxpos,
                                   uint64_t trxreg,
                                   uint64_t trxdir,
                                   const uint8_t *data,
                                   uint32_t sizeBytes)
{
    if (!data || sizeBytes == 0 || !m_backend)
        return;

    writeRegisterUnlocked(GS_REG_BITBLTBUF, bitbltbuf);
    writeRegisterUnlocked(GS_REG_TRXPOS, trxpos);
    writeRegisterUnlocked(GS_REG_TRXREG, trxreg);
    writeRegisterUnlocked(GS_REG_TRXDIR, trxdir);
    processImageData(data, sizeBytes);
    ++m_nativeImageUploadCount;
}

bool GS::tryProcessNativeImageUploadPacket(const uint8_t *data, uint32_t sizeBytes)
{
    constexpr uint32_t kSetupRegisters = 4u;
    constexpr uint32_t kPackedAdPayloadBytes = kSetupRegisters * 16u;
    constexpr uint64_t kPackedAdDescriptor = 0x0Eull;

    if (!data || sizeBytes < 16u + kPackedAdPayloadBytes + 16u)
        return false;

    const uint64_t setupTagLo = loadLE64(data);
    const uint64_t setupTagHi = loadLE64(data + 8u);
    const uint32_t setupNloop = static_cast<uint32_t>(setupTagLo & 0x7FFFu);
    const uint8_t setupFlg = static_cast<uint8_t>((setupTagLo >> 58u) & 0x3u);
    uint32_t setupNreg = static_cast<uint32_t>((setupTagLo >> 60u) & 0xFu);
    if (setupNreg == 0u)
        setupNreg = 16u;

    if (setupNloop != kSetupRegisters ||
        setupFlg != GIF_FMT_PACKED ||
        setupNreg != 1u ||
        (setupTagHi & 0xFull) != kPackedAdDescriptor)
    {
        return false;
    }

    uint64_t regs[kSetupRegisters] = {};
    uint32_t offset = 16u;
    constexpr uint8_t expectedRegs[kSetupRegisters] = {
        GS_REG_BITBLTBUF,
        GS_REG_TRXPOS,
        GS_REG_TRXREG,
        GS_REG_TRXDIR,
    };

    for (uint32_t i = 0; i < kSetupRegisters; ++i)
    {
        regs[i] = loadLE64(data + offset);
        const uint64_t reg = loadLE64(data + offset + 8u);
        if ((reg & 0xFFu) != expectedRegs[i])
            return false;
        offset += 16u;
    }

    const uint32_t trxdirMode = static_cast<uint32_t>(regs[3] & 0x3ull);
    const uint32_t rrw = static_cast<uint32_t>(regs[2] & 0xFFFull);
    const uint32_t rrh = static_cast<uint32_t>((regs[2] >> 32u) & 0xFFFull);
    if (trxdirMode != 0u || rrw == 0u || rrh == 0u)
        return false;

    if (offset + 16u > sizeBytes)
        return false;

    const uint64_t imageTagLo = loadLE64(data + offset);
    const uint8_t imageFlg = static_cast<uint8_t>((imageTagLo >> 58u) & 0x3u);
    const uint32_t imageNloop = static_cast<uint32_t>(imageTagLo & 0x7FFFu);
    if (imageFlg != GIF_FMT_IMAGE || imageNloop == 0u)
        return false;

    offset += 16u;
    const uint64_t imageBytes64 = static_cast<uint64_t>(imageNloop) * 16ull;
    if (imageBytes64 > 0xFFFFFFFFull)
        return false;
    const uint32_t imageBytes = static_cast<uint32_t>(imageBytes64);
    if (offset + imageBytes != sizeBytes)
        return false;

    uploadImageNativeUnlocked(regs[0], regs[1], regs[2], regs[3], data + offset, imageBytes);
    return true;
}

void GS::writeRegisterPacked(uint8_t regDesc, uint64_t lo, uint64_t hi)
{
    GwScope gwS(2); // PROBE-GW regs
    if (s_gifStatOn)
    {
        switch (regDesc)
        {
        case 0x01:
        case 0x02:
        case 0x03:
        case 0x04:
        case 0x05:
        case 0x0A:
        case 0x0C:
        case 0x0D:
            s_gifStatRegCounts[regDesc]++;
            break;
        default:
            break;
        }
    }

    switch (regDesc)
    {
    case 0x00:
        writeRegisterUnlocked(GS_REG_PRIM, lo & 0x7FF);
        break;
    case 0x01:
        m_curR = static_cast<uint8_t>(lo & 0xFF);
        m_curG = static_cast<uint8_t>((lo >> 32) & 0xFF);
        m_curB = static_cast<uint8_t>(hi & 0xFF);
        m_curA = static_cast<uint8_t>((hi >> 32) & 0xFF);
        break;
    case 0x02:
    {
        uint32_t sBits = static_cast<uint32_t>(lo & 0xFFFFFFFF);
        uint32_t tBits = static_cast<uint32_t>((lo >> 32) & 0xFFFFFFFF);
        uint32_t qBits = static_cast<uint32_t>(hi & 0xFFFFFFFF);
        std::memcpy(&m_curS, &sBits, 4);
        std::memcpy(&m_curT, &tBits, 4);
        std::memcpy(&m_curQ, &qBits, 4);
        if (m_curQ == 0.0f)
            m_curQ = 1.0f;
        break;
    }
    case 0x03:
        m_curU = static_cast<uint16_t>(lo & 0x3FFFu);
        m_curV = static_cast<uint16_t>((lo >> 32) & 0x3FFFu);
        break;
    case 0x04:
    {
        uint16_t x = static_cast<uint16_t>(lo & 0xFFFF);
        uint16_t y = static_cast<uint16_t>((lo >> 32) & 0xFFFF);
        uint32_t z = static_cast<uint32_t>((hi >> 4) & 0xFFFFFF);
        uint8_t f = static_cast<uint8_t>((hi >> 36) & 0xFF);
        bool adk = ((hi >> 47) & 1) != 0;
        PS2_IF_AGRESSIVE_LOGS({
            const uint32_t debugIndex = s_debugGsPackedVertexCount.fetch_add(1, std::memory_order_relaxed);
            if (debugIndex < 64u)
            {
                RUNTIME_LOG("[gs:packed-xyzf] idx=" << debugIndex
                                                    << " x=" << x
                                                    << " y=" << y
                                                    << " z=0x" << std::hex << z
                                                    << std::dec
                                                    << " fog=" << static_cast<uint32_t>(f)
                                                    << " kick=" << static_cast<uint32_t>(!adk ? 1u : 0u)
                                                    << " prim=" << static_cast<uint32_t>(m_prim.type)
                                                    << std::endl);
            }
        });
        GSVertex &vtx = m_vtxQueue[m_vtxCount % kMaxVerts];
        vtx.x = static_cast<float>(x) / 16.0f;
        vtx.y = static_cast<float>(y) / 16.0f;
        vtx.z = static_cast<float>(z);
        vtx.r = m_curR;
        vtx.g = m_curG;
        vtx.b = m_curB;
        vtx.a = m_curA;
        vtx.q = m_curQ;
        vtx.s = m_curS;
        vtx.t = m_curT;
        vtx.u = m_curU;
        vtx.v = m_curV;
        vtx.fog = f;
        if (s_leanVerifyRecord)
        {
            s_leanVerifyRecord->push_back({!adk, vtx});
        }
        vertexKick(!adk);
        break;
    }
    case 0x05:
    {
        uint16_t x = static_cast<uint16_t>(lo & 0xFFFF);
        uint16_t y = static_cast<uint16_t>((lo >> 32) & 0xFFFF);
        uint32_t z = static_cast<uint32_t>(hi & 0xFFFFFFFF);
        bool adk = ((hi >> 47) & 1) != 0;
        PS2_IF_AGRESSIVE_LOGS({
            const uint32_t debugIndex = s_debugGsPackedVertexCount.fetch_add(1, std::memory_order_relaxed);
            if (debugIndex < 64u)
            {
                RUNTIME_LOG("[gs:packed-xyz] idx=" << debugIndex
                                                   << " x=" << x
                                                   << " y=" << y
                                                   << " z=0x" << std::hex << z
                                                   << std::dec
                                                   << " kick=" << static_cast<uint32_t>(!adk ? 1u : 0u)
                                                   << " prim=" << static_cast<uint32_t>(m_prim.type)
                                                   << std::endl);
            }
        });
        GSVertex &vtx = m_vtxQueue[m_vtxCount % kMaxVerts];
        vtx.x = static_cast<float>(x) / 16.0f;
        vtx.y = static_cast<float>(y) / 16.0f;
        vtx.z = static_cast<float>(z);
        vtx.r = m_curR;
        vtx.g = m_curG;
        vtx.b = m_curB;
        vtx.a = m_curA;
        vtx.q = m_curQ;
        vtx.s = m_curS;
        vtx.t = m_curT;
        vtx.u = m_curU;
        vtx.v = m_curV;
        vtx.fog = m_curFog;
        if (s_leanVerifyRecord)
        {
            s_leanVerifyRecord->push_back({!adk, vtx});
        }
        vertexKick(!adk);
        break;
    }
    case 0x0A:
        m_curFog = static_cast<uint8_t>((hi >> 36) & 0xFF);
        break;
    case 0x0C:
    {
        PS2_IF_AGRESSIVE_LOGS({
            const uint32_t debugIndex = s_debugGsPackedVertexCount.fetch_add(1, std::memory_order_relaxed);
            if (debugIndex < 64u)
            {
                RUNTIME_LOG("[gs:packed-xyzf3] idx=" << debugIndex
                                                     << " x=" << static_cast<uint32_t>(lo & 0xFFFFu)
                                                     << " y=" << static_cast<uint32_t>((lo >> 32) & 0xFFFFu)
                                                     << " kick=0"
                                                     << " prim=" << static_cast<uint32_t>(m_prim.type)
                                                     << std::endl);
            }
        });
        GSVertex &vtx = m_vtxQueue[m_vtxCount % kMaxVerts];
        vtx.x = static_cast<float>(lo & 0xFFFF) / 16.0f;
        vtx.y = static_cast<float>((lo >> 32) & 0xFFFF) / 16.0f;
        vtx.z = static_cast<float>((hi >> 4) & 0xFFFFFF);
        vtx.r = m_curR;
        vtx.g = m_curG;
        vtx.b = m_curB;
        vtx.a = m_curA;
        vtx.q = m_curQ;
        vtx.s = m_curS;
        vtx.t = m_curT;
        vtx.u = m_curU;
        vtx.v = m_curV;
        vtx.fog = static_cast<uint8_t>((hi >> 36) & 0xFF);
        vertexKick(false);
        break;
    }
    case 0x0D:
    {
        PS2_IF_AGRESSIVE_LOGS({
            const uint32_t debugIndex = s_debugGsPackedVertexCount.fetch_add(1, std::memory_order_relaxed);
            if (debugIndex < 64u)
            {
                RUNTIME_LOG("[gs:packed-xyz3] idx=" << debugIndex
                                                    << " x=" << static_cast<uint32_t>(lo & 0xFFFFu)
                                                    << " y=" << static_cast<uint32_t>((lo >> 32) & 0xFFFFu)
                                                    << " kick=0"
                                                    << " prim=" << static_cast<uint32_t>(m_prim.type)
                                                    << std::endl);
            }
        });
        GSVertex &vtx = m_vtxQueue[m_vtxCount % kMaxVerts];
        vtx.x = static_cast<float>(lo & 0xFFFF) / 16.0f;
        vtx.y = static_cast<float>((lo >> 32) & 0xFFFF) / 16.0f;
        vtx.z = static_cast<float>(hi & 0xFFFFFFFF);
        vtx.r = m_curR;
        vtx.g = m_curG;
        vtx.b = m_curB;
        vtx.a = m_curA;
        vtx.q = m_curQ;
        vtx.s = m_curS;
        vtx.t = m_curT;
        vtx.u = m_curU;
        vtx.v = m_curV;
        vtx.fog = m_curFog;
        vertexKick(false);
        break;
    }
    case 0x0E:
    {
        uint8_t addr = static_cast<uint8_t>(hi & 0xFF);
        writeRegisterUnlocked(addr, lo);
        break;
    }
    case 0x0F:
        break;
    default:
        writeRegisterUnlocked(regDesc, lo);
        break;
    }
}

void GS::writeRegister(uint8_t regAddr, uint64_t value)
{
    std::lock_guard<std::recursive_mutex> lock(m_stateMutex);
    struct RunFlush { const GS *g; ~RunFlush() { g->flushPendingDraws(); } } runFlush{this}; // PERF-GR
    writeRegisterUnlocked(regAddr, value);
}

void GS::writeRegisterUnlocked(uint8_t regAddr, uint64_t value)
{
    GwScope gwS(2); // PROBE-GW regs
    if (s_gifStatOn)
    {
        s_gifStatRegCounts[regAddr]++;
    }
#if defined(PS2X_PROBE_AE) || 1
    if (probe_ae::isEnabled()) {
        probe_ae::onGsWriteRegister(regAddr, value);
    }
#endif
    const bool interestingReg =
        regAddr == GS_REG_PRIM ||
        regAddr == GS_REG_RGBAQ ||
        regAddr == GS_REG_ST ||
        regAddr == GS_REG_UV ||
        regAddr == GS_REG_XYZ2 ||
        regAddr == GS_REG_XYZ3 ||
        regAddr == GS_REG_XYZF2 ||
        regAddr == GS_REG_XYZF3 ||
        regAddr == GS_REG_TEX0_1 ||
        regAddr == GS_REG_TEX0_2 ||
        regAddr == GS_REG_TEX2_1 ||
        regAddr == GS_REG_TEX2_2 ||
        regAddr == GS_REG_TEXCLUT ||
        regAddr == GS_REG_TEXA ||
        regAddr == GS_REG_XYOFFSET_1 ||
        regAddr == GS_REG_XYOFFSET_2 ||
        regAddr == GS_REG_SCISSOR_1 ||
        regAddr == GS_REG_SCISSOR_2 ||
        regAddr == GS_REG_FRAME_1 ||
        regAddr == GS_REG_FRAME_2 ||
        regAddr == GS_REG_ALPHA_1 ||
        regAddr == GS_REG_ALPHA_2 ||
        regAddr == GS_REG_TEST_1 ||
        regAddr == GS_REG_TEST_2 ||
        regAddr == GS_REG_BITBLTBUF ||
        regAddr == GS_REG_TRXPOS ||
        regAddr == GS_REG_TRXREG ||
        regAddr == GS_REG_TRXDIR;

    PS2_IF_AGRESSIVE_LOGS({
        if (interestingReg)
        {
            const uint32_t debugIndex = s_debugGsRegisterCount.fetch_add(1, std::memory_order_relaxed);
            if (isVerboseLog() && debugIndex < 128u)
            {
                RUNTIME_LOG("[gs:reg] idx=" << debugIndex
                                            << " reg=0x" << std::hex << static_cast<uint32_t>(regAddr)
                                            << " value=0x" << value
                                            << std::dec
                                            << std::endl);
            }
        }
    });

    const bool isCopyRelevantReg =
        regAddr == GS_REG_PRIM ||
        regAddr == GS_REG_TEX0_2 ||
        regAddr == GS_REG_TEX1_2 ||
        regAddr == GS_REG_ALPHA_2 ||
        regAddr == GS_REG_TEST_2 ||
        regAddr == GS_REG_PABE ||
        regAddr == GS_REG_FRAME_2 ||
        regAddr == GS_REG_XYOFFSET_2 ||
        regAddr == GS_REG_SCISSOR_2;
    PS2_IF_AGRESSIVE_LOGS({
        if (isVerboseLog() && isCopyRelevantReg &&
            s_debugCopyRegCount.fetch_add(1u, std::memory_order_relaxed) < 64u)
        {
            RUNTIME_LOG("[gs:copy-reg] reg=0x"
                        << std::hex << static_cast<uint32_t>(regAddr)
                        << " value=0x" << value
                        << std::dec
                        << " primCtxt=" << static_cast<uint32_t>(m_prim.ctxt)
                        << " ctx0fbp=" << m_ctx[0].frame.fbp
                        << " ctx1fbp=" << m_ctx[1].frame.fbp
                        << std::endl);
        }
    });

    switch (regAddr) // PERF-GR: anything but per-vertex data can change the draw state
    {
    case GS_REG_RGBAQ: case GS_REG_ST: case GS_REG_UV: case GS_REG_XYZF2: case GS_REG_XYZ2:
    case GS_REG_XYZF3: case GS_REG_XYZ3: case GS_REG_FOG:
        break;
    default:
        m_stateDirty = true;
        break;
    }

    switch (regAddr)
    {
    case GS_REG_PRIM:
    {
        s_uiCurLayer = (((value >> 40) & 0xFFu) == 0xA5u) ? static_cast<uint32_t>((value >> 32) & 0xFFu) : 0xFFu; // FIX-UI2
        m_primRegister = decodePrimRegister(value);
        if (m_prmodecont)
        {
            m_prim = m_primRegister;
        }
        else
        {
            // PRIM always selects the primitive topology. With AC=0, all
            // rendering attributes remain sourced from PRMODE.
            m_prim.type = m_primRegister.type;
        }
        m_vtxCount = 0;
        m_vtxIndex = 0;
        break;
    }
    case GS_REG_RGBAQ:
    {
        m_curR = static_cast<uint8_t>(value & 0xFF);
        m_curG = static_cast<uint8_t>((value >> 8) & 0xFF);
        m_curB = static_cast<uint8_t>((value >> 16) & 0xFF);
        m_curA = static_cast<uint8_t>((value >> 24) & 0xFF);
        uint32_t qBits = static_cast<uint32_t>((value >> 32) & 0xFFFFFFFF);
        std::memcpy(&m_curQ, &qBits, 4);
        if (m_curQ == 0.0f)
            m_curQ = 1.0f;
        break;
    }
    case GS_REG_ST:
    {
        uint32_t sBits = static_cast<uint32_t>(value & 0xFFFFFFFF);
        uint32_t tBits = static_cast<uint32_t>((value >> 32) & 0xFFFFFFFF);
        std::memcpy(&m_curS, &sBits, 4);
        std::memcpy(&m_curT, &tBits, 4);
        break;
    }
    case GS_REG_UV:
    {
        m_curU = static_cast<uint16_t>(value & 0x3FFFu);
        m_curV = static_cast<uint16_t>((value >> 16) & 0x3FFFu);
        break;
    }
    case GS_REG_XYZF2:
    case GS_REG_XYZF3:
    {
        GSVertex &vtx = m_vtxQueue[m_vtxCount % kMaxVerts];
        vtx.x = static_cast<float>(value & 0xFFFF) / 16.0f;
        vtx.y = static_cast<float>((value >> 16) & 0xFFFF) / 16.0f;
        vtx.z = static_cast<double>((value >> 32) & 0xFFFFFF);
        vtx.fog = static_cast<uint8_t>((value >> 56) & 0xFF);
        vtx.r = m_curR;
        vtx.g = m_curG;
        vtx.b = m_curB;
        vtx.a = m_curA;
        vtx.q = m_curQ;
        vtx.s = m_curS;
        vtx.t = m_curT;
        vtx.u = m_curU;
        vtx.v = m_curV;
        vertexKick(regAddr == GS_REG_XYZF2);
        break;
    }
    case GS_REG_XYZ2:
    case GS_REG_XYZ3:
    {
        GSVertex &vtx = m_vtxQueue[m_vtxCount % kMaxVerts];
        vtx.x = static_cast<float>(value & 0xFFFF) / 16.0f;
        vtx.y = static_cast<float>((value >> 16) & 0xFFFF) / 16.0f;
        vtx.z = static_cast<double>((value >> 32) & 0xFFFFFFFF);
        vtx.r = m_curR;
        vtx.g = m_curG;
        vtx.b = m_curB;
        vtx.a = m_curA;
        vtx.q = m_curQ;
        vtx.s = m_curS;
        vtx.t = m_curT;
        vtx.u = m_curU;
        vtx.v = m_curV;
        vtx.fog = m_curFog;
        vertexKick(regAddr == GS_REG_XYZ2);
        break;
    }
    case GS_REG_TEX0_1:
    case GS_REG_TEX0_2:
    {
        int ci = (regAddr == GS_REG_TEX0_2) ? 1 : 0;
        auto &t = m_ctx[ci].tex0;
        t.tbp0 = static_cast<uint32_t>(value & 0x3FFF);
        t.tbw = static_cast<uint8_t>((value >> 14) & 0x3F);
        t.psm = static_cast<uint8_t>((value >> 20) & 0x3F);
        t.tw = static_cast<uint8_t>((value >> 26) & 0xF);
        t.th = static_cast<uint8_t>((value >> 30) & 0xF);
        t.tcc = static_cast<uint8_t>((value >> 34) & 0x1);
        t.tfx = static_cast<uint8_t>((value >> 35) & 0x3);
        t.cbp = static_cast<uint32_t>((value >> 37) & 0x3FFF);
        t.cpsm = static_cast<uint8_t>((value >> 51) & 0xF);
        t.csm = static_cast<uint8_t>((value >> 55) & 0x1);
        t.csa = static_cast<uint8_t>((value >> 56) & 0x1F);
        t.cld = static_cast<uint8_t>((value >> 61) & 0x7);
        (flushPendingDraws(), m_backend.get())->LoadClut(t, m_texclut);
        break;
    }
    case GS_REG_CLAMP_1:
    case GS_REG_CLAMP_2:
    {
        int ci = (regAddr == GS_REG_CLAMP_2) ? 1 : 0;
        m_ctx[ci].clamp = value;
        break;
    }
    case GS_REG_FOG:
        m_curFog = static_cast<uint8_t>((value >> 56) & 0xFF);
        break;
    case GS_REG_TEX1_1:
    case GS_REG_TEX1_2:
    {
        int ci = (regAddr == GS_REG_TEX1_2) ? 1 : 0;
        m_ctx[ci].tex1 = value;
        break;
    }
    case GS_REG_TEX2_1:
    case GS_REG_TEX2_2:
    {
        int ci = (regAddr == GS_REG_TEX2_2) ? 1 : 0;
        auto &t = m_ctx[ci].tex0;
        t.psm = static_cast<uint8_t>((value >> 20) & 0x3F);
        t.cbp = static_cast<uint32_t>((value >> 37) & 0x3FFF);
        t.cpsm = static_cast<uint8_t>((value >> 51) & 0xF);
        t.csm = static_cast<uint8_t>((value >> 55) & 0x1);
        t.csa = static_cast<uint8_t>((value >> 56) & 0x1F);
        t.cld = static_cast<uint8_t>((value >> 61) & 0x7);
        (flushPendingDraws(), m_backend.get())->LoadClut(t, m_texclut);
        break;
    }
    case GS_REG_XYOFFSET_1:
    case GS_REG_XYOFFSET_2:
    {
        int ci = (regAddr == GS_REG_XYOFFSET_2) ? 1 : 0;
        m_ctx[ci].xyoffset.ofx = static_cast<uint16_t>(value & 0xFFFF);
        m_ctx[ci].xyoffset.ofy = static_cast<uint16_t>((value >> 32) & 0xFFFF);
        break;
    }
    case GS_REG_PRMODECONT:
    {
        m_prmodecont = (value & 1) != 0;
        const GSPrimType type = m_primRegister.type;
        m_prim = m_prmodecont ? m_primRegister : m_prmodeRegister;
        m_prim.type = type;
        break;
    }
    case GS_REG_PRMODE:
    {
        m_prmodeRegister = decodePrimRegister(value);
        if (!m_prmodecont)
        {
            const GSPrimType type = m_primRegister.type;
            m_prim = m_prmodeRegister;
            m_prim.type = type;
        }
        break;
    }
    case GS_REG_TEXCLUT:
        m_texclut.cbw = static_cast<uint8_t>(value & 0x3Fu);
        m_texclut.cou = static_cast<uint8_t>((value >> 6) & 0x3Fu);
        m_texclut.cov = static_cast<uint16_t>((value >> 12) & 0x3FFu);
        break;
    case GS_REG_SCISSOR_1:
    case GS_REG_SCISSOR_2:
    {
        int ci = (regAddr == GS_REG_SCISSOR_2) ? 1 : 0;
        m_ctx[ci].scissor.x0 = static_cast<uint16_t>(value & 0x7FF);
        m_ctx[ci].scissor.x1 = static_cast<uint16_t>((value >> 16) & 0x7FF);
        m_ctx[ci].scissor.y0 = static_cast<uint16_t>((value >> 32) & 0x7FF);
        m_ctx[ci].scissor.y1 = static_cast<uint16_t>((value >> 48) & 0x7FF);
        break;
    }
    case GS_REG_ALPHA_1:
    case GS_REG_ALPHA_2:
    {
        int ci = (regAddr == GS_REG_ALPHA_2) ? 1 : 0;
        m_ctx[ci].alpha = value;
        break;
    }
    case GS_REG_TEST_1:
    case GS_REG_TEST_2:
    {
        int ci = (regAddr == GS_REG_TEST_2) ? 1 : 0;
        m_ctx[ci].test = value;
        break;
    }
    case GS_REG_FRAME_1:
    case GS_REG_FRAME_2:
    {
        int ci = (regAddr == GS_REG_FRAME_2) ? 1 : 0;
        m_ctx[ci].frame.fbp = static_cast<uint32_t>(value & 0x1FF);
        m_ctx[ci].frame.fbw = static_cast<uint32_t>((value >> 16) & 0x3F);
        m_ctx[ci].frame.psm = static_cast<uint8_t>((value >> 24) & 0x3F);
        m_ctx[ci].frame.fbmsk = static_cast<uint32_t>((value >> 32) & 0xFFFFFFFF);
        break;
    }
    case GS_REG_ZBUF_1:
    case GS_REG_ZBUF_2:
    {
        int ci = (regAddr == GS_REG_ZBUF_2) ? 1 : 0;
        m_ctx[ci].zbuf.zbp = value & 0x1FF;
        m_ctx[ci].zbuf.psm = ((value >> 24) & 0xF) | 0x30;
        m_ctx[ci].zbuf.zmask = (value >> 32) & 1;
        break;
    }
    case GS_REG_FBA_1:
    case GS_REG_FBA_2:
    {
        int ci = (regAddr == GS_REG_FBA_2) ? 1 : 0;
        m_ctx[ci].fba = value;
        break;
    }
    case GS_REG_BITBLTBUF:
    {
        m_bitbltbuf.sbp = static_cast<uint32_t>(value & 0x3FFF);
        m_bitbltbuf.sbw = static_cast<uint8_t>((value >> 16) & 0x3F);
        m_bitbltbuf.spsm = static_cast<uint8_t>((value >> 24) & 0x3F);
        m_bitbltbuf.dbp = static_cast<uint32_t>((value >> 32) & 0x3FFF);
        m_bitbltbuf.dbw = static_cast<uint8_t>((value >> 48) & 0x3F);
        m_bitbltbuf.dpsm = static_cast<uint8_t>((value >> 56) & 0x3F);
        break;
    }
    case GS_REG_TRXPOS:
    {
        m_trxpos.ssax = static_cast<uint16_t>(value & 0x7FF);
        m_trxpos.ssay = static_cast<uint16_t>((value >> 16) & 0x7FF);
        m_trxpos.dsax = static_cast<uint16_t>((value >> 32) & 0x7FF);
        m_trxpos.dsay = static_cast<uint16_t>((value >> 48) & 0x7FF);
        m_trxpos.dir = static_cast<uint8_t>((value >> 59) & 0x3);
        break;
    }
    case GS_REG_TRXREG:
    {
        m_trxreg.rrw = static_cast<uint16_t>(value & 0xFFF);
        m_trxreg.rrh = static_cast<uint16_t>((value >> 32) & 0xFFF);
        break;
    }
    case GS_REG_TRXDIR:
    {
        m_trxdir = static_cast<uint32_t>(value & 0x3);
        if ((m_trxdir == 0u || m_trxdir == 2u) && ps2xRdActive()) // FEAT-RD5b // FEAT-RD49 host->local and local->local (covers uploadImageNativeUnlocked + BeginTransfer)
        {
            RdpScope rdpS(2); // PROBE-RDP
            rdMarkDest(m_bitbltbuf.dpsm, m_bitbltbuf.dbp, m_bitbltbuf.dbw, m_trxpos.dsax, m_trxpos.dsay, m_trxreg.rrw, m_trxreg.rrh);
        }

        if (m_backend)
        {
            if (s_hasDeferredDisplayCopy)
            {
                const uint32_t defDstFbp = s_deferredDisplayCopyBatch.state.context.frame.fbp;
                const uint32_t defDstFbw = s_deferredDisplayCopyBatch.state.context.frame.fbw;
                // direction: 0 = host to local, 1 = local to host, 2 = local to local
                if (m_trxdir == 1) // local to host reads from sbp
                {
                    if (frameOverlaps(m_bitbltbuf.sbp, m_bitbltbuf.sbw, defDstFbp, defDstFbw))
                        flushDeferredOrdered();
                }
                else if (m_trxdir == 2) // local to local reads sbp, writes dbp
                {
                    if (frameOverlaps(m_bitbltbuf.sbp, m_bitbltbuf.sbw, defDstFbp, defDstFbw) ||
                        frameOverlaps(m_bitbltbuf.dbp, m_bitbltbuf.dbw, defDstFbp, defDstFbw))
                        flushDeferredOrdered();
                }
                else if (m_trxdir == 0) // host to local writes to dbp
                {
                    if (frameOverlaps(m_bitbltbuf.dbp, m_bitbltbuf.dbw, defDstFbp, defDstFbw))
                        flushDeferredOrdered();
                }
            }

            GSTransferCommand command{};
            command.bitbltbuf = m_bitbltbuf;
            command.trxpos = m_trxpos;
            command.trxreg = m_trxreg;
            command.direction = m_trxdir;
            (flushPendingDraws(), m_backend.get())->BeginTransfer(command);
        }
        recordTransferDebugEventUnlocked();
        break;
    }
    case GS_REG_HWREG:
    {
        uint8_t buf[8];
        std::memcpy(buf, &value, 8);
        processImageData(buf, 8);
        break;
    }
    case GS_REG_PABE:
        m_pabe = (value & 1u) != 0u;
        break;
    case GS_REG_FOGCOL:
        m_fogR = static_cast<uint8_t>(value & 0xFFu);
        m_fogG = static_cast<uint8_t>((value >> 8) & 0xFFu);
        m_fogB = static_cast<uint8_t>((value >> 16) & 0xFFu);
        break;
    case GS_REG_TEXFLUSH:
        if (m_backend)
            (flushPendingDraws(), m_backend.get())->TextureFlush();
        break;
    case GS_REG_SCANMSK:
        m_scanmsk = value;
        break;
    case GS_REG_DIMX:
        m_dimx = value;
        break;
    case GS_REG_DTHE:
        m_dthe = value;
        break;
    case GS_REG_COLCLAMP:
        m_colclamp = value;
        break;
    case GS_REG_MIPTBP1_1:
    case GS_REG_MIPTBP1_2:
    {
        const int ci = (regAddr == GS_REG_MIPTBP1_2) ? 1 : 0;
        m_ctx[ci].miptbp1 = value;
        break;
    }
    case GS_REG_MIPTBP2_1:
    case GS_REG_MIPTBP2_2:
    {
        const int ci = (regAddr == GS_REG_MIPTBP2_2) ? 1 : 0;
        m_ctx[ci].miptbp2 = value;
        break;
    }
    case GS_REG_TEXA:
    {
        m_texa.ta0 = static_cast<uint8_t>(value & 0xFFu);
        m_texa.aem = ((value >> 15) & 0x1u) != 0u;
        m_texa.ta1 = static_cast<uint8_t>((value >> 32) & 0xFFu);
        PS2_IF_AGRESSIVE_LOGS({
            const uint32_t texaIndex = s_debugTexaWriteCount.fetch_add(1u, std::memory_order_relaxed);
            if (texaIndex < 24u)
            {
                RUNTIME_LOG("[gs:texa] idx=" << texaIndex
                                             << " value=0x" << std::hex << value
                                             << " ta0=0x" << ((value >> 0) & 0xFFu)
                                             << " aem=" << ((value >> 15) & 0x1u)
                                             << " ta1=0x" << ((value >> 32) & 0xFFu)
                                             << std::dec
                                             << std::endl);
            }
        });
        break;
    }
    case GS_REG_SIGNAL:
    {
        if (m_privRegs)
        {
            uint32_t id = static_cast<uint32_t>(value & 0xFFFFFFFF);
            uint32_t mask = static_cast<uint32_t>(value >> 32);
            uint32_t lo = static_cast<uint32_t>(m_privRegs->siglblid & 0xFFFFFFFF);
            lo = (lo & ~mask) | (id & mask);
            m_privRegs->siglblid = (m_privRegs->siglblid & 0xFFFFFFFF00000000ULL) | lo;
            m_privRegs->csr.fetch_or(0x1);
        }
        break;
    }
    case GS_REG_FINISH:
    {
        if (m_backend)
        {
            (flushPendingDraws(), m_backend.get())->Flush();
            m_backend->Sync(GSSyncReason::Finish);
        }
        if (m_privRegs)
            m_privRegs->csr.fetch_or(0x2);
        break;
    }
    case GS_REG_LABEL:
    {
        if (m_privRegs)
        {
            uint32_t id = static_cast<uint32_t>(value & 0xFFFFFFFF);
            uint32_t mask = static_cast<uint32_t>(value >> 32);
            uint32_t hi = static_cast<uint32_t>(m_privRegs->siglblid >> 32);
            hi = (hi & ~mask) | (id & mask);
            m_privRegs->siglblid = (static_cast<uint64_t>(hi) << 32) | (m_privRegs->siglblid & 0xFFFFFFFF);
        }
        break;
    }
    case 0x59:
        if (m_privRegs)
            m_privRegs->dispfb1 = value;
        rdNoteDispFbp(value); // FEAT-RD19
        break;
    case 0x5a:
        if (m_privRegs)
            m_privRegs->display1 = value;
        break;
    case 0x5b:
        if (m_privRegs)
            m_privRegs->dispfb2 = value;
        rdNoteDispFbp(value); // FEAT-RD19
        break;
    case 0x5c:
        if (m_privRegs)
            m_privRegs->display2 = value;
        break;
    case 0x5f:
        if (m_privRegs)
            m_privRegs->bgcolor = value;
        break;
    case 0x7f: // FEAT-RD5
        if (ps2xRdActive()) // FEAT-RD49
        {
            RdpScope rdpS(3); // PROBE-RDP
            s_rdCurSerial = static_cast<uint32_t>(value & 0xFFFFFFFFull);
            if (s_rdCurSerial != 0u) // FEAT-RD8
                s_rdLastNonZeroSerial = s_rdCurSerial;
        }
        else
        {
            s_rdCurSerial = 0u; // FEAT-RD49
            if (rdViewOnFast() && (value & 0x40000000ull) != 0ull) // FEAT-RD49: keep stage-transition detector alive while forced // PERF-PF1
                s_rdFrameHasGeom.store(true, std::memory_order_relaxed);
        }
        break;
    default:
        break;
    }

    recordRegisterDebugEventUnlocked(regAddr, value);
}

void GS::vertexKick(bool drawing)
{
    GwScope gwS(3); // PROBE-GW kicks
    ++m_vtxCount;
    ++m_vtxIndex;

    PS2_IF_AGRESSIVE_LOGS({
        const uint32_t debugIndex = s_debugGsVertexKickCount.fetch_add(1, std::memory_order_relaxed);
        if (isVerboseLog() && debugIndex < 96u)
        {
            RUNTIME_LOG("[gs:kick] idx=" << debugIndex
                                         << " drawing=" << static_cast<uint32_t>(drawing ? 1u : 0u)
                                         << " prim=" << static_cast<uint32_t>(m_prim.type)
                                         << " vtxCount=" << m_vtxCount
                                         << std::endl);
        }
    });

    int needed = 0;
    switch (m_prim.type)
    {
    case GS_PRIM_POINT:
        needed = 1;
        break;
    case GS_PRIM_LINE:
        needed = 2;
        break;
    case GS_PRIM_LINESTRIP:
        needed = 2;
        break;
    case GS_PRIM_TRIANGLE:
        needed = 3;
        break;
    case GS_PRIM_TRISTRIP:
        needed = 3;
        break;
    case GS_PRIM_TRIFAN:
        needed = 3;
        break;
    case GS_PRIM_SPRITE:
        needed = 2;
        break;
    default:
        return;
    }

    if (m_vtxCount < needed)
        return;

    if (drawing && m_backend)
    {
        const bool lean = isGsLeanEnabled();
        const uint64_t gqT0 = lean ? 0ull : __rdtsc(); // PROBE-GQ2
        refreshDrawBatch(needed); // PERF-GR
        GSPrimitiveBatch &batch = m_drawBatch;
        if (!lean || (m_hasPreferredDisplaySource && batch.state.context.frame.fbp == m_preferredDisplayDestFbp) ||
            (batch.state.prim.type == GS_PRIM_SPRITE && batch.vertexCount >= 2u))
        {
            if (batch.state.prim.type == GS_PRIM_SPRITE && batch.vertexCount >= 2u) // PERF-GB: populate batch.vertices only when needed
            {
                batch.vertices[0] = m_vtxQueue[0];
                batch.vertices[1] = m_vtxQueue[1];
                batch.vertices[2] = GSVertex{};
            }
            updatePreferredDisplaySourceForDraw(batch);
        }
        if (!lean)
            g_gqBuild.fetch_add(__rdtsc() - gqT0, std::memory_order_relaxed);

        bool skipBatch = false;
        if (m_hasPreferredDisplaySource &&
            batch.state.prim.type == GS_PRIM_SPRITE &&
            batch.state.context.frame.fbp == m_preferredDisplayDestFbp &&
            batch.state.context.tex0.tbp0 == m_preferredDisplaySourceFrame.fbp &&
            isSkipDisplayCopyEnabled())
        {
            if (s_hasDeferredDisplayCopy &&
                s_deferredDisplayCopyBatch.state.context.frame.fbp != batch.state.context.frame.fbp)
            {
                flushDeferredOrdered();
            }
            if (batch.vertexCount < 2u) // PERF-GB: ensure deferred display copy batch has vertices
            {
                for (int i = 0; i < 3; ++i)
                    batch.vertices[static_cast<size_t>(i)] = (i < batch.vertexCount) ? m_vtxQueue[i] : GSVertex{};
            }
            s_deferredDisplayCopyBatch = batch;
            s_hasDeferredDisplayCopy = true;
            skipBatch = true;
            s_coSkipped.fetch_add(1u, std::memory_order_relaxed);
        }

        if (!skipBatch)
        {
            if (s_hasDeferredDisplayCopy)
            {
                const uint32_t defDstFbp = s_deferredDisplayCopyBatch.state.context.frame.fbp;
                const uint32_t defDstFbw = s_deferredDisplayCopyBatch.state.context.frame.fbw;

                // (a) another draw whose ctx.frame.fbp == the stored destination fbp
                // (b) any draw that reads the destination fbp (tex0.tbp0 overlapping defDstFbp)
                if (batch.state.context.frame.fbp == defDstFbp ||
                    (batch.state.prim.tme && frameOverlaps(batch.state.context.tex0.tbp0, batch.state.context.tex0.tbw, defDstFbp, defDstFbw)))
                {
                    flushDeferredOrdered();
                }
            }
            queueDraw(batch); // PERF-GR
        }

        if (!lean || gsDebugHistoryEnabled())
        {
            recordDrawDebugEventUnlocked(needed);
        }

        // PROBE-INTERP: per-draw log for the frame-interpolation feasibility study (PS2X_GS_INTERP_PROBE=1, file logs/interp_probe.txt)
        if (s_interpProbeActive)
        {
            static uint32_t s_ipLines = 0;
            if (s_ip && s_ipLines < 1500000u)
            {
                ++s_ipLines;
                std::fprintf(s_ip, "D %llu %u %u %u %u %u", static_cast<unsigned long long>(g_hostPresentSeq.load(std::memory_order_relaxed)),
                             static_cast<unsigned>(m_prim.type), static_cast<unsigned>(batch.state.prim.tme),
                             static_cast<unsigned>(batch.state.context.tex0.tbp0), static_cast<unsigned>(batch.state.context.frame.fbp), static_cast<unsigned>(needed));
                for (int vi = 0; vi < needed && vi < 3; ++vi)
                    std::fprintf(s_ip, " %.2f %.2f %.0f", m_vtxQueue[vi].x, m_vtxQueue[vi].y, m_vtxQueue[vi].z); // PERF-GB
                std::fputc('\n', s_ip);
                if ((s_ipLines & 0x3FFFu) == 0)
                    std::fflush(s_ip);
            }
        }
    }

    switch (m_prim.type)
    {
    case GS_PRIM_LINE:
    case GS_PRIM_TRIANGLE:
    case GS_PRIM_SPRITE:
    case GS_PRIM_POINT:
        m_vtxCount = 0;
        break;
    case GS_PRIM_LINESTRIP:
        m_vtxQueue[0] = m_vtxQueue[1];
        m_vtxCount = 1;
        break;
    case GS_PRIM_TRISTRIP:
        m_vtxQueue[0] = m_vtxQueue[1];
        m_vtxQueue[1] = m_vtxQueue[2];
        m_vtxCount = 2;
        break;
    case GS_PRIM_TRIFAN:
        m_vtxQueue[1] = m_vtxQueue[2];
        m_vtxCount = 2;
        break;
    default:
        m_vtxCount = 0;
        break;
    }
}

void GS::processImageData(const uint8_t *data, uint32_t sizeBytes)
{
    GwScope gwS(4); // PROBE-GW image
    if (g_gwOn) { ps2_gw_count(1, sizeBytes); ps2_iu_xfer(sizeBytes); } // PROBE-GW PROBE-IU
    if (m_backend)
        (flushPendingDraws(), m_backend.get())->UploadImage(data, sizeBytes);
}


bool GS::clearFramebufferContext(uint32_t contextIndex, uint32_t rgba)
{
    std::lock_guard<std::recursive_mutex> lock(m_stateMutex);
    return m_backend && (flushPendingDraws(), m_backend.get())->ClearFramebuffer(m_ctx[(contextIndex != 0u) ? 1 : 0], rgba);
}

bool GS::clearActiveFramebuffer(uint32_t rgba)
{
    std::lock_guard<std::recursive_mutex> lock(m_stateMutex);
    return m_backend && (flushPendingDraws(), m_backend.get())->ClearFramebuffer(activeContext(), rgba);
}

uint32_t GS::consumeLocalToHostBytes(uint8_t *dst, uint32_t maxBytes)
{
    std::lock_guard<std::recursive_mutex> lock(m_stateMutex);
    return m_backend ? (flushPendingDraws(), m_backend.get())->ConsumeLocalToHostBytes(dst, maxBytes) : 0u;
}

void GS::setRasterBackend(std::unique_ptr<GSRasterBackend> backend)
{
    if (!backend)
        backend = makeDefaultRasterBackend();

    std::lock_guard<std::recursive_mutex> lock(m_stateMutex);
    std::lock_guard<std::mutex> backendLock(m_backendLifetimeMutex);
    if (m_backend)
    {
        (flushPendingDraws(), m_backend.get())->Flush();
        m_backend->Sync(GSSyncReason::Reset);

        // The external 4 MiB GS allocation is the backend hand-off format.
        // This keeps hot backend replacement deterministic even when a future
        // GPU backend keeps a private/mirrored local-memory representation.
        if (m_localMemoryStorage && m_localMemorySize != 0u)
        {
            std::vector<uint8_t> localMemory;
            m_backend->SnapshotVram(localMemory);
            const size_t bytes = std::min<size_t>(localMemory.size(), m_localMemorySize);
            if (bytes != 0u)
                std::memcpy(m_localMemoryStorage, localMemory.data(), bytes);
        }
    }

    m_backend = std::move(backend);
    m_stateDirty = true;
    m_backend->Initialize(m_localMemoryStorage, m_localMemorySize);
}

uint32_t GS::ReadVram(uint32_t psm, uint32_t base, uint32_t bw, uint32_t x, uint32_t y) const
{
    std::lock_guard<std::recursive_mutex> lock(m_stateMutex);
    return m_backend ? (flushPendingDraws(), m_backend.get())->ReadVram(psm, base, bw, x, y) : 0u;
}

void GS::WriteVram(uint32_t psm, uint32_t base, uint32_t bw, uint32_t x, uint32_t y, uint32_t value)
{
    std::lock_guard<std::recursive_mutex> lock(m_stateMutex);
    if (m_backend)
        (flushPendingDraws(), m_backend.get())->WriteVram(psm, base, bw, x, y, value);
}

namespace // PERF-GB
{
bool isGsRedundOptEnabled()
{
    static const bool s_enabled = []() {
        const char *e = std::getenv("PS2X_GS_REDUND");
        return !e || e[0] != '0';
    }();
    return s_enabled;
}

bool drawStateEqual(const GSDrawState &a, const GSDrawState &b)
{
    const GSContext &ca = a.context;
    const GSContext &cb = b.context;
    return a.prim.type == b.prim.type &&
           a.prim.iip == b.prim.iip &&
           a.prim.tme == b.prim.tme &&
           a.prim.fge == b.prim.fge &&
           a.prim.abe == b.prim.abe &&
           a.prim.aa1 == b.prim.aa1 &&
           a.prim.fst == b.prim.fst &&
           a.prim.ctxt == b.prim.ctxt &&
           a.prim.fix == b.prim.fix &&
           ca.frame.fbp == cb.frame.fbp &&
           ca.frame.fbw == cb.frame.fbw &&
           ca.frame.psm == cb.frame.psm &&
           ca.frame.fbmsk == cb.frame.fbmsk &&
           ca.zbuf.zbp == cb.zbuf.zbp &&
           ca.zbuf.psm == cb.zbuf.psm &&
           ca.zbuf.zmask == cb.zbuf.zmask &&
           ca.scissor.x0 == cb.scissor.x0 &&
           ca.scissor.x1 == cb.scissor.x1 &&
           ca.scissor.y0 == cb.scissor.y0 &&
           ca.scissor.y1 == cb.scissor.y1 &&
           ca.xyoffset.ofx == cb.xyoffset.ofx &&
           ca.xyoffset.ofy == cb.xyoffset.ofy &&
           ca.tex0.tbp0 == cb.tex0.tbp0 &&
           ca.tex0.tbw == cb.tex0.tbw &&
           ca.tex0.psm == cb.tex0.psm &&
           ca.tex0.tw == cb.tex0.tw &&
           ca.tex0.th == cb.tex0.th &&
           ca.tex0.tcc == cb.tex0.tcc &&
           ca.tex0.tfx == cb.tex0.tfx &&
           ca.tex0.cbp == cb.tex0.cbp &&
           ca.tex0.cpsm == cb.tex0.cpsm &&
           ca.tex0.csm == cb.tex0.csm &&
           ca.tex0.csa == cb.tex0.csa &&
           ca.tex0.cld == cb.tex0.cld &&
           ca.tex1 == cb.tex1 &&
           ca.miptbp1 == cb.miptbp1 &&
           ca.miptbp2 == cb.miptbp2 &&
           ca.clamp == cb.clamp &&
           ca.alpha == cb.alpha &&
           ca.test == cb.test &&
           ca.fba == cb.fba &&
           a.texa.ta0 == b.texa.ta0 &&
           a.texa.aem == b.texa.aem &&
           a.texa.ta1 == b.texa.ta1 &&
           a.texclut.cbw == b.texclut.cbw &&
           a.texclut.cou == b.texclut.cou &&
           a.texclut.cov == b.texclut.cov &&
           a.pabe == b.pabe &&
           a.scanmsk == b.scanmsk &&
           a.dimx == b.dimx &&
           a.dthe == b.dthe &&
           a.colclamp == b.colclamp &&
           a.fogR == b.fogR &&
           a.fogG == b.fogG &&
           a.fogB == b.fogB &&
           a.textureWidth == b.textureWidth &&
           a.textureHeight == b.textureHeight &&
           a.linearFilter == b.linearFilter;
}
} // namespace

// PERF-GR: the draw state is rebuilt only after a state register write; per prim only the vertices change
void GS::refreshDrawBatch(int vertexCount)
{
    GwScope gwS(5); // PROBE-GW primbuild
    GSPrimitiveBatch &batch = m_drawBatch;
    if (m_stateDirty)
    {
        m_stateDirty = false;
        GSDrawState nextState{}; // PERF-GB: compare before bumping m_stateSerial
        nextState.context = m_ctx[m_prim.ctxt ? 1 : 0];
        nextState.prim = m_prim;
        nextState.texa = m_texa;
        nextState.texclut = m_texclut;
        nextState.pabe = m_pabe;
        nextState.scanmsk = m_scanmsk;
        nextState.dimx = m_dimx;
        nextState.dthe = m_dthe;
        nextState.colclamp = m_colclamp;
        nextState.fogR = m_fogR;
        nextState.fogG = m_fogG;
        nextState.fogB = m_fogB;
        nextState.textureWidth = static_cast<uint16_t>(1u << std::min<uint32_t>(nextState.context.tex0.tw, 10u));
        nextState.textureHeight = static_cast<uint16_t>(1u << std::min<uint32_t>(nextState.context.tex0.th, 10u));
        const uint64_t tex1 = nextState.context.tex1;
        const uint8_t mmag = static_cast<uint8_t>((tex1 >> 5u) & 0x1u);
        const uint8_t mmin = static_cast<uint8_t>((tex1 >> 6u) & 0x7u);
        nextState.linearFilter = mmag != 0u || mmin == 1u || (mmin & 0x4u) != 0u;
        if (isGsRedundOptEnabled() && drawStateEqual(batch.state, nextState))
        {
            if (g_gwOn && !m_runPrims.empty())
                ps2_gw_count(4, 1); // PROBE-GW redundant state break skipped
        }
        else
        {
            ++m_stateSerial;
            batch.state = nextState;
        }
    }
    batch.vertexCount = static_cast<uint8_t>(std::min(vertexCount, 3));
}

static bool rdNoteKickBookkeeping(const GSContext &ctx, const GSPrimReg &prim, const GSTexaReg &texa, const uint8_t *localMem) // FEAT-RD42
{
    if (!ps2xRdActive()) // FEAT-RD49: zero bookkeeping while forced classic
        return false;
    const bool isGeomKick = (s_rdCurSerial & 0x40000000u) != 0u; // FEAT-RD10
    const uint32_t maskedS = s_rdCurSerial & 0x3FFFFFFFu; // FEAT-RD13 // FEAT-RD55
    if (maskedS != 0u) // FEAT-RD13 // FEAT-RD55: single capLock for GMin/GMax + KickRecs
    {
        const bool recordKick = isGeomKick && rdViewOnFast(); // PERF-PF1
        const GSScissorReg &sc = ctx.scissor; // FEAT-RD33b
        const uint32_t scW = (sc.x1 >= sc.x0) ? (static_cast<uint32_t>(sc.x1) + 1u - sc.x0) : 0u;
        const uint32_t scH = (sc.y1 >= sc.y0) ? (static_cast<uint32_t>(sc.y1) + 1u - sc.y0) : 0u;
        const bool scOk = recordKick && rdScissorQualifies(scW, scH);
        const uint32_t fbp = ctx.frame.fbp & 0x1FFu;
        const uint64_t xyoff = scOk ? (static_cast<uint64_t>(ctx.xyoffset.ofx & 0xFFFFu) |
                                       (static_cast<uint64_t>(ctx.xyoffset.ofy & 0xFFFFu) << 32)) : 0ull;
        std::lock_guard<std::mutex> capLock(s_rd2dCapMutex);
        if (s_rd2dGMin == 0u || maskedS < s_rd2dGMin)
            s_rd2dGMin = maskedS;
        if (maskedS > s_rd2dGMax)
            s_rd2dGMax = maskedS;
        if (recordKick && maskedS != s_rdLastKickRecSerial)
        {
            s_rdLastKickRecSerial = maskedS;
            if (scOk)
                s_rdKickRecs.push_back({maskedS, fbp, xyoff, scW, scH});
        }
    }
    if (isGeomKick) // FEAT-RD8b // FEAT-RD10 // FEAT-RD18
    {
        s_rdMainFbp = ctx.frame.fbp;
        rdNotePassKick(ctx.frame.fbp, static_cast<uint64_t>(ctx.xyoffset.ofx), static_cast<uint64_t>(ctx.xyoffset.ofy)); // FEAT-RD23
        s_rdFrameHasGeom.store(true, std::memory_order_relaxed);
        if (!ps2xRdHasDisplayFbp() || ps2xRdIsDisplayFbp(ctx.frame.fbp)) // FEAT-RD19
            s_rdFrameGeomFbp.store(ctx.frame.fbp, std::memory_order_relaxed); // FEAT-RD18b
    }
    if (rdViewOnFast() && s_rdCurSerial != 0u) // FEAT-RD17 // PERF-PF1
    {
        const uint64_t rawFrame = rdPackFrame(ctx.frame);
        if (s_rdCurSerial != s_rdLastStateSerial)
        {
            s_rdLastStateSerial = s_rdCurSerial;
            s_rdKickStateChanged = false;
            s_rdFirstAlpha = ctx.alpha;
            s_rdFirstFrame = rawFrame;
            s_rdFirstTest = ctx.test;
            ps2xRdNoteState(s_rdCurSerial,
                            rdPackPrim(prim),
                            ctx.alpha,
                            ctx.test,
                            rawFrame,
                            rdPackZbuf(ctx.zbuf),
                            rdPackTex0(ctx.tex0),
                            ctx.tex1,
                            ctx.clamp,
                            rdPackTexa(texa),
                            ctx.fba);
            ps2xRdNoteXyoff(s_rdCurSerial, static_cast<uint64_t>(ctx.xyoffset.ofx) | (static_cast<uint64_t>(ctx.xyoffset.ofy) << 32)); // FEAT-RD21
            ps2xRdNoteScissor(s_rdCurSerial, rdPackScissor(ctx)); // FEAT-RD22
        }
        else if (!s_rdKickStateChanged &&
                 (ctx.alpha != s_rdFirstAlpha || rawFrame != s_rdFirstFrame || ctx.test != s_rdFirstTest))
        {
            s_rdKickStateChanged = true;
            g_rdStateChangesInKick.fetch_add(1u, std::memory_order_relaxed);
        }
    }
    if (rdViewOnFast() && isGeomKick) // FEAT-RD5 // FEAT-RD10 // PERF-PF1
    {
        if (s_rdCurSerial != s_rdLastNotedSerial && prim.tme)
        {
            s_rdLastNotedSerial = s_rdCurSerial;
            const uint64_t rawTex0 = rdPackTex0(ctx.tex0); // FEAT-RD8
            const uint64_t rawTexa = rdPackTexa(texa); // FEAT-RD8
            RdpScope rdpS(0); // PROBE-RDP
            ps2xRdNoteDraw(s_rdCurSerial, rawTex0, rawTexa, localMem, ps2xRdActiveClut());
        }
    }
    return isGeomKick;
}

// PROBE-E3e: oracle experiment: skip draw categories in the classic GS path
static const bool s_gsSkipTme0 = []() {
    const char *e = std::getenv("PS2X_GS_SKIP_TME0");
    return e && e[0] == '1';
}();

static const std::vector<uint64_t> s_gsSkipAbeVals = []() {
    std::vector<uint64_t> vals;
    const char *e = std::getenv("PS2X_GS_SKIP_ABE");
    if (!e || !e[0])
        return vals;
    const char *p = e;
    while (*p)
    {
        while (*p == ' ' || *p == '\t' || *p == ',')
            ++p;
        if (!*p)
            break;
        char *end = nullptr;
        unsigned long long v = std::strtoull(p, &end, 16);
        if (end != p)
        {
            vals.push_back(static_cast<uint64_t>(v) & 0x000000FF000000FFull);
            p = end;
        }
        else
        {
            ++p;
        }
    }
    return vals;
}();

static const bool s_gsSkipActive = s_gsSkipTme0 || !s_gsSkipAbeVals.empty(); // PROBE-E3e
static std::atomic<uint64_t> s_gsSkipCount{0ull}; // PROBE-E3e

static bool writesNoColour(uint64_t test, uint64_t frameMaskBits) // FIX-E8b
{
    const bool ate = (test & 1ull) != 0ull;
    const uint64_t atst = (test >> 1ull) & 7ull;
    const uint64_t afail = (test >> 12ull) & 3ull;
    return (ate && atst == 0ull && (afail == 0ull || afail == 2ull)) ||
           ((frameMaskBits & 0xFFFFFFFFull) == 0xFFFFFFFFull);
}

void GS::queueDraw(const GSPrimitiveBatch &batch)
{
    if (s_rdCensusOn) // PROBE-E0
        rdCensusRecordDraw(batch, m_vtxQueue); // PROBE-E1a
    const bool isGeomKick = rdNoteKickBookkeeping(batch.state.context, batch.state.prim, batch.state.texa, m_localMemoryStorage); // FEAT-RD42
    if (s_rdGsDrawLogOn) // PROBE-RD60
        rdGsDrawLogRecord(batch.state.context, batch.state.prim, m_vtxQueue, batch.vertexCount, s_rdCurSerial, isGeomKick);
    if (s_rtt0LogOn) // PROBE-RTT0
        rtt0RecordDraw(batch.state.context, batch.state.prim);
    if ((s_rd78TrLogOn || s_rd78TrLogMode == 2) && isGeomKick && ps2xRdActive() && batch.vertexCount >= 3u &&
        (s_rd78TrLogMode == 2 || s_rd78Armed.load(std::memory_order_relaxed))) // PROBE-RD78 // PROBE-RD78C
    {
        const GSContext &gctx = batch.state.context;
        const GSPrimReg &gprim = batch.state.prim;
        const float ofx = static_cast<float>(gctx.xyoffset.ofx) * (1.0f / 16.0f);
        const float ofy = static_cast<float>(gctx.xyoffset.ofy) * (1.0f / 16.0f);
        float gx0 = m_vtxQueue[0].x - ofx, gx1 = gx0;
        float gy0 = m_vtxQueue[0].y - ofy, gy1 = gy0;
        for (uint8_t vi = 1u; vi < batch.vertexCount; ++vi)
        {
            const float sx = m_vtxQueue[vi].x - ofx;
            const float sy = m_vtxQueue[vi].y - ofy;
            gx0 = std::min(gx0, sx); gx1 = std::max(gx1, sx);
            gy0 = std::min(gy0, sy); gy1 = std::max(gy1, sy);
        }
        const float garea = (gx1 > gx0 && gy1 > gy0) ? ((gx1 - gx0) * (gy1 - gy0)) : 0.0f;
        uint8_t gIsFb = 0u; // PROBE-RD78C
        if (s_rd78TrLogMode == 2 && gprim.tme) // PROBE-RD78C
        {
            uint32_t fbF[5]{}, fbL[5]{};
            const uint32_t fbC = ps2xRdFbPageRanges(fbF, fbL);
            if (fbC > 0u)
            {
                uint32_t tf = 0u, tl = 0u;
                rtt0PageRange(gctx.tex0.tbp0, gctx.tex0.tbw, gctx.tex0.psm,
                              1u << std::min<uint32_t>(gctx.tex0.tw, 10u),
                              1u << std::min<uint32_t>(gctx.tex0.th, 10u), tf, tl);
                for (uint32_t fi = 0u; fi < fbC; ++fi)
                {
                    if (tf <= fbL[fi] && tl >= fbF[fi]) { gIsFb = 1u; break; }
                }
            }
            if (gIsFb == 0u && ps2xRdIsFbFeedback(s_rdCurSerial))
                gIsFb = 1u;
        }
        const bool gQualifies = (s_rd78TrLogMode == 2)
            ? (garea >= (0.08f * 640.0f * 448.0f) || gIsFb != 0u ||
               (gprim.tme && batch.vertexCount >= 24u && garea >= (0.03f * 640.0f * 448.0f)))
            : (garea >= (0.5f * 640.0f * 448.0f)); // PROBE-RD78C
        if (gQualifies)
        {
            const uint32_t scW = (gctx.scissor.x1 >= gctx.scissor.x0) ? (static_cast<uint32_t>(gctx.scissor.x1) + 1u - gctx.scissor.x0) : 0u;
            const uint32_t scH = (gctx.scissor.y1 >= gctx.scissor.y0) ? (static_cast<uint32_t>(gctx.scissor.y1) + 1u - gctx.scissor.y0) : 0u;
            const bool gkept = (!ps2xRdHasDisplayFbp() || ps2xRdIsDisplayFbp(gctx.frame.fbp)) &&
                rdScissorQualifies(scW, scH) &&
                ps2xRdIsMainPass(gctx.frame.fbp, static_cast<uint64_t>(gctx.xyoffset.ofx) | (static_cast<uint64_t>(gctx.xyoffset.ofy) << 32));
            auto packVtxRgba = [](const GSVertex &v) -> uint32_t { // PROBE-RD78D
                return (static_cast<uint32_t>(v.r) << 24) |
                       (static_cast<uint32_t>(v.g) << 16) |
                       (static_cast<uint32_t>(v.b) << 8) |
                       static_cast<uint32_t>(v.a);
            };
            Rd78GeomRec rec{
                gctx.frame.fbp & 0x1FFu,
                static_cast<uint8_t>(gkept ? 1u : 0u),
                static_cast<uint8_t>(gprim.tme ? 1u : 0u),
                static_cast<uint8_t>(gprim.abe ? 1u : 0u),
                static_cast<uint8_t>(gprim.type & 0x7u),
                gctx.alpha,
                rdPackTex0(gctx.tex0),
                gctx.test,
                batch.vertexCount,
                static_cast<int>(std::floor(gx0)), static_cast<int>(std::floor(gy0)),
                static_cast<int>(std::ceil(gx1)), static_cast<int>(std::ceil(gy1)),
                packVtxRgba(m_vtxQueue[0]),
                gctx.tex0.tbw,
                s_rdCurSerial,
                gIsFb,
                0u, {}, {}, {}, {},
                gctx.frame.fbmsk,
                gctx.frame.psm,
                static_cast<uint8_t>(gctx.fba & 1ull),
                static_cast<uint8_t>(gctx.zbuf.zmask ? 1u : 0u),
                static_cast<uint32_t>(gctx.zbuf.zbp & 0x1FFu),
                packVtxRgba(m_vtxQueue[1]),
                packVtxRgba(m_vtxQueue[2]) // PROBE-RD78D
            };
            if (s_rd78TrLogMode == 2) // PROBE-RD78C
            {
                const float gtexW = static_cast<float>(1u << std::min<uint32_t>(gctx.tex0.tw, 10u));
                const float gtexH = static_cast<float>(1u << std::min<uint32_t>(gctx.tex0.th, 10u));
                rec.vtxCnt = std::min<uint32_t>(3u, batch.vertexCount);
                for (uint32_t vi = 0u; vi < rec.vtxCnt; ++vi)
                {
                    const GSVertex &gv = m_vtxQueue[vi];
                    rec.vx[vi] = gv.x - ofx;
                    rec.vy[vi] = gv.y - ofy;
                    if (gprim.tme)
                    {
                        if (gprim.fst)
                        {
                            rec.vu[vi] = (static_cast<float>(gv.u) / 16.0f) / gtexW;
                            rec.vv[vi] = (static_cast<float>(gv.v) / 16.0f) / gtexH;
                        }
                        else
                        {
                            const float invQ = (gv.q != 0.0f) ? (1.0f / gv.q) : 1.0f;
                            rec.vu[vi] = gv.s * invQ;
                            rec.vv[vi] = gv.t * invQ;
                        }
                    }
                }
            }
            const size_t maxRecs = (s_rd78TrLogMode == 2) ? 256u : 16u; // PROBE-RD78C
            std::lock_guard<std::mutex> capLock(s_rd2dCapMutex);
            if (s_rd78GeomRecs.size() < maxRecs)
                s_rd78GeomRecs.push_back(rec);
        }
    }
    // FIX-T199: letterbox bar candidate detection & stopgap admission
    static const bool s_rdBarsOn = []() {
        const char *e = std::getenv("PS2X_RD_BARS");
        return !e || !*e || e[0] != '0';
    }();
    constexpr uint64_t kRd2dBarBit = 1ull << 56;
    bool isBarCand = false;
    float barX0 = 0.0f, barY0 = 0.0f, barX1 = 0.0f, barY1 = 0.0f;
    if (ps2xRdActive())
    {
        const GSContext &bctx = batch.state.context;
        const GSPrimReg &bprim = batch.state.prim;
        const bool is2dPrim = (bprim.type == GS_PRIM_SPRITE && batch.vertexCount >= 2u) ||
                              ((bprim.type == GS_PRIM_TRIANGLE || bprim.type == GS_PRIM_TRISTRIP || bprim.type == GS_PRIM_TRIFAN) && batch.vertexCount >= 3u);
        if (!bprim.tme && is2dPrim)
        {
            const uint32_t dispFbpNow = s_censusDisplayFbp.load(std::memory_order_relaxed);
            const bool toDispFbp = (dispFbpNow != 0xFFFFFFFFu)
                ? (static_cast<uint32_t>(bctx.frame.fbp) == dispFbpNow)
                : (!ps2xRdHasDisplayFbp() || ps2xRdIsDisplayFbp(bctx.frame.fbp));
            if (toDispFbp)
            {
                const float bofx = static_cast<float>(bctx.xyoffset.ofx) * (1.0f / 16.0f);
                const float bofy = static_cast<float>(bctx.xyoffset.ofy) * (1.0f / 16.0f);
                const uint8_t nChk = (bprim.type == GS_PRIM_SPRITE) ? 2u : 3u;
                bool rgbBlack = true;
                barX0 = 1e30f; barY0 = 1e30f; barX1 = -1e30f; barY1 = -1e30f;
                for (uint8_t vi = 0u; vi < nChk && vi < batch.vertexCount; ++vi)
                {
                    const GSVertex &v = m_vtxQueue[vi];
                    if (v.r > 8u || v.g > 8u || v.b > 8u)
                        rgbBlack = false;
                    const float px = v.x - bofx;
                    const float py = v.y - bofy;
                    barX0 = std::min(barX0, px);
                    barX1 = std::max(barX1, px);
                    barY0 = std::min(barY0, py);
                    barY1 = std::max(barY1, py);
                }
                const float frameW = (bctx.scissor.x1 >= bctx.scissor.x0) ? static_cast<float>(bctx.scissor.x1 + 1u - bctx.scissor.x0) : 512.0f;
                const float frameH = (bctx.scissor.y1 >= bctx.scissor.y0) ? static_cast<float>(bctx.scissor.y1 + 1u - bctx.scissor.y0) : 448.0f;
                const float barW = barX1 - barX0;
                const float barH = barY1 - barY0;
                const bool touchesEdge = (barY0 <= 2.0f) || (barY1 >= frameH - 2.0f);
                if (rgbBlack && barW >= 0.90f * frameW && barH >= 8.0f && barH <= 120.0f && touchesEdge)
                {
                    isBarCand = true;
                }
            }
        }
    }
    if (ps2xRdActive() && (!isGeomKick || (s_rdBarsOn && isBarCand))) // FEAT-RD8 // FEAT-RD10 // FEAT-RD18 // FEAT-RD49 // FIX-T199
    {
        const GSContext &ctx = batch.state.context;
        const GSPrimReg &prim = batch.state.prim;
        if (prim.type == GS_PRIM_POINT || prim.type == GS_PRIM_LINE || prim.type == GS_PRIM_LINESTRIP)
        {
            std::lock_guard<std::mutex> capLock(s_rd2dCapMutex);
            ++s_rd2dPointLineSkipped;
        }
        else if ((prim.type == GS_PRIM_SPRITE && batch.vertexCount >= 2u) ||
                 ((prim.type == GS_PRIM_TRIANGLE || prim.type == GS_PRIM_TRISTRIP || prim.type == GS_PRIM_TRIFAN) && batch.vertexCount >= 3u))
        {
            const uint64_t rawTex0 = rdPackTex0(ctx.tex0);
            const uint64_t rawFrame = rdPackFrame(ctx.frame);
            const uint64_t rawPrim = rdPackPrim(prim);
            const uint32_t flipDispFbp = s_censusDisplayFbp.load(std::memory_order_relaxed);
            const uint32_t privDisp1 = (m_privRegs && (m_privRegs->pmode & 1ull) != 0ull) ? static_cast<uint32_t>(m_privRegs->dispfb1 & 0x1FFull) : 0xFFFFFFFFu;
            const uint32_t privDisp2 = (m_privRegs && (m_privRegs->pmode & 2ull) != 0ull) ? static_cast<uint32_t>(m_privRegs->dispfb2 & 0x1FFull) : 0xFFFFFFFFu;
            const uint32_t dofType = rdClassifyDofBatch(rawPrim, rawTex0, rawFrame, ctx.alpha, ctx.test, flipDispFbp, privDisp1, privDisp2); // FIX-T192
            const bool isDofBatch = (dofType != 0u) || rdIsDofSkipBatch(rawPrim, rawTex0, rawFrame, ctx.alpha, ctx.test, flipDispFbp, privDisp1, privDisp2); // T144 // FIX-T146 // FIX-T192
            const bool dropDof = rdDofSkipOn() && isDofBatch && !rdDofNativeOn(); // T144 // FIX-T181: with the hybrid blur the composites are skipped later (dofType 2), masks drawn
            if (!dropDof || (s_rdBarsOn && isBarCand)) // T144 // FIX-T181 // FIX-T199
            {
            const float ofx = static_cast<float>(ctx.xyoffset.ofx) * (1.0f / 16.0f);
            const float ofy = static_cast<float>(ctx.xyoffset.ofy) * (1.0f / 16.0f);
            const float texW = static_cast<float>(1u << std::min<uint32_t>(ctx.tex0.tw, 10u));
            const float texH = static_cast<float>(1u << std::min<uint32_t>(ctx.tex0.th, 10u));
            auto makeVert = [&](const GSVertex &v, const GSVertex &colSrc) -> RdVert {
                RdVert out{};
                out.pos[0] = v.x - ofx;
                out.pos[1] = v.y - ofy;
                out.pos[2] = static_cast<float>(v.z); // FEAT-RD11
                out.pos[3] = 1.0f;
                out.rgba[0] = colSrc.r;
                out.rgba[1] = colSrc.g;
                out.rgba[2] = colSrc.b;
                out.rgba[3] = colSrc.a;
                if (prim.tme)
                {
                    if (prim.fst)
                    {
                        out.uv[0] = (static_cast<float>(v.u) / 16.0f) / texW;
                        out.uv[1] = (static_cast<float>(v.v) / 16.0f) / texH;
                    }
                    else
                    {
                        const float invQ = (v.q != 0.0f) ? (1.0f / v.q) : 1.0f;
                        out.uv[0] = v.s * invQ;
                        out.uv[1] = v.t * invQ;
                    }
                }
                out.fog = prim.fge ? (static_cast<float>(v.fog) / 255.0f) : 1.0f; // FIX-E1b
                return out;
            };

            RdVert triVerts[6]{};
            uint32_t addCount = 0u;
            if (prim.type == GS_PRIM_SPRITE)
            {
                const GSVertex &v0 = m_vtxQueue[0];
                const GSVertex &v1 = m_vtxQueue[1];
                RdVert c00 = makeVert(v0, v1); // FEAT-RD11
                const RdVert c11 = makeVert(v1, v1);
                c00.pos[2] = c11.pos[2]; // FEAT-RD11: GS sprite Z comes from v1
                RdVert c10 = c00;
                c10.pos[0] = c11.pos[0];
                c10.uv[0] = c11.uv[0];
                RdVert c01 = c00;
                c01.pos[1] = c11.pos[1];
                c01.uv[1] = c11.uv[1];
                triVerts[0] = c00; triVerts[1] = c10; triVerts[2] = c11;
                triVerts[3] = c00; triVerts[4] = c11; triVerts[5] = c01;
                addCount = 6u;
            }
            else
            {
                const GSVertex &flatCol = prim.iip ? m_vtxQueue[0] : m_vtxQueue[2];
                triVerts[0] = makeVert(m_vtxQueue[0], prim.iip ? m_vtxQueue[0] : flatCol);
                triVerts[1] = makeVert(m_vtxQueue[1], prim.iip ? m_vtxQueue[1] : flatCol);
                triVerts[2] = makeVert(m_vtxQueue[2], prim.iip ? m_vtxQueue[2] : flatCol);
                addCount = 3u;
            }

            const uint64_t rawTex0 = rdPackTex0(ctx.tex0);
            const uint64_t rawTexa = rdPackTexa(batch.state.texa);
            uint32_t texSerial = 0u;
            if (prim.tme)
            {
                const bool skipDofTex = rdDofNativeOn() && (dofType == 2u); // FIX-T197 // FIX-T198b: composite (dofType 2) is skipped by draw2dUntil, so its texture is not uploaded
                if (!skipDofTex)
                {
                    static const bool s_rd2dUniqTex = []() {
                        const char *e = std::getenv("PS2X_RD_2DUNIQTEX");
                        return !(e && e[0] == '0');
                    }(); // FIX-RD67
                    texSerial = (!s_rd2dUniqTex && s_rdCurSerial != 0u)
                        ? s_rdCurSerial
                        : ((s_rd2dTexCounter++ & 0x7FFFFFFFu) | 0x80000000u); // FIX-RD67
                    ps2xRdNoteDraw(texSerial, rawTex0, rawTexa, m_localMemoryStorage, ps2xRdActiveClut());
                }
            }

            Rd2DBatch b2d{};
            b2d.afterSerial = (s_rdCurSerial != 0u) ? s_rdCurSerial : s_rdLastNonZeroSerial; // FEAT-RD10
            b2d.texSerial = texSerial;
            b2d.prim = rdPackPrim(prim);
            // FIX-UI5: bits 48..55 = UI label (0 = none, else queue index + 1; text = 255)
            if (s_uiCurLayer != 0xFFu) b2d.prim |= static_cast<uint64_t>((s_uiCurLayer + 1u) & 0xFFu) << 48;
            b2d.tex0 = rawTex0;
            b2d.texa = rawTexa;
            b2d.clamp = ctx.clamp;
            b2d.tex1 = ctx.tex1;
            b2d.alpha = ctx.alpha;
            b2d.test = ctx.test;
            b2d.frame = rdPackFrame(ctx.frame);
            b2d.zbuf = rdPackZbuf(ctx.zbuf);
            b2d.scissor = rdPackScissor(ctx); // FEAT-RD22

            if (s_rdBarsOn && isBarCand) // FIX-T199: mark bar candidate, force opaque black, exclude from clear/cut/fade
            {
                b2d.prim |= kRd2dBarBit;
                b2d.prim &= ~(1ull << 6); // ABE=0 (opaque)
                b2d.test = 0ull;
                b2d.zbuf = 0ull;
                for (uint32_t vi = 0u; vi < addCount; ++vi)
                {
                    triVerts[vi].rgba[0] = 0u;
                    triVerts[vi].rgba[1] = 0u;
                    triVerts[vi].rgba[2] = 0u;
                    triVerts[vi].rgba[3] = 128u;
                }
            }

            bool isFullScreenClear = false;
            bool isCopyBoundary = false; // FIX-CUT2
            bool isSwapCopyArm = false; // FIX-PA1d
            bool isFxCandidate = false; // FIX-FX1
            const bool isFadeQuad = !isBarCand && prim.abe && ((ctx.test & 1ull) != 0ull) &&
                                    (((ctx.test >> 1u) & 7ull) == 6ull) &&
                                    (((ctx.test >> 4u) & 0xFFull) == 0ull); // FIX-E5c // FIX-T199
            const bool noColour = writesNoColour(ctx.test, ctx.frame.fbmsk); // PROBE-PA1c
            // FIX-SAVE2: the save menu draws a dim overlay between the 3D scene and the menu; counting it as a screen clear cut the
            // frame there and put the menu before the next frame's scene. PS2X_RD_DIMCLEAR=1 restores.
            static const bool s_rdDimNoClear = []() { const char *e = std::getenv("PS2X_RD_DIMCLEAR"); return !(e && e[0] == '1'); }();
            const bool isDimOverlay = prim.abe && (ctx.test & 1ull) != 0ull && ((ctx.test >> 1u) & 7ull) == 0ull && ((ctx.test >> 12u) & 3ull) == 1ull;
            const bool wantClearCheck = rdFrameCutOn() && !isBarCand && !isDofBatch && !prim.tme && addCount > 0u && !isFadeQuad && !(isDimOverlay && s_rdDimNoClear) && // FEAT-RD55: O(1) early-out when FRAMECUT=0, TME=1, or count==0 // FIX-E5c // FIX-T181 // FIX-T199
                                        (!prim.abe || ((b2d.alpha & 0xFFull) == 0x44ull)) &&
                                        ((b2d.frame >> 32) & 0xFFFFFFull) == 0ull &&
                                        !noColour; // FIX-E8b
            // FIX-PA1: Why no boundary is recorded in paused frames:
            //   1) Draw #0 (swap copy fb0 -> display fbp 0x70) has prim.tme=1 so wantClearCheck skips it,
            //      and wantCopyCheck was gated on PS2X_RD_CUT_COPY=1 (default OFF) and did not restrict
            //      destination FBP to the display FBP (so draws to other non-zero PSM0 FBPs could touch copy state).
            //   2) Draw #1 (full-screen clear fb=0) passes wantClearCheck, but with no 3D scene redrawn while
            //      paused (~300 draws vs s_rdBoundaryEma ~1500), gap < minGap rejects it in EMA hysteresis and
            //      FIX-CUT4 never fires because s_rdCopyArmed is false.
            // With s_rdPauseFixOn (default ON, PS2X_RD_PAUSEFIX=0 restores old behaviour), wantCopyCheck arms
            // s_rdCopyArmed on swap copies into the display FBP (excluding self-copies and non-display FBPs like 0xe0).
            // Normal frames still accept #1 via gap >= minGap identically; paused frames accept #1 via FIX-CUT4.
            const uint32_t copySrcFbp = (static_cast<uint32_t>(ctx.tex0.tbp0) & 0x3FFFu) >> 5; // FIX-PA1b
            const uint32_t flipDispFbp = s_censusDisplayFbp.load(std::memory_order_relaxed); // FIX-PA1e
            const bool hasFlipDisp = s_rdPauseFixOn && (flipDispFbp != 0xFFFFFFFFu); // FIX-PA1e
            const bool copyCand = rdFrameCutOn() && !isDofBatch && (s_rdCutCopy || s_rdPauseFixOn) && prim.tme && addCount == 6u && // FIX-PA1b // FIX-T181
                                  ctx.frame.fbp != 0u && ctx.frame.psm == 0u;
            const bool copyDstIsDisp = hasFlipDisp ? (static_cast<uint32_t>(ctx.frame.fbp) == flipDispFbp) : (!ps2xRdHasDisplayFbp() || ps2xRdIsDisplayFbp(ctx.frame.fbp)); // FIX-PA1b // FIX-PA1e
            const bool copySrcNotDisp = hasFlipDisp ? (copySrcFbp != flipDispFbp) : (!ps2xRdHasDisplayFbp() || !ps2xRdIsDisplayFbp(copySrcFbp)); // FIX-PA1b // FIX-PA1e
            const bool wantCopyCheck = copyCand && (!s_rdPauseFixOn || (copyDstIsDisp && copySrcNotDisp && copySrcFbp != static_cast<uint32_t>(ctx.frame.fbp))); // FIX-CUT2 // FIX-CUT2C // FIX-PA1 // FIX-PA1b
            const bool wantSwapArmCheck = rdFrameCutOn() && !isDofBatch && s_rdPauseFixOn && prim.tme && addCount > 0u && !isFadeQuad && // FIX-PA1d // FIX-T181
                                          (!prim.abe || ((b2d.alpha & 0xFFull) == 0x44ull)) &&
                                          ((b2d.frame >> 32) & 0xFFFFFFull) == 0ull &&
                                          ((b2d.frame >> 32) & 0xFF000000ull) == 0xFF000000ull &&
                                          !noColour && (hasFlipDisp ? copyDstIsDisp : (ps2xRdHasDisplayFbp() && ps2xRdIsDisplayFbp(ctx.frame.fbp))) && // FIX-PA1e
                                          copySrcNotDisp && copySrcFbp != static_cast<uint32_t>(ctx.frame.fbp);
            const bool fxActive = s_rdFxOn && ps2xRdTakeoverOn(); // FIX-FX4
            const bool wantFxCheck = fxActive && !isDofBatch && prim.tme && addCount == 6u; // FIX-FX1 // FIX-FX4 // FIX-T181
            const bool cg0 = rdFrameCutOn() && !isDofBatch && prim.tme && addCount > 0u; // PROBE-CUT2B // FIX-T181
            const bool cg1 = cg0 && (addCount == 6u); // PROBE-CUT2B
            const bool cg2 = cg1 && (ctx.frame.fbp != 0u); // PROBE-CUT2B
            const bool cg3 = cg2 && (ctx.frame.psm == 0u); // PROBE-CUT2B // FIX-CUT2C
            bool cg4 = false; // PROBE-CUT2B
            bool cg5 = false; // PROBE-CUT2B
            uint32_t cgScW = 0u, cgScH = 0u; // PROBE-CUT2B
            float cgBbW = 0.0f, cgBbH = 0.0f; // PROBE-CUT2B
            bool fullScreenProbe = false; // PROBE-PA1c
            if (s_rdCutLogMode == 2 || wantClearCheck || wantCopyCheck || wantSwapArmCheck || cg1 || wantFxCheck) // PROBE-CUT2B // FIX-FX1 // PROBE-PA1c // FIX-PA1d
            {
                const uint32_t scW = (ctx.scissor.x1 >= ctx.scissor.x0) ? (static_cast<uint32_t>(ctx.scissor.x1) + 1u - ctx.scissor.x0) : 0u; // FEAT-RD54
                const uint32_t scH = (ctx.scissor.y1 >= ctx.scissor.y0) ? (static_cast<uint32_t>(ctx.scissor.y1) + 1u - ctx.scissor.y0) : 0u;
                const bool scissorOk = rdScissorQualifies(scW, scH); // FEAT-RD55: scissor test before bbox // PROBE-CUT2B
                if (cg1) { cgScW = scW; cgScH = scH; cg4 = cg3 && scissorOk; } // PROBE-CUT2B
                if (s_rdCutLogMode == 2 || scissorOk || cg1 || wantFxCheck) // PROBE-CUT2B // FIX-FX1 // PROBE-PA1c
                {
                    float minX = triVerts[0].pos[0], maxX = triVerts[0].pos[0];
                    float minY = triVerts[0].pos[1], maxY = triVerts[0].pos[1];
                    for (uint32_t k = 1u; k < addCount; ++k)
                    {
                        minX = std::min(minX, triVerts[k].pos[0]);
                        maxX = std::max(maxX, triVerts[k].pos[0]);
                        minY = std::min(minY, triVerts[k].pos[1]);
                        maxY = std::max(maxY, triVerts[k].pos[1]);
                    }
                    const float cMinX = std::max(minX, static_cast<float>(ctx.scissor.x0));
                    const float cMaxX = std::min(maxX, static_cast<float>(ctx.scissor.x1 + 1u));
                    const float cMinY = std::max(minY, static_cast<float>(ctx.scissor.y0));
                    const float cMaxY = std::min(maxY, static_cast<float>(ctx.scissor.y1 + 1u));
                    const float bboxArea = (cMaxX > cMinX && cMaxY > cMinY) ? ((cMaxX - cMinX) * (cMaxY - cMinY)) : 0.0f;
                    const float scArea = static_cast<float>(scW) * static_cast<float>(scH);
                    const bool fullScreen = (scArea > 0.0f) && (bboxArea >= 0.9f * scArea);
                    fullScreenProbe = fullScreen; // PROBE-PA1c
                    if (cg1) { cgBbW = cMaxX - cMinX; cgBbH = cMaxY - cMinY; cg5 = cg4 && fullScreen; } // PROBE-CUT2B
                    if (scissorOk) // PROBE-CUT2B
                    {
                        if (wantClearCheck) isFullScreenClear = fullScreen;
                        if (wantCopyCheck && scW >= 480u && scH >= 400u) isCopyBoundary = fullScreen; // FIX-CUT2 // FIX-CUT2C
                        if (wantSwapArmCheck) isSwapCopyArm = fullScreen; // FIX-PA1d
                    }
                    if (wantFxCheck && scW >= 480u && scH >= 400u) isFxCandidate = fullScreen; // FIX-FX1
                }
            }

            std::lock_guard<std::mutex> capLock(s_rd2dCapMutex);
            if (fxActive && !isDofBatch) // FIX-FX1 // FIX-FX4 // FIX-T181
            {
                const uint32_t dstFbp = static_cast<uint32_t>(ctx.frame.fbp);
                if (s_rdFxPause && isFxCandidate && !ps2xRdIsDisplayFbp(dstFbp) && dstFbp != 0u && ctx.frame.psm == 0u) // FIX-FX2
                    s_rdFxDispCopyFbp = dstFbp;
                if (isFxCandidate && ps2xRdIsDisplayFbp(dstFbp))
                {
                    const uint32_t tbp0 = static_cast<uint32_t>(ctx.tex0.tbp0) & 0x3FFFu;
                    if ((tbp0 & 31u) == 0u)
                    {
                        const uint32_t srcFbp = tbp0 >> 5;
                        if (srcFbp != dstFbp)
                        {
                            bool inWritten = false;
                            for (uint32_t i = 0u; i < s_rdFxWrittenFbpCnt; ++i)
                            {
                                if (s_rdFxWrittenFbps[i] == srcFbp) { inWritten = true; break; }
                            }
                            if (inWritten)
                            {
                                if (!s_rdFxPause) // FIX-FX2
                                {
                                    s_rdFxPending.store(true, std::memory_order_relaxed);
                                    ++s_rdFxMarkers;
                                }
                                else // FIX-FX2
                                {
                                    const uint8_t tpsm = ctx.tex0.psm;
                                    bool matched = false;
                                    if (tpsm == 0x1Bu || tpsm == 0x14u)
                                    {
                                        if (!s_rdFxSawTint) { s_rdFxSawTint = true; ++s_rdFxTintFrames; }
                                        matched = true;
                                    }
                                    else if (tpsm == 0u && srcFbp != s_rdFxDispCopyFbp && !ps2xRdIsDisplayFbp(srcFbp))
                                    {
                                        if (!s_rdFxSawBlur) { s_rdFxSawBlur = true; ++s_rdFxBlurFrames; }
                                        matched = true;
                                    }
                                    if (matched && s_rdFxSawTint && s_rdFxSawBlur)
                                    {
                                        s_rdFxPending.store(true, std::memory_order_relaxed);
                                        s_rdFxHold = s_rdFxHoldMax; // FIX-FX3
                                        ++s_rdFxMarkers;
                                    }
                                }
                            }
                        }
                    }
                }
                bool seenFbp = false;
                for (uint32_t i = 0u; i < s_rdFxWrittenFbpCnt; ++i)
                {
                    if (s_rdFxWrittenFbps[i] == dstFbp) { seenFbp = true; break; }
                }
                if (!seenFbp && s_rdFxWrittenFbpCnt < 8u)
                    s_rdFxWrittenFbps[s_rdFxWrittenFbpCnt++] = dstFbp;
            }
            if (cg0) ++s_rdCg0; // PROBE-CUT2B
            if (cg1) // PROBE-CUT2B
            {
                ++s_rdCg1;
                if (cg2) ++s_rdCg2;
                if (cg3) ++s_rdCg3;
                if (cg4) ++s_rdCg4;
                if (cg5) ++s_rdCg5;
                s_rdCgLastFbp = static_cast<uint32_t>(ctx.frame.fbp);
                s_rdCgLastPsm = static_cast<uint32_t>(ctx.frame.psm);
                s_rdCgLastScX0 = static_cast<uint32_t>(ctx.scissor.x0);
                s_rdCgLastScX1 = static_cast<uint32_t>(ctx.scissor.x1);
                s_rdCgLastScY0 = static_cast<uint32_t>(ctx.scissor.y0);
                s_rdCgLastScY1 = static_cast<uint32_t>(ctx.scissor.y1);
                s_rdCgLastScW = cgScW;
                s_rdCgLastScH = cgScH;
                s_rdCgLastBbW = cgBbW;
                s_rdCgLastBbH = cgBbH;
            }
            b2d.first = static_cast<uint32_t>(s_rd2dVerts.size());
            b2d.count = addCount;
            if (copyCand && !wantCopyCheck && std::strcmp(s_rdCutWhyReason, "no-clear") == 0) // FIX-PA1b
            {
                if (!copyDstIsDisp) s_rdCutWhyReason = "not-display";
                else if (copySrcFbp == static_cast<uint32_t>(ctx.frame.fbp)) s_rdCutWhyReason = "self-copy";
                else if (!copySrcNotDisp) s_rdCutWhyReason = "feedback";
            }
            if (isCopyBoundary) // FIX-CUT2 // FIX-CUT3 // FIX-PA1b
            {
                const uint32_t bIdx = static_cast<uint32_t>(s_rd2dBatches.size());
                if (bIdx != s_rdLastCopyBIdx) // FIX-CUT2E
                {
                    s_rdLastCopyBIdx = bIdx; // FIX-CUT2E
                    ++s_rdCopyB;
                    s_rdFlipsSinceCopy = 0u;
                    if (s_rdPauseFixOn) // FIX-PA1b: swap copy into display FBP is an exact frame boundary regardless of gap/EMA
                    {
                        const uint32_t bSerial = b2d.afterSerial & 0x3FFFFFFFu;
                        if (s_rdHasLastBoundary && bSerial >= s_rdLastBoundarySerial)
                            rdRecordAcceptedGapLocked(bSerial - s_rdLastBoundarySerial);
                        s_rdLastBoundarySerial = bSerial;
                        s_rdHasLastBoundary = true;
                        s_rdCopyArmed = false;
                        s_rdRejRingHead = 0u;
                        s_rdRejRingCnt = 0u;
                        if (bIdx > 0u || s_rdBoundaries.empty())
                        {
                            s_rdBoundaries.push_back({bIdx, bSerial});
                            ++s_rdBoundariesTotal;
                        }
                    }
                    else
                    {
                        s_rdCopyArmed = true; // FIX-CUT3
                    }
                }
                else // FIX-CUT2E
                {
                    ++s_rdCopyRej; // FIX-CUT2E
                    if (std::strcmp(s_rdCutWhyReason, "no-clear") == 0)
                        s_rdCutWhyReason = "dup-copy"; // FIX-PA1b
                }
            }
            if (isSwapCopyArm && !isCopyBoundary) // FIX-PA1d
                s_rdCopyArmed = true;
            if (hasFlipDisp && (isCopyBoundary || isSwapCopyArm) && s_rdCutLogMode >= 1) // FIX-PA1e
            {
                static uint32_t s_pa1eLogFlips = 0u;
                ++s_pa1eLogFlips;
                if ((s_pa1eLogFlips % 200u) == 1u)
                {
                    ps2xSafeLog("[cutfix] PA1e copy recognised disp=%x flips=%u\n",
                                flipDispFbp, s_pa1eLogFlips);
                }
            }
            if (isFullScreenClear) // FEAT-RD54 // FEAT-RD55: record frame boundary with stricter hysteresis
            {
                const uint32_t bSerial = b2d.afterSerial & 0x3FFFFFFFu;
                const uint32_t bIdx = static_cast<uint32_t>(s_rd2dBatches.size());
                bool acceptBoundary = false;
                const bool isOpaque = !prim.abe; // FEAT-RD55: ABE=0 strictly opaque // FIX-CUT4
                if (!s_rdHasLastBoundary)
                {
                    if (isOpaque)
                    {
                        acceptBoundary = true;
                        s_rdHasLastBoundary = true;
                        s_rdLastBoundarySerial = bSerial;
                    }
                    else
                    {
                        s_rdCutWhyReason = "not-opaque"; // FIX-PA1b
                        s_rdCutWhyGap = 0u;
                        s_rdCutWhyMinGap = 0u;
                    }
                }
                else if (bSerial >= s_rdLastBoundarySerial)
                {
                    const uint32_t gap = bSerial - s_rdLastBoundarySerial;
                    const double minFloor = s_rdCutAdapt ? 40.0 : (s_rdPauseFixOn ? 64.0 : 300.0); // FIX-CUT1 // FIX-PA1d
                    const double minGap = std::max(minFloor, (isOpaque ? 0.75 : 0.9) * s_rdBoundaryEma); // FEAT-RD55 // FIX-CUT1
                    if (static_cast<double>(gap) >= minGap)
                    {
                        acceptBoundary = true;
                        rdRecordAcceptedGapLocked(gap); // FIX-PA1b
                        s_rdLastBoundarySerial = bSerial;
                    }
                    else if (s_rdPauseFixOn && s_rdNoCutStreak >= 3u) // FIX-PA1d
                    {
                        const uint32_t streak = s_rdNoCutStreak;
                        acceptBoundary = true;
                        s_rdBoundaryEma = static_cast<double>(std::max(gap, 64u));
                        s_rdLastBoundarySerial = bSerial;
                        s_rdNoCutStreak = 0u;
                        s_rdHighGapStreak = 0u;
                        if (s_rdCutLogMode >= 1)
                        {
                            ps2xSafeLog("[cutfix] breaker fired streak=%u gap=%u newEma=%.0f\n",
                                        streak, gap, s_rdBoundaryEma);
                        }
                    }
                    else
                    {
                        ++s_rdCutRej; // PROBE-CUT1
                        ++s_rdRejSinceLastPub; // PROBE-CUT1
                        if (gap < s_rdRejGapMin) s_rdRejGapMin = gap; // PROBE-CUT1
                        if (gap > s_rdRejGapMax) s_rdRejGapMax = gap; // PROBE-CUT1
                        s_rdRejGapSum += gap; // PROBE-CUT1
                        ++s_rdRejGapCnt; // PROBE-CUT1
                        s_rdRejRing[s_rdRejRingHead] = gap; // FIX-CUT1
                        s_rdRejRingHead = (s_rdRejRingHead + 1u) % 3u; // FIX-CUT1
                        if (s_rdRejRingCnt < 3u) ++s_rdRejRingCnt; // FIX-CUT1
                        if (s_rdCutAdapt && s_rdRejRingCnt == 3u) // FIX-CUT1
                        {
                            const uint32_t rMin = std::min(s_rdRejRing[0], std::min(s_rdRejRing[1], s_rdRejRing[2]));
                            const uint32_t rMax = std::max(s_rdRejRing[0], std::max(s_rdRejRing[1], s_rdRejRing[2]));
                            if (rMin >= 40u && static_cast<double>(rMax) <= 1.35 * static_cast<double>(rMin))
                            {
                                const double avg3 = static_cast<double>(s_rdRejRing[0] + s_rdRejRing[1] + s_rdRejRing[2]) / 3.0;
                                acceptBoundary = true;
                                s_rdBoundaryEma = 0.5 * s_rdBoundaryEma + 0.5 * avg3;
                                s_rdLastBoundarySerial = bSerial;
                            }
                        }
                        if (!acceptBoundary) // FIX-PA1b
                        {
                            s_rdCutWhyReason = "gap<minGap";
                            s_rdCutWhyGap = gap;
                            s_rdCutWhyMinGap = static_cast<uint32_t>(minGap);
                        }
                    }
                }
                else
                {
                    if (isOpaque)
                    {
                        acceptBoundary = true;
                        s_rdLastBoundarySerial = bSerial;
                    }
                    else
                    {
                        s_rdCutWhyReason = "not-opaque"; // FIX-PA1b
                        s_rdCutWhyGap = 0u;
                        s_rdCutWhyMinGap = 0u;
                    }
                }
                if (!acceptBoundary && (s_rdCutCopy || s_rdPauseFixOn) && s_rdCopyArmed) // FIX-CUT4 // FIX-PA1
                {
                    acceptBoundary = true;
                    s_rdLastBoundarySerial = bSerial;
                    s_rdHasLastBoundary = true;
                    ++s_rdArmedAcc;
                }
                if (acceptBoundary)
                {
                    s_rdBoundaries.push_back({bIdx, bSerial});
                    ++s_rdBoundariesTotal;
                    s_rdRejRingHead = 0u; // FIX-CUT1
                    s_rdRejRingCnt = 0u; // FIX-CUT1
                    s_rdCopyArmed = false; // FIX-CUT4
                }
            }
            s_rd2dVerts.insert(s_rd2dVerts.end(), triVerts, triVerts + addCount);
            s_rd2dBatches.push_back(b2d);
            if (s_rd78TrLogMode == 2) s_rd2dFba.push_back(static_cast<uint8_t>(ctx.fba & 1ull)); // PROBE-RD78D
            if (s_rdCutLogMode == 2) // PROBE-PA1c
            {
                RdCutSeqRec rec{};
                rec.wantClear = wantClearCheck;
                rec.clr = isFullScreenClear;
                rec.fade = isFadeQuad;
                rec.wantCopy = wantCopyCheck;
                rec.copy = isCopyBoundary;
                rec.full = fullScreenProbe;
                rec.dispFbp = ps2xRdIsDisplayFbp(ctx.frame.fbp);
                rec.noColour = noColour;
                s_rdCutSeqRecs.push_back(rec);
            }
            } // T144
        }
    }
    if (g_rdpOn) { ++s_rdpQueueDraws; if ((s_rdpQueueDraws & 1023u) == 0u) rdpMaybeReport(); } // PROBE-RDP
    GwScope gwS(5); // PROBE-GW primbuild
    s_rdLatchPrims.fetch_add(1u, std::memory_order_relaxed); // FEAT-RD50
    if (g_gwOn) ps2_gw_count(0, 1); // PROBE-GW prims
    if (s_gsSkipActive) // PROBE-E3e
    {
        static auto s_lastSkipReportT = std::chrono::steady_clock::now();
        const auto now = std::chrono::steady_clock::now();
        if (std::chrono::duration_cast<std::chrono::milliseconds>(now - s_lastSkipReportT).count() >= 1000)
        {
            s_lastSkipReportT = now;
            ps2xSafeLog("[gsskip] skipped=%llu\n", static_cast<unsigned long long>(s_gsSkipCount.load(std::memory_order_relaxed)));
        }

        if (batch.state.prim.abe)
        {
            bool skip = (s_gsSkipTme0 && !batch.state.prim.tme);
            if (!skip && !s_gsSkipAbeVals.empty())
            {
                const uint64_t mode = batch.state.context.alpha & 0x000000FF000000FFull;
                for (uint64_t v : s_gsSkipAbeVals)
                {
                    if (v == mode)
                    {
                        skip = true;
                        break;
                    }
                }
            }
            if (skip)
            {
                s_gsSkipCount.fetch_add(1u, std::memory_order_relaxed);
                return;
            }
        }
    }
    if (!m_runPrims.empty() && (m_runSerial != m_stateSerial || s_rdRunIsGeom != isGeomKick)) // FEAT-RD18
    {
        if (g_gwOn) ps2_gw_count(3, 1); // PROBE-GW state-serial break
        flushPendingDraws();
    }
    if (m_runPrims.empty())
    {
        m_runState = batch.state;
        m_runSerial = m_stateSerial;
        s_rdRunIsGeom = isGeomKick; // FEAT-RD18
        if (m_runPrims.capacity() < 512u)
            m_runPrims.reserve(512u);
    }
    m_runPrims.emplace_back(); // PERF-GB: single-copy vertices straight into GSRunPrim slot
    GSRunPrim &rp = m_runPrims.back();
    const uint8_t vc = batch.vertexCount;
    rp.vertexCount = vc;
    for (uint8_t i = 0; i < vc; ++i)
        rp.vertices[static_cast<size_t>(i)] = m_vtxQueue[i];
    if (m_runPrims.size() >= 512u)
        flushPendingDraws();
}

static inline bool rt2DrawLogOn() // PROBE-RT2
{
    static const bool s_on = []() {
        const char *e = std::getenv("PS2X_RTDRAW_LOG");
        return e && e[0] == '1';
    }();
    return s_on;
}

void GS::flushPendingDraws() const
{
    if (m_runPrims.empty())
        return;
    GwScope gwS(6); // PROBE-GW statechg (run flush); backend SubmitRun re-scopes to vkrec
    if (g_gwOn) ps2_gw_count(2, 1); // PROBE-GW
    if (m_backend)
    {
        g_rdCurDrawIsGeom = ps2xRdActive() && s_rdRunIsGeom && (!ps2xRdHasDisplayFbp() || ps2xRdIsDisplayFbp(m_runState.context.frame.fbp)) && // FEAT-RD48 // FEAT-RD49
            rdScissorQualifies(static_cast<uint32_t>(m_runState.context.scissor.x1) + 1u - m_runState.context.scissor.x0, static_cast<uint32_t>(m_runState.context.scissor.y1) + 1u - m_runState.context.scissor.y0) && // FEAT-RD33b
            ps2xRdIsMainPass(m_runState.context.frame.fbp, static_cast<uint64_t>(m_runState.context.xyoffset.ofx) | (static_cast<uint64_t>(m_runState.context.xyoffset.ofy) << 32)); // FEAT-RD23 // FEAT-RD18 // FEAT-RD19: off-screen RT draws still rasterised
        const uint64_t gqS0 = __rdtsc(); // PROBE-GQ2
        m_backend->SubmitRun(m_runState, m_runPrims.data(), m_runPrims.size());
        g_gqSubmit.fetch_add(__rdtsc() - gqS0, std::memory_order_relaxed);
        g_gqDraws.fetch_add(m_runPrims.size(), std::memory_order_relaxed);
    }
    else if (rt2DrawLogOn() && !ps2xRdIsDisplayFbp(m_runState.context.frame.fbp)) // PROBE-RT2
    {
        static uint32_t s_feSeq = 0u;
        const uint32_t seq = ++s_feSeq;
        if (seq <= 400u)
        {
            const GSContext &ctx = m_runState.context;
            const int ofx = ctx.xyoffset.ofx >> 4;
            const int ofy = ctx.xyoffset.ofy >> 4;
            double minX = 1e9, minY = 1e9, maxX = -1e9, maxY = -1e9;
            for (const auto &rp : m_runPrims)
            {
                for (uint8_t vi = 0; vi < rp.vertexCount; ++vi)
                {
                    const double vx = static_cast<double>(rp.vertices[vi].x) - ofx;
                    const double vy = static_cast<double>(rp.vertices[vi].y) - ofy;
                    if (vx < minX) minX = vx;
                    if (vx > maxX) maxX = vx;
                    if (vy < minY) minY = vy;
                    if (vy > maxY) maxY = vy;
                }
            }
            ps2xSafeLog("[rtdraw] seq=%u fbp=0x%x fbw=%u psm=0x%x fbmsk=0x%08x prim=0x%x nv=%u tme=%d tex0{tbp=0x%x psm=0x%x %ux%u cbp=0x%x} alpha=0x%llx test=0x%llx zbuf{zbp=0x%x zmsk=%d} scissor=(%d,%d,%d,%d) bbox=(%g,%g,%g,%g) backend=skipped why=no-backend isGeom=%d\n",
                        seq, ctx.frame.fbp, ctx.frame.fbw, ctx.frame.psm, ctx.frame.fbmsk,
                        static_cast<unsigned>(m_runState.prim.type), static_cast<unsigned>(m_runPrims.size()),
                        m_runState.prim.tme ? 1 : 0, ctx.tex0.tbp0, ctx.tex0.psm,
                        m_runState.textureWidth, m_runState.textureHeight, ctx.tex0.cbp,
                        static_cast<unsigned long long>(ctx.alpha), static_cast<unsigned long long>(ctx.test),
                        ctx.zbuf.zbp, ctx.zbuf.zmask ? 1 : 0,
                        ctx.scissor.x0, ctx.scissor.y0, ctx.scissor.x1, ctx.scissor.y1,
                        minX, minY, maxX, maxY, 0);
        }
    }
    m_runPrims.clear();
}

void GS::flushDeferredOrdered()
{
    flushPendingDraws();
    flushDeferredDisplayCopy(m_backend.get());
}

GSPrimitiveBatch GS::buildDrawBatch(int vertexCount) const
{
    GSPrimitiveBatch batch{};
    batch.vertexCount = static_cast<uint8_t>(std::min(vertexCount, 3));
    for (int i = 0; i < batch.vertexCount; ++i)
        batch.vertices[static_cast<size_t>(i)] = m_vtxQueue[i];
    batch.state.context = m_ctx[m_prim.ctxt ? 1 : 0];
    batch.state.prim = m_prim;
    batch.state.texa = m_texa;
    batch.state.texclut = m_texclut;
    batch.state.pabe = m_pabe;
    batch.state.scanmsk = m_scanmsk;
    batch.state.dimx = m_dimx;
    batch.state.dthe = m_dthe;
    batch.state.colclamp = m_colclamp;
    batch.state.fogR = m_fogR;
    batch.state.fogG = m_fogG;
    batch.state.fogB = m_fogB;
    batch.state.textureWidth = static_cast<uint16_t>(1u << std::min<uint32_t>(batch.state.context.tex0.tw, 10u));
    batch.state.textureHeight = static_cast<uint16_t>(1u << std::min<uint32_t>(batch.state.context.tex0.th, 10u));
    const uint64_t tex1 = batch.state.context.tex1;
    const uint8_t mmag = static_cast<uint8_t>((tex1 >> 5u) & 0x1u);
    const uint8_t mmin = static_cast<uint8_t>((tex1 >> 6u) & 0x7u);
    batch.state.linearFilter = mmag != 0u || mmin == 1u || (mmin & 0x4u) != 0u;
    return batch;
}

void GS::updatePreferredDisplaySourceForDraw(const GSPrimitiveBatch &batch)
{
    const GSDrawState &state = batch.state;
    const GSContext &ctx = state.context;
    if (m_hasPreferredDisplaySource && ctx.frame.fbp == m_preferredDisplayDestFbp)
    {
        m_hasPreferredDisplaySource = false;
        flushDeferredOrdered();
    }
    if (state.prim.type != GS_PRIM_SPRITE || batch.vertexCount < 2u)
        return;

    const GSVertex &v0 = batch.vertices[0];
    const GSVertex &v1 = batch.vertices[1];
    int x0 = static_cast<int>(v0.x) - (ctx.xyoffset.ofx >> 4);
    int y0 = static_cast<int>(v0.y) - (ctx.xyoffset.ofy >> 4);
    int x1 = static_cast<int>(v1.x) - (ctx.xyoffset.ofx >> 4);
    int y1 = static_cast<int>(v1.y) - (ctx.xyoffset.ofy >> 4);
    if (x0 > x1) std::swap(x0, x1);
    if (y0 > y1) std::swap(y0, y1);
    const int spanW = std::max(1, x1 - x0);
    const int spanH = std::max(1, y1 - y0);
    const int xEnd = x0 + spanW - 1;
    const int yEnd = y0 + spanH - 1;

    const uint8_t alphaMode = static_cast<uint8_t>(ctx.alpha & 0xFFu);
    const uint8_t alphaFix = static_cast<uint8_t>((ctx.alpha >> 32u) & 0xFFu);

    const bool covers = (x0 <= ctx.scissor.x0 && y0 <= ctx.scissor.y0 &&
                         xEnd >= ctx.scissor.x1 && yEnd >= ctx.scissor.y1 &&
                         spanW >= 320 && spanH >= 224);

    const bool isColIdentity = (v1.r == 0x80u && v1.g == 0x80u && v1.b == 0x80u);

    // Alpha blending condition:
    // Existing rule: alphaMode == 0x64 && (alphaFix == 0x60 || alphaFix == 0x80)
    // Relaxed rule: alphaFix in range 0x40..0x80 with standard blend OR abe==1 with colour modulation 0x80
    const bool alphaAccept = (alphaMode == 0x64u && (alphaFix == 0x60u || alphaFix == 0x80u)) ||
                             (alphaMode == 0x64u && (alphaFix >= 0x40u && alphaFix <= 0x80u)) ||
                             isColIdentity;

    // Task CO: the 512x448 movie display copy is drawn through context 1 (prim.ctxt == 0), so ctxt is no longer required
    const bool displayCopy = state.prim.tme && state.prim.abe && state.prim.fst &&
                             ctx.frame.fbp != ctx.tex0.tbp0 && covers && alphaAccept;

    if (displayCopy)
    {
        s_coRecognised.fetch_add(1u, std::memory_order_relaxed);
        m_preferredDisplaySourceFrame = {ctx.tex0.tbp0, ctx.tex0.tbw, ctx.tex0.psm, 0u};
        m_preferredDisplayDestFbp = ctx.frame.fbp;
        m_hasPreferredDisplaySource = true;
    }

    checkPeriodicCoLog();
    uint32_t loggedCount = covers ? s_coAlphaLogged.fetch_add(1u, std::memory_order_relaxed) : 1000u;
    if (loggedCount < 6u)
    {
        probe_ae::bhLog("[probe] co disp alphaReg=0x%llx mode=0x%x fix=0x%x covers=%u displayCopy=%u tme=%u abe=%u fst=%u ctxt=%u fbp=0x%x tbp0=0x%x\n",
                        (unsigned long long)ctx.alpha, (unsigned)alphaMode, (unsigned)alphaFix,
                        covers ? 1u : 0u, displayCopy ? 1u : 0u,
                        (unsigned)state.prim.tme, (unsigned)state.prim.abe, (unsigned)state.prim.fst,
                        (unsigned)state.prim.ctxt, (unsigned)ctx.frame.fbp, (unsigned)ctx.tex0.tbp0);
    }
}
