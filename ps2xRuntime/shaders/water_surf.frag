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
    vec4 uWaterExtra;   // x = time (s), y = keepFoam (0/1)
};

layout(set = 0, binding = 1) uniform sampler2D uSceneColor;
layout(set = 0, binding = 2) uniform sampler2D uSceneDepth;
layout(set = 0, binding = 3) uniform sampler2D uSeabed;
layout(set = 0, binding = 4) uniform sampler2D uFoamMask;
layout(set = 0, binding = 5) uniform sampler2D uSparkleNet; // FEAT-WATER2b
layout(set = 0, binding = 6) uniform sampler2D uWaveGrad; // FEAT-WATER2c

layout(location = 0) out vec4 oColor;

const float kSkyDepth = 0.9999999;
const float kSkyDistance = 50000.0;

vec2 sampleWaveGrad(vec2 uv) // FEAT-WATER2c
{
    return (texture(uWaveGrad, uv).rg - 0.5) * 3.0;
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
    float waterY = uWaterParam.x;
    if (abs(rd.y) < 1e-5)
        discard;
    float tHit = (waterY - ro.y) / rd.y;
    if (tHit <= 0.0)
        discard;

    vec3 hitPos = ro + rd * tHit;
    float waterDist = dot(uCamRowW, vec4(hitPos, 1.0));
    if (waterDist <= 0.0)
        discard;

    vec3 sceneWorld;
    float sceneDist;
    bool hasScene = worldAtUv(p * uTarget.zw, sceneWorld, sceneDist);
    if (hasScene && waterDist > sceneDist)
        discard;

    vec4 clipHit = uClipFromWorld * vec4(hitPos, 1.0);
    if (clipHit.w <= 1e-6)
        discard;
    gl_FragDepth = clamp(clipHit.z / clipHit.w, 0.0, 1.0);

    // Water depth from seabed height map (and closer scene geometry if any)
    vec2 sbUv = (hitPos.xz - uSeabedBounds.xy) / max(uSeabedBounds.zw, vec2(1.0));
    float waterDepth = 500.0;
    if (all(greaterThanEqual(sbUv, vec2(0.0))) && all(lessThanEqual(sbUv, vec2(1.0))))
    {
        float sbY = texture(uSeabed, sbUv).r;
        waterDepth = max(waterY - sbY, 0.0);
    }
    if (hasScene)
        waterDepth = min(waterDepth, max(waterY - sceneWorld.y, 0.0));

    // FEAT-WATER2c: multi-layer scrolling wave normals from tileable RG8 gradient texture
    float time = uWaterExtra.x;
    const mat2 rot27 = mat2(0.89101, 0.45399, -0.45399, 0.89101);
    const mat2 rotN34 = mat2(0.82904, -0.55919, 0.55919, 0.82904);
    vec2 g1 = sampleWaveGrad(hitPos.xz * 0.0020 + vec2(time * 0.0219, time * 0.0138));
    vec2 g2 = transpose(rot27) * sampleWaveGrad((rot27 * hitPos.xz) * 0.0047 - vec2(time * 0.0175, -time * 0.0256));
    vec2 g3 = transpose(rotN34) * sampleWaveGrad((rotN34 * hitPos.xz) * 0.0100 + vec2(-time * 0.0119, time * 0.0194));
    vec2 waveGrad = g1 * 0.55 + g2 * 0.30 + g3 * 0.15;
    float calm = smoothstep(30.0, 320.0, waterDist) * smoothstep(1.5, 22.0, waterDepth);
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

    // Colour by depth and clarity
    float clarity = clamp(uWaterParam.y, 0.0, 1.0);
    float depthT = 1.0 - exp(-waterDepth * mix(0.085, 0.016, clarity));
    vec3 waterCol = mix(uShallow.rgb, uDeep.rgb, clamp(depthT, 0.0, 1.0));
    float opacity = clamp(mix(0.38, 0.96, depthT) + (1.0 - clarity) * 0.28, 0.0, 0.98); // FEAT-WATER2b
    vec3 bodyCol = mix(refrCol, waterCol, opacity);

    // FEAT-WATER2b/2c: tileable mipmapped Voronoi sparkle net (waves scales distortion)
    vec2 baseNetUv = hitPos.xz * 0.0038 + waveGrad * (0.028 * uWaterParam.z);
    const mat2 rot38 = mat2(0.78801, 0.61566, -0.61566, 0.78801);
    float net1 = texture(uSparkleNet, baseNetUv + vec2(time * 0.014, time * 0.009)).r;
    float net2 = texture(uSparkleNet, (rot38 * baseNetUv) * 1.43 - vec2(time * 0.011, -time * 0.013)).r;
    float net = max(net1, net2) * 0.7 + min(net1, net2) * 0.5;
    float netDistFade = 1.0 - smoothstep(250.0, 1400.0, waterDist);
    float netDepth = smoothstep(1.2, 6.5, waterDepth) * (1.0 - smoothstep(25.0, 130.0, waterDepth)) * netDistFade;
    bodyCol = mix(bodyCol, vec3(0.9, 0.98, 1.0), clamp(net * netDepth * uWaterParam.w * 0.45, 0.0, 0.6));

    // Fresnel sky reflection
    float ndotv = clamp(dot(N, -rd), 0.0, 1.0);
    float fresnel = 0.04 + 0.96 * pow(1.0 - ndotv, 4.0);
    bodyCol = mix(bodyCol, uSkyCol.rgb, fresnel * 0.72);

    // Thin light rim where depth -> 0, far horizon fade, and clamp below bloom threshold
    float rim = smoothstep(0.0, 1.2, waterDepth) * (1.0 - smoothstep(1.2, 4.5, waterDepth));
    bodyCol += vec3(0.85, 0.96, 1.0) * (rim * 0.18); // FEAT-WATER2b
    float farFade = smoothstep(1500.0, 8000.0, waterDist);
    bodyCol = mix(bodyCol, uSkyCol.rgb, farFade);
    bodyCol = min(bodyCol, vec3(0.92)); // FEAT-WATER2b: keep below bloom threshold except sun glitter

    if (uSunDir.w > 0.5)
    {
        vec3 H = normalize(normalize(uSunDir.xyz) - rd);
        float glitter = pow(max(dot(N, H), 0.0), 180.0) * 1.6;
        bodyCol += vec3(1.0, 0.98, 0.9) * glitter * (0.4 + 0.6 * uWaterParam.w);
    }

    float edgeAlpha = smoothstep(0.0, 3.2, waterDepth);
    vec3 sharpScene = texture(uSceneColor, baseUv).rgb;
    oColor = vec4(mix(sharpScene, bodyCol, edgeAlpha), 1.0);
}
