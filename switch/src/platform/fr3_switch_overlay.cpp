// Native Switch Interactive Tabbed Submenu & Mode HUD Pill for Ford Racing 3 (FR3-SWITCH).
// Inspired by GT4R tabbed Settings + FH1 Switch Control Menu:
//   - 4 Tabs (L/R): Display (16:9 Hor+ / 4:3 Pillarbox / Wide Wings / FOV / AF / FPS / Gamma / HUD),
//                   Graphics (Shadows / EnvMap / Particles / Race HUD / Mirror / Draw Dist),
//                   Language & System (Simplified Chinese / English live switch, CJK Scale, Volume, Save, Reset, Exit),
//                   Controls & Status (Full Switch control legend + live telemetry).
//   - Uses Horizon OS built-in Simplified Chinese shared font (FreeType2 via fr3_cjk_font)
//     with zero external font assets, plus 5x7 ASCII bitmap fallback.
//   - Rasterizes CPU RGBA8 canvas strictly on state/telemetry changes (0 CPU cost on idle frames).

#include "fr3_switch_overlay.h"
#include "fr3_switch_cfg.h"
#include "fr3_cjk_font.h"

#include <switch.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

extern "C" {
void fr3_switch_log(const char *fmt, ...);
void fr3_switch_format_build_id(char *out, size_t out_size);
void PostQuitMessage(int nExitCode);
float fr3_input_get_gyro_deg(void);
int   fr3_input_is_gyro_connected(void);
}

namespace {

constexpr uint32_t kCanvasMaxW = 960u;
constexpr uint32_t kCanvasMaxH = 600u;
constexpr uint32_t kHudW       = 740u;
constexpr uint32_t kHudH       = 36u;
constexpr uint32_t kToastH     = 32u;
constexpr int      kTabCount   = 4;

inline uint32_t PackRgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255u) {
    return uint32_t(r) | (uint32_t(g) << 8) | (uint32_t(b) << 16) | (uint32_t(a) << 24);
}

inline uint32_t AlphaOver(uint32_t dst, uint32_t src) {
    const uint32_t sa = (src >> 24) & 0xFFu;
    if (sa == 0u) return dst;
    if (sa == 255u) return src;
    const uint32_t da = (dst >> 24) & 0xFFu;
    const uint32_t inv_sa = 255u - sa;
    const uint32_t da_s = (da * inv_sa + 127u) / 255u;
    const uint32_t out_a = sa + da_s;
    if (out_a == 0u) return 0u;
    const uint32_t r = std::min<uint32_t>(255u, ((src & 0xFFu) * sa + (dst & 0xFFu) * da_s + out_a / 2u) / out_a);
    const uint32_t g = std::min<uint32_t>(255u, (((src >> 8) & 0xFFu) * sa + ((dst >> 8) & 0xFFu) * da_s + out_a / 2u) / out_a);
    const uint32_t b = std::min<uint32_t>(255u, (((src >> 16) & 0xFFu) * sa + ((dst >> 16) & 0xFFu) * da_s + out_a / 2u) / out_a);
    return PackRgba(static_cast<uint8_t>(r), static_cast<uint8_t>(g),
                    static_cast<uint8_t>(b), static_cast<uint8_t>(out_a));
}

inline uint64_t NowMs() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
}

inline uint32_t NextUtf8(const char *&p) {
    const unsigned char c0 = static_cast<unsigned char>(*p++);
    if (c0 < 0x80u) return c0;
    if ((c0 & 0xE0u) == 0xC0u && p[0]) {
        const uint32_t c1 = static_cast<unsigned char>(*p++) & 0x3Fu;
        return ((c0 & 0x1Fu) << 6) | c1;
    }
    if ((c0 & 0xF0u) == 0xE0u && p[0] && p[1]) {
        const uint32_t c1 = static_cast<unsigned char>(*p++) & 0x3Fu;
        const uint32_t c2 = static_cast<unsigned char>(*p++) & 0x3Fu;
        return ((c0 & 0x0Fu) << 12) | (c1 << 6) | c2;
    }
    if ((c0 & 0xF8u) == 0xF0u && p[0] && p[1] && p[2]) {
        const uint32_t c1 = static_cast<unsigned char>(*p++) & 0x3Fu;
        const uint32_t c2 = static_cast<unsigned char>(*p++) & 0x3Fu;
        const uint32_t c3 = static_cast<unsigned char>(*p++) & 0x3Fu;
        return ((c0 & 0x07u) << 18) | (c1 << 12) | (c2 << 6) | c3;
    }
    return '?';
}

// Minimal 5x7 ASCII bitmap fallback when pl: shared font is unavailable
const uint8_t *Fallback5x7(char ch) {
    static constexpr uint8_t kBlank[7] = {0,0,0,0,0,0,0};
    static constexpr uint8_t kG[95][7] = {
        {0x00,0x00,0x00,0x00,0x00,0x00,0x00},{0x04,0x04,0x04,0x04,0x00,0x00,0x04},
        {0x0A,0x0A,0x00,0x00,0x00,0x00,0x00},{0x0A,0x1F,0x0A,0x0A,0x1F,0x0A,0x00},
        {0x04,0x0F,0x14,0x0E,0x05,0x1E,0x04},{0x18,0x19,0x02,0x04,0x08,0x13,0x03},
        {0x0C,0x12,0x14,0x08,0x15,0x12,0x0D},{0x04,0x04,0x00,0x00,0x00,0x00,0x00},
        {0x02,0x04,0x08,0x08,0x08,0x04,0x02},{0x08,0x04,0x02,0x02,0x02,0x04,0x08},
        {0x00,0x04,0x15,0x0E,0x15,0x04,0x00},{0x00,0x04,0x04,0x1F,0x04,0x04,0x00},
        {0x00,0x00,0x00,0x00,0x04,0x04,0x08},{0x00,0x00,0x00,0x1F,0x00,0x00,0x00},
        {0x00,0x00,0x00,0x00,0x00,0x06,0x06},{0x01,0x02,0x02,0x04,0x08,0x08,0x10},
        {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E},{0x04,0x0C,0x04,0x04,0x04,0x04,0x0E},
        {0x0E,0x11,0x01,0x06,0x08,0x10,0x1F},{0x1F,0x02,0x04,0x06,0x01,0x11,0x0E},
        {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02},{0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E},
        {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E},{0x1F,0x01,0x02,0x04,0x08,0x08,0x08},
        {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E},{0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C},
        {0x00,0x06,0x06,0x00,0x06,0x06,0x00},{0x00,0x06,0x06,0x00,0x06,0x04,0x08},
        {0x02,0x04,0x08,0x10,0x08,0x04,0x02},{0x00,0x00,0x1F,0x00,0x1F,0x00,0x00},
        {0x08,0x04,0x02,0x01,0x02,0x04,0x08},{0x0E,0x11,0x01,0x06,0x04,0x00,0x04},
        {0x0E,0x11,0x17,0x15,0x17,0x10,0x0E},{0x0E,0x11,0x11,0x1F,0x11,0x11,0x11},
        {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E},{0x0E,0x11,0x10,0x10,0x10,0x11,0x0E},
        {0x1C,0x12,0x11,0x11,0x11,0x12,0x1C},{0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F},
        {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10},{0x0E,0x11,0x10,0x17,0x11,0x11,0x0F},
        {0x11,0x11,0x11,0x1F,0x11,0x11,0x11},{0x0E,0x04,0x04,0x04,0x04,0x04,0x0E},
        {0x07,0x02,0x02,0x02,0x12,0x12,0x0C},{0x11,0x12,0x14,0x18,0x14,0x12,0x11},
        {0x10,0x10,0x10,0x10,0x10,0x10,0x1F},{0x11,0x1B,0x15,0x15,0x11,0x11,0x11},
        {0x11,0x19,0x15,0x13,0x11,0x11,0x11},{0x0E,0x11,0x11,0x11,0x11,0x11,0x0E},
        {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10},{0x0E,0x11,0x11,0x11,0x15,0x12,0x0D},
        {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11},{0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E},
        {0x1F,0x04,0x04,0x04,0x04,0x04,0x04},{0x11,0x11,0x11,0x11,0x11,0x11,0x0E},
        {0x11,0x11,0x11,0x11,0x11,0x0A,0x04},{0x11,0x11,0x11,0x15,0x15,0x1B,0x11},
        {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11},{0x11,0x11,0x0A,0x04,0x04,0x04,0x04},
        {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F},{0x0E,0x08,0x08,0x08,0x08,0x08,0x0E},
        {0x10,0x08,0x08,0x04,0x02,0x02,0x01},{0x0E,0x02,0x02,0x02,0x02,0x02,0x0E},
        {0x04,0x0A,0x11,0x00,0x00,0x00,0x00},{0x00,0x00,0x00,0x00,0x00,0x00,0x1F},
        {0x08,0x04,0x00,0x00,0x00,0x00,0x00},{0x00,0x00,0x0E,0x01,0x0F,0x11,0x0F},
        {0x10,0x10,0x1E,0x11,0x11,0x11,0x1E},{0x00,0x00,0x0E,0x10,0x10,0x11,0x0E},
        {0x01,0x01,0x0F,0x11,0x11,0x11,0x0F},{0x00,0x00,0x0E,0x11,0x1F,0x10,0x0E},
        {0x06,0x08,0x1E,0x08,0x08,0x08,0x08},{0x00,0x00,0x0F,0x11,0x0F,0x01,0x0E},
        {0x10,0x10,0x1E,0x11,0x11,0x11,0x11},{0x04,0x00,0x0C,0x04,0x04,0x04,0x0E},
        {0x02,0x00,0x06,0x02,0x02,0x12,0x0C},{0x10,0x10,0x12,0x14,0x18,0x14,0x12},
        {0x0C,0x04,0x04,0x04,0x04,0x04,0x0E},{0x00,0x00,0x1A,0x15,0x15,0x11,0x11},
        {0x00,0x00,0x1E,0x11,0x11,0x11,0x11},{0x00,0x00,0x0E,0x11,0x11,0x11,0x0E},
        {0x00,0x00,0x1E,0x11,0x1E,0x10,0x10},{0x00,0x00,0x0F,0x11,0x0F,0x01,0x01},
        {0x00,0x00,0x16,0x19,0x10,0x10,0x10},{0x00,0x00,0x0F,0x10,0x0E,0x01,0x1E},
        {0x08,0x08,0x1E,0x08,0x08,0x09,0x06},{0x00,0x00,0x11,0x11,0x11,0x13,0x0D},
        {0x00,0x00,0x11,0x11,0x11,0x0A,0x04},{0x00,0x00,0x11,0x11,0x15,0x15,0x0A},
        {0x00,0x00,0x11,0x0A,0x04,0x0A,0x11},{0x00,0x00,0x11,0x11,0x0F,0x01,0x0E},
        {0x00,0x00,0x1F,0x02,0x04,0x08,0x1F},{0x02,0x04,0x04,0x08,0x04,0x04,0x02},
        {0x04,0x04,0x04,0x04,0x04,0x04,0x04},{0x08,0x04,0x04,0x02,0x04,0x04,0x08},
        {0x00,0x08,0x15,0x02,0x00,0x00,0x00},
    };
    if (ch < 32 || ch > 126) return kBlank;
    return kG[ch - 32];
}

