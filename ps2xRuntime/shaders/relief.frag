#version 450
// FEAT-RELIEF

layout(std140, set = 0, binding = 0) uniform ReliefUniforms {
    mat4 clipFromWorld;
    vec4 camPos;      // xyz = camera pos
    vec4 reliefParam; // x = depth, y = distance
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

    float mip = clamp(textureQueryLod(uHeightTex, inUv).x, 0.0, 8.0);
    float texSize = 256.0 / exp2(floor(mip + 0.5));
    float du = 1.0 / texSize;

    float layerF = float(inLayer);
    float h = texture(uHeightTex, vec3(inUv, layerF)).r;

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
            float worldTexelU = length(dPdu) / texSize;
            float worldTexelV = length(dPdv) / texSize;

            float hR = textureLod(uHeightTex, vec3(inUv + vec2(du, 0.0), layerF), mip).r;
            float hL = textureLod(uHeightTex, vec3(inUv - vec2(du, 0.0), layerF), mip).r;
            float hU = textureLod(uHeightTex, vec3(inUv + vec2(0.0, du), layerF), mip).r;
            float hD = textureLod(uHeightTex, vec3(inUv - vec2(0.0, du), layerF), mip).r;

            float dhdu = (hR - hL) * uRelief.reliefParam.x / max(2.0 * worldTexelU, 1e-4);
            float dhdv = (hU - hD) * uRelief.reliefParam.x / max(2.0 * worldTexelV, 1e-4);
            vec3 Npert = normalize(N - Tu * dhdu - Tv * dhdv);

            float maxDist = max(uRelief.reliefParam.y, 1.0);
            float distFade = 1.0 - smoothstep(maxDist * 0.7, maxDist, camDist);
            float angleFade = smoothstep(0.05, 0.25, clamp(dot(N, V), 0.0, 1.0));
            Nout = normalize(mix(N, Npert, distFade * angleFade));
        }
    }

    float hOut = max(h, 1.0 / 255.0);
    outRelief = vec4(Nout * 0.5 + 0.5, hOut);
}
