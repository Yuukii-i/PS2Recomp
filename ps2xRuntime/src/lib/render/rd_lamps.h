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
constexpr uint32_t kRdMaxClones = 64u; // FEAT-T5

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

enum RdGrassPreset // FEAT-GRASSPRESET
{
    kGrassPresetTuft = 0,
    kGrassPresetMeadow = 1,
    kGrassPresetTallField = 2
};

struct RdGrassStroke // FEAT-GRASS FEAT-GRASS2 FEAT-GRASS3 FEAT-SHAPE FEAT-AREA FEAT-AREA2 FEAT-GRASSPRESET
{
    bool isMod = false;
    bool isArea = false;          // FEAT-AREA
    bool areaLegacyRange = false; // FEAT-AREA2: old garea= lines without stayLevel,refY
    bool stayLevel = true;        // FEAT-AREA2: per-area stayLevel flag
    int preset = kGrassPresetTuft; // FEAT-GRASSPRESET
    std::vector<float> areaPts;   // FEAT-AREA: flattened x,y,z triples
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
    bool hasColorGrid = false;       // FEAT-COLOR
    bool matchGround = false;        // FEAT-COLOR
    float matchStrength = 1.0f;      // FEAT-COLOR
    bool skipOtherGround = false;    // FEAT-COLOR
    float skipTolerance = 0.25f;     // FEAT-COLOR
    float colorMinX = 0.0f, colorMaxX = 0.0f; // FEAT-COLOR
    float colorMinZ = 0.0f, colorMaxZ = 0.0f; // FEAT-COLOR
    float refColor[3] = {0.36f, 0.55f, 0.18f}; // FEAT-COLOR
    float colorGrid[64][3]{};        // FEAT-COLOR: 8x8 XZ ground RGB samples
};

struct RdGrassBrush // FEAT-GRASS FEAT-GRASS2 FEAT-GRASS3 FEAT-SHAPE FEAT-COLOR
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
    bool matchGround = false;        // FEAT-COLOR
    float matchStrength = 1.0f;      // FEAT-COLOR
    bool skipOtherGround = false;    // FEAT-COLOR
    float skipTolerance = 0.25f;     // FEAT-COLOR
    bool hasPickedColor = false;     // FEAT-COLOR
    float pickedColor[3] = {0.36f, 0.55f, 0.18f}; // FEAT-COLOR
    int preset = kGrassPresetTuft;   // FEAT-GRASSPRESET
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

enum RdLampType // FEAT-T1
{
    kLampPoint = 0,
    kLampCone = 1,
    kLampDirectional = 2,
    kLampRect = 3
};

enum RdLampAnim // FEAT-T2
{
    kLampAnimSteady = 0,
    kLampAnimCandle = 1,
    kLampAnimBroken = 2,
    kLampAnimPulse = 3,
    kLampAnimMagic = 4,
    kLampAnimStrobe = 5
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
    int type = kLampPoint;  // FEAT-T1: 0 point, 1 cone/spot, 2 directional, 3 rectangle
    float yaw = 0.0f;       // FEAT-T1: degrees
    float pitch = -45.0f;   // FEAT-T1: degrees
    float coneAngle = 60.0f;// FEAT-T1: full cone angle in degrees
    float softness = 0.35f; // FEAT-T1: edge softness (0..1)
    float width = 80.0f;    // FEAT-T1: rectangle width
    float height = 80.0f;   // FEAT-T1: rectangle height
    bool showBeam = false;  // FEAT-T1: optional cone beam (FEAT-BEAM)
    int anim = kLampAnimSteady; // FEAT-T2
    float animSpeed = 1.0f;     // FEAT-T2
    float animAmount = 0.5f;    // FEAT-T2
    float animSeed = 0.0f;      // FEAT-T2
    float color2[3] = {0.45f, 0.75f, 1.0f}; // FEAT-T2: magic shimmer second colour
    bool nightOnly = false; // FEAT-T10: on only at night (night=1 in *.lights.ini)
};

struct RdAttachedLamp // FEAT-T4: lamp attached to a named game object/record
{
    std::string pattern;
    float offset[3] = {0.0f, 0.0f, 0.0f};
    float color[3] = {1.0f, 0.78f, 0.45f};
    float intensity = 1.5f;
    float radius = 120.0f;
    float glow = 0.4f;
    float glowSize = 40.0f;
    float flicker = 0.0f;
    int type = kLampPoint;
    float yaw = 0.0f;
    float pitch = -45.0f;
    float coneAngle = 60.0f;
    float softness = 0.35f;
    float width = 80.0f;
    float height = 80.0f;
    bool showBeam = false;
    int anim = kLampAnimSteady;
    float animSpeed = 1.0f;
    float animAmount = 0.5f;
    float animSeed = 0.0f;
    float color2[3] = {0.45f, 0.75f, 1.0f};
    bool nightOnly = false; // FEAT-T10
};

