#version 450

layout(location = 0) in vec3 inPos;

layout(push_constant) uniform Push {
    mat4 sunFromWorld;
} uPush;

void main() {
    gl_Position = uPush.sunFromWorld * vec4(inPos, 1.0);
}
