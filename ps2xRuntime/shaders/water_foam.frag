#version 450
// FEAT-WATER2: rasterize original nami foam strips into R8 mask

layout(std140, set = 0, binding = 0) uniform WaterUniforms {
    mat4 clipFromWorld;
    mat4 worldFromNdc;
    vec4 camRowW;
    vec4 viewport;
    vec4 target;
};

layout(set = 0, binding = 1) uniform sampler2D uSceneDepth;

layout(location = 0) in vec3 inWorldPos;

layout(location = 0) out float oMask;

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
    float sceneDepth = texelFetch(uSceneDepth, ivec2(p), 0).r;
    float foamDist = dot(camRowW, vec4(inWorldPos, 1.0));
    if (foamDist <= 0.0)
        discard;
    float sceneDist = distFromDepth(p, sceneDepth);
    if (sceneDist < 1e19 && foamDist > sceneDist + max(1.0, 0.002 * sceneDist))
        discard;
    oMask = 1.0;
}
