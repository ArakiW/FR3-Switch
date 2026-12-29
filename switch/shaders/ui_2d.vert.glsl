#version 460

layout(location = 0) in vec4 in_pos;
layout(location = 1) in vec4 in_color;
layout(location = 2) in vec2 in_uv;

layout(location = 0) out vec4 v_color;
layout(location = 1) out vec2 v_uv;

layout(std140, binding = 0) uniform Ubo2D {
    vec4 u_screen_scale_bias; /* xy = (2/w, -2/h), zw = (-1, 1) */
};

void main() {
    vec2 ndc = in_pos.xy * u_screen_scale_bias.xy + u_screen_scale_bias.zw;
    gl_Position = vec4(ndc, in_pos.z, 1.0);
    v_color = in_color;
    v_uv = in_uv;
}
