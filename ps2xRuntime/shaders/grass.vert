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
    vec4 camPos;     // xyz = camera pos, w = time (s)
    vec4 sunDir;     // xyz = toward sun, w = valid (>0.5)
    vec4 sunColor;   // rgb = s.light.sun
    vec4 look;       // x = shine, y = gloss, z = translucency, w = rootBlend
    vec4 wind;       // x = strength, y = speed, z = angle (rad), w = gust
    vec4 extra;      // x = tipBright, y = windOffX, z = windOffZ, w = maxDist
    vec4 viewportUv; // xy = vp.xy / target, zw = vp.zw / target
} uGrass;

layout(set = 0, binding = 1) uniform sampler2D uGrassGround; // FEAT-GRASSSOFT: quarter-res linear colour
#ifdef ENH_MSAA
layout(set = 0, binding = 2) uniform sampler2DMS uGrassDepth; // FEAT-GRASSSOFT
#else
layout(set = 0, binding = 2) uniform sampler2D uGrassDepth;   // FEAT-GRASSSOFT
#endif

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

float hash21(vec2 p)
{
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float valueNoise2D(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0));
    float d = hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

vec3 bladeCenter(float t, float h, vec3 rootPos, vec3 growDir, vec3 leanDir, vec3 windVec, vec3 flutterVec)
{
    vec3 lat = leanDir * (h * inColorBend.w * t * t) + windVec * (h * t * t) + flutterVec * (h * t);
    float latLen = length(lat);
    float arc = h * t;
    float vert = max(0.1 * arc, sqrt(max(0.0, arc * arc - 0.55 * latLen * latLen)));
    return rootPos + growDir * vert + lat;
}

vec3 sampleRootGround(vec3 rootPos) // FEAT-GRASSSOFT
{
    vec4 rc = uGrass.clipFromWorld * vec4(rootPos, 1.0);
    if (rc.w <= 0.0)
        return inGroundCol.rgb;
    vec2 ndc = rc.xy / rc.w;
    float rootDepth = rc.z / rc.w;
    vec2 ruv = ndc * 0.5 + 0.5;
    if (ruv.x < 0.0 || ruv.x > 1.0 || ruv.y < 0.0 || ruv.y > 1.0)
        return inGroundCol.rgb;

    vec2 uv = uGrass.viewportUv.xy + ruv * uGrass.viewportUv.zw;
#ifdef ENH_MSAA
    ivec2 dSize = textureSize(uGrassDepth); // FEAT-GRASSSOFT: sampler2DMS has no lod
    ivec2 ip = clamp(ivec2(uv * vec2(dSize)), ivec2(0), dSize - ivec2(1));
    float sceneDepth = texelFetch(uGrassDepth, ip, 0).r;
#else
    ivec2 dSize = textureSize(uGrassDepth, 0);
    ivec2 ip = clamp(ivec2(uv * vec2(dSize)), ivec2(0), dSize - ivec2(1));
    float sceneDepth = texelFetch(uGrassDepth, ip, 0).r;
#endif
    if (sceneDepth + 0.0005 < rootDepth)
        return inGroundCol.rgb;

    vec2 gTexel = vec2(1.5) / vec2(textureSize(uGrassGround, 0));
    vec3 c0 = texture(uGrassGround, uv + vec2(-gTexel.x, -gTexel.y)).rgb;
    vec3 c1 = texture(uGrassGround, uv + vec2( gTexel.x, -gTexel.y)).rgb;
    vec3 c2 = texture(uGrassGround, uv + vec2(-gTexel.x,  gTexel.y)).rgb;
    vec3 c3 = texture(uGrassGround, uv + vec2( gTexel.x,  gTexel.y)).rgb;
    return (c0 + c1 + c2 + c3) * 0.25;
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

    float time = uGrass.camPos.w;
    vec2 wDir2 = vec2(cos(uGrass.wind.z), sin(uGrass.wind.z));
    vec2 wSample = (inPosH.xz - uGrass.extra.yz) / 600.0; // FIX-WINDPHASE: accumulated wind offset
    float n = valueNoise2D(wSample) * 0.65 + valueNoise2D(wSample * 2.07 + 17.3) * 0.35;
    float windBend = uGrass.wind.x * (1.0 + uGrass.wind.w * (n * 2.0 - 1.0));
    vec3 windDir3 = vec3(wDir2.x, 0.0, wDir2.y);
    vec3 windVec = windDir3 * windBend;

    float flutterScale = (preset == 1) ? 0.35 : 1.0;
    float flutter = sin(time * 18.849556 + inPhase * 6.283185 + t * 2.5) * 0.035 * (0.3 + uGrass.wind.x) * flutterScale;
    vec3 flutterVec = (sideDir * 0.7 + windDir3 * 0.7) * flutter;

    float camDist = length(inPosH.xyz - uGrass.camPos.xyz);
    float maxDist = max(uGrass.extra.w, 100.0);
    float hShrink = 1.0 - smoothstep(0.75 * maxDist, maxDist, camDist); // FEAT-GRASSSOFT
    float h = inPosH.w * hShrink;

    vec3 center = bladeCenter(t, h, inPosH.xyz, growDir, effectiveLean, windVec, flutterVec);
    float tA = max(0.0, t - 0.02);
    float tB = min(1.0, t + 0.02);
    vec3 pA = bladeCenter(tA, h, inPosH.xyz, growDir, effectiveLean, windVec, flutterVec);
    vec3 pB = bladeCenter(tB, h, inPosH.xyz, growDir, effectiveLean, windVec, flutterVec);
    vec3 tangent = normalize(pB - pA);

    vec3 baseNormal = normalize(cross(sideDir, tangent));
    float tilt = side * radians(35.0);
    vec3 bladeN = normalize(baseNormal * cos(tilt) + sideDir * sin(tilt));
    vec3 N = normalize(mix(bladeN, surfN, groundLight));

    float w = h * widthRatio * uPush.widthScale * (1.0 - t * 0.92);
    vec3 worldPos = center + sideDir * (side * w * 0.5);

    gl_Position = uGrass.clipFromWorld * vec4(worldPos, 1.0);

    vec3 groundCol = sampleRootGround(inPosH.xyz); // FEAT-GRASSSOFT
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
    outGust = n;
    outSurfNormal = surfN; // FEAT-GRASSMASK
    outCamDist = camDist;  // FEAT-GRASSSOFT
}
