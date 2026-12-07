// FEAT-RELIEF: surface relief pass (included by rd_gfx_vk.cpp after rd_scenery_vk.inc)

namespace
{

struct RdReliefVertex
{
    float pos[3];
    float uv[2];
    uint32_t layer;
};

struct ReliefUniforms
{
    float clipFromWorld[16];
    float camPos[4];
    float reliefParam[4]; // x = depth, y = distance, z = smooth (FEAT-RELIEF2b), w = flat (FEAT-RELIEF2d)
};

struct ReliefRetiredRes
{
    BufferCopy buf{};
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory mem = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    uint32_t framesLeft = 0;
};

struct ReliefPieceMotion
{
    float verts[9]{};
    bool moving = false;
};

struct RdReliefVkState
{
    VkImage targetImage = VK_NULL_HANDLE;
    VkDeviceMemory targetMem = VK_NULL_HANDLE;
    VkImageView targetView = VK_NULL_HANDLE;
    VkImageLayout targetLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    bool targetClearedOnce = false;

    VkImage geoImage = VK_NULL_HANDLE; // FEAT-RELIEF2
    VkDeviceMemory geoMem = VK_NULL_HANDLE;
    VkImageView geoView = VK_NULL_HANDLE;
    VkImageLayout geoLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    bool geoClearedOnce = false;

    VkImage dummyHeightImage = VK_NULL_HANDLE;
    VkDeviceMemory dummyHeightMem = VK_NULL_HANDLE;
    VkImageView dummyHeightView = VK_NULL_HANDLE;
    bool dummyHeightInit = false;

    VkImage heightImage = VK_NULL_HANDLE;
    VkDeviceMemory heightMem = VK_NULL_HANDLE;
    VkImageView heightView = VK_NULL_HANDLE;
    uint32_t heightLayers = 0;

    BufferCopy vertexBuffer{};
    uint32_t vertexCount = 0;
    uint64_t uploadedLayoutHash = 0;

    BufferCopy pendingStaging{};
    uint32_t pendingLayers = 0;
    bool pendingUpload = false;

    std::vector<BufferCopy> ubos;
    VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
    VkPipelineLayout pipeLayout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkDescriptorPool descPool = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> sets;
    bool pipelineMsaa = false;

