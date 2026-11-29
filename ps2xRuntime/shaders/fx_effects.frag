#version 450

// FEAT-ENH4: screen-space effects on the finished world picture.
// Built twice: plain, and with ENH_MSAA for a multisampled depth image (sample 0).
// World "up" is +Y (the game's camera up vector). // FEAT-SCN4
layout(set = 0, binding = 0) uniform sampler2D uColor;
#ifdef ENH_MSAA
layout(set = 0, binding = 1) uniform sampler2DMS uDepth;
#else
layout(set = 0, binding = 1) uniform sampler2D uDepth;
#endif
layout(set = 0, binding = 2) uniform sampler2D uLevel1; // 1/2
layout(set = 0, binding = 3) uniform sampler2D uLevel2; // 1/4
layout(set = 0, binding = 4) uniform sampler2D uLevel3; // 1/8
layout(set = 0, binding = 5) uniform sampler2D uLevel4; // 1/16

layout(std140, set = 0, binding = 6) uniform Settings {
    mat4 uWorldFromNdc;
    mat4 uClipFromWorld;
    vec4 uCamRowW;  // row 3 of the camera: view distance of a world point
    vec4 uCamPos;   // xyz camera position, w: NDC x units per world unit at view distance 1
    vec4 uViewport; // x, y, width, height of the 3D viewport
    vec4 uTarget;   // width, height, 1/width, 1/height
    vec4 uSunDir;   // xyz towards the sun; w: 1 if usable
    vec4 uSunColor;
    vec4 uAo;       // strength, radius, bias
    vec4 uShadow;   // strength, length, softness
    vec4 uFogColor; // rgb, strength
    vec4 uFogRange; // start, end, height, falloff
    vec4 uShafts;   // fog sky, strength, length, decay
    vec4 uDof;      // strength, focus, range, blur
    vec4 uBloom;    // strength, threshold, radius
    vec4 uGrade;    // strength, exposure, contrast, saturation
    vec4 uTint;
    mat4 uSunFromWorld; // FEAT-SCN4
    vec4 uScenery;      // FEAT-SCN4 FIX-SCN14: x=avail, y=texelUv, z=halfExtent, w=depthSpan
    mat4 uCharFromWorld; // FEAT-SCN10
    vec4 uCharScenery;   // FEAT-SCN10 FIX-SCN16: x=avail, y=texelUv, z=halfExtent, w=depthSpan
    mat4 uFarFromWorld;  // FIX-SCN14
    vec4 uFarScenery;    // FIX-SCN14: x=avail, y=texelUv, z=halfExtent, w=depthSpan
    mat4 uCharFarFromWorld; // FIX-SCN16
    vec4 uCharFarScenery;   // FIX-SCN16: x=avail, y=texelUv, z=halfExtent, w=depthSpan
    vec4 uEnhExtra;         // FIX-SCN16 FIX-SCN22: x=shadowBias, y=debugView6 (0/1), z=useShadowHist (0/1)
    vec4 uLightSun;         // FEAT-LIGHT1: rgb, w = strength (0 when off)
    vec4 uLightShade;       // FEAT-LIGHT1
    vec4 uFogSun;           // FEAT-ATMO: rgb, w = sunAmount
    vec4 uFogSunParam;      // FEAT-ATMO: x = sunPower, y = bloomKnee, z = gradeShoulder
    vec4 uRays;             // FEAT-ATMO: rgb, w = strength (0 when off)
    vec4 uRaysParam;        // FEAT-ATMO FIX-ATMO2 FIX-SHAFT2: x = distance, y = focus, z = sky, w = shafts.near
    vec4 uRaysExtra;        // FIX-SHAFT2: x = side, y = contrast
    vec4 uLampInfo;         // FEAT-LAMP: x = count, y = markers (0/1), z = selected
    vec4 uLampPosRadius[32];// FEAT-LAMP: xyz = pos, w = radius
    vec4 uLampColor[32];    // FEAT-LAMP: rgb = color, w = intensity
};

layout(set = 0, binding = 7) uniform sampler2DShadow uSunMap; // FEAT-SCN4
layout(set = 0, binding = 8) uniform sampler2DShadow uCharMap; // FEAT-SCN10
layout(set = 0, binding = 9) uniform sampler2DShadow uFarMap; // FIX-SCN14
layout(set = 0, binding = 10) uniform sampler2DShadow uCharFarMap; // FIX-SCN16
layout(set = 0, binding = 11) uniform sampler2D uShadowHist; // FIX-SCN22
layout(set = 0, binding = 12) uniform sampler2D uBloomTex; // FIX-ATMO2

