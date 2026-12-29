#version 460
/* Fixed-Function 3D & 2D (XYZRHW / XYZ + Diffuse + Specular + UV0..UV3) Vertex Shader for FR3-SWITCH */

layout(location = 0) in vec4 in_pos;
layout(location = 3) in vec4 in_normal;
layout(location = 5) in vec4 in_diffuse;
layout(location = 6) in vec4 in_specular;
layout(location = 7) in vec4 in_uv0;
layout(location = 8) in vec4 in_uv1;
layout(location = 9) in vec4 in_uv2;
layout(location = 10) in vec4 in_uv3;

layout(location = 0) out vec4 oD0;
layout(location = 1) out vec4 oD1;
layout(location = 2) out vec4 oT0;
layout(location = 3) out vec4 oT1;
layout(location = 4) out vec4 oT2;
layout(location = 5) out vec4 oT3;
layout(location = 6) out vec4 oT4;
layout(location = 7) out float oFog;

layout(std140, binding = 0) uniform FfpVsConstants {
    mat4 u_world;
    mat4 u_view;
    mat4 u_proj;
    vec4 u_screen;       /* x=2/w, y=-2/h, z=-1, w=1 */
    vec4 u_flags;        /* x=is_pretransformed_2d, y=lighting_enable, z=fog_start, w=fog_end */
    vec4 u_ambient;      /* rgb=ambient, w=fog_enable */
    vec4 u_light_dir;    /* xyz=dir to light */
    vec4 u_light_diff;   /* rgba */
    vec4 u_mat_diff;     /* rgba */
    vec4 u_has_color;    /* x=has_vertex_color, y=flip_y */
};

void main() {
    /* D3DCOLOR vertices are uploaded with isBgra=0 (portable RGBA8_UNORM across HW & emulators);
       explicitly swizzle .bgra -> (r, g, b, a) here! */
    vec4 diff_rgba = in_diffuse.bgra;
    vec4 spec_rgba = in_specular.bgra;

    if (u_flags.x > 0.5) {
        vec2 ndc = in_pos.xy * u_screen.xy + u_screen.zw;
        gl_Position = vec4(ndc.x, ndc.y * u_has_color.y, clamp(in_pos.z, 0.0, 1.0), 1.0);
        oD0 = (u_has_color.x > 0.5) ? diff_rgba : u_mat_diff;
        oD1 = spec_rgba;
        oFog = 1.0;
    } else {
        vec4 world_p = u_world * vec4(in_pos.xyz, 1.0);
        vec4 view_p = u_view * world_p;
        vec4 clip_p = u_proj * view_p;
        gl_Position = vec4(clip_p.x, clip_p.y * u_has_color.y, clip_p.z, clip_p.w);

        vec4 col = (u_has_color.x > 0.5) ? diff_rgba : u_mat_diff;
        if (u_flags.y > 0.5) {
            vec3 wn = normalize(mat3(u_world) * in_normal.xyz);
            float ndl = max(dot(wn, normalize(-u_light_dir.xyz)), 0.0);
            col.rgb = (u_ambient.rgb + u_light_diff.rgb * ndl) * u_mat_diff.rgb;
            col.a = u_mat_diff.a;
        }
        oD0 = col;
        oD1 = spec_rgba;

        float fog_denom = max(u_flags.w - u_flags.z, 1e-4);
        oFog = (u_ambient.w > 0.5) ? clamp((u_flags.w - abs(view_p.z)) / fog_denom, 0.0, 1.0) : 1.0;
    }
    oT0 = in_uv0;
    oT1 = in_uv1;
    oT2 = in_uv2;
    oT3 = in_uv3;
    oT4 = vec4(0.0);
}
