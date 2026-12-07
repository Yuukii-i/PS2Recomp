// FEAT-CFG: user settings file (ps2x.ini) mapped onto the PS2X_* env vars
#include <atomic> // FIX-P1
#include <cmath> // FIX-P1
#include <cstdio>
#include <cstdlib>
#include <cstring> // FIX-P1
#include <fstream>
#include <iostream>
#include <map>
#include <mutex> // FIX-CFG1
#include <string>
#include <vector> // FIX-P1

namespace
{
std::string trim(const std::string &s)
{
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos)
        return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::string lower(std::string s)
{
    for (auto &c : s)
        c = (char)std::tolower((unsigned char)c);
    return s;
}

bool envSet(const char *name)
{
    const char *v = std::getenv(name);
    return v && v[0];
}

void setEnvDefault(const char *name, const std::string &val)
{
    if (envSet(name))
        return;
#ifdef _WIN32
    _putenv_s(name, val.c_str());
#else
    setenv(name, val.c_str(), 0);
#endif
}

const char *kDefaultIni =
    "# Ape Escape 3 recomp settings. Environment variables (PS2X_*) override this file.\n"
    "[graphics]\n"
    "# renderer: classic or new\n"
    "renderer = classic\n"
    "# aspect: 4:3, fill, 16:9 or native (fill needs renderer = new)\n"
    "aspect = 4:3\n"
    "# aspect_max: maximum aspect ratio for fill mode (default 21:9, e.g. 32:9, 16:9, none)\n" // FIX-R6
    "aspect_max = 21:9\n" // FIX-R6
    "# msaa: 0, 2, 4 or 8 (new renderer)\n"
    "msaa = 4\n"
    "# texture_pack: directory with replacement textures\n"
    "texture_pack = mods/textures\n"
    "# window: initial window size WxH\n"
    "window = 1280x960\n"
    "# fullscreen: 0 (windowed) or 1 (borderless desktop fullscreen)\n" // FIX-R1
    "fullscreen = 0\n" // FIX-R1
    "# vsync: on (fifo), mailbox, off (immediate) or relaxed (fifo_relaxed)\n" // FIX-R1
    "vsync = on\n" // FIX-R1
    "# render_scale: offscreen render scale percent (25..400, default 100)\n" // FIX-R2
    "render_scale = 100\n" // FIX-R2
    "# hud_anchor: edge, 16:9 or 4:3 (keep 2D HUD in safe area on wide windows)\n" // FIX-R8
    "hud_anchor = edge\n" // FIX-R8
    "\n"
    "[debug]\n"
    "# background_window: 1 keeps the window behind others\n"
    "background_window = 0\n"
    "\n"
    "[input]\n"
    "# pad_device: auto, none, or a specific gamepad id\n"
    "pad_device = auto\n";
} // namespace

