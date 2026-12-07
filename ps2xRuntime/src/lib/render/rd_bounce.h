#pragma once
// FEAT-BOUNCE

#include "rd_scenery_decode.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct RdBounceGrid
{
    float origin[3] = {0.0f, 0.0f, 0.0f};
    float cell = 0.0f;
    uint32_t nx = 0;
    uint32_t ny = 0;
    uint32_t nz = 0;
    uint64_t generation = 0;
    // 6 vec4s per probe (+X, -X, +Y, -Y, +Z, -Z): rgb = bounced radiance, a = sky fraction
    std::vector<float> probes;
};

void ps2xBounceUpdate(bool wanted,
                      const std::string &stage,
                      const std::shared_ptr<const RdScenery> &scn,
                      const float sunDir[3],
                      const float sunColor[3]);

std::shared_ptr<const RdBounceGrid> ps2xBounceCurrent();
void ps2xBounceShutdown();
