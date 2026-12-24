// FEAT-LS2: loading screen with running silhouettes (docs/tasks/LS1.md, docs/tasks/LS2.md).
//
// Threads:
//   game thread    Begin / SceneStarted / AreaRunning / Cancel (flags only)
//   window thread  Active / PresentKind / NoteFrame / Draw (the only user of ImGui and the texture)
//   own worker     picks the scene, reads mods/loading, inflates the frames needed next
// State::mutex guards everything shared. The worker never holds it while reading or inflating.
//
// Switches: PS2X_LOADSCREEN=0 off, PS2X_LOADSCREEN_SCENE=chase|chased|solo, PS2X_LOADSCREEN_GADGET=<name>,
// PS2X_LOADSCREEN_LIGHT=1 (black runners on a plain white background).

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <exception>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#if defined(PS2X_HAS_IMGUI)
#include "imgui.h"
#include "imgui_internal.h" // RegisterUserTexture
#endif

extern void ps2xSafeLog(const char *fmt, ...);
// Raw deflate into a caller buffer: sinfl, compiled into raylib's rcore.c (the engine of DecompressData,
// which would allocate 64 MB per call).
extern "C" int sinflate(void *out, int cap, const void *in, int size);
#if defined(PS2X_HAS_IMGUI)
extern void ps2xSdlGetWindowPixelSize(int *w, int *h); // FEAT-LS3 (window thread)
#endif

namespace
{
using Clock = std::chrono::steady_clock;

constexpr double kFadeInSec = 0.12;
constexpr double kFadeOutSec = 0.25;
constexpr double kMinShowSec = 1.5;
constexpr double kGiveUpSec = 15.0;
constexpr int kFramesAfterArea = 3;
constexpr int kRing = 8;          // inflated frames kept per picture
constexpr int kCooldown = 4;      // loading screens before a hero + gadget may come again
constexpr int kMaxTexture = 4096;
constexpr size_t kOutSlack = 64;  // sinfl may write a little past the end
constexpr size_t kInSlack = 16;
// FEAT-LS3: the whole scene is small, in a box in the bottom right corner. "u" = one layout unit * kSize.
constexpr float kSize = 0.5f;
constexpr float kPixelsPerModelUnit = 8.6f; // at layout unit 1, before kSize
constexpr float kBoxW = 525.0f;             // u
constexpr float kMinGap = 14.0f, kMaxGap = 60.0f; // u
constexpr float kBoxRight = 15.0f;          // layout units from the window's right edge
constexpr float kGroundUp = 28.0f;          // layout units from the window's bottom
constexpr float kHalveAt = 1.6f;            // stored / drawn pixel ratio that still gets halved

// Window height / 720, shrunk for windows narrower than 4:3.
float layoutUnit(float winW, float winH)
{
    float unit = winH / 720.0f;
    if (winW / winH < 4.0f / 3.0f)
    {
        unit *= (winW / winH) / (4.0f / 3.0f);
    }
    return unit;
}

struct Slot
{
    int frame = -1;
    std::vector<uint8_t> rgba;
};

struct Picture
{
    // Fixed once the scene is published.
    std::vector<uint8_t> file; // whole file plus kInSlack zero bytes
    uint32_t channels = 0, w = 0, h = 0, frames = 0;
    float loop = 1.0f, ppu = 1.0f, footX = 0.0f, footY = 0.0f;
    double offsetSec = 0.0; // phase, the same seconds for a runner and its effect
    uint32_t srcW = 0, srcH = 0; // FEAT-LS3: size in the file; w, h, ppu and foot are after halving
    int halvings = 0;            // FEAT-LS3
    int atlasX = 0, atlasY = 0;
    // Guarded by State::mutex.
    std::vector<Slot> slots;
    // Window thread only.
    int shownFrame = -1;

    int frameAt(double t) const
    {
        const double u = (t + offsetSec) / loop;
        const int f = static_cast<int>((u - std::floor(u)) * frames);
        return std::clamp(f, 0, static_cast<int>(frames) - 1);
    }
};

struct Runner
{
    int pic = -1;
    int fx = -1;
    float x = 0.0f;    // FEAT-LS3: foot, u from the box's left edge
    float sway = 0.0f; // u
    double q = 0.0;
    double appearAt = -1.0; // window thread only
};

struct Scene
{
    uint32_t id = 0;
    std::vector<Picture> pics;
    std::vector<Runner> runners;
    int texW = 0, texH = 0;
};

struct State
{
    std::mutex mutex;
    std::condition_variable cv;
    std::thread worker;
    bool quit = false;
    uint32_t serial = 0; // one per accepted Begin

