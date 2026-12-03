#version 450
// FEAT-T49 FEAT-T50: 1024x1024 R16F ping-pong foam density simulation (advect, spread, decay, motion-born sources)

layout(location = 0) out float oFoam;

layout(set = 0, binding = 0) uniform sampler2D uFoamPrev;
layout(set = 0, binding = 1) uniform sampler2D uSeabed;
layout(set = 0, binding = 2) uniform sampler2D uWaterHeight;
layout(set = 0, binding = 3) uniform sampler2D uShoreDist;
layout(set = 0, binding = 4) uniform sampler2D uArrivalMap;
layout(set = 0, binding = 5) uniform sampler2D uReflectMap;
layout(set = 0, binding = 6) uniform sampler2D uRippleTex;
layout(set = 0, binding = 7) uniform sampler2D uObstEnergy;

layout(push_constant) uniform FoamPush {
    vec4 bounds;    // xy = minXZ, zw = spanXZ
    vec4 timeParam; // x = dt, y = timeSec, z = shorespeed, w = rhythm
    vec4 sandParam; // x = sandamount, y = sandwidth, z = sandlife, w = runup // FEAT-T57
    vec4 rockParam; // x = rockamount, y = rockreach, z = rocklife, w = backwash // FEAT-T57
    vec4 waveParam; // x = foamTest (0/1), y = shoreWaves, z = windRad, w = mode (0=sea, 1=still) // FEAT-T57
    vec4 ripParam;  // x = rippleOriginX, y = rippleOriginZ, z = reactAmt, w = reactFoamAmt
} uPush;

vec2 hashGrad2(ivec2 i)
{
    uint h = uint(i.x) * 374761393u + uint(i.y) * 668265263u;
    h = (h ^ (h >> 13u)) * 1274126177u;
    h ^= (h >> 16u);
    float a = float(h & 0xFFFFu) * (6.28318530718 / 65536.0);
    return vec2(cos(a), sin(a));
}

float snoise2(vec2 p)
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
    vec3 n = h4 * vec3(dot(a, hashGrad2(ii)), dot(b, hashGrad2(ii + io)), dot(c, hashGrad2(ii + 1)));
    return dot(n, vec3(70.0));
}

float vnoise(vec2 p)
{
    const mat2 rot37 = mat2(0.7986355, 0.6018150, -0.6018150, 0.7986355);
    return clamp(0.5 + 0.32 * snoise2(p) + 0.16 * snoise2((rot37 * p) * 2.03 + vec2(17.3, -11.9)), 0.0, 1.0);
}

