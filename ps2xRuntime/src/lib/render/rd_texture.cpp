// FEAT-RD3: Decode GS textures from CPU VRAM and cache by content hash.
#include "raylib.h"
#include "rd_gfx.h" // RDG1
#include "runtime/gs/ps2_gs_common.h"
#include "runtime/gs/ps2_gs_memory.h"

namespace GSMem // FIX-RD73
{
const uint16_t *ExportPageTable(int idx, size_t *entries); // FIX-RD73
}

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstdio> // FEAT-RD3b
#include <filesystem> // FEAT-RD3b
#include <unordered_set> // FEAT-RD3b
#include <string> // FEAT-RD6
#include <cctype> // FEAT-RD6
#include <mutex> // FEAT-RD3c
#include <cstring> // FEAT-RD3c
#include <unordered_map>
#include <vector>
#include <nmmintrin.h> // FEAT-RD5d
#include <intrin.h>    // FEAT-RD45

extern void ps2xSafeLog(const char *fmt, ...); // FEAT-RD3
extern void rdForgetTexParams(unsigned int texId); // FIX-MEM2b
extern bool ps2xRdSceneryStageName(char *out, size_t cap); // PROBE-T93
extern void ps2xRdVkLogMemStats(); // PROBE-T93
extern void ps2xRdMemProbeLogProc(); // PROBE-T94
extern void ps2xRdMemProbeLogVm(); // PROBE-T94
extern bool ps2xRdActive(); // FEAT-RD49
extern bool ps2xVkSyncPagesForCpu(uint32_t firstPage, uint32_t lastPage, uint32_t *outBytes = nullptr); // FEAT-RD28
extern uint32_t ps2xVkTakeExtraSyncedPages(uint16_t *out, uint32_t cap); // FIX-RD76
extern bool g_rdpOn; // FEAT-RD45
uint64_t g_rdpNoteSubCyc[6] = {0, 0, 0, 0, 0, 0}; // FEAT-RD45: 0=rt, 1=fast, 2=clut, 3=quickKey, 4=rawCrc, 5=decode
uint64_t g_rdpRtSubCyc[4] = {0, 0, 0, 0}; // FEAT-RD46: 0=rt_a(fb), 1=rt_b(mask), 2=rt_c(mutex), 3=rt_d(sync)
std::atomic<uint32_t> g_rdKickSerial{0};     // FEAT-RD5
uint32_t g_rdPageGen[512];                   // FEAT-RD5b VRAM 8 KB page write generations (GS thread)
uint32_t g_rdVramGen = 1;                    // FEAT-RD45 coarse global VRAM write generation (GS thread)
std::atomic<uint32_t> g_rdNoteCalls{0};      // FEAT-RD5b
std::atomic<uint32_t> g_rdFullDecodes{0};    // FEAT-RD5b
uint32_t g_rdClutGen = 0;                    // FEAT-RD5c bumped on every CLUT load (GS thread)
std::atomic<uint32_t> g_rdRawHits{0};        // FEAT-RD5d
std::atomic<uint32_t> g_rdFastHits{0};     // FEAT-RD5c
std::atomic<uint32_t> g_rdStateChangesInKick{0}; // FEAT-RD17
std::atomic<uint32_t> g_rdMergedSpan{0};         // FEAT-RD17
std::atomic<uint32_t> g_rdRtSyncs{0};            // FEAT-RD28
std::atomic<uint32_t> g_rdRtAsyncSkips{0};       // FEAT-RD47
std::atomic<uint32_t> g_rdRtForced{0};           // FEAT-RD47
extern uint32_t ps2xRdFbPageRanges(uint32_t *first, uint32_t *last); // FEAT-RD28b
std::atomic<uint64_t> g_rdRtBytes{0};            // FEAT-RD28
static std::atomic<uint64_t> g_decNs{0}, g_decCount{0}; // PROBE-V3J

double ps2xRdTexTakeDecodeMs(uint32_t *countOut) // PROBE-V3J
{
    const uint64_t ns = g_decNs.exchange(0, std::memory_order_relaxed);
    const uint64_t cnt = g_decCount.exchange(0, std::memory_order_relaxed);
    if (countOut)
        *countOut = static_cast<uint32_t>(cnt);
    return static_cast<double>(ns) * 1e-6;
}
void ps2xRdMarkVramWrite(uint32_t firstByte, uint32_t byteCount) // FEAT-RD5b
{
    if (byteCount == 0u || firstByte >= 0x400000u)
        return;
    ++g_rdVramGen; // FEAT-RD45
    const uint64_t end = std::min<uint64_t>(static_cast<uint64_t>(firstByte) + byteCount, 0x400000ull);
    for (uint32_t p = firstByte / 8192u; p <= static_cast<uint32_t>((end - 1u) / 8192u) && p < 512u; ++p)
        ++g_rdPageGen[p];
}

void ps2xTn1DumpClutHistory(); // PROBE-TN1

namespace
{
std::atomic<const uint8_t *> g_rdVram{nullptr}; // FEAT-RD3

constexpr uint32_t kRdRingSize = 1u << 19; // FEAT-RD5 // FIX-GEOHOLE1: states were overwritten before late frames drew
struct RdSerialSlot                      // FEAT-RD5
{
    std::atomic<uint32_t> serial{0};
    std::atomic<uint64_t> contentId{0};
};
RdSerialSlot g_serialRing3d[kRdRingSize]; // FEAT-RD5 / FIX-RD72
RdSerialSlot g_serialRing2d[kRdRingSize]; // FIX-RD72
std::atomic<uint32_t> g_fbFeedbackRing3d[kRdRingSize]; // FEAT-RD28b / FIX-RD72
std::atomic<uint32_t> g_fbFeedbackRing2d[kRdRingSize]; // FIX-RD72

static const bool g_splitRing = []() { // FIX-RD72
    const char *e = std::getenv("PS2X_RD_SPLITRING");
    return !(e && e[0] == '0');
}();

template <typename T>
inline T &rdRingSlot(T *ring3d, T *ring2d, uint32_t serial) // FIX-RD72
{
    T *ring = (g_splitRing && (serial & 0x80000000u)) ? ring2d : ring3d;
    return ring[serial & (kRdRingSize - 1u)];
}

struct RdStateSlot // FEAT-RD17
{
    std::atomic<uint32_t> serial{0};
    std::atomic<uint64_t> prim{0};
    std::atomic<uint64_t> alpha{0};
    std::atomic<uint64_t> test{0};
    std::atomic<uint64_t> frame{0};
    std::atomic<uint64_t> zbuf{0};
    std::atomic<uint64_t> tex0{0};
    std::atomic<uint64_t> tex1{0};
    std::atomic<uint64_t> clamp{0};
    std::atomic<uint64_t> texa{0};
    std::atomic<uint64_t> fba{0};
    std::atomic<uint64_t> xyoff{0}; // FEAT-RD21: ofx | ofy<<32 (12.4)
    std::atomic<uint64_t> scis{0};  // FEAT-RD22: SCISSOR packed x0 | x1<<16 | y0<<32 | y1<<48
};
RdStateSlot g_stateRing[kRdRingSize]; // FEAT-RD17

struct RdContentEntry // FEAT-RD5
{
    uint32_t w = 0;
    uint32_t h = 0;
    uint32_t psm = 0; // FEAT-RD6
    uint32_t lastFrame = 0; // FIX-T95
    uint64_t noteSeq = 0; // FIX-MEM1b
    std::vector<uint8_t> rgba;
};
std::mutex g_contentMutex;                                // FEAT-RD5
std::unordered_map<uint64_t, RdContentEntry> g_contentMap;   // FEAT-RD5
uint64_t g_contentNoteSeq = 0ull;                         // FIX-MEM1b (guarded by g_contentMutex)
static const uint64_t g_contentBudgetBytes = []() { // FIX-T95
    const char *e = std::getenv("PS2X_RD_CONTENT_MB");
    if (e && *e)
    {
        char *end = nullptr;
        const unsigned long long mb = std::strtoull(e, &end, 10);
        if (end != e)
            return mb * 1024ull * 1024ull;
    }
    return 256ull * 1024ull * 1024ull;
}();
std::atomic<uint64_t> g_contentEraseEpoch{0ull};   // FIX-T95
std::vector<uint64_t> g_erasedContentIds;          // FIX-T95 (guarded by g_contentMutex)
bool g_erasedContentOverflow = false;              // FIX-T95 (guarded by g_contentMutex)
std::atomic<uint64_t> g_contentErasedTotal{0ull};  // FIX-T95
static const uint32_t g_texOneShotAge = []() {     // FIX-MEM2
    const char *e = std::getenv("PS2X_TEX_ONESHOT_AGE");
    if (e && *e)
    {
        char *end = nullptr;
        const unsigned long v = std::strtoul(e, &end, 10);
        if (end != e)
            return static_cast<uint32_t>(v);
    }
    return 60u;
}();
std::atomic<uint64_t> g_texOneshotFreedTotal{0ull}; // FIX-MEM2

struct RdContentGl // FEAT-RD5
{
    unsigned int glId = 0;
    uint32_t lastFrame = 0;
    uint32_t firstFrame = 0; // FIX-MEM2
    uint32_t useFrames = 1;  // FIX-MEM2
};
std::unordered_map<uint64_t, RdContentGl> g_glByContentId; // FEAT-RD5 (main thread only)
uint32_t g_texFramesSinceLog = 0;                          // FEAT-RD5
uint32_t g_exactSinceLog = 0;                              // FEAT-RD5
uint32_t g_fallbackSinceLog = 0;                           // FEAT-RD5

// FEAT-RD6: texture dump (RD5 path) + replacement (main thread only)
uint32_t g_replacedSinceLog = 0;
std::unordered_map<std::string, std::string> g_replaceMap;
bool g_replaceScanned = false;
std::unordered_set<uint64_t> g_replaceFailed;
uint32_t g_rd6Dumped = 0;

// FEAT-T70: region-based HUD sheet replacement (<replace dir>/regions.txt)
struct Rd6RegionEntry
{
    uint32_t w = 0;
    uint32_t h = 0;
    uint32_t rows = 0;
    uint64_t hash = 0;
    std::string displayFile;
    std::string fullPath;
    bool bad = false;
    bool loggedMatch = false;
    unsigned int glId = 0u; // FIX-T84
};
std::vector<Rd6RegionEntry> g_regionEntries;
std::unordered_map<uint64_t, std::vector<size_t>> g_regionsBySize;
std::unordered_map<uint64_t, int> g_regionCidCache;
std::unordered_set<unsigned int> g_regionSharedGlIds; // FIX-T84

bool isSharedRegionTexture(unsigned int glId) // FIX-T84
{
    return glId != 0u && g_regionSharedGlIds.find(glId) != g_regionSharedGlIds.end();
}

struct RdTexMeta // FEAT-T112
{
    uint64_t contentHash = 0;
    uint32_t w = 0;
    uint32_t h = 0;
};
std::mutex g_texMetaMutex; // FEAT-T112
std::unordered_map<unsigned int, RdTexMeta> g_texMetaByGlId; // FEAT-T112

void noteGlIdMeta(unsigned int glId, uint64_t cid, uint32_t w, uint32_t h) // FEAT-T112
{
    if (glId == 0u)
        return;
    std::lock_guard<std::mutex> lk(g_texMetaMutex);
    g_texMetaByGlId[glId] = RdTexMeta{cid, w, h};
}

void freeOwnedTexture(unsigned int glId) // FIX-T84
{
    if (glId != 0u && !isSharedRegionTexture(glId))
    {
        {
            std::lock_guard<std::mutex> lk(g_texMetaMutex);
            g_texMetaByGlId.erase(glId);
        }
        rdForgetTexParams(glId); // FIX-MEM2b
        rdgfx::freeTexture(glId); // RDG1
    }
}

uint64_t fnv1a64(const void *data, size_t len, uint64_t seed = 14695981039346656037ull);

// PROBE-E3c: per-texture use tracking & texture dumping configuration
static const auto s_processStartTime = std::chrono::steady_clock::now();

static const uint32_t s_texdumpMax = []() {
    const char *e = std::getenv("PS2X_RD_TEXDUMP_MAX");
    if (e && *e)
    {
        unsigned long v = std::strtoul(e, nullptr, 10);
        if (v > 0)
            return static_cast<uint32_t>(v);
    }
    return 200u;
}();

static const uint64_t s_texdumpAfterMs = []() {
    const char *e = std::getenv("PS2X_RD_TEXDUMP_AFTER_MS");
    if (e && *e)
    {
        unsigned long long v = std::strtoull(e, nullptr, 10);
        return static_cast<uint64_t>(v);
    }
    return 0ull;
}();

struct RdTexUseEntry {
    uint64_t count = 0;
    uint64_t tex0 = 0;
    uint32_t psm = 0;
    uint32_t w = 0;
    uint32_t h = 0;
};

static std::mutex s_texUseMutex;
static std::unordered_map<uint64_t, RdTexUseEntry> s_texUses;
static auto s_lastUsesFlush = std::chrono::steady_clock::now();

static void flushTexUsesLocked()
{
    if (s_texUses.empty())
        return;
    std::vector<std::pair<uint64_t, RdTexUseEntry>> entries(s_texUses.begin(), s_texUses.end());
    std::sort(entries.begin(), entries.end(), [](const auto &a, const auto &b) {
        return a.second.count > b.second.count;
    });
    std::error_code ec;
    std::filesystem::create_directories("logs/rdtex", ec);
    if (FILE *f = std::fopen("logs/rdtex/uses.txt", "w"))
    {
        const size_t limit = std::min<size_t>(entries.size(), 300u);
        for (size_t i = 0; i < limit; ++i)
        {
            const auto &e = entries[i];
            std::fprintf(f, "%016llx uses=%llu psm=%u %ux%u tex0=%016llx\n",
                         static_cast<unsigned long long>(e.first),
                         static_cast<unsigned long long>(e.second.count),
                         static_cast<unsigned>(e.second.psm),
                         e.second.w, e.second.h,
                         static_cast<unsigned long long>(e.second.tex0));
        }
        std::fclose(f);
    }
}

static void noteTexUse(uint64_t hash, uint64_t tex0)
{
    static const bool s_dump = []() {
        const char *e = std::getenv("PS2X_RD_TEXDUMP");
        return e && e[0] == '1';
    }();
    if (!s_dump || hash == 0ull)
        return;

    const uint8_t psm = static_cast<uint8_t>((tex0 >> 20) & 0x3Full);
    const uint32_t tw = static_cast<uint32_t>((tex0 >> 26) & 0xFull);
    const uint32_t th = static_cast<uint32_t>((tex0 >> 30) & 0xFull);
    const uint32_t w = 1u << std::min<uint32_t>(tw, 10u);
    const uint32_t h = 1u << std::min<uint32_t>(th, 10u);

    std::lock_guard<std::mutex> lk(s_texUseMutex);
    RdTexUseEntry &entry = s_texUses[hash];
    ++entry.count;
    entry.tex0 = tex0;
    entry.psm = psm;
    entry.w = w;
    entry.h = h;

    const auto now = std::chrono::steady_clock::now();
    if (now - s_lastUsesFlush >= std::chrono::seconds(10))
    {
        s_lastUsesFlush = now;
        flushTexUsesLocked();
    }
}

struct RdTexUsesExitFlusher {
    ~RdTexUsesExitFlusher() {
        std::lock_guard<std::mutex> lk(s_texUseMutex);
        flushTexUsesLocked();
    }
};
static RdTexUsesExitFlusher s_texUsesExitFlusher;

void rd6Scan()
{
    g_replaceScanned = true;
    const char *e = std::getenv("PS2X_TEX_REPLACE_DIR");
    const std::filesystem::path dir = (e && e[0]) ? e : "mods/textures";
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec))
        return;
    for (const auto &de : std::filesystem::directory_iterator(dir, ec))
    {
        if (!de.is_regular_file(ec))
            continue;
        std::string ext = de.path().extension().string();
        for (auto &c : ext)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (ext != ".png")
            continue;
        std::string name = de.path().filename().string();
        if (name.size() < 16u)
            continue;
        std::string key = name.substr(0, 16);
        bool ok = true;
        for (auto &c : key)
        {
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (!std::isxdigit(static_cast<unsigned char>(c)))
                ok = false;
        }
        if (ok)
            g_replaceMap[key] = de.path().string();
    }
    ps2xSafeLog("[texrep] scanned %u replacement files\n", static_cast<unsigned>(g_replaceMap.size()));
    const std::filesystem::path regPath = dir / "regions.txt"; // FEAT-T70
    if (std::filesystem::is_regular_file(regPath, ec))
    {
        if (FILE *f = std::fopen(regPath.string().c_str(), "r"))
        {
            char lineBuf[1024];
            uint32_t lineNo = 0u;
            while (std::fgets(lineBuf, sizeof(lineBuf), f))
            {
                ++lineNo;
                if (char *hashPos = std::strchr(lineBuf, '#'))
                    *hashPos = '\0';
                const char *p = lineBuf;
                while (*p && std::isspace(static_cast<unsigned char>(*p)))
                    ++p;
                if (*p == '\0')
                    continue;

                char *endPtr = nullptr;
                const unsigned long w = std::strtoul(p, &endPtr, 10);
                if (endPtr == p) { ps2xSafeLog("[texrep] regions.txt:%u: invalid width\n", lineNo); continue; }
                p = endPtr;
                const unsigned long h = std::strtoul(p, &endPtr, 10);
                if (endPtr == p) { ps2xSafeLog("[texrep] regions.txt:%u: invalid height\n", lineNo); continue; }
                p = endPtr;
                const unsigned long rows = std::strtoul(p, &endPtr, 10);
                if (endPtr == p) { ps2xSafeLog("[texrep] regions.txt:%u: invalid rows\n", lineNo); continue; }
                p = endPtr;
                while (*p && std::isspace(static_cast<unsigned char>(*p)))
                    ++p;
                const unsigned long long regHash = std::strtoull(p, &endPtr, 16);
                if (endPtr == p) { ps2xSafeLog("[texrep] regions.txt:%u: invalid hash\n", lineNo); continue; }
                p = endPtr;
                while (*p && std::isspace(static_cast<unsigned char>(*p)))
                    ++p;
                std::string fileStr(p);
                while (!fileStr.empty() && std::isspace(static_cast<unsigned char>(fileStr.back())))
                    fileStr.pop_back();

                if (w == 0ul || h == 0ul || rows == 0ul || rows > h || fileStr.empty())
                {
                    ps2xSafeLog("[texrep] regions.txt:%u: invalid entry\n", lineNo);
                    continue;
                }

                Rd6RegionEntry entry;
                entry.w = static_cast<uint32_t>(w);
                entry.h = static_cast<uint32_t>(h);
                entry.rows = static_cast<uint32_t>(rows);
                entry.hash = static_cast<uint64_t>(regHash);
                entry.displayFile = fileStr;
                const std::filesystem::path fp(fileStr);
                entry.fullPath = fp.is_relative() ? (dir / fp).string() : fp.string();

                const size_t idx = g_regionEntries.size();
                g_regionEntries.push_back(std::move(entry));
                const uint64_t sizeKey = (static_cast<uint64_t>(w) << 32u) | static_cast<uint64_t>(h);
                g_regionsBySize[sizeKey].push_back(idx);
            }
            std::fclose(f);
            if (!g_regionEntries.empty())
                ps2xSafeLog("[texrep] loaded %u region entries from regions.txt\n", static_cast<unsigned>(g_regionEntries.size()));
        }
    }
}

