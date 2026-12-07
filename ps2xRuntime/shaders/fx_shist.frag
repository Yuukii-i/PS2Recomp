#version 450

// FIX-SCN22: temporal accumulation pass for the scenery sun shadow term (outputs RG16F: shadow, viewDist).
// Built twice: plain, and with ENH_MSAA for a multisampled depth image (sample 0).
#ifdef ENH_MSAA
layout(set = 0, binding = 0) uniform sampler2DMS uDepth;
#else
layout(set = 0, binding = 0) uniform sampler2D uDepth;
#endif
layout(set = 0, binding = 1) uniform sampler2D uPrevHist;
layout(set = 0, binding = 2) uniform sampler2DShadow uSunMap;
layout(set = 0, binding = 3) uniform sampler2DShadow uFarMap;
layout(set = 0, binding = 5) uniform sampler2D uGrassMask; // FEAT-GRASSMASK

layout(std140, set = 0, binding = 4) uniform ShistSettings {
    mat4 uWorldFromNdc;
    mat4 uPrevClipFromWorld;
    vec4 uCamRowW;
    vec4 uCamPos;
    vec4 uViewport; // x, y, width, height
    vec4 uTarget;   // width, height, 1/width, 1/height
    vec4 uSunDir;   // xyz towards sun, w=1 if usable
    vec4 uShadow;   // x=strength, y=length, z=softness
    mat4 uSunFromWorld;
    vec4 uScenery;  // x=avail, y=texelUv, z=halfExtent, w=depthSpan
    mat4 uFarFromWorld;
    vec4 uFarScenery; // x=avail, y=texelUv, z=halfExtent, w=depthSpan
    vec4 uExtra;    // x=shadowBias, y=histValid (0/1), z=blendAlpha, w=frameIdx (0..7)
};

layout(location = 0) out vec2 oHist;

const float kSkyDepth = 0.9999999;
const float kSkyDistance = 50000.0;

struct Surface {
    vec3 world;
    float dist;
    bool sky;
};

vec2 gRectMin;
vec2 gRectMax;

bool inRect(vec2 p)
{
    return all(greaterThanEqual(p, gRectMin)) && all(lessThan(p, gRectMax));
}

Surface surfaceAt(vec2 p)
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
    vec3 n = cross(edgeDelta(s, p, vec2(2.0, 0.0)), edgeDelta(s, p, vec2(0.0, 2.0)));
    float len = length(n);
    if (!(len > 1e-12))
        return normalize(toCam);
    n /= len;
    return dot(n, toCam) < 0.0 ? -n : n;
}

vec2 tapJitter(int idx)
{
    const vec2 kJ[8] = vec2[8](
        vec2(-0.375, -0.125), vec2( 0.125, -0.375),
        vec2( 0.375,  0.125), vec2(-0.125,  0.375),
        vec2(-0.250,  0.250), vec2( 0.250, -0.250),
        vec2( 0.000, -0.450), vec2( 0.000,  0.450)
    );
    return kJ[idx & 7];
}

