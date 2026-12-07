// FEAT-SCN1
#include "rd_scenery.h"
#include "rd_enhance.h"
#include "rd_lamps.h" // FEAT-T4

#include <algorithm> // FEAT-SCN5
#include <array> // FEAT-SCN8
#include <atomic>
#include <chrono>
#include <cmath> // FEAT-SCN8
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstdlib> // FEAT-SCN5
#include <cstring>
#include <mutex>
#include <string>
#include <thread>

extern void ps2xSafeLog(const char *fmt, ...);

namespace { // PROBE-T100: shared ready-log steady clock & per-level-entry state
const auto s_readyClockT0 = std::chrono::steady_clock::now();
std::atomic<uint64_t> s_readyEntrySeq{0};
std::atomic<int64_t> s_readyEntryNs{0};
std::mutex s_readyStageMutex;
std::string s_readyStageName;
} // namespace

bool ps2xReadyLogEnabled() {
    static const bool s_on = []() {
        const char *e = std::getenv("PS2X_READY_LOG");
        return e && std::strcmp(e, "1") == 0;
    }();
    return s_on;
}

double ps2xReadyLogMs() {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - s_readyClockT0).count();
}

uint64_t ps2xReadyStageSeq() {
    return s_readyEntrySeq.load(std::memory_order_acquire);
}

double ps2xReadySinceEntryMs() {
    const int64_t entryNs = s_readyEntryNs.load(std::memory_order_acquire);
    if (entryNs <= 0) return -1.0;
    const int64_t nowNs = std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now() - s_readyClockT0).count();
    return static_cast<double>(nowNs - entryNs) * 1e-6;
}

bool ps2xReadyIsLevel() { // PROBE-T102
    std::lock_guard<std::mutex> lock(s_readyStageMutex);
    return s_readyStageName.rfind("/stage/", 0) == 0;
}

void ps2xReadyLog(const char *stageOverride, const char *ev, const char *fmt, ...) {
    if (!ps2xReadyLogEnabled()) return;
    const double tMs = ps2xReadyLogMs();
    std::string st;
    if (stageOverride) {
        st = stageOverride;
    } else {
        std::lock_guard<std::mutex> lock(s_readyStageMutex);
        st = s_readyStageName;
    }
    if (st.empty()) st = "-";
    char detail[512];
    detail[0] = '\0';
    if (fmt && *fmt) {
        va_list ap;
        va_start(ap, fmt);
        std::vsnprintf(detail, sizeof(detail), fmt, ap);
        va_end(ap);
    }
    if (detail[0] != '\0')
        ps2xSafeLog("[ready] t=%.1f stage=%s ev=%s %s\n", tMs, st.c_str(), ev, detail);
    else
        ps2xSafeLog("[ready] t=%.1f stage=%s ev=%s\n", tMs, st.c_str(), ev);
}

void ps2xLevelHoldNotePendingDecode(); // FEAT-T104
void ps2xLevelHoldOnNameChanged();     // FEAT-T104
bool ps2xLevelHoldActive();            // FEAT-T104
float ps2xLevelHoldOverlayAlpha();     // FEAT-T104
void ps2xLevelHoldShutdown();          // FEAT-T104
void ps2xLevelHoldTick(bool hasNewGuestFrame, bool enhanceOn); // FEAT-T104
void ps2xLevelHoldQueryReady(uint64_t scnGen, const char *stage,
                             bool &outScnGpu, bool &outShadows, bool &outWater, bool &outBounce, bool &outHasSun); // FEAT-T104
void ps2xLevelHoldQueryWaterDiag(uint64_t &outHoldAppliedGen, bool &outHasSeabedView); // FEAT-T108
uint64_t ps2xLevelHoldCaptureSeq(); // FEAT-T108

