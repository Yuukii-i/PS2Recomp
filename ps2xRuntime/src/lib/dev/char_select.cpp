// FEAT-CS1: "Choose character" entry in the pause ring, a character grid and a voice window.
// The pieces live in an extended copy of the game's menu file, so the game loads and draws them itself;
// everything here runs on the guest thread.
#include "ps2_runtime.h"
#include "ps2_runtime_macros.h"
#include "ps2_dcall.h" // g_currentExecutingFunction

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

extern void ps2xSafeLog(const char *fmt, ...);
extern bool ps2xRequestWho(const char *name);             // dev_console.cpp
extern const char *ps2xCurrentWho(const uint8_t *rdram);  // dev_console.cpp
extern bool ps2xUiPackActive();                           // IsoDisc.cpp

namespace
{
constexpr uint32_t kTextureInitAddr = 0x00288498u;
constexpr uint32_t kRingCtorAddr = 0x00537E90u;
constexpr uint32_t kRingDtorAddr = 0x00537F78u;
constexpr uint32_t kStatPanelAddr = 0x00537360u;
constexpr uint32_t kRingDrawAddr = 0x00537FDCu;
constexpr uint32_t kRingInputAddr = 0x005381D4u;
constexpr uint32_t kSoundAddr = 0x00362178u;
constexpr uint32_t kAllocAddr = 0x0041B800u;
constexpr uint32_t kFreeAddr = 0x0041A3B0u;
constexpr uint32_t kFindLayoutAddr = 0x0038FCC4u;
constexpr uint32_t kGroupInitAddr = 0x0038D2DCu;
constexpr uint32_t kGroupSetupAddr = 0x0038D610u;
constexpr uint32_t kGroupOrderAddr = 0x0038DA5Cu;
constexpr uint32_t kGroupDestroyAddr = 0x0038D4FCu;
constexpr uint32_t kCursorMoveAddr = 0x0038C44Cu;
constexpr uint32_t kLayoutRootPtr = 0x006A3320u;
constexpr uint32_t kFindArg2 = 0x006F3938u;
constexpr uint32_t kFindArg3 = 0x006F3940u;
constexpr uint32_t kCursorObjPtr = 0x006925D4u;
constexpr uint32_t kHelpBarAddr = 0x00536990u;
constexpr uint32_t kSetStateAddr = 0x0038BE60u;
constexpr uint32_t kPauseTaskAddr = 0x006925C8u;
constexpr uint32_t kPauseWordAddr = 0x006925C0u;
constexpr uint32_t kRingLeaveState = 0x002A0274u;
constexpr uint32_t kRingReturnState = 0x0029FFB0u;
constexpr uint32_t kCloseState = 0x002A0F80u;
constexpr uint32_t kCloseFadeAddrA = 0x002ABCA0u;
constexpr uint32_t kCloseFadeAddrB = 0x002B8354u;
constexpr uint32_t kCloseGetAddrA = 0x00281870u;
constexpr uint32_t kCloseGetAddrB = 0x00281994u;
constexpr uint32_t kCloseSetAddr = 0x0027F7FCu;
constexpr uint32_t kCloseObjPtrA = 0x006A3318u;
constexpr uint32_t kCloseObjPtrB = 0x006A331Cu;
constexpr uint32_t kStatPanelPtr = 0x006925E8u;
constexpr uint32_t kHelpBarPtr = 0x006925DCu;
constexpr uint32_t kLeftDoneAddr = 0x0073FEB4u;
constexpr uint32_t kPageStepAddr = 0x006F629Cu;
constexpr uint32_t kSoundMove = 0x006F5170u;
constexpr uint32_t kSoundAccept = 0x006F4EF0u;
constexpr uint32_t kSoundCancel = 0x006F5050u;
constexpr uint32_t kSoundClose = 0x006F3290u;
constexpr uint32_t kSoundRefuse = 0x006F36B0u; // the pause menu's refusal buzzer
constexpr uint32_t kRingLightsAddr = 0x00537CACu;
constexpr uint32_t kPressedAddr = 0x006496FCu;
constexpr uint32_t kDirObjAddr = 0x00699D38u;
constexpr uint32_t kColorScaleAddr = 0x0071E184u;
constexpr uint32_t kPartBytes = 0xB8u;
constexpr uint32_t kSlotBytes = 0x18u;
constexpr uint32_t kSpriteBytes = 0x84u;
constexpr uint32_t kGroupBytes = 0x1Cu;
constexpr uint32_t kKeyBytes = 60u * 12u; // 60 * {time, x, y}
constexpr uint32_t kPageKeyBytes = 11u * 12u; // page tracks: 11 * {time, x, y}
constexpr uint8_t kSpriteDrawFlag = 0x08u;
constexpr float kPageEnd = 10.0f;
constexpr float kBobWrap = 3.14f;
constexpr float kBobAmpCursor = 0.010f;
constexpr float kBobAmpOther = 0.005f;

enum class Picker : int
{
    None,
    Leaving, // the ring folds away
    Grid,
    Voice,
    Back, // pages slide out, then the ring returns
    Out   // pages slide out, then the pause menu closes
};

enum class PartKind : int
{
    Plain,
    Window,
    Back,
    Fill,
    Edge,
    Bounce // face, name, word
};

struct Part
{
    PartKind kind = PartKind::Plain;
    int cell = -1;
    uint32_t sprite = 0;
    float lag = 0.0f; // bob phase offset
};

struct Group
{
    uint32_t obj = 0;
    std::vector<Part> parts;
    // Parts carrying the page tracks; -1 when missing.
    int windowPart = -1;
    int contentPart = -1;
    int bouncePart = -1;
};

// Creation order is draw order: later sprites are drawn in front.
enum GroupId : int
{
    kGroupRing,
    kGroupGrid,
    kGroupVoice,
    kGroupCount
};
constexpr const char *kGroupNames[kGroupCount] = {"cs_ring", "cs_grid", "cs_voice"};

struct Cell
{
    float bounce = 0.0f; // 0..10
    float phase = 0.0f;  // bob
    float amp = kBobAmpOther;
};

struct Rgba
{
    float r, g, b, a;
};

PS2Runtime::RecompiledFunction s_origTextureInit = nullptr;
PS2Runtime::RecompiledFunction s_origCtor = nullptr;
PS2Runtime::RecompiledFunction s_origDtor = nullptr;
PS2Runtime::RecompiledFunction s_origHelpBar = nullptr;
PS2Runtime::RecompiledFunction s_origRingLights = nullptr;
PS2Runtime::RecompiledFunction s_origDraw = nullptr;
PS2Runtime::RecompiledFunction s_origInput = nullptr;

// Guest thread only.
Group s_groups[kGroupCount];
bool s_onChar = false;
Picker s_picker = Picker::None;
int s_gridCursor = 0;  // 0 kei, 1 yumi, 2 spike, 3 jimmy
int s_voiceCursor = 0; // 0 PS1, 1 Ape Escape 2
float s_gridFrame = 0.0f; // page counters, 0..10
float s_voiceFrame = 0.0f;
Cell s_gridCells[4];
Cell s_voiceCells[2];
std::chrono::steady_clock::time_point s_lastRingDraw{};

void resetPicker()
{
    s_picker = Picker::None;
    s_onChar = false;
    s_gridFrame = 0.0f;
    s_voiceFrame = 0.0f;
    for (int i = 0; i < 4; ++i)
        s_gridCells[i] = Cell{0.0f, 0.8f * static_cast<float>(i), kBobAmpOther};
    for (int i = 0; i < 2; ++i)
        s_voiceCells[i] = Cell{0.0f, 0.8f * static_cast<float>(i), kBobAmpOther};
}

// ---- guest memory ----

uint8_t *guestPtr(uint8_t *rdram, uint32_t addr, uint32_t len)
{
    const uint32_t p = addr & 0x1FFFFFFFu;
    if (p == 0u || len > PS2_RAM_SIZE || p > PS2_RAM_SIZE - len)
        return nullptr;
    return rdram + p;
}

template <typename T>
T rd(const uint8_t *p)
{
    T v;
    std::memcpy(&v, p, sizeof(T));
    return v;
}

template <typename T>
void wr(uint8_t *p, T v)
{
    std::memcpy(p, &v, sizeof(T));
}

uint32_t readWord(uint8_t *rdram, uint32_t addr)
{
    const uint8_t *p = guestPtr(rdram, addr, 4u);
    return p ? rd<uint32_t>(p) : 0u;
}

struct RingItem
{
    uint8_t *track = nullptr;
    uint8_t *slot = nullptr;
    uint8_t *sprite = nullptr;
};

// First part of a group, resolved the way the game's ring draw code does.
bool groupItem(uint8_t *rdram, uint32_t groupAddr, RingItem &out)
{
    uint8_t *group = guestPtr(rdram, groupAddr, 0x0Cu);
    if (!group)
        return false;
    uint8_t *hdr = guestPtr(rdram, rd<uint32_t>(group), 0x10u + kPartBytes);
    if (!hdr || hdr[4] == 0)
        return false;
    out.track = hdr + 0x10;
    out.slot = guestPtr(rdram, rd<uint32_t>(group + 8), kSlotBytes);
    if (!out.slot)
        return false;
    out.sprite = guestPtr(rdram, rd<uint32_t>(out.slot), kSpriteBytes);
    return out.sprite != nullptr;
}

void writeColor(uint8_t *slot, uint8_t *sprite, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    slot[4] = r;
    slot[5] = g;
    slot[6] = b;
    slot[7] = a;
    const uint32_t word = static_cast<uint32_t>(r) | (static_cast<uint32_t>(g) << 8) |
                          (static_cast<uint32_t>(b) << 16) | (static_cast<uint32_t>(a) << 24);
    for (int c = 0; c < 4; ++c)
        wr<uint32_t>(sprite + 0x74 + 4 * c, word);
}

// ---- guest calls ----

// Call a guest function and run until it comes back to ra (same guards as kbmRunGuestToReturn).
bool runGuest(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, PS2Runtime::RecompiledFunction first,
              uint32_t entry, uint32_t ra)
{
    const uint32_t savedExecFn = g_currentExecutingFunction;
    ctx->pc = entry;
    g_currentExecutingFunction = entry;
    first(rdram, ctx, runtime);
    if (ctx->pc == entry)
        ctx->pc = ra;
    uint32_t steps = 0;
    while (ctx->pc != ra && ctx->pc != 0u && !runtime->isStopRequested() && steps < 200000u)
    {
        const uint32_t pc = ctx->pc;
        if (!runtime->hasFunction(pc))
            break;
        auto fn = runtime->lookupFunction(pc);
        if (!fn)
            break;
        ++steps;
        g_currentExecutingFunction = pc;
        fn(rdram, ctx, runtime);
    }
    g_currentExecutingFunction = savedExecFn;
    return ctx->pc == ra;
}

struct GuestArgs
{
    uint32_t a0 = 0, a1 = 0, a2 = 0, a3 = 0;
    float f12 = 0.0f, f13 = 0.0f, f14 = 0.0f;
};

uint32_t scratchSp(const R5900Context *ctx)
{
    return (GPR_U32(ctx, 29) - 0x200u) & ~0xFu;
}

// Extra guest call from inside a hook: scratch stack below sp, the context is restored afterwards.
bool callGuest(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr, const GuestArgs &args,
               uint32_t ra, uint32_t *v0 = nullptr)
{
    if (!runtime->hasFunction(addr))
        return false;
    auto fn = runtime->lookupFunction(addr);
    if (!fn)
        return false;
    const R5900Context saved = *ctx;
    const uint32_t sp = scratchSp(ctx);
    SET_GPR_S32(ctx, 29, static_cast<int32_t>(sp));
    SET_GPR_S32(ctx, 4, static_cast<int32_t>(args.a0));
    SET_GPR_S32(ctx, 5, static_cast<int32_t>(args.a1));
    SET_GPR_S32(ctx, 6, static_cast<int32_t>(args.a2));
    SET_GPR_S32(ctx, 7, static_cast<int32_t>(args.a3));
    SET_GPR_S32(ctx, 31, static_cast<int32_t>(ra));
    ctx->f[12] = args.f12;
    ctx->f[13] = args.f13;
    ctx->f[14] = args.f14;
    const bool returned = runGuest(rdram, ctx, runtime, fn, addr, ra);
    if (v0)
        *v0 = returned ? GPR_U32(ctx, 2) : 0u;
    *ctx = saved;
    return returned;
}

void playSound(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t key, uint32_t ra)
{
    GuestArgs args;
    args.a0 = key;
    callGuest(rdram, ctx, runtime, kSoundAddr, args, ra);
}

// ---- groups ----

bool groupsReady()
{
    for (const Group &g : s_groups)
        if (g.obj == 0u)
            return false;
    return true;
}

bool hooksActive()
{
    return ps2xUiPackActive() && groupsReady();
}

void freeObject(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t obj, uint32_t ra)
{
    GuestArgs args;
    args.a0 = obj;
    callGuest(rdram, ctx, runtime, kFreeAddr, args, ra);
}

void destroyGroups(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t ra)
{
    for (Group &g : s_groups)
    {
        if (g.obj != 0u)
        {
            GuestArgs args;
            args.a0 = g.obj;
            callGuest(rdram, ctx, runtime, kGroupDestroyAddr, args, ra);
            freeObject(rdram, ctx, runtime, g.obj, ra);
        }
        g = Group{};
    }
}

void collectParts(uint8_t *rdram, Group &group)
{
    group.parts.clear();
    group.windowPart = group.contentPart = group.bouncePart = -1;
    const uint32_t layout = readWord(rdram, group.obj);
    const uint8_t *hdr = guestPtr(rdram, layout, 0x10u);
    if (!hdr)
        return;
    const uint32_t count = hdr[4];
    for (uint32_t i = 0; i < count; ++i)
    {
        Part part;
        const uint8_t *src = guestPtr(rdram, layout + 0x10u + kPartBytes * i, kPartBytes);
        if (src)
        {
            char name[33] = {};
            std::memcpy(name, src, 32);
            const bool hasCell = name[0] != '\0' && std::strlen(name) > 4 && name[4] >= '0' && name[4] <= '9';
            if (std::strcmp(name, "back") == 0)
                part.kind = PartKind::Back;
            else if (hasCell && std::strncmp(name, "fill", 4) == 0)
                part.kind = PartKind::Fill, part.cell = name[4] - '0';
            else if (hasCell && std::strncmp(name, "edge", 4) == 0)
                part.kind = PartKind::Edge, part.cell = name[4] - '0';
            else if (hasCell && (std::strncmp(name, "face", 4) == 0 || std::strncmp(name, "name", 4) == 0 ||
                                 std::strncmp(name, "word", 4) == 0))
                part.kind = PartKind::Bounce, part.cell = name[4] - '0',
                part.lag = std::strncmp(name, "name", 4) == 0 ? 0.5f : 0.0f;
            else if (std::strncmp(name, "win", 3) == 0)
                part.kind = PartKind::Window;

            const int index = static_cast<int>(i);
            if (std::strcmp(name, "win00") == 0)
                group.windowPart = index;
            else if (std::strcmp(name, "title") == 0 || std::strcmp(name, "voice") == 0)
                group.contentPart = index;
            else if (std::strcmp(name, "face0") == 0 || std::strcmp(name, "word0") == 0)
                group.bouncePart = index;
        }
        group.parts.push_back(part); // one entry per slot, in layout order
    }
}

bool createGroup(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, int id, uint32_t ra)
{
    const char *name = kGroupNames[id];
    GuestArgs args;
    args.a0 = kGroupBytes;
    uint32_t obj = 0;
    callGuest(rdram, ctx, runtime, kAllocAddr, args, ra, &obj);
    uint8_t *objPtr = guestPtr(rdram, obj, kGroupBytes);
    if (!objPtr)
    {
        ps2xSafeLog("[charsel] no memory for %s\n", name);
        return false;
    }
    std::memset(objPtr, 0, kGroupBytes);

    // The name sits inside the scratch area, above the callee's stack pointer.
    const uint32_t nameAddr = scratchSp(ctx) + 0x100u;
    uint8_t *namePtr = guestPtr(rdram, nameAddr, 32u);
    uint32_t layout = 0;
    if (namePtr)
    {
        std::memset(namePtr, 0, 32);
        std::memcpy(namePtr, name, std::strlen(name));
        args = GuestArgs{};
        args.a0 = readWord(rdram, kLayoutRootPtr);
        args.a1 = nameAddr;
        args.a2 = kFindArg2;
        args.a3 = kFindArg3;
        callGuest(rdram, ctx, runtime, kFindLayoutAddr, args, ra, &layout);
    }
    if (layout == 0u)
    {
        freeObject(rdram, ctx, runtime, obj, ra);
        ps2xSafeLog("[charsel] layout %s not found\n", name);
        return false;
    }

    args = GuestArgs{};
    args.a0 = obj;
    args.a1 = layout;
    callGuest(rdram, ctx, runtime, kGroupInitAddr, args, ra);
    args.a1 = 6u;
    callGuest(rdram, ctx, runtime, kGroupSetupAddr, args, ra);
    args.a1 = 0xCu;
    callGuest(rdram, ctx, runtime, kGroupOrderAddr, args, ra);

    s_groups[id].obj = obj;
    collectParts(rdram, s_groups[id]);
    return true;
}

// ---- texture places, ring lifetime, stat panel ----

void textureInitHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    // The extended menu file needs more texture places in layer 6.
    if (ctx->pc == kTextureInitAddr && ps2xUiPackActive() && GPR_U32(ctx, 4) == 6u && GPR_S32(ctx, 5) < 0x30)
        SET_GPR_S32(ctx, 5, 0x30);
    s_origTextureInit(rdram, ctx, runtime);
}

void ringCtorHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (ctx->pc != kRingCtorAddr || !ps2xUiPackActive())
    {
        s_origCtor(rdram, ctx, runtime);
        return;
    }
    const uint32_t ra = GPR_U32(ctx, 31);
    for (Group &g : s_groups)
        g = Group{}; // older pointers are forgotten, not freed
    if (!runGuest(rdram, ctx, runtime, s_origCtor, kRingCtorAddr, ra))
        return;
    for (int i = 0; i < kGroupCount; ++i)
    {
        if (!createGroup(rdram, ctx, runtime, i, ra))
        {
            destroyGroups(rdram, ctx, runtime, ra);
            break;
        }
    }
}

void ringDtorHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (ctx->pc == kRingDtorAddr)
    {
        destroyGroups(rdram, ctx, runtime, GPR_U32(ctx, 31));
        resetPicker();
    }
    s_origDtor(rdram, ctx, runtime);
}

// Keeps the game's OK/Cancel bar up while a page is being used.
void helpBarHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (ctx->pc == kHelpBarAddr && (s_picker == Picker::Grid || s_picker == Picker::Voice) && hooksActive())
    {
        const uint32_t bar = readWord(rdram, kHelpBarPtr);
        if (bar != 0u && GPR_U32(ctx, 4) == bar)
            SET_GPR_S32(ctx, 5, 1);
    }
    s_origHelpBar(rdram, ctx, runtime);
}

