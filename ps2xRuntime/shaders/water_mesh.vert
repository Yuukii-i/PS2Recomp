#version 450
// FEAT-T34: camera-centred polar water mesh with analytical wave displacement

layout(location = 0) in vec3 inPos; // xy = local polar xz offset, z = radial vertex spacing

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
    vec4 uWaterExtra;   // x = time (s), y = keepFoam (0/1), z = debugShore (0/1), w = foamwidth
    vec4 uWaterParam2;  // x = foamamount, y = runup, z = rhythm, w = wet
    vec4 uWaterParam3;  // x = caustics, y = reflect, z = wild, w = offset
    vec4 uWaterParam4;  // x = rippleOriginX, y = rippleOriginZ, z = react, w = reactfoam
    vec4 uWaterParam5;  // x = reactdisp, y = swellsize, z = swellspeed, w = farsun
    vec4 uWaterParam6;  // x = farchop, y = farhaze, z = farfoam, w = debugRipple (0/1)
    vec4 uWaterParam7;  // x = patch0, y = patch1, z = patch2, w = farmix
    vec4 uWaterParam8;  // x = winddirRad, y = farheight, z = net, w = contact
    vec4 uWaterParam9;  // x = shorebend, y = shorewaves, z = obstfoam, w = quality
    vec4 uWaterParam10; // x = detail, y = shorefoam, z = rockfoam, w = seafoam // FEAT-T35
    vec4 uWaterParam11; // x = spread, y = groups, z = debugMask, w = showMode // FEAT-T37 FEAT-T39
    vec4 uWaterParam12; // x = twotone, y = shorespeed, z = mode (0=sea, 1=still), w = crash // FEAT-T40 FEAT-T43 FEAT-T44
    vec4 uWaterParam13; // x = reflectwave, y = backwash, z = clipS0, w = clipKRing // FEAT-T44 FEAT-T46
};

layout(set = 0, binding = 3) uniform sampler2D uSeabed; // FEAT-T42 FEAT-T43
layout(set = 0, binding = 7) uniform sampler2D uShoreDist;
layout(set = 0, binding = 8) uniform sampler2D uWaterHeight;
layout(set = 0, binding = 9) uniform sampler2D uRippleTex;
layout(set = 0, binding = 13) uniform sampler2D uCoastTravel;
layout(set = 0, binding = 14) uniform sampler2D uObstEnergy;
layout(set = 0, binding = 17) uniform sampler2D uArrivalMap; // FEAT-T43
layout(set = 0, binding = 18) uniform sampler2D uReflectMap; // FEAT-T44

layout(location = 0) out vec3 outWorldPos;
layout(location = 1) out vec2 outUndispXz; // FEAT-T46: undisplaced world XZ for map lookups
layout(location = 2) out float outRipH; // FEAT-T67: applied ripple displacement for depth/shading guard

float sampleBilinearR32Lod(sampler2D tex, vec2 uv) // FEAT-T47
{
    ivec2 sz = textureSize(tex, 0);
    vec2 p = clamp(uv, vec2(0.0), vec2(1.0)) * vec2(sz) - 0.5;
    ivec2 i0 = clamp(ivec2(floor(p)), ivec2(0), sz - 1);
    ivec2 i1 = min(i0 + 1, sz - 1);
    vec2 f = clamp(p - vec2(i0), vec2(0.0), vec2(1.0));
    float v00 = texelFetch(tex, i0, 0).r;
    float v10 = texelFetch(tex, ivec2(i1.x, i0.y), 0).r;
    float v01 = texelFetch(tex, ivec2(i0.x, i1.y), 0).r;
    float v11 = texelFetch(tex, i1, 0).r;
    return mix(mix(v00, v10, f.x), mix(v01, v11, f.x), f.y);
}

float mapEdgeBlend(vec2 xz)
{
    vec2 d = min(xz - uSeabedBounds.xy, (uSeabedBounds.xy + uSeabedBounds.zw) - xz);
    return smoothstep(0.0, 200.0, min(d.x, d.y));
}

