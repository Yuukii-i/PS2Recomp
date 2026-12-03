#version 450
// FEAT-DOF1: 1x1 focus distance tracking with exponential smoothing

layout(std140, set = 0, binding = 0) uniform DofUniforms {
    mat4 uWorldFromNdc;
    vec4 uCamRowW;
    vec4 uViewport;
    vec4 uTarget;
    vec4 uHalfTarget;
    vec4 uParams;
    vec4 uFocusParam; // x = mode (0/1/2), y = targetFocus, z = dt, w = reset (0/1)
    vec4 uExtra;
};

#ifdef ENH_MSAA
layout(set = 0, binding = 1) uniform sampler2DMS uDepth;
#else
layout(set = 0, binding = 1) uniform sampler2D uDepth;
#endif
layout(set = 0, binding = 2) uniform sampler2D uPrevFocus;

layout(location = 0) out float oFocus;

const float kSkyDepth = 0.9999999;
const float kSkyDistance = 50000.0;

float depthDistAt(vec2 p)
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

void main()
{
    float target = uFocusParam.y;
    int mode = int(uFocusParam.x + 0.5);
    if (mode == 1)
    {
        vec2 center = uViewport.xy + uViewport.zw * 0.5;
        float stepPx = max(2.0, min(uViewport.z, uViewport.w) * 0.015);
        float minDist = kSkyDistance;
        bool anyHit = false;
        for (int dy = -1; dy <= 1; ++dy)
        {
            for (int dx = -1; dx <= 1; ++dx)
            {
                float d = depthDistAt(center + vec2(float(dx), float(dy)) * stepPx);
                if (d < kSkyDistance)
                {
                    minDist = min(minDist, d);
                    anyHit = true;
                }
            }
        }
        target = anyHit ? minDist : kSkyDistance;
    }

    float prev = texelFetch(uPrevFocus, ivec2(0, 0), 0).r;
    if (uFocusParam.w > 0.5 || prev <= 0.0)
        oFocus = target;
    else
        oFocus = mix(prev, target, 1.0 - exp(-max(uFocusParam.z, 0.0) / 0.3));
}
