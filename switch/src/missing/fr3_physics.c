/* \fr3\source\physics\physics.c (decompiled from 515_physics.asm, Dec20 0x4f9e30..0x501a94).
 * Clean, functionally equivalent, LP64-safe C11 for Nintendo Switch (AArch64).
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <float.h>
#include <math.h>
#include <debug.h>
#include <entity.h>
#include <ent_data.h>
#include <gameflow.h>
#include <gamepool.h>
#include <linklist.h>
#include <matrix.h>
#include <obj3d.h>
#include <safemem.h>
#include <safestr.h>
#include <vector.h>

#define PHYSICS_POOL 0x3e
#define PHYSICS_LOG_FILE "logfile\\physics.log"
#define PHYSICS_SRC_FILE "\\fr3\\source\\physics\\physics.c"
#define NUM_DEPTHS 5
#define NUM_WHEELS 4
#define NUM_ACTIVE_LISTS 10
#define MAX_PHYSICS_OBJECTS 64
#define NUM_INITIAL_SLOTS 26
#define DATABASE_NAME_LENGTH 20
#define NUMBER_OF_GEARS 10
#define NUMBER_OF_LATERAL_COLUMNS 21
#define NUMBER_OF_LONGITUDINAL_COLUMNS 11
#define TWO_PI 6.28318548f
#define RAD_TO_DEG 57.2957802f

#define CLAMP(x, lo, hi) ((x) < (lo) ? (lo) : ((x) > (hi) ? (hi) : (x)))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define CAR_STATE_PTR(id) ((id) > -1 ? &car_states[(id)] : NULL)

/* =========================================================================
 * Canonical LP64 engine & physics structs (matching lp64_unify.py / model.c / phy_dbg.c)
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
_Static_assert(__builtin_offsetof(COLLISION_POINT, force_type) == 0x113, "LP64 offset mismatch: COLLISION_POINT.force_type");
_Static_assert(__builtin_offsetof(COLLISION_POINT, sliding) == 0x114, "LP64 offset mismatch: COLLISION_POINT.sliding");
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
_Static_assert(__builtin_offsetof(RIGID_BODY, name) == 0x8, "LP64 offset mismatch: RIGID_BODY.name");
_Static_assert(__builtin_offsetof(RIGID_BODY, en) == 0x10, "LP64 offset mismatch: RIGID_BODY.en");
_Static_assert(__builtin_offsetof(RIGID_BODY, mass) == 0x18, "LP64 offset mismatch: RIGID_BODY.mass");
_Static_assert(__builtin_offsetof(RIGID_BODY, body_data) == 0x40, "LP64 offset mismatch: RIGID_BODY.body_data");
_Static_assert(__builtin_offsetof(RIGID_BODY, velocity) == 0x48, "LP64 offset mismatch: RIGID_BODY.velocity");
_Static_assert(__builtin_offsetof(RIGID_BODY, position) == 0x50, "LP64 offset mismatch: RIGID_BODY.position");
_Static_assert(__builtin_offsetof(RIGID_BODY, attitude) == 0x58, "LP64 offset mismatch: RIGID_BODY.attitude");
_Static_assert(__builtin_offsetof(RIGID_BODY, centre_of_gravity) == 0x60, "LP64 offset mismatch: RIGID_BODY.centre_of_gravity");
_Static_assert(__builtin_offsetof(RIGID_BODY, delta_velocity_cm) == 0x70, "LP64 offset mismatch: RIGID_BODY.delta_velocity_cm");
_Static_assert(__builtin_offsetof(RIGID_BODY, physics_angular_damping) == 0x80, "LP64 offset mismatch: RIGID_BODY.physics_angular_damping");
_Static_assert(__builtin_offsetof(RIGID_BODY, world_centre_of_gravity) == 0x90, "LP64 offset mismatch: RIGID_BODY.world_centre_of_gravity");
_Static_assert(__builtin_offsetof(RIGID_BODY, body_data_scaling_vector) == 0xa0, "LP64 offset mismatch: RIGID_BODY.body_data_scaling_vector");
_Static_assert(__builtin_offsetof(RIGID_BODY, world_angular_velocity_zero_depth) == 0xb0, "LP64 offset mismatch: RIGID_BODY.world_angular_velocity_zero_depth");
_Static_assert(__builtin_offsetof(RIGID_BODY, collision_points) == 0xc0, "LP64 offset mismatch: RIGID_BODY.collision_points");
_Static_assert(__builtin_offsetof(RIGID_BODY, physics_linear_damping) == 0xe0, "LP64 offset mismatch: RIGID_BODY.physics_linear_damping");
_Static_assert(sizeof(RIGID_BODY) == 0xe8, "LP64 sizeof mismatch: RIGID_BODY");

typedef struct
{
	RIGID_BODY *physics;
	char _pad_08[0x70];
	float nitro;
	char _pad_7c[0x84];
	unsigned char ignition;
	unsigned char slide : 1;
	unsigned char slide_fast : 1;
	unsigned char anti_wheelspin : 1;
	unsigned char anti_wheelskid : 1;
	char _pad_102[0x66];
} CAR_MODEL;
_Static_assert(__builtin_offsetof(CAR_MODEL, nitro) == 0x78, "LP64 offset mismatch: CAR_MODEL.nitro");
_Static_assert(__builtin_offsetof(CAR_MODEL, ignition) == 0x100, "LP64 offset mismatch: CAR_MODEL.ignition");
_Static_assert(sizeof(CAR_MODEL) == 0x168, "LP64 sizeof mismatch: CAR_MODEL");

typedef struct
{
	VECTOR slip_stream_wind;
	char _pad_10[0x1e0];
	RIGID_BODY *rb;					/* o32 0x1f0 -> o64 0x1f0 (model.c: player_index) */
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
	char _lp64_pad_294[4];			/* align 0x298 */
	DATABASE_CAR *car_db;			/* o32 0x290 -> o64 0x298 (model.c: body) */
	DATABASE_SETUP *setup;			/* o32 0x294 -> o64 0x2a0 */
	void *control;					/* o32 0x298 -> o64 0x2a8 (controls.c & model.c control) */
	void *brake;					/* o32 0x29c -> o64 0x2b0 */
	DATABASE_BODY *body;			/* o32 0x2a0 -> o64 0x2b8 (physics & model_aerodynamics_system body) */
	void *engine;					/* o32 0x2a4 -> o64 0x2c0 */
	void *gearbox;					/* o32 0x2a8 -> o64 0x2c8 */
	int unknown_2ac;				/* o32 0x2ac -> o64 0x2d0 (full ptr in g_physics_car_aux) */
	char _lp64_pad_2d4[4];
	DATABASE_TYRE *tyres[3];		/* o32 0x2b0..0x2b8 -> o64 0x2d8..0x2e8 */
	int unknown_2bc;				/* o32 0x2bc -> o64 0x2f0 (full tyres[3] in g_physics_car_aux) */
	int unknown_2c0;				/* o32 0x2c0 -> o64 0x2f4 (handle id+1 for func_500dd0) */
	int unknown_2c4;				/* o32 0x2c4 -> o64 0x2f8 (full ptr in g_physics_car_aux) */
	int collision_count;			/* o32 0x2c8 -> o64 0x2fc */
	int step_clear_fields[9];		/* o32 0x2cc..0x2ec -> o64 0x300..0x320 (includes backfire @ 0x314, gear_changed @ 0x318) */
	char _pad_324[0x14];
	float unknown_304;				/* o32 0x304 -> o64 0x338 */
	float unknown_308;				/* o32 0x308 -> o64 0x33c */
	unsigned char gameplay_modification_flags[7];     /* o32 0x30c -> o64 0x340 */
	unsigned char gameplay_modification_overrides[7]; /* o32 0x313 -> o64 0x347 */
	unsigned char slot_in_use;		/* o32 0x31a -> o64 0x34e */
	char _lp64_tail_pad[1];
} CAR_STATE;
_Static_assert(__builtin_offsetof(CAR_STATE, rb) == 0x1f0, "LP64 offset mismatch: CAR_STATE.rb");
_Static_assert(__builtin_offsetof(CAR_STATE, controller) == 0x204, "LP64 offset mismatch: CAR_STATE.controller");
_Static_assert(__builtin_offsetof(CAR_STATE, current_vertex) == 0x20c, "LP64 offset mismatch: CAR_STATE.current_vertex");
_Static_assert(__builtin_offsetof(CAR_STATE, total_interpolant) == 0x228, "LP64 offset mismatch: CAR_STATE.total_interpolant");
_Static_assert(__builtin_offsetof(CAR_STATE, speed) == 0x238, "LP64 offset mismatch: CAR_STATE.speed");
_Static_assert(__builtin_offsetof(CAR_STATE, wheel_height) == 0x244, "LP64 offset mismatch: CAR_STATE.wheel_height");
_Static_assert(__builtin_offsetof(CAR_STATE, car_db) == 0x298, "LP64 offset mismatch: CAR_STATE.car_db");
_Static_assert(__builtin_offsetof(CAR_STATE, setup) == 0x2a0, "LP64 offset mismatch: CAR_STATE.setup");
_Static_assert(__builtin_offsetof(CAR_STATE, control) == 0x2a8, "LP64 offset mismatch: CAR_STATE.control");
_Static_assert(__builtin_offsetof(CAR_STATE, body) == 0x2b8, "LP64 offset mismatch: CAR_STATE.body");
_Static_assert(__builtin_offsetof(CAR_STATE, gearbox) == 0x2c8, "LP64 offset mismatch: CAR_STATE.gearbox");
_Static_assert(__builtin_offsetof(CAR_STATE, tyres) == 0x2d8, "LP64 offset mismatch: CAR_STATE.tyres");
_Static_assert(__builtin_offsetof(CAR_STATE, unknown_2c0) == 0x2f4, "LP64 offset mismatch: CAR_STATE.unknown_2c0");
_Static_assert(__builtin_offsetof(CAR_STATE, gameplay_modification_flags) == 0x340, "LP64 offset mismatch: CAR_STATE.gameplay_modification_flags");
_Static_assert(__builtin_offsetof(CAR_STATE, slot_in_use) == 0x34e, "LP64 offset mismatch: CAR_STATE.slot_in_use");
_Static_assert(sizeof(CAR_STATE) == 0x350, "LP64 sizeof mismatch: CAR_STATE");

/* LP64 side-table holding full 64-bit pointers for CAR_STATE slots that are 4 bytes in model.c */
typedef struct
{
	DATABASE_MATERIAL *material;
	DATABASE_TYRE *tyres[NUM_WHEELS];
	PHYSICS_POINT_MASS *point_mass_list;
	COLLISION_SPHERE *collision_sphere_list;
	DATABASE_BODY *body;
} PHYSICS_CAR_AUX;

typedef struct
{
	void *parent;
	char *sub_objects;
	unsigned int flags;
	int data_c;
	float x;
	float y;
	float z;
	float data_1c;
	float heading;
	float pitch;
	float roll;
	float data_2c;
} OBJECT_3D_SUB_INSTANCE;
_Static_assert(__builtin_offsetof(OBJECT_3D_SUB_INSTANCE, x) == 0x18, "LP64 offset mismatch: OBJECT_3D_SUB_INSTANCE.x");
_Static_assert(sizeof(OBJECT_3D_SUB_INSTANCE) == 0x38, "LP64 sizeof mismatch: OBJECT_3D_SUB_INSTANCE");

typedef struct
{
	void *search_object;
	OBJECT_3D_SUB_INSTANCE *result_sub_object;
	int search_depth;
	object_3d_id_number sub_object_id;
	void *object_scene;
	float relative_heading_initial;
	float relative_pitch_initial;
	float relative_roll_initial;
} OBJECT_3D_SUB_OBJECT_SEARCH_DATA;

/* =========================================================================
 * External engine symbols & cross-file physics/collision symbols
 * ========================================================================= */

extern CAR_STATE car_states[];
extern float track_wetness_scale;
extern GET_LIST_ENTITY_FUNCTION fn_get_entity_parent[NUM_ENTITY_TYPES][NUM_LIST_TYPES];

extern void multiply_3d_matrix_matrix(VIEWPOINT *result, VIEWPOINT *a, VIEWPOINT *b);
extern void multiply_3d_matrix_transpose_matrix(VIEWPOINT *result, VIEWPOINT *a, VIEWPOINT *b);
extern void orthonormalize_3d_matrix(VIEWPOINT *attitude);
extern void get_3d_transformation_matrix_from_face_normal_and_heading_function(VIEWPOINT *result, VECTOR *normal, float heading);
extern void vector_xyz_safe_normalise_function(VECTOR *result, VECTOR *v);
extern void vector_xyz_normalise_given_magnitude_function(VECTOR *result, VECTOR *v, float length);
extern void vector_xyzw_interpolate_function(VECTOR *result, VECTOR *a, VECTOR *b, float interpolant);
extern LINKED_LIST_ELEMENT *get_linked_list_element_from_data(LINKED_LIST *linked_list, void *data_ptr);

extern float *get_object_3d_collision_bounds(object_3d_id_number id);
extern object_3d_id_number get_object_3d_sub_object_id_from_name(object_3d_id_number database_id, char *name);
extern int validate_object_3d_id_number(object_3d_id_number id);
extern int find_object_3d_sub_object(OBJECT_3D_SUB_OBJECT_SEARCH_DATA *search);
extern void *func_4f7a20(int pool, object_3d_id_number id);
extern void func_4f7a30(int pool, void *instance);

extern void *create_3d_ground_elevation_cache(MEMORY_POOL pool);
extern void destroy_3d_ground_elevation_cache(MEMORY_POOL pool, void *cache);
extern unsigned int get_3d_ground_last_elevation_system_texture(void *terrain_cache);
extern void get_3d_ground_elevation(VECTOR position, int unused, float *height, VECTOR *normal, void *terrain_cache);

extern void memory_stub_2(int controller);
extern int add_joystick_force(int i, float force);
extern int get_attract_mode_running(void);
extern void set_game_delta_time(float delta_time);
extern void update_car_model(int iteration);
extern void initialise_physics_constraints(void);

extern DATABASE_BODY *get_database_body_data(char *name);
extern PHYSICS_POINT_MASS *get_database_body_point_mass_list(DATABASE_BODY *body_data);
extern COLLISION_SPHERE *get_database_body_collision_sphere_list(DATABASE_BODY *body_data);
extern DATABASE_MATERIAL *get_database_material_data(char *name);
extern float *get_tyre_vertical_load(DATABASE_TYRE *tyre);
extern LONGITUDINAL_ROW *get_tyre_longitudinal_combined_values(DATABASE_TYRE *tyre);
extern LATERAL_ROW *get_tyre_lateral_combined_values(DATABASE_TYRE *tyre);
extern float calculate_tyre_patch_grip(DATABASE_TYRE *tyre, float x);
extern SURFACE_STRUCT *get_database_track_surface_info_data(int index);
extern SURFACE_STRUCT *get_current_track_surface_info_data(void);

/* Cross-file collision routines implemented in fr3_phy_coll.c */
extern void FUN_00501aa0(void);
extern void FUN_00501b60(RIGID_BODY *rb, float dt);
extern void FUN_00501dc0(RIGID_BODY *rb, float dt);
extern void FUN_005020a0(RIGID_BODY *rb, float dt);
extern void FUN_00503aa0(RIGID_BODY *rb, LINKED_LIST *other_list, LINKED_LIST_ELEMENT *after_elem, float dt);
extern void FUN_00505260(RIGID_BODY *rb, float dt);
extern void FUN_00508550(RIGID_BODY *rb);

/* =========================================================================
 * Strong exported globals & internal physics state
 * ========================================================================= */

int data_594888 = 50;			/* physics tick rate (Hz) */
float data_5948a4 = 0.0f;		/* rb_delta_time */
float data_5948ac = 0.0f;		/* 1.0f / rb_delta_time */
float data_5948c0 = 1.0f;		/* air density */

/* Shared between fr3_physics.c and fr3_phy_coll.c */
PHYSICS_CAR_AUX g_physics_car_aux[MAX_PHYSICS_OBJECTS];
float g_phy_coll_stats[4] = { 0.0f, 0.0f, 0.0f, 0.0f }; /* Oct06 0x594904..0x594910 */

static LINKED_LIST *s_dead_rigid_bodies = NULL;
static LINKED_LIST *s_active_rigid_body_lists[NUM_ACTIVE_LISTS];
static int s_unused_594898 = 0;
static int s_created_body_count = 0;
static int s_live_body_count = 0;
static int s_physics_frame_count = 0;
static int s_physics_paused = 0;
static int s_physics_system_state = 0;