// Ford Racing 3 Motorsport Blue + Cyan + Dark Slate palette
inline uint32_t C_CardBg()     { return PackRgba(12, 17, 28, 240); }
inline uint32_t C_HudBg()      { return PackRgba(10, 14, 24, 212); }
inline uint32_t C_StripBg()    { return PackRgba(20, 28, 44, 246); }
inline uint32_t C_RowBg()      { return PackRgba(19, 26, 40, 224); }
inline uint32_t C_RowSelBg()   { return PackRgba(18, 52, 86, 248); }
inline uint32_t C_TabBg()      { return PackRgba(24, 34, 52, 232); }
inline uint32_t C_TabSelBg()   { return PackRgba(0, 108, 196, 255); }
inline uint32_t C_Border()     { return PackRgba(52, 74, 108, 240); }
inline uint32_t C_FordBlue()   { return PackRgba(14, 134, 255, 255); }
inline uint32_t C_FordCyan()   { return PackRgba(72, 216, 240, 255); }
inline uint32_t C_FordRed()    { return PackRgba(236, 56, 76, 255); }
inline uint32_t C_Green()      { return PackRgba(52, 211, 153, 255); }
inline uint32_t C_Amber()      { return PackRgba(251, 191, 36, 255); }
inline uint32_t C_Text()       { return PackRgba(244, 248, 255, 255); }
inline uint32_t C_Muted()      { return PackRgba(156, 174, 200, 255); }
inline uint32_t C_ToastOk()    { return PackRgba(14, 72, 52, 238); }
inline uint32_t C_ToastWarn()  { return PackRgba(96, 48, 16, 238); }

struct CachedGlyph {
    int width = 0, height = 0, left = 0, top = 0, advance = 0;
    std::vector<uint8_t> alpha;
};

struct OverlayState {
    RMutex lock{};
    bool lock_inited = false;
    std::atomic<int> menu_open{0};
    int active_tab = 0;
    int selected_row = 0;
    uint32_t revision = 1;

    float live_fps = 60.0f;
    float live_ms = 16.6f;
    uint32_t live_draws = 0;
    uint64_t last_tel_ms = 0;

    std::string toast_text;
    bool toast_ok = true;
    uint64_t toast_expire_ms = 0;

    // Input edge/repeat tracking
    uint64_t prev_buttons = 0;
    bool prev_combo_menu = false;
    bool prev_combo_aspect = false;
    bool prev_combo_hud = false;
    bool eat_close_release = false;
    uint64_t repeat_dir_ms = 0;
    int repeat_dir = 0; // 1=up,2=down,3=left,4=right

    // Tightly-packed RGBA8 output buffer for current active rect
    std::vector<uint32_t> canvas;
    uint32_t active_w = 0;
    uint32_t active_h = 0;
    uint32_t rendered_rev = 0;
    bool rendered_menu = false;
    bool rendered_toast = false;
    bool rendered_splash = false;
    bool boot_splash_active = false;
    float boot_splash_brightness = 1.0f;
    uint32_t output_gen = 0;

    std::unordered_map<uint64_t, CachedGlyph> glyphs;
};

OverlayState g_ov;

void EnsureLock() {
    if (!g_ov.lock_inited) {
        rmutexInit(&g_ov.lock);
        g_ov.lock_inited = true;
    }
}

int RowCountForTab(int tab) {
    switch (tab) {
        case 0: return 8; // Display
        case 1: return 6; // Graphics
        case 2: return 9; // Save Profile, Language, Gyro & System
        case 3: return 0; // Controls & Status (info view)
        default: return 0;
    }
}

const CachedGlyph *GetGlyph(uint32_t cp, int px) {
    if (!fr3_cjk_font_is_ready()) return nullptr;
    const uint64_t key = (uint64_t(static_cast<uint32_t>(px)) << 32) | cp;
    auto it = g_ov.glyphs.find(key);
    if (it != g_ov.glyphs.end()) return &it->second;
    if (g_ov.glyphs.size() > 1200u) g_ov.glyphs.clear();

    uint8_t tmp[96 * 96];
    Fr3CjkGlyphInfo info{};
    if (!fr3_cjk_rasterize_glyph(cp, px, tmp, sizeof(tmp), &info)) return nullptr;
    CachedGlyph cg;
    cg.width = info.width;
    cg.height = info.height;
    cg.left = info.left;
    cg.top = info.top;
    cg.advance = info.advance;
    if (info.alpha_buf && info.width > 0 && info.height > 0) {
        cg.alpha.assign(info.alpha_buf, info.alpha_buf + size_t(info.width) * size_t(info.height));
    }
    auto [ins, _] = g_ov.glyphs.emplace(key, std::move(cg));
    return &ins->second;
}

void FillRect(uint32_t *buf, uint32_t bw, uint32_t bh, int x, int y, int w, int h, uint32_t rgba) {
    int x0 = std::max(0, x);
    int y0 = std::max(0, y);
    int x1 = std::min<int>(static_cast<int>(bw), x + w);
    int y1 = std::min<int>(static_cast<int>(bh), y + h);
    if (x0 >= x1 || y0 >= y1) return;
    const uint32_t a = (rgba >> 24) & 0xFFu;
    for (int row = y0; row < y1; ++row) {
        uint32_t *dst = buf + size_t(row) * bw + x0;
        if (a == 255u) {
            std::fill(dst, dst + (x1 - x0), rgba);
        } else {
            for (int c = 0; c < (x1 - x0); ++c) dst[c] = AlphaOver(dst[c], rgba);
        }
    }
}

