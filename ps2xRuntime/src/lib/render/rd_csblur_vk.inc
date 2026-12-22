// FEAT-T222: motion blur along the camera's movement + light smoothing for story cutscenes.
// Included by rd_gfx_vk.cpp after rd_dof_vk.inc (uses its dofCreatePipe / dofRenderQuad helpers, not its state).
// Own state only: s_csb. Never touches s_motion or s_dof.

namespace
{

constexpr uint32_t kCsbSlots = 3u; // calls per host frame that get their own UBO + descriptor set

struct CsBlurUniforms // matches shaders/cs_blur.frag (std140)
{
    float prevFromCur[16]; // mat4, column-major: (pixel x, pixel y, depth, 1) -> previous pixel, homogeneous
    float sky[3][4];       // vec4[3]: columns (pixel x, pixel y, 1) -> previous pixel; sky[0][3] = 1 if the camera moved
    float viewport[4];     // x, y, w, h (render-target pixels, top-left origin)
    float target[4];       // w, h, 1/w, 1/h
    float params[4];       // x = shutter (0..1), y = smooth (0..1), z = max velocity (px), w = history valid (0/1)
    float spare[4];
};
static_assert(sizeof(CsBlurUniforms) == 44 * sizeof(float), "CsBlurUniforms std140 layout"); // FEAT-T222

struct CsSoftUniforms // FEAT-T224: matches shaders/cs_soft.frag and cs_soft_comp.frag (std140)
{
    float dir[4];      // xy = direction (full-res pixels), z = sigma (full-res pixels), w = soft (0..1)
    float viewport[4]; // x, y, w, h (render-target pixels, top-left origin)
    float target[4];   // full-res w, h, 1/w, 1/h
    float halfT[4];    // half-res w, h, 1/w, 1/h
};
static_assert(sizeof(CsSoftUniforms) == 16 * sizeof(float), "CsSoftUniforms std140 layout"); // FEAT-T224

struct RdCsBlurState
{
    // FEAT-T224: softness resources (half-res ping-pong, own pool so a failure keeps the motion pass working)
    bool softReady = false;
    bool softFailed = false;
    VkImage softImg[2] = {}; // [0] horizontal result, [1] vertical result
    VkDeviceMemory softMem[2] = {};
    VkImageView softView[2] = {};
    VkImageLayout softLayout[2] = {VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_UNDEFINED};
    uint32_t halfW = 0;
    uint32_t halfH = 0;
    std::vector<BufferCopy> softUbos; // nSets * 3 (horizontal, vertical, composite)
    VkDescriptorPool softPool = VK_NULL_HANDLE;
    VkDescriptorSetLayout softSetLayout = VK_NULL_HANDLE; // UBO + 1 sampler
    VkPipelineLayout softPipeLayout = VK_NULL_HANDLE;
    VkPipeline softPipeline = VK_NULL_HANDLE;
    VkDescriptorSetLayout compSetLayout = VK_NULL_HANDLE; // UBO + 2 samplers
    VkPipelineLayout compPipeLayout = VK_NULL_HANDLE;
    VkPipeline compPipeline = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> softSets; // nSets * 3; index 2 uses compSetLayout

    uint32_t w = 0;
    uint32_t h = 0;
    bool builtMsaa = false;
    bool ready = false;
    bool failed = false; // creation failed for this size / mode: leave the picture alone until it changes

    VkImage copyImg = VK_NULL_HANDLE; // resolved picture, sampled by the pass
    VkDeviceMemory copyMem = VK_NULL_HANDLE;
    VkImageView copyView = VK_NULL_HANDLE;
    VkImage histImg[2] = {}; // ping-pong: results of new compositions
    VkDeviceMemory histMem[2] = {};
    VkImageView histView[2] = {};

    std::vector<BufferCopy> ubos; // framesInFlight * kCsbSlots
    VkDescriptorPool descPool = VK_NULL_HANDLE;
    VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
    VkPipelineLayout pipeLayout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> sets;

    uint64_t slotHost = 0;
    uint32_t slotCount = 0;

    bool hasLast = false; // a call was recorded recently enough to trust the stored camera
    uint64_t lastCallFrame = 0;
    bool hasComp = false; // curClip / curVp: camera of the latest distinct composition
    double curClip[4][4] = {};
    VkViewport curVp{};
    bool hasLastU = false; // lastU: what the latest new composition used (reused by redraws)
    CsBlurUniforms lastU{};
    uint32_t lastHistIdx = 0;
    uint32_t cur = 0;        // hist[cur] holds the result of the latest new composition
    bool histValid = false;  // hist[cur] has data

