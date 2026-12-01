#version 450
// FEAT-WATER1 FEAT-WATER1b

layout(std140, set = 0, binding = 0) uniform WaterUniforms {
    mat4 clipFromWorld;
    mat4 worldFromNdc;
    vec4 camRowW;
    vec4 viewport;
    vec4 target;
};

#ifdef ENH_MSAA
layout(set = 0, binding = 1) uniform sampler2DMS uDepth;
#else
layout(set = 0, binding = 1) uniform sampler2D uDepth;
#endif

layout(location = 0) in vec3 inWorldPos;

layout(location = 0) out vec4 oColor;

const float kSkyDepth = 0.9999999;
const float kSkyDistance = 50000.0;

float distFromDepth(vec2 p, float depth)
{
    if (depth >= kSkyDepth)
        return 1e20;
    vec2 ndc = (p - viewport.xy) / viewport.zw * 2.0 - 1.0;
    vec4 h = worldFromNdc * vec4(ndc, depth, 1.0);
    if (abs(h.w) < 1e-20)
        return 1e20;
    float d = dot(camRowW, vec4(h.xyz / h.w, 1.0));
    return (d > 0.0 && d < kSkyDistance) ? d : 1e20;
}

void main()
{
    vec2 p = gl_FragCoord.xy;
    ivec2 ip = ivec2(p);
    float sceneDepth = texelFetch(uDepth, ip, 0).r;
    float waterDist = dot(camRowW, vec4(inWorldPos, 1.0));
    if (waterDist <= 0.0)
        discard;
    float sceneDist = distFromDepth(p, sceneDepth);
    if (sceneDist < 1e19)
    {
        float tol = max(0.5, 0.0005 * sceneDist);
        if (waterDist > sceneDist + tol)
            discard;
    }

    vec2 coord = inWorldPos.xz * 0.01;
    vec2 g = abs(fract(coord - 0.5) - 0.5) / max(fwidth(coord), vec2(1e-4));
    float line = 1.0 - min(min(g.x, g.y), 1.0);

    vec3 col = mix(vec3(0.08, 0.42, 0.95), vec3(0.55, 0.85, 1.0), line);
    float alpha = mix(0.45, 0.92, line);
    oColor = vec4(col, alpha);
}
