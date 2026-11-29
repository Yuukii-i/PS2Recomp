// FEAT-SCN1
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

struct RdSceneryPiece {
    uint32_t record = 0;            // guest address of the model record
    float radius = 0.0f;
    bool noShadowCast = false;      // FIX-SCN19: water/foam layers receive but do not cast shadows
    std::vector<float> positions;   // x,y,z per vertex, game world space
    std::vector<uint32_t> indices;  // triangle list, into this piece's vertices
};

struct RdSceneryActor { // FEAT-SCN8
    uint32_t record = 0;
    float localCenter[3] = {};
    float radius = 0.0f;
};

struct RdScenery {
    std::vector<RdSceneryPiece> pieces;
    std::vector<uint32_t> shadowModels; // FEAT-SCN5: "kage" shadow overlay model addresses
    std::vector<RdSceneryActor> actors; // FEAT-SCN8: skinned actor records
    size_t excludedCastTriangles = 0;   // FIX-SCN19: triangles excluded from sun shadow casting
    uint64_t layoutHash = 0;   // record addresses + model addresses + triangle counts
    uint64_t matrixHash = 0;   // record matrices
    size_t triangleCount() const;
};

bool rdSceneryDecode(const uint8_t *rdram, size_t size, RdScenery &out); // false: no pieces