// The ring's lights (and their looping sound) stay off behind the pages.
void ringLightsHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (ctx->pc == kRingLightsAddr && s_picker != Picker::None && s_picker != Picker::Leaving && hooksActive())
    {
        ctx->pc = GPR_U32(ctx, 31);
        return;
    }
    s_origRingLights(rdram, ctx, runtime);
}

// ---- pages ----

// A bob factor from the environment, default 1.
float envFactor(const char *name)
{
    const char *env = std::getenv(name);
    if (!env || !*env)
        return 1.0f;
    char *end = nullptr;
    const float v = std::strtof(env, &end);
    return (end != env && std::isfinite(v)) ? std::clamp(v, 0.0f, 5.0f) : 1.0f;
}

// Advance one cell's bob by a picker frame.
void stepBob(Cell &cell, bool onCursor, bool shown)
{
    static const float speed = envFactor("PS2X_CHARSEL_BOB_SPEED");
    if (shown)
    {
        if (cell.phase >= kBobWrap)
            cell.phase -= kBobWrap;
        else
            cell.phase += (onCursor ? 0.07f : 0.025f) * speed;
    }
    const float target = onCursor ? kBobAmpCursor : kBobAmpOther;
    cell.amp += std::clamp(target - cell.amp, -0.0005f, 0.0005f);
}

