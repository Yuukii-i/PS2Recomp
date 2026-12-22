#include "Common.h"
#include "Pad.h"
#include <chrono> // PROBE-MK
#include <utility> // PROBE-MK
#include <cstdlib> // PROBE-MK
#include <string> // FEAT-KBM5d
#include <cctype> // FEAT-KBM5d
#include <cstring> // FEAT-KBM5d
#include <cstdio> // FEAT-KBM5d

extern void ps2xSafeLog(const char *fmt, ...);

namespace // FEAT-KBM1
{ // FEAT-KBM1
    struct KbmConfig // FEAT-KBM1
    { // FEAT-KBM1
        bool enabled = true; // FEAT-KBM1
        float sens = 0.0025f; // FEAT-KBM1
        float yawSign = -1.0f; // FEAT-KBM2
        float pitchSign = 1.0f; // FEAT-KBM1
        float pitchMin = -0.96f; // FEAT-KBM1
        float pitchMax = 1.2217f; // FEAT-KBM2
        float spinRps = 4.0f; // FEAT-KBM1
        int64_t pulseMs = 120; // FEAT-KBM1
    }; // FEAT-KBM1

    const KbmConfig &kbmConfig() // FEAT-KBM1
    { // FEAT-KBM1
        static const KbmConfig s_cfg = []() { // FEAT-KBM1
            KbmConfig c; // FEAT-KBM1
            if (const char *e = std::getenv("PS2X_KBM")) // FEAT-KBM1
                c.enabled = (std::strcmp(e, "0") != 0); // FEAT-KBM1
            if (const char *e = std::getenv("PS2X_KBM_SENS")) // FEAT-KBM1
                c.sens = static_cast<float>(std::atof(e)); // FEAT-KBM1
            if (const char *e = std::getenv("PS2X_KBM_YAW_SIGN")) // FEAT-KBM1
                c.yawSign = static_cast<float>(std::atof(e)); // FEAT-KBM1
            if (const char *e = std::getenv("PS2X_KBM_PITCH_SIGN")) // FEAT-KBM1
                c.pitchSign = static_cast<float>(std::atof(e)); // FEAT-KBM1
            if (const char *e = std::getenv("PS2X_KBM_PITCH_MIN")) // FEAT-KBM1
                c.pitchMin = static_cast<float>(std::atof(e)); // FEAT-KBM1
            if (const char *e = std::getenv("PS2X_KBM_PITCH_MAX")) // FEAT-KBM1
                c.pitchMax = static_cast<float>(std::atof(e)); // FEAT-KBM1
            if (const char *e = std::getenv("PS2X_KBM_SPIN_RPS")) // FEAT-KBM1
                c.spinRps = static_cast<float>(std::atof(e)); // FEAT-KBM1
            if (const char *e = std::getenv("PS2X_KBM_PULSE_MS")) // FEAT-KBM1
                c.pulseMs = std::atoll(e); // FEAT-KBM1
            return c; // FEAT-KBM1
        }(); // FEAT-KBM1
        return s_cfg; // FEAT-KBM1
    } // FEAT-KBM1

    std::atomic<bool> g_kbmCaptured{false}; // FEAT-KBM1
    std::atomic<int64_t> g_kbmAccDx{0}; // FEAT-KBM1
    std::atomic<int64_t> g_kbmAccDy{0}; // FEAT-KBM1
    std::atomic<int64_t> g_kbmLeftClickNs{0}; // FEAT-KBM1
    std::atomic<bool> g_kbmRightHeld{false}; // FEAT-KBM1
    std::atomic<int64_t> g_kbmRightPressNs{0}; // FEAT-KBM1
    std::atomic<bool> g_kbmResetCamState{true}; // FEAT-KBM5

    bool kbmRawMode() // FEAT-KBM5
    { // FEAT-KBM5
        static const bool s_kbmRaw = []() { // FEAT-KBM5
            const char *e = std::getenv("PS2X_KBM_RAW"); // FEAT-KBM5
            return !(e && std::strcmp(e, "0") == 0); // FEAT-KBM5
        }(); // FEAT-KBM5
        return s_kbmRaw; // FEAT-KBM5
    } // FEAT-KBM5

    int64_t kbmNowNs() // FEAT-KBM1
    { // FEAT-KBM1
        return std::chrono::duration_cast<std::chrono::nanoseconds>( // FEAT-KBM1
            std::chrono::steady_clock::now().time_since_epoch()).count(); // FEAT-KBM1
    } // FEAT-KBM1

    void kbmApplyPad(ps2_stubs::PadInputState &state) // FEAT-KBM1
    { // FEAT-KBM1
        if (!kbmConfig().enabled || !g_kbmCaptured.load(std::memory_order_acquire)) // FEAT-KBM1
            return; // FEAT-KBM1
        const KbmConfig &cfg = kbmConfig(); // FEAT-KBM1
        const int64_t nowNs = kbmNowNs(); // FEAT-KBM1
        const int64_t clickNs = g_kbmLeftClickNs.load(std::memory_order_acquire); // FEAT-KBM1
        if (clickNs > 0 && (nowNs - clickNs) >= 0 && (nowNs - clickNs) < cfg.pulseMs * 1000000LL) // FEAT-KBM1
        { // FEAT-KBM1
            state.rx = 0x80u; // FEAT-KBM1
            state.ry = 0x00u; // FEAT-KBM1
        } // FEAT-KBM1
        else if (g_kbmRightHeld.load(std::memory_order_acquire)) // FEAT-KBM1
        { // FEAT-KBM1
            const int64_t pressNs = g_kbmRightPressNs.load(std::memory_order_acquire); // FEAT-KBM1
            const double sec = (nowNs > pressNs) ? (static_cast<double>(nowNs - pressNs) * 1e-9) : 0.0; // FEAT-KBM1
            const double angle = -2.0 * 3.14159265358979323846 * static_cast<double>(cfg.spinRps) * sec; // FEAT-KBM1
            const int rx = static_cast<int>(std::lround(128.0 + 127.0 * std::cos(angle))); // FEAT-KBM1
            const int ry = static_cast<int>(std::lround(128.0 - 127.0 * std::sin(angle))); // FEAT-KBM1
            state.rx = static_cast<uint8_t>(std::clamp(rx, 0, 255)); // FEAT-KBM1
            state.ry = static_cast<uint8_t>(std::clamp(ry, 0, 255)); // FEAT-KBM1
        } // FEAT-KBM1
    } // FEAT-KBM1
} // FEAT-KBM1

void ps2xKbmSetCaptured(bool captured) // FEAT-KBM1
{ // FEAT-KBM1
    if (!kbmConfig().enabled) // FEAT-KBM1
    { // FEAT-KBM1
        g_kbmCaptured.store(false, std::memory_order_release); // FEAT-KBM1
        return; // FEAT-KBM1
    } // FEAT-KBM1
    g_kbmCaptured.store(captured, std::memory_order_release); // FEAT-KBM1
    if (!captured) // FEAT-KBM1
    { // FEAT-KBM1
        g_kbmAccDx.store(0, std::memory_order_relaxed); // FEAT-KBM1
        g_kbmAccDy.store(0, std::memory_order_relaxed); // FEAT-KBM1
        g_kbmResetCamState.store(true, std::memory_order_release); // FEAT-KBM5
    } // FEAT-KBM1
} // FEAT-KBM1

bool ps2xKbmCaptured() // FEAT-KBM1
{ // FEAT-KBM1
    return kbmConfig().enabled && g_kbmCaptured.load(std::memory_order_acquire); // FEAT-KBM1
} // FEAT-KBM1

void ps2xKbmAddMouse(float dx, float dy) // FEAT-KBM1
{ // FEAT-KBM1
    if (!ps2xKbmCaptured()) // FEAT-KBM1
        return; // FEAT-KBM1
    g_kbmAccDx.fetch_add(static_cast<int64_t>(std::llround(dx * 1000.0f)), std::memory_order_relaxed); // FEAT-KBM1
    g_kbmAccDy.fetch_add(static_cast<int64_t>(std::llround(dy * 1000.0f)), std::memory_order_relaxed); // FEAT-KBM1
} // FEAT-KBM1

void ps2xKbmLeftClick() // FEAT-KBM1
{ // FEAT-KBM1
    if (!ps2xKbmCaptured()) // FEAT-KBM1
        return; // FEAT-KBM1
    const int64_t nowNs = kbmNowNs(); // FEAT-KBM1
    g_kbmLeftClickNs.store(nowNs > 0 ? nowNs : 1, std::memory_order_release); // FEAT-KBM1
} // FEAT-KBM1

void ps2xKbmSetRight(bool down) // FEAT-KBM1
{ // FEAT-KBM1
    if (!kbmConfig().enabled) // FEAT-KBM1
        return; // FEAT-KBM1
    if (down) // FEAT-KBM1
    { // FEAT-KBM1
        if (!ps2xKbmCaptured()) // FEAT-KBM1
            return; // FEAT-KBM1
        if (!g_kbmRightHeld.exchange(true, std::memory_order_acq_rel)) // FEAT-KBM1
        { // FEAT-KBM1
            const int64_t nowNs = kbmNowNs(); // FEAT-KBM1
            g_kbmRightPressNs.store(nowNs > 0 ? nowNs : 1, std::memory_order_release); // FEAT-KBM1
        } // FEAT-KBM1
    } // FEAT-KBM1
    else // FEAT-KBM1
    { // FEAT-KBM1
        g_kbmRightHeld.store(false, std::memory_order_release); // FEAT-KBM1
    } // FEAT-KBM1
} // FEAT-KBM1

static bool g_kbmForceLegacy = false; // FEAT-KBM5b
void ps2xKbmApplyCamera(uint8_t *rdram) // FEAT-KBM1
{ // FEAT-KBM1
    if (kbmRawMode() && !g_kbmForceLegacy) // FEAT-KBM5b
        return; // FEAT-KBM5
    if (!rdram || !ps2xKbmCaptured()) // FEAT-KBM1
        return; // FEAT-KBM1
    if (g_kbmAccDx.load(std::memory_order_relaxed) == 0 && // FEAT-KBM1
        g_kbmAccDy.load(std::memory_order_relaxed) == 0) // FEAT-KBM1
        return; // FEAT-KBM1
    const int64_t rawDx = g_kbmAccDx.exchange(0, std::memory_order_acq_rel); // FEAT-KBM1
    const int64_t rawDy = g_kbmAccDy.exchange(0, std::memory_order_acq_rel); // FEAT-KBM1
    if (rawDx == 0 && rawDy == 0) // FEAT-KBM1
        return; // FEAT-KBM1

    constexpr uint32_t kCamListBeginAddr = 0x647A78u; // FEAT-KBM1
    constexpr uint32_t kCamListEndAddr = 0x647A7Cu; // FEAT-KBM1
    const uint32_t physBegin = kCamListBeginAddr & 0x1FFFFFFFu; // FEAT-KBM1
    const uint32_t physEnd = kCamListEndAddr & 0x1FFFFFFFu; // FEAT-KBM1
    if (physBegin > PS2_RAM_SIZE - sizeof(uint32_t) || physEnd > PS2_RAM_SIZE - sizeof(uint32_t)) // FEAT-KBM1
        return; // FEAT-KBM1

    uint32_t begin = 0u, end = 0u; // FEAT-KBM1
    std::memcpy(&begin, rdram + physBegin, sizeof(begin)); // FEAT-KBM1
    std::memcpy(&end, rdram + physEnd, sizeof(end)); // FEAT-KBM1
    if (begin == 0u || end <= begin) // FEAT-KBM1
        return; // FEAT-KBM1

    const uint32_t count = (end - begin) / sizeof(uint32_t); // FEAT-KBM1
    if (count == 0u || count >= 64u) // FEAT-KBM1
        return; // FEAT-KBM1

    const uint32_t listPhys = begin & 0x1FFFFFFFu; // FEAT-KBM1
    const uint32_t endPhys = end & 0x1FFFFFFFu; // FEAT-KBM1
    if (listPhys > PS2_RAM_SIZE - count * sizeof(uint32_t) || endPhys > PS2_RAM_SIZE || endPhys <= listPhys) // FEAT-KBM1
        return; // FEAT-KBM1

    uint32_t targetObj = 0u; // FEAT-KBM2
    std::memcpy(&targetObj, rdram + listPhys, sizeof(targetObj)); // FEAT-KBM2
    if (targetObj == 0u) // FEAT-KBM2
        return; // FEAT-KBM2
    const uint32_t targetPhys = targetObj & 0x1FFFFFFFu; // FEAT-KBM2
    if (targetPhys > PS2_RAM_SIZE - 0x258u) // FEAT-KBM2
        return; // FEAT-KBM2

    float yaw[3]{}, pitch[3]{}; // FEAT-KBM2
    std::memcpy(yaw, rdram + targetPhys + 0x230u, sizeof(yaw)); // FEAT-KBM2
    std::memcpy(pitch, rdram + targetPhys + 0x24Cu, sizeof(pitch)); // FEAT-KBM2

    bool yawValid[3]{}; // FEAT-KBM2
    bool pitchValid[3]{}; // FEAT-KBM2
    bool anyValid = false; // FEAT-KBM2
    for (int j = 0; j < 3; ++j) // FEAT-KBM2
    { // FEAT-KBM2
        yawValid[j] = std::isfinite(yaw[j]) && std::fabs(yaw[j]) <= 7.0f; // FEAT-KBM2
        pitchValid[j] = std::isfinite(pitch[j]) && std::fabs(pitch[j]) <= 1.6f; // FEAT-KBM2
        if (yawValid[j] || pitchValid[j]) // FEAT-KBM2
            anyValid = true; // FEAT-KBM2
    } // FEAT-KBM2
    if (!anyValid) // FEAT-KBM2
        return; // FEAT-KBM2

    const KbmConfig &cfg = kbmConfig(); // FEAT-KBM1
    const float dx = static_cast<float>(rawDx) * 0.001f; // FEAT-KBM1
    const float dy = static_cast<float>(rawDy) * 0.001f; // FEAT-KBM1
    const float dYaw = dx * cfg.sens * cfg.yawSign; // FEAT-KBM1
    const float dPitch = dy * cfg.sens * cfg.pitchSign; // FEAT-KBM1
    constexpr float kPi = 3.14159265358979323846f; // FEAT-KBM1
    constexpr float kTwoPi = 2.0f * kPi; // FEAT-KBM1
    for (int j = 0; j < 3; ++j) // FEAT-KBM1
    { // FEAT-KBM1
        if (yawValid[j]) // FEAT-KBM2
        { // FEAT-KBM2
            float ny = std::fmod(yaw[j] + dYaw + kPi, kTwoPi); // FEAT-KBM2
            if (ny < 0.0f) ny += kTwoPi; // FEAT-KBM2
            yaw[j] = ny - kPi; // FEAT-KBM2
        } // FEAT-KBM2
        if (pitchValid[j]) // FEAT-KBM2
            pitch[j] = std::clamp(pitch[j] + dPitch, cfg.pitchMin, cfg.pitchMax); // FEAT-KBM2
    } // FEAT-KBM1
    std::memcpy(rdram + targetPhys + 0x230u, yaw, sizeof(yaw)); // FEAT-KBM1
    std::memcpy(rdram + targetPhys + 0x24Cu, pitch, sizeof(pitch)); // FEAT-KBM1

    static uint32_t s_lastLoggedObj = 0u; // FEAT-KBM1
    if (targetObj != s_lastLoggedObj) // FEAT-KBM1
    { // FEAT-KBM1
        s_lastLoggedObj = targetObj; // FEAT-KBM1
        uint32_t vtable = 0u; // FEAT-KBM1
        std::memcpy(&vtable, rdram + targetPhys, sizeof(vtable)); // FEAT-KBM1
        ps2xSafeLog("[kbm] cam obj=0x%08x vtable=0x%08x yaw=%.3f pitch=%.3f\n", targetObj, vtable, yaw[0], pitch[0]); // FEAT-KBM1
    } // FEAT-KBM1
    static int64_t s_lastRateLogNs = 0; // FEAT-KBM2
    const int64_t nowNs = kbmNowNs(); // FEAT-KBM2
    if (s_lastRateLogNs == 0 || (nowNs - s_lastRateLogNs) >= 2000000000LL) // FEAT-KBM2
    { // FEAT-KBM2
        s_lastRateLogNs = nowNs; // FEAT-KBM2
        ps2xSafeLog("[kbm] y=%.3f,%.3f,%.3f p=%.3f,%.3f,%.3f dyaw=%.4f\n", // FEAT-KBM2
                    yaw[0], yaw[1], yaw[2], pitch[0], pitch[1], pitch[2], dYaw); // FEAT-KBM2
    } // FEAT-KBM2
} // FEAT-KBM1