    std::vector<ReliefRetiredRes> retired;
    std::unordered_map<uint64_t, ReliefPieceMotion> pieceMem;
    uint64_t lastCheckedScnGen = ~0ULL;
    std::vector<uint8_t> pieceMoving;
};

RdReliefVkState s_relief;

uint64_t reliefHashMix64(uint64_t h, uint64_t v)
{
    h ^= v;
    h *= 0xbf58476d1ce4e5b9ULL;
    h ^= h >> 30;
    h *= 0x94d049bb133111ebULL;
    return h ^ (h >> 31);
}

uint64_t reliefPieceKey(const RdSceneryPiece &pc)
{
    uint64_t h = reliefHashMix64(0x9e3779b97f4a7c15ULL, pc.record);
    h = reliefHashMix64(h, pc.positions.size());
    return reliefHashMix64(h, pc.indices.size());
}

void reliefExtractThreeVerts(const RdSceneryPiece &pc, float (&out)[9])
{
    const size_t nv = pc.positions.size() / 3u;
    if (nv == 0u)
    {
        for (float &v : out) v = 0.0f;
        return;
    }
    const size_t idx[3] = {0u, nv / 2u, nv - 1u};
    for (int k = 0; k < 3; ++k)
    {
        out[k * 3 + 0] = pc.positions[idx[k] * 3u + 0u];
        out[k * 3 + 1] = pc.positions[idx[k] * 3u + 1u];
        out[k * 3 + 2] = pc.positions[idx[k] * 3u + 2u];
    }
}

void reliefTickRetired()
{
    for (size_t i = 0; i < s_relief.retired.size();)
    {
        if (s_relief.retired[i].framesLeft > 1u)
        {
            --s_relief.retired[i].framesLeft;
            ++i;
            continue;
        }
        ReliefRetiredRes &r = s_relief.retired[i];
        enhDestroyBuffer(r.buf);
        if (r.view != VK_NULL_HANDLE) vkDestroyImageView(s_vk.device, r.view, nullptr);
        if (r.image != VK_NULL_HANDLE) vkDestroyImage(s_vk.device, r.image, nullptr);
        if (r.mem != VK_NULL_HANDLE) vkFreeMemory(s_vk.device, r.mem, nullptr);
        s_relief.retired[i] = std::move(s_relief.retired.back());
        s_relief.retired.pop_back();
    }
}

void reliefRetireActiveGeometry()
{
    const uint32_t delay = std::max(1u, s_vk.framesInFlight);
    if (s_relief.vertexBuffer.buffer != VK_NULL_HANDLE)
    {
        ReliefRetiredRes r{};
        r.buf = s_relief.vertexBuffer;
        r.framesLeft = delay;
        s_relief.retired.push_back(std::move(r));
        s_relief.vertexBuffer = BufferCopy{};
    }
    if (s_relief.heightImage != VK_NULL_HANDLE || s_relief.heightView != VK_NULL_HANDLE)
    {
        ReliefRetiredRes r{};
        r.image = s_relief.heightImage;
        r.mem = s_relief.heightMem;
        r.view = s_relief.heightView;
        r.framesLeft = delay;
        s_relief.retired.push_back(std::move(r));
        s_relief.heightImage = VK_NULL_HANDLE;
        s_relief.heightMem = VK_NULL_HANDLE;
        s_relief.heightView = VK_NULL_HANDLE;
    }
    if (s_relief.pendingStaging.buffer != VK_NULL_HANDLE)
    {
        ReliefRetiredRes r{};
        r.buf = s_relief.pendingStaging;
        r.framesLeft = delay;
        s_relief.retired.push_back(std::move(r));
        s_relief.pendingStaging = BufferCopy{};
    }
    s_relief.pendingUpload = false;
    s_relief.pendingLayers = 0;
    s_relief.vertexCount = 0;
    s_relief.heightLayers = 0;
}

bool reliefCreateHeightArray(uint32_t layers, uint32_t mipLevels, VkImage &outImg, VkDeviceMemory &outMem, VkImageView &outView)
{
    VkImageCreateInfo ici{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ici.imageType = VK_IMAGE_TYPE_2D;
    ici.format = VK_FORMAT_R8G8_UNORM; // FEAT-RELIEF2d
    ici.extent = {256u, 256u, 1u};
    ici.mipLevels = mipLevels;
    ici.arrayLayers = layers;
    ici.samples = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    ici.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(s_vk.device, &ici, nullptr, &outImg) != VK_SUCCESS)
        return false;

    VkMemoryRequirements req{};
    vkGetImageMemoryRequirements(s_vk.device, outImg, &req);
    const uint32_t memType = findMemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (memType == UINT32_MAX)
        return false;

    VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = memType;
    if (vkAllocateMemory(s_vk.device, &mai, nullptr, &outMem) != VK_SUCCESS)
        return false;
    if (vkBindImageMemory(s_vk.device, outImg, outMem, 0) != VK_SUCCESS)
        return false;

    VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vci.image = outImg;
    vci.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    vci.format = VK_FORMAT_R8G8_UNORM; // FEAT-RELIEF2d
    vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, mipLevels, 0, layers};
    if (vkCreateImageView(s_vk.device, &vci, nullptr, &outView) != VK_SUCCESS)
        return false;
    return true;
}

