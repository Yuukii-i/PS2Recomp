#version 450
// FEAT-GRASS FEAT-GRASSLOOK FEAT-GRASSPRESET FEAT-GRASSMASK FEAT-GRASSSOFT

layout(location = 0) in vec4 inPosH;      // xyz = world pos, w = height
layout(location = 1) in vec4 inNormYaw;   // xyz = surface normal, w = yaw
layout(location = 2) in vec4 inColorBend; // rgb = color, w = bend
layout(location = 3) in float inPhase;    // phase (radians)
layout(location = 4) in vec4 inGroundCol; // RGBA8 unpacked to 0..1
layout(location = 5) in vec4 inPreset;    // R=width/0.1, G=groundLight, B=comb, A=preset/2

layout(set = 0, binding = 0) uniform GrassUniforms {
    mat4 clipFromWorld;
    mat4 worldFromClip; // FIX-GRASSBLEED
    vec4 camPos;     // xyz = camera pos, w = time (s)
    vec4 sunDir;     // xyz = toward sun, w = valid (>0.5)
    vec4 sunColor;   // rgb = s.light.sun
    vec4 look;       // x = shine, y = gloss, z = translucency, w = rootBlend
    vec4 wind;       // x = strength, y = speed, z = angle (rad), w = gust
    vec4 extra;      // x = tipBright, y = softness, z = gustSize, w = maxDist
    vec4 viewportUv; // xy = vp.xy / target, zw = vp.zw / target
    vec4 windOff;    // xy = broadOffXZ, zw = rippleOffXZ
    vec4 windOff2;   // xy = turbOffXZ, z = lull, w = 0
    vec4 pushGrid;   // FEAT-GRASSPUSH: x=originX, y=originZ, z=cellSize, w=enabled
} uGrass;

layout(std430, set = 0, binding = 1) readonly buffer GrassPushField { // FEAT-GRASSPUSH
    vec4 cells[];
} uPushField;

layout(push_constant) uniform Push {
    float widthScale;
} uPush;

layout(location = 0) out vec3 outWorldPos;
layout(location = 1) out vec3 outNormal;
layout(location = 2) out float outT;
layout(location = 3) out vec3 outBladeCol;
layout(location = 4) out vec3 outGroundCol;
layout(location = 5) out vec4 outPreset;
layout(location = 6) out float outGust;
layout(location = 7) out vec3 outSurfNormal; // FEAT-GRASSMASK
layout(location = 8) out float outCamDist;   // FEAT-GRASSSOFT

vec2 grad2(ivec2 cell) // FEAT-WIND2: periodic 256-cell integer hash
{
    uvec2 c = uvec2(cell & 255);
    uint h = c.x * 1664525u + c.y * 1013904223u + 374761393u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= (h >> 16);
    float a = float(h & 255u) * (6.28318530718 / 256.0);
    return vec2(cos(a), sin(a));
}

float gradNoise256(vec2 p) // FEAT-WIND2: quintic fade, periodic 256 cells, output ~[0, 1]
{
    ivec2 i = ivec2(floor(p));
    vec2 f = fract(p);
    vec2 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    float n00 = dot(grad2(i), f);
    float n10 = dot(grad2(i + ivec2(1, 0)), f - vec2(1.0, 0.0));
    float n01 = dot(grad2(i + ivec2(0, 1)), f - vec2(0.0, 1.0));
    float n11 = dot(grad2(i + ivec2(1, 1)), f - vec2(1.0, 1.0));
    float n = mix(mix(n00, n10, u.x), mix(n01, n11, u.x), u.y);
    return clamp(n * 0.70710678 + 0.5, 0.0, 1.0);
}

vec3 bladeCenter(float t, float h, vec3 rootPos, vec3 growDir, vec3 leanDir, vec3 windVec, vec3 flutterVec, vec2 pushDisp, float pushFlat) // FEAT-GRASSPUSH
{
    vec3 lat = leanDir * (h * inColorBend.w * t * t) + windVec * (h * t * t) + flutterVec * (h * t)
             + vec3(pushDisp.x, 0.0, pushDisp.y) * (h * t * t);
    float latLen = length(lat);
    float arc = h * t;
    float vert = max(0.1 * arc, sqrt(max(0.0, arc * arc - 0.55 * latLen * latLen)));
    vert *= (1.0 - 0.6 * pushFlat);
    return rootPos + growDir * vert + lat;
}

