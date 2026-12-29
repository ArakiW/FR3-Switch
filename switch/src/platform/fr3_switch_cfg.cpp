#include "fr3_switch_cfg.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>

extern "C" void fr3_switch_log(const char *fmt, ...);

static constexpr const char *kCfgPath    = "sdmc:/switch/fr3/fr3_switch.cfg";
static constexpr const char *kCfgTmpPath = "sdmc:/switch/fr3/fr3_switch.cfg.tmp";

Fr3SwitchConfig g_fr3_cfg{};
static std::atomic<int> g_lang_reload_pending{0};
static std::atomic<int> g_save_switch_pending{-1};

static int ClampInt(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static void SanitizeConfig(void) {
    g_fr3_cfg.aspect_mode        = (g_fr3_cfg.aspect_mode == 1) ? 1 : 0;
    g_fr3_cfg.menu_wide_wings    = (g_fr3_cfg.menu_wide_wings != 0) ? 1 : 0;
    g_fr3_cfg.fov_offset_deg     = ClampInt(g_fr3_cfg.fov_offset_deg, -10, 20);
    if (g_fr3_cfg.aniso_level != 1 && g_fr3_cfg.aniso_level != 2 &&
        g_fr3_cfg.aniso_level != 4 && g_fr3_cfg.aniso_level != 8 &&
        g_fr3_cfg.aniso_level != 16) {
        g_fr3_cfg.aniso_level = 8;
    }
    g_fr3_cfg.bilinear_filter    = (g_fr3_cfg.bilinear_filter != 0) ? 1 : 0;
    if (g_fr3_cfg.fps_cap != 0 && g_fr3_cfg.fps_cap != 30 &&
        g_fr3_cfg.fps_cap != 40 && g_fr3_cfg.fps_cap != 60) {
        g_fr3_cfg.fps_cap = 60;
    }
    g_fr3_cfg.gamma_pct          = ClampInt(g_fr3_cfg.gamma_pct, 80, 130);
    g_fr3_cfg.show_hud_pill      = (g_fr3_cfg.show_hud_pill != 0) ? 1 : 0;

    g_fr3_cfg.shadows_enabled    = (g_fr3_cfg.shadows_enabled != 0) ? 1 : 0;
    g_fr3_cfg.envmap_enabled     = (g_fr3_cfg.envmap_enabled != 0) ? 1 : 0;
    g_fr3_cfg.particles_mode     = ClampInt(g_fr3_cfg.particles_mode, 0, 2);
    g_fr3_cfg.hud_layout_mode    = (g_fr3_cfg.hud_layout_mode == 1) ? 1 : 0;
    g_fr3_cfg.mirror_mode        = ClampInt(g_fr3_cfg.mirror_mode, 0, 2);
    g_fr3_cfg.draw_dist_idx      = ClampInt(g_fr3_cfg.draw_dist_idx, 0, 2);

    g_fr3_cfg.save_slot_mode     = (g_fr3_cfg.save_slot_mode != 0) ? 1 : 0;
    g_fr3_cfg.language_mode      = (g_fr3_cfg.language_mode != 0) ? 1 : 0;
    if (g_fr3_cfg.cjk_font_scale_pct != 90 &&
        g_fr3_cfg.cjk_font_scale_pct != 100 &&
        g_fr3_cfg.cjk_font_scale_pct != 110) {
        g_fr3_cfg.cjk_font_scale_pct = 100;
    }
    g_fr3_cfg.master_volume_pct  = ClampInt(g_fr3_cfg.master_volume_pct, 0, 100);
    g_fr3_cfg.gyro_steer_enabled = (g_fr3_cfg.gyro_steer_enabled != 0) ? 1 : 0;
    g_fr3_cfg.gyro_sensitivity_pct = ClampInt(g_fr3_cfg.gyro_sensitivity_pct, 50, 200);
}

extern "C" {

void fr3_cfg_set_defaults(void) {
    g_fr3_cfg.aspect_mode        = 0;   /* 16:9 True Hor+ Widescreen */
    g_fr3_cfg.menu_wide_wings    = 1;   /* Seamless GT4R-style wide wings + extended strips */
    g_fr3_cfg.fov_offset_deg     = 0;
    g_fr3_cfg.aniso_level        = 8;
    g_fr3_cfg.bilinear_filter    = 1;
    g_fr3_cfg.fps_cap            = 60;
    g_fr3_cfg.gamma_pct          = 100;
    g_fr3_cfg.show_hud_pill      = 1;

    g_fr3_cfg.shadows_enabled    = 1;
    g_fr3_cfg.envmap_enabled     = 1;
    g_fr3_cfg.particles_mode     = 2;
    g_fr3_cfg.hud_layout_mode    = 0;   /* 16:9 edge-anchored HUD */
    g_fr3_cfg.mirror_mode        = 0;   /* Game default */
    g_fr3_cfg.draw_dist_idx      = 0;   /* 1.0x */

    g_fr3_cfg.save_slot_mode     = 0;   /* 0 = Personal Save (My Save), 1 = 100% Full Unlock Save */
    g_fr3_cfg.language_mode      = 1;   /* Simplified Chinese complete localization */
    g_fr3_cfg.cjk_font_scale_pct = 100;
    g_fr3_cfg.master_volume_pct  = 100;
    g_fr3_cfg.gyro_steer_enabled = 1;   /* 6-Axis Gyro Steering Wheel enabled by default */
    g_fr3_cfg.gyro_sensitivity_pct = 100;

    g_fr3_cfg.sampler_rev++;
    g_fr3_cfg.ui_layout_rev++;
}

void fr3_cfg_load(void) {
    fr3_cfg_set_defaults();
    FILE *fp = std::fopen(kCfgPath, "r");
    if (!fp) {
        fr3_switch_log("[CFG] No %s found; using defaults (16:9 Hor+, zh_CN, 60FPS)", kCfgPath);
        return;
    }
    char line[256];
    while (std::fgets(line, sizeof(line), fp)) {
        char *eq = std::strchr(line, '=');
        if (!eq || line[0] == '#' || line[0] == ';') continue;
        *eq = '\0';
        const char *k = line;
        int val = std::atoi(eq + 1);
        if (std::strcmp(k, "aspect_mode") == 0)        g_fr3_cfg.aspect_mode = val;
        else if (std::strcmp(k, "menu_wide_wings") == 0)    g_fr3_cfg.menu_wide_wings = val;
        else if (std::strcmp(k, "fov_offset_deg") == 0)     g_fr3_cfg.fov_offset_deg = val;
        else if (std::strcmp(k, "aniso_level") == 0)        g_fr3_cfg.aniso_level = val;
        else if (std::strcmp(k, "bilinear_filter") == 0)    g_fr3_cfg.bilinear_filter = val;
        else if (std::strcmp(k, "fps_cap") == 0)            g_fr3_cfg.fps_cap = val;
        else if (std::strcmp(k, "gamma_pct") == 0)          g_fr3_cfg.gamma_pct = val;
        else if (std::strcmp(k, "show_hud_pill") == 0)      g_fr3_cfg.show_hud_pill = val;
        else if (std::strcmp(k, "shadows_enabled") == 0)    g_fr3_cfg.shadows_enabled = val;
        else if (std::strcmp(k, "envmap_enabled") == 0)     g_fr3_cfg.envmap_enabled = val;
        else if (std::strcmp(k, "particles_mode") == 0)     g_fr3_cfg.particles_mode = val;
        else if (std::strcmp(k, "hud_layout_mode") == 0)    g_fr3_cfg.hud_layout_mode = val;
        else if (std::strcmp(k, "mirror_mode") == 0)        g_fr3_cfg.mirror_mode = val;
        else if (std::strcmp(k, "draw_dist_idx") == 0)      g_fr3_cfg.draw_dist_idx = val;
        else if (std::strcmp(k, "save_slot_mode") == 0)     g_fr3_cfg.save_slot_mode = val;
        else if (std::strcmp(k, "language_mode") == 0)      g_fr3_cfg.language_mode = val;
        else if (std::strcmp(k, "cjk_font_scale_pct") == 0) g_fr3_cfg.cjk_font_scale_pct = val;
        else if (std::strcmp(k, "master_volume_pct") == 0)  g_fr3_cfg.master_volume_pct = val;
        else if (std::strcmp(k, "gyro_steer_enabled") == 0) g_fr3_cfg.gyro_steer_enabled = val;
        else if (std::strcmp(k, "gyro_sensitivity_pct") == 0) g_fr3_cfg.gyro_sensitivity_pct = val;
    }
    std::fclose(fp);
    SanitizeConfig();
    g_fr3_cfg.sampler_rev++;
    g_fr3_cfg.ui_layout_rev++;
    fr3_switch_log("[CFG] Loaded %s (aspect=%s wings=%d lang=%s save=%s fps=%d af=%dx)",
                   kCfgPath,
                   g_fr3_cfg.aspect_mode ? "4:3" : "16:9",
                   g_fr3_cfg.menu_wide_wings,
                   g_fr3_cfg.language_mode ? "zh_CN" : "en_UK",
                   g_fr3_cfg.save_slot_mode ? "FULL_100" : "PERSONAL",
                   g_fr3_cfg.fps_cap,
                   g_fr3_cfg.aniso_level);
}

int fr3_cfg_save(void) {
    SanitizeConfig();
    mkdir("sdmc:/switch", 0777);
    mkdir("sdmc:/switch/fr3", 0777);
    FILE *fp = std::fopen(kCfgTmpPath, "w");
    if (!fp) return 0;
    std::fprintf(fp,
        "# Ford Racing 3 Switch Edition Configuration\n"
        "aspect_mode=%d\n"
        "menu_wide_wings=%d\n"
        "fov_offset_deg=%d\n"
        "aniso_level=%d\n"
        "bilinear_filter=%d\n"
        "fps_cap=%d\n"
        "gamma_pct=%d\n"
        "show_hud_pill=%d\n"
        "shadows_enabled=%d\n"
        "envmap_enabled=%d\n"
        "particles_mode=%d\n"
        "hud_layout_mode=%d\n"
        "mirror_mode=%d\n"
        "draw_dist_idx=%d\n"
        "save_slot_mode=%d\n"
        "language_mode=%d\n"
        "cjk_font_scale_pct=%d\n"
        "master_volume_pct=%d\n"
        "gyro_steer_enabled=%d\n"
        "gyro_sensitivity_pct=%d\n",
        g_fr3_cfg.aspect_mode,
        g_fr3_cfg.menu_wide_wings,
        g_fr3_cfg.fov_offset_deg,
        g_fr3_cfg.aniso_level,
        g_fr3_cfg.bilinear_filter,
        g_fr3_cfg.fps_cap,
        g_fr3_cfg.gamma_pct,
        g_fr3_cfg.show_hud_pill,
        g_fr3_cfg.shadows_enabled,
        g_fr3_cfg.envmap_enabled,
        g_fr3_cfg.particles_mode,
        g_fr3_cfg.hud_layout_mode,
        g_fr3_cfg.mirror_mode,
        g_fr3_cfg.draw_dist_idx,
        g_fr3_cfg.save_slot_mode,
        g_fr3_cfg.language_mode,
        g_fr3_cfg.cjk_font_scale_pct,
        g_fr3_cfg.master_volume_pct,
        g_fr3_cfg.gyro_steer_enabled,
        g_fr3_cfg.gyro_sensitivity_pct);
    std::fflush(fp);
    int ok = (std::fclose(fp) == 0);
    if (ok) {
        unlink(kCfgPath);
        ok = (rename(kCfgTmpPath, kCfgPath) == 0);
    }
    fr3_switch_log("[CFG] Save %s -> %s", kCfgPath, ok ? "OK" : "FAILED");
    return ok;
}

int fr3_cfg_is_43(void) {
    return g_fr3_cfg.aspect_mode == 1;
}

int fr3_cfg_is_wide_menu(void) {
    return (g_fr3_cfg.aspect_mode == 0 && g_fr3_cfg.menu_wide_wings != 0) ? 1 : 0;
}

int fr3_cfg_is_zh_cn(void) {
    return g_fr3_cfg.language_mode != 0;
}

/* Logical 4:3 UI canvas inside 1280x720 physical framebuffer:
 * Always exact 960x720 centered at x=160 (exact 1.5x square pixel scale from 640x480!). */
float fr3_cfg_ui_x0(void) { return 160.0f; }
float fr3_cfg_ui_w(void)  { return 960.0f; }
float fr3_cfg_ui_h(void)  { return 720.0f; }
float fr3_cfg_scale_1to1(void) { return 1.5f; }

float fr3_cfg_fov_offset_rad(void) {
    return static_cast<float>(g_fr3_cfg.fov_offset_deg) * (3.14159265f / 180.0f);
}

float fr3_cfg_gamma(void) {
    return static_cast<float>(g_fr3_cfg.gamma_pct) * 0.01f;
}

float fr3_cfg_master_volume(void) {
    return static_cast<float>(g_fr3_cfg.master_volume_pct) * 0.01f;
}

int fr3_cfg_gyro_enabled(void) {
    return g_fr3_cfg.gyro_steer_enabled != 0 ? 1 : 0;
}

float fr3_cfg_gyro_sensitivity(void) {
    return static_cast<float>(g_fr3_cfg.gyro_sensitivity_pct) * 0.01f;
}

float fr3_cfg_draw_distance_scale(void) {
    if (g_fr3_cfg.draw_dist_idx == 2) return 2.0f;
    if (g_fr3_cfg.draw_dist_idx == 1) return 1.5f;
    return 1.0f;
}

int fr3_cfg_effective_screen_mode(int /*profile_mode*/) {
    /* Return 2 (16:9) when in 16:9 mode, 1 (4:3) when in 4:3 pillarbox mode */
    return (g_fr3_cfg.aspect_mode == 0) ? 2 : 1;
}

void fr3_cfg_request_language_reload(void) {
    g_lang_reload_pending.store(1, std::memory_order_release);
}

int fr3_cfg_consume_language_reload(void) {
    return g_lang_reload_pending.exchange(0, std::memory_order_acq_rel);
}

int fr3_cfg_is_full_save(void) {
    return g_fr3_cfg.save_slot_mode != 0 ? 1 : 0;
}

int fr3_cfg_get_displayed_save_mode(void) {
    int pend = g_save_switch_pending.load(std::memory_order_acquire);
    if (pend == 0 || pend == 1) return pend;
    return g_fr3_cfg.save_slot_mode != 0 ? 1 : 0;
}

void fr3_cfg_request_save_switch(int target_mode) {
    g_save_switch_pending.store(target_mode ? 1 : 0, std::memory_order_release);
}

int fr3_cfg_consume_save_switch(int *out_target_mode) {
    int v = g_save_switch_pending.exchange(-1, std::memory_order_acq_rel);
    if (v == 0 || v == 1) {
        if (out_target_mode) *out_target_mode = v;
        return 1;
    }
    return 0;
}

} // extern "C"
