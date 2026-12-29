/* \modules5\graphics\pc\texfont.c - Functional C11/LP64 decompilation from retail Oct06 fr3.exe (63_texfont.asm).
 * Reads retail FONTS/fontbase.dat + FONTS/fontdata.dat into power-of-2 32-bit texture atlases
 * and renders Unicode text via the engine's 2D textured polygon pipeline. */

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <math.h>
#include <rgb.h>
#include <memalloc.h>
#include <safemem.h>
#include <files.h>
#include <filemem.h>
#include <debug.h>
#include <screen.h>
#include <vertex.h>
#include <clip.h>
#include <fpu.h>
#include <matrix.h>
#include <vector.h>
#include "../platform/fr3_cjk_font.h"
#include "../platform/fr3_switch_cfg.h"

extern void fr3_switch_log(const char *fmt, ...);

typedef wchar_t wchar;

/* Exact mirror of modules5/graphics/fontsys.c structs */
typedef struct
{
	wchar first;
	wchar second;
	int offset;
} KERNING_PAIR;

typedef struct FONT_CHARACTER
{
	int unicode_value;
	unsigned char width;
	unsigned char height;
	unsigned char screen_index;
	unsigned char valid;
	int abcA;
	int abcB;
	int abcC;
	float u1;
	float v1;
	float u2;
	float v2;
	KERNING_PAIR *kerning_pairs;
	struct FONT_CHARACTER *succ;
} font_character;

typedef struct
{
	int loaded;
	int number_of_screens;
	void *screens;
	char *typename;
	int font_style;
	int font_height;
	int font_width;
	int font_baseline;
	int font_source_height;
	int font_source_width;
	int font_italics;
	float font_source_weight;
	int number_of_kerning_pairs;
	font_character *character_hash_table[32];
	KERNING_PAIR *kerning_pairs;
} font_type;

/* On-disk 0xac-byte record in FONTS/fontbase.dat */
typedef struct
{
	char name[0x80];
	int32_t style;
	int32_t num_chars;
	int32_t cell_w;
	int32_t cell_h;
	int32_t height;
	int32_t width;
	int32_t italics;
	int32_t num_kerning;
	float weight;
	int32_t kern_off;
	int32_t data_off;
} FONTBASE_ENTRY;
_Static_assert(sizeof(FONTBASE_ENTRY) == 0xac, "FONTBASE_ENTRY must match 0xac disk record");

extern RGB_COLOUR current_font_colour;
extern int data_58c968;
extern void *data_58cf68;
extern int data_5b34a4;
extern int data_5b34a8;
extern int data_5b6684;
extern int data_5b6694;
extern int data_5b6698;

extern int get_font_system_initialised(void);
extern int get_number_of_font_types(void);
extern font_type *get_current_font(void);
extern font_type *get_font_header_data(int font);
extern font_character *get_font_character(int unicode_value);
extern int get_kerning_offset(wchar *ptr);
extern float scale_x_to_screen(float x);
extern float func_418b40(float y);
extern void *func_417110(int width, int height, int format_index, int levels);
extern int func_417dc0(void *screen, int level);
extern int func_417f10(void *screen, int level);
extern int func_417f70(void *screen);
extern void func_418300(int x1, int y1, int x2, int y2, RGB_COLOUR colour);
extern void func_41a850(int x, int y, RGB_COLOUR colour);
extern void func_4244c0(void);
extern void set_d3d_gouraud_texture_shading(void *texture);
extern void set_d3d_alpha_fog_zbuffer(int alpha, int fog, int zbuffer, int zbuffer_write);
extern void set_d3d_render_state(int state, unsigned long value);
extern void set_d3d_sampler_state(int stage, int state, unsigned long value);
extern void draw_textured_flat_polygon(VERTEX *polygon, unsigned long colour, unsigned long specular);
extern int generate_2d_outcode(float x, float y);
extern void get_sin_cos_pair(float angle, float *sin_out, float *cos_out);
extern void safe_strcpy(char *dest, int max_len, const char *src);
extern int free_file_memory(MEMORY_POOL pool, void *data);

static MEMORY_POOL font_pc_pool = NO_MEMORY_POOL;
static char fontbase_filename[256];
static char fontdata_filename[256];
static int font_paths_set = 0;

/* =========================================================================
 * Dynamic Hi-DPI CJK Unicode Atlas Side-Table (keeps font_type ABI exact!)
 * ========================================================================= */
