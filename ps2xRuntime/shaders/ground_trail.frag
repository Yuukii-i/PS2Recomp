#version 450
// FEAT-T13: 1024x1024 R16F character ground trail height field (600-unit window).

layout(set = 0, binding = 0) uniform sampler2D uPrevTrail;

layout(push_constant) uniform Push {
    vec4 uOriginShift; // xy = world minXZ of 600-unit window, zw = shift in texels
    vec4 uCharPos;     // xyz = char world pos, w = active (0/1)
    vec4 uParams;      // x = type (1 snow, 2 sand), y = size, z = recover, w = dt
    vec4 uMotion;      // x = speed, y = 0, z = 0, w = 0
} pc;

layout(location = 0) out float oTrail;

void main()
{
    vec2 prevUv = (gl_FragCoord.xy + pc.uOriginShift.zw) / 1024.0;
    float h = 0.0;
    if (all(greaterThanEqual(prevUv, vec2(0.0))) && all(lessThanEqual(prevUv, vec2(1.0))))
    {
        h = texelFetch(uPrevTrail, ivec2(clamp(gl_FragCoord.xy + pc.uOriginShift.zw, vec2(0.0), vec2(1023.0))), 0).r;
        float typeScale = (pc.uParams.x > 1.5) ? 3.2 : 0.7; // sand relaxes quicker, snow stays longer
        h *= exp(-max(pc.uParams.z, 0.0) * typeScale * pc.uParams.w);
    }

    vec2 edge = min(gl_FragCoord.xy, vec2(1024.0) - gl_FragCoord.xy);
    h *= smoothstep(0.0, 16.0, min(edge.x, edge.y));

    if (pc.uCharPos.w > 0.5)
    {
        vec2 worldXZ = pc.uOriginShift.xy + (gl_FragCoord.xy / 1024.0) * 600.0;
        float d = length(worldXZ - pc.uCharPos.xz);
        float radius = max(3.0, 11.5 * pc.uParams.y);
        float moveWeight = clamp(0.28 + pc.uMotion.x / 120.0, 0.28, 1.0);
        float stamp = exp(-(d * d) / (radius * radius * 0.45)) * moveWeight;
        h = max(h, clamp(stamp, 0.0, 1.0));
    }

    oTrail = clamp(h, 0.0, 1.0);
}
