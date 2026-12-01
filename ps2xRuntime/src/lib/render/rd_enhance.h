#pragma once
// FEAT-ENH1
#include <cstdint>
#include <string>

struct RdEnhanceFrame {
    float vpScaleZ = 0, vpOffsetZ = 0;
    float camera[16] = {};
    bool cameraValid = false;
    float gsToClip[16] = {};
    bool newComposition = true; // FEAT-FSR2: false when the previous world composition is redrawn
};

// FEAT-ENH3
struct RdEnhanceSettings {
    struct Grade {
        bool on = false;
        float strength = 0.0f;
        float exposure = 1.0f;
        float contrast = 1.0f;
        float saturation = 1.0f;
        float tint[3] = {1.0f, 1.0f, 1.0f};
        float shoulder = 0.0f; // FEAT-ATMO
    } grade;

    struct Bloom {
        bool on = false;
        float strength = 0.0f;
        float threshold = 1.0f;
        float radius = 1.0f;
        float knee = 0.0f; // FEAT-ATMO
    } bloom;

    struct Fog {
        bool on = false;
        float strength = 0.0f;
        float color[3] = {1.0f, 1.0f, 1.0f};
        float start = 0.0f;
        float end = 1000.0f;
        float height = 0.0f;
        float falloff = 1.0f;
        float sky = 0.0f;
        float sunColor[3] = {0.0f, 0.0f, 0.0f}; // FEAT-ATMO
        float sunAmount = 0.0f;                  // FEAT-ATMO
        float sunPower = 0.0f;                   // FEAT-ATMO
    } fog;

    struct Ao {
        bool on = false;
        float strength = 0.0f;
        float radius = 1.0f;
        float bias = 0.05f;
    } ao;

    struct Dof {
        bool on = false;
        float strength = 0.7f; // FEAT-DOF1
        float focus = 100.0f;
        float range = 150.0f; // FEAT-DOF1
        float blur = 1.2f; // FEAT-DOF1
        int mode = 0; // FEAT-DOF1: 0 character, 1 look, 2 fixed
        float highlights = 0.3f; // FEAT-DOF1
    } dof;

    struct Shafts {
        bool on = false;
        float strength = 0.0f;
        float length = 1.0f;
        float decay = 0.95f;
        float nearCut = 0.0f; // FIX-SHAFT2
    } shafts;

    // FEAT-ATMO
    struct Rays {
        bool on = false;
        float strength = 0.0f;
        float distance = 0.0f;
        float color[3] = {0.0f, 0.0f, 0.0f};
        float focus = 0.0f; // FIX-ATMO2
        float sky = 0.0f;   // FIX-ATMO2
        float side = 0.0f;     // FIX-SHAFT2
        float contrast = 1.0f; // FIX-SHAFT2
    } rays;

    // FEAT-ENH4
    struct Shadows {
        bool on = false;
        float strength = 0.0f;
        float length = 300.0f;
        float softness = 0.5f;
    } shadows;

    // FEAT-LIGHT1
    struct Light {
        bool on = false;
        float strength = 0.0f;
        float sun[3] = {1.12f, 1.05f, 0.92f};
        float shade[3] = {0.86f, 0.92f, 1.06f};
    } light;

    // FEAT-NIGHT
    struct World {
        float brightness = 1.0f;
        float tint[3] = {1.0f, 1.0f, 1.0f};
        float sky = 1.0f;
    } world;

    // FEAT-MIST
    struct Mist {
        bool on = false;
        float wisp = 0.0f;
        float speed = 0.0f;
        float angle = 0.0f;
        float breath = 0.0f;
        float steps = 8.0f;
    } mist;

    // FEAT-FORM
    struct Form {
        float strength = 0.0f;
        float smooth = 0.0f;
        float skyColor[3] = {0.85f, 0.93f, 1.12f};
        float groundColor[3] = {1.12f, 0.99f, 0.85f};
        float sun = 0.35f;
    } form;

    // FEAT-GRASS FEAT-GRASSLOOK
    struct Grass {
        bool on = true;
        float distance = 2500.0f;
        float density = 1.0f;
        float shine = 0.5f;
        float gloss = 24.0f;
        float translucency = 0.5f;
        float rootBlend = 0.8f;
        float tipBright = 1.15f;
        float pushStrength = 1.0f; // FEAT-GRASSPUSH
        float pushReach = 1.3f;    // FEAT-GRASSPUSH
        float pushSpeed = 2.0f;    // FEAT-GRASSPUSH
        float pushWobble = 0.8f;   // FEAT-GRASSPUSH
    } grass;

