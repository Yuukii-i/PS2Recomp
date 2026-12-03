#version 450

// FEAT-VOLFOG FEAT-VOLFOG2: froxel light & density pass (160x90x64 packed as 8x8 tiles in 1280x720 RGBA16F).
layout(set = 0, binding = 0) uniform sampler2D uPrevFogLight;
layout(set = 0, binding = 1) uniform sampler2DShadow uSunMap;
layout(set = 0, binding = 2) uniform sampler2DShadow uFarMap;
layout(set = 0, binding = 4) uniform sampler2D uPrevFogLightNonHaze; // FEAT-VOLFOG2

layout(std140, set = 0, binding = 3) uniform FogLightUniforms {
    mat4 uWorldFromNdc;
    mat4 uPrevClipFromWorld;
    mat4 uSunFromWorld;
    mat4 uFarFromWorld;
    vec4 uCamPos;       // xyz = camPos, w = range
    vec4 uPrevCamPos;   // xyz = prevCamPos, w = histValid (0/1)
    vec4 uViewport;     // x, y, width, height
    vec4 uSunDir;       // xyz = toward sun, w = valid (>0.5)
    vec4 uScenery;      // near shadow map info
    vec4 uFarScenery;   // far shadow map info
    vec4 uFogvParam0;   // x = density, y = start, z = base, w = falloff
    vec4 uFogvColor;    // rgb = ambient color, w = sunFocus
    vec4 uFogvSunCol;   // rgb = sunColor, w = sunAmount
    vec4 uLayer0;       // x = layer.on (0/1), y = layer.top, z = layer.soft, w = layer.density
    vec4 uLayer1;       // x = billow, y = size, z = windOffX, w = windOffZ
    vec4 uExtra;        // x = frameIdx, y = blendAlpha (~0.9), z = lampAmount, w = cellWidthPerDist
    vec4 uMistInfo;     // FEAT-VOLFOG2: x = count, y = time s, z = wisp, w = 0
    vec4 uMistDrift;    // FEAT-VOLFOG2: xyz = primary drift offset, w = breath
    vec4 uMistDrift2;   // FEAT-VOLFOG2: xyz = slower 2nd octave drift offset, w = 0
    vec4 uMistPosR[128]; // FEAT-VOLFOG2: xyz = pos, w = radius
    vec4 uMistColH[128]; // FEAT-VOLFOG2: rgb = color, w = height
    vec4 uMistDens[32];  // FEAT-VOLFOG2: 4 densities per vec4
    vec4 uLampInfo;      // FEAT-VOLFOG2: x = count
    vec4 uLampPosRadius[32]; // FEAT-VOLFOG2: xyz = pos, w = radius
    vec4 uLampColor[32];     // FEAT-VOLFOG2: rgb = color, w = intensity
    vec4 uFogvRes;           // FEAT-T8: x = froxW, y = froxH, z = steps, w = 0
};

layout(location = 0) out vec4 oLight;
layout(location = 1) out vec4 oLightNonHaze; // FEAT-VOLFOG2

const float kNear = 2.0;

float hash31(vec3 p)
{
    p = fract(p * 0.1031);
    p += dot(p, p.yzx + 33.33);
    return fract((p.x + p.y) * p.z);
}

float noise3D(vec3 p)
{
    vec3 i = floor(p);
    vec3 f = fract(p);
    vec3 u = f * f * (3.0 - 2.0 * f);
    float n000 = hash31(i + vec3(0.0, 0.0, 0.0));
    float n100 = hash31(i + vec3(1.0, 0.0, 0.0));
    float n010 = hash31(i + vec3(0.0, 1.0, 0.0));
    float n110 = hash31(i + vec3(1.0, 1.0, 0.0));
    float n001 = hash31(i + vec3(0.0, 0.0, 1.0));
    float n101 = hash31(i + vec3(1.0, 0.0, 1.0));
    float n011 = hash31(i + vec3(0.0, 1.0, 1.0));
    float n111 = hash31(i + vec3(1.0, 1.0, 1.0));
    float nx00 = mix(n000, n100, u.x);
    float nx10 = mix(n010, n110, u.x);
    float nx01 = mix(n001, n101, u.x);
    float nx11 = mix(n011, n111, u.x);
    return mix(mix(nx00, nx10, u.y), mix(nx01, nx11, u.y), u.z);
}