void ps2xLoadConfig()
{
    static std::once_flag s_once; // FIX-CFG1
    std::call_once(s_once, []() { // FIX-CFG1
    if (const char *nc = std::getenv("PS2X_NO_CONFIG"))
        if (nc[0] == '1')
            return;

    std::map<std::string, std::string> kv; // "section.key" -> value
    std::ifstream in("ps2x.ini");
    if (!in)
    {
        std::ofstream out("ps2x.ini");
        if (out)
            out << kDefaultIni;
        std::cerr << "[cfg] ps2x.ini missing, wrote defaults" << std::endl;
        // parse the defaults
        std::string text = kDefaultIni;
        std::string sec;
        size_t pos = 0;
        while (pos < text.size())
        {
            size_t nl = text.find('\n', pos);
            std::string line = trim(text.substr(pos, nl - pos));
            pos = (nl == std::string::npos) ? text.size() : nl + 1;
            if (line.empty() || line[0] == '#' || line[0] == ';')
                continue;
            if (line[0] == '[')
            {
                sec = lower(trim(line.substr(1, line.find(']') - 1)));
                continue;
            }
            size_t eq = line.find('=');
            if (eq == std::string::npos)
                continue;
            kv[sec + "." + lower(trim(line.substr(0, eq)))] = trim(line.substr(eq + 1));
        }
    }
    else
    {
        std::string line, sec;
        while (std::getline(in, line))
        {
            line = trim(line);
            if (line.empty() || line[0] == '#' || line[0] == ';')
                continue;
            if (line[0] == '[')
            {
                size_t e = line.find(']');
                sec = lower(trim(line.substr(1, e == std::string::npos ? std::string::npos : e - 1)));
                continue;
            }
            size_t eq = line.find('=');
            if (eq == std::string::npos)
                continue;
            kv[sec + "." + lower(trim(line.substr(0, eq)))] = trim(line.substr(eq + 1));
        }
    }

    auto get = [&](const char *k) -> std::string {
        auto it = kv.find(k);
        return it == kv.end() ? std::string() : it->second;
    };

    std::string renderer = lower(get("graphics.renderer"));
    const bool isNew = (renderer == "new");
    if (isNew)
    {
        setEnvDefault("PS2X_RD_VIEW", "1");
        setEnvDefault("PS2X_RD_TAKEOVER", "1");
        setEnvDefault("PS2X_RD_2DFEEDBACK", "1"); // FIX-CFG2
        setEnvDefault("PS2X_RD_2DLATE", "1"); // FIX-CFG2
    }

    std::string aspect = lower(get("graphics.aspect"));
    if (!aspect.empty())
    {
        if (aspect == "fill" && !isNew)
            std::cerr << "[cfg] aspect=fill ignored: requires renderer=new" << std::endl;
        else
            setEnvDefault("PS2X_ASPECT", aspect);
    }

    // FIX-R6: aspect_max config key
    std::string aspectMax = lower(get("graphics.aspect_max"));
    if (!aspectMax.empty())
        setEnvDefault("PS2X_ASPECT_MAX", aspectMax);

    std::string msaa = get("graphics.msaa");
    if (isNew && !msaa.empty())
        setEnvDefault("PS2X_MSAA", msaa);

    std::string tex = get("graphics.texture_pack");
    if (!tex.empty())
        setEnvDefault("PS2X_TEX_REPLACE_DIR", tex);

    std::string win = get("graphics.window");
    if (isNew && !win.empty())
        setEnvDefault("PS2X_WINDOW_SIZE", win);

    // FIX-R1: fullscreen and vsync config keys
    std::string fs = lower(get("graphics.fullscreen"));
    if (!fs.empty())
    {
        if (fs == "0" || fs == "1")
            setEnvDefault("PS2X_FULLSCREEN", fs);
        else
            std::cerr << "[cfg] fullscreen=" << fs << " ignored: must be 0 or 1" << std::endl;
    }

    std::string vsync = lower(get("graphics.vsync"));
    if (!vsync.empty())
    {
        if (vsync == "on")
            setEnvDefault("PS2X_VK_PRESENT", "fifo");
        else if (vsync == "mailbox")
            setEnvDefault("PS2X_VK_PRESENT", "mailbox");
        else if (vsync == "off")
            setEnvDefault("PS2X_VK_PRESENT", "immediate");
        else if (vsync == "relaxed")
            setEnvDefault("PS2X_VK_PRESENT", "fifo_relaxed");
        else
            std::cerr << "[cfg] vsync=" << vsync << " ignored: unknown value" << std::endl;
    }

    std::string bg = get("debug.background_window");
    if (!bg.empty())
        setEnvDefault("PS2X_WINDOW_BACKGROUND", bg);

    // FIX-R2: render_scale config key
    std::string rscale = get("graphics.render_scale");
    if (!rscale.empty())
        setEnvDefault("PS2X_RENDER_SCALE", rscale);

    // FEAT-ENH1: enhanced graphics config key
    std::string enhanced = get("graphics.enhanced");
    if (!enhanced.empty())
        setEnvDefault("PS2X_ENHANCED", enhanced);

    // FEAT-FSR2: frame generation config key
    std::string framegen = lower(get("graphics.framegen"));
    if (!framegen.empty())
        setEnvDefault("PS2X_FRAMEGEN", framegen);

    // FIX-R8: hud_anchor config key
    std::string hudAnchor = lower(get("graphics.hud_anchor"));
    if (!hudAnchor.empty())
        setEnvDefault("PS2X_HUD_ANCHOR", hudAnchor);

    // FEAT-T11: global time-of-day cycle config keys
    if (std::string tm = get("graphics.tod_mode"); !tm.empty())
        setEnvDefault("PS2X_TOD_MODE", tm);
    if (std::string tc = get("graphics.tod_cyclemin"); !tc.empty())
        setEnvDefault("PS2X_TOD_CYCLEMIN", tc);
    if (std::string tr = get("graphics.tod_randday"); !tr.empty())
        setEnvDefault("PS2X_TOD_RANDDAY", tr);
    if (std::string th = get("graphics.tod_clockhour"); !th.empty())
        setEnvDefault("PS2X_TOD_CLOCKHOUR", th);

    // FEAT-T12: global weather config keys
    if (std::string wm = get("graphics.weather_mode"); !wm.empty())
        setEnvDefault("PS2X_WEATHER_MODE", wm);
    if (std::string wt = get("graphics.weather_type"); !wt.empty())
        setEnvDefault("PS2X_WEATHER_TYPE", wt);
    if (std::string wi = get("graphics.weather_intensity"); !wi.empty())
        setEnvDefault("PS2X_WEATHER_INTENSITY", wi);

    if (std::string padDev = get("input.pad_device"); !padDev.empty())
        setEnvDefault("PS2X_PAD_DEVICE", padDev);

    auto eff = [](const char *n) {
        const char *v = std::getenv(n);
        return std::string(v ? v : "(unset)");
    };
    std::cerr << "[cfg] ps2x.ini: renderer=" << (isNew ? "new" : "classic")
              << " aspect=" << eff("PS2X_ASPECT")
              << " aspect_max=" << eff("PS2X_ASPECT_MAX") // FIX-R6
              << " msaa=" << eff("PS2X_MSAA")
              << " window=" << eff("PS2X_WINDOW_SIZE")
              << " fullscreen=" << eff("PS2X_FULLSCREEN") // FIX-R1
              << " vsync=" << eff("PS2X_VK_PRESENT") // FIX-R1
              << " render_scale=" << eff("PS2X_RENDER_SCALE") // FIX-R2
              << " hud_anchor=" << eff("PS2X_HUD_ANCHOR") // FIX-R8
              << " enhanced=" << eff("PS2X_ENHANCED") << std::endl; // FEAT-ENH1
    }); // FIX-CFG1
}

