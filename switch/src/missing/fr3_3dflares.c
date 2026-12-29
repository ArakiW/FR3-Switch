/* Decompiled from retail Oct06 fr3.exe: 125_3dflares.asm (\modules5\3d\pc\3dflares.c)
 * Dec20 range 0x00445600..0x00447c5f (Oct06 delta +0x170).
 * Implements 3D light flares, track light flares, sun reflection flare, and lens reflections.
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <debug.h>
#include <memalloc.h>
#include <safemem.h>
#include <rgb.h>
#include <vector.h>
#include <matrix.h>
#include <flares.h>
#include <d3dwrap.h>
#include <3dview.h>

#define MAX_FLARE_TYPES 5
#define MAX_LIGHT_FLARES 1024
#define MAX_FLARE_LISTS 16
#define MAX_RING_BUFFERS 8
#define MAX_LENS_REFLECTIONS 9
#define MAX_OCCLUSION_SLOTS 1024
#define FLARE_FVF 0x144 /* XYZRHW | DIFFUSE | TEX1 */

typedef struct {
    float x, y, z, rhw;
    RGB_COLOUR diffuse;
    float u, v;
} FLARE_VERTEX;
_Static_assert(sizeof(FLARE_VERTEX) == 0x1c, "FLARE_VERTEX must be 28 bytes");

typedef struct {
    float left, top, right, bottom;
} VIEWPORT_RECT;

typedef struct {
    void *vb;
    void *ib;
    FLARE_VERTEX *locked_vb;
    uint16_t *locked_ib;
    int vert_count;
    int idx_count;
    int vb_bytes;
    int ib_bytes;
} LENS_BUFFER;

typedef struct {
    void *query;
    int in_use;
    int pending;
    unsigned int pixels;
    int total_pixels;
} FLARE_OCCLUSION_SLOT;

typedef struct {
    int texture_index;
    float pos_scale;
    float size_scale;
    unsigned char r, g, b, pad;
} LENS_REFLECTION_DEF;

/* External engine symbols */
extern VIEWPORT_RECT ui_viewport;
extern int data_5b34a4;
extern int data_5b34a8;
extern int data_7ba4ac;

extern void func_413b20(void (*release)(void), void (*restore)(void));
extern void func_416a90(int mode);
extern void set_d3d_vertex_format(int fvf);
extern void set_vertex_shader(int vs);
extern void set_pixel_shader(int ps);
extern void set_d3d_stream(int stream, void *vb, int stride);
extern void set_d3d_indices(void *ib, int base_vertex);
extern void set_d3d_render_state_without_flush(int state, unsigned int value);
extern void set_d3d_sampler_state_without_flush(int stage, int state, unsigned int value);
extern void set_d3d_texture_stage_state_without_flush(int stage, int state, unsigned int value);
extern void set_d3d_texture_without_flush(int stage, void *texture);
extern void set_d3d_alpha_fog_zbuffer(int alpha, int fog, int zenable, int zwrite);
extern void get_d3d_projection_matrix(VIEWPOINT *mat);
extern void get_position_3d_relative_position(VECTOR *pos, VECTOR *out);
extern void multiply_4d_matrix_vector(VECTOR *out, VIEWPOINT *mat, VECTOR *in);
extern float vector_xyz_dot_product_function(VECTOR *a, VECTOR *b);
extern float vector_xyz_sqr_magnitude(VECTOR *v);
extern void vector_xyz_normalise_function(VECTOR *out, VECTOR *in);

/* Strong globals (override weak stubs in fr3_todo_stubs.c) */
LIGHT_FLARE data_80a5c8[MAX_LIGHT_FLARES];
LIGHT_FLARE **data_81f61c = NULL;

static MEMORY_POOL s_flare_pool = NO_MEMORY_POOL;
static LIGHT_FLARE **s_flare_lists_mem = NULL; /* MAX_FLARE_LISTS * MAX_FLARE_TYPES */
static int s_flare_list_used = 0;