layout(location = 0) out vec4 oColor;

const float kSkyDepth = 0.9999999;  // cleared depth
const float kSkyDistance = 50000.0; // anything farther counts as sky
const int kAoSamples = 12;
const int kShadowSteps = 24;
const int kShaftSteps = 32;

struct Surface {
    vec3 world;
    float dist; // view distance
    bool sky;
};

vec2 gRectMin; // 3D viewport clipped to the target, in pixels
vec2 gRectMax;

bool inRect(vec2 p)
{
    return all(greaterThanEqual(p, gRectMin)) && all(lessThan(p, gRectMax));
}

Surface surfaceAt(vec2 p) // p: pixel centre
{
    float depth = texelFetch(uDepth, ivec2(p), 0).r;
    vec2 ndc = (p - uViewport.xy) / uViewport.zw * 2.0 - 1.0;
    vec4 h = uWorldFromNdc * vec4(ndc, depth, 1.0);

    Surface s;
    s.world = vec3(0.0);
    s.dist = kSkyDistance;
    s.sky = true;
    if (depth >= kSkyDepth || abs(h.w) < 1e-20)
        return s;
    vec3 world = h.xyz / h.w;
    float dist = dot(uCamRowW, vec4(world, 1.0));
    if (!(dist > 0.0 && dist < kSkyDistance))
        return s;
    s.world = world;
    s.dist = dist;
    s.sky = false;
    return s;
}

// How far the view distance moves for a few steps of the stored depth: the noise level here.
float depthError(Surface s, vec2 p)
{
    float depth = texelFetch(uDepth, ivec2(p), 0).r;
    vec2 ndc = (p - uViewport.xy) / uViewport.zw * 2.0 - 1.0;
    vec4 h = uWorldFromNdc * vec4(ndc, depth - 2.4e-7, 1.0);
    if (abs(h.w) < 1e-20)
        return kSkyDistance;
    return abs(dot(uCamRowW, vec4(h.xyz / h.w, 1.0)) - s.dist);
}

// Difference to the neighbour on the side that is closer in depth (stays on one surface).
vec3 edgeDelta(Surface centre, vec2 p, vec2 axis)
{
    vec3 best = vec3(0.0);
    float bestGap = 1e30;
    for (int side = 0; side < 2; ++side)
    {
        float sgn = side == 0 ? 1.0 : -1.0;
        vec2 q = p + axis * sgn;
        if (!inRect(q))
            continue;
        Surface n = surfaceAt(q);
        float gap = abs(n.dist - centre.dist);
        if (!n.sky && gap < bestGap)
        {
            bestGap = gap;
            best = (n.world - centre.world) * sgn;
        }
    }
    return best;
}

vec3 normalAt(Surface s, vec2 p)
{
    vec3 toCam = uCamPos.xyz - s.world;
    // Two pixels apart: less sensitive to depth steps than direct neighbours.
    vec3 n = cross(edgeDelta(s, p, vec2(2.0, 0.0)), edgeDelta(s, p, vec2(0.0, 2.0)));
    float len = length(n);
    if (!(len > 1e-12))
        return normalize(toCam);
    n /= len;
    return dot(n, toCam) < 0.0 ? -n : n;
}

float noiseAt(vec2 p) // fixed per pixel, so the pattern does not flicker
{
    return fract(52.9829189 * fract(dot(floor(p), vec2(0.06711056, 0.00583715))));
}