void samplePushField(vec3 rootPos, out vec2 outDisp, out float outFlat) // FEAT-GRASSPUSH
{
    outDisp = vec2(0.0);
    outFlat = 0.0;
    if (uGrass.pushGrid.w < 0.5)
        return;
    float cellSize = uGrass.pushGrid.z;
    vec2 f = (rootPos.xz - uGrass.pushGrid.xy) / cellSize - vec2(0.5);
    if (f.x < 0.0 || f.y < 0.0 || f.x >= 127.0 || f.y >= 127.0)
        return;
    ivec2 i0 = ivec2(floor(f));
    vec2 frac = f - vec2(i0);
    float w00 = (1.0 - frac.x) * (1.0 - frac.y);
    float w10 = frac.x * (1.0 - frac.y);
    float w01 = (1.0 - frac.x) * frac.y;
    float w11 = frac.x * frac.y;

    vec4 c00 = uPushField.cells[i0.y * 128 + i0.x];
    vec4 c10 = uPushField.cells[i0.y * 128 + i0.x + 1];
    vec4 c01 = uPushField.cells[(i0.y + 1) * 128 + i0.x];
    vec4 c11 = uPushField.cells[(i0.y + 1) * 128 + i0.x + 1];

    vec2 dispSum = vec2(0.0);
    float flatSum = 0.0;
    float dy00 = c00.w - rootPos.y;
    if (dy00 >= -10.0 && dy00 <= 6.0) { dispSum += c00.xy * w00; flatSum += c00.z * w00; }
    float dy10 = c10.w - rootPos.y;
    if (dy10 >= -10.0 && dy10 <= 6.0) { dispSum += c10.xy * w10; flatSum += c10.z * w10; }
    float dy01 = c01.w - rootPos.y;
    if (dy01 >= -10.0 && dy01 <= 6.0) { dispSum += c01.xy * w01; flatSum += c01.z * w01; }
    float dy11 = c11.w - rootPos.y;
    if (dy11 >= -10.0 && dy11 <= 6.0) { dispSum += c11.xy * w11; flatSum += c11.z * w11; }

    float edgeDist = min(min(f.x, 127.0 - f.x), min(f.y, 127.0 - f.y));
    float edgeFade = clamp(edgeDist / 8.0, 0.0, 1.0);
    outDisp = dispSum * edgeFade;
    outFlat = clamp(flatSum * edgeFade, 0.0, 1.0);
}

vec3 sampleRootGround(vec3 rootPos, vec3 surfN, float bladeH) // FEAT-GRASSSOFT FIX-GRASSBLEED FEAT-GRASSTEX
{
    return inGroundCol.rgb;
}

