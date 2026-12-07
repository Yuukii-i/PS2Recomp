#version 450
// FEAT-T5: cloned scenery piece vertex shader

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec2 inUv;
layout(location = 2) in vec3 inNormal;

layout(push_constant) uniform Push {
    mat4 mvp;
    vec4 tint;     // rgb = tint, w = hasTex (0/1)
    vec4 localSun; // xyz = sun dir in local piece space, w = valid (0/1)
} uPush;

layout(location = 0) out vec2 vUv;
layout(location = 1) out vec3 vNormal;

void main()
{
    gl_Position = uPush.mvp * vec4(inPos, 1.0);
    vUv = inUv;
    vNormal = inNormal;
}
