#pragma once
// FEAT-LAMP
#include <cmath> // FEAT-SHAPE
#include <cstdint>
#include <string>
#include <vector>

constexpr uint32_t kRdMaxLamps = 32u;
constexpr uint32_t kRdMaxBeams = 16u; // FEAT-BEAM
constexpr uint32_t kRdMaxPuffs = 128u; // FEAT-MIST
constexpr uint32_t kRdMaxGrassStrokes = 2048u; // FEAT-GRASS FEAT-GRASS2
constexpr uint32_t kRdMaxAreaPoints = 32u; // FEAT-AREA

enum RdGrassTool // FEAT-GRASS2 FEAT-GRASS3
{
    kGrassPlant = 1,
    kGrassTaller = 2,
    kGrassShorter = 3,
    kGrassThicker = 4,
    kGrassThinner = 5,
    kGrassRecolour = 6,
    kGrassTrim = 7
};

enum RdBrushShape // FEAT-SHAPE
{
    kBrushCircle = 0,
    kBrushSquare = 1,
    kBrushRectangle = 2
};

inline bool rdBrushInside(int shape, float angleDeg, float aspect, float radius,
                          float dx, float dz, float *outEdgeFrac = nullptr) // FEAT-SHAPE
{
    const float r = (radius > 1.0f) ? radius : 1.0f;
    if (shape == kBrushCircle)
    {
        const float d = std::sqrt(dx * dx + dz * dz);
        const float ef = d / r;
        if (outEdgeFrac) *outEdgeFrac = (ef > 1.0f) ? 1.0f : ef;
        return d <= r;
    }
    const float rad = angleDeg * (3.14159265358979323846f / 180.0f);
    const float c = std::cos(rad);
    const float s = std::sin(rad);
    const float lx = dx * c + dz * s;
    const float lz = -dx * s + dz * c;
    const float hx = r;
    const float asp = (shape == kBrushRectangle) ? ((aspect < 1.0f) ? 1.0f : (aspect > 8.0f ? 8.0f : aspect)) : 1.0f;
    const float hz = r / asp;
    const float nx = std::fabs(lx) / hx;
    const float nz = std::fabs(lz) / hz;
    const float ef = (nx > nz) ? nx : nz;
    if (outEdgeFrac) *outEdgeFrac = (ef > 1.0f) ? 1.0f : ef;
    return ef <= 1.0f;
}

struct RdGrassStroke // FEAT-GRASS FEAT-GRASS2 FEAT-GRASS3 FEAT-SHAPE FEAT-AREA
{
    bool isMod = false;
    bool isArea = false; // FEAT-AREA
    std::vector<float> areaPts; // FEAT-AREA: flattened x,y,z triples
    float pos[3] = {0.0f, 0.0f, 0.0f};
    float normal[3] = {0.0f, 1.0f, 0.0f};
    float radius = 150.0f;
    float height = 35.0f;
    float edgeHeight = 21.0f;
    float softEdge = 0.4f;
    float density = 300.0f;
    float color[3] = {0.36f, 0.55f, 0.18f};
    uint32_t seed = 1u;
    int tool = kGrassPlant;
    float strength = 0.25f;
    float refY = 0.0f;
    float maxSlopeDeg = 90.0f;
    float heightRange = 1e9f;
    bool noStack = false; // FEAT-AIDS
    int shape = kBrushCircle; // FEAT-SHAPE
    float angle = 0.0f;       // FEAT-SHAPE
    float aspect = 1.0f;      // FEAT-SHAPE
};

struct RdGrassBrush // FEAT-GRASS FEAT-GRASS2 FEAT-GRASS3 FEAT-SHAPE
{
    bool active = false;
    float radius = 150.0f;
    float height = 35.0f;
    float edgeHeight = 21.0f;
    float softEdge = 0.4f;
    float density = 300.0f;
    float color[3] = {0.36f, 0.55f, 0.18f};
    bool placeOnce = false;
    int tool = kGrassPlant;
    float strength = 0.25f;
    bool stayLevel = true;
    float maxSlopeDeg = 45.0f;
    float heightRange = 40.0f;
    bool noStack = true; // FEAT-AIDS
    int shape = kBrushCircle; // FEAT-SHAPE
    float angle = 0.0f;       // FEAT-SHAPE
    float aspect = 3.0f;      // FEAT-SHAPE
};

struct RdPuff // FEAT-MIST
{
    float pos[3] = {0.0f, 0.0f, 0.0f};
    float radius = 150.0f;
    float height = 60.0f;
    float density = 0.35f;
    float color[3] = {0.75f, 0.78f, 0.82f};
};

