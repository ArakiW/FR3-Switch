/* Decompilation of \fr3\source\entity\mobile\vehicle\car\cr_updt.c
 * Original Dec 20 2004 range: 0x4dfef0..0x4e0d70 (LP64-safe C11 for AArch64 Switch).
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <debug.h>
#include <entity.h>
#include <ent_data.h>
#include <vector.h>
#include <matrix.h>
#include <gameflow.h>
#include <ai.h>
#include <rgb.h>
#include <partemit.h>
#include <obj3d.h>

#define NUM_WHEELS 4
#define NUM_DEPTHS 5
#define CAR_NAME_LENGTH 32
#define CAR_FILENAME_LENGTH 16
#define LIVERY_NAME_LENGTH 16
#define MAX_CAR_LIVERIES 13

#define CLAMP(x, lo, hi) ((x) < (lo) ? (lo) : (x) > (hi) ? (hi) : (x))

/* Canonical LP64 OBJECT_3D_INSTANCE / INSTANCE_3D (sizeof = 0xb0) */
typedef struct
{
	void *parent;
	object_3d_id_number scene_id;
	char _lp64_pad_0[0x8];
	VIEWPOINT vp;
	char _lp64_pad_1[0x20];
	unsigned int visible : 1;
	unsigned int flags_1 : 31;
	char _lp64_tail_pad[0x38];
} CR_INSTANCE_3D;
_Static_assert(__builtin_offsetof(CR_INSTANCE_3D, parent) == 0x0, "LP64 offset mismatch: CR_INSTANCE_3D.parent");
_Static_assert(__builtin_offsetof(CR_INSTANCE_3D, scene_id) == 0x8, "LP64 offset mismatch: CR_INSTANCE_3D.scene_id");
_Static_assert(__builtin_offsetof(CR_INSTANCE_3D, vp) == 0x14, "LP64 offset mismatch: CR_INSTANCE_3D.vp");
_Static_assert(sizeof(CR_INSTANCE_3D) == 0xb0, "LP64 sizeof mismatch: CR_INSTANCE_3D");

/* Canonical LP64 BODY_DATA / PHYSICS_STATE (no pointers, identical ILP32/LP64 layout) */
typedef struct
{
	VIEWPOINT attitude[NUM_DEPTHS];
	VIEWPOINT delta_attitude[NUM_DEPTHS];
	VIEWPOINT body_inertia_tensor;
	VIEWPOINT inverse_body_inertia_tensor;
	VIEWPOINT inverse_world_inertia_tensor[NUM_DEPTHS];
	VECTOR torque[NUM_DEPTHS];
	VECTOR linear_force[NUM_DEPTHS];
	VECTOR angular_momentum[NUM_DEPTHS];
	VECTOR angular_velocity[NUM_DEPTHS];
	VECTOR position_cm[NUM_DEPTHS];
	VECTOR velocity_cm[NUM_DEPTHS];
	VECTOR acceleration_cm[NUM_DEPTHS];
} CR_BODY_DATA;
_Static_assert(__builtin_offsetof(CR_BODY_DATA, position_cm) == 0x580, "LP64 offset mismatch: CR_BODY_DATA.position_cm");

/* Canonical LP64 CAR_WHEEL_POINT (sizeof = 0x118) */
typedef struct
{
	VECTOR position[NUM_DEPTHS];
	VECTOR offset;
	char _lp64_tail_pad[0xb8];
} CR_WHEEL_POINT;
_Static_assert(__builtin_offsetof(CR_WHEEL_POINT, offset) == 0x50, "LP64 offset mismatch: CR_WHEEL_POINT.offset");
_Static_assert(sizeof(CR_WHEEL_POINT) == 0x118, "LP64 sizeof mismatch: CR_WHEEL_POINT");