// FIX-P1: live graphics settings store & ini saver
namespace
{
std::atomic<int> s_gfxAspectMode{0}; // FIX-P1
std::atomic<float> s_gfxAspectMax{21.0f / 9.0f}; // FIX-P1
std::atomic<float> s_gfxHudSafeAspect{0.0f}; // FIX-P1
std::atomic<bool> s_gfxEnhanced{false}; // FEAT-ENH1
std::atomic<int> s_gfxEnhanceDebug{0}; // FEAT-ENH2
std::atomic<bool> s_gfxFgInputs{false}; // FEAT-FSR1
std::atomic<int> s_gfxFramegen{0}; // FEAT-FSR2: selected (saved) value
bool s_gfxFramegenStartup = false; // FEAT-FSR2: written once in ps2xGfxInitLazy
std::mutex s_gfxFramegenMutex; // FEAT-FSR2
std::string s_gfxFramegenStatus = "off"; // FEAT-FSR2
std::atomic<int> s_todMode{0}; // FEAT-T11: 0=fixed, 1=cycle, 2=random, 3=global clock
std::atomic<float> s_todCycleMin{24.0f}; // FEAT-T11
std::atomic<float> s_todRandDay{0.6f}; // FEAT-T11
std::atomic<float> s_todClockHour{12.0f}; // FEAT-T11
std::atomic<int> s_weatherMode{0}; // FEAT-T12: 0=off, 1=fixed, 2=random on level entry
std::atomic<int> s_weatherType{0}; // FEAT-T12: 0=sunny, 1=cloudy, 2=rain, 3=windy, 4=storm
std::atomic<float> s_weatherIntensity{0.7f}; // FEAT-T12
std::once_flag s_gfxInitOnce; // FIX-P1

void ps2xGfxInitLazy() // FIX-P1
{
    std::call_once(s_gfxInitOnce, []() {
        ps2xLoadConfig();

        const char *a = std::getenv("PS2X_ASPECT");
        if (a && *a)
        {
            if (!std::strcmp(a, "fill")) s_gfxAspectMode.store(1);
            else if (!std::strcmp(a, "16:9")) s_gfxAspectMode.store(2);
            else if (!std::strcmp(a, "16:10")) s_gfxAspectMode.store(3);
            else if (!std::strcmp(a, "native")) s_gfxAspectMode.store(4);
            else s_gfxAspectMode.store(0);
        }
        else
        {
            s_gfxAspectMode.store(0);
        }

        const char *m = std::getenv("PS2X_ASPECT_MAX");
        if (!m || !*m)
        {
            s_gfxAspectMax.store(21.0f / 9.0f);
        }
        else if (!std::strcmp(m, "none") || !std::strcmp(m, "NONE"))
        {
            s_gfxAspectMax.store(0.0f);
        }
        else if (!std::strcmp(m, "21:9"))
        {
            s_gfxAspectMax.store(21.0f / 9.0f);
        }
        else if (!std::strcmp(m, "32:9"))
        {
            s_gfxAspectMax.store(32.0f / 9.0f);
        }
        else if (!std::strcmp(m, "16:9"))
        {
            s_gfxAspectMax.store(16.0f / 9.0f);
        }
        else if (!std::strcmp(m, "16:10"))
        {
            s_gfxAspectMax.store(1.6f);
        }
        else if (!std::strcmp(m, "4:3"))
        {
            s_gfxAspectMax.store(4.0f / 3.0f);
        }
        else
        {
            const char *colon = std::strchr(m, ':');
            if (colon)
            {
                float num = std::strtof(m, nullptr);
                float den = std::strtof(colon + 1, nullptr);
                if (num > 0.0f && den > 0.0f)
                    s_gfxAspectMax.store(num / den);
                else
                    s_gfxAspectMax.store(21.0f / 9.0f);
            }
            else
            {
                char *end = nullptr;
                float v = std::strtof(m, &end);
                if (end != m && v > 0.0f)
                    s_gfxAspectMax.store(v);
                else
                    s_gfxAspectMax.store(21.0f / 9.0f);
            }
        }

        const char *h = std::getenv("PS2X_HUD_ANCHOR");
        if (!h || !*h)
        {
            s_gfxHudSafeAspect.store(0.0f);
        }
        else
        {
            std::string str = h;
            if (str == "edge")
            {
                s_gfxHudSafeAspect.store(0.0f);
            }
            else if (str == "16:9" || str == "16/9")
            {
                s_gfxHudSafeAspect.store(16.0f / 9.0f);
            }
            else if (str == "4:3" || str == "4/3")
            {
                s_gfxHudSafeAspect.store(4.0f / 3.0f);
            }
            else if (str.rfind("safe=", 0) == 0)
            {
                float v = std::strtof(str.c_str() + 5, nullptr);
                s_gfxHudSafeAspect.store(v <= 0.0f ? 0.0f : v);
            }
            else
            {
                char *end = nullptr;
                float v = std::strtof(str.c_str(), &end);
                if (end != str.c_str() && v > 0.0f)
                    s_gfxHudSafeAspect.store(v);
                else
                    s_gfxHudSafeAspect.store(0.0f);
            }
        }

        const char *enh = std::getenv("PS2X_ENHANCED"); // FEAT-ENH1
        if (enh && *enh) // FEAT-ENH1
        {
            s_gfxEnhanced.store(std::strcmp(enh, "1") == 0 || std::strcmp(enh, "true") == 0 || std::strcmp(enh, "on") == 0); // FEAT-ENH1
        }
        else // FEAT-ENH1
        {
            s_gfxEnhanced.store(false); // FEAT-ENH1
        }

        auto readEnvInt = [](const char *n, int defV, int lo, int hi) { // FEAT-T11
            const char *v = std::getenv(n);
            if (!v || !*v) return defV;
            char *end = nullptr;
            long x = std::strtol(v, &end, 10);
            if (end == v) return defV;
            if (x < lo) x = lo;
            if (x > hi) x = hi;
            return static_cast<int>(x);
        };
        auto readEnvFloat = [](const char *n, float defV, float lo, float hi) { // FEAT-T11
            const char *v = std::getenv(n);
            if (!v || !*v) return defV;
            char *end = nullptr;
            float x = std::strtof(v, &end);
            if (end == v || !std::isfinite(x)) return defV;
            if (x < lo) x = lo;
            if (x > hi) x = hi;
            return x;
        };
        s_todMode.store(readEnvInt("PS2X_TOD_MODE", 0, 0, 3));
        s_todCycleMin.store(readEnvFloat("PS2X_TOD_CYCLEMIN", 24.0f, 0.1f, 1440.0f));
        s_todRandDay.store(readEnvFloat("PS2X_TOD_RANDDAY", 0.6f, 0.0f, 1.0f));
        s_todClockHour.store(readEnvFloat("PS2X_TOD_CLOCKHOUR", 12.0f, 0.0f, 24.0f));
        s_weatherMode.store(readEnvInt("PS2X_WEATHER_MODE", 0, 0, 2)); // FEAT-T12
        s_weatherType.store(readEnvInt("PS2X_WEATHER_TYPE", 0, 0, 4));
        s_weatherIntensity.store(readEnvFloat("PS2X_WEATHER_INTENSITY", 0.7f, 0.0f, 1.0f));

        const char *dbg = std::getenv("PS2X_ENH_DEBUG"); // FEAT-ENH2
        if (dbg && !std::strcmp(dbg, "depth")) s_gfxEnhanceDebug.store(1); // FEAT-ENH2
        else if (dbg && !std::strcmp(dbg, "grid")) s_gfxEnhanceDebug.store(2); // FEAT-ENH2
        else if (dbg && !std::strcmp(dbg, "motion")) s_gfxEnhanceDebug.store(3); // FEAT-FSR1
        else if (dbg && !std::strcmp(dbg, "scenery")) s_gfxEnhanceDebug.store(4); // FIX-SCN2
        else if (dbg && !std::strcmp(dbg, "characters")) s_gfxEnhanceDebug.store(5); // FEAT-SCN7
        else if (dbg && !std::strcmp(dbg, "shadows")) s_gfxEnhanceDebug.store(6); // FIX-SCN16
        else if (dbg && !std::strcmp(dbg, "bounce")) s_gfxEnhanceDebug.store(7); // FEAT-BOUNCE
        else if (dbg && !std::strcmp(dbg, "relief")) s_gfxEnhanceDebug.store(8); // FEAT-RELIEF
        else if (dbg && !std::strcmp(dbg, "focus")) s_gfxEnhanceDebug.store(9); // FEAT-DOF1
        else if (dbg && !std::strcmp(dbg, "water")) s_gfxEnhanceDebug.store(10); // FEAT-WATER1
        else if (dbg && !std::strcmp(dbg, "shore")) s_gfxEnhanceDebug.store(11); // FEAT-WATER3c

        const char *fgIn = std::getenv("PS2X_FG_INPUTS"); // FEAT-FSR1
        s_gfxFgInputs.store(fgIn && std::strcmp(fgIn, "1") == 0); // FEAT-FSR1

        const char *fg = std::getenv("PS2X_FRAMEGEN"); // FEAT-FSR2
        s_gfxFramegenStartup = fg && lower(fg) == "fsr"; // FEAT-FSR2
        s_gfxFramegen.store(s_gfxFramegenStartup ? 1 : 0); // FEAT-FSR2
    });
}
} // namespace

