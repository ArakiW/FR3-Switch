#version 460
/* Auto-transpiled from Ford Racing 3 bspecenv.vso (vs_1_1) */

layout(std140, binding = 0) uniform VsConstants {
    vec4 c[96];
    vec4 u_vs_misc; /* x=flip_y (-1 for D3D9), y=pretransformed_2d, z=inv_w, w=inv_h */
};

layout(location = 0) in vec4 v0; /* position0 */
layout(location = 3) in vec4 v3; /* normal0 */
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
    vec4 r2 = vec4(0.0);
    vec4 r3 = vec4(0.0);
    vec4 r4 = vec4(0.0);
    vec4 r5 = vec4(0.0);
    vec4 r6 = vec4(0.0);
    vec4 r7 = vec4(0.0);
    vec4 r8 = vec4(0.0);
    r0.xyzw = (vec4(dot(v0.xyzw, c[3]), dot(v0.xyzw, c[4]), dot(v0.xyzw, c[5]), dot(v0.xyzw, c[6])));
    oPos.xyzw = (r0.xyzw);
    r1.x = (fma(r0.zzzz, c[2].xxxx, c[2].yyyy)).x;
    oFog_v = (max(r1.xxxx, c[2].wwww)).x;
    oT0_v.xyzw = (v7.xyzw);
    r1.x = (vec4(dot((v3.xyzz).xyz, ((-(c[12].xyzz))).xyz))).x;
    r1.xyzw = (c[11].xyzw * r1.xxxx);
    r1.xyzw = (max(r1.xyzw, c[0].xxxx));
    r1.xyzw = (r1.xyzw + c[16].xyzw);
    oD0_v.xyz = (r1.xyzw * c[14].xyzw).xyz;
    r0.xyzw = ((-(c[13].xyzw)) + (-(v0.xyzw)));
    r4.x = (vec4(dot((r0.xyzz).xyz, (r0.xyzz).xyz))).x;
    r5.x = (vec4(inversesqrt(max(abs((r4.xxxx).x), 1e-20)))).x;
    r3.xyz = (r0.xyzz * r5.xxxx).xyz;
    r1.x = (vec4(dot((v3.xyzz).xyz, (r3.xyzz).xyz))).x;
    r1.x = (max(r1.xxxx, c[0].xxxx)).x;
    r1.x = (c[0].wwww + (-(r1.xxxx))).x;
    r1.y = (r1.xxxx * r1.xxxx).y;
    r1.y = (r1.yyyy * r1.yyyy).y;
    r1.x = (r1.xxxx * r1.yyyy).x;
    r1.x = (fma(r1.xxxx, c[15].wwww, c[15].zzzz)).x;
    r1.y = (v3.yyyy + c[1].xxxx).y;
    r1.y = (min(r1.yyyy, c[1].xxxx)).y;
    oD1_v.xyzw = (r1.xxxx * r1.yyyy);
    r5.xyzw = ((-(c[12].xyzz)) + r3.xyzz);
    r2.x = (vec4(dot((r5.xyzz).xyz, (r5.xyzz).xyz))).x;
    r4.xyzw = (vec4(inversesqrt(max(abs((r2.xxxx).x), 1e-20))));
    r5.xyz = (r5.xyzz * r4.xyzz).xyz;
    r6.x = (vec4(dot((v3.xyzz).xyz, ((-(r3.xyzz))).xyz))).x;
    r6.x = (r6.xxxx * (-(c[1].zzzz))).x;
    r7.xyz = (fma(v3.xyzz, r6.xxxx, (-(r3.xyzz)))).xyz;
    r6.z = (vec4(dot((c[9].xyzw).xyz, (r7.xyzw).xyz))).z;
    r6.x = (vec4(dot((c[7].xyzw).xyz, (r7.xyzw).xyz))).x;
    r6.y = (vec4(dot((c[8].xyzw).xyz, (r7.xyzw).xyz))).y;
    r6.z = (max(r6.zzzz, (-(r6.zzzz)))).z;
    r8.xyz = ((-(c[0].xxww)) + (-(r6.xyzz))).xyz;
    r8.z = (vec4(1.0 / ((r8.zzzz).x))).z;
    r8.xy = (r8.xyyy * r8.zzzz).xy;
    oT2_v.x = (fma(r8.xxxx, c[1].yyyy, c[1].yyyy)).x;
    oT2_v.y = (fma(r8.yyyy, (-(c[1].yyyy)), c[1].yyyy)).y;
    r2.x = (vec4(dot((v3.xyzw).xyz, (r5.xyzw).xyz))).x;
    r2.x = (vec4(log2(max(abs((r2.xxxx).x), 1e-20)))).x;
    r2.x = (r2.xxxx * c[15].xxxx).x;
    r2.x = (vec4(exp2((r2.xxxx).x))).x;
    r2.x = (r2.xxxx + r2.xxxx).x;
    r2.x = (r2.xxxx + r2.xxxx).x;
    oD1_v.w = (r2.xxxx).w;
    oD0_v.w = (r2.xxxx).w;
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
