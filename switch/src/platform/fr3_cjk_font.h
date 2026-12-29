#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct Fr3CjkGlyphInfo {
    int width;
    int height;
    int left;
    int top;
    int advance;
    int ascender;
    int line_height;
    /* Borrowed pointer valid only until next fr3_cjk_rasterize_glyph() call!
     * Always hold or copy immediately. */
    const uint8_t *alpha_buf;
} Fr3CjkGlyphInfo;

int  fr3_cjk_font_init(void);
void fr3_cjk_font_shutdown(void);
int  fr3_cjk_font_is_ready(void);

/* Thread-safe FreeType rasterization from Horizon OS PlSharedFontType_ChineseSimplified + Standard.
 * Copies grayscale alpha bitmap into caller-provided `dst_buf` (capacity `dst_cap`).
 * Returns 1 on success (sets *out_info with alpha_buf = dst_buf), 0 if glyph unavailable. */
int  fr3_cjk_rasterize_glyph(uint32_t codepoint, int px_size,
                             uint8_t *dst_buf, int dst_cap,
                             Fr3CjkGlyphInfo *out_info);

/* Lightweight advance-only query (no bitmap copy) for fast text width measurement. */
int  fr3_cjk_measure_glyph_advance(uint32_t codepoint, int px_size);

#ifdef __cplusplus
}
#endif