float ambientOcclusion(Surface s, vec3 n, vec2 p, float error)
{
    float radius = uAo.y;
    if (!(radius > 0.0))
        return 1.0;
    float radiusPx = radius * uCamPos.w * uViewport.z * 0.5 / s.dist;
    radiusPx = min(radiusPx, uViewport.w * 0.15);
    // Fade out where the radius covers few pixels or the depth is too coarse for it.
    float trust = smoothstep(3.0, 10.0, radiusPx) * (1.0 - smoothstep(radius * 0.1, radius * 0.4, error));
    if (trust <= 0.0)
        return 1.0;

    // Anything this close to the tangent plane is the surface itself.
    float planeBias = max(radius * 0.08, s.dist * 0.003) + error * 2.0;

    // The same spiral for every pixel: a per-pixel rotation shows up as grain without a blur pass.
    float occluded = 0.0;
    for (int i = 0; i < kAoSamples; ++i)
    {
        float a = float(i) * 2.3999632; // golden angle spiral
        float r = mix(2.0, radiusPx, (float(i) + 0.5) / float(kAoSamples));
        vec2 q = floor(p + vec2(cos(a), sin(a)) * r) + 0.5;
        if (!inRect(q))
            continue;
        Surface o = surfaceAt(q);
        if (o.sky)
            continue;
        vec3 v = o.world - s.world;
        float d = length(v);
        float height = dot(n, v) - planeBias;
        if (height <= 0.0 || d < 1e-4)
            continue;
        float falloff = clamp(1.0 - (d * d) / (radius * radius), 0.0, 1.0);
        occluded += max(height / d - uAo.z, 0.0) * falloff;
    }
    float amount = clamp(occluded / float(kAoSamples) * 3.0, 0.0, 1.0);
    return clamp(1.0 - uAo.x * amount * trust, 0.0, 1.0);
}

float sunShadow(Surface s, vec3 n, float error)
{
    float rayLength = uShadow.y;
    if (!(rayLength > 0.0) || uSunDir.w < 0.5)
        return 1.0;
    // Surfaces turned away from the sun are already dark in the game's own lighting;
    // grazing ones would shadow themselves.
    float facing = smoothstep(0.05, 0.35, dot(n, uSunDir.xyz));
    float trust = 1.0 - smoothstep(rayLength * 0.03, rayLength * 0.15, error);
    if (facing <= 0.0 || trust <= 0.0)
        return 1.0;

    vec3 origin = s.world + n * (max(rayLength * 0.03, s.dist * 0.006) + error * 2.0);
    float hit = 0.0;
    for (int i = 0; i < kShadowSteps; ++i)
    {
        float f = (float(i) + 1.0) / float(kShadowSteps);
        vec3 along = origin + uSunDir.xyz * (f * rayLength);
        vec4 clip = uClipFromWorld * vec4(along, 1.0);
        if (clip.w <= 0.0)
            break;
        vec2 q = floor((clip.xy / clip.w * 0.5 + 0.5) * uViewport.zw + uViewport.xy) + 0.5;
        if (!inRect(q))
            break;
        Surface blocker = surfaceAt(q);
        if (blocker.sky)
            continue;
        float rayDist = dot(uCamRowW, vec4(along, 1.0));
        float behind = rayDist - blocker.dist;
        float tolerance = max(rayLength * 0.02, rayDist * 0.004) + error * 2.0;
        // The thickness limit stops things far in front of the ray from casting.
        float thickness = max(rayLength * 0.2, rayDist * 0.02) + tolerance * 2.0;
        // Soft edges of the window instead of a yes/no test.
        float inside = smoothstep(tolerance, tolerance * 2.0, behind) *
                       (1.0 - smoothstep(thickness * 0.7, thickness, behind));
        float fade = 1.0 - clamp(uShadow.z, 0.0, 1.0) * f;
        hit = max(hit, inside * fade);
    }
    return clamp(1.0 - uShadow.x * hit * facing * trust, 0.0, 1.0);
}