bool reliefEnsureResources()
{
    if (s_relief.targetImage == VK_NULL_HANDLE)
    {
        if (!createImageAndView(s_vk.targetW, s_vk.targetH, VK_FORMAT_R8G8B8A8_UNORM, VK_SAMPLE_COUNT_1_BIT,
                                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                                VK_IMAGE_ASPECT_COLOR_BIT, s_relief.targetImage, s_relief.targetMem, s_relief.targetView))
            return false;
        s_relief.targetLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        s_relief.targetClearedOnce = false;
    }
    if (s_relief.geoImage == VK_NULL_HANDLE) // FEAT-RELIEF2
    {
        if (!createImageAndView(s_vk.targetW, s_vk.targetH, VK_FORMAT_R8G8B8A8_UNORM, VK_SAMPLE_COUNT_1_BIT,
                                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                                VK_IMAGE_ASPECT_COLOR_BIT, s_relief.geoImage, s_relief.geoMem, s_relief.geoView))
            return false;
        s_relief.geoLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        s_relief.geoClearedOnce = false;
    }

    if (s_relief.dummyHeightImage == VK_NULL_HANDLE)
    {
        if (!reliefCreateHeightArray(1u, 1u, s_relief.dummyHeightImage, s_relief.dummyHeightMem, s_relief.dummyHeightView))
            return false;
        s_relief.dummyHeightInit = false;
    }

    const bool useMsaa = (s_vk.msaaSamples > VK_SAMPLE_COUNT_1_BIT);
    if (s_relief.pipeline != VK_NULL_HANDLE && s_relief.pipelineMsaa == useMsaa)
        return true;

    if (s_relief.pipeline != VK_NULL_HANDLE)
    {
        vkDestroyPipeline(s_vk.device, s_relief.pipeline, nullptr);
        s_relief.pipeline = VK_NULL_HANDLE;
    }

    if (s_relief.setLayout == VK_NULL_HANDLE)
    {
        const VkDescriptorSetLayoutBinding bindings[3] = {
            {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
        VkDescriptorSetLayoutCreateInfo dslci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        dslci.bindingCount = 3;
        dslci.pBindings = bindings;
        if (vkCreateDescriptorSetLayout(s_vk.device, &dslci, nullptr, &s_relief.setLayout) != VK_SUCCESS)
            return false;
    }
    if (s_relief.pipeLayout == VK_NULL_HANDLE)
    {
        VkPipelineLayoutCreateInfo plci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        plci.setLayoutCount = 1;
        plci.pSetLayouts = &s_relief.setLayout;
        if (vkCreatePipelineLayout(s_vk.device, &plci, nullptr, &s_relief.pipeLayout) != VK_SUCCESS)
            return false;
    }
    if (s_relief.descPool == VK_NULL_HANDLE)
    {
        const VkDescriptorPoolSize sizes[2] = {
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, s_vk.framesInFlight},
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2u * s_vk.framesInFlight}};
        VkDescriptorPoolCreateInfo dpci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        dpci.maxSets = s_vk.framesInFlight;
        dpci.poolSizeCount = 2;
        dpci.pPoolSizes = sizes;
        if (vkCreateDescriptorPool(s_vk.device, &dpci, nullptr, &s_relief.descPool) != VK_SUCCESS)
            return false;
    }
    if (s_relief.sets.empty())
    {
        s_relief.ubos.assign(s_vk.framesInFlight, BufferCopy{});
        s_relief.sets.assign(s_vk.framesInFlight, VK_NULL_HANDLE);
        for (uint32_t f = 0; f < s_vk.framesInFlight; ++f)
        {
            if (!createHostBuffer(sizeof(ReliefUniforms), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, s_relief.ubos[f]))
                return false;
            VkDescriptorSetAllocateInfo dsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            dsai.descriptorPool = s_relief.descPool;
            dsai.descriptorSetCount = 1;
            dsai.pSetLayouts = &s_relief.setLayout;
            if (vkAllocateDescriptorSets(s_vk.device, &dsai, &s_relief.sets[f]) != VK_SUCCESS)
                return false;
        }
    }

    const std::filesystem::path shaderDir = getExeDir() / "shaders";
    const VkShaderModule vert = createShaderModuleFromFile(shaderDir / "relief.vert.spv");
    const VkShaderModule frag = createShaderModuleFromFile(shaderDir / (useMsaa ? "relief_ms.frag.spv" : "relief.frag.spv"));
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

        const VkVertexInputBindingDescription bind{0, sizeof(RdReliefVertex), VK_VERTEX_INPUT_RATE_VERTEX};
        const VkVertexInputAttributeDescription attrs[3]{
            {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(RdReliefVertex, pos)},
            {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(RdReliefVertex, uv)},
            {2, 0, VK_FORMAT_R32_UINT, offsetof(RdReliefVertex, layer)}};
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vi.vertexBindingDescriptionCount = 1;
        vi.pVertexBindingDescriptions = &bind;
        vi.vertexAttributeDescriptionCount = 3;
        vi.pVertexAttributeDescriptions = attrs;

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
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        ds.depthTestEnable = VK_FALSE;
        ds.depthWriteEnable = VK_FALSE;

        VkPipelineColorBlendAttachmentState cbAtts[2]{}; // FEAT-RELIEF2
        for (int i = 0; i < 2; ++i)
            cbAtts[i].colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                       VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount = 2;
        cb.pAttachments = cbAtts;

        const VkDynamicState dynStates[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, nullptr, 0, 2, dynStates};

        const VkFormat colorFmts[2] = {VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM}; // FEAT-RELIEF2
        VkPipelineRenderingCreateInfo rend{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, nullptr, 0, 2, colorFmts,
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
        gpci.layout = s_relief.pipeLayout;
        ok = (vkCreateGraphicsPipelines(s_vk.device, VK_NULL_HANDLE, 1, &gpci, nullptr, &s_relief.pipeline) == VK_SUCCESS);
    }
    if (vert != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, vert, nullptr);
    if (frag != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, frag, nullptr);
    if (ok)
        s_relief.pipelineMsaa = useMsaa;
    return ok;
}