    uint32_t statFrames = 0;
    uint32_t statNew = 0;
    uint32_t statReused = 0;
    uint32_t statResets = 0;
    uint32_t statCuts = 0;
    float statMedianPx = 0.0f;
    std::chrono::steady_clock::time_point statStart{};
};

RdCsBlurState s_csb;
float s_csbShutterPct = 80.0f; // PS2X_CS_MBLUR, 0..100 // FEAT-T224: default 50 -> 80
float s_csbSmoothPct = 20.0f;  // PS2X_CS_SMOOTH, 0..60
float s_csbSoftPct = 40.0f;    // PS2X_CS_SOFT, 0..100, default 40 // FEAT-T224 // FEAT-T224b

static inline bool csBlurEnabled()
{
    static const bool s_on = []() {
        ps2xLoadConfig();
        const char *e = std::getenv("PS2X_CS_BLUR");
        return !(e && e[0] == '0');
    }();
    return s_on;
}

// Environment once, then (if PS2X_CS_BLUR_FILE is set) the file "<shutter> <smooth>" about twice a second.
void csBlurPollSettings()
{
    static bool s_init = false;
    static std::string s_file;
    static std::chrono::steady_clock::time_point s_lastRead{};
    if (!s_init)
    {
        s_init = true;
        if (const char *e = std::getenv("PS2X_CS_MBLUR"))
            s_csbShutterPct = std::clamp(static_cast<float>(std::atof(e)), 0.0f, 100.0f);
        if (const char *e = std::getenv("PS2X_CS_SMOOTH"))
            s_csbSmoothPct = std::clamp(static_cast<float>(std::atof(e)), 0.0f, 60.0f);
        if (const char *e = std::getenv("PS2X_CS_SOFT")) // FEAT-T224
            s_csbSoftPct = std::clamp(static_cast<float>(std::atof(e)), 0.0f, 100.0f);
        if (const char *e = std::getenv("PS2X_CS_BLUR_FILE"))
            s_file = e;
    }
    if (s_file.empty())
        return;
    const auto now = std::chrono::steady_clock::now();
    if (s_lastRead != std::chrono::steady_clock::time_point{} && now - s_lastRead < std::chrono::milliseconds(500))
        return;
    s_lastRead = now;
    std::ifstream in(s_file);
    double a = 0.0, b = 0.0;
    if (!in || !(in >> a >> b) || !std::isfinite(a) || !std::isfinite(b))
        return; // missing or malformed: keep the current values
    s_csbShutterPct = std::clamp(static_cast<float>(a), 0.0f, 100.0f);
    s_csbSmoothPct = std::clamp(static_cast<float>(b), 0.0f, 60.0f);
    double sft = 0.0; // FEAT-T224: optional third number; with only two, soft keeps its value
    if (in >> sft && std::isfinite(sft))
        s_csbSoftPct = std::clamp(static_cast<float>(sft), 0.0f, 100.0f);
}

void csBlurFreeSoft() // FEAT-T224: keeps the size / failed fields
{
    if (s_vk.device == VK_NULL_HANDLE)
        return;
    RdCsBlurState &c = s_csb;
    if (c.softPipeline != VK_NULL_HANDLE) vkDestroyPipeline(s_vk.device, c.softPipeline, nullptr);
    c.softPipeline = VK_NULL_HANDLE;
    if (c.compPipeline != VK_NULL_HANDLE) vkDestroyPipeline(s_vk.device, c.compPipeline, nullptr);
    c.compPipeline = VK_NULL_HANDLE;
    if (c.softPipeLayout != VK_NULL_HANDLE) vkDestroyPipelineLayout(s_vk.device, c.softPipeLayout, nullptr);
    c.softPipeLayout = VK_NULL_HANDLE;
    if (c.compPipeLayout != VK_NULL_HANDLE) vkDestroyPipelineLayout(s_vk.device, c.compPipeLayout, nullptr);
    c.compPipeLayout = VK_NULL_HANDLE;
    if (c.softPool != VK_NULL_HANDLE) vkDestroyDescriptorPool(s_vk.device, c.softPool, nullptr);
    c.softPool = VK_NULL_HANDLE;
    if (c.softSetLayout != VK_NULL_HANDLE) vkDestroyDescriptorSetLayout(s_vk.device, c.softSetLayout, nullptr);
    c.softSetLayout = VK_NULL_HANDLE;
    if (c.compSetLayout != VK_NULL_HANDLE) vkDestroyDescriptorSetLayout(s_vk.device, c.compSetLayout, nullptr);
    c.compSetLayout = VK_NULL_HANDLE;
    for (BufferCopy &b : c.softUbos)
        enhDestroyBuffer(b);
    c.softUbos.clear();
    c.softSets.clear();
    for (int i = 0; i < 2; ++i)
    {
        if (c.softView[i] != VK_NULL_HANDLE) vkDestroyImageView(s_vk.device, c.softView[i], nullptr);
        if (c.softImg[i] != VK_NULL_HANDLE) vkDestroyImage(s_vk.device, c.softImg[i], nullptr);
        if (c.softMem[i] != VK_NULL_HANDLE) vkFreeMemory(s_vk.device, c.softMem[i], nullptr);
        c.softView[i] = VK_NULL_HANDLE;
        c.softImg[i] = VK_NULL_HANDLE;
        c.softMem[i] = VK_NULL_HANDLE;
        c.softLayout[i] = VK_IMAGE_LAYOUT_UNDEFINED;
    }
    c.softReady = false;
}

void csBlurFreeGpu()
{
    if (s_vk.device == VK_NULL_HANDLE)
        return;
    RdCsBlurState &c = s_csb;
    csBlurFreeSoft(); // FEAT-T224
    if (c.pipeline != VK_NULL_HANDLE) vkDestroyPipeline(s_vk.device, c.pipeline, nullptr);
    c.pipeline = VK_NULL_HANDLE;
    if (c.pipeLayout != VK_NULL_HANDLE) vkDestroyPipelineLayout(s_vk.device, c.pipeLayout, nullptr);
    c.pipeLayout = VK_NULL_HANDLE;
    if (c.descPool != VK_NULL_HANDLE) vkDestroyDescriptorPool(s_vk.device, c.descPool, nullptr);
    c.descPool = VK_NULL_HANDLE;
    if (c.setLayout != VK_NULL_HANDLE) vkDestroyDescriptorSetLayout(s_vk.device, c.setLayout, nullptr);
    c.setLayout = VK_NULL_HANDLE;
    for (BufferCopy &b : c.ubos)
        enhDestroyBuffer(b);
    c.ubos.clear();
    c.sets.clear();
    auto destroyImg = [&](VkImage &img, VkDeviceMemory &mem, VkImageView &view) {
        if (view != VK_NULL_HANDLE) vkDestroyImageView(s_vk.device, view, nullptr);
        if (img != VK_NULL_HANDLE) vkDestroyImage(s_vk.device, img, nullptr);
        if (mem != VK_NULL_HANDLE) vkFreeMemory(s_vk.device, mem, nullptr);
        view = VK_NULL_HANDLE;
        img = VK_NULL_HANDLE;
        mem = VK_NULL_HANDLE;
    };
    destroyImg(c.copyImg, c.copyMem, c.copyView);
    for (int i = 0; i < 2; ++i)
        destroyImg(c.histImg[i], c.histMem[i], c.histView[i]);
    c.ready = false;
}

void csBlurDestroy() // also forgets the camera history: a resize starts from scratch
{
    csBlurFreeGpu();
    s_csb = RdCsBlurState{};
}

// FEAT-T224: half-res images, pipelines and per-slot sets for the softness passes. False: nothing usable is left allocated.
bool csBlurBuildSoft(uint32_t fw, uint32_t fh, bool useMsaa, uint32_t nSets)
{
    RdCsBlurState &c = s_csb;
    c.halfW = std::max(1u, fw / 2u);
    c.halfH = std::max(1u, fh / 2u);
    const VkImageUsageFlags usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    bool ok = true;
    for (int i = 0; ok && i < 2; ++i)
        ok = createImageAndView(c.halfW, c.halfH, VK_FORMAT_R8G8B8A8_UNORM, VK_SAMPLE_COUNT_1_BIT, usage,
                                VK_IMAGE_ASPECT_COLOR_BIT, c.softImg[i], c.softMem[i], c.softView[i]);
    if (ok)
    {
        const VkDescriptorSetLayoutBinding oneB[2] = {
            {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
        const VkDescriptorSetLayoutBinding twoB[3] = {
            {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
        VkDescriptorSetLayoutCreateInfo dci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        dci.bindingCount = 2;
        dci.pBindings = oneB;
        ok = vkCreateDescriptorSetLayout(s_vk.device, &dci, nullptr, &c.softSetLayout) == VK_SUCCESS;
        if (ok)
        {
            dci.bindingCount = 3;
            dci.pBindings = twoB;
            ok = vkCreateDescriptorSetLayout(s_vk.device, &dci, nullptr, &c.compSetLayout) == VK_SUCCESS;
        }
        VkPipelineLayoutCreateInfo pci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        pci.setLayoutCount = 1;
        if (ok)
        {
            pci.pSetLayouts = &c.softSetLayout;
            ok = vkCreatePipelineLayout(s_vk.device, &pci, nullptr, &c.softPipeLayout) == VK_SUCCESS;
        }
        if (ok)
        {
            pci.pSetLayouts = &c.compSetLayout;
            ok = vkCreatePipelineLayout(s_vk.device, &pci, nullptr, &c.compPipeLayout) == VK_SUCCESS;
        }
    }
    if (ok)
    {
        const VkDescriptorPoolSize poolSizes[2] = {
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 3u * nSets},
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 4u * nSets}}; // horizontal 1 + vertical 1 + composite 2
        VkDescriptorPoolCreateInfo dpci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        dpci.maxSets = 3u * nSets;
        dpci.poolSizeCount = 2;
        dpci.pPoolSizes = poolSizes;
        ok = vkCreateDescriptorPool(s_vk.device, &dpci, nullptr, &c.softPool) == VK_SUCCESS;
    }
    if (ok)
    {
        const std::filesystem::path shaderDir = getExeDir() / "shaders";
        const VkShaderModule vert = createShaderModuleFromFile(shaderDir / "fx_full.vert.spv");
        const VkShaderModule softFrag = createShaderModuleFromFile(shaderDir / "cs_soft.frag.spv");
        const VkShaderModule compFrag = createShaderModuleFromFile(shaderDir / "cs_soft_comp.frag.spv");
        ok = (vert != VK_NULL_HANDLE && softFrag != VK_NULL_HANDLE && compFrag != VK_NULL_HANDLE);
        if (ok)
        {
            const VkSampleCountFlagBits msaaCount = useMsaa ? s_vk.msaaSamples : VK_SAMPLE_COUNT_1_BIT;
            ok = dofCreatePipe(vert, softFrag, c.softPipeLayout, VK_FORMAT_R8G8B8A8_UNORM, VK_SAMPLE_COUNT_1_BIT, c.softPipeline) &&
                 dofCreatePipe(vert, compFrag, c.compPipeLayout, VK_FORMAT_R8G8B8A8_UNORM, msaaCount, c.compPipeline);
        }
        if (vert != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, vert, nullptr);
        if (softFrag != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, softFrag, nullptr);
        if (compFrag != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, compFrag, nullptr);
    }
    if (ok)
    {
        c.softUbos.assign(3u * nSets, BufferCopy{});
        c.softSets.assign(3u * nSets, VK_NULL_HANDLE);
        for (uint32_t i = 0; ok && i < 3u * nSets; ++i)
        {
            VkDescriptorSetAllocateInfo dsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            dsai.descriptorPool = c.softPool;
            dsai.descriptorSetCount = 1;
            dsai.pSetLayouts = ((i % 3u) == 2u) ? &c.compSetLayout : &c.softSetLayout;
            ok = createHostBuffer(sizeof(CsSoftUniforms), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, c.softUbos[i]) &&
                 vkAllocateDescriptorSets(s_vk.device, &dsai, &c.softSets[i]) == VK_SUCCESS;
        }
    }
    if (!ok)
    {
        csBlurFreeSoft();
        return false;
    }
    return true;
}

bool csBlurEnsureResources(bool useMsaa)
{
    const uint32_t fw = std::max(1u, s_vk.targetW);
    const uint32_t fh = std::max(1u, s_vk.targetH);
    if (s_csb.w == fw && s_csb.h == fh && s_csb.builtMsaa == useMsaa)
    {
        if (s_csb.ready)
            return true;
        if (s_csb.failed)
            return false;
    }
    csBlurDestroy();
    RdCsBlurState &c = s_csb;
    c.w = fw;
    c.h = fh;
    c.builtMsaa = useMsaa;

    const VkImageUsageFlags usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                                    VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    bool ok = createImageAndView(fw, fh, VK_FORMAT_R8G8B8A8_UNORM, VK_SAMPLE_COUNT_1_BIT, usage,
                                 VK_IMAGE_ASPECT_COLOR_BIT, c.copyImg, c.copyMem, c.copyView);
    for (int i = 0; ok && i < 2; ++i)
        ok = createImageAndView(fw, fh, VK_FORMAT_R8G8B8A8_UNORM, VK_SAMPLE_COUNT_1_BIT, usage,
                                VK_IMAGE_ASPECT_COLOR_BIT, c.histImg[i], c.histMem[i], c.histView[i]);

    if (ok)
    {
        const VkDescriptorSetLayoutBinding binds[4] = {
            {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
        VkDescriptorSetLayoutCreateInfo dci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        dci.bindingCount = 4;
        dci.pBindings = binds;
        ok = vkCreateDescriptorSetLayout(s_vk.device, &dci, nullptr, &c.setLayout) == VK_SUCCESS;
    }
    if (ok)
    {
        VkPipelineLayoutCreateInfo pci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        pci.setLayoutCount = 1;
        pci.pSetLayouts = &c.setLayout;
        ok = vkCreatePipelineLayout(s_vk.device, &pci, nullptr, &c.pipeLayout) == VK_SUCCESS;
    }
    const uint32_t nSets = std::max(1u, s_vk.framesInFlight) * kCsbSlots;
    if (ok)
    {
        const VkDescriptorPoolSize poolSizes[2] = {
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nSets},
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 3u * nSets}};
        VkDescriptorPoolCreateInfo dpci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        dpci.maxSets = nSets;
        dpci.poolSizeCount = 2;
        dpci.pPoolSizes = poolSizes;
        ok = vkCreateDescriptorPool(s_vk.device, &dpci, nullptr, &c.descPool) == VK_SUCCESS;
    }
    if (ok)
    {
        const std::filesystem::path shaderDir = getExeDir() / "shaders";
        const VkShaderModule vert = createShaderModuleFromFile(shaderDir / "fx_full.vert.spv");
        const VkShaderModule frag = createShaderModuleFromFile(shaderDir / (useMsaa ? "cs_blur_ms.frag.spv" : "cs_blur.frag.spv"));
        ok = (vert != VK_NULL_HANDLE && frag != VK_NULL_HANDLE);
        if (ok)
        {
            const VkSampleCountFlagBits msaaCount = useMsaa ? s_vk.msaaSamples : VK_SAMPLE_COUNT_1_BIT;
            ok = dofCreatePipe(vert, frag, c.pipeLayout, VK_FORMAT_R8G8B8A8_UNORM, msaaCount, c.pipeline);
        }
        if (vert != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, vert, nullptr);
        if (frag != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, frag, nullptr);
    }
    if (ok)
    {
        c.ubos.assign(nSets, BufferCopy{});
        c.sets.assign(nSets, VK_NULL_HANDLE);
        for (uint32_t i = 0; ok && i < nSets; ++i)
        {
            VkDescriptorSetAllocateInfo dsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            dsai.descriptorPool = c.descPool;
            dsai.descriptorSetCount = 1;
            dsai.pSetLayouts = &c.setLayout;
            ok = createHostBuffer(sizeof(CsBlurUniforms), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, c.ubos[i]) &&
                 vkAllocateDescriptorSets(s_vk.device, &dsai, &c.sets[i]) == VK_SUCCESS;
        }
    }
    if (!ok)
    {
        csBlurFreeGpu();
        c.failed = true; // keeps w / h / msaa, so this is logged once and not retried every frame
        ps2xSafeLog("[csblur] resource creation failed (%ux%u msaa=%d): the picture is left untouched\n",
                    fw, fh, useMsaa ? 1 : 0);
        return false;
    }
    if (csBlurBuildSoft(fw, fh, useMsaa, nSets)) // FEAT-T224: failure only disables the softness
        c.softReady = true;
    else
    {
        c.softFailed = true;
        ps2xSafeLog("[csblur] softness resources failed (%ux%u msaa=%d): motion blur continues without softness\n",
                    fw, fh, useMsaa ? 1 : 0);
    }
    c.ready = true;
    return true;
}

// Median pixel motion over a 3x3 grid at depths 0.99 and 0.999 (the same mapping as shaders/fx_motion.frag).
// False: the reprojection is unusable (too few points land in front of the previous camera).
bool csBlurMedianMotion(const EnhMotionPush &push, const VkViewport &vp, float &outPx)
{
    constexpr float kFrac[3] = {0.2f, 0.5f, 0.8f};
    constexpr float kDepth[2] = {0.99f, 0.999f};
    float mags[18];
    int n = 0;
    for (int di = 0; di < 2; ++di)
        for (int iy = 0; iy < 3; ++iy)
            for (int ix = 0; ix < 3; ++ix)
            {
                const float px = vp.x + kFrac[ix] * vp.width;
                const float py = vp.y + kFrac[iy] * vp.height;
                const float v[4] = {px, py, kDepth[di], 1.0f};
                float o[4] = {0.0f, 0.0f, 0.0f, 0.0f};
                for (int r = 0; r < 4; ++r)
                    for (int c = 0; c < 4; ++c)
                        o[r] += push.prevFromCur[c * 4 + r] * v[c];
                if (!(o[3] > 1e-6f))
                    continue;
                const float dx = o[0] / o[3] - px;
                const float dy = o[1] / o[3] - py;
                const float mag = std::sqrt(dx * dx + dy * dy);
                if (!std::isfinite(mag))
                    continue;
                mags[n++] = mag;
            }
    if (n < 9)
        return false;
    std::sort(mags, mags + n);
    outPx = (n & 1) ? mags[n / 2] : 0.5f * (mags[n / 2 - 1] + mags[n / 2]);
    return true;
}

// FIX-T222b: why a call recorded nothing, at most one line a second
void csBlurSkipLog(const char *reason, const RdEnhanceFrame &frame)
{
    static std::chrono::steady_clock::time_point s_last{};
    const auto now = std::chrono::steady_clock::now();
    if (s_last != std::chrono::steady_clock::time_point{} && now - s_last < std::chrono::seconds(1))
        return;
    s_last = now;
    ps2xSafeLog("[csblur] skip reason=%s cameraValid=%d enh3dCount=%u vp=%.0fx%.0f\n", reason,
                frame.cameraValid ? 1 : 0, static_cast<unsigned>(s_vk.enh3dCount),
                static_cast<double>(s_vk.enh3dViewport.width), static_cast<double>(s_vk.enh3dViewport.height));
}

// True: the picture was blurred this call. False: nothing was recorded (image layouts and render state untouched).
bool csBlurDraw(const RdEnhanceFrame &frame)
{
    if (!csBlurEnabled())
    {
        csBlurSkipLog("disabled", frame); // FIX-T222b
        return false;
    }
    if (!s_vk.initialized || !s_vk.frameActive || s_vk.cmd == VK_NULL_HANDLE ||
        s_vk.targetW == 0u || s_vk.targetH == 0u ||
        s_vk.depthImage == VK_NULL_HANDLE || s_vk.depthView == VK_NULL_HANDLE)
    {
        csBlurSkipLog("nocmd", frame); // FIX-T222b
        return false;
    }
    csBlurPollSettings();

    double cur[4][4];
    double inv[4][4];
    const VkViewport vp = s_vk.enh3dViewport;
    if (!enhBuildMatrices(frame, cur, inv) || !(vp.width >= 1.0f) || !(vp.height >= 1.0f))
    {
        s_csb.hasLast = false; // invalid matrices: the stored camera is no longer trustworthy
        s_csb.hasComp = false;
        s_csb.histValid = false;
        csBlurSkipLog("matrices", frame); // FIX-T222b
        return false;
    }

    const bool useMsaa = (s_vk.msaaSamples > VK_SAMPLE_COUNT_1_BIT && s_vk.resolveImage != VK_NULL_HANDLE);
    if (!csBlurEnsureResources(useMsaa)) // creates only, records nothing; a resize resets the camera history
    {
        csBlurSkipLog("resources", frame); // FIX-T222b
        return false;
    }
    RdCsBlurState &c = s_csb;

    const uint64_t host = s_vk.enhHostFrame;
    if (c.slotHost != host)
    {
        c.slotHost = host;
        c.slotCount = 0;
    }
    if (c.slotCount >= kCsbSlots)
    {
        csBlurSkipLog("slots", frame); // FIX-T222b
        return false;
    }
    const uint32_t slot = s_vk.curFrame * kCsbSlots + c.slotCount;
    if (slot >= c.ubos.size() || slot >= c.sets.size() || c.ubos[slot].mapped == nullptr)
    {
        csBlurSkipLog("slots", frame); // FIX-T222b
        return false;
    }
    ++c.slotCount;

    // ---- decide: redraw of the same composition, or a new one (and whether the history survives)
    const bool sameCam = c.hasComp && c.curVp.x == vp.x && c.curVp.y == vp.y &&
                         c.curVp.width == vp.width && c.curVp.height == vp.height &&
                         std::memcmp(c.curClip, cur, sizeof(cur)) == 0;
    const bool gapReset = !c.hasLast || (host - c.lastCallFrame) > 4u; // first frame, or a gap (menus, loading, setting off)
    const bool reuse = !gapReset && c.hasLastU && (!frame.newComposition || (sameCam && c.lastCallFrame == host));

    CsBlurUniforms u{};
    uint32_t histIdx = 0;
    bool histUsed = false;
    bool cut = false;
    bool reset = false;
    float medianPx = c.statMedianPx;
    if (reuse)
    {
        u = c.lastU; // identical reprojection and the same history input: no on/off flicker on redrawn frames
        histIdx = c.lastHistIdx;
        histUsed = u.params[3] > 0.5f;
    }
    else
    {
        EnhMotionPush push{};
        reset = gapReset || !c.hasComp;
        if (!reset && !sameCam)
        {
            float med = 0.0f;
            if (enhBuildMotionPush(cur, inv, vp, c.curClip, c.curVp, push) && csBlurMedianMotion(push, vp, med))
            {
                medianPx = med;
                if (med > 0.12f * vp.width)
                    cut = true; // camera cut
                else
                    push.sky[0][3] = 1.0f;
            }
            else
                cut = true; // unusable reprojection
        }
        if (reset || cut)
            push = EnhMotionPush{}; // no motion
        histIdx = c.cur;
        histUsed = !reset && !cut && c.histValid;
        std::memcpy(u.prevFromCur, push.prevFromCur, sizeof(u.prevFromCur));
        std::memcpy(u.sky, push.sky, sizeof(u.sky));
        u.viewport[0] = vp.x;
        u.viewport[1] = vp.y;
        u.viewport[2] = vp.width;
        u.viewport[3] = vp.height;
        u.target[0] = static_cast<float>(s_vk.targetW);
        u.target[1] = static_cast<float>(s_vk.targetH);
        u.target[2] = 1.0f / u.target[0];
        u.target[3] = 1.0f / u.target[1];
        u.params[0] = s_csbShutterPct * 0.01f;
        u.params[1] = s_csbSmoothPct * 0.01f;
        u.params[2] = 0.03f * vp.width;
        u.params[3] = histUsed ? 1.0f : 0.0f;
    }
    std::memcpy(c.ubos[slot].mapped, &u, sizeof(u));

    // ---- record
    const int32_t savedAtInvert = s_vk.curAtInvert;
    enhEndRendering(); // resolves MSAA

    const VkImage srcImage = useMsaa ? s_vk.resolveImage : s_vk.colorImage;
    VkImageLayout &srcLayout = useMsaa ? s_vk.resolveLayout : s_vk.colorLayout;
    enhColorToTransferSrc(srcImage, srcLayout);

    imageBarrier(s_vk.cmd, c.copyImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                 VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkImageCopy region{};
    region.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.extent = {s_vk.targetW, s_vk.targetH, 1u};
    vkCmdCopyImage(s_vk.cmd, srcImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   c.copyImg, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    imageBarrier(s_vk.cmd, c.copyImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

    const VkPipelineStageFlags2 depthStages = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                                              VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    imageBarrier(s_vk.cmd, s_vk.depthImage, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                 depthStages, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 s_vk.depthLayout, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
    s_vk.depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;

    enhColorToAttachment(srcImage, srcLayout);
    enhAttachmentBarrier();

    const VkSampler nearest = getOrCreateSampler(SamplerKey{rdgfx::TextureFilter::Nearest, rdgfx::TextureFilter::Nearest,
                                                            rdgfx::TextureWrap::Clamp, rdgfx::TextureWrap::Clamp});
    const VkDescriptorBufferInfo uboInfo{c.ubos[slot].buffer, 0, sizeof(CsBlurUniforms)};
    const VkDescriptorImageInfo colorInfo{nearest, c.copyView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo depthInfo{nearest, s_vk.depthView, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
    // No valid history: bind the (always readable) picture copy as a placeholder; the shader ignores it.
    const VkDescriptorImageInfo histInfo{nearest, histUsed ? c.histView[histIdx] : c.copyView,
                                         VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet w[4]{};
    w[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, c.sets[slot], 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &uboInfo, nullptr};
    w[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, c.sets[slot], 1, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &colorInfo, nullptr, nullptr};
    w[2] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, c.sets[slot], 2, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &depthInfo, nullptr, nullptr};
    w[3] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, c.sets[slot], 3, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &histInfo, nullptr, nullptr};
    vkUpdateDescriptorSets(s_vk.device, 4, w, 0, nullptr);

    dofRenderQuad(s_vk.colorImage, s_vk.colorView, s_vk.colorLayout, s_vk.targetW, s_vk.targetH,
                  c.pipeline, c.pipeLayout, c.sets[slot], useMsaa, s_vk.resolveView, true);
    if (useMsaa)
        s_vk.resolveLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    if (!reuse)
    {
        // The finished result becomes the history of the next new composition (the other image: this pass read histIdx).
        const uint32_t target = 1u - histIdx;
        enhColorToTransferSrc(srcImage, srcLayout);
        imageBarrier(s_vk.cmd, c.histImg[target], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        vkCmdCopyImage(s_vk.cmd, srcImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       c.histImg[target], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
        imageBarrier(s_vk.cmd, c.histImg[target], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        enhColorToAttachment(srcImage, srcLayout);

        c.lastU = u;
        c.hasLastU = true;
        c.lastHistIdx = histIdx;
        c.cur = target;
        c.histValid = true;
        c.hasComp = true;
        std::memcpy(c.curClip, cur, sizeof(cur));
        c.curVp = vp;
    }

    // FEAT-T224: softness over the whole picture. After the history copy, so the history stays sharp; also on reused frames.
    const float soft = s_csbSoftPct * 0.01f;
    if (soft > 0.0f && c.softReady && slot * 3u + 2u < c.softSets.size())
    {
        const uint32_t base = slot * 3u;
        CsSoftUniforms su{};
        su.dir[2] = soft * 0.008f * vp.height; // sigma in full-res pixels
        su.dir[3] = soft;
        su.viewport[0] = vp.x;
        su.viewport[1] = vp.y;
        su.viewport[2] = vp.width;
        su.viewport[3] = vp.height;
        su.target[0] = static_cast<float>(s_vk.targetW);
        su.target[1] = static_cast<float>(s_vk.targetH);
        su.target[2] = 1.0f / su.target[0];
        su.target[3] = 1.0f / su.target[1];
        su.halfT[0] = static_cast<float>(c.halfW);
        su.halfT[1] = static_cast<float>(c.halfH);
        su.halfT[2] = 1.0f / su.halfT[0];
        su.halfT[3] = 1.0f / su.halfT[1];
        CsSoftUniforms uH = su, uV = su;
        uH.dir[0] = 1.0f; // horizontal
        uV.dir[1] = 1.0f; // vertical
        if (c.softUbos[base].mapped) std::memcpy(c.softUbos[base].mapped, &uH, sizeof(uH));
        if (c.softUbos[base + 1u].mapped) std::memcpy(c.softUbos[base + 1u].mapped, &uV, sizeof(uV));
        if (c.softUbos[base + 2u].mapped) std::memcpy(c.softUbos[base + 2u].mapped, &su, sizeof(su));

        // the picture as it is now (second write of copyImg in this call; the first one was read by the pass above)
        enhColorToTransferSrc(srcImage, srcLayout);
        imageBarrier(s_vk.cmd, c.copyImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        vkCmdCopyImage(s_vk.cmd, srcImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       c.copyImg, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
        imageBarrier(s_vk.cmd, c.copyImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        enhColorToAttachment(srcImage, srcLayout);
        enhAttachmentBarrier();

        const VkSampler linearSmp = getOrCreateSampler(SamplerKey{rdgfx::TextureFilter::Linear, rdgfx::TextureFilter::Linear,
                                                                  rdgfx::TextureWrap::Clamp, rdgfx::TextureWrap::Clamp});
        const VkDescriptorBufferInfo uboH{c.softUbos[base].buffer, 0, sizeof(CsSoftUniforms)};
        const VkDescriptorBufferInfo uboV{c.softUbos[base + 1u].buffer, 0, sizeof(CsSoftUniforms)};
        const VkDescriptorBufferInfo uboC{c.softUbos[base + 2u].buffer, 0, sizeof(CsSoftUniforms)};
        const VkDescriptorImageInfo inCopyLin{linearSmp, c.copyView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        const VkDescriptorImageInfo inHalf0{linearSmp, c.softView[0], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        const VkDescriptorImageInfo inHalf1{linearSmp, c.softView[1], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        const VkDescriptorImageInfo inCopyNear{nearest, c.copyView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet sw[7]{};
        sw[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, c.softSets[base], 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &uboH, nullptr};
        sw[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, c.softSets[base], 1, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &inCopyLin, nullptr, nullptr};
        sw[2] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, c.softSets[base + 1u], 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &uboV, nullptr};
        sw[3] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, c.softSets[base + 1u], 1, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &inHalf0, nullptr, nullptr};
        sw[4] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, c.softSets[base + 2u], 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &uboC, nullptr};
        sw[5] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, c.softSets[base + 2u], 1, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &inCopyNear, nullptr, nullptr};
        sw[6] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, c.softSets[base + 2u], 2, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &inHalf1, nullptr, nullptr};
        vkUpdateDescriptorSets(s_vk.device, 7, sw, 0, nullptr);

        // horizontal: full-res copy -> half[0] (also downsamples); vertical: half[0] -> half[1]; composite at full res
        dofRenderQuad(c.softImg[0], c.softView[0], c.softLayout[0], c.halfW, c.halfH,
                      c.softPipeline, c.softPipeLayout, c.softSets[base]);
        dofRenderQuad(c.softImg[1], c.softView[1], c.softLayout[1], c.halfW, c.halfH,
                      c.softPipeline, c.softPipeLayout, c.softSets[base + 1u]);
        dofRenderQuad(s_vk.colorImage, s_vk.colorView, s_vk.colorLayout, s_vk.targetW, s_vk.targetH,
                      c.compPipeline, c.compPipeLayout, c.softSets[base + 2u], useMsaa, s_vk.resolveView, true);
        if (useMsaa)
            s_vk.resolveLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }

    imageBarrier(s_vk.cmd, s_vk.depthImage, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                 depthStages,
                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 s_vk.depthLayout, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    s_vk.depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    enhAttachmentBarrier();
    invalidateCommandBufferState();
    s_vk.curAtInvert = savedAtInvert;

    c.hasLast = true;
    c.lastCallFrame = host;

    // ---- stats, at most one line a second
    const auto now = std::chrono::steady_clock::now();
    if (c.statStart == std::chrono::steady_clock::time_point{})
        c.statStart = now;
    ++c.statFrames;
    if (reuse)
        ++c.statReused;
    else
        ++c.statNew;
    if (reset || cut)
        ++c.statResets;
    if (cut)
        ++c.statCuts;
    c.statMedianPx = medianPx;
    if (now - c.statStart >= std::chrono::seconds(1))
    {
        ps2xSafeLog("[csblur] frames=%u newComp=%u reused=%u resets=%u cuts=%u medianPx=%.2f shutter=%.0f smooth=%.0f soft=%.0f\n",
                    c.statFrames, c.statNew, c.statReused, c.statResets, c.statCuts,
                    static_cast<double>(c.statMedianPx), static_cast<double>(s_csbShutterPct),
                    static_cast<double>(s_csbSmoothPct), static_cast<double>(s_csbSoftPct));
        c.statFrames = c.statNew = c.statReused = c.statResets = c.statCuts = 0u;
        c.statStart = now;
    }
    return true;
}

} // namespace // FEAT-T222