static void *s_flare_textures[MAX_FLARE_TYPES];
static void *s_flare_refl_textures[MAX_FLARE_TYPES];
static void *s_lens_textures[2];
static void *s_track_light_texture = NULL;

static void *s_ring_vbs[MAX_RING_BUFFERS];
static int s_ring_index = 0;
static int s_vb_locked = 0;
static FLARE_VERTEX *s_vb_ptr = NULL;
static int s_quad_count = 0;
static int s_track_quad_count = 0;

static void *s_sun_vb = NULL;
static void *s_sun_ib = NULL;
static LENS_BUFFER s_lens_bufs[2];
static int s_lens_enabled = 0;
static int s_lens_any_drawn = 0;

static float s_half_vp_w = 320.0f;
static float s_half_vp_h = 240.0f;

static FLARE_OCCLUSION_SLOT s_occ_slots[MAX_OCCLUSION_SLOTS];
static void *s_occ_vb = NULL;

/* Default 9-element lens flare reflection table (canonical values) */
static const LENS_REFLECTION_DEF s_lens_defs[MAX_LENS_REFLECTIONS] = {
    { 0,  0.50f, 0.25f, 128,  96,  64, 0 },
    { 1,  0.20f, 0.15f,  96, 128,  96, 0 },
    { 0, -0.15f, 0.10f,  64,  96, 128, 0 },
    { 1, -0.35f, 0.30f, 128, 112,  80, 0 },
    { 0, -0.55f, 0.18f,  80, 112, 128, 0 },
    { 1, -0.75f, 0.22f, 112,  80,  96, 0 },
    { 0, -1.00f, 0.40f, 128,  96,  48, 0 },
    { 1, -1.30f, 0.28f,  64,  96, 128, 0 },
    { 0, -1.60f, 0.50f,  96,  64,  48, 0 },
};

static void destroy_flare_buffers(void) {
    for (int i = 0; i < MAX_RING_BUFFERS; i++) {
        if (s_ring_vbs[i]) { release_d3d_vertex_buffer(s_ring_vbs[i]); s_ring_vbs[i] = NULL; }
    }
    if (s_sun_vb) { release_d3d_vertex_buffer(s_sun_vb); s_sun_vb = NULL; }
    if (s_sun_ib) { release_d3d_index_buffer(s_sun_ib); s_sun_ib = NULL; }
    for (int i = 0; i < 2; i++) {
        if (s_lens_bufs[i].vb) { release_d3d_vertex_buffer(s_lens_bufs[i].vb); s_lens_bufs[i].vb = NULL; }
        if (s_lens_bufs[i].ib) { release_d3d_index_buffer(s_lens_bufs[i].ib); s_lens_bufs[i].ib = NULL; }
    }
    s_vb_locked = 0;
    s_vb_ptr = NULL;
}