static float s_sea_flow_speed = 3.0f;			/* 0x5948b0 */
static float s_stream_flow_speed = 18.0f;		/* 0x5948b4 */
static float s_stream_flow_coeff = 0.02f;		/* 0x5948b8 */
static float s_fast_stream_speed = 50.0f;		/* 0x5948bc */
static float s_fast_stream_coeff = 0.1f;		/* 0x5948c0 */
static float s_inv_gravity = 0.0f;				/* 0x5948c4 */
static float s_time_scale_divisor = 1.0f;		/* 0x5948cc */
static float s_inertia_scale = 1.0f;			/* 0x5948d4 */
static float s_tyre_cog_y_factor = 0.9f;		/* 0x5948d8 */
static float s_tyre_lever_speed_ref = 70.0f;	/* 0x5948dc */
static float s_gravity = 0.0f;					/* 0x5948e0 */
static float s_ang_damp_speed_ref = 60.0f;		/* 0x5948e8 */
static float s_slide_yaw_damp_max = 100.0f;		/* 0x5948f0 */
static float s_cube_linear_damping = 1.0f;		/* 0x5948f4 */
static float s_wetness_factor = 0.0f;			/* 0x5948f8 */
static float s_bottom_out_threshold = 0.035f;	/* 0x5948fc */

static VECTOR s_default_cube_ang_damping = { 1.0f, 1.0f, 1.0f, 0.0f };
static VECTOR s_high_speed_ang_damping = { 1.75f, 3.1f, 2.75f, 0.0f };
static VECTOR s_low_speed_ang_damping = { 0.85f, 1.5f, 1.25f, 0.0f };

static char *s_hub_names[NUM_WHEELS] = {
	"HUB_FRONT_LEFT",
	"HUB_FRONT_RIGHT",
	"HUB_BACK_LEFT",
	"HUB_BACK_RIGHT"
};

/* =========================================================================
 * Forward declarations
 * ========================================================================= */

static void FUN_004f9e30(float *dst, float k1, float k2, float k3, float k4, float dt_div_6);
static void FUN_004f9e50(VECTOR *dst, VECTOR *k1, VECTOR *k2, VECTOR *k3, VECTOR *k4, float dt_div_6);
static void FUN_004fccc0(void *data);
static void FUN_004fce00(void);
static void FUN_004fdcf0(int id, int clear_all);
static void FUN_004fde60(RIGID_BODY *rb);
static void FUN_004fe480(RIGID_BODY *rb);
static void FUN_004fe790(RIGID_BODY *rb, int dst_depth, int vel_depth);
static void FUN_004fea10(RIGID_BODY *rb, int base_depth, int deriv_depth, int out_depth, float dt);
static void FUN_004fed50(RIGID_BODY *rb, float dt);
static void FUN_004ff000(RIGID_BODY *rb, int base_depth, int deriv_depth, int out_depth, float dt);
static void FUN_004ff300(RIGID_BODY *rb, float dt);
static void FUN_004ffa40(RIGID_BODY *rb, float dt);
static void FUN_004ffb80(RIGID_BODY *rb, int depth, int tensor_depth, VIEWPOINT *attitude);
static void FUN_00500c00(RIGID_BODY *rb, int depth, float dt);
static float FUN_00501140(RIGID_BODY *rb, COLLISION_POINT *cp, float vertical_mass);
static float FUN_00501330(float slip_ratio, float slip_angle_rad, DATABASE_TYRE *tyre);
static float FUN_005014c0(float slip_ratio, float slip_angle_rad, DATABASE_TYRE *tyre);
static float FUN_00501650(RIGID_BODY *rb);
static int FUN_00501790(RIGID_BODY *rb);
static void FUN_005017f0(RIGID_BODY *rb, LINKED_LIST_ELEMENT *elem);
static void FUN_00501850(int state);
static void FUN_00501970(float gravity);
static void FUN_00501990(int id, int value);

void FUN_004fb640(RIGID_BODY *rb, ENTITY *en, object_3d_id_number obj_id, int inertial_mass_type, DATABASE_MATERIAL *mat);
void func_4fd2e0(int iteration);
void func_4fd850(int iteration, int number_of_iterations);
void func_4fe5c0(VECTOR *point, VECTOR *direction, float force, int flags, RIGID_BODY *rb);
void FUN_004ffc40(RIGID_BODY *rb, COLLISION_POINT *cp);
void func_500dd0(RIGID_BODY *rb, intptr_t point_mass_arg, ENTITY *en);
int func_501860(void);
void func_501870(RIGID_BODY *rb, int active);
void func_501920(RIGID_BODY *rb, int enabled);
void func_501930(float delta_time);
LINKED_LIST *func_5019c0(int bucket);
void func_5019d0(int paused);
int func_5019e0(void);
int func_5019f0(void);
void func_501a00(int frame);
float func_501a10(float *array, float index, int last);

/* =========================================================================
 * Helper: initialize terrain defaults on a collision point
 * ========================================================================= */

static void init_collision_point_terrain(RIGID_BODY *rb, COLLISION_POINT *cp)
{
	BODY_DATA *bd = (BODY_DATA *)rb->body_data;

	if (cp->terrain_cache == NULL)
	{
		cp->terrain_cache = create_3d_ground_elevation_cache(get_game_memory_pool(PHYSICS_POOL));
		cp->terrain_normal.x = 0.0f;
		cp->terrain_normal.y = 1.0f;
		cp->terrain_normal.z = 0.0f;
		cp->terrain_normal.w = 0.0f;

		cp->terrain_direction = bd->attitude[0].zv;
		cp->terrain_elevation_point = bd->position_cm[0];

		cp->terrain_look_ahead_point.x = bd->position_cm[0].x + bd->attitude[0].zv.x;
		cp->terrain_look_ahead_point.y = bd->position_cm[0].y + bd->attitude[0].zv.y;
		cp->terrain_look_ahead_point.z = bd->position_cm[0].z + bd->attitude[0].zv.z;
		cp->terrain_look_ahead_point.w = bd->position_cm[0].w + bd->attitude[0].zv.w;

		cp->terrain_look_behind_point = bd->position_cm[0];

		cp->terrain_look_ahead_normal.x = 0.0f;
		cp->terrain_look_ahead_normal.y = 1.0f;
		cp->terrain_look_ahead_normal.z = 0.0f;
		cp->terrain_look_ahead_normal.w = 0.0f;

		cp->terrain_look_behind_normal.x = 0.0f;
		cp->terrain_look_behind_normal.y = 1.0f;
		cp->terrain_look_behind_normal.z = 0.0f;
		cp->terrain_look_behind_normal.w = 0.0f;

		cp->terrain_amplitude = 0.0f;
		cp->on_surface_timer = 0.0f;
		cp->terrain_gap = 1.0f;
		cp->terrain_t_value = 0.0f;
	}
}

/* =========================================================================
 * RK4 accumulation helpers (0x4f9e30, 0x4f9e50)
 * ========================================================================= */

// FUNCTION: 0x4f9e30
static void FUN_004f9e30(float *dst, float k1, float k2, float k3, float k4, float dt_div_6)
{
	*dst += (k1 + (k2 + k3) * 2.0f + k4) * dt_div_6;
}

// FUNCTION: 0x4f9e50
static void FUN_004f9e50(VECTOR *dst, VECTOR *k1, VECTOR *k2, VECTOR *k3, VECTOR *k4, float dt_div_6)
{
	dst->x += (k1->x + (k2->x + k3->x) * 2.0f + k4->x) * dt_div_6;
	dst->y += (k1->y + (k2->y + k3->y) * 2.0f + k4->y) * dt_div_6;
	dst->z += (k1->z + (k2->z + k3->z) * 2.0f + k4->z) * dt_div_6;
	dst->w = 0.0f;
}

/* =========================================================================
 * System init / shutdown / settle (0x4f9f00 .. 0x4fa250)
 * ========================================================================= */

// FUNCTION: 0x4f9f00
void func_4f9f00(void)
{
	char list_name[32];
	int i;

	FUN_00501850(4);
	s_dead_rigid_bodies = create_linked_list("Dead Rigid Bodies", (int)sizeof(RIGID_BODY), FUN_004fccc0, 1, 0, 0, 0);
	for (i = 0; i < NUM_ACTIVE_LISTS; i++)
	{
		safe_sprintf(list_name, sizeof(list_name), "Active Rigid Body list %d", i);
		s_active_rigid_body_lists[i] = create_linked_list(list_name, (int)sizeof(RIGID_BODY), FUN_004fccc0, 1, 0, 0, 0);
	}
	for (i = 0; i < NUM_INITIAL_SLOTS; i++)
	{
		FUN_00501990(i, 0);
	}
	s_unused_594898 = 0;
	s_created_body_count = 0;
	s_live_body_count = 0;
	func_501a00(0);
	FUN_00501970(12.753f); /* 0x414c0c4a */
	s_physics_frame_count = 0;
	data_5948c0 = 1.0f;
	func_501930(1.0f / (float)data_594888);
	FUN_00501aa0();
	initialise_physics_constraints();

	s_low_speed_ang_damping.x = 0.85f;
	s_low_speed_ang_damping.y = 1.5f;
	s_low_speed_ang_damping.z = 1.25f;
	s_low_speed_ang_damping.w = 0.0f;

	s_high_speed_ang_damping.x = 1.75f;
	s_high_speed_ang_damping.y = 3.1f;
	s_high_speed_ang_damping.z = 2.75f;
	s_high_speed_ang_damping.w = 0.0f;

	s_default_cube_ang_damping.x = 1.0f;
	s_default_cube_ang_damping.y = 1.0f;
	s_default_cube_ang_damping.z = 1.0f;
	s_default_cube_ang_damping.w = 0.0f;

	reset_log_file(PHYSICS_LOG_FILE);
	FUN_00501850(3);
}

// FUNCTION: 0x4fa070
void func_4fa070(void)
{
	int i;

	FUN_00501850(2);
	destroy_linked_list(s_dead_rigid_bodies);
	s_dead_rigid_bodies = NULL;
	for (i = 0; i < NUM_ACTIVE_LISTS; i++)
	{
		destroy_linked_list(s_active_rigid_body_lists[i]);
		s_active_rigid_body_lists[i] = NULL;
	}
	FUN_00501850(1);
}

// FUNCTION: 0x4fa0c0
void func_4fa0c0(void)
{
	func_5019d0(0);
}

// FUNCTION: 0x4fa0d0
void FUN_004fa0d0(void)
{
	int i;

	while (s_dead_rigid_bodies->first_element != NULL)
	{
		destroy_linked_list_element(s_dead_rigid_bodies->first_element);
	}
	for (i = 0; i < NUM_ACTIVE_LISTS; i++)
	{
		while (s_active_rigid_body_lists[i]->first_element != NULL)
		{
			destroy_linked_list_element(s_active_rigid_body_lists[i]->first_element);
		}
	}
}

// FUNCTION: 0x4fa120
void func_4fa120(void)
{
	float settle_steps;
	float saved_wheel_heights[NUM_WHEELS];
	int i, w;

	FUN_00501850(5);
	set_game_delta_time(1.0f / 30.0f); /* 0x3d088889 */
	func_501930(1.0f / (float)data_594888);

	settle_steps = 3.0f / data_5948a4;
	while (settle_steps > 0.0f)
	{
		func_4fd2e0(0);
		func_4fd850(0, 0);
		update_car_model(0);
		settle_steps -= 1.0f;
	}

	for (i = 0; i < 2; i++)
	{
		memory_stub_2(i);
		add_joystick_force(i, 0.0f);
	}

	for (i = 0; i < 6; i++)
	{
		for (w = 0; w < NUM_WHEELS; w++)
		{
			saved_wheel_heights[w] = car_states[i].wheel_height[w];
		}
		FUN_004fdcf0(i, 0);
		for (w = 0; w < NUM_WHEELS; w++)
		{
			car_states[i].wheel_height[w] = saved_wheel_heights[w];
		}
	}

	FUN_00501850(6);
}

