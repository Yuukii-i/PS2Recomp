#include "Common.h"
#include "RPC.h"
#include "../../../../include/probe_ae.h"
#include "../Stubs/SIF.h"
#include "../Stubs/Pad.h"
#include "../Stubs/VfiArchive.h"
#include "../../ps2_iop_transport.h"

void ps2xSafeLog(const char *fmt, ...);
extern "C" bool IsGamepadAvailable(int gamepad);
extern std::atomic<uint16_t> g_hostPadButtons;
extern std::atomic<uint32_t> g_trackedCurVtable;
extern std::atomic<bool> g_movieSeekDone;
extern std::atomic<uint32_t> g_movieReadsCount;
extern std::atomic<uint32_t> g_trackedCurScene;

// FEAT-DE: Main character selector (0 = boy, 1 = girl, -1 = unset)
std::atomic<int> g_mcPendingChoice{-1};

void ps2xMcInit() // FEAT-DE
{
    static std::once_flag s_once;
    std::call_once(s_once, []() {
        const char *env = std::getenv("PS2X_MC");
        if (!env || env[0] == '\0')
            return;
        if (std::strcmp(env, "boy") == 0)
        {
            g_mcPendingChoice.store(0, std::memory_order_relaxed);
            ps2xSafeLog("[mc] requested=boy\n");
        }
        else if (std::strcmp(env, "girl") == 0)
        {
            g_mcPendingChoice.store(1, std::memory_order_relaxed);
            ps2xSafeLog("[mc] requested=girl\n");
        }
    });
}

#include <atomic>
#include <mutex>
#include <cstring>
#include <string>
#include <vector>
#include <thread>
#include <algorithm>
#include <set>
#include <tuple>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <array>
#include <deque> // FIX-AU5
#include <condition_variable> // PERF-IOP1
#include "probe_ae.h"

// PERF-AU1 / PERF-AU3B: Local declarations for ps2xIOP diagnostics (header rule safe).
namespace ps2x::iop
{
    struct LibsdDiagSnapshot
    {
        uint64_t totalCalls = 0u;
        uint64_t keyOns = 0u;
        uint64_t transferBytes = 0u;
        std::array<uint64_t, 28> ordinalCounts{};
        uint64_t naxCalls = 0u;
        uint64_t naxChanged = 0u;
        uint64_t envxCalls = 0u;
        uint64_t envxChanged = 0u;
    };

    struct Sg2DiagSnapshot
    {
        uint32_t sg2Base = 0u;
        uint64_t heartbeatCount = 0u;
        uint64_t tickCount = 0u;
        uint64_t naxPollCount = 0u;
        uint32_t lastReturnPointer = 0u;
        uint32_t lastIopStatusNonZero = 0u;
        uint32_t vblankHandlers = 0u;
        uint64_t vblankDelivered = 0u;
    };

    void getLibsdDiagnostics(LibsdDiagSnapshot &outSnapshot, std::vector<std::string> &outPendingLogs);
    void getSg2DiagSnapshot(Sg2DiagSnapshot &outSnapshot);
    void getSg2QueueDiag(std::string &out); // PROBE-AU3C
}

uint64_t ps2xAu6FramesMixed(); // PROBE-AU6
uint64_t ps2xAu6FramesConsumed(); // PROBE-AU6
static uint8_t *s_au6Rdram = nullptr; // PROBE-AU6
static std::atomic<uint64_t> s_au6Hv{0}; // PROBE-AU7

namespace
{
    bool isSg2LleEnabled()
    {
        static const bool enabled = []() {
            const char *env = std::getenv("PS2X_SG2_LLE");
            return !env || env[0] == '\0' || std::strcmp(env, "0") != 0; // FIX-AU10
        }();
        return enabled;
    }

    // PERF-AU3: Stream byte counter + SG2 opcode histogram for [sg2lle] diagnostics.
    std::atomic<uint64_t> g_sg2LleStreamBytes{0u};
    std::mutex g_sg2LleHistMutex;
    std::array<uint64_t, 36> g_sg2LleOpHist{};
    uint64_t g_sg2LleOpOther = 0u;

    void recordSg2LlePackets(const uint8_t *sendBuf, uint32_t sendSize)
    {
        if (!sendBuf || sendSize < 16u)
            return;
        const uint32_t count = sendSize / 16u;
        std::lock_guard<std::mutex> lock(g_sg2LleHistMutex);
        static uint32_t s_sg2PktLogCount = 0u; // PROBE-AU3C
        for (uint32_t i = 0u; i < count; ++i)
        {
            uint32_t op = 0u;
            std::memcpy(&op, sendBuf + i * 16u, sizeof(op));
            if ((op == 0x18u || op == 0x1Cu || op == 0x19u || op == 0x1Du || op == 0x1Au || op == 0x1Bu) && s_sg2PktLogCount < 80u) // PROBE-AU3H
            { // PROBE-AU3C
                uint32_t w[4]{}; // PROBE-AU3C
                std::memcpy(w, sendBuf + i * 16u, sizeof(w)); // PROBE-AU3C
                ++s_sg2PktLogCount; // PROBE-AU3C
                ::ps2xSafeLog("[sg2pkt] op=0x%02x w0=0x%08x w1=0x%08x w2=0x%08x w3=0x%08x\n", // PROBE-AU3C
                              op, w[0], w[1], w[2], w[3]); // PROBE-AU3C
            } // PROBE-AU3C
            if (op < g_sg2LleOpHist.size())
                ++g_sg2LleOpHist[op];
            else
                ++g_sg2LleOpOther;
        }
    }

    void flushSg2LleDiagnostics(uint32_t packetCount, uint32_t statusNonZeroBytes, bool countRpc)
    {
        static std::mutex s_diagMutex;
        static uint64_t s_rpcCalls = 0u;
        static uint64_t s_packets = 0u;
        static uint32_t s_lastStatusNonZero = 0u;
        static uint64_t s_lastStreamBytes = 0u;
        static auto s_lastReport = std::chrono::steady_clock::now();

        ps2x::iop::LibsdDiagSnapshot snap{};
        std::vector<std::string> pendingLogs;
        ps2x::iop::getLibsdDiagnostics(snap, pendingLogs);
        ps2x::iop::Sg2DiagSnapshot sg2Snap{}; // PERF-AU3B
        ps2x::iop::getSg2DiagSnapshot(sg2Snap);

        for (const std::string &line : pendingLogs)
        {
            ::ps2xSafeLog("[sg2lle:libsd] %s\n", line.c_str());
        }

        std::lock_guard<std::mutex> lock(s_diagMutex);
        if (countRpc)
        {
            ++s_rpcCalls;
            s_packets += packetCount;
            s_lastStatusNonZero = statusNonZeroBytes;
        }

        const auto now = std::chrono::steady_clock::now();
        const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(now - s_lastReport).count();
        if (elapsedMs >= 5000)
        {
            s_lastReport = now;
            const uint64_t totalStreamBytes = g_sg2LleStreamBytes.load(std::memory_order_relaxed);
            const uint64_t deltaStreamBytes = totalStreamBytes - s_lastStreamBytes;
            s_lastStreamBytes = totalStreamBytes;
            const double streamKBps = (elapsedMs > 0)
                                          ? (static_cast<double>(deltaStreamBytes) / 1024.0) / (static_cast<double>(elapsedMs) / 1000.0)
                                          : 0.0;

            std::string opHistStr;
            {
                std::lock_guard<std::mutex> hlock(g_sg2LleHistMutex);
                for (size_t i = 0u; i < g_sg2LleOpHist.size(); ++i)
                {
                    if (g_sg2LleOpHist[i] == 0u)
                        continue;
                    char entry[32];
                    std::snprintf(entry, sizeof(entry), "%s%02zx:%llu",
                                  opHistStr.empty() ? "" : ",", i,
                                  static_cast<unsigned long long>(g_sg2LleOpHist[i]));
                    opHistStr += entry;
                }
                if (g_sg2LleOpOther != 0u)
                {
                    char entry[32];
                    std::snprintf(entry, sizeof(entry), "%sother:%llu",
                                  opHistStr.empty() ? "" : ",",
                                  static_cast<unsigned long long>(g_sg2LleOpOther));
                    opHistStr += entry;
                }
            }

            const double xferKB = static_cast<double>(snap.transferBytes) / 1024.0;
            ::ps2xSafeLog(
                "[sg2lle] rpc=%llu pkts=%llu libsd=%llu keyOns=%llu xferKB=%.2f streamKB/s=%.2f statusNonZero=%u "
                "hb=%llu tick=%llu naxPoll=%llu base=0x%08x ret=0x%08x iopNZ=%u nax=%llu/%llu envx=%llu/%llu vb=%u/%llu "
                "ops=[%s] calls(Init=%llu SetParam=%llu GetParam=%llu SetSwitch=%llu SetAddr=%llu GetAddr=%llu "
                "SetCoreAttr=%llu VoiceTrans=%llu BlockTrans=%llu VoiceTransStat=%llu BlockTransStat=%llu "
                "SetEffectAttr=%llu SetTransIntr=%llu)\n",
                static_cast<unsigned long long>(s_rpcCalls),
                static_cast<unsigned long long>(s_packets),
                static_cast<unsigned long long>(snap.totalCalls),
                static_cast<unsigned long long>(snap.keyOns),
                xferKB,
                streamKBps,
                s_lastStatusNonZero,
                static_cast<unsigned long long>(sg2Snap.heartbeatCount),
                static_cast<unsigned long long>(sg2Snap.tickCount),
                static_cast<unsigned long long>(sg2Snap.naxPollCount),
                sg2Snap.sg2Base,
                sg2Snap.lastReturnPointer,
                sg2Snap.lastIopStatusNonZero,
                static_cast<unsigned long long>(snap.naxCalls),
                static_cast<unsigned long long>(snap.naxChanged),
                static_cast<unsigned long long>(snap.envxCalls),
                static_cast<unsigned long long>(snap.envxChanged),
                sg2Snap.vblankHandlers,
                static_cast<unsigned long long>(sg2Snap.vblankDelivered),
                opHistStr.c_str(),
                static_cast<unsigned long long>(snap.ordinalCounts[4]),
                static_cast<unsigned long long>(snap.ordinalCounts[5]),
                static_cast<unsigned long long>(snap.ordinalCounts[6]),
                static_cast<unsigned long long>(snap.ordinalCounts[7]),
                static_cast<unsigned long long>(snap.ordinalCounts[9]),
                static_cast<unsigned long long>(snap.ordinalCounts[10]),
                static_cast<unsigned long long>(snap.ordinalCounts[11]),
                static_cast<unsigned long long>(snap.ordinalCounts[17]),
                static_cast<unsigned long long>(snap.ordinalCounts[18]),
                static_cast<unsigned long long>(snap.ordinalCounts[19]),
                static_cast<unsigned long long>(snap.ordinalCounts[20]),
                static_cast<unsigned long long>(snap.ordinalCounts[23]),
                static_cast<unsigned long long>(snap.ordinalCounts[26]));
            std::string qdiag; // PROBE-AU3C
            ps2x::iop::getSg2QueueDiag(qdiag); // PROBE-AU3C
            ::ps2xSafeLog("[sg2q] %s\n", qdiag.c_str()); // PROBE-AU3C
        }
    }
}
// PROBE-KY: ring of recent CID1 writes into EE RAM (for heap-corruption forensics)
struct Cid1WrNote { uint32_t dst, len, op; long long ms; };
static Cid1WrNote g_cid1WrRing[24]; static unsigned g_cid1WrIdx = 0;
void ps2xProbeCid1Note(uint32_t dst, uint32_t len, uint32_t op) { Cid1WrNote &n = g_cid1WrRing[g_cid1WrIdx++ % 24]; n.dst = dst; n.len = len; n.op = op; n.ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
void ps2xProbeCid1Dump(uint32_t addr) { const long long now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); for (unsigned i = 0; i < 24; ++i) { const Cid1WrNote &n = g_cid1WrRing[(g_cid1WrIdx + i) % 24]; if (n.len) std::printf("[heapbad] cid1 op=%u dst=%08x len=%x age_ms=%lld%s\n", n.op, n.dst, n.len, now - n.ms, (addr >= n.dst && addr < n.dst + n.len) ? " OVERLAPS-BAD-ADDR" : ""); } std::fflush(stdout); }



namespace probe_ae {
    std::atomic<uint64_t> s_cid1Fd3Offset{0};

    void onBpCloseLog(uint32_t fd, uint32_t freed_slots, uint32_t dev30_before, uint32_t dev30_after);
    void onBpDev30Log(uint32_t dev30);
}

struct DbcProfKey {
    uint32_t sid;
    uint32_t fno;
    bool operator==(const DbcProfKey &o) const { return sid == o.sid && fno == o.fno; }
};
struct DbcProfKeyHash {
    size_t operator()(const DbcProfKey &k) const { return (static_cast<size_t>(k.sid) * 31) ^ static_cast<size_t>(k.fno); }
};
static std::mutex s_dbcProfMutex;
static std::unordered_map<DbcProfKey, uint32_t, DbcProfKeyHash> s_dbcProfCounts;
static void recordDbcCall(uint32_t sid, uint32_t fno) {
    std::lock_guard<std::mutex> lock(s_dbcProfMutex);
    s_dbcProfCounts[{sid, fno}]++;
}
static std::atomic<uint32_t> s_padUpdateCalledCount{0};
static auto s_lastPadSecLog = std::chrono::steady_clock::now();

struct Sg2PacketKey {
    uint32_t op, a1, a2, a3;
    bool operator<(const Sg2PacketKey &o) const {
        return std::tie(op, a1, a2, a3) < std::tie(o.op, o.a1, o.a2, o.a3);
    }
};
static std::mutex s_sg2ProfMutex;
static std::unordered_map<uint32_t, uint32_t> s_sg2OpCounts;
static std::set<Sg2PacketKey> s_sg2DistinctPackets;
static auto s_lastSg2SecLog = std::chrono::steady_clock::now();
static std::atomic<uint32_t> g_lastSg2Pos{0};
extern "C" uint32_t ps2_getSg2Pos() { return g_lastSg2Pos.load(std::memory_order_relaxed); }
struct Sg2VoiceState {
    bool active = false;
    std::chrono::steady_clock::time_point keyOn{};
    uint64_t keyOnDeliveredVblank = 0;
};
static Sg2VoiceState s_sg2Voices[24] = {};
static std::mutex s_sg2VoiceMutex;
static uint64_t s_sg2CallCount = 0;

struct Sg2OpRecord {
    uint32_t op = 0;
    uint32_t a1 = 0, a2 = 0, a3 = 0;
    int32_t hleRet = 0;
};
static Sg2OpRecord s_sg2RecentOps[8] = {};
static size_t s_sg2RecentOpsIdx = 0;
static std::mutex s_sg2RecentMutex;
static std::atomic<uint32_t> s_sg2PollsSec{0};
static uint32_t s_lastSg2KeyOnMask = 0;
static std::chrono::steady_clock::time_point s_lastSg2KeyOnTime{};

std::atomic<uint32_t> g_diagSg2Fno0Calls{0};
std::atomic<uint32_t> g_diagDbcBufferWrites{0};
std::atomic<uint32_t> g_diagCid1Requests{0};
std::atomic<uint64_t> g_diagCid1BytesServed{0};
static std::mutex s_diagCid1PathMutex;
static char s_diagLastCid1Path[256] = "";

void diagGetLastCid1Path(char *out, size_t maxLen)
{
    if (!out || maxLen == 0) return;
    std::lock_guard<std::mutex> lock(s_diagCid1PathMutex);
    std::strncpy(out, s_diagLastCid1Path, maxLen - 1);
    out[maxLen - 1] = '\0';
}

void diagSetLastCid1Path(const std::string &path)
{
    std::lock_guard<std::mutex> lock(s_diagCid1PathMutex);
    std::strncpy(s_diagLastCid1Path, path.c_str(), sizeof(s_diagLastCid1Path) - 1);
    s_diagLastCid1Path[sizeof(s_diagLastCid1Path) - 1] = '\0';
}

namespace ps2_syscalls
{
struct Cid1StreamJob
{
    int fd = -1;
    uint32_t slotPtr = 0;
    uint32_t seq = 0;
};
static std::mutex s_cid1JobsMutex;
static std::vector<Cid1StreamJob> s_cid1StreamJobs;

// FIX-AU5: Deferred CID1 op 0x07 stream-read completion queue.
struct PendingCid1Reply
{
    uint8_t replyBytes[112]{};
    uint32_t slotPtr = 0;
    uint32_t slotOffset = 0;
    uint64_t dueVbl = 0;
    uint8_t *rdram = nullptr;
    PS2Runtime *runtime = nullptr;
    uint32_t completionSema = 0; // PERF-IOP1
};
static std::mutex s_cid1LatMutex;
static std::deque<PendingCid1Reply> s_cid1PendingReplies;
static uint64_t s_cid1VblankCounter = 0;

// FEAT-E8c: Check if PS2 DVD load timing emulation is enabled (PS2X_LOAD_TIMING=fast disables; default ON)
static inline bool isLoadTimingEnabled() noexcept
{
    static const bool s_enabled = []() -> bool {
        const char *env = std::getenv("PS2X_LOAD_TIMING");
        if (env && std::strcmp(env, "fast") == 0)
            return false;
        return true;
    }();
    return s_enabled;
}

// FEAT-E8c: PS2 DVD drive timing model
static double getDvdRateIn() noexcept
{
    static const double s_val = []() -> double {
        const char *env = std::getenv("PS2X_DVD_RATE_IN");
        if (env && env[0] != '\0')
        {
            char *end = nullptr;
            double v = std::strtod(env, &end);
            if (end != env && v > 0.0) return v;
        }
        return 2.4e6;
    }();
    return s_val;
}

static double getDvdRateOut() noexcept
{
    static const double s_val = []() -> double {
        const char *env = std::getenv("PS2X_DVD_RATE_OUT");
        if (env && env[0] != '\0')
        {
            char *end = nullptr;
            double v = std::strtod(env, &end);
            if (end != env && v > 0.0) return v;
        }
        return 5.4e6;
    }();
    return s_val;
}

static double getDvdSeekMinMs() noexcept
{
    static const double s_val = []() -> double {
        const char *env = std::getenv("PS2X_DVD_SEEK_MIN_MS");
        if (env && env[0] != '\0')
        {
            char *end = nullptr;
            double v = std::strtod(env, &end);
            if (end != env && v >= 0.0) return v;
        }
        return 30.0;
    }();
    return s_val;
}

static double getDvdSeekMaxMs() noexcept
{
    static const double s_val = []() -> double {
        const char *env = std::getenv("PS2X_DVD_SEEK_MAX_MS");
        if (env && env[0] != '\0')
        {
            char *end = nullptr;
            double v = std::strtod(env, &end);
            if (end != env && v >= 0.0) return v;
        }
        return 150.0;
    }();
    return s_val;
}

struct Cid1DriveModel
{
    std::mutex mtx;
    uint32_t lastEndLsn = 0;
    double busyUntilVbl = 0.0;