namespace {

constexpr size_t kPs2RamSize = 32u * 1024u * 1024u;
constexpr uint32_t kStageNameAddr = 0x649448u;

std::mutex s_ctrlMutex;
std::condition_variable s_cv;
std::thread s_worker;
bool s_started = false;
bool s_stop = false;
std::atomic<const uint8_t *> s_rdram{nullptr};
std::atomic<uint64_t> s_stageSeq{0}; // FEAT-SCN2

std::mutex s_pubMutex;
std::shared_ptr<const RdScenery> s_published;
std::string s_publishedStage; // FEAT-SCN2
std::string s_liveStage; // FEAT-SCN2
uint64_t s_generation = 0;

constexpr size_t kMaxShadowModels = 64u; // FEAT-SCN5
std::atomic<uint32_t> s_shadowModels[kMaxShadowModels]{}; // FEAT-SCN5
std::atomic<size_t> s_shadowModelCount{0}; // FEAT-SCN5
std::atomic<bool> s_keepGameShadows{[]() { // FEAT-SCN5
    const char *e = std::getenv("PS2X_ENH_KEEP_GAME_SHADOWS");
    return e && std::strcmp(e, "1") == 0;
}()};

std::mutex s_casterMutex; // FEAT-SCN7
std::vector<RdCasterRange> s_casters; // FEAT-SCN7

std::mutex s_bubbleMutex; // FEAT-SCN8
std::vector<std::array<float, 4>> s_actorBubbles; // FEAT-SCN8
std::vector<RdGrassPusher> s_grassPushers; // FEAT-GRASSPUSH

std::mutex s_filterMutex; // FEAT-SCN9
uint32_t s_filterRejected = 0u; // FEAT-SCN9
double s_filterMs = 0.0; // FEAT-SCN9
uint32_t s_emptyFrames = 0u; // FIX-SCN12
uint32_t s_noFlagFrames = 0u; // FIX-SCN14
uint32_t s_noCamFrames = 0u; // FIX-SCN14
uint32_t s_heldFrames = 0u; // FIX-SCN14
uint32_t s_invCount = 0u; // FIX-SCN14

struct CamRingEntry { // FIX-SCN12 FIX-SCN13 FIX-SCN14
    uint32_t hash = 0u;
    float mat[16]{};
    bool valid = false;
};
constexpr size_t kCamRingSize = 128u; // FIX-SCN14
std::mutex s_camRingMutex; // FIX-SCN12
CamRingEntry s_invCamRing[kCamRingSize]{}; // FIX-SCN14
size_t s_invCamRingNext = 0u; // FIX-SCN14
CamRingEntry s_leanCamRing[kCamRingSize]{}; // FIX-SCN14
size_t s_leanCamRingNext = 0u; // FIX-SCN14

void clearActorBubbles() { // FEAT-SCN8
    std::lock_guard<std::mutex> lock(s_bubbleMutex);
    s_actorBubbles.clear();
    s_grassPushers.clear(); // FEAT-GRASSPUSH
}

void clearShadowModels() { // FEAT-SCN5
    s_shadowModelCount.store(0u, std::memory_order_release);
}

void publishShadowModels(const std::vector<uint32_t> &models) { // FEAT-SCN5
    s_shadowModelCount.store(0u, std::memory_order_release);
    const size_t n = std::min(models.size(), kMaxShadowModels);
    for (size_t i = 0; i < n; ++i) {
        s_shadowModels[i].store(models[i], std::memory_order_relaxed);
    }
    s_shadowModelCount.store(n, std::memory_order_release);
}

std::shared_ptr<const RdScenerySpatialHash> s_spatialHash; // FEAT-SCN10
std::atomic<bool> s_charShadows{[]() { // FEAT-SCN10
    const char *e = std::getenv("PS2X_ENH_CHAR_SHADOWS");
    return !(e && std::strcmp(e, "0") == 0);
}()};
std::atomic<float> s_shadowBias{[]() { // FIX-SCN11
    const char *e = std::getenv("PS2X_ENH_SHADOW_BIAS");
    if (e && *e) {
        char *end = nullptr;
        const float v = std::strtof(e, &end);
        if (end != e && std::isfinite(v))
            return std::clamp(v, 0.25f, 6.0f);
    }
    return 1.0f;
}()};

uint64_t packSpatialCell(int32_t ix, int32_t iy, int32_t iz) { // FEAT-SCN10
    const uint64_t ux = static_cast<uint64_t>(ix + 1048576) & 0x1FFFFFull;
    const uint64_t uy = static_cast<uint64_t>(iy + 1048576) & 0x1FFFFFull;
    const uint64_t uz = static_cast<uint64_t>(iz + 1048576) & 0x1FFFFFull;
    return (ux << 42u) | (uy << 21u) | uz;
}

std::shared_ptr<const RdScenerySpatialHash> buildSpatialHash(const RdScenery &scenery) { // FEAT-SCN10
    auto sh = std::make_shared<RdScenerySpatialHash>();
    size_t totalVerts = 0;
    for (const RdSceneryPiece &p : scenery.pieces) {
        totalVerts += p.positions.size() / 3u;
    }
    sh->coords.reserve(totalVerts * 3u);
    sh->next.reserve(totalVerts);
    sh->head.reserve(totalVerts);

    uint32_t idx = 0;
    for (const RdSceneryPiece &p : scenery.pieces) {
        const size_t n = p.positions.size() / 3u;
        for (size_t i = 0; i < n; ++i) {
            const float x = p.positions[i * 3u + 0u];
            const float y = p.positions[i * 3u + 1u];
            const float z = p.positions[i * 3u + 2u];
            sh->coords.push_back(x);
            sh->coords.push_back(y);
            sh->coords.push_back(z);
            const int32_t ix = static_cast<int32_t>(std::floor(x / RdScenerySpatialHash::kCellSize));
            const int32_t iy = static_cast<int32_t>(std::floor(y / RdScenerySpatialHash::kCellSize));
            const int32_t iz = static_cast<int32_t>(std::floor(z / RdScenerySpatialHash::kCellSize));
            const uint64_t key = packSpatialCell(ix, iy, iz);
            auto it = sh->head.find(key);
            const int32_t prev = (it != sh->head.end()) ? it->second : -1;
            sh->next.push_back(prev);
            sh->head[key] = static_cast<int32_t>(idx);
            idx++;
        }
    }
    return sh;
}

void dropPublishedLocked() {
    clearShadowModels(); // FEAT-SCN5
    clearActorBubbles(); // FEAT-SCN8
    s_spatialHash.reset(); // FEAT-SCN10
    if (s_published) {
        s_published.reset();
        s_publishedStage.clear();
        s_generation++;
    }
}

void dropPublished() {
    std::lock_guard<std::mutex> lock(s_pubMutex);
    dropPublishedLocked();
}

std::string readStageName(const uint8_t *rdram) {
    const char *raw = reinterpret_cast<const char *>(rdram + kStageNameAddr);
    char buf[64]{};
    size_t len = 0;
    while (len < 63u && raw[len] != '\0') {
        buf[len] = raw[len];
        len++;
    }
    buf[len] = '\0';
    return std::string(buf, len);
}

void workerLoop() {
    std::string lastStage;
    bool hasPending = false;
    uint64_t pendingLayoutHash = 0;
    uint64_t publishedLayoutHash = 0;
    uint64_t publishedMatrixHash = 0;
    std::string lastDataLogStage;
    uint64_t lastDataLogHash = 0;
    uint64_t lastReadyPubSeq = 0;
    bool slowCadence = true;
    auto pendingSince = std::chrono::steady_clock::now();
    auto unchangedSince = std::chrono::steady_clock::now();

    for (;;) {
        const bool readyLog = ps2xReadyLogEnabled();
        {
            std::unique_lock<std::mutex> lock(s_ctrlMutex);
            s_cv.wait_for(lock, std::chrono::milliseconds(slowCadence ? 1000 : 100), [] { return s_stop; });
            if (s_stop) break;
        }

        const auto now = std::chrono::steady_clock::now();

        const uint8_t *rdram = s_rdram.load(std::memory_order_acquire);
        if (!rdram || !ps2xEnhanceOn()) {
            hasPending = false;
            pendingLayoutHash = 0;
            publishedLayoutHash = 0;
            publishedMatrixHash = 0;
            slowCadence = true;
            dropPublished();
            continue;
        }

        const uint64_t seqBefore = s_stageSeq.load(std::memory_order_acquire); // FEAT-SCN2
        const std::string stage = readStageName(rdram);
        if (readyLog && stage != lastDataLogStage) {
            lastDataLogStage = stage;
            lastDataLogHash = 0;
        }
        const bool inStage = (stage.rfind("/stage/", 0) == 0);
        if (stage != lastStage) {
            lastStage = stage;
            hasPending = false;
            pendingLayoutHash = 0;
            publishedLayoutHash = 0;
            publishedMatrixHash = 0;
            slowCadence = !inStage;
            dropPublished();
        }

        if (!inStage) {
            hasPending = false;
            pendingLayoutHash = 0;
            publishedLayoutHash = 0;
            publishedMatrixHash = 0;
            slowCadence = true;
            dropPublished();
            continue;
        }

        auto decoded = std::make_shared<RdScenery>();
        const auto t0 = std::chrono::steady_clock::now();
        const bool ok = rdSceneryDecode(rdram, kPs2RamSize, *decoded);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();

        if (s_stageSeq.load(std::memory_order_acquire) != seqBefore || readStageName(rdram) != stage) { // FEAT-SCN2
            hasPending = false;
            pendingLayoutHash = 0;
            publishedLayoutHash = 0;
            publishedMatrixHash = 0;
            slowCadence = false;
            continue;
        }

        if (readyLog && ok && decoded->layoutHash != lastDataLogHash) {
            lastDataLogHash = decoded->layoutHash;
            ps2xReadyLog(stage.c_str(), "data", "hash=%016llx tris=%zu decodeMs=%.1f",
                         static_cast<unsigned long long>(decoded->layoutHash),
                         decoded->triangleCount(), ms);
        }

        if (!ok) {
            hasPending = false;
            continue;
        }

        ::ps2xLevelHoldNotePendingDecode(); // FEAT-T104
        if (!hasPending || decoded->layoutHash != pendingLayoutHash) {
            hasPending = true;
            pendingLayoutHash = decoded->layoutHash;
            pendingSince = now;
            if (!::ps2xLevelHoldActive())
                continue;
        }

        if (!slowCadence && !::ps2xLevelHoldActive() && (now - pendingSince < std::chrono::milliseconds(300))) {
            continue;
        }

        const bool layoutChanged = (decoded->layoutHash != publishedLayoutHash);
        const bool matrixChanged = (decoded->matrixHash != publishedMatrixHash);
        std::shared_ptr<const RdScenerySpatialHash> newSpatial; // FEAT-SCN10
        if (!s_published || layoutChanged || matrixChanged) {
            newSpatial = buildSpatialHash(*decoded);
        }
        {
            std::lock_guard<std::mutex> lock(s_pubMutex);
            if (s_stageSeq.load(std::memory_order_acquire) != seqBefore || stage != s_liveStage) { // FEAT-SCN2
                hasPending = false;
                pendingLayoutHash = 0;
                publishedLayoutHash = 0;
                publishedMatrixHash = 0;
                slowCadence = false;
                continue;
            }
            const bool needPublish = (!s_published || layoutChanged || matrixChanged);
            if (needPublish) {
                const bool isNewLayout = (!s_published || layoutChanged);
                s_published = decoded;
                s_spatialHash = std::move(newSpatial); // FEAT-SCN10
                s_publishedStage = stage;
                s_generation++;
                publishedLayoutHash = decoded->layoutHash;
                publishedMatrixHash = decoded->matrixHash;
                unchangedSince = now;
                publishShadowModels(decoded->shadowModels); // FEAT-SCN5
                if (isNewLayout) {
                    const uint64_t rseq = ps2xReadyStageSeq();
                    if (readyLog && rseq != 0 && rseq != lastReadyPubSeq) {
                        lastReadyPubSeq = rseq;
                        ps2xReadyLog(stage.c_str(), "ready", "item=scenery_publish pieces=%zu tris=%zu ms=%.1f",
                                     decoded->pieces.size(), decoded->triangleCount(), ms);
                    }
                    ps2xSafeLog("[scenery] stage=%s pieces=%zu triangles=%zu ms=%.1f\n",
                                stage.c_str(), decoded->pieces.size(), decoded->triangleCount(), ms);
                    size_t trisTextured = 0; // FEAT-GRASSTEX
                    size_t trisTotal = 0;
                    for (const auto &pc : decoded->pieces) {
                        const size_t nTri = pc.indices.size() / 3u;
                        trisTotal += nTri;
                        for (size_t ti = 0; ti < pc.triTex.size() && ti < nTri; ++ti) {
                            if (pc.triTex[ti] >= 0) ++trisTextured;
                        }
                    }
                    ps2xSafeLog("[scenery] textures used=%zu missing=%zu tris_textured=%zu/%zu\n",
                                decoded->textures.size(), decoded->missingTextures, trisTextured, trisTotal);
                    ps2xSafeLog("[scenery] overlays=%zu\n", decoded->shadowModels.size()); // FEAT-SCN5
                }
            } else if (!slowCadence && s_published && (now - unchangedSince >= std::chrono::seconds(5))) {
                slowCadence = true;
            }
        }
    }
}
} // namespace

