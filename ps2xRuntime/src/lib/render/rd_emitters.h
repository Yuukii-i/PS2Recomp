#pragma once
// FEAT-T115: emitter table (shared by all areas, keyed by texture content hash)
#include <cstdint>
#include <string>
#include <vector>

struct RdEmitterEntry
{
    uint64_t hash = 0ull;
    std::string name;
    float color[3] = {1.0f, 0.75f, 0.45f};
    float intensity = 1.5f;
    float radius = 250.0f;
    float glow = 1.0f;
    bool enabled = true;
    bool isStatic = true; // FEAT-T115b: static emitters become remembered per area
    float mergeDist = 40.0f;
    std::string tmpl = "steady";
};

struct RdRememberedEmitter // FEAT-T115b
{
    uint64_t hash = 0ull;
    float pos[3] = {0.0f, 0.0f, 0.0f};
};

struct RdEmitClickInfo
{
    bool valid = false;
    uint64_t texHash = 0ull;
    uint32_t texW = 0u;
    uint32_t texH = 0u;
    bool isAdditive = false;
    bool depthWrite = false;
};

std::vector<RdEmitterEntry> ps2xEmittersGet();
bool ps2xEmittersHasEnabled();
bool ps2xEmittersFind(uint64_t hash, RdEmitterEntry &out);
int ps2xEmittersAdd(const RdEmitterEntry &entry);
bool ps2xEmittersUpdate(int index, const RdEmitterEntry &entry);
bool ps2xEmittersDelete(int index);
bool ps2xEmittersSave();
bool ps2xEmittersUnsaved();

RdEmitClickInfo ps2xEmitPickLastClick();
void ps2xEmitLightsStats(int &outActive, int &outCandidates);

std::vector<RdRememberedEmitter> ps2xEmittersRememberedGet(); // FEAT-T115b
int ps2xEmittersRememberedCount();
bool ps2xEmittersRemember(const std::string &stage, uint64_t hash, const float pos[3], float mergeDist);
void ps2xEmittersForgetRemembered();
void ps2xEmittersShutdown();
