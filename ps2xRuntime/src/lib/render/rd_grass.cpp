// FEAT-GRASS FEAT-GRASS2
#include "rd_grass.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex> // FEAT-AREA
#include <unordered_map> // FEAT-AREA
#include <unordered_set> // FEAT-AIDS

extern void ps2xSafeLog(const char *fmt, ...);

namespace
{
inline uint32_t xorshift32(uint32_t &s)
{
    if (s == 0u)
        s = 0x6D2B79F5u;
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
}

inline float rand01(uint32_t &s)
{
    return static_cast<float>(xorshift32(s) & 0x00FFFFFFu) / 16777216.0f;
}

inline uint32_t hashCoords(int32_t x, int32_t y, int32_t z, uint32_t salt)
{
    uint32_t h = static_cast<uint32_t>(x) * 374761393u +
                 static_cast<uint32_t>(y) * 668265263u +
                 static_cast<uint32_t>(z) * 2147483647u +
                 salt * 1597334677u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

inline float smoothstep01(float e0, float e1, float x)
{
    const float span = e1 - e0;
    if (span <= 1e-6f)
        return (x >= e1) ? 1.0f : 0.0f;
    const float t = std::clamp((x - e0) / span, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

inline uint64_t packCell10(float x, float y, float z) // FEAT-AIDS FEAT-GRASSSOFT: 3-unit 3D cell key
{
    const uint64_t ix = static_cast<uint64_t>(static_cast<int64_t>(std::floor(x / 3.0f)) + 1048576LL) & 0x1FFFFFULL;
    const uint64_t iy = static_cast<uint64_t>(static_cast<int64_t>(std::floor(y / 3.0f)) + 1048576LL) & 0x1FFFFFULL;
    const uint64_t iz = static_cast<uint64_t>(static_cast<int64_t>(std::floor(z / 3.0f)) + 1048576LL) & 0x1FFFFFULL;
    return (ix << 42) | (iy << 21) | iz;
}

void computeBatchSphere(const std::vector<RdGrassBlade> &blades, RdGrassBatch &batch, float padHeight)
{
    float minB[3] = {1e30f, 1e30f, 1e30f};
    float maxB[3] = {-1e30f, -1e30f, -1e30f};
    for (uint32_t k = 0; k < batch.bladeCount; ++k)
    {
        const float *bp = blades[batch.firstBlade + k].posH;
        for (int c = 0; c < 3; ++c)
        {
            if (bp[c] < minB[c]) minB[c] = bp[c];
            if (bp[c] > maxB[c]) maxB[c] = bp[c];
        }
    }
    batch.center[0] = 0.5f * (minB[0] + maxB[0]);
    batch.center[1] = 0.5f * (minB[1] + maxB[1]);
    batch.center[2] = 0.5f * (minB[2] + maxB[2]);
    const float ex = 0.5f * (maxB[0] - minB[0]);
    const float ey = 0.5f * (maxB[1] - minB[1]);
    const float ez = 0.5f * (maxB[2] - minB[2]);
    batch.radius = std::sqrt(ex * ex + ey * ey + ez * ez) + padHeight;
}

struct PieceMotionMem // FEAT-GROUNDPIC2
{
    float verts[9]{};
    bool moving = false;
};

static uint64_t hashMix64(uint64_t h, uint64_t v) // FEAT-GROUNDPIC2
{
    h ^= v;
    h *= 0xbf58476d1ce4e5b9ULL;
    h ^= h >> 30;
    h *= 0x94d049bb133111ebULL;
    return h ^ (h >> 31);
}

static uint64_t computePieceKey(const RdSceneryPiece &pc) // FEAT-GROUNDPIC2
{
    uint64_t h = hashMix64(0x9e3779b97f4a7c15ULL, pc.record);
    h = hashMix64(h, pc.positions.size());
    return hashMix64(h, pc.indices.size());
}

static void extractThreeVerts(const RdSceneryPiece &pc, float (&out)[9]) // FEAT-GROUNDPIC2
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

static void sampleSceneryTexture(const RdSceneryTexture &tex, float u, float v, float outRgb[3]) // FEAT-GRASSTEX
{
    if (tex.width == 0u || tex.height == 0u || tex.rgb.size() < static_cast<size_t>(tex.width) * tex.height * 3u)
    {
        outRgb[0] = outRgb[1] = outRgb[2] = 1.0f;
        return;
    }
    u -= std::floor(u);
    v -= std::floor(v);
    const float fx = u * static_cast<float>(tex.width) - 0.5f;
    const float fy = v * static_cast<float>(tex.height) - 0.5f;
    const int x0 = static_cast<int>(std::floor(fx));
    const int y0 = static_cast<int>(std::floor(fy));
    const float tx = fx - static_cast<float>(x0);
    const float ty = fy - static_cast<float>(y0);
    const int w = static_cast<int>(tex.width);
    const int h = static_cast<int>(tex.height);
    auto wrap = [](int a, int m) -> uint32_t {
        int r = a % m;
        return static_cast<uint32_t>(r < 0 ? (r + m) : r);
    };
    const uint32_t wx0 = wrap(x0, w), wx1 = wrap(x0 + 1, w);
    const uint32_t wy0 = wrap(y0, h), wy1 = wrap(y0 + 1, h);
    const size_t i00 = (static_cast<size_t>(wy0) * tex.width + wx0) * 3u;
    const size_t i10 = (static_cast<size_t>(wy0) * tex.width + wx1) * 3u;
    const size_t i01 = (static_cast<size_t>(wy1) * tex.width + wx0) * 3u;
    const size_t i11 = (static_cast<size_t>(wy1) * tex.width + wx1) * 3u;
    const float inv255 = 1.0f / 255.0f;
    for (int c = 0; c < 3; ++c)
    {
        const float c00 = static_cast<float>(tex.rgb[i00 + c]) * inv255;
        const float c10 = static_cast<float>(tex.rgb[i10 + c]) * inv255;
        const float c01 = static_cast<float>(tex.rgb[i01 + c]) * inv255;
        const float c11 = static_cast<float>(tex.rgb[i11 + c]) * inv255;
        const float cx0 = c00 + (c10 - c00) * tx;
        const float cx1 = c01 + (c11 - c01) * tx;
        outRgb[c] = cx0 + (cx1 - cx0) * ty;
    }
}

std::mutex g_areaBladesMutex; // FEAT-AREA
std::unordered_map<uint32_t, uint32_t> g_areaBladesMap; // FEAT-AREA
} // namespace

void ps2xGrassBuildIfNeeded(const std::vector<RdGrassStroke> &strokes,
                            uint64_t grassGen,
                            float densityMul,
                            const std::shared_ptr<const RdScenery> &scn,
                            uint64_t scnGen,
                            const RdGrassField *&outField)
{
    static RdGrassField s_field;
    static uint64_t s_lastGrassGen = ~0ULL;
    static uint64_t s_lastStaticSig = ~0ULL; // FEAT-GROUNDPIC2
    static float s_lastDensityMul = -1.0f;
    static bool s_hasBuilt = false;

    static std::unordered_map<uint64_t, PieceMotionMem> s_pieceMem; // FEAT-GROUNDPIC2
    static uint64_t s_lastCheckedScnGen = ~0ULL;                    // FEAT-GROUNDPIC2
    static uint64_t s_curStaticSig = 0ULL;                          // FEAT-GROUNDPIC2
    static uint32_t s_curMovingCount = 0u;                          // FEAT-GROUNDPIC2
    static std::vector<uint8_t> s_pieceMoving;                      // FEAT-GROUNDPIC2

    if (s_lastCheckedScnGen != scnGen) // FEAT-GROUNDPIC2
    {
        s_lastCheckedScnGen = scnGen;
        s_pieceMoving.clear();
        s_curMovingCount = 0u;
        uint64_t sig = 0x517cc1b727220a95ULL;

        if (scn && !scn->pieces.empty())
        {
            const size_t nPieces = scn->pieces.size();
            std::vector<uint64_t> keys(nPieces);
            size_t knownCount = 0u;
            for (size_t pi = 0; pi < nPieces; ++pi)
            {
                keys[pi] = computePieceKey(scn->pieces[pi]);
                if (s_pieceMem.find(keys[pi]) != s_pieceMem.end())
                    ++knownCount;
            }
            if (!s_pieceMem.empty() && knownCount * 2u < nPieces)
                s_pieceMem.clear();

            s_pieceMoving.assign(nPieces, 0u);
            for (size_t pi = 0; pi < nPieces; ++pi)
            {
                float curVerts[9]{};
                extractThreeVerts(scn->pieces[pi], curVerts);
                auto it = s_pieceMem.find(keys[pi]);
                if (it == s_pieceMem.end())
                {
                    PieceMotionMem mem{};
                    for (int k = 0; k < 9; ++k) mem.verts[k] = curVerts[k];
                    s_pieceMem.emplace(keys[pi], mem);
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
                    {
                        s_pieceMoving[pi] = 1u;
                        ++s_curMovingCount;
                    }
                }
                if (!s_pieceMoving[pi])
                {
                    sig = hashMix64(sig, keys[pi]);
                    for (int k = 0; k < 9; ++k)
                    {
                        uint32_t bits = 0u;
                        std::memcpy(&bits, &curVerts[k], sizeof(bits));
                        sig = hashMix64(sig, bits);
                    }
                }
            }
        }
        s_curStaticSig = sig;
    }

    const float clampedDens = std::clamp(densityMul, 0.0f, 3.0f);
    if (s_hasBuilt && s_lastGrassGen == grassGen && s_lastStaticSig == s_curStaticSig && s_lastDensityMul == clampedDens) // FEAT-GROUNDPIC2
    {
        outField = &s_field;
        return;
    }

    const auto t0 = std::chrono::steady_clock::now();
    s_field.blades.clear();
    s_field.batches.clear();
    s_lastGrassGen = grassGen;
    s_lastStaticSig = s_curStaticSig; // FEAT-GROUNDPIC2
    s_lastDensityMul = clampedDens;
    s_hasBuilt = true;
    ++s_field.version;

    if (strokes.empty() || !scn || clampedDens <= 0.0f)
    {
        outField = &s_field;
        return;
    }

    constexpr float kTwoPi = 6.28318530718f;
    constexpr float kClumpCell = 25.0f;
    bool anyRemoved = false;
    bool anyNoStack = false; // FEAT-AIDS
    for (const RdGrassStroke &s0 : strokes)
    {
        if (!s0.isMod && s0.noStack)
        {
            anyNoStack = true;
            break;
        }
    }
    std::unordered_set<uint64_t> occupiedCells; // FEAT-AIDS
    bool cellsDirty = false;                    // FEAT-AIDS
    uint64_t statCand = 0, statOutside = 0, statSlope = 0, statHeight = 0, statStack = 0, statSoft = 0, statTrim = 0; // FEAT-GRASSSOFT

    for (size_t si = 0; si < strokes.size(); ++si)
    {
        const RdGrassStroke &st = strokes[si];
        const float r = std::max(st.radius, 1.0f);
        const float r2 = r * r;

        if (st.isMod) // FEAT-GRASS2: sculpt dab applied in order to earlier blades
        {
            const float strength = std::clamp(st.strength, 0.05f, 1.0f);
            const size_t numExistingBatches = s_field.batches.size();
            std::vector<RdGrassBlade> addedCopies;

            for (size_t bi = 0; bi < numExistingBatches; ++bi)
            {
                RdGrassBatch &batch = s_field.batches[bi];
                if (batch.bladeCount == 0u)
                    continue;
                const float dxB = batch.center[0] - st.pos[0];
                const float dyB = batch.center[1] - st.pos[1];
                const float dzB = batch.center[2] - st.pos[2];
                const float maxD = batch.radius + r;
                if (dxB * dxB + dyB * dyB + dzB * dzB > maxD * maxD)
                    continue;

                for (uint32_t k = 0; k < batch.bladeCount; ++k)
                {
                    const uint32_t idx = batch.firstBlade + k;
                    RdGrassBlade &b = s_field.blades[idx];
                    if (b.posH[3] <= 0.0f)
                        continue;
                    const float dx = b.posH[0] - st.pos[0];
                    const float dz = b.posH[2] - st.pos[2];
                    float ef = 0.0f; // FEAT-SHAPE
                    if (!rdBrushInside(st.shape, st.angle, st.aspect, r, dx, dz, &ef))
                        continue;

                    const float w = 1.0f - ef * ef;
                    const float sw = std::clamp(strength * w, 0.0f, 1.0f);
                    uint32_t modRng = st.seed ^ (idx * 2654435761u);

                    if (st.tool == kGrassTaller)
                    {
                        b.posH[3] = std::min(b.posH[3] * (1.0f + sw), 300.0f);
                    }
                    else if (st.tool == kGrassShorter)
                    {
                        b.posH[3] = std::max(b.posH[3] * (1.0f - sw), 2.0f);
                    }
                    else if (st.tool == kGrassRecolour)
                    {
                        b.colorBend[0] += (st.color[0] - b.colorBend[0]) * sw;
                        b.colorBend[1] += (st.color[1] - b.colorBend[1]) * sw;
                        b.colorBend[2] += (st.color[2] - b.colorBend[2]) * sw;
                    }
                    else if (st.tool == kGrassThinner || st.tool == kGrassTrim) // FEAT-GRASS2 FEAT-GRASS3
                    {
                        if (st.tool == kGrassTrim || rand01(modRng) < sw)
                        {
                            b.posH[3] = 0.0f; // mark dead; compacted at end
                            ++statTrim; // FEAT-GRASSSOFT
                            anyRemoved = true;
                            cellsDirty = true; // FEAT-AIDS
                        }
                    }
                    else if (st.tool == kGrassThicker)
                    {
                        if (s_field.blades.size() + addedCopies.size() < kRdMaxGrassBlades && rand01(modRng) < sw)
                        {
                            RdGrassBlade copy = b;
                            copy.posH[0] += (rand01(modRng) - 0.5f) * 12.0f;
                            copy.posH[2] += (rand01(modRng) - 0.5f) * 12.0f;
                            if (batch.heightRange < 1e8f && std::fabs(copy.posH[1] - batch.refY) > batch.heightRange)
                                continue;
                            copy.normYaw[3] = rand01(modRng) * kTwoPi;
                            copy.phase = rand01(modRng) * kTwoPi; // FEAT-GRASSLOOK
                            addedCopies.push_back(copy);
                        }
                    }
                }
            }

            if (!addedCopies.empty())
            {
                const uint32_t firstAdded = static_cast<uint32_t>(s_field.blades.size());
                s_field.blades.insert(s_field.blades.end(), addedCopies.begin(), addedCopies.end());
                if (anyNoStack && !cellsDirty) // FEAT-AIDS
                {
                    for (const RdGrassBlade &ab : addedCopies)
                        occupiedCells.insert(packCell10(ab.posH[0], ab.posH[1], ab.posH[2]));
                }
                RdGrassBatch extraBatch{};
                extraBatch.firstBlade = firstAdded;
                extraBatch.bladeCount = static_cast<uint32_t>(addedCopies.size());
                computeBatchSphere(s_field.blades, extraBatch, 80.0f);
                s_field.batches.push_back(extraBatch);
            }
            continue;
        }

        if (s_field.blades.size() >= kRdMaxGrassBlades)
            continue;
        if (st.noStack && cellsDirty) // FEAT-AIDS: rebuild occupied cells from alive earlier blades after trim/thin
        {
            occupiedCells.clear();
            for (const RdGrassBlade &eb : s_field.blades)
            {
                if (eb.posH[3] > 0.0f)
                    occupiedCells.insert(packCell10(eb.posH[0], eb.posH[1], eb.posH[2]));
            }
            cellsDirty = false;
        }

        const float bladesPerUnit2 = (std::clamp(st.density, 10.0f, 4000.0f) / 10000.0f) * clampedDens; // FEAT-GRASSSOFT
        const uint32_t firstBlade = static_cast<uint32_t>(s_field.blades.size());

        float snx = st.normal[0], sny = st.normal[1], snz = st.normal[2];
        const float snLen = std::sqrt(snx * snx + sny * sny + snz * snz);
        if (snLen > 1e-6f)
        {
            snx /= snLen; sny /= snLen; snz /= snLen;
        }
        else
        {
            snx = 0.0f; sny = 1.0f; snz = 0.0f;
        }

        const float soft = std::clamp(st.softEdge, 0.0f, 1.0f);
        const bool areaUseLimits = !st.isArea || st.areaLegacyRange || st.stayLevel; // FEAT-AREA2
        const bool checkSlope = areaUseLimits && (st.maxSlopeDeg < 89.9f); // FEAT-GRASS3 FEAT-AREA2
        const float cosMaxSlope = checkSlope
                                      ? std::cos(std::clamp(st.maxSlopeDeg, 0.0f, 90.0f) * (3.14159265358979323846f / 180.0f))
                                      : -1.0f;
        const bool checkHeight = areaUseLimits && (st.heightRange < 1e8f); // FEAT-GRASS3 FEAT-AREA2

        const size_t nAreaPts = st.isArea ? (st.areaPts.size() / 3u) : 0u; // FEAT-AREA
        if (st.isArea && nAreaPts < 3u)
            continue;
        float aabbMinX = st.pos[0] - r, aabbMaxX = st.pos[0] + r;
        float aabbMinY = st.pos[1] - r, aabbMaxY = st.pos[1] + r;
        float aabbMinZ = st.pos[2] - r, aabbMaxZ = st.pos[2] + r;
        float yLow = -1e30f, yHigh = 1e30f;
        float maxInnerDist = 1.0f;
        if (st.isArea)
        {
            snx = 0.0f; sny = 1.0f; snz = 0.0f;
            aabbMinX = aabbMinZ = 1e30f;
            aabbMaxX = aabbMaxZ = -1e30f;
            float minY = 1e30f, maxY = -1e30f;
            for (size_t k = 0; k < nAreaPts; ++k)
            {
                const float ax = st.areaPts[k * 3u + 0u];
                const float ay = st.areaPts[k * 3u + 1u];
                const float az = st.areaPts[k * 3u + 2u];
                if (ax < aabbMinX) aabbMinX = ax;
                if (ax > aabbMaxX) aabbMaxX = ax;
                if (ay < minY) minY = ay;
                if (ay > maxY) maxY = ay;
                if (az < aabbMinZ) aabbMinZ = az;
                if (az > aabbMaxZ) aabbMaxZ = az;
            }
            if (checkHeight) // FEAT-AREA2
            {
                if (st.areaLegacyRange)
                {
                    yLow = minY - st.heightRange;
                    yHigh = maxY + st.heightRange;
                }
                else
                {
                    yLow = st.refY - st.heightRange;
                    yHigh = st.refY + st.heightRange;
                }
            }
            aabbMinY = yLow;
            aabbMaxY = yHigh;
            const float polyArea = rdPolyAreaXZ(st.areaPts.data(), nAreaPts);
            maxInnerDist = std::max(std::sqrt(polyArea / 3.14159265358979323846f), 1.0f);
        }

        struct PendingStrokeBlade // FEAT-GRASSTEX
        {
            RdGrassBlade b{};
            float px = 0.0f;
            float pz = 0.0f;
            float texRgb[3]{};
            bool hasTex = false;
            float cMul = 1.0f;
        };
        std::vector<PendingStrokeBlade> pendingBlades;
        std::vector<float> ratioSamples[3];

        for (size_t pi = 0; pi < scn->pieces.size(); ++pi)
        {
            if (s_field.blades.size() + pendingBlades.size() >= kRdMaxGrassBlades)
                break;
            if (pi < s_pieceMoving.size() && s_pieceMoving[pi]) // FEAT-GROUNDPIC2
                continue;

            const RdSceneryPiece &pc = scn->pieces[pi];
            const size_t nv = pc.positions.size() / 3u;
            for (size_t ii = 0; ii + 2u < pc.indices.size(); ii += 3u)
            {
                if (s_field.blades.size() + pendingBlades.size() >= kRdMaxGrassBlades)
                    break;

                const uint32_t i0 = pc.indices[ii];
                const uint32_t i1 = pc.indices[ii + 1u];
                const uint32_t i2 = pc.indices[ii + 2u];
                if (i0 >= nv || i1 >= nv || i2 >= nv)
                    continue;

                const float *v0 = &pc.positions[i0 * 3u];
                const float *v1 = &pc.positions[i1 * 3u];
                const float *v2 = &pc.positions[i2 * 3u];
                const size_t triIdx = ii / 3u; // FEAT-GRASSTEX
                const RdSceneryTexture *triTexPtr = nullptr; // FEAT-GRASSTEX
                if (triIdx < pc.triTex.size() && pc.triTex[triIdx] >= 0 &&
                    static_cast<size_t>(pc.triTex[triIdx]) < scn->textures.size() &&
                    triIdx * 6u + 5u < pc.uvs.size())
                {
                    triTexPtr = scn->textures[pc.triTex[triIdx]].get();
                }

                const float minX = std::min({v0[0], v1[0], v2[0]});
                const float maxX = std::max({v0[0], v1[0], v2[0]});
                if (maxX < aabbMinX || minX > aabbMaxX) continue;
                const float minY = std::min({v0[1], v1[1], v2[1]});
                const float maxY = std::max({v0[1], v1[1], v2[1]});
                if (maxY < aabbMinY || minY > aabbMaxY) continue;
                const float minZ = std::min({v0[2], v1[2], v2[2]});
                const float maxZ = std::max({v0[2], v1[2], v2[2]});
                if (maxZ < aabbMinZ || minZ > aabbMaxZ) continue;

                const float e1[3] = {v1[0] - v0[0], v1[1] - v0[1], v1[2] - v0[2]};
                const float e2[3] = {v2[0] - v0[0], v2[1] - v0[1], v2[2] - v0[2]};
                float nx = e1[1] * e2[2] - e1[2] * e2[1];
                float ny = e1[2] * e2[0] - e1[0] * e2[2];
                float nz = e1[0] * e2[1] - e1[1] * e2[0];
                const float crossLen = std::sqrt(nx * nx + ny * ny + nz * nz);
                if (crossLen < 1e-6f)
                    continue;
                nx /= crossLen; ny /= crossLen; nz /= crossLen;

                float ndot = nx * snx + ny * sny + nz * snz;
                if (ndot < 0.0f)
                {
                    nx = -nx; ny = -ny; nz = -nz;
                    ndot = -ndot;
                }
                const float area = 0.5f * crossLen;
                const float expected = area * bladesPerUnit2;
                uint32_t rng = st.seed ^ (static_cast<uint32_t>(pi) * 73856093u) ^ (static_cast<uint32_t>(ii) * 19349663u);
                int count = static_cast<int>(std::floor(expected));
                if (rand01(rng) < (expected - static_cast<float>(count)))
                    ++count;

                if (ndot <= 0.5f || (checkSlope && ny < cosMaxSlope)) // FEAT-GRASS3 FEAT-GRASSSOFT
                {
                    statCand += static_cast<uint64_t>(count);
                    statSlope += static_cast<uint64_t>(count);
                    continue;
                }

                for (int bi = 0; bi < count; ++bi)
                {
                    if (s_field.blades.size() + pendingBlades.size() >= kRdMaxGrassBlades)
                        break;
                    ++statCand;

                    const float su = std::sqrt(rand01(rng));
                    const float b0 = 1.0f - su;
                    const float b1 = su * (1.0f - rand01(rng));
                    const float b2 = 1.0f - b0 - b1;

                    const float px = v0[0] * b0 + v1[0] * b1 + v2[0] * b2;
                    const float py = v0[1] * b0 + v1[1] * b1 + v2[1] * b2;
                    const float pz = v0[2] * b0 + v1[2] * b1 + v2[2] * b2;

                    float rn = 0.0f; // FEAT-SHAPE / FEAT-AREA
                    if (st.isArea)
                    {
                        if (!rdPolyPointInXZ(st.areaPts.data(), nAreaPts, px, pz))
                        {
                            ++statOutside;
                            continue;
                        }
                        if (checkHeight && (py < yLow || py > yHigh))
                        {
                            ++statHeight;
                            continue;
                        }
                        const float dEdge = rdPolyDistToEdgeXZ(st.areaPts.data(), nAreaPts, px, pz);
                        rn = std::clamp(1.0f - dEdge / maxInnerDist, 0.0f, 1.0f);
                    }
                    else
                    {
                        const float dx = px - st.pos[0];
                        const float dz = pz - st.pos[2];
                        if (!rdBrushInside(st.shape, st.angle, st.aspect, r, dx, dz, &rn))
                        {
                            ++statOutside;
                            continue;
                        }
                        if (checkHeight && std::fabs(py - st.refY) > st.heightRange) // FEAT-GRASS3
                        {
                            ++statHeight;
                            continue;
                        }
                    }
                    if (st.noStack && occupiedCells.count(packCell10(px, py, pz)) != 0u) // FEAT-AIDS
                    {
                        ++statStack;
                        continue;
                    }
                    if (soft > 0.0f)
                    {
                        const float skipProb = soft * smoothstep01(1.0f - soft, 1.0f, rn);
                        if (rand01(rng) < skipProb)
                        {
                            ++statSoft;
                            continue;
                        }
                    }

                    PendingStrokeBlade pb{}; // FEAT-GRASSTEX
                    pb.px = px;
                    pb.pz = pz;
                    if (triTexPtr)
                    {
                        const float *uv = &pc.uvs[triIdx * 6u];
                        const float bu = uv[0] * b0 + uv[2] * b1 + uv[4] * b2;
                        const float bv = uv[1] * b0 + uv[3] * b1 + uv[5] * b2;
                        sampleSceneryTexture(*triTexPtr, bu, bv, pb.texRgb);
                        pb.hasTex = true;
                        if (st.hasColorGrid && ratioSamples[0].size() < 256u)
                        {
                            float gridRgb[3]{};
                            rdColorSampleGrid(st, px, pz, gridRgb);
                            for (int c = 0; c < 3; ++c)
                                ratioSamples[c].push_back(gridRgb[c] / std::max(pb.texRgb[c], 0.02f));
                        }
                    }

                    // Subtle clump hash so clumping does not hide the height profile
                    const int32_t cx = static_cast<int32_t>(std::floor(px / kClumpCell));
                    const int32_t cy = static_cast<int32_t>(std::floor(py / kClumpCell));
                    const int32_t cz = static_cast<int32_t>(std::floor(pz / kClumpCell));
                    uint32_t clumpRng = hashCoords(cx, cy, cz, st.seed);
                    const bool lowVar = (st.preset == kGrassPresetMeadow || st.preset == kGrassPresetTallField); // FEAT-GRASSPRESET
                    const float clumpH = lowVar ? (0.96f + 0.08f * rand01(clumpRng)) : (0.9f + 0.2f * rand01(clumpRng));
                    const float clumpBend = lowVar ? (0.25f + 0.15f * rand01(clumpRng)) : (0.2f + 0.35f * rand01(clumpRng));

                    const float sShape = smoothstep01(0.0f, 1.0f, rn);
                    const float shapeH = st.height + (st.edgeHeight - st.height) * sShape;
                    const float bladeH = std::max(1.0f, shapeH * clumpH * (lowVar ? (0.92f + 0.16f * rand01(rng)) : (0.8f + 0.4f * rand01(rng))));

                    const float yaw = rand01(rng) * kTwoPi;
                    const float bend = std::clamp(clumpBend + (rand01(rng) - 0.5f) * (lowVar ? 0.10f : 0.25f), 0.1f, 0.8f);
                    const float phase = rand01(rng) * kTwoPi;
                    pb.cMul = lowVar ? (0.94f + 0.12f * rand01(rng)) : (0.85f + 0.3f * rand01(rng));

                    auto packRgba8 = [](float cr, float cg, float cb, float ca) -> uint32_t {
                        const uint32_t ur = static_cast<uint32_t>(std::clamp(std::round(cr * 255.0f), 0.0f, 255.0f));
                        const uint32_t ug = static_cast<uint32_t>(std::clamp(std::round(cg * 255.0f), 0.0f, 255.0f));
                        const uint32_t ub = static_cast<uint32_t>(std::clamp(std::round(cb * 255.0f), 0.0f, 255.0f));
                        const uint32_t ua = static_cast<uint32_t>(std::clamp(std::round(ca * 255.0f), 0.0f, 255.0f));
                        return ur | (ug << 8) | (ub << 16) | (ua << 24);
                    };

                    const int pId = std::clamp(st.preset, 0, 2); // FEAT-GRASSPRESET FEAT-GRASSSOFT
                    const float pWidth = (pId == kGrassPresetMeadow) ? 0.11f : ((pId == kGrassPresetTallField) ? 0.045f : 0.08f);
                    const float pGroundLight = (pId == kGrassPresetMeadow) ? 0.92f : ((pId == kGrassPresetTallField) ? 0.70f : 0.15f);
                    const float pComb = (pId == kGrassPresetMeadow) ? 0.55f : ((pId == kGrassPresetTallField) ? 0.75f : 0.0f);

                    pb.b.posH[0] = px;
                    pb.b.posH[1] = py;
                    pb.b.posH[2] = pz;
                    pb.b.posH[3] = bladeH;
                    pb.b.normYaw[0] = nx;
                    pb.b.normYaw[1] = ny;
                    pb.b.normYaw[2] = nz;
                    pb.b.normYaw[3] = yaw;
                    pb.b.colorBend[3] = bend;
                    pb.b.phase = phase; // FEAT-GRASSLOOK
                    pb.b.presetRgba = packRgba8(pWidth / 0.1f, pGroundLight, pComb, static_cast<float>(pId) * 0.5f); // FEAT-GRASSPRESET
                    pendingBlades.push_back(pb);
                }
            }
        }

        float tint[3] = {1.0f, 1.0f, 1.0f}; // FEAT-GRASSTEX
        if (st.hasColorGrid && !ratioSamples[0].empty())
        {
            const size_t mid = ratioSamples[0].size() / 2u;
            for (int c = 0; c < 3; ++c)
            {
                std::nth_element(ratioSamples[c].begin(), ratioSamples[c].begin() + static_cast<ptrdiff_t>(mid), ratioSamples[c].end());
                tint[c] = std::clamp(ratioSamples[c][mid], 0.25f, 2.0f);
            }
        }
        auto packRgba8 = [](float cr, float cg, float cb, float ca) -> uint32_t {
            const uint32_t ur = static_cast<uint32_t>(std::clamp(std::round(cr * 255.0f), 0.0f, 255.0f));
            const uint32_t ug = static_cast<uint32_t>(std::clamp(std::round(cg * 255.0f), 0.0f, 255.0f));
            const uint32_t ub = static_cast<uint32_t>(std::clamp(std::round(cb * 255.0f), 0.0f, 255.0f));
            const uint32_t ua = static_cast<uint32_t>(std::clamp(std::round(ca * 255.0f), 0.0f, 255.0f));
            return ur | (ug << 8) | (ub << 16) | (ua << 24);
        };
        for (PendingStrokeBlade &pb : pendingBlades) // FEAT-GRASSTEX
        {
            if (s_field.blades.size() >= kRdMaxGrassBlades)
                break;
            float baseR = st.color[0], baseG = st.color[1], baseB = st.color[2];
            float gRgb[3] = {baseR * 0.8f, baseG * 0.8f, baseB * 0.8f};
            if (pb.hasTex)
            {
                for (int c = 0; c < 3; ++c)
                    gRgb[c] = std::clamp(pb.texRgb[c] * tint[c], 0.0f, 1.0f);
                if (st.skipOtherGround && rdColorGroundDist(gRgb, st.refColor) > st.skipTolerance)
                {
                    ++statSoft;
                    continue;
                }
                if (st.matchGround)
                {
                    const float ms = std::clamp(st.matchStrength, 0.0f, 1.0f);
                    baseR = st.color[0] + (gRgb[0] - st.color[0]) * ms;
                    baseG = st.color[1] + (gRgb[1] - st.color[1]) * ms;
                    baseB = st.color[2] + (gRgb[2] - st.color[2]) * ms;
                }
            }
            else if (st.hasColorGrid)
            {
                rdColorSampleGrid(st, pb.px, pb.pz, gRgb);
                if (st.skipOtherGround && rdColorGroundDist(gRgb, st.refColor) > st.skipTolerance)
                {
                    ++statSoft;
                    continue;
                }
                if (st.matchGround)
                {
                    const float ms = std::clamp(st.matchStrength, 0.0f, 1.0f);
                    baseR = st.color[0] + (gRgb[0] - st.color[0]) * ms;
                    baseG = st.color[1] + (gRgb[1] - st.color[1]) * ms;
                    baseB = st.color[2] + (gRgb[2] - st.color[2]) * ms;
                }
            }
            const float bR = baseR * pb.cMul, bG = baseG * pb.cMul, bB = baseB * pb.cMul;
            if (!pb.hasTex && !st.hasColorGrid)
            {
                gRgb[0] = bR * 0.8f;
                gRgb[1] = bG * 0.8f;
                gRgb[2] = bB * 0.8f;
            }
            pb.b.colorBend[0] = bR;
            pb.b.colorBend[1] = bG;
            pb.b.colorBend[2] = bB;
            pb.b.groundRgba = packRgba8(gRgb[0], gRgb[1], gRgb[2], (pb.hasTex || st.hasColorGrid) ? 1.0f : 0.0f);
            s_field.blades.push_back(pb.b);
        }

        const uint32_t endBlade = static_cast<uint32_t>(s_field.blades.size());
        const uint32_t strokeCount = endBlade - firstBlade;
        if (strokeCount > 0u)
        {
            uint32_t shufRng = st.seed ^ 0x9E3779B9u;
            for (uint32_t k = strokeCount - 1u; k > 0u; --k)
            {
                const uint32_t j = xorshift32(shufRng) % (k + 1u);
                std::swap(s_field.blades[firstBlade + k], s_field.blades[firstBlade + j]);
            }
            auto cellKey300 = [](const RdGrassBlade &bl) -> uint64_t { // FEAT-GRASSSOFT
                const uint64_t cx = static_cast<uint64_t>(static_cast<int64_t>(std::floor(bl.posH[0] / 300.0f)) + 1048576LL) & 0xFFFFFFFFULL;
                const uint64_t cz = static_cast<uint64_t>(static_cast<int64_t>(std::floor(bl.posH[2] / 300.0f)) + 1048576LL) & 0xFFFFFFFFULL;
                return (cx << 32) | cz;
            };
            std::sort(s_field.blades.begin() + static_cast<ptrdiff_t>(firstBlade),
                      s_field.blades.begin() + static_cast<ptrdiff_t>(endBlade),
                      [&](const RdGrassBlade &a, const RdGrassBlade &b) {
                          return cellKey300(a) < cellKey300(b);
                      });
            const float padH = std::max(st.height, st.edgeHeight) * 1.3f;
            uint32_t runStart = firstBlade;
            while (runStart < endBlade)
            {
                const uint64_t key = cellKey300(s_field.blades[runStart]);
                uint32_t runEnd = runStart + 1u;
                while (runEnd < endBlade && cellKey300(s_field.blades[runEnd]) == key)
                    ++runEnd;
                RdGrassBatch batch{};
                batch.firstBlade = runStart;
                batch.bladeCount = runEnd - runStart;
                batch.refY = st.refY;               // FEAT-GRASS3
                batch.heightRange = st.heightRange; // FEAT-GRASS3
                batch.isArea = st.isArea;           // FEAT-AREA
                batch.strokeIndex = static_cast<uint32_t>(si); // FEAT-AREA
                batch.preset = st.preset;           // FEAT-GRASSSOFT
                computeBatchSphere(s_field.blades, batch, padH);
                s_field.batches.push_back(batch);
                runStart = runEnd;
            }
            if (anyNoStack && !cellsDirty) // FEAT-AIDS
            {
                for (uint32_t k = firstBlade; k < endBlade; ++k)
                {
                    const RdGrassBlade &sb = s_field.blades[k];
                    occupiedCells.insert(packCell10(sb.posH[0], sb.posH[1], sb.posH[2]));
                }
            }
        }
    }

    if (anyRemoved) // FEAT-GRASS2: compact thinned blades while preserving batch grouping
    {
        uint32_t writePos = 0u;
        for (size_t bi = 0; bi < s_field.batches.size();)
        {
            RdGrassBatch &batch = s_field.batches[bi];
            const uint32_t newFirst = writePos;
            for (uint32_t k = 0; k < batch.bladeCount; ++k)
            {
                const RdGrassBlade &b = s_field.blades[batch.firstBlade + k];
                if (b.posH[3] > 0.0f)
                    s_field.blades[writePos++] = b;
            }
            batch.firstBlade = newFirst;
            batch.bladeCount = writePos - newFirst;
            if (batch.bladeCount == 0u)
                s_field.batches.erase(s_field.batches.begin() + static_cast<ptrdiff_t>(bi));
            else
                ++bi;
        }
        s_field.blades.resize(writePos);
    }

    { // FEAT-AREA: record final blade count per area stroke (after thinning/compaction)
        std::unordered_map<uint32_t, uint32_t> areaCounts;
        for (const RdGrassBatch &b : s_field.batches)
        {
            if (b.isArea)
                areaCounts[b.strokeIndex] += b.bladeCount;
        }
        std::lock_guard<std::mutex> lk(g_areaBladesMutex);
        g_areaBladesMap = std::move(areaCounts);
    }

    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    if (s_field.blades.size() >= kRdMaxGrassBlades) // FEAT-GRASSPRESET
        ps2xSafeLog("[grass] cap\n");
    ps2xSafeLog("[grass] cand=%llu outside=%llu slope=%llu height=%llu stack=%llu soft=%llu trim=%llu kept=%zu\n",
                static_cast<unsigned long long>(statCand),
                static_cast<unsigned long long>(statOutside),
                static_cast<unsigned long long>(statSlope),
                static_cast<unsigned long long>(statHeight),
                static_cast<unsigned long long>(statStack),
                static_cast<unsigned long long>(statSoft),
                static_cast<unsigned long long>(statTrim),
                s_field.blades.size()); // FEAT-GRASSSOFT
    ps2xSafeLog("[grass] strokes=%zu blades=%zu moving=%u ms=%.2f\n", strokes.size(), s_field.blades.size(), s_curMovingCount, ms); // FEAT-GROUNDPIC2
    outField = &s_field;
}

uint32_t ps2xGrassGetAreaBlades(size_t strokeIndex) // FEAT-AREA
{
    std::lock_guard<std::mutex> lk(g_areaBladesMutex);
    auto it = g_areaBladesMap.find(static_cast<uint32_t>(strokeIndex));
    return (it != g_areaBladesMap.end()) ? it->second : 0u;
}

void ps2xGrassStepPushField(float camX, float camY, float camZ, // FEAT-GRASSPUSH
                            float dt,
                            bool hasGrass,
                            float strength, float reach, float speed, float wobble,
                            RdGrassPushCell *outCells,
                            float &outOriginX, float &outOriginZ,
                            bool &outEnabled)
{
    struct PushCell
    {
        float dispX = 0.0f;
        float dispZ = 0.0f;
        float flat = 0.0f;
        float vx = 0.0f;
        float vz = 0.0f;
        float vflat = 0.0f;
        float y = 0.0f;
    };
    struct PushSimState
    {
        std::vector<PushCell> cells;
        std::vector<uint8_t> pushedMask;
        int ix = 0;
        int iz = 0;
        float accum = 0.0f;
        bool initialized = false;
        size_t lastLoggedCount = SIZE_MAX;
        std::chrono::steady_clock::time_point lastLog{};
        bool hasLastLog = false;
    };
    static PushSimState s_pushSim;

    if (!hasGrass)
    {
        s_pushSim.initialized = false;
        s_pushSim.accum = 0.0f;
        s_pushSim.cells.clear();
        outOriginX = 0.0f;
        outOriginZ = 0.0f;
        outEnabled = false;
        return;
    }
    if (strength <= 0.0f || !outCells)
    {
        outOriginX = 0.0f;
        outOriginZ = 0.0f;
        outEnabled = false;
        return;
    }

    RdGrassPusher pushers[64]{};
    const size_t nPushers = ps2xSceneryGrassPushers(pushers, 64u);
    {
        const auto now = std::chrono::steady_clock::now();
        if (nPushers != s_pushSim.lastLoggedCount &&
            (!s_pushSim.hasLastLog || std::chrono::duration_cast<std::chrono::seconds>(now - s_pushSim.lastLog).count() >= 1))
        {
            s_pushSim.lastLoggedCount = nPushers;
            s_pushSim.lastLog = now;
            s_pushSim.hasLastLog = true;
            ps2xSafeLog("[grass] pushers=%zu\n", nPushers);
        }
    }

    float focusX = camX;
    float focusZ = camZ;
    float bestD2 = 1e30f;
    for (size_t i = 0; i < nPushers; ++i)
    {
        if (!pushers[i].isPlayer)
            continue;
        const float dx = pushers[i].x - camX;
        const float dy = pushers[i].y - camY;
        const float dz = pushers[i].z - camZ;
        const float d2 = dx * dx + dy * dy + dz * dz;
        if (d2 < bestD2)
        {
            bestD2 = d2;
            focusX = pushers[i].x;
            focusZ = pushers[i].z;
        }
    }

    constexpr int kN = static_cast<int>(kRdGrassPushGridSize);
    constexpr size_t kTotal = static_cast<size_t>(kN) * kN;
    const int newIx = static_cast<int>(std::floor(focusX / kRdGrassPushCellSize)) - kN / 2;
    const int newIz = static_cast<int>(std::floor(focusZ / kRdGrassPushCellSize)) - kN / 2;

    if (!s_pushSim.initialized || s_pushSim.cells.size() != kTotal ||
        std::abs(newIx - s_pushSim.ix) > 64 || std::abs(newIz - s_pushSim.iz) > 64)
    {
        s_pushSim.cells.assign(kTotal, PushCell{});
        s_pushSim.accum = 0.0f;
        s_pushSim.initialized = true;
    }
    else if (newIx != s_pushSim.ix || newIz != s_pushSim.iz)
    {
        const int shiftX = newIx - s_pushSim.ix;
        const int shiftZ = newIz - s_pushSim.iz;
        std::vector<PushCell> nextCells(kTotal);
        for (int gz = 0; gz < kN; ++gz)
        {
            const int oz = gz + shiftZ;
            if (oz < 0 || oz >= kN)
                continue;
            for (int gx = 0; gx < kN; ++gx)
            {
                const int ox = gx + shiftX;
                if (ox < 0 || ox >= kN)
                    continue;
                nextCells[static_cast<size_t>(gz) * kN + gx] = s_pushSim.cells[static_cast<size_t>(oz) * kN + ox];
            }
        }
        s_pushSim.cells.swap(nextCells);
    }
    s_pushSim.ix = newIx;
    s_pushSim.iz = newIz;

    const float originX = static_cast<float>(newIx) * kRdGrassPushCellSize;
    const float originZ = static_cast<float>(newIz) * kRdGrassPushCellSize;

    s_pushSim.pushedMask.resize(kTotal);
    s_pushSim.accum += std::clamp(dt, 0.0f, 0.1f);
    constexpr float kStep = 1.0f / 60.0f;
    const float approachAlpha = 1.0f - std::exp(-20.0f * kStep);
    const float omega = 2.0f * 3.14159265358979323846f * std::max(speed, 0.1f);
    const float zeta = 1.0f - 0.8f * std::clamp(wobble, 0.0f, 1.0f);
    const float kSpring = omega * omega;
    const float damp = 2.0f * zeta * omega;
    const float reachClamped = std::max(reach, 0.1f);

    int steps = 0;
    while (s_pushSim.accum >= kStep && steps < 4)
    {
        s_pushSim.accum -= kStep;
        ++steps;
        std::fill(s_pushSim.pushedMask.begin(), s_pushSim.pushedMask.end(), 0u);

        for (size_t pi = 0; pi < nPushers; ++pi)
        {
            const RdGrassPusher &p = pushers[pi];
            const float R = std::max(p.radius * reachClamped, 6.0f);
            const float rSq = R * R;
            const int minX = std::max(0, static_cast<int>(std::floor((p.x - R - originX) / kRdGrassPushCellSize)));
            const int maxX = std::min(kN - 1, static_cast<int>(std::floor((p.x + R - originX) / kRdGrassPushCellSize)));
            const int minZ = std::max(0, static_cast<int>(std::floor((p.z - R - originZ) / kRdGrassPushCellSize)));
            const int maxZ = std::min(kN - 1, static_cast<int>(std::floor((p.z + R - originZ) / kRdGrassPushCellSize)));
            for (int gz = minZ; gz <= maxZ; ++gz)
            {
                const float cz = originZ + (static_cast<float>(gz) + 0.5f) * kRdGrassPushCellSize;
                const float dz = cz - p.z;
                for (int gx = minX; gx <= maxX; ++gx)
                {
                    const float cx = originX + (static_cast<float>(gx) + 0.5f) * kRdGrassPushCellSize;
                    const float dx = cx - p.x;
                    const float d2 = dx * dx + dz * dz;
                    if (d2 >= rSq)
                        continue;

                    const size_t idx = static_cast<size_t>(gz) * kN + gx;
                    PushCell &c = s_pushSim.cells[idx];
                    const bool active = (c.flat > 0.001f) || (c.dispX * c.dispX + c.dispZ * c.dispZ > 1e-6f);
                    if (active && c.y < p.y - 6.0f)
                        continue;

                    const float d = std::sqrt(d2);
                    const float w = 1.0f - d2 / rSq;
                    const float ux = (d > 1e-4f) ? (dx / d) : 0.0f;
                    const float uz = (d > 1e-4f) ? (dz / d) : 0.0f;
                    const float tDispX = ux * w * strength;
                    const float tDispZ = uz * w * strength;
                    const float tFlat = std::min(1.0f, w * strength);

                    const bool stronger = (tFlat > c.flat) ||
                                          (tDispX * tDispX + tDispZ * tDispZ > c.dispX * c.dispX + c.dispZ * c.dispZ);
                    if (stronger)
                    {
                        c.dispX += (tDispX - c.dispX) * approachAlpha;
                        c.dispZ += (tDispZ - c.dispZ) * approachAlpha;
                        c.flat += (tFlat - c.flat) * approachAlpha;
                        c.vx = 0.0f;
                        c.vz = 0.0f;
                        c.vflat = 0.0f;
                        c.y = p.y;
                        s_pushSim.pushedMask[idx] = 1u;
                    }
                }
            }
        }

        for (size_t i = 0; i < kTotal; ++i)
        {
            if (s_pushSim.pushedMask[i])
                continue;
            PushCell &c = s_pushSim.cells[i];
            if (c.dispX == 0.0f && c.dispZ == 0.0f && c.flat == 0.0f &&
                c.vx == 0.0f && c.vz == 0.0f && c.vflat == 0.0f)
                continue;

            c.vx += (-kSpring * c.dispX - damp * c.vx) * kStep;
            c.dispX += c.vx * kStep;
            c.vz += (-kSpring * c.dispZ - damp * c.vz) * kStep;
            c.dispZ += c.vz * kStep;
            c.vflat += (-kSpring * c.flat - damp * c.vflat) * kStep;
            c.flat = std::clamp(c.flat + c.vflat * kStep, 0.0f, 1.0f);

            if (c.flat < 1e-4f && std::abs(c.vflat) < 1e-4f &&
                c.dispX * c.dispX + c.dispZ * c.dispZ < 1e-8f &&
                c.vx * c.vx + c.vz * c.vz < 1e-8f)
            {
                c.dispX = 0.0f;
                c.dispZ = 0.0f;
                c.flat = 0.0f;
                c.vx = 0.0f;
                c.vz = 0.0f;
                c.vflat = 0.0f;
            }
        }
    }
    if (s_pushSim.accum > 4.0f * kStep)
        s_pushSim.accum = 0.0f;

    for (size_t i = 0; i < kTotal; ++i)
    {
        const PushCell &c = s_pushSim.cells[i];
        outCells[i] = RdGrassPushCell{c.dispX, c.dispZ, c.flat, c.y};
    }
    outOriginX = originX;
    outOriginZ = originZ;
    outEnabled = true;
}
