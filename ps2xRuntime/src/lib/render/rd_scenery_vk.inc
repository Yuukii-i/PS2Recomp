// FEAT-SCN2: scenery debug line rendering (included by rd_gfx_vk.cpp after rd_enhance_vk.inc)

namespace { // FIX-SCN3

struct RdSceneryRetiredBuf {
    BufferCopy buf;
    uint32_t framesLeft = 0;
};

struct RdSceneryVkState {
    VkPipelineLayout pipeLayout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkSampleCountFlagBits pipelineSamples = VK_SAMPLE_COUNT_1_BIT;
    VkFormat pipelineFormat = VK_FORMAT_UNDEFINED;

    BufferCopy vertexBuffer{};
    BufferCopy indexBuffer{};
    BufferCopy triIndexBuffer{}; // FEAT-SCN4
    std::vector<float> cpuVerts; // FIX-SCN14: world-space x,y,z for far sun map fitting
    size_t vertexCount = 0;
    size_t indexCount = 0;
    size_t triIndexCount = 0; // FEAT-SCN4
    size_t lastLoggedVerts = 0; // FEAT-SCN4
    size_t lastLoggedLines = 0; // FEAT-SCN4
    uint64_t uploadedGen = 0;
    std::vector<uint32_t> pieceFirstTriIdx; // FEAT-T5
    std::vector<uint32_t> pieceTriIdxCount; // FEAT-T5
    std::vector<std::array<float, 3>> piecePivots; // FEAT-T5

    std::vector<RdSceneryRetiredBuf> retired;
    uint32_t lastTickCurFrame = UINT32_MAX; // FEAT-SCN5
    VkCommandBuffer lastTickCmd = VK_NULL_HANDLE; // FEAT-SCN5

    // FEAT-SCN4: sun shadow map
    VkImage sunDepthImage = VK_NULL_HANDLE;
    VkDeviceMemory sunDepthMem = VK_NULL_HANDLE;
    VkImageView sunDepthView = VK_NULL_HANDLE;
    VkImage dummyDepthImage = VK_NULL_HANDLE;
    VkDeviceMemory dummyDepthMem = VK_NULL_HANDLE;
    VkImageView dummyDepthView = VK_NULL_HANDLE;
    VkSampler sunCompareSampler = VK_NULL_HANDLE;
    VkPipelineLayout sunPipeLayout = VK_NULL_HANDLE;
    VkPipeline sunPipeline = VK_NULL_HANDLE;
    bool sunMapValid = false;
    bool sunLayoutInit = false;
    bool dummyLayoutInit = false;
    uint64_t sunCachedGen = 0;
    int64_t sunCachedSnapX = 0;
    int64_t sunCachedSnapY = 0;
    float sunCachedCamLz = 0.0f;
    float sunCachedDir[3] = {};
    float sunFromWorld[16] = {};

    // FEAT-SCN7: character caster debug view
    VkPipelineLayout casterPipeLayout = VK_NULL_HANDLE;
    VkPipeline casterLinePipeline = VK_NULL_HANDLE;
    VkPipeline casterFillPipeline = VK_NULL_HANDLE;
    VkSampleCountFlagBits casterSamples = VK_SAMPLE_COUNT_1_BIT;
    std::vector<RdCasterRange> casterScratch;

    // FEAT-SCN10: character sun shadow map (2048x2048)
    VkImage charDepthImage = VK_NULL_HANDLE;
    VkDeviceMemory charDepthMem = VK_NULL_HANDLE;
    VkImageView charDepthView = VK_NULL_HANDLE;
    VkPipeline charSunPipeline = VK_NULL_HANDLE;
    bool charMapValid = false;
    bool charLayoutInit = false;
    uint32_t charEmptyHold = 0u; // FIX-SCN14
    uint64_t charCachedGen = 0u; // FIX-SCN14
    float charCachedDir[3] = {}; // FIX-SCN14
    float charFromWorld[16] = {};

    // FIX-SCN14: far static sun shadow map (4096x4096)
    VkImage farDepthImage = VK_NULL_HANDLE;
    VkDeviceMemory farDepthMem = VK_NULL_HANDLE;
    VkImageView farDepthView = VK_NULL_HANDLE;
    bool farMapValid = false;
    bool farLayoutInit = false;
    uint64_t farCachedGen = 0u;
    int64_t farCachedSnapX = 0;
    int64_t farCachedSnapY = 0;
    bool farCachedClamped = false;
    float farCachedHalf = 0.0f;
    float farCachedDepth = 0.0f;
    float farCachedDir[3] = {};
    float farFromWorld[16] = {};

