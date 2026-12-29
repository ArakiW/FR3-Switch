/* \fr3\source\physics\phy_coll.c (decompiled from 516_phy_coll.asm, Dec20 0x501aa0..0x508671).
 * Clean, functionally equivalent, LP64-safe C11 for Nintendo Switch (AArch64).
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <float.h>
#include <math.h>
#include <debug.h>
#include <db_track.h>
#include <entity.h>
#include <ent_data.h>
#include <flag582ab0.h>
#include <gp_misc.h>
#include <linklist.h>
#include <matrix.h>
#include <obj3d.h>
#include <trackdb.h>
#include <vector.h>

#define PHY_COLL_LOG_FILE "logfile\\friction.log"
#define PHY_COLL_SRC_FILE "\\fr3\\source\\physics\\phy_coll.c"
#define NUM_DEPTHS 5
#define NUM_WHEELS 4
#define NUM_ACTIVE_LISTS 10
#define MAX_PHYSICS_OBJECTS 64
#define MAX_WORLD_SPHERES 30
#define DATABASE_NAME_LENGTH 20
#define NUMBER_OF_GEARS 10
#define NUMBER_OF_LATERAL_COLUMNS 21
#define NUMBER_OF_LONGITUDINAL_COLUMNS 11
#define TRACK_SURFACE_TABLE_SIZE 256

#define CLAMP(x, lo, hi) ((x) < (lo) ? (lo) : ((x) > (hi) ? (hi) : (x)))
#define CAR_STATE_PTR(id) ((id) > -1 ? &car_states[(id)] : NULL)
#define RANDOM_NUMBER() (data_5925ec = data_5925ec * 1103515245 + 12345, (data_5925ec >> 16) & 0x7fff)

/* =========================================================================
 * Canonical LP64 engine & physics structs (matching fr3_physics.c / lp64_unify.py)
 * ========================================================================= */

typedef struct
{
	unsigned int database : 8;
	unsigned int type : 4;
	unsigned int scene : 4;
	unsigned int number : 16;
} OBJECT_3D_ID;

typedef struct
{
	unsigned char b;
	unsigned char g;
	unsigned char r;
	unsigned char a;
} RGB_COLOUR_MAT;

typedef struct PHYSICS_POINT_MASS_STRUCT
{
	int type;
	VECTOR position;
	float mass;
	struct PHYSICS_POINT_MASS_STRUCT *next;
} PHYSICS_POINT_MASS;

typedef struct COLLISION_SPHERE_STRUCT
{
	VECTOR position;
	float radius;
	struct COLLISION_SPHERE_STRUCT *next;
} COLLISION_SPHERE;

typedef struct
{
	VECTOR position;
	float radius;
} SPHERE_TEST;

typedef struct DATABASE_BODY_STRUCT
{
	char generic_body_flag;
	char name[DATABASE_NAME_LENGTH];
	struct DATABASE_BODY_STRUCT *inherit_data;
	char open_top;
	PHYSICS_POINT_MASS *point_mass_list;
	void *aerofoil_list;
	COLLISION_SPHERE *collision_sphere_list;
	float bumper_height[3];
	float fuel_tank_capacity;
	float model_cd_factor;
	float model_downforce_factor;
	float overall_mass;
	float mass_scaling_factor;
	VECTOR dimensions;
	char object_3d_shape_name[DATABASE_NAME_LENGTH];
	OBJECT_3D_ID database_id;
	OBJECT_3D_ID sub_object_id;
} DATABASE_BODY;

typedef struct
{
	float unknown;
	float front;
	float rear;
} SETUP_PAIR;

typedef struct
{
	int type;
	float position[4];
	float mass;
	float unknown;
} SETUP_MASS;

typedef struct DATABASE_SETUP_STRUCT
{
	char name[DATABASE_NAME_LENGTH];
	char number_of_gears;
	float relaxation_length;
	float gearing[NUMBER_OF_GEARS];
	SETUP_PAIR brake_pad_friction;
	float brake_distribution;
	SETUP_PAIR aerofoil_angles;
	SETUP_PAIR car_ground_clearance;
	SETUP_PAIR anti_rollbar_stiffness;
	SETUP_PAIR anti_dive_stiffness;
	SETUP_PAIR suspension_moe;
	SETUP_PAIR suspension_damping;
	SETUP_PAIR suspension_natural_length;
	SETUP_PAIR suspension_natural_length_reciprocal;
	SETUP_PAIR suspension_min_extension;
	SETUP_PAIR suspension_max_extension;
	SETUP_PAIR suspension_upper_tie_length;
	SETUP_PAIR suspension_lower_tie_length;
	SETUP_PAIR suspension_inner_tie_spacing;
	SETUP_PAIR suspension_outer_tie_spacing;
	SETUP_PAIR wheel_spacing;
	SETUP_PAIR wheel_toe_in;
	SETUP_MASS mass;
} DATABASE_SETUP;

typedef float LONGITUDINAL_ROW[NUMBER_OF_LONGITUDINAL_COLUMNS];
typedef float LATERAL_ROW[NUMBER_OF_LATERAL_COLUMNS];

typedef struct DATABASE_TYRE_STRUCT
{
	char name[DATABASE_NAME_LENGTH];
	struct DATABASE_TYRE_STRUCT *parent;
	float road_magic_grip_number;
	float offroad_magic_grip_number;
	float wet_magic_grip_percentage;
	float tyre_grip_depth;
	float radius;
	float tyre_patch_length;
	float width;
	float mass;
	float one_over_mass;
	float one_over_radius;
	float rolling_resistance;
	LONGITUDINAL_ROW *longitudinal_combined_values;
	LATERAL_ROW *lateral_combined_values;
	float *vertical_load;
	float *camber_thrust;
	void *sound_info;
} DATABASE_TYRE;

typedef struct DATABASE_MATERIAL_STRUCT
{
	char name[DATABASE_NAME_LENGTH];
	char sparkable;
	char moveable;
	float mass_scaling_factor;
	OBJECT_3D_ID sub_object_id;
	OBJECT_3D_ID resettable_sub_object_id;
	RGB_COLOUR_MAT colour;
} DATABASE_MATERIAL;

typedef struct
{
	int id;
	int type;
} TEXTURE_SURFACE_STRUCT;

typedef struct
{
	int rumble_type;
	int type;
	char material;
	char surface_scale_bumps;
	char valid_racing_surface;
	float friction;
	float drag;
	float bump_amplitude;
	float bump_frequency;
	float wetness;
	float surface_ai_grip_modifier;
} SURFACE_STRUCT;

typedef struct
{
	char name[16];
	int type;
} CAR_LIVERY_DB;

typedef struct DATABASE_CAR_STRUCT
{
	char car_id;
	char approved;
	char number_of_liveries;
	char name[32];
	char token_filename[16];
	char challenge_filename[16];
	int text_enum;
	int token_text_enum;
	int short_text_enum;
	CAR_LIVERY_DB liveries[13];
	int car_group_type;
	int time_car_group_type;
	int challenge_theme_type;
	int speech_type;
	float approximate_top_speed;
	float ai_lateral_grip_modifier;
	float camera_collision_sphere_radius;
	float performance[8];
	short model_year;
	DATABASE_BODY *body;
	void *brake;
	DATABASE_SETUP *setup;
	void *sound;
	void *control;
	void *engine;
	void *gearbox;
	int unknown;
	DATABASE_TYRE *front_tyre;
	DATABASE_TYRE *back_tyre;
} DATABASE_CAR;

typedef struct
{
	VIEWPOINT world_friction_attitude;
	VECTOR original_position;
	VECTOR world_original_position;
	VECTOR friction_vector;
	VECTOR raw_applied_force;
	VECTOR dynamic_actual_applied_force;
	VECTOR actual_applied_force;
	float x_fmax;
	float z_fmax;
	float friction_max;
	float friction_value;
	float magic_grip_number;
	float gameplay_friction_value_addition;
	float model_camber_angle;
	float world_camber_angle;
	float world_camber_angle_cosine;
	float rpm;
	float delta_wheel_angle;
	float wheel_angle;
	float wheel_heading;
	float slip_angle;
	float slip_ratio;
	float raw_slip_angle;
	float raw_slip_ratio;
	float lateral_wheel_slip_angle;
	float longitudinal_wheel_slip_ratio;
	float delta_extension;
	float spring_tension[NUM_DEPTHS];
	float spring_acceleration[NUM_DEPTHS];
	float spring_damping[NUM_DEPTHS];
	float spring_velocity[NUM_DEPTHS];
	float spring_extension[NUM_DEPTHS];
	unsigned char powered;
	char _pad[3];
} WHEEL_DATA;
_Static_assert(sizeof(WHEEL_DATA) == 0x158, "LP64 sizeof mismatch: WHEEL_DATA");

typedef struct
{
	VECTOR position[NUM_DEPTHS];
	VECTOR world_position;
	int collision_type;
	int texture_index;
	unsigned int texture_id;
	float friction_coe;
	float coefficient_of_restitution;
	VECTOR terrain_normal;
	VECTOR terrain_direction;
	VECTOR terrain_elevation_point;
	VECTOR terrain_look_behind_point;
	VECTOR terrain_look_behind_normal;
	VECTOR terrain_look_ahead_point;
	VECTOR terrain_look_ahead_normal;
	float terrain_gap;
	float terrain_t_value;
	float on_surface_timer;
	float terrain_amplitude;
	float one_over_terrain_gap;
	void *terrain_cache;
	unsigned char terrain_collision;
	WHEEL_DATA *wheel_data;
	unsigned char id;
	unsigned char do_terrain_check;
	unsigned char surface_type;
	unsigned char force_type;
	unsigned char sliding;
	char _lp64_tail_pad[3];
} COLLISION_POINT;
_Static_assert(__builtin_offsetof(COLLISION_POINT, terrain_cache) == 0xf8, "LP64 offset mismatch: COLLISION_POINT.terrain_cache");
_Static_assert(__builtin_offsetof(COLLISION_POINT, terrain_collision) == 0x100, "LP64 offset mismatch: COLLISION_POINT.terrain_collision");
_Static_assert(__builtin_offsetof(COLLISION_POINT, wheel_data) == 0x108, "LP64 offset mismatch: COLLISION_POINT.wheel_data");
_Static_assert(__builtin_offsetof(COLLISION_POINT, id) == 0x110, "LP64 offset mismatch: COLLISION_POINT.id");
_Static_assert(__builtin_offsetof(COLLISION_POINT, do_terrain_check) == 0x111, "LP64 offset mismatch: COLLISION_POINT.do_terrain_check");
_Static_assert(__builtin_offsetof(COLLISION_POINT, surface_type) == 0x112, "LP64 offset mismatch: COLLISION_POINT.surface_type");
_Static_assert(sizeof(COLLISION_POINT) == 0x118, "LP64 sizeof mismatch: COLLISION_POINT");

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
} BODY_DATA;
_Static_assert(sizeof(BODY_DATA) == 0x670, "LP64 sizeof mismatch: BODY_DATA");

typedef struct
{
	VIEWPOINT attitude;
	VIEWPOINT delta_attitude;
	VIEWPOINT body_inertia_tensor;
	VIEWPOINT inverse_body_inertia_tensor;
	VIEWPOINT inverse_world_inertia_tensor;
	VECTOR torque;
	VECTOR linear_force;
	VECTOR angular_momentum;
	VECTOR angular_velocity;
	VECTOR position_cm;
	VECTOR velocity_cm;
	VECTOR acceleration_cm;
} SIMPLE_BODY_DATA;
_Static_assert(sizeof(SIMPLE_BODY_DATA) == 0x1b0, "LP64 sizeof mismatch: SIMPLE_BODY_DATA");

typedef struct RIGID_BODY_STRUCT
{
	signed char id;
	unsigned char type;
	unsigned char active_flag;
	char data_3;
	unsigned char inertial_mass_type;
	unsigned char number_of_collision_points;
	unsigned char collided_count;
	unsigned char next_free_force;
	char *name;
	ENTITY *en;
	float mass;
	float inverse_mass;
	float energy;
	float heading;
	int collision_type;
	union
	{
		void *aerofoils;
		float collision_dot_product;
	};
	float collision_type_range;
	void *body_data;
	VECTOR *velocity;
	VECTOR *position;
	VIEWPOINT *attitude;
	VECTOR centre_of_gravity;
	VECTOR delta_velocity_cm;
	VECTOR physics_angular_damping;
	VECTOR world_centre_of_gravity;
	VECTOR body_data_scaling_vector;
	VECTOR world_angular_velocity_zero_depth;
	COLLISION_POINT *collision_points;
	float x_min;
	float y_min;
	float z_min;
	float x_max;
	float y_max;
	float z_max;
	float physics_linear_damping;
	char _lp64_tail_pad[4];
} RIGID_BODY;
_Static_assert(__builtin_offsetof(RIGID_BODY, en) == 0x10, "LP64 offset mismatch: RIGID_BODY.en");
_Static_assert(__builtin_offsetof(RIGID_BODY, body_data) == 0x40, "LP64 offset mismatch: RIGID_BODY.body_data");
_Static_assert(__builtin_offsetof(RIGID_BODY, velocity) == 0x48, "LP64 offset mismatch: RIGID_BODY.velocity");
_Static_assert(__builtin_offsetof(RIGID_BODY, position) == 0x50, "LP64 offset mismatch: RIGID_BODY.position");
_Static_assert(__builtin_offsetof(RIGID_BODY, attitude) == 0x58, "LP64 offset mismatch: RIGID_BODY.attitude");
_Static_assert(__builtin_offsetof(RIGID_BODY, world_centre_of_gravity) == 0x90, "LP64 offset mismatch: RIGID_BODY.world_centre_of_gravity");
_Static_assert(__builtin_offsetof(RIGID_BODY, body_data_scaling_vector) == 0xa0, "LP64 offset mismatch: RIGID_BODY.body_data_scaling_vector");
_Static_assert(__builtin_offsetof(RIGID_BODY, collision_points) == 0xc0, "LP64 offset mismatch: RIGID_BODY.collision_points");
_Static_assert(sizeof(RIGID_BODY) == 0xe8, "LP64 sizeof mismatch: RIGID_BODY");

typedef struct
{
	VECTOR slip_stream_wind;
	VECTOR world_spheres[MAX_WORLD_SPHERES]; /* o32 0x10..0x1ef -> o64 0x10..0x1ef */
	RIGID_BODY *rb;					/* o32 0x1f0 -> o64 0x1f0 */
	int bucket;						/* o32 0x1f4 -> o64 0x1f8 */
	int active_flag;				/* o32 0x1f8 -> o64 0x1fc */
	int control_type;				/* o32 0x1fc -> o64 0x200 */
	int controller;					/* o32 0x200 -> o64 0x204 */
	int unknown_204;				/* o32 0x204 -> o64 0x208 */
	int current_vertex;				/* o32 0x208 -> o64 0x20c */
	int gear;						/* o32 0x20c -> o64 0x210 */
	int skid_status[NUM_WHEELS];	/* o32 0x210 -> o64 0x214 */
	int object_id;					/* o32 0x220 -> o64 0x224 */
	float total_interpolant;		/* o32 0x224 -> o64 0x228 */
	float interpolant;				/* o32 0x228 -> o64 0x22c */
	float flywheel_rpm;				/* o32 0x22c -> o64 0x230 */
	float unknown_230;				/* o32 0x230 -> o64 0x234 */
	float speed;					/* o32 0x234 -> o64 0x238 */
	float unknown_238;				/* o32 0x238 -> o64 0x23c */
	float average_speed;			/* o32 0x23c -> o64 0x240 */
	float wheel_height[NUM_WHEELS];	/* o32 0x240 -> o64 0x244 */
	float wheel_heading[NUM_WHEELS];/* o32 0x250 -> o64 0x254 */
	float wheel_camber[NUM_WHEELS];	/* o32 0x260 -> o64 0x264 */
	float wheel_rpm[NUM_WHEELS];	/* o32 0x270 -> o64 0x274 */
	float wheel_brake_temp[NUM_WHEELS]; /* o32 0x280 -> o64 0x284 */
	char _lp64_pad_294[4];
	DATABASE_CAR *car_db;			/* o32 0x290 -> o64 0x298 */
	DATABASE_SETUP *setup;			/* o32 0x294 -> o64 0x2a0 */
	void *control;					/* o32 0x298 -> o64 0x2a8 */
	void *brake;					/* o32 0x29c -> o64 0x2b0 */
	DATABASE_BODY *body;			/* o32 0x2a0 -> o64 0x2b8 */
	void *engine;					/* o32 0x2a4 -> o64 0x2c0 */
	void *gearbox;					/* o32 0x2a8 -> o64 0x2c8 */
	int unknown_2ac;				/* o32 0x2ac -> o64 0x2d0 (full ptr in g_physics_car_aux) */
	char _lp64_pad_2d4[4];
	DATABASE_TYRE *tyres[3];		/* o32 0x2b0..0x2b8 -> o64 0x2d8..0x2e8 */
	int unknown_2bc;				/* o32 0x2bc -> o64 0x2f0 (full tyres[3] in g_physics_car_aux) */
	int unknown_2c0;				/* o32 0x2c0 -> o64 0x2f4 (handle id+1 for func_500dd0) */
	int unknown_2c4;				/* o32 0x2c4 -> o64 0x2f8 (full ptr in g_physics_car_aux) */
	int collision_count;			/* o32 0x2c8 -> o64 0x2fc (world_spheres updated flag) */
	int step_clear_fields[9];		/* o32 0x2cc..0x2ec -> o64 0x300..0x320 */
	int unknown_2f0;				/* o32 0x2f0 -> o64 0x324 */
	float collision_sound_timer;	/* o32 0x2f4 -> o64 0x328 (car.c: data_2f4) */
	char _pad_32c[0xc];				/* o32 0x2f8..0x303 -> o64 0x32c..0x337 */
	float unknown_304;				/* o32 0x304 -> o64 0x338 */
	float unknown_308;				/* o32 0x308 -> o64 0x33c */
	unsigned char gameplay_modification_flags[7];     /* o32 0x30c -> o64 0x340 */
	unsigned char gameplay_modification_overrides[7]; /* o32 0x313 -> o64 0x347 */
	unsigned char slot_in_use;		/* o32 0x31a -> o64 0x34e */
	char _lp64_tail_pad[1];
} CAR_STATE;
_Static_assert(__builtin_offsetof(CAR_STATE, world_spheres) == 0x10, "LP64 offset mismatch: CAR_STATE.world_spheres");
_Static_assert(__builtin_offsetof(CAR_STATE, rb) == 0x1f0, "LP64 offset mismatch: CAR_STATE.rb");
_Static_assert(__builtin_offsetof(CAR_STATE, object_id) == 0x224, "LP64 offset mismatch: CAR_STATE.object_id");
_Static_assert(__builtin_offsetof(CAR_STATE, interpolant) == 0x22c, "LP64 offset mismatch: CAR_STATE.interpolant");
_Static_assert(__builtin_offsetof(CAR_STATE, car_db) == 0x298, "LP64 offset mismatch: CAR_STATE.car_db");
_Static_assert(__builtin_offsetof(CAR_STATE, body) == 0x2b8, "LP64 offset mismatch: CAR_STATE.body");
_Static_assert(__builtin_offsetof(CAR_STATE, collision_count) == 0x2fc, "LP64 offset mismatch: CAR_STATE.collision_count");
_Static_assert(__builtin_offsetof(CAR_STATE, step_clear_fields) == 0x300, "LP64 offset mismatch: CAR_STATE.step_clear_fields");
_Static_assert(__builtin_offsetof(CAR_STATE, collision_sound_timer) == 0x328, "LP64 offset mismatch: CAR_STATE.collision_sound_timer");
_Static_assert(sizeof(CAR_STATE) == 0x350, "LP64 sizeof mismatch: CAR_STATE");

