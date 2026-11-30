#version 450
// FEAT-GRASS FEAT-GRASSLOOK FEAT-GRASSPRESET FEAT-GRASSSOFT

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
} uGrass;

layout(location = 0) in vec3 inWorldPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in float inT;
layout(location = 3) in vec3 inBladeCol;
layout(location = 4) in vec3 inGroundCol;
layout(location = 5) in vec4 inPreset;
layout(location = 6) in float inGust;
layout(location = 8) in float inCamDist; // FEAT-GRASSSOFT

layout(location = 0) out vec4 outColor;

void main()
{
    int preset = (inPreset.w < 0.25) ? 0 : ((inPreset.w < 0.75) ? 1 : 2);
    vec3 sun = (uGrass.sunDir.w > 0.5) ? normalize(uGrass.sunDir.xyz) : vec3(0.0, 1.0, 0.0);
    vec3 sunCol = uGrass.sunColor.rgb;

    vec3 finalCol;
    if (preset == 0)
    {
        vec3 V = normalize(uGrass.camPos.xyz - inWorldPos);
        vec3 N = normalize(inNormal);
        if (dot(N, V) < 0.0)
            N = -N;

        float groundLight = inPreset.y;
        float rootBlend = uGrass.look.w;
        vec3 darkRoot = inBladeCol * mix(0.45, 1.0, groundLight);
        vec3 rootCol = mix(darkRoot, inGroundCol, rootBlend);
        vec3 base = mix(rootCol, inBladeCol, smoothstep(0.0, 0.6, inT));
        base *= mix(1.0, uGrass.extra.x, smoothstep(0.5, 1.0, inT));

        float diffuse = mix(0.75, 0.55 + 0.45 * max(dot(N, sun), 0.0), 0.6);
        vec3 H = normalize(V + sun);
        vec3 shine = pow(max(dot(N, H), 0.0), uGrass.look.y) * uGrass.look.x * smoothstep(0.2, 1.0, inT) * sunCol;
        vec3 translucency = pow(max(dot(-V, sun), 0.0), 4.0) * uGrass.look.z * inT * inBladeCol * sunCol * (1.0 - groundLight * 0.9);
        finalCol = clamp(base * diffuse + shine + translucency, 0.0, 1.0);
    }
    else
    {
        float tipMul = (preset == 1) ? 1.12 : 1.25;
        vec3 base = inGroundCol * mix(1.0, tipMul, smoothstep(0.1, 1.0, inT));
        float gustBand = inGust; // FEAT-WIND2: already smoothstep(lull, 1.0, broad)
        vec3 shine = gustBand * 0.12 * uGrass.look.x * smoothstep(0.15, 1.0, inT) * sunCol;
        finalCol = clamp(base + shine, 0.0, 1.0);
    }

    float maxDist = max(uGrass.extra.w, 100.0);
    float alpha = (1.0 - smoothstep(0.65, 1.0, inT)) * (1.0 - smoothstep(0.75 * maxDist, maxDist, inCamDist));
    outColor = vec4(finalCol, alpha);
}