static void create_flare_buffers(void) {
    s_sun_vb = create_d3d_vertex_buffer(4 * sizeof(FLARE_VERTEX), 8, FLARE_FVF, 1);
    s_sun_ib = create_d3d_index_buffer(6 * sizeof(uint16_t), 0x48, 0x65, 1);
    if (s_sun_ib) {
        uint16_t *idx = (uint16_t *)lock_d3d_index_buffer(s_sun_ib, 0, 0, 0);
        if (idx) {
            idx[0] = 0; idx[1] = 1; idx[2] = 2;
            idx[3] = 0; idx[4] = 2; idx[5] = 3;
            unlock_d3d_index_buffer(s_sun_ib);
        }
    }

    for (int b = 0; b < 2; b++) {
        int vb_bytes = 0, ib_bytes = 0;
        for (int s = 0; s < 5; s++) {
            for (int r = 0; r < MAX_LENS_REFLECTIONS; r++) {
                if (s_lens_defs[r].texture_index == b) {
                    vb_bytes += 4 * (int)sizeof(FLARE_VERTEX);
                    ib_bytes += 6 * (int)sizeof(uint16_t);
                }
            }
        }
        if (vb_bytes < 4 * (int)sizeof(FLARE_VERTEX)) vb_bytes = 4 * (int)sizeof(FLARE_VERTEX);
        if (ib_bytes < 6 * (int)sizeof(uint16_t)) ib_bytes = 6 * (int)sizeof(uint16_t);
        s_lens_bufs[b].vb = create_d3d_vertex_buffer(vb_bytes, 8, FLARE_FVF, 1);
        s_lens_bufs[b].ib = create_d3d_index_buffer(ib_bytes, 0x48, 0x65, 1);
        s_lens_bufs[b].vb_bytes = vb_bytes;
        s_lens_bufs[b].ib_bytes = ib_bytes;
        if (s_lens_bufs[b].ib) {
            uint16_t *idx = (uint16_t *)lock_d3d_index_buffer(s_lens_bufs[b].ib, 0, 0, 0);
            if (idx) {
                int quads = vb_bytes / (4 * (int)sizeof(FLARE_VERTEX));
                for (int q = 0; q < quads; q++) {
                    uint16_t base = (uint16_t)(q * 4);
                    idx[q * 6 + 0] = base + 0;
                    idx[q * 6 + 1] = base + 1;
                    idx[q * 6 + 2] = base + 2;
                    idx[q * 6 + 3] = base + 0;
                    idx[q * 6 + 4] = base + 2;
                    idx[q * 6 + 5] = base + 3;
                }
                unlock_d3d_index_buffer(s_lens_bufs[b].ib);
            }
        }
    }

    for (int i = 0; i < MAX_RING_BUFFERS; i++) {
        s_ring_vbs[i] = create_d3d_vertex_buffer(0x2a000, 8, FLARE_FVF, 1);
    }
    s_vb_locked = 0;
    s_vb_ptr = NULL;
    s_ring_index = 0;
}

static void destroy_occlusion_slots(void) {
    if (s_occ_vb) { release_d3d_vertex_buffer(s_occ_vb); s_occ_vb = NULL; }
    for (int i = 0; i < MAX_OCCLUSION_SLOTS; i++) {
        if (s_occ_slots[i].query) {
            release_d3d_occlusion_query(s_occ_slots[i].query);
            s_occ_slots[i].query = NULL;
        }
        s_occ_slots[i].in_use = 0;
        s_occ_slots[i].pending = 0;
    }
}

/* FUNCTION: 0x445600 */
void func_445600(int number) {
    (void)number;
    s_flare_pool = create_memory_pool("Flare Rendering System");
    memset(s_lens_bufs, 0, sizeof(s_lens_bufs));
    memset(s_lens_textures, 0, sizeof(s_lens_textures));
    memset(s_flare_textures, 0, sizeof(s_flare_textures));
    memset(s_flare_refl_textures, 0, sizeof(s_flare_refl_textures));
    memset(s_ring_vbs, 0, sizeof(s_ring_vbs));
    memset(s_occ_slots, 0, sizeof(s_occ_slots));

    create_flare_buffers();
    s_flare_lists_mem = (LIGHT_FLARE **)safe_malloc_aligned_memory(
        s_flare_pool, MAX_FLARE_LISTS * MAX_FLARE_TYPES * (int)sizeof(LIGHT_FLARE *), 0);
    if (s_flare_lists_mem)
        memset(s_flare_lists_mem, 0, (size_t)(MAX_FLARE_LISTS * MAX_FLARE_TYPES) * sizeof(LIGHT_FLARE *));
    data_81f61c = NULL;
    s_flare_list_used = 0;
    s_lens_enabled = 0;
}

/* FUNCTION: 0x445690 */
void func_445690(void) {
    destroy_flare_buffers();
    if (s_flare_lists_mem) {
        safe_free(s_flare_pool, s_flare_lists_mem);
        s_flare_lists_mem = NULL;
    }
    destroy_occlusion_slots();
}

/* FUNCTION: 0x445990 */
void func_445990(void) {
    for (int i = 0; i < MAX_FLARE_TYPES; i++) {
        s_flare_textures[i] = NULL;
        s_flare_refl_textures[i] = NULL;
    }
}