float sampleShoreDistLod(vec2 xz)
{
    vec2 uv = (xz - uSeabedBounds.xy) / max(uSeabedBounds.zw, vec2(1.0));
    if (all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0))))
        return mix(1000.0, textureLod(uShoreDist, uv, 0.0).r, mapEdgeBlend(xz));
    return 1000.0;
}

float sampleWaterLevelLod(vec2 xz)
{
    vec2 uv = (xz - uSeabedBounds.xy) / max(uSeabedBounds.zw, vec2(1.0));
    if (all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0))))
        return mix(uWaterParam.x, textureLod(uWaterHeight, uv, 0.0).r + uWaterParam3.w, mapEdgeBlend(xz));
    return uWaterParam.x;
}

float sampleCoastTravelLod(vec2 xz)
{
    vec2 uv = (xz - uSeabedBounds.xy) / max(uSeabedBounds.zw, vec2(1.0));
    if (all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0))))
        return mix(1000.0, textureLod(uCoastTravel, uv, 0.0).r, mapEdgeBlend(xz));
    return 1000.0;
}

float sampleObstEnergyLod(vec2 xz)
{
    vec2 uv = (xz - uSeabedBounds.xy) / max(uSeabedBounds.zw, vec2(1.0));
    if (all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0))))
        return mix(1.0, textureLod(uObstEnergy, uv, 0.0).r, mapEdgeBlend(xz));
    return 1.0;
}

