#pragma once
// FEAT-GRASS
#include "rd_lamps.h"
#include "rd_scenery.h"

#include <cstdint>
#include <memory>
#include <vector>

constexpr uint32_t kRdMaxGrassBlades = 800000u; // FEAT-GRASS2 FEAT-GRASSSOFT

struct RdGrassBlade
{
    float posH[4];       // xyz = world pos, w = height
    float normYaw[4];    // xyz = surface normal, w = yaw (radians)
    float colorBend[4];  // rgb = color, w = bend
    float phase;         // FEAT-GRASSLOOK: phase
    uint32_t groundRgba; // FEAT-GRASSLOOK: packed RGBA8 ground colour
    uint32_t presetRgba; // FEAT-GRASSPRESET: R=width/0.1, G=groundLight, B=comb, A=preset/2
    float pad;
};

struct RdGrassBatch
{
    float center[3] = {0.0f, 0.0f, 0.0f};
    float radius = 0.0f;
    uint32_t firstBlade = 0;
    uint32_t bladeCount = 0;
    float refY = 0.0f;        // FEAT-GRASS3
    float heightRange = 1e9f; // FEAT-GRASS3
    bool isArea = false;      // FEAT-AREA
    uint32_t strokeIndex = 0; // FEAT-AREA
    int preset = kGrassPresetTuft; // FEAT-GRASSSOFT
};

struct RdGrassField
{
    std::vector<RdGrassBlade> blades;
    std::vector<RdGrassBatch> batches;
    uint64_t version = 0;
};

// Rebuilds CPU blades only when strokes, scenery, or density multiplier change.
void ps2xGrassBuildIfNeeded(const std::vector<RdGrassStroke> &strokes,
                            uint64_t grassGen,
                            float densityMul,
                            const std::shared_ptr<const RdScenery> &scn,
                            uint64_t scnGen,
                            const RdGrassField *&outField);
uint32_t ps2xGrassGetAreaBlades(size_t strokeIndex); // FEAT-AREA

struct RdGrassPushCell // FEAT-GRASSPUSH
{
    float dispX = 0.0f;
    float dispZ = 0.0f;
    float flat = 0.0f;
    float y = 0.0f;
};

constexpr uint32_t kRdGrassPushGridSize = 128u; // FEAT-GRASSPUSH
constexpr float kRdGrassPushCellSize = 3.0f;    // FEAT-GRASSPUSH

void ps2xGrassStepPushField(float camX, float camY, float camZ,
                            float dt,
                            bool hasGrass,
                            float strength, float reach, float speed, float wobble,
                            RdGrassPushCell *outCells,
                            float &outOriginX, float &outOriginZ,
                            bool &outEnabled); // FEAT-GRASSPUSH