typedef struct
{
	DATABASE_MATERIAL *material;
	DATABASE_TYRE *tyres[NUM_WHEELS];
	PHYSICS_POINT_MASS *point_mass_list;
	COLLISION_SPHERE *collision_sphere_list;
	DATABASE_BODY *body;
} PHYSICS_CAR_AUX;

/* Matches gp_misc.c / trackdb.h LP64 OBJECT_3D_INSTANCE layout */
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

/* Matches mo_updt.c / trackini.c TRACK_BOUNDARY_LINE */
struct TRACK_BOUNDARY_LINE
{
	object_3d_id_number id;
	float x;
	float z;
	float direction_x;
	float direction_z;
	float length;
	float unknown_18;
};

typedef struct
{
	VECTOR dir;
	VECTOR normal;
	VECTOR start;
	VECTOR end;
	float length;
	float extra;
} WALL_SEGMENT;

/* =========================================================================
 * External symbols & cross-file physics interface
 * ========================================================================= */

extern CAR_STATE car_states[];
extern PHYSICS_CAR_AUX g_physics_car_aux[MAX_PHYSICS_OBJECTS];
extern float g_phy_coll_stats[4];
extern float data_5948a4; /* rb_delta_time */
extern float data_5948ac; /* 1.0f / rb_delta_time */
extern int data_5925ec;   /* LCG PRNG seed */

extern void FUN_004fb640(RIGID_BODY *rb, ENTITY *en, object_3d_id_number obj_id, int inertial_mass_type, DATABASE_MATERIAL *mat);
extern void func_4fe5c0(VECTOR *point, VECTOR *direction, float force, int flags, RIGID_BODY *rb);
extern void FUN_004ffc40(RIGID_BODY *rb, COLLISION_POINT *cp);
extern int func_501860(void);
extern void func_501870(RIGID_BODY *rb, int active);
extern LINKED_LIST *func_5019c0(int bucket);

extern RIGID_BODY *get_physics_cube(RIGID_BODY *current);
extern void func_4da3d0(ENTITY *en, int a, int b);
extern ENTITY *func_4eaeb0(float interpolant, int offset);
extern void *func_4929f0(void);
extern int func_431d10(void *session, int index);
extern LINKED_LIST_ELEMENT *func_49c790(void);
extern int get_replay_mode(void);
extern float get_object_3d_radius(object_3d_id_number id);
extern int infinite_line_line_2d_intercept(VECTOR start1, VECTOR end1, VECTOR start2, VECTOR end2, VECTOR *intersection, float *t1, float *t2);
extern int get_3d_ground_elevation(VECTOR position, int unused, float *height, VECTOR *normal, void *terrain_cache);
extern unsigned int get_3d_ground_last_elevation_system_texture(void *terrain_cache);
extern void add_sparks(VECTOR *position, VECTOR *normal, VECTOR *velocity, VECTOR *ground, float unused);
extern void play_any_sound(int type, VECTOR *position, VECTOR *velocity, float volume);
extern void *start_vibration(int controller, int type, unsigned char looping);

extern TEXTURE_SURFACE_STRUCT *get_database_track_texture_surface_data(int index);
extern SURFACE_STRUCT *get_database_track_surface_info_data(int index);
extern int get_number_of_track_surfaces(void);
extern SURFACE_STRUCT *get_current_track_surface_info_data(void);

extern void vector_xyz_safe_normalise_function(VECTOR *result, VECTOR *v);
extern void vector_xyz_normalise_given_magnitude_function(VECTOR *result, VECTOR *v, float mag);
extern void vector_xyz_safe_normalise_given_magnitude_function(VECTOR *result, VECTOR *v, float mag);
extern float vector_xyz_magnitude(VECTOR *v);
extern float vector_xyz_sqr_magnitude(VECTOR *v);
extern float vector_xyz_dot_product_function(VECTOR *a, VECTOR *b);
extern float vector_xz_dot_product_function(VECTOR *a, VECTOR *b);
extern void vector_xyz_cross_product_function(VECTOR *result, VECTOR *a, VECTOR *b);
extern float vector_xyz_range(VECTOR *a, VECTOR *b);
extern float vector_xyz_sqr_range(VECTOR *a, VECTOR *b);
extern void copy_matrix(VIEWPOINT *dst, VIEWPOINT *src);
extern void multiply_3d_matrix_vector(VECTOR *result, VIEWPOINT *m, VECTOR *v);
extern void multiply_3d_transpose_matrix_vector(VECTOR *result, VIEWPOINT *m, VECTOR *v);

/* =========================================================================
 * Strong exported globals & internal tables (516_phy_coll.asm)
 * ========================================================================= */

int data_8f20b0[TRACK_SURFACE_TABLE_SIZE]; /* surface type per track texture index */

static int s_use_track_texture_surfaces = 1;  /* Oct06 0x594918 */
static float s_lookahead_speed_scale = 0.125f;/* Oct06 0x594900 */

static float s_ai_coll_lever_x = 0.8f;        /* Oct06 0x59491c */
static float s_ai_coll_lever_y = 0.2f;        /* Oct06 0x594920 */
static float s_ai_coll_lever_z = 1.0f;        /* Oct06 0x594924 */
static float s_car_coll_lever_x = 0.3f;       /* Oct06 0x594928 */
static float s_car_coll_lever_y = 0.2f;       /* Oct06 0x59492c */
static float s_car_coll_lever_z = 0.2f;       /* Oct06 0x594930 */

static float s_wall_lever_x = 0.0f;           /* Oct06 0x594934 */
static float s_wall_lever_y = 0.5f;           /* Oct06 0x594938 */
static float s_wall_lever_z = 0.1f;           /* Oct06 0x59493c */
static float s_wall_lever_z_rear = 0.5f;      /* Oct06 0x594940 */
static float s_wall_drag_min = 40.0f;         /* Oct06 0x594944 */
static float s_wall_drag_max = 1000.0f;       /* Oct06 0x594948 */
static float s_wall_impulse_max = 50000.0f;   /* Oct06 0x59494c */
static float s_impulse_sat_scale = 40000.0f;  /* Oct06 0x594950 */
static float s_restitution_a = 0.05f;         /* Oct06 0x594a2c */
static float s_restitution_b = 0.05f;         /* Oct06 0x594a30 */

/* Cube face / corner lookup tables (Oct06 0x594954..0x594a2b) */
static const int s_face_corners[6][4] = {
	{ 0, 1, 4, 5 },
	{ 0, 1, 2, 3 },
	{ 2, 3, 6, 7 },
	{ 4, 5, 6, 7 },
	{ 0, 2, 4, 6 },
	{ 1, 3, 5, 7 }
};

static const int s_opposite_face[6] = { 2, 3, 0, 1, 5, 4 };

static const int s_corner_faces[8][3] = {
	{ 0, 1, 4 },
	{ 0, 1, 5 },
	{ 1, 2, 4 },
	{ 1, 2, 5 },
	{ 0, 3, 4 },
	{ 0, 3, 5 },
	{ 2, 3, 4 },
	{ 2, 3, 5 }
};

/* =========================================================================
 * Forward declarations
 * ========================================================================= */

void FUN_00501aa0(void);
void FUN_00501ad0(void);
void func_501ae0(void);
void FUN_00501b60(RIGID_BODY *rb, float dt);
void FUN_00501dc0(RIGID_BODY *rb, float dt);
void FUN_005020a0(RIGID_BODY *rb, float dt);
void FUN_00503aa0(RIGID_BODY *rb, LINKED_LIST *other_list, LINKED_LIST_ELEMENT *after_elem, float dt);
void FUN_00505260(RIGID_BODY *rb, float dt);
void func_505c70(void);
void func_506790(void);
int func_507de0(COLLISION_SPHERE *sphere, RIGID_BODY *rb, VECTOR *position);
void FUN_00508550(RIGID_BODY *rb);

static void FUN_00501be0(RIGID_BODY *rb, float dt);
static void FUN_00502640(RIGID_BODY *rb, float dt);
static void FUN_005029d0(RIGID_BODY *rb, float dt);
static void FUN_005034c0(RIGID_BODY *rb, COLLISION_POINT *cp, VECTOR *world_pt);
static void FUN_00503670(RIGID_BODY *rb, COLLISION_POINT *cp, VECTOR *world_pt);
static void FUN_00503820(RIGID_BODY *rb, VECTOR *impulse, VECTOR *r);
static void FUN_00503900(RIGID_BODY *rb, VECTOR *impulse, VECTOR *r);
static void FUN_00504260(RIGID_BODY *rb1, RIGID_BODY *rb2, VECTOR *hit_pt, VECTOR *normal, float pen, int hit_flag, float dt);
static int FUN_00504520(SPHERE_TEST *s1, SPHERE_TEST *s2, VECTOR *out_pt, VECTOR *out_normal, float *out_pen);
static void FUN_005045e0(RIGID_BODY *rb1, RIGID_BODY *rb2, VECTOR *pos1, float pen, VECTOR *rel_pt, VECTOR *normal);
static void FUN_00504aa0(RIGID_BODY *rb1, RIGID_BODY *rb2, VECTOR *pos1, VECTOR *rel_pt, VECTOR *normal, float dt);
static void FUN_005055b0(RIGID_BODY *rb, VECTOR *hit_pt, VECTOR *wall_normal, VECTOR *sphere_pos, float radius, WALL_SEGMENT *seg, float dt);
static int FUN_005056b0(WALL_SEGMENT *seg, VECTOR *sphere_pos, float radius, VECTOR *out_hit, VECTOR *out_normal);
static void FUN_005057d0(WALL_SEGMENT *seg, RIGID_BODY *rb, VECTOR *hit_pt, VECTOR *wall_normal, float dt);
static void FUN_00506350(RIGID_BODY *rb, RIGID_BODY **out_obs_rb, VECTOR *hit_pt, VECTOR *normal, VECTOR *obs_sphere_pos, float obs_radius, float pen, int *woke_flag, ENTITY *obs_en, float dt);
static void FUN_00506b10(RIGID_BODY *rb, COLLISION_POINT *cp, VECTOR *world_pt, VECTOR *out_elev, VECTOR *out_norm, float dt);
static void FUN_00506fd0(RIGID_BODY *rb, COLLISION_POINT *cp, VECTOR *world_pt, VECTOR *vel, VECTOR *look_ahead_pt, VECTOR *look_ahead_norm, VECTOR *look_behind_pt, VECTOR *look_behind_norm, float scale);
static float FUN_00507a60(COLLISION_POINT *cp);
static void FUN_00507b40(CAR_STATE *state, VIEWPOINT *att, VECTOR *pos);
static void FUN_00507c20(RIGID_BODY *rb, VECTOR *pos_a, VECTOR *pos_b, float radius_b, float dot_val, int bit_base);
static void FUN_00507eb0(RIGID_BODY *rb1, RIGID_BODY *rb2, VECTOR hit_pt, VECTOR normal);
static void FUN_00508280(RIGID_BODY *rb, VECTOR hit_pt, VECTOR normal, int boundary_type);
static void FUN_005085d0(RIGID_BODY *rb_other, RIGID_BODY *rb_car, float rel_speed);

static inline PHYSICS_CAR_AUX *car_aux_for_state(CAR_STATE *state)
{
	if (!state)
		return NULL;
	ptrdiff_t idx = state - car_states;
	if (idx < 0 || idx >= MAX_PHYSICS_OBJECTS)
		return NULL;
	return &g_physics_car_aux[idx];
}

/* =========================================================================
 * Initialisation & surface lookup table (0x501aa0 .. 0x501b5f)
 * ========================================================================= */

// FUNCTION: 0x501aa0
void FUN_00501aa0(void)
{
	reset_log_file(PHY_COLL_LOG_FILE);
	g_phy_coll_stats[0] = 0.0f;
	g_phy_coll_stats[1] = 0.0f;
	g_phy_coll_stats[2] = 0.0f;
	g_phy_coll_stats[3] = 0.0f;
}

// FUNCTION: 0x501ad0
void FUN_00501ad0(void)
{
}

// FUNCTION: 0x501ae0
void func_501ae0(void)
{
	SURFACE_STRUCT *default_surf = get_current_track_surface_info_data();
	int i;

	for (i = 0; i < TRACK_SURFACE_TABLE_SIZE; i++)
	{
		data_8f20b0[i] = default_surf->type;
	}

	if (!s_use_track_texture_surfaces)
		return;

	{
		int count = get_number_of_track_surfaces();
		for (i = 0; i < count; i++)
		{
			TEXTURE_SURFACE_STRUCT *ts = get_database_track_texture_surface_data(i);
			SURFACE_STRUCT *info = get_database_track_surface_info_data(ts->type);
			if (ts->id >= 0 && ts->id < TRACK_SURFACE_TABLE_SIZE)
			{
				data_8f20b0[ts->id] = info->type;
			}
		}
	}
}

/* =========================================================================
 * Terrain collision dispatch & per-shape handlers (0x501b60 .. 0x503a9f)
 * ========================================================================= */

// FUNCTION: 0x501b60
void FUN_00501b60(RIGID_BODY *rb, float dt)
{
	switch (rb->type)
	{
		case 1:
		case 2:
		case 3:
			FUN_00502640(rb, dt);
			break;
		case 4:
			FUN_00501be0(rb, dt);
			break;
		case 5:
			FUN_005029d0(rb, dt);
			break;
		default:
			set_error_location(PHY_COLL_SRC_FILE, 0x181, 0);
			error_printf("Unknown physics type %d", (int)rb->type);
			break;
	}
}

// FUNCTION: 0x501be0
static void FUN_00501be0(RIGID_BODY *rb, float dt)
{
	unsigned char hit[14];
	float min_pen = FLT_MAX;
	int min_idx = 0;
	int i;
	int npts = (int)rb->number_of_collision_points;

	(void)dt;
	rb->collided_count = 0;
	memset(hit, 0, sizeof(hit));

	for (i = 0; i < npts; i++)
	{
		COLLISION_POINT *cp = &rb->collision_points[i];
		float wx = rb->position->x + cp->world_position.x;
		float wy = rb->position->y + cp->world_position.y;
		float wz = rb->position->z + cp->world_position.z;
		float pen;

		cp->terrain_elevation_point.x = wx;
		cp->terrain_elevation_point.z = wz;
		pen = wy - cp->terrain_elevation_point.y;
		hit[i] = 0;

		if (pen <= 0.02f)
		{
			hit[i] = 1;
			rb->collided_count++;
			if (pen < min_pen)
			{
				min_idx = i;
				min_pen = pen;
			}
		}
	}

	if (rb->collided_count > 0)
	{
		COLLISION_POINT *cp = &rb->collision_points[min_idx];
		float lift = -min_pen;
		rb->position->x += lift * cp->terrain_normal.x;
		rb->position->y += lift * cp->terrain_normal.y;
		rb->position->z += lift * cp->terrain_normal.z;
		rb->position->w += lift * cp->terrain_normal.w;
	}

	for (i = 0; i < npts; i++)
	{
		rb->collision_points[i].terrain_collision = 0;
	}

	for (i = 0; i < npts; i++)
	{
		if (hit[i])
		{
			COLLISION_POINT *cp = &rb->collision_points[i];
			FUN_005034c0(rb, cp, &cp->world_position);
		}
	}
}