#define FR3_MAX_DYN_FONTS  32
#define FR3_MAX_DYN_PAGES  16
#define FR3_DYN_PAGE_W     512
#define FR3_DYN_PAGE_H     512
#define FR3_DYN_SCREEN_TAG 128

typedef struct {
	void *pages[FR3_MAX_DYN_PAGES];
	int num_pages;
	int cur_x;
	int cur_y;
	int row_h;
	int glyphs_cached;
} DynamicFontAtlas;

static DynamicFontAtlas s_dyn_atlases[FR3_MAX_DYN_FONTS];

static int find_font_slot_index(font_type *font)
{
	int n = get_number_of_font_types();
	int i;
	if (!font) return -1;
	if (n > FR3_MAX_DYN_FONTS) n = FR3_MAX_DYN_FONTS;
	for (i = 0; i < n; i++)
	{
		if (get_font_header_data(i) == font)
			return i;
	}
	return -1;
}

static void *fr3_texfont_get_dynamic_screen(font_type *font, int page_idx)
{
	int slot = find_font_slot_index(font);
	if (slot < 0 || page_idx < 0 || page_idx >= FR3_MAX_DYN_PAGES)
		return NULL;
	return s_dyn_atlases[slot].pages[page_idx];
}

static void *dyn_alloc_page(DynamicFontAtlas *da, int style)
{
	RGB_COLOUR clear_col;
	void *prev_screen;
	void *scr;

	if (da->num_pages >= FR3_MAX_DYN_PAGES)
		return NULL;
	scr = func_417110(FR3_DYN_PAGE_W, FR3_DYN_PAGE_H, 3, 0);
	if (!scr)
		return NULL;
	prev_screen = func_417f90();
	clear_col.r = (style == 2) ? 0 : 255;
	clear_col.g = (style == 2) ? 0 : 255;
	clear_col.b = (style == 2) ? 0 : 255;
	clear_col.a = 0;
	func_417f70(scr);
	if (func_417dc0(data_58cf68, 0))
	{
		int py, px;
		for (py = 0; py < FR3_DYN_PAGE_H; py++)
			for (px = 0; px < FR3_DYN_PAGE_W; px++)
				func_41a850(px, py, clear_col);
		func_417f10(data_58cf68, 0);
	}
	func_417f70(prev_screen);
	da->pages[da->num_pages] = scr;
	da->cur_x = 1;
	da->cur_y = 1;
	da->row_h = 0;
	da->num_pages++;
	return scr;
}

/* Rasterize any missing Unicode character (>= 0x80, CJK + punctuation) via Horizon OS
 * FreeType shared font into a hi-DPI (1.5x on 720p) dynamic RGBA8 atlas page. */
