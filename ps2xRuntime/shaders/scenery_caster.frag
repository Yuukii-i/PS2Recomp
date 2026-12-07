#version 450

layout(push_constant) uniform Push {
    mat4 mvp;
    vec4 color;
    vec4 depthShade; // x > 0.5: shade by sun depth
} uPush;

layout(location = 0) in float vDepth;
layout(location = 0) out vec4 outColor;

void main() {
    if (uPush.depthShade.x > 0.5) {
        // Nearer to the sun (smaller depth around 0.48..0.52 = 40 world units) is brighter.
        float t = clamp(1.0 - (vDepth - 0.48) / 0.04, 0.15, 1.0);
        outColor = vec4(uPush.color.rgb * t, uPush.color.a);
    } else {
        outColor = uPush.color;
    }
}