float sampleRippleHeightLod(vec2 xz)
{
    if (uWaterParam4.z <= 0.001)
        return 0.0;
    vec2 rUv = (xz - uWaterParam4.xy) / 256.0;
    if (!(all(greaterThan(rUv, vec2(0.01))) && all(lessThan(rUv, vec2(0.99)))))
        return 0.0;
    vec2 edge = min(rUv, 1.0 - rUv);
    float fade = smoothstep(0.01, 0.08, min(edge.x, edge.y));
    return textureLod(uRippleTex, rUv, 0.0).r * fade;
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

float swellPhase(float time, vec2 xz, float rhythm)
{
    float phaseOff = 0.22 * sin(xz.x * 0.0045 + xz.y * 0.0031) + 0.14 * cos(xz.x * 0.0023 - xz.y * 0.0052);
    return fract(time / max(rhythm, 0.5) + phaseOff);
}

float swellWave(float p)
{
    float q = (p < 0.32) ? (p / 0.32) : ((1.0 - p) / 0.68);
    return q * q * (3.0 - 2.0 * q);
}

void evalStylisedWavesVert(vec2 xz, float time, float swellSz, float windRad, float swellSpd,
                           float hScale, float vSpacing, float shoreD, float coastTau, float energyScale,
                           out float outH, out vec2 outDispXz) // FEAT-T37: 16-component Gerstner wind-sea spectrum
{
    outH = 0.0;
    outDispXz = vec2(0.0);
    if (hScale <= 0.001 || energyScale <= 0.001)
        return;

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

    float spread = clamp(uWaterParam11.x, 0.0, 2.0);
    float groups = clamp(uWaterParam11.y, 0.0, 2.0);
    const mat2 rotWarp = mat2(0.74451, 0.66761, -0.66761, 0.74451); // FEAT-T41: 0.731 rad
    float warp = (vnoise(rotWarp * (xz * 0.0032) + vec2(time * 0.018, -time * 0.013)) - 0.5) * 2.6;
    float spdScale = max(swellSpd, 0.0);
    float wlScale = max(swellSz, 0.25);
    float bendT = 1.0 - smoothstep(15.0, max(uWaterParam9.x, 25.0), shoreD);

    // 4 low-frequency band envelopes advected at distinct directions & speeds // FEAT-T41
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

    for (int i = 0; i < 16; ++i)
    {
        float wl = baseWl[i] * wlScale;
        float nyqFade = 1.0 - smoothstep(wl / 6.0, wl / 4.0, vSpacing); // FEAT-T38: fade below 6 verts/wl (0 at 4)
        if (nyqFade <= 0.0001)
            continue;
        float k = 6.2831853 / wl;
        float omega = sqrt(98.1 * k) * spdScale;
        float ang = windRad + angOff[i] * spread * (1.0 - 0.75 * bendT);
        vec2 dir = vec2(cos(ang), sin(ang));

        float grp = bandEnv[i >> 2];
        float amp = baseH[i] * hScale * grp * energyScale * (1.0 + 0.18 * bendT) * nyqFade;

        float phOpen = dot(dir, xz) * k + randPh[i] + warp * (0.55 + 0.08 * float(i));
        float phCoast = -coastTau * k * (1.0 + 0.35 * bendT) + randPh[i] * 0.35 + warp * 0.35;
        float ph = mix(phOpen, phCoast, bendT * 0.85) - omega * time;

        float s = sin(ph);
        float c = cos(ph);
        outH += amp * s;
        float horizAmp = min(amp, 0.28 / k) * (1.0 - 0.5 * bendT);
        outDispXz += dir * (horizAmp * c);
    }
    outH = clamp(outH, -10.0 * hScale, 12.0 * hScale);
    float dLen = length(outDispXz);
    float maxDisp = 6.0 * hScale;
    if (dLen > maxDisp && dLen > 1e-4)
        outDispXz *= (maxDisp / dLen);
}

void main()
{
    uint dbgMask = uint(uWaterParam11.z + 0.5); // FEAT-T39
    bool enWaveGeom = (dbgMask & (1u << 4u)) != 0u;
    bool enRipple   = (dbgMask & (1u << 5u)) != 0u;
    bool enSwellH   = (dbgMask & (1u << 15u)) != 0u;
    bool enMaps     = (dbgMask & (1u << 16u)) != 0u;

    float s0 = max(uWaterParam13.z, 0.5); // FEAT-T46 FEAT-T48: world-stable nested clipmap + geomorphing
    float kOuter = max(uWaterParam13.w, 16.0); // H cells for ALL levels
    float lvl = max(inPos.z, 0.0);
    float cellSize = s0 * exp2(lvl);
    float snapStep = 2.0 * cellSize;
    vec2 snapCenter = floor(uCamPos.xz / snapStep + 0.5) * snapStep;
    vec2 xz = snapCenter + inPos.xy * cellSize;
    float rCheb = max(abs(inPos.x), abs(inPos.y));
    float morph = smoothstep(0.75 * kOuter, kOuter - 2.0, rCheb);
    vec2 coarseXz = floor(xz / snapStep + 0.5) * snapStep;
    xz = mix(xz, coarseXz, morph);
    float effSpacing = mix(cellSize, 2.0 * cellSize, morph);

    float time = uWaterExtra.x;
    float localLevel = enMaps ? sampleWaterLevelLod(xz) : uWaterParam.x;
    float shoreD = enMaps ? sampleShoreDistLod(xz) : 1000.0;
    float coastTau = enMaps ? sampleCoastTravelLod(xz) : 1000.0;
    float obstE = enMaps ? sampleObstEnergyLod(xz) : 1.0;

    bool stillMode = uWaterParam12.z > 0.5; // FEAT-T43: 0=sea with waves, 1=still water
    vec2 dGuideEdge = min(xz - uSeabedBounds.xy, (uSeabedBounds.xy + uSeabedBounds.zw) - xz);
    float guideWeight = stillMode ? 0.0 : smoothstep(80.0, 420.0, min(dGuideEdge.x, dGuideEdge.y)); // >= 300 unit transition

    float farMix = clamp(uWaterParam7.w, 0.0, 1.0);
    float farHScale = clamp(uWaterParam8.y, 0.0, 3.0);
    float sFade = mix(smoothstep(80.0, 300.0, shoreD), 1.0, guideWeight) * farMix;
    float dFade = 1.0 - smoothstep(3500.0, 14000.0, length(xz - uCamPos.xz));
    float waveH = 0.0;
    vec2 waveDispXz = vec2(0.0);
    if (enWaveGeom && !stillMode)
    {
        evalStylisedWavesVert(xz, time, max(uWaterParam5.y, 0.25), uWaterParam8.x,
                              max(uWaterParam5.z, 0.0), farHScale * sFade * dFade,
                              effSpacing, 1000.0, coastTau, mix(obstE, 1.0, guideWeight), waveH, waveDispXz);
    }

    vec2 arrUv = clamp((xz - uSeabedBounds.xy) / max(uSeabedBounds.zw, vec2(1.0)), vec2(0.0), vec2(1.0));
    float mapLod = clamp(log2(max(effSpacing / 10.0, 1.0)), 0.0, 4.0);
    vec4 arr = enMaps ? textureLod(uArrivalMap, arrUv, mapLod) : vec4(0.0, cos(uWaterParam8.x), sin(uWaterParam8.x), 1.0); // FEAT-T43 FEAT-T46
    float arrival = arr.r;
    float shelter = clamp(arr.a, 0.0, 1.0);
    float rhythm = max(uWaterParam2.z, 0.5);
    float shoreSpeed = max(uWaterParam12.y, 0.05);
    float tScaled = time * shoreSpeed;

    float bayH = 0.0;
    float swashH = 0.0;
    float sbY = enMaps ? sampleBilinearR32Lod(uSeabed, arrUv) : (localLevel - 20.0); // FEAT-T46: bilinear seabed lookup
    float depth = max(localLevel - sbY, 0.0);
    float meshFade14 = 1.0 - smoothstep(3.0, 6.0, effSpacing); // FEAT-T46: filter fine features by cell spacing
    float meshFadeRefl = 1.0 - smoothstep(6.0, 16.0, effSpacing);
    float meshFadeSw = 1.0 - smoothstep(4.0, 10.0, effSpacing);
    float meshFadeRip = 1.0 - smoothstep(3.5, 9.0, effSpacing); // FEAT-T66: keep full ripple disp at L0 for all quality levels
    if (!stillMode) // FEAT-T43 FEAT-T44: forward-moving guided waves + obstacle crash + reflected waves + beach swash
    {
        vec4 reflMap = enMaps ? textureLod(uReflectMap, arrUv, mapLod) : vec4(0.0, 120.0, 0.0, 0.0);
        float reflArr = reflMap.r;
        float obstDist = reflMap.g;
        float impact = reflMap.b;
        float reflStr = reflMap.a;

        float ph = (tScaled - arrival) / rhythm;
        float u = fract(ph);
        float frontUp = smoothstep(0.45, 0.72, u);
        float backDn = 1.0 - smoothstep(0.72, 1.0, u);
        float crest1 = (u < 0.72) ? (frontUp * (u >= 0.45 ? 1.0 : 0.0)) : backDn;
        float ph2 = fract(ph * 1.65 + 0.37);
        float crest2 = (ph2 < 0.70) ? smoothstep(0.42, 0.70, ph2) : (1.0 - smoothstep(0.70, 1.0, ph2));
        const mat2 rotGrp = mat2(0.8364, 0.5481, -0.5481, 0.8364);
        vec2 gDir = (dot(arr.gb, arr.gb) > 1e-4) ? normalize(arr.gb) : vec2(cos(uWaterParam8.x), sin(uWaterParam8.x));
        float grp = 0.72 + 0.38 * vnoise(rotGrp * (xz * 0.008) - gDir * (tScaled * 0.04));
        float shoal = (1.0 + 0.35 * smoothstep(14.0, 3.5, depth)) * smoothstep(0.15, 2.2, depth);
        float shoreWaves = clamp(uWaterParam9.y, 0.0, 2.0);
        float edgeProx = 1.0 - smoothstep(0.0, 14.0, obstDist); // FEAT-T45: ~10-14 unit contact band
        float facing = smoothstep(0.05, 0.85, impact);
        float glancing = smoothstep(0.0, 0.35, impact) * 0.35;
        float hitWeight = max(facing, glancing);

        float grow = 1.0 + 0.55 * edgeProx * facing * meshFade14;
        bayH = ((crest1 * 2.0 - 1.0) * 0.80 + (crest2 * 2.0 - 1.0) * 0.22 * meshFadeRefl) * 0.95 * shoreWaves * farHScale * shelter * grp * shoal * grow * meshFadeRefl;

        // Reflected wave (~1 unit at reflectwave=1, not limited by ankle-depth cap)
        float rPh = fract((tScaled - reflArr) / rhythm);
        float rCrest = (rPh < 0.70) ? smoothstep(0.42, 0.70, rPh) : (1.0 - smoothstep(0.70, 1.0, rPh));
        float reflH = (rCrest * 2.0 - 1.0) * 1.05 * reflStr * clamp(uWaterParam13.x, 0.0, 2.0) * smoothstep(0.05, 0.6, depth) * meshFadeRefl;

        // Obstacle crash / run-up (~3 units above rest at crash=1, ~6 at crash=2; never on sandy beach)
        float runupShape = pow(crest1, 1.6) - 0.22 * (1.0 - crest1) * smoothstep(0.72, 0.95, u);
        float crashH = runupShape * 3.10 * grp * edgeProx * hitWeight * clamp(uWaterParam12.w, 0.0, 2.0) * meshFade14;

        float backwashScale = (shoreD < 30.0) ? mix(0.35, 1.0, clamp(uWaterParam13.y, 0.0, 1.0)) : 1.0;
        bayH = clamp(bayH, -depth * 0.4 * backwashScale, depth * 0.4) + reflH + crashH;

        if (enSwellH && shoreD < 36.0)
        {
            float sandOnly = enMaps ? textureLod(uObstEnergy, arrUv, 0.0).a : 1.0; // FEAT-T59: smooth beachMask (0=rock, 1=sand)
            const mat2 rotSw = mat2(0.6137, 0.7895, -0.7895, 0.6137);
            float swPh = fract(ph + 0.18 * vnoise(rotSw * (xz * 0.015)));
            float q = (swPh < 0.35) ? (swPh / 0.35) : ((1.0 - swPh) / 0.65);
            float swSheet = q * q * (3.0 - 2.0 * q);
            float backDip = 0.35 * clamp(uWaterParam13.y, 0.0, 1.0) * (1.0 - swSheet) * (1.0 - smoothstep(2.0, 14.0, shoreD));
            swashH = uWaterParam2.y * (swSheet - backDip) * (1.0 - smoothstep(4.0, 34.0, shoreD)) * shelter * meshFadeSw * sandOnly;
        }
    }
    float finalWaveH = enWaveGeom ? mix(waveH, bayH, guideWeight) : 0.0;
    vec2 finalDispXz = enWaveGeom ? (waveDispXz * (1.0 - guideWeight)) : vec2(0.0);
    float ripH = enRipple ? (sampleRippleHeightLod(xz) * uWaterParam5.x * 1.35 * meshFadeRip) : 0.0; // FEAT-T66
    // FEAT-T67: hard depth limit with soft knee (no flat-bottomed disc) + upward limit
    float maxDown = min(0.35, 0.25 * depth);
    if (ripH < 0.0)
        ripH = (maxDown > 1e-5) ? (-maxDown * tanh((-ripH) / maxDown)) : 0.0;
    else if (ripH > 0.0)
        ripH = 0.9 * tanh(ripH / 0.9);

    vec3 worldPos = vec3(xz.x + finalDispXz.x, localLevel + swashH + ripH + finalWaveH - 0.02 * lvl, xz.y + finalDispXz.y); // FEAT-T48: finer level wins depth test without z-fighting
    outWorldPos = worldPos;
    outUndispXz = xz; // FEAT-T46
    outRipH = ripH; // FEAT-T67
    vec4 clipPos = uClipFromWorld * vec4(worldPos, 1.0);
    if (clipPos.w > 0.0) // FEAT-T38: keep far vertices inside clip volume (no far-plane arc cut)
        clipPos.z = min(clipPos.z, clipPos.w * 0.99999);
    gl_Position = clipPos;
}