float shadowAt(vec3 wp)
{
    if (uSunDir.w <= 0.5)
        return 1.0;
    if (uScenery.x > 0.5)
    {
        vec4 scNear = uSunFromWorld * vec4(wp, 1.0);
        vec2 uvNear = scNear.xy * 0.5 + 0.5;
        float depthNear = scNear.z - 1.5 / max(uScenery.w, 1.0);
        if (uvNear.x > 0.0 && uvNear.x < 1.0 && uvNear.y > 0.0 && uvNear.y < 1.0 && depthNear > 0.0 && depthNear < 1.0)
            return texture(uSunMap, vec3(uvNear, depthNear));
    }
    if (uFarScenery.x > 0.5)
    {
        vec4 scFar = uFarFromWorld * vec4(wp, 1.0);
        vec2 uvFar = scFar.xy * 0.5 + 0.5;
        float depthFar = scFar.z - 2.0 / max(uFarScenery.w, 1.0);
        if (uvFar.x > 0.0 && uvFar.x < 1.0 && uvFar.y > 0.0 && uvFar.y < 1.0 && depthFar > 0.0 && depthFar < 1.0)
            return texture(uFarMap, vec3(uvFar, depthFar));
    }
    return 1.0;
}

vec4 fetchPrevSlice(sampler2D tex, int k, ivec2 c0, ivec2 c1, vec2 f2, ivec2 froxSz) // FEAT-T8
{
    ivec2 tile = ivec2(k & 7, k >> 3) * froxSz;
    vec4 v00 = texelFetch(tex, tile + c0, 0);
    vec4 v10 = texelFetch(tex, tile + ivec2(c1.x, c0.y), 0);
    vec4 v01 = texelFetch(tex, tile + ivec2(c0.x, c1.y), 0);
    vec4 v11 = texelFetch(tex, tile + c1, 0);
    return mix(mix(v00, v10, f2.x), mix(v01, v11, f2.x), f2.y);
}

