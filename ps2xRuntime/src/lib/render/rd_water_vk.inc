// FEAT-WATER1 FEAT-WATER1b FEAT-WATER2: debug view 10 + our own water surface pass (included by rd_gfx_vk.cpp after rd_dof_vk.inc)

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
    float waterParam3[4]; // x = caustics, y = reflect // FEAT-WATER4
};
static_assert(sizeof(WaterSurfUniforms) == (2 * 16 + 13 * 4) * sizeof(float), "WaterSurfUniforms std140 layout");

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
    float baseWaterY = -166.0f;
    float seabedMinX = -5000.0f;
    float seabedMinZ = -5000.0f;
    float seabedSpanX = 10000.0f;
    float seabedSpanZ = 10000.0f;
    bool hasWaterBounds = false;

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

    bool surfMsaa = false;
    bool surfReady = false;
    std::chrono::steady_clock::time_point startTp{};
    bool hasStartTp = false;
};

RdWaterVkState s_water;

struct WaterPendingMapBuild // FEAT-WATER3f: file-scope statics so RdWaterVkState remains assignable
{
    uint64_t gen = 0;
    float minX = 0.0f, minZ = 0.0f, spanX = 1.0f, spanZ = 1.0f;
    std::vector<float> sb;
    std::vector<float> dist;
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
    s_water.vertexCount = 0;
    s_water.foamVertexCount = 0;
}

void waterBuildSeabedCpu(const RdScenery &scn, float baseY, float minX, float minZ, float maxX, float maxZ,
                         std::vector<float> &sb) // FEAT-WATER2 FEAT-WATER3e
{
    constexpr uint32_t N = RdWaterVkState::kSeabedSize;
    const float spanX = std::max(maxX - minX, 1.0f);
    const float spanZ = std::max(maxZ - minZ, 1.0f);
    const float invSpanX = static_cast<float>(N) / spanX;
    const float invSpanZ = static_cast<float>(N) / spanZ;
    const float yLimit = baseY + 1.0f;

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
            if (std::min({y0, y1, y2}) > yLimit) continue;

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
                        const float y = w0 * y0 + w1 * y1 + w2 * y2;
                        if (y <= yLimit)
                        {
                            float &cell = sb[static_cast<size_t>(iz) * N + static_cast<size_t>(ix)];
                            if (y > cell) cell = y;
                        }
                    }
                }
            }
        }
    }

    // BFS gap-fill from valid neighbours so seabed holes never show
    std::vector<uint8_t> isHole(static_cast<size_t>(N) * N, 0u);
    std::vector<uint32_t> queue;
    queue.reserve(static_cast<size_t>(N) * N / 4u);
    for (size_t i = 0; i < sb.size(); ++i)
    {
        if (sb[i] > -1e20f)
            queue.push_back(static_cast<uint32_t>(i));
        else
            isHole[i] = 1u;
    }

    if (queue.empty())
    {
        std::fill(sb.begin(), sb.end(), baseY - 50.0f);
    }
    else
    {
        std::vector<uint8_t> inQueue(sb.size(), 0u);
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
                        const float av = sb[static_cast<size_t>(az) * N + static_cast<size_t>(ax)];
                        if (av > -1e20f) { sum += av; ++cnt; }
                    }
                }
                sb[ni] = (cnt > 0) ? (sum / static_cast<float>(cnt)) : sb[cur];
                queue.push_back(ni);
            }
        }
        // Lightly smooth filled hole cells
        std::vector<float> tmp = sb;
        for (int pass = 0; pass < 2; ++pass)
        {
            for (uint32_t z = 1u; z + 1u < N; ++z)
            {
                for (uint32_t x = 1u; x + 1u < N; ++x)
                {
                    const size_t idx = static_cast<size_t>(z) * N + x;
                    if (!isHole[idx]) continue;
                    tmp[idx] = (sb[idx - 1u] + sb[idx + 1u] + sb[idx - N] + sb[idx + N] + sb[idx] * 2.0f) / 6.0f;
                }
            }
            sb.swap(tmp);
        }
    }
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

