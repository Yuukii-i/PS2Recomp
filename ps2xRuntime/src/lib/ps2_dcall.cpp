// PERF-CG2: Out-of-line helpers and startup configuration for PS2_DCALL.

#include "ps2_dcall.h"
#include "runtime/ee_scheduler.h"

#include <cstdlib>
#include <cstring>

static_assert(kPs2DcallDispatchCycles == EeScheduler::kGuestDispatchCycles,
              "kPs2DcallDispatchCycles must match EeScheduler::kGuestDispatchCycles");

extern const bool g_profCounts;
extern bool g_fnReplayActive; // PROBE-FR1d
extern uint32_t g_fnReplayStopPc; // PROBE-FR3
extern bool g_fnReplayBlocked; // PROBE-FR3
extern bool ps2xFnReplayTrySkip(R5900Context *ctx, uint32_t targetPc); // PROBE-FR5

extern const bool g_callRecEnabled = []() { // DEV-REC1
    const char *e = std::getenv("PS2X_CALLREC");
    return e && std::strcmp(e, "1") == 0;
}();

extern const bool g_ps2DcallSlowMode = []() {
    if (g_callRecEnabled) // DEV-REC1
    {
        return true;
    }
    const char *dcall = std::getenv("PS2X_DCALL");
    if (dcall && dcall[0] == '0')
    {
        return true;
    }
    if (g_profCounts)
    {
        return true;
    }
    if (std::getenv("PS2X_DISPATCH_PROBES") != nullptr)
    {
        return true;
    }
    const char *vu3d = std::getenv("PS2X_PROBE_VU3D");
    if (vu3d && std::strcmp(vu3d, "1") == 0)
    {
        return true;
    }
    const char *acctBatch = std::getenv("PS2X_ACCT_BATCH");
    if (acctBatch && acctBatch[0] == '0')
    {
        return true;
    }
    const char *dispatchLean = std::getenv("PS2X_DISPATCH_LEAN");
    if (dispatchLean && dispatchLean[0] == '0')
    {
        return true;
    }
    if (std::getenv("PS2X_FNREPLAY") != nullptr) // PROBE-FR1e
    {
        return true;
    }
    return false;
}();

uint32_t g_ps2DcallSlots = 0u; // BIG1

PS2_NOINLINE bool ps2DcallSlow(uint8_t *rdram, // BIG1
                               R5900Context *ctx,
                               PS2Runtime *runtime,
                               uint32_t target,
                               uint32_t fallthrough)
{
    return runtime->dispatchGuestBranch(
        rdram, ctx, target, fallthrough - 8u, fallthrough,
        PS2Runtime::GuestBranchKind::DirectCall, "JAL");
}

void ps2DcallFlushAcct(PS2Runtime *runtime)
{
    if (g_fnReplayActive) // PROBE-FR1d
    {
        g_acctPending = 0;
        return;
    }
    const uint32_t p = g_acctPending;
    g_acctPending = 0;
    runtime->eeScheduler().accountCycles(p);
}

bool ps2DcallContinue(uint8_t *rdram,
                      R5900Context *ctx,
                      PS2Runtime *runtime,
                      uint32_t target,
                      uint32_t fallthrough)
{
    (void)target;
    // PERF-EX1: hoist immutable function-table globals into locals so they are not reloaded across indirect calls.
    const uint32_t tableBase = g_ps2RecompiledFunctionTableBase;
    const uint32_t tableEnd = g_ps2RecompiledFunctionTableEnd;
    const uint32_t slotCount = g_ps2RecompiledFunctionTableSlotCount;
    const auto *const table = g_ps2RecompiledFunctionTable;

    uint32_t chainSteps = 0;
    while (ctx->pc != fallthrough && !runtime->isStopRequested() && ctx->pc != 0u)
    {
        const uint32_t nextPc = ctx->pc;
        if (g_fnReplayActive && (g_fnReplayBlocked || (g_fnReplayStopPc != 0u && nextPc == g_fnReplayStopPc))) [[unlikely]] // PROBE-FR3
        {
            return false;
        }
        if (g_fnReplayActive && ps2xFnReplayTrySkip(ctx, nextPc)) [[unlikely]] // PROBE-FR5
        {
            continue;
        }
        if ((nextPc & 3u) != 0u ||
            nextPc < tableBase ||
            nextPc >= tableEnd) [[unlikely]]
        {
            break;
        }
        const uint32_t slot = (nextPc - tableBase) >> 2;
        if (slot >= slotCount) [[unlikely]]
        {
            break;
        }
        const auto fn = table[slot]; // PERF-EX1: load slot once instead of before & after ps2DcallFlushAcct
        if (fn == nullptr) [[unlikely]]
        {
            break;
        }
        if (++chainSteps > 1000u) [[unlikely]]
        {
            break;
        }
        g_acctPending += kPs2DcallDispatchCycles;
        if (g_acctPending >= 256u) [[unlikely]]
        {
            ps2DcallFlushAcct(runtime);
        }
        fn(rdram, ctx, runtime);
        if (ctx->pc == nextPc) [[unlikely]]
        {
            break;
        }
    }

    if (runtime->isStopRequested() || ctx->pc == 0u ||
        (g_fnReplayActive && (g_fnReplayBlocked || (g_fnReplayStopPc != 0u && ctx->pc == g_fnReplayStopPc)))) // PROBE-FR3
    {
        return false;
    }
    return ctx->pc == fallthrough;
}