bool (*g_ps2xKbmCamSweepFn)(uint8_t *, uint32_t, const float *, float *, bool *) = nullptr; // FEAT-KBM5i
bool (*g_ps2xKbmCamRayFn)(uint8_t *, uint32_t, const float *, const float *, const float *, float *, bool *) = nullptr; // FEAT-KBM5k
struct KbmRayReq { float dir[3]; float dist; bool valid; uint32_t camObj; }; // FEAT-KBM5m
struct KbmRayRes { bool hit; float point[3]; float pivot[3]; uint32_t seq; }; // FEAT-KBM5m
KbmRayReq g_kbmRayReq = {{0.0f, 0.0f, 0.0f}, 0.0f, false, 0u}; // FEAT-KBM5m
KbmRayRes g_kbmRayRes = {false, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0u}; // FEAT-KBM5m

static float kbmEnvFloat(const char *name, float def) // FEAT-KBM5c
{ // FEAT-KBM5c
    const char *e = std::getenv(name); // FEAT-KBM5c
    if (!e || !*e) return def; // FEAT-KBM5c
    char *endp = nullptr; // FEAT-KBM5c
    const float v = std::strtof(e, &endp); // FEAT-KBM5c
    return (endp != e && std::isfinite(v)) ? v : def; // FEAT-KBM5c
} // FEAT-KBM5c
static float kbmCosTol() { static const float v = kbmEnvFloat("PS2X_KBM_COS", 0.995f); return v; } // FEAT-KBM5c
static float kbmEyeTol() { static const float v = kbmEnvFloat("PS2X_KBM_EYETOL", 30.0f); return v; } // FEAT-KBM5c
static int kbmGateMode() { static const int v = []() { const char *e = std::getenv("PS2X_KBM_GATE"); return e ? std::atoi(e) : 5; }(); return v; } // FEAT-KBM5f default 5
static bool forcePc() { static const bool v = []() { const char *e = std::getenv("PS2X_KBM_FORCEPC"); return e && std::strcmp(e, "1") == 0; }(); return v; } // FEAT-KBM5c

