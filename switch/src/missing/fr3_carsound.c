/* \fr3\source\appsound\carsound.c (object 253) - Functional C11/LP64 decompilation from retail Oct06 fr3.exe (253_unknown.asm).
 * Manages per-car engine & tyre 3D sound groups, RPM pitch/crossfade modulation, and surface tyre squeal/roll audio. */

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <math.h>
#include <memalloc.h>
#include <safemem.h>
#include <safestr.h>
#include <gamepool.h>
#include <entity.h>
#include <ent_data.h>
#include <vector.h>
#include <matrix.h>
#include <fpu.h>
#include <sndbank.h>
#include <soundgrp.h>
#include <soundsys.h>
#include <snd_init.h>
#include <database.h>
#include <car_parts.h>
#include <db_car.h>

#define CAR_SOUND_POOL_ID 0x43
#define MAX_CAR_SOUNDS 16
#define MAX_SOUND_BANKS 16
#define MAX_PLAYERS 2
#define NUM_ENGINE_SAMPLES 10
#define NUM_TYRE_SAMPLES 15
#define NUM_WHEELS 4

typedef struct CAR_SOUND_SAMPLE_STRUCT
{
	int type;
	float rpm_to_hz;
	float start_rpm;
	float max_volume;
	float edit_points[5];
	struct CAR_SOUND_SAMPLE_STRUCT *next;
	struct CAR_SOUND_SAMPLE_STRUCT *prev;
} CAR_SOUND_SAMPLE;

typedef struct DATABASE_CAR_SOUND_STRUCT
{
	char bank[64];
	char name[64];
	float engine_pitch_modifier;
	float crossfade[5][5];
	CAR_SOUND_SAMPLE *samples;
} DATABASE_CAR_SOUND;

typedef struct
{
	VECTOR axle;
	VECTOR unknown_10;
	VECTOR forward;
	VECTOR unknown_30;
	VECTOR position;
	VECTOR contact_position;
	VECTOR rolling_direction;
	char unknown_70[0x28];
	float ground_force;
	char unknown_9c[0xc];
	float load;
	char unknown_ac[0x4];
	float grip;
	float nitro_grip;
	float camber;
	float world_camber;
	float world_camber_sign;
	float rpm;
	float delta_angle;
	float angle;
	float heading;
	float lateral_slip;
	float longitudinal_slip;
	float lateral_velocity;
} CAR_SOUND_WHEEL;

typedef struct
{
	VECTOR position[5];
	VECTOR offset;
	int unknown_60;
	int texture_index;
	unsigned int texture_id;
	char _lp64_pad_0[0x8];
	VECTOR previous_normal;
	VECTOR previous_up;
	VECTOR previous_world_position;
	VECTOR world_position;
	VECTOR normal;
	VECTOR up_position;
	VECTOR last_normal;
	float height;
	float previous_height;
	float penetration;
	float unknown_f0;
	float unknown_f4;
	void *terrain_cache;
	unsigned char contact;
	CAR_SOUND_WHEEL *wheel;
	char unknown_104;
	unsigned char active;
	unsigned char surface_type;
	char unknown_107;
	unsigned char traction_type;
	char _lp64_tail_pad[0x3];
} CAR_SOUND_WHEEL_POINT;
_Static_assert(__builtin_offsetof(CAR_SOUND_WHEEL_POINT, contact) == 0x100, "CAR_SOUND_WHEEL_POINT.contact");
_Static_assert(__builtin_offsetof(CAR_SOUND_WHEEL_POINT, wheel) == 0x108, "CAR_SOUND_WHEEL_POINT.wheel");
_Static_assert(__builtin_offsetof(CAR_SOUND_WHEEL_POINT, surface_type) == 0x112, "CAR_SOUND_WHEEL_POINT.surface_type");
_Static_assert(sizeof(CAR_SOUND_WHEEL_POINT) == 0x118, "CAR_SOUND_WHEEL_POINT size");

typedef struct
{
	char _lp64_pad_0[0xc0];
	CAR_SOUND_WHEEL_POINT *wheels;
	char _lp64_tail_pad[0x20];
} CAR_SOUND_PHYSICS;
_Static_assert(__builtin_offsetof(CAR_SOUND_PHYSICS, wheels) == 0xc0, "CAR_SOUND_PHYSICS.wheels");
_Static_assert(sizeof(CAR_SOUND_PHYSICS) == 0xe8, "CAR_SOUND_PHYSICS size");