/* Canonical LP64 RIGID_BODY / CAR_PHYSICS (sizeof = 0xe8) */
typedef struct
{
	signed char index;
	unsigned char type;
	unsigned char active_flag;
	char _lp64_pad_0[0x3d];
	CR_BODY_DATA *body_data;
	char _lp64_pad_1[0x78];
	CR_WHEEL_POINT *wheels;
	char _lp64_tail_pad[0x20];
} CR_RIGID_BODY;
_Static_assert(__builtin_offsetof(CR_RIGID_BODY, index) == 0x0, "LP64 offset mismatch: CR_RIGID_BODY.index");
_Static_assert(__builtin_offsetof(CR_RIGID_BODY, active_flag) == 0x2, "LP64 offset mismatch: CR_RIGID_BODY.active_flag");
_Static_assert(__builtin_offsetof(CR_RIGID_BODY, body_data) == 0x40, "LP64 offset mismatch: CR_RIGID_BODY.body_data");
_Static_assert(__builtin_offsetof(CR_RIGID_BODY, wheels) == 0xc0, "LP64 offset mismatch: CR_RIGID_BODY.wheels");
_Static_assert(sizeof(CR_RIGID_BODY) == 0xe8, "LP64 sizeof mismatch: CR_RIGID_BODY");

/* Canonical LP64 CAR_MODEL (sizeof = 0x168) */
typedef struct
{
	CR_RIGID_BODY *physics;
	char _lp64_pad_0[0x24];
	float seperate_accelerator_position;
	float seperate_brake_position;
	float accelerator_position;
	float brake_position;
	float hand_brake_position;
	float clutch_position;
	float raw_steering_position;
	float steering_position;
	char _lp64_tail_pad[0x11c];
} CR_CAR_MODEL;
_Static_assert(__builtin_offsetof(CR_CAR_MODEL, physics) == 0x0, "LP64 offset mismatch: CR_CAR_MODEL.physics");
_Static_assert(__builtin_offsetof(CR_CAR_MODEL, seperate_accelerator_position) == 0x2c, "LP64 offset mismatch: CR_CAR_MODEL.seperate_accelerator_position");
_Static_assert(__builtin_offsetof(CR_CAR_MODEL, seperate_brake_position) == 0x30, "LP64 offset mismatch: CR_CAR_MODEL.seperate_brake_position");
_Static_assert(__builtin_offsetof(CR_CAR_MODEL, accelerator_position) == 0x34, "LP64 offset mismatch: CR_CAR_MODEL.accelerator_position");
_Static_assert(__builtin_offsetof(CR_CAR_MODEL, brake_position) == 0x38, "LP64 offset mismatch: CR_CAR_MODEL.brake_position");
_Static_assert(__builtin_offsetof(CR_CAR_MODEL, steering_position) == 0x48, "LP64 offset mismatch: CR_CAR_MODEL.steering_position");
_Static_assert(sizeof(CR_CAR_MODEL) == 0x168, "LP64 sizeof mismatch: CR_CAR_MODEL");

/* Canonical LP64 CAR_STATE (sizeof = 0x350) */
typedef struct
{
	char _lp64_pad_0[0x20c];
	int current_vertex;
	char _lp64_pad_1[0x18];
	float total_interpolant;
	float interpolant;
	char _lp64_pad_2[0x110];
	unsigned char gameplay_modification_flags[7];
	unsigned char gameplay_modification_overrides[7];
	char _lp64_tail_pad[0x2];
} CR_CAR_STATE;
_Static_assert(__builtin_offsetof(CR_CAR_STATE, current_vertex) == 0x20c, "LP64 offset mismatch: CR_CAR_STATE.current_vertex");
_Static_assert(__builtin_offsetof(CR_CAR_STATE, total_interpolant) == 0x228, "LP64 offset mismatch: CR_CAR_STATE.total_interpolant");
_Static_assert(__builtin_offsetof(CR_CAR_STATE, interpolant) == 0x22c, "LP64 offset mismatch: CR_CAR_STATE.interpolant");
_Static_assert(__builtin_offsetof(CR_CAR_STATE, gameplay_modification_flags) == 0x340, "LP64 offset mismatch: CR_CAR_STATE.gameplay_modification_flags");
_Static_assert(__builtin_offsetof(CR_CAR_STATE, gameplay_modification_overrides) == 0x347, "LP64 offset mismatch: CR_CAR_STATE.gameplay_modification_overrides");
_Static_assert(sizeof(CR_CAR_STATE) == 0x350, "LP64 sizeof mismatch: CR_CAR_STATE");