    double advance(uint32_t lsn, uint64_t bytes, uint64_t curVbl, uint64_t *outDueVbl = nullptr)
    {
        std::lock_guard<std::mutex> lock(mtx);
        double rIn = getDvdRateIn();
        double rOut = getDvdRateOut();
        double lsnClamped = static_cast<double>(std::min<uint32_t>(lsn, 2295104u));
        double rate = rIn + (rOut - rIn) * (lsnClamped / 2295104.0);
        if (rate <= 0.0) rate = 2.4e6;

        double seekMin = getDvdSeekMinMs();
        double seekMax = getDvdSeekMaxMs();
        double seekMs = 0.0;
        if (lsn != lastEndLsn)
        {
            uint32_t absDiff = (lsn > lastEndLsn) ? (lsn - lastEndLsn) : (lastEndLsn - lsn);
            double diffClamped = static_cast<double>(std::min<uint32_t>(absDiff, 2295104u));
            seekMs = seekMin + (seekMax - seekMin) * (diffClamped / 2295104.0);
        }

        double costMs = seekMs + (static_cast<double>(bytes) / rate) * 1000.0 + 1.0;

        uint32_t sectors = static_cast<uint32_t>((bytes + 2047ull) / 2048ull);
        lastEndLsn = lsn + sectors;

        double curVblD = static_cast<double>(curVbl);
        double start = std::max(busyUntilVbl, curVblD);
        busyUntilVbl = start + (costMs / 16.683);

        if (outDueVbl)
        {
            uint64_t due = static_cast<uint64_t>(std::ceil(busyUntilVbl));
            if (due <= curVbl)
                due = curVbl + 1;
            *outDueVbl = due;
        }

        return costMs;
    }
};
static Cid1DriveModel s_cid1DriveModel;

// FEAT-E8c: Burst tracking state and DVD log rate limiter
static uint32_t s_cid1PendingLoadReads = 0;
static uint32_t s_cid1BurstReads = 0;
static uint64_t s_cid1BurstBytes = 0;
static uint64_t s_cid1BurstStartVbl = 0;
static std::atomic<uint32_t> s_dvdLogCount{0};

static uint64_t getCid1LatVbl() noexcept
{
    static const uint64_t s_lat = []() -> uint64_t {
        const char *env = std::getenv("PS2X_CID1_LAT_VBL");
        if (!env || env[0] == '\0')
            return 1ull;
        char *end = nullptr;
        unsigned long long val = std::strtoull(env, &end, 10);
        if (end == env)
            return 1ull;
        return static_cast<uint64_t>(val);
    }();
    return s_lat;
}

static void deliverCid1Batch(const std::deque<PendingCid1Reply> &batch, uint64_t vbl, uint32_t remaining)
{
    if (batch.empty())
        return;
    for (const auto &item : batch)
    {
        if (item.completionSema != 0u) // PERF-IOP1
        { // PERF-IOP1
            if (item.runtime && item.completionSema <= 0xFFFFu) // PERF-IOP1
            { // PERF-IOP1
                (void)item.runtime->eeScheduler().signalSemaphore(static_cast<int>(item.completionSema), true); // PERF-IOP1
            } // PERF-IOP1
            continue; // PERF-IOP1
        } // PERF-IOP1
        if (item.slotPtr != 0u && item.rdram != nullptr)
        {
            if (uint8_t *slotMem = getMemPtr(item.rdram, item.slotPtr))
            {
                slotMem[0x0B] |= 0x80;
                *reinterpret_cast<uint32_t *>(slotMem + 0x0C) = item.slotOffset;
            }
        }
        ps2_stubs::dispatchSifCommand(item.rdram, item.runtime, 1u, item.replyBytes, sizeof(item.replyBytes));
    }
    static std::atomic<uint32_t> s_cid1LatLogCount{0};
    if (s_cid1LatLogCount.fetch_add(1, std::memory_order_relaxed) < 200u)
    {
        ps2xSafeLog("[cid1lat] vbl=%llu delivered=%u pending=%u\n",
                    static_cast<unsigned long long>(vbl),
                    static_cast<unsigned>(batch.size()),
                    static_cast<unsigned>(remaining));
    }
}

static void flushAllCid1Pending()
{
    std::deque<PendingCid1Reply> toDeliver;
    uint64_t vbl = 0;
    bool logBurst = false;
    uint32_t bReads = 0;
    uint64_t bBytes = 0;
    uint64_t bSpan = 0;
    {
        std::lock_guard<std::mutex> lock(s_cid1LatMutex);
        if (s_cid1PendingReplies.empty())
            return;
        vbl = s_cid1VblankCounter;
        toDeliver.swap(s_cid1PendingReplies);
        for (const auto &item : toDeliver)
        {
            uint32_t cmd = *reinterpret_cast<const uint32_t *>(item.replyBytes);
            if ((cmd == 0x06u || cmd == 0x0Bu) && s_cid1PendingLoadReads > 0)
            {
                --s_cid1PendingLoadReads;
            }
        }
        if (s_cid1PendingLoadReads == 0 && s_cid1BurstReads > 0)
        {
            logBurst = true;
            bReads = s_cid1BurstReads;
            bBytes = s_cid1BurstBytes;
            bSpan = (vbl >= s_cid1BurstStartVbl) ? (vbl - s_cid1BurstStartVbl) : 0ull;
            s_cid1BurstReads = 0;
            s_cid1BurstBytes = 0;
        }
    }
    if (logBurst)
    {
        if (s_dvdLogCount.fetch_add(1, std::memory_order_relaxed) < 200u)
        {
            ps2xSafeLog("[dvd-burst] reads=%u bytes=%llu span=%llu vbl\n",
                        bReads,
                        static_cast<unsigned long long>(bBytes),
                        static_cast<unsigned long long>(bSpan));
        }
    }
    deliverCid1Batch(toDeliver, vbl, 0u);
}

static void onCid1Vblank()
{
    std::deque<PendingCid1Reply> toDeliver;
    uint64_t vbl = 0;
    uint32_t remaining = 0;
    bool logBurst = false;
    uint32_t bReads = 0;
    uint64_t bBytes = 0;
    uint64_t bSpan = 0;
    {
        std::lock_guard<std::mutex> lock(s_cid1LatMutex);
        vbl = ++s_cid1VblankCounter;
        // FEAT-E8c: Scan whole deque, deliver all items with dueVbl <= vbl while keeping relative order of remaining items
        std::deque<PendingCid1Reply> remainingReplies;
        for (auto &item : s_cid1PendingReplies)
        {
            if (item.dueVbl <= vbl)
            {
                uint32_t cmd = *reinterpret_cast<const uint32_t *>(item.replyBytes);
                if ((cmd == 0x06u || cmd == 0x0Bu) && s_cid1PendingLoadReads > 0)
                {
                    --s_cid1PendingLoadReads;
                }
                toDeliver.push_back(std::move(item));
            }
            else
            {
                remainingReplies.push_back(std::move(item));
            }
        }
        s_cid1PendingReplies = std::move(remainingReplies);
        remaining = static_cast<uint32_t>(s_cid1PendingReplies.size());

        // FEAT-E8c: When drive goes idle after a burst (no pending 0x06/0x0B items left), log burst
        if (s_cid1PendingLoadReads == 0 && s_cid1BurstReads > 0)
        {
            logBurst = true;
            bReads = s_cid1BurstReads;
            bBytes = s_cid1BurstBytes;
            bSpan = (vbl >= s_cid1BurstStartVbl) ? (vbl - s_cid1BurstStartVbl) : 0ull;
            s_cid1BurstReads = 0;
            s_cid1BurstBytes = 0;
        }
    }
    if (logBurst)
    {
        if (s_dvdLogCount.fetch_add(1, std::memory_order_relaxed) < 200u)
        {
            ps2xSafeLog("[dvd-burst] reads=%u bytes=%llu span=%llu vbl\n",
                        bReads,
                        static_cast<unsigned long long>(bBytes),
                        static_cast<unsigned long long>(bSpan));
        }
    }
    deliverCid1Batch(toDeliver, vbl, remaining);
}

// FIX-T3: Synchronous SifCallRpc blocking against modelled CID1/IOP completion time (PS2X_RPC_BLOCK=1).
static constexpr uint32_t kRpcBlockExternalType = 0x52504342u; // 'RPCB' // FIX-T3
struct PendingRpcBlock // FIX-T3
{ // FIX-T3
    uint64_t token = 0; // FIX-T3
    EeScheduler *sched = nullptr; // FIX-T3
    uint64_t dueVbl = 0; // FIX-T3
    uint64_t deadlineEeCycle = 0; // FIX-T3
    int tid = 0; // FIX-T3
    uint32_t sid = 0; // FIX-T3
    uint32_t fno = 0; // FIX-T3
}; // FIX-T3
static std::mutex s_rpcBlockMutex; // FIX-T3
static std::vector<PendingRpcBlock> s_pendingRpcBlocks; // FIX-T3
static std::atomic<bool> s_hasPendingRpcBlocks{false}; // FIX-T3
static std::atomic<uint64_t> s_nextRpcBlockToken{1}; // FIX-T3

static inline bool isRpcBlockEnabled() noexcept // FIX-T3
{ // FIX-T3
    static const bool s_enabled = []() -> bool { // FIX-T3
        const char *env = std::getenv("PS2X_RPC_BLOCK"); // FIX-T3
        return env && std::strcmp(env, "1") == 0; // FIX-T3
    }(); // FIX-T3
    return s_enabled; // FIX-T3
} // FIX-T3

static void deliverRpcBlocks(uint64_t vbl) // FIX-T3
{ // FIX-T3
    if (!s_hasPendingRpcBlocks.load(std::memory_order_acquire)) // FIX-T3
        return; // FIX-T3
    std::vector<PendingRpcBlock> ready; // FIX-T3
    { // FIX-T3
        std::lock_guard<std::mutex> lock(s_rpcBlockMutex); // FIX-T3
        auto it = s_pendingRpcBlocks.begin(); // FIX-T3
        while (it != s_pendingRpcBlocks.end()) // FIX-T3
        { // FIX-T3
            if (it->dueVbl <= vbl) // FIX-T3
            { // FIX-T3
                ready.push_back(*it); // FIX-T3
                it = s_pendingRpcBlocks.erase(it); // FIX-T3
            } // FIX-T3
            else // FIX-T3
            { // FIX-T3
                ++it; // FIX-T3
            } // FIX-T3
        } // FIX-T3
        s_hasPendingRpcBlocks.store(!s_pendingRpcBlocks.empty(), std::memory_order_release); // FIX-T3
    } // FIX-T3
    for (const auto &entry : ready) // FIX-T3
    { // FIX-T3
        if (entry.sched) // FIX-T3
        { // FIX-T3
            entry.sched->completeExternalWait(kRpcBlockExternalType, entry.token, 0); // FIX-T3
        } // FIX-T3
    } // FIX-T3
} // FIX-T3

static void checkRpcBlockTimeouts(EeScheduler *sched, uint64_t eeCycle) // FIX-T3
{ // FIX-T3
    if (!sched || !s_hasPendingRpcBlocks.load(std::memory_order_acquire)) // FIX-T3
        return; // FIX-T3
    constexpr uint64_t kMaxBlockCycles = 10ull * EeScheduler::kEeClockHz; // FIX-T3
    std::vector<PendingRpcBlock> timedOut; // FIX-T3
    { // FIX-T3
        std::lock_guard<std::mutex> lock(s_rpcBlockMutex); // FIX-T3
        auto it = s_pendingRpcBlocks.begin(); // FIX-T3
        while (it != s_pendingRpcBlocks.end()) // FIX-T3
        { // FIX-T3
            if (it->sched == sched) // FIX-T3
            { // FIX-T3
                if (it->deadlineEeCycle == 0u) // FIX-T3
                { // FIX-T3
                    it->deadlineEeCycle = eeCycle + kMaxBlockCycles; // FIX-T3
                } // FIX-T3
                else if (eeCycle >= it->deadlineEeCycle) // FIX-T3
                { // FIX-T3
                    timedOut.push_back(*it); // FIX-T3
                    it = s_pendingRpcBlocks.erase(it); // FIX-T3
                    continue; // FIX-T3
                } // FIX-T3
            } // FIX-T3
            ++it; // FIX-T3
        } // FIX-T3
        s_hasPendingRpcBlocks.store(!s_pendingRpcBlocks.empty(), std::memory_order_release); // FIX-T3
    } // FIX-T3
    for (const auto &entry : timedOut) // FIX-T3
    { // FIX-T3
        ps2xSafeLog("[rpcblock] timeout tid=%d sid=0x%08x fno=0x%x\n", // FIX-T3
                    entry.tid, entry.sid, entry.fno); // FIX-T3
        entry.sched->completeExternalWait(kRpcBlockExternalType, entry.token, 0); // FIX-T3
    } // FIX-T3
} // FIX-T3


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
        SifRpcDebugEvent makeRpcDebugEvent(const char *op, R5900Context *ctx, PS2Runtime *runtime)
        {
            SifRpcDebugEvent event{};
            event.op = op;
            event.pc = ctx ? ctx->pc : 0u;
            event.ra = ctx ? getRegU32(ctx, 31) : 0u;
            event.threadId = runtime ? static_cast<uint32_t>(runtime->eeScheduler().currentThreadId()) : 0u;
            return event;
        }

        void pushSifRpcDebugEventLocked(SifRpcDebugEvent event)
        {
            event.seq = ++g_sif_rpc_debug_next_seq;
            g_sif_rpc_debug_history[event.seq % kSifRpcDebugHistoryCount] = event;
        }

        void pushSifRpcDebugEvent(SifRpcDebugEvent event)
        {
            std::lock_guard<std::mutex> lock(g_rpc_mutex);
            pushSifRpcDebugEventLocked(event);
        }

        struct RpcHleCallContext
        {
            uint8_t *rdram = nullptr;
            R5900Context *ctx = nullptr;
            PS2Runtime *runtime = nullptr;
            uint32_t clientPtr = 0;
            uint32_t sid = 0;
            uint32_t rpcNum = 0;
            uint32_t mode = 0;
            uint32_t sendBuf = 0;
            uint32_t sendSize = 0;
            uint32_t recvBuf = 0;
            uint32_t recvSize = 0;
            uint32_t endFunc = 0;
            uint32_t endParam = 0;
        };

        using RpcHleCallHandler = std::function<int32_t(const RpcHleCallContext &)>;
        using RpcHleBindHandler = std::function<void(uint32_t sid, uint32_t clientPtr)>;

        struct RpcHleService
        {
            uint32_t sid = 0;
            std::string name;
            RpcHleBindHandler onBind;
            RpcHleCallHandler onCall;
        };

        static std::unordered_map<uint32_t, RpcHleService> s_rpcHleServices;
        static uint32_t s_iopSregs[32] = {};

        static uint32_t s_dbcSeq = 1u;
        static uint32_t s_dbcPort0BufA = 0x00784D40u;
        static uint32_t s_dbcPort0BufB = 0x00784DC0u;
        static uint32_t s_dbcPort1BufA = 0x00784E80u;
        static uint32_t s_dbcPort1BufB = 0x00784F00u;
        static uint32_t s_dbcWorkAddr = 0x00757D40u;

        static void dbcWritePacket(uint8_t *rdram, uint32_t addr, const ps2_stubs::PadInputState &pad, uint32_t seq)
        {
            if (!rdram || addr == 0 || addr >= 0x02000000u) return;
            uint8_t *dst = getMemPtr(rdram, addr);
            if (!dst) return;

            // Layout verified in PCSX2 (idle pad, buffer 0x784D40): header `01 0a 06 04 01`, byte +2 = payload
            // length (6), payload at +0x1C = {buttons_lo, buttons_hi (active low), then four stick bytes},
            // sequence counter at +0x7C. The EE copies [+2] bytes from +0x1C (func 0x405700); the old layout
            // (len 0x20, payload starting `00 73`) made the game see START/SELECT/D-pad permanently held,
            // so a real key press never produced a press edge.
            std::memset(dst, 0, 0x7C);
            dst[0x00] = 0x01;
            dst[0x01] = 0x0A;
            dst[0x02] = 0x06; // payload length
            dst[0x03] = 0x04;
            dst[0x04] = 0x01;

            dst[0x1C + 0x00] = static_cast<uint8_t>(pad.buttons & 0xFFu);
            dst[0x1C + 0x01] = static_cast<uint8_t>((pad.buttons >> 8u) & 0xFFu);
            dst[0x1C + 0x02] = pad.rx;
            dst[0x1C + 0x03] = pad.ry;
            dst[0x1C + 0x04] = pad.lx;
            dst[0x1C + 0x05] = pad.ly;
            // Trailing bytes seen in the real idle buffer (beyond the 6-byte payload).
            dst[0x22] = 0xFF;
            dst[0x23] = 0xFF;
            dst[0x24] = 0x0F;

            // sequence counter at +0x7C:
            std::memcpy(dst + 0x7C, &seq, sizeof(seq));
        }

        static void dbcUpdatePadBuffers(uint8_t *rdram, PS2Runtime *runtime)
        {
            if (!rdram) return;
            ps2_stubs::PadInputState pad0 = ps2_stubs::getCurrentPadInput(0, runtime);

            s_dbcSeq++;
            uint32_t activeBuf0 = (s_dbcSeq & 1) ? s_dbcPort0BufB : s_dbcPort0BufA;
            uint32_t olderBuf0  = (s_dbcSeq & 1) ? s_dbcPort0BufA : s_dbcPort0BufB;

            if (olderBuf0)  dbcWritePacket(rdram, olderBuf0, pad0, s_dbcSeq - 1);
            if (activeBuf0) dbcWritePacket(rdram, activeBuf0, pad0, s_dbcSeq);

            if (s_dbcPort1BufA && s_dbcPort1BufB) {
                ps2_stubs::PadInputState pad1 = ps2_stubs::getCurrentPadInput(1, runtime);
                uint32_t activeBuf1 = (s_dbcSeq & 1) ? s_dbcPort1BufB : s_dbcPort1BufA;
                uint32_t olderBuf1  = (s_dbcSeq & 1) ? s_dbcPort1BufA : s_dbcPort1BufB;
                dbcWritePacket(rdram, olderBuf1, pad1, s_dbcSeq - 1);
                dbcWritePacket(rdram, activeBuf1, pad1, s_dbcSeq);
            }

            if (s_dbcWorkAddr) {
                if (uint8_t *workDst = getMemPtr(rdram, s_dbcWorkAddr)) {
                    uint32_t status0 = 1; // Port 0 connected
                    uint32_t status1 = 1; // Port 1 connected
                    std::memcpy(workDst, &status0, 4);
                    std::memcpy(workDst + 4, &status1, 4);
                }
            }
            g_diagDbcBufferWrites.fetch_add(1, std::memory_order_relaxed);

            s_padUpdateCalledCount.fetch_add(1, std::memory_order_relaxed);
            auto padNow = std::chrono::steady_clock::now();
            if (std::chrono::duration_cast<std::chrono::milliseconds>(padNow - s_lastPadSecLog).count() >= 1000)
            {
                s_lastPadSecLog = padNow;
                {
                    std::lock_guard<std::mutex> lock(s_dbcProfMutex);
                    for (const auto &pair : s_dbcProfCounts)
                    {
                        if (pair.second > 0)
                        {
                            ps2xSafeLog("[dbc] sid=0x%08x fno=0x%04x n=%u\n", pair.first.sid, pair.first.fno, pair.second);
                        }
                    }
                    s_dbcProfCounts.clear();
                }
                uint32_t upd = s_padUpdateCalledCount.exchange(0, std::memory_order_relaxed);
                if (upd > 0)
                {
                    bool kd = (::g_hostPadButtons.load(std::memory_order_relaxed) != 0) || (pad0.buttons != 0xFFFFu);
                    bool gp = IsGamepadAvailable(0);
                    ps2xSafeLog("[pad] updateCalled=%u keyDown=%s gamepad=%s\n", upd, kd ? "true" : "false", gp ? "true" : "false");
                }
            }
        }

