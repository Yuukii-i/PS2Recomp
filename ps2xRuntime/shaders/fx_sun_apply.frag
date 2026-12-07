#version 450

// FIX-SUN1: write the 1x1 sky-visibility fraction into destination alpha (colour masked off).
layout(set = 0, binding = 0) uniform sampler2D uVis;

layout(location = 0) out vec4 oColor;

void main()
{
    float v = texelFetch(uVis, ivec2(0, 0), 0).r;
    oColor = vec4(0.0, 0.0, 0.0, v);
}
