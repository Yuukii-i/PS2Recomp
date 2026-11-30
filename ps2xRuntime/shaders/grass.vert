#version 450
// FEAT-GRASS

layout(location = 0) in vec4 inPosH;      // xyz = world pos, w = height
layout(location = 1) in vec4 inNormYaw;   // xyz = surface normal, w = yaw
layout(location = 2) in vec4 inColorBend; // rgb = color, w = bend
layout(location = 3) in vec4 inPhasePad;  // x = phase

layout(push_constant) uniform Push {
    mat4 clipFromWorld;
    vec4 sunDir;     // xyz = toward sun, w = valid (>0.5)
    float widthScale;
} uPush;

layout(location = 0) out vec3 outColor;

void main()
{
    int seg = gl_VertexIndex / 2; // 0..5 (5 segments)
    float side = ((gl_VertexIndex & 1) == 0) ? -1.0 : 1.0;
    float t = float(seg) / 5.0;

    vec3 growDir = normalize(mix(normalize(inNormYaw.xyz), vec3(0.0, 1.0, 0.0), 0.5));
    vec3 ref = (abs(growDir.y) < 0.99) ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
    vec3 t0 = normalize(cross(ref, growDir));
    vec3 t1 = cross(growDir, t0);

    float cy = cos(inNormYaw.w);
    float sy = sin(inNormYaw.w);
    vec3 sideDir = t0 * cy + t1 * sy;
    vec3 leanDir = -t0 * sy + t1 * cy;

    float h = inPosH.w;
    vec3 center = inPosH.xyz + growDir * (h * t) + leanDir * (h * inColorBend.w * t * t);
    float w = h * 0.08 * uPush.widthScale * (1.0 - t * 0.92);
    vec3 worldPos = center + sideDir * (side * w * 0.5);

    gl_Position = uPush.clipFromWorld * vec4(worldPos, 1.0);

    float shade = mix(0.45, 1.15, t);
    if (uPush.sunDir.w > 0.5)
        shade *= 1.0 + 0.2 * dot(growDir, uPush.sunDir.xyz);
    outColor = inColorBend.rgb * shade;
}
