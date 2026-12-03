#version 450
// FEAT-T6 FEAT-T19: 1024x1024 height+velocity wave simulation + persistent foam + reflecting shore boundary (256-unit window).

layout(set = 0, binding = 0) uniform sampler2D uPrevRipple;
layout(set = 0, binding = 1) uniform sampler2D uShoreDist;

layout(push_constant) uniform Push {
    vec4 uOriginShift;  // xy = world minXZ of 256-unit window, zw = shift in texels
    vec4 uPrevCharPos;  // xyz = prev char pos, w = hasPrev (0/1)
    vec4 uCharPos;      // xyz = cur char pos, w = active (0/1)
    vec4 uCharVel;      // xz = char velocity, y = landing/jump impulse, w = speed
    vec4 uParams;       // x = react (0..1), y = reactsize, z = reactfoam, w = fixedDt
    vec4 uParams2;      // x = reactwave, y = reactdamp, z = wetnessDepth, w = subStep (0/1)
    vec4 uRain;         // x = rainAmt (0..1), y = timeSec, z = 0, w = 0
    vec4 uSeabedBounds; // xy = minXZ, zw = spanXZ
} pc;

layout(location = 0) out vec4 oRipple;

bool isWaterAt(vec2 worldXZ)
{
    vec2 uv = (worldXZ - pc.uSeabedBounds.xy) / max(pc.uSeabedBounds.zw, vec2(1.0));
    if (!(all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0)))))
        return true;
    return texture(uShoreDist, uv).r > 0.5;
}

float distToSeg2D(vec2 p, vec2 a, vec2 b)
{
    vec2 ba = b - a;
    float denom = dot(ba, ba);
    float t = (denom > 1e-5) ? clamp(dot(p - a, ba) / denom, 0.0, 1.0) : 0.0;
    return length(p - (a + ba * t));
}

void main()
{
    const float kRes = 1024.0;
    const float kWin = 256.0;
    const float kCell = kWin / kRes; // 0.25 world units per texel
    vec2 worldXZ = pc.uOriginShift.xy + (gl_FragCoord.xy / kRes) * kWin;

    if (!isWaterAt(worldXZ))
    {
        oRipple = vec4(0.0);
        return;
    }

    vec2 prevUv = (gl_FragCoord.xy + pc.uOriginShift.zw) / kRes;
    float h = 0.0;
    float v = 0.0;
    float foam = 0.0;
    if (all(greaterThanEqual(prevUv, vec2(0.0))) && all(lessThanEqual(prevUv, vec2(1.0))))
    {
        vec4 c = texture(uPrevRipple, prevUv);
        h = c.r;
        v = c.g;
        foam = c.b;
        const float t = 1.0 / kRes;

        float hL = isWaterAt(worldXZ + vec2(-kCell, 0.0)) ? texture(uPrevRipple, clamp(prevUv + vec2(-t, 0.0), vec2(0.0), vec2(1.0))).r : h;
        float hR = isWaterAt(worldXZ + vec2( kCell, 0.0)) ? texture(uPrevRipple, clamp(prevUv + vec2( t, 0.0), vec2(0.0), vec2(1.0))).r : h;
        float hD = isWaterAt(worldXZ + vec2(0.0, -kCell)) ? texture(uPrevRipple, clamp(prevUv + vec2(0.0, -t), vec2(0.0), vec2(1.0))).r : h;
        float hU = isWaterAt(worldXZ + vec2(0.0,  kCell)) ? texture(uPrevRipple, clamp(prevUv + vec2(0.0,  t), vec2(0.0), vec2(1.0))).r : h;

        float lap = (hL + hR + hD + hU) - 4.0 * h;
        float c2 = 180.0 * max(pc.uParams2.x, 0.1) * max(pc.uParams2.x, 0.1);
        float dt = pc.uParams.w;
        v = (v + c2 * lap * dt) * clamp(pc.uParams2.y, 0.85, 0.999);
        h = clamp(h + v * dt, -0.45, 0.45);

        float slope = length(vec2(hR - hL, hU - hD)) * 0.5;
        foam *= exp(-dt * 0.28); // slow persistent fade (~3.5 s)
        foam = min(foam + smoothstep(0.14, 0.40, slope) * 0.04 * pc.uParams.z * pc.uParams.x, 1.0);
    }

    // Absorbing sponge at window edges
    vec2 edge = min(gl_FragCoord.xy, vec2(kRes) - gl_FragCoord.xy);
    float edgeFade = smoothstep(0.0, 32.0, min(edge.x, edge.y));
    h *= edgeFade;
    v *= edgeFade;
    foam *= edgeFade;

    // Sources injected once per frame (sub-step 0), never when standing still
    if (pc.uParams2.w < 0.5 && pc.uCharPos.w > 0.5 && pc.uParams.x > 0.001)
    {
        float rFeet = max(1.6, 3.0 * pc.uParams.y);
        float speedNorm = clamp(pc.uCharVel.w / 140.0, 0.0, 1.8);
        float wetScale = clamp(pc.uParams2.z, 0.2, 1.5);
        float dSeg = (pc.uPrevCharPos.w > 0.5)
                         ? distToSeg2D(worldXZ, pc.uPrevCharPos.xz, pc.uCharPos.xz)
                         : length(worldXZ - pc.uCharPos.xz);

        // Swept foot/body displacement only when moving
        if (speedNorm > 0.05)
        {
            float footMask = exp(-(dSeg * dSeg) / (rFeet * rFeet));
            float pushImpulse = footMask * speedNorm * 0.55 * wetScale * pc.uParams.x;
            v -= pushImpulse * 3.8;
            h -= pushImpulse * 0.08;
        }

        // Jump / land impact: big radial impulse + splash crown ring
        float dCur = length(worldXZ - pc.uCharPos.xz);
        if (pc.uCharVel.y > 0.001)
        {
            float imp = pc.uCharVel.y * pc.uParams.x;
            float centerImp = exp(-(dCur * dCur) / (rFeet * rFeet * 1.1));
            float rCrown = rFeet * 2.2;
            float crownRing = exp(-pow((dCur - rCrown) / max(rFeet * 0.45, 1.2), 2.0));
            v += (-centerImp * 8.5 + crownRing * 6.5) * imp;
            foam = min(foam + crownRing * 0.55 * imp * pc.uParams.z, 1.0);
        }

        // Swimming / moving Kelvin-like diverging V-wake behind character
        if (speedNorm > 0.14)
        {
            vec2 fwd = normalize(pc.uCharVel.xz);
            vec2 rel = worldXZ - pc.uCharPos.xz;
            float back = dot(rel, -fwd);
            if (back > 0.0 && back < rFeet * 14.0)
            {
                vec2 sideVec = vec2(-fwd.y, fwd.x);
                float side = abs(dot(rel, sideVec));
                float wakeArm = back * 0.355 + rFeet * 0.45;
                float dWake = abs(side - wakeArm);
                float wakeMask = exp(-(dWake * dWake) / (rFeet * rFeet * 0.42)) * (1.0 - smoothstep(rFeet * 4.0, rFeet * 14.0, back));
                v += wakeMask * speedNorm * 2.4 * pc.uParams.x;
                foam = min(foam + wakeMask * speedNorm * 0.08 * pc.uParams.z * pc.uParams.x, 1.0);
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

    oRipple = vec4(h, v, foam, 1.0);
}
