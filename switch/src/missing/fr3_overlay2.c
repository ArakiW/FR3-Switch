/* \fr3\source\overlay\trackmap.c + huditems.c: Track minimap and gamemode HUD
 * panels, boost bars, timers, slide-in race lists, countdown, and popups.
 * Decompiled from docs/disasm/562_overlay2.asm (Dec20 0x0052f5b0..0x005325ba)
 * into clean, LP64-safe C11 for Nintendo Switch (AArch64).
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <wchar.h>

#include <colour.h>
#include <debug.h>
#include <entity.h>
#include <ent_data.h>
#include <fontsys.h>
#include <fpu.h>
#include <rgb.h>
#include <safestr.h>
#include <screen.h>
#include <translat.h>
#include <ui_sys.h>
#include <vector.h>

#define TRACKMAP_MAX_POINTS     128
#define TRACKMAP_CHUNK_LIMIT    48
#define TRACKMAP_CHUNK_SIZE     47

#define CAR_NAME_LENGTH         32
#define CAR_FILENAME_LENGTH     16
#define LIVERY_NAME_LENGTH      16
#define MAX_CAR_LIVERIES        13

/* =========================================================================
 * Canonical LP64 Shared Engine Structs (verified with _Static_asserts)
 * ========================================================================= */

typedef struct
{
	float x_0, y_4, x_8, y_c, x_10, y_14, x_18, y_1c;
	float x_20, y_24, x_28, y_2c, x_30, y_34, x_38, y_3c;
	float x_40, y_44, x_48, y_4c, y_50, y_54, x_58, y_5c;
	float y_60, y_64, x_68, y_6c, x_70, y_74, y_78, x_7c;
	float y_80, x_84, y_88, x_8c, y_90, x_94, y_98, x_9c;
	float y_a0, x_a4, y_a8, y_ac, x_b0, y_b4, x_b8, y_bc;
	float x_c0, y_c4, x_c8, y_cc, x_d0, y_d4, x_d8, y_dc;
	float x_e0, y_e4, x_e8, y_ec, x_f0, y_f4, x_f8, y_fc;
	float x_100, y_104, x_108, x_10c, y_110, x_114, y_118, x_11c, y_120;
} HUD_LAYOUT;
_Static_assert(sizeof(HUD_LAYOUT) == 0x124, "LP64 sizeof mismatch: HUD_LAYOUT");

typedef struct
{
	VECTOR *vertices;
	VECTOR *tangents;
	char _lp64_pad_10[0x18];
	float *interpolants;
	float *widths;
	float *racing_line_offsets;
	float *radii;
	float *cambers;
	char _lp64_pad_50[0x8];
	float vertex_distance;
	float num_vertices_float;
	float length;
	float one_over_length;
	char _lp64_pad_68[0x44];
	int number_of_vertices;
} TRACK_DATA;
_Static_assert(__builtin_offsetof(TRACK_DATA, vertices) == 0x00, "LP64 offset mismatch: TRACK_DATA.vertices");
_Static_assert(__builtin_offsetof(TRACK_DATA, number_of_vertices) == 0xac, "LP64 offset mismatch: TRACK_DATA.number_of_vertices");
_Static_assert(sizeof(TRACK_DATA) == 0xb0, "LP64 sizeof mismatch: TRACK_DATA");

/* Canonical LP64 OBJECT_3D_INSTANCE (matches gp_misc.c & lp64_unify.py) */
typedef struct
{
	char _lp64_pad_0[0x14];
	VIEWPOINT vp;
	char _lp64_pad_1[0x20];
	unsigned int visible : 1;
	unsigned int unknown_70_1 : 31;
	char _lp64_tail_pad[0x38];
} OBJECT_3D_INSTANCE;
_Static_assert(__builtin_offsetof(OBJECT_3D_INSTANCE, vp) == 0x14, "LP64 offset mismatch: OBJECT_3D_INSTANCE.vp");
_Static_assert(sizeof(OBJECT_3D_INSTANCE) == 0xb0, "LP64 sizeof mismatch: OBJECT_3D_INSTANCE");

typedef struct CAR_LIVERY_STRUCT
{
	char name[LIVERY_NAME_LENGTH];
	int type;
} CAR_LIVERY;

typedef struct DATABASE_CAR_STRUCT
{
	char car_id;
	char approved;
	char number_of_liveries;
	char name[CAR_NAME_LENGTH];
	char token_filename[CAR_FILENAME_LENGTH];
	char challenge_filename[CAR_FILENAME_LENGTH];
	int text_enum;
	int token_text_enum;
	int short_text_enum;
	CAR_LIVERY liveries[MAX_CAR_LIVERIES];
} DATABASE_CAR;
_Static_assert(__builtin_offsetof(DATABASE_CAR, short_text_enum) == 0x4c, "LP64 offset mismatch: DATABASE_CAR.short_text_enum");

typedef struct HUD_GRAPHIC_STRUCT
{
	void *graphic;
	float width;
	float height;
	float half_width;
	float half_height;
	float virtual_width;
	float virtual_height;
} HUD_GRAPHIC;

typedef struct HUD_ANIM_ITEM_STRUCT
{
	int speech_always;
	unsigned char has_text;
	unsigned char shadow_box;
	unsigned char has_graphic;
	unsigned char fade_in;
	unsigned char fade_out;
	unsigned char has_scale;
	unsigned char has_move;
	unsigned char has_flash;
	unsigned char has_rot;
	unsigned char widescreen_scale;
	unsigned char draw_in_backpass;
	float x;
	float y;
	float time_left;
	float duration;
	float move_x;
	float move_y;
	float rot_base;
	float rot_delta;
	void *scale;
	void *text_data;
	int sfx_id;
	int speech_id;
	int justification;
	RGB_COLOUR colour;
	RGB_COLOUR flash_col1;
	RGB_COLOUR flash_col2;
	HUD_GRAPHIC *graphic;
	struct HUD_ANIM_ITEM_STRUCT *next;
	struct HUD_ANIM_ITEM_STRUCT *chained;
	void (*callback)(void);
} HUD_ANIM_ITEM;

/* =========================================================================
 * External Declarations (Engine & fr3_hud.c)
 * ========================================================================= */

extern TRACK_DATA *data_8f9e70;

extern int func_49c5a0(void);
extern int func_49c5c0(void);
extern int func_49c610(void);
extern float frac(float x);
extern float vector_xz_range(VECTOR *v1, VECTOR *v2);
extern void func_418460(float x1, float y1, float x2, float y2, RGB_COLOUR colour, void *texture);
extern void draw_textured_thick_poly_line(int count, VECTOR *points, RGB_COLOUR colour, void *texture);
extern void load_application_countdown_speech(void);
extern void release_session_cars(void);
extern void show_duel_opponents(void);

/* Shared HUD colors & helpers from fr3_hud.c */
extern RGB_COLOUR data_8fc2ec;         /* red */
extern RGB_COLOUR data_8fc30c;         /* green */
extern RGB_COLOUR hud_col_yellow;
extern RGB_COLOUR hud_col_light_grey;
extern RGB_COLOUR hud_col_black;
extern RGB_COLOUR hud_col_orange;
extern RGB_COLOUR hud_col_trans_black;
extern RGB_COLOUR hud_col_dark_grey;
extern RGB_COLOUR hud_col_cyan_blue;
extern RGB_COLOUR hud_col_white;
extern RGB_COLOUR hud_col_trans_white;
extern RGB_COLOUR hud_col_blue;

extern void func_52e010(float time, wchar_t *buffer);
extern void func_52e0e0(float time, int *minutes, int *seconds, int *hundredths);
extern void hud_queue_text(float x, float y, const wchar_t *text, RGB_COLOUR *colour,
	int font, int render_mode, int justification, int is_numeral);
extern void hud_draw_formatted_texture_graphic(float x, float y, float angle, int scale_flags,
	float scale_x, float scale_y, int justification, HUD_GRAPHIC *gfx,
	RGB_COLOUR *colour, int apply_widescreen);
extern void hud_draw_power_bar(float x, float y, float fraction, int justification,
	RGB_COLOUR colour, HUD_GRAPHIC *gfx, int index);
