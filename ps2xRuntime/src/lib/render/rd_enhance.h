#pragma once
// FEAT-ENH1
#include <cstdint>
#include <string>
#include <vector> // FEAT-T30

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

    // FEAT-T111: per-area true darkness mode
    struct Dark {
        bool on = false;
        float strength = 0.06f;
        float color[3] = {0.35f, 0.45f, 0.8f};
        float keepbright = 1.0f;
    } dark;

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
        int preset = 0; // FEAT-T8: 0 Clear beach, 1 Bay mist, 2 Halloween, 3 Mountain cloud sea
        int res = 1;    // FEAT-T8: 0 half, 1 third, 2 quarter, 3 full
        int steps = 64; // FEAT-T8: 8..64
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
        float deep[3] = {0.04f, 0.32f, 0.62f}; // FEAT-WATER4c FEAT-T35: richer deep blue open sea
        float clarity = 0.7f;
        float waves = 1.0f;
        float sparkle = 1.0f;
        float sky[3] = {0.62f, 0.82f, 1.0f};
        bool foam = false; // FEAT-WATER3
        float foamamount = 1.0f; // FEAT-WATER3
        float foamwidth = 2.8f; // FEAT-WATER3c FEAT-WATER3d
        float runup = 2.5f; // FEAT-WATER3 FEAT-WATER3d FEAT-T30
        float rhythm = 6.0f; // FEAT-WATER3
        float wet = 0.5f; // FEAT-WATER3
        float wetsand = 1.0f; // FEAT-T58: wet sand scale (0..2)
        float caustics = 1.0f; // FEAT-WATER4
        float reflect = 0.7f; // FEAT-WATER4
        float wild = 1.0f; // FEAT-WATER4c
        float react = 0.35f; // FEAT-T6 FEAT-T21
        float reactsize = 1.0f; // FEAT-T6
        float reactfoam = 0.45f; // FEAT-T6 FEAT-T21
        float reactwave = 1.0f; // FEAT-T19: wave speed
        float reactdamp = 0.985f; // FEAT-T19: damping
        float reactdisp = 0.45f; // FEAT-T19 FEAT-T21: displacement scale
        float splash = 0.5f; // FEAT-T19 FEAT-T21: splash droplets (0..2)
        float wind = 6.5f; // FEAT-T21 FEAT-T27: far ocean wind speed (calm default)
        float winddir = 25.0f; // FEAT-T21: far ocean wind direction (deg)
        float swellsize = 1.0f; // FEAT-T19: far ocean swell wavelength scale
        float swellspeed = 1.0f; // FEAT-T19: far ocean swell speed
        float farsun = 1.0f; // FEAT-T19: far ocean GGX sun glitter
        float farchop = 0.55f; // FEAT-T19 FEAT-T27: far ocean chop
        float farhaze = 0.55f; // FEAT-T19: far ocean aerial perspective
        float farfoam = 0.25f; // FEAT-T21 FEAT-T27: far ocean Jacobian whitecap foam
        float farmix = 1.0f; // FEAT-T27: far ocean mix (0=previous far sea, 1=FFT ocean)
        float farlines = 1.0f; // FEAT-T28 FEAT-T29: legacy unused key
        float farheight = 1.0f; // FEAT-T29: far ocean wave height scale (0..3)
        float shorebend = 220.0f; // FEAT-T30: distance from shore where waves bend toward land
        float shorewaves = 1.0f; // FEAT-T30: shallow beach breaker & swash scale (0..2)
        bool autorocks = true; // FEAT-T30: auto-detect rock edges from geometry piercing water
        float obstfoam = 1.0f; // FEAT-T30: obstacle & rock edge foam strength (0..2)
        float obstblock = 1.0f; // FEAT-T30: obstacle wave blocking/damping strength (0..1)
        float net = 0.6f; // FEAT-T33: shallow caustic net strength (0..2)
        int quality = 1; // FEAT-T34: water mesh & SSR quality (0=low, 1=medium, 2=high)
        float contact = 1.0f; // FEAT-T34: soft rock/solid contact foam & opacity (0..2)
        float detail = 1.0f; // FEAT-T35: fine sea surface detail normal strength (0..2)
        float shorefoam = 1.0f; // FEAT-T35: shore breaker & swash foam strength (0..2)
        float rockfoam = 1.0f; // FEAT-T35: rock/obstacle foam collar & trails (0..2)
        float seafoam = 0.8f; // FEAT-T35: open-sea whitecap foam patches (0..2)
        float spread = 1.0f; // FEAT-T37: open-sea wave direction spread (0..2)
        float groups = 1.0f; // FEAT-T37: open-sea wave group patchiness (0..2)
        float twotone = 0.6f; // FEAT-T40: open-sea gradient & short-wave facet variation (0..1)
        float shorespeed = 1.0f; // FEAT-T43: guided bay wave speed scale (0..3)
        int mode = 0; // FEAT-T43: 0=sea with waves, 1=still water
        float crash = 1.0f; // FEAT-T44: obstacle run-up / crash height scale (0..2)
        float reflectwave = 1.0f; // FEAT-T44: obstacle reflected wave scale (0..2)
        float backwash = 0.6f; // FEAT-T44: beach swash retreat below resting line (0..1)
        float foamlife = 4.0f; // FEAT-T49: foam density half-life in seconds (1..10)
        float caustout = 0.0f; // FEAT-T7: outside-water caustics strength (0..2, 0=off)
        float cauheight = 90.0f; // FEAT-T7: max height above water
        float caureach = 400.0f; // FEAT-T7: max horizontal distance from water
        float causcale = 1.0f; // FEAT-T7: caustic pattern scale
        bool seethrough = true; // FEAT-T60: draw water behind see-through objects
    } water;

    struct Foam { // FEAT-T57: live-tunable foam parameters
        float sandamount = 1.0f; // 0..8
        float sandwidth = 5.0f;  // 1..20 units
        float sandlife = 4.0f;   // 0.5..15 s
        float rockamount = 1.0f; // 0..8
        float rockreach = 9.0f;  // 2..30 units
        float rocklife = 3.0f;   // 0.5..15 s
        float patch = 1.0f;      // 0.3..4 structure size multiplier
        float holes = 0.5f;      // 0..1 porosity
        float opacity = 0.75f;   // 0..1
        float coverage = 1.0f;   // 0.2..3 density->coverage multiplier
        float sea = 0.8f;        // 0..2 open sea whitecaps
        bool test = false;       // runtime-only: force 0.7 density along waterline & facing rocks
    } foam;

    struct Glow { // FEAT-T3
        bool on = false;
        float threshold = 0.85f;
        float knee = 0.25f;
        float strength = 0.6f;
        float tint[3] = {1.0f, 1.0f, 1.0f};
        float softness = 1.0f;
    } glow;

    struct Rim { // FEAT-T3
        bool on = false;
        float strength = 0.5f;
        float width = 2.0f;
        float color[3] = {1.0f, 0.95f, 0.85f};
        bool sky = false;
    } rim;

    struct Clouds { // FEAT-T9: volumetric sky clouds
        bool on = false;
        float coverage = 0.50f;
        float density = 0.85f;
        float base = 600.0f;
        float thickness = 350.0f;
        float speed = 18.0f;
        float dir = 25.0f; // wind angle degrees
        float softness = 0.55f;
        float tint[3] = {1.0f, 0.98f, 0.95f};
        float sunlight = 0.85f;
        char hide[256] = {}; // comma-separated case-insensitive substrings
    } clouds;

    struct Tod { // FEAT-T10 FEAT-T11: time of day core + day cycle modes
        bool on = false;
        float hour = 12.0f;
        float moonlight = 0.22f;
        float northyaw = 0.0f;
        float lampnight = 0.5f;
        bool allow = true;       // FEAT-T11: zone ini may force 0 (indoors/space -> fixed day)
        float fixedhour = 12.0f; // FEAT-T11: hour used when allow == false
    } tod;

    struct Weather { // FEAT-T12: per-zone allow flag (weather itself is global)
        bool allow = true;
    } weather;

    struct Ground { // FEAT-T13: snow/sand ground reaction & trails
        int type = 0;         // 0 none, 1 snow, 2 sand
        float depth = 0.75f;  // trail depression shading strength
        float recover = 0.25f;// trail recovery rate
        float size = 1.0f;    // footprint stamp size multiplier
        float sparkle = 0.65f;// snow sparkle & light brighten
        float masklum = 0.55f;// luminance threshold
        float masksat = 0.28f;// snow max saturation
        float maskhue = 0.12f;// sand warmth (R-B) threshold
    } ground;

    struct Ref { // FEAT-T14: reflective ground + paintable gloss mask
        bool on = false;
        float strength = 0.65f;
        float fresnel = 0.85f;
        int steps = 16;
        float rough = 0.25f;
        float wetdark = 0.35f;
    } ref;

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