void StrokeRect(uint32_t *buf, uint32_t bw, uint32_t bh, int x, int y, int w, int h, uint32_t rgba) {
    FillRect(buf, bw, bh, x, y, w, 1, rgba);
    FillRect(buf, bw, bh, x, y + h - 1, w, 1, rgba);
    FillRect(buf, bw, bh, x, y + 1, 1, std::max(0, h - 2), rgba);
    FillRect(buf, bw, bh, x + w - 1, y + 1, 1, std::max(0, h - 2), rgba);
}

int MeasureText(const char *utf8, int px) {
    if (!utf8) return 0;
    const bool ft = (fr3_cjk_font_is_ready() != 0);
    const int scale = std::max(1, px / 8);
    int w = 0;
    const char *p = utf8;
    while (*p) {
        uint32_t cp = NextUtf8(p);
        if (ft) {
            if (const CachedGlyph *cg = GetGlyph(cp, px)) {
                w += cg->advance;
                continue;
            }
        }
        w += (cp < 0x80u ? 6 : 8) * scale;
    }
    return w;
}

void DrawText(uint32_t *buf, uint32_t bw, uint32_t bh, int x, int baseline_y,
              const char *utf8, int px, uint32_t rgba) {
    if (!utf8) return;
    const bool ft = (fr3_cjk_font_is_ready() != 0);
    const uint32_t rgb = rgba & 0x00FFFFFFu;
    const uint32_t ba = (rgba >> 24) & 0xFFu;
    const int scale = std::max(1, px / 8);
    const char *p = utf8;
    int pen_x = x;
    while (*p) {
        uint32_t cp = NextUtf8(p);
        if (ft) {
            if (const CachedGlyph *cg = GetGlyph(cp, px)) {
                int gx = pen_x + cg->left;
                int gy = baseline_y - cg->top;
                for (int r = 0; r < cg->height; ++r) {
                    int py = gy + r;
                    if (py < 0 || py >= static_cast<int>(bh)) continue;
                    uint32_t *dst_row = buf + size_t(py) * bw;
                    const uint8_t *src_row = cg->alpha.data() + size_t(r) * size_t(cg->width);
                    for (int c = 0; c < cg->width; ++c) {
                        int px_i = gx + c;
                        if (px_i < 0 || px_i >= static_cast<int>(bw)) continue;
                        uint32_t ga = (uint32_t(src_row[c]) * ba + 127u) / 255u;
                        if (ga == 0u) continue;
                        dst_row[px_i] = AlphaOver(dst_row[px_i], rgb | (ga << 24));
                    }
                }
                pen_x += cg->advance;
                continue;
            }
        }
        char ascii = (cp >= 32u && cp <= 126u) ? static_cast<char>(cp) : ' ';
        const uint8_t *rows = Fallback5x7(ascii);
        for (int r = 0; r < 7; ++r) {
            for (int c = 0; c < 5; ++c) {
                if (rows[r] & (1u << (4 - c))) {
                    FillRect(buf, bw, bh, pen_x + c * scale, baseline_y - 7 * scale + r * scale, scale, scale, rgba);
                }
            }
        }
        pen_x += 6 * scale;
    }
}

void ShowToastLocked(const char *msg, bool ok, uint32_t dur_ms) {
    g_ov.toast_text = msg ? msg : "";
    g_ov.toast_ok = ok;
    g_ov.toast_expire_ms = NowMs() + dur_ms;
    g_ov.revision++;
}

inline const char *Tr(const char *zh, const char *en) {
    return (fr3_cfg_is_zh_cn() && fr3_cjk_font_is_ready()) ? zh : en;
}

void AdjustItemLocked(int tab, int row, int dir, bool confirm) {
    if (tab == 0) {
        switch (row) {
            case 0: // Aspect ratio: 16:9 Hor+ <-> 4:3 Pillarbox
                g_fr3_cfg.aspect_mode = (g_fr3_cfg.aspect_mode == 0) ? 1 : 0;
                g_fr3_cfg.ui_layout_rev++;
                ShowToastLocked(g_fr3_cfg.aspect_mode
                    ? Tr("已切换至 4:3 经典比例（两侧黑边，零形变）", "Switched to 4:3 Classic (Pillarboxed)")
                    : Tr("已切换至 16:9 真宽屏（Hor+ 视野延伸 + 菜单补边）", "Switched to 16:9 True Widescreen (Hor+)"),
                    true, 2400);
                break;
            case 1: // Menu wide wings
                g_fr3_cfg.menu_wide_wings = !g_fr3_cfg.menu_wide_wings;
                g_fr3_cfg.ui_layout_rev++;
                break;
            case 2: // FOV offset -10..+20 step 2
                g_fr3_cfg.fov_offset_deg += dir * 2;
                if (g_fr3_cfg.fov_offset_deg < -10) g_fr3_cfg.fov_offset_deg = 20;
                if (g_fr3_cfg.fov_offset_deg > 20) g_fr3_cfg.fov_offset_deg = -10;
                break;
            case 3: { // Aniso 1/2/4/8/16
                static constexpr int kAf[5] = {1, 2, 4, 8, 16};
                int idx = 3;
                for (int i = 0; i < 5; ++i) if (kAf[i] == g_fr3_cfg.aniso_level) idx = i;
                idx = (idx + 5 + dir) % 5;
                g_fr3_cfg.aniso_level = kAf[idx];
                g_fr3_cfg.sampler_rev++;
                break;
            }
            case 4: // Bilinear filter
                g_fr3_cfg.bilinear_filter = !g_fr3_cfg.bilinear_filter;
                g_fr3_cfg.sampler_rev++;
                break;
            case 5: { // FPS cap: 60 / 40 / 30 / 0
                static constexpr int kCaps[4] = {60, 40, 30, 0};
                int idx = 0;
                for (int i = 0; i < 4; ++i) if (kCaps[i] == g_fr3_cfg.fps_cap) idx = i;
                idx = (idx + 4 + dir) % 4;
                g_fr3_cfg.fps_cap = kCaps[idx];
                break;
            }
            case 6: // Gamma 80..130 step 5
                g_fr3_cfg.gamma_pct += dir * 5;
                if (g_fr3_cfg.gamma_pct < 80) g_fr3_cfg.gamma_pct = 130;
                if (g_fr3_cfg.gamma_pct > 130) g_fr3_cfg.gamma_pct = 80;
                break;
            case 7: // Mode HUD pill
                g_fr3_cfg.show_hud_pill = !g_fr3_cfg.show_hud_pill;
                break;
        }
    } else if (tab == 1) {
        switch (row) {
            case 0: g_fr3_cfg.shadows_enabled = !g_fr3_cfg.shadows_enabled; break;
            case 1: g_fr3_cfg.envmap_enabled  = !g_fr3_cfg.envmap_enabled;  break;
            case 2: g_fr3_cfg.particles_mode  = (g_fr3_cfg.particles_mode + 3 + dir) % 3; break;
            case 3: g_fr3_cfg.hud_layout_mode = !g_fr3_cfg.hud_layout_mode; break;
            case 4: g_fr3_cfg.mirror_mode     = (g_fr3_cfg.mirror_mode + 3 + dir) % 3; break;
            case 5: g_fr3_cfg.draw_dist_idx   = (g_fr3_cfg.draw_dist_idx + 3 + dir) % 3; break;
        }
    } else if (tab == 2) {
        switch (row) {
            case 0: { // Save Profile Mode: Personal Save <-> 100% Full Unlock Save
                int next_mode = fr3_cfg_get_displayed_save_mode() ? 0 : 1;
                fr3_cfg_request_save_switch(next_mode);
                ShowToastLocked(next_mode
                    ? Tr("已切换至：全存档（全车/全赛道/全赛事 100%，与个人存档完全独立）",
                         "Switched to 100% Full Save (All Unlocked, isolated from My Save)")
                    : Tr("已切回：自己存档（个人游玩进度，自动备份不丢失）",
                         "Switched to My Save (Personal progress, safely isolated)"),
                    true, 3000);
                break;
            }
            case 1: // Language live toggle
                g_fr3_cfg.language_mode = !g_fr3_cfg.language_mode;
                g_fr3_cfg.lang_rev++;
                fr3_cfg_request_language_reload();
                ShowToastLocked(g_fr3_cfg.language_mode
                    ? Tr("语言已实时切换为：简体中文（完整汉化）", "Language switched to Simplified Chinese")
                    : "Language switched to English (Original)",
                    true, 2600);
                break;
            case 2: { // CJK Font Scale 90/100/110
                static constexpr int kSc[3] = {90, 100, 110};
                int idx = 1;
                for (int i = 0; i < 3; ++i) if (kSc[i] == g_fr3_cfg.cjk_font_scale_pct) idx = i;
                idx = (idx + 3 + dir) % 3;
                g_fr3_cfg.cjk_font_scale_pct = kSc[idx];
                break;
            }
            case 3: // Master volume 0..100 step 10
                g_fr3_cfg.master_volume_pct += dir * 10;
                if (g_fr3_cfg.master_volume_pct < 0) g_fr3_cfg.master_volume_pct = 100;
                if (g_fr3_cfg.master_volume_pct > 100) g_fr3_cfg.master_volume_pct = 0;
                break;
            case 4: // 6-Axis Gyro Steering Wheel On/Off
                g_fr3_cfg.gyro_steer_enabled = !g_fr3_cfg.gyro_steer_enabled;
                ShowToastLocked(g_fr3_cfg.gyro_steer_enabled
                    ? Tr("体感左右方向盘已开启（赛中倾斜机身即可转向）", "6-Axis Gyro Steering Wheel ON")
                    : Tr("体感左右方向盘已关闭（仅使用摇杆/十字键）", "6-Axis Gyro Steering Wheel OFF"),
                    true, 2400);
                break;
            case 5: // Gyro Sensitivity 50..200 step 10
                g_fr3_cfg.gyro_sensitivity_pct += dir * 10;
                if (g_fr3_cfg.gyro_sensitivity_pct < 50) g_fr3_cfg.gyro_sensitivity_pct = 200;
                if (g_fr3_cfg.gyro_sensitivity_pct > 200) g_fr3_cfg.gyro_sensitivity_pct = 50;
                break;
            case 6: // Save config
                if (confirm) {
                    int ok = fr3_cfg_save();
                    ShowToastLocked(ok
                        ? Tr("设置已保存至 sdmc:/switch/fr3/fr3_switch.cfg", "Saved to sdmc:/switch/fr3/fr3_switch.cfg")
                        : Tr("保存失败：请检查 SD 卡写入权限", "Save failed: check SD card"),
                        ok != 0, 2600);
                }
                break;
            case 7: // Reset defaults (preserve active save_slot_mode so personal/full save never flips unexpectedly)
                if (confirm) {
                    int prev_lang = g_fr3_cfg.language_mode;
                    int prev_save = g_fr3_cfg.save_slot_mode;
                    fr3_cfg_set_defaults();
                    g_fr3_cfg.save_slot_mode = prev_save;
                    if (prev_lang != g_fr3_cfg.language_mode) fr3_cfg_request_language_reload();
                    ShowToastLocked(Tr("已恢复 Switch 推荐默认设置（保留当前存档模式）", "Restored recommended Switch defaults"),
                                    true, 2600);
                }
                break;
            case 8: // Clean exit
                if (confirm) {
                    g_ov.menu_open.store(0, std::memory_order_release);
                    fr3_switch_log("[OVERLAY] User selected Clean Exit Game");
                    PostQuitMessage(0);
                }
                break;
        }
    }
    g_ov.revision++;
}