/* Exact layout matching fr3/source/database/db_car.h */
typedef struct
{
	char name[LIVERY_NAME_LENGTH];
	int type;
} CR_CAR_LIVERY;

typedef struct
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
	CR_CAR_LIVERY liveries[MAX_CAR_LIVERIES];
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
	void *engine;
	void *gearbox;
	int unknown;
	void *front_tyre;
	void *back_tyre;
} CR_DATABASE_CAR;

typedef struct
{
	float time;
	float prev_time;
	float latest[3];    /* throttle, steering, brake */
	float previous[3];
} CR_NETWORK_CONTROL;

/* External engine globals */
extern CR_CAR_STATE car_states[];
extern float data_5948a4;       /* physics step delta time */
extern int data_5925e8;         /* secondary LCG PRNG state */

/* External engine functions */
extern void update_ai_car_model(ENTITY *car_en);
extern void update_car_boost(ENTITY *car_en);
extern void update_mobile_interpolant_and_vertex(ENTITY *en);
extern void check_next_trigger(ENTITY *car_en, int force);
extern int get_car_passed_interpolant(ENTITY *en, float interpolant);
extern void compare_and_set_current_ghost_record_with_best_ghost_record(ENTITY *car_en);
extern void update_car_wheel_effects(ENTITY *car_en);
extern void update_car_engine_effects(ENTITY *car_en);
extern void reset_car_effects(ENTITY *car_en);
extern void slerp_quaternion(VECTOR *result, VECTOR *from, VECTOR *to, float t);
extern void convert_quaternion_to_matrix(VIEWPOINT *result, VECTOR *q);
extern float vector_xyz_sqr_magnitude(VECTOR *vector);
extern float func_529d60(float interpolant, int vertex);
extern float func_529ec0(float interpolant, int vertex, VECTOR *position);
extern float get_model_max_steering_angle(void *control, float speed);
extern void particle_emitter_enable(PARTICLE_EMITTER_TYPE *type);
extern void reset_particle_emitter_type(PARTICLE_EMITTER_TYPE *type);
extern void particle_emitter_set_position(PARTICLE_EMITTER_TYPE *type, VECTOR *position);
extern void particle_emitter_set_velocity(PARTICLE_EMITTER_TYPE *type, VECTOR *velocity);
extern void particle_emitter_set_size(PARTICLE_EMITTER_TYPE *type, unsigned int slot, float start_size, float end_size);
extern void particle_emitter_set_colour(PARTICLE_EMITTER_TYPE *type, unsigned int slot, RGB_COLOUR start_colour, RGB_COLOUR end_colour, int set_alpha);
extern float func_492ae0(void);
extern void func_501870(CR_RIGID_BODY *rb, int active);
extern void stop_car_model(CR_CAR_MODEL *car_model);
extern void *assign_object_fader(ENTITY *en, int type, float fader_duration, float fader_cycles, float fader_min, float fader_max,
	void (*function)(void *data), void *data);
extern void set_application_car_object_translucency_value(ENTITY *en, int player_index, float translucency);

/* Forward declarations */
static void update_car_entity_fn(ENTITY *car_en);
static void update_car_offsets(ENTITY *car_en);
static void update_car_boost_strength(ENTITY *car_en);
static void update_car_boost_flames(ENTITY *car_en);
static void update_network_car_steering(ENTITY *car_en);
static void update_network_car_brake(ENTITY *car_en);
static void update_network_car_accelerator(ENTITY *car_en);
void func_4e0ca0(ENTITY *car_en);
void func_4e0cf0(ENTITY *car_en);
void func_4e0d40(ENTITY *car_en);

