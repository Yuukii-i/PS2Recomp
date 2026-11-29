#version 450

layout(location = 0) in vec4 inPos;

layout(push_constant) uniform Push {
    mat4 mvp;
    vec4 color;
    vec4 depthShade; // x > 0.5: shade by sun depth
} uPush;

layout(location = 0) out float vDepth;

void main() {
    vec4 pos = uPush.mvp * inPos;
    vDepth = pos.z;
    gl_Position = pos;
}
