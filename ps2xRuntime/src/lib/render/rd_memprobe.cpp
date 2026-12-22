// PROBE-T94: Win32 process and VM memory probe (isolated from raylib headers).
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <malloc.h>
#include <new>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <psapi.h>
#include <dbghelp.h>
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "dbghelp.lib")
#endif

extern void ps2xSafeLog(const char *fmt, ...);

#ifdef _WIN32 // PROBE-MEM3
namespace // PROBE-MEM3
{ // PROBE-MEM3
bool probeMemLogEnabled() noexcept; // PROBE-MEM3
} // namespace // PROBE-MEM3
void ps2xMemSiteDump(); // PROBE-MEM3
#endif // PROBE-MEM3

void ps2xRdMemProbeLogProc() // PROBE-T94
{
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof(pmc);
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&pmc), sizeof(pmc)))
    {
        ps2xSafeLog("[mem] proc: ws=%.1fMB priv=%.1fMB peak=%.1fMB\n",
                    static_cast<double>(pmc.WorkingSetSize) / (1024.0 * 1024.0),
                    static_cast<double>(pmc.PrivateUsage) / (1024.0 * 1024.0),
                    static_cast<double>(pmc.PeakWorkingSetSize) / (1024.0 * 1024.0));
    }
#endif
}

void ps2xRdMemProbeLogVm() // PROBE-T94
{
#ifdef _WIN32
    const auto now = std::chrono::steady_clock::now();
    static std::chrono::steady_clock::time_point s_lastVmLog{};
    if (s_lastVmLog == std::chrono::steady_clock::time_point{} ||
        std::chrono::duration_cast<std::chrono::milliseconds>(now - s_lastVmLog).count() >= 30000)
    {
        s_lastVmLog = now;
        const bool memLogOn = probeMemLogEnabled(); // PROBE-MEM3
        struct HeapRegionRange { uintptr_t base; uintptr_t end; }; // PROBE-MEM3
        static HeapRegionRange s_heapRegions[1024]{}; // PROBE-MEM3
        size_t heapRegionCnt = 0u; // PROBE-MEM3
        DWORD heapWalkCnt = 0u; // PROBE-MEM3
        uint64_t heapRegionCommit = 0ull; // PROBE-MEM3
        uint64_t heapBusyBytes = 0ull; // PROBE-MEM3
        uint64_t heapBusyBlocks = 0ull; // PROBE-MEM3
        uint64_t heapB4K = 0ull, heapB64K = 0ull, heapB1M = 0ull, heapBBig = 0ull; // PROBE-MEM3
        if (memLogOn) // PROBE-MEM3
        { // PROBE-MEM3
            HANDLE heaps[32]{}; // PROBE-MEM3
            const DWORD totalHeaps = GetProcessHeaps(32u, heaps); // PROBE-MEM3
            heapWalkCnt = (totalHeaps <= 32u) ? totalHeaps : 32u; // PROBE-MEM3
            for (DWORD hi = 0u; hi < heapWalkCnt; ++hi) // PROBE-MEM3
            { // PROBE-MEM3
                if (!HeapLock(heaps[hi])) // PROBE-MEM3
                    continue; // PROBE-MEM3
                PROCESS_HEAP_ENTRY entry{}; // PROBE-MEM3
                while (HeapWalk(heaps[hi], &entry)) // PROBE-MEM3
                { // PROBE-MEM3
                    if ((entry.wFlags & PROCESS_HEAP_REGION) != 0) // PROBE-MEM3
                    { // PROBE-MEM3
                        heapRegionCommit += static_cast<uint64_t>(entry.Region.dwCommittedSize); // PROBE-MEM3
                        if (heapRegionCnt < 1024u) // PROBE-MEM3
                        { // PROBE-MEM3
                            s_heapRegions[heapRegionCnt++] = HeapRegionRange{ // PROBE-MEM3
                                reinterpret_cast<uintptr_t>(entry.lpData), // PROBE-MEM3
                                reinterpret_cast<uintptr_t>(entry.Region.lpLastBlock)}; // PROBE-MEM3
                        } // PROBE-MEM3
                    } // PROBE-MEM3
                    else if ((entry.wFlags & PROCESS_HEAP_ENTRY_BUSY) != 0) // PROBE-MEM3
                    { // PROBE-MEM3
                        const uint64_t cb = static_cast<uint64_t>(entry.cbData); // PROBE-MEM3
                        heapBusyBytes += cb; // PROBE-MEM3
                        ++heapBusyBlocks; // PROBE-MEM3
                        if (cb < 4096ull) // PROBE-MEM3
                            heapB4K += cb; // PROBE-MEM3
                        else if (cb < 65536ull) // PROBE-MEM3
                            heapB64K += cb; // PROBE-MEM3
                        else if (cb < (1ull << 20)) // PROBE-MEM3
                            heapB1M += cb; // PROBE-MEM3
                        else // PROBE-MEM3
                            heapBBig += cb; // PROBE-MEM3
                    } // PROBE-MEM3
                } // PROBE-MEM3
                HeapUnlock(heaps[hi]); // PROBE-MEM3
            } // PROBE-MEM3
        } // PROBE-MEM3

        MEMORY_BASIC_INFORMATION mbi{};
        uintptr_t addr = 0u;
        uint64_t privBytes = 0u, mappedBytes = 0u, imageBytes = 0u;
        uint32_t bigPrivCnt = 0u;
        uint64_t bigPrivBytes = 0u;
        std::vector<uint64_t> bigSizes;
        struct BigPrivInfo { PVOID base; uint64_t size; DWORD prot; }; // PROBE-MEM3
        static BigPrivInfo s_bigPriv[128]{}; // PROBE-MEM3
        size_t bigPrivInfoCnt = 0u; // PROBE-MEM3
        PVOID curPrivBase = nullptr;
        uint64_t curPrivAllocBytes = 0u;
        DWORD curPrivProt = 0u; // PROBE-MEM3
        auto flushPrivAlloc = [&]() {
            if (curPrivAllocBytes >= (16ull << 20))
            {
                ++bigPrivCnt;
                bigPrivBytes += curPrivAllocBytes;
                bigSizes.push_back(curPrivAllocBytes);
                if (memLogOn && bigPrivInfoCnt < 128u) // PROBE-MEM3
                { // PROBE-MEM3
                    s_bigPriv[bigPrivInfoCnt++] = BigPrivInfo{curPrivBase, curPrivAllocBytes, curPrivProt}; // PROBE-MEM3
                } // PROBE-MEM3
            }
            curPrivBase = nullptr;
            curPrivAllocBytes = 0u;
            curPrivProt = 0u; // PROBE-MEM3
        };
        while (VirtualQuery(reinterpret_cast<LPCVOID>(addr), &mbi, sizeof(mbi)) == sizeof(mbi))
        {
            if (mbi.State == MEM_COMMIT)
            {
                const uint64_t sz = static_cast<uint64_t>(mbi.RegionSize);
                if (mbi.Type == MEM_PRIVATE)
                {
                    privBytes += sz;
                    if (mbi.AllocationBase == curPrivBase)
                    {
                        curPrivAllocBytes += sz;
                    }
                    else
                    {
                        flushPrivAlloc();
                        curPrivBase = mbi.AllocationBase;
                        curPrivAllocBytes = sz;
                        curPrivProt = mbi.Protect; // PROBE-MEM3
                    }
                }
                else
                {
                    if (mbi.AllocationBase != curPrivBase)
                        flushPrivAlloc();
                    if (mbi.Type == MEM_MAPPED)
                        mappedBytes += sz;
                    else if (mbi.Type == MEM_IMAGE)
                        imageBytes += sz;
                }
            }
            else if (mbi.AllocationBase != curPrivBase)
            {
                flushPrivAlloc();
            }
            const uintptr_t next = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
            if (next <= addr)
                break;
            addr = next;
        }
        flushPrivAlloc();

        std::sort(bigSizes.begin(), bigSizes.end(), std::greater<uint64_t>());
        std::string topStr;
        const size_t topN = std::min<size_t>(bigSizes.size(), 10u);
        for (size_t i = 0u; i < topN; ++i)
        {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%s%.1f", (i > 0u) ? "," : "",
                          static_cast<double>(bigSizes[i]) / (1024.0 * 1024.0));
            topStr += buf;
        }
        ps2xSafeLog("[mem] vm: priv=%.1fMB mapped=%.1fMB image=%.1fMB | priv>=16MB: cnt=%u sum=%.1fMB top10=[%s]\n",
                    static_cast<double>(privBytes) / (1024.0 * 1024.0),
                    static_cast<double>(mappedBytes) / (1024.0 * 1024.0),
                    static_cast<double>(imageBytes) / (1024.0 * 1024.0),
                    bigPrivCnt,
                    static_cast<double>(bigPrivBytes) / (1024.0 * 1024.0),
                    topStr.c_str());

        if (memLogOn) // PROBE-MEM3
        { // PROBE-MEM3
            uint32_t inHeapCnt = 0u, notHeapCnt = 0u; // PROBE-MEM3
            uint64_t inHeapBytes = 0ull, notHeapBytes = 0ull; // PROBE-MEM3
            BigPrivInfo notHeapList[128]{}; // PROBE-MEM3
            for (size_t i = 0u; i < bigPrivInfoCnt; ++i) // PROBE-MEM3
            { // PROBE-MEM3
                const uintptr_t baseAddr = reinterpret_cast<uintptr_t>(s_bigPriv[i].base); // PROBE-MEM3
                bool isInHeap = false; // PROBE-MEM3
                for (size_t r = 0u; r < heapRegionCnt; ++r) // PROBE-MEM3
                { // PROBE-MEM3
                    if (baseAddr >= s_heapRegions[r].base && baseAddr <= s_heapRegions[r].end) // PROBE-MEM3
                    { // PROBE-MEM3
                        isInHeap = true; // PROBE-MEM3
                        break; // PROBE-MEM3
                    } // PROBE-MEM3
                } // PROBE-MEM3
                if (isInHeap) // PROBE-MEM3
                { // PROBE-MEM3
                    ++inHeapCnt; // PROBE-MEM3
                    inHeapBytes += s_bigPriv[i].size; // PROBE-MEM3
                } // PROBE-MEM3
                else // PROBE-MEM3
                { // PROBE-MEM3
                    notHeapList[notHeapCnt++] = s_bigPriv[i]; // PROBE-MEM3
                    notHeapBytes += s_bigPriv[i].size; // PROBE-MEM3
                } // PROBE-MEM3
            } // PROBE-MEM3
            std::sort(notHeapList, notHeapList + notHeapCnt, // PROBE-MEM3
                      [](const BigPrivInfo &a, const BigPrivInfo &b) { return a.size > b.size; }); // PROBE-MEM3
            char notHeapTop[512]; // PROBE-MEM3
            notHeapTop[0] = '\0'; // PROBE-MEM3
            int nhPos = 0; // PROBE-MEM3
            const uint32_t nhTopN = (notHeapCnt < 8u) ? notHeapCnt : 8u; // PROBE-MEM3
            for (uint32_t i = 0u; i < nhTopN && nhPos < static_cast<int>(sizeof(notHeapTop)) - 4; ++i) // PROBE-MEM3
            { // PROBE-MEM3
                const int w = std::snprintf(notHeapTop + nhPos, sizeof(notHeapTop) - nhPos, "%s%.1f@0x%lx", // PROBE-MEM3
                                            (i > 0u) ? "," : "", // PROBE-MEM3
                                            static_cast<double>(notHeapList[i].size) / (1024.0 * 1024.0), // PROBE-MEM3
                                            static_cast<unsigned long>(notHeapList[i].prot)); // PROBE-MEM3
                if (w <= 0) // PROBE-MEM3
                    break; // PROBE-MEM3
                nhPos = std::min<int>(nhPos + w, static_cast<int>(sizeof(notHeapTop)) - 1); // PROBE-MEM3
            } // PROBE-MEM3
            constexpr double kMB = 1024.0 * 1024.0; // PROBE-MEM3
            ps2xSafeLog("[mem] heap: heaps=%u regionCommit=%.1fMB busy=%.1fMB blocks=%llu b4K=%.1f b64K=%.1f b1M=%.1f bBig=%.1f | big16 inHeap=%u/%.1fMB notHeap=%u/%.1fMB notHeapTop=[%s]\n", // PROBE-MEM3
                        static_cast<unsigned int>(heapWalkCnt), // PROBE-MEM3
                        static_cast<double>(heapRegionCommit) / kMB, // PROBE-MEM3
                        static_cast<double>(heapBusyBytes) / kMB, // PROBE-MEM3
                        static_cast<unsigned long long>(heapBusyBlocks), // PROBE-MEM3
                        static_cast<double>(heapB4K) / kMB, // PROBE-MEM3
                        static_cast<double>(heapB64K) / kMB, // PROBE-MEM3
                        static_cast<double>(heapB1M) / kMB, // PROBE-MEM3
                        static_cast<double>(heapBBig) / kMB, // PROBE-MEM3
                        inHeapCnt, static_cast<double>(inHeapBytes) / kMB, // PROBE-MEM3
                        notHeapCnt, static_cast<double>(notHeapBytes) / kMB, // PROBE-MEM3
                        notHeapTop); // PROBE-MEM3
            ps2xMemSiteDump(); // PROBE-MEM3
        } // PROBE-MEM3
    }
