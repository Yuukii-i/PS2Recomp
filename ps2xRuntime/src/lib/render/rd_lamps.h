#pragma once
// FEAT-LAMP
#include <cstdint>
#include <string>
#include <vector>

constexpr uint32_t kRdMaxLamps = 32u;
constexpr uint32_t kRdMaxBeams = 16u; // FEAT-BEAM
constexpr uint32_t kRdMaxPuffs = 128u; // FEAT-MIST
constexpr uint32_t kRdMaxGrassStrokes = 2048u; // FEAT-GRASS FEAT-GRASS2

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

struct RdGrassStroke // FEAT-GRASS FEAT-GRASS2 FEAT-GRASS3
{
    bool isMod = false;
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
};

struct RdGrassBrush // FEAT-GRASS FEAT-GRASS2 FEAT-GRASS3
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
};

struct RdPuff // FEAT-MIST
{
    float pos[3] = {0.0f, 0.0f, 0.0f};
    float radius = 150.0f;
    float height = 60.0f;
    float density = 0.35f;
    float color[3] = {0.75f, 0.78f, 0.82f};
};

struct RdMistBrush // FEAT-MIST
{
    bool active = false;
    float radius = 150.0f;
    float height = 60.0f;
    float density = 0.35f;
    float color[3] = {0.75f, 0.78f, 0.82f};
    bool noStack = true; // FEAT-AIDS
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
int ps2xGrassEraseNear(const float pos[3], float radius); // FEAT-GRASS
void ps2xGrassClearAll(); // FEAT-GRASS