bool ps2xKbmViewOverride(uint8_t *rdram, float *eye, float *fwd) // FEAT-KBM3b
{ // FEAT-KBM3
    ps2xKbmApplyCamera(rdram); // FEAT-KBM3
    if (!rdram || !eye || !fwd || !kbmRawMode() || !ps2xKbmCaptured()) // FEAT-KBM5
        return false; // FEAT-KBM3

    for (int i = 0; i < 3; ++i) // FEAT-KBM3
    { // FEAT-KBM3
        if (!std::isfinite(eye[i]) || !std::isfinite(fwd[i])) // FEAT-KBM3
            return false; // FEAT-KBM3
    } // FEAT-KBM3
    const float h = std::sqrt(fwd[0] * fwd[0] + fwd[2] * fwd[2]); // FEAT-KBM3
    if (!std::isfinite(h) || h <= 1e-3f) // FEAT-KBM3
        return false; // FEAT-KBM3

    constexpr uint32_t kCamListBeginAddr = 0x647A78u; // FEAT-KBM3
    constexpr uint32_t kCamListEndAddr = 0x647A7Cu; // FEAT-KBM3
    const uint32_t physBegin = kCamListBeginAddr & 0x1FFFFFFFu; // FEAT-KBM3
    const uint32_t physEnd = kCamListEndAddr & 0x1FFFFFFFu; // FEAT-KBM3
    if (physBegin > PS2_RAM_SIZE - sizeof(uint32_t) || physEnd > PS2_RAM_SIZE - sizeof(uint32_t)) // FEAT-KBM3
        return false; // FEAT-KBM3

    uint32_t begin = 0u, end = 0u; // FEAT-KBM3
    std::memcpy(&begin, rdram + physBegin, sizeof(begin)); // FEAT-KBM3
    std::memcpy(&end, rdram + physEnd, sizeof(end)); // FEAT-KBM3
    if (begin == 0u || end <= begin) // FEAT-KBM4
        return false; // FEAT-KBM4
    const uint32_t count = (end - begin) / sizeof(uint32_t); // FEAT-KBM4
    if (count < 1u || count > 8u) // FEAT-KBM4
        return false; // FEAT-KBM4

    const uint32_t listPhys = begin & 0x1FFFFFFFu; // FEAT-KBM3
    if (listPhys > PS2_RAM_SIZE - count * sizeof(uint32_t)) // FEAT-KBM4
        return false; // FEAT-KBM3

    const float fwdLen = std::sqrt(fwd[0] * fwd[0] + fwd[1] * fwd[1] + fwd[2] * fwd[2]); // FEAT-KBM5c
    float pcDot = -2.0f, pcEyeD = -1.0f, matchDot = -2.0f, matchEyeD = -1.0f; // FEAT-KBM5c
    float realTgt[3]{}, realDist = 0.0f; // FEAT-KBM5c
    bool haveReal = false; // FEAT-KBM5c
    uint32_t targetObj = 0u; // FEAT-KBM5
    uint32_t targetPhys = 0u; // FEAT-KBM4
    bool found = false; // FEAT-KBM4
    uint32_t pcObj = 0u, pcPhys = 0u; // FEAT-KBM5b
    float pcEyeOff = 0.0f; // FEAT-KBM5b
    for (uint32_t idx = 0u; idx < count; ++idx) // FEAT-KBM4
    { // FEAT-KBM4
        uint32_t obj = 0u; // FEAT-KBM4
        std::memcpy(&obj, rdram + listPhys + idx * sizeof(uint32_t), sizeof(obj)); // FEAT-KBM4
        if (obj == 0u) // FEAT-KBM4
            continue; // FEAT-KBM4
        const uint32_t phys = obj & 0x1FFFFFFFu; // FEAT-KBM4
        if (phys > PS2_RAM_SIZE - 0x258u) // FEAT-KBM4
            continue; // FEAT-KBM4

        uint32_t vtable = 0u; // FEAT-KBM4
        std::memcpy(&vtable, rdram + phys, sizeof(vtable)); // FEAT-KBM4
        if (vtable != 0x006B19A8u) // FEAT-KBM4
            continue; // FEAT-KBM4
        if (std::memcmp(rdram + phys + 0x10u, "player_camera", 13) != 0) // FEAT-KBM4
            continue; // FEAT-KBM4

        float objEye[3]{}, objTarget[3]{}; // FEAT-KBM4
        std::memcpy(objEye, rdram + phys + 0x30u, sizeof(objEye)); // FEAT-KBM4
        std::memcpy(objTarget, rdram + phys + 0x40u, sizeof(objTarget)); // FEAT-KBM4
        const float eox = objEye[0] - eye[0], eoy = objEye[1] - eye[1], eoz = objEye[2] - eye[2]; // FEAT-KBM5b
        const float eyeOff = std::sqrt(eox * eox + eoy * eoy + eoz * eoz); // FEAT-KBM5b
        if (pcObj == 0u) // FEAT-KBM5b
        { // FEAT-KBM5b
            pcObj = obj; // FEAT-KBM5b
            pcPhys = phys; // FEAT-KBM5b
            pcEyeOff = eyeOff; // FEAT-KBM5b
        } // FEAT-KBM5b
        float dx3 = objTarget[0] - objEye[0], dy3 = objTarget[1] - objEye[1], dz3 = objTarget[2] - objEye[2]; // FEAT-KBM5c
        const float objLen = std::sqrt(dx3 * dx3 + dy3 * dy3 + dz3 * dz3); // FEAT-KBM5c
        const bool objOk = std::isfinite(objLen) && objLen > 1e-3f; // FEAT-KBM5c
        float dotV = -2.0f; // FEAT-KBM5c
        if (objOk) // FEAT-KBM5c
            dotV = (dx3 * fwd[0] + dy3 * fwd[1] + dz3 * fwd[2]) / (objLen * fwdLen); // FEAT-KBM5c
        if (pcObj == obj) // FEAT-KBM5c
        { // FEAT-KBM5c
            pcDot = dotV; // FEAT-KBM5c
            pcEyeD = eyeOff; // FEAT-KBM5c
            if (objOk) // FEAT-KBM5c
            { // FEAT-KBM5c
                realTgt[0] = objTarget[0]; realTgt[1] = objTarget[1]; realTgt[2] = objTarget[2]; // FEAT-KBM5c
                realDist = std::sqrt(dx3 * dx3 + dz3 * dz3); // FEAT-KBM5g horizontal eye-target distance
                haveReal = true; // FEAT-KBM5c
            } // FEAT-KBM5c
        } // FEAT-KBM5c
        const bool match = forcePc() || kbmGateMode() == 5 || (objOk && dotV >= kbmCosTol() && eyeOff <= kbmEyeTol()); // FEAT-KBM5c
        if (!match) // FEAT-KBM5c
            continue; // FEAT-KBM4

        targetObj = obj; // FEAT-KBM5
        targetPhys = phys; // FEAT-KBM4
        pcEyeOff = eyeOff; // FEAT-KBM5b
        matchDot = dotV; // FEAT-KBM5c
        matchEyeD = eyeOff; // FEAT-KBM5c
        found = true; // FEAT-KBM4
        break; // FEAT-KBM4
    } // FEAT-KBM4
    { // FEAT-KBM5d camera-list log + gate
        const int s_gate = kbmGateMode(); // FEAT-KBM5f default 5
        static uint32_t s_listHash = 0u; // FEAT-KBM5d
        static int64_t s_lastListLogNs = 0; // FEAT-KBM5d
        char names[8][25]{}; // FEAT-KBM5d
        uint32_t objs[8]{}; // FEAT-KBM5d
        int pcIdx = -1, camNameCount = 0; // FEAT-KBM5d
        uint32_t h32 = 2166136261u; // FEAT-KBM5d
        for (uint32_t i = 0u; i < count; ++i) // FEAT-KBM5d
        { // FEAT-KBM5d
            std::memcpy(&objs[i], rdram + listPhys + i * sizeof(uint32_t), sizeof(uint32_t)); // FEAT-KBM5d
            const uint32_t ph = objs[i] & 0x1FFFFFFFu; // FEAT-KBM5d
            if (objs[i] == 0u || ph > PS2_RAM_SIZE - 0x258u) { std::strcpy(names[i], "?"); continue; } // FEAT-KBM5d
            int n = 0; // FEAT-KBM5d
            for (; n < 24; ++n) // FEAT-KBM5d
            { // FEAT-KBM5d
                const char c = static_cast<char>(rdram[ph + 0x10u + n]); // FEAT-KBM5d
                if (c == 0) break; // FEAT-KBM5d
                if (c < 32 || c > 126) { n = -1; break; } // FEAT-KBM5d
                names[i][n] = c; // FEAT-KBM5d
            } // FEAT-KBM5d
            if (n <= 0) std::strcpy(names[i], "?"); else names[i][n] = 0; // FEAT-KBM5d
            if (std::strcmp(names[i], "player_camera") == 0 && pcIdx < 0) pcIdx = static_cast<int>(i); // FEAT-KBM5d
            std::string lower(names[i]); // FEAT-KBM5d
            for (char &ch : lower) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch))); // FEAT-KBM5d
            if (lower.find("camera") != std::string::npos) ++camNameCount; // FEAT-KBM5d
            for (const char *p = names[i]; *p; ++p) h32 = (h32 ^ static_cast<uint8_t>(*p)) * 16777619u; // FEAT-KBM5d
            h32 = (h32 ^ (i + 1u)) * 16777619u; // FEAT-KBM5d
        } // FEAT-KBM5d
        bool gateOk = true; // FEAT-KBM5d
        if (s_gate == 1) gateOk = (pcIdx == 0); // FEAT-KBM5d
        else if (s_gate == 2) gateOk = (pcIdx >= 0 && pcIdx == static_cast<int>(count) - 1); // FEAT-KBM5d
        else if (s_gate == 3) gateOk = (pcIdx >= 0 && camNameCount == 1); // FEAT-KBM5d
        static const float s_otherEye = kbmEnvFloat("PS2X_KBM_OTHEREYE", 8.0f); // FEAT-KBM5e
        static const float s_otherDot = kbmEnvFloat("PS2X_KBM_OTHERDOT", 0.98f); // FEAT-KBM5e
        float entEyeD[8]{}, entDot[8]{}; // FEAT-KBM5e
        int activeIdx = -1; // FEAT-KBM5e
        float activeScore = 1e30f; // FEAT-KBM5e
        for (uint32_t i = 0u; i < count && i < 8u; ++i) // FEAT-KBM5e
        { // FEAT-KBM5e
            entEyeD[i] = -1.0f; entDot[i] = -2.0f; // FEAT-KBM5e
            const uint32_t ph = objs[i] & 0x1FFFFFFFu; // FEAT-KBM5e
            if (objs[i] == 0u || ph > PS2_RAM_SIZE - 0x258u || static_cast<int>(i) == pcIdx || std::strcmp(names[i], "player_camera") == 0) continue; // FEAT-KBM5e
            float oe[3]{}, ot[3]{}; // FEAT-KBM5e
            std::memcpy(oe, rdram + ph + 0x30u, sizeof(oe)); // FEAT-KBM5e
            std::memcpy(ot, rdram + ph + 0x40u, sizeof(ot)); // FEAT-KBM5e
            const float ex = eye[0] - oe[0], ey = eye[1] - oe[1], ez = eye[2] - oe[2]; // FEAT-KBM5e
            const float tx = ot[0] - oe[0], ty = ot[1] - oe[1], tz = ot[2] - oe[2]; // FEAT-KBM5e
            const float tl = std::sqrt(tx * tx + ty * ty + tz * tz); // FEAT-KBM5e
            if (!std::isfinite(tl) || tl < 1e-3f || !std::isfinite(ex + ey + ez) || fwdLen < 1e-6f) continue; // FEAT-KBM5e
            entEyeD[i] = std::sqrt(ex * ex + ey * ey + ez * ez); // FEAT-KBM5e
            entDot[i] = (tx * fwd[0] + ty * fwd[1] + tz * fwd[2]) / (tl * fwdLen); // FEAT-KBM5e
            if (entEyeD[i] <= s_otherEye && entDot[i] >= s_otherDot && entEyeD[i] < activeScore) // FEAT-KBM5e
            { activeIdx = static_cast<int>(i); activeScore = entEyeD[i]; } // FEAT-KBM5e
        } // FEAT-KBM5e
        if (s_gate == 4) gateOk = (activeIdx < 0); // FEAT-KBM5e
        uint32_t actPtr = 0u; // FEAT-KBM5f
        char actName[25] = "?"; // FEAT-KBM5f
        { // FEAT-KBM5f
            std::memcpy(&actPtr, rdram + 0x647A84u, sizeof(actPtr)); // FEAT-KBM5f
            const uint32_t aph = actPtr & 0x1FFFFFFFu; // FEAT-KBM5f
            if (actPtr != 0u && aph <= PS2_RAM_SIZE - 0x258u) // FEAT-KBM5f
            { // FEAT-KBM5f
                int an = 0; // FEAT-KBM5f
                for (; an < 24; ++an) // FEAT-KBM5f
                { // FEAT-KBM5f
                    const char c = static_cast<char>(rdram[aph + 0x10u + an]); // FEAT-KBM5f
                    if (c == 0) break; // FEAT-KBM5f
                    if (c < 32 || c > 126) { an = -1; break; } // FEAT-KBM5f
                    actName[an] = c; // FEAT-KBM5f
                } // FEAT-KBM5f
                if (an <= 0) std::strcpy(actName, "?"); else actName[an] = 0; // FEAT-KBM5f
            } // FEAT-KBM5f
        } // FEAT-KBM5f
        if (s_gate == 5) gateOk = (pcIdx >= 0 && (objs[pcIdx] & 0x1FFFFFFFu) == (actPtr & 0x1FFFFFFFu) && actPtr != 0u); // FEAT-KBM5f
        static int s_prevGateOk = -1; // FEAT-KBM5e
        const bool gateChanged = (s_prevGateOk != (gateOk ? 1 : 0)); // FEAT-KBM5e
        s_prevGateOk = gateOk ? 1 : 0; // FEAT-KBM5e
        const int64_t listNowNs = kbmNowNs(); // FEAT-KBM5d
        if (h32 != s_listHash || gateChanged || (listNowNs - s_lastListLogNs) >= 2000000000LL) // FEAT-KBM5e
        { // FEAT-KBM5d
            s_listHash = h32; // FEAT-KBM5d
            s_lastListLogNs = listNowNs; // FEAT-KBM5d
            std::string line; // FEAT-KBM5d
            char buf[96]; // FEAT-KBM5e
            for (uint32_t i = 0u; i < count; ++i) // FEAT-KBM5d
            { // FEAT-KBM5d
                std::snprintf(buf, sizeof(buf), " %u:%s@0x%X", i, names[i], objs[i]); // FEAT-KBM5d
                line += buf; // FEAT-KBM5d
                if (i < 8u) { std::snprintf(buf, sizeof(buf), " %u:%.1f/%.3f", i, entEyeD[i], entDot[i]); line += buf; } // FEAT-KBM5e
            } // FEAT-KBM5d
            ps2xSafeLog("[kbmcam] n=%u list=%s pc=%d gate=%d ok=%d active=%s act=0x%X actName=%s\n", count, line.c_str(), pcIdx, s_gate, gateOk ? 1 : 0, activeIdx >= 0 ? names[activeIdx] : "-", actPtr, actName); // FEAT-KBM5f
        } // FEAT-KBM5d
        if (!gateOk) // FEAT-KBM5d
        { // FEAT-KBM5d
            g_kbmAccDx.exchange(0, std::memory_order_acq_rel); // FEAT-KBM5d
            g_kbmAccDy.exchange(0, std::memory_order_acq_rel); // FEAT-KBM5d
            g_kbmResetCamState.store(true, std::memory_order_release); // FEAT-KBM5e re-init yaw/pitch when control resumes
            return false; // FEAT-KBM5d
        } // FEAT-KBM5d
    } // FEAT-KBM5d
    if (!found) // FEAT-KBM5b
    { // FEAT-KBM4
        static int64_t s_lastSkipLogNs = 0; // FEAT-KBM4
        const int64_t skipNowNs = kbmNowNs(); // FEAT-KBM5b
        if (s_lastSkipLogNs == 0 || (skipNowNs - s_lastSkipLogNs) >= 2000000000LL) // FEAT-KBM5b
        { // FEAT-KBM4
            s_lastSkipLogNs = skipNowNs; // FEAT-KBM5b
            ps2xSafeLog("[kbm] raw skip n=%u pc=%d dot=%.4f eyeD=%.1f fwdLen=%.2f\n", count, pcObj != 0u ? 1 : 0, pcDot, pcEyeD, fwdLen); // FEAT-KBM5c
        } // FEAT-KBM4
        if (pcObj == 0u) // FEAT-KBM5b
        { // FEAT-KBM5b
            g_kbmForceLegacy = true; // FEAT-KBM5b
            ps2xKbmApplyCamera(rdram); // FEAT-KBM5b
            g_kbmForceLegacy = false; // FEAT-KBM5b
            return false; // FEAT-KBM5b
        } // FEAT-KBM5b
        targetObj = pcObj; // FEAT-KBM5b
        targetPhys = pcPhys; // FEAT-KBM5b
    } // FEAT-KBM4

    static float s_yaw = 0.0f; // FEAT-KBM5
    static float s_pitch = 0.0f; // FEAT-KBM5
    static float s_dist = 55.0f; // FEAT-KBM5
    static float s_wallDist = 55.0f; // FEAT-KBM5
    static uint32_t s_camObj = 0u; // FEAT-KBM5
    static int64_t s_lastTimeNs = 0; // FEAT-KBM5
    static uint32_t s_wroteObj = 0u; // FEAT-KBM5d
    static float s_wroteYaw = 0.0f, s_wrotePitch = 0.0f; // FEAT-KBM5d
    static const float s_pitchSens = kbmEnvFloat("PS2X_KBM_PITCHSENS", 0.35f); // FEAT-KBM5d

    const KbmConfig &cfg = kbmConfig(); // FEAT-KBM5
    constexpr float kPi = 3.14159265358979323846f; // FEAT-KBM5
    constexpr float kTwoPi = 2.0f * kPi; // FEAT-KBM5
    const float gameDist = haveReal ? realDist : fwdLen; // FEAT-KBM5c (real eye-target distance, not the hook's arbitrary fwd length)
    float tgtVec[3] = {0.0f, 0.0f, 0.0f}; // FEAT-KBM5g
    if (haveReal && targetPhys != 0u && targetPhys <= PS2_RAM_SIZE - 0x80u) // FEAT-KBM5g
    { // FEAT-KBM5g
        std::memcpy(tgtVec, rdram + targetPhys + 0x70u, sizeof(tgtVec)); // FEAT-KBM5g
        for (float &v : tgtVec) if (!std::isfinite(v) || std::fabs(v) > 1000.0f) v = 0.0f; // FEAT-KBM5g
    } // FEAT-KBM5g
    const float target[3] = {haveReal ? realTgt[0] + tgtVec[0] : eye[0] + fwd[0], haveReal ? realTgt[1] + tgtVec[1] : eye[1] + fwd[1], haveReal ? realTgt[2] + tgtVec[2] : eye[2] + fwd[2]}; // FEAT-KBM5g pivot = obj+0x40 + obj+0x70
    const int64_t nowNs = kbmNowNs(); // FEAT-KBM5

    float rest280 = 0.0f; // FEAT-KBM5
    bool rest280Sane = false; // FEAT-KBM5
    if (targetPhys <= PS2_RAM_SIZE - 0x284u) // FEAT-KBM5
    { // FEAT-KBM5
        std::memcpy(&rest280, rdram + targetPhys + 0x280u, sizeof(rest280)); // FEAT-KBM5
        rest280Sane = std::isfinite(rest280) && rest280 >= 20.0f && rest280 <= 200.0f; // FEAT-KBM5
    } // FEAT-KBM5
    const float desired = rest280Sane ? rest280 : 55.0f; // FEAT-KBM5

    const bool needReset = g_kbmResetCamState.exchange(false, std::memory_order_acq_rel); // FEAT-KBM5
    if (needReset || targetObj != s_camObj) // FEAT-KBM5
    { // FEAT-KBM5
        float initYaw = 0.0f; // FEAT-KBM5
        float initPitch = 0.0f; // FEAT-KBM5
        std::memcpy(&initYaw, rdram + targetPhys + 0x230u, sizeof(initYaw)); // FEAT-KBM5
        std::memcpy(&initPitch, rdram + targetPhys + 0x24Cu, sizeof(initPitch)); // FEAT-KBM5
        if (!std::isfinite(initYaw) || std::fabs(initYaw) > 7.0f || // FEAT-KBM5
            !std::isfinite(initPitch) || std::fabs(initPitch) > 1.6f) // FEAT-KBM5
        { // FEAT-KBM5
            s_camObj = 0u; // FEAT-KBM5
            return false; // FEAT-KBM5
        } // FEAT-KBM5
        float ny = std::fmod(initYaw + kPi, kTwoPi); // FEAT-KBM5
        if (ny < 0.0f) ny += kTwoPi; // FEAT-KBM5
        s_yaw = ny - kPi; // FEAT-KBM5
        s_pitch = std::clamp(initPitch, cfg.pitchMin, cfg.pitchMax); // FEAT-KBM5
        s_dist = gameDist; // FEAT-KBM5
        s_wallDist = std::min(desired, gameDist); // FEAT-KBM5
        s_camObj = targetObj; // FEAT-KBM5
        s_lastTimeNs = nowNs; // FEAT-KBM5
        s_wroteObj = targetObj; // FEAT-KBM5d
        s_wroteYaw = initYaw; // FEAT-KBM5d
        s_wrotePitch = initPitch; // FEAT-KBM5d
    } // FEAT-KBM5
    static const int s_passMode = static_cast<int>(kbmEnvFloat("PS2X_KBM_PASS", 1.0f)); // FEAT-KBM5h
    static const int s_distMode = static_cast<int>(kbmEnvFloat("PS2X_KBM_DISTMODE", 1.0f)); // FEAT-KBM5h
    static const float s_deadband = kbmEnvFloat("PS2X_KBM_DEADBAND", 0.22f); // FEAT-KBM5h
    static uint32_t s_passN = 0u; // FEAT-KBM5h
    static float s_passMaxYaw = 0.0f, s_passMaxPitch = 0.0f; // FEAT-KBM5h
    static int64_t s_passLogNs = 0; // FEAT-KBM5h
    if (s_wroteObj == targetObj && s_passMode != 0) // FEAT-KBM5d pass game/arrow changes through // FEAT-KBM5h
    { // FEAT-KBM5d
        float curYaw = 0.0f, curPitch = 0.0f; // FEAT-KBM5d
        std::memcpy(&curYaw, rdram + targetPhys + 0x230u, sizeof(curYaw)); // FEAT-KBM5d
        std::memcpy(&curPitch, rdram + targetPhys + 0x24Cu, sizeof(curPitch)); // FEAT-KBM5d
        if (std::isfinite(curYaw) && std::fabs(curYaw - s_wroteYaw) > 1e-4f) // FEAT-KBM5d
        { // FEAT-KBM5d
            float d = std::fmod(curYaw - s_wroteYaw + kPi, kTwoPi); // FEAT-KBM5d
            if (d < 0.0f) d += kTwoPi; // FEAT-KBM5d
            d -= kPi; // FEAT-KBM5d
            if (std::fabs(d) > 0.01f) { ++s_passN; s_passMaxYaw = std::max(s_passMaxYaw, std::fabs(d)); } // FEAT-KBM5h
            float ny2 = std::fmod(s_yaw + d + kPi, kTwoPi); // FEAT-KBM5d
            if (ny2 < 0.0f) ny2 += kTwoPi; // FEAT-KBM5d
            s_yaw = ny2 - kPi; // FEAT-KBM5d
        } // FEAT-KBM5d
        if (std::isfinite(curPitch) && std::fabs(curPitch - s_wrotePitch) > 1e-4f) // FEAT-KBM5d
        { // FEAT-KBM5h
            s_passMaxPitch = std::max(s_passMaxPitch, std::fabs(curPitch - s_wrotePitch)); // FEAT-KBM5h
            s_pitch = std::clamp(s_pitch + (curPitch - s_wrotePitch), cfg.pitchMin, cfg.pitchMax); // FEAT-KBM5d
        } // FEAT-KBM5h
    } // FEAT-KBM5d

    const int64_t rawDx = g_kbmAccDx.exchange(0, std::memory_order_acq_rel); // FEAT-KBM5
    const int64_t rawDy = g_kbmAccDy.exchange(0, std::memory_order_acq_rel); // FEAT-KBM5
    if (rawDx != 0 || rawDy != 0) // FEAT-KBM5
    { // FEAT-KBM5
        const float dx = static_cast<float>(rawDx) * 0.001f; // FEAT-KBM5
        const float dy = static_cast<float>(rawDy) * 0.001f; // FEAT-KBM5
        const float dYaw = dx * cfg.sens * cfg.yawSign; // FEAT-KBM5
        const float dPitch = dy * cfg.sens * cfg.pitchSign * s_pitchSens; // FEAT-KBM5d
        float ny = std::fmod(s_yaw + dYaw + kPi, kTwoPi); // FEAT-KBM5
        if (ny < 0.0f) ny += kTwoPi; // FEAT-KBM5
        s_yaw = ny - kPi; // FEAT-KBM5
        s_pitch = std::clamp(s_pitch + dPitch, cfg.pitchMin, cfg.pitchMax); // FEAT-KBM5
    } // FEAT-KBM5

    const float yawArr[3] = {s_yaw, s_yaw, s_yaw}; // FEAT-KBM5
    const float pitchArr[3] = {s_pitch, s_pitch, s_pitch}; // FEAT-KBM5
    std::memcpy(rdram + targetPhys + 0x230u, yawArr, sizeof(yawArr)); // FEAT-KBM5
    std::memcpy(rdram + targetPhys + 0x24Cu, pitchArr, sizeof(pitchArr)); // FEAT-KBM5
    s_wroteObj = targetObj; s_wroteYaw = s_yaw; s_wrotePitch = s_pitch; // FEAT-KBM5d
    if (!found) // FEAT-KBM5b
        return false; // FEAT-KBM5b

    const float sinYaw = std::sin(s_yaw); // FEAT-KBM5
    const float cosYaw = std::cos(s_yaw); // FEAT-KBM5
    const float cosAng = std::clamp((fwd[0] * sinYaw + fwd[2] * cosYaw) / h, -1.0f, 1.0f); // FEAT-KBM5
    const float angDeg = std::acos(cosAng) * (180.0f / kPi); // FEAT-KBM5
    static const float s_wallAng = kbmEnvFloat("PS2X_KBM_WALLANG", 35.0f); // FEAT-KBM5g
    float dt = (s_lastTimeNs > 0 && nowNs > s_lastTimeNs) ? static_cast<float>(nowNs - s_lastTimeNs) * 1e-9f : 0.0f; // FEAT-KBM5
    dt = std::clamp(dt, 0.0f, 0.05f); // FEAT-KBM5
    s_lastTimeNs = nowNs; // FEAT-KBM5
    if (s_passLogNs == 0) s_passLogNs = nowNs; // FEAT-KBM5h
    if (nowNs - s_passLogNs >= 2000000000LL) // FEAT-KBM5h
    { // FEAT-KBM5h
        s_passLogNs = nowNs; // FEAT-KBM5h
        if (s_passN > 0u) ps2xSafeLog("[kbmpass] n=%u maxYaw=%.3f maxPitch=%.3f\n", s_passN, s_passMaxYaw, s_passMaxPitch); // FEAT-KBM5h
        s_passN = 0u; s_passMaxYaw = 0.0f; s_passMaxPitch = 0.0f; // FEAT-KBM5h
    } // FEAT-KBM5h
    const bool wallCand = (s_distMode == 1) // FEAT-KBM5h
        ? (angDeg < s_wallAng && (angDeg < 8.0f || gameDist < desired * (1.0f - s_deadband))) // FEAT-KBM5h
        : (angDeg < s_wallAng); // FEAT-KBM5h
    if (wallCand) // FEAT-KBM5g // FEAT-KBM5h
        s_wallDist = std::min(desired, gameDist); // FEAT-KBM5g
    else // FEAT-KBM5g
        s_wallDist = std::min(desired, s_wallDist + 60.0f * dt); // FEAT-KBM5g
    if (gameDist < desired - 3.0f) // FEAT-KBM5g
    { // FEAT-KBM5g
        static int64_t s_lastWallLogNs = 0; // FEAT-KBM5g
        if (s_lastWallLogNs == 0 || (nowNs - s_lastWallLogNs) >= 250000000LL) // FEAT-KBM5g
        { // FEAT-KBM5g
            s_lastWallLogNs = nowNs; // FEAT-KBM5g
            ps2xSafeLog("[kbmwall] ang=%.1f gameDist=%.1f wall=%.1f dist=%.1f desired=%.1f mode=%d\n", angDeg, gameDist, s_wallDist, s_dist, desired, s_distMode); // FEAT-KBM5g // FEAT-KBM5h
        } // FEAT-KBM5g
    } // FEAT-KBM5g
    const float elev = std::clamp(std::atan2(fwd[1], h), -1.3f, 1.3f); // FEAT-KBM5g (moved up) // FEAT-KBM5i
    bool sweepOk = false; // FEAT-KBM5i
    float sweepEye[3] = {0.0f, 0.0f, 0.0f}; // FEAT-KBM5i
    { // FEAT-KBM5i
        static const int s_sweepMode = static_cast<int>(kbmEnvFloat("PS2X_KBM_SWEEP", 4.0f)); // FEAT-KBM5i // FEAT-KBM5j // FEAT-KBM5m
        static const int s_sweepIt = std::max(1, static_cast<int>(kbmEnvFloat("PS2X_KBM_SWEEPIT", 24.0f))); // FEAT-KBM5j
        static const bool s_smooth = kbmEnvFloat("PS2X_KBM_SMOOTH", 1.0f) != 0.0f; // FEAT-KBM5s
        static const float s_hyst = kbmEnvFloat("PS2X_KBM_HYST", 1.5f); // FEAT-KBM5s
        static const float s_hold = kbmEnvFloat("PS2X_KBM_HOLD", 0.15f); // FEAT-KBM5s
        static const float s_snap = kbmEnvFloat("PS2X_KBM_SNAP", 6.0f); // FEAT-KBM5s
        static const float s_pullTau = kbmEnvFloat("PS2X_KBM_PULLTAU", 0.04f); // FEAT-KBM5s
        static float s_holdLimit = 1.0e9f, s_holdT = 0.0f, s_jSum = 0.0f; // FEAT-KBM5s
        static uint32_t s_jTog = 0u; // FEAT-KBM5s
        static float s_prevEye[3] = {0.0f, 0.0f, 0.0f}; // FEAT-KBM5i
        static bool s_prevValid = false; // FEAT-KBM5i
        static uint32_t s_prevObj = 0u; // FEAT-KBM5i
        static bool s_hadHit = false; // FEAT-KBM5i
        static int64_t s_sweepLogNs = 0; // FEAT-KBM5i
        if (s_sweepMode != 0) // FEAT-KBM5i
        { // FEAT-KBM5i
            const float tanE = std::tan(elev); // FEAT-KBM5i
            const float dEye[3] = {target[0] - desired * sinYaw, target[1] - desired * tanE, target[2] - desired * cosYaw}; // FEAT-KBM5i
            if (needReset || !s_prevValid || s_prevObj != targetObj) // FEAT-KBM5i
            { s_prevEye[0] = eye[0]; s_prevEye[1] = eye[1]; s_prevEye[2] = eye[2]; s_prevObj = targetObj; s_prevValid = true; } // FEAT-KBM5i
            else // FEAT-KBM5i
            { // FEAT-KBM5i
                const float jx = s_prevEye[0] - eye[0], jy = s_prevEye[1] - eye[1], jz = s_prevEye[2] - eye[2]; // FEAT-KBM5i
                if (!(std::sqrt(jx * jx + jy * jy + jz * jz) < 500.0f)) // FEAT-KBM5i teleport/cut: resync to game eye
                { s_prevEye[0] = eye[0]; s_prevEye[1] = eye[1]; s_prevEye[2] = eye[2]; } // FEAT-KBM5i
            } // FEAT-KBM5i
            float start[3], vec[3]; // FEAT-KBM5i
            if (s_sweepMode == 2) // FEAT-KBM5i
            { // FEAT-KBM5i
                for (int i = 0; i < 3; ++i) start[i] = target[i] + 0.01f * (dEye[i] - target[i]); // FEAT-KBM5i
            } // FEAT-KBM5i
            else // FEAT-KBM5i
            { start[0] = s_prevEye[0]; start[1] = s_prevEye[1]; start[2] = s_prevEye[2]; } // FEAT-KBM5i
            for (int i = 0; i < 3; ++i) vec[i] = dEye[i] - start[i]; // FEAT-KBM5i
            bool hit = false; // FEAT-KBM5i
            bool callOk = false; // FEAT-KBM5j
            int itUsed = 0; // FEAT-KBM5j
            float hitD = -1.0f; // FEAT-KBM5k
            if (s_sweepMode == 2) // FEAT-KBM5j iterative: the game caps the move per call
            { // FEAT-KBM5j
                float cur[3] = {start[0], start[1], start[2]}; // FEAT-KBM5j
                callOk = true; // FEAT-KBM5j
                for (int it = 0; it < s_sweepIt; ++it) // FEAT-KBM5j
                { // FEAT-KBM5j
                    float rem[3] = {dEye[0] - cur[0], dEye[1] - cur[1], dEye[2] - cur[2]}; // FEAT-KBM5j
                    if (std::sqrt(rem[0] * rem[0] + rem[1] * rem[1] + rem[2] * rem[2]) < 0.25f) break; // FEAT-KBM5j
                    float v[3] = {rem[0], rem[1], rem[2]}; // FEAT-KBM5j
                    bool h = false; // FEAT-KBM5j
                    ++itUsed; // FEAT-KBM5j
                    if (!(g_ps2xKbmCamSweepFn && g_ps2xKbmCamSweepFn(rdram, targetObj, cur, v, &h) && std::isfinite(v[0] + v[1] + v[2]))) // FEAT-KBM5j
                    { callOk = false; break; } // FEAT-KBM5j
                    for (int i = 0; i < 3; ++i) cur[i] += v[i]; // FEAT-KBM5j
                    if (h) { hit = true; break; } // FEAT-KBM5j
                    if (std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) < 0.01f) break; // FEAT-KBM5j
                } // FEAT-KBM5j
                for (int i = 0; i < 3; ++i) vec[i] = cur[i] - start[i]; // FEAT-KBM5j
            } // FEAT-KBM5j
            else if (s_sweepMode == 3 || s_sweepMode == 4) // FEAT-KBM5k line check 0x31D33C, game's own wall test // FEAT-KBM5m
            { // FEAT-KBM5k
                float dv[3] = {dEye[0] - target[0], dEye[1] - target[1], dEye[2] - target[2]}; // FEAT-KBM5k
                const float dl = std::sqrt(dv[0] * dv[0] + dv[1] * dv[1] + dv[2] * dv[2]); // FEAT-KBM5k
                if (dl > 0.001f) // FEAT-KBM5k
                { // FEAT-KBM5k
                    for (int i = 0; i < 3; ++i) dv[i] /= dl; // FEAT-KBM5k
                    static const float rayPad = []() { const char *e = std::getenv("PS2X_KBM_RAYPAD"); return e ? static_cast<float>(std::atof(e)) : 4.0f; }(); // FEAT-KBM5l
                    const float rayStart[3] = {target[0] + 0.5f * dv[0], target[1] + 0.5f * dv[1], target[2] + 0.5f * dv[2]}; // FEAT-KBM5l
                    const float farEnd[3] = {dEye[0] + rayPad * dv[0], dEye[1] + rayPad * dv[1], dEye[2] + rayPad * dv[2]}; // FEAT-KBM5l
                    float hitPt[3] = {0.0f, 0.0f, 0.0f}; // FEAT-KBM5k
                    bool h = false; // FEAT-KBM5k
                    static uint32_t s_m4Frame = 0u, s_m4Seq = 0u, s_m4SeqFrame = 0u; // FEAT-KBM5m
                    bool m4Fresh = false; // FEAT-KBM5m
                    if (s_sweepMode == 4) // FEAT-KBM5m publish request, consume the camera-update result
                    { // FEAT-KBM5m
                        ++s_m4Frame; // FEAT-KBM5m
                        g_kbmRayReq.dir[0] = dv[0]; g_kbmRayReq.dir[1] = dv[1]; g_kbmRayReq.dir[2] = dv[2]; // FEAT-KBM5m
                        g_kbmRayReq.dist = dl + rayPad; // FEAT-KBM5m
                        g_kbmRayReq.camObj = targetObj; // FEAT-KBM5m
                        g_kbmRayReq.valid = true; // FEAT-KBM5m
                        if (g_kbmRayRes.seq != s_m4Seq) { s_m4Seq = g_kbmRayRes.seq; s_m4SeqFrame = s_m4Frame; } // FEAT-KBM5m
                        if (s_m4Seq != 0u && (s_m4Frame - s_m4SeqFrame) <= 3u && std::isfinite(g_kbmRayRes.point[0] + g_kbmRayRes.point[1] + g_kbmRayRes.point[2])) // FEAT-KBM5m
                        { // FEAT-KBM5m
                            m4Fresh = true; // FEAT-KBM5m
                            h = g_kbmRayRes.hit; // FEAT-KBM5m
                            hitPt[0] = g_kbmRayRes.point[0]; hitPt[1] = g_kbmRayRes.point[1]; hitPt[2] = g_kbmRayRes.point[2]; // FEAT-KBM5m
                        } // FEAT-KBM5m
                    } // FEAT-KBM5m
                    if (m4Fresh) callOk = true; // FEAT-KBM5m
                    else if (s_sweepMode == 3) callOk = g_ps2xKbmCamRayFn &&g_ps2xKbmCamRayFn(rdram, targetObj, target, rayStart, farEnd, hitPt, &h) && std::isfinite(hitPt[0] + hitPt[1] + hitPt[2]); // FEAT-KBM5k // FEAT-KBM5l // FEAT-KBM5m
                    if (callOk) // FEAT-KBM5k
                    { // FEAT-KBM5k
                        float outEye[3] = {dEye[0], dEye[1], dEye[2]}; // FEAT-KBM5k
                        bool kbmApplied = false; float kbmLimit = 0.0f; // FEAT-KBM5s
                        if (h) // FEAT-KBM5k
                        { // FEAT-KBM5k
                            hit = true; // FEAT-KBM5k
                            const float le[3] = {hitPt[0] - rayPad * dv[0], hitPt[1] - rayPad * dv[1], hitPt[2] - rayPad * dv[2]}; // FEAT-KBM5l
                            const float lx = le[0] - target[0], ly = le[1] - target[1], lz = le[2] - target[2]; // FEAT-KBM5k
                            const float limitDist = std::max(2.0f, std::sqrt(lx * lx + lz * lz)); // FEAT-KBM5l
                            hitD = std::sqrt((hitPt[0] - target[0]) * (hitPt[0] - target[0]) + (hitPt[1] - target[1]) * (hitPt[1] - target[1]) + (hitPt[2] - target[2]) * (hitPt[2] - target[2])); // FEAT-KBM5k
                            (void)ly; // FEAT-KBM5k
                            if (limitDist < desired - (s_smooth ? s_hyst : 0.0f)) // FEAT-KBM5k // FEAT-KBM5s
                            { // FEAT-KBM5k
                                outEye[0] = target[0] - limitDist * sinYaw; // FEAT-KBM5k
                                outEye[1] = target[1] - limitDist * tanE; // FEAT-KBM5k
                                outEye[2] = target[2] - limitDist * cosYaw; // FEAT-KBM5k
                                kbmApplied = true; kbmLimit = limitDist; // FEAT-KBM5s
                            } // FEAT-KBM5k
                            else if (s_smooth) hit = false; // FEAT-KBM5s
                        } // FEAT-KBM5k
                        if (s_smooth && s_hold > 0.0f) // FEAT-KBM5s hold the pulled-in limit so the eye does not ease out on single-frame gaps
                        { // FEAT-KBM5s
                            if (kbmApplied) { s_holdLimit = (s_holdT > 0.0f) ? std::min(s_holdLimit, kbmLimit) : kbmLimit; s_holdT = s_hold; } // FEAT-KBM5s
                            else if (s_holdT > 0.0f) // FEAT-KBM5s
                            { // FEAT-KBM5s
                                s_holdT -= dt; // FEAT-KBM5s
                                if (s_holdLimit < desired) // FEAT-KBM5s
                                { // FEAT-KBM5s
                                    outEye[0] = target[0] - s_holdLimit * sinYaw; // FEAT-KBM5s
                                    outEye[1] = target[1] - s_holdLimit * tanE; // FEAT-KBM5s
                                    outEye[2] = target[2] - s_holdLimit * cosYaw; // FEAT-KBM5s
                                } // FEAT-KBM5s
                            } // FEAT-KBM5s
                            if (s_holdT <= 0.0f) s_holdLimit = 1.0e9f; // FEAT-KBM5s
                        } // FEAT-KBM5s
                        for (int i = 0; i < 3; ++i) vec[i] = outEye[i] - start[i]; // FEAT-KBM5k
                    } // FEAT-KBM5k
                } // FEAT-KBM5k
            } // FEAT-KBM5k
            else // FEAT-KBM5j
                callOk = g_ps2xKbmCamSweepFn && g_ps2xKbmCamSweepFn(rdram, targetObj, start, vec, &hit) && std::isfinite(vec[0] + vec[1] + vec[2]); // FEAT-KBM5j
            if (callOk) // FEAT-KBM5j
            { // FEAT-KBM5i
                sweepOk = true; // FEAT-KBM5i
                for (int i = 0; i < 3; ++i) sweepEye[i] = start[i] + vec[i]; // FEAT-KBM5i
                const float hx = sweepEye[0] - target[0], hz = sweepEye[2] - target[2]; // FEAT-KBM5i
                const float dHit = std::sqrt(hx * hx + hz * hz); // FEAT-KBM5i
                const float distPrevJ = s_dist; // FEAT-KBM5s
                s_dist += (desired - s_dist) * (1.0f - std::exp(-dt / 0.30f)); // FEAT-KBM5i
                if (!s_smooth || s_pullTau <= 0.0f) s_dist = std::min(s_dist, dHit); // FEAT-KBM5i // FEAT-KBM5s
                else if (s_dist - dHit > s_snap) s_dist = dHit; // FEAT-KBM5s real wall hit: snap, never clip
                else if (dHit < s_dist) s_dist += (dHit - s_dist) * (1.0f - std::exp(-dt / s_pullTau)); // FEAT-KBM5s
                if (s_dist < dHit || (s_smooth && std::fabs(s_dist - dHit) > 0.01f)) // FEAT-KBM5i // FEAT-KBM5s
                { // FEAT-KBM5i
                    sweepEye[0] = target[0] - s_dist * sinYaw; // FEAT-KBM5i
                    sweepEye[1] = target[1] - s_dist * tanE; // FEAT-KBM5i
                    sweepEye[2] = target[2] - s_dist * cosYaw; // FEAT-KBM5i
                } // FEAT-KBM5i
                s_prevEye[0] = sweepEye[0]; s_prevEye[1] = sweepEye[1]; s_prevEye[2] = sweepEye[2]; // FEAT-KBM5i
                if (hit != s_hadHit) ++s_jTog; // FEAT-KBM5s
                s_jSum += std::fabs(s_dist - distPrevJ); // FEAT-KBM5s
                if ((hit && !s_hadHit) || s_sweepLogNs == 0 || (nowNs - s_sweepLogNs) >= 2000000000LL) // FEAT-KBM5i
                { // FEAT-KBM5i
                    s_sweepLogNs = nowNs; // FEAT-KBM5i
                    ps2xSafeLog("[kbmsweep] mode=%d hit=%d dHit=%.1f desired=%.1f ok=%d it=%d hitD=%.1f tog=%u jit=%.1f\n", s_sweepMode, hit ? 1 : 0, dHit, desired, 1, itUsed, hitD, s_jTog, s_jSum); // FEAT-KBM5i // FEAT-KBM5j // FEAT-KBM5k // FEAT-KBM5s
                    s_jTog = 0u; s_jSum = 0.0f; // FEAT-KBM5s
                } // FEAT-KBM5i
                s_hadHit = hit; // FEAT-KBM5i
            } // FEAT-KBM5i
            else // FEAT-KBM5i
            { // FEAT-KBM5i
                s_prevValid = false; // FEAT-KBM5i
                if (s_sweepLogNs == 0 || (nowNs - s_sweepLogNs) >= 2000000000LL) // FEAT-KBM5i
                { s_sweepLogNs = nowNs; ps2xSafeLog("[kbmsweep] mode=%d hit=0 dHit=0.0 desired=%.1f ok=0\n", s_sweepMode, desired); } // FEAT-KBM5i
            } // FEAT-KBM5i
        } // FEAT-KBM5i
    } // FEAT-KBM5i
    if (sweepOk) // FEAT-KBM5i sweep replaces the gameDist/wall logic
    { // FEAT-KBM5i
    } // FEAT-KBM5i
    else if (s_distMode != 0) // FEAT-KBM5h
    { // FEAT-KBM5h
        const float tgtD = std::min(desired, s_wallDist); // FEAT-KBM5h
        const float tau = (tgtD < s_dist) ? 0.05f : 0.30f; // FEAT-KBM5h
        s_dist += (tgtD - s_dist) * (1.0f - std::exp(-dt / tau)); // FEAT-KBM5h
        s_dist = std::min(s_dist, desired); // FEAT-KBM5h
    } // FEAT-KBM5h
    else if (s_wallDist < s_dist) // FEAT-KBM5 // FEAT-KBM5h
        s_dist = s_wallDist; // FEAT-KBM5
    else // FEAT-KBM5
        s_dist = std::min(std::min(desired, s_wallDist), s_dist + 150.0f * dt); // FEAT-KBM5

    const float newFwd[3] = {s_dist * sinYaw, s_dist * std::tan(elev), s_dist * cosYaw}; // FEAT-KBM5g s_dist is horizontal
    const float gEyeY = eye[1]; // FEAT-KBM5e
    const float gElev = elev; // FEAT-KBM5e
    eye[0] = sweepOk ? sweepEye[0] : target[0] - newFwd[0]; // FEAT-KBM3 // FEAT-KBM5i
    eye[1] = sweepOk ? sweepEye[1] : target[1] - newFwd[1]; // FEAT-KBM3 // FEAT-KBM5i
    eye[2] = sweepOk ? sweepEye[2] : target[2] - newFwd[2]; // FEAT-KBM3 // FEAT-KBM5i
    const float newLen = std::sqrt(newFwd[0] * newFwd[0] + newFwd[1] * newFwd[1] + newFwd[2] * newFwd[2]); // FEAT-KBM5g
    const float invNew = newLen > 1e-4f ? fwdLen / newLen : 0.0f; // FEAT-KBM5g
    fwd[0] = newFwd[0] * invNew; // FEAT-KBM5c (same length as incoming fwd)
    fwd[1] = newFwd[1] * invNew; // FEAT-KBM5c
    fwd[2] = newFwd[2] * invNew; // FEAT-KBM5c

    static int64_t s_lastRawLogNs = 0; // FEAT-KBM3
    if (s_lastRawLogNs == 0 || (nowNs - s_lastRawLogNs) >= 2000000000LL) // FEAT-KBM3
    { // FEAT-KBM3
        s_lastRawLogNs = nowNs; // FEAT-KBM3
        ps2xSafeLog("[kbm5] yaw=%.3f pitch=%.3f dist=%.2f desired=%.2f gameDist=%.2f ang=%.1f rest@280=%.2f(%s) eyeOff=%.1f dot=%.4f eyeD=%.1f gEyeY=%.1f oEyeY=%.1f tgtY=%.1f gElev=%.3f\n", // FEAT-KBM5e
                    s_yaw, s_pitch, s_dist, desired, gameDist, angDeg, rest280, rest280Sane ? "ok" : "fallback", pcEyeOff, matchDot, matchEyeD, gEyeY, eye[1], target[1], gElev); // FEAT-KBM5e
    } // FEAT-KBM3
    return true; // FEAT-KBM3
} // FEAT-KBM3
namespace ps2_stubs
{
    namespace
    {
        constexpr uint8_t kPadModeDigital = 0x41;
        constexpr uint8_t kPadModeDualShock = 0x73;
        constexpr uint8_t kPadAnalogCenter = 0x80;
        constexpr int32_t kPadTypeDigital = 4;
        constexpr int32_t kPadTypeDualShock = 7;
        constexpr int32_t kPadStateDisconnected = 0;
        constexpr int32_t kPadStateExecCmd = 5;
        constexpr int32_t kPadStateStable = 6;
        constexpr size_t kPadPortCount = 2;
        constexpr size_t kPadSlotCount = 1;

