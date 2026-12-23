// FEAT-FREECAM
#include "free_cam.h"
#include "ps2_runtime.h"
#include "ps2_runtime_macros.h" // FEAT-FREECAM
#include "ps2_dcall.h" // PROBE-KBM5n (g_currentExecutingFunction)

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstdio> // FEAT-KBM5m
#include <cstring>
#include <mutex>

extern void ps2xSafeLog(const char *fmt, ...);
extern bool ps2xKbmViewOverride(uint8_t *, float *, float *); // FEAT-KBM3

namespace
{
constexpr uint32_t kCamFnAddr = 0x00406558u;
constexpr uint32_t kCamCallerRa = 0x00359F30u;
constexpr uint32_t kCamMainMatrixAddr = 0x00785B70u;
constexpr float kMaxPitchRad = 89.0f * (3.14159265358979323846f / 180.0f);
constexpr float kMouseSens = 0.0025f;

PS2Runtime::RecompiledFunction s_camOrig = nullptr;
std::mutex s_fcMutex;

struct FreeCamState
{
    bool cameraSeen = false;
    bool hookLogged = false;
    bool active = false;
    bool rmbDown = false;
    bool keyW = false, keyS = false, keyA = false, keyD = false, keyQ = false, keyE = false, keyShift = false;
    float mouseDx = 0.0f;
    float mouseDy = 0.0f;
    float wheelSteps = 0.0f;

    float remEye[3] = {};
    float remFwd[3] = {0.0f, 0.0f, 1.0f};
    float remUpY = 1.0f;
    float fwdLen = 1.0f;

    float pos[3] = {};
    float fwd[3] = {0.0f, 0.0f, 1.0f};
    float yaw = 0.0f;
    float pitch = 0.0f;
    float upSign = 1.0f;
    float speed = 600.0f;