// FUNCTION: 0x501dc0
void FUN_00501dc0(RIGID_BODY *rb, float dt)
{
	SIMPLE_BODY_DATA *sbd = (SIMPLE_BODY_DATA *)rb->body_data;
	int npts = (int)rb->number_of_collision_points;
	int i;

	for (i = 0; i < npts; i++)
	{
		rb->collision_points[i].do_terrain_check = 1;
	}

	if (rb->collided_count >= 1)
	{
		float dx = rb->x_max - rb->x_min;
		float dy = rb->y_max - rb->y_min;
		float dz = rb->z_max - rb->z_min;
		float min_dim = (dx < dy) ? dx : dy;
		float half_dim;
		int face_counts[6] = { 0, 0, 0, 0, 0, 0 };

		if (dz < min_dim)
			min_dim = dz;
		half_dim = min_dim * 0.5f;

		for (i = 0; i < 8; i++)
		{
			COLLISION_POINT *cp = &rb->collision_points[i];
			float gap = (cp->world_position.y + sbd->position_cm.y) - cp->terrain_elevation_point.y;
			if (cp->terrain_collision || (min_dim > 0.1f && gap < half_dim))
			{
				face_counts[s_corner_faces[i][0]]++;
				face_counts[s_corner_faces[i][1]]++;
				face_counts[s_corner_faces[i][2]]++;
			}
		}

		for (i = 0; i < 6; i++)
		{
			if (face_counts[i] >= 3)
			{
				int opp = s_opposite_face[i];
				int c;
				for (c = 0; c < 4; c++)
				{
					rb->collision_points[s_face_corners[opp][c]].do_terrain_check = 0;
				}
				break;
			}
		}
	}

	for (i = 0; i < npts; i++)
	{
		COLLISION_POINT *cp = &rb->collision_points[i];
		if (cp->do_terrain_check)
		{
			VECTOR world_pt;
			VECTOR elev, norm;

			world_pt.x = sbd->position_cm.x + cp->world_position.x;
			world_pt.y = sbd->position_cm.y + cp->world_position.y;
			world_pt.z = sbd->position_cm.z + cp->world_position.z;
			world_pt.w = sbd->position_cm.w + cp->world_position.w;

			FUN_00506b10(rb, cp, &world_pt, &elev, &norm, dt);
			cp->terrain_elevation_point = elev;
			cp->terrain_normal = norm;
		}
	}
}

// FUNCTION: 0x5020a0
void FUN_005020a0(RIGID_BODY *rb, float dt)
{
	BODY_DATA *bd = (BODY_DATA *)rb->body_data;
	CAR_ENTITY *car_ent = (CAR_ENTITY *)rb->en->data;
	float speed = car_ent->speed;
	int npts = (int)rb->number_of_collision_points;
	int i;

	for (i = 0; i < npts; i++)
	{
		COLLISION_POINT *cp = &rb->collision_points[i];
		int enable = 0;

		if (i >= 10)
		{
			float dot = vector_xyz_dot_product_function(&bd->attitude[0].yv, &rb->collision_points[i - 10].terrain_normal);
			if (dot > 0.92f)
				cp->do_terrain_check = 0;
			else
				enable = 1;
		}

		if (i > 5 && i < 8)
		{
			if (speed > 25.0f)
				cp->do_terrain_check = 0;
			else
				enable = 1;
		}

		if (enable && cp->do_terrain_check == 0)
		{
			float h = 0.0f;
			cp->do_terrain_check = 1;
			cp->terrain_gap = 0.5f;
			cp->one_over_terrain_gap = 1.0f / cp->terrain_gap;
			cp->terrain_t_value = 0.25f;

			cp->terrain_look_ahead_point.x = cp->world_position.x + bd->position_cm[0].x + 0.25f * bd->attitude[0].zv.x;
			cp->terrain_look_ahead_point.y = cp->world_position.y + bd->position_cm[0].y + 0.25f * bd->attitude[0].zv.y;
			cp->terrain_look_ahead_point.z = cp->world_position.z + bd->position_cm[0].z + 0.25f * bd->attitude[0].zv.z;
			cp->terrain_look_ahead_point.w = cp->world_position.w + bd->position_cm[0].w + 0.25f * bd->attitude[0].zv.w;

			cp->terrain_look_behind_point.x = cp->terrain_look_ahead_point.x - 0.25f * bd->attitude[0].zv.x;
			cp->terrain_look_behind_point.y = cp->terrain_look_ahead_point.y - 0.25f * bd->attitude[0].zv.y;
			cp->terrain_look_behind_point.z = cp->terrain_look_ahead_point.z - 0.25f * bd->attitude[0].zv.z;
			cp->terrain_look_behind_point.w = cp->terrain_look_ahead_point.w - 0.25f * bd->attitude[0].zv.w;

			g_phy_coll_stats[0] += 1.0f;
			if (get_3d_ground_elevation(cp->terrain_look_ahead_point, 0, &h, &cp->terrain_look_ahead_normal, cp->terrain_cache))
			{
				cp->terrain_look_ahead_point.y = h;
				cp->terrain_look_behind_point.y = h;
				cp->terrain_look_behind_normal = cp->terrain_look_ahead_normal;
			}
			else
			{
				cp->terrain_look_ahead_point.y = bd->position_cm[0].y;
				cp->terrain_look_behind_point.y = bd->position_cm[0].y;
				cp->terrain_look_ahead_normal.x = 0.0f;
				cp->terrain_look_ahead_normal.y = 1.0f;
				cp->terrain_look_ahead_normal.z = 0.0f;
				cp->terrain_look_ahead_normal.w = 0.0f;
				cp->terrain_look_behind_normal = cp->terrain_look_ahead_normal;
				if (rb->en->type == ENTITY_TYPE_OBSTACLE)
				{
					func_4da3d0(rb->en, 0, 1);
				}
				cp->do_terrain_check = 0;
			}
		}

		if (cp->do_terrain_check)
		{
			VECTOR world_pt, elev, norm;
			world_pt.x = bd->position_cm[0].x + cp->world_position.x;
			world_pt.y = bd->position_cm[0].y + cp->world_position.y;
			world_pt.z = bd->position_cm[0].z + cp->world_position.z;
			world_pt.w = bd->position_cm[0].w + cp->world_position.w;

			FUN_00506b10(rb, cp, &world_pt, &elev, &norm, dt);
			cp->terrain_elevation_point = elev;
			cp->terrain_normal = norm;
		}
		else
		{
			cp->terrain_collision = 0;
		}
	}
}

// FUNCTION: 0x502640
static void FUN_00502640(RIGID_BODY *rb, float dt)
{
	SIMPLE_BODY_DATA *sbd = (SIMPLE_BODY_DATA *)rb->body_data;
	unsigned char hit[14];
	float min_pen = FLT_MAX;
	int min_idx = 0;
	int npts = (int)rb->number_of_collision_points;
	int i;

	(void)dt;
	rb->collided_count = 0;

	for (i = 0; i < npts; i++)
	{
		COLLISION_POINT *cp = &rb->collision_points[i];
		cp->terrain_collision = 0;
		hit[i] = 0;

		if (cp->do_terrain_check)
		{
			VECTOR diff;
			float pen;
			diff.x = (sbd->position_cm.x + cp->world_position.x) - cp->terrain_elevation_point.x;
			diff.y = (sbd->position_cm.y + cp->world_position.y) - cp->terrain_elevation_point.y;
			diff.z = (sbd->position_cm.z + cp->world_position.z) - cp->terrain_elevation_point.z;
			diff.w = (sbd->position_cm.w + cp->world_position.w) - cp->terrain_elevation_point.w;

			pen = vector_xyz_dot_product_function(&diff, &cp->terrain_normal);
			if (pen < 0.0f)
			{
				if (pen < min_pen)
				{
					min_idx = i;
					min_pen = pen;
				}
				rb->collided_count++;
				hit[i] = 1;
			}
		}
	}

	if (rb->collided_count > 0)
	{
		COLLISION_POINT *cp = &rb->collision_points[min_idx];
		float lift = -min_pen;
		sbd->position_cm.x += lift * cp->terrain_normal.x;
		sbd->position_cm.y += lift * cp->terrain_normal.y;
		sbd->position_cm.z += lift * cp->terrain_normal.z;
		sbd->position_cm.w += lift * cp->terrain_normal.w;
	}

	for (i = 0; i < npts; i++)
	{
		if (hit[i])
		{
			COLLISION_POINT *cp = &rb->collision_points[i];
			VECTOR r, rot_v, v_pt, drag;
			float v_n;

			FUN_005034c0(rb, cp, &cp->world_position);

			r.x = cp->world_position.x - rb->world_centre_of_gravity.x;
			r.y = cp->world_position.y - rb->world_centre_of_gravity.y;
			r.z = cp->world_position.z - rb->world_centre_of_gravity.z;
			r.w = cp->world_position.w - rb->world_centre_of_gravity.w;

			vector_xyz_cross_product_function(&rot_v, &r, &rb->world_angular_velocity_zero_depth);
			v_pt.x = sbd->velocity_cm.x + rot_v.x;
			v_pt.y = sbd->velocity_cm.y + rot_v.y;
			v_pt.z = sbd->velocity_cm.z + rot_v.z;
			v_pt.w = sbd->velocity_cm.w + rot_v.w;

			v_n = vector_xyz_dot_product_function(&v_pt, &cp->terrain_normal);
			v_pt.x -= v_n * cp->terrain_normal.x;
			v_pt.y -= v_n * cp->terrain_normal.y;
			v_pt.z -= v_n * cp->terrain_normal.z;
			v_pt.w -= v_n * cp->terrain_normal.w;

			drag.x = -cp->friction_coe * v_pt.x;
			drag.y = -cp->friction_coe * v_pt.y;
			drag.z = -cp->friction_coe * v_pt.z;
			drag.w = -cp->friction_coe * v_pt.w;

			func_4fe5c0(&cp->world_position, &drag, (data_5948ac * 0.25f) * rb->mass, 2, rb);
			cp->terrain_collision = hit[i];
		}
	}
}

// FUNCTION: 0x5029d0
static void FUN_005029d0(RIGID_BODY *rb, float dt)
{
	BODY_DATA *bd = (BODY_DATA *)rb->body_data;
	CAR_STATE *state = CAR_STATE_PTR(rb->id);
	PHYSICS_CAR_AUX *aux = car_aux_for_state(state);
	unsigned char hit[14];
	float min_pen = FLT_MAX;
	float max_excess = 0.0f;
	int min_idx = 0;
	int any_chassis_hit = 0;
	int i;

	(void)dt;
	memset(hit, 0, sizeof(hit));
	rb->collided_count = 0;

	/* 1. Chassis collision points 4..13 */
	for (i = 4; i <= 13; i++)
	{
		COLLISION_POINT *cp = &rb->collision_points[i];
		cp->terrain_collision = 0;
		hit[i] = 0;

		if (cp->do_terrain_check)
		{
			VECTOR diff;
			float pen;

			diff.x = (bd->position_cm[0].x + cp->world_position.x) - cp->terrain_elevation_point.x;
			diff.y = (bd->position_cm[0].y + cp->world_position.y) - cp->terrain_elevation_point.y;
			diff.z = (bd->position_cm[0].z + cp->world_position.z) - cp->terrain_elevation_point.z;
			diff.w = (bd->position_cm[0].w + cp->world_position.w) - cp->terrain_elevation_point.w;

			pen = vector_xyz_dot_product_function(&diff, &cp->terrain_normal);
			if (pen < 0.0f)
			{
				if (pen < min_pen)
				{
					min_idx = i;
					min_pen = pen;
				}
				rb->collided_count++;
				hit[i] = 1;
				any_chassis_hit = 1;
			}
		}
	}

	if (rb->collided_count > 0)
	{
		COLLISION_POINT *cp = &rb->collision_points[min_idx];
		float lift = -min_pen;
		bd->position_cm[0].x += lift * cp->terrain_normal.x;
		bd->position_cm[0].y += lift * cp->terrain_normal.y;
		bd->position_cm[0].z += lift * cp->terrain_normal.z;
		bd->position_cm[0].w += lift * cp->terrain_normal.w;
	}

	/* 2. Wheel contact detection (points 0..3) */
	for (i = 0; i < NUM_WHEELS; i++)
	{
		COLLISION_POINT *cp = &rb->collision_points[i];
		WHEEL_DATA *wd = cp->wheel_data;
		DATABASE_TYRE *tyre = aux ? aux->tyres[i] : (i < 3 && state ? state->tyres[i] : NULL);
		VECTOR diff;
		float dist;

		cp->terrain_collision = 0;
		wd->raw_applied_force.x = 0.0f;
		wd->raw_applied_force.y = 0.0f;
		wd->raw_applied_force.z = 0.0f;
		wd->raw_applied_force.w = 0.0f;

		diff.x = (bd->position_cm[0].x + cp->world_position.x) - cp->terrain_elevation_point.x;
		diff.y = (bd->position_cm[0].y + cp->world_position.y) - cp->terrain_elevation_point.y;
		diff.z = (bd->position_cm[0].z + cp->world_position.z) - cp->terrain_elevation_point.z;
		diff.w = (bd->position_cm[0].w + cp->world_position.w) - cp->terrain_elevation_point.w;

		dist = vector_xyz_dot_product_function(&diff, &cp->terrain_normal);
		if (tyre && dist <= tyre->tyre_grip_depth)
		{
			rb->collided_count++;
			hit[i] = 1;
		}
		else
		{
			hit[i] = 0;
		}
	}

	/* 3. Chassis collision impulses & scraping friction */
	if (any_chassis_hit)
	{
		for (i = 4; i <= 13; i++)
		{
			if (hit[i])
			{
				COLLISION_POINT *cp = &rb->collision_points[i];
				FUN_00503670(rb, cp, &cp->world_position);

				if (cp->friction_coe > 0.0f)
				{
					VECTOR rot_v, v_pt, drag;
					float v_n;

					vector_xyz_cross_product_function(&rot_v, &cp->world_position, &rb->world_angular_velocity_zero_depth);
					v_pt.x = bd->velocity_cm[0].x + rot_v.x;
					v_pt.y = bd->velocity_cm[0].y + rot_v.y;
					v_pt.z = bd->velocity_cm[0].z + rot_v.z;
					v_pt.w = bd->velocity_cm[0].w + rot_v.w;

					v_n = vector_xyz_dot_product_function(&v_pt, &cp->terrain_normal);
					v_pt.x -= v_n * cp->terrain_normal.x;
					v_pt.y -= v_n * cp->terrain_normal.y;
					v_pt.z -= v_n * cp->terrain_normal.z;
					v_pt.w -= v_n * cp->terrain_normal.w;

					drag.x = -cp->friction_coe * v_pt.x;
					drag.y = -cp->friction_coe * v_pt.y;
					drag.z = -cp->friction_coe * v_pt.z;
					drag.w = -cp->friction_coe * v_pt.w;

					func_4fe5c0(&cp->world_position, &drag, data_5948ac * rb->mass, 0xc, rb);
					cp->terrain_collision = hit[i];

					if (func_501860() != 5 && state)
					{
						state->step_clear_fields[3] = 1;
					}
				}
			}
		}
	}

	/* 4. Wheel suspension compression & tyre ground force update */
	for (i = 0; i < NUM_WHEELS; i++)
	{
		COLLISION_POINT *cp = &rb->collision_points[i];
		WHEEL_DATA *wd = cp->wheel_data;

		if (hit[i])
		{
			DATABASE_TYRE *tyre = aux ? aux->tyres[i] : (i < 3 && state ? state->tyres[i] : NULL);
			VECTOR diff, local_norm;
			float pen, clamped;

			diff.x = cp->terrain_elevation_point.x - (bd->position_cm[0].x + cp->world_position.x);
			diff.y = cp->terrain_elevation_point.y - (bd->position_cm[0].y + cp->world_position.y);
			diff.z = cp->terrain_elevation_point.z - (bd->position_cm[0].z + cp->world_position.z);
			diff.w = cp->terrain_elevation_point.w - (bd->position_cm[0].w + cp->world_position.w);

			pen = vector_xyz_dot_product_function(&diff, &cp->terrain_normal);
			multiply_3d_transpose_matrix_vector(&local_norm, &bd->attitude[0], &cp->terrain_normal);
			pen *= (1.0f - fabsf(local_norm.x));
			clamped = pen;

			if (pen > 0.0f && tyre)
			{
				CAR_ENTITY *car_ent = (CAR_ENTITY *)rb->en->data;
				DATABASE_CAR *car_db = (DATABASE_CAR *)car_ent->data_208;
				DATABASE_SETUP *setup = car_db ? car_db->setup : (state ? state->setup : NULL);
				int is_rear = (i >= 2);
				VECTOR r, rot_v, v_pt;
				float v_up, new_vel, min_ext, max_ext, moe, damp, inv_nat, lo, hi;
				int d;

				r.x = cp->world_position.x - rb->world_centre_of_gravity.x;
				r.y = cp->world_position.y - rb->world_centre_of_gravity.y;
				r.z = cp->world_position.z - rb->world_centre_of_gravity.z;
				r.w = cp->world_position.w - rb->world_centre_of_gravity.w;

				vector_xyz_cross_product_function(&rot_v, &r, &rb->world_angular_velocity_zero_depth);
				v_pt.x = bd->velocity_cm[0].x + rot_v.x;
				v_pt.y = bd->velocity_cm[0].y + rot_v.y;
				v_pt.z = bd->velocity_cm[0].z + rot_v.z;
				v_pt.w = bd->velocity_cm[0].w + rot_v.w;

				v_up = vector_xyz_dot_product_function(&rb->attitude->yv, &v_pt);
				new_vel = (pen * data_5948ac) - v_up;

				min_ext = is_rear ? setup->suspension_min_extension.rear : setup->suspension_min_extension.front;
				max_ext = is_rear ? setup->suspension_max_extension.rear : setup->suspension_max_extension.front;
				moe     = is_rear ? setup->suspension_moe.rear : setup->suspension_moe.front;
				damp    = is_rear ? setup->suspension_damping.rear : setup->suspension_damping.front;
				inv_nat = is_rear ? setup->suspension_natural_length_reciprocal.rear : setup->suspension_natural_length_reciprocal.front;

				hi = min_ext + 2.0f * tyre->radius + wd->spring_extension[0];
				lo = max_ext + 2.0f * tyre->radius - wd->spring_extension[0];
				if (pen < lo)
					clamped = lo;
				else if (pen > hi)
					clamped = hi;
				else
					clamped = pen;

				for (d = 0; d < NUM_DEPTHS; d++)
				{
					cp->position[d].y += pen;
					if (new_vel > wd->spring_velocity[d])
					{
						wd->spring_velocity[d] = new_vel;
					}
					wd->spring_acceleration[d] = 0.0f;
					wd->spring_damping[d] = damp * wd->spring_velocity[d];
					wd->spring_tension[d] = -((wd->spring_extension[d] + pen) * moe) * inv_nat;
				}
			}

			{
				float excess = pen - clamped;
				if (excess > 0.0f && excess > max_excess)
				{
					max_excess = excess;
				}
			}

			FUN_004ffc40(rb, cp);
			cp->terrain_collision = hit[i];
		}
		else
		{
			wd->friction_max = 0.0f;
			wd->slip_ratio = 0.0f;
			wd->slip_angle = 1.0f;
			wd->raw_slip_angle = 1.0f;
			wd->lateral_wheel_slip_angle = 1.0f;
			wd->longitudinal_wheel_slip_ratio = 1.0f;
			wd->friction_value = 0.0f;
			wd->actual_applied_force.x = 0.0f;
			wd->actual_applied_force.y = 0.0f;
			wd->actual_applied_force.z = 0.0f;
			wd->actual_applied_force.w = 0.0f;
		}
	}
	(void)max_excess;
}

