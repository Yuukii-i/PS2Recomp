#version 450
// FEAT-WATER2: stylized bright anime-like water surface pass (colour + depth)

layout(std140, set = 0, binding = 0) uniform WaterSurfUniforms {
    mat4 uWorldFromNdc;
    mat4 uClipFromWorld;
    vec4 uCamRowW;
    vec4 uCamPos;       // xyz = camera world pos
    vec4 uViewport;     // x, y, width, height
    vec4 uTarget;       // w, h, 1/w, 1/h
    vec4 uSunDir;       // xyz = sun dir, w = valid (0/1)
    vec4 uSeabedBounds; // x = minX, y = minZ, z = spanX, w = spanZ
    vec4 uShallow;      // rgb
    vec4 uDeep;         // rgb
    vec4 uSkyCol;       // rgb
    vec4 uWaterParam;   // x = waterY, y = clarity, z = waves, w = sparkle
    vec4 uWaterExtra;   // x = time (s), y = keepFoam (0/1), z = debugShore (0/1), w = foam.patch // FEAT-WATER3c FEAT-T57
    vec4 uWaterParam2;  // x = foam.coverage, y = runup, z = rhythm, w = wet // FEAT-WATER3 FEAT-T57
    vec4 uWaterParam3;  // x = caustics, y = reflect, z = wild, w = offset // FEAT-WATER4 FEAT-WATER4c
    vec4 uWaterParam4;  // x = rippleOriginX, y = rippleOriginZ, z = react, w = reactfoam // FEAT-T6
    vec4 uWaterParam5;  // x = reactdisp, y = swellsize, z = swellspeed, w = farsun // FEAT-T19
    vec4 uWaterParam6;  // x = farchop, y = farhaze, z = farfoam, w = debugRipple (0/1) // FEAT-T19 FEAT-T21
    vec4 uWaterParam7;  // x = patch0, y = patch1, z = patch2, w = farmix // FEAT-T21 FEAT-T27
    vec4 uWaterParam8;  // x = winddirRad, y = farheight, z = net, w = foam.holes // FEAT-T28 FEAT-T29 FEAT-T33 FEAT-T34 FEAT-T57
    vec4 uWaterParam9;  // x = shorebend, y = shorewaves, z = foam.opacity, w = quality // FEAT-T30 FEAT-T34 FEAT-T57
    vec4 uWaterParam10; // x = detail, y = shorefoam, z = rockfoam, w = foam.sea // FEAT-T35 FEAT-T57
    vec4 uWaterParam11; // x = spread, y = groups, z = debugMask, w = showMode // FEAT-T37 FEAT-T39
    vec4 uWaterParam12; // x = twotone, y = shorespeed, z = mode (0=sea, 1=still), w = crash // FEAT-T40 FEAT-T43 FEAT-T44
    vec4 uWaterParam13; // x = reflectwave, y = backwash, z = clipS0, w = clipKRing // FEAT-T44 FEAT-T46
    vec4 uWaterMisc;    // x = cos(windRad), y = sin(windRad), z = r32Linear (0/1), w = bendT // FEAT-T71
    vec4 uDetailLayer[4]; // xy = (cos(a), sin(a)), zw = time * spds * (1, 0.35) // FEAT-T71
    vec4 uBandEnvPre[4];  // xy = offset - bMat * adv, z = uvScale // FEAT-T71
    vec4 uWaveDirK[16];   // xy = dir, z = k, w = wl // FEAT-T71
    vec4 uWaveParam[16];  // x = omega*time, y = baseH*(1+0.18*bendT), z = longWeight*(1+0.35*bendT), w = k*(1+0.35*bendT) // FEAT-T71
};

layout(location = 0) in vec3 inWorldPos; // FEAT-T34: displaced clipmap mesh world position
layout(location = 1) in vec2 inUndispXz; // FEAT-T46: undisplaced world XZ for map lookups
layout(location = 2) in float inRipH; // FEAT-T67: applied ripple displacement for depth/shading guard

layout(set = 0, binding = 1) uniform sampler2D uSceneColor;
layout(set = 0, binding = 2) uniform sampler2D uSceneDepth;
layout(set = 0, binding = 3) uniform sampler2D uSeabed;
layout(set = 0, binding = 4) uniform sampler2D uFoamMask;
layout(set = 0, binding = 5) uniform sampler2D uSparkleNet; // FEAT-WATER2b
layout(set = 0, binding = 6) uniform sampler2D uWaveGrad; // FEAT-WATER2c
layout(set = 0, binding = 7) uniform sampler2D uShoreDist; // FEAT-WATER3
layout(set = 0, binding = 8) uniform sampler2D uWaterHeight; // FEAT-WATER4c
layout(set = 0, binding = 9) uniform sampler2D uRippleTex; // FEAT-T6
layout(set = 0, binding = 10) uniform sampler2D uOcean0; // FEAT-T21
layout(set = 0, binding = 11) uniform sampler2D uOcean1; // FEAT-T21
layout(set = 0, binding = 12) uniform sampler2D uOcean2; // FEAT-T21
layout(set = 0, binding = 13) uniform sampler2D uCoastTravel; // FEAT-T30
layout(set = 0, binding = 14) uniform sampler2D uObstEnergy; // FEAT-T30
layout(set = 0, binding = 15) uniform sampler2D uDetailNorm; // FEAT-T35: 512x512 detail normal+variance
layout(set = 0, binding = 16) uniform sampler2D uFoamTex; // FEAT-T35: 1024x1024 porous Worley foam
layout(set = 0, binding = 17) uniform sampler2D uArrivalMap; // FEAT-T43: 512x512 Eikonal arrival+dir+shelter
layout(set = 0, binding = 18) uniform sampler2D uReflectMap; // FEAT-T44: 512x512 reflected arrival+obstDist+impact+reflStr
layout(set = 0, binding = 19) uniform sampler2D uFoamSim; // FEAT-T49: 1024x1024 R16F motion-born foam density
layout(set = 0, binding = 20) uniform sampler2D uSeeThroughCov; // FEAT-T60: see-through object coverage (.a)
layout(set = 0, binding = 21) uniform sampler2D uSeeThroughDepth; // FEAT-T60: see-through object nearest depth

layout(location = 0) out vec4 oColor;

const float kSkyDepth = 0.9999999;
const float kSkyDistance = 50000.0;

vec2 sampleWaveGrad(vec2 uv) // FEAT-WATER2c
{
    return (texture(uWaveGrad, uv).rg - 0.5) * 3.0;
}

float sampleBilinearR32(sampler2D tex, vec2 uv) // FEAT-WATER3e FEAT-T71
{
    vec2 cuv = clamp(uv, vec2(0.0), vec2(1.0));
    if (uWaterMisc.z > 0.5)
        return texture(tex, cuv).r;
    ivec2 sz = textureSize(tex, 0);
    vec2 p = cuv * vec2(sz) - 0.5;
    ivec2 i0 = clamp(ivec2(floor(p)), ivec2(0), sz - 1);
    ivec2 i1 = min(i0 + 1, sz - 1);
    vec2 f = clamp(p - vec2(i0), vec2(0.0), vec2(1.0));
    float v00 = texelFetch(tex, i0, 0).r;
    float v10 = texelFetch(tex, ivec2(i1.x, i0.y), 0).r;
    float v01 = texelFetch(tex, ivec2(i0.x, i1.y), 0).r;
    float v11 = texelFetch(tex, i1, 0).r;
    return mix(mix(v00, v10, f.x), mix(v01, v11, f.x), f.y);
}

float mapEdgeBlend(vec2 xz) // FEAT-WATER3e FEAT-T34: smooth blend over >= 150 units at map borders
{
    vec2 d = min(xz - uSeabedBounds.xy, (uSeabedBounds.xy + uSeabedBounds.zw) - xz);
    return smoothstep(0.0, 200.0, min(d.x, d.y));
}

vec4 sampleRippleField(vec2 xz) // FEAT-T19: 1024x1024 height+vel+foam over 256-unit window
{
    if (uWaterParam4.z <= 0.001)
        return vec4(0.0);
    vec2 rUv = (xz - uWaterParam4.xy) / 256.0;
    if (!(all(greaterThan(rUv, vec2(0.01))) && all(lessThan(rUv, vec2(0.99)))))
        return vec4(0.0);
    vec2 edge = min(rUv, 1.0 - rUv);
    float fade = smoothstep(0.01, 0.08, min(edge.x, edge.y));
    return texture(uRippleTex, rUv) * fade;
}

float evalFarSwell(vec2 xz, float time, float shoreMask, float wildScale, out vec2 outGrad) // FEAT-T21: 3-cascade FFT ocean height + slope
{
    outGrad = vec2(0.0);
    if (shoreMask <= 0.001 || wildScale <= 0.001)
        return 0.0;

    vec4 c0 = texture(uOcean0, xz / max(uWaterParam7.x, 10.0));
    vec4 c1 = texture(uOcean1, xz / max(uWaterParam7.y, 10.0));
    vec4 c2 = texture(uOcean2, xz / max(uWaterParam7.z, 10.0));
    float h = c0.r * 0.35 + c1.r * 0.75 + c2.r * 1.15;
    outGrad = (c0.gb * 0.45 + c1.gb * 0.85 + c2.gb * 1.0) * shoreMask;
    return h * shoreMask;
}

vec2 hashGrad2(ivec2 i) // FEAT-T41: precision-safe uint hash -> unit gradient
{
    uint h = uint(i.x) * 374761393u + uint(i.y) * 668265263u;
    h = (h ^ (h >> 13u)) * 1274126177u;
    h ^= (h >> 16u);
    float a = float(h & 0xFFFFu) * (6.28318530718 / 65536.0);
    return vec2(cos(a), sin(a));
}

