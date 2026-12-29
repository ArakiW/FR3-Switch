/* \fr3\source\overlay\hud.c: In-race HUD state, graphics, dials, numerals,
 * animated HUD items, wrong-way indicator, power bar, and stunt trackers.
 * Decompiled from docs/disasm/561_hud.asm (Dec20 0x0052ae90..0x0052f5a1)
 * into clean, LP64-safe C11 for Nintendo Switch (AArch64).
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <wchar.h>

#include <debug.h>
#include <entity.h>
#include <ent_data.h>
#include <fontsys.h>
#include <fpu.h>
#include <gamepool.h>
struct DATABASE_CAR_STRUCT;
#include <gd_funcs.h>
#include <matrix.h>
#include <clip.h>
#include <rgb.h>
#include <safemem.h>
#include <safestr.h>
#include <screen.h>
#include <translat.h>
#include <ui_sys.h>
#include <vector.h>
#include <vertex.h>
#include <bonusicn.h>
#include <game.h>
#include <snd_init.h>
#include <as_spch.h>
#include "../platform/fr3_switch_cfg.h"

#define HUD_POOL_ID             0x3d
#define HUD_MAX_TEXT_QUEUE      32
#define HUD_ANIM_POOL_SIZE      80
#define HUD_NUM_SPEEDO_DIALS    6
#define HUD_NUM_DIGITS          10
#define HUD_NUM_START_LIGHTS    4
#define HUD_NUM_FONTS           6
#define HUD_NUM_PLAYERS         2
#define HUD_WIDESCREEN_ASPECT   1.77777f
#define HUD_STANDARD_ASPECT     1.33333f
#define HUD_FEET_PER_METRE      3.28084f
#define HUD_KPH_PER_MPH         1.609344f
#define HUD_PI                  3.1415927f

#define DATABASE_NAME_LENGTH    20
#define CAR_NAME_LENGTH         32
#define CAR_FILENAME_LENGTH     16
#define LIVERY_NAME_LENGTH      16
#define MAX_CAR_LIVERIES        13
#define NUMBER_OF_TORQUE_VALUES 18
#define NUM_WHEELS              4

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

/* Canonical LP64 TRACK_DATA prefix (matches tools/lp64_unify.py & fr3_ai_track.c) */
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
_Static_assert(__builtin_offsetof(TRACK_DATA, tangents) == 0x08, "LP64 offset mismatch: TRACK_DATA.tangents");
_Static_assert(__builtin_offsetof(TRACK_DATA, interpolants) == 0x28, "LP64 offset mismatch: TRACK_DATA.interpolants");
_Static_assert(__builtin_offsetof(TRACK_DATA, widths) == 0x30, "LP64 offset mismatch: TRACK_DATA.widths");
_Static_assert(__builtin_offsetof(TRACK_DATA, number_of_vertices) == 0xac, "LP64 offset mismatch: TRACK_DATA.number_of_vertices");
_Static_assert(sizeof(TRACK_DATA) == 0xb0, "LP64 sizeof mismatch: TRACK_DATA");

/* Canonical LP64 RIGID_BODY / CAR_PHYSICS (matches phy_dbg.c & model.c) */
typedef struct CAR_PHYSICS_STRUCT
{
	signed char index;
	unsigned char type;
	unsigned char active_flag;
	char data_3;
	unsigned char inertial_mass_type;
	unsigned char number_of_wheels;
	unsigned char collided_count;
	unsigned char next_free_force;
	char *name;
	ENTITY *en;
	float mass;
	float inverse_mass;
	float energy;
	float heading;
	int collision_type;
	char _lp64_pad_2c[0x14];
	void *body_data;
	VECTOR *velocity;
	VECTOR *position;
	VIEWPOINT *attitude;
	char _lp64_tail_pad[0x88];
} CAR_PHYSICS;
_Static_assert(__builtin_offsetof(CAR_PHYSICS, en) == 0x10, "LP64 offset mismatch: CAR_PHYSICS.en");
_Static_assert(__builtin_offsetof(CAR_PHYSICS, collision_type) == 0x28, "LP64 offset mismatch: CAR_PHYSICS.collision_type");
_Static_assert(__builtin_offsetof(CAR_PHYSICS, velocity) == 0x48, "LP64 offset mismatch: CAR_PHYSICS.velocity");
_Static_assert(__builtin_offsetof(CAR_PHYSICS, position) == 0x50, "LP64 offset mismatch: CAR_PHYSICS.position");
_Static_assert(__builtin_offsetof(CAR_PHYSICS, attitude) == 0x58, "LP64 offset mismatch: CAR_PHYSICS.attitude");
_Static_assert(sizeof(CAR_PHYSICS) == 0xe8, "LP64 sizeof mismatch: CAR_PHYSICS");

/* Canonical LP64 CAR_MODEL (matches model.c, with HUD stunt trackers inside _lp64_pad_0) */
typedef struct
{
	CAR_PHYSICS *physics;
	int inputs;
	int simulation_mode;
	unsigned char accelerator_and_brake_reversed;
	unsigned char quantized_accelerator_position;
	unsigned char quantized_brake_position;
	unsigned char quantized_hand_brake_position;
	unsigned char quantized_clutch_position;
	signed char gear;
	signed char clutch_disabled;
	signed char quantized_steering_position;
	float digital_accelerator_max;
	float digital_brake_max;
	float combined_accelerator_brake_position;
	float digital_accelerator_position;
	float digital_brake_position;
	float seperate_accelerator_position;
	float seperate_brake_position;
	float accelerator_position;
	float brake_position;
	float hand_brake_position;
	float clutch_position;
	float raw_steering_position;
	float steering_position;
	float steering_return;
	float steering_max;
	int super_start_type;
	float reset_timer;
	float turbo_rpm;
	float delta_turbo_pressure;
	float turbo_pressure;
	float fuel_pipe;
	float fuel_flow;
	float air_flow;
	float mixture;
	float nitro;
	float multiplayer_catchup;
	float super_start_strength;
	float super_start_timer;
	float last_flywheel_rpm;
	float flywheel_power;
	float flywheel_rpm;
	float flywheel_angle;
	float engine_load;
	float clutch_resistance;
	float clutch_power;
	float clutch_rpm;
	float gearbox_resistance;
	float gearbox_power;
	float gearbox_rpm;
	float gearbox_current_gearing;
	float gear_change_timer;
	float brake_resistance;
	float braking_force[NUM_WHEELS];
	float wheel_heading;
	float wheel_resistance;
	float wheel_torque[NUM_WHEELS];
	float speed;
	float slip_streaming_effect;
	VECTOR drag_vector;
	unsigned char ignition;
	unsigned char slide : 1;
	unsigned char slide_fast : 1;
	unsigned char anti_wheelspin : 1;
	unsigned char anti_wheelskid : 1;
	float feedback_force;
	void *object_fader;
	struct
	{
		unsigned char flags : 4;
	} unknown_108;
	/* Stunt tracking state owned exclusively by hud.c (fits inside model.c _lp64_pad_0[0x43]) */
	float drift_distance;
	float best_drift_distance;
	float last_drift_distance;
	float drift_display_timer;
	float wheelspin_time;
	float best_wheelspin_time;
	float last_wheelspin_time;
	float wheelspin_display_timer;
	float air_distance;
	float best_air_distance;
	float last_air_distance;
	float air_display_timer;
	char _lp64_pad_144[0x10];
	float performance_tuning_values[3];
	float average_speed;
	int average_speed_count;
} CAR_MODEL;
_Static_assert(__builtin_offsetof(CAR_MODEL, physics) == 0x0, "LP64 offset mismatch: CAR_MODEL.physics");
_Static_assert(__builtin_offsetof(CAR_MODEL, gear) == 0x15, "LP64 offset mismatch: CAR_MODEL.gear");
_Static_assert(__builtin_offsetof(CAR_MODEL, accelerator_position) == 0x34, "LP64 offset mismatch: CAR_MODEL.accelerator_position");
_Static_assert(__builtin_offsetof(CAR_MODEL, flywheel_rpm) == 0x90, "LP64 offset mismatch: CAR_MODEL.flywheel_rpm");
_Static_assert(__builtin_offsetof(CAR_MODEL, speed) == 0xe8, "LP64 offset mismatch: CAR_MODEL.speed");
_Static_assert(__builtin_offsetof(CAR_MODEL, ignition) == 0x100, "LP64 offset mismatch: CAR_MODEL.ignition");
_Static_assert(__builtin_offsetof(CAR_MODEL, object_fader) == 0x108, "LP64 offset mismatch: CAR_MODEL.object_fader");
_Static_assert(__builtin_offsetof(CAR_MODEL, unknown_108) == 0x110, "LP64 offset mismatch: CAR_MODEL.unknown_108");
_Static_assert(__builtin_offsetof(CAR_MODEL, drift_distance) == 0x114, "LP64 offset mismatch: CAR_MODEL.drift_distance");
_Static_assert(__builtin_offsetof(CAR_MODEL, performance_tuning_values) == 0x154, "LP64 offset mismatch: CAR_MODEL.performance_tuning_values");
_Static_assert(sizeof(CAR_MODEL) == 0x168, "LP64 sizeof mismatch: CAR_MODEL");

/* Canonical DATABASE_ENGINE & DATABASE_CAR prefixes (exact match to car_parts.h & db_car.h) */
typedef struct DATABASE_ENGINE_STRUCT
{
	char name[DATABASE_NAME_LENGTH];
	char location_type;
	struct DATABASE_ENGINE_STRUCT *inherit_engine;
	float fuel_cutoff;
	float engine_braking;
	float torque_modifier;
	float roughness;
	float peak_power_rpm;
	float max_rpm;
	float capacity;
	float tickover_rpm;
	float torque_array[NUMBER_OF_TORQUE_VALUES];
} DATABASE_ENGINE;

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
	int car_group_type;
	int time_car_group_type;
	int challenge_theme_type;
	int speech_type;
	float approximate_top_speed;
	float ai_lateral_grip_modifier;
	float camera_collision_sphere_radius;
	float performance[8];
	short model_year;
	void *body;
	void *brake;
	void *setup;
	void *sound;
	void *control;
	DATABASE_ENGINE *engine;
	void *gearbox;
	int unknown;
	void *front_tyre;
	void *back_tyre;
} DATABASE_CAR;

/* =========================================================================
 * HUD Graphic, Text Queue, and Animated Item Structures
 * ========================================================================= */

/* Matches OVERLAY_GRAPHIC (include/bonusicn.h): graphic pointer at offset 0 */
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
_Static_assert(__builtin_offsetof(HUD_GRAPHIC, graphic) == 0, "HUD_GRAPHIC.graphic must be at offset 0");

typedef struct
{
	int is_numeral;
	int font;
	int render_mode;
	float x;
	float y;
	wchar_t text[64];
	RGB_COLOUR colour;
	int justification;
} HUD_TEXT_ITEM;

typedef struct
{
	int flags;          /* bit 0 = scale X, bit 1 = scale Y */
	float y_base;
	float y_delta;
	float x_base;
	float x_delta;
} HUD_ANIM_SCALE;

typedef struct
{
	int font;
	int render_mode;
	wchar_t text[64];
} HUD_ANIM_TEXT;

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
	HUD_ANIM_SCALE *scale;
	HUD_ANIM_TEXT *text_data;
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

typedef struct
{
	int mph_max;
	const char *mph_name;
	int kph_max;
	const char *kph_name;
	int index;
} HUD_SPEEDO_ENTRY;

/* =========================================================================
 * External Engine Declarations
 * ========================================================================= */

extern TRACK_DATA *data_8f9e70;
extern float game_delta_time;

extern int func_49c5a0(void);
extern int func_49c5c0(void);
extern int func_49c610(void);
extern int func_49c660(void);
extern int get_replay_mode(void);
extern float draw_rotated_text(wchar_t *text, float x, float y, int render_mode,
	float rotation_origin_x, float rotation_origin_y, float angle);
extern float get_car_offset_from_centre_line(ENTITY *car);
extern int check_powered_wheels_have_traction(CAR_MODEL *model);
extern int get_car_model_traction_control_enabled(CAR_MODEL *model);
extern int func_528750(float interpolant, int vertex);
extern void func_529960(float interpolant, int vertex, VECTOR *tangent);
extern void initialise_hud_layouts(void);
extern HUD_LAYOUT *get_hud_layout(int split_screen, int vertical_split, int player);

/* Cross-file functions defined in fr3_overlay2.c */
extern void FUN_0052f5b0(float cx, float cy);
extern void FUN_0052f9c0(float cx, float cy);
extern void FUN_0052fb00(void);
extern void FUN_0052fb30(ENTITY *car);
extern void FUN_0052fd70(HUD_LAYOUT *layout);
extern void func_5320f0(wchar_t *text);

/* =========================================================================
 * Weak Rotated Texture-Graphic Renderer (FUN_00421530)
 *
 * fr3_texgraph.c exports func_421370/func_4213b0/func_421490 but does not
 * currently export FUN_00421530 (the rotated quad wrapper around
 * draw_texture_graphic_internal). Defining a weak implementation here using
 * fr3_texgraph.c's exact TEXGRAPH layout lets the speedometer/tachometer
 * needles and rotated HUD animations render with full rotation, while still
 * yielding cleanly if fr3_texgraph.c ever exports a strong FUN_00421530.
 * ========================================================================= */

typedef struct
{
	float u_scale;
	float v_scale;
	void *texture;
} HUD_TEXGRAPH_TILE;

typedef struct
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
	void *collection;
	void *prev;
	void *next;
	void *palette;
	HUD_TEXGRAPH_TILE *tiles;
} HUD_TEXGRAPH_VIEW;

extern int func_418ad0(void);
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

