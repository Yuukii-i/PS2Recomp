#include "runtime/gs/ps2_gif_arbiter.h"
#include "probe_ae.h"
#include "probe_ae.h"
#include "probe_ae.h"
#include <algorithm>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>
extern bool g_ps2Ft2On; extern "C" void ps2_ft2_ev(uint32_t type, uint64_t arg); // PROBE-FT2
#include <atomic>
#include <cstdio>
#include "ThreadNaming.h" // PERF-MB
#include <intrin.h>
extern void ps2xSafeLog(const char *fmt, ...);
extern "C" void ps2x_sched_apply(int flags); // PERF-LU: probe_prof.cpp
extern std::atomic<uint64_t> g_waitTicks[8]; // PROBE-KF, defined in ps2_memory.cpp
extern std::atomic<uint64_t> g_stallTicks[8]; // PROBE-STALL1
extern bool g_gwOn; extern "C" int ps2_gw_sw(int cat); extern "C" void ps2_gw_mark(); extern "C" void ps2_gw_tick(); // PROBE-GW, defined in gs_frontend.cpp

// PERF-GK: optional asynchronous GS (PS2X_GS_ASYNC=1). drain() hands the sorted packets to a worker thread that runs the
// process function (GS rasterization) so the EE/VU1 thread no longer pays for drawing. File-static state only (no header change).
namespace
{
struct GsAsyncCb // FIX-STUDIO3
{ // FIX-STUDIO3
    uint64_t ticket = 0; // FIX-STUDIO3
    void (*fn)(void *) = nullptr; // FIX-STUDIO3
    void *user = nullptr; // FIX-STUDIO3
}; // FIX-STUDIO3

struct GsAsyncState
{
    std::mutex m;
    std::condition_variable cvWork;
    std::condition_variable cvIdle;
    // PERF-GN: wake-ups (NtAlertThreadByThreadId, ~5% of the GS thread) only when somebody can be waiting; both counters are guarded by `m`
    uint32_t idleWaiters = 0;
    uint32_t ticketWaiters = 0; // PERF-GH: waiters that need a wake-up after every packet (present thread waiting for its ticket)
    bool workerWaiting = false;
    std::deque<std::vector<uint8_t>> q;
    size_t queuedBytes = 0;
    uint64_t enqueuedPkts = 0;  // PERF-JF: packets handed to the worker / finished by it (ordering ticket for the async present latch)
    uint64_t processedPkts = 0;
    bool busy = false;
    bool started = false;
    std::function<void(const uint8_t *, uint32_t)> fn;
    std::deque<GsAsyncCb> cbs; // FIX-STUDIO3
    uint32_t runningCbs = 0;   // FIX-STUDIO3
    std::atomic<bool> hasPendingCbs{false}; // FIX-STUDIO3
};

// PERF-GQ: the GS thread is only ~70% busy but the 8 MB queue filled during texture-upload bursts and blocked the VIF1/VU1 worker (and through the VIF1
// fence the EE) for ~25% of the time (gs_backpressure in the [wait] line). The queue is FIFO either way, so a deeper one changes no ordering.
const size_t kGsAsyncMaxBytes = []() {
    const char *e = std::getenv("PS2X_GS_QUEUE_MB");
    const unsigned long mb = e ? std::strtoul(e, nullptr, 10) : 8ul;
    return static_cast<size_t>(mb == 0ul ? 8ul : mb) * 1024u * 1024u;
}();

// PERF-GP: recycled packet buffers (the per-XGKICK vector allocation + free was ~1.7% of the VU1 worker)
struct PacketPool // leaked on purpose like GsAsyncState: the detached GS worker may outlive static destruction
{
    std::mutex m;
    std::vector<std::vector<uint8_t>> b[22]; // PERF-CT: power-of-two capacity buckets (256 B .. 1 MB); the VIF1 worker holds thousands of packets per frame
    size_t bytes = 0;
};
PacketPool &packetPool()
{
    static PacketPool *p = new PacketPool();
    return *p;
}
inline int packetBucket(size_t n) // smallest b >= 8 with 2^b >= n
{
    int b = 8;
    while ((static_cast<size_t>(1) << b) < n)
        ++b;
    return b;
}
std::vector<uint8_t> takePacketBuf(size_t need)
{
    const int b = packetBucket(need);
    if (b > 20)
        return {};
    // PERF-XP: the producer (VIF1 worker) took the pool mutex once per XGKICK while the GS thread recycles under it. Refill a thread-local stash of up to
    // 16 buffers per lock instead; buffers are interchangeable, so nothing observable changes.
    thread_local std::vector<std::vector<uint8_t>> t_stash[22];
    auto &stash = t_stash[b];
    if (stash.empty())
    {
        PacketPool &pool = packetPool();
        std::lock_guard<std::mutex> lock(pool.m);
        auto &v = pool.b[b];
        for (int i = 0; i < 16 && !v.empty(); ++i)
        {
            pool.bytes -= v.back().capacity();
            stash.push_back(std::move(v.back()));
            v.pop_back();
        }
    }
    if (!stash.empty())
    {
        std::vector<uint8_t> r = std::move(stash.back());
        stash.pop_back();
        return r;
    }
    std::vector<uint8_t> r;
    r.reserve(static_cast<size_t>(1) << b);
    return r;
}
void recyclePacketBuf(std::vector<uint8_t> &&v)
{
    const size_t cap = v.capacity();
    if (cap < 256u || cap > (1u << 20))
        return;
    int b = 8;
    while ((static_cast<size_t>(2) << b) <= cap)
        ++b; // floor(log2(cap)): a buffer in bucket b holds at least 2^b bytes
    PacketPool &pool = packetPool();
    std::lock_guard<std::mutex> lock(pool.m);
    if (pool.bytes + cap <= (64u << 20))
    {
        pool.bytes += cap;
        pool.b[b].push_back(std::move(v));
    }
}

GsAsyncState &gsAsync()
{
    static GsAsyncState *s = new GsAsyncState(); // leaked on purpose: detached worker outlives static destruction
    return *s;
}

// PERF-PF1: lock-free cached env checks without per-call MSVC magic-static TLS guards
static std::atomic<int8_t> s_gsAsyncEnabledCache{-1};
static inline bool gsAsyncEnabledFast()
{
    int8_t v = s_gsAsyncEnabledCache.load(std::memory_order_relaxed);
    if (v < 0)
    {
        const char *e = std::getenv("PS2X_GS_ASYNC");
        v = (e && e[0] == '1') ? 1 : 0;
        s_gsAsyncEnabledCache.store(v, std::memory_order_relaxed);
    }
    return v != 0;
}

bool gsAsyncEnabled()
{
    return gsAsyncEnabledFast();
}

bool gsBatchPopEnabled()
{
    static const bool on = []() {
        const char *v = std::getenv("PS2X_GS_BATCHPOP");
        const bool enabled = !(v && v[0] == '0'); // PERF-LS: default ON
        if (enabled)
        {
            ::ps2xSafeLog("[gsbatch] ON max=64\n");
            std::fflush(stderr);
        }
        return enabled;
    }();
    return on;
}

thread_local std::vector<std::vector<uint8_t>> t_gsRecycleStash;

void flushRecycleStash()
{
    if (t_gsRecycleStash.empty())
        return;
    PacketPool &pool = packetPool();
    std::lock_guard<std::mutex> lock(pool.m);
    for (auto &v : t_gsRecycleStash)
    {
        const size_t cap = v.capacity();
        if (cap < 256u || cap > (1u << 20))
            continue;
        int b = 8;
        while ((static_cast<size_t>(2) << b) <= cap)
            ++b; // floor(log2(cap)): a buffer in bucket b holds at least 2^b bytes
        if (pool.bytes + cap <= (64u << 20))
        {
            pool.bytes += cap;
            pool.b[b].push_back(std::move(v));
        }
    }
    t_gsRecycleStash.clear();
}

// PERF-GB: while the calling thread is in batch mode (the VIF1 worker, around one job) async GIF packets are collected thread-locally and handed to the queue
// under ONE lock at the end of the job (was a lock + possible notify + pool lock per XGKICK). Order is unchanged: single producer, FIFO queue.
thread_local bool t_gsBatch = false;
thread_local std::vector<std::vector<uint8_t>> t_gsPending;
thread_local size_t t_gsPendingBytes = 0;
std::atomic<bool> s_gsAsyncStarted{false};
std::atomic<uint64_t> g_gsqBusy{0}, g_gsqIdle{0}, g_gsqBlocked{0}, g_gsqPeak{0}, g_gsqPkts{0}; // PROBE-GQ
extern "C" uint64_t ps2x_ft2_gsBusy() { return g_gsqBusy.load(std::memory_order_relaxed); } // PERF-LN

// PERF-MF (PS2X_GIF_COALESCE, default ON): in batch mode the VIF1 worker appends consecutive PATH1 (XGKICK) and whole PATH2 packets into one contiguous buffer of up to 64 KB
// instead of one pooled vector each (~6400 packets per frame in the shop). GS::processGIFPacket walks tag by tag to the end of its buffer and keeps no
// per-call state except the native image-upload shape it tests at the start of a buffer, so a concatenation of whole packets draws exactly the same as
// the packets one by one. Only packets whose tags cover the packet exactly are appended, and never one whose first tag could be that image shape.
// Order is kept: the open buffer is sealed into t_gsPending before any non-coalesced packet and on every flush.
thread_local std::vector<uint8_t> t_gsCoalesce;
constexpr size_t kGifCoalesceChunk = 64u * 1024u;
std::atomic<uint64_t> g_gifCoPkts{0}, g_gifCoChunks{0};

static std::atomic<int8_t> s_gifCoalesceEnabledCache{-1}; // PERF-PF1
static inline bool gifCoalesceEnabledFast()
{
    int8_t v = s_gifCoalesceEnabledCache.load(std::memory_order_relaxed);
    if (v < 0)
    {
        const char *e = std::getenv("PS2X_GIF_COALESCE");
        const bool en = !(e && e[0] == '0'); // default ON since A/B mf2 (Vif1Worker -1.25, GsWorker -1.75 ms/frame); =0 disables
        if (en)
        {
            ::ps2xSafeLog("[gifco] ON chunk=%u\n", static_cast<unsigned>(kGifCoalesceChunk));
            std::fflush(stderr);
        }
        v = en ? 1 : 0;
        s_gifCoalesceEnabledCache.store(v, std::memory_order_relaxed);
    }
    return v != 0;
}

bool gifCoalesceEnabled()
{
    return gifCoalesceEnabledFast();
}

inline bool gifCoalesceOk(const uint8_t *d, uint32_t n)
{
    if (n < 16u || (n & 15u) != 0u || n > kGifCoalesceChunk)
        return false;
    uint32_t off = 0;
    for (int guard = 0; off < n; ++guard)
    {
        if (guard >= 256 || off + 16u > n)
            return false;
        uint64_t lo, hi;
        std::memcpy(&lo, d + off, 8);
        std::memcpy(&hi, d + off + 8, 8);
        const uint32_t nloop = static_cast<uint32_t>(lo & 0x7FFFu);
        const uint32_t flg = static_cast<uint32_t>((lo >> 58) & 0x3u);
        uint32_t nreg = static_cast<uint32_t>((lo >> 60) & 0xFu);
        if (nreg == 0u)
            nreg = 16u;
        if (off == 0u && nloop == 4u && flg == 0u && nreg == 1u && (hi & 0xFull) == 0xEull)
            return false; // possible native image-upload setup tag (GS::tryProcessNativeImageUploadPacket looks at the buffer start only)
        uint64_t bytes;
        if (flg == 0u)
            bytes = static_cast<uint64_t>(nloop) * nreg * 16u;
        else if (flg == 1u)
            bytes = ((static_cast<uint64_t>(nloop) * nreg + 1u) & ~1ull) * 8u;
        else
            return false; // IMAGE / disabled: leave to the normal path
        if (bytes > n - off - 16u)
            return false;
        off += 16u + static_cast<uint32_t>(bytes);
    }
    return off == n;
}

inline void gsCoalesceSeal()
{
    if (t_gsCoalesce.empty())
        return;
    t_gsPending.push_back(std::move(t_gsCoalesce));
    t_gsCoalesce = std::vector<uint8_t>();
    g_gifCoChunks.fetch_add(1, std::memory_order_relaxed);
}

void gsFlushPending()
{
    gsCoalesceSeal(); // PERF-MF
    if (t_gsPending.empty())
        return;
    GsAsyncState &st = gsAsync();
    std::unique_lock<std::mutex> lock(st.m);
    for (auto &d : t_gsPending)
    {
        const uint64_t kfT1 = __rdtsc(); // PROBE-KF
        ++st.idleWaiters;
        const bool ft2Blk = g_ps2Ft2On && st.queuedBytes >= kGsAsyncMaxBytes; // PROBE-FT2
        if (ft2Blk) ps2_ft2_ev(10, st.queuedBytes); // PROBE-FT2: GIF_SUBMIT_BLOCK_IN
        st.cvIdle.wait(lock, [&] { return st.queuedBytes < kGsAsyncMaxBytes; }); // backpressure
        if (ft2Blk) ps2_ft2_ev(11, st.queuedBytes); // PROBE-FT2: GIF_SUBMIT_BLOCK_OUT
        --st.idleWaiters;
        if (__rdtsc() - kfT1 > 20000ull) g_gsqBlocked.fetch_add(1, std::memory_order_relaxed); // PROBE-GQ: blocked for more than ~5 us
        g_waitTicks[3].fetch_add(__rdtsc() - kfT1, std::memory_order_relaxed);
        st.queuedBytes += d.size();
        if (st.queuedBytes > g_gsqPeak.load(std::memory_order_relaxed)) g_gsqPeak.store(st.queuedBytes, std::memory_order_relaxed); // PROBE-GQ
        ++st.enqueuedPkts;
        st.q.push_back(std::move(d));
    }
    if (st.workerWaiting)
        st.cvWork.notify_one();
    t_gsPending.clear();
    t_gsPendingBytes = 0;
}

void runDueCallbacksLocked(GsAsyncState &st, std::unique_lock<std::mutex> &lock, uint64_t upToTicket, std::vector<GsAsyncCb> &tmp) // FIX-STUDIO3
{ // FIX-STUDIO3
    tmp.clear(); // FIX-STUDIO3
    while (!st.cbs.empty() && st.cbs.front().ticket <= upToTicket) // FIX-STUDIO3
    { // FIX-STUDIO3
        tmp.push_back(st.cbs.front()); // FIX-STUDIO3
        st.cbs.pop_front(); // FIX-STUDIO3
    } // FIX-STUDIO3
    st.hasPendingCbs.store(!st.cbs.empty(), std::memory_order_release); // FIX-STUDIO3
    if (tmp.empty()) // FIX-STUDIO3
        return; // FIX-STUDIO3
    ++st.runningCbs; // FIX-STUDIO3
    lock.unlock(); // FIX-STUDIO3
    for (const auto &cb : tmp) // FIX-STUDIO3
    { // FIX-STUDIO3
        if (cb.fn) // FIX-STUDIO3
            cb.fn(cb.user); // FIX-STUDIO3
    } // FIX-STUDIO3
    tmp.clear(); // FIX-STUDIO3
    lock.lock(); // FIX-STUDIO3
    --st.runningCbs; // FIX-STUDIO3
    if (st.idleWaiters != 0u) // FIX-STUDIO3
        st.cvIdle.notify_all(); // FIX-STUDIO3
} // FIX-STUDIO3

void gsAsyncWorker()
{
    ThreadNaming::SetCurrentThreadName("GsWorker");
    { // PERF-LU
        static const bool s_sched = []() { const char *e = std::getenv("PS2X_SCHED"); return e && e[0] == '1'; }();
        if (s_sched)
        {
            ps2x_sched_apply(2);
            ::ps2xSafeLog("[sched] ON GsWorker\n");
            std::fflush(stderr);
        }
    }
    // PROBE-GP: PS2X_PROF_GSWORKER=1 (with PS2X_PROF_SAMPLE=1) points the sampler's line/owner/budget output at this thread
    if (const char *pe = std::getenv("PS2X_PROF_GSWORKER"); pe && pe[0] == '1')
        probe_ae::recordMainGuestThread();
    if (g_gwOn) ps2_gw_mark(); // PROBE-GW
    GsAsyncState &st = gsAsync();
    std::unique_lock<std::mutex> lock(st.m);
    std::vector<GsAsyncCb> dueCbs; // FIX-STUDIO3

    if (!gsBatchPopEnabled())
    {
        for (;;)
        {
            st.workerWaiting = true;
            const uint64_t gqI0 = __rdtsc(); // PROBE-GQ
            if (g_gwOn) { ps2_gw_tick(); ps2_gw_sw(1); } // PROBE-GW idle
            st.cvWork.wait(lock, [&] { return !st.q.empty(); });
            if (g_gwOn) ps2_gw_sw(0); // PROBE-GW
            g_gsqIdle.fetch_add(__rdtsc() - gqI0, std::memory_order_relaxed);
            st.workerWaiting = false;
            std::vector<uint8_t> pkt = std::move(st.q.front());
            st.q.pop_front();
            st.busy = true;
            lock.unlock();
            const size_t pktSize = pkt.size();
            const uint64_t gqB0 = __rdtsc(); // PROBE-GQ
            st.fn(pkt.data(), static_cast<uint32_t>(pktSize));
            g_gsqBusy.fetch_add(__rdtsc() - gqB0, std::memory_order_relaxed);
            g_gsqPkts.fetch_add(1, std::memory_order_relaxed);
            recyclePacketBuf(std::move(pkt));
            lock.lock();
            st.queuedBytes -= pktSize;
            ++st.processedPkts;
            if (st.hasPendingCbs.load(std::memory_order_relaxed)) // FIX-STUDIO3
                runDueCallbacksLocked(st, lock, st.processedPkts, dueCbs); // FIX-STUDIO3
            st.busy = false;
            // PERF-GH: a producer blocked on the byte limit only needs to hear about it once a good part of the queue is drained (it used to be woken after every
            // packet, pushed one packet and blocked again: a context switch per packet while the GS thread was the bottleneck). Fence and ticket waiters keep their wake-ups.
            if (st.idleWaiters != 0u && (st.ticketWaiters != 0u || st.q.empty() || st.queuedBytes <= kGsAsyncMaxBytes / 4u * 3u))
                st.cvIdle.notify_all();
        }
    }

    struct WorkerExitGuard
    {
        ~WorkerExitGuard()
        {
            flushRecycleStash();
        }
    } exitGuard;

    std::vector<std::vector<uint8_t>> batch;
    batch.reserve(64);

    for (;;)
    {
        st.workerWaiting = true;
        const uint64_t gqI0 = __rdtsc(); // PROBE-GQ
        if (st.q.empty() && !t_gsRecycleStash.empty())
        {
            flushRecycleStash();
        }
        if (g_gwOn) { ps2_gw_tick(); ps2_gw_sw(1); } // PROBE-GW idle
        st.cvWork.wait(lock, [&] { return !st.q.empty(); });
        if (g_gwOn) ps2_gw_sw(0); // PROBE-GW
        const uint64_t idleTicks = __rdtsc() - gqI0;
        st.workerWaiting = false;

        batch.clear();
        size_t batchBytes = 0;
        while (!st.q.empty() && batch.size() < 64)
        {
            batchBytes += st.q.front().size();
            batch.push_back(std::move(st.q.front()));
            st.q.pop_front();
        }
        if (st.q.empty() && !t_gsRecycleStash.empty())
        {
            flushRecycleStash();
        }
        const uint64_t batchCount = static_cast<uint64_t>(batch.size());
        const uint64_t start = st.processedPkts; // FIX-STUDIO3
        st.busy = true;
        lock.unlock();

        const uint64_t gqB0 = __rdtsc(); // PROBE-GQ
        for (size_t i = 0; i < batch.size(); ++i)
        {
            st.fn(batch[i].data(), static_cast<uint32_t>(batch[i].size()));
            if (st.hasPendingCbs.load(std::memory_order_acquire)) // FIX-STUDIO3
            { // FIX-STUDIO3
                lock.lock(); // FIX-STUDIO3
                runDueCallbacksLocked(st, lock, start + static_cast<uint64_t>(i) + 1ull, dueCbs); // FIX-STUDIO3
                lock.unlock(); // FIX-STUDIO3
            } // FIX-STUDIO3
        }
        const uint64_t busyTicks = __rdtsc() - gqB0;

        for (size_t i = 0; i < batch.size(); ++i)
        {
            t_gsRecycleStash.push_back(std::move(batch[i]));
        }
        batch.clear();

        if (t_gsRecycleStash.size() >= 32)
        {
            flushRecycleStash();
        }

        g_gsqIdle.fetch_add(idleTicks, std::memory_order_relaxed);
        g_gsqBusy.fetch_add(busyTicks, std::memory_order_relaxed);
        g_gsqPkts.fetch_add(batchCount, std::memory_order_relaxed);

        lock.lock();
        st.queuedBytes -= batchBytes;
        st.processedPkts += batchCount;
        if (st.hasPendingCbs.load(std::memory_order_relaxed)) // FIX-STUDIO3
            runDueCallbacksLocked(st, lock, st.processedPkts, dueCbs); // FIX-STUDIO3
        st.busy = false;
        if (st.idleWaiters != 0u && (st.ticketWaiters != 0u || st.q.empty() || st.queuedBytes <= kGsAsyncMaxBytes / 4u * 3u))
            st.cvIdle.notify_all();
    }
    flushRecycleStash();
}
} // namespace