    // Current loading screen.
    std::string hero;
    bool light = false;
    bool whiteBg = false;
    Clock::time_point begin, lastFrame, lastDraw;
    double guestSec = -1.0;
    bool sceneSeen = false;
    bool areaSeen = false;
    int framesAfter = 0;
    bool cancel = false;
    bool bad = false;
    std::shared_ptr<Scene> scene;
    double shownAt = -1.0;
    double fadeStart = -1.0;
    uint32_t draws = 0;
    double worstGapMs = 0.0;
    bool firstPictureLogged = false;
    int winW = 0, winH = 0; // FEAT-LS3: from the window thread, 0 = not seen since Begin
};

std::atomic<bool> g_active{false};

State &state()
{
    static State *s = new State; // never destroyed: late calls during exit stay safe
    return *s;
}

double since(const State &s, Clock::time_point now)
{
    return std::chrono::duration<double>(now - s.begin).count();
}

// ---------------------------------------------------------------------------------------------------------------
// Worker: scene choice and files
// ---------------------------------------------------------------------------------------------------------------

enum SceneType
{
    kChase = 0,
    kChased = 1,
    kSolo = 2
};

const char *const kTypeNames[3] = {"chase", "chased", "solo"};

const std::vector<std::string> &gadgetsFor(int type)
{
    static const std::vector<std::string> chase = {"none", "net", "club", "slingshot", "radar"};
    static const std::vector<std::string> chased = {"none", "club", "slingshot", "radar"};
    static const std::vector<std::string> solo = {"none", "net", "club", "slingshot", "radar",
                                                  "hoop", "car", "flyer", "swim"};
    return type == kChase ? chase : type == kChased ? chased : solo;
}

struct Pick
{
    int type = kSolo;
    std::vector<std::pair<std::string, std::string>> heroes; // runner, gadget
};

struct Worker
{
    std::mt19937 rng{std::random_device{}()};
    std::deque<std::vector<std::string>> history; // "hero_gadget" sets of the last kCooldown screens

    int roll(int n) { return std::uniform_int_distribution<int>(0, n - 1)(rng); }
    double unit() { return std::uniform_real_distribution<double>(0.0, 1.0)(rng); }

    bool isFree(const std::string &key) const
    {
        for (const auto &set : history)
        {
            if (std::find(set.begin(), set.end(), key) != set.end())
            {
                return false;
            }
        }
        return true;
    }

    Pick choose(const std::string &hero)
    {
        std::string boy = "kei";
        if (hero.rfind("spike", 0) == 0)
        {
            boy = "spike";
        }
        else if (hero == "jimmy")
        {
            boy = "jimmy";
        }
        const std::string names[2] = {boy, "yumi"};

        int forcedType = -1;
        if (const char *e = std::getenv("PS2X_LOADSCREEN_SCENE"))
        {
            for (int i = 0; i < 3; ++i)
            {
                if (std::strcmp(e, kTypeNames[i]) == 0)
                {
                    forcedType = i;
                }
            }
        }
        std::string forcedGadget;
        if (const char *e = std::getenv("PS2X_LOADSCREEN_GADGET"))
        {
            const auto &all = gadgetsFor(kSolo);
            if (std::find(all.begin(), all.end(), e) != all.end())
            {
                forcedGadget = e;
            }
        }
        const bool forced = forcedType >= 0 || !forcedGadget.empty();

        std::vector<int> types;
        if (forcedType >= 0)
        {
            types.push_back(forcedType);
        }
        else
        {
            for (int t = 0; t < 3; ++t)
            {
                const auto &list = gadgetsFor(t);
                if (forcedGadget.empty() || std::find(list.begin(), list.end(), forcedGadget) != list.end())
                {
                    types.push_back(t);
                }
            }
            // Uniform first choice; the rest are the fallbacks.
            std::shuffle(types.begin(), types.end(), rng);
        }

        for (const int type : types)
        {
            std::vector<std::string> pool[2];
            for (int h = 0; h < 2; ++h)
            {
                if (!forcedGadget.empty())
                {
                    pool[h].push_back(forcedGadget);
                    continue;
                }
                for (const std::string &g : gadgetsFor(type))
                {
                    if (forced || isFree(names[h] + "_" + g))
                    {
                        pool[h].push_back(g);
                    }
                }
            }
            const auto take = [&](int h) { return std::make_pair(names[h], pool[h][roll(static_cast<int>(pool[h].size()))]); };
            const bool firstTwo = type != kSolo && roll(2) == 1;
            for (int attempt = 0; attempt < (type == kSolo ? 1 : 2); ++attempt)
            {
                const bool two = attempt == 0 ? firstTwo : !firstTwo;
                Pick p;
                p.type = type;
                if (two)
                {
                    if (pool[0].empty() || pool[1].empty())
                    {
                        continue;
                    }
                    p.heroes = {take(0), take(1)};
                    if (roll(2) == 1)
                    {
                        std::swap(p.heroes[0], p.heroes[1]); // random order on screen
                    }
                    return p;
                }
                int h = roll(2);
                if (pool[h].empty())
                {
                    h ^= 1;
                }
                if (pool[h].empty())
                {
                    continue;
                }
                p.heroes = {take(h)};
                return p;
            }
        }
        // Not reachable in practice: solo always has a free choice.
        Pick p;
        p.heroes = {{names[0], "none"}};
        return p;
    }
};

bool loadPicture(const std::string &path, Picture &out)
{
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in)
    {
        return false;
    }
    const std::streamoff size = in.tellg();
    if (size < 36 || size > (256 << 20))
    {
        return false;
    }
    out.file.assign(static_cast<size_t>(size) + kInSlack, 0);
    in.seekg(0);
    if (!in.read(reinterpret_cast<char *>(out.file.data()), size))
    {
        return false;
    }
    const uint8_t *p = out.file.data();
    if (std::memcmp(p, "LSP1", 4) != 0)
    {
        return false;
    }
    std::memcpy(&out.channels, p + 4, 4);
    std::memcpy(&out.w, p + 8, 4);
    std::memcpy(&out.h, p + 12, 4);
    std::memcpy(&out.frames, p + 16, 4);
    std::memcpy(&out.loop, p + 20, 4);
    std::memcpy(&out.ppu, p + 24, 4);
    std::memcpy(&out.footX, p + 28, 4);
    std::memcpy(&out.footY, p + 32, 4);
    if ((out.channels != 1 && out.channels != 4) || out.w == 0 || out.h == 0 || out.w > kMaxTexture - 2 ||
        out.h > kMaxTexture - 2 || out.frames == 0 || out.frames > 100000 || !(out.loop > 0.01f) ||
        !(out.ppu > 0.0f) || !std::isfinite(out.footX) || !std::isfinite(out.footY))
    {
        return false;
    }
    const uint64_t tableEnd = 36ull + 8ull * out.frames;
    if (tableEnd > static_cast<uint64_t>(size))
    {
        return false;
    }
    for (uint32_t i = 0; i < out.frames; ++i)
    {
        uint32_t off = 0, len = 0;
        std::memcpy(&off, p + 36 + 8 * i, 4);
        std::memcpy(&len, p + 40 + 8 * i, 4);
        if (off < tableEnd || len == 0 || static_cast<uint64_t>(off) + len > static_cast<uint64_t>(size))
        {
            return false;
        }
    }
    out.srcW = out.w; // FEAT-LS3
    out.srcH = out.h;
    out.slots.resize(std::min<uint32_t>(kRing, out.frames));
    return true;
}