float sampleSunMap(sampler2DShadow texMap, mat4 mat, vec4 info, Surface s, vec3 n, float ndl, float facing, float baseBias, float normalFloor, bool isFar) // FIX-SCN14 FIX-SCN16 FIX-SCN17 FIX-SCN18
{
    float worldTexel = 2.0 * info.z * info.y;
    vec3 p;
    float biasWorld;
    float pullWorld;
    if (isFar) // FIX-SCN18: far maps use sun-dir receiver offset + raster depth bias, minimal noisy normal dependence
    {
        p = s.world + uSunDir.xyz * (1.75 * worldTexel) + n * (max(worldTexel, normalFloor) * 0.35);
        biasWorld = max(baseBias, 0.5 * worldTexel) * max(uEnhExtra.x, 0.0);
        pullWorld = max(6.0, 4.5 * worldTexel);
    }
    else
    {
        p = s.world + n * (max(worldTexel, normalFloor) * (1.5 + 3.0 * (1.0 - ndl)));
        float tanSlope = clamp(sqrt(max(1.0 - ndl * ndl, 0.0)) / max(ndl, 1e-4), 1.0, 6.0); // FIX-SCN16
        float minBias = baseBias * (1.0 + 2.0 * (1.0 - ndl));
        biasWorld = max(minBias, worldTexel * tanSlope * 0.5) * max(uEnhExtra.x, 0.0); // FIX-SCN16
        pullWorld = max(6.0, 3.0 * worldTexel / max(ndl, 0.15)); // FIX-SCN18
    }
    vec4 sc = mat * vec4(p, 1.0);
    vec2 uv = sc.xy * 0.5 + 0.5;
    float depth = sc.z - biasWorld / info.w;
    if (uv.x <= 0.0 || uv.x >= 1.0 || uv.y <= 0.0 || uv.y >= 1.0 || depth <= 0.0 || depth >= 1.0)
        return 1.0;

    float worldRadius = mix(0.5, 2.5, clamp(uShadow.z, 0.0, 1.0)) * 0.488;
    float texels = clamp(worldRadius / max(worldTexel, 1e-4), 0.5, 2.0);
    float spacing = texels * info.y;
    float lit = 0.0;
    float wSum = 0.0;
    for (int dy = -2; dy <= 2; ++dy)
    {
        float wy = float(3 - abs(dy));
        for (int dx = -2; dx <= 2; ++dx)
        {
            float w = wy * float(3 - abs(dx));
            lit += w * texture(texMap, vec3(uv + vec2(float(dx), float(dy)) * spacing, depth));
            wSum += w;
        }
    }
    float occlusionNear = 1.0 - (lit / wSum);

    // Far cast shadow check: pull receiver depth toward the sun (no facing fade). // FIX-SCN16 FIX-SCN18
    float depthFar = (isFar ? depth : sc.z) - pullWorld / info.w;
    float litFar = 1.0;
    if (depthFar > 0.0 && depthFar < 1.0)
    {
        litFar = (texture(texMap, vec3(uv, depthFar)) +
                  texture(texMap, vec3(uv + vec2(spacing, 0.0), depthFar)) +
                  texture(texMap, vec3(uv - vec2(spacing, 0.0), depthFar)) +
                  texture(texMap, vec3(uv + vec2(0.0, spacing), depthFar)) +
                  texture(texMap, vec3(uv - vec2(0.0, spacing), depthFar))) * 0.2;
    }
    float occlusionFar = 1.0 - litFar;
    float occlusion = max(facing * occlusionNear, occlusionFar);
    return clamp(1.0 - uShadow.x * occlusion, 0.0, 1.0);
}

float sceneryShadowTint(Surface s, vec3 n, out vec3 outTint) // FIX-SCN16 FIX-SCN22
{
    outTint = vec3(1.0);
    if ((uScenery.x < 0.5 && uFarScenery.x < 0.5) || uSunDir.w < 0.5)
        return 1.0;
    if (uEnhExtra.z > 0.5) // FIX-SCN22: read temporally accumulated scenery shadow
    {
        float vis = texelFetch(uShadowHist, ivec2(gl_FragCoord.xy), 0).r;
        if (uScenery.x > 0.5)
        {
            vec2 uvNear = (uSunFromWorld * vec4(s.world, 1.0)).xy * 0.5 + 0.5;
            float edge = max(abs(uvNear.x - 0.5), abs(uvNear.y - 0.5)) * 2.0;
            if (edge < 1.0)
            {
                vec3 cNear = vec3(1.0, 0.25, 0.25);
                outTint = (edge <= 0.8 || uFarScenery.x < 0.5) ? cNear
                          : mix(cNear, vec3(0.25, 1.0, 0.25), smoothstep(0.8, 1.0, edge));
                return vis;
            }
        }
        if (uFarScenery.x > 0.5)
            outTint = vec3(0.25, 1.0, 0.25);
        return vis;
    }
    float ndl = clamp(dot(n, uSunDir.xyz), 0.0, 1.0);
    float facing = smoothstep(0.10, 0.45, ndl);

    if (uScenery.x > 0.5)
    {
        vec2 uvNear = (uSunFromWorld * vec4(s.world, 1.0)).xy * 0.5 + 0.5;
        float edge = max(abs(uvNear.x - 0.5), abs(uvNear.y - 0.5)) * 2.0;
        if (edge < 1.0)
        {
            float visNear = sampleSunMap(uSunMap, uSunFromWorld, uScenery, s, n, ndl, facing, 0.6, 0.25, false);
            vec3 cNear = vec3(1.0, 0.25, 0.25);
            if (edge <= 0.8 || uFarScenery.x < 0.5)
            {
                outTint = cNear;
                return visNear;
            }
            float visFar = sampleSunMap(uFarMap, uFarFromWorld, uFarScenery, s, n, ndl, facing, 0.6, 0.25, true);
            float t = smoothstep(0.8, 1.0, edge);
            outTint = mix(cNear, vec3(0.25, 1.0, 0.25), t);
            return mix(visNear, visFar, t);
        }
    }
    if (uFarScenery.x > 0.5)
    {
        outTint = vec3(0.25, 1.0, 0.25);
        return sampleSunMap(uFarMap, uFarFromWorld, uFarScenery, s, n, ndl, facing, 0.6, 0.25, true);
    }
    return 1.0;
}

