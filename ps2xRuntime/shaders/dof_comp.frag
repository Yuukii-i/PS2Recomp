#version 450
// FEAT-DOF1: full-res composite & Focus debug view (9)

layout(std140, set = 0, binding = 0) uniform DofUniforms {
    mat4 uWorldFromNdc;
    vec4 uCamRowW;
    vec4 uViewport;
    vec4 uTarget;
    vec4 uHalfTarget;
    vec4 uParams;     // x = strength, y = focus, z = range, w = blur (%)
    vec4 uFocusParam;
    vec4 uExtra;      // x = highlights, y = debugFocus (0/1)
};

layout(set = 0, binding = 1) uniform sampler2D uColor;
#ifdef ENH_MSAA
layout(set = 0, binding = 2) uniform sampler2DMS uDepth;
#else
layout(set = 0, binding = 2) uniform sampler2D uDepth;
#endif
layout(set = 0, binding = 3) uniform sampler2D uFocusTex;
layout(set = 0, binding = 4) uniform sampler2D uBlurTex;

layout(location = 0) out vec4 oColor;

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
    vec2 p = gl_FragCoord.xy;
    vec4 sharp = texelFetch(uColor, ivec2(p), 0);

    vec2 vpMin = max(uViewport.xy, vec2(0.0));
    vec2 vpMax = min(uViewport.xy + uViewport.zw, uTarget.xy);
    if (!(all(greaterThanEqual(p, vpMin)) && all(lessThan(p, vpMax))))
    {
        oColor = sharp;
        return;
    }

    float focus = texelFetch(uFocusTex, ivec2(0, 0), 0).r;
    float d = distAt(p);
    float coc = signedCoc(d, focus);

    if (uExtra.y > 0.5)
    {
        vec3 outRgb = sharp.rgb;
        if (coc < -0.02)
            outRgb = mix(sharp.rgb, vec3(1.0, 0.15, 0.15), clamp(-coc, 0.0, 1.0) * 0.75);
        else if (coc > 0.02)
            outRgb = mix(sharp.rgb, vec3(0.15, 0.4, 1.0), clamp(coc, 0.0, 1.0) * 0.75);
        oColor = vec4(outRgb, 1.0);
        return;
    }

    float maxBlurPx = max(uParams.w * 0.01 * uViewport.w, 0.0);
    float radiusPx = abs(coc) * maxBlurPx;
    float blend = smoothstep(0.5, 2.0, radiusPx);
    vec2 uvMin = vpMin * uTarget.zw + 0.5 * uHalfTarget.zw;
    vec2 uvMax = max(uvMin, vpMax * uTarget.zw - 0.5 * uHalfTarget.zw);
    vec3 blurred = texture(uBlurTex, clamp(p * uTarget.zw, uvMin, uvMax)).rgb;
    oColor = vec4(mix(sharp.rgb, blurred, blend), 1.0);
}