void reliefUpdateMovingPieces(const std::shared_ptr<const RdScenery> &scn, uint64_t scnGen)
{
    if (s_relief.lastCheckedScnGen == scnGen)
        return;
    s_relief.lastCheckedScnGen = scnGen;
    s_relief.pieceMoving.clear();
    if (!scn || scn->pieces.empty())
        return;

    const size_t nPieces = scn->pieces.size();
    std::vector<uint64_t> keys(nPieces);
    size_t knownCount = 0u;
    for (size_t pi = 0; pi < nPieces; ++pi)
    {
        keys[pi] = reliefPieceKey(scn->pieces[pi]);
        if (s_relief.pieceMem.find(keys[pi]) != s_relief.pieceMem.end())
            ++knownCount;
    }
    if (!s_relief.pieceMem.empty() && knownCount * 2u < nPieces)
        s_relief.pieceMem.clear();

    s_relief.pieceMoving.assign(nPieces, 0u);
    for (size_t pi = 0; pi < nPieces; ++pi)
    {
        float curVerts[9]{};
        reliefExtractThreeVerts(scn->pieces[pi], curVerts);
        auto it = s_relief.pieceMem.find(keys[pi]);
        if (it == s_relief.pieceMem.end())
        {
            ReliefPieceMotion mem{};
            for (int k = 0; k < 9; ++k) mem.verts[k] = curVerts[k];
            s_relief.pieceMem.emplace(keys[pi], mem);
        }
        else
        {
            if (!it->second.moving)
            {
                for (int k = 0; k < 9; ++k)
                {
                    if (std::fabs(curVerts[k] - it->second.verts[k]) > 0.5f)
                    {
                        it->second.moving = true;
                        break;
                    }
                }
            }
            if (it->second.moving)
                s_relief.pieceMoving[pi] = 1u;
        }
    }
}

