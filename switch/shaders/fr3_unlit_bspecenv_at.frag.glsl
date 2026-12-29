#version 460
/* Auto-transpiled from Ford Racing 3 bspecenv.pso (ps_2_0, alpha_test=1) */

layout(location = 0) in vec4 v0;
layout(location = 1) in vec4 v1;
layout(location = 2) in vec4 t0;
layout(location = 3) in vec4 t1;
layout(location = 4) in vec4 t2;
layout(location = 5) in vec4 t3;
layout(location = 6) in vec4 t4;
layout(location = 7) in float v_fog;

layout(location = 0) out vec4 out_color;

layout(binding = 0) uniform sampler2D s0;
layout(binding = 1) uniform sampler2D s1;
layout(binding = 2) uniform sampler2D s2;
layout(binding = 3) uniform sampler2D s3;

layout(std140, binding = 1) uniform PsConstants {
    vec4 c[32];
    vec4 u_fog_color;   /* rgb=fog color, w=fog_enable */
    vec4 u_alpha_test;  /* x=alpha_ref (0..1), y=alpha_func (0=off,1=GE,2=GT,3=LT,4=LE,5=NE), z=0, w=0 */
};

void main() {
    vec4 r0 = vec4(0.0);
    vec4 r1 = vec4(0.0);
    vec4 r2 = vec4(0.0);
    vec4 r3 = vec4(0.0);
    vec4 r4 = vec4(0.0);
    vec4 oC0 = vec4(0.0, 0.0, 0.0, 1.0);
    r1.xyzw = (vec4(normalize((t3.xyzw).xyz), 1.0));
    r0.xyzw = (vec4(normalize((t2.xyzw).xyz), 1.0));
    r2.w = clamp((vec4(dot((r1.xyzw).xyz, (r0.xyzw).xyz))).w, 0.0, 1.0);
    r3.x = (t4.xxxx * c[1].wwww).x;
    r2.w = (vec4(pow(max(abs((r2.wwww).x), 1e-6), (r3.xxxx).x))).w;
    r2.w = (r2.wwww + r2.wwww).w;
    r2.xyzw = (r2.wwww);
    r2.xyzw = (r2.xyzw * c[2].xyzw);
    r1.xyzw = (texture(s0, (t0.xyzw).xy));
    r3.xyzw = (texture(s2, (t1.xyzw).xy));
    r3.xyzw = (r3.xyzw * v1.xyzw);
    r1.xyzw = (r1.xyzw * v0.xyzw);
    r1.xyzw = (r1.xyzw + r3.xyzw);
    r1.w = (c[0].zzzz).w;
    r2.xyzw = (r1.xyzw + r2.xyzw);
    oC0.xyzw = (r2.xyzw);
    if (u_fog_color.w > 0.5) {
        oC0.rgb = mix(u_fog_color.rgb, oC0.rgb, clamp(v_fog, 0.0, 1.0));
    }
    int afunc = int(u_alpha_test.y + 0.5);
    if (afunc > 0 && afunc < 8) {
        float aref = u_alpha_test.x;
        bool kill_px = false;
        if (afunc == 1)      kill_px = true;
        else if (afunc == 2) kill_px = !(oC0.a <  aref - 0.0015);
        else if (afunc == 3) kill_px = !(abs(oC0.a - aref) <= 0.0020);
        else if (afunc == 4) kill_px = !(oC0.a <= aref + 0.0015);
        else if (afunc == 5) kill_px = !(oC0.a >  aref + 0.0015);
        else if (afunc == 6) kill_px = !(abs(oC0.a - aref) >  0.0020);
        else if (afunc == 7) kill_px = !(oC0.a >= aref - 0.0015);
        if (kill_px) {
            discard;
        }
    }
    out_color = oC0;
}