unsigned int rd6TryRegionReplace(uint64_t cid, uint32_t w, uint32_t h, const std::vector<uint8_t> &rgba) // FEAT-T70
{
    if (g_regionsBySize.empty())
        return 0u;
    const uint64_t sizeKey = (static_cast<uint64_t>(w) << 32u) | static_cast<uint64_t>(h);
    const auto sit = g_regionsBySize.find(sizeKey);
    if (sit == g_regionsBySize.end())
        return 0u;

    int matchIdx = -2;
    auto cit = g_regionCidCache.find(cid);
    if (cit != g_regionCidCache.end())
    {
        matchIdx = cit->second;
        if (matchIdx < 0)
            return 0u;
    }
    else
    {
        matchIdx = -1;
        uint32_t cachedRows = 0u;
        uint64_t cachedHash = 0ull;
        for (const size_t idx : sit->second)
        {
            const Rd6RegionEntry &entry = g_regionEntries[idx];
            if (entry.bad)
                continue;
            const size_t regionBytes = static_cast<size_t>(w) * static_cast<size_t>(entry.rows) * 4u;
            if (rgba.size() < regionBytes)
                continue;
            if (cachedRows != entry.rows)
            {
                cachedRows = entry.rows;
                cachedHash = fnv1a64(rgba.data(), regionBytes);
            }
            if (cachedHash == entry.hash)
            {
                matchIdx = static_cast<int>(idx);
                break;
            }
        }
        if (g_regionCidCache.size() > 65536u)
            g_regionCidCache.clear();
        g_regionCidCache.emplace(cid, matchIdx);
        if (matchIdx < 0)
            return 0u;
    }

    Rd6RegionEntry &entry = g_regionEntries[static_cast<size_t>(matchIdx)];
    if (entry.bad)
        return 0u;
    if (entry.glId != 0u) // FIX-T84
    {
        ++g_replacedSinceLog;
        return entry.glId;
    }

    Image img = LoadImage(entry.fullPath.c_str());
    if (img.data == nullptr || img.width <= 0 || img.height <= 0)
    {
        if (img.data != nullptr)
            UnloadImage(img);
        entry.bad = true;
        ps2xSafeLog("[texrep] region %s: failed to load %s\n", entry.displayFile.c_str(), entry.fullPath.c_str());
        return 0u;
    }

    const uint32_t iw = static_cast<uint32_t>(img.width);
    const uint32_t ih = static_cast<uint32_t>(img.height);
    const uint32_t s = (w > 0u) ? (iw / w) : 0u;
    if (s == 0u || (iw % w) != 0u || ih != entry.rows * s)
    {
        UnloadImage(img);
        entry.bad = true;
        ps2xSafeLog("[texrep] region %s: wrong size %ux%u (expected %ux%u * scale)\n",
                    entry.displayFile.c_str(), iw, ih, w, entry.rows);
        return 0u;
    }

    ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    const auto *srcPng = static_cast<const uint8_t *>(img.data);
    const uint32_t outW = w * s;
    const uint32_t outH = h * s;
    std::vector<uint8_t> out(static_cast<size_t>(outW) * static_cast<size_t>(outH) * 4u);

    const size_t topPixels = static_cast<size_t>(outW) * static_cast<size_t>(entry.rows * s);
    for (size_t i = 0; i < topPixels; ++i)
    {
        out[i * 4u + 0u] = srcPng[i * 4u + 0u];
        out[i * 4u + 1u] = srcPng[i * 4u + 1u];
        out[i * 4u + 2u] = srcPng[i * 4u + 2u];
        out[i * 4u + 3u] = static_cast<uint8_t>((static_cast<uint32_t>(srcPng[i * 4u + 3u]) + 1u) / 2u);
    }

    for (uint32_t oy = entry.rows * s; oy < outH; ++oy)
    {
        const uint32_t sy = oy / s;
        const uint8_t *srcRow = rgba.data() + static_cast<size_t>(sy) * w * 4u;
        uint8_t *dstRow = out.data() + static_cast<size_t>(oy) * outW * 4u;
        if (s == 1u)
        {
            std::memcpy(dstRow, srcRow, static_cast<size_t>(w) * 4u);
        }
        else
        {
            for (uint32_t sx = 0; sx < w; ++sx)
            {
                const uint8_t *sp = srcRow + static_cast<size_t>(sx) * 4u;
                for (uint32_t k = 0; k < s; ++k)
                {
                    uint8_t *dp = dstRow + (static_cast<size_t>(sx) * s + k) * 4u;
                    dp[0] = sp[0];
                    dp[1] = sp[1];
                    dp[2] = sp[2];
                    dp[3] = sp[3];
                }
            }
        }
    }

    UnloadImage(img);

    const unsigned int glId = rdgfx::createTextureRGBA8(out.data(), static_cast<int>(outW), static_cast<int>(outH));
    if (glId == 0u) // FIX-T84
    {
        entry.bad = true;
        return 0u;
    }
    rdgfx::generateMipmaps(glId, static_cast<int>(outW), static_cast<int>(outH));
    rdgfx::setTextureFilter(glId, true, rdgfx::TextureFilter::MipLinear);
    rdgfx::setTextureFilter(glId, false, rdgfx::TextureFilter::Linear);
    entry.glId = glId; // FIX-T84
    g_regionSharedGlIds.insert(glId); // FIX-T84
    if (!entry.loggedMatch)
    {
        entry.loggedMatch = true;
        ps2xSafeLog("[texrep] region match %s %ux%u scale=%u\n", entry.displayFile.c_str(), w, h, s);
        ps2xSafeLog("[texrep] region texture built %s %ux%u\n", entry.displayFile.c_str(), outW, outH); // FIX-T84
    }
    ++g_replacedSinceLog;
    return glId;
}

