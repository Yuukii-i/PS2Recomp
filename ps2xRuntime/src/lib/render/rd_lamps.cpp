// FEAT-LAMP
#include "rd_lamps.h"
#include "rd_enhance.h" // FEAT-BEAMSUN
#include "rd_emitters.h" // FEAT-T115

#include <algorithm> // FEAT-COLOR
#include <atomic> // FEAT-T113
#include <cctype>
#include <chrono> // FEAT-T115b
#include <cmath> // FEAT-BEAM
#include <cstdio>
#include <cstdlib>
#include <cstring> // FEAT-COLOR
#include <filesystem>
#include <fstream>
#include <mutex>

extern void ps2xSafeLog(const char *fmt, ...);
#if defined(PS2X_HAS_SDL3)
extern void ps2xEmitPickSet(bool on); // FEAT-T112 FEAT-T113
#endif
std::atomic<int> g_rdActiveTool{0}; // FEAT-T113: 0=None, 1=Lamps, 2=Fog, 3=Grass, 4=Beam, 5=EmitterPick

namespace
{
std::mutex g_lampsMutex;
std::vector<RdLamp> g_lamps;
int g_selected = -1;
std::vector<RdAttachedLamp> g_attachedLamps; // FEAT-T4
int g_selectedAttached = -1;                 // FEAT-T4
std::vector<RdClone> g_clones;               // FEAT-T5
int g_selectedClone = -1;                    // FEAT-T5
bool g_clonesUnsaved = false;                // FEAT-T5
bool g_clonesFileExists = false;             // FEAT-T5
std::filesystem::file_time_type g_clonesFileMtime{}; // FEAT-T5
std::vector<RdEmitterEntry> g_emitters;      // FEAT-T115
bool g_emittersUnsaved = false;              // FEAT-T115
std::atomic<bool> g_emittersLoaded{false};   // FEAT-T115
std::atomic<bool> g_emittersHasEnabled{false}; // FEAT-T115
std::vector<RdBeam> g_beams; // FEAT-BEAM
int g_selectedBeam = -1;     // FEAT-BEAM
bool g_showBeams = true;     // FEAT-BEAM
RdBeamDraft g_beamDraft;     // FEAT-BEAMDRAFT
std::vector<RdPuff> g_puffs; // FEAT-MIST
RdMistBrush g_brush;         // FEAT-MIST
std::vector<RdGrassStroke> g_grassStrokes; // FEAT-GRASS
RdGrassBrush g_grassBrush;                 // FEAT-GRASS
uint64_t g_grassGen = 0;                   // FEAT-GRASS
uint32_t g_grassNextSeed = 1u;             // FEAT-GRASS
bool g_ctrlDown = false;     // FEAT-MIST
bool g_altDown = false;      // FEAT-COLOR
bool g_highlightMist = false; // FEAT-AIDS
bool g_areaMode = false;      // FEAT-AREA
std::vector<float> g_areaPts; // FEAT-AREA
bool g_areaFillPending = false; // FEAT-AREA
bool g_unsaved = false;
std::string g_stage;
std::string g_filePath;
bool g_fileExists = false;
std::filesystem::file_time_type g_fileMtime{};

float g_placeHeight = 30.0f; // FEAT-PICK
bool g_ptrValid = false;     // FEAT-PICK
float g_ptrU = 0.0f;         // FEAT-PICK
float g_ptrV = 0.0f;         // FEAT-PICK
bool g_lmbHeld = false;      // FEAT-PICK
bool g_lmbPressedEdge = false;  // FEAT-PICK
bool g_lmbReleasedEdge = false; // FEAT-PICK

struct RdUndoState // FEAT-UNDO
{
    std::vector<RdLamp> lamps;
    int selected = -1;
    std::vector<RdBeam> beams;
    int selectedBeam = -1;
    std::vector<RdPuff> puffs;
    std::vector<RdGrassStroke> grassStrokes; // FEAT-GRASS
};

constexpr size_t kRdMaxUndo = 64u; // FEAT-UNDO
std::vector<RdUndoState> g_undoStack; // FEAT-UNDO
std::vector<RdUndoState> g_redoStack; // FEAT-UNDO
bool g_inUndoGroup = false;           // FEAT-UNDO
RdUndoState g_pendingUndoState;       // FEAT-UNDO

bool lampEqual(const RdLamp &a, const RdLamp &b) // FEAT-UNDO FEAT-T1 FEAT-T2
{
    return a.pos[0] == b.pos[0] && a.pos[1] == b.pos[1] && a.pos[2] == b.pos[2] &&
           a.color[0] == b.color[0] && a.color[1] == b.color[1] && a.color[2] == b.color[2] &&
           a.intensity == b.intensity && a.radius == b.radius &&
           a.glow == b.glow && a.glowSize == b.glowSize && a.flicker == b.flicker &&
           a.type == b.type && a.yaw == b.yaw && a.pitch == b.pitch &&
           a.coneAngle == b.coneAngle && a.softness == b.softness &&
           a.width == b.width && a.height == b.height && a.showBeam == b.showBeam &&
           a.anim == b.anim && a.animSpeed == b.animSpeed && a.animAmount == b.animAmount &&
           a.animSeed == b.animSeed && a.color2[0] == b.color2[0] &&
           a.color2[1] == b.color2[1] && a.color2[2] == b.color2[2];
}

bool beamEqual(const RdBeam &a, const RdBeam &b) // FEAT-UNDO
{
    return a.pos[0] == b.pos[0] && a.pos[1] == b.pos[1] && a.pos[2] == b.pos[2] &&
           a.dir[0] == b.dir[0] && a.dir[1] == b.dir[1] && a.dir[2] == b.dir[2] &&
           a.length == b.length && a.width == b.width && a.spread == b.spread &&
           a.color[0] == b.color[0] && a.color[1] == b.color[1] && a.color[2] == b.color[2] &&
           a.intensity == b.intensity && a.fromSun == b.fromSun; // FEAT-BEAMSUN
}

bool puffEqual(const RdPuff &a, const RdPuff &b) // FEAT-UNDO
{
    return a.pos[0] == b.pos[0] && a.pos[1] == b.pos[1] && a.pos[2] == b.pos[2] &&
           a.radius == b.radius && a.height == b.height && a.density == b.density &&
           a.color[0] == b.color[0] && a.color[1] == b.color[1] && a.color[2] == b.color[2];
}

bool grassEqual(const RdGrassStroke &a, const RdGrassStroke &b) // FEAT-GRASS FEAT-GRASS2 FEAT-GRASS3 FEAT-SHAPE FEAT-AREA
{
    return a.isMod == b.isMod && a.isArea == b.isArea && a.areaPts == b.areaPts &&
           a.pos[0] == b.pos[0] && a.pos[1] == b.pos[1] && a.pos[2] == b.pos[2] &&
           a.normal[0] == b.normal[0] && a.normal[1] == b.normal[1] && a.normal[2] == b.normal[2] &&
           a.radius == b.radius && a.height == b.height && a.edgeHeight == b.edgeHeight &&
           a.softEdge == b.softEdge && a.density == b.density &&
           a.color[0] == b.color[0] && a.color[1] == b.color[1] && a.color[2] == b.color[2] &&
           a.seed == b.seed && a.tool == b.tool && a.strength == b.strength &&
           a.refY == b.refY && a.maxSlopeDeg == b.maxSlopeDeg && a.heightRange == b.heightRange &&
           a.noStack == b.noStack && a.shape == b.shape && a.angle == b.angle && a.aspect == b.aspect; // FEAT-AIDS FEAT-SHAPE
}

bool statesEqual(const RdUndoState &a, const RdUndoState &b) // FEAT-UNDO
{
    if (a.selected != b.selected || a.selectedBeam != b.selectedBeam)
        return false;
    if (a.lamps.size() != b.lamps.size() || a.beams.size() != b.beams.size() ||
        a.puffs.size() != b.puffs.size() || a.grassStrokes.size() != b.grassStrokes.size())
        return false;
    for (size_t i = 0; i < a.lamps.size(); ++i)
        if (!lampEqual(a.lamps[i], b.lamps[i])) return false;
    for (size_t i = 0; i < a.beams.size(); ++i)
        if (!beamEqual(a.beams[i], b.beams[i])) return false;
    for (size_t i = 0; i < a.puffs.size(); ++i)
        if (!puffEqual(a.puffs[i], b.puffs[i])) return false;
    for (size_t i = 0; i < a.grassStrokes.size(); ++i)
        if (!grassEqual(a.grassStrokes[i], b.grassStrokes[i])) return false;
    return true;
}

RdUndoState captureStateLocked() // FEAT-UNDO
{
    RdUndoState st;
    st.lamps = g_lamps;
    st.selected = g_selected;
    st.beams = g_beams;
    st.selectedBeam = g_selectedBeam;
    st.puffs = g_puffs;
    st.grassStrokes = g_grassStrokes;
    return st;
}

void applyStateLocked(const RdUndoState &st) // FEAT-UNDO
{
    g_lamps = st.lamps;
    g_selected = st.selected;
    g_beams = st.beams;
    g_selectedBeam = st.selectedBeam;
    g_puffs = st.puffs;
    g_grassStrokes = st.grassStrokes;
    ++g_grassGen;
}

void pushUndoStateLocked(RdUndoState st) // FEAT-UNDO
{
    if (g_undoStack.size() >= kRdMaxUndo)
        g_undoStack.erase(g_undoStack.begin());
    g_undoStack.push_back(std::move(st));
    g_redoStack.clear();
}

void recordUndoBeforeChangeLocked() // FEAT-UNDO
{
    if (!g_inUndoGroup)
        pushUndoStateLocked(captureStateLocked());
}

std::filesystem::path getLampsDir()
{
    const char *envDir = std::getenv("PS2X_ENH_DIR");
    if (envDir && envDir[0] != '\0')
        return std::filesystem::path(envDir);
    return std::filesystem::path("enhanced/levels");
}

std::string trimStr(const std::string &s)
{
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a])))
        ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1])))
        --b;
    return s.substr(a, b - a);
}

void parseColorGridSuffix(const char *s, RdGrassStroke &g) // FEAT-COLOR FEAT-GRASSPRESET
{
    if (!s || *s != ',')
        return;
    ++s;
    int cg = 0, skip = 0;
    float ms = 1.0f, rr = 0.0f, rg = 0.0f, rb = 0.0f, tol = 0.25f;
    int consumed = 0;
    if (std::sscanf(s, "%d,%f,%d,%f,%f,%f,%f,%n", &cg, &ms, &skip, &rr, &rg, &rb, &tol, &consumed) < 7 || consumed <= 0)
    {
        g.preset = std::clamp(std::atoi(s), 0, 2); // FEAT-GRASSPRESET: trailing ,preset without color grid
        return;
    }
    const char *hex = s + consumed;
    auto hexNib = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
        if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
        return -1;
    };
    float tmpGrid[64][3]{};
    for (int i = 0; i < 64; ++i)
    {
        for (int c = 0; c < 3; ++c)
        {
            const int hi = hexNib(hex[i * 6 + c * 2]);
            const int lo = hexNib(hex[i * 6 + c * 2 + 1]);
            if (hi < 0 || lo < 0)
                return;
            tmpGrid[i][c] = static_cast<float>((hi << 4) | lo) / 255.0f;
        }
    }
    g.hasColorGrid = true;
    g.matchGround = (cg != 0);
    g.matchStrength = ms;
    g.skipOtherGround = (skip != 0);
    g.refColor[0] = rr;
    g.refColor[1] = rg;
    g.refColor[2] = rb;
    g.skipTolerance = tol;
    std::memcpy(g.colorGrid, tmpGrid, sizeof(tmpGrid));
    const char *afterHex = hex + 64 * 6;
    if (*afterHex == ',') // FEAT-GRASSPRESET
        g.preset = std::clamp(std::atoi(afterHex + 1), 0, 2);
}