void reliefEnsureGeometry(const std::shared_ptr<const RdScenery> &scn, uint64_t scnGen)
{
    reliefUpdateMovingPieces(scn, scnGen);

    if (!scn || scn->pieces.empty())
    {
        if (s_relief.vertexBuffer.buffer != VK_NULL_HANDLE)
        {
            reliefRetireActiveGeometry();
            s_relief.uploadedLayoutHash = 0;
        }
        return;
    }

    if (scn->layoutHash == s_relief.uploadedLayoutHash && s_relief.uploadedLayoutHash != 0)
        return;

    const auto t0 = std::chrono::steady_clock::now();
    reliefRetireActiveGeometry();
    s_relief.uploadedLayoutHash = scn->layoutHash;

    std::vector<int32_t> texToLayer(scn->textures.size(), -1);
    std::vector<const RdSceneryTexture *> usedTextures;
    std::vector<RdReliefVertex> verts;
    size_t skippedPieces = 0;

    for (size_t pi = 0; pi < scn->pieces.size(); ++pi)
    {
        const RdSceneryPiece &pc = scn->pieces[pi];
        const bool isMoving = (pi < s_relief.pieceMoving.size() && s_relief.pieceMoving[pi] != 0u);
        if (pc.noShadowCast || isMoving)
        {
            ++skippedPieces;
            continue;
        }

        const size_t nv = pc.positions.size() / 3u;
        const size_t ni = pc.indices.size();
        for (size_t ii = 0; ii + 2u < ni; ii += 3u)
        {
            const size_t triIdx = ii / 3u;
            if (triIdx >= pc.triTex.size() || pc.triTex[triIdx] < 0)
                continue;
            const size_t texIdx = static_cast<size_t>(pc.triTex[triIdx]);
            if (texIdx >= scn->textures.size() || triIdx * 6u + 5u >= pc.uvs.size())
                continue;
            const RdSceneryTexture *tex = scn->textures[texIdx].get();
            if (!tex || tex->heightSize != 256u || tex->heightMap.size() != 256u * 256u)
                continue;

            int32_t layer = texToLayer[texIdx];
            if (layer < 0)
            {
                layer = static_cast<int32_t>(usedTextures.size());
                texToLayer[texIdx] = layer;
                usedTextures.push_back(tex);
            }

            const uint32_t idx[3] = {pc.indices[ii + 0u], pc.indices[ii + 1u], pc.indices[ii + 2u]};
            if (idx[0] >= nv || idx[1] >= nv || idx[2] >= nv)
                continue;
            for (int k = 0; k < 3; ++k)
            {
                RdReliefVertex v{};
                v.pos[0] = pc.positions[idx[k] * 3u + 0u];
                v.pos[1] = pc.positions[idx[k] * 3u + 1u];
                v.pos[2] = pc.positions[idx[k] * 3u + 2u];
                v.uv[0] = pc.uvs[triIdx * 6u + static_cast<size_t>(k) * 2u + 0u];
                v.uv[1] = pc.uvs[triIdx * 6u + static_cast<size_t>(k) * 2u + 1u];
                v.layer = static_cast<uint32_t>(layer);
                verts.push_back(v);
            }
        }
    }

    if (verts.empty() || usedTextures.empty())
    {
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        ps2xSafeLog("[relief] tris=0 layers=0 skippedPieces=%zu ms=%.1f\n", skippedPieces, ms);
        return;
    }

    const VkDeviceSize vbBytes = static_cast<VkDeviceSize>(verts.size()) * sizeof(RdReliefVertex);
    if (!createHostBuffer(vbBytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, s_relief.vertexBuffer))
        return;
    if (s_relief.vertexBuffer.mapped)
        std::memcpy(s_relief.vertexBuffer.mapped, verts.data(), static_cast<size_t>(vbBytes));
    s_relief.vertexCount = static_cast<uint32_t>(verts.size());

    // Build 9 mip levels (256 -> 1) on CPU for each R8G8 height layer (FEAT-RELIEF2d)
    constexpr uint32_t kMips = 9u;
    const uint32_t layers = static_cast<uint32_t>(usedTextures.size());
    size_t perLayerBytes = 0;
    for (uint32_t m = 0; m < kMips; ++m)
    {
        const uint32_t sz = 256u >> m;
        perLayerBytes += static_cast<size_t>(sz) * sz * 2u;
    }
    const VkDeviceSize stagingBytes = static_cast<VkDeviceSize>(perLayerBytes) * layers;
    if (!createHostBuffer(stagingBytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, s_relief.pendingStaging) ||
        !reliefCreateHeightArray(layers, kMips, s_relief.heightImage, s_relief.heightMem, s_relief.heightView))
    {
        reliefRetireActiveGeometry();
        return;
    }

    uint8_t *dstBase = static_cast<uint8_t *>(s_relief.pendingStaging.mapped);
    size_t mipOff = 0;
    std::vector<std::vector<uint8_t>> prevLayerMips(layers);
    for (uint32_t l = 0; l < layers; ++l)
    {
        const size_t nPix = 256u * 256u;
        prevLayerMips[l].resize(nPix * 2u);
        const uint8_t *hSrc = usedTextures[l]->heightMap.data();
        const bool hasGap = (usedTextures[l]->gapMap.size() == nPix);
        const uint8_t *gSrc = hasGap ? usedTextures[l]->gapMap.data() : nullptr;
        for (size_t i = 0; i < nPix; ++i)
        {
            prevLayerMips[l][i * 2u + 0u] = hSrc[i];
            prevLayerMips[l][i * 2u + 1u] = gSrc ? gSrc[i] : 128u;
        }
    }

    for (uint32_t m = 0; m < kMips; ++m)
    {
        const uint32_t sz = 256u >> m;
        const size_t planeBytes = static_cast<size_t>(sz) * sz * 2u;
        for (uint32_t l = 0; l < layers; ++l)
        {
            if (m == 0u)
            {
                std::memcpy(dstBase + mipOff + l * planeBytes, prevLayerMips[l].data(), planeBytes);
            }
            else
            {
                const uint32_t prevSz = sz * 2u;
                std::vector<uint8_t> nextMip(planeBytes, 128u);
                const uint8_t *src = prevLayerMips[l].data();
                for (uint32_t y = 0; y < sz; ++y)
                {
                    for (uint32_t x = 0; x < sz; ++x)
                    {
                        const uint32_t sx = x * 2u;
                        const uint32_t sy = y * 2u;
                        for (uint32_t c = 0; c < 2u; ++c)
                        {
                            const uint32_t sum = src[(sy * prevSz + sx) * 2u + c] +
                                                 src[(sy * prevSz + sx + 1u) * 2u + c] +
                                                 src[((sy + 1u) * prevSz + sx) * 2u + c] +
                                                 src[((sy + 1u) * prevSz + sx + 1u) * 2u + c];
                            nextMip[(y * sz + x) * 2u + c] = static_cast<uint8_t>((sum + 2u) >> 2);
                        }
                    }
                }
                std::memcpy(dstBase + mipOff + l * planeBytes, nextMip.data(), planeBytes);
                prevLayerMips[l] = std::move(nextMip);
            }
        }
        mipOff += planeBytes * layers;
    }

    s_relief.heightLayers = layers;
    s_relief.pendingLayers = layers;
    s_relief.pendingUpload = true;

    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    ps2xSafeLog("[relief] tris=%zu layers=%u skippedPieces=%zu ms=%.1f\n",
                verts.size() / 3u, layers, skippedPieces, ms);
    if (ps2xReadyLogEnabled()) // PROBE-T100
    {
        static uint64_t s_readyReliefSeq = 0;
        const uint64_t rseq = ps2xReadyStageSeq();
        if (rseq != 0 && rseq != s_readyReliefSeq)
        {
            s_readyReliefSeq = rseq;
            ps2xReadyLog(nullptr, "ready", "item=relief tris=%zu layers=%u ms=%.1f",
                         verts.size() / 3u, layers, ms);
        }
    }
}