float sceneryShadow(Surface s, vec3 n) // FEAT-SCN4 FIX-SCN12 FIX-SCN13 FIX-SCN14
{
    vec3 unusedTint;
    return sceneryShadowTint(s, n, unusedTint);
}

float charShadow(Surface s, vec3 n) // FEAT-SCN10 FIX-SCN12 FIX-SCN13 FIX-SCN16
{
    if ((uCharScenery.x < 0.5 && uCharFarScenery.x < 0.5) || uSunDir.w < 0.5)
        return 1.0;
    float ndl = clamp(dot(n, uSunDir.xyz), 0.0, 1.0);
    float facing = smoothstep(0.10, 0.45, ndl);

    if (uCharScenery.x > 0.5)
    {
        vec2 uvSharp = (uCharFromWorld * vec4(s.world, 1.0)).xy * 0.5 + 0.5;
        float edge = max(abs(uvSharp.x - 0.5), abs(uvSharp.y - 0.5)) * 2.0;
        if (edge < 1.0)
        {
            float visSharp = sampleSunMap(uCharMap, uCharFromWorld, uCharScenery, s, n, ndl, facing, 1.5, 0.8, false); // FIX-SCN17
            if (edge <= 0.8 || uCharFarScenery.x < 0.5)
                return visSharp;
            float visFar = sampleSunMap(uCharFarMap, uCharFarFromWorld, uCharFarScenery, s, n, ndl, facing, 1.5, 0.8, true); // FIX-SCN17 FIX-SCN18
            return mix(visSharp, visFar, smoothstep(0.8, 1.0, edge));
        }
    }
    if (uCharFarScenery.x > 0.5)
        return sampleSunMap(uCharFarMap, uCharFarFromWorld, uCharFarScenery, s, n, ndl, facing, 1.5, 0.8, true); // FIX-SCN17 FIX-SCN18
    return 1.0;
}

float fogAmount(Surface s)
{
    if (s.sky)
        return clamp(uFogColor.a * uShafts.x, 0.0, 1.0);
    float byDistance = clamp((s.dist - uFogRange.x) / max(uFogRange.y - uFogRange.x, 1.0), 0.0, 1.0);
    // Full density up to altitude uFogRange.z, thinning above it. Falloff 0: no height term.
    float above = max(s.world.y - uFogRange.z, 0.0); // FEAT-SCN4
    float byHeight = exp(-above * max(uFogRange.w, 0.0) * 0.001);
    return clamp(uFogColor.a * byDistance * byHeight, 0.0, 1.0);
}

float luminance(vec3 c)
{
    return dot(c, vec3(0.2126, 0.7152, 0.0722));
}

vec2 clampUv(vec2 uv)
{
    return clamp(uv, (gRectMin + 0.5) * uTarget.zw, (gRectMax - 0.5) * uTarget.zw);
}

