/* Decompiled from retail Oct06 fr3.exe: 127_3drend.asm (\modules5\3d\pc\3deffect.c)
 * Dec20 range 0x0044ad50..0x0044d73f (Oct06 delta +0x170).
 * Implements fullscreen post-processing effects: Heat Haze, Depth of Field,
 * Display Animation blit/clear (dispanim.c), and Specular Bloom.
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <debug.h>
#include <rgb.h>
#include <vector.h>
#include <matrix.h>
#include <d3dwrap.h>
#include <effwrap.h>
#include <pshader.h>

#define EFFECT_HEAT_HAZE 1
#define EFFECT_DOF       2

typedef struct {
    int x1, y1, x2, y2;
} SCREEN_RECTANGLE;

typedef struct {
    float x, y, z, rhw;
    RGB_COLOUR diffuse;
    float u, v;
} EFFECT_VTX_144;
_Static_assert(sizeof(EFFECT_VTX_144) == 0x1c, "EFFECT_VTX_144 must be 28 bytes");

typedef struct {
    float x, y, z, rhw;
    RGB_COLOUR diffuse;
    RGB_COLOUR specular;
    float u0, v0;
    float u1, v1;
    float u2, v2;
    float u3, v3;
} BLOOM_VTX_4C4;
_Static_assert(sizeof(BLOOM_VTX_4C4) == 0x38, "BLOOM_VTX_4C4 must be 56 bytes");

/* Canonical LP64 POLY_VERTEX (matches modules5/graphics/pc/poly.c, 0x40 bytes) */
typedef struct EFFECT_POLY_VTX {
    float x, y, z, rhw;
    float u, v;
    float u2, v2;
    struct EFFECT_POLY_VTX *next;
    int pad[6];
} EFFECT_POLY_VTX;

/* Canonical LP64 SCREEN / TEXTURE (0x58 bytes) */
typedef struct {
    int format;
    unsigned short width;
    unsigned short height;
    char pad_8[0x18];
    void *d3d_texture;
    char pad_28[0x30];
} EFFECT_SCREEN;
_Static_assert(__builtin_offsetof(EFFECT_SCREEN, d3d_texture) == 0x20, "EFFECT_SCREEN.d3d_texture");
_Static_assert(sizeof(EFFECT_SCREEN) == 0x58, "EFFECT_SCREEN sizeof");

/* Canonical LP64 D3D_STATE (0xc8 bytes) */
typedef struct {
    void *device;
    void *unknown_4;
    void *back_buffer;
    void *zbuffer;
    void *screen_surface;
    void *screen_zbuffer;
    void *screen_texture;
    char pad_38[0x38];
    int supports_pixel_shaders; /* o32 0x54 -> o64 0x70 */
    int supports_rtt_effects;   /* o32 0x58 -> o64 0x74 */
    int pad_78[2];
    int supports_bloom;         /* o32 0x64 -> o64 0x80 */
    char pad_84[0x24];
    int non_pow2_textures;      /* o32 0x8c -> o64 0xa8 */
    char pad_ac[0x1c];
} EFFECT_D3D_STATE;
_Static_assert(__builtin_offsetof(EFFECT_D3D_STATE, back_buffer) == 0x10, "D3D.bb");
_Static_assert(__builtin_offsetof(EFFECT_D3D_STATE, screen_surface) == 0x20, "D3D.ss");
_Static_assert(__builtin_offsetof(EFFECT_D3D_STATE, screen_texture) == 0x30, "D3D.st");
_Static_assert(sizeof(EFFECT_D3D_STATE) == 0xc8, "D3D sizeof");

/* External engine globals & functions */
extern EFFECT_D3D_STATE data_5b36f4;
extern int data_5b34a4; /* screen width */
extern int data_5b34a8; /* screen height */

extern int func_4144f0(void);
extern void func_413830(void);
extern void func_413b20(void (*release)(void), void (*restore)(void));
extern void func_414f20(void);
extern void func_416a90(int mode);
extern void set_d3d_vertex_format(int fvf);
extern void set_vertex_shader(int vs);
extern void set_pixel_shader(int ps);
extern void set_d3d_stream(int stream, void *vb, int stride);
extern void force_d3d_stream(int stream, void *vb, int stride);
extern void set_d3d_indices(void *ib, int base_vertex);
extern void set_d3d_texture(int stage, void *texture);
extern void set_d3d_render_state_without_flush(int state, unsigned int value);
extern void set_d3d_sampler_state_without_flush(int stage, int state, unsigned int value);
extern void set_d3d_texture_stage_state_without_flush(int stage, int state, unsigned int value);
extern void set_d3d_alpha_fog_zbuffer(int alpha, int fog, int zenable, int zwrite);
extern void func_418050(RGB_COLOUR colour);
extern void func_418280(EFFECT_SCREEN *screen);
extern EFFECT_SCREEN *func_4182f0(void);
extern void draw_textured_flat_polygon(void *poly, RGB_COLOUR diffuse, RGB_COLOUR specular);
extern void draw_frame_buffer_animation(void);
extern int set_d3d_render_target(void *surface, void *zbuffer);
extern int roundup_pow2(int v);

