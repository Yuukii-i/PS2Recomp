// FEAT-SEL1: four characters in the "Who will you play?" room.
// A second pair object made by the game's own constructor holds Spike and Jimmy, and one state of ours turns the
// camera round a ring of four in place of the game's two "looking at a character" states.
// Everything here runs on the guest thread.
#include "ps2_runtime.h"
#include "ps2_runtime_macros.h"
#include "ps2_dcall.h" // g_currentExecutingFunction

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

extern void ps2xSafeLog(const char *fmt, ...);
extern bool ps2xReplacementInstalled(const std::string &folder); // player_registry.cpp
extern std::string ps2xGetVoiceSet();                            // IsoDisc.cpp
extern bool ps2xApplyWhoNow(uint8_t *rdram, const char *name);  // dev_console.cpp
extern bool ps2xUiPackActive();                                 // FEAT-SEL5: IsoDisc.cpp

namespace
{
// Hooked functions.
constexpr uint32_t kPairCtorAddr = 0x004D2744u;
constexpr uint32_t kTeardownAddr = 0x004D22D8u;
constexpr uint32_t kDrawAddr = 0x004D18C4u;
constexpr uint32_t kPlaySlot0Addr = 0x004D1724u;
constexpr uint32_t kPlaySlot1Addr = 0x004D17F4u;
constexpr uint32_t kGlideState = 0x002065E4u;
constexpr uint32_t kLookKeiState = 0x00205150u;
constexpr uint32_t kLookYumiState = 0x00205930u;
constexpr uint32_t kPickSlot0State = 0x00204604u;
constexpr uint32_t kPickSlot1State = 0x00204BB4u;
constexpr uint32_t kWaitState = 0x00206110u;
constexpr uint32_t kFadeState = 0x0020427Cu;
constexpr uint32_t kSetupCtorRa = 0x004D2274u; // the room setup's call of the pair constructor

// Called functions.
constexpr uint32_t kAllocAddr = 0x0041B800u;
constexpr uint32_t kFreeAddr = 0x0041A3B0u;
constexpr uint32_t kModelDestroyAddr = 0x00275C90u;
constexpr uint32_t kSetStateAddr = 0x0038BE60u;
constexpr uint32_t kFrameFactorAddr = 0x0038FE84u;
constexpr uint32_t kPadAddr = 0x0038AA78u;
constexpr uint32_t kSoundAddr = 0x00362178u;
constexpr uint32_t kLookAtAddr = 0x002540E4u;
constexpr uint32_t kViewAngleAddr = 0x00254094u;
constexpr uint32_t kHelpDrawAddr = 0x004D144Cu;
constexpr uint32_t kGroupDrawAddr = 0x0038D9CCu;
constexpr uint32_t kSlotValueAddr = 0x0038F5D4u;
constexpr uint32_t kSlotShowAddr = 0x0038DAC8u;
constexpr uint32_t kKeiCardAddr = 0x004D14FCu;
constexpr uint32_t kYumiCardAddr = 0x004D1610u;
// FEAT-SEL2: what the setup uses to build a card or the title panel.
constexpr uint32_t kLayoutMgrAddr = 0x004D259Cu;
constexpr uint32_t kFindLayoutAddr = 0x0038FCC4u;
constexpr uint32_t kGroupInitAddr = 0x0038D2DCu;
constexpr uint32_t kGroupSetupAddr = 0x0038D610u;
constexpr uint32_t kGroupOrderAddr = 0x0038DA5Cu;
constexpr uint32_t kGroupShowAddr = 0x0038D280u;
constexpr uint32_t kGroupDestroyAddr = 0x0038D4FCu;
constexpr uint32_t kFindSlotAddr = 0x0038E4BCu;
constexpr uint32_t kMenuDirName = 0x006DE510u;
constexpr uint32_t kMenuFindArg = 0x006DE530u;
constexpr uint32_t kDotsName = 0x006DE538u;
constexpr uint32_t kQuestionName = 0x006DE540u;
constexpr uint32_t kStampName = 0x006DE560u;
constexpr uint32_t kCardStartAddr = 0x006DE5F4u;
constexpr uint32_t kCardInsetAddr = 0x006DE5F8u;
constexpr uint32_t kGroupBytes = 0x1Cu;
constexpr uint32_t kCardBytes = 0x1Cu;
constexpr uint32_t kPanelBytes = 0x14u;
constexpr uint32_t kNameBytes = 32u;
// FEAT-SEL3: the sound player every sound goes through, and its one caller that matters here.
constexpr uint32_t kSoundPlayAddr = 0x005B514Cu;
constexpr uint32_t kSoundPlayRa = 0x0035B16Cu;
constexpr const char *kLayoutNames[] = {"select_title2", "select_s_spec", "select_j_spec"};
// FEAT-SEL5: the pause menu's "which voice?" window.
constexpr const char *kVoiceLayoutName = "cs_voice";
constexpr uint32_t kVoiceDirName = 0x006F3938u;
constexpr uint32_t kVoiceFindArg = 0x006F3940u;
constexpr uint32_t kPageStepAddr = 0x006F629Cu;
constexpr uint32_t kSoundCancel = 0x006F1B60u;
constexpr uint32_t kPartBytes = 0xB8u;
constexpr uint32_t kSlotBytes = 0x18u;
constexpr uint32_t kSpriteBytes = 0x84u;
constexpr uint32_t kPageKeyBytes = 11u * 12u; // page tracks: 11 * {time, x, y}
constexpr uint8_t kSpriteDrawFlag = 0x08u;
constexpr float kPageEnd = 10.0f;
constexpr float kBobWrap = 3.14f;
constexpr float kBobAmpCursor = 0.010f;
constexpr float kBobAmpOther = 0.005f;

// Guest data.
constexpr uint32_t kStateObj = 0x006477F0u;
constexpr uint32_t kStateActive = 0x006477F4u;
constexpr uint32_t kCameraPtr = 0x006477F8u;
constexpr uint32_t kPairPtr = 0x006477FCu;
constexpr uint32_t kCounterPanelPtr = 0x00647800u;
constexpr uint32_t kKeiCardPtr = 0x00647804u;
constexpr uint32_t kYumiCardPtr = 0x00647808u;
constexpr uint32_t kHelpPtr = 0x0064780Cu;
constexpr uint32_t kViewPtr = 0x0064943Cu;
constexpr uint32_t kMainCharAddr = 0x00649910u;
constexpr uint32_t kPadObj = 0x00699D38u;
constexpr uint32_t kSoundOk = 0x006DE290u;
constexpr uint32_t kSoundCursor = 0x006DE2B0u;
constexpr uint32_t kEndVoiceAddr = 0x0073B245u;
constexpr uint32_t kPickCounter0 = 0x0073B25Cu;
constexpr uint32_t kPickCounter1 = 0x0073B26Cu;
constexpr uint32_t kGlideTime = 0x0073B368u;
constexpr uint32_t kGlideEnd = 0x0073B390u;
constexpr uint32_t kGlideTarget = 0x0073B3A0u;
constexpr uint32_t kBoyNames[] = {0x006DE400u, 0x006DE420u, 0x006DE440u, 0x006DE660u, 0x006DE680u, 0x006DE6E0u};
constexpr uint32_t kGirlNames[] = {0x006DE460u, 0x006DE480u, 0x006DE4A0u, 0x006DE6A0u, 0x006DE6C0u, 0x006DE6F8u};

constexpr uint32_t kPairBytes = 0x50u;
constexpr uint32_t kCameraBytes = 0x28u;

// Slot in its pair = value & 1; Spike and Jimmy are in pair 2.
enum Who : int
{
    kKei,
    kYumi,
    kSpike,
    kJimmy,
    kWhoCount
};
constexpr const char *kNames[kWhoCount] = {"kei", "yumi", "spike", "jimmy"};
constexpr Who kRightOrder[kWhoCount] = {kKei, kSpike, kJimmy, kYumi};

struct Place
{
    float x, z;
};
constexpr Place kPlaces[kWhoCount] = {{-44.57f, 4.86f}, {-42.07f, 27.9f}, {-19.58f, -4.72f}, {-18.40f, 23.64f}};
constexpr Place kRingCentre = {-29.97f, 11.93f};
constexpr float kPi = 3.14159265f;

struct CamConfig
{
    float distance = 21.0f, height = 12.0f, aim = 12.0f, side = 14.0f, viewAngle = 60.0f;
};

// The camera the way the game keeps it: position, heading, and target height one unit ahead.
struct View
{
    float x = 0.0f, y = 0.0f, z = 0.0f, yaw = 0.0f, rise = 0.0f;
};

// The view of all four that the opening ends on.
struct Overview
{
    float x = 14.0f, y = 12.0f, z = -2.0f, yawDegrees = -73.7f, rise = 0.0f;
};
constexpr float kOverviewTargetAhead = 30.0f;

PS2Runtime::RecompiledFunction s_origCtor = nullptr;
PS2Runtime::RecompiledFunction s_origTeardown = nullptr;
PS2Runtime::RecompiledFunction s_origDraw = nullptr;
PS2Runtime::RecompiledFunction s_origPlay0 = nullptr;
PS2Runtime::RecompiledFunction s_origPlay1 = nullptr;
PS2Runtime::RecompiledFunction s_origGlide = nullptr;
PS2Runtime::RecompiledFunction s_origLookKei = nullptr;
PS2Runtime::RecompiledFunction s_origLookYumi = nullptr;
PS2Runtime::RecompiledFunction s_origPick0 = nullptr;
PS2Runtime::RecompiledFunction s_origPick1 = nullptr;
PS2Runtime::RecompiledFunction s_origSoundPlay = nullptr; // FEAT-SEL3: stays null if the hook is not in

// Guest thread only.
CamConfig s_cam;
Overview s_all;
uint32_t s_gamePair = 0u;
uint32_t s_pair2 = 0u; // non-zero = the room is ours
// FEAT-SEL2: our title panel and cards; all four are set together or none.
uint32_t s_panel = 0u, s_cardSpike = 0u, s_cardJimmy = 0u, s_layoutNames = 0u;
// FEAT-SEL2: the game's panel and Kei's card while ours stay in their places after a final pick (0 = not swapped).
uint32_t s_leftPanel = 0u, s_leftCard = 0u;

// FEAT-SEL5: the voice window.
struct VoiceWindow
{
    uint32_t group = 0u; // 0 = not available
    bool open = false;
    int cursor = 0;      // 0 PS1, 1 Ape Escape 2
    int chosen = -1;     // the voice confirmed last in this room
    float frame = 0.0f;  // page counter, 0..10
    float bounce[2] = {}, phase[2] = {}, amp[2] = {};
};
VoiceWindow s_voice;
int s_letterDepth = 0;
int s_current = kKei;
int s_picked = -1;
bool s_applied = false;
View s_from, s_to;
float s_turnT = 0.0f, s_turnV = 0.0f;
bool s_turnPast = false;
bool s_turnSoft = false; // the long turn from the view of all four
bool s_glideSaved = false;
uint8_t s_glideEnd[16], s_glideTarget[16];

// ---- guest memory ----

uint8_t *guestPtr(uint8_t *rdram, uint32_t addr, uint32_t len)
{
    const uint32_t p = addr & 0x1FFFFFFFu;
    if (p == 0u || len > PS2_RAM_SIZE || p > PS2_RAM_SIZE - len)
        return nullptr;
    return rdram + p;
}

template <typename T>
T rd(uint8_t *rdram, uint32_t addr)
{
    T v{};
    if (const uint8_t *p = guestPtr(rdram, addr, sizeof(T)))
        std::memcpy(&v, p, sizeof(T));
    return v;
}

template <typename T>
void wr(uint8_t *rdram, uint32_t addr, T v)
{
    if (uint8_t *p = guestPtr(rdram, addr, sizeof(T)))
        std::memcpy(p, &v, sizeof(T));
}

// ---- guest calls ----

// Call a guest function and run until it comes back to ra (same guards as char_select).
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
    float f12 = 0.0f;
};