// FUNCTION: 0x4fa250
RIGID_BODY *func_4fa250(char *name, ENTITY *en, int type, int index, object_3d_id_number obj_id, int inertial_mass_type, object_3d_id_number body_db_id)
{
	CAR_STATE *car = CAR_STATE_PTR(index);
	LINKED_LIST_ELEMENT *elem;
	RIGID_BODY *rb;
	DATABASE_MATERIAL *mat = NULL;
	int i, d;

	s_live_body_count++;
	elem = create_linked_list_element(s_dead_rigid_bodies, index, 0, 0);
	insert_linked_list_element_into_linked_list(elem, s_dead_rigid_bodies, NULL);
	rb = (RIGID_BODY *)(elem + 1);
	memset(rb, 0, sizeof(RIGID_BODY));

	if (name != NULL)
	{
		size_t len = strlen(name) + 1;
		rb->name = (char *)safe_malloc_aligned_memory(get_game_memory_pool(PHYSICS_POOL), (int)len, 0);
		safe_sprintf(rb->name, (int)len, "%s", name);
	}

	rb->id = (signed char)index;
	rb->inertial_mass_type = (unsigned char)inertial_mass_type;
	rb->en = en;
	rb->type = (unsigned char)type;
	rb->energy = 1000.0f;
	rb->data_3 = 1;

	if (OBJECT_3D_ID_VALID(obj_id))
	{
		float *bounds = get_object_3d_collision_bounds(obj_id);
		rb->x_min = bounds[0];
		rb->y_min = bounds[2];
		rb->z_min = bounds[4];
		rb->x_max = bounds[1];
		rb->y_max = bounds[3];
		rb->z_max = bounds[5];
		if (car != NULL)
			car->object_id = obj_id;
	}

	switch (type)
	{
		case 1: /* CONE */
		case 2: /* CUBE */
		case 3: /* CYLINDER */
		case 4: /* SPHERE */
		{
			SIMPLE_BODY_DATA *sbd;
			COLLISION_POINT *cps;

			mat = get_database_material_data("WOOD");
			rb->physics_linear_damping = 3.0f;
			rb->physics_angular_damping.x = 1.0f;
			rb->physics_angular_damping.y = 1.0f;
			rb->physics_angular_damping.z = 1.0f;
			rb->physics_angular_damping.w = 0.0f;

			sbd = (SIMPLE_BODY_DATA *)safe_malloc_aligned_memory(get_game_memory_pool(PHYSICS_POOL), (int)sizeof(SIMPLE_BODY_DATA), 0);
			memset(sbd, 0, sizeof(SIMPLE_BODY_DATA));
			rb->body_data = sbd;
			rb->position = &sbd->position_cm;
			rb->velocity = &sbd->velocity_cm;
			rb->attitude = &sbd->attitude;
			rb->number_of_collision_points = 8;

			cps = (COLLISION_POINT *)safe_malloc_aligned_memory(get_game_memory_pool(PHYSICS_POOL),
				rb->number_of_collision_points * (int)sizeof(COLLISION_POINT), 0);
			memset(cps, 0, rb->number_of_collision_points * sizeof(COLLISION_POINT));
			rb->collision_points = cps;

			for (d = 0; d < NUM_DEPTHS; d++)
			{
				cps[0].position[d].x = rb->x_min; cps[0].position[d].y = rb->y_min; cps[0].position[d].z = rb->z_max; cps[0].position[d].w = 0.0f;
				cps[1].position[d].x = rb->x_max; cps[1].position[d].y = rb->y_min; cps[1].position[d].z = rb->z_max; cps[1].position[d].w = 0.0f;
				cps[2].position[d].x = rb->x_min; cps[2].position[d].y = rb->y_min; cps[2].position[d].z = rb->z_min; cps[2].position[d].w = 0.0f;
				cps[3].position[d].x = rb->x_max; cps[3].position[d].y = rb->y_min; cps[3].position[d].z = rb->z_min; cps[3].position[d].w = 0.0f;
				cps[4].position[d].x = rb->x_min; cps[4].position[d].y = rb->y_max; cps[4].position[d].z = rb->z_max; cps[4].position[d].w = 0.0f;
				cps[5].position[d].x = rb->x_max; cps[5].position[d].y = rb->y_max; cps[5].position[d].z = rb->z_max; cps[5].position[d].w = 0.0f;
				cps[6].position[d].x = rb->x_min; cps[6].position[d].y = rb->y_max; cps[6].position[d].z = rb->z_min; cps[6].position[d].w = 0.0f;
				cps[7].position[d].x = rb->x_max; cps[7].position[d].y = rb->y_max; cps[7].position[d].z = rb->z_min; cps[7].position[d].w = 0.0f;

				for (i = 0; i < rb->number_of_collision_points; i++)
				{
					cps[i].coefficient_of_restitution = 0.05f;
					cps[i].friction_coe = 0.6f;
					cps[i].do_terrain_check = 1;
					cps[i].id = (unsigned char)i;
					cps[i].collision_type = 1;
					if (cps[i].terrain_cache == NULL)
						cps[i].terrain_cache = create_3d_ground_elevation_cache(get_game_memory_pool(PHYSICS_POOL));
				}
			}
			break;
		}
		case 5: /* CAR */
		{
			BODY_DATA *bd;
			COLLISION_POINT *cps;

			mat = get_database_material_data("METAL");
			rb->physics_linear_damping = 0.02f;
			rb->physics_angular_damping = s_low_speed_ang_damping;

			bd = (BODY_DATA *)safe_malloc_aligned_memory(get_game_memory_pool(PHYSICS_POOL), (int)sizeof(BODY_DATA), 0);
			memset(bd, 0, sizeof(BODY_DATA));
			rb->body_data = bd;
			rb->position = &bd->position_cm[0];
			rb->velocity = &bd->velocity_cm[0];
			rb->attitude = &bd->attitude[0];
			rb->number_of_collision_points = 14;

			cps = (COLLISION_POINT *)safe_malloc_aligned_memory(get_game_memory_pool(PHYSICS_POOL),
				rb->number_of_collision_points * (int)sizeof(COLLISION_POINT), 0);
			memset(cps, 0, rb->number_of_collision_points * sizeof(COLLISION_POINT));
			rb->collision_points = cps;

			for (d = 0; d < NUM_DEPTHS; d++)
			{
				float y_bot = (rb->y_min <= 0.34f) ? 0.34f : rb->y_min;

				cps[4].position[d].x = rb->x_min;  cps[4].position[d].y = y_bot;     cps[4].position[d].z = rb->z_max; cps[4].position[d].w = 0.0f;
				cps[5].position[d].x = rb->x_max;  cps[5].position[d].y = y_bot;     cps[5].position[d].z = rb->z_max; cps[5].position[d].w = 0.0f;
				cps[6].position[d].x = rb->x_min;  cps[6].position[d].y = y_bot;     cps[6].position[d].z = 0.0f;      cps[6].position[d].w = 0.0f;
				cps[7].position[d].x = rb->x_max;  cps[7].position[d].y = y_bot;     cps[7].position[d].z = 0.0f;      cps[7].position[d].w = 0.0f;
				cps[8].position[d].x = rb->x_min;  cps[8].position[d].y = y_bot;     cps[8].position[d].z = rb->z_min; cps[8].position[d].w = 0.0f;
				cps[9].position[d].x = rb->x_max;  cps[9].position[d].y = y_bot;     cps[9].position[d].z = rb->z_min; cps[9].position[d].w = 0.0f;
				cps[10].position[d].x = rb->x_min; cps[10].position[d].y = rb->y_max; cps[10].position[d].z = rb->z_max; cps[10].position[d].w = 0.0f;
				cps[11].position[d].x = rb->x_max; cps[11].position[d].y = rb->y_max; cps[11].position[d].z = rb->z_max; cps[11].position[d].w = 0.0f;
				cps[12].position[d].x = rb->x_min; cps[12].position[d].y = rb->y_max; cps[12].position[d].z = rb->z_min; cps[12].position[d].w = 0.0f;
				cps[13].position[d].x = rb->x_max; cps[13].position[d].y = rb->y_max; cps[13].position[d].z = rb->z_min; cps[13].position[d].w = 0.0f;

				for (i = 4; i < 14; i++)
				{
					cps[i].coefficient_of_restitution = 0.0f;
					cps[i].friction_coe = (i >= 10) ? 0.005f : 0.0f;
					cps[i].do_terrain_check = 1;
					cps[i].id = (unsigned char)i;
					cps[i].collision_type = 1;
					init_collision_point_terrain(rb, &cps[i]);
				}

				for (i = 0; i < NUM_WHEELS; i++)
				{
					object_3d_id_number sub_id;
					void *temp_inst;
					OBJECT_3D_SUB_OBJECT_SEARCH_DATA search;

					cps[i].do_terrain_check = 1;
					cps[i].coefficient_of_restitution = 0.3f;
					cps[i].friction_coe = 0.0f;

					if (cps[i].wheel_data == NULL)
					{
						cps[i].wheel_data = (WHEEL_DATA *)safe_malloc_aligned_memory(get_game_memory_pool(PHYSICS_POOL), (int)sizeof(WHEEL_DATA), 0);
						memset(cps[i].wheel_data, 0, sizeof(WHEEL_DATA));
					}

					sub_id = get_object_3d_sub_object_id_from_name(body_db_id, s_hub_names[i]);
					if (!validate_object_3d_id_number(sub_id))
					{
						set_error_location(PHYSICS_SRC_FILE, 0x40a, 0);
						error_printf("Sub object %s can't be found by the physics system. Trying to build car %s", s_hub_names[i], rb->name);
					}

					temp_inst = func_4f7a20(PHYSICS_POOL, car != NULL ? car->object_id : obj_id);
					memset(&search, 0, sizeof(search));
					search.search_object = temp_inst;
					search.search_depth = 0;
					search.sub_object_id = sub_id;
					if (find_object_3d_sub_object(&search) == 1)
					{
						OBJECT_3D_SUB_INSTANCE *sub = search.result_sub_object;
						WHEEL_DATA *wd = cps[i].wheel_data;

						cps[i].id = (unsigned char)i;
						cps[i].collision_type = 2;
						wd->spring_extension[d] = 0.0f;
						wd->friction_vector.x = 0.0f;
						wd->friction_vector.y = 0.0f;
						wd->friction_vector.z = 1.0f;
						wd->friction_vector.w = 0.0f;
						init_collision_point_terrain(rb, &cps[i]);

						cps[i].position[d].x = sub->x;
						cps[i].position[d].y = sub->y;
						cps[i].position[d].z = sub->z;
						cps[i].position[d].w = sub->data_1c;

						wd->original_position.x = cps[i].position[d].x;
						wd->original_position.y = cps[i].position[d].y;
						wd->original_position.z = cps[i].position[d].z;
						wd->original_position.w = 0.0f;
					}
					func_4f7a30(PHYSICS_POOL, temp_inst);
				}
			}

			/* Mirror left hub positions to right hubs */
			cps[1].wheel_data->original_position = cps[0].wheel_data->original_position;
			cps[1].wheel_data->original_position.x = -cps[1].wheel_data->original_position.x;
			cps[1].wheel_data->original_position.w = 0.0f;

			cps[3].wheel_data->original_position = cps[2].wheel_data->original_position;
			cps[3].wheel_data->original_position.x = -cps[3].wheel_data->original_position.x;
			cps[3].wheel_data->original_position.w = 0.0f;

			for (d = 0; d < NUM_DEPTHS; d++)
			{
				cps[1].position[d] = cps[0].position[d];
				cps[1].position[d].x = -cps[1].position[d].x;
				cps[3].position[d] = cps[2].position[d];
				cps[3].position[d].x = -cps[3].position[d].x;
			}

			cps[0].force_type = 3;
			cps[1].force_type = 4;
			cps[2].force_type = 5;
			cps[3].force_type = 6;
			break;
		}
		default:
			log_printf(PHYSICS_LOG_FILE, "WARNING: Unknown physics type %d", type);
			break;
	}

	FUN_004fb640(rb, en, obj_id, inertial_mass_type, mat);
	if (car != NULL)
		car->bucket = FUN_00501790(rb);
	s_created_body_count++;
	func_501870(rb, 1);
	return rb;
}

/* =========================================================================
 * Reset / initialize rigid body state & collision points (0x4fb640)
 * ========================================================================= */

// FUNCTION: 0x4fb640
void FUN_004fb640(RIGID_BODY *rb, ENTITY *en, object_3d_id_number obj_id, int inertial_mass_type, DATABASE_MATERIAL *mat)
{
	SURFACE_STRUCT *default_surface = get_current_track_surface_info_data();
	CAR_STATE *car = CAR_STATE_PTR(rb->id);
	DATABASE_SETUP *setup = (car != NULL) ? car->setup : NULL;
	VIEWPOINT attitude;
	VECTOR pos;
	int i, d;

	(void)mat;

	if (car != NULL)
		car->rb = rb;
	rb->inertial_mass_type = (unsigned char)inertial_mass_type;
	rb->en = en;

	if (en != NULL)
	{
		/* Both CAR_ENTITY and OBSTACLE_ENTITY share viewpoint/velocity/interpolant/physics prefix */
		OBSTACLE_ENTITY *ent = (OBSTACLE_ENTITY *)en->data;
		ent->data_78 = rb;
		pos = ent->viewpoint.position;
		copy_matrix(&attitude, &ent->viewpoint);
	}
	else
	{
		pos.x = 0.0f;
		pos.y = 0.0f;
		pos.z = 0.0f;
		pos.w = 0.0f;
		set_4d_identity_matrix(&attitude);
	}

	if (rb->type == 5)
	{
		BODY_DATA *bd = (BODY_DATA *)rb->body_data;
		for (d = 0; d < NUM_DEPTHS; d++)
		{
			bd->position_cm[d] = pos;
			bd->attitude[d].xv = attitude.xv;
			bd->attitude[d].yv = attitude.yv;
			bd->attitude[d].zv = attitude.zv;
			bd->attitude[d].xv.w = 0.0f;
			bd->attitude[d].yv.w = 0.0f;
			bd->attitude[d].zv.w = 0.0f;
			set_zero_matrix(&bd->delta_attitude[d]);
		}
	}
	else
	{
		SIMPLE_BODY_DATA *sbd = (SIMPLE_BODY_DATA *)rb->body_data;
		sbd->position_cm = pos;
		sbd->attitude.xv = attitude.xv;
		sbd->attitude.yv = attitude.yv;
		sbd->attitude.zv = attitude.zv;
		sbd->attitude.xv.w = 0.0f;
		sbd->attitude.yv.w = 0.0f;
		sbd->attitude.zv.w = 0.0f;
		set_zero_matrix(&sbd->delta_attitude);
	}

	rb->body_data_scaling_vector.x = 1.0f;
	rb->body_data_scaling_vector.y = 1.0f;
	rb->body_data_scaling_vector.z = 1.0f;
	rb->body_data_scaling_vector.w = 1.0f;

	if (en != NULL && en->type == ENTITY_TYPE_OBSTACLE)
	{
		OBSTACLE_ENTITY *ob = (OBSTACLE_ENTITY *)en->data;
		rb->body_data_scaling_vector = ob->scale;
	}

	if (OBJECT_3D_ID_VALID(obj_id))
	{
		float *bounds = get_object_3d_collision_bounds(obj_id);
		rb->x_min = bounds[0];
		rb->y_min = bounds[2];
		rb->z_min = bounds[4];
		rb->x_max = bounds[1];
		rb->y_max = bounds[3];
		rb->z_max = bounds[5];
	}
	else
	{
		rb->x_min = -1.0f;
		rb->y_min = -1.0f;
		rb->z_min = -1.0f;
		rb->x_max = 1.0f;
		rb->y_max = 1.0f;
		rb->z_max = 1.0f;
	}

	if (rb->type >= 1 && rb->type <= 4)
	{
		DATABASE_BODY *db_body = NULL;
		if (en != NULL)
		{
			db_body = (DATABASE_BODY *)((OBSTACLE_ENTITY *)en->data)->body;
		}
		else
		{
			switch (rb->type)
			{
				case 1: db_body = get_database_body_data("CONE"); break;
				case 2: db_body = get_database_body_data("CUBE"); break;
				case 3: db_body = get_database_body_data("CYLINDER"); break;
				case 4: db_body = get_database_body_data("SPHERE"); break;
				default: break;
			}
		}

		if (rb->id >= 0 && rb->id < MAX_PHYSICS_OBJECTS)
		{
			if (g_physics_car_aux[rb->id].point_mass_list == NULL && db_body != NULL)
				g_physics_car_aux[rb->id].point_mass_list = get_database_body_point_mass_list(db_body);
			if (g_physics_car_aux[rb->id].collision_sphere_list == NULL && db_body != NULL)
				g_physics_car_aux[rb->id].collision_sphere_list = get_database_body_collision_sphere_list(db_body);
		}
	}

	if (rb->id >= 0 && rb->id < MAX_PHYSICS_OBJECTS)
	{
		func_500dd0(rb, (intptr_t)g_physics_car_aux[rb->id].point_mass_list, en);
	}
	else
	{
		func_500dd0(rb, 0, en);
	}

	switch (rb->type)
	{
		case 1:
		case 2:
		case 3:
		{
			COLLISION_POINT *cps = rb->collision_points;
			for (i = 0; i < rb->number_of_collision_points; i++)
			{
				if (rb->type == 1)
				{
					cps[i].coefficient_of_restitution = 0.2f;
					cps[i].friction_coe = 0.02f;
				}
				else
				{
					cps[i].coefficient_of_restitution = 0.01f;
					cps[i].friction_coe = 0.6f;
				}
				cps[i].collision_type = 1;
			}
			for (d = 0; d < NUM_DEPTHS; d++)
			{
				cps[0].position[d].x = rb->x_min; cps[0].position[d].y = rb->y_min; cps[0].position[d].z = rb->z_max; cps[0].position[d].w = 0.0f;
				cps[1].position[d].x = rb->x_max; cps[1].position[d].y = rb->y_min; cps[1].position[d].z = rb->z_max; cps[1].position[d].w = 0.0f;
				cps[2].position[d].x = rb->x_min; cps[2].position[d].y = rb->y_min; cps[2].position[d].z = rb->z_min; cps[2].position[d].w = 0.0f;
				cps[3].position[d].x = rb->x_max; cps[3].position[d].y = rb->y_min; cps[3].position[d].z = rb->z_min; cps[3].position[d].w = 0.0f;
				cps[4].position[d].x = rb->x_min; cps[4].position[d].y = rb->y_max; cps[4].position[d].z = rb->z_max; cps[4].position[d].w = 0.0f;
				cps[5].position[d].x = rb->x_max; cps[5].position[d].y = rb->y_max; cps[5].position[d].z = rb->z_max; cps[5].position[d].w = 0.0f;
				cps[6].position[d].x = rb->x_min; cps[6].position[d].y = rb->y_max; cps[6].position[d].z = rb->z_min; cps[6].position[d].w = 0.0f;
				cps[7].position[d].x = rb->x_max; cps[7].position[d].y = rb->y_max; cps[7].position[d].z = rb->z_min; cps[7].position[d].w = 0.0f;
			}
			rb->physics_linear_damping = s_cube_linear_damping;
			rb->physics_angular_damping = s_default_cube_ang_damping;
			break;
		}
		case 4: /* SPHERE */
		{
			COLLISION_POINT *cps = rb->collision_points;
			SIMPLE_BODY_DATA *sbd = (SIMPLE_BODY_DATA *)rb->body_data;

			for (i = 0; i < rb->number_of_collision_points; i++)
			{
				cps[i].coefficient_of_restitution = 0.5f;
				cps[i].friction_coe = 0.3f;
				cps[i].collision_type = 3;
			}
			for (d = 0; d < NUM_DEPTHS; d++)
			{
				cps[0].position[d].x = 0.0f;      cps[0].position[d].y = rb->y_min; cps[0].position[d].z = 0.0f;      cps[0].position[d].w = 0.0f;
				cps[1].position[d].x = 0.0f;      cps[1].position[d].y = rb->y_min; cps[1].position[d].z = 0.0f;      cps[1].position[d].w = 0.0f;
				cps[2].position[d].x = 0.0f;      cps[2].position[d].y = rb->y_min; cps[2].position[d].z = 0.0f;      cps[2].position[d].w = 0.0f;
				cps[3].position[d].x = 0.0f;      cps[3].position[d].y = 0.0f;      cps[3].position[d].z = rb->z_min; cps[3].position[d].w = 0.0f;
				cps[4].position[d].x = 0.0f;      cps[4].position[d].y = 0.0f;      cps[4].position[d].z = rb->z_max; cps[4].position[d].w = 0.0f;
				cps[5].position[d].x = rb->x_min; cps[5].position[d].y = 0.0f;      cps[5].position[d].z = 0.0f;      cps[5].position[d].w = 0.0f;
				cps[6].position[d].x = rb->x_max; cps[6].position[d].y = 0.0f;      cps[6].position[d].z = 0.0f;      cps[6].position[d].w = 0.0f;
				cps[7].position[d].x = 0.0f;      cps[7].position[d].y = rb->y_max; cps[7].position[d].z = 0.0f;      cps[7].position[d].w = 0.0f;
			}
			rb->physics_angular_damping.x = 0.15f;
			rb->physics_angular_damping.y = 0.15f;
			rb->physics_angular_damping.z = 0.15f;
			rb->physics_angular_damping.w = 0.0f;

			memset(&sbd->torque, 0, sizeof(VECTOR));
			memset(&sbd->linear_force, 0, sizeof(VECTOR));
			memset(&sbd->velocity_cm, 0, sizeof(VECTOR));
			memset(&sbd->acceleration_cm, 0, sizeof(VECTOR));
			memset(&sbd->angular_momentum, 0, sizeof(VECTOR));
			memset(&sbd->angular_velocity, 0, sizeof(VECTOR));
			break;
		}
		case 5: /* CAR */
		default:
		{
			BODY_DATA *bd = (BODY_DATA *)rb->body_data;
			rb->physics_angular_damping = s_low_speed_ang_damping;
			memset(bd->torque, 0, sizeof(bd->torque));
			memset(bd->linear_force, 0, sizeof(bd->linear_force));
			memset(bd->velocity_cm, 0, sizeof(bd->velocity_cm));
			memset(bd->acceleration_cm, 0, sizeof(bd->acceleration_cm));
			memset(bd->angular_momentum, 0, sizeof(bd->angular_momentum));
			memset(bd->angular_velocity, 0, sizeof(bd->angular_velocity));
			break;
		}
	}

	if (car != NULL)
	{
		for (i = 1; i < 7; i++)
			car->gameplay_modification_flags[i] = 1;
		car->unknown_308 = 1.0f;
		car->unknown_304 = 3.0f;
		if (en != NULL)
		{
			OBSTACLE_ENTITY *ent = (OBSTACLE_ENTITY *)en->data;
			car->interpolant = ent->interpolant;
			car->total_interpolant = ent->total_interpolant;
			car->current_vertex = ent->data_12;
		}
	}

	rb->collided_count = 0;
	rb->next_free_force = 0;
	rb->delta_velocity_cm.x = 0.0f;
	rb->delta_velocity_cm.y = 0.0f;
	rb->delta_velocity_cm.z = 0.0f;
	rb->delta_velocity_cm.w = 0.0f;

	for (i = 0; i < rb->number_of_collision_points; i++)
	{
		COLLISION_POINT *cp = &rb->collision_points[i];
		VECTOR query_pos;
		float terrain_y = 0.0f;
		unsigned int tex_id;

		multiply_3d_matrix_vector(&cp->world_position, &attitude, &cp->position[0]);
		if (cp->wheel_data != NULL)
		{
			multiply_3d_matrix_vector(&cp->wheel_data->world_original_position, &attitude, &cp->wheel_data->original_position);
		}

		query_pos.x = pos.x + cp->world_position.x;
		query_pos.y = pos.y + cp->world_position.y;
		query_pos.z = pos.z + cp->world_position.z;
		query_pos.w = pos.w + cp->world_position.w;
		get_3d_ground_elevation(query_pos, 0, &terrain_y, &cp->terrain_normal, cp->terrain_cache);
		query_pos.y = terrain_y;

		cp->terrain_elevation_point = query_pos;
		cp->terrain_normal.w = 0.0f;
		cp->terrain_look_behind_point = cp->terrain_elevation_point;

		cp->terrain_look_ahead_point.x = cp->terrain_elevation_point.x + attitude.zv.x;
		cp->terrain_look_ahead_point.y = cp->terrain_elevation_point.y;
		cp->terrain_look_ahead_point.z = cp->terrain_elevation_point.z + attitude.zv.z;
		cp->terrain_look_ahead_point.w = cp->terrain_elevation_point.w + attitude.zv.w;

		cp->terrain_look_ahead_normal = cp->terrain_normal;
		cp->terrain_look_behind_normal = cp->terrain_normal;
		cp->terrain_direction = attitude.zv;

		tex_id = get_3d_ground_last_elevation_system_texture(cp->terrain_cache);
		cp->texture_id = tex_id;
		if (OBJECT_3D_ID_VALID((int)tex_id))
		{
			cp->texture_index = (int)(tex_id >> 16);
		}
		cp->surface_type = (unsigned char)default_surface->type;
		cp->sliding = 0;
		cp->terrain_collision = 0;
		cp->terrain_amplitude = 0.0f;
		cp->on_surface_timer = 0.0f;
		cp->terrain_gap = 1.0f;
		cp->terrain_t_value = 0.0f;

		if (cp->wheel_data != NULL)
		{
			WHEEL_DATA *wd = cp->wheel_data;
			VECTOR world_fwd;
			float roll_angle;
			int axle = (i >= 2) ? 2 : 1;

			wd->friction_vector.x = 0.0f;
			wd->friction_vector.y = 0.0f;
			wd->friction_vector.z = 1.0f;
			wd->friction_vector.w = 0.0f;

			roll_angle = (float)atan2((double)(-attitude.xv.y), (double)attitude.yv.y);
			multiply_3d_matrix_vector(&world_fwd, &attitude, &wd->friction_vector);
			get_3d_matrix_from_unit_vector_and_roll(&wd->world_friction_attitude, &world_fwd, roll_angle);

			memset(&wd->raw_applied_force, 0, sizeof(VECTOR));
			memset(&wd->actual_applied_force, 0, sizeof(VECTOR));
			memset(&wd->dynamic_actual_applied_force, 0, sizeof(VECTOR));
			wd->x_fmax = 0.0f;
			wd->z_fmax = 0.0f;
			wd->model_camber_angle = 0.0f;
			wd->world_camber_angle = 0.0f;
			wd->delta_wheel_angle = 0.0f;
			wd->wheel_angle = 0.0f;
			wd->friction_max = 0.0f;
			wd->friction_value = 0.0f;
			wd->gameplay_friction_value_addition = 0.0f;
			wd->rpm = 0.0f;
			wd->wheel_heading = 0.0f;
			wd->raw_slip_angle = 0.0f;
			wd->slip_angle = 0.0f;
			wd->slip_ratio = 0.0f;
			wd->lateral_wheel_slip_angle = 0.0f;
			wd->longitudinal_wheel_slip_ratio = 0.0f;
			wd->delta_extension = 0.0f;

			for (d = 0; d < NUM_DEPTHS; d++)
			{
				float nat_len = (setup != NULL) ? (((float *)&setup->suspension_natural_length)[axle]) : 0.0f;
				cp->position[d].y = 0.0f;
				wd->spring_tension[d] = 0.0f;
				wd->spring_acceleration[d] = 0.0f;
				wd->spring_damping[d] = 0.0f;
				wd->spring_velocity[d] = 0.0f;
				wd->spring_extension[d] = wd->original_position.y - cp->position[d].y - nat_len;
			}
		}
	}
}