void writeColorGridSuffix(std::ostream &f, const RdGrassStroke &g) // FEAT-COLOR FEAT-GRASSPRESET
{
    if (g.hasColorGrid)
    {
        char hdr[128];
        std::snprintf(hdr, sizeof(hdr), ",%d,%.3f,%d,%.4f,%.4f,%.4f,%.3f,",
                      g.matchGround ? 1 : 0, g.matchStrength, g.skipOtherGround ? 1 : 0,
                      g.refColor[0], g.refColor[1], g.refColor[2], g.skipTolerance);
        f << hdr;
        static const char kHex[] = "0123456789ABCDEF";
        char hex[64 * 6 + 1];
        for (int i = 0; i < 64; ++i)
        {
            for (int c = 0; c < 3; ++c)
            {
                const int v = std::clamp(static_cast<int>(std::round(g.colorGrid[i][c] * 255.0f)), 0, 255);
                hex[i * 6 + c * 2] = kHex[(v >> 4) & 0xF];
                hex[i * 6 + c * 2 + 1] = kHex[v & 0xF];
            }
        }
        hex[64 * 6] = '\0';
        f << hex;
    }
    f << ',' << std::clamp(g.preset, 0, 2); // FEAT-GRASSPRESET
}

void loadLampsLocked(const std::filesystem::path &path)
{
    g_lamps.clear();
    g_attachedLamps.clear(); // FEAT-T4
    g_selectedAttached = -1; // FEAT-T4
    g_beams.clear(); // FEAT-BEAM
    g_beamDraft = RdBeamDraft{}; // FEAT-BEAMDRAFT
    g_puffs.clear(); // FEAT-MIST
    g_grassStrokes.clear(); // FEAT-GRASS
    ++g_grassGen; // FEAT-GRASS
    g_undoStack.clear(); // FEAT-UNDO
    g_redoStack.clear(); // FEAT-UNDO
    g_inUndoGroup = false; // FEAT-UNDO
    g_filePath = path.string();

    std::error_code ec;
    g_fileExists = !path.empty() && std::filesystem::exists(path, ec);
    g_fileMtime = g_fileExists ? std::filesystem::last_write_time(path, ec) : std::filesystem::file_time_type{};

    if (g_fileExists)
    {
        std::ifstream f(path);
        std::string line;
        while (std::getline(f, line))
        {
            std::string t = trimStr(line);
            if (t.empty() || t[0] == '#' || t[0] == ';')
                continue;
            const size_t eq = t.find('=');
            if (eq == std::string::npos)
                continue;
            const std::string key = trimStr(t.substr(0, eq));
            const std::string val = trimStr(t.substr(eq + 1));
            if (key == "lamp" && g_lamps.size() < kRdMaxLamps)
            {
                RdLamp l;
                int showBeamInt = 0;
                const int n = std::sscanf(val.c_str(), "%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%d,%f,%f,%f,%f,%f,%f,%d,%d,%f,%f,%f,%f,%f,%f",
                                          &l.pos[0], &l.pos[1], &l.pos[2],
                                          &l.color[0], &l.color[1], &l.color[2],
                                          &l.intensity, &l.radius,
                                          &l.glow, &l.glowSize, &l.flicker, // FEAT-GLOW
                                          &l.type, &l.yaw, &l.pitch, &l.coneAngle,
                                          &l.softness, &l.width, &l.height, &showBeamInt, // FEAT-T1
                                          &l.anim, &l.animSpeed, &l.animAmount, &l.animSeed,
                                          &l.color2[0], &l.color2[1], &l.color2[2]); // FEAT-T2
                if (n >= 8)
                {
                    if (n < 11) // FEAT-GLOW: old 8-value lines keep defaults
                    {
                        l.glow = 0.4f;
                        l.glowSize = 40.0f;
                        l.flicker = 0.0f;
                    }
                    if (n < 12) // FEAT-T1: old 8/11-value lines load as point lights
                    {
                        l.type = kLampPoint;
                        l.yaw = 0.0f;
                        l.pitch = -45.0f;
                        l.coneAngle = 60.0f;
                        l.softness = 0.35f;
                        l.width = 80.0f;
                        l.height = 80.0f;
                        l.showBeam = false;
                    }
                    else
                    {
                        l.type = std::clamp(l.type, static_cast<int>(kLampPoint), static_cast<int>(kLampRect));
                        l.showBeam = (n >= 19) ? (showBeamInt != 0) : false;
                    }
                    if (n < 20) // FEAT-T2: missing animation fields default to steady
                    {
                        l.anim = kLampAnimSteady;
                        l.animSpeed = 1.0f;
                        l.animAmount = 0.5f;
                        l.animSeed = 0.0f;
                        l.color2[0] = 0.45f;
                        l.color2[1] = 0.75f;
                        l.color2[2] = 1.0f;
                    }
                    else
                    {
                        l.anim = std::clamp(l.anim, static_cast<int>(kLampAnimSteady), static_cast<int>(kLampAnimStrobe));
                        if (n < 26)
                        {
                            l.color2[0] = 0.45f;
                            l.color2[1] = 0.75f;
                            l.color2[2] = 1.0f;
                        }
                    }
                    l.nightOnly = (val.find("night=1") != std::string::npos); // FEAT-T10
                    g_lamps.push_back(l);
                }
            }
            else if (key == "attach") // FEAT-T4: attach=<pattern>|ox,oy,oz,r,g,b,intensity,radius,...
            {
                const size_t bar = val.find('|');
                if (bar != std::string::npos)
                {
                    RdAttachedLamp al;
                    al.pattern = trimStr(val.substr(0, bar));
                    const std::string rest = val.substr(bar + 1u);
                    int showBeamInt = 0;
                    const int n = std::sscanf(rest.c_str(), "%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%d,%f,%f,%f,%f,%f,%f,%d,%d,%f,%f,%f,%f,%f,%f",
                                              &al.offset[0], &al.offset[1], &al.offset[2],
                                              &al.color[0], &al.color[1], &al.color[2],
                                              &al.intensity, &al.radius,
                                              &al.glow, &al.glowSize, &al.flicker,
                                              &al.type, &al.yaw, &al.pitch, &al.coneAngle,
                                              &al.softness, &al.width, &al.height, &showBeamInt,
                                              &al.anim, &al.animSpeed, &al.animAmount, &al.animSeed,
                                              &al.color2[0], &al.color2[1], &al.color2[2]);
                    if (!al.pattern.empty() && n >= 8)
                    {
                        if (n < 11) { al.glow = 0.4f; al.glowSize = 40.0f; al.flicker = 0.0f; }
                        if (n >= 12)
                        {
                            al.type = std::clamp(al.type, static_cast<int>(kLampPoint), static_cast<int>(kLampRect));
                            al.showBeam = (n >= 19) ? (showBeamInt != 0) : false;
                        }
                        if (n >= 20)
                        {
                            al.anim = std::clamp(al.anim, static_cast<int>(kLampAnimSteady), static_cast<int>(kLampAnimStrobe));
                            if (n < 26) { al.color2[0] = 0.45f; al.color2[1] = 0.75f; al.color2[2] = 1.0f; }
                        }
                        al.nightOnly = (rest.find("night=1") != std::string::npos); // FEAT-T10
                        g_attachedLamps.push_back(std::move(al));
                    }
                }
            }
            else if (key == "beam" && g_beams.size() < kRdMaxBeams) // FEAT-BEAM FEAT-BEAMSUN
            {
                RdBeam b;
                int fromSunInt = 0;
                const int nRead = std::sscanf(val.c_str(), "%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%d",
                                              &b.pos[0], &b.pos[1], &b.pos[2],
                                              &b.dir[0], &b.dir[1], &b.dir[2],
                                              &b.length, &b.width, &b.spread,
                                              &b.color[0], &b.color[1], &b.color[2],
                                              &b.intensity, &fromSunInt);
                if (nRead >= 13)
                {
                    b.fromSun = (nRead >= 14 && fromSunInt != 0);
                    const float dl = std::sqrt(b.dir[0] * b.dir[0] + b.dir[1] * b.dir[1] + b.dir[2] * b.dir[2]);
                    if (dl > 1e-6f)
                    {
                        b.dir[0] /= dl; b.dir[1] /= dl; b.dir[2] /= dl;
                        g_beams.push_back(b);
                    }
                }
            }
            else if (key == "puff" && g_puffs.size() < kRdMaxPuffs) // FEAT-MIST
            {
                RdPuff p;
                if (std::sscanf(val.c_str(), "%f,%f,%f,%f,%f,%f,%f,%f,%f",
                                &p.pos[0], &p.pos[1], &p.pos[2],
                                &p.radius, &p.height, &p.density,
                                &p.color[0], &p.color[1], &p.color[2]) == 9)
                {
                    g_puffs.push_back(p);
                }
            }
            else if (key == "grass" && g_grassStrokes.size() < kRdMaxGrassStrokes) // FEAT-GRASS FEAT-GRASS2 FEAT-GRASS3 FEAT-AIDS FEAT-SHAPE
            {
                RdGrassStroke g;
                int noStackInt = 0;
                int consumed = 0; // FEAT-COLOR
                const int n = std::sscanf(val.c_str(), "%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%u,%f,%f,%f,%f,%f,%d,%d,%f,%f%n",
                                          &g.pos[0], &g.pos[1], &g.pos[2],
                                          &g.normal[0], &g.normal[1], &g.normal[2],
                                          &g.radius, &g.height, &g.density,
                                          &g.color[0], &g.color[1], &g.color[2],
                                          &g.seed, &g.edgeHeight, &g.softEdge,
                                          &g.refY, &g.maxSlopeDeg, &g.heightRange, &noStackInt,
                                          &g.shape, &g.angle, &g.aspect, &consumed);
                if (n >= 13)
                {
                    if (n < 15) // existing 13-value lines: edge = centre, soft = 0
                    {
                        g.edgeHeight = g.height;
                        g.softEdge = 0.0f;
                    }
                    if (n < 18) // old 13/15-value lines: no slope/height limit
                    {
                        g.refY = g.pos[1];
                        g.maxSlopeDeg = 90.0f;
                        g.heightRange = 1e9f;
                    }
                    g.noStack = (n >= 19) ? (noStackInt != 0) : false;
                    if (n < 22)
                    {
                        g.shape = kBrushCircle;
                        g.angle = 0.0f;
                        g.aspect = 1.0f;
                    }
                    if (n >= 22 && consumed > 0) // FEAT-COLOR
                    {
                        parseColorGridSuffix(val.c_str() + consumed, g);
                        if (g.hasColorGrid)
                        {
                            g.colorMinX = g.pos[0] - g.radius;
                            g.colorMaxX = g.pos[0] + g.radius;
                            g.colorMinZ = g.pos[2] - g.radius;
                            g.colorMaxZ = g.pos[2] + g.radius;
                        }
                    }
                    g.isMod = false;
                    g.tool = kGrassPlant;
                    g_grassStrokes.push_back(g);
                    if (g.seed >= g_grassNextSeed)
                        g_grassNextSeed = g.seed + 1u;
                }
            }
            else if (key == "gmod" && g_grassStrokes.size() < kRdMaxGrassStrokes) // FEAT-GRASS2 FEAT-SHAPE
            {
                RdGrassStroke g;
                const int n = std::sscanf(val.c_str(), "%f,%f,%f,%f,%d,%f,%f,%f,%f,%d,%f,%f",
                                          &g.pos[0], &g.pos[1], &g.pos[2],
                                          &g.radius, &g.tool, &g.strength,
                                          &g.color[0], &g.color[1], &g.color[2],
                                          &g.shape, &g.angle, &g.aspect);
                if (n >= 9)
                {
                    if (n < 12)
                    {
                        g.shape = kBrushCircle;
                        g.angle = 0.0f;
                        g.aspect = 1.0f;
                    }
                    g.isMod = true;
                    g.seed = g_grassNextSeed++;
                    g_grassStrokes.push_back(g);
                }
            }
            else if (key == "garea" && g_grassStrokes.size() < kRdMaxGrassStrokes) // FEAT-AREA
            {
                const char *cur = val.c_str();
                char *endp = nullptr;
                const long nPtsL = std::strtol(cur, &endp, 10);
                if (endp != cur && nPtsL >= 3 && nPtsL <= static_cast<long>(kRdMaxAreaPoints))
                {
                    RdGrassStroke g;
                    g.isArea = true;
                    g.tool = kGrassPlant;
                    const size_t nPts = static_cast<size_t>(nPtsL);
                    g.areaPts.resize(nPts * 3u);
                    bool ok = true;
                    cur = endp;
                    for (size_t i = 0; i < nPts * 3u; ++i)
                    {
                        if (*cur == ',') ++cur;
                        g.areaPts[i] = std::strtof(cur, &endp);
                        if (endp == cur) { ok = false; break; }
                        cur = endp;
                    }
                    if (ok)
                    {
                        if (*cur == ',') ++cur;
                        int noStackInt = 0;
                        int stayLevelInt = 1; // FEAT-AREA2
                        float refY = 0.0f;
                        int consumed = 0; // FEAT-COLOR
                        const int parsed = std::sscanf(cur, "%f,%f,%f,%f,%f,%f,%f,%u,%f,%f,%d,%d,%f%n",
                                                       &g.height, &g.edgeHeight, &g.softEdge, &g.density,
                                                       &g.color[0], &g.color[1], &g.color[2],
                                                       &g.seed, &g.maxSlopeDeg, &g.heightRange, &noStackInt,
                                                       &stayLevelInt, &refY, &consumed);
                        if (parsed >= 11)
                        {
                            g.noStack = (noStackInt != 0);
                            if (parsed >= 13) // FEAT-AREA2
                            {
                                g.areaLegacyRange = false;
                                g.stayLevel = (stayLevelInt != 0);
                                g.refY = refY;
                                if (consumed > 0) // FEAT-COLOR
                                {
                                    parseColorGridSuffix(cur + consumed, g);
                                    if (g.hasColorGrid)
                                    {
                                        float minX = 1e30f, maxX = -1e30f, minZ = 1e30f, maxZ = -1e30f;
                                        for (size_t k = 0; k < nPts; ++k)
                                        {
                                            minX = std::min(minX, g.areaPts[k * 3u + 0u]);
                                            maxX = std::max(maxX, g.areaPts[k * 3u + 0u]);
                                            minZ = std::min(minZ, g.areaPts[k * 3u + 2u]);
                                            maxZ = std::max(maxZ, g.areaPts[k * 3u + 2u]);
                                        }
                                        g.colorMinX = minX; g.colorMaxX = maxX;
                                        g.colorMinZ = minZ; g.colorMaxZ = maxZ;
                                    }
                                }
                            }
                            else
                            {
                                g.areaLegacyRange = true;
                                g.stayLevel = true;
                            }
                            g_grassStrokes.push_back(std::move(g));
                            if (g.seed >= g_grassNextSeed)
                                g_grassNextSeed = g.seed + 1u;
                        }
                    }
                }
            }
        }
    }

    g_selected = g_lamps.empty() ? -1 : 0;
    g_selectedBeam = g_beams.empty() ? -1 : 0; // FEAT-BEAM
    g_unsaved = false;
    ps2xSafeLog("[lamp] loaded n=%zu beams=%zu puffs=%zu grass=%zu file=%s\n",
                g_lamps.size(), g_beams.size(), g_puffs.size(), g_grassStrokes.size(), g_filePath.c_str());
}

