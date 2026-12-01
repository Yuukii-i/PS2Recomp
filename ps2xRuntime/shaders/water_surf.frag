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
    vec4 uWaterExtra;   // x = time (s), y = keepFoam (0/1), z = debugShore (0/1), w = foamwidth // FEAT-WATER3c
    vec4 uWaterParam2;  // x = foamamount, y = runup, z = rhythm, w = wet // FEAT-WATER3
};

layout(set = 0, binding = 1) uniform sampler2D uSceneColor;
layout(set = 0, binding = 2) uniform sampler2D uSceneDepth;
layout(set = 0, binding = 3) uniform sampler2D uSeabed;
layout(set = 0, binding = 4) uniform sampler2D uFoamMask;
layout(set = 0, binding = 5) uniform sampler2D uSparkleNet; // FEAT-WATER2b
layout(set = 0, binding = 6) uniform sampler2D uWaveGrad; // FEAT-WATER2c
layout(set = 0, binding = 7) uniform sampler2D uShoreDist; // FEAT-WATER3

layout(location = 0) out vec4 oColor;

const float kSkyDepth = 0.9999999;
const float kSkyDistance = 50000.0;

vec2 sampleWaveGrad(vec2 uv) // FEAT-WATER2c
{
    return (texture(uWaveGrad, uv).rg - 0.5) * 3.0;
}

float sampleBilinearR32(sampler2D tex, vec2 uv) // FEAT-WATER3e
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

float mapEdgeBlend(vec2 xz) // FEAT-WATER3e: smooth blend over last ~100 units of map
{
    vec2 d = min(xz - uSeabedBounds.xy, (uSeabedBounds.xy + uSeabedBounds.zw) - xz);
    return smoothstep(0.0, 100.0, min(d.x, d.y));
}