// FUNCTION: 0x5034c0
static void FUN_005034c0(RIGID_BODY *rb, COLLISION_POINT *cp, VECTOR *world_pt)
{
	SIMPLE_BODY_DATA *sbd = (SIMPLE_BODY_DATA *)rb->body_data;
	VECTOR r, rot_v, v_pt;
	float v_n;

	r.x = world_pt->x - rb->world_centre_of_gravity.x;
	r.y = world_pt->y - rb->world_centre_of_gravity.y;
	r.z = world_pt->z - rb->world_centre_of_gravity.z;
	r.w = world_pt->w - rb->world_centre_of_gravity.w;

	vector_xyz_cross_product_function(&rot_v, &r, &rb->world_angular_velocity_zero_depth);
	v_pt.x = sbd->velocity_cm.x + rot_v.x;
	v_pt.y = sbd->velocity_cm.y + rot_v.y;
	v_pt.z = sbd->velocity_cm.z + rot_v.z;
	v_pt.w = sbd->velocity_cm.w + rot_v.w;

	v_n = vector_xyz_dot_product_function(&v_pt, &cp->terrain_normal);
	if (v_n > 0.0f)
		return;

	{
		float num = -(1.0f + cp->coefficient_of_restitution) * v_n;
		VECTOR tmp, inv_i_tmp, impulse;
		float ang_term, j, a_n;

		vector_xyz_cross_product_function(&tmp, &r, &cp->terrain_normal);
		multiply_3d_matrix_vector(&inv_i_tmp, &sbd->inverse_world_inertia_tensor, &tmp);
		vector_xyz_cross_product_function(&tmp, &inv_i_tmp, &r);
		ang_term = vector_xyz_dot_product_function(&tmp, &cp->terrain_normal);
		j = num / (rb->inverse_mass + ang_term);

		impulse.x = j * cp->terrain_normal.x;
		impulse.y = j * cp->terrain_normal.y;
		impulse.z = j * cp->terrain_normal.z;
		impulse.w = j * cp->terrain_normal.w;
		FUN_00503820(rb, &impulse, &r);

		a_n = vector_xyz_dot_product_function(&sbd->acceleration_cm, &cp->terrain_normal);
		if (a_n < 0.0f)
		{
			sbd->acceleration_cm.x -= a_n * cp->terrain_normal.x;
			sbd->acceleration_cm.y -= a_n * cp->terrain_normal.y;
			sbd->acceleration_cm.z -= a_n * cp->terrain_normal.z;
			sbd->acceleration_cm.w -= a_n * cp->terrain_normal.w;
		}
	}
}

// FUNCTION: 0x503670
static void FUN_00503670(RIGID_BODY *rb, COLLISION_POINT *cp, VECTOR *world_pt)
{
	BODY_DATA *bd = (BODY_DATA *)rb->body_data;
	VECTOR r, rot_v, v_pt;
	float v_n;

	r.x = world_pt->x - rb->world_centre_of_gravity.x;
	r.y = world_pt->y - rb->world_centre_of_gravity.y;
	r.z = world_pt->z - rb->world_centre_of_gravity.z;
	r.w = world_pt->w - rb->world_centre_of_gravity.w;

	vector_xyz_cross_product_function(&rot_v, &r, &rb->world_angular_velocity_zero_depth);
	v_pt.x = bd->velocity_cm[0].x + rot_v.x;
	v_pt.y = bd->velocity_cm[0].y + rot_v.y;
	v_pt.z = bd->velocity_cm[0].z + rot_v.z;
	v_pt.w = bd->velocity_cm[0].w + rot_v.w;

	v_n = vector_xyz_dot_product_function(&v_pt, &cp->terrain_normal);
	if (v_n > 0.0f)
		return;

	{
		float num = -(1.0f + cp->coefficient_of_restitution) * v_n;
		VECTOR tmp, inv_i_tmp, impulse;
		float ang_term, j, a_n;

		vector_xyz_cross_product_function(&tmp, &r, &cp->terrain_normal);
		multiply_3d_matrix_vector(&inv_i_tmp, &bd->inverse_world_inertia_tensor[0], &tmp);
		vector_xyz_cross_product_function(&tmp, &inv_i_tmp, &r);
		ang_term = vector_xyz_dot_product_function(&tmp, &cp->terrain_normal);
		j = num / (rb->inverse_mass + ang_term);

		impulse.x = j * cp->terrain_normal.x;
		impulse.y = j * cp->terrain_normal.y;
		impulse.z = j * cp->terrain_normal.z;
		impulse.w = j * cp->terrain_normal.w;
		FUN_00503900(rb, &impulse, &r);

		a_n = vector_xyz_dot_product_function(&bd->acceleration_cm[0], &cp->terrain_normal);
		if (a_n < 0.0f)
		{
			bd->acceleration_cm[0].x -= a_n * cp->terrain_normal.x;
			bd->acceleration_cm[0].y -= a_n * cp->terrain_normal.y;
			bd->acceleration_cm[0].z -= a_n * cp->terrain_normal.z;
			bd->acceleration_cm[0].w -= a_n * cp->terrain_normal.w;
		}
	}
}

// FUNCTION: 0x503820
static void FUN_00503820(RIGID_BODY *rb, VECTOR *impulse, VECTOR *r)
{
	SIMPLE_BODY_DATA *sbd = (SIMPLE_BODY_DATA *)rb->body_data;
	VECTOR world_dL, body_dL;

	sbd->velocity_cm.x += impulse->x * rb->inverse_mass;
	sbd->velocity_cm.y += impulse->y * rb->inverse_mass;
	sbd->velocity_cm.z += impulse->z * rb->inverse_mass;
	sbd->velocity_cm.w += impulse->w * rb->inverse_mass;

	vector_xyz_cross_product_function(&world_dL, impulse, r);
	multiply_3d_transpose_matrix_vector(&body_dL, &sbd->attitude, &world_dL);

	sbd->angular_momentum.x += body_dL.x;
	sbd->angular_momentum.y += body_dL.y;
	sbd->angular_momentum.z += body_dL.z;
	sbd->angular_momentum.w += body_dL.w;

	multiply_3d_matrix_vector(&sbd->angular_velocity, &sbd->inverse_world_inertia_tensor, &sbd->angular_momentum);
}

// FUNCTION: 0x503900
static void FUN_00503900(RIGID_BODY *rb, VECTOR *impulse, VECTOR *r)
{
	BODY_DATA *bd = (BODY_DATA *)rb->body_data;
	VECTOR world_dL, body_dL;

	bd->velocity_cm[0].x += impulse->x * rb->inverse_mass;
	bd->velocity_cm[0].y += impulse->y * rb->inverse_mass;
	bd->velocity_cm[0].z += impulse->z * rb->inverse_mass;
	bd->velocity_cm[0].w += impulse->w * rb->inverse_mass;

	vector_xyz_cross_product_function(&world_dL, impulse, r);
	multiply_3d_transpose_matrix_vector(&body_dL, &bd->attitude[0], &world_dL);

	bd->angular_momentum[0].x += body_dL.x;
	bd->angular_momentum[0].y += body_dL.y;
	bd->angular_momentum[0].z += body_dL.z;
	bd->angular_momentum[0].w += body_dL.w;

	multiply_3d_matrix_vector(&bd->angular_velocity[0], &bd->inverse_world_inertia_tensor[0], &bd->angular_momentum[0]);
	bd->angular_velocity[1] = bd->angular_velocity[0];
	bd->angular_velocity[2] = bd->angular_velocity[0];
	bd->angular_velocity[3] = bd->angular_velocity[0];
}

/* =========================================================================
 * Rigid-body vs rigid-body collision (0x503aa0 .. 0x50525f)
 * ========================================================================= */

// FUNCTION: 0x503aa0
void FUN_00503aa0(RIGID_BODY *rb, LINKED_LIST *other_list, LINKED_LIST_ELEMENT *after_elem, float dt)
{
	VIEWPOINT saved_att1;
	VECTOR saved_pos1;
	int swapped1 = 0;
	CAR_STATE *state1;
	PHYSICS_CAR_AUX *aux1;
	float r1;
	LINKED_LIST_ELEMENT *elem;

	if (rb->data_3 == 0)
		return;

	if (rb->en->type == ENTITY_TYPE_CAR)
	{
		CAR_ENTITY *ce = (CAR_ENTITY *)rb->en->data;
		if (ce->control_type == 3 && ce->instance)
		{
			OBJECT_3D_INSTANCE *inst = (OBJECT_3D_INSTANCE *)ce->instance;
			copy_matrix(&saved_att1, rb->attitude);
			saved_pos1 = *rb->position;
			copy_matrix(rb->attitude, &inst->vp);
			rb->attitude->position.x = 0.0f;
			rb->attitude->position.y = 0.0f;
			rb->attitude->position.z = 0.0f;
			rb->attitude->position.w = 0.0f;
			*rb->position = inst->vp.position;
			swapped1 = 1;
		}
	}

	state1 = CAR_STATE_PTR(rb->id);
	aux1 = car_aux_for_state(state1);
	r1 = get_object_3d_radius(state1 ? (object_3d_id_number)state1->object_id : 0);

	elem = after_elem ? after_elem->next : other_list->first_element;
	while (elem != NULL)
	{
		RIGID_BODY *rb2 = (RIGID_BODY *)(elem + 1);
		if (rb2->data_3 != 0)
		{
			VIEWPOINT saved_att2;
			VECTOR saved_pos2;
			int swapped2 = 0;
			CAR_STATE *state2;
			PHYSICS_CAR_AUX *aux2;
			float r2, sum_r_sq, sqr_dist;

			if (rb2->en->type == ENTITY_TYPE_CAR)
			{
				CAR_ENTITY *ce2 = (CAR_ENTITY *)rb2->en->data;
				if (ce2->control_type == 3 && ce2->instance)
				{
					OBJECT_3D_INSTANCE *inst2 = (OBJECT_3D_INSTANCE *)ce2->instance;
					copy_matrix(&saved_att2, rb2->attitude);
					saved_pos2 = *rb2->position;
					copy_matrix(rb2->attitude, &inst2->vp);
					rb2->attitude->position.x = 0.0f;
					rb2->attitude->position.y = 0.0f;
					rb2->attitude->position.z = 0.0f;
					rb2->attitude->position.w = 0.0f;
					*rb2->position = inst2->vp.position;
					swapped2 = 1;
				}
			}

			state2 = CAR_STATE_PTR(rb2->id);
			aux2 = car_aux_for_state(state2);
			r2 = get_object_3d_radius(state2 ? (object_3d_id_number)state2->object_id : 0);
			sum_r_sq = (r1 + r2) * (r1 + r2);
			sqr_dist = vector_xyz_sqr_range(rb->position, rb2->position);

			if (rb2->type == 5)
			{
				if (rb->en->type == ENTITY_TYPE_OBSTACLE)
				{
					OBSTACLE_ENTITY *obs = (OBSTACLE_ENTITY *)rb->en->data;
					if (sqr_dist < obs->data_b4)
						obs->data_b4 = sqr_dist;
				}
			}
			else if (rb->type == 5)
			{
				if (rb2->en->type == ENTITY_TYPE_OBSTACLE)
				{
					OBSTACLE_ENTITY *obs = (OBSTACLE_ENTITY *)rb2->en->data;
					if (sqr_dist < obs->data_b4)
						obs->data_b4 = sqr_dist;
				}
			}

			if (sqr_dist < sum_r_sq)
			{
				int check_right = 1;
				int check_left = 1;
				COLLISION_SPHERE *sp1;
				int idx1;

				FUN_00507c20(rb, rb->position, rb2->position, r2, 0.0f, 0x2000);
				FUN_00507c20(rb2, rb2->position, rb->position, r1, 0.0f, 0x2000);

				if (state1 && state1->collision_count == 0)
					FUN_00507b40(state1, rb->attitude, rb->position);
				if (state2 && state2->collision_count == 0)
					FUN_00507b40(state2, rb2->attitude, rb2->position);

				if (rb->type == 5)
				{
					VECTOR diff;
					float dot_x;
					diff.x = rb2->position->x - rb->position->x;
					diff.y = rb2->position->y - rb->position->y;
					diff.z = rb2->position->z - rb->position->z;
					diff.w = rb2->position->w - rb->position->w;
					dot_x = vector_xyz_dot_product_function(&diff, &rb->attitude->xv);
					if (rb->x_max + rb2->x_max < dot_x)
						check_left = 0;
					else if (rb->x_min + rb2->x_min > dot_x)
						check_right = 0;
				}

				sp1 = aux1 ? aux1->collision_sphere_list : NULL;
				idx1 = 0;
				while (sp1 && idx1 < MAX_WORLD_SPHERES)
				{
					SPHERE_TEST s1;
					COLLISION_SPHERE *sp2;
					int idx2;

					s1.position = state1->world_spheres[idx1];
					s1.radius = state1->world_spheres[idx1].w;

					sp2 = aux2 ? aux2->collision_sphere_list : NULL;
					idx2 = 0;
					while (sp2 && idx2 < MAX_WORLD_SPHERES)
					{
						SPHERE_TEST s2;
						VECTOR hit_pt, hit_norm;
						float pen;
						int hit;

						s2.position = state2->world_spheres[idx2];
						s2.radius = state2->world_spheres[idx2].w;

						if (check_right)
						{
							hit = FUN_00504520(&s1, &s2, &hit_pt, &hit_norm, &pen);
							if (hit)
								FUN_00504260(rb, rb2, &hit_pt, &hit_norm, pen, hit, dt);

							{
								float k2 = -2.0f * sp2->position.x;
								s2.position.x = state2->world_spheres[idx2].x + k2 * rb2->attitude->xv.x;
								s2.position.y = state2->world_spheres[idx2].y + k2 * rb2->attitude->xv.y;
								s2.position.z = state2->world_spheres[idx2].z + k2 * rb2->attitude->xv.z;
								s2.position.w = state2->world_spheres[idx2].w + k2 * rb2->attitude->xv.w;
							}
							hit = FUN_00504520(&s1, &s2, &hit_pt, &hit_norm, &pen);
							if (hit)
								FUN_00504260(rb, rb2, &hit_pt, &hit_norm, pen, hit, dt);
						}

						if (check_left)
						{
							{
								float k1 = -2.0f * sp1->position.x;
								s1.position.x = state1->world_spheres[idx1].x + k1 * rb->attitude->xv.x;
								s1.position.y = state1->world_spheres[idx1].y + k1 * rb->attitude->xv.y;
								s1.position.z = state1->world_spheres[idx1].z + k1 * rb->attitude->xv.z;
								s1.position.w = state1->world_spheres[idx1].w + k1 * rb->attitude->xv.w;
							}
							hit = FUN_00504520(&s1, &s2, &hit_pt, &hit_norm, &pen);
							if (hit)
								FUN_00504260(rb, rb2, &hit_pt, &hit_norm, pen, hit, dt);

							s2.position = state2->world_spheres[idx2];
							hit = FUN_00504520(&s1, &s2, &hit_pt, &hit_norm, &pen);
							if (hit)
								FUN_00504260(rb, rb2, &hit_pt, &hit_norm, pen, hit, dt);
						}

						s1.position = state1->world_spheres[idx1];
						sp2 = sp2->next;
						idx2++;
					}

					sp1 = sp1->next;
					idx1++;
				}
			}

			if (swapped2)
			{
				copy_matrix(rb2->attitude, &saved_att2);
				rb2->attitude->position.x = 0.0f;
				rb2->attitude->position.y = 0.0f;
				rb2->attitude->position.z = 0.0f;
				rb2->attitude->position.w = 0.0f;
				*rb2->position = saved_pos2;
			}
		}
		elem = elem->next;
	}

	if (swapped1)
	{
		copy_matrix(rb->attitude, &saved_att1);
		rb->attitude->position.x = 0.0f;
		rb->attitude->position.y = 0.0f;
		rb->attitude->position.z = 0.0f;
		rb->attitude->position.w = 0.0f;
		*rb->position = saved_pos1;
	}
}