#endif
}

// PROBE-T95: global operator new/delete probe for allocations >= 16 MB when PS2X_MEM_LOG=1
#ifdef _WIN32
namespace
{
constexpr size_t kBigThresh = 16ull << 20;
constexpr size_t kMaxBigLive = 1024u;
struct BigAllocSlot { void *ptr; size_t size; };
SRWLOCK s_bigLock = SRWLOCK_INIT;
BigAllocSlot s_bigTable[kMaxBigLive]{};
size_t s_bigLiveCnt = 0u;
std::atomic<size_t> s_bigLiveCntAtomic{0u};
uint64_t s_bigLiveBytes = 0ull;
bool s_symInit = false;
std::atomic<int> s_memLogState{-1};
thread_local bool t_inAllocHook = false;

constexpr size_t kSiteTableCap = 4096u; // PROBE-MEM3
constexpr size_t kSiteTableMask = kSiteTableCap - 1u; // PROBE-MEM3
constexpr size_t kPtrTableCap = 1u << 19; // PROBE-MEM3
constexpr size_t kPtrTableMask = kPtrTableCap - 1u; // PROBE-MEM3
struct SiteSlot // PROBE-MEM3
{ // PROBE-MEM3
    uint64_t hash; // PROBE-MEM3
    void *frames[4]; // PROBE-MEM3
    uint64_t liveBytes; // PROBE-MEM3
    uint32_t liveCnt; // PROBE-MEM3
    uint32_t allocs; // PROBE-MEM3
}; // PROBE-MEM3
struct PtrSlot // PROBE-MEM3
{ // PROBE-MEM3
    void *ptr; // PROBE-MEM3
    size_t size; // PROBE-MEM3
    uint32_t site; // PROBE-MEM3
}; // PROBE-MEM3
SRWLOCK s_siteLock = SRWLOCK_INIT; // PROBE-MEM3
SiteSlot s_siteTable[kSiteTableCap]{}; // PROBE-MEM3
PtrSlot s_ptrTable[kPtrTableCap]{}; // PROBE-MEM3
uint64_t s_siteDrop = 0ull; // PROBE-MEM3
uint64_t s_siteTrackedBytes = 0ull; // PROBE-MEM3
std::atomic<size_t> s_siteLiveCntAtomic{0u}; // PROBE-MEM3
std::atomic<size_t> s_siteMinBytes{static_cast<size_t>(-1)}; // PROBE-MEM3

size_t probeSiteMinBytes() noexcept // PROBE-MEM3
{ // PROBE-MEM3
    size_t v = s_siteMinBytes.load(std::memory_order_relaxed); // PROBE-MEM3
    if (v == static_cast<size_t>(-1)) // PROBE-MEM3
    { // PROBE-MEM3
        size_t parsed = 65536u; // PROBE-MEM3
        char buf[32]{}; // PROBE-MEM3
        const DWORD n = GetEnvironmentVariableA("PS2X_MEM_SITE_MIN", buf, sizeof(buf)); // PROBE-MEM3
        if (n > 0u && n < sizeof(buf)) // PROBE-MEM3
        { // PROBE-MEM3
            char *endp = nullptr; // PROBE-MEM3
            const unsigned long long val = std::strtoull(buf, &endp, 10); // PROBE-MEM3
            if (endp != buf && val > 0ull) // PROBE-MEM3
                parsed = static_cast<size_t>(val); // PROBE-MEM3
        } // PROBE-MEM3
        s_siteMinBytes.store(parsed, std::memory_order_relaxed); // PROBE-MEM3
        v = parsed; // PROBE-MEM3
    } // PROBE-MEM3
    return v; // PROBE-MEM3
} // PROBE-MEM3

uint64_t hashFrames(void *const *frames) noexcept // PROBE-MEM3
{ // PROBE-MEM3
    uint64_t h = 14695981039346656037ull; // PROBE-MEM3
    for (size_t i = 0u; i < 4u; ++i) // PROBE-MEM3
    { // PROBE-MEM3
        uint64_t x = reinterpret_cast<uintptr_t>(frames[i]); // PROBE-MEM3
        h ^= x; // PROBE-MEM3
        h *= 1099511628211ull; // PROBE-MEM3
    } // PROBE-MEM3
    return h ? h : 1ull; // PROBE-MEM3
} // PROBE-MEM3

size_t hashPtr(void *p) noexcept // PROBE-MEM3
{ // PROBE-MEM3
    uint64_t x = reinterpret_cast<uintptr_t>(p); // PROBE-MEM3
    x ^= x >> 33; // PROBE-MEM3
    x *= 0xff51afd7ed558ccdull; // PROBE-MEM3
    x ^= x >> 33; // PROBE-MEM3
    x *= 0xc4ceb9fe1a85ec53ull; // PROBE-MEM3
    x ^= x >> 33; // PROBE-MEM3
    return static_cast<size_t>(x) & kPtrTableMask; // PROBE-MEM3
} // PROBE-MEM3

bool probeMemLogEnabled() noexcept
{
    int v = s_memLogState.load(std::memory_order_relaxed);
    if (v < 0)
    {
        char buf[8]{};
        const DWORD n = GetEnvironmentVariableA("PS2X_MEM_LOG", buf, sizeof(buf));
        v = (n == 1u && buf[0] == '1') ? 1 : 0;
        s_memLogState.store(v, std::memory_order_relaxed);
    }
    return v == 1;
}

const char *baseName(const char *p) noexcept
{
    if (!p)
        return "?";
    const char *s1 = std::strrchr(p, '\\');
    const char *s2 = std::strrchr(p, '/');
    const char *s = (s1 && s2) ? (s1 > s2 ? s1 : s2) : (s1 ? s1 : s2);
    return s ? (s + 1) : p;
}

void onBigAlloc(void *ptr, size_t size) noexcept
{
    if (!ptr || size < kBigThresh || t_inAllocHook || !probeMemLogEnabled())
        return;
    t_inAllocHook = true;
    void *frames[12]{};
    const USHORT nFrames = CaptureStackBackTrace(2u, 12u, frames, nullptr);
    char stackBuf[1024];
    stackBuf[0] = '\0';
    int pos = 0;
    uint64_t liveSnap = 0ull;

    AcquireSRWLockExclusive(&s_bigLock);
    if (s_bigLiveCnt < kMaxBigLive)
    {
        s_bigTable[s_bigLiveCnt++] = BigAllocSlot{ptr, size};
        s_bigLiveCntAtomic.store(s_bigLiveCnt, std::memory_order_release);
    }
    s_bigLiveBytes += size;
    liveSnap = s_bigLiveBytes;

    HANDLE proc = GetCurrentProcess();
    if (!s_symInit)
    {
        s_symInit = true;
        SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
        SymInitialize(proc, nullptr, TRUE);
    }
    alignas(SYMBOL_INFO) char symMem[sizeof(SYMBOL_INFO) + 256]{};
    auto *sym = reinterpret_cast<SYMBOL_INFO *>(symMem);
    sym->SizeOfStruct = sizeof(SYMBOL_INFO);
    sym->MaxNameLen = 255u;
    for (USHORT i = 0u; i < nFrames && pos < static_cast<int>(sizeof(stackBuf)) - 4; ++i)
    {
        const DWORD64 addr = reinterpret_cast<DWORD64>(frames[i]);
        DWORD64 disp64 = 0ull;
        const bool hasSym = SymFromAddr(proc, addr, &disp64, sym) != FALSE;
        IMAGEHLP_LINE64 line{};
        line.SizeOfStruct = sizeof(line);
        DWORD disp32 = 0u;
        const bool hasLine = SymGetLineFromAddr64(proc, addr, &disp32, &line) != FALSE;
        const char *fn = hasSym ? sym->Name : "?";
        int wrote = 0;
        if (hasLine)
            wrote = std::snprintf(stackBuf + pos, sizeof(stackBuf) - pos, "%s%s(%s:%lu)",
                                  (i > 0u) ? " <- " : "", fn, baseName(line.FileName), static_cast<unsigned long>(line.LineNumber));
        else
            wrote = std::snprintf(stackBuf + pos, sizeof(stackBuf) - pos, "%s%s+0x%llx",
                                  (i > 0u) ? " <- " : "", fn, static_cast<unsigned long long>(hasSym ? disp64 : addr));
        if (wrote <= 0)
            break;
        pos = std::min<int>(pos + wrote, static_cast<int>(sizeof(stackBuf)) - 1);
    }
    ReleaseSRWLockExclusive(&s_bigLock);

    ps2xSafeLog("[mem] big size=%.1fMB live=%.1fMB stack=%s\n",
                static_cast<double>(size) / (1024.0 * 1024.0),
                static_cast<double>(liveSnap) / (1024.0 * 1024.0),
                stackBuf);
    t_inAllocHook = false;
}

void onBigFree(void *ptr) noexcept
{
    if (!ptr || s_bigLiveCntAtomic.load(std::memory_order_acquire) == 0u)
        return;
    AcquireSRWLockExclusive(&s_bigLock);
    for (size_t i = 0u; i < s_bigLiveCnt; ++i)
    {
        if (s_bigTable[i].ptr == ptr)
        {
            s_bigLiveBytes = (s_bigLiveBytes >= s_bigTable[i].size) ? (s_bigLiveBytes - s_bigTable[i].size) : 0ull;
            s_bigTable[i] = s_bigTable[--s_bigLiveCnt];
            s_bigLiveCntAtomic.store(s_bigLiveCnt, std::memory_order_release);
            break;
        }
    }
    ReleaseSRWLockExclusive(&s_bigLock);
}

void onSiteAlloc(void *p, size_t sz) noexcept // PROBE-MEM3
{ // PROBE-MEM3
    if (!p || t_inAllocHook || !probeMemLogEnabled() || sz < probeSiteMinBytes()) // PROBE-MEM3
        return; // PROBE-MEM3
    t_inAllocHook = true; // PROBE-MEM3
    void *frames[4]{}; // PROBE-MEM3
    (void)CaptureStackBackTrace(2u, 4u, frames, nullptr); // PROBE-MEM3
    const uint64_t h = hashFrames(frames); // PROBE-MEM3
    const size_t pStart = hashPtr(p); // PROBE-MEM3

    AcquireSRWLockExclusive(&s_siteLock); // PROBE-MEM3
    size_t siteIdx = kSiteTableCap; // PROBE-MEM3
    const size_t sStart = static_cast<size_t>(h) & kSiteTableMask; // PROBE-MEM3
    for (size_t i = 0u; i < kSiteTableCap; ++i) // PROBE-MEM3
    { // PROBE-MEM3
        const size_t idx = (sStart + i) & kSiteTableMask; // PROBE-MEM3
        if (s_siteTable[idx].hash == 0ull) // PROBE-MEM3
        { // PROBE-MEM3
            s_siteTable[idx].hash = h; // PROBE-MEM3
            std::memcpy(s_siteTable[idx].frames, frames, sizeof(frames)); // PROBE-MEM3
            s_siteTable[idx].liveBytes = 0ull; // PROBE-MEM3
            s_siteTable[idx].liveCnt = 0u; // PROBE-MEM3
            s_siteTable[idx].allocs = 0u; // PROBE-MEM3
            siteIdx = idx; // PROBE-MEM3
            break; // PROBE-MEM3
        } // PROBE-MEM3
        if (s_siteTable[idx].hash == h && // PROBE-MEM3
            std::memcmp(s_siteTable[idx].frames, frames, sizeof(frames)) == 0) // PROBE-MEM3
        { // PROBE-MEM3
            siteIdx = idx; // PROBE-MEM3
            break; // PROBE-MEM3
        } // PROBE-MEM3
    } // PROBE-MEM3
    if (siteIdx == kSiteTableCap) // PROBE-MEM3
    { // PROBE-MEM3
        ++s_siteDrop; // PROBE-MEM3
        ReleaseSRWLockExclusive(&s_siteLock); // PROBE-MEM3
        t_inAllocHook = false; // PROBE-MEM3
        return; // PROBE-MEM3
    } // PROBE-MEM3

    size_t ptrIdx = kPtrTableCap; // PROBE-MEM3b
    const size_t liveCnt = s_siteLiveCntAtomic.load(std::memory_order_relaxed); // PROBE-MEM3b
    for (size_t i = 0u; i < kPtrTableCap; ++i) // PROBE-MEM3
    { // PROBE-MEM3
        const size_t idx = (pStart + i) & kPtrTableMask; // PROBE-MEM3
        void *const cur = s_ptrTable[idx].ptr; // PROBE-MEM3
        if (cur == nullptr) // PROBE-MEM3
        { // PROBE-MEM3
            if (liveCnt < (kPtrTableCap * 3u) / 4u) // PROBE-MEM3b
                ptrIdx = idx; // PROBE-MEM3b
            break; // PROBE-MEM3
        } // PROBE-MEM3
        if (cur == p) // PROBE-MEM3b
        { // PROBE-MEM3
            ptrIdx = idx; // PROBE-MEM3
            break; // PROBE-MEM3
        } // PROBE-MEM3
    } // PROBE-MEM3

    if (ptrIdx == kPtrTableCap) // PROBE-MEM3
    { // PROBE-MEM3
        ++s_siteDrop; // PROBE-MEM3
    } // PROBE-MEM3
    else // PROBE-MEM3
    { // PROBE-MEM3
        const bool isNewPtr = (s_ptrTable[ptrIdx].ptr != p); // PROBE-MEM3
        if (!isNewPtr) // PROBE-MEM3
        { // PROBE-MEM3
            const uint32_t oldSite = s_ptrTable[ptrIdx].site; // PROBE-MEM3
            const size_t oldSz = s_ptrTable[ptrIdx].size; // PROBE-MEM3
            s_siteTable[oldSite].liveBytes = (s_siteTable[oldSite].liveBytes >= oldSz) ? (s_siteTable[oldSite].liveBytes - oldSz) : 0ull; // PROBE-MEM3
            if (s_siteTable[oldSite].liveCnt > 0u) // PROBE-MEM3
                --s_siteTable[oldSite].liveCnt; // PROBE-MEM3
            s_siteTrackedBytes = (s_siteTrackedBytes >= oldSz) ? (s_siteTrackedBytes - oldSz) : 0ull; // PROBE-MEM3
        } // PROBE-MEM3
        s_ptrTable[ptrIdx] = PtrSlot{p, sz, static_cast<uint32_t>(siteIdx)}; // PROBE-MEM3
        s_siteTable[siteIdx].liveBytes += sz; // PROBE-MEM3
        ++s_siteTable[siteIdx].liveCnt; // PROBE-MEM3
        ++s_siteTable[siteIdx].allocs; // PROBE-MEM3
        s_siteTrackedBytes += sz; // PROBE-MEM3
        if (isNewPtr) // PROBE-MEM3
            s_siteLiveCntAtomic.fetch_add(1u, std::memory_order_release); // PROBE-MEM3
    } // PROBE-MEM3
    ReleaseSRWLockExclusive(&s_siteLock); // PROBE-MEM3
    t_inAllocHook = false; // PROBE-MEM3
} // PROBE-MEM3

void onSiteFree(void *p) noexcept // PROBE-MEM3
{ // PROBE-MEM3
    if (!p || s_siteLiveCntAtomic.load(std::memory_order_acquire) == 0u) // PROBE-MEM3
        return; // PROBE-MEM3
    const size_t pStart = hashPtr(p); // PROBE-MEM3
    AcquireSRWLockExclusive(&s_siteLock); // PROBE-MEM3
    for (size_t i = 0u; i < kPtrTableCap; ++i) // PROBE-MEM3
    { // PROBE-MEM3
        const size_t idx = (pStart + i) & kPtrTableMask; // PROBE-MEM3
        void *const cur = s_ptrTable[idx].ptr; // PROBE-MEM3
        if (cur == nullptr) // PROBE-MEM3
            break; // PROBE-MEM3
        if (cur == p) // PROBE-MEM3
        { // PROBE-MEM3
            const uint32_t siteIdx = s_ptrTable[idx].site; // PROBE-MEM3
            const size_t sz = s_ptrTable[idx].size; // PROBE-MEM3
            s_siteTable[siteIdx].liveBytes = (s_siteTable[siteIdx].liveBytes >= sz) ? (s_siteTable[siteIdx].liveBytes - sz) : 0ull; // PROBE-MEM3
            if (s_siteTable[siteIdx].liveCnt > 0u) // PROBE-MEM3
                --s_siteTable[siteIdx].liveCnt; // PROBE-MEM3
            s_siteTrackedBytes = (s_siteTrackedBytes >= sz) ? (s_siteTrackedBytes - sz) : 0ull; // PROBE-MEM3
            s_siteLiveCntAtomic.fetch_sub(1u, std::memory_order_release); // PROBE-MEM3
            size_t hole = idx; // PROBE-MEM3b
            for (size_t j = (hole + 1u) & kPtrTableMask; s_ptrTable[j].ptr != nullptr; j = (j + 1u) & kPtrTableMask) // PROBE-MEM3b
            { // PROBE-MEM3b
                const size_t h = hashPtr(s_ptrTable[j].ptr); // PROBE-MEM3b
                const bool inRange = (hole < j) ? (h > hole && h <= j) : (h > hole || h <= j); // PROBE-MEM3b
                if (!inRange) // PROBE-MEM3b
                { // PROBE-MEM3b
                    s_ptrTable[hole] = s_ptrTable[j]; // PROBE-MEM3b
                    hole = j; // PROBE-MEM3b
                } // PROBE-MEM3b
            } // PROBE-MEM3b
            s_ptrTable[hole] = PtrSlot{nullptr, 0u, 0u}; // PROBE-MEM3b
            break; // PROBE-MEM3
        } // PROBE-MEM3
    } // PROBE-MEM3
    ReleaseSRWLockExclusive(&s_siteLock); // PROBE-MEM3
} // PROBE-MEM3

void *allocImpl(size_t sz, size_t al, bool aligned, bool nothrow)
{
    const size_t req = sz ? sz : 1u;
    const size_t align = (al < sizeof(void *)) ? sizeof(void *) : al;
    for (;;)
    {
        void *p = aligned ? _aligned_malloc(req, align) : std::malloc(req);
        if (p)
        {
            onBigAlloc(p, sz);
            onSiteAlloc(p, sz); // PROBE-MEM3
            return p;
        }
        std::new_handler nh = std::get_new_handler();
        if (!nh)
        {
            if (nothrow) return nullptr;
            throw std::bad_alloc();
        }
        nh();
    }
}
} // namespace