// FEAT-WATER1 FEAT-WATER1b: runtime test switch to hide game water by moving matrix translation Y (record+0x84) to -100000
namespace {
constexpr float kWaterHiddenTy = -100000.0f;
struct WaterTransBackup {
    uint32_t record = 0;
    std::string name;
    float origTy = 0.0f;
};
std::atomic<bool> s_hideGameWater{false};
std::atomic<uint64_t> s_waterDrawnStageSeq{0};
std::atomic<uint64_t> s_waterDrawnScnGen{0};
std::mutex s_waterPatchMutex;
std::vector<WaterTransBackup> s_waterPatched;

bool waterRecordNameMatches(const uint8_t *rdram, uint32_t record, const std::string &expected) {
    if (record > kPs2RamSize || kPs2RamSize - record < 0x100u || expected.empty()) return false;
    const char *raw = reinterpret_cast<const char *>(rdram + record);
    const size_t n = expected.size();
    for (size_t i = 0; i < n; ++i) {
        if (raw[i] != expected[i]) return false;
    }
    return raw[n] == '\0';
}

bool isSteepWaterPiece(const RdSceneryPiece &pc) { // FEAT-WATER4c: keep waterfalls / steep water draws (>15% steep area)
    const size_t nv = pc.positions.size() / 3u;
    double totalArea = 0.0;
    double steepArea = 0.0;
    for (size_t ii = 0; ii + 2u < pc.indices.size(); ii += 3u) {
        const uint32_t i0 = pc.indices[ii + 0u];
        const uint32_t i1 = pc.indices[ii + 1u];
        const uint32_t i2 = pc.indices[ii + 2u];
        if (i0 >= nv || i1 >= nv || i2 >= nv) continue;
        const float x0 = pc.positions[i0 * 3u + 0u], y0 = pc.positions[i0 * 3u + 1u], z0 = pc.positions[i0 * 3u + 2u];
        const float x1 = pc.positions[i1 * 3u + 0u], y1 = pc.positions[i1 * 3u + 1u], z1 = pc.positions[i1 * 3u + 2u];
        const float x2 = pc.positions[i2 * 3u + 0u], y2 = pc.positions[i2 * 3u + 1u], z2 = pc.positions[i2 * 3u + 2u];
        const float ex1 = x1 - x0, ey1 = y1 - y0, ez1 = z1 - z0;
        const float ex2 = x2 - x0, ey2 = y2 - y0, ez2 = z2 - z0;
        const float nx = ey1 * ez2 - ez1 * ey2;
        const float ny = ez1 * ex2 - ex1 * ez2;
        const float nz = ex1 * ey2 - ey1 * ex2;
        const float len = std::sqrt(nx * nx + ny * ny + nz * nz);
        if (len > 1e-6f) {
            totalArea += len;
            if (std::fabs(ny) < 0.85f * len) {
                steepArea += len;
            }
        }
    }
    return totalArea > 1e-6 && (steepArea / totalArea) > 0.15;
}

void restoreWaterFlags(uint8_t *rwRdram) {
    std::lock_guard<std::mutex> lock(s_waterPatchMutex);
    if (rwRdram) {
        for (const WaterTransBackup &wb : s_waterPatched) {
            if (waterRecordNameMatches(rwRdram, wb.record, wb.name)) {
                std::memcpy(rwRdram + wb.record + 0x84u, &wb.origTy, sizeof(float));
            }
        }
    }
    s_waterPatched.clear();
}
std::mutex s_namedObjMutex; // FEAT-T4
std::vector<RdNamedObject> s_namedObjects; // FEAT-T4
std::vector<std::pair<std::string, size_t>> s_pieceIndexMap; // FEAT-T5

struct CloudTransBackup { // FEAT-T9
    uint32_t record;
    char name[36];
    float origTy;
};
constexpr float kCloudHiddenTy = -100000.0f; // FEAT-T9
std::mutex s_cloudPatchMutex; // FEAT-T9
std::vector<CloudTransBackup> s_cloudPatched; // FEAT-T9
std::mutex s_skyPiecesMutex; // FEAT-T9
std::vector<RdSkyPieceInfo> s_skyPieces; // FEAT-T9

bool readCloudRecordName(const uint8_t *rdram, uint32_t rec, char outName[36]) { // FEAT-T9
    if (!rdram || rec > kPs2RamSize || kPs2RamSize - rec < 0x100u) return false;
    const char *raw = reinterpret_cast<const char *>(rdram + rec);
    size_t len = 0u;
    while (len < 32u && raw[len] != '\0') {
        const unsigned char ch = static_cast<unsigned char>(raw[len]);
        if (ch < 0x20u || ch >= 0x7Fu) return false;
        outName[len] = raw[len];
        ++len;
    }
    if (len == 0u) return false;
    outName[len] = '\0';
    return true;
}

bool cloudRecordNameMatches(const uint8_t *rdram, uint32_t rec, const char *name) { // FEAT-T9
    char cur[36]{};
    if (!readCloudRecordName(rdram, rec, cur)) return false;
    return std::strcmp(cur, name) == 0;
}

bool ciSubstringMatch(const char *haystack, const char *needle, size_t needleLen) { // FEAT-T9
    if (!haystack || !needle || needleLen == 0u) return false;
    const size_t hayLen = std::strlen(haystack);
    if (needleLen > hayLen) return false;
    for (size_t i = 0u; i + needleLen <= hayLen; ++i) {
        bool eq = true;
        for (size_t j = 0u; j < needleLen; ++j) {
            const unsigned char a = static_cast<unsigned char>(haystack[i + j]);
            const unsigned char b = static_cast<unsigned char>(needle[j]);
            if (std::tolower(a) != std::tolower(b)) {
                eq = false;
                break;
            }
        }
        if (eq) return true;
    }
    return false;
}

bool nameMatchesCloudHideList(const char *name, const char *hideList) { // FEAT-T9
    if (!name || !hideList || hideList[0] == '\0') return false;
    const char *p = hideList;
    while (*p != '\0') {
        while (*p == ',' || *p == ' ' || *p == '\t') ++p;
        if (*p == '\0') break;
        const char *tokStart = p;
        while (*p != '\0' && *p != ',') ++p;
        const char *tokEnd = p;
        while (tokEnd > tokStart && (tokEnd[-1] == ' ' || tokEnd[-1] == '\t')) --tokEnd;
        const size_t tokLen = static_cast<size_t>(tokEnd - tokStart);
        if (tokLen > 0u && ciSubstringMatch(name, tokStart, tokLen)) return true;
        if (*p == ',') ++p;
    }
    return false;
}

void restoreCloudFlags(uint8_t *rwRdram) { // FEAT-T9
    std::lock_guard<std::mutex> lock(s_cloudPatchMutex);
    if (rwRdram) {
        for (const CloudTransBackup &cb : s_cloudPatched) {
            if (cloudRecordNameMatches(rwRdram, cb.record, cb.name)) {
                std::memcpy(rwRdram + cb.record + 0x84u, &cb.origTy, sizeof(float));
            }
        }
    }
    s_cloudPatched.clear();
}
} // namespace

bool ps2xHideGameWater() { // FEAT-WATER1
    return s_hideGameWater.load(std::memory_order_acquire);
}

void ps2xSetHideGameWater(bool on) { // FEAT-WATER1
    s_hideGameWater.store(on, std::memory_order_release);
}

uint64_t ps2xSceneryStageSeq() {
    return s_stageSeq.load(std::memory_order_acquire);
}

void ps2xSceneryNoteWaterDrawn(uint64_t stageSeq, uint64_t scnGen) {
    s_waterDrawnStageSeq.store(stageSeq, std::memory_order_release);
    s_waterDrawnScnGen.store(scnGen, std::memory_order_release);
}

