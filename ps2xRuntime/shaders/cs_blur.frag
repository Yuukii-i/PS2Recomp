#version 450
// FEAT-T222: cutscene motion blur along the camera's movement + a little of the previous picture.
// Built twice: plain, and with ENH_MSAA for a multisampled depth image (sample 0).

layout(std140, set = 0, binding = 0) uniform CsBlurUniforms {
    mat4 uPrevFromCur; // (pixel x, pixel y, depth, 1) -> previous pixel, homogeneous
    vec4 uSky[3];      // columns: (pixel x, pixel y, 1) -> previous pixel; uSky[0].w: 1 if the camera moved
    vec4 uViewport;    // x, y, w, h in render-target pixels, top-left origin
    vec4 uTarget;      // w, h, 1/w, 1/h
    vec4 uParams;      // x = shutter (0..1), y = smooth (0..1), z = max velocity (px), w = history valid (0/1)
    vec4 uSpare;
};

layout(set = 0, binding = 1) uniform sampler2D uColor; // copy of the finished picture
#ifdef ENH_MSAA
layout(set = 0, binding = 2) uniform sampler2DMS uDepth;
#else
layout(set = 0, binding = 2) uniform sampler2D uDepth;
#endif
layout(set = 0, binding = 3) uniform sampler2D uHistory; // result of the previous new composition

layout(location = 0) out vec4 oColor;

const float kSkyDepth = 0.9999999; // cleared depth, as in fx_motion.frag
const int kSamples = 12;

float depthAt(vec2 p)
{
    ivec2 ip = ivec2(clamp(p, vec2(0.0), uTarget.xy - 1.0));
    return texelFetch(uDepth, ip, 0).r;
}

void main()
{
    vec2 p = gl_FragCoord.xy;
    vec4 cur = texelFetch(uColor, ivec2(p), 0);

    vec2 vpMin = max(uViewport.xy, vec2(0.0));
    vec2 vpMax = min(uViewport.xy + uViewport.zw, uTarget.xy);
    if (!(all(greaterThanEqual(p, vpMin)) && all(lessThan(p, vpMax))))
    {
        oColor = cur;
        return;
    }

    float depth = depthAt(p);
    vec3 rgb = cur.rgb;

    if (uSky[0].w > 0.5)
    {
        vec3 prev; // x * w, y * w, w
        if (depth >= kSkyDepth)
            prev = mat3(uSky[0].xyz, uSky[1].xyz, uSky[2].xyz) * vec3(p, 1.0);
        else
            prev = (uPrevFromCur * vec4(p, depth, 1.0)).xyw;
        vec2 vel = vec2(0.0);
        if (prev.z > 1e-6)
            vel = (prev.xy / prev.z - p) * uParams.x;
        float len = length(vel);
        if (len > uParams.z)
        {
            vel *= uParams.z / len;
            len = uParams.z;
        }
        if (len >= 0.5)
        {
            float noise = fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
            float centreNear = 1.0 - depth;
            vec3 sum = cur.rgb; // the centre sample is always kept
            float wsum = 1.0;
            for (int i = 0; i < kSamples; ++i)
            {
                float t = (float(i) + noise) / float(kSamples) - 0.5;
                vec2 sp = clamp(p + vel * t, vpMin + 0.5, vpMax - 0.5);
                float ds = depthAt(sp);
                if ((1.0 - ds) > 1.25 * centreNear + 1e-7) // clearly nearer than the centre: do not smear it over
                    continue;
                sum += texelFetch(uColor, ivec2(sp), 0).rgb;
                wsum += 1.0;
            }
            rgb = sum / wsum;
        }
    }

    if (uParams.w > 0.5)
        rgb = mix(rgb, texelFetch(uHistory, ivec2(p), 0).rgb, uParams.y);

    oColor = vec4(rgb, cur.a); // the game uses destination alpha: keep the current pixel's
}