    bool hasLastStep = false;
    std::chrono::steady_clock::time_point lastStep{};
    bool hasLastLog = false;
    std::chrono::steady_clock::time_point lastLog{};
} s_fc;

std::atomic<bool> s_fcActiveAtomic{false};

void updateFwdFromAngles(FreeCamState &st)
{
    const float cp = std::cos(st.pitch);
    const float sp = std::sin(st.pitch);
    st.fwd[0] = cp * std::sin(st.yaw);
    st.fwd[1] = st.upSign * sp;
    st.fwd[2] = cp * std::cos(st.yaw);
}

void initAnglesFromVec(FreeCamState &st, const float eye[3], const float fwd[3], float upY)
{
    (void)upY;
    st.pos[0] = eye[0];
    st.pos[1] = eye[1];
    st.pos[2] = eye[2];
    st.upSign = 1.0f; // FEAT-FREECAM: world up in this game is +Y
    const float len = std::sqrt(fwd[0] * fwd[0] + fwd[1] * fwd[1] + fwd[2] * fwd[2]);
    if (len > 1e-6f)
    {
        const float nx = fwd[0] / len;
        const float ny = fwd[1] / len;
        const float nz = fwd[2] / len;
        st.pitch = std::asin(std::clamp(ny * st.upSign, -std::sin(kMaxPitchRad), std::sin(kMaxPitchRad)));
        st.yaw = std::atan2(nx, nz);
    }
    else
    {
        st.pitch = 0.0f;
        st.yaw = 0.0f;
    }
    updateFwdFromAngles(st);
}

thread_local R5900Context *s_kbmCtx = nullptr; // FEAT-KBM5i
thread_local PS2Runtime *s_kbmRuntime = nullptr; // FEAT-KBM5i

void camHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ra = GPR_U32(ctx, 31);
    const uint32_t a0 = GPR_U32(ctx, 4);
    if (ra == kCamCallerRa && (a0 & 0x1FFFFFFu) == kCamMainMatrixAddr)
    {
        const uint32_t a1 = GPR_U32(ctx, 5) & 0x1FFFFFFu;
        const uint32_t a2 = GPR_U32(ctx, 6) & 0x1FFFFFFu;
        const uint32_t a3 = GPR_U32(ctx, 7) & 0x1FFFFFFu;
        if (a1 + 12u <= PS2_RAM_SIZE && a2 + 12u <= PS2_RAM_SIZE && a3 + 12u <= PS2_RAM_SIZE)
        {
            float eye[3]{}, fwd[3]{}, up[3]{};
            std::memcpy(eye, rdram + a1, sizeof(eye));
            std::memcpy(fwd, rdram + a2, sizeof(fwd));
            std::memcpy(up, rdram + a3, sizeof(up));

            std::lock_guard<std::mutex> lock(s_fcMutex);
            s_fc.cameraSeen = true;
            if (!s_fc.hookLogged)
            {
                s_fc.hookLogged = true;
                ps2xSafeLog("[freecam] hook\n");
            }

            const float flen = std::sqrt(fwd[0] * fwd[0] + fwd[1] * fwd[1] + fwd[2] * fwd[2]);
            if (!s_fc.active)
            {
                std::memcpy(s_fc.remEye, eye, sizeof(eye));
                std::memcpy(s_fc.remFwd, fwd, sizeof(fwd));
                s_fc.remUpY = up[1];
                s_fc.fwdLen = (flen > 1e-6f) ? flen : 1.0f;
                s_fc.hasLastStep = false;
                s_kbmCtx = ctx; s_kbmRuntime = runtime; // FEAT-KBM5i
                const bool kbmOv = ps2xKbmViewOverride(rdram, eye, fwd); // FEAT-KBM5i
                s_kbmCtx = nullptr; s_kbmRuntime = nullptr; // FEAT-KBM5i
                if (kbmOv) // FEAT-KBM5i
                { // FEAT-KBM3
                    std::memcpy(rdram + a1, eye, 12); // FEAT-KBM3
                    std::memcpy(rdram + a2, fwd, 12); // FEAT-KBM3
                } // FEAT-KBM3
            }
            else
            {
                const auto now = std::chrono::steady_clock::now();
                float dt = 0.0f;
                if (s_fc.hasLastStep)
                    dt = std::min(0.1f, std::max(0.0f, std::chrono::duration<float>(now - s_fc.lastStep).count()));
                s_fc.lastStep = now;
                s_fc.hasLastStep = true;

                if (s_fc.wheelSteps != 0.0f)
                {
                    s_fc.speed = std::clamp(s_fc.speed * std::pow(1.25f, s_fc.wheelSteps), 50.0f, 20000.0f);
                    s_fc.wheelSteps = 0.0f;
                }

                if (s_fc.rmbDown && (s_fc.mouseDx != 0.0f || s_fc.mouseDy != 0.0f))
                {
                    s_fc.yaw -= s_fc.mouseDx * kMouseSens * s_fc.upSign;
                    s_fc.pitch = std::clamp(s_fc.pitch - s_fc.mouseDy * kMouseSens, -kMaxPitchRad, kMaxPitchRad);
                    updateFwdFromAngles(s_fc);
                }
                s_fc.mouseDx = 0.0f;
                s_fc.mouseDy = 0.0f;

                if (dt > 0.0f)
                {
                    const float moveSpeed = s_fc.speed * (s_fc.keyShift ? 4.0f : 1.0f);
                    const float fAxis = (s_fc.keyW ? 1.0f : 0.0f) - (s_fc.keyS ? 1.0f : 0.0f);
                    const float rAxis = (s_fc.keyD ? 1.0f : 0.0f) - (s_fc.keyA ? 1.0f : 0.0f);
                    const float uAxis = (s_fc.keyE ? 1.0f : 0.0f) - (s_fc.keyQ ? 1.0f : 0.0f);

                    // right = normalize(cross(fwd, (0, upSign, 0))) = (-fwd.z * upSign, 0, fwd.x * upSign)
                    float rx = -s_fc.fwd[2] * s_fc.upSign;
                    float rz = s_fc.fwd[0] * s_fc.upSign;
                    const float rlen = std::sqrt(rx * rx + rz * rz);
                    if (rlen > 1e-6f)
                    {
                        rx /= rlen;
                        rz /= rlen;
                    }
                    s_fc.pos[0] += (s_fc.fwd[0] * fAxis + rx * rAxis) * moveSpeed * dt;
                    s_fc.pos[1] += (s_fc.fwd[1] * fAxis + s_fc.upSign * uAxis) * moveSpeed * dt;
                    s_fc.pos[2] += (s_fc.fwd[2] * fAxis + rz * rAxis) * moveSpeed * dt;
                }

                const float outLen = (flen > 1e-6f) ? flen : s_fc.fwdLen;
                const float outFwd[3] = {s_fc.fwd[0] * outLen, s_fc.fwd[1] * outLen, s_fc.fwd[2] * outLen};
                std::memcpy(rdram + a1, s_fc.pos, sizeof(s_fc.pos));
                std::memcpy(rdram + a2, outFwd, sizeof(outFwd));

                if (!s_fc.hasLastLog || std::chrono::duration_cast<std::chrono::seconds>(now - s_fc.lastLog).count() >= 1)
                {
                    s_fc.lastLog = now;
                    s_fc.hasLastLog = true;
                    ps2xSafeLog("[freecam] on pos=%.1f,%.1f,%.1f fwd=%.3f,%.3f,%.3f speed=%.0f\n",
                                s_fc.pos[0], s_fc.pos[1], s_fc.pos[2],
                                s_fc.fwd[0], s_fc.fwd[1], s_fc.fwd[2], s_fc.speed);
                }
            }
        }
    }
    if (s_camOrig)
        s_camOrig(rdram, ctx, runtime);
}
} // namespace