// FEAT-LS3: 2x2 box average in place, colour weighted by alpha; odd sizes are padded with transparent.
void halve(uint8_t *px, uint32_t w, uint32_t h, uint32_t channels)
{
    const uint32_t nw = (w + 1) / 2, nh = (h + 1) / 2;
    for (uint32_t y = 0; y < nh; ++y)
    {
        for (uint32_t x = 0; x < nw; ++x)
        {
            uint32_t alpha = 0, colour[3] = {0, 0, 0};
            uint8_t first[3] = {0, 0, 0};
            for (uint32_t i = 0; i < 4; ++i)
            {
                const uint32_t sx = 2 * x + (i & 1), sy = 2 * y + (i >> 1);
                if (sx >= w || sy >= h)
                {
                    continue;
                }
                const uint8_t *s = px + (static_cast<size_t>(sy) * w + sx) * channels;
                if (channels == 1)
                {
                    alpha += s[0];
                    continue;
                }
                for (int c = 0; c < 3; ++c)
                {
                    if (i == 0)
                    {
                        first[c] = s[c];
                    }
                    colour[c] += s[c] * s[3];
                }
                alpha += s[3];
            }
            // Never ahead of a sample still to be read, so in place is safe.
            uint8_t *d = px + (static_cast<size_t>(y) * nw + x) * channels;
            if (channels == 4)
            {
                for (int c = 0; c < 3; ++c)
                {
                    d[c] = alpha ? static_cast<uint8_t>((colour[c] + alpha / 2) / alpha) : first[c];
                }
            }
            d[channels - 1] = static_cast<uint8_t>((alpha + 2) / 4);
        }
    }
}

// FEAT-LS3: halving count for the current window, fixed before the atlas is packed.
void shrinkScene(Scene &scene)
{
    int winW = 1920, winH = 1080;
    {
        State &s = state();
        std::unique_lock<std::mutex> lock(s.mutex);
        s.cv.wait_for(lock, std::chrono::milliseconds(100), [&] { return s.quit || s.winH > 0; });
        if (s.winW > 0 && s.winH > 0)
        {
            winW = s.winW;
            winH = s.winH;
        }
    }
    const float target =
        kPixelsPerModelUnit * kSize * layoutUnit(static_cast<float>(winW), static_cast<float>(winH));
    for (Picture &p : scene.pics)
    {
        while (p.ppu / target >= kHalveAt && (p.w > 1 || p.h > 1))
        {
            p.w = (p.w + 1) / 2;
            p.h = (p.h + 1) / 2;
            p.footX *= 0.5f;
            p.footY *= 0.5f;
            p.ppu *= 0.5f;
            ++p.halvings;
        }
    }
}