unsigned int rd6Upload(uint64_t cid, uint32_t w, uint32_t h, uint32_t psm, const std::vector<uint8_t> &rgba, bool allowDump = true)
{
    static const bool s_dump = []() {
        const char *e = std::getenv("PS2X_RD_TEXDUMP");
        return e && e[0] == '1';
    }();
    static std::unordered_set<uint64_t> s_rd6SeenBefore; // PROBE-E3c
    char idStr[24];
    std::snprintf(idStr, sizeof(idStr), "%016llx", static_cast<unsigned long long>(cid));
    const auto now = std::chrono::steady_clock::now(); // PROBE-E3c
    const uint64_t elapsedMs = static_cast<uint64_t>( // PROBE-E3c
        std::chrono::duration_cast<std::chrono::milliseconds>(now - s_processStartTime).count()); // PROBE-E3c
    if (s_dump && allowDump) // PROBE-E3c / FEAT-T70
    {
        if (elapsedMs < s_texdumpAfterMs) // PROBE-E3c
        {
            s_rd6SeenBefore.insert(cid); // PROBE-E3c
        }
        else if (s_rd6SeenBefore.find(cid) == s_rd6SeenBefore.end() && g_rd6Dumped < s_texdumpMax) // PROBE-E3c
        {
            ++g_rd6Dumped;
            std::error_code ec;
            std::filesystem::create_directories("logs/rdtex", ec);
            std::vector<uint8_t> copy(rgba);
            for (size_t i = 3; i < copy.size(); i += 4)
                copy[i] = static_cast<uint8_t>(std::min<uint32_t>(static_cast<uint32_t>(copy[i]) * 2u, 255u));
            Image img{copy.data(), static_cast<int>(w), static_cast<int>(h), 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
            char path[256];
            std::snprintf(path, sizeof(path), "logs/rdtex/%s_psm%u_%ux%u.png", idStr, static_cast<unsigned>(psm), w, h);
            ExportImage(img, path);

            // PROBE-E3c: raw alpha channel as-is into _a.png
            std::vector<uint8_t> alphaCopy(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);
            for (size_t i = 0; i < rgba.size(); i += 4)
            {
                const uint8_t a = rgba[i + 3];
                alphaCopy[i] = a;
                alphaCopy[i + 1] = a;
                alphaCopy[i + 2] = a;
                alphaCopy[i + 3] = 255;
            }
            Image imgA{alphaCopy.data(), static_cast<int>(w), static_cast<int>(h), 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
            char pathA[256];
            std::snprintf(pathA, sizeof(pathA), "logs/rdtex/%s_psm%u_%ux%u_a.png", idStr, static_cast<unsigned>(psm), w, h);
            ExportImage(imgA, pathA);
        }
    }
    if (!g_replaceScanned)
        rd6Scan();
    auto rit = g_replaceMap.find(idStr);
    if (rit != g_replaceMap.end() && g_replaceFailed.find(cid) == g_replaceFailed.end())
    {
        Image img = LoadImage(rit->second.c_str());
        if (img.data != nullptr && img.width > 0 && img.height > 0)
        {
            ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
            auto *p = static_cast<uint8_t *>(img.data);
            const size_t n = static_cast<size_t>(img.width) * static_cast<size_t>(img.height);
            for (size_t i = 0; i < n; ++i)
                p[i * 4 + 3] = static_cast<uint8_t>((static_cast<uint32_t>(p[i * 4 + 3]) + 1u) / 2u);
            const unsigned int glId = rdgfx::createTextureRGBA8(img.data, img.width, img.height); // RDG1
            rdgfx::generateMipmaps(glId, img.width, img.height); // RDG1
            rdgfx::setTextureFilter(glId, true, rdgfx::TextureFilter::MipLinear); // RDG1
            ps2xSafeLog("[texrep] %s <- %s (%dx%d)\n", idStr, rit->second.c_str(), img.width, img.height);
            UnloadImage(img);
            ++g_replacedSinceLog;
            noteGlIdMeta(glId, cid, w, h); // FEAT-T112
            return glId;
        }
        if (img.data != nullptr)
            UnloadImage(img);
        g_replaceFailed.insert(cid);
        ps2xSafeLog("[texrep] %s: failed to load %s, using decoded texture\n", idStr, rit->second.c_str());
    }
    if (const unsigned int regGlId = rd6TryRegionReplace(cid, w, h, rgba); regGlId != 0u) // FEAT-T70
    {
        noteGlIdMeta(regGlId, cid, w, h); // FEAT-T112
        return regGlId;
    }
    const unsigned int glId = rdgfx::createTextureRGBA8(rgba.data(), static_cast<int>(w), static_cast<int>(h)); // RDG1
    noteGlIdMeta(glId, cid, w, h); // FEAT-T112
    return glId;
}

struct RdTexKey // FEAT-RD3
{
    uint64_t tex0;
    uint64_t texa;
    bool operator==(const RdTexKey &o) const = default;
};

uint64_t fnv1a64(const void *data, size_t len, uint64_t seed) // FEAT-RD3
{
    const auto *p = static_cast<const uint8_t *>(data);
    uint64_t h = seed;
    for (size_t i = 0; i < len; ++i)
    {
        h ^= static_cast<uint64_t>(p[i]);
        h *= 1099511628211ull;
    }
    return h;
}

struct RdTexKeyHash // FEAT-RD3
{
    size_t operator()(const RdTexKey &k) const noexcept
    {
        uint64_t buf[2] = {k.tex0, k.texa};
        return static_cast<size_t>(fnv1a64(buf, sizeof(buf)));
    }
};

struct RdTexEntry // FEAT-RD3
{
    unsigned int glId = 0;
    uint64_t contentHash = 0;
    uint32_t lastFrame = 0;
    uint32_t lastCheckFrame = 0;
    uint64_t clutHash = 0; // FEAT-RD3c
    uint32_t firstFrame = 0; // FIX-MEM2
    uint32_t useFrames = 1;  // FIX-MEM2
};

struct RdClutKey // FEAT-RD3c
{
    uint32_t tbp0, tbw, psm, tw, th;
    bool operator==(const RdClutKey &o) const = default;
};

struct RdClutKeyHash // FEAT-RD3c
{
    size_t operator()(const RdClutKey &k) const noexcept { return static_cast<size_t>(fnv1a64(&k, sizeof(k))); }
};

struct RdClutNote // FEAT-RD3c
{
    uint16_t clut[512];
    uint32_t cpsm;
    uint32_t csa;
    uint64_t clutHash;
};

std::mutex g_clutMutex;                                                   // FEAT-RD3c
std::unordered_map<RdClutKey, RdClutNote, RdClutKeyHash> g_clutNotes;     // FEAT-RD3c
uint32_t g_notedClutSinceLog = 0;                                         // FEAT-RD3c
uint32_t g_fallbackClutSinceLog = 0;                                      // FEAT-RD3c

std::unordered_map<RdTexKey, RdTexEntry, RdTexKeyHash> g_texCache; // FEAT-RD3
std::atomic<uint32_t> g_texFrame{1u};                              // FEAT-RD3 / FIX-T95
uint32_t g_decodesSinceLog = 0;                                    // FEAT-RD3
uint32_t g_unsupportedSinceLog = 0;                                // FEAT-RD3
auto g_lastTexLog = std::chrono::steady_clock::now();              // FEAT-RD3

uint32_t rgba5551ToRgba8888(uint16_t c) // FEAT-RD3
{
    const uint32_t r = (static_cast<uint32_t>(c >> 0) & 0x1Fu) << 3;
    const uint32_t g = (static_cast<uint32_t>(c >> 5) & 0x1Fu) << 3;
    const uint32_t b = (static_cast<uint32_t>(c >> 10) & 0x1Fu) << 3;
    const uint32_t a = (static_cast<uint32_t>(c >> 15) & 0x01u) << 7;
    return r | (g << 8) | (b << 16) | (a << 24);
}

uint32_t applyTexa(uint64_t texa, uint8_t psm, uint32_t texel) // FEAT-RD3
{
    if (psm == GS_PSM_CT32)
        return texel;

    const uint8_t ta0 = static_cast<uint8_t>(texa & 0xFFull);
    const bool aem = ((texa >> 15) & 1ull) != 0ull;
    const uint8_t ta1 = static_cast<uint8_t>((texa >> 32) & 0xFFull);
    const bool rgbZero = (texel & 0x00FFFFFFu) == 0u;
    uint8_t a = static_cast<uint8_t>((texel >> 24) & 0xFFu);

    switch (psm)
    {
    case GS_PSM_CT24:
        a = (aem && rgbZero) ? 0u : ta0;
        break;
    case GS_PSM_CT16:
    case GS_PSM_CT16S:
        if ((a & 0x80u) != 0u)
            a = ta1;
        else
            a = (aem && rgbZero) ? 0u : ta0;
        break;
    default:
        break;
    }
    return (texel & 0x00FFFFFFu) | (static_cast<uint32_t>(a) << 24);
}

uint32_t swizzleClutIndexCSM1(uint32_t index) // FEAT-RD3
{
    return (index & ~0x18u) | ((index & 0x08u) << 1u) | ((index & 0x10u) >> 1u);
}

bool isIndexedPsm(uint8_t psm) // FEAT-RD3
{
    return psm == GS_PSM_T8 || psm == GS_PSM_T8H ||
           psm == GS_PSM_T4 || psm == GS_PSM_T4HL || psm == GS_PSM_T4HH;
}

bool isFourBitPsm(uint8_t psm) // FEAT-RD3
{
    return psm == GS_PSM_T4 || psm == GS_PSM_T4HL || psm == GS_PSM_T4HH;
}

bool isSupportedTex(uint8_t psm, uint8_t cpsm, uint8_t csm) // FEAT-RD3
{
    switch (psm)
    {
    case GS_PSM_CT32:
    case GS_PSM_CT24:
    case GS_PSM_CT16:
    case GS_PSM_CT16S:
        return true;
    case GS_PSM_T8:
    case GS_PSM_T8H:
    case GS_PSM_T4:
    case GS_PSM_T4HL:
    case GS_PSM_T4HH:
        if (csm != 0u)
            return false;
        return cpsm == GS_PSM_CT32 || cpsm == GS_PSM_CT24 || cpsm == GS_PSM_CT16 || cpsm == GS_PSM_CT16S; // FEAT-RD3b
    default:
        return false;
    }
}

void buildClutFrom512(uint64_t texa, uint32_t cpsm, uint32_t csa, bool fourBit, const uint16_t *clut512, uint32_t *clut) // FEAT-RD5
{
    const uint32_t count = fourBit ? 16u : 256u;
    const bool sixteen = (cpsm == GS_PSM_CT16 || cpsm == GS_PSM_CT16S);
    const uint32_t csaMask = sixteen ? 0x1Fu : 0x0Fu;
    const uint32_t clutBase = (csa & csaMask) << 4u;
    const uint32_t ciMask = sixteen ? 0x1FFu : 0xFFu;
    for (uint32_t s = 0; s < count; ++s)
    {
        const uint32_t si = fourBit ? (s & 15u) : s;
        const uint32_t ci = (clutBase + si) & ciMask;
        if (cpsm == GS_PSM_CT32)
        {
            const uint32_t raw = static_cast<uint32_t>(clut512[ci]) | (static_cast<uint32_t>(clut512[ci + 256u]) << 16u);
            clut[s] = applyTexa(texa, static_cast<uint8_t>(cpsm), raw);
        }
        else if (cpsm == GS_PSM_CT24)
        {
            const uint32_t raw = static_cast<uint32_t>(clut512[ci]) | (static_cast<uint32_t>(clut512[ci + 256u]) << 16u);
            clut[s] = applyTexa(texa, static_cast<uint8_t>(cpsm), raw & 0xFFFFFFu);
        }
        else
        {
            clut[s] = applyTexa(texa, static_cast<uint8_t>(cpsm), rgba5551ToRgba8888(clut512[ci]));
        }
    }
}

uint32_t decodeTexel(uint32_t raw, uint8_t psm, uint64_t texa, bool indexed, const uint32_t *clut) // FEAT-RD5
{
    if (indexed)
    {
        const uint32_t idx = isFourBitPsm(psm) ? (raw & 0x0Fu) : (raw & 0xFFu);
        return clut[idx];
    }
    if (psm == GS_PSM_CT16 || psm == GS_PSM_CT16S)
        return applyTexa(texa, psm, rgba5551ToRgba8888(static_cast<uint16_t>(raw)));
    return applyTexa(texa, psm, raw);
}

static const bool g_bulkDecode = []() { // FIX-RD73
    const char *e = std::getenv("PS2X_RD_BULKDECODE");
    return !(e && e[0] == '0');
}();

static const bool g_verifyDecode = []() { // FIX-RD73
    const char *e = std::getenv("PS2X_RD_VERIFYDECODE");
    return e && e[0] == '1';
}();

std::atomic<uint64_t> g_rdvfyOk{0ull};           // FIX-RD73
std::atomic<uint64_t> g_rdvfyBad{0ull};          // FIX-RD73
std::atomic<uint32_t> g_rdvfyMismatchLogs{0u};   // FIX-RD73

template <uint32_t PW, uint32_t PH, int Mode>
void bulkReadPageTiled(const uint16_t *table, const uint8_t *vram, uint32_t tbp0, uint32_t effTbw, uint32_t w, uint32_t h, uint32_t *outRaw) // FIX-RD73
{
    const uint32_t blockIdx = tbp0 & 31u;
    const uint32_t basePage = tbp0 >> 5u;
    const uint32_t pagesPerRow = (effTbw * 64u) / PW;
    for (uint32_t y0 = 0u; y0 < h; y0 += PH)
    {
        const uint32_t spanH = std::min<uint32_t>(PH, h - y0);
        const uint32_t rowBasePage = basePage + (y0 / PH) * pagesPerRow;
        for (uint32_t x0 = 0u; x0 < w; x0 += PW)
        {
            const uint32_t spanW = std::min<uint32_t>(PW, w - x0);
            const uint32_t page = (rowBasePage + (x0 / PW)) & 511u;
            const uint8_t *pagePtr = vram + static_cast<size_t>(page) * 8192u;
            for (uint32_t py = 0u; py < spanH; ++py)
            {
                const uint16_t *trow = &table[(static_cast<size_t>(blockIdx) * PH + py) * PW];
                uint32_t *dstRow = outRaw + static_cast<size_t>(y0 + py) * w + x0;
                for (uint32_t px = 0u; px < spanW; ++px)
                {
                    if constexpr (Mode == 0)
                    {
                        uint32_t v;
                        std::memcpy(&v, pagePtr + static_cast<size_t>(trow[px]) * 4u, 4);
                        dstRow[px] = v;
                    }
                    else if constexpr (Mode == 1)
                    {
                        uint32_t v;
                        std::memcpy(&v, pagePtr + static_cast<size_t>(trow[px]) * 4u, 4);
                        dstRow[px] = v & 0x00FFFFFFu;
                    }
                    else if constexpr (Mode == 2)
                    {
                        uint16_t v;
                        std::memcpy(&v, pagePtr + static_cast<size_t>(trow[px]) * 2u, 2);
                        dstRow[px] = v;
                    }
                    else if constexpr (Mode == 3)
                    {
                        dstRow[px] = pagePtr[trow[px]];
                    }
                    else if constexpr (Mode == 4)
                    {
                        const uint32_t pa = trow[px];
                        dstRow[px] = (pagePtr[pa >> 1u] >> ((pa & 1u) * 4u)) & 0x0Fu;
                    }
                    else if constexpr (Mode == 5)
                    {
                        dstRow[px] = pagePtr[static_cast<size_t>(trow[px]) * 4u + 3u];
                    }
                    else if constexpr (Mode == 6)
                    {
                        dstRow[px] = pagePtr[static_cast<size_t>(trow[px]) * 4u + 3u] & 0x0Fu;
                    }
                    else
                    {
                        dstRow[px] = (pagePtr[static_cast<size_t>(trow[px]) * 4u + 3u] >> 4u) & 0x0Fu;
                    }
                }
            }
        }
    }
}

bool bulkReadTextureRaw(const uint8_t *vram, uint8_t psm, uint32_t tbp0, uint32_t effTbw, uint32_t w, uint32_t h, uint32_t *outRaw) // FIX-RD73
{
    size_t entries = 0;
    static const uint16_t *s_tblC32 = GSMem::ExportPageTable(0, &entries);
    static const uint16_t *s_tblC16 = GSMem::ExportPageTable(2, &entries);
    static const uint16_t *s_tblC16S = GSMem::ExportPageTable(3, &entries);
    static const uint16_t *s_tblP8 = GSMem::ExportPageTable(6, &entries);
    static const uint16_t *s_tblP4 = GSMem::ExportPageTable(7, &entries);

    switch (psm)
    {
    case GS_PSM_CT32:
        if (!s_tblC32) return false;
        bulkReadPageTiled<64u, 32u, 0>(s_tblC32, vram, tbp0, effTbw, w, h, outRaw);
        return true;
    case GS_PSM_CT24:
        if (!s_tblC32) return false;
        bulkReadPageTiled<64u, 32u, 1>(s_tblC32, vram, tbp0, effTbw, w, h, outRaw);
        return true;
    case GS_PSM_CT16:
        if (!s_tblC16) return false;
        bulkReadPageTiled<64u, 64u, 2>(s_tblC16, vram, tbp0, effTbw, w, h, outRaw);
        return true;
    case GS_PSM_CT16S:
        if (!s_tblC16S) return false;
        bulkReadPageTiled<64u, 64u, 2>(s_tblC16S, vram, tbp0, effTbw, w, h, outRaw);
        return true;
    case GS_PSM_T8:
        if (!s_tblP8) return false;
        bulkReadPageTiled<128u, 64u, 3>(s_tblP8, vram, tbp0, effTbw, w, h, outRaw);
        return true;
    case GS_PSM_T4:
        if (!s_tblP4) return false;
        bulkReadPageTiled<128u, 128u, 4>(s_tblP4, vram, tbp0, effTbw, w, h, outRaw);
        return true;
    case GS_PSM_T8H:
        if (!s_tblC32) return false;
        bulkReadPageTiled<64u, 32u, 5>(s_tblC32, vram, tbp0, effTbw, w, h, outRaw);
        return true;
    case GS_PSM_T4HL:
        if (!s_tblC32) return false;
        bulkReadPageTiled<64u, 32u, 6>(s_tblC32, vram, tbp0, effTbw, w, h, outRaw);
        return true;
    case GS_PSM_T4HH:
        if (!s_tblC32) return false;
        bulkReadPageTiled<64u, 32u, 7>(s_tblC32, vram, tbp0, effTbw, w, h, outRaw);
        return true;
    default:
        return false;
    }
}

void readTextureRawOld(const uint8_t *vram, uint8_t psm, uint32_t tbp0, uint32_t effTbw, uint32_t w, uint32_t h, uint32_t *outRaw) // FIX-RD73
{
    GSMem::TexturePageCache pageCache;
    for (uint32_t y = 0; y < h; ++y)
    {
        for (uint32_t x = 0; x < w; ++x)
            outRaw[static_cast<size_t>(y) * w + x] = GSMem::ReadTexture(pageCache, vram, psm, tbp0, effTbw, x, y);
    }
}

void decodeTextureRaw(const uint8_t *vram, uint8_t psm, uint32_t tbp0, uint32_t effTbw, uint32_t tbw, uint32_t w, uint32_t h, uint32_t *outRaw) // FIX-RD73
{
    if (!g_bulkDecode)
    {
        readTextureRawOld(vram, psm, tbp0, effTbw, w, h, outRaw);
        return;
    }
    if (!bulkReadTextureRaw(vram, psm, tbp0, effTbw, w, h, outRaw))
    {
        readTextureRawOld(vram, psm, tbp0, effTbw, w, h, outRaw);
        return;
    }
    if (g_verifyDecode)
    {
        static thread_local std::vector<uint32_t> t_oldRaw;
        const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h);
        t_oldRaw.resize(n);
        readTextureRawOld(vram, psm, tbp0, effTbw, w, h, t_oldRaw.data());
        if (std::memcmp(outRaw, t_oldRaw.data(), n * sizeof(uint32_t)) != 0)
        {
            g_rdvfyBad.fetch_add(1ull, std::memory_order_relaxed);
            if (g_rdvfyMismatchLogs.load(std::memory_order_relaxed) < 20u &&
                g_rdvfyMismatchLogs.fetch_add(1u, std::memory_order_relaxed) < 20u)
            {
                ps2xSafeLog("[rdvfy] MISMATCH psm=%u w=%u h=%u tbw=%u tbp0=%u\n",
                            static_cast<unsigned>(psm), static_cast<unsigned>(w),
                            static_cast<unsigned>(h), static_cast<unsigned>(tbw),
                            static_cast<unsigned>(tbp0));
            }
            std::memcpy(outRaw, t_oldRaw.data(), n * sizeof(uint32_t));
        }
        else
        {
            g_rdvfyOk.fetch_add(1ull, std::memory_order_relaxed);
        }
    }
}

static const bool g_forceClutSync = []() { // FIX-RD77
    const char *e = std::getenv("PS2X_RD_CLUTSYNC");
    return e && e[0] == '1';
}();

constexpr uint32_t kFastSets = 2048u; // FEAT-RD45: 2-way set-associative (4096 entries)
struct RdFastEntry // FEAT-RD5c / FEAT-RD45
{
    uint64_t tex0Key = 0, texa = 0, contentId = 0, clutHash = 0;
    uint32_t vramGen = 0, pageSum = 0, clutGen = 0, first = 0, last = 0, cp = 0;
    bool indexed = false, vramClut = false, valid = false; // FIX-RD77
};
RdFastEntry g_fastCache[kFastSets][2]; // FEAT-RD45 GS thread only
uint8_t g_fastRepl[kFastSets] = {};    // FEAT-RD45

inline uint64_t getClutHashFast(const uint16_t *clut512) // FEAT-RD45: O(1) cached CRC32 of clut512 per g_rdClutGen
{
    if (!clut512)
        return 0ull;
    static const uint16_t *s_lastPtr = nullptr;
    static uint32_t s_lastGen = 0xFFFFFFFFu;
    static uint64_t s_lastHash = 0ull;
    if (clut512 == s_lastPtr && g_rdClutGen == s_lastGen)
        return s_lastHash;
    uint64_t c0 = 0xFFFFFFFFull, c1 = 0x12345678ull;
    const uint8_t *cp8 = reinterpret_cast<const uint8_t *>(clut512);
    for (uint32_t i = 0; i < 1024u; i += 16u)
    {
        uint64_t a, b;
        std::memcpy(&a, cp8 + i, 8);
        std::memcpy(&b, cp8 + i + 8, 8);
        c0 = _mm_crc32_u64(c0, a);
        c1 = _mm_crc32_u64(c1, b);
    }
    s_lastPtr = clut512;
    s_lastGen = g_rdClutGen;
    s_lastHash = (c0 << 32) | (c1 & 0xFFFFFFFFull);
    return s_lastHash;
}

void writeSerialRing(uint32_t serial, uint64_t contentId) // FEAT-RD5
{
    RdSerialSlot &slot = rdRingSlot(g_serialRing3d, g_serialRing2d, serial); // FIX-RD72
    slot.serial.store(0u, std::memory_order_release);
    slot.contentId.store(contentId, std::memory_order_relaxed);
    slot.serial.store(serial, std::memory_order_release);
}
void storeFast(uint32_t setIdx, uint64_t tex0Key, uint64_t texa, uint64_t cid, uint32_t first, uint32_t last, uint32_t cp, bool indexed, bool vramClut, uint64_t clutHash) // FEAT-RD5c / FEAT-RD45 / FIX-RD77
{
    uint32_t way = 0u;
    if (g_fastCache[setIdx][0].valid && g_fastCache[setIdx][0].tex0Key == tex0Key && g_fastCache[setIdx][0].texa == texa)
        way = 0u;
    else if (g_fastCache[setIdx][1].valid && g_fastCache[setIdx][1].tex0Key == tex0Key && g_fastCache[setIdx][1].texa == texa)
        way = 1u;
    else if (!g_fastCache[setIdx][0].valid)
        way = 0u;
    else if (!g_fastCache[setIdx][1].valid)
        way = 1u;
    else
    {
        way = g_fastRepl[setIdx] & 1u;
        g_fastRepl[setIdx] ^= 1u;
    }
    RdFastEntry &e = g_fastCache[setIdx][way];
    e.tex0Key = tex0Key; e.texa = texa; e.contentId = cid; e.clutHash = clutHash;
    e.first = first; e.last = last; e.cp = cp; e.indexed = indexed; e.vramClut = vramClut; e.clutGen = g_rdClutGen; e.vramGen = g_rdVramGen; // FIX-RD77
    uint32_t sum = 0;
    for (uint32_t p = first; p <= last; ++p)
        sum += g_rdPageGen[p];
    if (vramClut) // FIX-RD77
        sum += g_rdPageGen[cp];
    e.pageSum = sum;
    e.valid = true;
}

// PROBE-BT1: black texture diagnostic probe (PS2X_RD_BLACKTEX=1)
static const bool g_probeBt1 = []() {
    const char *e = std::getenv("PS2X_RD_BLACKTEX");
    return e && e[0] == '1';
}();

struct Bt1Info // PROBE-BT1
{
    uint32_t w = 0u;
    uint32_t h = 0u;
    uint64_t clutHash = 0ull;
    bool isBlack = false;
    bool clutNoted = false;
    bool clutAllZero = false;
};

std::mutex g_bt1Mutex;                                      // PROBE-BT1
std::unordered_map<uint64_t, bool> g_bt1LastWasBlack;       // PROBE-BT1
std::unordered_map<uint64_t, Bt1Info> g_bt1CidInfo;         // PROBE-BT1
std::unordered_map<unsigned int, Bt1Info> g_bt1GlInfo;      // PROBE-BT1
std::atomic<uint32_t> g_bt1Lines{0u};                       // PROBE-BT1
std::atomic<uint32_t> g_bt1CntNote{0u};                     // PROBE-BT1
std::atomic<uint32_t> g_bt1CntFallback{0u};                 // PROBE-BT1
std::atomic<uint32_t> g_bt1CntReuse{0u};                    // PROBE-BT1
std::atomic<uint32_t> g_bt1CntChanged{0u};                  // PROBE-BT1
std::atomic<uint32_t> g_bt2Lines{0u};                       // PROBE-BT2
std::atomic<uint32_t> g_bt2Miss[3][5]{};                    // PROBE-BT2: [0=3D, 1=2D, 2=unk][A..E]
static thread_local int g_bt2Kind = -1;                     // PROBE-BT2: 0=3D, 1=2D, -1=unknown

void computeTexPageRange(uint8_t psm, uint32_t w, uint32_t h, uint32_t tbw, uint32_t tbp0, uint32_t cbp,
                         uint32_t &fpFirst, uint32_t &fpLast, uint32_t &fpCp) // PROBE-BT1
{
    uint32_t pageH = 32u, bppNum = 4u, bppDen = 1u;
    switch (psm)
    {
    case GS_PSM_CT16: case GS_PSM_CT16S: pageH = 64u; bppNum = 2u; break;
    case GS_PSM_T8: pageH = 64u; bppNum = 1u; break;
    case GS_PSM_T4: pageH = 128u; bppNum = 1u; bppDen = 2u; break;
    default: break;
    }
    const uint32_t rows = ((h + pageH - 1u) / pageH) * pageH;
    const uint32_t widthPx = std::max<uint32_t>(std::max<uint32_t>(tbw, 1u) * 64u, w);
    const uint64_t bytes = (static_cast<uint64_t>(widthPx) * rows * bppNum + bppDen - 1u) / bppDen;
    fpFirst = std::min<uint32_t>((tbp0 * 256u) / 8192u, 511u);
    fpLast = std::min<uint32_t>(static_cast<uint32_t>((static_cast<uint64_t>(tbp0) * 256u + bytes - 1u) / 8192u), 511u);
    if (fpLast < fpFirst)
        fpLast = fpFirst;
    fpCp = std::min<uint32_t>((cbp * 256u) / 8192u, 511u);
}

uint32_t bt1PageGenSum(uint8_t psm, uint32_t w, uint32_t h, uint32_t tbw, uint32_t tbp0, uint32_t cbp, bool indexed) // PROBE-BT1
{
    uint32_t fpFirst = 0u, fpLast = 0u, fpCp = 0u;
    computeTexPageRange(psm, w, h, tbw, tbp0, cbp, fpFirst, fpLast, fpCp);
    uint32_t sum = 0u;
    for (uint32_t p = fpFirst; p <= fpLast; ++p)
        sum += g_rdPageGen[p];
    if (indexed)
        sum += g_rdPageGen[fpCp];
    return sum;
}

bool bt1IsRgbaBlack(const uint8_t *rgba, uint32_t w, uint32_t h) // PROBE-BT1
{
    if (w < 16u || h < 16u)
        return false;
    const auto *px = reinterpret_cast<const uint32_t *>(rgba);
    const size_t total = static_cast<size_t>(w) * static_cast<size_t>(h);
    size_t sampled = 0u, nonBlack = 0u;
    for (size_t i = 0u; i < total; i += 4u)
    {
        ++sampled;
        if ((px[i] & 0x00FFFFFFu) != 0u)
            ++nonBlack;
    }
    return sampled > 0u && (nonBlack * 50u) < sampled;
}

bool bt1ClutAllZero(bool indexed, const uint32_t *clut) // PROBE-BT1
{
    if (!indexed)
        return false;
    for (uint32_t i = 0u; i < 256u; ++i)
    {
        if (clut[i] != 0u)
            return false;
    }
    return true;
}

void bt1LogLine(const char *pathName, uint64_t tex0, uint8_t psm, uint32_t w, uint32_t h,
                uint32_t tbp0, uint32_t cbp, uint8_t cpsm, bool indexed, bool clutNoted,
                uint64_t clutHash, bool clutAllZero, uint32_t serial, uint32_t pageGenSum) // PROBE-BT1
{
    if (g_bt1Lines.load(std::memory_order_relaxed) < 60u &&
        g_bt1Lines.fetch_add(1u, std::memory_order_relaxed) < 60u)
    {
        ps2xSafeLog("[rdbt] path=%s tex0=%llx psm=%u %ux%u tbp0=%u cbp=%u cpsm=%u indexed=%d clutNoted=%d clutHash=%llx clutAllZero=%d serial=%u g_rdPageGen_sum=%u vramGen=%u\n",
                    pathName, static_cast<unsigned long long>(tex0), static_cast<unsigned>(psm),
                    static_cast<unsigned>(w), static_cast<unsigned>(h),
                    static_cast<unsigned>(tbp0), static_cast<unsigned>(cbp), static_cast<unsigned>(cpsm),
                    indexed ? 1 : 0, clutNoted ? 1 : 0, static_cast<unsigned long long>(clutHash),
                    clutAllZero ? 1 : 0, static_cast<unsigned>(serial),
                    static_cast<unsigned>(pageGenSum), static_cast<unsigned>(g_rdVramGen));
    }
}

void bt1Report(const char *pathName, std::atomic<uint32_t> &counter, bool checkChanged,
               uint64_t tex0, uint64_t tex0Key, uint8_t psm, uint32_t w, uint32_t h,
               uint32_t tbp0, uint32_t cbp, uint8_t cpsm, bool indexed, bool clutNoted,
               uint64_t clutHash, bool clutAllZero, uint32_t serial, uint32_t pageGenSum, bool isBlack) // PROBE-BT1
{
    if (!isBlack)
    {
        if (checkChanged)
        {
            std::lock_guard<std::mutex> lk(g_bt1Mutex);
            if (g_bt1LastWasBlack.size() > 16384u)
                g_bt1LastWasBlack.clear();
            g_bt1LastWasBlack[tex0Key] = false;
        }
        return;
    }

    counter.fetch_add(1u, std::memory_order_relaxed);
    bt1LogLine(pathName, tex0, psm, w, h, tbp0, cbp, cpsm, indexed, clutNoted, clutHash, clutAllZero, serial, pageGenSum);

    if (checkChanged)
    {
        bool becameBlack = false;
        {
            std::lock_guard<std::mutex> lk(g_bt1Mutex);
            auto it = g_bt1LastWasBlack.find(tex0Key);
            if (it != g_bt1LastWasBlack.end() && !it->second)
                becameBlack = true;
            if (g_bt1LastWasBlack.size() > 16384u)
                g_bt1LastWasBlack.clear();
            g_bt1LastWasBlack[tex0Key] = true;
        }
        if (becameBlack)
        {
            g_bt1CntChanged.fetch_add(1u, std::memory_order_relaxed);
            bt1LogLine("changed", tex0, psm, w, h, tbp0, cbp, cpsm, indexed, clutNoted, clutHash, clutAllZero, serial, pageGenSum);
        }
    }
}

void bt1ReportReuseCid(uint64_t cid, uint64_t tex0, uint64_t tex0Key, uint8_t psm,
                       uint32_t tbp0, uint32_t tbw, uint32_t cbp, uint8_t cpsm,
                       bool indexed, uint32_t serial) // PROBE-BT1
{
    Bt1Info info;
    {
        std::lock_guard<std::mutex> lk(g_bt1Mutex);
        auto it = g_bt1CidInfo.find(cid);
        if (it == g_bt1CidInfo.end())
            return;
        info = it->second;
    }
    if (!info.isBlack || info.w < 16u || info.h < 16u)
        return;
    const uint32_t pageSum = bt1PageGenSum(psm, info.w, info.h, tbw, tbp0, cbp, indexed);
    bt1Report("reuse", g_bt1CntReuse, false, tex0, tex0Key, psm, info.w, info.h, tbp0, cbp, cpsm,
              indexed, info.clutNoted, info.clutHash, info.clutAllZero, serial, pageSum, true);
}

// PROBE-RTT0B: per-texture RT sync attribution (PS2X_RD_RTTLOG=1 + logs/gslog_go.flag)
static const bool g_probeRtt0b = []() { // PROBE-RTT0B
    const char *e = std::getenv("PS2X_RD_RTTLOG");
    return e && e[0] == '1';
}();

struct Rtt0bKey // PROBE-RTT0B
{
    uint32_t tbp0, tbw, psm, tw, th, cbp;
    int clut;
    bool operator==(const Rtt0bKey &o) const = default;
};

struct Rtt0bKeyHash // PROBE-RTT0B
{
    size_t operator()(const Rtt0bKey &k) const noexcept { return static_cast<size_t>(fnv1a64(&k, sizeof(k))); }
};

struct Rtt0bVal // PROBE-RTT0B
{
    uint32_t count = 0u;
    uint64_t totalBytes = 0ull;
    uint32_t minPage = 512u;
    uint32_t maxPage = 0u;
};

std::mutex g_rtt0bMutex;                                               // PROBE-RTT0B
std::unordered_map<Rtt0bKey, Rtt0bVal, Rtt0bKeyHash> g_rtt0bMap;       // PROBE-RTT0B

void rtt0bRecord(uint32_t tbp0, uint32_t tbw, uint32_t psm, uint32_t tw, uint32_t th, uint32_t cbp,
                 int clut, uint32_t fpFirst, uint32_t fpLast, uint32_t bytes) // PROBE-RTT0B
{
    if (!g_probeRtt0b)
        return;
    std::lock_guard<std::mutex> lk(g_rtt0bMutex);
    Rtt0bVal &v = g_rtt0bMap[Rtt0bKey{tbp0, tbw, psm, tw, th, cbp, clut}];
    ++v.count;
    v.totalBytes += bytes;
    if (fpFirst < v.minPage)
        v.minPage = fpFirst;
    if (fpLast > v.maxPage)
        v.maxPage = fpLast;
}

// PROBE-IP2 / PROBE-IP2b: texture save for chosen TBPs (PS2X_RD_TEXSAVE=2e40,3240,3640)
struct Ip2TexSaveTarget // PROBE-IP2
{
    uint32_t tbp = 0u;
    uint32_t count = 0u;
    std::chrono::steady_clock::time_point lastSave{};
    std::chrono::steady_clock::time_point lastReq{}; // PROBE-IP2b
};

static std::vector<Ip2TexSaveTarget> s_ip2TexTargets = []() { // PROBE-IP2
    std::vector<Ip2TexSaveTarget> out;
    const char *e = std::getenv("PS2X_RD_TEXSAVE");
    if (!e || !*e)
        return out;
    const char *p = e;
    while (*p)
    {
        while (*p == ',' || *p == ' ' || *p == '\t')
            ++p;
        if (!*p)
            break;
        char *end = nullptr;
        const unsigned long val = std::strtoul(p, &end, 16);
        if (end != p)
        {
            out.push_back(Ip2TexSaveTarget{static_cast<uint32_t>(val), 0u, {}});
            p = end;
        }
        else
        {
            while (*p && *p != ',')
                ++p;
        }
    }
    return out;
}();

static const bool s_ip2TexSaveOn = !s_ip2TexTargets.empty(); // PROBE-IP2
static const bool s_tn1ClutLog = []() { // PROBE-TN1
    const char *e = std::getenv("PS2X_RD_CLUTLOG");
    return e && e[0] == '1';
}();
static std::mutex s_tn1ClutLogMutex; // PROBE-TN1
static std::unordered_map<uint32_t, std::chrono::steady_clock::time_point> s_tn1LastLogByTbp; // PROBE-TN1

static bool ip2MatchesTbp(uint32_t tbp0); // PROBE-TN1

static void tn1MaybeLog4BitClut(uint64_t tex0, uint64_t texa, const uint8_t *vram, const uint16_t *clut512,
                                uint32_t tbp0, uint8_t psm, uint32_t cbp, uint8_t cpsm, uint8_t csm, uint8_t csa) // PROBE-TN1
{
    if (!isFourBitPsm(psm))
        return;
    if (!s_tn1ClutLog && !(s_ip2TexSaveOn && ip2MatchesTbp(tbp0)))
        return;

    {
        std::lock_guard<std::mutex> lk(s_tn1ClutLogMutex);
        const auto now = std::chrono::steady_clock::now();
        auto &last = s_tn1LastLogByTbp[tbp0];
        if (last != std::chrono::steady_clock::time_point{} &&
            std::chrono::duration_cast<std::chrono::seconds>(now - last).count() < 1)
        {
            return;
        }
        last = now;
    }

    const uint8_t cld = static_cast<uint8_t>((tex0 >> 61) & 0x7ull);
    uint32_t clut[256] = {};
    const char *activeClutSrc = "none";
    if (clut512)
    {
        buildClutFrom512(texa, cpsm, csa, true, clut512, clut);
        activeClutSrc = "GS-CPU m_clut";
    }
    else if (vram)
    {
        GSMem::TexturePageCache pageCache;
        const bool sixteenBit = (cpsm == GS_PSM_CT16 || cpsm == GS_PSM_CT16S);
        for (uint32_t i = 0; i < 16u; ++i)
        {
            const uint32_t raw = GSMem::ReadTexture(pageCache, vram, cpsm, cbp, 1u, i & 0x0Fu, i >> 4u);
            if (sixteenBit)
                clut[i] = applyTexa(texa, cpsm, rgba5551ToRgba8888(static_cast<uint16_t>(raw)));
            else if (cpsm == GS_PSM_CT24)
                clut[i] = applyTexa(texa, cpsm, raw & 0xFFFFFFu);
            else
                clut[i] = raw;
        }
        activeClutSrc = "rd_texture vram(cbp)";
    }

    char hexBuf[256] = {};
    int pos = 0;
    for (int i = 0; i < 16; ++i)
    {
        pos += std::snprintf(hexBuf + pos, sizeof(hexBuf) - pos, "%s%08x", (i > 0 ? " " : ""), clut[i]);
    }

    ps2xSafeLog("[clutlog] tbp=0x%04x psm=0x%02x cbp=0x%04x cpsm=0x%x csm=%d csa=%d cld=%d | activeClutSrc=%s | e0..e15 = %s\n",
                tbp0, static_cast<unsigned>(psm), cbp, static_cast<unsigned>(cpsm),
                static_cast<int>(csm), static_cast<int>(csa), static_cast<int>(cld),
                activeClutSrc, hexBuf);

    if (clut512)
    {
        uint32_t full256[256] = {};
        buildClutFrom512(texa, cpsm, 0u, false, clut512, full256);
        const bool sixteen = (cpsm == GS_PSM_CT16 || cpsm == GS_PSM_CT16S);
        const uint32_t csaMask = sixteen ? 0x1Fu : 0x0Fu;
        const uint32_t off = ((static_cast<uint32_t>(csa) & csaMask) << 4u) & 0xFFu;
        bool diff = false;
        for (uint32_t i = 0; i < 16u; ++i)
        {
            if (full256[(off + i) & 0xFFu] != clut[i])
            {
                diff = true;
                break;
            }
        }
        if (diff)
        {
            char csaBuf[256] = {};
            int cpos = 0;
            for (uint32_t i = 0; i < 16u; ++i)
                cpos += std::snprintf(csaBuf + cpos, sizeof(csaBuf) - cpos, "%s%08x", (i > 0 ? " " : ""), full256[(off + i) & 0xFFu]);
            ps2xSafeLog("[clutlog] csa*16(256-entry) e0..e15 = %s\n", csaBuf);
        }
    }

    ps2xTn1DumpClutHistory();
}
static std::mutex s_ip2TexMutex;                             // PROBE-IP2
static const std::chrono::steady_clock::time_point s_ip2TexStart = std::chrono::steady_clock::now(); // PROBE-IP2b

static bool ip2MatchesTbp(uint32_t tbp0) // PROBE-IP2
{
    for (const auto &t : s_ip2TexTargets)
    {
        if (t.tbp == tbp0)
            return true;
    }
    return false;
}

static bool ip2VramAllZero(const uint8_t *vram, uint8_t psm, uint32_t tbp0, uint32_t tbw, uint32_t w, uint32_t h) // PROBE-IP2
{
    if (!vram)
        return true;
    const uint32_t effTbw = std::max<uint32_t>(tbw, 1u);
    const uint32_t spanW = std::max<uint32_t>(w, effTbw * 64u);
    uint64_t bytes = 0ull;
    switch (psm)
    {
    case GS_PSM_T4:
    case GS_PSM_T4HL:
    case GS_PSM_T4HH:
        bytes = (static_cast<uint64_t>(spanW) * h + 1ull) / 2ull;
        break;
    case GS_PSM_T8:
    case GS_PSM_T8H:
        bytes = static_cast<uint64_t>(spanW) * h;
        break;
    case GS_PSM_CT16:
    case GS_PSM_CT16S:
        bytes = static_cast<uint64_t>(spanW) * h * 2ull;
        break;
    default:
        bytes = static_cast<uint64_t>(spanW) * h * 4ull;
        break;
    }
    constexpr uint64_t kVramBytes = 4ull * 1024ull * 1024ull;
    const uint64_t startByte = static_cast<uint64_t>(tbp0) * 256ull;
    if (startByte >= kVramBytes)
        return true;
    const uint64_t endByte = std::min<uint64_t>(kVramBytes, startByte + std::max<uint64_t>(bytes, 4ull));
    for (uint64_t off = startByte; off + 4ull <= endByte; off += 4ull)
    {
        uint32_t word = 0u;
        std::memcpy(&word, vram + off, 4u);
        if (word != 0u)
            return false;
    }
    return true;
}

static void ip2WriteBmp32(const char *path, uint32_t w, uint32_t h, const uint8_t *rgba) // PROBE-IP2
{
    FILE *f = std::fopen(path, "wb");
    if (!f)
        return;
    const uint32_t pixelBytes = w * h * 4u;
    const uint32_t fileSize = 54u + pixelBytes;
    uint8_t hdr[54] = {};
    hdr[0] = 'B';
    hdr[1] = 'M';
    std::memcpy(hdr + 2, &fileSize, 4);
    const uint32_t dataOff = 54u;
    std::memcpy(hdr + 10, &dataOff, 4);
    const uint32_t dibSize = 40u;
    std::memcpy(hdr + 14, &dibSize, 4);
    const int32_t bw = static_cast<int32_t>(w);
    const int32_t bh = static_cast<int32_t>(h);
    std::memcpy(hdr + 18, &bw, 4);
    std::memcpy(hdr + 22, &bh, 4);
    const uint16_t planes = 1u;
    const uint16_t bpp = 32u;
    std::memcpy(hdr + 26, &planes, 2);
    std::memcpy(hdr + 28, &bpp, 2);
    std::memcpy(hdr + 34, &pixelBytes, 4);
    std::fwrite(hdr, 1, sizeof(hdr), f);

    std::vector<uint8_t> row(static_cast<size_t>(w) * 4u);
    for (int32_t y = static_cast<int32_t>(h) - 1; y >= 0; --y)
    {
        const uint8_t *src = rgba + static_cast<size_t>(y) * w * 4u;
        for (uint32_t x = 0u; x < w; ++x)
        {
            row[x * 4u + 0u] = src[x * 4u + 2u];
            row[x * 4u + 1u] = src[x * 4u + 1u];
            row[x * 4u + 2u] = src[x * 4u + 0u];
            row[x * 4u + 3u] = src[x * 4u + 3u];
        }
        std::fwrite(row.data(), 1, row.size(), f);
    }
    std::fclose(f);
}

static void ip2MaybeTexSave(uint32_t tbp0, uint32_t tbw, uint8_t psm, uint32_t w, uint32_t h,
                            uint32_t cbp, const uint8_t *rgba, const uint8_t *vram) // PROBE-IP2
{
    if (!s_ip2TexSaveOn || !rgba || w == 0u || h == 0u)
        return;

    long long hostMs = 0ll; // PROBE-IP2b
    {
        std::lock_guard<std::mutex> lk(s_ip2TexMutex);
        Ip2TexSaveTarget *target = nullptr;
        for (auto &t : s_ip2TexTargets)
        {
            if (t.tbp == tbp0)
            {
                target = &t;
                break;
            }
        }
        if (!target)
            return;
        const auto now = std::chrono::steady_clock::now();
        if (target->lastReq != std::chrono::steady_clock::time_point{} &&
            std::chrono::duration_cast<std::chrono::seconds>(now - target->lastReq).count() >= 8) // PROBE-IP2b
        {
            target->count = 0u;
        }
        target->lastReq = now; // PROBE-IP2b
        if (target->count >= 12u)
            return;
        if (target->count > 0u &&
            std::chrono::duration_cast<std::chrono::seconds>(now - target->lastSave).count() < 1)
        {
            return;
        }
        target->lastSave = now;
        ++target->count;
        hostMs = static_cast<long long>(
            std::chrono::duration_cast<std::chrono::milliseconds>(now - s_ip2TexStart).count()); // PROBE-IP2b
    }

    const size_t totalBytes = static_cast<size_t>(w) * static_cast<size_t>(h) * 4u;
    bool allZero = true;
    for (size_t i = 0u; i < totalBytes; ++i)
    {
        if (rgba[i] != 0u)
        {
            allZero = false;
            break;
        }
    }
    const bool vramAllZero = ip2VramAllZero(vram, psm, tbp0, tbw, w, h);

    std::error_code ec;
    std::filesystem::create_directories("logs/texdump", ec);
    char path[256];
    std::snprintf(path, sizeof(path), "logs/texdump/tbp%04x_%ux%u_psm%02x_t%lld.bmp",
                  tbp0, w, h, static_cast<unsigned>(psm), hostMs); // PROBE-IP2b
    ip2WriteBmp32(path, w, h, rgba);

    ps2xSafeLog("[texsave] tbp=0x%04x psm=0x%02x %ux%u clut=0x%x allzero=%d vram_allzero=%d\n",
                tbp0, static_cast<unsigned>(psm), w, h, cbp,
                allZero ? 1 : 0, vramAllZero ? 1 : 0);
}
} // namespace