__attribute__((weak))
void FUN_00421530(float x1, float y1, float x2, float y2,
	float rot_x, float rot_y, float angle, float aspect_scale,
	void *graphic, RGB_COLOUR colour)
{
	HUD_TEXGRAPH_VIEW *g = (HUD_TEXGRAPH_VIEW *)graphic;
	float xform[16];
	float s, c, sw, sh, asp, inv_asp;
	float t1[16], s1[16], r[16], s2[16], t2[16];
	float cur_y, tile_step_x, tile_step_y;
	int tile_idx = 0;
	int ty, tx;
	unsigned int diff_u32, spec_u32;

	if (!g || g->state != 4 || !g->tiles || g->img_w <= 0 || g->img_h <= 0)
		return;

	set_d3d_render_state(0x16, 1); /* CULLMODE NONE */

	sw = (float)get_screen_width(main_screen);
	sh = (float)get_screen_height(main_screen);
	asp = (sw != 0.0f) ? ((sh * aspect_scale) / sw) : 1.0f;
	inv_asp = (asp != 0.0f) ? (1.0f / asp) : 1.0f;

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

	x1 -= 0.5f;
	x2 -= 0.5f;
	y1 -= 0.5f;
	y2 -= 0.5f;
	tile_step_x = ((x2 - x1) / (float)g->img_w) * (float)g->tile_w;
	tile_step_y = ((y2 - y1) / (float)g->img_h) * (float)g->tile_h;

	if (g->has_alpha || colour.a != 0xff)
		set_d3d_alpha_fog_zbuffer(1, 0, 0, 0);
	else
		set_d3d_alpha_fog_zbuffer(0, 0, 0, 0);

	set_d3d_texture_stage_state(0, 1, 4);
	set_d3d_texture_stage_state(0, 2, 2);
	set_d3d_texture_stage_state(0, 3, 0);
	set_d3d_texture_stage_state(0, 4, 4);
	set_d3d_texture_stage_state(0, 5, 2);
	set_d3d_texture_stage_state(0, 6, 0);
	set_d3d_texture_stage_state(1, 1, 1);
	set_d3d_texture_stage_state(1, 4, 1);
	set_d3d_render_state(0x0f, 0);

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
			HUD_TEXGRAPH_TILE *tile = &g->tiles[tile_idx];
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

			for (k = 0; k < 4; k++)
				multiply_4d_matrix_vector(&p[k], (VIEWPOINT *)xform, &p[k]);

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

	set_d3d_render_state(0x16, 3); /* CULLMODE CCW */
}

/* =========================================================================
 * Strong Exported & Cross-File HUD Globals
 * ========================================================================= */

/* Strong definitions overriding weak placeholders in fr3_todo_stubs.c */
RGB_COLOUR data_8fc2ec; /* HUD Red   (Oct06 0x8fc2ac -> Dec20 0x8fc2ec) */
RGB_COLOUR data_8fc30c; /* HUD Green (Oct06 0x8fc2cc -> Dec20 0x8fc30c) */

/* Shared HUD palette used by fr3_hud.c and fr3_overlay2.c */
RGB_COLOUR hud_col_yellow;
RGB_COLOUR hud_col_light_grey;
RGB_COLOUR hud_col_black;
RGB_COLOUR hud_col_orange;
RGB_COLOUR hud_col_trans_black;
RGB_COLOUR hud_col_dark_grey;
RGB_COLOUR hud_col_cyan_blue;
RGB_COLOUR hud_col_white;
RGB_COLOUR hud_col_trans_white;
RGB_COLOUR hud_col_blue;

/* =========================================================================
 * Static HUD State & Assets
 * ========================================================================= */

static const HUD_SPEEDO_ENTRY hud_speedo_table[HUD_NUM_SPEEDO_DIALS] =
{
	{  90, "spdn90m",  140, "spdn140k", 1 },
	{ 140, "spdn140m", 240, "spdn240k", 2 },
	{ 160, "spdn160m", 280, "spdn280k", 3 },
	{ 180, "spdn180m", 320, "spdn320k", 4 },
	{ 200, "spdn200m", 320, "spdn320k", 5 },
	{ 240, "spdn240m", 400, "spdn400k", 0 },
};

/* Base collections (lifetime: func_52ae90 .. func_52b0e0) */
static MEMORY_POOL hud_pool;
static void *hud_col_numbers = NULL;
static void *hud_col_generic = NULL;
static void *hud_col_panel = NULL;
static void *hud_col_attract = NULL;

/* Per-race collections (lifetime: func_52b110 .. func_52b9d0) */
static void *hud_col_mph = NULL;
static void *hud_col_kph = NULL;
static void *hud_col_rev = NULL;
static void *hud_col_revm = NULL;

/* Graphics */
static HUD_GRAPHIC hud_digits[HUD_NUM_DIGITS];
static HUD_GRAPHIC hud_gfx_N;
static HUD_GRAPHIC hud_gfx_R;
static HUD_GRAPHIC hud_gfx_colon;
static HUD_GRAPHIC hud_gfx_slash;
static HUD_GRAPHIC hud_gfx_fullstop;
static HUD_GRAPHIC hud_gfx_turnrnd;
static HUD_GRAPHIC hud_gfx_start[HUD_NUM_START_LIGHTS];
static HUD_GRAPHIC hud_gfx_air;
static HUD_GRAPHIC hud_gfx_drift;
static HUD_GRAPHIC hud_gfx_speed;
static HUD_GRAPHIC hud_gfx_wspin;
static HUD_GRAPHIC hud_gfx_tcs;
static HUD_GRAPHIC hud_gfx_abs;
static HUD_GRAPHIC hud_gfx_bonus[2]; /* [0] = minus1, [1] = plus1 */
static HUD_GRAPHIC hud_gfx_panlap;
static HUD_GRAPHIC hud_gfx_boostbit;
static HUD_GRAPHIC hud_gfx_pantime;
static HUD_GRAPHIC hud_gfx_panclip;
static HUD_GRAPHIC hud_gfx_bonpan;
static HUD_GRAPHIC hud_gfx_panbst;
static HUD_GRAPHIC hud_gfx_panbst2;
static HUD_GRAPHIC hud_gfx_pantimer;
static HUD_GRAPHIC hud_gfx_pantarg;
static HUD_GRAPHIC hud_gfx_powover;
static HUD_GRAPHIC hud_gfx_panpos;
static HUD_GRAPHIC hud_gfx_colpan;
static HUD_GRAPHIC hud_gfx_attract_logo;

static HUD_GRAPHIC hud_gfx_needle;
static HUD_GRAPHIC hud_gfx_spd;
static HUD_GRAPHIC hud_gfx_speedo_dials[HUD_NUM_SPEEDO_DIALS];
static HUD_GRAPHIC hud_gfx_revc;
static HUD_GRAPHIC hud_gfx_revcn[6]; /* 4, 6, 7, 8, 9, 10 */
static HUD_GRAPHIC hud_gfx_revb;
static HUD_GRAPHIC hud_gfx_revbn[6]; /* 4, 6, 7, 8, 9, 10 */

/* Screen metrics & dial anchors */
static int hud_screen_w = 640;
static int hud_screen_h = 480;
static float hud_x_offset = 0.0f;
static float hud_scale_x = 1.0f;
static float hud_scale_y = 1.0f;
static float hud_inv_scale_x = 1.0f;
static float hud_inv_scale_y = 1.0f;
static float hud_aspect_adj = 1.0f;
static float hud_aspect = HUD_STANDARD_ASPECT;
static float hud_widescreen_x_scale = 1.0f;
static float hud_font_heights[HUD_NUM_FONTS];

static float hud_revc_x = 627.0f;
static float hud_revc_y = 466.0f;
static float hud_revc_needle_x = 627.0f;
static float hud_revc_needle_y = 350.0f;
static float hud_revb_x = 190.0f;
static float hud_revb_y = 425.0f;
static float hud_revb_needle_x = 190.0f;
static float hud_revb_needle_y = 491.0f;
static float hud_spd_x = 450.0f;
static float hud_spd_y = 425.0f;
static float hud_spd_needle_x = 450.0f;
static float hud_spd_needle_y = 491.0f;

/* Runtime HUD state */
static void (*hud_gamemode_overlay_fn)(ENTITY *car, int player) = NULL;
static int hud_attract_mode = 0;
static int hud_widescreen = 0;
static int hud_splitscreen = 0;
static int hud_enabled = 1;
static int hud_mirror_enabled = 0;
static int hud_player_enabled[HUD_NUM_PLAYERS] = { 1, 1 };
static int hud_num_players = 1;
static int hud_text_count = 0;
static float (*hud_speed_convert_fn)(float mps) = NULL;
static int hud_speed_units = 2;
static int hud_speed_units_text = 0x2b5;
static int hud_last_cam_type[HUD_NUM_PLAYERS] = { 0, 0 };
static int hud_super_start_msg[HUD_NUM_PLAYERS] = { 0, 0 };
static HUD_TEXT_ITEM hud_text_queue[HUD_MAX_TEXT_QUEUE];

/* Animated HUD item pools & active lists */
static HUD_ANIM_ITEM *hud_anim_pool = NULL;
static HUD_ANIM_TEXT *hud_anim_text_pool = NULL;
static HUD_ANIM_SCALE *hud_anim_scale_pool = NULL;
static HUD_ANIM_ITEM *hud_anim_free_list = NULL;
static HUD_ANIM_ITEM *hud_anim_active_text = NULL;
static HUD_ANIM_ITEM *hud_anim_active_gfx = NULL;

/* =========================================================================
 * Forward Declarations (Internal & Cross-File Helpers)
 * ========================================================================= */

static float hud_mps_to_kph(float mps);
static float hud_mps_to_mph(float mps);
static void hud_load_graphic(HUD_GRAPHIC *dst, const char *name, void *collection);
static void hud_free_graphic(HUD_GRAPHIC *g);
static void hud_reset_anim_pools(void);
static void hud_draw_chase_dial(ENTITY *car, CAR_MODEL *model, DATABASE_ENGINE *engine);
static void hud_draw_bumper_dials(ENTITY *car, CAR_MODEL *model, DATABASE_CAR *db_car, DATABASE_ENGINE *engine);
static void hud_draw_split_dial(ENTITY *car, CAR_MODEL *model, DATABASE_ENGINE *engine, HUD_LAYOUT *layout);
static void hud_draw_attract_overlay(void);
static void hud_update_widescreen_scale(void);
static void hud_update_trackmap_pos_for_cam(int player, int cam_type);
static void hud_draw_text_queue(HUD_TEXT_ITEM *items, int count);
static void hud_clear_text_queue(void);
static void hud_draw_text_item(HUD_TEXT_ITEM *item, RGB_COLOUR colour, int render_mode);
static void hud_draw_numerals(HUD_TEXT_ITEM *item);
static void hud_draw_anim_items(int foreground_pass);
static void hud_draw_anim_item(HUD_ANIM_ITEM *item);
static void hud_draw_formatted_text(float x, float y, wchar_t *text, int font, int render_mode,
	int justification, RGB_COLOUR colour, int has_scale, float scale, int has_rot, float angle);
static void hud_set_clip_viewport(float x1, float y1, float x2, float y2);
static void hud_process_super_start(int player);
static void hud_select_revc_dial(HUD_GRAPHIC **out_gfx, float *out_max_rpm, float max_rpm);
static void hud_select_revb_dial(HUD_GRAPHIC **out_gfx, float *out_max_rpm, float max_rpm);
static void hud_select_speedo_dial(HUD_GRAPHIC **out_gfx, float *out_max_speed, DATABASE_CAR *db_car);
static void hud_draw_needle(float x, float y, float value, float max_val,
	float start_angle, float sweep_angle, HUD_GRAPHIC *needle);
static int hud_check_wrong_way(float x, float y, ENTITY *car, HUD_GRAPHIC *icon);
static void hud_draw_trackmap_if_enabled(ENTITY *car);
static void hud_draw_gear(float x, float y, int gear);
static void hud_draw_shadow_box(float x, float y, float height, float width, int justification);
static void hud_update_stunts(CAR_MODEL *model, float x1, float y1, float x2, float y2, float x3, float y3);

/* Forward declarations of public functions called internally */
void func_52da90(int player);
void func_52db40(int speed_units);

/* Cross-file helpers exported to fr3_overlay2.c */
void hud_queue_text(float x, float y, const wchar_t *text, RGB_COLOUR *colour,
	int font, int render_mode, int justification, int is_numeral);
void hud_draw_formatted_texture_graphic(float x, float y, float angle, int scale_flags,
	float scale_x, float scale_y, int justification, HUD_GRAPHIC *gfx,
	RGB_COLOUR *colour, int apply_widescreen);
void hud_draw_power_bar(float x, float y, float fraction, int justification,
	RGB_COLOUR colour, HUD_GRAPHIC *gfx, int index);
void hud_draw_rect(float x1, float y1, float x2, float y2, RGB_COLOUR colour);
float hud_get_scale_x(void);
float hud_get_scale_y(void);
float hud_get_x_offset(void);
int hud_is_widescreen(void);
HUD_GRAPHIC *hud_get_boostbit(void);
HUD_GRAPHIC *hud_get_panlap(void);
HUD_GRAPHIC *hud_get_start_lights(void);
HUD_GRAPHIC *hud_get_panclip(void);
HUD_GRAPHIC *hud_get_pantime(void);
HUD_GRAPHIC *hud_get_panbst(void);
HUD_GRAPHIC *hud_get_panbst2(void);
HUD_GRAPHIC *hud_get_bonpan(void);
HUD_GRAPHIC *hud_get_pantimer(void);
HUD_GRAPHIC *hud_get_pantarg(void);
HUD_GRAPHIC *hud_get_powover(void);
HUD_GRAPHIC *hud_get_panpos(void);
HUD_GRAPHIC *hud_get_colpan(void);
HUD_ANIM_ITEM *hud_anim_create_text(float x, float y, const wchar_t *text, int font,
	RGB_COLOUR colour, int justification, float duration);