float readFloat(uint8_t *rdram, uint32_t addr, float fallback)
{
    const uint8_t *p = guestPtr(rdram, addr, 4u);
    return p ? rd<float>(p) : fallback;
}

void setState(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t fn, uint32_t ra)
{
    GuestArgs args;
    args.a0 = kPauseTaskAddr;
    args.a1 = fn;
    callGuest(rdram, ctx, runtime, kSetStateAddr, args, ra);
}

// Entry n of the page track at partOffset of a part; x and y are left alone when there is none.
void readPageKey(uint8_t *rdram, uint32_t layout, int part, uint32_t partOffset, int n, float &x, float &y)
{
    if (part < 0)
        return;
    const uint8_t *src = guestPtr(rdram, layout + 0x10u + kPartBytes * static_cast<uint32_t>(part), kPartBytes);
    if (!src)
        return;
    const uint8_t *keys = guestPtr(rdram, rd<uint32_t>(src + partOffset), kPageKeyBytes);
    if (!keys)
        return;
    x = rd<float>(keys + 12 * n + 4);
    y = rd<float>(keys + 12 * n + 8);
}

void drawGroup(uint8_t *rdram, const Group &group, float frame, const Cell *cells, int cellCount, int cursor,
               int inUse)
{
    if (!(frame > 0.0f))
        return;
    const uint32_t layout = readWord(rdram, group.obj);
    const uint32_t slots = readWord(rdram, group.obj + 8u);
    if (layout == 0u || slots == 0u)
        return;
    const int n = std::clamp(static_cast<int>(frame), 0, 10);
    float windowX = 0.0f, windowY = 0.0f, contentX = 0.0f, contentY = 0.0f;
    readPageKey(rdram, layout, group.windowPart, 0x98u, n, windowX, windowY);
    readPageKey(rdram, layout, group.contentPart, 0x98u, n, contentX, contentY);
    static const float bobScale = envFactor("PS2X_CHARSEL_BOB");

    for (size_t i = 0; i < group.parts.size(); ++i)
    {
        const Part &part = group.parts[i];
        const uint32_t index = static_cast<uint32_t>(i);
        const uint8_t *src = guestPtr(rdram, layout + 0x10u + kPartBytes * index, kPartBytes);
        uint8_t *slot = guestPtr(rdram, slots + kSlotBytes * index, kSlotBytes);
        if (!src || !slot)
            continue;
        uint8_t *sprite = guestPtr(rdram, rd<uint32_t>(slot), kSpriteBytes);
        if (!sprite)
            continue;

        const bool onCursor = part.cell == cursor;
        const bool used = part.cell == inUse;
        Rgba col{1.0f, 1.0f, 1.0f, 1.0f};
        bool hidden = false;
        if (part.kind == PartKind::Back)
            col = Rgba{0.11f, 0.115f, 0.455f, 1.0f};
        else if (part.kind == PartKind::Fill)
        {
            if (onCursor && used)
                col = Rgba{0.13f, 0.45f, 0.45f, 0.9f};
            else if (onCursor)
                col = Rgba{0.23f, 0.27f, 0.75f, 0.9f};
            else
                col = Rgba{0.11f, 0.11f, 0.4f, 0.8f};
        }
        else if (part.kind == PartKind::Edge)
        {
            if (onCursor)
                col = Rgba{1.0f, 0.84f, 0.08f, 1.0f};
            else if (used)
                col = Rgba{0.21f, 0.88f, 0.35f, 1.0f};
            else
                hidden = true;
        }

        const bool windowSide = part.kind == PartKind::Window || part.kind == PartKind::Back;
        wr<float>(sprite + 0x10, rd<float>(src + 0x60) + (windowSide ? windowX : contentX));
        wr<float>(sprite + 0x14, rd<float>(src + 0x64) + (windowSide ? windowY : contentY));
        if (part.kind == PartKind::Bounce && part.cell >= 0 && part.cell < cellCount)
        {
            const Cell &cell = cells[part.cell];
            const float bob = cell.amp * bobScale * std::fabs(std::sin(cell.phase + part.lag));
            wr<float>(sprite + 0x14, rd<float>(sprite + 0x14) - bob);
            float scaleX = 1.0f, scaleY = 1.0f;
            const int step = std::clamp(static_cast<int>(cell.bounce), 0, 10);
            readPageKey(rdram, layout, group.bouncePart, 0xA4u, step, scaleX, scaleY);
            wr<float>(sprite + 0x38, scaleX);
            wr<float>(sprite + 0x3C, scaleY);
        }
        const float alpha = hidden ? 0.0f : std::clamp(col.a * 128.0f, 0.0f, 128.0f);
        writeColor(slot, sprite, static_cast<uint8_t>(col.r * 127.0f), static_cast<uint8_t>(col.g * 127.0f),
                   static_cast<uint8_t>(col.b * 127.0f), static_cast<uint8_t>(alpha));
        slot[0x14] = 1;
        if (!hidden)
            sprite[4] |= kSpriteDrawFlag;
    }
}