int ps2xGfxGetAspectMode() // FIX-P1
{
    ps2xGfxInitLazy();
    return s_gfxAspectMode.load();
}

void ps2xGfxSetAspectMode(int m) // FIX-P1
{
    ps2xGfxInitLazy();
    s_gfxAspectMode.store(m);
}

float ps2xGfxGetAspectMax() // FIX-P1
{
    ps2xGfxInitLazy();
    return s_gfxAspectMax.load();
}

void ps2xGfxSetAspectMax(float a) // FIX-P1
{
    ps2xGfxInitLazy();
    s_gfxAspectMax.store(a);
}

float ps2xGfxGetHudSafeAspect() // FIX-P1
{
    ps2xGfxInitLazy();
    return s_gfxHudSafeAspect.load();
}

void ps2xGfxSetHudSafeAspect(float a) // FIX-P1
{
    ps2xGfxInitLazy();
    s_gfxHudSafeAspect.store(a);
}

bool ps2xEnhanceOn() // FEAT-ENH1
{
    ps2xGfxInitLazy();
    return s_gfxEnhanced.load();
}

void ps2xEnhanceSetOn(bool on) // FEAT-ENH1
{
    ps2xGfxInitLazy();
    s_gfxEnhanced.store(on);
}

int ps2xEnhanceDebugView() // FEAT-ENH2
{
    ps2xGfxInitLazy();
    return s_gfxEnhanceDebug.load();
}

void ps2xEnhanceSetDebugView(int view) // FEAT-ENH2
{
    ps2xGfxInitLazy();
    s_gfxEnhanceDebug.store((view >= 1 && view <= 13) ? view : 0); // FEAT-FSR1 FEAT-SCN2 FEAT-SCN7 FIX-SCN16 FEAT-BOUNCE FEAT-RELIEF FEAT-DOF1 FEAT-WATER1 FEAT-WATER3c FEAT-T14 FEAT-T21
}