struct RdMistBrush // FEAT-MIST FEAT-SHAPE
{
    bool active = false;
    float radius = 150.0f;
    float height = 60.0f;
    float density = 0.35f;
    float color[3] = {0.75f, 0.78f, 0.82f};
    bool noStack = true; // FEAT-AIDS
    int shape = kBrushCircle; // FEAT-SHAPE
    float angle = 0.0f;       // FEAT-SHAPE
    float aspect = 3.0f;      // FEAT-SHAPE
};

struct RdLamp
{
    float pos[3] = {0.0f, 0.0f, 0.0f};
    float color[3] = {1.0f, 0.75f, 0.45f};
    float intensity = 1.5f;
    float radius = 250.0f;
    float glow = 0.4f;      // FEAT-GLOW
    float glowSize = 40.0f; // FEAT-GLOW
    float flicker = 0.0f;   // FEAT-GLOW
};

struct RdBeam // FEAT-BEAM
{
    float pos[3] = {0.0f, 0.0f, 0.0f};
    float dir[3] = {0.0f, 0.0f, 1.0f};
    float length = 600.0f;
    float width = 40.0f;
    float spread = 0.5f;
    float color[3] = {1.0f, 0.9f, 0.7f};
    float intensity = 0.6f;
};

struct RdLampSnapshot
{
    std::vector<RdLamp> lamps;
    int selected = -1;
    std::vector<RdBeam> beams; // FEAT-BEAM
    int selectedBeam = -1;     // FEAT-BEAM
    bool showBeams = true;     // FEAT-BEAM
    std::vector<RdPuff> puffs; // FEAT-MIST
    RdMistBrush brush;         // FEAT-MIST
    std::vector<RdGrassStroke> grassStrokes; // FEAT-GRASS
    RdGrassBrush grassBrush;                 // FEAT-GRASS
    uint64_t grassGen = 0;                   // FEAT-GRASS
    bool highlightMist = false;              // FEAT-AIDS
    bool areaMode = false;                   // FEAT-AREA
    std::vector<float> areaPts;              // FEAT-AREA: flattened x,y,z triples
    int undoCount = 0;         // FEAT-UNDO
    int redoCount = 0;         // FEAT-UNDO
    bool unsaved = false;
    std::string stage;
    std::string filePath;
};

void ps2xLampsTick(const std::string &stageName);
RdLampSnapshot ps2xLampsSnapshot();
int ps2xLampsAddAt(const float pos[3]);
bool ps2xLampsSelect(int index);
bool ps2xLampsUpdate(int index, const RdLamp &lamp);
bool ps2xLampsDelete(int index);
bool ps2xLampsSave();

float ps2xLampsGetPlaceHeight(); // FEAT-PICK
void ps2xLampsSetPlaceHeight(float h); // FEAT-PICK
void ps2xLampsSetPointer(bool valid, float u, float v); // FEAT-PICK
void ps2xLampsPushMouseButton(bool down); // FEAT-PICK
void ps2xLampsTakePointer(bool &valid, float &u, float &v, bool &pressedEdge, bool &releasedEdge, bool &held); // FEAT-PICK

int ps2xBeamsAddAt(const float pos[3], const float dir[3]); // FEAT-BEAM
bool ps2xBeamsSelect(int index); // FEAT-BEAM
bool ps2xBeamsUpdate(int index, const RdBeam &beam); // FEAT-BEAM
bool ps2xBeamsDelete(int index); // FEAT-BEAM
void ps2xBeamsSetShow(bool show); // FEAT-BEAM

void ps2xMistBrushToggle(); // FEAT-MIST
bool ps2xMistBrushActive(); // FEAT-MIST
void ps2xMistBrushSet(const RdMistBrush &b); // FEAT-MIST
void ps2xMistBrushScaleRadius(float mul); // FEAT-MIST
void ps2xMistSetCtrl(bool down); // FEAT-MIST
bool ps2xMistCtrlDown(); // FEAT-MIST
int ps2xMistAddPuff(const float pos[3]); // FEAT-MIST
int ps2xMistEraseNear(const float pos[3], float radius); // FEAT-MIST
void ps2xMistClearAll(); // FEAT-MIST

void ps2xLampsBeginUndoGroup(); // FEAT-UNDO
void ps2xLampsEndUndoGroup();   // FEAT-UNDO
bool ps2xLampsUndo();          // FEAT-UNDO
bool ps2xLampsRedo();          // FEAT-UNDO