    // FEAT-GRASSLOOK FEAT-WIND2
    struct Wind {
        float strength = 0.35f;
        float softness = 0.6f;
        float speed = 180.0f;
        float angle = 30.0f;
        float gust = 0.6f;
        float gustSize = 900.0f;
        float lull = 0.35f;
    } wind;

    // FEAT-OURSUN
    struct SkySun {
        bool on = false;
        float size = 1.5f;
        float color[3] = {1.0f, 0.95f, 0.8f};
        float glow = 0.5f;
    } skySun;

    // FEAT-VOLFOG
    struct VolFog {
        bool on = false;
        float density = 0.0004f;
        float start = 100.0f;
        float base = 0.0f;
        float falloff = 500.0f;
        float range = 2500.0f;
        float color[3] = {0.72f, 0.80f, 0.92f};
        float sunColor[3] = {1.0f, 0.90f, 0.72f};
        float sunAmount = 0.6f;
        float sunFocus = 0.5f;
        float sky = 1.0f; // FEAT-VOLFOG2
        float lampAmount = 1.0f; // FEAT-VOLFOG3
        struct Layer {
            bool on = false;
            float top = 0.0f;
            float soft = 40.0f;
            float density = 0.05f;
            float billow = 30.0f;
            float size = 400.0f;
            float speed = 40.0f;
        } layer;
    } fogv;

    // FEAT-BEAMRAYS
    struct Beams {
        float rays = 0.85f;
        float count = 11.0f;
        float softness = 0.5f;
        float shimmer = 0.4f;
    } beams;

    // FEAT-BOUNCE FEAT-BOUNCE2
    struct Bounce {
        bool on = false;
        float strength = 1.2f;
        float sat = 1.0f;
        float sky = 0.4f;
    } bounce;

    // FEAT-RELIEF FEAT-RELIEF2 FEAT-RELIEF2b FEAT-RELIEF2c FEAT-RELIEF2d
    struct Relief {
        bool on = false;
        float depth = 3.0f;
        float distance = 2000.0f;
        float strength = 1.0f;
        float cavity = 0.35f;
        float smooth = 1.0f;
        float flat = 1.0f;
    } relief;

    // FEAT-WATER2
    struct Water {
        bool on = false;
        float offset = 0.0f;
        float shallow[3] = {0.35f, 0.92f, 0.85f};
        float deep[3] = {0.02f, 0.28f, 0.62f};
        float clarity = 0.7f;
        float waves = 1.0f;
        float sparkle = 1.0f;
        float sky[3] = {0.62f, 0.82f, 1.0f};
        bool foam = false; // FEAT-WATER3
        float foamamount = 1.0f; // FEAT-WATER3
        float foamwidth = 2.8f; // FEAT-WATER3c FEAT-WATER3d
        float runup = 2.0f; // FEAT-WATER3 FEAT-WATER3d
        float rhythm = 6.0f; // FEAT-WATER3
        float wet = 0.5f; // FEAT-WATER3
        float caustics = 1.0f; // FEAT-WATER4
        float reflect = 0.7f; // FEAT-WATER4
    } water;

    float sunDir[3] = {0.0f, 1.0f, 0.0f};
    float sunColor[3] = {1.0f, 1.0f, 1.0f};
    float ambient[3] = {0.2f, 0.2f, 0.2f};
};

bool ps2xEnhanceOn();
void ps2xEnhanceSetOn(bool);
int ps2xEnhanceDebugView(); // FEAT-ENH2: 0 none, 1 depth, 2 grid, 3 motion (FEAT-FSR1)
void ps2xEnhanceSetDebugView(int); // FEAT-ENH2
void ps2xEnhanceApply(const RdEnhanceFrame &frame);
bool ps2xRdSunLastDir(float outDir[3], float outCam[3] = nullptr); // FEAT-LIGHT1

// FEAT-ENH3
void ps2xEnhanceProfileTick(const uint8_t *rdram);
RdEnhanceSettings ps2xEnhanceSettings();                  // thread-safe copy
void ps2xEnhanceSetSettings(const RdEnhanceSettings &);   // live edit, marks unsaved
std::string ps2xEnhanceStageName();
std::string ps2xEnhanceFilesInUse();
bool ps2xEnhanceUnsaved();
bool ps2xEnhanceSave(bool wholeLevel);