// FUNCTION: 0x504260
static void FUN_00504260(RIGID_BODY *rb1, RIGID_BODY *rb2, VECTOR *hit_pt, VECTOR *normal, float pen, int hit_flag, float dt)
{
	void *net_session = func_4929f0();
	CAR_STATE *state1;
	CAR_STATE *state2;
	float r1, r2, dot_val;
	VECTOR rel_pt, v1_s, v2_s;
	int spark = 0;

	(void)hit_flag;
	if (net_session != NULL)
	{
		if (func_431d10(net_session, 3) == 0 && rb1->type == 5 && rb2->type == 5)
			return;
	}

	state1 = CAR_STATE_PTR(rb1->id);
	state2 = CAR_STATE_PTR(rb2->id);
	r2 = get_object_3d_radius(state2 ? (object_3d_id_number)state2->object_id : 0);
	r1 = get_object_3d_radius(state1 ? (object_3d_id_number)state1->object_id : 0);

	dot_val = vector_xyz_dot_product_function(&rb1->attitude->zv, normal);
	FUN_00507c20(rb1, rb1->position, rb2->position, r2, dot_val, 0x200);

	dot_val = vector_xyz_dot_product_function(&rb2->attitude->zv, normal);
	FUN_00507c20(rb2, rb2->position, rb1->position, r1, dot_val, 0x200);

	rel_pt.x = hit_pt->x - rb1->position->x;
	rel_pt.y = hit_pt->y - rb1->position->y;
	rel_pt.z = hit_pt->z - rb1->position->z;
	rel_pt.w = hit_pt->w - rb1->position->w;

	FUN_005045e0(rb1, rb2, rb1->position, pen, &rel_pt, normal);
	FUN_00504aa0(rb1, rb2, rb1->position, &rel_pt, normal, dt);

	if (state1)
		FUN_00507b40(state1, rb1->attitude, rb1->position);
	if (state2)
		FUN_00507b40(state2, rb2->attitude, rb2->position);

	FUN_00507eb0(rb1, rb2, *hit_pt, *normal);

	v1_s.x = rb1->velocity->x * 0.8f;
	v1_s.y = rb1->velocity->y * 0.8f;
	v1_s.z = rb1->velocity->z * 0.8f;
	v1_s.w = rb1->velocity->w * 0.8f;

	v2_s.x = rb2->velocity->x * 0.8f;
	v2_s.y = rb2->velocity->y * 0.8f;
	v2_s.z = rb2->velocity->z * 0.8f;
	v2_s.w = rb2->velocity->w * 0.8f;

	if (vector_xyz_sqr_magnitude(&v1_s) < vector_xyz_sqr_magnitude(&v2_s))
	{
		v1_s = v2_s;
	}
	(void)v1_s;

	if (rb1->en->type == ENTITY_TYPE_OBSTACLE)
	{
		OBSTACLE_ENTITY *obs = (OBSTACLE_ENTITY *)rb1->en->data;
		if (obs->material)
			spark = (unsigned char)obs->material->sparkable;
	}
	if (rb2->en->type == ENTITY_TYPE_OBSTACLE)
	{
		OBSTACLE_ENTITY *obs = (OBSTACLE_ENTITY *)rb2->en->data;
		int spark2 = obs->material ? (unsigned char)obs->material->sparkable : 0;
		if (spark <= spark2)
			spark = spark2;
	}

	if (spark)
	{
		add_sparks(hit_pt, &rb1->attitude->yv, &v2_s, &rb1->collision_points[0].terrain_elevation_point, 0.1f);
	}
}

// FUNCTION: 0x504520
static int FUN_00504520(SPHERE_TEST *s1, SPHERE_TEST *s2, VECTOR *out_pt, VECTOR *out_normal, float *out_pen)
{
	float sum_r = s1->radius + s2->radius;
	float sqr_dist = vector_xyz_sqr_range(&s2->position, &s1->position);
	float dist;

	if (sqr_dist > sum_r * sum_r)
		return 0;

	dist = sqrtf(sqr_dist);
	out_normal->x = s2->position.x - s1->position.x;
	out_normal->y = s2->position.y - s1->position.y;
	out_normal->z = s2->position.z - s1->position.z;
	out_normal->w = s2->position.w - s1->position.w;
	vector_xyz_safe_normalise_given_magnitude_function(out_normal, out_normal, dist);

	out_pt->x = out_normal->x * s1->radius + s1->position.x;
	out_pt->y = out_normal->y * s1->radius + s1->position.y;
	out_pt->z = out_normal->z * s1->radius + s1->position.z;
	out_pt->w = out_normal->w * s1->radius + s1->position.w;

	*out_pen = sum_r - dist;
	return 1;
}

// FUNCTION: 0x5045e0
static void FUN_005045e0(RIGID_BODY *rb1, RIGID_BODY *rb2, VECTOR *pos1, float pen, VECTOR *rel_pt, VECTOR *normal)
{
	int move1 = 1;
	int move2 = 1;
	VECTOR sep1 = { 0.0f, 0.0f, 0.0f, 0.0f };
	VECTOR sep2 = { 0.0f, 0.0f, 0.0f, 0.0f };
	float vn1 = 0.0f;
	float vn2 = 0.0f;
	float vn_sum;

	if (rb1 && rb1->type == 5 && rb2 && rb2->type != 5 && rb2->mass < 2000.0f)
		move1 = 0;
	if (rb1 && rb2 && rb2->type == 5 && rb1->type != 5 && rb1->mass < 2000.0f)
		move2 = 0;

	if (move1 && !move2)
	{
		float s = pen + 2e-6f;
		sep1.x = normal->x * s;
		sep1.y = normal->y * s;
		sep1.z = normal->z * s;
		sep1.w = normal->w * s;
	}
	else if (move2 && !move1)
	{
		float s = pen + 2e-6f;
		sep2.x = normal->x * s;
		sep2.y = normal->y * s;
		sep2.z = normal->z * s;
		sep2.w = normal->w * s;
	}
	else if (rb1 && rb2)
	{
		float s = pen * 0.5f + 1e-6f;
		sep1.x = normal->x * s;
		sep1.y = normal->y * s;
		sep1.z = normal->z * s;
		sep1.w = normal->w * s;
		sep2 = sep1;
	}
	else
	{
		float s = pen + 2e-6f;
		sep1.x = normal->x * s;
		sep1.y = normal->y * s;
		sep1.z = normal->z * s;
		sep1.w = normal->w * s;
		sep2 = sep1;
	}

	if (rb1)
	{
		VECTOR r1, v1;
		r1.x = rel_pt->x - rb1->world_centre_of_gravity.x;
		r1.y = rel_pt->y - rb1->world_centre_of_gravity.y;
		r1.z = rel_pt->z - rb1->world_centre_of_gravity.z;
		r1.w = rel_pt->w - rb1->world_centre_of_gravity.w;
		vector_xyz_cross_product_function(&v1, &r1, &rb1->world_angular_velocity_zero_depth);
		v1.x += rb1->velocity->x;
		v1.y += rb1->velocity->y;
		v1.z += rb1->velocity->z;
		v1.w += rb1->velocity->w;
		vn1 = fabsf(vector_xyz_dot_product_function(normal, &v1));
	}

	if (rb2)
	{
		VECTOR r2, v2;
		r2.x = (rel_pt->x + pos1->x) - rb2->position->x - rb2->world_centre_of_gravity.x;
		r2.y = (rel_pt->y + pos1->y) - rb2->position->y - rb2->world_centre_of_gravity.y;
		r2.z = (rel_pt->z + pos1->z) - rb2->position->z - rb2->world_centre_of_gravity.z;
		r2.w = (rel_pt->w + pos1->w) - rb2->position->w - rb2->world_centre_of_gravity.w;
		vector_xyz_cross_product_function(&v2, &r2, &rb2->world_angular_velocity_zero_depth);
		v2.x += rb2->velocity->x;
		v2.y += rb2->velocity->y;
		v2.z += rb2->velocity->z;
		v2.w += rb2->velocity->w;
		vn2 = fabsf(vector_xyz_dot_product_function(normal, &v2));
	}

	vn_sum = vn1 + vn2;
	if (vn_sum != 0.0f)
	{
		float inv_sum = 1.0f / vn_sum;
		float w1 = vn1 * inv_sum;
		float w2 = vn2 * inv_sum;
		sep1.x *= w1; sep1.y *= w1; sep1.z *= w1; sep1.w *= w1;
		sep2.x *= w2; sep2.y *= w2; sep2.z *= w2; sep2.w *= w2;
	}

	if (rb1)
	{
		rb1->position->x -= sep1.x;
		rb1->position->y -= sep1.y;
		rb1->position->z -= sep1.z;
		rb1->position->w -= sep1.w;
	}
	if (rb2)
	{
		rb2->position->x += sep2.x;
		rb2->position->y += sep2.y;
		rb2->position->z += sep2.z;
		rb2->position->w += sep2.w;
	}
}

// FUNCTION: 0x504aa0
static void FUN_00504aa0(RIGID_BODY *rb1, RIGID_BODY *rb2, VECTOR *pos1, VECTOR *rel_pt, VECTOR *normal, float dt)
{
	int apply1 = 1;
	int apply2 = 1;
	VIEWPOINT inv_i1, inv_i2;
	VECTOR r1_pt, r2_pt, r1_cg, r2_cg;
	VECTOR v1 = { 0.0f, 0.0f, 0.0f, 0.0f };
	VECTOR v2, v_rel;
	float rel_vn;
	float num1 = 0.0f, num2;
	float ang1 = 0.0f, ang2 = 0.0f;
	float inv_mass1 = 0.0f;
	float inv_denom, inv_dt;

	if (rb1 && rb1->type == 5 && rb2->type != 5 && rb2->mass < 2000.0f)
		apply1 = 0;
	if (rb1 && rb2->type == 5 && rb1->type != 5 && rb1->mass < 2000.0f)
		apply2 = 0;

	if (rb1)
	{
		if (rb1->type == 5)
			copy_matrix(&inv_i1, &((BODY_DATA *)rb1->body_data)->inverse_world_inertia_tensor[0]);
		else
			copy_matrix(&inv_i1, &((SIMPLE_BODY_DATA *)rb1->body_data)->inverse_world_inertia_tensor);
	}

	if (rb2->type == 5)
		copy_matrix(&inv_i2, &((BODY_DATA *)rb2->body_data)->inverse_world_inertia_tensor[0]);
	else
		copy_matrix(&inv_i2, &((SIMPLE_BODY_DATA *)rb2->body_data)->inverse_world_inertia_tensor);

	r1_pt = *rel_pt;
	r2_pt.x = (r1_pt.x + pos1->x) - rb2->position->x;
	r2_pt.y = (r1_pt.y + pos1->y) - rb2->position->y;
	r2_pt.z = (r1_pt.z + pos1->z) - rb2->position->z;
	r2_pt.w = 0.0f;

	if (rb1)
	{
		VECTOR rot1;
		r1_cg.x = r1_pt.x - rb1->world_centre_of_gravity.x;
		r1_cg.y = r1_pt.y - rb1->world_centre_of_gravity.y;
		r1_cg.z = r1_pt.z - rb1->world_centre_of_gravity.z;
		r1_cg.w = r1_pt.w - rb1->world_centre_of_gravity.w;
		vector_xyz_cross_product_function(&rot1, &r1_cg, &rb1->world_angular_velocity_zero_depth);
		v1.x = rb1->velocity->x + rot1.x;
		v1.y = rb1->velocity->y + rot1.y;
		v1.z = rb1->velocity->z + rot1.z;
		v1.w = rb1->velocity->w + rot1.w;
	}

	{
		VECTOR rot2;
		r2_cg.x = r2_pt.x - rb2->world_centre_of_gravity.x;
		r2_cg.y = r2_pt.y - rb2->world_centre_of_gravity.y;
		r2_cg.z = r2_pt.z - rb2->world_centre_of_gravity.z;
		r2_cg.w = r2_pt.w - rb2->world_centre_of_gravity.w;
		vector_xyz_cross_product_function(&rot2, &r2_cg, &rb2->world_angular_velocity_zero_depth);
		v2.x = rb2->velocity->x + rot2.x;
		v2.y = rb2->velocity->y + rot2.y;
		v2.z = rb2->velocity->z + rot2.z;
		v2.w = rb2->velocity->w + rot2.w;
	}

	v_rel.x = v1.x - v2.x;
	v_rel.y = v1.y - v2.y;
	v_rel.z = v1.z - v2.z;
	v_rel.w = v1.w - v2.w;

	rel_vn = vector_xyz_dot_product_function(&v_rel, normal);
	if (rel_vn <= 0.0f)
		return;

	if (rb1)
		num1 = -(1.0f + s_restitution_a) * rel_vn;
	num2 = -(1.0f + s_restitution_b) * rel_vn;

	if (rb1)
	{
		VECTOR tmp, inv_tmp;
		vector_xyz_cross_product_function(&tmp, &r1_cg, normal);
		multiply_3d_matrix_vector(&inv_tmp, &inv_i1, &tmp);
		vector_xyz_cross_product_function(&tmp, &inv_tmp, &r1_cg);
		ang1 = vector_xyz_dot_product_function(&tmp, normal);
		inv_mass1 = rb1->inverse_mass;
	}

	{
		VECTOR tmp, inv_tmp;
		vector_xyz_cross_product_function(&tmp, &r2_cg, normal);
		multiply_3d_matrix_vector(&inv_tmp, &inv_i2, &tmp);
		vector_xyz_cross_product_function(&tmp, &inv_tmp, &r2_cg);
		ang2 = vector_xyz_dot_product_function(&tmp, normal);
	}

	inv_dt = 1.0f / dt;
	inv_denom = 1.0f / ((inv_mass1 + rb2->inverse_mass) + (ang1 + ang2));

	if (rb1)
	{
		float raw_j = num1 * inv_denom;
		float sat = 1.0f - expf(-fabsf(raw_j) / s_impulse_sat_scale);
		float sgn = (raw_j < 0.0f) ? -1.0f : 1.0f;
		float j_sat = sgn * s_impulse_sat_scale * sat;
		VECTOR imp1;

		imp1.x = normal->x * j_sat;
		imp1.y = normal->y * j_sat;
		imp1.z = normal->z * j_sat;
		imp1.w = normal->w * j_sat;

		if (rb1->type == 5)
		{
			CAR_ENTITY *ce = (CAR_ENTITY *)rb1->en->data;
			float sx = (ce->control_type == 1) ? s_ai_coll_lever_x : s_car_coll_lever_x;
			float sy = (ce->control_type == 1) ? s_ai_coll_lever_y : s_car_coll_lever_y;
			float sz = (ce->control_type == 1) ? s_ai_coll_lever_z : s_car_coll_lever_z;

			imp1.y *= sy;
			r1_pt.x = rb1->world_centre_of_gravity.x + (r1_pt.x - rb1->world_centre_of_gravity.x) * sx;
			r1_pt.y = rb1->world_centre_of_gravity.y + (r1_pt.y - rb1->world_centre_of_gravity.y) * sy;
			r1_pt.z = rb1->world_centre_of_gravity.z + (r1_pt.z - rb1->world_centre_of_gravity.z) * sz;
			r1_pt.w = rb1->world_centre_of_gravity.w;
		}

		if (apply1)
		{
			func_4fe5c0(&r1_pt, &imp1, inv_dt, 0xc, rb1);
		}
	}

	{
		float raw_j = num2 * inv_denom;
		float sat = 1.0f - expf(-fabsf(raw_j) / s_impulse_sat_scale);
		float sgn = (raw_j < 0.0f) ? -1.0f : 1.0f;
		float j_sat = sgn * s_impulse_sat_scale * sat;
		VECTOR imp2;

		imp2.x = normal->x * j_sat;
		imp2.y = normal->y * j_sat;
		imp2.z = normal->z * j_sat;
		imp2.w = normal->w * j_sat;

		if (rb2->type == 5)
		{
			CAR_ENTITY *ce = (CAR_ENTITY *)rb2->en->data;
			float sx = (ce->control_type == 1) ? s_ai_coll_lever_x : s_car_coll_lever_x;
			float sy = (ce->control_type == 1) ? s_ai_coll_lever_y : s_car_coll_lever_y;
			float sz = (ce->control_type == 1) ? s_ai_coll_lever_z : s_car_coll_lever_z;

			imp2.y *= sy;
			r2_pt.x = rb2->world_centre_of_gravity.x + (r2_pt.x - rb2->world_centre_of_gravity.x) * sx;
			r2_pt.y = rb2->world_centre_of_gravity.y + (r2_pt.y - rb2->world_centre_of_gravity.y) * sy;
			r2_pt.z = rb2->world_centre_of_gravity.z + (r2_pt.z - rb2->world_centre_of_gravity.z) * sz;
			r2_pt.w = rb2->world_centre_of_gravity.w;
		}

		if (apply2)
		{
			func_4fe5c0(&r2_pt, &imp2, -inv_dt, 0xc, rb2);
		}
	}
}

/* =========================================================================
 * Track boundary wall collision (0x505260 .. 0x505c6f)
 * ========================================================================= */