/* =========================================================================
 * Destroy callback & NaN/range safety clamp (0x4fccc0, 0x4fce00)
 * ========================================================================= */

// FUNCTION: 0x4fccc0
static void FUN_004fccc0(void *data)
{
	RIGID_BODY *rb = (RIGID_BODY *)data;
	int i;

	s_live_body_count--;
	FUN_00501990(rb->id, 0);
	FUN_004fdcf0(rb->id, 1);
	func_501870(rb, 0);

	if (rb->name != NULL)
	{
		safe_free(get_game_memory_pool(PHYSICS_POOL), rb->name);
	}
	if (rb->body_data != NULL)
	{
		safe_free(get_game_memory_pool(PHYSICS_POOL), rb->body_data);
		rb->body_data = NULL;
	}
	if (rb->collision_points != NULL)
	{
		for (i = 0; i < rb->number_of_collision_points; i++)
		{
			if (rb->collision_points[i].terrain_cache != NULL)
			{
				destroy_3d_ground_elevation_cache(get_game_memory_pool(PHYSICS_POOL), rb->collision_points[i].terrain_cache);
				rb->collision_points[i].terrain_cache = NULL;
			}
			if (rb->collision_points[i].wheel_data != NULL)
			{
				safe_free(get_game_memory_pool(PHYSICS_POOL), rb->collision_points[i].wheel_data);
				rb->collision_points[i].wheel_data = NULL;
			}
		}
		safe_free(get_game_memory_pool(PHYSICS_POOL), rb->collision_points);
	}
}

static int clamp_vec_check(VECTOR *v, double min_val, float max_val, float reset_val)
{
	int bad = 0;
	if ((double)v->x < min_val || v->x > max_val || isnan(v->x)) { v->x = reset_val; bad = 1; }
	if ((double)v->y < min_val || v->y > max_val || isnan(v->y)) { v->y = reset_val; bad = 1; }
	if ((double)v->z < min_val || v->z > max_val || isnan(v->z)) { v->z = reset_val; bad = 1; }
	return bad;
}

// FUNCTION: 0x4fce00
static void FUN_004fce00(void)
{
	int b;

	for (b = 0; b < NUM_ACTIVE_LISTS; b++)
	{
		LINKED_LIST_ELEMENT *elem = s_active_rigid_body_lists[b]->first_element;
		while (elem != NULL)
		{
			RIGID_BODY *rb = (RIGID_BODY *)(elem + 1);
			if (rb->active_flag != 0)
			{
				VECTOR *pos_ptr;
				VECTOR *vel_ptr;
				VECTOR *ang_ptr;
				VECTOR tmp;

				if (rb->type == 5)
				{
					BODY_DATA *bd = (BODY_DATA *)rb->body_data;
					pos_ptr = &bd->position_cm[0];
					vel_ptr = &bd->velocity_cm[0];
					ang_ptr = &bd->angular_velocity[0];
				}
				else
				{
					SIMPLE_BODY_DATA *sbd = (SIMPLE_BODY_DATA *)rb->body_data;
					pos_ptr = &sbd->position_cm;
					vel_ptr = &sbd->velocity_cm;
					ang_ptr = &sbd->angular_velocity;
				}

				tmp = *pos_ptr;
				if (clamp_vec_check(&tmp, -99999.0, 99999.0f, 99999.0f))
				{
					func_501870(rb, 0);
					pos_ptr->x = tmp.x;
					pos_ptr->y = tmp.y;
					pos_ptr->z = tmp.z;
					pos_ptr->w = 0.0f;
				}

				tmp = *vel_ptr;
				if (clamp_vec_check(&tmp, -9999.0, 9999.0f, 0.0f))
				{
					func_501870(rb, 0);
					vel_ptr->x = tmp.x;
					vel_ptr->y = tmp.y;
					vel_ptr->z = tmp.z;
					vel_ptr->w = 0.0f;
				}

				tmp = *ang_ptr;
				if (clamp_vec_check(&tmp, -9999.0, 9999.0f, 0.0f))
				{
					func_501870(rb, 0);
					ang_ptr->x = tmp.x;
					ang_ptr->y = tmp.y;
					ang_ptr->z = tmp.z;
					ang_ptr->w = 0.0f;
				}
			}
			elem = elem->next;
		}
	}
}

/* =========================================================================
 * Pre-step & main physics step (0x4fd2e0, 0x4fd850)
 * ========================================================================= */

// FUNCTION: 0x4fd2e0
void func_4fd2e0(int iteration)
{
	int b;

	/* Update collision statistics (g_phy_coll_stats[0..3] = current, peak, avg, sample_count) */
	g_phy_coll_stats[2] = g_phy_coll_stats[2] * g_phy_coll_stats[3];
	g_phy_coll_stats[3] += 1.0f;
	g_phy_coll_stats[2] = (g_phy_coll_stats[2] + g_phy_coll_stats[0]) / g_phy_coll_stats[3];
	if (g_phy_coll_stats[0] > g_phy_coll_stats[1])
		g_phy_coll_stats[1] = g_phy_coll_stats[0];
	g_phy_coll_stats[0] = 0.0f;

	for (b = 0; b < NUM_ACTIVE_LISTS; b++)
	{
		LINKED_LIST_ELEMENT *elem = s_active_rigid_body_lists[b]->first_element;
		while (elem != NULL)
		{
			RIGID_BODY *rb = (RIGID_BODY *)(elem + 1);
			VIEWPOINT att;
			VECTOR vel, ang_vel;
			CAR_STATE *car = CAR_STATE_PTR(rb->id);
			int i;

			if (rb->type == 5)
			{
				BODY_DATA *bd = (BODY_DATA *)rb->body_data;
				copy_matrix(&att, &bd->attitude[0]);
				vel = bd->velocity_cm[0];
				ang_vel = bd->angular_velocity[0];
			}
			else
			{
				SIMPLE_BODY_DATA *sbd = (SIMPLE_BODY_DATA *)rb->body_data;
				copy_matrix(&att, &sbd->attitude);
				vel = sbd->velocity_cm;
				ang_vel = sbd->angular_velocity;
				if (rb->en != NULL)
					((OBSTACLE_ENTITY *)rb->en->data)->data_b4 = FLT_MAX;
			}

			if (car != NULL)
				car->collision_count = 0;

			multiply_3d_matrix_vector(&rb->world_centre_of_gravity, &att, &rb->centre_of_gravity);
			multiply_3d_matrix_vector(&rb->world_angular_velocity_zero_depth, &att, &ang_vel);
			rb->heading = (float)atan2((double)att.zv.x, (double)att.zv.z);

			for (i = 0; i < rb->number_of_collision_points; i++)
			{
				COLLISION_POINT *cp = &rb->collision_points[i];
				multiply_3d_matrix_vector(&cp->world_position, &att, &cp->position[0]);
				if (cp->wheel_data != NULL)
				{
					multiply_3d_matrix_vector(&cp->wheel_data->world_original_position, &att, &cp->wheel_data->original_position);
				}
			}

			if (rb->type == 2)
			{
				FUN_00501dc0(rb, data_5948a4);
			}
			else if (rb->type == 4)
			{
				VECTOR norm_vel;
				COLLISION_POINT *cps = rb->collision_points;

				vector_xyz_safe_normalise_function(&norm_vel, &vel);
				cps[0].position[0].x = 0.0f;
				cps[0].position[0].y = rb->y_min;
				cps[0].position[0].z = 0.0f;
				cps[0].position[0].w = 0.0f;

				cps[1].position[0].x = norm_vel.x * 0.42261821f * rb->x_max;
				cps[1].position[0].y = rb->y_min * 0.906307697f;
				cps[1].position[0].z = norm_vel.z * 0.42261821f * rb->z_max;
				cps[1].position[0].w = 0.0f;

				cps[2].position[0].x = norm_vel.x * 0.939692616f * rb->x_max;
				cps[2].position[0].y = rb->y_min * 0.342020094f;
				cps[2].position[0].z = norm_vel.z * 0.939692616f * rb->z_max;
				cps[2].position[0].w = 0.0f;

				cps[3].position[0].x = 0.0f;      cps[3].position[0].y = 0.0f;      cps[3].position[0].z = rb->z_min; cps[3].position[0].w = 0.0f;
				cps[4].position[0].x = 0.0f;      cps[4].position[0].y = 0.0f;      cps[4].position[0].z = rb->z_max; cps[4].position[0].w = 0.0f;
				cps[5].position[0].x = rb->x_min; cps[5].position[0].y = 0.0f;      cps[5].position[0].z = 0.0f;      cps[5].position[0].w = 0.0f;
				cps[6].position[0].x = rb->x_max; cps[6].position[0].y = 0.0f;      cps[6].position[0].z = 0.0f;      cps[6].position[0].w = 0.0f;
				cps[7].position[0].x = 0.0f;      cps[7].position[0].y = rb->y_max; cps[7].position[0].z = 0.0f;      cps[7].position[0].w = 0.0f;

				for (i = 0; i < rb->number_of_collision_points; i++)
				{
					multiply_3d_transpose_matrix_vector(&cps[i].position[0], &att, &cps[i].position[0]);
				}
			}
			else if (rb->type == 5)
			{
				FUN_005020a0(rb, data_5948a4);
			}

			if (iteration == 0 && car != NULL)
			{
				for (i = 0; i < 9; i++)
					car->step_clear_fields[i] = 0;
			}

			elem = elem->next;
		}
	}
}

// FUNCTION: 0x4fd850
void func_4fd850(int iteration, int number_of_iterations)
{
	float dt;
	int b;

	(void)number_of_iterations;
	func_49c790();
	dt = data_5948a4;
	s_physics_frame_count++;

	/* Pass 1: terrain collision checks */
	for (b = 0; b < NUM_ACTIVE_LISTS; b++)
	{
		LINKED_LIST_ELEMENT *elem = s_active_rigid_body_lists[b]->first_element;
		while (elem != NULL)
		{
			RIGID_BODY *rb = (RIGID_BODY *)(elem + 1);
			if (iteration == 0)
			{
				rb->collision_type_range = FLT_MAX;
				rb->collision_type = 1;
			}
			FUN_00501b60(rb, dt);
			elem = elem->next;
		}
	}

	/* Pass 2: wall & body-to-body collisions across same & adjacent spatial buckets */
	for (b = 0; b < NUM_ACTIVE_LISTS; b++)
	{
		int next_b = (b + 1 >= NUM_ACTIVE_LISTS) ? (b + 1 - NUM_ACTIVE_LISTS) : (b + 1);
		LINKED_LIST_ELEMENT *elem = s_active_rigid_body_lists[b]->first_element;

		while (elem != NULL)
		{
			RIGID_BODY *rb = (RIGID_BODY *)(elem + 1);
			if (rb->type == 5)
			{
				FUN_00505260(rb, dt);
			}
			if (get_linked_list_number_of_elements(s_active_rigid_body_lists[b]) > 1)
			{
				FUN_00503aa0(rb, NULL, elem, dt);
			}
			if (get_linked_list_number_of_elements(s_active_rigid_body_lists[next_b]) > 0)
			{
				FUN_00503aa0(rb, s_active_rigid_body_lists[next_b], NULL, dt);
			}
			elem = elem->next;
		}
	}

	/* Pass 3: integrate bodies and clear accumulated forces/torques */
	for (b = 0; b < NUM_ACTIVE_LISTS; b++)
	{
		LINKED_LIST_ELEMENT *elem = s_active_rigid_body_lists[b]->first_element;
		while (elem != NULL)
		{
			RIGID_BODY *rb = (RIGID_BODY *)(elem + 1);
			if (rb->type == 5)
			{
				BODY_DATA *bd = (BODY_DATA *)rb->body_data;
				FUN_004ff300(rb, dt);
				FUN_004fde60(rb);
				memset(&bd->linear_force[0], 0, sizeof(VECTOR));
				memset(&bd->torque[0], 0, sizeof(VECTOR));
			}
			else
			{
				SIMPLE_BODY_DATA *sbd = (SIMPLE_BODY_DATA *)rb->body_data;
				FUN_004ffa40(rb, dt);
				memset(&sbd->linear_force, 0, sizeof(VECTOR));
				memset(&sbd->torque, 0, sizeof(VECTOR));
				rb->energy = FUN_00501650(rb);
			}
			elem = elem->next;
		}
	}

	/* Pass 4: update spatial bucket membership */
	for (b = 0; b < NUM_ACTIVE_LISTS; b++)
	{
		LINKED_LIST_ELEMENT *elem = s_active_rigid_body_lists[b]->first_element;
		while (elem != NULL)
		{
			LINKED_LIST_ELEMENT *next_elem = elem->next;
			RIGID_BODY *rb = (RIGID_BODY *)(elem + 1);
			FUN_005017f0(rb, elem);
			elem = next_elem;
		}
	}

	FUN_004fce00();
	s_physics_frame_count++;
}

