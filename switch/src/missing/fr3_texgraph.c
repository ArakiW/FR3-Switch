/* \modules5\graphics\pc\texgraph.c - Functional C11/LP64 decompilation from retail Oct06 fr3.exe (64_tex2d.asm).
 * Loads 2D UI/HUD graphics from zlib-compressed .pcg collections and standalone .dxg/.utg/.psd files,
 * uploads DXT1/DXT3/uncompressed tiles, and renders 2D textured quads. */

#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <rgb.h>
#include <memalloc.h>
#include <safemem.h>
#include <files.h>
#include <filemem.h>
#include <debug.h>
#include <screen.h>
#include <vertex.h>
#include <clip.h>
#include <matrix.h>
#include <vector.h>
#include <undxtc.h>
#include <textsys.h>
#include <math.h>
#include <ui_sys.h>
#include "../platform/fr3_switch_cfg.h"

extern void fr3_switch_log(const char *fmt, ...);

/* Load types */
#define TEXGRAPH_LOAD_SYNC       1
#define TEXGRAPH_LOAD_ASYNC      2
#define TEXGRAPH_LOAD_COLLECTION 3

/* Load states */
#define TEXGRAPH_STATE_UNLOADED  1
#define TEXGRAPH_STATE_LOADING   2
#define TEXGRAPH_STATE_LOADED    4

typedef struct
{
	float u_scale;
	float v_scale;
	void *texture;
} TEXGRAPH_TILE;

typedef struct TEXGRAPH_COLLECTION_ENTRY
{
	uint32_t offset;
	char name[12];
} TEXGRAPH_COLLECTION_ENTRY;

typedef struct TEXGRAPH_COLLECTION
{
	char *filename;
	int count;
	int load_type;
	int state;
	int usage_flags;
	MEMORY_POOL pool;
	void *async_buf;
	void *async_handle;
	unsigned char *data;
	TEXGRAPH_COLLECTION_ENTRY *entries;
	unsigned char *data_base;
	struct TEXGRAPH_COLLECTION *next;
	struct TEXGRAPH_COLLECTION *prev;
} TEXGRAPH_COLLECTION;

typedef struct TEXGRAPH_WIDE_WINGS
{
	int analyzed;
	int mode; /* 0=none, 1=flush-left (right wing 320px), 2=flush-right (left wing 320px), 3=centered (L+R wings 160px) */
	int wing_w;
	void *wing_l;
	void *wing_r;
	float u_scale_l;
	float u_scale_r;
	float v_scale;
} TEXGRAPH_WIDE_WINGS;

typedef struct TEXGRAPH
{
	MEMORY_POOL pool;
	int num_tiles;
	int tiles_x;
	int tiles_y;
	int tile_w;
	int tile_h;
	int img_w;
	int img_h;
	int has_alpha;
	int is_preprocessed;
	int paletted;
	char *filename;
	int usage_flags;
	int load_type;
	int state;
	int is_compressed_file;
	int is_dxt;
	void *async_buf;
	void *async_handle;
	TEXGRAPH_COLLECTION *collection;
	struct TEXGRAPH *prev;
	struct TEXGRAPH *next;
	void *palette;
	TEXGRAPH_TILE *tiles;
	TEXGRAPH_WIDE_WINGS wings;
} TEXGRAPH;

extern int data_5b3740;
extern int data_5b377c;
extern int data_5b6694;
extern int data_5b6698;
extern void *data_58cf68;
extern RGB_COLOUR psd_palette[256];

/* Pixel format shift/mask globals populated by screens.c func_417d00() */
int data_63743c;
int data_637440;
int data_63744c;
unsigned int data_637454;
int data_63745c;
unsigned int data_637460;
unsigned int data_637464;
unsigned int data_637468;

extern void *func_417110(int width, int height, int format_index, int levels);
extern int func_417c90(void *screen);
extern int func_417d80(void *screen);
extern int func_417dc0(void *screen, int level);
extern int func_417f10(void *screen, int level);
extern int func_417f70(void *screen);
extern int func_417fa0(void *screen);
extern unsigned char *func_417fb0(void *screen);
extern void func_41a850(int x, int y, RGB_COLOUR colour);
extern int func_418ad0(void);
extern float scale_x_to_screen(float x);
extern float func_418b40(float y);
extern void *create_dxt3_texture_map(int width, int height, int type, int levels);
extern void *create_dxt_texture_map(int width, int height, int type, int levels);
extern void *create_texture_map(int width, int height, int type, int levels, int alloc_img, RGB_COLOUR *palette);
extern void *create_paletted_texture_map(int width, int height, int type, int levels);
extern void install_alpha_image(unsigned char *image, int width, int height, void *texture);
extern void install_rgbx_image(unsigned char *image, int width, int height, void *texture);
extern unsigned char *load_psd_file_from_memory(MEMORY_POOL pool, unsigned char *psd_file, const char *filename,
	int *width_return, int *height_return, int *number_of_channels_return);
extern void set_d3d_render_state(int state, unsigned long value);
extern void set_d3d_alpha_fog_zbuffer(int alpha, int fog, int zbuffer, int zbuffer_write);
extern void set_d3d_texture_stage_state(int stage, int state, unsigned long value);
extern void set_texture_clamp_mode(int stage, int wrap);
extern void set_d3d_texture_mipmap_filter(int on);
extern void set_d3d_texture_magnification_filter(int bilinear);
extern void set_d3d_texture_minification_filter(int bilinear);
extern void set_d3d_flat_texture_shading(void *texture);
extern void draw_textured_flat_polygon(VERTEX *polygon, unsigned long colour, unsigned long specular);
extern int generate_2d_outcode(float x, float y);
extern void get_sin_cos_pair(float angle, float *sin_out, float *cos_out);
extern int get_movie_streaming_in_progress(void);
extern void *safe_mopen_function(MEMORY_POOL pool, const char *filename, int *size, int align, int flags);
extern int free_file_memory(MEMORY_POOL pool, void *data);
extern void *safe_readonly_mopen(const char *filename);
extern void safe_readonly_mclose(void *data);
extern void *add_asynchronous_file_load(MEMORY_POOL pool, const char *filename, int offset, void *buffer);
extern int is_asynchronous_file_load_finished(void *handle);
extern void cancel_asynchronous_file_load(void *handle);
extern void *uncompress_preloaded_filedata(MEMORY_POOL pool, void *compressed_data, int compressed_size, int align, int *uncompressed_size);
extern void safe_strcpy(char *dest, int max_len, const char *src);
extern int safe_sprintf(char *dest, int max_len, const char *fmt, ...);

static void (*texgraph_destroy_notify)(void *graphic) = NULL;
static void (*texgraph_cb_1)(float time) = NULL;
static void (*texgraph_cb_2)(void) = NULL;
static int texgraph_loading_enabled = 0;
static int texgraph_usage_flags = 0;
static TEXGRAPH *texgraph_list = NULL;
static TEXGRAPH_COLLECTION *collection_list = NULL;

static void texgraph_unload_graphic(TEXGRAPH *g);
static void texgraph_load_graphic(TEXGRAPH *g);
static void texgraph_load_collection(TEXGRAPH_COLLECTION *c);
static void texgraph_unload_collection(TEXGRAPH_COLLECTION *c);
static void texgraph_load_from_collection(TEXGRAPH *g);

static uint32_t rd_u32(const unsigned char **p)
{
	uint32_t v;
	memcpy(&v, *p, 4);
	*p += 4;
	return v;
}

static const unsigned char *align128_rel(const unsigned char *base, const unsigned char *p)
{
	uintptr_t rel = (uintptr_t)(p - base);
	rel = (rel + 127u) & ~(uintptr_t)127u;
	return base + rel;
}

/* SCREEN.has_alpha bit is bit 7 of byte offset 0x0a */
static void set_screen_has_alpha(void *screen, int has_alpha)
{
	if (!screen) return;
	unsigned char *b = (unsigned char *)screen + 0x0a;
	*b = (unsigned char)((*b & 0x7fu) | ((has_alpha & 1) << 7));
}

void func_420bc0(void (*callback)(void *texture_graphic))
{
	texgraph_destroy_notify = callback;
}

void func_420c00(void (*function)(float time))
{
	texgraph_cb_1 = function;
}

void func_420c10(void (*function)(void))
{
	texgraph_cb_2 = function;
}

/* =========================================================================
 * GT4R-Inspired Seamless 16:9 WideWings Synthesizer (640x480 -> 1280x720)
 * ========================================================================= */