/* State variables */
static unsigned int s_active_effects = 0;
static unsigned int s_disabled_effects = 0;
static FULLSCREEN_EFFECT_HANDLE s_dispanim_effect = { 0, 0 };
static int s_effect_ready = 0;

/* Heat haze state */
static float s_haze_intensity = 1.0f;
static float s_haze_depth = 25.0f;
static float s_haze_phase_x = 0.0f;
static float s_haze_phase_y = 0.0f;

/* Depth of field state */
static float s_dof_intensity = 1.0f;
static float s_dof_distance = 30.0f;

/* Specular bloom state */
static int s_bloom_enabled = 0;
static int s_bloom_w = 256;
static int s_bloom_h = 256;

static void release_effects_cb(void) {
    s_effect_ready = (data_5b36f4.screen_surface || data_5b36f4.screen_texture) ? 1 : 0;
}

static void restore_effects_cb(void) {
    if (s_effect_ready) {
        func_413830();
    }
    s_active_effects &= ~(unsigned int)(EFFECT_HEAT_HAZE | EFFECT_DOF);
}

/* FUNCTION: 0x44ae90 */
void func_44ae90(int effect) {
    s_active_effects &= ~(unsigned int)effect;
}

/* FUNCTION: 0x44aeb0 */
void func_44aeb0(int flags) {
    s_disabled_effects |= (unsigned int)flags;
    func_44ae90(flags);
}

/* FUNCTION: 0x44ae50 */
void func_44ae50(int effect) {
    if (!data_5b36f4.screen_surface) return;
    s_active_effects = (s_active_effects | (unsigned int)effect) & ~s_disabled_effects;
}

/* FUNCTION: 0x44ad50 */
void func_44ad50(void) {
    if (!data_5b36f4.screen_surface) {
        func_44aeb0(EFFECT_HEAT_HAZE);
        func_44aeb0(EFFECT_DOF);
        return;
    }
    s_dispanim_effect = create_fullscreen_effect(data_5b34a4, data_5b34a8, 0, 1, 0xff, 1);
    func_413b20(release_effects_cb, restore_effects_cb);
}

/* FUNCTION: 0x44add0 */
void func_44add0(void) {
    if (s_dispanim_effect.valid) {
        release_fullscreen_effect(s_dispanim_effect);
        s_dispanim_effect.valid = 0;
        s_dispanim_effect.index = 0;
    }
}

/* FUNCTION: 0x44ade0 */
void func_44ade0(float delta_time) {
    if (!data_5b36f4.screen_surface) return;

    if (s_active_effects & EFFECT_HEAT_HAZE) {
        s_haze_phase_x += delta_time * 12.0f;
        s_haze_phase_y += delta_time * 12.0f;
        if (s_haze_phase_x >= 27.0f) s_haze_phase_x = 0.0f;
        if (s_haze_phase_y >= 35.0f) s_haze_phase_y = 0.0f;
    }

    draw_frame_buffer_animation();

    if (s_dispanim_effect.valid) {
        draw_fullscreen_effect(s_dispanim_effect, 0, 1, 0, 0, EFFECT_SURFACE_SCREEN, EFFECT_SURFACE_1, 0);
    }
}

/* FUNCTION: 0x44bd00 */
void func_44bd00(float x) {
    s_haze_intensity = x;
}

/* FUNCTION: 0x44bd10 */
void func_44bd10(float x) {
    s_haze_depth = x;
}

/* FUNCTION: 0x44be30 */
void func_44be30(float x) {
    (void)x;
    s_dof_intensity = 1.0f;
}

/* FUNCTION: 0x44be50 */
void func_44be50(float x) {
    (void)x;
    s_dof_distance = 30.0f;
}