font_character *fr3_texfont_get_or_rasterize_unicode(font_type *font, int unicode_value)
{
	static uint8_t alpha_buf[128 * 128];
	int slot;
	DynamicFontAtlas *da;
	Fr3CjkGlyphInfo gi;
	float scale_y;
	int virtual_h, source_h, px_size, phys_h, pad;
	int draw_x, draw_y, used_w, baseline;
	int page_idx;
	void *page_scr;
	void *prev_screen;
	font_character *ch;
	int hash;

	if (!font || unicode_value < 0x80 || !fr3_cjk_font_is_ready())
		return NULL;

	slot = find_font_slot_index(font);
	if (slot < 0)
		return NULL;
	da = &s_dyn_atlases[slot];

	scale_y = (data_5b34a8 > 0) ? ((float)data_5b34a8 / 480.0f) : 1.5f;
	virtual_h = (font->font_height > 0) ? font->font_height : 20;
	source_h = (font->font_source_height > 0) ? font->font_source_height : virtual_h;
	phys_h = (int)roundf((float)virtual_h * scale_y);
	if (phys_h < 16) phys_h = 16;
	if (phys_h > 96) phys_h = 96;

	{
		float cjk_scale = (float)g_fr3_cfg.cjk_font_scale_pct / 100.0f;
		if (cjk_scale < 0.75f) cjk_scale = 0.75f;
		if (cjk_scale > 1.25f) cjk_scale = 1.25f;
		px_size = (int)roundf((float)source_h * scale_y * 0.88f * cjk_scale);
	}
	if (px_size < 15) px_size = 15;
	if (px_size > phys_h - 2) px_size = phys_h - 2;
	if (px_size > 72) px_size = 72;

	memset(&gi, 0, sizeof(gi));
	if (!fr3_cjk_rasterize_glyph((uint32_t)unicode_value, px_size, alpha_buf, (int)sizeof(alpha_buf), &gi))
		return NULL;

	pad = (font->font_style == 2) ? 2 : 1;
	draw_x = pad;
	used_w = gi.width + pad * 2;
	if (used_w < 1) used_w = 1;
	if (used_w > 110) used_w = 110;

	baseline = (int)roundf((float)phys_h * 0.78f);
	if (gi.ascender > 0)
	{
		int b2 = (phys_h + gi.ascender) / 2;
		if (b2 > baseline - 4 && b2 < phys_h - pad)
			baseline = b2;
	}
	draw_y = baseline - gi.top;
	if (draw_y + gi.height + pad > phys_h)
		draw_y = phys_h - pad - gi.height;
	if (draw_y < pad)
		draw_y = pad;

	if (da->num_pages == 0)
	{
		if (!dyn_alloc_page(da, font->font_style))
			return NULL;
	}
	if (da->cur_x + used_w + 1 > FR3_DYN_PAGE_W)
	{
		da->cur_x = 1;
		da->cur_y += da->row_h + 1;
		da->row_h = 0;
	}
	if (da->cur_y + phys_h + 1 > FR3_DYN_PAGE_H)
	{
		if (!dyn_alloc_page(da, font->font_style))
			return NULL;
	}

	page_idx = da->num_pages - 1;
	page_scr = da->pages[page_idx];
	prev_screen = func_417f90();
	func_417f70(page_scr);
	if (func_417dc0(data_58cf68, 0))
	{
		int ly, lx;
		for (ly = 0; ly < phys_h; ly++)
		{
			for (lx = 0; lx < used_w; lx++)
			{
				int sx = lx - draw_x;
				int sy = ly - draw_y;
				uint8_t fg = 0;
				RGB_COLOUR px;

				if (sx >= 0 && sx < gi.width && sy >= 0 && sy < gi.height)
					fg = alpha_buf[sy * gi.width + sx];

				if (font->font_style == 2)
				{
					uint8_t outl = fg;
					int oy, ox;
					for (oy = -1; oy <= 1; oy++)
					{
						int ny = sy + oy;
						if (ny < 0 || ny >= gi.height) continue;
						for (ox = -1; ox <= 1; ox++)
						{
							int nx = sx + ox;
							if (nx < 0 || nx >= gi.width) continue;
							uint8_t v = alpha_buf[ny * gi.width + nx];
							if (v > outl) outl = v;
						}
					}
					px.r = fg;
					px.g = fg;
					px.b = fg;
					px.a = outl;
				}
				else
				{
					px.r = 255;
					px.g = 255;
					px.b = 255;
					px.a = fg;
				}
				if (px.a > 0)
					func_41a850(da->cur_x + lx, da->cur_y + ly, px);
			}
		}
		func_417f10(data_58cf68, 0);
	}
	func_417f70(prev_screen);

	ch = (font_character *)safe_malloc_aligned_memory(font_pc_pool, (int)sizeof(font_character), 0);
	memset(ch, 0, sizeof(font_character));
	ch->unicode_value = unicode_value;

	{
		int virt_w = (gi.width > 0) ? (int)roundf((float)used_w / scale_y) : 0;
		int virt_adv = (int)roundf((float)(gi.advance > 0 ? gi.advance : used_w) / scale_y);
		int virt_a = (gi.left > 0) ? (int)roundf((float)(gi.left - pad) / scale_y) : 0;
		if (virt_w > 255) virt_w = 255;
		if (virt_adv < 1) virt_adv = 1;
		if (virt_a < 0) virt_a = 0;

		ch->width = (unsigned char)virt_w;
		ch->height = (unsigned char)((virtual_h > 255) ? 255 : virtual_h);
		ch->screen_index = (unsigned char)(FR3_DYN_SCREEN_TAG + page_idx);
		ch->valid = 1;
		ch->abcA = virt_a;
		ch->abcB = virt_w;
		ch->abcC = virt_adv - virt_a - virt_w;
		ch->u1 = (float)da->cur_x / (float)FR3_DYN_PAGE_W;
		ch->v1 = (float)da->cur_y / (float)FR3_DYN_PAGE_H;
		ch->u2 = (float)(da->cur_x + used_w) / (float)FR3_DYN_PAGE_W;
		ch->v2 = (float)(da->cur_y + phys_h) / (float)FR3_DYN_PAGE_H;
		ch->kerning_pairs = NULL;
	}

	da->cur_x += used_w + 1;
	if (phys_h > da->row_h) da->row_h = phys_h;
	da->glyphs_cached++;

	hash = unicode_value & 31;
	ch->succ = font->character_hash_table[hash];
	font->character_hash_table[hash] = ch;
	return ch;
}

