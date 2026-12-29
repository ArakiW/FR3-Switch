#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct Fr3SwitchConfig {
    /* Tab 0: Display */
    int aspect_mode;        /* 0 = 16:9 True Widescreen (Hor+), 1 = 4:3 Classic (Pillarbox) */
    int menu_wide_wings;    /* 1 = Seamless wide wings & extended bars, 0 = 4:3 pillarboxed menus */
    int fov_offset_deg;     /* -10 .. +20 (default 0) */
    int aniso_level;        /* 1, 2, 4, 8, 16 (default 8) */
    int bilinear_filter;    /* 1 = Linear (default), 0 = Point */
    int fps_cap;            /* 60 (default), 40, 30, 0 = uncapped */
    int gamma_pct;          /* 80 .. 130 (default 100 = 1.00) */
    int show_hud_pill;      /* 1 = Show top-left Switch status bar, 0 = Hide */

    /* Tab 1: Graphics & Effects */
    int shadows_enabled;    /* 1 = On (default), 0 = Off */
    int envmap_enabled;     /* 1 = On (default), 0 = Off */
    int particles_mode;     /* 2 = Full (default), 1 = Reduced, 0 = Off */
    int hud_layout_mode;    /* 0 = 16:9 Edge-Anchored (default), 1 = 4:3 Centered Safe Zone */
    int mirror_mode;        /* 0 = Game Default, 1 = Force On, 2 = Force Off */
    int draw_dist_idx;      /* 0 = 1.0x (800m), 1 = 1.5x (1200m), 2 = 2.0x (1600m) */

    /* Tab 2: Language & System */
    int save_slot_mode;     /* 0 = Personal Save (savedata/), 1 = 100% Full Unlock Save (savedata_full/) */
    int language_mode;      /* 1 = Simplified Chinese (default), 0 = English */
    int cjk_font_scale_pct; /* 90, 100 (default), 110 */
    int master_volume_pct;  /* 0 .. 100 (default 100) */
    int gyro_steer_enabled; /* 1 = 6-Axis Gyro Steering Wheel ON (default), 0 = OFF */
    int gyro_sensitivity_pct; /* 50 .. 200 (default 100 = 1.0x) */

    /* Runtime revision counters (bumped on live setting changes) */
    uint32_t sampler_rev;
    uint32_t lang_rev;
    uint32_t ui_layout_rev;
} Fr3SwitchConfig;

extern Fr3SwitchConfig g_fr3_cfg;

void fr3_cfg_set_defaults(void);
void fr3_cfg_load(void);
int  fr3_cfg_save(void);

/* Fast inline-style query helpers callable from C game sources */
int   fr3_cfg_is_43(void);
int   fr3_cfg_is_wide_menu(void);
int   fr3_cfg_is_zh_cn(void);
float fr3_cfg_ui_x0(void);
float fr3_cfg_ui_w(void);
float fr3_cfg_ui_h(void);
float fr3_cfg_scale_1to1(void);
float fr3_cfg_fov_offset_rad(void);
float fr3_cfg_gamma(void);
float fr3_cfg_master_volume(void);
int   fr3_cfg_gyro_enabled(void);
float fr3_cfg_gyro_sensitivity(void);
float fr3_cfg_draw_distance_scale(void);
int   fr3_cfg_effective_screen_mode(int profile_mode);

/* Called when language_mode changes live from the Switch submenu */
void fr3_cfg_request_language_reload(void);
int  fr3_cfg_consume_language_reload(void);

/* Dual-save switcher (0 = Personal Save, 1 = 100% Full Save) */
int  fr3_cfg_is_full_save(void);
int  fr3_cfg_get_displayed_save_mode(void);
void fr3_cfg_request_save_switch(int target_mode);
int  fr3_cfg_consume_save_switch(int *out_target_mode);

#ifdef __cplusplus
}
#endif