        constexpr uint16_t kPadBtnSelect = 1u << 0;
        constexpr uint16_t kPadBtnL3 = 1u << 1;
        constexpr uint16_t kPadBtnR3 = 1u << 2;
        constexpr uint16_t kPadBtnStart = 1u << 3;
        constexpr uint16_t kPadBtnUp = 1u << 4;
        constexpr uint16_t kPadBtnRight = 1u << 5;
        constexpr uint16_t kPadBtnDown = 1u << 6;
        constexpr uint16_t kPadBtnLeft = 1u << 7;
        constexpr uint16_t kPadBtnL2 = 1u << 8;
        constexpr uint16_t kPadBtnR2 = 1u << 9;
        constexpr uint16_t kPadBtnL1 = 1u << 10;
        constexpr uint16_t kPadBtnR1 = 1u << 11;
        constexpr uint16_t kPadBtnTriangle = 1u << 12;
        constexpr uint16_t kPadBtnCircle = 1u << 13;
        constexpr uint16_t kPadBtnCross = 1u << 14;
        constexpr uint16_t kPadBtnSquare = 1u << 15;



        struct PadPortState
        {
            bool open = false;
            bool analogMode = false;  // real pads power up DIGITAL (CURID=4, mode 0x41)
            bool pressureEnabled = false;
            bool lastUsedOverride = false;
            bool lastUsedBackend = false;
            bool lastReadOk = false;
            uint16_t buttonMask = 0xFFFFu;
            uint32_t dmaAddr = 0u;
            uint32_t reqState = 0u;
            uint32_t transientState = 0u;
            PadInputState lastInput{};
            uint8_t lastData[32]{};
            uint32_t readCount = 0u;
            uint32_t lastReadDataAddr = 0u;
        };