void ps2xRdBt2SetKind(int kind) // PROBE-BT2
{
    if (!g_probeBt1)
        return;
    g_bt2Kind = kind;
}

void ps2xRdNoteClut(uint32_t tbp0, uint32_t tbw, uint32_t psm, uint32_t tw, uint32_t th, uint32_t cpsm, uint32_t csa, const uint16_t *clut512) // FEAT-RD3c
{
    RdClutNote n;
    std::memcpy(n.clut, clut512, sizeof(n.clut));
    n.cpsm = cpsm;
    n.csa = csa;
    n.clutHash = fnv1a64(n.clut, sizeof(n.clut));
    n.clutHash = fnv1a64(&cpsm, sizeof(cpsm), n.clutHash);
    n.clutHash = fnv1a64(&csa, sizeof(csa), n.clutHash);
    std::lock_guard<std::mutex> lk(g_clutMutex);
    g_clutNotes[RdClutKey{tbp0, tbw, psm, tw, th}] = n;
}

void ps2xRdSetVram(const uint8_t *vram) // FEAT-RD3
{
    g_rdVram.store(vram, std::memory_order_release);
}

static inline bool probeMemLogOn() // PROBE-T93
{
    static const bool s_on = []() {
        const char *e = std::getenv("PS2X_MEM_LOG");
        return e && e[0] == '1';
    }();
    return s_on;
}