// FUNCTION: 0x505260
void FUN_00505260(RIGID_BODY *rb, float dt)
{
	int num_lines = 0;
	TRACK_BOUNDARY_LINE *lines = get_track_boundary_lines(rb->position->x, rb->position->z, &num_lines);
	CAR_STATE *state = CAR_STATE_PTR(rb->id);
	PHYSICS_CAR_AUX *aux = car_aux_for_state(state);
	float broad_r = get_object_3d_radius(state ? (object_3d_id_number)state->object_id : 0) * 1.5f;
	int i;

	for (i = 0; i < num_lines; i++)
	{
		WALL_SEGMENT seg;
		VECTOR hit_pt, wall_norm;

		seg.start.x = lines[i].x;
		seg.start.y = 0.0f;
		seg.start.z = lines[i].z;
		seg.start.w = 0.0f;

		seg.length = lines[i].length;
		seg.extra = lines[i].unknown_18;

		seg.dir.x = lines[i].direction_x;
		seg.dir.y = 0.0f;
		seg.dir.z = lines[i].direction_z;
		seg.dir.w = 0.0f;

		seg.normal.x = -lines[i].direction_z;
		seg.normal.y = 0.0f;
		seg.normal.z = lines[i].direction_x;
		seg.normal.w = 0.0f;

		seg.end.x = seg.start.x + seg.dir.x * seg.length;
		seg.end.y = 0.0f;
		seg.end.z = seg.start.z + seg.dir.z * seg.length;
		seg.end.w = 0.0f;

		if (FUN_005056b0(&seg, rb->position, broad_r, &hit_pt, &wall_norm))
		{
			float dot_val = vector_xyz_dot_product_function(&rb->attitude->zv, &wall_norm);
			COLLISION_SPHERE *sp = aux ? aux->collision_sphere_list : NULL;
			int idx = 0;

			hit_pt.y = rb->position->y;
			FUN_00507c20(rb, rb->position, &hit_pt, 0.0f, dot_val, 0x20);

			while (sp && idx < MAX_WORLD_SPHERES)
			{
				VECTOR sp_pos;
				float sp_r;

				if (state->collision_count == 0)
					FUN_00507b40(state, rb->attitude, rb->position);

				sp_pos = state->world_spheres[idx];
				sp_r = state->world_spheres[idx].w;

				if (FUN_005056b0(&seg, &sp_pos, sp_r, &hit_pt, &wall_norm))
				{
					int btype;
					FUN_005055b0(rb, &hit_pt, &wall_norm, &sp_pos, sp_r, &seg, dt);
					btype = (int)get_track_boundary_type(&lines[i].id);
					FUN_00508280(rb, hit_pt, wall_norm, btype);
				}

				{
					float k = -2.0f * sp->position.x;
					sp_pos.x += k * rb->attitude->xv.x;
					sp_pos.y += k * rb->attitude->xv.y;
					sp_pos.z += k * rb->attitude->xv.z;
					sp_pos.w += k * rb->attitude->xv.w;
				}

				if (FUN_005056b0(&seg, &sp_pos, sp_r, &hit_pt, &wall_norm))
				{
					int btype;
					FUN_005055b0(rb, &hit_pt, &wall_norm, &sp_pos, sp_r, &seg, dt);
					btype = (int)get_track_boundary_type(&lines[i].id);
					FUN_00508280(rb, hit_pt, wall_norm, btype);
				}

				sp = sp->next;
				idx++;
			}
		}
	}
}

// FUNCTION: 0x5055b0
static void FUN_005055b0(RIGID_BODY *rb, VECTOR *hit_pt, VECTOR *wall_normal, VECTOR *sphere_pos, float radius, WALL_SEGMENT *seg, float dt)
{
	float dot_val = vector_xyz_dot_product_function(&rb->attitude->zv, wall_normal);
	float dx, dz, dw;

	hit_pt->y = rb->position->y;
	FUN_00507c20(rb, rb->position, hit_pt, 0.0f, dot_val, 2);

	dx = (hit_pt->x - sphere_pos->x) + wall_normal->x * radius;
	dz = (hit_pt->z - sphere_pos->z) + wall_normal->z * radius;
	dw = (hit_pt->w - sphere_pos->w) + wall_normal->w * radius;

	rb->position->x += dx * 1.001f;
	rb->position->z += dz * 1.001f;
	rb->position->w += dw * 1.001f;

	FUN_005057d0(seg, rb, hit_pt, wall_normal, dt);
}

// FUNCTION: 0x5056b0
static int FUN_005056b0(WALL_SEGMENT *seg, VECTOR *sphere_pos, float radius, VECTOR *out_hit, VECTOR *out_normal)
{
	VECTOR d_start, d_end;
	float dist_n, t_start, t_end;

	d_start.x = seg->start.x - sphere_pos->x;
	d_start.y = seg->start.y - sphere_pos->y;
	d_start.z = seg->start.z - sphere_pos->z;
	d_start.w = seg->start.w - sphere_pos->w;

	d_end.x = seg->end.x - sphere_pos->x;
	d_end.y = seg->end.y - sphere_pos->y;
	d_end.z = seg->end.z - sphere_pos->z;
	d_end.w = seg->end.w - sphere_pos->w;

	dist_n = vector_xyz_dot_product_function(&d_start, &seg->normal);
	if (dist_n <= -radius || dist_n >= 0.0f)
		return 0;

	t_start = vector_xyz_dot_product_function(&d_start, &seg->dir);
	if (t_start >= radius)
		return 0;

	t_end = vector_xyz_dot_product_function(&d_end, &seg->dir);
	if (t_end <= -radius)
		return 0;

	*out_normal = seg->normal;
	out_hit->x = seg->end.x - t_end * seg->dir.x;
	out_hit->y = seg->end.y - t_end * seg->dir.y;
	out_hit->z = seg->end.z - t_end * seg->dir.z;
	out_hit->w = seg->end.w - t_end * seg->dir.w;
	return 1;
}

// FUNCTION: 0x5057d0
static void FUN_005057d0(WALL_SEGMENT *seg, RIGID_BODY *rb, VECTOR *hit_pt, VECTOR *wall_normal, float dt)
{
	VIEWPOINT inv_i;
	VECTOR r, wn, rot_v, v_pt;
	CAR_STATE *state;
	float v_n, num, ang_term, j, j_clamped, inv_dt;
	VECTOR tmp, inv_tmp, imp, r_local;

	(void)seg;
	if (rb->type == 5)
		copy_matrix(&inv_i, &((BODY_DATA *)rb->body_data)->inverse_world_inertia_tensor[0]);
	else
		copy_matrix(&inv_i, &((SIMPLE_BODY_DATA *)rb->body_data)->inverse_world_inertia_tensor);

	r.x = hit_pt->x - rb->position->x;
	r.y = rb->centre_of_gravity.y;
	r.z = hit_pt->z - rb->position->z;
	r.w = hit_pt->w - rb->position->w;
	wn = *wall_normal;

	vector_xyz_cross_product_function(&rot_v, &r, &rb->world_angular_velocity_zero_depth);
	v_pt.x = rb->velocity->x + rot_v.x;
	v_pt.y = rb->velocity->y + rot_v.y;
	v_pt.z = rb->velocity->z + rot_v.z;
	v_pt.w = rb->velocity->w + rot_v.w;

	if (vector_xyz_sqr_magnitude(&v_pt) <= 0.0f)
		return;

	v_n = vector_xyz_dot_product_function(&v_pt, &wn);
	if (v_n >= 0.0f)
		return;

	state = CAR_STATE_PTR(rb->id);
	num = -(1.0f + rb->collision_points[4].coefficient_of_restitution) * v_n;

	vector_xyz_cross_product_function(&tmp, &r, &wn);
	multiply_3d_matrix_vector(&inv_tmp, &inv_i, &tmp);
	vector_xyz_cross_product_function(&tmp, &inv_tmp, &r);
	ang_term = vector_xyz_dot_product_function(&tmp, &wn);

	j = num / (rb->inverse_mass + ang_term);
	j_clamped = CLAMP(j, 0.0f, s_wall_impulse_max);
	inv_dt = 1.0f / dt;

	imp.x = wn.x * j_clamped;
	imp.y = wn.y * j_clamped;
	imp.z = wn.z * j_clamped;
	imp.w = wn.w * j_clamped;

	multiply_3d_transpose_matrix_vector(&r_local, rb->attitude, &r);
	r_local.x = (r_local.x - rb->centre_of_gravity.x) * s_wall_lever_x;
	r_local.y = (r_local.y - rb->centre_of_gravity.y) * s_wall_lever_y;
	r_local.z = (r_local.z - rb->centre_of_gravity.z) * s_wall_lever_z;
	r_local.w = 0.0f;
	if (r_local.z < 0.0f)
		r_local.z *= s_wall_lever_z_rear;
	multiply_3d_matrix_vector(&r, rb->attitude, &r_local);

	FUN_00503900(rb, &imp, &r);

	if (rb->collision_points[0].terrain_collision == 0 &&
		rb->collision_points[1].terrain_collision == 0 &&
		rb->collision_points[2].terrain_collision == 0 &&
		rb->collision_points[3].terrain_collision == 0)
	{
		if (rb->velocity->y > 0.0f)
			rb->velocity->y = 0.0f;
	}

	if (rb->en->type == ENTITY_TYPE_CAR)
	{
		VECTOR wall_tan, apply_pt;
		float v_tan, sgn, drag;

		wall_tan.x = -wn.z;
		wall_tan.y = 0.0f;
		wall_tan.z = wn.x;
		wall_tan.w = 0.0f;

		v_tan = vector_xyz_dot_product_function(&wall_tan, rb->velocity);
		sgn = (v_tan < 0.0f) ? -1.0f : 1.0f;
		drag = s_wall_drag_min + (s_wall_drag_max - s_wall_drag_min) * fabsf(v_tan * 0.01f);
		if (state && state->step_clear_fields[1] == 0)
			drag *= 2.0f;

		apply_pt.x = rb->world_centre_of_gravity.x - 2.0f * rb->attitude->zv.x;
		apply_pt.y = rb->world_centre_of_gravity.y - 2.0f * rb->attitude->zv.y;
		apply_pt.z = rb->world_centre_of_gravity.z - 2.0f * rb->attitude->zv.z;
		apply_pt.w = rb->world_centre_of_gravity.w - 2.0f * rb->attitude->zv.w;

		func_4fe5c0(&apply_pt, &wall_tan, (-sgn) * inv_dt * drag, 0xc, rb);
	}

	if (state)
		state->step_clear_fields[1] = 1;
}

/* =========================================================================
 * Static track obstacles & bonuses collision (0x505c70 .. 0x506b0f)
 * ========================================================================= */

// FUNCTION: 0x505c70
void func_505c70(void)
{
	float dt = data_5948a4;
	int bucket;

	if (!get_track_entity())
		return;

	for (bucket = 0; bucket < NUM_ACTIVE_LISTS; bucket++)
	{
		LINKED_LIST *list = func_5019c0(bucket);
		LINKED_LIST_ELEMENT *elem = list->first_element;

		while (elem != NULL)
		{
			RIGID_BODY *rb = (RIGID_BODY *)(elem + 1);
			CAR_STATE *state = CAR_STATE_PTR(rb->id);
			PHYSICS_CAR_AUX *aux = car_aux_for_state(state);
			float r_body = get_object_3d_radius(state ? (object_3d_id_number)state->object_id : 0);
			float interp = state ? state->interpolant : 0.0f;
			int sec_off;

			for (sec_off = -1; sec_off <= 1; sec_off++)
			{
				ENTITY *sector = func_4eaeb0(interp, sec_off);
				ENTITY *obs_en;

				if (!sector)
					break;

				obs_en = fn_get_entity_first_child[sector->type][LIST_TYPE_OBSTACLE](sector, LIST_TYPE_OBSTACLE);
				while (obs_en != NULL)
				{
					if (obs_en != rb->en)
					{
						OBSTACLE_ENTITY *obs = (OBSTACLE_ENTITY *)obs_en->data;
						if (obs->data_a8_0 && obs->data_78 == NULL)
						{
							RIGID_BODY *obs_rb = NULL;
							int woke_flag = 0;
							VECTOR *obs_pos = &obs->viewpoint.position;
							float r_obs = get_object_3d_radius((object_3d_id_number)obs->object_shape);
							DATABASE_BODY *obs_body = (DATABASE_BODY *)obs->body;
							VIEWPOINT obs_att;
							float sqr_dist, sum_r;

							copy_matrix(&obs_att, &obs->viewpoint);
							sqr_dist = vector_xyz_sqr_range(obs_pos, rb->position);
							sum_r = r_body + r_obs;

							if (sqr_dist <= sum_r * sum_r)
							{
								COLLISION_SPHERE *obs_sp;

								if (state && state->collision_count == 0)
									FUN_00507b40(state, rb->attitude, rb->position);

								obs_sp = obs_body ? obs_body->collision_sphere_list : NULL;
								while (obs_sp != NULL)
								{
									VECTOR scaled_obs, rot_obs;
									SPHERE_TEST s_obs;
									COLLISION_SPHERE *body_sp;
									int b_idx;

									scaled_obs.x = obs_sp->position.x * obs->scale.x;
									scaled_obs.y = obs_sp->position.y * obs->scale.y;
									scaled_obs.z = obs_sp->position.z * obs->scale.z;
									scaled_obs.w = obs_sp->position.w * obs->scale.w;
									multiply_3d_matrix_vector(&rot_obs, &obs_att, &scaled_obs);

									s_obs.position.x = rot_obs.x + obs_pos->x;
									s_obs.position.y = rot_obs.y + obs_pos->y;
									s_obs.position.z = rot_obs.z + obs_pos->z;
									s_obs.position.w = rot_obs.w + obs_pos->w;
									s_obs.radius = obs_sp->radius * obs->scale.w;

									body_sp = aux ? aux->collision_sphere_list : NULL;
									b_idx = 0;
									while (body_sp && b_idx < MAX_WORLD_SPHERES)
									{
										SPHERE_TEST s_body;
										VECTOR hit_pt, hit_norm;
										float pen;
										int mirror_body = (body_sp->position.x != 0.0f);
										int mirror_obs = (scaled_obs.x != 0.0f);

										s_body.position = state->world_spheres[b_idx];
										s_body.radius = state->world_spheres[b_idx].w;

										if (FUN_00504520(&s_obs, &s_body, &hit_pt, &hit_norm, &pen))
										{
											FUN_00506350(rb, &obs_rb, &hit_pt, &hit_norm, &s_obs.position, s_obs.radius, pen, &woke_flag, obs_en, dt);
											state->collision_count = 0;
										}

										if (mirror_obs)
										{
											float ko = -2.0f * scaled_obs.x;
											s_obs.position.x += ko * obs_att.xv.x;
											s_obs.position.y += ko * obs_att.xv.y;
											s_obs.position.z += ko * obs_att.xv.z;
											s_obs.position.w += ko * obs_att.xv.w;

											if (FUN_00504520(&s_obs, &s_body, &hit_pt, &hit_norm, &pen))
											{
												FUN_00506350(rb, &obs_rb, &hit_pt, &hit_norm, &s_obs.position, s_obs.radius, pen, &woke_flag, obs_en, dt);
												state->collision_count = 0;
											}

											s_obs.position.x -= ko * obs_att.xv.x;
											s_obs.position.y -= ko * obs_att.xv.y;
											s_obs.position.z -= ko * obs_att.xv.z;
											s_obs.position.w -= ko * obs_att.xv.w;
										}

										if (mirror_obs && mirror_body)
										{
											float kb = -2.0f * body_sp->position.x * rb->body_data_scaling_vector.x;
											s_body.position.x = state->world_spheres[b_idx].x + kb * rb->attitude->xv.x;
											s_body.position.y = state->world_spheres[b_idx].y + kb * rb->attitude->xv.y;
											s_body.position.z = state->world_spheres[b_idx].z + kb * rb->attitude->xv.z;
											s_body.position.w = state->world_spheres[b_idx].w + kb * rb->attitude->xv.w;

											if (FUN_00504520(&s_obs, &s_body, &hit_pt, &hit_norm, &pen))
											{
												FUN_00506350(rb, &obs_rb, &hit_pt, &hit_norm, &s_obs.position, s_obs.radius, pen, &woke_flag, obs_en, dt);
												state->collision_count = 0;
											}

											s_body.position.x = state->world_spheres[b_idx].x - kb * rb->attitude->xv.x;
											s_body.position.y = state->world_spheres[b_idx].y - kb * rb->attitude->xv.y;
											s_body.position.z = state->world_spheres[b_idx].z - kb * rb->attitude->xv.z;
											s_body.position.w = state->world_spheres[b_idx].w - kb * rb->attitude->xv.w;
										}

										if (mirror_body)
										{
											float kb = -2.0f * body_sp->position.x * rb->body_data_scaling_vector.x;
											s_body.position.x = state->world_spheres[b_idx].x + kb * rb->attitude->xv.x;
											s_body.position.y = state->world_spheres[b_idx].y + kb * rb->attitude->xv.y;
											s_body.position.z = state->world_spheres[b_idx].z + kb * rb->attitude->xv.z;
											s_body.position.w = state->world_spheres[b_idx].w + kb * rb->attitude->xv.w;

											if (FUN_00504520(&s_obs, &s_body, &hit_pt, &hit_norm, &pen))
											{
												FUN_00506350(rb, &obs_rb, &hit_pt, &hit_norm, &s_obs.position, s_obs.radius, pen, &woke_flag, obs_en, dt);
												state->collision_count = 0;
											}
										}

										multiply_3d_matrix_vector(&rot_obs, &obs_att, &scaled_obs);
										s_obs.position.x = rot_obs.x + obs_pos->x;
										s_obs.position.y = rot_obs.y + obs_pos->y;
										s_obs.position.z = rot_obs.z + obs_pos->z;
										s_obs.position.w = rot_obs.w + obs_pos->w;

										body_sp = body_sp->next;
										b_idx++;
									}

									obs_sp = obs_sp->next;
								}
							}
						}
					}
					obs_en = fn_get_entity_child_succ[obs_en->type][LIST_TYPE_OBSTACLE](obs_en, LIST_TYPE_OBSTACLE);
				}
			}

			elem = elem->next;
		}
	}
}

/* Helper to bind a recycled PHYSICS_CUBE to an obstacle entity (LP64-safe via g_physics_car_aux) */
static void attach_cube_to_obstacle(RIGID_BODY *cube, ENTITY *obs_en, DATABASE_MATERIAL *mat_for_init)
{
	OBSTACLE_ENTITY *obs = (OBSTACLE_ENTITY *)obs_en->data;
	DATABASE_BODY *body = (DATABASE_BODY *)obs->body;
	CAR_STATE *cs = CAR_STATE_PTR(cube->id);
	PHYSICS_CAR_AUX *aux = car_aux_for_state(cs);

	if (cs)
	{
		cs->object_id = obs->object_shape;
		cs->body = body;
		cs->interpolant = obs->interpolant;
		cs->collision_count = 0;
		cs->unknown_2c0 = (int)cube->id + 1;
	}
	if (aux)
	{
		aux->material = (DATABASE_MATERIAL *)obs->material;
		aux->point_mass_list = body ? body->point_mass_list : NULL;
		aux->collision_sphere_list = body ? body->collision_sphere_list : NULL;
		aux->body = body;
	}

	func_501870(cube, 1);
	obs->data_10 = (short)cube->id;
	cube->type = 2;
	FUN_004fb640(cube, obs_en, (object_3d_id_number)obs->object_shape, 2, mat_for_init);
	if (cs)
		cs->collision_count = 0;
}

