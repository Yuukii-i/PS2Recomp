#version 450
// FEAT-WATER2: copy scene depth (MSAA or single-sample) to single-sample R32F

#ifdef ENH_MSAA
layout(set = 0, binding = 0) uniform sampler2DMS uDepth;
#else
layout(set = 0, binding = 0) uniform sampler2D uDepth;
#endif

layout(location = 0) out float oDepth;

void main()
{
    oDepth = texelFetch(uDepth, ivec2(gl_FragCoord.xy), 0).r;
}
