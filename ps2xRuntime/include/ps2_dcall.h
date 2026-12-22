#pragma once
// PERF-CG2: Direct-call fast path for static JAL targets.
//
// Diagnostics kept in slow mode only (not required for guest correctness):
//   - EeProfilerScope: outermost dispatch rdtsc timing for [prof] log line
//     (every JAL inside a guest function is already nested inside an outer dispatchGuestBranch).
//   - pushDispatchPc / g_dispatchHistory: ring buffer used only by dumpEeDiagnostics() on crash/stall.
//   - g_lastDistinctFns: 5-entry MRU used only by stall diagnostics (onBlStallDiag / probe_getNewestDistinctFn).
// Set PS2X_DCALL=0 (or enable any dispatch probe / PS2X_PROF_COUNTS=1) to route all calls through dispatchGuestBranch.

#include <cstdint>
#include <xmmintrin.h>
#include "ps2_runtime.h"

extern const bool g_ps2DcallSlowMode;
extern uint32_t g_ps2DcallSlots; // BIG1
extern constinit thread_local uint32_t g_acctPending; // BIG1
extern constinit thread_local uint32_t g_currentExecutingFunction; // BIG1

constexpr uint32_t kPs2DcallDispatchCycles = 8u; // == EeScheduler::kGuestDispatchCycles

void ps2DcallFlushAcct(PS2Runtime *runtime);
PS2_NOINLINE bool ps2DcallSlow(uint8_t *rdram, // BIG1
                               R5900Context *ctx,
                               PS2Runtime *runtime,
                               uint32_t target,
                               uint32_t fallthrough);
bool ps2DcallContinue(uint8_t *rdram,
                      R5900Context *ctx,
                      PS2Runtime *runtime,
                      uint32_t target,
                      uint32_t fallthrough);

inline bool ps2Dcall(uint8_t *rdram,
                     R5900Context *ctx,
                     PS2Runtime *runtime,
                     uint32_t target,
                     uint32_t fallthrough)
{
    const uint32_t slot = (target - g_ps2RecompiledFunctionTableBase) >> 2; // BIG1
    if (slot >= g_ps2DcallSlots) [[unlikely]]
    {
        return ps2DcallSlow(rdram, ctx, runtime, target, fallthrough);
    }

    const PS2Runtime::RecompiledFunction fn = g_ps2RecompiledFunctionTable[slot];
    if (fn == nullptr) [[unlikely]]
    {
        return ps2DcallSlow(rdram, ctx, runtime, target, fallthrough);
    }

    g_acctPending += kPs2DcallDispatchCycles;
    if (g_acctPending >= 256u) [[unlikely]]
    {
        ps2DcallFlushAcct(runtime);
    }

    ctx->vu0_vf[0] = _mm_set_ps(1.0f, 0.0f, 0.0f, 0.0f); // BIG1

    const uint32_t prevExecutingFn = g_currentExecutingFunction;
    g_currentExecutingFunction = target;

    fn(rdram, ctx, runtime);

    g_currentExecutingFunction = prevExecutingFn;

    if (ctx->pc == target)
    {
        ctx->pc = fallthrough;
    }
    if (ctx->pc == fallthrough)
    {
        return true;
    }

    return ps2DcallContinue(rdram, ctx, runtime, target, fallthrough);
}

#define PS2_DCALL(target, fallthrough) ps2Dcall(rdram, ctx, runtime, (target), (fallthrough))