void RasterizeHudLocked(bool has_toast) {
    const uint32_t w = kHudW;
    const uint32_t h = has_toast ? (kHudH + 6u + kToastH) : kHudH;
    g_ov.canvas.assign(size_t(w) * size_t(h), 0u);
    uint32_t *buf = g_ov.canvas.data();

    FillRect(buf, w, h, 0, 0, static_cast<int>(w), static_cast<int>(kHudH), C_HudBg());
    FillRect(buf, w, h, 0, 0, 4, static_cast<int>(kHudH), C_FordBlue());
    StrokeRect(buf, w, h, 0, 0, static_cast<int>(w), static_cast<int>(kHudH), C_Border());

    const char *mode_str = fr3_cfg_is_43()
        ? Tr("4:3黑边", "4:3 CLASSIC")
        : Tr("16:9真宽屏", "16:9 HOR+");
    const uint32_t mode_col = fr3_cfg_is_43() ? C_Amber() : C_FordCyan();

    char fps_str[48];
    std::snprintf(fps_str, sizeof(fps_str), "%.1f FPS (%.1fms)", g_ov.live_fps, g_ov.live_ms);
    const uint32_t fps_col = (g_ov.live_fps >= 55.0f) ? C_Green()
                           : ((g_ov.live_fps >= 38.0f) ? C_Amber() : C_FordRed());

    char info_str[160];
    const bool is_full = (fr3_cfg_get_displayed_save_mode() != 0);
    std::snprintf(info_str, sizeof(info_str),
                  Tr("绘制:%u | %s | %s | L+R+减号 菜单", "Draws:%u | %s | %s | L+R+- Menu"),
                  static_cast<unsigned>(g_ov.live_draws),
                  fr3_cfg_is_zh_cn() ? Tr("简中", "ZH") : "EN",
                  is_full ? Tr("全存档", "FULL") : Tr("自存", "SAVE"));

    int x = 14;
    const int by = 24;
    DrawText(buf, w, h, x, by, mode_str, 17, mode_col);
    x += MeasureText(mode_str, 17) + 12;
    FillRect(buf, w, h, x, 8, 1, 20, C_Border());
    x += 12;
    DrawText(buf, w, h, x, by, fps_str, 17, fps_col);
    x += MeasureText(fps_str, 17) + 12;
    FillRect(buf, w, h, x, 8, 1, 20, C_Border());
    x += 12;
    DrawText(buf, w, h, x, by, info_str, 16, C_Text());

    if (has_toast && !g_ov.toast_text.empty()) {
        int ty = static_cast<int>(kHudH + 6u);
        int tw = std::min<int>(static_cast<int>(w), MeasureText(g_ov.toast_text.c_str(), 16) + 28);
        FillRect(buf, w, h, 0, ty, tw, static_cast<int>(kToastH), g_ov.toast_ok ? C_ToastOk() : C_ToastWarn());
        FillRect(buf, w, h, 0, ty, 4, static_cast<int>(kToastH), g_ov.toast_ok ? C_Green() : C_Amber());
        StrokeRect(buf, w, h, 0, ty, tw, static_cast<int>(kToastH), C_Border());
        DrawText(buf, w, h, 14, ty + 22, g_ov.toast_text.c_str(), 16, C_Text());
    }

    g_ov.active_w = w;
    g_ov.active_h = h;
}

struct RowDef {
    const char *label;
    std::string value;
    uint32_t val_col;
    bool adjustable;
};