VkImageView reliefView()
{
    return s_relief.targetView;
}

VkImageView reliefGeoView() // FEAT-RELIEF2
{
    return s_relief.geoView;
}

void reliefDestroy()
{
    if (s_vk.device == VK_NULL_HANDLE)
        return;
    reliefRetireActiveGeometry();
    for (ReliefRetiredRes &r : s_relief.retired)
    {
        enhDestroyBuffer(r.buf);
        if (r.view != VK_NULL_HANDLE) vkDestroyImageView(s_vk.device, r.view, nullptr);
        if (r.image != VK_NULL_HANDLE) vkDestroyImage(s_vk.device, r.image, nullptr);
        if (r.mem != VK_NULL_HANDLE) vkFreeMemory(s_vk.device, r.mem, nullptr);
    }
    s_relief.retired.clear();

    if (s_relief.pipeline != VK_NULL_HANDLE) vkDestroyPipeline(s_vk.device, s_relief.pipeline, nullptr);
    if (s_relief.pipeLayout != VK_NULL_HANDLE) vkDestroyPipelineLayout(s_vk.device, s_relief.pipeLayout, nullptr);
    if (s_relief.descPool != VK_NULL_HANDLE) vkDestroyDescriptorPool(s_vk.device, s_relief.descPool, nullptr);
    if (s_relief.setLayout != VK_NULL_HANDLE) vkDestroyDescriptorSetLayout(s_vk.device, s_relief.setLayout, nullptr);
    for (BufferCopy &b : s_relief.ubos)
        enhDestroyBuffer(b);

    if (s_relief.dummyHeightView != VK_NULL_HANDLE) vkDestroyImageView(s_vk.device, s_relief.dummyHeightView, nullptr);
    if (s_relief.dummyHeightImage != VK_NULL_HANDLE) vkDestroyImage(s_vk.device, s_relief.dummyHeightImage, nullptr);
    if (s_relief.dummyHeightMem != VK_NULL_HANDLE) vkFreeMemory(s_vk.device, s_relief.dummyHeightMem, nullptr);

    if (s_relief.targetView != VK_NULL_HANDLE) vkDestroyImageView(s_vk.device, s_relief.targetView, nullptr);
    if (s_relief.targetImage != VK_NULL_HANDLE) vkDestroyImage(s_vk.device, s_relief.targetImage, nullptr);
    if (s_relief.targetMem != VK_NULL_HANDLE) vkFreeMemory(s_vk.device, s_relief.targetMem, nullptr);
    if (s_relief.geoView != VK_NULL_HANDLE) vkDestroyImageView(s_vk.device, s_relief.geoView, nullptr); // FEAT-RELIEF2
    if (s_relief.geoImage != VK_NULL_HANDLE) vkDestroyImage(s_vk.device, s_relief.geoImage, nullptr);
    if (s_relief.geoMem != VK_NULL_HANDLE) vkFreeMemory(s_vk.device, s_relief.geoMem, nullptr);

    s_relief = RdReliefVkState{};
}