extern void hud_draw_rect(float x1, float y1, float x2, float y2, RGB_COLOUR colour);
extern float hud_get_scale_x(void);
extern float hud_get_scale_y(void);
extern float hud_get_x_offset(void);
extern int hud_is_widescreen(void);
extern HUD_GRAPHIC *hud_get_boostbit(void);
extern HUD_GRAPHIC *hud_get_panlap(void);
extern HUD_GRAPHIC *hud_get_start_lights(void);
extern HUD_GRAPHIC *hud_get_panclip(void);
extern HUD_GRAPHIC *hud_get_pantime(void);
extern HUD_GRAPHIC *hud_get_panbst(void);
extern HUD_GRAPHIC *hud_get_panbst2(void);
extern HUD_GRAPHIC *hud_get_bonpan(void);
extern HUD_GRAPHIC *hud_get_pantimer(void);
extern HUD_GRAPHIC *hud_get_pantarg(void);
extern HUD_GRAPHIC *hud_get_powover(void);
extern HUD_GRAPHIC *hud_get_panpos(void);
extern HUD_GRAPHIC *hud_get_colpan(void);
extern HUD_ANIM_ITEM *hud_anim_create_text(float x, float y, const wchar_t *text, int font,
	RGB_COLOUR colour, int justification, float duration);
extern HUD_ANIM_ITEM *hud_anim_create_graphic(float x, float y, HUD_GRAPHIC *gfx,
	RGB_COLOUR colour, int justification, float duration);
extern HUD_ANIM_ITEM *hud_anim_chain(HUD_ANIM_ITEM *prev, float duration);
extern void hud_anim_set_graphic(HUD_ANIM_ITEM *item, HUD_GRAPHIC *gfx);
extern void hud_anim_set_pos(HUD_ANIM_ITEM *item, float x, float y);
extern void hud_anim_set_sfx(HUD_ANIM_ITEM *item, int sfx_id);
extern void hud_anim_set_speech(HUD_ANIM_ITEM *item, int speech_id, int always);
extern void hud_anim_set_callback(HUD_ANIM_ITEM *item, void (*cb)(void));
extern void hud_anim_set_move_by(HUD_ANIM_ITEM *item, float dx, float dy);
extern void hud_anim_set_move_to(HUD_ANIM_ITEM *item, float dx, float dy);
extern void hud_anim_set_fade(HUD_ANIM_ITEM *item, int fade_in, int fade_out);
extern void hud_anim_set_flash(HUD_ANIM_ITEM *item, RGB_COLOUR col1, RGB_COLOUR col2);
extern void hud_anim_set_scale(HUD_ANIM_ITEM *item, int flags, float base, float delta);
extern void hud_anim_set_widescreen_scale(HUD_ANIM_ITEM *item, int enabled);

/* =========================================================================
 * Static State (Track Map & Active HUD Layout)
 * ========================================================================= */

static int tm_initialised = 0;
static int tm_num_points = 0;
static float tm_start_x1 = 0.0f;
static float tm_start_x2 = 0.0f;
static float tm_start_y1 = 0.0f;
static float tm_start_y2 = 0.0f;
static float tm_center_x = 0.0f;
static float tm_center_y = 0.0f;
static float tm_pos_x = 0.0f;
static float tm_pos_y = 0.0f;
static float tm_screen_w = 640.0f;
static float tm_screen_h = 480.0f;
static float tm_scale = 1.0f;
static float tm_last_x_off = -1.0f;
static float tm_last_scale_x = -1.0f;
static void *tm_line_texture = NULL;
static void *tm_dot_texture = NULL;
static VECTOR tm_points[TRACKMAP_MAX_POINTS];
static VECTOR tm_raw_rel[TRACKMAP_MAX_POINTS]; /* 1:1 unstretched relative offsets in 480p units */

static void trackmap_rebuild_screen_points(void)
{
	float x_off = hud_get_x_offset();
	float sx = hud_get_scale_x();
	float sy = hud_get_scale_y();
	float anchor_x = x_off + tm_pos_x * sx;
	float anchor_y = tm_pos_y * sy;
	float line_width = 8.0f * sy;
	float start_hw = 6.0f * sy;
	float start_hh = 6.0f * sy;
	int i;

	for (i = 0; i < tm_num_points; i++)
	{
		tm_points[i].x = anchor_x + tm_raw_rel[i].x * sy;
		tm_points[i].y = anchor_y + tm_raw_rel[i].y * sy;
		tm_points[i].z = line_width;
		tm_points[i].w = 1.0f;
	}
	if (tm_num_points > 0)
	{
		tm_start_x1 = tm_points[0].x - start_hw;
		tm_start_x2 = tm_points[0].x + start_hw;
		tm_start_y1 = tm_points[0].y - start_hh;
		tm_start_y2 = tm_points[0].y + start_hh;
	}
	tm_last_x_off = x_off;
	tm_last_scale_x = sx;
}

/* Boost shimmer trail colors (0x59530c and 0x595310 in retail DGROUP) */
static const RGB_COLOUR hud_boost_trail_far  = { 0x37, 0x93, 0xe1, 0xff };
static const RGB_COLOUR hud_boost_trail_near = { 0x5f, 0xc6, 0xf0, 0xff };

/* Current player's HUD_LAYOUT pointer (0x8fcae0 in Oct06) */
static HUD_LAYOUT *hud_cur_layout = NULL;

/* =========================================================================
 * Track Map Subsystem (0x52f5b0 .. 0x52fc80)
 * ========================================================================= */

static void trackmap_calc_bounds(float *out_min_x, float *out_min_y,
	float *out_max_x, float *out_max_y, float scale, int num_verts, int step)
{
	float world_scale = scale * 0.075f;
	float min_x = 0.0f, min_y = 0.0f, max_x = 0.0f, max_y = 0.0f;
	int first = 1;
	int running = 1;
	int i = 0;

	while (running)
	{
		int idx = i * step;
		float px, py;

		if (idx >= num_verts)
		{
			running = 0;
			idx = 0;
		}

		px = data_8f9e70->vertices[idx].x * world_scale;
		py = -data_8f9e70->vertices[idx].z * world_scale;

		if (first)
		{
			min_x = max_x = px;
			min_y = max_y = py;
			first = 0;
		}
		else
		{
			if (px < min_x)
				min_x = px;
			else if (px > max_x)
				max_x = px;

			if (py < min_y)
				min_y = py;
			else if (py > max_y)
				max_y = py;
		}

		i++;
	}

	*out_min_x = min_x;
	*out_min_y = min_y;
	*out_max_x = max_x;
	*out_max_y = max_y;
}

/* FUNCTION: 0x52f5b0 (Oct06 0x52f330) — called by fr3_hud.c func_52b110 */
void FUN_0052f5b0(float cx, float cy)
{
	VECTOR v0, v1;
	float seg_dist;
	int num_verts;
	int step;
	float min_x = 0.0f, min_y = 0.0f, max_x = 0.0f, max_y = 0.0f;
	float dx, dy, span;
	float world_scale, line_width;
	float start_hw, start_hh;
	int i = 0;
	int running = 1;

	tm_screen_w = (float)get_screen_width(main_screen);
	tm_screen_h = (float)get_screen_height(main_screen);
	tm_pos_x = cx;
	tm_pos_y = cy;

	if (!data_8f9e70 || !data_8f9e70->vertices || data_8f9e70->number_of_vertices < 2)
	{
		tm_num_points = 0;
		tm_initialised = 0;
		return;
	}

	v0 = data_8f9e70->vertices[0];
	v1 = data_8f9e70->vertices[1];
	seg_dist = vector_xz_range(&v0, &v1);
	tm_scale = (seg_dist > 0.0f) ? (13.2f / seg_dist) : 1.0f;

	num_verts = data_8f9e70->number_of_vertices;
	step = (num_verts / 127) + 1;

	trackmap_calc_bounds(&min_x, &min_y, &max_x, &max_y, tm_scale, num_verts, step);
	dx = max_x - min_x;
	dy = max_y - min_y;
	span = (dx > dy) ? dx : dy;
	if (span > 0.0f)
		tm_scale = (100.0f / span) * tm_scale;

	trackmap_calc_bounds(&min_x, &min_y, &max_x, &max_y, tm_scale, num_verts, step);
	tm_center_x = min_x + (max_x - min_x) * 0.5f;
	tm_center_y = min_y + (max_y - min_y) * 0.5f;

	world_scale = tm_scale * 0.075f;
	(void)line_width;
	(void)start_hw;
	(void)start_hh;

	while (running && i < TRACKMAP_MAX_POINTS)
	{
		int idx = i * step;
		float vx, vz;

		if (idx >= num_verts)
		{
			running = 0;
			idx = 0;
		}

		vx = data_8f9e70->vertices[idx].x;
		vz = data_8f9e70->vertices[idx].z;
		tm_raw_rel[i].x = vx * world_scale - tm_center_x;
		tm_raw_rel[i].y = -vz * world_scale - tm_center_y;
		tm_raw_rel[i].z = 0.0f;
		tm_raw_rel[i].w = 1.0f;
		i++;
	}

	tm_num_points = i;
	tm_initialised = 1;
	trackmap_rebuild_screen_points();
}