// Extra guest call from inside a hook: scratch stack below sp, the context is restored afterwards.
// `vectors`, when given, are passed in a1..a3 as 128-bit values.
bool callFn(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, PS2Runtime::RecompiledFunction fn,
            uint32_t addr, const GuestArgs &args, uint32_t ra, uint32_t *v0 = nullptr, float *f0 = nullptr,
            const __m128i *vectors = nullptr)
{
    if (!fn)
        return false;
    const R5900Context saved = *ctx;
    const uint32_t sp = (GPR_U32(ctx, 29) - 0x200u) & ~0xFu;
    SET_GPR_S32(ctx, 29, static_cast<int32_t>(sp));
    SET_GPR_S32(ctx, 4, static_cast<int32_t>(args.a0));
    SET_GPR_S32(ctx, 5, static_cast<int32_t>(args.a1));
    SET_GPR_S32(ctx, 6, static_cast<int32_t>(args.a2));
    SET_GPR_S32(ctx, 7, static_cast<int32_t>(args.a3));
    if (vectors)
    {
        SET_GPR_VEC(ctx, 5, vectors[0]);
        SET_GPR_VEC(ctx, 6, vectors[1]);
        SET_GPR_VEC(ctx, 7, vectors[2]);
    }
    SET_GPR_S32(ctx, 31, static_cast<int32_t>(ra));
    ctx->f[12] = args.f12;
    const bool returned = runGuest(rdram, ctx, runtime, fn, addr, ra);
    if (v0)
        *v0 = returned ? GPR_U32(ctx, 2) : 0u;
    if (f0)
        *f0 = returned ? ctx->f[0] : 0.0f;
    *ctx = saved;
    return returned;
}

// Through the function table, so hooks on the target run too.
bool callGuest(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr, const GuestArgs &args,
               uint32_t ra, uint32_t *v0 = nullptr, float *f0 = nullptr)
{
    if (!runtime->hasFunction(addr))
        return false;
    return callFn(rdram, ctx, runtime, runtime->lookupFunction(addr), addr, args, ra, v0, f0);
}

void call1(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr, uint32_t a0, uint32_t ra)
{
    GuestArgs args;
    args.a0 = a0;
    callGuest(rdram, ctx, runtime, addr, args, ra);
}

// ---- name letters and pair 2 ----

void setNameLetters(uint8_t *rdram, char boy, char girl)
{
    for (uint32_t addr : kBoyNames)
        wr<char>(rdram, addr + 3u, boy);
    for (uint32_t addr : kGirlNames)
        wr<char>(rdram, addr + 3u, girl);
}

bool nameLettersAsExpected(uint8_t *rdram)
{
    for (uint32_t addr : kBoyNames)
    {
        const uint8_t *p = guestPtr(rdram, addr, 4u);
        if (!p || std::memcmp(p, "pl_b", 4) != 0)
            return false;
    }
    for (uint32_t addr : kGirlNames)
    {
        const uint8_t *p = guestPtr(rdram, addr, 4u);
        if (!p || std::memcmp(p, "pl_g", 4) != 0)
            return false;
    }
    return true;
}

// While one of these lives the game's name strings are Spike's and Jimmy's.
struct Pair2Names
{
    uint8_t *rdram;
    explicit Pair2Names(uint8_t *r) : rdram(r)
    {
        if (s_letterDepth++ == 0)
            setNameLetters(rdram, 's', 'j');
    }
    ~Pair2Names()
    {
        if (--s_letterDepth == 0)
            setNameLetters(rdram, 'b', 'g');
    }
    Pair2Names(const Pair2Names &) = delete;
    Pair2Names &operator=(const Pair2Names &) = delete;
};

// The same clean-up the game's teardown does for its own pair: both models, then the block.
void destroyPair(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t pair, uint32_t ra)
{
    for (uint32_t slot = 0; slot < 2u; ++slot)
    {
        const uint32_t model = rd<uint32_t>(rdram, pair + 0x40u + 4u * slot);
        if (model != 0u)
        {
            call1(rdram, ctx, runtime, kModelDestroyAddr, model, ra);
            call1(rdram, ctx, runtime, kFreeAddr, model, ra);
        }
    }
    call1(rdram, ctx, runtime, kFreeAddr, pair, ra);
}