void loadClonesLocked(const std::filesystem::path &path) // FEAT-T5
{
    g_clones.clear();
    g_selectedClone = -1;
    g_clonesUnsaved = false;
    std::error_code ec;
    g_clonesFileExists = !path.empty() && std::filesystem::exists(path, ec);
    g_clonesFileMtime = g_clonesFileExists ? std::filesystem::last_write_time(path, ec) : std::filesystem::file_time_type{};
    if (!g_clonesFileExists)
        return;

    std::ifstream f(path);
    std::string line;
    RdClone cur;
    bool inClone = false;
    auto flushClone = [&]() {
        if (inClone && !cur.source.empty() && g_clones.size() < kRdMaxClones)
            g_clones.push_back(cur);
        cur = RdClone{};
        inClone = false;
    };
    while (std::getline(f, line))
    {
        const std::string t = trimStr(line);
        if (t.empty() || t[0] == '#' || t[0] == ';')
            continue;
        if (t == "[clone]")
        {
            flushClone();
            inClone = true;
            continue;
        }
        const size_t eq = t.find('=');
        if (eq == std::string::npos || !inClone)
            continue;
        const std::string k = trimStr(t.substr(0, eq));
        const std::string v = trimStr(t.substr(eq + 1u));
        if (k == "source")
            cur.source = v;
        else if (k == "pos")
            std::sscanf(v.c_str(), "%f,%f,%f", &cur.pos[0], &cur.pos[1], &cur.pos[2]);
        else if (k == "yaw")
            std::sscanf(v.c_str(), "%f", &cur.yaw);
        else if (k == "scale")
            std::sscanf(v.c_str(), "%f", &cur.scale);
        else if (k == "tint")
            std::sscanf(v.c_str(), "%f,%f,%f", &cur.tint[0], &cur.tint[1], &cur.tint[2]);
    }
    flushClone();
    ps2xSafeLog("[clones] loaded %zu clones from %s\n", g_clones.size(), path.string().c_str());
}
void setActiveToolLocked(int tool) // FEAT-T113
{
    if (tool < 0 || tool > 5)
        tool = 0;
    g_rdActiveTool.store(tool, std::memory_order_relaxed);
    g_brush.active = (tool == 2);
    g_grassBrush.active = (tool == 3);
    if (tool != 4 && g_beamDraft.active)
        g_beamDraft = RdBeamDraft{};
}

} // namespace

int ps2xToolGet() // FEAT-T113
{
    return g_rdActiveTool.load(std::memory_order_relaxed);
}

void ps2xToolSet(int tool) // FEAT-T113
{
    if (tool < 0 || tool > 5)
        tool = 0;
    {
        std::lock_guard<std::mutex> lock(g_lampsMutex);
        setActiveToolLocked(tool);
    }
#if defined(PS2X_HAS_SDL3)
    ps2xEmitPickSet(tool == 5);
#endif
}

void ps2xLampsTick(const std::string &stageName)
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (!g_emittersLoaded.load(std::memory_order_relaxed)) // FEAT-T115
    {
        const std::filesystem::path emittersPath = getLampsDir() / "emitters.ini";
        std::error_code ecE;
        if (std::filesystem::exists(emittersPath, ecE))
        {
            std::ifstream ef(emittersPath);
            std::string line;
            RdEmitterEntry cur;
            bool inEntry = false;
            auto flushEntry = [&]() {
                if (!inEntry || cur.hash == 0ull)
                    return;
                if (cur.name.empty())
                {
                    char nb[32];
                    std::snprintf(nb, sizeof(nb), "emitter_%04llx", static_cast<unsigned long long>(cur.hash & 0xFFFFull));
                    cur.name = nb;
                }
                if (cur.tmpl.empty())
                    cur.tmpl = "steady";
                for (RdEmitterEntry &ex : g_emitters)
                {
                    if (ex.hash == cur.hash) { ex = cur; return; }
                }
                g_emitters.push_back(cur);
            };
            while (std::getline(ef, line))
            {
                const std::string t = trimStr(line);
                if (t.empty() || t[0] == '#') continue;
                if (t == "[emitter]")
                {
                    flushEntry();
                    cur = RdEmitterEntry{};
                    inEntry = true;
                    continue;
                }
                if (!inEntry) continue;
                const size_t eq = t.find('=');
                if (eq == std::string::npos) continue;
                const std::string key = trimStr(t.substr(0, eq));
                const std::string val = trimStr(t.substr(eq + 1));
                if (key == "hash") cur.hash = std::strtoull(val.c_str(), nullptr, 16);
                else if (key == "name") cur.name = val;
                else if (key == "color" || key == "colour")
                {
                    float r = 1.0f, g = 0.75f, b = 0.45f;
                    if (std::sscanf(val.c_str(), "%f,%f,%f", &r, &g, &b) == 3)
                    { cur.color[0] = r; cur.color[1] = g; cur.color[2] = b; }
                }
                else if (key == "intensity") cur.intensity = std::clamp(std::strtof(val.c_str(), nullptr), 0.0f, 16.0f);
                else if (key == "radius") cur.radius = std::clamp(std::strtof(val.c_str(), nullptr), 10.0f, 5000.0f);
                else if (key == "glow") cur.glow = std::clamp(std::strtof(val.c_str(), nullptr), 0.0f, 2.0f);
                else if (key == "enabled") cur.enabled = (std::atoi(val.c_str()) != 0);
                else if (key == "static") cur.isStatic = (std::atoi(val.c_str()) != 0); // FEAT-T115b
                else if (key == "mergeDist" || key == "mergedist") cur.mergeDist = std::clamp(std::strtof(val.c_str(), nullptr), 0.0f, 1000.0f);
                else if (key == "template") cur.tmpl = val.empty() ? "steady" : val;
            }
            flushEntry();
            ps2xSafeLog("[emitters] loaded %zu entries from %s\n", g_emitters.size(), emittersPath.string().c_str());
        }
        bool anyEn = false;
        for (const RdEmitterEntry &e : g_emitters)
            if (e.enabled) { anyEn = true; break; }
        g_emittersHasEnabled.store(anyEn, std::memory_order_relaxed);
        g_emittersUnsaved = false;
        g_emittersLoaded.store(true, std::memory_order_release);
    }
    const std::filesystem::path path = stageName.empty() ? std::filesystem::path()
                                                         : (getLampsDir() / (stageName + ".lights.ini"));
    const std::filesystem::path clonesPath = stageName.empty() ? std::filesystem::path()
                                                               : (getLampsDir() / (stageName + ".clones.ini")); // FEAT-T5
    if (stageName != g_stage)
    {
        g_stage = stageName;
        g_areaPts.clear();         // FEAT-AREA2: clear selection on stage change
        g_areaFillPending = false; // FEAT-AREA2
        loadLampsLocked(path);
        loadClonesLocked(clonesPath); // FEAT-T5
        return;
    }
    if (path.empty())
        return;

    std::error_code ec;
    const bool ex = std::filesystem::exists(path, ec);
    const auto mt = ex ? std::filesystem::last_write_time(path, ec) : std::filesystem::file_time_type{};
    if (ex != g_fileExists || mt != g_fileMtime)
        loadLampsLocked(path);
    const bool cex = std::filesystem::exists(clonesPath, ec); // FEAT-T5
    const auto cmt = cex ? std::filesystem::last_write_time(clonesPath, ec) : std::filesystem::file_time_type{};
    if (cex != g_clonesFileExists || cmt != g_clonesFileMtime)
        loadClonesLocked(clonesPath);
}

RdLampSnapshot ps2xLampsSnapshot()
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    RdLampSnapshot out;
    out.lamps = g_lamps;
    out.selected = g_selected;
    out.attachedLamps = g_attachedLamps; // FEAT-T4
    out.selectedAttached = g_selectedAttached; // FEAT-T4
    out.clones = g_clones; // FEAT-T5
    out.selectedClone = g_selectedClone; // FEAT-T5
    out.clonesUnsaved = g_clonesUnsaved; // FEAT-T5
    out.beams = g_beams; // FEAT-BEAM
    out.selectedBeam = g_selectedBeam; // FEAT-BEAM
    out.showBeams = g_showBeams; // FEAT-BEAM
    out.beamDraft = g_beamDraft; // FEAT-BEAMDRAFT
    out.puffs = g_puffs; // FEAT-MIST
    out.brush = g_brush; // FEAT-MIST
    out.grassStrokes = g_grassStrokes; // FEAT-GRASS
    out.grassBrush = g_grassBrush;     // FEAT-GRASS
    out.grassGen = g_grassGen;         // FEAT-GRASS
    out.highlightMist = g_highlightMist; // FEAT-AIDS
    out.areaMode = g_areaMode;           // FEAT-AREA
    out.areaPts = g_areaPts;             // FEAT-AREA
    out.undoCount = static_cast<int>(g_undoStack.size()); // FEAT-UNDO
    out.redoCount = static_cast<int>(g_redoStack.size()); // FEAT-UNDO
    out.unsaved = g_unsaved;
    out.stage = g_stage;
    out.filePath = g_filePath;
    return out;
}

int ps2xLampsAddAt(const float pos[3])
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (g_lamps.size() >= kRdMaxLamps)
        return -1;
    recordUndoBeforeChangeLocked(); // FEAT-UNDO
    RdLamp l;
    l.animSeed = static_cast<float>((g_lamps.size() * 37u + 13u) % 1000u) * 0.1f; // FEAT-T2
    l.pos[0] = pos[0];
    l.pos[1] = pos[1];
    l.pos[2] = pos[2];
    g_lamps.push_back(l);
    g_selected = static_cast<int>(g_lamps.size()) - 1;
    g_unsaved = true;
    ps2xSafeLog("[lamp] add n=%zu\n", g_lamps.size());
    return g_selected;
}