static void dxt_decode_rgb(const unsigned char *dxt_data, int tile_w, int img_w, int img_h,
                           int is_dxt3, unsigned char *rgb_out)
{
	int bw = tile_w / 4;
	int blocks_x = (img_w + 3) / 4;
	int blocks_y = (img_h + 3) / 4;
	size_t stride = is_dxt3 ? 16u : 8u;
	size_t col_off = is_dxt3 ? 8u : 0u;
	int by, bx;

	for (by = 0; by < blocks_y; by++)
	{
		for (bx = 0; bx < blocks_x; bx++)
		{
			const unsigned char *blk = dxt_data + ((size_t)(by * bw + bx) * stride) + col_off;
			uint16_t c0 = (uint16_t)(blk[0] | ((uint16_t)blk[1] << 8));
			uint16_t c1 = (uint16_t)(blk[2] | ((uint16_t)blk[3] << 8));
			uint32_t idx = (uint32_t)blk[4] | ((uint32_t)blk[5] << 8) |
			               ((uint32_t)blk[6] << 16) | ((uint32_t)blk[7] << 24);
			unsigned char lut[4][3];
			int py, px;

			lut[0][0] = (unsigned char)(((c0 >> 11) & 31) * 255 / 31);
			lut[0][1] = (unsigned char)(((c0 >> 5)  & 63) * 255 / 63);
			lut[0][2] = (unsigned char)(( c0        & 31) * 255 / 31);
			lut[1][0] = (unsigned char)(((c1 >> 11) & 31) * 255 / 31);
			lut[1][1] = (unsigned char)(((c1 >> 5)  & 63) * 255 / 63);
			lut[1][2] = (unsigned char)(( c1        & 31) * 255 / 31);
			if (is_dxt3 || c0 > c1)
			{
				lut[2][0] = (unsigned char)((2 * lut[0][0] + lut[1][0] + 1) / 3);
				lut[2][1] = (unsigned char)((2 * lut[0][1] + lut[1][1] + 1) / 3);
				lut[2][2] = (unsigned char)((2 * lut[0][2] + lut[1][2] + 1) / 3);
				lut[3][0] = (unsigned char)((lut[0][0] + 2 * lut[1][0] + 1) / 3);
				lut[3][1] = (unsigned char)((lut[0][1] + 2 * lut[1][1] + 1) / 3);
				lut[3][2] = (unsigned char)((lut[0][2] + 2 * lut[1][2] + 1) / 3);
			}
			else
			{
				lut[2][0] = (unsigned char)((lut[0][0] + lut[1][0]) / 2);
				lut[2][1] = (unsigned char)((lut[0][1] + lut[1][1]) / 2);
				lut[2][2] = (unsigned char)((lut[0][2] + lut[1][2]) / 2);
				lut[3][0] = 0; lut[3][1] = 0; lut[3][2] = 0;
			}
			for (py = 0; py < 4; py++)
			{
				int y = by * 4 + py;
				if (y >= img_h) break;
				for (px = 0; px < 4; px++)
				{
					int x = bx * 4 + px;
					unsigned int ci = (idx >> ((py * 4 + px) * 2)) & 3u;
					if (x < img_w)
					{
						unsigned char *dst = rgb_out + ((size_t)(y * img_w + x) * 3u);
						dst[0] = lut[ci][0];
						dst[1] = lut[ci][1];
						dst[2] = lut[ci][2];
					}
				}
			}
		}
	}
}

static int dxt3_edges_are_opaque(const unsigned char *dxt_data, int tile_w, int img_w, int img_h)
{
	int bw = tile_w / 4;
	int bx_r = (img_w / 4) - 1;
	int blocks_y = img_h / 4;
	int by;
	int opaque_nibbles = 0, total_nibbles = 0;

	for (by = 4; by < blocks_y - 4; by += 8)
	{
		const unsigned char *bl = dxt_data + ((size_t)(by * bw + 0) * 16u);
		const unsigned char *br = dxt_data + ((size_t)(by * bw + bx_r) * 16u);
		int k;
		for (k = 0; k < 8; k++)
		{
			if ((bl[k] & 0x0Fu) >= 0x0Du) opaque_nibbles++;
			if ((bl[k] >> 4) >= 0x0Du) opaque_nibbles++;
			if ((br[k] & 0x0Fu) >= 0x0Du) opaque_nibbles++;
			if ((br[k] >> 4) >= 0x0Du) opaque_nibbles++;
			total_nibbles += 4;
		}
	}
	return (total_nibbles > 0) && (opaque_nibbles * 10 >= total_nibbles * 9);
}

static float measure_edge_detail(const unsigned char *rgb, int w, int h, int x0, int x1)
{
	int y, x;
	double sum = 0.0;
	int cnt = 0;
	int y_lo = h / 6;
	int y_hi = h - h / 10;
	if (x0 < 0) x0 = 0;
	if (x1 > w - 1) x1 = w - 1;
	for (y = y_lo; y < y_hi - 1; y++)
	{
		for (x = x0; x < x1; x++)
		{
			const unsigned char *p  = rgb + ((size_t)(y * w + x) * 3u);
			const unsigned char *px = rgb + ((size_t)(y * w + x + 1) * 3u);
			const unsigned char *py = rgb + ((size_t)((y + 1) * w + x) * 3u);
			int dr = abs((int)p[0] - (int)px[0]) + abs((int)p[0] - (int)py[0]);
			int dg = abs((int)p[1] - (int)px[1]) + abs((int)p[1] - (int)py[1]);
			int db = abs((int)p[2] - (int)px[2]) + abs((int)p[2] - (int)py[2]);
			sum += (double)(dr + dg + db) * (1.0 / 6.0);
			cnt++;
		}
	}
	return cnt > 0 ? (float)(sum / (double)cnt) : 0.0f;
}

static void box_blur_rgb(unsigned char *buf, unsigned char *tmp, int w, int h, int rad)
{
	int y, x, c;
	int diam = rad * 2 + 1;
	/* Horizontal pass */
	for (y = 0; y < h; y++)
	{
		int acc[3] = {0, 0, 0};
		for (x = -rad; x <= rad; x++)
		{
			int sx = (x < 0) ? 0 : (x >= w ? w - 1 : x);
			const unsigned char *p = buf + ((size_t)(y * w + sx) * 3u);
			acc[0] += p[0]; acc[1] += p[1]; acc[2] += p[2];
		}
		for (x = 0; x < w; x++)
		{
			unsigned char *dst = tmp + ((size_t)(y * w + x) * 3u);
			int xl = x - rad;
			int xr = x + rad + 1;
			if (xl < 0) xl = 0;
			if (xr >= w) xr = w - 1;
			for (c = 0; c < 3; c++)
			{
				dst[c] = (unsigned char)(acc[c] / diam);
				acc[c] += (int)buf[(size_t)(y * w + xr) * 3u + (size_t)c]
				        - (int)buf[(size_t)(y * w + xl) * 3u + (size_t)c];
			}
		}
	}
	/* Vertical pass */
	for (x = 0; x < w; x++)
	{
		int acc[3] = {0, 0, 0};
		for (y = -rad; y <= rad; y++)
		{
			int sy = (y < 0) ? 0 : (y >= h ? h - 1 : y);
			const unsigned char *p = tmp + ((size_t)(sy * w + x) * 3u);
			acc[0] += p[0]; acc[1] += p[1]; acc[2] += p[2];
		}
		for (y = 0; y < h; y++)
		{
			unsigned char *dst = buf + ((size_t)(y * w + x) * 3u);
			int yl = y - rad;
			int yr = y + rad + 1;
			if (yl < 0) yl = 0;
			if (yr >= h) yr = h - 1;
			for (c = 0; c < 3; c++)
			{
				dst[c] = (unsigned char)(acc[c] / diam);
				acc[c] += (int)tmp[(size_t)(yr * w + x) * 3u + (size_t)c]
				        - (int)tmp[(size_t)(yl * w + x) * 3u + (size_t)c];
			}
		}
	}
}

static void *upload_wing_rgb(MEMORY_POOL pool, const unsigned char *wing_rgb, int wing_w, int wing_h, int *out_tex_w, int *out_tex_h)
{
	int tw = 256;
	int th = 512;
	void *tex;
	unsigned char *rgba;

	while (tw < wing_w) tw *= 2;
	while (th < wing_h) th *= 2;
	*out_tex_w = tw;
	*out_tex_h = th;

	tex = create_texture_map(tw, th, 1, 1, 0, NULL);
	if (!tex) return NULL;
	set_screen_has_alpha(tex, 0);

	rgba = (unsigned char *)safe_malloc_aligned_memory(pool, tw * th * 4, 0);
	if (!rgba) return tex;
	memset(rgba, 0, (size_t)tw * (size_t)th * 4u);

	{
		int y, x;
		for (y = 0; y < wing_h; y++)
		{
			unsigned char *dst_row = rgba + (size_t)y * (size_t)tw * 4u;
			for (x = 0; x < wing_w; x++)
			{
				const unsigned char *s = wing_rgb + ((size_t)(y * wing_w + x) * 3u);
				/* textuser.c install_rgbx_image reads R, G, B, X bytes */
				dst_row[x * 4 + 0] = s[0];
				dst_row[x * 4 + 1] = s[1];
				dst_row[x * 4 + 2] = s[2];
				dst_row[x * 4 + 3] = 255;
			}
			/* Duplicate last column into +1 guard column to eliminate bilinear edge bleed */
			if (wing_w < tw)
			{
				const unsigned char *s = wing_rgb + ((size_t)(y * wing_w + (wing_w - 1)) * 3u);
				dst_row[wing_w * 4 + 0] = s[0];
				dst_row[wing_w * 4 + 1] = s[1];
				dst_row[wing_w * 4 + 2] = s[2];
				dst_row[wing_w * 4 + 3] = 255;
			}
		}
		if (wing_h < th)
		{
			memcpy(rgba + (size_t)wing_h * (size_t)tw * 4u,
			       rgba + (size_t)(wing_h - 1) * (size_t)tw * 4u,
			       (size_t)tw * 4u);
		}
	}

	if (func_417dc0(tex, 0))
	{
		install_rgbx_image(rgba, tw, th, tex);
		func_417f10(tex, 0);
	}
	safe_free(pool, rgba);
	return tex;
}

