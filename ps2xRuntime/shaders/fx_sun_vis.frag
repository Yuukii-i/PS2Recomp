#version 450

// FIX-SUN1: average destination alpha over the Step-2 sun sky-mask rect into a 1x1 R8_UNORM target.
layout(set = 0, binding = 0) uniform sampler2D uSrc;
layout(push_constant) uniform PC {
    vec4 uRectUv; // x0, y0, x1, y1 in [0, 1]
} pc;

layout(location = 0) out vec4 oVis;

void main()
{
    float sum = 0.0;
    for (int y = 0; y < 8; ++y)
    {
        float fy = (float(y) + 0.5) / 8.0;
        float v = mix(pc.uRectUv.y, pc.uRectUv.w, fy);
        for (int x = 0; x < 8; ++x)
        {
            float fx = (float(x) + 0.5) / 8.0;
            float u = mix(pc.uRectUv.x, pc.uRectUv.z, fx);
            sum += texture(uSrc, vec2(u, v)).a;
        }
    }
    oVis = vec4(sum / 64.0, 0.0, 0.0, 1.0);
}