bool ps2xLampsSelect(int index)
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (index < 0 || index >= static_cast<int>(g_lamps.size()))
        return false;
    g_selected = index;
    return true;
}

bool ps2xLampsUpdate(int index, const RdLamp &lamp)
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (index < 0 || index >= static_cast<int>(g_lamps.size()))
        return false;
    if (lampEqual(g_lamps[index], lamp)) // FEAT-UNDO
        return true;
    recordUndoBeforeChangeLocked(); // FEAT-UNDO
    g_lamps[index] = lamp;
    g_unsaved = true;
    return true;
}

bool ps2xLampsDelete(int index)
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (index < 0 || index >= static_cast<int>(g_lamps.size()))
        return false;
    recordUndoBeforeChangeLocked(); // FEAT-UNDO
    g_lamps.erase(g_lamps.begin() + index);
    if (g_lamps.empty())
        g_selected = -1;
    else if (g_selected >= static_cast<int>(g_lamps.size()))
        g_selected = static_cast<int>(g_lamps.size()) - 1;
    g_unsaved = true;
    return true;
}

int ps2xAttachedLampsAdd(const std::string &pattern) // FEAT-T4
{
    if (pattern.empty())
        return -1;
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    RdAttachedLamp al;
    al.pattern = pattern;
    al.animSeed = static_cast<float>((g_attachedLamps.size() * 41u + 7u) % 1000u) * 0.1f;
    g_attachedLamps.push_back(std::move(al));
    g_selectedAttached = static_cast<int>(g_attachedLamps.size()) - 1;
    g_unsaved = true;
    return g_selectedAttached;
}

bool ps2xAttachedLampsSelect(int index) // FEAT-T4
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (index < -1 || index >= static_cast<int>(g_attachedLamps.size()))
        return false;
    g_selectedAttached = index;
    return true;
}

bool ps2xAttachedLampsUpdate(int index, const RdAttachedLamp &lamp) // FEAT-T4
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (index < 0 || index >= static_cast<int>(g_attachedLamps.size()))
        return false;
    g_attachedLamps[static_cast<size_t>(index)] = lamp;
    g_unsaved = true;
    return true;
}

bool ps2xAttachedLampsDelete(int index) // FEAT-T4
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (index < 0 || index >= static_cast<int>(g_attachedLamps.size()))
        return false;
    g_attachedLamps.erase(g_attachedLamps.begin() + index);
    if (g_attachedLamps.empty())
        g_selectedAttached = -1;
    else if (g_selectedAttached >= static_cast<int>(g_attachedLamps.size()))
        g_selectedAttached = static_cast<int>(g_attachedLamps.size()) - 1;
    g_unsaved = true;
    return true;
}

bool ps2xLampsSave()
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (g_stage.empty())
        return false;

    const std::filesystem::path dir = getLampsDir();
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const std::filesystem::path path = dir / (g_stage + ".lights.ini");

    std::ofstream f(path, std::ios::trunc);
    if (!f.is_open())
        return false;

    f << "# Lamps for " << g_stage << "\n";
    for (const RdLamp &l : g_lamps)
    {
        char buf[384];
        std::snprintf(buf, sizeof(buf), "lamp=%.3f,%.3f,%.3f,%.4f,%.4f,%.4f,%.4f,%.3f,%.4f,%.2f,%.4f,%d,%.2f,%.2f,%.2f,%.4f,%.2f,%.2f,%d,%d,%.3f,%.4f,%.2f,%.4f,%.4f,%.4f%s\n",
                      l.pos[0], l.pos[1], l.pos[2],
                      l.color[0], l.color[1], l.color[2],
                      l.intensity, l.radius,
                      l.glow, l.glowSize, l.flicker, // FEAT-GLOW
                      l.type, l.yaw, l.pitch, l.coneAngle, l.softness, l.width, l.height, l.showBeam ? 1 : 0, // FEAT-T1
                      l.anim, l.animSpeed, l.animAmount, l.animSeed, l.color2[0], l.color2[1], l.color2[2], // FEAT-T2
                      l.nightOnly ? ",night=1" : ""); // FEAT-T10
        f << buf;
    }
    for (const RdAttachedLamp &al : g_attachedLamps) // FEAT-T4
    {
        char buf[448];
        std::snprintf(buf, sizeof(buf), "%.3f,%.3f,%.3f,%.4f,%.4f,%.4f,%.4f,%.3f,%.4f,%.2f,%.4f,%d,%.2f,%.2f,%.2f,%.4f,%.2f,%.2f,%d,%d,%.3f,%.4f,%.2f,%.4f,%.4f,%.4f%s\n",
                      al.offset[0], al.offset[1], al.offset[2],
                      al.color[0], al.color[1], al.color[2],
                      al.intensity, al.radius,
                      al.glow, al.glowSize, al.flicker,
                      al.type, al.yaw, al.pitch, al.coneAngle, al.softness, al.width, al.height, al.showBeam ? 1 : 0,
                      al.anim, al.animSpeed, al.animAmount, al.animSeed, al.color2[0], al.color2[1], al.color2[2],
                      al.nightOnly ? ",night=1" : ""); // FEAT-T10
        f << "attach=" << al.pattern << "|" << buf;
    }
    for (const RdBeam &b : g_beams) // FEAT-BEAM FEAT-BEAMSUN
    {
        char buf[320];
        std::snprintf(buf, sizeof(buf), "beam=%.3f,%.3f,%.3f,%.5f,%.5f,%.5f,%.2f,%.2f,%.3f,%.4f,%.4f,%.4f,%.4f,%d\n",
                      b.pos[0], b.pos[1], b.pos[2],
                      b.dir[0], b.dir[1], b.dir[2],
                      b.length, b.width, b.spread,
                      b.color[0], b.color[1], b.color[2],
                      b.intensity, b.fromSun ? 1 : 0);
        f << buf;
    }
    for (const RdPuff &p : g_puffs) // FEAT-MIST
    {
        char buf[256];
        std::snprintf(buf, sizeof(buf), "puff=%.3f,%.3f,%.3f,%.2f,%.2f,%.4f,%.4f,%.4f,%.4f\n",
                      p.pos[0], p.pos[1], p.pos[2],
                      p.radius, p.height, p.density,
                      p.color[0], p.color[1], p.color[2]);
        f << buf;
    }
    for (const RdGrassStroke &g : g_grassStrokes) // FEAT-GRASS FEAT-GRASS2 FEAT-SHAPE
    {
        char buf[384];
        if (g.isMod)
        {
            std::snprintf(buf, sizeof(buf), "gmod=%.3f,%.3f,%.3f,%.2f,%d,%.3f,%.4f,%.4f,%.4f,%d,%.2f,%.2f\n",
                          g.pos[0], g.pos[1], g.pos[2],
                          g.radius, g.tool, g.strength,
                          g.color[0], g.color[1], g.color[2],
                          g.shape, g.angle, g.aspect);
        }
        else if (g.isArea) // FEAT-AREA
        {
            const size_t n = std::min<size_t>(g.areaPts.size() / 3u, kRdMaxAreaPoints);
            f << "garea=" << n;
            char pbuf[96];
            for (size_t k = 0; k < n; ++k)
            {
                std::snprintf(pbuf, sizeof(pbuf), ",%.3f,%.3f,%.3f",
                              g.areaPts[k * 3u + 0u], g.areaPts[k * 3u + 1u], g.areaPts[k * 3u + 2u]);
                f << pbuf;
            }
            std::snprintf(buf, sizeof(buf), ",%.2f,%.2f,%.3f,%.2f,%.4f,%.4f,%.4f,%u,%.2f,%.2f,%d,%d,%.3f",
                          g.height, g.edgeHeight, g.softEdge, g.density,
                          g.color[0], g.color[1], g.color[2], g.seed,
                          g.maxSlopeDeg, g.heightRange, g.noStack ? 1 : 0,
                          g.stayLevel ? 1 : 0, g.refY); // FEAT-AREA2
            f << buf;
            writeColorGridSuffix(f, g); // FEAT-COLOR
            f << '\n';
            continue;
        }
        else
        {
            std::snprintf(buf, sizeof(buf), "grass=%.3f,%.3f,%.3f,%.5f,%.5f,%.5f,%.2f,%.2f,%.2f,%.4f,%.4f,%.4f,%u,%.2f,%.3f,%.3f,%.2f,%.2f,%d,%d,%.2f,%.2f",
                          g.pos[0], g.pos[1], g.pos[2],
                          g.normal[0], g.normal[1], g.normal[2],
                          g.radius, g.height, g.density,
                          g.color[0], g.color[1], g.color[2],
                          g.seed, g.edgeHeight, g.softEdge,
                          g.refY, g.maxSlopeDeg, g.heightRange,
                          g.noStack ? 1 : 0,
                          g.shape, g.angle, g.aspect);
            f << buf;
            writeColorGridSuffix(f, g); // FEAT-COLOR
            f << '\n';
            continue;
        }
        f << buf;
    }
    f.flush();
    if (!f)
        return false;

    g_filePath = path.string();
    g_fileExists = std::filesystem::exists(path, ec);
    g_fileMtime = g_fileExists ? std::filesystem::last_write_time(path, ec) : std::filesystem::file_time_type{};
    g_unsaved = false;
    ps2xSafeLog("[lamp] saved n=%zu file=%s\n", g_lamps.size(), g_filePath.c_str());
    return true;
}

float ps2xLampsGetPlaceHeight() // FEAT-PICK
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    return g_placeHeight;
}

void ps2xLampsSetPlaceHeight(float h) // FEAT-PICK
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    g_placeHeight = (h < 0.0f) ? 0.0f : (h > 300.0f ? 300.0f : h);
}

void ps2xLampsSetPointer(bool valid, float u, float v) // FEAT-PICK
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    g_ptrValid = valid;
    g_ptrU = u;
    g_ptrV = v;
}

void ps2xLampsPushMouseButton(bool down) // FEAT-PICK
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (down && !g_lmbHeld)
        g_lmbPressedEdge = true;
    else if (!down && g_lmbHeld)
        g_lmbReleasedEdge = true;
    g_lmbHeld = down;
}

void ps2xLampsTakePointer(bool &valid, float &u, float &v, bool &pressedEdge, bool &releasedEdge, bool &held) // FEAT-PICK
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    valid = g_ptrValid;
    u = g_ptrU;
    v = g_ptrV;
    pressedEdge = g_lmbPressedEdge;
    releasedEdge = g_lmbReleasedEdge;
    held = g_lmbHeld;
    g_lmbPressedEdge = false;
    g_lmbReleasedEdge = false;
}

int ps2xBeamsAddAt(const float pos[3], const float dir[3]) // FEAT-BEAM
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (g_beams.size() >= kRdMaxBeams)
        return -1;
    recordUndoBeforeChangeLocked(); // FEAT-UNDO
    RdBeam b;
    b.pos[0] = pos[0];
    b.pos[1] = pos[1];
    b.pos[2] = pos[2];
    const float dl = std::sqrt(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
    if (dl > 1e-6f)
    {
        b.dir[0] = dir[0] / dl;
        b.dir[1] = dir[1] / dl;
        b.dir[2] = dir[2] / dl;
    }
    g_beams.push_back(b);
    g_selectedBeam = static_cast<int>(g_beams.size()) - 1;
    g_unsaved = true;
    ps2xSafeLog("[beam] add n=%zu\n", g_beams.size());
    return g_selectedBeam;
}

bool ps2xBeamsSelect(int index) // FEAT-BEAM
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (index < 0 || index >= static_cast<int>(g_beams.size()))
        return false;
    g_selectedBeam = index;
    return true;
}

bool ps2xBeamsUpdate(int index, const RdBeam &beam) // FEAT-BEAM
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (index < 0 || index >= static_cast<int>(g_beams.size()))
        return false;
    if (beamEqual(g_beams[index], beam)) // FEAT-UNDO
        return true;
    recordUndoBeforeChangeLocked(); // FEAT-UNDO
    g_beams[index] = beam;
    g_unsaved = true;
    return true;
}