/* FUNCTION: 0x52f9c0 (Oct06 0x52f740) — called by fr3_hud.c on camera change */
void FUN_0052f9c0(float new_x, float new_y)
{
	tm_pos_x = new_x;
	tm_pos_y = new_y;
	trackmap_rebuild_screen_points();
}

/* FUNCTION: 0x52fb00 (Oct06 0x52f880) — called by fr3_hud.c func_52b9d0 */
void FUN_0052fb00(void)
{
	tm_initialised = 0;
}

/* FUNCTION: 0x52fb10 (Oct06 0x52f890) */
void func_52fb10(void *texture)
{
	tm_line_texture = texture;
}

/* FUNCTION: 0x52fb20 (Oct06 0x52f8a0) */
void func_52fb20(void *texture)
{
	tm_dot_texture = texture;
}

static void trackmap_draw_car(ENTITY *car, float radius, RGB_COLOUR colour)
{
	CAR_ENTITY *car_data = (CAR_ENTITY *)car->data;
	VECTOR pos = car_data->viewpoint.position;
	float world_scale = tm_scale * 0.075f;
	float sy = hud_get_scale_y();
	float anchor_x = hud_get_x_offset() + tm_pos_x * hud_get_scale_x();
	float anchor_y = tm_pos_y * sy;
	float px = anchor_x + (pos.x * world_scale - tm_center_x) * sy;
	float py = anchor_y + (-pos.z * world_scale - tm_center_y) * sy;
	float rpx = radius * sy;

	colour.a = 0xb4;
	func_418460(px - rpx, py - rpx, px + rpx, py + rpx, colour, tm_dot_texture);
}

/* FUNCTION: 0x52fb30 (Oct06 0x52f8b0) — called by fr3_hud.c */
void FUN_0052fb30(ENTITY *player_car)
{
	ENTITY *session;
	ENTITY *car;
	RGB_COLOUR start_col;
	int i = 0;

	if (!data_8f9e70)
		return;
	if (hud_get_x_offset() != tm_last_x_off || hud_get_scale_x() != tm_last_scale_x)
		trackmap_rebuild_screen_points();

	session = get_session_entity();
	if (!session)
		return;

	if (func_49c5c0() != 1)
		return;

	while (i < tm_num_points - 1)
	{
		int chunk = tm_num_points - i;
		if (chunk > TRACKMAP_CHUNK_LIMIT)
			chunk = TRACKMAP_CHUNK_SIZE;
		draw_textured_thick_poly_line(chunk, &tm_points[i], sys_col_white, tm_line_texture);
		i += chunk - 1;
	}

	start_col = hud_col_white;
	start_col.a = 0xb4;
	func_418460(tm_start_x1, tm_start_y1, tm_start_x2, tm_start_y2, start_col, tm_dot_texture);

	car = fn_get_entity_first_child[session->type][LIST_TYPE_SESSION_CAR](session, LIST_TYPE_SESSION_CAR);
	while (car)
	{
		CAR_ENTITY *car_data = (CAR_ENTITY *)car->data;
		OBJECT_3D_INSTANCE *inst = (OBJECT_3D_INSTANCE *)car_data->instance;

		if (car != player_car && car_data->data_1f4 != -2 && inst && inst->visible)
			trackmap_draw_car(car, 5.0f, hud_col_blue);

		car = fn_get_entity_child_succ[car->type][LIST_TYPE_SESSION_CAR](car, LIST_TYPE_SESSION_CAR);
	}

	trackmap_draw_car(player_car, 6.0f, data_8fc2ec);
}

/* =========================================================================
 * HUD Items: Panels, Timers, Boost Bars, Banners, Countdown & Slide Lists
 * ========================================================================= */

/* FUNCTION: 0x52fd70 (Oct06 0x52faf0) — called by fr3_hud.c */
void FUN_0052fd70(HUD_LAYOUT *layout)
{
	hud_cur_layout = layout;
}

/* FUNCTION: 0x52fd80 (Oct06 0x52fb00) */
void func_52fd80(int text, int position, int count, int highlight_red)
{
	wchar_t buf[32];
	int clamped;

	if (!hud_cur_layout)
		return;

	hud_draw_formatted_texture_graphic(hud_cur_layout->x_0, hud_cur_layout->y_4,
		0.0f, 0, 0.0f, 0.0f, 8, hud_get_panpos(), &hud_col_trans_black, 1);

	hud_queue_text(hud_cur_layout->x_8, hud_cur_layout->y_c,
		get_text(text), &hud_col_white, 2, 0, 9, 0);

	clamped = (position < 0) ? 0 : (position > count ? count : position);
	if (highlight_red)
		safe_swprintf(buf, 32, L"X>%d<D/%d", clamped, count);
	else
		safe_swprintf(buf, 32, L">%d<D/%d", clamped, count);

	hud_queue_text(hud_cur_layout->x_10, hud_cur_layout->y_14, buf, &hud_col_white, 3, 0, 9, 1);
}

/* FUNCTION: 0x52fe30 (Oct06 0x52fbb0) */
void func_52fe30(int text, int number)
{
	wchar_t buf[32];
	int clamped;

	if (!hud_cur_layout)
		return;

	hud_draw_formatted_texture_graphic(hud_cur_layout->x_0, hud_cur_layout->y_4,
		0.0f, 0, 0.0f, 0.0f, 8, hud_get_panpos(), &hud_col_trans_black, 1);

	hud_queue_text(hud_cur_layout->x_8, hud_cur_layout->y_c,
		get_text(text), &hud_col_white, 2, 0, 9, 0);

	clamped = (number < 0) ? 0 : number;
	if (clamped == 0)
		safe_swprintf(buf, 32, L"G<%d", clamped);
	else
		safe_swprintf(buf, 32, L"<%d", clamped);

	hud_queue_text(hud_cur_layout->x_10, hud_cur_layout->y_14, buf, &hud_col_white, 3, 0, 9, 1);
}

/* FUNCTION: 0x52fee0 (Oct06 0x52fc60) */
void func_52fee0(int text, int lap, int number_of_laps)
{
	wchar_t buf[32];
	int clamped;

	if (!hud_cur_layout)
		return;

	hud_draw_formatted_texture_graphic(hud_cur_layout->x_18, hud_cur_layout->y_1c,
		0.0f, 0, 0.0f, 0.0f, 9, hud_get_panlap(), &hud_col_trans_black, 1);

	hud_queue_text(hud_cur_layout->x_20, hud_cur_layout->y_24,
		get_text(text), &hud_col_white, 2, 0, 8, 0);

	clamped = (lap < 0) ? 0 : (lap > number_of_laps ? number_of_laps : lap);
	safe_swprintf(buf, 32, L">%d<D/%d", clamped, number_of_laps);

	hud_queue_text(hud_cur_layout->x_28, hud_cur_layout->y_2c, buf, &hud_col_white, 3, 0, 8, 1);
}