static void build_wing_buffer(const unsigned char *src_rgb, int img_w, int img_h,
                              int is_right, int wing_w, int is_smooth,
                              unsigned char *out_rgb, unsigned char *tmp_rgb)
{
	int y, x, c;
	if (is_smooth)
	{
		/* Studio gradient extension: average outer 6 columns per scanline & extend seamlessly
		 * with a subtle outer vignette (1.0 -> 0.94) so it matches studio lighting cleanly. */
		for (y = 0; y < img_h; y++)
		{
			int avg[3] = {0, 0, 0};
			int edge_px[3];
			int k;
			int sx0 = is_right ? (img_w - 6) : 0;
			int se  = is_right ? (img_w - 1) : 0;
			for (k = 0; k < 6; k++)
			{
				const unsigned char *p = src_rgb + ((size_t)(y * img_w + sx0 + k) * 3u);
				avg[0] += p[0]; avg[1] += p[1]; avg[2] += p[2];
			}
			avg[0] /= 6; avg[1] /= 6; avg[2] /= 6;
			edge_px[0] = src_rgb[(size_t)(y * img_w + se) * 3u + 0];
			edge_px[1] = src_rgb[(size_t)(y * img_w + se) * 3u + 1];
			edge_px[2] = src_rgb[(size_t)(y * img_w + se) * 3u + 2];

			for (x = 0; x < wing_w; x++)
			{
				/* dist = 0 at seam touching 4:3 image, 1 at outer screen edge */
				float dist = is_right ? ((float)x / (float)(wing_w - 1))
				                      : ((float)(wing_w - 1 - x) / (float)(wing_w - 1));
				float t_avg = (dist < 0.08f) ? (dist / 0.08f) : 1.0f;
				float vig = 1.0f - 0.06f * dist * dist;
				unsigned char *d = out_rgb + ((size_t)(y * wing_w + x) * 3u);
				for (c = 0; c < 3; c++)
				{
					float v = ((float)edge_px[c] * (1.0f - t_avg) + (float)avg[c] * t_avg) * vig;
					if (v < 0.0f) v = 0.0f;
					if (v > 255.0f) v = 255.0f;
					d[c] = (unsigned char)v;
				}
			}
		}
		/* 1 light vertical+horizontal smoothing pass eliminates any DXT1 block banding! */
		box_blur_rgb(out_rgb, tmp_rgb, wing_w, img_h, 2);
		/* Pin the exact seam column to match the 4:3 edge pixel-for-pixel */
		for (y = 0; y < img_h; y++)
		{
			int se = is_right ? (img_w - 1) : 0;
			int dx = is_right ? 0 : (wing_w - 1);
			memcpy(out_rgb + ((size_t)(y * wing_w + dx) * 3u),
			       src_rgb + ((size_t)(y * img_w + se) * 3u), 3);
		}
	}
	else
	{
		/* GT4R make_blurred_wing: mirrored outer strip + 3-pass Gaussian approx + gentle ambient vignette */
		for (y = 0; y < img_h; y++)
		{
			for (x = 0; x < wing_w; x++)
			{
				int dist = is_right ? x : (wing_w - 1 - x);
				int sx = is_right ? (img_w - 1 - (dist % img_w)) : (dist % img_w);
				memcpy(out_rgb + ((size_t)(y * wing_w + x) * 3u),
				       src_rgb + ((size_t)(y * img_w + sx) * 3u), 3);
			}
		}
		box_blur_rgb(out_rgb, tmp_rgb, wing_w, img_h, 8);
		box_blur_rgb(out_rgb, tmp_rgb, wing_w, img_h, 8);
		box_blur_rgb(out_rgb, tmp_rgb, wing_w, img_h, 6);
		for (y = 0; y < img_h; y++)
		{
			int se = is_right ? (img_w - 1) : 0;
			const unsigned char *seam = src_rgb + ((size_t)(y * img_w + se) * 3u);
			for (x = 0; x < wing_w; x++)
			{
				float dist = is_right ? ((float)x / (float)(wing_w - 1))
				                      : ((float)(wing_w - 1 - x) / (float)(wing_w - 1));
				float vig = 0.86f - 0.22f * dist;
				float blend_seam = (dist < 0.08f) ? (1.0f - dist / 0.08f) : 0.0f;
				unsigned char *d = out_rgb + ((size_t)(y * wing_w + x) * 3u);
				for (c = 0; c < 3; c++)
				{
					float v = (float)d[c] * vig * (1.0f - blend_seam) + (float)seam[c] * blend_seam;
					if (v < 0.0f) v = 0.0f;
					if (v > 255.0f) v = 255.0f;
					d[c] = (unsigned char)v;
				}
			}
		}
	}
}

static void texgraph_build_wide_wings_from_dxt(TEXGRAPH *g, const unsigned char *dxt_data, int is_dxt3)
{
	unsigned char *rgb = NULL;
	unsigned char *wing_buf = NULL;
	unsigned char *tmp_buf = NULL;
	float dL, dR;
	int tw = 0, th = 0;

	if (!g || g->img_w != 640 || g->img_h != 480 || g->wings.analyzed)
		return;
	if (is_dxt3 && g->has_alpha && !dxt3_edges_are_opaque(dxt_data, g->tile_w, 640, 480))
		return;
	g->wings.analyzed = 1;

	rgb = (unsigned char *)safe_malloc_aligned_memory(g->pool, 640 * 480 * 3, 0);
	if (!rgb) return;
	dxt_decode_rgb(dxt_data, g->tile_w, 640, 480, is_dxt3, rgb);

	dL = measure_edge_detail(rgb, 640, 480, 0, 14);
	dR = measure_edge_detail(rgb, 640, 480, 625, 639);

	if (dL > dR * 1.8f && dL > 1.4f && dR < 2.8f)
	{
		/* Hero car cut off at left edge -> flush-left [0..960], extend 320px smooth right wing */
		g->wings.mode = 1;
		g->wings.wing_w = 320;
	}
	else if (dR > dL * 1.8f && dR > 1.4f && dL < 2.8f)
	{
		/* Hero car cut off at right edge -> flush-right [320..1280], extend 320px smooth left wing */
		g->wings.mode = 2;
		g->wings.wing_w = 320;
	}
	else
	{
		/* Symmetric studio or detailed photo -> center [160..1120], 160px wings on both sides */
		g->wings.mode = 3;
		g->wings.wing_w = 160;
	}

	wing_buf = (unsigned char *)safe_malloc_aligned_memory(g->pool, g->wings.wing_w * 480 * 3, 0);
	tmp_buf  = (unsigned char *)safe_malloc_aligned_memory(g->pool, g->wings.wing_w * 480 * 3, 0);
	if (wing_buf && tmp_buf)
	{
		if (g->wings.mode == 1)
		{
			build_wing_buffer(rgb, 640, 480, 1, 320, 1, wing_buf, tmp_buf);
			g->wings.wing_r = upload_wing_rgb(g->pool, wing_buf, 320, 480, &tw, &th);
			g->wings.u_scale_r = 320.0f / (float)tw;
			g->wings.v_scale   = 480.0f / (float)th;
		}
		else if (g->wings.mode == 2)
		{
			build_wing_buffer(rgb, 640, 480, 0, 320, 1, wing_buf, tmp_buf);
			g->wings.wing_l = upload_wing_rgb(g->pool, wing_buf, 320, 480, &tw, &th);
			g->wings.u_scale_l = 320.0f / (float)tw;
			g->wings.v_scale   = 480.0f / (float)th;
		}
		else
		{
			int smooth_l = (dL < 2.5f) ? 1 : 0;
			int smooth_r = (dR < 2.5f) ? 1 : 0;
			build_wing_buffer(rgb, 640, 480, 0, 160, smooth_l, wing_buf, tmp_buf);
			g->wings.wing_l = upload_wing_rgb(g->pool, wing_buf, 160, 480, &tw, &th);
			g->wings.u_scale_l = 160.0f / (float)tw;
			g->wings.v_scale   = 480.0f / (float)th;

			build_wing_buffer(rgb, 640, 480, 1, 160, smooth_r, wing_buf, tmp_buf);
			g->wings.wing_r = upload_wing_rgb(g->pool, wing_buf, 160, 480, &tw, &th);
			g->wings.u_scale_r = 160.0f / (float)tw;
		}
	}

	if (tmp_buf) safe_free(g->pool, tmp_buf);
	if (wing_buf) safe_free(g->pool, wing_buf);
	safe_free(g->pool, rgb);
}

