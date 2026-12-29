// Shared Horizon OS Simplified Chinese + Standard TrueType font engine (FreeType2 + pl:).
// Zero external font assets needed: reads Nintendo Switch built-in shared system fonts
// directly from Horizon OS memory (saves 16-32 MiB and works natively on Switch & Ryujinx).

#include "fr3_cjk_font.h"

#include <switch.h>
#include <ft2build.h>
#include FT_FREETYPE_H

#include <algorithm>
#include <cstring>

extern "C" void fr3_switch_log(const char *fmt, ...);

namespace {

struct CjkFontEngine {
    bool initialized = false;
    bool pl_inited = false;
    bool ready = false;
    RMutex lock{};
    FT_Library ft_lib = nullptr;
    FT_Face face_cn = nullptr;
    FT_Face face_std = nullptr;
};

CjkFontEngine g_cjk;

FT_Face PickFaceForCodepoint(uint32_t cp, int px_size, FT_UInt *out_gidx) {
    FT_Face primary = (cp >= 0x80u && g_cjk.face_cn) ? g_cjk.face_cn
                    : (g_cjk.face_std ? g_cjk.face_std : g_cjk.face_cn);
    FT_Face fallback = (primary == g_cjk.face_cn) ? g_cjk.face_std : g_cjk.face_cn;

    if (primary) {
        FT_Set_Pixel_Sizes(primary, 0, static_cast<FT_UInt>(px_size));
        FT_UInt g = FT_Get_Char_Index(primary, cp);
        if (g != 0u) {
            *out_gidx = g;
            return primary;
        }
    }
    if (fallback) {
        FT_Set_Pixel_Sizes(fallback, 0, static_cast<FT_UInt>(px_size));
        FT_UInt g = FT_Get_Char_Index(fallback, cp);
        if (g != 0u) {
            *out_gidx = g;
            return fallback;
        }
    }
    *out_gidx = 0u;
    return nullptr;
}

} // namespace

