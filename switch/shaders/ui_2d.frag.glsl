#version 460

layout(location = 0) in vec4 v_color;
layout(location = 1) in vec2 v_uv;

layout(location = 0) out vec4 out_color;

layout(binding = 0) uniform sampler2D s_tex0;

layout(std140, binding = 1) uniform UboFrag2D {
    vec4 u_mode; /* x: 0=color-only, 1=tex*color, 2=tex-only; y: alpha_ref */
};

void main() {
    vec4 c = v_color;
    if (u_mode.x > 0.5) {
        vec4 t = texture(s_tex0, v_uv);
        if (u_mode.x > 1.5) {
            c = t;
        } else {
            c = t * v_color;
        }
    }
    if (c.a < u_mode.y) {
        discard;
    }
    out_color = c;
}
