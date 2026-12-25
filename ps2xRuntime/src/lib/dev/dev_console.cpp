// FEAT-DF: Developer console v1 - command file + warp <stage> [spawn]
#include "ps2_runtime.h"
#include "ps2_runtime_macros.h"
#include "ps2_dcall.h"

#include <algorithm> // DEV-BENCH1
#include <atomic>
#include <chrono>
#include <cmath> // DEV-TP2
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque> // DEV-SPAWN1
#include <filesystem>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map> // DEV-SPAWN1
#include <vector>

#ifndef NOMINMAX // DEV-BENCH1
#define NOMINMAX // DEV-BENCH1
#endif // DEV-BENCH1
#ifndef WIN32_LEAN_AND_MEAN // DEV-BENCH1
#define WIN32_LEAN_AND_MEAN // DEV-BENCH1
#endif // DEV-BENCH1
#include <windows.h> // DEV-BENCH1

extern void ps2xSafeLog(const char *fmt, ...); // FEAT-DF
extern void ps2xSetVoiceSet(const std::string &name); // FEAT-WHO1 (defined in IsoDisc.cpp)
extern std::string ps2xGetVoiceSet();                 // FEAT-WHO1
extern void ps2xFreeCamHoldPose(bool on, const float pos[3], const float fwd[3]); // DEV-BENCH1
extern bool ps2xFreeCamGetGameCamera(float eye[3], float fwd[3]); // DEV-BENCH1
extern std::atomic<int> g_mcPendingChoice;     // FEAT-DF (defined in RPC.cpp, FEAT-DE)
extern const bool g_callRecEnabled;            // DEV-REC1
extern void ps2xCallRecRequestStart();         // DEV-REC1
extern void ps2xCallRecRequestStop(const std::string &name); // DEV-REC1
extern bool g_nativePose;                                  // NATIVE-POSE1
extern std::atomic<uint64_t> g_nativePoseCalls;            // NATIVE-POSE1
extern std::atomic<uint64_t> g_nativePoseChannels;         // NATIVE-POSE1
extern std::atomic<uint64_t> g_nativePoseTrig;             // NATIVE-POSE1
extern bool g_nativeSkin;                                  // NATIVE-SKIN1
extern std::atomic<uint64_t> g_nativeSkinBlocks;           // NATIVE-SKIN1
extern std::atomic<uint64_t> g_nativeSkinVerts;            // NATIVE-SKIN1
extern std::atomic<uint64_t> g_nativeSkinPairs;            // NATIVE-SKIN1
extern std::atomic<uint64_t> g_nativeSkinMaxVerts;         // NATIVE-SKIN1
extern std::atomic<uint32_t> g_nativeSkinIrqFallback;      // NATIVE-SKIN1B
extern bool g_nativeDraw;                                  // NATIVE-DRAW1
extern std::atomic<uint64_t> g_nativeDrawCalls;            // NATIVE-DRAW1
extern std::atomic<uint64_t> g_nativeDrawNative;           // NATIVE-DRAW1
extern std::atomic<uint64_t> g_nativeDrawFallback;         // NATIVE-DRAW1
extern std::atomic<uint64_t> g_nativeDrawFallbackReasons[5]; // NATIVE-DRAW1
extern const char *const kNativeDrawFallbackNames[5];      // NATIVE-DRAW1
std::atomic<uint32_t> g_devWarpSeq{0u};        // PROBE-RD78
extern void ps2xCharSelectInstall(PS2Runtime &rt); // FEAT-CS1
extern void ps2xPlayerRegistryInstall(PS2Runtime &rt); // FEAT-PM2
extern void ps2xSelectRoomInstall(PS2Runtime &rt); // FEAT-SEL1
bool ps2xApplyWhoNow(uint8_t *rdram, const char *name); // FEAT-SEL1
bool ps2xRequestWho(const char *name);             // FEAT-CS1
const char *ps2xCurrentWho(const uint8_t *rdram);  // FEAT-LS2
// FEAT-LS2 (dev/loading_screen.cpp). FEAT-LS4: style 0 = cover (character change), 1 = bare (area load).
extern void ps2xLoadScreenBegin(const char *hero, int style = 0, const char *from = nullptr, const char *to = nullptr);
extern void ps2xLoadScreenStage(const char *stage); // FEAT-LS4: for the gap log
extern void ps2xLoadScreenSceneStarted(); // FEAT-LS2
extern void ps2xLoadScreenAreaRunning();  // FEAT-LS2
extern void ps2xLoadScreenCancel();       // FEAT-LS2