struct RdNamedObject // FEAT-T4: active scenery/actor record snapshot
{
    char name[36] = {};
    float matrix[4][4] = {};
};

struct RdClone // FEAT-T5: cloned scenery piece
{
    std::string source;
    float pos[3] = {0.0f, 0.0f, 0.0f};
    float yaw = 0.0f;
    float scale = 1.0f;
    float tint[3] = {1.0f, 1.0f, 1.0f};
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
    bool fromSun = false; // FEAT-BEAMSUN
};

struct RdBeamDraft // FEAT-BEAMDRAFT
{
    bool active = false;
    int editIndex = -1; // -1 = new beam, >= 0 = editing saved beam
    float source[3] = {0.0f, 0.0f, 0.0f};
    float target[3] = {0.0f, 0.0f, 600.0f};
    int selectedHandle = 1; // 0 = Source, 1 = Target
    bool stopAtTarget = true;
    float length = 600.0f;
    float width = 40.0f;
    float spread = 0.5f;
    float color[3] = {1.0f, 0.9f, 0.7f};
    float intensity = 0.6f;
    bool fromSun = false; // FEAT-BEAMSUN
    bool pendingInitHit = false;
};

inline RdBeam rdBeamFromDraft(const RdBeamDraft &d) // FEAT-BEAMDRAFT
{
    const float dx = d.target[0] - d.source[0];
    const float dy = d.target[1] - d.source[1];
    const float dz = d.target[2] - d.source[2];
    const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
    RdBeam b;
    b.pos[0] = d.source[0];
    b.pos[1] = d.source[1];
    b.pos[2] = d.source[2];
    if (dist > 1e-5f)
    {
        b.dir[0] = dx / dist;
        b.dir[1] = dy / dist;
        b.dir[2] = dz / dist;
    }
    else
    {
        b.dir[0] = 0.0f;
        b.dir[1] = 0.0f;
        b.dir[2] = 1.0f;
    }
    const float useDist = (dist > 1.0f) ? dist : 1.0f;
    b.length = d.stopAtTarget ? useDist : ((d.length > 1.0f) ? d.length : 1.0f);
    b.width = d.width;
    b.spread = d.spread;
    b.color[0] = d.color[0];
    b.color[1] = d.color[1];
    b.color[2] = d.color[2];
    b.intensity = d.intensity;
    b.fromSun = d.fromSun; // FEAT-BEAMSUN
    return b;
}