// ---- FEAT-SEL2: title panel and cards ----

uint32_t allocZeroed(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t bytes, uint32_t ra)
{
    GuestArgs args;
    args.a0 = bytes;
    uint32_t obj = 0u;
    callGuest(rdram, ctx, runtime, kAllocAddr, args, ra, &obj);
    uint8_t *p = guestPtr(rdram, obj, bytes);
    if (!p)
        return 0u;
    std::memset(p, 0, bytes);
    return obj;
}

// A menu group showing one layout of the room's menu file, made the way the setup makes its own.
uint32_t makeGroup(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t name, uint32_t dirName,
                   uint32_t findArg, uint32_t ra)
{
    const uint32_t group = allocZeroed(rdram, ctx, runtime, kGroupBytes, ra);
    if (group == 0u)
        return 0u;
    uint32_t mgr = 0u, layout = 0u;
    callGuest(rdram, ctx, runtime, kLayoutMgrAddr, GuestArgs{}, ra, &mgr);
    GuestArgs args;
    args.a0 = mgr;
    args.a1 = name;
    args.a2 = dirName;
    args.a3 = findArg;
    if (mgr != 0u)
        callGuest(rdram, ctx, runtime, kFindLayoutAddr, args, ra, &layout);
    if (layout == 0u)
    {
        call1(rdram, ctx, runtime, kFreeAddr, group, ra);
        return 0u;
    }
    args = GuestArgs{};
    args.a0 = group;
    args.a1 = layout;
    callGuest(rdram, ctx, runtime, kGroupInitAddr, args, ra);
    args.a1 = 0x12u;
    callGuest(rdram, ctx, runtime, kGroupSetupAddr, args, ra);
    args.a1 = 0xCu;
    callGuest(rdram, ctx, runtime, kGroupOrderAddr, args, ra);
    call1(rdram, ctx, runtime, kGroupShowAddr, group, ra);
    return group;
}

uint32_t findSlot(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t group, uint32_t name, uint32_t ra)
{
    GuestArgs args;
    args.a0 = group;
    args.a1 = name;
    uint32_t slot = 0u;
    callGuest(rdram, ctx, runtime, kFindSlotAddr, args, ra, &slot);
    return slot;
}

// A panel or card: the object with its group at +0, or 0 with nothing left allocated.
uint32_t makeObject(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t bytes, uint32_t name,
                    uint32_t ra)
{
    const uint32_t obj = allocZeroed(rdram, ctx, runtime, bytes, ra);
    if (obj == 0u)
        return 0u;
    const uint32_t group = makeGroup(rdram, ctx, runtime, name, kMenuDirName, kMenuFindArg, ra);
    if (group == 0u)
    {
        call1(rdram, ctx, runtime, kFreeAddr, obj, ra);
        return 0u;
    }
    wr<uint32_t>(rdram, obj, group);
    return obj;
}

void destroyObject(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t obj, uint32_t ra)
{
    if (obj == 0u)
        return;
    const uint32_t group = rd<uint32_t>(rdram, obj);
    if (group != 0u)
    {
        call1(rdram, ctx, runtime, kGroupDestroyAddr, group, ra);
        call1(rdram, ctx, runtime, kFreeAddr, group, ra);
    }
    call1(rdram, ctx, runtime, kFreeAddr, obj, ra);
}

void destroyCards(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t ra)
{
    destroyObject(rdram, ctx, runtime, s_panel, ra);
    destroyObject(rdram, ctx, runtime, s_cardSpike, ra);
    destroyObject(rdram, ctx, runtime, s_cardJimmy, ra);
    if (s_voice.group != 0u) // FEAT-SEL5
    {
        call1(rdram, ctx, runtime, kGroupDestroyAddr, s_voice.group, ra);
        call1(rdram, ctx, runtime, kFreeAddr, s_voice.group, ra);
        s_voice.group = 0u;
    }
    if (s_layoutNames != 0u)
        call1(rdram, ctx, runtime, kFreeAddr, s_layoutNames, ra);
    s_panel = s_cardSpike = s_cardJimmy = s_layoutNames = 0u;
}

void initCard(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t card, uint32_t ra)
{
    const uint32_t group = rd<uint32_t>(rdram, card);
    const uint32_t layout = rd<uint32_t>(rdram, group);
    wr<uint8_t>(rdram, card + 4u, 0u); // out
    wr<float>(rdram, card + 8u, rd<float>(rdram, kCardStartAddr));
    wr<float>(rdram, card + 0x10u, rd<float>(rdram, layout + 8u) - rd<float>(rdram, kCardInsetAddr));
    wr<uint32_t>(rdram, card + 0x18u, findSlot(rdram, ctx, runtime, group, kStampName, ra));
}

void buildCards(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t ra)
{
    if (!ps2xReplacementInstalled("etc/charselect/ui.pck.sz"))
    {
        ps2xSafeLog("[room] cards off: the room menu file is not replaced\n");
        return;
    }
    // The layout names have to sit in guest memory.
    s_layoutNames = allocZeroed(rdram, ctx, runtime, 3u * kNameBytes, ra);
    uint8_t *names = guestPtr(rdram, s_layoutNames, 3u * kNameBytes);
    if (!names)
    {
        s_layoutNames = 0u;
        ps2xSafeLog("[room] cards off: no memory\n");
        return;
    }
    for (uint32_t i = 0; i < 3u; ++i)
        std::memcpy(names + i * kNameBytes, kLayoutNames[i], std::strlen(kLayoutNames[i]));

    s_panel = makeObject(rdram, ctx, runtime, kPanelBytes, s_layoutNames, ra);
    if (s_panel != 0u)
        s_cardSpike = makeObject(rdram, ctx, runtime, kCardBytes, s_layoutNames + kNameBytes, ra);
    if (s_cardSpike != 0u)
        s_cardJimmy = makeObject(rdram, ctx, runtime, kCardBytes, s_layoutNames + 2u * kNameBytes, ra);
    if (s_cardJimmy == 0u)
    {
        destroyCards(rdram, ctx, runtime, ra);
        ps2xSafeLog("[room] cards off: a layout or its memory is missing\n");
        return;
    }

    const uint32_t group = rd<uint32_t>(rdram, s_panel);
    wr<uint32_t>(rdram, s_panel + 4u, findSlot(rdram, ctx, runtime, group, kDotsName, ra));
    wr<uint32_t>(rdram, s_panel + 8u, findSlot(rdram, ctx, runtime, group, kQuestionName, ra));
    initCard(rdram, ctx, runtime, s_cardSpike, ra);
    initCard(rdram, ctx, runtime, s_cardJimmy, ra);
    ps2xSafeLog("[room] cards ok\n");
}

// FEAT-SEL5: built after the cards, so it is drawn in front of them.
void buildVoiceWindow(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t ra)
{
    const char *env = std::getenv("PS2X_ROOM_VOICE");
    const char *why = nullptr;
    if (env && std::strcmp(env, "0") == 0)
        why = "PS2X_ROOM_VOICE=0";
    else if (!ps2xUiPackActive())
        why = "the menu package is not active";
    else
    {
        const uint32_t name = allocZeroed(rdram, ctx, runtime, kNameBytes, ra);
        uint8_t *p = guestPtr(rdram, name, kNameBytes);
        if (!p)
            why = "no memory";
        else
        {
            std::memcpy(p, kVoiceLayoutName, std::strlen(kVoiceLayoutName));
            s_voice.group = makeGroup(rdram, ctx, runtime, name, kVoiceDirName, kVoiceFindArg, ra);
            call1(rdram, ctx, runtime, kFreeAddr, name, ra);
            if (s_voice.group == 0u)
                why = "layout cs_voice or its memory is missing";
        }
    }
    if (why)
        ps2xSafeLog("[room] voice window off: %s\n", why);
}