bool ps2xEnhanceFgInputsOn() // FEAT-FSR1
{
    ps2xGfxInitLazy();
    return s_gfxFgInputs.load();
}

void ps2xEnhanceSetFgInputs(bool on) // FEAT-FSR1
{
    ps2xGfxInitLazy();
    s_gfxFgInputs.store(on);
}

int ps2xFramegenSetting() // FEAT-FSR2
{
    ps2xGfxInitLazy();
    return s_gfxFramegen.load();
}

void ps2xFramegenSetSetting(int mode) // FEAT-FSR2
{
    ps2xGfxInitLazy();
    s_gfxFramegen.store(mode == 1 ? 1 : 0);
}

bool ps2xFramegenWanted() // FEAT-FSR2
{
    ps2xGfxInitLazy();
    return s_gfxFramegenStartup;
}

void ps2xFramegenSetStatus(const char *status) // FEAT-FSR2
{
    std::lock_guard<std::mutex> lock(s_gfxFramegenMutex);
    s_gfxFramegenStatus = status ? status : "";
}

std::string ps2xFramegenStatus() // FEAT-FSR2
{
    std::lock_guard<std::mutex> lock(s_gfxFramegenMutex);
    return s_gfxFramegenStatus;
}

bool writeGraphicsKeysToIni(const std::vector<std::pair<std::string, std::string>> &targetKeys) // FEAT-T11: shared INI updater
{
    std::map<std::string, bool> keyReplaced;
    for (const auto &kv : targetKeys)
        keyReplaced[kv.first] = false;

    std::vector<std::string> lines;
    {
        std::ifstream in("ps2x.ini");
        if (in)
        {
            std::string l;
            while (std::getline(in, l))
            {
                if (!l.empty() && l.back() == '\r')
                    l.pop_back();
                lines.push_back(l);
            }
            in.close();
        }
    }

    std::vector<std::string> outLines;
    bool inGraphics = false;
    bool graphicsFound = false;
    bool missingKeysAppended = false;

    auto appendMissingKeys = [&]() {
        if (missingKeysAppended) return;
        missingKeysAppended = true;
        for (const auto &kv : targetKeys)
        {
            if (!keyReplaced[kv.first])
            {
                outLines.push_back(kv.first + " = " + kv.second);
            }
        }
    };

    for (size_t i = 0; i < lines.size(); ++i)
    {
        std::string line = lines[i];
        std::string trimmed = trim(line);

        if (!trimmed.empty() && trimmed[0] == '[')
        {
            size_t close = trimmed.find(']');
            std::string sec = (close != std::string::npos) ? lower(trim(trimmed.substr(1, close - 1))) : "";
            if (sec == "graphics")
            {
                inGraphics = true;
                graphicsFound = true;
                outLines.push_back(line);
                continue;
            }
            else if (inGraphics)
            {
                std::vector<std::string> trailingEmpty;
                while (!outLines.empty() && trim(outLines.back()).empty())
                {
                    trailingEmpty.push_back(outLines.back());
                    outLines.pop_back();
                }
                appendMissingKeys();
                while (!trailingEmpty.empty())
                {
                    outLines.push_back(trailingEmpty.back());
                    trailingEmpty.pop_back();
                }
                inGraphics = false;
                outLines.push_back(line);
                continue;
            }
        }

        if (inGraphics && !trimmed.empty() && trimmed[0] != '#' && trimmed[0] != ';')
        {
            size_t eq = trimmed.find('=');
            if (eq != std::string::npos)
            {
                std::string k = lower(trim(trimmed.substr(0, eq)));
                for (const auto &kv : targetKeys)
                {
                    if (kv.first == k)
                    {
                        line = kv.first + " = " + kv.second;
                        keyReplaced[kv.first] = true;
                        break;
                    }
                }
            }
        }

        outLines.push_back(line);
    }

    if (inGraphics && !missingKeysAppended)
    {
        std::vector<std::string> trailingEmpty;
        while (!outLines.empty() && trim(outLines.back()).empty())
        {
            trailingEmpty.push_back(outLines.back());
            outLines.pop_back();
        }
        appendMissingKeys();
        while (!trailingEmpty.empty())
        {
            outLines.push_back(trailingEmpty.back());
            trailingEmpty.pop_back();
        }
    }
    else if (!graphicsFound)
    {
        if (!outLines.empty() && !outLines.back().empty())
            outLines.push_back("");
        outLines.push_back("[graphics]");
        appendMissingKeys();
    }

    std::ofstream out("ps2x.ini");
    if (!out)
    {
        std::cerr << "[cfg] ini save failed" << std::endl;
        return false;
    }
    for (const auto &l : outLines)
    {
        out << l << "\n";
    }
    out.close();
    if (!out)
    {
        std::cerr << "[cfg] ini save failed" << std::endl;
        return false;
    }
    return true;
}