        static void initRpcHleServices()
        {
            static bool s_initialized = false;
            if (s_initialized) return;
            s_initialized = true;

            // 0x80001300: DBC Base service
            s_rpcHleServices[0x80001300u] = {
                0x80001300u,
                "DBC_BASE",
                [](uint32_t sid, uint32_t clientPtr) {
                    if (isVerboseLog()) {
                        ps2xSafeLog( "[rpc:dbc] Bound DBC_BASE (0x%08x) client=0x%08x\n", sid, clientPtr);
                        fflush(stderr);
                    }
                },
                [](const RpcHleCallContext &call) -> int32_t {
                    recordDbcCall(call.sid, call.rpcNum);
                    if (isVerboseLog()) {
                        ps2xSafeLog( "[rpc:dbc] Call DBC_BASE fno=0x%x sendBuf=0x%08x (%u) recvBuf=0x%08x (%u)\n",
                                call.rpcNum, call.sendBuf, call.sendSize, call.recvBuf, call.recvSize);
                        fflush(stderr);
                    }
                    if (call.rpcNum == 0x80001363u) // sceDbcGetModVersion
                    {
                        if (call.recvBuf && call.recvSize >= 4)
                        {
                            uint32_t version = 0x0310u; // (0x310 >> 4) == 0x31
                            if (uint8_t *dst = getMemPtr(call.rdram, call.recvBuf))
                            {
                                std::memcpy(dst, &version, 4);
                            }
                        }
                        return 0;
                    }
                    if (call.rpcNum == 0x80001304u) // sceDbcSetWorkAddr
                    {
                        uint32_t workAddr = 0;
                        if (call.sendBuf && call.sendSize >= 8)
                        {
                            if (const uint8_t *src = getConstMemPtr(call.rdram, call.sendBuf))
                            {
                                std::memcpy(&workAddr, src + 4, 4);
                            }
                        }
                        ps2xSafeLog( "[rpc:dbc] sceDbcSetWorkAddr workAddr=0x%08x\n", workAddr);
                        fflush(stderr);

                        if (workAddr != 0) {
                            s_dbcWorkAddr = workAddr;
                        }
                        dbcUpdatePadBuffers(call.rdram, call.runtime);
                        return 0;
                    }
                    if (call.rpcNum == 0x80001301u) // DBC port double-buffer registration
                    {
                        if (call.sendBuf && call.sendSize >= 0x30)
                        {
                            if (const uint8_t *src = getConstMemPtr(call.rdram, call.sendBuf))
                            {
                                uint32_t port = 0;
                                std::memcpy(&port, src + 8, 4);
                                uint32_t bufA = 0, bufB = 0;
                                std::memcpy(&bufA, src + 0x28, 4);
                                std::memcpy(&bufB, src + 0x2C, 4);
                                if (port == 0)
                                {
                                    if (bufA) s_dbcPort0BufA = bufA;
                                    if (bufB) s_dbcPort0BufB = bufB;
                                }
                                else
                                {
                                    if (bufA) s_dbcPort1BufA = bufA;
                                    if (bufB) s_dbcPort1BufB = bufB;
                                }
                                if (call.recvBuf && call.recvSize >= 0x28)
                                {
                                    if (uint8_t *dst = getMemPtr(call.rdram, call.recvBuf))
                                    {
                                        uint32_t one = 1;
                                        std::memcpy(dst, &one, 4);
                                        std::memcpy(dst + 0x24, &port, 4);
                                    }
                                }
                                ps2xSafeLog("[rpc:dbc] Registered port %u buffers: A=0x%08x B=0x%08x\n", port, bufA, bufB);
                                fflush(stderr);
                            }
                        }
                        dbcUpdatePadBuffers(call.rdram, call.runtime);
                        return 0;
                    }
                    if (call.rpcNum == 0x80001303u) // DBC check/poll port connection
                    {
                        if (call.recvBuf && call.recvSize >= 8)
                        {
                            if (uint8_t *dst = getMemPtr(call.rdram, call.recvBuf))
                            {
                                uint32_t status = 1; // 1 = connected
                                std::memcpy(dst + 4, &status, 4);
                            }
                        }
                        return 0;
                    }
                    if (call.rpcNum == 0x8000131au) // DBC get pad mode / capabilities
                    {
                        if (call.recvBuf && call.recvSize >= 0x90)
                        {
                            if (uint8_t *dst = getMemPtr(call.rdram, call.recvBuf))
                            {
                                // FIX-PADSTATE: libpad2's scePad2GetState sends this call when the pad buffer
                                // has no new sequence number. It needs 1 (stable, as dbcWritePacket puts at
                                // dst[0x00]); 7 makes a held button look released, then newly pressed again.
                                // Request is read first: send and receive buffer are the same memory.
                                uint32_t port = 0;
                                uint32_t cmd = 0;
                                if (call.sendBuf && call.sendSize >= 8)
                                {
                                    if (const uint8_t *src = getMemPtr(call.rdram, call.sendBuf))
                                    {
                                        std::memcpy(&port, src, 4);
                                        std::memcpy(&cmd, src + 4, 4);
                                    }
                                }
                                const bool isStateQuery = (cmd == 0x0101800Cu);
                                if (!isStateQuery)
                                {
                                    static int s_logged131a = 0;
                                    if (s_logged131a < 8)
                                    {
                                        ++s_logged131a;
                                        ps2xSafeLog("[dbc] 131a cmd=0x%08x port=%u -> 7\n", cmd, port);
                                        fflush(stderr);
                                    }
                                }
                                uint32_t retLen = 1;
                                uint32_t retCode = 0;
                                std::memcpy(dst + 8, &retLen, 4);
                                dst[0xC] = isStateQuery ? 0x01 : 0x07; // else: DualShock 2 analog controller mode
                                std::memcpy(dst + 0x8C, &retCode, 4);
                            }
                        }
                        return 0;
                    }
                    return 0;
                }
            };

            // 0x8000131Cu: DBC Pad Service
            s_rpcHleServices[0x8000131Cu] = {
                0x8000131Cu,
                "DBC_PAD",
                [](uint32_t sid, uint32_t clientPtr) {
                    if (isVerboseLog()) {
                        ps2xSafeLog( "[rpc:dbc] Bound DBC_PAD (0x%08x) client=0x%08x\n", sid, clientPtr);
                        fflush(stderr);
                    }
                },
                [](const RpcHleCallContext &call) -> int32_t {
                    recordDbcCall(call.sid, call.rpcNum);
                    if (isVerboseLog()) {
                        ps2xSafeLog( "[rpc:dbc] Call DBC_PAD fno=0x%x sendBuf=0x%08x (%u) recvBuf=0x%08x (%u)\n",
                                call.rpcNum, call.sendBuf, call.sendSize, call.recvBuf, call.recvSize);
                        fflush(stderr);
                    }
                    if (call.recvBuf && call.recvSize > 0)
                    {
                        rpcZeroRdram(call.rdram, call.recvBuf, call.recvSize);
                    }
                    return 0;
                }
            };

            // 0x8000131Eu: DBC Port 0
            s_rpcHleServices[0x8000131Eu] = {
                0x8000131Eu,
                "DBC_PORT0",
                [](uint32_t sid, uint32_t clientPtr) {
                    if (isVerboseLog()) {
                        ps2xSafeLog( "[rpc:dbc] Bound DBC_PORT0 (0x%08x) client=0x%08x\n", sid, clientPtr);
                        fflush(stderr);
                    }
                },
                [](const RpcHleCallContext &call) -> int32_t {
                    recordDbcCall(call.sid, call.rpcNum);
                    if (isVerboseLog()) {
                        ps2xSafeLog( "[rpc:dbc] Call DBC_PORT0 fno=0x%x sendBuf=0x%08x (%u) recvBuf=0x%08x (%u)\n",
                                call.rpcNum, call.sendBuf, call.sendSize, call.recvBuf, call.recvSize);
                        fflush(stderr);
                    }
                    if (call.recvBuf && call.recvSize > 0)
                    {
                        rpcZeroRdram(call.rdram, call.recvBuf, call.recvSize);
                    }
                    return 0;
                }
            };

            // 0x8000131Fu: DBC Port 1
            s_rpcHleServices[0x8000131Fu] = {
                0x8000131Fu,
                "DBC_PORT1",
                [](uint32_t sid, uint32_t clientPtr) {
                    if (isVerboseLog()) {
                        ps2xSafeLog( "[rpc:dbc] Bound DBC_PORT1 (0x%08x) client=0x%08x\n", sid, clientPtr);
                        fflush(stderr);
                    }
                },
                [](const RpcHleCallContext &call) -> int32_t {
                    recordDbcCall(call.sid, call.rpcNum);
                    if (isVerboseLog()) {
                        ps2xSafeLog( "[rpc:dbc] Call DBC_PORT1 fno=0x%x sendBuf=0x%08x (%u) recvBuf=0x%08x (%u)\n",
                                call.rpcNum, call.sendBuf, call.sendSize, call.recvBuf, call.recvSize);
                        fflush(stderr);
                    }
                    if (call.recvBuf && call.recvSize > 0)
                    {
                        rpcZeroRdram(call.rdram, call.recvBuf, call.recvSize);
                    }
                    return 0;
                }
            };

            // 0x11223344u: SG2 Audio Server (PERF-AU1: skipped unless PS2X_SG2_LLE=0 so IOP handles it) // FIX-AU10
            if (!isSg2LleEnabled())
            s_rpcHleServices[0x11223344u] = {
                0x11223344u,
                "SG2_AUDIO",
                [](uint32_t sid, uint32_t clientPtr) {
                    if (isVerboseLog()) {
                        ps2xSafeLog( "[rpc:sg2] Bound SG2_AUDIO (0x%08x) client=0x%08x\n", sid, clientPtr);
                        fflush(stderr);
                    }
                },
                [](const RpcHleCallContext &call) -> int32_t {
                    static bool s_firstCallLogged = false;
                    if (isVerboseLog()) {
                        ps2xSafeLog( "[rpc:sg2] Call SG2_AUDIO fno=0x%x sendBuf=0x%08x (%u) recvBuf=0x%08x (%u)\n",
                                call.rpcNum, call.sendBuf, call.sendSize, call.recvBuf, call.recvSize);
                    }
                    if (!s_firstCallLogged && call.sendBuf && call.sendSize >= 16)
                    {
                        s_firstCallLogged = true;
                        const uint8_t *src = getConstMemPtr(call.rdram, call.sendBuf);
                        if (src)
                        {
                            ps2xSafeLog( "[SG2:first_call] buffer (%u bytes):\n", call.sendSize);
                            for (uint32_t i = 0; i < call.sendSize; ++i)
                            {
                                ps2xSafeLog( "%02x%c", src[i], ((i + 1) % 16 == 0 || i + 1 == call.sendSize) ? '\n' : ' ');
                            }
                            uint32_t numPackets = call.sendSize / 16;
                            static const char *const kOpcodeNames[] = {
                                "Ping/No-Op", "Play SFX", "Key On", "Key Off", "Set Voice Param", "Stop Voice/Fade",
                                "Master Volume", "Reverb Mode", "Core Effects", "Voice Status", "Core Volume",
                                "Pause Voices", "Resume Voices", "Stop All Voices", "Group Volume", "Group Pitch",
                                "Group Pan", "Load Sound Bank", "Unload Sound Bank", "BGM Volume", "BGM Start",
                                "BGM Stop", "BGM Tempo", "BGM Mute/Solo", "Transfer Waveform", "Wave DMA Poll",
                                "Voice Pitch Bend", "Voice Modulation", "Voice Envelope", "Reset Audio Driver",
                                "Reverb Workarea", "Digital Output Rate", "Voice Noise Mode", "Flush Audio Buffers",
                                "Voice Panpot/3D", "Driver Heartbeat/Sync"
                            };
                            for (uint32_t p = 0; p < numPackets; ++p)
                            {
                                const uint32_t *pkt = reinterpret_cast<const uint32_t *>(src + p * 16);
                                uint32_t op = pkt[0];
                                const char *opName = (op < sizeof(kOpcodeNames)/sizeof(kOpcodeNames[0])) ? kOpcodeNames[op] : "UNKNOWN";
                                ps2xSafeLog( "  pkt[%02u]: opcode=0x%08x (%s) arg1=0x%08x arg2=0x%08x arg3=0x%08x\n",
                                        p, op, opName, pkt[1], pkt[2], pkt[3]);
                            }
                        }
                    }
                    fflush(stderr);
                    if (call.sendBuf && call.sendSize >= 16)
                    {
                        const uint8_t *sgSrc = getConstMemPtr(call.rdram, call.sendBuf);
                        if (sgSrc)
                        {
                            uint32_t numPackets = call.sendSize / 16;
                            const uint32_t curVtable = ::g_trackedCurVtable.load(std::memory_order_relaxed);
                            bool voiceStatusSeen = false;
                            bool hadKeyOn = false;
                            uint32_t keyOnMask = 0;
                            auto now = std::chrono::steady_clock::now();
                            {
                                std::lock_guard<std::mutex> lock(s_sg2ProfMutex);
                                for (uint32_t p = 0; p < numPackets; ++p)
                                {
                                    const uint32_t *pkt = reinterpret_cast<const uint32_t *>(sgSrc + p * 16);
                                    uint32_t op = pkt[0];
                                    s_sg2OpCounts[op]++;
                                    if (op == 0x1A) {
                                        s_sg2PollsSec.fetch_add(1, std::memory_order_relaxed);
                                    }
                                    {
                                        std::lock_guard<std::mutex> rlock(s_sg2RecentMutex);
                                        s_sg2RecentOps[s_sg2RecentOpsIdx % 8] = {op, pkt[1], pkt[2], pkt[3], 0};
                                        s_sg2RecentOpsIdx++;
                                    }
                                    if (op == 0x09) {
                                        voiceStatusSeen = true;
                                    }
                                    if (op == 0x1C) {
                                        uint32_t mask = pkt[1];
                                        keyOnMask |= mask;
                                        hadKeyOn = true;
                                        s_lastSg2KeyOnMask = mask;
                                        s_lastSg2KeyOnTime = now;
                                        uint64_t curVbl = probe_ae::getCeDeliveredVblanks();
                                        std::lock_guard<std::mutex> vlock(s_sg2VoiceMutex);
                                        for (uint32_t v = 0; v < 24; ++v) {
                                            if (mask & (1u << v)) {
                                                s_sg2Voices[v].active = true;
                                                s_sg2Voices[v].keyOn = now;
                                                s_sg2Voices[v].keyOnDeliveredVblank = curVbl;
                                            }
                                        }
                                    }
                                    if (curVtable == 0x006ae410u && s_sg2DistinctPackets.size() < 60)
                                    {
                                        Sg2PacketKey key{op, pkt[1], pkt[2], pkt[3]};
                                        if (s_sg2DistinctPackets.insert(key).second)
                                        {
                                            ps2xSafeLog("[sg2:pkt] op=0x%02x arg1=0x%08x arg2=0x%08x arg3=0x%08x\n",
                                                        op, pkt[1], pkt[2], pkt[3]);
                                        }
                                    }
                                }
                            }
                            if (hadKeyOn) {
                                ps2xSafeLog("[sg2] keyon mask=0x%x\n", keyOnMask);
                                fflush(stderr);
                            }
                            if (voiceStatusSeen)
                            {
                                uint32_t vStatus = 0;
                                if (call.recvBuf && call.recvSize >= 4) {
                                    if (const uint8_t *r = getConstMemPtr(call.rdram, call.recvBuf)) {
                                        std::memcpy(&vStatus, r, 4);
                                    }
                                }
                                ps2xSafeLog("[sg2:voice_status] ret=0x%08x\n", vStatus);
                            }
                        }
                    }
                    auto sg2Now = std::chrono::steady_clock::now();
                    if (std::chrono::duration_cast<std::chrono::milliseconds>(sg2Now - s_lastSg2SecLog).count() >= 1000)
                    {
                        s_lastSg2SecLog = sg2Now;
                        std::lock_guard<std::mutex> lock(s_sg2ProfMutex);
                        for (const auto &pair : s_sg2OpCounts)
                        {
                            if (pair.second > 0)
                            {
                                ps2xSafeLog("[sg2] op=0x%02x n=%u\n", pair.first, pair.second);
                            }
                        }
                        s_sg2OpCounts.clear();
                    }

                    if (call.recvBuf && call.recvSize > 0)
                    {
                        uint32_t copyBytes = std::min(call.recvSize, 448u);
                        uint8_t statusBuf[448] = {};

                        // u32 at +0x00 and +0x04 = 0x7FFF (as in pcsx2)
                        if (copyBytes >= 8) {
                            *reinterpret_cast<uint32_t *>(statusBuf + 0x00) = 0x7FFFu;
                            *reinterpret_cast<uint32_t *>(statusBuf + 0x04) = 0x7FFFu;
                        }

                        auto now = std::chrono::steady_clock::now();
                        {
                            std::lock_guard<std::mutex> lock(s_sg2VoiceMutex);
                            bool ceVTime = probe_ae::isVTimeEnabled();
                            uint64_t ceCurVbl = ceVTime ? probe_ae::getCeDeliveredVblanks() : 0;
                            for (uint32_t v = 0; v < 24; ++v) {
                                if (s_sg2Voices[v].active) {
                                    uint64_t pos = 0;
uint64_t vblDiff = 0;
                                    if (ceVTime) {
                                        vblDiff = (ceCurVbl >= s_sg2Voices[v].keyOnDeliveredVblank) ?
                                            (ceCurVbl - s_sg2Voices[v].keyOnDeliveredVblank) : 0;
                                        pos = static_cast<uint64_t>(std::floor(static_cast<double>(vblDiff) * 16384.0 / 18.0)) % 0x10000u; // PCSX2: one 16 KB ring chunk per 88.6M EE cycles = 18 vblanks (EE 294.9 MHz, 4.92M cycles/vblank)
                                    } else {
                                        double elapsed = std::chrono::duration<double>(now - s_sg2Voices[v].keyOn).count();
                                        pos = static_cast<uint64_t>(elapsed * 54857.0) % 0x10000u;
                                    }
                                    g_lastSg2Pos.store(static_cast<uint32_t>(pos), std::memory_order_relaxed);
                                    if (v == 0 && probe_ae::isDcProbeEnabled() && call.rdram) {
                                        uint32_t g74 = 0;
                                        std::memcpy(&g74, call.rdram + ((0x772180u + 0x74u) & 0x1FFFFFFFu), 4);
                                        if (g74 >= 195) {
                                            static uint32_t s_dc9LastReply = 0xFFFFFFFFu;
                                            static uint32_t s_dc9CallCount = 0;
                                            static uint32_t s_dc9Sg2qPrinted = 0;
                                            s_dc9CallCount++;
                                            uint32_t wordValTmp = static_cast<uint32_t>((((pos >> 14) + 1) << 14) & 0xFFFFu);
                                            if ((wordValTmp != s_dc9LastReply || (s_dc9CallCount % 60 == 0)) && s_dc9Sg2qPrinted < 700) {
                                                s_dc9LastReply = wordValTmp;
                                                s_dc9Sg2qPrinted++;
                                                uint64_t tick = 0;
                                                std::memcpy(&tick, call.rdram + (0x696FD0u & 0x1FFFFFFFu), 8);
                                                uint64_t keyOnVbl = s_sg2Voices[v].keyOnDeliveredVblank;
                                                std::printf("[probe] dc9 sg2q tick=%llu vblDiff=%llu pos=%llu reply=0x%04X keyOnVbl=%llu curVbl=%llu\n",
                                                            (unsigned long long)tick, (unsigned long long)vblDiff, (unsigned long long)pos, wordValTmp, (unsigned long long)keyOnVbl, (unsigned long long)ceCurVbl);
                                                std::fflush(stdout);
                                            }
                                        }
                                    }
                                    uint32_t wordVal = static_cast<uint32_t>((((pos >> 14) + 1) << 14) & 0xFFFFu);
                                    uint32_t offset = 0xC0u + 4u * v;
                                    if (offset + 4u <= copyBytes) {
                                        *reinterpret_cast<uint32_t *>(statusBuf + offset) = wordVal;
                                    }
                                }
                            }
                        }

                        uint8_t *dst = getMemPtr(call.rdram, call.recvBuf);
                        if (dst)
                        {
                            std::memcpy(dst, statusBuf, copyBytes);
                            ps2TraceGuestRangeWrite(call.rdram, call.recvBuf, copyBytes, "SG2_AUDIO_Status", nullptr);
                        }
                        if (call.recvSize > copyBytes)
                        {
                            rpcZeroRdram(call.rdram, call.recvBuf + copyBytes, call.recvSize - copyBytes);
                        }

                        uint64_t callIdx = ++s_sg2CallCount;
                        if (callIdx % 60 == 0) {
                            uint32_t v0 = (copyBytes >= 0xC4) ? *reinterpret_cast<const uint32_t *>(statusBuf + 0xC0) : 0;
                            uint32_t v1 = (copyBytes >= 0xC8) ? *reinterpret_cast<const uint32_t *>(statusBuf + 0xC4) : 0;
                            ps2xSafeLog("[sg2] status v0=0x%x v1=0x%x\n", v0, v1);
                            fflush(stderr);
                        }
                        if (copyBytes >= 0xC4) {
                            uint32_t v0 = *reinterpret_cast<const uint32_t *>(statusBuf + 0xC0);
                            probe_ae::onCcSg2Call(0x09, 0, v0);
                        }
                    }
                    dbcUpdatePadBuffers(call.rdram, call.runtime);
                    g_diagSg2Fno0Calls.fetch_add(1, std::memory_order_relaxed);
                    return 0;
                }
            };

            std::string initMsg = "[RPC:init] Registered HLE SIDs:";
            char hbuf[64];
            for (const auto &pair : s_rpcHleServices)
            {
                std::snprintf(hbuf, sizeof(hbuf), " 0x%08X (%s)", pair.first, pair.second.name.c_str());
                initMsg += hbuf;
            }
            initMsg += " | 0x80001800 registered: ";
            initMsg += (s_rpcHleServices.find(0x80001800u) != s_rpcHleServices.end()) ? "YES\n" : "NO (myth confirmed)\n";
            ps2xSafeLog("%s", initMsg.c_str());
            std::fflush(stderr);
        }

        void fillRpcDebugPreview(const uint8_t *rdram, uint32_t addr, uint32_t size, uint8_t *preview, uint32_t &previewSize)
        {
            previewSize = 0u;
            if (!rdram || !addr || !preview || size == 0u)
            {
                return;
            }

            const uint32_t count = std::min<uint32_t>(size, static_cast<uint32_t>(kSifRpcDebugPreviewBytes));
            for (uint32_t i = 0; i < count; ++i)
            {
                const uint8_t *ptr = getConstMemPtr(rdram, addr + i);
                if (!ptr)
                {
                    break;
                }
                preview[i] = *ptr;
                ++previewSize;
            }
        }

        std::string formatRpcTraceBytes(const uint8_t *bytes, uint32_t count)
        {
            std::string out;
            if (!bytes || count == 0u)
            {
                return out;
            }

            char item[4] = {};
            for (uint32_t i = 0; i < count; ++i)
            {
                std::snprintf(item, sizeof(item), "%02X", bytes[i]);
                if (!out.empty())
                {
                    out.push_back(' ');
                }
                out += item;
            }
            return out;
        }

#ifndef PS2X_ENABLE_IOP_RPC_TRACE
#define PS2X_ENABLE_IOP_RPC_TRACE 1
#endif

#if PS2X_ENABLE_IOP_RPC_TRACE
        std::string loadedIopModuleTraceSummary()
        {
            std::lock_guard<std::mutex> lock(g_sif_module_mutex);
            std::string out;
            uint32_t count = 0u;
            for (const auto &entry : g_sif_modules_by_id)
            {
                const SifModuleRecord &module = entry.second;
                if (!module.loaded)
                {
                    continue;
                }

                if (!out.empty())
                {
                    out += "; ";
                }
                out += module.pathKey.empty() ? module.path : module.pathKey;
                ++count;
                if (count >= 6u)
                {
                    break;
                }
            }
            return out;
        }

        void logUnhandledRpcTrace(const SifRpcDebugEvent &event)
        {
            static std::unordered_set<uint64_t> loggedSignatures;
            if (std::strcmp(event.op ? event.op : "", "CallRpc") != 0)
            {
                return;
            }

            uint64_t signature = 1469598103934665603ull;
            auto mixSignature = [&](uint32_t value)
            {
                signature ^= static_cast<uint64_t>(value);
                signature *= 1099511628211ull;
            };
            mixSignature(event.sid);
            mixSignature(event.rpcNum);
            mixSignature(event.sendSize);
            mixSignature(event.recvSize);
            if (!loggedSignatures.insert(signature).second || loggedSignatures.size() > 128u)
            {
                return;
            }

            const std::string modules = loadedIopModuleTraceSummary();
            std::cerr << "[IOP/RPC trace:unhandled]"
                      << " sid=0x" << std::hex << event.sid
                      << " rpc=0x" << event.rpcNum
                      << " pc=0x" << event.pc
                      << " ra=0x" << event.ra
                      << " send=0x" << event.sendBuf << "/" << std::dec << event.sendSize
                      << " recv=0x" << std::hex << event.recvBuf << "/" << std::dec << event.recvSize
                      << " sendBytes=[" << formatRpcTraceBytes(event.sendPreview, event.sendPreviewSize) << "]"
                      << " loadedModules=[" << modules << "]"
                      << std::dec << std::endl;
        }
#endif