typedef struct
{
	CAR_SOUND_PHYSICS *physics;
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
	float braking_force[4];
	float wheel_heading;
	float wheel_resistance;
	float wheel_torque[4];
	float speed;
	float slip_streaming_effect;
} CAR_SOUND_MODEL;
_Static_assert(__builtin_offsetof(CAR_SOUND_MODEL, gear) == 0x15, "CAR_SOUND_MODEL.gear");
_Static_assert(__builtin_offsetof(CAR_SOUND_MODEL, accelerator_position) == 0x34, "CAR_SOUND_MODEL.accelerator_position");
_Static_assert(__builtin_offsetof(CAR_SOUND_MODEL, turbo_rpm) == 0x5c, "CAR_SOUND_MODEL.turbo_rpm");
_Static_assert(__builtin_offsetof(CAR_SOUND_MODEL, turbo_pressure) == 0x64, "CAR_SOUND_MODEL.turbo_pressure");
_Static_assert(__builtin_offsetof(CAR_SOUND_MODEL, flywheel_rpm) == 0x90, "CAR_SOUND_MODEL.flywheel_rpm");
_Static_assert(__builtin_offsetof(CAR_SOUND_MODEL, engine_load) == 0x98, "CAR_SOUND_MODEL.engine_load");
_Static_assert(__builtin_offsetof(CAR_SOUND_MODEL, gearbox_rpm) == 0xb0, "CAR_SOUND_MODEL.gearbox_rpm");
_Static_assert(__builtin_offsetof(CAR_SOUND_MODEL, speed) == 0xe8, "CAR_SOUND_MODEL.speed");

typedef struct
{
	char _lp64_pad_0[0x74];
	unsigned int visible : 1;
} CAR_SOUND_INST3D;

typedef struct
{
	ENTITY *car_en;
	SOUND_GROUP *engine_group[MAX_PLAYERS];
	SOUND_GROUP *tyre_group[NUM_TYRE_SAMPLES][MAX_PLAYERS];
	SOUND_ID tyre_sample_id[NUM_TYRE_SAMPLES];
	SOUND_ID engine_sample_id[NUM_ENGINE_SAMPLES];
	SOUND_SAMPLE *engine_inst[NUM_ENGINE_SAMPLES][MAX_PLAYERS];
	SOUND_SAMPLE *tyre_inst[NUM_TYRE_SAMPLES][MAX_PLAYERS];
} CAR_SOUND_INSTANCE;

typedef struct
{
	int surface_id;
	int skid_type;
	int roll_type;
} SURFACE_TYRE_SOUND_MAP;

/* Surface -> tyre sound mapping extracted from retail Oct06 PE @ 0x591458 */
static const SURFACE_TYRE_SOUND_MAP surface_tyre_map[24] = {
	{  0,  0,  0 },
	{  1,  1,  9 },
	{  2,  1,  7 },
	{  3,  1, 11 },
	{  4,  1, 11 },
	{  5,  1, 13 },
	{  6,  0, 12 },
	{  7, 14, 14 },
	{  8,  0,  5 },
	{  9,  1,  9 },
	{ 10,  1,  6 },
	{ 11,  1,  6 },
	{ 12,  1,  7 },
	{ 13,  0,  6 },
	{ 14,  0, 12 },
	{ 15,  0, 12 },
	{ 16,  1,  9 },
	{ 17,  1,  6 },
	{ 18,  0, 12 },
	{ 19,  0,  5 },
	{ 20,  1,  6 },
	{ 21,  0,  8 },
	{ 22,  1, 10 },
	{ 23,  0, 12 },
};

/* Tyre volume multipliers extracted from retail Oct06 PE @ 0x59141c */
static const float tyre_volume_scales[NUM_TYRE_SAMPLES] = {
	0.0f, 0.5f, 1.0f, 1.0f, 1.0f, 0.8f, 0.6f, 0.6f, 0.8f, 0.6f, 0.6f, 0.45f, 0.5f, 0.7f, 0.7f
};

extern char *engine_sample_type_names[];
extern char *tyre_sample_type_names[];

