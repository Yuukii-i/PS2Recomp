#version 450
// FEAT-T42: 1024x1024 R32G32F ping-pong height-field bay wave solver

layout(location = 0) in vec2 vUv;
layout(location = 0) out vec2 oBay; // x = h_next, y = h_cur

layout(set = 0, binding = 0) uniform sampler2D uBayPrev;
layout(set = 0, binding = 1) uniform sampler2D uSeabed;
layout(set = 0, binding = 2) uniform sampler2D uWaterHeight;
layout(set = 0, binding = 3) uniform sampler2D uShoreDist;
layout(set = 0, binding = 4) uniform sampler2D uObstEnergy;

layout(push_constant) uniform BayPush {
    vec4 bounds;    // xy = minXZ, zw = spanXZ
    vec4 timeParam; // x = dt (1/60), y = simTime, z = windRad, w = swellSz
    vec4 waveParam; // x = swellSpd, y = farHScale, z = spread, w = groups
    vec4 gridParam; // x = simReflect, y = invSize (1/1024), z = dx, w = dz
    vec4 simParam;  // x = cMin, y = cMax, z = maxCfl (0.6), w = unused
} uPush;

vec2 hashGrad2(ivec2 i) // FEAT-T41 FEAT-T42
{
    uint h = uint(i.x) * 374761393u + uint(i.y) * 668265263u;
    h = (h ^ (h >> 13u)) * 1274126177u;
    h ^= (h >> 16u);
    float a = float(h & 0xFFFFu) * (6.28318530718 / 65536.0);
    return vec2(cos(a), sin(a));
}

float snoise2(vec2 p)
{
    const float K1 = 0.366025404;
    const float K2 = 0.211324865;
    vec2 i = floor(p + (p.x + p.y) * K1);
    vec2 a = p - i + (i.x + i.y) * K2;
    vec2 o = (a.x > a.y) ? vec2(1.0, 0.0) : vec2(0.0, 1.0);
    vec2 b = a - o + K2;
    vec2 c = a - 1.0 + 2.0 * K2;
    vec3 h = max(0.5 - vec3(dot(a, a), dot(b, b), dot(c, c)), 0.0);
    vec3 h4 = h * h * h * h;
    ivec2 ii = ivec2(i);
    ivec2 io = ivec2(o);
    vec3 n = h4 * vec3(dot(a, hashGrad2(ii)), dot(b, hashGrad2(ii + io)), dot(c, hashGrad2(ii + 1)));
    return dot(n, vec3(70.0));
}

float vnoise(vec2 p)
{
    const mat2 rot37 = mat2(0.7986355, 0.6018150, -0.6018150, 0.7986355);
    return clamp(0.5 + 0.32 * snoise2(p) + 0.16 * snoise2((rot37 * p) * 2.03 + vec2(17.3, -11.9)), 0.0, 1.0);
}