void initialise_font_system_platform(void)
{
	font_pc_pool = create_memory_pool("Font System (PC)");
}

void func_41e630(char *base_filename, char *data_filename)
{
	if (base_filename && file_exists(base_filename))
	{
		safe_strcpy(fontbase_filename, sizeof(fontbase_filename), base_filename);
		safe_strcpy(fontdata_filename, sizeof(fontdata_filename), data_filename);
	}
	else if (file_exists("fonts\\fontbase.dat"))
	{
		/* Upstream fr3-re hardcodes fonts\czech\fontbase.dat; fall back to English retail FONTS\fontbase.dat */
		safe_strcpy(fontbase_filename, sizeof(fontbase_filename), "fonts\\fontbase.dat");
		safe_strcpy(fontdata_filename, sizeof(fontdata_filename), "fonts\\fontdata.dat");
		fr3_switch_log("[TEXFONT] Fallback '%s' -> 'fonts\\fontbase.dat'", base_filename ? base_filename : "(null)");
	}
	else
	{
		safe_strcpy(fontbase_filename, sizeof(fontbase_filename), base_filename ? base_filename : "");
		safe_strcpy(fontdata_filename, sizeof(fontdata_filename), data_filename ? data_filename : "");
	}
	font_paths_set = 1;
}

void func_41e670(void)
{
	font_paths_set = 0;
}