// FUNCTION: 0x506350
static void FUN_00506350(RIGID_BODY *rb, RIGID_BODY **out_obs_rb, VECTOR *hit_pt, VECTOR *normal,
	VECTOR *obs_sphere_pos, float obs_radius, float pen, int *woke_flag, ENTITY *obs_en, float dt)
{
	OBSTACLE_ENTITY *obs = (OBSTACLE_ENTITY *)obs_en->data;
	VECTOR *obs_pos = &obs->viewpoint.position;
	DATABASE_MATERIAL *mat = (DATABASE_MATERIAL *)obs->material;
	VECTOR r, rot_v, v_pt, rel_pt;
	float vn;

	(void)obs_sphere_pos;
	(void)obs_radius;

	r.x = (hit_pt->x - rb->position->x) - rb->world_centre_of_gravity.x;
	r.y = (hit_pt->y - rb->position->y) - rb->world_centre_of_gravity.y;
	r.z = (hit_pt->z - rb->position->z) - rb->world_centre_of_gravity.z;
	r.w = (hit_pt->w - rb->position->w) - rb->world_centre_of_gravity.w;

	vector_xyz_cross_product_function(&rot_v, &r, &rb->world_angular_velocity_zero_depth);
	v_pt.x = rb->velocity->x + rot_v.x;
	v_pt.y = rb->velocity->y + rot_v.y;
	v_pt.z = rb->velocity->z + rot_v.z;
	v_pt.w = rb->velocity->w + rot_v.w;

	vn = fabsf(vector_xyz_dot_product_function(normal, &v_pt));
	obs->data_a8_2 = 1;

	if ((vn > 0.25f || pen > 0.03f) && mat && mat->moveable)
	{
		if (*woke_flag == 0)
		{
			RIGID_BODY *cube = get_physics_cube(rb);
			ENTITY *frag;

			*out_obs_rb = cube;
			if (cube != NULL)
				attach_cube_to_obstacle(cube, obs_en, mat);
			*woke_flag = 1;

			frag = fn_get_entity_first_child[obs_en->type][LIST_TYPE_FRAGMENT](obs_en, LIST_TYPE_FRAGMENT);
			if (!frag)
				frag = fn_get_entity_parent[obs_en->type][LIST_TYPE_FRAGMENT](obs_en, LIST_TYPE_FRAGMENT);

			while (frag != NULL)
			{
				OBSTACLE_ENTITY *fobs = (OBSTACLE_ENTITY *)frag->data;
				ENTITY *next_frag;

				if (fn_get_entity_parent[frag->type][LIST_TYPE_FRAGMENT](frag, LIST_TYPE_FRAGMENT) != NULL &&
					fn_get_entity_child_succ[frag->type][LIST_TYPE_FRAGMENT](frag, LIST_TYPE_FRAGMENT) != NULL)
				{
					next_frag = fn_get_entity_child_succ[frag->type][LIST_TYPE_FRAGMENT](frag, LIST_TYPE_FRAGMENT);
				}
				else
				{
					next_frag = fn_get_entity_first_child[frag->type][LIST_TYPE_FRAGMENT](frag, LIST_TYPE_FRAGMENT);
				}

				fobs->data_a8_2 = 1;
				if (fobs->data_78 == NULL && frag != obs_en)
				{
					RIGID_BODY *fcube = get_physics_cube(rb);
					if (fcube != NULL)
						attach_cube_to_obstacle(fcube, frag, mat);
					delete_entity_from_parents_child_list(frag, LIST_TYPE_FRAGMENT);
				}

				frag = next_frag;
			}
		}
	}
	else
	{
		*out_obs_rb = (RIGID_BODY *)obs->data_78;
	}

	rel_pt.x = hit_pt->x - obs_pos->x;
	rel_pt.y = hit_pt->y - obs_pos->y;
	rel_pt.z = hit_pt->z - obs_pos->z;
	rel_pt.w = hit_pt->w - obs_pos->w;

	FUN_005045e0(*out_obs_rb, rb, obs_pos, pen, &rel_pt, normal);
	FUN_00504aa0(*out_obs_rb, rb, obs_pos, &rel_pt, normal, dt);
}

// FUNCTION: 0x506790
void func_506790(void)
{
	ENTITY *track_en = get_track_entity();
	ENTITY *bonus_en;

	if (!track_en)
		return;

	bonus_en = fn_get_entity_first_child[track_en->type][LIST_TYPE_BONUS](track_en, LIST_TYPE_BONUS);
	while (bonus_en != NULL)
	{
		BONUS_ENTITY *bonus = (BONUS_ENTITY *)bonus_en->data;

		if (bonus->data_1c_0 && !bonus->data_1c_1)
		{
			VECTOR *bonus_pos = &bonus->viewpoint.position;
			float r_bonus = get_object_3d_radius((object_3d_id_number)bonus->object_id);
			DATABASE_BODY *bonus_body = (DATABASE_BODY *)bonus->body;
			VIEWPOINT bonus_att;
			int bucket;

			copy_matrix(&bonus_att, &bonus->viewpoint);

			for (bucket = 0; bucket < NUM_ACTIVE_LISTS; bucket++)
			{
				LINKED_LIST *list = func_5019c0(bucket);
				LINKED_LIST_ELEMENT *elem = list->first_element;

				while (elem != NULL)
				{
					RIGID_BODY *rb = (RIGID_BODY *)(elem + 1);
					if (rb->en->type == ENTITY_TYPE_CAR)
					{
						CAR_STATE *state = CAR_STATE_PTR(rb->id);
						PHYSICS_CAR_AUX *aux = car_aux_for_state(state);
						float r_car = get_object_3d_radius(state ? (object_3d_id_number)state->object_id : 0);
						float sqr_dist = vector_xyz_sqr_range(bonus_pos, rb->position);
						float sum_r = r_car + r_bonus;

						if (sqr_dist <= sum_r * sum_r)
						{
							COLLISION_SPHERE *bsp;

							if (state && state->collision_count == 0)
								FUN_00507b40(state, rb->attitude, rb->position);

							bsp = bonus_body ? bonus_body->collision_sphere_list : NULL;
							while (bsp != NULL)
							{
								VECTOR scaled_b, rot_b;
								SPHERE_TEST s_bonus;
								COLLISION_SPHERE *csp;
								int c_idx;

								scaled_b.x = bsp->position.x * bonus->scale.x;
								scaled_b.y = bsp->position.y * bonus->scale.y;
								scaled_b.z = bsp->position.z * bonus->scale.z;
								scaled_b.w = bsp->position.w * bonus->scale.w;
								multiply_3d_matrix_vector(&rot_b, &bonus_att, &scaled_b);

								s_bonus.position.x = rot_b.x + bonus_pos->x;
								s_bonus.position.y = rot_b.y + bonus_pos->y;
								s_bonus.position.z = rot_b.z + bonus_pos->z;
								s_bonus.position.w = rot_b.w + bonus_pos->w;
								s_bonus.radius = bsp->radius * bonus->scale.w;

								csp = aux ? aux->collision_sphere_list : NULL;
								c_idx = 0;
								while (csp && c_idx < MAX_WORLD_SPHERES)
								{
									SPHERE_TEST s_car;
									VECTOR hit_pt, hit_norm;
									float pen;

									s_car.position = state->world_spheres[c_idx];
									s_car.radius = state->world_spheres[c_idx].w;

									if (FUN_00504520(&s_bonus, &s_car, &hit_pt, &hit_norm, &pen))
									{
										if (((CAR_ENTITY *)rb->en->data)->control_type == 5)
										{
											notify_entity(MESSAGE_TYPE_GAMEPLAY_AI, get_gameplay_entity(), rb->en, bonus_en);
										}
									}

									{
										float k = -2.0f * csp->position.x * rb->body_data_scaling_vector.x;
										s_car.position.x = state->world_spheres[c_idx].x + k * rb->attitude->xv.x;
										s_car.position.y = state->world_spheres[c_idx].y + k * rb->attitude->xv.y;
										s_car.position.z = state->world_spheres[c_idx].z + k * rb->attitude->xv.z;
										s_car.position.w = state->world_spheres[c_idx].w + k * rb->attitude->xv.w;
									}

									if (FUN_00504520(&s_bonus, &s_car, &hit_pt, &hit_norm, &pen))
									{
										if (((CAR_ENTITY *)rb->en->data)->control_type == 5)
										{
											notify_entity(MESSAGE_TYPE_GAMEPLAY_AI, get_gameplay_entity(), rb->en, bonus_en);
										}
									}

									csp = csp->next;
									c_idx++;
								}

								bsp = bsp->next;
							}
						}
					}
					elem = elem->next;
				}
			}
		}

		bonus_en = fn_get_entity_child_succ[bonus_en->type][LIST_TYPE_BONUS](bonus_en, LIST_TYPE_BONUS);
	}
}

/* =========================================================================
 * Ground elevation interpolation & look-ahead caching (0x506b10 .. 0x507b3f)
 * ========================================================================= */

// FUNCTION: 0x506b10
static void FUN_00506b10(RIGID_BODY *rb, COLLISION_POINT *cp, VECTOR *world_pt, VECTOR *out_elev, VECTOR *out_norm, float dt)
{
	VECTOR rot_v, v_pt, perp, delta_ahead, delta_behind;
	float lat_dist, t, t_clamped, bump = 0.0f;
	SURFACE_STRUCT *surf;

	(void)dt;
	if (rb->type == 5)
	{
		VECTOR r;
		r.x = cp->world_position.x - rb->world_centre_of_gravity.x;
		r.y = cp->world_position.y - rb->world_centre_of_gravity.y;
		r.z = cp->world_position.z - rb->world_centre_of_gravity.z;
		r.w = cp->world_position.w - rb->world_centre_of_gravity.w;
		vector_xyz_cross_product_function(&rot_v, &r, &rb->world_angular_velocity_zero_depth);
	}
	else
	{
		SIMPLE_BODY_DATA *sbd = (SIMPLE_BODY_DATA *)rb->body_data;
		vector_xyz_cross_product_function(&rot_v, &cp->world_position, &sbd->angular_velocity);
	}

	v_pt.x = rb->velocity->x + rot_v.x;
	v_pt.y = rb->velocity->y + rot_v.y;
	v_pt.z = rb->velocity->z + rot_v.z;
	v_pt.w = rb->velocity->w + rot_v.w;

	(void)vector_xyz_dot_product_function(&v_pt, &cp->terrain_direction);
	(void)vector_xyz_dot_product_function(&rb->attitude->zv, &cp->terrain_direction);

	perp.x = cp->terrain_direction.z;
	perp.y = 0.0f;
	perp.z = -cp->terrain_direction.x;
	perp.w = 0.0f;

	delta_ahead.x = world_pt->x - cp->terrain_look_ahead_point.x;
	delta_ahead.y = world_pt->y - cp->terrain_look_ahead_point.y;
	delta_ahead.z = world_pt->z - cp->terrain_look_ahead_point.z;
	delta_ahead.w = world_pt->w - cp->terrain_look_ahead_point.w;
	lat_dist = vector_xyz_dot_product_function(&perp, &delta_ahead);

	if (cp->terrain_t_value > cp->terrain_gap || cp->terrain_t_value < 0.0f || fabsf(lat_dist) > cp->terrain_gap * 0.25f)
	{
		FUN_00506fd0(rb, cp, world_pt, &v_pt,
			&cp->terrain_look_ahead_point, &cp->terrain_look_ahead_normal,
			&cp->terrain_look_behind_point, &cp->terrain_look_behind_normal, 1.0f);
	}

	delta_behind.x = world_pt->x - cp->terrain_look_behind_point.x;
	delta_behind.y = world_pt->y - cp->terrain_look_behind_point.y;
	delta_behind.z = world_pt->z - cp->terrain_look_behind_point.z;
	delta_behind.w = world_pt->w - cp->terrain_look_behind_point.w;

	cp->terrain_t_value = vector_xz_dot_product_function(&delta_behind, &cp->terrain_direction);
	t = cp->terrain_t_value * cp->one_over_terrain_gap;

	out_elev->x = cp->terrain_look_behind_point.x + (cp->terrain_look_ahead_point.x - cp->terrain_look_behind_point.x) * t;
	out_elev->y = cp->terrain_look_behind_point.y + (cp->terrain_look_ahead_point.y - cp->terrain_look_behind_point.y) * t;
	out_elev->z = cp->terrain_look_behind_point.z + (cp->terrain_look_ahead_point.z - cp->terrain_look_behind_point.z) * t;
	out_elev->w = cp->terrain_look_behind_point.w + (cp->terrain_look_ahead_point.w - cp->terrain_look_behind_point.w) * t;

	t_clamped = CLAMP(t, 0.0f, 1.0f);
	out_norm->x = cp->terrain_look_behind_normal.x + (cp->terrain_look_ahead_normal.x - cp->terrain_look_behind_normal.x) * t_clamped;
	out_norm->y = cp->terrain_look_behind_normal.y + (cp->terrain_look_ahead_normal.y - cp->terrain_look_behind_normal.y) * t_clamped;
	out_norm->z = cp->terrain_look_behind_normal.z + (cp->terrain_look_ahead_normal.z - cp->terrain_look_behind_normal.z) * t_clamped;
	out_norm->w = cp->terrain_look_behind_normal.w + (cp->terrain_look_ahead_normal.w - cp->terrain_look_behind_normal.w) * t_clamped;

	if (cp->collision_type == 2)
	{
		bump = FUN_00507a60(cp);
		out_elev->x += out_norm->x * bump;
		out_elev->y += out_norm->y * bump;
		out_elev->z += out_norm->z * bump;
		out_elev->w += out_norm->w * bump;
	}

	surf = get_database_track_surface_info_data((int)cp->surface_type);
	if (fabsf(bump) - surf->wetness < 0.01f)
	{
		unsigned int tex = get_3d_ground_last_elevation_system_texture(cp->terrain_cache);
		if ((tex & 0xffu) != 0xffu &&
			(tex & 0xf00u) != 0xf00u &&
			(tex & 0xf000u) != 0xf000u &&
			(tex & 0xffff0000u) != 0xffff0000u &&
			tex != cp->texture_id)
		{
			unsigned int idx = tex >> 16;
			int new_surf = (idx < TRACK_SURFACE_TABLE_SIZE) ? data_8f20b0[idx] : (int)cp->surface_type;

			if ((int)cp->surface_type != new_surf)
			{
				cp->on_surface_timer = 0.0f;
				cp->texture_id = tex;
				cp->texture_index = (int)idx;
				if (cp->wheel_data)
				{
					cp->wheel_data->delta_wheel_angle = 0.0f;
					cp->wheel_data->wheel_angle = 0.0f;
				}
			}
			cp->surface_type = (unsigned char)new_surf;
		}
	}
}

