#version 450
// FEAT-RELIEF

layout(std140, set = 0, binding = 0) uniform ReliefUniforms {
    mat4 clipFromWorld;
    vec4 camPos;      // xyz = camera pos
    vec4 reliefParam; // x = depth, y = distance, z = smooth (FEAT-RELIEF2b), w = flat (FEAT-RELIEF2d)
} uRelief;

layout(set = 0, binding = 1) uniform sampler2DArray uHeightTex;

#ifdef ENH_MSAA
layout(set = 0, binding = 2) uniform sampler2DMS uDepth;
#else
layout(set = 0, binding = 2) uniform sampler2D uDepth;
#endif

layout(location = 0) in vec3 inWorldPos;
layout(location = 1) in vec2 inUv;
layout(location = 2) flat in uint inLayer;

layout(location = 0) out vec4 outRelief;
layout(location = 1) out vec4 outGeoNormal; // FEAT-RELIEF2

vec2 sampleHeightBSplineLod(vec2 uv, float layer, int mip) // FEAT-RELIEF2b FEAT-RELIEF2d
{
    float texSize = 256.0 / exp2(float(mip));
    float invTex = 1.0 / texSize;
    vec2 tc = uv * texSize - 0.5;
    vec2 f = fract(tc);
    vec2 i = floor(tc);

    vec2 f2 = f * f;
    vec2 f3 = f2 * f;
    vec2 omt = 1.0 - f;
    vec2 w0 = (omt * omt * omt) / 6.0;
    vec2 w1 = (4.0 - 6.0 * f2 + 3.0 * f3) / 6.0;
    vec2 w2 = (1.0 + 3.0 * f + 3.0 * f2 - 3.0 * f3) / 6.0;
    vec2 w3 = f3 / 6.0;

    vec2 g0 = w0 + w1;
    vec2 g1 = w2 + w3;
    vec2 h0 = (i - 0.5 + w1 / g0) * invTex;
    vec2 h1 = (i + 1.5 + w3 / g1) * invTex;

    float m = float(mip);
    vec2 s00 = textureLod(uHeightTex, vec3(h0.x, h0.y, layer), m).rg;
    vec2 s10 = textureLod(uHeightTex, vec3(h1.x, h0.y, layer), m).rg;
    vec2 s01 = textureLod(uHeightTex, vec3(h0.x, h1.y, layer), m).rg;
    vec2 s11 = textureLod(uHeightTex, vec3(h1.x, h1.y, layer), m).rg;
    return (s00 * g0.x + s10 * g1.x) * g0.y + (s01 * g0.x + s11 * g1.x) * g1.y;
}

vec2 sampleHeightBSpline(vec2 uv, float layer, float lod) // FEAT-RELIEF2b FEAT-RELIEF2d
{
    int mip0 = clamp(int(floor(lod)), 0, 8);
    int mip1 = min(mip0 + 1, 8);
    float t = fract(lod);
    vec2 v0 = sampleHeightBSplineLod(uv, layer, mip0);
    if (t <= 1e-4 || mip0 == mip1)
        return v0;
    vec2 v1 = sampleHeightBSplineLod(uv, layer, mip1);
    return mix(v0, v1, t);
}