void buildPair2(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t ra)
{
    if (!ps2xReplacementInstalled("etc/charselect"))
    {
        ps2xSafeLog("[room] off: room package not installed\n");
        return;
    }
    if (!nameLettersAsExpected(rdram))
    {
        ps2xSafeLog("[room] off: the model name strings are not as expected\n");
        return;
    }

    GuestArgs args;
    args.a0 = kPairBytes;
    uint32_t pair = 0u;
    callGuest(rdram, ctx, runtime, kAllocAddr, args, ra, &pair);
    uint8_t *p = guestPtr(rdram, pair, kPairBytes);
    if (!p || (pair & 0xFu) != 0u)
    {
        ps2xSafeLog("[room] off: no memory for pair 2 (0x%x)\n", pair);
        return;
    }
    std::memset(p, 0, kPairBytes); // the constructor leaves a missing model's pointer unwritten

    bool returned = false;
    {
        Pair2Names names(rdram);
        args.a0 = pair;
        returned = callFn(rdram, ctx, runtime, s_origCtor, kPairCtorAddr, args, ra);
    }
    const uint32_t model0 = rd<uint32_t>(rdram, pair + 0x40u);
    const uint32_t model1 = rd<uint32_t>(rdram, pair + 0x44u);
    ps2xSafeLog("[room] pair 2 at 0x%x, models 0x%x 0x%x\n", pair, model0, model1);
    if (!returned || model0 == 0u || model1 == 0u)
    {
        destroyPair(rdram, ctx, runtime, pair, ra);
        ps2xSafeLog("[room] off: pair 2 is incomplete\n");
        return;
    }
    s_pair2 = pair;
    ps2xSafeLog("[room] setup ok\n");
    buildCards(rdram, ctx, runtime, ra); // FEAT-SEL2
    buildVoiceWindow(rdram, ctx, runtime, ra); // FEAT-SEL5
}

void forgetRoom()
{
    s_gamePair = 0u;
    s_pair2 = 0u;
    s_panel = s_cardSpike = s_cardJimmy = s_layoutNames = 0u; // FEAT-SEL2
    s_leftPanel = s_leftCard = 0u;                             // the setup has written fresh pointers by now
    s_voice = VoiceWindow{};                                   // FEAT-SEL5
    s_current = kKei;
    s_picked = -1;
    s_applied = false;
}

bool roomActive(uint8_t *rdram)
{
    return s_pair2 != 0u && rd<uint32_t>(rdram, kPairPtr) == s_gamePair;
}

// ---- lifetime, drawing, animations ----

void pairCtorHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ra = GPR_U32(ctx, 31);
    const uint32_t pair = GPR_U32(ctx, 4);
    if (ctx->pc != kPairCtorAddr || ra != kSetupCtorRa || pair == 0u)
    {
        s_origCtor(rdram, ctx, runtime);
        return;
    }
    forgetRoom(); // older pointers are forgotten, not freed
    if (!runGuest(rdram, ctx, runtime, s_origCtor, kPairCtorAddr, ra))
        return;
    s_gamePair = pair;
    buildPair2(rdram, ctx, runtime, ra);
}

// The fade out draws the title and Kei's card itself and runs unhooked (driving it from a hook hangs its waits), so
// after a final pick of Spike or Jimmy ours stay in the game's places until the teardown.
void leaveOurPanelAndCard(uint8_t *rdram, int who)
{
    const uint32_t panel = rd<uint32_t>(rdram, kCounterPanelPtr);
    const uint32_t card = rd<uint32_t>(rdram, kKeiCardPtr);
    if (s_panel == 0u || panel == 0u || card == 0u)
        return;
    s_leftPanel = panel;
    s_leftCard = card;
    wr<uint8_t>(rdram, s_panel + 0x10u, rd<uint8_t>(rdram, panel + 0x10u));
    wr<uint32_t>(rdram, s_panel + 0xCu, who == kSpike ? 1u : 2u);
    wr<uint32_t>(rdram, kCounterPanelPtr, s_panel);
    wr<uint32_t>(rdram, kKeiCardPtr, who == kSpike ? s_cardSpike : s_cardJimmy);
}

// Gives the game its own pointers back, so its teardown frees its own objects.
void takeBackPanelAndCard(uint8_t *rdram)
{
    if (s_leftPanel == 0u)
        return;
    wr<uint32_t>(rdram, kCounterPanelPtr, s_leftPanel);
    wr<uint32_t>(rdram, kKeiCardPtr, s_leftCard);
    s_leftPanel = s_leftCard = 0u;
}

void teardownHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (ctx->pc == kTeardownAddr)
    {
        takeBackPanelAndCard(rdram); // FEAT-SEL2
        destroyCards(rdram, ctx, runtime, GPR_U32(ctx, 31));
        if (s_pair2 != 0u)
            destroyPair(rdram, ctx, runtime, s_pair2, GPR_U32(ctx, 31));
        if (s_glideSaved)
        {
            // The glide's vectors are filled once only, so put them back.
            if (uint8_t *p = guestPtr(rdram, kGlideEnd, 16u))
                std::memcpy(p, s_glideEnd, 16u);
            if (uint8_t *p = guestPtr(rdram, kGlideTarget, 16u))
                std::memcpy(p, s_glideTarget, 16u);
            s_glideSaved = false;
        }
        forgetRoom();
    }
    s_origTeardown(rdram, ctx, runtime);
}

// Puts all four in their places, facing the camera.
void placeCharacters(uint8_t *rdram)
{
    const uint32_t cam = rd<uint32_t>(rdram, kCameraPtr);
    if (!guestPtr(rdram, cam, kCameraBytes))
        return;
    const float camX = rd<float>(rdram, cam);
    const float camZ = rd<float>(rdram, cam + 8u);
    for (int who = 0; who < kWhoCount; ++who)
    {
        const uint32_t pair = who >= kSpike ? s_pair2 : s_gamePair;
        const uint32_t slot = static_cast<uint32_t>(who & 1);
        const float values[4] = {kPlaces[who].x, 0.0f, kPlaces[who].z, 0.0f};
        uint8_t *p = guestPtr(rdram, pair + 0x10u * slot, sizeof(values));
        if (!p)
            continue;
        std::memcpy(p, values, sizeof(values));
        wr<float>(rdram, pair + 0x24u + 0x10u * slot, std::atan2(camX - kPlaces[who].x, camZ - kPlaces[who].z));
        // The game's glide also copies the position into the model; do the same for the new places.
        const uint32_t model = rd<uint32_t>(rdram, pair + 0x40u + 4u * slot);
        uint8_t *m = model != 0u ? guestPtr(rdram, model + 0x40u, sizeof(values)) : nullptr;
        if (m)
            std::memcpy(m, values, sizeof(values));
    }
}

void drawHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t a0 = GPR_U32(ctx, 4);
    if (ctx->pc != kDrawAddr || s_pair2 == 0u || (a0 != s_gamePair && a0 != s_pair2))
    {
        s_origDraw(rdram, ctx, runtime);
        return;
    }
    const uint32_t ra = GPR_U32(ctx, 31);
    placeCharacters(rdram);

    // The game's pair first, then the context is rewound and pair 2 is the call that returns to the caller.
    const R5900Context saved = *ctx;
    SET_GPR_S32(ctx, 4, static_cast<int32_t>(s_gamePair));
    if (!runGuest(rdram, ctx, runtime, s_origDraw, kDrawAddr, ra))
        return;
    *ctx = saved;
    SET_GPR_S32(ctx, 4, static_cast<int32_t>(s_pair2));
    Pair2Names names(rdram);
    runGuest(rdram, ctx, runtime, s_origDraw, kDrawAddr, ra);
}

void playOnPair(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, PS2Runtime::RecompiledFunction orig,
                uint32_t entry)
{
    if (ctx->pc != entry || s_pair2 == 0u || GPR_U32(ctx, 4) != s_pair2)
    {
        orig(rdram, ctx, runtime);
        return;
    }
    Pair2Names names(rdram);
    runGuest(rdram, ctx, runtime, orig, entry, GPR_U32(ctx, 31));
}

void play0Hook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    playOnPair(rdram, ctx, runtime, s_origPlay0, kPlaySlot0Addr);
}

void play1Hook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    playOnPair(rdram, ctx, runtime, s_origPlay1, kPlaySlot1Addr);
}