vec3 lightShafts(vec2 p)
{
    if (uSunDir.w < 0.5)
        return vec3(0.0);
    vec4 clip = uClipFromWorld * vec4(uSunDir.xyz, 0.0); // the sun is at infinity
    if (!(clip.w > 1e-6))
        return vec3(0.0);
    vec2 sunNdc = clip.xy / clip.w;
    float visible = 1.0 - smoothstep(1.0, 2.5, length(sunNdc));
    if (visible <= 0.0)
        return vec3(0.0);

    vec2 sunPix = (sunNdc * 0.5 + 0.5) * uViewport.zw + uViewport.xy;
    vec2 stepPix = (sunPix - p) * clamp(uShafts.z, 0.0, 1.0) / float(kShaftSteps);
    vec2 q = p + stepPix * noiseAt(p);
    float weight = 1.0;
    vec3 sum = vec3(0.0);
    for (int i = 0; i < kShaftSteps; ++i)
    {
        q += stepPix;
        if (inRect(q))
        {
            Surface b = surfaceAt(q); // FIX-SHAFT2
            float nearCut = max(uRaysParam.w, 0.0);
            float far = (b.sky || nearCut <= 0.0) ? 1.0 : smoothstep(nearCut * 0.75, nearCut * 1.25, b.dist);
            if (nearCut > 0.0)
            {
                vec2 qL = q - vec2(2.0, 0.0);
                if (inRect(qL))
                {
                    Surface bL = surfaceAt(qL);
                    float fL = bL.sky ? 1.0 : smoothstep(nearCut * 0.75, nearCut * 1.25, bL.dist);
                    far = min(far, fL);
                }
                vec2 qR = q + vec2(2.0, 0.0);
                if (inRect(qR))
                {
                    Surface bR = surfaceAt(qR);
                    float fR = bR.sky ? 1.0 : smoothstep(nearCut * 0.75, nearCut * 1.25, bR.dist);
                    far = min(far, fR);
                }
            }
            vec3 c = textureLod(uLevel1, q * uTarget.zw, 0.0).rgb;
            vec3 bright = c * clamp((luminance(c) - 0.6) / 0.4, 0.0, 1.0);
            float d = length((q - sunPix) / uViewport.w);
            float disc = (b.sky || b.dist > 20000.0) ? exp(-d * d / (0.12 * 0.12)) : 0.0;
            sum += (bright + vec3(disc)) * far * weight;
        }
        weight *= clamp(uShafts.w, 0.0, 1.0);
    }
    return sum / float(kShaftSteps) * uSunColor.rgb * (uShafts.y * 2.0 * visible);
}

vec3 levelColor(int level, vec2 uv)
{
    if (level == 1) return textureLod(uLevel1, uv, 0.0).rgb;
    if (level == 2) return textureLod(uLevel2, uv, 0.0).rgb;
    if (level == 3) return textureLod(uLevel3, uv, 0.0).rgb;
    return textureLod(uLevel4, uv, 0.0).rgb;
}

// How much the depth of field changes this pixel's colour.
vec3 depthOfFieldDelta(Surface s, vec2 p, vec3 base)
{
    float focus = uDof.y;
    if (focus <= 0.0)
    {
        Surface centre = surfaceAt(floor(uViewport.xy + uViewport.zw * 0.5) + 0.5);
        if (centre.sky)
            return vec3(0.0);
        focus = centre.dist;
    }
    float range = max(uDof.z, 1.0);
    float coc = clamp((abs(s.dist - focus) - range) / range, 0.0, 1.0);
    float lod = coc * clamp(uDof.w, 0.0, 4.0); // 0 sharp, 1..4 the chain
    if (lod <= 0.0)
        return vec3(0.0);

    vec2 uv = clampUv(p * uTarget.zw);
    int lower = int(floor(lod));
    int upper = min(lower + 1, 4);
    vec3 a = lower == 0 ? base : levelColor(lower, uv);
    vec3 blurred = mix(a, levelColor(upper, uv), lod - float(lower));
    return (blurred - base) * clamp(coc * uDof.x * 2.0, 0.0, 1.0);
}

vec3 bloomColor(vec2 p) // FIX-ATMO2: 5-level HDR bloom chain result in uBloomTex
{
    vec2 uv = clampUv(p * uTarget.zw);
    return textureLod(uBloomTex, uv, 0.0).rgb * (uBloom.x / 5.0);
}

vec3 grading(vec3 color)
{
    vec3 g = color * uGrade.y;
    g = (g - 0.5) * uGrade.z + 0.5;
    g = mix(vec3(luminance(g)), g, uGrade.w) * uTint.rgb;
    return mix(color, g, clamp(uGrade.x, 0.0, 1.0));
}