static void draw_simple_tex_quad(void *texture, float x1, float y1, float x2, float y2,
                                 float u1, float v1, float u2, float v2,
                                 unsigned int diff_u32, unsigned int spec_u32)
{
	VERTEX v[4];
	VERTEX *poly = v;
	unsigned int o0, o1, o2, o3, o_or, o_and;
	int k;

	if (!texture || x2 <= x1 || y2 <= y1) return;
	set_d3d_flat_texture_shading(texture);
	memset(v, 0, sizeof(v));
	v[0].i = x1; v[0].j = y1; v[0].u = u1; v[0].v = v1;
	v[1].i = x2; v[1].j = y1; v[1].u = u2; v[1].v = v1;
	v[2].i = x2; v[2].j = y2; v[2].u = u2; v[2].v = v2;
	v[3].i = x1; v[3].j = y2; v[3].u = u1; v[3].v = v2;
	for (k = 0; k < 4; k++)
	{
		v[k].z = 10.0f;
		v[k].q = 0.1f;
		v[k].next_vertex = (k < 3) ? &v[k + 1] : NULL;
	}
	o0 = (unsigned int)generate_2d_outcode(v[0].i, v[0].j);
	o1 = (unsigned int)generate_2d_outcode(v[1].i, v[1].j);
	o2 = (unsigned int)generate_2d_outcode(v[2].i, v[2].j);
	o3 = (unsigned int)generate_2d_outcode(v[3].i, v[3].j);
	v[0].outcode = (unsigned char)o0;
	v[1].outcode = (unsigned char)o1;
	v[2].outcode = (unsigned char)o2;
	v[3].outcode = (unsigned char)o3;
	o_and = o0 & o1 & o2 & o3;
	o_or = o0 | o1 | o2 | o3;
	if (!o_and)
	{
		if (o_or)
		{
			clip_3d_coord = 0;
			poly = clip_3d_polygon(v, (int)(o_or & 0xffu));
		}
		if (poly)
			draw_textured_flat_polygon(poly, diff_u32, spec_u32);
	}
}

static void draw_texture_graphic_internal(
	float x1, float y1, float x2, float y2,
	int rotated, float rot_x, float rot_y, float angle, float aspect_scale,
	int alpha_func, int alpha_ref, TEXGRAPH *g, RGB_COLOUR colour)
{
	float xform[16];
	float cur_y;
	float tile_step_x, tile_step_y;
	int tile_idx = 0;
	int ty, tx;
	unsigned int diff_u32, spec_u32;
	int wide_menu = (!rotated && fr3_cfg_is_wide_menu());
	int is_fullscreen_bg = 0;
	int extend_bar_left = 0;
	int extend_bar_right = 0;
	float orig_x1 = x1, orig_x2 = x2, orig_y1 = y1, orig_y2 = y2;
	float sv_vp_x1 = ui_viewport.x1, sv_vp_y1 = ui_viewport.y1;
	float sv_vp_x2 = ui_viewport.x2, sv_vp_y2 = ui_viewport.y2;
	int widened_vp = 0;

	if (!g || g->state != TEXGRAPH_STATE_LOADED || !g->tiles || g->img_w <= 0 || g->img_h <= 0)
		return;

	if (wide_menu)
	{
		float ui_x0 = fr3_cfg_ui_x0();
		float ui_x1 = ui_x0 + fr3_cfg_ui_w();
		float bw = x2 - x1;
		float bh = y2 - y1;
		if (g->img_w == 640 && g->img_h == 480 && x1 <= ui_x0 + 4.0f && x2 >= ui_x1 - 4.0f && y1 <= 4.0f && y2 >= 716.0f)
		{
			is_fullscreen_bg = 1;
			if (g->wings.mode == 1) { x1 = 0.0f; x2 = 960.0f; }
			else if (g->wings.mode == 2) { x1 = 320.0f; x2 = 1280.0f; }
		}
		else if (x1 <= ui_x0 + 4.0f && x2 >= ui_x1 - 4.0f && g->img_w != 640 &&
		         ((y1 <= 4.0f && y2 >= 716.0f) || (!g->has_alpha && bh >= 200.0f)))
		{
			/* Non-640x480 studio gradient/backdrop (Profile Select, Competition, Car Select):
			 * expand cleanly across full 0..1280 width with zero distortion! */
			x1 = 0.0f;
			x2 = 1280.0f;
			set_ui_viewport(0.0f, sv_vp_y1, 1280.0f, sv_vp_y2);
			widened_vp = 1;
		}
		else if (!g->has_alpha && bh <= 220.0f && bw >= 180.0f)
		{
			/* Opaque edge-touching horizontal UI strips (skip shaped alpha endcaps like MENUBAR):
			 * keep the graphic 1:1 unstretched & seamlessly extend its outer 2px slice to 0 / 1280! */
			if (x1 <= ui_x0 + 8.0f && x1 > 4.0f) extend_bar_left = 1;
			if (x2 >= ui_x1 - 8.0f && x2 < 1276.0f) extend_bar_right = 1;
		}
		if (is_fullscreen_bg || extend_bar_left || extend_bar_right)
		{
			set_ui_viewport(0.0f, sv_vp_y1, 1280.0f, sv_vp_y2);
			widened_vp = 1;
		}
	}

	set_d3d_render_state(0x16, 1); /* CULLMODE NONE */

	set_4d_identity_matrix((VIEWPOINT *)xform);
	if (rotated)
	{
		float s, c;
		float sw = (float)get_screen_width(main_screen);
		float sh = (float)get_screen_height(main_screen);
		float asp = (sh * aspect_scale) / sw;
		float inv_asp = (asp != 0.0f) ? (1.0f / asp) : 1.0f;
		float t1[16], s1[16], r[16], s2[16], t2[16];

		get_sin_cos_pair(angle, &s, &c);
		set_4d_identity_matrix((VIEWPOINT *)t1);
		set_4d_identity_matrix((VIEWPOINT *)s1);
		set_4d_identity_matrix((VIEWPOINT *)r);
		set_4d_identity_matrix((VIEWPOINT *)s2);
		set_4d_identity_matrix((VIEWPOINT *)t2);
		t1[12] = -rot_x; t1[13] = -rot_y;
		s1[5] = inv_asp;
		r[0] = c; r[1] = s; r[4] = -s; r[5] = c;
		s2[5] = asp;
		t2[12] = rot_x; t2[13] = rot_y;

		multiply_4d_matrix_matrix((VIEWPOINT *)xform, (VIEWPOINT *)t1, (VIEWPOINT *)s1);
		multiply_4d_matrix_matrix((VIEWPOINT *)xform, (VIEWPOINT *)xform, (VIEWPOINT *)r);
		multiply_4d_matrix_matrix((VIEWPOINT *)xform, (VIEWPOINT *)xform, (VIEWPOINT *)s2);
		multiply_4d_matrix_matrix((VIEWPOINT *)xform, (VIEWPOINT *)xform, (VIEWPOINT *)t2);
	}

	x1 -= 0.5f;
	x2 -= 0.5f;
	y1 -= 0.5f;
	y2 -= 0.5f;
	tile_step_x = ((x2 - x1) / (float)g->img_w) * (float)g->tile_w;
	tile_step_y = ((y2 - y1) / (float)g->img_h) * (float)g->tile_h;

	if (alpha_func == 8 && (g->has_alpha || colour.a != 0xff))
		set_d3d_alpha_fog_zbuffer(1, 0, 0, 0);
	else
		set_d3d_alpha_fog_zbuffer(0, 0, 0, 0);

	set_d3d_texture_stage_state(0, 1, 4); /* COLOROP MODULATE */
	set_d3d_texture_stage_state(0, 2, 2); /* TEXTURE */
	set_d3d_texture_stage_state(0, 3, 0); /* DIFFUSE */
	set_d3d_texture_stage_state(0, 4, 4); /* ALPHAOP MODULATE */
	set_d3d_texture_stage_state(0, 5, 2);
	set_d3d_texture_stage_state(0, 6, 0);
	set_d3d_texture_stage_state(1, 1, 1); /* DISABLE */
	set_d3d_texture_stage_state(1, 4, 1);

	if (alpha_func != 8)
	{
		set_d3d_render_state(0x0f, 1); /* ALPHATESTENABLE */
		set_d3d_render_state(0x18, (unsigned long)alpha_ref);
		set_d3d_render_state(0x19, (unsigned long)alpha_func);
		set_d3d_render_state(0x1b, 0); /* ALPHABLENDENABLE */
	}
	else
	{
		set_d3d_render_state(0x0f, 0);
	}

	set_texture_clamp_mode(0, 0);
	set_d3d_texture_mipmap_filter(0);
	(void)func_418ad0();
	set_d3d_texture_magnification_filter(1);
	set_d3d_texture_minification_filter(1);

	memcpy(&diff_u32, &colour, 4);
	spec_u32 = 0xff000000u;

	cur_y = y1;
	for (ty = 0; ty < g->tiles_y; ty++)
	{
		float cur_x = x1;
		for (tx = 0; tx < g->tiles_x; tx++, tile_idx++)
		{
			TEXGRAPH_TILE *tile = &g->tiles[tile_idx];
			float tw = tile_step_x * tile->u_scale;
			float th = tile_step_y * tile->v_scale;
			VECTOR p[4];
			VERTEX v[4];
			VERTEX *poly = v;
			unsigned int o0, o1, o2, o3, o_or, o_and;
			int k;

			set_d3d_flat_texture_shading(tile->texture);

			p[0].x = cur_x;      p[0].y = cur_y;      p[0].z = 0.0f; p[0].w = 1.0f;
			p[1].x = cur_x + tw; p[1].y = cur_y;      p[1].z = 0.0f; p[1].w = 1.0f;
			p[2].x = cur_x + tw; p[2].y = cur_y + th; p[2].z = 0.0f; p[2].w = 1.0f;
			p[3].x = cur_x;      p[3].y = cur_y + th; p[3].z = 0.0f; p[3].w = 1.0f;

			if (rotated)
			{
				for (k = 0; k < 4; k++)
					multiply_4d_matrix_vector(&p[k], (VIEWPOINT *)xform, &p[k]);
			}

			memset(v, 0, sizeof(v));
			v[0].i = p[0].x; v[0].j = p[0].y; v[0].u = 0.0f;          v[0].v = 0.0f;
			v[1].i = p[1].x; v[1].j = p[1].y; v[1].u = tile->u_scale; v[1].v = 0.0f;
			v[2].i = p[2].x; v[2].j = p[2].y; v[2].u = tile->u_scale; v[2].v = tile->v_scale;
			v[3].i = p[3].x; v[3].j = p[3].y; v[3].u = 0.0f;          v[3].v = tile->v_scale;

			for (k = 0; k < 4; k++)
			{
				v[k].z = 10.0f;
				v[k].q = 0.1f;
				v[k].next_vertex = (k < 3) ? &v[k + 1] : NULL;
			}

			o0 = (unsigned int)generate_2d_outcode(v[0].i, v[0].j);
			o1 = (unsigned int)generate_2d_outcode(v[1].i, v[1].j);
			o2 = (unsigned int)generate_2d_outcode(v[2].i, v[2].j);
			o3 = (unsigned int)generate_2d_outcode(v[3].i, v[3].j);
			v[0].outcode = (unsigned char)o0;
			v[1].outcode = (unsigned char)o1;
			v[2].outcode = (unsigned char)o2;
			v[3].outcode = (unsigned char)o3;

			o_and = o0 & o1 & o2 & o3;
			o_or = o0 | o1 | o2 | o3;
			if (!o_and)
			{
				if (o_or)
				{
					clip_3d_coord = 0;
					poly = clip_3d_polygon(v, (int)(o_or & 0xffu));
				}
				if (poly)
					draw_textured_flat_polygon(poly, diff_u32, spec_u32);
			}

			cur_x += tile_step_x;
		}
		cur_y += tile_step_y;
	}

	if (is_fullscreen_bg)
	{
		float wy1 = orig_y1 - 0.5f;
		float wy2 = orig_y2 - 0.5f;
		if (g->wings.mode == 1 && g->wings.wing_r)
		{
			draw_simple_tex_quad(g->wings.wing_r, 959.5f, wy1, 1280.0f, wy2,
				0.0f, 0.0f, g->wings.u_scale_r, g->wings.v_scale, diff_u32, spec_u32);
		}
		else if (g->wings.mode == 2 && g->wings.wing_l)
		{
			draw_simple_tex_quad(g->wings.wing_l, -0.5f, wy1, 320.5f, wy2,
				0.0f, 0.0f, g->wings.u_scale_l, g->wings.v_scale, diff_u32, spec_u32);
		}
		else if (g->wings.mode == 3 && g->wings.wing_l && g->wings.wing_r)
		{
			draw_simple_tex_quad(g->wings.wing_l, -0.5f, wy1, 160.5f, wy2,
				0.0f, 0.0f, g->wings.u_scale_l, g->wings.v_scale, diff_u32, spec_u32);
			draw_simple_tex_quad(g->wings.wing_r, 1119.5f, wy1, 1280.0f, wy2,
				0.0f, 0.0f, g->wings.u_scale_r, g->wings.v_scale, diff_u32, spec_u32);
		}
		else if (g->tiles_x >= 1 && g->tiles_y >= 1)
		{
			/* Fallback for non-DXT 640x480 backgrounds (e.g. GRADB.PSD): seamless edge-column clamp */
			float du = 2.0f / (float)g->tile_w;
			float v_end = g->tiles[0].v_scale;
			float u_end = g->tiles[g->tiles_x - 1].u_scale;
			draw_simple_tex_quad(g->tiles[0].texture, -0.5f, wy1, orig_x1, wy2,
				0.0f, 0.0f, du, v_end, diff_u32, spec_u32);
			draw_simple_tex_quad(g->tiles[g->tiles_x - 1].texture, orig_x2 - 1.0f, wy1, 1280.0f, wy2,
				u_end - du, 0.0f, u_end, v_end, diff_u32, spec_u32);
		}
	}
	else if (extend_bar_left || extend_bar_right)
	{
		float du = 2.0f / (float)g->tile_w;
		float by1 = orig_y1 - 0.5f;
		float by2 = orig_y2 - 0.5f;
		if (extend_bar_left && g->tiles[0].texture)
		{
			draw_simple_tex_quad(g->tiles[0].texture, -0.5f, by1, orig_x1, by2,
				0.0f, 0.0f, du, g->tiles[0].v_scale, diff_u32, spec_u32);
		}
		if (extend_bar_right && g->tiles[g->tiles_x - 1].texture)
		{
			TEXGRAPH_TILE *rt = &g->tiles[g->tiles_x - 1];
			float u0 = (rt->u_scale > du) ? (rt->u_scale - du) : 0.0f;
			draw_simple_tex_quad(rt->texture, orig_x2 - 1.0f, by1, 1280.0f, by2,
				u0, 0.0f, rt->u_scale, rt->v_scale, diff_u32, spec_u32);
		}
	}

	if (widened_vp)
		set_ui_viewport(sv_vp_x1, sv_vp_y1, sv_vp_x2, sv_vp_y2);

	set_d3d_render_state(0x16, 3); /* CULLMODE CCW */
}

