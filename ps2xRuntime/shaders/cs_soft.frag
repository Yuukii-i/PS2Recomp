#version 450
// FEAT-T224: one separable Gaussian pass (13 taps over +-2.5 sigma) for the cutscene softness.
// Linear sampling; the destination is half resolution, so the horizontal pass also downsamples.

layout(std140, set = 0, binding = 0) uniform CsSoftUniforms {
    vec4 uDir;      // xy = direction (full-res pixels), z = sigma (full-res pixels), w = soft (0..1)
    vec4 uViewport; // x, y, w, h in render-target pixels, top-left origin
    vec4 uTarget;   // full-res w, h, 1/w, 1/h
    vec4 uHalf;     // half-res w, h, 1/w, 1/h
};

layout(set = 0, binding = 1) uniform sampler2D uSrc;

layout(location = 0) out vec4 oColor;

void main()
{
    vec2 uv0 = gl_FragCoord.xy * uHalf.zw; // centre of this half-res pixel
    vec2 vpMin = max(uViewport.xy, vec2(0.0));
    vec2 vpMax = min(uViewport.xy + uViewport.zw, uTarget.xy);
    vec2 uvMin = vpMin * uTarget.zw + 0.5 * uHalf.zw;
    vec2 uvMax = max(uvMin, vpMax * uTarget.zw - 0.5 * uHalf.zw);
    vec2 stepUv = uDir.xy * uTarget.zw * uDir.z; // one sigma in UV

    vec3 sum = vec3(0.0);
    float wsum = 0.0;
    for (int i = 0; i < 13; ++i)
    {
        float t = (float(i) - 6.0) / 6.0 * 2.5;
        float w = exp(-0.5 * t * t);
        sum += texture(uSrc, clamp(uv0 + stepUv * t, uvMin, uvMax)).rgb * w;
        wsum += w;
    }
    oColor = vec4(sum / wsum, 1.0);
}
