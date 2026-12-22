// DEV-TP1: A/B replay harness for lean vs copy vs table function benchmarks
#include "ps2_runtime.h"
#include "ps2_runtime_macros.h"
#include "ps2_dcall.h"
#include "ps2_syscalls.h"
#include "ps2_stubs.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

extern void ps2xSafeLog(const char *fmt, ...); // DEV-TP1
extern thread_local bool g_ps2xSuppressCheckpoint; // DEV-TP1
extern bool g_nativePose; // NATIVE-POSE1
extern bool g_nativeSkin; // NATIVE-SKIN1
extern bool g_nativeDraw; // NATIVE-DRAW1
void samplePose_native(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime); // NATIVE-POSE1
void skinBlock_native(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime);  // NATIVE-SKIN1
void drawSetup_native(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime);  // NATIVE-DRAW1

using Fn = PS2Runtime::RecompiledFunction; // DEV-TP1

struct LeanAbEntry // DEV-TP1
{
    uint32_t pc;
    Fn copy;
    Fn lean;
};

struct NativeAbEntry // NATIVE-POSE1
{
    uint32_t pc;
    Fn fn;
    bool ignoreScratchpad; // NATIVE-SKIN1
};

static const NativeAbEntry kNativeAb[] = { // NATIVE-POSE1
    {0x003AAFA8u, &samplePose_native, false},
    {0x003BA2A0u, &skinBlock_native, true}, // NATIVE-SKIN1
    {0x003BBB50u, &drawSetup_native, false}, // NATIVE-DRAW1
};

#if __has_include("../../../../../logs/lean/lean_ab_funcs.inc")
#include "../../../../../logs/lean/lean_ab_funcs.inc"
constexpr bool kHasLeanAbInc = true; // DEV-TP1
#else
static const LeanAbEntry kLeanAb[] = {{0u, nullptr, nullptr}}; // DEV-TP1
constexpr bool kHasLeanAbInc = false; // DEV-TP1
#endif