void ps2xSceneryTick(const uint8_t *rdram) {
    if (!rdram) return;
    s_rdram.store(rdram, std::memory_order_release);

    std::shared_ptr<const RdScenery> curPub; // FEAT-SCN8
    uint64_t curPubGen = 0;
    const std::string stage = readStageName(rdram); // FEAT-SCN2
    bool stageChanged = false;
    bool nameChanged = false;
    std::string prevStage;
    {
        std::lock_guard<std::mutex> lock(s_pubMutex);
        if (stage != s_liveStage) {
            prevStage = s_liveStage;
            s_liveStage = stage;
            s_stageSeq.fetch_add(1u, std::memory_order_release);
            stageChanged = true;
            nameChanged = true;
        }
        if (s_published && stage != s_publishedStage) {
            dropPublishedLocked();
            stageChanged = true;
        }
        curPub = s_published; // FEAT-SCN8
        curPubGen = s_generation;
    }
    const uint64_t curStageSeq = s_stageSeq.load(std::memory_order_acquire);
    if (stageChanged) {
        s_waterDrawnStageSeq.store(0u, std::memory_order_release);
        s_waterDrawnScnGen.store(0u, std::memory_order_release);
    }
    if (nameChanged) {
        ::ps2xLevelHoldOnNameChanged(); // FEAT-T104
        s_cv.notify_one();
        {
            std::lock_guard<std::mutex> rlock(s_readyStageMutex);
            s_readyStageName = stage;
        }
        const int64_t nowNs = std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now() - s_readyClockT0).count();
        s_readyEntryNs.store(nowNs, std::memory_order_release);
        const uint64_t rseq = s_readyEntrySeq.fetch_add(1u, std::memory_order_acq_rel) + 1u;
        if (ps2xReadyLogEnabled()) {
            ps2xReadyLog(stage.c_str(), "name", "prev=%s seq=%llu",
                         prevStage.empty() ? "-" : prevStage.c_str(),
                         static_cast<unsigned long long>(rseq));
        }
    }
    if (stageChanged && !stage.empty()) { // FEAT-T11 FEAT-T12
        ps2xTodOnStageChanged(stage.c_str());
        ps2xWeatherOnStageChanged(stage.c_str());
    }

    uint8_t *rwRdram = const_cast<uint8_t *>(rdram); // FEAT-WATER1 FEAT-WATER1b FEAT-WATER2
    const bool enhanceOn = ps2xEnhanceOn();
    const bool hideTest = s_hideGameWater.load(std::memory_order_acquire);
    const RdEnhanceSettings enhSettings = enhanceOn ? ps2xEnhanceSettings() : RdEnhanceSettings{};
    const bool waterDrawn = (curPub != nullptr) &&
                            (curStageSeq != 0u) &&
                            (curPubGen != 0u) &&
                            (s_waterDrawnStageSeq.load(std::memory_order_acquire) == curStageSeq) &&
                            (s_waterDrawnScnGen.load(std::memory_order_acquire) == curPubGen);
    const bool replaceReady = enhSettings.water.on && waterDrawn;
    const bool hideSea = enhanceOn && (hideTest || replaceReady);
    const bool hideFoam = enhanceOn && (hideTest || (replaceReady && !enhSettings.water.foam));
    if (stageChanged || !enhanceOn || (!hideSea && !hideFoam) || !curPub) {
        restoreWaterFlags(rwRdram);
    } else if (!curPub->water.empty()) {
        std::lock_guard<std::mutex> lock(s_waterPatchMutex);
        for (const RdWaterPiece &wp : curPub->water) {
            if (!waterRecordNameMatches(rdram, wp.piece.record, wp.name)) continue;
            const bool shouldHide = wp.isFoam ? hideFoam : (hideSea && (hideTest || !isSteepWaterPiece(wp.piece))); // FEAT-WATER4c
            if (shouldHide) {
                bool tracked = false;
                for (const WaterTransBackup &wb : s_waterPatched) {
                    if (wb.record == wp.piece.record) {
                        tracked = true;
                        break;
                    }
                }
                if (!tracked) {
                    float curTy = 0.0f;
                    std::memcpy(&curTy, rwRdram + wp.piece.record + 0x84u, sizeof(float));
                    const float origTy = (curTy < -50000.0f) ? (curTy + 100000.0f) : curTy;
                    s_waterPatched.push_back(WaterTransBackup{wp.piece.record, wp.name, origTy});
                }
                std::memcpy(rwRdram + wp.piece.record + 0x84u, &kWaterHiddenTy, sizeof(float));
                if (!wp.isFoam && ps2xReadyLogEnabled()) {
                    static uint64_t s_readySeaOffSeq = 0;
                    const uint64_t rseq = ps2xReadyStageSeq();
                    if (rseq != 0 && rseq != s_readySeaOffSeq) {
                        s_readySeaOffSeq = rseq;
                        ps2xReadyLog(stage.c_str(), "seaoff", "record=0x%x name=%s",
                                     wp.piece.record, wp.name.c_str());
                    }
                }
            } else {
                for (size_t i = 0; i < s_waterPatched.size(); ++i) {
                    if (s_waterPatched[i].record == wp.piece.record) {
                        std::memcpy(rwRdram + wp.piece.record + 0x84u, &s_waterPatched[i].origTy, sizeof(float));
                        s_waterPatched[i] = std::move(s_waterPatched.back());
                        s_waterPatched.pop_back();
                        break;
                    }
                }
            }
        }
    }

    const bool hideClouds = enhanceOn && enhSettings.clouds.on && enhSettings.clouds.hide[0] != '\0'; // FEAT-T9
    if (stageChanged || !hideClouds || !curPub) {
        restoreCloudFlags(rwRdram);
    } else {
        std::lock_guard<std::mutex> lock(s_cloudPatchMutex);
        auto handleCloudRecord = [&](uint32_t rec) {
            char recName[36]{};
            if (!readCloudRecordName(rdram, rec, recName)) return;
            uint8_t flag32 = 0u;
            std::memcpy(&flag32, rdram + rec + 0x32u, sizeof(flag32));
            if (flag32 != 1u) return;
            const bool shouldHide = nameMatchesCloudHideList(recName, enhSettings.clouds.hide);
            if (shouldHide) {
                bool tracked = false;
                for (const CloudTransBackup &cb : s_cloudPatched) {
                    if (cb.record == rec) {
                        tracked = true;
                        break;
                    }
                }
                if (!tracked) {
                    float curTy = 0.0f;
                    std::memcpy(&curTy, rwRdram + rec + 0x84u, sizeof(float));
                    const float origTy = (curTy < -50000.0f) ? (curTy + 100000.0f) : curTy;
                    CloudTransBackup cb{};
                    cb.record = rec;
                    std::memcpy(cb.name, recName, sizeof(cb.name));
                    cb.origTy = origTy;
                    s_cloudPatched.push_back(cb);
                }
                std::memcpy(rwRdram + rec + 0x84u, &kCloudHiddenTy, sizeof(float));
            } else {
                for (size_t i = 0; i < s_cloudPatched.size(); ++i) {
                    if (s_cloudPatched[i].record == rec) {
                        std::memcpy(rwRdram + rec + 0x84u, &s_cloudPatched[i].origTy, sizeof(float));
                        s_cloudPatched[i] = s_cloudPatched.back();
                        s_cloudPatched.pop_back();
                        break;
                    }
                }
            }
        };
        for (const RdSceneryPiece &pc : curPub->pieces) {
            handleCloudRecord(pc.record);
        }
        for (const RdSceneryActor &a : curPub->actors) {
            handleCloudRecord(a.record);
        }
    }

    if (!curPub || !ps2xEnhanceOn()) { // FEAT-SCN8
        clearActorBubbles();
        {
            std::lock_guard<std::mutex> lock(s_namedObjMutex); // FEAT-T4
            s_namedObjects.clear();
            s_pieceIndexMap.clear(); // FEAT-T5
        }
        std::lock_guard<std::mutex> skyLock(s_skyPiecesMutex); // FEAT-T9
        s_skyPieces.clear();
    } else {
        static thread_local std::vector<RdSkyPieceInfo> t_skyPieces; // FEAT-T9
        t_skyPieces.clear();
        auto pushSkyPiece = [&](uint32_t rec) {
            char recName[36]{};
            if (!readCloudRecordName(rdram, rec, recName)) return;
            uint8_t flag32 = 0u;
            std::memcpy(&flag32, rdram + rec + 0x32u, sizeof(flag32));
            if (flag32 != 1u) return;
            float W[4][4]{};
            std::memcpy(W, rdram + rec + 0x50u, sizeof(W));
            if (!std::isfinite(W[3][0]) || !std::isfinite(W[3][1]) || !std::isfinite(W[3][2])) return;
            const bool hidden = (W[3][1] < -50000.0f);
            RdSkyPieceInfo info{};
            std::memcpy(info.name, recName, sizeof(info.name));
            info.pos[0] = W[3][0];
            info.pos[1] = hidden ? (W[3][1] + 100000.0f) : W[3][1];
            info.pos[2] = W[3][2];
            info.visible = !hidden;
            t_skyPieces.push_back(info);
        };
        for (const RdSceneryPiece &pc : curPub->pieces) {
            pushSkyPiece(pc.record);
        }
        for (const RdSceneryActor &a : curPub->actors) {
            pushSkyPiece(a.record);
        }
        {
            std::lock_guard<std::mutex> skyLock(s_skyPiecesMutex);
            s_skyPieces.swap(t_skyPieces);
        }
        static thread_local std::vector<std::array<float, 4>> t_bubbles;
        static thread_local std::vector<RdGrassPusher> t_pushers; // FEAT-GRASSPUSH
        static thread_local std::vector<RdNamedObject> t_namedObjs; // FEAT-T4
        static thread_local std::vector<std::pair<std::string, size_t>> t_pieceMap; // FEAT-T5
        t_bubbles.clear();
        t_pushers.clear(); // FEAT-GRASSPUSH
        t_namedObjs.clear(); // FEAT-T4
        t_pieceMap.clear(); // FEAT-T5
        auto pushNamedRecord = [&](uint32_t rec, const float W[4][4], int pieceIdx) { // FEAT-T4 FEAT-T5
            if (rec > kPs2RamSize || kPs2RamSize - rec < 0x100u || W[3][1] < -50000.0f) return;
            const char *raw = reinterpret_cast<const char *>(rdram + rec);
            RdNamedObject no{};
            size_t len = 0u;
            while (len < 32u && raw[len] != '\0') {
                const unsigned char ch = static_cast<unsigned char>(raw[len]);
                if (ch < 0x20u || ch >= 0x7Fu) { len = 0u; break; }
                no.name[len] = raw[len];
                ++len;
            }
            if (len == 0u) return;
            no.name[len] = '\0';
            std::memcpy(no.matrix, W, sizeof(no.matrix));
            t_namedObjs.push_back(no);
            if (pieceIdx >= 0)
                t_pieceMap.emplace_back(no.name, static_cast<size_t>(pieceIdx));
        };
        for (const RdSceneryActor &a : curPub->actors) {
            if (a.record > kPs2RamSize || kPs2RamSize - a.record < 0x100u) continue;
            float W[4][4]{};
            std::memcpy(W, rdram + a.record + 0x50u, sizeof(W));
            bool ok = std::isfinite(a.localCenter[0]) && std::isfinite(a.localCenter[1]) &&
                      std::isfinite(a.localCenter[2]) && std::isfinite(a.radius);
            for (int r = 0; r < 4 && ok; ++r)
                for (int c = 0; c < 4 && ok; ++c)
                    if (!std::isfinite(W[r][c])) ok = false;
            if (!ok) continue;

            uint8_t flag32 = 1u;
            std::memcpy(&flag32, rdram + a.record + 0x32u, sizeof(flag32));
            if (flag32 == 1u && (W[3][0] != 0.0f || W[3][1] != 0.0f || W[3][2] != 0.0f)) {
                pushNamedRecord(a.record, W, -1);
            }

            const float lx = a.localCenter[0], ly = a.localCenter[1], lz = a.localCenter[2];
            const float wx = W[0][0] * lx + W[1][0] * ly + W[2][0] * lz + W[3][0];
            const float wy = W[0][1] * lx + W[1][1] * ly + W[2][1] * lz + W[3][1];
            const float wz = W[0][2] * lx + W[1][2] * ly + W[2][2] * lz + W[3][2];
            const float wr = a.radius * 2.0f + 5.0f; // FEAT-SCN9
            if (std::isfinite(wx) && std::isfinite(wy) && std::isfinite(wz) && std::isfinite(wr) && wr > 0.0f) {
                t_bubbles.push_back({wx, wy, wz, wr});
            }

            if (t_pushers.size() < 64u && (W[3][0] != 0.0f || W[3][1] != 0.0f || W[3][2] != 0.0f)) { // FEAT-GRASSPUSH
                const char *recName = reinterpret_cast<const char *>(rdram + a.record);
                const bool isPl = (recName[0] == 'p' && recName[1] == 'l' && recName[2] == '_');
                const bool isApe = (recName[0] == 'a' && recName[1] == 'p' && recName[2] == 'e' && recName[3] == '_');
                const bool isZak = (recName[0] == 'z' && recName[1] == 'a' && recName[2] == 'k' && recName[3] == '_');
                if (isPl || isApe || isZak) {
                    t_pushers.push_back(RdGrassPusher{W[3][0], W[3][1], W[3][2], a.radius, isPl});
                }
            }
        }
        for (size_t pi = 0; pi < curPub->pieces.size(); ++pi) { // FEAT-T4 FEAT-T5: active rigid scenery/object records
            const RdSceneryPiece &pc = curPub->pieces[pi];
            if (pc.record > kPs2RamSize || kPs2RamSize - pc.record < 0x100u) continue;
            uint8_t flag32 = 0u;
            std::memcpy(&flag32, rdram + pc.record + 0x32u, sizeof(flag32));
            if (flag32 != 1u) continue;
            float W[4][4]{};
            std::memcpy(W, rdram + pc.record + 0x50u, sizeof(W));
            bool ok = true;
            for (int r = 0; r < 4 && ok; ++r)
                for (int c = 0; c < 4 && ok; ++c)
                    if (!std::isfinite(W[r][c])) ok = false;
            if (ok)
                pushNamedRecord(pc.record, W, static_cast<int>(pi));
        }
        {
            std::lock_guard<std::mutex> lock(s_bubbleMutex);
            s_actorBubbles.swap(t_bubbles);
            s_grassPushers.swap(t_pushers); // FEAT-GRASSPUSH
        }
        {
            std::lock_guard<std::mutex> lock(s_namedObjMutex); // FEAT-T4 FEAT-T5
            s_namedObjects.swap(t_namedObjs);
            s_pieceIndexMap.swap(t_pieceMap);
        }
    }

    if (!ps2xEnhanceOn()) return;

    std::lock_guard<std::mutex> lock(s_ctrlMutex);
    if (!s_started && !s_stop) {
        s_started = true;
        s_worker = std::thread(workerLoop);
    }
}

