#version 450
// FEAT-DOF1: half-res colour + signed CoC

layout(std140, set = 0, binding = 0) uniform DofUniforms {
    mat4 uWorldFromNdc;
    vec4 uCamRowW;
    vec4 uViewport;
    vec4 uTarget;
    vec4 uHalfTarget;
    vec4 uParams;     // x = strength, y = focus, z = range, w = blur (%)
    vec4 uFocusParam;
    vec4 uExtra;
};

layout(set = 0, binding = 1) uniform sampler2D uColor;
#ifdef ENH_MSAA
layout(set = 0, binding = 2) uniform sampler2DMS uDepth;
#else
layout(set = 0, binding = 2) uniform sampler2D uDepth;
#endif
layout(set = 0, binding = 3) uniform sampler2D uFocusTex;

layout(location = 0) out vec4 oHalf;

const float kSkyDepth = 0.9999999;
const float kSkyDistance = 50000.0;

float distAt(vec2 p)
{
    ivec2 ip = ivec2(clamp(p, vec2(0.0), uTarget.xy - 1.0));
    float depth = texelFetch(uDepth, ip, 0).r;
    if (depth >= kSkyDepth)
        return kSkyDistance;
    vec2 ndc = (p - uViewport.xy) / uViewport.zw * 2.0 - 1.0;
    vec4 h = uWorldFromNdc * vec4(ndc, depth, 1.0);
    if (abs(h.w) < 1e-20)
        return kSkyDistance;
    float d = dot(uCamRowW, vec4(h.xyz / h.w, 1.0));
    return (d > 0.0 && d < kSkyDistance) ? d : kSkyDistance;
}

float signedCoc(float d, float focus)
{
    if (d >= kSkyDistance)
        return uParams.x;
    float range = uParams.z;
    float farCoc = smoothstep(0.0, 1.0, (d - (focus + range)) / max(focus + range, 200.0));
    float nearCoc = smoothstep(0.0, 1.0, ((focus - range) - d) / max(focus - range, 1.0));
    return (farCoc - nearCoc) * uParams.x;
}

void main()
{
    float focus = texelFetch(uFocusTex, ivec2(0, 0), 0).r;
    vec2 baseP = floor(gl_FragCoord.xy) * 2.0 + 0.5;
    vec2 vpMin = max(uViewport.xy, vec2(0.0));
    vec2 vpMax = min(uViewport.xy + uViewport.zw, uTarget.xy);

    vec3 colSum = vec3(0.0);
    float cnt = 0.0;
    float minDist = kSkyDistance;
    for (int dy = 0; dy < 2; ++dy)
    {
        for (int dx = 0; dx < 2; ++dx)
        {
            vec2 q = baseP + vec2(float(dx), float(dy));
            if (all(greaterThanEqual(q, vpMin)) && all(lessThan(q, vpMax)))
            {
                colSum += texelFetch(uColor, ivec2(q), 0).rgb;
                minDist = min(minDist, distAt(q));
                cnt += 1.0;
            }
        }
    }
    if (cnt <= 0.0)
    {
        vec2 clamped = clamp(baseP, vec2(0.0), uTarget.xy - 1.0);
        oHalf = vec4(texelFetch(uColor, ivec2(clamped), 0).rgb, 0.0);
        return;
    }
    oHalf = vec4(colSum / cnt, signedCoc(minDist, focus));
}