// FEAT-LS3: runners side by side in the box, from their runner pictures (effects may spill out).
void layoutScene(Scene &scene, const std::vector<size_t> &leftToRight)
{
    const auto left = [&](const Runner &r) {
        const Picture &p = scene.pics[static_cast<size_t>(r.pic)];
        return p.footX * kPixelsPerModelUnit / p.ppu;
    };
    const auto right = [&](const Runner &r) {
        const Picture &p = scene.pics[static_cast<size_t>(r.pic)];
        return (static_cast<float>(p.w) - p.footX) * kPixelsPerModelUnit / p.ppu;
    };
    float widths = 0.0f;
    for (const Runner &r : scene.runners)
    {
        widths += left(r) + right(r);
    }
    const float count = static_cast<float>(scene.runners.size());
    const float gap = std::clamp((kBoxW - widths) / (count + 1.0f), kMinGap, kMaxGap);
    const float group = widths + (count - 1.0f) * gap;
    float cursor = group > kBoxW ? kBoxW - group : (kBoxW - group) * 0.5f;
    for (const size_t i : leftToRight)
    {
        Runner &r = scene.runners[i];
        r.x = cursor + left(r);
        cursor = r.x + right(r) + gap;
    }
}

// Shelf packing with a 1 px gap around every picture.
bool packScene(Scene &scene)
{
    std::vector<Picture *> order;
    int widest = 0;
    double area = 0.0;
    for (Picture &p : scene.pics)
    {
        order.push_back(&p);
        widest = std::max(widest, static_cast<int>(p.w) + 2);
        area += static_cast<double>(p.w + 1) * static_cast<double>(p.h + 1);
    }
    std::sort(order.begin(), order.end(), [](const Picture *a, const Picture *b) { return a->h > b->h; });
    int width = std::max(widest, static_cast<int>(std::ceil(std::sqrt(area))));
    width = std::min(kMaxTexture, (width + 63) & ~63);
    for (;;)
    {
        int x = 1, y = 1, shelf = 0;
        for (Picture *p : order)
        {
            if (x + static_cast<int>(p->w) + 1 > width)
            {
                x = 1;
                y += shelf + 1;
                shelf = 0;
            }
            p->atlasX = x;
            p->atlasY = y;
            x += static_cast<int>(p->w) + 1;
            shelf = std::max(shelf, static_cast<int>(p->h));
        }
        const int height = y + shelf + 1;
        if (height <= kMaxTexture)
        {
            scene.texW = width;
            scene.texH = std::min(kMaxTexture, (height + 63) & ~63);
            return true;
        }
        if (width == kMaxTexture)
        {
            return false;
        }
        width = kMaxTexture;
    }
}

std::shared_ptr<Scene> buildScene(Worker &w, const std::string &hero, uint32_t id, std::string &label,
                                  std::vector<std::string> &anims)
{
    std::error_code ec;
    if (!std::filesystem::is_directory("mods/loading", ec))
    {
        static bool s_logged = false;
        if (!s_logged)
        {
            s_logged = true;
            ps2xSafeLog("[load] off: mods/loading not found\n");
        }
        return nullptr;
    }

    const Pick pick = w.choose(hero);
    auto scene = std::make_shared<Scene>();
    scene->id = id;
    label = kTypeNames[pick.type];

    const auto add = [&](const std::string &who, const std::string &gadget, float sway) -> bool {
        Runner r;
        r.sway = sway;
        r.q = w.unit();
        const double phase = w.unit();

        const std::string base = "mods/loading/" + who + "_" + gadget;
        Picture pic;
        if (!loadPicture(base + ".lsp", pic))
        {
            ps2xSafeLog("[load] off: missing or bad file %s.lsp\n", base.c_str());
            return false;
        }

        std::string fxPath = base + "_fx.lsp";
        std::error_code fxEc;
        if (!std::filesystem::exists(fxPath, fxEc) && (who == "spike" || who == "jimmy"))
        {
            fxPath = "mods/loading/kei_" + gadget + "_fx.lsp";
        }
        Picture fx;
        bool hasFx = false;
        if (std::filesystem::exists(fxPath, fxEc)) // no effect file: the runner goes without one
        {
            if (!loadPicture(fxPath, fx))
            {
                ps2xSafeLog("[load] off: bad file %s\n", fxPath.c_str());
                return false;
            }
            hasFx = true;
        }

        pic.offsetSec = phase * (hasFx ? fx.loop : pic.loop);
        r.pic = static_cast<int>(scene->pics.size());
        scene->pics.push_back(std::move(pic));
        if (hasFx)
        {
            fx.offsetSec = scene->pics.back().offsetSec;
            r.fx = static_cast<int>(scene->pics.size());
            scene->pics.push_back(std::move(fx));
        }
        scene->runners.push_back(r);
        label += " " + who + "+" + gadget;
        return true;
    };

    for (size_t i = 0; i < pick.heroes.size(); ++i)
    {
        const std::string &who = pick.heroes[i].first;
        const std::string &gadget = pick.heroes[i].second;
        if (!add(who, gadget, 6.0f))
        {
            return nullptr;
        }
        anims.push_back(who + "_" + gadget);
    }
    if (pick.type == kChase && !add("ape", "none", 9.0f))
    {
        return nullptr;
    }
    if (pick.type == kChased && !add("ape", "net", 9.0f))
    {
        return nullptr;
    }
    // FEAT-LS3: chase = heroes then ape, chased = ape then heroes (the ape was added last).
    std::vector<size_t> order;
    for (size_t i = 0; i < scene->runners.size(); ++i)
    {
        order.push_back(i);
    }
    if (pick.type == kChased)
    {
        std::rotate(order.begin(), order.end() - 1, order.end());
    }
    layoutScene(*scene, order);
    shrinkScene(*scene);
    if (!packScene(*scene))
    {
        ps2xSafeLog("[load] off: pictures do not fit in %d x %d (%s)\n", kMaxTexture, kMaxTexture, label.c_str());
        return nullptr;
    }
    return scene;
}

