#version 450
// FEAT-T19: instanced soft water splash droplet billboards.

struct SplashParticle {
    vec4 posSize;    // xyz = world pos, w = size
    vec4 colorAlpha; // rgb = tint, a = alpha
};

layout(std430, set = 0, binding = 0) readonly buffer SplashBuf {
    SplashParticle uParticles[];
};

layout(push_constant) uniform Push {
    mat4 uClipFromWorld;
    vec4 uCamRight;
    vec4 uCamUp;
} pc;

layout(location = 0) out vec2 vUv;
layout(location = 1) out vec4 vColorAlpha;

void main()
{
    const vec2 kCorners[6] = vec2[6](
        vec2(-1.0, -1.0), vec2(1.0, -1.0), vec2(1.0, 1.0),
        vec2(-1.0, -1.0), vec2(1.0, 1.0), vec2(-1.0, 1.0)
    );
    SplashParticle pt = uParticles[gl_InstanceIndex];
    vec2 c = kCorners[gl_VertexIndex];
    vec3 wp = pt.posSize.xyz + (pc.uCamRight.xyz * c.x + pc.uCamUp.xyz * c.y) * pt.posSize.w;
    gl_Position = pc.uClipFromWorld * vec4(wp, 1.0);
    vUv = c;
    vColorAlpha = pt.colorAlpha;
}