namespace
{

constexpr size_t kUndoBlockBytes = 64u;
constexpr uint32_t kMaxReportedDiffs = 8u;
constexpr size_t kTimingRounds = 9u;

struct UndoBlock
{
    uint32_t offset = 0u;
    uint8_t data[kUndoBlockBytes]{};
};

struct CaptureData
{
    uint32_t pc = 0u;
    uint32_t capIdx = 0u;
    R5900Context initCtx{};
    std::vector<uint8_t> initScratch;
    std::vector<uint8_t> initRam;
    std::vector<uint8_t> initVu0Code; // NATIVE-SKIN1C
    std::vector<uint8_t> initVu0Data; // NATIVE-SKIN1C
};

bool loadCaptureFile(const std::filesystem::path &path, uint32_t fallbackIdx, CaptureData &out)
{
    FILE *f = std::fopen(path.string().c_str(), "rb");
    if (!f)
    {
        return false;
    }

    char magic[8]{};
    uint32_t pc = 0u;
    uint32_t ctxSize = 0u;
    if (std::fread(magic, 1u, sizeof(magic), f) != sizeof(magic) ||
        std::fread(&pc, sizeof(pc), 1u, f) != 1u ||
        std::fread(&ctxSize, sizeof(ctxSize), 1u, f) != 1u)
    {
        std::fclose(f);
        return false;
    }

    const bool isV1 = (std::memcmp(magic, "AE3CAP1\0", 8u) == 0); // NATIVE-SKIN1C
    const bool isV2 = (std::memcmp(magic, "AE3CAP2\0", 8u) == 0); // NATIVE-SKIN1C
    if ((!isV1 && !isV2) || ctxSize != sizeof(R5900Context))
    {
        std::fclose(f);
        return false;
    }

    out.pc = pc;
    out.initScratch.resize(PS2_SCRATCHPAD_SIZE);
    out.initRam.resize(PS2_RAM_SIZE);
    out.initVu0Code.clear(); // NATIVE-SKIN1C
    out.initVu0Data.clear(); // NATIVE-SKIN1C

    if (std::fread(&out.initCtx, 1u, sizeof(R5900Context), f) != sizeof(R5900Context) ||
        std::fread(out.initScratch.data(), 1u, PS2_SCRATCHPAD_SIZE, f) != PS2_SCRATCHPAD_SIZE ||
        std::fread(out.initRam.data(), 1u, PS2_RAM_SIZE, f) != PS2_RAM_SIZE)
    {
        std::fclose(f);
        return false;
    }

    if (isV2) // NATIVE-SKIN1C
    {
        out.initVu0Code.resize(PS2_VU0_CODE_SIZE);
        out.initVu0Data.resize(PS2_VU0_DATA_SIZE);
        if (std::fread(out.initVu0Code.data(), 1u, PS2_VU0_CODE_SIZE, f) != PS2_VU0_CODE_SIZE ||
            std::fread(out.initVu0Data.data(), 1u, PS2_VU0_DATA_SIZE, f) != PS2_VU0_DATA_SIZE)
        {
            std::fclose(f);
            return false;
        }
    }
    std::fclose(f);

    out.capIdx = fallbackIdx;
    const std::string stem = path.stem().string();
    const size_t underscore = stem.rfind('_');
    if (underscore != std::string::npos && underscore + 1u < stem.size())
    {
        char *endPtr = nullptr;
        const unsigned long parsed = std::strtoul(stem.c_str() + underscore + 1u, &endPtr, 10);
        if (endPtr != stem.c_str() + underscore + 1u && *endPtr == '\0')
        {
            out.capIdx = static_cast<uint32_t>(parsed);
        }
    }
    return true;
}

const LeanAbEntry *findRegisteredEntry(uint32_t pc)
{
    constexpr size_t count = sizeof(kLeanAb) / sizeof(kLeanAb[0]);
    for (size_t i = 0u; i < count; ++i)
    {
        if (kLeanAb[i].pc != 0u && kLeanAb[i].pc == pc)
        {
            return &kLeanAb[i];
        }
    }
    return nullptr;
}

const NativeAbEntry *findNativeEntry(uint32_t pc) // NATIVE-POSE1
{
    constexpr size_t count = sizeof(kNativeAb) / sizeof(kNativeAb[0]);
    for (size_t i = 0u; i < count; ++i)
    {
        if (kNativeAb[i].pc != 0u && kNativeAb[i].pc == pc)
        {
            return &kNativeAb[i];
        }
    }
    return nullptr;
}

uint32_t compareVariantResult(const char *variantName,
                                const R5900Context &refCtx,
                                const std::vector<uint8_t> &refScratch,
                                const std::vector<uint8_t> &refRam,
                                const R5900Context &gotCtx,
                                const uint8_t *gotScratch,
                                const uint8_t *gotRam,
                                uint32_t &reportedCount)
{
    uint32_t diffs = 0u;
    auto reportDiff = [&](const char *what, uint64_t a, uint64_t b) {
        ++diffs;
        if (reportedCount < kMaxReportedDiffs)
        {
            ++reportedCount;
            ps2xSafeLog("[leanab] diff(%s) %s: table=0x%llx got=0x%llx\n",
                        variantName, what,
                        static_cast<unsigned long long>(a),
                        static_cast<unsigned long long>(b));
        }
    };
    auto reportDiff128 = [&](const char *what, int idx, const void *pa, const void *pb) {
        ++diffs;
        if (reportedCount < kMaxReportedDiffs)
        {
            ++reportedCount;
            uint64_t a[2]{};
            uint64_t b[2]{};
            std::memcpy(a, pa, 16u);
            std::memcpy(b, pb, 16u);
            ps2xSafeLog("[leanab] diff(%s) %s%d: table=%016llx_%016llx got=%016llx_%016llx\n",
                        variantName, what, idx,
                        static_cast<unsigned long long>(a[1]), static_cast<unsigned long long>(a[0]),
                        static_cast<unsigned long long>(b[1]), static_cast<unsigned long long>(b[0]));
        }
    };

    if (refCtx.pc != gotCtx.pc)
    {
        reportDiff("pc", refCtx.pc, gotCtx.pc);
    }
    for (int i = 0; i < 32; ++i)
    {
        if (std::memcmp(&refCtx.r[i], &gotCtx.r[i], 16u) != 0)
        {
            reportDiff128("r", i, &refCtx.r[i], &gotCtx.r[i]);
        }
    }
    if (refCtx.hi != gotCtx.hi) reportDiff("hi", refCtx.hi, gotCtx.hi);
    if (refCtx.lo != gotCtx.lo) reportDiff("lo", refCtx.lo, gotCtx.lo);
    if (refCtx.hi1 != gotCtx.hi1) reportDiff("hi1", refCtx.hi1, gotCtx.hi1);
    if (refCtx.lo1 != gotCtx.lo1) reportDiff("lo1", refCtx.lo1, gotCtx.lo1);
    if (refCtx.sa != gotCtx.sa) reportDiff("sa", refCtx.sa, gotCtx.sa);

    for (int i = 0; i < 32; ++i)
    {
        uint32_t a = 0u, b = 0u;
        std::memcpy(&a, &refCtx.f[i], 4u);
        std::memcpy(&b, &gotCtx.f[i], 4u);
        if (a != b)
        {
            char name[16]{};
            std::snprintf(name, sizeof(name), "f%d", i);
            reportDiff(name, a, b);
        }
    }
    if (refCtx.fcr31 != gotCtx.fcr31)
    {
        reportDiff("fcr31", refCtx.fcr31, gotCtx.fcr31);
    }
    {
        uint32_t a = 0u, b = 0u;
        std::memcpy(&a, &refCtx.f_acc, 4u);
        std::memcpy(&b, &gotCtx.f_acc, 4u);
        if (a != b)
        {
            reportDiff("f_acc", a, b);
        }
    }

    for (int i = 0; i < 32; ++i)
    {
        if (std::memcmp(&refCtx.vu0_vf[i], &gotCtx.vu0_vf[i], 16u) != 0)
        {
            reportDiff128("vu0_vf", i, &refCtx.vu0_vf[i], &gotCtx.vu0_vf[i]);
        }
    }
    for (int i = 0; i < 16; ++i)
    {
        if (refCtx.vi[i] != gotCtx.vi[i])
        {
            char name[16]{};
            std::snprintf(name, sizeof(name), "vi%d", i);
            reportDiff(name, refCtx.vi[i], gotCtx.vi[i]);
        }
    }
    if (std::memcmp(&refCtx.vu0_acc, &gotCtx.vu0_acc, 16u) != 0)
    {
        reportDiff128("vu0_acc", 0, &refCtx.vu0_acc, &gotCtx.vu0_acc);
    }
    if (refCtx.vu0_status != gotCtx.vu0_status) reportDiff("vu0_status", refCtx.vu0_status, gotCtx.vu0_status);
    if (refCtx.vu0_mac_flags != gotCtx.vu0_mac_flags) reportDiff("vu0_mac_flags", refCtx.vu0_mac_flags, gotCtx.vu0_mac_flags);
    if (refCtx.vu0_clip_flags != gotCtx.vu0_clip_flags) reportDiff("vu0_clip_flags", refCtx.vu0_clip_flags, gotCtx.vu0_clip_flags);
    if (refCtx.vu0_clip_flags2 != gotCtx.vu0_clip_flags2) reportDiff("vu0_clip_flags2", refCtx.vu0_clip_flags2, gotCtx.vu0_clip_flags2);
    {
        uint32_t a = 0u, b = 0u;
        std::memcpy(&a, &refCtx.vu0_q, 4u);
        std::memcpy(&b, &gotCtx.vu0_q, 4u);
        if (a != b)
        {
            reportDiff("vu0_q", a, b);
        }
    }

    auto compareMemory = [&](const char *region, const uint8_t *refBuf, const uint8_t *gotBuf, uint32_t sizeBytes) {
        for (uint32_t off = 0u; off + 64u <= sizeBytes; off += 64u)
        {
            if (std::memcmp(refBuf + off, gotBuf + off, 64u) != 0)
            {
                for (uint32_t w = 0u; w < 64u; w += 4u)
                {
                    uint32_t a = 0u, b = 0u;
                    std::memcpy(&a, refBuf + off + w, 4u);
                    std::memcpy(&b, gotBuf + off + w, 4u);
                    if (a != b)
                    {
                        char name[32]{};
                        std::snprintf(name, sizeof(name), "%s@0x%08x", region, off + w);
                        reportDiff(name, a, b);
                    }
                }
            }
        }
    };

    compareMemory("scratch", refScratch.data(), gotScratch, PS2_SCRATCHPAD_SIZE);
    compareMemory("ram", refRam.data(), gotRam, PS2_RAM_SIZE);
    return diffs;
}

uint32_t compareNativeResult(const R5900Context &initCtx,
                             const R5900Context &refCtx,
                             const std::vector<uint8_t> &refScratch,
                             const std::vector<uint8_t> &refRam,
                             const R5900Context &gotCtx,
                             const uint8_t *gotScratch,
                             const uint8_t *gotRam,
                             bool ignoreScratchpad,
                             uint32_t &reportedCount,
                             uint32_t &scratchRegsOut,
                             uint32_t &sprDiffsOut) // NATIVE-POSE1, NATIVE-SKIN1
{
    uint32_t diffs = 0u;
    uint32_t scratchRegs = 0u;
    uint32_t sprDiffs = 0u;

    auto reportDiff = [&](const char *what, uint64_t a, uint64_t b) {
        ++diffs;
        if (reportedCount < kMaxReportedDiffs)
        {
            ++reportedCount;
            ps2xSafeLog("[leanab] diff(native) %s: table=0x%llx got=0x%llx\n",
                        what,
                        static_cast<unsigned long long>(a),
                        static_cast<unsigned long long>(b));
        }
    };
    auto reportDiff128 = [&](const char *what, int idx, const void *pa, const void *pb) {
        ++diffs;
        if (reportedCount < kMaxReportedDiffs)
        {
            ++reportedCount;
            uint64_t a[2]{};
            uint64_t b[2]{};
            std::memcpy(a, pa, 16u);
            std::memcpy(b, pb, 16u);
            ps2xSafeLog("[leanab] diff(native) %s%d: table=%016llx_%016llx got=%016llx_%016llx\n",
                        what, idx,
                        static_cast<unsigned long long>(a[1]), static_cast<unsigned long long>(a[0]),
                        static_cast<unsigned long long>(b[1]), static_cast<unsigned long long>(b[0]));
        }
    };

    if (refCtx.pc != gotCtx.pc)
    {
        reportDiff("pc", refCtx.pc, gotCtx.pc);
    }

    for (int i = 0; i < 32; ++i)
    {
        if (i == 2) // NATIVE-SKIN1: compare only low 64 bits of r2; upper half -> scratchregs
        {
            uint64_t aLo = 0u, aHi = 0u, bLo = 0u, bHi = 0u;
            std::memcpy(&aLo, &refCtx.r[2], 8u);
            std::memcpy(&bLo, &gotCtx.r[2], 8u);
            std::memcpy(&aHi, reinterpret_cast<const uint8_t *>(&refCtx.r[2]) + 8u, 8u);
            std::memcpy(&bHi, reinterpret_cast<const uint8_t *>(&gotCtx.r[2]) + 8u, 8u);
            if (aLo != bLo)
            {
                reportDiff("r2_lo", aLo, bLo);
            }
            if (aHi != bHi)
            {
                ++scratchRegs;
            }
            continue;
        }
        const bool isPreservedOrRet = (i >= 16 && i <= 23) || (i >= 28 && i <= 31);
        if (std::memcmp(&refCtx.r[i], &gotCtx.r[i], 16u) != 0)
        {
            if (isPreservedOrRet)
            {
                reportDiff128("r", i, &refCtx.r[i], &gotCtx.r[i]);
            }
            else
            {
                ++scratchRegs;
            }
        }
    }

    if (refCtx.hi != gotCtx.hi) ++scratchRegs;
    if (refCtx.lo != gotCtx.lo) ++scratchRegs;
    if (refCtx.hi1 != gotCtx.hi1) ++scratchRegs;
    if (refCtx.lo1 != gotCtx.lo1) ++scratchRegs;
    if (refCtx.sa != gotCtx.sa) ++scratchRegs;

    for (int i = 0; i < 32; ++i)
    {
        uint32_t a = 0u, b = 0u;
        std::memcpy(&a, &refCtx.f[i], 4u);
        std::memcpy(&b, &gotCtx.f[i], 4u);
        if (a != b)
        {
            if (i >= 20)
            {
                char name[16]{};
                std::snprintf(name, sizeof(name), "f%d", i);
                reportDiff(name, a, b);
            }
            else
            {
                ++scratchRegs;
            }
        }
    }

    if (refCtx.fcr31 != gotCtx.fcr31) ++scratchRegs;
    {
        uint32_t a = 0u, b = 0u;
        std::memcpy(&a, &refCtx.f_acc, 4u);
        std::memcpy(&b, &gotCtx.f_acc, 4u);
        if (a != b) ++scratchRegs;
    }

    for (int i = 0; i < 32; ++i)
    {
        if (std::memcmp(&refCtx.vu0_vf[i], &gotCtx.vu0_vf[i], 16u) != 0) ++scratchRegs;
    }
    for (int i = 0; i < 16; ++i)
    {
        if (refCtx.vi[i] != gotCtx.vi[i]) ++scratchRegs;
    }
    if (std::memcmp(&refCtx.vu0_acc, &gotCtx.vu0_acc, 16u) != 0) ++scratchRegs;
    if (refCtx.vu0_status != gotCtx.vu0_status) ++scratchRegs;
    if (refCtx.vu0_mac_flags != gotCtx.vu0_mac_flags) ++scratchRegs;
    if (refCtx.vu0_clip_flags != gotCtx.vu0_clip_flags) ++scratchRegs;
    if (refCtx.vu0_clip_flags2 != gotCtx.vu0_clip_flags2) ++scratchRegs;
    {
        uint32_t a = 0u, b = 0u;
        std::memcpy(&a, &refCtx.vu0_q, 4u);
        std::memcpy(&b, &gotCtx.vu0_q, 4u);
        if (a != b) ++scratchRegs;
    }

    for (uint32_t off = 0u; off + 64u <= PS2_SCRATCHPAD_SIZE; off += 64u)
    {
        if (std::memcmp(refScratch.data() + off, gotScratch + off, 64u) != 0)
        {
            for (uint32_t w = 0u; w < 64u; w += 4u)
            {
                uint32_t a = 0u, b = 0u;
                std::memcpy(&a, refScratch.data() + off + w, 4u);
                std::memcpy(&b, gotScratch + off + w, 4u);
                if (a != b)
                {
                    if (ignoreScratchpad) // NATIVE-SKIN1
                    {
                        ++sprDiffs;
                    }
                    else
                    {
                        char name[32]{};
                        std::snprintf(name, sizeof(name), "scratch@0x%08x", off + w);
                        reportDiff(name, a, b);
                    }
                }
            }
        }
    }

    const uint32_t entrySp = static_cast<uint32_t>(_mm_extract_epi32(initCtx.r[29], 0));
    const uint32_t skipHi = entrySp & PS2_RAM_MASK;
    const uint32_t skipLo = (skipHi >= 0x1000u) ? (skipHi - 0x1000u) : 0u;

    for (uint32_t off = 0u; off + 64u <= PS2_RAM_SIZE; off += 64u)
    {
        if (std::memcmp(refRam.data() + off, gotRam + off, 64u) != 0)
        {
            for (uint32_t w = 0u; w < 64u; w += 4u)
            {
                const uint32_t addrOff = off + w;
                if (addrOff >= skipLo && addrOff < skipHi)
                {
                    continue;
                }
                uint32_t a = 0u, b = 0u;
                std::memcpy(&a, refRam.data() + addrOff, 4u);
                std::memcpy(&b, gotRam + addrOff, 4u);
                if (a != b)
                {
                    char name[32]{};
                    std::snprintf(name, sizeof(name), "ram@0x%08x", addrOff);
                    reportDiff(name, a, b);
                }
            }
        }
    }

    scratchRegsOut = scratchRegs;
    sprDiffsOut = sprDiffs;
    return diffs;
}

double median9(std::array<double, kTimingRounds> values)
{
    std::sort(values.begin(), values.end());
    return values[kTimingRounds / 2u];
}

} // namespace