void ps2xMemSiteDump() // PROBE-MEM3
{ // PROBE-MEM3
    if (!probeMemLogEnabled()) // PROBE-MEM3
        return; // PROBE-MEM3
    t_inAllocHook = true; // PROBE-MEM3
    SiteSlot top[12]{}; // PROBE-MEM3
    size_t topCnt = 0u; // PROBE-MEM3
    uint64_t trackedSnap = 0ull; // PROBE-MEM3
    uint64_t dropSnap = 0ull; // PROBE-MEM3

    AcquireSRWLockExclusive(&s_siteLock); // PROBE-MEM3
    trackedSnap = s_siteTrackedBytes; // PROBE-MEM3
    dropSnap = s_siteDrop; // PROBE-MEM3
    for (size_t i = 0u; i < kSiteTableCap; ++i) // PROBE-MEM3
    { // PROBE-MEM3
        if (s_siteTable[i].hash == 0ull || s_siteTable[i].liveBytes == 0ull) // PROBE-MEM3
            continue; // PROBE-MEM3
        if (topCnt < 12u) // PROBE-MEM3
        { // PROBE-MEM3
            top[topCnt++] = s_siteTable[i]; // PROBE-MEM3
        } // PROBE-MEM3
        else // PROBE-MEM3
        { // PROBE-MEM3
            size_t minIdx = 0u; // PROBE-MEM3
            for (size_t j = 1u; j < 12u; ++j) // PROBE-MEM3
            { // PROBE-MEM3
                if (top[j].liveBytes < top[minIdx].liveBytes) // PROBE-MEM3
                    minIdx = j; // PROBE-MEM3
            } // PROBE-MEM3
            if (s_siteTable[i].liveBytes > top[minIdx].liveBytes) // PROBE-MEM3
                top[minIdx] = s_siteTable[i]; // PROBE-MEM3
        } // PROBE-MEM3
    } // PROBE-MEM3
    ReleaseSRWLockExclusive(&s_siteLock); // PROBE-MEM3

    std::sort(top, top + topCnt, [](const SiteSlot &a, const SiteSlot &b) { return a.liveBytes > b.liveBytes; }); // PROBE-MEM3

    HANDLE proc = GetCurrentProcess(); // PROBE-MEM3
    alignas(SYMBOL_INFO) char symMem[sizeof(SYMBOL_INFO) + 256]{}; // PROBE-MEM3
    auto *sym = reinterpret_cast<SYMBOL_INFO *>(symMem); // PROBE-MEM3
    sym->SizeOfStruct = sizeof(SYMBOL_INFO); // PROBE-MEM3
    sym->MaxNameLen = 255u; // PROBE-MEM3

    for (size_t s = 0u; s < topCnt; ++s) // PROBE-MEM3
    { // PROBE-MEM3
        char stackBuf[512]; // PROBE-MEM3
        stackBuf[0] = '\0'; // PROBE-MEM3
        int pos = 0; // PROBE-MEM3
        AcquireSRWLockExclusive(&s_bigLock); // PROBE-MEM3
        if (!s_symInit) // PROBE-MEM3
        { // PROBE-MEM3
            s_symInit = true; // PROBE-MEM3
            SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS); // PROBE-MEM3
            SymInitialize(proc, nullptr, TRUE); // PROBE-MEM3
        } // PROBE-MEM3
        for (size_t i = 0u; i < 4u && top[s].frames[i] != nullptr && pos < static_cast<int>(sizeof(stackBuf)) - 4; ++i) // PROBE-MEM3
        { // PROBE-MEM3
            const DWORD64 addr = reinterpret_cast<DWORD64>(top[s].frames[i]); // PROBE-MEM3
            DWORD64 disp64 = 0ull; // PROBE-MEM3
            const bool hasSym = SymFromAddr(proc, addr, &disp64, sym) != FALSE; // PROBE-MEM3
            IMAGEHLP_LINE64 line{}; // PROBE-MEM3
            line.SizeOfStruct = sizeof(line); // PROBE-MEM3
            DWORD disp32 = 0u; // PROBE-MEM3
            const bool hasLine = SymGetLineFromAddr64(proc, addr, &disp32, &line) != FALSE; // PROBE-MEM3
            const char *fn = hasSym ? sym->Name : "?"; // PROBE-MEM3
            int wrote = 0; // PROBE-MEM3
            if (hasLine) // PROBE-MEM3
                wrote = std::snprintf(stackBuf + pos, sizeof(stackBuf) - pos, "%s%s(%s:%lu)", // PROBE-MEM3
                                      (i > 0u) ? " <- " : "", fn, baseName(line.FileName), static_cast<unsigned long>(line.LineNumber)); // PROBE-MEM3
            else // PROBE-MEM3
                wrote = std::snprintf(stackBuf + pos, sizeof(stackBuf) - pos, "%s%s+0x%llx", // PROBE-MEM3
                                      (i > 0u) ? " <- " : "", fn, static_cast<unsigned long long>(hasSym ? disp64 : addr)); // PROBE-MEM3
            if (wrote <= 0) // PROBE-MEM3
                break; // PROBE-MEM3
            pos = std::min<int>(pos + wrote, static_cast<int>(sizeof(stackBuf)) - 1); // PROBE-MEM3
        } // PROBE-MEM3
        ReleaseSRWLockExclusive(&s_bigLock); // PROBE-MEM3
        ps2xSafeLog("[mem] site: live=%.1fMB cnt=%u allocs=%u stack=%s\n", // PROBE-MEM3
                    static_cast<double>(top[s].liveBytes) / (1024.0 * 1024.0), // PROBE-MEM3
                    top[s].liveCnt, top[s].allocs, stackBuf); // PROBE-MEM3
    } // PROBE-MEM3
    ps2xSafeLog("[mem] sites: tracked=%.1fMB min=%zu drop=%llu\n", // PROBE-MEM3
                static_cast<double>(trackedSnap) / (1024.0 * 1024.0), // PROBE-MEM3
                probeSiteMinBytes(), // PROBE-MEM3
                static_cast<unsigned long long>(dropSnap)); // PROBE-MEM3
    t_inAllocHook = false; // PROBE-MEM3
} // PROBE-MEM3