/* =========================================================================
 * Car state initialization & reset (0x4fdad0, 0x4fdcf0)
 * ========================================================================= */

// FUNCTION: 0x4fdad0
void func_4fdad0(ENTITY *car_en, int index)
{
	CAR_STATE *car = &car_states[index];
	CAR_ENTITY *car_data = (CAR_ENTITY *)car_en->data;
	ENTITY *driver_en;
	DRIVER_ENTITY *driver_data;
	DATABASE_CAR *car_db;
	DATABASE_MATERIAL *mat;
	int i;

	memset(car, 0, sizeof(CAR_STATE));
	if (index >= 0 && index < MAX_PHYSICS_OBJECTS)
		memset(&g_physics_car_aux[index], 0, sizeof(PHYSICS_CAR_AUX));

	driver_en = fn_get_entity_parent[car_en->type][LIST_TYPE_CAR](car_en, LIST_TYPE_CAR);
	driver_data = (DRIVER_ENTITY *)driver_en->data;
	car_db = (DATABASE_CAR *)car_data->data_208;
	mat = get_database_material_data("METAL");

	car->active_flag = 1;
	car->slot_in_use = 1;
	car->control_type = car_data->control_type;
	car->controller = (car_data->control_type == 5) ? driver_data->player_index : 0;
	car->object_id = car_data->object_id;
	car->step_clear_fields[5] = 0; /* backfire @ o32 0x2e0 */
	car->unknown_204 = 0;
	car->current_vertex = 0;
	car->gear = 2;
	for (i = 0; i < NUM_WHEELS; i++)
		car->skid_status[i] = 0;

	car->total_interpolant = 0.0f;
	car->interpolant = 0.0f;
	car->flywheel_rpm = 1500.0f;
	car->unknown_230 = 1000.0f;
	car->speed = 0.0f;
	car->unknown_238 = 100.0f;
	car->average_speed = 100.0f;
	car->slip_stream_wind.x = 0.0f;
	car->slip_stream_wind.y = 0.0f;
	car->slip_stream_wind.z = 0.0f;
	car->slip_stream_wind.w = 0.0f;

	car->car_db = car_db;
	car->setup = car_db->setup;
	car->control = car_db->control;
	car->brake = car_db->brake;
	car->body = car_db->body;
	car->engine = car_db->engine;
	car->gearbox = car_db->gearbox;

	car->tyres[0] = car_db->front_tyre;
	car->tyres[1] = car_db->front_tyre;
	car->tyres[2] = car_db->back_tyre;

	if (index >= 0 && index < MAX_PHYSICS_OBJECTS)
	{
		PHYSICS_CAR_AUX *aux = &g_physics_car_aux[index];
		aux->material = mat;
		aux->tyres[0] = car_db->front_tyre;
		aux->tyres[1] = car_db->front_tyre;
		aux->tyres[2] = car_db->back_tyre;
		aux->tyres[3] = car_db->back_tyre;
		aux->point_mass_list = get_database_body_point_mass_list(car_db->body);
		aux->collision_sphere_list = get_database_body_collision_sphere_list(car_db->body);
		aux->body = car_db->body;
		/* Store 1-based slot handle in 32-bit car->unknown_2c0 so model.c -> func_500dd0 never truncates a 64-bit pointer */
		car->unknown_2c0 = index + 1;
	}
}

// FUNCTION: 0x4fdcf0
static void FUN_004fdcf0(int id, int clear_all)
{
	CAR_STATE *car = &car_states[id];
	int i;

	if (clear_all != 0)
	{
		car->controller = 0;
		car->object_id = -1;
		car->rb = NULL;
		car->setup = NULL;
		car->car_db = NULL;
		car->control = NULL;
		car->gearbox = NULL;
		car->engine = NULL;
		car->brake = NULL;
		car->body = NULL;
		car->unknown_2c0 = 0;
		car->unknown_2c4 = 0;
		car->slot_in_use = 0;
		car->control_type = 1;
		car->tyres[0] = NULL;
		car->tyres[1] = NULL;
		car->tyres[2] = NULL;
		car->unknown_2bc = 0;
		if (id >= 0 && id < MAX_PHYSICS_OBJECTS)
			memset(&g_physics_car_aux[id], 0, sizeof(PHYSICS_CAR_AUX));
	}

	car->active_flag = 1;
	car->gear = 2;
	car->step_clear_fields[5] = 0; /* backfire @ o32 0x2e0 */
	car->unknown_204 = 0;
	car->current_vertex = 0;
	for (i = 0; i < NUM_WHEELS; i++)
	{
		car->wheel_height[i] = 0.0f;
		car->wheel_heading[i] = 0.0f;
		car->wheel_camber[i] = 0.0f;
		car->wheel_rpm[i] = 0.0f;
		car->wheel_brake_temp[i] = 0.0f;
		car->skid_status[i] = 0;
	}
	car->interpolant = 0.0f;
	car->total_interpolant = 0.0f;
	car->unknown_230 = 1000.0f;
	car->speed = 0.0f;
	car->slip_stream_wind.x = 0.0f;
	car->slip_stream_wind.y = 0.0f;
	car->slip_stream_wind.z = 0.0f;
	car->slip_stream_wind.w = 0.0f;
	car->flywheel_rpm = 1500.0f;
	car->unknown_238 = 100.0f;
	car->average_speed = 100.0f;
}

/* =========================================================================
 * Angular damping adaptation & water/stream current forces (0x4fde60)
 * ========================================================================= */

// FUNCTION: 0x4fde60
static void FUN_004fde60(RIGID_BODY *rb)
{
	CAR_STATE *car = CAR_STATE_PTR(rb->id);
	BODY_DATA *bd = (BODY_DATA *)rb->body_data;
	int i;

	if (car != NULL && car->gameplay_modification_flags[2] != 0 && rb->type == 5)
	{
		CAR_ENTITY *car_ent = (CAR_ENTITY *)rb->en->data;
		CAR_MODEL *car_model = (CAR_MODEL *)car_ent->data_c0;
		float t = CLAMP(car_ent->speed / s_ang_damp_speed_ref, 0.0f, 1.0f);
		VECTOR extra;

		extra.x = fabsf(bd->angular_velocity[0].x) * t;
		extra.y = fabsf(bd->angular_velocity[0].y) * t;
		extra.z = fabsf(bd->angular_velocity[0].z) * t;
		extra.w = fabsf(bd->angular_velocity[0].w) * t;

		vector_xyzw_interpolate_function(&rb->physics_angular_damping, &s_low_speed_ang_damping, &s_high_speed_ang_damping, t);
		rb->physics_angular_damping.x += extra.x;
		rb->physics_angular_damping.y += extra.y;
		rb->physics_angular_damping.z += extra.z;
		rb->physics_angular_damping.w += extra.w;

		if (car_model != NULL && car_model->slide && rb->world_angular_velocity_zero_depth.y != 0.0f)
		{
			rb->physics_angular_damping.y += CLAMP(rb->physics_angular_damping.y, -s_slide_yaw_damp_max, s_slide_yaw_damp_max);
		}
	}

	if (rb->en == NULL || rb->en->type != ENTITY_TYPE_CAR || ((CAR_ENTITY *)rb->en->data)->control_type == 1)
		return;

	for (i = 0; i < rb->number_of_collision_points; i++)
	{
		COLLISION_POINT *cp = &rb->collision_points[i];
		SURFACE_STRUCT *surf;
		VECTOR rel_pos, rot_vel, pt_vel, down, side, slope_dir;
		float force;

		if (!cp->do_terrain_check)
			continue;

		surf = get_database_track_surface_info_data(cp->surface_type);
		switch (surf->type)
		{
			case 0x1d: /* SEA_BED_PACIFIC */
			case 0x1e: /* SEA_SHORE_PACIFIC */
				if (rb->type == 5 && i > 1)
					continue;
				rel_pos.x = cp->world_position.x - rb->world_centre_of_gravity.x;
				rel_pos.y = cp->world_position.y - rb->world_centre_of_gravity.y;
				rel_pos.z = cp->world_position.z - rb->world_centre_of_gravity.z;
				rel_pos.w = cp->world_position.w - rb->world_centre_of_gravity.w;
				vector_xyz_cross_product_function(&rot_vel, &rel_pos, &rb->world_angular_velocity_zero_depth);
				pt_vel.x = bd->velocity_cm[0].x + rot_vel.x;
				pt_vel.y = bd->velocity_cm[0].y + rot_vel.y;
				pt_vel.z = bd->velocity_cm[0].z + rot_vel.z;
				pt_vel.w = bd->velocity_cm[0].w + rot_vel.w;

				down.x = 0.0f; down.y = -1.0f; down.z = 0.0f; down.w = 0.0f;
				vector_xyz_cross_product_function(&side, &cp->terrain_normal, &down);
				vector_xyz_cross_product_function(&slope_dir, &side, &cp->terrain_normal);
				vector_xyz_safe_normalise_function(&slope_dir, &slope_dir);
				slope_dir.x = -slope_dir.x;
				slope_dir.y = -slope_dir.y;
				slope_dir.z = -slope_dir.z;
				slope_dir.w = -slope_dir.w;

				force = (s_sea_flow_speed - vector_xyz_dot_product_function(&pt_vel, &slope_dir)) * rb->mass;
				func_4fe5c0(&cp->world_position, &slope_dir, force, 7, rb);
				break;

			case 0x1f: /* STREAM_FAST_PACIFIC */
				if (rb->type == 5 && i > 1)
					continue;
				rel_pos.x = cp->world_position.x - rb->world_centre_of_gravity.x;
				rel_pos.y = cp->world_position.y - rb->world_centre_of_gravity.y;
				rel_pos.z = cp->world_position.z - rb->world_centre_of_gravity.z;
				rel_pos.w = cp->world_position.w - rb->world_centre_of_gravity.w;
				vector_xyz_cross_product_function(&rot_vel, &rel_pos, &rb->world_angular_velocity_zero_depth);
				pt_vel.x = bd->velocity_cm[0].x + rot_vel.x;
				pt_vel.y = bd->velocity_cm[0].y + rot_vel.y;
				pt_vel.z = bd->velocity_cm[0].z + rot_vel.z;
				pt_vel.w = bd->velocity_cm[0].w + rot_vel.w;

				down.x = 0.0f; down.y = -1.0f; down.z = 0.0f; down.w = 0.0f;
				vector_xyz_cross_product_function(&side, &cp->terrain_normal, &down);
				vector_xyz_cross_product_function(&slope_dir, &side, &cp->terrain_normal);
				vector_xyz_safe_normalise_function(&slope_dir, &slope_dir);

				force = (s_fast_stream_speed - vector_xyz_dot_product_function(&pt_vel, &slope_dir)) * s_fast_stream_coeff * rb->mass;
				func_4fe5c0(&cp->world_position, &slope_dir, force, 7, rb);
				break;

			case 0x20: /* STREAM_PACIFIC */
				rel_pos.x = cp->world_position.x - rb->world_centre_of_gravity.x;
				rel_pos.y = cp->world_position.y - rb->world_centre_of_gravity.y;
				rel_pos.z = cp->world_position.z - rb->world_centre_of_gravity.z;
				rel_pos.w = cp->world_position.w - rb->world_centre_of_gravity.w;
				vector_xyz_cross_product_function(&rot_vel, &rel_pos, &rb->world_angular_velocity_zero_depth);
				pt_vel.x = bd->velocity_cm[0].x + rot_vel.x;
				pt_vel.y = bd->velocity_cm[0].y + rot_vel.y;
				pt_vel.z = bd->velocity_cm[0].z + rot_vel.z;
				pt_vel.w = bd->velocity_cm[0].w + rot_vel.w;

				down.x = 0.0f; down.y = -1.0f; down.z = 0.0f; down.w = 0.0f;
				vector_xyz_cross_product_function(&side, &cp->terrain_normal, &down);
				vector_xyz_cross_product_function(&slope_dir, &side, &cp->terrain_normal);
				vector_xyz_safe_normalise_function(&slope_dir, &slope_dir);

				force = (s_stream_flow_speed - vector_xyz_dot_product_function(&pt_vel, &slope_dir)) * s_stream_flow_coeff * rb->mass;
				func_4fe5c0(&cp->world_position, &slope_dir, force, 7, rb);
				break;

			default:
				break;
		}
	}
}

/* =========================================================================
 * Gravity, suspension reaction, force application, damping (0x4fe480..0x4fe790)
 * ========================================================================= */

// FUNCTION: 0x4fe480
static void FUN_004fe480(RIGID_BODY *rb)
{
	VECTOR cog = rb->world_centre_of_gravity;
	VECTOR down = { 0.0f, -1.0f, 0.0f, 0.0f };
	int w;

	func_4fe5c0(&cog, &down, s_gravity * rb->mass, 1, rb);

	if (rb->type == 5)
	{
		BODY_DATA *bd = (BODY_DATA *)rb->body_data;
		for (w = 0; w < NUM_WHEELS; w++)
		{
			COLLISION_POINT *cp = &rb->collision_points[w];
			WHEEL_DATA *wd = cp->wheel_data;
			float total_spring = wd->spring_damping[0] + wd->spring_tension[0];

			if (cp->terrain_collision != 0 || total_spring < 0.0f)
			{
				VECTOR pt = cp->position[0];
				float normal_dot;

				pt.x = wd->original_position.x;
				multiply_3d_matrix_vector(&pt, &bd->attitude[0], &pt);
				normal_dot = vector_xyz_dot_product_function(&rb->attitude->yv, &cp->terrain_normal);
				func_4fe5c0(&pt, &rb->attitude->yv, normal_dot * total_spring, 8, rb);
			}
		}
	}
}

// FUNCTION: 0x4fe5c0
void func_4fe5c0(VECTOR *point, VECTOR *direction, float force, int flags, RIGID_BODY *rb)
{
	VECTOR lever;
	VECTOR dir;
	VECTOR torque;

	(void)flags;
	lever.x = point->x - rb->world_centre_of_gravity.x;
	lever.y = point->y - rb->world_centre_of_gravity.y;
	lever.z = point->z - rb->world_centre_of_gravity.z;
	lever.w = 0.0f;

	dir.x = direction->x;
	dir.y = direction->y;
	dir.z = direction->z;
	dir.w = 0.0f;

	vector_xyz_cross_product_function(&torque, &dir, &lever);

	if (rb->type == 5)
	{
		BODY_DATA *bd = (BODY_DATA *)rb->body_data;
		bd->linear_force[0].x += dir.x * force;
		bd->linear_force[0].y += dir.y * force;
		bd->linear_force[0].z += dir.z * force;
		bd->linear_force[0].w += dir.w * force;

		bd->torque[0].x += torque.x * force;
		bd->torque[0].y += torque.y * force;
		bd->torque[0].z += torque.z * force;
		bd->torque[0].w += torque.w * force;
	}
	else
	{
		SIMPLE_BODY_DATA *sbd = (SIMPLE_BODY_DATA *)rb->body_data;
		sbd->linear_force.x += dir.x * force;
		sbd->linear_force.y += dir.y * force;
		sbd->linear_force.z += dir.z * force;
		sbd->linear_force.w += dir.w * force;

		sbd->torque.x += torque.x * force;
		sbd->torque.y += torque.y * force;
		sbd->torque.z += torque.z * force;
		sbd->torque.w += torque.w * force;
	}
}