bool ps2xFreeCamEnabled()
{
    static const bool s_enabled = []() {
        const char *e = std::getenv("PS2X_FREECAM");
        return !(e && e[0] == '0');
    }();
    return s_enabled;
}

bool ps2xKbmCamSweep(uint8_t *rdram, uint32_t camObj, const float start[3], float vec[3], bool *hit); // FEAT-KBM5i
extern bool (*g_ps2xKbmCamSweepFn)(uint8_t *, uint32_t, const float *, float *, bool *); // FEAT-KBM5i
bool ps2xKbmCamRay(uint8_t *rdram, uint32_t camObj, const float pivot[3], const float startPt[3], const float farEnd[3], float hitOut[3], bool *hit); // FEAT-KBM5k
extern bool (*g_ps2xKbmCamRayFn)(uint8_t *, uint32_t, const float *, const float *, const float *, float *, bool *); // FEAT-KBM5k

struct KbmRayReq { float dir[3]; float dist; bool valid; uint32_t camObj; }; // FEAT-KBM5m
struct KbmRayRes { bool hit; float point[3]; float pivot[3]; uint32_t seq; }; // FEAT-KBM5m
extern KbmRayReq g_kbmRayReq; // FEAT-KBM5m
extern KbmRayRes g_kbmRayRes; // FEAT-KBM5m
static PS2Runtime::RecompiledFunction s_rayOrig = nullptr; // FEAT-KBM5m
static PS2Runtime::RecompiledFunction s_camUpdOrig = nullptr; // FEAT-KBM5o
std::atomic<uint32_t> g_ps2xLselTick{0}; // FIX-UI12
static PS2Runtime::RecompiledFunction s_lselOrig = nullptr; // FIX-UI12
static void lselHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) // FIX-UI12
{ // FIX-UI12
    g_ps2xLselTick.fetch_add(1, std::memory_order_relaxed); // FIX-UI12
    if (s_lselOrig) s_lselOrig(rdram, ctx, runtime); // FIX-UI12
} // FIX-UI12

static uint32_t s_kbmLastSteps = 0; // FEAT-KBM5r
static bool kbmRunGuestToReturn(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t target, uint32_t fallthrough) // FEAT-KBM5r
{ // FEAT-KBM5r
    bool done = ps2Dcall(rdram, ctx, runtime, target, fallthrough); // FEAT-KBM5r
    uint32_t steps = 0; // FEAT-KBM5r
    while (!done && ctx->pc != fallthrough && ctx->pc != 0u && !runtime->isStopRequested() && steps < 200000u) // FEAT-KBM5r
    { // FEAT-KBM5r
        const uint32_t pc = ctx->pc; // FEAT-KBM5r
        if (!runtime->hasFunction(pc)) break; // FEAT-KBM5r
        auto fn = runtime->lookupFunction(pc); // FEAT-KBM5r
        if (!fn) break; // FEAT-KBM5r
        ++steps; // FEAT-KBM5r
        g_currentExecutingFunction = pc; // FEAT-KBM5r
        fn(rdram, ctx, runtime); // FEAT-KBM5r
        done = (ctx->pc == fallthrough); // FEAT-KBM5r
    } // FEAT-KBM5r
    done = done || ctx->pc == fallthrough; // FEAT-KBM5r
    s_kbmLastSteps = steps; // FEAT-KBM5r
    return done; // FEAT-KBM5r
} // FEAT-KBM5r

