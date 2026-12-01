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
    vec4 uWaterParam3;  // x = caustics, y = reflect // FEAT-WATER4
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

float sampleSeabedY(vec2 xz, out bool inBounds) // FEAT-WATER4
{
    vec2 uv = (xz - uSeabedBounds.xy) / max(uSeabedBounds.zw, vec2(1.0));
    inBounds = all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0)));
    if (inBounds)
        return sampleBilinearR32(uSeabed, uv);
    return -1000.0;
}

vec3 traceReflection(vec3 hitPos, vec3 R, float waterY, vec2 uvMin, vec2 uvMax, vec3 skyFallback) // FEAT-WATER4
{
    float baseDist = max(dot(uCamRowW, vec4(hitPos, 1.0)), 10.0);
    float stepLen = clamp(baseDist * 0.04, 2.5, 22.0);
    float tPrev = 0.0;
    float t = stepLen;
    vec2 hitUv = vec2(0.0);
    bool hit = false;
    for (int i = 0; i < 16; ++i)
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
                hit = true;
                hitUv = uv;
                break;
            }
        }
        tPrev = t;
        stepLen *= 1.15;
        t += stepLen;
    }
    if (!hit)
        return skyFallback;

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
    vec3 ssrCol = texture(uSceneColor, clamp(hitUv, uvMin, uvMax)).rgb;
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

    // Water depth from seabed height map (and closer scene geometry if any)
    bool inSbBounds = false;
    float sbY = sampleSeabedY(hitPos.xz, inSbBounds);
    float waterDepth = 500.0;
    if (inSbBounds)
        waterDepth = mix(500.0, max(waterY - sbY, 0.0), mapEdgeBlend(hitPos.xz));
    if (hasScene)
        waterDepth = min(waterDepth, max(waterY - sceneWorld.y, 0.0));

    // FEAT-WATER4 FEAT-WATER4b: fine ripples fade early by footprint; long non-harmonic swells carry to horizon
    float shoreD = sampleShoreDist(hitPos.xz);
    const mat2 rot27 = mat2(0.89101, 0.45399, -0.45399, 0.89101);
    const mat2 rotN34 = mat2(0.82904, -0.55919, 0.55919, 0.82904);
    const mat2 rot19 = mat2(0.94552, 0.32557, -0.32557, 0.94552);
    const mat2 rotN43 = mat2(0.73135, -0.68200, 0.68200, 0.73135);
    const mat2 rot67 = mat2(0.39073, 0.92050, -0.92050, 0.39073);

    vec2 g1 = sampleWaveGrad(hitPos.xz * 0.0050 + vec2(time * 0.028, time * 0.018));
    vec2 g2 = transpose(rot27) * sampleWaveGrad((rot27 * hitPos.xz) * 0.0115 - vec2(time * 0.022, -time * 0.032));
    vec2 g3 = transpose(rotN34) * sampleWaveGrad((rotN34 * hitPos.xz) * 0.0240 + vec2(-time * 0.016, time * 0.024));
    vec2 fineGrad = g1 * 0.50 + g2 * 0.32 + g3 * 0.18;

    vec2 s1 = transpose(rot19) * sampleWaveGrad((rot19 * hitPos.xz) * 0.00073 + vec2(time * 0.008, time * 0.005));
    vec2 s2 = transpose(rotN43) * sampleWaveGrad((rotN43 * hitPos.xz) * 0.00040 - vec2(time * 0.006, -time * 0.007));
    vec2 s3 = transpose(rot67) * sampleWaveGrad((rot67 * hitPos.xz) * 0.00021 + vec2(-time * 0.004, time * 0.006));
    vec2 swellGrad = s1 * 0.45 + s2 * 0.35 + s3 * 0.20;

    float calm = mix(0.4, 1.0, smoothstep(0.0, 150.0, shoreD)) * mix(0.55, 1.0, smoothstep(30.0, 320.0, waterDist));
    float foot = length(fwidth(hitPos.xz));
    float fineFootFade = 1.0 - smoothstep(0.6, 3.2, foot);
    float swellFootFade = 1.0 - smoothstep(18.0, 90.0, foot);
    vec2 waveGrad = fineGrad * fineFootFade + swellGrad * (0.55 * swellFootFade);
    float waveAmp = uWaterParam.z * 0.14 * calm;
    vec3 N = normalize(vec3(waveGrad.x * waveAmp, 1.0, waveGrad.y * waveAmp));

    // Clear shallows refraction (reject samples above water, e.g. characters)
    vec2 uvMin = vpMin * uTarget.zw + 0.5 * uTarget.zw;
    vec2 uvMax = max(uvMin, vpMax * uTarget.zw - 0.5 * uTarget.zw);
    vec2 baseUv = clamp(p * uTarget.zw, uvMin, uvMax);
    float shallowMask = 1.0 - smoothstep(4.0, 45.0, waterDepth);
    vec2 refrUv = clamp(baseUv + N.xz * (0.018 * shallowMask + 0.004), uvMin, uvMax);
    vec3 refrWorld;
    float refrDist;
    bool hasRefrScene = worldAtUv(refrUv, refrWorld, refrDist);
    if (hasRefrScene && refrWorld.y > waterY + 0.5)
    {
        refrUv = baseUv;
        hasRefrScene = hasScene;
        refrWorld = sceneWorld;
    }
    vec3 refrCol = texture(uSceneColor, refrUv).rgb;

    // FEAT-WATER4: floor darkening/warming + floor caustics (only at seabed height) + Beer-Lambert absorption
    vec3 floorCol = refrCol * vec3(0.80, 0.76, 0.68);
    if (hasRefrScene && refrWorld.y <= waterY)
    {
        bool rInSb = false;
        float rSbY = sampleSeabedY(refrWorld.xz, rInSb);
        if (rInSb && abs(refrWorld.y - rSbY) < 2.5)
        {
            const mat2 rot38 = mat2(0.78801, 0.61566, -0.61566, 0.78801);
            vec2 cUv = refrWorld.xz * 0.0055;
            float c1 = texture(uSparkleNet, cUv + vec2(time * 0.014, time * 0.009)).r;
            float c2 = texture(uSparkleNet, (rot38 * cUv) * 1.37 - vec2(time * 0.011, -time * 0.013)).r;
            float causticNet = min(c1, c2);
            float cDepthFade = smoothstep(0.15, 1.2, waterDepth) * (1.0 - smoothstep(6.0, 28.0, waterDepth));
            float cDistFade = 1.0 - smoothstep(180.0, 750.0, waterDist);
            floorCol += vec3(1.0, 0.96, 0.85) * (causticNet * cDepthFade * cDistFade * uWaterParam3.x * 0.85);
        }
    }

    float clarity = clamp(uWaterParam.y, 0.0, 1.0);
    float path = waterDepth / clamp(abs(rd.y), 0.25, 1.0);
    vec3 kAbsorb = vec3(0.16, 0.045, 0.024) * mix(1.9, 0.45, clarity);
    vec3 transmit = exp(-kAbsorb * path);
    float scatterT = 1.0 - exp(-waterDepth * 0.065);
    vec3 scatter = mix(uShallow.rgb, uDeep.rgb, clamp(scatterT, 0.0, 1.0));
    vec3 bodyCol = floorCol * transmit + scatter * (vec3(1.0) - transmit);

    // FEAT-WATER4: screen-space reflections + horizon-blended sky fallback + Schlick Fresnel
    vec3 R = reflect(rd, N);
    R.y = max(R.y, 0.01);
    R = normalize(R);
    vec3 skyFallback = mix(uSkyCol.rgb, mix(uSkyCol.rgb, vec3(0.92, 0.96, 1.0), 0.55), pow(1.0 - clamp(R.y, 0.0, 1.0), 2.5));
    vec3 reflCol = traceReflection(hitPos, R, waterY, uvMin, uvMax, skyFallback);
    float ndotv = clamp(dot(N, -rd), 0.0, 1.0);
    float fresnel = min(0.02 + 0.98 * pow(1.0 - ndotv, 5.0), 0.85) * clamp(uWaterParam3.y, 0.0, 1.0);
    bodyCol = mix(bodyCol, reflCol, fresnel);

    // FEAT-WATER4b: large soft wind patches (wavelength ~1000+) of tint/roughness
    vec2 windSample = sampleWaveGrad(hitPos.xz * 0.00009 + vec2(time * 0.001, -time * 0.0007));
    float windFactor = clamp(0.5 + 0.5 * windSample.x, 0.0, 1.0);
    bodyCol *= mix(0.92, 1.06, windFactor);

    // FEAT-WATER4 FEAT-WATER4b: soft broad sun-glint path + sparse small glints (below bloom threshold)
    if (uSunDir.w > 0.5)
    {
        vec3 H = normalize(normalize(uSunDir.xyz) - rd);
        float ndoth = max(dot(N, H), 0.0);
        float broadPath = pow(ndoth, 28.0) * 0.22 * mix(0.65, 1.25, windFactor);
        float smallGlint = pow(ndoth, 260.0) * 0.85 * fineFootFade;
        bodyCol += vec3(1.0, 0.98, 0.9) * (broadPath + smallGlint) * (0.4 + 0.6 * uWaterParam.w);
    }

    // Smooth gradient toward the horizon
    float farFade = smoothstep(900.0, 6500.0, waterDist);
    bodyCol = mix(bodyCol, skyFallback, farFade);

    // FEAT-WATER4: thin soft pale edge along coast distance map (moving shore comes in W5)
    float shoreFoam = (1.0 - smoothstep(0.5, 2.2, shoreD)) * smoothstep(0.0, 0.12, waterDepth) * 0.65 * clamp(uWaterParam2.x, 0.0, 2.0);
    float edgeAlpha = smoothstep(0.0, 0.4, waterDepth);
    vec3 sharpScene = texture(uSceneColor, baseUv).rgb;
    vec3 waterSurface = mix(sharpScene, bodyCol, edgeAlpha);
    vec3 finalCol = min(mix(waterSurface, vec3(0.92), shoreFoam), vec3(0.94));
    if (debugShore)
    {
        float cMod = fract(shoreD / 10.0);
        float cLine = 1.0 - smoothstep(0.0, 0.12, min(cMod, 1.0 - cMod));
        finalCol = mix(finalCol, vec3(0.0, 1.0, 0.2), cLine * 0.75);
        finalCol = mix(finalCol, vec3(1.0, 0.0, 1.0), shoreFoam);
    }
    oColor = vec4(finalCol, 1.0);
}