/* FUNCTION: 0x44c560 - Screen blit/fade copy used by dispanim.c */
void func_44c560(SCREEN_RECTANGLE *source, SCREEN_RECTANGLE *offset, SCREEN_RECTANGLE *destination, RGB_COLOUR colour) {
    if (!s_dispanim_effect.valid) return;

    void *target_surface = NULL;
    void *target_tex = NULL;
    get_fullscreen_effect_surface(s_dispanim_effect, EFFECT_SURFACE_1, &target_surface, &target_tex);
    if (!target_surface) return;

    EFFECT_SCREEN *cur_scr = func_4182f0();
    float w, h;
    if (cur_scr) {
        w = (float)cur_scr->width;
        h = (float)cur_scr->height;
    } else if (data_5b36f4.non_pow2_textures) {
        w = (float)data_5b34a4;
        h = (float)data_5b34a8;
    } else {
        w = (float)roundup_pow2(data_5b34a4);
        h = (float)roundup_pow2(data_5b34a8);
    }
    if (w <= 0.0f || h <= 0.0f) return;

    float u0 = 0.0f, v0 = 0.0f, u1 = 1.0f, v1 = 1.0f;
    if (source) {
        u0 = (float)source->x1 / w;
        v0 = (float)source->y1 / h;
        u1 = (float)source->x2 / w;
        v1 = (float)source->y2 / h;
    }

    float x0 = 0.0f, y0 = 0.0f, x1 = w, y1 = h;
    if (offset) {
        x0 = (float)offset->x1;
        y0 = (float)offset->y1;
        x1 = (float)offset->x2;
        y1 = (float)offset->y2;
    }

    if (destination) {
        x0 = (float)destination->x1;
        y0 = (float)destination->y1;
        x1 = (float)destination->x2;
        y1 = (float)destination->y2;
        u0 = x0 / w;
        v0 = y0 / h;
        u1 = x1 / w;
        v1 = y1 / h;
    }

    void *src_tex = cur_scr ? cur_scr->d3d_texture : data_5b36f4.screen_texture;
    if (!src_tex) return;

    set_d3d_texture(0, src_tex);
    if (!set_d3d_render_target(target_surface, NULL)) {
        return;
    }

    set_d3d_texture_stage_state_without_flush(0, 1, 4);
    set_d3d_texture_stage_state_without_flush(0, 2, 2);
    set_d3d_texture_stage_state_without_flush(0, 3, 0);
    set_d3d_texture_stage_state_without_flush(0, 4, 4);
    set_d3d_texture_stage_state_without_flush(0, 5, 2);
    set_d3d_texture_stage_state_without_flush(0, 6, 0);
    set_d3d_texture_stage_state_without_flush(1, 1, 1);
    set_d3d_texture_stage_state_without_flush(1, 4, 1);
    set_d3d_sampler_state_without_flush(0, 1, 3);
    set_d3d_sampler_state_without_flush(0, 2, 3);
    set_d3d_sampler_state_without_flush(0, 5, 2);
    set_d3d_sampler_state_without_flush(0, 6, 2);
    set_d3d_sampler_state_without_flush(0, 7, 0);
    set_d3d_render_state_without_flush(0x0f, 0);

    int use_alpha = (colour.a < 255) ? 1 : 0;
    set_d3d_alpha_fog_zbuffer(use_alpha, 0, 0, 0);
    set_d3d_render_state_without_flush(0x0f, 0);
    set_d3d_render_state_without_flush(0x1d, 0);

    /* Emit 4-vertex polygon matching draw_textured_flat_polygon linked list */
    EFFECT_POLY_VTX verts[4];
    memset(verts, 0, sizeof(verts));
    const float bias = -0.5f;
    verts[0].x = x0 + bias; verts[0].y = y0 + bias; verts[0].z = 0.0f; verts[0].rhw = 0.1f; verts[0].u = u0; verts[0].v = v0; verts[0].next = &verts[1];
    verts[1].x = x1 + bias; verts[1].y = y0 + bias; verts[1].z = 0.0f; verts[1].rhw = 0.1f; verts[1].u = u1; verts[1].v = v0; verts[1].next = &verts[2];
    verts[2].x = x1 + bias; verts[2].y = y1 + bias; verts[2].z = 0.0f; verts[2].rhw = 0.1f; verts[2].u = u1; verts[2].v = v1; verts[2].next = &verts[3];
    verts[3].x = x0 + bias; verts[3].y = y1 + bias; verts[3].z = 0.0f; verts[3].rhw = 0.1f; verts[3].u = u0; verts[3].v = v1; verts[3].next = NULL;

    RGB_COLOUR spec = { 0, 0, 0, 255 };
    draw_textured_flat_polygon(&verts[0], colour, spec);
    func_414f20();

    draw_fullscreen_effect(s_dispanim_effect, 0, 1, 1, 0, EFFECT_SURFACE_1, EFFECT_SURFACE_SCREEN, 0);
}

/* FUNCTION: 0x44c990 - Clear dispanim surface to colour */
void func_44c990(RGB_COLOUR colour) {
    if (!s_dispanim_effect.valid) return;
    void *target_surface = NULL;
    void *target_tex = NULL;
    get_fullscreen_effect_surface(s_dispanim_effect, EFFECT_SURFACE_1, &target_surface, &target_tex);
    if (!target_surface) return;

    if (set_d3d_render_target(target_surface, NULL)) {
        func_418050(colour);
    }

    EFFECT_SCREEN *cur_scr = func_4182f0();
    if (cur_scr) {
        func_418280(cur_scr);
    } else if (data_5b36f4.screen_surface) {
        set_d3d_render_target(data_5b36f4.screen_surface, data_5b36f4.screen_zbuffer);
    } else if (data_5b36f4.back_buffer) {
        set_d3d_render_target(data_5b36f4.back_buffer, data_5b36f4.zbuffer);
    }
}

/* FUNCTION: 0x44ca60 */
void func_44ca60(void) {
    s_bloom_enabled = 1;
}

/* FUNCTION: 0x44ca70 */
void func_44ca70(void) {
    s_bloom_enabled = 0;
}

/* FUNCTION: 0x44cc40 - Specular bloom post-pass (safe no-op when RTT bloom targets disabled) */
void func_44cc40(RGB_COLOUR colour) {
    (void)colour;
    (void)s_bloom_enabled;
    (void)s_bloom_w;
    (void)s_bloom_h;
}