void main()
{
    ivec2 ip = ivec2(gl_FragCoord.xy);
#ifdef ENH_MSAA
    float sceneDepth = texelFetch(uDepth, ip, 0).r;
#else
    float sceneDepth = texelFetch(uDepth, ip, 0).r;
#endif
    // Depth-proportional tolerance so far surfaces do not flicker or bleed through foreground
    float tol = max(2e-5, 1.5e-4 * (1.0 - sceneDepth));
    if (sceneDepth >= 0.999999 || abs(gl_FragCoord.z - sceneDepth) > tol)
        discard;

    vec3 dp1 = dFdx(inWorldPos);
    vec3 dp2 = dFdy(inWorldPos);
    vec3 N = cross(dp1, dp2);
    float nLen = length(N);
    if (nLen < 1e-8)
        discard;
    N /= nLen;

    vec3 toCam = uRelief.camPos.xyz - inWorldPos;
    float camDist = length(toCam);
    vec3 V = (camDist > 1e-5) ? (toCam / camDist) : vec3(0.0, 1.0, 0.0);
    if (dot(N, V) < 0.0)
        N = -N;

    float extraLod = max(uRelief.reliefParam.z, 0.0) * 0.6; // FEAT-RELIEF2c
    float lod = clamp(textureQueryLod(uHeightTex, inUv).x + extraLod, 0.0, 8.0); // FEAT-RELIEF2b FEAT-RELIEF2c
    float texSize = 256.0 / exp2(lod);
    float du = 1.0 / texSize;

    float layerF = float(inLayer);
    float flatBlend = clamp(uRelief.reliefParam.w, 0.0, 1.0); // FEAT-RELIEF2d
    vec2 hPair = sampleHeightBSpline(inUv, layerF, lod); // FEAT-RELIEF2b FEAT-RELIEF2d
    float h = mix(hPair.r, hPair.g, flatBlend);

    vec3 Nout = N;
    vec2 duv1 = dFdx(inUv);
    vec2 duv2 = dFdy(inUv);
    float det = duv1.x * duv2.y - duv1.y * duv2.x;
    if (abs(det) > 1e-10 && uRelief.reliefParam.x > 0.0)
    {
        vec3 dPdu = (dp1 * duv2.y - dp2 * duv1.y) / det;
        vec3 dPdv = (dp2 * duv1.x - dp1 * duv2.x) / det;
        vec3 tuRaw = dPdu - N * dot(N, dPdu);
        vec3 tvRaw = dPdv - N * dot(N, dPdv);
        float lenU = length(tuRaw);
        float lenV = length(tvRaw);
        if (lenU > 1e-6 && lenV > 1e-6)
        {
            vec3 Tu = tuRaw / lenU;
            vec3 Tv = tvRaw / lenV;
            float worldTexelU = length(dPdu) * du;
            float worldTexelV = length(dPdv) * du;

            vec2 pR = sampleHeightBSpline(inUv + vec2(du, 0.0), layerF, lod); // FEAT-RELIEF2b FEAT-RELIEF2d
            vec2 pL = sampleHeightBSpline(inUv - vec2(du, 0.0), layerF, lod);
            vec2 pU = sampleHeightBSpline(inUv + vec2(0.0, du), layerF, lod);
            vec2 pD = sampleHeightBSpline(inUv - vec2(0.0, du), layerF, lod);
            float hR = mix(pR.r, pR.g, flatBlend);
            float hL = mix(pL.r, pL.g, flatBlend);
            float hU = mix(pU.r, pU.g, flatBlend);
            float hD = mix(pD.r, pD.g, flatBlend);

            float slopeScale = (1.0 + 0.25 * extraLod) * uRelief.reliefParam.x; // FEAT-RELIEF2c
            float dhdu = (hR - hL) * slopeScale / max(2.0 * worldTexelU, 1e-4);
            float dhdv = (hU - hD) * slopeScale / max(2.0 * worldTexelV, 1e-4);
            vec3 Npert = normalize(N - Tu * dhdu - Tv * dhdv);

            float maxDist = max(uRelief.reliefParam.y, 1.0);
            float distFade = 1.0 - smoothstep(maxDist * 0.7, maxDist, camDist);
            float angleFade = smoothstep(0.05, 0.25, clamp(dot(N, V), 0.0, 1.0));
            Nout = normalize(mix(N, Npert, distFade * angleFade));
        }
    }

    float hOut = max(h, 1.0 / 255.0);
    outRelief = vec4(Nout * 0.5 + 0.5, hOut);
    outGeoNormal = vec4(N * 0.5 + 0.5, 1.0); // FEAT-RELIEF2
}