        std::mutex g_padOverrideMutex;
        std::mutex g_padStateMutex;
        bool g_padOverrideEnabled = false;
        PadInputState g_padOverrideState{};
        PadPortState g_padPorts[kPadPortCount]{};
        int g_padReadLogCount = 0;

        uint8_t axisToByte(float axis)
        {
            axis = std::clamp(axis, -1.0f, 1.0f);
            const float mapped = (axis + 1.0f) * 127.5f;
            return static_cast<uint8_t>(std::lround(mapped));
        }

        void setButton(PadInputState &state, uint16_t mask, bool pressed)
        {
            if (pressed)
            {
                state.buttons = static_cast<uint16_t>(state.buttons & ~mask);
            }
        }

        int findFirstGamepad()
        {
            for (int i = 0; i < 4; ++i)
            {
                if (IsGamepadAvailable(i))
                {
                    return i;
                }
            }
            return -1;
        }

        void applyGamepadState(PadInputState &state)
        {
            if (!IsWindowReady())
            {
                return;
            }

            const int gamepad = findFirstGamepad();
            if (gamepad < 0)
            {
                return;
            }

            // Raylib mapping (PS2 -> raylib buttons/axes):
            // D-Pad -> LEFT_FACE_*, Cross/Circle/Square/Triangle -> RIGHT_FACE_*
            // L1/R1 -> TRIGGER_1, L2/R2 -> TRIGGER_2, L3/R3 -> THUMB
            // Select/Start -> MIDDLE_LEFT/MIDDLE_RIGHT
            state.lx = axisToByte(GetGamepadAxisMovement(gamepad, GAMEPAD_AXIS_LEFT_X));
            state.ly = axisToByte(GetGamepadAxisMovement(gamepad, GAMEPAD_AXIS_LEFT_Y));
            state.rx = axisToByte(GetGamepadAxisMovement(gamepad, GAMEPAD_AXIS_RIGHT_X));
            state.ry = axisToByte(GetGamepadAxisMovement(gamepad, GAMEPAD_AXIS_RIGHT_Y));

            setButton(state, kPadBtnUp, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_LEFT_FACE_UP));
            setButton(state, kPadBtnDown, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_LEFT_FACE_DOWN));
            setButton(state, kPadBtnLeft, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_LEFT_FACE_LEFT));
            setButton(state, kPadBtnRight, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_LEFT_FACE_RIGHT));

            setButton(state, kPadBtnCross, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_RIGHT_FACE_DOWN));
            setButton(state, kPadBtnCircle, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_RIGHT_FACE_RIGHT));
            setButton(state, kPadBtnSquare, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_RIGHT_FACE_LEFT));
            setButton(state, kPadBtnTriangle, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_RIGHT_FACE_UP));

            setButton(state, kPadBtnL1, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_LEFT_TRIGGER_1));
            setButton(state, kPadBtnR1, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_RIGHT_TRIGGER_1));
            setButton(state, kPadBtnL2, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_LEFT_TRIGGER_2));
            setButton(state, kPadBtnR2, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_RIGHT_TRIGGER_2));

            setButton(state, kPadBtnL3, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_LEFT_THUMB));
            setButton(state, kPadBtnR3, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_RIGHT_THUMB));

            setButton(state, kPadBtnSelect, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_MIDDLE_LEFT));
            setButton(state, kPadBtnStart, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_MIDDLE_RIGHT));
        }

        void applyKeyboardState(PadInputState &state, bool allowAnalog)
        {
            if (!IsWindowReady())
            {
                return;
            }

            // Keyboard mapping (PS2 -> keys):
            // D-Pad: arrows, Square/Cross/Circle/Triangle: Z/X/C/V
            // L1/R1: Q/E, L2/R2: 1/3, Start/Select: Enter/RightShift
            // L3/R3: LeftCtrl/RightCtrl, Analog left: WASD
            setButton(state, kPadBtnUp, IsKeyDown(KEY_UP));
            setButton(state, kPadBtnDown, IsKeyDown(KEY_DOWN));
            setButton(state, kPadBtnLeft, IsKeyDown(KEY_LEFT));
            setButton(state, kPadBtnRight, IsKeyDown(KEY_RIGHT));

            setButton(state, kPadBtnSquare, IsKeyDown(KEY_Z));
            setButton(state, kPadBtnCross, IsKeyDown(KEY_X));
            setButton(state, kPadBtnCircle, IsKeyDown(KEY_C));
            setButton(state, kPadBtnTriangle, IsKeyDown(KEY_V));

            setButton(state, kPadBtnL1, IsKeyDown(KEY_Q));
            setButton(state, kPadBtnR1, IsKeyDown(KEY_E));
            setButton(state, kPadBtnL2, IsKeyDown(KEY_ONE));
            setButton(state, kPadBtnR2, IsKeyDown(KEY_THREE));

            setButton(state, kPadBtnStart, IsKeyDown(KEY_ENTER));
            setButton(state, kPadBtnSelect, IsKeyDown(KEY_RIGHT_SHIFT));
            setButton(state, kPadBtnL3, IsKeyDown(KEY_LEFT_CONTROL));
            setButton(state, kPadBtnR3, IsKeyDown(KEY_RIGHT_CONTROL));

            if (!allowAnalog)
            {
                return;
            }

            float ax = 0.0f;
            float ay = 0.0f;
            if (IsKeyDown(KEY_D))
                ax += 1.0f;
            if (IsKeyDown(KEY_A))
                ax -= 1.0f;
            if (IsKeyDown(KEY_S))
                ay += 1.0f;
            if (IsKeyDown(KEY_W))
                ay -= 1.0f;

            if (ax != 0.0f || ay != 0.0f)
            {
                state.lx = axisToByte(ax);
                state.ly = axisToByte(ay);
            }
        }

        void resetPadStateLocked()
        {
            for (PadPortState &portState : g_padPorts)
            {
                portState = PadPortState{};
            }
        }

        PadPortState *lookupPadPortStateLocked(int port, int slot)
        {
            if (port < 0 || port >= static_cast<int>(kPadPortCount))
            {
                return nullptr;
            }
            if (slot < 0 || slot >= static_cast<int>(kPadSlotCount))
            {
                return nullptr;
            }
            return &g_padPorts[port];
        }

        void initializePadPortLocked(PadPortState &portState, uint32_t dmaAddr)
        {
            portState.open = true;
            portState.analogMode = false;  // real pads open DIGITAL
            portState.pressureEnabled = false;
            portState.buttonMask = 0xFFFFu;
            portState.dmaAddr = dmaAddr;
            portState.reqState = 0u;
            portState.transientState = 0u;
        }

        void queueExecCmdStateLocked(PadPortState &portState)
        {
            portState.transientState = static_cast<uint32_t>(kPadStateExecCmd);
        }

        uint8_t pressureValue(const PadInputState &state, const PadPortState &portState, uint16_t mask)
        {
            if (!portState.pressureEnabled)
            {
                return 0u;
            }
            if ((portState.buttonMask & mask) == 0u)
            {
                return 0u;
            }
            return ((state.buttons & mask) == 0u) ? 0xFFu : 0u;
        }

        void fillPadStatus(uint8_t *data, const PadInputState &state, const PadPortState &portState)
        {
            std::memset(data, 0, 32);
            data[1] = portState.analogMode ? kPadModeDualShock : kPadModeDigital;
            data[2] = static_cast<uint8_t>(state.buttons & 0xFFu);
            data[3] = static_cast<uint8_t>((state.buttons >> 8) & 0xFFu);
            data[4] = state.rx;
            data[5] = state.ry;
            data[6] = state.lx;
            data[7] = state.ly;
            data[8] = pressureValue(state, portState, kPadBtnRight);
            data[9] = pressureValue(state, portState, kPadBtnLeft);
            data[10] = pressureValue(state, portState, kPadBtnUp);
            data[11] = pressureValue(state, portState, kPadBtnDown);
            data[12] = pressureValue(state, portState, kPadBtnTriangle);
            data[13] = pressureValue(state, portState, kPadBtnCircle);
            data[14] = pressureValue(state, portState, kPadBtnCross);
            data[15] = pressureValue(state, portState, kPadBtnSquare);
            data[16] = pressureValue(state, portState, kPadBtnL1);
            data[17] = pressureValue(state, portState, kPadBtnL2);
            data[18] = pressureValue(state, portState, kPadBtnR1);
            data[19] = pressureValue(state, portState, kPadBtnR2);
        }

        struct PadRecord
        {
            uint16_t buttons = 0xFFFFu;
            uint8_t lx = 0x80u;
            uint8_t ly = 0x80u;
            uint8_t rx = 0x80u;
            uint8_t ry = 0x80u;
        };

        std::mutex s_padHookMutex;
        bool s_padHookInitialized = false;

        bool s_playActive = false;
        bool s_recActive = false;
        bool s_playHold = false;

        std::string s_recFilename;
        std::vector<PadRecord> s_recRecords;
        size_t s_recPolls = 0;

        std::string s_playFilename;
        std::vector<PadRecord> s_playRecords;
        size_t s_playPollIndex = 0;
        bool s_playEndReported = false;

        // PROBE-MK
        std::chrono::steady_clock::time_point s_mkStart = std::chrono::steady_clock::now();
        unsigned s_mkCounter = 0;
        std::vector<std::pair<unsigned, size_t>> s_playMarks;
        unsigned s_playStopMark = 0;
        double mkSecondsSinceStart()
        {
            return std::chrono::duration<double>(std::chrono::steady_clock::now() - s_mkStart).count();
        }

        void flushRecordFileLocked()
        {
            if (s_recFilename.empty())
            {
                return;
            }
            std::string tmpPath = s_recFilename + ".tmp";
            std::ofstream out(tmpPath, std::ios::binary | std::ios::trunc);
            if (!out.is_open())
            {
                return;
            }
            const char header[] = "PADREC1\n";
            out.write(header, 8);
            for (const auto &rec : s_recRecords)
            {
                uint8_t buf[6];
                buf[0] = static_cast<uint8_t>(rec.buttons & 0xFFu);
                buf[1] = static_cast<uint8_t>((rec.buttons >> 8) & 0xFFu);
                buf[2] = rec.lx;
                buf[3] = rec.ly;
                buf[4] = rec.rx;
                buf[5] = rec.ry;
                out.write(reinterpret_cast<const char *>(buf), sizeof(buf));
            }
            out.flush();
            out.close();

            std::remove(s_recFilename.c_str());
            if (std::rename(tmpPath.c_str(), s_recFilename.c_str()) != 0)
            {
                std::ofstream direct(s_recFilename, std::ios::binary | std::ios::trunc);
                if (direct.is_open())
                {
                    direct.write(header, 8);
                    for (const auto &rec : s_recRecords)
                    {
                        uint8_t buf[6];
                        buf[0] = static_cast<uint8_t>(rec.buttons & 0xFFu);
                        buf[1] = static_cast<uint8_t>((rec.buttons >> 8) & 0xFFu);
                        buf[2] = rec.lx;
                        buf[3] = rec.ly;
                        buf[4] = rec.rx;
                        buf[5] = rec.ry;
                        direct.write(reinterpret_cast<const char *>(buf), sizeof(buf));
                    }
                }
            }
        }

        void onProcessExitPadRec()
        {
            std::lock_guard<std::mutex> lock(s_padHookMutex);
            if (s_recActive)
            {
                flushRecordFileLocked();
            }
        }

        void initPadRecordReplayLocked()
        {
            if (s_padHookInitialized)
            {
                return;
            }
            s_padHookInitialized = true;
            s_mkStart = std::chrono::steady_clock::now(); // PROBE-MK

            const char *playEnv = std::getenv("PS2X_PAD_PLAY");
            const char *recEnv = std::getenv("PS2X_PAD_REC");
            const char *holdEnv = std::getenv("PS2X_PAD_PLAY_HOLD");

            if (holdEnv && (std::strcmp(holdEnv, "1") == 0))
            {
                s_playHold = true;
            }

            const bool hasPlay = (playEnv != nullptr && playEnv[0] != '\0');
            const bool hasRec = (recEnv != nullptr && recEnv[0] != '\0');

            if (hasPlay && hasRec)
            {
                ::ps2xSafeLog("[pad] warning: both PS2X_PAD_PLAY and PS2X_PAD_REC set; PLAY wins, REC ignored\n");
                std::fflush(stderr);
            }

            if (hasPlay)
            {
                s_playActive = true;
                s_playFilename = playEnv;
                std::ifstream in(s_playFilename, std::ios::binary | std::ios::ate);
                if (in.is_open())
                {
                    const std::streamsize fileSize = in.tellg();
                    in.seekg(0, std::ios::beg);
                    if (fileSize >= 8)
                    {
                        std::vector<uint8_t> buffer(static_cast<size_t>(fileSize));
                        in.read(reinterpret_cast<char *>(buffer.data()), fileSize);
                        if (std::memcmp(buffer.data(), "PADREC1\n", 8) == 0)
                        {
                            const size_t payloadSize = buffer.size() - 8;
                            size_t recordSize = 6;
                            if (payloadSize % 7 == 0 && payloadSize % 6 != 0)
                            {
                                recordSize = 7;
                            }
                            const size_t numRecords = payloadSize / recordSize;
                            s_playRecords.reserve(numRecords);
                            for (size_t i = 0; i < numRecords; ++i)
                            {
                                const size_t offset = 8 + i * recordSize;
                                PadRecord rec;
                                rec.buttons = static_cast<uint16_t>(buffer[offset] | (buffer[offset + 1] << 8));
                                rec.lx = buffer[offset + 2];
                                rec.ly = buffer[offset + 3];
                                rec.rx = buffer[offset + 4];
                                rec.ry = buffer[offset + 5];
                                s_playRecords.push_back(rec);
                            }
                        }
                        else
                        {
                            ::ps2xSafeLog("[padplay] ERROR: invalid header in %s\n", s_playFilename.c_str());
                            std::fflush(stderr);
                        }
                    }
                    in.close();
                }
                else
                {
                    ::ps2xSafeLog("[padplay] ERROR: failed to open %s\n", s_playFilename.c_str());
                    std::fflush(stderr);
                }

                ::ps2xSafeLog("[padplay] loaded %zu polls from %s\n", s_playRecords.size(), s_playFilename.c_str());
                std::fflush(stderr);

                // PROBE-MK
                {
                    std::ifstream mf(s_playFilename + ".marks");
                    if (mf.is_open())
                    {
                        unsigned mn = 0;
                        size_t mp = 0;
                        while (mf >> mn >> mp)
                        {
                            s_playMarks.emplace_back(mn, mp);
                        }
                        ::ps2xSafeLog("[padplay] loaded %zu marks\n", s_playMarks.size());
                        std::fflush(stderr);
                    }
                    const char *stopEnv = std::getenv("PS2X_PAD_STOP_MARK");
                    if (stopEnv && stopEnv[0] != '\0')
                    {
                        s_playStopMark = static_cast<unsigned>(std::strtoul(stopEnv, nullptr, 10));
                    }
                }
            }
            else if (hasRec)
            {
                s_recActive = true;
                s_recFilename = recEnv;
                std::atexit(onProcessExitPadRec);
                ::ps2xSafeLog("[padrec] recording to %s\n", s_recFilename.c_str());
                std::fflush(stderr);
            }
        }

        bool isPadPathRead()
        {
            const char *env = std::getenv("PS2X_PAD_PATH");
            return (env != nullptr && std::strcmp(env, "read") == 0);
        }

        void applyPadRecordReplay(PadInputState &state)
        {
            std::lock_guard<std::mutex> lock(s_padHookMutex);
            initPadRecordReplayLocked();

            if (s_playActive)
            {
                const size_t N = s_playRecords.size();
                const size_t n = s_playPollIndex++;

                // PROBE-MK
                for (const auto &mk : s_playMarks)
                {
                    if (mk.second == n)
                    {
                        ::ps2xSafeLog("[padplay] mark %u reached poll=%zu t=%.1fs\n", mk.first, n, mkSecondsSinceStart());
                        std::fflush(stderr);
                        if (s_playStopMark != 0 && mk.first == s_playStopMark)
                        {
                            ::ps2xSafeLog("[padplay] stop at mark %u\n", mk.first);
                            std::fflush(stdout);
                            std::fflush(stderr);
                            std::_Exit(0);
                        }
                    }
                }

                if (n < N)
                {
                    const auto &rec = s_playRecords[n];
                    state.buttons = rec.buttons;
                    state.lx = rec.lx;
                    state.ly = rec.ly;
                    state.rx = rec.rx;
                    state.ry = rec.ry;
                }
                else
                {
                    if (!s_playEndReported)
                    {
                        s_playEndReported = true;
                        ::ps2xSafeLog("[padplay] END at poll %zu\n", N);
                        std::fflush(stderr);
                        ::ps2xSafeLog("[bench] START poll=%zu\n", N);
                        std::fflush(stderr);
                    }
                    if (s_playHold && !s_playRecords.empty())
                    {
                        const auto &last = s_playRecords.back();
                        state.buttons = last.buttons;
                        state.lx = last.lx;
                        state.ly = last.ly;
                        state.rx = last.rx;
                        state.ry = last.ry;
                    }
                    else
                    {
                        state.buttons = 0xFFFFu;
                        state.lx = 0x80u;
                        state.ly = 0x80u;
                        state.rx = 0x80u;
                        state.ry = 0x80u;
                    }
                }

                if (n > 0 && (n % 3600 == 0))
                {
                    ::ps2xSafeLog("[padplay] poll=%zu/%zu\n", n, N);
                    std::fflush(stderr);
                }
            }
            else if (s_recActive)
            {
                PadRecord rec;
                rec.buttons = state.buttons;
                rec.lx = state.lx;
                rec.ly = state.ly;
                rec.rx = state.rx;
                rec.ry = state.ry;
                s_recRecords.push_back(rec);
                ++s_recPolls;

                if (s_recPolls % 600 == 0)
                {
                    flushRecordFileLocked();
                }
                if (s_recPolls % 3600 == 0)
                {
                    ::ps2xSafeLog("[padrec] polls=%zu\n", s_recPolls);
                    std::fflush(stderr);
                }
            }
        }

        bool readPadPortData(int port, int slot, PS2Runtime *runtime, uint8_t *outData, uint32_t dataAddr)
        {
            if (!outData)
            {
                return false;
            }

            PadPortState portState;
            {
                std::lock_guard<std::mutex> lock(g_padStateMutex);
                const PadPortState *sharedPortState = lookupPadPortStateLocked(port, slot);
                if (!sharedPortState || !sharedPortState->open)
                {
                    return false;
                }
                portState = *sharedPortState;
            }

            PadInputState state;
            bool useOverride = false;
            {
                std::lock_guard<std::mutex> lock(g_padOverrideMutex);
                if (g_padOverrideEnabled)
                {
                    state = g_padOverrideState;
                    useOverride = true;
                }
            }

            bool usedBackend = false;
            if (!useOverride)
            {
                uint8_t backendData[32]{};
                if (runtime && runtime->padBackend().readState(port, slot, backendData, sizeof(backendData)))
                {
                    state.buttons = static_cast<uint16_t>(backendData[2] | (backendData[3] << 8));
                    state.rx = backendData[4];
                    state.ry = backendData[5];
                    state.lx = backendData[6];
                    state.ly = backendData[7];
                    usedBackend = true;
                }
                else
                {
                    applyGamepadState(state);
                    applyKeyboardState(state, portState.analogMode);
                }
            }

            if (port == 0) // FEAT-KBM1
                kbmApplyPad(state); // FEAT-KBM1

            if (isPadPathRead() && port == 0 && slot == 0)
            {
                applyPadRecordReplay(state);
            }

            fillPadStatus(outData, state, portState);

            {
                std::lock_guard<std::mutex> lock(g_padStateMutex);
                if (PadPortState *sharedPortState = lookupPadPortStateLocked(port, slot))
                {
                    sharedPortState->lastInput = state;
                    std::memcpy(sharedPortState->lastData, outData, sizeof(sharedPortState->lastData));
                    sharedPortState->lastUsedOverride = useOverride;
                    sharedPortState->lastUsedBackend = usedBackend;
                    sharedPortState->lastReadOk = true;
                    sharedPortState->lastReadDataAddr = dataAddr;
                    ++sharedPortState->readCount;
                }
            }

            return true;
        }
    }

    void PadSyncCallback(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        setReturnS32(ctx, 0);
    }

    void scePadEnd(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        {
            std::lock_guard<std::mutex> lock(g_padStateMutex);
            resetPadStateLocked();
        }
        setReturnS32(ctx, 1);
    }

    void scePadEnterPressMode(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)runtime;
        std::lock_guard<std::mutex> lock(g_padStateMutex);
        PadPortState *portState = lookupPadPortStateLocked(static_cast<int>(getRegU32(ctx, 4)),
                                                           static_cast<int>(getRegU32(ctx, 5)));
        if (!portState || !portState->open)
        {
            setReturnS32(ctx, 0);
            return;
        }

        portState->pressureEnabled = true;
        portState->reqState = 0u;
        queueExecCmdStateLocked(*portState);
        setReturnS32(ctx, 1);
    }

    void scePadExitPressMode(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)runtime;
        std::lock_guard<std::mutex> lock(g_padStateMutex);
        PadPortState *portState = lookupPadPortStateLocked(static_cast<int>(getRegU32(ctx, 4)),
                                                           static_cast<int>(getRegU32(ctx, 5)));
        if (!portState || !portState->open)
        {
            setReturnS32(ctx, 0);
            return;
        }

        portState->pressureEnabled = false;
        portState->reqState = 0u;
        queueExecCmdStateLocked(*portState);
        setReturnS32(ctx, 1);
    }

    void scePadGetButtonMask(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        std::lock_guard<std::mutex> lock(g_padStateMutex);
        const PadPortState *portState = lookupPadPortStateLocked(static_cast<int>(getRegU32(ctx, 4)),
                                                                 static_cast<int>(getRegU32(ctx, 5)));
        const uint16_t mask = portState ? portState->buttonMask : 0xFFFFu;
        setReturnS32(ctx, static_cast<int32_t>(mask));
    }

    void scePadGetDmaStr(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        std::lock_guard<std::mutex> lock(g_padStateMutex);
        const PadPortState *portState = lookupPadPortStateLocked(static_cast<int>(getRegU32(ctx, 4)),
                                                                 static_cast<int>(getRegU32(ctx, 5)));
        const uint32_t dmaAddr = portState ? portState->dmaAddr : getRegU32(ctx, 6);
        setReturnU32(ctx, dmaAddr);
    }

    void scePadGetFrameCount(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        static std::atomic<uint32_t> frameCount{0};
        setReturnU32(ctx, frameCount++);
    }

    void scePadGetModVersion(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        // Arbitrary non-zero module version.
        setReturnS32(ctx, 0x0200);
    }

    void scePadGetPortMax(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        setReturnS32(ctx, 2);
    }

    void scePadGetReqState(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        std::lock_guard<std::mutex> lock(g_padStateMutex);
        const PadPortState *portState = lookupPadPortStateLocked(static_cast<int>(getRegU32(ctx, 4)),
                                                                 static_cast<int>(getRegU32(ctx, 5)));
        setReturnS32(ctx, static_cast<int32_t>(portState ? portState->reqState : 0u));
    }

    void scePadGetSlotMax(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        // Most games use one slot unless multitap is active.
        setReturnS32(ctx, 1);
    }

    void scePadGetState(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        std::lock_guard<std::mutex> lock(g_padStateMutex);
        PadPortState *portState = lookupPadPortStateLocked(static_cast<int>(getRegU32(ctx, 4)),
                                                           static_cast<int>(getRegU32(ctx, 5)));
        int32_t state = kPadStateDisconnected;
        if (portState && portState->open)
        {
            if (portState->transientState != 0u)
            {
                state = static_cast<int32_t>(portState->transientState);
                portState->transientState = 0u;
            }
            else
            {
                state = kPadStateStable;
            }
        }
        setReturnS32(ctx, state);
    }

    void scePadInfoAct(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const int32_t act = static_cast<int32_t>(getRegU32(ctx, 6));
        std::lock_guard<std::mutex> lock(g_padStateMutex);
        const PadPortState *portState = lookupPadPortStateLocked(static_cast<int>(getRegU32(ctx, 4)),
                                                                 static_cast<int>(getRegU32(ctx, 5)));
        if (!portState || !portState->open)
        {
            setReturnS32(ctx, 0);
            return;
        }

        if (act < 0)
        {
            setReturnS32(ctx, 2); // small + large motors
            return;
        }
        setReturnS32(ctx, (act < 2) ? 1 : 0);
    }

    void scePadInfoComb(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        // No combined modes reported.
        setReturnS32(ctx, 0);
    }

    void scePadInfoMode(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;

        const int32_t infoMode = static_cast<int32_t>(getRegU32(ctx, 6)); // a2
        const int32_t index = static_cast<int32_t>(getRegU32(ctx, 7));    // a3
        std::lock_guard<std::mutex> lock(g_padStateMutex);
        const PadPortState *portState = lookupPadPortStateLocked(static_cast<int>(getRegU32(ctx, 4)),
                                                                 static_cast<int>(getRegU32(ctx, 5)));
        if (!portState || !portState->open)
        {
            setReturnS32(ctx, 0);
            return;
        }

        const int32_t currentId = portState->analogMode ? kPadTypeDualShock : kPadTypeDigital;
        switch (infoMode)
        {
        case 1: // PAD_MODECURID
            setReturnS32(ctx, currentId);
            return;
        case 2: // PAD_MODECUREXID
            setReturnS32(ctx, currentId);
            return;
        case 3: // PAD_MODECUROFFS
            setReturnS32(ctx, 0);
            return;
        case 4: // PAD_MODETABLE
            if (index == -1)
            {
                setReturnS32(ctx, 1); // one available mode
            }
            else if (index == 0)
            {
                setReturnS32(ctx, currentId);
            }
            else
            {
                setReturnS32(ctx, 0);
            }
            return;
        default:
            setReturnS32(ctx, 0);
            return;
        }
    }

    void scePadInfoPressMode(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        std::lock_guard<std::mutex> lock(g_padStateMutex);
        const PadPortState *portState = lookupPadPortStateLocked(static_cast<int>(getRegU32(ctx, 4)),
                                                                 static_cast<int>(getRegU32(ctx, 5)));
        setReturnS32(ctx, (portState && portState->open) ? 1 : 0);
    }

    void scePadInit(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        {
            std::lock_guard<std::mutex> lock(g_padStateMutex);
            resetPadStateLocked();
        }
        setReturnS32(ctx, 1);
    }

    void scePadInit2(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        scePadInit(rdram, ctx, runtime);
    }

    void scePadPortClose(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        std::lock_guard<std::mutex> lock(g_padStateMutex);
        PadPortState *portState = lookupPadPortStateLocked(static_cast<int>(getRegU32(ctx, 4)),
                                                           static_cast<int>(getRegU32(ctx, 5)));
        if (!portState)
        {
            setReturnS32(ctx, 0);
            return;
        }

        portState->open = false;
        portState->pressureEnabled = false;
        portState->reqState = 0u;
        portState->transientState = 0u;
        setReturnS32(ctx, 1);
    }

    void scePadPortOpen(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)runtime;
        const uint32_t dmaAddr = getRegU32(ctx, 6);
        uint8_t *dmaStr = getMemPtr(rdram, dmaAddr);
        std::lock_guard<std::mutex> lock(g_padStateMutex);
        PadPortState *portState = lookupPadPortStateLocked(static_cast<int>(getRegU32(ctx, 4)),
                                                           static_cast<int>(getRegU32(ctx, 5)));
        if (!portState || (dmaAddr != 0u && !dmaStr))
        {
            setReturnS32(ctx, 0);
            return;
        }

        portState->open = true;
        portState->analogMode = false;     // real pads open DIGITAL
        portState->pressureEnabled = false;
        portState->buttonMask = 0xFFFFu;
        portState->dmaAddr = dmaAddr;
        portState->reqState = 0u;
        portState->transientState = 0u;
        if (dmaStr)
        {
            ps2TraceGuestRangeWrite(rdram, dmaAddr, 32u, "scePadPortOpen", ctx);
            std::memset(dmaStr, 0, 32);
        }
        setReturnS32(ctx, 1);
    }

    void scePadRead(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const int port = static_cast<int>(getRegU32(ctx, 4));
        const int slot = static_cast<int>(getRegU32(ctx, 5));
        const uint32_t dataAddr = getRegU32(ctx, 6);
        uint8_t *data = getMemPtr(rdram, dataAddr);
        if (!data)
        {
            setReturnS32(ctx, 0);
            return;
        }

        ps2TraceGuestRangeWrite(rdram, dataAddr, 32u, "scePadRead", ctx);
        if (!readPadPortData(port, slot, runtime, data, dataAddr))
        {
            setReturnS32(ctx, 0);
            return;
        }

        PS2_IF_AGRESSIVE_LOGS({
            if (g_padReadLogCount == 48)
            {
                static bool s_padCapReported = false;
                if (!s_padCapReported)
                {
                    s_padCapReported = true;
                    ::ps2xSafeLog("[log] cap reached for tag pad:read at idx 48\n");
                    std::fflush(stderr);
                }
            }
            if (g_padReadLogCount < 48)
            {
                const int gamepad = findFirstGamepad();
                const bool gamepadStartPressed =
                    (gamepad >= 0) && IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_MIDDLE_RIGHT);
                const bool startPressed = (data[2] != 0xFFu || data[3] != 0xFFu ||
                                           IsKeyDown(KEY_ENTER) || gamepadStartPressed);
                if (startPressed)
                {
                    const uint32_t guestButtons =
                        (static_cast<uint32_t>(static_cast<uint8_t>(data[2] ^ 0xFFu)) << 8) |
                        static_cast<uint32_t>(static_cast<uint8_t>(data[3] ^ 0xFFu));
                    std::printf("[padread] port=%d slot=%d data2=0x%02x data3=0x%02x guestButtons=0x%04x enter=%d gamepadStart=%d\n",
                                port, slot, data[2], data[3], guestButtons,
                                IsKeyDown(KEY_ENTER) ? 1 : 0, gamepadStartPressed ? 1 : 0);
                    ++g_padReadLogCount;
                }
            }
        });

        setReturnS32(ctx, 1);
    }

    void scePadReqIntToStr(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)runtime;
        const uint32_t state = getRegU32(ctx, 4);
        const uint32_t strAddr = getRegU32(ctx, 5);
        char *buf = reinterpret_cast<char *>(getMemPtr(rdram, strAddr));
        if (!buf)
        {
            setReturnS32(ctx, -1);
            return;
        }

        const char *text = (state == 0) ? "COMPLETE" : "BUSY";
        std::strncpy(buf, text, 31);
        buf[31] = '\0';
        setReturnS32(ctx, 0);
    }

    void scePadSetActAlign(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        setReturnS32(ctx, 1);
    }

    void scePadSetActDirect(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        setReturnS32(ctx, 1);
    }

    void scePadSetButtonInfo(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        std::lock_guard<std::mutex> lock(g_padStateMutex);
        PadPortState *portState = lookupPadPortStateLocked(static_cast<int>(getRegU32(ctx, 4)),
                                                           static_cast<int>(getRegU32(ctx, 5)));
        if (portState && portState->open)
        {
            portState->buttonMask = static_cast<uint16_t>(getRegU32(ctx, 6));
            portState->reqState = 0u;
            queueExecCmdStateLocked(*portState);
        }
        setReturnS32(ctx, 1);
    }

    void scePadSetMainMode(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        std::lock_guard<std::mutex> lock(g_padStateMutex);
        PadPortState *portState = lookupPadPortStateLocked(static_cast<int>(getRegU32(ctx, 4)),
                                                           static_cast<int>(getRegU32(ctx, 5)));
        if (!portState || !portState->open)
        {
            setReturnS32(ctx, 0);
            return;
        }

        portState->analogMode = (getRegU32(ctx, 6) != 0u);
        portState->reqState = 0u;
        queueExecCmdStateLocked(*portState);
        setReturnS32(ctx, 1);
    }

    void scePadSetReqState(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        std::lock_guard<std::mutex> lock(g_padStateMutex);
        PadPortState *portState = lookupPadPortStateLocked(static_cast<int>(getRegU32(ctx, 4)),
                                                           static_cast<int>(getRegU32(ctx, 5)));
        if (portState && portState->open)
        {
            portState->reqState = static_cast<uint32_t>(getRegU32(ctx, 6) ? 1u : 0u);
            queueExecCmdStateLocked(*portState);
        }
        setReturnS32(ctx, 1);
    }

    void scePadSetVrefParam(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        setReturnS32(ctx, 1);
    }

    void scePadSetWarningLevel(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        setReturnS32(ctx, 0);
    }

    void scePadStateIntToStr(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)runtime;
        const uint32_t state = getRegU32(ctx, 4);
        const uint32_t strAddr = getRegU32(ctx, 5);
        char *buf = reinterpret_cast<char *>(getMemPtr(rdram, strAddr));
        if (!buf)
        {
            setReturnS32(ctx, -1);
            return;
        }

        const char *text = "UNKNOWN";
        if (state == 6)
        {
            text = "STABLE";
        }
        else if (state == 1)
        {
            text = "FINDPAD";
        }
        else if (state == 5)
        {
            text = "EXECCMD";
        }
        else if (state == 0)
        {
            text = "DISCONNECTED";
        }

        std::strncpy(buf, text, 31);
        buf[31] = '\0';
        setReturnS32(ctx, 0);
    }

    PadDebugSnapshot getPadDebugSnapshot()
    {
        PadDebugSnapshot snapshot{};
        {
            std::lock_guard<std::mutex> lock(g_padOverrideMutex);
            snapshot.overrideEnabled = g_padOverrideEnabled;
            snapshot.overrideButtons = g_padOverrideState.buttons;
            snapshot.overrideRx = g_padOverrideState.rx;
            snapshot.overrideRy = g_padOverrideState.ry;
            snapshot.overrideLx = g_padOverrideState.lx;
            snapshot.overrideLy = g_padOverrideState.ly;
        }

        {
            std::lock_guard<std::mutex> lock(g_padStateMutex);
            snapshot.readLogCount = g_padReadLogCount;
            for (size_t port = 0; port < kPadDebugPortCount; ++port)
            {
                for (size_t slot = 0; slot < kPadDebugSlotCount; ++slot)
                {
                    const PadPortState &src = g_padPorts[port];
                    PadDebugPortSnapshot &dst = snapshot.ports[port][slot];
                    dst.open = src.open;
                    dst.analogMode = src.analogMode;
                    dst.pressureEnabled = src.pressureEnabled;
                    dst.lastUsedOverride = src.lastUsedOverride;
                    dst.lastUsedBackend = src.lastUsedBackend;
                    dst.lastReadOk = src.lastReadOk;
                    dst.buttonMask = src.buttonMask;
                    dst.lastButtons = src.lastInput.buttons;
                    dst.dmaAddr = src.dmaAddr;
                    dst.reqState = src.reqState;
                    dst.readCount = src.readCount;
                    dst.lastReadDataAddr = src.lastReadDataAddr;
                    dst.rx = src.lastInput.rx;
                    dst.ry = src.lastInput.ry;
                    dst.lx = src.lastInput.lx;
                    dst.ly = src.lastInput.ly;
                    std::memcpy(dst.lastData, src.lastData, sizeof(dst.lastData));
                }
            }
        }
        return snapshot;
    }

    void setPadOverrideState(uint16_t buttons, uint8_t lx, uint8_t ly, uint8_t rx, uint8_t ry)
    {
        std::lock_guard<std::mutex> lock(g_padOverrideMutex);
        g_padOverrideEnabled = true;
        g_padOverrideState.buttons = buttons;
        g_padOverrideState.lx = lx;
        g_padOverrideState.ly = ly;
        g_padOverrideState.rx = rx;
        g_padOverrideState.ry = ry;
    }

    void clearPadOverrideState()
    {
        std::lock_guard<std::mutex> lock(g_padOverrideMutex);
        g_padOverrideEnabled = false;
        g_padOverrideState = PadInputState{};
    }
    PadInputState getCurrentPadInput(int port, PS2Runtime *runtime)
    {
        PadInputState state;
        bool useOverride = false;
        {
            std::lock_guard<std::mutex> lock(g_padOverrideMutex);
            if (g_padOverrideEnabled)
            {
                state = g_padOverrideState;
                useOverride = true;
            }
        }
        if (!useOverride)
        {
            uint8_t backendData[32]{};
            if (runtime && runtime->padBackend().readState(port, 0, backendData, sizeof(backendData)))
            {
                state.buttons = static_cast<uint16_t>(backendData[2] | (backendData[3] << 8));
                state.rx = backendData[4];
                state.ry = backendData[5];
                state.lx = backendData[6];
                state.ly = backendData[7];
            }
            else
            {
                applyGamepadState(state);
                applyKeyboardState(state, true);
            }
        }

        if (port == 0) // FEAT-KBM1
            kbmApplyPad(state); // FEAT-KBM1

        // PS2X_INJECT_PAD support
        struct PadInjection {
            std::string button;
            uint16_t mask = 0;
            uint64_t startMs = 0;
            uint64_t durMs = 0;
            bool active = false;
        };
        static std::vector<PadInjection> s_injections;
        static bool s_injParsed = false;
        static auto s_bootTime = std::chrono::steady_clock::now();

        if (!s_injParsed)
        {
            s_injParsed = true;
            const char *env = std::getenv("PS2X_INJECT_PAD");
            if (env && env[0] != '\0')
            {
                std::string str(env);
                size_t pos = 0;
                while (pos < str.size())
                {
                    size_t comma = str.find(',', pos);
                    std::string item = str.substr(pos, (comma == std::string::npos) ? std::string::npos : (comma - pos));
                    pos = (comma == std::string::npos) ? str.size() : (comma + 1);

                    size_t c1 = item.find(':');
                    size_t c2 = (c1 != std::string::npos) ? item.find(':', c1 + 1) : std::string::npos;
                    if (c1 != std::string::npos && c2 != std::string::npos)
                    {
                        PadInjection inj;
                        inj.button = item.substr(0, c1);
                        try {
                            inj.startMs = std::stoull(item.substr(c1 + 1, c2 - c1 - 1));
                            inj.durMs = std::stoull(item.substr(c2 + 1));
                        } catch (...) { continue; }

                        if (inj.button == "START") inj.mask = kPadBtnStart;
                        else if (inj.button == "CROSS") inj.mask = kPadBtnCross;
                        else if (inj.button == "CIRCLE") inj.mask = kPadBtnCircle;
                        else if (inj.button == "UP") inj.mask = kPadBtnUp;
                        else if (inj.button == "DOWN") inj.mask = kPadBtnDown;
                        else if (inj.button == "LEFT") inj.mask = kPadBtnLeft;
                        else if (inj.button == "RIGHT") inj.mask = kPadBtnRight;

                        if (inj.mask != 0)
                        {
                            s_injections.push_back(inj);
                        }
                    }
                }
            }
        }

        const uint64_t nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - s_bootTime).count();
        for (auto &inj : s_injections)
        {
            bool shouldBeActive = (nowMs >= inj.startMs && nowMs < (inj.startMs + inj.durMs));
            if (shouldBeActive != inj.active)
            {
                inj.active = shouldBeActive;
                ::ps2xSafeLog("[pad] inject %s %s\n", inj.button.c_str(), shouldBeActive ? "down" : "up");
                std::fflush(stderr);
            }
            if (inj.active)
            {
                state.buttons &= ~inj.mask;
            }
        }

        if (port == 0 && !isPadPathRead())
        {
            applyPadRecordReplay(state);
        }

        return state;
    }
}

// PROBE-MK: F7 zone marker. Appends "n poll" to <rec>.marks and flushes the .padrec.
void ps2xPadMarker()
{
    using namespace ps2_stubs;
    std::lock_guard<std::mutex> lock(s_padHookMutex);
    initPadRecordReplayLocked();
    const unsigned n = ++s_mkCounter;
    size_t poll = 0;
    if (s_recActive)
        poll = s_recPolls;
    else if (s_playActive)
        poll = s_playPollIndex;
    ::ps2xSafeLog("[mark] n=%u poll=%zu t=%.1fs\n", n, poll, mkSecondsSinceStart());
    std::fflush(stderr);
    if (s_recActive)
    {
        std::ofstream mf(s_recFilename + ".marks", std::ios::app);
        if (mf.is_open())
        {
            mf << n << " " << poll << "\n";
            mf.close();
        }
        flushRecordFileLocked();
    }
}