        bool signalRpcCompletionSema(PS2Runtime *runtime, uint32_t semaId)
        {
            if (!runtime || semaId == 0u || semaId > 0xFFFFu)
            {
                return false;
            }
            return runtime->eeScheduler().signalSemaphore(static_cast<int>(semaId), true) >= 0;
        }

    } // namespace

    void ps2xUpdateDbcPadBuffers(uint8_t *rdram, PS2Runtime *runtime)
    {
        dbcUpdatePadBuffers(rdram, runtime);
    }

    void SifStopModule(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const int32_t moduleId = static_cast<int32_t>(getRegU32(ctx, 4)); // $a0
        const uint32_t resultAddr = getRegU32(ctx, 7);                    // $a3 (int* result, optional)

        int32_t moduleResult = -1;
        const bool stoppedByEmulator = runtime->stopIopModule(moduleId, &moduleResult);
        uint32_t refsLeft = 0;
        const bool knownModule = trackSifModuleStop(moduleId, &refsLeft);
        const int32_t ret = (stoppedByEmulator || knownModule) ? 0 : -1;

        if (resultAddr != 0)
        {
            int32_t *hostResult = reinterpret_cast<int32_t *>(getMemPtr(rdram, resultAddr));
            if (hostResult)
            {
                *hostResult = stoppedByEmulator ? moduleResult : (knownModule ? 0 : -1);
            }
        }

        if (stoppedByEmulator || knownModule)
        {
            std::string modulePath;
            {
                std::lock_guard<std::mutex> lock(g_sif_module_mutex);
                auto it = g_sif_modules_by_id.find(moduleId);
                if (it != g_sif_modules_by_id.end())
                {
                    modulePath = it->second.path;
                }
            }
            logSifModuleAction(stoppedByEmulator ? "stop-emulated" : "stop", moduleId, modulePath, refsLeft);
        }

        setReturnS32(ctx, ret);
    }

    void SifLoadModule(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t pathAddr = getRegU32(ctx, 4);     // $a0
        const uint32_t argumentSize = getRegU32(ctx, 5); // $a1
        const uint32_t argumentAddr = getRegU32(ctx, 6); // $a2
        const std::string modulePath = readGuestCStringBounded(rdram, pathAddr, kMaxSifModulePathBytes);
        if (modulePath.empty())
        {
            setReturnS32(ctx, -1);
            return;
        }

        std::vector<uint8_t> arguments;
        constexpr uint32_t kMaxIopModuleArguments = 64u * 1024u;
        if (!copyGuestBytesBounded(rdram, argumentAddr, argumentSize, kMaxIopModuleArguments, arguments))
        {
            setReturnS32(ctx, -1);
            return;
        }

        if (!runtime)
        {
            setReturnS32(ctx, -1);
            return;
        }

        const auto loaded = runtime->loadIopModule(modulePath, arguments.empty() ? nullptr : arguments.data(), static_cast<uint32_t>(arguments.size()));
        if (!loaded.handled || loaded.moduleId <= 0)
        {
            setReturnS32(ctx, -1);
            return;
        }

        trackSifModuleLoadExternal(modulePath, loaded.moduleId);
        logSifModuleAction("load-emulated", loaded.moduleId, modulePath, 1u);
        setReturnS32(ctx, loaded.moduleId);
    }

    void SifInitRpc(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        std::lock_guard<std::mutex> lock(g_rpc_mutex);
        if (!g_rpc_initialized)
        {
            g_rpc_servers.clear();
            g_rpc_clients.clear();
            g_rpc_next_id = 1;
            g_rpc_packet_index = 0;
            g_rpc_server_index = 0;
            g_rpc_active_queue = 0;
            g_sif_rpc_debug_next_seq = 0;
            for (size_t i = 0; i < kSifRpcDebugHistoryCount; ++i)
            {
                g_sif_rpc_debug_history[i] = SifRpcDebugEvent{};
            }
            g_rpc_initialized = true;
            ps2xSafeLog("[SifInitRpc] Initialized\n");
        }

        SifRpcDebugEvent event = makeRpcDebugEvent("InitRpc", ctx, runtime);
        event.result = 0;
        pushSifRpcDebugEventLocked(event);
        setReturnS32(ctx, 0);
    }

    void SifBindRpc(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        uint32_t clientPtr = getRegU32(ctx, 4);
        uint32_t rpcId = getRegU32(ctx, 5);
        uint32_t mode = getRegU32(ctx, 6);

        t_SifRpcClientData *client = reinterpret_cast<t_SifRpcClientData *>(getMemPtr(rdram, clientPtr));

        if (!client)
        {
            SifRpcDebugEvent event = makeRpcDebugEvent("BindRpc", ctx, runtime);
            event.clientPtr = clientPtr;
            event.sid = rpcId;
            event.mode = mode;
            event.flags = kSifRpcDebugFlagMissingClient;
            event.result = -1;
            pushSifRpcDebugEvent(event);
            setReturnS32(ctx, -1);
            return;
        }

        client->command = 0;
        client->buf = 0;
        client->cbuf = 0;
        client->end_function = 0;
        client->end_param = 0;
        client->server = 0;
        client->hdr.pkt_addr = 0;
        client->hdr.sema_id = -1;
        client->hdr.mode = mode;

        initRpcHleServices();

        // PERF-AU1: Unless PS2X_SG2_LLE=0, ensure sg2iopm1.irx is loaded into the IOP emulator before binding 0x11223344. // FIX-AU10
        if (isSg2LleEnabled() && rpcId == 0x11223344u && runtime)
        {
            static bool s_sg2FallbackAttempted = false;
            if (!PS2IopTransport::canBindRpc(runtime, 0x11223344u) && !s_sg2FallbackAttempted)
            {
                s_sg2FallbackAttempted = true;
                const auto loaded = runtime->loadIopModule("tools/iop/sg2iopm1.irx");
                ::ps2xSafeLog("[sg2lle] loaded tools/iop/sg2iopm1.irx handled=%d id=%d start=%d\n",
                              loaded.handled ? 1 : 0, loaded.moduleId, loaded.startResult);
            }
            flushSg2LleDiagnostics(0u, 0u, false);
        }

        uint32_t serverPtr = 0;
        {
            std::lock_guard<std::mutex> lock(g_rpc_mutex);
            client->hdr.rpc_id = g_rpc_next_id++;
            auto it = g_rpc_servers.find(rpcId);
            if (it != g_rpc_servers.end())
            {
                serverPtr = it->second.sd_ptr;
            }
            g_rpc_clients[clientPtr] = {};
            g_rpc_clients[clientPtr].sid = rpcId;
        }

        auto hleIt = s_rpcHleServices.find(rpcId);
        const bool isHle = (hleIt != s_rpcHleServices.end());

        if (!serverPtr && (isHle || PS2IopTransport::canBindRpc(runtime, rpcId)))
        {
            // EE-side servers and HLE routes need a descriptor in guest RAM.
            // With an emulated IOP, only publish it after the IRX has actually
            // registered the SID; cd->server == nullptr is the SDK's retry
            // signal while the IOP server thread is still starting.
            serverPtr = rpcAllocServerAddr(rdram);
            if (serverPtr)
            {
                t_SifRpcServerData *dummy = reinterpret_cast<t_SifRpcServerData *>(getMemPtr(rdram, serverPtr));
                if (dummy)
                {
                    std::memset(dummy, 0, sizeof(*dummy));
                    dummy->sid = static_cast<int>(rpcId);
                }
                std::lock_guard<std::mutex> lock(g_rpc_mutex);
                g_rpc_servers[rpcId] = {rpcId, serverPtr};
            }
            if (isHle && hleIt->second.onBind)
            {
                hleIt->second.onBind(rpcId, clientPtr);
            }
        }

        if (serverPtr)
        {
            t_SifRpcServerData *sd = reinterpret_cast<t_SifRpcServerData *>(getMemPtr(rdram, serverPtr));
            client->server = serverPtr;
            client->buf = sd ? sd->buf : 0;
            client->cbuf = sd ? sd->cbuf : 0;
            ps2xSafeLog( "[rpc:bind] Bound sid=0x%08x client=0x%08x -> server=0x%08x (%s)\n",
                    rpcId, clientPtr, serverPtr, isHle ? hleIt->second.name.c_str() : "IOP/RPC");
            fflush(stderr);
        }
        else
        {
            client->server = 0;
            client->buf = 0;
            client->cbuf = 0;
            ps2xSafeLog( "[rpc:bind] UNIMPLEMENTED / refused sid=0x%08x client=0x%08x\n",
                    rpcId, clientPtr);
            fflush(stderr);
        }

        SifRpcDebugEvent event = makeRpcDebugEvent("BindRpc", ctx, runtime);
        event.clientPtr = clientPtr;
        event.serverPtr = serverPtr;
        event.sid = rpcId;
        event.mode = mode;
        event.result = 0;
        pushSifRpcDebugEvent(event);
        setReturnS32(ctx, 0);
    }

    void SifCallRpc(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        std::unique_lock<std::recursive_mutex> rpcCallLock(g_sif_call_rpc_mutex); // FIX-T3

        const uint32_t clientPtr = getRegU32(ctx, 4);
        const uint32_t rpcNum = getRegU32(ctx, 5);
        const uint32_t mode = getRegU32(ctx, 6);
        const uint32_t sendBuf = getRegU32(ctx, 7);
        const uint32_t stackPointer = getRegU32(ctx, 29);

        const uint32_t sendSizeRegisters = getRegU32(ctx, 8);
        const uint32_t receiveBufferRegisters = getRegU32(ctx, 9);
        const uint32_t receiveSizeRegisters = getRegU32(ctx, 10);
        const uint32_t endFunctionRegisters = getRegU32(ctx, 11);
        uint32_t endParameterRegisters = 0u;
        (void)readStackU32(rdram, stackPointer, 0x0u, endParameterRegisters);

        uint32_t sendSizeStack = 0u;
        uint32_t receiveBufferStack = 0u;
        uint32_t receiveSizeStack = 0u;
        uint32_t endFunctionStack = 0u;
        uint32_t endParameterStack = 0u;
        (void)readStackU32(rdram, stackPointer, 0x10u, sendSizeStack);
        (void)readStackU32(rdram, stackPointer, 0x14u, receiveBufferStack);
        (void)readStackU32(rdram, stackPointer, 0x18u, receiveSizeStack);
        (void)readStackU32(rdram, stackPointer, 0x1Cu, endFunctionStack);
        (void)readStackU32(rdram, stackPointer, 0x20u, endParameterStack);

        const auto looksLikeGuestPointer = [](uint32_t value)
        {
            if (value == 0u)
            {
                return true;
            }
            const uint32_t normalized = value & 0x1FFFFFFFu;
            return normalized >= 0x10000u && normalized < PS2_RAM_SIZE;
        };
        const auto looksLikeSize = [](uint32_t value)
        {
            return value <= 0x02000000u;
        };
        const auto plausiblePack = [&](uint32_t sendSize,
                                       uint32_t receiveBuffer,
                                       uint32_t receiveSize,
                                       uint32_t endFunction)
        {
            return looksLikeSize(sendSize) &&
                   looksLikeGuestPointer(receiveBuffer) &&
                   looksLikeSize(receiveSize) &&
                   (endFunction == 0u || looksLikeGuestPointer(endFunction));
        };

        const bool registerPackPlausible =
            plausiblePack(sendSizeRegisters,
                          receiveBufferRegisters,
                          receiveSizeRegisters,
                          endFunctionRegisters);
        const bool stackPackPlausible =
            plausiblePack(sendSizeStack,
                          receiveBufferStack,
                          receiveSizeStack,
                          endFunctionStack);

        uint32_t sidHint = 0u;
        {
            std::lock_guard<std::mutex> lock(g_rpc_mutex);
            const auto clientIt = g_rpc_clients.find(clientPtr);
            if (clientIt != g_rpc_clients.end())
            {
                sidHint = clientIt->second.sid;
            }
        }

        ps2x::iop::RpcAbi selectedAbi = ps2x::iop::RpcAbi::RuntimeDefault;
        {
            ps2x::iop::RpcAbiRequest request{};
            request.boundSid = sidHint;
            request.function = rpcNum;
            request.registers = {
                sendSizeRegisters,
                receiveBufferRegisters,
                receiveSizeRegisters,
                endFunctionRegisters,
                endParameterRegisters,
                registerPackPlausible,
            };
            request.stack = {
                sendSizeStack,
                receiveBufferStack,
                receiveSizeStack,
                endFunctionStack,
                endParameterStack,
                stackPackPlausible,
            };
            selectedAbi = PS2IopTransport::selectRpcAbi(runtime, request);
        }

        bool useRegisterConvention = selectedAbi != ps2x::iop::RpcAbi::Stack;
        if (selectedAbi == ps2x::iop::RpcAbi::RuntimeDefault && !registerPackPlausible && stackPackPlausible)
        {
            const bool registersHaveCallback = endFunctionRegisters != 0u && looksLikeGuestPointer(endFunctionRegisters);
            const bool stackHasCallback = endFunctionStack != 0u && looksLikeGuestPointer(endFunctionStack);
            if (!(registersHaveCallback && !stackHasCallback))
            {
                useRegisterConvention = false;
            }
        }
        else if (selectedAbi == ps2x::iop::RpcAbi::Registers)
        {
            useRegisterConvention = true;
        }

        const uint32_t sendSize = useRegisterConvention ? sendSizeRegisters : sendSizeStack;
        const uint32_t receiveBuffer = useRegisterConvention ? receiveBufferRegisters : receiveBufferStack;
        const uint32_t receiveSize = useRegisterConvention ? receiveSizeRegisters : receiveSizeStack;
        const uint32_t endFunction = useRegisterConvention ? endFunctionRegisters : endFunctionStack;
        const uint32_t endParameter = useRegisterConvention ? endParameterRegisters : endParameterStack;

        auto *client = reinterpret_cast<t_SifRpcClientData *>(getMemPtr(rdram, clientPtr));
        if (!client)
        {
            SifRpcDebugEvent event = makeRpcDebugEvent("CallRpc", ctx, runtime);
            event.clientPtr = clientPtr;
            event.sid = sidHint;
            event.rpcNum = rpcNum;
            event.mode = mode;
            event.sendBuf = sendBuf;
            event.sendSize = sendSize;
            event.recvBuf = receiveBuffer;
            event.recvSize = receiveSize;
            event.endFunc = endFunction;
            event.endParam = endParameter;
            event.flags = kSifRpcDebugFlagMissingClient | ((mode & kSifRpcModeNowait) ? kSifRpcDebugFlagNowait : 0u);
            event.result = -1;
            pushSifRpcDebugEvent(event);
            setReturnS32(ctx, -1);
            return;
        }

        client->command = rpcNum;
        client->end_function = endFunction;
        client->end_param = endParameter;
        client->hdr.mode = mode;

        uint32_t sid = 0u;
        {
            std::lock_guard<std::mutex> lock(g_rpc_mutex);
            auto &state = g_rpc_clients[clientPtr];
            state.busy = true;
            state.last_rpc = rpcNum;
            sid = state.sid;
            if (sid != 0u)
            {
                const auto serverIt = g_rpc_servers.find(sid);
                if (serverIt != g_rpc_servers.end() &&
                    serverIt->second.sd_ptr != 0u)
                {
                    client->server = serverIt->second.sd_ptr;
                }
            }
        }

        const uint32_t serverPtr = client->server;
        static int s_traceRpc = -1;
        if (s_traceRpc == -1) {
            const char *env = std::getenv("PS2X_TRACE_RPC");
            s_traceRpc = (env && (env[0] == '1' || env[0] == 't')) ? 1 : 0;
        }
        if (s_traceRpc)
        {
            char rpcLine[512];
            std::snprintf(rpcLine, sizeof(rpcLine),
                          "[rpc:call] sid=0x%08x fno=0x%x mode=0x%x sendBuf=0x%08x (%u bytes) recvBuf=0x%08x (%u bytes) endFunc=0x%08x endParam=0x%08x\n",
                          sid, rpcNum, mode, sendBuf, sendSize, receiveBuffer, receiveSize, endFunction, endParameter);
            if (sendBuf != 0u && sendSize > 0u)
            {
                const uint32_t dumpLen = std::min<uint32_t>(sendSize, 64u);
                if (const uint8_t *sptr = getConstMemPtr(rdram, sendBuf))
                {
                    std::string hexDump = "  send hex[" + std::to_string(dumpLen) + "]:";
                    char hexByte[8];
                    for (uint32_t i = 0; i < dumpLen; ++i)
                    {
                        std::snprintf(hexByte, sizeof(hexByte), " %02x", sptr[i]);
                        hexDump += hexByte;
                    }
                    hexDump += "\n";
                    ps2xSafeLog("%s%s", rpcLine, hexDump.c_str());
                }
                else
                {
                    ps2xSafeLog("%s", rpcLine);
                }
            }
            else
            {
                ps2xSafeLog("%s", rpcLine);
            }
        }

        auto *server = serverPtr
                           ? reinterpret_cast<t_SifRpcServerData *>(getMemPtr(rdram, serverPtr))
                           : nullptr;
        if (server)
        {
            server->client = clientPtr;
            server->pkt_addr = client->hdr.pkt_addr;
            server->rpc_number = rpcNum;
            server->size = static_cast<int>(sendSize);
            server->recvbuf = receiveBuffer;
            server->rsize = static_cast<int>(receiveSize);
            server->rmode = ((mode & kSifRpcModeNowait) && endFunction == 0u) ? 0 : 1;
            server->rid = 0;

            if (server->buf != 0u && sendBuf != 0u && sendSize != 0u)
            {
                rpcCopyToRdram(rdram, server->buf, sendBuf, sendSize);
            }
        }

        ps2x::iop::RpcResult iopResult{};
        uint32_t completionSemaphore = static_cast<uint32_t>(client->hdr.sema_id);
        if (completionSemaphore == 0xFFFFFFFFu || completionSemaphore == 0u)
        {
            completionSemaphore = endParameter;
        }

        {
            ps2x::iop::RpcRequest request{};
            request.clientAddress = clientPtr;
            request.serverAddress = serverPtr;
            request.serverFunction = server ? server->func : 0u;
            request.serverBuffer = server ? server->buf : 0u;
            request.sid = sid;
            request.function = rpcNum;
            request.mode = mode;
            request.send = {sendBuf, sendSize};
            request.receive = {receiveBuffer, receiveSize};
            request.endFunction = endFunction;
            request.endParameter = endParameter;

            // PERF-IOP1: Part B - async NOWAIT sound RPC (sid 0x11223344)
            static const bool s_iopThreadOn = []() -> bool { // PERF-IOP1
                const char *env = std::getenv("PS2X_IOP_THREAD"); // PERF-IOP1
                return !env || env[0] == '\0' || std::strcmp(env, "0") != 0; // PERF-IOP1
            }(); // PERF-IOP1
            static const bool s_iopAsyncRpcOn = []() -> bool { // PERF-IOP1
                const char *env = std::getenv("PS2X_IOP_ASYNC_RPC"); // PERF-IOP1
                return !env || env[0] == '\0' || std::strcmp(env, "0") != 0; // PERF-IOP1
            }(); // PERF-IOP1
            static std::atomic<uint64_t> s_sg2RpcNowaitCount{0}; // PERF-IOP1
            static std::atomic<uint64_t> s_sg2RpcWaitCount{0}; // PERF-IOP1
            static std::atomic<uint64_t> s_sg2RpcAsyncCount{0}; // PERF-IOP1
            static std::mutex s_sg2RpcStatMutex; // PERF-IOP1
            static auto s_sg2RpcLastLog = std::chrono::steady_clock::now(); // PERF-IOP1

            struct AsyncSoundRpcItem // PERF-IOP1
            { // PERF-IOP1
                PS2Runtime *runtime = nullptr; // PERF-IOP1
                uint8_t *rdram = nullptr; // PERF-IOP1
                ps2x::iop::RpcRequest request{}; // PERF-IOP1
                uint32_t clientPtr = 0; // PERF-IOP1
                uint32_t completionSemaphore = 0; // PERF-IOP1
            }; // PERF-IOP1
            struct AsyncSoundRpcWorker // PERF-IOP1
            { // PERF-IOP1
                std::mutex mtx; // PERF-IOP1
                std::condition_variable cv; // PERF-IOP1
                std::deque<AsyncSoundRpcItem> queue; // PERF-IOP1
                std::thread th; // PERF-IOP1
                bool started = false; // PERF-IOP1
                bool stop = false; // PERF-IOP1
                ~AsyncSoundRpcWorker() // PERF-IOP1
                { // PERF-IOP1
                    { // PERF-IOP1
                        std::lock_guard<std::mutex> lk(mtx); // PERF-IOP1
                        stop = true; // PERF-IOP1
                    } // PERF-IOP1
                    cv.notify_all(); // PERF-IOP1
                    if (th.joinable()) // PERF-IOP1
                    { // PERF-IOP1
                        th.join(); // PERF-IOP1
                    } // PERF-IOP1
                } // PERF-IOP1
                void enqueue(AsyncSoundRpcItem item) // PERF-IOP1
                { // PERF-IOP1
                    std::lock_guard<std::mutex> lk(mtx); // PERF-IOP1
                    if (!started) // PERF-IOP1
                    { // PERF-IOP1
                        started = true; // PERF-IOP1
                        stop = false; // PERF-IOP1
                        th = std::thread([this]() { run(); }); // PERF-IOP1
                    } // PERF-IOP1
                    queue.push_back(std::move(item)); // PERF-IOP1
                    cv.notify_one(); // PERF-IOP1
                } // PERF-IOP1
                void run() // PERF-IOP1
                { // PERF-IOP1
                    for (;;) // PERF-IOP1
                    { // PERF-IOP1
                        AsyncSoundRpcItem item{}; // PERF-IOP1
                        { // PERF-IOP1
                            std::unique_lock<std::mutex> lk(mtx); // PERF-IOP1
                            cv.wait(lk, [this]() { return stop || !queue.empty(); }); // PERF-IOP1
                            if (stop && queue.empty()) // PERF-IOP1
                                return; // PERF-IOP1
                            item = std::move(queue.front()); // PERF-IOP1
                            queue.pop_front(); // PERF-IOP1
                        } // PERF-IOP1
                        if (!item.runtime || item.runtime->isStopRequested()) // PERF-IOP1
                        { // PERF-IOP1
                            std::lock_guard<std::mutex> lk(g_rpc_mutex); // PERF-IOP1
                            g_rpc_clients[item.clientPtr].busy = false; // PERF-IOP1
                            continue; // PERF-IOP1
                        } // PERF-IOP1
                        const ps2x::iop::RpcResult res = PS2IopTransport::handleRpc(item.runtime, item.rdram, nullptr, item.request); // PERF-IOP1
                        if (res.handled && res.resultAddress != 0u && res.resultAddress != item.request.receive.address && // PERF-IOP1
                            item.request.receive.address != 0u && item.request.receive.size != 0u) // PERF-IOP1
                        { // PERF-IOP1
                            rpcCopyToRdram(item.rdram, item.request.receive.address, res.resultAddress, item.request.receive.size); // PERF-IOP1
                        } // PERF-IOP1
                        { // PERF-IOP1
                            std::lock_guard<std::mutex> lk(g_rpc_mutex); // PERF-IOP1
                            g_rpc_clients[item.clientPtr].busy = false; // PERF-IOP1
                        } // PERF-IOP1
                        if (((res.signalNowaitCompletion && (item.request.mode & kSifRpcModeNowait) != 0u) || res.signalCompletion) && // PERF-IOP1
                            item.completionSemaphore != 0u && item.completionSemaphore != 0xFFFFFFFFu) // PERF-IOP1
                        { // PERF-IOP1
                            std::lock_guard<std::mutex> lk(s_cid1LatMutex); // PERF-IOP1
                            PendingCid1Reply reply{}; // PERF-IOP1
                            reply.dueVbl = s_cid1VblankCounter; // PERF-IOP1
                            reply.runtime = item.runtime; // PERF-IOP1
                            reply.completionSema = item.completionSemaphore; // PERF-IOP1
                            s_cid1PendingReplies.push_back(std::move(reply)); // PERF-IOP1
                        } // PERF-IOP1
                    } // PERF-IOP1
                } // PERF-IOP1
            }; // PERF-IOP1
            static AsyncSoundRpcWorker s_asyncSoundRpcWorker; // PERF-IOP1

            if (sid == 0x11223344u) // PERF-IOP1
            { // PERF-IOP1
                if ((mode & kSifRpcModeNowait) != 0u) // PERF-IOP1
                    s_sg2RpcNowaitCount.fetch_add(1, std::memory_order_relaxed); // PERF-IOP1
                else // PERF-IOP1
                    s_sg2RpcWaitCount.fetch_add(1, std::memory_order_relaxed); // PERF-IOP1

                const bool allowAsync = // PERF-IOP1
                    s_iopThreadOn && // PERF-IOP1
                    s_iopAsyncRpcOn && // PERF-IOP1
                    runtime != nullptr && // PERF-IOP1
                    (mode & kSifRpcModeNowait) != 0u && // PERF-IOP1
                    endFunction == 0u && // PERF-IOP1
                    (!server || server->func == 0u) && // PERF-IOP1
                    (s_rpcHleServices.find(sid) == s_rpcHleServices.end()); // PERF-IOP1

                if (allowAsync) // PERF-IOP1
                { // PERF-IOP1
                    s_sg2RpcAsyncCount.fetch_add(1, std::memory_order_relaxed); // PERF-IOP1
                    s_asyncSoundRpcWorker.enqueue(AsyncSoundRpcItem{runtime, rdram, request, clientPtr, completionSemaphore}); // PERF-IOP1
                } // PERF-IOP1

                { // PERF-IOP1
                    const auto now = std::chrono::steady_clock::now(); // PERF-IOP1
                    std::lock_guard<std::mutex> lk(s_sg2RpcStatMutex); // PERF-IOP1
                    if (std::chrono::duration_cast<std::chrono::seconds>(now - s_sg2RpcLastLog).count() >= 10) // PERF-IOP1
                    { // PERF-IOP1
                        s_sg2RpcLastLog = now; // PERF-IOP1
                        ps2xSafeLog("[iop1] sg2 rpc nowait=%llu wait=%llu async=%llu\n", // PERF-IOP1
                                    static_cast<unsigned long long>(s_sg2RpcNowaitCount.load(std::memory_order_relaxed)), // PERF-IOP1
                                    static_cast<unsigned long long>(s_sg2RpcWaitCount.load(std::memory_order_relaxed)), // PERF-IOP1
                                    static_cast<unsigned long long>(s_sg2RpcAsyncCount.load(std::memory_order_relaxed))); // PERF-IOP1
                    } // PERF-IOP1
                } // PERF-IOP1

                if (allowAsync) // PERF-IOP1
                { // PERF-IOP1
                    setReturnS32(ctx, 0); // PERF-IOP1
                    return; // PERF-IOP1
                } // PERF-IOP1
            } // PERF-IOP1

            iopResult = PS2IopTransport::handleRpc(runtime, rdram, ctx, request);

            // PERF-AU1 / PERF-AU3: Diagnostics for LLE sg2iopm1.irx RPC calls.
            if (isSg2LleEnabled() && sid == 0x11223344u)
            {
                if (sendBuf != 0u && sendSize != 0u)
                {
                    recordSg2LlePackets(getConstMemPtr(rdram, sendBuf), sendSize);
                }
                uint32_t nonZero = 0u;
                if (receiveBuffer != 0u && receiveSize != 0u)
                {
                    if (const uint8_t *recvPtr = getConstMemPtr(rdram, receiveBuffer))
                    {
                        for (uint32_t i = 0u; i < receiveSize; ++i)
                        {
                            if (recvPtr[i] != 0u)
                                ++nonZero;
                        }
                    }
                }
                { // PROBE-AU3H
                    static uint64_t s_sg2StRpc = 0u; // PROBE-AU3H
                    static uint32_t s_sg2StPrev[4] = {0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu}; // PROBE-AU3H
                    static uint32_t s_sg2StLogCount = 0u; // PROBE-AU3H
                    ++s_sg2StRpc; // PROBE-AU3H
                    if (receiveBuffer != 0u && receiveSize >= 0xC8u) // PROBE-AU3H
                    { // PROBE-AU3H
                        if (const uint8_t *stPtr = getConstMemPtr(rdram, receiveBuffer)) // PROBE-AU3H
                        { // PROBE-AU3H
                            uint32_t cur[4]{}; // PROBE-AU3H
                            std::memcpy(&cur[0], stPtr + 0x00, 4u); // PROBE-AU3H
                            std::memcpy(&cur[1], stPtr + 0x04, 4u); // PROBE-AU3H
                            std::memcpy(&cur[2], stPtr + 0xC0, 4u); // PROBE-AU3H
                            std::memcpy(&cur[3], stPtr + 0xC4, 4u); // PROBE-AU3H
                            if (s_sg2StLogCount < 3000u && std::memcmp(cur, s_sg2StPrev, sizeof(cur)) != 0) // PROBE-AU3H
                            { // PROBE-AU3H
                                ++s_sg2StLogCount; // PROBE-AU3H
                                std::memcpy(s_sg2StPrev, cur, sizeof(cur)); // PROBE-AU3H
                                ::ps2xSafeLog("[sg2st] rpc=%llu envx0=%04x envx1=%04x pos0=%06x pos1=%06x\n", // PROBE-AU3H
                                              (unsigned long long)s_sg2StRpc, cur[0] & 0xFFFFu, cur[1] & 0xFFFFu, cur[2] & 0xFFFFFFu, cur[3] & 0xFFFFFFu); // PROBE-AU3H
                            } // PROBE-AU3H
                        } // PROBE-AU3H
                    } // PROBE-AU3H
                } // PROBE-AU3H
                flushSg2LleDiagnostics(sendSize / 16u, nonZero, true);
            }

            if (iopResult.signalNowaitCompletion &&
                (mode & kSifRpcModeNowait) != 0u)
            {
                (void)signalRpcCompletionSema(runtime, completionSemaphore);
            }
            if (iopResult.signalCompletion)
            {
                (void)signalRpcCompletionSema(runtime, completionSemaphore);
            }
        }

        uint32_t guestFunction = iopResult.guestFunction;
        uint32_t guestA0 = iopResult.guestArguments[0];
        uint32_t guestA1 = iopResult.guestArguments[1];
        uint32_t guestA2 = iopResult.guestArguments[2];
        uint32_t guestA3 = iopResult.guestArguments[3];
        uint32_t guestDefaultResult = iopResult.guestDefaultResultAddress;
        if (guestFunction == 0u && server && server->func != 0u &&
            iopResult.serverDispatchPolicy != ps2x::iop::ServerDispatchPolicy::Suppress)
        {
            guestFunction = server->func;
            guestA0 = rpcNum;
            guestA1 = server->buf;
            guestA2 = sendSize;
            guestDefaultResult = server->buf != 0u ? server->buf : receiveBuffer;
        }
        const bool serverDispatched = guestFunction != 0u && runtime->hasFunction(guestFunction);

        auto hleCallIt = s_rpcHleServices.find(sid);
        if (hleCallIt != s_rpcHleServices.end() && hleCallIt->second.onCall)
        {
            RpcHleCallContext hleCall{};
            hleCall.rdram = rdram;
            hleCall.ctx = ctx;
            hleCall.runtime = runtime;
            hleCall.clientPtr = clientPtr;
            hleCall.sid = sid;
            hleCall.rpcNum = rpcNum;
            hleCall.mode = mode;
            hleCall.sendBuf = sendBuf;
            hleCall.sendSize = sendSize;
            hleCall.recvBuf = receiveBuffer;
            hleCall.recvSize = receiveSize;
            hleCall.endFunc = endFunction;
            hleCall.endParam = endParameter;

            hleCallIt->second.onCall(hleCall);

            iopResult.handled = true;
            iopResult.resultAddress = receiveBuffer;
            if (completionSemaphore != 0u && completionSemaphore != 0xFFFFFFFFu)
            {
                (void)signalRpcCompletionSema(runtime, completionSemaphore);
            }
        }

        auto finishCall = [=](const R5900Context *guestResult, R5900Context &parent)
        {
            bool handled = iopResult.handled;
            uint32_t resultPointer = iopResult.resultAddress;
            bool copiedFallback = false;
            bool zeroedFallback = false;
            if (guestResult)
            {
                handled = true;
                resultPointer = getRegU32(guestResult, 2);
                if (resultPointer == 0u)
                {
                    resultPointer = guestDefaultResult;
                }
            }

            if (receiveBuffer != 0u && receiveSize != 0u)
            {
                if (handled && resultPointer != 0u && resultPointer != receiveBuffer)
                {
                    rpcCopyToRdram(rdram, receiveBuffer, resultPointer, receiveSize);
                }
                else if (!handled && sendBuf != 0u && sendSize != 0u && sendBuf != receiveBuffer)
                {
                    rpcCopyToRdram(rdram, receiveBuffer, sendBuf, std::min(sendSize, receiveSize));
                    copiedFallback = true;
                }
                else if (!handled)
                {
                    rpcZeroRdram(rdram, receiveBuffer, receiveSize);
                    zeroedFallback = true;
                }
            }

            auto completeClient = [=](R5900Context &base, bool callbackCompleted)
            {
                {
                    std::lock_guard<std::mutex> lock(g_rpc_mutex);
                    g_rpc_clients[clientPtr].busy = false;
                }
                SifRpcDebugEvent event = makeRpcDebugEvent("CallRpc", &base, runtime);
                event.clientPtr = clientPtr;
                event.serverPtr = serverPtr;
                event.sid = sid;
                event.rpcNum = rpcNum;
                event.mode = mode;
                event.sendBuf = sendBuf;
                event.sendSize = sendSize;
                event.recvBuf = receiveBuffer;
                event.recvSize = receiveSize;
                event.resultPtr = resultPointer;
                event.endFunc = endFunction;
                event.endParam = endParameter;
                event.semaId = completionSemaphore;
                event.flags =
                    ((mode & kSifRpcModeNowait) ? kSifRpcDebugFlagNowait : 0u) |
                    (iopResult.handled ? kSifRpcDebugFlagHandledByHle : 0u) |
                    (callbackCompleted ? kSifRpcDebugFlagCallback : 0u) |
                    (serverDispatched ? kSifRpcDebugFlagServerDispatch : 0u) |
                    (!handled ? kSifRpcDebugFlagUnhandled : 0u) |
                    (copiedFallback ? kSifRpcDebugFlagFallbackCopy : 0u) |
                    (zeroedFallback ? kSifRpcDebugFlagFallbackZero : 0u);
                fillRpcDebugPreview(rdram, sendBuf, sendSize, event.sendPreview, event.sendPreviewSize);
                fillRpcDebugPreview(rdram, receiveBuffer, receiveSize, event.recvPreview, event.recvPreviewSize);
                event.result = 0;
#if PS2X_ENABLE_IOP_RPC_TRACE
                if ((event.flags & kSifRpcDebugFlagUnhandled) != 0u)
                {
                    logUnhandledRpcTrace(event);
                }
#endif
                pushSifRpcDebugEvent(event);
            };

            setReturnS32(&parent, 0);
            if (endFunction == 0u || iopResult.callbackPolicy == ps2x::iop::CallbackPolicy::Suppress)
            {
                completeClient(parent, endFunction != 0u);
                return;
            }

            uint32_t callbackFunction = endFunction;
            if (!runtime->hasFunction(callbackFunction) && callbackFunction >= 0x10000u &&
                runtime->hasFunction(callbackFunction - 0x10000u))
            {
                callbackFunction -= 0x10000u;
            }
            if (!runtime->hasFunction(callbackFunction))
            {
                (void)signalRpcCompletionSema(runtime, completionSemaphore);
                completeClient(parent, false);
                return;
            }

            GuestInvocation callback{};
            callback.kind = GuestInvocationKind::RpcCallback;
            callback.context = parent;
            callback.context.pc = callbackFunction;
            SET_GPR_U32(&callback.context, 4, endParameter);
            SET_GPR_U32(&callback.context, 29, runtime->eeScheduler().invocationStackTop());
            SET_GPR_U32(&callback.context, 31, 0u);
            callback.onComplete = [completeClient](const R5900Context &, R5900Context &base)
            {
                completeClient(base, true);
            };
            runtime->eeScheduler().invokeCurrent(std::move(callback));
        };

        if (hleCallIt != s_rpcHleServices.end() && hleCallIt->second.onCall)
        {
            finishCall(nullptr, *ctx);
            return;
        }

        if (serverDispatched)
        {
            GuestInvocation invocation{};
            invocation.kind = GuestInvocationKind::RpcCallback;
            invocation.context = *ctx;
            invocation.context.pc = guestFunction;
            SET_GPR_U32(&invocation.context, 4, guestA0);
            SET_GPR_U32(&invocation.context, 5, guestA1);
            SET_GPR_U32(&invocation.context, 6, guestA2);
            SET_GPR_U32(&invocation.context, 7, guestA3);
            SET_GPR_U32(&invocation.context, 29, runtime->eeScheduler().invocationStackTop());
            SET_GPR_U32(&invocation.context, 31, 0u);
            invocation.onComplete = [finishCall](const R5900Context &completed, R5900Context &parent)
            {
                finishCall(&completed, parent);
            };
            runtime->eeScheduler().invokeCurrent(std::move(invocation));
        }
        if (isRpcBlockEnabled() && // FIX-T3
            (mode & kSifRpcModeNowait) == 0u && // FIX-T3
            runtime != nullptr) // FIX-T3
        { // FIX-T3
            EeScheduler &sched = runtime->eeScheduler(); // FIX-T3
            if (sched.isExecutingGuest()) // FIX-T3
            { // FIX-T3
                if (GuestThread *self = sched.currentThread()) // FIX-T3
                { // FIX-T3
                    uint64_t curVbl = 0; // FIX-T3
                    uint64_t dueVbl = 0; // FIX-T3
                    { // FIX-T3
                        std::lock_guard<std::mutex> lock(s_cid1LatMutex); // FIX-T3
                        curVbl = s_cid1VblankCounter; // FIX-T3
                        for (const auto &item : s_cid1PendingReplies) // FIX-T3
                        { // FIX-T3
                            if (item.dueVbl > dueVbl) // FIX-T3
                                dueVbl = item.dueVbl; // FIX-T3
                        } // FIX-T3
                    } // FIX-T3
                    { // FIX-T3
                        std::lock_guard<std::mutex> lock(s_cid1DriveModel.mtx); // FIX-T3
                        const uint64_t modelDue = static_cast<uint64_t>(std::ceil(s_cid1DriveModel.busyUntilVbl)); // FIX-T3
                        if (modelDue > dueVbl) // FIX-T3
                            dueVbl = modelDue; // FIX-T3
                    } // FIX-T3
                    if (dueVbl > curVbl) // FIX-T3
                    { // FIX-T3
                        const int tid = self->id; // FIX-T3
                        const int dueDeltaVbl = static_cast<int>(dueVbl - curVbl); // FIX-T3
                        const auto startHost = std::chrono::steady_clock::now(); // FIX-T3
                        const uint64_t token = s_nextRpcBlockToken.fetch_add(1, std::memory_order_relaxed); // FIX-T3
                        { // FIX-T3
                            std::lock_guard<std::mutex> lock(s_rpcBlockMutex); // FIX-T3
                            s_pendingRpcBlocks.push_back(PendingRpcBlock{token, &sched, dueVbl, 0u, tid, sid, rpcNum}); // FIX-T3
                            s_hasPendingRpcBlocks.store(true, std::memory_order_release); // FIX-T3
                        } // FIX-T3
                        rpcCallLock.unlock(); // FIX-T3
                        sched.waitExternal( // FIX-T3
                            EeWaitReason::External, // FIX-T3
                            kRpcBlockExternalType, // FIX-T3
                            token, // FIX-T3
                            [finishCall, tid, sid, rpcNum, mode, dueDeltaVbl, startHost](R5900Context &parentCtx) mutable // FIX-T3
                            { // FIX-T3
                                finishCall(nullptr, parentCtx); // FIX-T3
                                const double blockedMs = std::chrono::duration<double, std::milli>( // FIX-T3
                                    std::chrono::steady_clock::now() - startHost).count(); // FIX-T3
                                ps2xSafeLog("[rpcblock] tid=%d sid=0x%08x fno=0x%x mode=0x%x dueVbl=+%d blockedMs=%.1f\n", // FIX-T3
                                            tid, sid, rpcNum, mode, dueDeltaVbl, blockedMs); // FIX-T3
                            }); // FIX-T3
                    } // FIX-T3
                } // FIX-T3
            } // FIX-T3
        } // FIX-T3
        finishCall(nullptr, *ctx);
    }

    void SifRegisterRpc(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        uint32_t sdPtr = getRegU32(ctx, 4);
        uint32_t sid = getRegU32(ctx, 5);
        uint32_t func = getRegU32(ctx, 6);
        uint32_t buf = getRegU32(ctx, 7);
        // stack args: cfunc, cbuf, qd...
        uint32_t sp = getRegU32(ctx, 29);
        uint32_t cfunc = 0;
        uint32_t cbuf = 0;
        uint32_t qd = 0;
        readStackU32(rdram, sp, 0x10, cfunc);
        readStackU32(rdram, sp, 0x14, cbuf);
        readStackU32(rdram, sp, 0x18, qd);

        t_SifRpcServerData *sd = reinterpret_cast<t_SifRpcServerData *>(getMemPtr(rdram, sdPtr));
        if (!sd)
        {
            SifRpcDebugEvent event = makeRpcDebugEvent("RegisterRpc", ctx, runtime);
            event.serverPtr = sdPtr;
            event.sid = sid;
            event.sendBuf = buf;
            event.recvBuf = cbuf;
            event.resultPtr = qd;
            event.endFunc = cfunc;
            event.flags = kSifRpcDebugFlagMissingClient;
            event.result = -1;
            pushSifRpcDebugEvent(event);
            setReturnS32(ctx, -1);
            return;
        }

        sd->sid = static_cast<int>(sid);
        sd->func = func;
        sd->buf = buf;
        sd->size = 0;
        sd->cfunc = cfunc;
        sd->cbuf = cbuf;
        sd->size2 = 0;
        sd->client = 0;
        sd->pkt_addr = 0;
        sd->rpc_number = 0;
        sd->recvbuf = 0;
        sd->rsize = 0;
        sd->rmode = 0;
        sd->rid = 0;
        sd->base = qd;
        sd->link = 0;
        sd->next = 0;

        {
            std::lock_guard<std::mutex> lock(g_rpc_mutex);

            if (qd)
            {
                t_SifRpcDataQueue *queue = reinterpret_cast<t_SifRpcDataQueue *>(getMemPtr(rdram, qd));
                if (queue)
                {
                    if (!queue->link)
                    {
                        queue->link = sdPtr;
                    }
                    else
                    {
                        uint32_t curPtr = queue->link;
                        for (int guard = 0; guard < 1024 && curPtr; ++guard)
                        {
                            t_SifRpcServerData *cur = reinterpret_cast<t_SifRpcServerData *>(getMemPtr(rdram, curPtr));
                            if (!cur)
                                break;
                            if (!cur->link)
                            {
                                cur->link = sdPtr;
                                break;
                            }
                            if (cur->link == sdPtr)
                                break;
                            curPtr = cur->link;
                        }
                    }
                }
            }

            g_rpc_servers[sid] = {sid, sdPtr};
            for (auto &entry : g_rpc_clients)
            {
                if (entry.second.sid == sid)
                {
                    t_SifRpcClientData *cd = reinterpret_cast<t_SifRpcClientData *>(getMemPtr(rdram, entry.first));
                    if (cd)
                    {
                        cd->server = sdPtr;
                        cd->buf = sd->buf;
                        cd->cbuf = sd->cbuf;
                    }
                }
            }
        }

        RUNTIME_LOG("[SifRegisterRpc] sid=0x" << std::hex << sid << " sd=0x" << sdPtr << std::dec);
        SifRpcDebugEvent event = makeRpcDebugEvent("RegisterRpc", ctx, runtime);
        event.serverPtr = sdPtr;
        event.sid = sid;
        event.sendBuf = buf;
        event.recvBuf = cbuf;
        event.resultPtr = qd;
        event.endFunc = cfunc;
        event.result = 0;
        pushSifRpcDebugEvent(event);
        setReturnS32(ctx, 0);
    }

    void SifCheckStatRpc(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        uint32_t clientPtr = getRegU32(ctx, 4);
        std::lock_guard<std::mutex> lock(g_rpc_mutex);
        auto it = g_rpc_clients.find(clientPtr);
        if (it == g_rpc_clients.end())
        {
            setReturnS32(ctx, 0);
            return;
        }
        setReturnS32(ctx, it->second.busy ? 1 : 0);
    }

    void SifSetRpcQueue(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        uint32_t qdPtr = getRegU32(ctx, 4);
        int threadId = static_cast<int>(getRegU32(ctx, 5));

        t_SifRpcDataQueue *qd = reinterpret_cast<t_SifRpcDataQueue *>(getMemPtr(rdram, qdPtr));
        if (!qd)
        {
            setReturnS32(ctx, -1);
            return;
        }

        qd->thread_id = threadId;
        qd->active = 0;
        qd->link = 0;
        qd->start = 0;
        qd->end = 0;
        qd->next = 0;

        {
            std::lock_guard<std::mutex> lock(g_rpc_mutex);
            if (!g_rpc_active_queue)
            {
                g_rpc_active_queue = qdPtr;
            }
            else
            {
                uint32_t curPtr = g_rpc_active_queue;
                for (int guard = 0; guard < 1024 && curPtr; ++guard)
                {
                    if (curPtr == qdPtr)
                        break;
                    t_SifRpcDataQueue *cur = reinterpret_cast<t_SifRpcDataQueue *>(getMemPtr(rdram, curPtr));
                    if (!cur)
                        break;
                    if (!cur->next)
                    {
                        cur->next = qdPtr;
                        break;
                    }
                    curPtr = cur->next;
                }
            }
        }

        setReturnS32(ctx, 0);
    }

    void SifRemoveRpcQueue(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        uint32_t qdPtr = getRegU32(ctx, 4);
        if (!qdPtr)
        {
            setReturnU32(ctx, 0);
            return;
        }

        std::lock_guard<std::mutex> lock(g_rpc_mutex);
        if (!g_rpc_active_queue)
        {
            setReturnU32(ctx, 0);
            return;
        }

        if (g_rpc_active_queue == qdPtr)
        {
            t_SifRpcDataQueue *qd = reinterpret_cast<t_SifRpcDataQueue *>(getMemPtr(rdram, qdPtr));
            g_rpc_active_queue = qd ? qd->next : 0;
            setReturnU32(ctx, qdPtr);
            return;
        }

        uint32_t curPtr = g_rpc_active_queue;
        for (int guard = 0; guard < 1024 && curPtr; ++guard)
        {
            t_SifRpcDataQueue *cur = reinterpret_cast<t_SifRpcDataQueue *>(getMemPtr(rdram, curPtr));
            if (!cur)
                break;
            if (cur->next == qdPtr)
            {
                t_SifRpcDataQueue *rem = reinterpret_cast<t_SifRpcDataQueue *>(getMemPtr(rdram, qdPtr));
                cur->next = rem ? rem->next : 0;
                setReturnU32(ctx, qdPtr);
                return;
            }
            curPtr = cur->next;
        }

        setReturnU32(ctx, 0);
    }

    void SifRemoveRpc(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        uint32_t sdPtr = getRegU32(ctx, 4);
        uint32_t qdPtr = getRegU32(ctx, 5);

        t_SifRpcDataQueue *qd = reinterpret_cast<t_SifRpcDataQueue *>(getMemPtr(rdram, qdPtr));
        if (!qd || !sdPtr)
        {
            setReturnU32(ctx, 0);
            return;
        }

        std::lock_guard<std::mutex> lock(g_rpc_mutex);

        if (qd->link == sdPtr)
        {
            t_SifRpcServerData *sd = reinterpret_cast<t_SifRpcServerData *>(getMemPtr(rdram, sdPtr));
            qd->link = sd ? sd->link : 0;
            if (sd)
                sd->link = 0;
            setReturnU32(ctx, sdPtr);
            return;
        }

        uint32_t curPtr = qd->link;
        for (int guard = 0; guard < 1024 && curPtr; ++guard)
        {
            t_SifRpcServerData *cur = reinterpret_cast<t_SifRpcServerData *>(getMemPtr(rdram, curPtr));
            if (!cur)
                break;
            if (cur->link == sdPtr)
            {
                t_SifRpcServerData *sd = reinterpret_cast<t_SifRpcServerData *>(getMemPtr(rdram, sdPtr));
                cur->link = sd ? sd->link : 0;
                if (sd)
                    sd->link = 0;
                setReturnU32(ctx, sdPtr);
                return;
            }
            curPtr = cur->link;
        }

        setReturnU32(ctx, 0);
    }

    void sceSifCallRpc(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        SifCallRpc(rdram, ctx, runtime);
    }

    void sceSifSendCmd(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        uint32_t cid = getRegU32(ctx, 4);
        uint32_t packetAddr = getRegU32(ctx, 5);
        uint32_t packetSize = getRegU32(ctx, 6);
        uint32_t srcExtra = getRegU32(ctx, 7);
        uint32_t destExtra = getRegU32(ctx, 8);
        uint32_t sizeExtra = getRegU32(ctx, 9);

        if (sizeExtra > 0 && srcExtra != 0u && destExtra != 0u && runtime != nullptr)
        {
            if (const uint8_t *src = getConstMemPtr(rdram, srcExtra))
            {
                runtime->writeIopMemory(destExtra, src, sizeExtra);
            }
        }

        static int logCount = 0;
        if (logCount < 10)
        {
            ps2xSafeLog( "[sceSifSendCmd] cid=0x%08x packet=0x%08x psize=%u src=0x%08x dst=0x%08x size=%u (ra=0x%08x)\n",
                         cid, packetAddr, packetSize, srcExtra, destExtra, sizeExtra, getRegU32(ctx, 31));
            std::fflush(stderr);
            ++logCount;
        }

        // Handle file3.irx command 1 (handshake and task dispatch)

        if (cid == 1u)
        {
            if (rdram) s_au6Rdram = rdram; // PROBE-AU6
            auto tCid1Start = std::chrono::steady_clock::now();
            struct VfiDescriptorSlot
            {
                bool open = false;
                ps2x::vfi::VfiEntry entry;
                uint64_t offset = 0;
            };
            static VfiDescriptorSlot s_vfiDescriptors[16] = {};
            auto updateFd3Offset = [&]() {
                probe_ae::s_cid1Fd3Offset.store(s_vfiDescriptors[0].open ? s_vfiDescriptors[0].offset : 0, std::memory_order_relaxed);
            };

            struct Cid1StreamJob
            {
                uint32_t fd = 0;
                uint32_t slotPtr = 0;
                uint32_t seq = 0;
            };
            static std::mutex s_cid1JobsMutex;
            static std::vector<Cid1StreamJob> s_cid1StreamJobs;

            ps2x::vfi::VfiArchive::instance().initialize();

            const uint8_t *baseSrc = (srcExtra != 0u) ? getConstMemPtr(rdram, srcExtra) : nullptr;
            if (!baseSrc)
            {
                ps2xSafeLog( "[CID1] ERROR: srcExtra 0x%08x is invalid\n", srcExtra);
                std::fflush(stderr);
                return;
            }

            auto handleOne = [&](const uint8_t *src, uint32_t off) -> uint32_t
            {
                uint32_t cmdSize = *reinterpret_cast<const uint32_t *>(src + 0);
                uint32_t opcode = *reinterpret_cast<const uint32_t *>(src + 4);
                uint32_t slotPtr = *reinterpret_cast<const uint32_t *>(src + 8);
                uint32_t seq = *reinterpret_cast<const uint32_t *>(src + 12);
                uint32_t req_fd = (cmdSize >= 0x14) ? *reinterpret_cast<const uint32_t *>(src + 0x10) : 0;
                uint32_t req_dst = (cmdSize >= 0x18) ? *reinterpret_cast<const uint32_t *>(src + 0x14) : 0;
                uint32_t req_size = (cmdSize >= 0x1C) ? *reinterpret_cast<const uint32_t *>(src + 0x18) : 0;
                uint32_t req_flags = (cmdSize >= 0x20) ? *reinterpret_cast<const uint32_t *>(src + 0x1C) : 0;
                const char *pathPtr = (cmdSize > 0x20 && (opcode == 0x03 || opcode == 0x08)) ? reinterpret_cast<const char *>(src + 0x20) : "";
                probe_ae::setRdram(rdram);
                if (runtime) probe_ae::setScheduler(&runtime->eeScheduler());
                uint32_t dev30_before = *reinterpret_cast<const uint32_t *>(rdram + (0x00771BB8u & 0x01FFFFFFu));
                probe_ae::onBmCid1Req(opcode, seq);
                probe_ae::onBlCid1Req(opcode, slotPtr, seq, req_fd, req_dst, req_size, req_flags, pathPtr);

                uint32_t alignedCmdSize = (cmdSize + 15u) & ~15u;
                if (alignedCmdSize == 0u) alignedCmdSize = 16u;
                uint32_t ringTail = destExtra + off + alignedCmdSize;
            g_diagCid1Requests.fetch_add(1, std::memory_order_relaxed);

            static int s_cid1Trace = -1;
            if (s_cid1Trace == -1) {
                const char *traceEnv = std::getenv("PS2X_CID1_TRACE");
                s_cid1Trace = (traceEnv && std::strcmp(traceEnv, "1") == 0) ? 1 : 0;
            }
            const bool doTrace = (s_cid1Trace == 1);
            if (doTrace)
            {
                ps2xSafeLog( "[CID1:trace request] srcExtra=0x%08x size=%u (aligned=%u) op=0x%x slot=0x%08x seq=%u\n",
                             srcExtra, cmdSize, alignedCmdSize, opcode, slotPtr, seq);
                const uint32_t dumpLen = std::min(cmdSize, 64u);
                std::string reqDump = "  req bytes[" + std::to_string(dumpLen) + "]:";
                char bbuf[8];
                for (uint32_t i = 0; i < dumpLen; ++i) { std::snprintf(bbuf, sizeof(bbuf), " %02x", src[i]); reqDump += bbuf; }
                reqDump += "\n";
                ps2xSafeLog("%s", reqDump.c_str());
                std::fflush(stderr);
            }

#pragma pack(push, 1)
            struct SifReplyPacketCid1Full
            {
                uint32_t sifData = 0;
                uint32_t sifPacketSize = sizeof(SifReplyPacketCid1Full);
                uint32_t sifCid = 1;
                uint32_t sifPad0 = 0;

                uint32_t pad1 = 0;
                uint32_t cmd = 0;
                uint32_t slotPtr = 0;
                uint32_t seq = 0;
                uint32_t result = 0;
                uint32_t ringTail = 0;
                uint32_t isDone = 1;
                uint32_t statDstPtr = 0;

                uint8_t statData[64] = {};
            } reply{};
#pragma pack(pop)
            static_assert(sizeof(SifReplyPacketCid1Full) == 112, "SifReplyPacketCid1Full must be 112 bytes");

            reply.cmd = opcode;
            reply.slotPtr = slotPtr;
            reply.seq = seq;
            reply.ringTail = ringTail;
            reply.isDone = 1;

            // FIX-AU5: Flush pending op 0x07 replies FIFO before any non-0x07 CID1 command.
            // FEAT-E8c: Only flush when load timing is disabled (PS2X_LOAD_TIMING=fast), so 0x06/0x0B load replies complete on their due vblank.
            if (!isLoadTimingEnabled() && opcode != 0x07u)
            {
                flushAllCid1Pending();
            }
            bool deferReply = false; // FIX-AU5

            switch (opcode)
            {
            case 0x03: // Open
            {
                const char *pathPtr = reinterpret_cast<const char *>(src + 0x20);
                std::string path(pathPtr);
                    diagSetLastCid1Path(path);
                const auto *entry = ps2x::vfi::VfiArchive::instance().find(path);
                if (!entry)
                {
                    ps2xSafeLog( "[CID1:Open] NOT FOUND: '%s'\n", path.c_str());
                    reply.result = static_cast<uint32_t>(-1);
                }
                else
                {
                    constexpr int kCid1FdBase = 3;
                    int allocSlot = -1;
                    for (int i = 0; i < 16; ++i)
                    {
                        if (!s_vfiDescriptors[i].open)
                        {
                            allocSlot = i;
                            break;
                        }
                    }
                    if (allocSlot < 0)
                    {
                        ps2xSafeLog( "[CID1:Open] ERROR: out of FDs for '%s'\n", path.c_str());
                        reply.result = static_cast<uint32_t>(-1);
                    }
                    else
                    {
                        s_vfiDescriptors[allocSlot].open = true;
                        s_vfiDescriptors[allocSlot].entry = *entry;
                        bool isMovieStr = false;
                        if (path.size() >= 4)
                        {
                            std::string ext = path.substr(path.size() - 4);
                            for (char &ch : ext) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                            if (ext == ".str")
                            {
                                isMovieStr = true;
                            }
                        }
                        if (isMovieStr)
                        {
                            s_vfiDescriptors[allocSlot].offset = 0x800;
                            ps2xSafeLog("[CID1:Open] stream start offset=0x800 for '%s'\n", path.c_str());
                            std::printf("[CID1:Open] stream start offset=0x800 for '%s'\n", path.c_str());
                            std::fflush(stdout);
                        }
                        else
                        {
                            s_vfiDescriptors[allocSlot].offset = 0;
                        }
                        updateFd3Offset();
                        int allocFd = allocSlot + kCid1FdBase;
                        reply.result = static_cast<uint32_t>(allocFd);
                        ps2xSafeLog( "[CID1:Open] fd=%d (slot=%d) -> '%s' (size=%llu, LSN=%u)\n",
                                     allocFd, allocSlot, path.c_str(), static_cast<unsigned long long>(entry->fileSize), entry->isoLsn);
                    }
                }
                break;
            }
            case 0x04: // Close
            {
                constexpr int kCid1FdBase = 3;
                uint32_t fd = *reinterpret_cast<const uint32_t *>(src + 0x10);
                int fdSlot = static_cast<int>(fd) - kCid1FdBase;
                if (fdSlot >= 0 && fdSlot < 16 && s_vfiDescriptors[fdSlot].open)
                {
                    s_vfiDescriptors[fdSlot].open = false;
                    updateFd3Offset();
                    reply.result = 0;
                    ps2xSafeLog( "[CID1:Close] fd=%u (slot=%d)\n", fd, fdSlot);
                }
                else
                {
                    ps2xSafeLog( "[CID1:Close] fd=%u (slot=%d) INVALID\n", fd, fdSlot);
                    reply.result = static_cast<uint32_t>(-1);
                }

                // Task BP: Free stale CID1 stream job slots on Close
                uint32_t dev30_before = (rdram && (0x00771BB8u & 0x01FFFFFFu) + 4 <= PS2_RAM_SIZE)
                    ? *reinterpret_cast<const uint32_t *>(rdram + (0x00771BB8u & 0x01FFFFFFu)) : 0;
                uint32_t freed_slots = 0;

                static int s_cid1CloseClean = -1;
                if (s_cid1CloseClean == -1) {
                    const char *cleanEnv = std::getenv("PS2X_CID1_CLOSE_CLEAN");
                    s_cid1CloseClean = !(cleanEnv && std::strcmp(cleanEnv, "0") == 0) ? 1 : 0;
                }
                bool doClean = (s_cid1CloseClean == 1);

                if (doClean && rdram)
                {
                    std::lock_guard<std::mutex> lock(s_cid1JobsMutex);
                    uint32_t closeSlotPtr = slotPtr;
                    for (const auto &job : s_cid1StreamJobs)
                    {
                        if (job.fd != fd) continue;
                        if (job.slotPtr == 0 || job.slotPtr == closeSlotPtr) continue;

                        uint32_t slotOff = job.slotPtr & 0x01FFFFFFu;
                        if (slotOff >= 0x1000 && (slotOff & 3) == 0 && slotOff + 16 <= PS2_RAM_SIZE)
                        {
                            uint32_t *slotWords = reinterpret_cast<uint32_t *>(rdram + slotOff);
                            uint32_t w1 = slotWords[1];
                            uint32_t w2 = slotWords[2];
                            if (w1 == job.seq && (w2 & 0x80000000u) != 0)
                            {
                                slotWords[0] = 0;
                                slotWords[1] = 0;
                                slotWords[2] = 0;
                                slotWords[3] = 0;
                                freed_slots++;

                                uint32_t *dev30Ptr = reinterpret_cast<uint32_t *>(rdram + (0x00771BB8u & 0x01FFFFFFu));
                                if (*dev30Ptr > 0)
                                {
                                    (*dev30Ptr)--;
                                }
                            }
                        }
                    }

                    s_cid1StreamJobs.erase(
                        std::remove_if(s_cid1StreamJobs.begin(), s_cid1StreamJobs.end(),
                                       [fd](const Cid1StreamJob &j) { return j.fd == fd; }),
                        s_cid1StreamJobs.end());
                }

                uint32_t dev30_after = (rdram && (0x00771BB8u & 0x01FFFFFFu) + 4 <= PS2_RAM_SIZE)
                    ? *reinterpret_cast<const uint32_t *>(rdram + (0x00771BB8u & 0x01FFFFFFu)) : 0;

                probe_ae::onBpCloseLog(fd, freed_slots, dev30_before, dev30_after);

                if (rdram)
                {
                    std::thread([rdram]() {
                        for (int sec = 1; sec <= 5; ++sec) {
                            std::this_thread::sleep_for(std::chrono::seconds(1));
                            uint32_t d30 = *reinterpret_cast<const uint32_t *>(rdram + (0x00771BB8u & 0x01FFFFFFu));
                            probe_ae::onBpDev30Log(d30);
                        }
                    }).detach();
                }

                break;
            }
            case 0x06: // Read fd
            {
                constexpr int kCid1FdBase = 3;
                uint32_t fd = *reinterpret_cast<const uint32_t *>(src + 0x10);
                uint32_t eeDst = *reinterpret_cast<const uint32_t *>(src + 0x14);
                uint32_t reqSize = *reinterpret_cast<const uint32_t *>(src + 0x18);
                int fdSlot = static_cast<int>(fd) - kCid1FdBase;
                if (fdSlot >= 0 && fdSlot < 16 && s_vfiDescriptors[fdSlot].open)
                {
                    auto &slot = s_vfiDescriptors[fdSlot];
                    uint64_t avail = (slot.entry.fileSize > slot.offset) ? (slot.entry.fileSize - slot.offset) : 0ull;
                    uint64_t toRead = std::min(static_cast<uint64_t>(reqSize), avail);
                    if (eeDst + toRead > PS2_RAM_SIZE)
                    {
                        ps2xSafeLog( "[CID1:ReadFd] ERROR: eeDst 0x%08x + %llu exceeds RAM\n", eeDst, (unsigned long long)toRead);
                        reply.result = static_cast<uint32_t>(-1);
                    }
                    else
                    {
                        uint64_t curFileOffset = slot.offset; // FEAT-E8c
                        if (toRead > 0)
                        {
                            ps2x::vfi::VfiArchive::instance().readFileData(slot.entry, slot.offset, toRead, rdram + eeDst); ps2xProbeCid1Note(eeDst, (uint32_t)toRead, opcode);
                        }
                        slot.offset += toRead;
                        g_diagCid1BytesServed.fetch_add(toRead, std::memory_order_relaxed);
                        g_movieReadsCount.fetch_add(1, std::memory_order_relaxed);
                        diagSetLastCid1Path(slot.entry.fullPath);
                        reply.result = static_cast<uint32_t>(toRead);

                        uint32_t crc = 0xFFFFFFFFu;
                        for (size_t i = 0; i < toRead; ++i)
                        {
                            crc ^= (rdram + eeDst)[i];
                            for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
                        }
                        crc ^= 0xFFFFFFFFu;

                        ps2xSafeLog( "[CID1:ReadFd] fd=%u eeDst=0x%08x req=%u read=%llu (newOff=%llu CRC32=0x%08X)\n",
                                     fd, eeDst, reqSize, (unsigned long long)toRead, (unsigned long long)slot.offset, crc);

                        // FEAT-E8c: Defer SIF reply using drive model timing
                        if (isLoadTimingEnabled() && toRead > 0)
                        {
                            uint32_t lsn = slot.entry.startSector + static_cast<uint32_t>(curFileOffset / 2048ull);
                            uint64_t curVbl = 0;
                            uint64_t dueVbl = 0;
                            double costMs = 0.0;
                            {
                                std::lock_guard<std::mutex> lock(s_cid1LatMutex);
                                curVbl = s_cid1VblankCounter;
                                costMs = s_cid1DriveModel.advance(lsn, toRead, curVbl, &dueVbl);

                                PendingCid1Reply pending{};
                                std::memcpy(pending.replyBytes, &reply, sizeof(reply));
                                pending.slotPtr = 0u;
                                pending.slotOffset = 0u;
                                pending.dueVbl = dueVbl;
                                pending.rdram = rdram;
                                pending.runtime = runtime;
                                s_cid1PendingReplies.push_back(pending);

                                if (s_cid1PendingLoadReads == 0)
                                {
                                    s_cid1BurstStartVbl = curVbl;
                                    s_cid1BurstReads = 0;
                                    s_cid1BurstBytes = 0;
                                }
                                s_cid1PendingLoadReads++;
                                s_cid1BurstReads++;
                                s_cid1BurstBytes += toRead;
                            }
                            deferReply = true;
                            if (s_dvdLogCount.fetch_add(1, std::memory_order_relaxed) < 200u)
                            {
                                ps2xSafeLog("[dvd] op=%x lsn=%u bytes=%llu cost=%.1fms due=+%llu vbl\n",
                                            opcode, lsn, static_cast<unsigned long long>(toRead),
                                            costMs, static_cast<unsigned long long>(dueVbl - curVbl));
                            }
                        }
                    }
                }
                else
                {
                    ps2xSafeLog( "[CID1:ReadFd] fd=%u INVALID\n", fd);
                    reply.result = static_cast<uint32_t>(-1);
                }
                break;
            }
            case 0x07: // Stream read / Seek+Read (file3.irx:0x1290 worker)
            {
                auto probeScanMovieFile = [](const ps2x::vfi::VfiEntry &entry) {
                    if (entry.fileSize == 0) return;
                    std::vector<uint8_t> fileBuf(static_cast<size_t>(entry.fileSize));
                    bool ok = ps2x::vfi::VfiArchive::instance().readFileData(entry, 0, entry.fileSize, fileBuf.data());
                    if (!ok) {
                        std::printf("[probe] scan ERROR reading whole file <%s>\n", entry.fullPath.c_str());
                        std::fflush(stdout);
                        return;
                    }
                    std::printf("[probe] scan size=%llu file='%s'\n", (unsigned long long)entry.fileSize, entry.fullPath.c_str());
                    static const uint8_t patA[16] = {'G','r','o','u','p','O','f','D','a','t','a','I','n','f','o','\0'};
                    std::vector<uint64_t> offsA;
                    for (size_t i = 0; i + 16 <= fileBuf.size(); ++i) {
                        if (offsA.size() < 5 && std::memcmp(fileBuf.data() + i, patA, 16) == 0) offsA.push_back(i);
                    }
                    std::string strA;
                    for (auto o : offsA) {
                        char b[32]; std::snprintf(b, sizeof(b), "0x%llX ", (unsigned long long)o); strA += b;
                    }
                    std::printf("[probe] scan pat_a(GroupOfDataInfo) offsets: %s\n", strA.empty() ? "NONE" : strA.c_str());
                    const uint64_t probeOffs[] = {0x0, 0x800, 0x10000, 0x2C800, 0x31800, 0x36000};
                    for (uint64_t poff : probeOffs) {
                        char hexStr[33] = {0};
                        if (poff + 16 <= fileBuf.size()) {
                            for (int k = 0; k < 16; ++k) std::snprintf(hexStr + k * 2, 3, "%02x", fileBuf[poff + k]);
                        } else {
                            std::snprintf(hexStr, sizeof(hexStr), "OOB");
                        }
                        std::printf("[probe] scan off=0x%llX first16=%s\n", (unsigned long long)poff, hexStr);
                    }
                    std::fflush(stdout);
                };
                constexpr int kCid1FdBase = 3;
                uint32_t fd = *reinterpret_cast<const uint32_t *>(src + 0x10);
                uint32_t dstAddr = *reinterpret_cast<const uint32_t *>(src + 0x14);
                uint32_t reqSize = *reinterpret_cast<const uint32_t *>(src + 0x18);
                uint32_t flags = *reinterpret_cast<const uint32_t *>(src + 0x1C);

                // Task BP: Track stream read jobs for fd
                if (slotPtr != 0u)
                {
                    std::lock_guard<std::mutex> lock(s_cid1JobsMutex);
                    bool found = false;
                    for (auto &job : s_cid1StreamJobs)
                    {
                        if (job.fd == fd && job.slotPtr == slotPtr)
                        {
                            job.seq = seq;
                            found = true;
                            break;
                        }
                    }
                    if (!found)
                    {
                        s_cid1StreamJobs.push_back({fd, slotPtr, seq});
                    }
                }

                // Requirement 1: Log all raw 32-bit words of the CID1:Seek request
                {
                    std::string reqDump;
                    char buf[32];
                    uint32_t wordCount = std::min(cmdSize / 4u, 16u);
                    for (uint32_t i = 0; i < wordCount; ++i)
                    {
                        uint32_t w = *reinterpret_cast<const uint32_t *>(src + i * 4);
                        std::snprintf(buf, sizeof(buf), "w[%u]=0x%08x ", i, w);
                        reqDump += buf;
                    }
                    ps2xSafeLog("[CID1:Seek:raw_req] %s\n", reqDump.c_str());
                }

                int fdSlot = static_cast<int>(fd) - kCid1FdBase;
                if (fdSlot >= 0 && fdSlot < 16 && s_vfiDescriptors[fdSlot].open)
                {
                    auto &slot = s_vfiDescriptors[fdSlot];
                    const uint64_t remaining = (slot.offset < slot.entry.fileSize) ? (slot.entry.fileSize - slot.offset) : 0;
                    const uint64_t toRead = std::min(static_cast<uint64_t>(reqSize), remaining);

                    if (probe_ae::isEnabled()) {
                        static bool s_movieScanned = false;
                        if (!s_movieScanned && slot.entry.fullPath.find("new_dolby_pl2.str") != std::string::npos) {
                            s_movieScanned = true;
                            probeScanMovieFile(slot.entry);
                        }
                    }
                    uint64_t startFileOff = slot.offset;
                    // PERF-AU3: In file3.irx (0x0C94/0x1E60), flags & 1 means dstAddr is an IOP RAM address (direct memcpy on IOP, no EE DMA).
                    if (isSg2LleEnabled() && (flags & 1u) != 0u)
                    {
                        if (toRead > 0 && dstAddr != 0u && runtime && runtime->isIopMemoryRange(dstAddr, toRead))
                        {
                            std::vector<uint8_t> iopBuf(static_cast<size_t>(toRead));
                            if (ps2x::vfi::VfiArchive::instance().readFileData(slot.entry, slot.offset, toRead, iopBuf.data()))
                            {
                                (void)runtime->writeIopMemory(dstAddr, iopBuf.data(), iopBuf.size());
                                g_sg2LleStreamBytes.fetch_add(toRead, std::memory_order_relaxed);
                            }
                        }
                    }
                    else if (toRead > 0 && dstAddr != 0u && dstAddr < 0x02000000u && (dstAddr + toRead) <= 0x02000000u)
                    {
                        ps2x::vfi::VfiArchive::instance().readFileData(slot.entry, slot.offset, toRead, rdram + dstAddr); ps2xProbeCid1Note(dstAddr, (uint32_t)toRead, opcode);
                    }
                    slot.offset += toRead;
                    if (probe_ae::isEnabled()) {
                        static std::atomic<uint32_t> s_seekCount{0};
                        uint32_t n = s_seekCount.fetch_add(1, std::memory_order_relaxed);
                        if (n < 8) {
                            char first16[33] = {0};
                            char last16[33] = {0};
                            if (rdram && dstAddr < 0x02000000u && (dstAddr + toRead) <= 0x02000000u) {
                                const uint8_t *ptr = rdram + dstAddr;
                                if (toRead >= 16) {
                                    for (int i = 0; i < 16; ++i) {
                                        std::snprintf(first16 + i * 2, 3, "%02x", ptr[i]);
                                        std::snprintf(last16 + i * 2, 3, "%02x", ptr[toRead - 16 + i]);
                                    }
                                } else {
                                    for (size_t i = 0; i < toRead; ++i) {
                                        std::snprintf(first16 + i * 2, 3, "%02x", ptr[i]);
                                    }
                                }
                            }
                            std::printf("[probe] seek n=%u slot=0x%x seq=0x%x dst=0x%x size=%u fileOff=%llu first16=%s last16=%s\n",
                                        n, slotPtr, seq, dstAddr, static_cast<uint32_t>(toRead), (unsigned long long)startFileOff, first16, last16);
                            std::fflush(stdout);
                        }
                    }
                    reply.result = static_cast<uint32_t>(toRead);
                    reply.isDone = 1;

                    // FEAT-E8c: Advance drive model if load timing enabled (op 0x07 keeps current dueVbl)
                    uint32_t lsn07 = 0;
                    double costMs07 = 0.0;
                    bool doDvdLog07 = false;
                    const uint64_t cid1LatVbl = getCid1LatVbl(); // FIX-AU5
                    if (isLoadTimingEnabled() && toRead > 0)
                    {
                        lsn07 = slot.entry.startSector + static_cast<uint32_t>(startFileOff / 2048ull);
                    }

                    if (cid1LatVbl == 0)
                    {
                        // Direct writeback to slot descriptor to guarantee completion flag
                        if (slotPtr != 0u)
                        {
                            if (uint8_t *slotMem = getMemPtr(rdram, slotPtr))
                            {
                                slotMem[0x0B] |= 0x80;
                                *reinterpret_cast<uint32_t *>(slotMem + 0x0C) = static_cast<uint32_t>(slot.offset);
                            }
                        }
                        if (isLoadTimingEnabled() && toRead > 0)
                        {
                            std::lock_guard<std::mutex> lock(s_cid1LatMutex);
                            costMs07 = s_cid1DriveModel.advance(lsn07, toRead, s_cid1VblankCounter, nullptr);
                            doDvdLog07 = true;
                        }
                    }
                    else
                    {
                        // FIX-AU5: Defer slot done-bit writeback and SIF reply until due vblank.
                        std::lock_guard<std::mutex> lock(s_cid1LatMutex);
                        if (isLoadTimingEnabled() && toRead > 0)
                        {
                            costMs07 = s_cid1DriveModel.advance(lsn07, toRead, s_cid1VblankCounter, nullptr);
                            doDvdLog07 = true;
                        }
                        PendingCid1Reply pending{};
                        static_assert(sizeof(reply) == sizeof(pending.replyBytes), "reply size mismatch");
                        std::memcpy(pending.replyBytes, &reply, sizeof(reply));
                        pending.slotPtr = slotPtr;
                        pending.slotOffset = static_cast<uint32_t>(slot.offset);
                        pending.dueVbl = s_cid1VblankCounter + cid1LatVbl;
                        pending.rdram = rdram;
                        pending.runtime = runtime;
                        s_cid1PendingReplies.push_back(pending);
                        deferReply = true;
                    }
                    if (doDvdLog07)
                    {
                        if (s_dvdLogCount.fetch_add(1, std::memory_order_relaxed) < 200u)
                        {
                            ps2xSafeLog("[dvd] op=%x lsn=%u bytes=%llu cost=%.1fms due=+%llu vbl\n",
                                        opcode, lsn07, static_cast<unsigned long long>(toRead),
                                        costMs07, static_cast<unsigned long long>(cid1LatVbl));
                        }
                    }


                    g_movieSeekDone.store(true, std::memory_order_relaxed);
                    g_movieReadsCount.fetch_add(1, std::memory_order_relaxed);
                    updateFd3Offset();
                    if (probe_ae::isDcProbeEnabled() && rdram) {
                        uint32_t g74 = 0;
                        std::memcpy(&g74, rdram + ((0x772180u + 0x74u) & 0x1FFFFFFFu), 4);
                        if (g74 >= 195) {
                            uint64_t tick = 0;
                            std::memcpy(&tick, rdram + (0x696FD0u & 0x1FFFFFFFu), 8);
                            std::printf("[probe] dc9 cid1 tick=%llu dst=0x%08X size=%u flags=0x%X\n",
                                        (unsigned long long)tick, dstAddr, reqSize, flags);
                            std::fflush(stdout);
                        }
                    }
                    ps2xSafeLog("[CID1:Seek] fd=%u dstAddr=0x%08x reqSize=%u read=%llu newOff=%llu flags=0x%x\n",
                                fd, dstAddr, reqSize, (unsigned long long)toRead, (unsigned long long)slot.offset, flags);
                }
                else
                {
                    ps2xSafeLog( "[CID1:Seek] fd=%u INVALID\n", fd);
                    reply.result = static_cast<uint32_t>(-1);
                }

                // Requirement 1: Log all raw 32-bit words of the CID1:Seek reply
                {
                    std::string repDump;
                    char buf[32];
                    const uint32_t *repWords = reinterpret_cast<const uint32_t *>(&reply);
                    uint32_t repWordCount = sizeof(reply) / 4u;
                    for (uint32_t i = 0; i < repWordCount; ++i)
                    {
                        std::snprintf(buf, sizeof(buf), "w[%u]=0x%08x ", i, repWords[i]);
                        repDump += buf;
                    }
                    ps2xSafeLog("[CID1:Seek:raw_reply] %s\n", repDump.c_str());
                }
                break;
            }
            case 0x09: // Getstat
            {
                uint32_t statDst = *reinterpret_cast<const uint32_t *>(src + 0x10);
                const char *pathPtr = reinterpret_cast<const char *>(src + 0x18);
                std::string path(pathPtr);
                // FEAT-DE: apply pending MC choice right before a stage loads
                {
                    const int pending = g_mcPendingChoice.load(std::memory_order_relaxed);
                    if ((pending == 0 || pending == 1) && path.find("/etc/norma/") != std::string::npos)
                    {
                        if (uint8_t *mcMem = getMemPtr(rdram, 0x00649910u))
                        {
                            uint32_t curMc = 0;
                            std::memcpy(&curMc, mcMem, sizeof(uint32_t));
                            const uint32_t wantMc = static_cast<uint32_t>(pending);
                            if ((curMc == 0u || curMc == 1u) && curMc != wantMc)
                            {
                                std::memcpy(mcMem, &wantMc, sizeof(uint32_t));
                                ps2xSafeLog("[mc] applied=%s at '%s'\n", (wantMc == 0u) ? "boy" : "girl", path.c_str());
                            }
                        }
                    }
                }
                const auto *entry = ps2x::vfi::VfiArchive::instance().find(path);
                const auto *dirEntry = entry ? nullptr : ps2x::vfi::VfiArchive::instance().findDir(path);
                if (!entry && !dirEntry)
                {
                    ps2xSafeLog( "[CID1:Getstat] NOT FOUND: '%s'\n", path.c_str());
                    reply.result = static_cast<uint32_t>(-1);
                }
                else
                {
                    uint8_t statBuf[64] = {};
                    if (entry)
                    {
                        *reinterpret_cast<uint32_t *>(statBuf + 0x00) = 0x2000u; // mode: regular file (file3.irx: 0x2000)
                        *reinterpret_cast<uint32_t *>(statBuf + 0x04) = entry->startSector;
                        *reinterpret_cast<uint32_t *>(statBuf + 0x08) = static_cast<uint32_t>(entry->fileSize);
                        *reinterpret_cast<uint64_t *>(statBuf + 0x08) = entry->fileSize;
                        ps2xSafeLog( "[CID1:Getstat] '%s' -> FILE size=%llu startSec=%u\n",
                                     path.c_str(), static_cast<unsigned long long>(entry->fileSize), entry->startSector);
                    }
                    else
                    {
                        *reinterpret_cast<uint32_t *>(statBuf + 0x00) = 0x1000u; // mode: directory (file3.irx: 0x1000)
                        *reinterpret_cast<uint32_t *>(statBuf + 0x04) = 0u;
                        *reinterpret_cast<uint32_t *>(statBuf + 0x08) = 0u;
                        *reinterpret_cast<uint64_t *>(statBuf + 0x08) = 0ull;
                        ps2xSafeLog( "[CID1:Getstat] '%s' -> DIR (mode=0x1000)\n", path.c_str());
                    }
                    reply.statDstPtr = statDst;
                    std::memcpy(reply.statData, statBuf, 64);
                    if (statDst != 0u && statDst + 64 <= PS2_RAM_SIZE)
                    {
                        std::memcpy(rdram + statDst, statBuf, 64);
                    }
                    reply.result = 0;
                }
                break;
            }
            case 0x0A: // Directory Enumeration (file3.irx:0x0f54 dopen/dread)
            {
                uint32_t dstEeAddr = *reinterpret_cast<const uint32_t *>(src + 0x10);
                uint32_t maxEntries = *reinterpret_cast<const uint32_t *>(src + 0x14);
                uint32_t bufSize = *reinterpret_cast<const uint32_t *>(src + 0x18);
                uint32_t flags = (cmdSize >= 0x20u) ? *reinterpret_cast<const uint32_t *>(src + 0x1c) : 0u;
                const char *pathPtr = reinterpret_cast<const char *>(src + 0x20);
                std::string path(pathPtr ? pathPtr : "");
                diagSetLastCid1Path(path);
                { // PROBE-GW: dump raw path bytes + guest address when the path has non-printable bytes
                    bool badPath = false;
                    for (unsigned char ch : path)
                        if (ch < 0x20 || ch > 0x7E)
                            badPath = true;
                    if (badPath)
                    {
                        char hex[256] = {0};
                        for (int i = 0; i < 48; ++i)
                            std::snprintf(hex + i * 3, 4, "%02X ", static_cast<unsigned>(src[0x20 + i]));
                        ps2xSafeLog("[probe] gw badpath guest=0x%08X len=%zu bytes@+0x20: %s\n",
                                    static_cast<unsigned>(src - rdram) + 0x20u, path.size(), hex);
                        static bool s_gwDumped = false; // PROBE-GW2: one full RAM dump at the first bad path (diff vs PCSX2 savestate 3)
                        if (!s_gwDumped)
                        {
                            s_gwDumped = true;
                            if (FILE *gf = std::fopen("logs/ram_badpath.bin", "wb"))
                            {
                                std::fwrite(rdram, 1, PS2_RAM_SIZE, gf);
                                std::fclose(gf);
                                ps2xSafeLog("[probe] gw ram dump written logs/ram_badpath.bin\n");
                            }
                        }
                    }
                }

                if (bufSize < 0x104u)
                {
                    ps2xSafeLog("[CID1:EnumDir-0x0A] ERROR: bufferSize %u < 0x104 for '%s'\n", bufSize, path.c_str());
                    reply.result = static_cast<uint32_t>(-12);
                    break;
                }

                const auto *dirEntry = ps2x::vfi::VfiArchive::instance().findDir(path);
                if (!dirEntry)
                {
                    ps2xSafeLog("[CID1:EnumDir-0x0A] NOT FOUND: '%s'\n", path.c_str());
                    reply.result = static_cast<uint32_t>(-2);
                    break;
                }

                auto children = ps2x::vfi::VfiArchive::instance().enumerateDirectory(path);
                uint32_t totalEntries = static_cast<uint32_t>(children.size());

                if (maxEntries > 0u && totalEntries > maxEntries)
                {
                    ps2xSafeLog("[CID1:EnumDir-0x0A] ERROR: totalEntries %u > maxEntries %u for '%s'\n", totalEntries, maxEntries, path.c_str());
                    reply.result = static_cast<uint32_t>(-12);
                    break;
                }

                uint32_t totalStrBytes = 0u;
                for (const auto &c : children)
                {
                    totalStrBytes += static_cast<uint32_t>(c.name.size() + 1u);
                }

                // Layout in EE RDRAM matching file3.irx:0x0f54:
                // 1. Array of N stat structs (64 bytes each) at dstEeAddr
                // 2. Array of N string pointers (4 bytes each) at dstEeAddr + N * 64
                // 3. Packed null-terminated string bytes at dstEeAddr + N * 64 + N * 4
                uint32_t statArrayEe = dstEeAddr;
                uint32_t ptrArrayEe = dstEeAddr + totalEntries * 64u;
                uint32_t strPoolEe = ptrArrayEe + totalEntries * 4u;
                uint32_t totalBytes = totalEntries * 64u + totalEntries * 4u + totalStrBytes;

                // C330: the real file3.irx does not clamp to the caller's bufSize (the game always passes 1024 but the hub folder
                // debug/us/stage/travel_a needs 1148 bytes and works on hardware); only refuse a write that would leave RAM.
                if (dstEeAddr != 0u && dstEeAddr + totalBytes > PS2_RAM_SIZE)
                {
                    ps2xSafeLog("[CID1:EnumDir-0x0A] ERROR: totalBytes %u exceeds RAM for '%s'\n", totalBytes, path.c_str());
                    reply.result = static_cast<uint32_t>(-12);
                    break;
                }
                if (totalBytes > bufSize)
                    ps2xSafeLog("[CID1:EnumDir-0x0A] note: totalBytes %u > bufSize %u for '%s' (written in full, like file3.irx)\n", totalBytes, bufSize, path.c_str());

                ps2xProbeCid1Note(dstEeAddr, totalBytes, 0x0Au); // PROBE-KY
                if (dstEeAddr != 0u && dstEeAddr + totalBytes <= PS2_RAM_SIZE)
                {
                    std::memset(rdram + statArrayEe, 0, totalEntries * 64u);
                    uint32_t curStrEe = strPoolEe;
                    for (uint32_t i = 0; i < totalEntries; ++i)
                    {
                        const auto &child = children[i];
                        uint32_t statEe = statArrayEe + i * 64u;

                        uint32_t mode = child.isDirectory ? 0x1000u : 0x2000u; // dir=0x1000, file=0x2000 (file3.irx:0x0DEC)
                        *reinterpret_cast<uint32_t *>(rdram + statEe + 0x00) = mode;
                        *reinterpret_cast<uint32_t *>(rdram + statEe + 0x04) = child.startSector;
                        *reinterpret_cast<uint32_t *>(rdram + statEe + 0x08) = static_cast<uint32_t>(child.fileSize);
                        *reinterpret_cast<uint64_t *>(rdram + statEe + 0x08) = child.fileSize;

                        *reinterpret_cast<uint32_t *>(rdram + ptrArrayEe + i * 4u) = curStrEe;
                        std::memcpy(rdram + curStrEe, child.name.c_str(), child.name.size() + 1u);
                        curStrEe += static_cast<uint32_t>(child.name.size() + 1u);
                    }
                }

                reply.result = totalEntries;
                ps2xSafeLog("[CID1:EnumDir-0x0A] '%s' -> %u entries to 0x%08x (bufSize=%u, totalBytes=%u)\n",
                            path.c_str(), totalEntries, dstEeAddr, bufSize, totalBytes);
                for (uint32_t i = 0; i < totalEntries; ++i)
                {
                    ps2xSafeLog("  [%u] %s%s (size=%llu)\n", i, children[i].name.c_str(),
                                children[i].isDirectory ? "/" : "", (unsigned long long)children[i].fileSize);
                }
                break;
            }
            case 0x0B: // Read path
            {
                uint32_t eeDst = *reinterpret_cast<const uint32_t *>(src + 0x10);
                uint32_t fileOffset = *reinterpret_cast<const uint32_t *>(src + 0x14);
                uint32_t reqSize = *reinterpret_cast<const uint32_t *>(src + 0x18);
                const char *pathPtr = reinterpret_cast<const char *>(src + 0x20);
                std::string path(pathPtr);
                const auto *entry = ps2x::vfi::VfiArchive::instance().find(path);
                if (!entry)
                {
                    ps2xSafeLog( "[CID1:ReadPath] NOT FOUND: '%s'\n", path.c_str());
                    reply.result = static_cast<uint32_t>(-1);
                }
                else
                {
                    uint64_t avail = (entry->fileSize > fileOffset) ? (entry->fileSize - fileOffset) : 0ull;
                    uint64_t toRead = (reqSize == 0u) ? avail : std::min(static_cast<uint64_t>(reqSize), avail);
                    if (eeDst + toRead > PS2_RAM_SIZE)
                    {
                        ps2xSafeLog( "[CID1:ReadPath] ERROR: eeDst 0x%08x + %llu exceeds RAM\n", eeDst, (unsigned long long)toRead);
                        reply.result = static_cast<uint32_t>(-1);
                    }
                    else
                    {
                        if (toRead > 0)
                        {
                            ps2x::vfi::VfiArchive::instance().readFileData(*entry, fileOffset, toRead, rdram + eeDst); ps2xProbeCid1Note(eeDst, (uint32_t)toRead, opcode);
                        }
                        g_diagCid1BytesServed.fetch_add(toRead, std::memory_order_relaxed);
                        diagSetLastCid1Path(path);
                        reply.result = static_cast<uint32_t>(toRead);

                        uint32_t crc = 0xFFFFFFFFu;
                        for (size_t i = 0; i < toRead; ++i)
                        {
                            crc ^= (rdram + eeDst)[i];
                            for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
                        }
                        crc ^= 0xFFFFFFFFu;

                        ps2xSafeLog( "[CID1:ReadPath] '%s' off=%u reqSize=%u -> read %llu bytes to 0x%08x (CRC32=0x%08X)\n",
                                     path.c_str(), fileOffset, reqSize, (unsigned long long)toRead, eeDst, crc);

                        // FEAT-E8c: Defer SIF reply using drive model timing
                        if (isLoadTimingEnabled() && toRead > 0)
                        {
                            uint32_t lsn = entry->startSector + fileOffset / 2048u;
                            uint64_t curVbl = 0;
                            uint64_t dueVbl = 0;
                            double costMs = 0.0;
                            {
                                std::lock_guard<std::mutex> lock(s_cid1LatMutex);
                                curVbl = s_cid1VblankCounter;
                                costMs = s_cid1DriveModel.advance(lsn, toRead, curVbl, &dueVbl);

                                PendingCid1Reply pending{};
                                std::memcpy(pending.replyBytes, &reply, sizeof(reply));
                                pending.slotPtr = 0u;
                                pending.slotOffset = 0u;
                                pending.dueVbl = dueVbl;
                                pending.rdram = rdram;
                                pending.runtime = runtime;
                                s_cid1PendingReplies.push_back(pending);

                                if (s_cid1PendingLoadReads == 0)
                                {
                                    s_cid1BurstStartVbl = curVbl;
                                    s_cid1BurstReads = 0;
                                    s_cid1BurstBytes = 0;
                                }
                                s_cid1PendingLoadReads++;
                                s_cid1BurstReads++;
                                s_cid1BurstBytes += toRead;
                            }
                            deferReply = true;
                            if (s_dvdLogCount.fetch_add(1, std::memory_order_relaxed) < 200u)
                            {
                                ps2xSafeLog("[dvd] op=%x lsn=%u bytes=%llu cost=%.1fms due=+%llu vbl\n",
                                            opcode, lsn, static_cast<unsigned long long>(toRead),
                                            costMs, static_cast<unsigned long long>(dueVbl - curVbl));
                            }
                        }
                    }
                }
                break;
            }
            case 0x0D: // Mount
            {
                reply.result = 0;
                ps2xSafeLog( "[CID1:Mount] Mount acknowledged\n");
                break;
            }
            default:
            {
                uint32_t flags = (cmdSize >= 0x18) ? *reinterpret_cast<const uint32_t *>(src + 0x14) : 0u;
                { char hx_[200] = {0}; const uint32_t dl_ = cmdSize < 48u ? cmdSize : 48u; for (uint32_t i = 0; i < dl_; ++i) std::snprintf(hx_ + i * 3, 4, "%02x ", src[i]); ps2xSafeLog("[cid1] unimpl detail cmdSize=%u slot=0x%08x seq=%u srcExtra=0x%08x destExtra=0x%08x off=%u bytes: %s\n", cmdSize, slotPtr, seq, srcExtra, destExtra, off, hx_); } // PROBE-KY
                ps2xSafeLog( "[cid1] UNIMPLEMENTED cmd=0x%02x flags=0x%x\n", opcode, flags);
                reply.result = static_cast<uint32_t>(-1);
                break;
            }
            }

            if (doTrace)
            {
                ps2xSafeLog( "[CID1:trace reply] destExtra=0x%08x ringTail=0x%08x res=0x%x\n",
                             destExtra, reply.ringTail, reply.result);
                const uint8_t *rptr = reinterpret_cast<const uint8_t *>(&reply);
                std::string repDump;
                char rbuf[8];
                for (size_t i = 0; i < sizeof(reply); ++i) { std::snprintf(rbuf, sizeof(rbuf), "%02x ", rptr[i]); repDump += rbuf; }
                repDump += "\n";
                ps2xSafeLog("%s", repDump.c_str());
            }
            std::fflush(stderr);

                probe_ae::onBlCid1Reply(reply.slotPtr, reply.seq, reply.result, (reply.cmd == 0x05) ? reply.result : 0);
                if (!deferReply) // FIX-AU5
                {
                    ps2_stubs::dispatchSifCommand(rdram, runtime, 1u, &reply, sizeof(reply));
                }
                uint32_t dev30_after = *reinterpret_cast<const uint32_t *>(rdram + (0x00771BB8u & 0x01FFFFFFu));
                probe_ae::onBmCid1(opcode, seq, dev30_before, dev30_after);
                return alignedCmdSize;
            };

            uint32_t cmdSize0 = *reinterpret_cast<const uint32_t *>(baseSrc + 0);
            if (cmdSize0 < 0x10u)
            {
                return;
            }

            uint32_t totalLimit = std::max(sizeExtra, cmdSize0);
            uint32_t batchCount = 0;
            for (uint32_t off = 0; off < totalLimit; )
            {
                if (batchCount >= 16)
                    break;
                if (sizeExtra != 0 && (off + 4u > sizeExtra))
                    break;
                uint32_t cmdSize_i = *reinterpret_cast<const uint32_t *>(baseSrc + off);
                if (cmdSize_i < 0x10u)
                    break;
                if (sizeExtra != 0 && (off + cmdSize_i > sizeExtra))
                    break;

                uint32_t consumed = handleOne(baseSrc + off, off);
                batchCount++;
                if (consumed == 0)
                    break;
                off += consumed;
            }

            if (batchCount > 1)
            {
                static uint32_t s_batchLogCount = 0;
                if (s_batchLogCount < 20)
                {
                    ps2xSafeLog("[CID1:batch] n=%u sizeExtra=%u\n", batchCount, sizeExtra);
                    std::fflush(stderr);
                    s_batchLogCount++;
                }
            }
            auto tCid1End = std::chrono::steady_clock::now();
            probe_ae::onBhCid1Time(std::chrono::duration_cast<std::chrono::microseconds>(tCid1End - tCid1Start).count());
        }

        // Handle SET_SREG command (0x80000001)
        if (cid == 0x80000001u && packetAddr != 0u)
        {
            if (uint8_t *p = getMemPtr(rdram, packetAddr))
            {
                uint32_t regIndex = 0;
                uint32_t regVal = 0;
                std::memcpy(&regIndex, p + 0x10, 4);
                std::memcpy(&regVal, p + 0x14, 4);

                ps2xSafeLog( "[sceSifSendCmd:SETSREG] index=%u value=0x%x\n", regIndex, regVal);
                std::fflush(stderr);

                if (regIndex < 32)
                {
                    s_iopSregs[regIndex] = regVal;
                    if (uint8_t *sregMem = getMemPtr(rdram, 0x0076A6C0u))
                    {
                        std::memcpy(sregMem + regIndex * 4, &regVal, 4);

                        // Emulate IOP handshake response when EE signals ready on sreg 31
                        if (regIndex == 31)
                        {
                            uint32_t ack = 1;
                            std::memcpy(sregMem + 31 * 4, &ack, 4);
                            uint32_t sreg30 = s_iopSregs[30];
                            if (sreg30 == 0)
                            {
                                sreg30 = 0x80; // file3.irx status
                                s_iopSregs[30] = sreg30;
                            }
                            std::memcpy(sregMem + 30 * 4, &sreg30, 4);
                            ps2xSafeLog( "[sceSifSendCmd:HANDSHAKE] IOP handshake acknowledged: sreg[31]=1 sreg[30]=0x%x\n", sreg30);
                            std::fflush(stderr);
                        }
                    }
                }
            }
        }

        // Return non-zero on success.
        setReturnS32(ctx, 1);
    }

    void sceRpcGetPacket(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        uint32_t queuePtr = getRegU32(ctx, 4);
        setReturnS32(ctx, static_cast<int32_t>(queuePtr));
    }
}