    // FIX-SCN16: far character sun shadow map (2048x2048, half=1000, 800 ahead)
    VkImage charFarDepthImage = VK_NULL_HANDLE;
    VkDeviceMemory charFarDepthMem = VK_NULL_HANDLE;
    VkImageView charFarDepthView = VK_NULL_HANDLE;
    bool charFarMapValid = false;
    bool charFarLayoutInit = false;
    float charFarFromWorld[16] = {};
};

RdSceneryVkState s_scn;

void sceneryDestroyBuffer(BufferCopy &b)
{
    if (s_vk.device == VK_NULL_HANDLE)
        return;
    if (b.buffer != VK_NULL_HANDLE)
    {
        vkDestroyBuffer(s_vk.device, b.buffer, nullptr);
        b.buffer = VK_NULL_HANDLE;
    }
    if (b.memory != VK_NULL_HANDLE)
    {
        vkFreeMemory(s_vk.device, b.memory, nullptr);
        b.memory = VK_NULL_HANDLE;
    }
    b.mapped = nullptr;
}

void sceneryTickRetired()
{
    if (s_vk.curFrame == s_scn.lastTickCurFrame && s_vk.cmd == s_scn.lastTickCmd) // FEAT-SCN5: count each real frame once
        return;
    s_scn.lastTickCurFrame = s_vk.curFrame; // FEAT-SCN5
    s_scn.lastTickCmd = s_vk.cmd; // FEAT-SCN5

    for (size_t i = 0; i < s_scn.retired.size();)
    {
        if (s_scn.retired[i].framesLeft > 0)
            s_scn.retired[i].framesLeft--;
        if (s_scn.retired[i].framesLeft == 0)
        {
            sceneryDestroyBuffer(s_scn.retired[i].buf);
            s_scn.retired[i] = s_scn.retired.back();
            s_scn.retired.pop_back();
        }
        else
        {
            ++i;
        }
    }
}

void sceneryRetireActiveBuffers()
{
    const uint32_t delay = std::max(1u, s_vk.framesInFlight);
    if (s_scn.vertexBuffer.buffer != VK_NULL_HANDLE || s_scn.vertexBuffer.memory != VK_NULL_HANDLE)
    {
        s_scn.retired.push_back(RdSceneryRetiredBuf{s_scn.vertexBuffer, delay});
        s_scn.vertexBuffer = BufferCopy{};
    }
    if (s_scn.indexBuffer.buffer != VK_NULL_HANDLE || s_scn.indexBuffer.memory != VK_NULL_HANDLE)
    {
        s_scn.retired.push_back(RdSceneryRetiredBuf{s_scn.indexBuffer, delay});
        s_scn.indexBuffer = BufferCopy{};
    }
    if (s_scn.triIndexBuffer.buffer != VK_NULL_HANDLE || s_scn.triIndexBuffer.memory != VK_NULL_HANDLE) // FEAT-SCN4
    {
        s_scn.retired.push_back(RdSceneryRetiredBuf{s_scn.triIndexBuffer, delay});
        s_scn.triIndexBuffer = BufferCopy{};
    }
    s_scn.vertexCount = 0;
    s_scn.indexCount = 0;
    s_scn.triIndexCount = 0; // FEAT-SCN4
}

bool sceneryEnsureBuffers()
{
    sceneryTickRetired();

    uint64_t gen = 0;
    const std::shared_ptr<const RdScenery> scenery = ps2xSceneryCurrent(gen);
    if (!scenery || scenery->pieces.empty())
    {
        if (s_scn.vertexBuffer.buffer != VK_NULL_HANDLE || s_scn.indexBuffer.buffer != VK_NULL_HANDLE)
        {
            sceneryRetireActiveBuffers();
            s_scn.uploadedGen = 0;
        }
        return false;
    }

    if (gen == s_scn.uploadedGen &&
        s_scn.vertexBuffer.buffer != VK_NULL_HANDLE &&
        s_scn.indexBuffer.buffer != VK_NULL_HANDLE &&
        s_scn.triIndexBuffer.buffer != VK_NULL_HANDLE) // FEAT-SCN4
    {
        return true;
    }

    size_t totalFloats = 0;
    size_t totalTris = 0;
    for (const RdSceneryPiece &p : scenery->pieces)
    {
        totalFloats += p.positions.size();
        totalTris += p.indices.size() / 3u;
    }
    if (totalFloats < 9u || totalTris == 0)
        return false;

    std::vector<float> verts;
    verts.reserve(totalFloats);
    std::vector<uint64_t> edgeKeys;
    edgeKeys.reserve(totalTris * 3u);
    std::vector<uint32_t> triIndices; // FEAT-SCN4
    triIndices.reserve(totalTris * 3u); // FEAT-SCN4
    std::vector<uint32_t> pFirstTri(scenery->pieces.size(), 0u); // FEAT-T5
    std::vector<uint32_t> pTriCount(scenery->pieces.size(), 0u); // FEAT-T5
    std::vector<std::array<float, 3>> pPivots(scenery->pieces.size(), {0.0f, 0.0f, 0.0f}); // FEAT-T5

    uint32_t baseVertex = 0;
    for (size_t pi = 0; pi < scenery->pieces.size(); ++pi)
    {
        const RdSceneryPiece &p = scenery->pieces[pi];
        const uint32_t pieceVerts = static_cast<uint32_t>(p.positions.size() / 3u);
        if (pieceVerts == 0 || p.indices.size() < 3u)
            continue;
        float mnX = 1e30f, mnY = 1e30f, mnZ = 1e30f, mxX = -1e30f, mxZ = -1e30f;
        for (uint32_t vi = 0; vi < pieceVerts; ++vi)
        {
            const float px = p.positions[vi * 3u + 0u];
            const float py = p.positions[vi * 3u + 1u];
            const float pz = p.positions[vi * 3u + 2u];
            mnX = std::min(mnX, px); mxX = std::max(mxX, px);
            mnY = std::min(mnY, py);
            mnZ = std::min(mnZ, pz); mxZ = std::max(mxZ, pz);
        }
        pPivots[pi] = {0.5f * (mnX + mxX), mnY, 0.5f * (mnZ + mxZ)};
        pFirstTri[pi] = static_cast<uint32_t>(triIndices.size());
        verts.insert(verts.end(), p.positions.begin(), p.positions.end());

        const size_t triCount = p.indices.size() / 3u;
        for (size_t t = 0; t < triCount; ++t)
        {
            const uint32_t v0 = p.indices[t * 3u + 0u];
            const uint32_t v1 = p.indices[t * 3u + 1u];
            const uint32_t v2 = p.indices[t * 3u + 2u];
            if (v0 >= pieceVerts || v1 >= pieceVerts || v2 >= pieceVerts)
                continue;
            if (!p.noShadowCast) // FIX-SCN19: water/foam receives but does not cast sun shadows
            {
                triIndices.push_back(baseVertex + v0); // FEAT-SCN4
                triIndices.push_back(baseVertex + v1); // FEAT-SCN4
                triIndices.push_back(baseVertex + v2); // FEAT-SCN4
            }
            const uint32_t e[3][2] = {{v0, v1}, {v1, v2}, {v2, v0}};
            for (int k = 0; k < 3; ++k)
            {
                const uint32_t a = baseVertex + std::min(e[k][0], e[k][1]);
                const uint32_t b = baseVertex + std::max(e[k][0], e[k][1]);
                if (a != b)
                    edgeKeys.push_back((static_cast<uint64_t>(a) << 32u) | static_cast<uint64_t>(b));
            }
        }
        pTriCount[pi] = static_cast<uint32_t>(triIndices.size()) - pFirstTri[pi];
        baseVertex += pieceVerts;
    }

    if (verts.empty() || edgeKeys.empty() || triIndices.empty()) // FEAT-SCN4
        return false;

    std::sort(edgeKeys.begin(), edgeKeys.end());
    edgeKeys.erase(std::unique(edgeKeys.begin(), edgeKeys.end()), edgeKeys.end());

    std::vector<uint32_t> indices;
    indices.reserve(edgeKeys.size() * 2u);
    for (uint64_t key : edgeKeys)
    {
        indices.push_back(static_cast<uint32_t>(key >> 32u));
        indices.push_back(static_cast<uint32_t>(key & 0xFFFFFFFFu));
    }

    BufferCopy newVb{};
    BufferCopy newIb{};
    BufferCopy newTib{}; // FEAT-SCN4
    const VkDeviceSize vbBytes = static_cast<VkDeviceSize>(verts.size() * sizeof(float));
    const VkDeviceSize ibBytes = static_cast<VkDeviceSize>(indices.size() * sizeof(uint32_t));
    const VkDeviceSize tibBytes = static_cast<VkDeviceSize>(triIndices.size() * sizeof(uint32_t)); // FEAT-SCN4
    if (!createHostBuffer(vbBytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, newVb) ||
        !createHostBuffer(ibBytes, VK_BUFFER_USAGE_INDEX_BUFFER_BIT, newIb) ||
        !createHostBuffer(tibBytes, VK_BUFFER_USAGE_INDEX_BUFFER_BIT, newTib)) // FEAT-SCN4
    {
        sceneryDestroyBuffer(newVb);
        sceneryDestroyBuffer(newIb);
        sceneryDestroyBuffer(newTib); // FEAT-SCN4
        return false;
    }

    std::memcpy(newVb.mapped, verts.data(), static_cast<size_t>(vbBytes));
    std::memcpy(newIb.mapped, indices.data(), static_cast<size_t>(ibBytes));
    std::memcpy(newTib.mapped, triIndices.data(), static_cast<size_t>(tibBytes)); // FEAT-SCN4

    sceneryRetireActiveBuffers();
    s_scn.vertexBuffer = newVb;
    s_scn.indexBuffer = newIb;
    s_scn.triIndexBuffer = newTib; // FEAT-SCN4
    s_scn.cpuVerts = std::move(verts); // FIX-SCN14
    s_scn.vertexCount = s_scn.cpuVerts.size() / 3u;
    s_scn.indexCount = indices.size();
    s_scn.triIndexCount = triIndices.size(); // FEAT-SCN4
    s_scn.uploadedGen = gen;
    s_scn.pieceFirstTriIdx = std::move(pFirstTri); // FEAT-T5
    s_scn.pieceTriIdxCount = std::move(pTriCount); // FEAT-T5
    s_scn.piecePivots = std::move(pPivots); // FEAT-T5

    const size_t lineCount = s_scn.indexCount / 2u; // FEAT-SCN4
    if (s_scn.vertexCount != s_scn.lastLoggedVerts || lineCount != s_scn.lastLoggedLines) // FEAT-SCN4
    {
        s_scn.lastLoggedVerts = s_scn.vertexCount; // FEAT-SCN4
        s_scn.lastLoggedLines = lineCount; // FEAT-SCN4
        ps2xSafeLog("[scenery] gpu verts=%zu lines=%zu\n", s_scn.vertexCount, lineCount);
    }
    if (ps2xReadyLogEnabled()) // PROBE-T100
    {
        static uint64_t s_readyScnGpuSeq = 0;
        const uint64_t rseq = ps2xReadyStageSeq();
        if (rseq != 0 && rseq != s_readyScnGpuSeq)
        {
            s_readyScnGpuSeq = rseq;
            ps2xReadyLog(nullptr, "ready", "item=scenery_gpu verts=%zu tris=%zu",
                         s_scn.vertexCount, s_scn.triIndexCount / 3u);
        }
    }
    return true;
}

bool sceneryEnsurePipeline()
{
    constexpr VkFormat kColorFmt = VK_FORMAT_R8G8B8A8_UNORM; // FIX-SCN2
    if (s_vk.device == VK_NULL_HANDLE) // FIX-SCN2
        return false;

    if (s_scn.pipeline != VK_NULL_HANDLE &&
        s_scn.pipelineSamples == s_vk.msaaSamples &&
        s_scn.pipelineFormat == kColorFmt) // FIX-SCN2
    {
        return true;
    }

    if (s_scn.pipeline != VK_NULL_HANDLE)
    {
        vkDestroyPipeline(s_vk.device, s_scn.pipeline, nullptr);
        s_scn.pipeline = VK_NULL_HANDLE;
    }

    if (s_scn.pipeLayout == VK_NULL_HANDLE)
    {
        const VkPushConstantRange pcr{VK_SHADER_STAGE_VERTEX_BIT, 0, 64u};
        VkPipelineLayoutCreateInfo plci{};
        plci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        plci.pushConstantRangeCount = 1;
        plci.pPushConstantRanges = &pcr;
        if (vkCreatePipelineLayout(s_vk.device, &plci, nullptr, &s_scn.pipeLayout) != VK_SUCCESS)
            return false;
    }

    const std::filesystem::path shaderDir = getExeDir() / "shaders";
    const VkShaderModule vert = createShaderModuleFromFile(shaderDir / "scenery_lines.vert.spv"); // FIX-SCN2
    const VkShaderModule frag = createShaderModuleFromFile(shaderDir / "scenery_lines.frag.spv"); // FIX-SCN2
    if (vert == VK_NULL_HANDLE || frag == VK_NULL_HANDLE)
    {
        if (vert != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, vert, nullptr);
        if (frag != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, frag, nullptr);
        return false;
    }

    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vert;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = frag;
    stages[1].pName = "main";

    const VkVertexInputBindingDescription vbd{0, sizeof(float) * 3u, VK_VERTEX_INPUT_RATE_VERTEX};
    const VkVertexInputAttributeDescription vad{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0};
    VkPipelineVertexInputStateCreateInfo vi{};
    vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vi.vertexBindingDescriptionCount = 1;
    vi.pVertexBindingDescriptions = &vbd;
    vi.vertexAttributeDescriptionCount = 1;
    vi.pVertexAttributeDescriptions = &vad;

    VkPipelineInputAssemblyStateCreateInfo ia{};
    ia.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    ia.topology = VK_PRIMITIVE_TOPOLOGY_LINE_LIST;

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
    ms.rasterizationSamples = s_vk.msaaSamples;

    VkPipelineDepthStencilStateCreateInfo ds{};
    ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    ds.depthTestEnable = VK_FALSE;
    ds.depthWriteEnable = VK_FALSE;

    VkPipelineColorBlendAttachmentState cbAtt{};
    cbAtt.blendEnable = VK_FALSE;
    cbAtt.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                           VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo cb{};
    cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    cb.attachmentCount = 1;
    cb.pAttachments = &cbAtt;

    const VkDynamicState dynStates[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dyn{};
    dyn.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dyn.dynamicStateCount = 2;
    dyn.pDynamicStates = dynStates;

    VkPipelineRenderingCreateInfo rend{};
    rend.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    rend.colorAttachmentCount = 1;
    rend.pColorAttachmentFormats = &kColorFmt; // FIX-SCN2
    rend.depthAttachmentFormat = VK_FORMAT_D32_SFLOAT; // FIX-SCN2

    VkGraphicsPipelineCreateInfo gpci{};
    gpci.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    gpci.pNext = &rend;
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
    gpci.layout = s_scn.pipeLayout;

    const VkResult res = vkCreateGraphicsPipelines(s_vk.device, VK_NULL_HANDLE, 1, &gpci, nullptr, &s_scn.pipeline);
    vkDestroyShaderModule(s_vk.device, vert, nullptr);
    vkDestroyShaderModule(s_vk.device, frag, nullptr);
    if (res != VK_SUCCESS)
    {
        s_scn.pipeline = VK_NULL_HANDLE;
        return false;
    }

    s_scn.pipelineSamples = s_vk.msaaSamples;
    s_scn.pipelineFormat = kColorFmt; // FIX-SCN2
    return true;
}

void sceneryDrawLines(const float clipFromWorld[16])
{
    if (!clipFromWorld || s_vk.cmd == VK_NULL_HANDLE)
        return;
    if (s_vk.enh3dViewport.width < 1.0f || s_vk.enh3dViewport.height < 1.0f)
        return;
    if (!sceneryEnsureBuffers() || !sceneryEnsurePipeline())
        return;

    ensureRenderPass(false, 0.0f, 0.0f, 0.0f, 1.0f);

    const VkViewport vp = s_vk.enh3dViewport;
    const int32_t sx0 = std::max<int32_t>(0, static_cast<int32_t>(std::floor(vp.x)));
    const int32_t sy0 = std::max<int32_t>(0, static_cast<int32_t>(std::floor(vp.y)));
    const int32_t sx1 = std::min<int32_t>(static_cast<int32_t>(s_vk.targetW), static_cast<int32_t>(std::ceil(vp.x + vp.width)));
    const int32_t sy1 = std::min<int32_t>(static_cast<int32_t>(s_vk.targetH), static_cast<int32_t>(std::ceil(vp.y + vp.height)));
    if (sx1 <= sx0 || sy1 <= sy0)
        return;

    const VkRect2D scissor{{sx0, sy0}, {static_cast<uint32_t>(sx1 - sx0), static_cast<uint32_t>(sy1 - sy0)}};
    const VkDeviceSize vbOffset = 0;

    vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_scn.pipeline);
    vkCmdSetViewport(s_vk.cmd, 0, 1, &vp);
    vkCmdSetScissor(s_vk.cmd, 0, 1, &scissor);
    vkCmdPushConstants(s_vk.cmd, s_scn.pipeLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, 64u, clipFromWorld);
    vkCmdBindVertexBuffers(s_vk.cmd, 0, 1, &s_scn.vertexBuffer.buffer, &vbOffset);
    vkCmdBindIndexBuffer(s_vk.cmd, s_scn.indexBuffer.buffer, 0, VK_INDEX_TYPE_UINT32);
    vkCmdDrawIndexed(s_vk.cmd, static_cast<uint32_t>(s_scn.indexCount), 1, 0, 0, 0);
}

constexpr uint32_t kSunMapSize = 4096u; // FEAT-SCN4
constexpr float kSunHalfExtent = 250.0f; // FEAT-SCN4 FIX-SCN14: near map half extent
constexpr float kSunHalfDepth = 4000.0f; // FEAT-SCN4
constexpr float kFarMaxHalfExtent = 4000.0f; // FIX-SCN14
constexpr float kFarSnapStep = 500.0f; // FIX-SCN14
constexpr uint32_t kCharMapSize = 2048u; // FEAT-SCN10
constexpr float kCharHalfExtent = 200.0f; // FEAT-SCN10
constexpr float kCharHalfDepth = 4000.0f; // FEAT-SCN10
constexpr float kCharFarHalfExtent = 1000.0f; // FIX-SCN16
constexpr float kCharFarHalfDepth = 4000.0f; // FIX-SCN16

bool sceneryEnsureSunResources() // FEAT-SCN4
{
    if (s_vk.device == VK_NULL_HANDLE)
        return false;

    if (s_scn.sunCompareSampler == VK_NULL_HANDLE)
    {
        VkSamplerCreateInfo sci{};
        sci.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        sci.magFilter = VK_FILTER_LINEAR;
        sci.minFilter = VK_FILTER_LINEAR;
        sci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        sci.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sci.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sci.compareEnable = VK_TRUE;
        sci.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
        if (vkCreateSampler(s_vk.device, &sci, nullptr, &s_scn.sunCompareSampler) != VK_SUCCESS)
            return false;
    }

    if (s_scn.dummyDepthImage == VK_NULL_HANDLE)
    {
        if (!createImageAndView(1u, 1u, VK_FORMAT_D32_SFLOAT, VK_SAMPLE_COUNT_1_BIT,
                                VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                VK_IMAGE_ASPECT_DEPTH_BIT, s_scn.dummyDepthImage, s_scn.dummyDepthMem,
                                s_scn.dummyDepthView))
            return false;
        s_scn.dummyLayoutInit = false;
    }

    if (s_scn.sunDepthImage == VK_NULL_HANDLE)
    {
        if (!createImageAndView(kSunMapSize, kSunMapSize, VK_FORMAT_D32_SFLOAT, VK_SAMPLE_COUNT_1_BIT,
                                VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                VK_IMAGE_ASPECT_DEPTH_BIT, s_scn.sunDepthImage, s_scn.sunDepthMem,
                                s_scn.sunDepthView))
            return false;
        s_scn.sunLayoutInit = false;
        s_scn.sunMapValid = false;
    }

    if (s_scn.charDepthImage == VK_NULL_HANDLE) // FEAT-SCN10
    {
        if (!createImageAndView(kCharMapSize, kCharMapSize, VK_FORMAT_D32_SFLOAT, VK_SAMPLE_COUNT_1_BIT,
                                VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                VK_IMAGE_ASPECT_DEPTH_BIT, s_scn.charDepthImage, s_scn.charDepthMem,
                                s_scn.charDepthView))
            return false;
        s_scn.charLayoutInit = false;
        s_scn.charMapValid = false;
    }

    if (s_scn.farDepthImage == VK_NULL_HANDLE) // FIX-SCN14
    {
        if (!createImageAndView(kSunMapSize, kSunMapSize, VK_FORMAT_D32_SFLOAT, VK_SAMPLE_COUNT_1_BIT,
                                VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                VK_IMAGE_ASPECT_DEPTH_BIT, s_scn.farDepthImage, s_scn.farDepthMem,
                                s_scn.farDepthView))
            return false;
        s_scn.farLayoutInit = false;
        s_scn.farMapValid = false;
    }

    if (s_scn.charFarDepthImage == VK_NULL_HANDLE) // FIX-SCN16
    {
        if (!createImageAndView(kCharMapSize, kCharMapSize, VK_FORMAT_D32_SFLOAT, VK_SAMPLE_COUNT_1_BIT,
                                VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                VK_IMAGE_ASPECT_DEPTH_BIT, s_scn.charFarDepthImage, s_scn.charFarDepthMem,
                                s_scn.charFarDepthView))
            return false;
        s_scn.charFarLayoutInit = false;
        s_scn.charFarMapValid = false;
    }

    if (!s_scn.dummyLayoutInit && s_vk.cmd != VK_NULL_HANDLE)
    {
        imageBarrier(s_vk.cmd, s_scn.dummyDepthImage, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                     VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                     VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);

        VkRenderingAttachmentInfo depthAtt{};
        depthAtt.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        depthAtt.imageView = s_scn.dummyDepthView;
        depthAtt.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        depthAtt.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        depthAtt.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        depthAtt.clearValue.depthStencil = {1.0f, 0u};

        VkRenderingInfo ri{};
        ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
        ri.renderArea = {{0, 0}, {1u, 1u}};
        ri.layerCount = 1;
        ri.pDepthAttachment = &depthAtt;
        vkCmdBeginRendering(s_vk.cmd, &ri);
        vkCmdEndRendering(s_vk.cmd);

        imageBarrier(s_vk.cmd, s_scn.dummyDepthImage, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                     VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
        s_scn.dummyLayoutInit = true;
    }

    return true;
}

bool sceneryEnsureSunPipeline() // FEAT-SCN4
{
    if (s_scn.sunPipeline != VK_NULL_HANDLE)
        return true;
    if (s_vk.device == VK_NULL_HANDLE)
        return false;

    if (s_scn.sunPipeLayout == VK_NULL_HANDLE)
    {
        const VkPushConstantRange pcr{VK_SHADER_STAGE_VERTEX_BIT, 0, 64u};
        VkPipelineLayoutCreateInfo plci{};
        plci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        plci.pushConstantRangeCount = 1;
        plci.pPushConstantRanges = &pcr;
        if (vkCreatePipelineLayout(s_vk.device, &plci, nullptr, &s_scn.sunPipeLayout) != VK_SUCCESS)
            return false;
    }

    const std::filesystem::path shaderDir = getExeDir() / "shaders";
    const VkShaderModule vert = createShaderModuleFromFile(shaderDir / "scenery_sun.vert.spv");
    if (vert == VK_NULL_HANDLE)
        return false;

    VkPipelineShaderStageCreateInfo stage{};
    stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stage.stage = VK_SHADER_STAGE_VERTEX_BIT;
    stage.module = vert;
    stage.pName = "main";

    const VkVertexInputBindingDescription vbd{0, sizeof(float) * 3u, VK_VERTEX_INPUT_RATE_VERTEX};
    const VkVertexInputAttributeDescription vad{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0};
    VkPipelineVertexInputStateCreateInfo vi{};
    vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vi.vertexBindingDescriptionCount = 1;
    vi.pVertexBindingDescriptions = &vbd;
    vi.vertexAttributeDescriptionCount = 1;
    vi.pVertexAttributeDescriptions = &vad;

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
    rs.depthBiasEnable = VK_TRUE; // FIX-SCN18
    rs.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo ms{};
    ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineDepthStencilStateCreateInfo ds{};
    ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    ds.depthTestEnable = VK_TRUE;
    ds.depthWriteEnable = VK_TRUE;
    ds.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;

    VkPipelineColorBlendStateCreateInfo cb{};
    cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;

    const VkDynamicState dynStates[3] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_DEPTH_BIAS}; // FIX-SCN18
    VkPipelineDynamicStateCreateInfo dyn{};
    dyn.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dyn.dynamicStateCount = 3; // FIX-SCN18
    dyn.pDynamicStates = dynStates;

    VkPipelineRenderingCreateInfo rend{};
    rend.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    rend.depthAttachmentFormat = VK_FORMAT_D32_SFLOAT;

    VkGraphicsPipelineCreateInfo gpci{};
    gpci.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    gpci.pNext = &rend;
    gpci.stageCount = 1;
    gpci.pStages = &stage;
    gpci.pVertexInputState = &vi;
    gpci.pInputAssemblyState = &ia;
    gpci.pViewportState = &vp;
    gpci.pRasterizationState = &rs;
    gpci.pMultisampleState = &ms;
    gpci.pDepthStencilState = &ds;
    gpci.pColorBlendState = &cb;
    gpci.pDynamicState = &dyn;
    gpci.layout = s_scn.sunPipeLayout;

    const VkResult res = vkCreateGraphicsPipelines(s_vk.device, VK_NULL_HANDLE, 1, &gpci, nullptr, &s_scn.sunPipeline);
    vkDestroyShaderModule(s_vk.device, vert, nullptr);
    if (res != VK_SUCCESS)
    {
        s_scn.sunPipeline = VK_NULL_HANDLE;
        return false;
    }
    return true;
}

bool sceneryUpdateSunMap(const float camPos[3], const float camFwd[3], const float sunDir[3]) // FEAT-SCN4 FIX-SCN14
{
    if (!camPos || !camFwd || !sunDir || s_vk.cmd == VK_NULL_HANDLE)
        return false;
    if (!sceneryEnsureSunResources())
    {
        s_scn.sunMapValid = false;
        return false;
    }
    if (!sceneryEnsureBuffers() || !sceneryEnsureSunPipeline() || s_scn.triIndexCount == 0)
    {
        s_scn.sunMapValid = false;
        return false;
    }

    const float len = std::sqrt(sunDir[0] * sunDir[0] + sunDir[1] * sunDir[1] + sunDir[2] * sunDir[2]);
    if (!(len > 1e-4f))
    {
        s_scn.sunMapValid = false;
        return false;
    }
    const float sx = sunDir[0] / len;
    const float sy = sunDir[1] / len;
    const float sz = sunDir[2] / len;

    // World up is +Y (use +X if sun is near vertical).
    float rx = 0.0f, ry = 0.0f, rz = 0.0f;
    if (std::fabs(sy) > 0.99f)
    {
        rx = 0.0f; ry = -sz; rz = sy;
    }
    else
    {
        rx = sz; ry = 0.0f; rz = -sx;
    }
    const float rLen = std::sqrt(rx * rx + ry * ry + rz * rz);
    if (!(rLen > 1e-5f))
    {
        s_scn.sunMapValid = false;
        return false;
    }
    rx /= rLen; ry /= rLen; rz /= rLen;
    const float ux = sy * rz - sz * ry;
    const float uy = sz * rx - sx * rz;
    const float uz = sx * ry - sy * rx;

    float fx = camFwd[0], fy = camFwd[1], fz = camFwd[2];
    const float fLen = std::sqrt(fx * fx + fy * fy + fz * fz);
    if (fLen > 1e-5f) { fx /= fLen; fy /= fLen; fz /= fLen; }
    else { fx = 0.0f; fy = 0.0f; fz = 1.0f; }
    const float target[3] = {camPos[0] + fx * 150.0f, camPos[1] + fy * 150.0f, camPos[2] + fz * 150.0f}; // FIX-SCN14

    const float texelWorld = (2.0f * kSunHalfExtent) / static_cast<float>(kSunMapSize);
    const float camLx = target[0] * rx + target[1] * ry + target[2] * rz;
    const float camLy = target[0] * ux + target[1] * uy + target[2] * uz;
    const float camLz = -(target[0] * sx + target[1] * sy + target[2] * sz);

    const int64_t snapX = static_cast<int64_t>(std::llround(camLx / texelWorld));
    const int64_t snapY = static_cast<int64_t>(std::llround(camLy / texelWorld));

    const bool dirChanged = std::fabs(sx - s_scn.sunCachedDir[0]) > 1e-5f ||
                            std::fabs(sy - s_scn.sunCachedDir[1]) > 1e-5f ||
                            std::fabs(sz - s_scn.sunCachedDir[2]) > 1e-5f;
    const bool needRedraw = !s_scn.sunMapValid ||
                            !s_scn.sunLayoutInit ||
                            s_scn.uploadedGen != s_scn.sunCachedGen ||
                            snapX != s_scn.sunCachedSnapX ||
                            snapY != s_scn.sunCachedSnapY ||
                            std::fabs(camLz - s_scn.sunCachedCamLz) > 500.0f ||
                            dirChanged;

    if (!needRedraw)
        return true;

    const float centerLx = static_cast<float>(snapX) * texelWorld;
    const float centerLy = static_cast<float>(snapY) * texelWorld;
    const float invHalf = 1.0f / kSunHalfExtent;
    const float invDepth = 1.0f / (2.0f * kSunHalfDepth);

    // Column-major ortho projection into Vulkan NDC z in [0, 1].
    s_scn.sunFromWorld[0] = rx * invHalf;
    s_scn.sunFromWorld[1] = ux * invHalf;
    s_scn.sunFromWorld[2] = -sx * invDepth;
    s_scn.sunFromWorld[3] = 0.0f;

    s_scn.sunFromWorld[4] = ry * invHalf;
    s_scn.sunFromWorld[5] = uy * invHalf;
    s_scn.sunFromWorld[6] = -sy * invDepth;
    s_scn.sunFromWorld[7] = 0.0f;

    s_scn.sunFromWorld[8] = rz * invHalf;
    s_scn.sunFromWorld[9] = uz * invHalf;
    s_scn.sunFromWorld[10] = -sz * invDepth;
    s_scn.sunFromWorld[11] = 0.0f;

    s_scn.sunFromWorld[12] = -centerLx * invHalf;
    s_scn.sunFromWorld[13] = -centerLy * invHalf;
    s_scn.sunFromWorld[14] = (-camLz + kSunHalfDepth) * invDepth;
    s_scn.sunFromWorld[15] = 1.0f;

    const VkImageLayout oldLayout = s_scn.sunLayoutInit
        ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL
        : VK_IMAGE_LAYOUT_UNDEFINED;
    const VkPipelineStageFlags2 srcStage = s_scn.sunLayoutInit
        ? VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT
        : VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT;
    const VkAccessFlags2 srcAccess = s_scn.sunLayoutInit ? VK_ACCESS_2_SHADER_READ_BIT : 0;

    imageBarrier(s_vk.cmd, s_scn.sunDepthImage, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                 srcStage, srcAccess,
                 VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 oldLayout, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);

    VkRenderingAttachmentInfo depthAtt{};
    depthAtt.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    depthAtt.imageView = s_scn.sunDepthView;
    depthAtt.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    depthAtt.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depthAtt.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    depthAtt.clearValue.depthStencil = {1.0f, 0u};

    VkRenderingInfo ri{};
    ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    ri.renderArea = {{0, 0}, {kSunMapSize, kSunMapSize}};
    ri.layerCount = 1;
    ri.pDepthAttachment = &depthAtt;

    const VkViewport vp{0.0f, 0.0f, static_cast<float>(kSunMapSize), static_cast<float>(kSunMapSize), 0.0f, 1.0f};
    const VkRect2D sc{{0, 0}, {kSunMapSize, kSunMapSize}};
    const VkDeviceSize vbOffset = 0;

    vkCmdBeginRendering(s_vk.cmd, &ri);
    vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_scn.sunPipeline);
    vkCmdSetViewport(s_vk.cmd, 0, 1, &vp);
    vkCmdSetScissor(s_vk.cmd, 0, 1, &sc);
    vkCmdSetDepthBias(s_vk.cmd, 0.0f, 0.0f, 0.0f); // FIX-SCN18: near map unchanged
    vkCmdPushConstants(s_vk.cmd, s_scn.sunPipeLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, 64u, s_scn.sunFromWorld);
    vkCmdBindVertexBuffers(s_vk.cmd, 0, 1, &s_scn.vertexBuffer.buffer, &vbOffset);
    vkCmdBindIndexBuffer(s_vk.cmd, s_scn.triIndexBuffer.buffer, 0, VK_INDEX_TYPE_UINT32);
    vkCmdDrawIndexed(s_vk.cmd, static_cast<uint32_t>(s_scn.triIndexCount), 1, 0, 0, 0);
    { // FEAT-T5: draw cloned scenery pieces into near sun shadow map
        const RdLampSnapshot cloneSnap = ps2xLampsSnapshot();
        for (const RdClone &cl : cloneSnap.clones)
        {
            size_t pi = 0;
            if (!ps2xSceneryFindPieceIndex(cl.source, pi) || pi >= s_scn.pieceTriIdxCount.size() || s_scn.pieceTriIdxCount[pi] == 0u)
                continue;
            const float *piv = s_scn.piecePivots[pi].data();
            const float yawRad = cl.yaw * (3.14159265358979323846f / 180.0f);
            const float c = std::cos(yawRad) * cl.scale;
            const float s = std::sin(yawRad) * cl.scale;
            const float sc = cl.scale;
            const float model[16] = {
                c, 0.0f, -s, 0.0f,
                0.0f, sc, 0.0f, 0.0f,
                s, 0.0f, c, 0.0f,
                cl.pos[0] - (c * piv[0] + s * piv[2]),
                cl.pos[1] - sc * piv[1],
                cl.pos[2] - (-s * piv[0] + c * piv[2]),
                1.0f};
            float mvp[16]{};
            for (int col = 0; col < 4; ++col)
                for (int row = 0; row < 4; ++row)
                    mvp[col * 4 + row] = s_scn.sunFromWorld[0 * 4 + row] * model[col * 4 + 0] +
                                         s_scn.sunFromWorld[1 * 4 + row] * model[col * 4 + 1] +
                                         s_scn.sunFromWorld[2 * 4 + row] * model[col * 4 + 2] +
                                         s_scn.sunFromWorld[3 * 4 + row] * model[col * 4 + 3];
            vkCmdPushConstants(s_vk.cmd, s_scn.sunPipeLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, 64u, mvp);
            vkCmdDrawIndexed(s_vk.cmd, s_scn.pieceTriIdxCount[pi], 1, s_scn.pieceFirstTriIdx[pi], 0, 0);
        }
    }
    vkCmdEndRendering(s_vk.cmd);

