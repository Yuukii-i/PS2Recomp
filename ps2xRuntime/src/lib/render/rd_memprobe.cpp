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
        MEMORY_BASIC_INFORMATION mbi{};
        uintptr_t addr = 0u;
        uint64_t privBytes = 0u, mappedBytes = 0u, imageBytes = 0u;
        uint32_t bigPrivCnt = 0u;
        uint64_t bigPrivBytes = 0u;
        std::vector<uint64_t> bigSizes;
        PVOID curPrivBase = nullptr;
        uint64_t curPrivAllocBytes = 0u;
        auto flushPrivAlloc = [&]() {
            if (curPrivAllocBytes >= (16ull << 20))
            {
                ++bigPrivCnt;
                bigPrivBytes += curPrivAllocBytes;
                bigSizes.push_back(curPrivAllocBytes);
            }
            curPrivBase = nullptr;
            curPrivAllocBytes = 0u;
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

void *operator new(std::size_t sz) { return allocImpl(sz, 0u, false, false); }
void *operator new[](std::size_t sz) { return allocImpl(sz, 0u, false, false); }
void *operator new(std::size_t sz, const std::nothrow_t &) noexcept { return allocImpl(sz, 0u, false, true); }
void *operator new[](std::size_t sz, const std::nothrow_t &) noexcept { return allocImpl(sz, 0u, false, true); }
void *operator new(std::size_t sz, std::align_val_t al) { return allocImpl(sz, static_cast<size_t>(al), true, false); }
void *operator new[](std::size_t sz, std::align_val_t al) { return allocImpl(sz, static_cast<size_t>(al), true, false); }
void *operator new(std::size_t sz, std::align_val_t al, const std::nothrow_t &) noexcept { return allocImpl(sz, static_cast<size_t>(al), true, true); }
void *operator new[](std::size_t sz, std::align_val_t al, const std::nothrow_t &) noexcept { return allocImpl(sz, static_cast<size_t>(al), true, true); }

void operator delete(void *p) noexcept { onBigFree(p); std::free(p); }
void operator delete[](void *p) noexcept { onBigFree(p); std::free(p); }
void operator delete(void *p, std::size_t) noexcept { onBigFree(p); std::free(p); }
void operator delete[](void *p, std::size_t) noexcept { onBigFree(p); std::free(p); }
void operator delete(void *p, const std::nothrow_t &) noexcept { onBigFree(p); std::free(p); }
void operator delete[](void *p, const std::nothrow_t &) noexcept { onBigFree(p); std::free(p); }
void operator delete(void *p, std::align_val_t) noexcept { onBigFree(p); _aligned_free(p); }
void operator delete[](void *p, std::align_val_t) noexcept { onBigFree(p); _aligned_free(p); }
void operator delete(void *p, std::size_t, std::align_val_t) noexcept { onBigFree(p); _aligned_free(p); }
void operator delete[](void *p, std::size_t, std::align_val_t) noexcept { onBigFree(p); _aligned_free(p); }
void operator delete(void *p, std::align_val_t, const std::nothrow_t &) noexcept { onBigFree(p); _aligned_free(p); }
void operator delete[](void *p, std::align_val_t, const std::nothrow_t &) noexcept { onBigFree(p); _aligned_free(p); }
#endif