extern int func_49c6a0(void);
extern int func_49c5e0(void);
extern ENTITY *get_session_entity(void);
extern ENTITY *get_director_entity(ENTITY *session, int player_index);
extern float get_car_sound_sample_volume(CAR_SOUND_SAMPLE *sample, float rpm);
extern float calculate_crossfade_volume(float x, float *points, int squared);
extern float get_tyre_sound_value(DATABASE_TYRE *tyre, int type, float x);
extern TYRE_SOUND_INFO *get_tyre_sound_info(DATABASE_TYRE *tyre);
extern int get_car_model_drive_type(void *car_model);

static int car_sound_initialised = 0;
static MEMORY_POOL car_sound_pool = NO_MEMORY_POOL;
static int car_sound_num_players = 1;
static int car_sound_num_banks = 0;
static int car_sound_num_cars = 0;
static char car_sound_bank_names[MAX_SOUND_BANKS][64];
static SOUND_BANK car_sound_banks[MAX_SOUND_BANKS];
static SOUND_BANK tyres_sound_bank;
static SOUND_BANK gen_eng_sound_bank;
static CAR_SOUND_INSTANCE *car_sound_list[MAX_CAR_SOUNDS];

static float clampf_01(float v)
{
	if (v < 0.0f) return 0.0f;
	if (v > 1.0f) return 1.0f;
	return v;
}

static int clamp_freq(int f)
{
	if (f < 100) return 100;
	if (f > 50000) return 50000;
	return f;
}

void func_4941c0(int players)
{
	memset(car_sound_bank_names, 0, sizeof(car_sound_bank_names));
	memset(car_sound_banks, 0, sizeof(car_sound_banks));
	memset(car_sound_list, 0, sizeof(car_sound_list));
	car_sound_num_banks = 0;
	car_sound_num_cars = 0;
	car_sound_pool = get_game_memory_pool(CAR_SOUND_POOL_ID);

	if (players < 1) players = 1;
	if (players > MAX_PLAYERS) players = MAX_PLAYERS;
	car_sound_num_players = players;

	tyres_sound_bank = load_sound_bank_file("SND", "TYRES");
	gen_eng_sound_bank = load_sound_bank_file("SND", "GEN_ENG");
	car_sound_initialised = 1;
}

void func_494270(void)
{
	int c, t, s, p;

	for (c = 0; c < car_sound_num_cars; c++)
	{
		CAR_SOUND_INSTANCE *cs = car_sound_list[c];
		if (!cs) continue;

		for (t = 0; t < NUM_TYRE_SAMPLES; t++)
		{
			for (p = 0; p < car_sound_num_players; p++)
			{
				if (cs->tyre_inst[t][p])
				{
					destroy_sound_instance(car_sound_pool, cs->tyre_inst[t][p]);
					cs->tyre_inst[t][p] = NULL;
				}
				if (cs->tyre_group[t][p])
				{
					destroy_sound_group(car_sound_pool, cs->tyre_group[t][p]);
					cs->tyre_group[t][p] = NULL;
				}
			}
		}

		for (s = 1; s < NUM_ENGINE_SAMPLES; s++)
		{
			for (p = 0; p < car_sound_num_players; p++)
			{
				if (cs->engine_inst[s][p])
				{
					destroy_sound_instance(car_sound_pool, cs->engine_inst[s][p]);
					cs->engine_inst[s][p] = NULL;
				}
			}
		}

		for (p = 0; p < car_sound_num_players; p++)
		{
			if (cs->engine_group[p])
			{
				destroy_sound_group(car_sound_pool, cs->engine_group[p]);
				cs->engine_group[p] = NULL;
			}
		}

		safe_free(car_sound_pool, cs);
		car_sound_list[c] = NULL;
	}

	car_sound_num_cars = 0;
}

void func_494240(void)
{
	func_494270();
	memset(car_sound_bank_names, 0, sizeof(car_sound_bank_names));
	car_sound_num_banks = 0;
	car_sound_initialised = 0;
}

static SOUND_LISTENER *get_player_listener(int player_idx)
{
	ENTITY *session = get_session_entity();
	if (!session) return NULL;
	ENTITY *director = get_director_entity(session, player_idx);
	if (!director || !director->data) return NULL;
	return ((DIRECTOR_ENTITY *)director->data)->listener;
}