static void camUpdHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) // FEAT-KBM5o
{ // FEAT-KBM5o
    const uint32_t a0obj = GPR_U32(ctx, 4); // FEAT-KBM5o
    s_camUpdOrig(rdram, ctx, runtime); // FEAT-KBM5o
    static const bool s_on = []() { const char *e = std::getenv("PS2X_KBM_RAYUPD"); return !(e && e[0] == '0'); }(); // FEAT-KBM5o
    if (!s_on || !s_rayOrig || !g_kbmRayReq.valid || (a0obj & 0x1FFFFFFu) != (g_kbmRayReq.camObj & 0x1FFFFFFu)) return; // FEAT-KBM5o
    static uint32_t s_n = 0; // FEAT-KBM5o
    int stepDone = -1; // FEAT-KBM5p
    auto stepLog = [&](const char *step) { if (s_n < 6) { ps2xSafeLog("[kbmray-step] n=%u step=%s a0=0x%X done=%d\n", s_n, step, a0obj, stepDone); } }; // FEAT-KBM5o
    stepLog("upd"); // FEAT-KBM5o
    const R5900Context saved = *ctx; // FEAT-KBM5o
    const uint32_t savedExecFn = g_currentExecutingFunction; // FEAT-KBM5o
    const uint32_t o = a0obj & 0x1FFFFFFFu; // FEAT-KBM5o
    const uint32_t sp0 = GPR_U32(&saved, 29); // FEAT-KBM5o
    const uint32_t sc = (sp0 - 0x200u) & ~0xFu; // FEAT-KBM5o
    const uint32_t p1 = sc & 0x1FFFFFFFu; // a1: 16 bytes // FEAT-KBM5o
    const uint32_t p2 = p1 + 0x10u; // a2: 0x40 bytes // FEAT-KBM5o
    if (o + 0x80u > PS2_RAM_SIZE || p1 < 0x800u || p2 + 0x40u > PS2_RAM_SIZE) return; // FEAT-KBM5o
    float a[3], b[3]; // FEAT-KBM5o
    std::memcpy(a, rdram + o + 0x40u, 12); // FEAT-KBM5o
    std::memcpy(b, rdram + o + 0x70u, 12); // FEAT-KBM5o
    const float pivot[4] = {a[0] + b[0], a[1] + b[1], a[2] + b[2], 1.0f}; // FEAT-KBM5o
    const float d = g_kbmRayReq.dist; // FEAT-KBM5o
    const float far4[4] = {pivot[0] + g_kbmRayReq.dir[0] * d, pivot[1] + g_kbmRayReq.dir[1] * d, pivot[2] + g_kbmRayReq.dir[2] * d, 1.0f}; // FEAT-KBM5o
    uint8_t sv[0x50]; // FEAT-KBM5o
    std::memcpy(sv, rdram + p1, 0x50); // FEAT-KBM5o
    ctx->r[4] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(a0obj))); // FEAT-KBM5o
    ctx->r[5] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(p1))); // FEAT-KBM5o
    ctx->r[6] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(p2))); // FEAT-KBM5o
    ctx->r[7] = _mm_castps_si128(_mm_loadu_ps(pivot)); // FEAT-KBM5o
    ctx->r[8] = _mm_castps_si128(_mm_loadu_ps(far4)); // FEAT-KBM5o
    ctx->r[29] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(sc - 0x800u))); // FEAT-KBM5o
    ctx->pc = 0x31D33Cu; // FEAT-KBM5o
    stepLog("ours"); // FEAT-KBM5o
    ctx->r[31] = _mm_set_epi64x(0, static_cast<int64_t>(0x320380u)); // FEAT-KBM5p
    const bool done = kbmRunGuestToReturn(rdram, ctx, runtime, 0x31D33Cu, 0x320380u); // FEAT-KBM5r
    { static unsigned s_kbmFailN = 0; if (!done && s_kbmFailN < 8) { ++s_kbmFailN; ps2xSafeLog("[kbmray-fail] n=%u pc=0x%X ra=0x%X sp=0x%X v0=0x%X stop=%d steps=%u\n", s_kbmFailN, (unsigned)ctx->pc, GPR_U32(ctx, 31), GPR_U32(ctx, 29), GPR_U32(ctx, 2), runtime->isStopRequested() ? 1 : 0, s_kbmLastSteps); } } // PROBE-KBM5q
    stepDone = done ? 1 : 0; // FEAT-KBM5p
    const int hit = done ? static_cast<int>(GPR_U32(ctx, 2) & 1u) : 0; // FEAT-KBM5p
    float hp[4]; // FEAT-KBM5o
    std::memcpy(hp, rdram + p1, 16); // FEAT-KBM5o
    std::memcpy(rdram + p1, sv, 0x50); // FEAT-KBM5o
    if (done) // FEAT-KBM5p
    { // FEAT-KBM5p
        g_kbmRayRes.hit = hit != 0; // FEAT-KBM5o
        for (int i = 0; i < 3; ++i) { g_kbmRayRes.point[i] = hp[i]; g_kbmRayRes.pivot[i] = pivot[i]; } // FEAT-KBM5o
        g_kbmRayRes.seq++; // FEAT-KBM5o
    } // FEAT-KBM5p
    *ctx = saved; // FEAT-KBM5o
    g_currentExecutingFunction = savedExecFn; // FEAT-KBM5o
    stepLog("done"); // FEAT-KBM5o
    if (s_n < 6) ++s_n; // FEAT-KBM5o
    static auto s_lastLog = std::chrono::steady_clock::time_point{}; // FEAT-KBM5o
    const auto now = std::chrono::steady_clock::now(); // FEAT-KBM5o
    if ((now - s_lastLog) >= std::chrono::seconds(2)) // FEAT-KBM5o
    { // FEAT-KBM5o
        s_lastLog = now; // FEAT-KBM5o
        const float dx = hp[0] - pivot[0], dy = hp[1] - pivot[1], dz = hp[2] - pivot[2]; // FEAT-KBM5o
        ps2xSafeLog("[kbmray] done=%d ours=%d d=%.1f steps=%u\n", done ? 1 : 0, hit, hit ? std::sqrt(dx * dx + dy * dy + dz * dz) : -1.0f, s_kbmLastSteps); // FEAT-KBM5r
    } // FEAT-KBM5o
} // FEAT-KBM5o