/* FUNCTION: 0x52ff80 (Oct06 0x52fd00) */
void func_52ff80(float lap_time, float last_lap_time, float best_lap_time)
{
	HUD_GRAPHIC *pantimer = hud_get_pantimer();
	float panel_ys[3];
	float text_ys[3];
	int row = 0;
	wchar_t time_buf[32];
	wchar_t label_buf[32];

	if (!hud_cur_layout)
		return;

	panel_ys[0] = hud_cur_layout->y_4c;
	panel_ys[1] = hud_cur_layout->y_50;
	panel_ys[2] = hud_cur_layout->y_54;
	text_ys[0]  = hud_cur_layout->y_5c;
	text_ys[1]  = hud_cur_layout->y_60;
	text_ys[2]  = hud_cur_layout->y_64;

	if (lap_time >= 0.0f)
	{
		hud_draw_formatted_texture_graphic(hud_cur_layout->x_48, panel_ys[row],
			0.0f, 0, 0.0f, 0.0f, 9, pantimer, &hud_col_trans_black, 0);

		func_52e010(lap_time, time_buf);
		safe_wcscpy(label_buf, 32, get_text(0x300));
		safe_wcscat(label_buf, 32, L" ");
		safe_wcscat(label_buf, 32, time_buf);

		hud_queue_text(hud_cur_layout->x_58, text_ys[row], label_buf, &hud_col_white, 2, 0, 9, 0);
		row++;
	}

	if (func_49c610() == 3)
		return;

	if (last_lap_time > 0.0f)
	{
		hud_draw_formatted_texture_graphic(hud_cur_layout->x_48, panel_ys[row],
			0.0f, 0, 0.0f, 0.0f, 9, pantimer, &hud_col_trans_black, 0);

		func_52e010(last_lap_time, time_buf);
		safe_wcscpy(label_buf, 32, get_text(0x30b));
		safe_wcscat(label_buf, 32, L" ");
		safe_wcscat(label_buf, 32, time_buf);

		hud_queue_text(hud_cur_layout->x_58, text_ys[row], label_buf, &hud_col_white, 2, 0, 9, 0);
		row++;
	}

	if (best_lap_time > 0.0f)
	{
		hud_draw_formatted_texture_graphic(hud_cur_layout->x_48, panel_ys[row],
			0.0f, 0, 0.0f, 0.0f, 9, pantimer, &hud_col_trans_black, 0);

		func_52e010(best_lap_time, time_buf);
		safe_wcscpy(label_buf, 32, get_text(0x2fd));
		safe_wcscat(label_buf, 32, L" ");
		safe_wcscat(label_buf, 32, time_buf);

		hud_queue_text(hud_cur_layout->x_58, text_ys[row], label_buf, &hud_col_white, 2, 0, 9, 0);
	}
}

/* FUNCTION: 0x5301c0 (Oct06 0x52ff40) */
void FUN_005301c0(float time, float maximum, int number_of_boosts, int new_boosts)
{
	HUD_GRAPHIC *boostbit;
	int trail1, trail2;
	float scaled, frac10;
	int pips = 0;
	int row0_pips = 0, row1_pips = 0;
	int row0_rem, row1_rem;
	RGB_COLOUR row0_col = hud_col_dark_grey;
	RGB_COLOUR row1_col = hud_col_dark_grey;
	int i;

	if (!hud_cur_layout)
		return;

	hud_draw_formatted_texture_graphic(hud_cur_layout->x_68, hud_cur_layout->y_6c,
		0.0f, 0, 0.0f, 0.0f, 8, hud_get_panbst(), &hud_col_trans_black, 0);

	boostbit = hud_get_boostbit();

	if (new_boosts)
	{
		trail1 = -1;
		trail2 = -2;
	}
	else
	{
		trail1 = 1;
		trail2 = 2;
	}

	scaled = (maximum != 0.0f) ? ((time / maximum) * 10.0f) : 0.0f;
	float_to_int(scaled, &pips);
	frac10 = frac(scaled) * 10.0f;

	if (new_boosts)
	{
		row0_pips = pips;
		row1_pips = pips;
	}
	else if (number_of_boosts == 2)
	{
		row0_pips = 10;
		row1_pips = 10;
		row0_col = hud_col_orange;
		row1_col = hud_col_orange;
	}
	else if (number_of_boosts == 1)
	{
		row0_pips = 10;
		row1_pips = pips;
		row0_col = hud_col_orange;
	}
	else if (number_of_boosts == 0)
	{
		row1_pips = 0;
		row0_pips = pips;
		row1_col = hud_col_dark_grey;
	}

	row0_rem = 10 - row0_pips;
	row1_rem = 10 - row1_pips;

	for (i = 0; i < 10; i++)
	{
		float x_off = (i > 0) ? ((float)i * (boostbit->width + 1.0f)) : 0.0f;
		float px1 = hud_get_x_offset() + hud_get_scale_x() * hud_cur_layout->x_70 + x_off;
		float px2 = px1 + boostbit->width;
		float py1, py2;

		/* Top bar (2nd boost slot) */
		if (number_of_boosts == 1 || new_boosts)
		{
			int active_idx = row1_pips;
			if (!new_boosts)
			{
				float_to_int(frac10, &active_idx);
				active_idx -= row1_rem;
			}
			if (i <= row1_pips && time > 0.0f)
			{
				if (i == active_idx)
					row1_col = hud_col_yellow;
				else if (i == active_idx + trail1)
					row1_col = hud_boost_trail_near;
				else if (i == active_idx + trail2)
					row1_col = hud_boost_trail_far;
				else
					row1_col = hud_col_orange;
			}
			else
			{
				row1_col = hud_col_dark_grey;
			}
		}

		py1 = hud_get_scale_y() * hud_cur_layout->y_74;
		func_421370(px1, py1, px2, py1 + boostbit->height, boostbit->graphic, row1_col);

		/* Bottom bar (1st boost slot) */
		if (number_of_boosts == 0 || new_boosts)
		{
			int active_idx = row0_pips;
			if (!new_boosts)
			{
				float_to_int(frac10, &active_idx);
				active_idx -= row0_rem;
			}
			if (i <= row0_pips && time > 0.0f)
			{
				if (i == active_idx)
					row0_col = hud_col_yellow;
				else if (i == active_idx + trail1)
					row0_col = hud_boost_trail_near;
				else if (i == active_idx + trail2)
					row0_col = hud_boost_trail_far;
				else
					row0_col = hud_col_orange;
			}
			else
			{
				row0_col = hud_col_dark_grey;
			}
		}

		py2 = hud_get_scale_y() * hud_cur_layout->y_78;
		func_421370(px1, py2, px2, py2 + boostbit->height, boostbit->graphic, row0_col);
	}

	hud_queue_text(hud_cur_layout->x_7c, hud_cur_layout->y_80,
		get_text(0x32c), &hud_col_white, 2, 0, 8, 0);
}