static void probeLogMemBlock() // PROBE-T93 / PROBE-T94
{
    ps2xRdMemProbeLogProc(); // PROBE-T94

    const size_t tcCnt = g_texCache.size();
    const size_t tcBytes = tcCnt * (sizeof(RdTexKey) + sizeof(RdTexEntry) + 32u) +
                           g_texCache.bucket_count() * sizeof(void *);
    const size_t gcCnt = g_glByContentId.size();
    const size_t gcBytes = gcCnt * (sizeof(uint64_t) + sizeof(RdContentGl) + 32u) +
                           g_glByContentId.bucket_count() * sizeof(void *);
    size_t tuCnt = 0u, tuBytes = 0u;
    {
        std::lock_guard<std::mutex> lk(s_texUseMutex);
        tuCnt = s_texUses.size();
        tuBytes = tuCnt * (sizeof(uint64_t) + sizeof(RdTexUseEntry) + 32u) +
                  s_texUses.bucket_count() * sizeof(void *);
    }
    size_t cmCnt = 0u, cmBytes = 0u;
    {
        std::lock_guard<std::mutex> lk(g_contentMutex);
        cmCnt = g_contentMap.size();
        cmBytes = cmCnt * (sizeof(uint64_t) + sizeof(RdContentEntry) + 32u) +
                  g_contentMap.bucket_count() * sizeof(void *);
        for (const auto &kv : g_contentMap)
            cmBytes += kv.second.rgba.capacity();
    }
    size_t cnCnt = 0u, cnBytes = 0u;
    {
        std::lock_guard<std::mutex> lk(g_clutMutex);
        cnCnt = g_clutNotes.size();
        cnBytes = cnCnt * (sizeof(RdClutKey) + sizeof(RdClutNote) + 32u) +
                  g_clutNotes.bucket_count() * sizeof(void *);
    }
    size_t otherCnt = g_replaceMap.size() + g_replaceFailed.size() + g_regionEntries.size() +
                      g_regionsBySize.size() + g_regionCidCache.size() + g_regionSharedGlIds.size();
    size_t otherBytes = g_replaceMap.size() * (sizeof(std::string) * 2u + 32u) +
                        g_replaceFailed.size() * (sizeof(uint64_t) + 24u) +
                        g_regionEntries.capacity() * sizeof(Rd6RegionEntry) +
                        g_regionsBySize.size() * (sizeof(uint64_t) + sizeof(std::vector<size_t>) + 32u) +
                        g_regionCidCache.size() * (sizeof(uint64_t) + sizeof(int) + 32u) +
                        g_regionSharedGlIds.size() * (sizeof(unsigned int) + 24u);
    for (const auto &kv : g_replaceMap)
        otherBytes += kv.first.capacity() + kv.second.capacity();
    for (const auto &re : g_regionEntries)
        otherBytes += re.displayFile.capacity() + re.fullPath.capacity();
    for (const auto &kv : g_regionsBySize)
        otherBytes += kv.second.capacity() * sizeof(size_t);

    ps2xSafeLog("[mem] tex: texCache=%zu(%.1fKB) glCid=%zu(%.1fKB) texUses=%zu(%.1fKB) contentMap=%zu(%.1fMB) erased=%llu oneshotFreed=%llu clutNotes=%zu(%.1fKB) other=%zu(%.1fKB)\n", // FIX-MEM2
                tcCnt, static_cast<double>(tcBytes) / 1024.0,
                gcCnt, static_cast<double>(gcBytes) / 1024.0,
                tuCnt, static_cast<double>(tuBytes) / 1024.0,
                cmCnt, static_cast<double>(cmBytes) / (1024.0 * 1024.0),
                static_cast<unsigned long long>(g_contentErasedTotal.load(std::memory_order_relaxed)),
                static_cast<unsigned long long>(g_texOneshotFreedTotal.load(std::memory_order_relaxed)), // FIX-MEM2
                cnCnt, static_cast<double>(cnBytes) / 1024.0,
                otherCnt, static_cast<double>(otherBytes) / 1024.0);

    char stageBuf[128]{};
    if (ps2xRdSceneryStageName(stageBuf, sizeof(stageBuf)))
        ps2xSafeLog("[mem] stage=%s\n", stageBuf);

    ps2xRdVkLogMemStats();

    ps2xRdMemProbeLogVm(); // PROBE-T94
}

void ps2xRdTexTickClassicFrame() // FIX-MEM1b
{
    static uint32_t s_classicCalls = 0u; // FIX-MEM1b
    if ((++s_classicCalls & 15u) != 0u) // FIX-MEM1b
        return; // FIX-MEM1b
    if (g_contentBudgetBytes == 0ull) // FIX-MEM1b
        return; // FIX-MEM1b
    const uint64_t highWater = g_contentBudgetBytes + g_contentBudgetBytes / 4ull; // FIX-MEM1b
    std::vector<uint64_t> erasedNow; // FIX-MEM1b
    {
        std::lock_guard<std::mutex> lk(g_contentMutex); // FIX-MEM1b
        uint64_t totalRgbaBytes = 0ull; // FIX-MEM1b
        for (const auto &kv : g_contentMap) // FIX-MEM1b
            totalRgbaBytes += static_cast<uint64_t>(kv.second.rgba.capacity()); // FIX-MEM1b
        if (totalRgbaBytes > highWater) // FIX-MEM1b
        {
            struct EvictCand { uint64_t cid; uint64_t noteSeq; uint64_t bytes; }; // FIX-MEM1b
            std::vector<EvictCand> cands; // FIX-MEM1b
            cands.reserve(g_contentMap.size()); // FIX-MEM1b
            for (const auto &kv : g_contentMap) // FIX-MEM1b
            {
                if (g_glByContentId.find(kv.first) == g_glByContentId.end()) // FIX-MEM1b
                    cands.push_back(EvictCand{kv.first, kv.second.noteSeq, static_cast<uint64_t>(kv.second.rgba.capacity())}); // FIX-MEM1b
            }
            if (cands.size() > 64u) // FIX-MEM1b
            {
                std::sort(cands.begin(), cands.end(), [](const EvictCand &a, const EvictCand &b) { // FIX-MEM1b
                    return a.noteSeq < b.noteSeq; // FIX-MEM1b
                }); // FIX-MEM1b
                const size_t maxErase = cands.size() - 64u; // FIX-MEM1b
                for (size_t i = 0u; i < maxErase; ++i) // FIX-MEM1b
                {
                    if (totalRgbaBytes <= g_contentBudgetBytes) // FIX-MEM1b
                        break; // FIX-MEM1b
                    const EvictCand &c = cands[i]; // FIX-MEM1b
                    g_contentMap.erase(c.cid); // FIX-MEM1b
                    totalRgbaBytes = (totalRgbaBytes > c.bytes) ? (totalRgbaBytes - c.bytes) : 0ull; // FIX-MEM1b
                    erasedNow.push_back(c.cid); // FIX-MEM1b
                }
            }
            if (!erasedNow.empty()) // FIX-MEM1b
            {
                if (g_erasedContentIds.size() + erasedNow.size() > 65536u) // FIX-MEM1b
                {
                    g_erasedContentIds.clear(); // FIX-MEM1b
                    g_erasedContentOverflow = true; // FIX-MEM1b
                }
                else
                {
                    g_erasedContentIds.insert(g_erasedContentIds.end(), erasedNow.begin(), erasedNow.end()); // FIX-MEM1b
                }
                g_contentErasedTotal.fetch_add(erasedNow.size(), std::memory_order_relaxed); // FIX-MEM1b
                g_contentEraseEpoch.fetch_add(1ull, std::memory_order_release); // FIX-MEM1b
            }
        }
    }
    for (const uint64_t cid : erasedNow) // FIX-MEM1b
    {
        g_regionCidCache.erase(cid); // FIX-MEM1b
        g_replaceFailed.erase(cid); // FIX-MEM1b
    }
}

void ps2xRdTexTickFrame() // FEAT-RD3
{
    const uint32_t curFrame = g_texFrame.fetch_add(1u, std::memory_order_relaxed) + 1u;
    ++g_texFramesSinceLog; // FEAT-RD5
    if ((curFrame & 15u) == 0u) // PERF-EX5: amortise full-cache eviction scan (600-frame threshold unchanged)
    {
        for (auto it = g_texCache.begin(); it != g_texCache.end();)
        {
            const uint32_t age = curFrame - it->second.lastFrame; // FIX-MEM2
            const bool expired = (age >= 600u); // FIX-MEM2
            const bool oneShot = (g_texOneShotAge > 0u) && (it->second.useFrames <= 2u) && (age >= g_texOneShotAge); // FIX-MEM2
            if (expired || oneShot) // FIX-MEM2
            {
                if (!expired) // FIX-MEM2
                    g_texOneshotFreedTotal.fetch_add(1ull, std::memory_order_relaxed); // FIX-MEM2
                freeOwnedTexture(it->second.glId); // FIX-T84
                it = g_texCache.erase(it);
            }
            else
            {
                ++it;
            }
        }
        std::vector<uint64_t> oneShotErasedCids; // FIX-MEM2
        for (auto it = g_glByContentId.begin(); it != g_glByContentId.end();) // FEAT-RD5
        {
            const uint32_t age = curFrame - it->second.lastFrame; // FIX-MEM2
            const bool expired = (age >= 600u); // FIX-MEM2
            const bool oneShot = (g_texOneShotAge > 0u) && (it->second.useFrames <= 2u) && (age >= g_texOneShotAge); // FIX-MEM2
            if (expired || oneShot) // FIX-MEM2
            {
                if (!expired) // FIX-MEM2
                    g_texOneshotFreedTotal.fetch_add(1ull, std::memory_order_relaxed); // FIX-MEM2
                if (oneShot && g_contentBudgetBytes > 0ull) // FIX-MEM2
                    oneShotErasedCids.push_back(it->first); // FIX-MEM2
                freeOwnedTexture(it->second.glId); // FIX-T84
                it = g_glByContentId.erase(it);
            }
            else
            {
                ++it;
            }
        }
        if (g_contentBudgetBytes > 0ull) // FIX-T95
        {
            std::vector<uint64_t> erasedNow;
            {
                std::lock_guard<std::mutex> lk(g_contentMutex);
                for (const uint64_t cid : oneShotErasedCids) // FIX-MEM2
                {
                    if (g_contentMap.erase(cid) > 0u) // FIX-MEM2
                        erasedNow.push_back(cid); // FIX-MEM2
                }
                for (const auto &gkv : g_glByContentId)
                {
                    auto cit = g_contentMap.find(gkv.first);
                    if (cit != g_contentMap.end() && static_cast<int32_t>(gkv.second.lastFrame - cit->second.lastFrame) > 0)
                        cit->second.lastFrame = gkv.second.lastFrame;
                }
                uint64_t totalRgbaBytes = 0ull;
                for (const auto &kv : g_contentMap)
                    totalRgbaBytes += static_cast<uint64_t>(kv.second.rgba.capacity());
                if (totalRgbaBytes > g_contentBudgetBytes)
                {
                    struct EvictCand { uint64_t cid; uint32_t lastFrame; uint64_t bytes; };
                    std::vector<EvictCand> cands;
                    auto evictUnused = [&](uint32_t minAge) { // FIX-MEM1
                        cands.clear(); // FIX-MEM1
                        for (const auto &kv : g_contentMap)
                        {
                            if ((curFrame - kv.second.lastFrame) >= minAge) // FIX-MEM1
                                cands.push_back(EvictCand{kv.first, kv.second.lastFrame, static_cast<uint64_t>(kv.second.rgba.capacity())});
                        }
                        std::sort(cands.begin(), cands.end(), [](const EvictCand &a, const EvictCand &b) {
                            return static_cast<int32_t>(a.lastFrame - b.lastFrame) < 0;
                        });
                        for (const EvictCand &c : cands)
                        {
                            if (totalRgbaBytes <= g_contentBudgetBytes)
                                break;
                            g_contentMap.erase(c.cid);
                            totalRgbaBytes = (totalRgbaBytes > c.bytes) ? (totalRgbaBytes - c.bytes) : 0ull;
                            erasedNow.push_back(c.cid);
                        }
                    }; // FIX-MEM1
                    evictUnused(600u); // FIX-MEM1
                    if (totalRgbaBytes > g_contentBudgetBytes && totalRgbaBytes > (g_contentBudgetBytes + g_contentBudgetBytes / 4ull)) // FIX-MEM1
                        evictUnused(120u); // FIX-MEM1
                }
                if (!erasedNow.empty()) // FIX-MEM2
                {
                    if (g_erasedContentIds.size() + erasedNow.size() > 65536u)
                    {
                        g_erasedContentIds.clear();
                        g_erasedContentOverflow = true;
                    }
                    else
                    {
                        g_erasedContentIds.insert(g_erasedContentIds.end(), erasedNow.begin(), erasedNow.end());
                    }
                    g_contentErasedTotal.fetch_add(erasedNow.size(), std::memory_order_relaxed);
                    g_contentEraseEpoch.fetch_add(1ull, std::memory_order_release);
                }
            }
            for (const uint64_t cid : erasedNow)
            {
                g_regionCidCache.erase(cid);
                g_replaceFailed.erase(cid);
                auto git = g_glByContentId.find(cid);
                if (git != g_glByContentId.end())
                {
                    freeOwnedTexture(git->second.glId);
                    g_glByContentId.erase(git);
                }
            }
        }
    }

    const auto now = std::chrono::steady_clock::now();
    const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_lastTexLog).count();
    if (elapsedMs >= 5000)
    {
        const double secs = static_cast<double>(elapsedMs) / 1000.0;
        const double fr = g_texFramesSinceLog ? static_cast<double>(g_texFramesSinceLog) : 1.0; // FEAT-RD5
        const uint32_t rtSyncs = g_rdRtSyncs.exchange(0u, std::memory_order_relaxed); // FEAT-RD28
        const uint64_t rtBytes = g_rdRtBytes.exchange(0ull, std::memory_order_relaxed); // FEAT-RD28
        const uint32_t rtAsyncSkips = g_rdRtAsyncSkips.exchange(0u, std::memory_order_relaxed); // FEAT-RD47
        const uint32_t rtForced = g_rdRtForced.exchange(0u, std::memory_order_relaxed); // FEAT-RD47
        ps2xSafeLog("[rdtex] live=%u decodes/s=%.1f unsupported=%u notedClut=%u fallbackClut=%u exact=%u fallback=%u noteCalls=%u fullDecodes=%u fastHits=%u rawHits=%u replaced=%u rtSyncs=%u rtKB=%u rtAsyncSkips=%u rtForced=%u\n",
                    static_cast<unsigned>(g_texCache.size() + g_glByContentId.size()),
                    static_cast<double>(g_decodesSinceLog) / secs,
                    g_unsupportedSinceLog, g_notedClutSinceLog, g_fallbackClutSinceLog,
                    static_cast<unsigned>(static_cast<double>(g_exactSinceLog) / fr),
                    static_cast<unsigned>(static_cast<double>(g_fallbackSinceLog) / fr),
                    static_cast<unsigned>(g_rdNoteCalls.exchange(0u)), static_cast<unsigned>(g_rdFullDecodes.exchange(0u)), static_cast<unsigned>(g_rdFastHits.exchange(0u)), static_cast<unsigned>(g_rdRawHits.exchange(0u)), static_cast<unsigned>(g_replacedSinceLog),
                    static_cast<unsigned>(static_cast<double>(rtSyncs) / fr),
                    static_cast<unsigned>(static_cast<double>(rtBytes) / (1024.0 * fr)),
                    static_cast<unsigned>(rtAsyncSkips),
                    static_cast<unsigned>(rtForced)); // FEAT-RD5 FEAT-RD5b FEAT-RD6 FEAT-RD28 FEAT-RD47
        g_replacedSinceLog = 0; // FEAT-RD6
        g_notedClutSinceLog = 0;                                                         // FEAT-RD3c
        g_fallbackClutSinceLog = 0;                                                    // FEAT-RD3c
        g_exactSinceLog = 0;                                                             // FEAT-RD5
        g_fallbackSinceLog = 0;                                                          // FEAT-RD5
        g_texFramesSinceLog = 0;                                                         // FEAT-RD5
        g_decodesSinceLog = 0;
        g_unsupportedSinceLog = 0;
        g_lastTexLog = now;
        if (probeMemLogOn()) // PROBE-T93
            probeLogMemBlock(); // PROBE-T94
        if (g_probeBt1) // PROBE-BT1
        {
            ps2xSafeLog("[rdbt] 5s counts: note=%u fallback=%u reuse=%u changed=%u\n",
                        static_cast<unsigned>(g_bt1CntNote.exchange(0u, std::memory_order_relaxed)),
                        static_cast<unsigned>(g_bt1CntFallback.exchange(0u, std::memory_order_relaxed)),
                        static_cast<unsigned>(g_bt1CntReuse.exchange(0u, std::memory_order_relaxed)),
                        static_cast<unsigned>(g_bt1CntChanged.exchange(0u, std::memory_order_relaxed)));
            ps2xSafeLog("[rdbt2] 5s miss kind=0(3D) A=%u B=%u C=%u D=%u E=%u | kind=1(2D) A=%u B=%u C=%u D=%u E=%u | kind=-1 A=%u B=%u C=%u D=%u E=%u\n", // PROBE-BT2
                        static_cast<unsigned>(g_bt2Miss[0][0].exchange(0u, std::memory_order_relaxed)),
                        static_cast<unsigned>(g_bt2Miss[0][1].exchange(0u, std::memory_order_relaxed)),
                        static_cast<unsigned>(g_bt2Miss[0][2].exchange(0u, std::memory_order_relaxed)),
                        static_cast<unsigned>(g_bt2Miss[0][3].exchange(0u, std::memory_order_relaxed)),
                        static_cast<unsigned>(g_bt2Miss[0][4].exchange(0u, std::memory_order_relaxed)),
                        static_cast<unsigned>(g_bt2Miss[1][0].exchange(0u, std::memory_order_relaxed)),
                        static_cast<unsigned>(g_bt2Miss[1][1].exchange(0u, std::memory_order_relaxed)),
                        static_cast<unsigned>(g_bt2Miss[1][2].exchange(0u, std::memory_order_relaxed)),
                        static_cast<unsigned>(g_bt2Miss[1][3].exchange(0u, std::memory_order_relaxed)),
                        static_cast<unsigned>(g_bt2Miss[1][4].exchange(0u, std::memory_order_relaxed)),
                        static_cast<unsigned>(g_bt2Miss[2][0].exchange(0u, std::memory_order_relaxed)),
                        static_cast<unsigned>(g_bt2Miss[2][1].exchange(0u, std::memory_order_relaxed)),
                        static_cast<unsigned>(g_bt2Miss[2][2].exchange(0u, std::memory_order_relaxed)),
                        static_cast<unsigned>(g_bt2Miss[2][3].exchange(0u, std::memory_order_relaxed)),
                        static_cast<unsigned>(g_bt2Miss[2][4].exchange(0u, std::memory_order_relaxed)));
        }
        if (g_verifyDecode) // FIX-RD73
        {
            ps2xSafeLog("[rdvfy] ok=%llu bad=%llu\n",
                        static_cast<unsigned long long>(g_rdvfyOk.load(std::memory_order_relaxed)),
                        static_cast<unsigned long long>(g_rdvfyBad.load(std::memory_order_relaxed)));
        }
    }

    if (g_probeRtt0b) // PROBE-RTT0B
    {
        static uint32_t s_rtt0bBlocks = 0u;
        static uint32_t s_lastRtt0bFrame = g_texFrame.load(std::memory_order_relaxed);
        static auto s_lastRtt0bLog = std::chrono::steady_clock::now();
        if (s_rtt0bBlocks < 4u &&
            std::chrono::duration_cast<std::chrono::milliseconds>(now - s_lastRtt0bLog).count() >= 1000)
        {
            s_lastRtt0bLog = now;
            std::error_code ec;
            const bool flagOn = std::filesystem::exists("logs/gslog_go.flag", ec);
            std::unordered_map<Rtt0bKey, Rtt0bVal, Rtt0bKeyHash> snap;
            {
                std::lock_guard<std::mutex> lk(g_rtt0bMutex);
                snap.swap(g_rtt0bMap);
            }
            const uint32_t rttCurFrame = g_texFrame.load(std::memory_order_relaxed);
            const uint32_t frames = rttCurFrame - s_lastRtt0bFrame;
            s_lastRtt0bFrame = rttCurFrame;
            if (flagOn)
            {
                ++s_rtt0bBlocks;
                const double fr = frames ? static_cast<double>(frames) : 1.0;
                uint64_t totalSyncs = 0ull, totalBytes = 0ull;
                std::vector<std::pair<Rtt0bKey, Rtt0bVal>> items;
                items.reserve(snap.size());
                for (const auto &kv : snap)
                {
                    totalSyncs += kv.second.count;
                    totalBytes += kv.second.totalBytes;
                    items.push_back(kv);
                }
                std::sort(items.begin(), items.end(), [](const auto &a, const auto &b) {
                    if (a.second.count != b.second.count)
                        return a.second.count > b.second.count;
                    return a.second.totalBytes > b.second.totalBytes;
                });
                ps2xSafeLog("[rtt0b] frames=%u syncs/frame=%.1f bytes/frame=%.0f\n",
                            static_cast<unsigned>(frames),
                            static_cast<double>(totalSyncs) / fr,
                            static_cast<double>(totalBytes) / fr);
                const size_t limit = std::min<size_t>(items.size(), 12u);
                for (size_t i = 0; i < limit; ++i)
                {
                    const Rtt0bKey &k = items[i].first;
                    const Rtt0bVal &v = items[i].second;
                    const uint32_t kw = 1u << std::min<uint32_t>(k.tw, 10u);
                    const uint32_t kh = 1u << std::min<uint32_t>(k.th, 10u);
                    ps2xSafeLog("[rtt0b] tbp0=%x tbw=%u psm=%u %ux%u cbp=%x clut=%d pages=%u..%u n/frame=%.1f KB/sync=%.1f\n",
                                static_cast<unsigned>(k.tbp0), static_cast<unsigned>(k.tbw),
                                static_cast<unsigned>(k.psm), static_cast<unsigned>(kw), static_cast<unsigned>(kh),
                                static_cast<unsigned>(k.cbp), k.clut,
                                static_cast<unsigned>(v.minPage), static_cast<unsigned>(v.maxPage),
                                static_cast<double>(v.count) / fr,
                                static_cast<double>(v.totalBytes) / (1024.0 * static_cast<double>(v.count)));
                }
            }
        }
    }
}