// Wait until every queued GIF packet has been processed (no-op when async is off).
extern "C" void ps2_gs_async_fence()
{
    if (!gsAsyncEnabledFast())
        return;
    gsFlushPending(); // PERF-GB
    GsAsyncState &st = gsAsync();
    std::unique_lock<std::mutex> lock(st.m);
    if (!st.started)
        return;
    const uint64_t kfT0 = __rdtsc(); // PROBE-KF
    ++st.idleWaiters;
    st.cvIdle.wait(lock, [&] { // FIX-STUDIO3
        return st.q.empty() && !st.busy && st.runningCbs == 0u && // FIX-STUDIO3
               (st.cbs.empty() || st.cbs.front().ticket > st.processedPkts); // FIX-STUDIO3
    }); // FIX-STUDIO3
    --st.idleWaiters;
    g_waitTicks[2].fetch_add(__rdtsc() - kfT0, std::memory_order_relaxed);
}

extern "C" void ps2_gs_async_stats(uint64_t *out) // PROBE-GQ: busy, idle ticks, blocked count, peak bytes, packets (all reset on read)
{
    out[0] = g_gsqBusy.exchange(0);
    out[1] = g_gsqIdle.exchange(0);
    out[2] = g_gsqBlocked.exchange(0);
    out[3] = g_gsqPeak.exchange(0);
    out[4] = g_gsqPkts.exchange(0);
}