void func_494430(ENTITY *car_en)
{
	CAR_ENTITY *car;
	DATABASE_CAR *db_car;
	DATABASE_CAR_SOUND *db_snd;
	CAR_SOUND_INSTANCE *cs;
	CAR_SOUND_SAMPLE *sample;
	char bank_name[64];
	int bank_idx = -1;
	int i, p, t;
	int is_player;

	if (!car_sound_initialised || !car_en || !car_en->data || car_sound_num_cars >= MAX_CAR_SOUNDS)
		return;

	car = (CAR_ENTITY *)car_en->data;
	db_car = (DATABASE_CAR *)car->data_208;
	if (!db_car || !db_car->sound)
		return;
	db_snd = (DATABASE_CAR_SOUND *)db_car->sound;

	safe_strcpy(bank_name, sizeof(bank_name), db_snd->bank);
	for (i = 0; i < car_sound_num_banks; i++)
	{
		if (stricmp(car_sound_bank_names[i], bank_name) == 0)
		{
			bank_idx = i;
			break;
		}
	}
	if (bank_idx < 0 && car_sound_num_banks < MAX_SOUND_BANKS)
	{
		bank_idx = car_sound_num_banks++;
		safe_strcpy(car_sound_bank_names[bank_idx], sizeof(car_sound_bank_names[bank_idx]), bank_name);
		car_sound_banks[bank_idx] = load_sound_bank_file("SND", bank_name);
	}

	cs = (CAR_SOUND_INSTANCE *)safe_malloc_aligned_memory(car_sound_pool, (int)sizeof(CAR_SOUND_INSTANCE), 0);
	memset(cs, 0, sizeof(CAR_SOUND_INSTANCE));
	cs->car_en = car_en;

	is_player = (car->control_type == 5 || car->control_type == 6);

	/* Tyre sound groups & instances */
	for (t = 0; t < NUM_TYRE_SAMPLES; t++)
	{
		for (p = 0; p < car_sound_num_players; p++)
		{
			cs->tyre_group[t][p] = create_sound_group(car_sound_pool, 0, 0);
			set_sound_group_listener(cs->tyre_group[t][p], get_player_listener(p));
		}

		if (is_player || (t != 1 && t != 2 && t != 3 && t != 4))
		{
			SOUND_ID sid = find_sound_sample(tyres_sound_bank, tyre_sample_type_names[t]);
			if (get_sound_id_valid(sid))
			{
				cs->tyre_sample_id[t] = sid;
				for (p = 0; p < car_sound_num_players; p++)
				{
					SOUND_SAMPLE *inst = create_sound_instance(car_sound_pool, cs->tyre_group[t][p], sid);
					cs->tyre_inst[t][p] = inst;
					if (inst)
						set_sound_instance_user_data(inst, (void *)(intptr_t)4);
				}
			}
			for (p = 0; p < car_sound_num_players; p++)
			{
				set_sound_group_volume(cs->tyre_group[t][p], 0.0f);
				set_sound_group_priority(cs->tyre_group[t][p], 1.0f);
				play_sound_group(cs->tyre_group[t][p], 1);
			}
		}
	}

	/* Engine sound group */
	for (p = 0; p < car_sound_num_players; p++)
	{
		cs->engine_group[p] = create_sound_group(car_sound_pool, 0, 0);
		set_sound_group_volume_range(cs->engine_group[p], 5.0f, 125.0f);
		set_sound_group_listener(cs->engine_group[p], get_player_listener(p));
	}

	/* Engine samples */
	for (sample = db_snd->samples; sample; sample = sample->next)
	{
		int type = sample->type;
		int balance_id;
		SOUND_ID sid;

		if (type < 1 || type >= NUM_ENGINE_SAMPLES)
			continue;

		if (type <= 5)
		{
			balance_id = 2;
			sid = (bank_idx >= 0) ? find_sound_sample(car_sound_banks[bank_idx], engine_sample_type_names[type]) : invalid_sound_id;
		}
		else
		{
			balance_id = 3;
			if (!is_player)
				continue;
			sid = find_sound_sample(gen_eng_sound_bank, engine_sample_type_names[type]);
		}

		if (get_sound_id_valid(sid))
		{
			cs->engine_sample_id[type] = sid;
			for (p = 0; p < car_sound_num_players; p++)
			{
				SOUND_SAMPLE *inst = create_sound_instance(car_sound_pool, cs->engine_group[p], sid);
				cs->engine_inst[type][p] = inst;
				if (inst)
					set_sound_instance_user_data(inst, (void *)(intptr_t)balance_id);
			}
		}
	}

	for (p = 0; p < car_sound_num_players; p++)
	{
		set_sound_group_volume(cs->engine_group[p], 0.0f);
		set_sound_group_priority(cs->engine_group[p], 1.0f);
		play_sound_group(cs->engine_group[p], 1);
	}

	car_sound_list[car_sound_num_cars++] = cs;
}

