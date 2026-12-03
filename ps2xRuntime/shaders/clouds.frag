#version 450

// FEAT-T9: half-resolution volumetric clouds on sky pixels.
layout(set = 0, binding = 0) uniform sampler3D uCloudNoise;
#ifdef ENH_MSAA
layout(set = 0, binding = 1) uniform sampler2DMS uDepth;
#else
layout(set = 0, binding = 1) uniform sampler2D uDepth;
#endif

layout(std140, set = 0, binding = 2) uniform CloudUniforms {
    mat4 uWorldFromNdc;
    vec4 uCamPos;       // xyz = camPos, w = timeSec
    vec4 uViewport;     // x, y, width, height (full-res pixels)
    vec4 uTarget;       // fullW, fullH, halfW, halfH
    vec4 uSunDir;       // xyz = toward sun, w = valid (>0.5)
    vec4 uSunColor;     // rgb = sunColor, w = sunlight
    vec4 uCloudParam0;  // x = coverage, y = density, z = base, w = thickness
    vec4 uCloudParam1;  // x = speed, y = dirRad, z = softness, w = 0
    vec4 uCloudTint;    // rgb = tint, w = 0
    vec4 uSkyAmbient;   // rgb = sky ambient, w = 0
};

layout(location = 0) out vec4 oCloud;

const float kSkyDepth = 1.0 - 1e-6;
const int kCloudSteps = 16;

float sampleCloudDensity(vec3 pos, float y0, float invThick, vec3 windOff, float coverage, float softness, float density)
{
    float h = clamp((pos.y - y0) * invThick, 0.0, 1.0);
    float heightMask = smoothstep(0.0, 0.18, h) * (1.0 - smoothstep(0.55, 1.0, h));
    if (heightMask <= 0.001)
        return 0.0;

    vec3 uvw = pos * 0.00065 + windOff;
    vec4 n = texture(uCloudNoise, uvw);
    vec4 nDetail = texture(uCloudNoise, uvw * 2.7 + windOff * 0.45);
    float shape = n.r * 0.62 + n.g * 0.25 + nDetail.b * 0.13;
    float thresh = 1.0 - clamp(coverage, 0.0, 1.0);
    float soft = mix(0.03, 0.32, clamp(softness, 0.0, 1.0));
    float d = smoothstep(thresh - soft, thresh + soft, shape * heightMask);
    return d * density;
}

void main()
{
    vec2 halfPx = gl_FragCoord.xy;
    vec2 p = halfPx * 2.0;
    if (p.x < uViewport.x || p.y < uViewport.y ||
        p.x >= uViewport.x + uViewport.z || p.y >= uViewport.y + uViewport.w) {
        oCloud = vec4(0.0);
        return;
    }

    ivec2 ip = ivec2(clamp(p, vec2(0.0), uTarget.xy - vec2(1.0)));
    ivec2 ipMax = ivec2(uTarget.xy) - ivec2(1);
    float d0 = texelFetch(uDepth, ip, 0).r;
    float d1 = texelFetch(uDepth, min(ip + ivec2(1, 0), ipMax), 0).r;
    float d2 = texelFetch(uDepth, min(ip + ivec2(0, 1), ipMax), 0).r;
    float d3 = texelFetch(uDepth, min(ip + ivec2(1, 1), ipMax), 0).r;
    if (max(max(d0, d1), max(d2, d3)) < kSkyDepth) {
        oCloud = vec4(0.0);
        return;
    }

    vec2 ndc = (p - uViewport.xy) / uViewport.zw * 2.0 - 1.0;
    vec4 nearH = uWorldFromNdc * vec4(ndc, 0.0, 1.0);
    vec4 farH = uWorldFromNdc * vec4(ndc, 1.0, 1.0);
    if (abs(nearH.w) < 1e-20 || abs(farH.w) < 1e-20) {
        oCloud = vec4(0.0);
        return;
    }
    vec3 rd = normalize(farH.xyz / farH.w - nearH.xyz / nearH.w);
    if (rd.y <= 0.005) {
        oCloud = vec4(0.0);
        return;
    }

    float horizonFade = smoothstep(0.005, 0.16, rd.y);
    float y0 = uCloudParam0.z;
    float thick = max(uCloudParam0.w, 10.0);
    float y1 = y0 + thick;
    float tA = (y0 - uCamPos.y) / rd.y;
    float tB = (y1 - uCamPos.y) / rd.y;
    float tEnter = max(0.0, min(tA, tB));
    float tExit = min(16000.0, max(tA, tB));
    if (tExit <= tEnter) {
        oCloud = vec4(0.0);
        return;
    }

    float dt = (tExit - tEnter) / float(kCloudSteps);
    float jitter = fract(sin(dot(halfPx, vec2(12.9898, 78.233))) * 43758.5453);
    float t = tEnter + dt * jitter;

    float speed = uCloudParam1.x;
    float dirRad = uCloudParam1.y;
    vec3 windDir = vec3(cos(dirRad), 0.0, sin(dirRad));
    vec3 windOff = windDir * (uCamPos.w * speed * 0.00065);

    vec3 sunDir = (uSunDir.w > 0.5) ? normalize(uSunDir.xyz) : normalize(vec3(0.4, 0.8, 0.4));
    vec3 sunCol = uSunColor.rgb;
    float sunlight = uSunColor.w;
    float coverage = uCloudParam0.x;
    float density = uCloudParam0.y;
    float softness = uCloudParam1.z;
    float invThick = 1.0 / thick;

    float cosTheta = max(dot(rd, sunDir), 0.0);
    float silverPhase = 0.25 + 1.35 * pow(cosTheta, 6.0);

    vec3 accumRgb = vec3(0.0);
    float trans = 1.0;

    for (int i = 0; i < kCloudSteps; ++i) {
        vec3 pos = uCamPos.xyz + rd * t;
        float d = sampleCloudDensity(pos, y0, invThick, windOff, coverage, softness, density);
        if (d > 0.002) {
            float sunTau = 0.0;
            sunTau += sampleCloudDensity(pos + sunDir * (thick * 0.14), y0, invThick, windOff, coverage, softness, density);
            sunTau += sampleCloudDensity(pos + sunDir * (thick * 0.34), y0, invThick, windOff, coverage, softness, density);
            sunTau += sampleCloudDensity(pos + sunDir * (thick * 0.62), y0, invThick, windOff, coverage, softness, density);
            float lightTrans = exp(-sunTau * 1.45);
            float powder = 1.0 - exp(-d * 2.2);
            float directLight = mix(lightTrans, lightTrans * powder * 1.5, 0.5);

            float h = clamp((pos.y - y0) * invThick, 0.0, 1.0);
            vec3 ambient = uSkyAmbient.rgb * (0.48 + 0.52 * h);
            vec3 direct = sunCol * sunlight * directLight * silverPhase;
            vec3 stepCol = (ambient + direct) * uCloudTint.rgb;

            float stepTrans = exp(-d * dt * 0.0042);
            accumRgb += trans * stepCol * (1.0 - stepTrans);
            trans *= stepTrans;
            if (trans < 0.01)
                break;
        }
        t += dt;
    }

    float alpha = clamp((1.0 - trans) * horizonFade, 0.0, 1.0);
    oCloud = vec4(accumRgb * horizonFade, alpha);
}
