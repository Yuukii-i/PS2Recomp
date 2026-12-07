// FEAT-WATER1 FEAT-WATER1b FEAT-WATER2: debug view 10 + our own water surface pass (included by rd_gfx_vk.cpp after rd_dof_vk.inc)

bool waterObstaclesLoadForZone(); // FEAT-T32
bool waterObstaclesSaveForZone(); // FEAT-T32
static char s_waterFoamStatsBuf[160] = "foam density: measuring..."; // FEAT-T52 FEAT-T54

namespace
{

struct WaterUniforms // FEAT-WATER1b
{
    float clipFromWorld[16];
    float worldFromNdc[16];
    float camRowW[4];
    float viewport[4];
    float target[4];
};
static_assert(sizeof(WaterUniforms) == (2 * 16 + 3 * 4) * sizeof(float), "WaterUniforms std140 layout");

struct WaterSurfUniforms // FEAT-WATER2
{
    float worldFromNdc[16];
    float clipFromWorld[16];
    float camRowW[4];
    float camPos[4];
    float viewport[4];
    float target[4];
    float sunDir[4];
    float seabedBounds[4];
    float shallow[4];
    float deep[4];
    float skyCol[4];
    float waterParam[4]; // x = waterY, y = clarity, z = waves, w = sparkle
    float waterExtra[4]; // x = time (s), y = keepFoam (0/1)
    float waterParam2[4]; // x = foamamount, y = runup, z = rhythm, w = wet // FEAT-WATER3
    float waterParam3[4]; // x = caustics, y = reflect, z = wild, w = offset // FEAT-WATER4 FEAT-WATER4c
    float waterParam4[4]; // x = rippleOriginX, y = rippleOriginZ, z = react, w = reactfoam // FEAT-T6
    float waterParam5[4]; // x = reactdisp, y = swellsize, z = swellspeed, w = farsun // FEAT-T19
    float waterParam6[4]; // x = farchop, y = farhaze, z = farfoam, w = debugRipple (0/1) // FEAT-T19 FEAT-T21
    float waterParam7[4]; // x = patch0, y = patch1, z = patch2, w = farmix // FEAT-T21 FEAT-T27
    float waterParam8[4]; // x = winddirRad, y = farheight, z = net, w = contact // FEAT-T28 FEAT-T29 FEAT-T33 FEAT-T34
    float waterParam9[4]; // x = shorebend, y = shorewaves, z = obstfoam, w = quality // FEAT-T30 FEAT-T34
    float waterParam10[4]; // x = detail, y = shorefoam, z = rockfoam, w = seafoam // FEAT-T35
    float waterParam11[4]; // x = spread, y = groups, z = debugMask, w = showMode // FEAT-T37 FEAT-T39
    float waterParam12[4]; // x = twotone, y = shorespeed, z = mode, w = crash // FEAT-T40 FEAT-T43 FEAT-T44
    float waterParam13[4]; // x = reflectwave, y = backwash, z = clipS0, w = clipKRing // FEAT-T44 FEAT-T46
    float waterMisc[4];    // x = cos(windRad), y = sin(windRad), z = r32Linear (0/1), w = bendT // FEAT-T71
    float detailLayer[4][4]; // xy = (cos(a), sin(a)), zw = time * spds * (1, 0.35) // FEAT-T71
    float bandEnvPre[4][4];  // xy = offset - bMat * adv, z = uvScale // FEAT-T71
    float waveDirK[16][4];   // xy = dir, z = k, w = wl // FEAT-T71
    float waveParam[16][4];  // x = omega*time, y = baseH*(1+0.18*bendT), z = longWeight*(1+0.35*bendT), w = k*(1+0.35*bendT) // FEAT-T71
};
static_assert(sizeof(WaterSurfUniforms) == (2 * 16 + 64 * 4) * sizeof(float), "WaterSurfUniforms std140 layout");

struct WaterRetiredRes
{
    BufferCopy buf{};
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory mem = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    uint32_t framesLeft = 0;
};

struct RdWaterVkState
{
    BufferCopy vertexBuffer{};
    uint32_t vertexCount = 0;
    BufferCopy foamVertexBuffer{}; // FEAT-WATER2
    uint32_t foamVertexCount = 0;
    uint64_t uploadedLayoutHash = 0;
    uint64_t curScnGen = 0;
    std::vector<WaterRetiredRes> retired;

    // FEAT-WATER2 FEAT-WATER3e: 2048x2048 seabed height map + shore distance map (built off hot path)
    static constexpr uint32_t kSeabedSize = 2048u;
    VkImage seabedImg = VK_NULL_HANDLE;
    VkDeviceMemory seabedMem = VK_NULL_HANDLE;
    VkImageView seabedView = VK_NULL_HANDLE;
    BufferCopy pendingSeabedStaging{};
    bool pendingSeabedUpload = false;
    // FEAT-WATER3: 2048x2048 shore distance map
    VkImage shoreImg = VK_NULL_HANDLE;
    VkDeviceMemory shoreMem = VK_NULL_HANDLE;
    VkImageView shoreView = VK_NULL_HANDLE;
    BufferCopy pendingShoreStaging{};
    bool pendingShoreUpload = false;
    // FEAT-WATER4c: 2048x2048 water surface height map
    VkImage waterHeightImg = VK_NULL_HANDLE;
    VkDeviceMemory waterHeightMem = VK_NULL_HANDLE;
    VkImageView waterHeightView = VK_NULL_HANDLE;
    BufferCopy pendingWaterHeightStaging{};
    bool pendingWaterHeightUpload = false;
    // FEAT-T30: 2048x2048 coast travel-time field
    VkImage coastTravelImg = VK_NULL_HANDLE;
    VkDeviceMemory coastTravelMem = VK_NULL_HANDLE;
    VkImageView coastTravelView = VK_NULL_HANDLE;
    BufferCopy pendingCoastTravelStaging{};
    bool pendingCoastTravelUpload = false;
    float baseWaterY = -166.0f;
    float seabedMinX = -5000.0f;
    float seabedMinZ = -5000.0f;
    float seabedSpanX = 10000.0f;
    float seabedSpanZ = 10000.0f;
    bool hasWaterBounds = false;
    std::vector<float> cpuShoreDist; // FEAT-T14
    std::vector<float> cpuSb; // FEAT-T30: seabed height copy for auto-rocks
    uint64_t mapBuildSeq = 0; // FEAT-T30
    std::string loadedObstStage; // FEAT-T30

    // FEAT-T30: view projection cache for obstacle polygon editor & debug arrow
    float lastWorldFromNdc[16] = {};
    float lastClipFromWorld[16] = {};
    float lastViewport[4] = {};
    float lastTarget[2] = {};
    float lastCamPos[3] = {};
    bool lastViewValid = false;

    // FEAT-WATER2b: tileable 512x512 R8 mipmapped Voronoi sparkle net texture
    static constexpr uint32_t kSparkleSize = 512u;
    static constexpr uint32_t kSparkleMips = 10u;
    VkImage sparkleImg = VK_NULL_HANDLE;
    VkDeviceMemory sparkleMem = VK_NULL_HANDLE;
    VkImageView sparkleView = VK_NULL_HANDLE;
    bool sparkleUploaded = false;

    // FEAT-WATER2c FEAT-WATER4b: tileable 512x512 RG8 mipmapped Perlin wave-gradient texture
    static constexpr uint32_t kWaveSize = 512u;
    static constexpr uint32_t kWaveMips = 10u;
    VkImage waveImg = VK_NULL_HANDLE;
    VkDeviceMemory waveMem = VK_NULL_HANDLE;
    VkImageView waveView = VK_NULL_HANDLE;
    bool waveUploaded = false;
    VkSampler anisoRepeatSampler = VK_NULL_HANDLE;

    // FEAT-T35: tileable 512x512 RGBA8 detail normal+variance & 1024x1024 R8 porous foam (background thread)
    static constexpr uint32_t kDetailSize = 512u;
    static constexpr uint32_t kDetailMips = 10u;
    VkImage detailImg = VK_NULL_HANDLE;
    VkDeviceMemory detailMem = VK_NULL_HANDLE;
    VkImageView detailView = VK_NULL_HANDLE;
    bool detailFallbackInit = false;
    bool detailUploaded = false;

    static constexpr uint32_t kFoamTexSize = 1024u;
    static constexpr uint32_t kFoamTexMips = 11u;
    VkImage foamTexImg = VK_NULL_HANDLE;
    VkDeviceMemory foamTexMem = VK_NULL_HANDLE;
    VkImageView foamTexView = VK_NULL_HANDLE;
    bool foamTexFallbackInit = false;
    bool foamTexUploaded = false;

    // Debug view 10 resources
    std::vector<BufferCopy> ubos;
    VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
    VkPipelineLayout pipeLayout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkDescriptorPool descPool = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> sets;
    bool pipelineMsaa = false;
    bool ready = false;

    // FEAT-WATER2: surface pass resources
    uint32_t surfW = 0;
    uint32_t surfH = 0;
    VkImage sceneDepthImg = VK_NULL_HANDLE;
    VkDeviceMemory sceneDepthMem = VK_NULL_HANDLE;
    VkImageView sceneDepthView = VK_NULL_HANDLE;
    VkImageLayout sceneDepthLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    VkImage foamMaskImg = VK_NULL_HANDLE;
    VkDeviceMemory foamMaskMem = VK_NULL_HANDLE;
    VkImageView foamMaskView = VK_NULL_HANDLE;
    VkImageLayout foamMaskLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    // FEAT-T38: transient depth attachment for water mesh depth testing
    VkImage waterDepthImg = VK_NULL_HANDLE;
    VkDeviceMemory waterDepthMem = VK_NULL_HANDLE;
    VkImageView waterDepthView = VK_NULL_HANDLE;
    VkImageLayout waterDepthLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    // FEAT-T60: offscreen see-through coverage (.a) + nearest depth for blended/non-depth-writing 3D draws
    VkImage seeThroughImg = VK_NULL_HANDLE;
    VkDeviceMemory seeThroughMem = VK_NULL_HANDLE;
    VkImageView seeThroughView = VK_NULL_HANDLE;
    VkImageLayout seeThroughLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkImage seeThroughDepthImg = VK_NULL_HANDLE;
    VkDeviceMemory seeThroughDepthMem = VK_NULL_HANDLE;
    VkImageView seeThroughDepthView = VK_NULL_HANDLE;
    VkImageLayout seeThroughDepthLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    std::string seeThroughLogStage; // FEAT-T62: log draw class counts once per level

    std::vector<BufferCopy> surfUbos;
    VkDescriptorPool surfDescPool = VK_NULL_HANDLE;

    VkDescriptorSetLayout dcopySetLayout = VK_NULL_HANDLE;
    VkPipelineLayout dcopyPipeLayout = VK_NULL_HANDLE;
    VkPipeline dcopyPipeline = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> dcopySets;

    VkDescriptorSetLayout foamSetLayout = VK_NULL_HANDLE;
    VkPipelineLayout foamPipeLayout = VK_NULL_HANDLE;
    VkPipeline foamPipeline = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> foamSets;

    VkDescriptorSetLayout surfSetLayout = VK_NULL_HANDLE;
    VkPipelineLayout surfPipeLayout = VK_NULL_HANDLE;
    VkPipeline surfPipeline = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> surfSets;
    // FEAT-T34: camera-centred polar water mesh (3 quality levels: low/med/high)
    // FEAT-T46: world-stable nested clipmap water mesh (3 quality levels)
    BufferCopy clipVbo[3]{};
    BufferCopy clipIbo[3]{};
    uint32_t clipVertexCount[3] = {}; // FEAT-T68
    uint32_t clipIndexCount[3] = {};

    bool surfMsaa = false;
    bool surfReady = false;
    std::chrono::steady_clock::time_point startTp{};
    bool hasStartTp = false;

    // FEAT-T6 FEAT-T19: 1024x1024 ping-pong character ripple height+velocity+foam field (256-unit window)
    std::vector<float> cpuWh;
    static constexpr uint32_t kRippleSize = 1024u;
    VkImage rippleImg[2] = {};
    VkDeviceMemory rippleMem[2] = {};
    VkImageView rippleView[2] = {};
    bool rippleInit[2] = {};
    uint32_t rippleWriteIdx = 0u;
    VkDescriptorSetLayout rippleSetLayout = VK_NULL_HANDLE;
    VkPipelineLayout ripplePipeLayout = VK_NULL_HANDLE;
    VkPipeline ripplePipeline = VK_NULL_HANDLE;
    VkDescriptorPool rippleDescPool = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> rippleSets;
    bool hasPrevChar = false;
    float prevCharPos[3] = {};
    float prevCharSpeed = 0.0f;
    bool wasNearWater = false;
    float rippleOriginX = 0.0f;
    float rippleOriginZ = 0.0f;
    bool hasRippleOrigin = false;
    std::chrono::steady_clock::time_point prevRippleTp{};
    std::chrono::steady_clock::time_point lastRippleSourceTp{}; // FEAT-T68
    bool hasLastRippleSourceTp = false; // FEAT-T68
    bool rippleClearedIdle = true; // FEAT-T68

    // FEAT-T66: multi-actor ripple tracking + UBO (up to 16 nearest actors in 256-unit window)
    static constexpr uint32_t kMaxRippleActors = 16u;
    struct RippleActorGpu {
        float posRad[4] = {};
        float velImm[4] = {};
        float state[4] = {};
    };
    struct RippleActorsUbo {
        float actorCount[4] = {};
        RippleActorGpu actors[kMaxRippleActors]{};
    };
    struct TrackedRippleActor {
        float x = 0.0f, y = 0.0f, z = 0.0f;
        float radius = 4.0f;
        float vx = 0.0f, vy = 0.0f, vz = 0.0f;
        float prevVy = 0.0f;
        float speed = 0.0f;
        float immersion = 0.0f;
        float idleTimer = 1.2f;
        float idleSeed = 0.0f;
        float idleDur = 0.0f;
        float splashCooldown = 0.0f; // FEAT-T67: prevent multi-frame burst re-injection per event
        bool isPlayer = false;
        bool inWater = false;
    };
    std::vector<BufferCopy> rippleActorUbos;
    std::vector<TrackedRippleActor> trackedActors;
    bool hasPrevActors = false;
    std::chrono::steady_clock::time_point lastActorLogTp{};
    bool hasLastActorLogTp = false;
    uint64_t holdAppliedGen = 0; // FEAT-T104

    // FEAT-T43: 512x512 Eikonal arrival-time + travel-dir + shelter map (RGBA16F)
    static constexpr uint32_t kArrivalSize = 512u;
    VkImage arrivalImg = VK_NULL_HANDLE;
    VkDeviceMemory arrivalMem = VK_NULL_HANDLE;
    VkImageView arrivalView = VK_NULL_HANDLE;
    BufferCopy arrivalStaging{};
    bool arrivalInit = false;

    // FEAT-T44: 512x512 reflected arrival + obstacle dist + impact + reflStrength (RGBA16F)
    VkImage reflectImg = VK_NULL_HANDLE;
    VkDeviceMemory reflectMem = VK_NULL_HANDLE;
    VkImageView reflectView = VK_NULL_HANDLE;
    BufferCopy reflectStaging{};
    bool reflectInit = false;

    // FEAT-T49: 1024x1024 R16F ping-pong motion-born foam density simulation
    static constexpr uint32_t kFoamSimSize = 1024u;
    VkImage foamSimImg[2] = {};
    VkDeviceMemory foamSimMem[2] = {};
    VkImageView foamSimView[2] = {};
    bool foamSimInit[2] = {};
    uint32_t foamSimWriteIdx = 0u;
    uint32_t foamSimActiveIdx = 0u;
    bool hasPrevFoamSimTp = false;
    std::chrono::steady_clock::time_point prevFoamSimTp{};
    VkDescriptorSetLayout foamSimSetLayout = VK_NULL_HANDLE;
    VkPipelineLayout foamSimPipeLayout = VK_NULL_HANDLE;
    VkPipeline foamSimPipeline = VK_NULL_HANDLE;
    VkDescriptorPool foamSimDescPool = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> foamSimSets;

    // FEAT-T52: 128x128 async foam density readback + auto limiter
    static constexpr uint32_t kFoamReadSize = 128u;
    VkImage foamReadImg = VK_NULL_HANDLE;
    VkDeviceMemory foamReadMem = VK_NULL_HANDLE;
    VkImageView foamReadView = VK_NULL_HANDLE;
    BufferCopy foamReadStaging{};
    bool foamReadInit = false;
    bool foamReadPending = false;
    uint32_t foamReadWaitFrames = 0u;
    float foamAutoGain = 1.0f;
    std::chrono::steady_clock::time_point lastFoamReadTp{};
    bool hasLastFoamReadTp = false;
    std::vector<uint8_t> nearShoreMask128;

    // FEAT-T19 FEAT-T45: instanced splash droplet billboards (up to 512)
    static constexpr uint32_t kMaxSplash = 512u;
    struct WaterImpactPoint { // FEAT-T45
        float x = 0.0f, z = 0.0f;
        float nx = 0.0f, nz = 0.0f;
        float arrival = 0.0f;
        float impact = 0.0f;
        float y = 0.0f;
    };
    std::vector<WaterImpactPoint> impactPts;
    float impactLastPhase[256] = {};
    struct SplashParticle {
        float pos[3] = {};
        float vel[3] = {};
        float age = 0.0f;
        float maxAge = 0.6f;
        float size = 2.0f;
    };
    struct SplashGpu {
        float posSize[4] = {};
        float colorAlpha[4] = {};
    };
    std::vector<SplashParticle> splashPool;
    uint32_t splashRng = 0x517CC1B7u;
    std::vector<BufferCopy> splashBufs;
    VkDescriptorSetLayout splashSetLayout = VK_NULL_HANDLE;
    VkPipelineLayout splashPipeLayout = VK_NULL_HANDLE;
    VkPipeline splashPipeline = VK_NULL_HANDLE;
    VkDescriptorPool splashDescPool = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> splashSets;

    // FEAT-T21: 3-cascade CPU Tessendorf FFT ocean (N=128 RGBA16F)
    static constexpr uint32_t kOceanN = 128u;
    static constexpr uint32_t kOceanCascades = 3u;
    VkImage oceanImg[kOceanCascades] = {};
    VkDeviceMemory oceanMem[kOceanCascades] = {};
    VkImageView oceanView[kOceanCascades] = {};
    BufferCopy oceanStaging[kOceanCascades] = {};
    bool oceanInit[kOceanCascades] = {};
    VkSampler oceanSampler = VK_NULL_HANDLE;

    // FEAT-T30: 1024x1024 obstacle/energy texture (RGBA16F)
    static constexpr uint32_t kObstSize = 1024u;
    VkImage obstImg = VK_NULL_HANDLE;
    VkDeviceMemory obstMem = VK_NULL_HANDLE;
    VkImageView obstView = VK_NULL_HANDLE;
    BufferCopy obstStaging{};
    bool obstInit = false;
    VkSampler obstSampler = VK_NULL_HANDLE;
    bool r32LinearChecked = false; // FEAT-T71
    bool r32LinearSupported = false; // FEAT-T71
};

RdWaterVkState s_water;

struct WaterPendingMapBuild // FEAT-WATER3f: file-scope statics so RdWaterVkState remains assignable
{
    uint64_t gen = 0;
    uint64_t scnGen = 0; // FEAT-T108
    float minX = 0.0f, minZ = 0.0f, spanX = 1.0f, spanZ = 1.0f;
    std::vector<float> sb;
    std::vector<float> dist;
    std::vector<float> wh; // FEAT-WATER4c
    std::vector<float> travel; // FEAT-T30
    bool ready = false;
};
std::mutex s_waterBuildMtx;
std::thread s_waterBuildThread;
std::atomic<uint64_t> s_waterBuildGen{0};
WaterPendingMapBuild s_waterCompletedBuild{};

void waterTickRetired()
{
    for (size_t i = 0; i < s_water.retired.size();)
    {
        if (s_water.retired[i].framesLeft > 1u)
        {
            --s_water.retired[i].framesLeft;
            ++i;
            continue;
        }
        WaterRetiredRes &r = s_water.retired[i];
        enhDestroyBuffer(r.buf);
        if (r.view != VK_NULL_HANDLE) vkDestroyImageView(s_vk.device, r.view, nullptr);
        if (r.image != VK_NULL_HANDLE) vkDestroyImage(s_vk.device, r.image, nullptr);
        if (r.mem != VK_NULL_HANDLE) vkFreeMemory(s_vk.device, r.mem, nullptr);
        s_water.retired[i] = std::move(s_water.retired.back());
        s_water.retired.pop_back();
    }
}

void waterRetireGeometry()
{
    const uint32_t delay = std::max(1u, s_vk.framesInFlight);
    if (s_water.vertexBuffer.buffer != VK_NULL_HANDLE)
    {
        s_water.retired.push_back(WaterRetiredRes{s_water.vertexBuffer, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, delay});
        s_water.vertexBuffer = BufferCopy{};
    }
    if (s_water.foamVertexBuffer.buffer != VK_NULL_HANDLE)
    {
        s_water.retired.push_back(WaterRetiredRes{s_water.foamVertexBuffer, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, delay});
        s_water.foamVertexBuffer = BufferCopy{};
    }
    if (s_water.seabedImg != VK_NULL_HANDLE || s_water.seabedView != VK_NULL_HANDLE)
    {
        s_water.retired.push_back(WaterRetiredRes{BufferCopy{}, s_water.seabedImg, s_water.seabedMem, s_water.seabedView, delay});
        s_water.seabedImg = VK_NULL_HANDLE;
        s_water.seabedMem = VK_NULL_HANDLE;
        s_water.seabedView = VK_NULL_HANDLE;
    }
    if (s_water.pendingSeabedStaging.buffer != VK_NULL_HANDLE)
    {
        s_water.retired.push_back(WaterRetiredRes{s_water.pendingSeabedStaging, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, delay});
        s_water.pendingSeabedStaging = BufferCopy{};
    }
    s_water.pendingSeabedUpload = false;
    if (s_water.shoreImg != VK_NULL_HANDLE || s_water.shoreView != VK_NULL_HANDLE) // FEAT-WATER3
    {
        s_water.retired.push_back(WaterRetiredRes{BufferCopy{}, s_water.shoreImg, s_water.shoreMem, s_water.shoreView, delay});
        s_water.shoreImg = VK_NULL_HANDLE;
        s_water.shoreMem = VK_NULL_HANDLE;
        s_water.shoreView = VK_NULL_HANDLE;
    }
    if (s_water.pendingShoreStaging.buffer != VK_NULL_HANDLE)
    {
        s_water.retired.push_back(WaterRetiredRes{s_water.pendingShoreStaging, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, delay});
        s_water.pendingShoreStaging = BufferCopy{};
    }
    s_water.pendingShoreUpload = false;
    if (s_water.waterHeightImg != VK_NULL_HANDLE || s_water.waterHeightView != VK_NULL_HANDLE) // FEAT-WATER4c
    {
        s_water.retired.push_back(WaterRetiredRes{BufferCopy{}, s_water.waterHeightImg, s_water.waterHeightMem, s_water.waterHeightView, delay});
        s_water.waterHeightImg = VK_NULL_HANDLE;
        s_water.waterHeightMem = VK_NULL_HANDLE;
        s_water.waterHeightView = VK_NULL_HANDLE;
    }
    if (s_water.pendingWaterHeightStaging.buffer != VK_NULL_HANDLE)
    {
        s_water.retired.push_back(WaterRetiredRes{s_water.pendingWaterHeightStaging, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, delay});
        s_water.pendingWaterHeightStaging = BufferCopy{};
    }
    s_water.pendingWaterHeightUpload = false;
    if (s_water.coastTravelImg != VK_NULL_HANDLE || s_water.coastTravelView != VK_NULL_HANDLE) // FEAT-T30
    {
        s_water.retired.push_back(WaterRetiredRes{BufferCopy{}, s_water.coastTravelImg, s_water.coastTravelMem, s_water.coastTravelView, delay});
        s_water.coastTravelImg = VK_NULL_HANDLE;
        s_water.coastTravelMem = VK_NULL_HANDLE;
        s_water.coastTravelView = VK_NULL_HANDLE;
    }
    if (s_water.pendingCoastTravelStaging.buffer != VK_NULL_HANDLE)
    {
        s_water.retired.push_back(WaterRetiredRes{s_water.pendingCoastTravelStaging, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, delay});
        s_water.pendingCoastTravelStaging = BufferCopy{};
    }
    s_water.pendingCoastTravelUpload = false;
    s_water.vertexCount = 0;
    s_water.foamVertexCount = 0;
    s_water.holdAppliedGen = 0; // FEAT-T108
}

void waterFillAndSmoothGrid(std::vector<float> &grid, float emptyFallback) // FEAT-WATER2 FEAT-WATER3e FEAT-WATER4c
{
    constexpr uint32_t N = RdWaterVkState::kSeabedSize;
    std::vector<uint8_t> isHole(static_cast<size_t>(N) * N, 0u);
    std::vector<uint32_t> queue;
    queue.reserve(static_cast<size_t>(N) * N / 4u);
    for (size_t i = 0; i < grid.size(); ++i)
    {
        if (grid[i] > -1e20f)
            queue.push_back(static_cast<uint32_t>(i));
        else
            isHole[i] = 1u;
    }

    if (queue.empty())
    {
        std::fill(grid.begin(), grid.end(), emptyFallback);
        return;
    }

    std::vector<uint8_t> inQueue(grid.size(), 0u);
    for (uint32_t idx : queue) inQueue[idx] = 1u;
    size_t qHead = 0;
    const int dx[4] = {-1, 1, 0, 0};
    const int dz[4] = {0, 0, -1, 1};
    while (qHead < queue.size())
    {
        const uint32_t cur = queue[qHead++];
        const int cx = static_cast<int>(cur % N);
        const int cz = static_cast<int>(cur / N);
        for (int k = 0; k < 4; ++k)
        {
            const int nx = cx + dx[k];
            const int nz = cz + dz[k];
            if (nx < 0 || nx >= static_cast<int>(N) || nz < 0 || nz >= static_cast<int>(N)) continue;
            const uint32_t ni = static_cast<uint32_t>(nz) * N + static_cast<uint32_t>(nx);
            if (inQueue[ni]) continue;
            inQueue[ni] = 1u;
            float sum = 0.0f;
            int cnt = 0;
            for (int j = 0; j < 4; ++j)
            {
                const int ax = nx + dx[j];
                const int az = nz + dz[j];
                if (ax >= 0 && ax < static_cast<int>(N) && az >= 0 && az < static_cast<int>(N))
                {
                    const float av = grid[static_cast<size_t>(az) * N + static_cast<size_t>(ax)];
                    if (av > -1e20f) { sum += av; ++cnt; }
                }
            }
            grid[ni] = (cnt > 0) ? (sum / static_cast<float>(cnt)) : grid[cur];
            queue.push_back(ni);
        }
    }
    // Lightly smooth filled hole cells
    std::vector<float> tmp = grid;
    for (int pass = 0; pass < 2; ++pass)
    {
        for (uint32_t z = 1u; z + 1u < N; ++z)
        {
            for (uint32_t x = 1u; x + 1u < N; ++x)
            {
                const size_t idx = static_cast<size_t>(z) * N + x;
                if (!isHole[idx]) continue;
                tmp[idx] = (grid[idx - 1u] + grid[idx + 1u] + grid[idx - N] + grid[idx + N] + grid[idx] * 2.0f) / 6.0f;
            }
        }
        grid.swap(tmp);
    }
}

void waterBuildSurfaceHeightCpu(const RdScenery &scn, float dominantY, float minX, float minZ, float maxX, float maxZ,
                                std::vector<float> &wh) // FEAT-WATER4c: surface height map from up-facing flat water tris
{
    constexpr uint32_t N = RdWaterVkState::kSeabedSize;
    const float spanX = std::max(maxX - minX, 1.0f);
    const float spanZ = std::max(maxZ - minZ, 1.0f);
    const float invSpanX = static_cast<float>(N) / spanX;
    const float invSpanZ = static_cast<float>(N) / spanZ;

    wh.assign(static_cast<size_t>(N) * N, -1e30f);
    for (const RdWaterPiece &wp : scn.water)
    {
        if (wp.isFoam) continue;
        const RdSceneryPiece &pc = wp.piece;
        const size_t nv = pc.positions.size() / 3u;
        for (size_t ii = 0; ii + 2u < pc.indices.size(); ii += 3u)
        {
            const uint32_t i0 = pc.indices[ii + 0u];
            const uint32_t i1 = pc.indices[ii + 1u];
            const uint32_t i2 = pc.indices[ii + 2u];
            if (i0 >= nv || i1 >= nv || i2 >= nv) continue;

            const float wx0 = pc.positions[i0 * 3u + 0u], y0 = pc.positions[i0 * 3u + 1u], wz0 = pc.positions[i0 * 3u + 2u];
            const float wx1 = pc.positions[i1 * 3u + 0u], y1 = pc.positions[i1 * 3u + 1u], wz1 = pc.positions[i1 * 3u + 2u];
            const float wx2 = pc.positions[i2 * 3u + 0u], y2 = pc.positions[i2 * 3u + 1u], wz2 = pc.positions[i2 * 3u + 2u];

            const float ex1 = wx1 - wx0, ey1 = y1 - y0, ez1 = wz1 - wz0;
            const float ex2 = wx2 - wx0, ey2 = y2 - y0, ez2 = wz2 - wz0;
            const float nx = ey1 * ez2 - ez1 * ey2;
            const float ny = ez1 * ex2 - ex1 * ez2;
            const float nz = ex1 * ey2 - ey1 * ex2;
            const float area2 = std::sqrt(nx * nx + ny * ny + nz * nz);
            if (area2 < 1e-4f || std::fabs(ny) < 0.85f * area2) continue;

            const float x0 = (wx0 - minX) * invSpanX, z0 = (wz0 - minZ) * invSpanZ;
            const float x1 = (wx1 - minX) * invSpanX, z1 = (wz1 - minZ) * invSpanZ;
            const float x2 = (wx2 - minX) * invSpanX, z2 = (wz2 - minZ) * invSpanZ;
            const float area = (x1 - x0) * (z2 - z0) - (x2 - x0) * (z1 - z0);
            if (std::fabs(area) < 1e-6f) continue;
            const float invArea = 1.0f / area;

            const int bx0 = std::max(0, static_cast<int>(std::floor(std::min({x0, x1, x2}))));
            const int bz0 = std::max(0, static_cast<int>(std::floor(std::min({z0, z1, z2}))));
            const int bx1 = std::min(static_cast<int>(N) - 1, static_cast<int>(std::ceil(std::max({x0, x1, x2}))));
            const int bz1 = std::min(static_cast<int>(N) - 1, static_cast<int>(std::ceil(std::max({z0, z1, z2}))));

            for (int iz = bz0; iz <= bz1; ++iz)
            {
                const float pz = static_cast<float>(iz) + 0.5f;
                for (int ix = bx0; ix <= bx1; ++ix)
                {
                    const float px = static_cast<float>(ix) + 0.5f;
                    const float w0 = ((x1 - px) * (z2 - pz) - (x2 - px) * (z1 - pz)) * invArea;
                    const float w1 = ((x2 - px) * (z0 - pz) - (x0 - px) * (z2 - pz)) * invArea;
                    const float w2 = 1.0f - w0 - w1;
                    if (w0 >= -1e-4f && w1 >= -1e-4f && w2 >= -1e-4f)
                    {
                        const float y = w0 * y0 + w1 * y1 + w2 * y2;
                        float &cell = wh[static_cast<size_t>(iz) * N + static_cast<size_t>(ix)];
                        if (y > cell) cell = y;
                    }
                }
            }
        }
    }

    waterFillAndSmoothGrid(wh, dominantY);
}

float sampleWaterHeightGrid(const std::vector<float> &wh, float minX, float minZ, float maxX, float maxZ,
                            float dominantY, float x, float z) // FEAT-WATER4c
{
    constexpr uint32_t N = RdWaterVkState::kSeabedSize;
    if (wh.size() != static_cast<size_t>(N) * N) return dominantY;
    const float u = (x - minX) / std::max(maxX - minX, 1.0f);
    const float v = (z - minZ) / std::max(maxZ - minZ, 1.0f);
    if (u < 0.0f || u > 1.0f || v < 0.0f || v > 1.0f) return dominantY;
    const float px = std::clamp(u * static_cast<float>(N) - 0.5f, 0.0f, static_cast<float>(N - 1u));
    const float pz = std::clamp(v * static_cast<float>(N) - 0.5f, 0.0f, static_cast<float>(N - 1u));
    const int x0 = std::clamp(static_cast<int>(std::floor(px)), 0, static_cast<int>(N) - 1);
    const int z0 = std::clamp(static_cast<int>(std::floor(pz)), 0, static_cast<int>(N) - 1);
    const int x1 = std::min(x0 + 1, static_cast<int>(N) - 1);
    const int z1 = std::min(z0 + 1, static_cast<int>(N) - 1);
    const float fx = px - static_cast<float>(x0);
    const float fz = pz - static_cast<float>(z0);
    const float v00 = wh[static_cast<size_t>(z0) * N + static_cast<size_t>(x0)];
    const float v10 = wh[static_cast<size_t>(z0) * N + static_cast<size_t>(x1)];
    const float v01 = wh[static_cast<size_t>(z1) * N + static_cast<size_t>(x0)];
    const float v11 = wh[static_cast<size_t>(z1) * N + static_cast<size_t>(x1)];
    return (v00 * (1.0f - fx) + v10 * fx) * (1.0f - fz) + (v01 * (1.0f - fx) + v11 * fx) * fz;
}

void waterBuildSeabedCpu(const RdScenery &scn, const std::vector<float> &wh, float dominantY, float maxWaterY,
                         float minX, float minZ, float maxX, float maxZ,
                         std::vector<float> &sb) // FEAT-WATER2 FEAT-WATER3e FEAT-WATER4c
{
    constexpr uint32_t N = RdWaterVkState::kSeabedSize;
    const float spanX = std::max(maxX - minX, 1.0f);
    const float spanZ = std::max(maxZ - minZ, 1.0f);
    const float invSpanX = static_cast<float>(N) / spanX;
    const float invSpanZ = static_cast<float>(N) / spanZ;
    const float maxYLimit = maxWaterY + 1.0f;

    sb.assign(static_cast<size_t>(N) * N, -1e30f);
    for (const RdSceneryPiece &pc : scn.pieces)
    {
        if (pc.noShadowCast) continue; // FEAT-WATER4b: skip foam strips / non-shadow-casters
        const size_t nv = pc.positions.size() / 3u;
        for (size_t ii = 0; ii + 2u < pc.indices.size(); ii += 3u)
        {
            const uint32_t i0 = pc.indices[ii + 0u];
            const uint32_t i1 = pc.indices[ii + 1u];
            const uint32_t i2 = pc.indices[ii + 2u];
            if (i0 >= nv || i1 >= nv || i2 >= nv) continue;

            const float y0 = pc.positions[i0 * 3u + 1u];
            const float y1 = pc.positions[i1 * 3u + 1u];
            const float y2 = pc.positions[i2 * 3u + 1u];
            if (std::min({y0, y1, y2}) > maxYLimit) continue;

            const float x0 = (pc.positions[i0 * 3u + 0u] - minX) * invSpanX;
            const float z0 = (pc.positions[i0 * 3u + 2u] - minZ) * invSpanZ;
            const float x1 = (pc.positions[i1 * 3u + 0u] - minX) * invSpanX;
            const float z1 = (pc.positions[i1 * 3u + 2u] - minZ) * invSpanZ;
            const float x2 = (pc.positions[i2 * 3u + 0u] - minX) * invSpanX;
            const float z2 = (pc.positions[i2 * 3u + 2u] - minZ) * invSpanZ;

            const float area = (x1 - x0) * (z2 - z0) - (x2 - x0) * (z1 - z0);
            if (std::fabs(area) < 1e-6f) continue;
            const float invArea = 1.0f / area;

            const int bx0 = std::max(0, static_cast<int>(std::floor(std::min({x0, x1, x2}))));
            const int bz0 = std::max(0, static_cast<int>(std::floor(std::min({z0, z1, z2}))));
            const int bx1 = std::min(static_cast<int>(N) - 1, static_cast<int>(std::ceil(std::max({x0, x1, x2}))));
            const int bz1 = std::min(static_cast<int>(N) - 1, static_cast<int>(std::ceil(std::max({z0, z1, z2}))));

            for (int iz = bz0; iz <= bz1; ++iz)
            {
                const float pz = static_cast<float>(iz) + 0.5f;
                for (int ix = bx0; ix <= bx1; ++ix)
                {
                    const float px = static_cast<float>(ix) + 0.5f;
                    const float w0 = ((x1 - px) * (z2 - pz) - (x2 - px) * (z1 - pz)) * invArea;
                    const float w1 = ((x2 - px) * (z0 - pz) - (x0 - px) * (z2 - pz)) * invArea;
                    const float w2 = 1.0f - w0 - w1;
                    if (w0 >= -1e-4f && w1 >= -1e-4f && w2 >= -1e-4f)
                    {
                        const size_t idx = static_cast<size_t>(iz) * N + static_cast<size_t>(ix);
                        const float yLimit = wh[idx] + 1.0f;
                        const float y = w0 * y0 + w1 * y1 + w2 * y2;
                        if (y <= yLimit)
                        {
                            float &cell = sb[idx];
                            if (y > cell) cell = y;
                        }
                    }
                }
            }
        }
    }

    waterFillAndSmoothGrid(sb, dominantY - 50.0f);
}

struct WaterCoastSeg // FEAT-WATER3e
{
    float ax, az, bx, bz;
};

void waterBuildShoreDistCpu(const std::vector<WaterCoastSeg> &segs, float minX, float minZ, float maxX, float maxZ,
                            std::vector<float> &dist) // FEAT-WATER3 FEAT-WATER3e
{
    constexpr uint32_t N = RdWaterVkState::kSeabedSize;
    const float spanX = std::max(maxX - minX, 1.0f);
    const float spanZ = std::max(maxZ - minZ, 1.0f);
    const float invSpanX = static_cast<float>(N) / spanX;
    const float invSpanZ = static_cast<float>(N) / spanZ;
    const float cellW = spanX / static_cast<float>(N);
    const float cellH = spanZ / static_cast<float>(N);
    constexpr float kInf = 1e20f;

    dist.assign(static_cast<size_t>(N) * N, kInf);
    if (segs.empty())
    {
        std::fill(dist.begin(), dist.end(), 1e4f);
        return;
    }

    auto markPoint = [&](int ix, int iz) {
        if (ix >= 0 && ix < static_cast<int>(N) && iz >= 0 && iz < static_cast<int>(N))
            dist[static_cast<size_t>(iz) * N + static_cast<size_t>(ix)] = 0.0f;
    };
    auto rasterSeg = [&](float x0, float z0, float x1, float z1) {
        const float dx = x1 - x0;
        const float dz = z1 - z0;
        const int steps = std::max(1, static_cast<int>(std::ceil(std::max(std::fabs(dx), std::fabs(dz)) * 1.5f)));
        const int clamped = std::min(steps, static_cast<int>(N) * 2);
        for (int s = 0; s <= clamped; ++s)
        {
            const float t = static_cast<float>(s) / static_cast<float>(clamped);
            markPoint(static_cast<int>(std::floor(x0 + dx * t)), static_cast<int>(std::floor(z0 + dz * t)));
        }
    };

    for (const WaterCoastSeg &sg : segs)
        rasterSeg((sg.ax - minX) * invSpanX, (sg.az - minZ) * invSpanZ,
                  (sg.bx - minX) * invSpanX, (sg.bz - minZ) * invSpanZ);

    // Separable 2D Euclidean distance transform (Felzenszwalb & Huttenlocher)
    std::vector<int> v(N);
    std::vector<float> z(N + 1u);
    std::vector<float> f(N);
    auto edt1d = [&](float *line, uint32_t len, float scale2) {
        for (uint32_t i = 0; i < len; ++i) f[i] = line[i];
        int k = 0;
        v[0] = 0;
        z[0] = -kInf;
        z[1] = kInf;
        for (int q = 1; q < static_cast<int>(len); ++q)
        {
            float s = 0.0f;
            while (true)
            {
                const int r = v[k];
                const float dq = static_cast<float>(q) * static_cast<float>(q) - static_cast<float>(r) * static_cast<float>(r);
                const float denom = 2.0f * scale2 * static_cast<float>(q - r);
                s = ((f[q] - f[r]) + scale2 * dq) / denom;
                if (s > z[k] || k == 0)
                    break;
                --k;
            }
            if (k == 0 && s <= z[0])
            {
                v[0] = q;
                z[1] = kInf;
            }
            else
            {
                ++k;
                v[k] = q;
                z[k] = s;
                z[k + 1] = kInf;
            }
        }
        k = 0;
        for (int q = 0; q < static_cast<int>(len); ++q)
        {
            while (z[k + 1] < static_cast<float>(q)) ++k;
            const float d = static_cast<float>(q - v[k]);
            line[q] = scale2 * d * d + f[v[k]];
        }
    };

    const float sx2 = cellW * cellW;
    const float sz2 = cellH * cellH;
    for (uint32_t row = 0; row < N; ++row)
        edt1d(dist.data() + static_cast<size_t>(row) * N, N, sx2);

    std::vector<float> col(N);
    for (uint32_t c = 0; c < N; ++c)
    {
        for (uint32_t r = 0; r < N; ++r) col[r] = dist[static_cast<size_t>(r) * N + c];
        edt1d(col.data(), N, sz2);
        for (uint32_t r = 0; r < N; ++r) dist[static_cast<size_t>(r) * N + c] = std::sqrt(std::max(col[r], 0.0f));
    }

    // Sub-texel exact point-to-segment distance in a narrow band near the coast
    const float bandThresh = 3.5f * std::max(cellW, cellH);
    for (float &d : dist)
    {
        if (d <= bandThresh)
            d = kInf;
    }
    constexpr int kBandPad = 5;
    for (const WaterCoastSeg &sg : segs)
    {
        const float tx0 = (sg.ax - minX) * invSpanX;
        const float tz0 = (sg.az - minZ) * invSpanZ;
        const float tx1 = (sg.bx - minX) * invSpanX;
        const float tz1 = (sg.bz - minZ) * invSpanZ;
        const int bx0 = std::max(0, static_cast<int>(std::floor(std::min(tx0, tx1))) - kBandPad);
        const int bz0 = std::max(0, static_cast<int>(std::floor(std::min(tz0, tz1))) - kBandPad);
        const int bx1 = std::min(static_cast<int>(N) - 1, static_cast<int>(std::ceil(std::max(tx0, tx1))) + kBandPad);
        const int bz1 = std::min(static_cast<int>(N) - 1, static_cast<int>(std::ceil(std::max(tz0, tz1))) + kBandPad);
        const float abx = sg.bx - sg.ax;
        const float abz = sg.bz - sg.az;
        const float abLen2 = abx * abx + abz * abz;
        for (int iz = bz0; iz <= bz1; ++iz)
        {
            const float pz = minZ + (static_cast<float>(iz) + 0.5f) * cellH;
            for (int ix = bx0; ix <= bx1; ++ix)
            {
                const float px = minX + (static_cast<float>(ix) + 0.5f) * cellW;
                float t = 0.0f;
                if (abLen2 > 1e-8f)
                    t = std::clamp(((px - sg.ax) * abx + (pz - sg.az) * abz) / abLen2, 0.0f, 1.0f);
                const float dx = px - (sg.ax + abx * t);
                const float dz = pz - (sg.az + abz * t);
                const float d = std::sqrt(dx * dx + dz * dz);
                float &cell = dist[static_cast<size_t>(iz) * N + static_cast<size_t>(ix)];
                if (d < cell)
                    cell = d;
            }
        }
    }
}

void waterBuildCoastTravelCpu(const std::vector<float> &sb, const std::vector<float> &wh,
                              const std::vector<float> &dist, std::vector<float> &travel) // FEAT-T30
{
    constexpr uint32_t N = RdWaterVkState::kSeabedSize;
    const size_t total = static_cast<size_t>(N) * N;
    travel.assign(total, 0.0f);
    if (sb.size() < total || wh.size() < total || dist.size() < total)
        return;

    for (size_t i = 0; i < total; ++i)
    {
        const float depth = wh[i] - sb[i];
        if (depth > 0.02f)
        {
            const float shoal = 1.0f + 1.4f / (1.0f + 0.06f * depth);
            travel[i] = dist[i] * shoal;
        }
        else
        {
            travel[i] = -dist[i] * 0.5f;
        }
    }

    // 6-pass separable 5-tap blur so travel-time gradient is C2-smooth near shore
    std::vector<float> tmp(total, 0.0f);
    for (int pass = 0; pass < 6; ++pass)
    {
        for (uint32_t z = 0; z < N; ++z)
        {
            const float *src = travel.data() + static_cast<size_t>(z) * N;
            float *dst = tmp.data() + static_cast<size_t>(z) * N;
            for (uint32_t x = 0; x < N; ++x)
            {
                const uint32_t xm2 = (x >= 2u) ? (x - 2u) : 0u;
                const uint32_t xm1 = (x >= 1u) ? (x - 1u) : 0u;
                const uint32_t xp1 = std::min(x + 1u, N - 1u);
                const uint32_t xp2 = std::min(x + 2u, N - 1u);
                dst[x] = (src[xm2] + 2.0f * src[xm1] + 4.0f * src[x] + 2.0f * src[xp1] + src[xp2]) * 0.1f;
            }
        }
        for (uint32_t z = 0; z < N; ++z)
        {
            const uint32_t zm2 = (z >= 2u) ? (z - 2u) : 0u;
            const uint32_t zm1 = (z >= 1u) ? (z - 1u) : 0u;
            const uint32_t zp1 = std::min(z + 1u, N - 1u);
            const uint32_t zp2 = std::min(z + 2u, N - 1u);
            const float *r0 = tmp.data() + static_cast<size_t>(zm2) * N;
            const float *r1 = tmp.data() + static_cast<size_t>(zm1) * N;
            const float *r2 = tmp.data() + static_cast<size_t>(z) * N;
            const float *r3 = tmp.data() + static_cast<size_t>(zp1) * N;
            const float *r4 = tmp.data() + static_cast<size_t>(zp2) * N;
            float *dst = travel.data() + static_cast<size_t>(z) * N;
            for (uint32_t x = 0; x < N; ++x)
                dst[x] = (r0[x] + 2.0f * r1[x] + 4.0f * r2[x] + 2.0f * r3[x] + r4[x]) * 0.1f;
        }
    }
}

struct WaterCacheKey128 // FEAT-T102
{
    uint64_t lo = 0xcbf29ce484222325ull;
    uint64_t hi = 0x9e3779b97f4a7c15ull;
    void feedBytes(const void *data, size_t len)
    {
        const uint8_t *p = static_cast<const uint8_t *>(data);
        size_t i = 0;
        while (i + 8u <= len)
        {
            uint64_t v = 0;
            std::memcpy(&v, p + i, 8u);
            lo ^= v;
            lo *= 0x100000001b3ull;
            hi ^= v + 0x9e3779b97f4a7c15ull + (hi << 6) + (hi >> 2);
            hi *= 0xbf58476d1ce4e5b9ull;
            i += 8u;
        }
        while (i < len)
        {
            lo ^= p[i];
            lo *= 0x100000001b3ull;
            hi ^= static_cast<uint64_t>(p[i]) + 0x9e3779b97f4a7c15ull + (hi << 6) + (hi >> 2);
            hi *= 0xbf58476d1ce4e5b9ull;
            ++i;
        }
    }
    template <typename T>
    void feedVal(const T &v) { feedBytes(&v, sizeof(T)); }
    void feedStr(const std::string &s)
    {
        const uint64_t n = s.size();
        feedVal(n);
        if (n > 0u) feedBytes(s.data(), n);
    }
};

struct WaterCacheHeader // FEAT-T102
{
    uint32_t magic = 0x31544157u; // 'WAT1'
    uint32_t version = 2u;
    uint64_t keyLo = 0;
    uint64_t keyHi = 0;
    uint32_t gridSize = 0;
    uint32_t reserved = 0;
    float mapMinX = 0.0f;
    float mapMinZ = 0.0f;
    float mapSpanX = 0.0f;
    float mapSpanZ = 0.0f;
    uint64_t payloadHash = 0;
};

uint64_t waterCacheHashGrids(const std::vector<float> &a, const std::vector<float> &b,
                             const std::vector<float> &c, const std::vector<float> &d)
{
    WaterCacheKey128 h;
    h.feedBytes(a.data(), a.size() * sizeof(float));
    h.feedBytes(b.data(), b.size() * sizeof(float));
    h.feedBytes(c.data(), c.size() * sizeof(float));
    h.feedBytes(d.data(), d.size() * sizeof(float));
    return h.lo ^ (h.hi * 0x9e3779b97f4a7c15ull);
}

void waterEnsureGeometry()
{
    uint64_t scnGen = 0;
    const std::shared_ptr<const RdScenery> scn = ps2xSceneryCurrent(scnGen);
    if (!scn || scn->water.empty())
    {
        s_water.curScnGen = 0;
        if (s_water.vertexBuffer.buffer != VK_NULL_HANDLE || s_water.seabedImg != VK_NULL_HANDLE)
        {
            waterRetireGeometry();
            s_water.uploadedLayoutHash = 0;
            s_water.hasWaterBounds = false;
        }
        return;
    }
    s_water.curScnGen = scnGen;
    if (scn->layoutHash == s_water.uploadedLayoutHash && s_water.uploadedLayoutHash != 0)
    {
        if (s_water.holdAppliedGen != 0u && s_water.seabedView != VK_NULL_HANDLE)
            s_water.holdAppliedGen = scnGen; // FEAT-T108: keep synced if only matrixHash bumped scnGen
        return;
    }

    waterRetireGeometry();
    s_water.uploadedLayoutHash = scn->layoutHash;

    std::vector<float> verts;
    std::vector<float> foamVerts;
    double seaYSum = 0.0;
    size_t seaYCount = 0;
    double allYSum = 0.0;
    size_t allYCount = 0;
    float minX = 1e30f, minZ = 1e30f, maxX = -1e30f, maxZ = -1e30f;
    float foamMinX = 1e30f, foamMinZ = 1e30f, foamMaxX = -1e30f, foamMaxZ = -1e30f;
    bool hasFoamBounds = false;
    std::unordered_map<int, std::pair<double, double>> levelHist; // FEAT-WATER4c: binY -> {areaSum, yAreaSum}
    double totalFlatArea = 0.0;
    float maxFlatY = -1e30f;

    for (const RdWaterPiece &wp : scn->water)
    {
        const RdSceneryPiece &pc = wp.piece;
        const size_t nv = pc.positions.size() / 3u;
        for (size_t vi = 0; vi < nv; ++vi)
        {
            const float x = pc.positions[vi * 3u + 0u];
            const float y = pc.positions[vi * 3u + 1u];
            const float z = pc.positions[vi * 3u + 2u];
            minX = std::min(minX, x); maxX = std::max(maxX, x);
            minZ = std::min(minZ, z); maxZ = std::max(maxZ, z);
            if (wp.isFoam)
            {
                foamMinX = std::min(foamMinX, x); foamMaxX = std::max(foamMaxX, x);
                foamMinZ = std::min(foamMinZ, z); foamMaxZ = std::max(foamMaxZ, z);
                hasFoamBounds = true;
            }
            allYSum += y; ++allYCount;
            if (!wp.isFoam) { seaYSum += y; ++seaYCount; }
        }
        std::vector<float> &dst = wp.isFoam ? foamVerts : verts;
        for (size_t ii = 0; ii + 2u < pc.indices.size(); ii += 3u)
        {
            const uint32_t i0 = pc.indices[ii + 0u];
            const uint32_t i1 = pc.indices[ii + 1u];
            const uint32_t i2 = pc.indices[ii + 2u];
            if (i0 >= nv || i1 >= nv || i2 >= nv) continue;
            if (!wp.isFoam) // FEAT-WATER4c: area-weighted height histogram of near-flat water triangles
            {
                const float wx0 = pc.positions[i0 * 3u + 0u], y0 = pc.positions[i0 * 3u + 1u], wz0 = pc.positions[i0 * 3u + 2u];
                const float wx1 = pc.positions[i1 * 3u + 0u], y1 = pc.positions[i1 * 3u + 1u], wz1 = pc.positions[i1 * 3u + 2u];
                const float wx2 = pc.positions[i2 * 3u + 0u], y2 = pc.positions[i2 * 3u + 1u], wz2 = pc.positions[i2 * 3u + 2u];
                const float ex1 = wx1 - wx0, ey1 = y1 - y0, ez1 = wz1 - wz0;
                const float ex2 = wx2 - wx0, ey2 = y2 - y0, ez2 = wz2 - wz0;
                const float nx = ey1 * ez2 - ez1 * ey2;
                const float ny = ez1 * ex2 - ex1 * ez2;
                const float nz = ex1 * ey2 - ey1 * ex2;
                const float area2 = std::sqrt(nx * nx + ny * ny + nz * nz);
                if (area2 > 1e-4f && std::fabs(ny) >= 0.85f * area2)
                {
                    const float triY = (y0 + y1 + y2) / 3.0f;
                    const int binY = static_cast<int>(std::llround(triY));
                    auto &entry = levelHist[binY];
                    entry.first += static_cast<double>(area2);
                    entry.second += static_cast<double>(area2) * static_cast<double>(triY);
                    totalFlatArea += static_cast<double>(area2);
                    maxFlatY = std::max(maxFlatY, std::max({y0, y1, y2}));
                }
            }
            for (uint32_t idx : {i0, i1, i2})
            {
                dst.push_back(pc.positions[idx * 3u + 0u]);
                dst.push_back(pc.positions[idx * 3u + 1u]);
                dst.push_back(pc.positions[idx * 3u + 2u]);
                if (!wp.isFoam)
                {
                    verts.push_back(pc.positions[idx * 3u + 0u]);
                    verts.push_back(pc.positions[idx * 3u + 1u]);
                    verts.push_back(pc.positions[idx * 3u + 2u]);
                }
            }
        }
    }
    // Note: verts for debug view 10 should include all water pieces (sea + foam)
    verts.clear();
    for (const RdWaterPiece &wp : scn->water)
    {
        const RdSceneryPiece &pc = wp.piece;
        const size_t nv = pc.positions.size() / 3u;
        for (size_t ii = 0; ii + 2u < pc.indices.size(); ii += 3u)
        {
            const uint32_t i0 = pc.indices[ii + 0u];
            const uint32_t i1 = pc.indices[ii + 1u];
            const uint32_t i2 = pc.indices[ii + 2u];
            if (i0 >= nv || i1 >= nv || i2 >= nv) continue;
            for (uint32_t idx : {i0, i1, i2})
            {
                verts.push_back(pc.positions[idx * 3u + 0u]);
                verts.push_back(pc.positions[idx * 3u + 1u]);
                verts.push_back(pc.positions[idx * 3u + 2u]);
            }
        }
    }

    if (!verts.empty())
    {
        const VkDeviceSize bytes = static_cast<VkDeviceSize>(verts.size()) * sizeof(float);
        if (createHostBuffer(bytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, s_water.vertexBuffer))
        {
            if (s_water.vertexBuffer.mapped)
                std::memcpy(s_water.vertexBuffer.mapped, verts.data(), static_cast<size_t>(bytes));
            s_water.vertexCount = static_cast<uint32_t>(verts.size() / 3u);
        }
    }
    if (!foamVerts.empty())
    {
        const VkDeviceSize bytes = static_cast<VkDeviceSize>(foamVerts.size()) * sizeof(float);
        if (createHostBuffer(bytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, s_water.foamVertexBuffer))
        {
            if (s_water.foamVertexBuffer.mapped)
                std::memcpy(s_water.foamVertexBuffer.mapped, foamVerts.data(), static_cast<size_t>(bytes));
            s_water.foamVertexCount = static_cast<uint32_t>(foamVerts.size() / 3u);
        }
    }

    if (allYCount > 0u)
    {
        float dominantY = static_cast<float>(seaYCount > 0u ? (seaYSum / static_cast<double>(seaYCount)) : (allYSum / static_cast<double>(allYCount)));
        if (totalFlatArea > 0.0 && !levelHist.empty()) // FEAT-WATER4c
        {
            struct LevelBin { double area; float y; };
            std::vector<LevelBin> bins;
            bins.reserve(levelHist.size());
            for (const auto &kv : levelHist)
            {
                if (kv.second.first > 0.0)
                    bins.push_back(LevelBin{kv.second.first, static_cast<float>(kv.second.second / kv.second.first)});
            }
            std::sort(bins.begin(), bins.end(), [](const LevelBin &a, const LevelBin &b) { return a.area > b.area; });
            if (!bins.empty())
            {
                dominantY = bins[0].y;
                std::string histStr;
                const size_t nShow = std::min<size_t>(bins.size(), 8u);
                for (size_t bi = 0; bi < nShow; ++bi)
                {
                    const double pct = 100.0 * bins[bi].area / totalFlatArea;
                    if (bi > 0u && pct < 0.1) break;
                    char buf[48];
                    std::snprintf(buf, sizeof(buf), "%sy=%.1f(%.1f%%)", (bi > 0u) ? " " : "", bins[bi].y, pct);
                    histStr += buf;
                }
                ps2xSafeLog("[water] levels %s\n", histStr.c_str());
            }
        }
        const float maxWaterY = (maxFlatY > -1e20f) ? maxFlatY : dominantY;
        s_water.baseWaterY = dominantY;
        s_water.seabedMinX = minX - 20.0f;
        s_water.seabedMinZ = minZ - 20.0f;
        s_water.seabedSpanX = std::max(maxX - minX + 40.0f, 10.0f);
        s_water.seabedSpanZ = std::max(maxZ - minZ + 40.0f, 10.0f);
        s_water.hasWaterBounds = true;

        const uint64_t gen = s_waterBuildGen.fetch_add(1u) + 1u; // FEAT-WATER3f
        if (s_waterBuildThread.joinable())
            s_waterBuildThread.join();
        {
            std::lock_guard<std::mutex> lk(s_waterBuildMtx);
            s_waterCompletedBuild = WaterPendingMapBuild{};
        }

        const float baseY = s_water.baseWaterY;
        const std::string stageName = ps2xEnhanceStageName(); // FEAT-T102
        const uint64_t readySeq = ps2xReadyStageSeq(); // PROBE-T100
        const uint64_t buildScnGen = scnGen; // FEAT-T108
        if (ps2xReadyLogEnabled() && readySeq != 0)
        {
            static uint64_t s_readyWaterStartSeq = 0;
            if (readySeq != s_readyWaterStartSeq)
            {
                s_readyWaterStartSeq = readySeq;
                ps2xReadyLog(nullptr, "ready", "item=water_build_start gen=%llu",
                             static_cast<unsigned long long>(gen));
            }
        }
        s_waterBuildThread = std::thread([scn, stageName, baseY, maxWaterY, minX, minZ, maxX, maxZ, foamMinX, foamMinZ, foamMaxX, foamMaxZ, hasFoamBounds, gen, readySeq, buildScnGen]() {
            const auto t0 = std::chrono::steady_clock::now();
            constexpr uint32_t kN = RdWaterVkState::kSeabedSize;
            const bool useCache = []() {
                const char *e = std::getenv("PS2X_ENH_CACHE");
                return !(e && std::strcmp(e, "0") == 0);
            }();

            WaterCacheKey128 cacheKey{};
            std::filesystem::path cachePath;
            if (useCache)
            {
                constexpr uint32_t kWaterCacheVersion = 2u;
                cacheKey.feedVal(kWaterCacheVersion);
                cacheKey.feedVal(kN);
                cacheKey.feedStr(stageName);
                cacheKey.feedVal(baseY);
                cacheKey.feedVal(maxWaterY);
                cacheKey.feedVal(minX);
                cacheKey.feedVal(minZ);
                cacheKey.feedVal(maxX);
                cacheKey.feedVal(maxZ);
                cacheKey.feedVal(foamMinX);
                cacheKey.feedVal(foamMinZ);
                cacheKey.feedVal(foamMaxX);
                cacheKey.feedVal(foamMaxZ);
                const uint8_t hfb = hasFoamBounds ? 1u : 0u;
                cacheKey.feedVal(hfb);
                cacheKey.feedVal(scn->layoutHash);
                cacheKey.feedVal(scn->matrixHash);
                const uint64_t nw = scn->water.size();
                cacheKey.feedVal(nw);
                for (const RdWaterPiece &wp : scn->water)
                {
                    const uint8_t isF = wp.isFoam ? 1u : 0u;
                    cacheKey.feedVal(isF);
                    const uint64_t np = wp.piece.positions.size();
                    cacheKey.feedVal(np);
                    if (np > 0u) cacheKey.feedBytes(wp.piece.positions.data(), np * sizeof(float));
                    const uint64_t ni = wp.piece.indices.size();
                    cacheKey.feedVal(ni);
                    if (ni > 0u) cacheKey.feedBytes(wp.piece.indices.data(), ni * sizeof(uint32_t));
                }
                const uint64_t npcs = scn->pieces.size();
                cacheKey.feedVal(npcs);
                for (const RdSceneryPiece &pc : scn->pieces)
                {
                    const uint8_t nsc = pc.noShadowCast ? 1u : 0u;
                    cacheKey.feedVal(nsc);
                    if (pc.noShadowCast) continue;
                    const uint64_t np = pc.positions.size();
                    cacheKey.feedVal(np);
                    if (np > 0u) cacheKey.feedBytes(pc.positions.data(), np * sizeof(float));
                    const uint64_t ni = pc.indices.size();
                    cacheKey.feedVal(ni);
                    if (ni > 0u) cacheKey.feedBytes(pc.indices.data(), ni * sizeof(uint32_t));
                }

                if (s_waterBuildGen.load() != gen)
                    return;

                char fname[64];
                std::snprintf(fname, sizeof(fname), "water_%016llx%016llx.bin",
                              static_cast<unsigned long long>(cacheKey.lo),
                              static_cast<unsigned long long>(cacheKey.hi));
                cachePath = std::filesystem::path("cache") / "enh" / fname;

                const size_t gridCount = static_cast<size_t>(kN) * kN;
                const uint64_t gridBytes = static_cast<uint64_t>(gridCount) * sizeof(float);
                bool hitOk = false;
                float hitMinX = 0.0f, hitMinZ = 0.0f, hitSpanX = 0.0f, hitSpanZ = 0.0f;
                std::vector<float> hitWh, hitSb, hitDist, hitTravel;
                {
                    std::ifstream ifs(cachePath, std::ios::binary | std::ios::ate);
                    if (ifs.is_open())
                    {
                        const std::streamoff fileSize = ifs.tellg();
                        const uint64_t expectedSize = sizeof(WaterCacheHeader) + 4ull * gridBytes;
                        if (fileSize == static_cast<std::streamoff>(expectedSize))
                        {
                            ifs.seekg(0, std::ios::beg);
                            WaterCacheHeader hdr{};
                            if (ifs.read(reinterpret_cast<char *>(&hdr), sizeof(hdr)) &&
                                hdr.magic == 0x31544157u && hdr.version == 2u &&
                                hdr.keyLo == cacheKey.lo && hdr.keyHi == cacheKey.hi &&
                                hdr.gridSize == kN &&
                                std::isfinite(hdr.mapMinX) && std::isfinite(hdr.mapMinZ) &&
                                std::isfinite(hdr.mapSpanX) && hdr.mapSpanX > 0.0f &&
                                std::isfinite(hdr.mapSpanZ) && hdr.mapSpanZ > 0.0f)
                            {
                                hitWh.resize(gridCount);
                                hitSb.resize(gridCount);
                                hitDist.resize(gridCount);
                                hitTravel.resize(gridCount);
                                const std::streamsize gBytes = static_cast<std::streamsize>(gridBytes);
                                if (ifs.read(reinterpret_cast<char *>(hitWh.data()), gBytes) &&
                                    ifs.read(reinterpret_cast<char *>(hitSb.data()), gBytes) &&
                                    ifs.read(reinterpret_cast<char *>(hitDist.data()), gBytes) &&
                                    ifs.read(reinterpret_cast<char *>(hitTravel.data()), gBytes) &&
                                    waterCacheHashGrids(hitWh, hitSb, hitDist, hitTravel) == hdr.payloadHash)
                                {
                                    hitMinX = hdr.mapMinX;
                                    hitMinZ = hdr.mapMinZ;
                                    hitSpanX = hdr.mapSpanX;
                                    hitSpanZ = hdr.mapSpanZ;
                                    hitOk = true;
                                }
                            }
                        }
                    }
                }
                const double cacheMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                if (s_waterBuildGen.load() != gen)
                    return;
                if (hitOk)
                {
                    ps2xSafeLog("[cache] water hit key=%016llx%016llx size=%ux%u ms=%.1f\n",
                                static_cast<unsigned long long>(cacheKey.lo),
                                static_cast<unsigned long long>(cacheKey.hi),
                                kN, kN, cacheMs);
                    std::lock_guard<std::mutex> lk(s_waterBuildMtx);
                    if (s_waterBuildGen.load() == gen)
                    {
                        s_waterCompletedBuild.gen = gen;
                        s_waterCompletedBuild.scnGen = buildScnGen; // FEAT-T108
                        s_waterCompletedBuild.minX = hitMinX;
                        s_waterCompletedBuild.minZ = hitMinZ;
                        s_waterCompletedBuild.spanX = hitSpanX;
                        s_waterCompletedBuild.spanZ = hitSpanZ;
                        s_waterCompletedBuild.sb = std::move(hitSb);
                        s_waterCompletedBuild.dist = std::move(hitDist);
                        s_waterCompletedBuild.wh = std::move(hitWh);
                        s_waterCompletedBuild.travel = std::move(hitTravel);
                        s_waterCompletedBuild.ready = true;
                        if (ps2xReadyLogEnabled() && readySeq != 0) // PROBE-T100
                        {
                            static uint64_t s_readyWaterDoneSeq = 0;
                            if (readySeq != s_readyWaterDoneSeq)
                            {
                                s_readyWaterDoneSeq = readySeq;
                                ps2xReadyLog(nullptr, "ready", "item=water_build_done gen=%llu ms=%.1f",
                                             static_cast<unsigned long long>(gen), cacheMs);
                            }
                        }
                    }
                    return;
                }
                ps2xSafeLog("[cache] water miss key=%016llx%016llx ms=%.1f\n",
                            static_cast<unsigned long long>(cacheKey.lo),
                            static_cast<unsigned long long>(cacheKey.hi),
                            cacheMs);
            }
            const float initMinX = minX - 20.0f, initMinZ = minZ - 20.0f;
            const float initMaxX = maxX + 20.0f, initMaxZ = maxZ + 20.0f;
            std::vector<float> whInit;
            waterBuildSurfaceHeightCpu(*scn, baseY, initMinX, initMinZ, initMaxX, initMaxZ, whInit);
            if (s_waterBuildGen.load() != gen)
                return;

            std::vector<WaterCoastSeg> segs;
            float sMinX = 1e30f, sMinZ = 1e30f, sMaxX = -1e30f, sMaxZ = -1e30f;

            for (const RdSceneryPiece &pc : scn->pieces)
            {
                if (pc.noShadowCast) continue; // FEAT-WATER4b: skip foam strips / non-shadow-casters
                const size_t nv = pc.positions.size() / 3u;
                for (size_t ii = 0; ii + 2u < pc.indices.size(); ii += 3u)
                {
                    if (s_waterBuildGen.load() != gen)
                        return;
                    const uint32_t idx[3] = {pc.indices[ii + 0u], pc.indices[ii + 1u], pc.indices[ii + 2u]};
                    if (idx[0] >= nv || idx[1] >= nv || idx[2] >= nv) continue;
                    const float wy0 = sampleWaterHeightGrid(whInit, initMinX, initMinZ, initMaxX, initMaxZ, baseY,
                                                            pc.positions[idx[0] * 3u + 0u], pc.positions[idx[0] * 3u + 2u]);
                    const float wy1 = sampleWaterHeightGrid(whInit, initMinX, initMinZ, initMaxX, initMaxZ, baseY,
                                                            pc.positions[idx[1] * 3u + 0u], pc.positions[idx[1] * 3u + 2u]);
                    const float wy2 = sampleWaterHeightGrid(whInit, initMinX, initMinZ, initMaxX, initMaxZ, baseY,
                                                            pc.positions[idx[2] * 3u + 0u], pc.positions[idx[2] * 3u + 2u]);
                    const float d[3] = {
                        pc.positions[idx[0] * 3u + 1u] - wy0,
                        pc.positions[idx[1] * 3u + 1u] - wy1,
                        pc.positions[idx[2] * 3u + 1u] - wy2};
                    if ((d[0] > 0.0f && d[1] > 0.0f && d[2] > 0.0f) ||
                        (d[0] < 0.0f && d[1] < 0.0f && d[2] < 0.0f))
                        continue;

                    float hx[3]{}, hz[3]{};
                    int hits = 0;
                    for (int e = 0; e < 3; ++e)
                    {
                        const int a = e;
                        const int b = (e + 1) % 3;
                        if ((d[a] <= 0.0f && d[b] > 0.0f) || (d[a] > 0.0f && d[b] <= 0.0f) ||
                            (d[a] == 0.0f && d[b] == 0.0f))
                        {
                            const float denom = d[a] - d[b];
                            const float t = (std::fabs(denom) > 1e-6f) ? std::clamp(d[a] / denom, 0.0f, 1.0f) : 0.0f;
                            hx[hits] = pc.positions[idx[a] * 3u + 0u] +
                                       (pc.positions[idx[b] * 3u + 0u] - pc.positions[idx[a] * 3u + 0u]) * t;
                            hz[hits] = pc.positions[idx[a] * 3u + 2u] +
                                       (pc.positions[idx[b] * 3u + 2u] - pc.positions[idx[a] * 3u + 2u]) * t;
                            ++hits;
                            if (d[a] == 0.0f && d[b] == 0.0f && hits < 3)
                            {
                                hx[hits] = pc.positions[idx[b] * 3u + 0u];
                                hz[hits] = pc.positions[idx[b] * 3u + 2u];
                                ++hits;
                            }
                        }
                    }
                    if (hits >= 2)
                    {
                        const float mx = 0.5f * (hx[0] + hx[1]);
                        const float mz = 0.5f * (hz[0] + hz[1]);
                        if (mx >= minX && mx <= maxX && mz >= minZ && mz <= maxZ)
                        {
                            segs.push_back(WaterCoastSeg{hx[0], hz[0], hx[1], hz[1]});
                            sMinX = std::min({sMinX, hx[0], hx[1]});
                            sMaxX = std::max({sMaxX, hx[0], hx[1]});
                            sMinZ = std::min({sMinZ, hz[0], hz[1]});
                            sMaxZ = std::max({sMaxZ, hz[0], hz[1]});
                        }
                    }
                }
            }

            float mapMinX = minX - 20.0f, mapMinZ = minZ - 20.0f;
            float mapMaxX = maxX + 20.0f, mapMaxZ = maxZ + 20.0f;
            if (!segs.empty())
            {
                mapMinX = sMinX - 250.0f;
                mapMinZ = sMinZ - 250.0f;
                mapMaxX = sMaxX + 250.0f;
                mapMaxZ = sMaxZ + 250.0f;
                if (hasFoamBounds)
                {
                    const float cMinX = foamMinX - 600.0f, cMaxX = foamMaxX + 600.0f;
                    const float cMinZ = foamMinZ - 600.0f, cMaxZ = foamMaxZ + 600.0f;
                    if ((mapMaxX - mapMinX) > 2.0f * (cMaxX - cMinX))
                    {
                        mapMinX = std::max(mapMinX, cMinX);
                        mapMaxX = std::min(mapMaxX, cMaxX);
                    }
                    if ((mapMaxZ - mapMinZ) > 2.0f * (cMaxZ - cMinZ))
                    {
                        mapMinZ = std::max(mapMinZ, cMinZ);
                        mapMaxZ = std::min(mapMaxZ, cMaxZ);
                    }
                }
            }
            const float mapSpanX = std::max(mapMaxX - mapMinX, 10.0f);
            const float mapSpanZ = std::max(mapMaxZ - mapMinZ, 10.0f);
            mapMaxX = mapMinX + mapSpanX;
            mapMaxZ = mapMinZ + mapSpanZ;

            std::vector<float> wh, sb, dist, travel; // FEAT-T30
            waterBuildSurfaceHeightCpu(*scn, baseY, mapMinX, mapMinZ, mapMaxX, mapMaxZ, wh);
            if (s_waterBuildGen.load() != gen)
                return;
            waterBuildSeabedCpu(*scn, wh, baseY, maxWaterY, mapMinX, mapMinZ, mapMaxX, mapMaxZ, sb);
            if (s_waterBuildGen.load() != gen)
                return;
            waterBuildShoreDistCpu(segs, mapMinX, mapMinZ, mapMaxX, mapMaxZ, dist);
            if (s_waterBuildGen.load() != gen)
                return;
            waterBuildCoastTravelCpu(sb, wh, dist, travel); // FEAT-T30
            if (s_waterBuildGen.load() != gen)
                return;

            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            ps2xSafeLog("[water] map bounds=(%.1f,%.1f)-(%.1f,%.1f) texel=(%.2f,%.2f) build=%.1fms\n",
                        mapMinX, mapMinZ, mapMaxX, mapMaxZ,
                        mapSpanX / static_cast<float>(RdWaterVkState::kSeabedSize),
                        mapSpanZ / static_cast<float>(RdWaterVkState::kSeabedSize), ms);

            if (useCache && s_waterBuildGen.load() == gen) // FEAT-T102
            {
                const auto tw0 = std::chrono::steady_clock::now();
                std::error_code ec;
                std::filesystem::create_directories(cachePath.parent_path(), ec);
                if (!ec)
                {
                    std::filesystem::path tmpPath = cachePath;
                    tmpPath += ".tmp." + std::to_string(gen);
                    WaterCacheHeader hdr{};
                    hdr.keyLo = cacheKey.lo;
                    hdr.keyHi = cacheKey.hi;
                    hdr.gridSize = kN;
                    hdr.mapMinX = mapMinX;
                    hdr.mapMinZ = mapMinZ;
                    hdr.mapSpanX = mapSpanX;
                    hdr.mapSpanZ = mapSpanZ;
                    hdr.payloadHash = waterCacheHashGrids(wh, sb, dist, travel);
                    const std::streamsize gBytes = static_cast<std::streamsize>(static_cast<size_t>(kN) * kN * sizeof(float));
                    bool writeOk = false;
                    {
                        std::ofstream ofs(tmpPath, std::ios::binary | std::ios::trunc);
                        if (ofs.is_open())
                        {
                            ofs.write(reinterpret_cast<const char *>(&hdr), sizeof(hdr));
                            ofs.write(reinterpret_cast<const char *>(wh.data()), gBytes);
                            ofs.write(reinterpret_cast<const char *>(sb.data()), gBytes);
                            ofs.write(reinterpret_cast<const char *>(dist.data()), gBytes);
                            ofs.write(reinterpret_cast<const char *>(travel.data()), gBytes);
                            ofs.flush();
                            writeOk = ofs.good();
                        }
                    }
                    if (writeOk)
                    {
                        std::filesystem::rename(tmpPath, cachePath, ec);
                        if (!ec)
                        {
                            const double wMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tw0).count();
                            ps2xSafeLog("[cache] water write key=%016llx%016llx bytes=%llu ms=%.1f\n",
                                        static_cast<unsigned long long>(cacheKey.lo),
                                        static_cast<unsigned long long>(cacheKey.hi),
                                        static_cast<unsigned long long>(sizeof(hdr) + 4ull * static_cast<uint64_t>(gBytes)),
                                        wMs);
                        }
                        else
                        {
                            std::filesystem::remove(tmpPath, ec);
                        }
                    }
                    else
                    {
                        std::filesystem::remove(tmpPath, ec);
                    }
                }
            }

            std::lock_guard<std::mutex> lk(s_waterBuildMtx);
            if (s_waterBuildGen.load() == gen)
            {
                s_waterCompletedBuild.gen = gen;
                s_waterCompletedBuild.scnGen = buildScnGen; // FEAT-T108
                s_waterCompletedBuild.minX = mapMinX;
                s_waterCompletedBuild.minZ = mapMinZ;
                s_waterCompletedBuild.spanX = mapSpanX;
                s_waterCompletedBuild.spanZ = mapSpanZ;
                s_waterCompletedBuild.sb = std::move(sb);
                s_waterCompletedBuild.dist = std::move(dist);
                s_waterCompletedBuild.wh = std::move(wh);
                s_waterCompletedBuild.travel = std::move(travel);
                s_waterCompletedBuild.ready = true;
                if (ps2xReadyLogEnabled() && readySeq != 0) // PROBE-T100
                {
                    static uint64_t s_readyWaterDoneSeq = 0;
                    if (readySeq != s_readyWaterDoneSeq)
                    {
                        s_readyWaterDoneSeq = readySeq;
                        ps2xReadyLog(nullptr, "ready", "item=water_build_done gen=%llu ms=%.1f",
                                     static_cast<unsigned long long>(gen), ms);
                    }
                }
            }
        });
    }
}

bool waterEnsureDebugPipeline(bool useMsaa)
{
    if (s_water.ready && s_water.pipeline != VK_NULL_HANDLE && s_water.pipelineMsaa == useMsaa)
        return true;

    if (s_water.pipeline != VK_NULL_HANDLE)
    {
        vkDestroyPipeline(s_vk.device, s_water.pipeline, nullptr);
        s_water.pipeline = VK_NULL_HANDLE;
    }

    if (s_water.setLayout == VK_NULL_HANDLE)
    {
        const VkDescriptorSetLayoutBinding bindings[2] = {
            {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
        VkDescriptorSetLayoutCreateInfo dslci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        dslci.bindingCount = 2;
        dslci.pBindings = bindings;
        if (vkCreateDescriptorSetLayout(s_vk.device, &dslci, nullptr, &s_water.setLayout) != VK_SUCCESS)
            return false;
    }
    if (s_water.pipeLayout == VK_NULL_HANDLE)
    {
        VkPipelineLayoutCreateInfo plci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        plci.setLayoutCount = 1;
        plci.pSetLayouts = &s_water.setLayout;
        if (vkCreatePipelineLayout(s_vk.device, &plci, nullptr, &s_water.pipeLayout) != VK_SUCCESS)
            return false;
    }
    if (s_water.descPool == VK_NULL_HANDLE)
    {
        const VkDescriptorPoolSize sizes[2] = {
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, s_vk.framesInFlight},
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, s_vk.framesInFlight}};
        VkDescriptorPoolCreateInfo dpci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        dpci.maxSets = s_vk.framesInFlight;
        dpci.poolSizeCount = 2;
        dpci.pPoolSizes = sizes;
        if (vkCreateDescriptorPool(s_vk.device, &dpci, nullptr, &s_water.descPool) != VK_SUCCESS)
            return false;
    }
    if (s_water.sets.empty())
    {
        s_water.ubos.assign(s_vk.framesInFlight, BufferCopy{});
        s_water.sets.assign(s_vk.framesInFlight, VK_NULL_HANDLE);
        for (uint32_t f = 0; f < s_vk.framesInFlight; ++f)
        {
            if (!createHostBuffer(sizeof(WaterUniforms), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, s_water.ubos[f]))
                return false;
            VkDescriptorSetAllocateInfo dsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            dsai.descriptorPool = s_water.descPool;
            dsai.descriptorSetCount = 1;
            dsai.pSetLayouts = &s_water.setLayout;
            if (vkAllocateDescriptorSets(s_vk.device, &dsai, &s_water.sets[f]) != VK_SUCCESS)
                return false;
        }
    }

    const std::filesystem::path shaderDir = getExeDir() / "shaders";
    const VkShaderModule vert = createShaderModuleFromFile(shaderDir / "water.vert.spv");
    const VkShaderModule frag = createShaderModuleFromFile(shaderDir / (useMsaa ? "water_ms.frag.spv" : "water.frag.spv"));
    bool ok = (vert != VK_NULL_HANDLE && frag != VK_NULL_HANDLE);
    if (ok)
    {
        VkPipelineShaderStageCreateInfo stages[2]{};
        stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        stages[0].module = vert;
        stages[0].pName = "main";
        stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = frag;
        stages[1].pName = "main";

        const VkVertexInputBindingDescription bind{0, sizeof(float) * 3u, VK_VERTEX_INPUT_RATE_VERTEX};
        const VkVertexInputAttributeDescription attr{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0u};
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vi.vertexBindingDescriptionCount = 1;
        vi.pVertexBindingDescriptions = &bind;
        vi.vertexAttributeDescriptionCount = 1;
        vi.pVertexAttributeDescriptions = &attr;

        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount = 1;
        vp.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL;
        rs.cullMode = VK_CULL_MODE_NONE;
        rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        rs.lineWidth = 1.0f;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = useMsaa ? s_vk.msaaSamples : VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        ds.depthTestEnable = VK_FALSE;
        ds.depthWriteEnable = VK_FALSE;

        VkPipelineColorBlendAttachmentState cbAtt{};
        cbAtt.blendEnable = VK_TRUE;
        cbAtt.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        cbAtt.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        cbAtt.colorBlendOp = VK_BLEND_OP_ADD;
        cbAtt.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        cbAtt.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        cbAtt.alphaBlendOp = VK_BLEND_OP_ADD;
        cbAtt.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                               VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount = 1;
        cb.pAttachments = &cbAtt;

        const VkDynamicState dynStates[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, nullptr, 0, 2, dynStates};
        const VkFormat colorFmt = VK_FORMAT_R8G8B8A8_UNORM;
        VkPipelineRenderingCreateInfo rend{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, nullptr, 0, 1, &colorFmt,
                                           VK_FORMAT_UNDEFINED, VK_FORMAT_UNDEFINED};
        VkGraphicsPipelineCreateInfo gpci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &rend};
        gpci.stageCount = 2;
        gpci.pStages = stages;
        gpci.pVertexInputState = &vi;
        gpci.pInputAssemblyState = &ia;
        gpci.pViewportState = &vp;
        gpci.pRasterizationState = &rs;
        gpci.pMultisampleState = &ms;
        gpci.pDepthStencilState = &ds;
        gpci.pColorBlendState = &cb;
        gpci.pDynamicState = &dyn;
        gpci.layout = s_water.pipeLayout;
        ok = (vkCreateGraphicsPipelines(s_vk.device, VK_NULL_HANDLE, 1, &gpci, nullptr, &s_water.pipeline) == VK_SUCCESS);
    }
    if (vert != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, vert, nullptr);
    if (frag != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, frag, nullptr);
    if (ok)
    {
        s_water.pipelineMsaa = useMsaa;
        s_water.ready = true;
    }
    return ok;
}

void oceanStopWorker(); // FEAT-T25
void obstStopWorker(); // FEAT-T30

void waterDestroySurfacePass()
{
    if (s_water.dcopyPipeline != VK_NULL_HANDLE) vkDestroyPipeline(s_vk.device, s_water.dcopyPipeline, nullptr);
    if (s_water.foamPipeline != VK_NULL_HANDLE) vkDestroyPipeline(s_vk.device, s_water.foamPipeline, nullptr);
    if (s_water.surfPipeline != VK_NULL_HANDLE) vkDestroyPipeline(s_vk.device, s_water.surfPipeline, nullptr);
    if (s_water.dcopyPipeLayout != VK_NULL_HANDLE) vkDestroyPipelineLayout(s_vk.device, s_water.dcopyPipeLayout, nullptr);
    if (s_water.foamPipeLayout != VK_NULL_HANDLE) vkDestroyPipelineLayout(s_vk.device, s_water.foamPipeLayout, nullptr);
    if (s_water.surfPipeLayout != VK_NULL_HANDLE) vkDestroyPipelineLayout(s_vk.device, s_water.surfPipeLayout, nullptr);
    if (s_water.surfDescPool != VK_NULL_HANDLE) vkDestroyDescriptorPool(s_vk.device, s_water.surfDescPool, nullptr);
    if (s_water.dcopySetLayout != VK_NULL_HANDLE) vkDestroyDescriptorSetLayout(s_vk.device, s_water.dcopySetLayout, nullptr);
    if (s_water.foamSetLayout != VK_NULL_HANDLE) vkDestroyDescriptorSetLayout(s_vk.device, s_water.foamSetLayout, nullptr);
    if (s_water.surfSetLayout != VK_NULL_HANDLE) vkDestroyDescriptorSetLayout(s_vk.device, s_water.surfSetLayout, nullptr);
    for (BufferCopy &b : s_water.surfUbos)
        enhDestroyBuffer(b);
    s_water.surfUbos.clear();
    for (int q = 0; q < 3; ++q) // FEAT-T34 FEAT-T46
    {
        enhDestroyBuffer(s_water.clipVbo[q]);
        enhDestroyBuffer(s_water.clipIbo[q]);
        s_water.clipIndexCount[q] = 0u;
    }
    s_water.dcopySets.clear();
    s_water.foamSets.clear();
    s_water.surfSets.clear();
    s_water.dcopyPipeline = VK_NULL_HANDLE;
    s_water.foamPipeline = VK_NULL_HANDLE;
    s_water.surfPipeline = VK_NULL_HANDLE;
    s_water.dcopyPipeLayout = VK_NULL_HANDLE;
    s_water.foamPipeLayout = VK_NULL_HANDLE;
    s_water.surfPipeLayout = VK_NULL_HANDLE;
    s_water.surfDescPool = VK_NULL_HANDLE;
    s_water.dcopySetLayout = VK_NULL_HANDLE;
    s_water.foamSetLayout = VK_NULL_HANDLE;
    s_water.surfSetLayout = VK_NULL_HANDLE;

    auto destroyImg = [&](VkImage &img, VkDeviceMemory &mem, VkImageView &view) {
        if (view != VK_NULL_HANDLE) vkDestroyImageView(s_vk.device, view, nullptr);
        if (img != VK_NULL_HANDLE) vkDestroyImage(s_vk.device, img, nullptr);
        if (mem != VK_NULL_HANDLE) vkFreeMemory(s_vk.device, mem, nullptr);
        view = VK_NULL_HANDLE; img = VK_NULL_HANDLE; mem = VK_NULL_HANDLE;
    };
    destroyImg(s_water.sceneDepthImg, s_water.sceneDepthMem, s_water.sceneDepthView);
    destroyImg(s_water.foamMaskImg, s_water.foamMaskMem, s_water.foamMaskView);
    destroyImg(s_water.waterDepthImg, s_water.waterDepthMem, s_water.waterDepthView); // FEAT-T38
    s_water.waterDepthLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    destroyImg(s_water.seeThroughImg, s_water.seeThroughMem, s_water.seeThroughView); // FEAT-T60
    s_water.seeThroughLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    destroyImg(s_water.seeThroughDepthImg, s_water.seeThroughDepthMem, s_water.seeThroughDepthView); // FEAT-T60
    s_water.seeThroughDepthLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (s_water.ripplePipeline != VK_NULL_HANDLE) vkDestroyPipeline(s_vk.device, s_water.ripplePipeline, nullptr); // FEAT-T6
    if (s_water.ripplePipeLayout != VK_NULL_HANDLE) vkDestroyPipelineLayout(s_vk.device, s_water.ripplePipeLayout, nullptr);
    if (s_water.rippleDescPool != VK_NULL_HANDLE) vkDestroyDescriptorPool(s_vk.device, s_water.rippleDescPool, nullptr);
    if (s_water.rippleSetLayout != VK_NULL_HANDLE) vkDestroyDescriptorSetLayout(s_vk.device, s_water.rippleSetLayout, nullptr);
    s_water.ripplePipeline = VK_NULL_HANDLE;
    s_water.ripplePipeLayout = VK_NULL_HANDLE;
    s_water.rippleDescPool = VK_NULL_HANDLE;
    s_water.rippleSetLayout = VK_NULL_HANDLE;
    s_water.rippleSets.clear();
    for (int ri = 0; ri < 2; ++ri)
    {
        destroyImg(s_water.rippleImg[ri], s_water.rippleMem[ri], s_water.rippleView[ri]);
        s_water.rippleInit[ri] = false;
    }
    s_water.rippleWriteIdx = 0u;
    s_water.hasPrevChar = false;
    s_water.hasRippleOrigin = false;
    for (BufferCopy &b : s_water.rippleActorUbos) // FEAT-T66
        enhDestroyBuffer(b);
    s_water.rippleActorUbos.clear();
    s_water.trackedActors.clear();
    s_water.hasPrevActors = false;
    s_water.hasLastActorLogTp = false;
    enhDestroyBuffer(s_water.arrivalStaging); // FEAT-T43
    destroyImg(s_water.arrivalImg, s_water.arrivalMem, s_water.arrivalView);
    s_water.arrivalInit = false;
    enhDestroyBuffer(s_water.reflectStaging); // FEAT-T44
    destroyImg(s_water.reflectImg, s_water.reflectMem, s_water.reflectView);
    s_water.reflectInit = false;
    if (s_water.foamSimPipeline != VK_NULL_HANDLE) vkDestroyPipeline(s_vk.device, s_water.foamSimPipeline, nullptr); // FEAT-T49
    if (s_water.foamSimPipeLayout != VK_NULL_HANDLE) vkDestroyPipelineLayout(s_vk.device, s_water.foamSimPipeLayout, nullptr);
    if (s_water.foamSimDescPool != VK_NULL_HANDLE) vkDestroyDescriptorPool(s_vk.device, s_water.foamSimDescPool, nullptr);
    if (s_water.foamSimSetLayout != VK_NULL_HANDLE) vkDestroyDescriptorSetLayout(s_vk.device, s_water.foamSimSetLayout, nullptr);
    s_water.foamSimPipeline = VK_NULL_HANDLE;
    s_water.foamSimPipeLayout = VK_NULL_HANDLE;
    s_water.foamSimDescPool = VK_NULL_HANDLE;
    s_water.foamSimSetLayout = VK_NULL_HANDLE;
    s_water.foamSimSets.clear();
    for (int fi = 0; fi < 2; ++fi)
    {
        destroyImg(s_water.foamSimImg[fi], s_water.foamSimMem[fi], s_water.foamSimView[fi]);
        s_water.foamSimInit[fi] = false;
    }
    s_water.foamSimWriteIdx = 0u;
    s_water.foamSimActiveIdx = 0u;
    s_water.hasPrevFoamSimTp = false;
    enhDestroyBuffer(s_water.foamReadStaging); // FEAT-T52
    destroyImg(s_water.foamReadImg, s_water.foamReadMem, s_water.foamReadView);
    s_water.foamReadInit = false;
    s_water.foamReadPending = false;
    s_water.foamReadWaitFrames = 0u;
    s_water.foamAutoGain = 1.0f;
    s_water.hasLastFoamReadTp = false;
    s_water.nearShoreMask128.clear();
    if (s_water.splashPipeline != VK_NULL_HANDLE) vkDestroyPipeline(s_vk.device, s_water.splashPipeline, nullptr); // FEAT-T19
    if (s_water.splashPipeLayout != VK_NULL_HANDLE) vkDestroyPipelineLayout(s_vk.device, s_water.splashPipeLayout, nullptr);
    if (s_water.splashDescPool != VK_NULL_HANDLE) vkDestroyDescriptorPool(s_vk.device, s_water.splashDescPool, nullptr);
    if (s_water.splashSetLayout != VK_NULL_HANDLE) vkDestroyDescriptorSetLayout(s_vk.device, s_water.splashSetLayout, nullptr);
    for (BufferCopy &sb : s_water.splashBufs)
        enhDestroyBuffer(sb);
    s_water.splashBufs.clear();
    s_water.splashSets.clear();
    s_water.splashPool.clear();
    s_water.splashPipeline = VK_NULL_HANDLE;
    s_water.splashPipeLayout = VK_NULL_HANDLE;
    s_water.splashDescPool = VK_NULL_HANDLE;
    s_water.splashSetLayout = VK_NULL_HANDLE;
    if (s_water.oceanSampler != VK_NULL_HANDLE) vkDestroySampler(s_vk.device, s_water.oceanSampler, nullptr); // FEAT-T21
    s_water.oceanSampler = VK_NULL_HANDLE;
    for (uint32_t ci = 0; ci < RdWaterVkState::kOceanCascades; ++ci)
    {
        enhDestroyBuffer(s_water.oceanStaging[ci]);
        destroyImg(s_water.oceanImg[ci], s_water.oceanMem[ci], s_water.oceanView[ci]);
        s_water.oceanInit[ci] = false;
    }
    if (s_water.obstSampler != VK_NULL_HANDLE) vkDestroySampler(s_vk.device, s_water.obstSampler, nullptr); // FEAT-T30
    s_water.obstSampler = VK_NULL_HANDLE;
    enhDestroyBuffer(s_water.obstStaging);
    destroyImg(s_water.obstImg, s_water.obstMem, s_water.obstView);
    s_water.obstInit = false;
    s_water.sceneDepthLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    s_water.foamMaskLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    s_water.surfReady = false;
    oceanStopWorker(); // FEAT-T21
    obstStopWorker(); // FEAT-T30
}

// FEAT-T21 FEAT-T25: CPU Tessendorf FFT ocean (3 cascades of N=128, background thread)
constexpr uint32_t kFftN = 128u;
constexpr uint32_t kFftLog2 = 7u;
constexpr uint32_t kFftCas = 3u;
constexpr float kFftPatches[kFftCas] = {400.0f, 1700.0f, 7000.0f};

struct FftCpx { float r = 0.0f, i = 0.0f; };

uint16_t floatToHalfBits(float f)
{
    if (!std::isfinite(f)) // FEAT-T27
        return 0u;
    uint32_t x = 0u;
    std::memcpy(&x, &f, 4u);
    const uint32_t sign = (x >> 16u) & 0x8000u;
    int32_t exp = static_cast<int32_t>((x >> 23u) & 0xFFu) - 127 + 15;
    uint32_t mant = x & 0x007FFFFFu;
    if (exp <= 0)
    {
        if (exp < -10) return static_cast<uint16_t>(sign);
        mant |= 0x00800000u;
        return static_cast<uint16_t>(sign | (mant >> (14 - exp)));
    }
    if (exp >= 31) return static_cast<uint16_t>(sign | 0x7BFFu);
    return static_cast<uint16_t>(sign | (static_cast<uint32_t>(exp) << 10u) | (mant >> 13u));
}

float halfBitsToFloat(uint16_t h) // FEAT-T52
{
    const uint32_t sign = static_cast<uint32_t>(h & 0x8000u) << 16u;
    const uint32_t exp = (h >> 10u) & 0x1Fu;
    const uint32_t mant = h & 0x03FFu;
    uint32_t fBits = 0u;
    if (exp == 0u)
    {
        if (mant == 0u) fBits = sign;
        else
        {
            uint32_t m = mant;
            int32_t e = -14;
            while ((m & 0x0400u) == 0u) { m <<= 1u; --e; }
            fBits = sign | (static_cast<uint32_t>(e + 127) << 23u) | ((m & 0x03FFu) << 13u);
        }
    }
    else if (exp == 31u)
        fBits = sign | 0x7F800000u | (mant << 13u);
    else
        fBits = sign | ((exp + 112u) << 23u) | (mant << 13u);
    float out = 0.0f;
    std::memcpy(&out, &fBits, 4u);
    return out;
}

struct OceanFftState
{
    std::mutex mtx;
    std::condition_variable cv;
    std::thread worker;
    bool started = false;
    bool stop = false;
    bool workPending = false;

    float reqTime = 0.0f;
    float reqWind = 6.5f; // FEAT-T27: calm default wind speed
    float reqWindDir = 25.0f;
    float reqSwellSize = 1.0f;
    float reqSpeed = 1.0f;
    float reqWild = 1.0f;

    float builtWind = -1.0f;
    float builtDir = 0.0f;
    float builtSwellSize = -1.0f;
    bool tablesReady = false;
    uint32_t bitRev[kFftN]{};
    FftCpx twiddle[kFftLog2][kFftN / 2u]{};
    std::vector<FftCpx> h0[kFftCas];
    std::vector<FftCpx> h0NegConj[kFftCas];
    std::vector<float> omega[kFftCas];

    std::vector<uint16_t> bufs[2][kFftCas]; // FEAT-T26
    std::mutex bufMtx[2]; // FEAT-T26
    std::atomic<uint32_t> frontIdx{0u}; // FEAT-T26
    std::atomic<uint64_t> readyGen{0u}; // FEAT-T26
    uint64_t uploadedGen = 0u; // FEAT-T26
};
OceanFftState s_oceanFft;

void oceanInitTablesLocked()
{
    if (s_oceanFft.tablesReady) return;
    for (uint32_t i = 0u; i < kFftN; ++i)
    {
        uint32_t v = i, r = 0u;
        for (uint32_t b = 0u; b < kFftLog2; ++b)
        {
            r = (r << 1u) | (v & 1u);
            v >>= 1u;
        }
        s_oceanFft.bitRev[i] = r;
    }
    constexpr float kTwoPi = 6.28318530717958647692f;
    for (uint32_t s = 0u; s < kFftLog2; ++s)
    {
        const uint32_t half = 1u << s;
        const float step = kTwoPi / static_cast<float>(half * 2u);
        for (uint32_t j = 0u; j < half; ++j)
        {
            const float ang = static_cast<float>(j) * step;
            s_oceanFft.twiddle[s][j] = {std::cos(ang), std::sin(ang)};
        }
    }
    s_oceanFft.tablesReady = true;
}

void oceanIfft1D(FftCpx *data, uint32_t stride)
{
    FftCpx tmp[kFftN];
    for (uint32_t i = 0u; i < kFftN; ++i)
        tmp[i] = data[s_oceanFft.bitRev[i] * stride];
    for (uint32_t s = 0u; s < kFftLog2; ++s)
    {
        const uint32_t half = 1u << s;
        const uint32_t full = half * 2u;
        for (uint32_t k = 0u; k < kFftN; k += full)
        {
            for (uint32_t j = 0u; j < half; ++j)
            {
                const FftCpx &w = s_oceanFft.twiddle[s][j];
                const FftCpx &b = tmp[k + j + half];
                const FftCpx t{b.r * w.r - b.i * w.i, b.r * w.i + b.i * w.r};
                const FftCpx a = tmp[k + j];
                tmp[k + j] = {a.r + t.r, a.i + t.i};
                tmp[k + j + half] = {a.r - t.r, a.i - t.i};
            }
        }
    }
    for (uint32_t i = 0u; i < kFftN; ++i)
        data[i * stride] = tmp[i];
}

void oceanIfft2D(std::vector<FftCpx> &grid)
{
    for (uint32_t y = 0u; y < kFftN; ++y)
        oceanIfft1D(&grid[y * kFftN], 1u);
    for (uint32_t x = 0u; x < kFftN; ++x)
        oceanIfft1D(&grid[x], kFftN);
    const float invN2 = 1.0f / static_cast<float>(kFftN * kFftN); // FEAT-T27: 1/N^2 inverse FFT scaling
    for (FftCpx &c : grid)
    {
        c.r *= invN2;
        c.i *= invN2;
    }
}

void oceanBuildSpectrumLocked(float windSpd, float windDeg, float swellScale)
{
    constexpr float kTwoPi = 6.28318530717958647692f;
    constexpr float kUnitsPerMeter = 10.0f; // FEAT-T27: game units per meter for Phillips scale
    constexpr float kG = 9.81f * kUnitsPerMeter;
    constexpr float kPhillipsA = 0.00018f; // FEAT-T27: calm RMS ~0.3-1.5 units, swell up to ~3 units
    const float wRad = windDeg * (kTwoPi / 360.0f);
    const float wx = std::cos(wRad), wz = std::sin(wRad);
    const float V = std::max(windSpd, 1.0f) * kUnitsPerMeter;
    const float L = (V * V) / kG;
    const float smallCut = 0.35f;

    auto hashGauss = [](int32_t ix, int32_t iz, uint32_t cas, float &g0, float &g1) {
        auto h = [&](uint32_t salt) -> float {
            uint32_t s = static_cast<uint32_t>(ix * 73856093 ^ iz * 19349663 ^ static_cast<int32_t>(cas * 83492791u) ^ static_cast<int32_t>(salt));
            s = (s ^ (s >> 13u)) * 1274126177u;
            s ^= (s >> 16u);
            return std::max(static_cast<float>(s & 0x00FFFFFFu) / 16777216.0f, 1e-6f);
        };
        const float u1 = h(0x1357u);
        const float u2 = h(0x2468u);
        const float r = std::sqrt(-2.0f * std::log(u1));
        g0 = r * std::cos(kTwoPi * u2);
        g1 = r * std::sin(kTwoPi * u2);
    };

    for (uint32_t ci = 0u; ci < kFftCas; ++ci)
    {
        const float patch = kFftPatches[ci] * std::max(swellScale, 0.25f);
        const float casWeight = (ci == 0u) ? 0.50f : ((ci == 1u) ? 0.80f : 1.00f);
        const float dkx = kTwoPi / patch;
        const float n2Dk = static_cast<float>(kFftN * kFftN) * dkx;
        s_oceanFft.h0[ci].assign(kFftN * kFftN, FftCpx{});
        s_oceanFft.h0NegConj[ci].assign(kFftN * kFftN, FftCpx{});
        s_oceanFft.omega[ci].assign(kFftN * kFftN, 0.0f);
        for (uint32_t mz = 0u; mz < kFftN; ++mz)
        {
            const int32_t nz = static_cast<int32_t>(mz) - static_cast<int32_t>(kFftN / 2u);
            const float kz = kTwoPi * static_cast<float>(nz) / patch;
            for (uint32_t mx = 0u; mx < kFftN; ++mx)
            {
                const int32_t nx = static_cast<int32_t>(mx) - static_cast<int32_t>(kFftN / 2u);
                const float kx = kTwoPi * static_cast<float>(nx) / patch;
                const float k2 = kx * kx + kz * kz;
                const float k = std::sqrt(k2);
                const size_t idx = static_cast<size_t>(mz) * kFftN + mx;
                s_oceanFft.omega[ci][idx] = std::sqrt(kG * k);
                if (mz == 0u || mx == 0u || k < 1e-5f) continue; // FEAT-T27: skip Nyquist/DC for exact Hermitian symmetry

                const float kDotW = (kx * wx + kz * wz) / k;
                const float kL = k * L;
                const float phillips = kPhillipsA * casWeight * (std::exp(-1.0f / (kL * kL)) / (k2 * k2)) * (kDotW * kDotW) * std::exp(-k2 * smallCut * smallCut);
                const float s = n2Dk * std::sqrt(std::max(phillips, 0.0f) * 0.5f);
                float gr0 = 0.0f, gi0 = 0.0f, gr1 = 0.0f, gi1 = 0.0f;
                hashGauss(nx, nz, ci, gr0, gi0);
                hashGauss(-nx, -nz, ci, gr1, gi1);
                s_oceanFft.h0[ci][idx] = {s * gr0, s * gi0};
                s_oceanFft.h0NegConj[ci][idx] = {s * gr1, -s * gi1};
            }
        }
    }
    s_oceanFft.builtWind = windSpd;
    s_oceanFft.builtDir = windDeg;
    s_oceanFft.builtSwellSize = swellScale;
}

void oceanWorkerLoop()
{
    constexpr float kTwoPi = 6.28318530717958647692f;
    std::vector<FftCpx> packH(kFftN * kFftN);
    std::vector<FftCpx> packSlope(kFftN * kFftN);

    while (true)
    {
        float tSim = 0.0f, wSpd = 12.0f, wDeg = 25.0f, swSize = 1.0f, swSpd = 1.0f, wild = 1.0f;
        {
            std::unique_lock<std::mutex> lk(s_oceanFft.mtx);
            s_oceanFft.cv.wait(lk, []() { return s_oceanFft.stop || s_oceanFft.workPending; });
            if (s_oceanFft.stop) break;
            s_oceanFft.workPending = false;
            tSim = s_oceanFft.reqTime;
            wSpd = s_oceanFft.reqWind;
            wDeg = s_oceanFft.reqWindDir;
            swSize = s_oceanFft.reqSwellSize;
            swSpd = s_oceanFft.reqSpeed;
            wild = s_oceanFft.reqWild;
            oceanInitTablesLocked();
            if (std::fabs(wSpd - s_oceanFft.builtWind) > 0.1f ||
                std::fabs(wDeg - s_oceanFft.builtDir) > 0.5f ||
                std::fabs(swSize - s_oceanFft.builtSwellSize) > 0.02f)
            {
                oceanBuildSpectrumLocked(wSpd, wDeg, swSize);
            }
        }

        const uint32_t backIdx = 1u - s_oceanFft.frontIdx.load(std::memory_order_acquire); // FEAT-T26
        {
            std::lock_guard<std::mutex> blk(s_oceanFft.bufMtx[backIdx]); // FEAT-T26
            for (uint32_t ci = 0u; ci < kFftCas; ++ci)
            {
                if (s_oceanFft.bufs[backIdx][ci].size() != kFftN * kFftN * 4u)
                    s_oceanFft.bufs[backIdx][ci].assign(kFftN * kFftN * 4u, 0u);
                const float patch = kFftPatches[ci] * std::max(swSize, 0.25f);
                for (uint32_t mz = 0u; mz < kFftN; ++mz)
                {
                    const int32_t nz = static_cast<int32_t>(mz) - static_cast<int32_t>(kFftN / 2u);
                    const float kz = kTwoPi * static_cast<float>(nz) / patch;
                    for (uint32_t mx = 0u; mx < kFftN; ++mx)
                    {
                        const int32_t nx = static_cast<int32_t>(mx) - static_cast<int32_t>(kFftN / 2u);
                        const float kx = kTwoPi * static_cast<float>(nx) / patch;
                        const size_t idx = static_cast<size_t>(mz) * kFftN + mx;
                        const float w = s_oceanFft.omega[ci][idx] * swSpd * tSim;
                        const float cw = std::cos(w), sw = std::sin(w);
                        const FftCpx &a = s_oceanFft.h0[ci][idx];
                        const FftCpx &b = s_oceanFft.h0NegConj[ci][idx];
                        const float hr = (a.r * cw - a.i * sw) + (b.r * cw + b.i * sw);
                        const float hi = (a.r * sw + a.i * cw) + (-b.r * sw + b.i * cw);

                        const float k = std::sqrt(kx * kx + kz * kz);
                        const float chopK = (k > 1e-5f) ? k : 0.0f;
                        packH[idx] = {hr - hi * chopK * 0.25f, hi + hr * chopK * 0.25f};
                        packSlope[idx] = {-kx * hi - kz * hr, kx * hr - kz * hi};
                    }
                }
                oceanIfft2D(packH);
                oceanIfft2D(packSlope);

                const float normScale = std::clamp(wild, 0.0f, 2.0f); // FEAT-T27
                auto sanitize = [](float v, float lo, float hi) -> float {
                    return std::isfinite(v) ? std::clamp(v, lo, hi) : 0.0f;
                };
                uint16_t *dst = s_oceanFft.bufs[backIdx][ci].data();
                for (uint32_t y = 0u; y < kFftN; ++y)
                {
                    for (uint32_t x = 0u; x < kFftN; ++x)
                    {
                        const float sign = ((x + y) & 1u) ? -1.0f : 1.0f;
                        const size_t idx = static_cast<size_t>(y) * kFftN + x;
                        const float h = sanitize(packH[idx].r * sign * normScale, -32.0f, 32.0f);
                        const float lap = sanitize(packH[idx].i * sign * normScale, -16.0f, 16.0f);
                        const float dx = sanitize(packSlope[idx].r * sign * normScale, -2.0f, 2.0f);
                        const float dz = sanitize(packSlope[idx].i * sign * normScale, -2.0f, 2.0f);
                        const float jacFoam = sanitize(lap * 2.5f - 0.35f, 0.0f, 1.0f);
                        dst[idx * 4u + 0u] = floatToHalfBits(h);
                        dst[idx * 4u + 1u] = floatToHalfBits(dx);
                        dst[idx * 4u + 2u] = floatToHalfBits(dz);
                        dst[idx * 4u + 3u] = floatToHalfBits(jacFoam);
                    }
                }
            }
        }
        s_oceanFft.frontIdx.store(backIdx, std::memory_order_release); // FEAT-T26
        s_oceanFft.readyGen.fetch_add(1u, std::memory_order_release); // FEAT-T26
    }
}

void oceanEnsureAndUpload(float timeSec, const RdEnhanceSettings &s)
{
    if (s_vk.cmd == VK_NULL_HANDLE) // FEAT-T26
        return;
    {
        std::lock_guard<std::mutex> lk(s_oceanFft.mtx);
        if (!s_oceanFft.started)
        {
            for (uint32_t bi = 0u; bi < 2u; ++bi) // FEAT-T26
            {
                std::lock_guard<std::mutex> blk(s_oceanFft.bufMtx[bi]);
                for (uint32_t ci = 0u; ci < kFftCas; ++ci)
                {
                    if (s_oceanFft.bufs[bi][ci].size() != kFftN * kFftN * 4u)
                        s_oceanFft.bufs[bi][ci].assign(kFftN * kFftN * 4u, 0u);
                }
            }
            s_oceanFft.stop = false;
            s_oceanFft.started = true;
            s_oceanFft.worker = std::thread(oceanWorkerLoop);
        }
        s_oceanFft.reqTime = timeSec;
        s_oceanFft.reqWind = s.water.wind;
        s_oceanFft.reqWindDir = s.water.winddir;
        s_oceanFft.reqSwellSize = s.water.swellsize;
        s_oceanFft.reqSpeed = s.water.swellspeed;
        s_oceanFft.reqWild = s.water.wild;
        s_oceanFft.workPending = true;
    }
    s_oceanFft.cv.notify_one();

    bool upload = false;
    const uint64_t rGen = s_oceanFft.readyGen.load(std::memory_order_acquire); // FEAT-T26
    if (rGen > s_oceanFft.uploadedGen)
    {
        const uint32_t fi = s_oceanFft.frontIdx.load(std::memory_order_acquire); // FEAT-T26
        std::lock_guard<std::mutex> blk(s_oceanFft.bufMtx[fi]); // FEAT-T26
        for (uint32_t ci = 0u; ci < kFftCas; ++ci)
        {
            const auto &src = s_oceanFft.bufs[fi][ci];
            if (s_water.oceanStaging[ci].mapped && !src.empty())
                std::memcpy(s_water.oceanStaging[ci].mapped, src.data(), src.size() * sizeof(uint16_t));
        }
        s_oceanFft.uploadedGen = rGen;
        upload = true;
        if (ps2xReadyLogEnabled()) // PROBE-T100
        {
            static uint64_t s_readyOceanSeq = 0;
            const uint64_t rseq = ps2xReadyStageSeq();
            if (rseq != 0 && rseq != s_readyOceanSeq)
            {
                s_readyOceanSeq = rseq;
                ps2xReadyLog(nullptr, "ready", "item=water_ocean gen=%llu",
                             static_cast<unsigned long long>(rGen));
            }
        }
    }
    for (uint32_t ci = 0u; ci < kFftCas; ++ci)
    {
        if (!s_water.oceanInit[ci] && s_water.oceanImg[ci] != VK_NULL_HANDLE)
            upload = true;
    }
    if (!upload) return;

    for (uint32_t ci = 0u; ci < kFftCas; ++ci)
    {
        if (s_water.oceanImg[ci] == VK_NULL_HANDLE || s_water.oceanStaging[ci].buffer == VK_NULL_HANDLE)
            continue;
        imageBarrier(s_vk.cmd, s_water.oceanImg[ci], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     s_water.oceanInit[ci] ? VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     s_water.oceanInit[ci] ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy reg{};
        reg.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        reg.imageExtent = {kFftN, kFftN, 1};
        vkCmdCopyBufferToImage(s_vk.cmd, s_water.oceanStaging[ci].buffer, s_water.oceanImg[ci],
                               VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &reg);
        imageBarrier(s_vk.cmd, s_water.oceanImg[ci], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        s_water.oceanInit[ci] = true;
    }
}

void oceanStopWorker()
{
    std::thread toJoin;
    {
        std::lock_guard<std::mutex> lk(s_oceanFft.mtx);
        if (s_oceanFft.started)
        {
            s_oceanFft.stop = true;
            s_oceanFft.cv.notify_all();
            toJoin = std::move(s_oceanFft.worker);
            s_oceanFft.started = false;
        }
    }
    if (toJoin.joinable())
        toJoin.join();
}

// FEAT-T30: drawable water obstacles + 1024x1024 obstacle/energy diffraction texture (background thread)
struct ObstWorkerState
{
    std::mutex mtx;
    std::condition_variable cv;
    std::thread worker;
    bool started = false;
    bool stop = false;
    bool workPending = false;

    std::vector<WaterObstacleShape> shapes;
    uint64_t editGen = 1u;

    uint64_t reqMapSeq = 0u;
    uint64_t reqEditGen = 0u;
    float reqWindDirDeg = 25.0f;
    bool reqAutoRocks = true;
    float reqObstBlock = 1.0f;
    float reqMinX = -5000.0f, reqMinZ = -5000.0f, reqSpanX = 10000.0f, reqSpanZ = 10000.0f;
    std::vector<float> reqSb;
    std::vector<float> reqWh;
    std::vector<float> reqDist;

    uint64_t builtMapSeq = 0u;
    uint64_t builtEditGen = 0u;
    float builtWindDirDeg = -9999.0f;
    bool builtAutoRocks = false;
    float builtObstBlock = -1.0f;

    std::vector<uint16_t> bufs[2];
    std::vector<uint16_t> arrivalBufs[2]; // FEAT-T43
    std::vector<uint16_t> reflectBufs[2]; // FEAT-T44
    std::vector<RdWaterVkState::WaterImpactPoint> impactPts[2]; // FEAT-T45
    std::vector<uint8_t> nearShoreMask128[2]; // FEAT-T52
    std::mutex bufMtx[2];
    std::atomic<uint32_t> frontIdx{0u};
    std::atomic<uint64_t> readyGen{0u};
    uint64_t uploadedGen = 0u;
};
ObstWorkerState s_obst;

void obstWorkerLoop()
{
    constexpr uint32_t N = RdWaterVkState::kObstSize;
    constexpr uint32_t M = RdWaterVkState::kSeabedSize;
    constexpr float kTwoPi = 6.28318530717958647692f;
    std::vector<float> rockMask(static_cast<size_t>(N) * N, 0.0f);
    std::vector<float> sandOverride(static_cast<size_t>(N) * N, 0.0f); // FEAT-T59: user type 2 sand override
    std::vector<float> calmMask(static_cast<size_t>(N) * N, 0.0f);
    std::vector<float> shapeFoam(static_cast<size_t>(N) * N, 1.0f);
    std::vector<float> energy(static_cast<size_t>(N) * N, 1.0f);
    std::vector<float> collar(static_cast<size_t>(N) * N, 0.0f);
    std::vector<float> collarTmp(static_cast<size_t>(N) * N, 0.0f);

    while (true)
    {
        uint64_t mapSeq = 0u, editGen = 0u;
        float windDeg = 25.0f, obstBlock = 1.0f;
        bool autoRocks = true;
        float minX = 0.0f, minZ = 0.0f, spanX = 1.0f, spanZ = 1.0f;
        std::vector<WaterObstacleShape> shapes;
        std::vector<float> sb, wh, dist;
        {
            std::unique_lock<std::mutex> lk(s_obst.mtx);
            s_obst.cv.wait(lk, []() { return s_obst.stop || s_obst.workPending; });
            if (s_obst.stop) break;
            s_obst.workPending = false;
            mapSeq = s_obst.reqMapSeq;
            editGen = s_obst.reqEditGen;
            windDeg = s_obst.reqWindDirDeg;
            autoRocks = s_obst.reqAutoRocks;
            obstBlock = s_obst.reqObstBlock;
            minX = s_obst.reqMinX; minZ = s_obst.reqMinZ;
            spanX = std::max(s_obst.reqSpanX, 1.0f);
            spanZ = std::max(s_obst.reqSpanZ, 1.0f);
            shapes = s_obst.shapes;
            sb = s_obst.reqSb;
            wh = s_obst.reqWh;
            dist = s_obst.reqDist;
        }

        const size_t total = static_cast<size_t>(N) * N;
        rockMask.assign(total, 0.0f);
        sandOverride.assign(total, 0.0f); // FEAT-T59
        calmMask.assign(total, 0.0f);
        shapeFoam.assign(total, 1.0f);

        // 1. Auto-rocks: offshore geometry piercing water surface
        if (autoRocks && sb.size() >= static_cast<size_t>(M) * M &&
            wh.size() >= static_cast<size_t>(M) * M && dist.size() >= static_cast<size_t>(M) * M)
        {
            for (uint32_t oz = 0u; oz < N; ++oz)
            {
                const uint32_t sz = std::min(oz * 2u, M - 1u);
                for (uint32_t ox = 0u; ox < N; ++ox)
                {
                    const uint32_t sx = std::min(ox * 2u, M - 1u);
                    const size_t sIdx = static_cast<size_t>(sz) * M + sx;
                    if (sb[sIdx] >= wh[sIdx] - 0.05f && dist[sIdx] > 20.0f)
                        rockMask[static_cast<size_t>(oz) * N + ox] = 1.0f;
                }
            }
        }

        // 2. User polygon shapes (up to 16 points)
        const float invSpanX = static_cast<float>(N) / spanX;
        const float invSpanZ = static_cast<float>(N) / spanZ;
        for (const WaterObstacleShape &sh : shapes)
        {
            const size_t nPts = std::min<size_t>(sh.ptsXz.size() / 2u, 16u);
            if (nPts < 3u) continue;
            float pMinX = 1e30f, pMaxX = -1e30f, pMinZ = 1e30f, pMaxZ = -1e30f;
            for (size_t i = 0u; i < nPts; ++i)
            {
                const float x = sh.ptsXz[i * 2u + 0u];
                const float z = sh.ptsXz[i * 2u + 1u];
                pMinX = std::min(pMinX, x); pMaxX = std::max(pMaxX, x);
                pMinZ = std::min(pMinZ, z); pMaxZ = std::max(pMaxZ, z);
            }
            const int x0 = std::max(0, static_cast<int>(std::floor((pMinX - minX) * invSpanX)));
            const int x1 = std::min(static_cast<int>(N) - 1, static_cast<int>(std::ceil((pMaxX - minX) * invSpanX)));
            const int z0 = std::max(0, static_cast<int>(std::floor((pMinZ - minZ) * invSpanZ)));
            const int z1 = std::min(static_cast<int>(N) - 1, static_cast<int>(std::ceil((pMaxZ - minZ) * invSpanZ)));
            const float str = std::clamp(sh.strength, 0.0f, 1.0f);
            const float fm = std::clamp(sh.foam, 0.0f, 2.0f);
            for (int iz = z0; iz <= z1; ++iz)
            {
                const float pz = minZ + (static_cast<float>(iz) + 0.5f) / invSpanZ;
                for (int ix = x0; ix <= x1; ++ix)
                {
                    const float px = minX + (static_cast<float>(ix) + 0.5f) / invSpanX;
                    bool inside = false;
                    for (size_t i = 0u, j = nPts - 1u; i < nPts; j = i++)
                    {
                        const float xi = sh.ptsXz[i * 2u + 0u], zi = sh.ptsXz[i * 2u + 1u];
                        const float xj = sh.ptsXz[j * 2u + 0u], zj = sh.ptsXz[j * 2u + 1u];
                        if (((zi > pz) != (zj > pz)) && (px < (xj - xi) * (pz - zi) / ((zj - zi) + 1e-12f) + xi))
                            inside = !inside;
                    }
                    if (!inside) continue;
                    const size_t idx = static_cast<size_t>(iz) * N + static_cast<size_t>(ix);
                    if (sh.type == 0)
                        rockMask[idx] = std::max(rockMask[idx], str);
                    else if (sh.type == 2) // FEAT-T59: force beach sand
                        sandOverride[idx] = std::max(sandOverride[idx], str);
                    else
                        calmMask[idx] = std::max(calmMask[idx], str);
                    shapeFoam[idx] = std::max(shapeFoam[idx], fm);
                }
            }
        }

        // 3. Wave energy diffraction sweep along travel direction
        const float wRad = windDeg * (kTwoPi / 360.0f);
        const float wx = std::cos(wRad);
        const float wz = std::sin(wRad);
        const int stepX = (wx >= 0.0f) ? 1 : -1;
        const int stepZ = (wz >= 0.0f) ? 1 : -1;
        const float ax = std::fabs(wx);
        const float az = std::fabs(wz);
        const float invSum = 1.0f / std::max(ax + az, 1e-4f);
        const int startX = (stepX > 0) ? 0 : static_cast<int>(N) - 1;
        const int endX = (stepX > 0) ? static_cast<int>(N) : -1;
        const int startZ = (stepZ > 0) ? 0 : static_cast<int>(N) - 1;
        const int endZ = (stepZ > 0) ? static_cast<int>(N) : -1;
        const float blk = std::clamp(obstBlock, 0.0f, 1.0f);

        energy.assign(total, 1.0f);
        for (int iz = startZ; iz != endZ; iz += stepZ)
        {
            for (int ix = startX; ix != endX; ix += stepX)
            {
                const int px = ix - stepX;
                const int pz = iz - stepZ;
                const float ex = (px >= 0 && px < static_cast<int>(N)) ? energy[static_cast<size_t>(iz) * N + static_cast<size_t>(px)] : 1.0f;
                const float ez = (pz >= 0 && pz < static_cast<int>(N)) ? energy[static_cast<size_t>(pz) * N + static_cast<size_t>(ix)] : 1.0f;
                float eIn = (ax * ex + az * ez) * invSum;

                // Sideways diffraction spreading perpendicular to travel direction
                const int sx0 = std::clamp(ix + stepZ, 0, static_cast<int>(N) - 1);
                const int sz0 = std::clamp(iz - stepX, 0, static_cast<int>(N) - 1);
                const int sx1 = std::clamp(ix - stepZ, 0, static_cast<int>(N) - 1);
                const int sz1 = std::clamp(iz + stepX, 0, static_cast<int>(N) - 1);
                const float eSide = 0.5f * (energy[static_cast<size_t>(sz0) * N + static_cast<size_t>(sx0)] +
                                            energy[static_cast<size_t>(sz1) * N + static_cast<size_t>(sx1)]);
                eIn = eIn + (eSide - eIn) * 0.14f;

                const size_t idx = static_cast<size_t>(iz) * N + static_cast<size_t>(ix);
                float eOut = eIn;
                if (rockMask[idx] > 0.01f)
                    eOut = eIn * (1.0f - std::clamp(rockMask[idx] * blk, 0.0f, 1.0f));
                else if (calmMask[idx] > 0.01f)
                    eOut = eIn * (1.0f - std::clamp(calmMask[idx] * blk * 0.25f, 0.0f, 0.95f));
                else
                    eOut = eIn + (1.0f - eIn) * 0.006f;
                energy[idx] = std::clamp(eOut, 0.0f, 1.0f);
            }
        }

        // 4. Smooth rock collar (4-pass blur of rockMask)
        collar = rockMask;
        for (int pass = 0; pass < 4; ++pass)
        {
            for (uint32_t z = 0u; z < N; ++z)
            {
                const float *src = collar.data() + static_cast<size_t>(z) * N;
                float *dst = collarTmp.data() + static_cast<size_t>(z) * N;
                for (uint32_t x = 0u; x < N; ++x)
                {
                    const uint32_t xm1 = (x > 0u) ? (x - 1u) : 0u;
                    const uint32_t xp1 = std::min(x + 1u, N - 1u);
                    dst[x] = (src[xm1] + 2.0f * src[x] + src[xp1]) * 0.25f;
                }
            }
            for (uint32_t z = 0u; z < N; ++z)
            {
                const uint32_t zm1 = (z > 0u) ? (z - 1u) : 0u;
                const uint32_t zp1 = std::min(z + 1u, N - 1u);
                const float *r0 = collarTmp.data() + static_cast<size_t>(zm1) * N;
                const float *r1 = collarTmp.data() + static_cast<size_t>(z) * N;
                const float *r2 = collarTmp.data() + static_cast<size_t>(zp1) * N;
                float *dst = collar.data() + static_cast<size_t>(z) * N;
                for (uint32_t x = 0u; x < N; ++x)
                    dst[x] = (r0[x] + 2.0f * r1[x] + r2[x]) * 0.25f;
            }
        }

        // 5. Pack RGBA16F: R=energy, G=rockCollar, B=waveFacing, A=shapeFoam
        // 6. FEAT-T43: 512x512 Eikonal (Fast Marching) arrival-time, smoothed travel dir, and shelter
        constexpr uint32_t A = RdWaterVkState::kArrivalSize;
        constexpr size_t aTotal = static_cast<size_t>(A) * A;
        std::vector<uint8_t> aBlocked(aTotal, 0u);
        std::vector<float> aSpeed(aTotal, 24.0f);
        std::vector<float> aTime(aTotal, 1e9f);
        std::vector<uint8_t> aState(aTotal, 0u); // 0=far, 1=trial, 2=known
        std::vector<float> aDirX(aTotal, wx);
        std::vector<float> aDirZ(aTotal, wz);
        std::vector<float> aShelter(aTotal, 1.0f);
        std::vector<float> aTmp(aTotal, 0.0f);
        const float adx = std::max(spanX / static_cast<float>(A), 0.1f);
        const float adz = std::max(spanZ / static_cast<float>(A), 0.1f);
        const bool hasSbMaps = (sb.size() == static_cast<size_t>(M) * M &&
                                wh.size() == static_cast<size_t>(M) * M &&
                                dist.size() == static_cast<size_t>(M) * M);
        for (uint32_t iz = 0u; iz < A; ++iz)
        {
            const uint32_t mz = std::min(static_cast<uint32_t>((static_cast<float>(iz) + 0.5f) * M / A), M - 1u);
            const uint32_t oz = std::min(static_cast<uint32_t>((static_cast<float>(iz) + 0.5f) * N / A), N - 1u);
            for (uint32_t ix = 0u; ix < A; ++ix)
            {
                const uint32_t mx = std::min(static_cast<uint32_t>((static_cast<float>(ix) + 0.5f) * M / A), M - 1u);
                const uint32_t ox = std::min(static_cast<uint32_t>((static_cast<float>(ix) + 0.5f) * N / A), N - 1u);
                const size_t aIdx = static_cast<size_t>(iz) * A + ix;
                const size_t mIdx = static_cast<size_t>(mz) * M + mx;
                const size_t oIdx = static_cast<size_t>(oz) * N + ox;
                const float depth = hasSbMaps ? std::max(wh[mIdx] - sb[mIdx], 0.0f) : 20.0f;
                const float shD = hasSbMaps ? dist[mIdx] : 1000.0f;
                const bool blkCell = (depth <= 0.08f) || (shD <= 0.35f) || (rockMask[oIdx] > 0.25f);
                aBlocked[aIdx] = blkCell ? 1u : 0u;
                aSpeed[aIdx] = std::clamp(std::sqrt(9.81f * std::max(depth, 0.25f)) * 4.5f, 4.0f, 32.0f);
                aShelter[aIdx] = energy[oIdx] * (1.0f - std::clamp(calmMask[oIdx] * 0.6f, 0.0f, 0.85f));
            }
        }
        float sMin = 1e30f;
        uint32_t seedCount = 0u;
        auto isUpwindBorder = [&](uint32_t ix, uint32_t iz) {
            return (ix == 0u && wx > 0.05f) || (ix == A - 1u && wx < -0.05f) ||
                   (iz == 0u && wz > 0.05f) || (iz == A - 1u && wz < -0.05f);
        };
        for (uint32_t iz = 0u; iz < A; ++iz)
        {
            for (uint32_t ix = 0u; ix < A; ++ix)
            {
                if (!isUpwindBorder(ix, iz) || aBlocked[static_cast<size_t>(iz) * A + ix])
                    continue;
                const float px = minX + (static_cast<float>(ix) + 0.5f) * adx;
                const float pz = minZ + (static_cast<float>(iz) + 0.5f) * adz;
                sMin = std::min(sMin, wx * px + wz * pz);
                ++seedCount;
            }
        }
        struct FmmNode {
            float t;
            uint32_t idx;
            bool operator>(const FmmNode &o) const { return t > o.t; }
        };
        std::vector<FmmNode> heap;
        heap.reserve(A * 8u);
        for (uint32_t iz = 0u; iz < A; ++iz)
        {
            for (uint32_t ix = 0u; ix < A; ++ix)
            {
                const size_t idx = static_cast<size_t>(iz) * A + ix;
                if (aBlocked[idx])
                    continue;
                const bool useCell = (seedCount > 0u) ? isUpwindBorder(ix, iz)
                                                      : (ix == 0u || ix == A - 1u || iz == 0u || iz == A - 1u);
                if (!useCell)
                    continue;
                const float px = minX + (static_cast<float>(ix) + 0.5f) * adx;
                const float pz = minZ + (static_cast<float>(iz) + 0.5f) * adz;
                if (seedCount == 0u && sMin > 1e20f)
                    sMin = wx * px + wz * pz;
                const float t0 = std::max((wx * px + wz * pz - (seedCount > 0u ? sMin : (wx * minX + wz * minZ))) / 32.0f, 0.0f);
                aTime[idx] = t0;
                aState[idx] = 2u;
                heap.push_back(FmmNode{t0, static_cast<uint32_t>(idx)});
            }
        }
        std::make_heap(heap.begin(), heap.end(), std::greater<FmmNode>{});
        auto solveEikonal = [&](uint32_t ix, uint32_t iz) -> float {
            const size_t idx = static_cast<size_t>(iz) * A + ix;
            float tx = 1e9f;
            if (ix > 0u && aState[idx - 1u] == 2u) tx = std::min(tx, aTime[idx - 1u]);
            if (ix + 1u < A && aState[idx + 1u] == 2u) tx = std::min(tx, aTime[idx + 1u]);
            float tz = 1e9f;
            if (iz > 0u && aState[idx - A] == 2u) tz = std::min(tz, aTime[idx - A]);
            if (iz + 1u < A && aState[idx + A] == 2u) tz = std::min(tz, aTime[idx + A]);
            const float sInv = 1.0f / aSpeed[idx];
            if (tx > 1e8f && tz > 1e8f) return 1e9f;
            if (tx > 1e8f) return tz + adz * sInv;
            if (tz > 1e8f) return tx + adx * sInv;
            const float invDx2 = 1.0f / (adx * adx);
            const float invDz2 = 1.0f / (adz * adz);
            const float qa = invDx2 + invDz2;
            const float qb = -2.0f * (tx * invDx2 + tz * invDz2);
            const float qc = tx * tx * invDx2 + tz * tz * invDz2 - sInv * sInv;
            const float disc = qb * qb - 4.0f * qa * qc;
            if (disc >= 0.0f)
                return (-qb + std::sqrt(disc)) / (2.0f * qa);
            return std::min(tx + adx * sInv, tz + adz * sInv);
        };
        while (!heap.empty())
        {
            std::pop_heap(heap.begin(), heap.end(), std::greater<FmmNode>{});
            const FmmNode cur = heap.back();
            heap.pop_back();
            if (cur.t > aTime[cur.idx] + 1e-5f)
                continue;
            aState[cur.idx] = 2u;
            const uint32_t cx = cur.idx % A;
            const uint32_t cz = cur.idx / A;
            const int dxs[4] = {-1, 1, 0, 0};
            const int dzs[4] = {0, 0, -1, 1};
            for (int k = 0; k < 4; ++k)
            {
                const int nx = static_cast<int>(cx) + dxs[k];
                const int nz = static_cast<int>(cz) + dzs[k];
                if (nx < 0 || nx >= static_cast<int>(A) || nz < 0 || nz >= static_cast<int>(A))
                    continue;
                const uint32_t nIdx = static_cast<uint32_t>(nz) * A + static_cast<uint32_t>(nx);
                if (aBlocked[nIdx] || aState[nIdx] == 2u)
                    continue;
                const float tNew = solveEikonal(static_cast<uint32_t>(nx), static_cast<uint32_t>(nz));
                if (tNew < aTime[nIdx])
                {
                    aTime[nIdx] = tNew;
                    aState[nIdx] = 1u;
                    heap.push_back(FmmNode{tNew, nIdx});
                    std::push_heap(heap.begin(), heap.end(), std::greater<FmmNode>{});
                }
            }
        }
        // Extrapolate arrival time slightly into blocked shoreline/rock cells so edges interpolate cleanly
        for (int pass = 0; pass < 4; ++pass)
        {
            aTmp = aTime;
            for (uint32_t iz = 0u; iz < A; ++iz)
            {
                for (uint32_t ix = 0u; ix < A; ++ix)
                {
                    const size_t idx = static_cast<size_t>(iz) * A + ix;
                    if (aTime[idx] < 1e8f)
                        continue;
                    float sum = 0.0f;
                    int cnt = 0;
                    if (ix > 0u && aTime[idx - 1u] < 1e8f) { sum += aTime[idx - 1u]; ++cnt; }
                    if (ix + 1u < A && aTime[idx + 1u] < 1e8f) { sum += aTime[idx + 1u]; ++cnt; }
                    if (iz > 0u && aTime[idx - A] < 1e8f) { sum += aTime[idx - A]; ++cnt; }
                    if (iz + 1u < A && aTime[idx + A] < 1e8f) { sum += aTime[idx + A]; ++cnt; }
                    if (cnt > 0)
                        aTmp[idx] = sum / static_cast<float>(cnt) + 0.05f;
                }
            }
            aTime.swap(aTmp);
        }
        for (size_t i = 0u; i < aTotal; ++i)
            if (aTime[i] > 1e8f) aTime[i] = 0.0f;

        // Travel direction from grad(T) + seam damping where opposing fronts meet
        for (uint32_t iz = 0u; iz < A; ++iz)
        {
            const uint32_t zm1 = (iz > 0u) ? (iz - 1u) : 0u;
            const uint32_t zp1 = std::min(iz + 1u, A - 1u);
            for (uint32_t ix = 0u; ix < A; ++ix)
            {
                const uint32_t xm1 = (ix > 0u) ? (ix - 1u) : 0u;
                const uint32_t xp1 = std::min(ix + 1u, A - 1u);
                const size_t idx = static_cast<size_t>(iz) * A + ix;
                const float gx = (aTime[static_cast<size_t>(iz) * A + xp1] - aTime[static_cast<size_t>(iz) * A + xm1]) / (2.0f * adx);
                const float gz = (aTime[static_cast<size_t>(zp1) * A + ix] - aTime[static_cast<size_t>(zm1) * A + ix]) / (2.0f * adz);
                const float gLen = std::sqrt(gx * gx + gz * gz);
                if (gLen > 1e-5f)
                {
                    aDirX[idx] = gx / gLen;
                    aDirZ[idx] = gz / gLen;
                }
                const float gRatio = gLen * aSpeed[idx];
                const float seamT = std::clamp((gRatio - 0.25f) / 0.50f, 0.0f, 1.0f);
                const float seamDamp = seamT * seamT * (3.0f - 2.0f * seamT);
                aShelter[idx] = std::clamp(aShelter[idx] * seamDamp, 0.0f, 1.0f);
            }
        }
        auto smoothField = [&](std::vector<float> &fld, int passes) {
            for (int p = 0; p < passes; ++p)
            {
                for (uint32_t z = 0u; z < A; ++z)
                {
                    const float *src = fld.data() + static_cast<size_t>(z) * A;
                    float *dst = aTmp.data() + static_cast<size_t>(z) * A;
                    for (uint32_t x = 0u; x < A; ++x)
                    {
                        const uint32_t xm1 = (x > 0u) ? (x - 1u) : 0u;
                        const uint32_t xp1 = std::min(x + 1u, A - 1u);
                        dst[x] = (src[xm1] + 2.0f * src[x] + src[xp1]) * 0.25f;
                    }
                }
                for (uint32_t z = 0u; z < A; ++z)
                {
                    const uint32_t zm1 = (z > 0u) ? (z - 1u) : 0u;
                    const uint32_t zp1 = std::min(z + 1u, A - 1u);
                    const float *r0 = aTmp.data() + static_cast<size_t>(zm1) * A;
                    const float *r1 = aTmp.data() + static_cast<size_t>(z) * A;
                    const float *r2 = aTmp.data() + static_cast<size_t>(zp1) * A;
                    float *dst = fld.data() + static_cast<size_t>(z) * A;
                    for (uint32_t x = 0u; x < A; ++x)
                        dst[x] = (r0[x] + 2.0f * r1[x] + r2[x]) * 0.25f;
                }
            }
        };
        smoothField(aTime, 3);
        smoothField(aDirX, 4);
        smoothField(aDirZ, 4);
        smoothField(aShelter, 3);
        for (size_t i = 0u; i < aTotal; ++i)
        {
            const float dl = std::sqrt(aDirX[i] * aDirX[i] + aDirZ[i] * aDirZ[i]);
            if (dl > 1e-4f) { aDirX[i] /= dl; aDirZ[i] /= dl; }
            else { aDirX[i] = wx; aDirZ[i] = wz; }
        }

        // 6b. FEAT-T59: smooth BEACH MASK (0 = rock/wall, 1 = sand) from terrain rise/run + component flood fill
        std::vector<float> beachMaskA(aTotal, 1.0f);
        if (hasSbMaps)
        {
            std::vector<uint8_t> isLandA(aTotal, 0u);
            std::vector<float> sbA(aTotal, 0.0f);
            std::vector<float> whA(aTotal, 0.0f);
            std::vector<int32_t> compId(aTotal, -1);
            std::vector<uint32_t> compSize;
            for (uint32_t iz = 0u; iz < A; ++iz)
            {
                const uint32_t mz = std::min(static_cast<uint32_t>((static_cast<float>(iz) + 0.5f) * M / A), M - 1u);
                for (uint32_t ix = 0u; ix < A; ++ix)
                {
                    const uint32_t mx = std::min(static_cast<uint32_t>((static_cast<float>(ix) + 0.5f) * M / A), M - 1u);
                    const size_t aIdx = static_cast<size_t>(iz) * A + ix;
                    const size_t mIdx = static_cast<size_t>(mz) * M + mx;
                    sbA[aIdx] = sb[mIdx];
                    whA[aIdx] = wh[mIdx];
                    isLandA[aIdx] = (sb[mIdx] >= wh[mIdx] - 0.05f) ? 1u : 0u;
                }
            }
            // Connected components of land cells
            std::vector<uint32_t> bfsQ;
            bfsQ.reserve(4096u);
            uint32_t largestComp = 0u;
            for (size_t i = 0u; i < aTotal; ++i)
            {
                if (!isLandA[i] || compId[i] >= 0)
                    continue;
                const int32_t cid = static_cast<int32_t>(compSize.size());
                compId[i] = cid;
                bfsQ.clear();
                bfsQ.push_back(static_cast<uint32_t>(i));
                size_t qHead = 0u;
                while (qHead < bfsQ.size())
                {
                    const uint32_t cur = bfsQ[qHead++];
                    const uint32_t cx = cur % A;
                    const uint32_t cz = cur / A;
                    const int dxs[4] = {-1, 1, 0, 0};
                    const int dzs[4] = {0, 0, -1, 1};
                    for (int k = 0; k < 4; ++k)
                    {
                        const int nx = static_cast<int>(cx) + dxs[k];
                        const int nz = static_cast<int>(cz) + dzs[k];
                        if (nx < 0 || nx >= static_cast<int>(A) || nz < 0 || nz >= static_cast<int>(A))
                            continue;
                        const uint32_t nIdx = static_cast<uint32_t>(nz) * A + static_cast<uint32_t>(nx);
                        if (isLandA[nIdx] && compId[nIdx] < 0)
                        {
                            compId[nIdx] = cid;
                            bfsQ.push_back(nIdx);
                        }
                    }
                }
                const uint32_t sz = static_cast<uint32_t>(bfsQ.size());
                compSize.push_back(sz);
                largestComp = std::max(largestComp, sz);
            }
            const uint32_t minMainComp = std::max(120u, largestComp / 12u);

            // Multi-source BFS from water cells into land to get horizontal run distance & waterline height
            std::vector<float> landRun(aTotal, 1e6f);
            std::vector<float> coastWh(aTotal, 0.0f);
            std::vector<int8_t> coastClass(aTotal, 0); // -1 = rock, +1 = sand, 0 = unclassified
            bfsQ.clear();
            for (size_t i = 0u; i < aTotal; ++i)
            {
                if (!isLandA[i])
                {
                    landRun[i] = 0.0f;
                    coastWh[i] = whA[i];
                    bfsQ.push_back(static_cast<uint32_t>(i));
                }
            }
            size_t qHead = 0u;
            const float cellStep = 0.5f * (adx + adz);
            while (qHead < bfsQ.size())
            {
                const uint32_t cur = bfsQ[qHead++];
                const uint32_t cx = cur % A;
                const uint32_t cz = cur / A;
                const int dxs[4] = {-1, 1, 0, 0};
                const int dzs[4] = {0, 0, -1, 1};
                for (int k = 0; k < 4; ++k)
                {
                    const int nx = static_cast<int>(cx) + dxs[k];
                    const int nz = static_cast<int>(cz) + dzs[k];
                    if (nx < 0 || nx >= static_cast<int>(A) || nz < 0 || nz >= static_cast<int>(A))
                        continue;
                    const uint32_t nIdx = static_cast<uint32_t>(nz) * A + static_cast<uint32_t>(nx);
                    if (!isLandA[nIdx])
                        continue;
                    const float stepW = (k < 2) ? adx : adz;
                    const float nr = landRun[cur] + stepW;
                    if (nr < landRun[nIdx])
                    {
                        landRun[nIdx] = nr;
                        coastWh[nIdx] = coastWh[cur];
                        bfsQ.push_back(nIdx);
                    }
                }
            }
            // Classify coastal band (~10-18 units from waterline) by rise/run slope & component size
            const float coastBand = std::max(14.0f, cellStep * 2.0f);
            bfsQ.clear();
            for (size_t i = 0u; i < aTotal; ++i)
            {
                if (!isLandA[i])
                    continue;
                const int32_t cid = compId[i];
                const bool smallBlob = (cid >= 0 && compSize[static_cast<size_t>(cid)] < minMainComp);
                if (smallBlob)
                {
                    coastClass[i] = -1;
                    bfsQ.push_back(static_cast<uint32_t>(i));
                    continue;
                }
                if (landRun[i] <= coastBand)
                {
                    const float rise = std::max(sbA[i] - coastWh[i], 0.0f);
                    const float run = std::max(landRun[i], cellStep);
                    const float slope = rise / run;
                    coastClass[i] = (slope < 0.35f) ? 1 : -1;
                    bfsQ.push_back(static_cast<uint32_t>(i));
                }
            }
            // Flood-fill coast classification into land interiors/tops and out into shallow water
            qHead = 0u;
            while (qHead < bfsQ.size())
            {
                const uint32_t cur = bfsQ[qHead++];
                const uint32_t cx = cur % A;
                const uint32_t cz = cur / A;
                const int dxs[4] = {-1, 1, 0, 0};
                const int dzs[4] = {0, 0, -1, 1};
                for (int k = 0; k < 4; ++k)
                {
                    const int nx = static_cast<int>(cx) + dxs[k];
                    const int nz = static_cast<int>(cz) + dzs[k];
                    if (nx < 0 || nx >= static_cast<int>(A) || nz < 0 || nz >= static_cast<int>(A))
                        continue;
                    const uint32_t nIdx = static_cast<uint32_t>(nz) * A + static_cast<uint32_t>(nx);
                    if (coastClass[nIdx] == 0)
                    {
                        coastClass[nIdx] = coastClass[cur];
                        bfsQ.push_back(nIdx);
                    }
                }
            }
            uint32_t sandCells = 0u, rockCells = 0u;
            for (uint32_t iz = 0u; iz < A; ++iz)
            {
                const uint32_t oz = std::min(static_cast<uint32_t>((static_cast<float>(iz) + 0.5f) * N / A), N - 1u);
                for (uint32_t ix = 0u; ix < A; ++ix)
                {
                    const uint32_t ox = std::min(static_cast<uint32_t>((static_cast<float>(ix) + 0.5f) * N / A), N - 1u);
                    const size_t aIdx = static_cast<size_t>(iz) * A + ix;
                    const size_t oIdx = static_cast<size_t>(oz) * N + ox;
                    float bm = (coastClass[aIdx] >= 0) ? 1.0f : 0.0f;
                    if (rockMask[oIdx] > 0.25f)
                        bm = 0.0f;
                    if (sandOverride[oIdx] > 0.25f)
                        bm = 1.0f;
                    beachMaskA[aIdx] = bm;
                    if (isLandA[aIdx])
                    {
                        if (bm >= 0.5f) ++sandCells;
                        else ++rockCells;
                    }
                }
            }
            ps2xSafeLog("[water] beach mask: sand cells=%u rock cells=%u\n", sandCells, rockCells);
        }

        // 7. FEAT-T44: obstacle distance, impact, and reflected-wave Eikonal arrival (range ~60-90 units)
        std::vector<uint8_t> isRockObst(aTotal, 0u);
        std::vector<float> obstDist(aTotal, 120.0f);
        std::vector<int32_t> nearObstX(aTotal, -1);
        std::vector<int32_t> nearObstZ(aTotal, -1);
        std::vector<float> rTime(aTotal, 1e9f);
        std::vector<float> rSeedTime(aTotal, 0.0f);
        std::vector<float> rImpact(aTotal, 0.0f);
        std::vector<float> rStrength(aTotal, 0.0f);
        std::vector<uint8_t> rState(aTotal, 0u);

        for (uint32_t iz = 0u; iz < A; ++iz)
        {
            const uint32_t mz = std::min(static_cast<uint32_t>((static_cast<float>(iz) + 0.5f) * M / A), M - 1u);
            const uint32_t oz = std::min(static_cast<uint32_t>((static_cast<float>(iz) + 0.5f) * N / A), N - 1u);
            for (uint32_t ix = 0u; ix < A; ++ix)
            {
                const uint32_t mx = std::min(static_cast<uint32_t>((static_cast<float>(ix) + 0.5f) * M / A), M - 1u);
                const uint32_t ox = std::min(static_cast<uint32_t>((static_cast<float>(ix) + 0.5f) * N / A), N - 1u);
                const size_t aIdx = static_cast<size_t>(iz) * A + ix;
                const size_t mIdx = static_cast<size_t>(mz) * M + mx;
                const size_t oIdx = static_cast<size_t>(oz) * N + ox;
                const float depth = hasSbMaps ? std::max(wh[mIdx] - sb[mIdx], 0.0f) : 20.0f;
                const bool steepObst = hasSbMaps && (depth <= 0.08f) && (beachMaskA[aIdx] < 0.5f); // FEAT-T59: use beach mask instead of water depth
                const bool rockObs = ((rockMask[oIdx] > 0.25f) || steepObst) && (sandOverride[oIdx] <= 0.25f);
                if (rockObs)
                {
                    isRockObst[aIdx] = 1u;
                    obstDist[aIdx] = 0.0f;
                    nearObstX[aIdx] = static_cast<int32_t>(ix);
                    nearObstZ[aIdx] = static_cast<int32_t>(iz);
                }
            }
        }
        const float diagD = std::sqrt(adx * adx + adz * adz);
        auto relaxObstDist = [&](int x, int z, int nx, int nz) {
            if (nx < 0 || nx >= static_cast<int>(A) || nz < 0 || nz >= static_cast<int>(A))
                return;
            const size_t nIdx = static_cast<size_t>(nz) * A + static_cast<size_t>(nx);
            if (nearObstX[nIdx] < 0)
                return;
            const float dxW = (static_cast<float>(x) - static_cast<float>(nearObstX[nIdx])) * adx;
            const float dzW = (static_cast<float>(z) - static_cast<float>(nearObstZ[nIdx])) * adz;
            const float d = std::sqrt(dxW * dxW + dzW * dzW);
            const size_t idx = static_cast<size_t>(z) * A + static_cast<size_t>(x);
            if (d < obstDist[idx])
            {
                obstDist[idx] = d;
                nearObstX[idx] = nearObstX[nIdx];
                nearObstZ[idx] = nearObstZ[nIdx];
            }
        };
        for (int z = 0; z < static_cast<int>(A); ++z)
            for (int x = 0; x < static_cast<int>(A); ++x)
            {
                relaxObstDist(x, z, x - 1, z);
                relaxObstDist(x, z, x, z - 1);
                relaxObstDist(x, z, x - 1, z - 1);
                relaxObstDist(x, z, x + 1, z - 1);
            }
        for (int z = static_cast<int>(A) - 1; z >= 0; --z)
            for (int x = static_cast<int>(A) - 1; x >= 0; --x)
            {
                relaxObstDist(x, z, x + 1, z);
                relaxObstDist(x, z, x, z + 1);
                relaxObstDist(x, z, x + 1, z + 1);
                relaxObstDist(x, z, x - 1, z + 1);
            }
        (void)diagD;

        std::vector<FmmNode> rHeap;
        rHeap.reserve(A * 4u);
        std::vector<RdWaterVkState::WaterImpactPoint> ptsOut;
        ptsOut.reserve(256u);
        uint32_t edgeCells = 0u;
        uint32_t impCells = 0u;
        float maxImp = 0.0f;
        const float halfCell = 0.5f * std::min(adx, adz);
        for (uint32_t iz = 0u; iz < A; ++iz)
        {
            for (uint32_t ix = 0u; ix < A; ++ix)
            {
                const size_t idx = static_cast<size_t>(iz) * A + ix;
                float nx = 0.0f, nz = 0.0f;
                if (nearObstX[idx] >= 0 && !isRockObst[idx])
                {
                    obstDist[idx] = std::max(obstDist[idx] - halfCell, 0.0f); // FEAT-T45: edge-relative distance
                    const float dxW = (static_cast<float>(ix) - static_cast<float>(nearObstX[idx])) * adx;
                    const float dzW = (static_cast<float>(iz) - static_cast<float>(nearObstZ[idx])) * adz;
                    const float dLen = std::sqrt(dxW * dxW + dzW * dzW);
                    if (dLen > 1e-4f)
                    {
                        nx = dxW / dLen;
                        nz = dzW / dLen;
                        const float imp = std::clamp(-(aDirX[idx] * nx + aDirZ[idx] * nz), 0.0f, 1.0f);
                        rImpact[idx] = imp;
                    }
                }
                if (aBlocked[idx])
                    continue;
                bool adjRock = false;
                if (ix > 0u && isRockObst[idx - 1u]) adjRock = true;
                if (ix + 1u < A && isRockObst[idx + 1u]) adjRock = true;
                if (iz > 0u && isRockObst[idx - A]) adjRock = true;
                if (iz + 1u < A && isRockObst[idx + A]) adjRock = true;
                if (adjRock)
                {
                    ++edgeCells;
                    maxImp = std::max(maxImp, rImpact[idx]);
                    if (rImpact[idx] > 0.3f)
                        ++impCells;
                    if (rImpact[idx] > 0.08f)
                    {
                        rTime[idx] = aTime[idx];
                        rSeedTime[idx] = aTime[idx];
                        rState[idx] = 2u;
                        rHeap.push_back(FmmNode{rTime[idx], static_cast<uint32_t>(idx)});
                    }
                    if (rImpact[idx] > 0.25f && ptsOut.size() < 256u) // FEAT-T45: collect up to 256 facing impact points
                    {
                        const float wxPos = minX + (static_cast<float>(ix) + 0.5f) * adx;
                        const float wzPos = minZ + (static_cast<float>(iz) + 0.5f) * adz;
                        bool tooClose = false;
                        for (const auto &ep : ptsOut)
                        {
                            const float ddx = ep.x - wxPos, ddz = ep.z - wzPos;
                            if (ddx * ddx + ddz * ddz < 144.0f) { tooClose = true; break; }
                        }
                        if (!tooClose)
                        {
                            const uint32_t mz = std::min(static_cast<uint32_t>((static_cast<float>(iz) + 0.5f) * M / A), M - 1u);
                            const uint32_t mx = std::min(static_cast<uint32_t>((static_cast<float>(ix) + 0.5f) * M / A), M - 1u);
                            const float wy = hasSbMaps ? wh[static_cast<size_t>(mz) * M + mx] : 0.0f;
                            ptsOut.push_back(RdWaterVkState::WaterImpactPoint{wxPos, wzPos, nx, nz, aTime[idx], rImpact[idx], wy});
                        }
                    }
                }
            }
        }
        ps2xSafeLog("[water] reflect map: edge cells=%u impact>0.3 cells=%u maxImpact=%.2f\n",
                    edgeCells, impCells, maxImp); // FEAT-T45
        uint32_t foamShallowCells = 0u, foamEdgeCells = 0u; // FEAT-T50
        for (uint32_t iz = 0u; iz < A; ++iz)
        {
            const uint32_t mz = std::min(static_cast<uint32_t>((static_cast<float>(iz) + 0.5f) * M / A), M - 1u);
            for (uint32_t ix = 0u; ix < A; ++ix)
            {
                const uint32_t mx = std::min(static_cast<uint32_t>((static_cast<float>(ix) + 0.5f) * M / A), M - 1u);
                const size_t aIdx = static_cast<size_t>(iz) * A + ix;
                const size_t mIdx = static_cast<size_t>(mz) * M + mx;
                const float depth = hasSbMaps ? std::max(wh[mIdx] - sb[mIdx], 0.0f) : 20.0f;
                const float shD = hasSbMaps ? dist[mIdx] : 1000.0f;
                if (depth > 0.15f && depth < 11.0f && shD < 95.0f)
                    ++foamShallowCells;
                if (obstDist[aIdx] < 16.0f && rImpact[aIdx] > 0.15f)
                    ++foamEdgeCells;
            }
        }
        ps2xSafeLog("[water] foamSim sources: shallow cells=%u edge cells=%u\n",
                    foamShallowCells, foamEdgeCells); // FEAT-T50
        constexpr uint32_t R128 = RdWaterVkState::kFoamReadSize;
        std::vector<uint8_t> mask128(static_cast<size_t>(R128) * R128, 0u); // FEAT-T52
        for (uint32_t rz = 0u; rz < R128; ++rz)
        {
            const uint32_t az = std::min(static_cast<uint32_t>((static_cast<float>(rz) + 0.5f) * A / R128), A - 1u);
            const uint32_t mz = std::min(static_cast<uint32_t>((static_cast<float>(rz) + 0.5f) * M / R128), M - 1u);
            for (uint32_t rx = 0u; rx < R128; ++rx)
            {
                const uint32_t ax = std::min(static_cast<uint32_t>((static_cast<float>(rx) + 0.5f) * A / R128), A - 1u);
                const uint32_t mx = std::min(static_cast<uint32_t>((static_cast<float>(rx) + 0.5f) * M / R128), M - 1u);
                const size_t aIdx = static_cast<size_t>(az) * A + ax;
                const size_t mIdx = static_cast<size_t>(mz) * M + mx;
                const float depth = hasSbMaps ? std::max(wh[mIdx] - sb[mIdx], 0.0f) : 20.0f;
                const float shD = hasSbMaps ? dist[mIdx] : 1000.0f;
                if (depth > 0.05f && (shD < 250.0f || obstDist[aIdx] < 250.0f))
                    mask128[static_cast<size_t>(rz) * R128 + rx] = 1u;
            }
        }
        std::make_heap(rHeap.begin(), rHeap.end(), std::greater<FmmNode>{});
        auto solveReflEikonal = [&](uint32_t ix, uint32_t iz, float &outSeed, float &outImp) -> float {
            const size_t idx = static_cast<size_t>(iz) * A + ix;
            float tx = 1e9f, tz = 1e9f;
            float sx = 0.0f, sz = 0.0f, ixImp = 0.0f, izImp = 0.0f;
            if (ix > 0u && rState[idx - 1u] == 2u && rTime[idx - 1u] < tx) { tx = rTime[idx - 1u]; sx = rSeedTime[idx - 1u]; ixImp = rImpact[idx - 1u]; }
            if (ix + 1u < A && rState[idx + 1u] == 2u && rTime[idx + 1u] < tx) { tx = rTime[idx + 1u]; sx = rSeedTime[idx + 1u]; ixImp = rImpact[idx + 1u]; }
            if (iz > 0u && rState[idx - A] == 2u && rTime[idx - A] < tz) { tz = rTime[idx - A]; sz = rSeedTime[idx - A]; izImp = rImpact[idx - A]; }
            if (iz + 1u < A && rState[idx + A] == 2u && rTime[idx + A] < tz) { tz = rTime[idx + A]; sz = rSeedTime[idx + A]; izImp = rImpact[idx + A]; }
            if (tx <= tz) { outSeed = sx; outImp = ixImp; }
            else { outSeed = sz; outImp = izImp; }
            const float sInv = 1.0f / aSpeed[idx];
            if (tx > 1e8f && tz > 1e8f) return 1e9f;
            if (tx > 1e8f) return tz + adz * sInv;
            if (tz > 1e8f) return tx + adx * sInv;
            const float invDx2 = 1.0f / (adx * adx);
            const float invDz2 = 1.0f / (adz * adz);
            const float qa = invDx2 + invDz2;
            const float qb = -2.0f * (tx * invDx2 + tz * invDz2);
            const float qc = tx * tx * invDx2 + tz * tz * invDz2 - sInv * sInv;
            const float disc = qb * qb - 4.0f * qa * qc;
            if (disc >= 0.0f)
                return (-qb + std::sqrt(disc)) / (2.0f * qa);
            return std::min(tx + adx * sInv, tz + adz * sInv);
        };
        while (!rHeap.empty())
        {
            std::pop_heap(rHeap.begin(), rHeap.end(), std::greater<FmmNode>{});
            const FmmNode cur = rHeap.back();
            rHeap.pop_back();
            if (cur.t > rTime[cur.idx] + 1e-5f)
                continue;
            rState[cur.idx] = 2u;
            if (obstDist[cur.idx] > 92.0f)
                continue;
            const uint32_t cx = cur.idx % A;
            const uint32_t cz = cur.idx / A;
            const int dxs[4] = {-1, 1, 0, 0};
            const int dzs[4] = {0, 0, -1, 1};
            for (int k = 0; k < 4; ++k)
            {
                const int nx = static_cast<int>(cx) + dxs[k];
                const int nz = static_cast<int>(cz) + dzs[k];
                if (nx < 0 || nx >= static_cast<int>(A) || nz < 0 || nz >= static_cast<int>(A))
                    continue;
                const uint32_t nIdx = static_cast<uint32_t>(nz) * A + static_cast<uint32_t>(nx);
                if (aBlocked[nIdx] || rState[nIdx] == 2u || obstDist[nIdx] > 92.0f)
                    continue;
                float nSeed = 0.0f, nImp = 0.0f;
                const float tNew = solveReflEikonal(static_cast<uint32_t>(nx), static_cast<uint32_t>(nz), nSeed, nImp);
                if (tNew < rTime[nIdx])
                {
                    rTime[nIdx] = tNew;
                    rSeedTime[nIdx] = nSeed;
                    rImpact[nIdx] = std::max(rImpact[nIdx], nImp);
                    rState[nIdx] = 1u;
                    rHeap.push_back(FmmNode{tNew, nIdx});
                    std::push_heap(rHeap.begin(), rHeap.end(), std::greater<FmmNode>{});
                }
            }
        }
        for (size_t i = 0u; i < aTotal; ++i)
        {
            if (rTime[i] > 1e8f)
            {
                rTime[i] = aTime[i];
                rStrength[i] = 0.0f;
            }
            else
            {
                const float d = obstDist[i];
                const float rangeT = std::clamp((d - 55.0f) / 33.0f, 0.0f, 1.0f);
                const float rangeFade = 1.0f - rangeT * rangeT * (3.0f - 2.0f * rangeT);
                rStrength[i] = std::clamp(rImpact[i] * 0.78f * std::exp(-d / 38.0f) * rangeFade, 0.0f, 1.0f);
            }
        }
        smoothField(rTime, 2);
        smoothField(rImpact, 2);
        smoothField(rStrength, 2);

        const uint32_t backIdx = 1u - s_obst.frontIdx.load(std::memory_order_acquire);
        {
            std::lock_guard<std::mutex> blkLk(s_obst.bufMtx[backIdx]);
            if (s_obst.bufs[backIdx].size() != total * 4u)
                s_obst.bufs[backIdx].assign(total * 4u, 0u);
            if (s_obst.arrivalBufs[backIdx].size() != aTotal * 4u)
                s_obst.arrivalBufs[backIdx].assign(aTotal * 4u, 0u);
            if (s_obst.reflectBufs[backIdx].size() != aTotal * 4u)
                s_obst.reflectBufs[backIdx].assign(aTotal * 4u, 0u);
            s_obst.impactPts[backIdx] = std::move(ptsOut);
            s_obst.nearShoreMask128[backIdx] = std::move(mask128);
            uint16_t *arrDst = s_obst.arrivalBufs[backIdx].data();
            uint16_t *reflDst = s_obst.reflectBufs[backIdx].data();
            for (size_t i = 0u; i < aTotal; ++i)
            {
                arrDst[i * 4u + 0u] = floatToHalfBits(aTime[i]);
                arrDst[i * 4u + 1u] = floatToHalfBits(aDirX[i]);
                arrDst[i * 4u + 2u] = floatToHalfBits(aDirZ[i]);
                arrDst[i * 4u + 3u] = floatToHalfBits(aShelter[i]);
                reflDst[i * 4u + 0u] = floatToHalfBits(rTime[i]);
                reflDst[i * 4u + 1u] = floatToHalfBits(std::clamp(obstDist[i], 0.0f, 120.0f));
                reflDst[i * 4u + 2u] = floatToHalfBits(std::clamp(rImpact[i], 0.0f, 1.0f));
                reflDst[i * 4u + 3u] = floatToHalfBits(std::clamp(rStrength[i], 0.0f, 1.0f));
            }
            std::vector<float> beachMaskN(total, 1.0f); // FEAT-T59: upsample + blur beach mask for uObstEnergy.a
            for (uint32_t iz = 0u; iz < N; ++iz)
            {
                const uint32_t az = std::min(static_cast<uint32_t>((static_cast<float>(iz) + 0.5f) * A / N), A - 1u);
                for (uint32_t ix = 0u; ix < N; ++ix)
                {
                    const uint32_t ax = std::min(static_cast<uint32_t>((static_cast<float>(ix) + 0.5f) * A / N), A - 1u);
                    const size_t idx = static_cast<size_t>(iz) * N + static_cast<size_t>(ix);
                    float bm = beachMaskA[static_cast<size_t>(az) * A + ax];
                    if (rockMask[idx] > 0.25f) bm = 0.0f;
                    if (sandOverride[idx] > 0.25f) bm = 1.0f;
                    beachMaskN[idx] = bm;
                }
            }
            collarTmp = beachMaskN;
            for (int pass = 0; pass < 2; ++pass)
            {
                for (uint32_t iz = 0u; iz < N; ++iz)
                {
                    const uint32_t z0 = (iz > 0u) ? (iz - 1u) : 0u;
                    const uint32_t z1 = std::min(iz + 1u, N - 1u);
                    for (uint32_t ix = 0u; ix < N; ++ix)
                    {
                        const uint32_t x0 = (ix > 0u) ? (ix - 1u) : 0u;
                        const uint32_t x1 = std::min(ix + 1u, N - 1u);
                        const float s =
                            beachMaskN[static_cast<size_t>(z0) * N + x0] + beachMaskN[static_cast<size_t>(z0) * N + ix] + beachMaskN[static_cast<size_t>(z0) * N + x1] +
                            beachMaskN[static_cast<size_t>(iz) * N + x0] + beachMaskN[static_cast<size_t>(iz) * N + ix] + beachMaskN[static_cast<size_t>(iz) * N + x1] +
                            beachMaskN[static_cast<size_t>(z1) * N + x0] + beachMaskN[static_cast<size_t>(z1) * N + ix] + beachMaskN[static_cast<size_t>(z1) * N + x1];
                        collarTmp[static_cast<size_t>(iz) * N + ix] = s * (1.0f / 9.0f);
                    }
                }
                beachMaskN.swap(collarTmp);
            }
            uint16_t *dst = s_obst.bufs[backIdx].data();
            for (int iz = 0; iz < static_cast<int>(N); ++iz)
            {
                for (int ix = 0; ix < static_cast<int>(N); ++ix)
                {
                    const size_t idx = static_cast<size_t>(iz) * N + static_cast<size_t>(ix);
                    const int ux = std::clamp(ix - stepX * 2, 0, static_cast<int>(N) - 1);
                    const int uz = std::clamp(iz - stepZ * 2, 0, static_cast<int>(N) - 1);
                    const int dx = std::clamp(ix + stepX * 2, 0, static_cast<int>(N) - 1);
                    const int dz = std::clamp(iz + stepZ * 2, 0, static_cast<int>(N) - 1);
                    const float cUp = collar[static_cast<size_t>(uz) * N + static_cast<size_t>(ux)];
                    const float cDn = collar[static_cast<size_t>(dz) * N + static_cast<size_t>(dx)];
                    const float facing = std::clamp((cDn - cUp) * 2.5f * energy[static_cast<size_t>(uz) * N + static_cast<size_t>(ux)], 0.0f, 1.0f);
                    dst[idx * 4u + 0u] = floatToHalfBits(energy[idx]);
                    dst[idx * 4u + 1u] = floatToHalfBits(std::clamp(collar[idx] * (1.0f - rockMask[idx] * 0.6f) * 1.4f, 0.0f, 1.0f));
                    dst[idx * 4u + 2u] = floatToHalfBits(facing);
                    dst[idx * 4u + 3u] = floatToHalfBits(std::clamp(beachMaskN[idx], 0.0f, 1.0f)); // FEAT-T59: beachMask in uObstEnergy.a
                }
            }
        }
        s_obst.frontIdx.store(backIdx, std::memory_order_release);
        s_obst.readyGen.fetch_add(1u, std::memory_order_release);
        (void)mapSeq;
        (void)editGen;
    }
}

void obstEnsureAndUpload(const RdEnhanceSettings &s)
{
    if (s_vk.cmd == VK_NULL_HANDLE || s_water.obstImg == VK_NULL_HANDLE || s_water.obstStaging.buffer == VK_NULL_HANDLE)
        return;
    {
        std::lock_guard<std::mutex> lk(s_obst.mtx);
        if (!s_obst.started)
        {
            for (uint32_t bi = 0u; bi < 2u; ++bi)
            {
                std::lock_guard<std::mutex> blk(s_obst.bufMtx[bi]);
                s_obst.bufs[bi].assign(static_cast<size_t>(RdWaterVkState::kObstSize) * RdWaterVkState::kObstSize * 4u, 0u);
                s_obst.arrivalBufs[bi].assign(static_cast<size_t>(RdWaterVkState::kArrivalSize) * RdWaterVkState::kArrivalSize * 4u, 0u);
                s_obst.reflectBufs[bi].assign(static_cast<size_t>(RdWaterVkState::kArrivalSize) * RdWaterVkState::kArrivalSize * 4u, 0u);
            }
            s_obst.stop = false;
            s_obst.started = true;
            s_obst.worker = std::thread(obstWorkerLoop);
        }
        if (s_water.mapBuildSeq != s_obst.builtMapSeq ||
            s_obst.editGen != s_obst.builtEditGen ||
            std::fabs(s.water.winddir - s_obst.builtWindDirDeg) > 0.5f ||
            s.water.autorocks != s_obst.builtAutoRocks ||
            std::fabs(s.water.obstblock - s_obst.builtObstBlock) > 0.01f)
        {
            s_obst.reqMapSeq = s_water.mapBuildSeq;
            s_obst.reqEditGen = s_obst.editGen;
            s_obst.reqWindDirDeg = s.water.winddir;
            s_obst.reqAutoRocks = s.water.autorocks;
            s_obst.reqObstBlock = s.water.obstblock;
            s_obst.reqMinX = s_water.seabedMinX;
            s_obst.reqMinZ = s_water.seabedMinZ;
            s_obst.reqSpanX = s_water.seabedSpanX;
            s_obst.reqSpanZ = s_water.seabedSpanZ;
            if (s_water.mapBuildSeq != s_obst.builtMapSeq || s_obst.reqSb.empty())
            {
                s_obst.reqSb = s_water.cpuSb;
                s_obst.reqWh = s_water.cpuWh;
                s_obst.reqDist = s_water.cpuShoreDist;
            }
            s_obst.builtMapSeq = s_water.mapBuildSeq;
            s_obst.builtEditGen = s_obst.editGen;
            s_obst.builtWindDirDeg = s.water.winddir;
            s_obst.builtAutoRocks = s.water.autorocks;
            s_obst.builtObstBlock = s.water.obstblock;
            s_obst.workPending = true;
            s_obst.cv.notify_one();
        }
    }

    bool upload = false;
    const uint64_t rGen = s_obst.readyGen.load(std::memory_order_acquire);
    if (rGen > s_obst.uploadedGen)
    {
        const uint32_t fi = s_obst.frontIdx.load(std::memory_order_acquire);
        std::lock_guard<std::mutex> blk(s_obst.bufMtx[fi]);
        const auto &src = s_obst.bufs[fi];
        if (s_water.obstStaging.mapped && !src.empty())
        {
            std::memcpy(s_water.obstStaging.mapped, src.data(), src.size() * sizeof(uint16_t));
            s_obst.uploadedGen = rGen;
            upload = true;
            if (ps2xReadyLogEnabled() && s_obst.builtMapSeq > 0u) // PROBE-T100
            {
                static uint64_t s_readyObstSeq = 0;
                const uint64_t rseq = ps2xReadyStageSeq();
                if (rseq != 0 && rseq != s_readyObstSeq)
                {
                    s_readyObstSeq = rseq;
                    ps2xReadyLog(nullptr, "ready", "item=water_obstacle gen=%llu",
                                 static_cast<unsigned long long>(rGen));
                }
            }
        }
        const auto &arrSrc = s_obst.arrivalBufs[fi];
        if (s_water.arrivalStaging.mapped && !arrSrc.empty())
            std::memcpy(s_water.arrivalStaging.mapped, arrSrc.data(), arrSrc.size() * sizeof(uint16_t));
        const auto &reflSrc = s_obst.reflectBufs[fi];
        if (s_water.reflectStaging.mapped && !reflSrc.empty())
            std::memcpy(s_water.reflectStaging.mapped, reflSrc.data(), reflSrc.size() * sizeof(uint16_t));
        if (s_water.impactPts.capacity() < 256u)
            s_water.impactPts.reserve(256u);
        s_water.impactPts.assign(s_obst.impactPts[fi].begin(), s_obst.impactPts[fi].end());
        s_water.nearShoreMask128 = s_obst.nearShoreMask128[fi]; // FEAT-T52
    }
    if (!s_water.obstInit || !s_water.arrivalInit || !s_water.reflectInit)
        upload = true;
    if (!upload)
        return;

    imageBarrier(s_vk.cmd, s_water.obstImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 s_water.obstInit ? VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                 s_water.obstInit ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkBufferImageCopy reg{};
    reg.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    reg.imageExtent = {RdWaterVkState::kObstSize, RdWaterVkState::kObstSize, 1u};
    vkCmdCopyBufferToImage(s_vk.cmd, s_water.obstStaging.buffer, s_water.obstImg,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &reg);
    imageBarrier(s_vk.cmd, s_water.obstImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    s_water.obstInit = true;
    if (s_water.arrivalImg != VK_NULL_HANDLE && s_water.arrivalStaging.buffer != VK_NULL_HANDLE) // FEAT-T43
    {
        imageBarrier(s_vk.cmd, s_water.arrivalImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     s_water.arrivalInit ? VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     s_water.arrivalInit ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy aReg{};
        aReg.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        aReg.imageExtent = {RdWaterVkState::kArrivalSize, RdWaterVkState::kArrivalSize, 1u};
        vkCmdCopyBufferToImage(s_vk.cmd, s_water.arrivalStaging.buffer, s_water.arrivalImg,
                               VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &aReg);
        imageBarrier(s_vk.cmd, s_water.arrivalImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        s_water.arrivalInit = true;
    }
    if (s_water.reflectImg != VK_NULL_HANDLE && s_water.reflectStaging.buffer != VK_NULL_HANDLE) // FEAT-T44
    {
        imageBarrier(s_vk.cmd, s_water.reflectImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     s_water.reflectInit ? VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     s_water.reflectInit ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy rReg{};
        rReg.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        rReg.imageExtent = {RdWaterVkState::kArrivalSize, RdWaterVkState::kArrivalSize, 1u};
        vkCmdCopyBufferToImage(s_vk.cmd, s_water.reflectStaging.buffer, s_water.reflectImg,
                               VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &rReg);
        imageBarrier(s_vk.cmd, s_water.reflectImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        s_water.reflectInit = true;
    }
}

void obstStopWorker()
{
    std::thread toJoin;
    {
        std::lock_guard<std::mutex> lk(s_obst.mtx);
        if (s_obst.started)
        {
            s_obst.stop = true;
            s_obst.cv.notify_all();
            toJoin = std::move(s_obst.worker);
            s_obst.started = false;
        }
    }
    if (toJoin.joinable())
        toJoin.join();
}

std::filesystem::path waterObstIniPath(const std::string &stage)
{
    const char *envDir = std::getenv("PS2X_ENH_DIR");
    std::filesystem::path dir = (envDir && envDir[0] != '\0')
                                    ? std::filesystem::path(envDir)
                                    : std::filesystem::path("enhanced/levels");
    return dir / (stage + ".water.ini");
}

bool waterEnsureSurfacePass(bool useMsaa) // FEAT-WATER2
{
    if (s_water.surfReady && s_water.surfW == s_vk.targetW && s_water.surfH == s_vk.targetH && s_water.surfMsaa == useMsaa)
        return true;
    if (s_water.surfReady)
        waterDestroySurfacePass();

    s_water.surfW = s_vk.targetW;
    s_water.surfH = s_vk.targetH;
    s_water.surfMsaa = useMsaa;

    auto failInit = [&](const char *what) -> bool { // FEAT-T26
        ps2xSafeLog("[water] init failed: %s\n", what);
        waterDestroySurfacePass();
        return false;
    };

    if (!createImageAndView(s_vk.targetW, s_vk.targetH, VK_FORMAT_R32_SFLOAT, VK_SAMPLE_COUNT_1_BIT,
                            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                            VK_IMAGE_ASPECT_COLOR_BIT, s_water.sceneDepthImg, s_water.sceneDepthMem, s_water.sceneDepthView) ||
        !createImageAndView(s_vk.targetW, s_vk.targetH, VK_FORMAT_R8_UNORM, VK_SAMPLE_COUNT_1_BIT,
                            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                            VK_IMAGE_ASPECT_COLOR_BIT, s_water.foamMaskImg, s_water.foamMaskMem, s_water.foamMaskView) ||
        !createImageAndView(s_vk.targetW, s_vk.targetH, VK_FORMAT_R8G8B8A8_UNORM, VK_SAMPLE_COUNT_1_BIT,
                            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                            VK_IMAGE_ASPECT_COLOR_BIT, s_water.seeThroughImg, s_water.seeThroughMem, s_water.seeThroughView) || // FEAT-T60
        !createImageAndView(s_vk.targetW, s_vk.targetH, VK_FORMAT_D32_SFLOAT, VK_SAMPLE_COUNT_1_BIT,
                            VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                            VK_IMAGE_ASPECT_DEPTH_BIT, s_water.seeThroughDepthImg, s_water.seeThroughDepthMem, s_water.seeThroughDepthView)) // FEAT-T60
        return failInit("sceneDepth/foamMask/seeThrough images");

    const VkDescriptorSetLayoutBinding dcopyB[1] = {
        {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
    const VkDescriptorSetLayoutBinding foamB[2] = {
        {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
    const VkDescriptorSetLayoutBinding surfB[22] = {
        {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}, // FEAT-T34
        {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}, // FEAT-T42 uSeabed
        {4, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {5, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {6, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {7, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}, // FEAT-T34
        {8, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}, // FEAT-WATER4c FEAT-T34
        {9, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}, // FEAT-T6 FEAT-T34
        {10, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}, // FEAT-T21
        {11, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}, // FEAT-T21
        {12, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}, // FEAT-T21
        {13, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}, // FEAT-T30 FEAT-T34 uCoastTravel
        {14, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}, // FEAT-T30 FEAT-T34 uObstEnergy
        {15, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}, // FEAT-T35 uDetailNorm
        {16, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}, // FEAT-T35 uFoamTex
        {17, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}, // FEAT-T43 uArrivalMap
        {18, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}, // FEAT-T44 uReflectMap
        {19, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}, // FEAT-T49 uFoamSim
        {20, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}, // FEAT-T60 uSeeThroughCov
        {21, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}}; // FEAT-T60 uSeeThroughDepth

    auto makeLayout = [&](const VkDescriptorSetLayoutBinding *b, uint32_t count,
                          VkDescriptorSetLayout &sl, VkPipelineLayout &pl) {
        VkDescriptorSetLayoutCreateInfo dci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        dci.bindingCount = count;
        dci.pBindings = b;
        if (vkCreateDescriptorSetLayout(s_vk.device, &dci, nullptr, &sl) != VK_SUCCESS)
            return false;
        VkPipelineLayoutCreateInfo pci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        pci.setLayoutCount = 1;
        pci.pSetLayouts = &sl;
        return vkCreatePipelineLayout(s_vk.device, &pci, nullptr, &pl) == VK_SUCCESS;
    };
    if (!makeLayout(dcopyB, 1u, s_water.dcopySetLayout, s_water.dcopyPipeLayout) ||
        !makeLayout(foamB, 2u, s_water.foamSetLayout, s_water.foamPipeLayout) ||
        !makeLayout(surfB, 22u, s_water.surfSetLayout, s_water.surfPipeLayout))
        return failInit("surf descriptor/pipeline layouts");

    const VkDescriptorPoolSize poolSizes[2] = {
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 2u * s_vk.framesInFlight},
        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 23u * s_vk.framesInFlight}};
    VkDescriptorPoolCreateInfo dpci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dpci.maxSets = 3u * s_vk.framesInFlight;
    dpci.poolSizeCount = 2;
    dpci.pPoolSizes = poolSizes;
    if (vkCreateDescriptorPool(s_vk.device, &dpci, nullptr, &s_water.surfDescPool) != VK_SUCCESS)
        return failInit("surf descriptor pool");

    const std::filesystem::path shaderDir = getExeDir() / "shaders";
    const VkShaderModule fullVert = createShaderModuleFromFile(shaderDir / "fx_full.vert.spv");
    const VkShaderModule waterVert = createShaderModuleFromFile(shaderDir / "water.vert.spv");
    const VkShaderModule meshVert = createShaderModuleFromFile(shaderDir / "water_mesh.vert.spv"); // FEAT-T34
    const VkShaderModule dcopyFrag = createShaderModuleFromFile(shaderDir / (useMsaa ? "water_depth_copy_ms.frag.spv" : "water_depth_copy.frag.spv"));
    const VkShaderModule foamFrag = createShaderModuleFromFile(shaderDir / "water_foam.frag.spv");
    const VkShaderModule surfFrag = createShaderModuleFromFile(shaderDir / "water_surf.frag.spv");

    auto buildPipe = [&](VkShaderModule v, VkShaderModule f, VkPipelineLayout pl,
                         VkFormat cFmt, VkFormat dFmt, VkSampleCountFlagBits samples,
                         bool hasVertPos, int blendMode, VkPipeline &outPipe) {
        VkPipelineShaderStageCreateInfo stages[2]{};
        stages[0] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, v, "main", nullptr};
        stages[1] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, f, "main", nullptr};
        const VkVertexInputBindingDescription bind{0, sizeof(float) * 3u, VK_VERTEX_INPUT_RATE_VERTEX};
        const VkVertexInputAttributeDescription attr{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0u};
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        if (hasVertPos)
        {
            vi.vertexBindingDescriptionCount = 1; vi.pVertexBindingDescriptions = &bind;
            vi.vertexAttributeDescriptionCount = 1; vi.pVertexAttributeDescriptions = &attr;
        }
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount = 1; vp.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL; rs.cullMode = VK_CULL_MODE_NONE; rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE; rs.lineWidth = 1.0f;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = samples;
        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        const bool depthTest = (blendMode != 0);
        ds.depthTestEnable = depthTest ? VK_TRUE : VK_FALSE;
        ds.depthWriteEnable = (blendMode == 1) ? VK_TRUE : VK_FALSE;
        ds.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
        VkPipelineColorBlendAttachmentState cbAtt{};
        cbAtt.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        if (blendMode == 2)
        {
            cbAtt.blendEnable = VK_TRUE;
            cbAtt.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
            cbAtt.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            cbAtt.colorBlendOp = VK_BLEND_OP_ADD;
            cbAtt.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            cbAtt.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            cbAtt.alphaBlendOp = VK_BLEND_OP_ADD;
        }
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount = 1; cb.pAttachments = &cbAtt;
        const VkDynamicState dynStates[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, nullptr, 0, 2, dynStates};
        VkPipelineRenderingCreateInfo rend{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, nullptr, 0, 1, &cFmt, dFmt, VK_FORMAT_UNDEFINED};
        VkGraphicsPipelineCreateInfo gpci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &rend};
        gpci.stageCount = 2; gpci.pStages = stages; gpci.pVertexInputState = &vi; gpci.pInputAssemblyState = &ia;
        gpci.pViewportState = &vp; gpci.pRasterizationState = &rs; gpci.pMultisampleState = &ms;
        gpci.pDepthStencilState = &ds; gpci.pColorBlendState = &cb; gpci.pDynamicState = &dyn; gpci.layout = pl;
        return vkCreateGraphicsPipelines(s_vk.device, VK_NULL_HANDLE, 1, &gpci, nullptr, &outPipe) == VK_SUCCESS;
    };

    bool ok = (fullVert != VK_NULL_HANDLE && waterVert != VK_NULL_HANDLE && meshVert != VK_NULL_HANDLE &&
               dcopyFrag != VK_NULL_HANDLE && foamFrag != VK_NULL_HANDLE && surfFrag != VK_NULL_HANDLE);
    if (ok)
    {
        const VkSampleCountFlagBits msaaCount = useMsaa ? s_vk.msaaSamples : VK_SAMPLE_COUNT_1_BIT;
        if (!createImageAndView(s_vk.targetW, s_vk.targetH, VK_FORMAT_D32_SFLOAT, msaaCount,
                                VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
                                VK_IMAGE_ASPECT_DEPTH_BIT, s_water.waterDepthImg, s_water.waterDepthMem, s_water.waterDepthView)) // FEAT-T38
            return failInit("waterDepth image");
        s_water.waterDepthLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        ok = buildPipe(fullVert, dcopyFrag, s_water.dcopyPipeLayout, VK_FORMAT_R32_SFLOAT, VK_FORMAT_UNDEFINED, VK_SAMPLE_COUNT_1_BIT, false, 0, s_water.dcopyPipeline) &&
             buildPipe(waterVert, foamFrag, s_water.foamPipeLayout, VK_FORMAT_R8_UNORM, VK_FORMAT_UNDEFINED, VK_SAMPLE_COUNT_1_BIT, true, 0, s_water.foamPipeline) &&
             buildPipe(meshVert, surfFrag, s_water.surfPipeLayout, VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_D32_SFLOAT, msaaCount, true, 1, s_water.surfPipeline); // FEAT-T34 FEAT-T38: depth-tested polar mesh
    }
    if (fullVert != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, fullVert, nullptr);
    if (waterVert != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, waterVert, nullptr);
    if (meshVert != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, meshVert, nullptr);
    if (dcopyFrag != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, dcopyFrag, nullptr);
    if (foamFrag != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, foamFrag, nullptr);
    if (surfFrag != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, surfFrag, nullptr);
    if (!ok)
        return failInit("surf pipelines");

    { // FEAT-T46 FEAT-T48: standard nested clipmap (all levels have half-width H cells; L0 [-H,+H]^2, L>=1 ring minus [-h,+h)^2, h=H/2-2)
        constexpr uint32_t kHalf[3] = {32u, 40u, 48u};
        constexpr uint32_t kLevels = 9u; // 9 levels reach 96 * 256 = 24576 > 14000 units
        for (int q = 0; q < 3; ++q)
        {
            const uint32_t H = kHalf[q];
            const uint32_t W = H * 2u + 1u;
            const int32_t sH = static_cast<int32_t>(H);
            const int32_t hole = static_cast<int32_t>(H / 2u) - 2;
            std::vector<float> verts;
            std::vector<uint32_t> indices;
            verts.reserve(static_cast<size_t>(kLevels) * W * W * 3u);
            indices.reserve(static_cast<size_t>(kLevels) * (H * 2u) * (H * 2u) * 6u);

            for (uint32_t lvl = 0u; lvl < kLevels; ++lvl)
            {
                const uint32_t baseV = static_cast<uint32_t>(verts.size() / 3u);
                for (int32_t gz = -sH; gz <= sH; ++gz)
                {
                    for (int32_t gx = -sH; gx <= sH; ++gx)
                    {
                        verts.push_back(static_cast<float>(gx));
                        verts.push_back(static_cast<float>(gz));
                        verts.push_back(static_cast<float>(lvl));
                    }
                }
                for (int32_t gz = -sH; gz < sH; ++gz)
                {
                    const uint32_t z = static_cast<uint32_t>(gz + sH);
                    for (int32_t gx = -sH; gx < sH; ++gx)
                    {
                        if (lvl > 0u && gx >= -hole && gx < hole && gz >= -hole && gz < hole)
                            continue;
                        const uint32_t x = static_cast<uint32_t>(gx + sH);
                        const uint32_t v00 = baseV + z * W + x;
                        const uint32_t v10 = v00 + 1u;
                        const uint32_t v01 = v00 + W;
                        const uint32_t v11 = v01 + 1u;
                        indices.push_back(v00); indices.push_back(v01); indices.push_back(v11);
                        indices.push_back(v00); indices.push_back(v11); indices.push_back(v10);
                    }
                }
            }

            const VkDeviceSize vbBytes = verts.size() * sizeof(float);
            const VkDeviceSize ibBytes = indices.size() * sizeof(uint32_t);
            if (!createHostBuffer(vbBytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, s_water.clipVbo[q]) ||
                !createHostBuffer(ibBytes, VK_BUFFER_USAGE_INDEX_BUFFER_BIT, s_water.clipIbo[q]) ||
                !s_water.clipVbo[q].mapped || !s_water.clipIbo[q].mapped)
                return failInit("clipmap water mesh buffers");
            std::memcpy(s_water.clipVbo[q].mapped, verts.data(), static_cast<size_t>(vbBytes));
            std::memcpy(s_water.clipIbo[q].mapped, indices.data(), static_cast<size_t>(ibBytes));
            s_water.clipVertexCount[q] = static_cast<uint32_t>(verts.size() / 3u); // FEAT-T68
            s_water.clipIndexCount[q] = static_cast<uint32_t>(indices.size());
        }
    }

    s_water.surfUbos.assign(s_vk.framesInFlight, BufferCopy{});
    s_water.dcopySets.assign(s_vk.framesInFlight, VK_NULL_HANDLE);
    s_water.foamSets.assign(s_vk.framesInFlight, VK_NULL_HANDLE);
    s_water.surfSets.assign(s_vk.framesInFlight, VK_NULL_HANDLE);
    auto allocSet = [&](VkDescriptorSetLayout sl, VkDescriptorSet &outSet) {
        VkDescriptorSetAllocateInfo dsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        dsai.descriptorPool = s_water.surfDescPool; dsai.descriptorSetCount = 1; dsai.pSetLayouts = &sl;
        return vkAllocateDescriptorSets(s_vk.device, &dsai, &outSet) == VK_SUCCESS;
    };
    for (uint32_t f = 0; f < s_vk.framesInFlight; ++f)
    {
        if (!createHostBuffer(sizeof(WaterSurfUniforms), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, s_water.surfUbos[f]) ||
            !s_water.surfUbos[f].mapped || s_water.surfUbos[f].buffer == VK_NULL_HANDLE || // FEAT-T26
            !allocSet(s_water.dcopySetLayout, s_water.dcopySets[f]) ||
            !allocSet(s_water.foamSetLayout, s_water.foamSets[f]) ||
            !allocSet(s_water.surfSetLayout, s_water.surfSets[f]))
            return failInit("surfUbos/sets");
    }

    // FEAT-T6: 512x512 R16G16B16A16_SFLOAT ping-pong ripple resources
    for (int ri = 0; ri < 2; ++ri)
    {
        if (!createImageAndView(RdWaterVkState::kRippleSize, RdWaterVkState::kRippleSize,
                                VK_FORMAT_R16G16B16A16_SFLOAT, VK_SAMPLE_COUNT_1_BIT,
                                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                                VK_IMAGE_ASPECT_COLOR_BIT, s_water.rippleImg[ri], s_water.rippleMem[ri], s_water.rippleView[ri]))
            return failInit("ripple images");
        s_water.rippleInit[ri] = false;
    }
    {
        const VkDescriptorSetLayoutBinding rb[3] = { // FEAT-T66: binding 2 = RippleActors UBO
            {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {2, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
        const VkDescriptorSetLayoutCreateInfo rdci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 3, rb};
        if (vkCreateDescriptorSetLayout(s_vk.device, &rdci, nullptr, &s_water.rippleSetLayout) != VK_SUCCESS)
            return failInit("ripple set layout");
        const VkPushConstantRange rpcr{VK_SHADER_STAGE_FRAGMENT_BIT, 0, 128u}; // FEAT-T6 FEAT-T19
        const VkPipelineLayoutCreateInfo rpci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &s_water.rippleSetLayout, 1, &rpcr};
        if (vkCreatePipelineLayout(s_vk.device, &rpci, nullptr, &s_water.ripplePipeLayout) != VK_SUCCESS)
            return failInit("ripple pipeline layout");
        const VkDescriptorPoolSize rps[2] = {
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 4u * s_vk.framesInFlight},
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 2u * s_vk.framesInFlight}};
        const VkDescriptorPoolCreateInfo rdpci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, 2u * s_vk.framesInFlight, 2, rps};
        if (vkCreateDescriptorPool(s_vk.device, &rdpci, nullptr, &s_water.rippleDescPool) != VK_SUCCESS)
            return failInit("ripple descriptor pool");
        s_water.rippleActorUbos.assign(s_vk.framesInFlight, BufferCopy{});
        for (uint32_t f = 0; f < s_vk.framesInFlight; ++f)
        {
            if (!createHostBuffer(sizeof(RdWaterVkState::RippleActorsUbo), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, s_water.rippleActorUbos[f]) ||
                !s_water.rippleActorUbos[f].mapped || s_water.rippleActorUbos[f].buffer == VK_NULL_HANDLE)
                return failInit("ripple actor ubo");
        }
        s_water.rippleSets.assign(2u * s_vk.framesInFlight, VK_NULL_HANDLE);
        for (uint32_t f = 0; f < 2u * s_vk.framesInFlight; ++f)
        {
            VkDescriptorSetAllocateInfo rdsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            rdsai.descriptorPool = s_water.rippleDescPool;
            rdsai.descriptorSetCount = 1u;
            rdsai.pSetLayouts = &s_water.rippleSetLayout;
            if (vkAllocateDescriptorSets(s_vk.device, &rdsai, &s_water.rippleSets[f]) != VK_SUCCESS)
                return failInit("ripple descriptor sets");
        }
        const VkShaderModule rFullVert = createShaderModuleFromFile(shaderDir / "fx_full.vert.spv");
        const VkShaderModule rFrag = createShaderModuleFromFile(shaderDir / "water_ripple.frag.spv");
        bool rOk = (rFullVert != VK_NULL_HANDLE && rFrag != VK_NULL_HANDLE) &&
                   buildPipe(rFullVert, rFrag, s_water.ripplePipeLayout, VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_UNDEFINED,
                             VK_SAMPLE_COUNT_1_BIT, false, 0, s_water.ripplePipeline);
        if (rFullVert != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, rFullVert, nullptr);
        if (rFrag != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, rFrag, nullptr);
        if (!rOk)
            return failInit("ripple pipeline");
        ps2xSafeLog("[water] ripple sim ok\n"); // FEAT-T26
    }
    { // FEAT-T43: 512x512 RGBA16F Eikonal arrival-time + travel-dir + shelter map
        const VkDeviceSize arrBytes = static_cast<VkDeviceSize>(RdWaterVkState::kArrivalSize) * RdWaterVkState::kArrivalSize * 4u * sizeof(uint16_t);
        if (!createImageAndView(RdWaterVkState::kArrivalSize, RdWaterVkState::kArrivalSize,
                                VK_FORMAT_R16G16B16A16_SFLOAT, VK_SAMPLE_COUNT_1_BIT,
                                VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                VK_IMAGE_ASPECT_COLOR_BIT, s_water.arrivalImg, s_water.arrivalMem, s_water.arrivalView) ||
            !createHostBuffer(arrBytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, s_water.arrivalStaging) ||
            !s_water.arrivalStaging.mapped || s_water.arrivalStaging.buffer == VK_NULL_HANDLE)
            return failInit("arrival texture/staging");
        std::memset(s_water.arrivalStaging.mapped, 0, static_cast<size_t>(arrBytes));
        s_water.arrivalInit = false;
        if (!createImageAndView(RdWaterVkState::kArrivalSize, RdWaterVkState::kArrivalSize,
                                VK_FORMAT_R16G16B16A16_SFLOAT, VK_SAMPLE_COUNT_1_BIT,
                                VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                VK_IMAGE_ASPECT_COLOR_BIT, s_water.reflectImg, s_water.reflectMem, s_water.reflectView) ||
            !createHostBuffer(arrBytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, s_water.reflectStaging) ||
            !s_water.reflectStaging.mapped || s_water.reflectStaging.buffer == VK_NULL_HANDLE)
            return failInit("reflect arrival texture/staging"); // FEAT-T44
        std::memset(s_water.reflectStaging.mapped, 0, static_cast<size_t>(arrBytes));
        s_water.reflectInit = false;
    }
    // FEAT-T49: 1024x1024 R16F ping-pong foam density resources
    for (int fi = 0; fi < 2; ++fi)
    {
        if (!createImageAndView(RdWaterVkState::kFoamSimSize, RdWaterVkState::kFoamSimSize,
                                VK_FORMAT_R16_SFLOAT, VK_SAMPLE_COUNT_1_BIT,
                                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                                VK_IMAGE_ASPECT_COLOR_BIT, s_water.foamSimImg[fi], s_water.foamSimMem[fi], s_water.foamSimView[fi]))
            return failInit("foamSim images");
        s_water.foamSimInit[fi] = false;
    }
    {
        const VkDescriptorSetLayoutBinding fb[8] = {
            {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {4, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {5, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {6, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {7, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
        const VkDescriptorSetLayoutCreateInfo fdci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 8, fb};
        if (vkCreateDescriptorSetLayout(s_vk.device, &fdci, nullptr, &s_water.foamSimSetLayout) != VK_SUCCESS)
            return failInit("foamSim set layout");
        const VkPushConstantRange fpcr{VK_SHADER_STAGE_FRAGMENT_BIT, 0, 96u};
        const VkPipelineLayoutCreateInfo fpci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &s_water.foamSimSetLayout, 1, &fpcr};
        if (vkCreatePipelineLayout(s_vk.device, &fpci, nullptr, &s_water.foamSimPipeLayout) != VK_SUCCESS)
            return failInit("foamSim pipeline layout");
        const VkDescriptorPoolSize fps{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 8u * s_vk.framesInFlight};
        const VkDescriptorPoolCreateInfo fdpci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, s_vk.framesInFlight, 1, &fps};
        if (vkCreateDescriptorPool(s_vk.device, &fdpci, nullptr, &s_water.foamSimDescPool) != VK_SUCCESS)
            return failInit("foamSim descriptor pool");
        s_water.foamSimSets.assign(s_vk.framesInFlight, VK_NULL_HANDLE);
        for (uint32_t f = 0; f < s_vk.framesInFlight; ++f)
        {
            VkDescriptorSetAllocateInfo fdsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            fdsai.descriptorPool = s_water.foamSimDescPool;
            fdsai.descriptorSetCount = 1u;
            fdsai.pSetLayouts = &s_water.foamSimSetLayout;
            if (vkAllocateDescriptorSets(s_vk.device, &fdsai, &s_water.foamSimSets[f]) != VK_SUCCESS)
                return failInit("foamSim descriptor sets");
        }
        const VkShaderModule fFullVert = createShaderModuleFromFile(shaderDir / "fx_full.vert.spv");
        const VkShaderModule fFrag = createShaderModuleFromFile(shaderDir / "water_foamsim.frag.spv");
        bool fOk = (fFullVert != VK_NULL_HANDLE && fFrag != VK_NULL_HANDLE) &&
                   buildPipe(fFullVert, fFrag, s_water.foamSimPipeLayout, VK_FORMAT_R16_SFLOAT, VK_FORMAT_UNDEFINED,
                             VK_SAMPLE_COUNT_1_BIT, false, 0, s_water.foamSimPipeline);
        if (fFullVert != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, fFullVert, nullptr);
        if (fFrag != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, fFrag, nullptr);
        if (!fOk)
            return failInit("foamSim pipeline");
        const VkDeviceSize readBytes = static_cast<VkDeviceSize>(RdWaterVkState::kFoamReadSize) * RdWaterVkState::kFoamReadSize * sizeof(uint16_t);
        if (!createImageAndView(RdWaterVkState::kFoamReadSize, RdWaterVkState::kFoamReadSize,
                                VK_FORMAT_R16_SFLOAT, VK_SAMPLE_COUNT_1_BIT,
                                VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                VK_IMAGE_ASPECT_COLOR_BIT, s_water.foamReadImg, s_water.foamReadMem, s_water.foamReadView) ||
            !createHostBuffer(readBytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, s_water.foamReadStaging) ||
            !s_water.foamReadStaging.mapped || s_water.foamReadStaging.buffer == VK_NULL_HANDLE)
            return failInit("foamRead image/staging"); // FEAT-T52
        s_water.foamReadInit = false;
        ps2xSafeLog("[water] foamSim ok\n");
    }
    { // FEAT-T19: instanced splash droplet billboards
        const VkDescriptorSetLayoutBinding sb{0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr};
        const VkDescriptorSetLayoutCreateInfo sdci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 1, &sb};
        if (vkCreateDescriptorSetLayout(s_vk.device, &sdci, nullptr, &s_water.splashSetLayout) != VK_SUCCESS)
            return failInit("splash set layout");
        const VkPushConstantRange spcr{VK_SHADER_STAGE_VERTEX_BIT, 0, 96u};
        const VkPipelineLayoutCreateInfo spci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &s_water.splashSetLayout, 1, &spcr};
        if (vkCreatePipelineLayout(s_vk.device, &spci, nullptr, &s_water.splashPipeLayout) != VK_SUCCESS)
            return failInit("splash pipeline layout");
        const VkDescriptorPoolSize sps{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, s_vk.framesInFlight};
        const VkDescriptorPoolCreateInfo sdpci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, s_vk.framesInFlight, 1, &sps};
        if (vkCreateDescriptorPool(s_vk.device, &sdpci, nullptr, &s_water.splashDescPool) != VK_SUCCESS)
            return failInit("splash descriptor pool");
        s_water.splashBufs.assign(s_vk.framesInFlight, BufferCopy{});
        s_water.splashSets.assign(s_vk.framesInFlight, VK_NULL_HANDLE);
        for (uint32_t f = 0; f < s_vk.framesInFlight; ++f)
        {
            if (!createHostBuffer(RdWaterVkState::kMaxSplash * sizeof(RdWaterVkState::SplashGpu),
                                  VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, s_water.splashBufs[f]) ||
                !s_water.splashBufs[f].mapped || s_water.splashBufs[f].buffer == VK_NULL_HANDLE) // FEAT-T26
                return failInit("splash buffer");
            VkDescriptorSetAllocateInfo sdsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            sdsai.descriptorPool = s_water.splashDescPool;
            sdsai.descriptorSetCount = 1u;
            sdsai.pSetLayouts = &s_water.splashSetLayout;
            if (vkAllocateDescriptorSets(s_vk.device, &sdsai, &s_water.splashSets[f]) != VK_SUCCESS)
                return failInit("splash descriptor set");
            const VkDescriptorBufferInfo sbi{s_water.splashBufs[f].buffer, 0, VK_WHOLE_SIZE};
            const VkWriteDescriptorSet sw{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.splashSets[f], 0, 0, 1,
                                          VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &sbi, nullptr};
            vkUpdateDescriptorSets(s_vk.device, 1, &sw, 0, nullptr);
        }
        const VkShaderModule sVert = createShaderModuleFromFile(shaderDir / "water_splash.vert.spv");
        const VkShaderModule sFrag = createShaderModuleFromFile(shaderDir / "water_splash.frag.spv");
        const VkSampleCountFlagBits splashMsaa = useMsaa ? s_vk.msaaSamples : VK_SAMPLE_COUNT_1_BIT; // FEAT-T20
        bool sOk = (sVert != VK_NULL_HANDLE && sFrag != VK_NULL_HANDLE) &&
                   buildPipe(sVert, sFrag, s_water.splashPipeLayout, VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_D32_SFLOAT,
                             splashMsaa, false, 2, s_water.splashPipeline);
        if (sVert != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, sVert, nullptr);
        if (sFrag != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, sFrag, nullptr);
        if (!sOk)
            return failInit("splash pipeline");
        ps2xSafeLog("[water] splash buffer ok\n"); // FEAT-T26
    }
    { // FEAT-T21: 3-cascade 128x128 RGBA16F FFT ocean textures + repeat linear sampler
        VkSamplerCreateInfo sci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        sci.magFilter = VK_FILTER_LINEAR;
        sci.minFilter = VK_FILTER_LINEAR;
        sci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        sci.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        sci.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        if (vkCreateSampler(s_vk.device, &sci, nullptr, &s_water.oceanSampler) != VK_SUCCESS)
            return failInit("ocean sampler");
        const VkDeviceSize oceanBytes = static_cast<VkDeviceSize>(RdWaterVkState::kOceanN) * RdWaterVkState::kOceanN * 4u * sizeof(uint16_t);
        for (uint32_t ci = 0; ci < RdWaterVkState::kOceanCascades; ++ci)
        {
            if (!createImageAndView(RdWaterVkState::kOceanN, RdWaterVkState::kOceanN,
                                    VK_FORMAT_R16G16B16A16_SFLOAT, VK_SAMPLE_COUNT_1_BIT,
                                    VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                    VK_IMAGE_ASPECT_COLOR_BIT, s_water.oceanImg[ci], s_water.oceanMem[ci], s_water.oceanView[ci]) ||
                !createHostBuffer(oceanBytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, s_water.oceanStaging[ci]) ||
                !s_water.oceanStaging[ci].mapped || s_water.oceanStaging[ci].buffer == VK_NULL_HANDLE) // FEAT-T26
                return failInit("ocean textures/staging");
            std::memset(s_water.oceanStaging[ci].mapped, 0, static_cast<size_t>(oceanBytes)); // FEAT-T26
            s_water.oceanInit[ci] = false;
        }
        ps2xSafeLog("[water] ocean init N=%u cascades=%u ok\n", RdWaterVkState::kOceanN, RdWaterVkState::kOceanCascades); // FEAT-T26
    }
    { // FEAT-T30: 1024x1024 RGBA16F obstacle/energy texture + clamp linear sampler
        VkSamplerCreateInfo sci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        sci.magFilter = VK_FILTER_LINEAR;
        sci.minFilter = VK_FILTER_LINEAR;
        sci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        sci.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sci.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        if (vkCreateSampler(s_vk.device, &sci, nullptr, &s_water.obstSampler) != VK_SUCCESS)
            return failInit("obst sampler");
        const VkDeviceSize obstBytes = static_cast<VkDeviceSize>(RdWaterVkState::kObstSize) * RdWaterVkState::kObstSize * 4u * sizeof(uint16_t);
        if (!createImageAndView(RdWaterVkState::kObstSize, RdWaterVkState::kObstSize,
                                VK_FORMAT_R16G16B16A16_SFLOAT, VK_SAMPLE_COUNT_1_BIT,
                                VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                VK_IMAGE_ASPECT_COLOR_BIT, s_water.obstImg, s_water.obstMem, s_water.obstView) ||
            !createHostBuffer(obstBytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, s_water.obstStaging) ||
            !s_water.obstStaging.mapped || s_water.obstStaging.buffer == VK_NULL_HANDLE)
            return failInit("obst texture/staging");
        std::memset(s_water.obstStaging.mapped, 0, static_cast<size_t>(obstBytes));
        s_water.obstInit = false;
    }
    s_water.surfReady = true; // FEAT-T26: only mark ready once every resource succeeds
    return true;
}

bool waterEnsureSparkleTex() // FEAT-WATER2b
{
    if (s_water.sparkleUploaded && s_water.sparkleView != VK_NULL_HANDLE)
        return true;

    constexpr uint32_t S = RdWaterVkState::kSparkleSize;
    constexpr uint32_t M = RdWaterVkState::kSparkleMips;
    constexpr int kCells = 10;

    if (s_water.sparkleImg == VK_NULL_HANDLE)
    {
        VkImageCreateInfo ici{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ici.imageType = VK_IMAGE_TYPE_2D;
        ici.format = VK_FORMAT_R8_UNORM;
        ici.extent = {S, S, 1u};
        ici.mipLevels = M;
        ici.arrayLayers = 1u;
        ici.samples = VK_SAMPLE_COUNT_1_BIT;
        ici.tiling = VK_IMAGE_TILING_OPTIMAL;
        ici.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        ici.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        if (vkCreateImage(s_vk.device, &ici, nullptr, &s_water.sparkleImg) != VK_SUCCESS)
            return false;

        VkMemoryRequirements req{};
        vkGetImageMemoryRequirements(s_vk.device, s_water.sparkleImg, &req);
        const uint32_t memType = findMemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (memType == UINT32_MAX)
            return false;
        VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        mai.allocationSize = req.size;
        mai.memoryTypeIndex = memType;
        if (vkAllocateMemory(s_vk.device, &mai, nullptr, &s_water.sparkleMem) != VK_SUCCESS ||
            vkBindImageMemory(s_vk.device, s_water.sparkleImg, s_water.sparkleMem, 0) != VK_SUCCESS)
            return false;

        VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vci.image = s_water.sparkleImg;
        vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vci.format = VK_FORMAT_R8_UNORM;
        vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, M, 0u, 1u};
        if (vkCreateImageView(s_vk.device, &vci, nullptr, &s_water.sparkleView) != VK_SUCCESS)
            return false;
    }

    // Deterministic jittered 10x10 tileable Voronoi seeds
    float seedX[kCells * kCells];
    float seedY[kCells * kCells];
    for (int cy = 0; cy < kCells; ++cy)
    {
        for (int cx = 0; cx < kCells; ++cx)
        {
            uint32_t h1 = static_cast<uint32_t>(cx * 374761393u + cy * 668265263u + 0x9e3779b9u);
            h1 = (h1 ^ (h1 >> 13u)) * 1274126177u;
            h1 ^= (h1 >> 16u);
            uint32_t h2 = static_cast<uint32_t>(cx * 2246822519u + cy * 3266489917u + 0x7f4a7c15u);
            h2 = (h2 ^ (h2 >> 13u)) * 668265263u;
            h2 ^= (h2 >> 16u);
            const float jx = 0.12f + 0.76f * (static_cast<float>(h1 & 0xFFFFu) / 65535.0f);
            const float jy = 0.12f + 0.76f * (static_cast<float>(h2 & 0xFFFFu) / 65535.0f);
            seedX[cy * kCells + cx] = static_cast<float>(cx) + jx;
            seedY[cy * kCells + cx] = static_cast<float>(cy) + jy;
        }
    }

    size_t totalBytes = 0;
    for (uint32_t m = 0; m < M; ++m)
    {
        const uint32_t dim = std::max(1u, S >> m);
        totalBytes += static_cast<size_t>(dim) * dim;
    }
    BufferCopy staging{};
    if (!createHostBuffer(static_cast<VkDeviceSize>(totalBytes), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, staging) || !staging.mapped)
    {
        enhDestroyBuffer(staging);
        return false;
    }

    uint8_t *dst = static_cast<uint8_t *>(staging.mapped);
    for (uint32_t y = 0; y < S; ++y)
    {
        const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(S) * static_cast<float>(kCells);
        const int iy = static_cast<int>(std::floor(v));
        for (uint32_t x = 0; x < S; ++x)
        {
            const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(S) * static_cast<float>(kCells);
            const int ix = static_cast<int>(std::floor(u));

            float bestD2 = 1e30f;
            float r1x = 0.0f, r1y = 0.0f;
            int bestGx = ix, bestGy = iy;
            for (int dy = -2; dy <= 2; ++dy)
            {
                const int gy = iy + dy;
                const int cy = ((gy % kCells) + kCells) % kCells;
                for (int dx = -2; dx <= 2; ++dx)
                {
                    const int gx = ix + dx;
                    const int cx = ((gx % kCells) + kCells) % kCells;
                    const float rx = (seedX[cy * kCells + cx] + static_cast<float>(gx - cx)) - u;
                    const float ry = (seedY[cy * kCells + cx] + static_cast<float>(gy - cy)) - v;
                    const float d2 = rx * rx + ry * ry;
                    if (d2 < bestD2)
                    {
                        bestD2 = d2;
                        r1x = rx;
                        r1y = ry;
                        bestGx = gx;
                        bestGy = gy;
                    }
                }
            }

            float minEdge = 10.0f;
            for (int dy = -2; dy <= 2; ++dy)
            {
                const int gy = iy + dy;
                const int cy = ((gy % kCells) + kCells) % kCells;
                for (int dx = -2; dx <= 2; ++dx)
                {
                    const int gx = ix + dx;
                    if (gx == bestGx && gy == bestGy)
                        continue;
                    const int cx = ((gx % kCells) + kCells) % kCells;
                    const float r2x = (seedX[cy * kCells + cx] + static_cast<float>(gx - cx)) - u;
                    const float r2y = (seedY[cy * kCells + cx] + static_cast<float>(gy - cy)) - v;
                    const float ex = r2x - r1x;
                    const float ey = r2y - r1y;
                    const float len = std::sqrt(ex * ex + ey * ey);
                    if (len > 1e-6f)
                    {
                        const float mx = 0.5f * (r1x + r2x);
                        const float my = 0.5f * (r1y + r2y);
                        const float edgeDist = (mx * ex + my * ey) / len;
                        if (edgeDist < minEdge)
                            minEdge = edgeDist;
                    }
                }
            }

            const float t = std::clamp((0.085f - minEdge) / (0.085f - 0.015f), 0.0f, 1.0f);
            const float val = t * t * (3.0f - 2.0f * t);
            dst[y * S + x] = static_cast<uint8_t>(std::clamp(std::lround(val * 255.0f), 0l, 255l));
        }
    }

    VkBufferImageCopy regions[M]{};
    regions[0].bufferOffset = 0;
    regions[0].imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, 0u, 1u};
    regions[0].imageExtent = {S, S, 1u};

    size_t prevOff = 0;
    size_t curOff = static_cast<size_t>(S) * S;
    for (uint32_t m = 1; m < M; ++m)
    {
        const uint32_t pw = std::max(1u, S >> (m - 1u));
        const uint32_t ph = std::max(1u, S >> (m - 1u));
        const uint32_t cw = std::max(1u, S >> m);
        const uint32_t ch = std::max(1u, S >> m);
        const uint8_t *srcMip = dst + prevOff;
        uint8_t *dstMip = dst + curOff;
        for (uint32_t y = 0; y < ch; ++y)
        {
            const uint32_t y0 = std::min(ph - 1u, y * 2u);
            const uint32_t y1 = std::min(ph - 1u, y * 2u + 1u);
            for (uint32_t x = 0; x < cw; ++x)
            {
                const uint32_t x0 = std::min(pw - 1u, x * 2u);
                const uint32_t x1 = std::min(pw - 1u, x * 2u + 1u);
                const uint32_t sum = srcMip[y0 * pw + x0] + srcMip[y0 * pw + x1] +
                                     srcMip[y1 * pw + x0] + srcMip[y1 * pw + x1];
                dstMip[y * cw + x] = static_cast<uint8_t>((sum + 2u) >> 2u);
            }
        }
        regions[m].bufferOffset = static_cast<VkDeviceSize>(curOff);
        regions[m].imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, m, 0u, 1u};
        regions[m].imageExtent = {cw, ch, 1u};
        prevOff = curOff;
        curOff += static_cast<size_t>(cw) * ch;
    }

    imageBarrier(s_vk.cmd, s_water.sparkleImg, VK_IMAGE_ASPECT_COLOR_BIT, 0u, M,
                 VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                 VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    vkCmdCopyBufferToImage(s_vk.cmd, staging.buffer, s_water.sparkleImg,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, M, regions);
    imageBarrier(s_vk.cmd, s_water.sparkleImg, VK_IMAGE_ASPECT_COLOR_BIT, 0u, M,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

    s_water.retired.push_back(WaterRetiredRes{staging, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE,
                                              std::max(1u, s_vk.framesInFlight)});
    s_water.sparkleUploaded = true;
    return true;
}

bool waterEnsureWaveTex() // FEAT-WATER2c FEAT-WATER4b: 512x512 multi-octave tileable Perlin gradient noise
{
    if (s_water.waveUploaded && s_water.waveView != VK_NULL_HANDLE)
        return true;

    constexpr uint32_t S = RdWaterVkState::kWaveSize;
    constexpr uint32_t M = RdWaterVkState::kWaveMips;

    if (s_water.waveImg == VK_NULL_HANDLE)
    {
        VkImageCreateInfo ici{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ici.imageType = VK_IMAGE_TYPE_2D;
        ici.format = VK_FORMAT_R8G8_UNORM;
        ici.extent = {S, S, 1u};
        ici.mipLevels = M;
        ici.arrayLayers = 1u;
        ici.samples = VK_SAMPLE_COUNT_1_BIT;
        ici.tiling = VK_IMAGE_TILING_OPTIMAL;
        ici.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        ici.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        if (vkCreateImage(s_vk.device, &ici, nullptr, &s_water.waveImg) != VK_SUCCESS)
            return false;

        VkMemoryRequirements req{};
        vkGetImageMemoryRequirements(s_vk.device, s_water.waveImg, &req);
        const uint32_t memType = findMemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (memType == UINT32_MAX)
            return false;
        VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        mai.allocationSize = req.size;
        mai.memoryTypeIndex = memType;
        if (vkAllocateMemory(s_vk.device, &mai, nullptr, &s_water.waveMem) != VK_SUCCESS ||
            vkBindImageMemory(s_vk.device, s_water.waveImg, s_water.waveMem, 0) != VK_SUCCESS)
            return false;

        VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vci.image = s_water.waveImg;
        vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vci.format = VK_FORMAT_R8G8_UNORM;
        vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, M, 0u, 1u};
        if (vkCreateImageView(s_vk.device, &vci, nullptr, &s_water.waveView) != VK_SUCCESS)
            return false;
    }

    size_t totalBytes = 0;
    for (uint32_t m = 0; m < M; ++m)
    {
        const uint32_t dim = std::max(1u, S >> m);
        totalBytes += static_cast<size_t>(dim) * dim * 2u;
    }
    BufferCopy staging{};
    if (!createHostBuffer(static_cast<VkDeviceSize>(totalBytes), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, staging) || !staging.mapped)
    {
        enhDestroyBuffer(staging);
        return false;
    }

    auto gradForCell = [](int cx, int cy, int period, uint32_t seed, float &gx, float &gy) {
        const int wx = ((cx % period) + period) % period;
        const int wy = ((cy % period) + period) % period;
        uint32_t h = static_cast<uint32_t>(wx * 374761393u + wy * 668265263u + seed);
        h = (h ^ (h >> 15u)) * 2246822519u;
        h ^= (h >> 13u);
        const float ang = static_cast<float>(h & 0xFFFFu) / 65536.0f * 6.2831853f;
        gx = std::cos(ang);
        gy = std::sin(ang);
    };
    auto perlinOctaveGrad = [&](float u01, float v01, int period, uint32_t seed, float &outGx, float &outGy) {
        const float x = u01 * static_cast<float>(period);
        const float y = v01 * static_cast<float>(period);
        const int ix = static_cast<int>(std::floor(x));
        const int iy = static_cast<int>(std::floor(y));
        const float fx = x - static_cast<float>(ix);
        const float fy = y - static_cast<float>(iy);
        const float ux = fx * fx * fx * (10.0f + fx * (-15.0f + 6.0f * fx));
        const float uy = fy * fy * fy * (10.0f + fy * (-15.0f + 6.0f * fy));
        const float dux = 30.0f * fx * fx * (1.0f - fx) * (1.0f - fx);
        const float duy = 30.0f * fy * fy * (1.0f - fy) * (1.0f - fy);

        float g00x, g00y, g10x, g10y, g01x, g01y, g11x, g11y;
        gradForCell(ix + 0, iy + 0, period, seed, g00x, g00y);
        gradForCell(ix + 1, iy + 0, period, seed, g10x, g10y);
        gradForCell(ix + 0, iy + 1, period, seed, g01x, g01y);
        gradForCell(ix + 1, iy + 1, period, seed, g11x, g11y);

        const float n00 = g00x * fx + g00y * fy;
        const float n10 = g10x * (fx - 1.0f) + g10y * fy;
        const float n01 = g01x * fx + g01y * (fy - 1.0f);
        const float n11 = g11x * (fx - 1.0f) + g11y * (fy - 1.0f);

        const float nx0 = n00 + ux * (n10 - n00);
        const float nx1 = n01 + ux * (n11 - n01);
        const float dnx0x = g00x + ux * (g10x - g00x) + dux * (n10 - n00);
        const float dnx1x = g01x + ux * (g11x - g01x) + dux * (n11 - n01);
        const float dnx0y = g00y + ux * (g10y - g00y);
        const float dnx1y = g01y + ux * (g11y - g01y);
        outGx = dnx0x + uy * (dnx1x - dnx0x);
        outGy = (dnx0y + uy * (dnx1y - dnx0y)) + duy * (nx1 - nx0);
    };

    uint8_t *dst = static_cast<uint8_t *>(staging.mapped);
    for (uint32_t y = 0; y < S; ++y)
    {
        const float v01 = (static_cast<float>(y) + 0.5f) / static_cast<float>(S);
        for (uint32_t x = 0; x < S; ++x)
        {
            const float u01 = (static_cast<float>(x) + 0.5f) / static_cast<float>(S);
            float gx0, gy0, gx1, gy1, gx2, gy2;
            perlinOctaveGrad(u01, v01, 8, 0x27d4eb2du, gx0, gy0);
            perlinOctaveGrad(u01, v01, 16, 0x9e3779b9u, gx1, gy1);
            perlinOctaveGrad(u01, v01, 32, 0x7f4a7c15u, gx2, gy2);
            const float gx = gx0 * 0.55f + gx1 * 0.30f + gx2 * 0.15f;
            const float gy = gy0 * 0.55f + gy1 * 0.30f + gy2 * 0.15f;

            const size_t idx = (static_cast<size_t>(y) * S + x) * 2u;
            dst[idx + 0u] = static_cast<uint8_t>(std::clamp(std::lround((0.5f + gx / 3.0f) * 255.0f), 0l, 255l));
            dst[idx + 1u] = static_cast<uint8_t>(std::clamp(std::lround((0.5f + gy / 3.0f) * 255.0f), 0l, 255l));
        }
    }

    VkBufferImageCopy regions[M]{};
    regions[0].bufferOffset = 0;
    regions[0].imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, 0u, 1u};
    regions[0].imageExtent = {S, S, 1u};

    size_t prevOff = 0;
    size_t curOff = static_cast<size_t>(S) * S * 2u;
    for (uint32_t m = 1; m < M; ++m)
    {
        const uint32_t pw = std::max(1u, S >> (m - 1u));
        const uint32_t ph = std::max(1u, S >> (m - 1u));
        const uint32_t cw = std::max(1u, S >> m);
        const uint32_t ch = std::max(1u, S >> m);
        const uint8_t *srcMip = dst + prevOff;
        uint8_t *dstMip = dst + curOff;
        for (uint32_t y = 0; y < ch; ++y)
        {
            const uint32_t y0 = std::min(ph - 1u, y * 2u);
            const uint32_t y1 = std::min(ph - 1u, y * 2u + 1u);
            for (uint32_t x = 0; x < cw; ++x)
            {
                const uint32_t x0 = std::min(pw - 1u, x * 2u);
                const uint32_t x1 = std::min(pw - 1u, x * 2u + 1u);
                for (uint32_t c = 0; c < 2u; ++c)
                {
                    const uint32_t sum = srcMip[(y0 * pw + x0) * 2u + c] + srcMip[(y0 * pw + x1) * 2u + c] +
                                         srcMip[(y1 * pw + x0) * 2u + c] + srcMip[(y1 * pw + x1) * 2u + c];
                    dstMip[(y * cw + x) * 2u + c] = static_cast<uint8_t>((sum + 2u) >> 2u);
                }
            }
        }
        regions[m].bufferOffset = static_cast<VkDeviceSize>(curOff);
        regions[m].imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, m, 0u, 1u};
        regions[m].imageExtent = {cw, ch, 1u};
        prevOff = curOff;
        curOff += static_cast<size_t>(cw) * ch * 2u;
    }

    imageBarrier(s_vk.cmd, s_water.waveImg, VK_IMAGE_ASPECT_COLOR_BIT, 0u, M,
                 VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                 VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    vkCmdCopyBufferToImage(s_vk.cmd, staging.buffer, s_water.waveImg,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, M, regions);
    imageBarrier(s_vk.cmd, s_water.waveImg, VK_IMAGE_ASPECT_COLOR_BIT, 0u, M,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

    s_water.retired.push_back(WaterRetiredRes{staging, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE,
                                              std::max(1u, s_vk.framesInFlight)});
    s_water.waveUploaded = true;
    return true;
}

// FEAT-T35: background-thread generator for 512x512 detail normal+variance & 1024x1024 Worley porous foam
struct WaterTexGenState
{
    std::mutex mtx;
    std::thread worker;
    std::atomic<bool> started{false};
    std::atomic<bool> stop{false};
    std::atomic<bool> ready{false};
    std::vector<uint8_t> detailBytes;
    std::vector<uint8_t> foamBytes;
};
WaterTexGenState s_waterTexGen;

void waterTexGenWorker()
{
    constexpr float kTwoPi = 6.28318530717958647692f;
    // 1. 512x512 detail normal + variance mip chain (2D radix-2 IFFT of random short-wave spectrum)
    {
        constexpr uint32_t S = RdWaterVkState::kDetailSize;
        constexpr uint32_t M = RdWaterVkState::kDetailMips;
        constexpr uint32_t kLog2 = 9u;
        std::vector<uint32_t> bitRev(S, 0u);
        for (uint32_t i = 0u; i < S; ++i)
        {
            uint32_t v = i, r = 0u;
            for (uint32_t b = 0u; b < kLog2; ++b) { r = (r << 1u) | (v & 1u); v >>= 1u; }
            bitRev[i] = r;
        }
        std::vector<std::vector<FftCpx>> tw(kLog2);
        for (uint32_t s = 0u; s < kLog2; ++s)
        {
            const uint32_t half = 1u << s;
            tw[s].resize(half);
            const float step = kTwoPi / static_cast<float>(half * 2u);
            for (uint32_t j = 0u; j < half; ++j)
                tw[s][j] = {std::cos(static_cast<float>(j) * step), std::sin(static_cast<float>(j) * step)};
        }
        auto ifft1D = [&](FftCpx *data, uint32_t stride) {
            std::vector<FftCpx> tmp(S);
            for (uint32_t i = 0u; i < S; ++i) tmp[i] = data[bitRev[i] * stride];
            for (uint32_t s = 0u; s < kLog2; ++s)
            {
                const uint32_t half = 1u << s, full = half * 2u;
                for (uint32_t k = 0u; k < S; k += full)
                {
                    for (uint32_t j = 0u; j < half; ++j)
                    {
                        const FftCpx &w = tw[s][j];
                        const FftCpx &b = tmp[k + j + half];
                        const FftCpx t{b.r * w.r - b.i * w.i, b.r * w.i + b.i * w.r};
                        const FftCpx a = tmp[k + j];
                        tmp[k + j] = {a.r + t.r, a.i + t.i};
                        tmp[k + j + half] = {a.r - t.r, a.i - t.i};
                    }
                }
            }
            for (uint32_t i = 0u; i < S; ++i) data[i * stride] = tmp[i];
        };

        std::vector<FftCpx> spec(static_cast<size_t>(S) * S, FftCpx{});
        for (uint32_t mz = 1u; mz < S; ++mz)
        {
            const int32_t nz = static_cast<int32_t>(mz) - static_cast<int32_t>(S / 2u);
            for (uint32_t mx = 1u; mx < S; ++mx)
            {
                const int32_t nx = static_cast<int32_t>(mx) - static_cast<int32_t>(S / 2u);
                const float k2 = static_cast<float>(nx * nx + nz * nz);
                const float k = std::sqrt(k2);
                if (k < 2.5f || k > 190.0f) continue;
                const float dirBias = 0.35f + 0.65f * (static_cast<float>(nx * nx) / k2);
                const float amp = 1.6f * std::sqrt(dirBias) / std::pow(k, 1.35f);
                uint32_t h0 = static_cast<uint32_t>(nx * 73856093 ^ nz * 19349663 ^ 0x9E3779B9u);
                h0 = (h0 ^ (h0 >> 13u)) * 1274126177u;
                const float u1 = std::max(static_cast<float>(h0 & 0xFFFFu) / 65536.0f, 1e-5f);
                const float u2 = static_cast<float>((h0 >> 16u) & 0xFFFFu) / 65536.0f;
                const float r = std::sqrt(-2.0f * std::log(u1)) * amp;
                const float ph = kTwoPi * u2;
                // Pack gx + i*gz: Re(IFFT(spec)) = gx, Im(IFFT(spec)) = gz
                const float c = r * std::cos(ph), s = r * std::sin(ph);
                const float gxR = -static_cast<float>(nx) * s;
                const float gxI = static_cast<float>(nx) * c;
                const float gzR = -static_cast<float>(nz) * s;
                const float gzI = static_cast<float>(nz) * c;
                spec[static_cast<size_t>(mz) * S + mx] = {gxR - gzI, gxI + gzR};
            }
        }
        if (s_waterTexGen.stop.load(std::memory_order_relaxed)) return;
        for (uint32_t y = 0u; y < S; ++y) ifft1D(&spec[static_cast<size_t>(y) * S], 1u);
        for (uint32_t x = 0u; x < S; ++x) ifft1D(&spec[x], S);

        std::vector<float> gx(static_cast<size_t>(S) * S);
        std::vector<float> gz(static_cast<size_t>(S) * S);
        std::vector<float> g2(static_cast<size_t>(S) * S);
        for (uint32_t y = 0u; y < S; ++y)
        {
            for (uint32_t x = 0u; x < S; ++x)
            {
                const float sign = ((x + y) & 1u) ? -1.0f : 1.0f;
                const size_t idx = static_cast<size_t>(y) * S + x;
                const float sx = std::clamp(spec[idx].r * sign * 0.08f, -0.95f, 0.95f);
                const float sz = std::clamp(spec[idx].i * sign * 0.08f, -0.95f, 0.95f);
                gx[idx] = sx;
                gz[idx] = sz;
                g2[idx] = sx * sx + sz * sz;
            }
        }

        size_t totalBytes = 0;
        for (uint32_t m = 0u; m < M; ++m)
        {
            const uint32_t dim = std::max(1u, S >> m);
            totalBytes += static_cast<size_t>(dim) * dim * 4u;
        }
        std::vector<uint8_t> out(totalBytes, 0u);
        size_t off = 0;
        for (uint32_t m = 0u; m < M; ++m)
        {
            const uint32_t dim = std::max(1u, S >> m);
            if (m > 0u)
            {
                const uint32_t pw = std::max(1u, S >> (m - 1u));
                std::vector<float> ngx(static_cast<size_t>(dim) * dim);
                std::vector<float> ngz(static_cast<size_t>(dim) * dim);
                std::vector<float> ng2(static_cast<size_t>(dim) * dim);
                for (uint32_t y = 0u; y < dim; ++y)
                {
                    const uint32_t y0 = std::min(pw - 1u, y * 2u), y1 = std::min(pw - 1u, y * 2u + 1u);
                    for (uint32_t x = 0u; x < dim; ++x)
                    {
                        const uint32_t x0 = std::min(pw - 1u, x * 2u), x1 = std::min(pw - 1u, x * 2u + 1u);
                        const size_t i00 = static_cast<size_t>(y0) * pw + x0, i10 = static_cast<size_t>(y0) * pw + x1;
                        const size_t i01 = static_cast<size_t>(y1) * pw + x0, i11 = static_cast<size_t>(y1) * pw + x1;
                        const size_t di = static_cast<size_t>(y) * dim + x;
                        ngx[di] = 0.25f * (gx[i00] + gx[i10] + gx[i01] + gx[i11]);
                        ngz[di] = 0.25f * (gz[i00] + gz[i10] + gz[i01] + gz[i11]);
                        ng2[di] = 0.25f * (g2[i00] + g2[i10] + g2[i01] + g2[i11]);
                    }
                }
                gx = std::move(ngx); gz = std::move(ngz); g2 = std::move(ng2);
            }
            for (size_t i = 0u; i < static_cast<size_t>(dim) * dim; ++i)
            {
                const float var = std::clamp((g2[i] - (gx[i] * gx[i] + gz[i] * gz[i])) * 2.5f, 0.0f, 1.0f);
                out[off + i * 4u + 0u] = static_cast<uint8_t>(std::round(std::clamp(gx[i] * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f));
                out[off + i * 4u + 1u] = static_cast<uint8_t>(std::round(std::clamp(gz[i] * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f));
                out[off + i * 4u + 2u] = static_cast<uint8_t>(std::round(var * 255.0f));
                out[off + i * 4u + 3u] = 255u;
            }
            off += static_cast<size_t>(dim) * dim * 4u;
        }
        std::lock_guard<std::mutex> lk(s_waterTexGen.mtx);
        s_waterTexGen.detailBytes = std::move(out);
    }

    if (s_waterTexGen.stop.load(std::memory_order_relaxed)) return;

    // 2. 1024x1024 multi-octave tileable Worley porous foam texture (cloudy clumps + holes + stringy lace)
    {
        constexpr uint32_t S = RdWaterVkState::kFoamTexSize;
        constexpr uint32_t M = RdWaterVkState::kFoamTexMips;
        auto worleyOct = [](float u, float v, int period, uint32_t seed, float &outD1, float &outEdge) {
            const float x = u * static_cast<float>(period);
            const float y = v * static_cast<float>(period);
            const int ix = static_cast<int>(std::floor(x));
            const int iy = static_cast<int>(std::floor(y));
            float d1 = 1e9f, d2 = 1e9f;
            for (int oy = -1; oy <= 1; ++oy)
            {
                const int cy = ((iy + oy) % period + period) % period;
                for (int ox = -1; ox <= 1; ++ox)
                {
                    const int cx = ((ix + ox) % period + period) % period;
                    uint32_t h = static_cast<uint32_t>(cx * 374761393u + cy * 668265263u + seed);
                    h = (h ^ (h >> 13u)) * 1274126177u;
                    const float px = static_cast<float>(ix + ox) + static_cast<float>(h & 0xFFFFu) / 65536.0f;
                    const float py = static_cast<float>(iy + oy) + static_cast<float>((h >> 16u) & 0xFFFFu) / 65536.0f;
                    const float dx = px - x, dy = py - y;
                    const float d = std::sqrt(dx * dx + dy * dy);
                    if (d < d1) { d2 = d1; d1 = d; }
                    else if (d < d2) { d2 = d; }
                }
            }
            outD1 = d1;
            outEdge = d2 - d1;
        };

        size_t totalBytes = 0;
        for (uint32_t m = 0u; m < M; ++m)
        {
            const uint32_t dim = std::max(1u, S >> m);
            totalBytes += static_cast<size_t>(dim) * dim * 2u; // FEAT-T55: RG8 (R=equalized coverage, G=porous Worley structure)
        }
        std::vector<uint8_t> out(totalBytes, 0u);
        const float invS = 1.0f / static_cast<float>(S);
        for (uint32_t y = 0u; y < S; ++y)
        {
            if ((y & 31u) == 0u && s_waterTexGen.stop.load(std::memory_order_relaxed)) return;
            const float v = (static_cast<float>(y) + 0.5f) * invS;
            for (uint32_t x = 0u; x < S; ++x)
            {
                const float u = (static_cast<float>(x) + 0.5f) * invS;
                float dA, eA, dB, eB, dC, eC, dD, eD;
                worleyOct(u, v, 8, 0x1111u, dA, eA);
                worleyOct(u, v, 20, 0x2222u, dB, eB);
                worleyOct(u, v, 48, 0x3333u, dC, eC);
                worleyOct(u, v, 110, 0x4444u, dD, eD);

                const float clump = std::clamp(1.0f - dA * 1.15f, 0.0f, 1.0f);
                const float poresB = std::clamp((dB - 0.12f) * 1.8f, 0.0f, 1.0f);
                const float poresC = std::clamp((dC - 0.14f) * 1.9f, 0.0f, 1.0f);
                const float laceC = std::clamp(1.0f - eC * 5.0f, 0.0f, 1.0f);
                const float laceD = std::clamp(1.0f - eD * 4.5f, 0.0f, 1.0f);
                const float val = std::clamp(clump * 0.40f + poresB * 0.25f + poresC * 0.20f + laceC * 0.32f + laceD * 0.22f, 0.0f, 1.0f);

                // FEAT-T55: G channel = porous structure (Worley cell borders F2-F1 + round holes)
                const float holeB = std::clamp((dB - 0.18f) * 3.5f, 0.0f, 1.0f);
                const float holeC = std::clamp((dC - 0.16f) * 3.2f, 0.0f, 1.0f);
                const float rim = std::clamp(laceC * 0.62f + laceD * 0.48f, 0.0f, 1.0f);
                const float structVal = std::clamp(rim * 0.72f + (holeB * 0.55f + holeC * 0.45f) * 0.55f, 0.0f, 1.0f);

                const size_t idx2 = (static_cast<size_t>(y) * S + x) * 2u;
                out[idx2 + 0u] = static_cast<uint8_t>(std::round(val * 255.0f));
                out[idx2 + 1u] = static_cast<uint8_t>(std::round(structVal * 255.0f));
            }
        }
        // FEAT-T52: histogram-equalise mip 0 R channel so values are uniformly distributed 0..1
        uint32_t hist[256] = {};
        const size_t nPix = static_cast<size_t>(S) * S;
        for (size_t i = 0; i < nPix; ++i)
            ++hist[out[i * 2u + 0u]];
        uint32_t cdf[256] = {};
        uint32_t runSum = 0u;
        for (int b = 0; b < 256; ++b)
        {
            runSum += hist[b];
            cdf[b] = runSum;
        }
        const float invPix = 255.0f / static_cast<float>(nPix);
        for (size_t i = 0; i < nPix; ++i)
            out[i * 2u + 0u] = static_cast<uint8_t>(std::clamp(std::round(static_cast<float>(cdf[out[i * 2u + 0u]]) * invPix), 0.0f, 255.0f));
        size_t prevOff = 0;
        size_t curOff = static_cast<size_t>(S) * S * 2u;
        for (uint32_t m = 1u; m < M; ++m)
        {
            const uint32_t pw = std::max(1u, S >> (m - 1u));
            const uint32_t ph = pw;
            const uint32_t cw = std::max(1u, S >> m);
            const uint32_t ch = cw;
            const uint8_t *src = out.data() + prevOff;
            uint8_t *dst = out.data() + curOff;
            for (uint32_t y = 0u; y < ch; ++y)
            {
                const uint32_t y0 = std::min(ph - 1u, y * 2u), y1 = std::min(ph - 1u, y * 2u + 1u);
                for (uint32_t x = 0u; x < cw; ++x)
                {
                    const uint32_t x0 = std::min(pw - 1u, x * 2u), x1 = std::min(pw - 1u, x * 2u + 1u);
                    for (uint32_t c = 0u; c < 2u; ++c)
                    {
                        const uint32_t sum = src[(y0 * pw + x0) * 2u + c] + src[(y0 * pw + x1) * 2u + c] +
                                             src[(y1 * pw + x0) * 2u + c] + src[(y1 * pw + x1) * 2u + c];
                        dst[(y * cw + x) * 2u + c] = static_cast<uint8_t>((sum + 2u) >> 2u);
                    }
                }
            }
            prevOff = curOff;
            curOff += static_cast<size_t>(cw) * ch * 2u;
        }
        std::lock_guard<std::mutex> lk(s_waterTexGen.mtx);
        s_waterTexGen.foamBytes = std::move(out);
    }
    s_waterTexGen.ready.store(true, std::memory_order_release);
}

void waterTexGenStopWorker()
{
    s_waterTexGen.stop.store(true, std::memory_order_relaxed);
    std::thread toJoin;
    {
        std::lock_guard<std::mutex> lk(s_waterTexGen.mtx);
        if (s_waterTexGen.worker.joinable())
            toJoin = std::move(s_waterTexGen.worker);
    }
    if (toJoin.joinable())
        toJoin.join();
}

bool waterEnsureDetailAndFoamTex() // FEAT-T35
{
    auto ensureMipImg = [&](uint32_t S, uint32_t M, VkFormat fmt, VkImage &img, VkDeviceMemory &mem, VkImageView &view) -> bool {
        if (img != VK_NULL_HANDLE && view != VK_NULL_HANDLE)
            return true;
        VkImageCreateInfo ici{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ici.imageType = VK_IMAGE_TYPE_2D; ici.format = fmt; ici.extent = {S, S, 1u};
        ici.mipLevels = M; ici.arrayLayers = 1u; ici.samples = VK_SAMPLE_COUNT_1_BIT;
        ici.tiling = VK_IMAGE_TILING_OPTIMAL;
        ici.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        ici.sharingMode = VK_SHARING_MODE_EXCLUSIVE; ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        if (vkCreateImage(s_vk.device, &ici, nullptr, &img) != VK_SUCCESS)
            return false;
        VkMemoryRequirements req{};
        vkGetImageMemoryRequirements(s_vk.device, img, &req);
        const uint32_t memType = findMemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (memType == UINT32_MAX) return false;
        VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        mai.allocationSize = req.size; mai.memoryTypeIndex = memType;
        if (vkAllocateMemory(s_vk.device, &mai, nullptr, &mem) != VK_SUCCESS ||
            vkBindImageMemory(s_vk.device, img, mem, 0) != VK_SUCCESS)
            return false;
        VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vci.image = img; vci.viewType = VK_IMAGE_VIEW_TYPE_2D; vci.format = fmt; // FEAT-T36
        vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, M, 0u, 1u};
        return vkCreateImageView(s_vk.device, &vci, nullptr, &view) == VK_SUCCESS;
    };

    if (!ensureMipImg(RdWaterVkState::kDetailSize, RdWaterVkState::kDetailMips, VK_FORMAT_R8G8B8A8_UNORM,
                      s_water.detailImg, s_water.detailMem, s_water.detailView) ||
        !ensureMipImg(RdWaterVkState::kFoamTexSize, RdWaterVkState::kFoamTexMips, VK_FORMAT_R8G8_UNORM,
                      s_water.foamTexImg, s_water.foamTexMem, s_water.foamTexView)) // FEAT-T55
        return false;

    if (!s_waterTexGen.started.exchange(true, std::memory_order_acq_rel))
    {
        s_waterTexGen.stop.store(false, std::memory_order_relaxed);
        s_waterTexGen.ready.store(false, std::memory_order_relaxed);
        std::lock_guard<std::mutex> lk(s_waterTexGen.mtx);
        s_waterTexGen.worker = std::thread(waterTexGenWorker);
    }

    if (!s_water.detailFallbackInit && s_vk.cmd != VK_NULL_HANDLE)
    {
        imageBarrier(s_vk.cmd, s_water.detailImg, VK_IMAGE_ASPECT_COLOR_BIT, 0u, RdWaterVkState::kDetailMips,
                     VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        const VkClearColorValue neutral{{0.5f, 0.5f, 0.0f, 1.0f}};
        const VkImageSubresourceRange sub{VK_IMAGE_ASPECT_COLOR_BIT, 0u, RdWaterVkState::kDetailMips, 0u, 1u};
        vkCmdClearColorImage(s_vk.cmd, s_water.detailImg, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &neutral, 1, &sub);
        imageBarrier(s_vk.cmd, s_water.detailImg, VK_IMAGE_ASPECT_COLOR_BIT, 0u, RdWaterVkState::kDetailMips,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        s_water.detailFallbackInit = true;
    }
    if (!s_water.foamTexFallbackInit && s_vk.cmd != VK_NULL_HANDLE)
    {
        imageBarrier(s_vk.cmd, s_water.foamTexImg, VK_IMAGE_ASPECT_COLOR_BIT, 0u, RdWaterVkState::kFoamTexMips,
                     VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        const VkClearColorValue zero{{0.0f, 0.0f, 0.0f, 0.0f}};
        const VkImageSubresourceRange sub{VK_IMAGE_ASPECT_COLOR_BIT, 0u, RdWaterVkState::kFoamTexMips, 0u, 1u};
        vkCmdClearColorImage(s_vk.cmd, s_water.foamTexImg, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &sub);
        imageBarrier(s_vk.cmd, s_water.foamTexImg, VK_IMAGE_ASPECT_COLOR_BIT, 0u, RdWaterVkState::kFoamTexMips,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        s_water.foamTexFallbackInit = true;
    }

    if ((!s_water.detailUploaded || !s_water.foamTexUploaded) && s_waterTexGen.ready.load(std::memory_order_acquire) && s_vk.cmd != VK_NULL_HANDLE)
    {
        std::vector<uint8_t> dBytes, fBytes;
        {
            std::lock_guard<std::mutex> lk(s_waterTexGen.mtx);
            dBytes = std::move(s_waterTexGen.detailBytes);
            fBytes = std::move(s_waterTexGen.foamBytes);
        }
        auto uploadMips = [&](VkImage img, uint32_t S, uint32_t M, uint32_t bpp, const std::vector<uint8_t> &bytes) -> bool {
            if (bytes.empty()) return false;
            BufferCopy stg{};
            if (!createHostBuffer(static_cast<VkDeviceSize>(bytes.size()), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, stg) || !stg.mapped)
            {
                enhDestroyBuffer(stg);
                return false;
            }
            std::memcpy(stg.mapped, bytes.data(), bytes.size());
            std::vector<VkBufferImageCopy> regs(M);
            size_t off = 0;
            for (uint32_t m = 0u; m < M; ++m)
            {
                const uint32_t dim = std::max(1u, S >> m);
                regs[m].bufferOffset = static_cast<VkDeviceSize>(off);
                regs[m].imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, m, 0u, 1u};
                regs[m].imageExtent = {dim, dim, 1u};
                off += static_cast<size_t>(dim) * dim * bpp;
            }
            imageBarrier(s_vk.cmd, img, VK_IMAGE_ASPECT_COLOR_BIT, 0u, M,
                         VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                         VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            vkCmdCopyBufferToImage(s_vk.cmd, stg.buffer, img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, M, regs.data());
            imageBarrier(s_vk.cmd, img, VK_IMAGE_ASPECT_COLOR_BIT, 0u, M,
                         VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                         VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            s_water.retired.push_back(WaterRetiredRes{stg, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, std::max(1u, s_vk.framesInFlight)});
            return true;
        };
        if (!s_water.detailUploaded && uploadMips(s_water.detailImg, RdWaterVkState::kDetailSize, RdWaterVkState::kDetailMips, 4u, dBytes))
            s_water.detailUploaded = true;
        if (!s_water.foamTexUploaded && uploadMips(s_water.foamTexImg, RdWaterVkState::kFoamTexSize, RdWaterVkState::kFoamTexMips, 2u, fBytes)) // FEAT-T55
            s_water.foamTexUploaded = true;
        if (ps2xReadyLogEnabled() && s_water.detailUploaded && s_water.foamTexUploaded) // PROBE-T100
        {
            static uint64_t s_readyWaterTexSeq = 0;
            const uint64_t rseq = ps2xReadyStageSeq();
            if (rseq != 0 && rseq != s_readyWaterTexSeq)
            {
                s_readyWaterTexSeq = rseq;
                ps2xReadyLog(nullptr, "ready", "item=water_tex");
            }
        }
    }
    return true;
}

void waterDestroy()
{
    s_waterBuildGen.fetch_add(1u); // FEAT-WATER3e FEAT-WATER3f
    if (s_waterBuildThread.joinable())
        s_waterBuildThread.join();
    {
        std::lock_guard<std::mutex> lk(s_waterBuildMtx);
        s_waterCompletedBuild = WaterPendingMapBuild{};
    }
    if (s_vk.device == VK_NULL_HANDLE)
        return;
    waterRetireGeometry();
    for (WaterRetiredRes &rb : s_water.retired)
    {
        enhDestroyBuffer(rb.buf);
        if (rb.view != VK_NULL_HANDLE) vkDestroyImageView(s_vk.device, rb.view, nullptr);
        if (rb.image != VK_NULL_HANDLE) vkDestroyImage(s_vk.device, rb.image, nullptr);
        if (rb.mem != VK_NULL_HANDLE) vkFreeMemory(s_vk.device, rb.mem, nullptr);
    }
    s_water.retired.clear();
    if (s_water.pipeline != VK_NULL_HANDLE) vkDestroyPipeline(s_vk.device, s_water.pipeline, nullptr);
    if (s_water.pipeLayout != VK_NULL_HANDLE) vkDestroyPipelineLayout(s_vk.device, s_water.pipeLayout, nullptr);
    if (s_water.descPool != VK_NULL_HANDLE) vkDestroyDescriptorPool(s_vk.device, s_water.descPool, nullptr);
    if (s_water.setLayout != VK_NULL_HANDLE) vkDestroyDescriptorSetLayout(s_vk.device, s_water.setLayout, nullptr);
    for (BufferCopy &b : s_water.ubos)
        enhDestroyBuffer(b);
    waterDestroySurfacePass();
    if (s_water.sparkleView != VK_NULL_HANDLE) vkDestroyImageView(s_vk.device, s_water.sparkleView, nullptr);
    if (s_water.sparkleImg != VK_NULL_HANDLE) vkDestroyImage(s_vk.device, s_water.sparkleImg, nullptr);
    if (s_water.sparkleMem != VK_NULL_HANDLE) vkFreeMemory(s_vk.device, s_water.sparkleMem, nullptr);
    if (s_water.waveView != VK_NULL_HANDLE) vkDestroyImageView(s_vk.device, s_water.waveView, nullptr);
    if (s_water.waveImg != VK_NULL_HANDLE) vkDestroyImage(s_vk.device, s_water.waveImg, nullptr);
    if (s_water.waveMem != VK_NULL_HANDLE) vkFreeMemory(s_vk.device, s_water.waveMem, nullptr);
    waterTexGenStopWorker(); // FEAT-T35
    if (s_water.detailView != VK_NULL_HANDLE) vkDestroyImageView(s_vk.device, s_water.detailView, nullptr);
    if (s_water.detailImg != VK_NULL_HANDLE) vkDestroyImage(s_vk.device, s_water.detailImg, nullptr);
    if (s_water.detailMem != VK_NULL_HANDLE) vkFreeMemory(s_vk.device, s_water.detailMem, nullptr);
    if (s_water.foamTexView != VK_NULL_HANDLE) vkDestroyImageView(s_vk.device, s_water.foamTexView, nullptr);
    if (s_water.foamTexImg != VK_NULL_HANDLE) vkDestroyImage(s_vk.device, s_water.foamTexImg, nullptr);
    if (s_water.foamTexMem != VK_NULL_HANDLE) vkFreeMemory(s_vk.device, s_water.foamTexMem, nullptr);
    if (s_water.anisoRepeatSampler != VK_NULL_HANDLE) vkDestroySampler(s_vk.device, s_water.anisoRepeatSampler, nullptr);
    s_water = RdWaterVkState{};
}

void waterDraw(const RdEnhanceFrame &frame, bool useMsaa) // FEAT-WATER2
{
    waterTickRetired();
    const RdEnhanceSettings settings = ps2xEnhanceSettings();
    const bool debugShore = (ps2xEnhanceDebugView() == 11); // FEAT-WATER3b
    if (!settings.water.on && !debugShore)
        return;
    const std::string stage = ps2xEnhanceStageName();
    if (stage.empty())
        return;

    waterEnsureGeometry();
    if (s_water.loadedObstStage != stage) // FEAT-T30 FEAT-T31: auto-load <zone>.water.ini on stage change
    {
        s_water.loadedObstStage = stage;
        waterObstaclesLoadForZone();
    }
    { // FEAT-WATER3e FEAT-WATER3f: pick up completed async seabed + shore distance map build
        WaterPendingMapBuild readyBuild;
        {
            std::lock_guard<std::mutex> lk(s_waterBuildMtx);
            if (s_waterCompletedBuild.ready && s_waterCompletedBuild.gen == s_waterBuildGen.load())
            {
                readyBuild = std::move(s_waterCompletedBuild);
                s_waterCompletedBuild = WaterPendingMapBuild{};
            }
        }
        if (readyBuild.ready)
        {
            constexpr uint32_t N = RdWaterVkState::kSeabedSize;
            const VkDeviceSize bytes = static_cast<VkDeviceSize>(N) * N * sizeof(float);
            s_water.seabedMinX = readyBuild.minX;
            s_water.seabedMinZ = readyBuild.minZ;
            s_water.seabedSpanX = readyBuild.spanX;
            s_water.seabedSpanZ = readyBuild.spanZ;
            if (createHostBuffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, s_water.pendingSeabedStaging) &&
                createImageAndView(N, N, VK_FORMAT_R32_SFLOAT, VK_SAMPLE_COUNT_1_BIT,
                                   VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                   VK_IMAGE_ASPECT_COLOR_BIT, s_water.seabedImg, s_water.seabedMem, s_water.seabedView))
            {
                if (s_water.pendingSeabedStaging.mapped)
                    std::memcpy(s_water.pendingSeabedStaging.mapped, readyBuild.sb.data(), static_cast<size_t>(bytes));
                s_water.pendingSeabedUpload = true;
            }
            if (createHostBuffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, s_water.pendingShoreStaging) &&
                createImageAndView(N, N, VK_FORMAT_R32_SFLOAT, VK_SAMPLE_COUNT_1_BIT,
                                   VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                   VK_IMAGE_ASPECT_COLOR_BIT, s_water.shoreImg, s_water.shoreMem, s_water.shoreView))
            {
                if (s_water.pendingShoreStaging.mapped)
                    std::memcpy(s_water.pendingShoreStaging.mapped, readyBuild.dist.data(), static_cast<size_t>(bytes));
                s_water.pendingShoreUpload = true;
            }
            if (createHostBuffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, s_water.pendingWaterHeightStaging) && // FEAT-WATER4c
                createImageAndView(N, N, VK_FORMAT_R32_SFLOAT, VK_SAMPLE_COUNT_1_BIT,
                                   VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                   VK_IMAGE_ASPECT_COLOR_BIT, s_water.waterHeightImg, s_water.waterHeightMem, s_water.waterHeightView))
            {
                if (s_water.pendingWaterHeightStaging.mapped)
                    std::memcpy(s_water.pendingWaterHeightStaging.mapped, readyBuild.wh.data(), static_cast<size_t>(bytes));
                s_water.pendingWaterHeightUpload = true;
            }
            if (createHostBuffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, s_water.pendingCoastTravelStaging) && // FEAT-T30
                createImageAndView(N, N, VK_FORMAT_R32_SFLOAT, VK_SAMPLE_COUNT_1_BIT,
                                   VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                   VK_IMAGE_ASPECT_COLOR_BIT, s_water.coastTravelImg, s_water.coastTravelMem, s_water.coastTravelView))
            {
                if (s_water.pendingCoastTravelStaging.mapped && !readyBuild.travel.empty())
                    std::memcpy(s_water.pendingCoastTravelStaging.mapped, readyBuild.travel.data(), static_cast<size_t>(bytes));
                s_water.pendingCoastTravelUpload = true;
            }
            s_water.cpuSb = std::move(readyBuild.sb); // FEAT-T30
            s_water.cpuWh = std::move(readyBuild.wh); // FEAT-T6
            s_water.cpuShoreDist = std::move(readyBuild.dist); // FEAT-T14
            ++s_water.mapBuildSeq; // FEAT-T30
            s_water.holdAppliedGen = readyBuild.scnGen; // FEAT-T104 FEAT-T108
            if (ps2xReadyLogEnabled()) // PROBE-T100
            {
                static uint64_t s_readyWaterMapSeq = 0;
                const uint64_t rseq = ps2xReadyStageSeq();
                if (rseq != 0 && rseq != s_readyWaterMapSeq)
                {
                    s_readyWaterMapSeq = rseq;
                    ps2xReadyLog(stage.c_str(), "ready", "item=water_map_applied gen=%llu",
                                 static_cast<unsigned long long>(readyBuild.gen));
                }
            }
        }
    }
    if (!s_water.hasWaterBounds || s_water.seabedView == VK_NULL_HANDLE ||
        s_water.shoreView == VK_NULL_HANDLE || s_water.waterHeightView == VK_NULL_HANDLE ||
        s_water.coastTravelView == VK_NULL_HANDLE)
        return;

    double m[4][4], inv[4][4];
    if (!enhBuildMatrices(frame, m, inv) || !(std::fabs(inv[3][2]) > 0.0) ||
        !(s_vk.enh3dViewport.width >= 1.0f) || !(s_vk.enh3dViewport.height >= 1.0f))
        return;
    if (!waterEnsureSurfacePass(useMsaa) || !waterEnsureDebugPipeline(useMsaa) ||
        !waterEnsureSparkleTex() || !waterEnsureWaveTex() || !waterEnsureDetailAndFoamTex()) // FEAT-T35
        return;

    perfHudWriteTimestamp(VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, kPerfTsWater0); // FEAT-WATER2b
    perfHudWriteTimestamp(VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, kPerfTsWaterSetup0); // FEAT-T68

    if (s_water.pendingSeabedUpload && s_water.seabedImg != VK_NULL_HANDLE)
    {
        imageBarrier(s_vk.cmd, s_water.seabedImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy reg{};
        reg.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        reg.imageExtent = {RdWaterVkState::kSeabedSize, RdWaterVkState::kSeabedSize, 1u};
        vkCmdCopyBufferToImage(s_vk.cmd, s_water.pendingSeabedStaging.buffer, s_water.seabedImg,
                               VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &reg);
        imageBarrier(s_vk.cmd, s_water.seabedImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        s_water.retired.push_back(WaterRetiredRes{s_water.pendingSeabedStaging, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE,
                                                  std::max(1u, s_vk.framesInFlight)});
        s_water.pendingSeabedStaging = BufferCopy{};
        s_water.pendingSeabedUpload = false;
    }
    if (s_water.pendingShoreUpload && s_water.shoreImg != VK_NULL_HANDLE) // FEAT-WATER3
    {
        imageBarrier(s_vk.cmd, s_water.shoreImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy reg{};
        reg.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        reg.imageExtent = {RdWaterVkState::kSeabedSize, RdWaterVkState::kSeabedSize, 1u};
        vkCmdCopyBufferToImage(s_vk.cmd, s_water.pendingShoreStaging.buffer, s_water.shoreImg,
                               VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &reg);
        imageBarrier(s_vk.cmd, s_water.shoreImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        s_water.retired.push_back(WaterRetiredRes{s_water.pendingShoreStaging, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE,
                                                  std::max(1u, s_vk.framesInFlight)});
        s_water.pendingShoreStaging = BufferCopy{};
        s_water.pendingShoreUpload = false;
    }
    if (s_water.pendingWaterHeightUpload && s_water.waterHeightImg != VK_NULL_HANDLE) // FEAT-WATER4c
    {
        imageBarrier(s_vk.cmd, s_water.waterHeightImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy reg{};
        reg.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        reg.imageExtent = {RdWaterVkState::kSeabedSize, RdWaterVkState::kSeabedSize, 1u};
        vkCmdCopyBufferToImage(s_vk.cmd, s_water.pendingWaterHeightStaging.buffer, s_water.waterHeightImg,
                               VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &reg);
        imageBarrier(s_vk.cmd, s_water.waterHeightImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        s_water.retired.push_back(WaterRetiredRes{s_water.pendingWaterHeightStaging, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE,
                                                  std::max(1u, s_vk.framesInFlight)});
        s_water.pendingWaterHeightStaging = BufferCopy{};
        s_water.pendingWaterHeightUpload = false;
    }
    if (s_water.pendingCoastTravelUpload && s_water.coastTravelImg != VK_NULL_HANDLE) // FEAT-T30
    {
        imageBarrier(s_vk.cmd, s_water.coastTravelImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy reg{};
        reg.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        reg.imageExtent = {RdWaterVkState::kSeabedSize, RdWaterVkState::kSeabedSize, 1u};
        vkCmdCopyBufferToImage(s_vk.cmd, s_water.pendingCoastTravelStaging.buffer, s_water.coastTravelImg,
                               VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &reg);
        imageBarrier(s_vk.cmd, s_water.coastTravelImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        s_water.retired.push_back(WaterRetiredRes{s_water.pendingCoastTravelStaging, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE,
                                                  std::max(1u, s_vk.framesInFlight)});
        s_water.pendingCoastTravelStaging = BufferCopy{};
        s_water.pendingCoastTravelUpload = false;
    }

    if (!s_water.hasStartTp)
    {
        s_water.startTp = std::chrono::steady_clock::now();
        s_water.hasStartTp = true;
    }
    const float timeSec = std::chrono::duration<float>(std::chrono::steady_clock::now() - s_water.startTp).count();

    // 1. Copy scene colour (before water) into s_enh.copyImage
    const VkImage srcImage = useMsaa ? s_vk.resolveImage : s_vk.colorImage;
    VkImageLayout &srcLayout = useMsaa ? s_vk.resolveLayout : s_vk.colorLayout;
    enhColorToTransferSrc(srcImage, srcLayout);
    imageBarrier(s_vk.cmd, s_enh.copyImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                 VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkImageCopy region{};
    region.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.extent = {s_vk.targetW, s_vk.targetH, 1u};
    vkCmdCopyImage(s_vk.cmd, srcImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   s_enh.copyImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    imageBarrier(s_vk.cmd, s_enh.copyImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

    // 2. Copy scene depth (before water) into s_water.sceneDepthImg
    const VkPipelineStageFlags2 depthStages = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                                              VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    imageBarrier(s_vk.cmd, s_vk.depthImage, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                 depthStages, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 s_vk.depthLayout, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
    s_vk.depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;

    if (s_vk.curFrame >= s_water.dcopySets.size() || s_vk.curFrame >= s_water.foamSets.size() ||
        s_vk.curFrame >= s_water.surfSets.size() || s_vk.curFrame >= s_water.surfUbos.size() ||
        s_vk.curFrame >= s_water.ubos.size()) // FEAT-T26
        return;

    const VkSampler nearest = getOrCreateSampler(SamplerKey{rdgfx::TextureFilter::Nearest, rdgfx::TextureFilter::Nearest,
                                                            rdgfx::TextureWrap::Clamp, rdgfx::TextureWrap::Clamp});
    const VkSampler linear = getOrCreateSampler(SamplerKey{rdgfx::TextureFilter::Linear, rdgfx::TextureFilter::Linear,
                                                           rdgfx::TextureWrap::Clamp, rdgfx::TextureWrap::Clamp});
    if (s_water.dcopySets[s_vk.curFrame] != VK_NULL_HANDLE && s_vk.depthView != VK_NULL_HANDLE &&
        s_water.sceneDepthView != VK_NULL_HANDLE && s_water.dcopyPipeline != VK_NULL_HANDLE) // FEAT-T26
    {
        const VkDescriptorImageInfo dImg{nearest, s_vk.depthView, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
        const VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.dcopySets[s_vk.curFrame],
                                     0, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &dImg, nullptr, nullptr};
        vkUpdateDescriptorSets(s_vk.device, 1, &w, 0, nullptr);

        imageBarrier(s_vk.cmd, s_water.sceneDepthImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                     VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                     s_water.sceneDepthLayout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        s_water.sceneDepthLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

        VkRenderingAttachmentInfo att{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        att.imageView = s_water.sceneDepthView; att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        att.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
        ri.renderArea = {{0, 0}, {s_vk.targetW, s_vk.targetH}}; ri.layerCount = 1; ri.colorAttachmentCount = 1; ri.pColorAttachments = &att;
        const VkViewport vp{0.0f, 0.0f, static_cast<float>(s_vk.targetW), static_cast<float>(s_vk.targetH), 0.0f, 1.0f};
        const VkRect2D sc{{0, 0}, {s_vk.targetW, s_vk.targetH}};
        vkCmdBeginRendering(s_vk.cmd, &ri);
        vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_water.dcopyPipeline);
        vkCmdBindDescriptorSets(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_water.dcopyPipeLayout, 0, 1, &s_water.dcopySets[s_vk.curFrame], 0, nullptr);
        vkCmdSetViewport(s_vk.cmd, 0, 1, &vp);
        vkCmdSetScissor(s_vk.cmd, 0, 1, &sc);
        vkCmdDraw(s_vk.cmd, 3u, 1u, 0u, 0u);
        vkCmdEndRendering(s_vk.cmd);

        imageBarrier(s_vk.cmd, s_water.sceneDepthImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        s_water.sceneDepthLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }

    // 3. Foam mask (preserve original nami strips on top when water.foam is true)
    if (settings.water.foam && s_water.foamVertexCount > 0u && s_water.foamVertexBuffer.buffer != VK_NULL_HANDLE)
    {
        WaterUniforms wu{};
        for (int c = 0; c < 4; ++c)
            for (int r = 0; r < 4; ++r)
            {
                wu.clipFromWorld[c * 4 + r] = static_cast<float>(m[r][c]);
                wu.worldFromNdc[c * 4 + r] = static_cast<float>(inv[r][c]);
            }
        if (frame.cameraValid)
            for (int i = 0; i < 4; ++i) wu.camRowW[i] = frame.camera[i * 4 + 3];
        else
            wu.camRowW[3] = 1.0f;
        wu.viewport[0] = s_vk.enh3dViewport.x; wu.viewport[1] = s_vk.enh3dViewport.y;
        wu.viewport[2] = s_vk.enh3dViewport.width; wu.viewport[3] = s_vk.enh3dViewport.height;
        wu.target[0] = static_cast<float>(s_vk.targetW); wu.target[1] = static_cast<float>(s_vk.targetH);
        wu.target[2] = 1.0f / wu.target[0]; wu.target[3] = 1.0f / wu.target[1];
        if (s_water.ubos[s_vk.curFrame].mapped)
            std::memcpy(s_water.ubos[s_vk.curFrame].mapped, &wu, sizeof(wu));

        const VkDescriptorBufferInfo uboInfo{s_water.ubos[s_vk.curFrame].buffer, 0, sizeof(WaterUniforms)};
        const VkDescriptorImageInfo sdImg{nearest, s_water.sceneDepthView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet fw[2]{};
        fw[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.foamSets[s_vk.curFrame], 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &uboInfo, nullptr};
        fw[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.foamSets[s_vk.curFrame], 1, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &sdImg, nullptr, nullptr};
        vkUpdateDescriptorSets(s_vk.device, 2, fw, 0, nullptr);

        imageBarrier(s_vk.cmd, s_water.foamMaskImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                     VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                     s_water.foamMaskLayout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        s_water.foamMaskLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

        VkRenderingAttachmentInfo att{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        att.imageView = s_water.foamMaskView; att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        att.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR; att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        att.clearValue.color = {{0.0f, 0.0f, 0.0f, 0.0f}};
        VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
        ri.renderArea = {{0, 0}, {s_vk.targetW, s_vk.targetH}}; ri.layerCount = 1; ri.colorAttachmentCount = 1; ri.pColorAttachments = &att;
        const VkViewport vp = s_vk.enh3dViewport;
        const VkRect2D sc{{std::max(0, static_cast<int32_t>(vp.x)), std::max(0, static_cast<int32_t>(vp.y))},
                          {static_cast<uint32_t>(std::max(1.0f, vp.width)), static_cast<uint32_t>(std::max(1.0f, vp.height))}};
        vkCmdBeginRendering(s_vk.cmd, &ri);
        vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_water.foamPipeline);
        vkCmdBindDescriptorSets(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_water.foamPipeLayout, 0, 1, &s_water.foamSets[s_vk.curFrame], 0, nullptr);
        vkCmdSetViewport(s_vk.cmd, 0, 1, &vp);
        vkCmdSetScissor(s_vk.cmd, 0, 1, &sc);
        const VkDeviceSize vbOff = 0;
        vkCmdBindVertexBuffers(s_vk.cmd, 0, 1, &s_water.foamVertexBuffer.buffer, &vbOff);
        vkCmdDraw(s_vk.cmd, s_water.foamVertexCount, 1u, 0u, 0u);
        vkCmdEndRendering(s_vk.cmd);

        imageBarrier(s_vk.cmd, s_water.foamMaskImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        s_water.foamMaskLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }
    else if (s_water.foamMaskLayout == VK_IMAGE_LAYOUT_UNDEFINED)
    {
        imageBarrier(s_vk.cmd, s_water.foamMaskImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        const VkClearColorValue zero{};
        const VkImageSubresourceRange sub{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdClearColorImage(s_vk.cmd, s_water.foamMaskImg, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &sub);
        imageBarrier(s_vk.cmd, s_water.foamMaskImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        s_water.foamMaskLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }

    // 4. Water surface pass into scene colour AND depth
    WaterSurfUniforms su{};
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r)
        {
            su.worldFromNdc[c * 4 + r] = static_cast<float>(inv[r][c]);
            su.clipFromWorld[c * 4 + r] = static_cast<float>(m[r][c]);
        }
    if (frame.cameraValid)
        for (int i = 0; i < 4; ++i) su.camRowW[i] = frame.camera[i * 4 + 3];
    else
        su.camRowW[3] = 1.0f;
    su.camPos[0] = static_cast<float>(inv[0][2] / inv[3][2]);
    su.camPos[1] = static_cast<float>(inv[1][2] / inv[3][2]);
    su.camPos[2] = static_cast<float>(inv[2][2] / inv[3][2]);
    su.viewport[0] = s_vk.enh3dViewport.x; su.viewport[1] = s_vk.enh3dViewport.y;
    su.viewport[2] = s_vk.enh3dViewport.width; su.viewport[3] = s_vk.enh3dViewport.height;
    su.target[0] = static_cast<float>(s_vk.targetW); su.target[1] = static_cast<float>(s_vk.targetH);
    su.target[2] = 1.0f / su.target[0]; su.target[3] = 1.0f / su.target[1];
    const float sunLen = std::sqrt(settings.sunDir[0] * settings.sunDir[0] + settings.sunDir[1] * settings.sunDir[1] + settings.sunDir[2] * settings.sunDir[2]);
    if (sunLen > 1e-4f)
    {
        su.sunDir[0] = settings.sunDir[0] / sunLen; su.sunDir[1] = settings.sunDir[1] / sunLen; su.sunDir[2] = settings.sunDir[2] / sunLen;
        su.sunDir[3] = 1.0f;
    }
    su.seabedBounds[0] = s_water.seabedMinX; su.seabedBounds[1] = s_water.seabedMinZ;
    su.seabedBounds[2] = s_water.seabedSpanX; su.seabedBounds[3] = s_water.seabedSpanZ;
    for (int i = 0; i < 3; ++i)
    {
        su.shallow[i] = settings.water.shallow[i];
        su.deep[i] = settings.water.deep[i];
        su.skyCol[i] = settings.water.sky[i];
    }
    su.waterParam[0] = s_water.baseWaterY + settings.water.offset;
    su.waterParam[1] = settings.water.clarity;
    su.waterParam[2] = settings.water.waves;
    su.waterParam[3] = settings.water.sparkle;
    su.waterExtra[0] = timeSec;
    su.waterExtra[1] = (settings.water.foam && s_water.foamVertexCount > 0u) ? 1.0f : 0.0f;
    su.waterExtra[2] = debugShore ? 1.0f : 0.0f; // FEAT-WATER3b
    su.waterExtra[3] = std::clamp(settings.foam.patch, 0.3f, 4.0f); // FEAT-WATER3c FEAT-T57
    su.waterParam2[0] = std::clamp(settings.foam.coverage, 0.2f, 3.0f); // FEAT-WATER3 FEAT-T57
    su.waterParam2[1] = settings.water.runup;
    su.waterParam2[2] = settings.water.rhythm;
    su.waterParam2[3] = std::clamp(settings.water.wet, 0.0f, 1.0f) * std::clamp(settings.water.wetsand, 0.0f, 2.0f); // FEAT-T58
    su.waterParam3[0] = settings.water.caustics; // FEAT-WATER4
    su.waterParam3[1] = settings.water.reflect;
    su.waterParam3[2] = settings.water.wild; // FEAT-WATER4c
    su.waterParam3[3] = settings.water.offset; // FEAT-WATER4c
    const float swellSz = std::max(settings.water.swellsize, 0.25f); // FEAT-T21
    su.waterParam5[0] = std::max(settings.water.reactdisp, 0.0f); // FEAT-T19
    su.waterParam5[1] = swellSz;
    su.waterParam5[2] = std::max(settings.water.swellspeed, 0.0f);
    su.waterParam5[3] = std::max(settings.water.farsun, 0.0f);
    su.waterParam6[0] = std::max(settings.water.farchop, 0.0f);
    su.waterParam6[1] = std::max(settings.water.farhaze, 0.0f);
    su.waterParam6[2] = std::max(settings.water.farfoam, 0.0f);
    su.waterParam6[3] = (ps2xEnhanceDebugView() == 13) ? 1.0f : 0.0f;
    su.waterParam7[0] = 400.0f * swellSz;
    su.waterParam7[1] = 1700.0f * swellSz;
    su.waterParam7[2] = 7000.0f * swellSz;
    su.waterParam7[3] = std::clamp(settings.water.farmix, 0.0f, 1.0f); // FEAT-T27
    su.waterParam8[0] = settings.water.winddir * (6.28318530717958647692f / 360.0f); // FEAT-T28 FEAT-T29
    su.waterParam8[1] = std::clamp(settings.water.farheight, 0.0f, 3.0f); // FEAT-T29
    su.waterParam8[2] = std::clamp(settings.water.net, 0.0f, 2.0f); // FEAT-T33
    su.waterParam8[3] = std::clamp(settings.foam.holes, 0.0f, 1.0f); // FEAT-T34 FEAT-T57
    su.waterParam9[0] = std::max(settings.water.shorebend, 10.0f); // FEAT-T30
    su.waterParam9[1] = std::clamp(settings.water.shorewaves, 0.0f, 2.0f); // FEAT-T30
    su.waterParam9[2] = std::clamp(settings.foam.opacity, 0.0f, 1.0f); // FEAT-T30 FEAT-T57
    const int waterQuality = std::clamp(settings.water.quality, 0, 2); // FEAT-T34
    su.waterParam9[3] = static_cast<float>(waterQuality);
    su.waterParam10[0] = std::clamp(settings.water.detail, 0.0f, 2.0f); // FEAT-T35
    su.waterParam10[1] = std::clamp(settings.water.shorefoam, 0.0f, 2.0f); // FEAT-T35
    su.waterParam10[2] = std::clamp(settings.water.rockfoam, 0.0f, 2.0f); // FEAT-T35
    su.waterParam10[3] = std::clamp(settings.foam.sea, 0.0f, 2.0f); // FEAT-T35 FEAT-T57
    su.waterParam11[0] = std::clamp(settings.water.spread, 0.0f, 2.0f); // FEAT-T37
    su.waterParam11[1] = std::clamp(settings.water.groups, 0.0f, 2.0f); // FEAT-T37
    su.waterParam11[2] = static_cast<float>(ps2xWaterDebugMask() & 0x1FFFFu); // FEAT-T39
    su.waterParam11[3] = static_cast<float>(std::clamp(ps2xWaterDebugShowMode(), 0, 13)); // FEAT-T39 FEAT-T43 FEAT-T44 FEAT-T45 FEAT-T49 FEAT-T59 FEAT-T60
    su.waterParam12[0] = std::clamp(settings.water.twotone, 0.0f, 1.0f); // FEAT-T40
    su.waterParam12[1] = std::clamp(settings.water.shorespeed, 0.0f, 3.0f); // FEAT-T43
    su.waterParam12[2] = static_cast<float>(std::clamp(settings.water.mode, 0, 1)); // FEAT-T43
    su.waterParam12[3] = std::clamp(settings.water.crash, 0.0f, 2.0f); // FEAT-T44
    su.waterParam13[0] = std::clamp(settings.water.reflectwave, 0.0f, 2.0f); // FEAT-T44
    su.waterParam13[1] = std::clamp(settings.water.backwash, 0.0f, 1.0f); // FEAT-T44
    constexpr float kClipKRing[3] = {32.0f, 40.0f, 48.0f}; // FEAT-T46 FEAT-T48: H per quality
    constexpr float kClipS0[3] = {96.0f / 32.0f, 96.0f / 40.0f, 96.0f / 48.0f};
    su.waterParam13[2] = kClipS0[waterQuality];
    su.waterParam13[3] = kClipKRing[waterQuality];
    if (!s_water.r32LinearChecked && s_vk.physicalDevice != VK_NULL_HANDLE) // FEAT-T71
    {
        VkFormatProperties fp{};
        vkGetPhysicalDeviceFormatProperties(s_vk.physicalDevice, VK_FORMAT_R32_SFLOAT, &fp);
        s_water.r32LinearSupported = (fp.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) != 0;
        s_water.r32LinearChecked = true;
    }
    { // FEAT-T71: precompute per-frame constants for water_surf.frag and water_mesh.vert
        const float windRad = su.waterParam8[0];
        const float swellSpd = su.waterParam5[2];
        const float spread = su.waterParam11[0];
        const float shoreBend = su.waterParam9[0];
        const float bt = std::clamp((1000.0f - 15.0f) / std::max(shoreBend - 15.0f, 1e-4f), 0.0f, 1.0f);
        const float bendT = 1.0f - bt * bt * (3.0f - 2.0f * bt);
        su.waterMisc[0] = std::cos(windRad);
        su.waterMisc[1] = std::sin(windRad);
        su.waterMisc[2] = s_water.r32LinearSupported ? 1.0f : 0.0f;
        su.waterMisc[3] = bendT;

        constexpr float kDetAngs[4] = {0.13f, -0.61f, 0.89f, -1.17f};
        constexpr float kDetSpds[4] = {0.18f, 0.11f, 0.07f, 0.04f};
        for (int i = 0; i < 4; ++i)
        {
            const float a = windRad + kDetAngs[i];
            su.detailLayer[i][0] = std::cos(a);
            su.detailLayer[i][1] = std::sin(a);
            su.detailLayer[i][2] = timeSec * kDetSpds[i];
            su.detailLayer[i][3] = timeSec * kDetSpds[i] * 0.35f;
        }

        constexpr float kBandWl[4] = {190.0f, 90.0f, 42.0f, 18.0f};
        constexpr float kBandAngOff[4] = {-0.82f, -0.27f, 0.31f, 0.89f};
        constexpr float kBandSpdMul[4] = {0.38f, 0.54f, 0.71f, 0.92f};
        constexpr float kBandRot[4] = {0.47f, 1.19f, 2.03f, 2.81f};
        for (int b = 0; b < 4; ++b)
        {
            const float bWl = kBandWl[b] * swellSz;
            const float bk = 6.2831853f / bWl;
            const float cHalf = kBandSpdMul[b] * std::sqrt(98.1f / bk) * swellSpd;
            const float bAng = windRad + kBandAngOff[b] * (0.85f + (1.35f - 0.85f) * (spread * 0.5f));
            const float bDirX = std::cos(bAng);
            const float bDirY = std::sin(bAng);
            const float uvScale = 0.28f / bWl;
            const float advX = bDirX * (timeSec * cHalf * uvScale);
            const float advY = bDirY * (timeSec * cHalf * uvScale);
            const float cr = std::cos(kBandRot[b]);
            const float sr = std::sin(kBandRot[b]);
            su.bandEnvPre[b][0] = static_cast<float>(b) * 19.7f - (cr * advX - sr * advY);
            su.bandEnvPre[b][1] = static_cast<float>(b) * 7.3f - (sr * advX + cr * advY);
            su.bandEnvPre[b][2] = uvScale;
            su.bandEnvPre[b][3] = 0.0f;
        }

        constexpr float kBaseWl[16] = {
            241.0f, 193.0f, 157.0f, 127.0f, 103.0f, 83.0f, 67.0f, 53.0f,
            43.0f,  35.0f,  29.0f,  23.5f,  19.3f,  16.7f, 14.9f, 13.7f};
        constexpr float kBaseH[16] = {
            1.35f, 1.55f, 1.65f, 1.50f, 1.30f, 1.05f, 0.85f, 0.68f,
            0.54f, 0.42f, 0.33f, 0.26f, 0.20f, 0.16f, 0.13f, 0.10f};
        constexpr float kAngOff[16] = {
             0.08f, -0.34f,  0.21f, -0.41f,  0.48f, -0.26f,  0.57f, -0.63f,
             0.39f, -0.78f,  0.85f, -0.52f,  0.94f, -0.98f,  0.72f, -1.03f};
        for (int i = 0; i < 16; ++i)
        {
            const float wl = kBaseWl[i] * swellSz;
            const float k = 6.2831853f / wl;
            const float omega = std::sqrt(98.1f * k) * swellSpd;
            const float ang = windRad + kAngOff[i] * spread * (1.0f - 0.75f * bendT);
            const float longWeight = (wl > 90.0f) ? 0.50f : 1.0f;
            su.waveDirK[i][0] = std::cos(ang);
            su.waveDirK[i][1] = std::sin(ang);
            su.waveDirK[i][2] = k;
            su.waveDirK[i][3] = wl;
            su.waveParam[i][0] = omega * timeSec;
            su.waveParam[i][1] = kBaseH[i] * (1.0f + 0.18f * bendT);
            su.waveParam[i][2] = longWeight * (1.0f + 0.35f * bendT);
            su.waveParam[i][3] = k * (1.0f + 0.35f * bendT);
        }
    }
    std::memcpy(s_water.lastWorldFromNdc, su.worldFromNdc, sizeof(su.worldFromNdc)); // FEAT-T30
    std::memcpy(s_water.lastClipFromWorld, su.clipFromWorld, sizeof(su.clipFromWorld));
    std::memcpy(s_water.lastViewport, su.viewport, sizeof(su.viewport));
    s_water.lastTarget[0] = su.target[0]; s_water.lastTarget[1] = su.target[1];
    s_water.lastCamPos[0] = su.camPos[0]; s_water.lastCamPos[1] = su.camPos[1]; s_water.lastCamPos[2] = su.camPos[2];
    s_water.lastViewValid = true;
    if (settings.water.farmix <= 0.001f) // FEAT-T34: CPU FFT worker off when using mesh waves
        oceanEnsureAndUpload(timeSec, settings);
    else
        oceanStopWorker();
    obstEnsureAndUpload(settings); // FEAT-T30
    { // FEAT-T68
        std::lock_guard<std::mutex> lock(s_perf.mtx);
        s_perf.curWaterGridVerts = s_water.clipVertexCount[waterQuality];
        s_perf.curWaterGridTris = s_water.clipIndexCount[waterQuality] / 3u;
        s_perf.curWaterResW = s_vk.targetW;
        s_perf.curWaterResH = s_vk.targetH;
    }

    const int wType = ps2xWeatherEffectiveType(settings.weather.allow); // FEAT-T12
    const float wInt = ps2xWeatherEffectiveIntensity(settings.weather.allow);
    const bool wWindy = (wType == 3 || wType == 4) && wInt > 0.001f;
    const float rainAmt = (settings.water.on && (wType == 2 || wType == 4)) ? wInt : 0.0f;
    if (wWindy)
    {
        su.waterParam[2] *= (1.0f + 0.25f * wInt); // waves
        su.waterParam2[2] *= (1.0f + 0.35f * wInt); // rhythm
    }

    perfHudWriteTimestamp(VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, kPerfTsWaterSetup1); // FEAT-T68

    // FEAT-T6: 512x512 ping-pong character & rain ripple height field
    uint32_t activeRippleIdx = 0u;
    const float reactAmt = settings.water.on ? std::clamp(settings.water.react, 0.0f, 1.0f) : 0.0f;
    for (int ri = 0; ri < 2; ++ri)
    {
        if (!s_water.rippleInit[ri] && s_water.rippleImg[ri] != VK_NULL_HANDLE)
        {
            imageBarrier(s_vk.cmd, s_water.rippleImg[ri], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                         VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                         VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            const VkClearColorValue zero{};
            const VkImageSubresourceRange sub{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            vkCmdClearColorImage(s_vk.cmd, s_water.rippleImg[ri], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &sub);
            imageBarrier(s_vk.cmd, s_water.rippleImg[ri], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                         VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            s_water.rippleInit[ri] = true;
        }
    }
    auto clearRippleIdleOnce = [&]() { // FEAT-T68
        if (s_water.rippleClearedIdle)
            return;
        perfHudWriteTimestamp(VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, kPerfTsWaterRipple0);
        for (int ri = 0; ri < 2; ++ri)
        {
            if (s_water.rippleImg[ri] != VK_NULL_HANDLE)
            {
                imageBarrier(s_vk.cmd, s_water.rippleImg[ri], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                             VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                             VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                             VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
                const VkClearColorValue zero{};
                const VkImageSubresourceRange sub{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
                vkCmdClearColorImage(s_vk.cmd, s_water.rippleImg[ri], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &sub);
                imageBarrier(s_vk.cmd, s_water.rippleImg[ri], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                             VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                             VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                             VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            }
        }
        s_water.rippleClearedIdle = true;
        perfHudWriteTimestamp(VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, kPerfTsWaterRipple1);
    };
    if ((reactAmt > 0.001f || rainAmt > 0.001f) && s_water.ripplePipeline != VK_NULL_HANDLE) // FEAT-T6 FEAT-T12 FEAT-T66
    {
        const auto nowTp = std::chrono::steady_clock::now();
        float rDt = s_water.hasPrevChar ? std::chrono::duration<float>(nowTp - s_water.prevRippleTp).count() : (1.0f / 60.0f);
        rDt = std::clamp(rDt, 1e-4f, 0.1f);
        s_water.prevRippleTp = nowTp;
        s_water.hasPrevChar = true;

        RdGrassPusher pushers[64];
        const size_t np = ps2xSceneryGrassPushers(pushers, 64);
        int charIdx = -1;
        for (size_t pi = 0; pi < np; ++pi)
        {
            if (pushers[pi].isPlayer) { charIdx = static_cast<int>(pi); break; }
        }
        if (charIdx < 0 && np > 0u) charIdx = 0;

        float cx = 0.0f, cy = 0.0f, cz = 0.0f;
        if (charIdx >= 0)
        {
            cx = pushers[charIdx].x;
            cy = pushers[charIdx].y;
            cz = pushers[charIdx].z;
        }

        constexpr float kRipWin = 256.0f;
        constexpr float kRipTexel = kRipWin / static_cast<float>(RdWaterVkState::kRippleSize); // 0.25
        if (!s_water.hasRippleOrigin && charIdx >= 0)
        {
            s_water.rippleOriginX = std::floor((cx - kRipWin * 0.5f) / kRipTexel) * kRipTexel;
            s_water.rippleOriginZ = std::floor((cz - kRipWin * 0.5f) / kRipTexel) * kRipTexel;
            s_water.hasRippleOrigin = true;
        }
        float shiftX = 0.0f, shiftZ = 0.0f;
        if (charIdx >= 0)
        {
            const float newOX = std::floor((cx - kRipWin * 0.5f) / kRipTexel) * kRipTexel;
            const float newOZ = std::floor((cz - kRipWin * 0.5f) / kRipTexel) * kRipTexel;
            shiftX = std::round((newOX - s_water.rippleOriginX) / kRipTexel);
            shiftZ = std::round((newOZ - s_water.rippleOriginZ) / kRipTexel);
            s_water.rippleOriginX = newOX;
            s_water.rippleOriginZ = newOZ;
        }

        auto nextRand = [&]() -> float {
            s_water.splashRng ^= s_water.splashRng << 13;
            s_water.splashRng ^= s_water.splashRng >> 17;
            s_water.splashRng ^= s_water.splashRng << 5;
            return static_cast<float>(s_water.splashRng & 0x00FFFFFFu) / 16777216.0f;
        };

        // Select actors inside the 256-unit window, nearest 16 to the player
        struct CandActor { size_t idx; float dist2; };
        std::vector<CandActor> cands;
        cands.reserve(np);
        const float winMinX = s_water.rippleOriginX;
        const float winMaxX = s_water.rippleOriginX + kRipWin;
        const float winMinZ = s_water.rippleOriginZ;
        const float winMaxZ = s_water.rippleOriginZ + kRipWin;
        for (size_t pi = 0; pi < np; ++pi)
        {
            const RdGrassPusher &p = pushers[pi];
            const float pad = std::clamp(p.radius, 2.0f, 18.0f);
            if (p.x < winMinX - pad || p.x > winMaxX + pad || p.z < winMinZ - pad || p.z > winMaxZ + pad)
                continue;
            const float dx = p.x - cx;
            const float dz = p.z - cz;
            cands.push_back(CandActor{pi, dx * dx + dz * dz});
        }
        std::sort(cands.begin(), cands.end(), [](const CandActor &a, const CandActor &b) {
            return a.dist2 < b.dist2;
        });
        if (cands.size() > RdWaterVkState::kMaxRippleActors)
            cands.resize(RdWaterVkState::kMaxRippleActors);

        const float velAlpha = 1.0f - std::exp(-rDt * 14.0f);
        const float splashAmt = std::clamp(settings.water.splash, 0.0f, 2.0f);
        std::vector<uint8_t> usedPrev(s_water.trackedActors.size(), 0u);
        std::vector<RdWaterVkState::TrackedRippleActor> newTracked;
        newTracked.reserve(cands.size());

        RdWaterVkState::RippleActorsUbo actorsUbo{};
        uint32_t uboCount = 0u;
        size_t inWaterCount = 0u;
        bool anySplashBurst = false; // FEAT-T68
        float playerDy = 0.0f;
        float playerSpeed = 0.0f;

        for (const CandActor &cand : cands)
        {
            const RdGrassPusher &p = pushers[cand.idx];
            const float localWy = sampleWaterHeightGrid(s_water.cpuWh, s_water.seabedMinX, s_water.seabedMinZ,
                                                        s_water.seabedMinX + s_water.seabedSpanX,
                                                        s_water.seabedMinZ + s_water.seabedSpanZ,
                                                        s_water.baseWaterY, p.x, p.z) + settings.water.offset;
            const float shoreD = sampleWaterHeightGrid(s_water.cpuShoreDist, s_water.seabedMinX, s_water.seabedMinZ,
                                                       s_water.seabedMinX + s_water.seabedSpanX,
                                                       s_water.seabedMinZ + s_water.seabedSpanZ,
                                                       1000.0f, p.x, p.z);
            const float sbY = sampleWaterHeightGrid(s_water.cpuSb, s_water.seabedMinX, s_water.seabedMinZ,
                                                    s_water.seabedMinX + s_water.seabedSpanX,
                                                    s_water.seabedMinZ + s_water.seabedSpanZ,
                                                    localWy - 20.0f, p.x, p.z);

            const float bodyR = std::clamp(p.radius, 2.5f, 18.0f);
            const float submerge = localWy - p.y;
            const float maxAbove = std::max(bodyR * 0.55f, 2.5f);
            const bool horizIn = (shoreD >= -bodyR * 0.5f) && (sbY < localWy + 0.5f);
            const float vertRamp = std::clamp((submerge + maxAbove) / maxAbove, 0.0f, 1.0f);
            const float deepFade = 1.0f - std::clamp((submerge - std::max(bodyR * 2.2f, 14.0f)) / std::max(bodyR * 1.8f, 12.0f), 0.0f, 1.0f);
            const float horizFade = std::clamp((shoreD + bodyR * 0.5f) / (bodyR * 0.5f + 1.0f), 0.0f, 1.0f);
            const float immersion = horizIn ? (vertRamp * deepFade * horizFade) : 0.0f;
            const bool inWater = (immersion > 0.02f);

            int bestPrev = -1;
            float bestDist2 = 40.0f * 40.0f;
            if (s_water.hasPrevActors)
            {
                for (size_t j = 0; j < s_water.trackedActors.size(); ++j)
                {
                    if (usedPrev[j]) continue;
                    const auto &pa = s_water.trackedActors[j];
                    const float dx = p.x - pa.x, dy = p.y - pa.y, dz = p.z - pa.z;
                    const float d2 = dx * dx + dy * dy + dz * dz;
                    if (d2 <= bestDist2)
                    {
                        bestDist2 = d2;
                        bestPrev = static_cast<int>(j);
                    }
                }
            }

            RdWaterVkState::TrackedRippleActor cur{};
            cur.x = p.x; cur.y = p.y; cur.z = p.z;
            cur.radius = bodyR;
            cur.immersion = immersion;
            cur.isPlayer = p.isPlayer;
            cur.inWater = inWater;

            float splashBurst = 0.0f;
            float idlePulse = 0.0f;
            if (bestPrev >= 0)
            {
                usedPrev[static_cast<size_t>(bestPrev)] = 1u;
                const auto &pa = s_water.trackedActors[static_cast<size_t>(bestPrev)];
                const float rawVx = (p.x - pa.x) / rDt;
                const float rawVy = (p.y - pa.y) / rDt;
                const float rawVz = (p.z - pa.z) / rDt;
                cur.vx = pa.vx + (rawVx - pa.vx) * velAlpha;
                cur.vy = pa.vy + (rawVy - pa.vy) * velAlpha;
                cur.vz = pa.vz + (rawVz - pa.vz) * velAlpha;
                cur.prevVy = pa.vy;
                cur.speed = std::sqrt(cur.vx * cur.vx + cur.vz * cur.vz);
                cur.idleTimer = pa.idleTimer;
                cur.idleSeed = pa.idleSeed;
                cur.idleDur = pa.idleDur;
                cur.splashCooldown = std::max(0.0f, pa.splashCooldown - rDt); // FEAT-T67

                const bool entered = (!pa.inWater && inWater);
                const bool exited = (pa.inWater && !inWater && cur.vy > 20.0f);
                const bool landedInWater = (inWater && pa.vy < -28.0f && (cur.vy - pa.vy) > 30.0f);
                if ((entered || exited || landedInWater) && cur.splashCooldown <= 0.0f) // FEAT-T67
                {
                    const float vMag = std::max(std::fabs(cur.vy), std::fabs(pa.vy));
                    splashBurst = std::clamp(vMag / 135.0f, 0.35f, 1.5f);
                    cur.splashCooldown = 0.25f;
                }
            }
            else
            {
                cur.idleTimer = 0.8f + nextRand() * 1.7f;
            }

            if (inWater && cur.speed < 14.0f && std::fabs(cur.vy) < 12.0f)
            {
                if (cur.idleDur > 0.0f)
                {
                    cur.idleDur -= rDt;
                    idlePulse = std::clamp(cur.idleDur / 0.16f, 0.0f, 1.0f);
                }
                else
                {
                    cur.idleTimer -= rDt;
                    if (cur.idleTimer <= 0.0f)
                    {
                        cur.idleTimer = 0.8f + nextRand() * 1.7f;
                        cur.idleDur = 0.12f + nextRand() * 0.10f;
                        cur.idleSeed = nextRand();
                        idlePulse = 1.0f;
                    }
                }
            }
            else
            {
                cur.idleDur = 0.0f;
            }

            // Spawn splash droplets for all actors (shared pool cap)
            if (splashAmt > 0.01f && (inWater || splashBurst > 0.0f))
            {
                int toSpawn = 0;
                const float spdScale = std::clamp(cur.speed / 120.0f, 0.45f, 1.5f);
                if (splashBurst > 0.05f)
                    toSpawn = static_cast<int>(std::clamp(28.0f * splashAmt * splashBurst, 10.0f * splashAmt, 48.0f * splashAmt));
                else if (inWater && cur.speed > 75.0f)
                    toSpawn = static_cast<int>(std::max(1.0f, 3.0f * splashAmt * spdScale));

                const float moveAng = (cur.speed > 12.0f) ? std::atan2(cur.vz, cur.vx) : 0.0f;
                for (int sp = 0; sp < toSpawn && s_water.splashPool.size() < RdWaterVkState::kMaxSplash; ++sp)
                {
                    RdWaterVkState::SplashParticle pt{};
                    const float fanSpread = (cur.speed > 20.0f) ? (moveAng + (nextRand() - 0.5f) * 1.8f) : (nextRand() * 6.2831853f);
                    const float rad = nextRand() * bodyR * 0.55f;
                    pt.pos[0] = cur.x + std::cos(fanSpread) * rad;
                    pt.pos[1] = localWy + 0.5f;
                    pt.pos[2] = cur.z + std::sin(fanSpread) * rad;
                    const float outSpd = (14.0f + nextRand() * 32.0f) * (splashBurst > 0.1f ? (0.9f + 0.4f * splashBurst) : 1.0f);
                    pt.vel[0] = std::cos(fanSpread) * outSpd + cur.vx * 0.2f;
                    pt.vel[1] = (42.0f + nextRand() * 70.0f) * (splashBurst > 0.1f ? (0.85f + 0.45f * splashBurst) : 0.85f);
                    pt.vel[2] = std::sin(fanSpread) * outSpd + cur.vz * 0.2f;
                    pt.age = 0.0f;
                    pt.maxAge = 0.38f + nextRand() * 0.38f;
                    pt.size = 0.38f + nextRand() * 0.95f;
                    s_water.splashPool.push_back(pt);
                }
            }

            if (inWater) ++inWaterCount;
            if (splashBurst > 0.0f) anySplashBurst = true; // FEAT-T68
            if (p.isPlayer || (charIdx >= 0 && cand.idx == static_cast<size_t>(charIdx)))
            {
                playerDy = p.y - localWy;
                playerSpeed = cur.speed;
            }

            if (uboCount < RdWaterVkState::kMaxRippleActors)
            {
                auto &ga = actorsUbo.actors[uboCount++];
                ga.posRad[0] = cur.x; ga.posRad[1] = cur.y; ga.posRad[2] = cur.z; ga.posRad[3] = cur.radius;
                ga.velImm[0] = cur.vx; ga.velImm[1] = cur.vy; ga.velImm[2] = cur.vz; ga.velImm[3] = cur.immersion;
                ga.state[0] = cur.speed; ga.state[1] = splashBurst; ga.state[2] = idlePulse; ga.state[3] = cur.idleSeed;
            }
            newTracked.push_back(cur);
        }

        actorsUbo.actorCount[0] = static_cast<float>(uboCount);
        s_water.trackedActors = std::move(newTracked);
        s_water.hasPrevActors = true;

        if (s_vk.curFrame < s_water.rippleActorUbos.size() && s_water.rippleActorUbos[s_vk.curFrame].mapped)
            std::memcpy(s_water.rippleActorUbos[s_vk.curFrame].mapped, &actorsUbo, sizeof(actorsUbo));

        if (np > 0u)
        {
            const float logElapsed = s_water.hasLastActorLogTp
                                         ? std::chrono::duration<float>(nowTp - s_water.lastActorLogTp).count()
                                         : 10.0f;
            if (logElapsed >= 3.0f)
            {
                s_water.lastActorLogTp = nowTp;
                s_water.hasLastActorLogTp = true;
                ps2xSafeLog("[water] actors seen=%zu inwater=%zu playerDy=%.2f playerSpeed=%.1f\n",
                            np, inWaterCount, playerDy, playerSpeed);
            }
        }

        const float crashAmt = std::clamp(settings.water.crash, 0.0f, 2.0f); // FEAT-T45: crash spray at facing obstacle edges
        if (settings.water.on && settings.water.mode == 0 && crashAmt > 0.01f && !s_water.impactPts.empty())
        {
            if (s_water.splashPool.capacity() < RdWaterVkState::kMaxSplash)
                s_water.splashPool.reserve(RdWaterVkState::kMaxSplash);
            const float rhythm = std::max(settings.water.rhythm, 0.5f);
            const float shoreSpd = std::max(settings.water.shorespeed, 0.05f);
            const float tScaled = timeSec * shoreSpd;
            const float camX = su.camPos[0], camZ = su.camPos[2];
            const size_t nPts = std::min(s_water.impactPts.size(), static_cast<size_t>(256u));
            static uint32_t s_crashRng = 0x9E3779B9u;
            auto nextCrashRand = [&]() -> float {
                s_crashRng = s_crashRng * 1664525u + 1013904223u;
                return static_cast<float>(s_crashRng & 0xFFFFu) / 65535.0f;
            };
            for (size_t pi = 0u; pi < nPts; ++pi)
            {
                const auto &pt = s_water.impactPts[pi];
                const float ph = (tScaled - pt.arrival) / rhythm;
                const float u = ph - std::floor(ph);
                const float prevU = s_water.impactLastPhase[pi];
                s_water.impactLastPhase[pi] = u;
                const float dxC = pt.x - camX, dzC = pt.z - camZ;
                if (dxC * dxC + dzC * dzC > 600.0f * 600.0f)
                    continue;
                const bool crossed = (prevU < 0.68f && u >= 0.68f) || (u < prevU && (u >= 0.68f || prevU < 0.68f));
                if (!crossed)
                    continue;
                const int count = 20 + static_cast<int>(40.0f * pt.impact * std::min(crashAmt, 1.5f) / 1.5f);
                const float tx = -pt.nz, tz = pt.nx;
                for (int sp = 0; sp < count && s_water.splashPool.size() < RdWaterVkState::kMaxSplash; ++sp)
                {
                    RdWaterVkState::SplashParticle p{};
                    const float along = (nextCrashRand() - 0.5f) * 10.0f;
                    const float back = nextCrashRand() * 2.5f;
                    p.pos[0] = pt.x + tx * along + pt.nx * back;
                    p.pos[1] = pt.y + 0.4f + nextCrashRand() * 0.8f;
                    p.pos[2] = pt.z + tz * along + pt.nz * back;
                    const float targetH = (4.0f + nextCrashRand() * 6.0f) * crashAmt * (0.55f + 0.45f * pt.impact);
                    const float vy = std::sqrt(std::max(2.0f * 360.0f * targetH, 100.0f));
                    const float outSpd = (12.0f + nextCrashRand() * 22.0f) * (0.6f + 0.4f * crashAmt);
                    const float jitter = (nextCrashRand() - 0.5f) * 14.0f;
                    p.vel[0] = pt.nx * outSpd + tx * jitter;
                    p.vel[1] = vy;
                    p.vel[2] = pt.nz * outSpd + tz * jitter;
                    p.age = 0.0f;
                    p.maxAge = 0.60f + nextCrashRand() * 0.40f;
                    p.size = 0.25f + nextCrashRand() * 0.38f;
                    s_water.splashPool.push_back(p);
                }
            }
        }

        const bool hasRippleSource = (inWaterCount > 0u) || anySplashBurst || (rainAmt > 0.001f) || !s_water.splashPool.empty(); // FEAT-T68
        if (hasRippleSource)
        {
            s_water.lastRippleSourceTp = nowTp;
            s_water.hasLastRippleSourceTp = true;
        }
        const float sinceRippleSource = s_water.hasLastRippleSourceTp
                                            ? std::chrono::duration<float>(nowTp - s_water.lastRippleSourceTp).count()
                                            : 10.0f;
        const bool rippleIdle = !hasRippleSource && (sinceRippleSource >= 5.0f);
        {
            std::lock_guard<std::mutex> lock(s_perf.mtx);
            ++s_perf.waterSimFrames;
            if (rippleIdle)
                ++s_perf.waterIdleFrames;
        }

        const VkImageView shoreViewUse = (s_water.shoreView != VK_NULL_HANDLE) ? s_water.shoreView : s_water.seabedView;
        const bool rippleReady = (s_vk.curFrame * 2u + 1u) < s_water.rippleSets.size() &&
                                 s_vk.curFrame < s_water.rippleActorUbos.size() &&
                                 s_water.rippleActorUbos[s_vk.curFrame].buffer != VK_NULL_HANDLE &&
                                 s_water.rippleView[0] != VK_NULL_HANDLE && s_water.rippleView[1] != VK_NULL_HANDLE &&
                                 shoreViewUse != VK_NULL_HANDLE; // FEAT-T26
        if (rippleIdle) // FEAT-T68
        {
            clearRippleIdleOnce();
            activeRippleIdx = 1u - s_water.rippleWriteIdx;
        }
        else if (rippleReady)
        {
            s_water.rippleClearedIdle = false;
            if (ps2xReadyLogEnabled()) // PROBE-T100
            {
                static uint64_t s_readyRippleSeq = 0;
                const uint64_t rseq = ps2xReadyStageSeq();
                if (rseq != 0 && rseq != s_readyRippleSeq)
                {
                    s_readyRippleSeq = rseq;
                    ps2xReadyLog(stage.c_str(), "ready", "item=water_ripple");
                }
            }
            perfHudWriteTimestamp(VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, kPerfTsWaterRipple0); // FEAT-T68
        for (int sub = 0; sub < 2; ++sub) // FEAT-T19: 2 simulation sub-steps per frame at fixed dt
        {
            const uint32_t rRead = 1u - s_water.rippleWriteIdx;
            const uint32_t rWrite = s_water.rippleWriteIdx;
            const VkDescriptorSet rSet = s_water.rippleSets[s_vk.curFrame * 2u + static_cast<uint32_t>(sub)];
            const VkDescriptorImageInfo prevRipImg{linear, s_water.rippleView[rRead], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            const VkDescriptorImageInfo shoreSimImg{linear, shoreViewUse, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            const VkDescriptorBufferInfo actorUboInfo{s_water.rippleActorUbos[s_vk.curFrame].buffer, 0, sizeof(RdWaterVkState::RippleActorsUbo)};
            const VkWriteDescriptorSet rw[3] = {
                {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, rSet, 0, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &prevRipImg, nullptr, nullptr},
                {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, rSet, 1, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &shoreSimImg, nullptr, nullptr},
                {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, rSet, 2, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &actorUboInfo, nullptr}};
            vkUpdateDescriptorSets(s_vk.device, 3, rw, 0, nullptr);

            imageBarrier(s_vk.cmd, s_water.rippleImg[rWrite], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                         VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                         VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            VkRenderingAttachmentInfo rAtt{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
            rAtt.imageView = s_water.rippleView[rWrite];
            rAtt.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            rAtt.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            rAtt.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            VkRenderingInfo rRi{VK_STRUCTURE_TYPE_RENDERING_INFO};
            rRi.renderArea = {{0, 0}, {RdWaterVkState::kRippleSize, RdWaterVkState::kRippleSize}};
            rRi.layerCount = 1;
            rRi.colorAttachmentCount = 1;
            rRi.pColorAttachments = &rAtt;
            vkCmdBeginRendering(s_vk.cmd, &rRi);
            vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_water.ripplePipeline);
            vkCmdBindDescriptorSets(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_water.ripplePipeLayout, 0, 1, &rSet, 0, nullptr);
            const VkViewport rVp{0.0f, 0.0f, static_cast<float>(RdWaterVkState::kRippleSize), static_cast<float>(RdWaterVkState::kRippleSize), 0.0f, 1.0f};
            const VkRect2D rSc{{0, 0}, {RdWaterVkState::kRippleSize, RdWaterVkState::kRippleSize}};
            vkCmdSetViewport(s_vk.cmd, 0, 1, &rVp);
            vkCmdSetScissor(s_vk.cmd, 0, 1, &rSc);
            const float curShiftX = (sub == 0) ? shiftX : 0.0f;
            const float curShiftZ = (sub == 0) ? shiftZ : 0.0f;
            const float rPush[32] = {
                s_water.rippleOriginX, s_water.rippleOriginZ, curShiftX, curShiftZ,
                0.0f, 0.0f, 0.0f, 0.0f,
                cx, cy, cz, static_cast<float>(uboCount),
                0.0f, 0.0f, 0.0f, playerSpeed,
                reactAmt, std::clamp(settings.water.reactsize, 0.3f, 2.5f), std::clamp(settings.water.reactfoam, 0.0f, 2.0f), 1.0f / 120.0f,
                std::max(settings.water.reactwave, 0.1f), std::clamp(settings.water.reactdamp, 0.85f, 0.999f), 1.0f, static_cast<float>(sub),
                rainAmt, timeSec, 0.0f, 0.0f,
                s_water.seabedMinX, s_water.seabedMinZ, s_water.seabedSpanX, s_water.seabedSpanZ};
            vkCmdPushConstants(s_vk.cmd, s_water.ripplePipeLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(rPush), rPush);
            vkCmdDraw(s_vk.cmd, 3, 1, 0, 0);
            vkCmdEndRendering(s_vk.cmd);
            imageBarrier(s_vk.cmd, s_water.rippleImg[rWrite], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                         VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                         VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            activeRippleIdx = rWrite;
            s_water.rippleWriteIdx = 1u - s_water.rippleWriteIdx;
        }
            perfHudWriteTimestamp(VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, kPerfTsWaterRipple1); // FEAT-T68
        }
    }
    else // FEAT-T68
    {
        {
            std::lock_guard<std::mutex> lock(s_perf.mtx);
            ++s_perf.waterSimFrames;
            ++s_perf.waterIdleFrames;
        }
        clearRippleIdleOnce();
        activeRippleIdx = 1u - s_water.rippleWriteIdx;
    }
    su.waterParam4[0] = s_water.rippleOriginX;
    su.waterParam4[1] = s_water.rippleOriginZ;
    su.waterParam4[2] = std::max(reactAmt, rainAmt * 0.65f); // FEAT-T12
    su.waterParam4[3] = std::clamp(settings.water.reactfoam, 0.0f, 2.0f);

    // FEAT-T49: 1024x1024 R16F ping-pong foam density simulation (1 pass/frame)
    for (int fi = 0; fi < 2; ++fi)
    {
        if (!s_water.foamSimInit[fi] && s_water.foamSimImg[fi] != VK_NULL_HANDLE)
        {
            imageBarrier(s_vk.cmd, s_water.foamSimImg[fi], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                         VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                         VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            const VkClearColorValue zero{};
            const VkImageSubresourceRange sub{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            vkCmdClearColorImage(s_vk.cmd, s_water.foamSimImg[fi], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &sub);
            imageBarrier(s_vk.cmd, s_water.foamSimImg[fi], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                         VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            s_water.foamSimInit[fi] = true;
        }
    }
    if (settings.water.on && s_water.foamSimPipeline != VK_NULL_HANDLE &&
        s_vk.curFrame < s_water.foamSimSets.size() && s_water.foamSimSets[s_vk.curFrame] != VK_NULL_HANDLE &&
        s_water.foamSimView[0] != VK_NULL_HANDLE && s_water.foamSimView[1] != VK_NULL_HANDLE &&
        s_water.seabedView != VK_NULL_HANDLE && s_water.waterHeightView != VK_NULL_HANDLE &&
        s_water.shoreView != VK_NULL_HANDLE && s_water.arrivalView != VK_NULL_HANDLE &&
        s_water.reflectView != VK_NULL_HANDLE && s_water.rippleView[activeRippleIdx] != VK_NULL_HANDLE &&
        s_water.obstView != VK_NULL_HANDLE && s_water.obstSampler != VK_NULL_HANDLE)
    {
        perfHudWriteTimestamp(VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, kPerfTsWaterFoam0); // FEAT-T68
        const auto nowFsTp = std::chrono::steady_clock::now();
        float fDt = s_water.hasPrevFoamSimTp ? std::chrono::duration<float>(nowFsTp - s_water.prevFoamSimTp).count() : (1.0f / 60.0f);
        s_water.prevFoamSimTp = nowFsTp;
        s_water.hasPrevFoamSimTp = true;
        fDt = std::clamp(fDt, 1e-4f, 0.05f);

        const uint32_t fRead = 1u - s_water.foamSimWriteIdx;
        const uint32_t fWrite = s_water.foamSimWriteIdx;
        const VkDescriptorSet fSet = s_water.foamSimSets[s_vk.curFrame];
        const VkDescriptorImageInfo prevFmImg{linear, s_water.foamSimView[fRead], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        const VkDescriptorImageInfo sbFmImg{nearest, s_water.seabedView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        const VkDescriptorImageInfo whFmImg{nearest, s_water.waterHeightView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        const VkDescriptorImageInfo shFmImg{nearest, s_water.shoreView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        const VkDescriptorImageInfo arrFmImg{linear, s_water.arrivalView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        const VkDescriptorImageInfo reflFmImg{linear, s_water.reflectView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        const VkDescriptorImageInfo ripFmImg{linear, s_water.rippleView[activeRippleIdx], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        const VkDescriptorImageInfo obFmImg{s_water.obstSampler, s_water.obstView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        const VkWriteDescriptorSet fw[8] = {
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, fSet, 0, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &prevFmImg, nullptr, nullptr},
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, fSet, 1, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &sbFmImg, nullptr, nullptr},
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, fSet, 2, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &whFmImg, nullptr, nullptr},
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, fSet, 3, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &shFmImg, nullptr, nullptr},
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, fSet, 4, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &arrFmImg, nullptr, nullptr},
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, fSet, 5, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &reflFmImg, nullptr, nullptr},
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, fSet, 6, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &ripFmImg, nullptr, nullptr},
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, fSet, 7, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &obFmImg, nullptr, nullptr}};
        vkUpdateDescriptorSets(s_vk.device, 8, fw, 0, nullptr);

        imageBarrier(s_vk.cmd, s_water.foamSimImg[fWrite], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                     VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                     VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        VkRenderingAttachmentInfo fAtt{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        fAtt.imageView = s_water.foamSimView[fWrite];
        fAtt.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        fAtt.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        fAtt.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        VkRenderingInfo fRi{VK_STRUCTURE_TYPE_RENDERING_INFO};
        fRi.renderArea = {{0, 0}, {RdWaterVkState::kFoamSimSize, RdWaterVkState::kFoamSimSize}};
        fRi.layerCount = 1;
        fRi.colorAttachmentCount = 1;
        fRi.pColorAttachments = &fAtt;
        vkCmdBeginRendering(s_vk.cmd, &fRi);
        vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_water.foamSimPipeline);
        vkCmdBindDescriptorSets(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_water.foamSimPipeLayout, 0, 1, &fSet, 0, nullptr);
        const VkViewport fVp{0.0f, 0.0f, static_cast<float>(RdWaterVkState::kFoamSimSize), static_cast<float>(RdWaterVkState::kFoamSimSize), 0.0f, 1.0f};
        const VkRect2D fSc{{0, 0}, {RdWaterVkState::kFoamSimSize, RdWaterVkState::kFoamSimSize}};
        vkCmdSetViewport(s_vk.cmd, 0, 1, &fVp);
        vkCmdSetScissor(s_vk.cmd, 0, 1, &fSc);
        const float fPush[24] = {
            s_water.seabedMinX, s_water.seabedMinZ, s_water.seabedSpanX, s_water.seabedSpanZ,
            fDt, timeSec, std::clamp(settings.water.shorespeed, 0.05f, 3.0f), std::max(settings.water.rhythm, 0.5f),
            std::clamp(settings.foam.sandamount, 0.0f, 8.0f), std::clamp(settings.foam.sandwidth, 1.0f, 20.0f),
            std::clamp(settings.foam.sandlife, 0.5f, 15.0f), std::max(settings.water.runup, 0.0f),
            std::clamp(settings.foam.rockamount, 0.0f, 8.0f), std::clamp(settings.foam.rockreach, 2.0f, 30.0f),
            std::clamp(settings.foam.rocklife, 0.5f, 15.0f), std::clamp(settings.water.backwash, 0.0f, 1.0f),
            settings.foam.test ? 1.0f : 0.0f, std::clamp(settings.water.shorewaves, 0.0f, 2.0f),
            su.waterParam8[0], static_cast<float>(std::clamp(settings.water.mode, 0, 1)),
            s_water.rippleOriginX, s_water.rippleOriginZ, su.waterParam4[2], su.waterParam4[3]}; // FEAT-T57
        static_assert(sizeof(fPush) == 96u, "FoamPush size must match 96-byte push constant range"); // FEAT-T57
        vkCmdPushConstants(s_vk.cmd, s_water.foamSimPipeLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(fPush), fPush);
        vkCmdDraw(s_vk.cmd, 3, 1, 0, 0);
        vkCmdEndRendering(s_vk.cmd);
        imageBarrier(s_vk.cmd, s_water.foamSimImg[fWrite], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        s_water.foamSimActiveIdx = fWrite;
        s_water.foamSimWriteIdx = 1u - s_water.foamSimWriteIdx;
        if (ps2xReadyLogEnabled()) // PROBE-T100
        {
            static uint64_t s_readyFoamSeq = 0;
            const uint64_t rseq = ps2xReadyStageSeq();
            if (rseq != 0 && rseq != s_readyFoamSeq)
            {
                s_readyFoamSeq = rseq;
                ps2xReadyLog(stage.c_str(), "ready", "item=water_foam");
            }
        }

        // FEAT-T52: async 128x128 foam density readback every 5s + auto limiter
        if (s_water.foamReadPending)
        {
            if (s_water.foamReadWaitFrames > 0u)
                --s_water.foamReadWaitFrames;
            else if (s_water.foamReadStaging.mapped)
            {
                const uint16_t *rPtr = static_cast<const uint16_t *>(s_water.foamReadStaging.mapped);
                constexpr size_t nR = static_cast<size_t>(RdWaterVkState::kFoamReadSize) * RdWaterVkState::kFoamReadSize;
                const bool useMask = (s_water.nearShoreMask128.size() == nR);
                uint32_t totalCells = 0u, c10 = 0u, c30 = 0u, c60 = 0u;
                float maxD = 0.0f;
                for (size_t i = 0u; i < nR; ++i)
                {
                    if (useMask && s_water.nearShoreMask128[i] == 0u)
                        continue;
                    const float d = halfBitsToFloat(rPtr[i]);
                    ++totalCells;
                    if (d > 0.10f) ++c10;
                    if (d > 0.30f) ++c30;
                    if (d > 0.60f) ++c60;
                    if (d > maxD) maxD = d;
                }
                if (totalCells > 0u)
                {
                    const float invC = 100.0f / static_cast<float>(totalCells);
                    const float p10 = static_cast<float>(c10) * invC;
                    const float p30 = static_cast<float>(c30) * invC;
                    const float p60 = static_cast<float>(c60) * invC;
                    s_water.foamAutoGain = 1.0f; // FEAT-T56: fixed gain 1 (auto limiter removed)
                    ps2xSafeLog("[water] foam density cells>0.1=%.1f%% >0.3=%.1f%% >0.6=%.1f%% max=%.2f gain=%.2f\n",
                                p10, p30, p60, maxD, s_water.foamAutoGain);
                    std::snprintf(s_waterFoamStatsBuf, sizeof(s_waterFoamStatsBuf), // FEAT-T54
                                  "foam density >0.1=%.1f%% >0.3=%.1f%% >0.6=%.1f%% max=%.2f gain=%.2f",
                                  p10, p30, p60, maxD, s_water.foamAutoGain);
                }
                s_water.foamReadPending = false;
            }
        }
        const float sinceRead = s_water.hasLastFoamReadTp ? std::chrono::duration<float>(nowFsTp - s_water.lastFoamReadTp).count() : 5.0f;
        if (!s_water.foamReadPending && sinceRead >= 5.0f && s_water.foamReadImg != VK_NULL_HANDLE && s_water.foamReadStaging.buffer != VK_NULL_HANDLE)
        {
            s_water.lastFoamReadTp = nowFsTp;
            s_water.hasLastFoamReadTp = true;
            imageBarrier(s_vk.cmd, s_water.foamSimImg[fWrite], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                         VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT,
                         VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
            imageBarrier(s_vk.cmd, s_water.foamReadImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         s_water.foamReadInit ? VK_PIPELINE_STAGE_2_TRANSFER_BIT : VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                         VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                         s_water.foamReadInit ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            VkImageBlit blit{};
            blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            blit.srcOffsets[1] = {static_cast<int32_t>(RdWaterVkState::kFoamSimSize), static_cast<int32_t>(RdWaterVkState::kFoamSimSize), 1};
            blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            blit.dstOffsets[1] = {static_cast<int32_t>(RdWaterVkState::kFoamReadSize), static_cast<int32_t>(RdWaterVkState::kFoamReadSize), 1};
            vkCmdBlitImage(s_vk.cmd, s_water.foamSimImg[fWrite], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           s_water.foamReadImg, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
            imageBarrier(s_vk.cmd, s_water.foamReadImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                         VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
            VkBufferImageCopy rCopy{};
            rCopy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            rCopy.imageExtent = {RdWaterVkState::kFoamReadSize, RdWaterVkState::kFoamReadSize, 1u};
            vkCmdCopyImageToBuffer(s_vk.cmd, s_water.foamReadImg, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                   s_water.foamReadStaging.buffer, 1, &rCopy);
            imageBarrier(s_vk.cmd, s_water.foamSimImg[fWrite], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT,
                         VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                         VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            s_water.foamReadInit = true;
            s_water.foamReadPending = true;
            s_water.foamReadWaitFrames = std::max(2u, s_vk.framesInFlight + 1u); // FEAT-T55: >= 2 frames old
        }
        perfHudWriteTimestamp(VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, kPerfTsWaterFoam1); // FEAT-T68
    }
    if (s_vk.curFrame < s_water.surfUbos.size() && s_water.surfUbos[s_vk.curFrame].mapped) // FEAT-T26
        std::memcpy(s_water.surfUbos[s_vk.curFrame].mapped, &su, sizeof(su));
    else
        return; // FEAT-T26

    if (s_water.seeThroughImg != VK_NULL_HANDLE && s_water.seeThroughView != VK_NULL_HANDLE &&
        s_water.seeThroughDepthImg != VK_NULL_HANDLE && s_water.seeThroughDepthView != VK_NULL_HANDLE) // FEAT-T60
    {
        perfHudWriteTimestamp(VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, kPerfTsWaterSeeThrough0); // FEAT-T68
        imageBarrier(s_vk.cmd, s_water.seeThroughImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                     VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                     s_water.seeThroughLayout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        s_water.seeThroughLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        imageBarrier(s_vk.cmd, s_water.seeThroughDepthImg, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                     depthStages,
                     VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                     s_water.seeThroughDepthLayout, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
        s_water.seeThroughDepthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

        VkRenderingAttachmentInfo stColAtt{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        stColAtt.imageView = s_water.seeThroughView;
        stColAtt.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        stColAtt.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        stColAtt.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        stColAtt.clearValue.color = {{0.0f, 0.0f, 0.0f, 0.0f}};

        VkRenderingAttachmentInfo stDepAtt{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        stDepAtt.imageView = s_water.seeThroughDepthView;
        stDepAtt.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        stDepAtt.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        stDepAtt.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        stDepAtt.clearValue.depthStencil = {1.0f, 0u};

        VkRenderingInfo stRi{VK_STRUCTURE_TYPE_RENDERING_INFO};
        stRi.renderArea = {{0, 0}, {s_vk.targetW, s_vk.targetH}};
        stRi.layerCount = 1;
        stRi.colorAttachmentCount = 1;
        stRi.pColorAttachments = &stColAtt;
        stRi.pDepthAttachment = &stDepAtt;

        vkCmdBeginRendering(s_vk.cmd, &stRi);
        if (settings.water.seethrough)
        {
            if (s_water.seeThroughLogStage != stage) // FEAT-T62: once per level
            {
                s_water.seeThroughLogStage = stage;
                ps2xSafeLog("[water] seethrough included=%u additive=%u lowalpha=%u screen=%u zwrite=%u\n",
                            s_vk.stStatIncluded, s_vk.stStatAdditive, s_vk.stStatLowAlpha, s_vk.stStatScreen, s_vk.stStatZWrite); // FEAT-T65
            }
            VkPipeline lastPipe = VK_NULL_HANDLE;
            VkDescriptorSet lastDs = VK_NULL_HANDLE;
            VkBuffer lastVb = VK_NULL_HANDLE;
            VkDeviceSize lastVbOff = 0;
            VkBuffer lastIb = VK_NULL_HANDLE;
            VkIndexType lastIdxType = VK_INDEX_TYPE_UINT16;
            auto replaySeeThroughList = [&](const std::vector<RdVkState::SeeThroughDraw> &draws, bool isAdditivePass) { // FEAT-T62
                for (const auto &d : draws)
                {
                    PipelineKey stKey{};
                    stKey.blendEnable = true;
                    if (isAdditivePass)
                    {
                        stKey.srcRgb = d.srcRgb;
                        stKey.dstRgb = rdgfx::BlendFactor::One;
                        stKey.eqRgb = d.eqRgb;
                        stKey.srcAlpha = rdgfx::BlendFactor::Zero;
                        stKey.dstAlpha = rdgfx::BlendFactor::One;
                        stKey.eqAlpha = rdgfx::BlendEq::Add;
                        stKey.colorMask = 0x07u; // RGB only: preserve coverage in .a
                        stKey.depthTest = false;
                        stKey.depthMask = false;
                    }
                    else
                    {
                        stKey.srcRgb = rdgfx::BlendFactor::SrcAlpha;
                        stKey.dstRgb = rdgfx::BlendFactor::OneMinusSrcAlpha;
                        stKey.srcAlpha = rdgfx::BlendFactor::One;
                        stKey.dstAlpha = rdgfx::BlendFactor::OneMinusSrcAlpha;
                        stKey.eqRgb = rdgfx::BlendEq::Add;
                        stKey.eqAlpha = rdgfx::BlendEq::Add;
                        stKey.colorMask = 0x08u; // Alpha only: write coverage in .a
                        stKey.depthTest = true;
                        stKey.depthMask = true;
                    }
                    stKey.depthFunc = d.depthFunc;
                    stKey.cull = d.cull;
                    stKey.samples = 1;
                    VkPipeline stPipe = getOrCreatePipeline(stKey);
                    if (stPipe == VK_NULL_HANDLE)
                        continue;
                    if (stPipe != lastPipe)
                    {
                        vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, stPipe);
                        lastPipe = stPipe;
                    }
                    if (d.descSet != lastDs)
                    {
                        vkCmdBindDescriptorSets(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_vk.pipelineLayout, 0, 1, &d.descSet, 0, nullptr);
                        lastDs = d.descSet;
                    }
                    if (d.vb != lastVb || d.vbOffset != lastVbOff)
                    {
                        vkCmdBindVertexBuffers(s_vk.cmd, 0, 1, &d.vb, &d.vbOffset);
                        lastVb = d.vb;
                        lastVbOff = d.vbOffset;
                    }
                    vkCmdSetViewport(s_vk.cmd, 0, 1, &d.vp);
                    vkCmdSetScissor(s_vk.cmd, 0, 1, &d.sc);
                    PushConstants pc = d.pc;
                    if (!isAdditivePass) // FEAT-T62: only texels with alpha >= 0.55 (70/128) write mask & depth
                    {
                        if (pc.uAtst == 1)
                        {
                            pc.uAtst = 6;
                            pc.uAref = 70;
                            pc.uAtInvert = 0;
                        }
                        else if (pc.uAtst == 5 || pc.uAtst == 6)
                        {
                            pc.uAref = std::max(pc.uAref, 70);
                        }
                    }
                    vkCmdPushConstants(s_vk.cmd, s_vk.pipelineLayout,
                                       VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                                       0, sizeof(PushConstants), &pc);
                    if (d.indexed)
                    {
                        if (d.ib != lastIb || d.idxType != lastIdxType)
                        {
                            vkCmdBindIndexBuffer(s_vk.cmd, d.ib, 0, d.idxType);
                            lastIb = d.ib;
                            lastIdxType = d.idxType;
                        }
                        vkCmdDrawIndexed(s_vk.cmd, d.count, 1, d.first, 0, d.firstInst);
                    }
                    else
                    {
                        vkCmdDraw(s_vk.cmd, d.count, 1, d.first, d.firstInst);
                    }
                }
            };
            if (!s_vk.seeThroughDraws.empty())
                replaySeeThroughList(s_vk.seeThroughDraws, false);
            if (!s_vk.additiveDraws.empty())
                replaySeeThroughList(s_vk.additiveDraws, true);
        }
        vkCmdEndRendering(s_vk.cmd);
        invalidateCommandBufferState();

        imageBarrier(s_vk.cmd, s_water.seeThroughImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        s_water.seeThroughLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        imageBarrier(s_vk.cmd, s_water.seeThroughDepthImg, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                     depthStages, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
        s_water.seeThroughDepthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
        perfHudWriteTimestamp(VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, kPerfTsWaterSeeThrough1); // FEAT-T68
    }

    if (s_vk.curFrame >= s_water.surfSets.size() || s_water.surfSets[s_vk.curFrame] == VK_NULL_HANDLE ||
        s_water.surfUbos[s_vk.curFrame].buffer == VK_NULL_HANDLE || s_water.surfPipeline == VK_NULL_HANDLE ||
        s_enh.copyView == VK_NULL_HANDLE || s_water.sceneDepthView == VK_NULL_HANDLE ||
        s_water.seabedView == VK_NULL_HANDLE || s_water.foamMaskView == VK_NULL_HANDLE ||
        s_water.sparkleView == VK_NULL_HANDLE || s_water.waveView == VK_NULL_HANDLE ||
        s_water.shoreView == VK_NULL_HANDLE || s_water.waterHeightView == VK_NULL_HANDLE ||
        s_water.rippleView[activeRippleIdx] == VK_NULL_HANDLE || s_water.oceanSampler == VK_NULL_HANDLE ||
        s_water.oceanView[0] == VK_NULL_HANDLE || s_water.oceanView[1] == VK_NULL_HANDLE ||
        s_water.oceanView[2] == VK_NULL_HANDLE || s_water.coastTravelView == VK_NULL_HANDLE ||
        s_water.obstView == VK_NULL_HANDLE || s_water.obstSampler == VK_NULL_HANDLE ||
        s_water.detailView == VK_NULL_HANDLE || s_water.foamTexView == VK_NULL_HANDLE ||
        s_water.arrivalView == VK_NULL_HANDLE || s_water.reflectView == VK_NULL_HANDLE ||
        s_water.foamSimView[s_water.foamSimActiveIdx] == VK_NULL_HANDLE ||
        s_water.seeThroughView == VK_NULL_HANDLE || s_water.seeThroughDepthView == VK_NULL_HANDLE) // FEAT-T26 FEAT-T30 FEAT-T35 FEAT-T43 FEAT-T44 FEAT-T49 FEAT-T60
        return;

    const bool anisoDevEnabled = ps2xSdlVkSamplerAnisotropy(); // FEAT-WATER4c
    if (anisoDevEnabled && s_water.anisoRepeatSampler == VK_NULL_HANDLE) // FEAT-WATER4b
    {
        VkPhysicalDeviceFeatures feats{};
        VkPhysicalDeviceProperties props{};
        if (s_vk.physicalDevice != VK_NULL_HANDLE)
        {
            vkGetPhysicalDeviceFeatures(s_vk.physicalDevice, &feats);
            vkGetPhysicalDeviceProperties(s_vk.physicalDevice, &props);
        }
        if (feats.samplerAnisotropy == VK_TRUE && props.limits.maxSamplerAnisotropy > 1.0f)
        {
            VkSamplerCreateInfo sci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
            sci.magFilter = VK_FILTER_LINEAR;
            sci.minFilter = VK_FILTER_LINEAR;
            sci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
            sci.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
            sci.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
            sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
            sci.maxLod = 16.0f;
            sci.anisotropyEnable = VK_TRUE;
            sci.maxAnisotropy = std::min(8.0f, props.limits.maxSamplerAnisotropy);
            vkCreateSampler(s_vk.device, &sci, nullptr, &s_water.anisoRepeatSampler);
        }
    }
    const VkSampler sparkleSampler = (anisoDevEnabled && s_water.anisoRepeatSampler != VK_NULL_HANDLE)
                                         ? s_water.anisoRepeatSampler
                                         : getOrCreateSampler(SamplerKey{rdgfx::TextureFilter::MipLinear, rdgfx::TextureFilter::Linear,
                                                                         rdgfx::TextureWrap::Repeat, rdgfx::TextureWrap::Repeat}); // FEAT-WATER2b FEAT-WATER4b FEAT-WATER4c
    const VkSampler r32MapSampler = s_water.r32LinearSupported ? linear : nearest; // FEAT-T71
    const VkDescriptorBufferInfo surfUboInfo{s_water.surfUbos[s_vk.curFrame].buffer, 0, sizeof(WaterSurfUniforms)};
    const VkDescriptorImageInfo scColImg{linear, s_enh.copyView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo scDepImg{nearest, s_water.sceneDepthView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo sbImg{r32MapSampler, s_water.seabedView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-T71
    const VkDescriptorImageInfo fmImg{nearest, s_water.foamMaskView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo spImg{sparkleSampler, s_water.sparkleView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo wvImg{sparkleSampler, s_water.waveView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-WATER2c
    const VkDescriptorImageInfo shImg{r32MapSampler, s_water.shoreView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-WATER3 FEAT-WATER3e FEAT-T71
    const VkDescriptorImageInfo whImg{r32MapSampler, s_water.waterHeightView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-WATER4c FEAT-T71
    const VkDescriptorImageInfo rpImg{linear, s_water.rippleView[activeRippleIdx], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-T6
    const VkDescriptorImageInfo oc0Img{s_water.oceanSampler, s_water.oceanView[0], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-T21
    const VkDescriptorImageInfo oc1Img{s_water.oceanSampler, s_water.oceanView[1], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-T21
    const VkDescriptorImageInfo oc2Img{s_water.oceanSampler, s_water.oceanView[2], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-T21
    const VkDescriptorImageInfo ctImg{r32MapSampler, s_water.coastTravelView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-T30 FEAT-T71
    const VkDescriptorImageInfo obImg{s_water.obstSampler, s_water.obstView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-T30
    const VkDescriptorImageInfo dtImg{sparkleSampler, s_water.detailView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-T35
    const VkDescriptorImageInfo ftImg{sparkleSampler, s_water.foamTexView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-T35
    const VkDescriptorImageInfo arrImg{linear, s_water.arrivalView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-T43
    const VkDescriptorImageInfo reflMapImg{linear, s_water.reflectView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-T44
    const VkDescriptorImageInfo foamSimImgInfo{linear, s_water.foamSimView[s_water.foamSimActiveIdx], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-T49
    const VkDescriptorImageInfo stCovImgInfo{nearest, s_water.seeThroughView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-T60
    const VkDescriptorImageInfo stDepImgInfo{nearest, s_water.seeThroughDepthView, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL}; // FEAT-T60
    VkWriteDescriptorSet sw[22]{};
    sw[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.surfSets[s_vk.curFrame], 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &surfUboInfo, nullptr};
    sw[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.surfSets[s_vk.curFrame], 1, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &scColImg, nullptr, nullptr};
    sw[2] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.surfSets[s_vk.curFrame], 2, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &scDepImg, nullptr, nullptr};
    sw[3] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.surfSets[s_vk.curFrame], 3, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &sbImg, nullptr, nullptr};
    sw[4] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.surfSets[s_vk.curFrame], 4, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &fmImg, nullptr, nullptr};
    sw[5] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.surfSets[s_vk.curFrame], 5, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &spImg, nullptr, nullptr};
    sw[6] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.surfSets[s_vk.curFrame], 6, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &wvImg, nullptr, nullptr};
    sw[7] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.surfSets[s_vk.curFrame], 7, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &shImg, nullptr, nullptr};
    sw[8] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.surfSets[s_vk.curFrame], 8, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &whImg, nullptr, nullptr};
    sw[9] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.surfSets[s_vk.curFrame], 9, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &rpImg, nullptr, nullptr};
    sw[10] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.surfSets[s_vk.curFrame], 10, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &oc0Img, nullptr, nullptr};
    sw[11] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.surfSets[s_vk.curFrame], 11, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &oc1Img, nullptr, nullptr};
    sw[12] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.surfSets[s_vk.curFrame], 12, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &oc2Img, nullptr, nullptr};
    sw[13] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.surfSets[s_vk.curFrame], 13, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &ctImg, nullptr, nullptr};
    sw[14] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.surfSets[s_vk.curFrame], 14, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &obImg, nullptr, nullptr};
    sw[15] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.surfSets[s_vk.curFrame], 15, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &dtImg, nullptr, nullptr};
    sw[16] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.surfSets[s_vk.curFrame], 16, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &ftImg, nullptr, nullptr};
    sw[17] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.surfSets[s_vk.curFrame], 17, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &arrImg, nullptr, nullptr};
    sw[18] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.surfSets[s_vk.curFrame], 18, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &reflMapImg, nullptr, nullptr};
    sw[19] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.surfSets[s_vk.curFrame], 19, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &foamSimImgInfo, nullptr, nullptr};
    sw[20] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.surfSets[s_vk.curFrame], 20, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &stCovImgInfo, nullptr, nullptr}; // FEAT-T60
    sw[21] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.surfSets[s_vk.curFrame], 21, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &stDepImgInfo, nullptr, nullptr}; // FEAT-T60
    vkUpdateDescriptorSets(s_vk.device, 22, sw, 0, nullptr);

    enhColorToAttachment(srcImage, srcLayout);
    enhAttachmentBarrier();
    const bool hasSplash = !s_water.splashPool.empty() && s_water.splashPipeline != VK_NULL_HANDLE; // FEAT-T38
    if (s_water.waterDepthImg != VK_NULL_HANDLE && s_water.waterDepthView != VK_NULL_HANDLE) // FEAT-T38: transient water depth buffer
    {
        imageBarrier(s_vk.cmd, s_water.waterDepthImg, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT, 0,
                     depthStages,
                     VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                     s_water.waterDepthLayout, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
        s_water.waterDepthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    }

    VkRenderingAttachmentInfo colorAtt{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    colorAtt.imageView = s_vk.colorView;
    colorAtt.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colorAtt.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    colorAtt.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    if (useMsaa && !hasSplash)
    {
        colorAtt.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
        colorAtt.resolveImageView = s_vk.resolveView;
        colorAtt.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }
    VkRenderingAttachmentInfo depthAtt{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    const bool useWaterDepth = (s_water.waterDepthView != VK_NULL_HANDLE);
    depthAtt.imageView = useWaterDepth ? s_water.waterDepthView : s_vk.depthView;
    depthAtt.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    depthAtt.loadOp = useWaterDepth ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
    depthAtt.storeOp = useWaterDepth ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE;
    depthAtt.clearValue.depthStencil = {1.0f, 0u};

    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea = {{0, 0}, {s_vk.targetW, s_vk.targetH}};
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &colorAtt;
    ri.pDepthAttachment = &depthAtt;

    perfHudWriteTimestamp(VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, kPerfTsWaterSurf0); // FEAT-T68
    vkCmdBeginRendering(s_vk.cmd, &ri);
    if (s_water.clipVbo[waterQuality].buffer != VK_NULL_HANDLE &&
        s_water.clipIbo[waterQuality].buffer != VK_NULL_HANDLE &&
        s_water.clipIndexCount[waterQuality] > 0u) // FEAT-T46
    {
        vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_water.surfPipeline);
        vkCmdBindDescriptorSets(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_water.surfPipeLayout, 0, 1,
                                &s_water.surfSets[s_vk.curFrame], 0, nullptr);
        enhSetFullViewport();
        const VkDeviceSize vbOff = 0u;
        vkCmdBindVertexBuffers(s_vk.cmd, 0u, 1u, &s_water.clipVbo[waterQuality].buffer, &vbOff);
        vkCmdBindIndexBuffer(s_vk.cmd, s_water.clipIbo[waterQuality].buffer, 0u, VK_INDEX_TYPE_UINT32);
        vkCmdDrawIndexed(s_vk.cmd, s_water.clipIndexCount[waterQuality], 1u, 0u, 0, 0u);
        if (settings.water.on && s_water.curScnGen != 0u)
            ::ps2xSceneryNoteWaterDrawn(::ps2xSceneryStageSeq(), s_water.curScnGen);
        if (ps2xReadyLogEnabled()) // PROBE-T100
        {
            static uint64_t s_readySeaOnSeq = 0;
            const uint64_t rseq = ps2xReadyStageSeq();
            if (rseq != 0 && rseq != s_readySeaOnSeq)
            {
                s_readySeaOnSeq = rseq;
                ps2xReadyLog(stage.c_str(), "seaon", "quality=%d indices=%u",
                             waterQuality, s_water.clipIndexCount[waterQuality]);
            }
        }
    }

    if (hasSplash) // FEAT-T19 FEAT-T38: draw splash droplets in second pass against scene depth
    {
        vkCmdEndRendering(s_vk.cmd);
        perfHudWriteTimestamp(VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, kPerfTsWaterSurf1); // FEAT-T68
        imageBarrier(s_vk.cmd, s_vk.depthImage, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                     depthStages,
                     VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                     s_vk.depthLayout, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
        s_vk.depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        if (useMsaa)
        {
            colorAtt.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
            colorAtt.resolveImageView = s_vk.resolveView;
            colorAtt.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        }
        depthAtt.imageView = s_vk.depthView;
        depthAtt.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        depthAtt.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        perfHudWriteTimestamp(VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, kPerfTsWaterSplash0); // FEAT-T68
        vkCmdBeginRendering(s_vk.cmd, &ri);
        static auto s_spLastTp = std::chrono::steady_clock::now();
        const auto spNow = std::chrono::steady_clock::now();
        const float spDt = std::clamp(std::chrono::duration<float>(spNow - s_spLastTp).count(), 1e-4f, 0.05f);
        s_spLastTp = spNow;

        std::vector<RdWaterVkState::SplashGpu> gpuData;
        gpuData.reserve(s_water.splashPool.size());
        for (size_t si = 0; si < s_water.splashPool.size();)
        {
            auto &pt = s_water.splashPool[si];
            pt.age += spDt;
            if (pt.age >= pt.maxAge)
            {
                s_water.splashPool[si] = s_water.splashPool.back();
                s_water.splashPool.pop_back();
                continue;
            }
            pt.vel[1] -= 360.0f * spDt;
            pt.pos[0] += pt.vel[0] * spDt;
            pt.pos[1] += pt.vel[1] * spDt;
            pt.pos[2] += pt.vel[2] * spDt;
            const float life = 1.0f - (pt.age / pt.maxAge);
            RdWaterVkState::SplashGpu g{};
            g.posSize[0] = pt.pos[0]; g.posSize[1] = pt.pos[1]; g.posSize[2] = pt.pos[2];
            g.posSize[3] = pt.size * (0.65f + 0.35f * life);
            g.colorAlpha[0] = 0.85f; g.colorAlpha[1] = 0.94f; g.colorAlpha[2] = 1.0f;
            g.colorAlpha[3] = life * life * 0.75f;
            gpuData.push_back(g);
            ++si;
        }
        const size_t splashCount = std::min(gpuData.size(), static_cast<size_t>(RdWaterVkState::kMaxSplash)); // FEAT-T26
        if (splashCount > 0u && s_vk.curFrame < s_water.splashBufs.size() &&
            s_vk.curFrame < s_water.splashSets.size() && s_water.splashBufs[s_vk.curFrame].mapped &&
            s_water.splashSets[s_vk.curFrame] != VK_NULL_HANDLE && s_water.splashPipeline != VK_NULL_HANDLE) // FEAT-T26
        {
            std::memcpy(s_water.splashBufs[s_vk.curFrame].mapped, gpuData.data(),
                        splashCount * sizeof(RdWaterVkState::SplashGpu));
            struct { float clip[16]; float right[4]; float up[4]; } spPush{};
            std::memcpy(spPush.clip, su.clipFromWorld, sizeof(spPush.clip));
            // Extract camera right & up from clipFromWorld/worldFromNdc rows
            spPush.right[0] = su.clipFromWorld[0]; spPush.right[1] = su.clipFromWorld[4]; spPush.right[2] = su.clipFromWorld[8];
            spPush.up[0] = su.clipFromWorld[1]; spPush.up[1] = su.clipFromWorld[5]; spPush.up[2] = su.clipFromWorld[9];
            auto norm3 = [](float v[4]) {
                float l = std::sqrt(v[0]*v[0] + v[1]*v[1] + v[2]*v[2]);
                if (l > 1e-6f) { v[0] /= l; v[1] /= l; v[2] /= l; }
            };
            norm3(spPush.right);
            norm3(spPush.up);
            vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_water.splashPipeline);
            vkCmdBindDescriptorSets(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_water.splashPipeLayout, 0, 1,
                                    &s_water.splashSets[s_vk.curFrame], 0, nullptr);
            vkCmdPushConstants(s_vk.cmd, s_water.splashPipeLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(spPush), &spPush);
            vkCmdDraw(s_vk.cmd, 6u, static_cast<uint32_t>(gpuData.size()), 0u, 0u);
            if (ps2xReadyLogEnabled()) // PROBE-T100
            {
                static uint64_t s_readySplashSeq = 0;
                const uint64_t rseq = ps2xReadyStageSeq();
                if (rseq != 0 && rseq != s_readySplashSeq)
                {
                    s_readySplashSeq = rseq;
                    ps2xReadyLog(stage.c_str(), "ready", "item=water_splash count=%zu", splashCount);
                }
            }
        }
    }
    vkCmdEndRendering(s_vk.cmd);
    perfHudWriteTimestamp(VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, hasSplash ? kPerfTsWaterSplash1 : kPerfTsWaterSurf1); // FEAT-T68

    enhAttachmentBarrier();
    invalidateCommandBufferState();
    perfHudWriteTimestamp(VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, kPerfTsWater1); // FEAT-WATER2b
}

void waterDrawDebug(const RdEnhanceFrame &frame, bool useMsaa)
{
    waterTickRetired();
    waterEnsureGeometry();
    if (s_water.vertexCount == 0u || s_water.vertexBuffer.buffer == VK_NULL_HANDLE)
        return;

    double m[4][4], inv[4][4];
    if (!enhBuildMatrices(frame, m, inv) || !(s_vk.enh3dViewport.width >= 1.0f) || !(s_vk.enh3dViewport.height >= 1.0f))
        return;
    if (!waterEnsureDebugPipeline(useMsaa))
        return;

    WaterUniforms wu{}; // FEAT-WATER1b
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r)
        {
            wu.clipFromWorld[c * 4 + r] = static_cast<float>(m[r][c]);
            wu.worldFromNdc[c * 4 + r] = static_cast<float>(inv[r][c]);
        }
    if (frame.cameraValid)
    {
        for (int i = 0; i < 4; ++i)
            wu.camRowW[i] = frame.camera[i * 4 + 3];
    }
    else
    {
        wu.camRowW[3] = 1.0f;
    }
    wu.viewport[0] = s_vk.enh3dViewport.x;
    wu.viewport[1] = s_vk.enh3dViewport.y;
    wu.viewport[2] = s_vk.enh3dViewport.width;
    wu.viewport[3] = s_vk.enh3dViewport.height;
    wu.target[0] = static_cast<float>(s_vk.targetW);
    wu.target[1] = static_cast<float>(s_vk.targetH);
    wu.target[2] = 1.0f / wu.target[0];
    wu.target[3] = 1.0f / wu.target[1];
    if (s_water.ubos[s_vk.curFrame].mapped)
        std::memcpy(s_water.ubos[s_vk.curFrame].mapped, &wu, sizeof(wu));

    const VkSampler nearest = getOrCreateSampler(SamplerKey{rdgfx::TextureFilter::Nearest, rdgfx::TextureFilter::Nearest,
                                                            rdgfx::TextureWrap::Clamp, rdgfx::TextureWrap::Clamp});
    const VkDescriptorBufferInfo uboInfo{s_water.ubos[s_vk.curFrame].buffer, 0, sizeof(WaterUniforms)};
    const VkDescriptorImageInfo dImg{nearest, s_vk.depthView, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet writes[2]{};
    writes[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.sets[s_vk.curFrame], 0, 0, 1,
                 VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &uboInfo, nullptr};
    writes[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.sets[s_vk.curFrame], 1, 0, 1,
                 VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &dImg, nullptr, nullptr};
    vkUpdateDescriptorSets(s_vk.device, 2, writes, 0, nullptr);

    const VkPipelineStageFlags2 depthStages = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                                              VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    imageBarrier(s_vk.cmd, s_vk.depthImage, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                 depthStages, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 s_vk.depthLayout, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
    s_vk.depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;

    VkRenderingAttachmentInfo colorAtt{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    colorAtt.imageView = s_vk.colorView;
    colorAtt.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colorAtt.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    colorAtt.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    if (useMsaa)
    {
        colorAtt.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
        colorAtt.resolveImageView = s_vk.resolveView;
        colorAtt.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea = {{0, 0}, {s_vk.targetW, s_vk.targetH}};
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &colorAtt;

    const VkViewport vp = s_vk.enh3dViewport;
    const VkRect2D sc{{std::max(0, static_cast<int32_t>(vp.x)), std::max(0, static_cast<int32_t>(vp.y))},
                      {static_cast<uint32_t>(std::max(1.0f, vp.width)), static_cast<uint32_t>(std::max(1.0f, vp.height))}};

    vkCmdBeginRendering(s_vk.cmd, &ri);
    vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_water.pipeline);
    vkCmdBindDescriptorSets(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_water.pipeLayout, 0, 1,
                            &s_water.sets[s_vk.curFrame], 0, nullptr);
    vkCmdSetViewport(s_vk.cmd, 0, 1, &vp);
    vkCmdSetScissor(s_vk.cmd, 0, 1, &sc);
    const VkDeviceSize vbOff = 0;
    vkCmdBindVertexBuffers(s_vk.cmd, 0, 1, &s_water.vertexBuffer.buffer, &vbOff);
    vkCmdDraw(s_vk.cmd, s_water.vertexCount, 1u, 0u, 0u);
    vkCmdEndRendering(s_vk.cmd);

    imageBarrier(s_vk.cmd, s_vk.depthImage, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                 depthStages,
                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 s_vk.depthLayout, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    s_vk.depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    enhAttachmentBarrier();
    invalidateCommandBufferState();
}

} // namespace // FEAT-WATER1 FEAT-WATER2

namespace
{
bool waterGetCausticsInfo(float outBounds[4], float &outBaseY, VkImageView &outWaterHeight, VkImageView &outShoreDist,
                          VkImageView &outSparkle, VkImageView &outWaveGrad, VkSampler &outRepeatSampler) // FEAT-T7
{
    if (!s_water.hasWaterBounds || s_water.waterHeightView == VK_NULL_HANDLE || s_water.shoreView == VK_NULL_HANDLE ||
        s_water.sparkleView == VK_NULL_HANDLE || s_water.waveView == VK_NULL_HANDLE)
        return false;
    outBounds[0] = s_water.seabedMinX;
    outBounds[1] = s_water.seabedMinZ;
    outBounds[2] = s_water.seabedSpanX;
    outBounds[3] = s_water.seabedSpanZ;
    outBaseY = s_water.baseWaterY;
    outWaterHeight = s_water.waterHeightView;
    outShoreDist = s_water.shoreView;
    outSparkle = s_water.sparkleView;
    outWaveGrad = s_water.waveView;
    outRepeatSampler = (ps2xSdlVkSamplerAnisotropy() && s_water.anisoRepeatSampler != VK_NULL_HANDLE)
                           ? s_water.anisoRepeatSampler
                           : getOrCreateSampler(SamplerKey{rdgfx::TextureFilter::MipLinear, rdgfx::TextureFilter::Linear,
                                                           rdgfx::TextureWrap::Repeat, rdgfx::TextureWrap::Repeat});
    return outRepeatSampler != VK_NULL_HANDLE;
}

bool waterCopyShoreGrid(float outBounds[4], uint32_t &outSize, std::vector<float> &outDist) // FEAT-T14 FEAT-T17
{
    if (!s_water.hasWaterBounds || s_water.cpuShoreDist.empty())
        return false;
    outBounds[0] = s_water.seabedMinX;
    outBounds[1] = s_water.seabedMinZ;
    outBounds[2] = s_water.seabedSpanX;
    outBounds[3] = s_water.seabedSpanZ;
    outSize = RdWaterVkState::kSeabedSize;
    outDist = s_water.cpuShoreDist;
    return true;
}
} // namespace

// FEAT-T30 FEAT-T31: internal water obstacle polygon API & view projection helpers (global ps2xWater* wrappers in rd_gfx_vk.cpp)
std::vector<WaterObstacleShape> waterObstaclesGet()
{
    std::lock_guard<std::mutex> lk(s_obst.mtx);
    return s_obst.shapes;
}

void waterObstaclesSet(const std::vector<WaterObstacleShape> &shapes)
{
    std::lock_guard<std::mutex> lk(s_obst.mtx);
    s_obst.shapes = shapes;
    for (WaterObstacleShape &sh : s_obst.shapes)
    {
        if (sh.ptsXz.size() > 32u)
            sh.ptsXz.resize(32u);
        sh.type = std::clamp(sh.type, 0, 2); // FEAT-T59: 0=rock, 1=calm, 2=sand
        sh.strength = std::clamp(sh.strength, 0.0f, 1.0f);
        sh.foam = std::clamp(sh.foam, 0.0f, 2.0f);
    }
    ++s_obst.editGen;
}

bool waterObstaclesSaveForZone()
{
    const std::string stage = ps2xEnhanceStageName();
    if (stage.empty())
        return false;
    const std::filesystem::path path = waterObstIniPath(stage);
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream f(path, std::ios::trunc);
    if (!f.is_open())
        return false;
    std::vector<WaterObstacleShape> shapes = waterObstaclesGet();
    for (const WaterObstacleShape &sh : shapes)
    {
        const size_t nPts = std::min<size_t>(sh.ptsXz.size() / 2u, 16u);
        if (nPts < 3u)
            continue;
        f << "shape=" << sh.type << "," << sh.strength << "," << sh.foam << "," << nPts;
        for (size_t i = 0u; i < nPts; ++i)
            f << "," << sh.ptsXz[i * 2u + 0u] << "," << sh.ptsXz[i * 2u + 1u];
        f << "\n";
    }
    return f.good();
}

bool waterObstaclesLoadForZone()
{
    const std::string stage = ps2xEnhanceStageName();
    if (stage.empty())
        return false;
    const std::filesystem::path path = waterObstIniPath(stage);
    std::ifstream f(path);
    std::vector<WaterObstacleShape> loaded;
    if (f.is_open())
    {
        std::string line;
        while (std::getline(f, line))
        {
            if (line.rfind("shape=", 0) != 0)
                continue;
            std::string body = line.substr(6);
            std::vector<float> vals;
            std::istringstream iss(body);
            std::string tok;
            while (std::getline(iss, tok, ','))
            {
                try { vals.push_back(std::stof(tok)); }
                catch (...) { break; }
            }
            if (vals.size() < 4u)
                continue;
            const int nPts = std::clamp(static_cast<int>(std::round(vals[3])), 0, 16);
            if (nPts < 3 || vals.size() < static_cast<size_t>(4 + nPts * 2))
                continue;
            WaterObstacleShape sh;
            sh.type = std::clamp(static_cast<int>(std::round(vals[0])), 0, 2); // FEAT-T59
            sh.strength = std::clamp(vals[1], 0.0f, 1.0f);
            sh.foam = std::clamp(vals[2], 0.0f, 2.0f);
            sh.ptsXz.reserve(static_cast<size_t>(nPts) * 2u);
            for (int i = 0; i < nPts * 2; ++i)
                sh.ptsXz.push_back(vals[4u + static_cast<size_t>(i)]);
            loaded.push_back(std::move(sh));
        }
    }
    waterObstaclesSet(loaded);
    return f.is_open();
}

bool waterUnprojectToPlane(float normX, float normY, float outXz[2])
{
    if (!s_water.lastViewValid || s_water.lastViewport[2] < 1.0f || s_water.lastViewport[3] < 1.0f)
        return false;
    const float px = normX * s_water.lastTarget[0];
    const float py = normY * s_water.lastTarget[1];
    const float ndcX = (px - s_water.lastViewport[0]) / s_water.lastViewport[2] * 2.0f - 1.0f;
    const float ndcY = (py - s_water.lastViewport[1]) / s_water.lastViewport[3] * 2.0f - 1.0f;
    float hFar[4]{};
    for (int r = 0; r < 4; ++r)
        hFar[r] = s_water.lastWorldFromNdc[0 * 4 + r] * ndcX +
                  s_water.lastWorldFromNdc[1 * 4 + r] * ndcY +
                  s_water.lastWorldFromNdc[2 * 4 + r] * 0.9f +
                  s_water.lastWorldFromNdc[3 * 4 + r];
    if (std::fabs(hFar[3]) < 1e-12f)
        return false;
    const float wx = hFar[0] / hFar[3] - s_water.lastCamPos[0];
    const float wy = hFar[1] / hFar[3] - s_water.lastCamPos[1];
    const float wz = hFar[2] / hFar[3] - s_water.lastCamPos[2];
    const float len = std::sqrt(wx * wx + wy * wy + wz * wz);
    if (len < 1e-6f)
        return false;
    const float dx = wx / len, dy = wy / len, dz = wz / len;
    if (std::fabs(dy) < 1e-5f)
        return false;
    const RdEnhanceSettings enh = ps2xEnhanceSettings();
    const float planeY = s_water.baseWaterY + enh.water.offset;
    const float t = (planeY - s_water.lastCamPos[1]) / dy;
    if (t <= 0.0f)
        return false;
    outXz[0] = s_water.lastCamPos[0] + dx * t;
    outXz[1] = s_water.lastCamPos[2] + dz * t;
    return true;
}

bool waterProjectWorld(const float worldXyz[3], float outNormXy[2])
{
    if (!s_water.lastViewValid || s_water.lastTarget[0] < 1.0f || s_water.lastTarget[1] < 1.0f)
        return false;
    float clip[4]{};
    for (int r = 0; r < 4; ++r)
        clip[r] = s_water.lastClipFromWorld[0 * 4 + r] * worldXyz[0] +
                  s_water.lastClipFromWorld[1 * 4 + r] * worldXyz[1] +
                  s_water.lastClipFromWorld[2 * 4 + r] * worldXyz[2] +
                  s_water.lastClipFromWorld[3 * 4 + r];
    if (clip[3] <= 1e-4f)
        return false;
    const float px = (clip[0] / clip[3] * 0.5f + 0.5f) * s_water.lastViewport[2] + s_water.lastViewport[0];
    const float py = (clip[1] / clip[3] * 0.5f + 0.5f) * s_water.lastViewport[3] + s_water.lastViewport[1];
    outNormXy[0] = px / s_water.lastTarget[0];
    outNormXy[1] = py / s_water.lastTarget[1];
    return true;
}

float waterGetBaseY()
{
    return s_water.baseWaterY + ps2xEnhanceSettings().water.offset;
}

size_t waterGetTrackedActors(float (*outPosRad)[4], float (*outSpdImm)[2], uint8_t *outFlags, size_t max) // FEAT-T66
{
    const size_t n = std::min(max, s_water.trackedActors.size());
    for (size_t i = 0u; i < n; ++i)
    {
        const auto &a = s_water.trackedActors[i];
        if (outPosRad) { outPosRad[i][0] = a.x; outPosRad[i][1] = a.y; outPosRad[i][2] = a.z; outPosRad[i][3] = a.radius; }
        if (outSpdImm) { outSpdImm[i][0] = a.speed; outSpdImm[i][1] = a.immersion; }
        if (outFlags) { outFlags[i] = static_cast<uint8_t>((a.inWater ? 1u : 0u) | (a.isPlayer ? 2u : 0u)); }
    }
    return n;
}