// ---- camera ----

View viewOf(int who)
{
    const Place &k = kPlaces[who];
    const float dx = k.x - kRingCentre.x;
    const float dz = k.z - kRingCentre.z;
    const float ring = std::sqrt(dx * dx + dz * dz);
    const float ux = dx / ring;
    const float uz = dz / ring;

    View v;
    // On the line from the centre to the character, on the centre's side of them.
    v.x = k.x - ux * s_cam.distance;
    v.y = s_cam.height;
    v.z = k.z - uz * s_cam.distance;
    // A larger heading is further left on screen: looking right of the character puts them left of the middle.
    const float side = s_cam.side * kPi / 180.0f;
    v.yaw = std::atan2(ux, uz) + (who == kYumi ? side : -side);
    v.rise = (s_cam.aim - s_cam.height) / s_cam.distance;
    return v;
}

View readCamera(uint8_t *rdram, uint32_t cam)
{
    View v;
    v.x = rd<float>(rdram, cam);
    v.y = rd<float>(rdram, cam + 4u);
    v.z = rd<float>(rdram, cam + 8u);
    v.yaw = rd<float>(rdram, cam + 0x20u);
    v.rise = rd<float>(rdram, cam + 0x24u);
    return v;
}

void writeCamera(uint8_t *rdram, uint32_t cam, const View &v)
{
    wr<float>(rdram, cam, v.x);
    wr<float>(rdram, cam + 4u, v.y);
    wr<float>(rdram, cam + 8u, v.z);
    // The target is one unit ahead, as the game's own states write it, so they keep this view.
    wr<float>(rdram, cam + 0x10u, v.x + std::sin(v.yaw));
    wr<float>(rdram, cam + 0x14u, v.y + v.rise);
    wr<float>(rdram, cam + 0x18u, v.z + std::cos(v.yaw));
    wr<float>(rdram, cam + 0x20u, v.yaw);
    wr<float>(rdram, cam + 0x24u, v.rise);
}

void applyCamera(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t cam, uint32_t ra)
{
    const uint32_t obj = rd<uint32_t>(rdram, kViewPtr);
    const uint8_t *p = guestPtr(rdram, cam, kCameraBytes);
    if (obj == 0u || !p || !runtime->hasFunction(kLookAtAddr))
        return;
    __m128i vectors[3];
    vectors[0] = _mm_loadu_si128(reinterpret_cast<const __m128i *>(p));
    vectors[1] = _mm_loadu_si128(reinterpret_cast<const __m128i *>(p + 0x10));
    vectors[2] = _mm_castps_si128(_mm_set_ps(0.0f, 0.0f, -1.0f, 0.0f)); // up = (0,-1,0)
    GuestArgs args;
    args.a0 = obj;
    callFn(rdram, ctx, runtime, runtime->lookupFunction(kLookAtAddr), kLookAtAddr, args, ra, nullptr, nullptr,
           vectors);
    args.f12 = s_cam.viewAngle;
    callGuest(rdram, ctx, runtime, kViewAngleAddr, args, ra);
}

void startTurn(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t cam, uint32_t ra, bool soft)
{
    float factor = 0.0f;
    callGuest(rdram, ctx, runtime, kFrameFactorAddr, GuestArgs{}, ra, nullptr, &factor);
    s_from = readCamera(rdram, cam);
    s_to = viewOf(s_current);
    s_turnT = 0.0f;
    s_turnSoft = soft;
    s_turnV = (soft ? 0.045f : 0.08f) * (factor > 0.0f ? factor : 1.0f);
    s_turnPast = false;
    ps2xSafeLog("[room] view %s\n", kNames[s_current]);
}

// ---- glide ----

void glideHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (ctx->pc != kGlideState || !roomActive(rdram))
    {
        s_origGlide(rdram, ctx, runtime);
        return;
    }
    const bool first = rd<uint8_t>(rdram, kStateActive) == 0u;
    if (!runGuest(rdram, ctx, runtime, s_origGlide, kGlideState, GPR_U32(ctx, 31)))
        return;

    const float yaw = s_all.yawDegrees * kPi / 180.0f;
    if (first)
    {
        // The first run has filled the vectors; from the next frame the glide ends on the view of all four.
        uint8_t *end = guestPtr(rdram, kGlideEnd, 16u);
        uint8_t *target = guestPtr(rdram, kGlideTarget, 16u);
        if (end && target)
        {
            if (!s_glideSaved)
            {
                std::memcpy(s_glideEnd, end, 16u);
                std::memcpy(s_glideTarget, target, 16u);
                s_glideSaved = true;
            }
            wr<float>(rdram, kGlideEnd, s_all.x);
            wr<float>(rdram, kGlideEnd + 4u, s_all.y);
            wr<float>(rdram, kGlideEnd + 8u, s_all.z);
            wr<float>(rdram, kGlideTarget, s_all.x + kOverviewTargetAhead * std::sin(yaw));
            wr<float>(rdram, kGlideTarget + 4u, s_all.y + kOverviewTargetAhead * s_all.rise);
            wr<float>(rdram, kGlideTarget + 8u, s_all.z + kOverviewTargetAhead * std::cos(yaw));
        }
        s_picked = -1;
    }
    // The game's states take the pitch from the camera's height field; bring it in with the glide.
    const uint32_t cam = rd<uint32_t>(rdram, kCameraPtr);
    const bool done = rd<uint32_t>(rdram, kStateObj) == kWaitState;
    const float t = done ? 1.0f : std::clamp(rd<float>(rdram, kGlideTime), 0.0f, 1.0f);
    if (guestPtr(rdram, cam, kCameraBytes))
        wr<float>(rdram, cam + 0x24u, s_all.rise * t);
}

// ---- looking round ----

void playAnim(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, int who, uint32_t mode, uint32_t ra)
{
    GuestArgs args;
    args.a0 = who >= kSpike ? s_pair2 : s_gamePair;
    args.a1 = mode;
    callGuest(rdram, ctx, runtime, (who & 1) ? kPlaySlot1Addr : kPlaySlot0Addr, args, ra);
}

void setCards(uint8_t *rdram, int who)
{
    const uint32_t kei = rd<uint32_t>(rdram, kKeiCardPtr);
    const uint32_t yumi = rd<uint32_t>(rdram, kYumiCardPtr);
    if (kei != 0u)
        wr<uint8_t>(rdram, kei + 4u, who == kKei ? 1u : 0u);
    if (yumi != 0u)
        wr<uint8_t>(rdram, yumi + 4u, who == kYumi ? 1u : 0u);
    if (s_panel != 0u) // FEAT-SEL2
    {
        wr<uint8_t>(rdram, s_cardSpike + 4u, who == kSpike ? 1u : 0u);
        wr<uint8_t>(rdram, s_cardJimmy + 4u, who == kJimmy ? 1u : 0u);
    }
    const uint32_t panel = rd<uint32_t>(rdram, kCounterPanelPtr);
    if (panel != 0u)
        wr<uint32_t>(rdram, panel + 0xCu, who == kKei ? 1u : who == kYumi ? 2u : 0u);
}

