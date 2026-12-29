#version 460
/* Fixed-Function 3D/2D Fragment Shader (AlphaTest variant with full D3DCMPFUNC discard)
 * Implements exact D3D9 4-stage Texture Stage State (ColorOp + AlphaOp + Projected UV)
 * used by Ford Racing 3.
 */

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

layout(std140, binding = 1) uniform FfpPsConstants {
    vec4 u_color_ops;   /* x=s0, y=s1, z=s2, w=s3 */
    vec4 u_alpha_ops;   /* x=s0, y=s1, z=s2, w=s3 */
    vec4 u_stage_arg2;  /* x=s0_base_is_tfactor, y=s1_arg2, z=s2_arg2, w=s3_arg2 */
    vec4 u_stage_proj;  /* x=s0_proj, y=s1_proj, z=s2_proj, w=s3_proj */
    vec4 u_tfactor;
    vec4 u_fog_color;   /* rgb=fog, w=fog_enable */
    vec4 u_alpha_test;  /* x=alpha_ref, y=alpha_func (D3DCMPFUNC 1..8) */
    vec4 u_pad;
};

vec4 selectArg(float mode, vec4 cur) {
    if (mode > 2.5) return v0;
    if (mode > 1.5) return v1;
    if (mode > 0.5) return u_tfactor;
    return cur;
}

vec4 applyStage(vec4 c, vec4 tx, float cop, float aop, float arg2_mode) {
    vec4 a2 = selectArg(arg2_mode, c);
    vec4 res = c;

    if (cop > 8.5) {
        res.rgb = mix(a2.rgb, tx.rgb, c.rgb);
    } else if (cop > 7.5) {
        res.rgb = clamp(c.rgb + tx.rgb * a2.rgb, 0.0, 1.0);
    } else if (cop > 6.5) {
        res.rgb = mix(c.rgb, tx.rgb, tx.a);
    } else if (cop > 5.5) {
        res.rgb = max(c.rgb - tx.rgb, vec3(0.0));
    } else if (cop > 4.5) {
        res.rgb = clamp(c.rgb * tx.rgb * 2.0, 0.0, 1.0);
    } else if (cop > 3.5) {
        res.rgb = a2.rgb;
    } else if (cop > 2.5) {
        res.rgb = clamp(c.rgb + tx.rgb, 0.0, 1.0);
    } else if (cop > 1.5) {
        res.rgb = tx.rgb;
    } else if (cop > 0.5) {
        res.rgb = c.rgb * tx.rgb;
    }

    if (aop > 4.5) {
        res.a = clamp(c.a + tx.a, 0.0, 1.0);
    } else if (aop > 3.5) {
        res.a = clamp(c.a + tx.a * a2.a, 0.0, 1.0);
    } else if (aop > 2.5) {
        res.a = a2.a;
    } else if (aop > 1.5) {
        res.a = tx.a;
    } else if (aop > 0.5) {
        res.a = a2.a * tx.a;
    }

    return res;
}

void main() {
    vec4 c = (u_stage_arg2.x > 0.5) ? u_tfactor : v0;

    if (u_color_ops.x > 0.5 || u_alpha_ops.x > 0.5) {
        vec4 tx0 = vec4(0.0);
        if (u_stage_proj.x > 0.5) {
            if (t0.w > 1e-5) {
                tx0 = texture(s0, t0.xy / t0.w);
            }
        } else {
            tx0 = texture(s0, t0.xy);
        }
        c = applyStage(c, tx0, u_color_ops.x, u_alpha_ops.x, 0.0);
    }

    if (u_color_ops.y > 0.5 || u_alpha_ops.y > 0.5) {
        vec4 tx1 = vec4(0.0);
        if (u_stage_proj.y > 0.5) {
            if (t1.w > 1e-5) {
                tx1 = texture(s1, t1.xy / t1.w);
            }
        } else {
            tx1 = texture(s1, t1.xy);
        }
        c = applyStage(c, tx1, u_color_ops.y, u_alpha_ops.y, u_stage_arg2.y);
    }

    if (u_color_ops.z > 0.5 || u_alpha_ops.z > 0.5) {
        vec4 tx2 = vec4(0.0);
        if (u_stage_proj.z > 0.5) {
            if (t2.w > 1e-5) {
                tx2 = texture(s2, t2.xy / t2.w);
            }
        } else {
            tx2 = texture(s2, t2.xy);
        }
        c = applyStage(c, tx2, u_color_ops.z, u_alpha_ops.z, u_stage_arg2.z);
    }

    if (u_color_ops.w > 0.5 || u_alpha_ops.w > 0.5) {
        vec4 tx3 = vec4(0.0);
        if (u_stage_proj.w > 0.5) {
            if (t3.w > 1e-5) {
                tx3 = texture(s3, t3.xy / t3.w);
            }
        } else {
            tx3 = texture(s3, t3.xy);
        }
        c = applyStage(c, tx3, u_color_ops.w, u_alpha_ops.w, u_stage_arg2.w);
    }

    if (u_fog_color.w > 0.5) {
        c.rgb = mix(u_fog_color.rgb, c.rgb, clamp(v_fog, 0.0, 1.0));
    }

    int afunc = int(u_alpha_test.y + 0.5);
    if (afunc > 0 && afunc < 8) {
        float aref = u_alpha_test.x;
        bool kill_px = false;
        if (afunc == 1)      kill_px = true;
        else if (afunc == 2) kill_px = !(c.a <  aref - 0.0015);
        else if (afunc == 3) kill_px = !(abs(c.a - aref) <= 0.0020);
        else if (afunc == 4) kill_px = !(c.a <= aref + 0.0015);
        else if (afunc == 5) kill_px = !(c.a >  aref + 0.0015);
        else if (afunc == 6) kill_px = !(abs(c.a - aref) >  0.0020);
        else if (afunc == 7) kill_px = !(c.a >= aref - 0.0015);
        if (kill_px) {
            discard;
        }
    }
    out_color = c;
}
