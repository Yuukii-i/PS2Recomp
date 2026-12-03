// FEAT-FREECAM
#include "free_cam.h"
#include "ps2_runtime.h"
#include "ps2_runtime_macros.h" // FEAT-FREECAM

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <mutex>

extern void ps2xSafeLog(const char *fmt, ...);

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

void ps2xFreeCamInstall(PS2Runtime &runtime)
{
    if (!ps2xFreeCamEnabled())
        return;
    s_camOrig = runtime.lookupFunction(kCamFnAddr);
    if (s_camOrig)
        runtime.registerFunction(kCamFnAddr, &camHook);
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
