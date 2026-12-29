// Native Nintendo Switch replacement for #48 (\modules5\graphics\pc\dirdraw.c).
// Owns data_5b36f0 (D3D_OBJECT* + D3D_STATE) and aliases data_5b36f4 = data_5b36f0 + 8
// so all 20 upstream graphics files see the exact same canonical LP64 D3D_STATE!

#include "fr3_d3d9_deko.h"
#include "../platform/fr3_switch_cfg.h"
#include <cstdint>
#include <cstring>

extern "C" {

void fr3_switch_log(const char *fmt, ...);
bool fr3_switch_is_quitting(void);
int fr3_win32_is_quitting(void);
void fr3_reload_language_live(void);
void fr3_apply_save_switch_live(int target_mode);
void select_renderer(void);
void initialise_vertex_shaders(void);
void initialise_pixel_shaders(void);

// Global D3D state block:
//   data_5b36f0 -> &data_5b36f0.d3d (offset 0)
//   data_5b36f4 -> &data_5b36f0.state (offset 8, aliased via assembler .set!)
//   Every field referenced by raw address across upstream files (data_5b3704..data_5b377c)
//   is aliased directly to its exact canonical LP64 offset inside data_5b36f0!
FR3_D3D_GLOBAL_BLOCK data_5b36f0{};
static_assert(offsetof(FR3_D3D_GLOBAL_BLOCK, state) == 0x08);
static_assert(offsetof(FR3_D3D_GLOBAL_BLOCK, state) + offsetof(FR3_D3D_STATE_CANONICAL, screen_surface)      == 0x28);
static_assert(offsetof(FR3_D3D_GLOBAL_BLOCK, state) + offsetof(FR3_D3D_STATE_CANONICAL, screen_texture)      == 0x38);
static_assert(offsetof(FR3_D3D_GLOBAL_BLOCK, state) + offsetof(FR3_D3D_STATE_CANONICAL, x_28)                == 0x4c);
static_assert(offsetof(FR3_D3D_GLOBAL_BLOCK, state) + offsetof(FR3_D3D_STATE_CANONICAL, x_3c)                == 0x60);
static_assert(offsetof(FR3_D3D_GLOBAL_BLOCK, state) + offsetof(FR3_D3D_STATE_CANONICAL, adapter_format)      == 0x64);
static_assert(offsetof(FR3_D3D_GLOBAL_BLOCK, state) + offsetof(FR3_D3D_STATE_CANONICAL, x_44)                == 0x68);
static_assert(offsetof(FR3_D3D_GLOBAL_BLOCK, state) + offsetof(FR3_D3D_STATE_CANONICAL, compressed_textures) == 0x70);
static_assert(offsetof(FR3_D3D_GLOBAL_BLOCK, state) + offsetof(FR3_D3D_STATE_CANONICAL, mip_filter)          == 0x94);
static_assert(offsetof(FR3_D3D_GLOBAL_BLOCK, state) + offsetof(FR3_D3D_STATE_CANONICAL, render_to_argb)      == 0x98);
static_assert(offsetof(FR3_D3D_GLOBAL_BLOCK, state) + offsetof(FR3_D3D_STATE_CANONICAL, depth_24_stencil_8)  == 0xa4);
static_assert(offsetof(FR3_D3D_GLOBAL_BLOCK, state) + offsetof(FR3_D3D_STATE_CANONICAL, depth_16)            == 0xa8);
static_assert(offsetof(FR3_D3D_GLOBAL_BLOCK, state) + offsetof(FR3_D3D_STATE_CANONICAL, non_square_textures) == 0xac);
__asm__(
    ".global data_5b36f4\n.set data_5b36f4, data_5b36f0 + 0x08\n"
    ".global data_5b3704\n.set data_5b3704, data_5b36f0 + 0x28\n"
    ".global data_5b370c\n.set data_5b370c, data_5b36f0 + 0x38\n"
    ".global data_5b371c\n.set data_5b371c, data_5b36f0 + 0x4c\n"
    ".global data_5b3730\n.set data_5b3730, data_5b36f0 + 0x60\n"
    ".global data_5b3734\n.set data_5b3734, data_5b36f0 + 0x64\n"
    ".global data_5b3738\n.set data_5b3738, data_5b36f0 + 0x68\n"
    ".global data_5b3740\n.set data_5b3740, data_5b36f0 + 0x70\n"
    ".global data_5b3764\n.set data_5b3764, data_5b36f0 + 0x94\n"
    ".global data_5b3768\n.set data_5b3768, data_5b36f0 + 0x98\n"
    ".global data_5b3774\n.set data_5b3774, data_5b36f0 + 0xa4\n"
    ".global data_5b3778\n.set data_5b3778, data_5b36f0 + 0xa8\n"
    ".global data_5b377c\n.set data_5b377c, data_5b36f0 + 0xac\n"
);

void *Direct3DCreate9(uint32_t /*sdk_version*/) {
    return fr3_deko_get_d3d_object();
}

// Display globals exported by original dirdraw.c
int data_5b34a4 = 1280; // display width
int data_5b34a8 = 720;  // display height
int data_5b36dc = 0;    // adapter index
int data_58c850 = 1;    // device active
int data_58c870 = 0;    // fullscreen/window mode flag read by d3dcaps.c
void *main_screen = nullptr;

// Lost/restore callback registry (func_413b20)
namespace {
struct LostRestoreCb {
    void (*lost)(void);
    void (*restore)(void);
};
LostRestoreCb g_lr_cbs[64]{};
int g_lr_count = 0;
void (*g_focus_lost_cb)(void) = nullptr;
void (*g_focus_restored_cb)(void) = nullptr;
int g_display_ready = 0;
} // namespace

// FUNCTION: 0x4120b0
void func_4120b0(int fullscreen) {
    data_5b36f0.state.x_3c = fullscreen;
}

// FUNCTION: 0x412540
void func_412540(void * /*window*/) {}

// FUNCTION: 0x412550 (LockTexture)
int func_412550(void *texture, int level, unsigned char **data, int *pitch) {
    return fr3_deko_lock_texture(texture, level, data, pitch);
}

// FUNCTION: 0x4125f0 (UnlockTexture)
int func_4125f0(void *texture, int level) {
    return fr3_deko_unlock_texture(texture, level);
}

// FUNCTION: 0x412640 (LockSurface)
int func_412640(void *surface, unsigned char **data, int *pitch) {
    return fr3_deko_lock_surface(surface, data, pitch);
}

// FUNCTION: 0x412740 (UnlockSurface)
int func_412740(void *surface) {
    return fr3_deko_unlock_surface(surface);
}

// FUNCTION: 0x4127a0 (LockCubeTexture)
int func_4127a0(void *texture, int face, unsigned char **data, int *pitch) {
    return fr3_deko_lock_cube_texture(texture, face, data, pitch);
}

// FUNCTION: 0x412840 (UnlockCubeTexture)
int func_412840(void *texture, int face) {
    return fr3_deko_unlock_cube_texture(texture, face);
}

// FUNCTION: 0x412890 (Present / Flip)
int func_412890(void) {
    if (fr3_cfg_consume_language_reload()) {
        fr3_reload_language_live();
    }
    int target_save_mode = 0;
    if (fr3_cfg_consume_save_switch(&target_save_mode)) {
        fr3_apply_save_switch_live(target_save_mode);
    }
    fr3_deko_present();
    // Main thread pumps appletMainLoop() + padUpdate() in GetMessageA(); game thread ONLY reads atomic quit flag!
    if (fr3_switch_is_quitting() || fr3_win32_is_quitting()) {
        extern int game_finished;
        game_finished = 1;
    }
    return 1;
}

// FUNCTION: 0x413010 (is display active)
int func_413010(void) {
    return g_display_ready;
}

// FUNCTION: 0x413110 (shutdown display)
void func_413110(void) {
    if (!g_display_ready) return;
    fr3_deko_shutdown();
    g_display_ready = 0;
    data_58c850 = 0;
}

// FUNCTION: 0x413230 (init display & create D3D9 deko3d device)
void func_413230(int width, int height, int /*colour_depth*/, int /*mode*/) {
    // Always target native Switch 1280x720 for sharp 60 FPS presentation
    int w = (width > 0) ? width : 1280;
    int h = (height > 0) ? height : 720;
    if (w < 640 || h < 480) { w = 1280; h = 720; }
    data_5b34a4 = w;
    data_5b34a8 = h;

    fr3_deko_init(1280, 720);

    data_5b36f0.d3d = fr3_deko_get_d3d_object();
    auto &st = data_5b36f0.state;
    std::memset(&st, 0, sizeof(st));
    st.device = fr3_deko_get_d3d_device();
    st.back_buffer = fr3_deko_get_backbuffer_surface();
    st.zbuffer = fr3_deko_get_depth_surface();
    st.adapter_format = 22; // X8R8G8B8
    st.x_44 = 22;           // Backbuffer pixel format = X8R8G8B8 (enables full 32-bit texture_formats in textsys.c!)
    st.compressed_textures = 1;
    st.vertex_shaders = 1;
    st.pixel_shaders_supported = 1;
    st.pixel_shaders_2_supported = 1;
    st.hardware_transform = 1;
    st.colour_write = 1;
    st.alpha_flip = 1;
    st.destination_alpha = 1;
    st.windowed_alpha = 1;
    st.mip_filter = 1;
    st.render_to_argb = 1;
    st.large_textures = 1;
    st.simultaneous_textures = 8;
    st.depth_24_stencil_8 = 1;
    st.depth_16 = 1;
    st.non_square_textures = 1;
    st.odd_sized_textures = 1;
    st.multiply_add = 1;
    st.three_textures = 1;
    st.maximum_texture_width = 4096;
    st.maximum_texture_height = 4096;
    st.blend_operation = 1;
    st.occlusion_query = 1;

    select_renderer();
    g_display_ready = 1;
    data_58c850 = 1;
    initialise_vertex_shaders();
    initialise_pixel_shaders();
    fr3_switch_log("[DIRDRAW] Switch display ready %dx%d (D3D_STATE populated, renderer=%d, VS+PS initialized)", w, h, data_58c870);
}

// FUNCTION: 0x413830 (restore device)
void func_413830(void) {}

// FUNCTION: 0x413a30 (display refresh rate in Hz, read by timeaccl.c fixed-framerate selector!)
int func_413a30(void) { return 60; }

// FUNCTION: 0x413ad0 (create offscreen surface)
void *func_413ad0(int width, int height, int flag) {
    return fr3_deko_create_offscreen_surface(width, height, flag);
}

// FUNCTION: 0x413b10 (release offscreen surface)
void func_413b10(void *surface) {
    fr3_deko_release_surface(surface);
}

// FUNCTION: 0x413b20 (register lost/restore callbacks)
void func_413b20(void (*lost_function)(void), void (*restore_function)(void)) {
    if (g_lr_count < 64) {
        g_lr_cbs[g_lr_count++] = {lost_function, restore_function};
    }
}

// FUNCTION: 0x413bf0 / 0x413c00 (focus lost / focus restored callbacks, NOT per-frame present hooks!)
void func_413bf0(void (*function)(void)) { g_focus_lost_cb = function; }
void func_413c00(void (*function)(void)) { g_focus_restored_cb = function; }

// FUNCTION: 0x413e90
void func_413e90(void) {}

} // extern "C"