// PERF-GB: batch mode for the calling thread (VIF1 worker, around one job); turning it off flushes.
extern "C" void ps2_gs_async_batch(bool on)
{
    if (!gsAsyncEnabledFast())
        return;
    if (!on)
        gsFlushPending();
    t_gsBatch = on;
}

// PERF-JF: ticket = number of packets handed to the async worker so far (0 when async is off / not started).
extern "C" uint64_t ps2_gs_async_ticket()
{
    if (!gsAsyncEnabledFast())
        return 0;
    GsAsyncState &st = gsAsync();
    std::lock_guard<std::mutex> lock(st.m);
    return st.started ? st.enqueuedPkts : 0;
}

// Wait until the worker has finished the first `ticket` packets (the draws that were queued when the ticket was taken).
extern "C" void ps2_gs_async_wait_ticket(uint64_t ticket)
{
    if (!ticket)
        return;
    gsFlushPending(); // PERF-GB
    GsAsyncState &st = gsAsync();
    std::unique_lock<std::mutex> lock(st.m);
    ++st.idleWaiters;
    ++st.ticketWaiters;
    const uint64_t stallT0 = __rdtsc(); // PROBE-STALL1
    st.cvIdle.wait(lock, [&] { // FIX-STUDIO3
        return st.processedPkts >= ticket && st.runningCbs == 0u && // FIX-STUDIO3
               (st.cbs.empty() || st.cbs.front().ticket > ticket); // FIX-STUDIO3
    }); // FIX-STUDIO3
    g_stallTicks[0].fetch_add(__rdtsc() - stallT0, std::memory_order_relaxed); // PROBE-STALL1
    --st.ticketWaiters;
    --st.idleWaiters;
}

