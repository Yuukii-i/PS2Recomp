#version 450

// FEAT-VOLFOG: integrate froxel slices 0..k into rgb = in-scattering, a = transmittance.
layout(set = 0, binding = 0) uniform sampler2D uFogLight;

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
};

layout(location = 0) out vec4 oVol;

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
    for (int k = 0; k <= targetK; ++k)
    {
        int kx = k & 7;
        int ky = k >> 3;
        vec4 cell = texelFetch(uFogLight, ivec2(kx * 160 + cx, ky * 90 + cy), 0);
        float d0 = kNear * pow(ratio, float(k) / 64.0);
        float d1 = kNear * pow(ratio, float(k + 1) / 64.0);
        float ds = max(d1 - d0, 0.001);
        float stepTrans = exp(-cell.a * ds);
        vec3 stepScat = (cell.a > 1e-6) ? (cell.rgb / cell.a) * (1.0 - stepTrans) : cell.rgb * ds;
        accumRgb += accumTrans * stepScat;
        accumTrans *= stepTrans;
    }

    oVol = vec4(accumRgb, accumTrans);
}