bool ps2xBeamsDelete(int index) // FEAT-BEAM
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (index < 0 || index >= static_cast<int>(g_beams.size()))
        return false;
    recordUndoBeforeChangeLocked(); // FEAT-UNDO
    g_beams.erase(g_beams.begin() + index);
    if (g_beams.empty())
        g_selectedBeam = -1;
    else if (g_selectedBeam >= static_cast<int>(g_beams.size()))
        g_selectedBeam = static_cast<int>(g_beams.size()) - 1;
    g_unsaved = true;
    return true;
}

void ps2xBeamsSetShow(bool show) // FEAT-BEAM
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    g_showBeams = show;
}

bool ps2xBeamDraftActive() // FEAT-BEAMDRAFT
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    return g_beamDraft.active;
}

void ps2xBeamDraftStartFromCamera(const float pos[3], const float fwd[3]) // FEAT-BEAMDRAFT
{
    {
        std::lock_guard<std::mutex> lock(g_lampsMutex);
        g_areaMode = false;
        setActiveToolLocked(4);

        RdBeamDraft d;
        d.active = true;
        d.editIndex = -1;
        d.source[0] = pos[0];
        d.source[1] = pos[1];
        d.source[2] = pos[2];
        const float dl = std::sqrt(fwd[0] * fwd[0] + fwd[1] * fwd[1] + fwd[2] * fwd[2]);
        const float fx = (dl > 1e-6f) ? (fwd[0] / dl) : 0.0f;
        const float fy = (dl > 1e-6f) ? (fwd[1] / dl) : 0.0f;
        const float fz = (dl > 1e-6f) ? (fwd[2] / dl) : 1.0f;
        d.target[0] = pos[0] + fx * 600.0f;
        d.target[1] = pos[1] + fy * 600.0f;
        d.target[2] = pos[2] + fz * 600.0f;
        d.selectedHandle = 1;
        d.stopAtTarget = true;
        d.length = 600.0f;
        d.pendingInitHit = true;
        g_beamDraft = d;
    }
#if defined(PS2X_HAS_SDL3)
    ps2xEmitPickSet(false);
#endif
}

bool ps2xBeamDraftStartEdit(int index) // FEAT-BEAMDRAFT
{
    {
        std::lock_guard<std::mutex> lock(g_lampsMutex);
        if (index < 0 || index >= static_cast<int>(g_beams.size()))
            return false;
        g_areaMode = false;
        setActiveToolLocked(4);

        const RdBeam &b = g_beams[index];
        RdBeamDraft d;
        d.active = true;
        d.editIndex = index;
        d.source[0] = b.pos[0];
        d.source[1] = b.pos[1];
        d.source[2] = b.pos[2];
        d.target[0] = b.pos[0] + b.dir[0] * b.length;
        d.target[1] = b.pos[1] + b.dir[1] * b.length;
        d.target[2] = b.pos[2] + b.dir[2] * b.length;
        d.selectedHandle = 1;
        d.stopAtTarget = true;
        d.length = b.length;
        d.width = b.width;
        d.spread = b.spread;
        d.color[0] = b.color[0];
        d.color[1] = b.color[1];
        d.color[2] = b.color[2];
        d.intensity = b.intensity;
        d.fromSun = b.fromSun; // FEAT-BEAMSUN
        d.pendingInitHit = !b.fromSun;
        g_beamDraft = d;
    }
#if defined(PS2X_HAS_SDL3)
    ps2xEmitPickSet(false);
#endif
    return true;
}

void ps2xBeamDraftSet(const RdBeamDraft &draft) // FEAT-BEAMDRAFT
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (!g_beamDraft.active)
        return;
    g_beamDraft = draft;
    g_beamDraft.active = true;
}

void ps2xBeamDraftAdjustHeight(float deltaY) // FEAT-BEAMDRAFT
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (!g_beamDraft.active)
        return;
    float *h = (g_beamDraft.selectedHandle == 0) ? g_beamDraft.source : g_beamDraft.target;
    h[1] += deltaY;
}

void ps2xBeamDraftAdjustWidth(float mul) // FEAT-BEAMDRAFT
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (!g_beamDraft.active)
        return;
    g_beamDraft.width = std::clamp(g_beamDraft.width * mul, 5.0f, 500.0f);
}

void ps2xBeamDraftAdjustSpread(float delta) // FEAT-BEAMDRAFT
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (!g_beamDraft.active)
        return;
    g_beamDraft.spread = std::clamp(g_beamDraft.spread + delta, 0.0f, 3.0f);
}

bool ps2xBeamDraftConfirm() // FEAT-BEAMDRAFT FEAT-BEAMSUN
{
    float sunDir[3]{};
    const bool sunOk = [&]() {
        const RdEnhanceSettings es = ps2xEnhanceSettings();
        const float len = std::sqrt(es.sunDir[0] * es.sunDir[0] + es.sunDir[1] * es.sunDir[1] + es.sunDir[2] * es.sunDir[2]);
        if (len <= 1e-4f || (es.sunDir[1] / len) <= 0.05f)
            return false;
        sunDir[0] = es.sunDir[0] / len;
        sunDir[1] = es.sunDir[1] / len;
        sunDir[2] = es.sunDir[2] / len;
        return true;
    }();
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (!g_beamDraft.active)
        return false;
    RdBeam b = rdBeamFromDraft(g_beamDraft);
    if (b.fromSun && sunOk)
    {
        b.pos[0] = g_beamDraft.target[0] + sunDir[0] * 20000.0f;
        b.pos[1] = g_beamDraft.target[1] + sunDir[1] * 20000.0f;
        b.pos[2] = g_beamDraft.target[2] + sunDir[2] * 20000.0f;
        b.dir[0] = -sunDir[0];
        b.dir[1] = -sunDir[1];
        b.dir[2] = -sunDir[2];
        b.length = 20000.0f;
    }
    const int editIdx = g_beamDraft.editIndex;
    g_beamDraft = RdBeamDraft{};
    if (g_rdActiveTool.load(std::memory_order_relaxed) == 4)
        setActiveToolLocked(0);
    if (editIdx >= 0 && editIdx < static_cast<int>(g_beams.size()))
    {
        if (!beamEqual(g_beams[editIdx], b))
        {
            recordUndoBeforeChangeLocked(); // FEAT-UNDO
            g_beams[editIdx] = b;
            g_unsaved = true;
        }
        g_selectedBeam = editIdx;
        return true;
    }
    if (g_beams.size() >= kRdMaxBeams)
        return false;
    recordUndoBeforeChangeLocked(); // FEAT-UNDO
    g_beams.push_back(b);
    g_selectedBeam = static_cast<int>(g_beams.size()) - 1;
    g_unsaved = true;
    ps2xSafeLog("[beam] add n=%zu\n", g_beams.size());
    return true;
}

void ps2xBeamDraftCancel() // FEAT-BEAMDRAFT
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    g_beamDraft = RdBeamDraft{};
    if (g_rdActiveTool.load(std::memory_order_relaxed) == 4)
        setActiveToolLocked(0);
}

bool ps2xBeamDraftSetFromSun(bool on) // FEAT-BEAMSUN
{
    if (on)
    {
        const RdEnhanceSettings es = ps2xEnhanceSettings();
        const float len = std::sqrt(es.sunDir[0] * es.sunDir[0] + es.sunDir[1] * es.sunDir[1] + es.sunDir[2] * es.sunDir[2]);
        if (len <= 1e-4f || (es.sunDir[1] / len) <= 0.05f)
        {
            ps2xSafeLog("[beam] fromSun refused: our sun is below the horizon\n");
            return false;
        }
    }
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (!g_beamDraft.active)
        return false;
    g_beamDraft.fromSun = on;
    if (on)
    {
        g_beamDraft.selectedHandle = 1;
        if (g_beamDraft.intensity == 0.6f) // FIX-BEAMFLARE
            g_beamDraft.intensity = 0.1f;
    }
    else if (g_beamDraft.intensity == 0.1f) // FIX-BEAMFLARE
    {
        g_beamDraft.intensity = 0.6f;
    }
    return true;
}

bool ps2xBeamDraftToggleFromSun() // FEAT-BEAMSUN
{
    bool cur = false;
    {
        std::lock_guard<std::mutex> lock(g_lampsMutex);
        if (!g_beamDraft.active)
            return false;
        cur = g_beamDraft.fromSun;
    }
    return ps2xBeamDraftSetFromSun(!cur);
}

void ps2xMistBrushToggle() // FEAT-MIST
{
    {
        std::lock_guard<std::mutex> lock(g_lampsMutex);
        setActiveToolLocked(g_brush.active ? 0 : 2);
    }
#if defined(PS2X_HAS_SDL3)
    ps2xEmitPickSet(false);
#endif
}

bool ps2xMistBrushActive() // FEAT-MIST
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    return g_brush.active;
}

void ps2xMistBrushSet(const RdMistBrush &b) // FEAT-MIST
{
    bool clearEmit = false;
    {
        std::lock_guard<std::mutex> lock(g_lampsMutex);
        g_brush = b;
        if (b.active)
        {
            setActiveToolLocked(2);
            clearEmit = true;
        }
        else if (g_rdActiveTool.load(std::memory_order_relaxed) == 2)
        {
            setActiveToolLocked(0);
        }
    }
#if defined(PS2X_HAS_SDL3)
    if (clearEmit)
        ps2xEmitPickSet(false);
#endif
}

void ps2xMistBrushScaleRadius(float mul) // FEAT-MIST
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    float r = g_brush.radius * mul;
    if (r < 30.0f) r = 30.0f;
    if (r > 1500.0f) r = 1500.0f;
    g_brush.radius = r;
}

void ps2xMistSetCtrl(bool down) // FEAT-MIST
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    g_ctrlDown = down;
}

bool ps2xMistCtrlDown() // FEAT-MIST
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    return g_ctrlDown;
}

int ps2xMistAddPuff(const float pos[3]) // FEAT-MIST FEAT-AIDS
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (g_puffs.size() >= kRdMaxPuffs)
        return -1;
    if (g_brush.noStack) // FEAT-AIDS
    {
        const float rNew = std::max(g_brush.radius, 1.0f);
        const float hNew = std::max(g_brush.height, 1.0f);
        for (const RdPuff &ep : g_puffs)
        {
            const float rOld = std::max(ep.radius, 1.0f);
            const float hOld = std::max(ep.height, 1.0f);
            if (std::fabs(pos[1] - ep.pos[1]) < (hNew + hOld))
            {
                const float dx = pos[0] - ep.pos[0];
                const float dz = pos[2] - ep.pos[2];
                const float minH = 0.8f * std::max(rNew, rOld);
                if (dx * dx + dz * dz < minH * minH)
                    return -1;
            }
        }
    }
    recordUndoBeforeChangeLocked(); // FEAT-UNDO
    RdPuff p;
    p.pos[0] = pos[0]; p.pos[1] = pos[1]; p.pos[2] = pos[2];
    p.radius = g_brush.radius;
    p.height = g_brush.height;
    p.density = g_brush.density;
    p.color[0] = g_brush.color[0]; p.color[1] = g_brush.color[1]; p.color[2] = g_brush.color[2];
    g_puffs.push_back(p);
    g_unsaved = true;
    return static_cast<int>(g_puffs.size()) - 1;
}

int ps2xMistEraseNear(const float pos[3], float radius) // FEAT-MIST FEAT-SHAPE
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    int erased = 0;
    for (size_t i = 0; i < g_puffs.size();)
    {
        const float dx = g_puffs[i].pos[0] - pos[0];
        const float dz = g_puffs[i].pos[2] - pos[2];
        if (rdBrushInside(g_brush.shape, g_brush.angle, g_brush.aspect, radius, dx, dz))
        {
            if (erased == 0)
                recordUndoBeforeChangeLocked(); // FEAT-UNDO
            g_puffs.erase(g_puffs.begin() + static_cast<ptrdiff_t>(i));
            ++erased;
        }
        else
        {
            ++i;
        }
    }
    if (erased > 0)
        g_unsaved = true;
    return erased;
}

void ps2xMistClearAll() // FEAT-MIST
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (!g_puffs.empty())
    {
        recordUndoBeforeChangeLocked(); // FEAT-UNDO
        g_puffs.clear();
        g_unsaved = true;
    }
}