void ps2xGrassBrushToggle(); // FEAT-GRASS
bool ps2xGrassBrushActive(); // FEAT-GRASS
void ps2xGrassBrushSet(const RdGrassBrush &b); // FEAT-GRASS
void ps2xGrassBrushScaleRadius(float mul); // FEAT-GRASS
int ps2xGrassAddStroke(const float pos[3], const float normal[3], float refY); // FEAT-GRASS FEAT-GRASS3
int ps2xGrassAddMod(const float pos[3], int tool, float strength); // FEAT-GRASS2
void ps2xGrassSetTool(int tool); // FEAT-GRASS2
void ps2xGrassTogglePlaceOnce(); // FEAT-GRASS3
void ps2xGrassToggleStayLevel(); // FEAT-GRASS3
void ps2xGrassAdjustSoftEdge(float delta); // FEAT-GRASS3
void ps2xMistToggleNoStack(); // FEAT-AIDS
void ps2xGrassToggleNoStack(); // FEAT-AIDS
void ps2xMistToggleHighlight(); // FEAT-AIDS
void ps2xMistSetHighlight(bool on); // FEAT-AIDS
void ps2xBrushCycleShape(); // FEAT-SHAPE
void ps2xBrushRotate(float deltaDeg); // FEAT-SHAPE
int ps2xGrassEraseNear(const float pos[3], float radius); // FEAT-GRASS
void ps2xGrassClearAll(); // FEAT-GRASS

// FEAT-AREA: polygon helpers (XZ plane) & area selector
inline bool rdPolyPointInXZ(const float *pts3, size_t n, float px, float pz)
{
    if (n < 3u) return false;
    bool inside = false;
    for (size_t i = 0, j = n - 1u; i < n; j = i++)
    {
        const float xi = pts3[i * 3u + 0u], zi = pts3[i * 3u + 2u];
        const float xj = pts3[j * 3u + 0u], zj = pts3[j * 3u + 2u];
        if (((zi > pz) != (zj > pz)) &&
            (px < (xj - xi) * (pz - zi) / ((zj - zi) + 1e-20f) + xi))
            inside = !inside;
    }
    return inside;
}

inline float rdPolyDistToEdgeXZ(const float *pts3, size_t n, float px, float pz)
{
    if (n < 2u) return 0.0f;
    float bestD2 = 1e30f;
    for (size_t i = 0, j = n - 1u; i < n; j = i++)
    {
        const float ax = pts3[j * 3u + 0u], az = pts3[j * 3u + 2u];
        const float bx = pts3[i * 3u + 0u], bz = pts3[i * 3u + 2u];
        const float abx = bx - ax, abz = bz - az;
        const float ab2 = abx * abx + abz * abz;
        float t = (ab2 > 1e-12f) ? (((px - ax) * abx + (pz - az) * abz) / ab2) : 0.0f;
        if (t < 0.0f) t = 0.0f;
        if (t > 1.0f) t = 1.0f;
        const float dx = px - (ax + abx * t);
        const float dz = pz - (az + abz * t);
        const float d2 = dx * dx + dz * dz;
        if (d2 < bestD2) bestD2 = d2;
    }
    return std::sqrt(bestD2);
}

inline float rdPolyAreaXZ(const float *pts3, size_t n)
{
    if (n < 3u) return 0.0f;
    double sum = 0.0;
    for (size_t i = 0, j = n - 1u; i < n; j = i++)
    {
        sum += static_cast<double>(pts3[j * 3u + 0u]) * static_cast<double>(pts3[i * 3u + 2u]) -
               static_cast<double>(pts3[i * 3u + 0u]) * static_cast<double>(pts3[j * 3u + 2u]);
    }
    return static_cast<float>(std::fabs(sum) * 0.5);
}

bool ps2xAreaMode();
void ps2xAreaSetMode(bool on);
void ps2xAreaToggleMode();
bool ps2xAreaAddPoint(const float pt[3]);
void ps2xAreaPopPoint();
void ps2xAreaClearPoints();
void ps2xAreaRequestFill();
bool ps2xAreaTakeFillRequest(std::vector<float> &outPts);
int ps2xGrassAddArea(const std::vector<float> &pts);
bool ps2xGrassDeleteEntry(int index);
bool ps2xGrassDeleteAreaAt(float px, float pz);
int ps2xMistFillPuffs(const std::vector<RdPuff> &newPuffs);
