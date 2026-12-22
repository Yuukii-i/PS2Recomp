// FEAT-DOF1: proper lens-blur depth of field (included by rd_gfx_vk.cpp after rd_relief_vk.inc)

namespace
{

struct DofUniforms
{
    float worldFromNdc[16];
    float camRowW[4];
    float viewport[4];
    float target[4];
    float halfTarget[4];
    float params[4];     // x = strength, y = focus, z = range, w = blur (%)
    float focusParam[4]; // x = effectiveMode, y = targetFocus, z = dt, w = reset (0/1)
    float extra[4];      // x = highlights, y = debugFocus (0/1), z = hybrid (0/1), w = debugWeight (0/1) // FIX-T191 // FIX-T194
    float hybridInfo[4]; // FIX-T191: x = opCount, w = zLessEqual // FIX-T196
    float hybridOps[33][4]; // FIX-T196: x = depth, y = val, z = always, w = kind (0=MASK, 1=C44, 2=FIX)
};
static_assert(sizeof(DofUniforms) == (16 + 41 * 4) * sizeof(float), "DofUniforms std140 layout"); // FIX-T191 // FIX-T194

struct RdDofVkState
{
    uint32_t fullW = 0; // FIX-T191
    uint32_t fullH = 0; // FIX-T191
    uint32_t halfW = 0;
    uint32_t halfH = 0;

    VkImage hybridCopyImg = VK_NULL_HANDLE; // FIX-T191
    VkDeviceMemory hybridCopyMem = VK_NULL_HANDLE; // FIX-T191
    VkImageView hybridCopyView = VK_NULL_HANDLE; // FIX-T191

    VkImage focusImg[2] = {};
    VkDeviceMemory focusMem[2] = {};
    VkImageView focusView[2] = {};
    bool focusInit[2] = {};
    uint32_t focusWriteIdx = 0;
    std::string focusStage;
    std::chrono::steady_clock::time_point prevTime{};
    bool hasPrevTime = false;

    VkImage halfCocImg = VK_NULL_HANDLE;
    VkDeviceMemory halfCocMem = VK_NULL_HANDLE;
    VkImageView halfCocView = VK_NULL_HANDLE;
    VkImageLayout halfCocLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    VkImage halfGatherImg = VK_NULL_HANDLE;
    VkDeviceMemory halfGatherMem = VK_NULL_HANDLE;
    VkImageView halfGatherView = VK_NULL_HANDLE;
    VkImageLayout halfGatherLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    VkImage halfSmoothImg = VK_NULL_HANDLE;
    VkDeviceMemory halfSmoothMem = VK_NULL_HANDLE;
    VkImageView halfSmoothView = VK_NULL_HANDLE;
    VkImageLayout halfSmoothLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    std::vector<BufferCopy> ubos;
    VkDescriptorPool descPool = VK_NULL_HANDLE;

    VkDescriptorSetLayout focusSetLayout = VK_NULL_HANDLE;
    VkPipelineLayout focusPipeLayout = VK_NULL_HANDLE;
    VkPipeline focusPipeline = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> focusSets;

    VkDescriptorSetLayout cocSetLayout = VK_NULL_HANDLE;
    VkPipelineLayout cocPipeLayout = VK_NULL_HANDLE;
    VkPipeline cocPipeline = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> cocSets;

    VkDescriptorSetLayout singleTexSetLayout = VK_NULL_HANDLE;
    VkPipelineLayout singleTexPipeLayout = VK_NULL_HANDLE;
    VkPipeline gatherPipeline = VK_NULL_HANDLE;
    VkPipeline smoothPipeline = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> gatherSets;
    std::vector<VkDescriptorSet> smoothSets;

    VkDescriptorSetLayout compSetLayout = VK_NULL_HANDLE;
    VkPipelineLayout compPipeLayout = VK_NULL_HANDLE;
    VkPipeline compPipeline = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> compSets;

    bool builtMsaa = false;
    bool ready = false;
};

RdDofVkState s_dof;
uint32_t s_dofVkCreateCount = 0u; // DOF_ZLOG

bool dofCreatePipe(VkShaderModule vert, VkShaderModule frag, VkPipelineLayout layout,
                   VkFormat colorFmt, VkSampleCountFlagBits samples, VkPipeline &outPipe)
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
    ms.rasterizationSamples = samples;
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
    gpci.layout = layout;
    return vkCreateGraphicsPipelines(s_vk.device, VK_NULL_HANDLE, 1, &gpci, nullptr, &outPipe) == VK_SUCCESS;
}