int ps2xTodMode() { ps2xGfxInitLazy(); return s_todMode.load(std::memory_order_relaxed); } // FEAT-T11
void ps2xTodSetMode(int mode) { ps2xGfxInitLazy(); s_todMode.store(mode < 0 ? 0 : (mode > 3 ? 3 : mode), std::memory_order_relaxed); }
float ps2xTodCycleMin() { ps2xGfxInitLazy(); return s_todCycleMin.load(std::memory_order_relaxed); }
void ps2xTodSetCycleMin(float mins) { ps2xGfxInitLazy(); s_todCycleMin.store(mins < 0.1f ? 0.1f : (mins > 1440.0f ? 1440.0f : mins), std::memory_order_relaxed); }
float ps2xTodRandDay() { ps2xGfxInitLazy(); return s_todRandDay.load(std::memory_order_relaxed); }
void ps2xTodSetRandDay(float frac) { ps2xGfxInitLazy(); s_todRandDay.store(frac < 0.0f ? 0.0f : (frac > 1.0f ? 1.0f : frac), std::memory_order_relaxed); }
float ps2xTodClockHour() { ps2xGfxInitLazy(); return s_todClockHour.load(std::memory_order_relaxed); }
void ps2xTodSetClockHour(float hour) {
    ps2xGfxInitLazy();
    float h = std::fmod(hour, 24.0f);
    if (h < 0.0f) h += 24.0f;
    s_todClockHour.store(h, std::memory_order_relaxed);
}
bool ps2xTodSaveConfig() { // FEAT-T11
    ps2xGfxInitLazy();
    char bCyc[32], bRnd[32], bClk[32];
    std::snprintf(bCyc, sizeof(bCyc), "%.3f", s_todCycleMin.load(std::memory_order_relaxed));
    std::snprintf(bRnd, sizeof(bRnd), "%.3f", s_todRandDay.load(std::memory_order_relaxed));
    std::snprintf(bClk, sizeof(bClk), "%.4f", s_todClockHour.load(std::memory_order_relaxed));
    const std::vector<std::pair<std::string, std::string>> todKeys = {
        {"tod_mode", std::to_string(s_todMode.load(std::memory_order_relaxed))},
        {"tod_cyclemin", bCyc},
        {"tod_randday", bRnd},
        {"tod_clockhour", bClk}};
    return writeGraphicsKeysToIni(todKeys);
}

int ps2xWeatherMode() { ps2xGfxInitLazy(); return s_weatherMode.load(std::memory_order_relaxed); } // FEAT-T12
void ps2xWeatherSetMode(int mode) { ps2xGfxInitLazy(); s_weatherMode.store(mode < 0 ? 0 : (mode > 2 ? 2 : mode), std::memory_order_relaxed); }
int ps2xWeatherType() { ps2xGfxInitLazy(); return s_weatherType.load(std::memory_order_relaxed); }
void ps2xWeatherSetType(int type) { ps2xGfxInitLazy(); s_weatherType.store(type < 0 ? 0 : (type > 4 ? 4 : type), std::memory_order_relaxed); }
float ps2xWeatherIntensity() { ps2xGfxInitLazy(); return s_weatherIntensity.load(std::memory_order_relaxed); }
void ps2xWeatherSetIntensity(float intensity) { ps2xGfxInitLazy(); s_weatherIntensity.store(intensity < 0.0f ? 0.0f : (intensity > 1.0f ? 1.0f : intensity), std::memory_order_relaxed); }
bool ps2xWeatherSaveConfig() { // FEAT-T12
    ps2xGfxInitLazy();
    char bInt[32];
    std::snprintf(bInt, sizeof(bInt), "%.3f", s_weatherIntensity.load(std::memory_order_relaxed));
    const std::vector<std::pair<std::string, std::string>> wKeys = {
        {"weather_mode", std::to_string(s_weatherMode.load(std::memory_order_relaxed))},
        {"weather_type", std::to_string(s_weatherType.load(std::memory_order_relaxed))},
        {"weather_intensity", bInt}};
    return writeGraphicsKeysToIni(wKeys);
}

