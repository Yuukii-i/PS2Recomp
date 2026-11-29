// FEAT-SCN1
#include "rd_scenery.h"
#include "rd_enhance.h"

#include <algorithm> // FEAT-SCN5
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib> // FEAT-SCN5
#include <cstring>
#include <mutex>
#include <string>
#include <thread>

extern void ps2xSafeLog(const char *fmt, ...);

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

void dropPublishedLocked() {
    clearShadowModels(); // FEAT-SCN5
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

    for (;;) {
        {
            std::unique_lock<std::mutex> lock(s_ctrlMutex);
            s_cv.wait_for(lock, std::chrono::milliseconds(1000), [] { return s_stop; });
            if (s_stop) break;
        }

        const uint8_t *rdram = s_rdram.load(std::memory_order_acquire);
        if (!rdram || !ps2xEnhanceOn()) {
            hasPending = false;
            publishedLayoutHash = 0;
            publishedMatrixHash = 0;
            dropPublished();
            continue;
        }

        const uint64_t seqBefore = s_stageSeq.load(std::memory_order_acquire); // FEAT-SCN2
        const std::string stage = readStageName(rdram);
        if (stage != lastStage) {
            lastStage = stage;
            hasPending = false;
            publishedLayoutHash = 0;
            publishedMatrixHash = 0;
            dropPublished();
        }

        if (stage.rfind("/stage/", 0) != 0) {
            hasPending = false;
            publishedLayoutHash = 0;
            publishedMatrixHash = 0;
            dropPublished();
            continue;
        }

        auto decoded = std::make_shared<RdScenery>();
        const auto t0 = std::chrono::steady_clock::now();
        const bool ok = rdSceneryDecode(rdram, kPs2RamSize, *decoded);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();

        if (s_stageSeq.load(std::memory_order_acquire) != seqBefore || readStageName(rdram) != stage) { // FEAT-SCN2
            hasPending = false;
            publishedLayoutHash = 0;
            publishedMatrixHash = 0;
            continue;
        }

        if (!ok) {
            hasPending = false;
            continue;
        }

        if (!hasPending || decoded->layoutHash != pendingLayoutHash) {
            hasPending = true;
            pendingLayoutHash = decoded->layoutHash;
            continue;
        }

        const bool layoutChanged = (decoded->layoutHash != publishedLayoutHash);
        const bool matrixChanged = (decoded->matrixHash != publishedMatrixHash);
        {
            std::lock_guard<std::mutex> lock(s_pubMutex);
            if (s_stageSeq.load(std::memory_order_acquire) != seqBefore || stage != s_liveStage) { // FEAT-SCN2
                hasPending = false;
                publishedLayoutHash = 0;
                publishedMatrixHash = 0;
                continue;
            }
            const bool needPublish = (!s_published || layoutChanged || matrixChanged);
            if (needPublish) {
                const bool isNewLayout = (!s_published || layoutChanged);
                s_published = decoded;
                s_publishedStage = stage;
                s_generation++;
                publishedLayoutHash = decoded->layoutHash;
                publishedMatrixHash = decoded->matrixHash;
                publishShadowModels(decoded->shadowModels); // FEAT-SCN5
                if (isNewLayout) {
                    ps2xSafeLog("[scenery] stage=%s pieces=%zu triangles=%zu ms=%.1f\n",
                                stage.c_str(), decoded->pieces.size(), decoded->triangleCount(), ms);
                    ps2xSafeLog("[scenery] overlays=%zu\n", decoded->shadowModels.size()); // FEAT-SCN5
                }
            }
        }
    }
}

} // namespace

void ps2xSceneryTick(const uint8_t *rdram) {
    if (!rdram) return;
    s_rdram.store(rdram, std::memory_order_release);

    const std::string stage = readStageName(rdram); // FEAT-SCN2
    {
        std::lock_guard<std::mutex> lock(s_pubMutex);
        if (stage != s_liveStage) {
            s_liveStage = stage;
            s_stageSeq.fetch_add(1u, std::memory_order_release);
        }
        if (s_published && stage != s_publishedStage) {
            dropPublishedLocked();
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