// Same analytic long waves as evalStylisedWaves for wavelengths >= ~8 grid cells
float evalAnalyticForcingH(vec2 xz)
{
    float hScale = uPush.waveParam.y;
    if (hScale <= 0.001)
        return 0.0;

    const float baseWl[16] = float[16](
        241.0, 193.0, 157.0, 127.0, 103.0, 83.0, 67.0, 53.0,
        43.0,  35.0,  29.0,  23.5,  19.3,  16.7, 14.9, 13.7);
    const float baseH[16] = float[16](
        1.35, 1.55, 1.65, 1.50, 1.30, 1.05, 0.85, 0.68,
        0.54, 0.42, 0.33, 0.26, 0.20, 0.16, 0.13, 0.10);
    const float angOff[16] = float[16](
         0.08, -0.34,  0.21, -0.41,  0.48, -0.26,  0.57, -0.63,
         0.39, -0.78,  0.85, -0.52,  0.94, -0.98,  0.72, -1.03);
    const float randPh[16] = float[16](
        0.41, 2.17, 4.83, 1.09, 3.65, 5.42, 0.88, 2.94,
        4.12, 1.55, 5.91, 3.18, 0.27, 4.67, 2.41, 5.13);

    float time = uPush.timeParam.y;
    float windRad = uPush.timeParam.z;
    float wlScale = max(uPush.timeParam.w, 0.25);
    float spdScale = max(uPush.waveParam.x, 0.0);
    float spread = clamp(uPush.waveParam.z, 0.0, 2.0);
    float groups = clamp(uPush.waveParam.w, 0.0, 2.0);
    float minCellWl = 8.0 * max(uPush.gridParam.z, uPush.gridParam.w);

    const mat2 rotWarp = mat2(0.74451, 0.66761, -0.66761, 0.74451);
    float warp = (vnoise(rotWarp * (xz * 0.0032) + vec2(time * 0.018, -time * 0.013)) - 0.5) * 2.6;

    const float bandWl[4] = float[4](190.0, 90.0, 42.0, 18.0);
    const float bandAngOff[4] = float[4](-0.82, -0.27, 0.31, 0.89);
    const float bandSpdMul[4] = float[4](0.38, 0.54, 0.71, 0.92);
    const float bandRot[4] = float[4](0.47, 1.19, 2.03, 2.81);
    float bandEnv[4];
    for (int b = 0; b < 4; ++b)
    {
        float bk = 6.2831853 / (bandWl[b] * wlScale);
        float cHalf = bandSpdMul[b] * sqrt(98.1 / bk) * spdScale;
        float bAng = windRad + bandAngOff[b] * mix(0.85, 1.35, spread * 0.5);
        vec2 bDir = vec2(cos(bAng), sin(bAng));
        float cr = cos(bandRot[b]);
        float sr = sin(bandRot[b]);
        mat2 bMat = mat2(cr, sr, -sr, cr);
        float uvScale = 0.28 / (bandWl[b] * wlScale);
        float n = vnoise(bMat * (xz * uvScale - bDir * (time * cHalf * uvScale)) + vec2(float(b) * 19.7, float(b) * 7.3));
        float g = smoothstep(0.12, 0.88, n) * 1.28 + 0.14;
        bandEnv[b] = mix(1.0, (groups <= 1.0) ? g : mix(g, pow(max(n, 0.0), 1.25) * 1.60, groups - 1.0), min(groups, 1.0));
    }

    float outH = 0.0;
    for (int i = 0; i < 16; ++i)
    {
        float wl = baseWl[i] * wlScale;
        if (wl < minCellWl)
            continue;
        float k = 6.2831853 / wl;
        float omega = sqrt(98.1 * k) * spdScale;
        float ang = windRad + angOff[i] * spread;
        vec2 dir = vec2(cos(ang), sin(ang));
        float grp = bandEnv[i >> 2];
        float amp = baseH[i] * hScale * grp;
        float ph = dot(dir, xz) * k + randPh[i] + warp * (0.55 + 0.08 * float(i)) - omega * time;
        outH += amp * sin(ph);
    }
    return clamp(outH, -10.0 * hScale, 12.0 * hScale);
}

void cellProps(ivec2 ij, ivec2 sz, out float depth, out float shoreD, out float rockReflect, out float calmDamp, out bool isWall)
{
    ij = clamp(ij, ivec2(0), sz - 1);
    float sbY = texelFetch(uSeabed, ij, 0).r;
    float wh = texelFetch(uWaterHeight, ij, 0).r;
    shoreD = texelFetch(uShoreDist, ij, 0).r;
    vec2 uv = (vec2(ij) + 0.5) / vec2(sz);
    vec4 obst = texture(uObstEnergy, uv);
    depth = max(wh - sbY, 0.0);

    bool isRock = obst.g > 0.25;
    bool isLand = (depth <= 0.15) || (shoreD <= 0.5);
    isWall = isRock || isLand;
    rockReflect = isRock ? clamp(0.60 * uPush.gridParam.x, 0.0, 0.92) : 0.08;
    calmDamp = (!isWall && obst.r < 0.70 && obst.g < 0.15) ? mix(0.86, 1.0, obst.r) : 1.0;
}