// Inflates the most urgent missing frame. Returns false when everything wanted is ready.
bool decodeOne(State &s, Scene &scene, std::vector<uint8_t> &out, std::vector<uint8_t> &raw)
{
    Picture *pic = nullptr;
    size_t slot = 0;
    int want = -1;
    {
        std::lock_guard<std::mutex> lock(s.mutex);
        const double t = since(s, Clock::now());
        for (int k = 0; k < kRing && !pic; ++k)
        {
            for (Picture &p : scene.pics)
            {
                if (k >= static_cast<int>(p.slots.size()))
                {
                    continue;
                }
                const int now = p.frameAt(t);
                const int frame = (now + k) % static_cast<int>(p.frames);
                if (std::any_of(p.slots.begin(), p.slots.end(), [&](const Slot &sl) { return sl.frame == frame; }))
                {
                    continue;
                }
                // Reuse a slot whose frame is outside the wanted window.
                for (size_t i = 0; i < p.slots.size(); ++i)
                {
                    const int f = p.slots[i].frame;
                    const int ahead = f < 0 ? -1 : (f - now + static_cast<int>(p.frames)) % static_cast<int>(p.frames);
                    if (ahead < 0 || ahead >= static_cast<int>(p.slots.size()))
                    {
                        pic = &p;
                        slot = i;
                        want = frame;
                        break;
                    }
                }
                if (pic)
                {
                    break;
                }
            }
        }
    }
    if (!pic)
    {
        return false;
    }

    const size_t expected = static_cast<size_t>(pic->srcW) * pic->srcH * pic->channels;
    uint32_t off = 0, len = 0;
    std::memcpy(&off, pic->file.data() + 36 + 8 * static_cast<size_t>(want), 4);
    std::memcpy(&len, pic->file.data() + 40 + 8 * static_cast<size_t>(want), 4);

    raw.resize(expected + kOutSlack);
    const int got = sinflate(raw.data(), static_cast<int>(expected), pic->file.data() + off, static_cast<int>(len));
    if (got != static_cast<int>(expected))
    {
        ps2xSafeLog("[load] off: bad frame %d (%d of %zu bytes)\n", want, got, expected);
        std::lock_guard<std::mutex> lock(s.mutex);
        if (s.scene.get() == &scene)
        {
            s.bad = true;
        }
        return false;
    }
    uint32_t w = pic->srcW, h = pic->srcH; // FEAT-LS3
    for (int i = 0; i < pic->halvings; ++i)
    {
        halve(raw.data(), w, h, pic->channels);
        w = (w + 1) / 2;
        h = (h + 1) / 2;
    }
    const size_t pixels = static_cast<size_t>(pic->w) * pic->h;
    out.resize(pixels * 4);
    if (pic->channels == 4)
    {
        std::memcpy(out.data(), raw.data(), pixels * 4);
    }
    else // white with this alpha
    {
        for (size_t i = 0; i < pixels; ++i)
        {
            out[i * 4 + 0] = 255;
            out[i * 4 + 1] = 255;
            out[i * 4 + 2] = 255;
            out[i * 4 + 3] = raw[i];
        }
    }

    std::lock_guard<std::mutex> lock(s.mutex);
    pic->slots[slot].rgba.swap(out);
    pic->slots[slot].frame = want;
    return true;
}

void workerMain()
{
    State &s = state();
    Worker w;
    std::vector<uint8_t> out, raw;
    uint32_t done = 0;
    for (;;)
    {
        std::string hero;
        uint32_t serial = 0;
        {
            std::unique_lock<std::mutex> lock(s.mutex);
            s.cv.wait(lock, [&] { return s.quit || s.serial != done; });
            if (s.quit)
            {
                return;
            }
            serial = done = s.serial;
            hero = s.hero;
        }

        std::shared_ptr<Scene> scene;
        std::string label;
        std::vector<std::string> anims;
        try
        {
            scene = buildScene(w, hero, serial, label, anims);
        }
        catch (const std::exception &e)
        {
            ps2xSafeLog("[load] off: %s\n", e.what());
            scene.reset();
        }

        {
            std::lock_guard<std::mutex> lock(s.mutex);
            if (serial != s.serial || !g_active.load())
            {
                continue; // over before it was ready
            }
            if (!scene)
            {
                g_active.store(false); // no cover at all
                continue;
            }
            s.scene = scene;
        }
        w.history.push_back(anims);
        while (w.history.size() > static_cast<size_t>(kCooldown))
        {
            w.history.pop_front();
        }
        ps2xSafeLog("[load] begin scene=%s\n", label.c_str());

        for (;;)
        {
            {
                std::lock_guard<std::mutex> lock(s.mutex);
                if (s.quit || s.serial != serial || s.scene != scene || s.bad)
                {
                    break;
                }
            }
            bool did = false;
            try
            {
                did = decodeOne(s, *scene, out, raw);
            }
            catch (const std::exception &e)
            {
                ps2xSafeLog("[load] off: %s\n", e.what());
                std::lock_guard<std::mutex> lock(s.mutex);
                s.bad = true;
            }
            if (!did)
            {
                std::unique_lock<std::mutex> lock(s.mutex);
                s.cv.wait_for(lock, std::chrono::milliseconds(4));
            }
        }
        out = std::vector<uint8_t>();
        raw = std::vector<uint8_t>();
    }
}