unsigned int ps2xRdGetTexture(uint64_t tex0, uint64_t texa) // FEAT-RD3
{
    const uint8_t *vram = g_rdVram.load(std::memory_order_acquire);
    if (!vram)
        return 0u;

    const uint32_t tbp0 = static_cast<uint32_t>(tex0 & 0x3FFFull);
    const uint32_t tbw = static_cast<uint32_t>((tex0 >> 14) & 0x3Full);
    const uint8_t psm = static_cast<uint8_t>((tex0 >> 20) & 0x3Full);
    const uint32_t tw = static_cast<uint32_t>((tex0 >> 26) & 0xFull);
    const uint32_t th = static_cast<uint32_t>((tex0 >> 30) & 0xFull);
    const uint32_t cbp = static_cast<uint32_t>((tex0 >> 37) & 0x3FFFull);
    const uint8_t cpsm = static_cast<uint8_t>((tex0 >> 51) & 0xFull);
    const uint8_t csm = static_cast<uint8_t>((tex0 >> 55) & 0x1ull);
    const uint8_t csa = static_cast<uint8_t>((tex0 >> 56) & 0x1Full);

    if (!isSupportedTex(psm, cpsm, csm))
    {
        ++g_unsupportedSinceLog;
        return 0u;
    }

    static const bool s_checkEveryFrame = []() {
        const char *e = std::getenv("PS2X_RD_TEXCHECK");
        return e && e[0] == '1';
    }();

    // Key masks out TCC (bit 34) and TFX (bits 35-36) which only affect shading.
    const uint64_t tex0Key = tex0 & (0x3FFFFFFFFull | (0xFFFFFFull << 37));
    const RdTexKey key{tex0Key, texa};

    // FEAT-RD3c: noted CLUT (the one the GS had active at draw time)
    // PERF-EX5: only read clutHash on the hot lookup path; defer 1 KB RdClutNote copy to cache misses.
    uint64_t curClutHash = 0ull; // FEAT-RD3c
    if (isIndexedPsm(psm))
    {
        std::lock_guard<std::mutex> lk(g_clutMutex);
        auto nit = g_clutNotes.find(RdClutKey{tbp0, tbw, psm, tw, th});
        if (nit != g_clutNotes.end())
            curClutHash = nit->second.clutHash;
    }

    const uint32_t curFrame = g_texFrame.load(std::memory_order_relaxed);
    auto it = g_texCache.find(key);
    if (it != g_texCache.end() && it->second.clutHash == curClutHash) // FEAT-RD3c
    {
        auto bt1Reuse = [&]() { // PROBE-BT1
            if (!g_probeBt1)
                return;
            Bt1Info info;
            {
                std::lock_guard<std::mutex> lk(g_bt1Mutex);
                auto git = g_bt1GlInfo.find(it->second.glId);
                if (git == g_bt1GlInfo.end())
                    return;
                info = git->second;
            }
            if (!info.isBlack || info.w < 16u || info.h < 16u)
                return;
            const bool idx = isIndexedPsm(psm);
            const uint32_t pageSum = bt1PageGenSum(psm, info.w, info.h, tbw, tbp0, cbp, idx);
            bt1Report("reuse", g_bt1CntReuse, false, tex0, tex0Key, psm, info.w, info.h, tbp0, cbp, cpsm,
                      idx, info.clutNoted, curClutHash, info.clutAllZero, 0u, pageSum, true);
        };
        if (it->second.lastFrame == curFrame)
        {
            bt1Reuse(); // PROBE-BT1
            noteTexUse(it->second.contentHash, tex0); // PROBE-E3c
            return it->second.glId;
        }
        if (!s_checkEveryFrame && (curFrame - it->second.lastCheckFrame) < 30u)
        {
            if (it->second.lastFrame != curFrame) // FIX-MEM2
                ++it->second.useFrames; // FIX-MEM2
            it->second.lastFrame = curFrame;
            bt1Reuse(); // PROBE-BT1
            noteTexUse(it->second.contentHash, tex0); // PROBE-E3c
            return it->second.glId;
        }
    }

    RdClutNote note{};
    bool haveNote = false;
    if (isIndexedPsm(psm)) // PERF-EX5
    {
        std::lock_guard<std::mutex> lk(g_clutMutex);
        auto nit = g_clutNotes.find(RdClutKey{tbp0, tbw, psm, tw, th});
        if (nit != g_clutNotes.end())
        {
            note = nit->second;
            curClutHash = note.clutHash;
            haveNote = true;
        }
        else
        {
            curClutHash = 0ull;
        }
    }

    const uint32_t w = 1u << std::min<uint32_t>(tw, 10u);
    const uint32_t h = 1u << std::min<uint32_t>(th, 10u);

    static std::vector<uint8_t> s_rgba;
    s_rgba.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);
    auto *dst = reinterpret_cast<uint32_t *>(s_rgba.data());

    GSMem::TexturePageCache pageCache;
    uint32_t clut[256] = {};
    const bool indexed = isIndexedPsm(psm);
    if (indexed)
    {
        const bool fourBit = isFourBitPsm(psm);
        const bool sixteenBit = (cpsm == GS_PSM_CT16 || cpsm == GS_PSM_CT16S); // FEAT-RD3b
        const uint32_t count = fourBit ? 16u : 256u;

        if (haveNote) // FEAT-RD3c
        {
            ++g_notedClutSinceLog;
            const bool nSixteen = (note.cpsm == GS_PSM_CT16 || note.cpsm == GS_PSM_CT16S);
            const uint32_t csaMask = nSixteen ? 0x1Fu : 0x0Fu;
            const uint32_t clutBase = (note.csa & csaMask) << 4u;
            const uint32_t ciMask = nSixteen ? 0x1FFu : 0xFFu;
            for (uint32_t s = 0; s < count; ++s)
            {
                const uint32_t si = fourBit ? (s & 15u) : s;
                const uint32_t ci = (clutBase + si) & ciMask;
                if (note.cpsm == GS_PSM_CT32)
                {
                    const uint32_t raw = static_cast<uint32_t>(note.clut[ci]) | (static_cast<uint32_t>(note.clut[ci + 256u]) << 16u);
                    clut[s] = applyTexa(texa, static_cast<uint8_t>(note.cpsm), raw);
                }
                else if (note.cpsm == GS_PSM_CT24)
                {
                    const uint32_t raw = static_cast<uint32_t>(note.clut[ci]) | (static_cast<uint32_t>(note.clut[ci + 256u]) << 16u);
                    clut[s] = applyTexa(texa, static_cast<uint8_t>(note.cpsm), raw & 0xFFFFFFu);
                }
                else
                {
                    clut[s] = applyTexa(texa, static_cast<uint8_t>(note.cpsm), rgba5551ToRgba8888(note.clut[ci]));
                }
            }
        }
        else
        {
        ++g_fallbackClutSinceLog; // FEAT-RD3c
        for (uint32_t i = 0; i < count; ++i)
        {
            const uint32_t srcIdx = fourBit ? i : swizzleClutIndexCSM1(i); // FEAT-RD3b
            const uint32_t sx = srcIdx & 0x0Fu;
            const uint32_t sy = srcIdx >> 4u;
            const uint32_t raw = GSMem::ReadTexture(pageCache, vram, cpsm, cbp, 1u, sx, sy);
            if (sixteenBit)
                clut[i] = applyTexa(texa, cpsm, rgba5551ToRgba8888(static_cast<uint16_t>(raw)));
            else if (cpsm == GS_PSM_CT24)
                clut[i] = applyTexa(texa, cpsm, raw & 0xFFFFFFu);
            else
                clut[i] = raw;
        }
        } // FEAT-RD3c
    }

    const auto t_dec0 = std::chrono::steady_clock::now(); // PROBE-V3J
    static thread_local std::vector<uint32_t> t_getRaw; // FIX-RD73
    const size_t texelCount = static_cast<size_t>(w) * static_cast<size_t>(h); // FIX-RD73
    t_getRaw.resize(texelCount); // FIX-RD73
    const uint32_t effTbw = std::max<uint32_t>(tbw, 1u);
    decodeTextureRaw(vram, psm, tbp0, effTbw, tbw, w, h, t_getRaw.data()); // FIX-RD73
    for (size_t i = 0; i < texelCount; ++i) // FIX-RD73
        dst[i] = decodeTexel(t_getRaw[i], psm, texa, indexed, clut); // FIX-RD73

    if (s_ip2TexSaveOn) // PROBE-IP2
        ip2MaybeTexSave(tbp0, tbw, psm, w, h, cbp, s_rgba.data(), vram);

    ++g_decodesSinceLog;

    bool bt1Black = false;   // PROBE-BT1
    bool bt1ClutZero = false; // PROBE-BT1
    if (g_probeBt1 && w >= 16u && h >= 16u) // PROBE-BT1
    {
        bt1Black = bt1IsRgbaBlack(s_rgba.data(), w, h);
        bt1ClutZero = bt1ClutAllZero(indexed, clut);
        const uint32_t pageSum = bt1PageGenSum(psm, w, h, tbw, tbp0, cbp, indexed);
        bt1Report("fallback", g_bt1CntFallback, true, tex0, tex0Key, psm, w, h, tbp0, cbp, cpsm,
                  indexed, haveNote, curClutHash, bt1ClutZero, 0u, pageSum, bt1Black);
    }

    const uint32_t params[9] = {tbp0, tbw, psm, tw, th, cbp, cpsm, csa, 0u};
    uint64_t hash = fnv1a64(params, sizeof(params) - sizeof(uint32_t));
    hash = fnv1a64(&texa, sizeof(texa), hash);
    hash = fnv1a64(s_rgba.data(), s_rgba.size(), hash);
    const auto t_dec1 = std::chrono::steady_clock::now(); // PROBE-V3J
    g_decNs.fetch_add(static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(t_dec1 - t_dec0).count()), std::memory_order_relaxed); // PROBE-V3J
    g_decCount.fetch_add(1, std::memory_order_relaxed); // PROBE-V3J

    { // FEAT-RD3b texture dump // PROBE-E3c
        static const bool s_dump = []() {
            const char *e = std::getenv("PS2X_RD_TEXDUMP");
            return e && e[0] == '1';
        }();
        static std::unordered_set<uint64_t> s_dumped;
        static std::unordered_set<uint64_t> s_seenBeforeAfterMs; // PROBE-E3c
        const auto now = std::chrono::steady_clock::now(); // PROBE-E3c
        const uint64_t elapsedMs = static_cast<uint64_t>( // PROBE-E3c
            std::chrono::duration_cast<std::chrono::milliseconds>(now - s_processStartTime).count()); // PROBE-E3c

        if (s_dump)
        {
            if (elapsedMs < s_texdumpAfterMs) // PROBE-E3c
            {
                s_seenBeforeAfterMs.insert(hash); // PROBE-E3c
            }
            else if (s_seenBeforeAfterMs.find(hash) == s_seenBeforeAfterMs.end() &&
                     s_dumped.size() < s_texdumpMax && s_dumped.insert(hash).second) // PROBE-E3c
            {
                std::error_code ec;
                std::filesystem::create_directories("logs/rdtex", ec);
                std::vector<uint8_t> copy(s_rgba);
                for (size_t i = 3; i < copy.size(); i += 4)
                    copy[i] = static_cast<uint8_t>(std::min<uint32_t>(static_cast<uint32_t>(copy[i]) * 2u, 255u));
                Image img{copy.data(), static_cast<int>(w), static_cast<int>(h), 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
                char path[256];
                std::snprintf(path, sizeof(path), "logs/rdtex/%016llx_psm%u_%ux%u.png",
                              static_cast<unsigned long long>(hash), static_cast<unsigned>(psm), w, h);
                ExportImage(img, path);

                // PROBE-E3c: Write alpha as-is (do not double it) into _a.png
                std::vector<uint8_t> alphaCopy(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);
                for (size_t i = 0; i < s_rgba.size(); i += 4)
                {
                    const uint8_t a = s_rgba[i + 3];
                    alphaCopy[i] = a;
                    alphaCopy[i + 1] = a;
                    alphaCopy[i + 2] = a;
                    alphaCopy[i + 3] = 255;
                }
                Image imgA{alphaCopy.data(), static_cast<int>(w), static_cast<int>(h), 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
                char pathA[256];
                std::snprintf(pathA, sizeof(pathA), "logs/rdtex/%016llx_psm%u_%ux%u_a.png",
                              static_cast<unsigned long long>(hash), static_cast<unsigned>(psm), w, h);
                ExportImage(imgA, pathA);

                if (FILE *f = std::fopen("logs/rdtex/index.txt", "a"))
                {
                    std::fprintf(f, "%016llx tex0=%016llx psm=%u tw=%u th=%u tbp0=%u tbw=%u cbp=%u cpsm=%u csa=%u\n",
                                 static_cast<unsigned long long>(hash), static_cast<unsigned long long>(tex0),
                                 static_cast<unsigned>(psm), tw, th, tbp0, tbw, cbp, static_cast<unsigned>(cpsm),
                                 static_cast<unsigned>(csa));
                    std::fclose(f);
                }
            }
        }
    }

    if (it != g_texCache.end())
    {
        if (it->second.lastFrame != curFrame) // FIX-MEM2
            ++it->second.useFrames; // FIX-MEM2
        it->second.lastFrame = curFrame;
        it->second.lastCheckFrame = curFrame;
        if (it->second.contentHash != hash)
        {
            freeOwnedTexture(it->second.glId); // FIX-T84
            it->second.glId = rd6Upload(hash, w, h, psm, s_rgba, false); // FEAT-T70
            it->second.contentHash = hash;
        }
        it->second.clutHash = curClutHash; // FEAT-RD3c
        if (g_probeBt1 && w >= 16u && h >= 16u) // PROBE-BT1
        {
            std::lock_guard<std::mutex> lk(g_bt1Mutex);
            if (g_bt1GlInfo.size() > 16384u)
                g_bt1GlInfo.clear();
            g_bt1GlInfo[it->second.glId] = Bt1Info{w, h, curClutHash, bt1Black, haveNote, bt1ClutZero};
        }
        noteTexUse(it->second.contentHash, tex0); // PROBE-E3c
        return it->second.glId;
    }

    const unsigned int glId = rd6Upload(hash, w, h, psm, s_rgba, false); // FEAT-T70
    g_texCache.emplace(key, RdTexEntry{glId, hash, curFrame, curFrame, curClutHash, curFrame, 1u}); // FIX-MEM2
    if (g_probeBt1 && w >= 16u && h >= 16u) // PROBE-BT1
    {
        std::lock_guard<std::mutex> lk(g_bt1Mutex);
        if (g_bt1GlInfo.size() > 16384u)
            g_bt1GlInfo.clear();
        g_bt1GlInfo[glId] = Bt1Info{w, h, curClutHash, bt1Black, haveNote, bt1ClutZero};
    }
    noteTexUse(hash, tex0); // PROBE-E3c
    return glId;
}

void ps2xRdNoteDraw(uint32_t serial, uint64_t tex0, uint64_t texa, const uint8_t *vram, const uint16_t *clut512) // FEAT-RD5
{
    if (serial == 0u)
        return;
    if (!vram)
        vram = g_rdVram.load(std::memory_order_acquire);
    if (!vram)
        return;

    const uint32_t tbp0 = static_cast<uint32_t>(tex0 & 0x3FFFull);
    const uint32_t tbw = static_cast<uint32_t>((tex0 >> 14) & 0x3Full);
    const uint8_t psm = static_cast<uint8_t>((tex0 >> 20) & 0x3Full);
    const uint32_t tw = static_cast<uint32_t>((tex0 >> 26) & 0xFull);
    const uint32_t th = static_cast<uint32_t>((tex0 >> 30) & 0xFull);
    const uint32_t cbp = static_cast<uint32_t>((tex0 >> 37) & 0x3FFFull);
    const uint8_t cpsm = static_cast<uint8_t>((tex0 >> 51) & 0xFull);
    const uint8_t csm = static_cast<uint8_t>((tex0 >> 55) & 0x1ull);
    const uint8_t csa = static_cast<uint8_t>((tex0 >> 56) & 0x1Full);

    if (!isSupportedTex(psm, cpsm, csm))
        return;

    tn1MaybeLog4BitClut(tex0, texa, vram, clut512, tbp0, psm, cbp, cpsm, csm, csa); // PROBE-TN1

    const uint32_t w = 1u << std::min<uint32_t>(tw, 10u);
    const uint32_t h = 1u << std::min<uint32_t>(th, 10u);
    uint32_t fpFirst = 0u, fpLast = 0u, fpCp = 0u; // FEAT-RD5c FEAT-RD28
    computeTexPageRange(psm, w, h, tbw, tbp0, cbp, fpFirst, fpLast, fpCp);

    struct RdpSubScope // FEAT-RD45
    {
        int id;
        uint64_t t0;
        explicit RdpSubScope(int i) : id(i), t0(g_rdpOn ? __rdtsc() : 0ull) {}
        ~RdpSubScope() { if (g_rdpOn) g_rdpNoteSubCyc[id] += __rdtsc() - t0; }
    };

    bool syncedFromGpu = false; // FEAT-RD28
    {
        RdpSubScope subRt(0); // FEAT-RD45: RT checks
        if (ps2xRdActive()) // FEAT-RD28b // FEAT-RD46 // FEAT-RD49
        {
            {
                const uint64_t rtA0 = g_rdpOn ? __rdtsc() : 0ull; // FEAT-RD46
                uint32_t fbF[8], fbL[8];
                const uint32_t nfb = ps2xRdFbPageRanges(fbF, fbL);
                for (uint32_t i = 0; i < nfb; ++i)
                {
                    if (fpFirst <= fbL[i] && fpLast >= fbF[i])
                    {
                        rdRingSlot(g_fbFeedbackRing3d, g_fbFeedbackRing2d, serial).store(serial, std::memory_order_release); // FIX-RD72
                        if (g_rdpOn) g_rdpRtSubCyc[0] += __rdtsc() - rtA0; // FEAT-RD46
                        return;
                    }
                }
                if (g_rdpOn) g_rdpRtSubCyc[0] += __rdtsc() - rtA0; // FEAT-RD46
            }

            auto bumpExtraSynced = []() { // FIX-RD76
                uint16_t extraPages[512];
                const uint32_t nExtra = ps2xVkTakeExtraSyncedPages(extraPages, 512u);
                if (nExtra > 512u)
                {
                    for (uint32_t p = 0u; p < 512u; ++p)
                        ++g_rdPageGen[p];
                }
                else
                {
                    for (uint32_t i = 0u; i < nExtra; ++i)
                    {
                        if (extraPages[i] < 512u)
                            ++g_rdPageGen[extraPages[i]];
                    }
                }
            };
            uint32_t syncedBytes = 0u;
            if (ps2xVkSyncPagesForCpu(fpFirst, fpLast, &syncedBytes))
            {
                for (uint32_t p = fpFirst; p <= fpLast; ++p)
                    ++g_rdPageGen[p];
                bumpExtraSynced(); // FIX-RD76
                g_rdRtSyncs.fetch_add(1u, std::memory_order_relaxed);
                g_rdRtBytes.fetch_add(syncedBytes, std::memory_order_relaxed);
                rtt0bRecord(tbp0, tbw, psm, tw, th, cbp, 0, fpFirst, fpLast, syncedBytes); // PROBE-RTT0B
                syncedFromGpu = true;
            }
            if (isIndexedPsm(psm) && (fpCp < fpFirst || fpCp > fpLast) && (g_forceClutSync || clut512 == nullptr)) // FIX-RD77
            {
                uint32_t clutBytes = 0u;
                if (ps2xVkSyncPagesForCpu(fpCp, fpCp, &clutBytes))
                {
                    ++g_rdPageGen[fpCp];
                    bumpExtraSynced(); // FIX-RD76
                    g_rdRtSyncs.fetch_add(1u, std::memory_order_relaxed);
                    g_rdRtBytes.fetch_add(clutBytes, std::memory_order_relaxed);
                    rtt0bRecord(tbp0, tbw, psm, tw, th, cbp, 1, fpCp, fpCp, clutBytes); // PROBE-RTT0B
                    syncedFromGpu = true;
                }
            }
        }
        if (syncedFromGpu)
            ++g_rdVramGen; // FEAT-RD45
    }

    const bool indexed = isIndexedPsm(psm); // FEAT-RD45
    const bool vramClut = indexed && (g_forceClutSync || clut512 == nullptr); // FIX-RD77
    uint64_t curClutHash = 0ull;            // FEAT-RD45
    if (indexed)
    {
        RdpSubScope subClut(2); // FEAT-RD45: CLUT key
        curClutHash = getClutHashFast(clut512);
    }

    const uint64_t tex0Key = tex0 & (0x3FFFFFFFFull | (0xFFFFFFull << 37));
    static thread_local uint32_t t_lastSerial = 0u;
    static thread_local uint64_t t_lastTex0Key = 0ull;
    static thread_local uint64_t t_lastTexa = 0ull;
    static thread_local uint64_t t_lastContentId = 0ull;
    if (syncedFromGpu) // FEAT-RD28
        t_lastContentId = 0ull;

    static std::unordered_map<uint64_t, uint64_t> s_keyToContent; // GS thread only (moved up for FIX-T95)
    static std::unordered_map<uint64_t, uint64_t> s_rawToContent; // GS thread only (moved up for FIX-T95)
    static std::unordered_map<uint64_t, uint32_t> s_gsLastRefresh; // FIX-T95: GS thread only
    static uint64_t s_seenEraseEpoch = 0ull; // FIX-T95
    if (g_contentEraseEpoch.load(std::memory_order_acquire) != s_seenEraseEpoch)
    {
        std::vector<uint64_t> erasedLocal;
        bool overflow = false;
        {
            std::lock_guard<std::mutex> lk(g_contentMutex);
            s_seenEraseEpoch = g_contentEraseEpoch.load(std::memory_order_relaxed);
            overflow = g_erasedContentOverflow;
            g_erasedContentOverflow = false;
            erasedLocal.swap(g_erasedContentIds);
        }
        if (overflow)
        {
            t_lastContentId = 0ull;
            for (uint32_t s = 0u; s < kFastSets; ++s)
            {
                g_fastCache[s][0].valid = false;
                g_fastCache[s][1].valid = false;
            }
            s_keyToContent.clear();
            s_rawToContent.clear();
            s_gsLastRefresh.clear();
        }
        else if (!erasedLocal.empty())
        {
            std::unordered_set<uint64_t> erasedSet(erasedLocal.begin(), erasedLocal.end());
            if (erasedSet.count(t_lastContentId))
                t_lastContentId = 0ull;
            for (uint32_t s = 0u; s < kFastSets; ++s)
            {
                for (uint32_t way = 0u; way < 2u; ++way)
                {
                    if (g_fastCache[s][way].valid && erasedSet.count(g_fastCache[s][way].contentId))
                        g_fastCache[s][way].valid = false;
                }
            }
            for (auto itk = s_keyToContent.begin(); itk != s_keyToContent.end();)
                itk = erasedSet.count(itk->second) ? s_keyToContent.erase(itk) : std::next(itk);
            for (auto itr = s_rawToContent.begin(); itr != s_rawToContent.end();)
                itr = erasedSet.count(itr->second) ? s_rawToContent.erase(itr) : std::next(itr);
            for (const uint64_t cid : erasedLocal)
                s_gsLastRefresh.erase(cid);
        }
    }
    auto noteGsCidUse = [&](uint64_t cid) -> bool { // FIX-T95
        const uint32_t curFrame = g_texFrame.load(std::memory_order_relaxed);
        auto rit = s_gsLastRefresh.find(cid);
        if (rit != s_gsLastRefresh.end() && (curFrame - rit->second) < 32u)
            return true;
        {
            std::lock_guard<std::mutex> lk(g_contentMutex);
            auto cit = g_contentMap.find(cid);
            if (cit == g_contentMap.end())
            {
                s_gsLastRefresh.erase(cid);
                return false;
            }
            cit->second.lastFrame = curFrame;
            cit->second.noteSeq = ++g_contentNoteSeq; // FIX-MEM1b
        }
        if (s_gsLastRefresh.size() > 65536u)
            s_gsLastRefresh.clear();
        s_gsLastRefresh[cid] = curFrame;
        return true;
    };

    const uint32_t fastIdx = static_cast<uint32_t>(((tex0Key * 0x9E3779B97F4A7C15ull) ^ (texa * 0xC2B2AE3D27D4EB4Full)) >> 53) & (kFastSets - 1u); // FEAT-RD5c / FEAT-RD45
    {
        RdpSubScope subFast(1); // FEAT-RD45: fast cache lookup
        for (uint32_t w = 0u; w < 2u; ++w)
        {
            RdFastEntry &fe = g_fastCache[fastIdx][w]; // FEAT-RD5c / FEAT-RD45
            if (fe.valid && fe.tex0Key == tex0Key && fe.texa == texa)
            {
                bool clutOk = !fe.indexed || (fe.vramClut == vramClut && fe.clutGen == g_rdClutGen); // FIX-RD77
                if (!clutOk && fe.vramClut == vramClut && fe.clutHash == curClutHash) // FIX-RD77
                {
                    fe.clutGen = g_rdClutGen;
                    clutOk = true;
                }
                if (clutOk)
                {
                    bool pageOk = (fe.vramGen == g_rdVramGen); // FEAT-RD45: O(1) when no VRAM write occurred
                    if (!pageOk)
                    {
                        uint32_t sum = 0;
                        for (uint32_t p = fe.first; p <= fe.last; ++p)
                            sum += g_rdPageGen[p];
                        if (fe.vramClut) // FIX-RD77
                            sum += g_rdPageGen[fe.cp];
                        if (sum == fe.pageSum)
                        {
                            fe.vramGen = g_rdVramGen;
                            pageOk = true;
                        }
                    }
                    if (pageOk)
                    {
                        if (!noteGsCidUse(fe.contentId))
                        {
                            fe.valid = false;
                        }
                        else
                        {
                            g_rdNoteCalls.fetch_add(1u, std::memory_order_relaxed);
                            g_rdFastHits.fetch_add(1u, std::memory_order_relaxed);
                            if (g_probeBt1 && w >= 16u && h >= 16u) // PROBE-BT1
                                bt1ReportReuseCid(fe.contentId, tex0, tex0Key, psm, tbp0, tbw, cbp, cpsm, indexed, serial);
                            writeSerialRing(serial, fe.contentId);
                            return;
                        }
                    }
                }
            }
        }
    }
    if (serial == t_lastSerial && tex0Key == t_lastTex0Key && texa == t_lastTexa && t_lastContentId != 0ull)
    {
        if (noteGsCidUse(t_lastContentId))
        {
            if (g_probeBt1 && w >= 16u && h >= 16u) // PROBE-BT1
                bt1ReportReuseCid(t_lastContentId, tex0, tex0Key, psm, tbp0, tbw, cbp, cpsm, indexed, serial);
            writeSerialRing(serial, t_lastContentId);
            return;
        }
        t_lastContentId = 0ull;
    }

    g_rdNoteCalls.fetch_add(1u, std::memory_order_relaxed); // FEAT-RD5b

    // FEAT-RD5b: cheap key from VRAM page write generations + CLUT hash; full decode only when unseen.
    uint64_t quickKey = 0ull;
    {
        RdpSubScope subQk(3); // FEAT-RD45: quick key
        uint64_t gh = 0xcbf29ce484222325ull;
        for (uint32_t p = fpFirst; p <= fpLast; ++p)
            gh = (gh ^ g_rdPageGen[p]) * 0x100000001b3ull;
        if (indexed)
        {
            if (vramClut) // FIX-RD77
                gh = (gh ^ g_rdPageGen[fpCp]) * 0x100000001b3ull;
            if (clut512)
                gh = fnv1a64(&curClutHash, sizeof(curClutHash), gh); // FEAT-RD45: O(1) cached CLUT hash
        }
        quickKey = fnv1a64(&tex0Key, sizeof(tex0Key), gh);
        quickKey = fnv1a64(&texa, sizeof(texa), quickKey);
        auto itKey = s_keyToContent.find(quickKey);
        if (itKey != s_keyToContent.end())
        {
            if (noteGsCidUse(itKey->second))
            {
                t_lastSerial = serial;
                t_lastTex0Key = tex0Key;
                t_lastTexa = texa;
                t_lastContentId = itKey->second;
                storeFast(fastIdx, tex0Key, texa, itKey->second, fpFirst, fpLast, fpCp, indexed, vramClut, curClutHash); // FEAT-RD5c / FEAT-RD45 / FIX-RD77
                if (g_probeBt1 && w >= 16u && h >= 16u) // PROBE-BT1
                    bt1ReportReuseCid(itKey->second, tex0, tex0Key, psm, tbp0, tbw, cbp, cpsm, indexed, serial);
                writeSerialRing(serial, itKey->second);
                return;
            }
            s_keyToContent.erase(itKey);
        }
    }
    // FEAT-RD5d: raw VRAM CRC key (no per-texel reads); falls through to full decode only if unseen.
    uint64_t rawKey = 0ull;
    {
        RdpSubScope subCrc(4); // FEAT-RD45: raw VRAM CRC
        const uint64_t vramSize = 4ull * 1024ull * 1024ull;
        const uint64_t b0 = static_cast<uint64_t>(fpFirst) * 8192ull;
        uint64_t b1 = (static_cast<uint64_t>(fpLast) + 1ull) * 8192ull;
        if (b1 > vramSize)
            b1 = vramSize;
        uint64_t c0 = 0xFFFFFFFFull, c1 = 0x12345678ull;
        const uint8_t *p = vram + b0;
        uint64_t n = (b1 > b0) ? (b1 - b0) : 0ull;
        for (; n >= 16ull; n -= 16ull, p += 16)
        {
            uint64_t a, b;
            std::memcpy(&a, p, 8);
            std::memcpy(&b, p + 8, 8);
            c0 = _mm_crc32_u64(c0, a);
            c1 = _mm_crc32_u64(c1, b);
        }
        for (; n >= 8ull; n -= 8ull, p += 8)
        {
            uint64_t a;
            std::memcpy(&a, p, 8);
            c0 = _mm_crc32_u64(c0, a);
        }
        uint64_t k = (c0 << 32) | (c1 & 0xFFFFFFFFull);
        k = fnv1a64(&k, sizeof(k), 0xcbf29ce484222325ull);
        const uint32_t fields2[4] = {static_cast<uint32_t>(b1 - b0), tbw, cpsm, csa};
        k = fnv1a64(&tex0Key, sizeof(tex0Key), k);
        k = fnv1a64(&texa, sizeof(texa), k);
        k = fnv1a64(fields2, sizeof(fields2), k);
        if (indexed)
        {
            if (clut512)
            {
                uint32_t cc = 0xFFFFFFFFu;
                const uint8_t *cp8 = reinterpret_cast<const uint8_t *>(clut512);
                for (uint32_t i = 0; i < 1024u; i += 8)
                {
                    uint64_t a;
                    std::memcpy(&a, cp8 + i, 8);
                    cc = static_cast<uint32_t>(_mm_crc32_u64(cc, a));
                }
                k = fnv1a64(&cc, sizeof(cc), k);
            }
            else
            {
                const uint64_t cb0 = static_cast<uint64_t>(fpCp) * 8192ull;
                if (cb0 + 8192ull <= vramSize)
                    k = fnv1a64(vram + cb0, 8192u, k);
            }
        }
        rawKey = k;
        auto itRaw = s_rawToContent.find(rawKey);
        if (itRaw != s_rawToContent.end())
        {
            if (noteGsCidUse(itRaw->second))
            {
                g_rdRawHits.fetch_add(1u, std::memory_order_relaxed);
                if (s_keyToContent.size() > 200000u)
                    s_keyToContent.clear();
                s_keyToContent[quickKey] = itRaw->second;
                t_lastSerial = serial;
                t_lastTex0Key = tex0Key;
                t_lastTexa = texa;
                t_lastContentId = itRaw->second;
                storeFast(fastIdx, tex0Key, texa, itRaw->second, fpFirst, fpLast, fpCp, indexed, vramClut, curClutHash); // FEAT-RD45 / FIX-RD77
                if (g_probeBt1 && w >= 16u && h >= 16u) // PROBE-BT1
                    bt1ReportReuseCid(itRaw->second, tex0, tex0Key, psm, tbp0, tbw, cbp, cpsm, indexed, serial);
                writeSerialRing(serial, itRaw->second);
                return;
            }
            s_rawToContent.erase(itRaw);
        }
    }
    RdpSubScope subDec(5); // FEAT-RD45: full decode + other
    g_rdFullDecodes.fetch_add(1u, std::memory_order_relaxed);

    GSMem::TexturePageCache pageCache;
    uint32_t clut[256] = {};
    uint64_t clutHash = 0ull;
    if (indexed)
    {
        const bool fourBit = isFourBitPsm(psm);
        const uint32_t count = fourBit ? 16u : 256u;
        if (clut512)
        {
            buildClutFrom512(texa, cpsm, csa, fourBit, clut512, clut);
        }
        else
        {
            const bool sixteenBit = (cpsm == GS_PSM_CT16 || cpsm == GS_PSM_CT16S);
            for (uint32_t i = 0; i < count; ++i)
            {
                const uint32_t srcIdx = fourBit ? i : swizzleClutIndexCSM1(i);
                const uint32_t raw = GSMem::ReadTexture(pageCache, vram, cpsm, cbp, 1u, srcIdx & 0x0Fu, srcIdx >> 4u);
                if (sixteenBit)
                    clut[i] = applyTexa(texa, cpsm, rgba5551ToRgba8888(static_cast<uint16_t>(raw)));
                else if (cpsm == GS_PSM_CT24)
                    clut[i] = applyTexa(texa, cpsm, raw & 0xFFFFFFu);
                else
                    clut[i] = raw;
            }
        }
        clutHash = fnv1a64(clut, static_cast<size_t>(count) * sizeof(uint32_t));
    }

    static thread_local std::vector<uint32_t> t_raw;
    t_raw.resize(static_cast<size_t>(w) * static_cast<size_t>(h));
    const uint32_t effTbw = std::max<uint32_t>(tbw, 1u);
    decodeTextureRaw(vram, psm, tbp0, effTbw, tbw, w, h, t_raw.data()); // FIX-RD73

    const uint32_t fields[7] = {tbp0, tbw, psm, tw, th, cpsm, csa};
    uint64_t contentId = fnv1a64(fields, sizeof(fields));
    contentId = fnv1a64(&texa, sizeof(texa), contentId);
    contentId = fnv1a64(&clutHash, sizeof(clutHash), contentId);
    contentId = fnv1a64(t_raw.data(), t_raw.size() * sizeof(uint32_t), contentId);
    if (contentId == 0ull)
        contentId = 1ull;

    bool bt1DecodedNew = false; // PROBE-BT1
    bool bt1Black = false;      // PROBE-BT1
    {
        const uint32_t curFrame = g_texFrame.load(std::memory_order_relaxed);
        {
            std::lock_guard<std::mutex> lk(g_contentMutex);
            auto itContent = g_contentMap.find(contentId);
            if (itContent == g_contentMap.end())
            {
                RdContentEntry entry;
                entry.w = w;
                entry.h = h;
                entry.psm = psm; // FEAT-RD6
                entry.lastFrame = curFrame; // FIX-T95
                entry.noteSeq = ++g_contentNoteSeq; // FIX-MEM1b
                entry.rgba.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);
                auto *dst = reinterpret_cast<uint32_t *>(entry.rgba.data());
                for (size_t i = 0; i < t_raw.size(); ++i)
                    dst[i] = decodeTexel(t_raw[i], psm, texa, indexed, clut);
                if (g_probeBt1 && w >= 16u && h >= 16u) // PROBE-BT1
                {
                    bt1DecodedNew = true;
                    bt1Black = bt1IsRgbaBlack(entry.rgba.data(), w, h);
                }
                g_contentMap.emplace(contentId, std::move(entry));
            }
            else
            {
                itContent->second.lastFrame = curFrame; // FIX-T95
                itContent->second.noteSeq = ++g_contentNoteSeq; // FIX-MEM1b
            }
        }
        if (s_gsLastRefresh.size() > 65536u)
            s_gsLastRefresh.clear();
        s_gsLastRefresh[contentId] = curFrame;
    }
    if (g_probeBt1 && w >= 16u && h >= 16u) // PROBE-BT1
    {
        if (bt1DecodedNew)
        {
            const bool bt1ClutZero = bt1ClutAllZero(indexed, clut);
            const bool clutNoted = (clut512 != nullptr);
            {
                std::lock_guard<std::mutex> lk(g_bt1Mutex);
                if (g_bt1CidInfo.size() > 16384u)
                    g_bt1CidInfo.clear();
                g_bt1CidInfo[contentId] = Bt1Info{w, h, clutHash, bt1Black, clutNoted, bt1ClutZero};
            }
            uint32_t pageSum = 0u;
            for (uint32_t p = fpFirst; p <= fpLast; ++p)
                pageSum += g_rdPageGen[p];
            if (indexed)
                pageSum += g_rdPageGen[fpCp];
            bt1Report("note", g_bt1CntNote, true, tex0, tex0Key, psm, w, h, tbp0, cbp, cpsm,
                      indexed, clutNoted, clutHash, bt1ClutZero, serial, pageSum, bt1Black);
        }
        else
        {
            bt1ReportReuseCid(contentId, tex0, tex0Key, psm, tbp0, tbw, cbp, cpsm, indexed, serial);
        }
    }

    if (s_keyToContent.size() > 200000u)
        s_keyToContent.clear();
    s_keyToContent[quickKey] = contentId; // FEAT-RD5b
    if (s_rawToContent.size() > 100000u)
        s_rawToContent.clear();
    s_rawToContent[rawKey] = contentId; // FEAT-RD5d
    t_lastSerial = serial;
    t_lastTex0Key = tex0Key;
    t_lastTexa = texa;
    t_lastContentId = contentId;
    storeFast(fastIdx, tex0Key, texa, contentId, fpFirst, fpLast, fpCp, indexed, vramClut, curClutHash); // FEAT-RD5c / FEAT-RD45 / FIX-RD77
    writeSerialRing(serial, contentId);
}

