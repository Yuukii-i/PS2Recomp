#version 450
// FEAT-RELIEF

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec2 inUv;
layout(location = 2) in uint inLayer;

layout(std140, set = 0, binding = 0) uniform ReliefUniforms {
    mat4 clipFromWorld;
    vec4 camPos;      // xyz = camera pos
    vec4 reliefParam; // x = depth, y = distance, z = smooth (FEAT-RELIEF2b), w = flat (FEAT-RELIEF2d)
} uRelief;

layout(location = 0) out vec3 outWorldPos;
layout(location = 1) out vec2 outUv;
layout(location = 2) flat out uint outLayer;

void main()
{
    outWorldPos = inPos;
    outUv = inUv;
    outLayer = inLayer;
    gl_Position = uRelief.clipFromWorld * vec4(inPos, 1.0);
}