std::shared_ptr<const RdScenery> ps2xSceneryCurrent(uint64_t &generation) {
    std::lock_guard<std::mutex> lock(s_pubMutex);
    generation = s_generation;
    return s_published;
}

void ps2xSceneryShutdown() {
    restoreWaterFlags(const_cast<uint8_t *>(s_rdram.load(std::memory_order_acquire))); // FEAT-WATER1
    std::thread toJoin;
    {
        std::lock_guard<std::mutex> lock(s_ctrlMutex);
        s_stop = true;
        s_rdram.store(nullptr, std::memory_order_release);
        s_cv.notify_all();
        if (s_worker.joinable()) {
            toJoin = std::move(s_worker);
        }
        s_started = false;
    }
    if (toJoin.joinable()) {
        toJoin.join();
    }
    dropPublished();
}

bool ps2xSceneryIsShadowModel(uint32_t model) { // FEAT-SCN5
    if (model == 0u) return false;
    const size_t n = s_shadowModelCount.load(std::memory_order_acquire);
    for (size_t i = 0; i < n; ++i) {
        if (s_shadowModels[i].load(std::memory_order_relaxed) == model) {
            return true;
        }
    }
    return false;
}

bool ps2xSceneryKeepGameShadows() { // FEAT-SCN5
    return s_keepGameShadows.load(std::memory_order_relaxed);
}

void ps2xScenerySetKeepGameShadows(bool keep) { // FEAT-SCN5
    s_keepGameShadows.store(keep, std::memory_order_relaxed);
}