// Stops the worker at program exit.
struct WorkerJoiner
{
    ~WorkerJoiner()
    {
        State &s = state();
        {
            std::lock_guard<std::mutex> lock(s.mutex);
            s.quit = true;
        }
        s.cv.notify_all();
        if (s.worker.joinable())
        {
            s.worker.join();
        }
    }
};

// ---------------------------------------------------------------------------------------------------------------
// Window thread
// ---------------------------------------------------------------------------------------------------------------

// Ends the screen. State::mutex is held.
void finishLocked(State &s, double t)
{
    if (s.scene)
    {
        ps2xSafeLog("[load] end ms=%.0f guest_ms=%.0f frames=%u worst_gap_ms=%.0f\n", t * 1000.0,
                    s.guestSec < 0.0 ? -1.0 : s.guestSec * 1000.0, s.draws, s.worstGapMs);
    }
    s.scene.reset(); // frees files and frames once the worker lets go
    g_active.store(false);
    s.cv.notify_all();
}

// Leave, give up and fade-out. Runs from Active(), so it also ends when nothing is drawn.
void tickLocked(State &s)
{
    const double t = since(s, Clock::now());
    if (s.fadeStart < 0.0)
    {
        const bool done = s.areaSeen && s.framesAfter >= kFramesAfterArea && t >= kMinShowSec;
        const bool timeout = t >= kGiveUpSec;
        if (!done && !timeout && !s.cancel && !s.bad)
        {
            return;
        }
        if (timeout && !done)
        {
            ps2xSafeLog("[load] giving up after %.0f s (scene=%d area=%d frames=%d)\n", kGiveUpSec,
                        s.sceneSeen ? 1 : 0, s.areaSeen ? 1 : 0, s.framesAfter);
        }
        if (s.shownAt < 0.0)
        {
            finishLocked(s, t); // never drawn: nothing to fade
            return;
        }
        s.fadeStart = t;
    }
    else if (t - s.fadeStart >= kFadeOutSec)
    {
        finishLocked(s, t);
    }
}

#if defined(PS2X_HAS_IMGUI)
ImTextureData *s_tex = nullptr;          // one texture for all pictures, kept between screens
std::vector<ImTextureData *> s_retired; // replaced by a larger one, waiting for the backend
uint32_t s_texScene = 0;

void markDirty(ImTextureData &tex, int x, int y, int w, int h)
{
    if (tex.Status == ImTextureStatus_OK)
    {
        tex.UpdateRect.x = static_cast<unsigned short>(x);
        tex.UpdateRect.y = static_cast<unsigned short>(y);
        tex.UpdateRect.w = static_cast<unsigned short>(w);
        tex.UpdateRect.h = static_cast<unsigned short>(h);
        tex.SetStatus(ImTextureStatus_WantUpdates);
    }
    else if (tex.Status == ImTextureStatus_WantUpdates)
    {
        ImTextureRect &r = tex.UpdateRect;
        const int x0 = std::min<int>(r.x, x), y0 = std::min<int>(r.y, y);
        const int x1 = std::max<int>(r.x + r.w, x + w), y1 = std::max<int>(r.y + r.h, y + h);
        r.x = static_cast<unsigned short>(x0);
        r.y = static_cast<unsigned short>(y0);
        r.w = static_cast<unsigned short>(x1 - x0);
        r.h = static_cast<unsigned short>(y1 - y0);
    }
    // WantCreate uploads everything anyway.
}

void sweepRetired()
{
    for (size_t i = 0; i < s_retired.size();)
    {
        ImTextureData *tex = s_retired[i];
        if (tex->Status == ImTextureStatus_Destroyed)
        {
            ImGui::UnregisterUserTexture(tex);
            IM_DELETE(tex);
            s_retired.erase(s_retired.begin() + static_cast<ptrdiff_t>(i));
            continue;
        }
        ++tex->UnusedFrames; // the backend destroys it once no frame in flight can use it
        ++i;
    }
}

void prepareTexture(const Scene &scene)
{
    if (s_tex && s_texScene == scene.id)
    {
        return;
    }
    s_texScene = scene.id;
    if (s_tex && (s_tex->Width < scene.texW || s_tex->Height < scene.texH))
    {
        if (s_tex->Status == ImTextureStatus_WantCreate || s_tex->Status == ImTextureStatus_Destroyed)
        {
            ImGui::UnregisterUserTexture(s_tex);
            IM_DELETE(s_tex);
        }
        else
        {
            s_tex->WantDestroyNextFrame = true;
            s_tex->SetStatus(ImTextureStatus_WantDestroy);
            s_retired.push_back(s_tex);
        }
        s_tex = nullptr;
    }
    if (!s_tex)
    {
        s_tex = IM_NEW(ImTextureData)();
        s_tex->Create(ImTextureFormat_RGBA32, scene.texW, scene.texH);
        s_tex->UsedRect.w = static_cast<unsigned short>(scene.texW);
        s_tex->UsedRect.h = static_cast<unsigned short>(scene.texH);
        ImGui::RegisterUserTexture(s_tex);
    }
    else
    {
        std::memset(s_tex->GetPixels(), 0, static_cast<size_t>(s_tex->GetSizeInBytes())); // clean gaps
        markDirty(*s_tex, 0, 0, s_tex->Width, s_tex->Height);
    }
}

