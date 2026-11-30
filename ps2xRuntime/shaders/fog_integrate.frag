#version 450

// FEAT-VOLFOG FEAT-VOLFOG2: integrate froxel slices 0..k into rgb = in-scattering, a = transmittance.
layout(set = 0, binding = 0) uniform sampler2D uFogLight;
layout(set = 0, binding = 2) uniform sampler2D uFogLightNonHaze; // FEAT-VOLFOG2

layout(std140, set = 0, binding = 1) uniform FogIntegrateUniforms {
    mat4 uWorldFromNdc;
    mat4 uPrevClipFromWorld;
    mat4 uSunFromWorld;
    mat4 uFarFromWorld;
    vec4 uCamPos;       // xyz = camPos, w = range
    vec4 uPrevCamPos;
    vec4 uViewport;
    vec4 uSunDir;
    vec4 uScenery;
    vec4 uFarScenery;
    vec4 uFogvParam0;
    vec4 uFogvColor;
    vec4 uFogvSunCol;
    vec4 uLayer0;
    vec4 uLayer1;
    vec4 uExtra;
    vec4 uMistInfo;
    vec4 uMistDrift;
    vec4 uMistDrift2;
    vec4 uMistPosR[128];
    vec4 uMistColH[128];
    vec4 uMistDens[32];
    vec4 uLampInfo;
    vec4 uLampPosRadius[32];
    vec4 uLampColor[32];
};

layout(location = 0) out vec4 oVol;
layout(location = 1) out vec4 oVolNonHaze; // FEAT-VOLFOG2

const float kNear = 2.0;

void main()
{
    ivec2 pix = ivec2(gl_FragCoord.xy);
    int tx = pix.x / 160;
    int ty = pix.y / 90;
    int cx = pix.x - tx * 160;
    int cy = pix.y - ty * 90;
    int targetK = ty * 8 + tx;

    float zFar = max(uCamPos.w, 10.0);
    float ratio = zFar / kNear;

    vec3 accumRgb = vec3(0.0);
    float accumTrans = 1.0;
    vec3 accumNhRgb = vec3(0.0);
    float accumNhTrans = 1.0;
    for (int k = 0; k <= targetK; ++k)
    {
        int kx = k & 7;
        int ky = k >> 3;
        ivec2 tc = ivec2(kx * 160 + cx, ky * 90 + cy);
        float d0 = kNear * pow(ratio, float(k) / 64.0);
        float d1 = kNear * pow(ratio, float(k + 1) / 64.0);
        float ds = max(d1 - d0, 0.001);

        vec4 cell = texelFetch(uFogLight, tc, 0);
        float stepTrans = exp(-cell.a * ds);
        vec3 stepScat = (cell.a > 1e-6) ? (cell.rgb / cell.a) * (1.0 - stepTrans) : cell.rgb * ds;
        accumRgb += accumTrans * stepScat;
        accumTrans *= stepTrans;

        vec4 cellNh = texelFetch(uFogLightNonHaze, tc, 0);
        float nhTrans = exp(-cellNh.a * ds);
        vec3 nhScat = (cellNh.a > 1e-6) ? (cellNh.rgb / cellNh.a) * (1.0 - nhTrans) : cellNh.rgb * ds;
        accumNhRgb += accumNhTrans * nhScat;
        accumNhTrans *= nhTrans;
    }

    oVol = vec4(accumRgb, accumTrans);
    oVolNonHaze = vec4(accumNhRgb, accumNhTrans);
}