void ps2xScenerySetCasters(const RdCasterRange *ranges, size_t count, bool noFlag, bool noCam) { // FEAT-SCN7 FIX-SCN14
    uint32_t totalTris = 0;
    {
        std::lock_guard<std::mutex> lock(s_casterMutex);
        if (ranges && count > 0) {
            s_casters.assign(ranges, ranges + count);
            for (const RdCasterRange &r : s_casters) {
                totalTris += r.count / 3u;
            }
        } else {
            s_casters.clear();
        }
    }
    if (ps2xEnhanceOn()) {
        size_t bubbleCount = 0; // FIX-SCN12
        {
            std::lock_guard<std::mutex> lock(s_bubbleMutex);
            bubbleCount = s_actorBubbles.size();
        }
        if (count == 0 && bubbleCount > 0) { // FIX-SCN12 FIX-SCN14
            std::lock_guard<std::mutex> lock(s_filterMutex);
            s_emptyFrames++;
            if (noFlag) s_noFlagFrames++;
            if (noCam) s_noCamFrames++;
        }
        static std::atomic<int64_t> s_lastCasterLogMs{0};
        const int64_t nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                  std::chrono::steady_clock::now().time_since_epoch())
                                  .count();
        int64_t prevMs = s_lastCasterLogMs.load(std::memory_order_relaxed);
        if (nowMs - prevMs >= 1000 && s_lastCasterLogMs.compare_exchange_strong(prevMs, nowMs)) {
            uint32_t rej = 0u, empty = 0u, nf = 0u, nc = 0u, held = 0u, inv = 0u; // FIX-SCN14
            double ms = 0.0; // FEAT-SCN9
            {
                std::lock_guard<std::mutex> lock(s_filterMutex);
                rej = s_filterRejected;
                empty = s_emptyFrames;
                nf = s_noFlagFrames;
                nc = s_noCamFrames;
                held = s_heldFrames;
                inv = s_invCount;
                ms = s_filterMs;
                s_filterRejected = 0u;
                s_emptyFrames = 0u;
                s_noFlagFrames = 0u;
                s_noCamFrames = 0u;
                s_heldFrames = 0u;
                s_invCount = 0u;
                s_filterMs = 0.0;
            }
            ps2xSafeLog("[caster] batches=%u tris=%u bubbles=%zu rejected=%u empty=%u noflag=%u nocam=%u held=%u inv=%u ms=%.2f\n",
                        static_cast<unsigned>(count), totalTris, bubbleCount, rej, empty, nf, nc, held, inv, ms); // FIX-SCN14
        }
    }
}

void ps2xSceneryGetCasters(std::vector<RdCasterRange> &out) { // FEAT-SCN7
    std::lock_guard<std::mutex> lock(s_casterMutex);
    out = s_casters;
}

size_t ps2xSceneryActorBubbles(float (*xyzr)[4], size_t max) { // FEAT-SCN8
    std::lock_guard<std::mutex> lock(s_bubbleMutex);
    const size_t n = std::min(max, s_actorBubbles.size());
    if (xyzr && n > 0) {
        for (size_t i = 0; i < n; ++i) {
            xyzr[i][0] = s_actorBubbles[i][0];
            xyzr[i][1] = s_actorBubbles[i][1];
            xyzr[i][2] = s_actorBubbles[i][2];
            xyzr[i][3] = s_actorBubbles[i][3];
        }
    }
    return n;
}

size_t ps2xSceneryGrassPushers(RdGrassPusher *out, size_t max) { // FEAT-GRASSPUSH
    std::lock_guard<std::mutex> lock(s_bubbleMutex);
    const size_t n = std::min(max, s_grassPushers.size());
    if (out && n > 0) {
        for (size_t i = 0; i < n; ++i) {
            out[i] = s_grassPushers[i];
        }
    }
    return n;
}

size_t ps2xSceneryNamedObjects(RdNamedObject *out, size_t max) { // FEAT-T4
    if (!out || max == 0) return 0;
    std::lock_guard<std::mutex> lock(s_namedObjMutex);
    const size_t n = std::min(max, s_namedObjects.size());
    if (n > 0) {
        std::memcpy(out, s_namedObjects.data(), n * sizeof(RdNamedObject));
    }
    return n;
}

bool ps2xSceneryFindPieceIndex(const std::string &name, size_t &outPieceIdx) { // FEAT-T5
    if (name.empty()) return false;
    std::lock_guard<std::mutex> lock(s_namedObjMutex);
    for (const auto &kv : s_pieceIndexMap) {
        if (kv.first == name) {
            outPieceIdx = kv.second;
            return true;
        }
    }
    return false;
}

bool ps2xSceneryGroundY(float x, float z, float refY, float &outY) { // FEAT-T5
    uint64_t gen = 0;
    const std::shared_ptr<const RdScenery> scn = ps2xSceneryCurrent(gen);
    if (!scn) return false;
    const float rayY0 = refY + 500.0f;
    float bestT = 1e30f;
    for (const RdSceneryPiece &pc : scn->pieces) {
        const size_t nv = pc.positions.size() / 3u;
        for (size_t ii = 0; ii + 2u < pc.indices.size(); ii += 3u) {
            const uint32_t i0 = pc.indices[ii], i1 = pc.indices[ii + 1u], i2 = pc.indices[ii + 2u];
            if (i0 >= nv || i1 >= nv || i2 >= nv) continue;
            const float *v0 = &pc.positions[i0 * 3u];
            const float *v1 = &pc.positions[i1 * 3u];
            const float *v2 = &pc.positions[i2 * 3u];
            if (x < std::min({v0[0], v1[0], v2[0]}) || x > std::max({v0[0], v1[0], v2[0]})) continue;
            if (z < std::min({v0[2], v1[2], v2[2]}) || z > std::max({v0[2], v1[2], v2[2]})) continue;
            const float e1[3] = {v1[0] - v0[0], v1[1] - v0[1], v1[2] - v0[2]};
            const float e2[3] = {v2[0] - v0[0], v2[1] - v0[1], v2[2] - v0[2]};
            const float det = -e1[0] * e2[2] + e1[2] * e2[0];
            if (std::fabs(det) < 1e-7f) continue;
            const float invDet = 1.0f / det;
            const float tvec[3] = {x - v0[0], rayY0 - v0[1], z - v0[2]};
            const float bu = (-tvec[0] * e2[2] + tvec[2] * e2[0]) * invDet;
            if (bu < 0.0f || bu > 1.0f) continue;
            const float qvec[3] = {tvec[1] * e1[2] - tvec[2] * e1[1], tvec[2] * e1[0] - tvec[0] * e1[2], tvec[0] * e1[1] - tvec[1] * e1[0]};
            const float bv = (-qvec[1]) * invDet;
            if (bv < 0.0f || bu + bv > 1.0f) continue;
            const float t = (e2[0] * qvec[0] + e2[1] * qvec[1] + e2[2] * qvec[2]) * invDet;
            if (t > 0.0f && t < bestT) bestT = t;
        }
    }
    if (bestT < 1e29f) {
        outY = rayY0 - bestT;
        return true;
    }
    return false;
}

void ps2xSceneryNoteFilter(uint32_t rejected, double ms, uint32_t invCount) { // FEAT-SCN9 FIX-SCN14
    std::lock_guard<std::mutex> lock(s_filterMutex);
    s_filterRejected += rejected;
    s_filterMs += ms;
    s_invCount += invCount;
}

void ps2xSceneryNoteCharHeld() { // FIX-SCN14
    std::lock_guard<std::mutex> lock(s_filterMutex);
    s_heldFrames++;
}

bool RdScenerySpatialHash::containsNear(float x, float y, float z) const { // FEAT-SCN10 FIX-SCN12
    if (head.empty()) return false;
    const int32_t x0 = static_cast<int32_t>(std::floor((x - kMatchDist) / kCellSize));
    const int32_t x1 = static_cast<int32_t>(std::floor((x + kMatchDist) / kCellSize));
    const int32_t y0 = static_cast<int32_t>(std::floor((y - kMatchDist) / kCellSize));
    const int32_t y1 = static_cast<int32_t>(std::floor((y + kMatchDist) / kCellSize));
    const int32_t z0 = static_cast<int32_t>(std::floor((z - kMatchDist) / kCellSize));
    const int32_t z1 = static_cast<int32_t>(std::floor((z + kMatchDist) / kCellSize));
    for (int32_t ix = x0; ix <= x1; ++ix) {
        for (int32_t iy = y0; iy <= y1; ++iy) {
            for (int32_t iz = z0; iz <= z1; ++iz) {
                const auto it = head.find(packSpatialCell(ix, iy, iz));
                if (it == head.end()) continue;
                int32_t cur = it->second;
                while (cur >= 0) {
                    const size_t base = static_cast<size_t>(cur) * 3u;
                    const float vx = coords[base + 0u] - x;
                    const float vy = coords[base + 1u] - y;
                    const float vz = coords[base + 2u] - z;
                    if (vx * vx + vy * vy + vz * vz <= kMatchDistSq) {
                        return true;
                    }
                    cur = next[static_cast<size_t>(cur)];
                }
            }
        }
    }
    return false;
}

std::shared_ptr<const RdScenerySpatialHash> ps2xScenerySpatialHash() { // FEAT-SCN10
    std::lock_guard<std::mutex> lock(s_pubMutex);
    return s_spatialHash;
}

bool ps2xSceneryCharShadows() { // FEAT-SCN10
    return s_charShadows.load(std::memory_order_relaxed);
}

void ps2xScenerySetCharShadows(bool on) { // FEAT-SCN10
    s_charShadows.store(on, std::memory_order_relaxed);
}