// FUNCTION: 0x4fe790
static void FUN_004fe790(RIGID_BODY *rb, int dst_depth, int vel_depth)
{
	float lin_damp = -rb->physics_linear_damping * rb->mass;
	float mass = rb->mass;

	if (rb->type == 5)
	{
		BODY_DATA *bd = (BODY_DATA *)rb->body_data;
		bd->linear_force[dst_depth].x += lin_damp * bd->velocity_cm[vel_depth].x;
		bd->linear_force[dst_depth].y += lin_damp * bd->velocity_cm[vel_depth].y;
		bd->linear_force[dst_depth].z += lin_damp * bd->velocity_cm[vel_depth].z;
		bd->linear_force[dst_depth].w += lin_damp * bd->velocity_cm[vel_depth].w;

		bd->torque[dst_depth].x -= rb->physics_angular_damping.x * mass * rb->world_angular_velocity_zero_depth.x;
		bd->torque[dst_depth].y -= rb->physics_angular_damping.y * mass * rb->world_angular_velocity_zero_depth.y;
		bd->torque[dst_depth].z -= rb->physics_angular_damping.z * mass * rb->world_angular_velocity_zero_depth.z;
		bd->torque[dst_depth].w -= rb->physics_angular_damping.w * mass * rb->world_angular_velocity_zero_depth.w;
	}
	else
	{
		SIMPLE_BODY_DATA *sbd = (SIMPLE_BODY_DATA *)rb->body_data;
		sbd->linear_force.x += lin_damp * sbd->velocity_cm.x;
		sbd->linear_force.y += lin_damp * sbd->velocity_cm.y;
		sbd->linear_force.z += lin_damp * sbd->velocity_cm.z;
		sbd->linear_force.w += lin_damp * sbd->velocity_cm.w;

		sbd->torque.x -= rb->physics_angular_damping.x * mass * rb->world_angular_velocity_zero_depth.x;
		sbd->torque.y -= rb->physics_angular_damping.y * mass * rb->world_angular_velocity_zero_depth.y;
		sbd->torque.z -= rb->physics_angular_damping.z * mass * rb->world_angular_velocity_zero_depth.z;
		sbd->torque.w -= rb->physics_angular_damping.w * mass * rb->world_angular_velocity_zero_depth.w;
	}
}

/* =========================================================================
 * RK4 sub-step & Euler integration (0x4fea10 .. 0x4ffb80)
 * ========================================================================= */

// FUNCTION: 0x4fea10
static void FUN_004fea10(RIGID_BODY *rb, int base_depth, int deriv_depth, int out_depth, float dt)
{
	BODY_DATA *bd = (BODY_DATA *)rb->body_data;
	VIEWPOINT skew;
	VECTOR local_torque;

	bd->acceleration_cm[deriv_depth].x = bd->linear_force[deriv_depth].x * rb->inverse_mass;
	bd->acceleration_cm[deriv_depth].y = bd->linear_force[deriv_depth].y * rb->inverse_mass;
	bd->acceleration_cm[deriv_depth].z = bd->linear_force[deriv_depth].z * rb->inverse_mass;
	bd->acceleration_cm[deriv_depth].w = bd->linear_force[deriv_depth].w * rb->inverse_mass;

	bd->velocity_cm[out_depth].x = bd->velocity_cm[base_depth].x + bd->acceleration_cm[deriv_depth].x * dt;
	bd->velocity_cm[out_depth].y = bd->velocity_cm[base_depth].y + bd->acceleration_cm[deriv_depth].y * dt;
	bd->velocity_cm[out_depth].z = bd->velocity_cm[base_depth].z + bd->acceleration_cm[deriv_depth].z * dt;
	bd->velocity_cm[out_depth].w = bd->velocity_cm[base_depth].w + bd->acceleration_cm[deriv_depth].w * dt;

	bd->position_cm[out_depth].x = bd->position_cm[base_depth].x + bd->velocity_cm[deriv_depth].x * dt;
	bd->position_cm[out_depth].y = bd->position_cm[base_depth].y + bd->velocity_cm[deriv_depth].y * dt;
	bd->position_cm[out_depth].z = bd->position_cm[base_depth].z + bd->velocity_cm[deriv_depth].z * dt;
	bd->position_cm[out_depth].w = bd->position_cm[base_depth].w + bd->velocity_cm[deriv_depth].w * dt;

	get_3d_skew_matrix(&skew, &bd->angular_velocity[deriv_depth]);
	multiply_3d_matrix_matrix(&bd->delta_attitude[out_depth], &skew, &bd->attitude[deriv_depth]);

	bd->attitude[out_depth].xv.x = bd->attitude[base_depth].xv.x + bd->delta_attitude[out_depth].xv.x * dt;
	bd->attitude[out_depth].xv.y = bd->attitude[base_depth].xv.y + bd->delta_attitude[out_depth].xv.y * dt;
	bd->attitude[out_depth].xv.z = bd->attitude[base_depth].xv.z + bd->delta_attitude[out_depth].xv.z * dt;
	bd->attitude[out_depth].xv.w = 0.0f;

	bd->attitude[out_depth].yv.x = bd->attitude[base_depth].yv.x + bd->delta_attitude[out_depth].yv.x * dt;
	bd->attitude[out_depth].yv.y = bd->attitude[base_depth].yv.y + bd->delta_attitude[out_depth].yv.y * dt;
	bd->attitude[out_depth].yv.z = bd->attitude[base_depth].yv.z + bd->delta_attitude[out_depth].yv.z * dt;
	bd->attitude[out_depth].yv.w = 0.0f;

	bd->attitude[out_depth].zv.x = bd->attitude[base_depth].zv.x + bd->delta_attitude[out_depth].zv.x * dt;
	bd->attitude[out_depth].zv.y = bd->attitude[base_depth].zv.y + bd->delta_attitude[out_depth].zv.y * dt;
	bd->attitude[out_depth].zv.z = bd->attitude[base_depth].zv.z + bd->delta_attitude[out_depth].zv.z * dt;
	bd->attitude[out_depth].zv.w = 0.0f;

	multiply_3d_transpose_matrix_vector(&local_torque, &bd->attitude[deriv_depth], &bd->torque[deriv_depth]);
	bd->angular_momentum[out_depth].x = bd->angular_momentum[base_depth].x + local_torque.x * dt;
	bd->angular_momentum[out_depth].y = bd->angular_momentum[base_depth].y + local_torque.y * dt;
	bd->angular_momentum[out_depth].z = bd->angular_momentum[base_depth].z + local_torque.z * dt;
	bd->angular_momentum[out_depth].w = 0.0f;
}

// FUNCTION: 0x4fed50
static void FUN_004fed50(RIGID_BODY *rb, float dt)
{
	SIMPLE_BODY_DATA *sbd = (SIMPLE_BODY_DATA *)rb->body_data;
	VIEWPOINT skew;
	VECTOR local_torque;

	sbd->acceleration_cm.x = sbd->linear_force.x * rb->inverse_mass;
	sbd->acceleration_cm.y = sbd->linear_force.y * rb->inverse_mass;
	sbd->acceleration_cm.z = sbd->linear_force.z * rb->inverse_mass;
	sbd->acceleration_cm.w = sbd->linear_force.w * rb->inverse_mass;

	sbd->velocity_cm.x += sbd->acceleration_cm.x * dt;
	sbd->velocity_cm.y += sbd->acceleration_cm.y * dt;
	sbd->velocity_cm.z += sbd->acceleration_cm.z * dt;
	sbd->velocity_cm.w += sbd->acceleration_cm.w * dt;

	sbd->position_cm.x += sbd->velocity_cm.x * dt;
	sbd->position_cm.y += sbd->velocity_cm.y * dt;
	sbd->position_cm.z += sbd->velocity_cm.z * dt;
	sbd->position_cm.w += sbd->velocity_cm.w * dt;

	get_3d_skew_matrix(&skew, &sbd->angular_velocity);
	multiply_3d_matrix_matrix(&sbd->delta_attitude, &skew, &sbd->attitude);

	sbd->attitude.xv.x += sbd->delta_attitude.xv.x * dt;
	sbd->attitude.xv.y += sbd->delta_attitude.xv.y * dt;
	sbd->attitude.xv.z += sbd->delta_attitude.xv.z * dt;
	sbd->attitude.xv.w = 0.0f;

	sbd->attitude.yv.x += sbd->delta_attitude.yv.x * dt;
	sbd->attitude.yv.y += sbd->delta_attitude.yv.y * dt;
	sbd->attitude.yv.z += sbd->delta_attitude.yv.z * dt;
	sbd->attitude.yv.w = 0.0f;

	sbd->attitude.zv.x += sbd->delta_attitude.zv.x * dt;
	sbd->attitude.zv.y += sbd->delta_attitude.zv.y * dt;
	sbd->attitude.zv.z += sbd->delta_attitude.zv.z * dt;
	sbd->attitude.zv.w = 0.0f;

	multiply_3d_transpose_matrix_vector(&local_torque, &sbd->attitude, &sbd->torque);
	sbd->angular_momentum.x += local_torque.x * dt;
	sbd->angular_momentum.y += local_torque.y * dt;
	sbd->angular_momentum.z += local_torque.z * dt;
	sbd->angular_momentum.w = 0.0f;
}

// FUNCTION: 0x4ff000
static void FUN_004ff000(RIGID_BODY *rb, int base_depth, int deriv_depth, int out_depth, float dt)
{
	CAR_STATE *car = CAR_STATE_PTR(rb->id);
	DATABASE_SETUP *setup = (car != NULL) ? car->setup : NULL;
	float sub_dt = dt * 0.333000004f;
	int w;

	for (w = 0; w < NUM_WHEELS; w++)
	{
		COLLISION_POINT *cp = &rb->collision_points[w];
		WHEEL_DATA *wd = cp->wheel_data;
		DATABASE_TYRE *tyre = (rb->id >= 0 && rb->id < MAX_PHYSICS_OBJECTS) ? g_physics_car_aux[rb->id].tyres[w] : NULL;
		int axle = (w < 2) ? 1 : 2;
		float susp_moe = ((float *)&setup->suspension_moe)[axle];
		float susp_damp = ((float *)&setup->suspension_damping)[axle];
		float susp_nat_recip = ((float *)&setup->suspension_natural_length_reciprocal)[axle];
		float inv_wheel_mass = tyre->one_over_mass;
		float f0, a0, v_mid, dx_mid, f1, d1, f2, d2, a1, v_end, dx_end, spring_accel;

		/* Two sub-steps of spring/damper averaging */
		f0 = -wd->spring_tension[base_depth] - wd->spring_damping[base_depth];
		a0 = f0 * inv_wheel_mass;
		v_mid = wd->spring_velocity[base_depth] + a0 * sub_dt;
		dx_mid = v_mid * sub_dt;

		f1 = -((wd->spring_extension[deriv_depth] + dx_mid) * susp_moe) * susp_nat_recip;
		d1 = susp_damp * v_mid;
		wd->spring_tension[deriv_depth] = f1;
		wd->spring_damping[deriv_depth] = d1;

		a1 = (-f1 - d1) * inv_wheel_mass;
		v_end = v_mid + a1 * sub_dt;
		dx_end = dx_mid + v_end * sub_dt;

		f2 = -((wd->spring_extension[deriv_depth] + dx_end) * susp_moe) * susp_nat_recip;
		d2 = susp_damp * v_end;
		wd->spring_tension[deriv_depth] = (wd->spring_tension[deriv_depth] + f2) * 0.5f;
		wd->spring_damping[deriv_depth] = (wd->spring_damping[deriv_depth] + d2) * 0.5f;

		spring_accel = (-wd->spring_tension[deriv_depth] - wd->spring_damping[deriv_depth]) * inv_wheel_mass;
		wd->spring_acceleration[deriv_depth] = spring_accel;

		cp->position[out_depth].x = cp->position[out_depth].x;
		cp->position[out_depth].y = cp->position[base_depth].y + wd->spring_velocity[deriv_depth] * dt;
		cp->position[out_depth].z = cp->position[out_depth].z;
		cp->position[out_depth].w = 0.0f;
		wd->spring_velocity[out_depth] = wd->spring_velocity[base_depth] + spring_accel * dt;
	}
}

// FUNCTION: 0x4ff300
static void FUN_004ff300(RIGID_BODY *rb, float dt)
{
	BODY_DATA *bd = (BODY_DATA *)rb->body_data;
	VECTOR old_world_cog = rb->world_centre_of_gravity;
	VECTOR new_world_cog = { 0.0f, 0.0f, 0.0f, 0.0f };
	VECTOR world_ang_mom;
	float half_dt = dt * 0.5f;
	float dt_div_6 = dt * (1.0f / 6.0f);
	int d, w;

	FUN_004fe480(rb);
	FUN_00500c00(rb, 0, half_dt);

	/* Replicate depth-0 forces/torques to depths 1..4 */
	for (d = 1; d < NUM_DEPTHS; d++)
	{
		bd->linear_force[d] = bd->linear_force[0];
		bd->torque[d] = bd->torque[0];
	}

	/* RK4 Stage 1 */
	FUN_004fe790(rb, 0, 0);
	FUN_004ff000(rb, 0, 0, 1, half_dt);
	FUN_004fea10(rb, 0, 0, 1, half_dt);
	FUN_004ffb80(rb, 1, 0, &bd->attitude[1]);

	/* RK4 Stage 2 */
	FUN_00500c00(rb, 1, half_dt);
	FUN_004fe790(rb, 1, 1);
	FUN_004ff000(rb, 0, 1, 2, half_dt);
	FUN_004fea10(rb, 0, 1, 2, half_dt);
	FUN_004ffb80(rb, 2, 0, &bd->attitude[2]);

	/* RK4 Stage 3 */
	FUN_00500c00(rb, 2, dt);
	FUN_004fe790(rb, 2, 2);
	FUN_004ff000(rb, 0, 2, 3, dt);
	FUN_004fea10(rb, 0, 2, 3, dt);
	FUN_004ffb80(rb, 3, 0, &bd->attitude[3]);

	/* RK4 Stage 4 */
	FUN_00500c00(rb, 3, dt);
	FUN_004fe790(rb, 3, 3);
	FUN_004ff000(rb, 0, 3, 4, dt);
	FUN_004fea10(rb, 0, 3, 4, dt);
	FUN_004ffb80(rb, 4, 0, &bd->attitude[4]);

	/* Combine RK4 derivatives */
	rb->next_free_force = 0;
	FUN_004f9e50(&bd->velocity_cm[0], &bd->acceleration_cm[0], &bd->acceleration_cm[1], &bd->acceleration_cm[2], &bd->acceleration_cm[3], dt_div_6);

	rb->delta_velocity_cm.x = 0.0f;
	rb->delta_velocity_cm.y = 0.0f;
	rb->delta_velocity_cm.z = 0.0f;
	rb->delta_velocity_cm.w = 0.0f;
	FUN_004f9e50(&rb->delta_velocity_cm, &bd->velocity_cm[0], &bd->velocity_cm[1], &bd->velocity_cm[2], &bd->velocity_cm[3], dt_div_6);

	if (func_49c660() == 2 && !get_attract_mode_running())
	{
		rb->delta_velocity_cm.x = 0.0f;
		rb->delta_velocity_cm.z = 0.0f;
	}
	if (func_49c660() == 6)
	{
		for (w = 0; w < NUM_WHEELS; w++)
			rb->collision_points[w].wheel_data->rpm = 0.0f;
	}
	else
	{
		bd->position_cm[0].x += rb->delta_velocity_cm.x;
		bd->position_cm[0].y += rb->delta_velocity_cm.y;
		bd->position_cm[0].z += rb->delta_velocity_cm.z;
		bd->position_cm[0].w = 0.0f;
	}

	FUN_004f9e50(&bd->attitude[0].xv, &bd->delta_attitude[1].xv, &bd->delta_attitude[2].xv, &bd->delta_attitude[3].xv, &bd->delta_attitude[4].xv, dt_div_6);
	FUN_004f9e50(&bd->attitude[0].yv, &bd->delta_attitude[1].yv, &bd->delta_attitude[2].yv, &bd->delta_attitude[3].yv, &bd->delta_attitude[4].yv, dt_div_6);
	FUN_004f9e50(&bd->attitude[0].zv, &bd->delta_attitude[1].zv, &bd->delta_attitude[2].zv, &bd->delta_attitude[3].zv, &bd->delta_attitude[4].zv, dt_div_6);

	multiply_3d_matrix_vector(&world_ang_mom, &bd->attitude[0], &bd->angular_momentum[0]);
	FUN_004f9e50(&world_ang_mom, &bd->torque[0], &bd->torque[1], &bd->torque[2], &bd->torque[3], dt_div_6);
	multiply_3d_transpose_matrix_vector(&bd->angular_momentum[0], &bd->attitude[0], &world_ang_mom);
	bd->angular_momentum[0].w = 0.0f;

	orthonormalize_3d_matrix(&bd->attitude[0]);
	FUN_004ffb80(rb, 0, 0, &bd->attitude[0]);

	/* Integrate suspension wheel positions & bottom-out bump lift */
	if (rb->type == 5)
	{
		int bottomed_out = 0;
		float max_lift = 0.0f;
		DATABASE_SETUP *setup = car_states[rb->id].setup;

		for (w = 0; w < NUM_WHEELS; w++)
		{
			COLLISION_POINT *cp = &rb->collision_points[w];
			WHEEL_DATA *wd = cp->wheel_data;
			DATABASE_TYRE *tyre = g_physics_car_aux[rb->id].tyres[w];
			int axle = (w >= 2) ? 2 : 1;
			float wheel_y = cp->position[0].y;
			float diam = tyre->radius * 2.0f;
			float max_y = ((float *)&setup->suspension_min_extension)[axle] + diam;
			float min_y = ((float *)&setup->suspension_max_extension)[axle] + diam;
			float overshoot = 0.0f;

			FUN_004f9e30(&wheel_y, wd->spring_velocity[0], wd->spring_velocity[1], wd->spring_velocity[2], wd->spring_velocity[3], dt_div_6);
			FUN_004f9e30(&wd->spring_velocity[0], wd->spring_acceleration[0], wd->spring_acceleration[1], wd->spring_acceleration[2], wd->spring_acceleration[3], dt_div_6);

			if (wheel_y > max_y)
			{
				overshoot = wheel_y - max_y;
				if (fabsf(overshoot) > s_bottom_out_threshold)
					bottomed_out = 1;
			}
			if (overshoot > 0.0f)
			{
				float up_y = rb->attitude->yv.y;
				overshoot *= up_y;
				if (up_y < 0.8f)
					overshoot = 0.0f;
				if (overshoot > max_lift)
					max_lift = overshoot;
			}

			wheel_y = CLAMP(wheel_y, min_y, max_y);
			cp->position[0].y = wheel_y;
			cp->position[0].w = 0.0f;
		}

		rb->position->x += rb->attitude->yv.x * max_lift;
		rb->position->y += rb->attitude->yv.y * max_lift;
		rb->position->z += rb->attitude->yv.z * max_lift;
		rb->position->w += rb->attitude->yv.w * max_lift;

		if (bottomed_out != 0)
			FUN_00508550(rb);
	}

	/* Compensate position for centre-of-gravity rotation */
	multiply_3d_matrix_vector(&new_world_cog, &bd->attitude[0], &rb->centre_of_gravity);
	bd->position_cm[0].x += old_world_cog.x - new_world_cog.x;
	bd->position_cm[0].y += old_world_cog.y - new_world_cog.y;
	bd->position_cm[0].z += old_world_cog.z - new_world_cog.z;
	bd->position_cm[0].w += old_world_cog.w - new_world_cog.w;
}