// The panels every state of the room draws each frame, in the game's order.
void drawPanels(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t ra)
{
    call1(rdram, ctx, runtime, kHelpDrawAddr, rd<uint32_t>(rdram, kHelpPtr), ra);

    uint32_t panel = rd<uint32_t>(rdram, kCounterPanelPtr);
    if (panel != 0u && s_panel != 0u && s_current >= kSpike) // FEAT-SEL2: our title in place of the game's
    {
        wr<uint8_t>(rdram, s_panel + 0x10u, rd<uint8_t>(rdram, panel + 0x10u));
        wr<uint32_t>(rdram, s_panel + 0xCu, s_current == kSpike ? 1u : 2u);
        panel = s_panel;
    }
    if (panel != 0u)
    {
        GuestArgs args;
        args.a0 = rd<uint32_t>(rdram, panel);
        args.a1 = 8u;
        callGuest(rdram, ctx, runtime, kGroupDrawAddr, args, ra);
        args.a1 = rd<uint32_t>(rdram, panel + 4u);
        args.f12 = static_cast<float>(rd<int32_t>(rdram, panel + 0xCu));
        callGuest(rdram, ctx, runtime, kSlotValueAddr, args, ra);
        if (rd<uint8_t>(rdram, panel + 0x10u) != 0u)
        {
            args.a1 = rd<uint32_t>(rdram, panel + 8u);
            args.a2 = 8u;
            args.f12 = 0.0f;
            callGuest(rdram, ctx, runtime, kSlotShowAddr, args, ra);
        }
    }

    call1(rdram, ctx, runtime, kKeiCardAddr, rd<uint32_t>(rdram, kKeiCardPtr), ra);
    call1(rdram, ctx, runtime, kYumiCardAddr, rd<uint32_t>(rdram, kYumiCardPtr), ra);
    if (s_panel != 0u) // FEAT-SEL2: both of ours slide like Kei's
    {
        call1(rdram, ctx, runtime, kKeiCardAddr, s_cardSpike, ra);
        call1(rdram, ctx, runtime, kKeiCardAddr, s_cardJimmy, ra);
    }
}

// ---- FEAT-SEL5: voice window ----

// Entry n of the page track at partOffset of a part; x and y are left alone when there is none.
void readPageKey(uint8_t *rdram, uint32_t layout, int part, uint32_t partOffset, int n, float &x, float &y)
{
    if (part < 0)
        return;
    const uint32_t track =
        rd<uint32_t>(rdram, layout + 0x10u + kPartBytes * static_cast<uint32_t>(part) + partOffset);
    if (!guestPtr(rdram, track, kPageKeyBytes))
        return;
    x = rd<float>(rdram, track + 12u * n + 4u);
    y = rd<float>(rdram, track + 12u * n + 8u);
}

void partName(uint8_t *rdram, uint32_t part, char (&name)[33])
{
    std::memset(name, 0, sizeof(name));
    if (const uint8_t *p = guestPtr(rdram, part, 32u))
        std::memcpy(name, p, 32u);
}

// The window's sprites, coloured and placed for this frame as the pause menu does it.
void drawVoiceWindow(uint8_t *rdram)
{
    if (!(s_voice.frame > 0.0f))
        return;
    const uint32_t layout = rd<uint32_t>(rdram, s_voice.group);
    const uint32_t slots = rd<uint32_t>(rdram, s_voice.group + 8u);
    if (!guestPtr(rdram, layout, 0x10u) || slots == 0u)
        return;
    const uint32_t count = rd<uint8_t>(rdram, layout + 4u);

    // The parts that carry the page tracks.
    int windowPart = -1, contentPart = -1, bouncePart = -1;
    char name[33];
    for (uint32_t i = 0; i < count; ++i)
    {
        partName(rdram, layout + 0x10u + kPartBytes * i, name);
        if (std::strcmp(name, "win00") == 0)
            windowPart = static_cast<int>(i);
        else if (std::strcmp(name, "title") == 0 || std::strcmp(name, "voice") == 0)
            contentPart = static_cast<int>(i);
        else if (std::strcmp(name, "face0") == 0 || std::strcmp(name, "word0") == 0)
            bouncePart = static_cast<int>(i);
    }

    const int n = std::clamp(static_cast<int>(s_voice.frame), 0, 10);
    float windowX = 0.0f, windowY = 0.0f, contentX = 0.0f, contentY = 0.0f;
    readPageKey(rdram, layout, windowPart, 0x98u, n, windowX, windowY);
    readPageKey(rdram, layout, contentPart, 0x98u, n, contentX, contentY);

    for (uint32_t i = 0; i < count; ++i)
    {
        const uint32_t part = layout + 0x10u + kPartBytes * i;
        const uint32_t slot = slots + kSlotBytes * i;
        const uint32_t sprite = rd<uint32_t>(rdram, slot);
        uint8_t *sp = guestPtr(rdram, sprite, kSpriteBytes);
        if (!guestPtr(rdram, part, kPartBytes) || !guestPtr(rdram, slot, kSlotBytes) || !sp)
            continue;
        partName(rdram, part, name);

        const bool hasCell = std::strlen(name) > 4 && name[4] >= '0' && name[4] <= '9';
        const int cell = hasCell ? name[4] - '0' : -1;
        const bool onCursor = cell == s_voice.cursor;
        const bool back = std::strcmp(name, "back") == 0;
        float r = 1.0f, g = 1.0f, b = 1.0f, a = 1.0f;
        if (back)
            r = 0.11f, g = 0.115f, b = 0.455f;
        else if (hasCell && std::strncmp(name, "fill", 4) == 0)
        {
            if (onCursor)
                r = 0.23f, g = 0.27f, b = 0.75f, a = 0.9f;
            else
                r = 0.11f, g = 0.11f, b = 0.4f, a = 0.8f;
        }
        else if (hasCell && std::strncmp(name, "edge", 4) == 0)
        {
            if (onCursor)
                r = 1.0f, g = 0.84f, b = 0.08f;
            else
                a = 0.0f; // hidden: nothing is "in use" here
        }

        const bool windowSide = back || std::strncmp(name, "win", 3) == 0;
        float x = rd<float>(rdram, part + 0x60u) + (windowSide ? windowX : contentX);
        float y = rd<float>(rdram, part + 0x64u) + (windowSide ? windowY : contentY);
        const bool isName = std::strncmp(name, "name", 4) == 0;
        if (hasCell && cell < 2 &&
            (isName || std::strncmp(name, "face", 4) == 0 || std::strncmp(name, "word", 4) == 0))
        {
            y -= s_voice.amp[cell] * std::fabs(std::sin(s_voice.phase[cell] + (isName ? 0.5f : 0.0f)));
            float scaleX = 1.0f, scaleY = 1.0f;
            const int step = std::clamp(static_cast<int>(s_voice.bounce[cell]), 0, 10);
            readPageKey(rdram, layout, bouncePart, 0xA4u, step, scaleX, scaleY);
            wr<float>(rdram, sprite + 0x38u, scaleX);
            wr<float>(rdram, sprite + 0x3Cu, scaleY);
        }
        wr<float>(rdram, sprite + 0x10u, x);
        wr<float>(rdram, sprite + 0x14u, y);

        const uint8_t colour[4] = {static_cast<uint8_t>(r * 127.0f), static_cast<uint8_t>(g * 127.0f),
                                   static_cast<uint8_t>(b * 127.0f), static_cast<uint8_t>(a * 128.0f)};
        uint32_t word = 0u;
        std::memcpy(&word, colour, sizeof(word));
        for (uint32_t c = 0; c < 4u; ++c)
        {
            wr<uint8_t>(rdram, slot + 4u + c, colour[c]);
            wr<uint32_t>(rdram, sprite + 0x74u + 4u * c, word);
        }
        wr<uint8_t>(rdram, slot + 0x14u, 1u);
        if (a > 0.0f)
            sp[4] |= kSpriteDrawFlag;
    }
}

void stepCounter(float &value, bool up, float step)
{
    value = up ? std::min(value + step, kPageEnd) : std::max(value - step, 0.0f);
}

// One frame of the window: slide, bounce, bob and draw. Nothing to do while it is closed.
void updateVoiceWindow(uint8_t *rdram)
{
    if (s_voice.group == 0u || (!s_voice.open && !(s_voice.frame > 0.0f)))
        return;
    float step = rd<float>(rdram, kPageStepAddr);
    if (!(step >= 0.05f && step <= 2.0f))
        step = 0.5f;
    stepCounter(s_voice.frame, s_voice.open, step);
    for (int i = 0; i < 2; ++i)
    {
        const bool onCursor = i == s_voice.cursor;
        stepCounter(s_voice.bounce[i], onCursor && s_voice.frame >= kPageEnd, step);
        if (s_voice.phase[i] >= kBobWrap)
            s_voice.phase[i] -= kBobWrap;
        else
            s_voice.phase[i] += onCursor ? 0.07f : 0.025f;
        const float target = onCursor ? kBobAmpCursor : kBobAmpOther;
        s_voice.amp[i] += std::clamp(target - s_voice.amp[i], -0.0005f, 0.0005f);
    }
    drawVoiceWindow(rdram);
}