float snoise2(vec2 p) // FEAT-T41: 2D simplex noise in ~[-1, 1]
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
    vec3 n = h4 * vec3(
        dot(a, hashGrad2(ii)),
        dot(b, hashGrad2(ii + io)),
        dot(c, hashGrad2(ii + 1))
    );
    return dot(n, vec3(70.0));
}

float vnoise(vec2 p) // FEAT-T41: 2-octave rotated 2D simplex noise in [0, 1] (mean ~0.5)
{
    const mat2 rot37 = mat2(0.7986355, 0.6018150, -0.6018150, 0.7986355);
    float n1 = snoise2(p);
    float n2 = snoise2((rot37 * p) * 2.03 + vec2(17.3, -11.9));
    return clamp(0.5 + 0.32 * n1 + 0.16 * n2, 0.0, 1.0);
}

void evalStylisedWaves(vec2 xz, float time, float swellSz, float windRad, float swellSpd, float hScale, float foot,
                       float shoreD, float coastTau, float energyScale,
                       out float outH, out vec2 outGrad, out float outRough, out float outCrestGlow, out float outCrestFoam) // FEAT-T29 FEAT-T30 FEAT-T37
{
    outH = 0.0;
    outGrad = vec2(0.0);
    outRough = 0.0;
    outCrestGlow = 0.0;
    outCrestFoam = 0.0;
    if (hScale <= 0.001 || energyScale <= 0.001)
        return;

    const float randPh[16] = float[16](
        0.41, 2.17, 4.83, 1.09, 3.65, 5.42, 0.88, 2.94,
        4.12, 1.55, 5.91, 3.18, 0.27, 4.67, 2.41, 5.13);

    float groups = clamp(uWaterParam11.y, 0.0, 2.0);
    const mat2 rotWarp = mat2(0.74451, 0.66761, -0.66761, 0.74451); // FEAT-T41: 0.731 rad
    float warp = (vnoise(rotWarp * (xz * 0.0032) + vec2(time * 0.018, -time * 0.013)) - 0.5) * 2.6;
    float bendT = uWaterMisc.w; // FEAT-T71: precomputed on CPU

    // 4 low-frequency band envelopes advected at distinct directions & speeds // FEAT-T41 FEAT-T71
    const float bandCr[4] = float[4](0.8915684, 0.3716625, -0.4430502, -0.9455827);
    const float bandSr[4] = float[4](0.4528863, 0.9283679,  0.8964968,  0.3253821);
    float bandEnv[4];
    if (groups <= 0.001)
    {
        bandEnv[0] = 1.0; bandEnv[1] = 1.0; bandEnv[2] = 1.0; bandEnv[3] = 1.0;
    }
    else
    {
        for (int b = 0; b < 4; ++b)
        {
            mat2 bMat = mat2(bandCr[b], bandSr[b], -bandSr[b], bandCr[b]);
            float n = vnoise((bMat * xz) * uBandEnvPre[b].z + uBandEnvPre[b].xy);
            float g = smoothstep(0.12, 0.88, n) * 1.28 + 0.14;
            bandEnv[b] = mix(1.0, (groups <= 1.0) ? g : mix(g, pow(max(n, 0.0), 1.25) * 1.60, groups - 1.0), min(groups, 1.0));
        }
    }

    for (int i = 0; i < 16; ++i)
    {
        float wl = uWaveDirK[i].w;
        float k = uWaveDirK[i].z;
        vec2 dir = uWaveDirK[i].xy;

        float grp = bandEnv[i >> 2];
        float amp = uWaveParam[i].y * hScale * grp * energyScale;
        float slopeFade = (foot > 0.0) ? (1.0 - smoothstep(wl * 0.20, wl * 0.45, foot)) : 1.0; // FEAT-T38: smooth fade (no hard break)
        if (foot > 0.0)
            outRough += (1.0 - slopeFade) * (amp * k * 0.32);
        if (slopeFade <= 0.0001)
            continue;

        float phOpen = dot(dir, xz) * k + randPh[i] + warp * (0.55 + 0.08 * float(i));
        float phCoast = -coastTau * uWaveParam[i].w + randPh[i] * 0.35 + warp * 0.35;
        float ph = mix(phOpen, phCoast, bendT * 0.85) - uWaveParam[i].x;

        float s = sin(ph);
        float c = cos(ph);
        outH += amp * s;

        // FEAT-T37: reduce shading contrast of long waves (> 90 units) by half so no long bands appear
        outGrad += dir * (amp * k * uWaveParam[i].z * c * slopeFade);

        if (i < 4)
        {
            float u = 0.5 + 0.5 * s;
            float cGlow = smoothstep(0.55, 0.96, u) * grp * 0.35;
            outCrestGlow += cGlow;
            float cFoam = smoothstep(0.82, 0.98, u) * smoothstep(0.55, 1.15, grp) * 0.38;
            outCrestFoam += cFoam;
        }
    }
    // FEAT-T30 FEAT-T37: bound height & steepness so overlapping groups never spike
    outH = clamp(outH, -10.0 * hScale, 12.0 * hScale);
    float gLen = length(outGrad);
    if (gLen > 0.52)
        outGrad *= (0.52 / gLen);
    outRough = clamp(outRough, 0.0, 0.55);
    outCrestGlow = clamp(outCrestGlow, 0.0, 1.0);
    outCrestFoam = clamp(outCrestFoam, 0.0, 1.0);
}

// FEAT-T34: sampleFarOcean removed (mesh waves replace FFT cascades)

float sampleShoreDist(vec2 xz) // FEAT-WATER3 FEAT-WATER3e
{
    vec2 uv = (xz - uSeabedBounds.xy) / max(uSeabedBounds.zw, vec2(1.0));
    if (all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0))))
        return mix(1000.0, sampleBilinearR32(uShoreDist, uv), mapEdgeBlend(xz));
    return 1000.0;
}

float sampleCoastTravel(vec2 xz) // FEAT-T30
{
    vec2 uv = (xz - uSeabedBounds.xy) / max(uSeabedBounds.zw, vec2(1.0));
    if (all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0))))
        return mix(1000.0, sampleBilinearR32(uCoastTravel, uv), mapEdgeBlend(xz));
    return 1000.0;
}

float samplePorousFoam(vec2 xz, float time, vec2 flowDir, float density, float foot, out float outStruct) // FEAT-T35 FEAT-T49 FEAT-T51 FEAT-T52 FEAT-T55 FEAT-T56 FEAT-T57
{
    outStruct = 0.5;
    float covMul = clamp(uWaterParam2.x, 0.2, 3.0);
    float coverage = clamp(covMul * smoothstep(0.03, 0.72, density) * 0.9, 0.0, 1.0);
    if (coverage <= 0.005)
        return 0.0;
    const mat2 r38 = mat2(0.78801, 0.61566, -0.61566, 0.78801);
    float invPatch = 1.0 / clamp(uWaterExtra.w, 0.3, 4.0);
    vec2 warp = vec2(sin(xz.y * 0.12 + time * 0.45), cos(xz.x * 0.11 - time * 0.40)) * 0.05;
    vec2 uv1 = xz * (0.32 * invPatch) - flowDir * (time * 0.065) + warp; // FEAT-T56 FEAT-T57: structure size * foam.patch
    vec2 uv2 = (r38 * xz) * (0.56 * invPatch) - flowDir * (time * 0.038) - warp * 0.7;
    vec2 t1 = texture(uFoamTex, uv1).rg;
    vec2 t2 = texture(uFoamTex, uv2).rg;
    float texStruct = clamp(t1.g * 0.58 + t2.g * 0.52, 0.0, 1.0);
    float texCov = mix(t1.r, t2.r, 0.35);
    outStruct = texStruct;
    float holes = clamp(uWaterParam8.w, 0.0, 1.0);
    float field = mix(texCov, texStruct * 0.68 + texCov * 0.32, clamp(holes * 2.0, 0.0, 1.0));
    float thresh = mix(0.86, 0.22, coverage) + (holes - 0.5) * 0.28;
    float structMask = mix(1.0, smoothstep(thresh - 0.16, thresh + 0.12, field), smoothstep(0.0, 0.25, holes));
    float distFade = smoothstep(2.0, 14.0, foot);
    float maxOp = clamp(uWaterParam9.z, 0.0, 1.0);
    return min(mix(structMask * maxOp, coverage * (maxOp * 0.67), distFade), maxOp); // FEAT-T56 FEAT-T57
}

vec2 sampleDetailLayers(vec2 xz, vec2 dpdx, vec2 dpdy, float foot, float detailAmt, out float outVarRough) // FEAT-T35 FEAT-T38 FEAT-T71
{
    outVarRough = 0.0;
    if (detailAmt <= 0.001)
        return vec2(0.0);
    // Irrational scales & asymmetric angles + footprint fade to prevent distant dot/V moire
    const float scales[4] = float[4](13.7, 37.3, 97.1, 251.0);
    const float invScales[4] = float[4](1.0 / 13.7, 1.0 / 37.3, 1.0 / 97.1, 1.0 / 251.0);
    const float wts[4]    = float[4](0.32, 0.29, 0.23, 0.16);
    vec2 sumGrad = vec2(0.0);
    float sumVar = 0.0;
    for (int i = 0; i < 4; ++i)
    {
        float lFade = 1.0 - smoothstep(scales[i] * 0.05, scales[i] * 0.18, foot);
        if (lFade <= 0.0001)
        {
            sumVar += 0.45 * wts[i];
            continue;
        }
        float ca = uDetailLayer[i].x, sa = uDetailLayer[i].y;
        mat2 R = mat2(ca, sa, -sa, ca);
        float invS = invScales[i];
        vec2 uv = (R * xz) * invS - uDetailLayer[i].zw;
        vec3 s = textureGrad(uDetailNorm, uv, (R * dpdx) * (invS * 1.2), (R * dpdy) * (invS * 1.2)).rgb;
        vec2 g = transpose(R) * ((s.rg - 0.5) * 2.0);
        sumGrad += g * (wts[i] * lFade);
        sumVar += mix(0.45, s.b, lFade) * wts[i];
    }
    outVarRough = clamp(sumVar * 0.65 * detailAmt, 0.0, 0.45);
    return sumGrad * (0.42 * detailAmt);
}

