#version 450
// FEAT-T224: full-resolution composite of the cutscene softness. Does not read depth (one SPIR-V for plain and MSAA targets).

layout(std140, set = 0, binding = 0) uniform CsSoftUniforms {
    vec4 uDir;      // w = soft (0..1)
    vec4 uViewport; // x, y, w, h in render-target pixels, top-left origin
    vec4 uTarget;   // full-res w, h, 1/w, 1/h
    vec4 uHalf;     // half-res w, h, 1/w, 1/h
};

layout(set = 0, binding = 1) uniform sampler2D uPicture; // the picture, full res
layout(set = 0, binding = 2) uniform sampler2D uBlur;    // blurred, half res

layout(location = 0) out vec4 oColor;

void main()
{
    vec2 p = gl_FragCoord.xy;
    vec4 cur = texelFetch(uPicture, ivec2(p), 0);
    vec2 vpMin = max(uViewport.xy, vec2(0.0));
    vec2 vpMax = min(uViewport.xy + uViewport.zw, uTarget.xy);
    if (!(all(greaterThanEqual(p, vpMin)) && all(lessThan(p, vpMax))))
    {
        oColor = cur;
        return;
    }
    vec2 uvMin = vpMin * uTarget.zw + 0.5 * uHalf.zw;
    vec2 uvMax = max(uvMin, vpMax * uTarget.zw - 0.5 * uHalf.zw);
    vec3 blurred = texture(uBlur, clamp(p * uTarget.zw, uvMin, uvMax)).rgb;
    float amount = clamp(uDir.w * 1.5, 0.0, 0.9);
    oColor = vec4(mix(cur.rgb, blurred, amount), cur.a); // the game uses destination alpha: keep the current pixel's
}