HUD_ANIM_ITEM *hud_anim_create_graphic(float x, float y, HUD_GRAPHIC *gfx,
	RGB_COLOUR colour, int justification, float duration);
HUD_ANIM_ITEM *hud_anim_chain(HUD_ANIM_ITEM *prev, float duration);
void hud_anim_set_graphic(HUD_ANIM_ITEM *item, HUD_GRAPHIC *gfx);
void hud_anim_set_pos(HUD_ANIM_ITEM *item, float x, float y);
void hud_anim_set_sfx(HUD_ANIM_ITEM *item, int sfx_id);
void hud_anim_set_speech(HUD_ANIM_ITEM *item, int speech_id, int always);
void hud_anim_set_callback(HUD_ANIM_ITEM *item, void (*cb)(void));
void hud_anim_set_move_by(HUD_ANIM_ITEM *item, float dx, float dy);
void hud_anim_set_move_to(HUD_ANIM_ITEM *item, float dx, float dy);
void hud_anim_set_fade(HUD_ANIM_ITEM *item, int fade_in, int fade_out);
void hud_anim_set_flash(HUD_ANIM_ITEM *item, RGB_COLOUR col1, RGB_COLOUR col2);
void hud_anim_set_scale(HUD_ANIM_ITEM *item, int flags, float base, float delta);
void hud_anim_set_widescreen_scale(HUD_ANIM_ITEM *item, int enabled);

/* =========================================================================
 * Lifecycle: Init / Deinit / Race Init / Reset / Race Deinit
 * ========================================================================= */

/* FUNCTION: 0x52ae90 (Oct06 0x52ac10) */
void func_52ae90(void)
{
	hud_pool = get_game_memory_pool(HUD_POOL_ID);
	initialise_hud_layouts();

	/* Initialize the 12 HUD colors (RGB_COLOUR byte order: { b, g, r, a }) */
	hud_col_yellow      = (RGB_COLOUR){ 0x87, 0xf9, 0xff, 0xff };
	hud_col_light_grey  = (RGB_COLOUR){ 0xcc, 0xcc, 0xcc, 0xff };
	data_8fc2ec         = (RGB_COLOUR){ 0x34, 0x17, 0x9b, 0xff }; /* red */
	hud_col_black       = (RGB_COLOUR){ 0x00, 0x00, 0x00, 0xff };
	hud_col_orange      = (RGB_COLOUR){ 0x0e, 0x60, 0xd3, 0xff };
	hud_col_trans_black = (RGB_COLOUR){ 0x00, 0x00, 0x00, 0x80 };
	hud_col_dark_grey   = (RGB_COLOUR){ 0x32, 0x32, 0x32, 0xff };
	hud_col_cyan_blue   = (RGB_COLOUR){ 0xca, 0xba, 0x8b, 0xff };
	hud_col_white       = (RGB_COLOUR){ 0xdc, 0xdc, 0xdc, 0xff };
	hud_col_trans_white = (RGB_COLOUR){ 0xdc, 0xdc, 0xdc, 0x80 };
	data_8fc30c         = (RGB_COLOUR){ 0x06, 0xae, 0x06, 0xff }; /* green */
	hud_col_blue        = (RGB_COLOUR){ 0xe7, 0x8e, 0x46, 0xff };

	/* Load base HUD graphic collections */
	hud_col_numbers = func_4238c0(hud_pool, "graphics\\hud\\numbers\\graphics", 8, 1);
	hud_col_generic = func_4238c0(hud_pool, "graphics\\hud\\generic\\graphics", 8, 1);
	hud_col_panel   = func_4238c0(hud_pool, "graphics\\hud\\panel\\graphics",   8, 1);
	hud_col_attract = func_4238c0(hud_pool, "graphics\\hud\\attract\\graphics", 0x20, 1);

	/* Dial positions (virtual 640x480 space) */
	hud_revc_needle_y = 350.0f;
	hud_revb_x        = 190.0f;
	hud_revb_needle_x = 190.0f;
	hud_revc_x        = 627.0f;
	hud_revc_y        = 466.0f;
	hud_revc_needle_x = 627.0f;
	hud_spd_x         = 450.0f;
	hud_spd_needle_x  = 450.0f;
	hud_revb_y        = 425.0f;
	hud_spd_y         = 425.0f;
	hud_revb_needle_y = 491.0f;
	hud_spd_needle_y  = 491.0f;
}

/* FUNCTION: 0x52b0e0 (Oct06 0x52ae60) */
void func_52b0e0(void)
{
	func_423b90(hud_col_panel);
	func_423b90(hud_col_generic);
	func_423b90(hud_col_numbers);
	func_423b90(hud_col_attract);
}

static void hud_reset_anim_pools(void)
{
	int i;

	if (!hud_anim_pool || !hud_anim_text_pool || !hud_anim_scale_pool)
		return;

	memset(hud_anim_pool, 0, sizeof(HUD_ANIM_ITEM) * HUD_ANIM_POOL_SIZE);
	memset(hud_anim_text_pool, 0, sizeof(HUD_ANIM_TEXT) * HUD_ANIM_POOL_SIZE);
	memset(hud_anim_scale_pool, 0, sizeof(HUD_ANIM_SCALE) * HUD_ANIM_POOL_SIZE);

	hud_anim_free_list = &hud_anim_pool[0];
	for (i = 0; i < HUD_ANIM_POOL_SIZE; i++)
	{
		hud_anim_pool[i].text_data = &hud_anim_text_pool[i];
		hud_anim_pool[i].scale = &hud_anim_scale_pool[i];
		hud_anim_pool[i].next = (i + 1 < HUD_ANIM_POOL_SIZE) ? &hud_anim_pool[i + 1] : NULL;
	}
}

/* FUNCTION: 0x52b110 (Oct06 0x52ae90) */
void func_52b110(void)
{
	int i;
	int speed_units;
	char name_buf[64];

	/* Clear runtime state */
	hud_gamemode_overlay_fn = NULL;
	hud_attract_mode = 0;
	hud_widescreen = 0;
	hud_splitscreen = 0;
	hud_enabled = 1;
	hud_mirror_enabled = 0;
	hud_player_enabled[0] = 1;
	hud_player_enabled[1] = 1;
	hud_num_players = 0;
	hud_text_count = 0;
	hud_speed_convert_fn = NULL;
	hud_speed_units = 0;
	hud_speed_units_text = 0;
	hud_last_cam_type[0] = 0;
	hud_last_cam_type[1] = 0;
	hud_super_start_msg[0] = 0;
	hud_super_start_msg[1] = 0;
	memset(hud_text_queue, 0, sizeof(hud_text_queue));
	hud_anim_active_text = NULL;
	hud_anim_active_gfx = NULL;

	hud_attract_mode = get_attract_mode_running();
	hud_splitscreen = (func_49c610() == 3) ? 1 : 0;

	/* Compute screen scaling factors relative to 640x480 virtual space.
	 * On Switch 1280x720 (square physical pixels):
	 *   - 16:9 edge-anchored HUD: x_offset=0, scale_x=2.0, hud_widescreen=1
	 *   - 4:3 pillarbox / 4:3 Safe Zone: x_offset=160, scale_x=1.5, hud_widescreen=0
	 *   - Sprite sizes from func_423470 are ALREADY 1:1 square pixels (1.5x),
	 *     so hud_widescreen_x_scale stays 1.0f and hud_aspect = sw/sh keeps rotated needles 1:1! */
	hud_screen_w = get_screen_width(main_screen);
	hud_screen_h = get_screen_height(main_screen);
	hud_scale_y = (float)hud_screen_h * (1.0f / 480.0f);
	hud_inv_scale_y = 480.0f / (float)hud_screen_h;
	hud_aspect = (hud_screen_h > 0) ? ((float)hud_screen_w / (float)hud_screen_h) : HUD_WIDESCREEN_ASPECT;
	hud_aspect_adj = hud_aspect / (4.0f / 3.0f);
	hud_update_widescreen_scale();

	for (i = 0; i < HUD_NUM_FONTS; i++)
	{
		set_font_type(i);
		hud_font_heights[i] = get_font_height();
	}

	FUN_0052f5b0(0.0f, 0.0f);
	hud_num_players = func_49c5c0();

	speed_units = get_driver_profile_speed_units();
	func_52db40(speed_units);

	/* Allocate animated HUD item pools */
	hud_anim_pool = (HUD_ANIM_ITEM *)safe_malloc_aligned_memory(hud_pool,
		(int)(sizeof(HUD_ANIM_ITEM) * HUD_ANIM_POOL_SIZE), 0);
	hud_anim_text_pool = (HUD_ANIM_TEXT *)safe_malloc_aligned_memory(hud_pool,
		(int)(sizeof(HUD_ANIM_TEXT) * HUD_ANIM_POOL_SIZE), 0);
	hud_anim_scale_pool = (HUD_ANIM_SCALE *)safe_malloc_aligned_memory(hud_pool,
		(int)(sizeof(HUD_ANIM_SCALE) * HUD_ANIM_POOL_SIZE), 0);
	hud_reset_anim_pools();

	if (hud_attract_mode)
	{
		hud_load_graphic(&hud_gfx_attract_logo, "fordrace.psd", hud_col_attract);
		return;
	}

	/* Load numeral sprites */
	for (i = 0; i < HUD_NUM_DIGITS; i++)
	{
		safe_sprintf(name_buf, sizeof(name_buf), "%d", i);
		hud_load_graphic(&hud_digits[i], name_buf, hud_col_numbers);
	}
	hud_load_graphic(&hud_gfx_N,        "N",        hud_col_numbers);
	hud_load_graphic(&hud_gfx_R,        "R",        hud_col_numbers);
	hud_load_graphic(&hud_gfx_colon,    "colon",    hud_col_numbers);
	hud_load_graphic(&hud_gfx_slash,    "slash",    hud_col_numbers);
	hud_load_graphic(&hud_gfx_fullstop, "fullstop", hud_col_numbers);

	/* Load generic HUD sprites */
	hud_load_graphic(&hud_gfx_turnrnd, "turnrnd", hud_col_generic);
	for (i = 0; i < HUD_NUM_START_LIGHTS; i++)
	{
		safe_sprintf(name_buf, sizeof(name_buf), "start%d", i);
		hud_load_graphic(&hud_gfx_start[i], name_buf, hud_col_generic);
	}
	hud_load_graphic(&hud_gfx_air,      "air",    hud_col_generic);
	hud_load_graphic(&hud_gfx_drift,    "drift",  hud_col_generic);
	hud_load_graphic(&hud_gfx_speed,    "speed",  hud_col_generic);
	hud_load_graphic(&hud_gfx_wspin,    "wspin",  hud_col_generic);
	hud_load_graphic(&hud_gfx_tcs,      "tcs",    hud_col_generic);
	hud_load_graphic(&hud_gfx_abs,      "abs",    hud_col_generic);
	hud_load_graphic(&hud_gfx_bonus[0], "minus1", hud_col_generic);
	hud_load_graphic(&hud_gfx_bonus[1], "plus1",  hud_col_generic);

	/* Load panel HUD sprites */
	hud_load_graphic(&hud_gfx_panlap,   "panlap",   hud_col_panel);
	hud_load_graphic(&hud_gfx_boostbit, "boostbit", hud_col_panel);
	hud_load_graphic(&hud_gfx_pantime,  "pantime",  hud_col_panel);
	hud_load_graphic(&hud_gfx_panclip,  "panclip",  hud_col_panel);
	hud_load_graphic(&hud_gfx_bonpan,   "bonpan",   hud_col_panel);
	hud_load_graphic(&hud_gfx_panbst,   "panbst",   hud_col_panel);
	hud_load_graphic(&hud_gfx_panbst2,  "panbst2",  hud_col_panel);
	hud_load_graphic(&hud_gfx_pantimer, "pantimer", hud_col_panel);
	hud_load_graphic(&hud_gfx_pantarg,  "pantarg",  hud_col_panel);
	hud_load_graphic(&hud_gfx_powover,  "powover",  hud_col_panel);
	hud_load_graphic(&hud_gfx_panpos,   "panpos",   hud_col_panel);
	hud_load_graphic(&hud_gfx_colpan,   "colpan",   hud_col_panel);

	if (hud_splitscreen)
	{
		hud_col_revm = func_4238c0(hud_pool, "graphics\\hud\\revm\\graphics", 8, 1);
		hud_load_graphic(&hud_gfx_needle,   "needlem", hud_col_revm);
		hud_load_graphic(&hud_gfx_revc,     "spdm",    hud_col_revm);
		hud_load_graphic(&hud_gfx_revcn[0], "spdmn4",  hud_col_revm);
		hud_load_graphic(&hud_gfx_revcn[1], "spdmn6",  hud_col_revm);
		hud_load_graphic(&hud_gfx_revcn[2], "spdmn7",  hud_col_revm);
		hud_load_graphic(&hud_gfx_revcn[3], "spdmn8",  hud_col_revm);
		hud_load_graphic(&hud_gfx_revcn[4], "spdmn9",  hud_col_revm);
		hud_load_graphic(&hud_gfx_revcn[5], "spdmn10", hud_col_revm);
		return;
	}

	if (speed_units == 1)
	{
		hud_col_kph = func_4238c0(hud_pool, "graphics\\hud\\kph\\graphics", 8, 1);
		for (i = 0; i < HUD_NUM_SPEEDO_DIALS; i++)
			hud_load_graphic(&hud_gfx_speedo_dials[i], hud_speedo_table[i].kph_name, hud_col_kph);
	}
	else
	{
		hud_col_mph = func_4238c0(hud_pool, "graphics\\hud\\mph\\graphics", 8, 1);
		for (i = 0; i < HUD_NUM_SPEEDO_DIALS; i++)
			hud_load_graphic(&hud_gfx_speedo_dials[i], hud_speedo_table[i].mph_name, hud_col_mph);
	}

	hud_col_rev = func_4238c0(hud_pool, "graphics\\hud\\rev\\graphics", 8, 1);
	hud_load_graphic(&hud_gfx_needle,   "needle",  hud_col_rev);
	hud_load_graphic(&hud_gfx_spd,      "spd",     hud_col_rev);
	hud_load_graphic(&hud_gfx_revc,     "revc",    hud_col_rev);
	hud_load_graphic(&hud_gfx_revcn[0], "revcn4",  hud_col_rev);
	hud_load_graphic(&hud_gfx_revcn[1], "revcn6",  hud_col_rev);
	hud_load_graphic(&hud_gfx_revcn[2], "revcn7",  hud_col_rev);
	hud_load_graphic(&hud_gfx_revcn[3], "revcn8",  hud_col_rev);
	hud_load_graphic(&hud_gfx_revcn[4], "revcn9",  hud_col_rev);
	hud_load_graphic(&hud_gfx_revcn[5], "revcn10", hud_col_rev);
	hud_load_graphic(&hud_gfx_revb,     "revb",    hud_col_rev);
	hud_load_graphic(&hud_gfx_revbn[0], "revbn4",  hud_col_rev);
	hud_load_graphic(&hud_gfx_revbn[1], "revbn6",  hud_col_rev);
	hud_load_graphic(&hud_gfx_revbn[2], "revbn7",  hud_col_rev);
	hud_load_graphic(&hud_gfx_revbn[3], "revbn8",  hud_col_rev);
	hud_load_graphic(&hud_gfx_revbn[4], "revbn9",  hud_col_rev);
	hud_load_graphic(&hud_gfx_revbn[5], "revbn10", hud_col_rev);
}