void main()
{
    vec2 uv = gl_FragCoord.xy / vec2(textureSize(uFoamPrev, 0)); // FEAT-T50
    vec2 xz = uPush.bounds.xy + uv * uPush.bounds.zw;
    float dt = clamp(uPush.timeParam.x, 0.0, 0.05);
    float time = uPush.timeParam.y;
    float shoreSpeed = max(uPush.timeParam.z, 0.05);
    float rhythm = max(uPush.timeParam.w, 0.5);
    float tScaled = time * shoreSpeed;
    bool stillMode = uPush.waveParam.w > 0.5;

    float sbY = texture(uSeabed, uv).r;
    float wh = texture(uWaterHeight, uv).r;
    float shoreD = texture(uShoreDist, uv).r;
    float depth = max(wh - sbY, 0.0);

    vec4 arr = texture(uArrivalMap, uv);
    vec4 refl = texture(uReflectMap, uv);
    vec4 obst = texture(uObstEnergy, uv);
    float arrival = arr.r;
    vec2 dir = (dot(arr.gb, arr.gb) > 1e-4) ? normalize(arr.gb) : vec2(cos(uPush.waveParam.z), sin(uPush.waveParam.z));
    float shelter = clamp(arr.a, 0.0, 1.0);

    float ph = (tScaled - arrival) / rhythm;
    float u = fract(ph);
    const mat2 rotSw = mat2(0.6137, 0.7895, -0.7895, 0.6137);
    float swPh = fract(ph + 0.18 * vnoise(rotSw * (xz * 0.015)));

    // Exact swash height formula matching water_mesh.vert // FEAT-T56 FEAT-T57
    float swashH = 0.0;
    if (!stillMode && shoreD < 36.0)
    {
        float q = (swPh < 0.35) ? (swPh / 0.35) : ((1.0 - swPh) / 0.65);
        float swSheet = q * q * (3.0 - 2.0 * q);
        float backDip = 0.35 * clamp(uPush.rockParam.w, 0.0, 1.0) * (1.0 - swSheet) * (1.0 - smoothstep(2.0, 14.0, shoreD));
        swashH = max(uPush.sandParam.w, 0.0) * (swSheet - backDip) * (1.0 - smoothstep(4.0, 34.0, shoreD)) * shelter;
    }
    float colDepth = (wh + swashH) - sbY;
    bool onWetSand = (!stillMode && shoreD < 34.0 && swPh > 0.38 && colDepth <= 0.20);

    // Advect: near zero on wet sand so left-behind lace stays put; seaward/downstream in water // FEAT-T56
    float localSpeed = clamp(sqrt(98.1 * max(depth, 0.25)) * 1.1, 4.0, 26.0) * shoreSpeed;
    vec2 flowVel = stillMode ? vec2(0.0) : (dir * localSpeed * 0.45);
    if (!stillMode && shoreD < 34.0 && swPh > 0.38)
        flowVel = onWetSand ? vec2(0.0) : (-dir * (7.0 * shoreSpeed));
    const mat2 rotCurl = mat2(0.8776, 0.4794, -0.4794, 0.8776);
    float cn1 = vnoise(rotCurl * (xz * 0.028) + vec2(time * 0.05, -time * 0.04)) - 0.5;
    float cn2 = vnoise(rotCurl * (xz * 0.028 + vec2(11.3, 7.1)) + vec2(-time * 0.04, time * 0.05)) - 0.5;
    if (!onWetSand)
        flowVel += vec2(cn1, cn2) * 4.5;

    vec2 backUv = clamp(uv - (flowVel * dt) / max(uPush.bounds.zw, vec2(1.0)), vec2(0.0), vec2(1.0));
    vec2 invSz = 1.0 / vec2(textureSize(uFoamPrev, 0));
    float dC = texture(uFoamPrev, backUv).r;
    float dL = texture(uFoamPrev, backUv - vec2(invSz.x, 0.0)).r;
    float dR = texture(uFoamPrev, backUv + vec2(invSz.x, 0.0)).r;
    float dD = texture(uFoamPrev, backUv - vec2(0.0, invSz.y)).r;
    float dU = texture(uFoamPrev, backUv + vec2(0.0, invSz.y)).r;
    float density = onWetSand ? dC : (dC * 0.86 + (dL + dR + dD + dU) * 0.035); // FEAT-T56: lace stays put on sand

    // Decay: independent sandlife / rocklife, fast in open water // FEAT-T56 FEAT-T57
    float obstDist = refl.g;
    float impact = refl.b;
    float sandLife = clamp(uPush.sandParam.z, 0.5, 15.0);
    float rockLife = clamp(uPush.rockParam.z, 0.5, 15.0);
    float rockReach = clamp(uPush.rockParam.y, 2.0, 30.0);
    float halfLife = (obstDist < rockReach) ? rockLife : (onWetSand ? sandLife : max(min(sandLife, rockLife) * 0.35, 0.5));
    density *= exp(-0.693147 * dt / halfLife);

    vec2 texelWorld = max(uPush.bounds.zw, vec2(1.0)) * invSz; // FEAT-T57
    float sandWidth = clamp(uPush.sandParam.y, 1.0, 20.0);
    float minBandWorld = max(sandWidth, 2.0 * max(texelWorld.x, texelWorld.y));
    float halfBand = 0.5 * minBandWorld;
    float colGrad = length(vec2(dFdx(colDepth), dFdy(colDepth)));
    float worldSlope = colGrad / max(min(texelWorld.x, texelWorld.y), 0.01);
    float worldDistFromWaterline = abs(colDepth) / clamp(worldSlope, 0.05, 4.0);
    float waterlineBand = 1.0 - smoothstep(halfBand * 0.4, halfBand, worldDistFromWaterline);

    if (!stillMode)
    {
        float sandAmount = clamp(uPush.sandParam.x, 0.0, 8.0);
        float rockAmount = clamp(uPush.rockParam.x, 0.0, 8.0);

        const mat2 rotBrk = mat2(0.7518, 0.6593, -0.6593, 0.7518);
        float brkNoise = vnoise(rotBrk * (xz * 0.024) + vec2(time * 0.02, -time * 0.015));
        float brkNoise2 = vnoise(rotSw * (xz * 0.065) - dir * (tScaled * 0.05));

        // Backwash foam (the ONLY beach source): target-capped, framerate & life independent // FEAT-T57 FEAT-T59
        if (shoreD < 40.0 && depth < 2.5 && swPh >= 0.35 && swPh <= 0.95)
        {
            float retreatStr = smoothstep(0.35, 0.45, swPh) * (1.0 - smoothstep(0.75, 0.95, swPh));
            float patchNoise = smoothstep(0.20, 0.65, brkNoise * 0.6 + brkNoise2 * 0.4);
            float sandMask = retreatStr * waterlineBand * patchNoise * shelter * obst.a;
            float sandTarget = clamp(sandAmount * 0.50 * sandMask, 0.0, 0.85);
            density = max(density, sandTarget);
        }

        // Rock impact bursts: target-capped, framerate & life independent // FEAT-T57
        if (obstDist < rockReach && impact > 0.15)
        {
            float hitProx = 1.0 - smoothstep(0.0, rockReach, obstDist);
            float hitBurst = smoothstep(0.50, 0.66, u) * (1.0 - smoothstep(0.72, 0.88, u));
            float rockMask = hitBurst * hitProx * clamp(impact * 1.4, 0.0, 1.0) * smoothstep(0.22, 0.65, brkNoise2);
            float rockTarget = clamp(rockAmount * 0.50 * rockMask, 0.0, 0.85);
            density = max(density, rockTarget);
        }
    }

    if (uPush.waveParam.x > 0.5) // FEAT-T57 FEAT-T59: Foam test forces 0.7 along beach waterline & facing rock edges
    {
        if (shoreD < 40.0 && worldDistFromWaterline < halfBand && obst.a > 0.5)
            density = max(density, 0.70);
        if (obstDist < rockReach && impact > 0.15)
            density = max(density, 0.70);
    }

    // 5. Character splashes (ripple field, active in still-water mode too)
    if (uPush.ripParam.z > 0.001)
    {
        vec2 rUv = (xz - uPush.ripParam.xy) / 256.0;
        if (all(greaterThan(rUv, vec2(0.02))) && all(lessThan(rUv, vec2(0.98))))
        {
            float ripEnergy = texture(uRippleTex, rUv).b;
            density += smoothstep(0.18, 0.45, ripEnergy) * uPush.ripParam.z * uPush.ripParam.w * (dt * 4.5); // FEAT-T56
        }
    }

    if (depth <= 0.01 && shoreD > 36.0)
        density = 0.0;

    oFoam = clamp(density, 0.0, 0.85); // FEAT-T55: lower peak clamp to 0.85
}