extern "C" bool ps2_gs_async_post(void (*fn)(void *), void *user) // FIX-STUDIO3
{ // FIX-STUDIO3
    if (!gsAsyncEnabledFast() || !s_gsAsyncStarted.load(std::memory_order_acquire)) // FIX-STUDIO3
        return false; // FIX-STUDIO3
    gsFlushPending(); // FIX-STUDIO3
    GsAsyncState &st = gsAsync(); // FIX-STUDIO3
    std::unique_lock<std::mutex> lock(st.m); // FIX-STUDIO3
    if (!st.started) // FIX-STUDIO3
        return false; // FIX-STUDIO3
    const uint64_t ticket = st.enqueuedPkts; // FIX-STUDIO3
    if (ticket <= st.processedPkts && st.q.empty() && !st.busy) // FIX-STUDIO3
    { // FIX-STUDIO3
        lock.unlock(); // FIX-STUDIO3
        if (fn) // FIX-STUDIO3
            fn(user); // FIX-STUDIO3
        return true; // FIX-STUDIO3
    } // FIX-STUDIO3
    st.cbs.push_back(GsAsyncCb{ticket, fn, user}); // FIX-STUDIO3
    st.hasPendingCbs.store(true, std::memory_order_release); // FIX-STUDIO3
    return true; // FIX-STUDIO3
} // FIX-STUDIO3