/* FUNCTION: 0x4dfef0 */
static void update_car_entity_fn(ENTITY *car_en)
{
	CAR_ENTITY *raw = (CAR_ENTITY *)car_en->data;
	CR_CAR_MODEL *car_model;
	CR_INSTANCE_3D *inst;
	int physics_id;

	fn_get_entity_parent[car_en->type][LIST_TYPE_CAR](car_en, LIST_TYPE_CAR);

	raw->data_23c[0] = 1.0f;
	raw->data_23c[1] = 1.0f;

	car_model = (CR_CAR_MODEL *)raw->data_c0;
	physics_id = car_model->physics->index;
	if (physics_id > -1)
	{
		CR_CAR_STATE *state = &car_states[physics_id];

		memcpy(state->gameplay_modification_overrides, state->gameplay_modification_flags, 7);
		state->total_interpolant = raw->total_interpolant;
		state->interpolant = raw->interpolant;
		state->current_vertex = raw->current_vertex;
	}

	inst = (CR_INSTANCE_3D *)raw->instance;
	if (!inst->visible)
	{
		reset_car_effects(car_en);
		return;
	}

	if (raw->data_1f4 != 1 && func_49c660() == 3)
	{
		raw->race_time += data_5948a4;
	}

	if (raw->update_function)
	{
		raw->update_function(car_en);
	}

	update_car_boost_strength(car_en);

	switch (raw->control_type)
	{
		case 1:
		case 2:
			update_ai_car_model(car_en);
			update_car_boost(car_en);
			break;

		case 3:
		{
			VIEWPOINT vp;
			VECTOR base_pos;
			VECTOR q;
			float dt_norm;
			float net_age;

			copy_matrix(&vp, &raw->viewpoint);
			base_pos = vp.position;

			if (raw->network_time_length > 0.0f)
				dt_norm = data_5948a4 / raw->network_time_length;
			else
				dt_norm = 0.0f;

			raw->network_time += dt_norm;
			if (raw->network_time >= 1.0f)
				raw->network_time = 1.0f;

			slerp_quaternion(&q, &raw->network_start_rotation, &raw->network_rotation, raw->network_time);
			convert_quaternion_to_matrix(&vp, &q);
			copy_matrix(&inst->vp, &vp);

			memcpy(&net_age, &raw->data_128, sizeof(float));
			net_age += data_5948a4;
			memcpy(&raw->data_128, &net_age, sizeof(float));

			if (net_age >= 2.0f)
			{
				if (car_model->physics->active_flag)
					func_4e0ca0(car_en);
			}
			else
			{
				if (!car_model->physics->active_flag && func_49c660() == 3)
					func_4e0cf0(car_en);

				if (vector_xyz_sqr_magnitude(&raw->network_position_correction) < 0.01f)
				{
					inst->vp.position = raw->viewpoint.position;
				}
				else
				{
					VECTOR delta;
					float step = -(data_5948a4 * 2.0f);

					delta.x = raw->network_position_error.x * step;
					delta.y = raw->network_position_error.y * step;
					delta.z = raw->network_position_error.z * step;
					delta.w = raw->network_position_error.w * step;

					raw->network_position_correction.x += delta.x;
					raw->network_position_correction.y += delta.y;
					raw->network_position_correction.z += delta.z;
					raw->network_position_correction.w += delta.w;

					if (vector_xyz_sqr_magnitude(&raw->network_position_correction) > vector_xyz_sqr_magnitude(&delta))
					{
						inst->vp.position.x = base_pos.x + raw->network_position_correction.x;
						inst->vp.position.y = base_pos.y + raw->network_position_correction.y;
						inst->vp.position.z = base_pos.z + raw->network_position_correction.z;
						inst->vp.position.w = base_pos.w + raw->network_position_correction.w;
					}
					else
					{
						inst->vp.position = base_pos;
					}
				}
			}

			update_network_car_steering(car_en);
			update_network_car_brake(car_en);
			update_network_car_accelerator(car_en);
			break;
		}

		case 4:
		case 5:
		case 6:
			break;

		default:
			set_error_location(__FILE__, __LINE__, 0);
			error_printf("Illegal car_control_type: %d", raw->control_type);
			break;
	}

	update_mobile_interpolant_and_vertex(car_en);

	if (raw->data_1f4 == -1 && raw->total_interpolant > 0.0f)
	{
		raw->data_1f4 = 0;
	}

	update_car_offsets(car_en);

	if (raw->data_1f4 == 0 && func_49c660() == 3)
	{
		raw->lap_time += data_5948a4;
		check_next_trigger(car_en, 0);
		if (fn_get_entity_first_child[car_en->type][LIST_TYPE_GHOST](car_en, LIST_TYPE_GHOST))
		{
			if (get_car_passed_interpolant(car_en, 0.0f))
			{
				compare_and_set_current_ghost_record_with_best_ghost_record(car_en);
			}
		}
	}

	update_car_wheel_effects(car_en);
	update_car_engine_effects(car_en);
}