void reliefDraw(const RdEnhanceFrame &frame, bool needed, float depth, float distance, float smooth, float flat) // FEAT-RELIEF2b FEAT-RELIEF2d
{
    reliefTickRetired();
    if (!reliefEnsureResources())
        return;

    if (!s_relief.dummyHeightInit)
    {
        imageBarrier(s_vk.cmd, s_relief.dummyHeightImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        s_relief.dummyHeightInit = true;
    }

    auto clearTargets = [&]() { // FEAT-RELIEF2
        const VkClearColorValue zero{};
        const VkImageSubresourceRange sub{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        if (!s_relief.targetClearedOnce || needed)
        {
            imageBarrier(s_vk.cmd, s_relief.targetImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                         VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                         s_relief.targetLayout, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            vkCmdClearColorImage(s_vk.cmd, s_relief.targetImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &sub);
            imageBarrier(s_vk.cmd, s_relief.targetImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                         VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            s_relief.targetLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            s_relief.targetClearedOnce = true;
        }
        if (!s_relief.geoClearedOnce || needed)
        {
            imageBarrier(s_vk.cmd, s_relief.geoImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                         VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                         s_relief.geoLayout, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            vkCmdClearColorImage(s_vk.cmd, s_relief.geoImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &sub);
            imageBarrier(s_vk.cmd, s_relief.geoImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                         VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            s_relief.geoLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            s_relief.geoClearedOnce = true;
        }
    };

    if (!needed)
    {
        clearTargets();
        return;
    }

    uint64_t scnGen = 0;
    const std::shared_ptr<const RdScenery> scn = ps2xSceneryCurrent(scnGen);
    reliefEnsureGeometry(scn, scnGen);

    if (s_relief.pendingUpload && s_relief.heightImage != VK_NULL_HANDLE)
    {
        constexpr uint32_t kMips = 9u;
        auto arrayBarrier = [&](VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess,
                                VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess,
                                VkImageLayout oldLayout, VkImageLayout newLayout) {
            VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
            b.srcStageMask = srcStage;
            b.srcAccessMask = srcAccess;
            b.dstStageMask = dstStage;
            b.dstAccessMask = dstAccess;
            b.oldLayout = oldLayout;
            b.newLayout = newLayout;
            b.image = s_relief.heightImage;
            b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, kMips, 0u, s_relief.pendingLayers};
            VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            dep.imageMemoryBarrierCount = 1;
            dep.pImageMemoryBarriers = &b;
            vkCmdPipelineBarrier2(s_vk.cmd, &dep);
        };
        arrayBarrier(VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                     VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        std::vector<VkBufferImageCopy> regions(kMips);
        VkDeviceSize off = 0;
        for (uint32_t m = 0; m < kMips; ++m)
        {
            const uint32_t sz = 256u >> m;
            regions[m].bufferOffset = off;
            regions[m].imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, m, 0, s_relief.pendingLayers};
            regions[m].imageExtent = {sz, sz, 1u};
            off += static_cast<VkDeviceSize>(sz) * sz * 2u * s_relief.pendingLayers; // FEAT-RELIEF2d: R8G8
        }
        vkCmdCopyBufferToImage(s_vk.cmd, s_relief.pendingStaging.buffer, s_relief.heightImage,
                               VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, kMips, regions.data());
        arrayBarrier(VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        s_relief.retired.push_back(ReliefRetiredRes{s_relief.pendingStaging, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE,
                                                    std::max(1u, s_vk.framesInFlight)});
        s_relief.pendingStaging = BufferCopy{};
        s_relief.pendingUpload = false;
    }

    double m[4][4], inv[4][4];
    const bool camOk = enhBuildMatrices(frame, m, inv) && (std::fabs(inv[3][2]) > 0.0) &&
                       (s_relief.vertexCount > 0u) && (s_relief.vertexBuffer.buffer != VK_NULL_HANDLE);
    if (!camOk)
    {
        clearTargets();
        return;
    }

    ReliefUniforms ru{};
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r)
            ru.clipFromWorld[c * 4 + r] = static_cast<float>(m[r][c]);
    ru.camPos[0] = static_cast<float>(inv[0][2] / inv[3][2]);
    ru.camPos[1] = static_cast<float>(inv[1][2] / inv[3][2]);
    ru.camPos[2] = static_cast<float>(inv[2][2] / inv[3][2]);
    ru.reliefParam[0] = depth;
    ru.reliefParam[1] = distance;
    ru.reliefParam[2] = smooth; // FEAT-RELIEF2b
    ru.reliefParam[3] = flat; // FEAT-RELIEF2d
    if (s_relief.ubos[s_vk.curFrame].mapped)
        std::memcpy(s_relief.ubos[s_vk.curFrame].mapped, &ru, sizeof(ru));

    const VkSampler nearest = getOrCreateSampler(SamplerKey{rdgfx::TextureFilter::Nearest, rdgfx::TextureFilter::Nearest,
                                                            rdgfx::TextureWrap::Clamp, rdgfx::TextureWrap::Clamp});
    const VkSampler repeatMip = getOrCreateSampler(SamplerKey{rdgfx::TextureFilter::MipLinear, rdgfx::TextureFilter::Linear,
                                                              rdgfx::TextureWrap::Repeat, rdgfx::TextureWrap::Repeat}); // FEAT-RELIEF2c
    const VkDescriptorBufferInfo uboInfo{s_relief.ubos[s_vk.curFrame].buffer, 0, sizeof(ReliefUniforms)};
    const VkDescriptorImageInfo hImg{repeatMip,
                                     (s_relief.heightView != VK_NULL_HANDLE) ? s_relief.heightView : s_relief.dummyHeightView,
                                     VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo dImg{nearest, s_vk.depthView, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet writes[3]{};
    writes[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_relief.sets[s_vk.curFrame], 0, 0, 1,
                 VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &uboInfo, nullptr};
    writes[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_relief.sets[s_vk.curFrame], 1, 0, 1,
                 VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &hImg, nullptr, nullptr};
    writes[2] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_relief.sets[s_vk.curFrame], 2, 0, 1,
                 VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &dImg, nullptr, nullptr};
    vkUpdateDescriptorSets(s_vk.device, 3, writes, 0, nullptr);

    const VkPipelineStageFlags2 depthStages = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                                              VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    imageBarrier(s_vk.cmd, s_vk.depthImage, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                 depthStages, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 s_vk.depthLayout, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
    s_vk.depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;

    imageBarrier(s_vk.cmd, s_relief.targetImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 s_relief.targetLayout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    s_relief.targetLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    imageBarrier(s_vk.cmd, s_relief.geoImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 s_relief.geoLayout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    s_relief.geoLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    VkRenderingAttachmentInfo colorAtts[2]{}; // FEAT-RELIEF2
    colorAtts[0].sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colorAtts[0].imageView = s_relief.targetView;
    colorAtts[0].imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colorAtts[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    colorAtts[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    colorAtts[0].clearValue.color = {{0.0f, 0.0f, 0.0f, 0.0f}};
    colorAtts[1].sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colorAtts[1].imageView = s_relief.geoView;
    colorAtts[1].imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colorAtts[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    colorAtts[1].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    colorAtts[1].clearValue.color = {{0.0f, 0.0f, 0.0f, 0.0f}};

    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea = {{0, 0}, {s_vk.targetW, s_vk.targetH}};
    ri.layerCount = 1;
    ri.colorAttachmentCount = 2;
    ri.pColorAttachments = colorAtts;

    const VkViewport vp = s_vk.enh3dViewport;
    const VkRect2D sc{{std::max(0, static_cast<int32_t>(vp.x)), std::max(0, static_cast<int32_t>(vp.y))},
                      {static_cast<uint32_t>(std::max(1.0f, vp.width)), static_cast<uint32_t>(std::max(1.0f, vp.height))}};

    vkCmdBeginRendering(s_vk.cmd, &ri);
    vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_relief.pipeline);
    vkCmdBindDescriptorSets(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_relief.pipeLayout, 0, 1,
                            &s_relief.sets[s_vk.curFrame], 0, nullptr);
    vkCmdSetViewport(s_vk.cmd, 0, 1, &vp);
    vkCmdSetScissor(s_vk.cmd, 0, 1, &sc);
    const VkDeviceSize vbOff = 0;
    vkCmdBindVertexBuffers(s_vk.cmd, 0, 1, &s_relief.vertexBuffer.buffer, &vbOff);
    vkCmdDraw(s_vk.cmd, s_relief.vertexCount, 1u, 0u, 0u);
    vkCmdEndRendering(s_vk.cmd);

    imageBarrier(s_vk.cmd, s_vk.depthImage, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                 depthStages,
                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 s_vk.depthLayout, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    s_vk.depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    imageBarrier(s_vk.cmd, s_relief.targetImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    s_relief.targetLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    s_relief.targetClearedOnce = true;

    imageBarrier(s_vk.cmd, s_relief.geoImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    s_relief.geoLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    s_relief.geoClearedOnce = true;
    invalidateCommandBufferState();
}

} // namespace // FEAT-RELIEF