    imageBarrier(s_vk.cmd, s_scn.sunDepthImage, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);

    s_scn.sunLayoutInit = true;
    s_scn.sunMapValid = true;
    if (ps2xReadyLogEnabled()) // PROBE-T100
    {
        static uint64_t s_readySunSeq = 0;
        const uint64_t rseq = ps2xReadyStageSeq();
        if (rseq != 0 && rseq != s_readySunSeq)
        {
            s_readySunSeq = rseq;
            ps2xReadyLog(nullptr, "ready", "item=shadow_sun");
        }
    }
    s_scn.sunCachedGen = s_scn.uploadedGen;
    s_scn.sunCachedSnapX = snapX;
    s_scn.sunCachedSnapY = snapY;
    s_scn.sunCachedCamLz = camLz;
    s_scn.sunCachedDir[0] = sx;
    s_scn.sunCachedDir[1] = sy;
    s_scn.sunCachedDir[2] = sz;
    return true;
}

void scenerySunUniforms(float outSunFromWorld[16], float outParams[4]) // FEAT-SCN4
{
    const float texelUv = 1.0f / static_cast<float>(kSunMapSize);
    if (s_scn.sunMapValid)
    {
        std::memcpy(outSunFromWorld, s_scn.sunFromWorld, 64u);
        outParams[0] = 1.0f;
    }
    else
    {
        std::memset(outSunFromWorld, 0, 64u);
        outParams[0] = 0.0f;
    }
    outParams[1] = texelUv;
    outParams[2] = kSunHalfExtent; // FIX-SCN14
    outParams[3] = 2.0f * kSunHalfDepth; // FIX-SCN14
}

VkImageView scenerySunView() // FEAT-SCN4
{
    return s_scn.sunMapValid ? s_scn.sunDepthView : s_scn.dummyDepthView;
}

