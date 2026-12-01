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
    vec4 uWorldTint;        // FEAT-NIGHT: rgb = tint, w = brightness
    vec4 uWorldExtra;       // FEAT-NIGHT: x = sky
    vec4 uLampPreview;      // FEAT-PICK: xyz = place point, w = valid
    vec4 uBeamInfo;         // FEAT-BEAM: x = count, y = selected
    vec4 uBeamPosLen[16];   // FEAT-BEAM: xyz = pos, w = length
    vec4 uBeamDirWidth[16]; // FEAT-BEAM: xyz = dir, w = width
    vec4 uBeamColor[16];    // FEAT-BEAM: rgb = color, w = intensity
    vec4 uBeamExtra[16];    // FEAT-BEAM: x = spread
    vec4 uMistInfo;         // FEAT-MIST: x = count, y = time s, z = wisp, w = steps
    vec4 uMistDrift;        // FEAT-MIST: xyz = velocity, w = breath
    vec4 uMistPosR[128];    // FEAT-MIST: xyz = pos, w = radius
    vec4 uMistColH[128];    // FEAT-MIST: rgb = color, w = height
    vec4 uMistDens[32];     // FEAT-MIST: 4 densities per vec4
    vec4 uLampGlow[32];     // FEAT-GLOW: x = glow, y = glowSize
    vec4 uFormSky;          // FEAT-FORM: rgb = skycolor, w = strength
    vec4 uFormGround;       // FEAT-FORM: rgb = groundcolor, w = smooth
    vec4 uFormExtra;        // FEAT-FORM: x = sun
    vec4 uBrushPreview;     // FIX-PREVIEW: xyz = hit point, w = brush radius
    vec4 uBrushShape;       // FEAT-GRASS2 FEAT-AIDS: z=0 off, z=1 grass (x=centreH, y=edgeH), z=2 fog (x=h), w=highlightMist
    vec4 uSkySun;           // FEAT-OURSUN: rgb = color, w = size (rad, 0 = off)
    vec4 uSkySunExtra;      // FEAT-OURSUN: x = glow, y = showOurSun (0/1)
    vec4 uShapeInfo;        // FEAT-SHAPE: x = shape (0/1/2), y = angle (rad), z = aspect
    vec4 uAreaInfo;         // FEAT-AREA: x = count, y = closed (0/1), z = use (0=grass, 1=fog, 2=copy)
    vec4 uAreaPts[32];      // FEAT-AREA: xyz = point pos
    vec4 uAreaLevel;        // FEAT-AREA2: x = stayLevel (0/1), y = refY, z = cosMaxSlope, w = heightRange
    vec4 uBeamDraftSrc;     // FEAT-BEAMDRAFT: xyz = Source, w = active (0/1)
    vec4 uBeamDraftDst;     // FEAT-BEAMDRAFT: xyz = Target, w = selectedHandle (0/1)
    vec4 uBeamDraftParam;   // FEAT-BEAMDRAFT: x = length, y = width, z = spread, w = stopAtTarget (0/1)
    vec4 uFogvInfo;         // FEAT-VOLFOG FEAT-VOLFOG2: x = enabled (0/1), y = range, z = sky (0..1)
    vec4 uBeamLook;         // FEAT-BEAMRAYS: x = rays (0..1), y = count (3..30), z = softness (0..1), w = shimmerPhase
    vec4 uBounceOriginCell; // FEAT-BOUNCE: xyz = grid origin, w = cell size (0 when not ready)
    vec4 uBounceCounts;     // FEAT-BOUNCE: x = nx, y = ny, z = nz, w = debugView7 (0/1)
    vec4 uBounceParams;     // FEAT-BOUNCE2: x = strength, y = sat, z = sky, w = fade (0..1)
    vec4 uReliefExtra;      // FEAT-RELIEF FEAT-RELIEF2: x = debugView8 (0/1), y = fade (0..1)
    vec4 uReliefParams;     // FEAT-RELIEF2: x = strength, y = cavity
};

layout(set = 0, binding = 7) uniform sampler2DShadow uSunMap; // FEAT-SCN4
layout(set = 0, binding = 8) uniform sampler2DShadow uCharMap; // FEAT-SCN10
layout(set = 0, binding = 9) uniform sampler2DShadow uFarMap; // FIX-SCN14
layout(set = 0, binding = 10) uniform sampler2DShadow uCharFarMap; // FIX-SCN16
layout(set = 0, binding = 11) uniform sampler2D uShadowHist; // FIX-SCN22
layout(set = 0, binding = 12) uniform sampler2D uBloomTex; // FIX-ATMO2
layout(set = 0, binding = 13) uniform sampler2D uGrassMask; // FEAT-GRASSMASK
layout(set = 0, binding = 14) uniform sampler2D uFogVol; // FEAT-VOLFOG
layout(set = 0, binding = 15) uniform sampler2D uFogLightEnd; // FEAT-VOLFOG
layout(set = 0, binding = 16) uniform sampler2D uFogVolNonHaze; // FEAT-VOLFOG2
layout(std430, set = 0, binding = 17) readonly buffer BounceGrid { // FEAT-BOUNCE
    vec4 uBounceProbes[];
};
layout(set = 0, binding = 18) uniform sampler2D uReliefTex; // FEAT-RELIEF
layout(set = 0, binding = 19) uniform sampler2D uReliefGeoTex; // FEAT-RELIEF2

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

vec3 areaUseColor(int use) // FEAT-AREA2: grass green, fog cyan, copy orange
{
    if (use == 1) return vec3(0.2, 0.85, 1.0);
    if (use == 2) return vec3(1.0, 0.55, 0.1);
    return vec3(0.2, 0.9, 0.25);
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

vec3 smoothNormal(Surface s, vec2 p, vec3 n) // FEAT-FORM
{
    const vec2 offs[8] = vec2[8](
        vec2( 3.0,  0.0), vec2(-3.0,  0.0), vec2( 0.0,  3.0), vec2( 0.0, -3.0),
        vec2( 5.0,  5.0), vec2(-5.0,  5.0), vec2( 5.0, -5.0), vec2(-5.0, -5.0)
    );
    vec3 sum = n;
    for (int i = 0; i < 8; ++i)
    {
        vec2 q = p + offs[i];
        if (!inRect(q))
            continue;
        Surface sk = surfaceAt(q);
        if (sk.sky || abs(sk.dist - s.dist) > 0.02 * s.dist)
            continue;
        vec3 nk = normalAt(sk, q);
        float w = pow(max(dot(nk, n), 0.0), 4.0);
        sum += nk * w;
    }
    float len = length(sum);
    return (len > 1e-6) ? (sum / len) : n;
}

float noiseAt(vec2 p) // fixed per pixel, so the pattern does not flicker
{
    return fract(52.9829189 * fract(dot(floor(p), vec2(0.06711056, 0.00583715))));
}

float hash31(vec3 p) // FEAT-MIST
{
    p = fract(p * 0.1031);
    p += dot(p, p.yzx + 33.33);
    return fract((p.x + p.y) * p.z);
}

float valueNoise3(vec3 p) // FEAT-MIST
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
    return mix(mix(mix(n000, n100, u.x), mix(n010, n110, u.x), u.y),
               mix(mix(n001, n101, u.x), mix(n011, n111, u.x), u.y), u.z);
}