void drawPages(uint8_t *rdram)
{
    if (!(s_gridFrame > 0.0f) && !(s_voiceFrame > 0.0f))
        return;
    const char *who = ps2xCurrentWho(rdram);
    int inUseCell = 0;
    int inUseVoice = -1; // -1: Spike not in use
    if (std::strcmp(who, "yumi") == 0)
        inUseCell = 1;
    else if (std::strcmp(who, "spike") == 0)
        inUseCell = 2, inUseVoice = 0;
    else if (std::strcmp(who, "spike_ae2") == 0)
        inUseCell = 2, inUseVoice = 1;
    else if (std::strcmp(who, "jimmy") == 0)
        inUseCell = 3;
    drawGroup(rdram, s_groups[kGroupGrid], s_gridFrame, s_gridCells, 4, s_gridCursor, inUseCell);
    drawGroup(rdram, s_groups[kGroupVoice], s_voiceFrame, s_voiceCells, 2, s_voiceCursor, inUseVoice);
}

// Point the game's hand cursor at the cell under the picker cursor.
void moveHand(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t ra)
{
    const bool voice = s_picker == Picker::Voice;
    if (!voice && s_picker != Picker::Grid)
        return;
    if ((voice ? s_voiceFrame : s_gridFrame) < kPageEnd)
        return;
    const Group &group = s_groups[voice ? kGroupVoice : kGroupGrid];
    const int cursor = voice ? s_voiceCursor : s_gridCursor;
    const uint32_t layout = readWord(rdram, group.obj);
    const uint8_t *first = nullptr;
    const uint8_t *last = nullptr;
    for (size_t i = 0; i < group.parts.size() && layout != 0u; ++i)
    {
        if (group.parts[i].kind != PartKind::Fill || group.parts[i].cell != cursor)
            continue;
        const uint8_t *src =
            guestPtr(rdram, layout + 0x10u + kPartBytes * static_cast<uint32_t>(i), kPartBytes);
        if (!src)
            continue;
        if (!first)
            first = src;
        last = src;
    }
    const uint32_t hand = readWord(rdram, kCursorObjPtr);
    if (!first || hand == 0u)
        return;
    GuestArgs args;
    args.a0 = hand;
    args.f12 = rd<float>(first + 0x60) + 0.02f;
    args.f13 = (rd<float>(first + 0x64) + rd<float>(last + 0x6C)) * 0.5f + 0.02f;
    args.f14 = 0.64f; // as quick as on the options screen
    callGuest(rdram, ctx, runtime, kCursorMoveAddr, args, ra);
}