void func_421370(float x1, float y1, float x2, float y2, void *graphic, RGB_COLOUR colour)
{
	draw_texture_graphic_internal(x1, y1, x2, y2, 0, 0.0f, 0.0f, 0.0f, 1.0f, 8, 0, (TEXGRAPH *)graphic, colour);
}

void func_4213b0(float x1, float y1, float x2, float y2, void *graphic, RGB_COLOUR colour)
{
	float x0 = fr3_cfg_ui_x0();
	float w = fr3_cfg_ui_w();
	float h = (float)get_screen_height(main_screen);
	draw_texture_graphic_internal(x0 + x1 * w, y1 * h, x0 + x2 * w, y2 * h, 0, 0.0f, 0.0f, 0.0f, 1.0f, 8, 0, (TEXGRAPH *)graphic, colour);
}

void func_421490(float x1, float y1, float x2, float y2, int draw_type, int alpha, void *graphic, RGB_COLOUR colour)
{
	float x0 = fr3_cfg_ui_x0();
	float w = fr3_cfg_ui_w();
	float h = (float)get_screen_height(main_screen);
	draw_texture_graphic_internal(x0 + x1 * w, y1 * h, x0 + x2 * w, y2 * h, 0, 0.0f, 0.0f, 0.0f, 1.0f, draw_type, alpha, (TEXGRAPH *)graphic, colour);
}

static void texgraph_cancel_pending_async(void)
{
	TEXGRAPH *g;
	TEXGRAPH_COLLECTION *c;

	for (g = texgraph_list; g; g = g->next)
	{
		if (g->load_type == TEXGRAPH_LOAD_ASYNC && (g->usage_flags & texgraph_usage_flags) &&
		    g->state != TEXGRAPH_STATE_LOADED && g->async_handle)
		{
			cancel_asynchronous_file_load(g->async_handle);
			g->async_handle = NULL;
			if (g->async_buf)
			{
				safe_free(g->pool, g->async_buf);
				g->async_buf = NULL;
			}
			g->state = TEXGRAPH_STATE_UNLOADED;
		}
	}

	for (c = collection_list; c; c = c->next)
	{
		if (c->load_type == TEXGRAPH_LOAD_ASYNC && (c->usage_flags & texgraph_usage_flags) &&
		    c->state != TEXGRAPH_STATE_LOADED && c->async_handle)
		{
			cancel_asynchronous_file_load(c->async_handle);
			c->async_handle = NULL;
			if (c->async_buf)
			{
				safe_free(c->pool, c->async_buf);
				c->async_buf = NULL;
			}
			c->state = TEXGRAPH_STATE_UNLOADED;
		}
	}
}