/* FUNCTION: 0x4459b0 */
void func_4459b0(int flare_type, void *texture, void *specular_texture) {
    if (flare_type >= 0 && flare_type < MAX_FLARE_TYPES) {
        s_flare_textures[flare_type] = texture;
        s_flare_refl_textures[flare_type] = specular_texture;
    }
}

/* FUNCTION: 0x4459c0 */
void func_4459c0(int reflection, void *texture) {
    if (reflection >= 0 && reflection < 2) {
        s_lens_textures[reflection] = texture;
    }
}

/* FUNCTION: 0x4459d0 */
void func_4459d0(void) {
    s_flare_list_used = 0;
}

/* FUNCTION: 0x4459e0 */
void *func_4459e0(void) {
    if (!s_flare_lists_mem || s_flare_list_used >= MAX_FLARE_LISTS) return NULL;
    LIGHT_FLARE **list = &s_flare_lists_mem[s_flare_list_used * MAX_FLARE_TYPES];
    for (int i = 0; i < MAX_FLARE_TYPES; i++) list[i] = NULL;
    s_flare_list_used++;
    return (void *)list;
}

/* FUNCTION: 0x445a30 */
void func_445a30(void *flare_list) {
    data_81f61c = (LIGHT_FLARE **)flare_list;
}

static FLARE_VERTEX *get_flare_verts(int vert_offset) {
    if (!s_vb_locked) {
        s_vb_locked = 1;
        s_vb_ptr = (FLARE_VERTEX *)lock_d3d_vertex_buffer(s_ring_vbs[s_ring_index], 0, 0x2a000, 0);
    }
    if (!s_vb_ptr) return NULL;
    return s_vb_ptr + vert_offset;
}

static int project_flare_to_screen(VECTOR *world_pos, VECTOR *out_screen, float z_bias, int clip_vp) {
    MATRIX4 proj;
    VECTOR rel, rel_bias, clip;
    get_d3d_projection_matrix(&proj);
    get_position_3d_relative_position(world_pos, &rel);
    rel.w = 1.0f;
    if (rel.z < 1.0e-4f) return 0;

    rel_bias = rel;
    rel_bias.z -= z_bias;

    multiply_4d_matrix_vector(&clip, &proj, &rel);
    if (clip.w <= 1.0e-6f) return 0;
    float rhw = 1.0f / clip.w;
    out_screen->x = clip.x * (s_half_vp_w * rhw) + (ui_viewport.left + s_half_vp_w);
    out_screen->y = clip.y * (-s_half_vp_h * rhw) + (ui_viewport.top + s_half_vp_h);
    out_screen->z = clip.z * rhw;
    out_screen->w = rhw;

    if (clip_vp) {
        float w = ui_viewport.right - ui_viewport.left;
        float h = ui_viewport.bottom - ui_viewport.top;
        if (w <= 0.0f || h <= 0.0f) return 0;
        float nx = (out_screen->x - ui_viewport.left) / w;
        float ny = (out_screen->y - ui_viewport.top) / h;
        if (nx < -0.1f || nx > 1.1f || ny < -0.1f || ny > 1.1f) return 0;
    }

    VECTOR clip_b;
    multiply_4d_matrix_vector(&clip_b, &proj, &rel_bias);
    if (clip_b.w > 1.0e-6f) {
        out_screen->z = clip_b.z / clip_b.w;
    }
    return 1;
}

