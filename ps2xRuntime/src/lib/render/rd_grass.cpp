// FEAT-GRASS
#include "rd_grass.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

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

    for (size_t si = 0; si < strokes.size(); ++si)
    {
        if (s_field.blades.size() >= kRdMaxGrassBlades)
            break;

        const RdGrassStroke &st = strokes[si];
        const float r = std::max(st.radius, 1.0f);
        const float r2 = r * r;
        const float bladesPerUnit2 = (std::clamp(st.density, 1.0f, 200.0f) / 10000.0f) * clampedDens;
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

                // Quick triangle AABB vs stroke sphere reject
                const float minX = std::min({v0[0], v1[0], v2[0]});
                const float maxX = std::max({v0[0], v1[0], v2[0]});
                if (maxX < st.pos[0] - r || minX > st.pos[0] + r) continue;
                const float minY = std::min({v0[1], v1[1], v2[1]});
                const float maxY = std::max({v0[1], v1[1], v2[1]});
                if (maxY < st.pos[1] - r || minY > st.pos[1] + r) continue;
                const float minZ = std::min({v0[2], v1[2], v2[2]});
                const float maxZ = std::max({v0[2], v1[2], v2[2]});
                if (maxZ < st.pos[2] - r || minZ > st.pos[2] + r) continue;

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
                if (ndot <= 0.5f)
                    continue;

                const float area = 0.5f * crossLen;
                const float expected = area * bladesPerUnit2;
                uint32_t rng = st.seed ^ (static_cast<uint32_t>(pi) * 73856093u) ^ (static_cast<uint32_t>(ii) * 19349663u);
                int count = static_cast<int>(std::floor(expected));
                if (rand01(rng) < (expected - static_cast<float>(count)))
                    ++count;

                for (int bi = 0; bi < count; ++bi)
                {
                    if (s_field.blades.size() >= kRdMaxGrassBlades)
                        break;

                    const float su = std::sqrt(rand01(rng));
                    const float b0 = 1.0f - su;
                    const float b1 = su * (1.0f - rand01(rng));
                    const float b2 = 1.0f - b0 - b1;

                    const float px = v0[0] * b0 + v1[0] * b1 + v2[0] * b2;
                    const float py = v0[1] * b0 + v1[1] * b1 + v2[1] * b2;
                    const float pz = v0[2] * b0 + v1[2] * b1 + v2[2] * b2;

                    const float dx = px - st.pos[0];
                    const float dy = py - st.pos[1];
                    const float dz = pz - st.pos[2];
                    if (dx * dx + dy * dy + dz * dz > r2)
                        continue;

                    // Coarse clump hash for shared height & lean
                    const int32_t cx = static_cast<int32_t>(std::floor(px / kClumpCell));
                    const int32_t cy = static_cast<int32_t>(std::floor(py / kClumpCell));
                    const int32_t cz = static_cast<int32_t>(std::floor(pz / kClumpCell));
                    uint32_t clumpRng = hashCoords(cx, cy, cz, st.seed);
                    const float clumpH = 0.75f + 0.5f * rand01(clumpRng);
                    const float clumpBend = 0.2f + 0.4f * rand01(clumpRng);

                    const float hMul = std::clamp(clumpH * (0.8f + 0.4f * rand01(rng)), 0.6f, 1.4f);
                    const float yaw = rand01(rng) * kTwoPi;
                    const float bend = std::clamp(clumpBend + (rand01(rng) - 0.5f) * 0.3f, 0.1f, 0.8f);
                    const float phase = rand01(rng) * kTwoPi;
                    const float cMul = 0.85f + 0.3f * rand01(rng);

                    RdGrassBlade b{};
                    b.posH[0] = px;
                    b.posH[1] = py;
                    b.posH[2] = pz;
                    b.posH[3] = st.height * hMul;
                    b.normYaw[0] = nx;
                    b.normYaw[1] = ny;
                    b.normYaw[2] = nz;
                    b.normYaw[3] = yaw;
                    b.colorBend[0] = st.color[0] * cMul;
                    b.colorBend[1] = st.color[1] * cMul;
                    b.colorBend[2] = st.color[2] * cMul;
                    b.colorBend[3] = bend;
                    b.phasePad[0] = phase;
                    s_field.blades.push_back(b);
                }
            }
        }

        const uint32_t endBlade = static_cast<uint32_t>(s_field.blades.size());
        const uint32_t strokeCount = endBlade - firstBlade;
        if (strokeCount > 0u)
        {
            // Seeded Fisher-Yates shuffle within stroke so any prefix is evenly spread
            uint32_t shufRng = st.seed ^ 0x9E3779B9u;
            for (uint32_t k = strokeCount - 1u; k > 0u; --k)
            {
                const uint32_t j = xorshift32(shufRng) % (k + 1u);
                std::swap(s_field.blades[firstBlade + k], s_field.blades[firstBlade + j]);
            }

            float minB[3] = {1e30f, 1e30f, 1e30f};
            float maxB[3] = {-1e30f, -1e30f, -1e30f};
            for (uint32_t k = firstBlade; k < endBlade; ++k)
            {
                const float *bp = s_field.blades[k].posH;
                for (int c = 0; c < 3; ++c)
                {
                    if (bp[c] < minB[c]) minB[c] = bp[c];
                    if (bp[c] > maxB[c]) maxB[c] = bp[c];
                }
            }
            RdGrassBatch batch{};
            batch.center[0] = 0.5f * (minB[0] + maxB[0]);
            batch.center[1] = 0.5f * (minB[1] + maxB[1]);
            batch.center[2] = 0.5f * (minB[2] + maxB[2]);
            const float ex = 0.5f * (maxB[0] - minB[0]);
            const float ey = 0.5f * (maxB[1] - minB[1]);
            const float ez = 0.5f * (maxB[2] - minB[2]);
            batch.radius = std::sqrt(ex * ex + ey * ey + ez * ez) + st.height * 1.4f;
            batch.firstBlade = firstBlade;
            batch.bladeCount = strokeCount;
            s_field.batches.push_back(batch);
        }
    }

    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    ps2xSafeLog("[grass] strokes=%zu blades=%zu ms=%.2f\n", strokes.size(), s_field.blades.size(), ms);
    outField = &s_field;
}