float mistNoise(vec3 p) // FEAT-MIST: 2-octave 3D value noise
{
    return 0.65 * valueNoise3(p) + 0.35 * valueNoise3(p * 2.03 + vec3(13.7, 7.1, 29.3));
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

vec4 sampleBounceLight(vec3 worldPos, vec3 n, out float gridFade) // FEAT-BOUNCE FEAT-BOUNCE2
{
    float cell = uBounceOriginCell.w;
    vec3 pSample = worldPos + n * (0.5 * cell);
    ivec3 counts = ivec3(uBounceCounts.xyz);
    ivec3 maxIdx = max(counts - 1, ivec3(0));
    vec3 gridMin = uBounceOriginCell.xyz;
    vec3 gridMax = gridMin + vec3(maxIdx) * cell;
    vec3 outside = max(max(gridMin - pSample, pSample - gridMax), vec3(0.0));
    gridFade = 1.0 - smoothstep(0.0, 2.0 * cell, length(outside));

    vec3 g = clamp((pSample - gridMin) / cell, vec3(0.0), vec3(maxIdx));
    ivec3 i0 = min(ivec3(floor(g)), maxIdx);
    ivec3 i1 = min(i0 + 1, maxIdx);
    vec3 f = g - vec3(i0);

    vec4 f0 = vec4(0.0), f1 = vec4(0.0), f2 = vec4(0.0), f3 = vec4(0.0), f4 = vec4(0.0), f5 = vec4(0.0);
    float wSum = 0.0;
    for (int dz = 0; dz < 2; ++dz)
    {
        int iz = (dz == 0) ? i0.z : i1.z;
        float wz = (dz == 0) ? (1.0 - f.z) : f.z;
        for (int dy = 0; dy < 2; ++dy)
        {
            int iy = (dy == 0) ? i0.y : i1.y;
            float wy = (dy == 0) ? (1.0 - f.y) : f.y;
            for (int dx = 0; dx < 2; ++dx)
            {
                int ix = (dx == 0) ? i0.x : i1.x;
                float wx = (dx == 0) ? (1.0 - f.x) : f.x;
                vec3 probePos = gridMin + vec3(ix, iy, iz) * cell;
                vec3 toProbe = probePos - worldPos;
                float dLen = length(toProbe);
                float nd = (dLen > 1e-4) ? dot(n, toProbe / dLen) : 1.0;
                float frontW = mix(0.02, 1.0, smoothstep(-0.25, 0.35, nd));
                float w = wx * wy * wz * frontW;
                uint baseIdx = uint((iz * counts.y + iy) * counts.x + ix) * 6u;
                f0 += uBounceProbes[baseIdx + 0u] * w;
                f1 += uBounceProbes[baseIdx + 1u] * w;
                f2 += uBounceProbes[baseIdx + 2u] * w;
                f3 += uBounceProbes[baseIdx + 3u] * w;
                f4 += uBounceProbes[baseIdx + 4u] * w;
                f5 += uBounceProbes[baseIdx + 5u] * w;
                wSum += w;
            }
        }
    }
    float invW = (wSum > 1e-6) ? (1.0 / wSum) : 0.0;
    vec4 cX = (n.x >= 0.0 ? f0 : f1) * invW;
    vec4 cY = (n.y >= 0.0 ? f2 : f3) * invW;
    vec4 cZ = (n.z >= 0.0 ? f4 : f5) * invW;
    vec3 n2 = n * n;
    return cX * n2.x + cY * n2.y + cZ * n2.z;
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
    if (uBounceCounts.w > 0.5) // FEAT-BOUNCE: "Bounce light" debug view (7)
    {
        if (s.sky || uBounceOriginCell.w <= 0.0)
        {
            oColor = vec4(0.0, 0.0, 0.0, 1.0);
            return;
        }
        vec3 nRaw = normalAt(s, p);
        vec4 gmDbg = texelFetch(uGrassMask, ivec2(p), 0);
        vec3 n = (gmDbg.a > 0.0) ? normalize(mix(nRaw, normalize(gmDbg.rgb * 2.0 - 1.0), gmDbg.a)) : smoothNormal(s, p, nRaw);
        float gridFade = 1.0;
        vec4 b = sampleBounceLight(s.world, n, gridFade);
        oColor = vec4((b.rgb * 2.0 + vec3(0.25 * b.a)) * gridFade, 1.0);
        return;
    }
    if (uReliefExtra.x > 0.5) // FEAT-RELIEF: "Relief" debug view (8)
    {
        vec4 rel = texelFetch(uReliefTex, ivec2(p), 0);
        if (rel.a > 0.0 && !s.sky)
        {
            vec3 rn = normalize(rel.rgb * 2.0 - 1.0);
            vec3 sdir = (uSunDir.w > 0.5) ? normalize(uSunDir.xyz) : vec3(0.0, 1.0, 0.0);
            float grey = (0.25 + 0.75 * max(dot(rn, sdir), 0.0)) * mix(0.7, 1.15, rel.a);
            oColor = vec4(vec3(grey), 1.0);
        }
        else
        {
            oColor = vec4(source.rgb * 0.3, 1.0);
        }
        return;
    }

    vec3 worldFactor = uWorldTint.rgb * (s.sky ? uWorldExtra.x : uWorldTint.w); // FEAT-NIGHT
    vec3 color = source.rgb * worldFactor;
    float shade = 1.0;
    float vShadow = 1.0; // FEAT-LIGHT1
    vec3 nSurf = vec3(0.0, 1.0, 0.0); // FEAT-LIGHT1
    bool hasNormal = false; // FEAT-LAMP
    vec4 gm = s.sky ? vec4(0.0) : texelFetch(uGrassMask, ivec2(p), 0); // FEAT-GRASSMASK
    vec3 gmGroundN = (gm.a > 0.0) ? normalize(gm.rgb * 2.0 - 1.0) : vec3(0.0, 1.0, 0.0);

    if (!s.sky && (uAo.x > 0.0 || uShadow.x > 0.0))
    {
        vec3 n = normalAt(s, p);
        if (gm.a > 0.0) // FEAT-GRASSMASK
            n = normalize(mix(n, gmGroundN, gm.a));
        nSurf = n; // FEAT-LIGHT1
        hasNormal = true; // FEAT-LAMP
        float error = depthError(s, p);
        if (uAo.x > 0.0)
        {
            float ao = ambientOcclusion(s, n, p, error);
            if (gm.a > 0.0) // FEAT-GRASSMASK
                ao = mix(ao, 1.0, gm.a);
            shade *= ao;
        }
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

    bool hasRelief = false; // FEAT-RELIEF2
    vec3 reliefDelta = vec3(0.0);
    float reliefHeight = 0.5;
    if (!s.sky && uReliefExtra.y > 0.0)
    {
        vec4 rel = texelFetch(uReliefTex, ivec2(p), 0);
        vec4 relGeo = texelFetch(uReliefGeoTex, ivec2(p), 0);
        if (rel.a > 0.0 && relGeo.a > 0.5)
        {
            vec3 nPert = normalize(rel.rgb * 2.0 - 1.0);
            vec3 nGeo = normalize(relGeo.rgb * 2.0 - 1.0);
            reliefDelta = (nPert - nGeo) * (1.0 - gm.a) * uReliefExtra.y;
            reliefHeight = rel.a;
            hasRelief = true;
        }
    }

    int lampCount = clamp(int(uLampInfo.x + 0.5), 0, 32); // FEAT-LAMP
    vec3 nUse = nSurf; // FEAT-FORM
    if (!s.sky && (uFormSky.w > 0.0 || lampCount > 0)) // FEAT-FORM FEAT-LAMP
    {
        if (!hasNormal)
        {
            nSurf = normalAt(s, p);
            if (gm.a > 0.0) // FEAT-GRASSMASK
                nSurf = normalize(mix(nSurf, gmGroundN, gm.a));
            hasNormal = true;
        }
        nUse = (uFormGround.w > 0.0) ? normalize(mix(nSurf, smoothNormal(s, p, nSurf), uFormGround.w)) : nSurf;
    }

    vec3 nShadeUse = hasRelief ? normalize(nUse + reliefDelta) : nUse; // FEAT-RELIEF2
    if (!s.sky && uFormSky.w > 0.0) // FEAT-FORM
    {
        vec3 hemi = mix(uFormGround.rgb, uFormSky.rgb, clamp(nShadeUse.y * 0.5 + 0.5, 0.0, 1.0));
        float ndlForm = (uSunDir.w > 0.5) ? dot(nShadeUse, uSunDir.xyz) : 0.0;
        float side = 1.0 + uFormExtra.x * (ndlForm * 0.5);
        color *= mix(vec3(1.0), hemi * side, uFormSky.w);
    }

    if (!s.sky && lampCount > 0)
    {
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
                float k = max(dot(nShadeUse, v / d), 0.0) * 0.8 + 0.2;
                lampSum += source.rgb * uLampColor[i].rgb * uLampColor[i].w * f * k;
            }
        }
        color += lampSum;
    }

    if (!s.sky && uBounceParams.w > 0.0 && uBounceOriginCell.w > 0.0) // FEAT-BOUNCE2
    {
        if (!hasNormal)
        {
            nSurf = normalAt(s, p);
            if (gm.a > 0.0) // FEAT-GRASSMASK
                nSurf = normalize(mix(nSurf, gmGroundN, gm.a));
            hasNormal = true;
        }
        vec3 nBounce = (gm.a > 0.0) ? nSurf : smoothNormal(s, p, nSurf);
        if (hasRelief) // FEAT-RELIEF2
            nBounce = normalize(nBounce + reliefDelta);
        float gridFade = 1.0;
        vec4 b = sampleBounceLight(s.world, nBounce, gridFade);
        float bWeight = uBounceParams.w * gridFade;
        if (bWeight > 0.0)
        {
            float lum = dot(b.rgb, vec3(0.2126, 0.7152, 0.0722));
            vec3 indirect = max(vec3(0.0), mix(vec3(lum), b.rgb, uBounceParams.y));
            float sunlit = (uShadow.x > 0.0) ? clamp((vShadow - (1.0 - uShadow.x)) / uShadow.x, 0.0, 1.0) : 1.0;
            if (uSunDir.w > 0.5)
                sunlit *= smoothstep(0.0, 0.35, dot(nSurf, uSunDir.xyz));
            color += color * indirect * (uBounceParams.x * bWeight * (1.0 - 0.6 * sunlit));
            color *= max(0.0, 1.0 + (uBounceParams.z * bWeight) * (b.a - 0.5) * 0.5);
        }
    }

    if (hasRelief) // FEAT-RELIEF2
    {
        if (uSunDir.w > 0.5)
        {
            vec3 L = normalize(uSunDir.xyz);
            float sunDiff = dot(reliefDelta, L);
            color *= clamp(1.0 + uReliefParams.x * sunDiff * mix(0.3, 1.0, vShadow), 0.5, 1.6);
        }
        float groove = uReliefParams.y * smoothstep(0.0, 0.5, 0.5 - reliefHeight) * (1.0 - gm.a) * uReliefExtra.y;
        color *= max(0.0, 1.0 - groove);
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

    float fog = 0.0; // FEAT-VOLFOG
    if (uFogvInfo.x > 0.5) // FEAT-VOLFOG: trilinear froxel lookup; skips old distance fog
    {
        float zFar = max(uFogvInfo.y, 10.0);
        float sampleDist = s.sky ? zFar : min(raySurfDist, zFar);
        vec2 vpUv = clamp((p - uViewport.xy) / uViewport.zw, vec2(0.0), vec2(1.0));
        vec2 fxy = vpUv * vec2(160.0, 90.0) - 0.5;
        ivec2 c0 = ivec2(clamp(floor(fxy), vec2(0.0), vec2(159.0, 89.0)));
        ivec2 c1 = ivec2(clamp(vec2(c0) + 1.0, vec2(0.0), vec2(159.0, 89.0)));
        vec2 f2 = clamp(fxy - vec2(c0), vec2(0.0), vec2(1.0));

        float kf = clamp(64.0 * log(max(sampleDist, 2.0) / 2.0) / log(zFar / 2.0) - 0.5, 0.0, 63.0);
        int k0 = int(floor(kf));
        int k1 = min(k0 + 1, 63);
        float fk = kf - float(k0);

        ivec2 t0 = ivec2(k0 & 7, k0 >> 3) * ivec2(160, 90);
        vec4 s0 = mix(mix(texelFetch(uFogVol, t0 + c0, 0), texelFetch(uFogVol, t0 + ivec2(c1.x, c0.y), 0), f2.x),
                      mix(texelFetch(uFogVol, t0 + ivec2(c0.x, c1.y), 0), texelFetch(uFogVol, t0 + c1, 0), f2.x), f2.y);
        ivec2 t1 = ivec2(k1 & 7, k1 >> 3) * ivec2(160, 90);
        vec4 s1 = mix(mix(texelFetch(uFogVol, t1 + c0, 0), texelFetch(uFogVol, t1 + ivec2(c1.x, c0.y), 0), f2.x),
                      mix(texelFetch(uFogVol, t1 + ivec2(c0.x, c1.y), 0), texelFetch(uFogVol, t1 + c1, 0), f2.x), f2.y);
        vec4 fogVal = mix(s0, s1, fk);

        if (!s.sky && raySurfDist > zFar)
        {
            ivec2 tEnd = ivec2(7 * 160, 7 * 90);
            vec4 endCell = mix(mix(texelFetch(uFogLightEnd, tEnd + c0, 0), texelFetch(uFogLightEnd, tEnd + ivec2(c1.x, c0.y), 0), f2.x),
                               mix(texelFetch(uFogLightEnd, tEnd + ivec2(c0.x, c1.y), 0), texelFetch(uFogLightEnd, tEnd + c1, 0), f2.x), f2.y);
            float extraDist = raySurfDist - zFar;
            float extraTrans = exp(-endCell.a * extraDist);
            vec3 extraScat = (endCell.a > 1e-6) ? (endCell.rgb / endCell.a) * (1.0 - extraTrans) : endCell.rgb * extraDist;
            fogVal.rgb = fogVal.rgb + fogVal.a * extraScat;
            fogVal.a = fogVal.a * extraTrans;
        }
        if (s.sky) // FEAT-VOLFOG2: fogv.sky scales haze-only coverage on sky pixels
        {
            vec4 nh0 = mix(mix(texelFetch(uFogVolNonHaze, t0 + c0, 0), texelFetch(uFogVolNonHaze, t0 + ivec2(c1.x, c0.y), 0), f2.x),
                           mix(texelFetch(uFogVolNonHaze, t0 + ivec2(c0.x, c1.y), 0), texelFetch(uFogVolNonHaze, t0 + c1, 0), f2.x), f2.y);
            vec4 nh1 = mix(mix(texelFetch(uFogVolNonHaze, t1 + c0, 0), texelFetch(uFogVolNonHaze, t1 + ivec2(c1.x, c0.y), 0), f2.x),
                           mix(texelFetch(uFogVolNonHaze, t1 + ivec2(c0.x, c1.y), 0), texelFetch(uFogVolNonHaze, t1 + c1, 0), f2.x), f2.y);
            vec4 fogNh = mix(nh0, nh1, fk);
            vec3 colFull = color * fogVal.a + fogVal.rgb;
            vec3 colNoHaze = color * fogNh.a + fogNh.rgb;
            float skyAmt = clamp(uFogvInfo.z, 0.0, 1.0);
            color = mix(colNoHaze, colFull, skyAmt);
            fog = clamp(1.0 - mix(fogNh.a, fogVal.a, skyAmt), 0.0, 1.0);
        }
        else
        {
            fog = clamp(1.0 - fogVal.a, 0.0, 1.0);
            color = color * fogVal.a + fogVal.rgb;
        }
    }
    else
    {
        vec3 fogCol = uFogColor.rgb; // FEAT-ATMO: haze toward the sun
        if (uSunDir.w > 0.5 && uFogSun.w > 0.0)
        {
            float sunAlign = pow(max(dot(viewDir, uSunDir.xyz), 0.0), max(uFogSunParam.x, 1.0));
            fogCol = mix(uFogColor.rgb, uFogSun.rgb, clamp(uFogSun.w * sunAlign, 0.0, 1.0));
        }

        fog = uFogColor.a > 0.0 ? fogAmount(s) : 0.0;
        color = mix(color, fogCol, fog);
    }

    int puffCount = clamp(int(uMistInfo.x + 0.5), 0, 128); // FEAT-MIST FIX-MISTPERF: painted fog volumes
    if (puffCount > 0 && (uFogvInfo.x <= 0.5 || uBrushShape.w > 0.5)) // FEAT-VOLFOG2: skip old puff march when fogv.on unless Highlight fog is on
    {
        float surfT = s.sky ? 1e6 : raySurfDist;
        int mistSteps = clamp(int(uMistInfo.w + 0.5), 4, 16);
        int totalSteps = mistSteps * 2;
        float mJitter = noiseAt(p);

        int keptIdx[16];
        float keptT0[16];
        float keptT1[16];
        int keptCount = 0;
        float tmin = 1e30;
        float tmax = 0.0;

        for (int i = 0; i < puffCount && keptCount < 16; ++i)
        {
            float dens = uMistDens[i >> 2][i & 3];
            if (dens <= 0.0)
                continue;
            vec3 p0 = uMistPosR[i].xyz;
            float rad = max(uMistPosR[i].w, 1.0);
            float hgt = max(uMistColH[i].w, 1.0);
            vec3 sScale = vec3(1.0, rad / hgt, 1.0);
            vec3 roS = (uCamPos.xyz - p0) * sScale;
            vec3 rdS = viewDir * sScale;
            float aQ = dot(rdS, rdS);
            float bQ = dot(roS, rdS);
            float cQ = dot(roS, roS) - rad * rad;
            float disc = bQ * bQ - aQ * cQ;
            if (disc <= 0.0 || aQ <= 1e-12)
                continue;
            float sq = sqrt(disc);
            float t0 = max(0.0, (-bQ - sq) / aQ);
            float t1 = min(surfT, (-bQ + sq) / aQ);
            if (t1 <= t0)
                continue;
            keptIdx[keptCount] = i;
            keptT0[keptCount] = t0;
            keptT1[keptCount] = t1;
            ++keptCount;
            tmin = min(tmin, t0);
            tmax = max(tmax, t1);
        }

        if (keptCount > 0 && tmax > tmin)
        {
            float dtStep = (tmax - tmin) / float(totalSteps);
            float refRad = max(uMistPosR[keptIdx[0]].w, 1.0);
            vec3 driftOff = uMistDrift.xyz; // FIX-WINDPHASE: accumulated CPU drift offset
            vec3 slowOff = vec3(uMistInfo.y * 0.04, uMistInfo.y * 0.025, -uMistInfo.y * 0.03);
            float totalOd = 0.0;
            vec3 mistColSum = vec3(0.0);
            vec3 meanPosSum = vec3(0.0);

            for (int k = 0; k < totalSteps; ++k)
            {
                float tSample = tmin + (float(k) + mJitter) * dtStep;
                vec3 wp = uCamPos.xyz + viewDir * tSample;
                float stepDens = 0.0;
                vec3 stepColSum = vec3(0.0);

                for (int j = 0; j < keptCount; ++j)
                {
                    if (tSample < keptT0[j] || tSample > keptT1[j])
                        continue;
                    int idx = keptIdx[j];
                    float dens = uMistDens[idx >> 2][idx & 3];
                    vec3 p0 = uMistPosR[idx].xyz;
                    float rad = max(uMistPosR[idx].w, 1.0);
                    float hgt = max(uMistColH[idx].w, 1.0);
                    vec3 sScale = vec3(1.0, rad / hgt, 1.0);
                    vec3 dS = (wp - p0) * sScale;
                    float r2 = clamp(dot(dS, dS) / (rad * rad), 0.0, 1.0);
                    float falloff = (1.0 - r2) * (1.0 - r2);
                    float breathMul = 1.0 + uMistDrift.w * sin(uMistInfo.y * 0.35 + float(idx) * 1.7);
                    float d = dens * falloff * breathMul;
                    stepDens += d;
                    stepColSum += uMistColH[idx].rgb * d;
                }

                if (stepDens > 0.0)
                {
                    float n = mistNoise((wp - driftOff) / (refRad * 0.6) + slowOff);
                    float wispTerm = mix(1.0, smoothstep(0.3, 0.7, n) * 2.0, uMistInfo.z);
                    float stepOd = stepDens * wispTerm * dtStep / 120.0;
                    totalOd += stepOd;
                    mistColSum += (stepColSum / stepDens) * stepOd;
                    meanPosSum += wp * stepOd;
                    if (1.0 - exp(-totalOd) > 0.97)
                        break;
                }
            }

            if (totalOd > 0.0)
            {
                if (uBrushShape.w > 0.5) // FEAT-AIDS: highlight fog
                {
                    color = mix(color, vec3(1.0, 0.15, 0.9), max(1.0 - exp(-totalOd), 0.6));
                }
                else
                {
                    vec3 mistCol = mistColSum / totalOd;
                    vec3 meanWp = meanPosSum / totalOd;
                    for (int li = 0; li < lampCount; ++li)
                    {
                        float lr = uLampPosRadius[li].w;
                        float ld = length(uLampPosRadius[li].xyz - meanWp);
                        if (ld < lr && lr > 1e-5)
                        {
                            float lt = ld / lr;
                            float lf = 1.0 - lt * lt;
                            lf *= lf;
                            mistCol += uLampColor[li].rgb * uLampColor[li].w * lf;
                        }
                    }
                    mistCol *= worldFactor;
                    color = mix(color, mistCol, 1.0 - exp(-totalOd));
                }
            }
        }
    }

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

    if ((s.sky || s.dist > 20000.0) && uSunDir.w > 0.5 && uSkySun.w > 0.0) // FEAT-OURSUN: visible sky sun/moon
    {
        float sunSize = uSkySun.w;
        float angle = acos(clamp(dot(viewDir, uSunDir.xyz), -1.0, 1.0));
        float disc = 1.0 - smoothstep(sunSize * 0.85, sunSize, angle);
        float glow = exp(-angle / (sunSize * 4.0)) * uSkySunExtra.x;
        color = mix(color, uSkySun.rgb, disc) + uSkySun.rgb * glow * 0.5;
    }

    int beamCount = clamp(int(uBeamInfo.x + 0.5), 0, 16); // FEAT-BEAM FEAT-BEAMRAYS: analytic light beams
    if (beamCount > 0)
    {
        float tMax = s.sky ? 1e6 : raySurfDist;
        float rayAmt = clamp(uBeamLook.x, 0.0, 1.0);
        float rayCount = clamp(uBeamLook.y, 3.0, 30.0);
        float raySoft = clamp(uBeamLook.z, 0.0, 1.0);
        float shim = uBeamLook.w;

        for (int i = 0; i < beamCount; ++i)
        {
            vec3 p0 = uBeamPosLen[i].xyz;
            float bLen = max(uBeamPosLen[i].w, 1e-4);
            vec3 bDir = uBeamDirWidth[i].xyz;
            float bWidth = max(uBeamDirWidth[i].w, 1e-4);
            float bSpread = max(uBeamExtra[i].x, 0.0);
            bool isSunBeam = (uBeamExtra[i].y > 0.5); // FEAT-BEAMSUN

            float bDot = dot(viewDir, bDir);
            float denom = 1.0 - bDot * bDot;
            float t = 0.0;
            float sSeg = 0.0;
            float distToTarget = 0.0;
            vec3 pSeg = p0;

            if (isSunBeam) // FEAT-BEAMSUN: closest-point math relative to Target for float precision
            {
                vec3 tgt = p0 + bDir * bLen;
                vec3 rTgt = uCamPos.xyz - tgt;
                float cDot = dot(viewDir, rTgt);
                float fDotTgt = dot(-bDir, rTgt);
                float bDotTgt = -bDot;
                if (denom > 1e-5)
                    distToTarget = (fDotTgt - bDotTgt * cDot) / denom;
                else
                    distToTarget = fDotTgt;
                distToTarget = clamp(distToTarget, 0.0, bLen);
                pSeg = tgt - distToTarget * bDir;
                t = max(0.0, dot(pSeg - uCamPos.xyz, viewDir));
                if (t <= 0.0)
                {
                    distToTarget = clamp(fDotTgt, 0.0, bLen);
                    pSeg = tgt - distToTarget * bDir;
                }
            }
            else
            {
                vec3 r = uCamPos.xyz - p0;
                float cDot = dot(viewDir, r);
                float fDot = dot(bDir, r);
                if (denom > 1e-5)
                    sSeg = (fDot - bDot * cDot) / denom;
                else
                    sSeg = fDot;
                sSeg = clamp(sSeg, 0.0, bLen);
                t = max(0.0, dot(p0 + sSeg * bDir - uCamPos.xyz, viewDir));
                if (t <= 0.0)
                    sSeg = clamp(fDot, 0.0, bLen);
                pSeg = p0 + sSeg * bDir;
            }

            vec3 pRay = uCamPos.xyz + t * viewDir;
            float d = length(pRay - pSeg);
            float sNorm = sSeg / bLen;
            float nearTgt = exp(-distToTarget / 900.0); // FIX-BEAMFLARE: smooth flare with no corner
            float w = isSunBeam ? (bWidth * (1.0 + bSpread * nearTgt)) : (bWidth * (1.0 + bSpread * sNorm));
            float across = exp(-(d / w) * (d / w) * 2.0);
            float along = isSunBeam
                ? (smoothstep(0.0, 90.0, distToTarget) * exp(-distToTarget / 6000.0))
                : (smoothstep(0.0, 0.1, sNorm) * (1.0 - smoothstep(0.6, 1.0, sNorm)));
            float hidden = 1.0 - smoothstep(-w, w, t - tMax);
            float beamVal = across * along;

            if (rayAmt > 0.0) // FEAT-BEAMRAYS FEAT-BEAMSUN
            {
                float seed = float(i) * 17.31;
                vec3 cp = cross(bDir, viewDir);
                float cpLen = length(cp);
                vec3 side = (cpLen > 1e-4) ? (cp / cpLen) : vec3(1.0, 0.0, 0.0);
                float uLat = dot(pRay - pSeg, side) / w;

                // Lateral 1D noise (2 octaves + uneven start/end)
                float lx1 = uLat * rayCount + seed + shim * 0.7;
                float fl1 = floor(lx1);
                float fr1 = lx1 - fl1;
                fr1 = fr1 * fr1 * (3.0 - 2.0 * fr1);
                float ln1 = mix(fract(sin(fl1 * 127.1 + seed) * 43758.5453),
                                fract(sin((fl1 + 1.0) * 127.1 + seed) * 43758.5453), fr1);

                float lx2 = uLat * rayCount * 2.13 + seed * 1.7 - shim * 0.45;
                float fl2 = floor(lx2);
                float fr2 = lx2 - fl2;
                fr2 = fr2 * fr2 * (3.0 - 2.0 * fr2);
                float ln2 = mix(fract(sin(fl2 * 269.5 + seed) * 43758.5453),
                                fract(sin((fl2 + 1.0) * 269.5 + seed) * 43758.5453), fr2);

                float lxe = uLat * rayCount * 0.65 + seed + 41.7;
                float fle = floor(lxe);
                float fre = lxe - fle;
                fre = fre * fre * (3.0 - 2.0 * fre);
                float endLat = mix(fract(sin(fle * 113.5 + seed) * 43758.5453),
                                   fract(sin((fle + 1.0) * 113.5 + seed) * 43758.5453), fre);

                float lxs = uLat * rayCount * 0.85 + seed + 93.1;
                float fls = floor(lxs);
                float frs = lxs - fls;
                frs = frs * frs * (3.0 - 2.0 * frs);
                float startLat = mix(fract(sin(fls * 191.3 + seed) * 43758.5453),
                                     fract(sin((fls + 1.0) * 191.3 + seed) * 43758.5453), frs);

                // Periodic angular noise for looking down the beam axis (denom small)
                vec3 upRef = (abs(bDir.y) < 0.99) ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
                vec3 bRight = normalize(cross(upRef, bDir));
                vec3 bUp = cross(bDir, bRight);
                vec3 delta = pRay - pSeg;
                float ang01 = atan(dot(delta, bUp), dot(delta, bRight)) / 6.28318530718 + 0.5;
                float pCnt = max(3.0, floor(rayCount + 0.5));

                float ax1 = ang01 * pCnt + shim * 0.7;
                float af1 = floor(ax1);
                float afr1 = ax1 - af1;
                afr1 = afr1 * afr1 * (3.0 - 2.0 * afr1);
                float ai10 = mod(af1, pCnt);
                float ai11 = mod(af1 + 1.0, pCnt);
                float an1 = mix(fract(sin(ai10 * 127.1 + seed) * 43758.5453),
                                fract(sin(ai11 * 127.1 + seed) * 43758.5453), afr1);

                float pCnt2 = pCnt * 2.0;
                float ax2 = ang01 * pCnt2 - shim * 0.45;
                float af2 = floor(ax2);
                float afr2 = ax2 - af2;
                afr2 = afr2 * afr2 * (3.0 - 2.0 * afr2);
                float ai20 = mod(af2, pCnt2);
                float ai21 = mod(af2 + 1.0, pCnt2);
                float an2 = mix(fract(sin(ai20 * 269.5 + seed) * 43758.5453),
                                fract(sin(ai21 * 269.5 + seed) * 43758.5453), afr2);

                float axe = ang01 * pCnt;
                float afe = floor(axe);
                float afre = axe - afe;
                afre = afre * afre * (3.0 - 2.0 * afre);
                float endAng = mix(fract(sin(mod(afe, pCnt) * 113.5 + seed) * 43758.5453),
                                   fract(sin(mod(afe + 1.0, pCnt) * 113.5 + seed) * 43758.5453), afre);
                float startAng = mix(fract(sin(mod(afe, pCnt) * 191.3 + seed) * 43758.5453),
                                     fract(sin(mod(afe + 1.0, pCnt) * 191.3 + seed) * 43758.5453), afre);

                float axisBlend = smoothstep(0.04, 0.25, denom);
                float rawStreak = mix(an1 * 0.68 + an2 * 0.32, ln1 * 0.68 + ln2 * 0.32, axisBlend);
                float rayEndN = mix(endAng, endLat, axisBlend);
                float rayStartN = mix(startAng, startLat, axisBlend);

                float sharp = mix(2.8, 1.15, raySoft);
                float meanEst = mix(0.18, 0.42, raySoft);
                float streak = pow(clamp((rawStreak - 0.12) / 0.88, 0.0, 1.0), sharp) / meanEst;

                float alongRay = 0.0;
                if (isSunBeam) // FEAT-BEAMSUN: uneven ray ends only near Target; gentle distance fade, no source fade
                {
                    float tgtFadeIn = smoothstep(0.0, 90.0 * (0.3 + 1.1 * rayStartN), distToTarget);
                    float tgtEdge = mix(1.0, 1.0 - smoothstep(0.0, 120.0, 180.0 * (1.0 - rayEndN) - distToTarget), nearTgt);
                    alongRay = tgtFadeIn * tgtEdge * exp(-distToTarget / 6000.0);
                    alongRay *= 0.85 + 0.15 * sin(distToTarget * 0.013 - shim * 2.2 + seed);
                }
                else
                {
                    float rStart = 0.02 + 0.14 * rayStartN;
                    float rEnd = mix(0.55, 1.0, rayEndN);
                    alongRay = smoothstep(0.0, rStart + 0.06, sNorm) * (1.0 - smoothstep(rEnd * 0.55, rEnd, sNorm));
                    alongRay *= 0.85 + 0.15 * sin(sNorm * 8.0 - shim * 2.2 + seed);
                }

                float envPow = mix(1.3, 0.9, raySoft);
                float env = exp(-(d / w) * (d / w) * envPow) * (1.0 - smoothstep(1.25, 2.1, d / w));
                beamVal = mix(beamVal, env * streak * alongRay, rayAmt);
            }

            color += uBeamColor[i].rgb * uBeamColor[i].w * beamVal * hidden;
        }
    }

    if (lampCount > 0) // FEAT-GLOW: lamp halos
    {
        for (int i = 0; i < lampCount; ++i)
        {
            float glow = uLampGlow[i].x;
            if (glow <= 0.0)
                continue;
            float glowSize = max(uLampGlow[i].y, 1.0);
            vec3 toLamp = uLampPosRadius[i].xyz - uCamPos.xyz;
            float t = max(0.0, dot(toLamp, viewDir));
            float d = length((uCamPos.xyz + viewDir * t) - uLampPosRadius[i].xyz);
            float q = d / glowSize;
            float halo = exp(-q * q) + 0.25 * exp(-d / (glowSize * 2.5));
            float hidden = s.sky ? 1.0 : (1.0 - smoothstep(-glowSize, glowSize, t - raySurfDist));
            color += uLampColor[i].rgb * uLampColor[i].w * glow * halo * hidden;
        }
    }

    // Only the picture's detail is blurred; the darkening and fog above stay.
    if (!s.sky && uDof.x > 0.0)
        color += depthOfFieldDelta(s, p, source.rgb) * worldFactor * shade * (1.0 - fog); // FEAT-NIGHT

    if (uBloom.x > 0.0)
        color += bloomColor(p) * worldFactor; // FEAT-NIGHT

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

    if (!s.sky && uLampInfo.y > 0.5 && uBrushPreview.w > 0.0) // FIX-PREVIEW FEAT-SHAPE: world-size brush preview
    {
        float radius = uBrushPreview.w;
        float lw = max(1.5, s.dist * 0.002);
        vec3 bCol = (uLampPreview.w > 4.5) ? vec3(0.55, 0.55, 0.55) : // FEAT-GRASS3: blocked steep/height
                    (uLampPreview.w > 3.5) ? vec3(0.25, 0.95, 0.35) :
                    (uLampPreview.w > 2.5) ? vec3(1.0, 0.2, 0.2) :
                                             vec3(0.4, 0.9, 1.0);
        float dx = s.world.x - uBrushPreview.x;
        float dz = s.world.z - uBrushPreview.z;
        bool inside = false;
        bool onOuter = false;
        bool onInner = false;
        if (uShapeInfo.x < 0.5) // Circle
        {
            float r = length(s.world - uBrushPreview.xyz);
            inside = (r < radius);
            onOuter = (abs(r - radius) < lw);
            onInner = (abs(r - radius * 0.5) < lw * 0.75);
        }
        else // Square (1) or Rectangle (2)
        {
            float c = cos(uShapeInfo.y);
            float sn = sin(uShapeInfo.y);
            float lx = dx * c + dz * sn;
            float lz = -dx * sn + dz * c;
            float hx = radius;
            float asp = (uShapeInfo.x > 1.5) ? max(uShapeInfo.z, 1.0) : 1.0;
            float hz = radius / asp;
            float alx = abs(lx);
            float alz = abs(lz);
            inside = (alx < hx && alz < hz);
            onOuter = (abs(alx - hx) < lw && alz <= hz + lw) || (abs(alz - hz) < lw && alx <= hx + lw);
            onInner = (abs(alx - hx * 0.5) < lw * 0.75 && alz <= hz * 0.5 + lw) ||
                      (abs(alz - hz * 0.5) < lw * 0.75 && alx <= hx * 0.5 + lw);
        }
        if (inside)
            color = mix(color, bCol, 0.12);
        if (onOuter)
            color = mix(color, bCol, 0.85);
        else if (onInner)
            color = mix(color, bCol, 0.35);

        if (uBrushShape.z > 0.5 && uBrushShape.z < 1.5) // FEAT-GRASS2 FEAT-SHAPE: 13 height-profile dots
        {
            vec3 axisDir = vec3(1.0, 0.0, 0.0);
            if (uShapeInfo.x >= 0.5)
            {
                axisDir = vec3(cos(uShapeInfo.y), 0.0, sin(uShapeInfo.y));
            }
            else
            {
                vec4 hNearC = uWorldFromNdc * vec4(0.0, 0.0, 0.2, 1.0);
                vec4 hFarC = uWorldFromNdc * vec4(0.0, 0.0, 0.8, 1.0);
                if (abs(hNearC.w) > 1e-20 && abs(hFarC.w) > 1e-20)
                {
                    vec3 fwd = normalize((hFarC.xyz / hFarC.w) - (hNearC.xyz / hNearC.w));
                    vec3 cr = cross(fwd, vec3(0.0, 1.0, 0.0));
                    if (length(cr) > 1e-5)
                        axisDir = normalize(cr);
                }
            }
            for (int k = -6; k <= 6; ++k)
            {
                float fk = float(k) / 6.0;
                float hDot = mix(uBrushShape.x, uBrushShape.y, smoothstep(0.0, 1.0, abs(fk)));
                vec3 dotPos = uBrushPreview.xyz + axisDir * (fk * radius) + vec3(0.0, hDot, 0.0);
                vec4 clipD = uClipFromWorld * vec4(dotPos, 1.0);
                if (clipD.w > 0.0)
                {
                    vec2 dp = (clipD.xy / clipD.w * 0.5 + 0.5) * uViewport.zw + uViewport.xy;
                    float distPx = length(p - dp);
                    if (distPx <= 3.0)
                        color = vec3(0.25, 0.95, 0.35);
                    else if (distPx <= 4.5)
                        color = vec3(0.05);
                }
            }
        }
        else if (uBrushShape.z > 1.5) // FEAT-AIDS: fog volume ellipsoid preview (x = h, z = 2)
        {
            float fh = max(uBrushShape.x, 1.0);
            float hitY = uBrushPreview.y;
            vec3 cPos = uBrushPreview.xyz + vec3(0.0, 0.5 * fh, 0.0);
            vec4 hNearC = uWorldFromNdc * vec4(0.0, 0.0, 0.2, 1.0);
            vec4 hFarC = uWorldFromNdc * vec4(0.0, 0.0, 0.8, 1.0);
            vec3 camFwdH = vec3(0.0, 0.0, 1.0);
            vec3 camRightH = vec3(1.0, 0.0, 0.0);
            if (abs(hNearC.w) > 1e-20 && abs(hFarC.w) > 1e-20)
            {
                vec3 fwd = (hFarC.xyz / hFarC.w) - (hNearC.xyz / hNearC.w);
                vec3 fhDir = vec3(fwd.x, 0.0, fwd.z);
                if (length(fhDir) > 1e-5)
                    camFwdH = normalize(fhDir);
                vec3 cr = cross(camFwdH, vec3(0.0, 1.0, 0.0));
                if (length(cr) > 1e-5)
                    camRightH = normalize(cr);
            }
            for (int k = 0; k < 24; ++k)
            {
                float ang = float(k) * (6.2831853 / 24.0);
                float ca = cos(ang);
                float sa = sin(ang);
                vec3 pts[3] = {
                    cPos + camRightH * (ca * radius) + vec3(0.0, sa * fh, 0.0),
                    cPos + camFwdH * (ca * radius) + vec3(0.0, sa * fh, 0.0),
                    cPos + (camRightH * ca + camFwdH * sa) * radius
                };
                for (int e = 0; e < 3; ++e)
                {
                    if (pts[e].y < hitY - 0.01)
                        continue;
                    vec4 clipD = uClipFromWorld * vec4(pts[e], 1.0);
                    if (clipD.w > 0.0)
                    {
                        vec2 dp = (clipD.xy / clipD.w * 0.5 + 0.5) * uViewport.zw + uViewport.xy;
                        float distPx = length(p - dp);
                        if (distPx <= 2.5)
                            color = vec3(0.4, 0.9, 1.0);
                        else if (distPx <= 3.8)
                            color = vec3(0.05);
                    }
                }
            }
            vec4 clipTop = uClipFromWorld * vec4(cPos + vec3(0.0, fh, 0.0), 1.0);
            if (clipTop.w > 0.0)
            {
                vec2 tp = (clipTop.xy / clipTop.w * 0.5 + 0.5) * uViewport.zw + uViewport.xy;
                float distTop = length(p - tp);
                if (distTop <= 5.0)
                    color = vec3(0.4, 0.9, 1.0);
                else if (distTop <= 6.5)
                    color = vec3(0.05);
            }
        }
    }

    if (uLampInfo.y > 0.5 && uAreaInfo.x > 0.5) // FEAT-AREA FEAT-AREA2: polygon selector preview
    {
        int nPts = clamp(int(uAreaInfo.x + 0.5), 0, 32);
        vec3 lineCol = areaUseColor(int(uAreaInfo.z + 0.5));
        if (!s.sky)
        {
            if (nPts >= 3)
            {
                bool inside = false;
                int j = nPts - 1;
                for (int i = 0; i < nPts; j = i++)
                {
                    vec2 pi = uAreaPts[i].xz;
                    vec2 pj = uAreaPts[j].xz;
                    if (((pi.y > s.world.z) != (pj.y > s.world.z)) &&
                        (s.world.x < (pj.x - pi.x) * (s.world.z - pi.y) / (pj.y - pi.y) + pi.x))
                        inside = !inside;
                }
                if (inside)
                {
                    vec3 tintCol = lineCol;
                    if (uAreaLevel.x > 0.5)
                    {
                        vec3 nSurf = normalAt(s, p);
                        bool excluded = (abs(s.world.y - uAreaLevel.y) > uAreaLevel.w) || (abs(nSurf.y) < uAreaLevel.z);
                        if (excluded)
                            tintCol = vec3(1.0, 0.15, 0.15);
                    }
                    color = mix(color, tintCol, 0.20);
                }
            }
            float lw = max(2.0, s.dist * 0.0025);
            for (int i = 0; i + 1 < nPts; ++i)
            {
                vec2 a = uAreaPts[i].xz;
                vec2 b = uAreaPts[i + 1].xz;
                vec2 ab = b - a;
                float ab2 = dot(ab, ab);
                float t = (ab2 > 1e-6) ? clamp(dot(s.world.xz - a, ab) / ab2, 0.0, 1.0) : 0.0;
                float d = length(s.world.xz - (a + ab * t));
                if (d < lw)
                    color = mix(color, lineCol, 0.85);
            }
            if (uAreaInfo.y > 0.5 && nPts >= 3)
            {
                vec2 a = uAreaPts[nPts - 1].xz;
                vec2 b = uAreaPts[0].xz;
                vec2 ab = b - a;
                float segLen = length(ab);
                float t = (segLen > 1e-4) ? clamp(dot(s.world.xz - a, ab) / (segLen * segLen), 0.0, 1.0) : 0.0;
                float d = length(s.world.xz - (a + ab * t));
                if (d < lw && fract((t * segLen) / (lw * 6.0)) < 0.5)
                    color = mix(color, lineCol, 0.75);
            }
        }
        for (int i = 0; i < nPts; ++i)
        {
            vec4 clipP = uClipFromWorld * vec4(uAreaPts[i].xyz, 1.0);
            if (clipP.w > 0.0)
            {
                vec2 dp = (clipP.xy / clipP.w * 0.5 + 0.5) * uViewport.zw + uViewport.xy;
                float distPx = length(p - dp);
                if (distPx <= 4.0)
                    color = lineCol;
                else if (distPx <= 5.5)
                    color = vec3(0.05);
            }
        }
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
    if (uLampInfo.y > 0.5 && uLampPreview.w > 0.5) // FEAT-PICK: preview ring at place point
    {
        vec4 clipP = uClipFromWorld * vec4(uLampPreview.xyz, 1.0);
        if (clipP.w > 0.0)
        {
            vec2 pp = (clipP.xy / clipP.w * 0.5 + 0.5) * uViewport.zw + uViewport.xy;
            float dRing = abs(length(p - pp) - 7.0);
            if (dRing <= 1.5)
            {
                if (uLampPreview.w > 4.5)
                    color = vec3(0.55, 0.55, 0.55); // FEAT-GRASS3: blocked steep/height
                else if (uLampPreview.w > 3.5)
                    color = vec3(0.25, 0.95, 0.35); // FIX-PREVIEW: grass brush
                else if (uLampPreview.w > 2.5)
                    color = vec3(1.0, 0.2, 0.2); // FEAT-MIST: erasing
                else if (uLampPreview.w > 1.5)
                    color = vec3(0.4, 0.9, 1.0); // FEAT-MIST: brush paint
                else
                    color = vec3(1.0, 0.9, 0.4); // FEAT-PICK: lamp
            }
        }
    }
    if (uLampInfo.y > 0.5 && beamCount > 0) // FEAT-BEAM: start & end markers
    {
        int selBeam = int(uBeamInfo.y + (uBeamInfo.y >= 0.0 ? 0.5 : -0.5));
        int draftSlot = int(uBeamInfo.z + (uBeamInfo.z >= 0.0 ? 0.5 : -0.5)); // FEAT-BEAMDRAFT
        for (int i = 0; i < beamCount; ++i)
        {
            if (i == draftSlot) continue; // FEAT-BEAMDRAFT
            bool isSel = (i == selBeam);
            vec3 rimCol = isSel ? vec3(1.0) : vec3(0.05);
            vec3 pts[2] = {uBeamPosLen[i].xyz, uBeamPosLen[i].xyz + uBeamDirWidth[i].xyz * uBeamPosLen[i].w};
            float radii[2] = {isSel ? 4.5 : 3.5, isSel ? 2.8 : 2.0};
            for (int k = (uBeamExtra[i].y > 0.5) ? 1 : 0; k < 2; ++k)
            {
                vec4 clipB = uClipFromWorld * vec4(pts[k], 1.0);
                if (clipB.w > 0.0)
                {
                    vec2 bp = (clipB.xy / clipB.w * 0.5 + 0.5) * uViewport.zw + uViewport.xy;
                    float distPx = length(p - bp);
                    if (distPx <= radii[k])
                        color = uBeamColor[i].rgb;
                    else if (distPx <= radii[k] + 1.5)
                        color = rimCol;
                }
            }
        }
    }
    if (uLampInfo.y > 0.5 && uBeamDraftSrc.w > 0.5) // FEAT-BEAMDRAFT FEAT-BEAMSUN: draft beam outline, rings & handles
    {
        bool isSunDraft = (uBeamDraftSrc.w > 1.5);
        vec3 src = uBeamDraftSrc.xyz;
        vec3 dst = uBeamDraftDst.xyz;
        vec3 dVec = dst - src;
        float distST = length(dVec);
        vec3 dir = (distST > 1e-4) ? (dVec / distST) : vec3(0.0, 0.0, 1.0);
        float bLen = max(uBeamDraftParam.x, 1.0);
        float bWidth = max(uBeamDraftParam.y, 1.0);
        float bSpread = max(uBeamDraftParam.z, 0.0);
        float visLen = isSunDraft ? min(bLen, 1200.0) : bLen; // FIX-BEAMFLARE
        vec3 visSrc = isSunDraft ? (dst - dir * visLen) : src;
        vec3 beamEnd = isSunDraft ? dst : (src + dir * bLen);

        vec3 upRef = (abs(dir.y) < 0.99) ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
        vec3 bRight = normalize(cross(upRef, dir));
        vec3 bUp = cross(dir, bRight);

        // Helper macro-like loop via inline clip/draw for segment (A, B)
        #define DRAW_DRAFT_SEG(SEG_A, SEG_B, SEG_COL, SEG_THICK) \
        { \
            vec3 _a = (SEG_A); \
            vec3 _b = (SEG_B); \
            vec4 _ca = uClipFromWorld * vec4(_a, 1.0); \
            vec4 _cb = uClipFromWorld * vec4(_b, 1.0); \
            if (_ca.w > 0.01 || _cb.w > 0.01) { \
                if (_ca.w <= 0.01) { \
                    float _k = (0.01 - _ca.w) / (_cb.w - _ca.w); \
                    _a = mix(_a, _b, _k); \
                    _ca = mix(_ca, _cb, _k); \
                } else if (_cb.w <= 0.01) { \
                    float _k = (0.01 - _cb.w) / (_ca.w - _cb.w); \
                    _b = mix(_b, _a, _k); \
                    _cb = mix(_cb, _ca, _k); \
                } \
                vec2 _sa = (_ca.xy / _ca.w * 0.5 + 0.5) * uViewport.zw + uViewport.xy; \
                vec2 _sb = (_cb.xy / _cb.w * 0.5 + 0.5) * uViewport.zw + uViewport.xy; \
                vec2 _ab = _sb - _sa; \
                float _ab2 = dot(_ab, _ab); \
                float _t2 = (_ab2 > 1e-4) ? clamp(dot(p - _sa, _ab) / _ab2, 0.0, 1.0) : 0.0; \
                float _dpx = length(p - (_sa + _ab * _t2)); \
                if (_dpx <= (SEG_THICK)) { \
                    float _wa = 1.0 / _ca.w; \
                    float _wb = 1.0 / _cb.w; \
                    float _t3 = (_t2 * _wb) / mix(_wa, _wb, _t2); \
                    vec3 _wp = mix(_a, _b, _t3); \
                    float _segDist = dot(uCamRowW, vec4(_wp, 1.0)); \
                    bool _behind = !s.sky && (_segDist > s.dist + 2.0); \
                    float _alpha = _behind ? 0.25 : 0.88; \
                    float _aa = 1.0 - smoothstep((SEG_THICK) - 0.8, (SEG_THICK), _dpx); \
                    color = mix(color, (SEG_COL), _alpha * _aa); \
                } \
            } \
        }

        // Centre line Source -> Target (or 1200 units above Target for sun draft)
        DRAW_DRAFT_SEG(visSrc, dst, vec3(1.0, 0.95, 0.55), 1.6);

        // 4 edge lines using beam lighting radius formula (12 curved segments for sun draft) // FIX-BEAMFLARE
        vec3 edgeCol = vec3(0.45, 0.88, 1.0);
        if (isSunDraft)
        {
            const int kSegs = 12;
            for (int sk = 0; sk < kSegs; ++sk)
            {
                float d0 = visLen * (1.0 - float(sk) / float(kSegs));
                float d1 = visLen * (1.0 - float(sk + 1) / float(kSegs));
                vec3 pA = dst - dir * d0;
                vec3 pB = dst - dir * d1;
                float rA = bWidth * (1.0 + bSpread * exp(-d0 / 900.0));
                float rB = bWidth * (1.0 + bSpread * exp(-d1 / 900.0));
                DRAW_DRAFT_SEG(pA + bRight * rA, pB + bRight * rB, edgeCol, 1.3);
                DRAW_DRAFT_SEG(pA - bRight * rA, pB - bRight * rB, edgeCol, 1.3);
                DRAW_DRAFT_SEG(pA + bUp * rA, pB + bUp * rB, edgeCol, 1.3);
                DRAW_DRAFT_SEG(pA - bUp * rA, pB - bUp * rB, edgeCol, 1.3);
            }
        }
        else
        {
            float r0 = bWidth;
            float r1 = bWidth * (1.0 + bSpread);
            DRAW_DRAFT_SEG(visSrc + bRight * r0, beamEnd + bRight * r1, edgeCol, 1.3);
            DRAW_DRAFT_SEG(visSrc - bRight * r0, beamEnd - bRight * r1, edgeCol, 1.3);
            DRAW_DRAFT_SEG(visSrc + bUp * r0, beamEnd + bUp * r1, edgeCol, 1.3);
            DRAW_DRAFT_SEG(visSrc - bUp * r0, beamEnd - bUp * r1, edgeCol, 1.3);
        }

        // Rings at start (0.0), middle (0.5), end (1.0)
        float ringT[3] = float[3](0.0, 0.5, 1.0);
        for (int ri = 0; ri < 3; ++ri)
        {
            float sn = ringT[ri];
            vec3 rc = visSrc + dir * (visLen * sn);
            float rr = isSunDraft
                ? (bWidth * (1.0 + bSpread * exp(-visLen * (1.0 - sn) / 900.0)))
                : (bWidth * (1.0 + bSpread * sn));
            for (int si = 0; si < 16; ++si)
            {
                float a0 = float(si) * (6.28318530718 / 16.0);
                float a1 = float(si + 1) * (6.28318530718 / 16.0);
                vec3 p0 = rc + (bRight * cos(a0) + bUp * sin(a0)) * rr;
                vec3 p1 = rc + (bRight * cos(a1) + bUp * sin(a1)) * rr;
                DRAW_DRAFT_SEG(p0, p1, edgeCol, 1.2);
            }
        }
        #undef DRAW_DRAFT_SEG

        // Bright ring on the surface at Target
        vec4 clipTgt = uClipFromWorld * vec4(dst, 1.0);
        if (clipTgt.w > 0.0)
        {
            vec2 tp = (clipTgt.xy / clipTgt.w * 0.5 + 0.5) * uViewport.zw + uViewport.xy;
            float dRing = abs(length(p - tp) - 12.0);
            if (dRing <= 1.8)
                color = mix(color, vec3(1.0, 0.95, 0.45), 0.95);
        }

        // Source (0) and Target (1) handles (hide Source in sun mode)
        int selHandle = int(uBeamDraftDst.w + 0.5);
        vec3 hPts[2] = {src, dst};
        vec3 hCols[2] = {vec3(1.0, 0.72, 0.25), vec3(0.30, 0.95, 1.0)};
        for (int hi = isSunDraft ? 1 : 0; hi < 2; ++hi)
        {
            vec4 clipH = uClipFromWorld * vec4(hPts[hi], 1.0);
            if (clipH.w > 0.0)
            {
                vec2 hp = (clipH.xy / clipH.w * 0.5 + 0.5) * uViewport.zw + uViewport.xy;
                float distPx = length(p - hp);
                bool isSel = (hi == selHandle);
                float coreR = isSel ? 7.0 : 5.0;
                float rimR = coreR + 2.0;
                if (distPx <= coreR)
                    color = hCols[hi];
                else if (distPx <= rimR)
                    color = isSel ? vec3(1.0) : vec3(0.05);
            }
        }
    }

    if (uSkySunExtra.y > 0.5 && uSunDir.w > 0.5) // FEAT-OURSUN: editor marker
    {
        vec4 clipS = uClipFromWorld * vec4(uSunDir.xyz, 0.0);
        vec2 ndc = (abs(clipS.w) > 1e-5) ? (clipS.xy / abs(clipS.w)) : vec2(0.0, 1.0);
        if (clipS.w <= 0.0)
            ndc = -ndc;
        if (clipS.w > 1e-5 && abs(ndc.x) <= 1.0 && abs(ndc.y) <= 1.0)
        {
            vec2 sp = (ndc * 0.5 + 0.5) * uViewport.zw + uViewport.xy;
            float d = length(p - sp);
            if (d <= 2.5)
                color = vec3(1.0, 0.9, 0.15);
            else if (d <= 4.0)
                color = vec3(0.05);
            else if (abs(d - 7.0) <= 1.2)
                color = vec3(1.0, 0.9, 0.15);
            else if (abs(d - 7.0) <= 2.4)
                color = vec3(0.05);
        }
        else
        {
            float mAbs = max(abs(ndc.x), abs(ndc.y));
            vec2 dir2 = (mAbs > 1e-5) ? (ndc / length(ndc)) : vec2(0.0, -1.0);
            vec2 edgeNdc = (mAbs > 1e-5) ? (ndc / mAbs * 0.94) : vec2(0.0, -0.94);
            vec2 sp = (edgeNdc * 0.5 + 0.5) * uViewport.zw + uViewport.xy;
            vec2 perp = vec2(-dir2.y, dir2.x);
            vec2 rel = p - sp;
            float along = dot(rel, dir2);
            float across = abs(dot(rel, perp));
            float halfW = (1.0 - (along + 6.0) / 16.0) * 6.0;
            if (along >= -6.0 && along <= 10.0)
            {
                if (across <= max(halfW, 0.0))
                    color = vec3(1.0, 0.9, 0.15);
                else if (across <= max(halfW + 1.5, 0.0))
                    color = vec3(0.05);
            }
        }
    }

    oColor = vec4(clamp(color, 0.0, 1.0), source.a);
}