float ps2xSceneryShadowBias() { // FIX-SCN11
    return s_shadowBias.load(std::memory_order_relaxed);
}

void ps2xScenerySetShadowBias(float bias) { // FIX-SCN11
    if (std::isfinite(bias))
        s_shadowBias.store(std::clamp(bias, 0.25f, 6.0f), std::memory_order_relaxed);
}

void ps2xSceneryRegisterCamera(uint32_t camHash, const float worldFromClip[16]) { // FIX-SCN12 FIX-SCN14
    if (!worldFromClip) return;
    std::lock_guard<std::mutex> lock(s_camRingMutex);
    for (size_t i = 0; i < kCamRingSize; ++i) {
        if (s_invCamRing[i].valid && s_invCamRing[i].hash == camHash) {
            std::memcpy(s_invCamRing[i].mat, worldFromClip, 64u);
            return;
        }
    }
    CamRingEntry &e = s_invCamRing[s_invCamRingNext % kCamRingSize];
    e.hash = camHash;
    std::memcpy(e.mat, worldFromClip, 64u);
    e.valid = true;
    s_invCamRingNext++;
}

bool ps2xSceneryLookupCamera(uint32_t camHash, float outWorldFromClip[16]) { // FIX-SCN12 FIX-SCN14
    if (!outWorldFromClip) return false;
    std::lock_guard<std::mutex> lock(s_camRingMutex);
    for (size_t i = 0; i < kCamRingSize; ++i) {
        if (s_invCamRing[i].valid && s_invCamRing[i].hash == camHash) {
            std::memcpy(outWorldFromClip, s_invCamRing[i].mat, 64u);
            return true;
        }
    }
    return false;
}

void ps2xSceneryRegisterLeanCamera(uint32_t camHash, const float camera[16]) { // FIX-SCN13 FIX-SCN14
    if (!camera) return;
    std::lock_guard<std::mutex> lock(s_camRingMutex);
    for (size_t i = 0; i < kCamRingSize; ++i) {
        if (s_leanCamRing[i].valid && s_leanCamRing[i].hash == camHash) {
            std::memcpy(s_leanCamRing[i].mat, camera, 64u);
            return;
        }
    }
    CamRingEntry &e = s_leanCamRing[s_leanCamRingNext % kCamRingSize];
    e.hash = camHash;
    std::memcpy(e.mat, camera, 64u);
    e.valid = true;
    s_leanCamRingNext++;
}

bool ps2xSceneryLookupLeanCamera(uint32_t camHash, float outCamera[16]) { // FIX-SCN13 FIX-SCN14
    if (!outCamera) return false;
    std::lock_guard<std::mutex> lock(s_camRingMutex);
    for (size_t i = 0; i < kCamRingSize; ++i) {
        if (s_leanCamRing[i].valid && s_leanCamRing[i].hash == camHash) {
            std::memcpy(outCamera, s_leanCamRing[i].mat, 64u);
            return true;
        }
    }
    return false;
}

void ps2xSceneryNoteCamFix(bool mismatched, bool unknown) { // FIX-SCN13
    static std::mutex s_cfMutex;
    static uint32_t s_frames = 0u;
    static uint32_t s_mismatched = 0u;
    static uint32_t s_unknown = 0u;
    static std::atomic<int64_t> s_lastLogMs{0};

    std::lock_guard<std::mutex> lock(s_cfMutex);
    s_frames++;
    if (mismatched) s_mismatched++;
    if (unknown) s_unknown++;

    const int64_t nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                              std::chrono::steady_clock::now().time_since_epoch())
                              .count();
    int64_t prevMs = s_lastLogMs.load(std::memory_order_relaxed);
    if (nowMs - prevMs >= 1000 && s_lastLogMs.compare_exchange_strong(prevMs, nowMs)) {
        ps2xSafeLog("[camfix] frames=%u mismatched=%u unknown=%u\n", s_frames, s_mismatched, s_unknown);
        s_frames = 0u;
        s_mismatched = 0u;
        s_unknown = 0u;
    }
} // FIX-SCN17

namespace { // FIX-SCN19
std::mutex s_flashMutex;
RdFlashInputs s_flashInputs{};
} // namespace

void ps2xScenerySetFlashInputs(uint32_t totalCasterTris, uint32_t largestCasterTris, float largestCasterBbox,
                               uint32_t distinctCams, uint64_t camTop1Sum, uint64_t camTop2Sum) { // FIX-SCN19
    float maxRad = 0.0f;
    {
        std::lock_guard<std::mutex> lock(s_bubbleMutex);
        for (const auto &b : s_actorBubbles)
            if (b[3] > maxRad) maxRad = b[3];
    }
    std::lock_guard<std::mutex> lock(s_flashMutex);
    s_flashInputs.totalCasterTris = totalCasterTris;
    s_flashInputs.largestCasterTris = largestCasterTris;
    s_flashInputs.largestCasterBbox = largestCasterBbox;
    s_flashInputs.maxBubbleRadius = maxRad;
    s_flashInputs.distinctCams = distinctCams;
    s_flashInputs.camTop1Sum = camTop1Sum;
    s_flashInputs.camTop2Sum = camTop2Sum;
}

RdFlashInputs ps2xSceneryGetFlashInputs() { // FIX-SCN19
    std::lock_guard<std::mutex> lock(s_flashMutex);
    return s_flashInputs;
}

namespace { // FIX-SCN22
std::atomic<bool> s_shadowHistory = []() {
    const char *e = std::getenv("PS2X_ENH_SHADOW_HISTORY");
    return !(e && e[0] == '0');
}();
} // namespace

bool ps2xSceneryShadowHistory() { // FIX-SCN22
    return s_shadowHistory.load(std::memory_order_relaxed);
}

void ps2xScenerySetShadowHistory(bool on) { // FIX-SCN22
    s_shadowHistory.store(on, std::memory_order_relaxed);
}

size_t ps2xScenerySkyPieces(RdSkyPieceInfo *out, size_t max) { // FEAT-T9
    std::lock_guard<std::mutex> lock(s_skyPiecesMutex);
    if (!out || max == 0u) return s_skyPieces.size();
    const size_t n = std::min(max, s_skyPieces.size());
    for (size_t i = 0u; i < n; ++i) {
        out[i] = s_skyPieces[i];
    }
    return n;
}

bool ps2xRdSceneryStageName(char *out, size_t cap) // PROBE-T93
{
    if (!out || cap == 0u)
        return false;
    std::lock_guard<std::mutex> lock(s_pubMutex);
    if (s_publishedStage.empty())
    {
        out[0] = '\0';
        return false;
    }
    const size_t n = std::min(cap - 1u, s_publishedStage.size());
    std::memcpy(out, s_publishedStage.data(), n);
    out[n] = '\0';
    return true;
}

namespace { // FEAT-T104: level-start hold state
struct LevelHoldState {
    std::atomic<bool> armed{false}; // FEAT-T108
    std::atomic<bool> active{false};
    std::atomic<bool> shutdown{false};
    std::atomic<bool> hasPendingDecode{false};
    std::atomic<bool> fading{false};
    std::atomic<uint64_t> captureSeq{0}; // FEAT-T108
    std::mutex timeMutex;
    std::chrono::steady_clock::time_point armTp{}; // FEAT-T108
    bool hasArmTp = false; // FEAT-T108
    std::chrono::steady_clock::time_point beginTp{};
    std::chrono::steady_clock::time_point endTp{};

    uint64_t trackedStageSeq = 0;
    std::string trackedStage;
    bool triggeredForStage = false;
    bool levelStartReached = false;
    bool hasPrevGuestFrame = false;
    std::chrono::steady_clock::time_point prevGuestFrameTp{};
    uint32_t consecFast = 0;
};
LevelHoldState s_levelHold;

void releaseHold(const char *reason, const std::string &missing) {
    s_levelHold.armed.store(false, std::memory_order_release); // FEAT-T108
    if (!s_levelHold.active.exchange(false, std::memory_order_acq_rel))
        return;
    const auto now = std::chrono::steady_clock::now();
    double elapsedMs = 0.0;
    {
        std::lock_guard<std::mutex> lk(s_levelHold.timeMutex);
        elapsedMs = std::chrono::duration<double, std::milli>(now - s_levelHold.beginTp).count();
        s_levelHold.endTp = now;
    }
    s_levelHold.fading.store(true, std::memory_order_release);
    ps2xSafeLog("[hold] end ms=%.1f reason=%s missing=%s\n",
                elapsedMs, reason, missing.empty() ? "none" : missing.c_str());
}
} // namespace