bool ps2xGfxSaveIni(int renderScalePct, int vsyncMode, int fullscreen) // FIX-P1
{
    std::string aspectStr = "4:3";
    switch (ps2xGfxGetAspectMode())
    {
        case 0: aspectStr = "4:3"; break;
        case 1: aspectStr = "fill"; break;
        case 2: aspectStr = "16:9"; break;
        case 3: aspectStr = "16:10"; break;
        case 4: aspectStr = "native"; break;
        default: aspectStr = "4:3"; break;
    }

    std::string aspectMaxStr;
    float aMax = ps2xGfxGetAspectMax();
    if (aMax <= 0.0f)
    {
        aspectMaxStr = "none";
    }
    else if (std::abs(aMax - 21.0f / 9.0f) < 0.01f)
    {
        aspectMaxStr = "21:9";
    }
    else if (std::abs(aMax - 32.0f / 9.0f) < 0.01f)
    {
        aspectMaxStr = "32:9";
    }
    else if (std::abs(aMax - 16.0f / 9.0f) < 0.01f)
    {
        aspectMaxStr = "16:9";
    }
    else if (std::abs(aMax - 1.6f) < 0.01f)
    {
        aspectMaxStr = "16:10";
    }
    else if (std::abs(aMax - 4.0f / 3.0f) < 0.01f)
    {
        aspectMaxStr = "4:3";
    }
    else
    {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.4g", aMax);
        aspectMaxStr = buf;
    }

    std::string hudAnchorStr;
    float hSafe = ps2xGfxGetHudSafeAspect();
    if (hSafe <= 0.0f)
    {
        hudAnchorStr = "edge";
    }
    else if (std::abs(hSafe - 16.0f / 9.0f) < 0.01f)
    {
        hudAnchorStr = "16:9";
    }
    else if (std::abs(hSafe - 4.0f / 3.0f) < 0.01f)
    {
        hudAnchorStr = "4:3";
    }
    else
    {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "safe=%.4g", hSafe);
        hudAnchorStr = buf;
    }

    std::string vsyncStr = "on";
    switch (vsyncMode)
    {
        case 0: vsyncStr = "on"; break;
        case 1: vsyncStr = "mailbox"; break;
        case 2: vsyncStr = "off"; break;
        case 3: vsyncStr = "relaxed"; break;
        default: vsyncStr = "on"; break;
    }

    char bCyc[32], bRnd[32], bClk[32], bWInt[32];
    std::snprintf(bCyc, sizeof(bCyc), "%.3f", s_todCycleMin.load(std::memory_order_relaxed));
    std::snprintf(bRnd, sizeof(bRnd), "%.3f", s_todRandDay.load(std::memory_order_relaxed));
    std::snprintf(bClk, sizeof(bClk), "%.4f", s_todClockHour.load(std::memory_order_relaxed));
    std::snprintf(bWInt, sizeof(bWInt), "%.3f", s_weatherIntensity.load(std::memory_order_relaxed));
    const std::vector<std::pair<std::string, std::string>> targetKeys = {
        {"aspect", aspectStr},
        {"aspect_max", aspectMaxStr},
        {"hud_anchor", hudAnchorStr},
        {"render_scale", std::to_string(renderScalePct)},
        {"enhanced", ps2xEnhanceOn() ? "1" : "0"}, // FEAT-ENH1
        {"framegen", ps2xFramegenSetting() == 1 ? "fsr" : "off"}, // FEAT-FSR2
        {"vsync", vsyncStr},
        {"fullscreen", (fullscreen != 0) ? "1" : "0"},
        {"tod_mode", std::to_string(s_todMode.load(std::memory_order_relaxed))}, // FEAT-T11
        {"tod_cyclemin", bCyc}, // FEAT-T11
        {"tod_randday", bRnd}, // FEAT-T11
        {"tod_clockhour", bClk}, // FEAT-T11
        {"weather_mode", std::to_string(s_weatherMode.load(std::memory_order_relaxed))}, // FEAT-T12
        {"weather_type", std::to_string(s_weatherType.load(std::memory_order_relaxed))}, // FEAT-T12
        {"weather_intensity", bWInt} // FEAT-T12
    };

    std::map<std::string, bool> keyReplaced;
    for (const auto &kv : targetKeys)
        keyReplaced[kv.first] = false;

    std::vector<std::string> lines;
    {
        std::ifstream in("ps2x.ini");
        if (in)
        {
            std::string l;
            while (std::getline(in, l))
            {
                if (!l.empty() && l.back() == '\r')
                    l.pop_back();
                lines.push_back(l);
            }
            in.close();
        }
    }

    std::vector<std::string> outLines;
    bool inGraphics = false;
    bool graphicsFound = false;
    bool missingKeysAppended = false;

    auto appendMissingKeys = [&]() {
        if (missingKeysAppended) return;
        missingKeysAppended = true;
        for (const auto &kv : targetKeys)
        {
            if (!keyReplaced[kv.first])
            {
                outLines.push_back(kv.first + " = " + kv.second);
                keyReplaced[kv.first] = true;
            }
        }
    };

    for (size_t i = 0; i < lines.size(); ++i)
    {
        std::string line = lines[i];
        std::string trimmed = trim(line);

        if (!trimmed.empty() && trimmed[0] == '[')
        {
            size_t e = trimmed.find(']');
            std::string sec = lower(trim(trimmed.substr(1, (e == std::string::npos) ? std::string::npos : e - 1)));
            if (sec == "graphics")
            {
                inGraphics = true;
                graphicsFound = true;
                outLines.push_back(line);
                continue;
            }
            else if (inGraphics)
            {
                std::vector<std::string> trailingEmpty;
                while (!outLines.empty() && trim(outLines.back()).empty())
                {
                    trailingEmpty.push_back(outLines.back());
                    outLines.pop_back();
                }
                appendMissingKeys();
                while (!trailingEmpty.empty())
                {
                    outLines.push_back(trailingEmpty.back());
                    trailingEmpty.pop_back();
                }
                inGraphics = false;
                outLines.push_back(line);
                continue;
            }
        }

        if (inGraphics && !trimmed.empty() && trimmed[0] != '#' && trimmed[0] != ';')
        {
            size_t eq = trimmed.find('=');
            if (eq != std::string::npos)
            {
                std::string k = lower(trim(trimmed.substr(0, eq)));
                for (const auto &kv : targetKeys)
                {
                    if (kv.first == k)
                    {
                        line = kv.first + " = " + kv.second;
                        keyReplaced[kv.first] = true;
                        break;
                    }
                }
            }
        }

        outLines.push_back(line);
    }

    if (inGraphics && !missingKeysAppended)
    {
        std::vector<std::string> trailingEmpty;
        while (!outLines.empty() && trim(outLines.back()).empty())
        {
            trailingEmpty.push_back(outLines.back());
            outLines.pop_back();
        }
        appendMissingKeys();
        while (!trailingEmpty.empty())
        {
            outLines.push_back(trailingEmpty.back());
            trailingEmpty.pop_back();
        }
    }
    else if (!graphicsFound)
    {
        if (!outLines.empty() && !outLines.back().empty())
            outLines.push_back("");
        outLines.push_back("[graphics]");
        appendMissingKeys();
    }

    std::ofstream out("ps2x.ini");
    if (!out)
    {
        std::cerr << "[cfg] ini save failed" << std::endl;
        return false;
    }
    for (const auto &l : outLines)
    {
        out << l << "\n";
    }
    out.close();
    if (!out)
    {
        std::cerr << "[cfg] ini save failed" << std::endl;
        return false;
    }
    std::cerr << "[cfg] ini saved" << std::endl;
    return true;
}