void openVoiceWindow(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t ra)
{
    call1(rdram, ctx, runtime, kSoundAddr, kSoundOk, ra);
    s_voice.cursor = s_voice.chosen >= 0 ? s_voice.chosen : ps2xGetVoiceSet() == "spike_ae2" ? 1 : 0;
    s_voice.open = true;
    for (int i = 0; i < 2; ++i)
    {
        s_voice.bounce[i] = 0.0f;
        s_voice.phase[i] = 0.8f * static_cast<float>(i);
        s_voice.amp[i] = kBobAmpOther;
    }
    ps2xSafeLog("[room] voice window open\n");
}

void pickCurrent(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t ra)
{
    call1(rdram, ctx, runtime, kSoundAddr, kSoundOk, ra);
    s_picked = s_current;
    GuestArgs args;
    args.a0 = kStateObj;
    args.a1 = (s_current & 1) ? kPickSlot1State : kPickSlot0State;
    callGuest(rdram, ctx, runtime, kSetStateAddr, args, ra);
    ps2xSafeLog("[room] chose %s\n", kNames[s_current]);
}

void voiceWindowInput(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t code, uint32_t ra)
{
    if (code == 5u)
    {
        s_voice.chosen = s_voice.cursor;
        s_voice.open = false;
        ps2xSafeLog("[room] voice '%s'\n", s_voice.chosen == 1 ? "spike_ae2" : "spike");
        pickCurrent(rdram, ctx, runtime, ra);
    }
    else if (code == 6u)
    {
        s_voice.open = false;
        call1(rdram, ctx, runtime, kSoundAddr, kSoundCancel, ra);
        ps2xSafeLog("[room] voice window cancel\n");
    }
    else if (code == 1u || code == 2u)
    {
        const int cursor = code == 1u ? 0 : 1;
        if (cursor != s_voice.cursor)
        {
            s_voice.cursor = cursor;
            call1(rdram, ctx, runtime, kSoundAddr, kSoundCursor, ra);
        }
    }
}

// One frame of our state. Every guest call in here restores the context.
void lookState(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t cam, uint32_t ra)
{
    if (rd<uint8_t>(rdram, kStateActive) == 0u)
    {
        wr<uint8_t>(rdram, kStateActive, 1u);
        // Back from a cancelled pick: stay. From the waiting state: Kei.
        const bool fromWaiting = s_picked < 0;
        s_current = s_picked >= 0 ? s_picked : static_cast<int>(kKei);
        s_picked = -1;
        s_voice.open = false; // FEAT-SEL5
        s_voice.frame = 0.0f;
        for (int who = 0; who < kWhoCount; ++who)
            playAnim(rdram, ctx, runtime, who, who == s_current ? 1u : 0u, ra);
        setCards(rdram, s_current);
        startTurn(rdram, ctx, runtime, cam, ra, fromWaiting);
    }

    drawPanels(rdram, ctx, runtime, ra);
    updateVoiceWindow(rdram); // FEAT-SEL5

    const float t = s_turnT;
    View v;
    v.x = s_from.x + (s_to.x - s_from.x) * t;
    v.y = s_from.y + (s_to.y - s_from.y) * t;
    v.z = s_from.z + (s_to.z - s_from.z) * t;
    v.yaw = s_from.yaw + std::remainder(s_to.yaw - s_from.yaw, 2.0f * kPi) * t; // the short way round
    v.rise = s_from.rise + (s_to.rise - s_from.rise) * t;
    writeCamera(rdram, cam, v);

    if (s_turnT >= 1.0f)
    {
        s_turnPast = true;
        s_turnT -= s_turnV;
    }
    else
    {
        s_turnT += s_turnV;
    }
    s_turnV *= s_turnT >= 0.8f ? (s_turnSoft ? 0.935f : 0.74f) : 0.98f;
    if (s_turnPast)
        s_turnV *= 0.86f;

    applyCamera(rdram, ctx, runtime, cam, ra);
    call1(rdram, ctx, runtime, kDrawAddr, s_gamePair, ra);

    GuestArgs args;
    args.a0 = kPadObj;
    uint32_t code = 0u;
    callGuest(rdram, ctx, runtime, kPadAddr, args, ra, &code);
    // FEAT-SEL5: while the window is open or sliding, no button reaches the room.
    if (s_voice.open || s_voice.frame > 0.0f)
    {
        if (s_voice.open && s_voice.frame >= kPageEnd)
            voiceWindowInput(rdram, ctx, runtime, code, ra);
        return;
    }

    // A turn that has stopped just short still takes buttons.
    if (s_turnT < 0.99f && s_turnV >= 0.001f)
        return;

    if (code == 5u)
    {
        if (s_current == kSpike && s_voice.group != 0u) // FEAT-SEL5
            openVoiceWindow(rdram, ctx, runtime, ra);
        else
            pickCurrent(rdram, ctx, runtime, ra);
    }
    else if (code == 3u || code == 4u)
    {
        int index = 0;
        while (index < kWhoCount - 1 && kRightOrder[index] != s_current)
            ++index;
        const int old = s_current;
        s_current = kRightOrder[(index + (code == 4u ? 1 : kWhoCount - 1)) % kWhoCount];
        playAnim(rdram, ctx, runtime, old, 0u, ra);
        playAnim(rdram, ctx, runtime, s_current, 1u, ra);
        call1(rdram, ctx, runtime, kSoundAddr, kSoundCursor, ra);
        setCards(rdram, s_current);
        startTurn(rdram, ctx, runtime, cam, ra, false);
    }
}

void lookHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, PS2Runtime::RecompiledFunction orig,
              uint32_t entry)
{
    const uint32_t cam = rd<uint32_t>(rdram, kCameraPtr);
    if (ctx->pc != entry || !roomActive(rdram) || !guestPtr(rdram, cam, kCameraBytes))
    {
        orig(rdram, ctx, runtime);
        return;
    }
    const uint32_t ra = GPR_U32(ctx, 31);
    lookState(rdram, ctx, runtime, cam, ra);
    ctx->pc = ra;
}

void lookKeiHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    lookHook(rdram, ctx, runtime, s_origLookKei, kLookKeiState);
}

void lookYumiHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    lookHook(rdram, ctx, runtime, s_origLookYumi, kLookYumiState);
}

// ---- picked ----

// While one of these lives the game's states work on Spike's or Jimmy's things: pair 2 when asked for, and
// (FEAT-SEL2) our title panel as the game's and his card as Kei's. `who` below kSpike changes nothing.
struct SecondPairSwap
{
    uint8_t *rdram;
    bool pair;
    uint32_t gamePanel = 0u, gameCard = 0u; // non-zero = swapped
    SecondPairSwap(uint8_t *r, int who) : rdram(r), pair(who >= kSpike)
    {
        if (pair)
            wr<uint32_t>(rdram, kPairPtr, s_pair2);
        if (who < kSpike || s_panel == 0u)
            return;
        const uint32_t panel = rd<uint32_t>(rdram, kCounterPanelPtr);
        const uint32_t card = rd<uint32_t>(rdram, kKeiCardPtr);
        if (panel == 0u || card == 0u)
            return;
        gamePanel = panel;
        gameCard = card;
        wr<uint8_t>(rdram, s_panel + 0x10u, rd<uint8_t>(rdram, gamePanel + 0x10u));
        wr<uint32_t>(rdram, s_panel + 0xCu, who == kSpike ? 1u : 2u);
        wr<uint32_t>(rdram, kCounterPanelPtr, s_panel);
        wr<uint32_t>(rdram, kKeiCardPtr, who == kSpike ? s_cardSpike : s_cardJimmy);
    }
    ~SecondPairSwap()
    {
        if (gamePanel != 0u)
        {
            wr<uint8_t>(rdram, gamePanel + 0x10u, rd<uint8_t>(rdram, s_panel + 0x10u));
            wr<uint32_t>(rdram, kCounterPanelPtr, gamePanel);
            wr<uint32_t>(rdram, kKeiCardPtr, gameCard);
        }
        if (pair)
            wr<uint32_t>(rdram, kPairPtr, s_gamePair);
    }
    SecondPairSwap(const SecondPairSwap &) = delete;
    SecondPairSwap &operator=(const SecondPairSwap &) = delete;
};

