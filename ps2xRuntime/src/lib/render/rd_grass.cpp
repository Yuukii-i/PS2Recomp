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
    static uint64_t s_lastScnGen = ~0ULL;
    static float s_lastDensityMul = -1.0f;
    static bool s_hasBuilt = false;

    const float clampedDens = std::clamp(densityMul, 0.0f, 3.0f);
    if (s_hasBuilt && s_lastGrassGen == grassGen && s_lastScnGen == scnGen && s_lastDensityMul == clampedDens)
    {
        outField = &s_field;
        return;
    }

    const auto t0 = std::chrono::steady_clock::now();
    s_field.blades.clear();
    s_field.batches.clear();
    s_lastGrassGen = grassGen;
    s_lastScnGen = scnGen;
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

        for (size_t pi = 0; pi < scn->pieces.size(); ++pi)
        {
            if (s_field.blades.size() >= kRdMaxGrassBlades)
                break;

            const RdSceneryPiece &pc = scn->pieces[pi];
            const size_t nv = pc.positions.size() / 3u;
            for (size_t ii = 0; ii + 2u < pc.indices.size(); ii += 3u)
            {
                if (s_field.blades.size() >= kRdMaxGrassBlades)
                    break;

                const uint32_t i0 = pc.indices[ii];
                const uint32_t i1 = pc.indices[ii + 1u];
                const uint32_t i2 = pc.indices[ii + 2u];
                if (i0 >= nv || i1 >= nv || i2 >= nv)
                    continue;

                const float *v0 = &pc.positions[i0 * 3u];
                const float *v1 = &pc.positions[i1 * 3u];
                const float *v2 = &pc.positions[i2 * 3u];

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
                    if (s_field.blades.size() >= kRdMaxGrassBlades)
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
                    float baseR = st.color[0], baseG = st.color[1], baseB = st.color[2]; // FEAT-COLOR
                    float gRgb[3] = {baseR * 0.8f, baseG * 0.8f, baseB * 0.8f}; // FEAT-GRASSLOOK
                    if (st.hasColorGrid)
                    {
                        rdColorSampleGrid(st, px, pz, gRgb);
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
                    const float cMul = lowVar ? (0.94f + 0.12f * rand01(rng)) : (0.85f + 0.3f * rand01(rng));
                    const float bR = baseR * cMul, bG = baseG * cMul, bB = baseB * cMul;
                    if (!st.hasColorGrid) // FEAT-GRASSLOOK: fallback ground colour = blade colour * 0.8
                    {
                        gRgb[0] = bR * 0.8f;
                        gRgb[1] = bG * 0.8f;
                        gRgb[2] = bB * 0.8f;
                    }
                    auto packRgba8 = [](float r, float g, float b, float a) -> uint32_t {
                        const uint32_t ur = static_cast<uint32_t>(std::clamp(std::round(r * 255.0f), 0.0f, 255.0f));
                        const uint32_t ug = static_cast<uint32_t>(std::clamp(std::round(g * 255.0f), 0.0f, 255.0f));
                        const uint32_t ub = static_cast<uint32_t>(std::clamp(std::round(b * 255.0f), 0.0f, 255.0f));
                        const uint32_t ua = static_cast<uint32_t>(std::clamp(std::round(a * 255.0f), 0.0f, 255.0f));
                        return ur | (ug << 8) | (ub << 16) | (ua << 24);
                    };

                    const int pId = std::clamp(st.preset, 0, 2); // FEAT-GRASSPRESET FEAT-GRASSSOFT
                    const float pWidth = (pId == kGrassPresetMeadow) ? 0.11f : ((pId == kGrassPresetTallField) ? 0.045f : 0.08f);
                    const float pGroundLight = (pId == kGrassPresetMeadow) ? 0.92f : ((pId == kGrassPresetTallField) ? 0.70f : 0.15f);
                    const float pComb = (pId == kGrassPresetMeadow) ? 0.55f : ((pId == kGrassPresetTallField) ? 0.75f : 0.0f);

                    RdGrassBlade b{};
                    b.posH[0] = px;
                    b.posH[1] = py;
                    b.posH[2] = pz;
                    b.posH[3] = bladeH;
                    b.normYaw[0] = nx;
                    b.normYaw[1] = ny;
                    b.normYaw[2] = nz;
                    b.normYaw[3] = yaw;
                    b.colorBend[0] = bR;
                    b.colorBend[1] = bG;
                    b.colorBend[2] = bB;
                    b.colorBend[3] = bend;
                    b.phase = phase; // FEAT-GRASSLOOK
                    b.groundRgba = packRgba8(gRgb[0], gRgb[1], gRgb[2], 1.0f); // FEAT-GRASSLOOK
                    b.presetRgba = packRgba8(pWidth / 0.1f, pGroundLight, pComb, static_cast<float>(pId) * 0.5f); // FEAT-GRASSPRESET
                    s_field.blades.push_back(b);
                }
            }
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
    ps2xSafeLog("[grass] strokes=%zu blades=%zu ms=%.2f\n", strokes.size(), s_field.blades.size(), ms);
    outField = &s_field;
}

uint32_t ps2xGrassGetAreaBlades(size_t strokeIndex) // FEAT-AREA
{
    std::lock_guard<std::mutex> lk(g_areaBladesMutex);
    auto it = g_areaBladesMap.find(static_cast<uint32_t>(strokeIndex));
    return (it != g_areaBladesMap.end()) ? it->second : 0u;
}
