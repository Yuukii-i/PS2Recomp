#version 450

// FIX-ATMO2: 5-level HDR bloom chain (mode 0: bright+downsample, 1: 13-tap downsample, 2: 3x3 tent upsample).
layout(set = 0, binding = 0) uniform sampler2D uSrc;

layout(push_constant) uniform PC {
    vec4 uClampUv;  // minU, minV, maxU, maxV (3D viewport rect clamped inside half-texel)
    vec4 uSrcTexel; // 1/srcW, 1/srcH, 1/dstW, 1/dstH
    vec4 uBloom;    // x=mode (0/1/2), y=threshold, z=knee, w=radius
} pc;

layout(location = 0) out vec4 oColor;

float luma(vec3 c)
{
    return dot(c, vec3(0.2126, 0.7152, 0.0722));
}

vec3 sampleSrc(vec2 uv)
{
    return textureLod(uSrc, clamp(uv, pc.uClampUv.xy, pc.uClampUv.zw), 0.0).rgb;
}

void main()
{
    vec2 uv = gl_FragCoord.xy * pc.uSrcTexel.zw;
    int mode = int(pc.uBloom.x + 0.5);

    if (mode == 2)
    {
        vec2 r = pc.uSrcTexel.xy * max(pc.uBloom.w, 0.0);
        vec3 col = (
            sampleSrc(uv + vec2(-r.x, -r.y)) * 1.0 +
            sampleSrc(uv + vec2( 0.0, -r.y)) * 2.0 +
            sampleSrc(uv + vec2( r.x, -r.y)) * 1.0 +
            sampleSrc(uv + vec2(-r.x,  0.0)) * 2.0 +
            sampleSrc(uv + vec2( 0.0,  0.0)) * 4.0 +
            sampleSrc(uv + vec2( r.x,  0.0)) * 2.0 +
            sampleSrc(uv + vec2(-r.x,  r.y)) * 1.0 +
            sampleSrc(uv + vec2( 0.0,  r.y)) * 2.0 +
            sampleSrc(uv + vec2( r.x,  r.y)) * 1.0
        ) / 16.0;
        oColor = vec4(col, 1.0);
        return;
    }

    vec2 t = pc.uSrcTexel.xy;
    vec3 a = sampleSrc(uv + vec2(-2.0, -2.0) * t);
    vec3 b = sampleSrc(uv + vec2( 0.0, -2.0) * t);
    vec3 c = sampleSrc(uv + vec2( 2.0, -2.0) * t);
    vec3 d = sampleSrc(uv + vec2(-1.0, -1.0) * t);
    vec3 e = sampleSrc(uv + vec2( 1.0, -1.0) * t);
    vec3 f = sampleSrc(uv + vec2(-2.0,  0.0) * t);
    vec3 g = sampleSrc(uv + vec2( 0.0,  0.0) * t);
    vec3 h = sampleSrc(uv + vec2( 2.0,  0.0) * t);
    vec3 i = sampleSrc(uv + vec2(-1.0,  1.0) * t);
    vec3 j = sampleSrc(uv + vec2( 1.0,  1.0) * t);
    vec3 k = sampleSrc(uv + vec2(-2.0,  2.0) * t);
    vec3 l = sampleSrc(uv + vec2( 0.0,  2.0) * t);
    vec3 m = sampleSrc(uv + vec2( 2.0,  2.0) * t);

    vec3 g0 = 0.25 * (d + e + i + j);
    vec3 g1 = 0.25 * (a + b + f + g);
    vec3 g2 = 0.25 * (b + c + g + h);
    vec3 g3 = 0.25 * (f + g + k + l);
    vec3 g4 = 0.25 * (g + h + l + m);

    if (mode == 0)
    {
        float k0 = 0.5   / (1.0 + luma(g0));
        float k1 = 0.125 / (1.0 + luma(g1));
        float k2 = 0.125 / (1.0 + luma(g2));
        float k3 = 0.125 / (1.0 + luma(g3));
        float k4 = 0.125 / (1.0 + luma(g4));
        vec3 col = (g0 * k0 + g1 * k1 + g2 * k2 + g3 * k3 + g4 * k4) / (k0 + k1 + k2 + k3 + k4);

        float lum = luma(col);
        float thresh = pc.uBloom.y;
        float knee = max(pc.uBloom.z, 0.0);
        float denom = max(1.0 - thresh, 0.05);
        float w = 0.0;
        if (knee <= 1e-5)
        {
            w = clamp((lum - thresh) / denom, 0.0, 1.0);
        }
        else
        {
            float rq = clamp(lum - thresh + knee, 0.0, 2.0 * knee);
            float soft = (rq * rq) / (4.0 * knee);
            w = (lum < thresh + knee) ? soft : (lum - thresh);
            w = clamp(w / denom, 0.0, 1.0);
        }
        oColor = vec4(col * w, 1.0);
        return;
    }

    vec3 col = g0 * 0.5 + (g1 + g2 + g3 + g4) * 0.125;
    oColor = vec4(col, 1.0);
}