bool ps2xRdIsFbFeedback(uint32_t serial) // FEAT-RD28b
{
    if (serial == 0u)
        return false;
    return rdRingSlot(g_fbFeedbackRing3d, g_fbFeedbackRing2d, serial).load(std::memory_order_acquire) == serial; // FIX-RD72
}

uint64_t ps2xRdLookupContentId(uint32_t serial) // FEAT-RD5
{
    if (serial == 0u)
        return 0ull;
    const RdSerialSlot &slot = rdRingSlot(g_serialRing3d, g_serialRing2d, serial); // FIX-RD72
    const uint32_t s1 = slot.serial.load(std::memory_order_acquire);
    if (s1 != serial)
        return 0ull;
    const uint64_t cid = slot.contentId.load(std::memory_order_relaxed);
    if (slot.serial.load(std::memory_order_acquire) != serial)
        return 0ull;
    return cid;
}

bool ps2xRdIsUniformBlackTex(uint32_t serial) // FIX-T217: every texel RGB == 0 (alpha ignored); cached per content id
{
    const uint64_t cid = ps2xRdLookupContentId(serial);
    if (cid == 0ull)
        return false;
    static std::unordered_map<uint64_t, bool> s_blackCache;
    std::lock_guard<std::mutex> lk(g_contentMutex);
    const auto hit = s_blackCache.find(cid);
    if (hit != s_blackCache.end())
        return hit->second;
    const auto cit = g_contentMap.find(cid);
    if (cit == g_contentMap.end() || cit->second.rgba.empty())
        return false; // (not cached: content may arrive later)
    const auto *px = reinterpret_cast<const uint32_t *>(cit->second.rgba.data());
    const size_t total = cit->second.rgba.size() / 4u;
    bool black = true;
    for (size_t i = 0u; i < total && black; ++i)
        black = (px[i] & 0x00FFFFFFu) == 0u;
    if (s_blackCache.size() > 4096u)
        s_blackCache.clear();
    s_blackCache[cid] = black;
    return black;
}