void func_421650(int usage_flags)
{
	TEXGRAPH *g;
	TEXGRAPH_COLLECTION *c;

	for (g = texgraph_list; g; g = g->next)
	{
		if (!(g->usage_flags & usage_flags))
		{
			if (g->load_type != TEXGRAPH_LOAD_ASYNC)
				texgraph_unload_graphic(g);
		}
	}

	for (c = collection_list; c; c = c->next)
	{
		if (!(c->usage_flags & usage_flags))
		{
			if (c->load_type != TEXGRAPH_LOAD_ASYNC)
				texgraph_unload_collection(c);
		}
	}

	texgraph_cancel_pending_async();

	for (c = collection_list; c; c = c->next)
	{
		if (c->usage_flags & usage_flags)
		{
			if (c->load_type != TEXGRAPH_LOAD_ASYNC)
				texgraph_load_collection(c);
		}
	}

	for (g = texgraph_list; g; g = g->next)
	{
		if (g->usage_flags & usage_flags)
		{
			if (g->load_type == TEXGRAPH_LOAD_SYNC)
				texgraph_load_graphic(g);
			else if (g->load_type == TEXGRAPH_LOAD_COLLECTION && g->state != TEXGRAPH_STATE_LOADED &&
			         g->collection && g->collection->state == TEXGRAPH_STATE_LOADED)
				texgraph_load_from_collection(g);
		}
	}

	texgraph_usage_flags = usage_flags;
}

void func_421630(int flag)
{
	texgraph_loading_enabled = flag;
	if (flag)
		func_421650(texgraph_usage_flags);
}

static void texgraph_init_tiles(TEXGRAPH *g)
{
	int ty, tx, idx = 0;

	g->num_tiles = g->tiles_x * g->tiles_y;
	g->tiles = (TEXGRAPH_TILE *)safe_malloc_aligned_memory(g->pool, g->num_tiles * (int)sizeof(TEXGRAPH_TILE), 0);
	memset(g->tiles, 0, (size_t)g->num_tiles * sizeof(TEXGRAPH_TILE));

	for (ty = 0; ty < g->tiles_y; ty++)
	{
		for (tx = 0; tx < g->tiles_x; tx++, idx++)
		{
			float u_sc = 1.0f;
			float v_sc = 1.0f;
			if (tx == g->tiles_x - 1 && g->tiles_x * g->tile_w > g->img_w)
				u_sc = (float)(g->img_w - tx * g->tile_w) / (float)g->tile_w;
			if (ty == g->tiles_y - 1 && g->tiles_y * g->tile_h > g->img_h)
				v_sc = (float)(g->img_h - ty * g->tile_h) / (float)g->tile_h;
			g->tiles[idx].u_scale = u_sc;
			g->tiles[idx].v_scale = v_sc;
		}
	}
}

static void texgraph_unpack_preprocessed(TEXGRAPH *g, const unsigned char *ptr)
{
	const unsigned char *base = ptr;
	int ty, tx, idx = 0;
	int tex_type;

	if (g->load_type == TEXGRAPH_LOAD_COLLECTION)
	{
		g->paletted = (int)rd_u32(&ptr);
		g->is_dxt = (int)rd_u32(&ptr);
	}

	g->tile_w = (int)rd_u32(&ptr);
	g->tile_h = (int)rd_u32(&ptr);
	g->img_w = (int)rd_u32(&ptr);
	g->img_h = (int)rd_u32(&ptr);
	g->num_tiles = (int)rd_u32(&ptr);
	g->tiles_x = (int)rd_u32(&ptr);
	g->tiles_y = (int)rd_u32(&ptr);
	g->has_alpha = (int)rd_u32(&ptr);

	texgraph_init_tiles(g);

	if (g->paletted)
	{
		ptr = align128_rel(base, ptr);
		g->palette = safe_malloc_aligned_memory(g->pool, 1024, 0);
		memcpy(g->palette, ptr, 1024);
		ptr += 1024;

		for (ty = 0; ty < g->tiles_y; ty++)
		{
			for (tx = 0; tx < g->tiles_x; tx++, idx++)
			{
				void *tex = create_paletted_texture_map(g->tile_w, g->tile_h, 1, 1);
				g->tiles[idx].texture = tex;
				set_screen_has_alpha(tex, g->has_alpha);
				ptr = align128_rel(base, ptr);
				if (func_417dc0(tex, 0))
				{
					unsigned char *dst = func_417fb0(tex);
					int pitch = func_417fa0(tex);
					int row;
					for (row = 0; row < g->tile_h; row++)
					{
						memcpy(dst, ptr, (size_t)g->tile_w);
						ptr += g->tile_w;
						dst += pitch;
					}
					func_417f10(tex, 0);
				}
				else
				{
					ptr += g->tile_w * g->tile_h;
				}
			}
		}
		return;
	}

	tex_type = g->has_alpha ? 3 : 1;

	if (g->is_dxt)
	{
		uint32_t tile_bytes = rd_u32(&ptr);
		unsigned char *decomp = NULL;
		int use_dxt3 = (tile_bytes >= (uint32_t)(g->tile_w * g->tile_h));

		if (!data_5b3740)
			decomp = (unsigned char *)safe_malloc_aligned_memory(g->pool, g->tile_w * g->tile_h * 4, 0);

		for (ty = 0; ty < g->tiles_y; ty++)
		{
			for (tx = 0; tx < g->tiles_x; tx++, idx++)
			{
				void *tex;
				ptr = align128_rel(base, ptr);

				if (data_5b3740)
				{
					tex = use_dxt3 ? create_dxt3_texture_map(g->tile_w, g->tile_h, tex_type, 1)
					               : create_dxt_texture_map(g->tile_w, g->tile_h, 1, 1);
					g->tiles[idx].texture = tex;
					if (func_417dc0(tex, 0))
					{
						unsigned char *dst = func_417fb0(tex);
						memcpy(dst, ptr, tile_bytes);
						func_417f10(tex, 0);
					}
					if (g->tiles_x == 1 && g->tiles_y == 1 && g->img_w == 640 && g->img_h == 480)
					{
						texgraph_build_wide_wings_from_dxt(g, ptr, use_dxt3);
					}
				}
				else
				{
					tex = create_texture_map(g->tile_w, g->tile_h, tex_type, 1, 0, NULL);
					g->tiles[idx].texture = tex;
					if (func_417dc0(tex, 0))
					{
						decompress_dxt3_texture(g->tile_w, g->tile_h, (void *)ptr, decomp);
						if (g->has_alpha)
							install_alpha_image(decomp, g->tile_w, g->tile_h, tex);
						else
							install_rgbx_image(decomp, g->tile_w, g->tile_h, tex);
						func_417f10(tex, 0);
					}
				}
				set_screen_has_alpha(tex, g->has_alpha);
				ptr += tile_bytes;
			}
		}

		if (decomp)
			safe_free(g->pool, decomp);
	}
	else
	{
		uint32_t tile_bytes = rd_u32(&ptr);
		for (ty = 0; ty < g->tiles_y; ty++)
		{
			for (tx = 0; tx < g->tiles_x; tx++, idx++)
			{
				void *tex = create_texture_map(g->tile_w, g->tile_h, tex_type, 1, 0, NULL);
				g->tiles[idx].texture = tex;
				ptr = align128_rel(base, ptr);
				if (func_417dc0(tex, 0))
				{
					if (g->has_alpha)
						install_alpha_image((unsigned char *)ptr, g->tile_w, g->tile_h, tex);
					else
						install_rgbx_image((unsigned char *)ptr, g->tile_w, g->tile_h, tex);
					func_417f10(tex, 0);
				}
				set_screen_has_alpha(tex, g->has_alpha);
				ptr += tile_bytes;
			}
		}
	}
}