// One frame of picker input. `pressed` holds the buttons that went down.
void pickerInput(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t pressed, uint32_t ra)
{
    int dir = 0;
    const uint8_t *dirObj = guestPtr(rdram, kDirObjAddr, 0x10u);
    if (dirObj)
    {
        const int32_t hold = rd<int32_t>(dirObj + 0x0C);
        if (dirObj[4] != 0 || (hold > 20 && (hold & 3) == 0))
            dir = rd<int32_t>(dirObj);
    }
    const bool start = (pressed & 0x2u) != 0;
    const bool cancel = (pressed & 0x140u) != 0;
    const bool accept = (pressed & 0x280u) != 0;
    const char *choice = nullptr;

    if (start)
    {
        playSound(rdram, ctx, runtime, kSoundAccept, ra);
        playSound(rdram, ctx, runtime, kSoundClose, ra);
        s_picker = Picker::Out;
        ps2xSafeLog("[charsel] close\n");
    }
    else if (s_picker == Picker::Grid)
    {
        if (cancel)
        {
            playSound(rdram, ctx, runtime, kSoundCancel, ra);
            s_picker = Picker::Back;
            ps2xSafeLog("[charsel] close\n");
        }
        else if (accept)
        {
            if (s_gridCursor == 2)
            {
                const char *who = ps2xCurrentWho(rdram);
                s_voiceCursor = std::strcmp(who, "spike_ae2") == 0 ? 1 : 0;
                s_picker = Picker::Voice;
                playSound(rdram, ctx, runtime, kSoundAccept, ra);
            }
            else
            {
                choice = s_gridCursor == 0 ? "kei" : (s_gridCursor == 1 ? "yumi" : "jimmy");
            }
        }
        else
        {
            const int before = s_gridCursor;
            if (dir == 1 && s_gridCursor >= 2)
                s_gridCursor -= 2;
            else if (dir == 2 && s_gridCursor < 2)
                s_gridCursor += 2;
            else if (dir == 3 && (s_gridCursor & 1))
                s_gridCursor -= 1;
            else if (dir == 4 && !(s_gridCursor & 1))
                s_gridCursor += 1;
            if (s_gridCursor != before)
                playSound(rdram, ctx, runtime, kSoundMove, ra);
        }
    }
    else if (s_picker == Picker::Voice)
    {
        if (cancel)
        {
            s_picker = Picker::Grid;
            playSound(rdram, ctx, runtime, kSoundCancel, ra);
        }
        else if (accept)
        {
            choice = s_voiceCursor == 0 ? "spike" : "spike_ae2";
        }
        else
        {
            const int before = s_voiceCursor;
            if (dir == 1)
                s_voiceCursor = 0;
            else if (dir == 2)
                s_voiceCursor = 1;
            if (s_voiceCursor != before)
                playSound(rdram, ctx, runtime, kSoundMove, ra);
        }
    }

    if (!choice)
        return;
    if (std::strcmp(choice, ps2xCurrentWho(rdram)) == 0)
    {
        playSound(rdram, ctx, runtime, kSoundRefuse, ra);
        ps2xSafeLog("[charsel] already %s\n", choice);
        return;
    }
    ps2xSafeLog("[charsel] choose %s\n", choice);
    playSound(rdram, ctx, runtime, kSoundAccept, ra);
    playSound(rdram, ctx, runtime, kSoundClose, ra);
    ps2xRequestWho(choice);
    s_picker = Picker::Out;
    ps2xSafeLog("[charsel] close\n");
}

// What the options screen does when it closes to the game.
void finishOut(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t ra)
{
    setState(rdram, ctx, runtime, kCloseState, ra);
    if (uint8_t *word = guestPtr(rdram, kPauseWordAddr, 4u))
        wr<uint32_t>(word, 0u);

    GuestArgs args;
    args.f12 = 1.0f;
    args.f13 = 0.08f;
    args.a0 = readWord(rdram, kCloseObjPtrA);
    if (args.a0 != 0u)
        callGuest(rdram, ctx, runtime, kCloseFadeAddrA, args, ra);
    args.a0 = readWord(rdram, kCloseObjPtrB);
    if (args.a0 != 0u)
        callGuest(rdram, ctx, runtime, kCloseFadeAddrB, args, ra);

    uint32_t first = 0, second = 0;
    callGuest(rdram, ctx, runtime, kCloseGetAddrA, GuestArgs{}, ra, &first);
    args = GuestArgs{};
    args.a0 = first;
    if (first != 0u)
        callGuest(rdram, ctx, runtime, kCloseGetAddrB, args, ra, &second);
    args.a0 = second;
    if (second != 0u)
        callGuest(rdram, ctx, runtime, kCloseSetAddr, args, ra);

    resetPicker();
}

// Move a 0..10 counter one step up or down.
void stepCounter(float &value, bool up, float step)
{
    value = up ? std::min(value + step, kPageEnd) : std::max(value - step, 0.0f);
}

// One picker frame, run from the ring draw.
void updatePicker(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t ra)
{
    // The stat panel slides out.
    GuestArgs panel;
    panel.a0 = readWord(rdram, kStatPanelPtr);
    if (panel.a0 != 0u)
        callGuest(rdram, ctx, runtime, kStatPanelAddr, panel, ra);

    if (s_picker == Picker::Leaving && readFloat(rdram, kLeftDoneAddr, 0.0f) >= 1.0f)
        s_picker = Picker::Grid;

    float step = readFloat(rdram, kPageStepAddr, 0.5f);
    if (!(step >= 0.05f && step <= 2.0f))
        step = 0.5f;
    stepCounter(s_gridFrame, s_picker == Picker::Grid || s_picker == Picker::Voice, step);
    stepCounter(s_voiceFrame, s_picker == Picker::Voice, step);
    for (int i = 0; i < 4; ++i)
    {
        stepCounter(s_gridCells[i].bounce, i == s_gridCursor && s_gridFrame >= kPageEnd, step);
        stepBob(s_gridCells[i], i == s_gridCursor, s_gridFrame > 0.0f);
    }
    for (int i = 0; i < 2; ++i)
    {
        stepCounter(s_voiceCells[i].bounce, i == s_voiceCursor && s_voiceFrame >= kPageEnd, step);
        stepBob(s_voiceCells[i], i == s_voiceCursor, s_voiceFrame > 0.0f);
    }

    const bool gridReady = s_picker == Picker::Grid && s_gridFrame >= kPageEnd && s_voiceFrame <= 0.0f;
    const bool voiceReady = s_picker == Picker::Voice && s_voiceFrame >= kPageEnd;
    uint8_t *pressedPtr = guestPtr(rdram, kPressedAddr, 4u);
    if ((gridReady || voiceReady) && pressedPtr)
    {
        const uint32_t pressed = rd<uint32_t>(pressedPtr);
        wr<uint32_t>(pressedPtr, 0u);
        pickerInput(rdram, ctx, runtime, pressed, ra);
    }

    moveHand(rdram, ctx, runtime, ra);
    drawPages(rdram);

    if (s_picker == Picker::Back && s_gridFrame <= 0.0f)
    {
        setState(rdram, ctx, runtime, kRingReturnState, ra);
        s_picker = Picker::None;
    }
    else if (s_picker == Picker::Out && s_gridFrame <= 0.0f && s_voiceFrame <= 0.0f)
    {
        finishOut(rdram, ctx, runtime, ra);
    }
}