/* FUNCTION: 0x52b8e0 (Oct06 0x52b660) */
void func_52b8e0(void)
{
	hud_clear_text_queue();
	hud_reset_anim_pools();

	hud_anim_active_text = NULL;
	hud_anim_active_gfx = NULL;
	hud_super_start_msg[0] = 0;
	hud_super_start_msg[1] = 0;
	hud_enabled = 1;
	hud_player_enabled[0] = 1;
	hud_player_enabled[1] = 1;
}

static void hud_free_graphic(HUD_GRAPHIC *g)
{
	if (g->graphic)
	{
		func_423410(g->graphic);
		g->graphic = NULL;
	}
}

/* FUNCTION: 0x52b9d0 (Oct06 0x52b750) */
void func_52b9d0(void)
{
	int i;

	FUN_0052fb00();

	if (hud_anim_pool)
	{
		safe_free(hud_pool, hud_anim_pool);
		hud_anim_pool = NULL;
	}
	if (hud_anim_text_pool)
	{
		safe_free(hud_pool, hud_anim_text_pool);
		hud_anim_text_pool = NULL;
	}
	if (hud_anim_scale_pool)
	{
		safe_free(hud_pool, hud_anim_scale_pool);
		hud_anim_scale_pool = NULL;
	}
	hud_anim_free_list = NULL;
	hud_anim_active_text = NULL;
	hud_anim_active_gfx = NULL;

	hud_free_graphic(&hud_gfx_colon);
	hud_free_graphic(&hud_gfx_slash);
	hud_free_graphic(&hud_gfx_needle);
	hud_free_graphic(&hud_gfx_attract_logo);
	hud_free_graphic(&hud_gfx_N);
	hud_free_graphic(&hud_gfx_R);
	hud_free_graphic(&hud_gfx_fullstop);
	for (i = 0; i < HUD_NUM_START_LIGHTS; i++)
		hud_free_graphic(&hud_gfx_start[i]);
	hud_free_graphic(&hud_gfx_boostbit);
	hud_free_graphic(&hud_gfx_revc);
	hud_free_graphic(&hud_gfx_panlap);
	hud_free_graphic(&hud_gfx_turnrnd);
	hud_free_graphic(&hud_gfx_air);
	hud_free_graphic(&hud_gfx_drift);
	hud_free_graphic(&hud_gfx_speed);
	hud_free_graphic(&hud_gfx_wspin);
	hud_free_graphic(&hud_gfx_tcs);
	hud_free_graphic(&hud_gfx_abs);
	hud_free_graphic(&hud_gfx_bonus[0]);
	hud_free_graphic(&hud_gfx_bonus[1]);
	hud_free_graphic(&hud_gfx_revb);
	hud_free_graphic(&hud_gfx_panclip);
	hud_free_graphic(&hud_gfx_pantime);
	hud_free_graphic(&hud_gfx_panbst);
	hud_free_graphic(&hud_gfx_panbst2);
	hud_free_graphic(&hud_gfx_pantimer);
	hud_free_graphic(&hud_gfx_bonpan);
	hud_free_graphic(&hud_gfx_pantarg);
	for (i = 0; i < HUD_NUM_DIGITS; i++)
		hud_free_graphic(&hud_digits[i]);
	hud_free_graphic(&hud_gfx_spd);
	for (i = 0; i < HUD_NUM_SPEEDO_DIALS; i++)
		hud_free_graphic(&hud_gfx_speedo_dials[i]);
	hud_free_graphic(&hud_gfx_powover);
	hud_free_graphic(&hud_gfx_panpos);
	hud_free_graphic(&hud_gfx_colpan);
	for (i = 0; i < 6; i++)
		hud_free_graphic(&hud_gfx_revcn[i]);
	for (i = 0; i < 6; i++)
		hud_free_graphic(&hud_gfx_revbn[i]);

	if (hud_col_mph)
	{
		func_423b90(hud_col_mph);
		hud_col_mph = NULL;
	}
	if (hud_col_kph)
	{
		func_423b90(hud_col_kph);
		hud_col_kph = NULL;
	}
	if (hud_col_rev)
	{
		func_423b90(hud_col_rev);
		hud_col_rev = NULL;
	}
	if (hud_col_revm)
	{
		func_423b90(hud_col_revm);
		hud_col_revm = NULL;
	}
}

/* =========================================================================
 * Per-Frame Update & Main Render Loop
 * ========================================================================= */

/* FUNCTION: 0x52bf40 (Oct06 0x52bcc0 -> FUN_0052d450) */
void func_52bf40(void)
{
	HUD_ANIM_ITEM **lists[2];
	int l;

	lists[0] = &hud_anim_active_gfx;
	lists[1] = &hud_anim_active_text;

	for (l = 0; l < 2; l++)
	{
		HUD_ANIM_ITEM *cur = *lists[l];
		HUD_ANIM_ITEM *prev = NULL;
		HUD_ANIM_ITEM *pending = NULL;

		while (cur)
		{
			HUD_ANIM_ITEM *next = cur->next;

			cur->time_left -= game_delta_time;
			if (cur->time_left <= 0.0f)
			{
				if (cur->callback)
					cur->callback();

				if (cur->chained)
				{
					cur->chained->next = pending;
					pending = cur->chained;
				}

				if (prev)
					prev->next = next;
				else
					*lists[l] = next;

				cur->next = hud_anim_free_list;
				hud_anim_free_list = cur;
			}
			else
			{
				prev = cur;
			}

			cur = next;
		}

		if (pending)
		{
			if (prev)
				prev->next = pending;
			else
				*lists[l] = pending;
		}
	}
}

/* FUNCTION: 0x52bf50 (Oct06 0x52bcd0) */
void func_52bf50(void)
{
	ENTITY *session;
	ENTITY *director;
	int replay_mode = get_replay_mode();

	if ((!hud_enabled && !hud_attract_mode) || replay_mode == 3)
	{
		func_52da90(0);
		hud_clear_text_queue();
		hud_draw_anim_items(0);
		return;
	}

	hud_update_widescreen_scale();

	session = get_session_entity();
	if (!session)
		return;

	director = fn_get_entity_first_child[session->type][LIST_TYPE_DIRECTOR](session, LIST_TYPE_DIRECTOR);
	while (director)
	{
		if (hud_attract_mode)
		{
			hud_draw_attract_overlay();
			hud_draw_text_queue(hud_text_queue, hud_text_count);
		}
		else
		{
			DIRECTOR_ENTITY *dir_data = (DIRECTOR_ENTITY *)director->data;
			int player = dir_data->player_index;

			if (player >= 0 && player < HUD_NUM_PLAYERS && hud_player_enabled[player])
			{
				HUD_LAYOUT *layout = get_hud_layout(hud_splitscreen, hud_widescreen, player);
				ENTITY *subject;

				FUN_0052fd70(layout);

				subject = fn_get_entity_first_child[director->type][LIST_TYPE_DIRECTOR_ACTIVE_SUBJECT](
					director, LIST_TYPE_DIRECTOR_ACTIVE_SUBJECT);
				if (subject && subject->type == ENTITY_TYPE_CAR)
				{
					CAR_ENTITY *car_data = (CAR_ENTITY *)subject->data;
					DATABASE_CAR *db_car = (DATABASE_CAR *)car_data->data_208;
					DATABASE_ENGINE *db_engine = db_car ? db_car->engine : NULL;
					CAR_MODEL *car_model = (CAR_MODEL *)car_data->data_c0;
					ENTITY *cam_en = fn_get_entity_first_child[director->type][LIST_TYPE_DIRECTOR_CAMERA_ACTIVE](
						director, LIST_TYPE_DIRECTOR_CAMERA_ACTIVE);
					int cam_type = cam_en ? ((CAMERA_ENTITY *)cam_en->data)->data_ac : 0;

					/* Camera type 7 = skip HUD; camera type 9 = mirror/rear -> inspect next active camera */
					if (cam_type == 7)
					{
						director = fn_get_entity_child_succ[director->type][LIST_TYPE_DIRECTOR](
							director, LIST_TYPE_DIRECTOR);
						continue;
					}
					if (cam_type == 9 && cam_en)
					{
						ENTITY *next_cam = fn_get_entity_child_succ[cam_en->type][LIST_TYPE_DIRECTOR_CAMERA_ACTIVE](
							cam_en, LIST_TYPE_DIRECTOR_CAMERA_ACTIVE);
						if (next_cam)
							cam_type = ((CAMERA_ENTITY *)next_cam->data)->data_ac;
					}

					hud_update_trackmap_pos_for_cam(player, cam_type);
					hud_process_super_start(player);

					if (!hud_splitscreen)
					{
						if (cam_type == 2 || cam_type == 3)
							hud_draw_chase_dial(subject, car_model, db_engine);
						else if (cam_type == 1)
							hud_draw_bumper_dials(subject, car_model, db_car, db_engine);
					}
					else
					{
						if (cam_type == 1 || cam_type == 2 || cam_type == 3)
							hud_draw_split_dial(subject, car_model, db_engine, layout);
					}

					if (cam_type == 1 || cam_type == 2 || cam_type == 3)
					{
						hud_check_wrong_way(layout->x_e8, layout->y_ec, subject, &hud_gfx_turnrnd);
						hud_draw_trackmap_if_enabled(subject);

						if (!hud_splitscreen && car_model)
						{
							hud_update_stunts(car_model,
								layout->x_10c, layout->y_110,
								layout->x_114, layout->y_118,
								layout->x_11c, layout->y_120);
						}

						if (hud_gamemode_overlay_fn)
							hud_gamemode_overlay_fn(subject, player);

						hud_draw_text_queue(hud_text_queue, hud_text_count);
					}
					else
					{
						hud_clear_text_queue();
					}
				}
			}
		}

		director = fn_get_entity_child_succ[director->type][LIST_TYPE_DIRECTOR](director, LIST_TYPE_DIRECTOR);
	}

	hud_draw_anim_items(1);
}

/* FUNCTION: 0x52c700 (Oct06 0x52c480) */
void func_52c700(void)
{
	hud_draw_anim_items(0);
}

/* =========================================================================
 * Dials & Attract Mode Overlay
 * ========================================================================= */

static void hud_draw_chase_dial(ENTITY *car, CAR_MODEL *model, DATABASE_ENGINE *engine)
{
	HUD_GRAPHIC *rev_nums = NULL;
	float dial_max_rpm = 8000.0f;
	float speed_conv;
	int speed_int = 0;
	wchar_t buf[32];
	float max_rpm = engine ? engine->max_rpm : 8000.0f;

	hud_draw_formatted_texture_graphic(hud_revc_x, hud_revc_y, 0.0f, 0, 0.0f, 0.0f,
		3, &hud_gfx_revc, &hud_col_white, 1);

	hud_select_revc_dial(&rev_nums, &dial_max_rpm, max_rpm);
	if (rev_nums)
	{
		hud_draw_formatted_texture_graphic(hud_revc_x, hud_revc_y, 0.0f, 0, 0.0f, 0.0f,
			3, rev_nums, &hud_col_white, 1);
	}

	if (model)
	{
		hud_draw_needle(hud_revc_needle_x, hud_revc_needle_y,
			model->flywheel_rpm, max_rpm, 0.24f, 0.68f, &hud_gfx_needle);
	}

	speed_conv = hud_speed_convert_fn ? hud_speed_convert_fn(((CAR_ENTITY *)car->data)->speed) : 0.0f;
	float_to_int(speed_conv, &speed_int);
	safe_swprintf(buf, 32, L"D%3d", speed_int);

	if (hud_widescreen)
	{
		hud_queue_text(589.0f, 365.0f, buf, &hud_col_cyan_blue, 1, 0, 4, 1);
		hud_draw_gear(589.0f, 341.0f, model ? (int)model->gear : 0);
	}
	else
	{
		hud_queue_text(576.0f, 365.0f, buf, &hud_col_cyan_blue, 1, 0, 4, 1);
		hud_draw_gear(576.0f, 341.0f, model ? (int)model->gear : 0);
	}
}