namespace probe_ae {
    uint64_t probe_getCid1Fd3Offset() {
        return s_cid1Fd3Offset.load(std::memory_order_relaxed);
    }

    void onBqGetStats(uint32_t &sif_pending, uint32_t &sg2_polls, uint32_t &cid1_req) {
        sif_pending = 0;
        {
            std::lock_guard<std::mutex> lock(g_rpc_mutex);
            for (const auto &pair : g_rpc_clients) {
                if (pair.second.busy) {
                    sif_pending++;
                }
            }
        }
        sg2_polls = s_sg2PollsSec.exchange(0, std::memory_order_relaxed);
        cid1_req = g_diagCid1Requests.load(std::memory_order_relaxed);
    }

    void onBqDumpRpcAndSg2(const uint8_t *rdram) {
        // Pending SIF RPC calls
        {
            std::lock_guard<std::mutex> lock(g_rpc_mutex);
            uint32_t busyCount = 0;
            for (const auto &pair : g_rpc_clients) {
                const auto &client = pair.second;
                if (client.busy) {
                    busyCount++;
                    const auto *cdata = (pair.first && rdram) ? reinterpret_cast<const t_SifRpcClientData *>(rdram + (pair.first & PS2_RAM_MASK)) : nullptr;
                    uint32_t sid = client.sid ? client.sid : (cdata ? (uint32_t)cdata->command : 0);
                    uint32_t rpcNum = client.last_rpc;
                    uint32_t pktAddr = cdata ? cdata->hdr.pkt_addr : 0;
                    uint32_t endFunc = cdata ? cdata->end_function : 0;
                    ps2xSafeLog("[probe] bq rpc pending sid=0x%08X rpcNum=0x%X client=0x%08X endFunc=0x%08X pkt=0x%08X\n",
                                sid, rpcNum, pair.first, endFunc, pktAddr);
                }
            }
            if (busyCount == 0) {
                ps2xSafeLog("[probe] bq rpc pending: none\n");
            }
        }

        // SG2 voice status words at 0x74B140
        if (rdram) {
            uint32_t w[8] = {};
            for (int v = 0; v < 8; ++v) {
                uint32_t addr = 0x74B140u + 4u * v;
                if (addr + 4 <= PS2_RAM_SIZE) {
                    std::memcpy(&w[v], rdram + addr, sizeof(uint32_t));
                }
            }
            ps2xSafeLog("[probe] bq sg2 status words: [0..3]=0x%08X 0x%08X 0x%08X 0x%08X [4..7]=0x%08X 0x%08X 0x%08X 0x%08X\n",
                        w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7]);
        }