static void emit_flare_quad(FLARE_VERTEX *v, float cx, float cy, float z, float rhw, float half_x, float half_y, RGB_COLOUR col) {
    float x0 = cx - half_x, x1 = cx + half_x;
    float y0 = cy - half_y, y1 = cy + half_y;

    v[0].x = x0; v[0].y = y0; v[0].z = z; v[0].rhw = rhw; v[0].diffuse = col; v[0].u = 0.0f; v[0].v = 0.0f;
    v[1].x = x1; v[1].y = y0; v[1].z = z; v[1].rhw = rhw; v[1].diffuse = col; v[1].u = 1.0f; v[1].v = 0.0f;
    v[2].x = x1; v[2].y = y1; v[2].z = z; v[2].rhw = rhw; v[2].diffuse = col; v[2].u = 1.0f; v[2].v = 1.0f;
    v[3].x = x1; v[3].y = y1; v[3].z = z; v[3].rhw = rhw; v[3].diffuse = col; v[3].u = 1.0f; v[3].v = 1.0f;
    v[4].x = x0; v[4].y = y1; v[4].z = z; v[4].rhw = rhw; v[4].diffuse = col; v[4].u = 0.0f; v[4].v = 1.0f;
    v[5].x = x0; v[5].y = y0; v[5].z = z; v[5].rhw = rhw; v[5].diffuse = col; v[5].u = 0.0f; v[5].v = 0.0f;
}

static void render_single_flare(LIGHT_FLARE *fl, VECTOR *scr, int *type_count) {
    if (s_quad_count >= 1024) return;
    FLARE_VERTEX *v = get_flare_verts(s_quad_count * 6);
    if (!v) return;

    RGB_COLOUR col = fl->col;
    float sz = fl->size;
    float half_w = sz * (active_3d_environment ? active_3d_environment->height_factor : 400.0f) * scr->w;
    float half_h = half_w;

    if (fl->fixed_size) {
        float vp_h = ui_viewport.bottom - ui_viewport.top;
        half_w = half_h = sz * vp_h;
        float a = (float)col.a * (1.0f / 255.0f);
        col.r = (unsigned char)((float)col.r * a);
        col.g = (unsigned char)((float)col.g * a);
        col.b = (unsigned char)((float)col.b * a);
    }

    if (fl->directional && visual_3d_vp) {
        float dp = vector_xyz_dot_product_function(&fl->facing_vector, &visual_3d_vp->zv);
        if (dp < 0.0f) dp = 0.0f;
        float f4 = dp * dp * dp * dp;
        col.a = (unsigned char)((float)col.a * f4 * fl->unknown_38);
        float a = (float)col.a * (1.0f / 255.0f);
        col.r = (unsigned char)((float)col.r * a);
        col.g = (unsigned char)((float)col.g * a);
        col.b = (unsigned char)((float)col.b * a);
        half_w *= f4;
        half_h *= f4;
    }

    if (fl->distance_fade) {
        float fade = (1.0f - scr->z) * 50.0f;
        if (fade > 1.0f) fade = 1.0f;
        if (fade < 0.0f) fade = 0.0f;
        col.r = (unsigned char)((float)col.r * fade);
        col.g = (unsigned char)((float)col.g * fade);
        col.b = (unsigned char)((float)col.b * fade);
        col.a = (unsigned char)((float)col.a * fade);
    }

    emit_flare_quad(v, scr->x, scr->y, scr->z, scr->w, half_w, half_h, col);
    s_quad_count++;
    (*type_count)++;
}