// FEAT-SEL3: set of the room's sound bank that holds the picked character's lines; 0 = nothing pending.
uint32_t s_lineSet = 0u;

// Every sound in the game comes through here. It must stay a plain tail call.
void soundPlayHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (s_lineSet != 0u && ctx->pc == kSoundPlayAddr && GPR_U32(ctx, 31) == kSoundPlayRa &&
        GPR_U32(ctx, 6) == (s_lineSet == 4u ? 1u : 0u)) // Jimmy stands in for Yumi's set, Spike for Kei's
    {
        SET_GPR_U32(ctx, 6, s_lineSet);
        ps2xSafeLog("[room] line set=%u request=%u\n", s_lineSet, GPR_U32(ctx, 7));
        s_lineSet = 0u;
    }
    s_origSoundPlay(rdram, ctx, runtime);
}

// True when the room's sound bank has Spike's and Jimmy's lines and we can point the game at them.
bool ownLinesReady()
{
    return s_origSoundPlay != nullptr && ps2xReplacementInstalled("sound/se/boy_girl_select.hd") &&
           ps2xReplacementInstalled("sound/se/boy_girl_select.bd");
}

void pickHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, PS2Runtime::RecompiledFunction orig,
              uint32_t entry, int slot)
{
    if (ctx->pc != entry || !roomActive(rdram))
    {
        orig(rdram, ctx, runtime);
        return;
    }
    const int who = slot == 0 ? (s_picked == kSpike ? kSpike : kKei) : (s_picked == kJimmy ? kJimmy : kYumi);
    const bool second = who >= kSpike;
    updateVoiceWindow(rdram); // FEAT-SEL5: it may still be sliding out
    const int voice = who == kSpike ? s_voice.chosen : -1; // -1: the window was not used
    if (second)
    {
        // At the counter values that start Kei's or Yumi's voice line: ask for his own, or step over them.
        const uint32_t counterAddr = slot == 0 ? kPickCounter0 : kPickCounter1;
        const uint32_t secondLine = slot == 0 ? 0x60u : 0x7Eu;
        const uint32_t count = rd<uint32_t>(rdram, counterAddr);
        if (count == 0x14u || count == secondLine)
        {
            if (ownLinesReady()) // FEAT-SEL3
                s_lineSet = who == kJimmy ? 4u
                            : (voice >= 0 ? voice == 1 : ps2xGetVoiceSet() == "spike_ae2") ? 3u // FEAT-SEL5
                                                                                            : 2u;
            else
                wr<uint32_t>(rdram, counterAddr, count + 1u);
        }
    }

    {
        SecondPairSwap swap(rdram, who);
        runGuest(rdram, ctx, runtime, orig, entry, GPR_U32(ctx, 31));
    }
    s_lineSet = 0u; // FEAT-SEL3

    if (who == kJimmy)
    {
        // The slot 1 state sets the girl; Jimmy is a boy.
        wr<uint32_t>(rdram, kMainCharAddr, 0u);
        wr<uint8_t>(rdram, kEndVoiceAddr, 1u);
    }
    if (!s_applied && rd<uint32_t>(rdram, kStateObj) == kFadeState)
    {
        s_applied = true;
        if (second)
            leaveOurPanelAndCard(rdram, who);
        const char *name = voice == 1 ? "spike_ae2" : kNames[who]; // FEAT-SEL5
        const bool ok = ps2xApplyWhoNow(rdram, name);
        ps2xSafeLog("[room] final pick %s%s\n", name, ok ? "" : " (not in the roster)");
    }
}

void pick0Hook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    pickHook(rdram, ctx, runtime, s_origPick0, kPickSlot0State, 0);
}

void pick1Hook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    pickHook(rdram, ctx, runtime, s_origPick1, kPickSlot1State, 1);
}

// PS2X_ROOM_CAM="D,H,A,S,F": distance, height, aim height, side turn in degrees, view angle.
void readCamConfig()
{
    const char *env = std::getenv("PS2X_ROOM_CAM");
    if (!env || !*env)
        return;
    CamConfig c;
    if (std::sscanf(env, "%f,%f,%f,%f,%f", &c.distance, &c.height, &c.aim, &c.side, &c.viewAngle) != 5 ||
        !std::isfinite(c.distance) || !std::isfinite(c.height) || !std::isfinite(c.aim) || !std::isfinite(c.side) ||
        !std::isfinite(c.viewAngle) || c.distance < 1.0f || c.viewAngle < 10.0f || c.viewAngle > 150.0f)
    {
        ps2xSafeLog("[room] PS2X_ROOM_CAM ignored: '%s'\n", env);
        return;
    }
    s_cam = c;
}

// PS2X_ROOM_ALL="x,y,z,yawDegrees,rise": the view of all four.
void readOverviewConfig()
{
    const char *env = std::getenv("PS2X_ROOM_ALL");
    if (!env || !*env)
        return;
    Overview o;
    if (std::sscanf(env, "%f,%f,%f,%f,%f", &o.x, &o.y, &o.z, &o.yawDegrees, &o.rise) != 5 ||
        !std::isfinite(o.x) || !std::isfinite(o.y) || !std::isfinite(o.z) || !std::isfinite(o.yawDegrees) ||
        !std::isfinite(o.rise) || std::fabs(o.rise) > 5.0f)
    {
        ps2xSafeLog("[room] PS2X_ROOM_ALL ignored: '%s'\n", env);
        return;
    }
    s_all = o;
}
} // namespace

void ps2xSelectRoomInstall(PS2Runtime &rt)
{
    const char *env = std::getenv("PS2X_SELECTROOM");
    if (env && std::strcmp(env, "0") == 0)
    {
        ps2xSafeLog("[room] not installed: PS2X_SELECTROOM=0\n");
        return;
    }
    readCamConfig();
    readOverviewConfig();

    struct Hook
    {
        uint32_t addr;
        PS2Runtime::RecompiledFunction *orig;
        PS2Runtime::RecompiledFunction hook;
    };
    const Hook hooks[] = {
        {kPairCtorAddr, &s_origCtor, &pairCtorHook},
        {kTeardownAddr, &s_origTeardown, &teardownHook},
        {kDrawAddr, &s_origDraw, &drawHook},
        {kPlaySlot0Addr, &s_origPlay0, &play0Hook},
        {kPlaySlot1Addr, &s_origPlay1, &play1Hook},
        {kGlideState, &s_origGlide, &glideHook},
        {kLookKeiState, &s_origLookKei, &lookKeiHook},
        {kLookYumiState, &s_origLookYumi, &lookYumiHook},
        {kPickSlot0State, &s_origPick0, &pick0Hook},
        {kPickSlot1State, &s_origPick1, &pick1Hook},
    };

    // All or nothing: check every address before replacing any.
    for (const Hook &h : hooks)
    {
        *h.orig = rt.hasFunction(h.addr) ? rt.lookupFunction(h.addr) : nullptr;
        if (!*h.orig)
        {
            ps2xSafeLog("[room] not installed: function 0x%x not found\n", h.addr);
            return;
        }
    }
    for (const Hook &h : hooks)
    {
        if (!rt.replaceFunction(h.addr, h.hook))
        {
            ps2xSafeLog("[room] not installed: hook 0x%x failed\n", h.addr);
            return;
        }
    }
    ps2xSafeLog("[room] install ok\n");

    // FEAT-SEL3: without this one the room still works; Spike and Jimmy are just silent when picked.
    const PS2Runtime::RecompiledFunction soundPlay =
        rt.hasFunction(kSoundPlayAddr) ? rt.lookupFunction(kSoundPlayAddr) : nullptr;
    s_origSoundPlay = soundPlay;
    if (!soundPlay || !rt.replaceFunction(kSoundPlayAddr, &soundPlayHook))
    {
        s_origSoundPlay = nullptr;
        ps2xSafeLog("[room] own lines off: hook 0x%x failed\n", kSoundPlayAddr);
    }
}