void func_41e680(MEMORY_POOL pool, int font_index, char *name, int style, int width, int height, float weight, int italics)
{
	font_type *font;
	int found_idx = -1;
	int num_chars = 0;
	FONTBASE_ENTRY *entries = NULL;
	int num_entries = 0;
	int i;
	FILE *fp = NULL;
	void *prev_screen;
	int tex_w, tex_h;
	int max_w, max_h;
	int cols, rows, per_page, num_pages;
	void **screens;
	int cur_x = 0, cur_y = 0, cur_page = 0;
	RGB_COLOUR clear_col = {255, 255, 255, 0};

	(void)pool;

	if (!get_font_system_initialised())
	{
		set_error_location(__FILE__, __LINE__, 0);
		error_printf("Font System Not Initialised");
	}

	font = get_font_header_data(font_index);
	memset(font, 0, sizeof(font_type));
	font->loaded = 1;
	font->typename = (char *)safe_malloc_aligned_memory(font_pc_pool, (int)strlen(name) + 1, 0);
	safe_strcpy(font->typename, (int)strlen(name) + 1, name);
	font->font_source_height = height;
	font->font_source_width = width;
	font->font_source_weight = weight;
	font->font_italics = italics;
	font->font_style = style;

	if (file_exists(fontbase_filename))
	{
		unsigned int fsz = (unsigned int)file_size(fontbase_filename);
		num_entries = (int)(fsz / sizeof(FONTBASE_ENTRY));
		entries = (FONTBASE_ENTRY *)load_file_to_memory(font_pc_pool, fontbase_filename, NULL, 0, 0);
		if (entries)
		{
			for (i = 0; i < num_entries; i++)
			{
				if (stricmp(entries[i].name, name) == 0 &&
				    entries[i].height == height &&
				    entries[i].width == width &&
				    fabs((double)entries[i].weight - (double)weight) < 0.001 &&
				    entries[i].style == style &&
				    entries[i].italics == italics)
				{
					found_idx = i;
					num_chars = entries[i].num_chars;
					break;
				}
			}
			/* Cross-locale fallback (e.g., Czech "MS UI Gothic" vs English "Legal IssuesRegular"):
			 * match by exact (height, width, style, italics), then by font_index. */
			if (found_idx < 0)
			{
				for (i = 0; i < num_entries; i++)
				{
					if (entries[i].height == height &&
					    entries[i].width == width &&
					    entries[i].style == style &&
					    entries[i].italics == italics)
					{
						found_idx = i;
						num_chars = entries[i].num_chars;
						fr3_switch_log("[TEXFONT] Mapped font '%s' (h=%d) -> '%s' [%d]",
							name, height, entries[i].name, i);
						break;
					}
				}
			}
			if (found_idx < 0 && font_index >= 0 && font_index < num_entries)
			{
				found_idx = font_index;
				num_chars = entries[font_index].num_chars;
				fr3_switch_log("[TEXFONT] Fallback font '%s' (h=%d) -> slot %d '%s'",
					name, height, font_index, entries[font_index].name);
			}
			free_file_memory(font_pc_pool, entries);
			entries = NULL;
		}
	}

	if (found_idx < 0)
	{
		set_error_location(__FILE__, __LINE__, 0);
		error_printf("Font %s not found (Width %d, Height %d, Weight %f, Italics %d)",
			name, width, height, (double)weight, italics);
		return;
	}

	entries = (FONTBASE_ENTRY *)load_file_to_memory(font_pc_pool, fontbase_filename, NULL, 0, 0);
	fp = safe_fopen(fontdata_filename, "rb");
	prev_screen = func_417f90();

	if (!entries || !fp)
	{
		if (entries) free_file_memory(font_pc_pool, entries);
		if (fp) safe_fclose(fp);
		return;
	}

	font->font_width = entries[found_idx].cell_w;
	font->font_height = entries[found_idx].cell_h;
	font->number_of_kerning_pairs = entries[found_idx].num_kerning;
	font->kerning_pairs = NULL;

	if (font->number_of_kerning_pairs > 0)
	{
		font->kerning_pairs = (KERNING_PAIR *)safe_malloc_aligned_memory(
			font_pc_pool, font->number_of_kerning_pairs * (int)sizeof(KERNING_PAIR), 0);
		safe_fseek(fp, entries[found_idx].kern_off, SEEK_SET);
		safe_fread(font->kerning_pairs, (int)sizeof(KERNING_PAIR), font->number_of_kerning_pairs, fp);
	}

	max_w = (data_5b6698 > 0) ? data_5b6698 : 1024;
	max_h = (data_5b6694 > 0) ? data_5b6694 : 1024;
	if (max_w > 1024) max_w = 1024;
	if (max_h > 1024) max_h = 1024;

	tex_w = 16;
	tex_h = 16;
	while ((tex_w / font->font_width) * (tex_h / font->font_height) < num_chars)
	{
		if (tex_w > tex_h)
			tex_h *= 2;
		else
			tex_w *= 2;
		if (tex_w >= max_w && tex_h >= max_h)
			break;
	}

	if (tex_w > max_w) tex_w = max_w;
	if (tex_h > max_h) tex_h = max_h;

	cols = tex_w / font->font_width;
	rows = tex_h / font->font_height;
	if (cols < 1) cols = 1;
	if (rows < 1) rows = 1;
	per_page = cols * rows;
	num_pages = (num_chars / per_page) + 1;

	screens = (void **)safe_malloc_aligned_memory(font_pc_pool, num_pages * (int)sizeof(void *), 0);
	memset(screens, 0, (size_t)num_pages * sizeof(void *));
	font->screens = screens;
	font->number_of_screens = num_pages;

	for (i = 0; i < num_pages; i++)
	{
		screens[i] = func_417110(tex_w, tex_h, 3, 0);
		func_417f70(screens[i]);
		func_418300(0, 0, tex_w - 1, tex_h - 1, clear_col);
	}

	safe_fseek(fp, entries[found_idx].data_off, SEEK_SET);

	for (i = 0; i < num_chars; i++)
	{
		uint32_t unicode = 0, gw = 0, gh = 0;
		font_character *ch;
		int hash;
		int k;

		safe_fread(&unicode, 4, 1, fp);
		safe_fread(&gw, 4, 1, fp);
		safe_fread(&gh, 4, 1, fp);

		ch = (font_character *)safe_malloc_aligned_memory(font_pc_pool, (int)sizeof(font_character), 0);
		memset(ch, 0, sizeof(font_character));

		hash = (int)(unicode & 31u);
		ch->succ = font->character_hash_table[hash];
		font->character_hash_table[hash] = ch;
		ch->unicode_value = (int)unicode;

		safe_fread(&ch->abcA, 4, 1, fp);
		safe_fread(&ch->abcB, 4, 1, fp);
		safe_fread(&ch->abcC, 4, 1, fp);

		ch->kerning_pairs = NULL;
		for (k = 0; k < font->number_of_kerning_pairs; k++)
		{
			if ((uint32_t)font->kerning_pairs[k].first == unicode)
			{
				ch->kerning_pairs = &font->kerning_pairs[k];
				break;
			}
		}

		if (unicode != 0x20u && gw > 0 && gh > 0)
		{
			uint32_t gy, gx;
			func_417f70(screens[cur_page]);
			if (func_417dc0(data_58cf68, 0))
			{
				for (gy = 0; gy < gh; gy++)
				{
					for (gx = 0; gx < gw; gx++)
					{
						unsigned char val = 0;
						RGB_COLOUR px;
						safe_fread(&val, 1, 1, fp);
						if (style == 2)
						{
							if (val < 0x80u)
							{
								px.r = 0;
								px.g = 0;
								px.b = 0;
								px.a = (unsigned char)(val * 2u);
							}
							else
							{
								int shade = (int)(((float)val - 128.0f) * (1.0f / 128.0f) * 255.0f);
								if (shade < 0) shade = 0;
								if (shade > 255) shade = 255;
								px.r = (unsigned char)shade;
								px.g = (unsigned char)shade;
								px.b = (unsigned char)shade;
								px.a = 255;
							}
						}
						else
						{
							px.r = 255;
							px.g = 255;
							px.b = 255;
							px.a = val;
						}
						if (cur_x + (int)gx < tex_w && cur_y + (int)gy < tex_h)
							func_41a850(cur_x + (int)gx, cur_y + (int)gy, px);
					}
				}
				func_417f10(data_58cf68, 0);
			}
			else
			{
				safe_fseek(fp, (long)(gw * gh), SEEK_CUR);
			}
		}

		ch->width = (unsigned char)gw;
		ch->height = (unsigned char)gh;
		ch->screen_index = (unsigned char)cur_page;
		ch->valid = 1;

		{
			float inv_w = 1.0f / (float)tex_w;
			float inv_h = 1.0f / (float)tex_h;
			ch->u1 = (float)cur_x * inv_w;
			ch->v1 = (float)cur_y * inv_h;
			ch->u2 = (float)(cur_x + (int)gw) * inv_w;
			ch->v2 = (float)(cur_y + (int)gh) * inv_h;
		}

		cur_x += font->font_width;
		if (cur_x + font->font_width > tex_w)
		{
			cur_x = 0;
			cur_y += font->font_height;
			if (cur_y + font->font_height > tex_h)
			{
				cur_y = 0;
				cur_page++;
				if (cur_page >= num_pages)
					cur_page = num_pages - 1;
			}
		}
	}

	func_417f70(prev_screen);
	free_file_memory(font_pc_pool, entries);
	safe_fclose(fp);
	fr3_switch_log("[FONT] Loaded font[%d] '%s' h=%d chars=%d atlas=%dx%dx%d",
		font_index, name, height, num_chars, tex_w, tex_h, num_pages);
}