/* FUNCTION: 0x4463b0 */
void func_4463b0(void) {
    if (!data_81f61c) return;
    int counts[MAX_FLARE_TYPES];
    memset(counts, 0, sizeof(counts));
    s_quad_count = 0;

    func_416a90(1);
    set_d3d_vertex_format(FLARE_FVF);
    set_vertex_shader(-1);
    set_pixel_shader(-1);

    s_half_vp_w = (ui_viewport.right - ui_viewport.left) * 0.5f;
    s_half_vp_h = (ui_viewport.bottom - ui_viewport.top) * 0.5f;

    for (int t = 0; t < MAX_FLARE_TYPES; t++) {
        for (LIGHT_FLARE *fl = data_81f61c[t]; fl; fl = fl->next) {
            VECTOR scr;
            if (project_flare_to_screen(&fl->world_position, &scr, 1.5f, 1)) {
                fl->unknown_38 = 1.0f;
                if (fl->unknown_38 > 0.0f) {
                    render_single_flare(fl, &scr, &counts[t]);
                }
            }
        }
    }

    if (s_vb_locked) {
        s_vb_locked = 0;
        s_vb_ptr = NULL;
        unlock_d3d_vertex_buffer(s_ring_vbs[s_ring_index]);
    }

    if (s_quad_count > 0) {
        set_d3d_render_state_without_flush(0x1b, 1); /* ALPHABLENDENABLE */
        set_d3d_render_state_without_flush(0x0f, 0); /* ALPHATESTENABLE */
        set_d3d_render_state_without_flush(0x13, 2); /* SRCBLEND = ONE */
        set_d3d_render_state_without_flush(0x14, 2); /* DESTBLEND = ONE */
        set_d3d_render_state_without_flush(0x16, 1); /* CULLMODE = NONE */
        set_d3d_render_state_without_flush(0x88, 1); /* COLORVERTEX */
        set_d3d_render_state_without_flush(0x89, 0); /* LIGHTING */
        set_d3d_render_state_without_flush(0x1d, 0); /* SPECULARENABLE */
        set_d3d_render_state_without_flush(0x07, 1); /* ZENABLE */
        set_d3d_render_state_without_flush(0x0e, 0); /* ZWRITEENABLE */

        set_d3d_stream(0, s_ring_vbs[s_ring_index], (int)sizeof(FLARE_VERTEX));
        int base_quad = 0;
        for (int t = 0; t < MAX_FLARE_TYPES; t++) {
            if (counts[t] <= 0) continue;
            if (s_flare_textures[t]) {
                set_d3d_texture_without_flush(0, s_flare_textures[t]);
                set_d3d_sampler_state_without_flush(0, 5, 2);
                set_d3d_sampler_state_without_flush(0, 6, 2);
                set_d3d_sampler_state_without_flush(0, 7, 0);
                set_d3d_texture_stage_state_without_flush(0, 11, 0);
                set_d3d_texture_stage_state_without_flush(0, 1, 4);
                set_d3d_texture_stage_state_without_flush(0, 2, 2);
                set_d3d_texture_stage_state_without_flush(0, 3, 0);
                set_d3d_texture_stage_state_without_flush(0, 4, 4);
                set_d3d_texture_stage_state_without_flush(0, 5, 2);
                set_d3d_texture_stage_state_without_flush(0, 6, 0);
                set_d3d_texture_stage_state_without_flush(1, 1, 1);
                set_d3d_texture_stage_state_without_flush(1, 4, 1);
                draw_d3d_primitives(4, base_quad * 6, counts[t] * 2);
            }
            base_quad += counts[t];
        }
        set_d3d_render_state_without_flush(0x07, 1);
        set_d3d_render_state_without_flush(0x0e, 1);
        s_ring_index = (s_ring_index + 1) % MAX_RING_BUFFERS;
    }
}