static void update_car_tyre_sounds(CAR_SOUND_INSTANCE *cs)
{
	CAR_ENTITY *car = (CAR_ENTITY *)cs->car_en->data;
	CAR_SOUND_MODEL *model = (CAR_SOUND_MODEL *)car->data_c0;
	DATABASE_CAR *db_car = (DATABASE_CAR *)car->data_208;
	CAR_SOUND_INST3D *inst3d = (CAR_SOUND_INST3D *)car->instance;
	int t, w, p;

	if (!model || !db_car || !inst3d)
		return;

	if (!inst3d->visible)
	{
		for (t = 1; t < NUM_TYRE_SAMPLES; t++)
		{
			if (!get_sound_id_valid(cs->tyre_sample_id[t])) continue;
			for (p = 0; p < car_sound_num_players; p++)
			{
				if (cs->tyre_inst[t][p])
					set_sound_instance_volume(cs->tyre_inst[t][p], 0.0f);
			}
		}
		return;
	}

	{
		float accum_vol[NUM_TYRE_SAMPLES];
		int accum_cnt[NUM_TYRE_SAMPLES];
		int max_freq[NUM_TYRE_SAMPLES];
		VECTOR accum_pos[NUM_TYRE_SAMPLES];
		DATABASE_TYRE *tyre = db_car->front_tyre ? db_car->front_tyre : db_car->back_tyre;
		TYRE_SOUND_INFO *tsi = tyre ? get_tyre_sound_info(tyre) : NULL;
		float speed_norm = (car->data_d8 > 0.001f) ? clampf_01(fabsf(car->speed) / car->data_d8) : 0.0f;

		memset(accum_vol, 0, sizeof(accum_vol));
		memset(accum_cnt, 0, sizeof(accum_cnt));
		memset(max_freq, 0, sizeof(max_freq));
		memset(accum_pos, 0, sizeof(accum_pos));

		if (model->physics && model->physics->wheels && tyre && tsi)
		{
			for (w = 0; w < NUM_WHEELS; w++)
			{
				CAR_SOUND_WHEEL_POINT *wp = &model->physics->wheels[w];
				float slip_val = 0.0f;
				int surf = wp->surface_type;
				const SURFACE_TYRE_SOUND_MAP *smap = (surf >= 0 && surf < 24) ? &surface_tyre_map[surf] : &surface_tyre_map[0];

				if (wp->contact && wp->wheel && model->accelerator_position >= 0.0f)
				{
					float lat = fabsf(wp->wheel->lateral_slip);
					float lon = fabsf(wp->wheel->longitudinal_slip) * 0.01f;
					slip_val = (lat > lon) ? lat : lon;
					slip_val = clampf_01(slip_val);
				}

				for (t = 1; t < NUM_TYRE_SAMPLES; t++)
				{
					int def_freq, freq;
					float vol = 0.0f;
					if (!get_sound_id_valid(cs->tyre_sample_id[t])) continue;
					def_freq = get_system_sound_sample_default_frequency(cs->tyre_sample_id[t]);
					freq = def_freq;

					if (fabsf(model->speed) > 2.0f)
					{
						if (t == 1 && smap->skid_type == 1 && slip_val > 0.01f)
						{
							vol = get_tyre_sound_value(tyre, t, slip_val) * tyre_volume_scales[t];
							freq = def_freq - (int)tsi->volume[t] + (int)(slip_val * 6000.0f);
						}
						else if ((t >= 2 && t <= 4) && smap->skid_type == 0 && slip_val > 0.01f)
						{
							vol = get_tyre_sound_value(tyre, t, slip_val) * tyre_volume_scales[t];
							freq = def_freq + (int)(slip_val * 4000.0f);
						}
						else if (t >= 5 && t == smap->roll_type && wp->contact)
						{
							vol = get_tyre_sound_value(tyre, t, speed_norm) * tyre_volume_scales[t];
							freq = def_freq + (int)(speed_norm * 6000.0f);
						}
					}

					if (vol > 0.0f)
					{
						accum_vol[t] += vol;
						accum_cnt[t]++;
						if (freq > max_freq[t]) max_freq[t] = freq;
						max_freq[t] = clamp_freq(max_freq[t]);
						accum_pos[t].x += car->viewpoint.position.x;
						accum_pos[t].y += car->viewpoint.position.y;
						accum_pos[t].z += car->viewpoint.position.z;
					}
				}
			}
		}

		for (t = 1; t < NUM_TYRE_SAMPLES; t++)
		{
			float vol = 0.0f;
			int freq = 22050;
			VECTOR pos = car->viewpoint.position;

			if (!get_sound_id_valid(cs->tyre_sample_id[t])) continue;
			if (accum_cnt[t] > 0)
			{
				float inv_c = 1.0f / (float)accum_cnt[t];
				vol = accum_vol[t] * inv_c;
				pos.x = accum_pos[t].x * inv_c;
				pos.y = accum_pos[t].y * inv_c;
				pos.z = accum_pos[t].z * inv_c;
				freq = max_freq[t];
			}
			if (!get_car_model_drive_type(model))
				vol = 0.0f;

			for (p = 0; p < car_sound_num_players; p++)
			{
				if (cs->tyre_inst[t][p])
				{
					float cur_v = get_sound_instance_volume(cs->tyre_inst[t][p]);
					float blended = (cur_v + vol) * 0.5f;
					blended = get_balanced_volume_for_sound_instance(cs->tyre_inst[t][p], blended);
					set_sound_instance_volume(cs->tyre_inst[t][p], blended);
					set_sound_instance_frequency(cs->tyre_inst[t][p], (DWORD)clamp_freq(freq));
				}
				if (cs->tyre_group[t][p])
				{
					set_sound_group_position(cs->tyre_group[t][p], &pos);
					set_sound_group_velocity(cs->tyre_group[t][p], &car->velocity);
				}
			}
		}
	}
}