void ps2xLeanAbRun(PS2Runtime &rt) // DEV-TP1
{
    const char *dirEnv = std::getenv("PS2X_LEANAB");
    if (!dirEnv || dirEnv[0] == '\0')
    {
        return;
    }

    if (!kHasLeanAbInc)
    {
        ps2xSafeLog("[leanab] no lean_ab_funcs.inc found; using empty registry\n");
    }

    {
        const char *rtz = std::getenv("PS2X_EE_RTZ");
        if (!(rtz && rtz[0] == '0'))
        {
            _mm_setcsr(_mm_getcsr() | 0x6000u);
        }
    }

    std::vector<std::filesystem::path> capFiles;
    std::error_code ec;
    for (const auto &entry : std::filesystem::directory_iterator(dirEnv, ec))
    {
        if (entry.is_regular_file(ec) && entry.path().extension() == ".bin")
        {
            capFiles.push_back(entry.path());
        }
    }
    std::sort(capFiles.begin(), capFiles.end());

    const bool prevSuppress = g_ps2xSuppressCheckpoint;
    g_ps2xSuppressCheckpoint = true;
    const bool prevNativePose = g_nativePose; // NATIVE-POSE1
    const bool prevNativeSkin = g_nativeSkin; // NATIVE-SKIN1
    const bool prevNativeDraw = g_nativeDraw; // NATIVE-DRAW1
    g_nativePose = false;
    g_nativeSkin = false;
    g_nativeDraw = false;

    uint8_t *const rdram = rt.memory().getRDRAM();
    uint8_t *const scratch = rt.memory().getScratchpad();
    uint8_t *const vu0Code = rt.memory().getVU0Code(); // NATIVE-SKIN1C
    uint8_t *const vu0Data = rt.memory().getVU0Data(); // NATIVE-SKIN1C

    auto restoreVu0 = [&](const CaptureData &cap) { // NATIVE-SKIN1C
        if (!cap.initVu0Data.empty() && vu0Data)
        {
            std::memcpy(vu0Data, cap.initVu0Data.data(), PS2_VU0_DATA_SIZE);
        }
        if (!cap.initVu0Code.empty() && vu0Code)
        {
            if (std::memcmp(vu0Code, cap.initVu0Code.data(), PS2_VU0_CODE_SIZE) != 0)
            {
                std::memcpy(vu0Code, cap.initVu0Code.data(), PS2_VU0_CODE_SIZE);
                rt.memory().markVU0CodeModified();
            }
        }
    };

    uint32_t comparedCount = 0u; // NATIVE-SKIN1C
    uint32_t skippedCount = 0u; // NATIVE-SKIN1C

    for (size_t fileIdx = 0u; fileIdx < capFiles.size(); ++fileIdx)
    {
        CaptureData cap;
        if (!loadCaptureFile(capFiles[fileIdx], static_cast<uint32_t>(fileIdx), cap))
        {
            ps2xSafeLog("[leanab] skipped file=%s: failed to load capture\n",
                        capFiles[fileIdx].filename().string().c_str()); // NATIVE-SKIN1C
            ++skippedCount; // NATIVE-SKIN1C
            continue;
        }

        if (const NativeAbEntry *nativeReg = findNativeEntry(cap.pc)) // NATIVE-POSE1
        {
            if (cap.pc == 0x003BA2A0u && (cap.initVu0Code.empty() || cap.initVu0Data.empty())) // NATIVE-SKIN1C
            {
                ps2xSafeLog("[leanab] skipped cap=%u: no VU0 memory in file\n", cap.capIdx);
                ++skippedCount;
                continue;
            }

            const Fn tableFn = rt.lookupFunction(cap.pc);
            if (!tableFn || !nativeReg->fn)
            {
                ps2xSafeLog("[leanab] native pc=0x%08x cap=%u skipped (missing fn pointer)\n", cap.pc, cap.capIdx);
                ++skippedCount; // NATIVE-SKIN1C
                continue;
            }

            const uint32_t entryRa = static_cast<uint32_t>(_mm_extract_epi32(cap.initCtx.r[31], 0));

            auto resetDmaState = [&]() { // NATIVE-SKIN1B
                auto &io = rt.memory().m_ioRegisters;
                io[0x1000E000u] = 0x1u;
                io[0x1000E010u] = 0u;
                io[0x1000D000u] = 0u;
                io[0x1000D400u] = 0u;
                (void)rt.memory().consumeCompletedDmacCauses();
            };

            std::memcpy(rdram, cap.initRam.data(), PS2_RAM_SIZE);
            std::memcpy(scratch, cap.initScratch.data(), PS2_SCRATCHPAD_SIZE);
            restoreVu0(cap); // NATIVE-SKIN1C
            R5900Context tableCtx = cap.initCtx;
            g_acctPending = 0u;
            resetDmaState(); // NATIVE-SKIN1B
            tableFn(rdram, &tableCtx, &rt);

            R5900Context refCtx = tableCtx;
            std::vector<uint8_t> refScratch(scratch, scratch + PS2_SCRATCHPAD_SIZE);
            std::vector<uint8_t> refRam(rdram, rdram + PS2_RAM_SIZE);
            std::vector<uint8_t> refVu0Data; // NATIVE-SKIN1C
            if (vu0Data) // NATIVE-SKIN1C
            {
                refVu0Data.assign(vu0Data, vu0Data + PS2_VU0_DATA_SIZE);
            }

            std::vector<UndoBlock> ramUndo;
            for (uint32_t off = 0u; off + kUndoBlockBytes <= PS2_RAM_SIZE; off += kUndoBlockBytes)
            {
                if (std::memcmp(rdram + off, cap.initRam.data() + off, kUndoBlockBytes) != 0)
                {
                    UndoBlock blk;
                    blk.offset = off;
                    std::memcpy(blk.data, cap.initRam.data() + off, kUndoBlockBytes);
                    ramUndo.push_back(blk);
                }
            }
            std::vector<UndoBlock> scratchUndo;
            for (uint32_t off = 0u; off + kUndoBlockBytes <= PS2_SCRATCHPAD_SIZE; off += kUndoBlockBytes)
            {
                if (std::memcmp(scratch + off, cap.initScratch.data() + off, kUndoBlockBytes) != 0)
                {
                    UndoBlock blk;
                    blk.offset = off;
                    std::memcpy(blk.data, cap.initScratch.data() + off, kUndoBlockBytes);
                    scratchUndo.push_back(blk);
                }
            }

            if (cap.pc == 0x003BA2A0u) // NATIVE-SKIN1B
            {
                const uint32_t entrySp = static_cast<uint32_t>(_mm_extract_epi32(cap.initCtx.r[29], 0));
                const uint32_t skipHi = entrySp & PS2_RAM_MASK;
                const uint32_t skipLo = (skipHi >= 0x1000u) ? (skipHi - 0x1000u) : 0u;
                bool wroteNonStackRam = false;
                for (const UndoBlock &blk : ramUndo)
                {
                    for (uint32_t w = 0u; w < kUndoBlockBytes; w += 4u)
                    {
                        const uint32_t addrOff = blk.offset + w;
                        if (addrOff >= skipLo && addrOff < skipHi)
                        {
                            continue;
                        }
                        if (std::memcmp(refRam.data() + addrOff, cap.initRam.data() + addrOff, 4u) != 0)
                        {
                            wroteNonStackRam = true;
                            break;
                        }
                    }
                    if (wroteNonStackRam)
                    {
                        break;
                    }
                }
                if (!wroteNonStackRam)
                {
                    ps2xSafeLog("[leanab] reference wrote no RAM (pc=0x%08x cap=%u)\n", cap.pc, cap.capIdx);
                }
            }

            uint32_t reportedDiffs = 0u;
            uint32_t scratchRegs = 0u;
            uint32_t sprDiffs = 0u;
            std::memcpy(rdram, cap.initRam.data(), PS2_RAM_SIZE);
            std::memcpy(scratch, cap.initScratch.data(), PS2_SCRATCHPAD_SIZE);
            restoreVu0(cap); // NATIVE-SKIN1C
            R5900Context nativeCtx = cap.initCtx;
            g_acctPending = 0u;
            resetDmaState(); // NATIVE-SKIN1B
            nativeReg->fn(rdram, &nativeCtx, &rt);
            const uint32_t totalDiffs = compareNativeResult(cap.initCtx, refCtx, refScratch, refRam,
                                                            nativeCtx, scratch, rdram,
                                                            nativeReg->ignoreScratchpad,
                                                            reportedDiffs, scratchRegs, sprDiffs);

            uint32_t vu0DataDiffs = 0u; // NATIVE-SKIN1C
            if (vu0Data && refVu0Data.size() == PS2_VU0_DATA_SIZE)
            {
                for (uint32_t off = 0u; off + 4u <= PS2_VU0_DATA_SIZE; off += 4u)
                {
                    uint32_t a = 0u, b = 0u;
                    std::memcpy(&a, refVu0Data.data() + off, 4u);
                    std::memcpy(&b, vu0Data + off, 4u);
                    if (a != b)
                    {
                        ++vu0DataDiffs;
                    }
                }
            }

            if (refCtx.pc != entryRa)
            {
                ps2xSafeLog("[leanab] native pc=0x%08x cap=%u yield/jump ret=0x%08x ra=0x%08x (skip timing, diff=%u scratchregs=%u spr=%u vu0data=%u)\n",
                            cap.pc, cap.capIdx, refCtx.pc, entryRa, totalDiffs, scratchRegs, sprDiffs, vu0DataDiffs); // NATIVE-SKIN1C
                ++comparedCount; // NATIVE-SKIN1C
                continue;
            }

            std::memcpy(rdram, cap.initRam.data(), PS2_RAM_SIZE);
            std::memcpy(scratch, cap.initScratch.data(), PS2_SCRATCHPAD_SIZE);
            restoreVu0(cap); // NATIVE-SKIN1C
            R5900Context timedCtx = cap.initCtx;

            auto restoreUndo = [&]() {
                for (const UndoBlock &blk : ramUndo)
                {
                    std::memcpy(rdram + blk.offset, blk.data, kUndoBlockBytes);
                }
                for (const UndoBlock &blk : scratchUndo)
                {
                    std::memcpy(scratch + blk.offset, blk.data, kUndoBlockBytes);
                }
                restoreVu0(cap); // NATIVE-SKIN1C
                timedCtx = cap.initCtx;
                resetDmaState(); // NATIVE-SKIN1B
            };

            uint64_t callsPerRound = 64u;
            for (;;)
            {
                const auto t0 = std::chrono::steady_clock::now();
                for (uint64_t i = 0u; i < callsPerRound; ++i)
                {
                    restoreUndo();
                    g_acctPending = 0u;
                    tableFn(rdram, &timedCtx, &rt);
                }
                const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count();
                if (ns >= 20'000'000LL || callsPerRound >= 10'000'000u)
                {
                    break;
                }
                callsPerRound *= 2u;
            }

            std::array<double, kTimingRounds> tableNs{};
            std::array<double, kTimingRounds> nativeNs{};
            std::array<double, kTimingRounds> restoreNs{};

            auto timeVariant = [&](Fn fn) -> double {
                const auto t0 = std::chrono::steady_clock::now();
                for (uint64_t i = 0u; i < callsPerRound; ++i)
                {
                    restoreUndo();
                    g_acctPending = 0u;
                    fn(rdram, &timedCtx, &rt);
                }
                const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count();
                return static_cast<double>(ns) / static_cast<double>(callsPerRound);
            };

            auto timeRestore = [&]() -> double {
                const auto t0 = std::chrono::steady_clock::now();
                for (uint64_t i = 0u; i < callsPerRound; ++i)
                {
                    restoreUndo();
                    std::atomic_signal_fence(std::memory_order_seq_cst);
                }
                const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count();
                return static_cast<double>(ns) / static_cast<double>(callsPerRound);
            };

            for (size_t r = 0u; r < kTimingRounds; ++r)
            {
                if ((r & 1u) == 0u)
                {
                    tableNs[r] = timeVariant(tableFn);
                    nativeNs[r] = timeVariant(nativeReg->fn);
                }
                else
                {
                    nativeNs[r] = timeVariant(nativeReg->fn);
                    tableNs[r] = timeVariant(tableFn);
                }
                restoreNs[r] = timeRestore();
            }

            const double restoreMed = median9(restoreNs);
            const double tableMed = std::max(0.0, median9(tableNs) - restoreMed);
            const double nativeMed = std::max(0.0, median9(nativeNs) - restoreMed);
            const double ratio = (tableMed > 0.0) ? (nativeMed / tableMed) : 0.0;

            ps2xSafeLog("[leanab] native pc=0x%08x cap=%u table=%.1fns native=%.1fns ratio=%.2f diff=%u scratchregs=%u spr=%u vu0data=%u\n",
                        cap.pc, cap.capIdx, tableMed, nativeMed, ratio, totalDiffs, scratchRegs, sprDiffs, vu0DataDiffs); // NATIVE-SKIN1C
            ++comparedCount; // NATIVE-SKIN1C
            continue;
        }

        const LeanAbEntry *reg = findRegisteredEntry(cap.pc);
        if (!reg)
        {
            ps2xSafeLog("[leanab] pc=0x%08x cap=%u skipped (not in kNativeAb or kLeanAb)\n", cap.pc, cap.capIdx); // NATIVE-SKIN1C
            ++skippedCount; // NATIVE-SKIN1C
            continue;
        }

        const Fn tableFn = rt.lookupFunction(cap.pc);
        if (!tableFn || !reg->copy || !reg->lean)
        {
            ps2xSafeLog("[leanab] pc=0x%08x cap=%u skipped (missing fn pointer)\n", cap.pc, cap.capIdx);
            ++skippedCount; // NATIVE-SKIN1C
            continue;
        }

        const uint32_t entryRa = static_cast<uint32_t>(_mm_extract_epi32(cap.initCtx.r[31], 0));

        // 1. Run `table` variant and build undo list from changed 64-byte blocks
        std::memcpy(rdram, cap.initRam.data(), PS2_RAM_SIZE);
        std::memcpy(scratch, cap.initScratch.data(), PS2_SCRATCHPAD_SIZE);
        restoreVu0(cap); // NATIVE-SKIN1C
        R5900Context tableCtx = cap.initCtx;
        g_acctPending = 0u;
        tableFn(rdram, &tableCtx, &rt);

        R5900Context refCtx = tableCtx;
        std::vector<uint8_t> refScratch(scratch, scratch + PS2_SCRATCHPAD_SIZE);
        std::vector<uint8_t> refRam(rdram, rdram + PS2_RAM_SIZE);

        std::vector<UndoBlock> ramUndo;
        for (uint32_t off = 0u; off + kUndoBlockBytes <= PS2_RAM_SIZE; off += kUndoBlockBytes)
        {
            if (std::memcmp(rdram + off, cap.initRam.data() + off, kUndoBlockBytes) != 0)
            {
                UndoBlock blk;
                blk.offset = off;
                std::memcpy(blk.data, cap.initRam.data() + off, kUndoBlockBytes);
                ramUndo.push_back(blk);
            }
        }
        std::vector<UndoBlock> scratchUndo;
        for (uint32_t off = 0u; off + kUndoBlockBytes <= PS2_SCRATCHPAD_SIZE; off += kUndoBlockBytes)
        {
            if (std::memcmp(scratch + off, cap.initScratch.data() + off, kUndoBlockBytes) != 0)
            {
                UndoBlock blk;
                blk.offset = off;
                std::memcpy(blk.data, cap.initScratch.data() + off, kUndoBlockBytes);
                scratchUndo.push_back(blk);
            }
        }

        // 2. Correctness checks for `copy` and `lean` against `table`
        uint32_t reportedDiffs = 0u;
        uint32_t totalDiffs = 0u;

        {
            std::memcpy(rdram, cap.initRam.data(), PS2_RAM_SIZE);
            std::memcpy(scratch, cap.initScratch.data(), PS2_SCRATCHPAD_SIZE);
            restoreVu0(cap); // NATIVE-SKIN1C
            R5900Context copyCtx = cap.initCtx;
            g_acctPending = 0u;
            reg->copy(rdram, &copyCtx, &rt);
            totalDiffs += compareVariantResult("copy", refCtx, refScratch, refRam, copyCtx, scratch, rdram, reportedDiffs);
        }
        {
            std::memcpy(rdram, cap.initRam.data(), PS2_RAM_SIZE);
            std::memcpy(scratch, cap.initScratch.data(), PS2_SCRATCHPAD_SIZE);
            restoreVu0(cap); // NATIVE-SKIN1C
            R5900Context leanCtx = cap.initCtx;
            g_acctPending = 0u;
            reg->lean(rdram, &leanCtx, &rt);
            totalDiffs += compareVariantResult("lean", refCtx, refScratch, refRam, leanCtx, scratch, rdram, reportedDiffs);
        }

        if (refCtx.pc != entryRa)
        {
            ps2xSafeLog("[leanab] pc=0x%08x cap=%u yield/jump ret=0x%08x ra=0x%08x (skip timing, diff=%u)\n",
                        cap.pc, cap.capIdx, refCtx.pc, entryRa, totalDiffs);
            ++comparedCount; // NATIVE-SKIN1C
            continue;
        }

        // Ensure clean initial state before undo-based timing
        std::memcpy(rdram, cap.initRam.data(), PS2_RAM_SIZE);
        std::memcpy(scratch, cap.initScratch.data(), PS2_SCRATCHPAD_SIZE);
        restoreVu0(cap); // NATIVE-SKIN1C
        R5900Context timedCtx = cap.initCtx;

        auto restoreUndo = [&]() {
            for (const UndoBlock &blk : ramUndo)
            {
                std::memcpy(rdram + blk.offset, blk.data, kUndoBlockBytes);
            }
            for (const UndoBlock &blk : scratchUndo)
            {
                std::memcpy(scratch + blk.offset, blk.data, kUndoBlockBytes);
            }
            restoreVu0(cap); // NATIVE-SKIN1C
            timedCtx = cap.initCtx;
        };

        // 3. Calibrate call count per round so each round takes >= 20 ms
        uint64_t callsPerRound = 64u;
        for (;;)
        {
            const auto t0 = std::chrono::steady_clock::now();
            for (uint64_t i = 0u; i < callsPerRound; ++i)
            {
                restoreUndo();
                g_acctPending = 0u;
                tableFn(rdram, &timedCtx, &rt);
            }
            const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count();
            if (ns >= 20'000'000LL || callsPerRound >= 10'000'000u)
            {
                break;
            }
            callsPerRound *= 2u;
        }

        // 4. Run 9 rounds alternating table/copy/lean and time restore alone
        std::array<double, kTimingRounds> tableNs{};
        std::array<double, kTimingRounds> copyNs{};
        std::array<double, kTimingRounds> leanNs{};
        std::array<double, kTimingRounds> restoreNs{};

        auto timeVariant = [&](Fn fn) -> double {
            const auto t0 = std::chrono::steady_clock::now();
            for (uint64_t i = 0u; i < callsPerRound; ++i)
            {
                restoreUndo();
                g_acctPending = 0u;
                fn(rdram, &timedCtx, &rt);
            }
            const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count();
            return static_cast<double>(ns) / static_cast<double>(callsPerRound);
        };

        auto timeRestore = [&]() -> double {
            const auto t0 = std::chrono::steady_clock::now();
            for (uint64_t i = 0u; i < callsPerRound; ++i)
            {
                restoreUndo();
                std::atomic_signal_fence(std::memory_order_seq_cst);
            }
            const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count();
            return static_cast<double>(ns) / static_cast<double>(callsPerRound);
        };

        for (size_t r = 0u; r < kTimingRounds; ++r)
        {
            const size_t phase = r % 3u;
            if (phase == 0u)
            {
                tableNs[r] = timeVariant(tableFn);
                copyNs[r] = timeVariant(reg->copy);
                leanNs[r] = timeVariant(reg->lean);
            }
            else if (phase == 1u)
            {
                copyNs[r] = timeVariant(reg->copy);
                leanNs[r] = timeVariant(reg->lean);
                tableNs[r] = timeVariant(tableFn);
            }
            else
            {
                leanNs[r] = timeVariant(reg->lean);
                tableNs[r] = timeVariant(tableFn);
                copyNs[r] = timeVariant(reg->copy);
            }
            restoreNs[r] = timeRestore();
        }

        const double restoreMed = median9(restoreNs);
        const double tableMed = std::max(0.0, median9(tableNs) - restoreMed);
        const double copyMed = std::max(0.0, median9(copyNs) - restoreMed);
        const double leanMed = std::max(0.0, median9(leanNs) - restoreMed);
        const double ratio = (copyMed > 0.0) ? (leanMed / copyMed) : 0.0;

        ps2xSafeLog("[leanab] pc=0x%08x cap=%u table=%.1fns copy=%.1fns lean=%.1fns lean/copy=%.2f diff=%u\n",
                    cap.pc, cap.capIdx, tableMed, copyMed, leanMed, ratio, totalDiffs);
        ++comparedCount; // NATIVE-SKIN1C
    }

    ps2xSafeLog("[leanab] files=%u compared=%u skipped=%u\n",
                static_cast<unsigned>(capFiles.size()), comparedCount, skippedCount); // NATIVE-SKIN1C

    g_nativeDraw = prevNativeDraw; // NATIVE-DRAW1
    g_nativeSkin = prevNativeSkin; // NATIVE-SKIN1
    g_nativePose = prevNativePose; // NATIVE-POSE1
    g_ps2xSuppressCheckpoint = prevSuppress;
    ps2xSafeLog("[leanab] done\n");
}