/* FUNCTION: 0x530500 (Oct06 0x530280) */
void func_530500(float boost_time, float maximum_boost_time, float flash, int boost_state)
{
	HUD_GRAPHIC *boostbit;
	int trail1 = 0, trail2 = 0;
	float scaled, frac10;
	int pips = 0;
	RGB_COLOUR col = hud_col_dark_grey;
	int i;

	if (!hud_cur_layout)
		return;

	hud_draw_formatted_texture_graphic(hud_cur_layout->x_68, hud_cur_layout->y_6c,
		0.0f, 0, 0.0f, 0.0f, 8, hud_get_panbst2(), &hud_col_trans_black, 0);

	boostbit = hud_get_boostbit();

	if (boost_state == 2)
	{
		trail1 = 1;
		trail2 = 2;
	}
	else if (boost_state == 3)
	{
		col = hud_col_dark_grey;
	}

	scaled = (maximum_boost_time != 0.0f) ? ((boost_time / maximum_boost_time) * 10.0f) : 0.0f;
	float_to_int(scaled, &pips);
	frac10 = frac(scaled) * 10.0f;

	for (i = 0; i < 10; i++)
	{
		float x_off = (i > 0) ? ((float)i * (boostbit->width + 1.0f)) : 0.0f;
		float px1 = hud_get_x_offset() + hud_get_scale_x() * hud_cur_layout->x_70 + x_off;
		float px2 = px1 + boostbit->width;
		float py1;

		if (boost_state != 3)
		{
			int active_idx = pips;
			if (boost_state != 4)
			{
				float_to_int(frac10, &active_idx);
				active_idx -= (10 - pips);
			}

			if (i <= pips && boost_time > 0.0f)
			{
				if (boost_state == 1)
				{
					col = hud_col_orange;
				}
				else if (boost_state == 2)
				{
					if (i == active_idx)
						col = hud_col_yellow;
					else if (i == active_idx + trail1)
						col = hud_boost_trail_near;
					else if (i == active_idx + trail2)
						col = hud_boost_trail_far;
					else
						col = hud_col_orange;
				}
				else if (boost_state == 4)
				{
					if (i == active_idx)
					{
						col.r = (unsigned char)((int)hud_col_orange.r + (int)((float)((int)hud_col_yellow.r - (int)hud_col_orange.r) * flash));
						col.g = (unsigned char)((int)hud_col_orange.g + (int)((float)((int)hud_col_yellow.g - (int)hud_col_orange.g) * flash));
						col.b = (unsigned char)((int)hud_col_orange.b + (int)((float)((int)hud_col_yellow.b - (int)hud_col_orange.b) * flash));
						col.a = 0xff;
					}
					else
					{
						col = hud_col_orange;
					}
				}
				else
				{
					set_error_location("\\fr3\\source\\overlay\\huditems.c", 0x2dd, 0);
					error_printf("Unhandled hud_boosting_type %d", boost_state);
				}
			}
			else
			{
				col = hud_col_dark_grey;
			}
		}

		py1 = hud_get_scale_y() * hud_cur_layout->y_74;
		func_421370(px1, py1, px2, py1 + boostbit->height, boostbit->graphic, col);
	}

	hud_queue_text(hud_cur_layout->x_7c, hud_cur_layout->y_78,
		get_text(0x1f3), &hud_col_white, 2, 0, 8, 0);
}

/* FUNCTION: 0x5307f0 (Oct06 0x530570) */
void func_5307f0(wchar_t *text)
{
	if (!hud_cur_layout)
		return;

	hud_draw_formatted_texture_graphic(hud_cur_layout->x_100, hud_cur_layout->y_104,
		0.0f, 0, 0.0f, 0.0f, 10, hud_get_panclip(), &hud_col_trans_black, 0);

	hud_queue_text(hud_cur_layout->x_108, hud_cur_layout->y_104,
		text, &hud_col_white, 2, 0, 8, 0);
}

/* FUNCTION: 0x530850 (Oct06 0x5305d0) */
void func_530850(float value, float maximum)
{
	float ratio;
	float clamped;

	if (!hud_cur_layout)
		return;

	hud_draw_formatted_texture_graphic(hud_cur_layout->x_84, hud_cur_layout->y_88,
		0.0f, 0, 0.0f, 0.0f, 10, hud_get_panclip(), &hud_col_trans_black, 0);

	ratio = (maximum != 0.0f) ? (value / maximum) : 0.0f;
	if (ratio < 0.0f)
		ratio = 0.0f;
	else if (ratio > 1.0f)
		ratio = 1.0f;

	clamped = ratio;
	if (ratio > 0.0f)
	{
		if (ratio < 0.02f)
			clamped = 0.02f;
		else if (ratio > 1.0f)
			clamped = 1.0f;
	}

	hud_draw_power_bar(hud_cur_layout->x_8c, hud_cur_layout->y_90,
		clamped, 8, data_8fc2ec, hud_get_powover(), 0);
}

/* FUNCTION: 0x530950 (Oct06 0x5306d0) */
void func_530950(int text, float time, int warn_low)
{
	int mins = 0, secs = 0, cs = 0;
	wchar_t buf[32];

	if (!hud_cur_layout)
		return;

	hud_draw_formatted_texture_graphic(hud_cur_layout->x_30, hud_cur_layout->y_34,
		0.0f, 0, 0.0f, 0.0f, 9, hud_get_pantime(), &hud_col_trans_black, 1);

	hud_queue_text(hud_cur_layout->x_38, hud_cur_layout->y_3c,
		get_text(text), &hud_col_white, 2, 0, 8, 0);

	func_52e0e0(time, &mins, &secs, &cs);
	if (time < 10.0f && warn_low)
		safe_swprintf(buf, 32, L"X>%02d:%02d<.%02d", mins, secs, cs);
	else
		safe_swprintf(buf, 32, L"D>%02d:%02d<.%02d", mins, secs, cs);

	hud_queue_text(hud_cur_layout->x_40, hud_cur_layout->y_44, buf, &hud_col_white, 1, 0, 8, 1);
}

/* FUNCTION: 0x530af0 (Oct06 0x530870) */
void func_530af0(int lap, int number_of_laps)
{
	wchar_t buf[32];

	hud_draw_formatted_texture_graphic(0.0f, 87.0f,
		0.0f, 0, 0.0f, 0.0f, 8, hud_get_pantimer(), &hud_col_trans_black, 0);

	safe_swprintf(buf, 32, L"%s %d/%d", get_text(0x2fc), lap, number_of_laps);
	hud_queue_text(170.0f, 87.0f, buf, &hud_col_white, 2, 0, 9, 0);
}

/* FUNCTION: 0x530b70 (Oct06 0x5308f0) */
void func_530b70(int text_id)
{
	if (!hud_cur_layout)
		return;

	hud_draw_formatted_texture_graphic(hud_cur_layout->x_f0, hud_cur_layout->y_f4,
		0.0f, 0, 0.0f, 0.0f, 10, hud_get_panclip(), &hud_col_trans_black, 0);

	hud_queue_text(hud_cur_layout->x_f8, hud_cur_layout->y_fc,
		get_text(text_id), &hud_col_white, 2, 0, 8, 0);
}

/* FUNCTION: 0x530bd0 (Oct06 0x530950) */
void func_530bd0(float time)
{
	int mins = 0, secs = 0, cs = 0;
	wchar_t buf[32];

	if (!hud_cur_layout)
		return;

	hud_draw_formatted_texture_graphic(hud_cur_layout->x_d0, hud_cur_layout->y_d4,
		0.0f, 0, 0.0f, 0.0f, 8, hud_get_pantarg(), &hud_col_trans_black, 1);

	hud_queue_text(hud_cur_layout->x_d8, hud_cur_layout->y_dc,
		get_text(0x310), &hud_col_white, 2, 0, 9, 0);

	func_52e0e0(time, &mins, &secs, &cs);
	safe_swprintf(buf, 32, L"D>%02d:%02d<.%02d", mins, secs, cs);

	hud_queue_text(hud_cur_layout->x_e0, hud_cur_layout->y_e4, buf, &hud_col_white, 1, 0, 9, 1);
}

/* FUNCTION: 0x530ca0 (Oct06 0x530a20) */
void func_530ca0(int number_of_cars)
{
	wchar_t buf[32];

	if (!hud_cur_layout)
		return;

	hud_draw_formatted_texture_graphic(hud_cur_layout->x_68, hud_cur_layout->y_6c,
		0.0f, 0, 0.0f, 0.0f, 8, hud_get_panbst(), &hud_col_trans_black, 0);

	hud_queue_text(115.0f, hud_cur_layout->y_6c + 3.0f,
		get_text(0x323), &hud_col_white, 2, 0, 9, 0);

	hud_queue_text(115.0f, hud_cur_layout->y_6c + 18.0f,
		get_text(0x324), &hud_col_white, 2, 0, 9, 0);

	safe_swprintf(buf, 32, L"D>%d", number_of_cars);
	hud_queue_text(115.0f, hud_cur_layout->y_6c + 37.0f, buf, &hud_col_white, 2, 0, 9, 1);
}