        // SG2 recent ops
        {
            std::lock_guard<std::mutex> rlock(s_sg2RecentMutex);
            size_t total = s_sg2RecentOpsIdx;
            size_t count = std::min<size_t>(total, 8);
            ps2xSafeLog("[probe] bq sg2 recent ops (last %zu):\n", count);
            for (size_t i = 0; i < count; ++i) {
                size_t idx = (total >= 8) ? (total - count + i) : i;
                const auto &rec = s_sg2RecentOps[idx % 8];
                ps2xSafeLog("  [op %zu] op=0x%02X a1=0x%08X a2=0x%08X a3=0x%08X hleRet=%d\n",
                            i, rec.op, rec.a1, rec.a2, rec.a3, rec.hleRet);
            }
        }

        // SG2 active voice model & keyon
        {
            auto now = std::chrono::steady_clock::now();
            double keyOnSec = s_lastSg2KeyOnMask ? std::chrono::duration<double>(now - s_lastSg2KeyOnTime).count() : 0.0;
            ps2xSafeLog("[probe] bq sg2 keyon mask=0x%X (%.1fs ago)\n", s_lastSg2KeyOnMask, keyOnSec);
            std::lock_guard<std::mutex> vlock(s_sg2VoiceMutex);
            for (uint32_t v = 0; v < 24; ++v) {
                if (s_sg2Voices[v].active) {
                    double elapsed = std::chrono::duration<double>(now - s_sg2Voices[v].keyOn).count();
                    uint64_t pos = static_cast<uint64_t>(elapsed * 54857.0) % 0x10000u;
                    ps2xSafeLog("  [voice %u] active=1 elapsed=%.2fs pos=0x%04llX\n", v, elapsed, (unsigned long long)pos);
                }
            }
        }
    }
}