void ps2xLampsBeginUndoGroup() // FEAT-UNDO
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (!g_inUndoGroup)
    {
        g_pendingUndoState = captureStateLocked();
        g_inUndoGroup = true;
    }
}

void ps2xLampsEndUndoGroup() // FEAT-UNDO
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (!g_inUndoGroup)
        return;
    g_inUndoGroup = false;
    const RdUndoState cur = captureStateLocked();
    if (!statesEqual(cur, g_pendingUndoState))
        pushUndoStateLocked(std::move(g_pendingUndoState));
}

bool ps2xLampsUndo() // FEAT-UNDO
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (g_undoStack.empty())
        return false;
    if (g_redoStack.size() >= kRdMaxUndo)
        g_redoStack.erase(g_redoStack.begin());
    g_redoStack.push_back(captureStateLocked());
    applyStateLocked(g_undoStack.back());
    g_undoStack.pop_back();
    g_inUndoGroup = false;
    g_unsaved = true;
    ps2xSafeLog("[lamp] undo n=%zu\n", g_undoStack.size());
    return true;
}

bool ps2xLampsRedo() // FEAT-UNDO
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (g_redoStack.empty())
        return false;
    if (g_undoStack.size() >= kRdMaxUndo)
        g_undoStack.erase(g_undoStack.begin());
    g_undoStack.push_back(captureStateLocked());
    applyStateLocked(g_redoStack.back());
    g_redoStack.pop_back();
    g_inUndoGroup = false;
    g_unsaved = true;
    ps2xSafeLog("[lamp] redo n=%zu\n", g_redoStack.size());
    return true;
}

void ps2xGrassBrushToggle() // FEAT-GRASS
{
    {
        std::lock_guard<std::mutex> lock(g_lampsMutex);
        setActiveToolLocked(g_grassBrush.active ? 0 : 3);
    }
#if defined(PS2X_HAS_SDL3)
    ps2xEmitPickSet(false);
#endif
}

bool ps2xGrassBrushActive() // FEAT-GRASS
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    return g_grassBrush.active;
}

void ps2xGrassBrushSet(const RdGrassBrush &b) // FEAT-GRASS
{
    bool clearEmit = false;
    {
        std::lock_guard<std::mutex> lock(g_lampsMutex);
        g_grassBrush = b;
        if (b.active)
        {
            setActiveToolLocked(3);
            clearEmit = true;
        }
        else if (g_rdActiveTool.load(std::memory_order_relaxed) == 3)
        {
            setActiveToolLocked(0);
        }
    }
#if defined(PS2X_HAS_SDL3)
    if (clearEmit)
        ps2xEmitPickSet(false);
#endif
}

void ps2xGrassBrushScaleRadius(float mul) // FEAT-GRASS FEAT-GRASS3
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    float r = g_grassBrush.radius * mul;
    if (r < 3.0f) r = 3.0f;
    if (r > 1500.0f) r = 1500.0f;
    g_grassBrush.radius = r;
}

int ps2xGrassAddStroke(const float pos[3], const float normal[3], float refY) // FEAT-GRASS FEAT-GRASS2 FEAT-GRASS3
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (g_grassStrokes.size() >= kRdMaxGrassStrokes)
    {
        ps2xSafeLog("[grass] full cap=%u\n", kRdMaxGrassStrokes);
        return -1;
    }
    recordUndoBeforeChangeLocked();
    RdGrassStroke g;
    g.isMod = false;
    g.pos[0] = pos[0]; g.pos[1] = pos[1]; g.pos[2] = pos[2];
    g.normal[0] = normal[0]; g.normal[1] = normal[1]; g.normal[2] = normal[2];
    g.radius = g_grassBrush.radius;
    g.height = g_grassBrush.height;
    g.edgeHeight = g_grassBrush.edgeHeight;
    g.softEdge = g_grassBrush.softEdge;
    g.density = g_grassBrush.density;
    g.color[0] = g_grassBrush.color[0]; g.color[1] = g_grassBrush.color[1]; g.color[2] = g_grassBrush.color[2];
    g.seed = g_grassNextSeed++;
    g.tool = kGrassPlant;
    if (g_grassBrush.stayLevel)
    {
        g.refY = refY;
        g.maxSlopeDeg = g_grassBrush.maxSlopeDeg;
        g.heightRange = g_grassBrush.heightRange;
    }
    else
    {
        g.refY = pos[1];
        g.maxSlopeDeg = 90.0f;
        g.heightRange = 1e9f;
    }
    g.noStack = g_grassBrush.noStack; // FEAT-AIDS
    g.shape = g_grassBrush.shape;     // FEAT-SHAPE
    g.angle = g_grassBrush.angle;     // FEAT-SHAPE
    g.aspect = g_grassBrush.aspect;   // FEAT-SHAPE
    g.preset = g_grassBrush.preset;   // FEAT-GRASSPRESET
    g_grassStrokes.push_back(g);
    ++g_grassGen;
    g_unsaved = true;
    return static_cast<int>(g_grassStrokes.size()) - 1;
}

int ps2xGrassAddMod(const float pos[3], int tool, float strength) // FEAT-GRASS2 FEAT-GRASS3 FEAT-SHAPE
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (g_grassStrokes.size() >= kRdMaxGrassStrokes)
    {
        ps2xSafeLog("[grass] full cap=%u\n", kRdMaxGrassStrokes);
        return -1;
    }
    recordUndoBeforeChangeLocked();
    RdGrassStroke g;
    g.isMod = true;
    g.pos[0] = pos[0]; g.pos[1] = pos[1]; g.pos[2] = pos[2];
    g.radius = g_grassBrush.radius;
    g.tool = (tool < kGrassTaller || tool > kGrassTrim) ? kGrassTaller : tool;
    g.strength = (strength < 0.05f) ? 0.05f : (strength > 1.0f ? 1.0f : strength);
    g.color[0] = g_grassBrush.color[0]; g.color[1] = g_grassBrush.color[1]; g.color[2] = g_grassBrush.color[2];
    g.seed = g_grassNextSeed++;
    g.shape = g_grassBrush.shape;   // FEAT-SHAPE
    g.angle = g_grassBrush.angle;   // FEAT-SHAPE
    g.aspect = g_grassBrush.aspect; // FEAT-SHAPE
    g_grassStrokes.push_back(g);
    ++g_grassGen;
    g_unsaved = true;
    return static_cast<int>(g_grassStrokes.size()) - 1;
}

void ps2xGrassSetTool(int tool) // FEAT-GRASS2 FEAT-GRASS3
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (tool >= kGrassPlant && tool <= kGrassTrim)
        g_grassBrush.tool = tool;
}

void ps2xGrassTogglePlaceOnce() // FEAT-GRASS3
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    g_grassBrush.placeOnce = !g_grassBrush.placeOnce;
}

void ps2xGrassToggleStayLevel() // FEAT-GRASS3
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    g_grassBrush.stayLevel = !g_grassBrush.stayLevel;
}

void ps2xGrassAdjustSoftEdge(float delta) // FEAT-GRASS3
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    float s = g_grassBrush.softEdge + delta;
    if (s < 0.0f) s = 0.0f;
    if (s > 1.0f) s = 1.0f;
    g_grassBrush.softEdge = s;
}

void ps2xMistToggleNoStack() // FEAT-AIDS
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    g_brush.noStack = !g_brush.noStack;
}

void ps2xGrassToggleNoStack() // FEAT-AIDS
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    g_grassBrush.noStack = !g_grassBrush.noStack;
}

void ps2xMistToggleHighlight() // FEAT-AIDS
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    g_highlightMist = !g_highlightMist;
}

void ps2xMistSetHighlight(bool on) // FEAT-AIDS
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    g_highlightMist = on;
}

int ps2xGrassEraseNear(const float pos[3], float radius) // FEAT-GRASS FEAT-SHAPE
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    int erased = 0;
    for (size_t i = 0; i < g_grassStrokes.size();)
    {
        if (g_grassStrokes[i].isArea) // FEAT-AREA
        {
            ++i;
            continue;
        }
        const float dx = g_grassStrokes[i].pos[0] - pos[0];
        const float dz = g_grassStrokes[i].pos[2] - pos[2];
        if (rdBrushInside(g_grassBrush.shape, g_grassBrush.angle, g_grassBrush.aspect, radius, dx, dz))
        {
            if (erased == 0)
                recordUndoBeforeChangeLocked();
            g_grassStrokes.erase(g_grassStrokes.begin() + static_cast<ptrdiff_t>(i));
            ++erased;
        }
        else
        {
            ++i;
        }
    }
    if (erased > 0)
    {
        ++g_grassGen;
        g_unsaved = true;
    }
    return erased;
}

void ps2xBrushCycleShape() // FEAT-SHAPE
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (g_grassBrush.active)
        g_grassBrush.shape = (g_grassBrush.shape + 1) % 3;
    else if (g_brush.active)
        g_brush.shape = (g_brush.shape + 1) % 3;
}

void ps2xBrushRotate(float deltaDeg) // FEAT-SHAPE
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    auto wrapAngle = [](float a) -> float {
        a = std::fmod(a, 360.0f);
        if (a < 0.0f) a += 360.0f;
        return a;
    };
    if (g_grassBrush.active)
        g_grassBrush.angle = wrapAngle(g_grassBrush.angle + deltaDeg);
    else if (g_brush.active)
        g_brush.angle = wrapAngle(g_brush.angle + deltaDeg);
}

void ps2xGrassClearAll() // FEAT-GRASS
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (!g_grassStrokes.empty())
    {
        recordUndoBeforeChangeLocked();
        g_grassStrokes.clear();
        ++g_grassGen;
        g_unsaved = true;
    }
}

bool ps2xAreaMode() // FEAT-AREA
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    return g_areaMode;
}

void ps2xAreaSetMode(bool on) // FEAT-AREA
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    g_areaMode = on;
    if (!on)
    {
        g_areaPts.clear();
        g_areaFillPending = false;
    }
}

void ps2xAreaToggleMode() // FEAT-AREA
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    g_areaMode = !g_areaMode;
    if (!g_areaMode)
    {
        g_areaPts.clear();
        g_areaFillPending = false;
    }
}

bool ps2xAreaAddPoint(const float pt[3]) // FEAT-AREA
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (!g_areaMode || (g_areaPts.size() / 3u) >= kRdMaxAreaPoints)
        return false;
    g_areaPts.push_back(pt[0]);
    g_areaPts.push_back(pt[1]);
    g_areaPts.push_back(pt[2]);
    return true;
}

void ps2xAreaPopPoint() // FEAT-AREA
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (g_areaPts.size() >= 3u)
        g_areaPts.resize(g_areaPts.size() - 3u);
}

void ps2xAreaClearPoints() // FEAT-AREA
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    g_areaPts.clear();
    g_areaFillPending = false;
}

void ps2xAreaRequestFill() // FEAT-AREA
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (g_areaMode && (g_areaPts.size() / 3u) >= 3u)
        g_areaFillPending = true;
}

bool ps2xAreaTakeFillRequest(std::vector<float> &outPts) // FEAT-AREA FEAT-AREA2
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (!g_areaFillPending)
        return false;
    g_areaFillPending = false;
    if ((g_areaPts.size() / 3u) < 3u)
        return false;
    outPts = g_areaPts; // FEAT-AREA2: keep selection after filling
    return true;
}

