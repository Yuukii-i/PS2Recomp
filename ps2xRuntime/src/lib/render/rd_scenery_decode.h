// FEAT-SCN1
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory> // FEAT-GRASSTEX
#include <string> // FEAT-WATER1
#include <vector>

struct RdSceneryTexture { // FEAT-GRASSTEX
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> rgb; // width * height * 3
    uint32_t heightSize = 0;         // FEAT-RELIEF: 256
    std::vector<uint8_t> heightMap;  // FEAT-RELIEF: 256x256 R8 height, 128 = flat
    std::vector<uint8_t> gapMap;     // FEAT-RELIEF2d: 256x256 R8 thin-gap height, 128 = flat
};

struct RdSceneryPiece {
    uint32_t record = 0;            // guest address of the model record
    float radius = 0.0f;
    bool noShadowCast = false;      // FIX-SCN19: water/foam layers receive but do not cast shadows
    std::vector<float> positions;   // x,y,z per vertex, game world space
    std::vector<uint32_t> indices;  // triangle list, into this piece's vertices
    std::vector<float> uvs;         // FEAT-GRASSTEX: 6 floats per triangle (u0,v0,u1,v1,u2,v2)
    std::vector<int16_t> triTex;    // FEAT-GRASSTEX: index into RdScenery::textures per triangle (-1 = none)
};

struct RdSceneryActor { // FEAT-SCN8
    uint32_t record = 0;
    float localCenter[3] = {};
    float radius = 0.0f;
};

struct RdWaterPiece { // FEAT-WATER1 FEAT-WATER2
    RdSceneryPiece piece;
    std::string name;
    uint8_t origFlag32 = 1u;
    bool isFoam = false;
};

struct RdScenery {
    std::vector<RdSceneryPiece> pieces;
    std::vector<RdWaterPiece> water; // FEAT-WATER1
    std::vector<uint32_t> shadowModels; // FEAT-SCN5: "kage" shadow overlay model addresses
    std::vector<RdSceneryActor> actors; // FEAT-SCN8: skinned actor records
    std::vector<std::shared_ptr<const RdSceneryTexture>> textures; // FEAT-GRASSTEX
    size_t missingTextures = 0;         // FEAT-GRASSTEX
    size_t excludedCastTriangles = 0;   // FIX-SCN19: triangles excluded from sun shadow casting
    uint64_t layoutHash = 0;   // record addresses + model addresses + triangle counts
    uint64_t matrixHash = 0;   // record matrices
    size_t triangleCount() const;
};

bool rdSceneryDecode(const uint8_t *rdram, size_t size, RdScenery &out); // false: no pieces
