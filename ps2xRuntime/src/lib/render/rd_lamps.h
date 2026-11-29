#pragma once
// FEAT-LAMP
#include <cstdint>
#include <string>
#include <vector>

constexpr uint32_t kRdMaxLamps = 32u;

struct RdLamp
{
    float pos[3] = {0.0f, 0.0f, 0.0f};
    float color[3] = {1.0f, 0.75f, 0.45f};
    float intensity = 1.5f;
    float radius = 250.0f;
};

struct RdLampSnapshot
{
    std::vector<RdLamp> lamps;
    int selected = -1;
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