bool sceneryUpdateFarMap(const float camPos[3], const float sunDir[3]) // FIX-SCN14
{
    if (!camPos || !sunDir || s_vk.cmd == VK_NULL_HANDLE)
        return false;
    if (!sceneryEnsureSunResources() || !sceneryEnsureBuffers() || !sceneryEnsureSunPipeline() ||
        s_scn.triIndexCount == 0 || s_scn.cpuVerts.size() < 9u)
    {
        s_scn.farMapValid = false;
        return false;
    }

    const float len = std::sqrt(sunDir[0] * sunDir[0] + sunDir[1] * sunDir[1] + sunDir[2] * sunDir[2]);
    if (!(len > 1e-4f))
    {
        s_scn.farMapValid = false;
        return false;
    }
    const float sx = sunDir[0] / len;
    const float sy = sunDir[1] / len;
    const float sz = sunDir[2] / len;

    float rx = 0.0f, ry = 0.0f, rz = 0.0f;
    if (std::fabs(sy) > 0.99f) { rx = 0.0f; ry = -sz; rz = sy; }
    else { rx = sz; ry = 0.0f; rz = -sx; }
    const float rLen = std::sqrt(rx * rx + ry * ry + rz * rz);
    if (!(rLen > 1e-5f))
    {
        s_scn.farMapValid = false;
        return false;
    }
    rx /= rLen; ry /= rLen; rz /= rLen;
    const float ux = sy * rz - sz * ry;
    const float uy = sz * rx - sx * rz;
    const float uz = sx * ry - sy * rx;

    const bool dirChanged = std::fabs(sx - s_scn.farCachedDir[0]) > 1e-5f ||
                            std::fabs(sy - s_scn.farCachedDir[1]) > 1e-5f ||
                            std::fabs(sz - s_scn.farCachedDir[2]) > 1e-5f;
    const float camLx = camPos[0] * rx + camPos[1] * ry + camPos[2] * rz;
    const float camLy = camPos[0] * ux + camPos[1] * uy + camPos[2] * uz;
    const int64_t snapX = static_cast<int64_t>(std::llround(camLx / kFarSnapStep));
    const int64_t snapY = static_cast<int64_t>(std::llround(camLy / kFarSnapStep));

    const bool needCheck = !s_scn.farMapValid || !s_scn.farLayoutInit ||
                           s_scn.uploadedGen != s_scn.farCachedGen || dirChanged ||
                           (s_scn.farCachedClamped && (snapX != s_scn.farCachedSnapX || snapY != s_scn.farCachedSnapY));
    if (!needCheck)
        return true;

    float minX = 1e30f, maxX = -1e30f, minY = 1e30f, maxY = -1e30f, minZ = 1e30f, maxZ = -1e30f;
    const size_t nVerts = s_scn.cpuVerts.size() / 3u;
    for (size_t i = 0; i < nVerts; ++i)
    {
        const float vx = s_scn.cpuVerts[i * 3u + 0u];
        const float vy = s_scn.cpuVerts[i * 3u + 1u];
        const float vz = s_scn.cpuVerts[i * 3u + 2u];
        const float lx = vx * rx + vy * ry + vz * rz;
        const float ly = vx * ux + vy * uy + vz * uz;
        const float lz = -(vx * sx + vy * sy + vz * sz);
        if (lx < minX) minX = lx; if (lx > maxX) maxX = lx;
        if (ly < minY) minY = ly; if (ly > maxY) maxY = ly;
        if (lz < minZ) minZ = lz; if (lz > maxZ) maxZ = lz;
    }

    const float fitHalf = 0.5f * std::max(maxX - minX, maxY - minY) + 10.0f;
    const bool clamped = (fitHalf > kFarMaxHalfExtent);
    const float halfExtent = clamped ? kFarMaxHalfExtent : std::max(fitHalf, 50.0f);
    const float centerLx = clamped ? (static_cast<float>(snapX) * kFarSnapStep) : (0.5f * (minX + maxX));
    const float centerLy = clamped ? (static_cast<float>(snapY) * kFarSnapStep) : (0.5f * (minY + maxY));
    const float zMin = minZ - 20.0f;
    const float depthSpan = std::max((maxZ - minZ) + 40.0f, 100.0f);

    const float invHalf = 1.0f / halfExtent;
    const float invDepth = 1.0f / depthSpan;

    s_scn.farFromWorld[0] = rx * invHalf;
    s_scn.farFromWorld[1] = ux * invHalf;
    s_scn.farFromWorld[2] = -sx * invDepth;
    s_scn.farFromWorld[3] = 0.0f;

    s_scn.farFromWorld[4] = ry * invHalf;
    s_scn.farFromWorld[5] = uy * invHalf;
    s_scn.farFromWorld[6] = -sy * invDepth;
    s_scn.farFromWorld[7] = 0.0f;

    s_scn.farFromWorld[8] = rz * invHalf;
    s_scn.farFromWorld[9] = uz * invHalf;
    s_scn.farFromWorld[10] = -sz * invDepth;
    s_scn.farFromWorld[11] = 0.0f;

    s_scn.farFromWorld[12] = -centerLx * invHalf;
    s_scn.farFromWorld[13] = -centerLy * invHalf;
    s_scn.farFromWorld[14] = -zMin * invDepth;
    s_scn.farFromWorld[15] = 1.0f;

    const VkImageLayout oldLayout = s_scn.farLayoutInit
        ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL
        : VK_IMAGE_LAYOUT_UNDEFINED;
    const VkPipelineStageFlags2 srcStage = s_scn.farLayoutInit
        ? VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT
        : VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT;
    const VkAccessFlags2 srcAccess = s_scn.farLayoutInit ? VK_ACCESS_2_SHADER_READ_BIT : 0;

    imageBarrier(s_vk.cmd, s_scn.farDepthImage, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                 srcStage, srcAccess,
                 VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 oldLayout, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);

    VkRenderingAttachmentInfo depthAtt{};
    depthAtt.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    depthAtt.imageView = s_scn.farDepthView;
    depthAtt.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    depthAtt.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depthAtt.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    depthAtt.clearValue.depthStencil = {1.0f, 0u};

    VkRenderingInfo ri{};
    ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    ri.renderArea = {{0, 0}, {kSunMapSize, kSunMapSize}};
    ri.layerCount = 1;
    ri.pDepthAttachment = &depthAtt;

    const VkViewport vp{0.0f, 0.0f, static_cast<float>(kSunMapSize), static_cast<float>(kSunMapSize), 0.0f, 1.0f};
    const VkRect2D sc{{0, 0}, {kSunMapSize, kSunMapSize}};
    const VkDeviceSize vbOffset = 0;

    vkCmdBeginRendering(s_vk.cmd, &ri);
    vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_scn.sunPipeline);
    vkCmdSetViewport(s_vk.cmd, 0, 1, &vp);
    vkCmdSetScissor(s_vk.cmd, 0, 1, &sc);
    vkCmdSetDepthBias(s_vk.cmd, 4.0f, 0.0f, 1.5f); // FIX-SCN18: slope-scaled bias for far scenery map
    vkCmdPushConstants(s_vk.cmd, s_scn.sunPipeLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, 64u, s_scn.farFromWorld);
    vkCmdBindVertexBuffers(s_vk.cmd, 0, 1, &s_scn.vertexBuffer.buffer, &vbOffset);
    vkCmdBindIndexBuffer(s_vk.cmd, s_scn.triIndexBuffer.buffer, 0, VK_INDEX_TYPE_UINT32);
    vkCmdDrawIndexed(s_vk.cmd, static_cast<uint32_t>(s_scn.triIndexCount), 1, 0, 0, 0);
    { // FEAT-T5: draw cloned scenery pieces into far sun shadow map
        const RdLampSnapshot cloneSnap = ps2xLampsSnapshot();
        for (const RdClone &cl : cloneSnap.clones)
        {
            size_t pi = 0;
            if (!ps2xSceneryFindPieceIndex(cl.source, pi) || pi >= s_scn.pieceTriIdxCount.size() || s_scn.pieceTriIdxCount[pi] == 0u)
                continue;
            const float *piv = s_scn.piecePivots[pi].data();
            const float yawRad = cl.yaw * (3.14159265358979323846f / 180.0f);
            const float c = std::cos(yawRad) * cl.scale;
            const float s = std::sin(yawRad) * cl.scale;
            const float sc = cl.scale;
            const float model[16] = {
                c, 0.0f, -s, 0.0f,
                0.0f, sc, 0.0f, 0.0f,
                s, 0.0f, c, 0.0f,
                cl.pos[0] - (c * piv[0] + s * piv[2]),
                cl.pos[1] - sc * piv[1],
                cl.pos[2] - (-s * piv[0] + c * piv[2]),
                1.0f};
            float mvp[16]{};
            for (int col = 0; col < 4; ++col)
                for (int row = 0; row < 4; ++row)
                    mvp[col * 4 + row] = s_scn.farFromWorld[0 * 4 + row] * model[col * 4 + 0] +
                                         s_scn.farFromWorld[1 * 4 + row] * model[col * 4 + 1] +
                                         s_scn.farFromWorld[2 * 4 + row] * model[col * 4 + 2] +
                                         s_scn.farFromWorld[3 * 4 + row] * model[col * 4 + 3];
            vkCmdPushConstants(s_vk.cmd, s_scn.sunPipeLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, 64u, mvp);
            vkCmdDrawIndexed(s_vk.cmd, s_scn.pieceTriIdxCount[pi], 1, s_scn.pieceFirstTriIdx[pi], 0, 0);
        }
    }
    vkCmdEndRendering(s_vk.cmd);

    imageBarrier(s_vk.cmd, s_scn.farDepthImage, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);

    s_scn.farLayoutInit = true;
    s_scn.farMapValid = true;
    if (ps2xReadyLogEnabled()) // PROBE-T100
    {
        static uint64_t s_readyFarSeq = 0;
        const uint64_t rseq = ps2xReadyStageSeq();
        if (rseq != 0 && rseq != s_readyFarSeq)
        {
            s_readyFarSeq = rseq;
            ps2xReadyLog(nullptr, "ready", "item=shadow_far");
        }
    }
    s_scn.farCachedGen = s_scn.uploadedGen;
    s_scn.farCachedSnapX = snapX;
    s_scn.farCachedSnapY = snapY;
    s_scn.farCachedClamped = clamped;
    s_scn.farCachedHalf = halfExtent;
    s_scn.farCachedDepth = depthSpan;
    s_scn.farCachedDir[0] = sx;
    s_scn.farCachedDir[1] = sy;
    s_scn.farCachedDir[2] = sz;

    ps2xSafeLog("[sunmap] far half=%.0f depth=%.0f texel=%.2f clamped=%d\n",
                halfExtent, depthSpan, (2.0f * halfExtent) / static_cast<float>(kSunMapSize), clamped ? 1 : 0);
    return true;
}

void sceneryFarUniforms(float outFarFromWorld[16], float outParams[4]) // FIX-SCN14
{
    const float texelUv = 1.0f / static_cast<float>(kSunMapSize);
    if (s_scn.farMapValid)
    {
        std::memcpy(outFarFromWorld, s_scn.farFromWorld, 64u);
        outParams[0] = 1.0f;
        outParams[2] = s_scn.farCachedHalf;
        outParams[3] = s_scn.farCachedDepth;
    }
    else
    {
        std::memset(outFarFromWorld, 0, 64u);
        outParams[0] = 0.0f;
        outParams[2] = 0.0f;
        outParams[3] = 1.0f;
    }
    outParams[1] = texelUv;
}

VkImageView sceneryFarView() // FIX-SCN14
{
    return s_scn.farMapValid ? s_scn.farDepthView : s_scn.dummyDepthView;
}

VkSampler scenerySunSampler() // FEAT-SCN4
{
    return s_scn.sunCompareSampler;
}