/* FUNCTION: 0x530e10 (Oct06 0x530b90) */
void FUN_00530e10(int player, int position)
{
	wchar_t buf[32];
	int suffix_id;
	float x1, y1, x2, y2, tx, ty;

	safe_swprintf(buf, 32, L"%s - %d", get_text(0x201), position);

	if (position == 1)
		suffix_id = 0x2cd;
	else if (position == 2)
		suffix_id = 0x2cb;
	else if (position == 3)
		suffix_id = 0x2cc;
	else
		suffix_id = 0x2ce;
	safe_wcscat(buf, 32, get_text(suffix_id));

	if (hud_is_widescreen())
	{
		y1 = 230.0f;
		y2 = 250.0f;
		ty = 240.0f;
		if (player == 0)
		{
			x1 = 0.0f;
			x2 = 320.0f;
			tx = 160.0f;
		}
		else
		{
			x1 = 320.0f;
			x2 = 640.0f;
			tx = 480.0f;
		}
	}
	else
	{
		x1 = 0.0f;
		x2 = 640.0f;
		tx = 320.0f;
		if (player == 0)
		{
			y1 = 110.0f;
			y2 = 130.0f;
			ty = 120.0f;
		}
		else
		{
			y1 = 350.0f;
			y2 = 370.0f;
			ty = 360.0f;
		}
	}

	hud_queue_text(tx, ty, buf, &hud_col_white, 3, 0, 4, 0);
	hud_draw_rect(x1, y1, x2, y2, hud_col_trans_black);
}

/* FUNCTION: 0x530f70 (Oct06 0x530cf0) — Elimination car list (left side) */
void func_530f70(ENTITY **cars, int number_of_cars)
{
	HUD_GRAPHIC *panclip = hud_get_panclip();
	int elim_start;
	float base_x, text_x;
	int i;

	if (!hud_cur_layout || !cars || number_of_cars <= 0)
		return;

	elim_start = (number_of_cars > 2) ? (number_of_cars - 2) : (number_of_cars - 1);
	base_x = hud_cur_layout->x_94;
	text_x = hud_cur_layout->x_9c;

	for (i = 0; i < number_of_cars; i++)
	{
		CAR_ENTITY *car_data = (CAR_ENTITY *)cars[i]->data;
		DATABASE_CAR *db_car = (DATABASE_CAR *)car_data->data_208;
		float slide_x = -panclip->virtual_width - (float)i * (panclip->virtual_width * 0.16667f);
		float pan_y = hud_cur_layout->y_98 + (float)i * 17.0f;
		float txt_y = hud_cur_layout->y_a0 + (float)i * 17.0f;
		HUD_ANIM_ITEM *pan;
		HUD_ANIM_ITEM *txt;

		pan = hud_anim_create_graphic(base_x, pan_y, panclip, hud_col_trans_black, 10, 0.33333f);
		hud_anim_set_move_by(pan, slide_x, 0.0f);
		hud_anim_set_fade(pan, 0, 0);
		hud_anim_set_widescreen_scale(pan, 0);
		if (i == 0)
			hud_anim_set_sfx(pan, 0xe);

		txt = hud_anim_create_text(text_x, txt_y, get_text(db_car->short_text_enum),
			2, hud_col_white, 8, 0.33333f);
		hud_anim_set_move_by(txt, slide_x + hud_cur_layout->x_9c, 0.0f);
		hud_anim_set_fade(txt, 0, 0);
		hud_anim_set_widescreen_scale(txt, 0);

		pan = hud_anim_chain(pan, 3.0f);
		if (i >= elim_start)
			hud_anim_set_flash(pan, data_8fc2ec, hud_col_yellow);

		txt = hud_anim_chain(txt, 3.0f);
		if (i >= elim_start && txt)
			txt->colour = hud_col_black;

		if (i < elim_start)
		{
			pan = hud_anim_chain(pan, 2.0f);
			hud_anim_set_fade(pan, 0, 1);
			if (i == 0)
				hud_anim_set_sfx(pan, 0xe);

			txt = hud_anim_chain(txt, 2.0f);
			hud_anim_set_fade(txt, 0, 1);
		}
		else
		{
			pan = hud_anim_chain(pan, 0.25f);
			hud_anim_set_move_by(pan, panclip->virtual_width, 0.0f);
			if (pan)
				pan->x = -panclip->virtual_width;

			txt = hud_anim_chain(txt, 0.25f);
			hud_anim_set_move_by(txt, panclip->virtual_width, 0.0f);
			if (txt)
			{
				txt->colour = hud_col_white;
				txt->x = text_x - panclip->virtual_width;
			}
		}
	}
}

/* FUNCTION: 0x5311d0 (Oct06 0x530f50) — Elimination car list (right side) */
void func_5311d0(ENTITY **cars, int number_of_cars)
{
	HUD_GRAPHIC *panclip = hud_get_panclip();
	int elim_start;
	int i;

	if (!hud_cur_layout || !cars || number_of_cars <= 0)
		return;

	elim_start = (number_of_cars > 2) ? (number_of_cars - 2) : (number_of_cars - 1);

	for (i = 0; i < number_of_cars; i++)
	{
		CAR_ENTITY *car_data = (CAR_ENTITY *)cars[i]->data;
		DATABASE_CAR *db_car = (DATABASE_CAR *)car_data->data_208;
		float slide_x = panclip->virtual_width + (float)i * (panclip->virtual_width * 0.16667f);
		float pan_y = hud_cur_layout->y_98 + (float)i * 17.0f;
		float txt_y = hud_cur_layout->y_a0 + (float)i * 17.0f;
		HUD_ANIM_ITEM *pan;
		HUD_ANIM_ITEM *txt;

		pan = hud_anim_create_graphic(640.0f, pan_y, panclip, hud_col_trans_black, 9, 0.33333f);
		hud_anim_set_move_by(pan, slide_x, 0.0f);
		hud_anim_set_fade(pan, 0, 0);
		hud_anim_set_widescreen_scale(pan, 0);
		if (i == 0)
			hud_anim_set_sfx(pan, 0xe);

		txt = hud_anim_create_text(604.0f, txt_y, get_text(db_car->short_text_enum),
			2, hud_col_white, 9, 0.33333f);
		hud_anim_set_move_by(txt, slide_x + 36.0f, 0.0f);
		hud_anim_set_fade(txt, 0, 0);
		hud_anim_set_widescreen_scale(txt, 0);

		pan = hud_anim_chain(pan, 3.0f);
		if (i >= elim_start)
			hud_anim_set_flash(pan, data_8fc2ec, hud_col_yellow);

		txt = hud_anim_chain(txt, 3.0f);
		if (i >= elim_start && txt)
			txt->colour = hud_col_black;

		if (i < elim_start)
		{
			pan = hud_anim_chain(pan, 2.0f);
			hud_anim_set_fade(pan, 0, 1);
			if (i == 0)
				hud_anim_set_sfx(pan, 0xe);

			txt = hud_anim_chain(txt, 2.0f);
			hud_anim_set_fade(txt, 0, 1);
		}
		else
		{
			pan = hud_anim_chain(pan, 0.25f);
			hud_anim_set_move_by(pan, -panclip->virtual_width, 0.0f);
			if (pan)
				pan->x = 640.0f + panclip->virtual_width;

			txt = hud_anim_chain(txt, 0.25f);
			hud_anim_set_move_by(txt, -panclip->virtual_width, 0.0f);
			if (txt)
			{
				txt->colour = hud_col_white;
				txt->x = 604.0f + panclip->virtual_width;
			}
		}
	}
}