extern "C" {

int fr3_cjk_font_init(void) {
    if (g_cjk.initialized) return g_cjk.ready ? 1 : 0;
    rmutexInit(&g_cjk.lock);
    g_cjk.initialized = true;

    FT_Library lib = nullptr;
    if (FT_Init_FreeType(&lib) != 0 || !lib) {
        fr3_switch_log("[CJK-FONT] FT_Init_FreeType failed");
        return 0;
    }
    g_cjk.ft_lib = lib;

    Result rc = plInitialize(PlServiceType_User);
    if (R_SUCCEEDED(rc)) {
        g_cjk.pl_inited = true;

        PlFontData cn_data{};
        if (R_SUCCEEDED(plGetSharedFontByType(&cn_data, PlSharedFontType_ChineseSimplified)) &&
            cn_data.address && cn_data.size > 0) {
            FT_Face face = nullptr;
            if (FT_New_Memory_Face(lib, static_cast<const FT_Byte *>(cn_data.address),
                                   static_cast<FT_Long>(cn_data.size), 0, &face) == 0 && face) {
                g_cjk.face_cn = face;
                fr3_switch_log("[CJK-FONT] Loaded Switch shared ChineseSimplified font (%u bytes)",
                               static_cast<unsigned>(cn_data.size));
            }
        }

        PlFontData std_data{};
        if (R_SUCCEEDED(plGetSharedFontByType(&std_data, PlSharedFontType_Standard)) &&
            std_data.address && std_data.size > 0) {
            FT_Face face = nullptr;
            if (FT_New_Memory_Face(lib, static_cast<const FT_Byte *>(std_data.address),
                                   static_cast<FT_Long>(std_data.size), 0, &face) == 0 && face) {
                g_cjk.face_std = face;
                fr3_switch_log("[CJK-FONT] Loaded Switch shared Standard font (%u bytes)",
                               static_cast<unsigned>(std_data.size));
            }
        }
    } else {
        fr3_switch_log("[CJK-FONT] plInitialize failed: 0x%x", static_cast<unsigned>(rc));
    }

    g_cjk.ready = (g_cjk.face_cn != nullptr || g_cjk.face_std != nullptr);
    if (!g_cjk.ready) {
        fr3_cjk_font_shutdown();
        return 0;
    }
    return 1;
}

void fr3_cjk_font_shutdown(void) {
    if (!g_cjk.initialized) return;
    rmutexLock(&g_cjk.lock);
    if (g_cjk.face_cn) {
        FT_Done_Face(g_cjk.face_cn);
        g_cjk.face_cn = nullptr;
    }
    if (g_cjk.face_std) {
        FT_Done_Face(g_cjk.face_std);
        g_cjk.face_std = nullptr;
    }
    if (g_cjk.ft_lib) {
        FT_Done_FreeType(g_cjk.ft_lib);
        g_cjk.ft_lib = nullptr;
    }
    if (g_cjk.pl_inited) {
        plExit();
        g_cjk.pl_inited = false;
    }
    g_cjk.ready = false;
    rmutexUnlock(&g_cjk.lock);
}

int fr3_cjk_font_is_ready(void) {
    return g_cjk.ready ? 1 : 0;
}

int fr3_cjk_rasterize_glyph(uint32_t codepoint, int px_size,
                            uint8_t *dst_buf, int dst_cap,
                            Fr3CjkGlyphInfo *out_info) {
    if (!g_cjk.ready || !out_info || px_size < 6) return 0;
    std::memset(out_info, 0, sizeof(*out_info));

    rmutexLock(&g_cjk.lock);
    FT_UInt gidx = 0;
    FT_Face face = PickFaceForCodepoint(codepoint, px_size, &gidx);
    if (!face || gidx == 0u || FT_Load_Glyph(face, gidx, FT_LOAD_RENDER) != 0) {
        rmutexUnlock(&g_cjk.lock);
        return 0;
    }

    const FT_GlyphSlot slot = face->glyph;
    const int bw = static_cast<int>(slot->bitmap.width);
    const int bh = static_cast<int>(slot->bitmap.rows);
    out_info->width       = bw;
    out_info->height      = bh;
    out_info->left        = slot->bitmap_left;
    out_info->top         = slot->bitmap_top;
    out_info->advance     = static_cast<int>(slot->advance.x >> 6);
    out_info->ascender    = static_cast<int>(face->size->metrics.ascender >> 6);
    out_info->line_height = static_cast<int>(face->size->metrics.height >> 6);
    out_info->alpha_buf   = nullptr;

    if (bw > 0 && bh > 0 && slot->bitmap.buffer && dst_buf && dst_cap >= bw * bh) {
        const int pitch = slot->bitmap.pitch;
        for (int r = 0; r < bh; ++r) {
            std::memcpy(dst_buf + r * bw, slot->bitmap.buffer + r * pitch, static_cast<size_t>(bw));
        }
        out_info->alpha_buf = dst_buf;
    }
    rmutexUnlock(&g_cjk.lock);
    return 1;
}

int fr3_cjk_measure_glyph_advance(uint32_t codepoint, int px_size) {
    if (!g_cjk.ready || px_size < 6) return (codepoint >= 0x80u) ? px_size : (px_size / 2);
    rmutexLock(&g_cjk.lock);
    FT_UInt gidx = 0;
    FT_Face face = PickFaceForCodepoint(codepoint, px_size, &gidx);
    int adv = (codepoint >= 0x80u) ? px_size : (px_size / 2);
    if (face && gidx != 0u && FT_Load_Glyph(face, gidx, FT_LOAD_DEFAULT) == 0) {
        adv = static_cast<int>(face->glyph->advance.x >> 6);
    }
    rmutexUnlock(&g_cjk.lock);
    return adv;
}

} // extern "C"