void func_494910(void)
{
	int game_mode = (func_49c6a0() == 4) ? 0 : func_49c5e0();
	int c, p;

	if (!car_sound_initialised)
		return;

	for (c = 0; c < car_sound_num_cars; c++)
	{
		CAR_SOUND_INSTANCE *cs = car_sound_list[c];
		CAR_ENTITY *car;
		CAR_SOUND_MODEL *model;
		CAR_SOUND_INST3D *inst3d;
		DATABASE_CAR *db_car;
		DATABASE_ENGINE *db_eng;
		DATABASE_CAR_SOUND *db_snd;
		CAR_SOUND_SAMPLE *sample;
		float inv_max_rpm, rpm, rpm_norm, speed_abs, load_norm, tick_rpm, tick_norm;

		if (!cs || !cs->car_en || !cs->car_en->data)
			continue;

		car = (CAR_ENTITY *)cs->car_en->data;
		model = (CAR_SOUND_MODEL *)car->data_c0;
		inst3d = (CAR_SOUND_INST3D *)car->instance;
		db_car = (DATABASE_CAR *)car->data_208;
		if (!model || !inst3d || !db_car || !db_car->engine || !db_car->sound)
			continue;

		db_eng = db_car->engine;
		db_snd = (DATABASE_CAR_SOUND *)db_car->sound;
		inv_max_rpm = (db_eng->max_rpm > 1.0f) ? (1.0f / db_eng->max_rpm) : (1.0f / 7000.0f);
		rpm = model->flywheel_rpm;
		rpm_norm = clampf_01(rpm * inv_max_rpm);
		speed_abs = fabsf(car->speed);
		load_norm = clampf_01(model->engine_load);
		tick_rpm = (rpm > db_eng->tickover_rpm) ? rpm : db_eng->tickover_rpm;
		tick_norm = clampf_01(tick_rpm * inv_max_rpm);

		if (!inst3d->visible)
		{
			for (sample = db_snd->samples; sample; sample = sample->next)
			{
				int type = sample->type;
				if (type < 1 || type >= NUM_ENGINE_SAMPLES) continue;
				if (!get_sound_id_valid(cs->engine_sample_id[type])) continue;
				for (p = 0; p < car_sound_num_players; p++)
				{
					if (cs->engine_inst[type][p])
						set_sound_instance_volume(cs->engine_inst[type][p], 0.0f);
				}
			}
		}
		else
		{
			for (sample = db_snd->samples; sample; sample = sample->next)
			{
				int type = sample->type;
				int def_freq, freq;
				float pitch_scale, vol = 0.0f;

				if (type < 1 || type >= NUM_ENGINE_SAMPLES) continue;
				if (!get_sound_id_valid(cs->engine_sample_id[type])) continue;

				def_freq = get_system_sound_sample_default_frequency(cs->engine_sample_id[type]);
				pitch_scale = (sample->start_rpm > 0.001f) ? ((float)def_freq / sample->start_rpm) : 1.0f;
				if (model->gear == 0)
					pitch_scale *= (load_norm < 0.95f) ? 0.95f : load_norm;
				pitch_scale *= sample->rpm_to_hz;
				float_to_int(pitch_scale * rpm, &freq);

				switch (type)
				{
					case 1: /* HIGH_LOADED */
						vol = get_car_sound_sample_volume(sample, rpm_norm) *
						      calculate_crossfade_volume(load_norm, db_snd->crossfade[1], 0);
						float_to_int((float)freq * db_snd->engine_pitch_modifier, &freq);
						if (game_mode == 4 && car->control_type == 1) vol = 0.0f;
						break;
					case 2: /* HIGH_UNLOADED */
						vol = get_car_sound_sample_volume(sample, rpm_norm);
						if (game_mode != 4 || car->control_type != 1)
							vol *= calculate_crossfade_volume(load_norm, db_snd->crossfade[2], 0);
						float_to_int((float)freq * db_snd->engine_pitch_modifier, &freq);
						break;
					case 3: /* LOW_LOADED */
						vol = get_car_sound_sample_volume(sample, rpm_norm) *
						      calculate_crossfade_volume(load_norm, db_snd->crossfade[3], 0);
						float_to_int((float)freq * db_snd->engine_pitch_modifier, &freq);
						if (game_mode == 4 && car->control_type == 1) vol = 0.0f;
						break;
					case 4: /* LOW_UNLOADED */
						vol = get_car_sound_sample_volume(sample, rpm_norm);
						if (game_mode != 4 || car->control_type != 1)
							vol *= calculate_crossfade_volume(load_norm, db_snd->crossfade[4], 0);
						float_to_int((float)freq * db_snd->engine_pitch_modifier, &freq);
						break;
					case 5: /* TICKOVER */
						float_to_int(pitch_scale * tick_rpm, &freq);
						vol = get_car_sound_sample_volume(sample, tick_norm);
						float_to_int((float)freq * db_snd->engine_pitch_modifier, &freq);
						break;
					case 6: /* GEARBOX_WHINE */
					{
						float gear_norm = clampf_01(fabsf(model->gearbox_rpm) * inv_max_rpm);
						vol = get_car_sound_sample_volume(sample, gear_norm) * gear_norm;
						break;
					}
					case 7: /* SUPERCHARGER */
						vol = load_norm * sample->max_volume * model->accelerator_position * (1.0f - rpm_norm);
						break;
					case 8: /* TURBO */
						if (db_eng->max_turbo_pressure > 0.0f)
							vol = (model->turbo_pressure / db_eng->max_turbo_pressure) * sample->max_volume;
						else
							vol = 0.0f;
						freq += (int)((float)freq * 0.5f * (model->turbo_rpm * 1e-5f));
						break;
					case 9: /* WIND_NOISE */
					{
						float sp_ratio = (car->data_d8 > 0.001f) ? (speed_abs / car->data_d8) : 0.0f;
						freq = (int)((float)freq * (1.0f + speed_abs * 0.0033333334f));
						vol = sp_ratio * (1.0f - model->slip_streaming_effect) * sample->max_volume;
						break;
					}
				}

				freq = clamp_freq(freq);
				vol = clampf_01(vol);

				for (p = 0; p < car_sound_num_players; p++)
				{
					if (cs->engine_inst[type][p])
					{
						float bvol = get_balanced_volume_for_sound_instance(cs->engine_inst[type][p], vol);
						set_sound_instance_volume(cs->engine_inst[type][p], bvol);
						set_sound_instance_frequency(cs->engine_inst[type][p], (DWORD)freq);
					}
				}
			}

			for (p = 0; p < car_sound_num_players; p++)
			{
				if (cs->engine_group[p])
				{
					set_sound_group_position(cs->engine_group[p], &car->viewpoint.position);
					set_sound_group_velocity(cs->engine_group[p], &car->velocity);
				}
			}
		}

		update_car_tyre_sounds(cs);
	}
}