static void hud_draw_bumper_dials(ENTITY *car, CAR_MODEL *model, DATABASE_CAR *db_car, DATABASE_ENGINE *engine)
{
	HUD_GRAPHIC *rev_nums = NULL;
	HUD_GRAPHIC *spd_nums = NULL;
	float dial_max_rpm = 8000.0f;
	float dial_max_spd = 160.0f;
	float speed_conv;
	int speed_int = 0;
	wchar_t buf[32];
	float max_rpm = engine ? engine->max_rpm : 8000.0f;

	/* Left dial: tachometer */
	hud_draw_formatted_texture_graphic(hud_revb_x, hud_revb_y, 0.0f, 0, 0.0f, 0.0f,
		4, &hud_gfx_revb, &hud_col_white, 1);

	hud_select_revb_dial(&rev_nums, &dial_max_rpm, max_rpm);
	if (rev_nums)
	{
		hud_draw_formatted_texture_graphic(hud_revb_x, hud_revb_y, 0.0f, 0, 0.0f, 0.0f,
			4, rev_nums, &hud_col_white, 1);
	}

	if (model)
	{
		hud_draw_needle(hud_revb_needle_x, hud_revb_needle_y,
			model->flywheel_rpm, max_rpm, 0.66f, 0.67f, &hud_gfx_needle);
	}

	/* Right dial: speedometer */
	hud_draw_formatted_texture_graphic(hud_spd_x, hud_spd_y, 0.0f, 0, 0.0f, 0.0f,
		4, &hud_gfx_spd, &hud_col_white, 1);

	if (db_car)
		hud_select_speedo_dial(&spd_nums, &dial_max_spd, db_car);
	if (spd_nums)
	{
		hud_draw_formatted_texture_graphic(hud_spd_x, hud_spd_y, 0.0f, 0, 0.0f, 0.0f,
			4, spd_nums, &hud_col_white, 1);
	}

	speed_conv = hud_speed_convert_fn ? hud_speed_convert_fn(((CAR_ENTITY *)car->data)->speed) : 0.0f;
	if (dial_max_spd > 0.0f)
	{
		hud_draw_needle(hud_spd_needle_x, hud_spd_needle_y,
			speed_conv, dial_max_spd, 0.66f, 0.67f, &hud_gfx_needle);
	}

	hud_draw_gear(190.0f, 432.0f, model ? (int)model->gear : 0);

	float_to_int(speed_conv, &speed_int);
	safe_swprintf(buf, 32, L"D%3d", speed_int);
	hud_queue_text(450.0f, 432.0f, buf, &hud_col_cyan_blue, 1, 0, 4, 1);
}

static void hud_draw_split_dial(ENTITY *car, CAR_MODEL *model, DATABASE_ENGINE *engine, HUD_LAYOUT *layout)
{
	HUD_GRAPHIC *rev_nums = NULL;
	float dial_max_rpm = 8000.0f;
	float speed_conv;
	int speed_int = 0;
	wchar_t buf[32];
	float max_rpm = engine ? engine->max_rpm : 8000.0f;

	hud_draw_formatted_texture_graphic(layout->x_c0, layout->y_c4, 0.0f, 0, 0.0f, 0.0f,
		3, &hud_gfx_revc, &hud_col_white, 1);

	hud_select_revc_dial(&rev_nums, &dial_max_rpm, max_rpm);
	if (rev_nums)
	{
		hud_draw_formatted_texture_graphic(layout->x_c0, layout->y_c4, 0.0f, 0, 0.0f, 0.0f,
			3, rev_nums, &hud_col_white, 1);
	}

	if (model)
	{
		hud_draw_needle(layout->x_c8, layout->y_cc,
			model->flywheel_rpm, max_rpm, 0.715f, 0.281f, &hud_gfx_needle);
	}

	hud_draw_gear(layout->x_b0, layout->y_b4, model ? (int)model->gear : 0);

	speed_conv = hud_speed_convert_fn ? hud_speed_convert_fn(((CAR_ENTITY *)car->data)->speed) : 0.0f;
	float_to_int(speed_conv, &speed_int);
	safe_swprintf(buf, 32, L"D%3d", speed_int);
	hud_queue_text(layout->x_b8, layout->y_bc, buf, &hud_col_cyan_blue, 1, 0, 4, 1);
}

static void hud_draw_attract_overlay(void)
{
	hud_draw_formatted_texture_graphic(32.0f, 32.0f, 0.0f, 0, 0.0f, 0.0f,
		8, &hud_gfx_attract_logo, &hud_col_white, 0);
	hud_queue_text(608.0f, 45.0f, get_text(0x187), &hud_col_white, 1, 0, 9, 0);
	hud_queue_text(320.0f, 440.0f, get_text(0x245), &hud_col_white, 1, 0, 1, 0);
}

static void hud_update_widescreen_scale(void)
{
	int want_wide = (!fr3_cfg_is_43() && g_fr3_cfg.hud_layout_mode == 0) ? 1 : 0;
	hud_widescreen = want_wide;
	if (want_wide)
	{
		hud_x_offset = 0.0f;
		hud_scale_x = (float)hud_screen_w * (1.0f / 640.0f);
	}
	else
	{
		hud_x_offset = fr3_cfg_ui_x0();
		hud_scale_x = fr3_cfg_ui_w() * (1.0f / 640.0f);
	}
	hud_inv_scale_x = (hud_scale_x > 0.0f) ? (1.0f / hud_scale_x) : 1.0f;
	/* Graphics loaded via func_423470 are already 1:1 square pixels (1.5x on 720p) */
	hud_widescreen_x_scale = 1.0f;
	/* Physical display aspect ensures FUN_00421530 rotates needles rigidly with zero skew */
	hud_aspect = (hud_screen_h > 0) ? ((float)hud_screen_w / (float)hud_screen_h) : HUD_WIDESCREEN_ASPECT;
}

static void hud_update_trackmap_pos_for_cam(int player, int cam_type)
{
	if (player < 0 || player >= HUD_NUM_PLAYERS)
		return;
	if (cam_type == hud_last_cam_type[player])
		return;

	if (cam_type == 1)
	{
		FUN_0052f9c0(85.0f, 310.0f);
		hud_last_cam_type[player] = cam_type;
	}
	else if (cam_type == 2 || cam_type == 3)
	{
		FUN_0052f9c0(85.0f, 390.0f);
		hud_last_cam_type[player] = cam_type;
	}
}

/* =========================================================================
 * Graphic Loading
 * ========================================================================= */

static void hud_load_graphic(HUD_GRAPHIC *dst, const char *name, void *collection)
{
	int w = 0, h = 0;

	dst->graphic = func_423c40(hud_pool, collection, (char *)name);
	if (!dst->graphic)
	{
		set_error_location("\\fr3\\source\\overlay\\hud.c", 0x778, 0);
		error_printf("Failed to create texture graphic %s", name);
	}

	func_423470(dst->graphic, &w, &h);
	dst->width = (float)w;
	dst->height = (float)h;
	dst->half_width = dst->width * 0.5f;
	dst->half_height = dst->height * 0.5f;
	dst->virtual_width = (hud_scale_x != 0.0f) ? (dst->width / hud_scale_x) : dst->width;
	dst->virtual_height = (hud_scale_y != 0.0f) ? (dst->height / hud_scale_y) : dst->height;
}

/* =========================================================================
 * Text Queue & Graphical Numerals
 * ========================================================================= */

void hud_queue_text(float x, float y, const wchar_t *text, RGB_COLOUR *colour,
	int font, int render_mode, int justification, int is_numeral)
{
	HUD_TEXT_ITEM *item;

	if (hud_text_count >= HUD_MAX_TEXT_QUEUE)
		return;

	item = &hud_text_queue[hud_text_count];
	item->is_numeral = is_numeral;
	item->x = x;
	item->y = y;
	safe_wcscpy(item->text, 64, text ? text : L"");
	item->colour = colour ? *colour : hud_col_white;
	item->font = font;
	item->render_mode = render_mode;
	item->justification = justification;
	hud_text_count++;
}

static void hud_draw_text_queue(HUD_TEXT_ITEM *items, int count)
{
	int i;

	for (i = 0; i < count; i++)
	{
		if (items[i].is_numeral == 0)
			hud_draw_text_item(&items[i], items[i].colour, items[i].render_mode);
		else
			hud_draw_numerals(&items[i]);
	}

	hud_text_count = 0;
}

static void hud_clear_text_queue(void)
{
	hud_text_count = 0;
}

static void hud_draw_text_item(HUD_TEXT_ITEM *item, RGB_COLOUR colour, int render_mode)
{
	float px = hud_x_offset + item->x * hud_scale_x + 0.5f;
	float py = item->y * hud_scale_y + 0.5f;
	float draw_x = 0.0f;
	float draw_y = 0.0f;

	set_font_type(item->font);
	set_font_colour(colour);

	switch (item->justification)
	{
		case 1: /* Bottom-Center */
			draw_x = px - get_font_string_length(item->text) * 0.5f;
			draw_y = py - get_font_height();
			break;
		case 2: /* Bottom-Left */
			draw_x = px;
			draw_y = py - get_font_height();
			break;
		case 3: /* Bottom-Right */
			draw_x = px - get_font_string_length(item->text);
			draw_y = py - get_font_height();
			break;
		case 4: /* Middle-Center */
			draw_x = px - get_font_string_length(item->text) * 0.5f;
			draw_y = py - get_font_height() * 0.5f;
			break;
		case 5: /* Middle-Left */
			draw_x = px;
			draw_y = py - get_font_height() * 0.5f;
			break;
		case 6: /* Middle-Right */
			draw_x = px - get_font_string_length(item->text);
			draw_y = py - get_font_height() * 0.5f;
			break;
		case 7: /* Top-Center */
			draw_x = px - get_font_string_length(item->text) * 0.5f;
			draw_y = py;
			break;
		case 8: /* Top-Left */
			draw_x = px;
			draw_y = py;
			break;
		case 9: /* Top-Right */
			draw_x = px - get_font_string_length(item->text);
			draw_y = py;
			break;
		default:
			set_error_location("\\fr3\\source\\overlay\\hud.c", 0x87a, 0);
			error_printf("hud_draw_text_item (): Invalid hud justification type");
			break;
	}

	(void)draw_text(item->text, draw_x, draw_y, render_mode);
}

static void hud_draw_numerals(HUD_TEXT_ITEM *item)
{
	float total_w = 0.0f;
	float max_h = 0.0f;
	float scale = 0.615f;
	float cur_x = 0.0f;
	float cur_y = 0.0f;
	RGB_COLOUR col = hud_col_white;
	const wchar_t *p;

	/* Pass 1: measure total width & max height in virtual coordinates */
	for (p = item->text; *p != 0; p++)
	{
		wchar_t ch = *p;
		HUD_GRAPHIC *g = NULL;

		if (ch >= L'0' && ch <= L'9')
			g = &hud_digits[ch - L'0'];
		else if (ch == L' ')
			g = &hud_digits[0];
		else if (ch == L'/')
			g = &hud_gfx_slash;
		else if (ch == L'.')
			g = &hud_gfx_fullstop;
		else if (ch == L':')
			g = &hud_gfx_colon;
		else if (ch == L'>')
			scale = 1.0f;
		else if (ch == L'<')
			scale = 0.615f;
		else if (ch == L'R')
			g = &hud_gfx_R;
		else if (ch == L'N')
			g = &hud_gfx_N;
		else if (ch == L'D')
			col = hud_col_cyan_blue;
		else if (ch == L'L')
			col = hud_col_white;
		else if (ch == L'X')
			col = data_8fc2ec;
		else if (ch == L'G')
			col = data_8fc30c;
		else
		{
			set_error_location("\\fr3\\source\\overlay\\hud.c", 0x92b, 0);
			error_printf("Unknown character %c while trying to draw graphical numerals", (int)ch);
		}

		if (g)
		{
			total_w += (((g->width * hud_inv_scale_x) * scale) - 2.0f) * hud_widescreen_x_scale;
			if (g->height > max_h)
				max_h = g->height * hud_inv_scale_y;
		}
	}

	switch (item->justification)
	{
		case 1:
			cur_x = item->x - total_w * 0.5f;
			cur_y = item->y - max_h;
			break;
		case 2:
			cur_x = item->x;
			cur_y = item->y - max_h;
			break;
		case 3:
			cur_x = item->x - total_w;
			cur_y = item->y - max_h;
			break;
		case 4:
			cur_x = item->x - total_w * 0.5f;
			cur_y = item->y - max_h * 0.5f;
			break;
		case 5:
			cur_x = item->x;
			cur_y = item->y - max_h * 0.5f;
			break;
		case 6:
			cur_x = item->x - total_w;
			cur_y = item->y - max_h * 0.5f;
			break;
		case 7:
			cur_x = item->x - total_w * 0.5f;
			cur_y = item->y;
			break;
		case 8:
			cur_x = item->x;
			cur_y = item->y;
			break;
		case 9:
			cur_x = item->x - total_w;
			cur_y = item->y;
			break;
		default:
			set_error_location("\\fr3\\source\\overlay\\hud.c", 0x997, 0);
			error_printf("Invalid hud justification type");
			break;
	}

	/* Pass 2: draw each glyph */
	scale = 0.615f;
	col = hud_col_white;
	for (p = item->text; *p != 0; p++)
	{
		wchar_t ch = *p;
		HUD_GRAPHIC *g = NULL;

		if (ch >= L'0' && ch <= L'9')
			g = &hud_digits[ch - L'0'];
		else if (ch == L' ')
			g = &hud_digits[0];
		else if (ch == L'/')
			g = &hud_gfx_slash;
		else if (ch == L'.')
			g = &hud_gfx_fullstop;
		else if (ch == L':')
			g = &hud_gfx_colon;
		else if (ch == L'>')
			scale = 1.0f;
		else if (ch == L'<')
			scale = 0.615f;
		else if (ch == L'R')
			g = &hud_gfx_R;
		else if (ch == L'N')
			g = &hud_gfx_N;
		else if (ch == L'D')
			col = hud_col_cyan_blue;
		else if (ch == L'L')
			col = hud_col_white;
		else if (ch == L'X')
			col = data_8fc2ec;
		else if (ch == L'G')
			col = data_8fc30c;
		else
		{
			set_error_location("\\fr3\\source\\overlay\\hud.c", 0xa27, 0);
			error_printf("Unknown character %c while trying to draw graphical numerals", (int)ch);
		}

		if (g)
		{
			hud_draw_formatted_texture_graphic(cur_x, cur_y, 0.0f, 3, scale, scale, 8, g, &col, 1);
			cur_x += (((g->width * hud_inv_scale_x) * scale) - 2.0f) * hud_widescreen_x_scale;
		}
	}
}

