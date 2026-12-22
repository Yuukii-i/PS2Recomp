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
    vec4 uExtra;      // x = highlights, y = debugFocus (0/1), z = hybrid (0/1), w = debugWeight (0/1) // FIX-T191 // FIX-T194
    vec4 uHybridInfo; // FIX-T191: x = opCount, w = zLessEqual (0/1) // FIX-T196 // FIX-T223
    vec4 uHybridOps[33]; // FIX-T196 // FIX-T223: x = depth, y = val, z = always (0/1), w = kind (0=MASK, 1=C44, 2=FIX)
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

float hybridWeight(vec2 p) // FIX-T191 // FIX-T194
{
    ivec2 ip = ivec2(clamp(p, vec2(0.0), uTarget.xy - 1.0));
    float sceneDepth = texelFetch(uDepth, ip, 0).r;
    bool zLessEq = (uHybridInfo.w > 0.5);
    int opN = int(uHybridInfo.x + 0.5);
    float A = 0.0;
    float w = 0.0;
    for (int i = 0; i < 33; ++i) // FIX-T223: op-order version, as in dof_comp.frag
    {
        if (i >= opN)
            break;
        vec4 op = uHybridOps[i];
        int kind = int(op.w + 0.5);
        if (kind == 0)
        {
            bool pass = (op.z > 0.5) || (zLessEq ? (op.x <= sceneDepth) : (op.x >= sceneDepth));
            if (pass)
                A = clamp(op.y, 0.0, 1.0);
        }
        else if (kind == 1)
        {
            w = 1.0 - (1.0 - w) * (1.0 - A);
        }
        else
        {
            bool pass = (op.z > 0.5) || (zLessEq ? (op.x <= sceneDepth) : (op.x >= sceneDepth));
            if (pass)
                w = 1.0 - (1.0 - w) * (1.0 - clamp(op.y, 0.0, 1.0));
        }
    }
    return clamp(w, 0.0, 1.0);
}

void main()
{
    bool hybrid = (uExtra.z > 0.5); // FIX-T191
    float focus = hybrid ? 0.0 : texelFetch(uFocusTex, ivec2(0, 0), 0).r;
    vec2 baseP = floor(gl_FragCoord.xy) * 2.0 + 0.5;
    vec2 vpMin = max(uViewport.xy, vec2(0.0));
    vec2 vpMax = min(uViewport.xy + uViewport.zw, uTarget.xy);

    vec3 colSum = vec3(0.0);
    float cnt = 0.0;
    float minDist = kSkyDistance;
    float maxHybridW = 0.0; // FIX-T191
    for (int dy = 0; dy < 2; ++dy)
    {
        for (int dx = 0; dx < 2; ++dx)
        {
            vec2 q = baseP + vec2(float(dx), float(dy));
            if (all(greaterThanEqual(q, vpMin)) && all(lessThan(q, vpMax)))
            {
                colSum += texelFetch(uColor, ivec2(q), 0).rgb;
                if (hybrid) // FIX-T191
                    maxHybridW = max(maxHybridW, hybridWeight(q));
                else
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
    oHalf = vec4(colSum / cnt, hybrid ? maxHybridW : signedCoc(minDist, focus)); // FIX-T191
}