vec4 sampleObstEnergy(vec2 xz) // FEAT-T30 FEAT-T34: smooth edge blend to open-sea defaults
{
    vec2 uv = (xz - uSeabedBounds.xy) / max(uSeabedBounds.zw, vec2(1.0));
    if (all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0))))
        return mix(vec4(1.0, 0.0, 0.0, 1.0), texture(uObstEnergy, uv), mapEdgeBlend(xz));
    return vec4(1.0, 0.0, 0.0, 1.0);
}

float swellPhase(float time, vec2 xz, float rhythm) // FEAT-WATER3
{
    float phaseOff = 0.22 * sin(xz.x * 0.0045 + xz.y * 0.0031) + 0.14 * cos(xz.x * 0.0023 - xz.y * 0.0052);
    return fract(time / max(rhythm, 0.5) + phaseOff);
}

float swellWave(float p) // FEAT-WATER3: quick rise (0..0.32), slower fall (0.32..1.0)
{
    float q = (p < 0.32) ? (p / 0.32) : ((1.0 - p) / 0.68);
    return q * q * (3.0 - 2.0 * q);
}

bool worldAtUv(vec2 uv, out vec3 outWorld, out float outDist)
{
    vec2 p = uv * uTarget.xy;
    float depth = texelFetch(uSceneDepth, ivec2(clamp(p, vec2(0.0), uTarget.xy - 1.0)), 0).r;
    if (depth >= kSkyDepth)
    {
        outWorld = vec3(0.0);
        outDist = 1e20;
        return false;
    }
    vec2 ndc = (p - uViewport.xy) / uViewport.zw * 2.0 - 1.0;
    vec4 h = uWorldFromNdc * vec4(ndc, depth, 1.0);
    if (abs(h.w) < 1e-20)
    {
        outWorld = vec3(0.0);
        outDist = 1e20;
        return false;
    }
    outWorld = h.xyz / h.w;
    outDist = dot(uCamRowW, vec4(outWorld, 1.0));
    if (!(outDist > 0.0 && outDist < kSkyDistance))
    {
        outDist = 1e20;
        return false;
    }
    return true;
}

float sampleSeabedY(vec2 xz, out bool inBounds) // FEAT-WATER4
{
    vec2 uv = (xz - uSeabedBounds.xy) / max(uSeabedBounds.zw, vec2(1.0));
    inBounds = all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0)));
    if (inBounds)
        return sampleBilinearR32(uSeabed, uv);
    return -1000.0;
}

float sampleWaterLevel(vec2 xz) // FEAT-WATER4c
{
    vec2 uv = (xz - uSeabedBounds.xy) / max(uSeabedBounds.zw, vec2(1.0));
    if (all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0))))
        return mix(uWaterParam.x, sampleBilinearR32(uWaterHeight, uv) + uWaterParam3.w, mapEdgeBlend(xz));
    return uWaterParam.x;
}

bool isOverWater(vec2 xz, float surfY) // FEAT-T27: reject land using seabed/coast distance maps
{
    bool inSb = false;
    float sbY = sampleSeabedY(xz, inSb);
    if (inSb && sbY >= surfY - 0.02)
        return false;
    if (sampleShoreDist(xz) < 0.0)
        return false;
    return true;
}

vec3 sampleRealSky(vec3 hitPos, vec3 R, vec2 uvMin, vec2 uvMax, vec3 skyFallback) // FEAT-WATER4c
{
    vec3 skyDir = normalize(vec3(R.x, max(R.y, 0.025), R.z));
    vec4 clipSky = uClipFromWorld * vec4(hitPos + skyDir * 10000.0, 1.0);
    if (clipSky.w <= 1e-4)
        return skyFallback;
    vec2 ndcSky = clipSky.xy / clipSky.w;
    vec2 rawUv = ((ndcSky * 0.5 + 0.5) * uViewport.zw + uViewport.xy) * uTarget.zw;
    vec2 clampedUv = clamp(rawUv, uvMin, uvMax);
    vec2 over = max(uvMin - rawUv, rawUv - uvMax);
    float outDist = max(over.x, over.y) / max(min(uvMax.x - uvMin.x, uvMax.y - uvMin.y), 1e-4);
    vec2 edgeD = min(clampedUv - uvMin, uvMax - clampedUv) / max(uvMax - uvMin, vec2(1e-4));
    float edgeFade = smoothstep(0.0, 0.10, min(edgeD.x, edgeD.y)) * (1.0 - smoothstep(0.0, 0.35, outDist));
    float vpH = max(uvMax.y - uvMin.y, 1e-4);
    for (int s = 0; s < 3; ++s)
    {
        vec2 testUv = vec2(clampedUv.x, max(uvMin.y, clampedUv.y - float(s) * 0.035 * vpH));
        vec2 pSky = testUv * uTarget.xy;
        float dSky = texelFetch(uSceneDepth, ivec2(clamp(pSky, vec2(0.0), uTarget.xy - 1.0)), 0).r;
        if (dSky >= kSkyDepth)
        {
            vec3 realSky = texture(uSceneColor, testUv).rgb;
            return mix(skyFallback, realSky, edgeFade);
        }
    }
    return skyFallback;
}

vec3 traceReflection(vec3 hitPos, vec3 R, float waterY, vec2 uvMin, vec2 uvMax, vec3 skyFallback, int maxSteps) // FEAT-WATER4 FEAT-T34
{
    if (maxSteps <= 0)
        return sampleRealSky(hitPos, R, uvMin, uvMax, skyFallback);
    float baseDist = max(dot(uCamRowW, vec4(hitPos, 1.0)), 10.0);
    float stepLen = clamp(baseDist * 0.05, 3.0, 24.0);
    float tPrev = 0.0;
    float t = stepLen;
    vec2 hitUv = vec2(0.0);
    bool hit = false;
    for (int i = 0; i < maxSteps; ++i)
    {
        vec3 sp = hitPos + R * t;
        vec4 clip = uClipFromWorld * vec4(sp, 1.0);
        if (clip.w <= 1e-4)
            break;
        vec2 ndc = clip.xy / clip.w;
        vec2 uv = ((ndc * 0.5 + 0.5) * uViewport.zw + uViewport.xy) * uTarget.zw;
        if (uv.x < uvMin.x || uv.x > uvMax.x || uv.y < uvMin.y || uv.y > uvMax.y)
            break;
        vec3 scW;
        float scD;
        if (worldAtUv(uv, scW, scD))
        {
            float rayD = dot(uCamRowW, vec4(sp, 1.0));
            if (rayD > scD && (rayD - scD) < stepLen * 2.5 && scW.y > waterY - 0.5)
            {
                float stHitCov = smoothstep(0.55, 0.85, texture(uSeeThroughCov, uv).a); // FEAT-T62: ignore masked foreground objects in SSR
                if (stHitCov <= 0.1)
                {
                    hit = true;
                    hitUv = uv;
                    break;
                }
            }
        }
        tPrev = t;
        stepLen *= 1.15;
        t += stepLen;
    }
    if (!hit)
        return sampleRealSky(hitPos, R, uvMin, uvMax, skyFallback); // FEAT-WATER4c

    float tLo = tPrev;
    float tHi = t;
    for (int j = 0; j < 4; ++j)
    {
        float tMid = 0.5 * (tLo + tHi);
        vec3 sp = hitPos + R * tMid;
        vec4 clip = uClipFromWorld * vec4(sp, 1.0);
        if (clip.w <= 1e-4)
            break;
        vec2 ndc = clip.xy / clip.w;
        vec2 uv = ((ndc * 0.5 + 0.5) * uViewport.zw + uViewport.xy) * uTarget.zw;
        vec3 scW;
        float scD;
        float rayD = dot(uCamRowW, vec4(sp, 1.0));
        if (worldAtUv(uv, scW, scD) && rayD > scD)
        {
            tHi = tMid;
            hitUv = uv;
        }
        else
        {
            tLo = tMid;
        }
    }
    vec2 edgeD = min(hitUv - uvMin, uvMax - hitUv) / max(uvMax - uvMin, vec2(1e-4));
    float edgeFade = smoothstep(0.0, 0.08, min(edgeD.x, edgeD.y));
    vec2 finalHitUv = clamp(hitUv, uvMin, uvMax);
    if (smoothstep(0.55, 0.85, texture(uSeeThroughCov, finalHitUv).a) > 0.1) // FEAT-T62
        return sampleRealSky(hitPos, R, uvMin, uvMax, skyFallback);
    vec3 ssrCol = texture(uSceneColor, finalHitUv).rgb;
    return mix(skyFallback, ssrCol, edgeFade);
}