bool sceneryEnsureCasterPipelines() // FEAT-SCN7
{
    constexpr VkFormat kColorFmt = VK_FORMAT_R8G8B8A8_UNORM;
    if (s_vk.device == VK_NULL_HANDLE)
        return false;
    if (s_scn.casterLinePipeline != VK_NULL_HANDLE &&
        s_scn.casterFillPipeline != VK_NULL_HANDLE &&
        s_scn.casterSamples == s_vk.msaaSamples)
    {
        return true;
    }

    if (s_scn.casterLinePipeline != VK_NULL_HANDLE)
    {
        vkDestroyPipeline(s_vk.device, s_scn.casterLinePipeline, nullptr);
        s_scn.casterLinePipeline = VK_NULL_HANDLE;
    }
    if (s_scn.casterFillPipeline != VK_NULL_HANDLE)
    {
        vkDestroyPipeline(s_vk.device, s_scn.casterFillPipeline, nullptr);
        s_scn.casterFillPipeline = VK_NULL_HANDLE;
    }

    if (s_scn.casterPipeLayout == VK_NULL_HANDLE)
    {
        const VkPushConstantRange pcr{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 96u}; // FEAT-SCN9
        VkPipelineLayoutCreateInfo plci{};
        plci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        plci.pushConstantRangeCount = 1;
        plci.pPushConstantRanges = &pcr;
        if (vkCreatePipelineLayout(s_vk.device, &plci, nullptr, &s_scn.casterPipeLayout) != VK_SUCCESS)
            return false;
    }

    const std::filesystem::path shaderDir = getExeDir() / "shaders";
    const VkShaderModule vert = createShaderModuleFromFile(shaderDir / "scenery_caster.vert.spv");
    const VkShaderModule frag = createShaderModuleFromFile(shaderDir / "scenery_caster.frag.spv");
    if (vert == VK_NULL_HANDLE || frag == VK_NULL_HANDLE)
    {
        if (vert != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, vert, nullptr);
        if (frag != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, frag, nullptr);
        return false;
    }

    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vert;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = frag;
    stages[1].pName = "main";

    const VkVertexInputBindingDescription vbd{0, 32u, VK_VERTEX_INPUT_RATE_VERTEX};
    const VkVertexInputAttributeDescription vad{0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0};
    VkPipelineVertexInputStateCreateInfo vi{};
    vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vi.vertexBindingDescriptionCount = 1;
    vi.pVertexBindingDescriptions = &vbd;
    vi.vertexAttributeDescriptionCount = 1;
    vi.pVertexAttributeDescriptions = &vad;

    VkPipelineInputAssemblyStateCreateInfo ia{};
    ia.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineViewportStateCreateInfo vp{};
    vp.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    vp.viewportCount = 1;
    vp.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rs{};
    rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rs.polygonMode = VK_POLYGON_MODE_LINE;
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo ms{};
    ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    ms.rasterizationSamples = s_vk.msaaSamples;

    VkPipelineDepthStencilStateCreateInfo ds{};
    ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    ds.depthTestEnable = VK_FALSE;
    ds.depthWriteEnable = VK_FALSE;
    ds.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;

    VkPipelineColorBlendAttachmentState cbAtt{};
    cbAtt.blendEnable = VK_FALSE;
    cbAtt.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                           VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo cb{};
    cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    cb.attachmentCount = 1;
    cb.pAttachments = &cbAtt;

    const VkDynamicState dynStates[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dyn{};
    dyn.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dyn.dynamicStateCount = 2;
    dyn.pDynamicStates = dynStates;

    VkPipelineRenderingCreateInfo rend{};
    rend.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    rend.colorAttachmentCount = 1;
    rend.pColorAttachmentFormats = &kColorFmt;
    rend.depthAttachmentFormat = VK_FORMAT_D32_SFLOAT;

    VkGraphicsPipelineCreateInfo gpci{};
    gpci.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    gpci.pNext = &rend;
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
    gpci.layout = s_scn.casterPipeLayout;

    const VkResult rLine = vkCreateGraphicsPipelines(s_vk.device, VK_NULL_HANDLE, 1, &gpci, nullptr, &s_scn.casterLinePipeline);

    rs.polygonMode = VK_POLYGON_MODE_FILL;
    ds.depthTestEnable = VK_TRUE;
    ds.depthWriteEnable = VK_TRUE;
    const VkResult rFill = vkCreateGraphicsPipelines(s_vk.device, VK_NULL_HANDLE, 1, &gpci, nullptr, &s_scn.casterFillPipeline);

    vkDestroyShaderModule(s_vk.device, vert, nullptr);
    vkDestroyShaderModule(s_vk.device, frag, nullptr);

    if (rLine != VK_SUCCESS || rFill != VK_SUCCESS)
    {
        if (s_scn.casterLinePipeline != VK_NULL_HANDLE)
        {
            vkDestroyPipeline(s_vk.device, s_scn.casterLinePipeline, nullptr);
            s_scn.casterLinePipeline = VK_NULL_HANDLE;
        }
        if (s_scn.casterFillPipeline != VK_NULL_HANDLE)
        {
            vkDestroyPipeline(s_vk.device, s_scn.casterFillPipeline, nullptr);
            s_scn.casterFillPipeline = VK_NULL_HANDLE;
        }
        return false;
    }

    s_scn.casterSamples = s_vk.msaaSamples;
    return true;
}

void sceneryDrawCastersDebug(const float camera[16], const double clipFromWorld[4][4],
                             const double invClip[4][4], const float sunDirIn[3]) // FEAT-SCN7
{
    if (!camera || !sunDirIn || s_vk.cmd == VK_NULL_HANDLE)
        return;
    if (s_vk.enh3dViewport.width < 1.0f || s_vk.enh3dViewport.height < 1.0f)
        return;

    ps2xSceneryGetCasters(s_scn.casterScratch);
    if (s_scn.casterScratch.empty())
        return;

    float allBubbles[256][4]; // FEAT-SCN8
    const size_t totalBubbles = ps2xSceneryActorBubbles(allBubbles, 256u); // FEAT-SCN8
    if (totalBubbles == 0) // FEAT-SCN8: no bubbles -> draw nothing
        return;

    if (!sceneryEnsureCasterPipelines())
        return;

    double camRow[4][4];
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r)
            camRow[r][c] = static_cast<double>(camera[c * 4 + r]);
    double invCam[4][4];
    if (!enhInvert4(camRow, invCam))
        return;

    struct CasterPush {
        float mvp[16];
        float color[4];
        float depthShade[4]; // FEAT-SCN9
    };

    auto mulMatRowToCol = [](const double a[4][4], const double b[4][4], float outCol[16]) {
        for (int c = 0; c < 4; ++c)
        {
            for (int r = 0; r < 4; ++r)
            {
                double sum = 0.0;
                for (int k = 0; k < 4; ++k)
                    sum += a[r][k] * b[k][c];
                outCol[c * 4 + r] = static_cast<float>(sum);
            }
        }
    };

    float clipFromCam[16];
    mulMatRowToCol(clipFromWorld, invCam, clipFromCam);

    // Find bubble nearest (camPos + 120 * forward) for inset center. // FEAT-SCN8 FEAT-SCN9
    float camPos[3] = {};
    for (int i = 0; i < 3; ++i)
        camPos[i] = static_cast<float>(invClip[i][2] / invClip[3][2]);
    float fx = camera[0 * 4 + 3], fy = camera[1 * 4 + 3], fz = camera[2 * 4 + 3];
    const float fLen = std::sqrt(fx * fx + fy * fy + fz * fz);
    if (fLen > 1e-5f) { fx /= fLen; fy /= fLen; fz /= fLen; }
    else { fx = 0.0f; fy = 0.0f; fz = 1.0f; }
    const float targetPos[3] = {camPos[0] + fx * 120.0f, camPos[1] + fy * 120.0f, camPos[2] + fz * 120.0f};

    size_t bestInsetIdx = 0;
    float bestInsetD2 = 1e30f;
    for (size_t i = 0; i < totalBubbles; ++i)
    {
        const float tx = allBubbles[i][0] - targetPos[0];
        const float ty = allBubbles[i][1] - targetPos[1];
        const float tz = allBubbles[i][2] - targetPos[2];
        const float td2 = tx * tx + ty * ty + tz * tz;
        if (td2 < bestInsetD2)
        {
            bestInsetD2 = td2;
            bestInsetIdx = i;
        }
    }

    const float center[3] = {allBubbles[bestInsetIdx][0], allBubbles[bestInsetIdx][1], allBubbles[bestInsetIdx][2]}; // FEAT-SCN8

    float sx = sunDirIn[0], sy = sunDirIn[1], sz = sunDirIn[2];
    float sLen = std::sqrt(sx * sx + sy * sy + sz * sz);
    if (sLen <= 1e-4f) { sx = 0.35f; sy = 0.8f; sz = 0.5f; sLen = std::sqrt(sx * sx + sy * sy + sz * sz); }
    sx /= sLen; sy /= sLen; sz /= sLen;

    float rx = 0.0f, ry = 0.0f, rz = 0.0f;
    if (std::fabs(sy) > 0.99f) { rx = 0.0f; ry = -sz; rz = sy; }
    else { rx = sz; ry = 0.0f; rz = -sx; }
    const float rLen = std::sqrt(rx * rx + ry * ry + rz * rz);
    if (rLen > 1e-5f) { rx /= rLen; ry /= rLen; rz /= rLen; }
    const float ux = sy * rz - sz * ry;
    const float uy = sz * rx - sx * rz;
    const float uz = sx * ry - sy * rx;

    const double invHalf = 1.0 / 40.0; // FEAT-SCN8: half extent 40
    const double invDepth = 1.0 / 1000.0;
    const double cx = center[0] * rx + center[1] * ry + center[2] * rz;
    const double cy = center[0] * ux + center[1] * uy + center[2] * uz;
    const double cz = -(center[0] * sx + center[1] * sy + center[2] * sz);
    // Negate row 1 (u axis) for display so world +Y points up in Vulkan NDC (y-down). // FEAT-SCN9
    const double sunFromWorldRow[4][4] = {
        {rx * invHalf, ry * invHalf, rz * invHalf, -cx * invHalf},
        {-ux * invHalf, -uy * invHalf, -uz * invHalf, cy * invHalf},
        {-sx * invDepth, -sy * invDepth, -sz * invDepth, (-cz + 500.0) * invDepth},
        {0.0, 0.0, 0.0, 1.0}};
    float sunFromCam[16];
    mulMatRowToCol(sunFromWorldRow, invCam, sunFromCam);

    auto mulMatRowFloatToCol = [](const double a[4][4], const float bRow[16], float outCol[16]) { // FIX-SCN12
        for (int c = 0; c < 4; ++c)
        {
            for (int r = 0; r < 4; ++r)
            {
                double sum = 0.0;
                for (int k = 0; k < 4; ++k)
                    sum += a[r][k] * static_cast<double>(bRow[k * 4 + c]);
                outCol[c * 4 + r] = static_cast<float>(sum);
            }
        }
    };

    ensureRenderPass(false, 0.0f, 0.0f, 0.0f, 1.0f);

    auto drawAllCasters = [&](VkPipeline pipe, const double worldMat[4][4], const float color[4], float shadeFlag) { // FIX-SCN12
        CasterPush push;
        std::memcpy(push.color, color, 16u);
        push.depthShade[0] = shadeFlag;
        push.depthShade[1] = 0.0f;
        push.depthShade[2] = 0.0f;
        push.depthShade[3] = 0.0f;
        vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
        uint32_t prevVbo = 0u, prevEbo = 0u;
        bool prevIdx32 = false;
        bool hasIb = false;
        bool hasPush = false;
        uint32_t prevCamHash = 0u;
        float prevWorldFromClip[16]{};
        for (const RdCasterRange &r : s_scn.casterScratch)
        {
            const GpuBuffer *vb = s_vk.vbos.find(r.vbo);
            const GpuBuffer *eb = s_vk.ebos.find(r.ebo);
            if (!vb || !eb || s_vk.curFrame >= vb->copies.size() || s_vk.curFrame >= eb->copies.size())
                continue;
            const VkBuffer vbuf = vb->copies[s_vk.curFrame].buffer;
            const VkBuffer ebuf = eb->copies[s_vk.curFrame].buffer;
            if (vbuf == VK_NULL_HANDLE || ebuf == VK_NULL_HANDLE)
                continue;
            if (!hasPush || r.camHash != prevCamHash || std::memcmp(prevWorldFromClip, r.worldFromClip, 64u) != 0)
            {
                mulMatRowFloatToCol(worldMat, r.worldFromClip, push.mvp);
                vkCmdPushConstants(s_vk.cmd, s_scn.casterPipeLayout,
                                   VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
                prevCamHash = r.camHash;
                std::memcpy(prevWorldFromClip, r.worldFromClip, 64u);
                hasPush = true;
            }
            if (r.vbo != prevVbo)
            {
                const VkDeviceSize off = 0;
                vkCmdBindVertexBuffers(s_vk.cmd, 0, 1, &vbuf, &off);
                prevVbo = r.vbo;
            }
            if (!hasIb || r.ebo != prevEbo || r.idx32 != prevIdx32)
            {
                vkCmdBindIndexBuffer(s_vk.cmd, ebuf, 0, r.idx32 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16);
                prevEbo = r.ebo;
                prevIdx32 = r.idx32;
                hasIb = true;
            }
            vkCmdDrawIndexed(s_vk.cmd, r.count, 1, r.first, static_cast<int32_t>(r.baseVertex), 0);
        }
    };

    const VkViewport vp = s_vk.enh3dViewport;
    const int32_t sx0 = std::max<int32_t>(0, static_cast<int32_t>(std::floor(vp.x)));
    const int32_t sy0 = std::max<int32_t>(0, static_cast<int32_t>(std::floor(vp.y)));
    const int32_t sx1 = std::min<int32_t>(static_cast<int32_t>(s_vk.targetW), static_cast<int32_t>(std::ceil(vp.x + vp.width)));
    const int32_t sy1 = std::min<int32_t>(static_cast<int32_t>(s_vk.targetH), static_cast<int32_t>(std::ceil(vp.y + vp.height)));
    if (sx1 > sx0 && sy1 > sy0)
    {
        const VkRect2D sc{{sx0, sy0}, {static_cast<uint32_t>(sx1 - sx0), static_cast<uint32_t>(sy1 - sy0)}};
        vkCmdSetViewport(s_vk.cmd, 0, 1, &vp);
        vkCmdSetScissor(s_vk.cmd, 0, 1, &sc);
        const float gold[4] = {1.0f, 0.85f, 0.15f, 1.0f};
        drawAllCasters(s_scn.casterLinePipeline, clipFromWorld, gold, 0.0f); // FEAT-SCN9 FIX-SCN12
    }

    const uint32_t insetSize = std::max<uint32_t>(64u, static_cast<uint32_t>(std::round(vp.height * 0.25f)));
    if (s_vk.targetW >= insetSize && s_vk.targetH >= insetSize)
    {
        const int32_t ix = std::clamp<int32_t>(
            static_cast<int32_t>(std::floor(vp.x + vp.width - static_cast<float>(insetSize) - 16.0f)),
            0, static_cast<int32_t>(s_vk.targetW - insetSize));
        const int32_t iy = std::clamp<int32_t>(
            static_cast<int32_t>(std::floor(vp.y + vp.height - static_cast<float>(insetSize) - 16.0f)),
            0, static_cast<int32_t>(s_vk.targetH - insetSize));

        VkClearAttachment clearAtt[2]{};
        clearAtt[0].aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        clearAtt[0].colorAttachment = 0;
        clearAtt[0].clearValue.color = {{0.06f, 0.06f, 0.08f, 1.0f}};
        clearAtt[1].aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        clearAtt[1].clearValue.depthStencil = {1.0f, 0u};
        const VkClearRect clearRect{{{ix, iy}, {insetSize, insetSize}}, 0u, 1u};
        vkCmdClearAttachments(s_vk.cmd, 2u, clearAtt, 1u, &clearRect);

        const VkViewport insetVp{static_cast<float>(ix), static_cast<float>(iy),
                                 static_cast<float>(insetSize), static_cast<float>(insetSize), 0.0f, 1.0f};
        const VkRect2D insetSc{{ix, iy}, {insetSize, insetSize}};
        vkCmdSetViewport(s_vk.cmd, 0, 1, &insetVp);
        vkCmdSetScissor(s_vk.cmd, 0, 1, &insetSc);
        const float cyan[4] = {0.2f, 0.95f, 1.0f, 1.0f};
        drawAllCasters(s_scn.casterFillPipeline, sunFromWorldRow, cyan, 1.0f); // FEAT-SCN9 FIX-SCN12
    }
}

bool sceneryEnsureCharSunPipeline() // FEAT-SCN10
{
    if (s_scn.charSunPipeline != VK_NULL_HANDLE)
        return true;
    if (s_vk.device == VK_NULL_HANDLE)
        return false;
    if (s_scn.casterPipeLayout == VK_NULL_HANDLE)
    {
        const VkPushConstantRange pcr{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 96u};
        VkPipelineLayoutCreateInfo plci{};
        plci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        plci.pushConstantRangeCount = 1;
        plci.pPushConstantRanges = &pcr;
        if (vkCreatePipelineLayout(s_vk.device, &plci, nullptr, &s_scn.casterPipeLayout) != VK_SUCCESS)
            return false;
    }

    const std::filesystem::path shaderDir = getExeDir() / "shaders";
    const VkShaderModule vert = createShaderModuleFromFile(shaderDir / "scenery_caster.vert.spv");
    if (vert == VK_NULL_HANDLE)
        return false;

    VkPipelineShaderStageCreateInfo stage{};
    stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stage.stage = VK_SHADER_STAGE_VERTEX_BIT;
    stage.module = vert;
    stage.pName = "main";

    const VkVertexInputBindingDescription vbd{0, 32u, VK_VERTEX_INPUT_RATE_VERTEX};
    const VkVertexInputAttributeDescription vad{0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0};
    VkPipelineVertexInputStateCreateInfo vi{};
    vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vi.vertexBindingDescriptionCount = 1;
    vi.pVertexBindingDescriptions = &vbd;
    vi.vertexAttributeDescriptionCount = 1;
    vi.pVertexAttributeDescriptions = &vad;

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
    rs.depthBiasEnable = VK_TRUE; // FIX-SCN18
    rs.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo ms{};
    ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineDepthStencilStateCreateInfo ds{};
    ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    ds.depthTestEnable = VK_TRUE;
    ds.depthWriteEnable = VK_TRUE;
    ds.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;

    VkPipelineColorBlendStateCreateInfo cb{};
    cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;

    const VkDynamicState dynStates[3] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_DEPTH_BIAS}; // FIX-SCN18
    VkPipelineDynamicStateCreateInfo dyn{};
    dyn.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dyn.dynamicStateCount = 3; // FIX-SCN18
    dyn.pDynamicStates = dynStates;

    VkPipelineRenderingCreateInfo rend{};
    rend.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    rend.depthAttachmentFormat = VK_FORMAT_D32_SFLOAT;

    VkGraphicsPipelineCreateInfo gpci{};
    gpci.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    gpci.pNext = &rend;
    gpci.stageCount = 1;
    gpci.pStages = &stage;
    gpci.pVertexInputState = &vi;
    gpci.pInputAssemblyState = &ia;
    gpci.pViewportState = &vp;
    gpci.pRasterizationState = &rs;
    gpci.pMultisampleState = &ms;
    gpci.pDepthStencilState = &ds;
    gpci.pColorBlendState = &cb;
    gpci.pDynamicState = &dyn;
    gpci.layout = s_scn.casterPipeLayout;

    const VkResult res = vkCreateGraphicsPipelines(s_vk.device, VK_NULL_HANDLE, 1, &gpci, nullptr, &s_scn.charSunPipeline);
    vkDestroyShaderModule(s_vk.device, vert, nullptr);
    if (res != VK_SUCCESS)
    {
        s_scn.charSunPipeline = VK_NULL_HANDLE;
        return false;
    }
    return true;
}

