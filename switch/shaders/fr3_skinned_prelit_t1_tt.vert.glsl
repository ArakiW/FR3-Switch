#version 460
/* Auto-transpiled from Ford Racing 3 t1_tt.vso (vs_1_1) */

layout(std140, binding = 0) uniform VsConstants {
    vec4 c[96];
    vec4 u_vs_misc; /* x=flip_y (-1 for D3D9), y=pretransformed_2d, z=inv_w, w=inv_h */
};

layout(location = 0) in vec4 v0; /* position0 */
layout(location = 1) in vec4 v1; /* blendweight0 */
layout(location = 2) in vec4 v2; /* blendindices0 */
layout(location = 5) in vec4 v5; /* color0 */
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
    int a0x = 0;
    vec4 v5_rgba = v5.bgra;
    vec4 r1 = vec4(0.0);
    vec4 r2 = vec4(0.0);
    vec4 r4 = vec4(0.0);
    r1.xyzw = (v2.xyzw * c[0].wwww);
    a0x = int(floor((r1.xxxx).x + 0.5));
    r2.xyz = (vec4(dot(v0.xyzw, c[clamp(32 + a0x, 0, 95)]), dot(v0.xyzw, c[clamp(33 + a0x, 0, 95)]), dot(v0.xyzw, c[clamp(34 + a0x, 0, 95)]), 0.0)).xyz;
    r4.xyz = (r2.xyzz * v1.xxxx).xyz;
    a0x = int(floor((r1.yyyy).x + 0.5));
    r2.xyz = (vec4(dot(v0.xyzw, c[clamp(32 + a0x, 0, 95)]), dot(v0.xyzw, c[clamp(33 + a0x, 0, 95)]), dot(v0.xyzw, c[clamp(34 + a0x, 0, 95)]), 0.0)).xyz;
    r4.xyz = (fma(r2.xyzz, v1.yyyy, r4.xyzw)).xyz;
    a0x = int(floor((r1.zzzz).x + 0.5));
    r2.xyz = (vec4(dot(v0.xyzw, c[clamp(32 + a0x, 0, 95)]), dot(v0.xyzw, c[clamp(33 + a0x, 0, 95)]), dot(v0.xyzw, c[clamp(34 + a0x, 0, 95)]), 0.0)).xyz;
    r4.xyz = (fma(r2.xyzz, v1.zzzz, r4.xyzw)).xyz;
    a0x = int(floor((r1.wwww).x + 0.5));
    r2.xyz = (vec4(dot(v0.xyzw, c[clamp(32 + a0x, 0, 95)]), dot(v0.xyzw, c[clamp(33 + a0x, 0, 95)]), dot(v0.xyzw, c[clamp(34 + a0x, 0, 95)]), 0.0)).xyz;
    r4.xyz = (fma(r2.xyzz, v1.wwww, r4.xyzw)).xyz;
    r4.w = (c[0].wwww).w;
    r1.xyzw = (vec4(dot(r4.xyzw, c[3]), dot(r4.xyzw, c[4]), dot(r4.xyzw, c[5]), dot(r4.xyzw, c[6])));
    oPos.xyzw = (r1.xyzw);
    r2.x = (fma(r1.zzzz, c[2].xxxx, c[2].yyyy)).x;
    oFog_v = (max(r2.xxxx, c[2].wwww)).x;
    r2.xyzw = (v7.xyzw);
    r2.z = (c[1].xxxx).z;
    oT0_v.x = (vec4(dot(c[24].xyzw, r2.xyzw))).x;
    oT0_v.y = (vec4(dot(c[25].xyzw, r2.xyzw))).y;
    oD0_v.xyzw = (v5_rgba.xyzw);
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