void waterEnsureGeometry()
{
    uint64_t scnGen = 0;
    const std::shared_ptr<const RdScenery> scn = ps2xSceneryCurrent(scnGen);
    if (!scn || scn->water.empty())
    {
        if (s_water.vertexBuffer.buffer != VK_NULL_HANDLE || s_water.seabedImg != VK_NULL_HANDLE)
        {
            waterRetireGeometry();
            s_water.uploadedLayoutHash = 0;
            s_water.hasWaterBounds = false;
        }
        return;
    }
    if (scn->layoutHash == s_water.uploadedLayoutHash && s_water.uploadedLayoutHash != 0)
        return;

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
        s_water.baseWaterY = static_cast<float>(seaYCount > 0u ? (seaYSum / static_cast<double>(seaYCount)) : (allYSum / static_cast<double>(allYCount)));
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
        s_waterBuildThread = std::thread([scn, baseY, minX, minZ, maxX, maxZ, foamMinX, foamMinZ, foamMaxX, foamMaxZ, hasFoamBounds, gen]() {
            const auto t0 = std::chrono::steady_clock::now();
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
                    const float d[3] = {
                        pc.positions[idx[0] * 3u + 1u] - baseY,
                        pc.positions[idx[1] * 3u + 1u] - baseY,
                        pc.positions[idx[2] * 3u + 1u] - baseY};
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

            std::vector<float> sb, dist;
            waterBuildSeabedCpu(*scn, baseY, mapMinX, mapMinZ, mapMaxX, mapMaxZ, sb);
            if (s_waterBuildGen.load() != gen)
                return;
            waterBuildShoreDistCpu(segs, mapMinX, mapMinZ, mapMaxX, mapMaxZ, dist);
            if (s_waterBuildGen.load() != gen)
                return;

            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            ps2xSafeLog("[water] map bounds=(%.1f,%.1f)-(%.1f,%.1f) texel=(%.2f,%.2f) build=%.1fms\n",
                        mapMinX, mapMinZ, mapMaxX, mapMaxZ,
                        mapSpanX / static_cast<float>(RdWaterVkState::kSeabedSize),
                        mapSpanZ / static_cast<float>(RdWaterVkState::kSeabedSize), ms);

            std::lock_guard<std::mutex> lk(s_waterBuildMtx);
            if (s_waterBuildGen.load() == gen)
            {
                s_waterCompletedBuild.gen = gen;
                s_waterCompletedBuild.minX = mapMinX;
                s_waterCompletedBuild.minZ = mapMinZ;
                s_waterCompletedBuild.spanX = mapSpanX;
                s_waterCompletedBuild.spanZ = mapSpanZ;
                s_waterCompletedBuild.sb = std::move(sb);
                s_waterCompletedBuild.dist = std::move(dist);
                s_waterCompletedBuild.ready = true;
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
    s_water.sceneDepthLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    s_water.foamMaskLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    s_water.surfReady = false;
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

    if (!createImageAndView(s_vk.targetW, s_vk.targetH, VK_FORMAT_R32_SFLOAT, VK_SAMPLE_COUNT_1_BIT,
                            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                            VK_IMAGE_ASPECT_COLOR_BIT, s_water.sceneDepthImg, s_water.sceneDepthMem, s_water.sceneDepthView) ||
        !createImageAndView(s_vk.targetW, s_vk.targetH, VK_FORMAT_R8_UNORM, VK_SAMPLE_COUNT_1_BIT,
                            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                            VK_IMAGE_ASPECT_COLOR_BIT, s_water.foamMaskImg, s_water.foamMaskMem, s_water.foamMaskView))
        return false;

    const VkDescriptorSetLayoutBinding dcopyB[1] = {
        {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
    const VkDescriptorSetLayoutBinding foamB[2] = {
        {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
    const VkDescriptorSetLayoutBinding surfB[8] = {
        {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {4, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {5, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {6, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {7, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};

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
        !makeLayout(surfB, 8u, s_water.surfSetLayout, s_water.surfPipeLayout))
        return false;

    const VkDescriptorPoolSize poolSizes[2] = {
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 2u * s_vk.framesInFlight},
        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 9u * s_vk.framesInFlight}};
    VkDescriptorPoolCreateInfo dpci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dpci.maxSets = 3u * s_vk.framesInFlight;
    dpci.poolSizeCount = 2;
    dpci.pPoolSizes = poolSizes;
    if (vkCreateDescriptorPool(s_vk.device, &dpci, nullptr, &s_water.surfDescPool) != VK_SUCCESS)
        return false;

    const std::filesystem::path shaderDir = getExeDir() / "shaders";
    const VkShaderModule fullVert = createShaderModuleFromFile(shaderDir / "fx_full.vert.spv");
    const VkShaderModule waterVert = createShaderModuleFromFile(shaderDir / "water.vert.spv");
    const VkShaderModule dcopyFrag = createShaderModuleFromFile(shaderDir / (useMsaa ? "water_depth_copy_ms.frag.spv" : "water_depth_copy.frag.spv"));
    const VkShaderModule foamFrag = createShaderModuleFromFile(shaderDir / "water_foam.frag.spv");
    const VkShaderModule surfFrag = createShaderModuleFromFile(shaderDir / "water_surf.frag.spv");

    auto buildPipe = [&](VkShaderModule v, VkShaderModule f, VkPipelineLayout pl,
                         VkFormat cFmt, VkFormat dFmt, VkSampleCountFlagBits samples,
                         bool hasVertPos, bool depthTest, VkPipeline &outPipe) {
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
        ds.depthTestEnable = depthTest ? VK_TRUE : VK_FALSE;
        ds.depthWriteEnable = depthTest ? VK_TRUE : VK_FALSE;
        ds.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
        VkPipelineColorBlendAttachmentState cbAtt{};
        cbAtt.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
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

    bool ok = (fullVert != VK_NULL_HANDLE && waterVert != VK_NULL_HANDLE &&
               dcopyFrag != VK_NULL_HANDLE && foamFrag != VK_NULL_HANDLE && surfFrag != VK_NULL_HANDLE);
    if (ok)
    {
        const VkSampleCountFlagBits msaaCount = useMsaa ? s_vk.msaaSamples : VK_SAMPLE_COUNT_1_BIT;
        ok = buildPipe(fullVert, dcopyFrag, s_water.dcopyPipeLayout, VK_FORMAT_R32_SFLOAT, VK_FORMAT_UNDEFINED, VK_SAMPLE_COUNT_1_BIT, false, false, s_water.dcopyPipeline) &&
             buildPipe(waterVert, foamFrag, s_water.foamPipeLayout, VK_FORMAT_R8_UNORM, VK_FORMAT_UNDEFINED, VK_SAMPLE_COUNT_1_BIT, true, false, s_water.foamPipeline) &&
             buildPipe(fullVert, surfFrag, s_water.surfPipeLayout, VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_D32_SFLOAT, msaaCount, false, true, s_water.surfPipeline);
    }
    if (fullVert != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, fullVert, nullptr);
    if (waterVert != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, waterVert, nullptr);
    if (dcopyFrag != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, dcopyFrag, nullptr);
    if (foamFrag != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, foamFrag, nullptr);
    if (surfFrag != VK_NULL_HANDLE) vkDestroyShaderModule(s_vk.device, surfFrag, nullptr);
    if (!ok)
        return false;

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
            !allocSet(s_water.dcopySetLayout, s_water.dcopySets[f]) ||
            !allocSet(s_water.foamSetLayout, s_water.foamSets[f]) ||
            !allocSet(s_water.surfSetLayout, s_water.surfSets[f]))
            return false;
    }
    s_water.surfReady = true;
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
        }
    }
    if (!s_water.hasWaterBounds || s_water.seabedView == VK_NULL_HANDLE || s_water.shoreView == VK_NULL_HANDLE)
        return;

    double m[4][4], inv[4][4];
    if (!enhBuildMatrices(frame, m, inv) || !(std::fabs(inv[3][2]) > 0.0) ||
        !(s_vk.enh3dViewport.width >= 1.0f) || !(s_vk.enh3dViewport.height >= 1.0f))
        return;
    if (!waterEnsureSurfacePass(useMsaa) || !waterEnsureDebugPipeline(useMsaa) ||
        !waterEnsureSparkleTex() || !waterEnsureWaveTex())
        return;

    perfHudWriteTimestamp(VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, kPerfTsWater0); // FEAT-WATER2b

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

    const VkSampler nearest = getOrCreateSampler(SamplerKey{rdgfx::TextureFilter::Nearest, rdgfx::TextureFilter::Nearest,
                                                            rdgfx::TextureWrap::Clamp, rdgfx::TextureWrap::Clamp});
    const VkSampler linear = getOrCreateSampler(SamplerKey{rdgfx::TextureFilter::Linear, rdgfx::TextureFilter::Linear,
                                                           rdgfx::TextureWrap::Clamp, rdgfx::TextureWrap::Clamp});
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
    su.waterExtra[3] = settings.water.foamwidth; // FEAT-WATER3c
    su.waterParam2[0] = settings.water.foamamount; // FEAT-WATER3
    su.waterParam2[1] = settings.water.runup;
    su.waterParam2[2] = settings.water.rhythm;
    su.waterParam2[3] = settings.water.wet;
    su.waterParam3[0] = settings.water.caustics; // FEAT-WATER4
    su.waterParam3[1] = settings.water.reflect;
    if (s_water.surfUbos[s_vk.curFrame].mapped)
        std::memcpy(s_water.surfUbos[s_vk.curFrame].mapped, &su, sizeof(su));

    if (s_water.anisoRepeatSampler == VK_NULL_HANDLE) // FEAT-WATER4b
    {
        VkPhysicalDeviceFeatures feats{};
        VkPhysicalDeviceProperties props{};
        if (s_vk.physicalDevice != VK_NULL_HANDLE)
        {
            vkGetPhysicalDeviceFeatures(s_vk.physicalDevice, &feats);
            vkGetPhysicalDeviceProperties(s_vk.physicalDevice, &props);
        }
        VkSamplerCreateInfo sci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        sci.magFilter = VK_FILTER_LINEAR;
        sci.minFilter = VK_FILTER_LINEAR;
        sci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        sci.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        sci.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        sci.maxLod = 16.0f;
        if (feats.samplerAnisotropy == VK_TRUE && props.limits.maxSamplerAnisotropy > 1.0f)
        {
            sci.anisotropyEnable = VK_TRUE;
            sci.maxAnisotropy = std::min(8.0f, props.limits.maxSamplerAnisotropy);
        }
        vkCreateSampler(s_vk.device, &sci, nullptr, &s_water.anisoRepeatSampler);
    }
    const VkSampler sparkleSampler = (s_water.anisoRepeatSampler != VK_NULL_HANDLE)
                                         ? s_water.anisoRepeatSampler
                                         : getOrCreateSampler(SamplerKey{rdgfx::TextureFilter::MipLinear, rdgfx::TextureFilter::Linear,
                                                                         rdgfx::TextureWrap::Repeat, rdgfx::TextureWrap::Repeat}); // FEAT-WATER2b FEAT-WATER4b
    const VkDescriptorBufferInfo surfUboInfo{s_water.surfUbos[s_vk.curFrame].buffer, 0, sizeof(WaterSurfUniforms)};
    const VkDescriptorImageInfo scColImg{linear, s_enh.copyView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo scDepImg{nearest, s_water.sceneDepthView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo sbImg{nearest, s_water.seabedView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo fmImg{nearest, s_water.foamMaskView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo spImg{sparkleSampler, s_water.sparkleView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo wvImg{sparkleSampler, s_water.waveView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-WATER2c
    const VkDescriptorImageInfo shImg{nearest, s_water.shoreView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}; // FEAT-WATER3 FEAT-WATER3e
    VkWriteDescriptorSet sw[8]{};
    sw[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.surfSets[s_vk.curFrame], 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &surfUboInfo, nullptr};
    sw[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.surfSets[s_vk.curFrame], 1, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &scColImg, nullptr, nullptr};
    sw[2] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.surfSets[s_vk.curFrame], 2, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &scDepImg, nullptr, nullptr};
    sw[3] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.surfSets[s_vk.curFrame], 3, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &sbImg, nullptr, nullptr};
    sw[4] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.surfSets[s_vk.curFrame], 4, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &fmImg, nullptr, nullptr};
    sw[5] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.surfSets[s_vk.curFrame], 5, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &spImg, nullptr, nullptr};
    sw[6] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.surfSets[s_vk.curFrame], 6, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &wvImg, nullptr, nullptr};
    sw[7] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, s_water.surfSets[s_vk.curFrame], 7, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &shImg, nullptr, nullptr};
    vkUpdateDescriptorSets(s_vk.device, 8, sw, 0, nullptr);

    enhColorToAttachment(srcImage, srcLayout);
    enhAttachmentBarrier();
    imageBarrier(s_vk.cmd, s_vk.depthImage, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                 depthStages,
                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 s_vk.depthLayout, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    s_vk.depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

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
    VkRenderingAttachmentInfo depthAtt{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    depthAtt.imageView = s_vk.depthView;
    depthAtt.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    depthAtt.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    depthAtt.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea = {{0, 0}, {s_vk.targetW, s_vk.targetH}};
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &colorAtt;
    ri.pDepthAttachment = &depthAtt;

    vkCmdBeginRendering(s_vk.cmd, &ri);
    vkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_water.surfPipeline);
    vkCmdBindDescriptorSets(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_water.surfPipeLayout, 0, 1,
                            &s_water.surfSets[s_vk.curFrame], 0, nullptr);
    enhSetFullViewport();
    vkCmdDraw(s_vk.cmd, 3u, 1u, 0u, 0u);
    vkCmdEndRendering(s_vk.cmd);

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