// ---- ring draw ----

// Place the five ring words and the added one.
void drawRing(uint8_t *rdram, uint8_t *self, float strength, float posScale, int left, bool active, bool reverse)
{
    const int32_t index = rd<int32_t>(self + 0x20);
    if (index < 0 || index > 4)
        return;
    const int logical = s_onChar ? 5 : index;
    static constexpr int kStop[6] = {0, 12, 24, 30, 36, 48};
    const uint8_t *colorScalePtr = guestPtr(rdram, kColorScaleAddr, 4u);
    const float colorScale = colorScalePtr ? rd<float>(colorScalePtr) : 0.0f;

    for (int k = 0; k <= 5; ++k)
    {
        const int j = (k - logical + 6) % 6;
        const int a = kStop[j];
        float f = static_cast<float>(a);
        if (active && left > 0)
        {
            const int jPrev = (j + (reverse ? -1 : 1) + 6) % 6;
            int d = kStop[jPrev] - a;
            if (d > 30)
                d -= 60;
            if (d < -30)
                d += 60;
            f += static_cast<float>(d) * static_cast<float>(left) / 12.0f;
            if (f < 0.0f)
                f += 60.0f;
            if (f > 60.0f)
                f -= 60.0f;
        }
        const float framePos = f * posScale;
        const int n = (framePos > 0.0f) ? static_cast<int>(std::min(framePos, 59.0f)) : 0;
        const int g = static_cast<int>(std::min(f, 60.0f - f));
        float v = static_cast<float>(30 - g) * strength * (g < 6 ? 0.026666665f : 0.013333333f) + 0.2f;
        if (!(strength > 0.0f))
            v = 0.0f;

        // Entry 5 is the added one: its sprite is the cs_ring group.
        const uint32_t groupAddr = k < 5 ? rd<uint32_t>(self + 4 * k) : s_groups[kGroupRing].obj;
        RingItem item;
        if (!groupItem(rdram, groupAddr, item))
            continue;
        const uint8_t *posKeys = guestPtr(rdram, rd<uint32_t>(item.track + 0x98), kKeyBytes);
        const uint8_t *sclKeys = guestPtr(rdram, rd<uint32_t>(item.track + 0xA4), kKeyBytes);
        if (!posKeys || !sclKeys)
            continue;

        wr<float>(item.sprite + 0x10, rd<float>(item.track + 0x60) + rd<float>(posKeys + 12 * n + 4));
        wr<float>(item.sprite + 0x14, rd<float>(item.track + 0x64) + rd<float>(posKeys + 12 * n + 8));
        wr<float>(item.sprite + 0x38, rd<float>(sclKeys + 12 * n + 4));
        wr<float>(item.sprite + 0x3C, rd<float>(sclKeys + 12 * n + 8));
        const float av = v * rd<float>(item.track + 0x84) * colorScale;
        const uint8_t alpha = (av > 0.0f) ? static_cast<uint8_t>(std::min(av, 255.0f)) : 0;
        item.slot[7] = alpha;
        for (int c = 0; c < 4; ++c)
        {
            uint8_t *word = item.sprite + 0x74 + 4 * c;
            wr<uint32_t>(word, (rd<uint32_t>(word) & 0x00FFFFFFu) | (static_cast<uint32_t>(alpha) << 24));
        }
        if (k == 5)
        {
            writeColor(item.slot, item.sprite, 0x7F, 0x7F, 0x7F, alpha);
            if (alpha != 0)
                item.sprite[4] |= kSpriteDrawFlag;
        }
        item.slot[0x14] = 1;
    }
}

void ringDrawHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (ctx->pc != kRingDrawAddr || !hooksActive())
    {
        s_origDraw(rdram, ctx, runtime);
        return;
    }
    const float strength = ctx->f[12];
    const float posScale = ctx->f[13];
    const uint32_t ra = GPR_U32(ctx, 31);
    uint8_t *self = guestPtr(rdram, GPR_U32(ctx, 4), 0x24u);

    const auto now = std::chrono::steady_clock::now();
    // A live picker survives a long hitch: dropping it would leave the pause menu folded away.
    if (now - s_lastRingDraw > std::chrono::milliseconds(500) &&
        !(s_picker != Picker::None && readWord(rdram, kPauseTaskAddr) == kRingLeaveState))
        resetPicker();
    s_lastRingDraw = now;

    int left = 0;
    bool active = false, reverse = false;
    if (self)
    {
        left = rd<int32_t>(self + 0x18);
        active = self[0x1C] != 0;
        reverse = self[0x1D] != 0;
    }

    if (!runGuest(rdram, ctx, runtime, s_origDraw, kRingDrawAddr, ra))
        return;

    if (self)
        drawRing(rdram, self, strength, posScale, left, active, reverse);
    if (s_picker != Picker::None)
        updatePicker(rdram, ctx, runtime, ra);
}