unsigned int ps2xRdGetTextureForBatch(uint32_t serial, uint64_t tex0, uint64_t texa) // FEAT-RD5
{
    const uint32_t curFrame = g_texFrame.load(std::memory_order_relaxed);
    const uint64_t cid = ps2xRdLookupContentId(serial);
    if (cid != 0ull)
    {
        auto it = g_glByContentId.find(cid);
        if (it != g_glByContentId.end())
        {
            if (it->second.lastFrame != curFrame) // FIX-MEM2
                ++it->second.useFrames; // FIX-MEM2
            it->second.lastFrame = curFrame;
            ++g_exactSinceLog;
            if (g_probeBt1) // PROBE-BT1
            {
                const uint32_t tbp0 = static_cast<uint32_t>(tex0 & 0x3FFFull);
                const uint32_t tbw = static_cast<uint32_t>((tex0 >> 14) & 0x3Full);
                const uint8_t psm = static_cast<uint8_t>((tex0 >> 20) & 0x3Full);
                const uint32_t cbp = static_cast<uint32_t>((tex0 >> 37) & 0x3FFFull);
                const uint8_t cpsm = static_cast<uint8_t>((tex0 >> 51) & 0xFull);
                const uint64_t tex0Key = tex0 & (0x3FFFFFFFFull | (0xFFFFFFull << 37));
                bt1ReportReuseCid(cid, tex0, tex0Key, psm, tbp0, tbw, cbp, cpsm, isIndexedPsm(psm), serial);
            }
            if (s_ip2TexSaveOn) // PROBE-IP2
            {
                const uint32_t tbp0 = static_cast<uint32_t>(tex0 & 0x3FFFull);
                if (ip2MatchesTbp(tbp0))
                {
                    const uint32_t tbw = static_cast<uint32_t>((tex0 >> 14) & 0x3Full);
                    const uint8_t psm = static_cast<uint8_t>((tex0 >> 20) & 0x3Full);
                    const uint32_t cbp = static_cast<uint32_t>((tex0 >> 37) & 0x3FFFull);
                    uint32_t w = 0u, h = 0u;
                    std::vector<uint8_t> rgbaCopy;
                    {
                        std::lock_guard<std::mutex> lk(g_contentMutex);
                        auto cit = g_contentMap.find(cid);
                        if (cit != g_contentMap.end())
                        {
                            cit->second.lastFrame = curFrame; // FIX-T95
                            w = cit->second.w;
                            h = cit->second.h;
                            rgbaCopy = cit->second.rgba;
                        }
                    }
                    if (w > 0u && h > 0u && !rgbaCopy.empty())
                        ip2MaybeTexSave(tbp0, tbw, psm, w, h, cbp, rgbaCopy.data(), g_rdVram.load(std::memory_order_acquire));
                }
            }
            noteTexUse(cid, tex0); // PROBE-E3c
            return it->second.glId;
        }
        uint32_t w = 0u, h = 0u, cpsmFeat = 0u;
        std::vector<uint8_t> rgbaCopy;
        {
            std::lock_guard<std::mutex> lk(g_contentMutex);
            auto cit = g_contentMap.find(cid);
            if (cit != g_contentMap.end())
            {
                cit->second.lastFrame = curFrame; // FIX-T95
                w = cit->second.w;
                h = cit->second.h;
                cpsmFeat = cit->second.psm;
                rgbaCopy = cit->second.rgba;
            }
        }
        if (w > 0u && h > 0u && !rgbaCopy.empty())
        {
            if (s_ip2TexSaveOn) // PROBE-IP2
            {
                const uint32_t tbp0 = static_cast<uint32_t>(tex0 & 0x3FFFull);
                const uint32_t tbw = static_cast<uint32_t>((tex0 >> 14) & 0x3Full);
                const uint32_t cbp = static_cast<uint32_t>((tex0 >> 37) & 0x3FFFull);
                ip2MaybeTexSave(tbp0, tbw, static_cast<uint8_t>(cpsmFeat), w, h, cbp, rgbaCopy.data(), g_rdVram.load(std::memory_order_acquire));
            }
            const unsigned int glId = rd6Upload(cid, w, h, cpsmFeat, rgbaCopy); // FEAT-RD6
            g_glByContentId.emplace(cid, RdContentGl{glId, curFrame, curFrame, 1u}); // FIX-MEM2
            ++g_decodesSinceLog;
            ++g_exactSinceLog;
            noteTexUse(cid, tex0); // PROBE-E3c
            return glId;
        }
    }
    if (g_probeBt1) // PROBE-BT2
    {
        const int kind = g_bt2Kind;
        g_bt2Kind = -1;
        const uint32_t kIdx = (kind == 0) ? 0u : (kind == 1 ? 1u : 2u);
        const uint32_t slotSerial = (serial != 0u) ? rdRingSlot(g_serialRing3d, g_serialRing2d, serial).serial.load(std::memory_order_acquire) : 0u; // FIX-RD72
        uint32_t mIdx = 4u;
        char missChar = 'E';
        if (serial == 0u)
        {
            mIdx = 0u;
            missChar = 'A';
        }
        else if (cid != 0ull)
        {
            mIdx = 3u;
            missChar = 'D';
        }
        else if (slotSerial != serial)
        {
            mIdx = 1u;
            missChar = 'B';
        }
        else if (slotSerial == serial)
        {
            mIdx = 2u;
            missChar = 'C';
        }
        g_bt2Miss[kIdx][mIdx].fetch_add(1u, std::memory_order_relaxed);
        if (g_bt2Lines.load(std::memory_order_relaxed) < 40u &&
            g_bt2Lines.fetch_add(1u, std::memory_order_relaxed) < 40u)
        {
            const uint8_t psm = static_cast<uint8_t>((tex0 >> 20) & 0x3Full);
            const long long diff = static_cast<long long>(serial) - static_cast<long long>(slotSerial);
            ps2xSafeLog("[rdbt2] miss=%c kind=%d serial=%u slotSerial=%u diff=%lld contentId=%llx tex0=%llx psm=%u indexed=%d\n",
                        missChar, kind, static_cast<unsigned>(serial), static_cast<unsigned>(slotSerial),
                        diff, static_cast<unsigned long long>(cid), static_cast<unsigned long long>(tex0),
                        static_cast<unsigned>(psm), isIndexedPsm(psm) ? 1 : 0);
        }
    }
    ++g_fallbackSinceLog;
    return ps2xRdGetTexture(tex0, texa);
}

// PROBE-E8e
static std::atomic<uint32_t> s_e8eMaxWritten{0};
static std::atomic<uint32_t> s_e8eWritesSec{0};

uint32_t ps2xRdE8eStateHead(uint32_t *writesOut)
{
    if (writesOut)
        *writesOut = s_e8eWritesSec.exchange(0u, std::memory_order_relaxed);
    return s_e8eMaxWritten.load(std::memory_order_relaxed);
}

uint32_t ps2xRdE8eSlotSerial(uint32_t serial)
{
    return g_stateRing[serial & (kRdRingSize - 1u)].serial.load(std::memory_order_relaxed);
}

void ps2xRdNoteState(uint32_t serial, uint64_t prim, uint64_t alpha, uint64_t test, uint64_t frame,
                     uint64_t zbuf, uint64_t tex0, uint64_t tex1, uint64_t clamp, uint64_t texa, uint64_t fba) // FEAT-RD17
{
    if (serial == 0u)
        return;
    RdStateSlot &slot = g_stateRing[serial & (kRdRingSize - 1u)];
    slot.serial.store(0u, std::memory_order_release);
    slot.prim.store(prim, std::memory_order_relaxed);
    slot.alpha.store(alpha, std::memory_order_relaxed);
    slot.test.store(test, std::memory_order_relaxed);
    slot.frame.store(frame, std::memory_order_relaxed);
    slot.zbuf.store(zbuf, std::memory_order_relaxed);
    slot.tex0.store(tex0, std::memory_order_relaxed);
    slot.tex1.store(tex1, std::memory_order_relaxed);
    slot.clamp.store(clamp, std::memory_order_relaxed);
    slot.texa.store(texa, std::memory_order_relaxed);
    slot.fba.store(fba, std::memory_order_relaxed);
    slot.serial.store(serial, std::memory_order_release);
    // PROBE-E8e
    s_e8eWritesSec.fetch_add(1u, std::memory_order_relaxed);
    uint32_t curMax = s_e8eMaxWritten.load(std::memory_order_relaxed);
    while (serial > curMax && !s_e8eMaxWritten.compare_exchange_weak(curMax, serial, std::memory_order_relaxed)) {}
}

void ps2xRdNoteXyoff(uint32_t serial, uint64_t xyoff) // FEAT-RD21
{
    if (serial == 0u)
        return;
    g_stateRing[serial & (kRdRingSize - 1u)].xyoff.store(xyoff, std::memory_order_relaxed);
}

void ps2xRdNoteScissor(uint32_t serial, uint64_t scis) // FEAT-RD22
{
    if (serial == 0u)
        return;
    g_stateRing[serial & (kRdRingSize - 1u)].scis.store(scis, std::memory_order_relaxed);
}

bool ps2xRdLookupScissor(uint32_t serial, uint64_t &scis) // FEAT-RD22
{
    if (serial == 0u)
        return false;
    const RdStateSlot &slot = g_stateRing[serial & (kRdRingSize - 1u)];
    if (slot.serial.load(std::memory_order_acquire) != serial)
        return false;
    scis = slot.scis.load(std::memory_order_relaxed);
    return true;
}

bool ps2xRdLookupXyoff(uint32_t serial, uint64_t &xyoff) // FEAT-RD21
{
    if (serial == 0u)
        return false;
    const RdStateSlot &slot = g_stateRing[serial & (kRdRingSize - 1u)];
    if (slot.serial.load(std::memory_order_acquire) != serial)
        return false;
    xyoff = slot.xyoff.load(std::memory_order_relaxed);
    return true;
}

bool ps2xRdLookupState(uint32_t serial, uint64_t &prim, uint64_t &alpha, uint64_t &test, uint64_t &frame,
                       uint64_t &zbuf, uint64_t &tex0, uint64_t &tex1, uint64_t &clamp, uint64_t &texa, uint64_t &fba) // FEAT-RD17
{
    if (serial == 0u)
        return false;
    const RdStateSlot &slot = g_stateRing[serial & (kRdRingSize - 1u)];
    if (slot.serial.load(std::memory_order_acquire) != serial)
        return false;
    prim = slot.prim.load(std::memory_order_relaxed);
    alpha = slot.alpha.load(std::memory_order_relaxed);
    test = slot.test.load(std::memory_order_relaxed);
    frame = slot.frame.load(std::memory_order_relaxed);
    zbuf = slot.zbuf.load(std::memory_order_relaxed);
    tex0 = slot.tex0.load(std::memory_order_relaxed);
    tex1 = slot.tex1.load(std::memory_order_relaxed);
    clamp = slot.clamp.load(std::memory_order_relaxed);
    texa = slot.texa.load(std::memory_order_relaxed);
    fba = slot.fba.load(std::memory_order_relaxed);
    return slot.serial.load(std::memory_order_acquire) == serial;
}

bool ps2xRdGetClutRgba256(uint64_t tex0, uint64_t texa, uint32_t out[256]) // FIX-RD82B
{
    if (!out)
        return false;
    const uint32_t tbp0 = static_cast<uint32_t>(tex0 & 0x3FFFull);
    const uint32_t tbw = static_cast<uint32_t>((tex0 >> 14) & 0x3Full);
    const uint8_t psm = static_cast<uint8_t>((tex0 >> 20) & 0x3Full);
    const uint32_t tw = static_cast<uint32_t>((tex0 >> 26) & 0xFull);
    const uint32_t th = static_cast<uint32_t>((tex0 >> 30) & 0xFull);
    const uint32_t cbp = static_cast<uint32_t>((tex0 >> 37) & 0x3FFFull);
    const uint8_t cpsm = static_cast<uint8_t>((tex0 >> 51) & 0xFull);
    const uint8_t csm = static_cast<uint8_t>((tex0 >> 55) & 0x1ull);

    if (!isSupportedTex(psm, cpsm, csm) || !isIndexedPsm(psm) || isFourBitPsm(psm))
        return false;

    RdClutNote note{};
    bool haveNote = false;
    {
        std::lock_guard<std::mutex> lk(g_clutMutex);
        auto nit = g_clutNotes.find(RdClutKey{tbp0, tbw, psm, tw, th});
        if (nit != g_clutNotes.end())
        {
            note = nit->second;
            haveNote = true;
        }
    }
    if (haveNote)
    {
        buildClutFrom512(texa, note.cpsm, note.csa, false, note.clut, out);
        return true;
    }

    const uint8_t *vram = g_rdVram.load(std::memory_order_acquire);
    if (!vram)
        return false;
    GSMem::TexturePageCache pageCache;
    const bool sixteenBit = (cpsm == GS_PSM_CT16 || cpsm == GS_PSM_CT16S);
    for (uint32_t i = 0u; i < 256u; ++i)
    {
        const uint32_t srcIdx = swizzleClutIndexCSM1(i);
        const uint32_t raw = GSMem::ReadTexture(pageCache, vram, cpsm, cbp, 1u, srcIdx & 0x0Fu, srcIdx >> 4u);
        if (sixteenBit)
            out[i] = applyTexa(texa, cpsm, rgba5551ToRgba8888(static_cast<uint16_t>(raw)));
        else if (cpsm == GS_PSM_CT24)
            out[i] = applyTexa(texa, cpsm, raw & 0xFFFFFFu);
        else
            out[i] = raw;
    }
    return true;
}

bool ps2xRdLookupTexMeta(uint32_t glId, uint64_t &outContentHash, uint32_t &outW, uint32_t &outH) // FEAT-T112
{
    if (glId == 0u)
    {
        outContentHash = 0ull;
        outW = 0u;
        outH = 0u;
        return false;
    }
    std::lock_guard<std::mutex> lk(g_texMetaMutex);
    auto it = g_texMetaByGlId.find(glId);
    if (it == g_texMetaByGlId.end())
    {
        outContentHash = 0ull;
        outW = 0u;
        outH = 0u;
        return false;
    }
    outContentHash = it->second.contentHash;
    outW = it->second.w;
    outH = it->second.h;
    return true;
}
