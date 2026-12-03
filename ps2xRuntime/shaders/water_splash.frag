#version 450
// FEAT-T19 FEAT-T21: soft translucent water splash droplet spheres (rim + tiny highlight, blue-white tint).

layout(location = 0) in vec2 vUv;
layout(location = 1) in vec4 vColorAlpha;

layout(location = 0) out vec4 oColor;

void main()
{
    float r2 = dot(vUv, vUv);
    if (r2 > 1.0)
        discard;
    float r = sqrt(r2);
    float nz = sqrt(max(1.0 - r2, 0.0));
    vec3 n = vec3(vUv.x, -vUv.y, nz);
    float rim = pow(1.0 - nz, 2.2);
    float spec = pow(max(dot(n, normalize(vec3(0.45, 0.75, 0.48))), 0.0), 32.0);
    float edgeAlpha = (1.0 - smoothstep(0.65, 1.0, r));
    vec3 col = mix(vColorAlpha.rgb * 0.85, vec3(0.95, 0.99, 1.0), rim * 0.75) + vec3(1.0) * (spec * 0.65);
    float a = clamp((0.25 + 0.45 * rim + 0.35 * spec) * edgeAlpha * vColorAlpha.a, 0.0, 0.65);
    oColor = vec4(col, a);
}