/* FUNCTION: 0x4e03e0 (overload_car_update_functions) */
void func_4e03e0(void)
{
	fn_update_entity[ENTITY_TYPE_CAR] = update_car_entity_fn;
}

/* FUNCTION: 0x4e03f0 */
static void update_car_offsets(ENTITY *car_en)
{
	CAR_ENTITY *raw = (CAR_ENTITY *)car_en->data;
	float interpolant = raw->interpolant;
	int vertex = raw->current_vertex;
	float rl_offset;
	float offset;

	rl_offset = func_529d60(interpolant, vertex);
	offset = func_529ec0(interpolant, vertex, &raw->viewpoint.position);
	raw->racing_line_offset = rl_offset;
	raw->previous_offset = raw->offset;
	raw->offset = offset;
}

/* FUNCTION: 0x4e0460 */
void update_driver_inputs_to_car(ENTITY *car_en, AI_ACTION *action)
{
	CAR_ENTITY *raw = (CAR_ENTITY *)car_en->data;
	CR_CAR_MODEL *car_model = (CR_CAR_MODEL *)raw->data_c0;
	CR_DATABASE_CAR *car_db = (CR_DATABASE_CAR *)raw->data_208;
	float max_decel = raw->maximum_deceleration;
	float accel_input = 0.0f;
	float brake_input = 0.0f;
	float steer_input = 0.0f;
	float max_steer;

	if (max_decel > 0.0f)
	{
		accel_input = CLAMP(action->acceleration / max_decel, 0.0f, 1.0f);
		brake_input = CLAMP((float)fabs(action->braking) / max_decel, 0.0f, 1.0f);
	}

	max_steer = get_model_max_steering_angle(car_db->control, 0.0f);
	if (action)
	{
		VECTOR xv = raw->viewpoint.xv;
		float dot = vector_xyz_dot_product_function(&xv, &action->steering);
		float clamped = CLAMP(dot, -max_steer, max_steer);

		steer_input = clamped / max_steer;
	}
	else
	{
		set_error_location(__FILE__, __LINE__, 0);
		error_printf("No AI Steering!");
	}

	memcpy(&raw->data_fc, &accel_input, sizeof(float));
	raw->data_e0 = brake_input;
	memcpy(raw->data_f8, &steer_input, sizeof(float));

	if (accel_input > 0.0f)
	{
		car_model->seperate_brake_position = 0.0f;
		car_model->seperate_accelerator_position = accel_input;
	}
	else
	{
		car_model->seperate_accelerator_position = 0.0f;
		car_model->seperate_brake_position = brake_input;
	}
	car_model->steering_position = steer_input;
}