/* FUNCTION: 0x446d30 - Sun reflection flare */
void func_446d30(void *texture, VECTOR *position, RGB_COLOUR *colour, float strength) {
    (void)colour;
    if (!texture || !position || !data_7ba4ac || !s_sun_vb || !s_sun_ib) return;

    s_half_vp_w = (ui_viewport.right - ui_viewport.left) * 0.5f;
    s_half_vp_h = (ui_viewport.bottom - ui_viewport.top) * 0.5f;

    /* track_data.sun_position is world-space (cam - dir * far_dist); derive direction from camera */
    VECTOR sun_flat;
    if (visual_3d_vp) {
        sun_flat.x = position->x - visual_3d_vp->position.x;
        sun_flat.y = 0.0f;
        sun_flat.z = position->z - visual_3d_vp->position.z;
    } else {
        sun_flat.x = position->x;
        sun_flat.y = 0.0f;
        sun_flat.z = position->z;
    }
    sun_flat.w = 1.0f;
    if (vector_xyz_sqr_magnitude(&sun_flat) == 0.0f) return;
    vector_xyz_normalise_function(&sun_flat, &sun_flat);

    VECTOR far_pos;
    if (visual_3d_vp) {
        far_pos.x = visual_3d_vp->position.x + sun_flat.x * 1000.0f;
        far_pos.y = visual_3d_vp->position.y;
        far_pos.z = visual_3d_vp->position.z + sun_flat.z * 1000.0f;
    } else {
        far_pos.x = sun_flat.x * 1000.0f;
        far_pos.y = 0.0f;
        far_pos.z = sun_flat.z * 1000.0f;
    }
    far_pos.w = 1.0f;

    VECTOR scr;
    if (!project_flare_to_screen(&far_pos, &scr, 0.0f, 0)) return;

    float half_sz = strength * s_half_vp_w;
    RGB_COLOUR white = { 255, 255, 255, 255 };

    FLARE_VERTEX *v = (FLARE_VERTEX *)lock_d3d_vertex_buffer(s_sun_vb, 0, 4 * (int)sizeof(FLARE_VERTEX), 0);
    if (!v) return;
    v[0].x = scr.x - half_sz; v[0].y = scr.y - half_sz; v[0].z = 0.0f; v[0].rhw = 0.1f; v[0].diffuse = white; v[0].u = 0.0f; v[0].v = 0.0f;
    v[1].x = scr.x + half_sz; v[1].y = scr.y - half_sz; v[1].z = 0.0f; v[1].rhw = 0.1f; v[1].diffuse = white; v[1].u = 1.0f; v[1].v = 0.0f;
    v[2].x = scr.x + half_sz; v[2].y = scr.y + half_sz; v[2].z = 0.0f; v[2].rhw = 0.1f; v[2].diffuse = white; v[2].u = 1.0f; v[2].v = 1.0f;
    v[3].x = scr.x - half_sz; v[3].y = scr.y + half_sz; v[3].z = 0.0f; v[3].rhw = 0.1f; v[3].diffuse = white; v[3].u = 0.0f; v[3].v = 1.0f;
    unlock_d3d_vertex_buffer(s_sun_vb);

    set_d3d_render_state_without_flush(0x1b, 0);
    set_d3d_render_state_without_flush(0x1c, 0);
    set_d3d_render_state_without_flush(0x07, 0);
    set_d3d_render_state_without_flush(0x0e, 0);
    set_d3d_render_state_without_flush(0x18, 0);
    set_d3d_render_state_without_flush(0x16, 3);
    set_d3d_render_state_without_flush(0x89, 0);
    set_d3d_texture_stage_state_without_flush(0, 1, 4);
    set_d3d_texture_stage_state_without_flush(0, 2, 2);
    set_d3d_texture_stage_state_without_flush(0, 3, 0);
    set_d3d_texture_stage_state_without_flush(0, 4, 4);
    set_d3d_texture_stage_state_without_flush(0, 5, 2);
    set_d3d_texture_stage_state_without_flush(0, 6, 0);
    set_d3d_texture_stage_state_without_flush(1, 1, 1);
    set_d3d_texture_stage_state_without_flush(1, 4, 1);
    set_d3d_render_state_without_flush(0xa8, 8);
    set_d3d_texture_without_flush(0, texture);

    func_416a90(1);
    set_d3d_vertex_format(FLARE_FVF);
    set_vertex_shader(-1);
    set_pixel_shader(-1);
    set_d3d_stream(0, s_sun_vb, (int)sizeof(FLARE_VERTEX));
    set_d3d_indices(s_sun_ib, 0);
    draw_d3d_triangle_list(0, 4, 0, 6);

    /* Restore all clobbered render states so draw_3d_scene(0) never inherits ZENABLE=0 / FOG=0 / ALPHAREF=0! */
    set_d3d_render_state_without_flush(0xa8, 7);
    set_d3d_render_state_without_flush(0x07, 1);
    set_d3d_render_state_without_flush(0x0e, 1);
    set_d3d_render_state_without_flush(0x18, 0x7f);
    set_d3d_render_state_without_flush(0x1c, (active_3d_environment && active_3d_environment->fogmode != 2) ? 1u : 0u);
}

