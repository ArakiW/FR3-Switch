#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Returns 1 if the Switch interactive submenu is currently open (input intercepted). */
int  fr3_overlay_is_open(void);

/* Set/toggle submenu open state. */
void fr3_overlay_set_open(int open);

/* Show a temporary on-screen notification toast (UTF-8). */
void fr3_overlay_show_toast(const char *utf8_text, int is_success, uint32_t duration_ms);

/* Poll Switch buttons & stick from fr3_input_poll_switch().
 * Returns 1 if the submenu consumed the input (game should receive empty input), 0 otherwise. */
int  fr3_overlay_handle_pad(uint64_t buttons, int32_t stick_x, int32_t stick_y);

/* Push live FPS / frame-time / draw count telemetry from fr3_deko_present(). */
void fr3_overlay_update_telemetry(float fps, float frame_ms, uint32_t draws);

/* Prepare CPU RGBA8 overlay texture for deko3d compositing onto the 1280x720 swapchain.
 * Returns pointer to tightly-packed RGBA8 buffer (pitch = (*out_w) * 4), or NULL if nothing to draw.
 * `*out_gen` increments ONLY when pixels change so GPU upload happens strictly on dirty frames! */
const uint8_t *fr3_overlay_prepare_rgba(uint32_t *out_w, uint32_t *out_h,
                                        float *out_dst_x, float *out_dst_y,
                                        uint32_t *out_gen, int *out_is_menu);

/* Control the 3-second boot dedication splash screen ("由 ArakiW 敬献"). */
void fr3_overlay_set_boot_splash(int active, float brightness);
int  fr3_overlay_is_boot_splash_active(float *out_brightness);

#ifdef __cplusplus
}
#endif
