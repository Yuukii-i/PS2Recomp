#version 450

// FEAT-FSR1: camera motion (previous minus current, render-target pixels) and single-sample depth.
// Built twice: plain, and with ENH_MSAA for a multisampled depth image (sample 0).
#ifdef ENH_MSAA
layout(set = 0, binding = 1) uniform sampler2DMS uDepth;
#else
layout(set = 0, binding = 1) uniform sampler2D uDepth;
#endif

layout(push_constant) uniform PC {
    mat4 uPrevFromCur; // (pixel x, pixel y, depth, 1) -> previous pixel, homogeneous
    vec4 uSky[3];      // columns: (pixel x, pixel y, 1) -> previous pixel; uSky[0].w: 1 if the camera moved
} pc;

layout(location = 0) out vec2 oMotion;
layout(location = 1) out float oDepth;

const float kSkyDepth = 0.9999999; // cleared depth, as in fx_effects.frag

void main()
{
    float depth = texelFetch(uDepth, ivec2(gl_FragCoord.xy), 0).r;
    oDepth = depth;
    oMotion = vec2(0.0);
    if (pc.uSky[0].w < 0.5)
        return;

    vec3 prev; // x * w, y * w, w
    if (depth >= kSkyDepth)
        prev = mat3(pc.uSky[0].xyz, pc.uSky[1].xyz, pc.uSky[2].xyz) * vec3(gl_FragCoord.xy, 1.0);
    else
        prev = (pc.uPrevFromCur * vec4(gl_FragCoord.xy, depth, 1.0)).xyw;
    if (prev.z > 1e-6) // behind the previous camera: no meaningful position
        oMotion = clamp(prev.xy / prev.z - gl_FragCoord.xy, vec2(-32000.0), vec2(32000.0));
}
