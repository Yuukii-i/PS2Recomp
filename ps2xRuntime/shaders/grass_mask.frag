#version 450
// FEAT-GRASSMASK

#ifdef ENH_MSAA
layout(set = 1, binding = 0) uniform sampler2DMS uDepth;
#else
layout(set = 1, binding = 0) uniform sampler2D uDepth;
#endif

layout(location = 5) in vec4 inPreset;
layout(location = 7) in vec3 inSurfNormal;

layout(location = 0) out vec4 outMask;

void main()
{
    ivec2 ip = ivec2(gl_FragCoord.xy);
#ifdef ENH_MSAA
    float sceneDepth = texelFetch(uDepth, ip, 0).r;
#else
    float sceneDepth = texelFetch(uDepth, ip, 0).r;
#endif
    if (gl_FragCoord.z > sceneDepth + 1e-4)
        discard;
    vec3 sn = normalize(inSurfNormal);
    outMask = vec4(sn * 0.5 + 0.5, max(inPreset.y, 0.35));
}
