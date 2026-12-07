// FEAT-BOUNCE
#include "rd_bounce.h"
#include "rd_lamps.h" // FEAT-T5

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

extern void ps2xSafeLog(const char *fmt, ...);
extern bool ps2xReadyLogEnabled();
extern uint64_t ps2xReadyStageSeq();
extern void ps2xReadyLog(const char *stageOverride, const char *ev, const char *fmt, ...);

namespace
{

constexpr uint32_t kMaxProbes = 65536u; // 64k probe budget
constexpr float kBaseCell = 40.0f;
constexpr uint32_t kRaysPerProbe = 128u;
constexpr uint32_t kLeafMaxTris = 8u;
constexpr float kShadowEps = 0.1f;
constexpr float kSunTurnCosThreshold = 0.999390827f; // cos(2 deg)

struct Vec3
{
    float x, y, z;
};

inline Vec3 operator+(const Vec3 &a, const Vec3 &b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator-(const Vec3 &a, const Vec3 &b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator*(const Vec3 &a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline Vec3 operator*(const Vec3 &a, const Vec3 &b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
inline float dot3(const Vec3 &a, const Vec3 &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross3(const Vec3 &a, const Vec3 &b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

inline Vec3 normalize3(const Vec3 &v)
{
    const float len = std::sqrt(dot3(v, v));
    if (len <= 1e-8f)
        return {0.0f, 1.0f, 0.0f};
    const float inv = 1.0f / len;
    return {v.x * inv, v.y * inv, v.z * inv};
}

inline float srgbToLinear(float c)
{
    c = std::clamp(c, 0.0f, 1.0f);
    if (c <= 0.04045f)
        return c / 12.92f;
    return std::pow((c + 0.055f) / 1.055f, 2.4f);
}

void sampleSceneryTextureLinear(const RdSceneryTexture &tex, float u, float v, float outRgb[3])
{
    if (tex.width == 0u || tex.height == 0u || tex.rgb.size() < static_cast<size_t>(tex.width) * tex.height * 3u)
    {
        outRgb[0] = outRgb[1] = outRgb[2] = 0.5f;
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
        outRgb[c] = srgbToLinear(cx0 + (cx1 - cx0) * ty);
    }
}

struct BakeTri
{
    Vec3 v0, e1, e2;
    Vec3 normal;
    Vec3 centroid;
    Vec3 bmin, bmax;
    float u0 = 0.0f, v0t = 0.0f;
    float du1 = 0.0f, dv1 = 0.0f;
    float du2 = 0.0f, dv2 = 0.0f;
    const RdSceneryTexture *tex = nullptr;
};

struct BvhNode
{
    float minX, minY, minZ;
    float maxX, maxY, maxZ;
    uint32_t leftOrFirst = 0; // if triCount > 0: first index in triIndices; else left child
    uint32_t right = 0;
    uint32_t triCount = 0;
};

struct Bvh
{
    std::vector<BakeTri> tris;
    std::vector<uint32_t> triIndices;
    std::vector<BvhNode> nodes;

    uint32_t buildNode(uint32_t start, uint32_t end)
    {
        const uint32_t nodeIdx = static_cast<uint32_t>(nodes.size());
        nodes.emplace_back();

        Vec3 bmin{1e30f, 1e30f, 1e30f};
        Vec3 bmax{-1e30f, -1e30f, -1e30f};
        Vec3 cmin{1e30f, 1e30f, 1e30f};
        Vec3 cmax{-1e30f, -1e30f, -1e30f};
        for (uint32_t i = start; i < end; ++i)
        {
            const BakeTri &t = tris[triIndices[i]];
            bmin.x = std::min(bmin.x, t.bmin.x);
            bmin.y = std::min(bmin.y, t.bmin.y);
            bmin.z = std::min(bmin.z, t.bmin.z);
            bmax.x = std::max(bmax.x, t.bmax.x);
            bmax.y = std::max(bmax.y, t.bmax.y);
            bmax.z = std::max(bmax.z, t.bmax.z);
            cmin.x = std::min(cmin.x, t.centroid.x);
            cmin.y = std::min(cmin.y, t.centroid.y);
            cmin.z = std::min(cmin.z, t.centroid.z);
            cmax.x = std::max(cmax.x, t.centroid.x);
            cmax.y = std::max(cmax.y, t.centroid.y);
            cmax.z = std::max(cmax.z, t.centroid.z);
        }

        const uint32_t count = end - start;
        nodes[nodeIdx].minX = bmin.x;
        nodes[nodeIdx].minY = bmin.y;
        nodes[nodeIdx].minZ = bmin.z;
        nodes[nodeIdx].maxX = bmax.x;
        nodes[nodeIdx].maxY = bmax.y;
        nodes[nodeIdx].maxZ = bmax.z;

        if (count <= kLeafMaxTris)
        {
            nodes[nodeIdx].leftOrFirst = start;
            nodes[nodeIdx].triCount = count;
            return nodeIdx;
        }

        const float dx = cmax.x - cmin.x;
        const float dy = cmax.y - cmin.y;
        const float dz = cmax.z - cmin.z;
        int axis = 0;
        if (dy > dx && dy >= dz)
            axis = 1;
        else if (dz > dx && dz >= dy)
            axis = 2;

        const float extent = (axis == 0) ? dx : ((axis == 1) ? dy : dz);
        if (extent <= 1e-6f)
        {
            nodes[nodeIdx].leftOrFirst = start;
            nodes[nodeIdx].triCount = count;
            return nodeIdx;
        }

        const uint32_t mid = start + count / 2u;
        std::nth_element(triIndices.begin() + start, triIndices.begin() + mid, triIndices.begin() + end,
                         [this, axis](uint32_t a, uint32_t b) {
                             const Vec3 &ca = tris[a].centroid;
                             const Vec3 &cb = tris[b].centroid;
                             if (axis == 0) return ca.x < cb.x;
                             if (axis == 1) return ca.y < cb.y;
                             return ca.z < cb.z;
                         });

        const uint32_t leftIdx = buildNode(start, mid);
        const uint32_t rightIdx = buildNode(mid, end);
        nodes[nodeIdx].leftOrFirst = leftIdx;
        nodes[nodeIdx].right = rightIdx;
        nodes[nodeIdx].triCount = 0;
        return nodeIdx;
    }

    void build()
    {
        nodes.clear();
        triIndices.resize(tris.size());
        for (uint32_t i = 0; i < static_cast<uint32_t>(tris.size()); ++i)
            triIndices[i] = i;
        if (!tris.empty())
        {
            nodes.reserve(tris.size() * 2u);
            buildNode(0, static_cast<uint32_t>(tris.size()));
        }
    }

    static bool intersectAabb(const BvhNode &n, const Vec3 &ro, const Vec3 &invDir, float maxT, float &outTMin)
    {
        const float tx1 = (n.minX - ro.x) * invDir.x;
        const float tx2 = (n.maxX - ro.x) * invDir.x;
        float tmin = std::min(tx1, tx2);
        float tmax = std::max(tx1, tx2);

        const float ty1 = (n.minY - ro.y) * invDir.y;
        const float ty2 = (n.maxY - ro.y) * invDir.y;
        tmin = std::max(tmin, std::min(ty1, ty2));
        tmax = std::min(tmax, std::max(ty1, ty2));

        const float tz1 = (n.minZ - ro.z) * invDir.z;
        const float tz2 = (n.maxZ - ro.z) * invDir.z;
        tmin = std::max(tmin, std::min(tz1, tz2));
        tmax = std::min(tmax, std::max(tz1, tz2));

        outTMin = tmin;
        return tmax >= std::max(tmin, 0.0f) && tmin < maxT;
    }

    static bool intersectTri(const BakeTri &tri, const Vec3 &ro, const Vec3 &rd, float maxT,
                             float &outT, float &outU, float &outV)
    {
        const Vec3 pvec = cross3(rd, tri.e2);
        const float det = dot3(tri.e1, pvec);
        if (std::fabs(det) < 1e-8f) // double-sided
            return false;
        const float invDet = 1.0f / det;
        const Vec3 tvec = ro - tri.v0;
        const float u = dot3(tvec, pvec) * invDet;
        if (u < 0.0f || u > 1.0f)
            return false;
        const Vec3 qvec = cross3(tvec, tri.e1);
        const float v = dot3(rd, qvec) * invDet;
        if (v < 0.0f || u + v > 1.0f)
            return false;
        const float t = dot3(tri.e2, qvec) * invDet;
        if (t <= 1e-3f || t >= maxT)
            return false;
        outT = t;
        outU = u;
        outV = v;
        return true;
    }

    bool closestHit(const Vec3 &ro, const Vec3 &rd, float &bestT, uint32_t &bestTri, float &bestU, float &bestV) const
    {
        if (nodes.empty())
            return false;
        const Vec3 invDir{
            std::fabs(rd.x) > 1e-8f ? 1.0f / rd.x : 1e30f,
            std::fabs(rd.y) > 1e-8f ? 1.0f / rd.y : 1e30f,
            std::fabs(rd.z) > 1e-8f ? 1.0f / rd.z : 1e30f};

        bestT = 1e30f;
        bestTri = UINT32_MAX;

        uint32_t stack[64];
        int sp = 0;
        float rootT = 0.0f;
        if (intersectAabb(nodes[0], ro, invDir, bestT, rootT))
            stack[sp++] = 0u;

        while (sp > 0)
        {
            const BvhNode &node = nodes[stack[--sp]];
            if (node.triCount > 0u)
            {
                for (uint32_t i = 0; i < node.triCount; ++i)
                {
                    const uint32_t ti = triIndices[node.leftOrFirst + i];
                    float t, u, v;
                    if (intersectTri(tris[ti], ro, rd, bestT, t, u, v))
                    {
                        bestT = t;
                        bestTri = ti;
                        bestU = u;
                        bestV = v;
                    }
                }
            }
            else
            {
                float tL = 0.0f, tR = 0.0f;
                const bool hitL = intersectAabb(nodes[node.leftOrFirst], ro, invDir, bestT, tL);
                const bool hitR = intersectAabb(nodes[node.right], ro, invDir, bestT, tR);
                if (hitL && hitR)
                {
                    if (tL < tR)
                    {
                        if (sp < 64) stack[sp++] = node.right;
                        if (sp < 64) stack[sp++] = node.leftOrFirst;
                    }
                    else
                    {
                        if (sp < 64) stack[sp++] = node.leftOrFirst;
                        if (sp < 64) stack[sp++] = node.right;
                    }
                }
                else if (hitL)
                {
                    if (sp < 64) stack[sp++] = node.leftOrFirst;
                }
                else if (hitR)
                {
                    if (sp < 64) stack[sp++] = node.right;
                }
            }
        }
        return bestTri != UINT32_MAX;
    }

    bool anyHit(const Vec3 &ro, const Vec3 &rd) const
    {
        if (nodes.empty())
            return false;
        const Vec3 invDir{
            std::fabs(rd.x) > 1e-8f ? 1.0f / rd.x : 1e30f,
            std::fabs(rd.y) > 1e-8f ? 1.0f / rd.y : 1e30f,
            std::fabs(rd.z) > 1e-8f ? 1.0f / rd.z : 1e30f};

        uint32_t stack[64];
        int sp = 0;
        float rootT = 0.0f;
        if (intersectAabb(nodes[0], ro, invDir, 1e30f, rootT))
            stack[sp++] = 0u;

        while (sp > 0)
        {
            const BvhNode &node = nodes[stack[--sp]];
            if (node.triCount > 0u)
            {
                for (uint32_t i = 0; i < node.triCount; ++i)
                {
                    const uint32_t ti = triIndices[node.leftOrFirst + i];
                    float t, u, v;
                    if (intersectTri(tris[ti], ro, rd, 1e30f, t, u, v))
                        return true;
                }
            }
            else
            {
                float tL = 0.0f, tR = 0.0f;
                if (intersectAabb(nodes[node.leftOrFirst], ro, invDir, 1e30f, tL) && sp < 64)
                    stack[sp++] = node.leftOrFirst;
                if (intersectAabb(nodes[node.right], ro, invDir, 1e30f, tR) && sp < 64)
                    stack[sp++] = node.right;
            }
        }
        return false;
    }
};

struct BakeJob
{
    uint64_t id = 0;
    const char *reason = "first"; // FEAT-BOUNCE2
    std::string stage;
    std::shared_ptr<const RdScenery> scn;
    Vec3 sunDir{0.0f, 1.0f, 0.0f};
    Vec3 sunColor{1.0f, 1.0f, 1.0f};
};

struct BounceState
{
    std::mutex ctrlMutex;
    std::condition_variable cv;
    bool stop = false;
    bool started = false;
    bool hasPending = false;
    BakeJob pending{};
    std::thread worker;

    std::atomic<uint64_t> activeJobId{0};
    std::atomic<uint64_t> generation{0};

    std::mutex pubMutex;
    std::shared_ptr<const RdBounceGrid> published;

    // Render-thread tracking state
    std::string curStage;
    uint64_t targetLayoutHash = 0;
    Vec3 targetSunDir{0.0f, 1.0f, 0.0f};
    bool hasTargetSun = false;

    ~BounceState()
    {
        ps2xBounceShutdown();
    }
};

BounceState s_bounce;

void setBelowNormalThreadPriority()
{
#ifdef _WIN32
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#endif
}

std::vector<Vec3> makeSphereRays()
{
    std::vector<Vec3> dirs(kRaysPerProbe);
    const float goldenAngle = 2.39996322972865332f;
    for (uint32_t k = 0; k < kRaysPerProbe; ++k)
    {
        const float y = 1.0f - (2.0f * (static_cast<float>(k) + 0.5f)) / static_cast<float>(kRaysPerProbe);
        const float r = std::sqrt(std::max(0.0f, 1.0f - y * y));
        const float phi = static_cast<float>(k) * goldenAngle;
        dirs[k] = {std::cos(phi) * r, y, std::sin(phi) * r};
    }
    return dirs;
}

bool bounceCacheEnabled() // FEAT-T102
{
    static const bool s_on = []() {
        const char *e = std::getenv("PS2X_ENH_CACHE");
        return !(e && std::strcmp(e, "0") == 0);
    }();
    return s_on;
}

struct BounceCacheKey128
{
    uint64_t lo = 0xcbf29ce484222325ull;
    uint64_t hi = 0x9e3779b97f4a7c15ull;

    void feedBytes(const void *data, size_t len)
    {
        const uint8_t *p = static_cast<const uint8_t *>(data);
        size_t i = 0;
        while (i + 8u <= len)
        {
            uint64_t v = 0;
            std::memcpy(&v, p + i, 8u);
            lo ^= v;
            lo *= 0x100000001b3ull;
            hi ^= v + 0x9e3779b97f4a7c15ull + (hi << 6) + (hi >> 2);
            hi *= 0xbf58476d1ce4e5b9ull;
            i += 8u;
        }
        while (i < len)
        {
            lo ^= p[i];
            lo *= 0x100000001b3ull;
            hi ^= static_cast<uint64_t>(p[i]) + 0x9e3779b97f4a7c15ull + (hi << 6) + (hi >> 2);
            hi *= 0xbf58476d1ce4e5b9ull;
            ++i;
        }
    }
    template <typename T>
    void feedVal(const T &v)
    {
        feedBytes(&v, sizeof(T));
    }
    void feedStr(const std::string &s)
    {
        const uint64_t n = s.size();
        feedVal(n);
        if (n > 0u)
            feedBytes(s.data(), n);
    }
};

uint64_t bounceHashPayload(const void *data, size_t len)
{
    BounceCacheKey128 h;
    h.feedBytes(data, len);
    return h.lo ^ (h.hi * 0x9e3779b97f4a7c15ull);
}

struct BounceCacheHeader
{
    uint32_t magic = 0x31434E42u; // 'BNC1'
    uint32_t version = 2u;
    uint64_t keyLo = 0;
    uint64_t keyHi = 0;
    float origin[3] = {0.0f, 0.0f, 0.0f};
    float cell = 0.0f;
    uint32_t nx = 0;
    uint32_t ny = 0;
    uint32_t nz = 0;
    uint32_t reserved = 0;
    uint64_t probeFloats = 0;
    uint64_t payloadHash = 0;
};

BounceCacheKey128 computeBounceCacheKey(const BakeJob &job, const RdLampSnapshot &cloneSnap)
{
    constexpr uint32_t kBounceCacheVersion = 2u;
    BounceCacheKey128 key;
    key.feedVal(kBounceCacheVersion);
    key.feedVal(kMaxProbes);
    key.feedVal(kBaseCell);
    key.feedVal(kRaysPerProbe);
    key.feedVal(kLeafMaxTris);
    key.feedVal(kShadowEps);
    key.feedStr(job.stage);
    key.feedVal(job.sunDir);
    key.feedVal(job.sunColor);
    const uint64_t nPieces = job.scn->pieces.size();
    key.feedVal(nPieces);
    for (const RdSceneryPiece &pc : job.scn->pieces)
    {
        key.feedVal(pc.noShadowCast);
        if (pc.noShadowCast)
            continue;
        const uint64_t np = pc.positions.size();
        key.feedVal(np);
        if (np > 0u)
            key.feedBytes(pc.positions.data(), np * sizeof(float));
        const uint64_t ni = pc.indices.size();
        key.feedVal(ni);
        if (ni > 0u)
            key.feedBytes(pc.indices.data(), ni * sizeof(uint32_t));
        const uint64_t nuv = pc.uvs.size();
        key.feedVal(nuv);
        if (nuv > 0u)
            key.feedBytes(pc.uvs.data(), nuv * sizeof(float));
        const uint64_t ntt = pc.triTex.size();
        key.feedVal(ntt);
        if (ntt > 0u)
            key.feedBytes(pc.triTex.data(), ntt * sizeof(int16_t));
    }
    const uint64_t nTex = job.scn->textures.size();
    key.feedVal(nTex);
    for (const std::shared_ptr<const RdSceneryTexture> &texPtr : job.scn->textures)
    {
        const uint8_t hasTex = texPtr ? 1u : 0u;
        key.feedVal(hasTex);
        if (texPtr)
        {
            key.feedVal(texPtr->width);
            key.feedVal(texPtr->height);
            const uint64_t nRgb = texPtr->rgb.size();
            key.feedVal(nRgb);
            if (nRgb > 0u)
                key.feedBytes(texPtr->rgb.data(), nRgb);
        }
    }
    const uint64_t nClones = cloneSnap.clones.size();
    key.feedVal(nClones);
    for (const RdClone &cl : cloneSnap.clones)
    {
        key.feedStr(cl.source);
        key.feedBytes(cl.pos, sizeof(cl.pos));
        key.feedVal(cl.yaw);
        key.feedVal(cl.scale);
    }
    return key;
}

std::shared_ptr<RdBounceGrid> tryLoadBounceCache(const std::filesystem::path &path, const BounceCacheKey128 &key)
{
    std::ifstream ifs(path, std::ios::binary | std::ios::ate);
    if (!ifs.is_open())
        return nullptr;
    const std::streamoff fileSize = ifs.tellg();
    if (fileSize < static_cast<std::streamoff>(sizeof(BounceCacheHeader)))
        return nullptr;
    ifs.seekg(0, std::ios::beg);
    BounceCacheHeader hdr{};
    if (!ifs.read(reinterpret_cast<char *>(&hdr), sizeof(hdr)))
        return nullptr;
    if (hdr.magic != 0x31434E42u || hdr.version != 2u ||
        hdr.keyLo != key.lo || hdr.keyHi != key.hi)
        return nullptr;
    if (hdr.nx == 0u || hdr.ny == 0u || hdr.nz == 0u)
        return nullptr;
    const uint64_t totalProbes = static_cast<uint64_t>(hdr.nx) * hdr.ny * hdr.nz;
    if (totalProbes > kMaxProbes || hdr.probeFloats != totalProbes * 24ull)
        return nullptr;
    const uint64_t expectedBytes = sizeof(BounceCacheHeader) + hdr.probeFloats * sizeof(float);
    if (static_cast<uint64_t>(fileSize) != expectedBytes)
        return nullptr;
    if (!std::isfinite(hdr.cell) || hdr.cell <= 0.0f ||
        !std::isfinite(hdr.origin[0]) || !std::isfinite(hdr.origin[1]) || !std::isfinite(hdr.origin[2]))
        return nullptr;

    auto grid = std::make_shared<RdBounceGrid>();
    grid->origin[0] = hdr.origin[0];
    grid->origin[1] = hdr.origin[1];
    grid->origin[2] = hdr.origin[2];
    grid->cell = hdr.cell;
    grid->nx = hdr.nx;
    grid->ny = hdr.ny;
    grid->nz = hdr.nz;
    grid->probes.resize(static_cast<size_t>(hdr.probeFloats));
    if (!ifs.read(reinterpret_cast<char *>(grid->probes.data()),
                  static_cast<std::streamsize>(grid->probes.size() * sizeof(float))))
        return nullptr;
    if (bounceHashPayload(grid->probes.data(), grid->probes.size() * sizeof(float)) != hdr.payloadHash)
        return nullptr;
    return grid;
}

std::shared_ptr<const RdBounceGrid> runBakeJob(const BakeJob &job)
{
    const auto t0 = std::chrono::steady_clock::now();
    if (!job.scn)
        return nullptr;

    const RdLampSnapshot cloneSnap = ps2xLampsSnapshot(); // FEAT-T5 FEAT-T102
    const bool useCache = bounceCacheEnabled();
    BounceCacheKey128 cacheKey{};
    std::filesystem::path cachePath;
    if (useCache)
    {
        cacheKey = computeBounceCacheKey(job, cloneSnap);
        char fname[64];
        std::snprintf(fname, sizeof(fname), "bounce_%016llx%016llx.bin",
                      static_cast<unsigned long long>(cacheKey.lo),
                      static_cast<unsigned long long>(cacheKey.hi));
        cachePath = std::filesystem::path("cache") / "enh" / fname;
        std::shared_ptr<RdBounceGrid> cached = tryLoadBounceCache(cachePath, cacheKey);
        const double cacheMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        if (cached)
        {
            const size_t nProbes = static_cast<size_t>(cached->nx) * cached->ny * cached->nz;
            ps2xSafeLog("[cache] bounce hit key=%016llx%016llx probes=%zu ms=%.1f\n",
                        static_cast<unsigned long long>(cacheKey.lo),
                        static_cast<unsigned long long>(cacheKey.hi),
                        nProbes, cacheMs);
            return cached;
        }
        ps2xSafeLog("[cache] bounce miss key=%016llx%016llx reason=%s ms=%.1f\n",
                    static_cast<unsigned long long>(cacheKey.lo),
                    static_cast<unsigned long long>(cacheKey.hi),
                    job.reason ? job.reason : "-", cacheMs);
    }

    Bvh bvh;
    std::vector<float> xs, ys, zs;
    size_t estTris = 0;
    for (const RdSceneryPiece &pc : job.scn->pieces)
    {
        if (!pc.noShadowCast)
            estTris += pc.indices.size() / 3u;
    }
    bvh.tris.reserve(estTris);
    xs.reserve(estTris);
    ys.reserve(estTris);
    zs.reserve(estTris);

    for (const RdSceneryPiece &pc : job.scn->pieces)
    {
        if (pc.noShadowCast)
            continue;
        const size_t nv = pc.positions.size() / 3u;
        const size_t ni = pc.indices.size();
        for (size_t ii = 0; ii + 2u < ni; ii += 3u)
        {
            const uint32_t i0 = pc.indices[ii + 0u];
            const uint32_t i1 = pc.indices[ii + 1u];
            const uint32_t i2 = pc.indices[ii + 2u];
            if (i0 >= nv || i1 >= nv || i2 >= nv)
                continue;

            const Vec3 v0{pc.positions[i0 * 3u + 0u], pc.positions[i0 * 3u + 1u], pc.positions[i0 * 3u + 2u]};
            const Vec3 v1{pc.positions[i1 * 3u + 0u], pc.positions[i1 * 3u + 1u], pc.positions[i1 * 3u + 2u]};
            const Vec3 v2{pc.positions[i2 * 3u + 0u], pc.positions[i2 * 3u + 1u], pc.positions[i2 * 3u + 2u]};
            const Vec3 e1 = v1 - v0;
            const Vec3 e2 = v2 - v0;
            const Vec3 cr = cross3(e1, e2);
            const float len2 = dot3(cr, cr);
            if (len2 < 1e-10f)
                continue;

            BakeTri tri;
            tri.v0 = v0;
            tri.e1 = e1;
            tri.e2 = e2;
            tri.normal = cr * (1.0f / std::sqrt(len2));
            tri.centroid = (v0 + v1 + v2) * (1.0f / 3.0f);
            tri.bmin = {std::min({v0.x, v1.x, v2.x}), std::min({v0.y, v1.y, v2.y}), std::min({v0.z, v1.z, v2.z})};
            tri.bmax = {std::max({v0.x, v1.x, v2.x}), std::max({v0.y, v1.y, v2.y}), std::max({v0.z, v1.z, v2.z})};

            const size_t triIdx = ii / 3u;
            if (triIdx < pc.triTex.size() && pc.triTex[triIdx] >= 0 &&
                static_cast<size_t>(pc.triTex[triIdx]) < job.scn->textures.size() &&
                triIdx * 6u + 5u < pc.uvs.size())
            {
                tri.tex = job.scn->textures[pc.triTex[triIdx]].get();
                tri.u0 = pc.uvs[triIdx * 6u + 0u];
                tri.v0t = pc.uvs[triIdx * 6u + 1u];
                tri.du1 = pc.uvs[triIdx * 6u + 2u] - tri.u0;
                tri.dv1 = pc.uvs[triIdx * 6u + 3u] - tri.v0t;
                tri.du2 = pc.uvs[triIdx * 6u + 4u] - tri.u0;
                tri.dv2 = pc.uvs[triIdx * 6u + 5u] - tri.v0t;
            }

            xs.push_back(tri.centroid.x);
            ys.push_back(tri.centroid.y);
            zs.push_back(tri.centroid.z);
            bvh.tris.push_back(tri);
        }
    }
    { // FEAT-T5: include cloned scenery pieces in bounce probe grid BVH
        for (const RdClone &cl : cloneSnap.clones)
        {
            size_t pi = 0;
            if (!ps2xSceneryFindPieceIndex(cl.source, pi) || pi >= job.scn->pieces.size())
                continue;
            const RdSceneryPiece &pc = job.scn->pieces[pi];
            if (pc.noShadowCast) continue;
            const size_t nv = pc.positions.size() / 3u;
            if (nv == 0u) continue;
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
            const float pivX = 0.5f * (mnX + mxX), pivY = mnY, pivZ = 0.5f * (mnZ + mxZ);
            const float yawRad = cl.yaw * (3.14159265358979323846f / 180.0f);
            const float c = std::cos(yawRad) * cl.scale;
            const float s = std::sin(yawRad) * cl.scale;
            const float sc = cl.scale;
            auto xform = [&](const float *p) -> Vec3 {
                const float lx = p[0] - pivX, ly = p[1] - pivY, lz = p[2] - pivZ;
                return Vec3{cl.pos[0] + c * lx + s * lz, cl.pos[1] + sc * ly, cl.pos[2] - s * lx + c * lz};
            };
            const size_t ni = pc.indices.size();
            for (size_t ii = 0; ii + 2u < ni; ii += 3u)
            {
                const uint32_t i0 = pc.indices[ii + 0u], i1 = pc.indices[ii + 1u], i2 = pc.indices[ii + 2u];
                if (i0 >= nv || i1 >= nv || i2 >= nv) continue;
                const Vec3 v0 = xform(&pc.positions[i0 * 3u]);
                const Vec3 v1 = xform(&pc.positions[i1 * 3u]);
                const Vec3 v2 = xform(&pc.positions[i2 * 3u]);
                const Vec3 e1 = v1 - v0, e2 = v2 - v0;
                const Vec3 cr = cross3(e1, e2);
                const float len2 = dot3(cr, cr);
                if (len2 < 1e-10f) continue;
                BakeTri tri;
                tri.v0 = v0; tri.e1 = e1; tri.e2 = e2;
                tri.normal = cr * (1.0f / std::sqrt(len2));
                tri.centroid = (v0 + v1 + v2) * (1.0f / 3.0f);
                tri.bmin = {std::min({v0.x, v1.x, v2.x}), std::min({v0.y, v1.y, v2.y}), std::min({v0.z, v1.z, v2.z})};
                tri.bmax = {std::max({v0.x, v1.x, v2.x}), std::max({v0.y, v1.y, v2.y}), std::max({v0.z, v1.z, v2.z})};
                const size_t triIdx = ii / 3u;
                if (triIdx < pc.triTex.size() && pc.triTex[triIdx] >= 0 &&
                    static_cast<size_t>(pc.triTex[triIdx]) < job.scn->textures.size() &&
                    triIdx * 6u + 5u < pc.uvs.size())
                {
                    tri.tex = job.scn->textures[pc.triTex[triIdx]].get();
                    tri.u0 = pc.uvs[triIdx * 6u + 0u]; tri.v0t = pc.uvs[triIdx * 6u + 1u];
                    tri.du1 = pc.uvs[triIdx * 6u + 2u] - tri.u0; tri.dv1 = pc.uvs[triIdx * 6u + 3u] - tri.v0t;
                    tri.du2 = pc.uvs[triIdx * 6u + 4u] - tri.u0; tri.dv2 = pc.uvs[triIdx * 6u + 5u] - tri.v0t;
                }
                xs.push_back(tri.centroid.x); ys.push_back(tri.centroid.y); zs.push_back(tri.centroid.z);
                bvh.tris.push_back(tri);
            }
        }
    }

    if (bvh.tris.empty())
        return nullptr;

    if (s_bounce.stop || s_bounce.activeJobId.load(std::memory_order_relaxed) != job.id)
        return nullptr;

    bvh.build();

    // Trim 1% outliers (0.5% each end) along each axis
    auto trimmedRange = [](std::vector<float> &vals, float &outMin, float &outMax) {
        const size_t n = vals.size();
        const size_t lo = n / 200u;
        const size_t hi = (n > 0u) ? (n - 1u - n / 200u) : 0u;
        std::nth_element(vals.begin(), vals.begin() + lo, vals.end());
        outMin = vals[lo];
        std::nth_element(vals.begin() + lo, vals.begin() + hi, vals.end());
        outMax = vals[hi];
    };

    float minX = 0, maxX = 0, minY = 0, maxY = 0, minZ = 0, maxZ = 0;
    trimmedRange(xs, minX, maxX);
    trimmedRange(ys, minY, maxY);
    trimmedRange(zs, minZ, maxZ);

    float cell = kBaseCell;
    auto calcCount = [](float lo, float hi, float c) -> uint32_t {
        const float span = std::max(0.0f, hi - lo);
        return std::max<uint32_t>(1u, static_cast<uint32_t>(std::ceil(span / c)) + 1u);
    };
    uint32_t nx = calcCount(minX, maxX, cell);
    uint32_t ny = calcCount(minY, maxY, cell);
    uint32_t nz = calcCount(minZ, maxZ, cell);
    while (static_cast<uint64_t>(nx) * ny * nz > kMaxProbes)
    {
        cell *= 1.05f;
        nx = calcCount(minX, maxX, cell);
        ny = calcCount(minY, maxY, cell);
        nz = calcCount(minZ, maxZ, cell);
    }

    auto grid = std::make_shared<RdBounceGrid>();
    grid->origin[0] = minX;
    grid->origin[1] = minY;
    grid->origin[2] = minZ;
    grid->cell = cell;
    grid->nx = nx;
    grid->ny = ny;
    grid->nz = nz;
    const size_t totalProbes = static_cast<size_t>(nx) * ny * nz;
    grid->probes.assign(totalProbes * 6u * 4u, 0.0f);

    static const std::vector<Vec3> s_rays = makeSphereRays();
    static const Vec3 kAxes[6] = {
        {1.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f}, {0.0f, -1.0f, 0.0f},
        {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, -1.0f}};
    const Vec3 skyTerm{0.15f, 0.20f, 0.28f};

    const unsigned hc = std::thread::hardware_concurrency();
    const unsigned avail = (hc > 2u) ? (hc - 2u) : 1u;
    const unsigned numThreads = std::clamp(avail, 1u, 8u);
    const size_t workerCount = std::min<size_t>(numThreads, std::max<size_t>(1u, totalProbes));

    std::atomic<size_t> nextProbe{0};
    std::atomic<bool> cancelled{false};
    std::atomic<size_t> raysTraced{0};

    auto bakeWorker = [&](bool isHelper) {
        if (isHelper)
            setBelowNormalThreadPriority();
        size_t localRays = 0;
        constexpr size_t kChunk = 64u;
        for (;;)
        {
            if (s_bounce.stop || s_bounce.activeJobId.load(std::memory_order_relaxed) != job.id ||
                cancelled.load(std::memory_order_relaxed))
            {
                cancelled.store(true, std::memory_order_relaxed);
                break;
            }
            const size_t start = nextProbe.fetch_add(kChunk, std::memory_order_relaxed);
            if (start >= totalProbes)
                break;
            const size_t end = std::min(start + kChunk, totalProbes);
            for (size_t pIdx = start; pIdx < end; ++pIdx)
            {
                const uint32_t ix = static_cast<uint32_t>(pIdx % nx);
                const uint32_t rem = static_cast<uint32_t>(pIdx / nx);
                const uint32_t iy = rem % ny;
                const uint32_t iz = rem / ny;

                const Vec3 probePos{
                    minX + static_cast<float>(ix) * cell,
                    minY + static_cast<float>(iy) * cell,
                    minZ + static_cast<float>(iz) * cell};

                Vec3 rgbSum[6]{};
                float skySum[6]{};
                float wSum[6]{};

                for (uint32_t r = 0; r < kRaysPerProbe; ++r)
                {
                    const Vec3 &rd = s_rays[r];
                    float hitT = 0.0f, bu = 0.0f, bv = 0.0f;
                    uint32_t triIdx = UINT32_MAX;
                    const bool hit = bvh.closestHit(probePos, rd, hitT, triIdx, bu, bv);
                    ++localRays;

                    Vec3 rad{0.0f, 0.0f, 0.0f};
                    if (hit)
                    {
                        const BakeTri &tri = bvh.tris[triIdx];
                        Vec3 albedo{0.5f, 0.5f, 0.5f};
                        if (tri.tex)
                        {
                            const float u = tri.u0 + bu * tri.du1 + bv * tri.du2;
                            const float v = tri.v0t + bu * tri.dv1 + bv * tri.dv2;
                            float texRgb[3];
                            sampleSceneryTextureLinear(*tri.tex, u, v, texRgb);
                            albedo = {texRgb[0], texRgb[1], texRgb[2]};
                        }

                        // Double-sided: use the normal facing the incoming ray
                        const Vec3 nSide = (dot3(tri.normal, rd) < 0.0f) ? tri.normal : (tri.normal * -1.0f);
                        const float ndotl = std::max(0.0f, dot3(nSide, job.sunDir));
                        float vis = 0.0f;
                        if (ndotl > 0.0f)
                        {
                            const Vec3 hitPos = probePos + rd * hitT + nSide * kShadowEps;
                            vis = bvh.anyHit(hitPos, job.sunDir) ? 0.0f : 1.0f;
                            ++localRays;
                        }
                        const Vec3 irr = job.sunColor * (ndotl * vis) + skyTerm;
                        rad = albedo * irr;
                    }

                    for (int d = 0; d < 6; ++d)
                    {
                        const float w = dot3(rd, kAxes[d]);
                        if (w > 0.0f)
                        {
                            wSum[d] += w;
                            if (hit)
                                rgbSum[d] = rgbSum[d] + rad * w;
                            else
                                skySum[d] += w;
                        }
                    }
                }

                float *outProbe = &grid->probes[pIdx * 6u * 4u];
                for (int d = 0; d < 6; ++d)
                {
                    if (wSum[d] > 1e-6f)
                    {
                        const float invW = 1.0f / wSum[d];
                        outProbe[d * 4 + 0] = rgbSum[d].x * invW;
                        outProbe[d * 4 + 1] = rgbSum[d].y * invW;
                        outProbe[d * 4 + 2] = rgbSum[d].z * invW;
                        outProbe[d * 4 + 3] = skySum[d] * invW;
                    }
                }
            }
        }
        raysTraced.fetch_add(localRays, std::memory_order_relaxed);
    };

    std::vector<std::thread> helpers;
    if (workerCount > 1u)
    {
        helpers.reserve(workerCount - 1u);
        for (size_t t = 1u; t < workerCount; ++t)
            helpers.emplace_back(bakeWorker, true);
    }
    bakeWorker(false);
    for (std::thread &th : helpers)
    {
        if (th.joinable())
            th.join();
    }
    if (cancelled.load(std::memory_order_relaxed) ||
        s_bounce.stop || s_bounce.activeJobId.load(std::memory_order_relaxed) != job.id)
        return nullptr;

    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    ps2xSafeLog("[bounce] probes=%zu tris=%zu rays=%zu ms=%.0f reason=%s\n",
                totalProbes, bvh.tris.size(), raysTraced.load(std::memory_order_relaxed), ms, job.reason); // FEAT-BOUNCE2

    if (useCache) // FEAT-T102
    {
        const auto tw0 = std::chrono::steady_clock::now();
        std::error_code ec;
        std::filesystem::create_directories(cachePath.parent_path(), ec);
        if (!ec)
        {
            std::filesystem::path tmpPath = cachePath;
            tmpPath += ".tmp." + std::to_string(job.id);
            BounceCacheHeader hdr{};
            hdr.keyLo = cacheKey.lo;
            hdr.keyHi = cacheKey.hi;
            hdr.origin[0] = grid->origin[0];
            hdr.origin[1] = grid->origin[1];
            hdr.origin[2] = grid->origin[2];
            hdr.cell = grid->cell;
            hdr.nx = grid->nx;
            hdr.ny = grid->ny;
            hdr.nz = grid->nz;
            hdr.probeFloats = static_cast<uint64_t>(grid->probes.size());
            const size_t payloadBytes = grid->probes.size() * sizeof(float);
            hdr.payloadHash = bounceHashPayload(grid->probes.data(), payloadBytes);
            bool writeOk = false;
            {
                std::ofstream ofs(tmpPath, std::ios::binary | std::ios::trunc);
                if (ofs.is_open())
                {
                    ofs.write(reinterpret_cast<const char *>(&hdr), sizeof(hdr));
                    ofs.write(reinterpret_cast<const char *>(grid->probes.data()),
                              static_cast<std::streamsize>(payloadBytes));
                    ofs.flush();
                    writeOk = ofs.good();
                }
            }
            if (writeOk)
            {
                std::filesystem::rename(tmpPath, cachePath, ec);
                if (!ec)
                {
                    const double wMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tw0).count();
                    ps2xSafeLog("[cache] bounce write key=%016llx%016llx bytes=%zu ms=%.1f\n",
                                static_cast<unsigned long long>(cacheKey.lo),
                                static_cast<unsigned long long>(cacheKey.hi),
                                sizeof(hdr) + payloadBytes, wMs);
                }
                else
                {
                    std::filesystem::remove(tmpPath, ec);
                }
            }
            else
            {
                std::filesystem::remove(tmpPath, ec);
            }
        }
    }
    return grid;
}

void workerLoop()
{
    setBelowNormalThreadPriority();
    for (;;)
    {
        BakeJob job;
        {
            std::unique_lock<std::mutex> lock(s_bounce.ctrlMutex);
            s_bounce.cv.wait(lock, [] { return s_bounce.stop || s_bounce.hasPending; });
            if (s_bounce.stop)
                return;
            job = std::move(s_bounce.pending);
            s_bounce.hasPending = false;
        }

        std::shared_ptr<const RdBounceGrid> result = runBakeJob(job);
        if (!result)
            continue;

        if (s_bounce.stop || s_bounce.activeJobId.load(std::memory_order_relaxed) != job.id)
            continue;

        auto mutableResult = std::const_pointer_cast<RdBounceGrid>(result);
        mutableResult->generation = s_bounce.generation.fetch_add(1u, std::memory_order_relaxed) + 1u;
        const size_t totalProbesPub = mutableResult->nx * mutableResult->ny * mutableResult->nz;
        bool publishedNow = false;
        {
            std::lock_guard<std::mutex> lock(s_bounce.pubMutex);
            if (!s_bounce.stop && s_bounce.activeJobId.load(std::memory_order_relaxed) == job.id)
            {
                s_bounce.published = std::move(mutableResult);
                publishedNow = true;
            }
        }
        if (publishedNow && ps2xReadyLogEnabled())
        {
            static uint64_t s_readyBounceSeq = 0;
            const uint64_t rseq = ps2xReadyStageSeq();
            if (rseq != 0 && rseq != s_readyBounceSeq)
            {
                s_readyBounceSeq = rseq;
                ps2xReadyLog(job.stage.c_str(), "ready", "item=bounce probes=%zu reason=%s",
                             totalProbesPub, job.reason ? job.reason : "-");
            }
        }
    }
}

} // namespace

void ps2xBounceUpdate(bool wanted,
                      const std::string &stage,
                      const std::shared_ptr<const RdScenery> &scn,
                      const float sunDir[3],
                      const float sunColor[3])
{
    if (stage != s_bounce.curStage)
    {
        s_bounce.curStage = stage;
        s_bounce.targetLayoutHash = 0;
        s_bounce.hasTargetSun = false;
        s_bounce.activeJobId.fetch_add(1u, std::memory_order_relaxed);
        {
            std::lock_guard<std::mutex> lock(s_bounce.pubMutex);
            s_bounce.published.reset();
        }
    }

    if (!wanted || stage.empty() || !scn || scn->pieces.empty())
    {
        if (!wanted)
        {
            // Cancel any in-flight job if neither bounce.on nor debug view is active.
            s_bounce.activeJobId.fetch_add(1u, std::memory_order_relaxed);
            s_bounce.targetLayoutHash = 0;
            s_bounce.hasTargetSun = false;
        }
        return;
    }

    const Vec3 normSun = normalize3({sunDir[0], sunDir[1], sunDir[2]});
    const bool firstBake = (s_bounce.targetLayoutHash == 0);
    const bool layoutChanged = (scn->layoutHash != s_bounce.targetLayoutHash) || firstBake;
    const bool sunChanged = !s_bounce.hasTargetSun || (dot3(normSun, s_bounce.targetSunDir) < kSunTurnCosThreshold);
    if (!layoutChanged && !sunChanged)
        return;

    const char *reason = firstBake ? "first" : (layoutChanged ? "layout" : "sun"); // FEAT-BOUNCE2
    s_bounce.targetLayoutHash = scn->layoutHash;
    s_bounce.targetSunDir = normSun;
    s_bounce.hasTargetSun = true;

    const uint64_t newId = s_bounce.activeJobId.fetch_add(1u, std::memory_order_relaxed) + 1u;
    {
        std::lock_guard<std::mutex> lock(s_bounce.ctrlMutex);
        if (!s_bounce.started && !s_bounce.stop)
        {
            s_bounce.started = true;
            s_bounce.worker = std::thread(workerLoop);
        }
        s_bounce.pending.id = newId;
        s_bounce.pending.reason = reason; // FEAT-BOUNCE2
        s_bounce.pending.stage = stage;
        s_bounce.pending.scn = scn;
        s_bounce.pending.sunDir = normSun;
        s_bounce.pending.sunColor = {sunColor[0], sunColor[1], sunColor[2]};
        s_bounce.hasPending = true;
    }
    s_bounce.cv.notify_one();
}

std::shared_ptr<const RdBounceGrid> ps2xBounceCurrent()
{
    std::lock_guard<std::mutex> lock(s_bounce.pubMutex);
    return s_bounce.published;
}

void ps2xBounceShutdown()
{
    std::thread toJoin;
    {
        std::lock_guard<std::mutex> lock(s_bounce.ctrlMutex);
        s_bounce.stop = true;
        s_bounce.hasPending = false;
        s_bounce.pending.scn.reset();
        s_bounce.activeJobId.fetch_add(1u, std::memory_order_relaxed);
        if (s_bounce.worker.joinable())
            toJoin = std::move(s_bounce.worker);
        s_bounce.started = false;
    }
    s_bounce.cv.notify_all();
    if (toJoin.joinable())
        toJoin.join();
    {
        std::lock_guard<std::mutex> lock(s_bounce.pubMutex);
        s_bounce.published.reset();
    }
}