extern "C" void ps2_dumpDkCid1State(const uint8_t *rdram)
{
    std::lock_guard<std::mutex> lock(ps2_syscalls::s_cid1JobsMutex);
    std::printf("[probe] dc7 cid1 jobs=%zu\n", ps2_syscalls::s_cid1StreamJobs.size());
    for (const auto &job : ps2_syscalls::s_cid1StreamJobs)
    {
        uint32_t w0 = 0, w1 = 0, w2 = 0, w3 = 0;
        if (rdram && (job.slotPtr & 0x1FFFFFFFu) + 16 <= 32 * 1024 * 1024)
        {
            std::memcpy(&w0, rdram + ((job.slotPtr + 0) & 0x1FFFFFFFu), 4);
            std::memcpy(&w1, rdram + ((job.slotPtr + 4) & 0x1FFFFFFFu), 4);
            std::memcpy(&w2, rdram + ((job.slotPtr + 8) & 0x1FFFFFFFu), 4);
            std::memcpy(&w3, rdram + ((job.slotPtr + 12) & 0x1FFFFFFFu), 4);
        }
        std::printf("[probe] dc7 cid1job fd=%d slot=0x%08X seq=0x%X slotw0..3=0x%08X 0x%08X 0x%08X 0x%08X\n",
                     job.fd, job.slotPtr, job.seq, w0, w1, w2, w3);
    }
    if (rdram)
    {
        uint32_t dev30 = 0;
        std::memcpy(&dev30, rdram + (0x771BB8u & 0x1FFFFFFFu), 4);
        uint32_t s1_0 = 0, s1_1 = 0, s1_2 = 0, s1_3 = 0;
        std::memcpy(&s1_0, rdram + (0x771BBCu & 0x1FFFFFFFu), 4);
        std::memcpy(&s1_1, rdram + (0x771BC0u & 0x1FFFFFFFu), 4);
        std::memcpy(&s1_2, rdram + (0x771BC4u & 0x1FFFFFFFu), 4);
        std::memcpy(&s1_3, rdram + (0x771BC8u & 0x1FFFFFFFu), 4);
        uint32_t s2_0 = 0, s2_1 = 0, s2_2 = 0, s2_3 = 0;
        std::memcpy(&s2_0, rdram + (0x771C6Cu & 0x1FFFFFFFu), 4);
        std::memcpy(&s2_1, rdram + (0x771C70u & 0x1FFFFFFFu), 4);
        std::memcpy(&s2_2, rdram + (0x771C74u & 0x1FFFFFFFu), 4);
        std::memcpy(&s2_3, rdram + (0x771C78u & 0x1FFFFFFFu), 4);
        std::printf("[probe] dc7 cid1 guest dev30=0x%08X slotBBC=0x%08X 0x%08X 0x%08X 0x%08X slotC6C=0x%08X 0x%08X 0x%08X 0x%08X\n",
                     dev30, s1_0, s1_1, s1_2, s1_3, s2_0, s2_1, s2_2, s2_3);
    }
}