void main()
{
    int preset = (inPreset.w < 0.25) ? 0 : ((inPreset.w < 0.75) ? 1 : 2);
    int maxSeg = (preset == 1) ? 3 : 7; // FEAT-GRASSSOFT: Meadow 3 segments (8 verts), others 7 (16 verts)
    int seg = min(gl_VertexIndex / 2, maxSeg);
    float side = ((gl_VertexIndex & 1) == 0) ? -1.0 : 1.0;
    float t = float(seg) / float(maxSeg);

    float widthRatio = (preset == 1) ? 0.11 : (inPreset.x * 0.1);
    float groundLight = inPreset.y;
    float comb = inPreset.z;

    vec3 surfN = normalize(inNormYaw.xyz);
    vec3 growDir = normalize(mix(surfN, vec3(0.0, 1.0, 0.0), 0.5));
    vec3 ref = (abs(growDir.y) < 0.99) ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
    vec3 t0 = normalize(cross(ref, growDir));
    vec3 t1 = cross(growDir, t0);

    float cy = cos(inNormYaw.w);
    float sy = sin(inNormYaw.w);
    vec3 sideDir = t0 * cy + t1 * sy;
    vec3 leanDir = -t0 * sy + t1 * cy;

    float combAng = uGrass.wind.z + sin(inPhase * 19.37) * radians(15.0);
    vec3 combDir = vec3(cos(combAng), 0.0, sin(combAng));
    vec3 effectiveLean = normalize(mix(leanDir, combDir, comb));

    float time = uGrass.camPos.w; // FEAT-WIND2
    float stiffness = mix(0.7, 1.3, fract(inPhase * 3.17));
    float lag = fract(inPhase * 7.43) * 0.25;
    float cellBroad = max(uGrass.extra.z, 200.0);
    float cellRipple = cellBroad * 0.28;
    float cellTurb = 180.0;
    vec2 wDir2 = vec2(cos(uGrass.wind.z), sin(uGrass.wind.z));
    vec2 ripDir2 = vec2(cos(uGrass.wind.z + 0.35), sin(uGrass.wind.z + 0.35));
    vec2 broadOff = uGrass.windOff.xy - wDir2 * (uGrass.wind.y * lag);
    vec2 ripOff = uGrass.windOff.zw - ripDir2 * (uGrass.wind.y * 1.7 * lag);
    vec2 turbOff = uGrass.windOff2.xy;

    float warpX = (gradNoise256((inPosH.xz - turbOff * 0.4) / (cellBroad * 0.65)) - 0.5) * 0.55;
    float warpZ = (gradNoise256((inPosH.xz - turbOff * 0.4 + vec2(37.0, 91.0)) / (cellBroad * 0.65)) - 0.5) * 0.55;
    float broad = gradNoise256((inPosH.xz - broadOff) / cellBroad + vec2(warpX, warpZ));
    float lull = clamp(uGrass.windOff2.z, 0.0, 0.8);
    float env = smoothstep(lull, 1.0, broad);
    float ripple = gradNoise256((inPosH.xz - ripOff) / cellRipple);
    float turb = gradNoise256((inPosH.xz - turbOff) / cellTurb);

    float wAng = uGrass.wind.z + (turb * 2.0 - 1.0) * radians(25.0);
    vec3 windDir3 = vec3(cos(wAng), 0.0, sin(wAng));
    float softness = clamp(uGrass.extra.y, 0.0, 1.0);
    float localGust = mix(1.0, env * (0.75 + 0.5 * ripple), uGrass.wind.w);
    float windBend = (uGrass.wind.x / stiffness) * localGust;
    float swayHz = mix(0.8, 1.4, fract(inPhase * 5.13)) * mix(1.0, 0.55, softness);
    float sway = sin(time * 6.2831853 * swayHz + inPhase * 6.2831853) * (0.04 + 0.14 * localGust) * uGrass.wind.x * (1.0 - 0.35 * softness);
    vec3 windVec = windDir3 * (windBend + sway);

    float strongWind = smoothstep(0.5, 1.5, uGrass.wind.x * localGust) * (1.0 - softness);
    float flutterScale = (preset == 1) ? 0.35 : 1.0;
    float flutter = sin(time * 18.849556 + inPhase * 6.283185 + t * 2.5) * 0.025 * strongWind * flutterScale;
    vec3 flutterVec = (sideDir * 0.7 + windDir3 * 0.7) * flutter;

    vec2 pushDisp; // FEAT-GRASSPUSH
    float pushFlat;
    samplePushField(inPosH.xyz, pushDisp, pushFlat);
    float windSuppress = 1.0 - 0.7 * pushFlat;
    windVec *= windSuppress;
    flutterVec *= windSuppress;

    float camDist = length(inPosH.xyz - uGrass.camPos.xyz);
    float maxDist = max(uGrass.extra.w, 100.0);
    float hShrink = 1.0 - smoothstep(0.75 * maxDist, maxDist, camDist); // FEAT-GRASSSOFT
    float h = inPosH.w * hShrink;

    vec3 center = bladeCenter(t, h, inPosH.xyz, growDir, effectiveLean, windVec, flutterVec, pushDisp, pushFlat);
    float tA = max(0.0, t - 0.02);
    float tB = min(1.0, t + 0.02);
    vec3 pA = bladeCenter(tA, h, inPosH.xyz, growDir, effectiveLean, windVec, flutterVec, pushDisp, pushFlat);
    vec3 pB = bladeCenter(tB, h, inPosH.xyz, growDir, effectiveLean, windVec, flutterVec, pushDisp, pushFlat);
    vec3 tangent = normalize(pB - pA);

    vec3 baseNormal = normalize(cross(sideDir, tangent));
    float tilt = side * radians(35.0);
    vec3 bladeN = normalize(baseNormal * cos(tilt) + sideDir * sin(tilt));
    vec3 N = normalize(mix(bladeN, surfN, groundLight));

    float w = h * widthRatio * uPush.widthScale * (1.0 - t * 0.92);
    vec3 worldPos = center + sideDir * (side * w * 0.5);

    gl_Position = uGrass.clipFromWorld * vec4(worldPos, 1.0);

    vec3 groundCol = sampleRootGround(inPosH.xyz, surfN, inPosH.w); // FEAT-GRASSSOFT FIX-GRASSBLEED
    vec3 bladeCol = inColorBend.rgb;
    if (preset == 0)
    {
        float hVar = sin(inPhase * 12.7);
        float bVar = 0.94 + 0.12 * fract(inPhase * 4.31);
        bladeCol *= vec3(1.0 + 0.05 * hVar, 1.0 + 0.03 * cos(inPhase * 7.3), 1.0 - 0.05 * hVar) * bVar;
        if (fract(inPhase * 9.17) > 0.85)
            bladeCol = mix(bladeCol, bladeCol * vec3(1.22, 1.15, 0.72), smoothstep(0.5, 1.0, t));
    }

    outWorldPos = worldPos;
    outNormal = N;
    outT = t;
    outBladeCol = bladeCol;
    outGroundCol = groundCol;
    outPreset = inPreset;
    outGust = env;
    outSurfNormal = surfN; // FEAT-GRASSMASK
    outCamDist = camDist;  // FEAT-GRASSSOFT
}