bool sceneryUpdateCharMap(const float camPos[3], const float camFwd[3], const float sunDir[3], const float camera[16]) // FEAT-SCN10 FIX-SCN14 FIX-SCN16
{
    if (!ps2xSceneryCharShadows() || !s_scn.sunMapValid || !camPos || !camFwd || !sunDir || !camera || s_vk.cmd == VK_NULL_HANDLE)
    {
        s_scn.charMapValid = false;
        s_scn.charFarMapValid = false;
        s_scn.charEmptyHold = 0u;
        return false;
    }

    const float len = std::sqrt(sunDir[0] * sunDir[0] + sunDir[1] * sunDir[1] + sunDir[2] * sunDir[2]);
    if (!(len > 1e-4f))
    {
        s_scn.charMapValid = false;
        s_scn.charFarMapValid = false;
        s_scn.charEmptyHold = 0u;
        return false;
    }
    const float sx = sunDir[0] / len;
    const float sy = sunDir[1] / len;
    const float sz = sunDir[2] / len;

    const bool dirChanged = std::fabs(sx - s_scn.charCachedDir[0]) > 1e-5f ||
                            std::fabs(sy - s_scn.charCachedDir[1]) > 1e-5f ||
                            std::fabs(sz - s_scn.charCachedDir[2]) > 1e-5f;
    if (s_scn.uploadedGen != s_scn.charCachedGen || dirChanged)
    {
        s_scn.charMapValid = false;
        s_scn.charFarMapValid = false;
        s_scn.charEmptyHold = 0u;
    }

    if (!sceneryEnsureSunResources() || !sceneryEnsureCharSunPipeline())
    {
        s_scn.charMapValid = false;
        s_scn.charFarMapValid = false;
        s_scn.charEmptyHold = 0u;
        return false;
    }

    ps2xSceneryGetCasters(s_scn.casterScratch);
    if (s_scn.casterScratch.empty())
    {
        if (s_scn.charMapValid && s_scn.charEmptyHold < 4u)
        {
            s_scn.charEmptyHold++;
            ps2xSceneryNoteCharHeld();
            return true;
        }
        s_scn.charMapValid = false;
        s_scn.charFarMapValid = false;
        return false;
    }

    double camRow[4][4];
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r)
            camRow[r][c] = static_cast<double>(camera[c * 4 + r]);
    double invCam[4][4];
    if (!enhInvert4(camRow, invCam))
    {
        s_scn.charMapValid = false;
        return false;
    }

    float rx = 0.0f, ry = 0.0f, rz = 0.0f;
    if (std::fabs(sy) > 0.99f) { rx = 0.0f; ry = -sz; rz = sy; }
    else { rx = sz; ry = 0.0f; rz = -sx; }
    const float rLen = std::sqrt(rx * rx + ry * ry + rz * rz);
    if (!(rLen > 1e-5f))
        return false;
    rx /= rLen; ry /= rLen; rz /= rLen;
    const float ux = sy * rz - sz * ry;
    const float uy = sz * rx - sx * rz;
    const float uz = sx * ry - sy * rx;

    float fx = camFwd[0], fy = camFwd[1], fz = camFwd[2];
    const float fLen = std::sqrt(fx * fx + fy * fy + fz * fz);
    if (fLen > 1e-5f) { fx /= fLen; fy /= fLen; fz /= fLen; }
    else { fx = 0.0f; fy = 0.0f; fz = 1.0f; }
    const float target[3] = {camPos[0] + fx * 150.0f, camPos[1] + fy * 150.0f, camPos[2] + fz * 150.0f};

    const float texelWorld = (2.0f * kCharHalfExtent) / static_cast<float>(kCharMapSize);
    const float tLx = target[0] * rx + target[1] * ry + target[2] * rz;
    const float tLy = target[0] * ux + target[1] * uy + target[2] * uz;
    const float tLz = -(target[0] * sx + target[1] * sy + target[2] * sz);
    const float centerLx = static_cast<float>(std::llround(tLx / texelWorld)) * texelWorld;
    const float centerLy = static_cast<float>(std::llround(tLy / texelWorld)) * texelWorld;

    const double invHalf = 1.0 / static_cast<double>(kCharHalfExtent);
    const double invDepth = 1.0 / static_cast<double>(2.0f * kCharHalfDepth);
    const double sunRow[4][4] = {
        {rx * invHalf, ry * invHalf, rz * invHalf, -centerLx * invHalf},
        {ux * invHalf, uy * invHalf, uz * invHalf, -centerLy * invHalf},
        {-sx * invDepth, -sy * invDepth, -sz * invDepth, (-tLz + kCharHalfDepth) * invDepth},
        {0.0, 0.0, 0.0, 1.0}};

    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r)
            s_scn.charFromWorld[c * 4 + r] = static_cast<float>(sunRow[r][c]);

    float charFromCam[16];
    for (int c = 0; c < 4; ++c)
    {
        for (int r = 0; r < 4; ++r)
        {
            double sum = 0.0;
            for (int k = 0; k < 4; ++k)
                sum += sunRow[r][k] * invCam[k][c];
            charFromCam[c * 4 + r] = static_cast<float>(sum);
        }
    }

    const VkImageLayout oldLayout = s_scn.charLayoutInit
        ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL
        : VK_IMAGE_LAYOUT_UNDEFINED;
    const VkPipelineStageFlags2 srcStage = s_scn.charLayoutInit
        ? VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT
        : VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT;
    const VkAccessFlags2 srcAccess = s_scn.charLayoutInit ? VK_ACCESS_2_SHADER_READ_BIT : 0;

    imageBarrier(s_vk.cmd, s_scn.charDepthImage, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                 srcStage, srcAccess,
                 VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 oldLayout, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);

    VkRenderingAttachmentInfo depthAtt{};
    depthAtt.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    depthAtt.imageView = s_scn.charDepthView;
    depthAtt.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    depthAtt.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depthAtt.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    depthAtt.clearValue.depthStencil = {1.0f, 0u};

    VkRenderingInfo ri{};
    ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    ri.renderArea = {{0, 0}, {kCharMapSize, kCharMapSize}};
    ri.layerCount = 1;
    ri.pDepthAttachment = &depthAtt;

    const VkViewport vp{0.0f, 0.0f, static_cast<float>(kCharMapSize), static_cast<float>(kCharMapSize), 0.0f, 1.0f};
    const VkRect2D sc{{0, 0}, {kCharMapSize, kCharMapSize}};
    struct CharPush { float mvp[16]; float color[4]; float depthShade[4]; } push{};

    vkCmdBeginRendering(s_vk.cmd, &ri);
    vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_scn.charSunPipeline);
    vkCmdSetViewport(s_vk.cmd, 0, 1, &vp);
    vkCmdSetScissor(s_vk.cmd, 0, 1, &sc);
    vkCmdSetDepthBias(s_vk.cmd, 0.0f, 0.0f, 0.0f); // FIX-SCN18: sharp char map unchanged

    uint32_t prevVbo = 0u, prevEbo = 0u;
    bool prevIdx32 = false;
    bool hasIb = false;
    bool hasPush = false;
    uint32_t prevCamHash = 0u;
    float prevWorldFromClip[16]{};
    for (const RdCasterRange &r : s_scn.casterScratch)
    {
        const GpuBuffer *vb = s_vk.vbos.find(r.vbo);
        const GpuBuffer *eb = s_vk.ebos.find(r.ebo);
        if (!vb || !eb || s_vk.curFrame >= vb->copies.size() || s_vk.curFrame >= eb->copies.size())
            continue;
        const VkBuffer vbuf = vb->copies[s_vk.curFrame].buffer;
        const VkBuffer ebuf = eb->copies[s_vk.curFrame].buffer;
        if (vbuf == VK_NULL_HANDLE || ebuf == VK_NULL_HANDLE)
            continue;
        if (!hasPush || r.camHash != prevCamHash || std::memcmp(prevWorldFromClip, r.worldFromClip, 64u) != 0) // FIX-SCN12
        {
            for (int c = 0; c < 4; ++c)
            {
                for (int row = 0; row < 4; ++row)
                {
                    double sum = 0.0;
                    for (int k = 0; k < 4; ++k)
                        sum += sunRow[row][k] * static_cast<double>(r.worldFromClip[k * 4 + c]);
                    push.mvp[c * 4 + row] = static_cast<float>(sum);
                }
            }
            vkCmdPushConstants(s_vk.cmd, s_scn.casterPipeLayout,
                               VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
            prevCamHash = r.camHash;
            std::memcpy(prevWorldFromClip, r.worldFromClip, 64u);
            hasPush = true;
        }
        if (r.vbo != prevVbo)
        {
            const VkDeviceSize off = 0;
            vkCmdBindVertexBuffers(s_vk.cmd, 0, 1, &vbuf, &off);
            prevVbo = r.vbo;
        }
        if (!hasIb || r.ebo != prevEbo || r.idx32 != prevIdx32)
        {
            vkCmdBindIndexBuffer(s_vk.cmd, ebuf, 0, r.idx32 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16);
            prevEbo = r.ebo;
            prevIdx32 = r.idx32;
            hasIb = true;
        }
        vkCmdDrawIndexed(s_vk.cmd, r.count, 1, r.first, static_cast<int32_t>(r.baseVertex), 0);
    }
    vkCmdEndRendering(s_vk.cmd);

    imageBarrier(s_vk.cmd, s_scn.charDepthImage, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);

    s_scn.charLayoutInit = true;
    s_scn.charMapValid = true;
    if (ps2xReadyLogEnabled()) // PROBE-T100
    {
        static uint64_t s_readyCharSeq = 0;
        const uint64_t rseq = ps2xReadyStageSeq();
        if (rseq != 0 && rseq != s_readyCharSeq)
        {
            s_readyCharSeq = rseq;
            ps2xReadyLog(nullptr, "ready", "item=shadow_char");
        }
    }

    // Second character map: 2048^2, half extent 1000, centred 800 ahead. // FIX-SCN16
    {
        const float farTarget[3] = {camPos[0] + fx * 800.0f, camPos[1] + fy * 800.0f, camPos[2] + fz * 800.0f};
        const float farTexel = (2.0f * kCharFarHalfExtent) / static_cast<float>(kCharMapSize);
        const float ftLx = farTarget[0] * rx + farTarget[1] * ry + farTarget[2] * rz;
        const float ftLy = farTarget[0] * ux + farTarget[1] * uy + farTarget[2] * uz;
        const float ftLz = -(farTarget[0] * sx + farTarget[1] * sy + farTarget[2] * sz);
        const float fCenterLx = static_cast<float>(std::llround(ftLx / farTexel)) * farTexel;
        const float fCenterLy = static_cast<float>(std::llround(ftLy / farTexel)) * farTexel;

        const double fInvHalf = 1.0 / static_cast<double>(kCharFarHalfExtent);
        const double fInvDepth = 1.0 / static_cast<double>(2.0f * kCharFarHalfDepth);
        const double fSunRow[4][4] = {
            {rx * fInvHalf, ry * fInvHalf, rz * fInvHalf, -fCenterLx * fInvHalf},
            {ux * fInvHalf, uy * fInvHalf, uz * fInvHalf, -fCenterLy * fInvHalf},
            {-sx * fInvDepth, -sy * fInvDepth, -sz * fInvDepth, (-ftLz + kCharFarHalfDepth) * fInvDepth},
            {0.0, 0.0, 0.0, 1.0}};

        for (int c = 0; c < 4; ++c)
            for (int r = 0; r < 4; ++r)
                s_scn.charFarFromWorld[c * 4 + r] = static_cast<float>(fSunRow[r][c]);

        const VkImageLayout fOld = s_scn.charFarLayoutInit
            ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL
            : VK_IMAGE_LAYOUT_UNDEFINED;
        const VkPipelineStageFlags2 fSrcStage = s_scn.charFarLayoutInit
            ? VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT
            : VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT;
        const VkAccessFlags2 fSrcAccess = s_scn.charFarLayoutInit ? VK_ACCESS_2_SHADER_READ_BIT : 0;

        imageBarrier(s_vk.cmd, s_scn.charFarDepthImage, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                     fSrcStage, fSrcAccess,
                     VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                     VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                     fOld, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);

        depthAtt.imageView = s_scn.charFarDepthView;
        vkCmdBeginRendering(s_vk.cmd, &ri);
        vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_scn.charSunPipeline);
        vkCmdSetViewport(s_vk.cmd, 0, 1, &vp);
        vkCmdSetScissor(s_vk.cmd, 0, 1, &sc);
        vkCmdSetDepthBias(s_vk.cmd, 4.0f, 0.0f, 1.5f); // FIX-SCN18: slope-scaled bias for far char map

        prevVbo = 0u; prevEbo = 0u; prevIdx32 = false; hasIb = false; hasPush = false; prevCamHash = 0u;
        for (const RdCasterRange &r : s_scn.casterScratch)
        {
            const GpuBuffer *vb = s_vk.vbos.find(r.vbo);
            const GpuBuffer *eb = s_vk.ebos.find(r.ebo);
            if (!vb || !eb || s_vk.curFrame >= vb->copies.size() || s_vk.curFrame >= eb->copies.size())
                continue;
            const VkBuffer vbuf = vb->copies[s_vk.curFrame].buffer;
            const VkBuffer ebuf = eb->copies[s_vk.curFrame].buffer;
            if (vbuf == VK_NULL_HANDLE || ebuf == VK_NULL_HANDLE)
                continue;
            if (!hasPush || r.camHash != prevCamHash || std::memcmp(prevWorldFromClip, r.worldFromClip, 64u) != 0)
            {
                for (int c = 0; c < 4; ++c)
                {
                    for (int row = 0; row < 4; ++row)
                    {
                        double sum = 0.0;
                        for (int k = 0; k < 4; ++k)
                            sum += fSunRow[row][k] * static_cast<double>(r.worldFromClip[k * 4 + c]);
                        push.mvp[c * 4 + row] = static_cast<float>(sum);
                    }
                }
                vkCmdPushConstants(s_vk.cmd, s_scn.casterPipeLayout,
                                   VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
                prevCamHash = r.camHash;
                std::memcpy(prevWorldFromClip, r.worldFromClip, 64u);
                hasPush = true;
            }
            if (r.vbo != prevVbo)
            {
                const VkDeviceSize off = 0;
                vkCmdBindVertexBuffers(s_vk.cmd, 0, 1, &vbuf, &off);
                prevVbo = r.vbo;
            }
            if (!hasIb || r.ebo != prevEbo || r.idx32 != prevIdx32)
            {
                vkCmdBindIndexBuffer(s_vk.cmd, ebuf, 0, r.idx32 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16);
                prevEbo = r.ebo;
                prevIdx32 = r.idx32;
                hasIb = true;
            }
            vkCmdDrawIndexed(s_vk.cmd, r.count, 1, r.first, static_cast<int32_t>(r.baseVertex), 0);
        }
        vkCmdEndRendering(s_vk.cmd);

        imageBarrier(s_vk.cmd, s_scn.charFarDepthImage, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                     VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);

        s_scn.charFarLayoutInit = true;
        s_scn.charFarMapValid = true;
    }

    s_scn.charEmptyHold = 0u; // FIX-SCN14
    s_scn.charCachedGen = s_scn.uploadedGen; // FIX-SCN14
    s_scn.charCachedDir[0] = sx; // FIX-SCN14
    s_scn.charCachedDir[1] = sy; // FIX-SCN14
    s_scn.charCachedDir[2] = sz; // FIX-SCN14
    return true;
}

void sceneryCharUniforms(float outCharFromWorld[16], float outParams[4]) // FEAT-SCN10 FIX-SCN16
{
    const float texelUv = 1.0f / static_cast<float>(kCharMapSize);
    if (s_scn.charMapValid)
    {
        std::memcpy(outCharFromWorld, s_scn.charFromWorld, 64u);
        outParams[0] = 1.0f;
    }
    else
    {
        std::memset(outCharFromWorld, 0, 64u);
        outParams[0] = 0.0f;
    }
    outParams[1] = texelUv;
    outParams[2] = kCharHalfExtent;
    outParams[3] = 2.0f * kCharHalfDepth;
}

VkImageView sceneryCharView() // FEAT-SCN10
{
    return s_scn.charMapValid ? s_scn.charDepthView : s_scn.dummyDepthView;
}

void sceneryCharFarUniforms(float outCharFarFromWorld[16], float outParams[4]) // FIX-SCN16
{
    const float texelUv = 1.0f / static_cast<float>(kCharMapSize);
    if (s_scn.charFarMapValid)
    {
        std::memcpy(outCharFarFromWorld, s_scn.charFarFromWorld, 64u);
        outParams[0] = 1.0f;
    }
    else
    {
        std::memset(outCharFarFromWorld, 0, 64u);
        outParams[0] = 0.0f;
    }
    outParams[1] = texelUv;
    outParams[2] = kCharFarHalfExtent;
    outParams[3] = 2.0f * kCharFarHalfDepth;
}

VkImageView sceneryCharFarView() // FIX-SCN16
{
    return s_scn.charFarMapValid ? s_scn.charFarDepthView : s_scn.dummyDepthView;
}