// Copies the frame for time t (or the nearest ready one) into the texture.
void uploadPicture(Picture &p, double t)
{
    const int want = p.frameAt(t);
    if (want == p.shownFrame)
    {
        return;
    }
    const Slot *best = nullptr;
    int bestDist = 0;
    for (const Slot &sl : p.slots)
    {
        if (sl.frame < 0)
        {
            continue;
        }
        const int d = std::abs(sl.frame - want);
        const int dist = std::min(d, static_cast<int>(p.frames) - d);
        if (!best || dist < bestDist)
        {
            best = &sl;
            bestDist = dist;
        }
    }
    if (!best || best->frame == p.shownFrame)
    {
        return;
    }
    const size_t row = static_cast<size_t>(p.w) * 4;
    for (uint32_t y = 0; y < p.h; ++y)
    {
        std::memcpy(s_tex->GetPixelsAt(p.atlasX, p.atlasY + static_cast<int>(y)), best->rgba.data() + y * row, row);
    }
    markDirty(*s_tex, p.atlasX, p.atlasY, static_cast<int>(p.w), static_cast<int>(p.h));
    p.shownFrame = best->frame;
}

double clamp01(double v)
{
    return std::clamp(v, 0.0, 1.0);
}
#endif // PS2X_HAS_IMGUI
} // namespace

// ---------------------------------------------------------------------------------------------------------------
// Interface (declared with extern where used)
// ---------------------------------------------------------------------------------------------------------------

// Game thread. light = true: for loads where the game's own screen is white (black runners, no background).
void ps2xLoadScreenBegin(const char *hero, bool light)
{
#if defined(PS2X_HAS_IMGUI)
    static const bool s_enabled = []() {
        const char *e = std::getenv("PS2X_LOADSCREEN");
        return !(e && e[0] == '0');
    }();
    static const bool s_forceLight = []() {
        const char *e = std::getenv("PS2X_LOADSCREEN_LIGHT");
        return e && e[0] == '1';
    }();
    if (!s_enabled || g_active.load())
    {
        return;
    }
    State &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (g_active.load())
    {
        return;
    }
    s.hero = hero ? hero : "kei";
    s.light = light || s_forceLight;
    s.whiteBg = s_forceLight;
    s.begin = s.lastFrame = s.lastDraw = Clock::now();
    s.guestSec = -1.0;
    s.sceneSeen = s.areaSeen = s.cancel = s.bad = s.firstPictureLogged = false;
    s.framesAfter = 0;
    s.scene.reset();
    s.winW = s.winH = 0; // FEAT-LS3
    s.shownAt = s.fadeStart = -1.0;
    s.draws = 0;
    s.worstGapMs = 0.0;
    ++s.serial;
    if (!s.worker.joinable())
    {
        s.worker = std::thread(workerMain);
        static WorkerJoiner s_joiner;
    }
    g_active.store(true);
    s.cv.notify_all();
#else
    (void)hero;
    (void)light;
#endif
}

void ps2xLoadScreenSceneStarted()
{
    if (!g_active.load())
    {
        return;
    }
    State &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    s.sceneSeen = true;
}

void ps2xLoadScreenAreaRunning()
{
    if (!g_active.load())
    {
        return;
    }
    State &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (s.sceneSeen && !s.areaSeen)
    {
        s.areaSeen = true;
        s.guestSec = since(s, Clock::now());
    }
}

void ps2xLoadScreenCancel()
{
    if (!g_active.load())
    {
        return;
    }
    State &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    s.cancel = true;
}

// Window thread.
bool ps2xLoadScreenActive()
{
    if (!g_active.load())
    {
        return false;
    }
    State &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (g_active.load())
    {
#if defined(PS2X_HAS_IMGUI)
        int winW = 0, winH = 0; // FEAT-LS3: the worker needs the size before the first Draw
        ps2xSdlGetWindowPixelSize(&winW, &winH);
        if (winW > 0 && winH > 0)
        {
            const bool first = s.winH == 0;
            s.winW = winW;
            s.winH = winH;
            if (first)
            {
                s.cv.notify_all();
            }
        }
#endif
        tickLocked(s);
    }
    return g_active.load();
}

void ps2xLoadScreenNoteFrame()
{
    if (!g_active.load())
    {
        return;
    }
    State &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    s.lastFrame = Clock::now();
    if (s.areaSeen)
    {
        ++s.framesAfter;
    }
}

