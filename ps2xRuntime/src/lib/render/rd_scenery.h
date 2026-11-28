// FEAT-SCN1
#pragma once

#include "rd_scenery_decode.h"

#include <cstdint>
#include <memory>

void ps2xSceneryTick(const uint8_t *rdram);                              // cheap; call once per present
std::shared_ptr<const RdScenery> ps2xSceneryCurrent(uint64_t &generation); // null: nothing accepted
void ps2xSceneryShutdown();