void ps2xFreeCamInstall(PS2Runtime &runtime)
{
    { // FIX-UI12
        const char *e12 = std::getenv("PS2X_UI_LSELHOOK"); // FIX-UI12
        if (!(e12 && e12[0] == '0')) // FIX-UI12
        { // FIX-UI12
            s_lselOrig = runtime.lookupFunction(0x2B8D34u); // FIX-UI12
            if (s_lselOrig) runtime.registerFunction(0x2B8D34u, &lselHook); // FIX-UI12
        } // FIX-UI12
    } // FIX-UI12
    if (!ps2xFreeCamEnabled())
        return;
    s_rayOrig = runtime.lookupFunction(0x31D33Cu); // FEAT-KBM5o
    s_camUpdOrig = runtime.lookupFunction(0x31C90Cu); // FEAT-KBM5o
    if (s_camUpdOrig) // FEAT-KBM5o
        runtime.registerFunction(0x31C90Cu, &camUpdHook); // FEAT-KBM5o
    g_ps2xKbmCamSweepFn = &ps2xKbmCamSweep; // FEAT-KBM5i
    g_ps2xKbmCamRayFn = &ps2xKbmCamRay; // FEAT-KBM5k
    s_camOrig = runtime.lookupFunction(kCamFnAddr);
    if (s_camOrig)
        runtime.registerFunction(kCamFnAddr, &camHook);
}