static void texgraph_unpack_psd(TEXGRAPH *g, unsigned char *file_buf)
{
	void *prev_screen = func_417f90();
	int w = 0, h = 0, channels = 0;
	unsigned char *pixels;
	int tw = 16, th = 16;
	int max_w = (data_5b6698 > 0) ? data_5b6698 : 1024;
	int max_h = (data_5b6694 > 0) ? data_5b6694 : 1024;
	int fmt_idx;
	int i, y, x;
	unsigned char **tile_ptrs;
	int *tile_pitches;

	pixels = load_psd_file_from_memory(g->pool, file_buf, g->filename, &w, &h, &channels);
	if (!pixels || w <= 0 || h <= 0)
		return;

	while (tw < w && tw < max_w) tw *= 2;
	while (th < h && th < max_h) th *= 2;
	if (!data_5b377c && tw != th)
	{
		if (tw > th) th = tw;
		else tw = th;
	}

	g->tile_w = tw;
	g->tile_h = th;
	g->img_w = w;
	g->img_h = h;
	g->tiles_x = (w + tw - 1) / tw;
	g->tiles_y = (h + th - 1) / th;
	g->has_alpha = (channels == 1 || channels == 3) ? 0 : 1;
	fmt_idx = g->has_alpha ? 3 : 5;

	texgraph_init_tiles(g);
	for (i = 0; i < g->num_tiles; i++)
	{
		g->tiles[i].texture = func_417110(tw, th, fmt_idx, 0);
		set_screen_has_alpha(g->tiles[i].texture, g->has_alpha);
	}

	func_417f70(g->tiles[0].texture);

	tile_ptrs = (unsigned char **)safe_malloc_aligned_memory(g->pool, g->num_tiles * (int)sizeof(unsigned char *), 0);
	tile_pitches = (int *)safe_malloc_aligned_memory(g->pool, g->num_tiles * (int)sizeof(int), 0);
	for (i = 0; i < g->num_tiles; i++)
	{
		func_417dc0(g->tiles[i].texture, 0);
		tile_ptrs[i] = func_417fb0(g->tiles[i].texture);
		tile_pitches[i] = func_417fa0(g->tiles[i].texture);
	}

	{
		int bpp = func_417d80(data_58cf68);
		const unsigned char *src = pixels;
		for (y = 0; y < h; y++)
		{
			int ty = y / th;
			int ly = y % th;
			for (x = 0; x < w; x++)
			{
				int tx = x / tw;
				int lx = x % tw;
				int tidx = ty * g->tiles_x + tx;
				unsigned int r = 0, gr = 0, b = 0, a = 255;
				unsigned int packed;

				if (channels == 1)
				{
					unsigned char idx_c = *src++;
					r = psd_palette[idx_c].r; gr = psd_palette[idx_c].g; b = psd_palette[idx_c].b;
				}
				else if (channels == 2)
				{
					unsigned char idx_c = *src++;
					a = *src++;
					r = psd_palette[idx_c].r; gr = psd_palette[idx_c].g; b = psd_palette[idx_c].b;
				}
				else if (channels == 3)
				{
					r = *src++; gr = *src++; b = *src++;
				}
				else if (channels == 4)
				{
					r = *src++; gr = *src++; b = *src++; a = *src++;
				}

				packed = (((r << 24) & data_637460) >> data_63743c) |
				         (((gr << 24) & data_637454) >> data_637440) |
				         (((b << 24) & data_637464) >> data_63744c) |
				         (g->has_alpha ? (((a << 24) & data_637468) >> data_63745c) : 0u);

				if (bpp == 2)
					((unsigned short *)(tile_ptrs[tidx] + ly * tile_pitches[tidx]))[lx] = (unsigned short)packed;
				else
					((unsigned int *)(tile_ptrs[tidx] + ly * tile_pitches[tidx]))[lx] = packed;
			}
		}
	}

	for (i = 0; i < g->num_tiles; i++)
		func_417f10(g->tiles[i].texture, 0);

	safe_free(g->pool, tile_ptrs);
	safe_free(g->pool, tile_pitches);
	func_417f70(prev_screen);
	safe_free(g->pool, pixels);
}

static void texgraph_load_graphic(TEXGRAPH *g)
{
	if (!g || g->state != TEXGRAPH_STATE_UNLOADED)
		return;

	if (!file_exists(g->filename))
	{
		set_error_location(__FILE__, __LINE__, 0);
		error_printf("Could not find texture graphic file: %s", g->filename);
		return;
	}

	if (g->load_type == TEXGRAPH_LOAD_SYNC)
	{
		void *buf;
		if (g->is_compressed_file)
			buf = safe_mopen_function(g->pool, g->filename, NULL, 0, 0);
		else
			buf = safe_readonly_mopen(g->filename);

		if (buf)
		{
			if (g->is_preprocessed)
				texgraph_unpack_preprocessed(g, (const unsigned char *)buf);
			else
				texgraph_unpack_psd(g, (unsigned char *)buf);

			if (g->is_compressed_file)
				free_file_memory(g->pool, buf);
			else
				safe_readonly_mclose(buf);
		}
		g->state = TEXGRAPH_STATE_LOADED;
	}
	else if (g->load_type == TEXGRAPH_LOAD_ASYNC)
	{
		int fsz = (int)file_size(g->filename);
		g->async_buf = safe_malloc_aligned_memory(g->pool, fsz, 0);
		g->async_handle = add_asynchronous_file_load(g->pool, g->filename, 0, g->async_buf);
		g->state = TEXGRAPH_STATE_LOADING;
	}
}

void *func_4217d0(MEMORY_POOL pool, char *filename, int usage_flags, int load_type)
{
	char dxg_name[256], pag_name[256], utg_name[256];
	char *dot;
	TEXGRAPH *g;
	const char *chosen = NULL;

	safe_strcpy(dxg_name, sizeof(dxg_name), filename);
	safe_strcpy(pag_name, sizeof(pag_name), filename);
	safe_strcpy(utg_name, sizeof(utg_name), filename);

	dot = strrchr(dxg_name, '.');
	if (!dot)
	{
		set_error_location(__FILE__, __LINE__, 0);
		error_printf("Trying to load a texture graphic without an extension: %s", filename);
		return NULL;
	}
	dot[1] = 'd'; dot[2] = 'x'; dot[3] = 'g';
	dot = strrchr(pag_name, '.');
	if (dot) { dot[1] = 'p'; dot[2] = 'a'; dot[3] = 'g'; }
	dot = strrchr(utg_name, '.');
	if (dot) { dot[1] = 'u'; dot[2] = 't'; dot[3] = 'g'; }

	if (!file_exists(dxg_name) && !file_exists(pag_name) && !file_exists(utg_name) && !file_exists(filename))
		return NULL;

	g = (TEXGRAPH *)safe_malloc_aligned_memory(pool, (int)sizeof(TEXGRAPH), 0);
	memset(g, 0, sizeof(TEXGRAPH));
	g->pool = pool;

	if (file_exists(dxg_name))
	{
		chosen = dxg_name;
		g->is_preprocessed = 1;
		g->is_compressed_file = 1;
		g->is_dxt = 1;
	}
	else if (file_exists(utg_name))
	{
		chosen = utg_name;
		g->is_preprocessed = 1;
		g->is_compressed_file = 1;
		g->is_dxt = 0;
	}
	else
	{
		chosen = filename;
		g->is_preprocessed = 0;
		g->is_compressed_file = 0;
		g->is_dxt = 0;
	}

	g->filename = (char *)safe_malloc_aligned_memory(pool, (int)strlen(chosen) + 1, 0);
	safe_strcpy(g->filename, (int)strlen(chosen) + 1, chosen);
	g->collection = NULL;
	g->state = TEXGRAPH_STATE_UNLOADED;
	g->usage_flags = usage_flags;
	g->load_type = load_type;

	if (texgraph_loading_enabled && (texgraph_usage_flags & usage_flags))
		texgraph_load_graphic(g);

	g->prev = NULL;
	g->next = texgraph_list;
	if (texgraph_list)
		texgraph_list->prev = g;
	texgraph_list = g;
	return g;
}

static void texgraph_unload_graphic(TEXGRAPH *g)
{
	int i;

	if (!g) return;

	if (g->state == TEXGRAPH_STATE_LOADED)
	{
		if (g->wings.wing_l)
		{
			func_417c90(g->wings.wing_l);
			g->wings.wing_l = NULL;
		}
		if (g->wings.wing_r)
		{
			func_417c90(g->wings.wing_r);
			g->wings.wing_r = NULL;
		}
		memset(&g->wings, 0, sizeof(g->wings));
		for (i = 0; i < g->num_tiles; i++)
		{
			if (g->tiles && g->tiles[i].texture)
				func_417c90(g->tiles[i].texture);
		}
		if (g->tiles)
		{
			safe_free(g->pool, g->tiles);
			g->tiles = NULL;
		}
		if (g->palette)
		{
			safe_free(g->pool, g->palette);
			g->palette = NULL;
		}
		g->num_tiles = 0;
		g->tiles_x = 0;
		g->tiles_y = 0;
		g->state = TEXGRAPH_STATE_UNLOADED;
	}
	else if (g->load_type == TEXGRAPH_LOAD_ASYNC && g->async_handle)
	{
		cancel_asynchronous_file_load(g->async_handle);
		g->async_handle = NULL;
		if (g->async_buf)
		{
			safe_free(g->pool, g->async_buf);
			g->async_buf = NULL;
		}
		g->state = TEXGRAPH_STATE_UNLOADED;
	}
}

void func_423410(void *graphic)
{
	TEXGRAPH *g = (TEXGRAPH *)graphic;
	if (!g) return;

	texgraph_unload_graphic(g);

	if (g->next)
		g->next->prev = g->prev;
	if (g->prev)
		g->prev->next = g->next;
	else
		texgraph_list = g->next;

	if (texgraph_destroy_notify)
		texgraph_destroy_notify(g);

	if (g->filename)
		safe_free(g->pool, g->filename);
	safe_free(g->pool, g);
}

void func_423470(void *graphic, int *width, int *height)
{
	TEXGRAPH *g = (TEXGRAPH *)graphic;
	if (!g) { if (width) *width = 0; if (height) *height = 0; return; }

	if (!func_418ad0())
	{
		if (width) *width = g->img_w;
		if (height) *height = g->img_h;
	}
	else
	{
		if (width) *width = (int)scale_x_to_screen((float)g->img_w);
		if (height) *height = (int)func_418b40((float)g->img_h);
	}
}

