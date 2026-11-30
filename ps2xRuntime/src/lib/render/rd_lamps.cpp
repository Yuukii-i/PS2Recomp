// FEAT-LAMP
#include "rd_lamps.h"

#include <cctype>
#include <cmath> // FEAT-BEAM
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>

extern void ps2xSafeLog(const char *fmt, ...);

namespace
{
std::mutex g_lampsMutex;
std::vector<RdLamp> g_lamps;
int g_selected = -1;
std::vector<RdBeam> g_beams; // FEAT-BEAM
int g_selectedBeam = -1;     // FEAT-BEAM
bool g_showBeams = true;     // FEAT-BEAM
std::vector<RdPuff> g_puffs; // FEAT-MIST
RdMistBrush g_brush;         // FEAT-MIST
std::vector<RdGrassStroke> g_grassStrokes; // FEAT-GRASS
RdGrassBrush g_grassBrush;                 // FEAT-GRASS
uint64_t g_grassGen = 0;                   // FEAT-GRASS
uint32_t g_grassNextSeed = 1u;             // FEAT-GRASS
bool g_ctrlDown = false;     // FEAT-MIST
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

bool lampEqual(const RdLamp &a, const RdLamp &b) // FEAT-UNDO
{
    return a.pos[0] == b.pos[0] && a.pos[1] == b.pos[1] && a.pos[2] == b.pos[2] &&
           a.color[0] == b.color[0] && a.color[1] == b.color[1] && a.color[2] == b.color[2] &&
           a.intensity == b.intensity && a.radius == b.radius &&
           a.glow == b.glow && a.glowSize == b.glowSize && a.flicker == b.flicker;
}

bool beamEqual(const RdBeam &a, const RdBeam &b) // FEAT-UNDO
{
    return a.pos[0] == b.pos[0] && a.pos[1] == b.pos[1] && a.pos[2] == b.pos[2] &&
           a.dir[0] == b.dir[0] && a.dir[1] == b.dir[1] && a.dir[2] == b.dir[2] &&
           a.length == b.length && a.width == b.width && a.spread == b.spread &&
           a.color[0] == b.color[0] && a.color[1] == b.color[1] && a.color[2] == b.color[2] &&
           a.intensity == b.intensity;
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

void loadLampsLocked(const std::filesystem::path &path)
{
    g_lamps.clear();
    g_beams.clear(); // FEAT-BEAM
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
                const int n = std::sscanf(val.c_str(), "%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f",
                                          &l.pos[0], &l.pos[1], &l.pos[2],
                                          &l.color[0], &l.color[1], &l.color[2],
                                          &l.intensity, &l.radius,
                                          &l.glow, &l.glowSize, &l.flicker); // FEAT-GLOW
                if (n >= 8)
                {
                    if (n < 11) // FEAT-GLOW: old 8-value lines keep defaults
                    {
                        l.glow = 0.4f;
                        l.glowSize = 40.0f;
                        l.flicker = 0.0f;
                    }
                    g_lamps.push_back(l);
                }
            }
            else if (key == "beam" && g_beams.size() < kRdMaxBeams) // FEAT-BEAM
            {
                RdBeam b;
                if (std::sscanf(val.c_str(), "%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f",
                                &b.pos[0], &b.pos[1], &b.pos[2],
                                &b.dir[0], &b.dir[1], &b.dir[2],
                                &b.length, &b.width, &b.spread,
                                &b.color[0], &b.color[1], &b.color[2],
                                &b.intensity) == 13)
                {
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
                const int n = std::sscanf(val.c_str(), "%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%u,%f,%f,%f,%f,%f,%d,%d,%f,%f",
                                          &g.pos[0], &g.pos[1], &g.pos[2],
                                          &g.normal[0], &g.normal[1], &g.normal[2],
                                          &g.radius, &g.height, &g.density,
                                          &g.color[0], &g.color[1], &g.color[2],
                                          &g.seed, &g.edgeHeight, &g.softEdge,
                                          &g.refY, &g.maxSlopeDeg, &g.heightRange, &noStackInt,
                                          &g.shape, &g.angle, &g.aspect);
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
                        if (std::sscanf(cur, "%f,%f,%f,%f,%f,%f,%f,%u,%f,%f,%d",
                                        &g.height, &g.edgeHeight, &g.softEdge, &g.density,
                                        &g.color[0], &g.color[1], &g.color[2],
                                        &g.seed, &g.maxSlopeDeg, &g.heightRange, &noStackInt) == 11)
                        {
                            g.noStack = (noStackInt != 0);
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
} // namespace

void ps2xLampsTick(const std::string &stageName)
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    const std::filesystem::path path = stageName.empty() ? std::filesystem::path()
                                                         : (getLampsDir() / (stageName + ".lights.ini"));
    if (stageName != g_stage)
    {
        g_stage = stageName;
        loadLampsLocked(path);
        return;
    }
    if (path.empty())
        return;

    std::error_code ec;
    const bool ex = std::filesystem::exists(path, ec);
    const auto mt = ex ? std::filesystem::last_write_time(path, ec) : std::filesystem::file_time_type{};
    if (ex != g_fileExists || mt != g_fileMtime)
        loadLampsLocked(path);
}

RdLampSnapshot ps2xLampsSnapshot()
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    RdLampSnapshot out;
    out.lamps = g_lamps;
    out.selected = g_selected;
    out.beams = g_beams; // FEAT-BEAM
    out.selectedBeam = g_selectedBeam; // FEAT-BEAM
    out.showBeams = g_showBeams; // FEAT-BEAM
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
        char buf[256];
        std::snprintf(buf, sizeof(buf), "lamp=%.3f,%.3f,%.3f,%.4f,%.4f,%.4f,%.4f,%.3f,%.4f,%.2f,%.4f\n",
                      l.pos[0], l.pos[1], l.pos[2],
                      l.color[0], l.color[1], l.color[2],
                      l.intensity, l.radius,
                      l.glow, l.glowSize, l.flicker); // FEAT-GLOW
        f << buf;
    }
    for (const RdBeam &b : g_beams) // FEAT-BEAM
    {
        char buf[320];
        std::snprintf(buf, sizeof(buf), "beam=%.3f,%.3f,%.3f,%.5f,%.5f,%.5f,%.2f,%.2f,%.3f,%.4f,%.4f,%.4f,%.4f\n",
                      b.pos[0], b.pos[1], b.pos[2],
                      b.dir[0], b.dir[1], b.dir[2],
                      b.length, b.width, b.spread,
                      b.color[0], b.color[1], b.color[2],
                      b.intensity);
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
            std::snprintf(buf, sizeof(buf), ",%.2f,%.2f,%.3f,%.2f,%.4f,%.4f,%.4f,%u,%.2f,%.2f,%d\n",
                          g.height, g.edgeHeight, g.softEdge, g.density,
                          g.color[0], g.color[1], g.color[2], g.seed,
                          g.maxSlopeDeg, g.heightRange, g.noStack ? 1 : 0);
            f << buf;
            continue;
        }
        else
        {
            std::snprintf(buf, sizeof(buf), "grass=%.3f,%.3f,%.3f,%.5f,%.5f,%.5f,%.2f,%.2f,%.2f,%.4f,%.4f,%.4f,%u,%.2f,%.3f,%.3f,%.2f,%.2f,%d,%d,%.2f,%.2f\n",
                          g.pos[0], g.pos[1], g.pos[2],
                          g.normal[0], g.normal[1], g.normal[2],
                          g.radius, g.height, g.density,
                          g.color[0], g.color[1], g.color[2],
                          g.seed, g.edgeHeight, g.softEdge,
                          g.refY, g.maxSlopeDeg, g.heightRange,
                          g.noStack ? 1 : 0,
                          g.shape, g.angle, g.aspect);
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

void ps2xMistBrushToggle() // FEAT-MIST
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    g_brush.active = !g_brush.active;
    if (g_brush.active)
        g_grassBrush.active = false; // FEAT-GRASS
}

bool ps2xMistBrushActive() // FEAT-MIST
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    return g_brush.active;
}

void ps2xMistBrushSet(const RdMistBrush &b) // FEAT-MIST
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    g_brush = b;
    if (g_brush.active)
        g_grassBrush.active = false; // FEAT-GRASS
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
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    g_grassBrush.active = !g_grassBrush.active;
    if (g_grassBrush.active)
        g_brush.active = false;
}

bool ps2xGrassBrushActive() // FEAT-GRASS
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    return g_grassBrush.active;
}

void ps2xGrassBrushSet(const RdGrassBrush &b) // FEAT-GRASS
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    g_grassBrush = b;
    if (g_grassBrush.active)
        g_brush.active = false;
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

bool ps2xAreaTakeFillRequest(std::vector<float> &outPts) // FEAT-AREA
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (!g_areaFillPending)
        return false;
    g_areaFillPending = false;
    if ((g_areaPts.size() / 3u) < 3u)
        return false;
    outPts = std::move(g_areaPts);
    g_areaPts.clear();
    return true;
}

int ps2xGrassAddArea(const std::vector<float> &pts) // FEAT-AREA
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
    st.refY = cy;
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