// FEAT-T11: global day cycle config & runtime clock
int ps2xTodMode();
void ps2xTodSetMode(int mode);
float ps2xTodCycleMin();
void ps2xTodSetCycleMin(float mins);
float ps2xTodRandDay();
void ps2xTodSetRandDay(float frac);
float ps2xTodClockHour();
void ps2xTodSetClockHour(float hour);
bool ps2xTodSaveConfig();
void ps2xTodOnStageChanged(const char *stage);
float ps2xTodCurrentHour();
void ps2xTodSetCurrentHour(float hour);

// FEAT-T12: global weather config & runtime state
int ps2xWeatherMode();
void ps2xWeatherSetMode(int mode);
int ps2xWeatherType();
void ps2xWeatherSetType(int type);
float ps2xWeatherIntensity();
void ps2xWeatherSetIntensity(float intensity);
bool ps2xWeatherSaveConfig();
void ps2xWeatherOnStageChanged(const char *stage);
int ps2xWeatherEffectiveType(bool zoneAllow);
float ps2xWeatherEffectiveIntensity(bool zoneAllow);

// FEAT-T14: 256x256 R8 gloss mask & brush
struct RdGlossBrush {
    bool active = false;
    int mode = 0; // 0 = paint, 1 = erase
    float radius = 150.0f;
    float strength = 0.80f;
};
RdGlossBrush ps2xGlossBrushGet();
void ps2xGlossBrushSet(const RdGlossBrush &b);
void ps2xGlossFill(uint8_t value);
void ps2xGlossPresetWetShore();
bool ps2xGlossSave();
bool ps2xGlossUnsaved();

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
    float gpuFogMs = 0.0f; // FEAT-T8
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

// FEAT-T30: drawable water obstacle polygons (<zone>.water.ini) + view projection helpers
struct WaterObstacleShape
{
    int type = 0; // 0 = rock (blocks & breaks waves), 1 = calm area (damps waves)
    float strength = 1.0f;
    float foam = 1.0f;
    std::vector<float> ptsXz; // interleaved x, z (up to 16 points = 32 floats)
};
std::vector<WaterObstacleShape> ps2xWaterObstaclesGet();
void ps2xWaterObstaclesSet(const std::vector<WaterObstacleShape> &shapes);
bool ps2xWaterObstaclesSaveForZone();
bool ps2xWaterObstaclesLoadForZone();
bool ps2xWaterUnprojectToPlane(float normX, float normY, float outXz[2]);
bool ps2xWaterProjectWorld(const float worldXyz[3], float outNormXy[2]);
float ps2xWaterGetBaseY();

// FEAT-T39: runtime-only water layer debug mask (bits 0..16) & show mode (0..6)
uint32_t ps2xWaterDebugMask();
void ps2xWaterDebugSetMask(uint32_t mask);
int ps2xWaterDebugShowMode();
void ps2xWaterDebugSetShowMode(int mode);
const char *ps2xWaterFoamStatsText(); // FEAT-T52