float sampleShoreDist(vec2 xz) // FEAT-WATER3 FEAT-WATER3e
{
    vec2 uv = (xz - uSeabedBounds.xy) / max(uSeabedBounds.zw, vec2(1.0));
    if (all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0))))
        return mix(1000.0, sampleBilinearR32(uShoreDist, uv), mapEdgeBlend(xz));
    return 1000.0;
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
    vec3 rd = normalize((hFar.xyz / hFar.w) - ro); // FEAT-WATER2c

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
    float waterY = baseLevel;
    float p0 = 0.0;

    bool isWater = false;
    vec3 hitPos = vec3(0.0);
    float waterDist = 0.0;
    if (abs(rd.y) >= 1e-5)
    {
        float t0 = (baseLevel - ro.y) / rd.y;
        vec2 refXz = (t0 > 0.0) ? (ro.xz + rd.xz * t0) : (hasScene ? sceneWorld.xz : ro.xz);
        float shoreD0 = sampleShoreDist(refXz);
        float coastMask = 1.0 - smoothstep(90.0, 180.0, shoreD0);
        p0 = swellPhase(time, refXz, rhythm);
        waterY = baseLevel + runup * swellWave(p0) * coastMask;
        float tHit = (waterY - ro.y) / rd.y;
        if (tHit > 0.0)
        {
            hitPos = ro + rd * tHit;
            waterDist = dot(uCamRowW, vec4(hitPos, 1.0));
            if (waterDist > 0.0 && (!hasScene || waterDist <= sceneDist))
                isWater = true;
        }
    }

    // FEAT-WATER3d: wet sand selected by coast distance on land side (runup*6, height <= level+6, up-facing)
    bool debugShore = uWaterExtra.z > 0.5;
    if (!isWater)
    {
        ivec2 ip = ivec2(clamp(p, vec2(0.0), uTarget.xy - 1.0));
        float wetWidth = max(runup * 6.0, 2.0);
        float scShore = hasScene ? sampleShoreDist(sceneWorld.xz) : 1000.0;
        bool inWetBand = hasScene && sceneWorld.y >= baseLevel - 0.5 && sceneWorld.y <= baseLevel + 6.0 && scShore <= wetWidth;
        float upFace = smoothstep(0.40, 0.72, sceneNormalY);
        if (inWetBand && (uWaterParam2.w > 0.001 || debugShore))
        {
            if (upFace > 0.001)
            {
                float pSc = swellPhase(time, sceneWorld.xz, rhythm);
                float wSc = swellWave(pSc);
                float relDist = clamp(scShore / wetWidth, 0.0, 1.0);
                float pFall = 1.0 - 0.68 * relDist;
                float dtPhase = fract(pSc - pFall);
                float wetness = (wSc >= relDist) ? 1.0 : exp(-dtPhase * 2.4) * (1.0 - smoothstep(0.65, 0.95, dtPhase));
                float distMask = 1.0 - smoothstep(wetWidth * 0.55, wetWidth, scShore);
                float heightFade = smoothstep(baseLevel - 0.5, baseLevel, sceneWorld.y) * (1.0 - smoothstep(baseLevel + 4.0, baseLevel + 6.0, sceneWorld.y));
                float wetMask = clamp(wetness * distMask * heightFade * upFace, 0.0, 1.0);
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
        discard;
    }

    vec4 clipHit = uClipFromWorld * vec4(hitPos, 1.0);
    if (clipHit.w <= 1e-6)
        discard;
    gl_FragDepth = clamp(clipHit.z / clipHit.w, 0.0, 1.0);

    // Water depth & seabed slope from seabed height map (and closer scene geometry if any)
    vec2 sbUv = (hitPos.xz - uSeabedBounds.xy) / max(uSeabedBounds.zw, vec2(1.0));
    float waterDepth = 500.0;
    float slope = 0.25;
    if (all(greaterThanEqual(sbUv, vec2(0.0))) && all(lessThanEqual(sbUv, vec2(1.0))))
    {
        float sbY = sampleBilinearR32(uSeabed, sbUv);
        float mapDepth = max(waterY - sbY, 0.0);
        waterDepth = mix(500.0, mapDepth, mapEdgeBlend(hitPos.xz));
        vec2 duv = 2.0 / vec2(textureSize(uSeabed, 0)); // FEAT-WATER3e: >= 2 texel finite difference
        vec2 dw = max(uSeabedBounds.zw * duv, vec2(1e-4));
        float sbL = sampleBilinearR32(uSeabed, sbUv - vec2(duv.x, 0.0));
        float sbR = sampleBilinearR32(uSeabed, sbUv + vec2(duv.x, 0.0));
        float sbD = sampleBilinearR32(uSeabed, sbUv - vec2(0.0, duv.y));
        float sbU = sampleBilinearR32(uSeabed, sbUv + vec2(0.0, duv.y));
        slope = length(vec2((sbR - sbL) / (2.0 * dw.x), (sbU - sbD) / (2.0 * dw.y)));
    }
    if (hasScene)
        waterDepth = min(waterDepth, max(waterY - sceneWorld.y, 0.0));

    // FEAT-WATER2c FEAT-WATER3d: multi-layer scrolling wave normals (calm from coast + camera distance, not depth)
    float shoreD = sampleShoreDist(hitPos.xz);
    const mat2 rot27 = mat2(0.89101, 0.45399, -0.45399, 0.89101);
    const mat2 rotN34 = mat2(0.82904, -0.55919, 0.55919, 0.82904);
    vec2 g1 = sampleWaveGrad(hitPos.xz * 0.0020 + vec2(time * 0.0219, time * 0.0138));
    vec2 g2 = transpose(rot27) * sampleWaveGrad((rot27 * hitPos.xz) * 0.0047 - vec2(time * 0.0175, -time * 0.0256));
    vec2 g3 = transpose(rotN34) * sampleWaveGrad((rotN34 * hitPos.xz) * 0.0100 + vec2(-time * 0.0119, time * 0.0194));
    vec2 waveGrad = g1 * 0.55 + g2 * 0.30 + g3 * 0.15;
    float calm = mix(0.4, 1.0, smoothstep(0.0, 150.0, shoreD)) * mix(0.55, 1.0, smoothstep(30.0, 320.0, waterDist));
    float waveAmp = uWaterParam.z * 0.22 * calm;
    vec3 N = normalize(vec3(waveGrad.x * waveAmp, 1.0, waveGrad.y * waveAmp));

    // Clear shallows refraction (reject samples above water, e.g. characters)
    vec2 uvMin = vpMin * uTarget.zw + 0.5 * uTarget.zw;
    vec2 uvMax = max(uvMin, vpMax * uTarget.zw - 0.5 * uTarget.zw);
    vec2 baseUv = clamp(p * uTarget.zw, uvMin, uvMax);
    float shallowMask = 1.0 - smoothstep(4.0, 45.0, waterDepth);
    vec2 refrUv = clamp(baseUv + N.xz * (0.018 * shallowMask + 0.004), uvMin, uvMax);
    vec3 refrWorld;
    float refrDist;
    if (worldAtUv(refrUv, refrWorld, refrDist) && refrWorld.y > waterY + 0.5)
        refrUv = baseUv;
    vec3 refrCol = texture(uSceneColor, refrUv).rgb;

    // FEAT-WATER3d: continuous colour by BOTH depth and coast distance (no step at rocks, >= 0.45 opacity)
    float clarity = clamp(uWaterParam.y, 0.0, 1.0);
    float effDepth = waterDepth + shoreD * 0.22;
    float depthT = 1.0 - exp(-effDepth * mix(0.065, 0.016, clarity));
    vec3 waterCol = mix(uShallow.rgb, uDeep.rgb, clamp(depthT, 0.0, 1.0));
    float opacity = clamp(mix(0.45, 0.96, depthT) + (1.0 - clarity) * 0.28, 0.45, 0.98);
    vec3 bodyCol = mix(refrCol, waterCol, opacity);

    // FEAT-WATER2b/2c/3d: sparkle net (same strength inside/outside rocks, fade by camera dist, slightly weaker deep)
    vec2 baseNetUv = hitPos.xz * 0.0038 + waveGrad * (0.028 * uWaterParam.z);
    const mat2 rot38 = mat2(0.78801, 0.61566, -0.61566, 0.78801);
    float net1 = texture(uSparkleNet, baseNetUv + vec2(time * 0.014, time * 0.009)).r;
    float net2 = texture(uSparkleNet, (rot38 * baseNetUv) * 1.43 - vec2(time * 0.011, -time * 0.013)).r;
    float net = max(net1, net2) * 0.7 + min(net1, net2) * 0.5;
    float netDistFade = 1.0 - smoothstep(250.0, 1400.0, waterDist);
    float netDepth = (1.0 - 0.35 * smoothstep(30.0, 120.0, waterDepth)) * netDistFade;
    bodyCol = mix(bodyCol, vec3(0.9, 0.98, 1.0), clamp(net * netDepth * uWaterParam.w * 0.45, 0.0, 0.6));
    bodyCol += vec3(0.03, 0.05, 0.06) * clamp(waveGrad.x + waveGrad.y, -1.0, 1.0) * (1.0 - smoothstep(0.0, 25.0, waterDepth));

    // Fresnel sky reflection
    float ndotv = clamp(dot(N, -rd), 0.0, 1.0);
    float fresnel = 0.04 + 0.96 * pow(1.0 - ndotv, 4.0);
    bodyCol = mix(bodyCol, uSkyCol.rgb, fresnel * 0.72);

    // FEAT-WATER3c/3d: thin Sunshine foam line + subtle narrow outer turquoise shade + thinner second following line
    float edgeDist = waterDepth / max(slope, 0.03);
    float lineDist = min(edgeDist, shoreD + 0.35 * waterDepth);
    float W = max(uWaterExtra.w, 0.5);
    float waveOff = sampleWaveGrad(hitPos.xz * 0.0045 + vec2(time * 0.025, -time * 0.018)).x * (0.40 * W);
    float dLine = lineDist + waveOff;
    float fw = max(fwidth(dLine), 0.05);
    float lace = texture(uSparkleNet, hitPos.xz * 0.0075 + waveGrad * 0.02).r;
    float mainLine = smoothstep(0.0, fw, dLine) * (1.0 - smoothstep(W - fw, W + fw, dLine)) *
                     0.95 * mix(0.70, 1.0, smoothstep(0.15, 0.45, lace)) * smoothstep(0.0, 0.12, waterDepth);

    float outerShade = smoothstep(W * 0.8, W * 1.4, dLine) * (1.0 - smoothstep(W * 1.4, W * 2.8, dLine));
    bodyCol = mix(bodyCol, uShallow.rgb * vec3(0.65, 0.92, 0.95), outerShade * 0.28);

    float line2Center = mix(3.5 * W, 1.8 * W, p0);
    float line2W = W * 0.55;
    float line2 = (1.0 - smoothstep(line2W - fw, line2W + fw, abs(dLine - line2Center))) *
                  sin(3.14159265 * p0) * 0.42 * mix(0.5, 1.0, lace);
    float shoreFoam = clamp(max(mainLine, line2) * uWaterParam2.x, 0.0, 1.0);

    // Far horizon fade, and clamp below bloom threshold
    float farFade = smoothstep(1500.0, 8000.0, waterDist);
    bodyCol = mix(bodyCol, uSkyCol.rgb, farFade);
    bodyCol = min(bodyCol, vec3(0.92)); // FEAT-WATER2b: keep below bloom threshold except sun glitter

    if (uSunDir.w > 0.5)
    {
        vec3 H = normalize(normalize(uSunDir.xyz) - rd);
        float glitter = pow(max(dot(N, H), 0.0), 180.0) * 1.6;
        bodyCol += vec3(1.0, 0.98, 0.9) * glitter * (0.4 + 0.6 * uWaterParam.w);
    }

    float edgeAlpha = smoothstep(0.0, 0.8, waterDepth); // FEAT-WATER3d: short edge fade + 0.45 turquoise tint at depth 0
    vec3 sharpScene = texture(uSceneColor, baseUv).rgb;
    vec3 edgeBase = mix(sharpScene, uShallow.rgb, 0.45);
    vec3 waterSurface = mix(edgeBase, bodyCol, edgeAlpha);
    vec3 finalCol = mix(waterSurface, vec3(0.92), shoreFoam); // FEAT-WATER3b: apply foam after edgeAlpha
    if (debugShore)
    {
        float cMod = fract(shoreD / 10.0);
        float cLine = 1.0 - smoothstep(0.0, 0.12, min(cMod, 1.0 - cMod));
        finalCol = mix(finalCol, vec3(0.0, 1.0, 0.2), cLine * 0.75);
        finalCol = mix(finalCol, vec3(1.0, 0.0, 1.0), shoreFoam);
    }
    oColor = vec4(finalCol, 1.0);
}
