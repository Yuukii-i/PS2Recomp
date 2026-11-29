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
    size_t vertexCount = 0;
    size_t indexCount = 0;
    uint64_t uploadedGen = 0;

    std::vector<RdSceneryRetiredBuf> retired;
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
    s_scn.vertexCount = 0;
    s_scn.indexCount = 0;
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
        s_scn.indexBuffer.buffer != VK_NULL_HANDLE)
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

    if (verts.empty() || edgeKeys.empty())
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
    const VkDeviceSize vbBytes = static_cast<VkDeviceSize>(verts.size() * sizeof(float));
    const VkDeviceSize ibBytes = static_cast<VkDeviceSize>(indices.size() * sizeof(uint32_t));
    if (!createHostBuffer(vbBytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, newVb) ||
        !createHostBuffer(ibBytes, VK_BUFFER_USAGE_INDEX_BUFFER_BIT, newIb))
    {
        sceneryDestroyBuffer(newVb);
        sceneryDestroyBuffer(newIb);
        return false;
    }

    std::memcpy(newVb.mapped, verts.data(), static_cast<size_t>(vbBytes));
    std::memcpy(newIb.mapped, indices.data(), static_cast<size_t>(ibBytes));

    sceneryRetireActiveBuffers();
    s_scn.vertexBuffer = newVb;
    s_scn.indexBuffer = newIb;
    s_scn.vertexCount = verts.size() / 3u;
    s_scn.indexCount = indices.size();
    s_scn.uploadedGen = gen;

    ps2xSafeLog("[scenery] gpu verts=%zu lines=%zu\n", s_scn.vertexCount, s_scn.indexCount / 2u);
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
    sceneryDestroyBuffer(s_scn.vertexBuffer);
    sceneryDestroyBuffer(s_scn.indexBuffer);
    for (RdSceneryRetiredBuf &rb : s_scn.retired)
        sceneryDestroyBuffer(rb.buf);
    s_scn.retired.clear();
    s_scn.vertexCount = 0;
    s_scn.indexCount = 0;
    s_scn.uploadedGen = 0;
    s_scn.pipelineSamples = VK_SAMPLE_COUNT_1_BIT;
    s_scn.pipelineFormat = VK_FORMAT_UNDEFINED;
}

} // namespace // FIX-SCN3