void main()
{
    vec2 p = gl_FragCoord.xy;
    vec2 vpMin = max(uViewport.xy, vec2(0.0));
    vec2 vpMax = min(uViewport.xy + uViewport.zw, uTarget.xy);
    if (!(all(greaterThanEqual(p, vpMin)) && all(lessThan(p, vpMax))))
        discard;

    if (uWaterExtra.y > 0.5)
    {
        float foam = texelFetch(uFoamMask, ivec2(p), 0).r;
        if (foam > 0.5)
            discard;
    }

    vec2 ndc = (p - uViewport.xy) / uViewport.zw * 2.0 - 1.0;
    vec4 hFar = uWorldFromNdc * vec4(ndc, 0.9, 1.0);
    if (abs(hFar.w) < 1e-20)
        discard;

    vec3 ro = uCamPos.xyz;
    vec3 hitPos = inWorldPos; // FEAT-T34: single displaced mesh path
    vec3 rd = normalize(hitPos - ro);
    float waterDist = dot(uCamRowW, vec4(hitPos, 1.0));
    if (waterDist <= 0.0)
        discard;

    vec3 sceneWorld;
    float sceneDist;
    bool hasScene = worldAtUv(p * uTarget.zw, sceneWorld, sceneDist);
    vec3 sn = cross(dFdx(sceneWorld), dFdy(sceneWorld));
    float snLen = length(sn);
    float sceneNormalY = (hasScene && snLen > 1e-6) ? abs(sn.y / snLen) : 0.0;

    float time = uWaterExtra.x;
    float baseLevel = uWaterParam.x;
    float runup = uWaterParam2.y;
    float rhythm = uWaterParam2.z;
    float waterY = hitPos.y;
    float p0 = swellPhase(time, hitPos.xz, rhythm);

    float farMix = clamp(uWaterParam7.w, 0.0, 1.0); // FEAT-T27
    float farHScale = clamp(uWaterParam8.y, 0.0, 3.0); // FEAT-T29
    float swellSz = max(uWaterParam5.y, 0.25); // FEAT-T29
    float swellSpd = max(uWaterParam5.z, 0.0); // FEAT-T29
    float windRad = uWaterParam8.x; // FEAT-T29

    uint dbgMask = uint(uWaterParam11.z + 0.5); // FEAT-T39
    int showMode = int(uWaterParam11.w + 0.5); // FEAT-T39
    bool enNearGrad = (dbgMask & (1u << 0)) != 0u;
    bool enScrollN  = (dbgMask & (1u << 1)) != 0u;
    bool enDetailN  = (dbgMask & (1u << 2)) != 0u;
    bool enLargeN   = (dbgMask & (1u << 3)) != 0u;
    bool enRipple   = (dbgMask & (1u << 5)) != 0u;
    bool enRefract  = (dbgMask & (1u << 6)) != 0u;
    bool enAbsorb   = (dbgMask & (1u << 7)) != 0u;
    bool enCaustic  = (dbgMask & (1u << 8)) != 0u;
    bool enSsr      = (dbgMask & (1u << 9)) != 0u;
    bool enSkyRefl  = (dbgMask & (1u << 10)) != 0u;
    bool enTwoTone  = (dbgMask & (1u << 11)) != 0u;
    bool enGlitter  = (dbgMask & (1u << 12)) != 0u;
    bool enHaze     = (dbgMask & (1u << 13)) != 0u;
    bool enFoam     = (dbgMask & (1u << 14)) != 0u;
    bool enMaps     = (dbgMask & (1u << 16)) != 0u;

    vec2 invBoundsSpan = 1.0 / max(uSeabedBounds.zw, vec2(1.0)); // FEAT-T71: reuse uv, bounds, edgeBlend
    vec2 mapUv = (inUndispXz - uSeabedBounds.xy) * invBoundsSpan;
    bool inMapBounds = all(greaterThanEqual(mapUv, vec2(0.0))) && all(lessThanEqual(mapUv, vec2(1.0)));
    float edgeBlend = inMapBounds ? mapEdgeBlend(inUndispXz) : 0.0;
    vec2 arrUv = clamp(mapUv, vec2(0.0), vec2(1.0));

    float hitLevel = (enMaps && inMapBounds) ? mix(baseLevel, sampleBilinearR32(uWaterHeight, mapUv) + uWaterParam3.w, edgeBlend) : baseLevel; // FEAT-T39 FEAT-T46 FEAT-T71
    float sbY = inMapBounds ? sampleBilinearR32(uSeabed, mapUv) : -1000.0; // FEAT-T71: single seabed fetch
    bool isWater = (!hasScene || waterDist < sceneDist - 0.05) && !(inMapBounds && sbY >= hitLevel - 0.02);
    float shoreD = 1000.0;
    if (isWater)
    {
        shoreD = inMapBounds ? mix(1000.0, sampleBilinearR32(uShoreDist, mapUv), edgeBlend) : 1000.0;
        if (shoreD < 0.0)
            isWater = false;
    }
    if (!enMaps)
        shoreD = 1000.0;

    // FEAT-WATER3d: wet sand selected by coast distance on land side (runup*6, height <= level+6, up-facing)
    bool debugShore = uWaterExtra.z > 0.5;
    if (!isWater)
    {
        ivec2 ip = ivec2(clamp(p, vec2(0.0), uTarget.xy - 1.0));
        float wetWidth = max(runup * 6.0, 2.0);
        vec2 scMapUv = hasScene ? (sceneWorld.xz - uSeabedBounds.xy) * invBoundsSpan : vec2(-1.0); // FEAT-T71
        bool scInBounds = hasScene && all(greaterThanEqual(scMapUv, vec2(0.0))) && all(lessThanEqual(scMapUv, vec2(1.0)));
        float scEdgeBlend = (enMaps && scInBounds) ? mapEdgeBlend(sceneWorld.xz) : 0.0;
        vec2 scArrUv = clamp(scMapUv, vec2(0.0), vec2(1.0));
        float scShore = (enMaps && scInBounds) ? mix(1000.0, sampleBilinearR32(uShoreDist, scMapUv), scEdgeBlend) : 1000.0; // FEAT-T39
        float scLevel = (enMaps && scInBounds) ? mix(baseLevel, sampleBilinearR32(uWaterHeight, scMapUv) + uWaterParam3.w, scEdgeBlend) : baseLevel; // FEAT-WATER4c FEAT-T39
        bool inWetBand = hasScene && sceneWorld.y >= scLevel - 0.5 && sceneWorld.y <= scLevel + 6.0 && scShore <= wetWidth;
        float notVertical = smoothstep(0.20, 0.45, sceneNormalY); // FEAT-T59: weak extra only for near-vertical faces
        if (inWetBand && (uWaterParam2.w > 0.001 || debugShore))
        {
            float scBeach = enMaps ? texture(uObstEnergy, scArrUv).a : 1.0; // FEAT-T59: smooth beachMask (0=rock, 1=sand)
            if (scBeach * notVertical > 0.001)
            {
                bool scStill = uWaterParam12.z > 0.5; // FEAT-T43
                float scArr = enMaps ? texture(uArrivalMap, scArrUv).r : 0.0;
                float pSc = scStill ? 0.0 : fract((time * max(uWaterParam12.y, 0.05) - scArr) / max(rhythm, 0.5));
                float qSc = (pSc < 0.35) ? (pSc / 0.35) : ((1.0 - pSc) / 0.65);
                float wSc = scStill ? 0.0 : (qSc * qSc * (3.0 - 2.0 * qSc));
                float relDist = clamp(scShore / wetWidth, 0.0, 1.0);
                float pFall = 1.0 - 0.68 * relDist;
                float dtPhase = fract(pSc - pFall);
                float wetness = (wSc >= relDist) ? 1.0 : exp(-dtPhase * 2.4) * (1.0 - smoothstep(0.65, 0.95, dtPhase));
                float distMask = 1.0 - smoothstep(wetWidth * 0.55, wetWidth, scShore);
                float heightFade = smoothstep(scLevel - 0.5, scLevel, sceneWorld.y) * (1.0 - smoothstep(scLevel + 4.0, scLevel + 6.0, sceneWorld.y));
                float wetMask = clamp(wetness * distMask * heightFade * scBeach * notVertical, 0.0, 1.0);
                float wetAmt = clamp(uWaterParam2.w * wetMask, 0.0, 1.0);
                if (debugShore)
                {
                    vec3 col = texelFetch(uSceneColor, ip, 0).rgb;
                    float cMod = fract(scShore / 10.0);
                    float cLine = 1.0 - smoothstep(0.0, 0.12, min(cMod, 1.0 - cMod));
                    col = mix(col, vec3(0.0, 1.0, 0.2), cLine * 0.75);
                    col = mix(col, vec3(1.0, 0.05, 0.05), wetMask * 0.85);
                    oColor = vec4(col, 1.0);
                    gl_FragDepth = texelFetch(uSceneDepth, ip, 0).r;
                    return;
                }
                if (wetAmt > 0.001)
                {
                    vec3 col = texelFetch(uSceneColor, ip, 0).rgb;
                    float luma = dot(col, vec3(0.299, 0.587, 0.114));
                    col = mix(vec3(luma), col, 1.0 + 0.30 * wetAmt);
                    col *= mix(vec3(1.0), vec3(0.92, 0.96, 1.0), wetAmt) * (1.0 - 0.50 * wetAmt);
                    if (enFoam && enMaps) // FEAT-T56: thin backwash foam residue on exposed wet sand
                    {
                        float scSimFoam = texture(uFoamSim, scArrUv).r;
                        if (scSimFoam > 0.03)
                        {
                            float scStruct = 0.5;
                            float scFoot = length(fwidth(sceneWorld.xz));
                            float scFoam = samplePorousFoam(sceneWorld.xz, time, uWaterMisc.xy, scSimFoam * 0.70, scFoot, scStruct) * 0.65;
                            col = mix(col, vec3(0.92, 0.96, 0.99) * (0.88 + 0.15 * scStruct), scFoam);
                        }
                    }
                    oColor = vec4(col, 1.0);
                    gl_FragDepth = texelFetch(uSceneDepth, ip, 0).r;
                    return;
                }
            }
            else if (debugShore)
            {
                vec3 col = texelFetch(uSceneColor, ip, 0).rgb;
                float cMod = fract(scShore / 10.0);
                float cLine = 1.0 - smoothstep(0.0, 0.12, min(cMod, 1.0 - cMod));
                col = mix(col, vec3(0.0, 1.0, 0.2), cLine * 0.75);
                col = mix(col, vec3(1.0, 0.95, 0.0), 0.75);
                oColor = vec4(col, 1.0);
                gl_FragDepth = texelFetch(uSceneDepth, ip, 0).r;
                return;
            }
        }
        if (debugShore && hasScene)
        {
            vec3 col = texelFetch(uSceneColor, ip, 0).rgb;
            float cMod = fract(scShore / 10.0);
            float cLine = 1.0 - smoothstep(0.0, 0.12, min(cMod, 1.0 - cMod));
            if (cLine > 0.01)
            {
                oColor = vec4(mix(col, vec3(0.0, 1.0, 0.2), cLine * 0.75), 1.0);
                gl_FragDepth = texelFetch(uSceneDepth, ip, 0).r;
                return;
            }
        }
        if (showMode == 12 && hasScene) // FEAT-T59: Beach mask (white sand, red rock)
        {
            float bm = enMaps ? texture(uObstEnergy, scArrUv).a : 1.0;
            oColor = vec4(mix(vec3(0.95, 0.12, 0.10), vec3(0.95, 0.95, 0.95), bm), 1.0);
            gl_FragDepth = texelFetch(uSceneDepth, ip, 0).r;
            return;
        }
        if (showMode == 13 && hasScene) // FEAT-T60 FEAT-T62: See-through mask
        {
            float stCovDbg = smoothstep(0.55, 0.85, texelFetch(uSeeThroughCov, ip, 0).a);
            oColor = vec4(mix(vec3(0.05, 0.05, 0.08), vec3(0.20, 0.95, 0.45), stCovDbg), 1.0);
            gl_FragDepth = texelFetch(uSceneDepth, ip, 0).r;
            return;
        }
        discard;
    }

    // FEAT-T38: hardware depth from water_mesh.vert writes waterDepthImg (enables early-Z)
    vec4 clipHit = uClipFromWorld * vec4(hitPos, 1.0);
    if (clipHit.w <= 1e-6)
        discard;

    // Water depth from seabed height map (and closer scene geometry if any)
    float waterDepth = 20.0; // FEAT-T39
    if (enRefract)
    {
        float shadeWaterY = waterY - min(inRipH, 0.0); // FEAT-T67: shading depth/alpha must not see water as gone due to ripple dip
        waterDepth = 500.0;
        if (inMapBounds)
            waterDepth = mix(500.0, max(shadeWaterY - sbY, 0.0), edgeBlend);
        if (hasScene)
            waterDepth = min(waterDepth, max(shadeWaterY - sceneWorld.y, 0.0));
    }
    if (waterDepth <= 0.001) // FEAT-T27 FEAT-T71: early discard zero-depth pixels before shading
        discard;

    // FEAT-WATER4 FEAT-WATER4b FEAT-T21: near coast waves unchanged inside ~120 units; 3-cascade FFT ocean beyond
    const mat2 rot27 = mat2(0.89101, 0.45399, -0.45399, 0.89101);
    const mat2 rotN34 = mat2(0.82904, -0.55919, 0.55919, 0.82904);
    const mat2 rot38 = mat2(0.78801, 0.61566, -0.61566, 0.78801);

    vec2 dpdx = dFdx(hitPos.xz); // FEAT-T35
    vec2 dpdy = dFdy(hitPos.xz);
    float foot = length(abs(dpdx) + abs(dpdy)); // FEAT-T71: equivalent to length(fwidth(hitPos.xz))
    float fineFootFade = 1.0 - smoothstep(0.6, 3.2, foot);
    float netAmt = clamp(uWaterParam8.z, 0.0, 2.0);
    bool needShallowCaustic = enRefract && enCaustic && netAmt > 0.001 && uWaterParam3.x > 0.001 &&
                              waterDepth > 0.15 && waterDepth < 22.0 && waterDist < 380.0;

    vec2 fineGrad = vec2(0.0); // FEAT-T39
    if (enNearGrad && (fineFootFade > 0.0001 || needShallowCaustic)) // FEAT-T71
    {
        vec2 g1 = sampleWaveGrad(hitPos.xz * 0.0050 + vec2(time * 0.028, time * 0.018));
        vec2 g2 = transpose(rot27) * sampleWaveGrad((rot27 * hitPos.xz) * 0.0115 - vec2(time * 0.022, -time * 0.032));
        vec2 g3 = transpose(rotN34) * sampleWaveGrad((rotN34 * hitPos.xz) * 0.0240 + vec2(-time * 0.016, time * 0.024));
        fineGrad = g1 * 0.50 + g2 * 0.32 + g3 * 0.18;
    }
    // FEAT-T34: two scrolling normal layers for near reflection & refraction distortion
    vec2 scrollGrad = vec2(0.0); // FEAT-T39
    if (enScrollN && (enLargeN || (enTwoTone && farMix > 0.001 && uWaterParam12.x > 0.001))) // FEAT-T71
    {
        vec2 scrollN1 = sampleWaveGrad(hitPos.xz * 0.016 + vec2(time * 0.034, -time * 0.024));
        vec2 scrollN2 = transpose(rot38) * sampleWaveGrad((rot38 * hitPos.xz) * 0.028 - vec2(time * 0.026, time * 0.031));
        scrollGrad = (scrollN1 * 0.55 + scrollN2 * 0.45);
    }

    float wildMask = smoothstep(60.0, 340.0, shoreD); // FEAT-T29 FEAT-T33: continuous shallow-to-deep transition
    float coastTau = (enMaps && inMapBounds) ? mix(1000.0, sampleBilinearR32(uCoastTravel, mapUv), edgeBlend) : (enMaps ? 1000.0 : 0.0); // FEAT-T30 FEAT-T39 FEAT-T46 FEAT-T71
    vec4 obst = (enMaps && inMapBounds) ? mix(vec4(1.0, 0.0, 0.0, 1.0), texture(uObstEnergy, mapUv), edgeBlend) : (enMaps ? vec4(1.0, 0.0, 0.0, 1.0) : vec4(1.0, 0.0, 0.0, 0.0)); // FEAT-T30 FEAT-T39 FEAT-T46 FEAT-T71
    float chopScale = max(uWaterParam6.x, 0.0);
    float detailAmt = clamp(uWaterParam10.x, 0.0, 2.0); // FEAT-T35
    float detailVarRough = 0.0;
    float detailFoot = max(length(dpdx), length(dpdy));
    vec2 detailGrad = enDetailN ? sampleDetailLayers(hitPos.xz, dpdx, dpdy, detailFoot, detailAmt, detailVarRough) : vec2(0.0); // FEAT-T35 FEAT-T39 FEAT-T71
    vec2 wDir = uWaterMisc.xy; // FEAT-T35 FEAT-T71

    float waveH = 0.0;
    vec2 waveAnaGrad = vec2(0.0);
    float waveRough = 0.0;
    float crestGlow = 0.0;
    float crestFoam = 0.0;
    float dFadeShade = 1.0 - smoothstep(3500.0, 14000.0, length(hitPos.xz - ro.xz));
    bool stillMode = uWaterParam12.z > 0.5; // FEAT-T43: 0=sea with waves, 1=still water
    vec2 dGuideEdge = min(inUndispXz - uSeabedBounds.xy, (uSeabedBounds.xy + uSeabedBounds.zw) - inUndispXz);
    float guideWeight = stillMode ? 0.0 : smoothstep(80.0, 420.0, min(dGuideEdge.x, dGuideEdge.y)); // >= 300 unit transition
    vec4 arr = enMaps ? texture(uArrivalMap, arrUv) : vec4(0.0, uWaterMisc.x, uWaterMisc.y, 1.0); // FEAT-T71
    vec4 reflMap = enMaps ? texture(uReflectMap, arrUv) : vec4(0.0, 120.0, 0.0, 0.0); // FEAT-T44
    float arrival = arr.r;
    vec2 gDir = (dot(arr.gb, arr.gb) > 1e-4) ? normalize(arr.gb) : uWaterMisc.xy; // FEAT-T71
    float shelter = clamp(arr.a, 0.0, 1.0);
    float shoreSpeed = max(uWaterParam12.y, 0.05);
    float tScaled = time * shoreSpeed;
    float guidedPh = (tScaled - arrival) / max(rhythm, 0.5);

    if (!stillMode)
    {
        float anaScale = mix(farHScale * wildMask * farMix * dFadeShade, farHScale * farMix * dFadeShade, guideWeight);
        evalStylisedWaves(hitPos.xz, time, swellSz, windRad, swellSpd, anaScale, foot,
                          1000.0, coastTau, mix(obst.r, 1.0, guideWeight), waveH, waveAnaGrad, waveRough, crestGlow, crestFoam); // FEAT-T29 FEAT-T30 FEAT-T34 FEAT-T43
        float slopeFadeG = 1.0 - smoothstep(18.0, 56.0, foot);
        if (guideWeight > 0.001 && enLargeN && slopeFadeG > 0.0001 && farHScale > 0.001 && farMix > 0.001) // FEAT-T43 FEAT-T44 FEAT-T71
        {
            float u = fract(guidedPh);
            float dC1 = (u < 0.72) ? ((u >= 0.45) ? (6.0 * (u - 0.45) * (0.72 - u) / (0.27 * 0.27)) : 0.0)
                                   : (-6.0 * (u - 0.72) * (1.0 - u) / (0.28 * 0.28));
            float ph2 = fract(guidedPh * 1.65 + 0.37);
            float dC2 = (ph2 < 0.70) ? ((ph2 >= 0.42) ? (6.0 * (ph2 - 0.42) * (0.70 - ph2) / (0.28 * 0.28)) : 0.0)
                                     : (-6.0 * (ph2 - 0.70) * (1.0 - ph2) / (0.30 * 0.30));
            const mat2 rotGrp = mat2(0.8364, 0.5481, -0.5481, 0.8364);
            float grp = 0.72 + 0.38 * vnoise(rotGrp * (hitPos.xz * 0.008) - gDir * (tScaled * 0.04));
            float shoal = (1.0 + 0.35 * smoothstep(14.0, 3.5, waterDepth)) * smoothstep(0.15, 2.2, waterDepth);
            float localSpeed = clamp(sqrt(98.1 * max(waterDepth, 0.25)) * 1.4, 4.0, 32.0) * shoreSpeed;
            float edgeProx = 1.0 - smoothstep(0.0, 16.0, reflMap.g);
            float facing = smoothstep(0.05, 0.85, reflMap.b);
            float grow = 1.0 + 0.50 * edgeProx * facing;
            float dH_dPh = (dC1 * 1.60 + dC2 * 0.44 * 1.65) * 0.95 * clamp(uWaterParam9.y, 0.0, 2.0) * farHScale * shelter * grp * shoal * grow;
            vec2 bayGrad = gDir * (-dH_dPh / max(max(rhythm, 0.5) * localSpeed, 1.0)) * slopeFadeG;

            // Obstacle run-up slope + reflected wave slope
            if (edgeProx > 0.001 && uWaterParam12.w > 0.001)
            {
                float crest1 = (u < 0.72) ? smoothstep(0.45, 0.72, u) : (1.0 - smoothstep(0.72, 1.0, u));
                float runupShape = pow(crest1, 1.7);
                float hitW = max(facing, smoothstep(0.0, 0.35, reflMap.b) * 0.35);
                bayGrad += gDir * (runupShape * 0.14 * clamp(uWaterParam9.y, 0.0, 2.0) * farHScale * grp * edgeProx * hitW * clamp(uWaterParam12.w, 0.0, 2.0) * slopeFadeG);
            }
            if (reflMap.a > 0.002 && uWaterParam13.x > 0.001)
            {
                ivec2 rSz = textureSize(uReflectMap, 0);
                vec2 invR = 1.0 / vec2(rSz);
                float rL = texture(uReflectMap, arrUv - vec2(invR.x, 0.0)).r;
                float rR = texture(uReflectMap, arrUv + vec2(invR.x, 0.0)).r;
                float rD = texture(uReflectMap, arrUv - vec2(0.0, invR.y)).r;
                float rU = texture(uReflectMap, arrUv + vec2(0.0, invR.y)).r;
                vec2 rGrad = vec2(rR - rL, rU - rD);
                vec2 rDir = (dot(rGrad, rGrad) > 1e-8) ? normalize(rGrad) : -gDir;
                float rPh = fract((tScaled - reflMap.r) / max(rhythm, 0.5));
                float dR = (rPh < 0.70) ? ((rPh >= 0.42) ? (6.0 * (rPh - 0.42) * (0.70 - rPh) / (0.28 * 0.28)) : 0.0)
                                        : (-6.0 * (rPh - 0.70) * (1.0 - rPh) / (0.30 * 0.30));
                float dRh_dPh = dR * 1.10 * clamp(uWaterParam9.y, 0.0, 2.0) * farHScale * reflMap.a * clamp(uWaterParam13.x, 0.0, 2.0) * shoal;
                bayGrad += rDir * (-dRh_dPh / max(max(rhythm, 0.5) * localSpeed, 1.0)) * slopeFadeG;
            }

            float gLen = length(bayGrad);
            if (gLen > 0.58)
                bayGrad *= (0.58 / gLen);
            waveAnaGrad = mix(waveAnaGrad, bayGrad, guideWeight);
        }
        else if (guideWeight > 0.001)
        {
            waveAnaGrad *= (1.0 - guideWeight);
        }
    }
    // FEAT-T30 FEAT-T33 FEAT-T35 FEAT-T43: broken porous shallow beach breaker bands synced with guided phase
    float shoreBreakerCover = 0.0;
    if (!stillMode && shoreD > 2.0 && shoreD < 125.0 && uWaterParam9.y > 0.001 && shelter > 0.001) // FEAT-T71: skip vnoise when brkBand*shelter == 0
    {
        const mat2 rotUneven1 = mat2(0.8179, 0.5753, -0.5753, 0.8179); // FEAT-T41: 0.613 rad
        const mat2 rotUneven2 = mat2(0.1433, 0.9897, -0.9897, 0.1433); // FEAT-T41: 1.427 rad
        float uneven = vnoise(rotUneven1 * (hitPos.xz * 0.014));
        float uneven2 = vnoise(rotUneven2 * (hitPos.xz * 0.031) + vec2(7.3, -4.1));
        float brkPhase = fract(guidedPh + (uneven2 - 0.5) * 0.22);
        float brkCrest = smoothstep(0.48, 0.72, brkPhase) * (1.0 - smoothstep(0.80, 0.96, brkPhase));
        float partial = smoothstep(0.25, 0.72, uneven * 0.65 + 0.35 * uneven2);
        float brkBand = smoothstep(2.0, 14.0, shoreD) * (1.0 - smoothstep(65.0, 125.0, shoreD));
        shoreBreakerCover = brkCrest * partial * brkBand * 0.95 * uWaterParam9.y * shelter;
        waveAnaGrad += gDir * (brkCrest * partial * brkBand * 0.08 * uWaterParam9.y * shelter);
    }
    if (!enLargeN || stillMode) // FEAT-T39 FEAT-T43
        waveAnaGrad = vec2(0.0);
    float depthChopFade = smoothstep(0.15, 3.5, waterDepth) * (stillMode ? 0.35 : 1.0); // FEAT-T43
    vec2 medChop = enLargeN ? ((scrollGrad * 0.45 + detailGrad) * depthChopFade) : vec2(0.0); // FEAT-T35 FEAT-T39 FEAT-T43
    vec3 farN = enLargeN ? normalize(mix(vec3(0.0, 1.0, 0.0), normalize(vec3(waveAnaGrad.x + medChop.x, 1.0, waveAnaGrad.y + medChop.y)), farMix)) : vec3(0.0, 1.0, 0.0); // FEAT-T39

    float calm = mix(0.35, 1.0, smoothstep(0.15, 3.5, waterDepth)) * (stillMode ? 0.45 : 1.0); // FEAT-T43
    vec2 waveGrad = (fineGrad * fineFootFade + medChop) * mix(1.0, 0.55, wildMask * farMix); // FEAT-T33 FEAT-T34 FEAT-T35
    float waveAmp = uWaterParam.z * 0.14 * calm;

    // FEAT-T6 FEAT-T21 FEAT-T66: 1024x1024 ripple field (natural wake + splash normals + noise-broken foam)
    float reactFoamAmt = 0.0;
    vec2 rippleNGrad = vec2(0.0);
    if (enRipple && uWaterParam4.z > 0.001) // FEAT-T39
    {
        vec2 rUv = (hitPos.xz - uWaterParam4.xy) / 256.0;
        if (all(greaterThan(rUv, vec2(0.01))) && all(lessThan(rUv, vec2(0.99))))
        {
            const float rt = 1.0 / 1024.0;
            vec4 rC = texture(uRippleTex, rUv);
            float rL = texture(uRippleTex, rUv - vec2(rt, 0.0)).r;
            float rR = texture(uRippleTex, rUv + vec2(rt, 0.0)).r;
            float rD = texture(uRippleTex, rUv - vec2(0.0, rt)).r;
            float rU = texture(uRippleTex, rUv + vec2(0.0, rt)).r;
            vec2 rGrad = vec2(rR - rL, rU - rD) * (2.0 * max(uWaterParam5.x, 0.25) * 1.35); // FEAT-T67: normals still react at reactdisp=0
            float rLen = length(rGrad);
            if (rLen > 0.85)
                rGrad *= (0.85 / rLen);
            vec2 edge = min(rUv, 1.0 - rUv);
            float winFade = smoothstep(0.01, 0.08, min(edge.x, edge.y));
            rippleNGrad = rGrad * winFade;
            if (enFoam && rC.b > 0.08 && uWaterParam4.w > 0.001) // FEAT-T71: skip sparkle fetch when breakMask or reactfoam == 0
            {
                float bubbleNoise = texture(uSparkleNet, hitPos.xz * 0.09 + vec2(time * 0.012, -time * 0.01)).r;
                float breakMask = smoothstep(0.08, 0.45, rC.b);
                reactFoamAmt = clamp(breakMask * smoothstep(0.30, 0.72, bubbleNoise) * uWaterParam4.w * max(uWaterParam4.z, 0.35) * winFade, 0.0, 0.90);
            }
        }
    }
    vec3 nearN = normalize(vec3(waveGrad.x * waveAmp, 1.0, waveGrad.y * waveAmp));
    float nearFarMix = stillMode ? 0.25 : max(wildMask, guideWeight * smoothstep(0.2, 2.5, waterDepth)); // FEAT-T43
    vec3 N = normalize(mix(nearN, farN, nearFarMix));
    N = normalize(vec3(N.x + rippleNGrad.x, N.y, N.z + rippleNGrad.y)); // FEAT-T66: apply ripple normals in all depths/modes

    // Clear shallows refraction (reject samples above water, e.g. characters)
    vec2 uvMin = vpMin * uTarget.zw + 0.5 * uTarget.zw;
    vec2 uvMax = max(uvMin, vpMax * uTarget.zw - 0.5 * uTarget.zw);
    vec2 baseUv = clamp(p * uTarget.zw, uvMin, uvMax);
    vec3 floorCol = vec3(0.76, 0.72, 0.62); // FEAT-T39
    vec3 refrCol = floorCol;
    bool refrFellBack = false;
    if (enRefract)
    {
        float shallowMask = 1.0 - smoothstep(4.0, 45.0, waterDepth);
        vec2 refrUv = clamp(baseUv + N.xz * (0.018 * shallowMask + 0.004), uvMin, uvMax);
        vec3 refrWorld;
        float refrDist;
        bool hasRefrScene = worldAtUv(refrUv, refrWorld, refrDist);
        float stRefrCov = smoothstep(0.55, 0.85, texture(uSeeThroughCov, refrUv).a); // FEAT-T62: do not refract masked foreground objects
        if ((hasRefrScene && refrWorld.y > waterY + 0.5) || stRefrCov > 0.1)
        {
            refrUv = baseUv;
            hasRefrScene = hasScene;
            refrWorld = sceneWorld;
            refrFellBack = true;
        }
        refrCol = texture(uSceneColor, refrUv).rgb;

        // FEAT-WATER4 FEAT-WATER4c FEAT-T33 FEAT-T34: blurred, soft caustics (two scales/directions + sine warp + mip bias)
        floorCol = refrCol * mix(vec3(0.84, 0.80, 0.74), vec3(0.92, 0.96, 1.0), smoothstep(4.0, 22.0, waterDepth));
        if (needShallowCaustic && hasRefrScene && refrWorld.y <= waterY) // FEAT-T39 FEAT-T71
        {
            bool rInSb = false;
            float rSbY = sampleSeabedY(refrWorld.xz, rInSb);
            if (rInSb && abs(refrWorld.y - rSbY) < 2.5)
            {
                vec2 sineWarp = vec2(sin(refrWorld.z * 0.045 + time * 0.9), cos(refrWorld.x * 0.042 - time * 0.8)) * 0.025;
                vec2 cUv = refrWorld.xz * 0.0085 + fineGrad * 0.04 + sineWarp;
                float c1 = texture(uSparkleNet, cUv + vec2(time * 0.011, time * 0.007), 1.5).r;
                float c2 = texture(uSparkleNet, (rot38 * cUv) * 1.37 - vec2(time * 0.009, -time * 0.011), 1.5).r;
                float causticNet = smoothstep(0.32, 0.88, c1 * 0.52 + c2 * 0.52);
                float cDepthFade = smoothstep(0.15, 1.4, waterDepth) * (1.0 - smoothstep(5.0, 22.0, waterDepth));
                float cDistFade = 1.0 - smoothstep(80.0, 380.0, waterDist);
                floorCol += vec3(0.95, 0.96, 0.88) * (causticNet * cDepthFade * cDistFade * uWaterParam3.x * netAmt * 0.26);
            }
        }
    }

    vec3 bodyCol = uShallow.rgb; // FEAT-T39
    if (enAbsorb)
    {
        float clarity = clamp(uWaterParam.y, 0.0, 1.0);
        float path = waterDepth / clamp(abs(rd.y), 0.25, 1.0);
        vec3 kAbsorb = vec3(0.055, 0.018, 0.010) * mix(1.4, 0.30, clarity);
        vec3 transmit = exp(-kAbsorb * path);
        float scatterT = 1.0 - exp(-waterDepth * 0.035);
        vec3 scatter = mix(uShallow.rgb, uDeep.rgb, clamp(scatterT, 0.0, 1.0));
        bodyCol = floorCol * transmit + scatter * (vec3(1.0) - transmit);
    }

    // FEAT-T21 FEAT-T33: subtle mid-depth caustic shimmer blended smoothly with water.net
    float deepMask = smoothstep(4.0, 12.0, waterDepth) * (1.0 - smoothstep(14.0, 28.0, waterDepth)) * (1.0 - smoothstep(80.0, 220.0, shoreD));
    if (enCaustic && deepMask > 0.001 && netAmt > 0.001) // FEAT-T39
    {
        vec2 deepNetUv = hitPos.xz * 0.0024;
        float dn1 = texture(uSparkleNet, deepNetUv + vec2(time * 0.006, time * 0.004)).r;
        float dn2 = texture(uSparkleNet, (rot38 * deepNetUv) * 1.18 - vec2(time * 0.005, -time * 0.006)).r;
        float deepNet = pow(smoothstep(0.40, 0.90, dn1 * 0.55 + dn2 * 0.55), 1.5);
        bodyCol += vec3(0.35, 0.78, 0.88) * (deepNet * deepMask * 0.07 * max(uWaterParam3.x, 0.5) * netAmt);
    }
    float rippleShade = clamp(dot(fineGrad, vec2(0.707, -0.707)) * 0.10 * uWaterParam.z * fineFootFade * (1.0 - wildMask * 0.65), -0.12, 0.12);
    bodyCol *= (1.0 + rippleShade);

    // FEAT-WATER4 FEAT-T21 FEAT-T28 FEAT-T29 FEAT-T34: SSR < 300 units capped by quality (4/8/12), sky beyond
    vec3 R = reflect(rd, N);
    R.y = max(R.y, 0.01);
    R = normalize(R);
    vec3 skyFallback = mix(uSkyCol.rgb, mix(uSkyCol.rgb, vec3(0.92, 0.96, 1.0), 0.55), pow(1.0 - clamp(R.y, 0.0, 1.0), 2.5));
    float farRough = clamp(max(waveRough * farMix, detailVarRough) + 0.05 * chopScale, 0.04, 0.62); // FEAT-T28 FEAT-T29 FEAT-T34 FEAT-T35
    float ryGentle = mix(clamp(R.y, 0.06, 0.85), 0.36, clamp(farRough * 1.15, 0.0, 0.75));
    vec3 farSkyRefl = mix(uSkyCol.rgb, mix(uSkyCol.rgb, vec3(0.90, 0.95, 1.0), 0.42), pow(1.0 - clamp(ryGentle, 0.0, 1.0), 1.4) * 0.65);
    vec3 skyRefl = mix(skyFallback, farSkyRefl, wildMask * farMix);
    float ndotv = clamp(dot(N, -rd), 0.0, 1.0);
    float reflectAmt = clamp(uWaterParam3.y, 0.0, 1.0);
    float fresnelBase = max(0.06 * min(reflectAmt * 1.35, 1.0), 0.02 + 0.98 * pow(1.0 - ndotv, 4.2)); // FEAT-T35: stronger facet contrast
    float farFade = smoothstep(1800.0, 11500.0, waterDist); // FEAT-T38: seamless blend to horizon sky
    float fresnel = enSkyRefl ? min(mix(fresnelBase * reflectAmt, max(fresnelBase * reflectAmt, 0.86), smoothstep(450.0, 3400.0, waterDist)), 0.95) : 0.0; // FEAT-T39

    int qual = int(uWaterParam9.w + 0.5);
    float ssrFade = 1.0 - smoothstep(160.0, 320.0, waterDist); // FEAT-T38: wide smooth SSR falloff
    vec3 reflCol = skyRefl; // FEAT-T39
    if (enSsr && ssrFade > 0.001 && (fresnel > 0.0001 || showMode == 3)) // FEAT-T71: skip traceReflection/sampleRealSky when ssrFade == 0
    {
        int ssrSteps = (qual <= 0) ? 4 : ((qual == 1) ? 8 : 12);
        vec3 ssrCol = traceReflection(hitPos, R, waterY, uvMin, uvMax, skyRefl, ssrSteps);
        ssrCol = max(ssrCol, skyRefl * 0.78);
        reflCol = mix(skyRefl, ssrCol, ssrFade);
    }

    // FEAT-T40: smooth depth/distance open-sea gradient + short-wave-only facet variation (no long-wave stripes)
    float twoToneAmt = clamp(uWaterParam12.x, 0.0, 1.0);
    float deepBlend = wildMask * smoothstep(8.0, 48.0, waterDepth);
    if (enTwoTone && deepBlend > 0.001 && farMix > 0.001 && twoToneAmt > 0.001) // FEAT-T39 FEAT-T40
    {
        float depthRich = smoothstep(8.0, 52.0, waterDepth);
        float openSeaDist = smoothstep(220.0, 2600.0, waterDist);
        vec3 baseSea = mix(uShallow.rgb, uDeep.rgb, depthRich * 0.72 + 0.28);
        vec3 richDeep = uDeep.rgb * vec3(0.76, 0.88, 1.04);
        vec3 openCol = mix(baseSea, richDeep, openSeaDist * 0.75);

        vec2 shortGrad = detailGrad + scrollGrad * 0.45;
        vec3 shortN = normalize(vec3(shortGrad.x, 1.0, shortGrad.y));
        float shortNdotV = clamp(dot(shortN, -rd), 0.0, 1.0);
        float shortSun = (uSunDir.w > 0.5) ? clamp(dot(shortN, uSunDir.xyz) * 0.5 + 0.5, 0.0, 1.0) : 0.5;
        float shortFace = clamp(mix(shortNdotV, shortSun, 0.45), 0.0, 1.0) * 2.0 - 1.0;
        float detailResolve = (1.0 - smoothstep(140.0, 720.0, waterDist)) * (1.0 - smoothstep(1.5, 10.0, foot));
        float facetShift = clamp(shortFace * 0.08 * detailResolve, -0.08, 0.08);
        vec3 facetCol = openCol * (1.0 + facetShift * vec3(0.85, 1.0, 1.10));

        bodyCol = mix(bodyCol, facetCol, deepBlend * farMix * twoToneAmt * 0.85);
    }
    bodyCol = mix(bodyCol, reflCol, fresnel);

    if (enGlitter && uSunDir.w > 0.5) // FEAT-T39
    {
        float sparkMask = (1.0 - smoothstep(4.0, 32.0, foot)) * uWaterParam.w;
        if (uWaterParam5.w > 0.0001 || sparkMask > 0.0001) // FEAT-T71
        {
            vec3 L = uSunDir.xyz;
            vec3 V = -rd;
            vec3 H = normalize(L + V);
            float ndoth = max(dot(N, H), 0.0);
            float ndotl = max(dot(N, L), 0.0);
            float rough = clamp(mix(0.04, 0.24, smoothstep(0.5, 24.0, foot)) + 0.04 * chopScale + farRough * 0.48 * wildMask * farMix, 0.03, 0.58); // FEAT-T28 FEAT-T35
            float a2 = rough * rough;
            float denom = ndoth * ndoth * (a2 - 1.0) + 1.0;
            float ggx = a2 / max(3.14159265 * denom * denom, 1e-4);
            float glitter = min(ggx * ndotl * 0.20, 2.8) * uWaterParam5.w;
            float spContrib = 0.0;
            if (sparkMask > 0.0001) // FEAT-T71: skip sparkle fetches when faded out
            {
                float sp1 = texture(uSparkleNet, hitPos.xz * 0.045 + vec2(time * 0.035, time * 0.022)).r;
                float sp2 = texture(uSparkleNet, (rot38 * hitPos.xz) * 0.058 - vec2(time * 0.029, -time * 0.031)).r;
                spContrib = pow(ndoth, 18.0) * smoothstep(0.42, 0.72, sp1 * sp2) * 1.1 * sparkMask;
            }
            bodyCol += vec3(1.0, 0.98, 0.92) * (glitter + spContrib);
        }
    }

    // Light horizon aerial perspective
    if (enHaze) // FEAT-T39
    {
        float hazeAmt = (1.0 - exp(-waterDist * 0.00018 * max(uWaterParam6.y, 0.0))) * wildMask;
        bodyCol = mix(bodyCol, skyRefl, clamp(max(farFade * 0.65, hazeAmt * 0.75), 0.0, 0.85));
    }

    // FEAT-T49: motion-born simulated foam density + sparse open-sea whitecaps (no drawn lines/collars)
    float simFoam = enMaps ? (texture(uFoamSim, arrUv).r * edgeBlend) : 0.0; // FEAT-T71: reuse edgeBlend
    float shoreCover = simFoam;
    float rockCover = simFoam;
    float seaCover = 0.0;
    float totalFoam = 0.0;
    float foamStruct = 0.5; // FEAT-T55
    if (enFoam) // FEAT-T39 FEAT-T49
    {
        float seaMul = wildMask * farMix * (crestFoam + crestGlow * 0.35) * clamp(uWaterParam6.z, 0.0, 2.0) * clamp(uWaterParam10.w, 0.0, 2.0);
        if (!stillMode && seaMul > 0.001) // FEAT-T71: skip vnoise when seaCover == 0
        {
            const mat2 rotSea = mat2(0.5841, 0.8117, -0.8117, 0.5841); // FEAT-T41: 0.947 rad
            float seaNoise = vnoise(rotSea * (hitPos.xz * 0.0085 - wDir * (time * 0.12)));
            float seaPatch = smoothstep(0.52, 0.84, seaNoise);
            seaCover = clamp(seaMul * seaPatch, 0.0, 1.0);
        }
        float foamDensity = clamp(simFoam + seaCover + reactFoamAmt * 0.85, 0.0, 1.0); // FEAT-T52 FEAT-T66: foamamount applied inside samplePorousFoam
        totalFoam = samplePorousFoam(hitPos.xz, time, gDir, foamDensity, foot, foamStruct);
    }
    float hitBeach = enMaps ? obst.a : 1.0; // FEAT-T59
    bool onRockOrSteep = hasScene && (hitBeach < 0.5 || sceneNormalY < 0.35 || (enMaps && reflMap.g < 8.0)); // FEAT-T58 FEAT-T59
    float edgeAlpha = enRefract ? (onRockOrSteep ? 1.0 : smoothstep(0.0, 0.4, waterDepth)) : 1.0; // FEAT-T39 FEAT-T49 FEAT-T58
    vec3 sharpScene = enRefract ? (refrFellBack ? refrCol : texture(uSceneColor, baseUv).rgb) : floorCol; // FEAT-T39 FEAT-T71: reuse refrCol on fallback
    vec3 waterSurface = mix(sharpScene, bodyCol, edgeAlpha);
    float foamSun = (uSunDir.w > 0.5) ? clamp(dot(N, uSunDir.xyz) * 0.5 + 0.5, 0.0, 1.0) : 0.7;
    vec3 foamBase = mix(vec3(0.80, 0.87, 0.94), vec3(0.96, 0.98, 1.0), foamSun) * (0.88 + 0.18 * foamStruct);
    vec3 foamCol = mix(bodyCol, foamBase, smoothstep(0.10, 0.58, totalFoam));
    vec3 finalCol = min(mix(waterSurface, foamCol, totalFoam), vec3(0.96));
    if (showMode == 1) // FEAT-T39: Normal (RGB)
        finalCol = N * 0.5 + 0.5;
    else if (showMode == 2) // FEAT-T39: Water depth (grey)
        finalCol = vec3(clamp(waterDepth / 60.0, 0.0, 1.0));
    else if (showMode == 3) // FEAT-T39: Reflection only
        finalCol = reflCol;
    else if (showMode == 4) // FEAT-T39: Floor only
        finalCol = floorCol;
    else if (showMode == 5) // FEAT-T39: Shore distance (grey)
        finalCol = vec3(clamp(shoreD / 400.0, 0.0, 1.0));
    else if (showMode == 6) // FEAT-T39: Level height (grey)
        finalCol = vec3(clamp((hitLevel - baseLevel) * 0.02 + 0.5, 0.0, 1.0));
    else if (showMode == 7) // FEAT-T43: Arrival time (bands)
    {
        float b = fract(arrival / max(rhythm, 0.5));
        finalCol = mix(vec3(0.05, 0.15, 0.35), vec3(0.25, 0.88, 1.0), 0.5 + 0.5 * sin(b * 6.2831853));
    }
    else if (showMode == 8) // FEAT-T43: Shelter (0..1 grey)
        finalCol = vec3(shelter);
    else if (showMode == 9) // FEAT-T44: Reflected arrival (bands * strength)
    {
        float rb = fract(reflMap.r / max(rhythm, 0.5));
        vec3 rBand = mix(vec3(0.08, 0.05, 0.16), vec3(1.0, 0.72, 0.18), 0.5 + 0.5 * sin(rb * 6.2831853));
        finalCol = rBand * clamp(reflMap.a * 1.35, 0.0, 1.0);
    }
    else if (showMode == 10) // FEAT-T45: Impact points (obstacle edges coloured by impact)
    {
        float edgeMask = 1.0 - smoothstep(4.0, 22.0, reflMap.g);
        vec3 impCol = mix(vec3(0.10, 0.35, 0.95), vec3(1.0, 0.20, 0.10), clamp(reflMap.b, 0.0, 1.0));
        finalCol = mix(vec3(0.04, 0.08, 0.14), impCol, edgeMask * (0.25 + 0.75 * smoothstep(0.05, 0.4, reflMap.b)));
    }
    else if (showMode == 11) // FEAT-T49: Foam density
        finalCol = vec3(clamp(simFoam, 0.0, 1.0));
    else if (showMode == 12) // FEAT-T59: Beach mask (white sand, red rock)
    {
        float bm = enMaps ? obst.a : 1.0;
        finalCol = mix(vec3(0.95, 0.12, 0.10), vec3(0.95, 0.95, 0.95), bm);
    }
    else if (showMode == 13) // FEAT-T60 FEAT-T62: See-through mask
    {
        ivec2 ipW = ivec2(clamp(p, vec2(0.0), uTarget.xy - 1.0));
        float stCovDbg = smoothstep(0.55, 0.85, texelFetch(uSeeThroughCov, ipW, 0).a);
        finalCol = mix(vec3(0.05, 0.05, 0.08), vec3(0.20, 0.95, 0.45), stCovDbg);
    }
    else
    {
        ivec2 ipW = ivec2(clamp(p, vec2(0.0), uTarget.xy - 1.0)); // FEAT-T60 FEAT-T62: add excluded additive light + composite behind see-through objects
        vec4 stSample = texelFetch(uSeeThroughCov, ipW, 0);
        finalCol = min(finalCol + stSample.rgb, vec3(1.0));
        float stCov = smoothstep(0.55, 0.85, stSample.a);
        if (stCov > 0.01)
        {
            float stRawD = texelFetch(uSeeThroughDepth, ipW, 0).r;
            if (stRawD < kSkyDepth)
            {
                vec2 stNdc = (p - uViewport.xy) / uViewport.zw * 2.0 - 1.0;
                vec4 hSt = uWorldFromNdc * vec4(stNdc, stRawD, 1.0);
                if (abs(hSt.w) > 1e-20)
                {
                    float stDist = dot(uCamRowW, vec4(hSt.xyz / hSt.w, 1.0));
                    if (stDist > 0.0 && waterDist > stDist - 0.05)
                    {
                        vec3 stBg = texelFetch(uSceneColor, ipW, 0).rgb;
                        finalCol = mix(finalCol, stBg, clamp(stCov, 0.0, 1.0));
                    }
                }
            }
        }
        if (debugShore)
        {
            float cMod = fract(shoreD / 10.0);
            float cLine = 1.0 - smoothstep(0.0, 0.12, min(cMod, 1.0 - cMod));
            finalCol = mix(finalCol, vec3(0.0, 1.0, 0.2), cLine * 0.75);
            finalCol = mix(finalCol, vec3(1.0, 0.0, 1.0), shoreCover);
        }
        if (uWaterParam6.w > 0.5) // FEAT-T21 FEAT-T30 FEAT-T35: debug view 13 (foam coverage mask + energy)
        {
            vec3 dbg = vec3(shoreCover, rockCover, seaCover);
            vec2 rUvDbg = (hitPos.xz - uWaterParam4.xy) / 256.0;
            if (all(greaterThanEqual(rUvDbg, vec2(0.0))) && all(lessThanEqual(rUvDbg, vec2(1.0))))
            {
                vec4 rD = texture(uRippleTex, rUvDbg);
                dbg += vec3(0.0, clamp(rD.r * 4.0, 0.0, 1.0), clamp(rD.b * 2.0, 0.0, 1.0));
            }
            finalCol = mix(finalCol * 0.25, clamp(dbg, 0.0, 1.0), 0.88);
        }
    }
    oColor = vec4(finalCol, 1.0);
}