void RasterizeMenuLocked(bool has_toast) {
    const uint32_t w = kCanvasMaxW;
    const uint32_t h = kCanvasMaxH;
    g_ov.canvas.assign(size_t(w) * size_t(h), 0u);
    uint32_t *buf = g_ov.canvas.data();

    // Outer glass card + Ford Motorsport blue top stripe
    FillRect(buf, w, h, 0, 0, static_cast<int>(w), static_cast<int>(h), C_CardBg());
    FillRect(buf, w, h, 0, 0, static_cast<int>(w), 4, C_FordBlue());
    StrokeRect(buf, w, h, 0, 0, static_cast<int>(w), static_cast<int>(h), C_Border());

    // Header
    const char *title = Tr("福特赛车 3  ·  Switch 移植增强控制菜单", "FORD RACING 3  -  SWITCH CONTROL MENU");
    DrawText(buf, w, h, 24, 36, title, 22, C_Text());

    const char *badge = "FR3-SWITCH v0.3";
    int bw = MeasureText(badge, 14) + 18;
    FillRect(buf, w, h, static_cast<int>(w) - bw - 22, 16, bw, 24, C_StripBg());
    StrokeRect(buf, w, h, static_cast<int>(w) - bw - 22, 16, bw, 24, C_FordCyan());
    DrawText(buf, w, h, static_cast<int>(w) - bw - 13, 33, badge, 14, C_FordCyan());

    // 4 GT4R-style navigation tabs
    const char *tab_names[kTabCount] = {
        Tr("画面显示", "Display"),
        Tr("图形与界面", "Graphics & HUD"),
        Tr("存档与系统", "Save & System"),
        Tr("按键与状态", "Controls & Info"),
    };
    const int tab_y = 50;
    const int tab_h = 32;
    const int tab_gap = 8;
    const int tab_w = (static_cast<int>(w) - 48 - tab_gap * (kTabCount - 1)) / kTabCount;
    for (int t = 0; t < kTabCount; ++t) {
        int tx = 24 + t * (tab_w + tab_gap);
        bool sel = (t == g_ov.active_tab);
        FillRect(buf, w, h, tx, tab_y, tab_w, tab_h, sel ? C_TabSelBg() : C_TabBg());
        StrokeRect(buf, w, h, tx, tab_y, tab_w, tab_h, sel ? C_FordCyan() : C_Border());
        int tw = MeasureText(tab_names[t], 16);
        DrawText(buf, w, h, tx + (tab_w - tw) / 2, tab_y + 22, tab_names[t], 16, sel ? C_Text() : C_Muted());
    }

    // Live telemetry strip
    FillRect(buf, w, h, 24, 90, static_cast<int>(w) - 48, 30, C_StripBg());
    StrokeRect(buf, w, h, 24, 90, static_cast<int>(w) - 48, 30, C_Border());
    char tel_line[224];
    std::snprintf(tel_line, sizeof(tel_line),
                  Tr("当前输出: %s (720p) | %.1f FPS | 绘制: %u | 存档: %s | 语言: %s",
                     "Output: %s (720p) | %.1f FPS | Draws: %u | Save: %s | Lang: %s"),
                  fr3_cfg_is_43() ? Tr("4:3黑边", "4:3") : Tr("16:9宽屏", "16:9 Hor+"),
                  g_ov.live_fps, static_cast<unsigned>(g_ov.live_draws),
                  fr3_cfg_get_displayed_save_mode() ? Tr("全存档100%", "100% Full") : Tr("自己存档", "My Save"),
                  fr3_cfg_is_zh_cn() ? Tr("简体中文", "zh_CN") : "English");
    DrawText(buf, w, h, 36, 111, tel_line, 15, C_FordCyan());

    // Build rows for active tab
    std::vector<RowDef> rows;
    char tmp[64];
    if (g_ov.active_tab == 0) {
        rows.push_back({
            Tr("画面比例 (Aspect Ratio)", "Aspect Ratio"),
            fr3_cfg_is_43() ? Tr("4:3 经典（两侧黑边，零形变）", "4:3 Classic (Black Sidebars)")
                            : Tr("16:9 真宽屏（Hor+ 两侧补画）", "16:9 True Widescreen (Hor+)"),
            fr3_cfg_is_43() ? C_Amber() : C_FordCyan(), true
        });
        rows.push_back({
            Tr("16:9 菜单补边与图块重绘 (Wide Wings)", "16:9 Menu Wide Wings & Bars"),
            g_fr3_cfg.menu_wide_wings ? Tr("开启（智能背景补边 + 宽屏栏）", "ON (Seamless Wings + Bars)")
                                      : Tr("关闭（菜单居中 4:3 黑边）", "OFF (4:3 Pillarbox Menus)"),
            g_fr3_cfg.menu_wide_wings ? C_Green() : C_Muted(), true
        });
        std::snprintf(tmp, sizeof(tmp), "%+d°%s", g_fr3_cfg.fov_offset_deg,
                      g_fr3_cfg.fov_offset_deg == 0 ? Tr("（默认）", " (Default)") : "");
        rows.push_back({ Tr("3D 摄像机视野扩展 (FOV Offset)", "3D Camera FOV Offset"), tmp, C_Text(), true });
        std::snprintf(tmp, sizeof(tmp), "%dx%s", g_fr3_cfg.aniso_level,
                      g_fr3_cfg.aniso_level == 8 ? Tr("（推荐）", " (Rec)") : "");
        rows.push_back({ Tr("各向异性过滤 (Anisotropy)", "Anisotropic Filtering"), tmp, C_Green(), true });
        rows.push_back({
            Tr("纹理过滤模式 (Texture Filter)", "Texture Filtering"),
            g_fr3_cfg.bilinear_filter ? Tr("双线性平滑（推荐）", "Bilinear (Smooth)") : Tr("点采样（复古锐利）", "Point (Sharp)"),
            C_Text(), true
        });
        if (g_fr3_cfg.fps_cap == 0) std::snprintf(tmp, sizeof(tmp), "%s", Tr("无限制（跑分模式）", "Uncapped"));
        else std::snprintf(tmp, sizeof(tmp), "%d FPS%s", g_fr3_cfg.fps_cap,
                           g_fr3_cfg.fps_cap == 60 ? Tr("（流畅推荐）", " (Recommended)") : "");
        rows.push_back({ Tr("帧率上限调节 (FPS Cap)", "Frame Rate Cap"), tmp,
                         (g_fr3_cfg.fps_cap == 60) ? C_Green() : C_Amber(), true });
        std::snprintf(tmp, sizeof(tmp), "%.2f%s", g_fr3_cfg.gamma_pct * 0.01,
                      g_fr3_cfg.gamma_pct == 100 ? Tr("（默认）", " (Default)") : "");
        rows.push_back({ Tr("画面伽马亮度 (Gamma)", "Display Gamma"), tmp, C_Text(), true });
        rows.push_back({
            Tr("左上角性能状态栏 (Mode HUD)", "Top-Left Mode & FPS Pill"),
            g_fr3_cfg.show_hud_pill ? Tr("显示", "Shown") : Tr("隐藏", "Hidden"),
            g_fr3_cfg.show_hud_pill ? C_Green() : C_Muted(), true
        });
    } else if (g_ov.active_tab == 1) {
        rows.push_back({
            Tr("车辆实时动态阴影 (Car Shadows)", "Dynamic Car Shadows"),
            g_fr3_cfg.shadows_enabled ? Tr("开启（推荐）", "ON (Recommended)") : Tr("关闭（极速提帧）", "OFF (Faster)"),
            g_fr3_cfg.shadows_enabled ? C_Green() : C_Amber(), true
        });
        rows.push_back({
            Tr("车身环境反射贴图 (Env Mapping)", "Environment Reflections"),
            g_fr3_cfg.envmap_enabled ? Tr("开启（推荐）", "ON (Recommended)") : Tr("关闭", "OFF"),
            g_fr3_cfg.envmap_enabled ? C_Green() : C_Muted(), true
        });
        const char *pm[3] = { Tr("关闭", "Off"), Tr("精简（性能）", "Reduced"), Tr("完整（推荐）", "Full (Rec)") };
        rows.push_back({ Tr("赛道天气与粒子特效 (Particles)", "Weather & Tire Particles"),
                         pm[std::clamp(g_fr3_cfg.particles_mode, 0, 2)], C_Text(), true });
        rows.push_back({
            Tr("赛中 HUD 界面布局 (Race HUD)", "In-Race HUD Layout"),
            g_fr3_cfg.hud_layout_mode == 0 ? Tr("16:9 宽屏贴边（1:1 不拉伸）", "16:9 Edge-Anchored (1:1)")
                                           : Tr("4:3 居中安全区", "4:3 Centered Safe Zone"),
            C_FordCyan(), true
        });
        const char *mm[3] = { Tr("跟随游戏设置", "Game Default"), Tr("强制开启", "Force ON"), Tr("强制关闭", "Force OFF") };
        rows.push_back({ Tr("车内后视镜 (Rearview Mirror)", "Rearview Mirror"),
                         mm[std::clamp(g_fr3_cfg.mirror_mode, 0, 2)], C_Text(), true });
        const char *dd[3] = { Tr("原版 (1.0x / 800m)", "Original (1.0x)"),
                              Tr("远距 (1.5x / 1200m)", "Extended (1.5x)"),
                              Tr("极限 (2.0x / 1600m)", "Ultra (2.0x)") };
        rows.push_back({ Tr("3D 赛道绘制视距 (Draw Distance)", "3D Draw Distance"),
                         dd[std::clamp(g_fr3_cfg.draw_dist_idx, 0, 2)], C_Text(), true });
    } else if (g_ov.active_tab == 2) {
        const bool is_full = (fr3_cfg_get_displayed_save_mode() != 0);
        rows.push_back({
            Tr("存档模式切换 (Save Profile)", "Save Profile Mode"),
            is_full ? Tr("全存档（全车/全赛道/全赛事 100%）", "100% Full Save (All Unlocked)")
                    : Tr("自己存档（个人游玩进度）", "My Save (Personal Progress)"),
            is_full ? C_Amber() : C_FordCyan(), true
        });
        rows.push_back({
            Tr("游戏与菜单语言 (Language)", "Game & Menu Language"),
            g_fr3_cfg.language_mode ? Tr("简体中文（全游戏完整汉化）", "Simplified Chinese (Full)")
                                    : "English (Original UK)",
            C_FordCyan(), true
        });
        std::snprintf(tmp, sizeof(tmp), "%d%%", g_fr3_cfg.cjk_font_scale_pct);
        rows.push_back({ Tr("游戏内中文字体缩放 (CJK Scale)", "In-Game CJK Font Scale"), tmp, C_Text(), true });
        std::snprintf(tmp, sizeof(tmp), "%d%%", g_fr3_cfg.master_volume_pct);
        rows.push_back({ Tr("系统音频总音量 (Master Volume)", "Master Audio Volume"), tmp, C_Green(), true });
        rows.push_back({
            Tr("体感左右方向盘 (Gyro Steering)", "6-Axis Gyro Steering Wheel"),
            g_fr3_cfg.gyro_steer_enabled ? Tr("开启（倾斜机身/手柄转向）", "ON (Tilt Switch / Pro)")
                                         : Tr("关闭（仅摇杆与十字键）", "OFF (Stick / D-Pad Only)"),
            g_fr3_cfg.gyro_steer_enabled ? C_Green() : C_Muted(), true
        });
        std::snprintf(tmp, sizeof(tmp), "%d%%%s", g_fr3_cfg.gyro_sensitivity_pct,
                      g_fr3_cfg.gyro_sensitivity_pct == 100 ? Tr("（推荐）", " (Rec)") : "");
        rows.push_back({ Tr("体感方向盘灵敏度 (Gyro Sens)", "Gyro Wheel Sensitivity"), tmp, C_FordCyan(), true });
        rows.push_back({
            Tr("保存当前配置到 SD 卡 (Save Config)", "Save Settings to SD Card"),
            Tr("[ 按 A 立即保存 ]", "[ PRESS A TO SAVE ]"), C_Green(), false
        });
        rows.push_back({
            Tr("恢复全部推荐默认设置 (Reset)", "Reset to Recommended Defaults"),
            Tr("[ 按 A 恢复默认 ]", "[ PRESS A TO RESET ]"), C_Amber(), false
        });
        rows.push_back({
            Tr("安全退出游戏至桌面 (Clean Exit)", "Clean Exit to Horizon OS"),
            Tr("[ 按 A 安全退出 ]", "[ PRESS A TO EXIT ]"), C_FordRed(), false
        });
    }

    if (g_ov.active_tab < 3) {
        const int list_y = 132;
        const int row_h = (rows.size() > 8u) ? 39 : 44;
        const int row_gap = (rows.size() > 8u) ? 4 : 5;
        const int text_y_off = (rows.size() > 8u) ? 26 : 29;
        const int font_px = (rows.size() > 8u) ? 16 : 17;
        for (size_t i = 0; i < rows.size(); ++i) {
            int ry = list_y + static_cast<int>(i) * (row_h + row_gap);
            bool sel = (static_cast<int>(i) == g_ov.selected_row);
            FillRect(buf, w, h, 24, ry, static_cast<int>(w) - 48, row_h, sel ? C_RowSelBg() : C_RowBg());
            if (sel) {
                FillRect(buf, w, h, 24, ry, 5, row_h, C_FordCyan());
                StrokeRect(buf, w, h, 24, ry, static_cast<int>(w) - 48, row_h, C_FordCyan());
            }
            DrawText(buf, w, h, 42, ry + text_y_off, rows[i].label, font_px, sel ? C_Text() : C_Muted());
            char vb[160];
            if (rows[i].adjustable && sel) {
                std::snprintf(vb, sizeof(vb), "<  %s  >", rows[i].value.c_str());
            } else {
                std::snprintf(vb, sizeof(vb), "%s", rows[i].value.c_str());
            }
            int vw = MeasureText(vb, font_px);
            DrawText(buf, w, h, static_cast<int>(w) - 40 - vw, ry + text_y_off, vb, font_px, rows[i].val_col);
        }
    } else {
        // Tab 3: Controls & Build Info Card
        const char *ctrl_rows[][2] = {
            { Tr("右摇杆上推 / ZR", "Right Stick Up / ZR"),   Tr("模拟线性油门加速（支持 GC 扳机）", "Analog Throttle / Accelerate") },
            { Tr("右摇杆下拉 / ZL", "Right Stick Down / ZL"), Tr("模拟线性刹车 / 倒车", "Analog Brake / Reverse") },
            { Tr("左摇杆 / 十字键 / 体感", "Stick / D-Pad / Gyro"), Tr("左右转向（支持六轴体感方向盘）/ 菜单导航", "Steering (6-Axis Gyro Wheel) / Menu Nav") },
            { Tr("A / B 键", "A / B Buttons"),            Tr("确认选择 / 返回上一级", "Confirm / Back") },
            { Tr("X / Y 键", "X / Y Buttons"),            Tr("氮气加速 / 手刹漂移", "Boost / Handbrake") },
            { Tr("L / R 键", "L / R Bumpers"),            Tr("降挡 / 升挡（菜单内切换分页）", "Gear Down / Up (Tabs in Menu)") },
            { Tr("- / + 键", "Minus / Plus"),             Tr("切换驾驶视角 / 暂停比赛", "Change Camera / Pause Race") },
            { Tr("L + R + 减号 (-)", "L + R + Minus"),    Tr("随时呼出 / 关闭本 Switch 控制菜单", "Open / Close this Switch Menu") },
            { Tr("L + R + X / Y", "L + R + X / Y"),       Tr("一键切换 16:9↔4:3  /  开关帧率条", "Quick 16:9<->4:3 / Toggle HUD Pill") },
        };
        int y = 136;
        for (const auto &cr : ctrl_rows) {
            FillRect(buf, w, h, 24, y, static_cast<int>(w) - 48, 34, C_RowBg());
            DrawText(buf, w, h, 42, y + 23, cr[0], 16, C_FordCyan());
            DrawText(buf, w, h, 290, y + 23, cr[1], 16, C_Text());
            y += 38;
        }
        char build_id[80];
        fr3_switch_format_build_id(build_id, sizeof(build_id));
        char ver_line[192];
        std::snprintf(ver_line, sizeof(ver_line),
                      Tr("引擎: libdeko3d 0.5.0 原生 Maxwell  |  字库: Horizon 共享中文字体  |  Build: %.12s",
                         "Backend: Native libdeko3d 0.5.0 Maxwell | Font: Horizon Shared CJK | Build: %.12s"),
                      build_id);
        FillRect(buf, w, h, 24, y + 6, static_cast<int>(w) - 48, 30, C_StripBg());
        DrawText(buf, w, h, 38, y + 26, ver_line, 14, C_Muted());
    }

    // Toast or tip bar
    const int msg_y = 532;
    if (has_toast && !g_ov.toast_text.empty()) {
        FillRect(buf, w, h, 24, msg_y, static_cast<int>(w) - 48, 28, g_ov.toast_ok ? C_ToastOk() : C_ToastWarn());
        FillRect(buf, w, h, 24, msg_y, 4, 28, g_ov.toast_ok ? C_Green() : C_Amber());
        DrawText(buf, w, h, 38, msg_y + 20, g_ov.toast_text.c_str(), 15, C_Text());
    } else {
        const char *tip = Tr("提示：所有画质、宽屏比例、中英文切换均实时生效，无需重启游戏",
                             "Tip: Aspect ratio, graphics & language changes apply live without restart.");
        FillRect(buf, w, h, 24, msg_y, static_cast<int>(w) - 48, 28, C_StripBg());
        DrawText(buf, w, h, 38, msg_y + 20, tip, 14, C_Muted());
    }

    // Footer bar
    FillRect(buf, w, h, 0, static_cast<int>(h) - 34, static_cast<int>(w), 34, C_StripBg());
    FillRect(buf, w, h, 0, static_cast<int>(h) - 34, static_cast<int>(w), 1, C_Border());
    const char *footer = Tr("L / R 切换分页   |   上下选择   |   左右/A 调整确认   |   B 或 L+R+减号 返回游戏",
                            "L / R: Tabs   |   Up/Down: Select   |   Left/Right/A: Change   |   B / L+R+-: Close");
    DrawText(buf, w, h, 24, static_cast<int>(h) - 11, footer, 14, C_Muted());

    g_ov.active_w = w;
    g_ov.active_h = h;
}

} // namespace

