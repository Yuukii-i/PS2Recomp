// FEAT-ENH1: enhanced graphics post stage (Vulkan).
// Included by rd_gfx_vk.cpp inside namespace rdgfx_vk.

namespace
{

struct EnhVerifySlot // PROBE-ENH1
{
    BufferCopy before; // PROBE-ENH1
    BufferCopy after; // PROBE-ENH1
    bool pending = false; // PROBE-ENH1
    uint64_t frame = 0; // PROBE-ENH1
    uint32_t w = 0; // PROBE-ENH1
    uint32_t h = 0; // PROBE-ENH1
};

struct EnhDebugPush // FEAT-ENH2: matches shaders/fx_debug.frag
{
    float worldFromNdc[16]; // column-major
    float camRowW[4];
    float viewport[4];
    int32_t mode[4];
};
static_assert(sizeof(EnhDebugPush) <= 128, "push constants must fit in 128 bytes"); // FEAT-ENH2

struct EnhFxUniforms // FEAT-ENH4: std140, matches shaders/fx_effects.frag
{
    float worldFromNdc[16];  // column-major
    float clipFromWorld[16]; // column-major
    float camRowW[4];
    float camPos[4];   // xyz camera position, w: NDC x units per world unit at view distance 1
    float viewport[4]; // x, y, width, height of the 3D viewport
    float target[4];   // width, height, 1/width, 1/height
    float sunDir[4];   // xyz towards the sun, normalised; w: 1 if usable
    float sunColor[4];
    float ao[4];       // strength, radius, bias
    float shadow[4];   // strength, length, softness
    float fogColor[4]; // rgb, strength
    float fogRange[4]; // start, end, height, falloff
    float shafts[4];   // fog.sky, strength, length, decay
    float dof[4];      // strength, focus, range, blur
    float bloom[4];    // strength, threshold, radius
    float grade[4];    // strength, exposure, contrast, saturation
    float tint[4];
    float sunFromWorld[16]; // FEAT-SCN4: column-major
    float scenery[4];       // FEAT-SCN4: x=available (0/1), y=texel size in map UV
    float charFromWorld[16]; // FEAT-SCN10: column-major
    float charScenery[4];    // FEAT-SCN10 FIX-SCN16: x=avail, y=texelUv, z=halfExtent, w=depthSpan
    float farFromWorld[16];  // FIX-SCN14: column-major
    float farScenery[4];     // FIX-SCN14: x=avail, y=texelUv, z=halfExtent, w=depthSpan
    float charFarFromWorld[16]; // FIX-SCN16: column-major
    float charFarScenery[4];    // FIX-SCN16: x=avail, y=texelUv, z=halfExtent, w=depthSpan
    float enhExtra[4];          // FIX-SCN16 FIX-SCN22: x=shadowBias, y=debugView6 (0/1), z=useShadowHist (0/1)
    float lightSun[4];          // FEAT-LIGHT1: rgb, w = strength (0 when off)
    float lightShade[4];        // FEAT-LIGHT1: rgb
    float fogSun[4];            // FEAT-ATMO: rgb, w = sunAmount
    float fogSunParam[4];       // FEAT-ATMO: x = sunPower, y = bloomKnee, z = gradeShoulder
    float rays[4];              // FEAT-ATMO: rgb, w = strength (0 when off)
    float raysParam[4];         // FEAT-ATMO FIX-ATMO2 FIX-SHAFT2: x = distance, y = focus, z = sky, w = shafts.near
    float raysExtra[4];         // FIX-SHAFT2: x = side, y = contrast
    float lampInfo[4];          // FEAT-LAMP: x = count, y = markers (0/1), z = selected
    float lampPosRadius[32][4]; // FEAT-LAMP: xyz = pos, w = radius
    float lampColor[32][4];     // FEAT-LAMP: rgb = color, w = intensity
    float worldTint[4];         // FEAT-NIGHT: rgb = tint, w = brightness
    float worldExtra[4];        // FEAT-NIGHT: x = sky
    float lampPreview[4];       // FEAT-PICK: xyz = place point, w = valid (0/1)
    float beamInfo[4];          // FEAT-BEAM: x = count, y = selected
    float beamPosLen[16][4];    // FEAT-BEAM: xyz = pos, w = length
    float beamDirWidth[16][4];  // FEAT-BEAM: xyz = dir, w = width
    float beamColor[16][4];     // FEAT-BEAM: rgb = color, w = intensity
    float beamExtra[16][4];     // FEAT-BEAM: x = spread
    float mistInfo[4];          // FEAT-MIST: x = count, y = time s, z = wisp, w = steps
    float mistDrift[4];         // FEAT-MIST: xyz = velocity, w = breath
    float mistPosR[128][4];     // FEAT-MIST: xyz = pos, w = radius
    float mistColH[128][4];     // FEAT-MIST: rgb = color, w = height
    float mistDens[32][4];      // FEAT-MIST: 4 densities per vec4
    float lampGlow[32][4];      // FEAT-GLOW: x = glow, y = glowSize
    float formSky[4];           // FEAT-FORM: rgb = skycolor, w = strength
    float formGround[4];        // FEAT-FORM: rgb = groundcolor, w = smooth
    float formExtra[4];         // FEAT-FORM: x = sun
    float brushPreview[4];      // FIX-PREVIEW: xyz = hit point, w = brush radius
    float brushShape[4];        // FEAT-GRASS2: x = centre height, y = edge height, z = show, w = 0
    float skySun[4];            // FEAT-OURSUN: rgb = color, w = size (rad, 0 = off)
    float skySunExtra[4];       // FEAT-OURSUN: x = glow, y = showOurSun (0/1)
    float shapeInfo[4];         // FEAT-SHAPE: x = shape (0/1/2), y = angle (rad), z = aspect
    float areaInfo[4];          // FEAT-AREA: x = count, y = closed (0/1), z = use (0=grass, 1=fog, 2=copy)
    float areaPts[32][4];       // FEAT-AREA: xyz = point pos
    float areaLevel[4];         // FEAT-AREA2: x = stayLevel (0/1), y = refY, z = cosMaxSlope, w = heightRange
    float beamDraftSrc[4];      // FEAT-BEAMDRAFT: xyz = Source, w = active (0/1)
    float beamDraftDst[4];      // FEAT-BEAMDRAFT: xyz = Target, w = selectedHandle (0/1)
    float beamDraftParam[4];    // FEAT-BEAMDRAFT: x = length, y = width, z = spread, w = stopAtTarget (0/1)
    float fogvInfo[4];          // FEAT-VOLFOG: x = enabled (0/1), y = range
    float beamLook[4];          // FEAT-BEAMRAYS: x = rays (0..1), y = count (3..30), z = softness (0..1), w = shimmerPhase
    float bounceOriginCell[4];  // FEAT-BOUNCE: xyz = grid origin, w = cell size (0 when not ready)
    float bounceCounts[4];      // FEAT-BOUNCE: x = nx, y = ny, z = nz, w = debugView7 (0/1)
    float bounceParams[4];      // FEAT-BOUNCE2: x = strength, y = sat, z = sky, w = fade (0..1)
    float reliefExtra[4];       // FEAT-RELIEF FEAT-RELIEF2: x = debugView8 (0/1), y = fade (0..1)
    float reliefParams[4];      // FEAT-RELIEF2: x = strength, y = cavity
    float lampDir[32][4];       // FEAT-T1: xyz = normalized dir, w = type (0 point, 1 cone, 2 dir, 3 rect)
    float lampShape[32][4];     // FEAT-T1: cone(cosOut, cosIn, soft, halfRad) / rect(w, h, soft, 0)
    float glowTint[4];          // FEAT-T3: rgb = glow.tint, w = glow.on (0/1)
    float rimColor[4];          // FEAT-T3: rgb = rim color (or sky), w = rim.strength (0 when off)
    float rimParam[4];          // FEAT-T3: x = rim.width, y = rim.sky (0/1), z = 0, w = 0
    float waterCauBounds[4];    // FEAT-T7: xy = minXZ, zw = spanXZ
    float waterCauParam[4];     // FEAT-T7: x = caustout (0 when off), y = cauheight, z = caureach, w = causcale
    float waterCauExtra[4];     // FEAT-T7: x = baseWaterY + offset, y = timeSec, z = valid (0/1), w = offset
    float fogvRes[4];           // FEAT-T8: x = froxW, y = froxH, z = steps, w = 0
    float cloudsInfo[4];        // FEAT-T9: x = on (0/1), y = 0, z = 0, w = 0
    float todSky[4];            // FEAT-T10: x = darkness, y = twilight, z = timeSec, w = tod.on (0/1)
    float todMoonDir[4];        // FEAT-T10: xyz = moonDir, w = moonlight
    float weather0[4];          // FEAT-T12: x = rainAmt, y = windAmt, z = wetAmt, w = lightningFlash
    float weather1[4];          // FEAT-T12: x = timeSec, y = windDirX, z = windDirZ, w = 0
    float ground0[4];           // FEAT-T13: x = type (0,1,2), y = depth, z = sparkle, w = timeSec
    float ground1[4];           // FEAT-T13: xy = originXZ, z = 600.0, w = 1/1024
    float groundMask[4];        // FEAT-T13: x = masklum, y = masksat, z = maskhue, w = 0
    float ref0[4];              // FEAT-T14: x = strength (0 when off), y = fresnel, z = steps, w = rough
    float ref1[4];              // FEAT-T14: x = wetdark, y = debugView12 (0/1), z = 0, w = 0
    float glossBounds[4];       // FEAT-T14: xy = minXZ, zw = spanXZ
    float darkParam[4];         // FEAT-T111: x = on (0/1), y = strength, z = keepbright, w = 0
    float darkColor[4];         // FEAT-T111: rgb = color, w = 0
};
static_assert(sizeof(EnhFxUniforms) == (6 * 16 + 618 * 4) * sizeof(float), "std140 layout"); // FEAT-ENH4 FEAT-SCN4 FEAT-SCN10 FIX-SCN14 FIX-SCN16 FEAT-LIGHT1 FEAT-ATMO FIX-SHAFT2 FEAT-LAMP FEAT-NIGHT FEAT-PICK FEAT-BEAM FEAT-MIST FEAT-GLOW FEAT-FORM FIX-PREVIEW FEAT-GRASS2 FEAT-OURSUN FEAT-SHAPE FEAT-AREA FEAT-AREA2 FEAT-BEAMDRAFT FEAT-VOLFOG FEAT-BEAMRAYS FEAT-BOUNCE FEAT-BOUNCE2 FEAT-RELIEF FEAT-RELIEF2 FEAT-T1 FEAT-T3 FEAT-T7 FEAT-T8 FEAT-T9 FEAT-T10 FEAT-T12 FEAT-T13 FEAT-T14 FEAT-T111

struct EnhVolFogUniforms // FEAT-VOLFOG: std140, matches shaders/fog_light.frag & shaders/fog_integrate.frag
{
    float worldFromNdc[16];
    float prevClipFromWorld[16];
    float sunFromWorld[16];
    float farFromWorld[16];
    float camPos[4];
    float prevCamPos[4];
    float viewport[4];
    float sunDir[4];
    float scenery[4];
    float farScenery[4];
    float fogvParam0[4];
    float fogvColor[4];
    float fogvSunCol[4];
    float layer0[4];
    float layer1[4];
    float extra[4];
    float mistInfo[4];         // FEAT-VOLFOG2
    float mistDrift[4];        // FEAT-VOLFOG2
    float mistDrift2[4];       // FEAT-VOLFOG2
    float mistPosR[128][4];    // FEAT-VOLFOG2
    float mistColH[128][4];    // FEAT-VOLFOG2
    float mistDens[32][4];     // FEAT-VOLFOG2
    float lampInfo[4];         // FEAT-VOLFOG2
    float lampPosRadius[32][4];// FEAT-VOLFOG2
    float lampColor[32][4];    // FEAT-VOLFOG2
    float fogvRes[4];          // FEAT-T8: x = froxW, y = froxH, z = steps, w = 0
};
static_assert(sizeof(EnhVolFogUniforms) == (4 * 16 + 369 * 4) * sizeof(float), "EnhVolFogUniforms std140 layout"); // FEAT-VOLFOG FEAT-VOLFOG2 FEAT-T8

struct EnhShistUniforms // FIX-SCN22: std140, matches shaders/fx_shist.frag
{
    float worldFromNdc[16];
    float prevClipFromWorld[16];
    float camRowW[4];
    float camPos[4];
    float viewport[4];
    float target[4];
    float sunDir[4];
    float shadow[4];
    float sunFromWorld[16];
    float scenery[4];
    float farFromWorld[16];
    float farScenery[4];
    float extra[4]; // x=shadowBias, y=histValid, z=blendAlpha, w=frameIdx
};
static_assert(sizeof(EnhShistUniforms) == (4 * 16 + 9 * 4) * sizeof(float), "EnhShistUniforms std140 layout"); // FIX-SCN22

constexpr uint32_t kEnhLevels = 4; // FEAT-ENH4: 1/2, 1/4, 1/8, 1/16
constexpr uint32_t kBloomLevels = 5; // FIX-ATMO2: 1/2 .. 1/32 R16G16B16A16_SFLOAT bloom chain

struct EnhBloomPush // FIX-ATMO2: matches shaders/fx_bloom.frag
{
    float clampUv[4];
    float srcTexel[4];
    float bloom[4];
};
static_assert(sizeof(EnhBloomPush) <= 128, "EnhBloomPush must fit in 128 bytes"); // FIX-ATMO2

struct EnhCloudUniforms // FEAT-T9: std140, matches shaders/clouds.frag
{
    float worldFromNdc[16];
    float camPos[4];       // xyz = camPos, w = timeSec
    float viewport[4];     // x, y, width, height
    float target[4];       // fullW, fullH, halfW, halfH
    float sunDir[4];       // xyz = toward sun, w = valid (>0.5)
    float sunColor[4];     // rgb = sunColor, w = sunlight
    float cloudParam0[4];  // x = coverage, y = density, z = base, w = thickness
    float cloudParam1[4];  // x = speed, y = dirRad, z = softness, w = 0
    float cloudTint[4];    // rgb = tint, w = 0
    float skyAmbient[4];   // rgb = sky ambient, w = 0
};
static_assert(sizeof(EnhCloudUniforms) == (16 + 9 * 4) * sizeof(float), "std140 layout"); // FEAT-T9

struct EnhFx // FEAT-ENH4: created on first use, destroyed with the other post targets
{
    bool ready = false;
    bool failed = false;
    VkImage level[kEnhLevels] = {};
    VkDeviceMemory levelMem[kEnhLevels] = {};
    VkImageView levelView[kEnhLevels] = {};
    uint32_t levelW[kEnhLevels] = {};
    uint32_t levelH[kEnhLevels] = {};
    std::vector<BufferCopy> ubos; // one per frame in flight
    VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
    VkPipelineLayout pipeLayout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkDescriptorPool descPool = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> sets; // one per frame in flight
    // FIX-SCN22: ping-pong RG16F scenery shadow history
    VkImage shistImg[2] = {};
    VkDeviceMemory shistMem[2] = {};
    VkImageView shistView[2] = {};
    bool shistLayoutInit[2] = {};
    std::vector<BufferCopy> shistUbos;
    VkDescriptorSetLayout shistSetLayout = VK_NULL_HANDLE;
    VkPipelineLayout shistPipeLayout = VK_NULL_HANDLE;
    VkPipeline shistPipeline = VK_NULL_HANDLE;
    VkDescriptorPool shistDescPool = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> shistSets;
    uint32_t shistWriteIdx = 0;
    bool shistValid = false;
    float shistPrevClipFromWorld[16] = {};
    float shistPrevCamPos[3] = {};
    float shistPrevSunDir[3] = {};
    std::string shistStage;
    uint32_t shistFrameIdx = 0;
    uint32_t shistFrames = 0;
    uint32_t shistResets = 0;
    std::chrono::steady_clock::time_point shistLastLog{};
    bool shistHasLog = false;
    // FIX-ATMO2: 5-level R16G16B16A16_SFLOAT bloom chain
    VkImage bloomImg[kBloomLevels] = {};
    VkDeviceMemory bloomMem[kBloomLevels] = {};
    VkImageView bloomView[kBloomLevels] = {};
    uint32_t bloomW[kBloomLevels] = {};
    uint32_t bloomH[kBloomLevels] = {};
    VkDescriptorSetLayout bloomSetLayout = VK_NULL_HANDLE;
    VkPipelineLayout bloomPipeLayout = VK_NULL_HANDLE;
    VkPipeline bloomDownPipe = VK_NULL_HANDLE;
    VkPipeline bloomUpPipe = VK_NULL_HANDLE;
    VkDescriptorPool bloomDescPool = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> bloomSets; // 9 sets per frame in flight
    // FEAT-T9: half-res volumetric clouds + 64^3 tileable 3D noise
    VkImage cloudNoiseImg = VK_NULL_HANDLE;
    VkDeviceMemory cloudNoiseMem = VK_NULL_HANDLE;
    VkImageView cloudNoiseView = VK_NULL_HANDLE;
    VkSampler cloudNoiseSampler = VK_NULL_HANDLE;
    VkImage cloudsImg = VK_NULL_HANDLE;
    VkDeviceMemory cloudsMem = VK_NULL_HANDLE;
    VkImageView cloudsView = VK_NULL_HANDLE;
    uint32_t cloudsW = 0;
    uint32_t cloudsH = 0;
    std::vector<BufferCopy> cloudUbos;
    VkDescriptorSetLayout cloudsSetLayout = VK_NULL_HANDLE;
    VkPipelineLayout cloudsPipeLayout = VK_NULL_HANDLE;
    VkPipeline cloudsPipeline = VK_NULL_HANDLE;
    VkDescriptorPool cloudsDescPool = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> cloudsSets;
    // FEAT-T13: 1024x1024 R16F ping-pong character ground trail height field
    static constexpr uint32_t kGroundTrailSize = 1024u;
    VkImage groundTrailImg[2] = {};
    VkDeviceMemory groundTrailMem[2] = {};
    VkImageView groundTrailView[2] = {};
    bool groundTrailInit[2] = {};
    uint32_t groundTrailWriteIdx = 0u;
    float groundTrailOriginX = 0.0f;
    float groundTrailOriginZ = 0.0f;
    bool hasGroundTrailOrigin = false;
    bool hasPrevGroundChar = false;
    float prevGroundCharX = 0.0f;
    float prevGroundCharZ = 0.0f;
    std::chrono::steady_clock::time_point prevGroundTp{};
    VkDescriptorSetLayout groundTrailSetLayout = VK_NULL_HANDLE;
    VkPipelineLayout groundTrailPipeLayout = VK_NULL_HANDLE;
    VkPipeline groundTrailPipeline = VK_NULL_HANDLE;
    VkDescriptorPool groundTrailDescPool = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> groundTrailSets;
    // FEAT-T14: 256x256 R8 paintable gloss mask
    static constexpr uint32_t kGlossSize = 256u;
    VkImage glossImg = VK_NULL_HANDLE;
    VkDeviceMemory glossMem = VK_NULL_HANDLE;
    VkImageView glossView = VK_NULL_HANDLE;
    BufferCopy glossStaging{};
    bool glossInit = false;
    // FEAT-T111: additive self-bright mask for true darkness
    VkImage addMaskImg = VK_NULL_HANDLE;
    VkDeviceMemory addMaskMem = VK_NULL_HANDLE;
    VkImageView addMaskView = VK_NULL_HANDLE;
    VkImage addMaskResolveImg = VK_NULL_HANDLE;
    VkDeviceMemory addMaskResolveMem = VK_NULL_HANDLE;
    VkImageView addMaskResolveView = VK_NULL_HANDLE;
    bool addMaskInit = false;
    // FEAT-VOLFOG: 160x90x64 froxel atlases (8x8 tiles in 1280x720 RGBA16F)
    static constexpr uint32_t kFogAtlasW = 2560u; // FEAT-T8: max 320x180x64
    static constexpr uint32_t kFogAtlasH = 1440u;
    VkImage fogLightImg[2] = {};
    VkDeviceMemory fogLightMem[2] = {};
    VkImageView fogLightView[2] = {};
    bool fogLightInit[2] = {};
    VkImage fogLightNonHazeImg[2] = {}; // FEAT-VOLFOG2
    VkDeviceMemory fogLightNonHazeMem[2] = {};
    VkImageView fogLightNonHazeView[2] = {};
    bool fogLightNonHazeInit[2] = {};
    VkImage fogVolImg = VK_NULL_HANDLE;
    VkDeviceMemory fogVolMem = VK_NULL_HANDLE;
    VkImageView fogVolView = VK_NULL_HANDLE;
    bool fogVolInit = false;
    VkImage fogVolNonHazeImg = VK_NULL_HANDLE; // FEAT-VOLFOG2
    VkDeviceMemory fogVolNonHazeMem = VK_NULL_HANDLE;
    VkImageView fogVolNonHazeView = VK_NULL_HANDLE;
    bool fogVolNonHazeInit = false;
    std::vector<BufferCopy> fogUbos;
    VkDescriptorSetLayout fogLightSetLayout = VK_NULL_HANDLE;
    VkPipelineLayout fogLightPipeLayout = VK_NULL_HANDLE;
    VkPipeline fogLightPipeline = VK_NULL_HANDLE;
    VkDescriptorPool fogLightDescPool = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> fogLightSets;
    VkDescriptorSetLayout fogIntSetLayout = VK_NULL_HANDLE;
    VkPipelineLayout fogIntPipeLayout = VK_NULL_HANDLE;
    VkPipeline fogIntPipeline = VK_NULL_HANDLE;
    VkDescriptorPool fogIntDescPool = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> fogIntSets;
    uint32_t fogWriteIdx = 0;
    bool fogValid = false;
    float fogPrevClipFromWorld[16] = {};
    float fogPrevCamPos[3] = {};
    std::string fogStage;
    uint32_t fogFrameIdx = 0;
    double fogWindOffX = 0.0;
    double fogWindOffZ = 0.0;
    double fogMist2OffX = 0.0; // FEAT-VOLFOG2
    double fogMist2OffY = 0.0;
    double fogMist2OffZ = 0.0;
    std::chrono::steady_clock::time_point fogPrevTime{};
    bool fogHasPrevTime = false;
    // FEAT-BOUNCE: baked bounce light storage buffer
    struct RetiredBounceBuf
    {
        BufferCopy buf{};
        uint32_t framesLeft = 0;
    };
    BufferCopy bounceDummyBuf{};
    BufferCopy bounceBuf{};
    uint64_t bounceUploadedGen = 0;
    std::vector<RetiredBounceBuf> bounceRetired;
    float bounceFade = 0.0f; // FEAT-BOUNCE2
    uint64_t bounceFadeGen = 0;
    std::chrono::steady_clock::time_point bounceFadeTime{};
    bool bounceHasFadeTime = false;
    std::string bounceStage;
    float reliefFade = 0.0f; // FEAT-RELIEF2
    std::chrono::steady_clock::time_point reliefFadeTime{};
    bool reliefHasFadeTime = false;
    std::string reliefStage;
    bool lastHasSun = false; // FEAT-T104
    std::string lastSunStage; // FEAT-T104
};

struct EnhState
{
    VkPipelineLayout dbgPipeLayout = VK_NULL_HANDLE; // FEAT-ENH2
    VkPipeline dbgPipeline = VK_NULL_HANDLE; // FEAT-ENH2
    bool dbgFailed = false; // FEAT-ENH2
    bool ready = false;
    bool failed = false;
    bool failLogged = false;
    uint32_t w = 0;
    uint32_t h = 0;
    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
    VkImage copyImage = VK_NULL_HANDLE;
    VkDeviceMemory copyMem = VK_NULL_HANDLE;
    VkImageView copyView = VK_NULL_HANDLE;
    VkImage grassMaskImage = VK_NULL_HANDLE; // FEAT-GRASSMASK
    VkDeviceMemory grassMaskMem = VK_NULL_HANDLE;
    VkImageView grassMaskView = VK_NULL_HANDLE;
    VkImageLayout grassMaskLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
    VkPipelineLayout pipeLayout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkDescriptorPool descPool = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> sets; // one per frame in flight
    std::vector<EnhVerifySlot> verify; // PROBE-ENH1
    uint64_t appliedFrames = 0; // PROBE-ENH1
    EnhFx fx; // FEAT-ENH4
    struct FxGapStats // FIX-SCN17
    {
        uint32_t comp3d = 0;
        uint32_t fx = 0;
        uint32_t nocam = 0;
        uint32_t noshadowmap = 0;
        uint32_t other = 0;
        std::chrono::steady_clock::time_point lastLog{};
        bool hasLastLog = false;
    } fxGap;
    struct FlashSample // FIX-SCN19: 3-composition ring for 1-frame flash detection
    {
        uint32_t totalCasterTris = 0;
        uint32_t largestCasterTris = 0;
        float largestCasterBbox = 0.0f;
        float maxBubbleRad = 0.0f;
        bool camOk = false;
        float camPos[3]{};
        float camFwd[3]{};
        uint32_t distinctCams = 0;
        uint64_t camTop1Sum = 0;
        uint64_t camTop2Sum = 0;
        uint32_t validMask = 0; // bit0=near, bit1=far, bit2=char, bit3=charFar
        int64_t nearSnapX = 0;
        int64_t nearSnapY = 0;
        uint64_t sceneryGen = 0;
    } flashRing[3];
    uint32_t flashCount = 0;
    uint32_t flashSecCount = 0;
    uint32_t flashLogInSec = 0;
    std::chrono::steady_clock::time_point flashSecStart{};
    bool hasFlashSecStart = false;
};

EnhState s_enh;

enum EnhFxGapOutcome // FIX-SCN17
{
    kFxGapFx = 0,
    kFxGapNoCam = 1,
    kFxGapNoShadowMap = 2,
    kFxGapOther = 3
};

void enhFxGapRecord(EnhFxGapOutcome outcome) // FIX-SCN17
{
    s_enh.fxGap.comp3d++;
    switch (outcome)
    {
    case kFxGapFx: s_enh.fxGap.fx++; break;
    case kFxGapNoCam: s_enh.fxGap.nocam++; break;
    case kFxGapNoShadowMap: s_enh.fxGap.noshadowmap++; break;
    default: s_enh.fxGap.other++; break;
    }
    const auto now = std::chrono::steady_clock::now();
    if (!s_enh.fxGap.hasLastLog ||
        std::chrono::duration_cast<std::chrono::seconds>(now - s_enh.fxGap.lastLog).count() >= 1)
    {
        s_enh.fxGap.lastLog = now;
        s_enh.fxGap.hasLastLog = true;
        ps2xSafeLog("[fxgap] comp3d=%u fx=%u nocam=%u noshadowmap=%u other=%u\n",
                    s_enh.fxGap.comp3d, s_enh.fxGap.fx, s_enh.fxGap.nocam,
                    s_enh.fxGap.noshadowmap, s_enh.fxGap.other);
    }
}

// FEAT-FSR1: camera motion vectors and single-sample depth for frame generation
struct EnhMotionPush // matches shaders/fx_motion.frag
{
    float prevFromCur[16]; // column-major: (pixel x, pixel y, depth, 1) -> previous pixel, homogeneous
    float sky[3][4];       // columns: (pixel x, pixel y, 1) -> previous pixel; sky[0][3]: 1 if moved
};
static_assert(sizeof(EnhMotionPush) <= 128, "push constants must fit in 128 bytes");

struct EnhMotion // FEAT-FSR1: lives as long as the render targets, independent of the Enhanced resources
{
    bool ready = false;
    bool failed = false;
    uint32_t w = 0;
    uint32_t h = 0;
    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
    VkImage motionImage = VK_NULL_HANDLE;
    VkDeviceMemory motionMem = VK_NULL_HANDLE;
    VkImageView motionView = VK_NULL_HANDLE;
    VkImage depthImage = VK_NULL_HANDLE;
    VkDeviceMemory depthMem = VK_NULL_HANDLE;
    VkImageView depthView = VK_NULL_HANDLE;
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED; // both images
    VkDescriptorSetLayout setLayout = VK_NULL_HANDLE; // same bindings as EnhState::setLayout
    VkPipelineLayout pipeLayout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkDescriptorPool descPool = VK_NULL_HANDLE;
    VkDescriptorSet genSet = VK_NULL_HANDLE;  // 1: scene depth
    VkDescriptorSet viewSet = VK_NULL_HANDLE; // 0: motion, 1: scene depth (debug view)
    uint64_t validFrame = 0; // host frame that last wrote the images
    bool hasPrev = false;
    bool historyValid = false; // FEAT-FSR2: the last motion written relates to a previous frame
    uint64_t prevFrame = 0;
    double prevClip[4][4] = {};
    VkViewport prevVp{};
    uint32_t statFrames = 0;
    uint32_t statMoved = 0;
    std::chrono::steady_clock::time_point statStart{};
};

EnhMotion s_motion; // FEAT-FSR1

bool enhVerifyOn() // PROBE-ENH1
{
    static const bool s_on = []() {
        const char *e = std::getenv("PS2X_ENH_VERIFY");
        return e && e[0] == '1';
    }();
    return s_on;
}

void enhDestroyBuffer(BufferCopy &b) // PROBE-ENH1
{
    if (b.buffer != VK_NULL_HANDLE)
        vkDestroyBuffer(s_vk.device, b.buffer, nullptr);
    if (b.memory != VK_NULL_HANDLE)
        vkFreeMemory(s_vk.device, b.memory, nullptr); // also unmaps
    b = BufferCopy{};
}

// FEAT-ENH4: same caller guarantee as enhanceDestroyTargets().
void enhDestroyEffects()
{
    EnhFx &fx = s_enh.fx;
    if (fx.pipeline != VK_NULL_HANDLE)
        vkDestroyPipeline(s_vk.device, fx.pipeline, nullptr);
    if (fx.pipeLayout != VK_NULL_HANDLE)
        vkDestroyPipelineLayout(s_vk.device, fx.pipeLayout, nullptr);
    if (fx.descPool != VK_NULL_HANDLE)
        vkDestroyDescriptorPool(s_vk.device, fx.descPool, nullptr); // frees the sets
    if (fx.setLayout != VK_NULL_HANDLE)
        vkDestroyDescriptorSetLayout(s_vk.device, fx.setLayout, nullptr);
    for (BufferCopy &b : fx.ubos)
        enhDestroyBuffer(b);
    for (uint32_t i = 0; i < kEnhLevels; ++i)
    {
        if (fx.levelView[i] != VK_NULL_HANDLE)
            vkDestroyImageView(s_vk.device, fx.levelView[i], nullptr);
        if (fx.level[i] != VK_NULL_HANDLE)
            vkDestroyImage(s_vk.device, fx.level[i], nullptr);
        if (fx.levelMem[i] != VK_NULL_HANDLE)
            vkFreeMemory(s_vk.device, fx.levelMem[i], nullptr);
    }
    if (fx.shistPipeline != VK_NULL_HANDLE) // FIX-SCN22
        vkDestroyPipeline(s_vk.device, fx.shistPipeline, nullptr);
    if (fx.shistPipeLayout != VK_NULL_HANDLE)
        vkDestroyPipelineLayout(s_vk.device, fx.shistPipeLayout, nullptr);
    if (fx.shistDescPool != VK_NULL_HANDLE)
        vkDestroyDescriptorPool(s_vk.device, fx.shistDescPool, nullptr);
    if (fx.shistSetLayout != VK_NULL_HANDLE)
        vkDestroyDescriptorSetLayout(s_vk.device, fx.shistSetLayout, nullptr);
    for (BufferCopy &b : fx.shistUbos)
        enhDestroyBuffer(b);
    for (int i = 0; i < 2; ++i)
    {
        if (fx.shistView[i] != VK_NULL_HANDLE)
            vkDestroyImageView(s_vk.device, fx.shistView[i], nullptr);
        if (fx.shistImg[i] != VK_NULL_HANDLE)
            vkDestroyImage(s_vk.device, fx.shistImg[i], nullptr);
        if (fx.shistMem[i] != VK_NULL_HANDLE)
            vkFreeMemory(s_vk.device, fx.shistMem[i], nullptr);
    }
    if (fx.bloomDownPipe != VK_NULL_HANDLE) // FIX-ATMO2
        vkDestroyPipeline(s_vk.device, fx.bloomDownPipe, nullptr);
    if (fx.bloomUpPipe != VK_NULL_HANDLE)
        vkDestroyPipeline(s_vk.device, fx.bloomUpPipe, nullptr);
    if (fx.bloomPipeLayout != VK_NULL_HANDLE)
        vkDestroyPipelineLayout(s_vk.device, fx.bloomPipeLayout, nullptr);
    if (fx.bloomDescPool != VK_NULL_HANDLE)
        vkDestroyDescriptorPool(s_vk.device, fx.bloomDescPool, nullptr);
    if (fx.bloomSetLayout != VK_NULL_HANDLE)
        vkDestroyDescriptorSetLayout(s_vk.device, fx.bloomSetLayout, nullptr);
    for (uint32_t i = 0; i < kBloomLevels; ++i)
    {
        if (fx.bloomView[i] != VK_NULL_HANDLE)
            vkDestroyImageView(s_vk.device, fx.bloomView[i], nullptr);
        if (fx.bloomImg[i] != VK_NULL_HANDLE)
            vkDestroyImage(s_vk.device, fx.bloomImg[i], nullptr);
        if (fx.bloomMem[i] != VK_NULL_HANDLE)
            vkFreeMemory(s_vk.device, fx.bloomMem[i], nullptr);
    }
    if (fx.cloudsPipeline != VK_NULL_HANDLE) // FEAT-T9
        vkDestroyPipeline(s_vk.device, fx.cloudsPipeline, nullptr);
    if (fx.cloudsPipeLayout != VK_NULL_HANDLE)
        vkDestroyPipelineLayout(s_vk.device, fx.cloudsPipeLayout, nullptr);
    if (fx.cloudsDescPool != VK_NULL_HANDLE)
        vkDestroyDescriptorPool(s_vk.device, fx.cloudsDescPool, nullptr);
    if (fx.cloudsSetLayout != VK_NULL_HANDLE)
        vkDestroyDescriptorSetLayout(s_vk.device, fx.cloudsSetLayout, nullptr);
    for (BufferCopy &b : fx.cloudUbos)
        enhDestroyBuffer(b);
    if (fx.cloudsView != VK_NULL_HANDLE)
        vkDestroyImageView(s_vk.device, fx.cloudsView, nullptr);
    if (fx.cloudsImg != VK_NULL_HANDLE)
        vkDestroyImage(s_vk.device, fx.cloudsImg, nullptr);
    if (fx.cloudsMem != VK_NULL_HANDLE)
        vkFreeMemory(s_vk.device, fx.cloudsMem, nullptr);
    if (fx.cloudNoiseSampler != VK_NULL_HANDLE)
        vkDestroySampler(s_vk.device, fx.cloudNoiseSampler, nullptr);
    if (fx.cloudNoiseView != VK_NULL_HANDLE)
        vkDestroyImageView(s_vk.device, fx.cloudNoiseView, nullptr);
    if (fx.cloudNoiseImg != VK_NULL_HANDLE)
        vkDestroyImage(s_vk.device, fx.cloudNoiseImg, nullptr);
    if (fx.cloudNoiseMem != VK_NULL_HANDLE)
        vkFreeMemory(s_vk.device, fx.cloudNoiseMem, nullptr);
    if (fx.groundTrailPipeline != VK_NULL_HANDLE) // FEAT-T13
        vkDestroyPipeline(s_vk.device, fx.groundTrailPipeline, nullptr);
    if (fx.groundTrailPipeLayout != VK_NULL_HANDLE)
        vkDestroyPipelineLayout(s_vk.device, fx.groundTrailPipeLayout, nullptr);
    if (fx.groundTrailDescPool != VK_NULL_HANDLE)
        vkDestroyDescriptorPool(s_vk.device, fx.groundTrailDescPool, nullptr);
    if (fx.groundTrailSetLayout != VK_NULL_HANDLE)
        vkDestroyDescriptorSetLayout(s_vk.device, fx.groundTrailSetLayout, nullptr);
    for (int i = 0; i < 2; ++i)
    {
        if (fx.groundTrailView[i] != VK_NULL_HANDLE)
            vkDestroyImageView(s_vk.device, fx.groundTrailView[i], nullptr);
        if (fx.groundTrailImg[i] != VK_NULL_HANDLE)
            vkDestroyImage(s_vk.device, fx.groundTrailImg[i], nullptr);
        if (fx.groundTrailMem[i] != VK_NULL_HANDLE)
            vkFreeMemory(s_vk.device, fx.groundTrailMem[i], nullptr);
    }
    enhDestroyBuffer(fx.glossStaging); // FEAT-T14
    if (fx.glossView != VK_NULL_HANDLE)
        vkDestroyImageView(s_vk.device, fx.glossView, nullptr);
    if (fx.glossImg != VK_NULL_HANDLE)
        vkDestroyImage(s_vk.device, fx.glossImg, nullptr);
    if (fx.glossMem != VK_NULL_HANDLE)
        vkFreeMemory(s_vk.device, fx.glossMem, nullptr);
    if (fx.fogLightPipeline != VK_NULL_HANDLE) // FEAT-VOLFOG
        vkDestroyPipeline(s_vk.device, fx.fogLightPipeline, nullptr);
    if (fx.fogLightPipeLayout != VK_NULL_HANDLE)
        vkDestroyPipelineLayout(s_vk.device, fx.fogLightPipeLayout, nullptr);
    if (fx.fogLightDescPool != VK_NULL_HANDLE)
        vkDestroyDescriptorPool(s_vk.device, fx.fogLightDescPool, nullptr);
    if (fx.fogLightSetLayout != VK_NULL_HANDLE)
        vkDestroyDescriptorSetLayout(s_vk.device, fx.fogLightSetLayout, nullptr);
    if (fx.fogIntPipeline != VK_NULL_HANDLE)
        vkDestroyPipeline(s_vk.device, fx.fogIntPipeline, nullptr);
    if (fx.fogIntPipeLayout != VK_NULL_HANDLE)
        vkDestroyPipelineLayout(s_vk.device, fx.fogIntPipeLayout, nullptr);
    if (fx.fogIntDescPool != VK_NULL_HANDLE)
        vkDestroyDescriptorPool(s_vk.device, fx.fogIntDescPool, nullptr);
    if (fx.fogIntSetLayout != VK_NULL_HANDLE)
        vkDestroyDescriptorSetLayout(s_vk.device, fx.fogIntSetLayout, nullptr);
    for (BufferCopy &b : fx.fogUbos)
        enhDestroyBuffer(b);
    for (int i = 0; i < 2; ++i)
    {
        if (fx.fogLightView[i] != VK_NULL_HANDLE)
            vkDestroyImageView(s_vk.device, fx.fogLightView[i], nullptr);
        if (fx.fogLightImg[i] != VK_NULL_HANDLE)
            vkDestroyImage(s_vk.device, fx.fogLightImg[i], nullptr);
        if (fx.fogLightMem[i] != VK_NULL_HANDLE)
            vkFreeMemory(s_vk.device, fx.fogLightMem[i], nullptr);
        if (fx.fogLightNonHazeView[i] != VK_NULL_HANDLE) // FEAT-VOLFOG2
            vkDestroyImageView(s_vk.device, fx.fogLightNonHazeView[i], nullptr);
        if (fx.fogLightNonHazeImg[i] != VK_NULL_HANDLE)
            vkDestroyImage(s_vk.device, fx.fogLightNonHazeImg[i], nullptr);
        if (fx.fogLightNonHazeMem[i] != VK_NULL_HANDLE)
            vkFreeMemory(s_vk.device, fx.fogLightNonHazeMem[i], nullptr);
    }
    if (fx.fogVolView != VK_NULL_HANDLE)
        vkDestroyImageView(s_vk.device, fx.fogVolView, nullptr);
    if (fx.fogVolImg != VK_NULL_HANDLE)
        vkDestroyImage(s_vk.device, fx.fogVolImg, nullptr);
    if (fx.fogVolMem != VK_NULL_HANDLE)
        vkFreeMemory(s_vk.device, fx.fogVolMem, nullptr);
    if (fx.fogVolNonHazeView != VK_NULL_HANDLE) // FEAT-VOLFOG2
        vkDestroyImageView(s_vk.device, fx.fogVolNonHazeView, nullptr);
    if (fx.fogVolNonHazeImg != VK_NULL_HANDLE)
        vkDestroyImage(s_vk.device, fx.fogVolNonHazeImg, nullptr);
    if (fx.fogVolNonHazeMem != VK_NULL_HANDLE)
        vkFreeMemory(s_vk.device, fx.fogVolNonHazeMem, nullptr);
    if (fx.addMaskView != VK_NULL_HANDLE) // FEAT-T111
        vkDestroyImageView(s_vk.device, fx.addMaskView, nullptr);
    if (fx.addMaskImg != VK_NULL_HANDLE)
        vkDestroyImage(s_vk.device, fx.addMaskImg, nullptr);
    if (fx.addMaskMem != VK_NULL_HANDLE)
        vkFreeMemory(s_vk.device, fx.addMaskMem, nullptr);
    if (fx.addMaskResolveView != VK_NULL_HANDLE)
        vkDestroyImageView(s_vk.device, fx.addMaskResolveView, nullptr);
    if (fx.addMaskResolveImg != VK_NULL_HANDLE)
        vkDestroyImage(s_vk.device, fx.addMaskResolveImg, nullptr);
    if (fx.addMaskResolveMem != VK_NULL_HANDLE)
        vkFreeMemory(s_vk.device, fx.addMaskResolveMem, nullptr);
    enhDestroyBuffer(fx.bounceBuf); // FEAT-BOUNCE
    enhDestroyBuffer(fx.bounceDummyBuf); // FEAT-BOUNCE
    for (EnhFx::RetiredBounceBuf &rb : fx.bounceRetired) // FEAT-BOUNCE
        enhDestroyBuffer(rb.buf);
    fx.bounceRetired.clear();
    fx = EnhFx{};
}

// FEAT-FSR1: same caller guarantee as enhanceDestroyTargets().
void enhDestroyMotion()
{
    EnhMotion &m = s_motion;
    if (m.pipeline != VK_NULL_HANDLE)
        vkDestroyPipeline(s_vk.device, m.pipeline, nullptr);
    if (m.pipeLayout != VK_NULL_HANDLE)
        vkDestroyPipelineLayout(s_vk.device, m.pipeLayout, nullptr);
    if (m.descPool != VK_NULL_HANDLE)
        vkDestroyDescriptorPool(s_vk.device, m.descPool, nullptr);
    if (m.setLayout != VK_NULL_HANDLE)
        vkDestroyDescriptorSetLayout(s_vk.device, m.setLayout, nullptr);
    if (m.motionView != VK_NULL_HANDLE)
        vkDestroyImageView(s_vk.device, m.motionView, nullptr);
    if (m.motionImage != VK_NULL_HANDLE)
        vkDestroyImage(s_vk.device, m.motionImage, nullptr);
    if (m.motionMem != VK_NULL_HANDLE)
        vkFreeMemory(s_vk.device, m.motionMem, nullptr);
    if (m.depthView != VK_NULL_HANDLE)
        vkDestroyImageView(s_vk.device, m.depthView, nullptr);
    if (m.depthImage != VK_NULL_HANDLE)
        vkDestroyImage(s_vk.device, m.depthImage, nullptr);
    if (m.depthMem != VK_NULL_HANDLE)
        vkFreeMemory(s_vk.device, m.depthMem, nullptr);
    m = EnhMotion{};
}

struct EnhSunState // FIX-SUN1: 1x1 sky-visibility average + alpha-only viewport writeback
{
    bool ready = false;
    bool failed = false;
    bool visReady = false;
    bool visLayoutInit = false;
    VkImage visImage = VK_NULL_HANDLE;
    VkDeviceMemory visMem = VK_NULL_HANDLE;
    VkImageView visView = VK_NULL_HANDLE;
    VkDescriptorSetLayout visSetLayout = VK_NULL_HANDLE;
    VkPipelineLayout visPipeLayout = VK_NULL_HANDLE;
    VkPipeline visPipeline = VK_NULL_HANDLE;
    VkDescriptorPool visDescPool = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> visSets;
    VkDescriptorSetLayout applySetLayout = VK_NULL_HANDLE;
    VkPipelineLayout applyPipeLayout = VK_NULL_HANDLE;
    VkPipeline applyPipeline = VK_NULL_HANDLE;
    VkDescriptorPool applyDescPool = VK_NULL_HANDLE;
    VkDescriptorSet applySet = VK_NULL_HANDLE;
    double worldFromNdc[4][4] = {}; // FEAT-LIGHT1
    float camPos[3] = {};           // FEAT-LIGHT1
    bool hasFrameMat = false;       // FEAT-LIGHT1
};
EnhSunState s_sun;
std::mutex s_sunDirMutex; // FEAT-LIGHT1
bool s_sunHasLastDir = false; // FEAT-LIGHT1
float s_sunLastDir[3]{}; // FEAT-LIGHT1
float s_sunLastCam[3]{}; // FEAT-LIGHT1

void enhDestroySunFlare() // FIX-SUN1
{
    if (s_sun.visPipeline != VK_NULL_HANDLE)
        vkDestroyPipeline(s_vk.device, s_sun.visPipeline, nullptr);
    if (s_sun.visPipeLayout != VK_NULL_HANDLE)
        vkDestroyPipelineLayout(s_vk.device, s_sun.visPipeLayout, nullptr);
    if (s_sun.visDescPool != VK_NULL_HANDLE)
        vkDestroyDescriptorPool(s_vk.device, s_sun.visDescPool, nullptr);
    if (s_sun.visSetLayout != VK_NULL_HANDLE)
        vkDestroyDescriptorSetLayout(s_vk.device, s_sun.visSetLayout, nullptr);
    if (s_sun.applyPipeline != VK_NULL_HANDLE)
        vkDestroyPipeline(s_vk.device, s_sun.applyPipeline, nullptr);
    if (s_sun.applyPipeLayout != VK_NULL_HANDLE)
        vkDestroyPipelineLayout(s_vk.device, s_sun.applyPipeLayout, nullptr);
    if (s_sun.applyDescPool != VK_NULL_HANDLE)
        vkDestroyDescriptorPool(s_vk.device, s_sun.applyDescPool, nullptr);
    if (s_sun.applySetLayout != VK_NULL_HANDLE)
        vkDestroyDescriptorSetLayout(s_vk.device, s_sun.applySetLayout, nullptr);
    if (s_sun.visView != VK_NULL_HANDLE)
        vkDestroyImageView(s_vk.device, s_sun.visView, nullptr);
    if (s_sun.visImage != VK_NULL_HANDLE)
        vkDestroyImage(s_vk.device, s_sun.visImage, nullptr);
    if (s_sun.visMem != VK_NULL_HANDLE)
        vkFreeMemory(s_vk.device, s_sun.visMem, nullptr);
    s_sun = EnhSunState{};
}

void enhDestroyColorReadback(); // FEAT-COLOR

// Caller guarantees the GPU is not using any of these (device idle, or never submitted).
// The Enhanced post stage only. // FEAT-FSR1
void enhDestroyPostTargets()
{
    if (s_vk.device == VK_NULL_HANDLE)
        return;
    for (EnhVerifySlot &slot : s_enh.verify) // PROBE-ENH1
    {
        enhDestroyBuffer(slot.before);
        enhDestroyBuffer(slot.after);
    }
    s_enh.verify.clear(); // PROBE-ENH1
    enhDestroyEffects(); // FEAT-ENH4
    enhDestroySunFlare(); // FIX-SUN1

    if (s_enh.dbgPipeline != VK_NULL_HANDLE) // FEAT-ENH2
        vkDestroyPipeline(s_vk.device, s_enh.dbgPipeline, nullptr);
    if (s_enh.dbgPipeLayout != VK_NULL_HANDLE) // FEAT-ENH2
        vkDestroyPipelineLayout(s_vk.device, s_enh.dbgPipeLayout, nullptr);
    s_enh.dbgPipeline = VK_NULL_HANDLE; // FEAT-ENH2
    s_enh.dbgPipeLayout = VK_NULL_HANDLE; // FEAT-ENH2
    s_enh.dbgFailed = false; // FEAT-ENH2
    if (s_enh.pipeline != VK_NULL_HANDLE)
        vkDestroyPipeline(s_vk.device, s_enh.pipeline, nullptr);
    if (s_enh.pipeLayout != VK_NULL_HANDLE)
        vkDestroyPipelineLayout(s_vk.device, s_enh.pipeLayout, nullptr);
    if (s_enh.descPool != VK_NULL_HANDLE)
        vkDestroyDescriptorPool(s_vk.device, s_enh.descPool, nullptr);
    if (s_enh.setLayout != VK_NULL_HANDLE)
        vkDestroyDescriptorSetLayout(s_vk.device, s_enh.setLayout, nullptr);
    if (s_enh.copyView != VK_NULL_HANDLE)
        vkDestroyImageView(s_vk.device, s_enh.copyView, nullptr);
    if (s_enh.copyImage != VK_NULL_HANDLE)
        vkDestroyImage(s_vk.device, s_enh.copyImage, nullptr);
    if (s_enh.copyMem != VK_NULL_HANDLE)
        vkFreeMemory(s_vk.device, s_enh.copyMem, nullptr);
    enhDestroyColorReadback(); // FEAT-COLOR
    if (s_enh.grassMaskView != VK_NULL_HANDLE) // FEAT-GRASSMASK
        vkDestroyImageView(s_vk.device, s_enh.grassMaskView, nullptr);
    if (s_enh.grassMaskImage != VK_NULL_HANDLE)
        vkDestroyImage(s_vk.device, s_enh.grassMaskImage, nullptr);
    if (s_enh.grassMaskMem != VK_NULL_HANDLE)
        vkFreeMemory(s_vk.device, s_enh.grassMaskMem, nullptr);

    s_enh.pipeline = VK_NULL_HANDLE;
    s_enh.pipeLayout = VK_NULL_HANDLE;
    s_enh.descPool = VK_NULL_HANDLE;
    s_enh.setLayout = VK_NULL_HANDLE;
    s_enh.copyView = VK_NULL_HANDLE;
    s_enh.copyImage = VK_NULL_HANDLE;
    s_enh.copyMem = VK_NULL_HANDLE;
    s_enh.grassMaskView = VK_NULL_HANDLE; // FEAT-GRASSMASK
    s_enh.grassMaskImage = VK_NULL_HANDLE;
    s_enh.grassMaskMem = VK_NULL_HANDLE;
    s_enh.grassMaskLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    s_enh.sets.clear();
    s_enh.ready = false;
    s_enh.failed = false;
    s_enh.w = 0;
    s_enh.h = 0;
}

struct GrassUniforms // FEAT-GRASSLOOK FEAT-GRASSSOFT FIX-GRASSBLEED FEAT-WIND2: std140, matches grass.vert / grass.frag
{
    float clipFromWorld[16];
    float worldFromClip[16];
    float camPos[4];     // xyz = camera pos, w = time (s, wrapped)
    float sunDir[4];     // xyz = toward sun, w = valid (>0.5)
    float sunColor[4];   // rgb = s.light.sun
    float look[4];       // x = shine, y = gloss, z = translucency, w = rootBlend
    float wind[4];       // x = strength, y = speed, z = angle (rad), w = gust
    float extra[4];      // x = tipBright, y = softness, z = gustSize, w = maxDist
    float viewportUv[4]; // xy = vp.xy / target, zw = vp.zw / target
    float windOff[4];    // xy = broadOffXZ, zw = rippleOffXZ
    float windOff2[4];   // xy = turbOffXZ, z = lull, w = 0
    float pushGrid[4];   // FEAT-GRASSPUSH: x=originX, y=originZ, z=cellSize, w=enabled
};
static_assert(sizeof(GrassUniforms) == (2 * 16 + 10 * 4) * sizeof(float), "std140 layout"); // FEAT-GRASSLOOK FEAT-GRASSSOFT FIX-GRASSBLEED FEAT-WIND2 FEAT-GRASSPUSH

struct GrassPush // FEAT-GRASS FEAT-GRASSLOOK
{
    float widthScale;
};

struct GrassMaskBatch // FEAT-GRASSMASK FEAT-GRASSSOFT
{
    uint32_t firstBlade = 0;
    uint32_t drawCount = 0;
    float widthScale = 1.0f;
    int preset = 0;
};

struct GrassFrameBuf // FEAT-GRASS FEAT-GRASSLOOK
{
    BufferCopy buf{};
    uint32_t capacity = 0;
    uint64_t builtVersion = 0;
    BufferCopy ubo{};
    BufferCopy pushBuf{}; // FEAT-GRASSPUSH
    VkDescriptorSet descSet = VK_NULL_HANDLE;
};

struct GrassState // FEAT-GRASS FEAT-GRASSLOOK FEAT-GRASSMASK
{
    VkDescriptorSetLayout descSetLayout = VK_NULL_HANDLE;
    VkDescriptorPool descPool = VK_NULL_HANDLE;
    VkPipelineLayout pipeLayout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkDescriptorSetLayout maskDescSetLayout = VK_NULL_HANDLE;
    VkDescriptorPool maskDescPool = VK_NULL_HANDLE;
    VkDescriptorSet maskDescSet = VK_NULL_HANDLE;
    VkPipelineLayout maskPipeLayout = VK_NULL_HANDLE;
    VkPipeline maskPipeline = VK_NULL_HANDLE;
    bool maskMsaa = false;
    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
    std::vector<GrassFrameBuf> frameBufs;
    std::vector<GrassMaskBatch> lastDrawnBatches;
    uint32_t lastFrameIdx = 0;
    bool lastDrewGrass = false;
} s_grass;

void enhDestroyGrass() // FEAT-GRASS FEAT-GRASSLOOK FEAT-GRASSMASK
{
    if (s_vk.device == VK_NULL_HANDLE)
        return;
    if (s_grass.maskPipeline != VK_NULL_HANDLE)
    {
        vkDestroyPipeline(s_vk.device, s_grass.maskPipeline, nullptr);
        s_grass.maskPipeline = VK_NULL_HANDLE;
    }
    if (s_grass.maskPipeLayout != VK_NULL_HANDLE)
    {
        vkDestroyPipelineLayout(s_vk.device, s_grass.maskPipeLayout, nullptr);
        s_grass.maskPipeLayout = VK_NULL_HANDLE;
    }
    if (s_grass.maskDescPool != VK_NULL_HANDLE)
    {
        vkDestroyDescriptorPool(s_vk.device, s_grass.maskDescPool, nullptr);
        s_grass.maskDescPool = VK_NULL_HANDLE;
        s_grass.maskDescSet = VK_NULL_HANDLE;
    }
    if (s_grass.maskDescSetLayout != VK_NULL_HANDLE)
    {
        vkDestroyDescriptorSetLayout(s_vk.device, s_grass.maskDescSetLayout, nullptr);
        s_grass.maskDescSetLayout = VK_NULL_HANDLE;
    }
    s_grass.lastDrawnBatches.clear();
    s_grass.lastDrewGrass = false;
    if (s_grass.pipeline != VK_NULL_HANDLE)
    {
        vkDestroyPipeline(s_vk.device, s_grass.pipeline, nullptr);
        s_grass.pipeline = VK_NULL_HANDLE;
    }
    if (s_grass.pipeLayout != VK_NULL_HANDLE)
    {
        vkDestroyPipelineLayout(s_vk.device, s_grass.pipeLayout, nullptr);
        s_grass.pipeLayout = VK_NULL_HANDLE;
    }
    if (s_grass.descPool != VK_NULL_HANDLE)
    {
        vkDestroyDescriptorPool(s_vk.device, s_grass.descPool, nullptr);
        s_grass.descPool = VK_NULL_HANDLE;
    }
    if (s_grass.descSetLayout != VK_NULL_HANDLE)
    {
        vkDestroyDescriptorSetLayout(s_vk.device, s_grass.descSetLayout, nullptr);
        s_grass.descSetLayout = VK_NULL_HANDLE;
    }
    for (GrassFrameBuf &fb : s_grass.frameBufs)
    {
        enhDestroyBuffer(fb.buf);
        enhDestroyBuffer(fb.ubo);
        enhDestroyBuffer(fb.pushBuf); // FEAT-GRASSPUSH
        fb = GrassFrameBuf{};
    }
    s_grass.frameBufs.clear();
}

// Same caller guarantee. Everything tied to the render targets. // FEAT-FSR1
void enhanceDestroyTargets()
{
    if (s_vk.device == VK_NULL_HANDLE)
        return;
    enhDestroyGrass(); // FEAT-GRASS
    enhDestroyMotion();
    enhDestroyPostTargets();
}

bool enhCreatePipeline(VkShaderModule vert, VkShaderModule frag, VkPipelineLayout layout,
                       VkFormat depthFmt, VkPipeline &outPipeline, // FEAT-ENH2
                       const VkFormat *targetFmts = nullptr, uint32_t targetCount = 0,
                       bool additiveBlend = false) // FEAT-FSR1: own single-sample targets // FIX-ATMO2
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

    VkPipelineVertexInputStateCreateInfo vi{};
    vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;

    VkPipelineInputAssemblyStateCreateInfo ia{};
    ia.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineViewportStateCreateInfo vp{};
    vp.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    vp.viewportCount = 1;
    vp.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rs{};
    rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo ms{};
    ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    ms.rasterizationSamples = targetFmts ? VK_SAMPLE_COUNT_1_BIT : s_vk.msaaSamples; // FEAT-FSR1

    VkPipelineDepthStencilStateCreateInfo ds{};
    ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    ds.depthTestEnable = VK_FALSE;
    ds.depthWriteEnable = VK_FALSE;
    ds.depthCompareOp = VK_COMPARE_OP_ALWAYS;

    VkPipelineColorBlendAttachmentState cbAtt{};
    cbAtt.blendEnable = additiveBlend ? VK_TRUE : VK_FALSE; // FIX-ATMO2
    if (additiveBlend)
    {
        cbAtt.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
        cbAtt.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
        cbAtt.colorBlendOp = VK_BLEND_OP_ADD;
        cbAtt.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        cbAtt.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        cbAtt.alphaBlendOp = VK_BLEND_OP_ADD;
    }
    cbAtt.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                           VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

    VkPipelineColorBlendStateCreateInfo cb{};
    cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    const VkPipelineColorBlendAttachmentState cbAtts[2] = {cbAtt, cbAtt}; // FEAT-FSR1
    cb.attachmentCount = targetFmts ? targetCount : 1;
    cb.pAttachments = cbAtts;

    VkDynamicState dynStates[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dyn{};
    dyn.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dyn.dynamicStateCount = 2;
    dyn.pDynamicStates = dynStates;

    // Same colour format as the main pipelines (getOrCreatePipeline).
    VkFormat colorFmt = VK_FORMAT_R8G8B8A8_UNORM;
    VkPipelineRenderingCreateInfo rend{};
    rend.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    rend.colorAttachmentCount = targetFmts ? targetCount : 1; // FEAT-FSR1
    rend.pColorAttachmentFormats = targetFmts ? targetFmts : &colorFmt;
    rend.depthAttachmentFormat = depthFmt; // FEAT-ENH2

    VkGraphicsPipelineCreateInfo pci{};
    pci.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pci.pNext = &rend;
    pci.stageCount = 2;
    pci.pStages = stages;
    pci.pVertexInputState = &vi;
    pci.pInputAssemblyState = &ia;
    pci.pViewportState = &vp;
    pci.pRasterizationState = &rs;
    pci.pMultisampleState = &ms;
    pci.pDepthStencilState = &ds;
    pci.pColorBlendState = &cb;
    pci.pDynamicState = &dyn;
    pci.layout = layout;

    return vkCreateGraphicsPipelines(s_vk.device, VK_NULL_HANDLE, 1, &pci, nullptr, &outPipeline) == VK_SUCCESS;
}

bool enhLoadPipeline(const char *fragName, VkPipelineLayout layout, VkFormat depthFmt, VkPipeline &outPipeline,
                     const VkFormat *targetFmts = nullptr, uint32_t targetCount = 0,
                     bool additiveBlend = false) // FEAT-FSR1 // FIX-ATMO2
{
    const std::filesystem::path shaderDir = getExeDir() / "shaders";
    const VkShaderModule vert = createShaderModuleFromFile(shaderDir / "fx_full.vert.spv");
    const VkShaderModule frag = createShaderModuleFromFile(shaderDir / fragName);
    const bool ok = vert != VK_NULL_HANDLE && frag != VK_NULL_HANDLE &&
                    enhCreatePipeline(vert, frag, layout, depthFmt, outPipeline, targetFmts, targetCount, additiveBlend);
    if (vert != VK_NULL_HANDLE)
        vkDestroyShaderModule(s_vk.device, vert, nullptr);
    if (frag != VK_NULL_HANDLE)
        vkDestroyShaderModule(s_vk.device, frag, nullptr);
    return ok;
}

bool enhCreateResources()
{
    if (!createImageAndView(s_vk.targetW, s_vk.targetH, VK_FORMAT_R8G8B8A8_UNORM, VK_SAMPLE_COUNT_1_BIT,
                            VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                                VK_IMAGE_USAGE_TRANSFER_SRC_BIT, // FEAT-ENH4: source of the downsample chain
                            VK_IMAGE_ASPECT_COLOR_BIT, s_enh.copyImage, s_enh.copyMem, s_enh.copyView))
        return false;
    if (!createImageAndView(s_vk.targetW, s_vk.targetH, VK_FORMAT_R8G8B8A8_UNORM, VK_SAMPLE_COUNT_1_BIT, // FEAT-GRASSMASK
                            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                                VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                            VK_IMAGE_ASPECT_COLOR_BIT, s_enh.grassMaskImage, s_enh.grassMaskMem, s_enh.grassMaskView))
        return false;
    s_enh.grassMaskLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    // 0: colour copy, 1: depth (read only by the debug views) // FEAT-ENH2
    VkDescriptorSetLayoutBinding bindings[2]{};
    bindings[0] = {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    bindings[1] = {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo dslci{};
    dslci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    dslci.bindingCount = 2;
    dslci.pBindings = bindings;
    if (vkCreateDescriptorSetLayout(s_vk.device, &dslci, nullptr, &s_enh.setLayout) != VK_SUCCESS)
        return false;

    VkPipelineLayoutCreateInfo plci{};
    plci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    plci.setLayoutCount = 1;
    plci.pSetLayouts = &s_enh.setLayout;
    if (vkCreatePipelineLayout(s_vk.device, &plci, nullptr, &s_enh.pipeLayout) != VK_SUCCESS)
        return false;

    VkDescriptorPoolSize poolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2u * s_vk.framesInFlight};
    VkDescriptorPoolCreateInfo dpci{};
    dpci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    dpci.maxSets = s_vk.framesInFlight;
    dpci.poolSizeCount = 1;
    dpci.pPoolSizes = &poolSize;
    if (vkCreateDescriptorPool(s_vk.device, &dpci, nullptr, &s_enh.descPool) != VK_SUCCESS)
        return false;

    const SamplerKey sampKey{rdgfx::TextureFilter::Nearest, rdgfx::TextureFilter::Nearest,
                             rdgfx::TextureWrap::Clamp, rdgfx::TextureWrap::Clamp};
    const VkSampler sampler = getOrCreateSampler(sampKey);
    if (sampler == VK_NULL_HANDLE)
        return false;

    s_enh.sets.assign(s_vk.framesInFlight, VK_NULL_HANDLE);
    for (uint32_t i = 0; i < s_vk.framesInFlight; ++i)
    {
        VkDescriptorSetAllocateInfo dsai{};
        dsai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        dsai.descriptorPool = s_enh.descPool;
        dsai.descriptorSetCount = 1;
        dsai.pSetLayouts = &s_enh.setLayout;
        if (vkAllocateDescriptorSets(s_vk.device, &dsai, &s_enh.sets[i]) != VK_SUCCESS)
            return false;

        VkDescriptorImageInfo info{sampler, s_enh.copyView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = s_enh.sets[i];
        write.dstBinding = 0;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &info;
        vkUpdateDescriptorSets(s_vk.device, 1, &write, 0, nullptr);

        // FEAT-ENH2: depthView is already depth-only; it lives exactly as long as these resources
        info = {sampler, s_vk.depthView, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
        write.dstBinding = 1;
        vkUpdateDescriptorSets(s_vk.device, 1, &write, 0, nullptr);
    }

    return enhLoadPipeline("fx_composite.frag.spv", s_enh.pipeLayout, VK_FORMAT_D32_SFLOAT, s_enh.pipeline);
}

bool enhEnsureResources()
{
    // Size changes also go through destroyTargets(), which drops everything here after a device idle.
    const bool same = s_enh.w == s_vk.targetW && s_enh.h == s_vk.targetH && s_enh.samples == s_vk.msaaSamples;
    if (same && (s_enh.ready || s_enh.failed))
        return s_enh.ready;

    if (s_enh.ready)
        vkDeviceWaitIdle(s_vk.device); // only on a mismatch, never per frame
    enhDestroyPostTargets(); // FEAT-FSR1: may run mid-frame, after the motion pass was recorded

    const bool ok = enhCreateResources();
    if (!ok)
        enhDestroyPostTargets(); // FEAT-FSR1
    s_enh.w = s_vk.targetW;
    s_enh.h = s_vk.targetH;
    s_enh.samples = s_vk.msaaSamples;
    s_enh.ready = ok;
    s_enh.failed = !ok;

    if (ok)
    {
        ps2xSafeLog("[enh] on w=%u h=%u msaa=%d\n", s_enh.w, s_enh.h, static_cast<int>(s_enh.samples));
    }
    else if (!s_enh.failLogged)
    {
        s_enh.failLogged = true;
        ps2xSafeLog("[enh] resource creation failed, post stage disabled\n");
    }
    return ok;
}

void enhMemoryBarrier(VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess,
                      VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess)
{
    VkMemoryBarrier2 mb{};
    mb.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    mb.srcStageMask = srcStage;
    mb.srcAccessMask = srcAccess;
    mb.dstStageMask = dstStage;
    mb.dstAccessMask = dstAccess;

    VkDependencyInfo dep{};
    dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dep.memoryBarrierCount = 1;
    dep.pMemoryBarriers = &mb;
    vkCmdPipelineBarrier2(s_vk.cmd, &dep);
}

// Depth (and MSAA colour) written by the previous rendering instance must be visible to the next LOAD.
void enhAttachmentBarrier()
{
    const VkPipelineStageFlags2 stages = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT |
                                         VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                                         VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    enhMemoryBarrier(stages,
                     VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                     stages,
                     VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT |
                         VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
}

void enhEndRendering()
{
    if (!s_vk.inRenderPass)
        return;
    vkCmdEndRendering(s_vk.cmd); // resolves MSAA
    s_vk.inRenderPass = false;
    invalidateCommandBufferState();
}

void enhColorToTransferSrc(VkImage image, VkImageLayout &layout)
{
    imageBarrier(s_vk.cmd, image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT,
                 layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    layout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
}

void enhColorToAttachment(VkImage image, VkImageLayout &layout)
{
    imageBarrier(s_vk.cmd, image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                 VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 layout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
}

void enhCopyToBuffer(VkImage image, VkBuffer buffer) // PROBE-ENH1
{
    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {s_vk.targetW, s_vk.targetH, 1u};
    vkCmdCopyImageToBuffer(s_vk.cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &region);
}

// Returns the slot to record into for this frame, or nullptr when this frame is not verified.
EnhVerifySlot *enhVerifyAcquire() // PROBE-ENH1
{
    if (!enhVerifyOn())
        return nullptr;
    if ((++s_enh.appliedFrames % 60u) != 0u)
        return nullptr;
    if (s_enh.verify.size() != s_vk.framesInFlight)
        s_enh.verify.resize(s_vk.framesInFlight);

    EnhVerifySlot &slot = s_enh.verify[s_vk.curFrame];
    if (slot.pending)
        return nullptr; // a second apply in the same frame

    if (slot.before.buffer == VK_NULL_HANDLE || slot.after.buffer == VK_NULL_HANDLE)
    {
        const VkDeviceSize bytes = static_cast<VkDeviceSize>(s_vk.targetW) * s_vk.targetH * 4u;
        if (!createHostBuffer(bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, slot.before) ||
            !createHostBuffer(bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, slot.after))
        {
            enhDestroyBuffer(slot.before);
            enhDestroyBuffer(slot.after);
            return nullptr;
        }
    }
    slot.frame = s_enh.appliedFrames;
    slot.w = s_vk.targetW;
    slot.h = s_vk.targetH;
    return &slot;
}

enum ColorReqKind // FEAT-COLOR
{
    kColorReqPick = 0,
    kColorReqGrid = 1
};

struct ColorSampleCell // FEAT-COLOR
{
    bool valid = false;
    int32_t px = 0;
    int32_t py = 0;
};

struct ColorSampleReq // FEAT-COLOR
{
    ColorReqKind kind = kColorReqPick;
    int32_t pickX = 0;
    int32_t pickY = 0;
    RdGrassStroke stroke{};
    bool hasPickedRef = false;
    ColorSampleCell cells[64]{};
    int32_t rectX = 0;
    int32_t rectY = 0;
    uint32_t rectW = 0;
    uint32_t rectH = 0;
};

struct ColorReadbackState // FEAT-COLOR
{
    std::vector<ColorSampleReq> queue;
    bool inFlight = false;
    bool recorded = false;
    uint32_t frameIdx = 0;
    ColorSampleReq active{};
    BufferCopy buf{};
    VkDeviceSize bufCap = 0;
    bool coherent = true;
} s_colorReadback;

bool createColorReadbackBuffer(VkDeviceSize size, BufferCopy &out, bool &outCoherent) // FEAT-COLOR
{
    VkBufferCreateInfo bci{};
    bci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bci.size = size;
    bci.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(s_vk.device, &bci, nullptr, &out.buffer) != VK_SUCCESS)
        return false;

    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(s_vk.device, out.buffer, &req);
    uint32_t memType = findMemoryType(
        req.memoryTypeBits,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
    if (memType == UINT32_MAX)
    {
        memType = findMemoryType(
            req.memoryTypeBits,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    }
    if (memType == UINT32_MAX)
    {
        vkDestroyBuffer(s_vk.device, out.buffer, nullptr);
        out.buffer = VK_NULL_HANDLE;
        return false;
    }

    VkPhysicalDeviceMemoryProperties mp{};
    vkGetPhysicalDeviceMemoryProperties(s_vk.physicalDevice, &mp);
    outCoherent = (mp.memoryTypes[memType].propertyFlags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) != 0;

    VkMemoryAllocateInfo mai{};
    mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = memType;
    if (vkAllocateMemory(s_vk.device, &mai, nullptr, &out.memory) != VK_SUCCESS)
    {
        vkDestroyBuffer(s_vk.device, out.buffer, nullptr);
        out.buffer = VK_NULL_HANDLE;
        return false;
    }
    if (vkBindBufferMemory(s_vk.device, out.buffer, out.memory, 0) != VK_SUCCESS ||
        vkMapMemory(s_vk.device, out.memory, 0, size, 0, &out.mapped) != VK_SUCCESS)
    {
        enhDestroyBuffer(out);
        return false;
    }
    return true;
}

void enhDestroyColorReadback() // FEAT-COLOR
{
    enhDestroyBuffer(s_colorReadback.buf);
    s_colorReadback.bufCap = 0;
    s_colorReadback.coherent = true;
    s_colorReadback.inFlight = false;
    s_colorReadback.recorded = false;
    s_colorReadback.queue.clear();
}

void enhanceColorCollect(uint32_t frameIdx) // FEAT-COLOR: called only after frameIdx fence signalled
{
    if (!s_colorReadback.inFlight || !s_colorReadback.recorded || s_colorReadback.frameIdx != frameIdx)
        return;

    const ColorSampleReq &req = s_colorReadback.active;
    if (s_colorReadback.buf.mapped && req.rectW > 0 && req.rectH > 0)
    {
        if (!s_colorReadback.coherent)
        {
            VkMappedMemoryRange range{};
            range.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
            range.memory = s_colorReadback.buf.memory;
            range.offset = 0;
            range.size = VK_WHOLE_SIZE;
            vkInvalidateMappedMemoryRanges(s_vk.device, 1, &range);
        }

        const uint8_t *pxData = static_cast<const uint8_t *>(s_colorReadback.buf.mapped);
        auto readPixel = [&](int32_t x, int32_t y, float outRgb[3]) {
            const int32_t cx = std::clamp(x, req.rectX, req.rectX + static_cast<int32_t>(req.rectW) - 1);
            const int32_t cy = std::clamp(y, req.rectY, req.rectY + static_cast<int32_t>(req.rectH) - 1);
            const size_t off = (static_cast<size_t>(cy - req.rectY) * req.rectW + static_cast<size_t>(cx - req.rectX)) * 4u;
            outRgb[0] = static_cast<float>(pxData[off + 0u]) / 255.0f;
            outRgb[1] = static_cast<float>(pxData[off + 1u]) / 255.0f;
            outRgb[2] = static_cast<float>(pxData[off + 2u]) / 255.0f;
        };

        if (req.kind == kColorReqPick)
        {
            float sumR = 0.0f, sumG = 0.0f, sumB = 0.0f;
            for (int32_t dy = -1; dy <= 1; ++dy)
            {
                for (int32_t dx = -1; dx <= 1; ++dx)
                {
                    float rgb[3]{};
                    readPixel(req.pickX + dx, req.pickY + dy, rgb);
                    sumR += rgb[0];
                    sumG += rgb[1];
                    sumB += rgb[2];
                }
            }
            const float avgR = sumR / 9.0f;
            const float avgG = sumG / 9.0f;
            const float avgB = sumB / 9.0f;
            ps2xGrassPickColor(avgR, avgG, avgB);
            ps2xSafeLog("[color] pick=%.3f,%.3f,%.3f\n", avgR, avgG, avgB);
        }
        else
        {
            RdGrassStroke st = req.stroke;
            int validCount = 0;
            for (int i = 0; i < 64; ++i)
            {
                if (req.cells[i].valid)
                {
                    readPixel(req.cells[i].px, req.cells[i].py, st.colorGrid[i]);
                    ++validCount;
                }
            }
            if (validCount == 0)
            {
                st.hasColorGrid = false;
                st.skipOtherGround = false;
                ps2xSafeLog("[color] sample valid=0/64 (keeping brush colour)\n");
            }
            else
            {
                for (int i = 0; i < 64; ++i)
                {
                    if (req.cells[i].valid)
                        continue;
                    const int ix = i & 7;
                    const int iz = i >> 3;
                    int bestJ = -1;
                    int bestD2 = 999999;
                    for (int j = 0; j < 64; ++j)
                    {
                        if (!req.cells[j].valid)
                            continue;
                        const int jx = j & 7;
                        const int jz = j >> 3;
                        const int d2 = (ix - jx) * (ix - jx) + (iz - jz) * (iz - jz);
                        if (d2 < bestD2)
                        {
                            bestD2 = d2;
                            bestJ = j;
                        }
                    }
                    if (bestJ >= 0)
                    {
                        st.colorGrid[i][0] = st.colorGrid[bestJ][0];
                        st.colorGrid[i][1] = st.colorGrid[bestJ][1];
                        st.colorGrid[i][2] = st.colorGrid[bestJ][2];
                    }
                }
                st.hasColorGrid = true;
                if (!req.hasPickedRef)
                {
                    const float refX = (st.isArea && st.areaPts.size() >= 3u) ? st.areaPts[0] : st.pos[0];
                    const float refZ = (st.isArea && st.areaPts.size() >= 3u) ? st.areaPts[2] : st.pos[2];
                    rdColorSampleGrid(st, refX, refZ, st.refColor);
                }
                ps2xSafeLog("[color] sample valid=%d/64\n", validCount);
            }
            ps2xGrassCommitSampledStroke(st);
        }
    }

    s_colorReadback.inFlight = false;
    s_colorReadback.recorded = false;
}

// Called once the fence of frameIdx has completed, so its copies are finished.
void enhanceVerifyCollect(uint32_t frameIdx) // PROBE-ENH1
{
    enhanceColorCollect(frameIdx); // FEAT-COLOR
    enhanceColorCollect(frameIdx); // FEAT-COLOR
    if (frameIdx >= s_enh.verify.size())
        return;
    EnhVerifySlot &slot = s_enh.verify[frameIdx];
    if (!slot.pending)
        return;
    slot.pending = false;

    const uint8_t *a = static_cast<const uint8_t *>(slot.before.mapped);
    const uint8_t *b = static_cast<const uint8_t *>(slot.after.mapped);
    const size_t bytes = static_cast<size_t>(slot.w) * slot.h * 4u;
    int maxDiff = 0;
    for (size_t i = 0; i < bytes; ++i)
        maxDiff = std::max(maxDiff, std::abs(static_cast<int>(a[i]) - static_cast<int>(b[i])));

    ps2xSafeLog("[enh] verify frame=%llu maxdiff=%d w=%u h=%u\n",
                static_cast<unsigned long long>(slot.frame), maxDiff, slot.w, slot.h);
}

void enhQueueGridColorSample(RdGrassStroke st, // FEAT-COLOR
                             const float clipFromWorld[16],
                             const float viewport[4],
                             const float camPos[3],
                             uint32_t targetW,
                             uint32_t targetH,
                             bool hasPickedRef,
                             float minX, float maxX,
                             float minZ, float maxZ)
{
    uint64_t scnGen = 0;
    const std::shared_ptr<const RdScenery> scn = ps2xSceneryCurrent(scnGen);
    st.colorMinX = minX;
    st.colorMaxX = maxX;
    st.colorMinZ = minZ;
    st.colorMaxZ = maxZ;

    ColorSampleReq req{};
    req.kind = kColorReqGrid;
    req.stroke = std::move(st);
    req.hasPickedRef = hasPickedRef;

    int32_t rMinX = static_cast<int32_t>(targetW);
    int32_t rMinY = static_cast<int32_t>(targetH);
    int32_t rMaxX = -1;
    int32_t rMaxY = -1;

    auto raycastScn = [&](const float ro[3], const float rd[3], float maxT, float &outT) -> bool {
        if (!scn)
            return false;
        float bestT = maxT;
        bool hit = false;
        for (const RdSceneryPiece &pc : scn->pieces)
        {
            const size_t nv = pc.positions.size() / 3u;
            for (size_t ii = 0; ii + 2u < pc.indices.size(); ii += 3u)
            {
                const uint32_t i0 = pc.indices[ii], i1 = pc.indices[ii + 1u], i2 = pc.indices[ii + 2u];
                if (i0 >= nv || i1 >= nv || i2 >= nv) continue;
                const float *v0 = &pc.positions[i0 * 3u];
                const float *v1 = &pc.positions[i1 * 3u];
                const float *v2 = &pc.positions[i2 * 3u];
                const float e1[3] = {v1[0] - v0[0], v1[1] - v0[1], v1[2] - v0[2]};
                const float e2[3] = {v2[0] - v0[0], v2[1] - v0[1], v2[2] - v0[2]};
                const float pvec[3] = {rd[1] * e2[2] - rd[2] * e2[1], rd[2] * e2[0] - rd[0] * e2[2], rd[0] * e2[1] - rd[1] * e2[0]};
                const float det = e1[0] * pvec[0] + e1[1] * pvec[1] + e1[2] * pvec[2];
                if (std::fabs(det) < 1e-7f) continue;
                const float invDet = 1.0f / det;
                const float tvec[3] = {ro[0] - v0[0], ro[1] - v0[1], ro[2] - v0[2]};
                const float bu = (tvec[0] * pvec[0] + tvec[1] * pvec[1] + tvec[2] * pvec[2]) * invDet;
                if (bu < 0.0f || bu > 1.0f) continue;
                const float qvec[3] = {tvec[1] * e1[2] - tvec[2] * e1[1], tvec[2] * e1[0] - tvec[0] * e1[2], tvec[0] * e1[1] - tvec[1] * e1[0]};
                const float bv = (rd[0] * qvec[0] + rd[1] * qvec[1] + rd[2] * qvec[2]) * invDet;
                if (bv < 0.0f || bu + bv > 1.0f) continue;
                const float t = (e2[0] * qvec[0] + e2[1] * qvec[1] + e2[2] * qvec[2]) * invDet;
                if (t > 1e-3f && t < bestT)
                {
                    bestT = t;
                    hit = true;
                }
            }
        }
        outT = bestT;
        return hit;
    };

    const float rayTopY = req.stroke.pos[1] + 5000.0f;
    const float downDir[3] = {0.0f, -1.0f, 0.0f};
    for (int iz = 0; iz < 8; ++iz)
    {
        const float sz = minZ + (static_cast<float>(iz) + 0.5f) / 8.0f * (maxZ - minZ);
        for (int ix = 0; ix < 8; ++ix)
        {
            const float sx = minX + (static_cast<float>(ix) + 0.5f) / 8.0f * (maxX - minX);
            const float ro[3] = {sx, rayTopY, sz};
            float downT = 0.0f;
            if (!raycastScn(ro, downDir, 1e30f, downT))
                continue;
            const float sy = rayTopY - downT;

            float clip[4]{};
            for (int r = 0; r < 4; ++r)
                clip[r] = clipFromWorld[0 * 4 + r] * sx + clipFromWorld[1 * 4 + r] * sy +
                          clipFromWorld[2 * 4 + r] * sz + clipFromWorld[3 * 4 + r];
            if (clip[3] <= 0.0f)
                continue;
            const float fx = (clip[0] / clip[3] * 0.5f + 0.5f) * viewport[2] + viewport[0];
            const float fy = (clip[1] / clip[3] * 0.5f + 0.5f) * viewport[3] + viewport[1];
            const int32_t pixX = static_cast<int32_t>(std::floor(fx));
            const int32_t pixY = static_cast<int32_t>(std::floor(fy));
            if (pixX < 0 || pixX >= static_cast<int32_t>(targetW) ||
                pixY < 0 || pixY >= static_cast<int32_t>(targetH))
                continue;

            const float dx = sx - camPos[0];
            const float dy = sy - camPos[1];
            const float dz = sz - camPos[2];
            const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (dist > 1e-3f)
            {
                const float camDir[3] = {dx / dist, dy / dist, dz / dist};
                float occT = 0.0f;
                if (raycastScn(camPos, camDir, dist * 0.99f, occT))
                    continue; // hidden by scenery
            }

            ColorSampleCell &cell = req.cells[iz * 8 + ix];
            cell.valid = true;
            cell.px = pixX;
            cell.py = pixY;
            rMinX = std::min(rMinX, pixX);
            rMinY = std::min(rMinY, pixY);
            rMaxX = std::max(rMaxX, pixX);
            rMaxY = std::max(rMaxY, pixY);
        }
    }

    if (rMaxX >= rMinX && rMaxY >= rMinY)
    {
        req.rectX = rMinX;
        req.rectY = rMinY;
        req.rectW = static_cast<uint32_t>(rMaxX - rMinX + 1);
        req.rectH = static_cast<uint32_t>(rMaxY - rMinY + 1);
    }
    else
    {
        req.rectX = 0;
        req.rectY = 0;
        req.rectW = 1;
        req.rectH = 1;
    }
    s_colorReadback.queue.push_back(std::move(req));
}

// ---- FEAT-ENH2: debug views

// Created on first use, so a missing debug shader never disables the plain composite.
bool enhEnsureDebugPipeline()
{
    if (s_enh.dbgPipeline != VK_NULL_HANDLE)
        return true;
    if (s_enh.dbgFailed)
        return false;

    VkPushConstantRange pcr{VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(EnhDebugPush)};
    VkPipelineLayoutCreateInfo plci{};
    plci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    plci.setLayoutCount = 1;
    plci.pSetLayouts = &s_enh.setLayout;
    plci.pushConstantRangeCount = 1;
    plci.pPushConstantRanges = &pcr;

    const bool ms = s_vk.msaaSamples > VK_SAMPLE_COUNT_1_BIT;
    // No depth attachment: the depth image is sampled while this pipeline draws.
    const bool ok = vkCreatePipelineLayout(s_vk.device, &plci, nullptr, &s_enh.dbgPipeLayout) == VK_SUCCESS &&
                    enhLoadPipeline(ms ? "fx_debug_ms.frag.spv" : "fx_debug.frag.spv", s_enh.dbgPipeLayout,
                                    VK_FORMAT_UNDEFINED, s_enh.dbgPipeline);
    if (!ok)
    {
        s_enh.dbgFailed = true;
        ps2xSafeLog("[enh] debug pipeline creation failed\n");
    }
    return ok;
}

bool enhInvert4(const double (&m)[4][4], double (&out)[4][4])
{
    double a[4][8] = {};
    for (int r = 0; r < 4; ++r)
    {
        for (int c = 0; c < 4; ++c)
            a[r][c] = m[r][c];
        a[r][4 + r] = 1.0;
    }
    for (int col = 0; col < 4; ++col)
    {
        int pivot = col;
        for (int r = col + 1; r < 4; ++r)
            if (std::fabs(a[r][col]) > std::fabs(a[pivot][col]))
                pivot = r;
        if (!(std::fabs(a[pivot][col]) > 0.0))
            return false;
        for (int c = 0; c < 8; ++c)
            std::swap(a[col][c], a[pivot][c]);
        const double inv = 1.0 / a[col][col];
        for (int c = 0; c < 8; ++c)
            a[col][c] *= inv;
        for (int r = 0; r < 4; ++r)
        {
            if (r == col)
                continue;
            const double k = a[r][col];
            for (int c = 0; c < 8; ++c)
                a[r][c] -= k * a[col][c];
        }
    }
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c)
        {
            out[r][c] = a[r][4 + c];
            if (!std::isfinite(out[r][c]))
                return false;
        }
    return true;
}

// World <-> NDC of this frame's world picture. False: no usable camera or 3D draw.
bool enhBuildMatrices(const RdEnhanceFrame &frame, double (&clipFromWorld)[4][4], double (&inv)[4][4]) // FEAT-ENH4
{
    if (!frame.cameraValid || s_vk.enh3dCount == 0u)
        return false;

    const double ax = s_vk.enhVpA[0], ay = s_vk.enhVpA[1], az = s_vk.enhVpA[2], aw = s_vk.enhVpA[3];
    const double bx = s_vk.enhVpB[0] / 16.0, by = s_vk.enhVpB[1] / 16.0, bz = s_vk.enhVpB[2];
    const double fx = s_vk.enhFlip[0], fy = s_vk.enhFlip[1], fz = s_vk.enhFlip[2];
    const double sx = s_vk.enhFbSize[0], sy = s_vk.enhFbSize[1];
    if (sx == 0.0 || sy == 0.0 || bz == 0.0)
        return false;

    // The linear part of shaders/rd.vert (uVpB.w > 0.5 branch, z bias, y flip, z remap), row-major.
    const double g[4][4] = {
        {2.0 * ax / sx / bz * fx, 0.0, 0.0, (2.0 * (az - bx) / sx - 1.0) / bz * fx},
        {0.0, -2.0 * ay / sy * fy, 0.0, (1.0 - 2.0 * (aw - by) / sy) * fy},
        {0.0, 0.0, 0.5 * fz, 0.5 * (1.0 - s_vk.enhZBias)},
        {0.0, 0.0, 0.0, 1.0}};

    // camera[0..3] is column 0 (VU1 quadword 998).
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c)
            clipFromWorld[r][c] = 0.0;
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c)
            for (int k = 0; k < 4; ++k)
                clipFromWorld[r][c] += g[r][k] * static_cast<double>(frame.camera[c * 4 + k]);

    return enhInvert4(clipFromWorld, inv);
}

void enhFlashTick(const RdEnhanceFrame &frame) // FIX-SCN19 FIX-SCN20
{
    EnhState::FlashSample &cur = s_enh.flashRing[s_enh.flashCount % 3u];
    cur = EnhState::FlashSample{};
    const RdFlashInputs fi = ps2xSceneryGetFlashInputs();
    cur.totalCasterTris = fi.totalCasterTris;
    cur.largestCasterTris = fi.largestCasterTris;
    cur.largestCasterBbox = fi.largestCasterBbox;
    cur.maxBubbleRad = fi.maxBubbleRadius;
    cur.distinctCams = fi.distinctCams;
    cur.camTop1Sum = fi.camTop1Sum;
    cur.camTop2Sum = fi.camTop2Sum;

    double m[4][4], inv[4][4];
    if (enhBuildMatrices(frame, m, inv) && std::fabs(inv[3][2]) > 0.0)
    {
        cur.camPos[0] = static_cast<float>(inv[0][2] / inv[3][2]);
        cur.camPos[1] = static_cast<float>(inv[1][2] / inv[3][2]);
        cur.camPos[2] = static_cast<float>(inv[2][2] / inv[3][2]);
        float fx = frame.camera[0 * 4 + 3], fy = frame.camera[1 * 4 + 3], fz = frame.camera[2 * 4 + 3];
        const float fl = std::sqrt(fx * fx + fy * fy + fz * fz);
        if (fl > 1e-6f && std::isfinite(cur.camPos[0]) && std::isfinite(cur.camPos[1]) && std::isfinite(cur.camPos[2]))
        {
            cur.camFwd[0] = fx / fl;
            cur.camFwd[1] = fy / fl;
            cur.camFwd[2] = fz / fl;
            cur.camOk = true;
        }
    }

    bool nv = false, fv = false, cv = false, cfv = false;
    sceneryGetFlashMapInfo(nv, fv, cv, cfv, cur.nearSnapX, cur.nearSnapY, cur.sceneryGen);
    cur.validMask = (nv ? 1u : 0u) | (fv ? 2u : 0u) | (cv ? 4u : 0u) | (cfv ? 8u : 0u);

    const auto now = std::chrono::steady_clock::now();
    if (!s_enh.hasFlashSecStart)
    {
        s_enh.flashSecStart = now;
        s_enh.hasFlashSecStart = true;
    }
    else if (std::chrono::duration_cast<std::chrono::seconds>(now - s_enh.flashSecStart).count() >= 1)
    {
        if (s_enh.flashSecCount > 0u)
            ps2xSafeLog("[flash-sum] flashes=%u/s\n", s_enh.flashSecCount);
        s_enh.flashSecStart = now;
        s_enh.flashSecCount = 0u;
        s_enh.flashLogInSec = 0u;
    }

    s_enh.flashCount++;
    if (s_enh.flashCount < 3u)
        return;

    const EnhState::FlashSample &a = s_enh.flashRing[(s_enh.flashCount - 3u) % 3u];
    const EnhState::FlashSample &b = s_enh.flashRing[(s_enh.flashCount - 2u) % 3u];
    const EnhState::FlashSample &c = s_enh.flashRing[(s_enh.flashCount - 1u) % 3u];

    const bool trigCasters =
        ((b.totalCasterTris > a.totalCasterTris + 500u && b.totalCasterTris > c.totalCasterTris + 500u &&
          static_cast<double>(b.totalCasterTris) > 1.3 * static_cast<double>(a.totalCasterTris) &&
          static_cast<double>(b.totalCasterTris) > 1.3 * static_cast<double>(c.totalCasterTris)) ||
         (b.largestCasterBbox > 1.0f && b.largestCasterBbox > 2.0f * a.largestCasterBbox &&
          b.largestCasterBbox > 2.0f * c.largestCasterBbox));

    bool trigCam = false;
    if (a.camOk && b.camOk && c.camOk)
    {
        const float acdx = a.camPos[0] - c.camPos[0], acdy = a.camPos[1] - c.camPos[1], acdz = a.camPos[2] - c.camPos[2];
        const float acDistSq = acdx * acdx + acdy * acdy + acdz * acdz;
        const float acDot = a.camFwd[0] * c.camFwd[0] + a.camFwd[1] * c.camFwd[1] + a.camFwd[2] * c.camFwd[2];
        if (acDistSq < 50.0f * 50.0f && acDot > 0.9f)
        {
            const float avgP[3] = {0.5f * (a.camPos[0] + c.camPos[0]), 0.5f * (a.camPos[1] + c.camPos[1]), 0.5f * (a.camPos[2] + c.camPos[2])};
            const float bdx = b.camPos[0] - avgP[0], bdy = b.camPos[1] - avgP[1], bdz = b.camPos[2] - avgP[2];
            const float bDistSq = bdx * bdx + bdy * bdy + bdz * bdz;
            float afx = a.camFwd[0] + c.camFwd[0], afy = a.camFwd[1] + c.camFwd[1], afz = a.camFwd[2] + c.camFwd[2];
            const float afl = std::sqrt(afx * afx + afy * afy + afz * afz);
            const float bDot = (afl > 1e-6f) ? ((b.camFwd[0] * afx + b.camFwd[1] * afy + b.camFwd[2] * afz) / afl) : 1.0f;
            if (bDistSq > 25.0f * 25.0f || bDot < 0.85f)
                trigCam = true;
        }
    }

    const bool trigMaps = (a.validMask == c.validMask) && (b.validMask != a.validMask);
    if (!trigCasters && !trigCam && !trigMaps)
        return;

    s_enh.flashSecCount++;
    if (s_enh.flashLogInSec >= 20u)
        return;
    s_enh.flashLogInSec++;

    const char *why = trigCasters ? (trigCam ? "casters+cam" : (trigMaps ? "casters+maps" : "casters"))
                                  : (trigCam ? (trigMaps ? "cam+maps" : "camera") : "maps");
    ps2xSafeLog(
        "[flash] why=%s cast=(%u/%u/%.1f/r%.1f | %u/%u/%.1f/r%.1f | %u/%u/%.1f/r%.1f) "
        "cam=((%.1f,%.1f,%.1f)/(%.2f,%.2f,%.2f)/%u:%llu/%llu | (%.1f,%.1f,%.1f)/(%.2f,%.2f,%.2f)/%u:%llu/%llu | (%.1f,%.1f,%.1f)/(%.2f,%.2f,%.2f)/%u:%llu/%llu) "
        "maps=(0x%x/(%lld,%lld)/g%llu | 0x%x/(%lld,%lld)/g%llu | 0x%x/(%lld,%lld)/g%llu)\n",
        why,
        a.totalCasterTris, a.largestCasterTris, a.largestCasterBbox, a.maxBubbleRad,
        b.totalCasterTris, b.largestCasterTris, b.largestCasterBbox, b.maxBubbleRad,
        c.totalCasterTris, c.largestCasterTris, c.largestCasterBbox, c.maxBubbleRad,
        a.camPos[0], a.camPos[1], a.camPos[2], a.camFwd[0], a.camFwd[1], a.camFwd[2], a.distinctCams,
        static_cast<unsigned long long>(a.camTop1Sum), static_cast<unsigned long long>(a.camTop2Sum),
        b.camPos[0], b.camPos[1], b.camPos[2], b.camFwd[0], b.camFwd[1], b.camFwd[2], b.distinctCams,
        static_cast<unsigned long long>(b.camTop1Sum), static_cast<unsigned long long>(b.camTop2Sum),
        c.camPos[0], c.camPos[1], c.camPos[2], c.camFwd[0], c.camFwd[1], c.camFwd[2], c.distinctCams,
        static_cast<unsigned long long>(c.camTop1Sum), static_cast<unsigned long long>(c.camTop2Sum),
        a.validMask, static_cast<long long>(a.nearSnapX), static_cast<long long>(a.nearSnapY), static_cast<unsigned long long>(a.sceneryGen),
        b.validMask, static_cast<long long>(b.nearSnapX), static_cast<long long>(b.nearSnapY), static_cast<unsigned long long>(b.sceneryGen),
        c.validMask, static_cast<long long>(c.nearSnapX), static_cast<long long>(c.nearSnapY), static_cast<unsigned long long>(c.sceneryGen));
}

// False: no usable camera or 3D draw, the caller draws the plain composite.
bool enhBuildDebugPush(const RdEnhanceFrame &frame, int view, EnhDebugPush &push)
{
    double clipFromWorld[4][4];
    double inv[4][4];
    if (!enhBuildMatrices(frame, clipFromWorld, inv))
        return false;

    push = EnhDebugPush{};
    for (int c = 0; c < 4; ++c)
    {
        for (int r = 0; r < 4; ++r)
            push.worldFromNdc[c * 4 + r] = static_cast<float>(inv[r][c]);
        push.camRowW[c] = frame.camera[c * 4 + 3];
    }
    push.viewport[0] = s_vk.enh3dViewport.x;
    push.viewport[1] = s_vk.enh3dViewport.y;
    push.viewport[2] = s_vk.enh3dViewport.width;
    push.viewport[3] = s_vk.enh3dViewport.height;
    push.mode[0] = view;
    return true;
}

void enhSetFullViewport()
{
    VkViewport vp{};
    vp.width = static_cast<float>(s_vk.targetW);
    vp.height = static_cast<float>(s_vk.targetH);
    vp.minDepth = 0.0f;
    vp.maxDepth = 1.0f;
    const VkRect2D sc{{0, 0}, {s_vk.targetW, s_vk.targetH}};
    vkCmdSetViewport(s_vk.cmd, 0, 1, &vp);
    vkCmdSetScissor(s_vk.cmd, 0, 1, &sc);
}

// Colour-only rendering instance, so depth can be sampled. Leaves no rendering active and
// returns depth to its attachment layout with the contents unchanged.
void enhDrawWithDepth(VkPipeline pipeline, VkPipelineLayout layout, VkDescriptorSet set,
                      const EnhDebugPush *push, bool useMsaa) // FEAT-ENH4: debug views and effects
{
    const VkPipelineStageFlags2 depthStages = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                                              VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    imageBarrier(s_vk.cmd, s_vk.depthImage, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                 depthStages, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 s_vk.depthLayout, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
    s_vk.depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;

    VkRenderingAttachmentInfo colorAtt{};
    colorAtt.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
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

    VkRenderingInfo ri{};
    ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    ri.renderArea = {{0, 0}, {s_vk.targetW, s_vk.targetH}};
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &colorAtt;

    vkCmdBeginRendering(s_vk.cmd, &ri);
    vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    enhSetFullViewport();
    vkCmdBindDescriptorSets(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &set, 0, nullptr);
    if (push)
        vkCmdPushConstants(s_vk.cmd, layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(*push), push);
    vkCmdDraw(s_vk.cmd, 3, 1, 0, 0);
    vkCmdEndRendering(s_vk.cmd);

    imageBarrier(s_vk.cmd, s_vk.depthImage, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                 depthStages,
                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 s_vk.depthLayout, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    s_vk.depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    enhAttachmentBarrier(); // colour written here is loaded by the next pass
}

// ---- FEAT-FSR1: motion vectors and depth for frame generation

bool enhCreateMotion()
{
    EnhMotion &m = s_motion;
    const VkFormat formats[2] = {VK_FORMAT_R16G16_SFLOAT, VK_FORMAT_R32_SFLOAT};
    VkImageUsageFlags usage[2];
    for (int i = 0; i < 2; ++i)
    {
        VkFormatProperties props{};
        vkGetPhysicalDeviceFormatProperties(s_vk.physicalDevice, formats[i], &props);
        usage[i] = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                   VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        if ((props.optimalTilingFeatures & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT) != 0)
            usage[i] |= VK_IMAGE_USAGE_STORAGE_BIT;
        else
            ps2xSafeLog("[fg] format %d has no storage image support\n", static_cast<int>(formats[i]));
    }
    if (!createImageAndView(s_vk.targetW, s_vk.targetH, formats[0], VK_SAMPLE_COUNT_1_BIT, usage[0],
                            VK_IMAGE_ASPECT_COLOR_BIT, m.motionImage, m.motionMem, m.motionView) ||
        !createImageAndView(s_vk.targetW, s_vk.targetH, formats[1], VK_SAMPLE_COUNT_1_BIT, usage[1],
                            VK_IMAGE_ASPECT_COLOR_BIT, m.depthImage, m.depthMem, m.depthView))
        return false;

    VkDescriptorSetLayoutBinding bindings[2]{};
    bindings[0] = {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    bindings[1] = {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo dslci{};
    dslci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    dslci.bindingCount = 2;
    dslci.pBindings = bindings;
    if (vkCreateDescriptorSetLayout(s_vk.device, &dslci, nullptr, &m.setLayout) != VK_SUCCESS)
        return false;

    const VkPushConstantRange pcr{VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(EnhMotionPush)};
    VkPipelineLayoutCreateInfo plci{};
    plci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    plci.setLayoutCount = 1;
    plci.pSetLayouts = &m.setLayout;
    plci.pushConstantRangeCount = 1;
    plci.pPushConstantRanges = &pcr;
    if (vkCreatePipelineLayout(s_vk.device, &plci, nullptr, &m.pipeLayout) != VK_SUCCESS)
        return false;

    const VkDescriptorPoolSize poolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 4u};
    VkDescriptorPoolCreateInfo dpci{};
    dpci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    dpci.maxSets = 2;
    dpci.poolSizeCount = 1;
    dpci.pPoolSizes = &poolSize;
    if (vkCreateDescriptorPool(s_vk.device, &dpci, nullptr, &m.descPool) != VK_SUCCESS)
        return false;

    const VkSampler sampler = getOrCreateSampler(SamplerKey{rdgfx::TextureFilter::Nearest, rdgfx::TextureFilter::Nearest,
                                                            rdgfx::TextureWrap::Clamp, rdgfx::TextureWrap::Clamp});
    if (sampler == VK_NULL_HANDLE)
        return false;

    const VkDescriptorSetLayout setLayouts[2] = {m.setLayout, m.setLayout};
    VkDescriptorSet sets[2] = {};
    VkDescriptorSetAllocateInfo dsai{};
    dsai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    dsai.descriptorPool = m.descPool;
    dsai.descriptorSetCount = 2;
    dsai.pSetLayouts = setLayouts;
    if (vkAllocateDescriptorSets(s_vk.device, &dsai, sets) != VK_SUCCESS)
        return false;
    m.genSet = sets[0];
    m.viewSet = sets[1];

    // The sets are written once and never updated, so frames in flight can share them.
    const VkDescriptorImageInfo scene{sampler, s_vk.depthView, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo motion{sampler, m.motionView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet writes[3]{};
    for (VkWriteDescriptorSet &write : writes)
    {
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    }
    writes[0].dstSet = m.genSet;
    writes[0].dstBinding = 1;
    writes[0].pImageInfo = &scene;
    writes[1].dstSet = m.viewSet;
    writes[1].dstBinding = 0;
    writes[1].pImageInfo = &motion;
    writes[2].dstSet = m.viewSet;
    writes[2].dstBinding = 1;
    writes[2].pImageInfo = &scene;
    vkUpdateDescriptorSets(s_vk.device, 3, writes, 0, nullptr);

    const bool ms = s_vk.msaaSamples > VK_SAMPLE_COUNT_1_BIT;
    return enhLoadPipeline(ms ? "fx_motion_ms.frag.spv" : "fx_motion.frag.spv", m.pipeLayout,
                           VK_FORMAT_UNDEFINED, m.pipeline, formats, 2);
}

bool enhEnsureMotion()
{
    const bool same = s_motion.w == s_vk.targetW && s_motion.h == s_vk.targetH && s_motion.samples == s_vk.msaaSamples;
    if (same && (s_motion.ready || s_motion.failed))
        return s_motion.ready;

    if (s_motion.ready)
        vkDeviceWaitIdle(s_vk.device); // only on a mismatch, never per frame
    enhDestroyMotion();

    const bool ok = enhCreateMotion();
    if (!ok)
    {
        enhDestroyMotion(); // nothing of it has been submitted
        ps2xSafeLog("[fg] input resource creation failed\n");
    }
    s_motion.w = s_vk.targetW;
    s_motion.h = s_vk.targetH;
    s_motion.samples = s_vk.msaaSamples;
    s_motion.ready = ok;
    s_motion.failed = !ok;
    return ok;
}

template <int N>
void enhMul(const double (&a)[N][N], const double (&b)[N][N], double (&out)[N][N]) // out must not alias a or b
{
    for (int r = 0; r < N; ++r)
        for (int c = 0; c < N; ++c)
        {
            out[r][c] = 0.0;
            for (int k = 0; k < N; ++k)
                out[r][c] += a[r][k] * b[k][c];
        }
}

// Combined in double here: the shader only maps pixel -> previous pixel, which is well conditioned.
// False: no usable reprojection, the caller leaves the motion at zero.
bool enhBuildMotionPush(const double (&cur)[4][4], const double (&inv)[4][4], const VkViewport &vp,
                        const double (&prev)[4][4], const VkViewport &prevVp, EnhMotionPush &push)
{
    const double vx = vp.x, vy = vp.y, vw = vp.width, vh = vp.height;
    const double px = prevVp.x, py = prevVp.y, pw = prevVp.width, ph = prevVp.height;

    // Geometry: previous viewport * previous clip-from-world * world-from-NDC * NDC-from-pixel.
    const double fromPix[4][4] = {{2.0 / vw, 0.0, 0.0, -2.0 * vx / vw - 1.0},
                                  {0.0, 2.0 / vh, 0.0, -2.0 * vy / vh - 1.0},
                                  {0.0, 0.0, 1.0, 0.0},
                                  {0.0, 0.0, 0.0, 1.0}};
    const double toPix[4][4] = {{0.5 * pw, 0.0, 0.0, px + 0.5 * pw},
                                {0.0, 0.5 * ph, 0.0, py + 0.5 * ph},
                                {0.0, 0.0, 1.0, 0.0},
                                {0.0, 0.0, 0.0, 1.0}};
    double a[4][4], b[4][4], full[4][4];
    enhMul(toPix, prev, a);
    enhMul(inv, fromPix, b);
    enhMul(a, b, full);

    // Sky: the point at infinity along the view ray (rows x, y, w; no translation), so only rotation moves it.
    double m[3][3], p[3][3];
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c)
        {
            m[r][c] = cur[r == 2 ? 3 : r][c];
            p[r][c] = prev[r == 2 ? 3 : r][c];
        }
    double mInv[3][3];
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c)
            mInv[c][r] = m[(r + 1) % 3][(c + 1) % 3] * m[(r + 2) % 3][(c + 2) % 3] -
                         m[(r + 1) % 3][(c + 2) % 3] * m[(r + 2) % 3][(c + 1) % 3];
    const double det = m[0][0] * mInv[0][0] + m[0][1] * mInv[1][0] + m[0][2] * mInv[2][0];
    if (!(std::fabs(det) > 0.0))
        return false;
    for (auto &row : mInv)
        for (double &v : row)
            v /= det;
    const double fromPix3[3][3] = {{2.0 / vw, 0.0, -2.0 * vx / vw - 1.0},
                                   {0.0, 2.0 / vh, -2.0 * vy / vh - 1.0},
                                   {0.0, 0.0, 1.0}};
    const double toPix3[3][3] = {{0.5 * pw, 0.0, px + 0.5 * pw},
                                 {0.0, 0.5 * ph, py + 0.5 * ph},
                                 {0.0, 0.0, 1.0}};
    double s0[3][3], s1[3][3], sky[3][3];
    enhMul(toPix3, p, s0);
    enhMul(mInv, fromPix3, s1);
    enhMul(s0, s1, sky);

    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r)
        {
            push.prevFromCur[c * 4 + r] = static_cast<float>(full[r][c]);
            if (!std::isfinite(push.prevFromCur[c * 4 + r]))
                return false;
        }
    for (int c = 0; c < 3; ++c)
        for (int r = 0; r < 3; ++r)
        {
            push.sky[c][r] = static_cast<float>(sky[r][c]);
            if (!std::isfinite(push.sky[c][r]))
                return false;
        }
    return true;
}

void enhMotionLog(bool moved)
{
    EnhMotion &m = s_motion;
    const auto now = std::chrono::steady_clock::now();
    if (m.statStart == std::chrono::steady_clock::time_point{})
        m.statStart = now;
    ++m.statFrames;
    if (moved)
        ++m.statMoved;
    if (now - m.statStart < std::chrono::seconds(1))
        return;
    ps2xSafeLog("[fg] inputs frames=%u cameraMoved=%u\n", m.statFrames, m.statMoved);
    m.statFrames = 0;
    m.statMoved = 0;
    m.statStart = now;
}

// True: both images hold this host frame's data and are in SHADER_READ_ONLY. False: nothing was recorded.
// The picture is not touched: depth is only read, and returns to its attachment layout.
bool enhGenerateMotion(const RdEnhanceFrame &frame)
{
    double cur[4][4];
    double inv[4][4];
    const VkViewport vp = s_vk.enh3dViewport;
    if (!enhBuildMatrices(frame, cur, inv) || !(vp.width != 0.0f) || !(vp.height != 0.0f))
    {
        s_motion.hasPrev = false;
        return false;
    }
    if (!enhEnsureMotion())
        return false;

    EnhMotion &m = s_motion;
    // A gap (menus, loading, setting off) makes the stored camera meaningless.
    const bool havePrev = m.hasPrev && s_vk.enhHostFrame - m.prevFrame <= 2u;
    const bool moved = havePrev && (std::memcmp(m.prevClip, cur, sizeof(cur)) != 0 ||
                                    m.prevVp.x != vp.x || m.prevVp.y != vp.y ||
                                    m.prevVp.width != vp.width || m.prevVp.height != vp.height);
    if (havePrev && !moved && m.validFrame == s_vk.enhHostFrame)
        return true; // the same composition again in this host frame: keep what was written

    EnhMotionPush push{};
    m.historyValid = havePrev; // FEAT-FSR2
    if (moved && enhBuildMotionPush(cur, inv, vp, m.prevClip, m.prevVp, push))
        push.sky[0][3] = 1.0f;
    else
    {
        push = EnhMotionPush{};
        if (moved)
            m.historyValid = false; // FEAT-FSR2: moved, but no usable reprojection
    }

    const int32_t savedAtInvert = s_vk.curAtInvert;
    enhEndRendering();

    const VkPipelineStageFlags2 depthStages = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                                              VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    imageBarrier(s_vk.cmd, s_vk.depthImage, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                 depthStages, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 s_vk.depthLayout, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
    s_vk.depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;

    // Old contents are discarded. Wait for every earlier user, including those of previous frames.
    const VkImage images[2] = {m.motionImage, m.depthImage};
    for (VkImage image : images)
        imageBarrier(s_vk.cmd, image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

    VkRenderingAttachmentInfo atts[2]{};
    for (int i = 0; i < 2; ++i)
    {
        atts[i].sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        atts[i].imageView = i == 0 ? m.motionView : m.depthView;
        atts[i].imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        atts[i].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; // every pixel is written
        atts[i].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    }
    VkRenderingInfo ri{};
    ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    ri.renderArea = {{0, 0}, {s_vk.targetW, s_vk.targetH}};
    ri.layerCount = 1;
    ri.colorAttachmentCount = 2;
    ri.pColorAttachments = atts;

    vkCmdBeginRendering(s_vk.cmd, &ri);
    vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m.pipeline);
    enhSetFullViewport();
    vkCmdBindDescriptorSets(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m.pipeLayout, 0, 1, &m.genSet, 0, nullptr);
    vkCmdPushConstants(s_vk.cmd, m.pipeLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
    vkCmdDraw(s_vk.cmd, 3, 1, 0, 0);
    vkCmdEndRendering(s_vk.cmd);

    for (VkImage image : images)
        imageBarrier(s_vk.cmd, image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                     VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    m.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

    imageBarrier(s_vk.cmd, s_vk.depthImage, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                 depthStages,
                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 s_vk.depthLayout, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    s_vk.depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    enhAttachmentBarrier(); // the pass ended above is loaded by the next one

    invalidateCommandBufferState();
    s_vk.curAtInvert = savedAtInvert;

    std::memcpy(m.prevClip, cur, sizeof(cur));
    m.prevVp = vp;
    m.hasPrev = true;
    m.prevFrame = s_vk.enhHostFrame;
    m.validFrame = s_vk.enhHostFrame;
    enhMotionLog(moved);
    return true;
}

// ---- FEAT-ENH4: screen-space effects

bool enhAnyEffect(const RdEnhanceSettings &s)
{
    return (s.grade.on && s.grade.strength > 0.0f) || (s.bloom.on && s.bloom.strength > 0.0f) ||
           (s.fog.on && s.fog.strength > 0.0f) || (s.ao.on && s.ao.strength > 0.0f) ||
           (s.dof.on) || (s.shafts.on && s.shafts.strength > 0.0f) || // FEAT-DOF1
           (s.shadows.on && s.shadows.strength > 0.0f) ||
           (s.world.brightness != 1.0f || s.world.sky != 1.0f ||
            s.world.tint[0] != 1.0f || s.world.tint[1] != 1.0f || s.world.tint[2] != 1.0f) || // FEAT-NIGHT
           (s.form.strength > 0.0f) || // FEAT-FORM
           (s.skySun.on) || // FEAT-OURSUN
           (s.fogv.on) || // FEAT-VOLFOG
           (s.water.on) || // FEAT-WATER2
           (s.clouds.on) || // FEAT-T9
           (s.tod.on) || // FEAT-T10
           (ps2xWeatherMode() != 0 && s.weather.allow) || // FEAT-T12
           (s.ground.type > 0) || // FEAT-T13
           (s.ref.on) || // FEAT-T14
           (s.dark.on) || // FEAT-T111
           (s.glow.on && s.glow.strength > 0.0f) || // FEAT-T3
           (s.rim.on && s.rim.strength > 0.0f); // FEAT-T3
}

// False: no usable camera this frame.
bool enhBuildFxUniforms(const RdEnhanceFrame &frame, const RdEnhanceSettings &s, EnhFxUniforms &u)
{
    double m[4][4];
    double inv[4][4];
    if (!enhBuildMatrices(frame, m, inv))
        return false;
    if (!(s_vk.enh3dViewport.width >= 1.0f) || !(s_vk.enh3dViewport.height >= 1.0f))
        return false;

    // The camera is the point that projects to clip x = y = w = 0.
    if (!(std::fabs(inv[3][2]) > 0.0))
        return false;

    u = EnhFxUniforms{};
    for (int c = 0; c < 4; ++c)
    {
        for (int r = 0; r < 4; ++r)
        {
            u.worldFromNdc[c * 4 + r] = static_cast<float>(inv[r][c]);
            u.clipFromWorld[c * 4 + r] = static_cast<float>(m[r][c]);
        }
        u.camRowW[c] = frame.camera[c * 4 + 3];
    }
    for (int i = 0; i < 3; ++i)
    {
        u.camPos[i] = static_cast<float>(inv[i][2] / inv[3][2]);
        if (!std::isfinite(u.camPos[i]))
            return false;
    }

    // Horizontal focal scale: row 0 without any part along the view direction (row 3).
    double dot03 = 0.0, dot33 = 0.0;
    for (int i = 0; i < 3; ++i)
    {
        dot03 += m[0][i] * m[3][i];
        dot33 += m[3][i] * m[3][i];
    }
    if (!(dot33 > 0.0))
        return false;
    double focal2 = 0.0;
    for (int i = 0; i < 3; ++i)
    {
        const double v = m[0][i] - dot03 / dot33 * m[3][i];
        focal2 += v * v;
    }
    u.camPos[3] = static_cast<float>(std::sqrt(focal2));
    ps2xEnhSetCameraPos(u.camPos); // FEAT-T4

    u.viewport[0] = s_vk.enh3dViewport.x;
    u.viewport[1] = s_vk.enh3dViewport.y;
    u.viewport[2] = s_vk.enh3dViewport.width;
    u.viewport[3] = s_vk.enh3dViewport.height;
    u.target[0] = static_cast<float>(s_vk.targetW);
    u.target[1] = static_cast<float>(s_vk.targetH);
    u.target[2] = 1.0f / u.target[0];
    u.target[3] = 1.0f / u.target[1];

    const float sunLen = std::sqrt(s.sunDir[0] * s.sunDir[0] + s.sunDir[1] * s.sunDir[1] + s.sunDir[2] * s.sunDir[2]);
    if (sunLen > 1e-4f)
    {
        for (int i = 0; i < 3; ++i)
            u.sunDir[i] = s.sunDir[i] / sunLen;
        u.sunDir[3] = 1.0f;
    }
    for (int i = 0; i < 3; ++i)
    {
        u.sunColor[i] = s.sunColor[i];
        u.fogColor[i] = s.fog.color[i];
        u.tint[i] = s.grade.tint[i];
    }

    // A strength of 0 switches that effect off in the shader.
    u.ao[0] = s.ao.on ? s.ao.strength : 0.0f;
    u.ao[1] = s.ao.radius;
    u.ao[2] = s.ao.bias;
    u.shadow[0] = s.shadows.on ? s.shadows.strength : 0.0f;
    u.shadow[1] = s.shadows.length;
    u.shadow[2] = s.shadows.softness;
    u.fogColor[3] = s.fog.on ? s.fog.strength : 0.0f;
    u.fogRange[0] = s.fog.start;
    u.fogRange[1] = s.fog.end;
    u.fogRange[2] = s.fog.height;
    u.fogRange[3] = s.fog.falloff;
    u.shafts[0] = s.fog.sky;
    u.shafts[1] = s.shafts.on ? s.shafts.strength : 0.0f;
    u.shafts[2] = s.shafts.length;
    u.shafts[3] = s.shafts.decay;
    u.dof[0] = s.dof.on ? s.dof.strength : 0.0f;
    u.dof[1] = s.dof.focus;
    u.dof[2] = s.dof.range;
    u.dof[3] = s.dof.blur;
    if (s.glow.on) // FEAT-T3: selective glow reuses 5-mip bloom chain; keeps old bloom unchanged when glow.on = 0
    {
        u.bloom[0] = std::max(s.glow.strength, 0.0f);
        u.bloom[1] = std::max(s.glow.threshold, 0.0f);
        u.bloom[2] = std::clamp(s.glow.softness, 0.1f, 4.0f) * 1.5f;
        u.glowTint[0] = s.glow.tint[0];
        u.glowTint[1] = s.glow.tint[1];
        u.glowTint[2] = s.glow.tint[2];
        u.glowTint[3] = 1.0f;
    }
    else
    {
        u.bloom[0] = s.bloom.on ? s.bloom.strength : 0.0f;
        u.bloom[1] = s.bloom.threshold;
        u.bloom[2] = s.bloom.radius;
        u.glowTint[0] = 1.0f;
        u.glowTint[1] = 1.0f;
        u.glowTint[2] = 1.0f;
        u.glowTint[3] = 0.0f;
    }
    u.rimColor[0] = s.rim.sky ? s.water.sky[0] : s.rim.color[0]; // FEAT-T3
    u.rimColor[1] = s.rim.sky ? s.water.sky[1] : s.rim.color[1];
    u.rimColor[2] = s.rim.sky ? s.water.sky[2] : s.rim.color[2];
    u.rimColor[3] = (s.rim.on && s.rim.strength > 0.0f) ? s.rim.strength : 0.0f;
    u.rimParam[0] = std::clamp(s.rim.width, 0.5f, 6.0f);
    u.rimParam[1] = s.rim.sky ? 1.0f : 0.0f;
    u.rimParam[2] = 0.0f;
    u.rimParam[3] = 0.0f;
    u.grade[0] = s.grade.on ? s.grade.strength : 0.0f;
    u.grade[1] = s.grade.exposure;
    u.grade[2] = s.grade.contrast;
    u.grade[3] = s.grade.saturation;
    for (int i = 0; i < 3; ++i) // FEAT-LIGHT1
    {
        u.lightSun[i] = s.light.sun[i];
        u.lightShade[i] = s.light.shade[i];
        u.fogSun[i] = s.fog.sunColor[i]; // FEAT-ATMO
        u.rays[i] = s.rays.color[i];     // FEAT-ATMO
    }
    u.lightSun[3] = s.light.on ? s.light.strength : 0.0f; // FEAT-LIGHT1
    u.fogSun[3] = std::clamp(s.fog.sunAmount, 0.0f, 1.0f); // FEAT-ATMO
    u.fogSunParam[0] = std::max(s.fog.sunPower, 1.0f);     // FEAT-ATMO
    u.fogSunParam[1] = s.glow.on ? std::max(s.glow.knee, 0.0f) : std::max(s.bloom.knee, 0.0f); // FEAT-ATMO FEAT-T3
    u.fogSunParam[2] = std::clamp(s.grade.shoulder, 0.0f, 1.0f); // FEAT-ATMO
    u.rays[3] = s.rays.on ? std::max(s.rays.strength, 0.0f) : 0.0f; // FEAT-ATMO
    u.raysParam[0] = std::max(s.rays.distance, 0.0f);      // FEAT-ATMO
    u.raysParam[1] = std::max(s.rays.focus, 1.0f);         // FIX-ATMO2
    u.raysParam[2] = std::clamp(s.rays.sky, 0.0f, 1.0f);   // FIX-ATMO2
    u.raysParam[3] = std::max(s.shafts.nearCut, 0.0f);     // FIX-SHAFT2
    u.raysExtra[0] = std::clamp(s.rays.side, 0.0f, 1.0f);  // FIX-SHAFT2
    u.raysExtra[1] = std::max(s.rays.contrast, 1.0f);      // FIX-SHAFT2
    u.worldTint[0] = s.world.tint[0];                      // FEAT-NIGHT
    u.worldTint[1] = s.world.tint[1];                      // FEAT-NIGHT
    u.worldTint[2] = s.world.tint[2];                      // FEAT-NIGHT
    u.worldTint[3] = std::max(s.world.brightness, 0.0f);   // FEAT-NIGHT
    u.worldExtra[0] = std::max(s.world.sky, 0.0f);         // FEAT-NIGHT
    u.formSky[0] = s.form.skyColor[0];                     // FEAT-FORM
    u.formSky[1] = s.form.skyColor[1];                     // FEAT-FORM
    u.formSky[2] = s.form.skyColor[2];                     // FEAT-FORM
    u.formSky[3] = std::clamp(s.form.strength, 0.0f, 1.0f); // FEAT-FORM
    u.formGround[0] = s.form.groundColor[0];               // FEAT-FORM
    u.formGround[1] = s.form.groundColor[1];               // FEAT-FORM
    u.formGround[2] = s.form.groundColor[2];               // FEAT-FORM
    u.fogvInfo[0] = s.fogv.on ? 1.0f : 0.0f;               // FEAT-VOLFOG
    u.fogvInfo[1] = std::max(s.fogv.range, 10.0f);         // FEAT-VOLFOG
    u.fogvInfo[2] = std::clamp(s.fogv.sky, 0.0f, 1.0f);    // FEAT-VOLFOG2
    { // FEAT-BEAMRAYS: CPU-accumulated shimmer phase
        static std::chrono::steady_clock::time_point s_beamPrevT;
        static bool s_hasBeamPrevT = false;
        static double s_beamShimmerPhase = 0.0;
        const auto beamNowT = std::chrono::steady_clock::now();
        double beamDt = s_hasBeamPrevT ? std::chrono::duration<double>(beamNowT - s_beamPrevT).count() : 0.0;
        s_beamPrevT = beamNowT;
        s_hasBeamPrevT = true;
        beamDt = std::clamp(beamDt, 0.0, 0.1);
        s_beamShimmerPhase = std::fmod(s_beamShimmerPhase + static_cast<double>(std::clamp(s.beams.shimmer, 0.0f, 2.0f)) * beamDt, 100000.0);
        u.beamLook[0] = std::clamp(s.beams.rays, 0.0f, 1.0f);
        u.beamLook[1] = std::clamp(s.beams.count, 3.0f, 30.0f);
        u.beamLook[2] = std::clamp(s.beams.softness, 0.0f, 1.0f);
        u.beamLook[3] = static_cast<float>(s_beamShimmerPhase);
    }
    u.formGround[3] = std::clamp(s.form.smooth, 0.0f, 1.0f); // FEAT-FORM
    u.formExtra[0] = std::clamp(s.form.sun, 0.0f, 1.0f);   // FEAT-FORM
    u.skySun[0] = s.skySun.color[0];                       // FEAT-OURSUN
    u.skySun[1] = s.skySun.color[1];                       // FEAT-OURSUN
    u.skySun[2] = s.skySun.color[2];                       // FEAT-OURSUN
    u.skySun[3] = s.skySun.on ? (std::clamp(s.skySun.size, 0.2f, 10.0f) * (3.14159265358979323846f / 180.0f)) : 0.0f; // FEAT-OURSUN
    u.skySunExtra[0] = std::clamp(s.skySun.glow, 0.0f, 2.0f); // FEAT-OURSUN
    u.darkParam[0] = s.dark.on ? 1.0f : 0.0f; // FEAT-T111
    u.darkParam[1] = std::max(s.dark.strength, 0.0f);
    u.darkParam[2] = std::max(s.dark.keepbright, 0.0f);
    u.darkParam[3] = 0.0f;
    u.darkColor[0] = s.dark.color[0];
    u.darkColor[1] = s.dark.color[1];
    u.darkColor[2] = s.dark.color[2];
    u.darkColor[3] = 0.0f;
    return true;
}

bool enhCreateCloudNoise3D(EnhFx &fx) // FEAT-T9: 64^3 tileable RGBA8 3D noise
{
    constexpr uint32_t N = 64u;
    auto hash3 = [](int x, int y, int z, int seed) -> float {
        uint32_t h = static_cast<uint32_t>(x * 374761393 + y * 668265263 + z * 2147483647 + seed * 1597334677);
        h = (h ^ (h >> 13u)) * 1274126177u;
        h ^= (h >> 16u);
        return static_cast<float>(h & 0x00FFFFFFu) / 16777216.0f;
    };
    auto tileVal = [&](float fx0, float fy0, float fz0, int period, int seed) -> float {
        const float px = fx0 * static_cast<float>(period);
        const float py = fy0 * static_cast<float>(period);
        const float pz = fz0 * static_cast<float>(period);
        const int x0 = static_cast<int>(std::floor(px));
        const int y0 = static_cast<int>(std::floor(py));
        const int z0 = static_cast<int>(std::floor(pz));
        const float tx = px - static_cast<float>(x0);
        const float ty = py - static_cast<float>(y0);
        const float tz = pz - static_cast<float>(z0);
        const float ux = tx * tx * (3.0f - 2.0f * tx);
        const float uy = ty * ty * (3.0f - 2.0f * ty);
        const float uz = tz * tz * (3.0f - 2.0f * tz);
        auto wrap = [&](int v) -> int {
            const int r = v % period;
            return (r < 0) ? (r + period) : r;
        };
        const int ax0 = wrap(x0), ax1 = wrap(x0 + 1);
        const int ay0 = wrap(y0), ay1 = wrap(y0 + 1);
        const int az0 = wrap(z0), az1 = wrap(z0 + 1);
        const float c000 = hash3(ax0, ay0, az0, seed), c100 = hash3(ax1, ay0, az0, seed);
        const float c010 = hash3(ax0, ay1, az0, seed), c110 = hash3(ax1, ay1, az0, seed);
        const float c001 = hash3(ax0, ay0, az1, seed), c101 = hash3(ax1, ay0, az1, seed);
        const float c011 = hash3(ax0, ay1, az1, seed), c111 = hash3(ax1, ay1, az1, seed);
        const float x00 = c000 + (c100 - c000) * ux;
        const float x10 = c010 + (c110 - c010) * ux;
        const float x01 = c001 + (c101 - c001) * ux;
        const float x11 = c011 + (c111 - c011) * ux;
        const float y0v = x00 + (x10 - x00) * uy;
        const float y1v = x01 + (x11 - x01) * uy;
        return y0v + (y1v - y0v) * uz;
    };
    auto tileWorley = [&](float fx0, float fy0, float fz0, int period, int seed) -> float {
        const float px = fx0 * static_cast<float>(period);
        const float py = fy0 * static_cast<float>(period);
        const float pz = fz0 * static_cast<float>(period);
        const int cx = static_cast<int>(std::floor(px));
        const int cy = static_cast<int>(std::floor(py));
        const int cz = static_cast<int>(std::floor(pz));
        float minD2 = 1e9f;
        for (int dz = -1; dz <= 1; ++dz)
        {
            for (int dy = -1; dy <= 1; ++dy)
            {
                for (int dx = -1; dx <= 1; ++dx)
                {
                    const int nx = cx + dx, ny = cy + dy, nz = cz + dz;
                    const int wx = ((nx % period) + period) % period;
                    const int wy = ((ny % period) + period) % period;
                    const int wz = ((nz % period) + period) % period;
                    const float jx = static_cast<float>(nx) + hash3(wx, wy, wz, seed);
                    const float jy = static_cast<float>(ny) + hash3(wx, wy, wz, seed + 17);
                    const float jz = static_cast<float>(nz) + hash3(wx, wy, wz, seed + 53);
                    const float ddx = px - jx, ddy = py - jy, ddz = pz - jz;
                    const float d2 = ddx * ddx + ddy * ddy + ddz * ddz;
                    if (d2 < minD2) minD2 = d2;
                }
            }
        }
        return std::clamp(1.0f - std::sqrt(minD2), 0.0f, 1.0f);
    };

    const VkDeviceSize byteSize = static_cast<VkDeviceSize>(N) * N * N * 4u;
    BufferCopy staging{};
    if (!createHostBuffer(byteSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, staging) || !staging.mapped)
        return false;

    uint8_t *dst = reinterpret_cast<uint8_t *>(staging.mapped);
    for (uint32_t z = 0; z < N; ++z)
    {
        const float fz = (static_cast<float>(z) + 0.5f) / static_cast<float>(N);
        for (uint32_t y = 0; y < N; ++y)
        {
            const float fy = (static_cast<float>(y) + 0.5f) / static_cast<float>(N);
            for (uint32_t x = 0; x < N; ++x)
            {
                const float fx0 = (static_cast<float>(x) + 0.5f) / static_cast<float>(N);
                const float fbm = 0.55f * tileVal(fx0, fy, fz, 4, 1) +
                                  0.30f * tileVal(fx0, fy, fz, 8, 2) +
                                  0.15f * tileVal(fx0, fy, fz, 16, 3);
                const float wor = tileWorley(fx0, fy, fz, 6, 4);
                const float r = std::clamp(0.55f * fbm + 0.45f * wor, 0.0f, 1.0f);
                const float g = std::clamp(0.65f * tileVal(fx0, fy, fz, 8, 5) + 0.35f * tileWorley(fx0, fy, fz, 10, 6), 0.0f, 1.0f);
                const float b = std::clamp(tileVal(fx0, fy, fz, 16, 7), 0.0f, 1.0f);
                const float a = std::clamp(tileVal(fx0, fy, fz, 24, 8), 0.0f, 1.0f);
                const size_t idx = ((static_cast<size_t>(z) * N + y) * N + x) * 4u;
                dst[idx + 0] = static_cast<uint8_t>(std::lround(r * 255.0f));
                dst[idx + 1] = static_cast<uint8_t>(std::lround(g * 255.0f));
                dst[idx + 2] = static_cast<uint8_t>(std::lround(b * 255.0f));
                dst[idx + 3] = static_cast<uint8_t>(std::lround(a * 255.0f));
            }
        }
    }

    VkImageCreateInfo ici{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ici.imageType = VK_IMAGE_TYPE_3D;
    ici.format = VK_FORMAT_R8G8B8A8_UNORM;
    ici.extent = {N, N, N};
    ici.mipLevels = 1;
    ici.arrayLayers = 1;
    ici.samples = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    ici.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(s_vk.device, &ici, nullptr, &fx.cloudNoiseImg) != VK_SUCCESS)
    {
        enhDestroyBuffer(staging);
        return false;
    }
    VkMemoryRequirements req{};
    vkGetImageMemoryRequirements(s_vk.device, fx.cloudNoiseImg, &req);
    VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = findMemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (vkAllocateMemory(s_vk.device, &mai, nullptr, &fx.cloudNoiseMem) != VK_SUCCESS ||
        vkBindImageMemory(s_vk.device, fx.cloudNoiseImg, fx.cloudNoiseMem, 0) != VK_SUCCESS)
    {
        enhDestroyBuffer(staging);
        return false;
    }

    VkImageViewCreateInfo ivci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    ivci.image = fx.cloudNoiseImg;
    ivci.viewType = VK_IMAGE_VIEW_TYPE_3D;
    ivci.format = VK_FORMAT_R8G8B8A8_UNORM;
    ivci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (vkCreateImageView(s_vk.device, &ivci, nullptr, &fx.cloudNoiseView) != VK_SUCCESS)
    {
        enhDestroyBuffer(staging);
        return false;
    }

    VkSamplerCreateInfo sci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sci.magFilter = VK_FILTER_LINEAR;
    sci.minFilter = VK_FILTER_LINEAR;
    sci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    sci.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sci.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sci.maxLod = 1.0f;
    if (vkCreateSampler(s_vk.device, &sci, nullptr, &fx.cloudNoiseSampler) != VK_SUCCESS)
    {
        enhDestroyBuffer(staging);
        return false;
    }

    VkCommandBufferAllocateInfo cbai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cbai.commandPool = s_vk.uploadPool;
    cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cbai.commandBufferCount = 1;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    if (vkAllocateCommandBuffers(s_vk.device, &cbai, &cmd) != VK_SUCCESS)
    {
        enhDestroyBuffer(staging);
        return false;
    }
    VkCommandBufferBeginInfo cbbi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    cbbi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cmd, &cbbi);
    imageBarrier(cmd, fx.cloudNoiseImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                 VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {N, N, N};
    vkCmdCopyBufferToImage(cmd, staging.buffer, fx.cloudNoiseImg, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    imageBarrier(cmd, fx.cloudNoiseImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    vkEndCommandBuffer(cmd);
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd;
    vkQueueSubmit(s_vk.queue, 1, &si, VK_NULL_HANDLE);
    vkQueueWaitIdle(s_vk.queue);
    vkFreeCommandBuffers(s_vk.device, s_vk.uploadPool, 1, &cmd);
    enhDestroyBuffer(staging);
    return true;
}

bool enhCreateEffects()
{
    EnhFx &fx = s_enh.fx;
    for (uint32_t i = 0; i < kEnhLevels; ++i)
    {
        fx.levelW[i] = std::max(1u, s_vk.targetW >> (i + 1));
        fx.levelH[i] = std::max(1u, s_vk.targetH >> (i + 1));
        if (!createImageAndView(fx.levelW[i], fx.levelH[i], VK_FORMAT_R8G8B8A8_UNORM, VK_SAMPLE_COUNT_1_BIT,
                                VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                                    VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                                VK_IMAGE_ASPECT_COLOR_BIT, fx.level[i], fx.levelMem[i], fx.levelView[i]))
            return false;
    }

    for (int i = 0; i < 2; ++i) // FIX-SCN22: ping-pong RG16F scenery shadow history
    {
        if (!createImageAndView(s_vk.targetW, s_vk.targetH, VK_FORMAT_R16G16_SFLOAT, VK_SAMPLE_COUNT_1_BIT,
                                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                VK_IMAGE_ASPECT_COLOR_BIT, fx.shistImg[i], fx.shistMem[i], fx.shistView[i]))
            return false;
        fx.shistLayoutInit[i] = false;
    }

    for (uint32_t i = 0; i < kBloomLevels; ++i) // FIX-ATMO2: 5-level R16G16B16A16_SFLOAT bloom chain
    {
        fx.bloomW[i] = std::max(1u, s_vk.targetW >> (i + 1));
        fx.bloomH[i] = std::max(1u, s_vk.targetH >> (i + 1));
        if (!createImageAndView(fx.bloomW[i], fx.bloomH[i], VK_FORMAT_R16G16B16A16_SFLOAT, VK_SAMPLE_COUNT_1_BIT,
                                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                VK_IMAGE_ASPECT_COLOR_BIT, fx.bloomImg[i], fx.bloomMem[i], fx.bloomView[i]))
            return false;
    }

    for (int i = 0; i < 2; ++i) // FEAT-VOLFOG: ping-pong 1280x720 RGBA16F light/density atlas
    {
        if (!createImageAndView(EnhFx::kFogAtlasW, EnhFx::kFogAtlasH, VK_FORMAT_R16G16B16A16_SFLOAT, VK_SAMPLE_COUNT_1_BIT,
                                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                VK_IMAGE_ASPECT_COLOR_BIT, fx.fogLightImg[i], fx.fogLightMem[i], fx.fogLightView[i]))
            return false;
        fx.fogLightInit[i] = false;
        if (!createImageAndView(EnhFx::kFogAtlasW, EnhFx::kFogAtlasH, VK_FORMAT_R16G16B16A16_SFLOAT, VK_SAMPLE_COUNT_1_BIT,
                                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                VK_IMAGE_ASPECT_COLOR_BIT, fx.fogLightNonHazeImg[i], fx.fogLightNonHazeMem[i], fx.fogLightNonHazeView[i]))
            return false;
        fx.fogLightNonHazeInit[i] = false;
    }
    if (!createImageAndView(EnhFx::kFogAtlasW, EnhFx::kFogAtlasH, VK_FORMAT_R16G16B16A16_SFLOAT, VK_SAMPLE_COUNT_1_BIT,
                            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                            VK_IMAGE_ASPECT_COLOR_BIT, fx.fogVolImg, fx.fogVolMem, fx.fogVolView))
        return false;
    fx.fogVolInit = false;
    if (!createImageAndView(EnhFx::kFogAtlasW, EnhFx::kFogAtlasH, VK_FORMAT_R16G16B16A16_SFLOAT, VK_SAMPLE_COUNT_1_BIT,
                            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                            VK_IMAGE_ASPECT_COLOR_BIT, fx.fogVolNonHazeImg, fx.fogVolNonHazeMem, fx.fogVolNonHazeView))
        return false;
    fx.fogVolNonHazeInit = false;

    fx.cloudsW = std::max(1u, s_vk.targetW / 2u); // FEAT-T9
    fx.cloudsH = std::max(1u, s_vk.targetH / 2u);
    if (!createImageAndView(fx.cloudsW, fx.cloudsH, VK_FORMAT_R16G16B16A16_SFLOAT, VK_SAMPLE_COUNT_1_BIT,
                            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                            VK_IMAGE_ASPECT_COLOR_BIT, fx.cloudsImg, fx.cloudsMem, fx.cloudsView) ||
        !enhCreateCloudNoise3D(fx))
        return false;

    for (int i = 0; i < 2; ++i) // FEAT-T13: 1024x1024 R16F ground trail ping-pong
    {
        if (!createImageAndView(EnhFx::kGroundTrailSize, EnhFx::kGroundTrailSize, VK_FORMAT_R16_SFLOAT, VK_SAMPLE_COUNT_1_BIT,
                                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                                VK_IMAGE_ASPECT_COLOR_BIT, fx.groundTrailImg[i], fx.groundTrailMem[i], fx.groundTrailView[i]))
            return false;
        fx.groundTrailInit[i] = false;
    }

    if (!createImageAndView(EnhFx::kGlossSize, EnhFx::kGlossSize, VK_FORMAT_R8_UNORM, VK_SAMPLE_COUNT_1_BIT, // FEAT-T14
                            VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                            VK_IMAGE_ASPECT_COLOR_BIT, fx.glossImg, fx.glossMem, fx.glossView) ||
        !createHostBuffer(EnhFx::kGlossSize * EnhFx::kGlossSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, fx.glossStaging))
        return false;
    fx.glossInit = false;

    if (!createImageAndView(s_vk.targetW, s_vk.targetH, VK_FORMAT_R8G8B8A8_UNORM, s_vk.msaaSamples, // FEAT-T111
                            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                            VK_IMAGE_ASPECT_COLOR_BIT, fx.addMaskImg, fx.addMaskMem, fx.addMaskView))
        return false;
    if (s_vk.msaaSamples > VK_SAMPLE_COUNT_1_BIT)
    {
        if (!createImageAndView(s_vk.targetW, s_vk.targetH, VK_FORMAT_R8G8B8A8_UNORM, VK_SAMPLE_COUNT_1_BIT,
                                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                                VK_IMAGE_ASPECT_COLOR_BIT, fx.addMaskResolveImg, fx.addMaskResolveMem, fx.addMaskResolveView))
            return false;
    }
    fx.addMaskInit = false;

    // 0: colour copy, 1: depth, 2..5: downsampled colour, 6: settings, 7: near sun map, 8: char map, 9: far sun map, 10: far char map, 11: shadow history, 12: bloom, 13: grass mask, 14: volfog integrated, 15: volfog light end, 16: volfog non-haze, 17: bounce probes, 18: surface relief, 19: relief geo normal, 27: additive mask
    constexpr uint32_t kImages = 2 + kEnhLevels;
    constexpr uint32_t kUboBinding = kImages; // 6
    constexpr uint32_t kSunBinding = kImages + 1; // 7 FEAT-SCN4
    constexpr uint32_t kCharBinding = kImages + 2; // 8 FEAT-SCN10
    constexpr uint32_t kFarBinding = kImages + 3; // 9 FIX-SCN14
    constexpr uint32_t kCharFarBinding = kImages + 4; // 10 FIX-SCN16
    constexpr uint32_t kShadowHistBinding = kImages + 5; // 11 FIX-SCN22
    constexpr uint32_t kBloomBinding = kImages + 6; // 12 FIX-ATMO2
    constexpr uint32_t kGrassMaskBinding = kImages + 7; // 13 FEAT-GRASSMASK
    constexpr uint32_t kFogVolBinding = kImages + 8; // 14 FEAT-VOLFOG
    constexpr uint32_t kFogLightEndBinding = kImages + 9; // 15 FEAT-VOLFOG
    constexpr uint32_t kFogVolNonHazeBinding = kImages + 10; // 16 FEAT-VOLFOG2
    constexpr uint32_t kBounceBinding = kImages + 11; // 17 FEAT-BOUNCE
    constexpr uint32_t kReliefBinding = kImages + 12; // 18 FEAT-RELIEF
    constexpr uint32_t kReliefGeoBinding = kImages + 13; // 19 FEAT-RELIEF2
    constexpr uint32_t kWaterHeightBinding = kImages + 14; // 20 FEAT-T7
    constexpr uint32_t kWaterShoreBinding = kImages + 15; // 21 FEAT-T7
    constexpr uint32_t kWaterSparkleBinding = kImages + 16; // 22 FEAT-T7
    constexpr uint32_t kWaterWaveBinding = kImages + 17; // 23 FEAT-T7
    constexpr uint32_t kCloudsBinding = kImages + 18; // 24 FEAT-T9
    constexpr uint32_t kGroundTrailBinding = kImages + 19; // 25 FEAT-T13
    constexpr uint32_t kGlossBinding = kImages + 20; // 26 FEAT-T14
    constexpr uint32_t kAddMaskBinding = kImages + 21; // 27 FEAT-T111
    VkDescriptorSetLayoutBinding bindings[kImages + 22]{}; // FEAT-SCN4 FEAT-SCN10 FIX-SCN14 FIX-SCN16 FIX-SCN22 FIX-ATMO2 FEAT-GRASSMASK FEAT-VOLFOG FEAT-VOLFOG2 FEAT-BOUNCE FEAT-RELIEF FEAT-RELIEF2 FEAT-T7 FEAT-T9 FEAT-T13 FEAT-T14 FEAT-T111
    for (uint32_t i = 0; i < kImages; ++i)
        bindings[i] = {i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    bindings[kUboBinding] = {kUboBinding, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    bindings[kSunBinding] = {kSunBinding, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}; // FEAT-SCN4
    bindings[kCharBinding] = {kCharBinding, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}; // FEAT-SCN10
    bindings[kFarBinding] = {kFarBinding, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}; // FIX-SCN14
    bindings[kCharFarBinding] = {kCharFarBinding, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}; // FIX-SCN16
    bindings[kShadowHistBinding] = {kShadowHistBinding, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}; // FIX-SCN22
    bindings[kBloomBinding] = {kBloomBinding, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}; // FIX-ATMO2
    bindings[kGrassMaskBinding] = {kGrassMaskBinding, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}; // FEAT-GRASSMASK
    bindings[kFogVolBinding] = {kFogVolBinding, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}; // FEAT-VOLFOG
    bindings[kFogLightEndBinding] = {kFogLightEndBinding, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}; // FEAT-VOLFOG
    bindings[kFogVolNonHazeBinding] = {kFogVolNonHazeBinding, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}; // FEAT-VOLFOG2
    bindings[kBounceBinding] = {kBounceBinding, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}; // FEAT-BOUNCE
    bindings[kReliefBinding] = {kReliefBinding, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}; // FEAT-RELIEF
    bindings[kReliefGeoBinding] = {kReliefGeoBinding, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}; // FEAT-RELIEF2
    bindings[kWaterHeightBinding] = {kWaterHeightBinding, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}; // FEAT-T7
    bindings[kWaterShoreBinding] = {kWaterShoreBinding, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}; // FEAT-T7
    bindings[kWaterSparkleBinding] = {kWaterSparkleBinding, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}; // FEAT-T7
    bindings[kWaterWaveBinding] = {kWaterWaveBinding, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}; // FEAT-T7
    bindings[kCloudsBinding] = {kCloudsBinding, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}; // FEAT-T9
    bindings[kGroundTrailBinding] = {kGroundTrailBinding, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}; // FEAT-T13
    bindings[kGlossBinding] = {kGlossBinding, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}; // FEAT-T14
    bindings[kAddMaskBinding] = {kAddMaskBinding, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}; // FEAT-T111
    VkDescriptorSetLayoutCreateInfo dslci{};
    dslci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    dslci.bindingCount = kImages + 22; // FEAT-SCN4 FEAT-SCN10 FIX-SCN14 FIX-SCN16 FIX-SCN22 FIX-ATMO2 FEAT-GRASSMASK FEAT-VOLFOG FEAT-VOLFOG2 FEAT-BOUNCE FEAT-RELIEF FEAT-RELIEF2 FEAT-T7 FEAT-T9 FEAT-T13 FEAT-T14 FEAT-T111
    dslci.pBindings = bindings;
    if (vkCreateDescriptorSetLayout(s_vk.device, &dslci, nullptr, &fx.setLayout) != VK_SUCCESS)
        return false;

    VkPipelineLayoutCreateInfo plci{};
    plci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    plci.setLayoutCount = 1;
    plci.pSetLayouts = &fx.setLayout;
    if (vkCreatePipelineLayout(s_vk.device, &plci, nullptr, &fx.pipeLayout) != VK_SUCCESS)
        return false;

    const VkDescriptorPoolSize poolSizes[3] = {
        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, (kImages + 20u) * s_vk.framesInFlight}, // FEAT-SCN4 FEAT-SCN10 FIX-SCN14 FIX-SCN16 FIX-SCN22 FIX-ATMO2 FEAT-GRASSMASK FEAT-VOLFOG FEAT-VOLFOG2 FEAT-RELIEF FEAT-RELIEF2 FEAT-T7 FEAT-T9 FEAT-T13 FEAT-T14 FEAT-T111
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, s_vk.framesInFlight},
        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, s_vk.framesInFlight}}; // FEAT-BOUNCE
    VkDescriptorPoolCreateInfo dpci{};
    dpci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    dpci.maxSets = s_vk.framesInFlight;
    dpci.poolSizeCount = 3;
    dpci.pPoolSizes = poolSizes;
    if (vkCreateDescriptorPool(s_vk.device, &dpci, nullptr, &fx.descPool) != VK_SUCCESS)
        return false;

    const VkSampler nearest = getOrCreateSampler(SamplerKey{rdgfx::TextureFilter::Nearest, rdgfx::TextureFilter::Nearest,
                                                            rdgfx::TextureWrap::Clamp, rdgfx::TextureWrap::Clamp});
    const VkSampler linear = getOrCreateSampler(SamplerKey{rdgfx::TextureFilter::Linear, rdgfx::TextureFilter::Linear,
                                                           rdgfx::TextureWrap::Clamp, rdgfx::TextureWrap::Clamp});
    if (nearest == VK_NULL_HANDLE || linear == VK_NULL_HANDLE || !sceneryEnsureSunResources()) // FEAT-SCN4
        return false;

    if (!createHostBuffer(sizeof(float) * 24u, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, fx.bounceDummyBuf)) // FEAT-BOUNCE
        return false;
    if (fx.bounceDummyBuf.mapped)
        std::memset(fx.bounceDummyBuf.mapped, 0, sizeof(float) * 24u);

    fx.ubos.assign(s_vk.framesInFlight, BufferCopy{});
    fx.sets.assign(s_vk.framesInFlight, VK_NULL_HANDLE);
    for (uint32_t f = 0; f < s_vk.framesInFlight; ++f)
    {
        if (!createHostBuffer(sizeof(EnhFxUniforms),
                              VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, fx.ubos[f]))
            return false;

        VkDescriptorSetAllocateInfo dsai{};
        dsai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        dsai.descriptorPool = fx.descPool;
        dsai.descriptorSetCount = 1;
        dsai.pSetLayouts = &fx.setLayout;
        if (vkAllocateDescriptorSets(s_vk.device, &dsai, &fx.sets[f]) != VK_SUCCESS)
            return false;

        VkDescriptorImageInfo images[kImages];
        images[0] = {nearest, s_enh.copyView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        images[1] = {nearest, s_vk.depthView, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
        for (uint32_t i = 0; i < kEnhLevels; ++i)
            images[2 + i] = {linear, fx.levelView[i], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        const VkDescriptorImageInfo sunImg{scenerySunSampler(), scenerySunView(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL}; // FEAT-SCN4
        const VkDescriptorImageInfo charImg{scenerySunSampler(), sceneryCharView(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL}; // FEAT-SCN10
        const VkDescriptorImageInfo farImg{scenerySunSampler(), sceneryFarView(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL}; // FIX-SCN14
        const VkDescriptorImageInfo charFarImg{scenerySunSampler(), sceneryCharFarView(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL}; // FIX-SCN16
        const VkDescriptorImageInfo shistInitImg{nearest, fx.shistView[0], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FIX-SCN22
        const VkDescriptorImageInfo bloomInitImg{linear, fx.bloomView[0], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FIX-ATMO2
        const VkDescriptorImageInfo grassMaskImg{nearest, s_enh.grassMaskView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-GRASSMASK
        const VkDescriptorImageInfo fogVolInitImg{nearest, fx.fogVolView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-VOLFOG
        const VkDescriptorImageInfo fogLightInitImg{nearest, fx.fogLightView[0], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-VOLFOG
        const VkDescriptorImageInfo fogVolNhInitImg{nearest, fx.fogVolNonHazeView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-VOLFOG2
        const VkDescriptorBufferInfo ubo{fx.ubos[f].buffer, 0, sizeof(EnhFxUniforms)};
        const VkDescriptorBufferInfo bounceInit{fx.bounceDummyBuf.buffer, 0, VK_WHOLE_SIZE}; // FEAT-BOUNCE
        const VkDescriptorImageInfo cloudsInitImg{linear, fx.cloudsView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-T9
        const VkDescriptorImageInfo groundTrailInitImg{linear, fx.groundTrailView[0], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-T13
        const VkDescriptorImageInfo glossInitImg{linear, fx.glossView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-T14
        const VkDescriptorImageInfo addMaskInitImg{nearest, (fx.addMaskResolveView != VK_NULL_HANDLE) ? fx.addMaskResolveView : fx.addMaskView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-T111

        VkWriteDescriptorSet writes[kImages + 22]{}; // FEAT-SCN4 FEAT-SCN10 FIX-SCN14 FIX-SCN16 FIX-SCN22 FIX-ATMO2 FEAT-GRASSMASK FEAT-VOLFOG FEAT-VOLFOG2 FEAT-BOUNCE FEAT-RELIEF FEAT-RELIEF2 FEAT-T7 FEAT-T9 FEAT-T13 FEAT-T14 FEAT-T111
        for (uint32_t i = 0; i <= kImages + 21; ++i) // FEAT-SCN4 FEAT-SCN10 FIX-SCN14 FIX-SCN16 FIX-SCN22 FIX-ATMO2 FEAT-GRASSMASK FEAT-VOLFOG FEAT-VOLFOG2 FEAT-BOUNCE FEAT-RELIEF FEAT-RELIEF2 FEAT-T7 FEAT-T9 FEAT-T13 FEAT-T14 FEAT-T111
        {
            writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[i].dstSet = fx.sets[f];
            writes[i].dstBinding = i;
            writes[i].descriptorCount = 1;
            if (i < kImages)
            {
                writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                writes[i].pImageInfo = &images[i];
            }
            else if (i == kUboBinding)
            {
                writes[i].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
                writes[i].pBufferInfo = &ubo;
            }
            else if (i == kSunBinding) // FEAT-SCN4
            {
                writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                writes[i].pImageInfo = &sunImg;
            }
            else if (i == kCharBinding) // FEAT-SCN10
            {
                writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                writes[i].pImageInfo = &charImg;
            }
            else if (i == kFarBinding) // FIX-SCN14
            {
                writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                writes[i].pImageInfo = &farImg;
            }
            else if (i == kCharFarBinding) // FIX-SCN16
            {
                writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                writes[i].pImageInfo = &charFarImg;
            }
            else if (i == kShadowHistBinding) // FIX-SCN22
            {
                writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                writes[i].pImageInfo = &shistInitImg;
            }
            else if (i == kBloomBinding) // FIX-ATMO2
            {
                writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                writes[i].pImageInfo = &bloomInitImg;
            }
            else if (i == kGrassMaskBinding) // FEAT-GRASSMASK
            {
                writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                writes[i].pImageInfo = &grassMaskImg;
            }
            else if (i == kFogVolBinding) // FEAT-VOLFOG
            {
                writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                writes[i].pImageInfo = &fogVolInitImg;
            }
            else if (i == kFogLightEndBinding) // FEAT-VOLFOG
            {
                writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                writes[i].pImageInfo = &fogLightInitImg;
            }
            else if (i == kFogVolNonHazeBinding) // FEAT-VOLFOG2
            {
                writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                writes[i].pImageInfo = &fogVolNhInitImg;
            }
            else if (i == kBounceBinding) // FEAT-BOUNCE
            {
                writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
                writes[i].pBufferInfo = &bounceInit;
            }
            else if (i == kReliefBinding) // FEAT-RELIEF
            {
                writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                writes[i].pImageInfo = &grassMaskImg;
            }
            else if (i == kCloudsBinding) // FEAT-T9
            {
                writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                writes[i].pImageInfo = &cloudsInitImg;
            }
            else if (i == kGroundTrailBinding) // FEAT-T13
            {
                writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                writes[i].pImageInfo = &groundTrailInitImg;
            }
            else if (i == kGlossBinding) // FEAT-T14
            {
                writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                writes[i].pImageInfo = &glossInitImg;
            }
            else if (i == kAddMaskBinding) // FEAT-T111
            {
                writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                writes[i].pImageInfo = &addMaskInitImg;
            }
            else // FEAT-RELIEF2 FEAT-T7: kReliefGeoBinding and kWater*Binding
            {
                writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                writes[i].pImageInfo = &grassMaskImg;
            }
        }
        vkUpdateDescriptorSets(s_vk.device, kImages + 22, writes, 0, nullptr); // FEAT-SCN4 FEAT-SCN10 FIX-SCN14 FIX-SCN16 FIX-SCN22 FIX-ATMO2 FEAT-GRASSMASK FEAT-VOLFOG FEAT-VOLFOG2 FEAT-BOUNCE FEAT-RELIEF FEAT-RELIEF2 FEAT-T7 FEAT-T9 FEAT-T13 FEAT-T14 FEAT-T111
    }

    // FIX-SCN22: shadow history pass descriptor layout, pool, sets, and RG16F pipeline
    const VkDescriptorSetLayoutBinding shistBindings[6] = {
        {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {4, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {5, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}}; // FEAT-GRASSMASK
    VkDescriptorSetLayoutCreateInfo sdsl{};
    sdsl.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    sdsl.bindingCount = 6;
    sdsl.pBindings = shistBindings;
    if (vkCreateDescriptorSetLayout(s_vk.device, &sdsl, nullptr, &fx.shistSetLayout) != VK_SUCCESS)
        return false;
    VkPipelineLayoutCreateInfo splci{};
    splci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    splci.setLayoutCount = 1;
    splci.pSetLayouts = &fx.shistSetLayout;
    if (vkCreatePipelineLayout(s_vk.device, &splci, nullptr, &fx.shistPipeLayout) != VK_SUCCESS)
        return false;
    const VkDescriptorPoolSize shistPools[2] = {
        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 5u * s_vk.framesInFlight}, // FEAT-GRASSMASK
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, s_vk.framesInFlight}};
    VkDescriptorPoolCreateInfo sdp{};
    sdp.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    sdp.maxSets = s_vk.framesInFlight;
    sdp.poolSizeCount = 2;
    sdp.pPoolSizes = shistPools;
    if (vkCreateDescriptorPool(s_vk.device, &sdp, nullptr, &fx.shistDescPool) != VK_SUCCESS)
        return false;
    fx.shistUbos.assign(s_vk.framesInFlight, BufferCopy{});
    fx.shistSets.assign(s_vk.framesInFlight, VK_NULL_HANDLE);
    for (uint32_t f = 0; f < s_vk.framesInFlight; ++f)
    {
        if (!createHostBuffer(sizeof(EnhShistUniforms),
                              VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, fx.shistUbos[f]))
            return false;
        VkDescriptorSetAllocateInfo dsai{};
        dsai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        dsai.descriptorPool = fx.shistDescPool;
        dsai.descriptorSetCount = 1;
        dsai.pSetLayouts = &fx.shistSetLayout;
        if (vkAllocateDescriptorSets(s_vk.device, &dsai, &fx.shistSets[f]) != VK_SUCCESS)
            return false;
        const VkDescriptorImageInfo dImg{nearest, s_vk.depthView, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
        const VkDescriptorImageInfo pImg{nearest, fx.shistView[0], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        const VkDescriptorImageInfo sImg{scenerySunSampler(), scenerySunView(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
        const VkDescriptorImageInfo fImg{scenerySunSampler(), sceneryFarView(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
        const VkDescriptorImageInfo mImg{nearest, s_enh.grassMaskView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-GRASSMASK
        const VkDescriptorBufferInfo sUbo{fx.shistUbos[f].buffer, 0, sizeof(EnhShistUniforms)};
        VkWriteDescriptorSet sw[6]{};
        for (uint32_t i = 0; i < 6u; ++i)
        {
            sw[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            sw[i].dstSet = fx.shistSets[f];
            sw[i].dstBinding = i;
            sw[i].descriptorCount = 1;
            sw[i].descriptorType = (i == 4u) ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        }
        sw[0].pImageInfo = &dImg;
        sw[1].pImageInfo = &pImg;
        sw[2].pImageInfo = &sImg;
        sw[3].pImageInfo = &fImg;
        sw[4].pBufferInfo = &sUbo;
        sw[5].pImageInfo = &mImg;
        vkUpdateDescriptorSets(s_vk.device, 6, sw, 0, nullptr);
    }

    // FIX-ATMO2: 5-level bloom chain descriptor layout, pool, 9 sets/frame, and R16G16B16A16F pipelines
    const VkDescriptorSetLayoutBinding bloomBind{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo bdsl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 1, &bloomBind};
    if (vkCreateDescriptorSetLayout(s_vk.device, &bdsl, nullptr, &fx.bloomSetLayout) != VK_SUCCESS)
        return false;
    const VkPushConstantRange bpcr{VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(EnhBloomPush)};
    VkPipelineLayoutCreateInfo bplci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &fx.bloomSetLayout, 1, &bpcr};
    if (vkCreatePipelineLayout(s_vk.device, &bplci, nullptr, &fx.bloomPipeLayout) != VK_SUCCESS)
        return false;
    const uint32_t bloomSetsTotal = 9u * s_vk.framesInFlight;
    const VkDescriptorPoolSize bpool{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, bloomSetsTotal};
    VkDescriptorPoolCreateInfo bdp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, bloomSetsTotal, 1, &bpool};
    if (vkCreateDescriptorPool(s_vk.device, &bdp, nullptr, &fx.bloomDescPool) != VK_SUCCESS)
        return false;
    fx.bloomSets.assign(bloomSetsTotal, VK_NULL_HANDLE);
    for (uint32_t f = 0; f < s_vk.framesInFlight; ++f)
    {
        const VkImageView views[9] = {
            s_enh.copyView,
            fx.bloomView[0], fx.bloomView[1], fx.bloomView[2], fx.bloomView[3],
            fx.bloomView[1], fx.bloomView[2], fx.bloomView[3], fx.bloomView[4]};
        for (uint32_t s = 0; s < 9u; ++s)
        {
            const uint32_t idx = f * 9u + s;
            VkDescriptorSetAllocateInfo dsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, fx.bloomDescPool, 1, &fx.bloomSetLayout};
            if (vkAllocateDescriptorSets(s_vk.device, &dsai, &fx.bloomSets[idx]) != VK_SUCCESS)
                return false;
            const VkDescriptorImageInfo img{linear, views[s], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            const VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, fx.bloomSets[idx], 0, 0, 1,
                                         VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &img, nullptr, nullptr};
            vkUpdateDescriptorSets(s_vk.device, 1, &w, 0, nullptr);
        }
    }
    const VkFormat bloomFmt = VK_FORMAT_R16G16B16A16_SFLOAT;
    if (!enhLoadPipeline("fx_bloom.frag.spv", fx.bloomPipeLayout, VK_FORMAT_UNDEFINED, fx.bloomDownPipe, &bloomFmt, 1u, false) ||
        !enhLoadPipeline("fx_bloom.frag.spv", fx.bloomPipeLayout, VK_FORMAT_UNDEFINED, fx.bloomUpPipe, &bloomFmt, 1u, true))
        return false;

    // No depth attachment: the depth image is sampled while this pipeline draws.
    const bool ms = s_vk.msaaSamples > VK_SAMPLE_COUNT_1_BIT;

    // FEAT-T9: half-res volumetric clouds descriptor layout, pool, sets, and RGBA16F pipeline
    {
        const VkDescriptorSetLayoutBinding cb[3] = {
            {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {2, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
        VkDescriptorSetLayoutCreateInfo cdsl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 3, cb};
        if (vkCreateDescriptorSetLayout(s_vk.device, &cdsl, nullptr, &fx.cloudsSetLayout) != VK_SUCCESS)
            return false;
        VkPipelineLayoutCreateInfo cpl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &fx.cloudsSetLayout, 0, nullptr};
        if (vkCreatePipelineLayout(s_vk.device, &cpl, nullptr, &fx.cloudsPipeLayout) != VK_SUCCESS)
            return false;
        const VkDescriptorPoolSize cpools[2] = {
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2u * s_vk.framesInFlight},
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, s_vk.framesInFlight}};
        VkDescriptorPoolCreateInfo cdp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, s_vk.framesInFlight, 2, cpools};
        if (vkCreateDescriptorPool(s_vk.device, &cdp, nullptr, &fx.cloudsDescPool) != VK_SUCCESS)
            return false;
        fx.cloudUbos.assign(s_vk.framesInFlight, BufferCopy{});
        fx.cloudsSets.assign(s_vk.framesInFlight, VK_NULL_HANDLE);
        for (uint32_t f = 0; f < s_vk.framesInFlight; ++f)
        {
            if (!createHostBuffer(sizeof(EnhCloudUniforms),
                                  VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, fx.cloudUbos[f]))
                return false;
            VkDescriptorSetAllocateInfo dsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, fx.cloudsDescPool, 1, &fx.cloudsSetLayout};
            if (vkAllocateDescriptorSets(s_vk.device, &dsai, &fx.cloudsSets[f]) != VK_SUCCESS)
                return false;
            const VkDescriptorImageInfo nImg{fx.cloudNoiseSampler, fx.cloudNoiseView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            const VkDescriptorImageInfo dImg{nearest, s_vk.depthView, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
            const VkDescriptorBufferInfo cUbo{fx.cloudUbos[f].buffer, 0, sizeof(EnhCloudUniforms)};
            const VkWriteDescriptorSet cw[3] = {
                {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, fx.cloudsSets[f], 0, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &nImg, nullptr, nullptr},
                {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, fx.cloudsSets[f], 1, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &dImg, nullptr, nullptr},
                {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, fx.cloudsSets[f], 2, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &cUbo, nullptr}};
            vkUpdateDescriptorSets(s_vk.device, 3, cw, 0, nullptr);
        }
        if (!enhLoadPipeline(ms ? "clouds_ms.frag.spv" : "clouds.frag.spv", fx.cloudsPipeLayout,
                             VK_FORMAT_UNDEFINED, fx.cloudsPipeline, &bloomFmt, 1u))
            return false;
    }

    // FEAT-T13: 1024x1024 R16F ground trail descriptor layout, pool, sets, and pipeline
    {
        const VkDescriptorSetLayoutBinding gtb{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        const VkDescriptorSetLayoutCreateInfo gtdsl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 1, &gtb};
        if (vkCreateDescriptorSetLayout(s_vk.device, &gtdsl, nullptr, &fx.groundTrailSetLayout) != VK_SUCCESS)
            return false;
        const VkPushConstantRange gtpcr{VK_SHADER_STAGE_FRAGMENT_BIT, 0, 64u};
        const VkPipelineLayoutCreateInfo gtpl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &fx.groundTrailSetLayout, 1, &gtpcr};
        if (vkCreatePipelineLayout(s_vk.device, &gtpl, nullptr, &fx.groundTrailPipeLayout) != VK_SUCCESS)
            return false;
        const VkDescriptorPoolSize gtps{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, s_vk.framesInFlight};
        const VkDescriptorPoolCreateInfo gtdp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, s_vk.framesInFlight, 1, &gtps};
        if (vkCreateDescriptorPool(s_vk.device, &gtdp, nullptr, &fx.groundTrailDescPool) != VK_SUCCESS)
            return false;
        fx.groundTrailSets.assign(s_vk.framesInFlight, VK_NULL_HANDLE);
        for (uint32_t f = 0; f < s_vk.framesInFlight; ++f)
        {
            VkDescriptorSetAllocateInfo dsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, fx.groundTrailDescPool, 1, &fx.groundTrailSetLayout};
            if (vkAllocateDescriptorSets(s_vk.device, &dsai, &fx.groundTrailSets[f]) != VK_SUCCESS)
                return false;
        }
        const VkFormat gtFmt = VK_FORMAT_R16_SFLOAT;
        if (!enhLoadPipeline("ground_trail.frag.spv", fx.groundTrailPipeLayout, VK_FORMAT_UNDEFINED, fx.groundTrailPipeline, &gtFmt, 1u))
            return false;
    }
    const VkFormat shistFmt = VK_FORMAT_R16G16_SFLOAT;
    if (!enhLoadPipeline(ms ? "fx_shist_ms.frag.spv" : "fx_shist.frag.spv", fx.shistPipeLayout,
                         VK_FORMAT_UNDEFINED, fx.shistPipeline, &shistFmt, 1u))
        return false;

    // FEAT-VOLFOG FEAT-VOLFOG2: fog_light & fog_integrate descriptor layouts, pools, sets, and RGBA16F pipelines
    {
        const VkDescriptorSetLayoutBinding flb[5] = {
            {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {3, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {4, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
        VkDescriptorSetLayoutCreateInfo dsl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 5, flb};
        if (vkCreateDescriptorSetLayout(s_vk.device, &dsl, nullptr, &fx.fogLightSetLayout) != VK_SUCCESS)
            return false;
        VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &fx.fogLightSetLayout, 0, nullptr};
        if (vkCreatePipelineLayout(s_vk.device, &pl, nullptr, &fx.fogLightPipeLayout) != VK_SUCCESS)
            return false;
        const VkDescriptorPoolSize fps[2] = {
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 4u * s_vk.framesInFlight},
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, s_vk.framesInFlight}};
        VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, s_vk.framesInFlight, 2, fps};
        if (vkCreateDescriptorPool(s_vk.device, &dp, nullptr, &fx.fogLightDescPool) != VK_SUCCESS)
            return false;

        const VkDescriptorSetLayoutBinding fib[3] = {
            {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
        VkDescriptorSetLayoutCreateInfo idsl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 3, fib};
        if (vkCreateDescriptorSetLayout(s_vk.device, &idsl, nullptr, &fx.fogIntSetLayout) != VK_SUCCESS)
            return false;
        VkPipelineLayoutCreateInfo ipl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &fx.fogIntSetLayout, 0, nullptr};
        if (vkCreatePipelineLayout(s_vk.device, &ipl, nullptr, &fx.fogIntPipeLayout) != VK_SUCCESS)
            return false;
        const VkDescriptorPoolSize ips[2] = {
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2u * s_vk.framesInFlight},
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, s_vk.framesInFlight}};
        VkDescriptorPoolCreateInfo idp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, s_vk.framesInFlight, 2, ips};
        if (vkCreateDescriptorPool(s_vk.device, &idp, nullptr, &fx.fogIntDescPool) != VK_SUCCESS)
            return false;

        fx.fogUbos.assign(s_vk.framesInFlight, BufferCopy{});
        fx.fogLightSets.assign(s_vk.framesInFlight, VK_NULL_HANDLE);
        fx.fogIntSets.assign(s_vk.framesInFlight, VK_NULL_HANDLE);
        for (uint32_t f = 0; f < s_vk.framesInFlight; ++f)
        {
            if (!createHostBuffer(sizeof(EnhVolFogUniforms),
                                  VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, fx.fogUbos[f]))
                return false;
            VkDescriptorSetAllocateInfo dsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, fx.fogLightDescPool, 1, &fx.fogLightSetLayout};
            if (vkAllocateDescriptorSets(s_vk.device, &dsai, &fx.fogLightSets[f]) != VK_SUCCESS)
                return false;
            VkDescriptorSetAllocateInfo idsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, fx.fogIntDescPool, 1, &fx.fogIntSetLayout};
            if (vkAllocateDescriptorSets(s_vk.device, &idsai, &fx.fogIntSets[f]) != VK_SUCCESS)
                return false;
            const VkDescriptorBufferInfo fUbo{fx.fogUbos[f].buffer, 0, sizeof(EnhVolFogUniforms)};
            const VkDescriptorImageInfo initPrev{nearest, fx.fogLightView[0], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            const VkDescriptorImageInfo initPrevNh{nearest, fx.fogLightNonHazeView[0], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            const VkDescriptorImageInfo sImg{scenerySunSampler(), scenerySunView(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
            const VkDescriptorImageInfo fImg{scenerySunSampler(), sceneryFarView(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
            VkWriteDescriptorSet fw[5]{};
            for (uint32_t i = 0; i < 5u; ++i)
            {
                fw[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                fw[i].dstSet = fx.fogLightSets[f];
                fw[i].dstBinding = i;
                fw[i].descriptorCount = 1;
                fw[i].descriptorType = (i == 3u) ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            }
            fw[0].pImageInfo = &initPrev;
            fw[1].pImageInfo = &sImg;
            fw[2].pImageInfo = &fImg;
            fw[3].pBufferInfo = &fUbo;
            fw[4].pImageInfo = &initPrevNh;
            vkUpdateDescriptorSets(s_vk.device, 5, fw, 0, nullptr);

            VkWriteDescriptorSet iw[3]{};
            iw[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, fx.fogIntSets[f], 0, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &initPrev, nullptr, nullptr};
            iw[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, fx.fogIntSets[f], 1, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &fUbo, nullptr};
            iw[2] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, fx.fogIntSets[f], 2, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &initPrevNh, nullptr, nullptr};
            vkUpdateDescriptorSets(s_vk.device, 3, iw, 0, nullptr);
        }
        const VkFormat fogFmts[2] = {VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R16G16B16A16_SFLOAT};
        if (!enhLoadPipeline("fog_light.frag.spv", fx.fogLightPipeLayout, VK_FORMAT_UNDEFINED, fx.fogLightPipeline, fogFmts, 2u) ||
            !enhLoadPipeline("fog_integrate.frag.spv", fx.fogIntPipeLayout, VK_FORMAT_UNDEFINED, fx.fogIntPipeline, fogFmts, 2u))
            return false;
    }

    return enhLoadPipeline(ms ? "fx_effects_ms.frag.spv" : "fx_effects.frag.spv", fx.pipeLayout,
                           VK_FORMAT_UNDEFINED, fx.pipeline);
}

// Created on first use, so effects that cannot be built never disable the plain composite.
bool enhEnsureEffects()
{
    if (s_enh.fx.ready)
        return true;
    if (s_enh.fx.failed)
        return false;
    if (enhCreateEffects())
    {
        s_enh.fx.ready = true;
        return true;
    }
    enhDestroyEffects(); // nothing of it has been submitted
    s_enh.fx.failed = true;
    ps2xSafeLog("[enh] effect resource creation failed\n");
    return false;
}

// Blits the colour copy down the chain. The copy starts and ends in SHADER_READ_ONLY.
void enhBuildChain()
{
    EnhFx &fx = s_enh.fx;
    // Source stage FRAGMENT chains with the barrier that made the copy readable.
    imageBarrier(s_vk.cmd, s_enh.copyImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT,
                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);

    VkImage src = s_enh.copyImage;
    int32_t srcW = static_cast<int32_t>(s_vk.targetW);
    int32_t srcH = static_cast<int32_t>(s_vk.targetH);
    for (uint32_t i = 0; i < kEnhLevels; ++i)
    {
        // Earlier frames may still be sampling this level.
        imageBarrier(s_vk.cmd, fx.level[i], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);

        const int32_t dstW = static_cast<int32_t>(fx.levelW[i]);
        const int32_t dstH = static_cast<int32_t>(fx.levelH[i]);
        VkImageBlit blit{};
        blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        blit.srcOffsets[1] = {srcW, srcH, 1};
        blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        blit.dstOffsets[1] = {dstW, dstH, 1};
        vkCmdBlitImage(s_vk.cmd, src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       fx.level[i], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);

        imageBarrier(s_vk.cmd, fx.level[i], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        src = fx.level[i];
        srcW = dstW;
        srcH = dstH;
    }

    for (uint32_t i = 0; i <= kEnhLevels; ++i)
    {
        imageBarrier(s_vk.cmd, i == 0 ? s_enh.copyImage : fx.level[i - 1], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
}

// Written in the command stream, so a second apply in the same frame keeps its own values.
void enhUploadUniforms(const EnhFxUniforms &u)
{
    enhMemoryBarrier(VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    vkCmdUpdateBuffer(s_vk.cmd, s_enh.fx.ubos[s_vk.curFrame].buffer, 0, sizeof(u), &u);
    enhMemoryBarrier(VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_UNIFORM_READ_BIT);
}

// FIX-SCN22: temporal accumulation pass for scenery sun shadow before composite.
VkImageView enhRunShadowHist(const EnhFxUniforms &u, const std::string &stage,
                             const VkDescriptorImageInfo &sunImg, const VkDescriptorImageInfo &farImg)
{
    EnhFx &fx = s_enh.fx;
    const uint32_t writeIdx = fx.shistWriteIdx;
    const uint32_t readIdx = 1u - writeIdx;

    bool reset = !fx.shistValid || !fx.shistLayoutInit[readIdx] || fx.shistStage != stage;
    if (!reset)
    {
        const float sunDot = u.sunDir[0] * fx.shistPrevSunDir[0] +
                             u.sunDir[1] * fx.shistPrevSunDir[1] +
                             u.sunDir[2] * fx.shistPrevSunDir[2];
        const float dx = u.camPos[0] - fx.shistPrevCamPos[0];
        const float dy = u.camPos[1] - fx.shistPrevCamPos[1];
        const float dz = u.camPos[2] - fx.shistPrevCamPos[2];
        if (sunDot < 0.999f || (dx * dx + dy * dy + dz * dz) > 150.0f * 150.0f)
            reset = true;
    }

    if (reset)
        fx.shistResets++;
    fx.shistFrames++;

    const auto now = std::chrono::steady_clock::now();
    if (!fx.shistHasLog || std::chrono::duration_cast<std::chrono::seconds>(now - fx.shistLastLog).count() >= 1)
    {
        fx.shistHasLog = true;
        fx.shistLastLog = now;
        ps2xSafeLog("[shist] frames=%u reset=%u\n", fx.shistFrames, fx.shistResets);
    }

    if (!fx.shistLayoutInit[readIdx])
    {
        imageBarrier(s_vk.cmd, fx.shistImg[readIdx], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        fx.shistLayoutInit[readIdx] = true;
    }

    const VkImageLayout writeOld = fx.shistLayoutInit[writeIdx] ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
                                                                : VK_IMAGE_LAYOUT_UNDEFINED;
    imageBarrier(s_vk.cmd, fx.shistImg[writeIdx], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 writeOld, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    fx.shistLayoutInit[writeIdx] = true;

    const VkPipelineStageFlags2 depthStages = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                                              VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    imageBarrier(s_vk.cmd, s_vk.depthImage, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                 depthStages, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 s_vk.depthLayout, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
    s_vk.depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;

    EnhShistUniforms su{};
    std::memcpy(su.worldFromNdc, u.worldFromNdc, sizeof(su.worldFromNdc));
    std::memcpy(su.prevClipFromWorld, reset ? u.clipFromWorld : fx.shistPrevClipFromWorld, sizeof(su.prevClipFromWorld));
    std::memcpy(su.camRowW, u.camRowW, sizeof(su.camRowW));
    std::memcpy(su.camPos, u.camPos, sizeof(su.camPos));
    std::memcpy(su.viewport, u.viewport, sizeof(su.viewport));
    std::memcpy(su.target, u.target, sizeof(su.target));
    std::memcpy(su.sunDir, u.sunDir, sizeof(su.sunDir));
    std::memcpy(su.shadow, u.shadow, sizeof(su.shadow));
    std::memcpy(su.sunFromWorld, u.sunFromWorld, sizeof(su.sunFromWorld));
    std::memcpy(su.scenery, u.scenery, sizeof(su.scenery));
    std::memcpy(su.farFromWorld, u.farFromWorld, sizeof(su.farFromWorld));
    std::memcpy(su.farScenery, u.farScenery, sizeof(su.farScenery));
    su.extra[0] = u.enhExtra[0];
    su.extra[1] = reset ? 0.0f : 1.0f;
    su.extra[2] = 0.12f;
    su.extra[3] = static_cast<float>(fx.shistFrameIdx & 7u);
    BufferCopy &ubo = fx.shistUbos[s_vk.curFrame];
    if (ubo.mapped)
        std::memcpy(ubo.mapped, &su, sizeof(su));

    const VkSampler nearest = getOrCreateSampler(SamplerKey{rdgfx::TextureFilter::Nearest, rdgfx::TextureFilter::Nearest,
                                                            rdgfx::TextureWrap::Clamp, rdgfx::TextureWrap::Clamp});
    const VkDescriptorImageInfo prevImg{nearest, fx.shistView[readIdx], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet sw[3]{};
    for (int i = 0; i < 3; ++i)
    {
        sw[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        sw[i].dstSet = fx.shistSets[s_vk.curFrame];
        sw[i].dstBinding = static_cast<uint32_t>(i + 1);
        sw[i].descriptorCount = 1;
        sw[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    }
    sw[0].pImageInfo = &prevImg;
    sw[1].pImageInfo = &sunImg;
    sw[2].pImageInfo = &farImg;
    vkUpdateDescriptorSets(s_vk.device, 3, sw, 0, nullptr);

    VkRenderingAttachmentInfo att{};
    att.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    att.imageView = fx.shistView[writeIdx];
    att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    att.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo ri{};
    ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    ri.renderArea = {{0, 0}, {s_vk.targetW, s_vk.targetH}};
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &att;

    vkCmdBeginRendering(s_vk.cmd, &ri);
    vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, fx.shistPipeline);
    enhSetFullViewport();
    vkCmdBindDescriptorSets(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, fx.shistPipeLayout, 0, 1,
                            &fx.shistSets[s_vk.curFrame], 0, nullptr);
    vkCmdDraw(s_vk.cmd, 3, 1, 0, 0);
    vkCmdEndRendering(s_vk.cmd);

    imageBarrier(s_vk.cmd, fx.shistImg[writeIdx], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

    std::memcpy(fx.shistPrevClipFromWorld, u.clipFromWorld, sizeof(fx.shistPrevClipFromWorld));
    for (int i = 0; i < 3; ++i)
    {
        fx.shistPrevCamPos[i] = u.camPos[i];
        fx.shistPrevSunDir[i] = u.sunDir[i];
    }
    fx.shistStage = stage;
    fx.shistValid = true;
    fx.shistWriteIdx = readIdx;
    fx.shistFrameIdx++;
    return fx.shistView[writeIdx];
}

// FEAT-VOLFOG FEAT-VOLFOG2: froxel light/density + slice integration passes (1280x720 RGBA16F)
void enhRunVolFog(const EnhFxUniforms &u, const RdEnhanceSettings &s, const RdLampSnapshot &lampSnap,
                  const std::string &stage, const VkDescriptorImageInfo &sunImg, const VkDescriptorImageInfo &farImg,
                  VkImageView &outVolView, VkImageView &outLightEndView, VkImageView &outVolNonHazeView)
{
    EnhFx &fx = s_enh.fx;
    const uint32_t writeIdx = fx.fogWriteIdx;
    const uint32_t readIdx = 1u - writeIdx;

    const auto nowT = std::chrono::steady_clock::now();
    double dt = fx.fogHasPrevTime ? std::chrono::duration<double>(nowT - fx.fogPrevTime).count() : 0.0;
    fx.fogPrevTime = nowT;
    fx.fogHasPrevTime = true;
    dt = std::clamp(dt, 0.0, 0.1);
    const double wAng = static_cast<double>(s.wind.angle) * (3.14159265358979323846 / 180.0);
    const double lSpd = static_cast<double>(std::max(s.fogv.layer.speed, 0.0f));
    fx.fogWindOffX = std::fmod(fx.fogWindOffX + std::cos(wAng) * lSpd * dt, 100000.0);
    fx.fogWindOffZ = std::fmod(fx.fogWindOffZ + std::sin(wAng) * lSpd * dt, 100000.0);

    const double mAng2 = static_cast<double>(s.mist.angle) * (3.14159265358979323846 / 180.0) + 1.1; // FEAT-VOLFOG2
    const double mSpd2 = static_cast<double>(s.mist.speed) * 0.45;
    fx.fogMist2OffX = std::fmod(fx.fogMist2OffX + std::cos(mAng2) * mSpd2 * dt, 614400.0);
    fx.fogMist2OffY = std::fmod(fx.fogMist2OffY + 0.15 * static_cast<double>(s.mist.speed) * dt, 614400.0);
    fx.fogMist2OffZ = std::fmod(fx.fogMist2OffZ + std::sin(mAng2) * mSpd2 * dt, 614400.0);

    bool reset = !fx.fogValid || !fx.fogLightInit[readIdx] || !fx.fogLightNonHazeInit[readIdx] || fx.fogStage != stage;
    if (!reset)
    {
        const float dx = u.camPos[0] - fx.fogPrevCamPos[0];
        const float dy = u.camPos[1] - fx.fogPrevCamPos[1];
        const float dz = u.camPos[2] - fx.fogPrevCamPos[2];
        if ((dx * dx + dy * dy + dz * dz) > 150.0f * 150.0f)
            reset = true;
    }

    if (!fx.fogLightInit[readIdx])
    {
        imageBarrier(s_vk.cmd, fx.fogLightImg[readIdx], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        fx.fogLightInit[readIdx] = true;
    }
    if (!fx.fogLightNonHazeInit[readIdx])
    {
        imageBarrier(s_vk.cmd, fx.fogLightNonHazeImg[readIdx], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        fx.fogLightNonHazeInit[readIdx] = true;
    }

    const VkImageLayout writeOld = fx.fogLightInit[writeIdx] ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
                                                               : VK_IMAGE_LAYOUT_UNDEFINED;
    imageBarrier(s_vk.cmd, fx.fogLightImg[writeIdx], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 writeOld, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    fx.fogLightInit[writeIdx] = true;

    const VkImageLayout writeNhOld = fx.fogLightNonHazeInit[writeIdx] ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
                                                                      : VK_IMAGE_LAYOUT_UNDEFINED;
    imageBarrier(s_vk.cmd, fx.fogLightNonHazeImg[writeIdx], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 writeNhOld, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    fx.fogLightNonHazeInit[writeIdx] = true;

    const float zFar = std::max(s.fogv.range, 10.0f);
    EnhVolFogUniforms vu{};
    std::memcpy(vu.worldFromNdc, u.worldFromNdc, sizeof(vu.worldFromNdc));
    std::memcpy(vu.prevClipFromWorld, reset ? u.clipFromWorld : fx.fogPrevClipFromWorld, sizeof(vu.prevClipFromWorld));
    std::memcpy(vu.sunFromWorld, u.sunFromWorld, sizeof(vu.sunFromWorld));
    std::memcpy(vu.farFromWorld, u.farFromWorld, sizeof(vu.farFromWorld));
    vu.camPos[0] = u.camPos[0]; vu.camPos[1] = u.camPos[1]; vu.camPos[2] = u.camPos[2];
    vu.camPos[3] = zFar;
    vu.prevCamPos[0] = fx.fogPrevCamPos[0]; vu.prevCamPos[1] = fx.fogPrevCamPos[1]; vu.prevCamPos[2] = fx.fogPrevCamPos[2];
    vu.prevCamPos[3] = reset ? 0.0f : 1.0f;
    std::memcpy(vu.viewport, u.viewport, sizeof(vu.viewport));
    std::memcpy(vu.sunDir, u.sunDir, sizeof(vu.sunDir));
    std::memcpy(vu.scenery, u.scenery, sizeof(vu.scenery));
    std::memcpy(vu.farScenery, u.farScenery, sizeof(vu.farScenery));
    vu.fogvParam0[0] = std::max(s.fogv.density, 0.0f);
    vu.fogvParam0[1] = std::max(s.fogv.start, 0.0f);
    vu.fogvParam0[2] = s.fogv.base;
    vu.fogvParam0[3] = std::max(s.fogv.falloff, 1.0f);
    vu.fogvColor[0] = s.fogv.color[0]; vu.fogvColor[1] = s.fogv.color[1]; vu.fogvColor[2] = s.fogv.color[2];
    vu.fogvColor[3] = std::clamp(s.fogv.sunFocus, 0.0f, 0.9f);
    vu.fogvSunCol[0] = s.fogv.sunColor[0]; vu.fogvSunCol[1] = s.fogv.sunColor[1]; vu.fogvSunCol[2] = s.fogv.sunColor[2];
    vu.fogvSunCol[3] = std::max(s.fogv.sunAmount, 0.0f);
    vu.layer0[0] = s.fogv.layer.on ? 1.0f : 0.0f;
    vu.layer0[1] = s.fogv.layer.top;
    vu.layer0[2] = std::max(s.fogv.layer.soft, 1.0f);
    vu.layer0[3] = std::max(s.fogv.layer.density, 0.0f);
    vu.layer1[0] = std::max(s.fogv.layer.billow, 0.0f);
    vu.layer1[1] = std::max(s.fogv.layer.size, 1.0f);
    vu.layer1[2] = static_cast<float>(fx.fogWindOffX);
    vu.layer1[3] = static_cast<float>(fx.fogWindOffZ);
    vu.extra[0] = static_cast<float>(fx.fogFrameIdx & 63u);
    vu.extra[1] = 0.9f;
    vu.extra[2] = std::clamp(s.fogv.lampAmount, 0.0f, 3.0f); // FEAT-VOLFOG3
    { // FEAT-VOLFOG3: world width of one froxel cell per unit distance
        auto unprojDir = [&](float nx, float ny, float outDir[3]) -> bool {
            double h[4]{};
            for (int r = 0; r < 4; ++r)
                h[r] = static_cast<double>(u.worldFromNdc[0 * 4 + r]) * nx +
                       static_cast<double>(u.worldFromNdc[1 * 4 + r]) * ny +
                       static_cast<double>(u.worldFromNdc[2 * 4 + r]) * 0.5 +
                       static_cast<double>(u.worldFromNdc[3 * 4 + r]);
            if (!(std::fabs(h[3]) > 1e-12))
                return false;
            const double dx = h[0] / h[3] - u.camPos[0];
            const double dy = h[1] / h[3] - u.camPos[1];
            const double dz = h[2] / h[3] - u.camPos[2];
            const double len = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (!(len > 1e-9))
                return false;
            outDir[0] = static_cast<float>(dx / len);
            outDir[1] = static_cast<float>(dy / len);
            outDir[2] = static_cast<float>(dz / len);
            return true;
        };
        float d0[3]{}, d1[3]{};
        float cw = 0.0125f;
        if (unprojDir(0.0f, 0.0f, d0) && unprojDir(2.0f / std::max(u.fogvRes[0], 1.0f), 0.0f, d1))
        {
            const float dx = d1[0] - d0[0], dy = d1[1] - d0[1], dz = d1[2] - d0[2];
            cw = std::max(std::sqrt(dx * dx + dy * dy + dz * dz), 1e-5f);
        }
        vu.extra[3] = cw;
        vu.fogvRes[0] = u.fogvRes[0]; // FEAT-T8
        vu.fogvRes[1] = u.fogvRes[1];
        vu.fogvRes[2] = u.fogvRes[2];
        vu.fogvRes[3] = 0.0f;
    }

    // FEAT-VOLFOG2 FEAT-VOLFOG3: extract 6 frustum planes for puff & lamp culling
    float planes[6][4]{};
    for (int i = 0; i < 4; ++i)
    {
        planes[0][i] = u.clipFromWorld[i * 4 + 3] + u.clipFromWorld[i * 4 + 0];
        planes[1][i] = u.clipFromWorld[i * 4 + 3] - u.clipFromWorld[i * 4 + 0];
        planes[2][i] = u.clipFromWorld[i * 4 + 3] + u.clipFromWorld[i * 4 + 1];
        planes[3][i] = u.clipFromWorld[i * 4 + 3] - u.clipFromWorld[i * 4 + 1];
        planes[4][i] = u.clipFromWorld[i * 4 + 3] + u.clipFromWorld[i * 4 + 2];
        planes[5][i] = u.clipFromWorld[i * 4 + 3] - u.clipFromWorld[i * 4 + 2];
    }
    for (int p = 0; p < 6; ++p)
    {
        const float l = std::sqrt(planes[p][0] * planes[p][0] + planes[p][1] * planes[p][1] + planes[p][2] * planes[p][2]);
        if (l > 1e-8f)
            for (int i = 0; i < 4; ++i) planes[p][i] /= l;
    }

    // FEAT-VOLFOG2: frustum-culled painted volumes
    uint32_t culledPuffs = 0u;
    if (s.mist.on && !lampSnap.puffs.empty())
    {
        for (const RdPuff &pf : lampSnap.puffs)
        {
            if (culledPuffs >= kRdMaxPuffs)
                break;
            const float rad = std::max(pf.radius, 1.0f);
            const float hgt = std::max(pf.height, 1.0f);
            const float boundR = std::max(rad, hgt);
            const float dx = pf.pos[0] - u.camPos[0];
            const float dy = pf.pos[1] - u.camPos[1];
            const float dz = pf.pos[2] - u.camPos[2];
            if (std::sqrt(dx * dx + dy * dy + dz * dz) - boundR > zFar)
                continue;
            bool vis = true;
            for (int p = 0; p < 6; ++p)
            {
                if (planes[p][0] * pf.pos[0] + planes[p][1] * pf.pos[1] + planes[p][2] * pf.pos[2] + planes[p][3] < -boundR)
                {
                    vis = false;
                    break;
                }
            }
            if (!vis)
                continue;
            vu.mistPosR[culledPuffs][0] = pf.pos[0];
            vu.mistPosR[culledPuffs][1] = pf.pos[1];
            vu.mistPosR[culledPuffs][2] = pf.pos[2];
            vu.mistPosR[culledPuffs][3] = rad;
            vu.mistColH[culledPuffs][0] = pf.color[0];
            vu.mistColH[culledPuffs][1] = pf.color[1];
            vu.mistColH[culledPuffs][2] = pf.color[2];
            vu.mistColH[culledPuffs][3] = hgt;
            vu.mistDens[culledPuffs >> 2][culledPuffs & 3u] = std::clamp(pf.density, 0.0f, 1.0f);
            culledPuffs++;
        }
    }
    vu.mistInfo[0] = static_cast<float>(culledPuffs);
    vu.mistInfo[1] = u.mistInfo[1];
    vu.mistInfo[2] = u.mistInfo[2];
    std::memcpy(vu.mistDrift, u.mistDrift, sizeof(vu.mistDrift));
    vu.mistDrift2[0] = static_cast<float>(fx.fogMist2OffX);
    vu.mistDrift2[1] = static_cast<float>(fx.fogMist2OffY);
    vu.mistDrift2[2] = static_cast<float>(fx.fogMist2OffZ);

    // FEAT-VOLFOG3: frustum & range culled lamps, nearest first (max 32)
    const uint32_t nLampsAvail = std::min<uint32_t>(static_cast<uint32_t>(lampSnap.lamps.size()), kRdMaxLamps);
    struct FogLampCand { float distSq; uint32_t idx; };
    FogLampCand lampCands[kRdMaxLamps]{};
    uint32_t lampCandCount = 0u;
    for (uint32_t i = 0; i < nLampsAvail; ++i)
    {
        const float lx = u.lampPosRadius[i][0];
        const float ly = u.lampPosRadius[i][1];
        const float lz = u.lampPosRadius[i][2];
        const float lr = std::max(u.lampPosRadius[i][3], 1.0f);
        const float dx = lx - u.camPos[0];
        const float dy = ly - u.camPos[1];
        const float dz = lz - u.camPos[2];
        const float distSq = dx * dx + dy * dy + dz * dz;
        if (std::sqrt(distSq) - lr > zFar)
            continue;
        bool vis = true;
        for (int p = 0; p < 6; ++p)
        {
            if (planes[p][0] * lx + planes[p][1] * ly + planes[p][2] * lz + planes[p][3] < -lr)
            {
                vis = false;
                break;
            }
        }
        if (!vis)
            continue;
        lampCands[lampCandCount++] = FogLampCand{distSq, i};
    }
    std::sort(lampCands, lampCands + lampCandCount, [](const FogLampCand &a, const FogLampCand &b) {
        return a.distSq < b.distSq;
    });
    const uint32_t nFogLamps = std::min<uint32_t>(lampCandCount, kRdMaxLamps);
    vu.lampInfo[0] = static_cast<float>(nFogLamps);
    for (uint32_t i = 0; i < nFogLamps; ++i)
    {
        const uint32_t srcIdx = lampCands[i].idx;
        std::memcpy(vu.lampPosRadius[i], u.lampPosRadius[srcIdx], sizeof(vu.lampPosRadius[i]));
        std::memcpy(vu.lampColor[i], u.lampColor[srcIdx], sizeof(vu.lampColor[i]));
    }

    BufferCopy &ubo = fx.fogUbos[s_vk.curFrame];
    if (ubo.mapped)
        std::memcpy(ubo.mapped, &vu, sizeof(vu));

    const VkSampler nearest = getOrCreateSampler(SamplerKey{rdgfx::TextureFilter::Nearest, rdgfx::TextureFilter::Nearest,
                                                            rdgfx::TextureWrap::Clamp, rdgfx::TextureWrap::Clamp});
    const VkDescriptorImageInfo prevImg{nearest, fx.fogLightView[readIdx], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo prevNhImg{nearest, fx.fogLightNonHazeView[readIdx], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet fw[4]{};
    const uint32_t fBindings[4] = {0u, 1u, 2u, 4u};
    for (int i = 0; i < 4; ++i)
    {
        fw[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        fw[i].dstSet = fx.fogLightSets[s_vk.curFrame];
        fw[i].dstBinding = fBindings[i];
        fw[i].descriptorCount = 1;
        fw[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    }
    fw[0].pImageInfo = &prevImg;
    fw[1].pImageInfo = &sunImg;
    fw[2].pImageInfo = &farImg;
    fw[3].pImageInfo = &prevNhImg;
    vkUpdateDescriptorSets(s_vk.device, 4, fw, 0, nullptr);

    const uint32_t fogAtlasW = static_cast<uint32_t>(std::clamp(u.fogvRes[0], 32.0f, 320.0f)) * 8u; // FEAT-T8
    const uint32_t fogAtlasH = static_cast<uint32_t>(std::clamp(u.fogvRes[1], 18.0f, 180.0f)) * 8u;
    const VkViewport fogVp{0.0f, 0.0f, static_cast<float>(fogAtlasW), static_cast<float>(fogAtlasH), 0.0f, 1.0f};
    const VkRect2D fogSc{{0, 0}, {fogAtlasW, fogAtlasH}};

    VkRenderingAttachmentInfo atts[2]{};
    atts[0].sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    atts[0].imageView = fx.fogLightView[writeIdx];
    atts[0].imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    atts[0].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    atts[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    atts[1].sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    atts[1].imageView = fx.fogLightNonHazeView[writeIdx];
    atts[1].imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    atts[1].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    atts[1].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo ri{};
    ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    ri.renderArea = fogSc;
    ri.layerCount = 1;
    ri.colorAttachmentCount = 2;
    ri.pColorAttachments = atts;

    vkCmdBeginRendering(s_vk.cmd, &ri);
    vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, fx.fogLightPipeline);
    vkCmdSetViewport(s_vk.cmd, 0, 1, &fogVp);
    vkCmdSetScissor(s_vk.cmd, 0, 1, &fogSc);
    vkCmdBindDescriptorSets(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, fx.fogLightPipeLayout, 0, 1,
                            &fx.fogLightSets[s_vk.curFrame], 0, nullptr);
    vkCmdDraw(s_vk.cmd, 3, 1, 0, 0);
    vkCmdEndRendering(s_vk.cmd);

    imageBarrier(s_vk.cmd, fx.fogLightImg[writeIdx], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    imageBarrier(s_vk.cmd, fx.fogLightNonHazeImg[writeIdx], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

    // Pass 2: integrate slices 0..k
    const VkImageLayout volOld = fx.fogVolInit ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED;
    imageBarrier(s_vk.cmd, fx.fogVolImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 volOld, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    fx.fogVolInit = true;

    const VkImageLayout volNhOld = fx.fogVolNonHazeInit ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED;
    imageBarrier(s_vk.cmd, fx.fogVolNonHazeImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 volNhOld, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    fx.fogVolNonHazeInit = true;

    const VkDescriptorImageInfo curLightImg{nearest, fx.fogLightView[writeIdx], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo curLightNhImg{nearest, fx.fogLightNonHazeView[writeIdx], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet iw[2]{
        {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, fx.fogIntSets[s_vk.curFrame], 0, 0, 1,
         VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &curLightImg, nullptr, nullptr},
        {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, fx.fogIntSets[s_vk.curFrame], 2, 0, 1,
         VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &curLightNhImg, nullptr, nullptr}};
    vkUpdateDescriptorSets(s_vk.device, 2, iw, 0, nullptr);

    atts[0].imageView = fx.fogVolView;
    atts[1].imageView = fx.fogVolNonHazeView;
    vkCmdBeginRendering(s_vk.cmd, &ri);
    vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, fx.fogIntPipeline);
    vkCmdSetViewport(s_vk.cmd, 0, 1, &fogVp);
    vkCmdSetScissor(s_vk.cmd, 0, 1, &fogSc);
    vkCmdBindDescriptorSets(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, fx.fogIntPipeLayout, 0, 1,
                            &fx.fogIntSets[s_vk.curFrame], 0, nullptr);
    vkCmdDraw(s_vk.cmd, 3, 1, 0, 0);
    vkCmdEndRendering(s_vk.cmd);

    imageBarrier(s_vk.cmd, fx.fogVolImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    imageBarrier(s_vk.cmd, fx.fogVolNonHazeImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

    std::memcpy(fx.fogPrevClipFromWorld, u.clipFromWorld, sizeof(fx.fogPrevClipFromWorld));
    for (int i = 0; i < 3; ++i)
        fx.fogPrevCamPos[i] = u.camPos[i];
    fx.fogStage = stage;
    fx.fogValid = true;
    fx.fogWriteIdx = readIdx;
    fx.fogFrameIdx++;
    outVolView = fx.fogVolView;
    outLightEndView = fx.fogLightView[writeIdx];
    outVolNonHazeView = fx.fogVolNonHazeView;
}

void enhRunBloom(const EnhFxUniforms &u) // FIX-ATMO2: 5-level bright+downsample+upsample bloom chain
{
    EnhFx &fx = s_enh.fx;
    const uint32_t baseSet = s_vk.curFrame * 9u;
    const float minU = u.viewport[0] * u.target[2];
    const float minV = u.viewport[1] * u.target[3];
    const float maxU = (u.viewport[0] + u.viewport[2]) * u.target[2];
    const float maxV = (u.viewport[1] + u.viewport[3]) * u.target[3];

    auto drawBloomPass = [&](VkPipeline pipe, VkImage dstImg, VkImageView dstView,
                             uint32_t srcW, uint32_t srcH, uint32_t dstW, uint32_t dstH,
                             VkDescriptorSet set, float mode, bool loadDst)
    {
        if (loadDst)
        {
            imageBarrier(s_vk.cmd, dstImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                         VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                         VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                         VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        }
        else
        {
            imageBarrier(s_vk.cmd, dstImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                         VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                         VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        }
        VkRenderingAttachmentInfo att{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        att.imageView = dstView;
        att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        att.loadOp = loadDst ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
        ri.renderArea = {{0, 0}, {dstW, dstH}};
        ri.layerCount = 1;
        ri.colorAttachmentCount = 1;
        ri.pColorAttachments = &att;

        const float sx = 1.0f / static_cast<float>(srcW);
        const float sy = 1.0f / static_cast<float>(srcH);
        EnhBloomPush pc{};
        pc.clampUv[0] = std::min(maxU, minU + 0.5f * sx);
        pc.clampUv[1] = std::min(maxV, minV + 0.5f * sy);
        pc.clampUv[2] = std::max(minU, maxU - 0.5f * sx);
        pc.clampUv[3] = std::max(minV, maxV - 0.5f * sy);
        pc.srcTexel[0] = sx;
        pc.srcTexel[1] = sy;
        pc.srcTexel[2] = 1.0f / static_cast<float>(dstW);
        pc.srcTexel[3] = 1.0f / static_cast<float>(dstH);
        pc.bloom[0] = mode;
        pc.bloom[1] = u.bloom[1];       // threshold
        pc.bloom[2] = u.fogSunParam[1]; // knee
        pc.bloom[3] = u.bloom[2];       // radius

        const VkViewport vp{0.0f, 0.0f, static_cast<float>(dstW), static_cast<float>(dstH), 0.0f, 1.0f};
        const VkRect2D sc{{0, 0}, {dstW, dstH}};
        vkCmdBeginRendering(s_vk.cmd, &ri);
        vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
        vkCmdSetViewport(s_vk.cmd, 0, 1, &vp);
        vkCmdSetScissor(s_vk.cmd, 0, 1, &sc);
        vkCmdBindDescriptorSets(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, fx.bloomPipeLayout, 0, 1, &set, 0, nullptr);
        vkCmdPushConstants(s_vk.cmd, fx.bloomPipeLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc), &pc);
        vkCmdDraw(s_vk.cmd, 3, 1, 0, 0);
        vkCmdEndRendering(s_vk.cmd);

        imageBarrier(s_vk.cmd, dstImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    };

    // Mode 0: bright pass (copyImage -> bloomImg[0])
    drawBloomPass(fx.bloomDownPipe, fx.bloomImg[0], fx.bloomView[0],
                  s_vk.targetW, s_vk.targetH, fx.bloomW[0], fx.bloomH[0],
                  fx.bloomSets[baseSet + 0u], 0.0f, false);
    // Mode 1: downsample (bloomImg[i] -> bloomImg[i+1])
    for (uint32_t i = 0; i + 1u < kBloomLevels; ++i)
    {
        drawBloomPass(fx.bloomDownPipe, fx.bloomImg[i + 1u], fx.bloomView[i + 1u],
                      fx.bloomW[i], fx.bloomH[i], fx.bloomW[i + 1u], fx.bloomH[i + 1u],
                      fx.bloomSets[baseSet + 1u + i], 1.0f, false);
    }
    // Mode 2: additive upsample (bloomImg[i+1] -> bloomImg[i])
    for (int i = static_cast<int>(kBloomLevels) - 2; i >= 0; --i)
    {
        const uint32_t ui = static_cast<uint32_t>(i);
        drawBloomPass(fx.bloomUpPipe, fx.bloomImg[ui], fx.bloomView[ui],
                      fx.bloomW[ui + 1u], fx.bloomH[ui + 1u], fx.bloomW[ui], fx.bloomH[ui],
                      fx.bloomSets[baseSet + 5u + ui], 2.0f, true);
    }
}

void enhRunClouds(const EnhFxUniforms &u, const RdEnhanceSettings &s, float fxTime) // FEAT-T9
{
    EnhFx &fx = s_enh.fx;
    EnhCloudUniforms cu{};
    std::memcpy(cu.worldFromNdc, u.worldFromNdc, sizeof(cu.worldFromNdc));
    cu.camPos[0] = u.camPos[0];
    cu.camPos[1] = u.camPos[1];
    cu.camPos[2] = u.camPos[2];
    cu.camPos[3] = fxTime;
    std::memcpy(cu.viewport, u.viewport, sizeof(cu.viewport));
    cu.target[0] = static_cast<float>(s_vk.targetW);
    cu.target[1] = static_cast<float>(s_vk.targetH);
    cu.target[2] = static_cast<float>(fx.cloudsW);
    cu.target[3] = static_cast<float>(fx.cloudsH);
    std::memcpy(cu.sunDir, u.sunDir, sizeof(cu.sunDir));
    cu.sunColor[0] = u.sunColor[0];
    cu.sunColor[1] = u.sunColor[1];
    cu.sunColor[2] = u.sunColor[2];
    cu.sunColor[3] = std::max(s.clouds.sunlight, 0.0f);
    cu.cloudParam0[0] = std::clamp(s.clouds.coverage, 0.0f, 1.0f);
    cu.cloudParam0[1] = std::max(s.clouds.density, 0.0f);
    cu.cloudParam0[2] = s.clouds.base;
    cu.cloudParam0[3] = std::max(s.clouds.thickness, 10.0f);
    cu.cloudParam1[0] = s.clouds.speed;
    cu.cloudParam1[1] = s.clouds.dir * (3.14159265358979323846f / 180.0f);
    cu.cloudParam1[2] = std::clamp(s.clouds.softness, 0.0f, 1.0f);
    cu.cloudTint[0] = s.clouds.tint[0];
    cu.cloudTint[1] = s.clouds.tint[1];
    cu.cloudTint[2] = s.clouds.tint[2];
    cu.cloudTint[3] = 1.0f;
    cu.skyAmbient[0] = u.fogColor[0] * 0.6f + u.sunColor[0] * 0.25f + 0.15f;
    cu.skyAmbient[1] = u.fogColor[1] * 0.6f + u.sunColor[1] * 0.25f + 0.18f;
    cu.skyAmbient[2] = u.fogColor[2] * 0.6f + u.sunColor[2] * 0.25f + 0.25f;
    cu.skyAmbient[3] = 1.0f;

    const BufferCopy &ubo = fx.cloudUbos[s_vk.curFrame];
    if (ubo.mapped)
        std::memcpy(ubo.mapped, &cu, sizeof(cu));

    imageBarrier(s_vk.cmd, fx.cloudsImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

    VkRenderingAttachmentInfo att{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    att.imageView = fx.cloudsView;
    att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    att.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea = {{0, 0}, {fx.cloudsW, fx.cloudsH}};
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &att;

    const VkViewport vp{0.0f, 0.0f, static_cast<float>(fx.cloudsW), static_cast<float>(fx.cloudsH), 0.0f, 1.0f};
    const VkRect2D sc{{0, 0}, {fx.cloudsW, fx.cloudsH}};
    vkCmdBeginRendering(s_vk.cmd, &ri);
    vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, fx.cloudsPipeline);
    vkCmdSetViewport(s_vk.cmd, 0, 1, &vp);
    vkCmdSetScissor(s_vk.cmd, 0, 1, &sc);
    vkCmdBindDescriptorSets(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, fx.cloudsPipeLayout, 0, 1,
                            &fx.cloudsSets[s_vk.curFrame], 0, nullptr);
    vkCmdDraw(s_vk.cmd, 3, 1, 0, 0);
    vkCmdEndRendering(s_vk.cmd);

    imageBarrier(s_vk.cmd, fx.cloudsImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

void enhRunGroundTrail(const RdEnhanceSettings &s, float &outOriginX, float &outOriginZ, uint32_t &outActiveIdx) // FEAT-T13
{
    EnhFx &fx = s_enh.fx;
    for (int i = 0; i < 2; ++i)
    {
        if (!fx.groundTrailInit[i] && fx.groundTrailImg[i] != VK_NULL_HANDLE)
        {
            imageBarrier(s_vk.cmd, fx.groundTrailImg[i], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                         VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                         VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            const VkClearColorValue zero{};
            const VkImageSubresourceRange sub{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            vkCmdClearColorImage(s_vk.cmd, fx.groundTrailImg[i], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &sub);
            imageBarrier(s_vk.cmd, fx.groundTrailImg[i], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                         VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            fx.groundTrailInit[i] = true;
        }
    }

    const auto nowTp = std::chrono::steady_clock::now();
    float dt = fx.hasPrevGroundChar ? std::chrono::duration<float>(nowTp - fx.prevGroundTp).count() : (1.0f / 60.0f);
    dt = std::clamp(dt, 1e-4f, 0.1f);
    fx.prevGroundTp = nowTp;

    RdGrassPusher pushers[64];
    const size_t np = ps2xSceneryGrassPushers(pushers, 64);
    int charIdx = -1;
    for (size_t pi = 0; pi < np; ++pi)
    {
        if (pushers[pi].isPlayer) { charIdx = static_cast<int>(pi); break; }
    }
    if (charIdx < 0 && np > 0u) charIdx = 0;

    float cx = 0.0f, cy = 0.0f, cz = 0.0f, speed = 0.0f;
    bool active = (charIdx >= 0);
    if (active)
    {
        cx = pushers[charIdx].x;
        cy = pushers[charIdx].y;
        cz = pushers[charIdx].z;
        if (fx.hasPrevGroundChar)
        {
            const float dx = cx - fx.prevGroundCharX;
            const float dz = cz - fx.prevGroundCharZ;
            speed = std::sqrt(dx * dx + dz * dz) / dt;
        }
        fx.prevGroundCharX = cx;
        fx.prevGroundCharZ = cz;
        fx.hasPrevGroundChar = true;
    }

    constexpr float kWinWorld = 600.0f;
    constexpr float kTexelWorld = kWinWorld / static_cast<float>(EnhFx::kGroundTrailSize);
    float shiftX = 0.0f, shiftZ = 0.0f;
    if (active)
    {
        const float newOX = std::floor((cx - kWinWorld * 0.5f) / kTexelWorld) * kTexelWorld;
        const float newOZ = std::floor((cz - kWinWorld * 0.5f) / kTexelWorld) * kTexelWorld;
        if (!fx.hasGroundTrailOrigin)
        {
            fx.groundTrailOriginX = newOX;
            fx.groundTrailOriginZ = newOZ;
            fx.hasGroundTrailOrigin = true;
        }
        else
        {
            shiftX = std::round((newOX - fx.groundTrailOriginX) / kTexelWorld);
            shiftZ = std::round((newOZ - fx.groundTrailOriginZ) / kTexelWorld);
            fx.groundTrailOriginX = newOX;
            fx.groundTrailOriginZ = newOZ;
        }
    }

    const uint32_t rRead = 1u - fx.groundTrailWriteIdx;
    const uint32_t rWrite = fx.groundTrailWriteIdx;
    const VkSampler nearest = getOrCreateSampler(SamplerKey{rdgfx::TextureFilter::Nearest, rdgfx::TextureFilter::Nearest,
                                                            rdgfx::TextureWrap::Clamp, rdgfx::TextureWrap::Clamp});
    const VkDescriptorImageInfo prevImg{nearest, fx.groundTrailView[rRead], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, fx.groundTrailSets[s_vk.curFrame], 0, 0, 1,
                                 VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &prevImg, nullptr, nullptr};
    vkUpdateDescriptorSets(s_vk.device, 1, &w, 0, nullptr);

    imageBarrier(s_vk.cmd, fx.groundTrailImg[rWrite], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    VkRenderingAttachmentInfo att{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    att.imageView = fx.groundTrailView[rWrite];
    att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    att.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea = {{0, 0}, {EnhFx::kGroundTrailSize, EnhFx::kGroundTrailSize}};
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &att;
    const VkViewport vp{0.0f, 0.0f, static_cast<float>(EnhFx::kGroundTrailSize), static_cast<float>(EnhFx::kGroundTrailSize), 0.0f, 1.0f};
    const VkRect2D sc{{0, 0}, {EnhFx::kGroundTrailSize, EnhFx::kGroundTrailSize}};
    vkCmdBeginRendering(s_vk.cmd, &ri);
    vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, fx.groundTrailPipeline);
    vkCmdBindDescriptorSets(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, fx.groundTrailPipeLayout, 0, 1,
                            &fx.groundTrailSets[s_vk.curFrame], 0, nullptr);
    vkCmdSetViewport(s_vk.cmd, 0, 1, &vp);
    vkCmdSetScissor(s_vk.cmd, 0, 1, &sc);
    const float push[16] = {
        fx.groundTrailOriginX, fx.groundTrailOriginZ, shiftX, shiftZ,
        cx, cy, cz, active ? 1.0f : 0.0f,
        static_cast<float>(s.ground.type), std::max(s.ground.size, 0.1f), std::max(s.ground.recover, 0.0f), dt,
        speed, 0.0f, 0.0f, 0.0f};
    vkCmdPushConstants(s_vk.cmd, fx.groundTrailPipeLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), push);
    vkCmdDraw(s_vk.cmd, 3, 1, 0, 0);
    vkCmdEndRendering(s_vk.cmd);

    imageBarrier(s_vk.cmd, fx.groundTrailImg[rWrite], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

    outOriginX = fx.groundTrailOriginX;
    outOriginZ = fx.groundTrailOriginZ;
    outActiveIdx = rWrite;
    fx.groundTrailWriteIdx = 1u - fx.groundTrailWriteIdx;
}

namespace // FEAT-T14: 256x256 R8 paintable gloss mask + <zone>.gloss persistence
{
std::mutex s_glossMutex;
std::vector<uint8_t> s_glossCpu(EnhFx::kGlossSize * EnhFx::kGlossSize, 0u);
float s_glossMinX = -5000.0f;
float s_glossMinZ = -5000.0f;
float s_glossSpanX = 10000.0f;
float s_glossSpanZ = 10000.0f;
std::string s_glossStage;
bool s_glossDirtyGpu = true;
bool s_glossUnsaved = false;
RdGlossBrush s_glossBrush{};

std::filesystem::path enhGlossPathForStage(const std::string &stage)
{
    const char *envDir = std::getenv("PS2X_ENHANCE_DIR");
    std::filesystem::path dir = (envDir && envDir[0]) ? std::filesystem::path(envDir) : std::filesystem::path("enhance");
    return dir / (stage + ".gloss");
}

void enhComputeGlossBoundsLocked()
{
    uint64_t scnGen = 0;
    const std::shared_ptr<const RdScenery> scn = ps2xSceneryCurrent(scnGen);
    if (!scn || scn->pieces.empty())
    {
        s_glossMinX = -5000.0f;
        s_glossMinZ = -5000.0f;
        s_glossSpanX = 10000.0f;
        s_glossSpanZ = 10000.0f;
        return;
    }
    float minX = 1e30f, maxX = -1e30f, minZ = 1e30f, maxZ = -1e30f;
    bool any = false;
    for (const RdSceneryPiece &pc : scn->pieces)
    {
        const size_t nv = pc.positions.size() / 3u;
        for (size_t i = 0; i < nv; ++i)
        {
            const float x = pc.positions[i * 3u + 0u];
            const float z = pc.positions[i * 3u + 2u];
            if (!std::isfinite(x) || !std::isfinite(z)) continue;
            if (x < minX) minX = x;
            if (x > maxX) maxX = x;
            if (z < minZ) minZ = z;
            if (z > maxZ) maxZ = z;
            any = true;
        }
    }
    if (any)
    {
        s_glossMinX = minX - 20.0f;
        s_glossMinZ = minZ - 20.0f;
        s_glossSpanX = std::max(maxX - minX + 40.0f, 100.0f);
        s_glossSpanZ = std::max(maxZ - minZ + 40.0f, 100.0f);
    }
}

void enhEnsureGlossStage(const std::string &stage)
{
    std::lock_guard<std::mutex> lock(s_glossMutex);
    if (stage == s_glossStage)
        return;
    s_glossStage = stage;
    enhComputeGlossBoundsLocked();
    if (ps2xReadyLogEnabled()) // PROBE-T100
    {
        static uint64_t s_readyGlossSeq = 0;
        const uint64_t rseq = ps2xReadyStageSeq();
        if (rseq != 0 && rseq != s_readyGlossSeq)
        {
            s_readyGlossSeq = rseq;
            ps2xReadyLog(stage.c_str(), "ready", "item=gloss_stage");
        }
    }
    std::fill(s_glossCpu.begin(), s_glossCpu.end(), uint8_t{0});
    s_glossUnsaved = false;
    if (!stage.empty())
    {
        const std::filesystem::path p = enhGlossPathForStage(stage);
        std::ifstream f(p, std::ios::binary);
        if (f.is_open())
        {
            f.read(reinterpret_cast<char *>(s_glossCpu.data()), static_cast<std::streamsize>(s_glossCpu.size()));
        }
    }
    s_glossDirtyGpu = true;
}

void enhPaintGlossDisk(float wx, float wz, float radius, float strength, bool erase)
{
    std::lock_guard<std::mutex> lock(s_glossMutex);
    if (s_glossSpanX <= 1.0f || s_glossSpanZ <= 1.0f) return;
    constexpr uint32_t N = EnhFx::kGlossSize;
    const float r = std::max(radius, 5.0f);
    const float cx = (wx - s_glossMinX) / s_glossSpanX * static_cast<float>(N);
    const float cz = (wz - s_glossMinZ) / s_glossSpanZ * static_cast<float>(N);
    const float rx = r / s_glossSpanX * static_cast<float>(N);
    const float rz = r / s_glossSpanZ * static_cast<float>(N);
    const int x0 = std::max(0, static_cast<int>(std::floor(cx - rx - 1.0f)));
    const int x1 = std::min(static_cast<int>(N) - 1, static_cast<int>(std::ceil(cx + rx + 1.0f)));
    const int z0 = std::max(0, static_cast<int>(std::floor(cz - rz - 1.0f)));
    const int z1 = std::min(static_cast<int>(N) - 1, static_cast<int>(std::ceil(cz + rz + 1.0f)));
    const float str = std::clamp(strength, 0.0f, 1.0f);
    for (int iz = z0; iz <= z1; ++iz)
    {
        const float pxZ = s_glossMinZ + (static_cast<float>(iz) + 0.5f) / static_cast<float>(N) * s_glossSpanZ;
        for (int ix = x0; ix <= x1; ++ix)
        {
            const float pxX = s_glossMinX + (static_cast<float>(ix) + 0.5f) / static_cast<float>(N) * s_glossSpanX;
            const float d = std::sqrt((pxX - wx) * (pxX - wx) + (pxZ - wz) * (pxZ - wz));
            if (d > r) continue;
            const float falloff = 1.0f - (d / r);
            const float w = falloff * falloff * str;
            const size_t idx = static_cast<size_t>(iz) * N + static_cast<size_t>(ix);
            const float cur = static_cast<float>(s_glossCpu[idx]) / 255.0f;
            const float target = erase ? 0.0f : 1.0f;
            const float next = cur + (target - cur) * w;
            s_glossCpu[idx] = static_cast<uint8_t>(std::clamp(std::lround(next * 255.0f), 0l, 255l));
        }
    }
    s_glossDirtyGpu = true;
    s_glossUnsaved = true;
}

void enhUploadGlossIfNeeded()
{
    EnhFx &fx = s_enh.fx;
    if (fx.glossImg == VK_NULL_HANDLE || !fx.glossStaging.mapped)
        return;
    bool need = false;
    {
        std::lock_guard<std::mutex> lock(s_glossMutex);
        if (!fx.glossInit || s_glossDirtyGpu)
        {
            std::memcpy(fx.glossStaging.mapped, s_glossCpu.data(), s_glossCpu.size());
            s_glossDirtyGpu = false;
            need = true;
        }
    }
    if (!need) return;
    imageBarrier(s_vk.cmd, fx.glossImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 fx.glossInit ? VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                 fx.glossInit ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkBufferImageCopy reg{};
    reg.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    reg.imageExtent = {EnhFx::kGlossSize, EnhFx::kGlossSize, 1};
    vkCmdCopyBufferToImage(s_vk.cmd, fx.glossStaging.buffer, fx.glossImg, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &reg);
    imageBarrier(s_vk.cmd, fx.glossImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    fx.glossInit = true;
}

VkImageView enhRunAddMask(bool active, bool useMsaa) // FEAT-T111: render 3D additive draws into mask for true darkness
{
    EnhFx &fx = s_enh.fx;
    const bool useResolve = useMsaa && (fx.addMaskResolveImg != VK_NULL_HANDLE) && (fx.addMaskResolveView != VK_NULL_HANDLE);
    const VkImage readImg = useResolve ? fx.addMaskResolveImg : fx.addMaskImg;
    const VkImageView readView = useResolve ? fx.addMaskResolveView : fx.addMaskView;
    if (readImg == VK_NULL_HANDLE || readView == VK_NULL_HANDLE)
        return VK_NULL_HANDLE;

    if (!active || s_vk.additiveDraws.empty())
    {
        if (active || !fx.addMaskInit)
        {
            const VkImageLayout oldLay = fx.addMaskInit ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED;
            imageBarrier(s_vk.cmd, readImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                         VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                         oldLay, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            const VkClearColorValue zero{};
            const VkImageSubresourceRange sub{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            vkCmdClearColorImage(s_vk.cmd, readImg, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &sub);
            imageBarrier(s_vk.cmd, readImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                         VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            fx.addMaskInit = true;
        }
        return readView;
    }

    const VkPipelineStageFlags2 depthStages = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                                              VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    if (s_vk.depthLayout != VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL)
    {
        imageBarrier(s_vk.cmd, s_vk.depthImage, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                     depthStages,
                     VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                     s_vk.depthLayout, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
        s_vk.depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    }

    const VkImageLayout msaaOld = (!useResolve && fx.addMaskInit) ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED;
    imageBarrier(s_vk.cmd, fx.addMaskImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 msaaOld, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    if (useResolve)
    {
        const VkImageLayout resOld = fx.addMaskInit ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED;
        imageBarrier(s_vk.cmd, fx.addMaskResolveImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                     VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                     resOld, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    }

    VkRenderingAttachmentInfo colAtt{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    colAtt.imageView = fx.addMaskView;
    colAtt.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colAtt.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    colAtt.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    colAtt.clearValue.color = {{0.0f, 0.0f, 0.0f, 0.0f}};
    if (useResolve)
    {
        colAtt.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
        colAtt.resolveImageView = fx.addMaskResolveView;
        colAtt.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }

    VkRenderingAttachmentInfo depAtt{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    depAtt.imageView = s_vk.depthView;
    depAtt.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    depAtt.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    depAtt.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea = {{0, 0}, {s_vk.targetW, s_vk.targetH}};
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &colAtt;
    ri.pDepthAttachment = &depAtt;

    vkCmdBeginRendering(s_vk.cmd, &ri);
    VkPipeline lastPipe = VK_NULL_HANDLE;
    VkDescriptorSet lastDs = VK_NULL_HANDLE;
    VkBuffer lastVb = VK_NULL_HANDLE;
    VkDeviceSize lastVbOff = 0;
    VkBuffer lastIb = VK_NULL_HANDLE;
    VkIndexType lastIdxType = VK_INDEX_TYPE_UINT16;
    for (const auto &d : s_vk.additiveDraws)
    {
        PipelineKey stKey{};
        stKey.blendEnable = true;
        stKey.srcRgb = d.srcRgb;
        stKey.dstRgb = rdgfx::BlendFactor::One;
        stKey.eqRgb = d.eqRgb;
        stKey.srcAlpha = rdgfx::BlendFactor::Zero;
        stKey.dstAlpha = rdgfx::BlendFactor::One;
        stKey.eqAlpha = rdgfx::BlendEq::Add;
        stKey.colorMask = 0x07u;
        stKey.depthTest = true;
        stKey.depthMask = false;
        stKey.depthFunc = d.depthFunc;
        stKey.cull = d.cull;
        stKey.samples = static_cast<uint8_t>(s_vk.msaaSamples);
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
        vkCmdPushConstants(s_vk.cmd, s_vk.pipelineLayout,
                           VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                           0, sizeof(PushConstants), &d.pc);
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
    vkCmdEndRendering(s_vk.cmd);

    imageBarrier(s_vk.cmd, readImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    fx.addMaskInit = true;
    invalidateCommandBufferState();
    return readView;
}
} // namespace

RdGlossBrush ps2xGlossBrushGet() { std::lock_guard<std::mutex> lock(s_glossMutex); return s_glossBrush; } // FEAT-T14
void ps2xGlossBrushSet(const RdGlossBrush &b) { std::lock_guard<std::mutex> lock(s_glossMutex); s_glossBrush = b; }
void ps2xGlossFill(uint8_t value) // FEAT-T14
{
    std::lock_guard<std::mutex> lock(s_glossMutex);
    std::fill(s_glossCpu.begin(), s_glossCpu.end(), value);
    s_glossDirtyGpu = true;
    s_glossUnsaved = true;
}
void ps2xGlossPresetWetShore() // FEAT-T14
{
    float bounds[4]{};
    uint32_t sSize = 0u;
    std::vector<float> distGrid;
    if (!waterCopyShoreGrid(bounds, sSize, distGrid) || sSize == 0u)
        return;
    std::lock_guard<std::mutex> lock(s_glossMutex);
    constexpr uint32_t N = EnhFx::kGlossSize;
    for (uint32_t iz = 0; iz < N; ++iz)
    {
        const float wz = s_glossMinZ + (static_cast<float>(iz) + 0.5f) / static_cast<float>(N) * s_glossSpanZ;
        const float sz = std::clamp((wz - bounds[1]) / std::max(bounds[3], 1.0f), 0.0f, 1.0f) * static_cast<float>(sSize - 1u);
        const uint32_t z0 = static_cast<uint32_t>(sz);
        for (uint32_t ix = 0; ix < N; ++ix)
        {
            const float wx = s_glossMinX + (static_cast<float>(ix) + 0.5f) / static_cast<float>(N) * s_glossSpanX;
            const float sx = std::clamp((wx - bounds[0]) / std::max(bounds[2], 1.0f), 0.0f, 1.0f) * static_cast<float>(sSize - 1u);
            const uint32_t x0 = static_cast<uint32_t>(sx);
            const float d = distGrid[static_cast<size_t>(z0) * sSize + x0];
            const float g = std::clamp(1.0f - d / 140.0f, 0.0f, 1.0f);
            s_glossCpu[static_cast<size_t>(iz) * N + ix] = static_cast<uint8_t>(std::lround(g * 255.0f));
        }
    }
    s_glossDirtyGpu = true;
    s_glossUnsaved = true;
}
bool ps2xGlossSave() // FEAT-T14
{
    std::lock_guard<std::mutex> lock(s_glossMutex);
    if (s_glossStage.empty()) return false;
    const std::filesystem::path p = enhGlossPathForStage(s_glossStage);
    std::error_code ec;
    std::filesystem::create_directories(p.parent_path(), ec);
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    if (!f.is_open()) return false;
    f.write(reinterpret_cast<const char *>(s_glossCpu.data()), static_cast<std::streamsize>(s_glossCpu.size()));
    if (!f.good()) return false;
    s_glossUnsaved = false;
    return true;
}
bool ps2xGlossUnsaved() { std::lock_guard<std::mutex> lock(s_glossMutex); return s_glossUnsaved; } // FEAT-T14

struct EnhTodEval // FEAT-T10 FEAT-T11
{
    bool active = false;
    float darkness = 0.0f;
    float twilight = 0.0f;
    float moonDir[3] = {0.0f, 1.0f, 0.0f};
    float moonlight = 0.22f;
};

namespace
{
std::atomic<float> s_todCycleHour{12.0f}; // FEAT-T11
std::atomic<bool> s_todCycleInit{false};
std::atomic<float> s_todRandHour{12.0f}; // FEAT-T11
std::atomic<float> s_todEffectiveHour{12.0f}; // FEAT-T11
std::mutex s_todClockMutex;
bool s_todHasClockTime = false;
std::chrono::steady_clock::time_point s_todClockLast{};
std::chrono::steady_clock::time_point s_todLastSave{};
std::atomic<int> s_weatherRandType{0}; // FEAT-T12
std::mutex s_weatherMutex;
bool s_lightningInit = false;
double s_lightningCooldown = 12.0;
float s_lightningFlash = 0.0f;
std::chrono::steady_clock::time_point s_lightningLastTp{};
} // namespace

void ps2xWeatherOnStageChanged(const char *stage) // FEAT-T12
{
    if (!stage || stage[0] == '\0')
        return;
    if (ps2xWeatherMode() == 2)
    {
        const uint64_t ticks = static_cast<uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
        uint32_t h = 2166136261u ^ static_cast<uint32_t>(ticks ^ (ticks >> 32));
        for (const char *p = stage; *p; ++p)
            h = (h ^ static_cast<uint8_t>(*p)) * 16777619u;
        h ^= h >> 15;
        h *= 0x85EBCA6Bu;
        h ^= h >> 13;
        s_weatherRandType.store(static_cast<int>(h % 5u), std::memory_order_relaxed);
    }
}

int ps2xWeatherEffectiveType(bool zoneAllow) // FEAT-T12
{
    if (!zoneAllow)
        return 0;
    const int mode = ps2xWeatherMode();
    if (mode == 0)
        return 0;
    if (mode == 2)
        return s_weatherRandType.load(std::memory_order_relaxed);
    return ps2xWeatherType();
}

float ps2xWeatherEffectiveIntensity(bool zoneAllow) // FEAT-T12
{
    if (!zoneAllow || ps2xWeatherMode() == 0)
        return 0.0f;
    return std::clamp(ps2xWeatherIntensity(), 0.0f, 1.0f);
}

struct EnhWeatherEval // FEAT-T12
{
    int type = 0;
    float rainAmt = 0.0f;
    float windAmt = 0.0f;
    float wetAmt = 0.0f;
    float lightningFlash = 0.0f;
};

void enhApplyWeatherLayer(RdEnhanceSettings &s, EnhWeatherEval &out) // FEAT-T12
{
    out = EnhWeatherEval{};
    const int wType = ps2xWeatherEffectiveType(s.weather.allow);
    const float w = ps2xWeatherEffectiveIntensity(s.weather.allow);
    out.type = wType;
    if (wType == 0 || w <= 0.001f)
        return;

    const bool isCloudy = (wType == 1 || wType == 2 || wType == 4);
    const bool isRain = (wType == 2 || wType == 4);
    const bool isWindy = (wType == 3 || wType == 4);
    const bool isStorm = (wType == 4);

    if (isCloudy)
    {
        const float sunMul = 1.0f - 0.50f * w;
        s.sunColor[0] *= sunMul;
        s.sunColor[1] *= sunMul;
        s.sunColor[2] *= sunMul;
        s.world.brightness *= (1.0f - 0.18f * w);
        const float grey[3] = {0.72f, 0.76f, 0.82f};
        for (int c = 0; c < 3; ++c)
        {
            s.world.tint[c] = s.world.tint[c] * (1.0f - 0.35f * w) + grey[c] * (0.35f * w);
            s.fog.color[c] = s.fog.color[c] * (1.0f - 0.45f * w) + grey[c] * (0.45f * w);
            s.fogv.color[c] = s.fogv.color[c] * (1.0f - 0.45f * w) + grey[c] * (0.45f * w);
        }
        s.clouds.coverage = std::clamp(s.clouds.coverage + 0.30f * w, 0.0f, 1.0f);
    }

    if (isRain)
    {
        out.rainAmt = w;
        out.wetAmt = w;
        if (s.fog.on)
            s.fog.strength = std::clamp(s.fog.strength + 0.18f * w, 0.0f, 1.0f);
        if (s.fogv.on)
            s.fogv.density += 0.0015f * w;
        s.shafts.strength *= (1.0f - 0.65f * w);
        s.rays.strength *= (1.0f - 0.65f * w);
    }

    if (isWindy)
    {
        out.windAmt = w;
        s.wind.strength *= (1.0f + 0.85f * w);
        s.wind.speed *= (1.0f + 0.75f * w);
    }

    if (isStorm)
    {
        std::lock_guard<std::mutex> lock(s_weatherMutex);
        const auto now = std::chrono::steady_clock::now();
        if (!s_lightningInit)
        {
            s_lightningInit = true;
            s_lightningLastTp = now;
            s_lightningCooldown = 10.0;
        }
        const double dt = std::clamp(std::chrono::duration<double>(now - s_lightningLastTp).count(), 0.0, 0.25);
        s_lightningLastTp = now;
        s_lightningCooldown -= dt;
        if (s_lightningCooldown <= 0.0)
        {
            s_lightningFlash = 0.85f * w;
            const uint64_t tTicks = static_cast<uint64_t>(now.time_since_epoch().count());
            s_lightningCooldown = 8.0 + static_cast<double>(tTicks % 12000u) * 0.001; // 8..20 s
        }
        s_lightningFlash = std::max(0.0f, s_lightningFlash - static_cast<float>(dt) * 4.5f);
        out.lightningFlash = s_lightningFlash;
        if (out.lightningFlash > 0.001f)
        {
            s.world.brightness += out.lightningFlash * 0.65f;
            s.sunColor[0] += out.lightningFlash * 0.75f;
            s.sunColor[1] += out.lightningFlash * 0.85f;
            s.sunColor[2] += out.lightningFlash * 1.00f;
        }
    }
    else
    {
        std::lock_guard<std::mutex> lock(s_weatherMutex);
        s_lightningFlash = 0.0f;
    }
}

void ps2xTodOnStageChanged(const char *stage) // FEAT-T11
{
    if (!stage || stage[0] == '\0')
        return;
    const int mode = ps2xTodMode();
    if (mode == 2)
    {
        const float dayWeight = std::clamp(ps2xTodRandDay(), 0.0f, 1.0f);
        static uint32_t s_rngState = 0x12345678u;
        const uint64_t ticks = static_cast<uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
        uint32_t hStage = 2166136261u;
        for (const char *p = stage; *p; ++p)
            hStage = (hStage ^ static_cast<uint8_t>(*p)) * 16777619u;
        s_rngState ^= static_cast<uint32_t>(ticks ^ (ticks >> 32)) ^ hStage;
        if (s_rngState == 0u) s_rngState = 0x9E3779B9u;
        auto nextU01 = [&]() -> float {
            s_rngState ^= s_rngState << 13;
            s_rngState ^= s_rngState >> 17;
            s_rngState ^= s_rngState << 5;
            return static_cast<float>(s_rngState & 0x00FFFFFFu) / 16777216.0f;
        };
        float picked = 12.0f;
        if (nextU01() < dayWeight)
        {
            picked = 6.0f + nextU01() * 12.0f;
        }
        else
        {
            picked = std::fmod(18.0f + nextU01() * 12.0f, 24.0f);
        }
        s_todRandHour.store(picked, std::memory_order_relaxed);
    }
    else if (mode == 3)
    {
        ps2xTodSaveConfig();
    }
}

float ps2xTodCurrentHour() // FEAT-T11
{
    return s_todEffectiveHour.load(std::memory_order_relaxed);
}

void ps2xTodSetCurrentHour(float hour) // FEAT-T11
{
    float h = std::fmod(hour, 24.0f);
    if (h < 0.0f) h += 24.0f;
    const int mode = ps2xTodMode();
    if (mode == 0)
    {
        RdEnhanceSettings s = ps2xEnhanceSettings();
        s.tod.hour = h;
        ps2xEnhanceSetSettings(s);
    }
    else if (mode == 1)
    {
        s_todCycleInit.store(true, std::memory_order_relaxed);
        s_todCycleHour.store(h, std::memory_order_relaxed);
    }
    else if (mode == 2)
    {
        s_todRandHour.store(h, std::memory_order_relaxed);
    }
    else if (mode == 3)
    {
        ps2xTodSetClockHour(h);
        ps2xTodSaveConfig();
    }
    s_todEffectiveHour.store(h, std::memory_order_relaxed);
}

void enhApplyTodLayer(RdEnhanceSettings &s, EnhTodEval &out) // FEAT-T10 FEAT-T11
{
    out = EnhTodEval{};
    if (!s.tod.on)
        return;

    const int mode = ps2xTodMode();
    const float cycleMin = std::max(ps2xTodCycleMin(), 0.1f);
    const float hoursPerSec = 24.0f / (cycleMin * 60.0f);
    {
        std::lock_guard<std::mutex> lock(s_todClockMutex);
        const auto now = std::chrono::steady_clock::now();
        if (!s_todHasClockTime)
        {
            s_todHasClockTime = true;
            s_todClockLast = now;
            s_todLastSave = now;
        }
        const double dt = std::clamp(std::chrono::duration<double>(now - s_todClockLast).count(), 0.0, 0.25);
        s_todClockLast = now;
        if (!s_todCycleInit.exchange(true, std::memory_order_relaxed))
        {
            s_todCycleHour.store(s.tod.hour, std::memory_order_relaxed);
        }
        if (mode == 1)
        {
            float ch = std::fmod(s_todCycleHour.load(std::memory_order_relaxed) + static_cast<float>(dt) * hoursPerSec, 24.0f);
            if (ch < 0.0f) ch += 24.0f;
            s_todCycleHour.store(ch, std::memory_order_relaxed);
        }
        else if (mode == 3)
        {
            float ch = std::fmod(ps2xTodClockHour() + static_cast<float>(dt) * hoursPerSec, 24.0f);
            if (ch < 0.0f) ch += 24.0f;
            ps2xTodSetClockHour(ch);
            if (std::chrono::duration<double>(now - s_todLastSave).count() >= 10.0)
            {
                s_todLastSave = now;
                ps2xTodSaveConfig();
            }
        }
    }

    float effHour = s.tod.hour;
    if (!s.tod.allow)
    {
        effHour = s.tod.fixedhour;
    }
    else if (mode == 1)
    {
        effHour = s_todCycleHour.load(std::memory_order_relaxed);
    }
    else if (mode == 2)
    {
        effHour = s_todRandHour.load(std::memory_order_relaxed);
    }
    else if (mode == 3)
    {
        effHour = ps2xTodClockHour();
    }

    constexpr float kPi = 3.14159265358979323846f;
    float h = std::fmod(effHour, 24.0f);
    if (h < 0.0f)
        h += 24.0f;
    s_todEffectiveHour.store(h, std::memory_order_relaxed);

    const float sunPhase = (h - 6.0f) / 12.0f * kPi;
    const float sinPhase = std::sin(sunPhase);
    const float elevSin = sinPhase * 0.92f;
    const float az = sunPhase + s.tod.northyaw * (kPi / 180.0f);
    const float elevCos = std::sqrt(std::max(1.0f - elevSin * elevSin, 0.0f));
    const float sx = elevCos * std::cos(az);
    const float sy = elevSin;
    const float sz = elevCos * std::sin(az);

    float mx = -sx;
    float my = std::max(-sy, 0.12f);
    float mz = -sz;
    const float mLen = std::sqrt(mx * mx + my * my + mz * mz);
    if (mLen > 1e-5f)
    {
        mx /= mLen;
        my /= mLen;
        mz /= mLen;
    }

    auto smoothstep = [](float e0, float e1, float x) -> float {
        const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    };
    const float daylight = smoothstep(-0.08f, 0.25f, sinPhase);
    const float darkness = 1.0f - daylight;
    const float horizonWarm = smoothstep(-0.15f, 0.12f, sinPhase) * (1.0f - smoothstep(0.12f, 0.72f, sinPhase));

    out.active = true;
    out.darkness = darkness;
    out.twilight = horizonWarm;
    out.moonDir[0] = mx;
    out.moonDir[1] = my;
    out.moonDir[2] = mz;
    out.moonlight = std::clamp(s.tod.moonlight, 0.0f, 1.0f);

    if (daylight > 0.05f)
    {
        float dsx = sx, dsy = std::max(sy, 0.05f), dsz = sz;
        const float dLen = std::sqrt(dsx * dsx + dsy * dsy + dsz * dsz);
        if (dLen > 1e-5f)
        {
            dsx /= dLen;
            dsy /= dLen;
            dsz /= dLen;
        }
        s.sunDir[0] = dsx;
        s.sunDir[1] = dsy;
        s.sunDir[2] = dsz;
    }
    else
    {
        s.sunDir[0] = mx;
        s.sunDir[1] = my;
        s.sunDir[2] = mz;
    }

    const float warmR = 1.00f * horizonWarm + 1.00f * (1.0f - horizonWarm);
    const float warmG = 0.52f * horizonWarm + 0.98f * (1.0f - horizonWarm);
    const float warmB = 0.22f * horizonWarm + 0.95f * (1.0f - horizonWarm);
    const float moonR = 0.45f * out.moonlight;
    const float moonG = 0.62f * out.moonlight;
    const float moonB = 0.95f * out.moonlight;
    s.sunColor[0] = warmR * daylight + moonR * darkness;
    s.sunColor[1] = warmG * daylight + moonG * darkness;
    s.sunColor[2] = warmB * daylight + moonB * darkness;
    s.fogv.sunColor[0] = s.sunColor[0];
    s.fogv.sunColor[1] = s.sunColor[1];
    s.fogv.sunColor[2] = s.sunColor[2];

    struct TodKey
    {
        float hour;
        float worldTint[3];
        float worldBright;
        float skyBright;
        float fogTint[3];
        float expMul;
        float satMul;
    };
    static constexpr TodKey kKeys[5] = {
        {0.0f, {0.42f, 0.52f, 0.82f}, 0.22f, 0.25f, {0.35f, 0.45f, 0.75f}, 0.82f, 0.80f},
        {6.0f, {1.05f, 0.82f, 0.72f}, 0.85f, 0.85f, {1.00f, 0.78f, 0.65f}, 0.95f, 1.05f},
        {12.0f, {1.00f, 1.00f, 1.00f}, 1.00f, 1.00f, {1.00f, 1.00f, 1.00f}, 1.00f, 1.00f},
        {18.0f, {1.08f, 0.72f, 0.56f}, 0.78f, 0.80f, {1.00f, 0.68f, 0.52f}, 0.92f, 1.08f},
        {24.0f, {0.42f, 0.52f, 0.82f}, 0.22f, 0.25f, {0.35f, 0.45f, 0.75f}, 0.82f, 0.80f}};

    int idx = 0;
    while (idx < 3 && h > kKeys[idx + 1].hour)
        ++idx;
    const TodKey &a = kKeys[idx];
    const TodKey &b = kKeys[idx + 1];
    const float span = std::max(b.hour - a.hour, 1e-4f);
    const float u = smoothstep(0.0f, 1.0f, (h - a.hour) / span);
    auto lerp = [&](float x, float y) { return x + (y - x) * u; };

    for (int c = 0; c < 3; ++c)
    {
        const float wt = lerp(a.worldTint[c], b.worldTint[c]);
        const float ft = lerp(a.fogTint[c], b.fogTint[c]);
        s.world.tint[c] *= wt;
        s.fog.color[c] *= ft;
        s.fogv.color[c] *= ft;
    }
    s.world.brightness *= (lerp(a.worldBright, b.worldBright) + 0.25f * out.moonlight * darkness);
    s.world.sky *= lerp(a.skyBright, b.skyBright);
    s.grade.exposure *= lerp(a.expMul, b.expMul);
    s.grade.saturation *= lerp(a.satMul, b.satMul);
}

// FEAT-T112 FEAT-T115: shared 3D draw geometry / unprojection helpers
inline float emitWrapGsCoord(float num, float vw, float prim)
{
    if (vw == 0.0f || !std::isfinite(prim))
    {
        if (num == 0.0f && vw == 0.0f)
        {
            prim = 0.0f;
        }
        else
        {
            uint32_t nu = 0u, wu = 0u;
            std::memcpy(&nu, &num, 4);
            std::memcpy(&wu, &vw, 4);
            const bool signXor = ((nu ^ wu) & 0x80000000u) != 0u;
            prim = signXor ? -3.4e38f : 3.4e38f;
        }
    }
    const float v16 = prim * 16.0f;
    if (v16 >= 2147483648.0f) return 4095.9375f;
    if (v16 <= -2147483648.0f) return 0.0f;
    return prim - 4096.0f * std::floor(prim / 4096.0f);
}

inline bool emitProjectVert(const uint8_t *vbBase, size_t vbSize, VkDeviceSize vbOff, uint32_t vIdx,
                            const PushConstants &pc, const VkViewport &vp,
                            float &outSx, float &outSy, float &outSz, float &outNdcX, float &outNdcY,
                            uint8_t *outRgba = nullptr)
{
    const size_t vByteOff = static_cast<size_t>(vbOff) + static_cast<size_t>(vIdx) * 32u;
    if (vByteOff + 20u > vbSize)
        return false;
    float pos[4]{};
    std::memcpy(pos, vbBase + vByteOff, 16u);
    if (outRgba)
        std::memcpy(outRgba, vbBase + vByteOff + 16u, 4u);
    float clipX = 0.0f, clipY = 0.0f, clipZ = 0.0f, clipW = pos[3];
    if (pc.uVpB[3] > 0.5f)
    {
        const float numX = pos[0] * pc.uVpA[0] + clipW * pc.uVpA[2];
        const float numY = pos[1] * pc.uVpA[1] + clipW * pc.uVpA[3];
        const float primX = numX / clipW;
        const float primY = numY / clipW;
        float px = numX - clipW * pc.uVpB[0] * (1.0f / 16.0f);
        float py = numY - clipW * pc.uVpB[1] * (1.0f / 16.0f);
        if (clipW == 0.0f || !std::isfinite(primX) || primX < 0.0f || primX >= 4096.0f ||
            !std::isfinite(primY) || primY < 0.0f || primY >= 4096.0f)
        {
            px = emitWrapGsCoord(numX, clipW, primX) * clipW - clipW * pc.uVpB[0] * (1.0f / 16.0f);
            py = emitWrapGsCoord(numY, clipW, primY) * clipW - clipW * pc.uVpB[1] * (1.0f / 16.0f);
        }
        const float nx = (2.0f * px / pc.uFbSize[0] - clipW) / pc.uVpB[2];
        const float ny = clipW - 2.0f * py / pc.uFbSize[1];
        clipX = nx * pc.uFlip[0];
        clipY = ny * (-pc.uFlip[1]);
        clipZ = pos[2] * pc.uFlip[2];
    }
    else
    {
        clipX = pos[0] * pc.uFlip[0];
        clipY = pos[1] * pc.uFlip[1];
        clipZ = pos[2] * pc.uFlip[2];
    }
    if (pc.uZBias != 0.0f)
        clipZ -= pc.uZBias * clipW;
    clipY = -clipY;
    clipZ = (clipZ + clipW) * 0.5f;
    if (!(clipW > 1e-6f) || !std::isfinite(clipX) || !std::isfinite(clipY) || !std::isfinite(clipZ))
        return false;
    outNdcX = clipX / clipW;
    outNdcY = clipY / clipW;
    const float ndcZ = clipZ / clipW;
    outSx = vp.x + (outNdcX * 0.5f + 0.5f) * vp.width;
    outSy = vp.y + (outNdcY * 0.5f + 0.5f) * vp.height;
    outSz = vp.minDepth + ndcZ * (vp.maxDepth - vp.minDepth);
    return std::isfinite(outSx) && std::isfinite(outSy) && std::isfinite(outSz);
}

inline bool emitUnprojectNdc(const double (&inv)[4][4], double ndcX, double ndcY, double ndcZ, float outW[3])
{
    double h[4]{};
    for (int r = 0; r < 4; ++r)
        h[r] = inv[r][0] * ndcX + inv[r][1] * ndcY + inv[r][2] * ndcZ + inv[r][3];
    if (!(std::fabs(h[3]) > 1e-12))
        return false;
    outW[0] = static_cast<float>(h[0] / h[3]);
    outW[1] = static_cast<float>(h[1] / h[3]);
    outW[2] = static_cast<float>(h[2] / h[3]);
    return std::isfinite(outW[0]) && std::isfinite(outW[1]) && std::isfinite(outW[2]);
}

inline bool emitGetDrawBuffers(const RdVkState::EmitDrawRecord &d,
                               const uint8_t *&vbBase, size_t &vbSize,
                               const uint8_t *&ibBase, size_t &ibSize)
{
    const GpuBuffer *vbo = s_vk.vbos.find(d.vboId);
    if (!vbo || s_vk.curFrame >= vbo->copies.size() || !vbo->copies[s_vk.curFrame].mapped)
        return false;
    vbBase = static_cast<const uint8_t *>(vbo->copies[s_vk.curFrame].mapped);
    vbSize = static_cast<size_t>(vbo->sizeBytes);
    ibBase = nullptr;
    ibSize = 0;
    if (d.indexed)
    {
        const GpuBuffer *ebo = s_vk.ebos.find(d.eboId);
        if (!ebo || s_vk.curFrame >= ebo->copies.size() || !ebo->copies[s_vk.curFrame].mapped)
            return false;
        ibBase = static_cast<const uint8_t *>(ebo->copies[s_vk.curFrame].mapped);
        ibSize = static_cast<size_t>(ebo->sizeBytes);
    }
    return true;
}

inline bool emitReadIndex(const RdVkState::EmitDrawRecord &d, const uint8_t *ibBase, size_t ibSize,
                          uint32_t i, uint32_t &outIdx)
{
    if (!d.indexed)
    {
        outIdx = d.first + i;
        return true;
    }
    if (d.idxType == VK_INDEX_TYPE_UINT32)
    {
        const size_t ioff = static_cast<size_t>(d.first + i) * 4u;
        if (ioff + 4u > ibSize) return false;
        std::memcpy(&outIdx, ibBase + ioff, 4u);
        return true;
    }
    const size_t ioff = static_cast<size_t>(d.first + i) * 2u;
    if (ioff + 2u > ibSize) return false;
    uint16_t idx16 = 0u;
    std::memcpy(&idx16, ibBase + ioff, 2u);
    outIdx = idx16;
    return true;
}

inline bool emitComputeDrawStats(const RdVkState::EmitDrawRecord &d, bool hasMat, const double (&inv)[4][4],
                                 float &outW, float &outH, float outCentroid[3], bool &outHasWorld,
                                 float *outFade = nullptr)
{
    const uint8_t *vbBase = nullptr, *ibBase = nullptr;
    size_t vbSize = 0, ibSize = 0;
    if (!emitGetDrawBuffers(d, vbBase, vbSize, ibBase, ibSize))
        return false;
    float minSx = 1e30f, minSy = 1e30f, maxSx = -1e30f, maxSy = -1e30f;
    double sumW[3] = {0.0, 0.0, 0.0};
    double sumAlpha = 0.0, sumMaxRgb = 0.0;
    uint32_t nScreen = 0u, nWorld = 0u;
    const uint32_t step = (d.count > 1200u) ? (d.count / 600u) : 1u;
    for (uint32_t i = 0u; i < d.count; i += step)
    {
        uint32_t vIdx = 0u;
        if (!emitReadIndex(d, ibBase, ibSize, i, vIdx))
            continue;
        float sx = 0.0f, sy = 0.0f, sz = 0.0f, nx = 0.0f, ny = 0.0f;
        uint8_t rgba[4]{128, 128, 128, 128};
        if (!emitProjectVert(vbBase, vbSize, d.vbOffset, vIdx, d.pc, d.vp, sx, sy, sz, nx, ny, outFade ? rgba : nullptr))
            continue;
        minSx = std::min(minSx, sx); maxSx = std::max(maxSx, sx);
        minSy = std::min(minSy, sy); maxSy = std::max(maxSy, sy);
        if (outFade)
        {
            sumAlpha += static_cast<double>(rgba[3]);
            sumMaxRgb += static_cast<double>(std::max({rgba[0], rgba[1], rgba[2]}));
        }
        ++nScreen;
        float wp[3]{};
        if (hasMat && emitUnprojectNdc(inv, nx, ny, sz, wp))
        {
            sumW[0] += wp[0]; sumW[1] += wp[1]; sumW[2] += wp[2];
            ++nWorld;
        }
    }
    if (nScreen == 0u)
        return false;
    outW = std::max(0.0f, maxSx - minSx);
    outH = std::max(0.0f, maxSy - minSy);
    if (outFade)
    {
        const double invS = 1.0 / static_cast<double>(nScreen);
        const float meanA = static_cast<float>(sumAlpha * invS);
        const float meanRgb = static_cast<float>(sumMaxRgb * invS);
        float f = std::clamp(meanA / 128.0f, 0.0f, 1.0f);
        if (meanRgb < 16.0f)
            f *= std::clamp(meanRgb / 16.0f, 0.0f, 1.0f);
        if (d.pc.uFixAlpha >= 0.0f)
            f = std::clamp(d.pc.uFixAlpha, 0.0f, 1.0f);
        *outFade = f;
    }
    if (nWorld > 0u)
    {
        const double invN = 1.0 / static_cast<double>(nWorld);
        outCentroid[0] = static_cast<float>(sumW[0] * invN);
        outCentroid[1] = static_cast<float>(sumW[1] * invN);
        outCentroid[2] = static_cast<float>(sumW[2] * invN);
        outHasWorld = true;
    }
    else
    {
        outCentroid[0] = outCentroid[1] = outCentroid[2] = 0.0f;
        outHasWorld = false;
    }
    return true;
}

// True: the effects were drawn. False: nothing was recorded, the caller draws the plain composite.
bool enhApplyEffects(const RdEnhanceFrame &frame, bool useMsaa, EnhFxGapOutcome *outGap = nullptr)
{
    static std::string s_loggedStage;
    const std::string stage = ps2xEnhanceStageName();
    RdEnhanceSettings settings = ps2xEnhanceSettings();
    EnhTodEval todEval{}; // FEAT-T10
    enhApplyTodLayer(settings, todEval);
    EnhWeatherEval weatherEval{}; // FEAT-T12
    enhApplyWeatherLayer(settings, weatherEval);
    const int debugView = ps2xEnhanceDebugView(); // FIX-SCN16
    RdLampSnapshot lampSnap = ps2xLampsSnapshot(); // FEAT-LAMP
    const bool freeCamOn = ps2xFreeCamActive(); // FEAT-LAMP FEAT-PICK
    if (!freeCamOn && lampSnap.highlightMist) // FEAT-AIDS: turning free cam off turns highlight off
    {
        ps2xMistSetHighlight(false);
        lampSnap.highlightMist = false;
    }
    if (!freeCamOn && ps2xShowOurSun()) // FEAT-OURSUN: turns off with free cam
    {
        ps2xSetShowOurSun(false);
    }
    if (!freeCamOn && lampSnap.beamDraft.active) // FEAT-BEAMDRAFT: leaving free cam cancels draft
    {
        ps2xBeamDraftCancel();
        lampSnap.beamDraft.active = false;
    }
    const int activeTool = ::ps2xToolGet(); // FEAT-T113
    const bool hasDraft = freeCamOn && lampSnap.beamDraft.active && (activeTool == 4); // FEAT-BEAMDRAFT FEAT-T113
    const bool hasBeams = (lampSnap.showBeams && !lampSnap.beams.empty()) || hasDraft; // FEAT-BEAM FEAT-BEAMDRAFT
    const bool hasMist = settings.mist.on && !lampSnap.puffs.empty(); // FEAT-MIST
    const bool hasEmitters = ps2xEmittersHasEnabled(); // FEAT-T115
    const bool hasLamps = !lampSnap.lamps.empty() || hasBeams || hasMist || freeCamOn || hasEmitters; // FEAT-LAMP FEAT-PICK FEAT-BEAM FEAT-MIST FEAT-T115
    const bool bounceWanted = settings.bounce.on || (debugView == 7); // FEAT-BOUNCE
    {
        float bSunDir[3] = {0.0f, 1.0f, 0.0f};
        const float sunLen = std::sqrt(settings.sunDir[0] * settings.sunDir[0] +
                                       settings.sunDir[1] * settings.sunDir[1] +
                                       settings.sunDir[2] * settings.sunDir[2]);
        if (sunLen > 1e-4f)
        {
            bSunDir[0] = settings.sunDir[0] / sunLen;
            bSunDir[1] = settings.sunDir[1] / sunLen;
            bSunDir[2] = settings.sunDir[2] / sunLen;
        }
        uint64_t bScnGen = 0;
        const std::shared_ptr<const RdScenery> bScn = ps2xSceneryCurrent(bScnGen);
        ps2xBounceUpdate(bounceWanted, stage, bScn, bSunDir, settings.sunColor);
    }
    if (stage.empty() || (!enhAnyEffect(settings) && !hasLamps && debugView != 6 && debugView != 7 && debugView != 8 && debugView != 12 && !settings.bounce.on && s_enh.fx.bounceFade <= 0.0f && !settings.relief.on && s_enh.fx.reliefFade <= 0.0f)) // FIX-SCN16 FEAT-LAMP FEAT-BOUNCE FEAT-BOUNCE2 FEAT-RELIEF FEAT-RELIEF2 FEAT-T14
    {
        s_loggedStage.clear();
        if (outGap) *outGap = kFxGapOther; // FIX-SCN17
        return false;
    }

    EnhFxUniforms u;
    if (!enhBuildFxUniforms(frame, settings, u))
    {
        if (outGap) // FIX-SCN17
        {
            double m[4][4], inv[4][4];
            const bool camOk = enhBuildMatrices(frame, m, inv) && (std::fabs(inv[3][2]) > 0.0) &&
                               std::isfinite(inv[0][2] / inv[3][2]) && std::isfinite(inv[1][2] / inv[3][2]) &&
                               std::isfinite(inv[2][2] / inv[3][2]);
            *outGap = camOk ? kFxGapOther : kFxGapNoCam;
        }
        return false;
    }
    auto raycastScenery = [](const std::shared_ptr<const RdScenery> &scn, const float ro[3], const float rd[3],
                            float &outT, float outN[3]) -> bool { // FEAT-PICK FEAT-BEAMDRAFT
        if (!scn)
            return false;
        float bestT = 1e30f;
        float bestN[3]{};
        for (const RdSceneryPiece &pc : scn->pieces)
        {
            const size_t nv = pc.positions.size() / 3u;
            for (size_t ii = 0; ii + 2u < pc.indices.size(); ii += 3u)
            {
                const uint32_t i0 = pc.indices[ii], i1 = pc.indices[ii + 1u], i2 = pc.indices[ii + 2u];
                if (i0 >= nv || i1 >= nv || i2 >= nv) continue;
                const float *v0 = &pc.positions[i0 * 3u];
                const float *v1 = &pc.positions[i1 * 3u];
                const float *v2 = &pc.positions[i2 * 3u];
                const float e1[3] = {v1[0] - v0[0], v1[1] - v0[1], v1[2] - v0[2]};
                const float e2[3] = {v2[0] - v0[0], v2[1] - v0[1], v2[2] - v0[2]};
                const float pvec[3] = {rd[1] * e2[2] - rd[2] * e2[1], rd[2] * e2[0] - rd[0] * e2[2], rd[0] * e2[1] - rd[1] * e2[0]};
                const float det = e1[0] * pvec[0] + e1[1] * pvec[1] + e1[2] * pvec[2];
                if (std::fabs(det) < 1e-7f) continue;
                const float invDet = 1.0f / det;
                const float tvec[3] = {ro[0] - v0[0], ro[1] - v0[1], ro[2] - v0[2]};
                const float bu = (tvec[0] * pvec[0] + tvec[1] * pvec[1] + tvec[2] * pvec[2]) * invDet;
                if (bu < 0.0f || bu > 1.0f) continue;
                const float qvec[3] = {tvec[1] * e1[2] - tvec[2] * e1[1], tvec[2] * e1[0] - tvec[0] * e1[2], tvec[0] * e1[1] - tvec[1] * e1[0]};
                const float bv = (rd[0] * qvec[0] + rd[1] * qvec[1] + rd[2] * qvec[2]) * invDet;
                if (bv < 0.0f || bu + bv > 1.0f) continue;
                const float t = (e2[0] * qvec[0] + e2[1] * qvec[1] + e2[2] * qvec[2]) * invDet;
                if (t > 1e-3f && t < bestT)
                {
                    float nx = e1[1] * e2[2] - e1[2] * e2[1];
                    float ny = e1[2] * e2[0] - e1[0] * e2[2];
                    float nz = e1[0] * e2[1] - e1[1] * e2[0];
                    const float nl = std::sqrt(nx * nx + ny * ny + nz * nz);
                    if (nl > 1e-7f)
                    {
                        nx /= nl; ny /= nl; nz /= nl;
                        if (nx * rd[0] + ny * rd[1] + nz * rd[2] > 0.0f) { nx = -nx; ny = -ny; nz = -nz; }
                        bestT = t;
                        bestN[0] = nx; bestN[1] = ny; bestN[2] = nz;
                    }
                }
            }
        }
        if (bestT < 1e29f)
        {
            outT = bestT;
            outN[0] = bestN[0]; outN[1] = bestN[1]; outN[2] = bestN[2];
            return true;
        }
        return false;
    };

    if (hasDraft && lampSnap.beamDraft.pendingInitHit) // FEAT-BEAMDRAFT
    {
        RdBeamDraft d = lampSnap.beamDraft;
        const float dx = d.target[0] - d.source[0];
        const float dy = d.target[1] - d.source[1];
        const float dz = d.target[2] - d.source[2];
        const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (dist > 1e-5f)
        {
            const float rd[3] = {dx / dist, dy / dist, dz / dist};
            uint64_t scnGen = 0;
            const std::shared_ptr<const RdScenery> scn = ps2xSceneryCurrent(scnGen);
            float hitT = 0.0f;
            float hitN[3]{};
            if (raycastScenery(scn, d.source, rd, hitT, hitN))
            {
                if (d.editIndex < 0 || hitT < dist)
                {
                    d.target[0] = d.source[0] + rd[0] * hitT;
                    d.target[1] = d.source[1] + rd[1] * hitT;
                    d.target[2] = d.source[2] + rd[2] * hitT;
                }
            }
        }
        d.pendingInitHit = false;
        ps2xBeamDraftSet(d);
        lampSnap.beamDraft = d;
    }

    if (freeCamOn && !ps2xFreeCamWantsRelativeMouse()) // FEAT-PICK: mouse placement & dragging
    {
        bool ptrValid = false, pressed = false, released = false, held = false;
        float ptrU = 0.0f, ptrV = 0.0f;
        ps2xLampsTakePointer(ptrValid, ptrU, ptrV, pressed, released, held);
        static bool s_dragging = false;
        static bool s_draftDragging = false; // FEAT-BEAMDRAFT
        static float s_lastDragPos[3]{};
        static bool s_hasLastDragPos = false;
        if (!hasDraft)
            s_draftDragging = false;
        if (ptrValid && u.viewport[2] > 0.0f && u.viewport[3] > 0.0f)
        {
            const float px = ptrU * u.target[0];
            const float py = ptrV * u.target[1];
            const double ndcX = static_cast<double>(px - u.viewport[0]) / static_cast<double>(u.viewport[2]) * 2.0 - 1.0;
            const double ndcY = static_cast<double>(py - u.viewport[1]) / static_cast<double>(u.viewport[3]) * 2.0 - 1.0;
            auto unproj = [&](double d, double out[3]) -> bool {
                double h[4]{};
                for (int r = 0; r < 4; ++r)
                    h[r] = static_cast<double>(u.worldFromNdc[0 * 4 + r]) * ndcX +
                           static_cast<double>(u.worldFromNdc[1 * 4 + r]) * ndcY +
                           static_cast<double>(u.worldFromNdc[2 * 4 + r]) * d +
                           static_cast<double>(u.worldFromNdc[3 * 4 + r]);
                if (!(std::fabs(h[3]) > 1e-12))
                    return false;
                out[0] = h[0] / h[3]; out[1] = h[1] / h[3]; out[2] = h[2] / h[3];
                return std::isfinite(out[0]) && std::isfinite(out[1]) && std::isfinite(out[2]);
            };
            double pNear[3]{}, pFar[3]{};
            bool hitValid = false;
            float hitPt[3]{};
            float hitN[3] = {0.0f, 1.0f, 0.0f}; // FEAT-GRASS
            float placePt[3]{};
            const bool lampsToolOn = (activeTool == 1); // FEAT-T113
            const bool brushOn = (activeTool == 2) && !hasDraft && lampSnap.brush.active; // FEAT-MIST FEAT-BEAMDRAFT FEAT-T113
            const bool grassBrushOn = (activeTool == 3) && !hasDraft && !brushOn && lampSnap.grassBrush.active; // FEAT-GRASS FEAT-BEAMDRAFT FEAT-T113
            const bool erasing = (brushOn || grassBrushOn) && ps2xMistCtrlDown(); // FEAT-MIST FEAT-GRASS
            static float s_refY = 0.0f;   // FEAT-GRASS3
            static bool s_hasRefY = false; // FEAT-GRASS3
            bool levelOk = false;          // FEAT-GRASS3: false when no valid hit
            if (!held || !grassBrushOn)
                s_hasRefY = false;
            if (unproj(0.2, pNear) && unproj(0.8, pFar))
            {
                const double dx = pFar[0] - pNear[0], dy = pFar[1] - pNear[1], dz = pFar[2] - pNear[2];
                const double dlen = std::sqrt(dx * dx + dy * dy + dz * dz);
                if (dlen > 1e-9)
                {
                    const float ro[3] = {u.camPos[0], u.camPos[1], u.camPos[2]};
                    const float rd[3] = {static_cast<float>(dx / dlen), static_cast<float>(dy / dlen), static_cast<float>(dz / dlen)};
                    uint64_t scnGen = 0;
                    const std::shared_ptr<const RdScenery> scn = ps2xSceneryCurrent(scnGen);
                    float bestT = 0.0f;
                    float bestN[3]{};
                    if (raycastScenery(scn, ro, rd, bestT, bestN))
                    {
                        {
                            hitPt[0] = ro[0] + rd[0] * bestT;
                            hitPt[1] = ro[1] + rd[1] * bestT;
                            hitPt[2] = ro[2] + rd[2] * bestT;
                            hitN[0] = bestN[0]; hitN[1] = bestN[1]; hitN[2] = bestN[2]; // FEAT-GRASS
                            const float hOff = ps2xLampsGetPlaceHeight();
                            placePt[0] = hitPt[0] + bestN[0] * hOff;
                            placePt[1] = hitPt[1] + bestN[1] * hOff;
                            placePt[2] = hitPt[2] + bestN[2] * hOff;
                            hitValid = true;
                            levelOk = true; // FEAT-GRASS3
                            if (grassBrushOn && !erasing && lampSnap.grassBrush.tool == kGrassPlant && lampSnap.grassBrush.stayLevel)
                            {
                                const float cosMax = std::cos(std::clamp(lampSnap.grassBrush.maxSlopeDeg, 0.0f, 90.0f) *
                                                              (3.14159265358979323846f / 180.0f));
                                const bool slopeOk = (hitN[1] >= cosMax - 1e-4f);
                                if (held && !s_hasRefY && slopeOk)
                                {
                                    s_refY = hitPt[1];
                                    s_hasRefY = true;
                                }
                                const bool heightOk = !s_hasRefY || (std::fabs(hitPt[1] - s_refY) <= lampSnap.grassBrush.heightRange);
                                levelOk = slopeOk && heightOk;
                            }
                            if (brushOn || grassBrushOn)
                            {
                                if (lampSnap.areaMode) // FEAT-AREA
                                {
                                    u.lampPreview[0] = hitPt[0];
                                    u.lampPreview[1] = hitPt[1];
                                    u.lampPreview[2] = hitPt[2];
                                    u.lampPreview[3] = 1.0f;
                                }
                                else
                                {
                                    u.lampPreview[0] = hitPt[0];
                                    u.lampPreview[1] = hitPt[1];
                                    u.lampPreview[2] = hitPt[2];
                                    u.lampPreview[3] = erasing ? 3.0f : (grassBrushOn ? (levelOk ? 4.0f : 5.0f) : 2.0f); // FIX-PREVIEW FEAT-GRASS3
                                    u.brushPreview[0] = hitPt[0]; // FIX-PREVIEW
                                    u.brushPreview[1] = hitPt[1];
                                    u.brushPreview[2] = hitPt[2];
                                    u.brushPreview[3] = grassBrushOn ? lampSnap.grassBrush.radius : lampSnap.brush.radius;
                                    u.shapeInfo[0] = static_cast<float>(grassBrushOn ? lampSnap.grassBrush.shape : lampSnap.brush.shape); // FEAT-SHAPE
                                    u.shapeInfo[1] = (grassBrushOn ? lampSnap.grassBrush.angle : lampSnap.brush.angle) * (3.14159265358979323846f / 180.0f);
                                    u.shapeInfo[2] = std::clamp(grassBrushOn ? lampSnap.grassBrush.aspect : lampSnap.brush.aspect, 1.0f, 8.0f);
                                    u.shapeInfo[3] = 0.0f;
                                    if (grassBrushOn && !erasing && lampSnap.grassBrush.tool == kGrassPlant && levelOk) // FEAT-GRASS2 FEAT-GRASS3
                                    {
                                        u.brushShape[0] = lampSnap.grassBrush.height;
                                        u.brushShape[1] = lampSnap.grassBrush.edgeHeight;
                                        u.brushShape[2] = 1.0f;
                                    }
                                    else if (brushOn && !erasing) // FEAT-AIDS: fog ellipsoid preview (x = h, z = 2)
                                    {
                                        u.brushShape[0] = std::max(lampSnap.brush.height, 1.0f);
                                        u.brushShape[1] = 0.0f;
                                        u.brushShape[2] = 2.0f;
                                    }
                                }
                            }
                            else if (lampsToolOn && !hasDraft) // FEAT-T113
                            {
                                u.lampPreview[0] = placePt[0];
                                u.lampPreview[1] = placePt[1];
                                u.lampPreview[2] = placePt[2];
                                u.lampPreview[3] = 1.0f;
                            }
                        }
                    }
                }
            }
            static float s_lastPaintPos[3]{}; // FEAT-MIST
            static bool s_hasLastPaint = false; // FEAT-MIST
            static bool s_brushing = false; // FEAT-UNDO
            if (hasDraft) // FEAT-BEAMDRAFT
            {
                if (s_dragging)
                {
                    s_dragging = false;
                    s_hasLastDragPos = false;
                    ps2xLampsEndUndoGroup();
                }
                if (s_brushing)
                {
                    s_brushing = false;
                    ps2xLampsEndUndoGroup();
                }
                s_hasLastPaint = false;
                RdBeamDraft d = lampSnap.beamDraft;
                if (d.fromSun) // FEAT-BEAMSUN: only Target handle exists
                    d.selectedHandle = 1;
                if (pressed)
                {
                    const float *pts[2] = {d.source, d.target};
                    int hitH = -1;
                    float bestD2 = 16.0f * 16.0f;
                    for (int hIdx = d.fromSun ? 1 : 0; hIdx < 2; ++hIdx)
                    {
                        float clip[4]{};
                        for (int r = 0; r < 4; ++r)
                            clip[r] = u.clipFromWorld[0 * 4 + r] * pts[hIdx][0] +
                                      u.clipFromWorld[1 * 4 + r] * pts[hIdx][1] +
                                      u.clipFromWorld[2 * 4 + r] * pts[hIdx][2] +
                                      u.clipFromWorld[3 * 4 + r];
                        if (clip[3] <= 0.0f) continue;
                        const float sx = (clip[0] / clip[3] * 0.5f + 0.5f) * u.viewport[2] + u.viewport[0];
                        const float sy = (clip[1] / clip[3] * 0.5f + 0.5f) * u.viewport[3] + u.viewport[1];
                        const float d2 = (px - sx) * (px - sx) + (py - sy) * (py - sy);
                        if (d2 <= bestD2)
                        {
                            bestD2 = d2;
                            hitH = hIdx;
                        }
                    }
                    if (hitH >= 0)
                    {
                        d.selectedHandle = hitH;
                        ps2xBeamDraftSet(d);
                        lampSnap.beamDraft = d;
                        s_draftDragging = true;
                    }
                    else if (hitValid)
                    {
                        float *hp = (d.selectedHandle == 0) ? d.source : d.target;
                        hp[0] = placePt[0]; hp[1] = placePt[1]; hp[2] = placePt[2];
                        ps2xBeamDraftSet(d);
                        lampSnap.beamDraft = d;
                        s_draftDragging = true;
                    }
                }
                else if (s_draftDragging && held && hitValid)
                {
                    float *hp = (d.selectedHandle == 0) ? d.source : d.target;
                    hp[0] = placePt[0]; hp[1] = placePt[1]; hp[2] = placePt[2];
                    ps2xBeamDraftSet(d);
                    lampSnap.beamDraft = d;
                }
                if (released && s_draftDragging)
                {
                    s_draftDragging = false;
                }
            }
            else if (brushOn || grassBrushOn) // FEAT-MIST FEAT-GRASS: paint or erase puffs / grass strokes
            {
                if (s_dragging) // FEAT-UNDO
                {
                    s_dragging = false;
                    s_hasLastDragPos = false;
                    ps2xLampsEndUndoGroup();
                }
                if (grassBrushOn && ps2xMistAltDown()) // FEAT-COLOR: Alt+click picks ground colour; no painting
                {
                    if (s_brushing)
                    {
                        s_brushing = false;
                        ps2xLampsEndUndoGroup();
                    }
                    s_hasLastPaint = false;
                    if (pressed && s_vk.targetW > 0 && s_vk.targetH > 0)
                    {
                        const int32_t maxW = static_cast<int32_t>(s_vk.targetW) - 1;
                        const int32_t maxH = static_cast<int32_t>(s_vk.targetH) - 1;
                        const int32_t pickX = std::clamp(static_cast<int32_t>(std::floor(px)), 0, maxW);
                        const int32_t pickY = std::clamp(static_cast<int32_t>(std::floor(py)), 0, maxH);
                        const int32_t rX0 = std::max(0, pickX - 1);
                        const int32_t rY0 = std::max(0, pickY - 1);
                        const int32_t rX1 = std::min(maxW, pickX + 1);
                        const int32_t rY1 = std::min(maxH, pickY + 1);
                        ColorSampleReq req{};
                        req.kind = kColorReqPick;
                        req.pickX = pickX;
                        req.pickY = pickY;
                        req.rectX = rX0;
                        req.rectY = rY0;
                        req.rectW = static_cast<uint32_t>(rX1 - rX0 + 1);
                        req.rectH = static_cast<uint32_t>(rY1 - rY0 + 1);
                        s_colorReadback.queue.push_back(std::move(req));
                    }
                }
                else if (lampSnap.areaMode) // FEAT-AREA: point-by-point selection; no painting or dragging
                {
                    if (s_brushing)
                    {
                        s_brushing = false;
                        ps2xLampsEndUndoGroup();
                    }
                    s_hasLastPaint = false;
                    if (pressed && hitValid)
                    {
                        if (grassBrushOn && ps2xMistCtrlDown())
                        {
                            if (ps2xGrassDeleteAreaAt(hitPt[0], hitPt[2]))
                                lampSnap = ps2xLampsSnapshot();
                        }
                        else
                        {
                            if (ps2xAreaAddPoint(hitPt))
                                lampSnap = ps2xLampsSnapshot();
                        }
                    }
                }
                else if (held && hitValid)
                {
                    if (!s_brushing) // FEAT-UNDO
                    {
                        ps2xLampsBeginUndoGroup();
                        s_brushing = true;
                    }
                    if (erasing)
                    {
                        if (grassBrushOn)
                        {
                            if (ps2xGrassEraseNear(hitPt, lampSnap.grassBrush.radius) > 0)
                                lampSnap = ps2xLampsSnapshot();
                        }
                        else
                        {
                            if (ps2xMistEraseNear(hitPt, lampSnap.brush.radius) > 0)
                                lampSnap = ps2xLampsSnapshot();
                        }
                        s_hasLastPaint = false;
                    }
                    else
                    {
                        const float paintPos[3] = {
                            hitPt[0],
                            grassBrushOn ? hitPt[1] : (hitPt[1] + 0.5f * lampSnap.brush.height),
                            hitPt[2]};
                        const bool isGrassSculpt = grassBrushOn && (lampSnap.grassBrush.tool != kGrassPlant);
                        const int bShape = grassBrushOn ? lampSnap.grassBrush.shape : lampSnap.brush.shape; // FEAT-SHAPE
                        const float bRad = grassBrushOn ? lampSnap.grassBrush.radius : lampSnap.brush.radius;
                        const float bAsp = grassBrushOn ? lampSnap.grassBrush.aspect : lampSnap.brush.aspect;
                        const float halfMin = (bShape == kBrushRectangle)
                                                  ? (bRad / std::clamp(bAsp, 1.0f, 8.0f))
                                                  : bRad;
                        const float minStep = halfMin * (isGrassSculpt ? 0.35f : 0.5f);
                        bool shouldAdd = pressed;
                        if (!shouldAdd && !(grassBrushOn && !isGrassSculpt && lampSnap.grassBrush.placeOnce))
                        {
                            if (!s_hasLastPaint)
                            {
                                shouldAdd = true;
                            }
                            else
                            {
                                const float dx = paintPos[0] - s_lastPaintPos[0];
                                const float dy = paintPos[1] - s_lastPaintPos[1];
                                const float dz = paintPos[2] - s_lastPaintPos[2];
                                shouldAdd = (dx * dx + dy * dy + dz * dz) >= (minStep * minStep);
                            }
                        }
                        if (shouldAdd && (isGrassSculpt || !grassBrushOn || levelOk))
                        {
                            int added = -1;
                            if (grassBrushOn)
                            {
                                if (isGrassSculpt)
                                {
                                    added = ps2xGrassAddMod(paintPos, lampSnap.grassBrush.tool, lampSnap.grassBrush.strength);
                                }
                                else if (lampSnap.grassBrush.matchGround || lampSnap.grassBrush.skipOtherGround) // FEAT-COLOR
                                {
                                    RdGrassStroke st = ps2xGrassPrepareStroke(paintPos, hitN, s_hasRefY ? s_refY : paintPos[1]);
                                    const float r = lampSnap.grassBrush.radius;
                                    enhQueueGridColorSample(std::move(st), u.clipFromWorld, u.viewport, u.camPos,
                                                            s_vk.targetW, s_vk.targetH, lampSnap.grassBrush.hasPickedColor,
                                                            paintPos[0] - r, paintPos[0] + r,
                                                            paintPos[2] - r, paintPos[2] + r);
                                    added = 0;
                                }
                                else
                                {
                                    added = ps2xGrassAddStroke(paintPos, hitN, s_hasRefY ? s_refY : paintPos[1]);
                                }
                            }
                            else
                            {
                                added = ps2xMistAddPuff(paintPos);
                            }
                            if (added >= 0)
                            {
                                s_lastPaintPos[0] = paintPos[0]; s_lastPaintPos[1] = paintPos[1]; s_lastPaintPos[2] = paintPos[2];
                                s_hasLastPaint = true;
                                lampSnap = ps2xLampsSnapshot();
                            }
                        }
                    }
                }
                if (!held || released)
                {
                    s_hasLastPaint = false;
                    if (s_brushing) // FEAT-UNDO
                    {
                        s_brushing = false;
                        ps2xLampsEndUndoGroup();
                    }
                }
            }
            else if (ps2xGlossBrushGet().active && hitValid) // FEAT-T14 FEAT-T15: gloss paint brush
            {
                const RdGlossBrush gb = ps2xGlossBrushGet();
                u.brushPreview[0] = hitPt[0];
                u.brushPreview[1] = hitPt[1];
                u.brushPreview[2] = hitPt[2];
                u.brushPreview[3] = gb.radius;
                u.lampPreview[0] = hitPt[0];
                u.lampPreview[1] = hitPt[1];
                u.lampPreview[2] = hitPt[2];
                u.lampPreview[3] = (gb.mode == 1) ? 3.0f : 2.0f;
                if (pressed || held)
                    enhPaintGlossDisk(hitPt[0], hitPt[2], gb.radius, gb.strength, gb.mode == 1);
            }
            else if (lampsToolOn) // FEAT-T113
            {
                s_hasLastPaint = false;
                if (s_brushing) // FEAT-UNDO
                {
                    s_brushing = false;
                    ps2xLampsEndUndoGroup();
                }
            if (pressed)
            {
                int hitLamp = -1;
                float bestD2 = 100.0f; // 10 px
                for (int i = 0; i < static_cast<int>(lampSnap.lamps.size()); ++i)
                {
                    const float *lp = lampSnap.lamps[i].pos;
                    float clip[4]{};
                    for (int r = 0; r < 4; ++r)
                        clip[r] = u.clipFromWorld[0 * 4 + r] * lp[0] + u.clipFromWorld[1 * 4 + r] * lp[1] +
                                  u.clipFromWorld[2 * 4 + r] * lp[2] + u.clipFromWorld[3 * 4 + r];
                    if (clip[3] > 0.0f)
                    {
                        const float mx = (clip[0] / clip[3] * 0.5f + 0.5f) * u.viewport[2] + u.viewport[0];
                        const float my = (clip[1] / clip[3] * 0.5f + 0.5f) * u.viewport[3] + u.viewport[1];
                        const float d2 = (mx - px) * (mx - px) + (my - py) * (my - py);
                        if (d2 <= bestD2) { bestD2 = d2; hitLamp = i; }
                    }
                }
                if (hitLamp >= 0)
                {
                    ps2xLampsSelect(hitLamp);
                    ps2xLampsBeginUndoGroup(); // FEAT-UNDO
                    s_dragging = true;
                    s_hasLastDragPos = false;
                    lampSnap = ps2xLampsSnapshot();
                }
                else if (hitValid)
                {
                    if (ps2xLampsAddAt(placePt) >= 0)
                    {
                        ps2xSafeLog("[lamp] pick add pos=%.1f,%.1f,%.1f\n", placePt[0], placePt[1], placePt[2]);
                        lampSnap = ps2xLampsSnapshot();
                    }
                }
            }
            if (s_dragging && held && hitValid && lampSnap.selected >= 0 && lampSnap.selected < static_cast<int>(lampSnap.lamps.size()))
            {
                RdLamp moved = lampSnap.lamps[lampSnap.selected];
                moved.pos[0] = placePt[0]; moved.pos[1] = placePt[1]; moved.pos[2] = placePt[2];
                ps2xLampsUpdate(lampSnap.selected, moved);
                s_lastDragPos[0] = placePt[0]; s_lastDragPos[1] = placePt[1]; s_lastDragPos[2] = placePt[2];
                s_hasLastDragPos = true;
                lampSnap = ps2xLampsSnapshot();
            }
            if (released && s_dragging)
            {
                s_dragging = false;
                ps2xLampsEndUndoGroup(); // FEAT-UNDO
                if (s_hasLastDragPos)
                    ps2xSafeLog("[lamp] pick move pos=%.1f,%.1f,%.1f\n", s_lastDragPos[0], s_lastDragPos[1], s_lastDragPos[2]);
                s_hasLastDragPos = false;
            }
            } // end lampsToolOn
            else // FEAT-T113: None or Emitter pick -> no FEAT-PICK click action
            {
                s_hasLastPaint = false;
                s_hasLastDragPos = false;
                if (s_brushing)
                {
                    s_brushing = false;
                    ps2xLampsEndUndoGroup();
                }
                if (s_dragging)
                {
                    s_dragging = false;
                    ps2xLampsEndUndoGroup();
                }
            }
        }
        else if (released)
        {
            if (s_dragging) // FEAT-UNDO
            {
                s_dragging = false;
                ps2xLampsEndUndoGroup();
            }
            s_hasLastDragPos = false;
        }
    }
    if (!freeCamOn) // FEAT-AREA2: keep selection across brush switches; clear only on freeCam off / Esc / P / stage change
    {
        if (lampSnap.areaMode || !lampSnap.areaPts.empty())
        {
            ps2xAreaClearPoints();
            ps2xAreaSetMode(false);
            lampSnap.areaMode = false;
            lampSnap.areaPts.clear();
        }
    }
    else if (lampSnap.areaMode && (lampSnap.brush.active || lampSnap.grassBrush.active)) // FEAT-AREA FEAT-AREA2
    {
        std::vector<float> fillPts;
        if (ps2xAreaTakeFillRequest(fillPts))
        {
            const size_t nPts = fillPts.size() / 3u;
            if (!lampSnap.brush.active && lampSnap.grassBrush.active)
            {
                if (lampSnap.grassBrush.matchGround || lampSnap.grassBrush.skipOtherGround) // FEAT-COLOR
                {
                    float minX = 1e30f, maxX = -1e30f, minZ = 1e30f, maxZ = -1e30f;
                    for (size_t k = 0; k < nPts; ++k)
                    {
                        minX = std::min(minX, fillPts[k * 3u + 0u]);
                        maxX = std::max(maxX, fillPts[k * 3u + 0u]);
                        minZ = std::min(minZ, fillPts[k * 3u + 2u]);
                        maxZ = std::max(maxZ, fillPts[k * 3u + 2u]);
                    }
                    RdGrassStroke st = ps2xGrassPrepareArea(fillPts);
                    enhQueueGridColorSample(std::move(st), u.clipFromWorld, u.viewport, u.camPos,
                                            s_vk.targetW, s_vk.targetH, lampSnap.grassBrush.hasPickedColor,
                                            minX, maxX, minZ, maxZ);
                }
                else
                {
                    const int idx = ps2xGrassAddArea(fillPts);
                    lampSnap = ps2xLampsSnapshot();
                    if (idx >= 0)
                    {
                        uint64_t scnGen = 0;
                        const std::shared_ptr<const RdScenery> scn = ps2xSceneryCurrent(scnGen);
                        const RdGrassField *field = nullptr;
                        ps2xGrassBuildIfNeeded(lampSnap.grassStrokes, lampSnap.grassGen, settings.grass.density, scn, scnGen, field);
                        ps2xSafeLog("[area] grass pts=%zu blades=%u\n", nPts, ps2xGrassGetAreaBlades(static_cast<size_t>(idx)));
                    }
                }
            }
            else if (lampSnap.brush.active)
            {
                uint64_t scnGen = 0;
                const std::shared_ptr<const RdScenery> scn = ps2xSceneryCurrent(scnGen);
                float minX = 1e30f, maxX = -1e30f, minY = 1e30f, maxY = -1e30f, minZ = 1e30f, maxZ = -1e30f;
                for (size_t k = 0; k < nPts; ++k)
                {
                    const float x = fillPts[k * 3u + 0u];
                    const float y = fillPts[k * 3u + 1u];
                    const float z = fillPts[k * 3u + 2u];
                    minX = std::min(minX, x); maxX = std::max(maxX, x);
                    minY = std::min(minY, y); maxY = std::max(maxY, y);
                    minZ = std::min(minZ, z); maxZ = std::max(maxZ, z);
                }
                const size_t freeSlots = (kRdMaxPuffs > lampSnap.puffs.size()) ? (kRdMaxPuffs - lampSnap.puffs.size()) : 0u;
                if (freeSlots == 0u)
                {
                    ps2xSafeLog("[area] fog pts=%zu puffs=0 (no free slots)\n", nPts);
                    lampSnap = ps2xLampsSnapshot();
                }
                else
                {
                    float puffRadius = std::max(lampSnap.brush.radius, 1.0f);
                    std::vector<std::pair<float, float>> gridXZ;
                    for (int iter = 0; iter < 32; ++iter)
                    {
                        gridXZ.clear();
                        const float spacing = 0.9f * puffRadius;
                        const float rowStep = spacing * 0.8660254f;
                        int row = 0;
                        for (float z = minZ; z <= maxZ + 1e-3f; z += rowStep, ++row)
                        {
                            const float xOff = (row & 1) ? (0.5f * spacing) : 0.0f;
                            for (float x = minX + xOff; x <= maxX + 1e-3f; x += spacing)
                            {
                                if (rdPolyPointInXZ(fillPts.data(), nPts, x, z))
                                    gridXZ.emplace_back(x, z);
                            }
                        }
                        if (gridXZ.size() <= freeSlots)
                            break;
                        puffRadius *= 1.25f;
                    }
                    if (puffRadius > lampSnap.brush.radius * 1.001f)
                        ps2xSafeLog("[area] fog enlarged radius=%.1f->%.1f (free=%zu)\n",
                                    lampSnap.brush.radius, puffRadius, freeSlots);

                    const bool stayLevel = lampSnap.grassBrush.stayLevel; // FEAT-AREA2
                    const float refY = fillPts[1];
                    const float heightRange = lampSnap.grassBrush.heightRange;
                    const bool checkSlope = stayLevel && (lampSnap.grassBrush.maxSlopeDeg < 89.9f);
                    const float cosMaxSlope = checkSlope
                                                  ? std::cos(std::clamp(lampSnap.grassBrush.maxSlopeDeg, 0.0f, 90.0f) *
                                                             (3.14159265358979323846f / 180.0f))
                                                  : -1.0f;
                    const bool checkHeight = stayLevel && (heightRange < 1e8f);

                    std::vector<RdPuff> newPuffs;
                    if (scn && !gridXZ.empty())
                    {
                        const float rayY0 = std::max(maxY, refY + heightRange) + 300.0f;
                        const float noStackR2 = (0.5f * puffRadius) * (0.5f * puffRadius);
                        for (const auto &pt : gridXZ)
                        {
                            const float gx = pt.first;
                            const float gz = pt.second;
                            float bestT = 1e30f;
                            float bestNy = 1.0f;
                            for (const RdSceneryPiece &pc : scn->pieces)
                            {
                                const size_t nv = pc.positions.size() / 3u;
                                for (size_t ii = 0; ii + 2u < pc.indices.size(); ii += 3u)
                                {
                                    const uint32_t i0 = pc.indices[ii], i1 = pc.indices[ii + 1u], i2 = pc.indices[ii + 2u];
                                    if (i0 >= nv || i1 >= nv || i2 >= nv) continue;
                                    const float *v0 = &pc.positions[i0 * 3u];
                                    const float *v1 = &pc.positions[i1 * 3u];
                                    const float *v2 = &pc.positions[i2 * 3u];
                                    const float minTriX = std::min({v0[0], v1[0], v2[0]});
                                    const float maxTriX = std::max({v0[0], v1[0], v2[0]});
                                    if (gx < minTriX || gx > maxTriX) continue;
                                    const float minTriZ = std::min({v0[2], v1[2], v2[2]});
                                    const float maxTriZ = std::max({v0[2], v1[2], v2[2]});
                                    if (gz < minTriZ || gz > maxTriZ) continue;

                                    const float e1[3] = {v1[0] - v0[0], v1[1] - v0[1], v1[2] - v0[2]};
                                    const float e2[3] = {v2[0] - v0[0], v2[1] - v0[1], v2[2] - v0[2]};
                                    // rd = (0, -1, 0) => pvec = rd x e2 = (-e2[2], 0, e2[0])
                                    const float det = -e1[0] * e2[2] + e1[2] * e2[0];
                                    if (std::fabs(det) < 1e-7f) continue;
                                    const float invDet = 1.0f / det;
                                    const float tvec[3] = {gx - v0[0], rayY0 - v0[1], gz - v0[2]};
                                    const float bu = (-tvec[0] * e2[2] + tvec[2] * e2[0]) * invDet;
                                    if (bu < 0.0f || bu > 1.0f) continue;
                                    const float qvec[3] = {
                                        tvec[1] * e1[2] - tvec[2] * e1[1],
                                        tvec[2] * e1[0] - tvec[0] * e1[2],
                                        tvec[0] * e1[1] - tvec[1] * e1[0]};
                                    const float bv = (-qvec[1]) * invDet;
                                    if (bv < 0.0f || bu + bv > 1.0f) continue;
                                    const float t = (e2[0] * qvec[0] + e2[1] * qvec[1] + e2[2] * qvec[2]) * invDet;
                                    if (t > 0.0f && t < bestT)
                                    {
                                        const float nx = e1[1] * e2[2] - e1[2] * e2[1];
                                        const float ny = e1[2] * e2[0] - e1[0] * e2[2];
                                        const float nz = e1[0] * e2[1] - e1[1] * e2[0];
                                        const float nl = std::sqrt(nx * nx + ny * ny + nz * nz);
                                        bestT = t;
                                        bestNy = (nl > 1e-7f) ? (std::fabs(ny) / nl) : 1.0f;
                                    }
                                }
                            }
                            if (bestT >= 1e29f)
                                continue;
                            const float hitY = rayY0 - bestT;
                            if (checkHeight && std::fabs(hitY - refY) > heightRange)
                                continue;
                            if (checkSlope && bestNy < cosMaxSlope)
                                continue;
                            const float py = hitY + 0.5f * lampSnap.brush.height;
                            if (lampSnap.brush.noStack)
                            {
                                bool blocked = false;
                                for (const RdPuff &ep : lampSnap.puffs)
                                {
                                    const float dx = gx - ep.pos[0];
                                    const float dy = py - ep.pos[1];
                                    const float dz = gz - ep.pos[2];
                                    if (dx * dx + dy * dy + dz * dz < noStackR2)
                                    {
                                        blocked = true;
                                        break;
                                    }
                                }
                                if (blocked)
                                    continue;
                            }
                            RdPuff puff{};
                            puff.pos[0] = gx;
                            puff.pos[1] = py;
                            puff.pos[2] = gz;
                            puff.radius = puffRadius;
                            puff.height = lampSnap.brush.height;
                            puff.density = lampSnap.brush.density;
                            puff.color[0] = lampSnap.brush.color[0];
                            puff.color[1] = lampSnap.brush.color[1];
                            puff.color[2] = lampSnap.brush.color[2];
                            newPuffs.push_back(puff);
                        }
                    }
                    const int added = ps2xMistFillPuffs(newPuffs);
                    ps2xSafeLog("[area] fog pts=%zu puffs=%d\n", nPts, added);
                    lampSnap = ps2xLampsSnapshot();
                }
            }
        }
        const size_t nArea = std::min<size_t>(lampSnap.areaPts.size() / 3u, kRdMaxAreaPoints);
        u.areaInfo[0] = static_cast<float>(nArea);
        u.areaInfo[1] = (nArea >= 3u) ? 1.0f : 0.0f;
        u.areaInfo[2] = static_cast<float>(lampSnap.brush.active ? kAreaUseFog : kAreaUseGrass); // FEAT-AREA2
        u.areaInfo[3] = 0.0f;
        for (size_t k = 0; k < nArea; ++k)
        {
            u.areaPts[k][0] = lampSnap.areaPts[k * 3u + 0u];
            u.areaPts[k][1] = lampSnap.areaPts[k * 3u + 1u];
            u.areaPts[k][2] = lampSnap.areaPts[k * 3u + 2u];
            u.areaPts[k][3] = 1.0f;
        }
        u.areaLevel[0] = lampSnap.grassBrush.stayLevel ? 1.0f : 0.0f; // FEAT-AREA2
        u.areaLevel[1] = (nArea > 0u) ? lampSnap.areaPts[1] : 0.0f;
        u.areaLevel[2] = std::cos(std::clamp(lampSnap.grassBrush.maxSlopeDeg, 0.0f, 90.0f) *
                                  (3.14159265358979323846f / 180.0f));
        u.areaLevel[3] = lampSnap.grassBrush.heightRange;
    }
    static const auto s_mistT0 = std::chrono::steady_clock::now(); // FEAT-GLOW FEAT-MIST
    u.brushShape[3] = (freeCamOn && lampSnap.highlightMist) ? 1.0f : 0.0f; // FEAT-AIDS
    u.skySunExtra[1] = (freeCamOn && ps2xShowOurSun()) ? 1.0f : 0.0f;      // FEAT-OURSUN
    const double fxSec = std::chrono::duration<double>(std::chrono::steady_clock::now() - s_mistT0).count();
    const float fxTime = static_cast<float>(std::fmod(fxSec, 10000.0));
    struct ResolvedLamp // FEAT-T4 FEAT-T15
    {
        RdLamp lamp;
        bool hasDir = false;
        float dir[3] = {0.0f, -1.0f, 0.0f};
        int origStaticIdx = -1;
        float camDistSq = 0.0f;
    };
    std::vector<ResolvedLamp> resolvedLamps;
    uint32_t nLamps = 0;
    { // FEAT-LAMP FEAT-GLOW
        auto lampHash1 = [](float n) -> float {
            const float x = std::sin(n * 127.1f + 311.7f) * 43758.5453f;
            return x - std::floor(x);
        };
        auto lampNoise1D = [&](float x) -> float {
            const float i0 = std::floor(x);
            const float f = x - i0;
            const float u0 = f * f * (3.0f - 2.0f * f);
            return lampHash1(i0) * (1.0f - u0) + lampHash1(i0 + 1.0f) * u0;
        };
        resolvedLamps.reserve(lampSnap.lamps.size() + lampSnap.attachedLamps.size() * 2u);
        for (size_t i = 0; i < lampSnap.lamps.size(); ++i)
        {
            const RdLamp &l = lampSnap.lamps[i];
            const float dx = l.pos[0] - u.camPos[0];
            const float dy = l.pos[1] - u.camPos[1];
            const float dz = l.pos[2] - u.camPos[2];
            resolvedLamps.push_back(ResolvedLamp{l, false, {0.0f, -1.0f, 0.0f}, static_cast<int>(i), dx * dx + dy * dy + dz * dz});
        }
        if (!lampSnap.attachedLamps.empty())
        {
            auto matchObjPattern = [](const char *name, const std::string &pat) -> bool {
                if (pat.empty() || !name || !name[0]) return false;
                auto low = [](char ch) -> char {
                    const unsigned char uc = static_cast<unsigned char>(ch);
                    return (uc >= 'A' && uc <= 'Z') ? static_cast<char>(uc + ('a' - 'A')) : ch;
                };
                if (pat.find('*') != std::string::npos)
                {
                    const char *s = name;
                    const char *p = pat.c_str();
                    const char *star = nullptr;
                    const char *ss = s;
                    while (*s)
                    {
                        if (*p == '*') { star = p++; ss = s; }
                        else if (low(*p) == low(*s)) { ++p; ++s; }
                        else if (star) { p = star + 1; s = ++ss; }
                        else return false;
                    }
                    while (*p == '*') ++p;
                    return *p == '\0';
                }
                std::string ns, ps;
                for (const char *c = name; *c; ++c) ns.push_back(low(*c));
                for (char c : pat) ps.push_back(low(c));
                return ns.find(ps) != std::string::npos;
            };
            static thread_local std::vector<RdNamedObject> s_tmpObjs(256u);
            const size_t nObjs = ps2xSceneryNamedObjects(s_tmpObjs.data(), s_tmpObjs.size());
            constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
            for (const RdAttachedLamp &al : lampSnap.attachedLamps)
            {
                const float yawR = al.yaw * kDegToRad;
                const float pitchR = std::clamp(al.pitch, -89.9f, 89.9f) * kDegToRad;
                const float cp = std::cos(pitchR);
                const float ldx = cp * std::sin(yawR);
                const float ldy = std::sin(pitchR);
                const float ldz = cp * std::cos(yawR);
                for (size_t oi = 0; oi < nObjs; ++oi)
                {
                    const RdNamedObject &obj = s_tmpObjs[oi];
                    if (!matchObjPattern(obj.name, al.pattern))
                        continue;
                    RdLamp rl;
                    const float (&W)[4][4] = obj.matrix;
                    rl.pos[0] = W[0][0] * al.offset[0] + W[1][0] * al.offset[1] + W[2][0] * al.offset[2] + W[3][0];
                    rl.pos[1] = W[0][1] * al.offset[0] + W[1][1] * al.offset[1] + W[2][1] * al.offset[2] + W[3][1];
                    rl.pos[2] = W[0][2] * al.offset[0] + W[1][2] * al.offset[1] + W[2][2] * al.offset[2] + W[3][2];
                    for (int c = 0; c < 3; ++c) { rl.color[c] = al.color[c]; rl.color2[c] = al.color2[c]; }
                    rl.intensity = al.intensity;
                    rl.radius = al.radius;
                    rl.glow = al.glow;
                    rl.glowSize = al.glowSize;
                    rl.flicker = al.flicker;
                    rl.type = al.type;
                    rl.yaw = al.yaw;
                    rl.pitch = al.pitch;
                    rl.coneAngle = al.coneAngle;
                    rl.softness = al.softness;
                    rl.width = al.width;
                    rl.height = al.height;
                    rl.showBeam = al.showBeam;
                    rl.anim = al.anim;
                    rl.animSpeed = al.animSpeed;
                    rl.animAmount = al.animAmount;
                    rl.animSeed = al.animSeed;
                    float wdx = W[0][0] * ldx + W[1][0] * ldy + W[2][0] * ldz;
                    float wdy = W[0][1] * ldx + W[1][1] * ldy + W[2][1] * ldz;
                    float wdz = W[0][2] * ldx + W[1][2] * ldy + W[2][2] * ldz;
                    const float wLen = std::sqrt(wdx * wdx + wdy * wdy + wdz * wdz);
                    if (wLen > 1e-6f) { wdx /= wLen; wdy /= wLen; wdz /= wLen; }
                    else { wdx = ldx; wdy = ldy; wdz = ldz; }
                    const float cdx = rl.pos[0] - u.camPos[0];
                    const float cdy = rl.pos[1] - u.camPos[1];
                    const float cdz = rl.pos[2] - u.camPos[2];
                    resolvedLamps.push_back(ResolvedLamp{rl, true, {wdx, wdy, wdz}, -1, cdx * cdx + cdy * cdy + cdz * cdz});
                }
            }
        }
        if (resolvedLamps.size() > kRdMaxLamps && !hasEmitters) // FEAT-T115: handled with budget+fade below when emitters active
        {
            std::sort(resolvedLamps.begin(), resolvedLamps.end(), [](const ResolvedLamp &a, const ResolvedLamp &b) {
                return a.camDistSq < b.camDistSq;
            });
            resolvedLamps.resize(kRdMaxLamps);
        }
        // FEAT-T115 FEAT-T115c: Runtime emitter lights + remembered static emitters + budget competition (nearest 32, 0.25s/0.5s fade, hysteresis)
        struct EmitLightKey
        {
            uint64_t hash = 0ull;
            int32_t qx = 0, qy = 0, qz = 0;
            bool isEmitter = false;
            bool operator==(const EmitLightKey &o) const
            {
                return hash == o.hash && qx == o.qx && qy == o.qy && qz == o.qz && isEmitter == o.isEmitter;
            }
        };
        struct TrackedLight
        {
            EmitLightKey key{};
            ResolvedLamp rl{};
            float fade = 0.0f;
            bool targetOn = false;
            bool wasActive = false;
            float fadeOutSec = 0.25f;
        };
        struct SpriteClusterCache
        {
            uint64_t hash = 0ull;
            float pos[3] = {0.0f, 0.0f, 0.0f};
            float maxFade = 0.0f;
            bool isStatic = true;
            float mergeDist = 40.0f;
        };
        struct StaticClusterTrack
        {
            uint64_t hash = 0ull;
            float prevPos[3] = {0.0f, 0.0f, 0.0f};
            uint32_t stableFrames = 0u;
            bool matched = false;
            bool remembered = false;
        };
        struct EmitCand
        {
            EmitLightKey key{};
            ResolvedLamp rl{};
            float fadeOutSec = 0.25f;
        };
        static std::vector<TrackedLight> s_lightTrack;
        static std::string s_lightTrackStage;
        static std::chrono::steady_clock::time_point s_lightTrackPrev{};
        static bool s_lightTrackHasTime = false;
        static std::vector<SpriteClusterCache> s_lastSpriteClusters;
        static std::string s_lastSpriteStage;
        static std::vector<StaticClusterTrack> s_staticClusterTrack;
        static std::string s_staticTrackStage;
        static uint64_t s_emitLogFrames = 0ull;
        static uint64_t s_emitLogWithRecords = 0ull;
        static std::chrono::steady_clock::time_point s_emitLogPrev{};
        static bool s_emitLogHasTime = false;

        if (s_lastSpriteStage != stage || !hasEmitters)
        {
            s_lastSpriteClusters.clear();
            s_lastSpriteStage = stage;
        }
        if (s_staticTrackStage != stage || !hasEmitters)
        {
            s_staticClusterTrack.clear();
            s_staticTrackStage = stage;
        }
        if (!hasEmitters)
        {
            s_emitLogFrames = 0ull;
            s_emitLogWithRecords = 0ull;
            s_emitLogHasTime = false;
        }

        int emitCandCount = 0;
        int emitActCount = 0;
        std::vector<EmitCand> emitCands;
        std::vector<SpriteClusterCache> curSpriteClusters;
        bool hadMatchingDraw = false;
        if (hasEmitters)
        {
            const std::vector<RdEmitterEntry> entries = ps2xEmittersGet();
            if (frame.newComposition)
            {
                if (!s_vk.emitDraws.empty())
                {
                    double clipM[4][4]{}, invM[4][4]{};
                    const bool hasMat = enhBuildMatrices(frame, clipM, invM);
                    if (hasMat)
                    {
                        struct EmitCluster
                        {
                            size_t entryIdx = 0;
                            double sumPos[3] = {0.0, 0.0, 0.0};
                            float maxFade = 0.0f;
                            uint32_t count = 0u;
                        };
                        std::vector<EmitCluster> clusters;
                        for (const RdVkState::EmitDrawRecord &d : s_vk.emitDraws)
                        {
                            if (!d.isAdditive || d.isScreenGeo || d.depthMask || d.texId == 0u)
                                continue;
                            uint64_t th = 0ull;
                            uint32_t tw = 0u, thh = 0u;
                            ::ps2xRdLookupTexMeta(d.texId, th, tw, thh);
                            if (th == 0ull)
                                continue;
                            size_t ei = entries.size();
                            for (size_t k = 0; k < entries.size(); ++k)
                            {
                                if (entries[k].enabled && entries[k].hash == th) { ei = k; break; }
                            }
                            if (ei >= entries.size())
                                continue;
                            hadMatchingDraw = true;
                            float sw = 0.0f, sh = 0.0f, cen[3]{}, fade = 1.0f;
                            bool hw = false;
                            if (!emitComputeDrawStats(d, true, invM, sw, sh, cen, hw, &fade) || !hw)
                                continue;
                            const float md = std::max(entries[ei].mergeDist, 0.0f);
                            const float md2 = md * md;
                            bool merged = false;
                            for (EmitCluster &cl : clusters)
                            {
                                if (cl.entryIdx != ei) continue;
                                const float invC = 1.0f / static_cast<float>(cl.count);
                                const float dx = cen[0] - static_cast<float>(cl.sumPos[0] * invC);
                                const float dy = cen[1] - static_cast<float>(cl.sumPos[1] * invC);
                                const float dz = cen[2] - static_cast<float>(cl.sumPos[2] * invC);
                                if (dx * dx + dy * dy + dz * dz <= md2)
                                {
                                    cl.sumPos[0] += cen[0];
                                    cl.sumPos[1] += cen[1];
                                    cl.sumPos[2] += cen[2];
                                    cl.maxFade = std::max(cl.maxFade, fade);
                                    ++cl.count;
                                    merged = true;
                                    break;
                                }
                            }
                            if (!merged)
                            {
                                EmitCluster cl{};
                                cl.entryIdx = ei;
                                cl.sumPos[0] = cen[0]; cl.sumPos[1] = cen[1]; cl.sumPos[2] = cen[2];
                                cl.maxFade = fade;
                                cl.count = 1u;
                                clusters.push_back(cl);
                            }
                        }
                        curSpriteClusters.reserve(clusters.size());
                        for (const EmitCluster &cl : clusters)
                        {
                            if (cl.maxFade <= 1e-4f)
                                continue;
                            const RdEmitterEntry &ent = entries[cl.entryIdx];
                            const float invC = 1.0f / static_cast<float>(cl.count);
                            SpriteClusterCache sc{};
                            sc.hash = ent.hash;
                            sc.pos[0] = static_cast<float>(cl.sumPos[0] * invC);
                            sc.pos[1] = static_cast<float>(cl.sumPos[1] * invC);
                            sc.pos[2] = static_cast<float>(cl.sumPos[2] * invC);
                            sc.maxFade = cl.maxFade;
                            sc.isStatic = ent.isStatic;
                            sc.mergeDist = ent.mergeDist;
                            curSpriteClusters.push_back(sc);
                        }
                        if (hadMatchingDraw)
                        {
                            if (ps2xEmittersRememberedCount() == 0)
                            {
                                for (StaticClusterTrack &tr : s_staticClusterTrack)
                                    tr.remembered = false;
                            }
                            for (StaticClusterTrack &tr : s_staticClusterTrack)
                                tr.matched = false;
                            for (const SpriteClusterCache &sc : curSpriteClusters)
                            {
                                if (!sc.isStatic)
                                    continue;
                                int bestIdx = -1;
                                float bestD2 = 16.0f; // 4.0f * 4.0f
                                for (size_t ti = 0; ti < s_staticClusterTrack.size(); ++ti)
                                {
                                    const StaticClusterTrack &tr = s_staticClusterTrack[ti];
                                    if (tr.matched || tr.hash != sc.hash)
                                        continue;
                                    const float dx = sc.pos[0] - tr.prevPos[0];
                                    const float dy = sc.pos[1] - tr.prevPos[1];
                                    const float dz = sc.pos[2] - tr.prevPos[2];
                                    const float d2 = dx * dx + dy * dy + dz * dz;
                                    if (d2 <= bestD2)
                                    {
                                        bestD2 = d2;
                                        bestIdx = static_cast<int>(ti);
                                    }
                                }
                                if (bestIdx >= 0)
                                {
                                    StaticClusterTrack &tr = s_staticClusterTrack[static_cast<size_t>(bestIdx)];
                                    tr.matched = true;
                                    if (bestD2 <= 4.0f) // 2.0f * 2.0f
                                        ++tr.stableFrames;
                                    else
                                        tr.stableFrames = 1u;
                                    tr.prevPos[0] = sc.pos[0];
                                    tr.prevPos[1] = sc.pos[1];
                                    tr.prevPos[2] = sc.pos[2];
                                    if (!tr.remembered && tr.stableFrames >= 30u)
                                    {
                                        ps2xEmittersRemember(stage, sc.hash, sc.pos, sc.mergeDist);
                                        tr.remembered = true;
                                    }
                                }
                                else
                                {
                                    StaticClusterTrack ntr{};
                                    ntr.hash = sc.hash;
                                    ntr.prevPos[0] = sc.pos[0];
                                    ntr.prevPos[1] = sc.pos[1];
                                    ntr.prevPos[2] = sc.pos[2];
                                    ntr.stableFrames = 1u;
                                    ntr.matched = true;
                                    ntr.remembered = false;
                                    s_staticClusterTrack.push_back(ntr);
                                }
                            }
                            for (size_t ti = 0; ti < s_staticClusterTrack.size();)
                            {
                                if (!s_staticClusterTrack[ti].matched)
                                    s_staticClusterTrack.erase(s_staticClusterTrack.begin() + static_cast<ptrdiff_t>(ti));
                                else
                                    ++ti;
                            }
                        }
                    }
                }
                s_lastSpriteClusters = curSpriteClusters;
            }
            else
            {
                curSpriteClusters = s_lastSpriteClusters;
            }

            auto quant = [](float v) -> int32_t { return static_cast<int32_t>(std::lround(v / 32.0f)); };
            const std::vector<RdRememberedEmitter> remembered = ps2xEmittersRememberedGet();
            std::vector<bool> clusterUsed(curSpriteClusters.size(), false);
            emitCands.reserve(remembered.size() + curSpriteClusters.size());

            for (const RdRememberedEmitter &rem : remembered)
            {
                const RdEmitterEntry *ent = nullptr;
                for (const RdEmitterEntry &e : entries)
                {
                    if (e.enabled && e.isStatic && e.hash == rem.hash)
                    {
                        ent = &e;
                        break;
                    }
                }
                if (!ent)
                    continue;

                const float md = std::max(ent->mergeDist, 0.0f);
                const float md2 = md * md;
                int bestCluster = -1;
                float bestD2 = md2;
                for (size_t ci = 0; ci < curSpriteClusters.size(); ++ci)
                {
                    if (clusterUsed[ci] || curSpriteClusters[ci].hash != rem.hash)
                        continue;
                    const float dx = curSpriteClusters[ci].pos[0] - rem.pos[0];
                    const float dy = curSpriteClusters[ci].pos[1] - rem.pos[1];
                    const float dz = curSpriteClusters[ci].pos[2] - rem.pos[2];
                    const float d2 = dx * dx + dy * dy + dz * dz;
                    if (d2 <= bestD2)
                    {
                        bestD2 = d2;
                        bestCluster = static_cast<int>(ci);
                    }
                }

                float fadeFactor = 1.0f;
                if (bestCluster >= 0)
                {
                    clusterUsed[static_cast<size_t>(bestCluster)] = true;
                    fadeFactor = curSpriteClusters[static_cast<size_t>(bestCluster)].maxFade;
                }

                RdLamp rl{};
                rl.pos[0] = rem.pos[0];
                rl.pos[1] = rem.pos[1];
                rl.pos[2] = rem.pos[2];
                rl.color[0] = ent->color[0];
                rl.color[1] = ent->color[1];
                rl.color[2] = ent->color[2];
                rl.intensity = ent->intensity * fadeFactor;
                rl.radius = ent->radius;
                rl.glow = ent->glow * fadeFactor;
                rl.type = kLampPoint;
                const float cdx = rl.pos[0] - u.camPos[0];
                const float cdy = rl.pos[1] - u.camPos[1];
                const float cdz = rl.pos[2] - u.camPos[2];
                EmitLightKey key{ent->hash, quant(rl.pos[0]), quant(rl.pos[1]), quant(rl.pos[2]), true};
                emitCands.push_back({key, ResolvedLamp{rl, false, {0.0f, -1.0f, 0.0f}, -1, cdx * cdx + cdy * cdy + cdz * cdz}, 0.25f});
            }

            for (size_t ci = 0; ci < curSpriteClusters.size(); ++ci)
            {
                if (clusterUsed[ci])
                    continue;
                const SpriteClusterCache &sc = curSpriteClusters[ci];
                const RdEmitterEntry *ent = nullptr;
                for (const RdEmitterEntry &e : entries)
                {
                    if (e.enabled && e.hash == sc.hash)
                    {
                        ent = &e;
                        break;
                    }
                }
                if (!ent)
                    continue;

                RdLamp rl{};
                rl.pos[0] = sc.pos[0];
                rl.pos[1] = sc.pos[1];
                rl.pos[2] = sc.pos[2];
                rl.color[0] = ent->color[0];
                rl.color[1] = ent->color[1];
                rl.color[2] = ent->color[2];
                rl.intensity = ent->intensity * sc.maxFade;
                rl.radius = ent->radius;
                rl.glow = ent->glow * sc.maxFade;
                rl.type = kLampPoint;
                const float cdx = rl.pos[0] - u.camPos[0];
                const float cdy = rl.pos[1] - u.camPos[1];
                const float cdz = rl.pos[2] - u.camPos[2];
                EmitLightKey key{ent->hash, quant(rl.pos[0]), quant(rl.pos[1]), quant(rl.pos[2]), true};
                emitCands.push_back({key, ResolvedLamp{rl, false, {0.0f, -1.0f, 0.0f}, -1, cdx * cdx + cdy * cdy + cdz * cdz}, ent->isStatic ? 0.25f : 0.5f});
            }
            emitCandCount = static_cast<int>(emitCands.size());
        }
        if (s_lightTrackStage != stage)
        {
            s_lightTrack.clear();
            s_lightTrackStage = stage;
            s_lightTrackHasTime = false;
        }
        if (!emitCands.empty() || !s_lightTrack.empty())
        {
            const auto nowTp = std::chrono::steady_clock::now();
            float dt = 0.016f;
            if (s_lightTrackHasTime)
                dt = std::clamp(std::chrono::duration<float>(nowTp - s_lightTrackPrev).count(), 0.0f, 0.1f);
            s_lightTrackPrev = nowTp;
            s_lightTrackHasTime = true;

            struct CandItem
            {
                EmitLightKey key{};
                ResolvedLamp rl{};
                float sortDist = 0.0f;
                float fadeOutSec = 0.25f;
            };
            std::vector<CandItem> allCands;
            allCands.reserve(resolvedLamps.size() + emitCands.size());
            auto quant = [](float v) -> int32_t { return static_cast<int32_t>(std::lround(v / 32.0f)); };
            for (const ResolvedLamp &rl : resolvedLamps)
            {
                EmitLightKey k = (rl.origStaticIdx >= 0)
                                     ? EmitLightKey{0ull, rl.origStaticIdx, 0, 0, false}
                                     : EmitLightKey{1ull, quant(rl.lamp.pos[0]), quant(rl.lamp.pos[1]), quant(rl.lamp.pos[2]), false};
                bool wasAct = false;
                for (const TrackedLight &tl : s_lightTrack)
                    if (tl.key == k && tl.wasActive) { wasAct = true; break; }
                const float sd = std::sqrt(std::max(rl.camDistSq, 0.0f)) - (wasAct ? 40.0f : 0.0f);
                allCands.push_back({k, rl, sd, 0.25f});
            }
            for (const EmitCand &ec : emitCands)
            {
                bool wasAct = false;
                for (const TrackedLight &tl : s_lightTrack)
                    if (tl.key == ec.key && tl.wasActive) { wasAct = true; break; }
                const float sd = std::sqrt(std::max(ec.rl.camDistSq, 0.0f)) - (wasAct ? 40.0f : 0.0f);
                allCands.push_back({ec.key, ec.rl, sd, ec.fadeOutSec});
            }
            std::sort(allCands.begin(), allCands.end(), [](const CandItem &a, const CandItem &b) {
                return a.sortDist < b.sortDist;
            });
            if (allCands.size() > kRdMaxLamps)
                allCands.resize(kRdMaxLamps);

            for (TrackedLight &tl : s_lightTrack)
                tl.targetOn = false;
            for (const CandItem &ci : allCands)
            {
                bool found = false;
                for (TrackedLight &tl : s_lightTrack)
                {
                    if (tl.key == ci.key)
                    {
                        tl.rl = ci.rl;
                        tl.targetOn = true;
                        tl.wasActive = true;
                        tl.fadeOutSec = ci.fadeOutSec;
                        found = true;
                        break;
                    }
                }
                if (!found)
                {
                    const float initFade = (!ci.key.isEmitter && s_lightTrack.empty()) ? 1.0f : 0.0f;
                    s_lightTrack.push_back({ci.key, ci.rl, initFade, true, true, ci.fadeOutSec});
                }
            }
            const float fadeInStep = dt / 0.25f;
            for (size_t ti = 0; ti < s_lightTrack.size();)
            {
                TrackedLight &tl = s_lightTrack[ti];
                if (tl.targetOn)
                    tl.fade = std::min(1.0f, tl.fade + fadeInStep);
                else
                {
                    const float outDur = (tl.fadeOutSec > 0.0f) ? tl.fadeOutSec : 0.25f;
                    tl.fade = std::max(0.0f, tl.fade - dt / outDur);
                    tl.wasActive = false;
                }
                if (!tl.targetOn && tl.fade <= 0.0f)
                    s_lightTrack.erase(s_lightTrack.begin() + static_cast<ptrdiff_t>(ti));
                else
                    ++ti;
            }
            std::sort(s_lightTrack.begin(), s_lightTrack.end(), [](const TrackedLight &a, const TrackedLight &b) {
                return a.rl.camDistSq < b.rl.camDistSq;
            });
            resolvedLamps.clear();
            const size_t nOut = std::min<size_t>(s_lightTrack.size(), kRdMaxLamps);
            resolvedLamps.reserve(nOut);
            for (size_t ti = 0; ti < nOut; ++ti)
            {
                ResolvedLamp outRl = s_lightTrack[ti].rl;
                outRl.lamp.intensity *= s_lightTrack[ti].fade;
                outRl.lamp.glow *= s_lightTrack[ti].fade;
                if (s_lightTrack[ti].key.isEmitter)
                    ++emitActCount;
                resolvedLamps.push_back(outRl);
            }
        }
        s_emitActiveCount.store(emitActCount, std::memory_order_relaxed);
        s_emitCandidateCount.store(emitCandCount, std::memory_order_relaxed);
        if (hasEmitters)
        {
            ++s_emitLogFrames;
            if (hadMatchingDraw)
                ++s_emitLogWithRecords;
            const auto logNow = std::chrono::steady_clock::now();
            if (!s_emitLogHasTime)
            {
                s_emitLogPrev = logNow;
                s_emitLogHasTime = true;
            }
            else if (std::chrono::duration<double>(logNow - s_emitLogPrev).count() >= 2.0)
            {
                s_emitLogPrev = logNow;
                ps2xSafeLog("[emitlight] frames=%llu withRecords=%llu seen=%zu remembered=%d active=%d candidates=%d\n",
                            static_cast<unsigned long long>(s_emitLogFrames),
                            static_cast<unsigned long long>(s_emitLogWithRecords),
                            curSpriteClusters.size(),
                            ps2xEmittersRememberedCount(),
                            emitActCount,
                            emitCandCount);
                s_emitLogFrames = 0ull;
                s_emitLogWithRecords = 0ull;
            }
        }
        int selMapped = -1;
        for (size_t i = 0; i < resolvedLamps.size(); ++i)
        {
            if (resolvedLamps[i].origStaticIdx == lampSnap.selected && lampSnap.selected >= 0)
            {
                selMapped = static_cast<int>(i);
                break;
            }
        }
        nLamps = static_cast<uint32_t>(resolvedLamps.size()); // FEAT-T15
        u.lampInfo[0] = static_cast<float>(nLamps);
        u.lampInfo[1] = freeCamOn ? 1.0f : 0.0f;
        u.lampInfo[2] = static_cast<float>(selMapped);
        u.lampInfo[3] = 0.0f;
        for (uint32_t i = 0; i < nLamps; ++i)
        {
            const RdLamp &l = resolvedLamps[i].lamp;
            const float fl = std::clamp(l.flicker, 0.0f, 1.0f);
            const float fi = static_cast<float>(i);
            const float n1 = lampNoise1D(fxTime * 9.0f + fi * 17.3f);
            const float n2 = lampNoise1D(fxTime * 23.0f + fi * 31.7f);
            const float n = 0.75f * n1 + 0.25f * n2;
            const float flickerMul = 1.0f - fl * 0.5f * (1.0f - n);
            const float jx = (lampNoise1D(fxTime * 17.0f + fi * 7.1f) * 2.0f - 1.0f) * fl * 2.0f;
            const float jy = (lampNoise1D(fxTime * 17.0f + fi * 13.3f + 41.0f) * 2.0f - 1.0f) * fl * 2.0f;
            const float jz = (lampNoise1D(fxTime * 17.0f + fi * 29.9f + 83.0f) * 2.0f - 1.0f) * fl * 2.0f;
            u.lampPosRadius[i][0] = l.pos[0] + jx;
            u.lampPosRadius[i][1] = l.pos[1] + jy;
            u.lampPosRadius[i][2] = l.pos[2] + jz;
            u.lampPosRadius[i][3] = l.radius;
            // FEAT-T2: per-lamp real-time animation presets
            float animMul = 1.0f;
            float animCol[3] = {l.color[0], l.color[1], l.color[2]};
            const int animMode = std::clamp(l.anim, static_cast<int>(kLampAnimSteady), static_cast<int>(kLampAnimStrobe));
            if (animMode != kLampAnimSteady)
            {
                const float amt = std::clamp(l.animAmount, 0.0f, 1.0f);
                const float spd = std::max(l.animSpeed, 0.05f);
                const float seed = l.animSeed + fi * 1.73f;
                const float t = fxTime * spd + seed * 13.7f;
                if (animMode == kLampAnimCandle)
                {
                    const float cn = 0.6f * lampNoise1D(t * 5.5f) + 0.4f * lampNoise1D(t * 14.3f + 19.1f);
                    animMul = 1.0f - amt * 0.55f * (1.0f - cn);
                }
                else if (animMode == kLampAnimBroken)
                {
                    const float blockIdx = std::floor(t * 0.65f);
                    const float blockFrac = (t * 0.65f) - blockIdx;
                    const float bh = lampHash1(blockIdx + seed * 7.3f);
                    const float darkDur = 0.15f + 0.50f * lampHash1(blockIdx + 3.1f);
                    if (bh < 0.28f * amt && blockFrac < darkDur)
                    {
                        animMul = 1.0f - amt * 0.95f;
                    }
                    else
                    {
                        const float buzz = lampHash1(std::floor(t * 28.0f) + seed * 11.1f);
                        const float win = lampNoise1D(t * 3.2f + 41.0f);
                        if (win > 0.72f && buzz < 0.35f * amt)
                            animMul = 1.0f - amt * 0.85f;
                        else
                            animMul = 1.0f - amt * 0.12f * (1.0f - buzz);
                    }
                }
                else if (animMode == kLampAnimPulse)
                {
                    const float s01 = 0.5f + 0.5f * std::sin(t * 3.14159265f);
                    animMul = 1.0f - amt * (1.0f - s01);
                }
                else if (animMode == kLampAnimMagic)
                {
                    const float blend = (0.5f + 0.5f * std::sin(t * 0.9f)) * amt;
                    for (int c = 0; c < 3; ++c)
                        animCol[c] = l.color[c] + (l.color2[c] - l.color[c]) * blend;
                    const float shim = lampNoise1D(t * 4.5f + 23.0f);
                    animMul = 1.0f - amt * 0.25f * (1.0f - shim);
                }
                else if (animMode == kLampAnimStrobe)
                {
                    const float ph = t * 4.0f - std::floor(t * 4.0f);
                    animMul = (ph < 0.5f) ? 1.0f : (1.0f - amt);
                }
            }
            u.lampColor[i][0] = animCol[0];
            u.lampColor[i][1] = animCol[1];
            u.lampColor[i][2] = animCol[2];
            float todLampMul = 1.0f; // FEAT-T10
            if (todEval.active)
            {
                todLampMul *= (1.0f + todEval.darkness * std::clamp(settings.tod.lampnight, 0.0f, 2.0f) * 2.0f);
                if (l.nightOnly)
                    todLampMul *= std::clamp((todEval.darkness - 0.15f) / 0.50f, 0.0f, 1.0f);
            }
            else if (l.nightOnly)
            {
                todLampMul = 0.0f;
            }
            if (weatherEval.lightningFlash > 0.001f) // FEAT-T12: optional storm lamp flash
                todLampMul += weatherEval.lightningFlash * 0.5f;
            u.lampColor[i][3] = l.intensity * flickerMul * animMul * todLampMul;
            u.lampGlow[i][0] = std::max(l.glow, 0.0f) * (l.nightOnly ? todLampMul : 1.0f);
            u.lampGlow[i][1] = std::max(l.glowSize, 1.0f);
            u.lampGlow[i][2] = 0.0f;
            u.lampGlow[i][3] = 0.0f;
            // FEAT-T1: direction & shape parameters
            constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
            float dx = 0.0f, dy = -1.0f, dz = 0.0f;
            if (resolvedLamps[i].hasDir)
            {
                dx = resolvedLamps[i].dir[0];
                dy = resolvedLamps[i].dir[1];
                dz = resolvedLamps[i].dir[2];
            }
            else
            {
                const float yawRad = l.yaw * kDegToRad;
                const float pitchRad = std::clamp(l.pitch, -89.9f, 89.9f) * kDegToRad;
                const float cp = std::cos(pitchRad);
                dx = cp * std::sin(yawRad);
                dy = std::sin(pitchRad);
                dz = cp * std::cos(yawRad);
                const float dLen = std::sqrt(dx * dx + dy * dy + dz * dz);
                if (dLen > 1e-6f) { dx /= dLen; dy /= dLen; dz /= dLen; }
                else { dx = 0.0f; dy = -1.0f; dz = 0.0f; }
            }
            const int lType = std::clamp(l.type, static_cast<int>(kLampPoint), static_cast<int>(kLampRect));
            const float soft = std::clamp(l.softness, 0.01f, 1.0f);
            u.lampDir[i][0] = dx;
            u.lampDir[i][1] = dy;
            u.lampDir[i][2] = dz;
            u.lampDir[i][3] = static_cast<float>(lType);
            if (lType == kLampCone)
            {
                const float halfRad = std::clamp(l.coneAngle, 2.0f, 175.0f) * 0.5f * kDegToRad;
                const float innerRad = halfRad * (1.0f - soft);
                u.lampShape[i][0] = std::cos(halfRad);
                u.lampShape[i][1] = std::cos(innerRad);
                u.lampShape[i][2] = soft;
                u.lampShape[i][3] = halfRad;
            }
            else if (lType == kLampRect)
            {
                u.lampShape[i][0] = std::max(l.width, 1.0f);
                u.lampShape[i][1] = std::max(l.height, 1.0f);
                u.lampShape[i][2] = soft;
                u.lampShape[i][3] = 0.0f;
            }
            else
            {
                u.lampShape[i][0] = 0.0f;
                u.lampShape[i][1] = 0.0f;
                u.lampShape[i][2] = soft;
                u.lampShape[i][3] = 0.0f;
            }
        }
    }
    { // FEAT-BEAM FEAT-BEAMDRAFT
        uint32_t nBeams = 0u;
        const uint32_t maxSaved = (hasDraft && lampSnap.beamDraft.editIndex < 0)
                                      ? (kRdMaxBeams - 1u)
                                      : kRdMaxBeams;
        auto writeBeam = [&](uint32_t slot, const RdBeam &inB, const float *overrideTarget = nullptr) { // FEAT-BEAM FEAT-BEAMSUN
            RdBeam b = inB;
            if (b.fromSun && u.sunDir[3] > 0.5f && u.sunDir[1] > 0.05f)
            {
                const float tx = overrideTarget ? overrideTarget[0] : (b.pos[0] + b.dir[0] * b.length);
                const float ty = overrideTarget ? overrideTarget[1] : (b.pos[1] + b.dir[1] * b.length);
                const float tz = overrideTarget ? overrideTarget[2] : (b.pos[2] + b.dir[2] * b.length);
                b.pos[0] = tx + u.sunDir[0] * 20000.0f;
                b.pos[1] = ty + u.sunDir[1] * 20000.0f;
                b.pos[2] = tz + u.sunDir[2] * 20000.0f;
                b.dir[0] = -u.sunDir[0];
                b.dir[1] = -u.sunDir[1];
                b.dir[2] = -u.sunDir[2];
                b.length = 20000.0f;
            }
            u.beamPosLen[slot][0] = b.pos[0];
            u.beamPosLen[slot][1] = b.pos[1];
            u.beamPosLen[slot][2] = b.pos[2];
            u.beamPosLen[slot][3] = b.length;
            u.beamDirWidth[slot][0] = b.dir[0];
            u.beamDirWidth[slot][1] = b.dir[1];
            u.beamDirWidth[slot][2] = b.dir[2];
            u.beamDirWidth[slot][3] = b.width;
            u.beamColor[slot][0] = b.color[0];
            u.beamColor[slot][1] = b.color[1];
            u.beamColor[slot][2] = b.color[2];
            u.beamColor[slot][3] = b.intensity;
            u.beamExtra[slot][0] = b.spread;
            u.beamExtra[slot][1] = b.fromSun ? 1.0f : 0.0f; // FEAT-BEAMSUN
        };
        if (lampSnap.showBeams)
        {
            for (size_t i = 0; i < lampSnap.beams.size() && nBeams < maxSaved; ++i)
            {
                if (hasDraft && static_cast<int>(i) == lampSnap.beamDraft.editIndex)
                    continue;
                if (lampSnap.beams[i].fromSun && !(u.sunDir[3] > 0.5f && u.sunDir[1] > 0.05f))
                    continue;
                writeBeam(nBeams++, lampSnap.beams[i]);
            }
            // FEAT-T1 FEAT-T4: optional visible beam for cone lamps (static + attached)
            for (uint32_t i = 0; i < nLamps && nBeams < maxSaved; ++i)
            {
                const RdLamp &l = resolvedLamps[i].lamp;
                if (l.type != kLampCone || !l.showBeam)
                    continue;
                RdBeam cb;
                cb.pos[0] = u.lampPosRadius[i][0];
                cb.pos[1] = u.lampPosRadius[i][1];
                cb.pos[2] = u.lampPosRadius[i][2];
                cb.dir[0] = u.lampDir[i][0];
                cb.dir[1] = u.lampDir[i][1];
                cb.dir[2] = u.lampDir[i][2];
                cb.length = std::max(l.radius, 1.0f);
                cb.width = std::max(4.0f, l.glowSize * 0.5f);
                const float halfRad = std::clamp(l.coneAngle, 2.0f, 140.0f) * 0.5f * (3.14159265358979323846f / 180.0f);
                cb.spread = std::max(0.0f, std::tan(halfRad) * cb.length / cb.width);
                cb.color[0] = u.lampColor[i][0];
                cb.color[1] = u.lampColor[i][1];
                cb.color[2] = u.lampColor[i][2];
                cb.intensity = u.lampColor[i][3] * 0.25f;
                writeBeam(nBeams++, cb);
            }
        }
        int draftSlot = -1;
        if (hasDraft && nBeams < kRdMaxBeams)
        {
            draftSlot = static_cast<int>(nBeams);
            const RdBeam db = rdBeamFromDraft(lampSnap.beamDraft);
            writeBeam(nBeams++, db, lampSnap.beamDraft.target);
            u.beamDraftSrc[0] = u.beamPosLen[draftSlot][0];
            u.beamDraftSrc[1] = u.beamPosLen[draftSlot][1];
            u.beamDraftSrc[2] = u.beamPosLen[draftSlot][2];
            u.beamDraftSrc[3] = lampSnap.beamDraft.fromSun ? 2.0f : 1.0f; // FEAT-BEAMSUN
            u.beamDraftDst[0] = lampSnap.beamDraft.target[0];
            u.beamDraftDst[1] = lampSnap.beamDraft.target[1];
            u.beamDraftDst[2] = lampSnap.beamDraft.target[2];
            u.beamDraftDst[3] = static_cast<float>(lampSnap.beamDraft.fromSun ? 1 : lampSnap.beamDraft.selectedHandle);
            u.beamDraftParam[0] = u.beamPosLen[draftSlot][3];
            u.beamDraftParam[1] = db.width;
            u.beamDraftParam[2] = db.spread;
            u.beamDraftParam[3] = lampSnap.beamDraft.stopAtTarget ? 1.0f : 0.0f;
        }
        u.beamInfo[0] = static_cast<float>(nBeams);
        u.beamInfo[1] = static_cast<float>(lampSnap.selectedBeam);
        u.beamInfo[2] = static_cast<float>(draftSlot);
        u.beamInfo[3] = 0.0f;
    }
    { // FEAT-MIST
        const uint32_t nPuffs = settings.mist.on
                                    ? std::min<uint32_t>(static_cast<uint32_t>(lampSnap.puffs.size()), kRdMaxPuffs)
                                    : 0u;
        u.mistInfo[0] = static_cast<float>(nPuffs);
        u.mistInfo[1] = fxTime;
        u.mistInfo[2] = std::clamp(settings.mist.wisp, 0.0f, 1.0f);
        u.mistInfo[3] = std::clamp(settings.mist.steps, 4.0f, 16.0f);
        const float ang = settings.mist.angle * (3.14159265358979323846f / 180.0f);
        static std::chrono::steady_clock::time_point s_mistPrevT; // FIX-WINDPHASE
        static bool s_hasMistPrevT = false;
        static double s_mistOffX = 0.0, s_mistOffZ = 0.0;
        const auto mistNowT = std::chrono::steady_clock::now();
        double mistDt = s_hasMistPrevT ? std::chrono::duration<double>(mistNowT - s_mistPrevT).count() : 0.0;
        s_mistPrevT = mistNowT;
        s_hasMistPrevT = true;
        mistDt = std::clamp(mistDt, 0.0, 0.1);
        s_mistOffX += static_cast<double>(std::cos(ang)) * static_cast<double>(settings.mist.speed) * mistDt;
        s_mistOffZ += static_cast<double>(std::sin(ang)) * static_cast<double>(settings.mist.speed) * mistDt;
        constexpr double kMistWrap = 614400.0;
        s_mistOffX = std::fmod(s_mistOffX, kMistWrap);
        if (s_mistOffX < 0.0) s_mistOffX += kMistWrap;
        s_mistOffZ = std::fmod(s_mistOffZ, kMistWrap);
        if (s_mistOffZ < 0.0) s_mistOffZ += kMistWrap;
        u.mistDrift[0] = static_cast<float>(s_mistOffX);
        u.mistDrift[1] = 0.0f;
        u.mistDrift[2] = static_cast<float>(s_mistOffZ);
        u.mistDrift[3] = std::clamp(settings.mist.breath, 0.0f, 1.0f);
        for (uint32_t i = 0; i < nPuffs; ++i)
        {
            const RdPuff &pf = lampSnap.puffs[i];
            u.mistPosR[i][0] = pf.pos[0];
            u.mistPosR[i][1] = pf.pos[1];
            u.mistPosR[i][2] = pf.pos[2];
            u.mistPosR[i][3] = std::max(pf.radius, 1.0f);
            u.mistColH[i][0] = pf.color[0];
            u.mistColH[i][1] = pf.color[1];
            u.mistColH[i][2] = pf.color[2];
            u.mistColH[i][3] = std::max(pf.height, 1.0f);
            u.mistDens[i >> 2][i & 3u] = std::clamp(pf.density, 0.0f, 1.0f);
        }
    }
    if (!enhEnsureEffects())
    {
        if (outGap) *outGap = kFxGapOther; // FIX-SCN17
        return false;
    }
    enhEnsureGlossStage(stage); // FEAT-T14
    perfHudWriteTimestamp(VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, kPerfTsFx0); // FEAT-PERFHUD

    if (s_loggedStage != stage)
    {
        s_loggedStage = stage;
        ps2xSafeLog("[enh] effects on stage=%s\n", stage.c_str());
    }
    if (ps2xReadyLogEnabled()) // PROBE-T100
    {
        static uint64_t s_readyEnhSeq = 0;
        const uint64_t rseq = ps2xReadyStageSeq();
        if (rseq != 0 && rseq != s_readyEnhSeq)
        {
            s_readyEnhSeq = rseq;
            ps2xReadyLog(stage.c_str(), "ready", "item=effects_on");
        }
    }

    perfHudWriteTimestamp(VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, kPerfTsShadow0); // FEAT-PERFHUD
    s_enh.fx.lastHasSun = (u.sunDir[3] > 0.5f); // FEAT-T104
    s_enh.fx.lastSunStage = stage; // FEAT-T104
    if ((u.shadow[0] > 0.0f || settings.fogv.on || debugView == 6) && u.sunDir[3] > 0.5f) // FEAT-SCN4 FIX-SCN14 FIX-SCN16 FEAT-VOLFOG
    {
        const float camFwd[3] = {frame.camera[0 * 4 + 3], frame.camera[1 * 4 + 3], frame.camera[2 * 4 + 3]}; // FEAT-SCN10
        sceneryUpdateSunMap(u.camPos, camFwd, u.sunDir); // FEAT-SCN4 FIX-SCN14
        sceneryUpdateFarMap(u.camPos, u.sunDir); // FIX-SCN14
        sceneryUpdateCharMap(u.camPos, camFwd, u.sunDir, frame.camera); // FEAT-SCN10
    }
    scenerySunUniforms(u.sunFromWorld, u.scenery); // FEAT-SCN4
    sceneryCharUniforms(u.charFromWorld, u.charScenery); // FEAT-SCN10
    sceneryFarUniforms(u.farFromWorld, u.farScenery); // FIX-SCN14
    sceneryCharFarUniforms(u.charFarFromWorld, u.charFarScenery); // FIX-SCN16
    u.enhExtra[0] = ps2xSceneryShadowBias(); // FIX-SCN16
    u.enhExtra[1] = (debugView == 6) ? 1.0f : 0.0f; // FIX-SCN16

    // FEAT-BOUNCE: retire old SSBOs safely after frames in flight and upload new bake once
    for (size_t ri = 0; ri < s_enh.fx.bounceRetired.size();)
    {
        if (s_enh.fx.bounceRetired[ri].framesLeft > 1u)
        {
            s_enh.fx.bounceRetired[ri].framesLeft--;
            ++ri;
        }
        else
        {
            enhDestroyBuffer(s_enh.fx.bounceRetired[ri].buf);
            s_enh.fx.bounceRetired.erase(s_enh.fx.bounceRetired.begin() + static_cast<ptrdiff_t>(ri));
        }
    }
    const std::shared_ptr<const RdBounceGrid> bounceGrid = ps2xBounceCurrent();
    if (!bounceGrid || bounceGrid->probes.empty())
    {
        if (s_enh.fx.bounceBuf.buffer != VK_NULL_HANDLE)
        {
            s_enh.fx.bounceRetired.push_back({s_enh.fx.bounceBuf, s_vk.framesInFlight});
            s_enh.fx.bounceBuf = BufferCopy{};
            s_enh.fx.bounceUploadedGen = 0;
        }
        u.bounceOriginCell[3] = 0.0f;
        u.bounceCounts[3] = (debugView == 7) ? 1.0f : 0.0f;
    }
    else
    {
        if (bounceGrid->generation != s_enh.fx.bounceUploadedGen)
        {
            const VkDeviceSize bytes = static_cast<VkDeviceSize>(bounceGrid->probes.size()) * sizeof(float);
            BufferCopy newBuf{};
            if (createHostBuffer(bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, newBuf))
            {
                if (newBuf.mapped)
                    std::memcpy(newBuf.mapped, bounceGrid->probes.data(), static_cast<size_t>(bytes));
                if (s_enh.fx.bounceBuf.buffer != VK_NULL_HANDLE)
                    s_enh.fx.bounceRetired.push_back({s_enh.fx.bounceBuf, s_vk.framesInFlight});
                s_enh.fx.bounceBuf = newBuf;
                s_enh.fx.bounceUploadedGen = bounceGrid->generation;
            }
        }
        if (s_enh.fx.bounceBuf.buffer != VK_NULL_HANDLE)
        {
            u.bounceOriginCell[0] = bounceGrid->origin[0];
            u.bounceOriginCell[1] = bounceGrid->origin[1];
            u.bounceOriginCell[2] = bounceGrid->origin[2];
            u.bounceOriginCell[3] = bounceGrid->cell;
            u.bounceCounts[0] = static_cast<float>(bounceGrid->nx);
            u.bounceCounts[1] = static_cast<float>(bounceGrid->ny);
            u.bounceCounts[2] = static_cast<float>(bounceGrid->nz);
        }
        u.bounceCounts[3] = (debugView == 7) ? 1.0f : 0.0f;
    }

    // FEAT-BOUNCE2: ~1s fade when a new bake arrives or bounce.on toggles
    if (s_enh.fx.bounceStage != stage)
    {
        s_enh.fx.bounceStage = stage;
        s_enh.fx.bounceFade = 0.0f;
        s_enh.fx.bounceFadeGen = 0;
        s_enh.fx.bounceHasFadeTime = false;
    }
    const auto bounceNow = std::chrono::steady_clock::now();
    float bounceDt = 0.016f;
    if (s_enh.fx.bounceHasFadeTime)
        bounceDt = std::clamp(std::chrono::duration<float>(bounceNow - s_enh.fx.bounceFadeTime).count(), 0.0f, 0.1f);
    s_enh.fx.bounceFadeTime = bounceNow;
    s_enh.fx.bounceHasFadeTime = true;
    if (bounceGrid && !bounceGrid->probes.empty() && bounceGrid->generation != s_enh.fx.bounceFadeGen)
    {
        s_enh.fx.bounceFadeGen = bounceGrid->generation;
        s_enh.fx.bounceFade = 0.0f;
    }
    const bool bounceActive = settings.bounce.on && (s_enh.fx.bounceBuf.buffer != VK_NULL_HANDLE) && (u.bounceOriginCell[3] > 0.0f);
    const float bounceTarget = bounceActive ? 1.0f : 0.0f;
    if (s_enh.fx.bounceFade < bounceTarget)
        s_enh.fx.bounceFade = std::min(bounceTarget, s_enh.fx.bounceFade + bounceDt);
    else if (s_enh.fx.bounceFade > bounceTarget)
        s_enh.fx.bounceFade = std::max(bounceTarget, s_enh.fx.bounceFade - bounceDt);
    u.bounceParams[0] = settings.bounce.strength;
    u.bounceParams[1] = settings.bounce.sat;
    u.bounceParams[2] = settings.bounce.sky;
    u.bounceParams[3] = s_enh.fx.bounceFade;
    // FEAT-RELIEF2: ~0.5s fade when relief.on toggles
    if (s_enh.fx.reliefStage != stage)
    {
        s_enh.fx.reliefStage = stage;
        s_enh.fx.reliefFade = 0.0f;
        s_enh.fx.reliefHasFadeTime = false;
    }
    const auto relNow = std::chrono::steady_clock::now();
    float relDt = 0.016f;
    if (s_enh.fx.reliefHasFadeTime)
        relDt = std::clamp(std::chrono::duration<float>(relNow - s_enh.fx.reliefFadeTime).count(), 0.0f, 0.1f);
    s_enh.fx.reliefFadeTime = relNow;
    s_enh.fx.reliefHasFadeTime = true;
    const float relTarget = settings.relief.on ? 1.0f : 0.0f;
    if (s_enh.fx.reliefFade < relTarget)
        s_enh.fx.reliefFade = std::min(relTarget, s_enh.fx.reliefFade + relDt * 2.0f);
    else if (s_enh.fx.reliefFade > relTarget)
        s_enh.fx.reliefFade = std::max(relTarget, s_enh.fx.reliefFade - relDt * 2.0f);
    u.reliefExtra[0] = (debugView == 8) ? 1.0f : 0.0f; // FEAT-RELIEF
    u.reliefExtra[1] = s_enh.fx.reliefFade; // FEAT-RELIEF2
    u.reliefParams[0] = settings.relief.strength; // FEAT-RELIEF2
    u.reliefParams[1] = settings.relief.cavity; // FEAT-RELIEF2
    const VkDescriptorBufferInfo bounceInfo{
        (s_enh.fx.bounceBuf.buffer != VK_NULL_HANDLE) ? s_enh.fx.bounceBuf.buffer : s_enh.fx.bounceDummyBuf.buffer,
        0, VK_WHOLE_SIZE};

    const VkDescriptorImageInfo sunImg{scenerySunSampler(), scenerySunView(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL}; // FEAT-SCN4
    const VkDescriptorImageInfo charImg{scenerySunSampler(), sceneryCharView(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL}; // FEAT-SCN10
    const VkDescriptorImageInfo farImg{scenerySunSampler(), sceneryFarView(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL}; // FIX-SCN14
    const VkDescriptorImageInfo charFarImg{scenerySunSampler(), sceneryCharFarView(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL}; // FIX-SCN16

    VkImageView shistOutView = s_enh.fx.shistView[0]; // FIX-SCN22
    const bool useShist = ps2xSceneryShadowHistory() && (u.shadow[0] > 0.0f || debugView == 6) &&
                          u.sunDir[3] > 0.5f && (u.scenery[0] > 0.5f || u.farScenery[0] > 0.5f);
    if (useShist)
    {
        shistOutView = enhRunShadowHist(u, stage, sunImg, farImg);
        u.enhExtra[2] = 1.0f;
    }
    else
    {
        s_enh.fx.shistValid = false;
        u.enhExtra[2] = 0.0f;
    }
    perfHudWriteTimestamp(VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, kPerfTsShadow1); // FEAT-PERFHUD
    const VkSampler nearest = getOrCreateSampler(SamplerKey{rdgfx::TextureFilter::Nearest, rdgfx::TextureFilter::Nearest,
                                                            rdgfx::TextureWrap::Clamp, rdgfx::TextureWrap::Clamp});
    const VkDescriptorImageInfo shistImg{nearest, shistOutView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};

    VkImageView fogVolView = s_enh.fx.fogVolView; // FEAT-VOLFOG
    VkImageView fogLightEndView = s_enh.fx.fogLightView[0];
    VkImageView fogVolNonHazeView = s_enh.fx.fogVolNonHazeView; // FEAT-VOLFOG2
    { // FEAT-T8: fog resolution & steps
        static constexpr float kFroxW[4] = {240.0f, 160.0f, 120.0f, 320.0f};
        static constexpr float kFroxH[4] = {135.0f, 90.0f, 68.0f, 180.0f};
        const int rIdx = std::clamp(settings.fogv.res, 0, 3);
        u.fogvRes[0] = kFroxW[rIdx];
        u.fogvRes[1] = kFroxH[rIdx];
        u.fogvRes[2] = static_cast<float>(std::clamp(settings.fogv.steps, 8, 64));
        u.fogvRes[3] = 0.0f;
    }
    if (settings.fogv.on)
    {
        perfHudWriteTimestamp(VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, kPerfTsFog0); // FEAT-T8
        enhRunVolFog(u, settings, lampSnap, stage, sunImg, farImg, fogVolView, fogLightEndView, fogVolNonHazeView);
        perfHudWriteTimestamp(VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, kPerfTsFog1); // FEAT-T8
    }
    else
    {
        s_enh.fx.fogValid = false;
        if (!s_enh.fx.fogVolInit)
        {
            imageBarrier(s_vk.cmd, s_enh.fx.fogVolImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                         VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                         VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            s_enh.fx.fogVolInit = true;
        }
        if (!s_enh.fx.fogLightInit[0])
        {
            imageBarrier(s_vk.cmd, s_enh.fx.fogLightImg[0], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                         VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                         VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            s_enh.fx.fogLightInit[0] = true;
        }
        if (!s_enh.fx.fogVolNonHazeInit)
        {
            imageBarrier(s_vk.cmd, s_enh.fx.fogVolNonHazeImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                         VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                         VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            s_enh.fx.fogVolNonHazeInit = true;
        }
        if (!s_enh.fx.fogLightNonHazeInit[0])
        {
            imageBarrier(s_vk.cmd, s_enh.fx.fogLightNonHazeImg[0], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                         VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                         VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            s_enh.fx.fogLightNonHazeInit[0] = true;
        }
    }
    const VkDescriptorImageInfo fogVolImg{nearest, fogVolView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo fogLightEndImg{nearest, fogLightEndView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo fogVolNhImg{nearest, fogVolNonHazeView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkImageView relView = (reliefView() != VK_NULL_HANDLE) ? reliefView() : s_enh.grassMaskView; // FEAT-RELIEF
    const VkDescriptorImageInfo relImg{nearest, relView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-RELIEF
    const VkImageView relGeoView = (reliefGeoView() != VK_NULL_HANDLE) ? reliefGeoView() : s_enh.grassMaskView; // FEAT-RELIEF2
    const VkDescriptorImageInfo relGeoImg{nearest, relGeoView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-RELIEF2
    const VkSampler linear = getOrCreateSampler(SamplerKey{rdgfx::TextureFilter::Linear, rdgfx::TextureFilter::Linear, // FEAT-T15
                                                           rdgfx::TextureWrap::Clamp, rdgfx::TextureWrap::Clamp});

    float wCauBounds[4] = {0.0f, 0.0f, 1.0f, 1.0f}; // FEAT-T7
    float wCauBaseY = 0.0f;
    VkImageView whView = VK_NULL_HANDLE, wshView = VK_NULL_HANDLE, wspView = VK_NULL_HANDLE, wwvView = VK_NULL_HANDLE;
    VkSampler wRepSampler = VK_NULL_HANDLE;
    const bool hasWaterCau = settings.water.on && settings.water.caustout > 0.0f &&
                             waterGetCausticsInfo(wCauBounds, wCauBaseY, whView, wshView, wspView, wwvView, wRepSampler);
    if (hasWaterCau)
    {
        for (int k = 0; k < 4; ++k) u.waterCauBounds[k] = wCauBounds[k];
        u.waterCauParam[0] = std::clamp(settings.water.caustout, 0.0f, 2.0f);
        u.waterCauParam[1] = std::max(settings.water.cauheight, 1.0f);
        u.waterCauParam[2] = std::max(settings.water.caureach, 1.0f);
        u.waterCauParam[3] = std::max(settings.water.causcale, 0.1f);
        u.waterCauExtra[0] = wCauBaseY + settings.water.offset;
        u.waterCauExtra[1] = fxTime;
        u.waterCauExtra[2] = 1.0f;
        u.waterCauExtra[3] = settings.water.offset;
    }
    else
    {
        u.waterCauParam[0] = 0.0f;
        u.waterCauExtra[2] = 0.0f;
        whView = s_enh.grassMaskView;
        wshView = s_enh.grassMaskView;
        wspView = s_enh.grassMaskView;
        wwvView = s_enh.grassMaskView;
        wRepSampler = linear;
    }
    const VkDescriptorImageInfo wHeightInfo{nearest, whView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo wShoreInfo{nearest, wshView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo wSparkleInfo{wRepSampler, wspView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo wWaveInfo{wRepSampler, wwvView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};

    u.cloudsInfo[0] = settings.clouds.on ? 1.0f : 0.0f; // FEAT-T9
    u.todSky[0] = todEval.darkness; // FEAT-T10
    u.todSky[1] = todEval.twilight;
    u.todSky[2] = fxTime;
    u.todSky[3] = todEval.active ? 1.0f : 0.0f;
    u.todMoonDir[0] = todEval.moonDir[0];
    u.todMoonDir[1] = todEval.moonDir[1];
    u.todMoonDir[2] = todEval.moonDir[2];
    u.todMoonDir[3] = todEval.moonlight;
    const float wDirRad = settings.wind.angle * (3.14159265358979323846f / 180.0f); // FEAT-T12 FEAT-T15
    u.weather0[0] = weatherEval.rainAmt;
    u.weather0[1] = weatherEval.windAmt;
    u.weather0[2] = weatherEval.wetAmt;
    u.weather0[3] = weatherEval.lightningFlash;
    u.weather1[0] = fxTime;
    u.weather1[1] = std::cos(wDirRad);
    u.weather1[2] = std::sin(wDirRad);
    u.weather1[3] = 0.0f;
    if (settings.clouds.on)
        enhRunClouds(u, settings, fxTime);
    const VkDescriptorImageInfo cloudsImgInfo{linear, s_enh.fx.cloudsView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-T9

    float gtOriginX = 0.0f, gtOriginZ = 0.0f; // FEAT-T13
    uint32_t gtActiveIdx = 0u;
    if (settings.ground.type > 0)
        enhRunGroundTrail(settings, gtOriginX, gtOriginZ, gtActiveIdx);
    u.ground0[0] = static_cast<float>(settings.ground.type);
    u.ground0[1] = std::max(settings.ground.depth, 0.0f);
    u.ground0[2] = std::max(settings.ground.sparkle, 0.0f);
    u.ground0[3] = fxTime;
    u.ground1[0] = gtOriginX;
    u.ground1[1] = gtOriginZ;
    u.ground1[2] = 600.0f;
    u.ground1[3] = 1.0f / static_cast<float>(EnhFx::kGroundTrailSize);
    u.groundMask[0] = settings.ground.masklum;
    u.groundMask[1] = settings.ground.masksat;
    u.groundMask[2] = settings.ground.maskhue;
    u.groundMask[3] = 0.0f;
    const VkDescriptorImageInfo groundTrailImgInfo{linear, s_enh.fx.groundTrailView[gtActiveIdx], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-T13

    enhUploadGlossIfNeeded(); // FEAT-T14
    u.ref0[0] = settings.ref.on ? std::max(settings.ref.strength, 0.0f) : 0.0f;
    u.ref0[1] = std::clamp(settings.ref.fresnel, 0.0f, 1.0f);
    u.ref0[2] = static_cast<float>(std::clamp(settings.ref.steps, 4, 32));
    u.ref0[3] = std::clamp(settings.ref.rough, 0.0f, 1.0f);
    u.ref1[0] = std::clamp(settings.ref.wetdark, 0.0f, 1.0f);
    u.ref1[1] = (debugView == 12) ? 1.0f : 0.0f;
    u.ref1[2] = 0.0f;
    u.ref1[3] = 0.0f;
    {
        std::lock_guard<std::mutex> lock(s_glossMutex);
        u.glossBounds[0] = s_glossMinX;
        u.glossBounds[1] = s_glossMinZ;
        u.glossBounds[2] = s_glossSpanX;
        u.glossBounds[3] = s_glossSpanZ;
    }
    const VkDescriptorImageInfo glossImgInfo{linear, s_enh.fx.glossView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-T14
    const VkImageView addMaskReadView = enhRunAddMask(settings.dark.on, useMsaa); // FEAT-T111
    const VkDescriptorImageInfo addMaskImgInfo{nearest, (addMaskReadView != VK_NULL_HANDLE) ? addMaskReadView : s_enh.grassMaskView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-T111

    VkWriteDescriptorSet mapWrites[19]{}; // FEAT-SCN4 FEAT-SCN10 FIX-SCN14 FIX-SCN16 FIX-SCN22 FEAT-VOLFOG FEAT-VOLFOG2 FEAT-BOUNCE FEAT-RELIEF FEAT-RELIEF2 FEAT-T7 FEAT-T9 FEAT-T13 FEAT-T14 FEAT-T111
    mapWrites[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    mapWrites[0].dstSet = s_enh.fx.sets[s_vk.curFrame];
    mapWrites[0].dstBinding = 7;
    mapWrites[0].descriptorCount = 1;
    mapWrites[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    mapWrites[0].pImageInfo = &sunImg;
    mapWrites[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    mapWrites[1].dstSet = s_enh.fx.sets[s_vk.curFrame];
    mapWrites[1].dstBinding = 8;
    mapWrites[1].descriptorCount = 1;
    mapWrites[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    mapWrites[1].pImageInfo = &charImg;
    mapWrites[2].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    mapWrites[2].dstSet = s_enh.fx.sets[s_vk.curFrame];
    mapWrites[2].dstBinding = 9;
    mapWrites[2].descriptorCount = 1;
    mapWrites[2].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    mapWrites[2].pImageInfo = &farImg;
    mapWrites[3].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    mapWrites[3].dstSet = s_enh.fx.sets[s_vk.curFrame];
    mapWrites[3].dstBinding = 10;
    mapWrites[3].descriptorCount = 1;
    mapWrites[3].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    mapWrites[3].pImageInfo = &charFarImg;
    mapWrites[4].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    mapWrites[4].dstSet = s_enh.fx.sets[s_vk.curFrame];
    mapWrites[4].dstBinding = 11;
    mapWrites[4].descriptorCount = 1;
    mapWrites[4].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    mapWrites[4].pImageInfo = &shistImg;
    mapWrites[5].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    mapWrites[5].dstSet = s_enh.fx.sets[s_vk.curFrame];
    mapWrites[5].dstBinding = 14;
    mapWrites[5].descriptorCount = 1;
    mapWrites[5].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    mapWrites[5].pImageInfo = &fogVolImg;
    mapWrites[6].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    mapWrites[6].dstSet = s_enh.fx.sets[s_vk.curFrame];
    mapWrites[6].dstBinding = 15;
    mapWrites[6].descriptorCount = 1;
    mapWrites[6].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    mapWrites[6].pImageInfo = &fogLightEndImg;
    mapWrites[7].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    mapWrites[7].dstSet = s_enh.fx.sets[s_vk.curFrame];
    mapWrites[7].dstBinding = 16;
    mapWrites[7].descriptorCount = 1;
    mapWrites[7].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    mapWrites[7].pImageInfo = &fogVolNhImg;
    mapWrites[8].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET; // FEAT-BOUNCE
    mapWrites[8].dstSet = s_enh.fx.sets[s_vk.curFrame];
    mapWrites[8].dstBinding = 17;
    mapWrites[8].descriptorCount = 1;
    mapWrites[8].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    mapWrites[8].pBufferInfo = &bounceInfo;
    mapWrites[9].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET; // FEAT-RELIEF
    mapWrites[9].dstSet = s_enh.fx.sets[s_vk.curFrame];
    mapWrites[9].dstBinding = 18;
    mapWrites[9].descriptorCount = 1;
    mapWrites[9].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    mapWrites[9].pImageInfo = &relImg;
    mapWrites[10].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET; // FEAT-RELIEF2
    mapWrites[10].dstSet = s_enh.fx.sets[s_vk.curFrame];
    mapWrites[10].dstBinding = 19;
    mapWrites[10].descriptorCount = 1;
    mapWrites[10].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    mapWrites[10].pImageInfo = &relGeoImg;
    mapWrites[11] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_enh.fx.sets[s_vk.curFrame], 20, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &wHeightInfo, nullptr, nullptr}; // FEAT-T7
    mapWrites[12] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_enh.fx.sets[s_vk.curFrame], 21, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &wShoreInfo, nullptr, nullptr}; // FEAT-T7
    mapWrites[13] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_enh.fx.sets[s_vk.curFrame], 22, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &wSparkleInfo, nullptr, nullptr}; // FEAT-T7
    mapWrites[14] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_enh.fx.sets[s_vk.curFrame], 23, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &wWaveInfo, nullptr, nullptr}; // FEAT-T7
    mapWrites[15] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_enh.fx.sets[s_vk.curFrame], 24, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &cloudsImgInfo, nullptr, nullptr}; // FEAT-T9
    mapWrites[16] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_enh.fx.sets[s_vk.curFrame], 25, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &groundTrailImgInfo, nullptr, nullptr}; // FEAT-T13
    mapWrites[17] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_enh.fx.sets[s_vk.curFrame], 26, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &glossImgInfo, nullptr, nullptr}; // FEAT-T14
    mapWrites[18] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_enh.fx.sets[s_vk.curFrame], 27, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &addMaskImgInfo, nullptr, nullptr}; // FEAT-T111
    vkUpdateDescriptorSets(s_vk.device, 19, mapWrites, 0, nullptr); // FEAT-SCN4 FEAT-SCN10 FIX-SCN14 FIX-SCN16 FIX-SCN22 FEAT-VOLFOG FEAT-VOLFOG2 FEAT-BOUNCE FEAT-RELIEF FEAT-RELIEF2 FEAT-T7 FEAT-T9 FEAT-T13 FEAT-T14 FEAT-T111

    enhBuildChain();
    if (settings.shafts.on && u.shafts[1] > 0.0f) // FIX-ATMO2: diagnostic log for lightShafts()
    {
        static auto s_shaftLast = std::chrono::steady_clock::now();
        static bool s_shaftHasLog = false;
        const auto nowSh = std::chrono::steady_clock::now();
        if (!s_shaftHasLog || std::chrono::duration_cast<std::chrono::seconds>(nowSh - s_shaftLast).count() >= 1)
        {
            s_shaftHasLog = true;
            s_shaftLast = nowSh;
            float clip[4]{};
            for (int r = 0; r < 4; ++r)
                clip[r] = u.clipFromWorld[0 * 4 + r] * u.sunDir[0] +
                          u.clipFromWorld[1 * 4 + r] * u.sunDir[1] +
                          u.clipFromWorld[2 * 4 + r] * u.sunDir[2];
            const float ndcX = (clip[3] > 1e-6f) ? (clip[0] / clip[3]) : 0.0f;
            const float ndcY = (clip[3] > 1e-6f) ? (clip[1] / clip[3]) : 0.0f;
            const float ndcLen = std::sqrt(ndcX * ndcX + ndcY * ndcY);
            const float t = std::clamp((ndcLen - 1.0f) / 1.5f, 0.0f, 1.0f);
            const float visible = (clip[3] > 1e-6f) ? (1.0f - t * t * (3.0f - 2.0f * t)) : 0.0f;
            ps2xSafeLog("[shafts] clipw=%.4f ndc=%.3f,%.3f visible=%.3f str=%.3f len=%.3f decay=%.3f sundir=%.3f,%.3f,%.3f\n",
                        clip[3], ndcX, ndcY, visible, u.shafts[1], u.shafts[2], u.shafts[3],
                        u.sunDir[0], u.sunDir[1], u.sunDir[2]);
        }
    }
    if (u.bloom[0] > 0.0f) // FIX-ATMO2
    {
        perfHudWriteTimestamp(VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, kPerfTsBloom0); // FEAT-PERFHUD
        enhRunBloom(u);
        perfHudWriteTimestamp(VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, kPerfTsBloom1); // FEAT-PERFHUD
    }
    enhUploadUniforms(u);
    enhDrawWithDepth(s_enh.fx.pipeline, s_enh.fx.pipeLayout, s_enh.fx.sets[s_vk.curFrame], nullptr, useMsaa);
    perfHudWriteTimestamp(VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, kPerfTsFx1); // FEAT-PERFHUD
    if (outGap) // FIX-SCN17
        *outGap = (u.scenery[0] > 0.5f || u.farScenery[0] > 0.5f) ? kFxGapFx : kFxGapNoShadowMap;
    return true;
}

bool enhEnsureGrassPipeline() // FEAT-GRASS FEAT-GRASSSOFT
{
    const bool useMsaa = (s_vk.msaaSamples > VK_SAMPLE_COUNT_1_BIT);
    if (s_grass.pipeline != VK_NULL_HANDLE && s_grass.samples == s_vk.msaaSamples)
        return true;
    if (s_grass.pipeline != VK_NULL_HANDLE)
    {
        vkDestroyPipeline(s_vk.device, s_grass.pipeline, nullptr);
        s_grass.pipeline = VK_NULL_HANDLE;
    }
    if (s_grass.descSetLayout == VK_NULL_HANDLE) // FEAT-GRASSLOOK FEAT-GRASSPUSH
    {
        const VkDescriptorSetLayoutBinding b[2]{
            {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr},
        };
        VkDescriptorSetLayoutCreateInfo dslci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        dslci.bindingCount = 2;
        dslci.pBindings = b;
        if (vkCreateDescriptorSetLayout(s_vk.device, &dslci, nullptr, &s_grass.descSetLayout) != VK_SUCCESS)
            return false;
    }
    if (s_grass.descPool == VK_NULL_HANDLE) // FEAT-GRASSLOOK FEAT-GRASSPUSH
    {
        const uint32_t maxSets = std::max(s_vk.framesInFlight, 4u);
        const VkDescriptorPoolSize ps[2]{
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, maxSets},
            {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, maxSets},
        };
        VkDescriptorPoolCreateInfo dpci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        dpci.maxSets = maxSets;
        dpci.poolSizeCount = 2;
        dpci.pPoolSizes = ps;
        if (vkCreateDescriptorPool(s_vk.device, &dpci, nullptr, &s_grass.descPool) != VK_SUCCESS)
            return false;
    }
    if (s_grass.pipeLayout == VK_NULL_HANDLE)
    {
        const VkPushConstantRange pcr{VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(GrassPush)};
        VkPipelineLayoutCreateInfo plci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        plci.setLayoutCount = 1;
        plci.pSetLayouts = &s_grass.descSetLayout;
        plci.pushConstantRangeCount = 1;
        plci.pPushConstantRanges = &pcr;
        if (vkCreatePipelineLayout(s_vk.device, &plci, nullptr, &s_grass.pipeLayout) != VK_SUCCESS)
            return false;
    }

    const std::filesystem::path shaderDir = getExeDir() / "shaders";
    const VkShaderModule vert = createShaderModuleFromFile(shaderDir / (useMsaa ? "grass_ms.vert.spv" : "grass.vert.spv"));
    const VkShaderModule frag = createShaderModuleFromFile(shaderDir / "grass.frag.spv");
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

        const VkVertexInputBindingDescription bind{0, sizeof(RdGrassBlade), VK_VERTEX_INPUT_RATE_INSTANCE};
        const VkVertexInputAttributeDescription attrs[6]{
            {0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(RdGrassBlade, posH)},
            {1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(RdGrassBlade, normYaw)},
            {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(RdGrassBlade, colorBend)},
            {3, 0, VK_FORMAT_R32_SFLOAT, offsetof(RdGrassBlade, phase)},
            {4, 0, VK_FORMAT_R8G8B8A8_UNORM, offsetof(RdGrassBlade, groundRgba)},
            {5, 0, VK_FORMAT_R8G8B8A8_UNORM, offsetof(RdGrassBlade, presetRgba)}, // FEAT-GRASSPRESET
        };
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vi.vertexBindingDescriptionCount = 1;
        vi.pVertexBindingDescriptions = &bind;
        vi.vertexAttributeDescriptionCount = 6;
        vi.pVertexAttributeDescriptions = attrs;

        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;

        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount = 1;
        vp.scissorCount = 1;

        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL;
        rs.cullMode = VK_CULL_MODE_NONE;
        rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        rs.lineWidth = 1.0f;

        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = s_vk.msaaSamples;
        ms.alphaToCoverageEnable = VK_TRUE; // FEAT-GRASSSOFT

        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        ds.depthTestEnable = VK_TRUE;
        ds.depthWriteEnable = VK_TRUE;
        ds.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;

        VkPipelineColorBlendAttachmentState cbAtt{};
        cbAtt.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                               VK_COLOR_COMPONENT_B_BIT; // FEAT-GRASSSOFT: RGB only
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount = 1;
        cb.pAttachments = &cbAtt;

        const VkDynamicState dynStates[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, nullptr, 0, 2, dynStates};

        const VkFormat colorFmt = VK_FORMAT_R8G8B8A8_UNORM;
        VkPipelineRenderingCreateInfo rend{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, nullptr, 0, 1, &colorFmt,
                                           VK_FORMAT_D32_SFLOAT, VK_FORMAT_UNDEFINED};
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
        gpci.layout = s_grass.pipeLayout;
        ok = (vkCreateGraphicsPipelines(s_vk.device, VK_NULL_HANDLE, 1, &gpci, nullptr, &s_grass.pipeline) == VK_SUCCESS);
    }
    if (vert != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, vert, nullptr);
    if (frag != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, frag, nullptr);
    if (ok)
        s_grass.samples = s_vk.msaaSamples;
    return ok;
}

void enhDrawGrass(const RdEnhanceFrame &frame) // FEAT-GRASS
{
    s_grass.lastDrawnBatches.clear(); // FEAT-GRASSMASK
    s_grass.lastDrewGrass = false;
    const RdEnhanceSettings settings = ps2xEnhanceSettings();
    if (!settings.grass.on || settings.grass.density <= 0.0f)
    {
        ps2xPerfHudSetGrassBlades(0);
        return;
    }
    const RdLampSnapshot lampSnap = ps2xLampsSnapshot();
    if (lampSnap.grassStrokes.empty())
    {
        ps2xPerfHudSetGrassBlades(0);
        return;
    }
    uint64_t scnGen = 0;
    const std::shared_ptr<const RdScenery> scn = ps2xSceneryCurrent(scnGen);
    const RdGrassField *field = nullptr;
    ps2xGrassBuildIfNeeded(lampSnap.grassStrokes, lampSnap.grassGen, settings.grass.density, scn, scnGen, field);
    if (!field || field->blades.empty() || field->batches.empty())
    {
        ps2xPerfHudSetGrassBlades(0);
        return;
    }

    double m[4][4], inv[4][4];
    if (!enhBuildMatrices(frame, m, inv) || !(std::fabs(inv[3][2]) > 0.0) ||
        !(s_vk.enh3dViewport.width >= 1.0f) || !(s_vk.enh3dViewport.height >= 1.0f))
    {
        ps2xPerfHudSetGrassBlades(0);
        return;
    }
    if (!enhEnsureGrassPipeline())
    {
        ps2xPerfHudSetGrassBlades(0);
        return;
    }

    const uint32_t fi = (s_vk.curFrame < s_vk.framesInFlight) ? s_vk.curFrame : 0u;
    if (s_grass.frameBufs.size() != s_vk.framesInFlight)
        s_grass.frameBufs.resize(s_vk.framesInFlight);
    GrassFrameBuf &fb = s_grass.frameBufs[fi];
    const uint32_t needBlades = static_cast<uint32_t>(field->blades.size());
    if (fb.capacity < needBlades)
    {
        enhDestroyBuffer(fb.buf);
        const uint32_t newCap = needBlades; // FEAT-GRASSSOFT: size instance buffer to need
        if (!createHostBuffer(static_cast<VkDeviceSize>(newCap) * sizeof(RdGrassBlade),
                              VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, fb.buf))
        {
            fb.capacity = 0;
            ps2xPerfHudSetGrassBlades(0);
            return;
        }
        fb.capacity = newCap;
        fb.builtVersion = 0;
    }
    if (fb.builtVersion != field->version)
    {
        std::memcpy(fb.buf.mapped, field->blades.data(), static_cast<size_t>(needBlades) * sizeof(RdGrassBlade));
        fb.builtVersion = field->version;
    }

    if (fb.ubo.buffer == VK_NULL_HANDLE) // FEAT-GRASSLOOK
    {
        if (!createHostBuffer(sizeof(GrassUniforms), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, fb.ubo))
        {
            ps2xPerfHudSetGrassBlades(0);
            return;
        }
    }
    const VkDeviceSize pushBytes = static_cast<VkDeviceSize>(kRdGrassPushGridSize) * kRdGrassPushGridSize * sizeof(RdGrassPushCell); // FEAT-GRASSPUSH
    if (fb.pushBuf.buffer == VK_NULL_HANDLE) // FEAT-GRASSPUSH
    {
        if (!createHostBuffer(pushBytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, fb.pushBuf))
        {
            ps2xPerfHudSetGrassBlades(0);
            return;
        }
    }
    if (fb.descSet == VK_NULL_HANDLE) // FEAT-GRASSLOOK
    {
        VkDescriptorSetAllocateInfo dsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        dsai.descriptorPool = s_grass.descPool;
        dsai.descriptorSetCount = 1;
        dsai.pSetLayouts = &s_grass.descSetLayout;
        if (vkAllocateDescriptorSets(s_vk.device, &dsai, &fb.descSet) != VK_SUCCESS)
        {
            ps2xPerfHudSetGrassBlades(0);
            return;
        }
    }
    { // FEAT-GRASSLOOK FEAT-GRASSPUSH: keep ubo and push field descriptors current
        const VkDescriptorBufferInfo dbi{fb.ubo.buffer, 0, sizeof(GrassUniforms)};
        const VkDescriptorBufferInfo pbi{fb.pushBuf.buffer, 0, pushBytes};
        const VkWriteDescriptorSet wds[2]{
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, fb.descSet, 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &dbi, nullptr},
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, fb.descSet, 1, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &pbi, nullptr},
        };
        vkUpdateDescriptorSets(s_vk.device, 2, wds, 0, nullptr);
    }

    const float camPos[3] = {
        static_cast<float>(inv[0][2] / inv[3][2]),
        static_cast<float>(inv[1][2] / inv[3][2]),
        static_cast<float>(inv[2][2] / inv[3][2])};

    static const auto s_grassT0 = std::chrono::steady_clock::now(); // FEAT-GRASSLOOK
    const auto grassNowT = std::chrono::steady_clock::now();
    const double grassSec = std::chrono::duration<double>(grassNowT - s_grassT0).count();
    static std::chrono::steady_clock::time_point s_grassPrevT; // FIX-WINDPHASE FEAT-WIND2
    static bool s_hasGrassPrevT = false;
    static double s_broadOffX = 0.0, s_broadOffZ = 0.0;
    static double s_ripOffX = 0.0, s_ripOffZ = 0.0;
    static double s_turbOffX = 0.0, s_turbOffZ = 0.0;
    double grassDt = s_hasGrassPrevT ? std::chrono::duration<double>(grassNowT - s_grassPrevT).count() : 0.0;
    s_grassPrevT = grassNowT;
    s_hasGrassPrevT = true;
    grassDt = std::clamp(grassDt, 0.0, 0.1);

    float pushOriginX = 0.0f, pushOriginZ = 0.0f; // FEAT-GRASSPUSH
    bool pushEnabled = false;
    ps2xGrassStepPushField(camPos[0], camPos[1], camPos[2],
                           static_cast<float>(grassDt),
                           !field->blades.empty(),
                           settings.grass.pushStrength,
                           settings.grass.pushReach,
                           settings.grass.pushSpeed,
                           settings.grass.pushWobble,
                           static_cast<RdGrassPushCell *>(fb.pushBuf.mapped),
                           pushOriginX, pushOriginZ, pushEnabled);
    const float wAng = settings.wind.angle * (3.14159265358979323846f / 180.0f);
    const double gustSize = static_cast<double>(std::clamp(settings.wind.gustSize, 200.0f, 4000.0f));
    const double wrapBroad = 256.0 * gustSize;
    const double wrapRip = 256.0 * (gustSize * 0.28);
    constexpr double kWrapTurb = 256.0 * 180.0;
    auto wrapOffset = [](double v, double period) -> double {
        v = std::fmod(v, period);
        return (v < 0.0) ? (v + period) : v;
    };
    const double wSpd = static_cast<double>(settings.wind.speed);
    s_broadOffX = wrapOffset(s_broadOffX + static_cast<double>(std::cos(wAng)) * wSpd * grassDt, wrapBroad);
    s_broadOffZ = wrapOffset(s_broadOffZ + static_cast<double>(std::sin(wAng)) * wSpd * grassDt, wrapBroad);
    s_ripOffX = wrapOffset(s_ripOffX + static_cast<double>(std::cos(wAng + 0.35f)) * (wSpd * 1.7) * grassDt, wrapRip);
    s_ripOffZ = wrapOffset(s_ripOffZ + static_cast<double>(std::sin(wAng + 0.35f)) * (wSpd * 1.7) * grassDt, wrapRip);
    const double tSpd = wSpd * 0.35 + 15.0;
    s_turbOffX = wrapOffset(s_turbOffX + static_cast<double>(std::cos(wAng - 0.6f)) * tSpd * grassDt, kWrapTurb);
    s_turbOffZ = wrapOffset(s_turbOffZ + static_cast<double>(std::sin(wAng - 0.6f)) * tSpd * grassDt, kWrapTurb);

    const float maxDist = std::max(settings.grass.distance, 100.0f);
    const VkViewport vp = s_vk.enh3dViewport;
    const float invTW = (s_vk.targetW > 0) ? (1.0f / static_cast<float>(s_vk.targetW)) : 1.0f;
    const float invTH = (s_vk.targetH > 0) ? (1.0f / static_cast<float>(s_vk.targetH)) : 1.0f;

    GrassUniforms gu{};
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r)
        {
            gu.clipFromWorld[c * 4 + r] = static_cast<float>(m[r][c]);
            gu.worldFromClip[c * 4 + r] = static_cast<float>(inv[r][c]); // FIX-GRASSBLEED
        }
    gu.camPos[0] = camPos[0];
    gu.camPos[1] = camPos[1];
    gu.camPos[2] = camPos[2];
    gu.camPos[3] = static_cast<float>(std::fmod(grassSec, 10000.0));

    float sunDir[3]{}, sunCam[3]{};
    if (ps2xRdSunLastDir(sunDir, sunCam))
    {
        gu.sunDir[0] = sunDir[0]; gu.sunDir[1] = sunDir[1]; gu.sunDir[2] = sunDir[2]; gu.sunDir[3] = 1.0f;
    }
    gu.sunColor[0] = settings.light.sun[0];
    gu.sunColor[1] = settings.light.sun[1];
    gu.sunColor[2] = settings.light.sun[2];
    gu.look[0] = settings.grass.shine;
    gu.look[1] = settings.grass.gloss;
    gu.look[2] = settings.grass.translucency;
    gu.look[3] = settings.grass.rootBlend;
    const int grassWType = ps2xWeatherEffectiveType(settings.weather.allow); // FEAT-T12
    const float grassWInt = ps2xWeatherEffectiveIntensity(settings.weather.allow);
    const bool grassWindBoost = (grassWType == 3 || grassWType == 4) && grassWInt > 0.001f;
    gu.wind[0] = settings.wind.strength * (grassWindBoost ? (1.0f + 0.85f * grassWInt) : 1.0f);
    gu.wind[1] = settings.wind.speed * (grassWindBoost ? (1.0f + 0.75f * grassWInt) : 1.0f);
    gu.wind[2] = wAng;
    gu.wind[3] = settings.wind.gust;
    gu.extra[0] = settings.grass.tipBright;
    gu.extra[1] = std::clamp(settings.wind.softness, 0.0f, 1.0f); // FEAT-WIND2
    gu.extra[2] = static_cast<float>(gustSize);                    // FEAT-WIND2
    gu.extra[3] = maxDist;                                         // FEAT-GRASSSOFT
    gu.viewportUv[0] = vp.x * invTW;                               // FEAT-GRASSSOFT
    gu.viewportUv[1] = vp.y * invTH;
    gu.viewportUv[2] = vp.width * invTW;
    gu.viewportUv[3] = vp.height * invTH;
    gu.windOff[0] = static_cast<float>(s_broadOffX);               // FEAT-WIND2
    gu.windOff[1] = static_cast<float>(s_broadOffZ);
    gu.windOff[2] = static_cast<float>(s_ripOffX);
    gu.windOff[3] = static_cast<float>(s_ripOffZ);
    gu.windOff2[0] = static_cast<float>(s_turbOffX);
    gu.windOff2[1] = static_cast<float>(s_turbOffZ);
    gu.windOff2[2] = std::clamp(settings.wind.lull, 0.0f, 0.8f);
    gu.pushGrid[0] = pushOriginX; // FEAT-GRASSPUSH
    gu.pushGrid[1] = pushOriginZ;
    gu.pushGrid[2] = kRdGrassPushCellSize;
    gu.pushGrid[3] = pushEnabled ? 1.0f : 0.0f;
    std::memcpy(fb.ubo.mapped, &gu, sizeof(GrassUniforms));

    GrassPush push{};

    // Extract 6 frustum planes from clipFromWorld (row-major m[row][col])
    float planes[6][4]{};
    for (int i = 0; i < 4; ++i)
    {
        planes[0][i] = static_cast<float>(m[3][i] + m[0][i]); // left
        planes[1][i] = static_cast<float>(m[3][i] - m[0][i]); // right
        planes[2][i] = static_cast<float>(m[3][i] + m[1][i]); // bottom
        planes[3][i] = static_cast<float>(m[3][i] - m[1][i]); // top
        planes[4][i] = static_cast<float>(m[3][i] + m[2][i]); // near
        planes[5][i] = static_cast<float>(m[3][i] - m[2][i]); // far
    }
    for (int p = 0; p < 6; ++p)
    {
        const float l = std::sqrt(planes[p][0] * planes[p][0] + planes[p][1] * planes[p][1] + planes[p][2] * planes[p][2]);
        if (l > 1e-6f)
            for (int i = 0; i < 4; ++i) planes[p][i] /= l;
    }

    // FEAT-GRASSTEX: grass no longer renders or samples the hidden ground picture
    const bool useMsaa = (s_vk.msaaSamples > VK_SAMPLE_COUNT_1_BIT && s_vk.resolveImage != VK_NULL_HANDLE);

    VkRenderingAttachmentInfo colorAtt{};
    colorAtt.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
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
    VkRenderingAttachmentInfo depthAtt{};
    depthAtt.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    depthAtt.imageView = s_vk.depthView;
    depthAtt.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    depthAtt.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    depthAtt.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo ri{};
    ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    ri.renderArea = {{0, 0}, {s_vk.targetW, s_vk.targetH}};
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &colorAtt;
    ri.pDepthAttachment = &depthAtt;

    vkCmdBeginRendering(s_vk.cmd, &ri);
    const VkRect2D sc{{std::max(0, static_cast<int32_t>(vp.x)), std::max(0, static_cast<int32_t>(vp.y))},
                      {static_cast<uint32_t>(std::max(1.0f, vp.width)), static_cast<uint32_t>(std::max(1.0f, vp.height))}};
    vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_grass.pipeline);
    vkCmdBindDescriptorSets(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_grass.pipeLayout, 0, 1, &fb.descSet, 0, nullptr);
    vkCmdSetViewport(s_vk.cmd, 0, 1, &vp);
    vkCmdSetScissor(s_vk.cmd, 0, 1, &sc);
    const VkDeviceSize vbOff = 0;
    vkCmdBindVertexBuffers(s_vk.cmd, 0, 1, &fb.buf.buffer, &vbOff);

    int totalDrawn = 0;
    for (const RdGrassBatch &b : field->batches)
    {
        const float dx = b.center[0] - camPos[0];
        const float dy = b.center[1] - camPos[1];
        const float dz = b.center[2] - camPos[2];
        const float dist = std::sqrt(dx * dx + dy * dy + dz * dz) - b.radius;
        if (dist > maxDist)
            continue;
        bool visible = true;
        for (int p = 0; p < 6; ++p)
        {
            if (planes[p][0] * b.center[0] + planes[p][1] * b.center[1] + planes[p][2] * b.center[2] + planes[p][3] < -b.radius)
            {
                visible = false;
                break;
            }
        }
        if (!visible)
            continue;

        float frac = 1.0f;
        if (dist > 0.4f * maxDist)
        {
            const float t = std::clamp((dist - 0.4f * maxDist) / (0.6f * maxDist), 0.0f, 1.0f);
            frac = 1.0f - 0.9f * t;
        }
        const uint32_t drawCount = std::max(1u, static_cast<uint32_t>(static_cast<float>(b.bladeCount) * frac));
        const uint32_t vtxCount = (b.preset == kGrassPresetMeadow) ? 8u : 16u; // FEAT-GRASSSOFT
        push.widthScale = 1.0f / std::sqrt(std::max(frac, 0.1f));
        vkCmdPushConstants(s_vk.cmd, s_grass.pipeLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(push), &push);
        vkCmdDraw(s_vk.cmd, vtxCount, drawCount, 0u, b.firstBlade);
        s_grass.lastDrawnBatches.push_back(GrassMaskBatch{b.firstBlade, drawCount, push.widthScale, b.preset}); // FEAT-GRASSMASK FEAT-GRASSSOFT
        totalDrawn += static_cast<int>(drawCount);
    }
    vkCmdEndRendering(s_vk.cmd);

    s_grass.lastFrameIdx = fi; // FEAT-GRASSMASK
    s_grass.lastDrewGrass = (totalDrawn > 0);
    invalidateCommandBufferState();
    ps2xPerfHudSetGrassBlades(totalDrawn);
}

bool enhEnsureGrassMaskPipeline() // FEAT-GRASSMASK
{
    const bool useMsaa = (s_vk.msaaSamples > VK_SAMPLE_COUNT_1_BIT);
    if (s_grass.maskPipeline != VK_NULL_HANDLE && s_grass.maskMsaa == useMsaa)
        return true;
    if (s_grass.maskPipeline != VK_NULL_HANDLE)
    {
        vkDestroyPipeline(s_vk.device, s_grass.maskPipeline, nullptr);
        s_grass.maskPipeline = VK_NULL_HANDLE;
    }
    if (s_grass.maskDescSetLayout == VK_NULL_HANDLE)
    {
        VkDescriptorSetLayoutBinding b{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        VkDescriptorSetLayoutCreateInfo dslci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        dslci.bindingCount = 1;
        dslci.pBindings = &b;
        if (vkCreateDescriptorSetLayout(s_vk.device, &dslci, nullptr, &s_grass.maskDescSetLayout) != VK_SUCCESS)
            return false;
    }
    if (s_grass.maskDescPool == VK_NULL_HANDLE)
    {
        VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1u};
        VkDescriptorPoolCreateInfo dpci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        dpci.maxSets = 1u;
        dpci.poolSizeCount = 1u;
        dpci.pPoolSizes = &ps;
        if (vkCreateDescriptorPool(s_vk.device, &dpci, nullptr, &s_grass.maskDescPool) != VK_SUCCESS)
            return false;
    }
    if (s_grass.maskDescSet == VK_NULL_HANDLE)
    {
        VkDescriptorSetAllocateInfo dsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        dsai.descriptorPool = s_grass.maskDescPool;
        dsai.descriptorSetCount = 1u;
        dsai.pSetLayouts = &s_grass.maskDescSetLayout;
        if (vkAllocateDescriptorSets(s_vk.device, &dsai, &s_grass.maskDescSet) != VK_SUCCESS)
            return false;
    }
    const VkSampler nearest = getOrCreateSampler(SamplerKey{rdgfx::TextureFilter::Nearest, rdgfx::TextureFilter::Nearest,
                                                            rdgfx::TextureWrap::Clamp, rdgfx::TextureWrap::Clamp});
    if (nearest == VK_NULL_HANDLE || s_vk.depthView == VK_NULL_HANDLE)
        return false;
    const VkDescriptorImageInfo dImg{nearest, s_vk.depthView, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet wds{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    wds.dstSet = s_grass.maskDescSet;
    wds.dstBinding = 0;
    wds.descriptorCount = 1;
    wds.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    wds.pImageInfo = &dImg;
    vkUpdateDescriptorSets(s_vk.device, 1, &wds, 0, nullptr);

    if (s_grass.maskPipeLayout == VK_NULL_HANDLE)
    {
        const VkDescriptorSetLayout setLayouts[2] = {s_grass.descSetLayout, s_grass.maskDescSetLayout};
        const VkPushConstantRange pcr{VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(GrassPush)};
        VkPipelineLayoutCreateInfo plci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        plci.setLayoutCount = 2;
        plci.pSetLayouts = setLayouts;
        plci.pushConstantRangeCount = 1;
        plci.pPushConstantRanges = &pcr;
        if (vkCreatePipelineLayout(s_vk.device, &plci, nullptr, &s_grass.maskPipeLayout) != VK_SUCCESS)
            return false;
    }

    const std::filesystem::path shaderDir = getExeDir() / "shaders";
    const VkShaderModule vert = createShaderModuleFromFile(shaderDir / (useMsaa ? "grass_ms.vert.spv" : "grass.vert.spv")); // FEAT-GRASSSOFT
    const VkShaderModule frag = createShaderModuleFromFile(shaderDir / (useMsaa ? "grass_mask_ms.frag.spv" : "grass_mask.frag.spv"));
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

        const VkVertexInputBindingDescription bind{0, sizeof(RdGrassBlade), VK_VERTEX_INPUT_RATE_INSTANCE};
        const VkVertexInputAttributeDescription attrs[6]{
            {0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(RdGrassBlade, posH)},
            {1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(RdGrassBlade, normYaw)},
            {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(RdGrassBlade, colorBend)},
            {3, 0, VK_FORMAT_R32_SFLOAT, offsetof(RdGrassBlade, phase)},
            {4, 0, VK_FORMAT_R8G8B8A8_UNORM, offsetof(RdGrassBlade, groundRgba)},
            {5, 0, VK_FORMAT_R8G8B8A8_UNORM, offsetof(RdGrassBlade, presetRgba)},
        };
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vi.vertexBindingDescriptionCount = 1;
        vi.pVertexBindingDescriptions = &bind;
        vi.vertexAttributeDescriptionCount = 6;
        vi.pVertexAttributeDescriptions = attrs;

        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;

        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount = 1;
        vp.scissorCount = 1;

        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL;
        rs.cullMode = VK_CULL_MODE_NONE;
        rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        rs.lineWidth = 1.0f;

        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        ds.depthTestEnable = VK_FALSE;
        ds.depthWriteEnable = VK_FALSE;

        VkPipelineColorBlendAttachmentState cbAtt{};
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
        gpci.layout = s_grass.maskPipeLayout;
        ok = (vkCreateGraphicsPipelines(s_vk.device, VK_NULL_HANDLE, 1, &gpci, nullptr, &s_grass.maskPipeline) == VK_SUCCESS);
    }
    if (vert != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, vert, nullptr);
    if (frag != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, frag, nullptr);
    if (ok)
        s_grass.maskMsaa = useMsaa;
    return ok;
}

void enhDrawGrassMask(bool skipGrassForSample) // FEAT-GRASSMASK
{
    if (s_enh.grassMaskImage == VK_NULL_HANDLE)
        return;

    const bool drawMask = !skipGrassForSample && s_grass.lastDrewGrass && !s_grass.lastDrawnBatches.empty() &&
                          s_grass.lastFrameIdx < s_grass.frameBufs.size() && enhEnsureGrassMaskPipeline();
    if (!drawMask)
    {
        imageBarrier(s_vk.cmd, s_enh.grassMaskImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     s_enh.grassMaskLayout, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        const VkClearColorValue zero{};
        const VkImageSubresourceRange sub{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdClearColorImage(s_vk.cmd, s_enh.grassMaskImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &sub);
        imageBarrier(s_vk.cmd, s_enh.grassMaskImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        s_enh.grassMaskLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        return;
    }

    const VkPipelineStageFlags2 depthStages = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                                              VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    imageBarrier(s_vk.cmd, s_vk.depthImage, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                 depthStages, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 s_vk.depthLayout, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
    s_vk.depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;

    imageBarrier(s_vk.cmd, s_enh.grassMaskImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 s_enh.grassMaskLayout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    s_enh.grassMaskLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    VkRenderingAttachmentInfo colorAtt{};
    colorAtt.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colorAtt.imageView = s_enh.grassMaskView;
    colorAtt.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colorAtt.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    colorAtt.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    colorAtt.clearValue.color = {{0.0f, 0.0f, 0.0f, 0.0f}};

    VkRenderingInfo ri{};
    ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    ri.renderArea = {{0, 0}, {s_vk.targetW, s_vk.targetH}};
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &colorAtt;

    const GrassFrameBuf &fb = s_grass.frameBufs[s_grass.lastFrameIdx];
    const VkViewport vp = s_vk.enh3dViewport;
    const VkRect2D sc{{std::max(0, static_cast<int32_t>(vp.x)), std::max(0, static_cast<int32_t>(vp.y))},
                      {static_cast<uint32_t>(std::max(1.0f, vp.width)), static_cast<uint32_t>(std::max(1.0f, vp.height))}};

    vkCmdBeginRendering(s_vk.cmd, &ri);
    vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_grass.maskPipeline);
    const VkDescriptorSet sets[2] = {fb.descSet, s_grass.maskDescSet};
    vkCmdBindDescriptorSets(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_grass.maskPipeLayout, 0, 2, sets, 0, nullptr);
    vkCmdSetViewport(s_vk.cmd, 0, 1, &vp);
    vkCmdSetScissor(s_vk.cmd, 0, 1, &sc);
    const VkDeviceSize vbOff = 0;
    vkCmdBindVertexBuffers(s_vk.cmd, 0, 1, &fb.buf.buffer, &vbOff);
    for (const GrassMaskBatch &mb : s_grass.lastDrawnBatches)
    {
        GrassPush push{mb.widthScale};
        const uint32_t vtxCount = (mb.preset == kGrassPresetMeadow) ? 8u : 16u; // FEAT-GRASSSOFT
        vkCmdPushConstants(s_vk.cmd, s_grass.maskPipeLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(push), &push);
        vkCmdDraw(s_vk.cmd, vtxCount, mb.drawCount, 0u, mb.firstBlade);
    }
    vkCmdEndRendering(s_vk.cmd);

    imageBarrier(s_vk.cmd, s_vk.depthImage, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                 depthStages,
                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 s_vk.depthLayout, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    s_vk.depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    imageBarrier(s_vk.cmd, s_enh.grassMaskImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    s_enh.grassMaskLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    invalidateCommandBufferState();
}

// The Enhanced post stage. Returns whether this host frame's motion and depth were written.
bool enhStage(const RdEnhanceFrame &frame) // FEAT-FSR2: was the body of enhanceApply()
{
    if (!s_colorReadback.inFlight && !s_colorReadback.queue.empty() && ps2xEnhanceOn()) // FEAT-COLOR
    {
        s_colorReadback.active = std::move(s_colorReadback.queue.front());
        s_colorReadback.queue.erase(s_colorReadback.queue.begin());
        s_colorReadback.inFlight = true;
        s_colorReadback.recorded = false;
        s_colorReadback.frameIdx = s_vk.curFrame;
    }
    const bool skipGrassForSample = (s_colorReadback.inFlight && !s_colorReadback.recorded); // FEAT-COLOR
    // FEAT-FSR1: the inputs need only depth and the camera, so they also run with Enhanced off.
    const int view = ps2xEnhanceDebugView(); // FEAT-ENH2
    const bool motionValid = (ps2xEnhanceFgInputsOn() || view == 3) && enhGenerateMotion(frame);
    if (!ps2xEnhanceOn() && !(view == 3 && motionValid))
    {
        s_enh.fx.shistValid = false; // FIX-SCN22: reset history when effects are off
        s_enh.fx.fogValid = false;   // FEAT-VOLFOG
        return motionValid; // the picture stays as it is
    }

    if (!enhEnsureResources())
    {
        if (ps2xEnhanceOn()) enhFxGapRecord(kFxGapOther); // FIX-SCN17
        return motionValid;
    }

    // Pass restarts reset this; later draws must see the value they would see with the stage off.
    const int32_t savedAtInvert = s_vk.curAtInvert;

    const bool useMsaa = (s_vk.msaaSamples > VK_SAMPLE_COUNT_1_BIT && s_vk.resolveImage != VK_NULL_HANDLE); // FEAT-WATER2
    enhEndRendering();
    sceneryDrawClones(frame, useMsaa); // FEAT-T5: draw cloned level pieces into LOADed colour+depth
    if (!skipGrassForSample)
        enhDrawGrass(frame); // FEAT-GRASS FEAT-GRASSSOFT: draw after world pass ends into LOADed colour+depth
    if (view != 10) // FEAT-WATER2: draw water before grass mask, relief, and effects
    {
        if (s_vk.probeDumpingThisFrame) // PROBE-T63
            s_vk.probeEnhanceMarkerIdx = static_cast<int>(s_vk.probe3dDrawIdx);
        waterDraw(frame, useMsaa);
    }
    enhDrawGrassMask(skipGrassForSample); // FEAT-GRASSMASK
    { // FEAT-RELIEF FEAT-RELIEF2b FEAT-RELIEF2d
        const RdEnhanceSettings relSettings = ps2xEnhanceSettings();
        reliefDraw(frame, relSettings.relief.on || (view == 8) || (s_enh.fx.reliefFade > 0.0f), relSettings.relief.depth, relSettings.relief.distance, relSettings.relief.smooth, relSettings.relief.flat);
    }

    const VkImage srcImage = useMsaa ? s_vk.resolveImage : s_vk.colorImage;
    VkImageLayout &srcLayout = useMsaa ? s_vk.resolveLayout : s_vk.colorLayout;

    enhColorToTransferSrc(srcImage, srcLayout);

    // The previous frame may still be sampling the copy image: wait for its fragment stage.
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

    if (skipGrassForSample) // FEAT-COLOR FEAT-GRASSTEX
    {
        ColorSampleReq &req = s_colorReadback.active;

        const VkDeviceSize needBytes = static_cast<VkDeviceSize>(req.rectW) * req.rectH * 4u;
        if (needBytes > s_colorReadback.bufCap)
        {
            enhDestroyBuffer(s_colorReadback.buf);
            s_colorReadback.bufCap = 0;
            const VkDeviceSize allocBytes = std::max<VkDeviceSize>(needBytes, 4096u);
            if (createColorReadbackBuffer(allocBytes, s_colorReadback.buf, s_colorReadback.coherent))
                s_colorReadback.bufCap = allocBytes;
        }
        if (s_colorReadback.buf.buffer != VK_NULL_HANDLE && s_colorReadback.bufCap >= needBytes)
        {
            VkBufferImageCopy creg{};
            creg.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            creg.imageOffset = {req.rectX, req.rectY, 0};
            creg.imageExtent = {req.rectW, req.rectH, 1u};
            vkCmdCopyImageToBuffer(s_vk.cmd, srcImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                   s_colorReadback.buf.buffer, 1, &creg);
            s_colorReadback.recorded = true;
        }
        else
        {
            s_colorReadback.inFlight = false;
        }
    }

    EnhVerifySlot *verify = enhVerifyAcquire(); // PROBE-ENH1
    if (verify) // PROBE-ENH1
        enhCopyToBuffer(srcImage, verify->before.buffer);

    enhColorToAttachment(srcImage, srcLayout);
    enhAttachmentBarrier();

    EnhDebugPush push; // FEAT-ENH2
    EnhFxGapOutcome fxGapOutcome = kFxGapOther; // FIX-SCN17
    if (view == 3 && motionValid && enhEnsureDebugPipeline()) // FEAT-FSR1
    {
        push = EnhDebugPush{};
        push.mode[0] = view;
        enhDrawWithDepth(s_enh.dbgPipeline, s_enh.dbgPipeLayout, s_motion.viewSet, &push, useMsaa);
    }
    else if ((view == 1 || view == 2) && enhBuildDebugPush(frame, view, push) && enhEnsureDebugPipeline()) // FEAT-ENH2
    {
        enhDrawWithDepth(s_enh.dbgPipeline, s_enh.dbgPipeLayout, s_enh.sets[s_vk.curFrame], &push, useMsaa);
    }
    else if ((view == 0 || view == 4 || view == 5 || view == 6 || view == 7 || view == 8) && enhApplyEffects(frame, useMsaa, &fxGapOutcome)) // FEAT-ENH4 FEAT-SCN2 FEAT-SCN7 FIX-SCN16 FEAT-BOUNCE FEAT-RELIEF
    {
    }
    else
    {
        // firstPassInFrame is false here, so colour and depth are LOADed and STOREd.
        ensureRenderPass(false, 0.0f, 0.0f, 0.0f, 1.0f);

        vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_enh.pipeline);
        enhSetFullViewport();
        vkCmdBindDescriptorSets(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_enh.pipeLayout, 0, 1,
                                &s_enh.sets[s_vk.curFrame], 0, nullptr);
        vkCmdDraw(s_vk.cmd, 3, 1, 0, 0);
    }
    enhEndRendering(); // FEAT-DOF1
    dofDraw(frame, useMsaa, view == 9); // FEAT-DOF1
    if (view == 10) // FEAT-WATER1
        waterDrawDebug(frame, useMsaa);
    if (ps2xEnhanceOn())
    {
        enhFxGapRecord(fxGapOutcome); // FIX-SCN17
        enhFlashTick(frame); // FIX-SCN19
    }

    if (view == 4) // FEAT-SCN2
    {
        double clipFromWorld[4][4];
        double inv[4][4];
        if (enhBuildMatrices(frame, clipFromWorld, inv))
        {
            float colMajor[16];
            for (int c = 0; c < 4; ++c)
                for (int r = 0; r < 4; ++r)
                    colMajor[c * 4 + r] = static_cast<float>(clipFromWorld[r][c]);
            sceneryDrawLines(colMajor);
        }
    }
    else if (view == 5) // FEAT-SCN7
    {
        double clipFromWorld[4][4];
        double inv[4][4];
        if (enhBuildMatrices(frame, clipFromWorld, inv))
        {
            sceneryDrawCastersDebug(frame.camera, clipFromWorld, inv, ps2xEnhanceSettings().sunDir);
        }
    }

    if (verify) // PROBE-ENH1
    {
        enhEndRendering(); // resolve again
        enhColorToTransferSrc(srcImage, srcLayout);
        enhCopyToBuffer(srcImage, verify->after.buffer);
        enhColorToAttachment(srcImage, srcLayout);
        enhMemoryBarrier(VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                         VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT);
        verify->pending = true;
        enhAttachmentBarrier();
        ensureRenderPass(false, 0.0f, 0.0f, 0.0f, 1.0f);
    }

    // Our binds replaced pipeline, descriptor set, viewport and scissor: force a rebind.
    invalidateCommandBufferState();
    s_vk.curAtInvert = savedAtInvert;
    return motionValid;
}

} // namespace

bool enhanceFgImages(RdEnhanceFgImages &out) // FEAT-FSR1
{
    out = RdEnhanceFgImages{};
    if (!s_vk.initialized || !s_motion.ready)
        return false;
    out.motionImage = (void *)s_motion.motionImage;
    out.motionView = (void *)s_motion.motionView;
    out.depthImage = (void *)s_motion.depthImage;
    out.depthView = (void *)s_motion.depthView;
    out.width = s_motion.w;
    out.height = s_motion.h;
    out.motionLayout = static_cast<int32_t>(s_motion.layout);
    out.depthLayout = static_cast<int32_t>(s_motion.layout);
    out.valid = s_motion.validFrame != 0 && s_motion.validFrame == s_vk.enhHostFrame;
    return out.valid;
}

namespace
{
// ---- FEAT-FSR2: hand the world frame to frame generation

// Camera description derived from the clip-from-world matrix M (rows 0..3, column vectors):
//   row 3 is k * forward (plus offset), so view depth d = clip.w / k with k = |row3.xyz|.
//   row 2 = A * row3 + (0,0,0,B), so depth D = A + B / (k d): near is D = 0, far is D = 1.
//   row 1 without its part along row 3 has length k * focalY; row 1 grows downwards on screen.
void enhFsrCamera(const double (&m)[4][4], const double (&inv)[4][4], double viewportH, RdFsrWorldFrame &out)
{
    double k2 = 0.0, dot03 = 0.0, dot13 = 0.0, dot23 = 0.0;
    for (int i = 0; i < 3; ++i)
    {
        k2 += m[3][i] * m[3][i];
        dot03 += m[0][i] * m[3][i];
        dot13 += m[1][i] * m[3][i];
        dot23 += m[2][i] * m[3][i];
    }
    if (!(k2 > 0.0))
        return;
    const double k = std::sqrt(k2);

    const double a = dot23 / k2;
    const double b = m[2][3] - a * m[3][3];
    const double nearZ = (a > 0.0 && b < 0.0) ? -b / (a * k) : 0.0;
    if (std::isfinite(nearZ) && nearZ > 1e-3)
    {
        double farZ = (a > 1.0) ? b / ((1.0 - a) * k) : nearZ * 1e5; // a <= 1: far plane at infinity
        if (!std::isfinite(farZ) || !(farZ > nearZ * 1.01))
            farZ = nearZ * 1e5;
        out.cameraNear = static_cast<float>(nearZ);
        out.cameraFar = static_cast<float>(farZ);
    } // else the struct's constants stay

    double right[3], down[3], rightLen = 0.0, downLen = 0.0;
    for (int i = 0; i < 3; ++i)
    {
        right[i] = m[0][i] - dot03 / k2 * m[3][i];
        down[i] = m[1][i] - dot13 / k2 * m[3][i];
        rightLen += right[i] * right[i];
        downLen += down[i] * down[i];
    }
    rightLen = std::sqrt(rightLen);
    downLen = std::sqrt(downLen);

    // The projection covers the 3D viewport; the angle is for the whole render target.
    const double focalY = downLen / k;
    if (focalY > 0.0 && std::fabs(viewportH) >= 1.0)
    {
        const double fov = 2.0 * std::atan(static_cast<double>(s_vk.targetH) / std::fabs(viewportH) / focalY);
        if (std::isfinite(fov) && fov > 0.1 && fov < 2.8)
            out.cameraFovY = static_cast<float>(fov);
    }

    for (int i = 0; i < 3; ++i)
    {
        out.cameraForward[i] = static_cast<float>(m[3][i] / k);
        out.cameraRight[i] = rightLen > 0.0 ? static_cast<float>(right[i] / rightLen) : 0.0f;
        out.cameraUp[i] = downLen > 0.0 ? static_cast<float>(-down[i] / downLen) : 0.0f;
        const double p = std::fabs(inv[3][2]) > 0.0 ? inv[i][2] / inv[3][2] : 0.0;
        out.cameraPosition[i] = std::isfinite(p) ? static_cast<float>(p) : 0.0f;
    }
}

// Called where the HUD is about to be drawn. Not calling ps2xFsrVkWorldFrame() leaves generation off
// for this present.
void enhFsrFrame(const RdEnhanceFrame &frame, bool motionValid)
{
    // A single redraw is tolerated (toggling generation stalls the GPU); more switch it off.
    static uint32_t s_redraws = 0;
    static std::string s_stage;
    s_redraws = frame.newComposition ? 0u : s_redraws + 1u;
    if (!motionValid)
    {
        ::ps2xFsrVkCount(kRdFsrSkipMotion);
        return;
    }
    if (s_redraws > 1u)
    {
        ::ps2xFsrVkCount(kRdFsrSkipRedraw);
        return;
    }

    RdFsrWorldFrame out;
    double m[4][4];
    double inv[4][4];
    if (!enhanceFgImages(out.inputs))
    {
        ::ps2xFsrVkCount(kRdFsrSkipInputs);
        return;
    }
    if (!enhBuildMatrices(frame, m, inv))
    {
        ::ps2xFsrVkCount(kRdFsrSkipMatrices);
        return;
    }
    enhFsrCamera(m, inv, s_vk.enh3dViewport.height, out);

    const std::string stage = ps2xEnhanceStageName();
    out.reset = !s_motion.historyValid || stage != s_stage;
    s_stage = stage;

    const int32_t savedAtInvert = s_vk.curAtInvert;
    enhEndRendering(); // resolves MSAA

    const bool useMsaa = (s_vk.msaaSamples > VK_SAMPLE_COUNT_1_BIT && s_vk.resolveImage != VK_NULL_HANDLE);
    const VkImage srcImage = useMsaa ? s_vk.resolveImage : s_vk.colorImage;
    VkImageLayout &srcLayout = useMsaa ? s_vk.resolveLayout : s_vk.colorLayout;
    enhColorToTransferSrc(srcImage, srcLayout);

    out.cmd = (void *)s_vk.cmd;
    out.colorImage = (void *)srcImage;
    out.colorWidth = s_vk.targetW;
    out.colorHeight = s_vk.targetH;
    ::ps2xFsrVkWorldFrame(out);

    enhColorToAttachment(srcImage, srcLayout);
    enhAttachmentBarrier();
    invalidateCommandBufferState();
    s_vk.curAtInvert = savedAtInvert;
}

// FEAT-T112: click-to-identify 3D draws + periodic additive glow measurement (only runs while checkbox is on)
void emitPickProcessFrame(const RdEnhanceFrame &frame)
{
    double clipFromWorld[4][4]{}, inv[4][4]{};
    const bool hasMat = enhBuildMatrices(frame, clipFromWorld, inv);

    // 1. Handle click-to-identify
    if (s_emitClickPending.exchange(false, std::memory_order_acquire))
    {
        float normX = 0.0f, normY = 0.0f;
        {
            std::lock_guard<std::mutex> lk(s_emitMutex);
            normX = s_emitClickNormX;
            normY = s_emitClickNormY;
        }
        const float clickPx = normX * static_cast<float>(s_vk.targetW);
        const float clickPy = normY * static_cast<float>(s_vk.targetH);

        float curDepth = 1.0f;
        int bestIdx = -1;
        float bestZ = 1.0f;

        for (size_t di = 0; di < s_vk.emitDraws.size(); ++di)
        {
            const RdVkState::EmitDrawRecord &d = s_vk.emitDraws[di];
            if (clickPx < static_cast<float>(d.sc.offset.x) ||
                clickPx >= static_cast<float>(d.sc.offset.x + static_cast<int32_t>(d.sc.extent.width)) ||
                clickPy < static_cast<float>(d.sc.offset.y) ||
                clickPy >= static_cast<float>(d.sc.offset.y + static_cast<int32_t>(d.sc.extent.height)))
                continue;

            const uint8_t *vbBase = nullptr, *ibBase = nullptr;
            size_t vbSize = 0, ibSize = 0;
            if (!emitGetDrawBuffers(d, vbBase, vbSize, ibBase, ibSize))
                continue;

            bool hitDraw = false;
            float minDrawZ = 1.0f;
            for (uint32_t ti = 0u; ti + 2u < d.count; ti += 3u)
            {
                uint32_t i0 = 0u, i1 = 0u, i2 = 0u;
                if (!emitReadIndex(d, ibBase, ibSize, ti + 0u, i0) ||
                    !emitReadIndex(d, ibBase, ibSize, ti + 1u, i1) ||
                    !emitReadIndex(d, ibBase, ibSize, ti + 2u, i2))
                    continue;
                float x0, y0, z0, nx0, ny0;
                float x1, y1, z1, nx1, ny1;
                float x2, y2, z2, nx2, ny2;
                if (!emitProjectVert(vbBase, vbSize, d.vbOffset, i0, d.pc, d.vp, x0, y0, z0, nx0, ny0) ||
                    !emitProjectVert(vbBase, vbSize, d.vbOffset, i1, d.pc, d.vp, x1, y1, z1, nx1, ny1) ||
                    !emitProjectVert(vbBase, vbSize, d.vbOffset, i2, d.pc, d.vp, x2, y2, z2, nx2, ny2))
                    continue;
                if (clickPx < std::min({x0, x1, x2}) - 0.5f || clickPx > std::max({x0, x1, x2}) + 0.5f ||
                    clickPy < std::min({y0, y1, y2}) - 0.5f || clickPy > std::max({y0, y1, y2}) + 0.5f)
                    continue;
                const float area = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0);
                if (std::fabs(area) < 1e-6f)
                    continue;
                const float invArea = 1.0f / area;
                const float w0 = ((x1 - clickPx) * (y2 - clickPy) - (y1 - clickPy) * (x2 - clickPx)) * invArea;
                const float w1 = ((x2 - clickPx) * (y0 - clickPy) - (y2 - clickPy) * (x0 - clickPx)) * invArea;
                const float w2 = 1.0f - w0 - w1;
                if (w0 < -1e-4f || w1 < -1e-4f || w2 < -1e-4f)
                    continue;
                const float triZ = w0 * z0 + w1 * z1 + w2 * z2;
                if (triZ < 0.0f || triZ > 1.0f)
                    continue;
                if (!hitDraw || triZ < minDrawZ)
                {
                    minDrawZ = triZ;
                    hitDraw = true;
                }
            }
            if (!hitDraw)
                continue;
            const bool passes = !d.depthTest || d.depthFunc == rdgfx::DepthFunc::Always || (minDrawZ <= curDepth + 1e-5f);
            if (!passes)
                continue;
            if (d.depthMask)
                curDepth = minDrawZ;
            bestIdx = static_cast<int>(di);
            bestZ = minDrawZ;
        }

        std::string resultLine;
        RdEmitClickInfo clickInfo{}; // FEAT-T115
        if (bestIdx >= 0)
        {
            const RdVkState::EmitDrawRecord &best = s_vk.emitDraws[static_cast<size_t>(bestIdx)];
            uint64_t texHash = 0ull;
            uint32_t texW = 0u, texH = 0u;
            ::ps2xRdLookupTexMeta(best.texId, texHash, texW, texH);
            clickInfo.valid = true;
            clickInfo.texHash = texHash;
            clickInfo.texW = texW;
            clickInfo.texH = texH;
            clickInfo.isAdditive = best.isAdditive;
            clickInfo.depthWrite = best.depthMask;
            const char *blendStr = best.isAdditive ? "add" : (best.blendEnable ? "alpha" : "opaque");

            float scrW = 0.0f, scrH = 0.0f, dummyC[3]{};
            bool dummyHw = false;
            emitComputeDrawStats(best, hasMat, inv, scrW, scrH, dummyC, dummyHw);

            float hitWorld[3]{};
            if (hasMat && best.vp.width > 0.0f && best.vp.height > 0.0f)
            {
                const double ndcX = (static_cast<double>(clickPx - best.vp.x) / static_cast<double>(best.vp.width)) * 2.0 - 1.0;
                const double ndcY = (static_cast<double>(clickPy - best.vp.y) / static_cast<double>(best.vp.height)) * 2.0 - 1.0;
                emitUnprojectNdc(inv, ndcX, ndcY, static_cast<double>(bestZ), hitWorld);
            }

            uint32_t sameTexDraws = 0u;
            std::string othersStr;
            uint32_t othersCount = 0u;
            for (size_t di = 0; di < s_vk.emitDraws.size(); ++di)
            {
                const RdVkState::EmitDrawRecord &other = s_vk.emitDraws[di];
                uint64_t oh = 0ull;
                uint32_t ow = 0u, oht = 0u;
                ::ps2xRdLookupTexMeta(other.texId, oh, ow, oht);
                const bool same = (texHash != 0ull) ? (oh == texHash) : (other.texId == best.texId);
                if (!same)
                    continue;
                ++sameTexDraws;
                if (static_cast<int>(di) != bestIdx && othersCount < 4u)
                {
                    float sw = 0.0f, sh = 0.0f, oc[3]{};
                    bool ohw = false;
                    if (emitComputeDrawStats(other, hasMat, inv, sw, sh, oc, ohw) && ohw)
                    {
                        char obuf[64];
                        std::snprintf(obuf, sizeof(obuf), "%s(%.1f,%.1f,%.1f)",
                                      (othersCount > 0u) ? ";" : "", oc[0], oc[1], oc[2]);
                        othersStr += obuf;
                        ++othersCount;
                    }
                }
            }
            if (othersStr.empty())
                othersStr = "none";

            char buf[512];
            std::snprintf(buf, sizeof(buf),
                          "[emit] click tex=%016llx size=%ux%u blend=%s zwrite=%d screen=%ldx%ldpx world=%.1f,%.1f,%.1f model=0 sameTexDraws=%u others=%s",
                          static_cast<unsigned long long>(texHash), texW, texH, blendStr,
                          best.depthMask ? 1 : 0,
                          std::lround(scrW), std::lround(scrH),
                          hitWorld[0], hitWorld[1], hitWorld[2],
                          sameTexDraws, othersStr.c_str());
            resultLine = buf;
        }
        else
        {
            resultLine = "[emit] click (no 3D draw under cursor)";
        }

        ps2xSafeLog("%s\n", resultLine.c_str());
        {
            std::lock_guard<std::mutex> lk(s_emitMutex);
            s_emitLastText = std::move(resultLine);
            s_emitClickInfo = clickInfo;
        }
    }

    // 2. Periodic [emitscan] of additive 3D draws grouped by texture hash
    struct EmitScanGroup
    {
        uint32_t texW = 0u, texH = 0u;
        uint32_t count = 0u;
        double sumW = 0.0, sumH = 0.0;
        float maxW = 0.0f, maxH = 0.0f;
        float maxArea = -1.0f;
        float bigCentroid[3]{};
        bool bigHasWorld = false;
    };
    struct EmitScanTrack
    {
        float prevCentroid[3]{};
        bool hasPrev = false;
        uint32_t stableFrames = 0u;
        uint64_t lastSeenFrame = 0ull;
    };
    static uint32_t s_lastGen = 0u;
    static std::unordered_map<uint64_t, EmitScanTrack> s_track;
    static std::chrono::steady_clock::time_point s_lastLog{};
    static bool s_hasLastLog = false;

    const uint32_t curGen = s_emitPickGen.load(std::memory_order_relaxed);
    if (curGen != s_lastGen)
    {
        s_track.clear();
        s_hasLastLog = false;
        s_lastGen = curGen;
    }

    std::unordered_map<uint64_t, EmitScanGroup> groups;
    for (const RdVkState::EmitDrawRecord &d : s_vk.emitDraws)
    {
        if (!d.isAdditive || d.isScreenGeo)
            continue;
        uint64_t texHash = 0ull;
        uint32_t texW = 0u, texH = 0u;
        ::ps2xRdLookupTexMeta(d.texId, texHash, texW, texH);
        float sw = 0.0f, sh = 0.0f, cen[3]{};
        bool hw = false;
        if (!emitComputeDrawStats(d, hasMat, inv, sw, sh, cen, hw))
            continue;
        EmitScanGroup &g = groups[texHash];
        if (g.count == 0u)
        {
            g.texW = texW;
            g.texH = texH;
        }
        ++g.count;
        g.sumW += sw;
        g.sumH += sh;
        g.maxW = std::max(g.maxW, sw);
        g.maxH = std::max(g.maxH, sh);
        const float area = sw * sh;
        if (area > g.maxArea)
        {
            g.maxArea = area;
            g.bigCentroid[0] = cen[0];
            g.bigCentroid[1] = cen[1];
            g.bigCentroid[2] = cen[2];
            g.bigHasWorld = hw;
        }
    }

    for (const auto &kv : groups)
    {
        const EmitScanGroup &g = kv.second;
        EmitScanTrack &tr = s_track[kv.first];
        if (tr.hasPrev && g.bigHasWorld && tr.lastSeenFrame + 1ull == s_vk.enhHostFrame)
        {
            const float dx = g.bigCentroid[0] - tr.prevCentroid[0];
            const float dy = g.bigCentroid[1] - tr.prevCentroid[1];
            const float dz = g.bigCentroid[2] - tr.prevCentroid[2];
            if (dx * dx + dy * dy + dz * dz < 1.0f)
                ++tr.stableFrames;
            else
                tr.stableFrames = 0u;
        }
        else
        {
            tr.stableFrames = 0u;
        }
        if (g.bigHasWorld)
        {
            tr.prevCentroid[0] = g.bigCentroid[0];
            tr.prevCentroid[1] = g.bigCentroid[1];
            tr.prevCentroid[2] = g.bigCentroid[2];
            tr.hasPrev = true;
        }
        tr.lastSeenFrame = s_vk.enhHostFrame;
    }

    const auto now = std::chrono::steady_clock::now();
    if (!s_hasLastLog)
    {
        s_lastLog = now;
        s_hasLastLog = true;
    }
    else if (std::chrono::duration<double>(now - s_lastLog).count() >= 2.0)
    {
        s_lastLog = now;
        for (auto it = s_track.begin(); it != s_track.end();)
        {
            if (s_vk.enhHostFrame > it->second.lastSeenFrame + 120ull)
                it = s_track.erase(it);
            else
                ++it;
        }
        std::vector<std::pair<uint64_t, EmitScanGroup>> sorted(groups.begin(), groups.end());
        std::sort(sorted.begin(), sorted.end(), [](const auto &a, const auto &b) {
            return a.second.maxArea > b.second.maxArea;
        });
        for (const auto &kv : sorted)
        {
            const EmitScanGroup &g = kv.second;
            const uint32_t stable = s_track[kv.first].stableFrames;
            const double invC = 1.0 / static_cast<double>(g.count);
            ps2xSafeLog("[emitscan] tex=%016llx size=%ux%u count=%u mean=%.0fx%.0fpx max=%.0fx%.0fpx world=%.1f,%.1f,%.1f stable=%u\n",
                        static_cast<unsigned long long>(kv.first), g.texW, g.texH, g.count,
                        g.sumW * invC, g.sumH * invC, g.maxW, g.maxH,
                        g.bigCentroid[0], g.bigCentroid[1], g.bigCentroid[2], stable);
        }
    }
}

} // namespace

void enhanceApply(const RdEnhanceFrame &frame)
{
    if (ps2xReadyLogEnabled() && ps2xReadyIsLevel()) // PROBE-T102
    {
        const double sinceMs = ps2xReadySinceEntryMs();
        if (sinceMs >= 0.0 && sinceMs <= 8000.0 && !s_vk.readySceneryInView && frame.cameraValid)
        {
            uint64_t scnGen = 0;
            const std::shared_ptr<const RdScenery> scn = ps2xSceneryCurrent(scnGen);
            double m[4][4]{}, inv[4][4]{};
            if (scn && !scn->pieces.empty() && enhBuildMatrices(frame, m, inv))
            {
                bool inView = false;
                for (const RdSceneryPiece &pc : scn->pieces)
                {
                    const size_t nv = pc.positions.size() / 3u;
                    const size_t step = std::max<size_t>(1u, nv / 32u);
                    for (size_t vi = 0; vi < nv; vi += step)
                    {
                        const float x = pc.positions[vi * 3u + 0u];
                        const float y = pc.positions[vi * 3u + 1u];
                        const float z = pc.positions[vi * 3u + 2u];
                        const double cw = m[3][0] * x + m[3][1] * y + m[3][2] * z + m[3][3];
                        if (cw <= 1e-4)
                            continue;
                        const double cx = (m[0][0] * x + m[0][1] * y + m[0][2] * z + m[0][3]) / cw;
                        const double cy = (m[1][0] * x + m[1][1] * y + m[1][2] * z + m[1][3]) / cw;
                        if (std::fabs(cx) <= 1.15 && std::fabs(cy) <= 1.15)
                        {
                            inView = true;
                            break;
                        }
                    }
                    if (inView)
                        break;
                }
                s_vk.readySceneryInView = inView;
            }
        }
    }
    { // FEAT-LIGHT1: cache this frame's worldFromNdc for game-sun direction unprojection
        double m[4][4], inv[4][4];
        if (enhBuildMatrices(frame, m, inv) && std::fabs(inv[3][2]) > 0.0)
        {
            std::memcpy(s_sun.worldFromNdc, inv, sizeof(inv));
            for (int i = 0; i < 3; ++i)
                s_sun.camPos[i] = static_cast<float>(inv[i][2] / inv[3][2]);
            s_sun.hasFrameMat = std::isfinite(s_sun.camPos[0]) && std::isfinite(s_sun.camPos[1]) && std::isfinite(s_sun.camPos[2]);
        }
        else
        {
            s_sun.hasFrameMat = false;
        }
    }
    ::ps2xFsrVkCount(kRdFsrHook); // FEAT-FSR2
    if (!s_vk.initialized || !s_vk.frameActive || s_vk.cmd == VK_NULL_HANDLE || s_vk.firstPassInFrame)
    {
        ::ps2xFsrVkCount(kRdFsrSkipNoRender); // FEAT-FSR2
        if (ps2xEnhanceOn()) enhFxGapRecord(kFxGapOther); // FIX-SCN17
        return; // not recording, or nothing rendered yet: the colour target has no content
    }

    if (s_vk.enhEmitPick) // FEAT-T112
        emitPickProcessFrame(frame);
    if (!ps2xEnhanceOn()) // FEAT-T115
    {
        s_emitActiveCount.store(0, std::memory_order_relaxed);
        s_emitCandidateCount.store(0, std::memory_order_relaxed);
    }

    const bool motionValid = enhStage(frame);
    if (::ps2xFsrVkActive()) // FEAT-FSR2
        enhFsrFrame(frame, motionValid);
}

bool enhEnsureSunFlare() // FIX-SUN1
{
    if (s_sun.ready)
        return true;
    if (s_sun.failed)
        return false;
    if (!createImageAndView(1u, 1u, VK_FORMAT_R8_UNORM, VK_SAMPLE_COUNT_1_BIT,
                            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                            VK_IMAGE_ASPECT_COLOR_BIT, s_sun.visImage, s_sun.visMem, s_sun.visView))
    {
        enhDestroySunFlare(); s_sun.failed = true; return false;
    }
    const VkDescriptorSetLayoutBinding b0{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo dsl{};
    dsl.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    dsl.bindingCount = 1;
    dsl.pBindings = &b0;
    if (vkCreateDescriptorSetLayout(s_vk.device, &dsl, nullptr, &s_sun.visSetLayout) != VK_SUCCESS ||
        vkCreateDescriptorSetLayout(s_vk.device, &dsl, nullptr, &s_sun.applySetLayout) != VK_SUCCESS)
    {
        enhDestroySunFlare(); s_sun.failed = true; return false;
    }
    const VkPushConstantRange pcr{VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(float) * 4u};
    VkPipelineLayoutCreateInfo plci{};
    plci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    plci.setLayoutCount = 1;
    plci.pSetLayouts = &s_sun.visSetLayout;
    plci.pushConstantRangeCount = 1;
    plci.pPushConstantRanges = &pcr;
    if (vkCreatePipelineLayout(s_vk.device, &plci, nullptr, &s_sun.visPipeLayout) != VK_SUCCESS)
    {
        enhDestroySunFlare(); s_sun.failed = true; return false;
    }
    plci.pSetLayouts = &s_sun.applySetLayout;
    plci.pushConstantRangeCount = 0;
    plci.pPushConstantRanges = nullptr;
    if (vkCreatePipelineLayout(s_vk.device, &plci, nullptr, &s_sun.applyPipeLayout) != VK_SUCCESS)
    {
        enhDestroySunFlare(); s_sun.failed = true; return false;
    }
    const VkDescriptorPoolSize visPool{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, std::max(1u, s_vk.framesInFlight)};
    VkDescriptorPoolCreateInfo dpci{};
    dpci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    dpci.maxSets = std::max(1u, s_vk.framesInFlight);
    dpci.poolSizeCount = 1;
    dpci.pPoolSizes = &visPool;
    if (vkCreateDescriptorPool(s_vk.device, &dpci, nullptr, &s_sun.visDescPool) != VK_SUCCESS)
    {
        enhDestroySunFlare(); s_sun.failed = true; return false;
    }
    const VkDescriptorPoolSize appPool{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1u};
    dpci.maxSets = 1u;
    dpci.pPoolSizes = &appPool;
    if (vkCreateDescriptorPool(s_vk.device, &dpci, nullptr, &s_sun.applyDescPool) != VK_SUCCESS)
    {
        enhDestroySunFlare(); s_sun.failed = true; return false;
    }
    s_sun.visSets.assign(std::max(1u, s_vk.framesInFlight), VK_NULL_HANDLE);
    for (uint32_t i = 0; i < s_sun.visSets.size(); ++i)
    {
        VkDescriptorSetAllocateInfo dsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, s_sun.visDescPool, 1u, &s_sun.visSetLayout};
        if (vkAllocateDescriptorSets(s_vk.device, &dsai, &s_sun.visSets[i]) != VK_SUCCESS)
        {
            enhDestroySunFlare(); s_sun.failed = true; return false;
        }
    }
    {
        VkDescriptorSetAllocateInfo dsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, s_sun.applyDescPool, 1u, &s_sun.applySetLayout};
        if (vkAllocateDescriptorSets(s_vk.device, &dsai, &s_sun.applySet) != VK_SUCCESS)
        {
            enhDestroySunFlare(); s_sun.failed = true; return false;
        }
        const VkSampler nearest = getOrCreateSampler(SamplerKey{rdgfx::TextureFilter::Nearest, rdgfx::TextureFilter::Nearest,
                                                                rdgfx::TextureWrap::Clamp, rdgfx::TextureWrap::Clamp});
        const VkDescriptorImageInfo img{nearest, s_sun.visView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        const VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_sun.applySet, 0, 0, 1,
                                     VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &img, nullptr, nullptr};
        vkUpdateDescriptorSets(s_vk.device, 1, &w, 0, nullptr);
    }

    const VkFormat visFmt = VK_FORMAT_R8_UNORM;
    if (!enhLoadPipeline("fx_sun_vis.frag.spv", s_sun.visPipeLayout, VK_FORMAT_UNDEFINED, s_sun.visPipeline, &visFmt, 1u))
    {
        enhDestroySunFlare(); s_sun.failed = true; return false;
    }

    // Alpha-only pipeline matching active MSAA sample count (RGB untouched).
    const std::filesystem::path shaderDir = getExeDir() / "shaders";
    const VkShaderModule vert = createShaderModuleFromFile(shaderDir / "fx_full.vert.spv");
    const VkShaderModule frag = createShaderModuleFromFile(shaderDir / "fx_sun_apply.frag.spv");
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
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, nullptr, 0, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_FALSE};
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, nullptr, 0, 1, nullptr, 1, nullptr};
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL;
        rs.cullMode = VK_CULL_MODE_NONE;
        rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        rs.lineWidth = 1.0f;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = s_vk.msaaSamples;
        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        VkPipelineColorBlendAttachmentState cbAtt{};
        cbAtt.colorWriteMask = VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount = 1;
        cb.pAttachments = &cbAtt;
        const VkDynamicState dynStates[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, nullptr, 0, 2, dynStates};
        const VkFormat colorFmt = VK_FORMAT_R8G8B8A8_UNORM;
        VkPipelineRenderingCreateInfo rend{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, nullptr, 0, 1, &colorFmt, VK_FORMAT_UNDEFINED, VK_FORMAT_UNDEFINED};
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
        gpci.layout = s_sun.applyPipeLayout;
        ok = (vkCreateGraphicsPipelines(s_vk.device, VK_NULL_HANDLE, 1, &gpci, nullptr, &s_sun.applyPipeline) == VK_SUCCESS);
    }
    if (vert != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, vert, nullptr);
    if (frag != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, frag, nullptr);
    if (!ok)
    {
        enhDestroySunFlare(); s_sun.failed = true; return false;
    }
    s_sun.ready = true;
    return true;
}

void sunSampleRect(float x0, float y0, float x1, float y1, float fbW, float fbH) // FIX-SUN1
{
    if (!s_vk.initialized || !s_vk.frameActive || s_vk.cmd == VK_NULL_HANDLE || fbW <= 0.0f || fbH <= 0.0f)
        return;

    if (s_sun.hasFrameMat && s_vk.vpW > 0 && s_vk.vpH > 0) // FEAT-LIGHT1: unproject sun rect centre -> world direction
    {
        const float cxGame = 0.5f * (x0 + x1);
        const float cyGame = 0.5f * (y0 + y1);
        const float thS = static_cast<float>(s_vk.targetH);
        const float vpTopYS = thS - static_cast<float>(s_vk.vpY + s_vk.vpH);
        const float px = static_cast<float>(s_vk.vpX) + (cxGame / fbW) * static_cast<float>(s_vk.vpW);
        const float py = vpTopYS + (cyGame / fbH) * static_cast<float>(s_vk.vpH);
        const float vpX0 = (s_vk.enh3dViewport.width >= 1.0f) ? s_vk.enh3dViewport.x : static_cast<float>(s_vk.vpX);
        const float vpY0 = (s_vk.enh3dViewport.width >= 1.0f) ? s_vk.enh3dViewport.y : vpTopYS;
        const float vpW0 = (s_vk.enh3dViewport.width >= 1.0f) ? s_vk.enh3dViewport.width : static_cast<float>(s_vk.vpW);
        const float vpH0 = (s_vk.enh3dViewport.height >= 1.0f) ? s_vk.enh3dViewport.height : static_cast<float>(s_vk.vpH);
        const double ndcX = (static_cast<double>(px - vpX0) / static_cast<double>(vpW0)) * 2.0 - 1.0;
        const double ndcY = (static_cast<double>(py - vpY0) / static_cast<double>(vpH0)) * 2.0 - 1.0;
        auto unproj = [&](double d, double out[3]) -> bool {
            double h[4]{};
            for (int r = 0; r < 4; ++r)
                h[r] = s_sun.worldFromNdc[r][0] * ndcX + s_sun.worldFromNdc[r][1] * ndcY +
                       s_sun.worldFromNdc[r][2] * d + s_sun.worldFromNdc[r][3];
            if (!(std::fabs(h[3]) > 1e-12))
                return false;
            out[0] = h[0] / h[3];
            out[1] = h[1] / h[3];
            out[2] = h[2] / h[3];
            return std::isfinite(out[0]) && std::isfinite(out[1]) && std::isfinite(out[2]);
        };
        double pNear[3]{}, pFar[3]{};
        if (unproj(0.2, pNear) && unproj(0.8, pFar))
        {
            const double dx = pFar[0] - pNear[0];
            const double dy = pFar[1] - pNear[1];
            const double dz = pFar[2] - pNear[2];
            const double len = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (len > 1e-9)
            {
                std::lock_guard<std::mutex> lock(s_sunDirMutex);
                s_sunLastDir[0] = static_cast<float>(dx / len);
                s_sunLastDir[1] = static_cast<float>(dy / len);
                s_sunLastDir[2] = static_cast<float>(dz / len);
                s_sunLastCam[0] = s_sun.camPos[0];
                s_sunLastCam[1] = s_sun.camPos[1];
                s_sunLastCam[2] = s_sun.camPos[2];
                s_sunHasLastDir = true;
            }
        }
    }

    if (!enhEnsureSunFlare())
        return;

    const int32_t savedAtInvert = s_vk.curAtInvert;
    enhEndRendering(); // resolves MSAA colorImage -> resolveImage

    const bool useMsaa = (s_vk.msaaSamples > VK_SAMPLE_COUNT_1_BIT && s_vk.resolveImage != VK_NULL_HANDLE);
    const VkImage srcImage = useMsaa ? s_vk.resolveImage : s_vk.colorImage;
    const VkImageView srcView = useMsaa ? s_vk.resolveView : s_vk.colorView;
    VkImageLayout &srcLayout = useMsaa ? s_vk.resolveLayout : s_vk.colorLayout;

    imageBarrier(s_vk.cmd, srcImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_2_TRANSFER_BIT,
                 VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 srcLayout, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    srcLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

    const VkImageLayout visOld = s_sun.visLayoutInit ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED;
    imageBarrier(s_vk.cmd, s_sun.visImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 visOld, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    s_sun.visLayoutInit = true;

    const float th = static_cast<float>(s_vk.targetH);
    const float tw = static_cast<float>(s_vk.targetW);
    const float vpTopY = th - static_cast<float>(s_vk.vpY + s_vk.vpH);
    const float vpW = static_cast<float>(s_vk.vpW);
    const float vpH = static_cast<float>(s_vk.vpH);
    const float rectUv[4] = {
        std::clamp((static_cast<float>(s_vk.vpX) + (x0 / fbW) * vpW) / tw, 0.0f, 1.0f),
        std::clamp((vpTopY + (y0 / fbH) * vpH) / th, 0.0f, 1.0f),
        std::clamp((static_cast<float>(s_vk.vpX) + (x1 / fbW) * vpW) / tw, 0.0f, 1.0f),
        std::clamp((vpTopY + (y1 / fbH) * vpH) / th, 0.0f, 1.0f)};

    const VkSampler linear = getOrCreateSampler(SamplerKey{rdgfx::TextureFilter::Linear, rdgfx::TextureFilter::Linear,
                                                           rdgfx::TextureWrap::Clamp, rdgfx::TextureWrap::Clamp});
    const VkDescriptorImageInfo srcInfo{linear, srcView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_sun.visSets[s_vk.curFrame], 0, 0, 1,
                                 VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &srcInfo, nullptr, nullptr};
    vkUpdateDescriptorSets(s_vk.device, 1, &w, 0, nullptr);

    VkRenderingAttachmentInfo att{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    att.imageView = s_sun.visView;
    att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    att.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea = {{0, 0}, {1u, 1u}};
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &att;

    const VkViewport vp{0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 1.0f};
    const VkRect2D sc{{0, 0}, {1u, 1u}};
    vkCmdBeginRendering(s_vk.cmd, &ri);
    vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_sun.visPipeline);
    vkCmdSetViewport(s_vk.cmd, 0, 1, &vp);
    vkCmdSetScissor(s_vk.cmd, 0, 1, &sc);
    vkCmdBindDescriptorSets(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_sun.visPipeLayout, 0, 1,
                            &s_sun.visSets[s_vk.curFrame], 0, nullptr);
    vkCmdPushConstants(s_vk.cmd, s_sun.visPipeLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(rectUv), rectUv);
    vkCmdDraw(s_vk.cmd, 3, 1, 0, 0);
    vkCmdEndRendering(s_vk.cmd);

    imageBarrier(s_vk.cmd, s_sun.visImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    imageBarrier(s_vk.cmd, srcImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                 VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 srcLayout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    srcLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    invalidateCommandBufferState();
    s_vk.curAtInvert = savedAtInvert;
    s_sun.visReady = true;
}

void sunApplyAlpha(bool force = false) // FIX-SUN1 // PROBE-SUN
{
    if (!s_vk.initialized || !s_vk.frameActive || s_vk.cmd == VK_NULL_HANDLE || !s_sun.ready || !s_sun.visReady)
        return;

    const int32_t savedAtInvert = s_vk.curAtInvert;
    if (force) // PROBE-SUN: PS2X_RD_SUNFLARE=force writes alpha 1.0 over viewport
    {
        enhEndRendering();
        imageBarrier(s_vk.cmd, s_sun.visImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                     VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        VkRenderingAttachmentInfo att{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        att.imageView = s_sun.visView;
        att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        att.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        att.clearValue.color.float32[0] = 1.0f;
        VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
        ri.renderArea = {{0, 0}, {1u, 1u}};
        ri.layerCount = 1;
        ri.colorAttachmentCount = 1;
        ri.pColorAttachments = &att;
        vkCmdBeginRendering(s_vk.cmd, &ri);
        vkCmdEndRendering(s_vk.cmd);
        imageBarrier(s_vk.cmd, s_sun.visImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
    ensureRenderPass(false, 0.0f, 0.0f, 0.0f, 1.0f);

    const float th = static_cast<float>(s_vk.targetH);
    const VkViewport vp{static_cast<float>(s_vk.vpX), th - static_cast<float>(s_vk.vpY + s_vk.vpH),
                        static_cast<float>(s_vk.vpW), static_cast<float>(s_vk.vpH), 0.0f, 1.0f};
    const VkRect2D sc{{std::max(0, s_vk.vpX), std::max(0, static_cast<int>(th) - (s_vk.vpY + s_vk.vpH))},
                      {static_cast<uint32_t>(std::max(1, s_vk.vpW)), static_cast<uint32_t>(std::max(1, s_vk.vpH))}};
    vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_sun.applyPipeline);
    vkCmdSetViewport(s_vk.cmd, 0, 1, &vp);
    vkCmdSetScissor(s_vk.cmd, 0, 1, &sc);
    vkCmdBindDescriptorSets(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_sun.applyPipeLayout, 0, 1,
                            &s_sun.applySet, 0, nullptr);
    vkCmdDraw(s_vk.cmd, 3, 1, 0, 0);

    invalidateCommandBufferState();
    s_vk.curAtInvert = savedAtInvert;
    s_sun.visReady = false;
}

bool sunGetLastDir(float outDir[3], float outCam[3]) // FEAT-LIGHT1
{
    std::lock_guard<std::mutex> lock(s_sunDirMutex);
    if (!s_sunHasLastDir)
        return false;
    if (outDir)
    {
        outDir[0] = s_sunLastDir[0];
        outDir[1] = s_sunLastDir[1];
        outDir[2] = s_sunLastDir[2];
    }
    if (outCam)
    {
        outCam[0] = s_sunLastCam[0];
        outCam[1] = s_sunLastCam[1];
        outCam[2] = s_sunLastCam[2];
    }
    return true;
}