void main()
{
    vec2 p = gl_FragCoord.xy;
    vec4 source = texelFetch(uColor, ivec2(p), 0);

    gRectMin = max(uViewport.xy, vec2(0.0));
    gRectMax = min(uViewport.xy + uViewport.zw, uTarget.xy);
    if (!inRect(p))
    {
        oColor = source;
        return;
    }

    Surface s = surfaceAt(p);
    if (uEnhExtra.y > 0.5) // FIX-SCN16: "Shadows" debug view (6)
    {
        if (s.sky)
        {
            oColor = vec4(0.0, 0.0, 0.0, 1.0);
            return;
        }
        vec3 n = normalAt(s, p);
        vec3 scTint;
        float scVis = sceneryShadowTint(s, n, scTint);
        float chVis = charShadow(s, n);
        vec3 tint = (chVis < scVis) ? vec3(0.25, 0.5, 1.0) : scTint;
        float vis = min(scVis, chVis);
        oColor = vec4(tint * vis, 1.0);
        return;
    }

    vec3 color = source.rgb;
    float shade = 1.0;
    float vShadow = 1.0; // FEAT-LIGHT1
    vec3 nSurf = vec3(0.0, 1.0, 0.0); // FEAT-LIGHT1
    bool hasNormal = false; // FEAT-LAMP

    if (!s.sky && (uAo.x > 0.0 || uShadow.x > 0.0))
    {
        vec3 n = normalAt(s, p);
        nSurf = n; // FEAT-LIGHT1
        hasNormal = true; // FEAT-LAMP
        float error = depthError(s, p);
        if (uAo.x > 0.0)
            shade *= ambientOcclusion(s, n, p, error);
        if (uShadow.x > 0.0)
        {
            vShadow = (uScenery.x > 0.5) ? min(sceneryShadow(s, n), charShadow(s, n)) : sunShadow(s, n, error); // FEAT-SCN4 FEAT-SCN10
            shade *= vShadow;
        }
        color *= shade;
    }

    if (!s.sky && uLightSun.w > 0.0 && uShadow.x > 0.0 && uScenery.x > 0.5 && uSunDir.w > 0.5) // FEAT-LIGHT1
    {
        float lit = clamp((vShadow - (1.0 - uShadow.x)) / uShadow.x, 0.0, 1.0) * smoothstep(0.0, 0.35, dot(nSurf, uSunDir.xyz));
        color *= mix(vec3(1.0), mix(uLightShade.rgb, uLightSun.rgb, lit), uLightSun.w);
    }

    int lampCount = clamp(int(uLampInfo.x + 0.5), 0, 32); // FEAT-LAMP
    if (!s.sky && lampCount > 0)
    {
        if (!hasNormal)
        {
            nSurf = normalAt(s, p);
            hasNormal = true;
        }
        vec3 lampSum = vec3(0.0);
        for (int i = 0; i < lampCount; ++i)
        {
            vec3 v = uLampPosRadius[i].xyz - s.world;
            float r = uLampPosRadius[i].w;
            float d = length(v);
            if (d < r && d > 1e-5 && r > 1e-5)
            {
                float t = d / r;
                float f = 1.0 - t * t;
                f *= f;
                float k = max(dot(nSurf, v / d), 0.0) * 0.8 + 0.2;
                lampSum += source.rgb * uLampColor[i].rgb * uLampColor[i].w * f * k;
            }
        }
        color += lampSum;
    }

    vec3 viewDir = vec3(0.0, 1.0, 0.0); // FEAT-ATMO
    float raySurfDist = uRaysParam.x;
    if (!s.sky)
    {
        vec3 toPix = s.world - uCamPos.xyz;
        raySurfDist = length(toPix);
        viewDir = (raySurfDist > 1e-6) ? (toPix / raySurfDist) : vec3(0.0, 0.0, 1.0);
    }
    else
    {
        vec2 ndcSky = (p - uViewport.xy) / uViewport.zw * 2.0 - 1.0;
        vec4 hNear = uWorldFromNdc * vec4(ndcSky, 0.2, 1.0);
        vec4 hFar = uWorldFromNdc * vec4(ndcSky, 0.8, 1.0);
        if (abs(hNear.w) > 1e-20 && abs(hFar.w) > 1e-20)
        {
            vec3 dSky = (hFar.xyz / hFar.w) - (hNear.xyz / hNear.w);
            float lSky = length(dSky);
            if (lSky > 1e-6)
                viewDir = dSky / lSky;
        }
    }

    vec3 fogCol = uFogColor.rgb; // FEAT-ATMO: haze toward the sun
    if (uSunDir.w > 0.5 && uFogSun.w > 0.0)
    {
        float sunAlign = pow(max(dot(viewDir, uSunDir.xyz), 0.0), max(uFogSunParam.x, 1.0));
        fogCol = mix(uFogColor.rgb, uFogSun.rgb, clamp(uFogSun.w * sunAlign, 0.0, 1.0));
    }

    float fog = uFogColor.a > 0.0 ? fogAmount(s) : 0.0;
    color = mix(color, fogCol, fog);

    if (uRays.w > 0.0 && uRaysParam.x > 0.0 && uSunDir.w > 0.5 && (uScenery.x > 0.5 || uFarScenery.x > 0.5)) // FEAT-ATMO: shadow-map light rays
    {
        float rayLen = s.sky ? uRaysParam.x : min(raySurfDist, uRaysParam.x);
        float stepLen = rayLen / 32.0;
        float jitter = noiseAt(p);
        float litSum = 0.0;
        for (int i = 0; i < 32; ++i)
        {
            float t = (float(i) + jitter) * stepLen;
            vec3 wp = uCamPos.xyz + viewDir * t;
            bool sampled = false;
            if (uScenery.x > 0.5)
            {
                vec4 scNear = uSunFromWorld * vec4(wp, 1.0);
                vec2 uvNear = scNear.xy * 0.5 + 0.5;
                float depthNear = scNear.z - 1.5 / max(uScenery.w, 1.0);
                if (uvNear.x > 0.0 && uvNear.x < 1.0 && uvNear.y > 0.0 && uvNear.y < 1.0 && depthNear > 0.0 && depthNear < 1.0)
                {
                    litSum += texture(uSunMap, vec3(uvNear, depthNear));
                    sampled = true;
                }
            }
            if (!sampled && uFarScenery.x > 0.5)
            {
                vec4 scFar = uFarFromWorld * vec4(wp, 1.0);
                vec2 uvFar = scFar.xy * 0.5 + 0.5;
                float depthFar = scFar.z - 2.0 / max(uFarScenery.w, 1.0);
                if (uvFar.x > 0.0 && uvFar.x < 1.0 && uvFar.y > 0.0 && uvFar.y < 1.0 && depthFar > 0.0 && depthFar < 1.0)
                {
                    litSum += texture(uFarMap, vec3(uvFar, depthFar));
                    sampled = true;
                }
            }
            if (!sampled)
                litSum += 1.0;
        }
        float litRay = pow(litSum / 32.0, max(uRaysExtra.y, 1.0)); // FIX-SHAFT2
        float side = clamp(uRaysExtra.x, 0.0, 1.0); // FIX-SHAFT2
        float phase = side + (1.0 - side) * pow(max(dot(viewDir, uSunDir.xyz), 0.0), max(uRaysParam.y, 1.0)); // FIX-SHAFT2
        if (s.sky)
            phase *= clamp(uRaysParam.z, 0.0, 1.0); // FIX-ATMO2
        color += uRays.rgb * uRays.w * litRay * (rayLen / uRaysParam.x) * phase;
    }

    if (uShafts.y > 0.0)
        color += lightShafts(p);

    // Only the picture's detail is blurred; the darkening and fog above stay.
    if (!s.sky && uDof.x > 0.0)
        color += depthOfFieldDelta(s, p, source.rgb) * shade * (1.0 - fog);

    if (uBloom.x > 0.0)
        color += bloomColor(p);

    if (uGrade.x > 0.0)
        color = grading(color);

    float shoulder = clamp(uFogSunParam.z, 0.0, 1.0); // FEAT-ATMO: highlight shoulder
    if (shoulder > 0.0)
    {
        const float k = 0.8;
        vec3 over = max(color - k, vec3(0.0));
        vec3 sCol = k + (1.0 - k) * (1.0 - exp(-over / (1.0 - k)));
        vec3 mask = step(vec3(k), color);
        color = mix(color, mix(color, sCol, mask), shoulder);
    }

    if (uLampInfo.y > 0.5 && lampCount > 0) // FEAT-LAMP: markers over final colour
    {
        int selIdx = int(uLampInfo.z + (uLampInfo.z >= 0.0 ? 0.5 : -0.5));
        for (int i = 0; i < lampCount; ++i)
        {
            vec4 clip = uClipFromWorld * vec4(uLampPosRadius[i].xyz, 1.0);
            if (clip.w > 0.0)
            {
                vec2 mp = (clip.xy / clip.w * 0.5 + 0.5) * uViewport.zw + uViewport.xy;
                float distPx = length(p - mp);
                bool isSel = (i == selIdx);
                float coreR = isSel ? 5.0 : 3.0;
                float rimR = coreR + 1.5;
                if (distPx <= coreR)
                    color = uLampColor[i].rgb;
                else if (distPx <= rimR)
                    color = isSel ? vec3(1.0) : vec3(0.05);
            }
        }
    }

    oColor = vec4(clamp(color, 0.0, 1.0), source.a);
}
