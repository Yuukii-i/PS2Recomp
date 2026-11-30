// FEAT-SCN1
#pragma once

#include "rd_scenery_decode.h"

#include <cstdint>
#include <memory>
#include <unordered_map> // FEAT-SCN10
#include <vector> // FEAT-SCN10

struct RdScenerySpatialHash { // FEAT-SCN10
    static constexpr float kCellSize = 0.5f;
    static constexpr float kMatchDist = 0.35f; // FIX-SCN12
    static constexpr float kMatchDistSq = kMatchDist * kMatchDist;
    std::vector<float> coords;
    std::vector<int32_t> next;
    std::unordered_map<uint64_t, int32_t> head;

    bool containsNear(float x, float y, float z) const;
};

struct RdCasterRange { // FEAT-SCN7
    uint32_t vbo = 0;
    uint32_t ebo = 0;
    uint32_t first = 0;
    uint32_t count = 0;
    uint32_t baseVertex = 0;
    bool idx32 = false;
    uint32_t camHash = 0; // FIX-SCN12
    float worldFromClip[16]{}; // FIX-SCN12: row-major inverse(camera)
};

void ps2xSceneryTick(const uint8_t *rdram);                              // cheap; call once per present
std::shared_ptr<const RdScenery> ps2xSceneryCurrent(uint64_t &generation); // null: nothing accepted
void ps2xSceneryShutdown();
bool ps2xSceneryIsShadowModel(uint32_t model); // FEAT-SCN5
bool ps2xSceneryKeepGameShadows(); // FEAT-SCN5
void ps2xScenerySetKeepGameShadows(bool keep); // FEAT-SCN5
void ps2xScenerySetCasters(const RdCasterRange *ranges, size_t count, bool noFlag = false, bool noCam = false); // FEAT-SCN7 FIX-SCN14
void ps2xSceneryGetCasters(std::vector<RdCasterRange> &out); // FEAT-SCN7
size_t ps2xSceneryActorBubbles(float (*xyzr)[4], size_t max); // FEAT-SCN8
struct RdGrassPusher { // FEAT-GRASSPUSH
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float radius = 0.0f;
    bool isPlayer = false;
};
size_t ps2xSceneryGrassPushers(RdGrassPusher *out, size_t max); // FEAT-GRASSPUSH
void ps2xSceneryNoteFilter(uint32_t rejected, double ms, uint32_t invCount = 0u); // FEAT-SCN9 FIX-SCN14
void ps2xSceneryNoteCharHeld(); // FIX-SCN14
std::shared_ptr<const RdScenerySpatialHash> ps2xScenerySpatialHash(); // FEAT-SCN10
bool ps2xSceneryCharShadows(); // FEAT-SCN10
void ps2xScenerySetCharShadows(bool on); // FEAT-SCN10
float ps2xSceneryShadowBias(); // FIX-SCN11
void ps2xScenerySetShadowBias(float bias); // FIX-SCN11
void ps2xSceneryRegisterCamera(uint32_t camHash, const float worldFromClip[16]); // FIX-SCN12
bool ps2xSceneryLookupCamera(uint32_t camHash, float outWorldFromClip[16]); // FIX-SCN12
void ps2xSceneryRegisterLeanCamera(uint32_t camHash, const float camera[16]); // FIX-SCN13
bool ps2xSceneryLookupLeanCamera(uint32_t camHash, float outCamera[16]); // FIX-SCN13
void ps2xSceneryNoteCamFix(bool mismatched, bool unknown); // FIX-SCN13

struct RdFlashInputs { // FIX-SCN19
    uint32_t totalCasterTris = 0;
    uint32_t largestCasterTris = 0;
    float largestCasterBbox = 0.0f;
    float maxBubbleRadius = 0.0f;
    uint32_t distinctCams = 0;
    uint64_t camTop1Sum = 0;
    uint64_t camTop2Sum = 0;
};
void ps2xScenerySetFlashInputs(uint32_t totalCasterTris, uint32_t largestCasterTris, float largestCasterBbox,
                               uint32_t distinctCams, uint64_t camTop1Sum, uint64_t camTop2Sum); // FIX-SCN19
RdFlashInputs ps2xSceneryGetFlashInputs(); // FIX-SCN19
bool ps2xSceneryShadowHistory(); // FIX-SCN22
void ps2xScenerySetShadowHistory(bool on); // FIX-SCN22