// FUNCTION: 0x506fd0
static void FUN_00506fd0(RIGID_BODY *rb, COLLISION_POINT *cp, VECTOR *world_pt, VECTOR *vel,
	VECTOR *look_ahead_pt, VECTOR *look_ahead_norm, VECTOR *look_behind_pt, VECTOR *look_behind_norm, float scale)
{
	VECTOR dir, rel, rot_v;
	VECTOR *omega;
	float gap, h = 0.0f;

	(void)scale;
	dir.x = vel->x;
	dir.y = 0.0f;
	dir.z = vel->z;
	dir.w = vel->w;

	if (vector_xyz_sqr_magnitude(&dir) > 1.0f)
	{
		vector_xyz_safe_normalise_function(&dir, &dir);
	}
	else
	{
		dir = rb->attitude->zv;
		if (vector_xyz_dot_product_function(&rb->attitude->zv, vel) < 0.0f)
		{
			dir.x = -dir.x;
			dir.y = -dir.y;
			dir.z = -dir.z;
			dir.w = -dir.w;
		}
	}

	gap = fabsf(vector_xyz_dot_product_function(rb->velocity, &rb->attitude->zv)) * s_lookahead_speed_scale;
	cp->terrain_gap = CLAMP(gap, 0.25f, 5.0f);

	look_ahead_pt->x = world_pt->x + dir.x * cp->terrain_gap;
	look_ahead_pt->y = world_pt->y + dir.y * cp->terrain_gap;
	look_ahead_pt->z = world_pt->z + dir.z * cp->terrain_gap;
	look_ahead_pt->w = world_pt->w + dir.w * cp->terrain_gap;

	rel.x = look_ahead_pt->x - rb->position->x;
	rel.y = look_ahead_pt->y - rb->position->y;
	rel.z = look_ahead_pt->z - rb->position->z;
	rel.w = look_ahead_pt->w - rb->position->w;

	omega = (rb->type == 5)
		? &((BODY_DATA *)rb->body_data)->angular_velocity[0]
		: &((SIMPLE_BODY_DATA *)rb->body_data)->angular_velocity;
	vector_xyz_cross_product_function(&rot_v, &rel, omega);

	look_ahead_pt->x += rot_v.x * data_5948a4;
	look_ahead_pt->y += rot_v.y * data_5948a4;
	look_ahead_pt->z += rot_v.z * data_5948a4;
	look_ahead_pt->w += rot_v.w * data_5948a4;

	if (rb->type == 5)
	{
		int num_lines = 0;
		TRACK_BOUNDARY_LINE *lines;
		VECTOR best = *look_behind_pt;
		VECTOR p0, p1;
		float best_t = 1.0f;
		int i;

		lines = get_track_boundary_lines(world_pt->x, world_pt->z, &num_lines);
		p0.x = world_pt->x; p0.y = 0.0f; p0.z = world_pt->z; p0.w = world_pt->w;
		p1.x = look_behind_pt->x; p1.y = 0.0f; p1.z = look_behind_pt->z; p1.w = look_behind_pt->w;

		for (i = 0; i < num_lines; i++)
		{
			VECTOR a = { lines[i].x, 0.0f, lines[i].z, 0.0f };
			VECTOR b = { lines[i].x + lines[i].direction_x * lines[i].length, 0.0f,
				lines[i].z + lines[i].direction_z * lines[i].length, 0.0f };
			VECTOR hit;
			float t1, t2;

			if (infinite_line_line_2d_intercept(a, b, p0, p1, &hit, &t1, &t2))
			{
				if (t1 >= 0.0f && t1 <= 1.0f && t2 >= 0.0f && t2 <= 1.0f && t1 < best_t)
				{
					VECTOR n;
					n.x = a.z - b.z;
					n.y = 0.0f;
					n.z = -(a.x - b.x);
					n.w = 0.0f;
					vector_xyz_safe_normalise_function(&n, &n);
					best_t = t1;
					best.x = hit.x + n.x * 0.01f;
					best.y = hit.y + n.y * 0.01f;
					best.z = hit.z + n.z * 0.01f;
					best.w = hit.w + n.w * 0.01f;
				}
			}
		}

		if (best_t < 1.0f)
			p0 = best;

		*look_behind_pt = p0;
		*look_behind_norm = *look_ahead_norm;

		if (get_3d_ground_elevation(*look_behind_pt, 0, &h, look_behind_norm, cp->terrain_cache))
		{
			look_behind_pt->y = h;
		}
		else
		{
			look_behind_pt->y = world_pt->y;
			if (rb->en->type == ENTITY_TYPE_OBSTACLE)
				func_4da3d0(rb->en, 0, 1);
		}

		num_lines = 0;
		lines = get_track_boundary_lines(look_ahead_pt->x, look_ahead_pt->z, &num_lines);
		p0.x = look_ahead_pt->x; p0.y = 0.0f; p0.z = look_ahead_pt->z; p0.w = look_ahead_pt->w;
		p1.x = look_behind_pt->x; p1.y = 0.0f; p1.z = look_behind_pt->z; p1.w = look_behind_pt->w;

		for (i = 0; i < num_lines; i++)
		{
			VECTOR a = { lines[i].x, 0.0f, lines[i].z, 0.0f };
			VECTOR b = { lines[i].x + lines[i].direction_x * lines[i].length, 0.0f,
				lines[i].z + lines[i].direction_z * lines[i].length, 0.0f };
			VECTOR hit;
			float t1, t2;

			if (infinite_line_line_2d_intercept(a, b, p0, p1, &hit, &t1, &t2))
			{
				if (t1 >= 0.0f && t1 <= 1.0f && t2 >= 0.0f && t2 <= 1.0f)
				{
					VECTOR n;
					n.x = a.z - b.z;
					n.y = 0.0f;
					n.z = -(a.x - b.x);
					n.w = 0.0f;
					vector_xyz_safe_normalise_function(&n, &n);
					look_ahead_pt->x = hit.x + n.x * 0.05f;
					look_ahead_pt->y = hit.y + n.y * 0.05f;
					look_ahead_pt->z = hit.z + n.z * 0.05f;
					look_ahead_pt->w = hit.w + n.w * 0.05f;
					p0.x = look_ahead_pt->x;
					p0.y = 0.0f;
					p0.z = look_ahead_pt->z;
					p0.w = look_ahead_pt->w;
				}
			}
		}
	}
	else
	{
		look_behind_pt->x = world_pt->x - 0.1f * cp->terrain_direction.x;
		look_behind_pt->y = world_pt->y - 0.1f * cp->terrain_direction.y;
		look_behind_pt->z = world_pt->z - 0.1f * cp->terrain_direction.z;
		look_behind_pt->w = world_pt->w - 0.1f * cp->terrain_direction.w;
		*look_behind_norm = *look_ahead_norm;

		if (get_3d_ground_elevation(*look_behind_pt, 0, &h, look_behind_norm, cp->terrain_cache))
		{
			look_behind_pt->y = h;
		}
		else if (rb->en->type == ENTITY_TYPE_OBSTACLE)
		{
			func_4da3d0(rb->en, 0, 1);
		}
	}

	g_phy_coll_stats[0] += 1.0f;
	if (get_3d_ground_elevation(*look_ahead_pt, 0, &h, look_ahead_norm, cp->terrain_cache))
	{
		look_ahead_pt->y = h;
	}
	else
	{
		look_ahead_pt->y = world_pt->y;
		if (rb->en->type == ENTITY_TYPE_OBSTACLE)
			func_4da3d0(rb->en, 0, 1);
	}

	cp->terrain_gap = vector_xyz_range(look_behind_pt, look_ahead_pt);
	if (cp->terrain_gap > 0.0f)
	{
		cp->one_over_terrain_gap = 1.0f / cp->terrain_gap;
		cp->terrain_direction.x = look_ahead_pt->x - look_behind_pt->x;
		cp->terrain_direction.y = look_ahead_pt->y - look_behind_pt->y;
		cp->terrain_direction.z = look_ahead_pt->z - look_behind_pt->z;
		cp->terrain_direction.w = look_ahead_pt->w - look_behind_pt->w;
		vector_xyz_normalise_given_magnitude_function(&cp->terrain_direction, &cp->terrain_direction, cp->terrain_gap);
	}
	else
	{
		cp->terrain_direction.x = 0.0f;
		cp->terrain_direction.y = 0.0f;
		cp->terrain_direction.z = 1.0f;
		cp->terrain_direction.w = 0.0f;
		cp->one_over_terrain_gap = 1.0f;
	}
}

// FUNCTION: 0x507a60
static float FUN_00507a60(COLLISION_POINT *cp)
{
	SURFACE_STRUCT *surf = get_database_track_surface_info_data((int)cp->surface_type);
	float sink = surf->wetness;
	float t;
	float clamped_sink;
	float wave;

	cp->on_surface_timer += data_5948a4;
	t = CLAMP(cp->on_surface_timer, 0.0f, 0.5f);
	if (sink != 0.0f)
	{
		sink *= t * 2.0f;
	}

	clamped_sink = CLAMP(sink, -surf->bump_amplitude, surf->bump_amplitude);
	wave = sinf(surf->bump_frequency * cp->wheel_data->wheel_angle) * surf->bump_amplitude;
	cp->terrain_amplitude = wave;
	return wave - clamped_sink;
}

/* =========================================================================
 * Cached spheres, collision flags, camera query, audio & vibration (0x507b40 .. 0x508671)
 * ========================================================================= */

// FUNCTION: 0x507b40
static void FUN_00507b40(CAR_STATE *state, VIEWPOINT *att, VECTOR *pos)
{
	PHYSICS_CAR_AUX *aux = car_aux_for_state(state);
	COLLISION_SPHERE *sp = aux ? aux->collision_sphere_list : NULL;
	RIGID_BODY *rb = state->rb;
	int i = 0;

	state->collision_count = 1;
	while (sp && i < MAX_WORLD_SPHERES)
	{
		VECTOR scaled, world;
		scaled.x = sp->position.x * rb->body_data_scaling_vector.x;
		scaled.y = sp->position.y * rb->body_data_scaling_vector.y;
		scaled.z = sp->position.z * rb->body_data_scaling_vector.z;
		scaled.w = sp->position.w * rb->body_data_scaling_vector.w;
		multiply_3d_matrix_vector(&world, att, &scaled);

		state->world_spheres[i].x = world.x + pos->x;
		state->world_spheres[i].y = world.y + pos->y;
		state->world_spheres[i].z = world.z + pos->z;
		state->world_spheres[i].w = sp->radius * rb->body_data_scaling_vector.w;

		sp = sp->next;
		i++;
	}
}

// FUNCTION: 0x507c20
static void FUN_00507c20(RIGID_BODY *rb, VECTOR *pos_a, VECTOR *pos_b, float radius_b, float dot_val, int bit_base)
{
	VECTOR dir;
	float range, dot_z;

	dir.x = pos_b->x - pos_a->x;
	dir.y = pos_b->y - pos_a->y;
	dir.z = pos_b->z - pos_a->z;
	dir.w = pos_b->w - pos_a->w;

	range = vector_xyz_magnitude(&dir);
	if (range > 0.0f)
	{
		vector_xyz_normalise_given_magnitude_function(&dir, &dir, range);
	}

	range -= radius_b;
	dot_z = vector_xyz_dot_product_function(&dir, &rb->attitude->zv);

	if (dot_z > 0.707f)
	{
		rb->collision_type |= bit_base;
		range -= (1.0f - dot_z) * rb->x_max + dot_z * rb->z_max;
	}
	else if (dot_z < -0.707)
	{
		rb->collision_type |= (bit_base << 1);
		range -= (-rb->z_min) * (-dot_z) + (1.0f + dot_z) * rb->x_max;
	}
	else
	{
		float dot_x = vector_xyz_dot_product_function(&dir, &rb->attitude->xv);
		if (dot_x > 0.0f)
		{
			rb->collision_type |= (bit_base << 3);
			range -= (1.0f - dot_x) * rb->z_max + dot_x * rb->x_max;
		}
		else
		{
			rb->collision_type |= (bit_base << 2);
			range -= (-rb->x_min) * (-dot_x) + (1.0f + dot_x) * rb->z_max;
		}
	}

	if (range < rb->collision_type_range)
		rb->collision_type_range = range;
	if (rb->collision_type_range < 0.0f)
		rb->collision_type_range = 0.0f;
	rb->collision_dot_product = dot_val;
}

// FUNCTION: 0x507de0
int func_507de0(COLLISION_SPHERE *sphere, RIGID_BODY *rb, VECTOR *position)
{
	CAR_STATE *state;
	SPHERE_TEST car_sphere, cam_sphere;
	VECTOR hit_pt, hit_norm;
	float pen;

	if (rb->active_flag == 0)
		return 0;

	state = CAR_STATE_PTR(rb->id);
	if (!state || !state->car_db)
		return 0;

	car_sphere.position = *rb->position;
	car_sphere.radius = state->car_db->camera_collision_sphere_radius;

	cam_sphere.position = sphere->position;
	cam_sphere.radius = sphere->radius;

	if (!FUN_00504520(&car_sphere, &cam_sphere, &hit_pt, &hit_norm, &pen))
		return 0;

	position->x = hit_norm.x * sphere->radius + hit_pt.x;
	position->y = hit_norm.y * sphere->radius + hit_pt.y;
	position->z = hit_norm.z * sphere->radius + hit_pt.z;
	position->w = hit_norm.w * sphere->radius + hit_pt.w;
	return 1;
}

// FUNCTION: 0x507eb0
static void FUN_00507eb0(RIGID_BODY *rb1, RIGID_BODY *rb2, VECTOR hit_pt, VECTOR normal)
{
	float v1_n = vector_xyz_dot_product_function(&normal, rb1->velocity);
	float v2_n = vector_xyz_dot_product_function(&normal, rb2->velocity);
	float rel_speed = fabsf(v1_n - v2_n);

	if (rb1->en->type == ENTITY_TYPE_CAR)
	{
		CAR_STATE *state1 = CAR_STATE_PTR(rb1->id);
		if (state1)
			state1->step_clear_fields[2] = 1;

		if (rb2->en->type == ENTITY_TYPE_CAR)
		{
			if (state1 && state1->collision_sound_timer == 0.0f)
			{
				int snd_type;
				float vol;

				if (rel_speed < 3.0f)
				{
					vol = CLAMP(rel_speed * (1.0f / 3.0f), 0.0f, 1.0f);
					snd_type = (RANDOM_NUMBER() % 2) + 14;
				}
				else if (rel_speed < 10.0f)
				{
					vol = CLAMP(rel_speed * 0.1f, 0.8f, 1.0f);
					snd_type = (RANDOM_NUMBER() % 2) + 16;
				}
				else
				{
					vol = CLAMP(rel_speed * (1.0f / 17.0f), 1.0f, 1.0f);
					snd_type = (RANDOM_NUMBER() % 2) + 12;
				}

				play_any_sound(snd_type, &hit_pt, rb1->velocity, vol);
				FUN_005085d0(rb1, rb2, rel_speed);
				FUN_005085d0(rb2, rb1, rel_speed);
				state1->collision_sound_timer = 0.5f;
			}

			if (((CAR_ENTITY *)rb1->en->data)->control_type == 5 ||
				((CAR_ENTITY *)rb2->en->data)->control_type == 5)
			{
				notify_entity(MESSAGE_TYPE_GAMEPLAY_PER_CAR_COLLISION, get_gameplay_entity(), rb1->en, rb2->en);
			}
		}
	}

	if (rb2->en->type == ENTITY_TYPE_CAR &&
		((CAR_ENTITY *)rb2->en->data)->control_type == 5 &&
		rb1->en->type == ENTITY_TYPE_OBSTACLE)
	{
		CAR_STATE *state2 = CAR_STATE_PTR(rb2->id);
		OBSTACLE_ENTITY *obs = (OBSTACLE_ENTITY *)rb1->en->data;

		if (state2 && state2->collision_sound_timer == 0.0f)
		{
			float vol = CLAMP(rel_speed * 0.1f, 0.0f, 1.0f);
			int snd_type = (RANDOM_NUMBER() % 3) + 9;
			play_any_sound(snd_type, &hit_pt, rb1->velocity, vol);
			FUN_005085d0(rb1, rb2, rel_speed);
			state2->collision_sound_timer = 0.2f;
		}

		obs->data_a8_2 = 1;
		notify_entity(MESSAGE_TYPE_GAMEPLAY_364, get_gameplay_entity(), rb2->en, rb1->en, (double)rel_speed);
	}
}

// FUNCTION: 0x508280
static void FUN_00508280(RIGID_BODY *rb, VECTOR hit_pt, VECTOR normal, int boundary_type)
{
	CAR_ENTITY *car_ent;
	CAR_STATE *state;
	float speed_n;

	if (rb->en->type != ENTITY_TYPE_CAR)
		return;
	car_ent = (CAR_ENTITY *)rb->en->data;
	if (car_ent->control_type != 5)
		return;

	state = CAR_STATE_PTR(rb->id);
	if (car_ent->data_c0 == NULL)
		return;

	speed_n = fabsf(vector_xyz_dot_product_function(&normal, rb->velocity));
	if (state && state->collision_sound_timer == 0.0f)
	{
		int snd_type;
		float vol;

		if (speed_n < 1.0f)
		{
			vol = CLAMP(speed_n, 0.0f, 1.0f);
			snd_type = (RANDOM_NUMBER() % 2) + 14;
		}
		else if (speed_n < 3.0f)
		{
			vol = CLAMP(speed_n * (1.0f / 3.0f), 0.8f, 1.0f);
			snd_type = (RANDOM_NUMBER() % 2) + 16;
		}
		else
		{
			vol = CLAMP(speed_n * 0.2f, 1.0f, 1.0f);
			snd_type = (RANDOM_NUMBER() % 2) + 12;
		}

		play_any_sound(snd_type, &hit_pt, rb->velocity, vol);
		state->collision_sound_timer = 0.5f;

		if (get_replay_mode() != 3)
		{
			(void)gameplay_get_car_player_id(rb->en);
			if (fabsf(car_ent->speed) > 2.0f)
			{
				int player_id = gameplay_get_car_player_id(rb->en);
				int vibe_type = (speed_n < 1.0f) ? 1 : ((speed_n < 3.0f) ? 2 : 3);
				start_vibration(player_id, vibe_type, 0);
			}
		}
	}

	if (boundary_type == TRACK_BOUNDARY_METAL || boundary_type == TRACK_BOUNDARY_STONE)
	{
		add_sparks(&hit_pt, &rb->attitude->yv, rb->velocity, &rb->collision_points[0].terrain_elevation_point, 0.1f);
	}
}

// FUNCTION: 0x508550
void FUN_00508550(RIGID_BODY *rb)
{
	LINKED_LIST_ELEMENT *track_elem;
	DATABASE_TRACK *track;
	int group_type;

	if (rb->en->type != ENTITY_TYPE_CAR)
		return;

	track_elem = func_49c790();
	if (!track_elem)
		return;
	track = (DATABASE_TRACK *)(track_elem + 1);
	group_type = track->track_group_type;

	if (group_type == 1 || group_type == 6)
	{
		CAR_STATE *state = CAR_STATE_PTR(rb->id);
		int player_id = gameplay_get_car_player_id(rb->en);
		if (state && state->collision_sound_timer == 0.0f && player_id >= 0 && player_id < data_582ab0)
		{
			start_vibration(player_id, 10, 0);
			state->collision_sound_timer = 0.5f;
		}
	}
}

// FUNCTION: 0x5085d0
static void FUN_005085d0(RIGID_BODY *rb_other, RIGID_BODY *rb_car, float rel_speed)
{
	CAR_ENTITY *car_ent;
	int player_id;

	(void)rb_other;
	if (get_replay_mode() == 3)
		return;
	if (rb_car->en->type != ENTITY_TYPE_CAR)
		return;
	car_ent = (CAR_ENTITY *)rb_car->en->data;
	if (car_ent->control_type != 5)
		return;

	player_id = gameplay_get_car_player_id(rb_car->en);
	if (fabsf(car_ent->speed) <= 2.0f)
		return;

	if (rel_speed < 3.0f)
		start_vibration(player_id, 1, 0);
	else if (rel_speed < 10.0f)
		start_vibration(player_id, 2, 0);
	else
		start_vibration(player_id, 3, 0);
}