/* FUNCTION: 0x4e0660 */
static void update_car_boost_strength(ENTITY *car_en)
{
	CAR_ENTITY *raw = (CAR_ENTITY *)car_en->data;
	float speed = raw->speed;
	float boost_time = raw->boost_time;
	float strength = raw->data_220;

	if (speed >= 15.0f && boost_time > 0.0f)
	{
		strength += data_5948a4 * 4.0f;
		if (strength >= 1.0f)
			strength = 1.0f;
	}
	else
	{
		strength -= data_5948a4;
		if (strength <= 0.0f)
			strength = 0.0f;
	}

	raw->data_220 = strength;
	update_car_boost_flames(car_en);
}

/* FUNCTION: 0x4e0750 */
static void update_car_boost_flames(ENTITY *car_en)
{
	CAR_ENTITY *raw = (CAR_ENTITY *)car_en->data;
	CR_CAR_MODEL *car_model = (CR_CAR_MODEL *)raw->data_c0;
	VECTOR zero_vel = { 0.0f, 0.0f, 0.0f, 0.0f };
	float strength = raw->data_220;

	if (strength > 0.0f && car_model->physics->active_flag != 0)
	{
		CR_RIGID_BODY *rb = car_model->physics;
		VECTOR pos;
		float start_size;
		float end_size;
		RGB_COLOUR start_colour;
		RGB_COLOUR end_colour;
		int r;

		particle_emitter_enable((PARTICLE_EMITTER_TYPE *)raw->data_308);
		particle_emitter_enable((PARTICLE_EMITTER_TYPE *)raw->data_30c);

		pos.x = rb->body_data->position_cm[0].x + rb->wheels[2].offset.x;
		pos.y = rb->body_data->position_cm[0].y + rb->wheels[2].offset.y;
		pos.z = rb->body_data->position_cm[0].z + rb->wheels[2].offset.z;
		pos.w = rb->body_data->position_cm[0].w + rb->wheels[2].offset.w;
		particle_emitter_set_position((PARTICLE_EMITTER_TYPE *)raw->data_308, &pos);

		pos.x = rb->body_data->position_cm[0].x + rb->wheels[3].offset.x;
		pos.y = rb->body_data->position_cm[0].y + rb->wheels[3].offset.y;
		pos.z = rb->body_data->position_cm[0].z + rb->wheels[3].offset.z;
		pos.w = rb->body_data->position_cm[0].w + rb->wheels[3].offset.w;
		particle_emitter_set_position((PARTICLE_EMITTER_TYPE *)raw->data_30c, &pos);

		particle_emitter_set_velocity((PARTICLE_EMITTER_TYPE *)raw->data_308, &zero_vel);
		particle_emitter_set_velocity((PARTICLE_EMITTER_TYPE *)raw->data_30c, &zero_vel);

		data_5925e8 = data_5925e8 * 1103515245 + 12345;
		r = (data_5925e8 >> 16) & 0x7fff;
		start_size = (float)r * (1.0f / 32767.0f) * 0.015f + 0.06f;

		data_5925e8 = data_5925e8 * 1103515245 + 12345;
		r = (data_5925e8 >> 16) & 0x7fff;
		end_size = (float)r * (1.0f / 32767.0f) * 0.025f + 0.25f;

		particle_emitter_set_size((PARTICLE_EMITTER_TYPE *)raw->data_308, 0, start_size, end_size);
		particle_emitter_set_size((PARTICLE_EMITTER_TYPE *)raw->data_30c, 0, start_size, end_size);

		start_colour.b = 0xff;
		start_colour.g = 0xff;
		start_colour.r = 0xff;
		start_colour.a = (unsigned char)(int)(strength * 192.0f);

		end_colour.b = 0xc2;
		end_colour.g = 0xa4;
		end_colour.r = 0x4d;
		end_colour.a = (unsigned char)(int)(strength * 32.0f);

		particle_emitter_set_colour((PARTICLE_EMITTER_TYPE *)raw->data_308, 0, start_colour, end_colour, 1);
		particle_emitter_set_colour((PARTICLE_EMITTER_TYPE *)raw->data_30c, 0, start_colour, end_colour, 1);
	}
	else
	{
		reset_particle_emitter_type((PARTICLE_EMITTER_TYPE *)raw->data_308);
		reset_particle_emitter_type((PARTICLE_EMITTER_TYPE *)raw->data_30c);
	}
}