void func_423510(void *graphic, float *width, float *height, int source_res)
{
	TEXGRAPH *g = (TEXGRAPH *)graphic;
	float rw = 640.0f, rh = 480.0f;

	if (!g) { if (width) *width = 0.0f; if (height) *height = 0.0f; return; }

	switch (source_res)
	{
		case 1: rw = 640.0f; rh = 480.0f; break;
		case 2: rw = 640.0f; rh = 448.0f; break;
		case 3: rw = 640.0f; rh = 512.0f; break;
		case 4:
			rw = (float)get_screen_width(main_screen);
			rh = (float)get_screen_height(main_screen);
			break;
		default:
			rw = 640.0f; rh = 480.0f;
			break;
	}
	if (width) *width = (float)g->img_w / rw;
	if (height) *height = (float)g->img_h / rh;
}

int func_4235d0(void *graphic)
{
	TEXGRAPH *g = (TEXGRAPH *)graphic;
	return (g && g->state == TEXGRAPH_STATE_LOADED) ? 1 : 0;
}

static void texgraph_parse_collection_header(TEXGRAPH_COLLECTION *c)
{
	uint32_t count = 0;
	if (!c || !c->data) return;

	memcpy(&count, c->data, 4);
	c->count = (int)count;
	c->entries = (TEXGRAPH_COLLECTION_ENTRY *)(c->data + 0x10);
	c->data_base = (unsigned char *)align128_rel(c->data, c->data + 0x10 + (size_t)count * 16u);
}

static void texgraph_load_collection(TEXGRAPH_COLLECTION *c)
{
	if (!c || c->state != TEXGRAPH_STATE_UNLOADED)
		return;

	if (c->load_type == TEXGRAPH_LOAD_SYNC)
	{
		c->data = (unsigned char *)safe_mopen_function(c->pool, c->filename, NULL, 128, 0);
		c->state = TEXGRAPH_STATE_LOADED;
		texgraph_parse_collection_header(c);
	}
	else if (c->load_type == TEXGRAPH_LOAD_ASYNC)
	{
		int fsz = (int)file_size(c->filename);
		c->async_buf = safe_malloc_aligned_memory(c->pool, fsz, 128);
		c->async_handle = add_asynchronous_file_load(c->pool, c->filename, 0, c->async_buf);
		c->state = TEXGRAPH_STATE_LOADING;
	}
}

static void texgraph_unload_collection(TEXGRAPH_COLLECTION *c)
{
	if (!c) return;

	if (c->state == TEXGRAPH_STATE_LOADED)
	{
		if (c->data)
		{
			if (c->load_type == TEXGRAPH_LOAD_SYNC)
				free_file_memory(c->pool, c->data);
			else
				safe_free(c->pool, c->data);
			c->data = NULL;
		}
		c->entries = NULL;
		c->data_base = NULL;
		c->state = TEXGRAPH_STATE_UNLOADED;
	}
	else if (c->load_type == TEXGRAPH_LOAD_ASYNC && c->async_handle)
	{
		cancel_asynchronous_file_load(c->async_handle);
		c->async_handle = NULL;
		if (c->async_buf)
		{
			safe_free(c->pool, c->async_buf);
			c->async_buf = NULL;
		}
		c->state = TEXGRAPH_STATE_UNLOADED;
	}
}

static TEXGRAPH_COLLECTION_ENTRY *texgraph_find_in_collection(TEXGRAPH_COLLECTION *c, const char *name)
{
	int i;
	if (!c || !c->entries || !name) return NULL;
	for (i = 0; i < c->count; i++)
	{
		if (strnicmp(name, c->entries[i].name, 8) == 0)
			return &c->entries[i];
	}
	return NULL;
}

static void texgraph_load_from_collection(TEXGRAPH *g)
{
	TEXGRAPH_COLLECTION_ENTRY *e;
	if (!g || !g->collection || g->collection->state != TEXGRAPH_STATE_LOADED)
		return;

	e = texgraph_find_in_collection(g->collection, g->filename);
	if (!e)
	{
		set_error_location(__FILE__, __LINE__, 0);
		error_printf("Collection %s does not contain graphic %s",
			g->collection->filename ? g->collection->filename : "", g->filename ? g->filename : "");
		return;
	}
	texgraph_unpack_preprocessed(g, g->collection->data_base + e->offset);
	g->state = TEXGRAPH_STATE_LOADED;
}

void func_423710(void)
{
	TEXGRAPH *g;
	TEXGRAPH_COLLECTION *c;

	for (g = texgraph_list; g; g = g->next)
	{
		if (g->load_type == TEXGRAPH_LOAD_ASYNC)
		{
			if ((g->usage_flags & texgraph_usage_flags) && g->state != TEXGRAPH_STATE_LOADED &&
			    g->async_handle && is_asynchronous_file_load_finished(g->async_handle))
			{
				g->async_handle = NULL;
				if (g->is_preprocessed)
				{
					if (g->is_compressed_file)
					{
						int fsz = (int)file_size(g->filename);
						void *uncomp = uncompress_preloaded_filedata(g->pool, g->async_buf, fsz, 128, NULL);
						if (uncomp)
						{
							texgraph_unpack_preprocessed(g, (const unsigned char *)uncomp);
							safe_free(g->pool, uncomp);
						}
					}
					else
					{
						texgraph_unpack_preprocessed(g, (const unsigned char *)g->async_buf);
					}
				}
				else
				{
					texgraph_unpack_psd(g, (unsigned char *)g->async_buf);
				}
				safe_free(g->pool, g->async_buf);
				g->async_buf = NULL;
				g->state = TEXGRAPH_STATE_LOADED;
			}
		}
		else if (g->load_type == TEXGRAPH_LOAD_COLLECTION)
		{
			if (g->state != TEXGRAPH_STATE_LOADED && g->collection &&
			    g->collection->state == TEXGRAPH_STATE_LOADED)
			{
				texgraph_load_from_collection(g);
			}
		}
	}

	for (c = collection_list; c; c = c->next)
	{
		if (c->load_type == TEXGRAPH_LOAD_ASYNC && (c->usage_flags & texgraph_usage_flags) &&
		    c->state != TEXGRAPH_STATE_LOADED && c->async_handle &&
		    is_asynchronous_file_load_finished(c->async_handle))
		{
			int fsz = (int)file_size(c->filename);
			c->async_handle = NULL;
			c->data = (unsigned char *)uncompress_preloaded_filedata(c->pool, c->async_buf, fsz, 128, NULL);
			safe_free(c->pool, c->async_buf);
			c->async_buf = NULL;
			c->state = TEXGRAPH_STATE_LOADED;
			texgraph_parse_collection_header(c);
		}
	}
}

void *func_4238c0(MEMORY_POOL pool, char *filename, int usage_flags, int load_type)
{
	char full_name[256];
	TEXGRAPH_COLLECTION *c;

	safe_sprintf(full_name, sizeof(full_name), "%s.pcg", filename);
	c = (TEXGRAPH_COLLECTION *)safe_malloc_aligned_memory(pool, (int)sizeof(TEXGRAPH_COLLECTION), 0);
	memset(c, 0, sizeof(TEXGRAPH_COLLECTION));
	c->pool = pool;
	c->filename = (char *)safe_malloc_aligned_memory(pool, (int)strlen(full_name) + 1, 0);
	safe_strcpy(c->filename, (int)strlen(full_name) + 1, full_name);
	c->state = TEXGRAPH_STATE_UNLOADED;
	c->load_type = load_type;
	c->usage_flags = usage_flags;

	if (texgraph_loading_enabled && (texgraph_usage_flags & usage_flags))
		texgraph_load_collection(c);

	c->prev = NULL;
	c->next = collection_list;
	if (collection_list)
		collection_list->prev = c;
	collection_list = c;
	return c;
}

void func_423b90(void *collection)
{
	TEXGRAPH_COLLECTION *c = (TEXGRAPH_COLLECTION *)collection;
	if (!c) return;

	if (c->state == TEXGRAPH_STATE_LOADED)
		texgraph_unload_collection(c);

	if (c->next)
		c->next->prev = c->prev;
	if (c->prev)
		c->prev->next = c->next;
	else
		collection_list = c->next;

	if (c->filename)
		safe_free(c->pool, c->filename);
	safe_free(c->pool, c);
}

void *func_423c40(MEMORY_POOL pool, void *collection, char *name)
{
	TEXGRAPH_COLLECTION *c = (TEXGRAPH_COLLECTION *)collection;
	TEXGRAPH *g;

	if (!c || !name) return NULL;

	g = (TEXGRAPH *)safe_malloc_aligned_memory(pool, (int)sizeof(TEXGRAPH), 0);
	memset(g, 0, sizeof(TEXGRAPH));
	g->pool = pool;
	g->filename = (char *)safe_malloc_aligned_memory(pool, (int)strlen(name) + 1, 0);
	safe_strcpy(g->filename, (int)strlen(name) + 1, name);
	g->load_type = TEXGRAPH_LOAD_COLLECTION;
	g->state = TEXGRAPH_STATE_UNLOADED;
	g->collection = c;
	g->usage_flags = c->usage_flags;

	if (c->state == TEXGRAPH_STATE_LOADED)
		texgraph_load_from_collection(g);

	g->prev = NULL;
	g->next = texgraph_list;
	if (texgraph_list)
		texgraph_list->prev = g;
	texgraph_list = g;
	return g;
}
