#version 460
/* Auto-transpiled from Ford Racing 3 shadow.vso (vs_1_1) */

layout(std140, binding = 0) uniform VsConstants {
    vec4 c[96];
    vec4 u_vs_misc; /* x=flip_y (-1 for D3D9), y=pretransformed_2d, z=inv_w, w=inv_h */
};

layout(location = 0) in vec4 v0; /* position0 */
layout(location = 7) in vec4 v7; /* texcoord0 */

layout(location = 0) out vec4 oD0;
layout(location = 1) out vec4 oD1;
layout(location = 2) out vec4 oT0;
layout(location = 3) out vec4 oT1;
layout(location = 4) out vec4 oT2;
layout(location = 5) out vec4 oT3;
layout(location = 6) out vec4 oT4;
layout(location = 7) out float oFog;

void main() {
    vec4 oPos = vec4(0.0, 0.0, 0.0, 1.0);
    vec4 oD0_v = vec4(1.0);
    vec4 oD1_v = vec4(0.0);
    vec4 oT0_v = vec4(0.0);
    vec4 oT1_v = vec4(0.0);
    vec4 oT2_v = vec4(0.0);
    vec4 oT3_v = vec4(0.0);
    vec4 oT4_v = vec4(0.0);
    float oFog_v = 1.0;
    vec4 r0 = vec4(0.0);
    vec4 r1 = vec4(0.0);
    vec4 r10 = vec4(0.0);
    r1.xyz = (c[12].xyzz * v0.yyyy).xyz;
    r0.xyz = (v0.xyzz + r1.xyzz).xyz;
    r0.xz = (r0.xzzz * c[14].xxxx).xz;
    r0.y = (c[0].xxxx).y;
    r0.w = (v0.wwww).w;
    r1.x = (vec4(dot(c[7].xyzw, r0.xyzw))).x;
    r1.y = (vec4(dot(c[8].xyzw, r0.xyzw))).y;
    r1.z = (vec4(dot(c[9].xyzw, r0.xyzw))).z;
    r1.w = (vec4(dot(c[10].xyzw, r0.xyzw))).w;
    oPos.x = (vec4(dot(c[3].xyzw, r1.xyzw))).x;
    oPos.y = (vec4(dot(c[4].xyzw, r1.xyzw))).y;
    r10.z = (vec4(dot(c[5].xyzw, r1.xyzw))).z;
    oPos.z = (r10.zzzz).z;
    oPos.w = (vec4(dot(c[6].xyzw, r1.xyzw))).w;
    oD0_v.xyzw = (c[14].wwww);
    oT0_v.xy = (v7.xyyy).xy;
    if (u_vs_misc.y > 0.5) {
        /* pretransformed screen-space shader (pretrans.vso) */
        gl_Position = vec4(oPos.x * u_vs_misc.z * 2.0 - 1.0, 1.0 - oPos.y * u_vs_misc.w * 2.0, oPos.z, 1.0);
    } else {
        gl_Position = vec4(oPos.x, oPos.y * u_vs_misc.x, oPos.z, oPos.w);
    }
    oD0 = oD0_v;
    oD1 = oD1_v;
    oT0 = oT0_v;
    oT1 = oT1_v;
    oT2 = oT2_v;
    oT3 = oT3_v;
    oT4 = oT4_v;
    oFog = clamp(oFog_v, 0.0, 1.0);
}