/* FUNCTION: 0x531430 (Oct06 0x5311b0) — Duel starting grid slide-in */
void func_531430(ENTITY **cars, int number_of_cars)
{
	HUD_GRAPHIC *panclip = hud_get_panclip();
	int i;

	if (!hud_cur_layout || !cars || number_of_cars <= 0)
		return;

	for (i = 0; i < number_of_cars; i++)
	{
		CAR_ENTITY *car_data = (CAR_ENTITY *)cars[i]->data;
		DATABASE_CAR *db_car = (DATABASE_CAR *)car_data->data_208;
		float start_x = -panclip->virtual_width - (float)i * (panclip->virtual_width * 0.16667f);
		float pan_y = hud_cur_layout->y_98 + (float)i * 17.0f;
		float txt_y = hud_cur_layout->y_a0 + (float)i * 17.0f;
		HUD_ANIM_ITEM *pan;
		HUD_ANIM_ITEM *txt;

		pan = hud_anim_create_graphic(start_x, pan_y, panclip, hud_col_trans_black, 10, 0.33333f);
		hud_anim_set_move_to(pan, -start_x, 0.0f);
		hud_anim_set_fade(pan, 0, 0);
		hud_anim_set_widescreen_scale(pan, 0);
		if (i == 0)
		{
			hud_anim_set_sfx(pan, 0xe);
			hud_anim_set_speech(pan, (number_of_cars > 2) ? 0x4f : 0x4e, 0);
		}

		txt = hud_anim_create_text(start_x + hud_cur_layout->x_9c, txt_y,
			get_text(db_car->short_text_enum), 2, hud_col_white, 8, 0.33333f);
		hud_anim_set_move_to(txt, -start_x, 0.0f);
		hud_anim_set_fade(txt, 0, 0);
		hud_anim_set_widescreen_scale(txt, 0);

		pan = hud_anim_chain(pan, 3.0f);
		if (i > 0)
			hud_anim_set_flash(pan, data_8fc2ec, hud_col_yellow);

		txt = hud_anim_chain(txt, 3.0f);
		if (i > 0 && txt)
			txt->colour = hud_col_black;

		if (i == 0)
		{
			pan = hud_anim_chain(pan, 0.25f);
			hud_anim_set_sfx(pan, 0xe);
			txt = hud_anim_chain(txt, 0.25f);
		}
		else
		{
			pan = hud_anim_chain(pan, 0.25f);
			hud_anim_set_move_to(pan, -panclip->virtual_width, 0.0f);

			txt = hud_anim_chain(txt, 0.25f);
			hud_anim_set_move_to(txt, -panclip->virtual_width, 0.0f);
			if (txt)
				txt->colour = hud_col_white;
		}

		if (i == 0)
		{
			float drop_y = (float)number_of_cars * 17.0f;

			pan = hud_anim_chain(pan, 0.25f);
			hud_anim_set_move_to(pan, 0.0f, drop_y);
			hud_anim_set_callback(pan, show_duel_opponents);

			txt = hud_anim_chain(txt, 0.25f);
			hud_anim_set_move_to(txt, 0.0f, drop_y);

			pan = hud_anim_chain(pan, 3.33333f);
			hud_anim_set_fade(pan, 0, 1);

			txt = hud_anim_chain(txt, 3.33333f);
			hud_anim_set_fade(txt, 0, 1);
		}
		else
		{
			(void)hud_anim_chain(pan, 0.25f);
			(void)hud_anim_chain(txt, 0.25f);
		}
	}
}

/* FUNCTION: 0x531730 (Oct06 0x5314b0) — Duel opponents slide-in */
void func_531730(ENTITY **cars, int number_of_cars)
{
	HUD_GRAPHIC *panclip = hud_get_panclip();
	int i;

	if (!hud_cur_layout || !cars || number_of_cars <= 0)
		return;

	for (i = 0; i < number_of_cars; i++)
	{
		CAR_ENTITY *car_data = (CAR_ENTITY *)cars[i]->data;
		DATABASE_CAR *db_car = (DATABASE_CAR *)car_data->data_208;
		float start_x = -panclip->virtual_width - (float)i * (panclip->virtual_width * 0.16667f);
		float pan_y = hud_cur_layout->y_98 + (float)i * 17.0f;
		float txt_y = hud_cur_layout->y_a0 + (float)i * 17.0f;
		HUD_ANIM_ITEM *pan;
		HUD_ANIM_ITEM *txt;

		pan = hud_anim_create_graphic(start_x, pan_y, panclip, hud_col_trans_black, 10, 0.33333f);
		hud_anim_set_move_to(pan, -start_x, 0.0f);
		hud_anim_set_fade(pan, 0, 0);
		hud_anim_set_widescreen_scale(pan, 0);
		if (i == 0)
		{
			hud_anim_set_sfx(pan, 0xe);
			hud_anim_set_speech(pan, 0x4d, 0);
		}

		txt = hud_anim_create_text(start_x + hud_cur_layout->x_9c, txt_y,
			get_text(db_car->short_text_enum), 2, hud_col_white, 8, 0.33333f);
		hud_anim_set_move_to(txt, -start_x, 0.0f);
		hud_anim_set_fade(txt, 0, 0);
		hud_anim_set_widescreen_scale(txt, 0);

		pan = hud_anim_chain(pan, 3.0f);
		hud_anim_set_flash(pan, data_8fc30c, hud_col_yellow);
		hud_anim_set_fade(pan, 0, 1);

		txt = hud_anim_chain(txt, 3.0f);
		if (txt)
			txt->colour = hud_col_black;
		hud_anim_set_fade(txt, 0, 1);
	}
}

/* FUNCTION: 0x5318f0 (Oct06 0x531670) — 3-2-1-GO! race countdown */
void func_5318f0(void)
{
	static const int countdown_speech[4] = { 0x66, 0x67, 0x69, 0x68 };
	HUD_GRAPHIC *start_lights = hud_get_start_lights();
	HUD_ANIM_ITEM *cur = NULL;
	int step;

	load_application_countdown_speech();

	for (step = 3; step >= 0; step--)
	{
		if (step == 3)
		{
			cur = hud_anim_create_graphic(320.0f, 260.0f, &start_lights[3], hud_col_yellow, 1, 0.15f);
		}
		else
		{
			cur = hud_anim_chain(cur, 0.15f);
			hud_anim_set_graphic(cur, &start_lights[step]);
			hud_anim_set_pos(cur, 320.0f, 260.0f);
		}

		hud_anim_set_move_by(cur, 0.0f, -300.0f);
		hud_anim_set_fade(cur, 0, 0);
		hud_anim_set_speech(cur, countdown_speech[step], 1);

		cur = hud_anim_chain(cur, 0.05f);
		hud_anim_set_pos(cur, 320.0f, 290.0f);
		hud_anim_set_scale(cur, 2, 1.0f, -0.75f);
		hud_anim_set_move_by(cur, 0.0f, -30.0f);
		hud_anim_set_sfx(cur, 6);

		cur = hud_anim_chain(cur, 0.05f);
		hud_anim_set_pos(cur, 320.0f, 260.0f);
		hud_anim_set_scale(cur, 2, 0.25f, 1.0f);
		hud_anim_set_move_by(cur, 0.0f, 30.0f);
		hud_anim_set_sfx(cur, (step == 0) ? 7 : 6);
		if (step == 0)
			hud_anim_set_callback(cur, release_session_cars);

		cur = hud_anim_chain(cur, 0.05f);
		hud_anim_set_pos(cur, 320.0f, 260.0f);
		hud_anim_set_scale(cur, 2, 1.25f, -0.25f);

		cur = hud_anim_chain(cur, 0.6f);
		hud_anim_set_fade(cur, 0, 1);
	}
}

/* FUNCTION: 0x531df0 (Oct06 0x531b70) — Bonus banner drop-down */
void func_531df0(wchar_t *text, void (*callback)(void))
{
	HUD_ANIM_ITEM *pan;
	HUD_ANIM_ITEM *txt;

	pan = hud_anim_create_graphic(320.0f, 105.0f, hud_get_bonpan(), hud_col_trans_black, 1, 0.33333f);
	hud_anim_set_move_by(pan, 0.0f, -105.0f);
	hud_anim_set_fade(pan, 0, 0);
	hud_anim_set_widescreen_scale(pan, 0);

	txt = hud_anim_create_text(320.0f, 60.0f, text, 3, hud_col_white, 4, 0.33333f);
	hud_anim_set_move_by(txt, 0.0f, -105.0f);
	hud_anim_set_fade(txt, 0, 0);

	pan = hud_anim_chain(pan, 0.1f);
	hud_anim_set_pos(pan, 320.0f, 95.0f);
	hud_anim_set_move_by(pan, 0.0f, 10.0f);
	hud_anim_set_callback(pan, callback);

	txt = hud_anim_chain(txt, 0.1f);
	hud_anim_set_pos(txt, 320.0f, 50.0f);
	hud_anim_set_move_by(txt, 0.0f, 10.0f);

	pan = hud_anim_chain(pan, 5.0f);
	txt = hud_anim_chain(txt, 5.0f);
	hud_anim_set_flash(txt, hud_col_white, hud_col_yellow);

	pan = hud_anim_chain(pan, 0.1f);
	hud_anim_set_pos(pan, 320.0f, 105.0f);
	hud_anim_set_move_by(pan, 0.0f, -10.0f);

	txt = hud_anim_chain(txt, 0.1f);
	hud_anim_set_pos(txt, 320.0f, 60.0f);
	hud_anim_set_move_by(txt, 0.0f, -10.0f);

	pan = hud_anim_chain(pan, 0.33f);
	hud_anim_set_pos(pan, 320.0f, 0.0f);
	hud_anim_set_move_by(pan, 0.0f, 105.0f);

	txt = hud_anim_chain(txt, 0.33f);
	hud_anim_set_pos(txt, 320.0f, -45.0f);
	hud_anim_set_move_by(txt, 0.0f, 105.0f);
}