// FEAT-FSR1: frame generation inputs (env PS2X_FG_INPUTS=1)
bool ps2xEnhanceFgInputsOn();
void ps2xEnhanceSetFgInputs(bool);

// Motion: R16G16_SFLOAT, previous minus current position, in render-target pixels, y down.
// Depth: R32_SFLOAT, the scene depth (0 near .. 1 cleared), sample 0 when multisampled.
struct RdEnhanceFgImages {
    void *motionImage = nullptr; // VkImage
    void *motionView = nullptr;  // VkImageView
    void *depthImage = nullptr;  // VkImage
    void *depthView = nullptr;   // VkImageView
    uint32_t width = 0, height = 0;
    int32_t motionLayout = 0; // VkImageLayout
    int32_t depthLayout = 0;  // VkImageLayout
    bool valid = false;       // written during the current host frame
};
// Render thread only. Returns out.valid.
bool ps2xEnhanceFgImages(RdEnhanceFgImages &out);

// FEAT-FSR2: frame generation (graphics.framegen / env PS2X_FRAMEGEN = off|fsr)
int ps2xFramegenSetting();            // 0 off, 1 fsr: the value "Save to ps2x.ini" writes
void ps2xFramegenSetSetting(int);     // takes effect at the next start
bool ps2xFramegenWanted();            // fsr was selected at startup
void ps2xFramegenSetStatus(const char *);
std::string ps2xFramegenStatus();

// Handles are void* so this header stays free of Vulkan.
struct RdFsrQueues { // order: game, async compute, present, image acquire
    void *queue[4] = {};
    uint32_t family[4] = {};
};

struct RdFsrWorldFrame {
    void *cmd = nullptr;        // VkCommandBuffer, outside rendering
    void *colorImage = nullptr; // VkImage, HUD-less, in TRANSFER_SRC_OPTIMAL
    uint32_t colorWidth = 0, colorHeight = 0;
    RdEnhanceFgImages inputs;
    float cameraNear = 10.0f, cameraFar = 100000.0f, cameraFovY = 0.9f;
    float cameraPosition[3] = {}, cameraUp[3] = {}, cameraRight[3] = {}, cameraForward[3] = {};
    bool reset = false; // discontinuity: do not use history
};

// Implemented in rd_fsr_vk.cpp (SDL/Vulkan builds only); the calls that need Vulkan types are declared where used.
bool ps2xFsrVkActive();
void ps2xFsrVkReleaseFrameContext();
void ps2xFsrVkWaitPresents();
bool ps2xFsrVkWorldFrame(const RdFsrWorldFrame &);

// Diagnostics: events of the renderer hook, and a marker for calls that may block (nullptr: left it).
enum RdFsrEvent { kRdFsrHook, kRdFsrSkipNoRender, kRdFsrSkipMotion, kRdFsrSkipRedraw, kRdFsrSkipInputs,
                  kRdFsrSkipMatrices, kRdFsrEventCount };
void ps2xFsrVkCount(RdFsrEvent);
void ps2xFsrVkMark(const char *step); // string literals only

// FEAT-PERFHUD
struct RdPerfHudData
{
    bool enabled = false;
    float fps = 0.0f;
    float avgMs = 0.0f;
    float worstMs = 0.0f;
    float low1Fps = 0.0f;
    bool hasGameFps = false;
    float gameFps = 0.0f;
    bool gpuValid = false;
    bool gpuNa = false;
    float gpuFrameMs = 0.0f;
    float gpuFxMs = 0.0f;
    float gpuBloomMs = 0.0f;
    float gpuShadowMs = 0.0f;
    float gpuDofMs = 0.0f; // FEAT-DOF1
    float gpuWaterMs = 0.0f; // FEAT-WATER2b
    float frameTimesMs[200] = {};
    int frameTimeCount = 0;
    int lampCount = 0;
    int beamCount = 0;
    int puffCount = 0;
    int grassBladesDrawn = 0; // FEAT-GRASS
};
bool ps2xPerfHudEnabled();
void ps2xPerfHudToggle();
void ps2xPerfHudGet(RdPerfHudData &out);
void ps2xPerfHudSetGrassBlades(int n); // FEAT-GRASS

bool ps2xShowOurSun(); // FEAT-OURSUN
void ps2xSetShowOurSun(bool on); // FEAT-OURSUN
void ps2xToggleShowOurSun(); // FEAT-OURSUN
bool ps2xHideGameWater(); // FEAT-WATER1
void ps2xSetHideGameWater(bool on); // FEAT-WATER1
