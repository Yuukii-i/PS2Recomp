// FEAT-WATER1: debug view 10 water overlay (included by rd_gfx_vk.cpp after rd_dof_vk.inc)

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

struct WaterRetiredBuf
{
    BufferCopy buf{};
    uint32_t framesLeft = 0;
};

struct RdWaterVkState
{
    BufferCopy vertexBuffer{};
    uint32_t vertexCount = 0;
    uint64_t uploadedLayoutHash = 0;
    std::vector<WaterRetiredBuf> retired;

    std::vector<BufferCopy> ubos;
    VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
    VkPipelineLayout pipeLayout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkDescriptorPool descPool = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> sets;
    bool pipelineMsaa = false;
    bool ready = false;
};

RdWaterVkState s_water;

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
        enhDestroyBuffer(s_water.retired[i].buf);
        s_water.retired[i] = std::move(s_water.retired.back());
        s_water.retired.pop_back();
    }
}

void waterRetireVertexBuffer()
{
    if (s_water.vertexBuffer.buffer != VK_NULL_HANDLE)
    {
        s_water.retired.push_back(WaterRetiredBuf{s_water.vertexBuffer, std::max(1u, s_vk.framesInFlight)});
        s_water.vertexBuffer = BufferCopy{};
    }
    s_water.vertexCount = 0;
}

bool waterEnsurePipeline(bool useMsaa)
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

void waterEnsureGeometry()
{
    uint64_t scnGen = 0;
    const std::shared_ptr<const RdScenery> scn = ps2xSceneryCurrent(scnGen);
    if (!scn || scn->water.empty())
    {
        if (s_water.vertexBuffer.buffer != VK_NULL_HANDLE)
        {
            waterRetireVertexBuffer();
            s_water.uploadedLayoutHash = 0;
        }
        return;
    }
    if (scn->layoutHash == s_water.uploadedLayoutHash && s_water.uploadedLayoutHash != 0)
        return;

    waterRetireVertexBuffer();
    s_water.uploadedLayoutHash = scn->layoutHash;

    std::vector<float> verts;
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
            verts.push_back(pc.positions[i0 * 3u + 0u]);
            verts.push_back(pc.positions[i0 * 3u + 1u]);
            verts.push_back(pc.positions[i0 * 3u + 2u]);
            verts.push_back(pc.positions[i1 * 3u + 0u]);
            verts.push_back(pc.positions[i1 * 3u + 1u]);
            verts.push_back(pc.positions[i1 * 3u + 2u]);
            verts.push_back(pc.positions[i2 * 3u + 0u]);
            verts.push_back(pc.positions[i2 * 3u + 1u]);
            verts.push_back(pc.positions[i2 * 3u + 2u]);
        }
    }
    if (verts.empty())
        return;

    const VkDeviceSize bytes = static_cast<VkDeviceSize>(verts.size()) * sizeof(float);
    if (!createHostBuffer(bytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, s_water.vertexBuffer))
        return;
    if (s_water.vertexBuffer.mapped)
        std::memcpy(s_water.vertexBuffer.mapped, verts.data(), static_cast<size_t>(bytes));
    s_water.vertexCount = static_cast<uint32_t>(verts.size() / 3u);
}

void waterDestroy()
{
    if (s_vk.device == VK_NULL_HANDLE)
        return;
    waterRetireVertexBuffer();
    for (WaterRetiredBuf &rb : s_water.retired)
        enhDestroyBuffer(rb.buf);
    s_water.retired.clear();
    if (s_water.pipeline != VK_NULL_HANDLE) vkDestroyPipeline(s_vk.device, s_water.pipeline, nullptr);
    if (s_water.pipeLayout != VK_NULL_HANDLE) vkDestroyPipelineLayout(s_vk.device, s_water.pipeLayout, nullptr);
    if (s_water.descPool != VK_NULL_HANDLE) vkDestroyDescriptorPool(s_vk.device, s_water.descPool, nullptr);
    if (s_water.setLayout != VK_NULL_HANDLE) vkDestroyDescriptorSetLayout(s_vk.device, s_water.setLayout, nullptr);
    for (BufferCopy &b : s_water.ubos)
        enhDestroyBuffer(b);
    s_water = RdWaterVkState{};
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
    if (!waterEnsurePipeline(useMsaa))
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

} // namespace // FEAT-WATER1
