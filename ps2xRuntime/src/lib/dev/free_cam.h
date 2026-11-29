#pragma once
// FEAT-FREECAM
#include <cstdint>

class PS2Runtime;

struct Ps2FreeCamInfo
{
    bool enabled = false;
    bool active = false;
    bool cameraSeen = false;
    float pos[3] = {};
    float fwd[3] = {};
    float speed = 600.0f;
};

void ps2xFreeCamInstall(PS2Runtime &runtime);
bool ps2xFreeCamEnabled();
bool ps2xFreeCamActive();
void ps2xFreeCamToggle();
void ps2xFreeCamSetKeys(bool w, bool s, bool a, bool d, bool q, bool e, bool shift);
void ps2xFreeCamSetRmb(bool down);
void ps2xFreeCamAddMouseDelta(float dx, float dy);
void ps2xFreeCamAddWheel(float steps);
bool ps2xFreeCamWantsRelativeMouse();
Ps2FreeCamInfo ps2xFreeCamGetInfo();