static void draw_font_quad_offset(const VERTEX base_verts[4], float ox, float oy, RGB_COLOUR colour, RGB_COLOUR specular)
{
	VERTEX v[4];
	VERTEX *poly = v;
	unsigned int out0, out1, out2, out3;
	unsigned int out_or, out_and;
	unsigned int diff_u32, spec_u32;
	int i;

	memcpy(v, base_verts, sizeof(v));
	for (i = 0; i < 4; i++)
	{
		v[i].i += ox;
		v[i].j += oy;
		v[i].next_vertex = (i < 3) ? &v[i + 1] : NULL;
	}

	out0 = (unsigned int)generate_2d_outcode(v[0].i, v[0].j);
	out1 = (unsigned int)generate_2d_outcode(v[1].i, v[1].j);
	out2 = (unsigned int)generate_2d_outcode(v[2].i, v[2].j);
	out3 = (unsigned int)generate_2d_outcode(v[3].i, v[3].j);

	v[0].outcode = (unsigned char)out0;
	v[1].outcode = (unsigned char)out1;
	v[2].outcode = (unsigned char)out2;
	v[3].outcode = (unsigned char)out3;

	out_and = out0 & out1 & out2 & out3;
	out_or = out0 | out1 | out2 | out3;
	if (out_and)
		return;

	if (out_or)
	{
		clip_3d_coord = 0;
		poly = clip_3d_polygon(v, (int)(out_or & 0xffu));
	}
	if (!poly)
		return;

	memcpy(&diff_u32, &colour, 4);
	memcpy(&spec_u32, &specular, 4);
	draw_textured_flat_polygon(poly, diff_u32, spec_u32);
}