int ps2xGrassAddArea(const std::vector<float> &pts) // FEAT-AREA FEAT-AREA2
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    const size_t n = pts.size() / 3u;
    if (n < 3u)
        return -1;
    recordUndoBeforeChangeLocked();
    float cx = 0.0f, cy = 0.0f, cz = 0.0f;
    for (size_t i = 0; i < n; ++i)
    {
        cx += pts[i * 3u + 0u];
        cy += pts[i * 3u + 1u];
        cz += pts[i * 3u + 2u];
    }
    cx /= static_cast<float>(n);
    cy /= static_cast<float>(n);
    cz /= static_cast<float>(n);

    RdGrassStroke st{};
    st.isArea = true;
    st.preset = g_grassBrush.preset; // FEAT-GRASSPRESET
    st.areaLegacyRange = false; // FEAT-AREA2
    st.stayLevel = g_grassBrush.stayLevel; // FEAT-AREA2
    st.areaPts = pts;
    st.pos[0] = cx;
    st.pos[1] = cy;
    st.pos[2] = cz;
    st.normal[0] = 0.0f;
    st.normal[1] = 1.0f;
    st.normal[2] = 0.0f;
    st.height = g_grassBrush.height;
    st.edgeHeight = g_grassBrush.edgeHeight;
    st.softEdge = g_grassBrush.softEdge;
    st.density = g_grassBrush.density;
    st.color[0] = g_grassBrush.color[0];
    st.color[1] = g_grassBrush.color[1];
    st.color[2] = g_grassBrush.color[2];
    st.refY = pts[1]; // FEAT-AREA2: reference height = Y of FIRST point
    st.maxSlopeDeg = g_grassBrush.maxSlopeDeg;
    st.heightRange = g_grassBrush.heightRange;
    st.noStack = g_grassBrush.noStack;
    st.seed = 0x5A17C3E1u ^
              (static_cast<uint32_t>(g_grassStrokes.size()) * 2654435761u) ^
              (static_cast<uint32_t>(std::round(cx * 10.0f)) * 73856093u) ^
              (static_cast<uint32_t>(std::round(cz * 10.0f)) * 19349663u);
    g_grassStrokes.push_back(std::move(st));
    ++g_grassGen;
    g_unsaved = true;
    return static_cast<int>(g_grassStrokes.size()) - 1;
}

bool ps2xGrassDeleteEntry(int index) // FEAT-AREA
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (index < 0 || index >= static_cast<int>(g_grassStrokes.size()))
        return false;
    recordUndoBeforeChangeLocked();
    g_grassStrokes.erase(g_grassStrokes.begin() + index);
    ++g_grassGen;
    g_unsaved = true;
    return true;
}

bool ps2xGrassDeleteAreaAt(float px, float pz) // FEAT-AREA
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    for (int i = static_cast<int>(g_grassStrokes.size()) - 1; i >= 0; --i)
    {
        const RdGrassStroke &g = g_grassStrokes[static_cast<size_t>(i)];
        const size_t n = g.areaPts.size() / 3u;
        if (g.isArea && n >= 3u && rdPolyPointInXZ(g.areaPts.data(), n, px, pz))
        {
            recordUndoBeforeChangeLocked();
            g_grassStrokes.erase(g_grassStrokes.begin() + i);
            ++g_grassGen;
            g_unsaved = true;
            return true;
        }
    }
    return false;
}

int ps2xMistFillPuffs(const std::vector<RdPuff> &newPuffs) // FEAT-AREA
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (newPuffs.empty())
        return 0;
    recordUndoBeforeChangeLocked();
    int added = 0;
    for (const RdPuff &p : newPuffs)
    {
        if (g_puffs.size() >= kRdMaxPuffs)
            break;
        g_puffs.push_back(p);
        ++added;
    }
    if (added > 0)
        g_unsaved = true;
    return added;
}

void ps2xMistSetAlt(bool down) // FEAT-COLOR
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    g_altDown = down;
}

bool ps2xMistAltDown() // FEAT-COLOR
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    return g_altDown;
}

void ps2xGrassToggleMatchGround() // FEAT-COLOR
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    g_grassBrush.matchGround = !g_grassBrush.matchGround;
}

void ps2xGrassPickColor(float r, float g, float b) // FEAT-COLOR
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    g_grassBrush.color[0] = r;
    g_grassBrush.color[1] = g;
    g_grassBrush.color[2] = b;
    g_grassBrush.hasPickedColor = true;
    g_grassBrush.pickedColor[0] = r;
    g_grassBrush.pickedColor[1] = g;
    g_grassBrush.pickedColor[2] = b;
}

RdGrassStroke ps2xGrassPrepareStroke(const float pos[3], const float normal[3], float refY) // FEAT-COLOR
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    RdGrassStroke st{};
    st.pos[0] = pos[0]; st.pos[1] = pos[1]; st.pos[2] = pos[2];
    st.normal[0] = normal[0]; st.normal[1] = normal[1]; st.normal[2] = normal[2];
    st.radius = g_grassBrush.radius;
    st.height = g_grassBrush.height;
    st.edgeHeight = g_grassBrush.edgeHeight;
    st.softEdge = g_grassBrush.softEdge;
    st.density = g_grassBrush.density;
    st.color[0] = g_grassBrush.color[0];
    st.color[1] = g_grassBrush.color[1];
    st.color[2] = g_grassBrush.color[2];
    st.seed = g_grassNextSeed++;
    st.tool = kGrassPlant;
    st.refY = g_grassBrush.stayLevel ? refY : pos[1];
    st.maxSlopeDeg = g_grassBrush.stayLevel ? g_grassBrush.maxSlopeDeg : 90.0f;
    st.heightRange = g_grassBrush.stayLevel ? g_grassBrush.heightRange : 1e9f;
    st.noStack = g_grassBrush.noStack;
    st.shape = g_grassBrush.shape;
    st.angle = g_grassBrush.angle;
    st.aspect = g_grassBrush.aspect;
    st.preset = g_grassBrush.preset; // FEAT-GRASSPRESET
    st.matchGround = g_grassBrush.matchGround;
    st.matchStrength = g_grassBrush.matchStrength;
    st.skipOtherGround = g_grassBrush.skipOtherGround;
    st.skipTolerance = g_grassBrush.skipTolerance;
    if (g_grassBrush.hasPickedColor)
    {
        st.refColor[0] = g_grassBrush.pickedColor[0];
        st.refColor[1] = g_grassBrush.pickedColor[1];
        st.refColor[2] = g_grassBrush.pickedColor[2];
    }
    return st;
}

RdGrassStroke ps2xGrassPrepareArea(const std::vector<float> &pts) // FEAT-COLOR
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    RdGrassStroke st{};
    const size_t n = pts.size() / 3u;
    if (n < 3u)
        return st;
    float cx = 0.0f, cy = 0.0f, cz = 0.0f;
    for (size_t i = 0; i < n; ++i)
    {
        cx += pts[i * 3u + 0u];
        cy += pts[i * 3u + 1u];
        cz += pts[i * 3u + 2u];
    }
    cx /= static_cast<float>(n);
    cy /= static_cast<float>(n);
    cz /= static_cast<float>(n);
    st.isArea = true;
    st.areaLegacyRange = false;
    st.stayLevel = g_grassBrush.stayLevel;
    st.preset = g_grassBrush.preset; // FEAT-GRASSPRESET
    st.areaPts = pts;
    st.pos[0] = cx; st.pos[1] = cy; st.pos[2] = cz;
    st.normal[0] = 0.0f; st.normal[1] = 1.0f; st.normal[2] = 0.0f;
    st.height = g_grassBrush.height;
    st.edgeHeight = g_grassBrush.edgeHeight;
    st.softEdge = g_grassBrush.softEdge;
    st.density = g_grassBrush.density;
    st.color[0] = g_grassBrush.color[0];
    st.color[1] = g_grassBrush.color[1];
    st.color[2] = g_grassBrush.color[2];
    st.refY = pts[1];
    st.maxSlopeDeg = g_grassBrush.maxSlopeDeg;
    st.heightRange = g_grassBrush.heightRange;
    st.noStack = g_grassBrush.noStack;
    st.seed = 0x5A17C3E1u ^
              (static_cast<uint32_t>(g_grassStrokes.size()) * 2654435761u) ^
              (static_cast<uint32_t>(std::round(cx * 10.0f)) * 73856093u) ^
              (static_cast<uint32_t>(std::round(cz * 10.0f)) * 19349663u);
    st.matchGround = g_grassBrush.matchGround;
    st.matchStrength = g_grassBrush.matchStrength;
    st.skipOtherGround = g_grassBrush.skipOtherGround;
    st.skipTolerance = g_grassBrush.skipTolerance;
    if (g_grassBrush.hasPickedColor)
    {
        st.refColor[0] = g_grassBrush.pickedColor[0];
        st.refColor[1] = g_grassBrush.pickedColor[1];
        st.refColor[2] = g_grassBrush.pickedColor[2];
    }
    return st;
}

int ps2xGrassCommitSampledStroke(const RdGrassStroke &st) // FEAT-COLOR
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (g_grassStrokes.size() >= kRdMaxGrassStrokes)
        return -1;
    recordUndoBeforeChangeLocked();
    g_grassStrokes.push_back(st);
    ++g_grassGen;
    g_unsaved = true;
    return static_cast<int>(g_grassStrokes.size()) - 1;
}

void ps2xGrassSetPreset(int preset) // FEAT-GRASSPRESET
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    const int p = std::clamp(preset, 0, 2);
    g_grassBrush.preset = p;
    if (p == kGrassPresetMeadow)
    {
        g_grassBrush.height = 14.0f; // FEAT-GRASSSOFT
        g_grassBrush.edgeHeight = 11.0f;
        g_grassBrush.density = 2000.0f;
        g_grassBrush.matchGround = true;
    }
    else if (p == kGrassPresetTallField)
    {
        g_grassBrush.height = 75.0f;
        g_grassBrush.edgeHeight = 55.0f;
        g_grassBrush.density = 350.0f;
        g_grassBrush.matchGround = true;
    }
    else
    {
        g_grassBrush.height = 35.0f;
        g_grassBrush.edgeHeight = 21.0f;
        g_grassBrush.density = 300.0f;
        g_grassBrush.matchGround = false;
    }
}

void ps2xGrassCyclePreset() // FEAT-GRASSPRESET
{
    int nextPreset = 0;
    {
        std::lock_guard<std::mutex> lock(g_lampsMutex);
        nextPreset = (g_grassBrush.preset + 1) % 3;
    }
    ps2xGrassSetPreset(nextPreset);
}

namespace
{
std::mutex g_camPosMutex;
float g_camPos[3] = {0.0f, 0.0f, 0.0f};
bool g_hasCamPos = false;
} // namespace

void ps2xEnhSetCameraPos(const float pos[3]) // FEAT-T4
{
    if (!pos) return;
    std::lock_guard<std::mutex> lock(g_camPosMutex);
    g_camPos[0] = pos[0];
    g_camPos[1] = pos[1];
    g_camPos[2] = pos[2];
    g_hasCamPos = true;
}

bool ps2xEnhGetCameraPos(float out[3]) // FEAT-T4
{
    if (!out) return false;
    std::lock_guard<std::mutex> lock(g_camPosMutex);
    if (!g_hasCamPos) return false;
    out[0] = g_camPos[0];
    out[1] = g_camPos[1];
    out[2] = g_camPos[2];
    return true;
}

int ps2xClonesAdd(const std::string &source, const float pos[3], float yaw) // FEAT-T5
{
    if (source.empty())
        return -1;
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (g_clones.size() >= kRdMaxClones)
        return -1;
    RdClone c;
    c.source = source;
    if (pos)
    {
        c.pos[0] = pos[0];
        c.pos[1] = pos[1];
        c.pos[2] = pos[2];
    }
    c.yaw = yaw;
    g_clones.push_back(std::move(c));
    g_selectedClone = static_cast<int>(g_clones.size()) - 1;
    g_clonesUnsaved = true;
    return g_selectedClone;
}

bool ps2xClonesSelect(int index) // FEAT-T5
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (index < -1 || index >= static_cast<int>(g_clones.size()))
        return false;
    g_selectedClone = index;
    return true;
}

bool ps2xClonesUpdate(int index, const RdClone &c) // FEAT-T5
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (index < 0 || index >= static_cast<int>(g_clones.size()))
        return false;
    g_clones[static_cast<size_t>(index)] = c;
    g_clonesUnsaved = true;
    return true;
}

bool ps2xClonesDuplicate(int index) // FEAT-T5
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (index < 0 || index >= static_cast<int>(g_clones.size()) || g_clones.size() >= kRdMaxClones)
        return false;
    RdClone copy = g_clones[static_cast<size_t>(index)];
    copy.pos[0] += 25.0f;
    g_clones.push_back(std::move(copy));
    g_selectedClone = static_cast<int>(g_clones.size()) - 1;
    g_clonesUnsaved = true;
    return true;
}

bool ps2xClonesDelete(int index) // FEAT-T5
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (index < 0 || index >= static_cast<int>(g_clones.size()))
        return false;
    g_clones.erase(g_clones.begin() + index);
    if (g_clones.empty())
        g_selectedClone = -1;
    else if (g_selectedClone >= static_cast<int>(g_clones.size()))
        g_selectedClone = static_cast<int>(g_clones.size()) - 1;
    g_clonesUnsaved = true;
    return true;
}