void *operator new(std::size_t sz) { return allocImpl(sz, 0u, false, false); }
void *operator new[](std::size_t sz) { return allocImpl(sz, 0u, false, false); }
void *operator new(std::size_t sz, const std::nothrow_t &) noexcept { return allocImpl(sz, 0u, false, true); }
void *operator new[](std::size_t sz, const std::nothrow_t &) noexcept { return allocImpl(sz, 0u, false, true); }
void *operator new(std::size_t sz, std::align_val_t al) { return allocImpl(sz, static_cast<size_t>(al), true, false); }
void *operator new[](std::size_t sz, std::align_val_t al) { return allocImpl(sz, static_cast<size_t>(al), true, false); }
void *operator new(std::size_t sz, std::align_val_t al, const std::nothrow_t &) noexcept { return allocImpl(sz, static_cast<size_t>(al), true, true); }
void *operator new[](std::size_t sz, std::align_val_t al, const std::nothrow_t &) noexcept { return allocImpl(sz, static_cast<size_t>(al), true, true); }

void operator delete(void *p) noexcept { onBigFree(p); onSiteFree(p); std::free(p); } // PROBE-MEM3
void operator delete[](void *p) noexcept { onBigFree(p); onSiteFree(p); std::free(p); } // PROBE-MEM3
void operator delete(void *p, std::size_t) noexcept { onBigFree(p); onSiteFree(p); std::free(p); } // PROBE-MEM3
void operator delete[](void *p, std::size_t) noexcept { onBigFree(p); onSiteFree(p); std::free(p); } // PROBE-MEM3
void operator delete(void *p, const std::nothrow_t &) noexcept { onBigFree(p); onSiteFree(p); std::free(p); } // PROBE-MEM3
void operator delete[](void *p, const std::nothrow_t &) noexcept { onBigFree(p); onSiteFree(p); std::free(p); } // PROBE-MEM3
void operator delete(void *p, std::align_val_t) noexcept { onBigFree(p); onSiteFree(p); _aligned_free(p); } // PROBE-MEM3
void operator delete[](void *p, std::align_val_t) noexcept { onBigFree(p); onSiteFree(p); _aligned_free(p); } // PROBE-MEM3
void operator delete(void *p, std::size_t, std::align_val_t) noexcept { onBigFree(p); onSiteFree(p); _aligned_free(p); } // PROBE-MEM3
void operator delete[](void *p, std::size_t, std::align_val_t) noexcept { onBigFree(p); onSiteFree(p); _aligned_free(p); } // PROBE-MEM3
void operator delete(void *p, std::align_val_t, const std::nothrow_t &) noexcept { onBigFree(p); onSiteFree(p); _aligned_free(p); } // PROBE-MEM3
void operator delete[](void *p, std::align_val_t, const std::nothrow_t &) noexcept { onBigFree(p); onSiteFree(p); _aligned_free(p); } // PROBE-MEM3
#endif