/* FUNCTION: 0x4e09f0 */
static void update_network_car_steering(ENTITY *car_en)
{
	CAR_ENTITY *raw = (CAR_ENTITY *)car_en->data;
	CR_NETWORK_CONTROL *nc = (CR_NETWORK_CONTROL *)raw->network_control;
	float dt = nc->time - nc->prev_time;
	float latest = nc->latest[1];
	float prev = nc->previous[1];
	float t = (dt > 0.0f) ? ((func_492ae0() - latest) / dt) : 0.0f;
	float val = (latest - prev) * t + latest;

	if (prev > 0.0f)
		val = CLAMP(val, 0.0f, 1.0f);
	else if (prev < 0.0f)
		val = CLAMP(val, -1.0f, 0.0f);
	else
		val = CLAMP(val, -1.0f, 1.0f);

	((CR_CAR_MODEL *)raw->data_c0)->steering_position = val;
}

/* FUNCTION: 0x4e0b40 */
static void update_network_car_brake(ENTITY *car_en)
{
	CAR_ENTITY *raw = (CAR_ENTITY *)car_en->data;
	CR_NETWORK_CONTROL *nc = (CR_NETWORK_CONTROL *)raw->network_control;
	float dt = nc->time - nc->prev_time;
	float latest = nc->latest[2];
	float prev = nc->previous[2];
	float t = (dt > 0.0f) ? ((func_492ae0() - latest) / dt) : 0.0f;
	float val = CLAMP((latest - prev) * t + latest, 0.0f, 1.0f);

	((CR_CAR_MODEL *)raw->data_c0)->accelerator_position = val;
}

/* FUNCTION: 0x4e0bf0 */
static void update_network_car_accelerator(ENTITY *car_en)
{
	CAR_ENTITY *raw = (CAR_ENTITY *)car_en->data;
	CR_NETWORK_CONTROL *nc = (CR_NETWORK_CONTROL *)raw->network_control;
	float dt = nc->time - nc->prev_time;
	float latest = nc->latest[0];
	float prev = nc->previous[0];
	float t = (dt > 0.0f) ? ((func_492ae0() - latest) / dt) : 0.0f;
	float val = CLAMP((latest - prev) * t + latest, 0.0f, 1.0f);

	((CR_CAR_MODEL *)raw->data_c0)->brake_position = val;
}

/* FUNCTION: 0x4e0ca0 */
void func_4e0ca0(ENTITY *car_en)
{
	CR_CAR_MODEL *car_model = (CR_CAR_MODEL *)((CAR_ENTITY *)car_en->data)->data_c0;

	func_501870(car_model->physics, 0);
	stop_car_model(car_model);
	assign_object_fader(car_en, 4, 1.0f, 1.0f, 0.5f, 1.0f, NULL, NULL);
}

/* FUNCTION: 0x4e0cf0 */
void func_4e0cf0(ENTITY *car_en)
{
	CR_CAR_MODEL *car_model = (CR_CAR_MODEL *)((CAR_ENTITY *)car_en->data)->data_c0;

	func_501870(car_model->physics, 1);
	assign_object_fader(car_en, 2, 1.0f, 1.0f, 0.5f, 1.0f, (void (*)(void *))func_4e0d40, car_en);
}

/* FUNCTION: 0x4e0d40 */
void func_4e0d40(ENTITY *car_en)
{
	((CAR_ENTITY *)car_en->data)->translucency = 1.0f;
	set_application_car_object_translucency_value(car_en, 0, 1.0f);
	set_application_car_object_translucency_value(car_en, 1, 1.0f);
}
