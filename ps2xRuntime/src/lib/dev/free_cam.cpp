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
#include <thread> // DIAG-OCC1
#include <string> // DIAG-SIM1
#include <unordered_map> // DIAG-SIM1
#include <unordered_set> // DIAG-SIM1
#include <utility> // DIAG-SIM1
#include <vector> // DIAG-SIM1
#include <iterator> // DIAG-SIM1
#ifdef _WIN32 // DIAG-OCC1
#ifndef NOMINMAX // DIAG-OCC1
#define NOMINMAX // DIAG-OCC1
#endif // DIAG-OCC1
#ifndef WIN32_LEAN_AND_MEAN // DIAG-OCC1
#define WIN32_LEAN_AND_MEAN // DIAG-OCC1
#endif // DIAG-OCC1
#include <windows.h> // DIAG-OCC1
#endif // DIAG-OCC1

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

// DIAG-OCC1: occluder / visibility diagnostic (PS2X_OCC_TEST, PS2X_OCC_LOG)
PS2Runtime::RecompiledFunction s_occBuildOrig = nullptr; // DIAG-OCC1
PS2Runtime::RecompiledFunction s_occClearFn = nullptr; // DIAG-OCC1
PS2Runtime::RecompiledFunction s_occVisOrig = nullptr; // DIAG-OCC1
bool s_occTest = false; // DIAG-OCC1
std::atomic<uint32_t> s_occBuilt{0}, s_occTests{0}, s_occPass{0}; // DIAG-OCC1
std::mutex s_occMutex; // DIAG-OCC1: guards the phase clock and the logged-mesh table

void occBeep(int count) // DIAG-OCC1
{ // DIAG-OCC1
#ifdef _WIN32 // DIAG-OCC1
    std::thread([count]() { // DIAG-OCC1
        for (int i = 0; i < count; ++i) // DIAG-OCC1
        { // DIAG-OCC1
            ::Beep(1000, 90); // DIAG-OCC1
            std::this_thread::sleep_for(std::chrono::milliseconds(90)); // DIAG-OCC1
        } // DIAG-OCC1
    }).detach(); // DIAG-OCC1
#else // DIAG-OCC1
    (void)count; // DIAG-OCC1
#endif // DIAG-OCC1
} // DIAG-OCC1

int occTick() // DIAG-OCC1: ends an interval every 4 s and returns the current phase
{ // DIAG-OCC1
    std::lock_guard<std::mutex> lock(s_occMutex); // DIAG-OCC1
    static int s_phase = 0; // DIAG-OCC1
    static unsigned s_lines = 0; // DIAG-OCC1
    static auto s_start = std::chrono::steady_clock::now(); // DIAG-OCC1
    const auto now = std::chrono::steady_clock::now(); // DIAG-OCC1
    if (now - s_start >= std::chrono::seconds(4)) // DIAG-OCC1
    { // DIAG-OCC1
        s_start = now; // DIAG-OCC1
        const uint32_t built = s_occBuilt.exchange(0); // DIAG-OCC1
        const uint32_t tests = s_occTests.exchange(0); // DIAG-OCC1
        const uint32_t pass = s_occPass.exchange(0); // DIAG-OCC1
        if (s_lines < 300) // DIAG-OCC1
        { // DIAG-OCC1
            ++s_lines; // DIAG-OCC1
            ps2xSafeLog("[occ] phase=%d built=%u tests=%u pass=%u\n", s_phase, built, tests, pass); // DIAG-OCC1
        } // DIAG-OCC1
        if (s_occTest) // DIAG-OCC1
        { // DIAG-OCC1
            s_phase = (s_phase + 1) % 3; // DIAG-OCC1
            occBeep(s_phase + 1); // DIAG-OCC1
        } // DIAG-OCC1
    } // DIAG-OCC1
    return s_phase; // DIAG-OCC1
} // DIAG-OCC1

