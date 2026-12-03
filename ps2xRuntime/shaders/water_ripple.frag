#version 450
// FEAT-T6 FEAT-T19 FEAT-T66: 1024x1024 height+velocity wave simulation + persistent foam + shore stopping (256-unit window).

layout(set = 0, binding = 0) uniform sampler2D uPrevRipple;
layout(set = 0, binding = 1) uniform sampler2D uShoreDist;

struct RippleActor {
    vec4 posRad; // xyz = world pos, w = radius
    vec4 velImm; // xz = smoothed vel, y = vertical speed, w = immersion (0..1)
    vec4 state;  // x = horiz speed, y = splashBurst, z = idlePulse, w = idleSeed
};

layout(std140, set = 0, binding = 2) uniform RippleActors {
    vec4 uActorCount; // x = count (0..16)
    RippleActor uActors[16];
} uActorsBuf;

layout(push_constant) uniform Push {
    vec4 uOriginShift;  // xy = world minXZ of 256-unit window, zw = shift in texels
    vec4 uPrevCharPos;  // unused (kept for 128B layout)
    vec4 uCharPos;      // unused (kept for 128B layout)
    vec4 uCharVel;      // unused (kept for 128B layout)
    vec4 uParams;       // x = react (0..1), y = reactsize, z = reactfoam, w = fixedDt
    vec4 uParams2;      // x = reactwave, y = reactdamp, z = wetnessDepth, w = subStep (0/1)
    vec4 uRain;         // x = rainAmt (0..1), y = timeSec, z = 0, w = 0
    vec4 uSeabedBounds; // xy = minXZ, zw = spanXZ
} pc;

layout(location = 0) out vec4 oRipple;

float shoreDistAt(vec2 worldXZ) // FEAT-T66
{
    vec2 uv = (worldXZ - pc.uSeabedBounds.xy) / max(pc.uSeabedBounds.zw, vec2(1.0));
    if (!(all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0)))))
        return 1000.0;
    return texture(uShoreDist, uv).r;
}

bool isWaterAt(vec2 worldXZ)
{
    return shoreDistAt(worldXZ) > 0.5;
}

float hash21(vec2 p) // FEAT-T66
{
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

float vnoise2(vec2 p) // FEAT-T66
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0));
    float d = hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

