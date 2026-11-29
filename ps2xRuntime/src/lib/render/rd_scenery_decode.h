// FEAT-SCN1
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

struct RdSceneryPiece {
    uint32_t record = 0;            // guest address of the model record
    float radius = 0.0f;
    std::vector<float> positions;   // x,y,z per vertex, game world space
    std::vector<uint32_t> indices;  // triangle list, into this piece's vertices
};

struct RdScenery {
    std::vector<RdSceneryPiece> pieces;
    std::vector<uint32_t> shadowModels; // FEAT-SCN5: "kage" shadow overlay model addresses
    uint64_t layoutHash = 0;   // record addresses + model addresses + triangle counts
    uint64_t matrixHash = 0;   // record matrices
    size_t triangleCount() const;
};

bool rdSceneryDecode(const uint8_t *rdram, size_t size, RdScenery &out); // false: no pieces