GifArbiter::GifArbiter(ProcessPacketFn processFn)
    : m_processFn(std::move(processFn))
{
}

bool GifArbiter::isImagePacket(const uint8_t *data, uint32_t sizeBytes)
{
    if (!data || sizeBytes < 16u)
        return false;

    uint64_t tagLo = 0;
    std::memcpy(&tagLo, data, sizeof(tagLo));
    const uint8_t flg = static_cast<uint8_t>((tagLo >> 58) & 0x3u);
    return flg == 2u;
}

void GifArbiter::submit(GifPathId pathId, const uint8_t *data, uint32_t sizeBytes, bool path2DirectHl)
{
    probe_ae::onBhRecordQueueDepth(static_cast<uint32_t>(m_queue.size()));
    if (!data || sizeBytes < 16 || !m_processFn)
        return;

    if ((pathId == GifPathId::Path1 || pathId == GifPathId::Path2) && t_gsBatch && m_queue.empty() && gifCoalesceEnabledFast() && gsAsyncEnabledFast() &&
        s_gsAsyncStarted.load(std::memory_order_acquire) && gifCoalesceOk(data, sizeBytes)) // PERF-MF
    {
        if (!t_gsCoalesce.empty() && t_gsCoalesce.size() + sizeBytes > kGifCoalesceChunk)
            gsCoalesceSeal();
        if (t_gsCoalesce.capacity() == 0u)
        {
            t_gsCoalesce = takePacketBuf(kGifCoalesceChunk);
            t_gsCoalesce.clear();
        }
        t_gsCoalesce.insert(t_gsCoalesce.end(), data, data + sizeBytes);
        t_gsPendingBytes += sizeBytes;
        g_gifCoPkts.fetch_add(1, std::memory_order_relaxed);
        return;
    }

    // PERF-V1I: large pre-batched Path1 packets (> kGifCoalesceChunk) go straight to t_gsPending so m_queue stays empty
    if (pathId == GifPathId::Path1 && sizeBytes > kGifCoalesceChunk && t_gsBatch && m_queue.empty() && gsAsyncEnabledFast() &&
        s_gsAsyncStarted.load(std::memory_order_acquire))
    {
        gsCoalesceSeal();
        std::vector<uint8_t> buf = takePacketBuf(sizeBytes);
        buf.assign(data, data + sizeBytes);
        t_gsPendingBytes += sizeBytes;
        t_gsPending.push_back(std::move(buf));
        if (t_gsPendingBytes >= (1u << 20))
            gsFlushPending();
        return;
    }

    GifArbiterPacket pkt;
    pkt.pathId = pathId;
    pkt.path2DirectHl = (pathId == GifPathId::Path2) && path2DirectHl;
    pkt.path3Image = (pathId == GifPathId::Path3) && isImagePacket(data, sizeBytes);
    pkt.data = takePacketBuf(sizeBytes);
    pkt.data.assign(data, data + sizeBytes);
    m_queue.push_back(std::move(pkt));
}