// FEAT-KBM5i: run the game's wall-check (0x320260) from the host. Only valid inside camHook (ctx/runtime set).
bool ps2xKbmCamSweep(uint8_t *rdram, uint32_t camObj, const float start[3], float vec[3], bool *hit)
{
    if (hit) *hit = false;
    R5900Context *ctx = s_kbmCtx;
    PS2Runtime *runtime = s_kbmRuntime;
    if (!rdram || !ctx || !runtime || !start || !vec)
        return false;
    PS2Runtime::RecompiledFunction fn = runtime->lookupFunction(0x320260u);
    if (!fn)
        return false;
    const uint32_t sp0 = GPR_U32(ctx, 29);
    const uint32_t scratch = (sp0 - 0x100u) & ~0xFu;
    const uint32_t sPhys = scratch & 0x1FFFFFFFu;
    if (sPhys < 0x200u || sPhys + 16u > PS2_RAM_SIZE)
        return false;

    const R5900Context saved = *ctx;
    uint8_t savedStack[16];
    std::memcpy(savedStack, rdram + sPhys, 16);

    const float v4[4] = {vec[0], vec[1], vec[2], 0.0f};
    std::memcpy(rdram + sPhys, v4, 16);

    ctx->r[4] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(camObj))); // a0
    ctx->r[5] = _mm_castps_si128(_mm_set_ps(1.0f, start[2], start[1], start[0])); // a1 = 128-bit (x,y,z,1.0) lane0=x
    ctx->r[6] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(scratch))); // a2
    ctx->r[29] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(scratch - 0x100u))); // sp
    ctx->r[31] = _mm_set_epi64x(0, static_cast<int64_t>(0x31FAF4u)); // FEAT-KBM5p
    ctx->pc = 0x320260u;
    const bool done = kbmRunGuestToReturn(rdram, ctx, runtime, 0x320260u, 0x31FAF4u); // FEAT-KBM5r

    if (done) // FEAT-KBM5p
    { // FEAT-KBM5p
        const uint32_t v0 = GPR_U32(ctx, 2);
        float out[4];
        std::memcpy(out, rdram + sPhys, 16);
        vec[0] = out[0];
        vec[1] = out[1];
        vec[2] = out[2];
        if (hit) *hit = (v0 & 1u) != 0u;
    } // FEAT-KBM5p

    *ctx = saved;
    std::memcpy(rdram + sPhys, savedStack, 16);
    return done; // FEAT-KBM5p
}