/* =========================================================================
 * Animated HUD Items (Banners, Countdown, Slide-In Lists)
 * ========================================================================= */

static HUD_ANIM_ITEM *hud_anim_alloc(void)
{
	HUD_ANIM_ITEM *item = hud_anim_free_list;
	if (!item)
		return NULL;
	hud_anim_free_list = item->next;
	return item;
}

static HUD_ANIM_ITEM *hud_anim_init_base(HUD_ANIM_ITEM **list_head, float x, float y,
	RGB_COLOUR colour, int justification, float duration)
{
	HUD_ANIM_ITEM *item = hud_anim_alloc();
	if (!item)
		return NULL;

	item->has_graphic = 0;
	item->has_move = 0;
	item->has_flash = 0;
	item->has_rot = 0;
	item->shadow_box = 0;
	item->chained = NULL;
	item->callback = NULL;
	item->sfx_id = 0;
	item->speech_id = 0;
	item->draw_in_backpass = 0;
	item->fade_in = 1;
	item->fade_out = 1;
	item->has_text = 0;
	item->text_data->render_mode = 0;
	item->has_scale = 0;
	item->scale->flags = 0;
	item->scale->y_delta = 0.0f;
	item->scale->y_base = 1.0f;
	item->scale->x_delta = 0.0f;
	item->scale->x_base = 1.0f;
	item->widescreen_scale = 1;
	item->x = x;
	item->y = y;
	item->time_left = duration;
	item->duration = duration;
	item->justification = justification;
	item->colour = colour;

	item->next = *list_head;
	*list_head = item;
	return item;
}

HUD_ANIM_ITEM *hud_anim_create_text(float x, float y, const wchar_t *text, int font,
	RGB_COLOUR colour, int justification, float duration)
{
	HUD_ANIM_ITEM *item = hud_anim_init_base(&hud_anim_active_text, x, y, colour, justification, duration);
	if (!item)
		return NULL;

	item->has_text = 1;
	item->text_data->font = font;
	safe_wcscpy(item->text_data->text, 64, text ? text : L"");
	return item;
}

HUD_ANIM_ITEM *hud_anim_create_graphic(float x, float y, HUD_GRAPHIC *gfx,
	RGB_COLOUR colour, int justification, float duration)
{
	HUD_ANIM_ITEM *item = hud_anim_init_base(&hud_anim_active_gfx, x, y, colour, justification, duration);
	if (!item)
		return NULL;

	item->has_graphic = 1;
	item->graphic = gfx;
	return item;
}

HUD_ANIM_ITEM *hud_anim_chain(HUD_ANIM_ITEM *prev, float duration)
{
	HUD_ANIM_ITEM *item;
	HUD_ANIM_ITEM *tail;

	if (!prev)
		return NULL;
	item = hud_anim_alloc();
	if (!item)
		return NULL;

	item->has_scale = 0;
	item->has_move = 0;
	item->has_flash = 0;
	item->has_rot = 0;
	item->sfx_id = 0;
	item->speech_id = 0;
	item->next = NULL;
	item->chained = NULL;
	item->callback = NULL;

	if (prev->has_text)
	{
		item->has_text = 1;
		item->text_data->font = prev->text_data->font;
		item->text_data->render_mode = prev->text_data->render_mode;
		safe_wcscpy(item->text_data->text, 64, prev->text_data->text);
	}
	else
	{
		item->has_text = 0;
	}

	if (prev->has_graphic)
	{
		item->has_graphic = 1;
		item->graphic = prev->graphic;
	}
	else
	{
		item->has_graphic = 0;
	}

	item->scale->flags = 0;
	item->scale->y_delta = 0.0f;
	item->scale->y_base = 1.0f;
	item->scale->x_delta = 0.0f;
	item->scale->x_base = 1.0f;

	item->fade_in = prev->fade_in;
	item->fade_out = prev->fade_out;
	item->shadow_box = prev->shadow_box;
	item->draw_in_backpass = prev->draw_in_backpass;
	item->widescreen_scale = prev->widescreen_scale;
	item->x = prev->x;
	item->y = prev->y;
	item->time_left = duration;
	item->duration = duration;
	item->justification = prev->justification;
	item->colour = prev->colour;

	tail = prev;
	while (tail->chained)
		tail = tail->chained;
	tail->chained = item;

	return item;
}

void hud_anim_set_graphic(HUD_ANIM_ITEM *item, HUD_GRAPHIC *gfx)
{
	if (!item)
		return;
	item->has_graphic = 1;
	item->graphic = gfx;
}

void hud_anim_set_pos(HUD_ANIM_ITEM *item, float x, float y)
{
	if (!item)
		return;
	item->x = x;
	item->y = y;
}

void hud_anim_set_sfx(HUD_ANIM_ITEM *item, int sfx_id)
{
	if (!item)
		return;
	item->sfx_id = sfx_id;
}

void hud_anim_set_speech(HUD_ANIM_ITEM *item, int speech_id, int always)
{
	if (!item)
		return;
	item->speech_always = always;
	item->speech_id = speech_id;
}

void hud_anim_set_callback(HUD_ANIM_ITEM *item, void (*cb)(void))
{
	if (!item)
		return;
	item->callback = cb;
}

void hud_anim_set_move_by(HUD_ANIM_ITEM *item, float dx, float dy)
{
	if (!item)
		return;
	item->has_move = 1;
	item->move_x = dx;
	item->move_y = dy;
}

void hud_anim_set_move_to(HUD_ANIM_ITEM *item, float dx, float dy)
{
	if (!item)
		return;
	item->has_move = 1;
	item->move_x = -dx;
	item->move_y = -dy;
	item->x += dx;
	item->y += dy;
}

void hud_anim_set_fade(HUD_ANIM_ITEM *item, int fade_in, int fade_out)
{
	if (!item)
		return;
	item->fade_in = (unsigned char)fade_in;
	item->fade_out = (unsigned char)fade_out;
}

void hud_anim_set_flash(HUD_ANIM_ITEM *item, RGB_COLOUR col1, RGB_COLOUR col2)
{
	if (!item)
		return;
	item->has_flash = 1;
	item->flash_col1 = col1;
	item->flash_col2 = col2;
}

void hud_anim_set_scale(HUD_ANIM_ITEM *item, int flags, float base, float delta)
{
	if (!item)
		return;
	item->has_scale = 1;
	item->scale->flags |= flags;
	if (flags & 1)
	{
		item->scale->x_base = base;
		item->scale->x_delta = delta;
	}
	if (flags & 2)
	{
		item->scale->y_base = base;
		item->scale->y_delta = delta;
	}
}

void hud_anim_set_widescreen_scale(HUD_ANIM_ITEM *item, int enabled)
{
	if (!item)
		return;
	item->widescreen_scale = (unsigned char)enabled;
}

static void hud_draw_anim_items(int foreground_pass)
{
	HUD_ANIM_ITEM *lists[2];
	int l;

	lists[0] = hud_anim_active_gfx;
	lists[1] = hud_anim_active_text;

	for (l = 0; l < 2; l++)
	{
		HUD_ANIM_ITEM *cur = lists[l];
		while (cur)
		{
			if (foreground_pass || cur->draw_in_backpass)
				hud_draw_anim_item(cur);
			cur = cur->next;
		}
	}
}

static void hud_draw_anim_item(HUD_ANIM_ITEM *item)
{
	float time_left = item->time_left;
	float duration = item->duration;
	float elapsed = duration - time_left;
	float inv_dur = (duration != 0.0f) ? (1.0f / duration) : 0.0f;
	float progress = elapsed * inv_dur;
	float remaining = time_left * inv_dur;
	RGB_COLOUR col = item->colour;
	float scale_x = 0.0f;
	float scale_y = 0.0f;
	float angle = 0.0f;
	float draw_x;
	float draw_y;

	if (item->has_flash)
	{
		int tick = 0;
		float_to_int(time_left * 10.0f, &tick);
		col = (tick % 2) ? item->flash_col1 : item->flash_col2;
	}

	if (elapsed <= 0.1f && item->fade_in)
	{
		int a = 0;
		float_to_int((float)item->colour.a * (elapsed / 0.1f), &a);
		col.a = (unsigned char)a;
	}
	else if (time_left <= 0.1f && item->fade_out)
	{
		int a = 0;
		float_to_int((float)item->colour.a * (time_left / 0.1f), &a);
		col.a = (unsigned char)a;
	}

	if (item->has_scale)
	{
		if (item->scale->flags & 1)
			scale_x = item->scale->x_base + item->scale->x_delta * progress;
		if (item->scale->flags & 2)
			scale_y = item->scale->y_base + item->scale->y_delta * progress;
	}

	if (item->has_rot)
		angle = item->rot_base + item->rot_delta * progress;

	if (item->sfx_id != 0)
	{
		play_application_ingame_2d_sound_effect(item->sfx_id);
		item->sfx_id = 0;
	}
	if (item->speech_id != 0)
	{
		play_application_ingame_speech(item->speech_id, item->speech_always);
		item->speech_id = 0;
	}

	draw_x = item->x;
	draw_y = item->y;
	if (item->has_move)
	{
		if (item->move_x != 0.0f)
			draw_x += remaining * item->move_x;
		if (item->move_y != 0.0f)
			draw_y += remaining * item->move_y;
	}

	if (item->has_graphic && item->graphic)
	{
		if (item->shadow_box)
		{
			hud_draw_shadow_box(draw_x, draw_y,
				item->graphic->virtual_height, item->graphic->virtual_width,
				item->justification);
		}
		hud_draw_formatted_texture_graphic(draw_x, draw_y, angle,
			item->scale->flags, scale_x, scale_y,
			item->justification, item->graphic, &col, item->widescreen_scale);
	}

	if (item->has_text)
	{
		float text_scale;

		if (item->shadow_box)
		{
			float tw, th;
			set_font_type(item->text_data->font);
			tw = get_font_string_length(item->text_data->text);
			th = get_font_height();
			hud_draw_shadow_box(draw_x, draw_y, th, tw, item->justification);
		}

		text_scale = (scale_x > scale_y) ? scale_x : scale_y;
		hud_draw_formatted_text(draw_x, draw_y, item->text_data->text,
			item->text_data->font, item->text_data->render_mode,
			item->justification, col, item->has_scale, text_scale,
			item->has_rot, angle);
	}
}

static void hud_draw_formatted_text(float x, float y, wchar_t *text, int font, int render_mode,
	int justification, RGB_COLOUR colour, int has_scale, float scale, int has_rot, float angle)
{
	float origin_x = hud_x_offset + x * hud_scale_x + 0.5f;
	float origin_y = y * hud_scale_y + 0.5f;
	float draw_x = origin_x;
	float draw_y = origin_y;

	set_font_type(font);
	set_font_colour(colour);

	switch (justification)
	{
		case 1:
			draw_x = origin_x - get_font_string_length(text) * 0.5f;
			draw_y = origin_y - get_font_height();
			break;
		case 2:
			draw_y = origin_y - get_font_height();
			break;
		case 3:
			draw_x = origin_x - get_font_string_length(text);
			draw_y = origin_y - get_font_height();
			break;
		case 4:
			draw_x = origin_x - get_font_string_length(text) * 0.5f;
			draw_y = origin_y - get_font_height() * 0.5f;
			break;
		case 5:
			draw_y = origin_y - get_font_height() * 0.5f;
			break;
		case 6:
			draw_x = origin_x - get_font_string_length(text);
			draw_y = origin_y - get_font_height() * 0.5f;
			break;
		case 7:
			draw_x = origin_x - get_font_string_length(text) * 0.5f;
			break;
		case 8:
			break;
		case 9:
			draw_x = origin_x - get_font_string_length(text);
			break;
		default:
			set_error_location("\\fr3\\source\\overlay\\hud.c", 0xdf2, 0);
			error_printf("hud_draw_formatted_text (): Invalid hud justification type");
			break;
	}

	if (has_rot && has_scale)
		(void)draw_rotated_scaled_text(text, draw_x, draw_y, render_mode, origin_x, origin_y, angle, origin_x, origin_y, scale);
	else if (has_rot)
		(void)draw_rotated_text(text, draw_x, draw_y, render_mode, origin_x, origin_y, angle);
	else if (has_scale)
		(void)draw_scaled_text(text, draw_x, draw_y, render_mode, origin_x, origin_y, scale);
	else
		(void)draw_text(text, draw_x, draw_y, render_mode);
}

/* =========================================================================
 * Public HUD State Getters / Setters & Formatting Utilities
 * ========================================================================= */