void main()
{
    ivec2 sz = textureSize(uBayPrev, 0);
    ivec2 ij = clamp(ivec2(vUv * vec2(sz)), ivec2(0), sz - 1);
    vec2 cur = texelFetch(uBayPrev, ij, 0).rg;
    float hC = cur.r;
    float hPrev = cur.g;

    float depth, shoreD, wallRefl, calmDamp;
    bool isWall;
    cellProps(ij, sz, depth, shoreD, wallRefl, calmDamp, isWall);
    if (isWall)
    {
        oBay = vec2(0.0, hC);
        return;
    }

    float dt = uPush.timeParam.x;
    float dx = max(uPush.gridParam.z, 0.1);
    float dz = max(uPush.gridParam.w, 0.1);
    float minCell = min(dx, dz);

    // Local wave speed c ~ sqrt(g * depth), clamped so c * dt / dx <= 0.6
    float cMaxCfl = (uPush.simParam.z * minCell) / max(dt, 1e-5);
    float cMax = min(uPush.simParam.y, cMaxCfl);
    float c = clamp(sqrt(98.1 * depth), min(uPush.simParam.x, cMax), cMax);
    float rx = (c * dt) / dx;
    float rz = (c * dt) / dz;
    float r2Sum = rx * rx + rz * rz;
    if (r2Sum > 0.68)
    {
        float s = sqrt(0.68 / r2Sum);
        rx *= s;
        rz *= s;
    }

    // 4-neighbor height with reflecting/absorbing wall boundary condition
    ivec2 iL = ivec2(max(ij.x - 1, 0), ij.y);
    ivec2 iR = ivec2(min(ij.x + 1, sz.x - 1), ij.y);
    ivec2 iD = ivec2(ij.x, max(ij.y - 1, 0));
    ivec2 iU = ivec2(ij.x, min(ij.y + 1, sz.y - 1));

    float dN, sN, rN, cN;
    bool wN;
    cellProps(iL, sz, dN, sN, rN, cN, wN);
    float hL = wN ? (hC * rN) : texelFetch(uBayPrev, iL, 0).r;
    cellProps(iR, sz, dN, sN, rN, cN, wN);
    float hR = wN ? (hC * rN) : texelFetch(uBayPrev, iR, 0).r;
    cellProps(iD, sz, dN, sN, rN, cN, wN);
    float hD = wN ? (hC * rN) : texelFetch(uBayPrev, iD, 0).r;
    cellProps(iU, sz, dN, sN, rN, cN, wN);
    float hU = wN ? (hC * rN) : texelFetch(uBayPrev, iU, 0).r;

    float lapX = hL - 2.0 * hC + hR;
    float lapZ = hD - 2.0 * hC + hU;
    float vel = (hC - hPrev) * (0.996 * calmDamp);
    float hNext = hC + vel + (rx * rx) * lapX + (rz * rz) * lapZ;

    // Shallow breaking: where |h| > 0.4 * depth, damp and clamp
    float maxH = 0.4 * depth;
    if (abs(hNext) > maxH)
        hNext = clamp(hNext * 0.82, -maxH, maxH);

    // Open-sea forcing ring & absorbing sponge on other borders
    vec2 xz = uPush.bounds.xy + ((vec2(ij) + 0.5) / vec2(sz)) * uPush.bounds.zw;
    vec2 dEdge = min(xz - uPush.bounds.xy, (uPush.bounds.xy + uPush.bounds.zw) - xz);
    float edgeDist = min(dEdge.x, dEdge.y);
    if (edgeDist < 140.0)
    {
        if (depth > 8.0 && shoreD > 40.0)
        {
            float targetH = evalAnalyticForcingH(xz);
            float forceW = 1.0 - smoothstep(16.0, 140.0, edgeDist);
            hNext = mix(hNext, targetH, forceW * 0.55);
        }
        else
        {
            float sponge = smoothstep(0.0, 120.0, edgeDist);
            hNext *= mix(0.70, 1.0, sponge);
        }
    }

    oBay = vec2(hNext, hC);
}