float sampleSunMap(sampler2DShadow texMap, mat4 mat, vec4 info, Surface s, vec3 n, float ndl, float facing, bool isFar, vec2 uvJitter)
{
    float worldTexel = 2.0 * info.z * info.y;
    vec3 p;
    float biasWorld;
    float pullWorld;
    if (isFar)
    {
        p = s.world + uSunDir.xyz * (1.75 * worldTexel) + n * (max(worldTexel, 0.25) * 0.35);
        biasWorld = max(0.6, 0.5 * worldTexel) * max(uExtra.x, 0.0);
        pullWorld = max(6.0, 4.5 * worldTexel);
    }
    else
    {
        p = s.world + n * (max(worldTexel, 0.25) * (1.5 + 3.0 * (1.0 - ndl)));
        float tanSlope = clamp(sqrt(max(1.0 - ndl * ndl, 0.0)) / max(ndl, 1e-4), 1.0, 6.0);
        float minBias = 0.6 * (1.0 + 2.0 * (1.0 - ndl));
        biasWorld = max(minBias, worldTexel * tanSlope * 0.5) * max(uExtra.x, 0.0);
        pullWorld = max(6.0, 3.0 * worldTexel / max(ndl, 0.15));
    }
    vec4 sc = mat * vec4(p, 1.0);
    vec2 uv = sc.xy * 0.5 + 0.5 + uvJitter * info.y;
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

float sceneryShadow(Surface s, vec3 n, vec2 uvJitter)
{
    if ((uScenery.x < 0.5 && uFarScenery.x < 0.5) || uSunDir.w < 0.5)
        return 1.0;
    float ndl = clamp(dot(n, uSunDir.xyz), 0.0, 1.0);
    float facing = smoothstep(0.10, 0.45, ndl);

    if (uScenery.x > 0.5)
    {
        vec2 uvNear = (uSunFromWorld * vec4(s.world, 1.0)).xy * 0.5 + 0.5;
        float edge = max(abs(uvNear.x - 0.5), abs(uvNear.y - 0.5)) * 2.0;
        if (edge < 1.0)
        {
            float visNear = sampleSunMap(uSunMap, uSunFromWorld, uScenery, s, n, ndl, facing, false, uvJitter);
            if (edge <= 0.8 || uFarScenery.x < 0.5)
                return visNear;
            float visFar = sampleSunMap(uFarMap, uFarFromWorld, uFarScenery, s, n, ndl, facing, true, uvJitter);
            return mix(visNear, visFar, smoothstep(0.8, 1.0, edge));
        }
    }
    if (uFarScenery.x > 0.5)
        return sampleSunMap(uFarMap, uFarFromWorld, uFarScenery, s, n, ndl, facing, true, uvJitter);
    return 1.0;
}

void main()
{
    gRectMin = max(uViewport.xy, vec2(0.0));
    gRectMax = min(uViewport.xy + uViewport.zw, uTarget.xy);
    vec2 p = gl_FragCoord.xy;
    if (!inRect(p))
    {
        oHist = vec2(1.0, -1.0);
        return;
    }

    Surface s = surfaceAt(p);
    if (s.sky)
    {
        oHist = vec2(1.0, -1.0);
        return;
    }

    vec3 n = normalAt(s, p);
    vec4 gm = texelFetch(uGrassMask, ivec2(p), 0); // FEAT-GRASSMASK
    if (gm.a > 0.0)
    {
        vec3 groundN = normalize(gm.rgb * 2.0 - 1.0);
        n = normalize(mix(n, groundN, gm.a));
    }
    vec2 jitter = tapJitter(int(uExtra.w));
    float cur = sceneryShadow(s, n, jitter);

    float outVal = cur;
    if (uExtra.y > 0.5)
    {
        vec4 prevClip = uPrevClipFromWorld * vec4(s.world, 1.0);
        if (prevClip.w > 1e-6)
        {
            vec2 prevNdc = prevClip.xy / prevClip.w;
            vec2 prevPx = (prevNdc * 0.5 + 0.5) * uViewport.zw + uViewport.xy;
            if (inRect(prevPx))
            {
                vec2 pf = prevPx - vec2(0.5);
                ivec2 base = ivec2(floor(pf));
                vec2 f = fract(pf);
                ivec2 mn = ivec2(gRectMin);
                ivec2 mx = max(mn, ivec2(gRectMax) - ivec2(1));
                float wSum = 0.0;
                float hSum = 0.0;
                for (int dy = 0; dy < 2; ++dy)
                {
                    float wy = (dy == 0) ? (1.0 - f.y) : f.y;
                    for (int dx = 0; dx < 2; ++dx)
                    {
                        float wx = (dx == 0) ? (1.0 - f.x) : f.x;
                        ivec2 tc = clamp(base + ivec2(dx, dy), mn, mx);
                        vec2 h = texelFetch(uPrevHist, tc, 0).rg;
                        if (h.g > 0.0 && abs(h.g - s.dist) <= 0.05 * max(s.dist, 1.0))
                        {
                            float w = wx * wy;
                            wSum += w;
                            hSum += w * h.r;
                        }
                    }
                }
                if (wSum > 0.001)
                    outVal = mix(hSum / wSum, cur, uExtra.z);
            }
        }
    }

    oHist = vec2(outVal, s.dist);
}
