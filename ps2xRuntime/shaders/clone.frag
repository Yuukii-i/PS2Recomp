#version 450
// FEAT-T5: cloned scenery piece fragment shader

layout(set = 0, binding = 0) uniform sampler2D uTex;

layout(push_constant) uniform Push {
    mat4 mvp;
    vec4 tint;     // rgb = tint, w = hasTex (0/1)
    vec4 localSun; // xyz = sun dir in local piece space, w = valid (0/1)
} uPush;

layout(location = 0) in vec2 vUv;
layout(location = 1) in vec3 vNormal;

layout(location = 0) out vec4 oColor;

void main()
{
    vec3 base = (uPush.tint.w > 0.5) ? texture(uTex, vUv).rgb : vec3(0.8);
    vec3 n = normalize(vNormal);
    vec3 sDir = (uPush.localSun.w > 0.5) ? normalize(uPush.localSun.xyz) : vec3(0.3, 0.9, 0.3);
    float ndl = max(dot(n, sDir), 0.0);
    vec3 col = base * uPush.tint.rgb * (0.45 + 0.55 * ndl);
    oColor = vec4(col, 1.0);
}