// How to keep the window moving while the game gives no new frame:
// 0 = nothing to do, 1 = present the cover alone, 2 = redraw the last game picture (light style, no background).
int ps2xLoadScreenPresentKind()
{
    if (!g_active.load())
    {
        return 0;
    }
    State &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (!g_active.load() || !s.scene)
    {
        return 0;
    }
    const Clock::time_point now = Clock::now();
    const bool opaque = s.shownAt >= 0.0 && s.fadeStart < 0.0 && since(s, now) - s.shownAt >= kFadeInSec;
    // While the game still delivers frames, they carry the cover; own presents in between would
    // show black behind a half transparent cover.
    const double idleMs = std::chrono::duration<double, std::milli>(now - s.lastFrame).count();
    if (idleMs < (opaque ? 20.0 : 50.0))
    {
        return 0;
    }
    return (s.light && !s.whiteBg) ? 2 : 1;
}

// Inside an ImGui frame.
void ps2xLoadScreenDraw()
{
#if defined(PS2X_HAS_IMGUI)
    if (!g_active.load())
    {
        return;
    }
    State &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (!g_active.load())
    {
        return;
    }
    const Clock::time_point now = Clock::now();
    if (s.draws > 0)
    {
        s.worstGapMs = std::max(s.worstGapMs, std::chrono::duration<double, std::milli>(now - s.lastDraw).count());
    }
    ++s.draws;
    s.lastDraw = now;
    sweepRetired();

    const ImGuiIO &io = ImGui::GetIO();
    const float winW = io.DisplaySize.x, winH = io.DisplaySize.y;
    if (!s.scene || winW <= 0.0f || winH <= 0.0f)
    {
        return;
    }
    Scene &scene = *s.scene;
    const double t = since(s, now);
    if (s.shownAt < 0.0)
    {
        s.shownAt = t;
    }

    prepareTexture(scene);
    for (Picture &p : scene.pics)
    {
        uploadPicture(p, t);
    }

    double fade = clamp01((t - s.shownAt) / kFadeInSec);
    if (s.fadeStart >= 0.0)
    {
        fade = clamp01((s.fadeStart - s.shownAt) / kFadeInSec) * (1.0 - clamp01((t - s.fadeStart) / kFadeOutSec));
    }
    const auto alphaByte = [](double a) { return static_cast<int>(clamp01(a) * 255.0 + 0.5); };

    ImDrawList *dl = ImGui::GetForegroundDrawList();
    if (!s.light)
    {
        dl->AddRectFilled(ImVec2(0.0f, 0.0f), ImVec2(winW, winH), IM_COL32(44, 42, 46, alphaByte(fade)));
    }
    else if (s.whiteBg)
    {
        dl->AddRectFilled(ImVec2(0.0f, 0.0f), ImVec2(winW, winH), IM_COL32(255, 255, 255, alphaByte(fade)));
    }

    const float unit = layoutUnit(winW, winH);
    const float u = unit * kSize; // FEAT-LS3
    const float boxLeft = winW - kBoxRight * unit - kBoxW * u;
    const float ground = winH - kGroundUp * unit;

    for (Runner &r : scene.runners)
    {
        if (r.appearAt < 0.0 && scene.pics[static_cast<size_t>(r.pic)].shownFrame >= 0)
        {
            r.appearAt = t;
            if (!s.firstPictureLogged)
            {
                s.firstPictureLogged = true;
                ps2xSafeLog("[load] first picture ms=%.0f\n", t * 1000.0);
            }
        }
    }

    const float texW = static_cast<float>(s_tex->Width), texH = static_cast<float>(s_tex->Height);
    for (int layer = 0; layer < 2; ++layer) // all effects, then all runners
    {
        for (const Runner &r : scene.runners)
        {
            const int index = layer == 0 ? r.fx : r.pic;
            if (index < 0 || r.appearAt < 0.0)
            {
                continue;
            }
            const Picture &p = scene.pics[static_cast<size_t>(index)];
            if (p.shownFrame < 0)
            {
                continue;
            }
            const int alpha = alphaByte(fade * clamp01((t - r.appearAt) / kFadeInSec));
            const ImU32 colour = (s.light && layer == 1) ? IM_COL32(0, 0, 0, alpha) : IM_COL32(255, 255, 255, alpha);
            const float sway = r.sway * static_cast<float>(std::sin(6.283185307179586 * (t / 6.4 + r.q)));
            const float footX = boxLeft + (r.x + sway) * u;
            const float scale = kPixelsPerModelUnit * u / p.ppu;
            const ImVec2 p0(footX - p.footX * scale, ground - p.footY * scale);
            const ImVec2 p1(p0.x + static_cast<float>(p.w) * scale, p0.y + static_cast<float>(p.h) * scale);
            const ImVec2 uv0(static_cast<float>(p.atlasX) / texW, static_cast<float>(p.atlasY) / texH);
            const ImVec2 uv1(static_cast<float>(p.atlasX + static_cast<int>(p.w)) / texW,
                             static_cast<float>(p.atlasY + static_cast<int>(p.h)) / texH);
            dl->AddImage(s_tex->GetTexRef(), p0, p1, uv0, uv1, colour);
        }
    }
#endif
}