namespace
{

constexpr uint32_t kAreaUpdateAddr = 0x004DE1A4u; // FEAT-DF
constexpr uint32_t kNewAreaSceneFn = 0x0020C378u; // FEAT-DF
constexpr uint32_t kTransitionFn = 0x00208BF4u;   // FEAT-DF
constexpr uint32_t kSceneMgrGlobal = 0x00635530u; // FEAT-DF
constexpr uint32_t kAreaVtable = 0x006ADE10u;     // FEAT-DF
constexpr uint32_t kPlayerPosAddr1 = 0x00647B00u; // DEV-TP1
constexpr uint32_t kPlayerPosAddr2 = 0x00785BC0u; // DEV-TP1
constexpr uint32_t kPlayerVtable = 0x006B19A8u;   // DEV-TP2
constexpr uint32_t kCreateMonkeyFn = 0x00315A0Cu; // DEV-SPAWN1
constexpr uint32_t kSpawnEnemyRecordFn = 0x004C30E4u; // DEV-SPAWN1C
constexpr uint32_t kMonkeyVtable = 0x006B1498u;   // DEV-SPAWN1
constexpr float kDefaultSpawnDistance = 40.0f;    // DEV-SPAWN1
constexpr char kDefaultEnemyType[] = "zak_gnd_nrm"; // DEV-SPAWN1
constexpr float kPlayerLookAtYOffset = 17.5f;     // DEV-TP2
constexpr size_t kMaxWhereAddrs = 12u;            // DEV-TP1
constexpr size_t kMaxCapSlots = 8u;               // DEV-TP1

struct PendingWarp // FEAT-DF
{
    bool active = false;
    char stage[32]{};
    char spawn[32]{};
};

struct PendingTp // DEV-TP1
{
    bool active = false;
    float pos[3]{};
};

enum class CapFilter : uint8_t // NATIVE-DRAW1E
{
    None = 0,
    Blend = 1,
    Uv = 2,
};

const char *capFilterName(CapFilter filter) // NATIVE-DRAW1E
{
    switch (filter)
    {
    case CapFilter::Blend:
        return "blend";
    case CapFilter::Uv:
        return "uv";
    default:
        return "none";
    }
}

struct PendingCap // DEV-TP1
{
    uint32_t pc = 0u;
    uint32_t skip = 200u;
    uint32_t count = 4u;
    CapFilter filter = CapFilter::None; // NATIVE-DRAW1E
};

struct PendingSpawn // DEV-SPAWN1
{
    bool isMonkey = true;
    bool autoName = false;
    char name[32]{};
    float distance = kDefaultSpawnDistance;
};

struct SavedGuestRegs // DEV-SPAWN1
{
    __m128i r[32]{};
    uint64_t hi = 0u;
    uint64_t lo = 0u;
    uint64_t hi1 = 0u;
    uint64_t lo1 = 0u;
    uint32_t sa = 0u;
    __m128 vu0_vf[32]{};
    uint16_t vi[16]{};
    float vu0_q = 0.0f;
    float vu0_p = 0.0f;
    float vu0_i = 0.0f;
    __m128 vu0_r{};
    __m128 vu0_acc{};
    uint16_t vu0_status = 0u;
    uint32_t vu0_mac_flags = 0u;
    uint32_t vu0_clip_flags = 0u;
    uint32_t vu0_clip_flags2 = 0u;
    float vu0_cf[4]{};
    uint32_t cop2_ccr[32]{};
    float f[32]{};
    float f_acc = 0.0f;
    uint32_t fcr31 = 0u;
    bool in_delay_slot = false;
    uint32_t branch_pc = 0u;
};

struct CapSlot // DEV-TP1
{
    bool active = false;
    uint32_t pc = 0u;
    uint32_t skip = 200u;
    uint32_t count = 4u;
    CapFilter filter = CapFilter::None; // NATIVE-DRAW1E
    uint32_t calls = 0u;
    uint32_t captured = 0u;
    PS2Runtime::RecompiledFunction orig = nullptr;
};

std::mutex s_warpMutex;                       // FEAT-DF
PendingWarp s_pendingWarp;                    // FEAT-DF
std::atomic<bool> s_warpPending{false};       // FEAT-DF
std::atomic<bool> s_consoleInstalled{false};  // FEAT-DF

enum class ReloadChoice : int // FEAT-RL1
{
    Keep = 0,
    Boy = 1,
    Girl = 2,
    Swap = 3
};
std::mutex s_reloadMutex;                            // FEAT-RL1
ReloadChoice s_pendingReload = ReloadChoice::Keep;   // FEAT-RL1
std::atomic<bool> s_reloadPending{false};            // FEAT-RL1

// FEAT-WHO1: playable roster. An empty voiceSet leaves the voice set alone.
struct WhoEntry
{
    const char *name;
    uint32_t mc;
    const char *voiceSet;
};
constexpr WhoEntry kWhoRoster[] = {
    {"kei", 0u, "kei"},
    {"yumi", 1u, ""},
    {"spike", 0u, "spike_ps1"},
    {"spike_ae2", 0u, "spike_ae2"},
    {"jimmy", 0u, "jimmy"},
    {"helga", 1u, "helga"}, // FEAT-HEL1
};
constexpr int kWhoCount = static_cast<int>(sizeof(kWhoRoster) / sizeof(kWhoRoster[0]));
constexpr int kWhoNone = -1;       // FEAT-WHO1: plain reload
constexpr int kWhoNext = -2;       // FEAT-WHO1: resolved on the guest thread
int s_pendingWho = kWhoNone;       // FEAT-WHO1: under s_reloadMutex

// FEAT-SEL1: the voice set to switch to for the entry, empty = none.
// FEAT-HEL1: an entry without a set must not keep `helga`, or Yumi would stay Helga.
std::string whoVoiceSetToSwitch(const WhoEntry &entry)
{
    const std::string current = ps2xGetVoiceSet();
    if (entry.voiceSet[0] != '\0')
    {
        return current != entry.voiceSet ? std::string(entry.voiceSet) : std::string();
    }
    return current == "helga" ? std::string("kei") : std::string();
}

std::atomic<bool> s_wherePending{false};      // DEV-TP1
std::mutex s_tpMutex;                         // DEV-TP1
PendingTp s_pendingTp;                        // DEV-TP1
std::atomic<bool> s_tpPending{false};         // DEV-TP1
uint32_t s_tpPlayerObj = 0u;                  // DEV-TP2
float s_tpTargetPos[3]{};                     // DEV-TP1
int s_tpWriteFramesLeft = 0;                  // DEV-TP1
int s_tpCheckFramesLeft = 0;                  // DEV-TP1

std::mutex s_capMutex;                        // DEV-TP1
std::vector<PendingCap> s_pendingCaps;        // DEV-TP1
std::atomic<bool> s_capPending{false};        // DEV-TP1
CapSlot s_capSlots[kMaxCapSlots]{};           // DEV-TP1
thread_local bool t_isGameThread = false;     // DEV-TP1

std::mutex s_spawnMutex;                                         // DEV-SPAWN1
std::deque<PendingSpawn> s_spawnQueue;                           // DEV-SPAWN1
std::atomic<bool> s_spawnPending{false};                         // DEV-SPAWN1
std::atomic<bool> s_countPending{false};                         // DEV-SPAWN1
std::unordered_map<std::string, std::vector<std::string>> s_stageMonkeyNames; // DEV-SPAWN1
std::unordered_map<std::string, size_t> s_stageMonkeyNextIdx;    // DEV-SPAWN1
uint32_t s_spawnSeq = 0u;                                        // DEV-SPAWN1

struct PendingBench // DEV-BENCH1
{
    int monkeys = 30;
    double seconds = 10.0;
    double warmup = 5.0;
    float pos[3]{};
    float eye[3]{};
    float fwd[3]{};
};

enum class BenchPhase : uint8_t // DEV-BENCH1
{
    Idle = 0,
    WaitSpawns = 1,
    Warmup = 2,
    Measure = 3
};

std::atomic<bool> s_benchSavePending{false};                      // DEV-BENCH1
std::atomic<bool> s_benchStartPending{false};                     // DEV-BENCH1
std::atomic<bool> s_benchRunning{false};                          // DEV-BENCH1
std::mutex s_benchMutex;                                          // DEV-BENCH1
PendingBench s_pendingBench;                                      // DEV-BENCH1
BenchPhase s_benchPhase = BenchPhase::Idle;                       // DEV-BENCH1
int s_benchMonkeys = 30;                                          // DEV-BENCH1
double s_benchMeasureSec = 10.0;                                  // DEV-BENCH1
double s_benchWarmupSec = 5.0;                                    // DEV-BENCH1
std::chrono::steady_clock::time_point s_benchPhaseStart{};        // DEV-BENCH1
std::chrono::steady_clock::time_point s_benchLastFrame{};         // DEV-BENCH1
std::vector<double> s_benchFrameMs;                               // DEV-BENCH1
uint64_t s_benchStartThreadTicks = 0u;                            // DEV-BENCH1
uint64_t s_benchStartProcTicks = 0u;                              // DEV-BENCH1

enum class SpawnState : uint8_t // DEV-SPAWN1
{
    Idle = 0,
    CallingSpawn = 1
};

SpawnState s_spawnState = SpawnState::Idle; // DEV-SPAWN1
SavedGuestRegs s_savedSpawnRegs{};          // DEV-SPAWN1
bool s_activeSpawnIsMonkey = true;          // DEV-SPAWN1
char s_activeSpawnName[32]{};               // DEV-SPAWN1
char s_activeEnemyInstName[32]{};           // DEV-SPAWN1B
float s_activeSpawnPos[3]{};                // DEV-SPAWN1

PS2Runtime::RecompiledFunction s_origAreaUpdate = nullptr; // FEAT-DF

enum class WarpState : uint8_t // FEAT-DF
{
    Idle = 0,
    CallingC378 = 1,
    Calling8BF4 = 2
};

WarpState s_warpState = WarpState::Idle; // FEAT-DF
uint32_t s_savedEntryRa = 0;             // FEAT-DF
uint32_t s_savedSp = 0;                  // FEAT-DF
char s_activeStage[32]{};                // FEAT-DF
char s_activeSpawn[32]{};                // FEAT-DF

constexpr uint32_t kSceneStartFn = 0x004DDFA4u;      // FEAT-RL1
constexpr uint32_t kBriefingStartFn = 0x004E5E54u;   // FEAT-SEL4: the level briefing's scene start
constexpr uint32_t kFlagTableFn = 0x00271764u;       // FEAT-RL1
constexpr uint32_t kFlagReadFn = 0x003714A0u;        // FEAT-RL1
constexpr uint32_t kContinueSceneFn = 0x0020C3F8u;   // FEAT-RL1
constexpr uint32_t kVoiceBoyFn = 0x00363A68u;        // FEAT-RL1
constexpr uint32_t kVoiceGirlFn = 0x00363AA0u;       // FEAT-RL1
constexpr uint32_t kSpawnTagKeyAddr = 0x006DF270u;   // FEAT-RL1: "player_spawn_tag"
constexpr uint32_t kAreaNameAddr = 0x006478F0u;      // FEAT-RL1
constexpr uint32_t kMinigameFlagAddr = 0x00647910u;  // FEAT-RL1
constexpr uint32_t kMainCharAddr = 0x00649910u;      // FEAT-RL1

enum class ReloadState : uint8_t // FEAT-RL1: one value per guest call
{
    Idle = 0,
    CallingVoice = 1,
    CallingFlagTable = 2,
    CallingTagRead = 3,
    CallingContinue = 4
};

PS2Runtime::RecompiledFunction s_origSceneStart = nullptr; // FEAT-RL1
PS2Runtime::RecompiledFunction s_origBriefingStart = nullptr; // FEAT-SEL4
ReloadState s_reloadState = ReloadState::Idle;             // FEAT-RL1
SavedGuestRegs s_savedReloadRegs{};                        // FEAT-RL1
uint32_t s_reloadAreaObj = 0u;                             // FEAT-RL1
uint32_t s_reloadSp = 0u;                                  // FEAT-RL1
uint32_t s_reloadWantMc = 0u;                              // FEAT-RL1
bool s_reloadChangeMc = false;                             // FEAT-RL1
uint32_t s_reloadQueuedObj = 0u;                           // FEAT-RL1
int s_reloadArmedMc = -1;                                  // FEAT-RL1

enum class WhoVoiceState : uint8_t // FEAT-WHO1: bank replacement at scene start, one value per guest call
{
    Idle = 0,
    CallingRemove = 1,
    CallingAdd = 2,
    CallingGirlSamples = 3
};

constexpr uint32_t kBankRemoveFn = 0x0035B9D4u;            // FEAT-WHO1
constexpr uint32_t kBankAddFn = 0x0035B8C4u;               // FEAT-WHO1
constexpr uint32_t kBankMgrPtrAddr = 0x00697D4Cu;          // FEAT-WHO1
constexpr uint32_t kBankAddArgAddr = 0x00697F44u;          // FEAT-WHO1
constexpr uint32_t kBankNameAddr = 0x00714290u;            // FEAT-WHO1: "pcvoice_boy"
constexpr uint32_t kGirlSamplesFlagAddr = 0x00697F8Cu;     // FEAT-WHO1
std::string s_reloadWantSet;                               // FEAT-WHO1: chosen by `who`, not yet queued
std::string s_reloadArmedSet;                              // FEAT-WHO1: applied when the queued scene starts
std::string s_whoChainSet;                                 // FEAT-WHO1: set of the running chain
std::string s_whoRoomSet; // FEAT-SEL1: picked in the character room, bank replaced at the next scene start
WhoVoiceState s_whoState = WhoVoiceState::Idle;            // FEAT-WHO1
// FEAT-SEL4: the scene start the running chain belongs to.
uint32_t s_whoChainEntry = 0u;
PS2Runtime::RecompiledFunction s_whoChainOrig = nullptr;
SavedGuestRegs s_savedWhoRegs{};                           // FEAT-WHO1

void copyZeroPadded32(char (&dst)[32], const std::string &src) // FEAT-DF
{
    std::memset(dst, 0, sizeof(dst));
    const size_t n = (src.size() < 31u) ? src.size() : 31u;
    if (n > 0u)
    {
        std::memcpy(dst, src.data(), n);
    }
}

std::string readGuestCString32(const uint8_t *rdram, uint32_t addr) // FEAT-DF
{
    if (!rdram || addr == 0u || addr + 32u > PS2_RAM_SIZE)
    {
        return {};
    }
    char buf[32]{};
    std::memcpy(buf, rdram + addr, 31u);
    buf[31] = '\0';
    return std::string(buf);
}

std::string readCurrentStageName(const uint8_t *rdram) // DEV-SPAWN1
{
    uint32_t scene = 0u;
    if (rdram && kSceneMgrGlobal + 4u <= PS2_RAM_SIZE)
    {
        std::memcpy(&scene, rdram + kSceneMgrGlobal, sizeof(scene));
    }
    if (rdram && scene != 0u && scene + 4u <= PS2_RAM_SIZE)
    {
        uint32_t vtable = 0u;
        std::memcpy(&vtable, rdram + scene, sizeof(vtable));
        if (vtable == kAreaVtable && scene + 0x50u <= PS2_RAM_SIZE)
        {
            return readGuestCString32(rdram, scene + 0x10u);
        }
    }
    return {};
}

size_t scanLiveMonkeys(const uint8_t *rdram, std::vector<std::string> *outNames) // DEV-SPAWN1
{
    if (outNames)
    {
        outNames->clear();
    }
    if (!rdram)
    {
        return 0u;
    }

    size_t count = 0u;
    for (uint32_t addr = 0u; addr + 0x40u <= PS2_RAM_SIZE; addr += 16u)
    {
        uint32_t vtable = 0u;
        std::memcpy(&vtable, rdram + addr, sizeof(vtable));
        if (vtable != kMonkeyVtable)
        {
            continue;
        }

        char rawName[32]{};
        std::memcpy(rawName, rdram + addr + 0x10u, sizeof(rawName));

        size_t len = 0u;
        bool printable = true;
        while (len < sizeof(rawName) && rawName[len] != '\0')
        {
            const unsigned char c = static_cast<unsigned char>(rawName[len]);
            if (c < 0x20u || c > 0x7Eu)
            {
                printable = false;
                break;
            }
            ++len;
        }
        if (!printable || len == sizeof(rawName) || len < 4u || std::memcmp(rawName, "ape_", 4u) != 0)
        {
            continue;
        }

        ++count;
        if (outNames)
        {
            outNames->emplace_back(rawName, len);
        }
    }
    return count;
}

bool resolveAutoMonkeyName(const uint8_t *rdram, char (&outName)[32]) // DEV-SPAWN1
{
    std::vector<std::string> liveNames;
    scanLiveMonkeys(rdram, &liveNames);

    const std::string stage = readCurrentStageName(rdram);
    std::vector<std::string> &cached = s_stageMonkeyNames[stage];
    for (const std::string &name : liveNames)
    {
        bool found = false;
        for (const std::string &existing : cached)
        {
            if (existing == name)
            {
                found = true;
                break;
            }
        }
        if (!found)
        {
            cached.push_back(name);
        }
    }

    if (cached.empty())
    {
        return false;
    }

    size_t &idx = s_stageMonkeyNextIdx[stage];
    const std::string &chosen = cached[idx % cached.size()];
    idx = (idx + 1u) % cached.size();
    copyZeroPadded32(outName, chosen);
    return true;
}

void saveGuestRegs(SavedGuestRegs &dst, const R5900Context *ctx) // DEV-SPAWN1
{
    std::memcpy(dst.r, ctx->r, sizeof(dst.r));
    dst.hi = ctx->hi;
    dst.lo = ctx->lo;
    dst.hi1 = ctx->hi1;
    dst.lo1 = ctx->lo1;
    dst.sa = ctx->sa;
    std::memcpy(dst.vu0_vf, ctx->vu0_vf, sizeof(dst.vu0_vf));
    std::memcpy(dst.vi, ctx->vi, sizeof(dst.vi));
    dst.vu0_q = ctx->vu0_q;
    dst.vu0_p = ctx->vu0_p;
    dst.vu0_i = ctx->vu0_i;
    dst.vu0_r = ctx->vu0_r;
    dst.vu0_acc = ctx->vu0_acc;
    dst.vu0_status = ctx->vu0_status;
    dst.vu0_mac_flags = ctx->vu0_mac_flags;
    dst.vu0_clip_flags = ctx->vu0_clip_flags;
    dst.vu0_clip_flags2 = ctx->vu0_clip_flags2;
    std::memcpy(dst.vu0_cf, ctx->vu0_cf, sizeof(dst.vu0_cf));
    std::memcpy(dst.cop2_ccr, ctx->cop2_ccr, sizeof(dst.cop2_ccr));
    std::memcpy(dst.f, ctx->f, sizeof(dst.f));
    dst.f_acc = ctx->f_acc;
    dst.fcr31 = ctx->fcr31;
    dst.in_delay_slot = ctx->in_delay_slot;
    dst.branch_pc = ctx->branch_pc;
}

void restoreGuestRegs(R5900Context *ctx, const SavedGuestRegs &src) // DEV-SPAWN1
{
    std::memcpy(ctx->r, src.r, sizeof(ctx->r));
    ctx->hi = src.hi;
    ctx->lo = src.lo;
    ctx->hi1 = src.hi1;
    ctx->lo1 = src.lo1;
    ctx->sa = src.sa;
    std::memcpy(ctx->vu0_vf, src.vu0_vf, sizeof(ctx->vu0_vf));
    std::memcpy(ctx->vi, src.vi, sizeof(ctx->vi));
    ctx->vu0_q = src.vu0_q;
    ctx->vu0_p = src.vu0_p;
    ctx->vu0_i = src.vu0_i;
    ctx->vu0_r = src.vu0_r;
    ctx->vu0_acc = src.vu0_acc;
    ctx->vu0_status = src.vu0_status;
    ctx->vu0_mac_flags = src.vu0_mac_flags;
    ctx->vu0_clip_flags = src.vu0_clip_flags;
    ctx->vu0_clip_flags2 = src.vu0_clip_flags2;
    std::memcpy(ctx->vu0_cf, src.vu0_cf, sizeof(ctx->vu0_cf));
    std::memcpy(ctx->cop2_ccr, src.cop2_ccr, sizeof(ctx->cop2_ccr));
    std::memcpy(ctx->f, src.f, sizeof(ctx->f));
    ctx->f_acc = src.f_acc;
    ctx->fcr31 = src.fcr31;
    ctx->in_delay_slot = src.in_delay_slot;
    ctx->branch_pc = src.branch_pc;
}

bool parseDistanceToken(const std::string &tok, float &outDist) // DEV-SPAWN1
{
    char *endPtr = nullptr;
    const float val = std::strtof(tok.c_str(), &endPtr);
    if (endPtr == tok.c_str() || *endPtr != '\0' || !std::isfinite(val))
    {
        return false;
    }
    outDist = val;
    return true;
}

void handleCountCommand(const uint8_t *rdram) // DEV-SPAWN1
{
    std::vector<std::string> names;
    const size_t n = scanLiveMonkeys(rdram, &names);
    std::string joined;
    for (size_t i = 0u; i < names.size(); ++i)
    {
        if (i > 0u)
        {
            joined.push_back(',');
        }
        joined += names[i];
    }
    if (joined.empty())
    {
        joined = "(none)";
    }
    ps2xSafeLog("[spawn] live monkeys=%zu names=%s\n", n, joined.c_str());
}

uint64_t benchFiletimeToU64(const FILETIME &ft) // DEV-BENCH1
{
    ULARGE_INTEGER u{};
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    return static_cast<uint64_t>(u.QuadPart);
}

uint64_t benchReadThreadCpuTicks() // DEV-BENCH1
{
    FILETIME ct{}, et{}, kt{}, ut{};
    if (!GetThreadTimes(GetCurrentThread(), &ct, &et, &kt, &ut))
    {
        return 0u;
    }
    return benchFiletimeToU64(kt) + benchFiletimeToU64(ut);
}

uint64_t benchReadProcCpuTicks() // DEV-BENCH1
{
    FILETIME ct{}, et{}, kt{}, ut{};
    if (!GetProcessTimes(GetCurrentProcess(), &ct, &et, &kt, &ut))
    {
        return 0u;
    }
    return benchFiletimeToU64(kt) + benchFiletimeToU64(ut);
}

void startBenchMeasure(std::chrono::steady_clock::time_point now) // DEV-BENCH1
{
    s_benchPhase = BenchPhase::Measure;
    s_benchPhaseStart = now;
    s_benchLastFrame = now;
    s_benchFrameMs.clear();
    s_benchStartThreadTicks = benchReadThreadCpuTicks();
    s_benchStartProcTicks = benchReadProcCpuTicks();
}

void handleBenchSave(const uint8_t *rdram) // DEV-BENCH1
{
    if (!rdram || kPlayerPosAddr1 + 12u > PS2_RAM_SIZE)
    {
        ps2xSafeLog("[bench] save failed: missing rdram\n");
        return;
    }
    float pos[3]{};
    std::memcpy(pos, rdram + kPlayerPosAddr1, sizeof(pos));
    float eye[3]{};
    float fwd[3]{};
    if (!ps2xFreeCamGetGameCamera(eye, fwd))
    {
        ps2xSafeLog("[bench] save failed: no camera seen\n");
        return;
    }
    std::error_code ec;
    std::filesystem::create_directories("logs", ec);
    FILE *f = std::fopen("logs/bench_spot.txt", "w");
    if (!f)
    {
        ps2xSafeLog("[bench] save failed: cannot open logs/bench_spot.txt\n");
        return;
    }
    std::fprintf(f, "%.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f\n",
                 pos[0], pos[1], pos[2],
                 eye[0], eye[1], eye[2],
                 fwd[0], fwd[1], fwd[2]);
    std::fclose(f);
    ps2xSafeLog("[bench] saved pos=%.3f,%.3f,%.3f eye=%.3f,%.3f,%.3f fwd=%.3f,%.3f,%.3f\n",
                pos[0], pos[1], pos[2],
                eye[0], eye[1], eye[2],
                fwd[0], fwd[1], fwd[2]);
}

void updateBenchOnGameFrame(const uint8_t *rdram) // DEV-BENCH1
{
    if (s_benchPhase == BenchPhase::Idle)
    {
        return;
    }

    const auto now = std::chrono::steady_clock::now();
    if (s_benchPhase == BenchPhase::WaitSpawns)
    {
        if (!s_spawnPending.load(std::memory_order_acquire) && s_spawnState == SpawnState::Idle)
        {
            if (s_benchWarmupSec > 0.0)
            {
                s_benchPhase = BenchPhase::Warmup;
                s_benchPhaseStart = now;
            }
            else
            {
                startBenchMeasure(now);
            }
        }
        return;
    }

    if (s_benchPhase == BenchPhase::Warmup)
    {
        const double elapsed = std::chrono::duration<double>(now - s_benchPhaseStart).count();
        if (elapsed >= s_benchWarmupSec)
        {
            startBenchMeasure(now);
        }
        return;
    }

    if (s_benchPhase == BenchPhase::Measure)
    {
        const double frameMs = std::chrono::duration<double, std::milli>(now - s_benchLastFrame).count();
        s_benchLastFrame = now;
        s_benchFrameMs.push_back(frameMs);

        const double secs = std::chrono::duration<double>(now - s_benchPhaseStart).count();
        if (secs >= s_benchMeasureSec)
        {
            const uint64_t endThreadTicks = benchReadThreadCpuTicks();
            const uint64_t endProcTicks = benchReadProcCpuTicks();
            const size_t frames = s_benchFrameMs.size();
            const double fps = (secs > 0.0) ? (static_cast<double>(frames) / secs) : 0.0;
            const double gameCpuMs = (frames > 0u && endThreadTicks >= s_benchStartThreadTicks)
                                         ? (static_cast<double>(endThreadTicks - s_benchStartThreadTicks) * 1e-4 / static_cast<double>(frames))
                                         : 0.0;
            const double procCpuMs = (frames > 0u && endProcTicks >= s_benchStartProcTicks)
                                         ? (static_cast<double>(endProcTicks - s_benchStartProcTicks) * 1e-4 / static_cast<double>(frames))
                                         : 0.0;

            double p50 = 0.0;
            double p95 = 0.0;
            double maxMs = 0.0;
            if (!s_benchFrameMs.empty())
            {
                std::sort(s_benchFrameMs.begin(), s_benchFrameMs.end());
                p50 = s_benchFrameMs[((s_benchFrameMs.size() - 1u) * 50u) / 100u];
                p95 = s_benchFrameMs[((s_benchFrameMs.size() - 1u) * 95u) / 100u];
                maxMs = s_benchFrameMs.back();
            }

            const size_t live = scanLiveMonkeys(rdram, nullptr);
            ps2xSafeLog("[bench] monkeys=%d live=%zu frames=%zu secs=%.3f fps=%.2f game_cpu_ms=%.3f proc_cpu_ms=%.3f frame_ms_p50=%.3f p95=%.3f max=%.3f\n",
                        s_benchMonkeys, live, frames, secs, fps, gameCpuMs, procCpuMs, p50, p95, maxMs);

            ps2xFreeCamHoldPose(false, nullptr, nullptr);
            s_benchPhase = BenchPhase::Idle;
            s_benchRunning.store(false, std::memory_order_release);
        }
    }
}

size_t collectMatchingPosAddrs(const uint8_t *rdram, uint32_t *outAddrs, size_t maxAddrs) // DEV-TP1
{
    if (!rdram || maxAddrs == 0u || kPlayerPosAddr1 + 12u > PS2_RAM_SIZE)
    {
        return 0u;
    }
    uint32_t target[3]{};
    std::memcpy(target, rdram + kPlayerPosAddr1, sizeof(target));

    size_t count = 0u;
    for (uint32_t addr = 0u; addr + 12u <= PS2_RAM_SIZE && count < maxAddrs; addr += 4u)
    {
        uint32_t cur[3]{};
        std::memcpy(cur, rdram + addr, sizeof(cur));
        if (cur[0] == target[0] && cur[1] == target[1] && cur[2] == target[2])
        {
            outAddrs[count++] = addr;
        }
    }
    return count;
}

uint32_t findPlayerObject(const uint8_t *rdram, size_t *outMatchCount = nullptr) // DEV-TP2
{
    if (outMatchCount)
    {
        *outMatchCount = 0u;
    }
    if (!rdram || kPlayerPosAddr1 + 12u > PS2_RAM_SIZE)
    {
        return 0u;
    }

    float refPos[3]{};
    std::memcpy(refPos, rdram + kPlayerPosAddr1, sizeof(refPos));
    if (!std::isfinite(refPos[0]) || !std::isfinite(refPos[2]))
    {
        return 0u;
    }

    uint32_t bestAddr = 0u;
    float bestDistSq = 0.0f;
    size_t matchCount = 0u;

    for (uint32_t addr = 0u; addr + 0x19Cu <= PS2_RAM_SIZE; addr += 16u)
    {
        uint32_t vtable = 0u;
        std::memcpy(&vtable, rdram + addr, sizeof(vtable));
        if (vtable != kPlayerVtable)
        {
            continue;
        }

        float objX = 0.0f;
        float objZ = 0.0f;
        std::memcpy(&objX, rdram + addr + 0x40u, sizeof(objX));
        std::memcpy(&objZ, rdram + addr + 0x48u, sizeof(objZ));
        if (!std::isfinite(objX) || !std::isfinite(objZ))
        {
            continue;
        }

        const float dx = objX - refPos[0];
        const float dz = objZ - refPos[2];
        if (std::fabs(dx) <= 1.0f && std::fabs(dz) <= 1.0f)
        {
            const float distSq = dx * dx + dz * dz;
            if (matchCount == 0u || distSq < bestDistSq)
            {
                bestAddr = addr;
                bestDistSq = distSq;
            }
            ++matchCount;
        }
    }

    if (outMatchCount)
    {
        *outMatchCount = matchCount;
    }
    if (matchCount > 1u)
    {
        ps2xSafeLog("[dev] findPlayerObject matched %zu objects (using 0x%08x)\n", matchCount, bestAddr);
    }
    return bestAddr;
}

void writeCapFile(const CapSlot &slot, uint32_t capIdx, const uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime) // DEV-TP1
{
    if (!rdram || !ctx || !runtime) // NATIVE-SKIN1C
    {
        ps2xSafeLog("[dev] cap 0x%08x skipped write (missing rdram/ctx/runtime)\n", slot.pc);
        return;
    }

    const uint8_t *vu0Code = runtime->memory().getVU0Code(); // NATIVE-SKIN1C
    const uint8_t *vu0Data = runtime->memory().getVU0Data(); // NATIVE-SKIN1C
    if (!vu0Code || !vu0Data) // NATIVE-SKIN1C
    {
        ps2xSafeLog("[dev] cap 0x%08x skipped write (missing VU0 memory)\n", slot.pc);
        return;
    }

    char path[128]{};
    std::snprintf(path, sizeof(path), "logs/cap/%08x_%u.bin", slot.pc, capIdx);
    FILE *f = std::fopen(path, "wb");
    if (!f)
    {
        ps2xSafeLog("[dev] cap 0x%08x failed to open %s\n", slot.pc, path);
        return;
    }

    const char magic[8] = {'A', 'E', '3', 'C', 'A', 'P', '2', '\0'}; // NATIVE-SKIN1C
    const uint32_t pc = slot.pc;
    const uint32_t ctxSize = static_cast<uint32_t>(sizeof(R5900Context));
    const uint8_t *scratch = runtime->memory().getScratchpad();
    uint8_t zeroScratch[PS2_SCRATCHPAD_SIZE]{};

    const bool ok = // NATIVE-SKIN1C
        std::fwrite(magic, 1u, sizeof(magic), f) == sizeof(magic) &&
        std::fwrite(&pc, sizeof(pc), 1u, f) == 1u &&
        std::fwrite(&ctxSize, sizeof(ctxSize), 1u, f) == 1u &&
        std::fwrite(ctx, 1u, sizeof(R5900Context), f) == sizeof(R5900Context) &&
        std::fwrite(scratch ? scratch : zeroScratch, 1u, PS2_SCRATCHPAD_SIZE, f) == PS2_SCRATCHPAD_SIZE &&
        std::fwrite(rdram, 1u, PS2_RAM_SIZE, f) == PS2_RAM_SIZE &&
        std::fwrite(vu0Code, 1u, PS2_VU0_CODE_SIZE, f) == PS2_VU0_CODE_SIZE &&
        std::fwrite(vu0Data, 1u, PS2_VU0_DATA_SIZE, f) == PS2_VU0_DATA_SIZE;
    std::fclose(f);
    if (!ok) // NATIVE-SKIN1C
    {
        std::remove(path);
        ps2xSafeLog("[dev] cap 0x%08x failed to write %s\n", slot.pc, path);
    }
}

bool capReadU32(const uint8_t *rdram, uint32_t addr, uint32_t &out) // NATIVE-DRAW1E
{
    const uint32_t p = addr & 0x1FFFFFFFu;
    if (!rdram || p == 0u || p + 4u > PS2_RAM_SIZE)
    {
        return false;
    }
    std::memcpy(&out, rdram + p, sizeof(out));
    return true;
}

bool capMatchesFilter(const CapSlot &slot, const uint8_t *rdram, const R5900Context *ctx, std::string &outTypes) // NATIVE-DRAW1E
{
    outTypes.clear();
    if (slot.filter == CapFilter::None)
    {
        return true;
    }
    if (slot.pc != 0x003BBB50u || !rdram || !ctx)
    {
        return false;
    }

    const uint32_t matDesc = GPR_U32(ctx, 5);
    if ((matDesc & 0x1FFFFFFFu) == 0u)
    {
        return false;
    }
    uint32_t sub = 0u;
    if (!capReadU32(rdram, matDesc + 8u, sub))
    {
        return false;
    }
    uint32_t rawN = 0u;
    uint32_t items = 0u;
    if (!capReadU32(rdram, sub + 4u, rawN) || !capReadU32(rdram, sub + 8u, items))
    {
        return false;
    }
    uint32_t n = rawN & 0x00FFFFFFu;
    if (n > 256u)
    {
        n = 256u;
    }

    bool matched = false;
    bool hasMorph = false;
    bool hasUv = false;
    for (uint32_t i = 0u; i < n; ++i)
    {
        const uint32_t item = items + (i << 4);
        if (slot.filter == CapFilter::Blend)
        {
            uint32_t itemMat = 0u;
            uint32_t bdIdx = 0u;
            if (!capReadU32(rdram, item, itemMat) || !capReadU32(rdram, itemMat + 0x24u, bdIdx))
            {
                continue;
            }
            if (bdIdx == 1u || (bdIdx >= 3u && bdIdx <= 15u) || (bdIdx >= 19u && bdIdx <= 35u))
            {
                if (!outTypes.empty())
                {
                    outTypes.push_back(',');
                }
                outTypes += std::to_string(bdIdx);
                matched = true;
            }
        }
        else if (slot.filter == CapFilter::Uv)
        {
            uint32_t s0 = 0u;
            if (!capReadU32(rdram, item + 8u, s0))
            {
                continue;
            }
            uint32_t w0 = 0u;
            uint32_t w10 = 0u;
            if (capReadU32(rdram, s0, w0) && w0 != 0u)
            {
                hasMorph = true;
                matched = true;
            }
            if (capReadU32(rdram, s0 + 0x10u, w10) && w10 != 0u)
            {
                hasUv = true;
                matched = true;
            }
        }
    }

    if (slot.filter == CapFilter::Uv && matched)
    {
        if (hasMorph && hasUv)
        {
            outTypes = "morph,uv";
        }
        else if (hasMorph)
        {
            outTypes = "morph";
        }
        else
        {
            outTypes = "uv";
        }
    }
    return matched;
}

void capThunkImpl(size_t slotIdx, uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) // DEV-TP1
{
    CapSlot &slot = s_capSlots[slotIdx];
    const PS2Runtime::RecompiledFunction orig = slot.orig;
    if (slot.active && t_isGameThread && ctx && ctx->pc == slot.pc && rdram && runtime)
    {
        std::string matchTypes;
        if (capMatchesFilter(slot, rdram, ctx, matchTypes))
        {
            const uint32_t stride = (slot.filter != CapFilter::None) ? 1u : 37u; // NATIVE-DRAW1E
            const uint32_t callIdx = slot.calls++;
            if (callIdx >= slot.skip && ((callIdx - slot.skip) % stride) == 0u && slot.captured < slot.count)
            {
                const uint32_t k = slot.captured++;
                writeCapFile(slot, k, rdram, ctx, runtime);
                if (slot.filter != CapFilter::None)
                {
                    ps2xSafeLog("[dev] cap 0x%08x #%u filter=%s types=[%s]\n",
                                slot.pc, k, capFilterName(slot.filter), matchTypes.c_str());
                }
                if (slot.captured >= slot.count)
                {
                    slot.active = false;
                    runtime->replaceFunction(slot.pc, orig);
                    ps2xSafeLog("[dev] cap 0x%08x done\n", slot.pc);
                }
            }
        }
    }
    if (orig)
    {
        orig(rdram, ctx, runtime);
    }
}

template <size_t I>
void capThunk(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) // DEV-TP1
{
    capThunkImpl(I, rdram, ctx, runtime);
}

constexpr PS2Runtime::RecompiledFunction kCapThunks[kMaxCapSlots] = { // DEV-TP1
    &capThunk<0>, &capThunk<1>, &capThunk<2>, &capThunk<3>,
    &capThunk<4>, &capThunk<5>, &capThunk<6>, &capThunk<7>,
};

void handleWhereCommand(const uint8_t *rdram) // FEAT-DF // DEV-TP1
{
    uint32_t scene = 0u;
    uint32_t vtable = 0u;
    std::string stage;
    std::string spawn;

    if (rdram && kSceneMgrGlobal + 4u <= PS2_RAM_SIZE)
    {
        std::memcpy(&scene, rdram + kSceneMgrGlobal, sizeof(scene));
    }
    if (rdram && scene != 0u && scene + 4u <= PS2_RAM_SIZE)
    {
        std::memcpy(&vtable, rdram + scene, sizeof(vtable));
        if (vtable == kAreaVtable && scene + 0x50u <= PS2_RAM_SIZE)
        {
            stage = readGuestCString32(rdram, scene + 0x10u);
            spawn = readGuestCString32(rdram, scene + 0x30u);
        }
    }

    ps2xSafeLog("[dev] where scene=0x%08x vtable=0x%08x stage='%s' spawn='%s'\n",
                scene, vtable, stage.c_str(), spawn.c_str());

    if (rdram && kPlayerPosAddr1 + 12u <= PS2_RAM_SIZE) // DEV-TP1
    {
        float pos[3]{};
        std::memcpy(pos, rdram + kPlayerPosAddr1, sizeof(pos));
        uint32_t addrs[kMaxWhereAddrs]{};
        const size_t n = collectMatchingPosAddrs(rdram, addrs, kMaxWhereAddrs);
        char buf[256]{};
        size_t off = 0u;
        for (size_t i = 0u; i < n && off + 16u < sizeof(buf); ++i)
        {
            const int written = std::snprintf(buf + off, sizeof(buf) - off, i ? " 0x%08x" : "0x%08x", addrs[i]);
            if (written > 0)
            {
                off += static_cast<size_t>(written);
            }
        }
        ps2xSafeLog("[dev] where pos=%.4f %.4f %.4f addrs=[%s]\n", pos[0], pos[1], pos[2], buf);

        size_t matchCount = 0u; // DEV-TP2
        const uint32_t playerObj = findPlayerObject(rdram, &matchCount); // DEV-TP2
        if (playerObj != 0u && playerObj + 0x4Cu <= PS2_RAM_SIZE)
        {
            float feet[3]{};
            std::memcpy(feet, rdram + playerObj + 0x40u, sizeof(feet));
            ps2xSafeLog("[dev] where player obj=0x%08x feet=%.4f %.4f %.4f matches=%zu\n",
                        playerObj, feet[0], feet[1], feet[2], matchCount);
        }
        else
        {
            ps2xSafeLog("[dev] where player obj=0x00000000 feet=0.0000 0.0000 0.0000 matches=%zu\n",
                        matchCount);
        }
    }
}

void executeCommandLine(PS2Runtime &rt, const std::string &rawLine) // FEAT-DF
{
    const size_t first = rawLine.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
    {
        return;
    }
    const size_t last = rawLine.find_last_not_of(" \t\r\n");
    const std::string line = rawLine.substr(first, last - first + 1u);

    ps2xSafeLog("[dev] cmd '%s'\n", line.c_str());

    std::istringstream iss(line);
    std::string cmd;
    iss >> cmd;

    if (cmd == "warp")
    {
        std::string stage;
        std::string spawn;
        if (!(iss >> stage))
        {
            ps2xSafeLog("[dev] unknown\n");
            return;
        }
        iss >> spawn; // optional; empty string if omitted

        {
            std::lock_guard<std::mutex> lock(s_warpMutex);
            copyZeroPadded32(s_pendingWarp.stage, stage);
            copyZeroPadded32(s_pendingWarp.spawn, spawn);
            s_pendingWarp.active = true;
            s_warpPending.store(true, std::memory_order_release);
        }
        return;
    }

    if (cmd == "who") // FEAT-WHO1
    {
        std::string arg;
        if (!(iss >> arg) || !ps2xRequestWho(arg.c_str()))
        {
            ps2xSafeLog("[dev] unknown\n");
        }
        return;
    }

    if (cmd == "reload") // FEAT-RL1
    {
        ReloadChoice choice = ReloadChoice::Keep;
        std::string arg;
        if (iss >> arg)
        {
            if (arg == "boy")
            {
                choice = ReloadChoice::Boy;
            }
            else if (arg == "girl")
            {
                choice = ReloadChoice::Girl;
            }
            else if (arg == "swap")
            {
                choice = ReloadChoice::Swap;
            }
            else
            {
                ps2xSafeLog("[dev] unknown\n");
                return;
            }
        }

        {
            std::lock_guard<std::mutex> lock(s_reloadMutex);
            s_pendingReload = choice;
            s_pendingWho = kWhoNone; // FEAT-WHO1
            s_reloadPending.store(true, std::memory_order_release);
        }
        return;
    }

    if (cmd == "mc")
    {
        std::string choice;
        if (iss >> choice)
        {
            if (choice == "boy")
            {
                g_mcPendingChoice.store(0, std::memory_order_relaxed);
                return;
            }
            if (choice == "girl")
            {
                g_mcPendingChoice.store(1, std::memory_order_relaxed);
                return;
            }
        }
        ps2xSafeLog("[dev] unknown\n");
        return;
    }

    if (cmd == "where")
    {
        s_wherePending.store(true, std::memory_order_release); // DEV-TP1
        return;
    }

    if (cmd == "tp") // DEV-TP1
    {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        if (!(iss >> x >> y >> z))
        {
            ps2xSafeLog("[dev] unknown\n");
            return;
        }
        {
            std::lock_guard<std::mutex> lock(s_tpMutex);
            s_pendingTp.pos[0] = x;
            s_pendingTp.pos[1] = y;
            s_pendingTp.pos[2] = z;
            s_pendingTp.active = true;
            s_tpPending.store(true, std::memory_order_release);
        }
        return;
    }

    if (cmd == "cap") // DEV-TP1
    {
        std::string pcTok;
        if (!(iss >> pcTok))
        {
            ps2xSafeLog("[dev] unknown\n");
            return;
        }
        char *endPtr = nullptr;
        const uint32_t pc = static_cast<uint32_t>(std::strtoul(pcTok.c_str(), &endPtr, 16));
        if (endPtr == pcTok.c_str() || pc == 0u || (pc & 3u) != 0u)
        {
            ps2xSafeLog("[dev] unknown\n");
            return;
        }
        uint32_t skip = 200u;
        uint32_t count = 4u;
        CapFilter filter = CapFilter::None; // NATIVE-DRAW1E
        if (iss >> skip)
        {
            if (iss >> count)
            {
                std::string filterTok;
                if (iss >> filterTok)
                {
                    if (filterTok == "blend")
                    {
                        filter = CapFilter::Blend;
                    }
                    else if (filterTok == "uv")
                    {
                        filter = CapFilter::Uv;
                    }
                    else
                    {
                        ps2xSafeLog("[dev] unknown\n");
                        return;
                    }
                }
            }
            else
            {
                count = 4u;
            }
        }
        if (count == 0u)
        {
            count = 1u;
        }
        {
            std::lock_guard<std::mutex> lock(s_capMutex);
            s_pendingCaps.push_back(PendingCap{pc, skip, count, filter});
            s_capPending.store(true, std::memory_order_release);
        }
        return;
    }

    if (cmd == "rec") // DEV-REC1
    {
        if (!g_callRecEnabled)
        {
            ps2xSafeLog("[rec] needs PS2X_CALLREC=1\n");
            return;
        }
        std::string sub;
        if (!(iss >> sub))
        {
            ps2xSafeLog("[dev] unknown\n");
            return;
        }
        if (sub == "start")
        {
            ps2xCallRecRequestStart();
            return;
        }
        if (sub == "stop")
        {
            std::string rawName;
            iss >> rawName;
            std::string cleanName;
            cleanName.reserve(40u);
            for (char c : rawName)
            {
                if ((c >= 'A' && c <= 'Z') ||
                    (c >= 'a' && c <= 'z') ||
                    (c >= '0' && c <= '9') ||
                    c == '_' || c == '-')
                {
                    cleanName.push_back(c);
                    if (cleanName.size() >= 40u)
                    {
                        break;
                    }
                }
            }
            if (cleanName.empty())
            {
                cleanName = "rec";
            }
            ps2xCallRecRequestStop(cleanName);
            return;
        }
        ps2xSafeLog("[dev] unknown\n");
        return;
    }

    if (cmd == "count") // DEV-SPAWN1
    {
        s_countPending.store(true, std::memory_order_release);
        return;
    }

    if (cmd == "pose") // NATIVE-POSE1
    {
        std::string arg;
        if (iss >> arg)
        {
            if (arg == "on")
            {
                g_nativePose = true;
                ps2xSafeLog("[pose] native=1\n");
                return;
            }
            if (arg == "off")
            {
                g_nativePose = false;
                ps2xSafeLog("[pose] native=0\n");
                return;
            }
        }
        ps2xSafeLog("[dev] unknown\n");
        return;
    }

    if (cmd == "skin") // NATIVE-SKIN1
    {
        std::string arg;
        if (iss >> arg)
        {
            if (arg == "on")
            {
                g_nativeSkin = true;
                ps2xSafeLog("[skin] native=1\n");
                return;
            }
            if (arg == "off")
            {
                g_nativeSkin = false;
                ps2xSafeLog("[skin] native=0\n");
                return;
            }
        }
        ps2xSafeLog("[dev] unknown\n");
        return;
    }

    if (cmd == "draw") // NATIVE-DRAW1
    {
        std::string arg;
        if (iss >> arg)
        {
            if (arg == "on")
            {
                g_nativeDraw = true;
                ps2xSafeLog("[draw] native=1\n");
                return;
            }
            if (arg == "off")
            {
                g_nativeDraw = false;
                ps2xSafeLog("[draw] native=0\n");
                return;
            }
        }
        ps2xSafeLog("[dev] unknown\n");
        return;
    }

    if (cmd == "spawn") // DEV-SPAWN1
    {
        std::string kind;
        if (!(iss >> kind) || (kind != "monkey" && kind != "enemy"))
        {
            ps2xSafeLog("[dev] unknown\n");
            return;
        }

        const bool isMonkey = (kind == "monkey");
        std::string name;
        float distance = kDefaultSpawnDistance;

        std::string arg1;
        if (iss >> arg1)
        {
            if (arg1 != "-")
            {
                name = arg1;
            }
            std::string arg2;
            if (iss >> arg2)
            {
                if (!parseDistanceToken(arg2, distance))
                {
                    ps2xSafeLog("[dev] unknown\n");
                    return;
                }
            }
        }

        if (!isMonkey && name.empty())
        {
            name = kDefaultEnemyType;
        }

        PendingSpawn req;
        req.isMonkey = isMonkey;
        req.autoName = (isMonkey && name.empty());
        if (!req.autoName)
        {
            copyZeroPadded32(req.name, name);
        }
        req.distance = distance;

        {
            std::lock_guard<std::mutex> lock(s_spawnMutex);
            s_spawnQueue.push_back(req);
            s_spawnPending.store(true, std::memory_order_release);
        }
        return;
    }

    if (cmd == "bench") // DEV-BENCH1
    {
        std::vector<std::string> tokens;
        std::string tok;
        while (iss >> tok)
        {
            tokens.push_back(tok);
        }

        if (tokens.size() == 1u && tokens[0] == "save")
        {
            s_benchSavePending.store(true, std::memory_order_release);
            return;
        }

        if (s_benchRunning.load(std::memory_order_acquire) || s_benchStartPending.load(std::memory_order_acquire))
        {
            ps2xSafeLog("[bench] busy\n");
            return;
        }

        int monkeys = 30;
        double seconds = 10.0;
        double warmup = 5.0;
        size_t posIdx = 0u;
        for (const std::string &t : tokens)
        {
            const size_t eq = t.find('=');
            if (eq != std::string::npos)
            {
                const std::string k = t.substr(0u, eq);
                const std::string v = t.substr(eq + 1u);
                char *endPtr = nullptr;
                if (k == "monkeys")
                {
                    monkeys = static_cast<int>(std::strtol(v.c_str(), &endPtr, 10));
                    if (endPtr == v.c_str() || *endPtr != '\0')
                    {
                        ps2xSafeLog("[dev] unknown\n");
                        return;
                    }
                }
                else if (k == "seconds")
                {
                    seconds = std::strtod(v.c_str(), &endPtr);
                    if (endPtr == v.c_str() || *endPtr != '\0')
                    {
                        ps2xSafeLog("[dev] unknown\n");
                        return;
                    }
                }
                else if (k == "warmup")
                {
                    warmup = std::strtod(v.c_str(), &endPtr);
                    if (endPtr == v.c_str() || *endPtr != '\0')
                    {
                        ps2xSafeLog("[dev] unknown\n");
                        return;
                    }
                }
                else
                {
                    ps2xSafeLog("[dev] unknown\n");
                    return;
                }
            }
            else
            {
                char *endPtr = nullptr;
                if (posIdx == 0u)
                {
                    monkeys = static_cast<int>(std::strtol(t.c_str(), &endPtr, 10));
                }
                else if (posIdx == 1u)
                {
                    seconds = std::strtod(t.c_str(), &endPtr);
                }
                else if (posIdx == 2u)
                {
                    warmup = std::strtod(t.c_str(), &endPtr);
                }
                else
                {
                    ps2xSafeLog("[dev] unknown\n");
                    return;
                }
                if (endPtr == t.c_str() || *endPtr != '\0')
                {
                    ps2xSafeLog("[dev] unknown\n");
                    return;
                }
                ++posIdx;
            }
        }

        if (monkeys < 0 || !std::isfinite(seconds) || seconds <= 0.0 || !std::isfinite(warmup) || warmup < 0.0)
        {
            ps2xSafeLog("[dev] unknown\n");
            return;
        }

        FILE *f = std::fopen("logs/bench_spot.txt", "r");
        if (!f)
        {
            ps2xSafeLog("[bench] failed: missing logs/bench_spot.txt\n");
            return;
        }
        float pos[3]{};
        float eye[3]{};
        float fwd[3]{};
        const int readN = std::fscanf(f, "%f %f %f %f %f %f %f %f %f",
                                      &pos[0], &pos[1], &pos[2],
                                      &eye[0], &eye[1], &eye[2],
                                      &fwd[0], &fwd[1], &fwd[2]);
        std::fclose(f);
        if (readN != 9 ||
            !std::isfinite(pos[0]) || !std::isfinite(pos[1]) || !std::isfinite(pos[2]) ||
            !std::isfinite(eye[0]) || !std::isfinite(eye[1]) || !std::isfinite(eye[2]) ||
            !std::isfinite(fwd[0]) || !std::isfinite(fwd[1]) || !std::isfinite(fwd[2]))
        {
            ps2xSafeLog("[bench] failed: invalid logs/bench_spot.txt\n");
            return;
        }

        {
            std::lock_guard<std::mutex> lock(s_benchMutex);
            s_pendingBench.monkeys = monkeys;
            s_pendingBench.seconds = seconds;
            s_pendingBench.warmup = warmup;
            std::memcpy(s_pendingBench.pos, pos, sizeof(pos));
            std::memcpy(s_pendingBench.eye, eye, sizeof(eye));
            std::memcpy(s_pendingBench.fwd, fwd, sizeof(fwd));
            s_benchStartPending.store(true, std::memory_order_release);
        }
        return;
    }

    ps2xSafeLog("[dev] unknown\n");
}

void commandThreadLoop(PS2Runtime *rt) // FEAT-DF
{
    const char *envPath = std::getenv("PS2X_DEV_CMD");
    if (!envPath || envPath[0] == '\0') // FIX-DC1
    {
        std::error_code ec;
        if (std::filesystem::exists("logs\\dev_cmd.txt", ec) && !ec)
        {
            ps2xSafeLog("[dev] command file disabled (set PS2X_DEV_CMD to enable)\n");
        }
        return;
    }
    const std::string cmdPath(envPath); // FIX-DC1
    uint64_t offset = 0u;

    while (!rt->isStopRequested())
    {
        std::error_code ec;
        if (!std::filesystem::exists(cmdPath, ec) || ec)
        {
            offset = 0u;
        }
        else
        {
            const uint64_t fileSize = std::filesystem::file_size(cmdPath, ec);
            if (!ec)
            {
                if (fileSize < offset)
                {
                    offset = 0u;
                }
                if (fileSize > offset)
                {
                    FILE *f = std::fopen(cmdPath.c_str(), "rb");
                    if (f)
                    {
                        if (std::fseek(f, static_cast<long>(offset), SEEK_SET) == 0)
                        {
                            const size_t toRead = static_cast<size_t>(fileSize - offset);
                            std::string chunk(toRead, '\0');
                            const size_t nRead = std::fread(&chunk[0], 1u, toRead, f);
                            chunk.resize(nRead);
                            offset += static_cast<uint64_t>(nRead);

                            std::istringstream lines(chunk);
                            std::string line;
                            while (std::getline(lines, line))
                            {
                                executeCommandLine(*rt, line);
                            }
                        }
                        std::fclose(f);
                    }
                }
            }
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
}

void processPerFrameDevCommands(uint8_t *rdram, PS2Runtime *runtime) // DEV-TP1
{
    t_isGameThread = true;

    if (s_wherePending.exchange(false, std::memory_order_acq_rel))
    {
        handleWhereCommand(rdram);
    }

    if (g_nativePose) // NATIVE-POSE1
    {
        static auto s_lastPoseLog = std::chrono::steady_clock::now();
        const auto now = std::chrono::steady_clock::now();
        if (now - s_lastPoseLog >= std::chrono::seconds(5))
        {
            s_lastPoseLog = now;
            const uint64_t calls = g_nativePoseCalls.exchange(0u, std::memory_order_relaxed);
            const uint64_t channels = g_nativePoseChannels.exchange(0u, std::memory_order_relaxed);
            const uint64_t trig = g_nativePoseTrig.exchange(0u, std::memory_order_relaxed);
            ps2xSafeLog("[pose] calls=%llu channels=%llu trig=%llu\n",
                        static_cast<unsigned long long>(calls),
                        static_cast<unsigned long long>(channels),
                        static_cast<unsigned long long>(trig));
        }
    }

    if (g_nativeSkin) // NATIVE-SKIN1
    {
        static auto s_lastSkinLog = std::chrono::steady_clock::now();
        const auto now = std::chrono::steady_clock::now();
        if (now - s_lastSkinLog >= std::chrono::seconds(5))
        {
            s_lastSkinLog = now;
            const uint64_t blocks = g_nativeSkinBlocks.exchange(0u, std::memory_order_relaxed);
            const uint64_t verts = g_nativeSkinVerts.exchange(0u, std::memory_order_relaxed);
            const uint64_t pairs = g_nativeSkinPairs.exchange(0u, std::memory_order_relaxed);
            const uint64_t maxVerts = g_nativeSkinMaxVerts.exchange(0u, std::memory_order_relaxed);
            const uint32_t irqFallback = g_nativeSkinIrqFallback.exchange(0u, std::memory_order_relaxed); // NATIVE-SKIN1B
            ps2xSafeLog("[skin] blocks=%llu verts=%llu pairs=%llu maxVerts=%llu irqFallback=%u\n",
                        static_cast<unsigned long long>(blocks),
                        static_cast<unsigned long long>(verts),
                        static_cast<unsigned long long>(pairs),
                        static_cast<unsigned long long>(maxVerts),
                        static_cast<unsigned>(irqFallback));
        }
    }

    if (g_nativeDraw) // NATIVE-DRAW1
    {
        static auto s_lastDrawLog = std::chrono::steady_clock::now();
        const auto now = std::chrono::steady_clock::now();
        if (now - s_lastDrawLog >= std::chrono::seconds(5))
        {
            s_lastDrawLog = now;
            const uint64_t calls = g_nativeDrawCalls.exchange(0u, std::memory_order_relaxed);
            const uint64_t native = g_nativeDrawNative.exchange(0u, std::memory_order_relaxed);
            const uint64_t fallback = g_nativeDrawFallback.exchange(0u, std::memory_order_relaxed);
            uint64_t counts[5]{};
            size_t order[5] = {0u, 1u, 2u, 3u, 4u};
            for (size_t i = 0u; i < 5u; ++i)
            {
                counts[i] = g_nativeDrawFallbackReasons[i].exchange(0u, std::memory_order_relaxed);
            }
            for (size_t i = 0u; i < 3u; ++i)
            {
                size_t best = i;
                for (size_t j = i + 1u; j < 5u; ++j)
                {
                    if (counts[order[j]] > counts[order[best]])
                    {
                        best = j;
                    }
                }
                if (best != i)
                {
                    const size_t tmp = order[i];
                    order[i] = order[best];
                    order[best] = tmp;
                }
            }
            ps2xSafeLog("[draw] calls=%llu native=%llu fallback=%llu top=(%s:%llu, %s:%llu, %s:%llu)\n",
                        static_cast<unsigned long long>(calls),
                        static_cast<unsigned long long>(native),
                        static_cast<unsigned long long>(fallback),
                        kNativeDrawFallbackNames[order[0]], static_cast<unsigned long long>(counts[order[0]]),
                        kNativeDrawFallbackNames[order[1]], static_cast<unsigned long long>(counts[order[1]]),
                        kNativeDrawFallbackNames[order[2]], static_cast<unsigned long long>(counts[order[2]]));
        }
    }

    if (s_countPending.exchange(false, std::memory_order_acq_rel)) // DEV-SPAWN1
    {
        handleCountCommand(rdram);
    }

    if (s_benchSavePending.exchange(false, std::memory_order_acq_rel) && rdram) // DEV-BENCH1
    {
        handleBenchSave(rdram);
    }

    if (s_benchStartPending.exchange(false, std::memory_order_acq_rel)) // DEV-BENCH1
    {
        PendingBench req;
        {
            std::lock_guard<std::mutex> lock(s_benchMutex);
            req = s_pendingBench;
        }
        s_benchRunning.store(true, std::memory_order_release);
        s_benchMonkeys = req.monkeys;
        s_benchMeasureSec = req.seconds;
        s_benchWarmupSec = req.warmup;
        s_benchFrameMs.clear();
        s_benchFrameMs.reserve(static_cast<size_t>(req.seconds * 120.0) + 256u);

        {
            std::lock_guard<std::mutex> lock(s_tpMutex);
            std::memcpy(s_pendingTp.pos, req.pos, sizeof(req.pos));
            s_pendingTp.active = true;
            s_tpPending.store(true, std::memory_order_release);
        }
        ps2xFreeCamHoldPose(true, req.eye, req.fwd);

        s_spawnSeq = 0u;
        if (req.monkeys > 0)
        {
            PendingSpawn spawnReq;
            spawnReq.isMonkey = true;
            spawnReq.autoName = true;
            spawnReq.distance = kDefaultSpawnDistance;
            std::lock_guard<std::mutex> lock(s_spawnMutex);
            for (int i = 0; i < req.monkeys; ++i)
            {
                s_spawnQueue.push_back(spawnReq);
            }
            s_spawnPending.store(true, std::memory_order_release);
        }
        s_benchPhase = BenchPhase::WaitSpawns;
    }

    if (s_tpPending.load(std::memory_order_acquire))
    {
        bool startTp = false;
        float pos[3]{};
        {
            std::lock_guard<std::mutex> lock(s_tpMutex);
            if (s_pendingTp.active)
            {
                std::memcpy(pos, s_pendingTp.pos, sizeof(pos));
                s_pendingTp.active = false;
                startTp = true;
            }
            s_tpPending.store(false, std::memory_order_release);
        }

        if (startTp && rdram) // DEV-TP2
        {
            const uint32_t playerObj = findPlayerObject(rdram);
            if (playerObj == 0u)
            {
                s_tpPlayerObj = 0u;
                s_tpWriteFramesLeft = 0;
                s_tpCheckFramesLeft = 0;
                ps2xSafeLog("[dev] tp failed: no player object\n");
            }
            else
            {
                s_tpPlayerObj = playerObj;
                std::memcpy(s_tpTargetPos, pos, sizeof(pos));
                ps2xSafeLog("[dev] tp obj=0x%08x feet=%.4f %.4f %.4f\n",
                            s_tpPlayerObj, s_tpTargetPos[0], s_tpTargetPos[1], s_tpTargetPos[2]);
                s_tpWriteFramesLeft = 6;
                s_tpCheckFramesLeft = 0;
            }
        }
    }

    if (s_tpWriteFramesLeft > 0 && rdram) // DEV-TP2
    {
        if (s_tpPlayerObj != 0u && s_tpPlayerObj + 0x19Cu <= PS2_RAM_SIZE)
        {
            constexpr uint32_t kPlayerFeetOffsets[] = {0x40u, 0x170u, 0x180u, 0x190u};
            for (const uint32_t offset : kPlayerFeetOffsets)
            {
                std::memcpy(rdram + s_tpPlayerObj + offset, s_tpTargetPos, sizeof(s_tpTargetPos));
            }
        }

        const float lookAtPos[3] = {
            s_tpTargetPos[0],
            s_tpTargetPos[1] + kPlayerLookAtYOffset,
            s_tpTargetPos[2],
        };
        if (kPlayerPosAddr1 + 12u <= PS2_RAM_SIZE)
        {
            std::memcpy(rdram + kPlayerPosAddr1, lookAtPos, sizeof(lookAtPos));
        }
        if (kPlayerPosAddr2 + 12u <= PS2_RAM_SIZE)
        {
            std::memcpy(rdram + kPlayerPosAddr2, lookAtPos, sizeof(lookAtPos));
        }

        --s_tpWriteFramesLeft;
        if (s_tpWriteFramesLeft == 0)
        {
            ps2xSafeLog("[dev] tp done\n");
            s_tpCheckFramesLeft = 60;
        }
    }
    else if (s_tpCheckFramesLeft > 0 && rdram) // DEV-TP2
    {
        --s_tpCheckFramesLeft;
        if (s_tpCheckFramesLeft == 0 && s_tpPlayerObj != 0u && s_tpPlayerObj + 0x4Cu <= PS2_RAM_SIZE)
        {
            uint32_t vtable = 0u;
            std::memcpy(&vtable, rdram + s_tpPlayerObj, sizeof(vtable));
            if (vtable == kPlayerVtable)
            {
                float feet[3]{};
                std::memcpy(feet, rdram + s_tpPlayerObj + 0x40u, sizeof(feet));
                ps2xSafeLog("[dev] tp check obj=0x%08x feet=%.4f %.4f %.4f\n",
                            s_tpPlayerObj, feet[0], feet[1], feet[2]);
            }
        }
    }

    if (s_capPending.load(std::memory_order_acquire) && runtime)
    {
        std::vector<PendingCap> pending;
        {
            std::lock_guard<std::mutex> lock(s_capMutex);
            pending.swap(s_pendingCaps);
            s_capPending.store(false, std::memory_order_release);
        }

        if (!pending.empty())
        {
            std::error_code ec;
            std::filesystem::create_directories("logs/cap", ec);
        }

        for (const PendingCap &req : pending)
        {
            size_t slotIdx = kMaxCapSlots;
            for (size_t i = 0u; i < kMaxCapSlots; ++i)
            {
                if (s_capSlots[i].active && s_capSlots[i].pc == req.pc)
                {
                    slotIdx = i;
                    break;
                }
                if (!s_capSlots[i].active && slotIdx == kMaxCapSlots)
                {
                    slotIdx = i;
                }
            }
            if (slotIdx >= kMaxCapSlots)
            {
                ps2xSafeLog("[dev] cap 0x%08x failed: max 8 armed\n", req.pc);
                continue;
            }

            PS2Runtime::RecompiledFunction orig = s_capSlots[slotIdx].active
                                                      ? s_capSlots[slotIdx].orig
                                                      : runtime->lookupFunction(req.pc);
            if (!orig)
            {
                ps2xSafeLog("[dev] cap 0x%08x failed: not in table\n", req.pc);
                continue;
            }

            s_capSlots[slotIdx].active = true;
            s_capSlots[slotIdx].pc = req.pc;
            s_capSlots[slotIdx].skip = req.skip;
            s_capSlots[slotIdx].count = req.count;
            s_capSlots[slotIdx].filter = req.filter; // NATIVE-DRAW1E
            s_capSlots[slotIdx].calls = 0u;
            s_capSlots[slotIdx].captured = 0u;
            s_capSlots[slotIdx].orig = orig;
            runtime->replaceFunction(req.pc, kCapThunks[slotIdx]);
            ps2xSafeLog("[dev] cap 0x%08x armed skip=%u count=%u filter=%s\n",
                        req.pc, req.skip, req.count, capFilterName(req.filter));
        }
    }
}

void logReloadStatus(const char *prefix, uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) // FEAT-RL1
{
    const uint32_t w4 = READ32(kMainCharAddr + 0x04u);
    const uint32_t w8 = READ32(kMainCharAddr + 0x08u);
    const uint32_t wC = READ32(kMainCharAddr + 0x0Cu);
    const uint32_t w10 = READ32(kMainCharAddr + 0x10u);
    const uint32_t w14 = READ32(kMainCharAddr + 0x14u);
    float f10 = 0.0f;
    float f14 = 0.0f;
    std::memcpy(&f10, &w10, sizeof(f10));
    std::memcpy(&f14, &w14, sizeof(f14));
    ps2xSafeLog("%s status=%08x %08x %08x %08x %08x f10=%.3f f14=%.3f\n",
                prefix, w4, w8, wC, w10, w14, f10, f14);
}

void readGuestName32(char (&dst)[32], uint32_t addr, uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) // FEAT-RL1
{
    std::memset(dst, 0, sizeof(dst));
    for (uint32_t i = 0u; i < 31u; ++i)
    {
        dst[i] = static_cast<char>(READ8(addr + i));
        if (dst[i] == '\0')
        {
            break;
        }
    }
}

// FEAT-RL1: start (state Idle) or resume (any other state) of the reload call chain.
void devConsoleRunReload(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (s_reloadState == ReloadState::Idle)
    {
        ReloadChoice choice = ReloadChoice::Keep;
        int who = kWhoNone; // FEAT-WHO1
        {
            std::lock_guard<std::mutex> lock(s_reloadMutex);
            choice = s_pendingReload;
            who = s_pendingWho; // FEAT-WHO1
            s_reloadPending.store(false, std::memory_order_release);
        }

        const uint32_t area = GPR_U32(ctx, 4);
        char areaName[32]{};
        readGuestName32(areaName, kAreaNameAddr, rdram, ctx, runtime);
        const uint32_t mc = READ32(kMainCharAddr);

        const char *reason = nullptr;
        if (READ32(area) != kAreaVtable)
        {
            reason = "not an area object";
        }
        else if (READ32(area + 0x68u) != 0u)
        {
            reason = "scene change already queued";
        }
        else if (READ8(area + 0x70u) != 0u)
        {
            reason = "area restart in progress";
        }
        else if (READ8(kMinigameFlagAddr) != 0u)
        {
            reason = "in minigame";
        }
        else if (areaName[0] == '\0')
        {
            reason = "empty area name";
        }
        else if (mc > 1u)
        {
            reason = "bad character word";
        }

        if (reason)
        {
            ps2xSafeLog("[reload] rejected: %s\n", reason);
            s_origAreaUpdate(rdram, ctx, runtime);
            return;
        }

        uint32_t want = mc;
        if (choice == ReloadChoice::Boy)
        {
            want = 0u;
        }
        else if (choice == ReloadChoice::Girl)
        {
            want = 1u;
        }
        else if (choice == ReloadChoice::Swap)
        {
            want = mc ^ 1u;
        }

        s_reloadWantSet.clear(); // FEAT-WHO1
        if (who != kWhoNone)
        {
            if (who == kWhoNext)
            {
                const std::string curSet = ps2xGetVoiceSet();
                int current = -1;
                int fallback = 0; // kei
                for (int i = 0; i < kWhoCount; ++i)
                {
                    // FEAT-HEL1: of the girls, set `helga` is Helga and any other set is Yumi.
                    const bool setMatches =
                        mc == 1u ? (curSet == "helga") == (std::strcmp(kWhoRoster[i].voiceSet, "helga") == 0)
                                 : curSet == kWhoRoster[i].voiceSet;
                    if (current < 0 && kWhoRoster[i].mc == mc && setMatches)
                    {
                        current = i;
                    }
                }
                who = ((current >= 0 ? current : fallback) + 1) % kWhoCount;
            }
            const WhoEntry &entry = kWhoRoster[who];
            want = entry.mc;
            s_reloadWantSet = whoVoiceSetToSwitch(entry); // FEAT-SEL1, FEAT-HEL1
            ps2xSafeLog("[who] request '%s' mc=%u set='%s'\n", entry.name, entry.mc, entry.voiceSet);
        }

        char prefix[128]{};
        std::snprintf(prefix, sizeof(prefix), "[reload] start area='%s' mc=%u want=%u", areaName, mc, want);
        logReloadStatus(prefix, rdram, ctx, runtime);
        ps2xLoadScreenBegin(who != kWhoNone ? kWhoRoster[who].name : ps2xCurrentWho(rdram), 0); // FEAT-LS2

        saveGuestRegs(s_savedReloadRegs, ctx);
        s_reloadAreaObj = area;
        s_reloadWantMc = want;
        s_reloadChangeMc = (want != mc);
        s_reloadQueuedObj = 0u;
        s_reloadArmedMc = -1;
        s_reloadArmedSet.clear(); // FEAT-WHO1
        s_reloadSp = (GPR_U32(ctx, 29) - 0x180u) & ~0xFu;
        SET_GPR_S32(ctx, 29, static_cast<int32_t>(s_reloadSp));
        for (uint32_t i = 0u; i < 32u; ++i)
        {
            WRITE8(s_reloadSp + 0x40u + i, 0u);
        }

        s_reloadState = ReloadState::CallingVoice;
        if (s_reloadChangeMc)
        {
            const uint32_t target = (want == 0u) ? kVoiceBoyFn : kVoiceGirlFn;
            SET_GPR_U32(ctx, 31, kAreaUpdateAddr);
            ctx->pc = target;
            if (!PS2_DCALL(target, kAreaUpdateAddr))
            {
                return;
            }
        }
    }

    if (s_reloadState == ReloadState::CallingVoice)
    {
        SET_GPR_U32(ctx, 31, kAreaUpdateAddr);
        ctx->pc = kFlagTableFn;
        s_reloadState = ReloadState::CallingFlagTable;
        if (!PS2_DCALL(kFlagTableFn, kAreaUpdateAddr))
        {
            return;
        }
    }

    if (s_reloadState == ReloadState::CallingFlagTable)
    {
        const uint32_t table = GPR_U32(ctx, 2);
        SET_GPR_S32(ctx, 4, static_cast<int32_t>(s_reloadSp + 0x40u));
        SET_GPR_S32(ctx, 5, static_cast<int32_t>(table));
        SET_GPR_S32(ctx, 6, static_cast<int32_t>(kSpawnTagKeyAddr));
        SET_GPR_U32(ctx, 31, kAreaUpdateAddr);
        ctx->pc = kFlagReadFn;
        s_reloadState = ReloadState::CallingTagRead;
        if (!PS2_DCALL(kFlagReadFn, kAreaUpdateAddr))
        {
            return;
        }
    }

    if (s_reloadState == ReloadState::CallingTagRead)
    {
        SET_GPR_S32(ctx, 4, static_cast<int32_t>(kAreaNameAddr));
        SET_GPR_S32(ctx, 5, static_cast<int32_t>(s_reloadSp + 0x40u));
        SET_GPR_U32(ctx, 31, kAreaUpdateAddr);
        ctx->pc = kContinueSceneFn;
        s_reloadState = ReloadState::CallingContinue;
        if (!PS2_DCALL(kContinueSceneFn, kAreaUpdateAddr))
        {
            return;
        }
    }

    // CallingContinue has returned.
    s_reloadState = ReloadState::Idle;
    const uint32_t obj = GPR_U32(ctx, 2);
    char spawnName[32]{};
    readGuestName32(spawnName, s_reloadSp + 0x40u, rdram, ctx, runtime);
    restoreGuestRegs(ctx, s_savedReloadRegs);

    if (spawnName[0] == '\0')
    {
        ps2xSafeLog("[reload] warning: empty spawn name\n");
    }

    const uint32_t queued = READ32(s_reloadAreaObj + 0x68u);
    if (obj == 0u || queued != 0u)
    {
        ps2xSafeLog("[reload] error: not queued, obj=0x%08x area+0x68=0x%08x\n", obj, queued);
        ps2xLoadScreenCancel(); // FEAT-LS2
    }
    else
    {
        WRITE32(s_reloadAreaObj + 0x68u, obj);
        s_reloadQueuedObj = obj;
        s_reloadArmedMc = s_reloadChangeMc ? static_cast<int>(s_reloadWantMc) : -1;
        s_reloadArmedSet = s_reloadWantSet; // FEAT-WHO1
        ps2xSafeLog("[reload] queued spawn='%s' obj=0x%08x\n", spawnName, obj);
    }

    ctx->pc = kAreaUpdateAddr;
    s_origAreaUpdate(rdram, ctx, runtime);
}

// FEAT-WHO1: start (first call, state Idle) or resume the voice bank replacement, then run the
// original scene start exactly once. FEAT-SEL4: `entry` / `orig` count only when the chain starts.
void devConsoleRunVoiceSwap(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t entry,
                            PS2Runtime::RecompiledFunction orig)
{
    if (s_whoState == WhoVoiceState::Idle)
    {
        s_whoChainEntry = entry;
        s_whoChainOrig = orig;
        ps2xSetVoiceSet(s_whoChainSet);
        const uint32_t mgr = READ32(kBankMgrPtrAddr);
        if (mgr == 0u || READ32(kBankAddArgAddr) == 0u)
        {
            ps2xSafeLog("[who] error: voice bank not replaced, mgr=0x%08x arg=0x%08x\n",
                        mgr, static_cast<uint32_t>(READ32(kBankAddArgAddr)));
            s_whoChainOrig(rdram, ctx, runtime);
            return;
        }

        saveGuestRegs(s_savedWhoRegs, ctx);
        const uint32_t sp = (GPR_U32(ctx, 29) - 0x180u) & ~0xFu;
        SET_GPR_S32(ctx, 29, static_cast<int32_t>(sp));
        SET_GPR_U32(ctx, 4, mgr);
        SET_GPR_U32(ctx, 5, kBankNameAddr);
        SET_GPR_U32(ctx, 31, s_whoChainEntry);
        ctx->pc = kBankRemoveFn;
        s_whoState = WhoVoiceState::CallingRemove;
        if (!PS2_DCALL(kBankRemoveFn, s_whoChainEntry))
        {
            return;
        }
    }

    if (s_whoState == WhoVoiceState::CallingRemove)
    {
        SET_GPR_U32(ctx, 4, READ32(kBankMgrPtrAddr));
        SET_GPR_U32(ctx, 5, kBankNameAddr);
        SET_GPR_U32(ctx, 6, READ32(kBankAddArgAddr));
        SET_GPR_U32(ctx, 7, 0u);
        SET_GPR_U32(ctx, 8, 0u);
        SET_GPR_U32(ctx, 9, 0u);
        SET_GPR_U32(ctx, 31, s_whoChainEntry);
        ctx->pc = kBankAddFn;
        s_whoState = WhoVoiceState::CallingAdd;
        if (!PS2_DCALL(kBankAddFn, s_whoChainEntry))
        {
            return;
        }
    }

    if (s_whoState == WhoVoiceState::CallingAdd)
    {
        if (READ32(kMainCharAddr) == 1u)
        {
            // The new bank overwrote the girl's samples: load them back.
            WRITE32(kGirlSamplesFlagAddr, 0u);
            SET_GPR_U32(ctx, 31, s_whoChainEntry);
            ctx->pc = kVoiceGirlFn;
            s_whoState = WhoVoiceState::CallingGirlSamples;
            if (!PS2_DCALL(kVoiceGirlFn, s_whoChainEntry))
            {
                return;
            }
        }
        else
        {
            WRITE32(kGirlSamplesFlagAddr, 1u);
        }
    }

    s_whoState = WhoVoiceState::Idle;
    restoreGuestRegs(ctx, s_savedWhoRegs);
    ps2xSafeLog("[who] voice bank replaced set='%s' mc=%u at=%s\n", s_whoChainSet.c_str(),
                static_cast<unsigned>(READ32(kMainCharAddr)),
                s_whoChainEntry == kBriefingStartFn ? "briefing" : "level");
    ctx->pc = s_whoChainEntry;
    s_whoChainOrig(rdram, ctx, runtime);
}

// FEAT-LS4: every area load starts a scene. Ignored while the character change screen is up.
void ps2xLoadScreenAreaStart(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    static char s_prevStage[32]{};
    char stage[32]{};
    readGuestName32(stage, GPR_U32(ctx, 4) + 0x10u, rdram, ctx, runtime);
    ps2xLoadScreenStage(stage);
    ps2xLoadScreenBegin(ps2xCurrentWho(rdram), 1, s_prevStage, stage);
    std::memcpy(s_prevStage, stage, sizeof(s_prevStage));
}

// FEAT-RL1: the character word changes only when the queued scene starts (old area is gone).
void devConsoleSceneStartWrapper(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (s_whoState != WhoVoiceState::Idle && s_whoChainEntry == kSceneStartFn && ctx->pc == kSceneStartFn) // FEAT-WHO1
    {
        devConsoleRunVoiceSwap(rdram, ctx, runtime, kSceneStartFn, s_origSceneStart);
        return;
    }
    const bool insideBody = ctx->pc > kSceneStartFn && ctx->pc < kAreaUpdateAddr;
    if (!insideBody && s_reloadQueuedObj != 0u && GPR_U32(ctx, 4) == s_reloadQueuedObj)
    {
        if (s_reloadArmedMc >= 0)
        {
            WRITE32(kMainCharAddr, static_cast<uint32_t>(s_reloadArmedMc));
            const int pending = g_mcPendingChoice.load(std::memory_order_relaxed);
            if (pending == 0 || pending == 1)
            {
                g_mcPendingChoice.store(s_reloadArmedMc, std::memory_order_relaxed);
            }
        }

        char prefix[64]{};
        std::snprintf(prefix, sizeof(prefix), "[reload] scene start mc=%u",
                      static_cast<unsigned>(READ32(kMainCharAddr)));
        logReloadStatus(prefix, rdram, ctx, runtime);

        s_reloadQueuedObj = 0u;
        s_reloadArmedMc = -1;
        ps2xLoadScreenSceneStarted(); // FEAT-LS2

        if (!s_reloadArmedSet.empty())
        {
            s_whoRoomSet.clear(); // FEAT-SEL1: the reload's own set wins
        }

        if (!s_reloadArmedSet.empty() && s_whoState == WhoVoiceState::Idle) // FEAT-WHO1
        {
            s_whoChainSet = s_reloadArmedSet;
            s_reloadArmedSet.clear();
            devConsoleRunVoiceSwap(rdram, ctx, runtime, kSceneStartFn, s_origSceneStart);
            return;
        }
    }
    if (!insideBody)
    {
        ps2xLoadScreenAreaStart(rdram, ctx, runtime); // FEAT-LS4
        if (s_whoState == WhoVoiceState::Idle && !s_whoRoomSet.empty()) // FEAT-SEL1
        {
            s_whoChainSet = s_whoRoomSet;
            s_whoRoomSet.clear();
            devConsoleRunVoiceSwap(rdram, ctx, runtime, kSceneStartFn, s_origSceneStart);
            return;
        }
    }
    s_origSceneStart(rdram, ctx, runtime);
}

// FEAT-SEL4: the briefing speaks before the level's scene start, so a room pick swaps the bank here first.
void devConsoleBriefingStartWrapper(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (ctx->pc == kBriefingStartFn)
    {
        if (s_whoState != WhoVoiceState::Idle && s_whoChainEntry == kBriefingStartFn)
        {
            devConsoleRunVoiceSwap(rdram, ctx, runtime, kBriefingStartFn, s_origBriefingStart);
            return;
        }
        // With the bank manager not ready the set stays pending, for the level's scene start.
        if (s_whoState == WhoVoiceState::Idle && !s_whoRoomSet.empty() && READ32(kBankMgrPtrAddr) != 0u &&
            READ32(kBankAddArgAddr) != 0u)
        {
            s_whoChainSet = s_whoRoomSet;
            s_whoRoomSet.clear();
            devConsoleRunVoiceSwap(rdram, ctx, runtime, kBriefingStartFn, s_origBriefingStart);
            return;
        }
    }
    s_origBriefingStart(rdram, ctx, runtime);
}

void devConsoleAreaUpdateWrapper(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) // FEAT-DF
{
    if (s_reloadState != ReloadState::Idle && ctx->pc == kAreaUpdateAddr) // FEAT-RL1
    {
        devConsoleRunReload(rdram, ctx, runtime);
        return;
    }
    if (s_warpState == WarpState::CallingC378 && ctx->pc == kAreaUpdateAddr)
    {
        goto resume_after_c378;
    }
    if (s_warpState == WarpState::Calling8BF4 && ctx->pc == kAreaUpdateAddr)
    {
        goto resume_after_8bf4;
    }
    if (s_spawnState == SpawnState::CallingSpawn && ctx->pc == kAreaUpdateAddr) // DEV-SPAWN1
    {
        goto resume_after_spawn;
    }

    // FEAT-DF2: only treat as a resume of the original when ctx->pc points strictly inside its body
    // (stale pc values from the caller on a fresh call used to make us skip the warp entirely).
    if (ctx->pc > kAreaUpdateAddr && ctx->pc < kAreaUpdateAddr + 0x800u)
    {
        s_origAreaUpdate(rdram, ctx, runtime);
        return;
    }

    ps2xLoadScreenAreaRunning(); // FEAT-LS2: fresh call, the area is running (ignored unless a new scene started)

    // DEV-SPAWN1: while a spawn or warp is in progress, do not start another spawn or warp.
    if (s_warpState != WarpState::Idle || s_spawnState != SpawnState::Idle ||
        s_reloadState != ReloadState::Idle) // FEAT-RL1
    {
        s_origAreaUpdate(rdram, ctx, runtime);
        return;
    }

    processPerFrameDevCommands(rdram, runtime); // DEV-TP1
    updateBenchOnGameFrame(rdram); // DEV-BENCH1

    if (s_reloadPending.load(std::memory_order_acquire) &&
        !s_warpPending.load(std::memory_order_acquire) && // FEAT-RL1
        READ32(0x006925C0u) == 0u) // FEAT-CS1: stay pending while the pause menu is active
    {
        devConsoleRunReload(rdram, ctx, runtime);
        return;
    }

    {
        static std::atomic<uint32_t> s_updPendLogs{0}; // FEAT-DF3
        const uint32_t inPc = ctx->pc; // FEAT-DF3
        const uint32_t entryRa = GPR_U32(ctx, 31);
        const bool pend = s_warpPending.load(std::memory_order_acquire); // FEAT-DF3
        if (!pend)
        {
            if (s_spawnPending.load(std::memory_order_acquire)) // DEV-SPAWN1
            {
                goto start_pending_spawn;
            }
            s_origAreaUpdate(rdram, ctx, runtime); // FEAT-DF3: no warp pending, plain passthrough
            return;
        }
        if (s_updPendLogs.fetch_add(1u) < 20u) // FEAT-DF3
        {
            ps2xSafeLog("[dev] upd(pending) in_pc=0x%08x ra=0x%08x state=%d\n",
                        inPc, entryRa, static_cast<int>(s_warpState));
        }

        {
            std::lock_guard<std::mutex> lock(s_warpMutex);
            if (!s_pendingWarp.active)
            {
                s_warpPending.store(false, std::memory_order_release);
                if (s_spawnPending.load(std::memory_order_acquire)) // DEV-SPAWN1
                {
                    goto start_pending_spawn;
                }
                s_origAreaUpdate(rdram, ctx, runtime); // FEAT-DF3
                return;
            }
            std::memcpy(s_activeStage, s_pendingWarp.stage, sizeof(s_activeStage));
            std::memcpy(s_activeSpawn, s_pendingWarp.spawn, sizeof(s_activeSpawn));
        }

        s_savedEntryRa = entryRa;
        s_savedSp = GPR_U32(ctx, 29);
        const uint32_t sp = s_savedSp - 0x80u;
        SET_GPR_S32(ctx, 29, static_cast<int32_t>(sp));

        for (uint32_t i = 0u; i < 32u; ++i)
        {
            WRITE8(sp + i, static_cast<uint8_t>(s_activeStage[i]));
            WRITE8(sp + 0x20u + i, static_cast<uint8_t>(s_activeSpawn[i]));
        }

        SET_GPR_S32(ctx, 4, static_cast<int32_t>(sp));
        SET_GPR_S32(ctx, 5, static_cast<int32_t>(sp + 0x20u));
        SET_GPR_U32(ctx, 31, kAreaUpdateAddr);
        ctx->pc = kNewAreaSceneFn;
        s_warpState = WarpState::CallingC378;
        if (!PS2_DCALL(kNewAreaSceneFn, kAreaUpdateAddr))
        {
            return;
        }
    }

resume_after_c378:
    {
        const uint32_t obj = GPR_U32(ctx, 2);
        SET_GPR_S32(ctx, 4, static_cast<int32_t>(obj));
        SET_GPR_U32(ctx, 31, kAreaUpdateAddr);
        ctx->pc = kTransitionFn;
        s_warpState = WarpState::Calling8BF4;
        if (!PS2_DCALL(kTransitionFn, kAreaUpdateAddr))
        {
            return;
        }
    }

resume_after_8bf4:
    {
        s_warpState = WarpState::Idle;
        const uint32_t resObj = GPR_U32(ctx, 2);
        SET_GPR_S32(ctx, 29, static_cast<int32_t>(s_savedSp));
        ctx->r[2] = _mm_set_epi32(0, 0, 0, static_cast<int32_t>(resObj));
        SET_GPR_U32(ctx, 31, s_savedEntryRa);
        ctx->pc = s_savedEntryRa;

        {
            std::lock_guard<std::mutex> lock(s_warpMutex);
            s_pendingWarp.active = false;
            s_warpPending.store(false, std::memory_order_release);
        }

        ps2xSafeLog("[dev] warp -> '%s' spawn '%s' obj=0x%08x\n", s_activeStage, s_activeSpawn, resObj);
        g_devWarpSeq.fetch_add(1u, std::memory_order_release); // PROBE-RD78
        return;
    }

start_pending_spawn: // DEV-SPAWN1
    {
        PendingSpawn req;
        bool hasReq = false;
        {
            std::lock_guard<std::mutex> lock(s_spawnMutex);
            if (!s_spawnQueue.empty())
            {
                req = s_spawnQueue.front();
                s_spawnQueue.pop_front();
                hasReq = true;
            }
            s_spawnPending.store(!s_spawnQueue.empty(), std::memory_order_release);
        }

        if (!hasReq)
        {
            s_origAreaUpdate(rdram, ctx, runtime);
            return;
        }

        float playerPos[3]{};
        if (rdram && kPlayerPosAddr1 + 12u <= PS2_RAM_SIZE)
        {
            std::memcpy(playerPos, rdram + kPlayerPosAddr1, sizeof(playerPos));
        }
        if (!rdram || kPlayerPosAddr1 + 12u > PS2_RAM_SIZE ||
            !std::isfinite(playerPos[0]) || !std::isfinite(playerPos[1]) || !std::isfinite(playerPos[2]))
        {
            ps2xSafeLog("[spawn] rejected: non-finite player position\n");
            s_origAreaUpdate(rdram, ctx, runtime);
            return;
        }

        char spawnName[32]{};
        if (req.isMonkey && req.autoName)
        {
            if (!resolveAutoMonkeyName(rdram, spawnName))
            {
                ps2xSafeLog("[spawn] no monkey type known here, give a name\n");
                s_origAreaUpdate(rdram, ctx, runtime);
                return;
            }
        }
        else
        {
            std::memcpy(spawnName, req.name, sizeof(spawnName));
        }

        const uint32_t k = s_spawnSeq++;
        constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
        const float angle = static_cast<float>(k) * 60.0f * kDegToRad;
        const float sx = playerPos[0] + req.distance * std::cos(angle);
        const float sy = playerPos[1] + 5.0f;
        const float sz = playerPos[2] + req.distance * std::sin(angle);
        const float heading = std::atan2(playerPos[0] - sx, playerPos[2] - sz);
        const float qy = std::sin(heading * 0.5f);
        const float qw = std::cos(heading * 0.5f);

        saveGuestRegs(s_savedSpawnRegs, ctx);
        s_activeSpawnIsMonkey = req.isMonkey;
        std::memcpy(s_activeSpawnName, spawnName, sizeof(s_activeSpawnName));
        std::memset(s_activeEnemyInstName, 0, sizeof(s_activeEnemyInstName)); // DEV-SPAWN1B
        if (!req.isMonkey) // DEV-SPAWN1B
        {
            std::snprintf(s_activeEnemyInstName, sizeof(s_activeEnemyInstName), "devenemy%u", k);
        }
        s_activeSpawnPos[0] = sx;
        s_activeSpawnPos[1] = sy;
        s_activeSpawnPos[2] = sz;

        const uint32_t origSp = GPR_U32(ctx, 29);
        const uint32_t sp = (origSp - 0x180u) & ~0xFu; // DEV-SPAWN1C
        SET_GPR_S32(ctx, 29, static_cast<int32_t>(sp));

        const uint32_t target = req.isMonkey ? kCreateMonkeyFn : kSpawnEnemyRecordFn; // DEV-SPAWN1C
        if (req.isMonkey)
        {
            for (uint32_t i = 0u; i < 32u; ++i)
            {
                WRITE8(sp + 0x40u + i, static_cast<uint8_t>(s_activeSpawnName[i]));
                WRITE8(sp + 0x60u + i, 0u);
                WRITE8(sp + 0x80u + i, 0u);
            }

            SET_GPR_S32(ctx, 4, static_cast<int32_t>(sp + 0x40u));
            ctx->r[5] = _mm_castps_si128(_mm_set_ps(1.0f, sz, sy, sx));
            ctx->r[6] = _mm_castps_si128(_mm_set_ps(qw, 0.0f, qy, 0.0f));
            SET_GPR_S32(ctx, 7, 0);
            SET_GPR_S32(ctx, 8, 0);
            SET_GPR_S32(ctx, 9, 0);
            SET_GPR_S32(ctx, 10, 0);
        }
        else // DEV-SPAWN1C
        {
            const uint32_t recordAddr = sp + 0x40u;
            const uint32_t paramAddr = sp + 0xC0u;
            for (uint32_t i = 0u; i < 0x60u; ++i)
            {
                WRITE8(recordAddr + i, 0u);
            }
            for (uint32_t i = 0u; i < 0x40u; ++i)
            {
                WRITE8(paramAddr + i, 0u);
            }

            for (uint32_t i = 0u; i < 32u; ++i)
            {
                WRITE8(recordAddr + i, static_cast<uint8_t>(s_activeEnemyInstName[i]));
                WRITE8(paramAddr + i, static_cast<uint8_t>(s_activeSpawnName[i]));
            }

            auto writeFloat = [&](uint32_t addr, float val)
            {
                uint32_t bits = 0u;
                std::memcpy(&bits, &val, sizeof(bits));
                WRITE32(addr, bits);
            };

            writeFloat(recordAddr + 0x20u, sx);
            writeFloat(recordAddr + 0x24u, sy);
            writeFloat(recordAddr + 0x28u, sz);
            writeFloat(recordAddr + 0x2Cu, 1.0f);

            writeFloat(recordAddr + 0x30u, 0.0f);
            writeFloat(recordAddr + 0x34u, qy);
            writeFloat(recordAddr + 0x38u, 0.0f);
            writeFloat(recordAddr + 0x3Cu, qw);

            writeFloat(recordAddr + 0x40u, 1.0f);
            writeFloat(recordAddr + 0x44u, 1.0f);
            writeFloat(recordAddr + 0x48u, 1.0f);
            writeFloat(recordAddr + 0x4Cu, 0.0f);

            WRITE32(recordAddr + 0x50u, 0u);
            WRITE32(recordAddr + 0x54u, 2u);
            WRITE32(recordAddr + 0x58u, 0u);
            WRITE32(recordAddr + 0x5Cu, paramAddr);

            SET_GPR_S32(ctx, 4, static_cast<int32_t>(recordAddr));
            SET_GPR_S32(ctx, 5, static_cast<int32_t>(recordAddr));
        }

        SET_GPR_U32(ctx, 31, kAreaUpdateAddr);
        ctx->pc = target;
        s_spawnState = SpawnState::CallingSpawn;
        if (!PS2_DCALL(target, kAreaUpdateAddr))
        {
            return;
        }
    }

resume_after_spawn: // DEV-SPAWN1
    {
        s_spawnState = SpawnState::Idle;
        const uint32_t obj = GPR_U32(ctx, 2);
        const size_t liveMonkeys = scanLiveMonkeys(rdram, nullptr);
        if (s_activeSpawnIsMonkey) // DEV-SPAWN1B
        {
            ps2xSafeLog("[spawn] monkey '%s' at %.4f %.4f %.4f -> obj=0x%08x live monkeys=%zu\n",
                        s_activeSpawnName,
                        s_activeSpawnPos[0], s_activeSpawnPos[1], s_activeSpawnPos[2],
                        obj, liveMonkeys);
        }
        else // DEV-SPAWN1C
        {
            ps2xSafeLog("[spawn] enemy '%s' inst=%s at %.4f %.4f %.4f -> done live monkeys=%zu\n",
                        s_activeSpawnName,
                        s_activeEnemyInstName,
                        s_activeSpawnPos[0], s_activeSpawnPos[1], s_activeSpawnPos[2],
                        liveMonkeys);
        }

        restoreGuestRegs(ctx, s_savedSpawnRegs);
        ctx->pc = kAreaUpdateAddr;
        s_origAreaUpdate(rdram, ctx, runtime);
        return;
    }
}

} // namespace

bool ps2xRequestWho(const char *name) // FEAT-CS1: body of the `who` command
{
    int who = kWhoNone;
    if (std::strcmp(name, "next") == 0)
    {
        who = kWhoNext;
    }
    for (int i = 0; i < kWhoCount; ++i)
    {
        if (std::strcmp(name, kWhoRoster[i].name) == 0)
        {
            who = i;
        }
    }
    if (who == kWhoNone)
    {
        return false;
    }

    std::lock_guard<std::mutex> lock(s_reloadMutex);
    s_pendingReload = ReloadChoice::Keep;
    s_pendingWho = who;
    s_reloadPending.store(true, std::memory_order_release);
    return true;
}

// FEAT-SEL1: a roster entry without a reload, for the character room. Guest thread only.
bool ps2xApplyWhoNow(uint8_t *rdram, const char *name)
{
    for (const WhoEntry &entry : kWhoRoster)
    {
        if (std::strcmp(name, entry.name) != 0)
        {
            continue;
        }
        const std::string set = whoVoiceSetToSwitch(entry); // FEAT-HEL1
        if (!set.empty())
        {
            ps2xSetVoiceSet(set); // the body lookup needs it at once
            s_whoRoomSet = set;
        }
        else
        {
            s_whoRoomSet.clear(); // an earlier pick that never reached a scene
        }
        std::memcpy(rdram + kMainCharAddr, &entry.mc, sizeof(entry.mc));
        return true;
    }
    return false;
}

const char *ps2xCurrentWho(const uint8_t *rdram) // FEAT-CS1
{
    uint32_t mc = 0u;
    std::memcpy(&mc, rdram + kMainCharAddr, sizeof(mc));
    const std::string set = ps2xGetVoiceSet();
    if (mc == 1u)
    {
        return set == "helga" ? "helga" : "yumi"; // FEAT-HEL1
    }
    if (set == "spike_ps1")
    {
        return "spike";
    }
    if (set == "spike_ae2")
    {
        return "spike_ae2";
    }
    if (set == "jimmy")
    {
        return "jimmy";
    }
    return "kei";
}

void ps2xDevConsoleInstall(PS2Runtime &rt) // FEAT-DF
{
    if (s_consoleInstalled.exchange(true))
    {
        return;
    }

    s_origAreaUpdate = rt.lookupFunction(kAreaUpdateAddr);
    if (s_origAreaUpdate)
    {
        rt.replaceFunction(kAreaUpdateAddr, &devConsoleAreaUpdateWrapper);
    }

    s_origSceneStart = rt.lookupFunction(kSceneStartFn); // FEAT-RL1
    if (s_origSceneStart)
    {
        rt.replaceFunction(kSceneStartFn, &devConsoleSceneStartWrapper);
    }

    s_origBriefingStart = rt.hasFunction(kBriefingStartFn) ? rt.lookupFunction(kBriefingStartFn) : nullptr; // FEAT-SEL4
    if (!s_origBriefingStart || !rt.replaceFunction(kBriefingStartFn, &devConsoleBriefingStartWrapper))
    {
        ps2xSafeLog("[who] briefing hook 0x%x failed: the room's voice starts at the level\n", kBriefingStartFn);
    }

    ps2xCharSelectInstall(rt); // FEAT-CS1
    ps2xPlayerRegistryInstall(rt); // FEAT-PM2
    ps2xSelectRoomInstall(rt); // FEAT-SEL1

    std::thread(commandThreadLoop, &rt).detach();
}