namespace
{
std::mutex s_padDeviceMutex;
std::once_flag s_padDeviceOnce;
std::string s_padDevice = "auto";

std::string readIniKeyDirect(const char *sectionName, const char *keyName)
{
    std::ifstream in("ps2x.ini");
    if (!in)
        return {};
    std::string line, sec;
    const std::string targetSec = lower(sectionName);
    const std::string targetKey = lower(keyName);
    while (std::getline(in, line))
    {
        std::string t = trim(line);
        if (t.empty() || t[0] == '#' || t[0] == ';')
            continue;
        if (t[0] == '[')
        {
            size_t e = t.find(']');
            sec = lower(trim(t.substr(1, e == std::string::npos ? std::string::npos : e - 1)));
            continue;
        }
        if (sec != targetSec)
            continue;
        size_t eq = t.find('=');
        if (eq == std::string::npos)
            continue;
        if (lower(trim(t.substr(0, eq))) == targetKey)
            return trim(t.substr(eq + 1));
    }
    return {};
}

bool writeIniKey(const char *sectionName, const char *keyName, const std::string &value)
{
    const std::string targetSec = lower(sectionName);
    const std::string targetKey = lower(keyName);
    std::vector<std::string> lines;
    {
        std::ifstream in("ps2x.ini");
        if (in)
        {
            std::string l;
            while (std::getline(in, l))
            {
                if (!l.empty() && l.back() == '\r')
                    l.pop_back();
                lines.push_back(l);
            }
        }
    }

    std::vector<std::string> outLines;
    bool inSection = false;
    bool sectionFound = false;
    bool keyReplaced = false;

    for (const std::string &origLine : lines)
    {
        std::string line = origLine;
        std::string trimmed = trim(line);

        if (!trimmed.empty() && trimmed[0] == '[')
        {
            size_t close = trimmed.find(']');
            std::string sec = (close != std::string::npos) ? lower(trim(trimmed.substr(1, close - 1))) : "";
            if (sec == targetSec)
            {
                inSection = true;
                sectionFound = true;
                outLines.push_back(line);
                continue;
            }
            else if (inSection)
            {
                if (!keyReplaced)
                {
                    std::vector<std::string> trailingEmpty;
                    while (!outLines.empty() && trim(outLines.back()).empty())
                    {
                        trailingEmpty.push_back(outLines.back());
                        outLines.pop_back();
                    }
                    outLines.push_back(std::string(keyName) + " = " + value);
                    keyReplaced = true;
                    while (!trailingEmpty.empty())
                    {
                        outLines.push_back(trailingEmpty.back());
                        trailingEmpty.pop_back();
                    }
                }
                inSection = false;
                outLines.push_back(line);
                continue;
            }
        }

        if (inSection && !trimmed.empty() && trimmed[0] != '#' && trimmed[0] != ';')
        {
            size_t eq = trimmed.find('=');
            if (eq != std::string::npos && lower(trim(trimmed.substr(0, eq))) == targetKey)
            {
                line = std::string(keyName) + " = " + value;
                keyReplaced = true;
            }
        }

        outLines.push_back(line);
    }

    if (inSection && !keyReplaced)
    {
        std::vector<std::string> trailingEmpty;
        while (!outLines.empty() && trim(outLines.back()).empty())
        {
            trailingEmpty.push_back(outLines.back());
            outLines.pop_back();
        }
        outLines.push_back(std::string(keyName) + " = " + value);
        keyReplaced = true;
        while (!trailingEmpty.empty())
        {
            outLines.push_back(trailingEmpty.back());
            trailingEmpty.pop_back();
        }
    }
    else if (!sectionFound)
    {
        if (!outLines.empty() && !outLines.back().empty())
            outLines.push_back("");
        outLines.push_back(std::string("[") + sectionName + "]");
        outLines.push_back(std::string(keyName) + " = " + value);
    }

    std::ofstream out("ps2x.ini");
    if (!out)
        return false;
    for (const auto &l : outLines)
        out << l << "\n";
    out.close();
    return static_cast<bool>(out);
}

void ps2xPadDeviceInitLazy()
{
    std::call_once(s_padDeviceOnce, []() {
        ps2xLoadConfig();
        std::string val;
        if (const char *env = std::getenv("PS2X_PAD_DEVICE"); env && env[0])
        {
            val = trim(env);
        }
        else
        {
            val = readIniKeyDirect("input", "pad_device");
            if (val.empty())
                val = readIniKeyDirect("graphics", "pad_device");
        }
        if (val.empty())
            val = "auto";
        std::lock_guard<std::mutex> lock(s_padDeviceMutex);
        s_padDevice = val;
    });
}
} // namespace

std::string ps2xPadDevice()
{
    ps2xPadDeviceInitLazy();
    std::lock_guard<std::mutex> lock(s_padDeviceMutex);
    return s_padDevice;
}

bool ps2xPadSetDevice(const std::string &device)
{
    ps2xPadDeviceInitLazy();
    const std::string clean = device.empty() ? std::string("auto") : device;
    {
        std::lock_guard<std::mutex> lock(s_padDeviceMutex);
        s_padDevice = clean;
    }
    return writeIniKey("input", "pad_device", clean);
}
