#version 460
/* Auto-transpiled from Ford Racing 3 spec.vso (vs_1_1) */

layout(std140, binding = 0) uniform VsConstants {
    vec4 c[96];
    vec4 u_vs_misc; /* x=flip_y (-1 for D3D9), y=pretransformed_2d, z=inv_w, w=inv_h */
};

layout(location = 0) in vec4 v0; /* position0 */
layout(location = 3) in vec4 v3; /* normal0 */
layout(location = 7) in vec4 v7; /* texcoord0 */
layout(location = 8) in vec4 v8; /* tangent0 */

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
    vec4 r8 = vec4(0.0);
    vec4 r11 = vec4(0.0);
    const vec4 dc19 = vec4(0, 0.5, 1, 1);
    const vec4 dc20 = vec4(0.5, 0.5, 0.5, 0.5);
    r5.xyzw = (vec4(dot(v0.xyzw, c[3]), dot(v0.xyzw, c[4]), dot(v0.xyzw, c[5]), dot(v0.xyzw, c[6])));
    oPos.xyzw = (r5.xyzw);
    r0.xyz = (vec4(dot((v8.xyzw).xyz, (c[7]).xyz), dot((v8.xyzw).xyz, (c[8]).xyz), dot((v8.xyzw).xyz, (c[9]).xyz), 0.0)).xyz;
    r1.xyz = (vec4(dot((v3.xyzw).xyz, (c[7]).xyz), dot((v3.xyzw).xyz, (c[8]).xyz), dot((v3.xyzw).xyz, (c[9]).xyz), 0.0)).xyz;
    r0.w = (dc19.zzzz).w;
    r1.w = (dc19.zzzz).w;
    r3.xyzw = (r1.zxyw * r0.yzxw);
    r4.xyzw = (fma(r1.yzxw, r0.zxyw, (-(r3.xyzw))));
    r6.xyzw = (c[13].xyzw);
    r11.x = (vec4(dot((r6.xyzz).xyz, (r6.xyzz).xyz))).x;
    r11.xyz = (vec4(inversesqrt(max(abs((r11.xxxx).x), 1e-20)))).xyz;
    r2.xyz = (r6.xyzz * r11.xyzz).xyz;
    r2.xyz = (r2.xyzz + (-(c[16].xyzw))).xyz;
    r11.x = (vec4(dot((r2.xyzz).xyz, (r2.xyzz).xyz))).x;
    r11.xyz = (vec4(inversesqrt(max(abs((r11.xxxx).x), 1e-20)))).xyz;
    r2.xyz = (r2.xyzz * r11.xyzz).xyz;
    r8.x = (vec4(dot((r3.xyzw).xyz, (r2.xyzw).xyz))).x;
    r8.y = (vec4(dot((r4.xyzw).xyz, (r2.xyzw).xyz))).y;
    r8.z = (vec4(dot((r5.xyzw).xyz, (r2.xyzw).xyz))).z;
    oD1_v.xyz = (fma(r8.xyzz, dc20.xyzw, dc20.xyzw)).xyz;
    r5.x = (vec4(dot((r0.xyzw).xyz, ((-(c[12].xyzw))).xyz))).x;
    r5.y = (vec4(dot((r4.xyzw).xyz, ((-(c[12].xyzw))).xyz))).y;
    r5.z = (vec4(dot((r1.xyzw).xyz, ((-(c[12].xyzw))).xyz))).z;
    r6.xyz = (fma(r5.xyzz, dc20.xyzw, dc20.xyzw)).xyz;
    oD0_v.xyz = (r6.xyzz).xyz;
    oT0_v.xy = (v7.xyyy).xy;
    oT1_v.xy = (v7.xyyy).xy;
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