/* FUNCTION: 0x4470f0 */
void func_4470f0(int enable) {
    s_lens_enabled = enable;
}

/* FUNCTION: 0x4479a0 - Begin track light flare batch */
void func_4479a0(void *texture) {
    s_track_light_texture = texture;
    s_track_quad_count = 0;
    s_quad_count = 0;
    (void)get_flare_verts(0);
    s_half_vp_w = (ui_viewport.right - ui_viewport.left) * 0.5f;
    s_half_vp_h = (ui_viewport.bottom - ui_viewport.top) * 0.5f;
}

/* FUNCTION: 0x447a00 - Add batch of track light positions (x,y,z,size) */
void func_447a00(int count, VECTOR *positions) {
    if (count <= 0 || !positions) return;
    RGB_COLOUR white = { 255, 255, 255, 255 };
    float hfac = active_3d_environment ? active_3d_environment->height_factor : 400.0f;

    for (int i = 0; i < count; i++) {
        VECTOR scr;
        float size = positions[i].w;
        if (!project_flare_to_screen(&positions[i], &scr, 0.0f, 1)) continue;
        if (s_quad_count >= 1024) break;
        FLARE_VERTEX *v = get_flare_verts(s_quad_count * 6);
        if (!v) break;
        float half = size * hfac * scr.w;
        emit_flare_quad(v, scr.x, scr.y, scr.z, scr.w, half, half, white);
        s_quad_count++;
        s_track_quad_count++;
    }
}

/* FUNCTION: 0x447a60 - Flush track light flare batch */
void func_447a60(void) {
    if (s_vb_locked) {
        s_vb_locked = 0;
        s_vb_ptr = NULL;
        unlock_d3d_vertex_buffer(s_ring_vbs[s_ring_index]);
    }
    if (s_track_quad_count <= 0 || !s_track_light_texture) return;

    func_416a90(1);
    set_d3d_vertex_format(FLARE_FVF);
    set_vertex_shader(-1);
    set_pixel_shader(-1);

    set_d3d_render_state_without_flush(0x1b, 1);
    set_d3d_render_state_without_flush(0x0f, 0);
    set_d3d_render_state_without_flush(0x13, 2);
    set_d3d_render_state_without_flush(0x14, 2);
    set_d3d_render_state_without_flush(0x16, 1);
    set_d3d_render_state_without_flush(0x88, 1);
    set_d3d_render_state_without_flush(0x89, 0);
    set_d3d_render_state_without_flush(0x1d, 0);
    set_d3d_render_state_without_flush(0x07, 1);
    set_d3d_render_state_without_flush(0x0e, 0);

    set_d3d_stream(0, s_ring_vbs[s_ring_index], (int)sizeof(FLARE_VERTEX));
    set_d3d_texture_without_flush(0, s_track_light_texture);
    set_d3d_sampler_state_without_flush(0, 5, 2);
    set_d3d_sampler_state_without_flush(0, 6, 2);
    set_d3d_sampler_state_without_flush(0, 7, 0);
    set_d3d_texture_stage_state_without_flush(0, 11, 0);
    set_d3d_texture_stage_state_without_flush(0, 1, 4);
    set_d3d_texture_stage_state_without_flush(0, 2, 2);
    set_d3d_texture_stage_state_without_flush(0, 3, 0);
    set_d3d_texture_stage_state_without_flush(0, 4, 4);
    set_d3d_texture_stage_state_without_flush(0, 5, 2);
    set_d3d_texture_stage_state_without_flush(0, 6, 0);
    set_d3d_texture_stage_state_without_flush(1, 1, 1);
    set_d3d_texture_stage_state_without_flush(1, 4, 1);

    draw_d3d_primitives(4, 0, s_track_quad_count * 2);

    set_d3d_render_state_without_flush(0x07, 1);
    set_d3d_render_state_without_flush(0x0e, 1);
    s_ring_index = (s_ring_index + 1) % MAX_RING_BUFFERS;
    s_track_quad_count = 0;
}