/* FUNCTION: 0x52da70 (Oct06 0x52d7f0) */
int func_52da70(void)
{
	return hud_enabled;
}

/* FUNCTION: 0x52da90 (Oct06 0x52d810) */
void func_52da90(int player)
{
	HUD_LAYOUT *layout = get_hud_layout(hud_splitscreen, hud_widescreen, player);
	FUN_0052fd70(layout);
}

/* FUNCTION: 0x52dac0 (Oct06 0x52d840) */
void func_52dac0(void (*function)(ENTITY *car, int player))
{
	hud_gamemode_overlay_fn = function;
}

static void hud_set_clip_viewport(float x1, float y1, float x2, float y2)
{
	set_ui_viewport(
		hud_x_offset + x1 * hud_scale_x + 0.5f,
		y1 * hud_scale_y + 0.5f,
		hud_x_offset + x2 * hud_scale_x,
		y2 * hud_scale_y);
}

/* FUNCTION: 0x52db30 (Oct06 0x52d8b0) */
void func_52db30(int mirror_enabled)
{
	hud_mirror_enabled = mirror_enabled;
}

/* FUNCTION: 0x52db40 (Oct06 0x52d8c0) */
void func_52db40(int speed_units)
{
	if (speed_units == 1)
	{
		hud_speed_units_text = 0x2b0;
		hud_speed_convert_fn = hud_mps_to_kph;
	}
	else if (speed_units == 2)
	{
		hud_speed_units_text = 0x2b5;
		hud_speed_convert_fn = hud_mps_to_mph;
	}
	else
	{
		set_error_location("\\fr3\\source\\overlay\\hud.c", 0xe80, 0);
		error_printf("Unknown speed units type in driver profile");
	}
	hud_speed_units = speed_units;
}

float hud_get_scale_x(void) { return hud_scale_x; }
float hud_get_scale_y(void) { return hud_scale_y; }
float hud_get_x_offset(void) { return hud_x_offset; }
int hud_is_widescreen(void) { return hud_widescreen; }

/* FUNCTION: 0x52dbf0 (Oct06 0x52d970) */
void func_52dbf0(int controller, int sound)
{
	if (controller >= 0 && controller < HUD_NUM_PLAYERS)
		hud_super_start_msg[controller] = sound;
}

static void hud_process_super_start(int player)
{
	int msg;

	if (player < 0 || player >= HUD_NUM_PLAYERS)
		return;

	msg = hud_super_start_msg[player];
	if (msg > 0)
	{
		func_5320f0(get_text(msg));
		if (msg < 0x32f || msg > 0x332)
		{
			set_error_location("\\fr3\\source\\overlay\\hud.c", 0xee2, 0);
			error_printf("Unhandled super start type");
		}
	}
	hud_super_start_msg[player] = 0;
}

static void hud_select_revc_dial(HUD_GRAPHIC **out_gfx, float *out_max_rpm, float max_rpm)
{
	if (max_rpm <= 4000.0f)      { *out_gfx = &hud_gfx_revcn[0]; *out_max_rpm = 4000.0f; }
	else if (max_rpm <= 6000.0f) { *out_gfx = &hud_gfx_revcn[1]; *out_max_rpm = 6000.0f; }
	else if (max_rpm <= 7000.0f) { *out_gfx = &hud_gfx_revcn[2]; *out_max_rpm = 7000.0f; }
	else if (max_rpm <= 8000.0f) { *out_gfx = &hud_gfx_revcn[3]; *out_max_rpm = 8000.0f; }
	else if (max_rpm <= 9000.0f) { *out_gfx = &hud_gfx_revcn[4]; *out_max_rpm = 9000.0f; }
	else                         { *out_gfx = &hud_gfx_revcn[5]; *out_max_rpm = 10000.0f; }
}

static void hud_select_revb_dial(HUD_GRAPHIC **out_gfx, float *out_max_rpm, float max_rpm)
{
	if (max_rpm <= 4000.0f)      { *out_gfx = &hud_gfx_revbn[0]; *out_max_rpm = 4000.0f; }
	else if (max_rpm <= 6000.0f) { *out_gfx = &hud_gfx_revbn[1]; *out_max_rpm = 6000.0f; }
	else if (max_rpm <= 7000.0f) { *out_gfx = &hud_gfx_revbn[2]; *out_max_rpm = 7000.0f; }
	else if (max_rpm <= 8000.0f) { *out_gfx = &hud_gfx_revbn[3]; *out_max_rpm = 8000.0f; }
	else if (max_rpm <= 9000.0f) { *out_gfx = &hud_gfx_revbn[4]; *out_max_rpm = 9000.0f; }
	else                         { *out_gfx = &hud_gfx_revbn[5]; *out_max_rpm = 10000.0f; }
}

static void hud_select_speedo_dial(HUD_GRAPHIC **out_gfx, float *out_max_speed, DATABASE_CAR *db_car)
{
	int chosen = HUD_NUM_SPEEDO_DIALS - 1;
	float max_speed = 0.0f;
	int i;

	if (hud_speed_units == 2)
	{
		int target = (int)(db_car->approximate_top_speed + 5.0f);
		for (i = 0; i < HUD_NUM_SPEEDO_DIALS; i++)
		{
			if (target <= hud_speedo_table[i].mph_max)
			{
				chosen = i;
				max_speed = (float)hud_speedo_table[i].mph_max;
				break;
			}
		}
		if (max_speed == 0.0f)
			max_speed = (float)hud_speedo_table[chosen].mph_max;
	}
	else if (hud_speed_units == 1)
	{
		int target = (int)((db_car->approximate_top_speed + 5.0f) * HUD_KPH_PER_MPH);
		for (i = 0; i < HUD_NUM_SPEEDO_DIALS; i++)
		{
			if (target <= hud_speedo_table[i].kph_max)
			{
				chosen = i;
				max_speed = (float)hud_speedo_table[i].kph_max;
				break;
			}
		}
		if (max_speed == 0.0f)
			max_speed = (float)hud_speedo_table[chosen].kph_max;
	}
	else
	{
		set_error_location("\\fr3\\source\\overlay\\hud.c", 0xf79, 0);
		error_printf("Speed units are not set to a valid value %d", hud_speed_units);
	}

	*out_gfx = &hud_gfx_speedo_dials[chosen];
	*out_max_speed = max_speed;
}

HUD_GRAPHIC *hud_get_boostbit(void)     { return &hud_gfx_boostbit; }
HUD_GRAPHIC *hud_get_panlap(void)       { return &hud_gfx_panlap; }
HUD_GRAPHIC *hud_get_start_lights(void) { return &hud_gfx_start[0]; }
HUD_GRAPHIC *hud_get_panclip(void)      { return &hud_gfx_panclip; }
HUD_GRAPHIC *hud_get_pantime(void)      { return &hud_gfx_pantime; }
HUD_GRAPHIC *hud_get_panbst(void)       { return &hud_gfx_panbst; }
HUD_GRAPHIC *hud_get_panbst2(void)      { return &hud_gfx_panbst2; }
HUD_GRAPHIC *hud_get_bonpan(void)       { return &hud_gfx_bonpan; }
HUD_GRAPHIC *hud_get_pantimer(void)     { return &hud_gfx_pantimer; }
HUD_GRAPHIC *hud_get_pantarg(void)      { return &hud_gfx_pantarg; }
HUD_GRAPHIC *hud_get_powover(void)      { return &hud_gfx_powover; }
HUD_GRAPHIC *hud_get_panpos(void)       { return &hud_gfx_panpos; }
HUD_GRAPHIC *hud_get_colpan(void)       { return &hud_gfx_colpan; }

/* FUNCTION: 0x52dfd0 (Oct06 0x52dd50) */
OVERLAY_GRAPHIC *func_52dfd0(int type)
{
	return (OVERLAY_GRAPHIC *)&hud_gfx_bonus[type];
}

/* FUNCTION: 0x52e010 (Oct06 0x52dd90) */
void func_52e010(float time, wchar_t *buffer)
{
	int negative = (time < 0.0f);
	int total_cs;
	int mins, secs, cs;

	time = fabsf(time);
	total_cs = (int)(time * 100.0f);
	mins = total_cs / 6000;
	total_cs -= mins * 6000;
	secs = total_cs / 100;
	cs = total_cs - secs * 100;

	if (negative)
		safe_swprintf(buffer, 32, L"-%02d:%02d.%02d", mins, secs, cs);
	else
		safe_swprintf(buffer, 32, L"%02d:%02d.%02d", mins, secs, cs);
}

/* FUNCTION: 0x52e0e0 (Oct06 0x52de60) */
void func_52e0e0(float time, int *minutes, int *seconds, int *hundredths)
{
	int total_cs = (int)(time * 100.0f);
	int mins = total_cs / 6000;
	int secs;
	int cs;

	total_cs -= mins * 6000;
	secs = total_cs / 100;
	cs = total_cs - secs * 100;

	*hundredths = cs;
	*seconds = secs;
	*minutes = mins;
}

static float hud_mps_to_kph(float mps)
{
	return mps * 3600.0f * 0.001f;
}

static float hud_mps_to_mph(float mps)
{
	return mps * 3600.0f * 0.00062150403f;
}

/* =========================================================================
 * Texture Graphic Rendering, Needle, Wrong-Way, Power Bar, Gear & Stunts
 * ========================================================================= */

void hud_draw_formatted_texture_graphic(float x, float y, float angle, int scale_flags,
	float scale_x, float scale_y, int justification, HUD_GRAPHIC *gfx,
	RGB_COLOUR *colour, int apply_widescreen)
{
	float px;
	float py;
	float w;
	float h;
	float hw;
	float hh;
	float x1 = 0.0f, y1 = 0.0f, x2 = 0.0f, y2 = 0.0f;

	if (!gfx || !gfx->graphic || !colour)
		return;

	px = hud_x_offset + x * hud_scale_x + 0.5f;
	py = y * hud_scale_y + 0.5f;
	w = gfx->width;
	h = gfx->height;
	hw = gfx->half_width;
	hh = gfx->half_height;

	if (scale_flags & 1)
	{
		w *= scale_x;
		hw *= scale_x;
	}
	if (scale_flags & 2)
	{
		h *= scale_y;
		hh *= scale_y;
	}
	if (hud_widescreen && apply_widescreen)
	{
		w *= hud_widescreen_x_scale;
		hw *= hud_widescreen_x_scale;
	}

	switch (justification)
	{
		case 1:  /* Bottom-Center */
			x1 = px - hw; y1 = py - h;  x2 = px + hw; y2 = py;
			break;
		case 2:  /* Bottom-Left */
			x1 = px;      y1 = py - h;  x2 = px + w;  y2 = py;
			break;
		case 3:  /* Bottom-Right */
			x1 = px - w;  y1 = py - h;  x2 = px;      y2 = py;
			break;
		case 4:  /* Middle-Center */
			x1 = px - hw; y1 = py - hh; x2 = px + hw; y2 = py + hh;
			break;
		case 5:  /* Middle-Left */
			x1 = px;      y1 = py - hh; x2 = px + w;  y2 = py + hh;
			break;
		case 6:  /* Middle-Right */
			x1 = px - w;  y1 = py - hh; x2 = px;      y2 = py + hh;
			break;
		case 7:  /* Top-Center */
			x1 = px - hw; y1 = py;      x2 = px + hw; y2 = py + h;
			break;
		case 8:  /* Top-Left */
			x1 = px;      y1 = py;      x2 = px + w;  y2 = py + h;
			break;
		case 9:  /* Top-Right */
			x1 = px - w;  y1 = py;      x2 = px;      y2 = py + h;
			break;
		case 10: /* Top-Left H-Flipped */
			x1 = px + w;  y1 = py;      x2 = px;      y2 = py + h;
			break;
		case 11: /* Top-Right H-Flipped */
			x1 = px;      y1 = py;      x2 = px - w;  y2 = py + h;
			break;
		default:
			set_error_location("\\fr3\\source\\overlay\\hud.c", 0x115c, 0);
			error_printf("hud_draw_formatted_texture_graphic (): Invalid hud justification type");
			break;
	}

	if (angle > 0.0f)
		FUN_00421530(x1, y1, x2, y2, px, py, angle, hud_aspect, gfx->graphic, *colour);
	else
		func_421370(x1, y1, x2, y2, gfx->graphic, *colour);
}

static void hud_draw_needle(float x, float y, float value, float max_val,
	float start_angle, float sweep_angle, HUD_GRAPHIC *needle)
{
	float frac_val;
	float radians;
	float px;
	float py;

	if (!needle || !needle->graphic || max_val == 0.0f)
		return;

	frac_val = (value * sweep_angle) / max_val + start_angle;
	if (frac_val < start_angle)
		frac_val = start_angle;
	else if (frac_val > start_angle + sweep_angle)
		frac_val = start_angle + sweep_angle;

	radians = frac_val * HUD_PI;
	px = hud_x_offset + x * hud_scale_x + 0.5f;
	py = y * hud_scale_y + 0.5f;

	FUN_00421530(px - needle->half_width, py, px + needle->half_width, py + needle->height,
		px, py, radians, hud_aspect, needle->graphic, hud_col_white);
}

static int hud_check_wrong_way(float x, float y, ENTITY *car, HUD_GRAPHIC *icon)
{
	CAR_ENTITY *car_data = (CAR_ENTITY *)car->data;
	int vertex = (int)car_data->current_vertex;
	float offset = get_car_offset_from_centre_line(car);
	float t1, t2, avg;
	int interp_v;
	VECTOR tangent;
	float dp;

	if (!data_8f9e70 || !data_8f9e70->widths)
		return 0;

	if (fabsf(offset) - data_8f9e70->widths[vertex] * 0.5f >= 25.0f)
		return 0;

	t1 = car_data->interpolant;
	t2 = car_data->previous_interpolant;
	avg = t1 + t2;
	if (fabsf(t1 - t2) < 0.1f)
		avg *= 0.5f;
	while (avg > 1.0f)
		avg -= 1.0f;

	interp_v = func_528750(avg, vertex);
	func_529960(avg, interp_v, &tangent);
	dp = vector_xyz_dot_product_function(&tangent, &car_data->viewpoint.zv);

	if ((double)dp < -0.2)
	{
		hud_draw_formatted_texture_graphic(x, y, 0.0f, 0, 0.0f, 0.0f, 4, icon, &hud_col_trans_white, 1);
		return 1;
	}

	return 0;
}