void ps2xLeanInstall(PS2Runtime &rt) // DEV-LEAN3
{
    const char *env = std::getenv("PS2X_LEAN");
    if (!env || env[0] == '\0' || (env[0] == '0' && env[1] == '\0'))
    {
        return;
    }

    const bool installAll = (env[0] == '1' && env[1] == '\0');
    std::vector<uint32_t> filterPcs;
    if (!installAll)
    {
        const char *p = env;
        while (*p != '\0')
        {
            while (*p == ',' || *p == ' ' || *p == '\t')
            {
                ++p;
            }
            if (*p == '\0')
            {
                break;
            }
            const char *tokStart = p;
            while (*p != '\0' && *p != ',')
            {
                ++p;
            }
            const char *tokEnd = p;
            while (tokEnd > tokStart && (tokEnd[-1] == ' ' || tokEnd[-1] == '\t'))
            {
                --tokEnd;
            }
            if (tokEnd > tokStart)
            {
                std::string tok(tokStart, static_cast<size_t>(tokEnd - tokStart));
                char *parseEnd = nullptr;
                const unsigned long val = std::strtoul(tok.c_str(), &parseEnd, 16);
                if (parseEnd != tok.c_str() && *parseEnd == '\0')
                {
                    const uint32_t pc = static_cast<uint32_t>(val);
                    if (std::find(filterPcs.begin(), filterPcs.end(), pc) == filterPcs.end())
                    {
                        filterPcs.push_back(pc);
                    }
                }
                else
                {
                    ps2xSafeLog("[lean] invalid pc token '%s' skipped\n", tok.c_str());
                }
            }
        }
    }

    if (!kHasLeanAbInc)
    {
        ps2xSafeLog("[lean] no lean_ab_funcs.inc found; using empty registry\n");
    }

    auto tryInstallEntry = [&](const LeanAbEntry &entry, size_t &installedFns, size_t &installedSlots) {
        const uint32_t pc = entry.pc;
        if (!entry.lean)
        {
            ps2xSafeLog("[lean] pc=0x%08x skipped (null lean pointer)\n", pc);
            return;
        }
        if ((pc & 3u) != 0u ||
            pc < g_ps2RecompiledFunctionTableBase ||
            pc >= g_ps2RecompiledFunctionTableEnd ||
            ((pc - g_ps2RecompiledFunctionTableBase) >> 2) >= g_ps2RecompiledFunctionTableSlotCount)
        {
            ps2xSafeLog("[lean] pc=0x%08x skipped (outside function table)\n", pc);
            return;
        }

        const Fn orig = rt.hasFunction(pc) ? rt.lookupFunction(pc) : nullptr;
        if (!orig)
        {
            ps2xSafeLog("[lean] pc=0x%08x skipped (null orig)\n", pc);
            return;
        }
        if (orig == entry.lean)
        {
            ps2xSafeLog("[lean] pc=0x%08x skipped (already lean)\n", pc);
            return;
        }

        // Hand-rewritten functions (ee_gfx_decomp.cpp) and dev hooks/thunks use
        // replaceFunction(pc, fn), overwriting only the entry slot while leaving
        // interior slots (pc + 4, ...) pointing to the generated function.
        const uint32_t nextAddr = pc + 4u;
        if (nextAddr >= g_ps2RecompiledFunctionTableBase && nextAddr < g_ps2RecompiledFunctionTableEnd)
        {
            const uint32_t nextSlot = (nextAddr - g_ps2RecompiledFunctionTableBase) >> 2;
            if (nextSlot < g_ps2RecompiledFunctionTableSlotCount)
            {
                const Fn nextFn = g_ps2RecompiledFunctionTable[nextSlot];
                if (nextFn != nullptr && nextFn != orig)
                {
                    ps2xSafeLog("[lean] pc=0x%08x skipped (hand-rewritten or thunk)\n", pc);
                    return;
                }
            }
        }

        const uint32_t maxOff = std::min<uint32_t>(0x8000u, g_ps2RecompiledFunctionTableEnd - pc);
        size_t slots = 0u;
        uint32_t lastMatchOff = 0u;
        for (uint32_t off = 0u; off < maxOff; off += 4u)
        {
            const uint32_t addr = pc + off;
            const uint32_t slot = (addr - g_ps2RecompiledFunctionTableBase) >> 2;
            if (slot >= g_ps2RecompiledFunctionTableSlotCount)
            {
                break;
            }
            if (g_ps2RecompiledFunctionTable[slot] == orig)
            {
                rt.replaceFunction(addr, entry.lean);
                ++slots;
                lastMatchOff = off;
            }
            else if (off - lastMatchOff >= 0x2000u)
            {
                break;
            }
        }
        ++installedFns;
        installedSlots += slots;
    };

    size_t installedFns = 0u;
    size_t installedSlots = 0u;
    constexpr size_t kEntryCount = sizeof(kLeanAb) / sizeof(kLeanAb[0]);

    if (installAll)
    {
        for (size_t i = 0u; i < kEntryCount; ++i)
        {
            if (kLeanAb[i].pc == 0u)
            {
                continue;
            }
            tryInstallEntry(kLeanAb[i], installedFns, installedSlots);
        }
    }
    else
    {
        for (const uint32_t pc : filterPcs)
        {
            const LeanAbEntry *entry = findRegisteredEntry(pc);
            if (!entry)
            {
                ps2xSafeLog("[lean] pc=0x%08x skipped (not in kLeanAb)\n", pc);
                continue;
            }
            tryInstallEntry(*entry, installedFns, installedSlots);
        }
    }

    ps2xSafeLog("[lean] installed %zu functions, %zu slots\n", installedFns, installedSlots);
}