// FEAT-KBM5k: run the game's line check (0x31D33C) from the host. Only valid inside camHook.
bool ps2xKbmCamRay(uint8_t *rdram, uint32_t camObj, const float pivot[3], const float startPt[3], const float farEnd[3], float hitOut[3], bool *hit) // FEAT-KBM5k
{
    if (hit) *hit = false; // FEAT-KBM5k
    R5900Context *ctx = s_kbmCtx; // FEAT-KBM5k
    PS2Runtime *runtime = s_kbmRuntime; // FEAT-KBM5k
    if (!rdram || !ctx || !runtime || !pivot || !startPt || !farEnd || !hitOut) // FEAT-KBM5k
        return false; // FEAT-KBM5k
    PS2Runtime::RecompiledFunction fn = runtime->lookupFunction(0x31D33Cu); // FEAT-KBM5k
    if (!fn) // FEAT-KBM5k
        return false; // FEAT-KBM5k
    const uint32_t sp0 = GPR_U32(ctx, 29); // FEAT-KBM5k
    const uint32_t scratch = (sp0 - 0x100u) & ~0xFu; // FEAT-KBM5k
    const uint32_t sPhys = scratch & 0x1FFFFFFFu; // FEAT-KBM5k
    if (sPhys < 0x200u || sPhys + 16u > PS2_RAM_SIZE) // FEAT-KBM5k
        return false; // FEAT-KBM5k
    const R5900Context saved = *ctx; // FEAT-KBM5k
    uint8_t savedStack[16]; // FEAT-KBM5k
    std::memcpy(savedStack, rdram + sPhys, 16); // FEAT-KBM5k
    const float s4[4] = {startPt[0], startPt[1], startPt[2], 1.0f}; // FEAT-KBM5k
    std::memcpy(rdram + sPhys, s4, 16); // FEAT-KBM5k
    ctx->r[4] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(camObj))); // a0 // FEAT-KBM5k
    ctx->r[5] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(scratch))); // a1 // FEAT-KBM5k
    ctx->r[6] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(camObj + 0x500u))); // a2 // FEAT-KBM5k
    ctx->r[7] = _mm_castps_si128(_mm_set_ps(1.0f, pivot[2], pivot[1], pivot[0])); // a3 // FEAT-KBM5k
    ctx->r[8] = _mm_castps_si128(_mm_set_ps(1.0f, farEnd[2], farEnd[1], farEnd[0])); // t0 // FEAT-KBM5k
    ctx->r[29] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(scratch - 0x100u))); // sp // FEAT-KBM5k
    ctx->r[31] = _mm_set_epi64x(0, static_cast<int64_t>(0x320380u)); // FEAT-KBM5p
    ctx->pc = 0x31D33Cu; // FEAT-KBM5k
    const bool done = kbmRunGuestToReturn(rdram, ctx, runtime, 0x31D33Cu, 0x320380u); // FEAT-KBM5r
    if (done) // FEAT-KBM5p
    { // FEAT-KBM5p
        const uint32_t v0 = GPR_U32(ctx, 2); // FEAT-KBM5k
        float out[4]; // FEAT-KBM5k
        std::memcpy(out, rdram + sPhys, 16); // FEAT-KBM5k
        hitOut[0] = out[0]; hitOut[1] = out[1]; hitOut[2] = out[2]; // FEAT-KBM5k
        if (hit) *hit = (v0 & 1u) != 0u; // FEAT-KBM5k
    } // FEAT-KBM5p
    *ctx = saved; // FEAT-KBM5k
    std::memcpy(rdram + sPhys, savedStack, 16); // FEAT-KBM5k
    return done; // FEAT-KBM5p
}

bool ps2xFreeCamActive()
{
    return s_fcActiveAtomic.load(std::memory_order_relaxed);
}

void ps2xFreeCamToggle()
{
    if (!ps2xFreeCamEnabled())
        return;
    std::lock_guard<std::mutex> lock(s_fcMutex);
    if (!s_fc.cameraSeen)
    {
        ps2xSafeLog("[freecam] no camera seen\n");
        return;
    }
    s_fc.active = !s_fc.active;
    s_fcActiveAtomic.store(s_fc.active, std::memory_order_relaxed);
    if (s_fc.active)
    {
        initAnglesFromVec(s_fc, s_fc.remEye, s_fc.remFwd, s_fc.remUpY);
        s_fc.mouseDx = 0.0f;
        s_fc.mouseDy = 0.0f;
        s_fc.wheelSteps = 0.0f;
        s_fc.hasLastStep = false;
        s_fc.lastLog = std::chrono::steady_clock::now();
        s_fc.hasLastLog = true;
        ps2xSafeLog("[freecam] on pos=%.1f,%.1f,%.1f fwd=%.3f,%.3f,%.3f speed=%.0f\n",
                    s_fc.pos[0], s_fc.pos[1], s_fc.pos[2],
                    s_fc.fwd[0], s_fc.fwd[1], s_fc.fwd[2], s_fc.speed);
    }
    else
    {
        s_fc.rmbDown = false;
        s_fc.keyW = s_fc.keyS = s_fc.keyA = s_fc.keyD = s_fc.keyQ = s_fc.keyE = s_fc.keyShift = false;
        ps2xSafeLog("[freecam] off pos=%.1f,%.1f,%.1f fwd=%.3f,%.3f,%.3f speed=%.0f\n",
                    s_fc.pos[0], s_fc.pos[1], s_fc.pos[2],
                    s_fc.fwd[0], s_fc.fwd[1], s_fc.fwd[2], s_fc.speed);
    }
}

void ps2xFreeCamSetKeys(bool w, bool s, bool a, bool d, bool q, bool e, bool shift)
{
    std::lock_guard<std::mutex> lock(s_fcMutex);
    s_fc.keyW = w;
    s_fc.keyS = s;
    s_fc.keyA = a;
    s_fc.keyD = d;
    s_fc.keyQ = q;
    s_fc.keyE = e;
    s_fc.keyShift = shift;
}