// FUNCTION: 0x4ffa40
static void FUN_004ffa40(RIGID_BODY *rb, float dt)
{
	SIMPLE_BODY_DATA *sbd = (SIMPLE_BODY_DATA *)rb->body_data;
	VECTOR old_world_cog = rb->world_centre_of_gravity;
	VECTOR new_world_cog = { 0.0f, 0.0f, 0.0f, 0.0f };

	FUN_004fe480(rb);
	FUN_004fe790(rb, 0, 0);
	FUN_004fed50(rb, dt);

	rb->next_free_force = 0;
	rb->delta_velocity_cm = sbd->velocity_cm;

	orthonormalize_3d_matrix(&sbd->attitude);
	FUN_004ffb80(rb, 0, 0, &sbd->attitude);

	multiply_3d_matrix_vector(&new_world_cog, &sbd->attitude, &rb->centre_of_gravity);
	sbd->position_cm.x += old_world_cog.x - new_world_cog.x;
	sbd->position_cm.y += old_world_cog.y - new_world_cog.y;
	sbd->position_cm.z += old_world_cog.z - new_world_cog.z;
	sbd->position_cm.w += old_world_cog.w - new_world_cog.w;
}

// FUNCTION: 0x4ffb80
static void FUN_004ffb80(RIGID_BODY *rb, int depth, int tensor_depth, VIEWPOINT *attitude)
{
	VIEWPOINT tmp;

	if (rb->type == 5)
	{
		BODY_DATA *bd = (BODY_DATA *)rb->body_data;
		multiply_3d_matrix_matrix(&tmp, &bd->inverse_body_inertia_tensor, attitude);
		multiply_3d_matrix_transpose_matrix(&bd->inverse_world_inertia_tensor[depth], attitude, &tmp);
		multiply_3d_matrix_vector(&bd->angular_velocity[depth], &bd->inverse_world_inertia_tensor[tensor_depth], &bd->angular_momentum[depth]);
	}
	else
	{
		SIMPLE_BODY_DATA *sbd = (SIMPLE_BODY_DATA *)rb->body_data;
		multiply_3d_matrix_matrix(&tmp, &sbd->inverse_body_inertia_tensor, attitude);
		multiply_3d_matrix_transpose_matrix(&sbd->inverse_world_inertia_tensor, attitude, &tmp);
		multiply_3d_matrix_vector(&sbd->angular_velocity, &sbd->inverse_world_inertia_tensor, &sbd->angular_momentum);
	}
}

/* =========================================================================
 * Tyre friction model (0x4ffc40)
 * ========================================================================= */

// FUNCTION: 0x4ffc40
void FUN_004ffc40(RIGID_BODY *rb, COLLISION_POINT *cp)
{
	CAR_STATE *car = CAR_STATE_PTR(rb->id);
	DATABASE_TYRE *tyre = (rb->id >= 0 && rb->id < MAX_PHYSICS_OBJECTS) ? g_physics_car_aux[rb->id].tyres[cp->id] : NULL;
	DATABASE_SETUP *setup = (car != NULL) ? car->setup : NULL;
	WHEEL_DATA *wd = cp->wheel_data;
	BODY_DATA *bd = (BODY_DATA *)rb->body_data;
	VECTOR applied_force = { 0.0f, 0.0f, 0.0f, 0.0f };
	VECTOR static_force = { 0.0f, 0.0f, 0.0f, 0.0f };
	VECTOR static_dyn_force = { 0.0f, 0.0f, 0.0f, 0.0f };
	VECTOR dyn_force = { 0.0f, 0.0f, 0.0f, 0.0f };
	VECTOR cross_v, point_vel, vel_dir, world_force, apply_pt;
	float vertical_mass, speed, wheel_speed, forward_speed;
	float long_sign, lat_sign, lat_grip, long_grip;
	float blend_s, blend;
	float cos_slip, slip_angle_rad, raw_slip_angle, slip_ratio_val, raw_slip_ratio;
	float long_comb, lat_comb;
	float static_slip_ratio = 0.0f, static_raw_slip_ratio = 0.0f;
	float static_long_comb = 0.0f, static_lat_comb = 0.0f;
	float static_raw_slip_angle = 0.0f, static_slip_angle = 0.0f;
	float rpm_blend, lat_limit, long_limit, actual_z_limit, z_clamped;
	float y_lift, side_sign, speed_frac, x_shift;

	if (cp->id <= 1)
	{
		get_3d_transformation_matrix_from_face_normal_and_heading_function(&wd->world_friction_attitude, &cp->terrain_normal,
			wd->wheel_heading + rb->heading);
	}
	else
	{
		wd->world_friction_attitude.yv = cp->terrain_normal;
		wd->world_friction_attitude.zv = bd->attitude[0].zv;
		vector_xyz_cross_product_function(&wd->world_friction_attitude.xv, &wd->world_friction_attitude.yv, &wd->world_friction_attitude.zv);
		vector_xyz_cross_product_function(&wd->world_friction_attitude.zv, &wd->world_friction_attitude.xv, &wd->world_friction_attitude.yv);
	}
	wd->world_friction_attitude.position.w = 0.0f;

	vertical_mass = wd->spring_tension[0] * s_inv_gravity + tyre->mass;
	if (vertical_mass <= 0.0f)
	{
		wd->friction_max = 0.0f;
		wd->slip_ratio = 0.0f;
		wd->slip_angle = 1.0f;
		wd->raw_slip_angle = 1.0f;
		wd->lateral_wheel_slip_angle = 1.0f;
		wd->longitudinal_wheel_slip_ratio = 1.0f;
		memset(&wd->actual_applied_force, 0, sizeof(VECTOR));
		memset(&wd->dynamic_actual_applied_force, 0, sizeof(VECTOR));
		return;
	}

	vector_xyz_cross_product_function(&cross_v, &cp->world_position, &rb->world_angular_velocity_zero_depth);
	point_vel.x = bd->velocity_cm[0].x + cross_v.x;
	point_vel.y = bd->velocity_cm[0].y + cross_v.y;
	point_vel.z = bd->velocity_cm[0].z + cross_v.z;
	point_vel.w = bd->velocity_cm[0].w + cross_v.w;
	vel_dir = point_vel;

	speed = vector_xyz_magnitude(&vel_dir);
	if (speed > 0.0f)
		vector_xyz_normalise_given_magnitude_function(&vel_dir, &vel_dir, speed);

	wheel_speed = wd->rpm * (1.0f / 60.0f) * tyre->radius * TWO_PI;
	forward_speed = vector_xyz_dot_product_function(&point_vel, &wd->world_friction_attitude.zv);

	if (forward_speed == 0.0f)
		wd->slip_ratio = 20.0f;
	else
		wd->slip_ratio = (fabsf(wheel_speed / forward_speed) - 1.0f) * 100.0f;

	long_sign = (wheel_speed > forward_speed) ? -1.0f : 1.0f;
	wd->slip_ratio = CLAMP(fabsf(wd->slip_ratio), 0.0f, 100.0f);

	wd->friction_max = FUN_00501140(rb, cp, vertical_mass);
	lat_grip = wd->friction_max;
	if (wd->magic_grip_number > 0.0f)
		long_grip = (lat_grip / wd->magic_grip_number) * tyre->road_magic_grip_number;
	else
		long_grip = lat_grip;

	if (rb->en != NULL && rb->en->type == ENTITY_TYPE_CAR)
	{
		CAR_ENTITY *car_ent = (CAR_ENTITY *)rb->en->data;
		CAR_MODEL *car_model = (CAR_MODEL *)car_ent->data_c0;
		if (car_model != NULL && car_model->nitro > 0.0f)
		{
			long_grip *= 2.0f;
			lat_grip *= 1.25f;
			if (car_ent->control_type == 1)
				lat_grip *= 1.5f;
			else
				lat_grip *= 1.25f;
		}
	}

	blend_s = speed * 0.4f;
	blend_s = blend_s * blend_s;
	blend_s = blend_s * blend_s;
	blend = CLAMP(blend_s, 0.0f, 1.0f);

	cos_slip = vector_xyz_dot_product_function(&wd->world_friction_attitude.zv, &vel_dir);
	lat_sign = (vector_xyz_dot_product_function(&wd->world_friction_attitude.xv, &vel_dir) < 0.0f) ? -1.0f : 1.0f;
	cos_slip = CLAMP(fabsf(cos_slip), 0.0f, 1.0f);

	slip_angle_rad = (float)acos((double)cos_slip);
	raw_slip_angle = slip_angle_rad * lat_sign;
	slip_ratio_val = wd->slip_ratio;
	raw_slip_ratio = long_sign * slip_ratio_val;

	long_comb = FUN_00501330(slip_ratio_val, slip_angle_rad, tyre);
	lat_comb = FUN_005014c0(slip_ratio_val, slip_angle_rad, tyre);

	dyn_force.x = lat_comb * lat_sign * lat_grip;
	dyn_force.y = 0.0f;
	dyn_force.z = long_comb * long_sign * long_grip;
	dyn_force.w = 0.0f;

	if ((double)fabsf(wd->rpm) > 60.0 && setup->relaxation_length != 0.0f)
	{
		float prev_lat = wd->dynamic_actual_applied_force.x;
		float alpha = fabsf(wd->delta_wheel_angle * 0.159154937f * setup->relaxation_length);
		if (fabsf(dyn_force.x) < fabsf(prev_lat))
			alpha *= 5.0f;
		if (alpha > 1.0f)
			alpha = 1.0f;
		prev_lat += (dyn_force.x - prev_lat) * alpha;
		wd->dynamic_actual_applied_force.x = prev_lat;
		dyn_force.x = prev_lat;
	}
	else
	{
		wd->dynamic_actual_applied_force.x = applied_force.x;
	}

	if (blend < 1.0f)
	{
		float static_long_mag = fabsf(wheel_speed - forward_speed) * data_5948ac * rb->mass;
		float static_lat_f;

		static_slip_ratio = wd->slip_ratio;
		static_raw_slip_ratio = long_sign * static_slip_ratio;
		static_raw_slip_angle = 0.0f;
		static_slip_angle = 0.0f;
		static_lat_comb = 0.0f;

		static_long_comb = FUN_00501330(static_slip_ratio, 0.0f, tyre);
		static_lat_f = vector_xyz_dot_product_function(&point_vel, &wd->world_friction_attitude.xv) * data_5948ac * rb->mass * 0.25f;

		static_force.x = static_lat_f;
		static_force.y = 0.0f;
		static_force.z = static_long_comb * long_sign * static_long_mag;
		static_force.w = 0.0f;
		static_dyn_force.x = static_lat_f;
	}

	wd->x_fmax = FUN_005014c0(wd->slip_ratio, 0.2443461f, tyre) * lat_grip; /* 0x3e7a35dd (~14 deg) */
	wd->z_fmax = FUN_00501330(14.0f, slip_angle_rad, tyre) * long_grip;

	if (blend >= 1.0f)
	{
		applied_force = dyn_force;
		wd->actual_applied_force = wd->dynamic_actual_applied_force;
		wd->lateral_wheel_slip_angle = lat_comb;
		wd->longitudinal_wheel_slip_ratio = long_comb;
		wd->raw_slip_angle = raw_slip_angle;
		wd->slip_angle = slip_angle_rad;
		wd->slip_ratio = slip_ratio_val;
		wd->raw_slip_ratio = raw_slip_ratio;
	}
	else
	{
		vector_xyzw_interpolate_function(&applied_force, &static_force, &dyn_force, blend);
		vector_xyzw_interpolate_function(&wd->actual_applied_force, &static_dyn_force, &wd->dynamic_actual_applied_force, blend);
		wd->lateral_wheel_slip_angle = static_lat_comb + (lat_comb - static_lat_comb) * blend;
		wd->longitudinal_wheel_slip_ratio = static_long_comb + (long_comb - static_long_comb) * blend;
		wd->raw_slip_angle = static_raw_slip_angle + (raw_slip_angle - static_raw_slip_angle) * blend;
		wd->slip_angle = static_slip_angle + (slip_angle_rad - static_slip_angle) * blend;
		wd->slip_ratio = static_slip_ratio + (slip_ratio_val - static_slip_ratio) * blend;
		wd->raw_slip_ratio = static_raw_slip_ratio + (raw_slip_ratio - static_raw_slip_ratio) * blend;
	}

	multiply_3d_matrix_vector(&wd->friction_vector, &wd->world_friction_attitude, &applied_force);

	rpm_blend = CLAMP(fabsf(wd->rpm) * (1.0f / 300.0f), 0.0f, 1.0f);
	lat_limit = MIN(lat_grip, fabsf(vector_xyz_dot_product_function(&wd->world_friction_attitude.xv, &point_vel) * vertical_mass * data_5948ac));
	long_limit = MIN(long_grip, fabsf((wheel_speed - forward_speed) * vertical_mass * data_5948ac));
	actual_z_limit = MIN(long_limit, fabsf((wheel_speed - forward_speed) * tyre->mass * data_5948ac) * (rpm_blend * 2.0f + 1.0f) * tyre->radius);

	applied_force.x = CLAMP(applied_force.x, -lat_limit, lat_limit);
	applied_force.y = 0.0f;
	applied_force.z = CLAMP(applied_force.z, -long_limit, long_limit);
	applied_force.w = 0.0f;

	z_clamped = CLAMP(applied_force.z, -actual_z_limit, actual_z_limit);
	wd->actual_applied_force.z = z_clamped + (applied_force.z - z_clamped) * rpm_blend;

	multiply_3d_matrix_vector(&world_force, &wd->world_friction_attitude, &applied_force);

	y_lift = s_tyre_cog_y_factor * rb->centre_of_gravity.y;
	side_sign = (cp->position[0].x < 0.0f) ? -1.0f : 1.0f;
	speed_frac = CLAMP(fabsf(car->speed) / s_tyre_lever_speed_ref, 0.0f, 1.0f);
	y_lift *= speed_frac;
	x_shift = (tyre->radius * 0.5f * side_sign) * speed_frac;

	apply_pt.x = cp->world_position.x + rb->attitude->yv.x * y_lift - rb->attitude->xv.x * x_shift;
	apply_pt.y = cp->world_position.y + rb->attitude->yv.y * y_lift - rb->attitude->xv.y * x_shift;
	apply_pt.z = cp->world_position.z + rb->attitude->yv.z * y_lift - rb->attitude->xv.z * x_shift;
	apply_pt.w = cp->world_position.w + rb->attitude->yv.w * y_lift - rb->attitude->xv.w * x_shift;

	func_4fe5c0(&apply_pt, &world_force, -1.0f, cp->force_type, rb);
}

