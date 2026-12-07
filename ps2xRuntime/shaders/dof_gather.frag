#version 450
// FEAT-DOF1: golden-angle 48-tap disc gather at half resolution

layout(std140, set = 0, binding = 0) uniform DofUniforms {
    mat4 uWorldFromNdc;
    vec4 uCamRowW;
    vec4 uViewport;
    vec4 uTarget;
    vec4 uHalfTarget;
    vec4 uParams;     // x = strength, y = focus, z = range, w = blur (%)
    vec4 uFocusParam;
    vec4 uExtra;      // x = highlights
};

layout(set = 0, binding = 1) uniform sampler2D uHalfTex;

layout(location = 0) out vec4 oGather;

void main()
{
    vec2 p = gl_FragCoord.xy;
    vec4 center = texelFetch(uHalfTex, ivec2(clamp(p, vec2(0.0), uHalfTarget.xy - 1.0)), 0);
    float halfMaxRadius = max(uParams.w * 0.01 * uViewport.w * 0.5, 0.0);
    if (halfMaxRadius < 0.25)
    {
        oGather = center;
        return;
    }

    vec2 vpMinUv = max(uViewport.xy, vec2(0.0)) * uTarget.zw + 0.5 * uHalfTarget.zw;
    vec2 vpMaxUv = min(uViewport.xy + uViewport.zw, uTarget.xy) * uTarget.zw - 0.5 * uHalfTarget.zw;
    vpMaxUv = max(vpMinUv, vpMaxUv);

    float centerCoc = center.a;
    vec3 sumRgb = center.rgb * 0.05;
    float sumW = 0.05;

    const int kTaps = 48;
    const float kGoldenAngle = 2.39996323;
    for (int i = 0; i < kTaps; ++i)
    {
        float rNorm = sqrt((float(i) + 0.5) / float(kTaps));
        float ang = float(i) * kGoldenAngle;
        vec2 offPx = vec2(cos(ang), sin(ang)) * (rNorm * halfMaxRadius);
        vec2 uv = clamp((p + offPx) * uHalfTarget.zw, vpMinUv, vpMaxUv);
        vec4 s = texture(uHalfTex, uv);

        float sampleCoc = s.a;
        // Samples farther than the centre pixel are limited to the centre's CoC
        float effCoc = (sampleCoc > centerCoc && sampleCoc > 0.0) ? max(centerCoc, 0.0) : sampleCoc;
        float sampleDist = rNorm * halfMaxRadius;
        float effRad = abs(effCoc) * halfMaxRadius;
        float reach = smoothstep(sampleDist - 1.0, sampleDist + 0.5, effRad);
        if (reach > 0.0)
        {
            float lum = dot(s.rgb, vec3(0.2126, 0.7152, 0.0722));
            float hiW = 1.0 + uExtra.x * smoothstep(0.6, 1.5, lum) * 4.0;
            float w = reach * hiW;
            sumRgb += s.rgb * w;
            sumW += w;
        }
    }

    oGather = vec4(sumRgb / sumW, centerCoc);
}