// ---- ring input ----

void ringInputHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (ctx->pc != kRingInputAddr || !hooksActive())
    {
        s_origInput(rdram, ctx, runtime);
        return;
    }
    const uint32_t ra = GPR_U32(ctx, 31);
    uint8_t *self = guestPtr(rdram, GPR_U32(ctx, 4), 0x24u);
    uint8_t *pressedPtr = guestPtr(rdram, kPressedAddr, 4u);
    if (!self || !pressedPtr)
    {
        s_origInput(rdram, ctx, runtime);
        return;
    }
    const uint32_t pressed = rd<uint32_t>(pressedPtr);

    // The pages take their input in the ring draw; this is only a guard.
    if (s_picker != Picker::None)
    {
        wr<uint32_t>(pressedPtr, 0u);
        SET_GPR_S32(ctx, 2, 5);
        ctx->pc = ra;
        return;
    }

    const int32_t indexBefore = rd<int32_t>(self + 0x20);
    const int logicalBefore = s_onChar ? 5 : indexBefore;

    // While "Choose character" is in front, the hand cursor follows its word (and its bob).
    uint8_t *frontSprite = nullptr;
    uint8_t savedPos[8];
    if (s_onChar)
    {
        RingItem front, added;
        if (groupItem(rdram, rd<uint32_t>(self), front) && groupItem(rdram, s_groups[kGroupRing].obj, added))
        {
            frontSprite = front.sprite;
            std::memcpy(savedPos, frontSprite + 0x10, sizeof(savedPos));
            std::memcpy(frontSprite + 0x10, added.sprite + 0x10, sizeof(savedPos));
        }
    }

    const bool activeBefore = self[0x1C] != 0;
    const bool returned = runGuest(rdram, ctx, runtime, s_origInput, kRingInputAddr, ra);
    if (frontSprite)
        std::memcpy(frontSprite + 0x10, savedPos, sizeof(savedPos));
    if (!returned)
        return;

    const bool activeNow = self[0x1C] != 0;
    if (!activeBefore && activeNow)
    {
        const bool reverse = self[0x1D] != 0;
        if (!reverse)
        {
            if (logicalBefore == 5)
            {
                wr<int32_t>(self + 0x20, 0);
                s_onChar = false;
            }
            else if (logicalBefore == 4)
            {
                s_onChar = true;
            }
        }
        else
        {
            if (logicalBefore == 5)
            {
                wr<int32_t>(self + 0x20, 4);
                s_onChar = false;
            }
            else if (logicalBefore == 0)
            {
                wr<int32_t>(self + 0x20, 0);
                s_onChar = true;
            }
        }
    }

    const int32_t result = static_cast<int32_t>(GPR_U32(ctx, 2));
    if (result == 9)
        return;
    SET_GPR_S32(ctx, 2, s_onChar ? 5 : rd<int32_t>(self + 0x20));

    if (s_onChar && !activeNow && (pressed & 0x280u) != 0 && (pressed & 0x2u) == 0)
    {
        const char *who = ps2xCurrentWho(rdram);
        if (std::strcmp(who, "yumi") == 0)
            s_gridCursor = 1;
        else if (std::strncmp(who, "spike", 5) == 0)
            s_gridCursor = 2;
        else if (std::strcmp(who, "jimmy") == 0)
            s_gridCursor = 3;
        else
            s_gridCursor = 0;
        ps2xSafeLog("[charsel] open\n");
        playSound(rdram, ctx, runtime, kSoundAccept, ra); // restores ctx, so v0 is kept
        setState(rdram, ctx, runtime, kRingLeaveState, ra);
        s_picker = Picker::Leaving;
        wr<uint32_t>(pressedPtr, 0u);
        SET_GPR_S32(ctx, 2, 5);
    }
}
} // namespace

void ps2xCharSelectInstall(PS2Runtime &rt)
{
    const char *env = std::getenv("PS2X_CHARSELECT");
    if (env && std::strcmp(env, "0") == 0)
    {
        ps2xSafeLog("[charsel] not installed: PS2X_CHARSELECT=0\n");
        return;
    }

    struct Hook
    {
        uint32_t addr;
        PS2Runtime::RecompiledFunction *orig;
        PS2Runtime::RecompiledFunction hook;
    };
    const Hook hooks[] = {
        {kTextureInitAddr, &s_origTextureInit, &textureInitHook},
        {kRingCtorAddr, &s_origCtor, &ringCtorHook},
        {kRingDtorAddr, &s_origDtor, &ringDtorHook},
        {kHelpBarAddr, &s_origHelpBar, &helpBarHook},
        {kRingLightsAddr, &s_origRingLights, &ringLightsHook},
        {kRingDrawAddr, &s_origDraw, &ringDrawHook},
        {kRingInputAddr, &s_origInput, &ringInputHook},
    };

    // All or nothing: check every address before replacing any.
    for (const Hook &h : hooks)
    {
        *h.orig = rt.hasFunction(h.addr) ? rt.lookupFunction(h.addr) : nullptr;
        if (!*h.orig)
        {
            ps2xSafeLog("[charsel] not installed: function 0x%x not found\n", h.addr);
            return;
        }
    }
    for (const Hook &h : hooks)
    {
        if (!rt.replaceFunction(h.addr, h.hook))
        {
            ps2xSafeLog("[charsel] not installed: hook 0x%x failed\n", h.addr);
            return;
        }
    }
    ps2xSafeLog("[charsel] install ok\n");
}