uint64_t ps2xLevelHoldCaptureSeq() { // FEAT-T108
    return s_levelHold.captureSeq.load(std::memory_order_acquire);
}

void ps2xLevelHoldNotePendingDecode() {
    s_levelHold.hasPendingDecode.store(true, std::memory_order_release);
}

void ps2xLevelHoldOnNameChanged() {
    s_levelHold.hasPendingDecode.store(false, std::memory_order_release);
}

bool ps2xLevelHoldActive() {
    return s_levelHold.active.load(std::memory_order_acquire) &&
           !s_levelHold.shutdown.load(std::memory_order_acquire);
}

float ps2xLevelHoldOverlayAlpha() {
    if (s_levelHold.shutdown.load(std::memory_order_acquire))
        return 0.0f;
    if (s_levelHold.armed.load(std::memory_order_acquire) ||
        s_levelHold.active.load(std::memory_order_acquire))
        return 1.0f;
    if (!s_levelHold.fading.load(std::memory_order_acquire))
        return 0.0f;
    std::chrono::steady_clock::time_point endTp;
    {
        std::lock_guard<std::mutex> lk(s_levelHold.timeMutex);
        endTp = s_levelHold.endTp;
    }
    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - endTp).count();
    constexpr double kFadeSec = 0.2;
    if (sec < 0.0)
        return 1.0f;
    if (sec >= kFadeSec) {
        s_levelHold.fading.store(false, std::memory_order_release);
        return 0.0f;
    }
    return static_cast<float>(1.0 - sec / kFadeSec);
}

void ps2xLevelHoldShutdown() {
    s_levelHold.shutdown.store(true, std::memory_order_release);
    s_levelHold.armed.store(false, std::memory_order_release);
    s_levelHold.fading.store(false, std::memory_order_release);
    releaseHold("timeout", "shutdown");
}

void ps2xLevelHoldTick(bool hasNewGuestFrame, bool enhanceOn) {
    static const bool s_holdEnabled = []() {
        const char *e = std::getenv("PS2X_LEVEL_HOLD");
        return !(e && e[0] == '0');
    }();
    if (!s_holdEnabled || s_levelHold.shutdown.load(std::memory_order_acquire)) {
        s_levelHold.armed.store(false, std::memory_order_release);
        s_levelHold.fading.store(false, std::memory_order_release);
        releaseHold("timeout", "disabled");
        return;
    }

    std::string stage;
    std::shared_ptr<const RdScenery> curPub;
    uint64_t curPubGen = 0;
    {
        std::lock_guard<std::mutex> lock(s_pubMutex);
        stage = s_liveStage;
        curPub = s_published;
        curPubGen = s_generation;
    }
    const uint64_t stageSeq = s_stageSeq.load(std::memory_order_acquire);

    if (stageSeq != s_levelHold.trackedStageSeq) {
        s_levelHold.armed.store(false, std::memory_order_release);
        s_levelHold.fading.store(false, std::memory_order_release);
        releaseHold("timeout", "stage_change");
        s_levelHold.trackedStageSeq = stageSeq;
        s_levelHold.trackedStage = stage;
        s_levelHold.triggeredForStage = false;
        s_levelHold.levelStartReached = false;
        s_levelHold.hasPrevGuestFrame = false;
        s_levelHold.consecFast = 0;
        std::lock_guard<std::mutex> lk(s_levelHold.timeMutex);
        s_levelHold.hasArmTp = false;
    }

    const bool eligible = enhanceOn && (stage.rfind("/stage/", 0) == 0);
    if (!eligible) {
        s_levelHold.armed.store(false, std::memory_order_release);
        s_levelHold.fading.store(false, std::memory_order_release);
        releaseHold("timeout", "ineligible");
        return;
    }

    double armElapsedMs = 0.0;
    {
        std::lock_guard<std::mutex> lk(s_levelHold.timeMutex);
        if (s_levelHold.hasArmTp)
            armElapsedMs = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - s_levelHold.armTp).count();
    }

    if (!s_levelHold.active.load(std::memory_order_acquire)) {
        if (s_levelHold.triggeredForStage) {
            s_levelHold.armed.store(false, std::memory_order_release);
            return;
        }

        if (!s_levelHold.armed.load(std::memory_order_acquire)) {
            {
                std::lock_guard<std::mutex> lk(s_levelHold.timeMutex);
                s_levelHold.armTp = std::chrono::steady_clock::now();
                s_levelHold.hasArmTp = true;
            }
            s_levelHold.fading.store(false, std::memory_order_release);
            s_levelHold.captureSeq.fetch_add(1u, std::memory_order_acq_rel);
            s_levelHold.armed.store(true, std::memory_order_release);
            armElapsedMs = 0.0;
            ps2xSafeLog("[hold] arm stage=%s\n", stage.c_str());
        }

        if (armElapsedMs >= 20000.0) {
            s_levelHold.armed.store(false, std::memory_order_release);
            s_levelHold.fading.store(false, std::memory_order_release);
            s_levelHold.triggeredForStage = true;
            ps2xSafeLog("[hold] end ms=%.1f reason=arm_timeout missing=none\n", armElapsedMs);
            return;
        }

        if (hasNewGuestFrame) {
            const auto now = std::chrono::steady_clock::now();
            if (s_levelHold.hasPrevGuestFrame) {
                const double dtMs = std::chrono::duration<double, std::milli>(now - s_levelHold.prevGuestFrameTp).count();
                if (dtMs < 100.0)
                    ++s_levelHold.consecFast;
                else
                    s_levelHold.consecFast = 0;
                if (s_levelHold.consecFast >= 2u)
                    s_levelHold.levelStartReached = true;
            }
            s_levelHold.prevGuestFrameTp = now;
            s_levelHold.hasPrevGuestFrame = true;
        }

        if (s_levelHold.levelStartReached) {
            s_levelHold.triggeredForStage = true;
            s_levelHold.armed.store(false, std::memory_order_release);
            {
                std::lock_guard<std::mutex> lk(s_levelHold.timeMutex);
                s_levelHold.beginTp = std::chrono::steady_clock::now();
            }
            s_levelHold.fading.store(false, std::memory_order_release);
            s_levelHold.active.store(true, std::memory_order_release);
            s_cv.notify_one();
            ps2xSafeLog("[hold] begin stage=%s\n", stage.c_str());
        }
        return;
    }

    if (armElapsedMs >= 20000.0) {
        releaseHold("timeout", "arm20s");
        return;
    }

    double elapsedMs = 0.0;
    {
        std::lock_guard<std::mutex> lk(s_levelHold.timeMutex);
        elapsedMs = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - s_levelHold.beginTp).count();
    }

    if (!curPub || curPubGen == 0u) {
        s_cv.notify_one();
        if (elapsedMs >= 1500.0)
            releaseHold("noscenery", "scenery");
        return;
    }

    const bool hasPieces = !curPub->pieces.empty();
    const bool hasWater = !curPub->water.empty();
    if (!hasPieces && !hasWater) {
        releaseHold("noscenery", "none");
        return;
    }

    const RdEnhanceSettings settings = ps2xEnhanceSettings();
    bool scnGpu = false, shadows = false, water = false, bounce = false, hasSun = false;
    ps2xLevelHoldQueryReady(curPubGen, stage.c_str(), scnGpu, shadows, water, bounce, hasSun);

    const bool needScnGpu = hasPieces;
    const bool needShadows = hasPieces && ((settings.shadows.on && settings.shadows.strength > 0.0f) || settings.fogv.on) && hasSun;
    const bool needWater = hasWater && settings.water.on;
    const bool needBounce = hasPieces && settings.bounce.on;

    std::string missing;
    auto addMissing = [&](const char *name) {
        if (!missing.empty())
            missing += ',';
        missing += name;
    };
    if (needScnGpu && !scnGpu) addMissing("scenery_gpu");
    if (needShadows && !shadows) addMissing("shadows");
    if (needWater && !water) addMissing("water");
    if (needBounce && !bounce) addMissing("bounce");

    if (missing.empty())
        releaseHold("ready", "none");
    else if (elapsedMs >= 5000.0) {
        uint64_t holdAppliedGen = 0;
        bool hasSeabedView = false;
        ps2xLevelHoldQueryWaterDiag(holdAppliedGen, hasSeabedView);
        ps2xSafeLog("[hold] timeout_diag scnGen=%llu holdAppliedGen=%llu seabedView=%d\n",
                    static_cast<unsigned long long>(curPubGen),
                    static_cast<unsigned long long>(holdAppliedGen),
                    hasSeabedView ? 1 : 0);
        releaseHold("timeout", missing);
    }
}