static void hud_draw_trackmap_if_enabled(ENTITY *car)
{
	if (get_driver_profile_track_map_enabled())
		FUN_0052fb30(car);
}

void hud_draw_power_bar(float x, float y, float fraction, int justification,
	RGB_COLOUR colour, HUD_GRAPHIC *gfx, int index)
{
	UI_VIEWPORT saved_vp;
	float fill_w;
	float bar_h;
	float vx1 = 0.0f, vy1 = 0.0f, vx2 = 0.0f, vy2 = 0.0f;

	if (fraction <= 0.0f || !gfx)
		return;

	saved_vp = ui_viewport;
	fill_w = (fraction * hud_inv_scale_x) * gfx->width;
	bar_h = hud_inv_scale_y * gfx->height;

	if (justification == 8)
	{
		vx1 = x;
		vy1 = y;
		vx2 = x + fill_w;
		vy2 = y + bar_h;
	}
	else if (justification == 9)
	{
		float full_w = hud_inv_scale_x * gfx->width;
		if (hud_widescreen)
			full_w *= hud_widescreen_x_scale;
		vx1 = x - full_w;
		vy1 = y;
		vx2 = vx1 + fill_w;
		vy2 = y + bar_h;
	}
	else
	{
		set_error_location("\\fr3\\source\\overlay\\hud.c", 0x12ee, 0);
		error_printf("Illegal hud justification type for power bar");
	}

	hud_set_clip_viewport(vx1, vy1, vx2, vy2);
	hud_draw_formatted_texture_graphic(x, y, 0.0f, 0, 0.0f, 0.0f,
		justification, &gfx[index], &colour, 0);
	set_ui_viewport(saved_vp.x1, saved_vp.y1, saved_vp.x2, saved_vp.y2);
}

static void hud_draw_gear(float x, float y, int gear)
{
	wchar_t buf[16];

	if (gear > 0)
		safe_swprintf(buf, 16, L"D%d", gear);
	else if (gear == 0)
		safe_wcscpy(buf, 16, L"DN");
	else if (gear == -1)
		safe_wcscpy(buf, 16, L"DR");
	else
		buf[0] = 0;

	hud_queue_text(x, y, buf, &hud_col_cyan_blue, 1, 0, 4, 1);
}

static void hud_draw_shadow_box(float x, float y, float height, float width, int justification)
{
	float x1 = 0.0f, y1 = 0.0f, x2 = 0.0f, y2 = 0.0f;

	if (justification < 1 || justification > 11)
	{
		set_error_location("\\fr3\\source\\overlay\\hud.c", 0x1391, 0);
		error_printf("Invalid hud justification type %d", justification);
	}
	else if (justification == 9)
	{
		x1 = (x - width) - 5.0f;
		y1 = y - 5.0f;
		x2 = x + 5.0f;
		y2 = (y + height) + 5.0f;
	}

	hud_draw_rect(x1, y1, x2, y2, hud_col_black);
}

void hud_draw_rect(float x1, float y1, float x2, float y2, RGB_COLOUR colour)
{
	int ix1 = 0, iy1 = 0, ix2 = 0, iy2 = 0;

	float_to_int(hud_x_offset + x1 * hud_scale_x + 0.5f, &ix1);
	float_to_int(y1 * hud_scale_y + 0.5f, &iy1);
	float_to_int(hud_x_offset + x2 * hud_scale_x + 0.5f, &ix2);
	float_to_int(y2 * hud_scale_y + 0.5f, &iy2);
	func_418300(ix1, iy1, ix2, iy2, colour);
}

static void hud_update_stunts(CAR_MODEL *model, float x1, float y1, float x2, float y2, float x3, float y3)
{
	HUD_GRAPHIC *pantimer = hud_get_pantimer();
	int saved_font;
	CAR_PHYSICS *phys;
	CAR_ENTITY *car_data;
	RGB_COLOUR col;
	wchar_t buf[64];

	if (func_49c660() != 3 || !model || !model->physics || !model->physics->en)
		return;

	saved_font = get_font_type();
	set_font_type(2);

	phys = model->physics;
	car_data = (CAR_ENTITY *)phys->en->data;
	if (car_data->control_type != 5)
	{
		set_font_type(saved_font);
		return;
	}

	/* 1. Drift tracking */
	col = hud_col_yellow;
	if (model->slide_fast && phys->collision_type == 1)
	{
		if (model->drift_distance >= 50.0f)
		{
			model->unknown_108.flags |= 2;
			hud_draw_formatted_texture_graphic(x1, y1, 0.0f, 0, 0.0f, 0.0f, 5, pantimer, &hud_col_trans_black, 0);
			hud_draw_formatted_texture_graphic(x1 - 16.0f, y1, 0.0f, 0, 0.0f, 0.0f, 5, &hud_gfx_drift, &hud_col_light_grey, 1);

			if (get_driver_profile_speed_units() == 1)
				safe_swprintf(buf, 64, L"%0.0f%s", (double)model->drift_distance, get_text(0x308));
			else
				safe_swprintf(buf, 64, L"%0.0f%s", (double)(model->drift_distance * HUD_FEET_PER_METRE), get_text(0x303));

			hud_queue_text(x1 + 16.0f, y1 + 1.0f, buf, &col, 2, 0, 5, 0);
		}

		model->drift_distance += model->speed * game_delta_time;
		if (model->drift_distance < 0.0f)
			model->drift_distance = 0.0f;
		else if (model->drift_distance > 999.0f)
			model->drift_distance = 999.0f;

		model->drift_display_timer = 3.0f;
		model->last_drift_distance = model->drift_distance;
	}
	else
	{
		model->drift_display_timer -= game_delta_time;
		if (model->drift_display_timer < 2.0f)
		{
			model->drift_distance = 0.0f;
			model->unknown_108.flags &= (unsigned char)~2u;
			col = hud_col_white;
		}
		if (model->last_drift_distance >= 50.0f)
		{
			if (model->last_drift_distance > model->best_drift_distance)
			{
				model->best_drift_distance = model->last_drift_distance;
				set_driver_profile_best_drifting_distance(model->best_drift_distance);
			}
			if (model->drift_display_timer > 0.0f)
			{
				hud_draw_formatted_texture_graphic(x1, y1, 0.0f, 0, 0.0f, 0.0f, 5, pantimer, &hud_col_trans_black, 0);
				hud_draw_formatted_texture_graphic(x1 - 16.0f, y1, 0.0f, 0, 0.0f, 0.0f, 5, &hud_gfx_drift, &hud_col_light_grey, 1);

				if (get_driver_profile_speed_units() == 1)
				{
					safe_swprintf(buf, 64, L"%0.0f%s (%0.0f%s)",
						(double)model->last_drift_distance, get_text(0x308),
						(double)model->best_drift_distance, get_text(0x308));
				}
				else
				{
					safe_swprintf(buf, 64, L"%0.0f%s (%0.0f%s)",
						(double)(model->last_drift_distance * HUD_FEET_PER_METRE), get_text(0x303),
						(double)(model->best_drift_distance * HUD_FEET_PER_METRE), get_text(0x303));
				}

				hud_queue_text(x1 + 16.0f, y1 + 1.0f, buf, &col, 2, 0, 5, 0);
			}
		}
	}

	/* 2. Air / jump distance tracking */
	col = hud_col_yellow;
	if (check_powered_wheels_have_traction(model) == 2)
	{
		float fwd_speed = 0.0f;

		if (model->air_distance >= 10.0f)
		{
			model->unknown_108.flags |= 1;
			hud_draw_formatted_texture_graphic(x2, y2, 0.0f, 0, 0.0f, 0.0f, 5, pantimer, &hud_col_trans_black, 0);
			hud_draw_formatted_texture_graphic(x2 - 16.0f, y2, 0.0f, 0, 0.0f, 0.0f, 5, &hud_gfx_air, &hud_col_light_grey, 1);

			if (get_driver_profile_speed_units() == 1)
				safe_swprintf(buf, 64, L"%0.0f%s", (double)model->air_distance, get_text(0x308));
			else
				safe_swprintf(buf, 64, L"%0.0f%s", (double)(model->air_distance * HUD_FEET_PER_METRE), get_text(0x303));

			hud_queue_text(x2 + 16.0f, y2 + 1.0f, buf, &col, 2, 0, 5, 0);
		}

		if (phys->velocity && phys->attitude)
			fwd_speed = fabsf(vector_xyz_dot_product_function(phys->velocity, &phys->attitude->zv));

		model->air_distance += fwd_speed * game_delta_time;
		if (model->air_distance < 0.0f)
			model->air_distance = 0.0f;
		else if (model->air_distance > 999.0f)
			model->air_distance = 999.0f;

		model->air_display_timer = 3.0f;
		model->last_air_distance = model->air_distance;
	}
	else
	{
		model->air_display_timer -= game_delta_time;
		if (model->air_display_timer < 2.0f)
		{
			model->air_distance = 0.0f;
			model->unknown_108.flags &= (unsigned char)~1u;
			col = hud_col_white;
		}
		if (model->last_air_distance >= 10.0f)
		{
			if (model->last_air_distance > model->best_air_distance)
			{
				model->best_air_distance = model->last_air_distance;
				set_driver_profile_best_air_distance(model->best_air_distance);
			}
			if (model->air_display_timer > 0.0f)
			{
				hud_draw_formatted_texture_graphic(x2, y2, 0.0f, 0, 0.0f, 0.0f, 5, pantimer, &hud_col_trans_black, 0);
				hud_draw_formatted_texture_graphic(x2 - 16.0f, y2, 0.0f, 0, 0.0f, 0.0f, 5, &hud_gfx_air, &hud_col_light_grey, 1);

				if (get_driver_profile_speed_units() == 1)
				{
					safe_swprintf(buf, 64, L"%0.0f%s (%0.0f%s)",
						(double)model->last_air_distance, get_text(0x308),
						(double)model->best_air_distance, get_text(0x308));
				}
				else
				{
					safe_swprintf(buf, 64, L"%0.0f%s (%0.0f%s)",
						(double)(model->last_air_distance * HUD_FEET_PER_METRE), get_text(0x303),
						(double)(model->best_air_distance * HUD_FEET_PER_METRE), get_text(0x303));
				}

				hud_queue_text(x2 + 16.0f, y2 + 1.0f, buf, &col, 2, 0, 5, 0);
			}
		}
	}

	/* 3. Wheelspin tracking */
	col = hud_col_yellow;
	if (!get_car_model_traction_control_enabled(model))
	{
		if (!model->slide_fast &&
			model->accelerator_position > 0.25f &&
			check_powered_wheels_have_traction(model) == 1 &&
			model->gear <= 2 &&
			phys->collision_type == 1)
		{
			if (model->wheelspin_time >= 1.0f)
			{
				model->unknown_108.flags |= 8;
				hud_draw_formatted_texture_graphic(x3, y3, 0.0f, 0, 0.0f, 0.0f, 5, pantimer, &hud_col_trans_black, 0);
				hud_draw_formatted_texture_graphic(x3 - 16.0f, y3, 0.0f, 0, 0.0f, 0.0f, 5, &hud_gfx_wspin, &hud_col_light_grey, 1);
				safe_swprintf(buf, 64, L"%0.1f%s", (double)model->wheelspin_time, get_text(0x599));
				hud_queue_text(x3 + 16.0f, y3 + 1.0f, buf, &hud_col_yellow, 2, 0, 5, 0);
			}

			model->wheelspin_time += game_delta_time;
			if (model->wheelspin_time < 0.0f)
				model->wheelspin_time = 0.0f;
			else if (model->wheelspin_time > 99.0f)
				model->wheelspin_time = 99.0f;

			model->wheelspin_display_timer = 3.0f;
			model->last_wheelspin_time = model->wheelspin_time;
		}
		else
		{
			model->wheelspin_display_timer -= game_delta_time;
			if (model->wheelspin_display_timer < 2.0f)
			{
				model->wheelspin_time = 0.0f;
				model->unknown_108.flags &= (unsigned char)~8u;
				col = hud_col_white;
			}
			if (model->last_wheelspin_time >= 1.0f)
			{
				if (model->last_wheelspin_time > model->best_wheelspin_time)
				{
					model->best_wheelspin_time = model->last_wheelspin_time;
					set_driver_profile_best_wheel_spin_time(model->best_wheelspin_time);
				}
				if (model->wheelspin_display_timer > 0.0f)
				{
					hud_draw_formatted_texture_graphic(x3, y3, 0.0f, 0, 0.0f, 0.0f, 5, pantimer, &hud_col_trans_black, 0);
					hud_draw_formatted_texture_graphic(x3 - 16.0f, y3, 0.0f, 0, 0.0f, 0.0f, 5, &hud_gfx_wspin, &hud_col_light_grey, 1);
					safe_swprintf(buf, 64, L"%0.1f%s (%0.1f%s)",
						(double)model->last_wheelspin_time, get_text(0x599),
						(double)model->best_wheelspin_time, get_text(0x599));
					hud_queue_text(x3 + 16.0f, y3 + 1.0f, buf, &col, 2, 0, 5, 0);
				}
			}
		}
	}

	set_font_type(saved_font);
}
