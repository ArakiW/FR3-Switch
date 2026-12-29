/* Native Nintendo Switch deko3d 0.5.0 Direct3D 9 HAL & dirdraw backend for FR3-SWITCH. */
#ifndef FR3_D3D9_DEKO_H
#define FR3_D3D9_DEKO_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Canonical LP64 D3D_STATE layout (exact match to lp64_unify.py + _Static_asserts!):
 *   data_5b36f0: { void *d3d; D3D_STATE state; }
 *   data_5b36f4 == &data_5b36f0.state (at offset +0x08!)
 *   Inside D3D_STATE (ptrs at 32-bit 0x00, 0x04, 0x08, 0x0c, 0x10, 0x14, 0x18 -> 7*8 = 0x38 bytes):
 *     +0x00 device
 *     +0x08 data_4
 *     +0x10 back_buffer / surface
 *     +0x18 zbuffer
 *     +0x20 screen_surface / effect_surface
 *     +0x28 screen_zbuffer / effect_zbuffer
 *     +0x30 screen_texture
 *     +0x38 x_1c (ILP32 +0x1c)
 *     +0x3c software_vertex_processing (ILP32 +0x20)
 *     ...
 *     +0x6c shaders / vertex_shaders (ILP32 +0x50)
 *     +0x70 pixel_shaders_supported (ILP32 +0x54)
 *     +0x74 pixel_shaders_2_supported (ILP32 +0x58)
 *     +0x78 hardware_transform (ILP32 +0x5c)
 *     +0x7c colour_write (ILP32 +0x60)
 *     +0x80 alpha_flip (ILP32 +0x64)
 *     +0x84 destination_alpha (ILP32 +0x68)
 *     ...
 *     +0xb4 maximum_texture_width (ILP32 +0x98)
 *     +0xb8 maximum_texture_height (ILP32 +0x9c)
 */
typedef struct FR3_D3D_STATE_CANONICAL {
    void *device;                         /* +0x00 (32: 0x00) */
    void *data_4;                         /* +0x08 (32: 0x04) */
    void *back_buffer;                    /* +0x10 (32: 0x08) */
    void *zbuffer;                        /* +0x18 (32: 0x0c) */
    void *screen_surface;                 /* +0x20 (32: 0x10) */
    void *screen_zbuffer;                 /* +0x28 (32: 0x14) */
    void *screen_texture;                 /* +0x30 (32: 0x18) */
    int x_1c;                             /* +0x38 (32: 0x1c) */
    int software_vertex_processing;       /* +0x3c (32: 0x20) */
    int x_24;                             /* +0x40 (32: 0x24) */
    int x_28;                             /* +0x44 (32: 0x28) */
    int x_2c;                             /* +0x48 (32: 0x2c) */
    int x_30;                             /* +0x4c (32: 0x30) */
    int software_vertex_processing_only;  /* +0x50 (32: 0x34) */
    int x_38;                             /* +0x54 (32: 0x38) */
    int x_3c;                             /* +0x58 (32: 0x3c) */
    int adapter_format;                   /* +0x5c (32: 0x40) */
    int x_44;                             /* +0x60 (32: 0x44) */
    int x_48;                             /* +0x64 (32: 0x48) */
    int compressed_textures;              /* +0x68 (32: 0x4c) */
    int vertex_shaders;                   /* +0x6c (32: 0x50) */
    int pixel_shaders_supported;          /* +0x70 (32: 0x54) */
    int pixel_shaders_2_supported;        /* +0x74 (32: 0x58) */
    int hardware_transform;               /* +0x78 (32: 0x5c) */
    int colour_write;                     /* +0x7c (32: 0x60) */
    int alpha_flip;                       /* +0x80 (32: 0x64) */
    int destination_alpha;                /* +0x84 (32: 0x68) */
    int windowed_alpha;                   /* +0x88 (32: 0x6c) */
    int mip_filter;                       /* +0x8c (32: 0x70) */
    int render_to_argb;                   /* +0x90 (32: 0x74) */
    int large_textures;                   /* +0x94 (32: 0x78) */
    int simultaneous_textures;            /* +0x98 (32: 0x7c) */
    int depth_24_stencil_8;               /* +0x9c (32: 0x80) */
    int depth_16;                         /* +0xa0 (32: 0x84) */
    int non_square_textures;              /* +0xa4 (32: 0x88) */
    int odd_sized_textures;               /* +0xa8 (32: 0x8c) */
    int multiply_add;                     /* +0xac (32: 0x90) */
    int three_textures;                   /* +0xb0 (32: 0x94) */
    int maximum_texture_width;            /* +0xb4 (32: 0x98) */
    int maximum_texture_height;           /* +0xb8 (32: 0x9c) */
    int blend_operation;                  /* +0xbc (32: 0xa0) */
    int x_a4;                             /* +0xc0 (32: 0xa4) */
    int occlusion_query;                  /* +0xc4 (32: 0xa8) */
    int pad_end;                          /* +0xc8 */
} FR3_D3D_STATE_CANONICAL;

typedef struct FR3_D3D_GLOBAL_BLOCK {
    void *d3d;                            /* data_5b36f0 */
    FR3_D3D_STATE_CANONICAL state;        /* data_5b36f4 */
} FR3_D3D_GLOBAL_BLOCK;

int  fr3_deko_init(int width, int height);
void fr3_deko_shutdown(void);
void fr3_deko_present(void);
void fr3_deko_play_boot_splash_3s(void);
void *fr3_deko_get_d3d_object(void);
void *fr3_deko_get_d3d_device(void);
void *fr3_deko_get_backbuffer_surface(void);
void *fr3_deko_get_depth_surface(void);

int  fr3_deko_lock_texture(void *tex, int level, unsigned char **data, int *pitch);
int  fr3_deko_unlock_texture(void *tex, int level);
int  fr3_deko_lock_surface(void *surf, unsigned char **data, int *pitch);
int  fr3_deko_unlock_surface(void *surf);
int  fr3_deko_lock_cube_texture(void *tex, int face, unsigned char **data, int *pitch);
int  fr3_deko_unlock_cube_texture(void *tex, int face);
void *fr3_deko_create_offscreen_surface(int width, int height, int flag);
void fr3_deko_release_surface(void *surf);

/* Match a D3D9 bytecode buffer to its precompiled Maxwell .dksh shader index */
int  fr3_deko_match_vs_bytecode(const void *bytecode);
int  fr3_deko_match_ps_bytecode(const void *bytecode);

#ifdef __cplusplus
}
#endif

#endif /* FR3_D3D9_DEKO_H */
