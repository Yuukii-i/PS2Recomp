#version 450
// FEAT-DOF1: small smoothing pass to remove sampling gaps at large radius

layout(std140, set = 0, binding = 0) uniform DofUniforms {
    mat4 uWorldFromNdc;
    vec4 uCamRowW;
    vec4 uViewport;
    vec4 uTarget;
    vec4 uHalfTarget;
    vec4 uParams;
    vec4 uFocusParam;
    vec4 uExtra;      // x = highlights
};

layout(set = 0, binding = 1) uniform sampler2D uGatherTex;

layout(location = 0) out vec4 oSmooth;

void main()
{
    vec2 p = gl_FragCoord.xy;
    vec2 vpMin = max(uViewport.xy, vec2(0.0)) * 0.5;
    vec2 vpMax = min(uViewport.xy + uViewport.zw, uTarget.xy) * 0.5 - 1.0;
    vpMax = max(vpMin, vpMax);

    vec4 center = texelFetch(uGatherTex, ivec2(clamp(p, vpMin, vpMax)), 0);
    vec3 sum = vec3(0.0);
    float wSum = 0.0;
    for (int dy = -1; dy <= 1; ++dy)
    {
        for (int dx = -1; dx <= 1; ++dx)
        {
            vec2 q = clamp(p + vec2(float(dx), float(dy)), vpMin, vpMax);
            vec4 s = texelFetch(uGatherTex, ivec2(q), 0);
            float kw = (dx == 0 && dy == 0) ? 4.0 : ((dx == 0 || dy == 0) ? 2.0 : 1.0);
            float cocW = exp(-abs(s.a - center.a) * 6.0);
            float w = kw * cocW;
            sum += s.rgb * w;
            wSum += w;
        }
    }
    oSmooth = vec4((wSum > 1e-5) ? (sum / wSum) : center.rgb, center.a);
}
