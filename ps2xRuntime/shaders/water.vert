#version 450
// FEAT-WATER1 FEAT-WATER1b

layout(location = 0) in vec3 inPos;

layout(std140, set = 0, binding = 0) uniform WaterUniforms {
    mat4 clipFromWorld;
    mat4 worldFromNdc;
    vec4 camRowW;
    vec4 viewport;
    vec4 target;
};

layout(location = 0) out vec3 outWorldPos;

void main()
{
    outWorldPos = inPos;
    gl_Position = clipFromWorld * vec4(inPos, 1.0);
}