void ps2xRpcBlockCheckTimeout(EeScheduler *sched, uint64_t eeCycle) // FIX-T3
{ // FIX-T3
    ps2_syscalls::checkRpcBlockTimeouts(sched, eeCycle); // FIX-T3
} // FIX-T3

uint64_t ps2xCid1DriveBusyUntilVbl() // FIX-T4
{ // FIX-T4
    uint64_t curVbl = 0; // FIX-T4
    { // FIX-T4
        std::lock_guard<std::mutex> lock(ps2_syscalls::s_cid1LatMutex); // FIX-T4
        curVbl = ps2_syscalls::s_cid1VblankCounter; // FIX-T4
    } // FIX-T4
    uint64_t modelDue = 0; // FIX-T4
    { // FIX-T4
        std::lock_guard<std::mutex> lock(ps2_syscalls::s_cid1DriveModel.mtx); // FIX-T4
        modelDue = static_cast<uint64_t>(std::ceil(ps2_syscalls::s_cid1DriveModel.busyUntilVbl)); // FIX-T4
    } // FIX-T4
    return (modelDue > curVbl) ? modelDue : 0u; // FIX-T4
} // FIX-T4

uint64_t ps2xRegisterCid1VblankBlock(EeScheduler *sched, uint64_t dueVbl, int tid) // FIX-T4
{ // FIX-T4
    const uint64_t token = ps2_syscalls::s_nextRpcBlockToken.fetch_add(1, std::memory_order_relaxed); // FIX-T4
    std::lock_guard<std::mutex> lock(ps2_syscalls::s_rpcBlockMutex); // FIX-T4
    ps2_syscalls::s_pendingRpcBlocks.push_back(ps2_syscalls::PendingRpcBlock{token, sched, dueVbl, 0u, tid, 0u, 0u}); // FIX-T4
    ps2_syscalls::s_hasPendingRpcBlocks.store(true, std::memory_order_release); // FIX-T4
    return token; // FIX-T4
} // FIX-T4

void ps2xCid1Vblank() // FIX-AU5
{
    ps2_syscalls::onCid1Vblank();
    ps2_syscalls::deliverRpcBlocks(ps2_syscalls::s_cid1VblankCounter); // FIX-T3
    static const bool s_au11Enabled = []() { // PROBE-AU11
        const char *env = std::getenv("PS2X_AU11_PROBE"); // PROBE-AU11
        return env && std::strcmp(env, "1") == 0; // PROBE-AU11
    }(); // PROBE-AU11
    if (s_au11Enabled) // PROBE-AU11
    { // PROBE-AU11
        static bool s_au11Init = false; // PROBE-AU11
        static std::chrono::steady_clock::time_point s_au11T0{}; // PROBE-AU11
        static std::chrono::steady_clock::time_point s_au11Last{}; // PROBE-AU11
        static uint32_t s_au11Eevb = 0; // PROBE-AU11
        static uint64_t s_au11PrevIopVb = 0; // PROBE-AU11
        static uint64_t s_au11PrevSg2Tick = 0; // PROBE-AU11
        static uint64_t s_au11PrevMix = 0; // PROBE-AU11
        static uint64_t s_au11PrevOut = 0; // PROBE-AU11
        const auto now = std::chrono::steady_clock::now(); // PROBE-AU11
        ++s_au11Eevb; // PROBE-AU11
        if (!s_au11Init) // PROBE-AU11
        { // PROBE-AU11
            ps2x::iop::Sg2DiagSnapshot sg2{}; // PROBE-AU11
            ps2x::iop::getSg2DiagSnapshot(sg2); // PROBE-AU11
            s_au11T0 = now; // PROBE-AU11
            s_au11Last = now; // PROBE-AU11
            s_au11PrevIopVb = sg2.vblankDelivered; // PROBE-AU11
            s_au11PrevSg2Tick = sg2.tickCount; // PROBE-AU11
            s_au11PrevMix = ps2xAu6FramesMixed(); // PROBE-AU11
            s_au11PrevOut = ps2xAu6FramesConsumed(); // PROBE-AU11
            s_au11Eevb = 0; // PROBE-AU11
            s_au11Init = true; // PROBE-AU11
        } // PROBE-AU11
        else if (std::chrono::duration_cast<std::chrono::milliseconds>(now - s_au11Last).count() >= 1000) // PROBE-AU11
        { // PROBE-AU11
            ps2x::iop::Sg2DiagSnapshot sg2{}; // PROBE-AU11
            ps2x::iop::getSg2DiagSnapshot(sg2); // PROBE-AU11
            const uint64_t mixNow = ps2xAu6FramesMixed(); // PROBE-AU11
            const uint64_t outNow = ps2xAu6FramesConsumed(); // PROBE-AU11
            const uint64_t ms = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(now - s_au11T0).count()); // PROBE-AU11
            ps2xSafeLog("[au11] ms=%llu eevb=%u iopvb=%llu sg2tick=%llu mix=%llu out=%llu\n", // PROBE-AU11
                        static_cast<unsigned long long>(ms), // PROBE-AU11
                        s_au11Eevb, // PROBE-AU11
                        static_cast<unsigned long long>(sg2.vblankDelivered - s_au11PrevIopVb), // PROBE-AU11
                        static_cast<unsigned long long>(sg2.tickCount - s_au11PrevSg2Tick), // PROBE-AU11
                        static_cast<unsigned long long>(mixNow - s_au11PrevMix), // PROBE-AU11
                        static_cast<unsigned long long>(outNow - s_au11PrevOut)); // PROBE-AU11
            s_au11Last = now; // PROBE-AU11
            s_au11Eevb = 0; // PROBE-AU11
            s_au11PrevIopVb = sg2.vblankDelivered; // PROBE-AU11
            s_au11PrevSg2Tick = sg2.tickCount; // PROBE-AU11
            s_au11PrevMix = mixNow; // PROBE-AU11
            s_au11PrevOut = outNow; // PROBE-AU11
        } // PROBE-AU11
    } // PROBE-AU11
    static const bool s_au6Enabled = []() { // PROBE-AU6
        const char *env = std::getenv("PS2X_AU6_PROBE"); // PROBE-AU6
        return env && std::strcmp(env, "1") == 0; // PROBE-AU6
    }(); // PROBE-AU6
    if (!s_au6Enabled || s_au6Rdram == nullptr) // PROBE-AU6
        return; // PROBE-AU6
    const uint64_t hv = ++s_au6Hv; // PROBE-AU6
    auto readU32 = [&](uint32_t addr) -> uint32_t { // PROBE-AU6
        uint32_t val = 0; // PROBE-AU6
        std::memcpy(&val, s_au6Rdram + (addr & 0x1FFFFFFFu), 4); // PROBE-AU6
        return val; // PROBE-AU6
    }; // PROBE-AU6
    const uint32_t st = readU32(0x772188u); // PROBE-AU6
    static uint32_t s_au6Lines = 0; // PROBE-AU6
    if (st == 9u && s_au6Lines < 15000u) // PROBE-AU6
    { // PROBE-AU6
        ++s_au6Lines; // PROBE-AU6
        const uint32_t tot = readU32(0x7721DCu); // PROBE-AU6
        const uint32_t fr = readU32(0x7721E4u); // PROBE-AU6
        const uint32_t dev = readU32(0x771BB8u); // PROBE-AU6
        const uint32_t gv = readU32(0x696FD0u); // PROBE-AU6
        const uint32_t pos0 = readU32(0x74B080u + 0xC0u); // PROBE-AU6
        static bool s_hasT0 = false; // PROBE-AU6
        static std::chrono::steady_clock::time_point s_t0; // PROBE-AU6
        const auto now = std::chrono::steady_clock::now(); // PROBE-AU6
        if (!s_hasT0) { s_t0 = now; s_hasT0 = true; } // PROBE-AU6
        const uint64_t ms = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(now - s_t0).count()); // PROBE-AU6
        ps2x::iop::Sg2DiagSnapshot sg2{}; // PROBE-AU6
        ps2x::iop::getSg2DiagSnapshot(sg2); // PROBE-AU6
        ps2xSafeLog("[au6] hv=%llu ms=%llu gv=%u tot=%u fr=%u dev=%u pos0=0x%x mix=%llu out=%llu iopTick=%llu\n", // PROBE-AU6
                    static_cast<unsigned long long>(hv), static_cast<unsigned long long>(ms), // PROBE-AU6
                    gv, tot, fr, dev, pos0, // PROBE-AU6
                    static_cast<unsigned long long>(ps2xAu6FramesMixed()), // PROBE-AU6
                    static_cast<unsigned long long>(ps2xAu6FramesConsumed()), // PROBE-AU6
                    static_cast<unsigned long long>(sg2.tickCount)); // PROBE-AU6
    } // PROBE-AU6
}

void ps2xAu7Cb(uint8_t *rdram, R5900Context *ctx) // PROBE-AU7
{ // PROBE-AU7
    static const bool s_au7Enabled = []() { // PROBE-AU7
        const char *env = std::getenv("PS2X_AU7_PROBE"); // PROBE-AU7
        return env && std::strcmp(env, "1") == 0; // PROBE-AU7
    }(); // PROBE-AU7
    if (!s_au7Enabled || !rdram || !ctx) // PROBE-AU7
        return; // PROBE-AU7
    auto readU32 = [&](uint32_t addr) -> uint32_t { // PROBE-AU7
        uint32_t val = 0; // PROBE-AU7
        std::memcpy(&val, rdram + (addr & 0x1FFFFFFu), 4); // PROBE-AU7
        return val; // PROBE-AU7
    }; // PROBE-AU7
    const uint32_t st = readU32(0x772188u); // PROBE-AU7
    if (st != 8u && st != 9u) // PROBE-AU7
        return; // PROBE-AU7
    static std::atomic<uint32_t> s_au7Lines{0}; // PROBE-AU7
    if (s_au7Lines.fetch_add(1u, std::memory_order_relaxed) >= 6000u) // PROBE-AU7
        return; // PROBE-AU7
    const uint64_t hv = s_au6Hv.load(std::memory_order_relaxed); // PROBE-AU7
    const uint32_t fr = readU32(0x7721E4u); // PROBE-AU7
    const uint32_t c6c = readU32(0x7721ECu); // PROBE-AU7
    const uint32_t obj = getRegU32(ctx, 17); // PROBE-AU7
    const uint32_t head = readU32(obj + 0x228u); // PROBE-AU7
    const uint32_t tail = readU32(obj + 0x22Cu); // PROBE-AU7
    const uint32_t ev = readU32(obj + 0xA8u + 12u * head); // PROBE-AU7
    const uint32_t a3 = readU32(obj + 0xB0u + 12u * head); // PROBE-AU7
    const int32_t v0 = static_cast<int32_t>(getRegU32(ctx, 2)); // PROBE-AU7
    const uint32_t dev = readU32(0x771BB8u); // PROBE-AU7
    const uint32_t tid = static_cast<uint32_t>(std::hash<std::thread::id>{}(std::this_thread::get_id()) & 0xFFFF); // PROBE-AU8
    const uint32_t ra = getRegU32(ctx, 31); // PROBE-AU8
    ps2xSafeLog("[au7] hv=%llu st=%u fr=%u c6c=%u obj=0x%x head=%u tail=%u ev=%u a3=0x%x v0=%d dev=%u tid=%u ra=0x%x\n", // PROBE-AU8
                static_cast<unsigned long long>(hv), st, fr, c6c, obj, head, tail, ev, a3, v0, dev, tid, ra); // PROBE-AU8
} // PROBE-AU7

void ps2xAu8Push(uint8_t *rdram, R5900Context *ctx) // PROBE-AU8
{ // PROBE-AU8
    static const bool s_au8Enabled = []() { // PROBE-AU8
        const char *env = std::getenv("PS2X_AU8_PROBE"); // PROBE-AU8
        return env && std::strcmp(env, "1") == 0; // PROBE-AU8
    }(); // PROBE-AU8
    if (!s_au8Enabled || !rdram || !ctx) // PROBE-AU8
        return; // PROBE-AU8
    auto readU32 = [&](uint32_t addr) -> uint32_t { // PROBE-AU8
        uint32_t val = 0; // PROBE-AU8
        std::memcpy(&val, rdram + (addr & 0x1FFFFFFu), 4); // PROBE-AU8
        return val; // PROBE-AU8
    }; // PROBE-AU8
    const uint32_t st = readU32(0x772188u); // PROBE-AU8
    if (st != 8u && st != 9u) // PROBE-AU8
        return; // PROBE-AU8
    static std::atomic<uint32_t> s_au8Lines{0}; // PROBE-AU8
    if (s_au8Lines.fetch_add(1u, std::memory_order_relaxed) >= 4000u) // PROBE-AU8
        return; // PROBE-AU8
    const uint64_t hv = s_au6Hv.load(std::memory_order_relaxed); // PROBE-AU8
    const uint32_t fr = readU32(0x7721E4u); // PROBE-AU8
    const uint32_t tid = static_cast<uint32_t>(std::hash<std::thread::id>{}(std::this_thread::get_id()) & 0xFFFF); // PROBE-AU8
    const uint32_t obj = getRegU32(ctx, 4); // PROBE-AU8
    const uint32_t ev = getRegU32(ctx, 5); // PROBE-AU8
    const uint32_t a3 = getRegU32(ctx, 7); // PROBE-AU8
    const uint32_t ra = getRegU32(ctx, 31); // PROBE-AU8
    const uint32_t tail = readU32(obj + 0x22Cu); // PROBE-AU8
    const uint32_t head = readU32(obj + 0x228u); // PROBE-AU8
    const uint32_t flags = readU32(obj + 8u); // PROBE-AU8
    ps2xSafeLog("[au8] hv=%llu fr=%u tid=%u obj=0x%x ev=%u tail=%u head=%u flags=0x%x a3=0x%x ra=0x%x\n", // PROBE-AU8
                static_cast<unsigned long long>(hv), fr, tid, obj, ev, tail, head, flags, a3, ra); // PROBE-AU8
} // PROBE-AU8
