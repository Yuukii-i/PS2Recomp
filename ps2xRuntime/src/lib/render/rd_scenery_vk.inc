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
    size_t vertexCount = 0;
    size_t indexCount = 0;
    size_t triIndexCount = 0; // FEAT-SCN4
    size_t lastLoggedVerts = 0; // FEAT-SCN4
    size_t lastLoggedLines = 0; // FEAT-SCN4
    uint64_t uploadedGen = 0;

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

    uint32_t baseVertex = 0;
    for (const RdSceneryPiece &p : scenery->pieces)
    {
        const uint32_t pieceVerts = static_cast<uint32_t>(p.positions.size() / 3u);
        if (pieceVerts == 0 || p.indices.size() < 3u)
            continue;
        verts.insert(verts.end(), p.positions.begin(), p.positions.end());

        const size_t triCount = p.indices.size() / 3u;
        for (size_t t = 0; t < triCount; ++t)
        {
            const uint32_t v0 = p.indices[t * 3u + 0u];
            const uint32_t v1 = p.indices[t * 3u + 1u];
            const uint32_t v2 = p.indices[t * 3u + 2u];
            if (v0 >= pieceVerts || v1 >= pieceVerts || v2 >= pieceVerts)
                continue;
            triIndices.push_back(baseVertex + v0); // FEAT-SCN4
            triIndices.push_back(baseVertex + v1); // FEAT-SCN4
            triIndices.push_back(baseVertex + v2); // FEAT-SCN4
            const uint32_t e[3][2] = {{v0, v1}, {v1, v2}, {v2, v0}};
            for (int k = 0; k < 3; ++k)
            {
                const uint32_t a = baseVertex + std::min(e[k][0], e[k][1]);
                const uint32_t b = baseVertex + std::max(e[k][0], e[k][1]);
                if (a != b)
                    edgeKeys.push_back((static_cast<uint64_t>(a) << 32u) | static_cast<uint64_t>(b));
            }
        }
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
    s_scn.vertexCount = verts.size() / 3u;
    s_scn.indexCount = indices.size();
    s_scn.triIndexCount = triIndices.size(); // FEAT-SCN4
    s_scn.uploadedGen = gen;

    const size_t lineCount = s_scn.indexCount / 2u; // FEAT-SCN4
    if (s_scn.vertexCount != s_scn.lastLoggedVerts || lineCount != s_scn.lastLoggedLines) // FEAT-SCN4
    {
        s_scn.lastLoggedVerts = s_scn.vertexCount; // FEAT-SCN4
        s_scn.lastLoggedLines = lineCount; // FEAT-SCN4
        ps2xSafeLog("[scenery] gpu verts=%zu lines=%zu\n", s_scn.vertexCount, lineCount);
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
constexpr float kSunHalfExtent = 1000.0f; // FEAT-SCN4
constexpr float kSunHalfDepth = 4000.0f; // FEAT-SCN4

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

    const VkDynamicState dynStates[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dyn{};
    dyn.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dyn.dynamicStateCount = 2;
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

bool sceneryUpdateSunMap(const float camPos[3], const float sunDir[3]) // FEAT-SCN4
{
    if (!camPos || !sunDir || s_vk.cmd == VK_NULL_HANDLE)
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
        // cross((1,0,0), (sx,sy,sz)) = (0, -sz, sy)
        rx = 0.0f; ry = -sz; rz = sy;
    }
    else
    {
        // cross((0,1,0), (sx,sy,sz)) = (sz, 0, -sx)
        rx = sz; ry = 0.0f; rz = -sx;
    }
    const float rLen = std::sqrt(rx * rx + ry * ry + rz * rz);
    if (!(rLen > 1e-5f))
    {
        s_scn.sunMapValid = false;
        return false;
    }
    rx /= rLen; ry /= rLen; rz /= rLen;
    // U = cross(sunDir, R)
    const float ux = sy * rz - sz * ry;
    const float uy = sz * rx - sx * rz;
    const float uz = sx * ry - sy * rx;

    const float texelWorld = (2.0f * kSunHalfExtent) / static_cast<float>(kSunMapSize);
    const float camLx = camPos[0] * rx + camPos[1] * ry + camPos[2] * rz;
    const float camLy = camPos[0] * ux + camPos[1] * uy + camPos[2] * uz;
    const float camLz = -(camPos[0] * sx + camPos[1] * sy + camPos[2] * sz);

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
    vkCmdPushConstants(s_vk.cmd, s_scn.sunPipeLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, 64u, s_scn.sunFromWorld);
    vkCmdBindVertexBuffers(s_vk.cmd, 0, 1, &s_scn.vertexBuffer.buffer, &vbOffset);
    vkCmdBindIndexBuffer(s_vk.cmd, s_scn.triIndexBuffer.buffer, 0, VK_INDEX_TYPE_UINT32);
    vkCmdDrawIndexed(s_vk.cmd, static_cast<uint32_t>(s_scn.triIndexCount), 1, 0, 0, 0);
    vkCmdEndRendering(s_vk.cmd);

    imageBarrier(s_vk.cmd, s_scn.sunDepthImage, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);

    s_scn.sunLayoutInit = true;
    s_scn.sunMapValid = true;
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
    outParams[2] = 0.0f;
    outParams[3] = 0.0f;
}

VkImageView scenerySunView() // FEAT-SCN4
{
    return s_scn.sunMapValid ? s_scn.sunDepthView : s_scn.dummyDepthView;
}

VkSampler scenerySunSampler() // FEAT-SCN4
{
    return s_scn.sunCompareSampler;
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
    sceneryDestroyBuffer(s_scn.vertexBuffer);
    sceneryDestroyBuffer(s_scn.indexBuffer);
    sceneryDestroyBuffer(s_scn.triIndexBuffer); // FEAT-SCN4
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
    s_scn.dummyLayoutInit = false; // FEAT-SCN4
    s_scn.pipelineSamples = VK_SAMPLE_COUNT_1_BIT;
    s_scn.pipelineFormat = VK_FORMAT_UNDEFINED;
}

} // namespace // FIX-SCN3