bool ps2xClonesSave() // FEAT-T5
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (g_stage.empty())
        return false;
    const std::filesystem::path dir = getLampsDir();
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const std::filesystem::path path = dir / (g_stage + ".clones.ini");
    std::ofstream f(path, std::ios::trunc);
    if (!f.is_open())
        return false;
    f << "# Clones for " << g_stage << "\n";
    for (const RdClone &c : g_clones)
    {
        char buf[256];
        f << "[clone]\n";
        f << "source=" << c.source << "\n";
        std::snprintf(buf, sizeof(buf), "pos=%.3f,%.3f,%.3f\n", c.pos[0], c.pos[1], c.pos[2]);
        f << buf;
        std::snprintf(buf, sizeof(buf), "yaw=%.2f\nscale=%.4f\ntint=%.4f,%.4f,%.4f\n",
                      c.yaw, c.scale, c.tint[0], c.tint[1], c.tint[2]);
        f << buf;
    }
    f.flush();
    g_clonesUnsaved = false;
    g_clonesFileExists = std::filesystem::exists(path, ec);
    g_clonesFileMtime = g_clonesFileExists ? std::filesystem::last_write_time(path, ec) : std::filesystem::file_time_type{};
    ps2xSafeLog("[clones] saved %zu clones to %s\n", g_clones.size(), path.string().c_str());
    return true;
}

// FEAT-T115: Emitter table (shared across all areas)
namespace
{
void refreshEmittersEnabledLocked()
{
    bool anyEn = false;
    for (const RdEmitterEntry &e : g_emitters)
        if (e.enabled) { anyEn = true; break; }
    g_emittersHasEnabled.store(anyEn, std::memory_order_relaxed);
}
} // namespace

std::vector<RdEmitterEntry> ps2xEmittersGet()
{
    if (!g_emittersLoaded.load(std::memory_order_acquire))
        ps2xLampsTick(std::string());
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    return g_emitters;
}

bool ps2xEmittersHasEnabled()
{
    if (!g_emittersLoaded.load(std::memory_order_acquire))
        ps2xLampsTick(std::string());
    return g_emittersHasEnabled.load(std::memory_order_relaxed);
}

bool ps2xEmittersFind(uint64_t hash, RdEmitterEntry &out)
{
    if (!g_emittersLoaded.load(std::memory_order_acquire))
        ps2xLampsTick(std::string());
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    for (const RdEmitterEntry &e : g_emitters)
    {
        if (e.hash == hash)
        {
            out = e;
            return true;
        }
    }
    return false;
}

int ps2xEmittersAdd(const RdEmitterEntry &entry)
{
    if (entry.hash == 0ull)
        return -1;
    if (!g_emittersLoaded.load(std::memory_order_acquire))
        ps2xLampsTick(std::string());
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    for (size_t i = 0; i < g_emitters.size(); ++i)
    {
        if (g_emitters[i].hash == entry.hash)
            return static_cast<int>(i);
    }
    RdEmitterEntry e = entry;
    if (e.name.empty())
    {
        char nb[32];
        std::snprintf(nb, sizeof(nb), "emitter_%04llx", static_cast<unsigned long long>(e.hash & 0xFFFFull));
        e.name = nb;
    }
    if (e.tmpl.empty())
        e.tmpl = "steady";
    g_emitters.push_back(std::move(e));
    g_emittersUnsaved = true;
    refreshEmittersEnabledLocked();
    return static_cast<int>(g_emitters.size()) - 1;
}

bool ps2xEmittersUpdate(int index, const RdEmitterEntry &entry)
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (index < 0 || index >= static_cast<int>(g_emitters.size()))
        return false;
    RdEmitterEntry e = entry;
    e.glow = std::clamp(e.glow, 0.0f, 2.0f);
    e.intensity = std::max(e.intensity, 0.0f);
    e.radius = std::max(e.radius, 10.0f);
    e.mergeDist = std::max(e.mergeDist, 0.0f);
    if (e.tmpl.empty())
        e.tmpl = "steady";
    g_emitters[static_cast<size_t>(index)] = std::move(e);
    g_emittersUnsaved = true;
    refreshEmittersEnabledLocked();
    return true;
}

bool ps2xEmittersDelete(int index)
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (index < 0 || index >= static_cast<int>(g_emitters.size()))
        return false;
    g_emitters.erase(g_emitters.begin() + index);
    g_emittersUnsaved = true;
    refreshEmittersEnabledLocked();
    return true;
}

bool ps2xEmittersSave()
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    const std::filesystem::path dir = getLampsDir();
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const std::filesystem::path path = dir / "emitters.ini";
    std::ofstream f(path, std::ios::trunc);
    if (!f.is_open())
        return false;
    f << "# Emitter table (shared across all areas)\n";
    for (const RdEmitterEntry &e : g_emitters)
    {
        char buf[256];
        f << "[emitter]\n";
        std::snprintf(buf, sizeof(buf), "hash=%016llx\n", static_cast<unsigned long long>(e.hash));
        f << buf;
        f << "name=" << e.name << "\n";
        std::snprintf(buf, sizeof(buf), "color=%.3f,%.3f,%.3f\nintensity=%.3f\nradius=%.1f\nglow=%.3f\nenabled=%d\nstatic=%d\nmergeDist=%.1f\n",
                      e.color[0], e.color[1], e.color[2], e.intensity, e.radius, e.glow, e.enabled ? 1 : 0, e.isStatic ? 1 : 0, e.mergeDist);
        f << buf;
        f << "template=" << (e.tmpl.empty() ? "steady" : e.tmpl) << "\n";
    }
    f.flush();
    g_emittersUnsaved = false;
    ps2xSafeLog("[emitters] saved %zu entries to %s\n", g_emitters.size(), path.string().c_str());
    return true;
}

bool ps2xEmittersUnsaved()
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    return g_emittersUnsaved;
}

// FEAT-T115b: Remembered static emitters per area
namespace
{
constexpr size_t kRdMaxRememberedEmitters = 128u;
std::mutex g_rememberedMutex;
std::vector<RdRememberedEmitter> g_remembered;
std::string g_rememberedStage;
bool g_rememberedDirty = false;
bool g_rememberedHasSaveTime = false;
std::chrono::steady_clock::time_point g_rememberedLastSave{};

std::string sanitiseStageName(const std::string &stage)
{
    if (stage.empty())
        return {};
    const size_t slash = stage.find_last_of("/\\");
    std::string name = (slash == std::string::npos) ? stage : stage.substr(slash + 1u);
    name = trimStr(name);
    if (name.empty() || name == "." || name == "..")
        return {};
    for (char &ch : name)
    {
        const unsigned char uch = static_cast<unsigned char>(ch);
        if (uch < 32u || ch == '<' || ch == '>' || ch == ':' || ch == '"' ||
            ch == '/' || ch == '\\' || ch == '|' || ch == '?' || ch == '*')
        {
            ch = '_';
        }
    }
    return name;
}

std::filesystem::path getRememberedPath(const std::string &stage)
{
    const std::string clean = sanitiseStageName(stage);
    if (clean.empty())
        return {};
    return getLampsDir() / (clean + ".emitted.ini");
}

void loadRememberedLocked(const std::string &stage)
{
    g_remembered.clear();
    g_rememberedDirty = false;
    const std::filesystem::path path = getRememberedPath(stage);
    if (path.empty())
        return;
    std::error_code ec;
    if (!std::filesystem::exists(path, ec))
        return;
    std::ifstream f(path);
    if (!f.is_open())
        return;
    std::string line;
    RdRememberedEmitter cur{};
    bool hasHash = false;
    while (std::getline(f, line))
    {
        const std::string t = trimStr(line);
        if (t.empty() || t[0] == '#' || t[0] == ';')
            continue;
        if (t[0] == '[')
        {
            cur = RdRememberedEmitter{};
            hasHash = false;
            continue;
        }
        const size_t eq = t.find('=');
        if (eq == std::string::npos)
            continue;
        const std::string key = trimStr(t.substr(0, eq));
        const std::string val = trimStr(t.substr(eq + 1u));
        if (key == "hash")
        {
            cur.hash = std::strtoull(val.c_str(), nullptr, 16);
            hasHash = (cur.hash != 0ull);
        }
        else if (key == "pos" && hasHash)
        {
            if (std::sscanf(val.c_str(), "%f,%f,%f", &cur.pos[0], &cur.pos[1], &cur.pos[2]) == 3)
            {
                if (g_remembered.size() < kRdMaxRememberedEmitters)
                    g_remembered.push_back(cur);
                cur = RdRememberedEmitter{};
                hasHash = false;
            }
        }
    }
    ps2xSafeLog("[emitters] loaded %zu remembered entries from %s\n", g_remembered.size(), path.string().c_str());
}

bool saveRememberedLocked(const std::string &stage)
{
    const std::filesystem::path path = getRememberedPath(stage);
    if (path.empty())
        return false;
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream f(path, std::ios::trunc);
    if (!f.is_open())
        return false;
    f << "# Remembered static emitters for " << sanitiseStageName(stage) << "\n";
    for (const RdRememberedEmitter &re : g_remembered)
    {
        char buf[128];
        std::snprintf(buf, sizeof(buf), "hash=%016llx\npos=%.3f,%.3f,%.3f\n",
                      static_cast<unsigned long long>(re.hash),
                      re.pos[0], re.pos[1], re.pos[2]);
        f << buf;
    }
    f.flush();
    g_rememberedDirty = false;
    g_rememberedLastSave = std::chrono::steady_clock::now();
    g_rememberedHasSaveTime = true;
    ps2xSafeLog("[emitters] saved %zu remembered entries to %s\n", g_remembered.size(), path.string().c_str());
    return true;
}
} // namespace

std::vector<RdRememberedEmitter> ps2xEmittersRememberedGet()
{
    std::lock_guard<std::mutex> lock(g_rememberedMutex);
    return g_remembered;
}

int ps2xEmittersRememberedCount()
{
    std::lock_guard<std::mutex> lock(g_rememberedMutex);
    return static_cast<int>(g_remembered.size());
}

bool ps2xEmittersRemember(const std::string &stage, uint64_t hash, const float pos[3], float mergeDist)
{
    if (hash == 0ull || !pos)
        return false;
    std::lock_guard<std::mutex> lock(g_rememberedMutex);
    if (stage != g_rememberedStage)
    {
        if (g_rememberedDirty && !g_rememberedStage.empty())
            saveRememberedLocked(g_rememberedStage);
        g_rememberedStage = stage;
        loadRememberedLocked(g_rememberedStage);
    }
    const float md = std::max(0.0f, mergeDist);
    const float mdSq = md * md;
    for (const RdRememberedEmitter &re : g_remembered)
    {
        if (re.hash != hash)
            continue;
        const float dx = re.pos[0] - pos[0];
        const float dy = re.pos[1] - pos[1];
        const float dz = re.pos[2] - pos[2];
        if (dx * dx + dy * dy + dz * dz <= mdSq)
            return false;
    }
    if (g_remembered.size() >= kRdMaxRememberedEmitters)
        return false;
    RdRememberedEmitter added;
    added.hash = hash;
    added.pos[0] = pos[0];
    added.pos[1] = pos[1];
    added.pos[2] = pos[2];
    g_remembered.push_back(added);
    g_rememberedDirty = true;
    const auto now = std::chrono::steady_clock::now();
    if (!g_rememberedHasSaveTime || (now - g_rememberedLastSave >= std::chrono::seconds(10)))
    {
        saveRememberedLocked(g_rememberedStage);
    }
    return true;
}

void ps2xEmittersForgetRemembered()
{
    std::lock_guard<std::mutex> lock(g_rememberedMutex);
    g_remembered.clear();
    g_rememberedDirty = false;
    const std::filesystem::path path = getRememberedPath(g_rememberedStage);
    if (!path.empty())
    {
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
}

void ps2xEmittersShutdown()
{
    std::lock_guard<std::mutex> lock(g_rememberedMutex);
    if (g_rememberedDirty && !g_rememberedStage.empty())
        saveRememberedLocked(g_rememberedStage);
}