float draw_text_function(wchar *text, float x, float y, int render_mode, int rotate, float rotation_origin_x,
	float rotation_origin_y, float angle, int scale, float scale_origin_x, float scale_origin_y, float scale_value)
{
	font_type *font;
	void **screens;
	float base_x, base_y;
	float cursor = 0.0f;
	float xform[16];
	RGB_COLOUR main_col, shadow_col, spec_col, emboss_hi, emboss_lo;
	int len, idx;
	wchar *p;

	if (!data_58c968 || !text)
		return 0.0f;

	if (!get_font_system_initialised())
	{
		set_error_location(__FILE__, __LINE__, 0);
		error_printf("Font System Not Initialised");
		return 0.0f;
	}

	font = get_current_font();
	if (!font || !font->screens)
		return 0.0f;
	screens = (void **)font->screens;

	if (scale)
	{
		base_x = x;
		base_y = y;
	}
	else
	{
		int ix, iy;
		float_to_int(x, &ix);
		float_to_int(y, &iy);
		base_x = (float)ix;
		base_y = (float)iy;
	}

	main_col = current_font_colour;
	shadow_col.r = 0;
	shadow_col.g = 0;
	shadow_col.b = 0;
	shadow_col.a = main_col.a;

	spec_col.r = 0;
	spec_col.g = 0;
	spec_col.b = 0;
	spec_col.a = 255;

	{
		unsigned char emb_a = (unsigned char)((float)main_col.a * 0.4f);
		emboss_hi.r = 255; emboss_hi.g = 255; emboss_hi.b = 255; emboss_hi.a = emb_a;
		emboss_lo.r = 0;   emboss_lo.g = 0;   emboss_lo.b = 0;   emboss_lo.a = emb_a;
	}

	set_4d_identity_matrix((VIEWPOINT *)xform);

	if (rotate)
	{
		float s, c;
		float t1[16], r[16], t2[16];
		get_sin_cos_pair(angle, &s, &c);
		set_4d_identity_matrix((VIEWPOINT *)t1);
		set_4d_identity_matrix((VIEWPOINT *)r);
		set_4d_identity_matrix((VIEWPOINT *)t2);
		t1[12] = -rotation_origin_x;
		t1[13] = -rotation_origin_y;
		r[0] = c;  r[1] = s;
		r[4] = -s; r[5] = c;
		t2[12] = rotation_origin_x;
		t2[13] = rotation_origin_y;
		multiply_4d_matrix_matrix((VIEWPOINT *)xform, (VIEWPOINT *)xform, (VIEWPOINT *)t1);
		multiply_4d_matrix_matrix((VIEWPOINT *)xform, (VIEWPOINT *)xform, (VIEWPOINT *)r);
		multiply_4d_matrix_matrix((VIEWPOINT *)xform, (VIEWPOINT *)xform, (VIEWPOINT *)t2);
	}

	if (scale)
	{
		float t1[16], sc[16], t2[16];
		set_4d_identity_matrix((VIEWPOINT *)t1);
		set_4d_identity_matrix((VIEWPOINT *)sc);
		set_4d_identity_matrix((VIEWPOINT *)t2);
		t1[12] = -scale_origin_x;
		t1[13] = -scale_origin_y;
		sc[0] = scale_value;
		sc[5] = scale_value;
		t2[12] = scale_origin_x;
		t2[13] = scale_origin_y;
		multiply_4d_matrix_matrix((VIEWPOINT *)xform, (VIEWPOINT *)xform, (VIEWPOINT *)t1);
		multiply_4d_matrix_matrix((VIEWPOINT *)xform, (VIEWPOINT *)xform, (VIEWPOINT *)sc);
		multiply_4d_matrix_matrix((VIEWPOINT *)xform, (VIEWPOINT *)xform, (VIEWPOINT *)t2);
	}

	func_4244c0();
	set_d3d_gouraud_texture_shading(screens[0]);
	set_d3d_alpha_fog_zbuffer(1, 0, 0, 0);
	set_d3d_render_state(0x13, 5); /* SRCALPHA */
	set_d3d_render_state(0x14, 6); /* INVSRCALPHA */
	set_d3d_render_state(0x17, 8); /* ZFUNC ALWAYS */
	set_d3d_render_state(0x0f, 0); /* ALPHATESTENABLE 0 */
	set_d3d_render_state(0x18, 1); /* ALPHAREF 1 */
	set_d3d_render_state(0x19, 7); /* ALPHAFUNC GREATEREQUAL */
	set_d3d_sampler_state(0, 1, 3); /* ADDRESSU CLAMP */
	set_d3d_sampler_state(0, 2, 3); /* ADDRESSV CLAMP */
	if (scale || rotate || data_5b34a4 != 640 || data_5b34a8 != 480)
	{
		set_d3d_sampler_state(0, 5, 2); /* LINEAR */
		set_d3d_sampler_state(0, 6, 2);
	}
	else
	{
		set_d3d_sampler_state(0, 5, 1); /* POINT */
		set_d3d_sampler_state(0, 6, 1);
	}
	set_d3d_sampler_state(0, 7, 0); /* MIPFILTER NONE */

	len = (int)wcslen(text);
	p = text;
	for (idx = 0; idx < len; idx++, p++)
	{
		wchar wc = *p;
		font_character *ch;
		float gx, gy, gw, gh, src_h;
		VERTEX v[4];
		VECTOR pt;

		if (wc == L'\n' || wc == L'\t')
			break;

		ch = get_font_character((int)wc);
		if (!ch || !ch->valid)
			break;

		gx = base_x + cursor + scale_x_to_screen((float)ch->abcA);
		gy = base_y;
		gw = scale_x_to_screen((float)ch->width);
		gh = func_418b40((float)ch->height);
		src_h = func_418b40((float)font->font_source_height);

		if (ch->width > 0 && ch->height > 0)
		{
			memset(v, 0, sizeof(v));

			pt.x = gx;      pt.y = gy;      pt.z = 0.0f; pt.w = 1.0f;
			multiply_4d_matrix_vector(&pt, (VIEWPOINT *)xform, &pt);
			v[0].i = pt.x; v[0].j = pt.y; v[0].z = 100.0f; v[0].q = 0.1f; v[0].u = ch->u1; v[0].v = ch->v1;

			pt.x = gx + gw; pt.y = gy;      pt.z = 0.0f; pt.w = 1.0f;
			multiply_4d_matrix_vector(&pt, (VIEWPOINT *)xform, &pt);
			v[1].i = pt.x; v[1].j = pt.y; v[1].z = 100.0f; v[1].q = 0.1f; v[1].u = ch->u2; v[1].v = ch->v1;

			pt.x = gx + gw; pt.y = gy + gh; pt.z = 0.0f; pt.w = 1.0f;
			multiply_4d_matrix_vector(&pt, (VIEWPOINT *)xform, &pt);
			v[2].i = pt.x; v[2].j = pt.y; v[2].z = 100.0f; v[2].q = 0.1f; v[2].u = ch->u2; v[2].v = ch->v2;

			pt.x = gx;      pt.y = gy + gh; pt.z = 0.0f; pt.w = 1.0f;
			multiply_4d_matrix_vector(&pt, (VIEWPOINT *)xform, &pt);
			v[3].i = pt.x; v[3].j = pt.y; v[3].z = 100.0f; v[3].q = 0.1f; v[3].u = ch->u1; v[3].v = ch->v2;

			func_4244c0();
			{
				void *glyph_scr = (ch->screen_index >= FR3_DYN_SCREEN_TAG)
					? fr3_texfont_get_dynamic_screen(font, (int)ch->screen_index - FR3_DYN_SCREEN_TAG)
					: screens[ch->screen_index];
				if (!glyph_scr) glyph_scr = screens[0];
				set_d3d_gouraud_texture_shading(glyph_scr);
			}

			if (render_mode == 1)
			{
				float d = src_h * 0.06f;
				draw_font_quad_offset(v, d, d, shadow_col, spec_col);
			}
			else if (render_mode == 2)
			{
				float dx = gh * 0.04f;
				float dy = gh * 0.05f;
				draw_font_quad_offset(v, dx, dy, emboss_hi, spec_col);
				draw_font_quad_offset(v, -dx, -dy, emboss_lo, spec_col);
			}
			draw_font_quad_offset(v, 0.0f, 0.0f, main_col, spec_col);
		}

		cursor += scale_x_to_screen((float)(ch->abcA + ch->abcB + ch->abcC + get_kerning_offset(p)));
	}

	return cursor;
}

float get_font_height(void)
{
	font_type *font = get_current_font();
	if (!font)
		return 16.0f;
	if (data_5b34a4 == 640 && data_5b34a8 == 480)
		return (float)font->font_height;
	return (float)font->font_height * ((float)data_5b34a8 * (1.0f / 480.0f));
}