void sceneryGetFlashMapInfo(bool &nearValid, bool &farValid, bool &charValid, bool &charFarValid,
                            int64_t &nearSnapX, int64_t &nearSnapY, uint64_t &sceneryGen) // FIX-SCN19
{
    nearValid = s_scn.sunMapValid;
    farValid = s_scn.farMapValid;
    charValid = s_scn.charMapValid;
    charFarValid = s_scn.charFarMapValid;
    nearSnapX = s_scn.sunCachedSnapX;
    nearSnapY = s_scn.sunCachedSnapY;
    sceneryGen = s_scn.uploadedGen;
}

void sceneryDestroy()
{
    if (s_vk.device == VK_NULL_HANDLE)
        return;
    if (s_scn.pipeline != VK_NULL_HANDLE)
    {
        vkDestroyPipeline(s_vk.device, s_scn.pipeline, nullptr);
        s_scn.pipeline = VK_NULL_HANDLE;
    }
    if (s_scn.pipeLayout != VK_NULL_HANDLE)
    {
        vkDestroyPipelineLayout(s_vk.device, s_scn.pipeLayout, nullptr);
        s_scn.pipeLayout = VK_NULL_HANDLE;
    }
    if (s_scn.sunPipeline != VK_NULL_HANDLE) // FEAT-SCN4
    {
        vkDestroyPipeline(s_vk.device, s_scn.sunPipeline, nullptr);
        s_scn.sunPipeline = VK_NULL_HANDLE;
    }
    if (s_scn.sunPipeLayout != VK_NULL_HANDLE) // FEAT-SCN4
    {
        vkDestroyPipelineLayout(s_vk.device, s_scn.sunPipeLayout, nullptr);
        s_scn.sunPipeLayout = VK_NULL_HANDLE;
    }
    if (s_scn.casterLinePipeline != VK_NULL_HANDLE) // FEAT-SCN7
    {
        vkDestroyPipeline(s_vk.device, s_scn.casterLinePipeline, nullptr);
        s_scn.casterLinePipeline = VK_NULL_HANDLE;
    }
    if (s_scn.casterFillPipeline != VK_NULL_HANDLE) // FEAT-SCN7
    {
        vkDestroyPipeline(s_vk.device, s_scn.casterFillPipeline, nullptr);
        s_scn.casterFillPipeline = VK_NULL_HANDLE;
    }
    if (s_scn.casterPipeLayout != VK_NULL_HANDLE) // FEAT-SCN7
    {
        vkDestroyPipelineLayout(s_vk.device, s_scn.casterPipeLayout, nullptr);
        s_scn.casterPipeLayout = VK_NULL_HANDLE;
    }
    if (s_scn.charSunPipeline != VK_NULL_HANDLE) // FEAT-SCN10
    {
        vkDestroyPipeline(s_vk.device, s_scn.charSunPipeline, nullptr);
        s_scn.charSunPipeline = VK_NULL_HANDLE;
    }
    if (s_scn.charDepthView != VK_NULL_HANDLE) // FEAT-SCN10
    {
        vkDestroyImageView(s_vk.device, s_scn.charDepthView, nullptr);
        s_scn.charDepthView = VK_NULL_HANDLE;
    }
    if (s_scn.charDepthImage != VK_NULL_HANDLE) // FEAT-SCN10
    {
        vkDestroyImage(s_vk.device, s_scn.charDepthImage, nullptr);
        s_scn.charDepthImage = VK_NULL_HANDLE;
    }
    if (s_scn.charDepthMem != VK_NULL_HANDLE) // FEAT-SCN10
    {
        vkFreeMemory(s_vk.device, s_scn.charDepthMem, nullptr);
        s_scn.charDepthMem = VK_NULL_HANDLE;
    }
    if (s_scn.charFarDepthView != VK_NULL_HANDLE) // FIX-SCN16
    {
        vkDestroyImageView(s_vk.device, s_scn.charFarDepthView, nullptr);
        s_scn.charFarDepthView = VK_NULL_HANDLE;
    }
    if (s_scn.charFarDepthImage != VK_NULL_HANDLE) // FIX-SCN16
    {
        vkDestroyImage(s_vk.device, s_scn.charFarDepthImage, nullptr);
        s_scn.charFarDepthImage = VK_NULL_HANDLE;
    }
    if (s_scn.charFarDepthMem != VK_NULL_HANDLE) // FIX-SCN16
    {
        vkFreeMemory(s_vk.device, s_scn.charFarDepthMem, nullptr);
        s_scn.charFarDepthMem = VK_NULL_HANDLE;
    }
    s_scn.charMapValid = false; // FEAT-SCN10
    s_scn.charLayoutInit = false; // FEAT-SCN10
    s_scn.charFarMapValid = false; // FIX-SCN16
    s_scn.charFarLayoutInit = false; // FIX-SCN16
    s_scn.casterSamples = VK_SAMPLE_COUNT_1_BIT; // FEAT-SCN7
    if (s_scn.sunCompareSampler != VK_NULL_HANDLE) // FEAT-SCN4
    {
        vkDestroySampler(s_vk.device, s_scn.sunCompareSampler, nullptr);
        s_scn.sunCompareSampler = VK_NULL_HANDLE;
    }
    if (s_scn.sunDepthView != VK_NULL_HANDLE) // FEAT-SCN4
    {
        vkDestroyImageView(s_vk.device, s_scn.sunDepthView, nullptr);
        s_scn.sunDepthView = VK_NULL_HANDLE;
    }
    if (s_scn.sunDepthImage != VK_NULL_HANDLE) // FEAT-SCN4
    {
        vkDestroyImage(s_vk.device, s_scn.sunDepthImage, nullptr);
        s_scn.sunDepthImage = VK_NULL_HANDLE;
    }
    if (s_scn.sunDepthMem != VK_NULL_HANDLE) // FEAT-SCN4
    {
        vkFreeMemory(s_vk.device, s_scn.sunDepthMem, nullptr);
        s_scn.sunDepthMem = VK_NULL_HANDLE;
    }
    if (s_scn.dummyDepthView != VK_NULL_HANDLE) // FEAT-SCN4
    {
        vkDestroyImageView(s_vk.device, s_scn.dummyDepthView, nullptr);
        s_scn.dummyDepthView = VK_NULL_HANDLE;
    }
    if (s_scn.dummyDepthImage != VK_NULL_HANDLE) // FEAT-SCN4
    {
        vkDestroyImage(s_vk.device, s_scn.dummyDepthImage, nullptr);
        s_scn.dummyDepthImage = VK_NULL_HANDLE;
    }
    if (s_scn.dummyDepthMem != VK_NULL_HANDLE) // FEAT-SCN4
    {
        vkFreeMemory(s_vk.device, s_scn.dummyDepthMem, nullptr);
        s_scn.dummyDepthMem = VK_NULL_HANDLE;
    }
    if (s_scn.farDepthView != VK_NULL_HANDLE) // FIX-SCN14
    {
        vkDestroyImageView(s_vk.device, s_scn.farDepthView, nullptr);
        s_scn.farDepthView = VK_NULL_HANDLE;
    }
    if (s_scn.farDepthImage != VK_NULL_HANDLE) // FIX-SCN14
    {
        vkDestroyImage(s_vk.device, s_scn.farDepthImage, nullptr);
        s_scn.farDepthImage = VK_NULL_HANDLE;
    }
    if (s_scn.farDepthMem != VK_NULL_HANDLE) // FIX-SCN14
    {
        vkFreeMemory(s_vk.device, s_scn.farDepthMem, nullptr);
        s_scn.farDepthMem = VK_NULL_HANDLE;
    }
    sceneryDestroyBuffer(s_scn.vertexBuffer);
    sceneryDestroyBuffer(s_scn.indexBuffer);
    sceneryDestroyBuffer(s_scn.triIndexBuffer); // FEAT-SCN4
    s_scn.cpuVerts.clear(); // FIX-SCN14
    for (RdSceneryRetiredBuf &rb : s_scn.retired)
        sceneryDestroyBuffer(rb.buf);
    s_scn.retired.clear();
    s_scn.lastTickCurFrame = UINT32_MAX; // FEAT-SCN5
    s_scn.lastTickCmd = VK_NULL_HANDLE; // FEAT-SCN5
    s_scn.vertexCount = 0;
    s_scn.indexCount = 0;
    s_scn.triIndexCount = 0; // FEAT-SCN4
    s_scn.lastLoggedVerts = 0; // FEAT-SCN4
    s_scn.lastLoggedLines = 0; // FEAT-SCN4
    s_scn.uploadedGen = 0;
    s_scn.sunMapValid = false; // FEAT-SCN4
    s_scn.sunLayoutInit = false; // FEAT-SCN4
    s_scn.farMapValid = false; // FIX-SCN14
    s_scn.farLayoutInit = false; // FIX-SCN14
    s_scn.charEmptyHold = 0u; // FIX-SCN14
    s_scn.dummyLayoutInit = false; // FEAT-SCN4
    s_scn.pipelineSamples = VK_SAMPLE_COUNT_1_BIT;
    s_scn.pipelineFormat = VK_FORMAT_UNDEFINED;
}

// FEAT-T5: cloned scenery piece colour+depth rendering
struct CloneVert
{
    float pos[3];
    float uv[2];
    float normal[3];
};

struct ClonePush
{
    float mvp[16];
    float tint[4];
    float localSun[4];
};
static_assert(sizeof(ClonePush) == 96u, "ClonePush std140");

struct CloneBatch
{
    int16_t texIdx = -1;
    uint32_t firstVert = 0;
    uint32_t vertCount = 0;
};

struct ClonePieceGpu
{
    BufferCopy vb{};
    float pivot[3] = {0.0f, 0.0f, 0.0f};
    std::vector<CloneBatch> batches;
};

struct CloneTexGpu
{
    VkImage img = VK_NULL_HANDLE;
    VkDeviceMemory mem = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkDescriptorSet set = VK_NULL_HANDLE;
};

struct RdCloneVkState
{
    VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
    VkPipelineLayout pipeLayout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkPipeline pipelineMsaa = VK_NULL_HANDLE;
    VkSampleCountFlagBits msaaSamples = VK_SAMPLE_COUNT_1_BIT;
    VkDescriptorPool descPool = VK_NULL_HANDLE;
    CloneTexGpu whiteTex{};
    uint64_t cachedGen = 0;
    std::unordered_map<int16_t, CloneTexGpu> texCache;
    std::unordered_map<size_t, ClonePieceGpu> pieceCache;
    std::unordered_set<std::string> loggedMissing;
};
RdCloneVkState s_clones;

void cloneDestroyTex(CloneTexGpu &t)
{
    if (t.view != VK_NULL_HANDLE) vkDestroyImageView(s_vk.device, t.view, nullptr);
    if (t.img != VK_NULL_HANDLE) vkDestroyImage(s_vk.device, t.img, nullptr);
    if (t.mem != VK_NULL_HANDLE) vkFreeMemory(s_vk.device, t.mem, nullptr);
    t = CloneTexGpu{};
}

void cloneClearSceneCache()
{
    for (auto &kv : s_clones.pieceCache)
        sceneryDestroyBuffer(kv.second.vb);
    s_clones.pieceCache.clear();
    for (auto &kv : s_clones.texCache)
        cloneDestroyTex(kv.second);
    s_clones.texCache.clear();
    if (s_clones.descPool != VK_NULL_HANDLE)
        vkResetDescriptorPool(s_vk.device, s_clones.descPool, 0);
    s_clones.whiteTex.set = VK_NULL_HANDLE;
    s_clones.loggedMissing.clear();
}

bool cloneEnsurePipeline(bool useMsaa)
{
    const VkSampleCountFlagBits samples = useMsaa ? s_vk.msaaSamples : VK_SAMPLE_COUNT_1_BIT;
    VkPipeline &targetPipe = useMsaa ? s_clones.pipelineMsaa : s_clones.pipeline;
    if (useMsaa && s_clones.msaaSamples != samples && s_clones.pipelineMsaa != VK_NULL_HANDLE)
    {
        vkDestroyPipeline(s_vk.device, s_clones.pipelineMsaa, nullptr);
        s_clones.pipelineMsaa = VK_NULL_HANDLE;
    }
    if (targetPipe != VK_NULL_HANDLE && s_clones.descPool != VK_NULL_HANDLE)
        return true;

    if (s_clones.setLayout == VK_NULL_HANDLE)
    {
        const VkDescriptorSetLayoutBinding b{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        const VkDescriptorSetLayoutCreateInfo dci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 1, &b};
        if (vkCreateDescriptorSetLayout(s_vk.device, &dci, nullptr, &s_clones.setLayout) != VK_SUCCESS)
            return false;
    }
    if (s_clones.pipeLayout == VK_NULL_HANDLE)
    {
        const VkPushConstantRange pcr{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(ClonePush)};
        const VkPipelineLayoutCreateInfo pci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &s_clones.setLayout, 1, &pcr};
        if (vkCreatePipelineLayout(s_vk.device, &pci, nullptr, &s_clones.pipeLayout) != VK_SUCCESS)
            return false;
    }
    if (s_clones.descPool == VK_NULL_HANDLE)
    {
        const VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 256u};
        const VkDescriptorPoolCreateInfo dpci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, 256u, 1, &ps};
        if (vkCreateDescriptorPool(s_vk.device, &dpci, nullptr, &s_clones.descPool) != VK_SUCCESS)
            return false;
    }
    if (s_clones.whiteTex.img == VK_NULL_HANDLE)
    {
        if (!createImageAndView(1u, 1u, VK_FORMAT_R8G8B8A8_UNORM, VK_SAMPLE_COUNT_1_BIT,
                                VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                VK_IMAGE_ASPECT_COLOR_BIT, s_clones.whiteTex.img, s_clones.whiteTex.mem, s_clones.whiteTex.view))
            return false;
        BufferCopy stg{};
        if (createHostBuffer(4u, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, stg) && stg.mapped)
        {
            const uint8_t white[4] = {255u, 255u, 255u, 255u};
            std::memcpy(stg.mapped, white, 4u);
            imageBarrier(s_vk.cmd, s_clones.whiteTex.img, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                         VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            VkBufferImageCopy reg{};
            reg.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            reg.imageExtent = {1u, 1u, 1u};
            vkCmdCopyBufferToImage(s_vk.cmd, stg.buffer, s_clones.whiteTex.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &reg);
            imageBarrier(s_vk.cmd, s_clones.whiteTex.img, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                         VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                         VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            sceneryDestroyBuffer(stg);
        }
    }

    const std::filesystem::path shaderDir = getExeDir() / "shaders";
    const VkShaderModule vert = createShaderModuleFromFile(shaderDir / "clone.vert.spv");
    const VkShaderModule frag = createShaderModuleFromFile(shaderDir / "clone.frag.spv");
    bool ok = (vert != VK_NULL_HANDLE && frag != VK_NULL_HANDLE);
    if (ok)
    {
        VkPipelineShaderStageCreateInfo stages[2]{};
        stages[0] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vert, "main", nullptr};
        stages[1] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, frag, "main", nullptr};
        const VkVertexInputBindingDescription bind{0, sizeof(CloneVert), VK_VERTEX_INPUT_RATE_VERTEX};
        const VkVertexInputAttributeDescription attrs[3] = {
            {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(CloneVert, pos)},
            {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(CloneVert, uv)},
            {2, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(CloneVert, normal)}};
        const VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, nullptr, 0, 1, &bind, 3, attrs};
        const VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, nullptr, 0, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_FALSE};
        const VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, nullptr, 0, 1, nullptr, 1, nullptr};
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL;
        rs.cullMode = VK_CULL_MODE_NONE;
        rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        rs.lineWidth = 1.0f;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = samples;
        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        ds.depthTestEnable = VK_TRUE;
        ds.depthWriteEnable = VK_TRUE;
        ds.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
        VkPipelineColorBlendAttachmentState cbAtt{};
        cbAtt.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        const VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, nullptr, 0, VK_FALSE, VK_LOGIC_OP_COPY, 1, &cbAtt, {0, 0, 0, 0}};
        const VkDynamicState dynS[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        const VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, nullptr, 0, 2, dynS};
        const VkFormat cFmt = VK_FORMAT_R8G8B8A8_UNORM;
        const VkPipelineRenderingCreateInfo rend{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, nullptr, 0, 1, &cFmt, VK_FORMAT_D32_SFLOAT, VK_FORMAT_UNDEFINED};
        VkGraphicsPipelineCreateInfo gpci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &rend};
        gpci.stageCount = 2; gpci.pStages = stages; gpci.pVertexInputState = &vi; gpci.pInputAssemblyState = &ia;
        gpci.pViewportState = &vp; gpci.pRasterizationState = &rs; gpci.pMultisampleState = &ms;
        gpci.pDepthStencilState = &ds; gpci.pColorBlendState = &cb; gpci.pDynamicState = &dyn; gpci.layout = s_clones.pipeLayout;
        ok = (vkCreateGraphicsPipelines(s_vk.device, VK_NULL_HANDLE, 1, &gpci, nullptr, &targetPipe) == VK_SUCCESS);
        if (ok && useMsaa)
            s_clones.msaaSamples = samples;
    }
    if (vert != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, vert, nullptr);
    if (frag != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, frag, nullptr);
    return ok;
}