/* =========================================================================
 * Suspension spring/damper evaluation (0x500c00)
 * ========================================================================= */

// FUNCTION: 0x500c00
static void FUN_00500c00(RIGID_BODY *rb, int depth, float dt)
{
	DATABASE_SETUP *setup = car_states[rb->id].setup;
	float inv_dt = 1.0f / dt;
	int w;

	for (w = 0; w < NUM_WHEELS; w++)
	{
		COLLISION_POINT *cp = &rb->collision_points[w];
		WHEEL_DATA *wd = cp->wheel_data;
		DATABASE_TYRE *tyre = g_physics_car_aux[rb->id].tyres[w];
		int axle = (w >= 2) ? 2 : 1;
		float susp_moe = ((float *)&setup->suspension_moe)[axle];
		float susp_damp = ((float *)&setup->suspension_damping)[axle];
		float susp_nat = ((float *)&setup->suspension_natural_length)[axle];
		float susp_nat_recip = ((float *)&setup->suspension_natural_length_reciprocal)[axle];
		float prev_ext = wd->spring_extension[depth];
		float diff_y = wd->original_position.y - cp->position[depth].y;

		wd->spring_extension[depth] = diff_y - susp_nat;
		wd->delta_extension = prev_ext - wd->spring_extension[depth];
		wd->spring_tension[depth] = -(susp_moe * wd->spring_extension[depth]) * susp_nat_recip;

		if (cp->terrain_collision == 0)
		{
			wd->spring_tension[depth] += tyre->mass * s_gravity * rb->attitude->yv.y;
		}
		wd->spring_damping[depth] = wd->delta_extension * inv_dt * susp_damp;
	}
}

/* =========================================================================
 * Mass, COG, and inertia tensor computation (0x500dd0)
 * ========================================================================= */

// FUNCTION: 0x500dd0
void func_500dd0(RIGID_BODY *rb, intptr_t point_mass_arg, ENTITY *en)
{
	VIEWPOINT att;
	VIEWPOINT inertia;
	CAR_STATE *car = CAR_STATE_PTR(rb->id);
	PHYSICS_POINT_MASS *pm;
	DATABASE_MATERIAL *mat = (rb->id >= 0 && rb->id < MAX_PHYSICS_OBJECTS) ? g_physics_car_aux[rb->id].material : NULL;
	VECTOR cog_sum = { 0.0f, 0.0f, 0.0f, 0.0f };
	float inv_mass;
	int d;

	(void)en;

	/* Resolve 64-bit point_mass_list safely whether called with a real pointer or model.c's 32-bit slot handle */
	if (point_mass_arg >= 1 && point_mass_arg <= MAX_PHYSICS_OBJECTS)
		pm = g_physics_car_aux[point_mass_arg - 1].point_mass_list;
	else
		pm = (PHYSICS_POINT_MASS *)point_mass_arg;

	if (rb->type == 5)
	{
		BODY_DATA *bd = (BODY_DATA *)rb->body_data;
		copy_matrix(&att, &bd->attitude[0]);
		copy_matrix(&inertia, &bd->body_inertia_tensor);
	}
	else
	{
		SIMPLE_BODY_DATA *sbd = (SIMPLE_BODY_DATA *)rb->body_data;
		copy_matrix(&att, &sbd->attitude);
		copy_matrix(&inertia, &sbd->body_inertia_tensor);
	}

	set_zero_matrix(&inertia);
	rb->mass = 0.0f;

	while (pm != NULL)
	{
		VECTOR p;
		float m;
		float x2, y2, z2, xy, xz, yz;
		float ms, neg_ms;

		p.x = pm->position.x * rb->body_data_scaling_vector.x;
		p.y = pm->position.y * rb->body_data_scaling_vector.y;
		p.z = pm->position.z * rb->body_data_scaling_vector.z;
		p.w = pm->position.w * rb->body_data_scaling_vector.w;
		m = pm->mass * rb->body_data_scaling_vector.w;

		if (mat != NULL)
			m *= mat->mass_scaling_factor;

		if (pm->type == 1 && car != NULL && car->setup != NULL)
		{
			m = car->setup->mass.mass;
			p.x = car->setup->mass.position[0];
			p.y = car->setup->mass.position[1];
			p.z = car->setup->mass.position[2];
			p.w = car->setup->mass.position[3];
		}

		if (car != NULL && car->body != NULL)
			m *= car->body->mass_scaling_factor;

		x2 = p.x * p.x;
		y2 = p.y * p.y;
		z2 = p.z * p.z;
		xy = p.x * p.y;
		xz = p.x * p.z;
		yz = p.y * p.z;

		ms = s_inertia_scale * m;
		neg_ms = -ms;

		inertia.xv.x += (y2 + z2) * ms;
		inertia.xv.y += xy * neg_ms;
		inertia.xv.z += xz * neg_ms;

		inertia.yv.x += xy * neg_ms;
		inertia.yv.y += (x2 + z2) * ms;
		inertia.yv.z += yz * neg_ms;

		inertia.zv.x += xz * neg_ms;
		inertia.zv.y += yz * neg_ms;
		inertia.zv.z += (x2 + y2) * ms;

		cog_sum.x += m * p.x;
		cog_sum.y += m * p.y;
		cog_sum.z += m * p.z;
		rb->mass += m;

		pm = pm->next;
	}

	inv_mass = (rb->mass > 1e-6f) ? (1.0f / rb->mass) : 0.0f;
	rb->inverse_mass = inv_mass;
	rb->centre_of_gravity.x = cog_sum.x * inv_mass;
	rb->centre_of_gravity.y = cog_sum.y * inv_mass;
	rb->centre_of_gravity.z = cog_sum.z * inv_mass;
	rb->centre_of_gravity.w = 0.0f;
	multiply_3d_matrix_vector(&rb->world_centre_of_gravity, &att, &rb->centre_of_gravity);

	if (rb->type == 5)
	{
		BODY_DATA *bd = (BODY_DATA *)rb->body_data;
		copy_matrix(&bd->body_inertia_tensor, &inertia);
		get_3d_inverse_matrix(&bd->inverse_body_inertia_tensor, &inertia);
		for (d = 0; d < NUM_DEPTHS; d++)
		{
			FUN_004ffb80(rb, d, 0, &bd->attitude[d]);
		}
	}
	else
	{
		SIMPLE_BODY_DATA *sbd = (SIMPLE_BODY_DATA *)rb->body_data;
		copy_matrix(&sbd->body_inertia_tensor, &inertia);
		get_3d_inverse_matrix(&sbd->inverse_body_inertia_tensor, &inertia);
		FUN_004ffb80(rb, 0, 0, &att);
	}

	log_printf(PHYSICS_LOG_FILE, "%s MASS: total %f, COG [%f, %f, %f]",
		rb->name, (double)rb->mass,
		(double)rb->centre_of_gravity.x, (double)rb->centre_of_gravity.y, (double)rb->centre_of_gravity.z);
}

/* =========================================================================
 * Tyre grip & combined slip lookup tables (0x501140, 0x501330, 0x5014c0)
 * ========================================================================= */

// FUNCTION: 0x501140
static float FUN_00501140(RIGID_BODY *rb, COLLISION_POINT *cp, float vertical_mass)
{
	DATABASE_TYRE *tyre = g_physics_car_aux[rb->id].tyres[cp->id];
	SURFACE_STRUCT *surf = get_database_track_surface_info_data(cp->surface_type);
	WHEEL_DATA *wd = cp->wheel_data;
	/* NOTE: In upstream surface.h/db_track.c, field names `drag` (+0x10) and `friction` (+0x0c)
	 * are swapped relative to SURFACE.DAT tags: db_track.c reads :FRICTION into `surface->drag` (+0x10)
	 * and :DRAG into `surface->friction` (+0x0c). Retail fr3.exe @ 0x500f06 reads [eax + 0x10] (`surf->drag`). */
	float surf_fric = CLAMP(surf->drag, 0.0f, 1.0f);
	float patch_grip = calculate_tyre_patch_grip(tyre, wd->model_camber_angle);
	float patch_t = CLAMP(patch_grip / 0.1f, 0.0f, 1.0f);
	float patch_factor = (1.0f - patch_t) * 0.15f + (1.0f - 0.15f);
	float vload = func_501a10(get_tyre_vertical_load(tyre), vertical_mass * 0.01f, 9) * 100.0f;
	float base_force = vload * (patch_grip * 5.4f + 0.8f);
	float grip_factor = wd->magic_grip_number * cp->terrain_normal.y;
	float result;

	if (s_wetness_factor > 0.0f)
	{
		float wheel_lin_speed = fabsf(wd->rpm * (1.0f / 60.0f) * tyre->radius * TWO_PI);
		surf_fric -= (s_wetness_factor * surf_fric) * (wheel_lin_speed * 0.02f);
	}

	surf_fric *= patch_factor;
	wd->friction_value = surf_fric;
	result = base_force * grip_factor * surf_fric * track_wetness_scale;

	if (((CAR_ENTITY *)rb->en->data)->control_type == 1)
		result *= 1.25f;

	return result;
}

// FUNCTION: 0x501330
static float FUN_00501330(float slip_ratio, float slip_angle_rad, DATABASE_TYRE *tyre)
{
	LONGITUDINAL_ROW *table = get_tyre_longitudinal_combined_values(tyre);
	float deg = fabsf(slip_angle_rad) * RAD_TO_DEG;
	int row = 0;
	int col;
	float t_row, s, t_col;
	float v0, v1;

	while (row < 9 && table[row][0] < deg)
		row++;
	row = CLAMP(row - 1, 0, 7);

	t_row = (deg - table[row][0]) / (table[row + 1][0] - table[row][0]);
	s = slip_ratio * 0.1f;
	col = CLAMP((int)s, 0, 8);
	t_col = CLAMP(s - (float)col, 0.0f, 1.0f);

	v0 = table[row][col + 1] + (table[row + 1][col + 1] - table[row][col + 1]) * t_row;
	v1 = table[row][col + 2] + (table[row + 1][col + 2] - table[row][col + 2]) * t_row;
	return v0 + (v1 - v0) * t_col;
}

// FUNCTION: 0x5014c0
static float FUN_005014c0(float slip_ratio, float slip_angle_rad, DATABASE_TYRE *tyre)
{
	LATERAL_ROW *table = get_tyre_lateral_combined_values(tyre);
	float deg = fabsf(slip_angle_rad) * RAD_TO_DEG;
	int row = 0;
	int col;
	float t_row, s, t_col;
	float v0, v1;

	while (row < 10 && table[row][0] < deg)
		row++;
	row = CLAMP(row - 1, 0, 8);

	t_row = (deg - table[row][0]) / (table[row + 1][0] - table[row][0]);
	s = (float)((double)slip_ratio * 0.19);
	col = CLAMP((int)s, 0, 18);
	t_col = CLAMP(s - (float)col, 0.0f, 1.0f);

	v0 = table[row][col + 1] + (table[row + 1][col + 1] - table[row][col + 1]) * t_row;
	v1 = table[row][col + 2] + (table[row + 1][col + 2] - table[row][col + 2]) * t_row;
	return v0 + (v1 - v0) * t_col;
}

/* =========================================================================
 * Energy, spatial bucketing, activation, and small utilities (0x501650..0x501a10)
 * ========================================================================= */

// FUNCTION: 0x501650
static float FUN_00501650(RIGID_BODY *rb)
{
	SIMPLE_BODY_DATA *sbd = (SIMPLE_BODY_DATA *)rb->body_data;
	VECTOR inv_i_w;
	float rot_e, lin_e, pot_e;
	float min_height = FLT_MAX;
	int i;

	multiply_3d_matrix_vector(&inv_i_w, &sbd->inverse_body_inertia_tensor, &sbd->angular_velocity);
	rot_e = vector_xyz_magnitude(&inv_i_w) * 0.5f;
	lin_e = vector_xyz_magnitude(&sbd->velocity_cm) * (rb->mass * 0.5f);

	for (i = 0; i < rb->number_of_collision_points; i++)
	{
		COLLISION_POINT *cp = &rb->collision_points[i];
		if (cp->do_terrain_check != 0)
		{
			float h = (cp->world_position.y + sbd->position_cm.y) - cp->terrain_elevation_point.y;
			if (h < min_height)
				min_height = h;
		}
	}

	pot_e = rb->mass * min_height * 9.81f;
	if (pot_e < 0.0f)
		pot_e = 0.0f;

	return rot_e + lin_e + pot_e;
}

// FUNCTION: 0x501790
static int FUN_00501790(RIGID_BODY *rb)
{
	CAR_STATE *car = CAR_STATE_PTR(rb->id);
	float interp = (car != NULL) ? car->interpolant : 0.0f;
	int bucket = (int)(fabsf(interp) * 10.0f);
	return CLAMP(bucket, 0, NUM_ACTIVE_LISTS - 1);
}

// FUNCTION: 0x5017f0
static void FUN_005017f0(RIGID_BODY *rb, LINKED_LIST_ELEMENT *elem)
{
	CAR_STATE *car = CAR_STATE_PTR(rb->id);
	int new_bucket = FUN_00501790(rb);

	if (car != NULL && new_bucket != car->bucket)
	{
		remove_linked_list_element_from_linked_list(elem);
		insert_linked_list_element_into_linked_list(elem, s_active_rigid_body_lists[new_bucket], NULL);
		car->bucket = new_bucket;
	}
}

// FUNCTION: 0x501850
static void FUN_00501850(int state)
{
	s_physics_system_state = state;
}

// FUNCTION: 0x501860
int func_501860(void)
{
	return s_physics_system_state;
}

// FUNCTION: 0x501870
void func_501870(RIGID_BODY *rb, int active)
{
	CAR_STATE *car = CAR_STATE_PTR(rb->id);
	int bucket = (car != NULL) ? car->bucket : 0;

	if (active != 0)
	{
		if (rb->active_flag == 0)
		{
			LINKED_LIST_ELEMENT *elem = get_linked_list_element_from_data(s_dead_rigid_bodies, rb);
			if (elem != NULL)
			{
				remove_linked_list_element_from_linked_list(elem);
				insert_linked_list_element_into_linked_list(elem, s_active_rigid_body_lists[bucket], NULL);
			}
		}
		rb->active_flag = (unsigned char)active;
	}
	else
	{
		if (rb->active_flag != 0)
		{
			LINKED_LIST_ELEMENT *elem = get_linked_list_element_from_data(s_active_rigid_body_lists[bucket], rb);
			if (elem != NULL)
			{
				remove_linked_list_element_from_linked_list(elem);
				insert_linked_list_element_into_linked_list(elem, s_dead_rigid_bodies, NULL);
			}
		}
		rb->active_flag = (unsigned char)active;
	}
}

// FUNCTION: 0x501920
void func_501920(RIGID_BODY *rb, int enabled)
{
	rb->data_3 = (char)enabled;
}

// FUNCTION: 0x501930
void func_501930(float delta_time)
{
	data_5948a4 = delta_time / s_time_scale_divisor;
	if (data_5948a4 != 0.0f)
		data_5948ac = 1.0f / data_5948a4;
	else
		data_5948ac = FLT_MAX;
}

// FUNCTION: 0x501970
static void FUN_00501970(float gravity)
{
	s_gravity = gravity;
	s_inv_gravity = 1.0f / gravity;
}

// FUNCTION: 0x501990
static void FUN_00501990(int id, int value)
{
	car_states[id].slot_in_use = (unsigned char)value;
}

// FUNCTION: 0x5019a0
int FUN_005019a0(int id)
{
	return (int)car_states[id].slot_in_use;
}

// FUNCTION: 0x5019c0
LINKED_LIST *func_5019c0(int bucket)
{
	return s_active_rigid_body_lists[bucket];
}

// FUNCTION: 0x5019d0
void func_5019d0(int paused)
{
	s_physics_paused = paused;
}

// FUNCTION: 0x5019e0
int func_5019e0(void)
{
	return s_physics_paused;
}

// FUNCTION: 0x5019f0
int func_5019f0(void)
{
	return s_physics_frame_count;
}

// FUNCTION: 0x501a00
void func_501a00(int frame)
{
	s_physics_frame_count = frame;
}

// FUNCTION: 0x501a10
float func_501a10(float *array, float index, int last)
{
	int idx = (int)index;
	float frac;

	if (idx < 0)
		idx = 0;
	else if (idx > last - 1)
		idx = last - 1;

	frac = CLAMP(index - (float)idx, 0.0f, 1.0f);
	return array[idx] + (array[idx + 1] - array[idx]) * frac;
}