struct RdLampSnapshot
{
    std::vector<RdLamp> lamps;
    int selected = -1;
    std::vector<RdAttachedLamp> attachedLamps; // FEAT-T4
    int selectedAttached = -1;                 // FEAT-T4
    std::vector<RdClone> clones;               // FEAT-T5
    int selectedClone = -1;                    // FEAT-T5
    bool clonesUnsaved = false;                // FEAT-T5
    std::vector<RdBeam> beams; // FEAT-BEAM
    int selectedBeam = -1;     // FEAT-BEAM
    bool showBeams = true;     // FEAT-BEAM
    RdBeamDraft beamDraft;     // FEAT-BEAMDRAFT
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

int ps2xAttachedLampsAdd(const std::string &pattern); // FEAT-T4
bool ps2xAttachedLampsSelect(int index); // FEAT-T4
bool ps2xAttachedLampsUpdate(int index, const RdAttachedLamp &lamp); // FEAT-T4
bool ps2xAttachedLampsDelete(int index); // FEAT-T4
size_t ps2xSceneryNamedObjects(RdNamedObject *out, size_t max); // FEAT-T4
void ps2xEnhSetCameraPos(const float pos[3]); // FEAT-T4
bool ps2xEnhGetCameraPos(float out[3]); // FEAT-T4

int ps2xClonesAdd(const std::string &source, const float pos[3], float yaw = 0.0f); // FEAT-T5
bool ps2xClonesSelect(int index); // FEAT-T5
bool ps2xClonesUpdate(int index, const RdClone &c); // FEAT-T5
bool ps2xClonesDuplicate(int index); // FEAT-T5
bool ps2xClonesDelete(int index); // FEAT-T5
bool ps2xClonesSave(); // FEAT-T5
bool ps2xSceneryFindPieceIndex(const std::string &name, size_t &outPieceIdx); // FEAT-T5
bool ps2xSceneryGroundY(float x, float z, float refY, float &outY); // FEAT-T5

struct RdSkyPieceInfo // FEAT-T9
{
    char name[36] = {};
    float pos[3] = {};
    bool visible = true;
};
size_t ps2xScenerySkyPieces(RdSkyPieceInfo *out, size_t max); // FEAT-T9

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

bool ps2xBeamDraftActive(); // FEAT-BEAMDRAFT
void ps2xBeamDraftStartFromCamera(const float pos[3], const float fwd[3]); // FEAT-BEAMDRAFT
bool ps2xBeamDraftStartEdit(int index); // FEAT-BEAMDRAFT
void ps2xBeamDraftSet(const RdBeamDraft &draft); // FEAT-BEAMDRAFT
void ps2xBeamDraftAdjustHeight(float deltaY); // FEAT-BEAMDRAFT
void ps2xBeamDraftAdjustWidth(float mul); // FEAT-BEAMDRAFT
void ps2xBeamDraftAdjustSpread(float delta); // FEAT-BEAMDRAFT
bool ps2xBeamDraftConfirm(); // FEAT-BEAMDRAFT
void ps2xBeamDraftCancel(); // FEAT-BEAMDRAFT
bool ps2xBeamDraftSetFromSun(bool on); // FEAT-BEAMSUN
bool ps2xBeamDraftToggleFromSun(); // FEAT-BEAMSUN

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

enum RdAreaUse // FEAT-AREA2
{
    kAreaUseGrass = 0,
    kAreaUseFog = 1,
    kAreaUseCopy = 2
};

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

inline float rdColorGroundDist(const float a[3], const float b[3]) // FEAT-COLOR
{
    const float sumA = a[0] + a[1] + a[2] + 1e-4f;
    const float sumB = b[0] + b[1] + b[2] + 1e-4f;
    const float ca0 = a[0] / sumA, ca1 = a[1] / sumA, ca2 = a[2] / sumA;
    const float cb0 = b[0] / sumB, cb1 = b[1] / sumB, cb2 = b[2] / sumB;
    const float dChroma = std::sqrt((ca0 - cb0) * (ca0 - cb0) + (ca1 - cb1) * (ca1 - cb1) + (ca2 - cb2) * (ca2 - cb2));
    const float lumA = (a[0] + a[1] + a[2]) / 3.0f;
    const float lumB = (b[0] + b[1] + b[2]) / 3.0f;
    return dChroma + 0.3f * std::fabs(lumA - lumB);
}

inline void rdColorSampleGrid(const RdGrassStroke &st, float px, float pz, float outRgb[3]) // FEAT-COLOR
{
    const float spanX = std::max(st.colorMaxX - st.colorMinX, 1e-3f);
    const float spanZ = std::max(st.colorMaxZ - st.colorMinZ, 1e-3f);
    float u = (px - st.colorMinX) / spanX * 7.0f;
    float v = (pz - st.colorMinZ) / spanZ * 7.0f;
    if (u < 0.0f) u = 0.0f;
    if (u > 7.0f) u = 7.0f;
    if (v < 0.0f) v = 0.0f;
    if (v > 7.0f) v = 7.0f;
    const int x0 = static_cast<int>(u);
    const int z0 = static_cast<int>(v);
    const int x1 = (x0 < 7) ? (x0 + 1) : 7;
    const int z1 = (z0 < 7) ? (z0 + 1) : 7;
    const float fx = u - static_cast<float>(x0);
    const float fz = v - static_cast<float>(z0);
    const float *c00 = st.colorGrid[z0 * 8 + x0];
    const float *c10 = st.colorGrid[z0 * 8 + x1];
    const float *c01 = st.colorGrid[z1 * 8 + x0];
    const float *c11 = st.colorGrid[z1 * 8 + x1];
    for (int k = 0; k < 3; ++k)
    {
        const float a = c00[k] + (c10[k] - c00[k]) * fx;
        const float b = c01[k] + (c11[k] - c01[k]) * fx;
        outRgb[k] = a + (b - a) * fz;
    }
}

void ps2xMistSetAlt(bool down); // FEAT-COLOR
bool ps2xMistAltDown();         // FEAT-COLOR
void ps2xGrassToggleMatchGround(); // FEAT-COLOR
void ps2xGrassPickColor(float r, float g, float b); // FEAT-COLOR
RdGrassStroke ps2xGrassPrepareStroke(const float pos[3], const float normal[3], float refY); // FEAT-COLOR
RdGrassStroke ps2xGrassPrepareArea(const std::vector<float> &pts); // FEAT-COLOR
int ps2xGrassCommitSampledStroke(const RdGrassStroke &st); // FEAT-COLOR
void ps2xGrassSetPreset(int preset); // FEAT-GRASSPRESET
void ps2xGrassCyclePreset();         // FEAT-GRASSPRESET