void occLogMesh(const uint8_t *rdram, uint32_t mesh, const float cam[3]) // DIAG-OCC1
{ // DIAG-OCC1
    const uint32_t m = mesh & 0x1FFFFFFu; // DIAG-OCC1
    if (m + 0x70u > PS2_RAM_SIZE) return; // DIAG-OCC1
    { // DIAG-OCC1
        std::lock_guard<std::mutex> lock(s_occMutex); // DIAG-OCC1
        static uint32_t s_seen[60]; // DIAG-OCC1
        static unsigned s_count = 0; // DIAG-OCC1
        for (unsigned i = 0; i < s_count; ++i) // DIAG-OCC1
            if (s_seen[i] == mesh) return; // DIAG-OCC1
        if (s_count >= 60) return; // DIAG-OCC1
        s_seen[s_count++] = mesh; // DIAG-OCC1
    } // DIAG-OCC1
    char name[33] = {}; // DIAG-OCC1
    std::memcpy(name, rdram + m, 32); // DIAG-OCC1
    for (int i = 0; i < 32 && name[i] != '\0'; ++i) // DIAG-OCC1
        if (name[i] < 0x20 || name[i] > 0x7E) name[i] = '.'; // DIAG-OCC1
    auto rd32 = [rdram](uint32_t addr) -> uint32_t { // DIAG-OCC1
        const uint32_t p = addr & 0x1FFFFFFu; // DIAG-OCC1
        uint32_t v = 0; // DIAG-OCC1
        if (p + 4u <= PS2_RAM_SIZE) std::memcpy(&v, rdram + p, 4); // DIAG-OCC1
        return v; // DIAG-OCC1
    }; // DIAG-OCC1
    const int32_t faces = static_cast<int32_t>(rd32(m + 0x6Cu)); // DIAG-OCC1
    const uint32_t list = rd32(m + 0x64u); // DIAG-OCC1
    int edges = -1, planes = -1; // DIAG-OCC1
    if (list != 0u) // DIAG-OCC1
    { // DIAG-OCC1
        planes = static_cast<int32_t>(rd32(list + 4u) - rd32(list)) / 16; // DIAG-OCC1
        edges = static_cast<int32_t>(rd32(list + 0x10u) - rd32(list + 0xCu)) / 4; // DIAG-OCC1
    } // DIAG-OCC1
    ps2xSafeLog("[occ] mesh=%08x name=%.31s faces=%d edges=%d planes=%d cam=%.0f,%.0f,%.0f\n", // DIAG-OCC1
                mesh, name, faces, edges, planes, cam[0], cam[1], cam[2]); // DIAG-OCC1
} // DIAG-OCC1

void occBuildHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) // DIAG-OCC1: 0x26BF30
{ // DIAG-OCC1
    const int phase = occTick(); // DIAG-OCC1
    s_occBuilt.fetch_add(1, std::memory_order_relaxed); // DIAG-OCC1
    const uint32_t ra = GPR_U32(ctx, 31); // DIAG-OCC1
    const uint32_t mesh = GPR_U32(ctx, 4); // DIAG-OCC1
    float cam[4]; // DIAG-OCC1
    _mm_storeu_ps(cam, _mm_castsi128_ps(ctx->r[5])); // DIAG-OCC1
    if (phase == 1 && s_occClearFn) // DIAG-OCC1
    { // DIAG-OCC1
        ctx->pc = 0x26C180u; // DIAG-OCC1
        s_occClearFn(rdram, ctx, runtime); // DIAG-OCC1
        return; // DIAG-OCC1
    } // DIAG-OCC1
    s_occBuildOrig(rdram, ctx, runtime); // DIAG-OCC1
    if (phase == 0 && static_cast<uint32_t>(ctx->pc) == ra) // DIAG-OCC1
        occLogMesh(rdram, mesh, cam); // DIAG-OCC1
} // DIAG-OCC1

void occVisHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) // DIAG-OCC1: 0x26C4B0
{ // DIAG-OCC1
    const int phase = occTick(); // DIAG-OCC1
    const uint32_t ra = GPR_U32(ctx, 31); // DIAG-OCC1
    s_occVisOrig(rdram, ctx, runtime); // DIAG-OCC1
    if (static_cast<uint32_t>(ctx->pc) != ra) return; // DIAG-OCC1
    s_occTests.fetch_add(1, std::memory_order_relaxed); // DIAG-OCC1
    if (GPR_U32(ctx, 2) != 0u) s_occPass.fetch_add(1, std::memory_order_relaxed); // DIAG-OCC1
    if (phase == 2) ctx->r[2] = _mm_set_epi64x(0, 1); // DIAG-OCC1
} // DIAG-OCC1
// DIAG-SIM1: model pose / spring / chain sanity diagnostic (PS2X_SIM_LOG=1). Read-only on guest state.
PS2Runtime::RecompiledFunction s_simPoseOrig = nullptr; // DIAG-SIM1
PS2Runtime::RecompiledFunction s_simSpringOrig = nullptr; // DIAG-SIM1
PS2Runtime::RecompiledFunction s_simChainOrig = nullptr; // DIAG-SIM1
std::mutex s_simMutex; // DIAG-SIM1: guards everything below
struct SimModel // DIAG-SIM1
{ // DIAG-SIM1
    uint32_t joints = 0; // DIAG-SIM1
    uint32_t mats = 0; // DIAG-SIM1
    int32_t count = 0; // DIAG-SIM1
    std::vector<float> firstDist; // DIAG-SIM1: -1 = not measured yet
    std::vector<float> lastDist; // DIAG-SIM1
    std::chrono::steady_clock::time_point seen; // DIAG-SIM1
}; // DIAG-SIM1
std::unordered_map<uint32_t, SimModel> s_simModels; // DIAG-SIM1
std::unordered_map<std::string, int> s_simPoseNameLines; // DIAG-SIM1
std::unordered_map<std::string, int> s_simSpringBadNames; // DIAG-SIM1
std::unordered_set<std::string> s_simSpringSeen; // DIAG-SIM1
std::unordered_set<uint32_t> s_simChainSeen; // DIAG-SIM1
unsigned s_simPoseLines = 0, s_simSpringBadTotal = 0, s_simChainLines = 0; // DIAG-SIM1
uint32_t s_simPose = 0, s_simSpring = 0, s_simChain = 0; // DIAG-SIM1: counts since last heartbeat
uint32_t s_simBadPose = 0, s_simBadSpring = 0, s_simBadChain = 0; // DIAG-SIM1
float s_simDtMin = 0.0f, s_simDtMax = 0.0f; // DIAG-SIM1
bool s_simDtAny = false; // DIAG-SIM1
const uint8_t *simPtr(const uint8_t *rdram, uint32_t addr, uint32_t len) // DIAG-SIM1
{ // DIAG-SIM1
    const uint32_t p = addr & 0x1FFFFFFu; // DIAG-SIM1
    return (len <= PS2_RAM_SIZE && p <= PS2_RAM_SIZE - len) ? rdram + p : nullptr; // DIAG-SIM1
} // DIAG-SIM1
uint32_t simRd32(const uint8_t *rdram, uint32_t addr) // DIAG-SIM1
{ // DIAG-SIM1
    uint32_t v = 0; // DIAG-SIM1
    if (const uint8_t *p = simPtr(rdram, addr, 4u)) std::memcpy(&v, p, 4); // DIAG-SIM1
    return v; // DIAG-SIM1
} // DIAG-SIM1
int32_t simRdS16(const uint8_t *rdram, uint32_t addr) // DIAG-SIM1
{ // DIAG-SIM1
    int16_t v = 0; // DIAG-SIM1
    if (const uint8_t *p = simPtr(rdram, addr, 2u)) std::memcpy(&v, p, 2); // DIAG-SIM1
    return v; // DIAG-SIM1
} // DIAG-SIM1
float simRdF(const uint8_t *rdram, uint32_t addr) // DIAG-SIM1
{ // DIAG-SIM1
    float v = 0.0f; // DIAG-SIM1
    if (const uint8_t *p = simPtr(rdram, addr, 4u)) std::memcpy(&v, p, 4); // DIAG-SIM1
    return v; // DIAG-SIM1
} // DIAG-SIM1
void simRdVec4(const uint8_t *rdram, uint32_t addr, float out[4]) // DIAG-SIM1
{ // DIAG-SIM1
    out[0] = out[1] = out[2] = out[3] = 0.0f; // DIAG-SIM1
    if (const uint8_t *p = simPtr(rdram, addr, 16u)) std::memcpy(out, p, 16); // DIAG-SIM1
} // DIAG-SIM1
void simRdMat(const uint8_t *rdram, uint32_t addr, float out[4][4]) // DIAG-SIM1
{ // DIAG-SIM1
    for (int r = 0; r < 4; ++r) simRdVec4(rdram, addr + static_cast<uint32_t>(r) * 16u, out[r]); // DIAG-SIM1
} // DIAG-SIM1
bool simFinite(float f) // DIAG-SIM1: bit test, safe under fast math
{ // DIAG-SIM1
    uint32_t b = 0; // DIAG-SIM1
    std::memcpy(&b, &f, 4); // DIAG-SIM1
    return (b & 0x7F800000u) != 0x7F800000u; // DIAG-SIM1
} // DIAG-SIM1
bool simFinite3(const float v[3]) // DIAG-SIM1
{ // DIAG-SIM1
    return simFinite(v[0]) && simFinite(v[1]) && simFinite(v[2]); // DIAG-SIM1
} // DIAG-SIM1
float simLen3(const float v[3]) // DIAG-SIM1
{ // DIAG-SIM1
    return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); // DIAG-SIM1
} // DIAG-SIM1
float simDist3(const float a[3], const float b[3]) // DIAG-SIM1
{ // DIAG-SIM1
    const float d[3] = {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; // DIAG-SIM1
    return simLen3(d); // DIAG-SIM1
} // DIAG-SIM1
int simMatBad(const float m[4][4]) // DIAG-SIM1: 0 ok, 1 NONFINITE, 2 ROWLEN
{ // DIAG-SIM1
    for (int r = 0; r < 4; ++r) // DIAG-SIM1
        for (int c = 0; c < 4; ++c) // DIAG-SIM1
            if (!simFinite(m[r][c])) return 1; // DIAG-SIM1
    for (int r = 0; r < 3; ++r) // DIAG-SIM1
        if (simLen3(m[r]) > 20.0f) return 2; // DIAG-SIM1
    return 0; // DIAG-SIM1
} // DIAG-SIM1
void simName(const uint8_t *rdram, uint32_t addr, char out[33]) // DIAG-SIM1
{ // DIAG-SIM1
    std::memset(out, 0, 33); // DIAG-SIM1
    if (const uint8_t *p = simPtr(rdram, addr, 32u)) std::memcpy(out, p, 32); // DIAG-SIM1
    for (int i = 0; i < 32 && out[i] != '\0'; ++i) // DIAG-SIM1
        if (out[i] < 0x20 || out[i] > 0x7E) out[i] = '.'; // DIAG-SIM1
} // DIAG-SIM1
void simHeartbeat(const uint8_t *rdram) // DIAG-SIM1: caller holds s_simMutex
{ // DIAG-SIM1
    static unsigned s_beats = 0; // DIAG-SIM1
    static auto s_last = std::chrono::steady_clock::now(); // DIAG-SIM1
    const float dt = simRdF(rdram, 0x635488u); // DIAG-SIM1
    if (simFinite(dt)) // DIAG-SIM1
    { // DIAG-SIM1
        s_simDtMin = s_simDtAny ? (std::min)(s_simDtMin, dt) : dt; // DIAG-SIM1
        s_simDtMax = s_simDtAny ? (std::max)(s_simDtMax, dt) : dt; // DIAG-SIM1
        s_simDtAny = true; // DIAG-SIM1
    } // DIAG-SIM1
    const auto now = std::chrono::steady_clock::now(); // DIAG-SIM1
    if (now - s_last < std::chrono::seconds(4)) return; // DIAG-SIM1
    s_last = now; // DIAG-SIM1
    if (s_beats < 400) // DIAG-SIM1
    { // DIAG-SIM1
        ++s_beats; // DIAG-SIM1
        ps2xSafeLog("[sim] hb pose=%u spring=%u chain=%u badpose=%u badspring=%u badchain=%u models=%zu dtmin=%g dtmax=%g\n", // DIAG-SIM1
                    s_simPose, s_simSpring, s_simChain, s_simBadPose, s_simBadSpring, s_simBadChain, // DIAG-SIM1
                    s_simModels.size(), s_simDtMin, s_simDtMax); // DIAG-SIM1
    } // DIAG-SIM1
    s_simPose = s_simSpring = s_simChain = 0; // DIAG-SIM1
    s_simBadPose = s_simBadSpring = s_simBadChain = 0; // DIAG-SIM1
    s_simDtMin = s_simDtMax = 0.0f; // DIAG-SIM1
    s_simDtAny = false; // DIAG-SIM1
} // DIAG-SIM1
void simF12Dump(const uint8_t *rdram) // DIAG-SIM1: caller holds s_simMutex
{ // DIAG-SIM1
#ifdef _WIN32 // DIAG-SIM1
    static bool s_down = false; // DIAG-SIM1
    const bool down = (::GetAsyncKeyState(VK_F12) & 0x8000) != 0; // DIAG-SIM1
    const bool pressed = down && !s_down; // DIAG-SIM1
    s_down = down; // DIAG-SIM1
    if (!pressed) return; // DIAG-SIM1
    occBeep(1); // DIAG-SIM1
    const auto now = std::chrono::steady_clock::now(); // DIAG-SIM1
    int lines = 0; // DIAG-SIM1
    for (const auto &kv : s_simModels) // DIAG-SIM1
    { // DIAG-SIM1
        const SimModel &e = kv.second; // DIAG-SIM1
        if (now - e.seen > std::chrono::milliseconds(500)) continue; // DIAG-SIM1
        if (lines >= 400) break; // DIAG-SIM1
        ++lines; // DIAG-SIM1
        ps2xSafeLog("[sim] F12 model=%08x joints=%d\n", kv.first, e.count); // DIAG-SIM1
        std::vector<std::pair<float, int>> ratios; // DIAG-SIM1
        for (int i = 0; i < e.count; ++i) // DIAG-SIM1
            if (e.firstDist[i] >= 0.0f) // DIAG-SIM1
                ratios.emplace_back(e.lastDist[i] / (std::max)(e.firstDist[i], 0.1f), i); // DIAG-SIM1
        std::sort(ratios.begin(), ratios.end(), [](const std::pair<float, int> &a, const std::pair<float, int> &b) { return a.first > b.first; }); // DIAG-SIM1
        std::vector<int> pick; // DIAG-SIM1
        for (size_t k = 0; k < ratios.size() && k < 6; ++k) pick.push_back(ratios[k].second); // DIAG-SIM1
        for (int i = 0; i < e.count; ++i) // DIAG-SIM1
        { // DIAG-SIM1
            char name[33]; // DIAG-SIM1
            simName(rdram, e.joints + static_cast<uint32_t>(i) * 0x30u, name); // DIAG-SIM1
            if (std::strncmp(name, "prg_", 4) == 0 && std::find(pick.begin(), pick.end(), i) == pick.end()) pick.push_back(i); // DIAG-SIM1
        } // DIAG-SIM1
        for (int i : pick) // DIAG-SIM1
        { // DIAG-SIM1
            if (lines >= 400) break; // DIAG-SIM1
            ++lines; // DIAG-SIM1
            const uint32_t joint = e.joints + static_cast<uint32_t>(i) * 0x30u; // DIAG-SIM1
            char name[33]; // DIAG-SIM1
            simName(rdram, joint, name); // DIAG-SIM1
            float m[4][4]; // DIAG-SIM1
            simRdMat(rdram, e.mats + static_cast<uint32_t>(i) * 0x40u, m); // DIAG-SIM1
            ps2xSafeLog("[sim] F12  joint=%d name=%.31s parent=%d first=%.2f last=%.2f trans=%g,%g,%g rowlen=%g,%g,%g\n", // DIAG-SIM1
                        i, name, static_cast<int32_t>(simRd32(rdram, joint + 0x20u)), e.firstDist[i], e.lastDist[i], // DIAG-SIM1
                        m[3][0], m[3][1], m[3][2], simLen3(m[0]), simLen3(m[1]), simLen3(m[2])); // DIAG-SIM1
        } // DIAG-SIM1
    } // DIAG-SIM1
#else // DIAG-SIM1
    (void)rdram; // DIAG-SIM1
#endif // DIAG-SIM1
} // DIAG-SIM1
void simPoseHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) // DIAG-SIM1: 0x23CE90
{ // DIAG-SIM1
    if (static_cast<uint32_t>(ctx->pc) != 0x23CE90u) // DIAG-SIM1: resume after a yield
    { // DIAG-SIM1
        s_simPoseOrig(rdram, ctx, runtime); // DIAG-SIM1
        return; // DIAG-SIM1
    } // DIAG-SIM1
    const uint32_t ra = GPR_U32(ctx, 31); // DIAG-SIM1
    const uint32_t model = GPR_U32(ctx, 4); // DIAG-SIM1
    s_simPoseOrig(rdram, ctx, runtime); // DIAG-SIM1
    if (static_cast<uint32_t>(ctx->pc) != ra) return; // DIAG-SIM1
    const uint32_t mats = GPR_U32(ctx, 2); // DIAG-SIM1
    const int32_t count = static_cast<int32_t>(simRd32(rdram, model + 0xC4u)); // DIAG-SIM1
    const uint32_t joints = simRd32(rdram, model + 0xD0u); // DIAG-SIM1
    std::lock_guard<std::mutex> lock(s_simMutex); // DIAG-SIM1
    ++s_simPose; // DIAG-SIM1
    simHeartbeat(rdram); // DIAG-SIM1
    if (mats != 0u && joints != 0u && count > 0 && count <= 256) // DIAG-SIM1
    { // DIAG-SIM1
        const auto now = std::chrono::steady_clock::now(); // DIAG-SIM1
        if (s_simModels.size() > 512) // DIAG-SIM1
            for (auto it = s_simModels.begin(); it != s_simModels.end();) // DIAG-SIM1
                it = (now - it->second.seen > std::chrono::seconds(5)) ? s_simModels.erase(it) : std::next(it); // DIAG-SIM1
        SimModel &e = s_simModels[model]; // DIAG-SIM1
        if (e.joints != joints || e.count != count) // DIAG-SIM1
        { // DIAG-SIM1
            e.joints = joints; // DIAG-SIM1
            e.count = count; // DIAG-SIM1
            e.firstDist.assign(count, -1.0f); // DIAG-SIM1
            e.lastDist.assign(count, 0.0f); // DIAG-SIM1
        } // DIAG-SIM1
        e.mats = mats; // DIAG-SIM1
        e.seen = now; // DIAG-SIM1
        for (int i = 0; i < count; ++i) // DIAG-SIM1
        { // DIAG-SIM1
            const uint32_t joint = joints + static_cast<uint32_t>(i) * 0x30u; // DIAG-SIM1
            const int32_t parent = static_cast<int32_t>(simRd32(rdram, joint + 0x20u)); // DIAG-SIM1
            float m[4][4]; // DIAG-SIM1
            simRdMat(rdram, mats + static_cast<uint32_t>(i) * 0x40u, m); // DIAG-SIM1
            int reason = simMatBad(m); // DIAG-SIM1
            float dist = 0.0f; // DIAG-SIM1
            if (parent >= 0 && parent < count && simFinite3(m[3])) // DIAG-SIM1
            { // DIAG-SIM1
                float pt[4]; // DIAG-SIM1
                simRdVec4(rdram, mats + static_cast<uint32_t>(parent) * 0x40u + 0x30u, pt); // DIAG-SIM1
                if (simFinite3(pt)) // DIAG-SIM1
                { // DIAG-SIM1
                    dist = simDist3(m[3], pt); // DIAG-SIM1
                    if (e.firstDist[i] < 0.0f) e.firstDist[i] = dist; // DIAG-SIM1
                    e.lastDist[i] = dist; // DIAG-SIM1
                    if (reason == 0 && dist > 4.0f * e.firstDist[i] + 5.0f) reason = 3; // DIAG-SIM1
                } // DIAG-SIM1
            } // DIAG-SIM1
            if (reason == 0) continue; // DIAG-SIM1
            ++s_simBadPose; // DIAG-SIM1
            if (s_simPoseLines >= 300) continue; // DIAG-SIM1
            char name[33]; // DIAG-SIM1
            simName(rdram, joint, name); // DIAG-SIM1
            int &perName = s_simPoseNameLines[name]; // DIAG-SIM1
            if (perName >= 4) continue; // DIAG-SIM1
            ++perName; // DIAG-SIM1
            ++s_simPoseLines; // DIAG-SIM1
            ps2xSafeLog("[sim] pose BAD reason=%d model=%08x ra=%08x joint=%d/%d name=%.31s parent=%d first=%.2f dist=%.2f row0=%g,%g,%g row1=%g,%g,%g row2=%g,%g,%g trans=%g,%g,%g\n", // DIAG-SIM1
                        reason, model, ra, i, count, name, parent, e.firstDist[i], dist, // DIAG-SIM1
                        m[0][0], m[0][1], m[0][2], m[1][0], m[1][1], m[1][2], // DIAG-SIM1
                        m[2][0], m[2][1], m[2][2], m[3][0], m[3][1], m[3][2]); // DIAG-SIM1
        } // DIAG-SIM1
    } // DIAG-SIM1
    simF12Dump(rdram); // DIAG-SIM1
} // DIAG-SIM1
void simSpringHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) // DIAG-SIM1: 0x4FC7B4
{ // DIAG-SIM1
    const uint32_t obj = GPR_U32(ctx, 4); // DIAG-SIM1
    const uint8_t *p = simPtr(rdram, obj, 0xD0u); // DIAG-SIM1
    if (static_cast<uint32_t>(ctx->pc) != 0x4FC7B4u || !p) // DIAG-SIM1
    { // DIAG-SIM1
        s_simSpringOrig(rdram, ctx, runtime); // DIAG-SIM1
        return; // DIAG-SIM1
    } // DIAG-SIM1
    const uint32_t ra = GPR_U32(ctx, 31); // DIAG-SIM1
    uint8_t before[0x90]; // DIAG-SIM1: obj+0x40..0xCF
    std::memcpy(before, p + 0x40, sizeof(before)); // DIAG-SIM1
    s_simSpringOrig(rdram, ctx, runtime); // DIAG-SIM1
    if (static_cast<uint32_t>(ctx->pc) != ra) return; // DIAG-SIM1
    // rest, pivot, anchor, tip, direction, velocity, home: 16 bytes apart from obj+0x40 // DIAG-SIM1
    float after[7][4]; // DIAG-SIM1
    std::memcpy(after, p + 0x40, sizeof(after)); // DIAG-SIM1
    int reason = 0; // DIAG-SIM1
    for (int v = 0; v < 7; ++v) // DIAG-SIM1
        if (!simFinite3(after[v])) reason = 1; // DIAG-SIM1
    if (reason == 0) // DIAG-SIM1
    { // DIAG-SIM1
        const float dirLen = simLen3(after[4]); // DIAG-SIM1
        if (dirLen < 0.5f || dirLen > 1.5f) reason = 2; // DIAG-SIM1
        else if (simLen3(after[5]) > 1000.0f) reason = 3; // DIAG-SIM1
    } // DIAG-SIM1
    char name[33]; // DIAG-SIM1
    simName(rdram, obj + 0x10u, name); // DIAG-SIM1
    std::lock_guard<std::mutex> lock(s_simMutex); // DIAG-SIM1
    ++s_simSpring; // DIAG-SIM1
    if (s_simSpringSeen.size() < 80 && s_simSpringSeen.insert(name).second) // DIAG-SIM1
        ps2xSafeLog("[sim] spring name=%s model=%08x joint=%d\n", name, simRd32(rdram, obj + 4u), static_cast<int32_t>(simRd32(rdram, obj + 0x30u))); // DIAG-SIM1
    if (reason == 0) return; // DIAG-SIM1
    ++s_simBadSpring; // DIAG-SIM1
    if (s_simSpringBadTotal >= 100) return; // DIAG-SIM1
    int &perName = s_simSpringBadNames[name]; // DIAG-SIM1
    if (perName >= 3) return; // DIAG-SIM1
    ++perName; // DIAG-SIM1
    ++s_simSpringBadTotal; // DIAG-SIM1
    float tail[7]; // DIAG-SIM1: restLength, damping, minCosine, stiffness, gravity, length, jitter
    std::memcpy(tail, p + 0xB0, sizeof(tail)); // DIAG-SIM1
    ps2xSafeLog("[sim] spring BAD name=%s reason=%d dt=%g restlen=%g damp=%g mincos=%g stiff=%g grav=%g len=%g jitter=%g\n", // DIAG-SIM1
                name, reason, simRdF(rdram, 0x635488u), tail[0], tail[1], tail[2], tail[3], tail[4], tail[5], tail[6]); // DIAG-SIM1
    float prev[7][4]; // DIAG-SIM1
    std::memcpy(prev, before, sizeof(prev)); // DIAG-SIM1
    auto dump = [](const char *tag, const float s[7][4]) { // DIAG-SIM1
        ps2xSafeLog("[sim] spring %s tip=%g,%g,%g dir=%g,%g,%g vel=%g,%g,%g home=%g,%g,%g anchor=%g,%g,%g\n", tag, // DIAG-SIM1
                    s[3][0], s[3][1], s[3][2], s[4][0], s[4][1], s[4][2], s[5][0], s[5][1], s[5][2], // DIAG-SIM1
                    s[6][0], s[6][1], s[6][2], s[2][0], s[2][1], s[2][2]); // DIAG-SIM1
    }; // DIAG-SIM1
    dump("before", prev); // DIAG-SIM1
    dump("after", after); // DIAG-SIM1
} // DIAG-SIM1
void simChainHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) // DIAG-SIM1: 0x33B374
{ // DIAG-SIM1
    if (static_cast<uint32_t>(ctx->pc) != 0x33B374u) // DIAG-SIM1
    { // DIAG-SIM1
        s_simChainOrig(rdram, ctx, runtime); // DIAG-SIM1
        return; // DIAG-SIM1
    } // DIAG-SIM1
    const uint32_t ra = GPR_U32(ctx, 31); // DIAG-SIM1
    const uint32_t chain = GPR_U32(ctx, 4); // DIAG-SIM1
    s_simChainOrig(rdram, ctx, runtime); // DIAG-SIM1
    if (static_cast<uint32_t>(ctx->pc) != ra) return; // DIAG-SIM1
    const int32_t count = static_cast<int32_t>(simRd32(rdram, chain)); // DIAG-SIM1
    if (count <= 0 || count > 64) return; // DIAG-SIM1
    const float gain = simRdF(rdram, chain + 0x30u); // DIAG-SIM1
    const float stretch = simRdF(rdram, chain + 0x34u); // DIAG-SIM1
    const uint32_t links = simRd32(rdram, chain + 0x44u); // DIAG-SIM1
    if (links == 0u) return; // DIAG-SIM1
    std::lock_guard<std::mutex> lock(s_simMutex); // DIAG-SIM1
    ++s_simChain; // DIAG-SIM1
    if (s_simChainSeen.size() < 60 && s_simChainSeen.insert(chain).second) // DIAG-SIM1
        ps2xSafeLog("[sim] chain=%08x count=%d stretch=%g gain=%g root=%d\n", chain, count, stretch, gain, static_cast<int32_t>(simRd32(rdram, chain + 0x50u))); // DIAG-SIM1
    for (int i = 0; i < count; ++i) // DIAG-SIM1
    { // DIAG-SIM1
        const uint32_t link = links + static_cast<uint32_t>(i) * 0xA0u; // DIAG-SIM1
        const int32_t parent = simRdS16(rdram, link + 0x04u); // DIAG-SIM1
        const float angle = simRdF(rdram, link + 0x14u); // DIAG-SIM1
        const float length = simRdF(rdram, link + 0x18u); // DIAG-SIM1
        float w[4][4]; // DIAG-SIM1
        simRdMat(rdram, link + 0x60u, w); // DIAG-SIM1
        float pt[4] = {0.0f, 0.0f, 0.0f, 0.0f}; // DIAG-SIM1
        float dist = 0.0f; // DIAG-SIM1
        int reason = simMatBad(w); // DIAG-SIM1
        if (reason == 0 && (!simFinite(angle) || !simFinite(length))) reason = 1; // DIAG-SIM1
        if (parent >= 0 && parent < count) // DIAG-SIM1: parent taken as a link number
        { // DIAG-SIM1
            simRdVec4(rdram, links + static_cast<uint32_t>(parent) * 0xA0u + 0x90u, pt); // DIAG-SIM1
            if (simFinite3(w[3]) && simFinite3(pt)) // DIAG-SIM1
            { // DIAG-SIM1
                dist = simDist3(w[3], pt); // DIAG-SIM1
                if (reason == 0 && simFinite(length) && simFinite(stretch) && dist > length * (1.0f + stretch) * 1.5f + 1.0f) reason = 3; // DIAG-SIM1
            } // DIAG-SIM1
        } // DIAG-SIM1
        if (reason == 0) continue; // DIAG-SIM1
        ++s_simBadChain; // DIAG-SIM1
        if (s_simChainLines >= 100) continue; // DIAG-SIM1
        ++s_simChainLines; // DIAG-SIM1
        ps2xSafeLog("[sim] chain BAD chain=%08x link=%d reason=%d index=%d parent=%d obstacle=%d weight=%g low=%g high=%g angle=%g length=%g stretch=%g dist=%g dt=%g trans=%g,%g,%g ptrans=%g,%g,%g row0=%g,%g,%g row1=%g,%g,%g row2=%g,%g,%g\n", // DIAG-SIM1
                    chain, i, reason, simRdS16(rdram, link + 0x02u), parent, simRdS16(rdram, link + 0x06u), // DIAG-SIM1
                    simRdF(rdram, link + 0x08u), simRdF(rdram, link + 0x0Cu), simRdF(rdram, link + 0x10u), // DIAG-SIM1
                    angle, length, stretch, dist, simRdF(rdram, 0x635488u), w[3][0], w[3][1], w[3][2], pt[0], pt[1], pt[2], // DIAG-SIM1
                    w[0][0], w[0][1], w[0][2], w[1][0], w[1][1], w[1][2], w[2][0], w[2][1], w[2][2]); // DIAG-SIM1
    } // DIAG-SIM1
} // DIAG-SIM1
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
    { // DIAG-OCC1
        const char *eTest = std::getenv("PS2X_OCC_TEST"); // DIAG-OCC1
        const char *eLog = std::getenv("PS2X_OCC_LOG"); // DIAG-OCC1
        s_occTest = eTest && eTest[0] == '1'; // DIAG-OCC1
        if (s_occTest || (eLog && eLog[0] == '1')) // DIAG-OCC1
        { // DIAG-OCC1
            s_occClearFn = runtime.lookupFunction(0x26C180u); // DIAG-OCC1
            s_occBuildOrig = runtime.lookupFunction(0x26BF30u); // DIAG-OCC1
            if (s_occBuildOrig) runtime.registerFunction(0x26BF30u, &occBuildHook); // DIAG-OCC1
            s_occVisOrig = runtime.lookupFunction(0x26C4B0u); // DIAG-OCC1
            if (s_occVisOrig) runtime.registerFunction(0x26C4B0u, &occVisHook); // DIAG-OCC1
            ps2xSafeLog("[occ] install test=%d build=%d clear=%d vis=%d\n", s_occTest ? 1 : 0, // DIAG-OCC1
                        s_occBuildOrig ? 1 : 0, s_occClearFn ? 1 : 0, s_occVisOrig ? 1 : 0); // DIAG-OCC1
        } // DIAG-OCC1
    } // DIAG-OCC1
    { // DIAG-SIM1
        const char *eSim = std::getenv("PS2X_SIM_LOG"); // DIAG-SIM1
        if (eSim && eSim[0] == '1') // DIAG-SIM1
        { // DIAG-SIM1
            s_simPoseOrig = runtime.lookupFunction(0x23CE90u); // DIAG-SIM1
            if (s_simPoseOrig) runtime.registerFunction(0x23CE90u, &simPoseHook); // DIAG-SIM1
            s_simSpringOrig = runtime.lookupFunction(0x4FC7B4u); // DIAG-SIM1
            if (s_simSpringOrig) runtime.registerFunction(0x4FC7B4u, &simSpringHook); // DIAG-SIM1
            s_simChainOrig = runtime.lookupFunction(0x33B374u); // DIAG-SIM1
            if (s_simChainOrig) runtime.registerFunction(0x33B374u, &simChainHook); // DIAG-SIM1
            float m[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}; // DIAG-SIM1
            const int t0 = simMatBad(m); // DIAG-SIM1
            const uint32_t nanBits = 0x7FC00000u; // DIAG-SIM1
            std::memcpy(&m[1][2], &nanBits, 4); // DIAG-SIM1
            const int t1 = simMatBad(m); // DIAG-SIM1
            m[1][2] = 0.0f; // DIAG-SIM1
            m[0][0] = 100.0f; // DIAG-SIM1
            const int t2 = simMatBad(m); // DIAG-SIM1
            ps2xSafeLog("[sim] install pose=%d spring=%d chain=%d selftest=%s\n", s_simPoseOrig ? 1 : 0, // DIAG-SIM1
                        s_simSpringOrig ? 1 : 0, s_simChainOrig ? 1 : 0, (t0 == 0 && t1 == 1 && t2 == 2) ? "ok" : "FAIL"); // DIAG-SIM1
        } // DIAG-SIM1
    } // DIAG-SIM1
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