void GifArbiter::drain()
{
    if (!m_processFn)
        return;

    if (m_queue.size() > 1u) // PERF-FN: a one-packet queue (the usual XGKICK case) needs no sort
    std::stable_sort(m_queue.begin(), m_queue.end(),
                     [](const GifArbiterPacket &a, const GifArbiterPacket &b)
                     {
                         // DIRECTHL cannot preempt PATH3 IMAGE transfers.
                         if (a.path2DirectHl != b.path2DirectHl || a.path3Image != b.path3Image)
                         {
                             if (a.path3Image && b.path2DirectHl)
                                 return true;
                             if (a.path2DirectHl && b.path3Image)
                                 return false;
                         }
                         return pathPriority(a.pathId) < pathPriority(b.pathId);
                     });

    if (gsAsyncEnabledFast() && t_gsBatch && s_gsAsyncStarted.load(std::memory_order_acquire)) // PERF-GB
    {
        if (!m_queue.empty())
            gsCoalesceSeal(); // PERF-MF: coalesced packets are older than anything queued now
        for (size_t i = 0; i < m_queue.size(); ++i)
        {
            auto &pkt = m_queue[i];
            if (pkt.data.empty())
                continue;
            t_gsPendingBytes += pkt.data.size();
            t_gsPending.push_back(std::move(pkt.data));
        }
        m_queue.clear();
        if (t_gsPendingBytes >= (1u << 20))
            gsFlushPending();
        return;
    }

    if (gsAsyncEnabledFast())
    {
        GsAsyncState &st = gsAsync();
        std::unique_lock<std::mutex> lock(st.m);
        if (!st.started)
        {
            st.started = true;
            st.fn = m_processFn;
            std::thread(gsAsyncWorker).detach();
            s_gsAsyncStarted.store(true, std::memory_order_release); // PERF-GB
        }
        bool pushed = false; // PERF-V1I
        for (size_t i = 0; i < m_queue.size(); ++i)
        {
            auto &pkt = m_queue[i];
            if (pkt.data.empty())
                continue;
            const uint64_t kfT1 = __rdtsc(); // PROBE-KF
            ++st.idleWaiters;
            const bool ft2Blk = g_ps2Ft2On && st.queuedBytes >= kGsAsyncMaxBytes; // PROBE-FT2
            if (ft2Blk) ps2_ft2_ev(10, st.queuedBytes); // PROBE-FT2: GIF_SUBMIT_BLOCK_IN
            st.cvIdle.wait(lock, [&] { return st.queuedBytes < kGsAsyncMaxBytes; }); // backpressure
            if (ft2Blk) ps2_ft2_ev(11, st.queuedBytes); // PROBE-FT2: GIF_SUBMIT_BLOCK_OUT
            --st.idleWaiters;
            g_waitTicks[3].fetch_add(__rdtsc() - kfT1, std::memory_order_relaxed);
            st.queuedBytes += pkt.data.size();
            ++st.enqueuedPkts;
            st.q.push_back(std::move(pkt.data));
            pushed = true;
        }
        if (pushed && st.workerWaiting) // PERF-V1I: notify GS consumer once per batch
            st.cvWork.notify_one();
        m_queue.clear();
        return;
    }

    for (size_t i = 0; i < m_queue.size(); ++i)
    {
        auto &pkt = m_queue[i];
        if (!pkt.data.empty())
        {
            m_processFn(pkt.data.data(), static_cast<uint32_t>(pkt.data.size()));
        }
    }
    m_queue.clear();
}

uint8_t GifArbiter::pathPriority(GifPathId id)
{
    return static_cast<uint8_t>(id);
}