void main()
{
    const float kRes = 1024.0;
    const float kWin = 256.0;
    const float kCell = kWin / kRes; // 0.25 world units per texel
    vec2 worldXZ = pc.uOriginShift.xy + (gl_FragCoord.xy / kRes) * kWin;

    float shoreVal = shoreDistAt(worldXZ);
    if (shoreVal <= 0.5)
    {
        oRipple = vec4(0.0);
        return;
    }

    vec2 prevUv = (gl_FragCoord.xy + pc.uOriginShift.zw) / kRes;
    float h = 0.0;
    float v = 0.0;
    float foam = 0.0;
    float dt = pc.uParams.w;
    if (all(greaterThanEqual(prevUv, vec2(0.0))) && all(lessThanEqual(prevUv, vec2(1.0))))
    {
        vec4 c = texture(uPrevRipple, prevUv);
        h = c.r;
        v = c.g;
        foam = c.b;
        const float t = 1.0 / kRes;

        // FEAT-T66: absorbing boundary at shore so waves stop cleanly at coastline
        float hL = isWaterAt(worldXZ + vec2(-kCell, 0.0)) ? texture(uPrevRipple, clamp(prevUv + vec2(-t, 0.0), vec2(0.0), vec2(1.0))).r : 0.0;
        float hR = isWaterAt(worldXZ + vec2( kCell, 0.0)) ? texture(uPrevRipple, clamp(prevUv + vec2( t, 0.0), vec2(0.0), vec2(1.0))).r : 0.0;
        float hD = isWaterAt(worldXZ + vec2(0.0, -kCell)) ? texture(uPrevRipple, clamp(prevUv + vec2(0.0, -t), vec2(0.0), vec2(1.0))).r : 0.0;
        float hU = isWaterAt(worldXZ + vec2(0.0,  kCell)) ? texture(uPrevRipple, clamp(prevUv + vec2(0.0,  t), vec2(0.0), vec2(1.0))).r : 0.0;

        float lap = (hL + hR + hD + hU) - 4.0 * h;
        float c2 = 180.0 * max(pc.uParams2.x, 0.1) * max(pc.uParams2.x, 0.1);
        float shoreDamp = smoothstep(0.5, 4.0, shoreVal);
        // FEAT-T67: weak restoring term + extra damping on strongly negative h to prevent pit accumulation
        float restore = (h < 0.0) ? (-10.0 * h) : (-3.0 * h);
        float negDamp = (h < -0.15) ? mix(1.0, 0.94, smoothstep(-0.15, -0.75, h)) : 1.0;
        v = (v + (c2 * lap + restore) * dt) * clamp(pc.uParams2.y, 0.85, 0.999) * mix(0.70, 1.0, shoreDamp);
        h = clamp((h + v * dt) * 0.994 * negDamp * mix(0.75, 1.0, shoreDamp), -0.85, 1.25);

        foam *= exp(-dt * 1.15); // FEAT-T66: fade within ~3 s
    }

    // Absorbing sponge at window edges
    vec2 edge = min(gl_FragCoord.xy, vec2(kRes) - gl_FragCoord.xy);
    float edgeFade = smoothstep(0.0, 32.0, min(edge.x, edge.y));
    h *= edgeFade;
    v *= edgeFade;
    foam *= edgeFade;

    // FEAT-T66: natural multi-actor sources injected once per frame (sub-step 0)
    if (pc.uParams2.w < 0.5 && pc.uParams.x > 0.001)
    {
        int nActors = clamp(int(uActorsBuf.uActorCount.x + 0.5), 0, 16);
        for (int i = 0; i < nActors; ++i)
        {
            vec4 posRad = uActorsBuf.uActors[i].posRad;
            vec4 velImm = uActorsBuf.uActors[i].velImm;
            vec4 st = uActorsBuf.uActors[i].state;

            float immersion = clamp(velImm.w, 0.0, 1.5);
            float splashBurst = max(st.y, 0.0);
            if (immersion <= 0.001 && splashBurst <= 0.001)
                continue;

            vec2 rel = worldXZ - posRad.xz;
            float rBody = clamp(posRad.w * pc.uParams.y, 1.8, 14.0);
            if (dot(rel, rel) > (rBody * 3.8) * (rBody * 3.8))
                continue;

            float speed = max(st.x, 0.0);
            float idlePulse = max(st.z, 0.0);
            float idleSeed = st.w;

            // Moving body: irregular push in front, hollow behind; sim creates the wake
            if (speed > 12.0 && immersion > 0.001)
            {
                float speedNorm = clamp((speed - 12.0) / 130.0, 0.0, 1.6);
                vec2 fwd = normalize(velImm.xz);
                vec2 side = vec2(-fwd.y, fwd.x);
                float along = dot(rel, fwd);
                float across = dot(rel, side);

                float nMove = vnoise2(worldXZ * 0.42 + vec2(pc.uRain.y * 2.1, float(i) * 13.7));
                float nTrail = vnoise2(worldXZ * 0.58 - fwd * (pc.uRain.y * 3.4) + vec2(float(i) * 7.3, 19.1));

                // FEAT-T67: zero-mean moving wake, 1:2 rear hollow vs front push, noise-broken, read mainly via normals
                float frontD2 = pow((along - rBody * 0.38) / (rBody * 0.55), 2.0) + pow(across / (rBody * 0.65), 2.0);
                float backD2 = pow((along + rBody * 0.55) / (rBody * 0.95), 2.0) + pow(across / (rBody * 0.75), 2.0);
                float frontMask = exp(-frontD2) * (0.45 + 1.05 * nMove);
                float backMask = exp(-backD2) * (0.45 + 1.05 * nTrail);

                float drive = speedNorm * immersion * pc.uParams.x;
                v += (frontMask * 5.2 - backMask * 2.6) * drive;
                h += (frontMask * 0.035 - backMask * 0.0175) * drive;

                float fastNorm = clamp((speed - 55.0) / 105.0, 0.0, 1.2);
                if (fastNorm > 0.01)
                {
                    float nFoam = vnoise2(worldXZ * 0.65 + vec2(pc.uRain.y * 1.4, float(i) * 31.3));
                    float wakePatch = (frontMask * 0.6 + backMask * 0.8) * smoothstep(0.42, 0.78, nFoam);
                    foam = min(foam + wakePatch * fastNorm * immersion * 0.24 * pc.uParams.z * pc.uParams.x, 1.0);
                }
            }
            else if (idlePulse > 0.001 && immersion > 0.001)
            {
                // Standing still: rare, weak, off-centre small disturbance with random size
                float ang = idleSeed * 6.2831853;
                vec2 off = vec2(cos(ang), sin(ang)) * rBody * (0.35 + 0.45 * fract(idleSeed * 13.7));
                float rSmall = max(0.8, rBody * (0.28 + 0.35 * fract(idleSeed * 29.3)));
                float dOff = length(rel - off);
                if (dOff < rSmall * 2.5)
                {
                    float nIdle = vnoise2(worldXZ * 0.8 + vec2(idleSeed * 37.0, float(i) * 9.1));
                    float idleMask = exp(-(dOff * dOff) / (rSmall * rSmall)) * (0.55 + 0.9 * nIdle);
                    v -= idleMask * 1.4 * idlePulse * immersion * pc.uParams.x;
                }
            }

            // FEAT-T67: broken irregular zero-mean splash (6 small offset droplet lobes, no single round dent)
            if (splashBurst > 0.001)
            {
                float nSp2 = vnoise2(worldXZ * 0.95 - vec2(pc.uRain.y * 2.9, float(i) * 23.1));
                float tSnap = floor(pc.uRain.y * 20.0) * 0.37;
                float sumProf = 0.0;
                float sumAbs = 0.0;
                for (int k = 0; k < 6; ++k)
                {
                    vec2 seed = vec2(float(i) * 19.3 + float(k) * 7.1, tSnap + float(k) * 3.7);
                    float ang = hash21(seed) * 6.2831853;
                    float offR = rBody * (0.15 + 0.85 * hash21(seed + vec2(1.7, 2.3)));
                    vec2 cOff = vec2(cos(ang), sin(ang)) * offR;
                    float rDrop = max(0.75, rBody * (0.25 + 0.38 * hash21(seed + vec2(3.1, 5.9))));
                    float wDrop = 0.65 + 0.70 * hash21(seed + vec2(5.3, 1.1));
                    vec2 dVec = rel - cOff;
                    float d2 = dot(dVec, dVec);
                    float r2 = rDrop * rDrop;
                    if (d2 < r2 * 9.0)
                    {
                        float gIn = exp(-d2 / r2);
                        float gOut = exp(-d2 / (2.7225 * r2));
                        float prof = (0.3673 * gOut - gIn) * wDrop; // zero 2D integral
                        sumProf += prof;
                        sumAbs += abs(prof);
                    }
                }
                float nBreak = 0.45 + 1.10 * nSp2;
                float imp = splashBurst * pc.uParams.x;
                v += sumProf * nBreak * 9.5 * imp;
                h += sumProf * nBreak * 0.16 * imp;

                float nSpFoam = vnoise2(worldXZ * 0.72 + vec2(float(i) * 5.7, pc.uRain.y * 1.9));
                float spFoamMask = clamp(sumAbs * nBreak, 0.0, 1.2);
                foam = min(foam + spFoamMask * smoothstep(0.36, 0.74, nSpFoam) * 0.55 * imp * pc.uParams.z, 1.0);
            }
        }
    }

    if (pc.uParams2.w < 0.5 && pc.uRain.x > 0.001) // FEAT-T12: raindrop ripple impulses
    {
        vec2 cell = floor(worldXZ * 0.25);
        float tTick = floor(pc.uRain.y * 14.0);
        float rh = fract(sin(dot(cell, vec2(127.1, 311.7)) + tTick * 19.3) * 43758.5453);
        if (rh > 1.0 - 0.018 * pc.uRain.x)
        {
            vec2 dropCenter = (cell + vec2(fract(rh * 13.7), fract(rh * 29.3))) * 4.0;
            float dd = length(worldXZ - dropCenter);
            if (dd < 2.0)
                v -= exp(-(dd * dd) * 0.9) * 3.5 * pc.uRain.x;
        }
    }

    h = clamp(h, -0.85, 1.25); // FEAT-T67
    oRipple = vec4(h, v, foam, 1.0);
}