extern "C" {

int fr3_overlay_is_open(void) {
    return g_ov.menu_open.load(std::memory_order_acquire);
}

void fr3_overlay_set_open(int open) {
    EnsureLock();
    rmutexLock(&g_ov.lock);
    int v = open ? 1 : 0;
    if (g_ov.menu_open.load(std::memory_order_relaxed) != v) {
        g_ov.menu_open.store(v, std::memory_order_release);
        g_ov.revision++;
    }
    rmutexUnlock(&g_ov.lock);
}

void fr3_overlay_show_toast(const char *utf8_text, int is_success, uint32_t duration_ms) {
    EnsureLock();
    rmutexLock(&g_ov.lock);
    ShowToastLocked(utf8_text, is_success != 0, duration_ms);
    rmutexUnlock(&g_ov.lock);
}

int fr3_overlay_handle_pad(uint64_t buttons, int32_t stick_x, int32_t stick_y) {
    EnsureLock();
    rmutexLock(&g_ov.lock);

    const uint64_t prev = g_ov.prev_buttons;
    const uint64_t pressed = buttons & ~prev;
    g_ov.prev_buttons = buttons;

    const bool lr = (buttons & (HidNpadButton_L | HidNpadButton_R)) == (HidNpadButton_L | HidNpadButton_R);
    const bool combo_menu   = lr && ((buttons & HidNpadButton_Minus) != 0);
    const bool combo_aspect = lr && ((buttons & HidNpadButton_X) != 0) && !combo_menu;
    const bool combo_hud    = lr && ((buttons & HidNpadButton_Y) != 0) && !combo_menu;

    if (combo_menu && !g_ov.prev_combo_menu) {
        int next_open = g_ov.menu_open.load(std::memory_order_relaxed) ? 0 : 1;
        g_ov.menu_open.store(next_open, std::memory_order_release);
        if (!next_open) g_ov.eat_close_release = true;
        g_ov.revision++;
        g_ov.prev_combo_menu = true;
        fr3_switch_log("[OVERLAY] Submenu toggled -> %s", next_open ? "OPEN" : "CLOSED");
        rmutexUnlock(&g_ov.lock);
        return 1;
    }
    g_ov.prev_combo_menu = combo_menu;

    if (!g_ov.menu_open.load(std::memory_order_relaxed)) {
        if (g_ov.eat_close_release) {
            constexpr uint64_t kCloseMask =
                HidNpadButton_B | HidNpadButton_L | HidNpadButton_R |
                HidNpadButton_Minus | HidNpadButton_X | HidNpadButton_Y;
            if ((buttons & kCloseMask) != 0) {
                rmutexUnlock(&g_ov.lock);
                return 1;
            }
            g_ov.eat_close_release = false;
        }
        if (combo_aspect && !g_ov.prev_combo_aspect) {
            AdjustItemLocked(0, 0, 1, true);
            g_ov.prev_combo_aspect = true;
            g_ov.eat_close_release = true;
            rmutexUnlock(&g_ov.lock);
            return 1;
        }
        g_ov.prev_combo_aspect = combo_aspect;

        if (combo_hud && !g_ov.prev_combo_hud) {
            g_fr3_cfg.show_hud_pill = !g_fr3_cfg.show_hud_pill;
            g_ov.revision++;
            g_ov.prev_combo_hud = true;
            g_ov.eat_close_release = true;
            rmutexUnlock(&g_ov.lock);
            return 1;
        }
        g_ov.prev_combo_hud = combo_hud;

        rmutexUnlock(&g_ov.lock);
        return 0;
    }

    // Menu is OPEN: intercept all gamepad input
    if (pressed & HidNpadButton_B) {
        g_ov.menu_open.store(0, std::memory_order_release);
        g_ov.eat_close_release = true;
        g_ov.revision++;
        rmutexUnlock(&g_ov.lock);
        return 1;
    }
    if (pressed & HidNpadButton_L) {
        g_ov.active_tab = (g_ov.active_tab + kTabCount - 1) % kTabCount;
        g_ov.selected_row = 0;
        g_ov.revision++;
        rmutexUnlock(&g_ov.lock);
        return 1;
    }
    if (pressed & HidNpadButton_R) {
        g_ov.active_tab = (g_ov.active_tab + 1) % kTabCount;
        g_ov.selected_row = 0;
        g_ov.revision++;
        rmutexUnlock(&g_ov.lock);
        return 1;
    }

    int cur_dir = 0;
    if ((buttons & HidNpadButton_Up)    || stick_y >  18000) cur_dir = 1;
    else if ((buttons & HidNpadButton_Down)  || stick_y < -18000) cur_dir = 2;
    else if ((buttons & HidNpadButton_Left)  || stick_x < -18000) cur_dir = 3;
    else if ((buttons & HidNpadButton_Right) || stick_x >  18000) cur_dir = 4;

    bool fire_dir = false;
    const uint64_t now = NowMs();
    if (cur_dir == 0) {
        g_ov.repeat_dir = 0;
    } else if (cur_dir != g_ov.repeat_dir) {
        g_ov.repeat_dir = cur_dir;
        g_ov.repeat_dir_ms = now + 260ULL;
        fire_dir = true;
    } else if (now >= g_ov.repeat_dir_ms) {
        g_ov.repeat_dir_ms = now + 110ULL;
        fire_dir = true;
    }

    const int n_rows = RowCountForTab(g_ov.active_tab);
    if (fire_dir && n_rows > 0) {
        if (cur_dir == 1) {
            g_ov.selected_row = (g_ov.selected_row + n_rows - 1) % n_rows;
            g_ov.revision++;
        } else if (cur_dir == 2) {
            g_ov.selected_row = (g_ov.selected_row + 1) % n_rows;
            g_ov.revision++;
        } else if (cur_dir == 3) {
            AdjustItemLocked(g_ov.active_tab, g_ov.selected_row, -1, false);
        } else if (cur_dir == 4) {
            AdjustItemLocked(g_ov.active_tab, g_ov.selected_row, 1, false);
        }
    }

    if ((pressed & HidNpadButton_A) && n_rows > 0) {
        AdjustItemLocked(g_ov.active_tab, g_ov.selected_row, 1, true);
    }

    rmutexUnlock(&g_ov.lock);
    return 1;
}

void fr3_overlay_update_telemetry(float fps, float frame_ms, uint32_t draws) {
    EnsureLock();
    const uint64_t now = NowMs();
    if (now - g_ov.last_tel_ms < 450ULL) return;
    rmutexLock(&g_ov.lock);
    g_ov.live_fps = fps;
    g_ov.live_ms = frame_ms;
    g_ov.live_draws = draws;
    g_ov.last_tel_ms = now;
    g_ov.revision++;
    rmutexUnlock(&g_ov.lock);
}

void RasterizeBootSplashLocked() {
    constexpr uint32_t W = 1280u;
    constexpr uint32_t H = 720u;
    g_ov.active_w = W;
    g_ov.active_h = H;
    g_ov.canvas.resize(size_t(W) * H);
    uint32_t *buf = g_ov.canvas.data();

    // Deep Ford Motorsport midnight-blue gradient + soft center radial glow
    for (uint32_t y = 0; y < H; ++y) {
        const float fy = static_cast<float>(y) / static_cast<float>(H);
        const float dy = (fy - 0.48f) * 2.1f;
        const float dy2 = dy * dy;
        uint32_t *row = buf + size_t(y) * W;
        for (uint32_t x = 0; x < W; ++x) {
            const float fx = static_cast<float>(x) / static_cast<float>(W);
            const float dx = (fx - 0.50f) * 2.2f;
            const float glow = std::exp(-(dx * dx + dy2) * 1.9f);
            const float r = std::min(255.0f, 6.0f  + 10.0f * (1.0f - fy) + 18.0f * glow);
            const float g = std::min(255.0f, 12.0f + 18.0f * (1.0f - fy) + 52.0f * glow);
            const float b = std::min(255.0f, 24.0f + 36.0f * (1.0f - fy) + 104.0f * glow);
            row[x] = PackRgba(static_cast<uint8_t>(r), static_cast<uint8_t>(g),
                              static_cast<uint8_t>(b), 255u);
        }
    }

    // Subtle telemetry grid lines
    const uint32_t grid_c = PackRgba(72, 136, 204, 18);
    for (int gx = 0; gx < static_cast<int>(W); gx += 64) {
        FillRect(buf, W, H, gx, 0, 1, static_cast<int>(H), grid_c);
    }
    for (int gy = 0; gy < static_cast<int>(H); gy += 64) {
        FillRect(buf, W, H, 0, gy, static_cast<int>(W), 1, grid_c);
    }

    // Top & bottom motorsport accent bars
    FillRect(buf, W, H, 0, 0, static_cast<int>(W), 5, C_FordBlue());
    FillRect(buf, W, H, 0, static_cast<int>(H) - 5, static_cast<int>(W), 5, C_FordCyan());

    // Top badge pill
    const char *badge = "NINTENDO SWITCH 原生移植版  ·  FR3-SWITCH v0.3.0";
    const int badge_px = 19;
    const int badge_w = MeasureText(badge, badge_px);
    const int pill_w = badge_w + 56;
    const int pill_x = (static_cast<int>(W) - pill_w) / 2;
    const int pill_y = 198;
    FillRect(buf, W, H, pill_x, pill_y, pill_w, 38, PackRgba(10, 76, 152, 220));
    StrokeRect(buf, W, H, pill_x, pill_y, pill_w, 38, C_FordCyan());
    DrawText(buf, W, H, pill_x + 28, pill_y + 26, badge, badge_px, PackRgba(226, 246, 255, 255));

    // Hero dedication line: "由 ArakiW 敬献"
    const char *hero = "由 ArakiW 敬献";
    const int hero_px = 68;
    const int hero_w = MeasureText(hero, hero_px);
    const int hero_x = (static_cast<int>(W) - hero_w) / 2;
    const int hero_y = 358;
    DrawText(buf, W, H, hero_x + 3, hero_y + 4, hero, hero_px, PackRgba(0, 8, 20, 185));
    DrawText(buf, W, H, hero_x, hero_y, hero, hero_px, PackRgba(248, 252, 255, 255));

    // Luminous center divider line
    FillRect(buf, W, H, (static_cast<int>(W) - 360) / 2, 396, 360, 3, C_FordCyan());
    FillRect(buf, W, H, (static_cast<int>(W) - 120) / 2, 395, 120, 5, C_FordBlue());

    // Subtitle
    const char *sub = "《福特赛车 3》Nintendo Switch 汉化加强版";
    const int sub_px = 26;
    const int sub_w = MeasureText(sub, sub_px);
    DrawText(buf, W, H, (static_cast<int>(W) - sub_w) / 2, 448, sub, sub_px, PackRgba(136, 222, 250, 255));

    // Subtle footer
    const char *foot = "Ford Racing 3  ·  原生 libdeko3d 60 FPS  ·  16:9 真宽屏 Hor+  ·  双存档热切换";
    const int foot_px = 17;
    const int foot_w = MeasureText(foot, foot_px);
    DrawText(buf, W, H, (static_cast<int>(W) - foot_w) / 2, 656, foot, foot_px, PackRgba(148, 174, 206, 225));
}

void fr3_overlay_set_boot_splash(int active, float brightness) {
    EnsureLock();
    rmutexLock(&g_ov.lock);
    const bool new_active = (active != 0);
    if (new_active != g_ov.boot_splash_active) {
        g_ov.boot_splash_active = new_active;
        g_ov.revision++;
    }
    if (brightness < 0.0f) brightness = 0.0f;
    if (brightness > 1.0f) brightness = 1.0f;
    g_ov.boot_splash_brightness = brightness;
    rmutexUnlock(&g_ov.lock);
}

int fr3_overlay_is_boot_splash_active(float *out_brightness) {
    EnsureLock();
    rmutexLock(&g_ov.lock);
    int act = g_ov.boot_splash_active ? 1 : 0;
    if (out_brightness) *out_brightness = g_ov.boot_splash_brightness;
    rmutexUnlock(&g_ov.lock);
    return act;
}

const uint8_t *fr3_overlay_prepare_rgba(uint32_t *out_w, uint32_t *out_h,
                                        float *out_dst_x, float *out_dst_y,
                                        uint32_t *out_gen, int *out_is_menu) {
    EnsureLock();
    rmutexLock(&g_ov.lock);
    const bool splash = g_ov.boot_splash_active;
    if (splash) {
        if (g_ov.output_gen == 0u || !g_ov.rendered_splash) {
            RasterizeBootSplashLocked();
            g_ov.rendered_rev = g_ov.revision;
            g_ov.rendered_splash = true;
            g_ov.rendered_menu = false;
            g_ov.rendered_toast = false;
            g_ov.output_gen++;
        }
        if (out_w) *out_w = g_ov.active_w;
        if (out_h) *out_h = g_ov.active_h;
        if (out_dst_x) *out_dst_x = 0.0f;
        if (out_dst_y) *out_dst_y = 0.0f;
        if (out_gen) *out_gen = g_ov.output_gen;
        if (out_is_menu) *out_is_menu = 2;
        const uint8_t *ptr = reinterpret_cast<const uint8_t *>(g_ov.canvas.data());
        rmutexUnlock(&g_ov.lock);
        return ptr;
    }

    const bool menu = (g_ov.menu_open.load(std::memory_order_acquire) != 0);
    const bool hud  = (g_fr3_cfg.show_hud_pill != 0);
    const bool has_toast = (!g_ov.toast_text.empty() && NowMs() < g_ov.toast_expire_ms);

    if (!menu && !hud && !has_toast) {
        g_ov.rendered_splash = false;
        rmutexUnlock(&g_ov.lock);
        return nullptr;
    }

    const bool dirty = (g_ov.output_gen == 0u) ||
                       g_ov.rendered_splash ||
                       (g_ov.revision != g_ov.rendered_rev) ||
                       (menu != g_ov.rendered_menu) ||
                       (has_toast != g_ov.rendered_toast);
    if (dirty) {
        if (menu) RasterizeMenuLocked(has_toast);
        else      RasterizeHudLocked(has_toast);
        g_ov.rendered_rev = g_ov.revision;
        g_ov.rendered_menu = menu;
        g_ov.rendered_toast = has_toast;
        g_ov.rendered_splash = false;
        g_ov.output_gen++;
    }

    if (out_w) *out_w = g_ov.active_w;
    if (out_h) *out_h = g_ov.active_h;
    if (out_dst_x) *out_dst_x = menu ? ((1280.0f - static_cast<float>(g_ov.active_w)) * 0.5f) : 16.0f;
    if (out_dst_y) *out_dst_y = menu ? ((720.0f  - static_cast<float>(g_ov.active_h)) * 0.5f) : 14.0f;
    if (out_gen) *out_gen = g_ov.output_gen;
    if (out_is_menu) *out_is_menu = menu ? 1 : 0;

    const uint8_t *ptr = reinterpret_cast<const uint8_t *>(g_ov.canvas.data());
    rmutexUnlock(&g_ov.lock);
    return ptr;
}

} // extern "C"