VkDescriptorSet cloneGetTexSet(const RdScenery &scn, int16_t texIdx)
{
    const VkSampler samp = getOrCreateSampler(SamplerKey{rdgfx::TextureFilter::Linear, rdgfx::TextureFilter::Linear,
                                                         rdgfx::TextureWrap::Repeat, rdgfx::TextureWrap::Repeat});
    auto allocAndWrite = [&](VkImageView view, VkDescriptorSet &outSet) -> bool {
        const VkDescriptorSetAllocateInfo dsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, s_clones.descPool, 1, &s_clones.setLayout};
        if (vkAllocateDescriptorSets(s_vk.device, &dsai, &outSet) != VK_SUCCESS)
            return false;
        const VkDescriptorImageInfo dii{samp, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        const VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, outSet, 0, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &dii, nullptr, nullptr};
        vkUpdateDescriptorSets(s_vk.device, 1, &w, 0, nullptr);
        return true;
    };
    if (texIdx < 0 || static_cast<size_t>(texIdx) >= scn.textures.size() || !scn.textures[texIdx] ||
        scn.textures[texIdx]->width == 0u || scn.textures[texIdx]->height == 0u ||
        scn.textures[texIdx]->rgb.size() < static_cast<size_t>(scn.textures[texIdx]->width) * scn.textures[texIdx]->height * 3u)
    {
        if (s_clones.whiteTex.set == VK_NULL_HANDLE)
            allocAndWrite(s_clones.whiteTex.view, s_clones.whiteTex.set);
        return s_clones.whiteTex.set;
    }
    auto it = s_clones.texCache.find(texIdx);
    if (it != s_clones.texCache.end() && it->second.set != VK_NULL_HANDLE)
        return it->second.set;
    const RdSceneryTexture &tex = *scn.textures[texIdx];
    CloneTexGpu gpu{};
    if (!createImageAndView(tex.width, tex.height, VK_FORMAT_R8G8B8A8_UNORM, VK_SAMPLE_COUNT_1_BIT,
                            VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                            VK_IMAGE_ASPECT_COLOR_BIT, gpu.img, gpu.mem, gpu.view))
        return VK_NULL_HANDLE;
    const size_t pxCount = static_cast<size_t>(tex.width) * tex.height;
    BufferCopy stg{};
    if (!createHostBuffer(pxCount * 4u, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, stg) || !stg.mapped)
    {
        sceneryDestroyBuffer(stg);
        cloneDestroyTex(gpu);
        return VK_NULL_HANDLE;
    }
    uint8_t *dst = static_cast<uint8_t *>(stg.mapped);
    for (size_t i = 0; i < pxCount; ++i)
    {
        dst[i * 4u + 0u] = tex.rgb[i * 3u + 0u];
        dst[i * 4u + 1u] = tex.rgb[i * 3u + 1u];
        dst[i * 4u + 2u] = tex.rgb[i * 3u + 2u];
        dst[i * 4u + 3u] = 255u;
    }
    imageBarrier(s_vk.cmd, gpu.img, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                 VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkBufferImageCopy reg{};
    reg.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    reg.imageExtent = {tex.width, tex.height, 1u};
    vkCmdCopyBufferToImage(s_vk.cmd, stg.buffer, gpu.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &reg);
    imageBarrier(s_vk.cmd, gpu.img, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    sceneryDestroyBuffer(stg);
    if (!allocAndWrite(gpu.view, gpu.set))
    {
        cloneDestroyTex(gpu);
        return VK_NULL_HANDLE;
    }
    s_clones.texCache[texIdx] = gpu;
    return gpu.set;
}

const ClonePieceGpu *cloneEnsurePieceGpu(const RdScenery &scn, size_t pi)
{
    auto it = s_clones.pieceCache.find(pi);
    if (it != s_clones.pieceCache.end())
        return &it->second;
    if (pi >= scn.pieces.size())
        return nullptr;
    const RdSceneryPiece &pc = scn.pieces[pi];
    const size_t nv = pc.positions.size() / 3u;
    const size_t nTris = pc.indices.size() / 3u;
    if (nv == 0u || nTris == 0u)
        return nullptr;

    std::unordered_map<int16_t, std::vector<CloneVert>> byTex;
    float mnX = 1e30f, mnY = 1e30f, mnZ = 1e30f, mxX = -1e30f, mxZ = -1e30f;
    for (size_t vi = 0; vi < nv; ++vi)
    {
        const float px = pc.positions[vi * 3u + 0u];
        const float py = pc.positions[vi * 3u + 1u];
        const float pz = pc.positions[vi * 3u + 2u];
        mnX = std::min(mnX, px); mxX = std::max(mxX, px);
        mnY = std::min(mnY, py);
        mnZ = std::min(mnZ, pz); mxZ = std::max(mxZ, pz);
    }
    for (size_t ti = 0; ti < nTris; ++ti)
    {
        const uint32_t i0 = pc.indices[ti * 3u + 0u];
        const uint32_t i1 = pc.indices[ti * 3u + 1u];
        const uint32_t i2 = pc.indices[ti * 3u + 2u];
        if (i0 >= nv || i1 >= nv || i2 >= nv)
            continue;
        const float *p0 = &pc.positions[i0 * 3u];
        const float *p1 = &pc.positions[i1 * 3u];
        const float *p2 = &pc.positions[i2 * 3u];
        const float e1[3] = {p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]};
        const float e2[3] = {p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]};
        float nx = e1[1] * e2[2] - e1[2] * e2[1];
        float ny = e1[2] * e2[0] - e1[0] * e2[2];
        float nz = e1[0] * e2[1] - e1[1] * e2[0];
        const float nl = std::sqrt(nx * nx + ny * ny + nz * nz);
        if (nl > 1e-6f) { nx /= nl; ny /= nl; nz /= nl; }
        else { nx = 0.0f; ny = 1.0f; nz = 0.0f; }
        const bool hasUv = (ti * 6u + 5u < pc.uvs.size());
        const int16_t texIdx = (ti < pc.triTex.size()) ? pc.triTex[ti] : -1;
        auto &vec = byTex[texIdx];
        const float *pts[3] = {p0, p1, p2};
        for (int k = 0; k < 3; ++k)
        {
            CloneVert cv{};
            cv.pos[0] = pts[k][0]; cv.pos[1] = pts[k][1]; cv.pos[2] = pts[k][2];
            cv.uv[0] = hasUv ? pc.uvs[ti * 6u + k * 2u + 0u] : 0.0f;
            cv.uv[1] = hasUv ? pc.uvs[ti * 6u + k * 2u + 1u] : 0.0f;
            cv.normal[0] = nx; cv.normal[1] = ny; cv.normal[2] = nz;
            vec.push_back(cv);
        }
    }
    ClonePieceGpu pg{};
    pg.pivot[0] = 0.5f * (mnX + mxX);
    pg.pivot[1] = mnY;
    pg.pivot[2] = 0.5f * (mnZ + mxZ);
    std::vector<CloneVert> flat;
    for (auto &kv : byTex)
    {
        if (kv.second.empty()) continue;
        CloneBatch b;
        b.texIdx = kv.first;
        b.firstVert = static_cast<uint32_t>(flat.size());
        b.vertCount = static_cast<uint32_t>(kv.second.size());
        flat.insert(flat.end(), kv.second.begin(), kv.second.end());
        pg.batches.push_back(b);
    }
    if (flat.empty())
        return nullptr;
    const VkDeviceSize bytes = static_cast<VkDeviceSize>(flat.size() * sizeof(CloneVert));
    if (!createHostBuffer(bytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, pg.vb) || !pg.vb.mapped)
    {
        sceneryDestroyBuffer(pg.vb);
        return nullptr;
    }
    std::memcpy(pg.vb.mapped, flat.data(), static_cast<size_t>(bytes));
    auto res = s_clones.pieceCache.emplace(pi, std::move(pg));
    return &res.first->second;
}

void sceneryDrawClones(const RdEnhanceFrame &frame, bool useMsaa) // FEAT-T5
{
    const RdLampSnapshot snap = ps2xLampsSnapshot();
    if (snap.clones.empty())
        return;
    uint64_t gen = 0;
    const std::shared_ptr<const RdScenery> scn = ps2xSceneryCurrent(gen);
    if (!scn)
        return;
    if (gen != s_clones.cachedGen)
    {
        cloneClearSceneCache();
        s_clones.cachedGen = gen;
    }
    double clipD[4][4], invD[4][4];
    if (!enhBuildMatrices(frame, clipD, invD) || !cloneEnsurePipeline(useMsaa))
        return;

    const RdEnhanceSettings enhS = ps2xEnhanceSettings();
    const float sl = std::sqrt(enhS.sunDir[0] * enhS.sunDir[0] + enhS.sunDir[1] * enhS.sunDir[1] + enhS.sunDir[2] * enhS.sunDir[2]);
    const float sunOk = (sl > 1e-4f) ? 1.0f : 0.0f;
    const float sdx = (sl > 1e-4f) ? (enhS.sunDir[0] / sl) : 0.3f;
    const float sdy = (sl > 1e-4f) ? (enhS.sunDir[1] / sl) : 0.9f;
    const float sdz = (sl > 1e-4f) ? (enhS.sunDir[2] / sl) : 0.3f;

    float clipCol[16];
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r)
            clipCol[c * 4 + r] = static_cast<float>(clipD[r][c]);

    ensureRenderPass(false, 0.0f, 0.0f, 0.0f, 1.0f);
    vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, useMsaa ? s_clones.pipelineMsaa : s_clones.pipeline);
    const VkViewport vp = s_vk.enh3dViewport;
    const VkRect2D sc{{std::max(0, static_cast<int32_t>(vp.x)), std::max(0, static_cast<int32_t>(vp.y))},
                      {static_cast<uint32_t>(std::max(1.0f, vp.width)), static_cast<uint32_t>(std::max(1.0f, vp.height))}};
    vkCmdSetViewport(s_vk.cmd, 0, 1, &vp);
    vkCmdSetScissor(s_vk.cmd, 0, 1, &sc);

    for (const RdClone &cl : snap.clones)
    {
        size_t pi = 0;
        if (!ps2xSceneryFindPieceIndex(cl.source, pi))
        {
            const std::string missKey = snap.stage + "|" + cl.source;
            if (s_clones.loggedMissing.insert(missKey).second)
                ps2xSafeLog("[clone] missing source '%s' in stage '%s'\n", cl.source.c_str(), snap.stage.c_str());
            continue;
        }
        const ClonePieceGpu *pg = cloneEnsurePieceGpu(*scn, pi);
        if (!pg)
            continue;
        const float yawRad = cl.yaw * (3.14159265358979323846f / 180.0f);
        const float cosY = std::cos(yawRad);
        const float sinY = std::sin(yawRad);
        const float c = cosY * cl.scale;
        const float s = sinY * cl.scale;
        const float scVal = cl.scale;
        const float model[16] = {
            c, 0.0f, -s, 0.0f,
            0.0f, scVal, 0.0f, 0.0f,
            s, 0.0f, c, 0.0f,
            cl.pos[0] - (c * pg->pivot[0] + s * pg->pivot[2]),
            cl.pos[1] - scVal * pg->pivot[1],
            cl.pos[2] - (-s * pg->pivot[0] + c * pg->pivot[2]),
            1.0f};
        ClonePush push{};
        for (int col = 0; col < 4; ++col)
            for (int row = 0; row < 4; ++row)
                push.mvp[col * 4 + row] = clipCol[0 * 4 + row] * model[col * 4 + 0] +
                                          clipCol[1 * 4 + row] * model[col * 4 + 1] +
                                          clipCol[2 * 4 + row] * model[col * 4 + 2] +
                                          clipCol[3 * 4 + row] * model[col * 4 + 3];
        push.tint[0] = cl.tint[0];
        push.tint[1] = cl.tint[1];
        push.tint[2] = cl.tint[2];
        push.localSun[0] = cosY * sdx - sinY * sdz;
        push.localSun[1] = sdy;
        push.localSun[2] = sinY * sdx + cosY * sdz;
        push.localSun[3] = sunOk;

        const VkDeviceSize vbOff = 0;
        vkCmdBindVertexBuffers(s_vk.cmd, 0, 1, &pg->vb.buffer, &vbOff);
        for (const CloneBatch &b : pg->batches)
        {
            const VkDescriptorSet texSet = cloneGetTexSet(*scn, b.texIdx);
            if (texSet == VK_NULL_HANDLE)
                continue;
            push.tint[3] = (b.texIdx >= 0) ? 1.0f : 0.0f;
            vkCmdBindDescriptorSets(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_clones.pipeLayout, 0, 1, &texSet, 0, nullptr);
            vkCmdPushConstants(s_vk.cmd, s_clones.pipeLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
            vkCmdDraw(s_vk.cmd, b.vertCount, 1, b.firstVert, 0);
        }
    }
    enhEndRendering();
    invalidateCommandBufferState();
}

} // namespace // FIX-SCN3