/* FUNCTION: 0x531fb0 (Oct06 0x531d30) — Overtake +5 sec bonus text */
void func_531fb0(void)
{
	wchar_t buf[64];

	(void)hud_anim_create_text(320.0f, 70.0f, get_text(0x321), 2, hud_col_cyan_blue, 4, 5.0f);

	safe_swprintf(buf, 64, L"+%d ", 5);
	safe_wcscat(buf, 64, get_text(0x322));
	(void)hud_anim_create_text(320.0f, 85.0f, buf, 2, hud_col_white, 4, 5.0f);
}

/* FUNCTION: 0x532050 (Oct06 0x531dd0) — Driving Skills +3 sec bonus text */
void func_532050(void)
{
	wchar_t buf[64];

	(void)hud_anim_create_text(320.0f, 70.0f, get_text(0x32b), 2, hud_col_cyan_blue, 4, 5.0f);

	safe_swprintf(buf, 64, L"+%d ", 3);
	safe_wcscat(buf, 64, get_text(0x322));
	(void)hud_anim_create_text(320.0f, 85.0f, buf, 2, hud_col_white, 4, 5.0f);
}

/* FUNCTION: 0x5320f0 (Oct06 0x531e70) — Single-line center popup banner */
void func_5320f0(wchar_t *text)
{
	HUD_GRAPHIC *colpan = hud_get_colpan();
	float scale_x = 1.0f;
	float text_w;
	float px, py_pan, py_txt;
	int gameplay_type;
	HUD_ANIM_ITEM *pan;
	HUD_ANIM_ITEM *txt;

	if (!hud_cur_layout)
		return;

	set_font_type(2);
	text_w = get_font_string_length(text);
	if (colpan->width > 0.0f)
		scale_x = text_w / (colpan->width * 0.78f) + 0.05f;

	px = hud_cur_layout->x_a4;
	py_pan = hud_cur_layout->y_a8;
	py_txt = hud_cur_layout->y_ac;

	gameplay_type = func_49c5a0();
	if (gameplay_type == 6 || gameplay_type == 8)
	{
		py_pan += 50.0f;
		py_txt += 50.0f;
	}

	/* Grow in (0.25s) */
	pan = hud_anim_create_graphic(px, py_pan, colpan, hud_col_trans_black, 4, 0.25f);
	hud_anim_set_scale(pan, 1, 0.0f, scale_x);
	hud_anim_set_scale(pan, 2, 0.0f, 1.0f);
	hud_anim_set_fade(pan, 1, 0);
	hud_anim_set_widescreen_scale(pan, 0);

	txt = hud_anim_create_text(px, py_txt, text, 2, hud_col_white, 4, 0.25f);
	hud_anim_set_scale(txt, 3, 0.0f, 1.0f);
	hud_anim_set_fade(txt, 1, 0);

	/* Hold (1.5s) */
	pan = hud_anim_chain(pan, 1.5f);
	hud_anim_set_scale(pan, 1, scale_x, 0.0f);
	hud_anim_set_scale(pan, 2, 1.0f, 0.0f);
	hud_anim_set_fade(pan, 0, 0);

	txt = hud_anim_chain(txt, 1.5f);
	hud_anim_set_fade(txt, 0, 0);

	/* Shrink out (0.25s) */
	pan = hud_anim_chain(pan, 0.25f);
	hud_anim_set_scale(pan, 1, scale_x, -scale_x);
	hud_anim_set_scale(pan, 2, 1.0f, -1.0f);
	hud_anim_set_fade(pan, 0, 1);

	txt = hud_anim_chain(txt, 0.25f);
	hud_anim_set_scale(txt, 3, 1.0f, -1.0f);
	hud_anim_set_fade(txt, 0, 1);
}

/* FUNCTION: 0x532310 (Oct06 0x532090) — Two-line center popup banner */
void func_532310(wchar_t *line1, wchar_t *line2)
{
	HUD_GRAPHIC *colpan = hud_get_colpan();
	float scale_x = 1.0f;
	float scale_y = 1.5f;
	float w1, w2, max_w;
	float px, py_pan, py_txt;
	HUD_ANIM_ITEM *pan;
	HUD_ANIM_ITEM *txt1;
	HUD_ANIM_ITEM *txt2;

	if (!hud_cur_layout)
		return;

	set_font_type(2);
	w1 = get_font_string_length(line1);
	w2 = get_font_string_length(line2);
	max_w = (w2 >= w1) ? w2 : w1;

	if (colpan->width > 0.0f)
		scale_x = max_w / (colpan->width * 0.78f) + 0.05f;

	px = hud_cur_layout->x_a4;
	py_pan = hud_cur_layout->y_a8;
	py_txt = hud_cur_layout->y_ac;

	if (func_49c5a0() == 6)
	{
		py_pan += 60.0f;
		py_txt += 60.0f;
	}

	/* Grow in (0.25s) */
	pan = hud_anim_create_graphic(px, py_pan, colpan, hud_col_trans_black, 4, 0.25f);
	hud_anim_set_scale(pan, 1, 0.0f, scale_x);
	hud_anim_set_scale(pan, 2, 0.0f, scale_y);
	hud_anim_set_fade(pan, 1, 0);
	hud_anim_set_widescreen_scale(pan, 0);

	txt1 = hud_anim_create_text(px, py_txt, line1, 2, hud_col_white, 1, 0.25f);
	hud_anim_set_scale(txt1, 3, 0.0f, 1.0f);
	hud_anim_set_fade(txt1, 1, 0);

	txt2 = hud_anim_create_text(px, py_txt, line2, 2, hud_col_white, 7, 0.25f);
	hud_anim_set_scale(txt2, 3, 0.0f, 1.0f);
	hud_anim_set_fade(txt2, 1, 0);

	/* Hold (1.5s) */
	pan = hud_anim_chain(pan, 1.5f);
	hud_anim_set_scale(pan, 1, scale_x, 0.0f);
	hud_anim_set_scale(pan, 2, scale_y, 0.0f);
	hud_anim_set_fade(pan, 0, 0);

	txt1 = hud_anim_chain(txt1, 1.5f);
	hud_anim_set_fade(txt1, 0, 0);

	txt2 = hud_anim_chain(txt2, 1.5f);
	hud_anim_set_fade(txt2, 0, 0);

	/* Shrink out (0.25s) */
	pan = hud_anim_chain(pan, 0.25f);
	hud_anim_set_scale(pan, 1, scale_x, -scale_x);
	hud_anim_set_scale(pan, 2, scale_y, -scale_y);
	hud_anim_set_fade(pan, 0, 1);

	txt1 = hud_anim_chain(txt1, 0.25f);
	hud_anim_set_scale(txt1, 3, 1.0f, -1.0f);
	hud_anim_set_fade(txt1, 0, 1);

	txt2 = hud_anim_chain(txt2, 0.25f);
	hud_anim_set_scale(txt2, 3, 1.0f, -1.0f);
	hud_anim_set_fade(txt2, 0, 1);
}