void main()
{
    int fw = max(int(uFogvRes.x + 0.5), 32); // FEAT-T8
    int fh = max(int(uFogvRes.y + 0.5), 18);
    int steps = clamp(int(uFogvRes.z + 0.5), 8, 64);
    ivec2 froxSz = ivec2(fw, fh);
    ivec2 pix = ivec2(gl_FragCoord.xy);
    int tx = pix.x / fw;
    int ty = pix.y / fh;
    int cx = pix.x - tx * fw;
    int cy = pix.y - ty * fh;
    int slice = ty * 8 + tx;
    if (slice >= steps)
    {
        oLight = vec4(0.0);
        oLightNonHaze = vec4(0.0);
        return;
    }

    vec2 cellUv = (vec2(cx, cy) + 0.5) / vec2(float(fw), float(fh));
    vec2 ndc = cellUv * 2.0 - 1.0;

    vec3 viewDir = vec3(0.0, 0.0, 1.0);
    vec4 hNear = uWorldFromNdc * vec4(ndc, 0.2, 1.0);
    vec4 hFar = uWorldFromNdc * vec4(ndc, 0.8, 1.0);
    if (abs(hNear.w) > 1e-20 && abs(hFar.w) > 1e-20)
    {
        vec3 d = (hFar.xyz / hFar.w) - (hNear.xyz / hNear.w);
        float len = length(d);
        if (len > 1e-6)
            viewDir = d / len;
    }

    float zFar = max(uCamPos.w, 10.0);
    float jitter = fract(52.9829189 * fract(dot(vec2(cx, cy) + uExtra.x * vec2(5.588238, 5.588238), vec2(0.06711056, 0.00583715))));
    float kSample = float(slice) + jitter;
    float dSample = kNear * pow(zFar / kNear, kSample / float(steps)); // FEAT-T8
    vec3 wp = uCamPos.xyz + viewDir * dSample;

    // Haze density
    float hazeStart = max(uFogvParam0.y, 0.0);
    float hazeFade = (hazeStart > 1e-3) ? smoothstep(hazeStart, hazeStart + max(hazeStart * 0.25, 25.0), dSample) : 1.0;
    float hazeHeight = exp(-max(0.0, wp.y - uFogvParam0.z) / max(uFogvParam0.w, 1.0));
    float hazeDens = max(uFogvParam0.x, 0.0) * hazeFade * hazeHeight;

    // Cloud layer density
    float layerDens = 0.0;
    float layerDarken = 1.0;
    if (uLayer0.x > 0.5)
    {
        vec3 np = (wp + vec3(uLayer1.z, 0.0, uLayer1.w)) / max(uLayer1.y, 1.0);
        float nVal = noise3D(np) * 0.65 + noise3D(np * 2.1 + 13.7) * 0.35;
        float surfY = uLayer0.y + (nVal * 2.0 - 1.0) * uLayer1.x;
        float depthBelow = surfY - wp.y;
        float mask = smoothstep(0.0, max(uLayer0.z, 1.0), depthBelow);
        layerDens = max(uLayer0.w, 0.0) * mask;
        layerDarken = mix(1.0, 0.30, clamp(depthBelow / max(uLayer0.z * 3.0, 60.0), 0.0, 1.0));
    }

    // Painted volumes ("puffs") // FEAT-VOLFOG2
    float puffDens = 0.0;
    vec3 puffTint = vec3(1.0);
    int puffCount = clamp(int(uMistInfo.x + 0.5), 0, 128);
    if (puffCount > 0)
    {
        float puffDensSum = 0.0;
        vec3 puffColSum = vec3(0.0);
        float refRad = 0.0;
        for (int i = 0; i < puffCount; ++i)
        {
            vec3 dp = wp - uMistPosR[i].xyz;
            float rad = max(uMistPosR[i].w, 1.0);
            float hgt = max(uMistColH[i].w, 1.0);
            float maxR = max(rad, hgt);
            if (dot(dp, dp) >= maxR * maxR)
                continue;
            vec3 dS = vec3(dp.x, dp.y * (rad / hgt), dp.z);
            float r2 = dot(dS, dS) / (rad * rad);
            if (r2 >= 1.0)
                continue;
            float dens = uMistDens[i >> 2][i & 3];
            if (dens <= 0.0)
                continue;
            float falloff = (1.0 - r2) * (1.0 - r2);
            float breathMul = 1.0 + uMistDrift.w * sin(uMistInfo.y * 0.35 + float(i) * 1.7);
            float d = dens * falloff * breathMul;
            puffDensSum += d;
            puffColSum += uMistColH[i].rgb * d;
            if (refRad <= 0.0)
                refRad = rad;
        }
        if (puffDensSum > 0.0)
        {
            float scaleR = max(refRad, 1.0) * 0.6;
            float n1 = noise3D((wp - uMistDrift.xyz) / scaleR);
            float n2 = noise3D((wp - uMistDrift2.xyz) / (scaleR * 1.9));
            float n = n1 * 0.68 + n2 * 0.32;
            float wispTerm = mix(1.0, smoothstep(0.3, 0.7, n) * 2.0, uMistInfo.z);
            puffDens = puffDensSum * wispTerm / 120.0;
            puffTint = puffColSum / puffDensSum;
        }
    }

    // Lamps once per cell (all fog types, no shadow/layerDarken, softened for small radii) // FEAT-VOLFOG3
    float nonHazeDens = layerDens + puffDens;
    float totalDens = hazeDens + nonHazeDens;
    vec3 cellLamp = vec3(0.0);
    float lampAmt = max(uExtra.z, 0.0);
    if (totalDens > 0.0 && lampAmt > 0.0)
    {
        int lampCount = clamp(int(uLampInfo.x + 0.5), 0, 32);
        float minR = 2.0 * dSample * max(uExtra.w, 1e-5);
        for (int li = 0; li < lampCount; ++li)
        {
            float lr = uLampPosRadius[li].w;
            if (lr <= 1e-5)
                continue;
            float effR = max(lr, minR);
            float ld = length(uLampPosRadius[li].xyz - wp);
            if (ld < effR)
            {
                float lt = ld / effR;
                float lf = 1.0 - lt * lt;
                lf *= lf;
                float scaleI = (lr * lr) / (effR * effR);
                cellLamp += uLampColor[li].rgb * (uLampColor[li].w * scaleI) * lf;
            }
        }
        cellLamp *= lampAmt;
    }

    // Lighting: sun + shadow + HG phase (normalised so 0 = even) + ambient
    float vis = shadowAt(wp);
    float g = clamp(uFogvColor.w, 0.0, 0.9);
    float cosTheta = (uSunDir.w > 0.5) ? dot(viewDir, uSunDir.xyz) : 0.0;
    float hg = (1.0 - g * g) / pow(max(1.0 + g * g - 2.0 * g * cosTheta, 0.05), 1.5);
    vec3 sunTerm = (uSunDir.w > 0.5) ? (uFogvSunCol.rgb * vis * hg * max(uFogvSunCol.w, 0.0)) : vec3(0.0);
    vec3 ambTerm = uFogvColor.rgb;
    vec3 baseLight = sunTerm + ambTerm;

    vec3 nonHazeScat = (baseLight * layerDarken + cellLamp) * layerDens + (baseLight * puffTint + cellLamp) * puffDens;
    vec3 totalScat = (baseLight + cellLamp) * hazeDens + nonHazeScat;

    vec4 cur = vec4(totalScat, totalDens);
    vec4 curNonHaze = vec4(nonHazeScat, nonHazeDens);

    // Temporal reprojection with previous frame atlas
    if (uPrevCamPos.w > 0.5)
    {
        vec4 prevClip = uPrevClipFromWorld * vec4(wp, 1.0);
        if (prevClip.w > 0.01)
        {
            vec2 prevNdc = prevClip.xy / prevClip.w;
            if (abs(prevNdc.x) <= 1.0 && abs(prevNdc.y) <= 1.0)
            {
                float prevDist = length(wp - uPrevCamPos.xyz);
                if (prevDist >= kNear && prevDist <= zFar)
                {
                    float prevKf = clamp(float(steps) * log(prevDist / kNear) / log(zFar / kNear) - 0.5, 0.0, float(steps - 1));
                    int k0 = int(floor(prevKf));
                    int k1 = min(k0 + 1, steps - 1);
                    float fk = prevKf - float(k0);
                    vec2 prevUv = prevNdc * 0.5 + 0.5;
                    vec2 pfxy = prevUv * vec2(float(fw), float(fh)) - 0.5;
                    ivec2 pc0 = ivec2(clamp(floor(pfxy), vec2(0.0), vec2(float(fw - 1), float(fh - 1))));
                    ivec2 pc1 = ivec2(clamp(vec2(pc0) + 1.0, vec2(0.0), vec2(float(fw - 1), float(fh - 1))));
                    vec2 pf2 = clamp(pfxy - vec2(pc0), vec2(0.0), vec2(1.0));
                    float blendA = clamp(uExtra.y, 0.0, 0.95);
                    vec4 prevVal = mix(fetchPrevSlice(uPrevFogLight, k0, pc0, pc1, pf2, froxSz),
                                       fetchPrevSlice(uPrevFogLight, k1, pc0, pc1, pf2, froxSz), fk);
                    cur = mix(cur, prevVal, blendA);
                    vec4 prevNH = mix(fetchPrevSlice(uPrevFogLightNonHaze, k0, pc0, pc1, pf2, froxSz),
                                      fetchPrevSlice(uPrevFogLightNonHaze, k1, pc0, pc1, pf2, froxSz), fk);
                    curNonHaze = mix(curNonHaze, prevNH, blendA);
                }
            }
        }
    }

    oLight = cur;
    oLightNonHaze = curNonHaze;
}