void ps2xFreeCamSetRmb(bool down)
{
    std::lock_guard<std::mutex> lock(s_fcMutex);
    s_fc.rmbDown = down;
    if (!down)
    {
        s_fc.mouseDx = 0.0f;
        s_fc.mouseDy = 0.0f;
    }
}

void ps2xFreeCamAddMouseDelta(float dx, float dy)
{
    std::lock_guard<std::mutex> lock(s_fcMutex);
    if (s_fc.active && s_fc.rmbDown)
    {
        s_fc.mouseDx += dx;
        s_fc.mouseDy += dy;
    }
}

void ps2xFreeCamAddWheel(float steps)
{
    std::lock_guard<std::mutex> lock(s_fcMutex);
    if (s_fc.active)
        s_fc.wheelSteps += steps;
}

bool ps2xFreeCamWantsRelativeMouse()
{
    std::lock_guard<std::mutex> lock(s_fcMutex);
    return s_fc.active && s_fc.rmbDown;
}

Ps2FreeCamInfo ps2xFreeCamGetInfo()
{
    Ps2FreeCamInfo out;
    out.enabled = ps2xFreeCamEnabled();
    std::lock_guard<std::mutex> lock(s_fcMutex);
    out.active = s_fc.active;
    out.cameraSeen = s_fc.cameraSeen;
    std::memcpy(out.pos, s_fc.pos, sizeof(out.pos));
    std::memcpy(out.fwd, s_fc.fwd, sizeof(out.fwd));
    out.speed = s_fc.speed;
    return out;
}

void ps2xFreeCamHoldPose(bool on, const float pos[3], const float fwd[3]) // DEV-BENCH1
{
    std::lock_guard<std::mutex> lock(s_fcMutex); // DEV-BENCH1
    if (on) // DEV-BENCH1
    {
        s_fc.active = true; // DEV-BENCH1
        s_fcActiveAtomic.store(true, std::memory_order_relaxed); // DEV-BENCH1
        if (pos && fwd) // DEV-BENCH1
        {
            initAnglesFromVec(s_fc, pos, fwd, 1.0f); // DEV-BENCH1
        }
        s_fc.rmbDown = false; // DEV-BENCH1
        s_fc.keyW = s_fc.keyS = s_fc.keyA = s_fc.keyD = s_fc.keyQ = s_fc.keyE = s_fc.keyShift = false; // DEV-BENCH1
        s_fc.mouseDx = 0.0f; // DEV-BENCH1
        s_fc.mouseDy = 0.0f; // DEV-BENCH1
        s_fc.wheelSteps = 0.0f; // DEV-BENCH1
        s_fc.hasLastStep = false; // DEV-BENCH1
    }
    else // DEV-BENCH1
    {
        s_fc.active = false; // DEV-BENCH1
        s_fcActiveAtomic.store(false, std::memory_order_relaxed); // DEV-BENCH1
        s_fc.rmbDown = false; // DEV-BENCH1
        s_fc.keyW = s_fc.keyS = s_fc.keyA = s_fc.keyD = s_fc.keyQ = s_fc.keyE = s_fc.keyShift = false; // DEV-BENCH1
        s_fc.mouseDx = 0.0f; // DEV-BENCH1
        s_fc.mouseDy = 0.0f; // DEV-BENCH1
        s_fc.wheelSteps = 0.0f; // DEV-BENCH1
        s_fc.hasLastStep = false; // DEV-BENCH1
    }
}

bool ps2xFreeCamGetGameCamera(float eye[3], float fwd[3]) // DEV-BENCH1
{
    std::lock_guard<std::mutex> lock(s_fcMutex); // DEV-BENCH1
    if (eye) // DEV-BENCH1
    {
        std::memcpy(eye, s_fc.remEye, sizeof(s_fc.remEye)); // DEV-BENCH1
    }
    if (fwd) // DEV-BENCH1
    {
        std::memcpy(fwd, s_fc.remFwd, sizeof(s_fc.remFwd)); // DEV-BENCH1
    }
    return s_fc.cameraSeen; // DEV-BENCH1
}