bool dofEnsureResources(bool useMsaa)
{
    const uint32_t fw = std::max(1u, s_vk.targetW); // FIX-T191
    const uint32_t fh = std::max(1u, s_vk.targetH); // FIX-T191
    const uint32_t hw = std::max(1u, s_vk.targetW / 2u);
    const uint32_t hh = std::max(1u, s_vk.targetH / 2u);
    if (s_dof.ready && s_dof.fullW == fw && s_dof.fullH == fh && s_dof.halfW == hw && s_dof.halfH == hh && s_dof.builtMsaa == useMsaa) // FIX-T191
        return true;
    ++s_dofVkCreateCount; // DOF_ZLOG
    if (s_dof.ready)
        dofDestroy();

    s_dof.fullW = fw; // FIX-T191
    s_dof.fullH = fh; // FIX-T191
    s_dof.halfW = hw;
    s_dof.halfH = hh;
    s_dof.builtMsaa = useMsaa;

    if (!createImageAndView(fw, fh, VK_FORMAT_R8G8B8A8_UNORM, VK_SAMPLE_COUNT_1_BIT, // FIX-T191
                            VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                            VK_IMAGE_ASPECT_COLOR_BIT, s_dof.hybridCopyImg, s_dof.hybridCopyMem, s_dof.hybridCopyView))
        return false;

    for (int i = 0; i < 2; ++i)
    {
        if (!createImageAndView(1u, 1u, VK_FORMAT_R32_SFLOAT, VK_SAMPLE_COUNT_1_BIT,
                                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                VK_IMAGE_ASPECT_COLOR_BIT, s_dof.focusImg[i], s_dof.focusMem[i], s_dof.focusView[i]))
            return false;
        s_dof.focusInit[i] = false;
    }

    auto makeHalf = [&](VkImage &img, VkDeviceMemory &mem, VkImageView &view) {
        return createImageAndView(hw, hh, VK_FORMAT_R16G16B16A16_SFLOAT, VK_SAMPLE_COUNT_1_BIT,
                                  VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                  VK_IMAGE_ASPECT_COLOR_BIT, img, mem, view);
    };
    if (!makeHalf(s_dof.halfCocImg, s_dof.halfCocMem, s_dof.halfCocView) ||
        !makeHalf(s_dof.halfGatherImg, s_dof.halfGatherMem, s_dof.halfGatherView) ||
        !makeHalf(s_dof.halfSmoothImg, s_dof.halfSmoothMem, s_dof.halfSmoothView))
        return false;

    const VkDescriptorSetLayoutBinding focusB[3] = {
        {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
    const VkDescriptorSetLayoutBinding cocB[4] = {
        {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
    const VkDescriptorSetLayoutBinding singleB[2] = {
        {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
    const VkDescriptorSetLayoutBinding compB[5] = {
        {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {4, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};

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
    if (!makeLayout(focusB, 3u, s_dof.focusSetLayout, s_dof.focusPipeLayout) ||
        !makeLayout(cocB, 4u, s_dof.cocSetLayout, s_dof.cocPipeLayout) ||
        !makeLayout(singleB, 2u, s_dof.singleTexSetLayout, s_dof.singleTexPipeLayout) ||
        !makeLayout(compB, 5u, s_dof.compSetLayout, s_dof.compPipeLayout))
        return false;

    const VkDescriptorPoolSize poolSizes[2] = {
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 5u * s_vk.framesInFlight},
        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 11u * s_vk.framesInFlight}};
    VkDescriptorPoolCreateInfo dpci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dpci.maxSets = 5u * s_vk.framesInFlight;
    dpci.poolSizeCount = 2;
    dpci.pPoolSizes = poolSizes;
    if (vkCreateDescriptorPool(s_vk.device, &dpci, nullptr, &s_dof.descPool) != VK_SUCCESS)
        return false;

    const std::filesystem::path shaderDir = getExeDir() / "shaders";
    const VkShaderModule vert = createShaderModuleFromFile(shaderDir / "fx_full.vert.spv");
    const VkShaderModule focusFrag = createShaderModuleFromFile(shaderDir / (useMsaa ? "dof_focus_ms.frag.spv" : "dof_focus.frag.spv"));
    const VkShaderModule cocFrag = createShaderModuleFromFile(shaderDir / (useMsaa ? "dof_coc_ms.frag.spv" : "dof_coc.frag.spv"));
    const VkShaderModule gatherFrag = createShaderModuleFromFile(shaderDir / "dof_gather.frag.spv");
    const VkShaderModule smoothFrag = createShaderModuleFromFile(shaderDir / "dof_smooth.frag.spv");
    const VkShaderModule compFrag = createShaderModuleFromFile(shaderDir / (useMsaa ? "dof_comp_ms.frag.spv" : "dof_comp.frag.spv"));

    bool ok = (vert != VK_NULL_HANDLE && focusFrag != VK_NULL_HANDLE && cocFrag != VK_NULL_HANDLE &&
               gatherFrag != VK_NULL_HANDLE && smoothFrag != VK_NULL_HANDLE && compFrag != VK_NULL_HANDLE);
    if (ok)
    {
        const VkSampleCountFlagBits msaaCount = useMsaa ? s_vk.msaaSamples : VK_SAMPLE_COUNT_1_BIT;
        ok = dofCreatePipe(vert, focusFrag, s_dof.focusPipeLayout, VK_FORMAT_R32_SFLOAT, VK_SAMPLE_COUNT_1_BIT, s_dof.focusPipeline) &&
             dofCreatePipe(vert, cocFrag, s_dof.cocPipeLayout, VK_FORMAT_R16G16B16A16_SFLOAT, VK_SAMPLE_COUNT_1_BIT, s_dof.cocPipeline) &&
             dofCreatePipe(vert, gatherFrag, s_dof.singleTexPipeLayout, VK_FORMAT_R16G16B16A16_SFLOAT, VK_SAMPLE_COUNT_1_BIT, s_dof.gatherPipeline) &&
             dofCreatePipe(vert, smoothFrag, s_dof.singleTexPipeLayout, VK_FORMAT_R16G16B16A16_SFLOAT, VK_SAMPLE_COUNT_1_BIT, s_dof.smoothPipeline) &&
             dofCreatePipe(vert, compFrag, s_dof.compPipeLayout, VK_FORMAT_R8G8B8A8_UNORM, msaaCount, s_dof.compPipeline);
    }
    if (vert != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, vert, nullptr);
    if (focusFrag != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, focusFrag, nullptr);
    if (cocFrag != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, cocFrag, nullptr);
    if (gatherFrag != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, gatherFrag, nullptr);
    if (smoothFrag != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, smoothFrag, nullptr);
    if (compFrag != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, compFrag, nullptr);
    if (!ok)
        return false;

    s_dof.ubos.assign(s_vk.framesInFlight, BufferCopy{});
    s_dof.focusSets.assign(s_vk.framesInFlight, VK_NULL_HANDLE);
    s_dof.cocSets.assign(s_vk.framesInFlight, VK_NULL_HANDLE);
    s_dof.gatherSets.assign(s_vk.framesInFlight, VK_NULL_HANDLE);
    s_dof.smoothSets.assign(s_vk.framesInFlight, VK_NULL_HANDLE);
    s_dof.compSets.assign(s_vk.framesInFlight, VK_NULL_HANDLE);

    auto allocSet = [&](VkDescriptorSetLayout sl, VkDescriptorSet &outSet) {
        VkDescriptorSetAllocateInfo dsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        dsai.descriptorPool = s_dof.descPool;
        dsai.descriptorSetCount = 1;
        dsai.pSetLayouts = &sl;
        return vkAllocateDescriptorSets(s_vk.device, &dsai, &outSet) == VK_SUCCESS;
    };
    for (uint32_t f = 0; f < s_vk.framesInFlight; ++f)
    {
        if (!createHostBuffer(sizeof(DofUniforms), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, s_dof.ubos[f]) ||
            !allocSet(s_dof.focusSetLayout, s_dof.focusSets[f]) ||
            !allocSet(s_dof.cocSetLayout, s_dof.cocSets[f]) ||
            !allocSet(s_dof.singleTexSetLayout, s_dof.gatherSets[f]) ||
            !allocSet(s_dof.singleTexSetLayout, s_dof.smoothSets[f]) ||
            !allocSet(s_dof.compSetLayout, s_dof.compSets[f]))
            return false;
    }

    s_dof.ready = true;
    return true;
}

void dofRenderQuad(VkImage dstImg, VkImageView dstView, VkImageLayout &dstLayout, uint32_t w, uint32_t h,
                   VkPipeline pipe, VkPipelineLayout layout, VkDescriptorSet set,
                   bool resolveMsaa = false, VkImageView resolveView = VK_NULL_HANDLE,
                   bool keepAttachmentLayout = false)
{
    imageBarrier(s_vk.cmd, dstImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 dstLayout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    dstLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    VkRenderingAttachmentInfo att{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    att.imageView = dstView;
    att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    att.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    if (resolveMsaa && resolveView != VK_NULL_HANDLE)
    {
        att.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
        att.resolveImageView = resolveView;
        att.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea = {{0, 0}, {w, h}};
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &att;

    const VkViewport vp{0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h), 0.0f, 1.0f};
    const VkRect2D sc{{0, 0}, {w, h}};
    vkCmdBeginRendering(s_vk.cmd, &ri);
    vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
    vkCmdBindDescriptorSets(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &set, 0, nullptr);
    vkCmdSetViewport(s_vk.cmd, 0, 1, &vp);
    vkCmdSetScissor(s_vk.cmd, 0, 1, &sc);
    vkCmdDraw(s_vk.cmd, 3u, 1u, 0u, 0u);
    vkCmdEndRendering(s_vk.cmd);

    if (!keepAttachmentLayout)
    {
        imageBarrier(s_vk.cmd, dstImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        dstLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }
}

void dofDestroy()
{
    if (s_vk.device == VK_NULL_HANDLE)
        return;
    if (s_dof.focusPipeline != VK_NULL_HANDLE) vkDestroyPipeline(s_vk.device, s_dof.focusPipeline, nullptr);
    if (s_dof.cocPipeline != VK_NULL_HANDLE) vkDestroyPipeline(s_vk.device, s_dof.cocPipeline, nullptr);
    if (s_dof.gatherPipeline != VK_NULL_HANDLE) vkDestroyPipeline(s_vk.device, s_dof.gatherPipeline, nullptr);
    if (s_dof.smoothPipeline != VK_NULL_HANDLE) vkDestroyPipeline(s_vk.device, s_dof.smoothPipeline, nullptr);
    if (s_dof.compPipeline != VK_NULL_HANDLE) vkDestroyPipeline(s_vk.device, s_dof.compPipeline, nullptr);

    if (s_dof.focusPipeLayout != VK_NULL_HANDLE) vkDestroyPipelineLayout(s_vk.device, s_dof.focusPipeLayout, nullptr);
    if (s_dof.cocPipeLayout != VK_NULL_HANDLE) vkDestroyPipelineLayout(s_vk.device, s_dof.cocPipeLayout, nullptr);
    if (s_dof.singleTexPipeLayout != VK_NULL_HANDLE) vkDestroyPipelineLayout(s_vk.device, s_dof.singleTexPipeLayout, nullptr);
    if (s_dof.compPipeLayout != VK_NULL_HANDLE) vkDestroyPipelineLayout(s_vk.device, s_dof.compPipeLayout, nullptr);

    if (s_dof.descPool != VK_NULL_HANDLE) vkDestroyDescriptorPool(s_vk.device, s_dof.descPool, nullptr);
    if (s_dof.focusSetLayout != VK_NULL_HANDLE) vkDestroyDescriptorSetLayout(s_vk.device, s_dof.focusSetLayout, nullptr);
    if (s_dof.cocSetLayout != VK_NULL_HANDLE) vkDestroyDescriptorSetLayout(s_vk.device, s_dof.cocSetLayout, nullptr);
    if (s_dof.singleTexSetLayout != VK_NULL_HANDLE) vkDestroyDescriptorSetLayout(s_vk.device, s_dof.singleTexSetLayout, nullptr);
    if (s_dof.compSetLayout != VK_NULL_HANDLE) vkDestroyDescriptorSetLayout(s_vk.device, s_dof.compSetLayout, nullptr);
    for (BufferCopy &b : s_dof.ubos)
        enhDestroyBuffer(b);

    for (int i = 0; i < 2; ++i)
    {
        if (s_dof.focusView[i] != VK_NULL_HANDLE) vkDestroyImageView(s_vk.device, s_dof.focusView[i], nullptr);
        if (s_dof.focusImg[i] != VK_NULL_HANDLE) vkDestroyImage(s_vk.device, s_dof.focusImg[i], nullptr);
        if (s_dof.focusMem[i] != VK_NULL_HANDLE) vkFreeMemory(s_vk.device, s_dof.focusMem[i], nullptr);
    }
    auto destroyHalf = [&](VkImage &img, VkDeviceMemory &mem, VkImageView &view) {
        if (view != VK_NULL_HANDLE) vkDestroyImageView(s_vk.device, view, nullptr);
        if (img != VK_NULL_HANDLE) vkDestroyImage(s_vk.device, img, nullptr);
        if (mem != VK_NULL_HANDLE) vkFreeMemory(s_vk.device, mem, nullptr);
    };
    destroyHalf(s_dof.hybridCopyImg, s_dof.hybridCopyMem, s_dof.hybridCopyView); // FIX-T191
    destroyHalf(s_dof.halfCocImg, s_dof.halfCocMem, s_dof.halfCocView);
    destroyHalf(s_dof.halfGatherImg, s_dof.halfGatherMem, s_dof.halfGatherView);
    destroyHalf(s_dof.halfSmoothImg, s_dof.halfSmoothMem, s_dof.halfSmoothView);
    s_dof = RdDofVkState{};
}

static inline int dofDebugMode() // FIX-T194 // DOF_ZLOG
{
    static const int s_mode = []() {
        const char *e = std::getenv("PS2X_DOF_DEBUG");
        if (!e) return 0;
        if (e[0] == '3') return 3; // DOF_DEBUG
        if (e[0] == '2') return 2;
        if (e[0] == '1') return 1;
        return 0;
    }();
    return s_mode;
}

static inline bool dofZLogOn() // DOF_ZLOG
{
    static const bool s_on = []() {
        const char *e = std::getenv("PS2X_DOF_ZLOG");
        return e && e[0] == '1';
    }();
    return s_on;
}

// FIX-T191: hybrid DoF driven by PS2 mask/composite depth ops + Enhanced blur kernel
bool dofDrawHybrid(const float *maskDepths, const float *maskAlphas, const uint8_t *maskAlways, uint32_t maskCount,
                   const float *compDepths, const float *compFixes, const uint8_t *compAlways, uint32_t compCount,
                   uint32_t comp44Count, float comp44Alpha, bool zLessEqual, int levels,
                   int vx, int vy, int vw, int vh)
{
    if (!s_vk.initialized || !s_vk.frameActive || s_vk.cmd == VK_NULL_HANDLE ||
        s_vk.targetW == 0u || s_vk.targetH == 0u || vw <= 0 || vh <= 0)
        return false;

    const bool zlog = dofZLogOn(); // DOF_ZLOG
    const auto t0 = zlog ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{}; // DOF_ZLOG
    const uint32_t createsBefore = s_dofVkCreateCount; // DOF_ZLOG
    const VkImageLayout depthLayoutEntry = s_vk.depthLayout; // DOF_ZLOG

    const bool useMsaa = (s_vk.msaaSamples > VK_SAMPLE_COUNT_1_BIT && s_vk.resolveImage != VK_NULL_HANDLE);
    enhEndRendering();
    if (!dofEnsureResources(useMsaa))
        return false;

    if (zlog) // DOF_ZLOG
    {
        static uint32_t s_vkDofFrame = 0u;
        static uint32_t s_vkLogLines = 0u;
        if ((s_vkDofFrame < 3u || (s_vkDofFrame % 120u) == 0u) && s_vkLogLines < 60u)
        {
            ++s_vkLogLines;
            ps2xSafeLog("[dofz-vk] dofFrame=%u depthImg=0x%llx depthView=0x%llx depthLayoutEntry=%d useMsaa=%d\n",
                        s_vkDofFrame,
                        static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(s_vk.depthImage)),
                        static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(s_vk.depthView)),
                        static_cast<int>(depthLayoutEntry),
                        useMsaa ? 1 : 0);
        }
        ++s_vkDofFrame;
    }

    constexpr float kHybridBlurPct[3] = {1.0f, 2.0f, 3.2f};
    const int lvlIdx = std::clamp(levels, 1, 3) - 1;

    DofUniforms u{};
    u.viewport[0] = static_cast<float>(vx);
    u.viewport[1] = static_cast<float>(s_vk.targetH) - static_cast<float>(vy + vh);
    u.viewport[2] = static_cast<float>(vw);
    u.viewport[3] = static_cast<float>(vh);
    u.target[0] = static_cast<float>(s_vk.targetW);
    u.target[1] = static_cast<float>(s_vk.targetH);
    u.target[2] = 1.0f / u.target[0];
    u.target[3] = 1.0f / u.target[1];
    u.halfTarget[0] = static_cast<float>(s_dof.halfW);
    u.halfTarget[1] = static_cast<float>(s_dof.halfH);
    u.halfTarget[2] = 1.0f / u.halfTarget[0];
    u.halfTarget[3] = 1.0f / u.halfTarget[1];
    u.params[3] = kHybridBlurPct[lvlIdx];
    u.extra[0] = 0.0f;
    u.extra[1] = 0.0f;
    u.extra[2] = 1.0f;
    u.extra[3] = static_cast<float>(dofDebugMode()); // FIX-T194 // DOF_ZLOG

    (void)compDepths; (void)compFixes; (void)compAlways; (void)compCount; (void)comp44Count; (void)comp44Alpha; // FIX-T196
    const uint32_t nOps = std::min<uint32_t>(maskCount, 33u); // FIX-T196
    u.hybridInfo[0] = static_cast<float>(nOps);
    u.hybridInfo[3] = zLessEqual ? 1.0f : 0.0f;
    for (uint32_t i = 0u; i < nOps; ++i)
    {
        u.hybridOps[i][0] = maskDepths[i];
        u.hybridOps[i][1] = maskAlphas[i];
        u.hybridOps[i][2] = (maskAlways[i] & 1u) ? 1.0f : 0.0f;
        u.hybridOps[i][3] = static_cast<float>((maskAlways[i] >> 1) & 3u);
    }

    if (s_dof.ubos[s_vk.curFrame].mapped)
        std::memcpy(s_dof.ubos[s_vk.curFrame].mapped, &u, sizeof(u));

    const VkImage srcImage = useMsaa ? s_vk.resolveImage : s_vk.colorImage;
    VkImageLayout &srcLayout = useMsaa ? s_vk.resolveLayout : s_vk.colorLayout;
    enhColorToTransferSrc(srcImage, srcLayout);

    imageBarrier(s_vk.cmd, s_dof.hybridCopyImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                 VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                 VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkImageCopy region{};
    region.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.extent = {s_vk.targetW, s_vk.targetH, 1u};
    vkCmdCopyImage(s_vk.cmd, srcImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   s_dof.hybridCopyImg, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    imageBarrier(s_vk.cmd, s_dof.hybridCopyImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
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

    if (!s_dof.focusInit[0])
    {
        imageBarrier(s_vk.cmd, s_dof.focusImg[0], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        s_dof.focusInit[0] = true;
    }

    const VkSampler nearest = getOrCreateSampler(SamplerKey{rdgfx::TextureFilter::Nearest, rdgfx::TextureFilter::Nearest,
                                                            rdgfx::TextureWrap::Clamp, rdgfx::TextureWrap::Clamp});
    const VkSampler linear = getOrCreateSampler(SamplerKey{rdgfx::TextureFilter::Linear, rdgfx::TextureFilter::Linear,
                                                           rdgfx::TextureWrap::Clamp, rdgfx::TextureWrap::Clamp});
    const VkDescriptorBufferInfo uboInfo{s_dof.ubos[s_vk.curFrame].buffer, 0, sizeof(DofUniforms)};
    const VkDescriptorImageInfo colorImg{nearest, s_dof.hybridCopyView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo depthImg{nearest, s_vk.depthView, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo dummyFocusImg{nearest, s_dof.focusView[0], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo halfCocImg{linear, s_dof.halfCocView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo halfGatherImg{linear, s_dof.halfGatherView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo halfSmoothImg{linear, s_dof.halfSmoothView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};

    {
        VkWriteDescriptorSet w[4]{};
        w[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_dof.cocSets[s_vk.curFrame], 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &uboInfo, nullptr};
        w[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_dof.cocSets[s_vk.curFrame], 1, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &colorImg, nullptr, nullptr};
        w[2] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_dof.cocSets[s_vk.curFrame], 2, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &depthImg, nullptr, nullptr};
        w[3] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_dof.cocSets[s_vk.curFrame], 3, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &dummyFocusImg, nullptr, nullptr};
        vkUpdateDescriptorSets(s_vk.device, 4, w, 0, nullptr);
        dofRenderQuad(s_dof.halfCocImg, s_dof.halfCocView, s_dof.halfCocLayout, s_dof.halfW, s_dof.halfH,
                      s_dof.cocPipeline, s_dof.cocPipeLayout, s_dof.cocSets[s_vk.curFrame]);
    }
    {
        VkWriteDescriptorSet w[2]{};
        w[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_dof.gatherSets[s_vk.curFrame], 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &uboInfo, nullptr};
        w[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_dof.gatherSets[s_vk.curFrame], 1, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &halfCocImg, nullptr, nullptr};
        vkUpdateDescriptorSets(s_vk.device, 2, w, 0, nullptr);
        dofRenderQuad(s_dof.halfGatherImg, s_dof.halfGatherView, s_dof.halfGatherLayout, s_dof.halfW, s_dof.halfH,
                      s_dof.gatherPipeline, s_dof.singleTexPipeLayout, s_dof.gatherSets[s_vk.curFrame]);
    }
    {
        VkWriteDescriptorSet w[2]{};
        w[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_dof.smoothSets[s_vk.curFrame], 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &uboInfo, nullptr};
        w[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_dof.smoothSets[s_vk.curFrame], 1, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &halfGatherImg, nullptr, nullptr};
        vkUpdateDescriptorSets(s_vk.device, 2, w, 0, nullptr);
        dofRenderQuad(s_dof.halfSmoothImg, s_dof.halfSmoothView, s_dof.halfSmoothLayout, s_dof.halfW, s_dof.halfH,
                      s_dof.smoothPipeline, s_dof.singleTexPipeLayout, s_dof.smoothSets[s_vk.curFrame]);
    }

    enhColorToAttachment(srcImage, srcLayout);
    enhAttachmentBarrier();
    {
        VkWriteDescriptorSet w[5]{};
        w[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_dof.compSets[s_vk.curFrame], 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &uboInfo, nullptr};
        w[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_dof.compSets[s_vk.curFrame], 1, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &colorImg, nullptr, nullptr};
        w[2] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_dof.compSets[s_vk.curFrame], 2, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &depthImg, nullptr, nullptr};
        w[3] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_dof.compSets[s_vk.curFrame], 3, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &dummyFocusImg, nullptr, nullptr};
        w[4] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_dof.compSets[s_vk.curFrame], 4, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &halfSmoothImg, nullptr, nullptr};
        vkUpdateDescriptorSets(s_vk.device, 5, w, 0, nullptr);

        dofRenderQuad(s_vk.colorImage, s_vk.colorView, s_vk.colorLayout, s_vk.targetW, s_vk.targetH,
                      s_dof.compPipeline, s_dof.compPipeLayout, s_dof.compSets[s_vk.curFrame],
                      useMsaa, s_vk.resolveView, true);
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
    if (zlog) // DOF_ZLOG
    {
        const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
        static uint32_t s_calls = 0u;
        static double s_sumUs = 0.0, s_maxUs = 0.0;
        static uint32_t s_creates = 0u;
        ++s_calls;
        s_sumUs += us;
        if (us > s_maxUs) s_maxUs = us;
        s_creates += (s_dofVkCreateCount - createsBefore);
        if ((s_calls % 60u) == 0u)
        {
            ps2xSafeLog("[dofperf-vk] calls=%u meanUs=%.1f maxUs=%.1f creates=%u waits=0\n",
                        s_calls, s_sumUs / 60.0, s_maxUs, s_creates);
            s_sumUs = 0.0;
            s_maxUs = 0.0;
            s_creates = 0u;
        }
    }
    return true;
}

void dofDraw(const RdEnhanceFrame &frame, bool useMsaa, bool debugFocus)
{
    const RdEnhanceSettings settings = ps2xEnhanceSettings();
    const bool active = debugFocus || settings.dof.on;
    if (!active)
        return;

    const std::string stage = ps2xEnhanceStageName();
    if (stage.empty())
        return;

    double m[4][4], inv[4][4];
    if (!enhBuildMatrices(frame, m, inv) || !(s_vk.enh3dViewport.width >= 1.0f) || !(s_vk.enh3dViewport.height >= 1.0f))
        return;
    if (!dofEnsureResources(useMsaa))
        return;

    perfHudWriteTimestamp(VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, kPerfTsDof0);

    bool resetFocus = false;
    if (s_dof.focusStage != stage)
    {
        s_dof.focusStage = stage;
        s_dof.hasPrevTime = false;
        resetFocus = true;
    }
    const auto now = std::chrono::steady_clock::now();
    float dt = 0.016f;
    if (s_dof.hasPrevTime)
        dt = std::clamp(std::chrono::duration<float>(now - s_dof.prevTime).count(), 0.0f, 0.25f);
    s_dof.prevTime = now;
    s_dof.hasPrevTime = true;

    DofUniforms u{};
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r)
            u.worldFromNdc[c * 4 + r] = static_cast<float>(inv[r][c]);
    if (frame.cameraValid)
    {
        for (int i = 0; i < 4; ++i)
            u.camRowW[i] = frame.camera[i * 4 + 3];
    }
    else
    {
        u.camRowW[3] = 1.0f;
    }
    u.viewport[0] = s_vk.enh3dViewport.x;
    u.viewport[1] = s_vk.enh3dViewport.y;
    u.viewport[2] = s_vk.enh3dViewport.width;
    u.viewport[3] = s_vk.enh3dViewport.height;
    u.target[0] = static_cast<float>(s_vk.targetW);
    u.target[1] = static_cast<float>(s_vk.targetH);
    u.target[2] = 1.0f / u.target[0];
    u.target[3] = 1.0f / u.target[1];
    u.halfTarget[0] = static_cast<float>(s_dof.halfW);
    u.halfTarget[1] = static_cast<float>(s_dof.halfH);
    u.halfTarget[2] = 1.0f / u.halfTarget[0];
    u.halfTarget[3] = 1.0f / u.halfTarget[1];

    u.params[0] = settings.dof.strength;
    u.params[1] = settings.dof.focus;
    u.params[2] = settings.dof.range;
    u.params[3] = settings.dof.blur;

    int effMode = std::clamp(settings.dof.mode, 0, 2);
    float targetFocus = settings.dof.focus;
    if (effMode == 0)
    {
        RdGrassPusher pushers[64];
        const size_t np = ps2xSceneryGrassPushers(pushers, 64);
        bool foundPl = false;
        for (size_t i = 0; i < np; ++i)
        {
            if (pushers[i].isPlayer)
            {
                const float d = u.camRowW[0] * pushers[i].x + u.camRowW[1] * pushers[i].y +
                                u.camRowW[2] * pushers[i].z + u.camRowW[3];
                if (d > 0.0f && d < 50000.0f)
                {
                    targetFocus = d;
                    foundPl = true;
                    break;
                }
            }
        }
        if (!foundPl)
            effMode = 1;
    }
    u.focusParam[0] = static_cast<float>(effMode);
    u.focusParam[1] = targetFocus;
    u.focusParam[2] = dt;
    u.focusParam[3] = resetFocus ? 1.0f : 0.0f;
    u.extra[0] = settings.dof.highlights;
    u.extra[1] = debugFocus ? 1.0f : 0.0f;
    u.extra[3] = (dofDebugMode() == 1) ? 1.0f : 0.0f; // FIX-T194 // DOF_ZLOG

    if (s_dof.ubos[s_vk.curFrame].mapped)
        std::memcpy(s_dof.ubos[s_vk.curFrame].mapped, &u, sizeof(u));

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

    const VkPipelineStageFlags2 depthStages = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                                              VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    imageBarrier(s_vk.cmd, s_vk.depthImage, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                 depthStages, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                 s_vk.depthLayout, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
    s_vk.depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;

    const uint32_t fRead = 1u - s_dof.focusWriteIdx;
    const uint32_t fWrite = s_dof.focusWriteIdx;
    if (!s_dof.focusInit[fRead])
    {
        imageBarrier(s_vk.cmd, s_dof.focusImg[fRead], VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        s_dof.focusInit[fRead] = true;
    }

    const VkSampler nearest = getOrCreateSampler(SamplerKey{rdgfx::TextureFilter::Nearest, rdgfx::TextureFilter::Nearest,
                                                            rdgfx::TextureWrap::Clamp, rdgfx::TextureWrap::Clamp});
    const VkSampler linear = getOrCreateSampler(SamplerKey{rdgfx::TextureFilter::Linear, rdgfx::TextureFilter::Linear,
                                                           rdgfx::TextureWrap::Clamp, rdgfx::TextureWrap::Clamp});
    const VkDescriptorBufferInfo uboInfo{s_dof.ubos[s_vk.curFrame].buffer, 0, sizeof(DofUniforms)};
    const VkDescriptorImageInfo colorImg{nearest, s_enh.copyView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo depthImg{nearest, s_vk.depthView, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo prevFocusImg{nearest, s_dof.focusView[fRead], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo curFocusImg{nearest, s_dof.focusView[fWrite], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo halfCocImg{linear, s_dof.halfCocView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo halfGatherImg{linear, s_dof.halfGatherView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo halfSmoothImg{linear, s_dof.halfSmoothView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};

    // 1. Focus pass (1x1 ping-pong)
    {
        VkWriteDescriptorSet w[3]{};
        w[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_dof.focusSets[s_vk.curFrame], 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &uboInfo, nullptr};
        w[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_dof.focusSets[s_vk.curFrame], 1, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &depthImg, nullptr, nullptr};
        w[2] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_dof.focusSets[s_vk.curFrame], 2, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &prevFocusImg, nullptr, nullptr};
        vkUpdateDescriptorSets(s_vk.device, 3, w, 0, nullptr);
        VkImageLayout fLayout = s_dof.focusInit[fWrite] ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED;
        dofRenderQuad(s_dof.focusImg[fWrite], s_dof.focusView[fWrite], fLayout, 1u, 1u,
                      s_dof.focusPipeline, s_dof.focusPipeLayout, s_dof.focusSets[s_vk.curFrame]);
        s_dof.focusInit[fWrite] = true;
    }

    if (!debugFocus)
    {
        // 2. Half-res CoC + color
        {
            VkWriteDescriptorSet w[4]{};
            w[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_dof.cocSets[s_vk.curFrame], 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &uboInfo, nullptr};
            w[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_dof.cocSets[s_vk.curFrame], 1, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &colorImg, nullptr, nullptr};
            w[2] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_dof.cocSets[s_vk.curFrame], 2, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &depthImg, nullptr, nullptr};
            w[3] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_dof.cocSets[s_vk.curFrame], 3, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &curFocusImg, nullptr, nullptr};
            vkUpdateDescriptorSets(s_vk.device, 4, w, 0, nullptr);
            dofRenderQuad(s_dof.halfCocImg, s_dof.halfCocView, s_dof.halfCocLayout, s_dof.halfW, s_dof.halfH,
                          s_dof.cocPipeline, s_dof.cocPipeLayout, s_dof.cocSets[s_vk.curFrame]);
        }
        // 3. Golden-angle disc gather
        {
            VkWriteDescriptorSet w[2]{};
            w[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_dof.gatherSets[s_vk.curFrame], 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &uboInfo, nullptr};
            w[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_dof.gatherSets[s_vk.curFrame], 1, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &halfCocImg, nullptr, nullptr};
            vkUpdateDescriptorSets(s_vk.device, 2, w, 0, nullptr);
            dofRenderQuad(s_dof.halfGatherImg, s_dof.halfGatherView, s_dof.halfGatherLayout, s_dof.halfW, s_dof.halfH,
                          s_dof.gatherPipeline, s_dof.singleTexPipeLayout, s_dof.gatherSets[s_vk.curFrame]);
        }
        // 4. Smoothing pass
        {
            VkWriteDescriptorSet w[2]{};
            w[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_dof.smoothSets[s_vk.curFrame], 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &uboInfo, nullptr};
            w[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_dof.smoothSets[s_vk.curFrame], 1, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &halfGatherImg, nullptr, nullptr};
            vkUpdateDescriptorSets(s_vk.device, 2, w, 0, nullptr);
            dofRenderQuad(s_dof.halfSmoothImg, s_dof.halfSmoothView, s_dof.halfSmoothLayout, s_dof.halfW, s_dof.halfH,
                          s_dof.smoothPipeline, s_dof.singleTexPipeLayout, s_dof.smoothSets[s_vk.curFrame]);
        }
    }
    else if (s_dof.halfSmoothLayout == VK_IMAGE_LAYOUT_UNDEFINED)
    {
        imageBarrier(s_vk.cmd, s_dof.halfSmoothImg, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                     VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        s_dof.halfSmoothLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }

    // 5. Full-res composite onto s_vk.colorView (resolving MSAA to s_vk.resolveView if needed)
    enhColorToAttachment(srcImage, srcLayout);
    enhAttachmentBarrier();
    {
        VkWriteDescriptorSet w[5]{};
        w[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_dof.compSets[s_vk.curFrame], 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &uboInfo, nullptr};
        w[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_dof.compSets[s_vk.curFrame], 1, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &colorImg, nullptr, nullptr};
        w[2] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_dof.compSets[s_vk.curFrame], 2, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &depthImg, nullptr, nullptr};
        w[3] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_dof.compSets[s_vk.curFrame], 3, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &curFocusImg, nullptr, nullptr};
        w[4] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_dof.compSets[s_vk.curFrame], 4, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &halfSmoothImg, nullptr, nullptr};
        vkUpdateDescriptorSets(s_vk.device, 5, w, 0, nullptr);

        dofRenderQuad(s_vk.colorImage, s_vk.colorView, s_vk.colorLayout, s_vk.targetW, s_vk.targetH,
                      s_dof.compPipeline, s_dof.compPipeLayout, s_dof.compSets[s_vk.curFrame],
                      useMsaa, s_vk.resolveView, true);
        if (useMsaa)
            s_vk.resolveLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }

    imageBarrier(s_vk.cmd, s_vk.depthImage, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                 depthStages,
                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 s_vk.depthLayout, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    s_vk.depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    s_dof.focusWriteIdx = 1u - s_dof.focusWriteIdx;
    perfHudWriteTimestamp(VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, kPerfTsDof1);
    enhAttachmentBarrier();
    invalidateCommandBufferState();
}

} // namespace // FEAT-DOF1
