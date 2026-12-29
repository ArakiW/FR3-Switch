/*
 * \modules5\track\trackld.c — Track 3D database loader, sector grid, lighting,
 * environment config, camera flashes, animated textures, light flares, and leaf areas.
 *
 * Clean, LP64-safe C11 decompilation for Nintendo Switch (AArch64) from
 * docs/disasm/135_trackld.asm (Dec20 range 0x0045e810..0x004632fe).
 */

#include <ctype.h>
#include <float.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <3dcamera.h>
#include <debug.h>
#include <matrix.h>
#include <memalloc.h>
#include <mfile.h>
#include <obj3d.h>
#include <random.h>
#include <rgb.h>
#include <safemem.h>
#include <safestr.h>
#include <textlist.h>
#include <trackdb.h>
#include <vector.h>

#define TRACK_LD_FILE_PATH "\\modules5\\track\\trackld.c"
#define TRACK_HUGE_OBJECT_LOD_THRESHOLD 768.0f
#define TRACK_DETAIL_MAX_VIEW_DISTANCE 200.0f
#define TRACK_DEFAULT_SECTOR_SIZE 64.0f

#define TRACK_OUTSIDE_XMIN 1
#define TRACK_OUTSIDE_ZMIN 2
#define TRACK_OUTSIDE_XMAX 4
#define TRACK_OUTSIDE_ZMAX 8

#define TRACK_RANDOM_NUMBER() \
	(random_number_seed = random_number_seed * 1103515245 + 12345, (random_number_seed >> 16) & 0x7fff)

#ifndef FLOAT_COLOUR_DEFINED
#define FLOAT_COLOUR_DEFINED
typedef struct
{
	float r;
	float g;
	float b;
	float a;
} FLOAT_COLOUR;
#endif

/* Exact layout of boundary lines returned by get_object_3d_boundary_lines (mo_updt.c). */
struct TRACK_BOUNDARY_LINE
{
	int unknown_0;
	float x;
	float z;
	float direction_x;
	float direction_z;
	float length;
	float unknown_18;
};

typedef struct
{
	float xmin;
	float xmax;
	float ymin;
	float ymax;
	float zmin;
	float zmax;
} LD_OBJECT_3D_BOUNDS;

/*
 * Canonical LP64 layouts of OBJECT_3D_SCENE (0x98), OBJECT_3D_DATABASE (0x180),
 * and SCENE_LIGHT (0x5c) matching tools/lp64_unify.py, 3dconstr.c, and 3dobjid.c.
 * Note: include/trackdb.h's TRACK_OBJECT_3D_DATABASE is un-unified on LP64, so
 * all scene/database accesses inside this loader go through these verified structs.
 */
typedef struct
{
	object_3d_id_number id;
	int index;
} LD_SCENE_CAMERA_INDEX;
_Static_assert(sizeof(LD_SCENE_CAMERA_INDEX) == 8, "LP64 sizeof mismatch: LD_SCENE_CAMERA_INDEX");

typedef struct
{
	int number_of_flashes;
	float *positions; /* 3 floats (x, y, z) per flash */
} LD_CAMERA_FLASH_DATA;

typedef struct
{
	VECTOR position;          /* 0x00 */
	VECTOR direction;         /* 0x10 */
	VECTOR world_position;    /* 0x20 */
	FLOAT_COLOUR diffuse;     /* 0x30 */
	FLOAT_COLOUR ambient;     /* 0x40 */
	float squared_range;      /* 0x50 */
	unsigned int light_index; /* 0x54 */
	int coverage_mesh;        /* 0x58 */
} LD_SCENE_LIGHT;
_Static_assert(sizeof(LD_SCENE_LIGHT) == 0x5c, "LP64 sizeof mismatch: LD_SCENE_LIGHT");

typedef struct
{
	object_3d_id_number geometry_id;         /* 0x00 */
	short shadow_geometry;                   /* 0x04 */
	short collision_geometry;                /* 0x06 */
	short number_of_placements;              /* 0x08 */
	short total_number_of_sub_objects;       /* 0x0a */
	short number_of_texture_transforms;      /* 0x0c */
	unsigned char number_of_texture_liveries;/* 0x0e */
	unsigned char number_of_keyframes;       /* 0x0f */
	unsigned char number_of_cameras;         /* 0x10 */
	unsigned char number_of_approximations;  /* 0x11 */
	unsigned char number_of_lod_thresholds;  /* 0x12 */
	char unknown_13[4];                      /* 0x13..0x16 */
	unsigned char number_of_lights : 6;      /* 0x17 */
	unsigned char has_boundary : 1;
	unsigned char no_hierarchy : 1;
	unsigned char number_of_locators;        /* 0x18 */
	char _lp64_pad_0[0x7];                   /* 0x19..0x1f */
	void *texture_liveries;                  /* 0x20 */
	void *texture_transformation_ids;        /* 0x28 */
	void *boundary;                          /* 0x30 */
	LD_CAMERA_FLASH_DATA *camera_flashes;    /* 0x38 */
	LD_SCENE_CAMERA_INDEX *cameras;          /* 0x40 */
	TRACK_OBJECT_PLACEMENT *placements;      /* 0x48 */
	void *sub_object_table;                  /* 0x50 */
	LD_SCENE_LIGHT *lights;                  /* 0x58 */
	int unknown_3c;                          /* 0x60 */
	void *locators_constr;                   /* 0x68 */
	void *locators_objid;                    /* 0x70 */
	float radius;                            /* 0x78 */
	int unknown_4c;                          /* 0x7c */
	float *lod_thresholds;                   /* 0x80 */
	void *sub_object_indices;                /* 0x88 */
	void *sub_objects;                       /* 0x90 */
} LD_OBJECT_3D_SCENE;
_Static_assert(offsetof(LD_OBJECT_3D_SCENE, number_of_placements) == 0x08, "LP64 offset mismatch: LD_OBJECT_3D_SCENE.number_of_placements");
_Static_assert(offsetof(LD_OBJECT_3D_SCENE, number_of_cameras) == 0x10, "LP64 offset mismatch: LD_OBJECT_3D_SCENE.number_of_cameras");
_Static_assert(offsetof(LD_OBJECT_3D_SCENE, camera_flashes) == 0x38, "LP64 offset mismatch: LD_OBJECT_3D_SCENE.camera_flashes");
_Static_assert(offsetof(LD_OBJECT_3D_SCENE, cameras) == 0x40, "LP64 offset mismatch: LD_OBJECT_3D_SCENE.cameras");
_Static_assert(offsetof(LD_OBJECT_3D_SCENE, placements) == 0x48, "LP64 offset mismatch: LD_OBJECT_3D_SCENE.placements");
_Static_assert(offsetof(LD_OBJECT_3D_SCENE, lights) == 0x58, "LP64 offset mismatch: LD_OBJECT_3D_SCENE.lights");
_Static_assert(offsetof(LD_OBJECT_3D_SCENE, radius) == 0x78, "LP64 offset mismatch: LD_OBJECT_3D_SCENE.radius");
_Static_assert(sizeof(LD_OBJECT_3D_SCENE) == 0x98, "LP64 sizeof mismatch: LD_OBJECT_3D_SCENE");

typedef struct
{
	int loaded;                              /* 0x00 */
	int id;                                  /* 0x04 */
	char _lp64_pad_0[0x18];                  /* 0x08..0x1f */
	LD_OBJECT_3D_SCENE *scenes;              /* 0x20 */
	void *geometries;                        /* 0x28 */
	OBJECT_3D_CAMERA *cameras;               /* 0x30 */
	TRACK_COVERAGE_MESH *coverage_meshes;    /* 0x38 */
	char _lp64_pad_1[0x160];                 /* 0x40..0x19f */
	TEXTURE **textures;                      /* 0x1a0 */
	char _lp64_tail_pad[0x38];               /* 0x1a8..0x1df */
} LD_OBJECT_3D_DATABASE;
_Static_assert(offsetof(LD_OBJECT_3D_DATABASE, scenes) == 0x20, "LP64 offset mismatch: LD_OBJECT_3D_DATABASE.scenes");
_Static_assert(offsetof(LD_OBJECT_3D_DATABASE, cameras) == 0x30, "LP64 offset mismatch: LD_OBJECT_3D_DATABASE.cameras");
_Static_assert(offsetof(LD_OBJECT_3D_DATABASE, coverage_meshes) == 0x38, "LP64 offset mismatch: LD_OBJECT_3D_DATABASE.coverage_meshes");
_Static_assert(offsetof(LD_OBJECT_3D_DATABASE, textures) == 0x1a0, "LP64 offset mismatch: LD_OBJECT_3D_DATABASE.textures");
_Static_assert(sizeof(LD_OBJECT_3D_DATABASE) == 0x1e0, "LP64 sizeof mismatch: LD_OBJECT_3D_DATABASE");

/* TRACK_SECTOR in build-switch/fr3_src/include/trackdb.h now includes trailing TRACK_LIGHT *lights at 0x68 (sizeof 0x70). */
_Static_assert(sizeof(TRACK_SECTOR) == 0x70, "LP64 sizeof mismatch: TRACK_SECTOR");
_Static_assert(offsetof(TRACK_SECTOR, lights) == 0x68, "LP64 offset mismatch: TRACK_SECTOR.lights");

/*
 * Sector objects with joints are linked in-place into track_data.timed_objects.
 * Verify exact LP64 compatibility between TRACK_SECTOR_OBJECT and TRACK_TIMED_OBJECT.
 */
_Static_assert(sizeof(TRACK_SECTOR_OBJECT) == sizeof(TRACK_TIMED_OBJECT),
	"LP64 sizeof mismatch between TRACK_SECTOR_OBJECT and TRACK_TIMED_OBJECT");
_Static_assert(offsetof(TRACK_SECTOR_OBJECT, instance) == offsetof(TRACK_TIMED_OBJECT, instance),
	"LP64 offset mismatch: instance");
_Static_assert(offsetof(TRACK_SECTOR_OBJECT, time) == offsetof(TRACK_TIMED_OBJECT, time),
	"LP64 offset mismatch: time");

/* External functions from other modules (signatures verified against fr3_src). */
extern void reset_texture_list(TEXTURE_LIST *list);
extern void add_texture_to_texture_list(TEXTURE_LIST *list, TEXTURE *texture);
extern int get_texture_in_texture_list(TEXTURE_LIST *list, TEXTURE *texture);
extern int func_4144f0(void);
extern int infinite_line_line_2d_intercept(VECTOR p1, VECTOR p2, VECTOR q1, VECTOR q2,
	VECTOR *intercept_point, float *t, float *s);
extern int func_434510(object_3d_id_number scene_id);
extern float func_434530(object_3d_id_number scene_id);
extern void func_434670(TRACK_OBJECT_INSTANCE *instance, float time);
extern TRACK_OBJECT_INSTANCE *construct_3d_object_using_memory(object_3d_id_number scene_id, char *memory, int *memory_size_used);
extern LD_SCENE_LIGHT *get_3d_scene_light(object_3d_id_number scene_id, unsigned int light_id, int light_depth);
extern float get_object_3d_maximum_lod_distance(object_3d_id_number scene_id);
extern LD_OBJECT_3D_DATABASE *func_438680(object_3d_id_number id);
extern LD_OBJECT_3D_SCENE *func_4386b0(object_3d_id_number id);
extern char *get_object_3d_name_from_id(object_3d_id_number id);
extern char *get_object_3d_camera_name_from_id(object_3d_id_number camera_id);
extern object_3d_id_number get_object_3d_light_id_from_name(object_3d_id_number id, char *name);
extern int get_object_3d_number_of_boundary_lines(object_3d_id_number id);
extern TRACK_BOUNDARY_LINE *get_object_3d_boundary_lines(object_3d_id_number id);
extern LD_OBJECT_3D_BOUNDS *get_object_3d_bounding_box(object_3d_id_number id);
extern void build_track_sector_quadtree(TRACK_SECTOR *sector);
extern void destroy_track_sector_quadtree(TRACK_SECTOR *sector);
extern void reset_3d_ground_elevation_system(void);
extern void find_track_particle_effects(void);
extern void destroy_track_particle_emitters(void);
extern void create_track_particle_emitters(void);
extern void set_snow_density(float density);
extern void initialise_leaf_areas(int number);
extern void deinitialise_leaf_areas(void);
extern void reset_leaf_area(int area);
extern void set_leaf_area(int area, VECTOR *position, VECTOR *width, VECTOR *height, VECTOR *length);
extern void set_number_of_leaf_areas(int number);
extern void fr3_switch_log(const char *fmt, ...);

/* Forward declarations of functions implemented in this file. */
void set_track_particle_effects_enabled(int enabled);
void func_45e840(char *track_name, int single_player);
void func_461960(void);
void func_4619d0(void);
void initialise_track_light_areas(void);
int is_light_triangle_in_sector(int or_outcode, float *xs, float *zs, float xmin, float zmin, float xmax, float zmax);
void initialise_track_lighting_conditions(void);
void initialise_track_environment_configuration(char *track_name);
void initialise_track_camera_flashes(TRACK_OBJECT_3D_SCENE *base_scene);
void initialise_track_objects_texture_transforms(void);
void initialise_track_animated_textures(void);
void initialise_track_light_flares(void);
void initialise_track_leaf_areas(void);

/* Strong global owned by trackld.c (Oct06 0x58fd20). */
int track_particle_effects_enabled = 1;

/*
 * LP64-safe file-scope storage for pointers/floats that trackdb.h declares as int
 * (number_of_timed_objects = light_areas_memory, data_174 = light_flares_scene,
 * data_178 = falling_leaves_scene, data_244 = snow_density) and extended sector array.
 */
static TRACK_LIGHT_AREA *track_light_areas_memory = NULL;
static LD_OBJECT_3D_SCENE *track_light_flares_scene = NULL;
static LD_OBJECT_3D_SCENE *track_falling_leaves_scene = NULL;
static float track_snow_density = 0.0f;

static size_t align16_size(size_t n)
{
	return (n + 15u) & ~(size_t)15u;
}

static char *align16_ptr(char *p)
{
	return (char *)(((uintptr_t)p + (uintptr_t)15u) & ~(uintptr_t)15u);
}

static int compute_rect_outcode(float x, float z, float xmin, float zmin, float xmax, float zmax)
{
	int code = 0;

	if (x < xmin)
		code |= TRACK_OUTSIDE_XMIN;
	if (x > xmax)
		code |= TRACK_OUTSIDE_XMAX;
	if (z < zmin)
		code |= TRACK_OUTSIDE_ZMIN;
	if (z > zmax)
		code |= TRACK_OUTSIDE_ZMAX;
	return code;
}

/* Dec20: 0x0045e810 */
void set_track_particle_effects_enabled(int enabled)
{
	track_particle_effects_enabled = enabled;
}

/* Dec20: 0x0045e840 */
void func_45e840(char *track_name, int single_player)
{
	char filename[256];
	LD_OBJECT_3D_SCENE *base_scene;
	LD_OBJECT_3D_SCENE *reflection_scene;
	LD_OBJECT_3D_SCENE *objects_scene;
	LD_OBJECT_3D_SCENE *animations_scene;
	float xmin = 0.0f;
	float xmax = 0.0f;
	float zmin = 0.0f;
	float zmax = 0.0f;
	int i;
	int x;
	int z;
	int size_used;

	reset_3d_ground_elevation_system();
	func_4619d0();

	if (!track_name)
	{
		set_error_location(TRACK_LD_FILE_PATH, 0x89, 0);
		error_printf("TRACKINI: Load Track called with NULL Track Parameter");
		return;
	}

	safe_strcpy(track_data.track_name, sizeof(track_data.track_name), track_name);
	track_data.data_100 = single_player;

	safe_sprintf(filename, sizeof(filename), "%s\\%s", get_track_base_directory(), track_name);
	track_data.database_id = func_438740(track_data.database_memory_pool, filename);
	track_data.horizon_id = get_object_3d_id_from_name(track_data.database_id, "SKYDOME");
	track_data.mini_horizon_id = get_object_3d_id_from_name(track_data.database_id, "MINI_SKYDOME");

	safe_sprintf(filename, sizeof(filename), "%s_CUT_UP", track_name);
	track_data.base_id = get_object_3d_id_from_name(track_data.database_id, filename);
	if (!OBJECT_3D_ID_VALID(track_data.base_id))
	{
		set_error_location(TRACK_LD_FILE_PATH, 0xb0, 0);
		error_printf("Track %s does not have the correct track name in the export", track_name);
	}

	base_scene = func_4386b0(track_data.base_id);
	track_data.base_scene = (TRACK_OBJECT_3D_SCENE *)base_scene;

	/* Build track occluders from base scene boundary lines. */
	if (base_scene)
	{
		int num_occluders = get_object_3d_number_of_boundary_lines(track_data.base_id);
		TRACK_BOUNDARY_LINE *lines = get_object_3d_boundary_lines(track_data.base_id);

		if (num_occluders > MAXIMUM_NUMBER_OF_TRACK_OCCLUDERS)
			num_occluders = MAXIMUM_NUMBER_OF_TRACK_OCCLUDERS;
		track_occlusion_info.number_of_occluders = num_occluders;

		for (i = 0; i < num_occluders; i++)
		{
			TRACK_OCCLUDER *occ = &track_occlusion_info.occluders[i];
			VECTOR dir;
			VECTOR up;
			float half_len;

			occ->point1.x = lines[i].x;
			occ->point1.y = 0.0f;
			occ->point1.z = lines[i].z;
			occ->point1.w = 0.0f;

			occ->point2.x = lines[i].x + lines[i].direction_x * lines[i].length;
			occ->point2.y = 0.0f;
			occ->point2.z = lines[i].z + lines[i].direction_z * lines[i].length;
			occ->point2.w = 0.0f;

			dir.x = lines[i].direction_x;
			dir.y = 0.0f;
			dir.z = lines[i].direction_z;
			dir.w = 0.0f;

			up.x = 0.0f;
			up.y = 1.0f;
			up.z = 0.0f;
			up.w = 0.0f;

			vector_xyz_cross_product_function(&occ->normal, &dir, &up);
			vector_xyz_normalise_function(&occ->normal, &occ->normal);
			occ->normal_dot_point1 = vector_xyz_dot_product_function(&occ->point1, &occ->normal);
			half_len = vector_xyz_range(&occ->point1, &occ->point2) * 0.5f;
			memcpy(&occ->data_34, &half_len, sizeof(float));
		}
	}

	/* Reflection scene */
	safe_sprintf(filename, sizeof(filename), "%s_REFLECTION", track_name);
	reflection_scene = NULL;
	track_data.reflection_scene = NULL;
	track_data.reflection_id = get_object_3d_id_from_name(track_data.database_id, filename);
	if (OBJECT_3D_ID_VALID(track_data.reflection_id))
	{
		reflection_scene = func_4386b0(track_data.reflection_id);
		track_data.reflection_scene = (TRACK_OBJECT_3D_SCENE *)reflection_scene;
	}

	/* Compute track world XZ extents and sector size from base & reflection placements. */
	track_data.sector_size = TRACK_DEFAULT_SECTOR_SIZE;
	if (base_scene)
	{
		for (i = 0; i < base_scene->number_of_placements; i++)
		{
			TRACK_OBJECT_PLACEMENT *p = &base_scene->placements[i];

			if (i == 0)
			{
				xmin = p->x;
				xmax = p->x;
				zmin = p->z;
				zmax = p->z;
			}
			(void)get_object_3d_bounding_box(p->object);
			if (p->y != 0.0f)
				track_data.sector_size = p->y;
			if (p->x < xmin)
				xmin = p->x;
			if (p->x > xmax)
				xmax = p->x;
			if (p->z < zmin)
				zmin = p->z;
			if (p->z > zmax)
				zmax = p->z;
		}
	}
	if (reflection_scene)
	{
		for (i = 0; i < reflection_scene->number_of_placements; i++)
		{
			TRACK_OBJECT_PLACEMENT *p = &reflection_scene->placements[i];

			if (p->x < xmin)
				xmin = p->x;
			if (p->x > xmax)
				xmax = p->x;
			if (p->z < zmin)
				zmin = p->z;
			if (p->z > zmax)
				zmax = p->z;
		}
	}

	track_data.sector_grid_width = (int)((xmax - xmin) / track_data.sector_size) + 1;
	track_data.sector_grid_height = (int)((zmax - zmin) / track_data.sector_size) + 1;
	track_data.sector_position_x = xmin - track_data.sector_size * 0.5f;
	track_data.sector_position_z = zmin - track_data.sector_size * 0.5f;
	track_data.number_of_sectors = track_data.sector_grid_width * track_data.sector_grid_height;

	/* Look up auxiliary scenes */
	safe_sprintf(filename, sizeof(filename), "%s_OBJECTS", track_name);
	objects_scene = NULL;
	track_data.objects_scene = NULL;
	track_data.objects_id = get_object_3d_id_from_name(track_data.database_id, filename);
	if (OBJECT_3D_ID_VALID(track_data.objects_id))
	{
		objects_scene = func_4386b0(track_data.objects_id);
		track_data.objects_scene = (TRACK_OBJECT_3D_SCENE *)objects_scene;
	}

	safe_sprintf(filename, sizeof(filename), "%s_ANIMATIONS", track_name);
	animations_scene = NULL;
	track_data.animations_scene = NULL;
	track_data.animations_id = get_object_3d_id_from_name(track_data.database_id, filename);
	if (OBJECT_3D_ID_VALID(track_data.animations_id))
	{
		animations_scene = func_4386b0(track_data.animations_id);
		track_data.animations_scene = (TRACK_OBJECT_3D_SCENE *)animations_scene;
	}

	safe_sprintf(filename, sizeof(filename), "%s_PARTICLES", track_name);
	track_data.particles.scene = NULL;
	{
		object_3d_id_number part_id = get_object_3d_id_from_name(track_data.database_id, filename);
		memcpy(&track_data.particles.id, &part_id, sizeof(object_3d_id_number));
		if (OBJECT_3D_ID_VALID(part_id))
			track_data.particles.scene = func_4386b0(part_id);
	}

	safe_sprintf(filename, sizeof(filename), "%s_LIGHT_FLARES", track_name);
	track_light_flares_scene = NULL;
	track_data.data_174 = 0;
	track_data.data_1d0 = get_object_3d_id_from_name(track_data.database_id, filename);
	if (OBJECT_3D_ID_VALID(track_data.data_1d0))
		track_light_flares_scene = func_4386b0(track_data.data_1d0);

	safe_sprintf(filename, sizeof(filename), "%s_FALLING_LEAVES", track_name);
	track_falling_leaves_scene = NULL;
	track_data.data_178 = 0;
	track_data.data_1d4 = get_object_3d_id_from_name(track_data.database_id, filename);
	if (OBJECT_3D_ID_VALID(track_data.data_1d4))
		track_falling_leaves_scene = func_4386b0(track_data.data_1d4);

	/* Measure memory required for base + reflection instances, sector grid, and sectors. */
	{
		size_t base_inst_bytes = 0;
		size_t row_ptrs_bytes;
		size_t grid_cells_bytes;
		size_t sectors_bytes;
		size_t header_bytes;
		size_t total_bytes;
		char *block;
		char *cursor;
		int sector_idx;

		if (base_scene)
		{
			for (i = 0; i < base_scene->number_of_placements; i++)
			{
				size_used = 0;
				construct_3d_object_using_memory(base_scene->placements[i].object, NULL, &size_used);
				base_inst_bytes += align16_size((size_t)size_used);
			}
		}
		if (reflection_scene)
		{
			for (i = 0; i < reflection_scene->number_of_placements; i++)
			{
				size_used = 0;
				construct_3d_object_using_memory(reflection_scene->placements[i].object, NULL, &size_used);
				base_inst_bytes += align16_size((size_t)size_used);
			}
		}

		row_ptrs_bytes = (size_t)track_data.sector_grid_height * sizeof(TRACK_SECTOR **);
		grid_cells_bytes = (size_t)track_data.sector_grid_height * (size_t)track_data.sector_grid_width * sizeof(TRACK_SECTOR *);
		sectors_bytes = (size_t)track_data.number_of_sectors * sizeof(TRACK_SECTOR);
		header_bytes = align16_size(align16_size(row_ptrs_bytes + grid_cells_bytes) + sectors_bytes);
		total_bytes = header_bytes + base_inst_bytes + 32u;

		block = (char *)safe_malloc_aligned_memory(track_data.instance_memory_pool, (int)total_bytes, 16);
		track_data.sector_grid = (TRACK_SECTOR ***)block;
		cursor = block + row_ptrs_bytes;

		for (z = 0; z < track_data.sector_grid_height; z++)
		{
			track_data.sector_grid[z] = (TRACK_SECTOR **)cursor;
			cursor += (size_t)track_data.sector_grid_width * sizeof(TRACK_SECTOR *);
		}

		cursor = align16_ptr(cursor);
		track_data.sectors = (track_data.number_of_sectors > 0) ? (TRACK_SECTOR *)cursor : NULL;
		cursor = align16_ptr(cursor + sectors_bytes);

		sector_idx = 0;
		for (z = 0; z < track_data.sector_grid_height; z++)
		{
			TRACK_SECTOR **row = track_data.sector_grid[z];

			for (x = 0; x < track_data.sector_grid_width; x++)
			{
				TRACK_SECTOR *sec = &track_data.sectors[sector_idx++];

				memset(sec, 0, sizeof(*sec));
				row[x] = sec;
			}
		}

		/* Place and construct base & reflection sector objects. */
		if (base_scene || reflection_scene)
		{
			if (base_scene)
			{
				for (i = 0; i < base_scene->number_of_placements; i++)
				{
					TRACK_OBJECT_PLACEMENT *p = &base_scene->placements[i];
					TRACK_SECTOR *sector = get_track_sector_from_position(p->x, p->z);
					uint32_t sub_bits = 0;

					memcpy(&sub_bits, &p->sub_object, sizeof(sub_bits));
					if (sector && (sub_bits & 0xffff0000u) == 0xffff0000u)
						sector->base_object = (TRACK_OBJECT_INSTANCE *)p;
				}
			}
			if (reflection_scene)
			{
				for (i = 0; i < reflection_scene->number_of_placements; i++)
				{
					TRACK_OBJECT_PLACEMENT *p = &reflection_scene->placements[i];
					TRACK_SECTOR *sector = get_track_sector_from_position(p->x, p->z);

					if (sector)
						sector->reflection_object = (TRACK_OBJECT_INSTANCE *)p;
				}
			}

			for (z = 0; z < track_data.sector_grid_height; z++)
			{
				for (x = 0; x < track_data.sector_grid_width; x++)
				{
					TRACK_SECTOR *sector = get_track_sector_from_sector_indices(x, z);

					if (sector->base_object)
					{
						TRACK_OBJECT_PLACEMENT *p = (TRACK_OBJECT_PLACEMENT *)sector->base_object;
						TRACK_OBJECT_INSTANCE *inst;

						size_used = 0;
						inst = construct_3d_object_using_memory(p->object, cursor, &size_used);
						sector->base_object = inst;
						cursor = align16_ptr(cursor + size_used);
						get_4d_transformation_matrix(&inst->vp, p->heading, 0.0f, 0.0f, p->x, 0.0f, p->z);
						build_track_sector_quadtree(sector);
					}
					if (sector->reflection_object)
					{
						TRACK_OBJECT_PLACEMENT *p = (TRACK_OBJECT_PLACEMENT *)sector->reflection_object;
						TRACK_OBJECT_INSTANCE *inst;

						size_used = 0;
						inst = construct_3d_object_using_memory(p->object, cursor, &size_used);
						sector->reflection_object = inst;
						cursor = align16_ptr(cursor + size_used);
						get_4d_transformation_matrix(&inst->vp, p->heading, 0.0f, 0.0f, p->x, 0.0f, p->z);
					}
				}
			}
		}
	}

	/* Load track side objects (normal, detail, huge, moveable) and animating objects. */
	track_data.number_of_detail_objects = 0;
	track_data.number_of_moveable_objects = 0;
	track_data.number_of_huge_objects = 0;

	if (objects_scene)
	{
		size_t huge_inst_bytes = 0;
		size_t moveable_inst_bytes = 0;
		size_t animating_inst_bytes = 0;
		size_t sector_inst_bytes = 0;
		size_t sector_arrays_bytes = 0;
		char *objects_cursor = NULL;
		char *huge_cursor = NULL;
		char *animating_cursor = NULL;
		char *moveable_cursor = NULL;
		float max_detail_dist = 0.0f;

		/* Pass 1: count objects and measure instance memory sizes. */
		for (i = 0; i < objects_scene->number_of_placements; i++)
		{
			TRACK_OBJECT_PLACEMENT *p = &objects_scene->placements[i];
			TRACK_SECTOR *sector;
			uint32_t sub_bits = 0;
			TRACK_OBJECT_TYPES obj_type;

			if ((p->data_8 & 1) && !track_data.data_100)
				continue;

			sector = get_track_sector_from_position(p->x, p->z);
			memcpy(&sub_bits, &p->sub_object, sizeof(sub_bits));
			obj_type = get_track_object_type(sub_bits >> 16);

			switch (obj_type)
			{
				case TRACK_OBJECT_TYPE_MOVEABLE:
				{
					int num_frags = get_track_object_number_of_fragments(p->object);
					int f;

					for (f = 0; f < num_frags; f++)
					{
						object_3d_id_number frag_obj = (num_frags == 1)
							? p->object
							: get_track_object_fragment(p->object, f)->object;

						size_used = 0;
						construct_3d_object_using_memory(frag_obj, NULL, &size_used);
						track_data.number_of_moveable_objects++;
						moveable_inst_bytes += align16_size((size_t)size_used);
					}
					break;
				}

				case TRACK_OBJECT_TYPE_DETAIL:
					if (sector)
					{
						size_used = 0;
						construct_3d_object_using_memory(p->object, NULL, &size_used);
						sector->number_of_shared_objects++;
						track_data.number_of_detail_objects++;
						sector_inst_bytes += align16_size((size_t)size_used);
					}
					else
					{
						set_error_location(TRACK_LD_FILE_PATH, 0x2ba, 0);
						error_printf(
							" ---- Artist error:\n\nTrack: %s\n\nTrack detailed proxy object has been placed outside the whole of the track\n\nObject name: %s\n\nPosition in Maya: %f, %f\n\nTrack bounds: X: %f to %f Z: %f to %f",
							track_name,
							get_object_3d_name_from_id(p->object),
							(double)(-p->x),
							(double)p->z,
							(double)track_data.sector_position_x,
							(double)(track_data.sector_position_x + (float)track_data.sector_grid_width * track_data.sector_size),
							(double)track_data.sector_position_z,
							(double)(track_data.sector_position_z + (float)track_data.sector_grid_height * track_data.sector_size));
					}
					break;

				case TRACK_OBJECT_TYPE_NORMAL:
				case TRACK_OBJECT_TYPE_4:
				case TRACK_OBJECT_TYPE_5:
				{
					float max_lod;

					size_used = 0;
					construct_3d_object_using_memory(p->object, NULL, &size_used);
					max_lod = get_object_3d_maximum_lod_distance(p->object);
					if (max_lod == 0.0f || max_lod > TRACK_HUGE_OBJECT_LOD_THRESHOLD)
					{
						track_data.number_of_huge_objects++;
						huge_inst_bytes += align16_size((size_t)size_used);
					}
					else if (sector)
					{
						sector->number_of_objects++;
						sector_inst_bytes += align16_size((size_t)size_used);
					}
					else
					{
						set_error_location(TRACK_LD_FILE_PATH, 0x2e8, 0);
						error_printf(
							" ---- Artist error:\n\nTrack: %s\n\nTrack side object has been placed outside the whole of the track\n\nObject name: %s\n\nPosition in Maya: %f, %f\n\nTrack bounds: X: %f to %f, Z: %f to %f",
							track_name,
							get_object_3d_name_from_id(p->object),
							(double)(-p->x),
							(double)p->z,
							(double)track_data.sector_position_x,
							(double)(track_data.sector_position_x + (float)track_data.sector_grid_width * track_data.sector_size),
							(double)track_data.sector_position_z,
							(double)(track_data.sector_position_z + (float)track_data.sector_grid_height * track_data.sector_size));
						sector_inst_bytes += align16_size((size_t)size_used);
					}
					break;
				}

				default:
					set_error_location(TRACK_LD_FILE_PATH, 0x2ff, 0);
					error_printf("Unknown type of track side object");
					break;
			}
		}

		for (i = 0; i < track_data.number_of_sectors; i++)
		{
			TRACK_SECTOR *sector = &track_data.sectors[i];

			if (sector->number_of_objects > 0)
				sector_arrays_bytes += (size_t)sector->number_of_objects * sizeof(TRACK_SECTOR_OBJECT);
			if (sector->number_of_shared_objects > 0)
				sector_arrays_bytes += (size_t)sector->number_of_shared_objects * sizeof(TRACK_SECTOR_OBJECT);
		}

		/* Measure animating objects. */
		if (animations_scene)
		{
			for (i = 0; i < (int)animations_scene->number_of_cameras; i++)
			{
				char *cam_name = get_object_3d_camera_name_from_id(animations_scene->cameras[i].id);
				object_3d_id_number obj_id = get_object_3d_id_from_name(track_data.database_id, cam_name);
				LD_OBJECT_3D_DATABASE *db;
				OBJECT_3D_CAMERA *cam;

				if (!OBJECT_3D_ID_VALID(obj_id))
				{
					set_error_location(TRACK_LD_FILE_PATH, 0x332, 0);
					error_printf(
						"Artist error:\n\nThere is an animated object, which is supposed to be constructed as\n\n'%s'\n\nBut this object does not exist",
						cam_name);
				}

				db = func_438680(obj_id);
				cam = &db->cameras[animations_scene->cameras[i].index];
				if (!cam->animation)
				{
					set_error_location(TRACK_LD_FILE_PATH, 0x33a, 0);
					error_printf("Artist error\n\nAnimated track object with no keyframes\n\nObject name: %s\n\n", cam_name);
				}
				if (get_object_3d_camera_animation_timelength(cam) < 0.01f)
				{
					set_error_location(TRACK_LD_FILE_PATH, 0x33f, 0);
					error_printf(
						"Artist error\n\nAnimated track object with a very short animation time length\n\nObject name: %s\n\nTime length: %f\n\n",
						cam_name,
						(double)get_object_3d_camera_animation_timelength(cam));
				}

				size_used = 0;
				construct_3d_object_using_memory(obj_id, NULL, &size_used);
				track_data.number_of_animating_objects++;
				animating_inst_bytes += align16_size((size_t)size_used);
			}
		}

		/* Allocate memory blocks for sector objects, huge objects, animating objects, and moveable objects. */
		{
			size_t total_obj_bytes = align16_size(sector_arrays_bytes) + sector_inst_bytes + 48u;

			track_data.objects_memory_allocated = safe_malloc_aligned_memory(
				track_data.instance_memory_pool, (int)total_obj_bytes, 16);
			objects_cursor = (char *)track_data.objects_memory_allocated;
		}

		if (track_data.number_of_huge_objects > 0)
		{
			size_t ptrs_bytes = (size_t)track_data.number_of_huge_objects * sizeof(TRACK_OBJECT_INSTANCE *);
			size_t total_bytes = align16_size(ptrs_bytes) + huge_inst_bytes + 16u;
			char *mem = (char *)safe_malloc_aligned_memory(track_data.instance_memory_pool, (int)total_bytes, 16);

			track_data.huge_objects = (TRACK_OBJECT_INSTANCE **)mem;
			huge_cursor = align16_ptr(mem + ptrs_bytes);
			track_data.number_of_huge_objects = 0;
		}

		if (track_data.number_of_animating_objects > 0)
		{
			size_t arr_bytes = (size_t)track_data.number_of_animating_objects * sizeof(TRACK_ANIMATING_OBJECT);
			size_t total_bytes = align16_size(arr_bytes) + animating_inst_bytes + 16u;
			char *mem = (char *)safe_malloc_aligned_memory(track_data.instance_memory_pool, (int)total_bytes, 16);

			track_data.animating_objects = (TRACK_ANIMATING_OBJECT *)mem;
			animating_cursor = align16_ptr(mem + arr_bytes);
			track_data.number_of_animating_objects = 0;
		}

		if (track_data.number_of_moveable_objects > 0)
		{
			size_t arr_bytes = (size_t)track_data.number_of_moveable_objects * sizeof(TRACK_MOVEABLE_OBJECT);
			size_t total_bytes = align16_size(arr_bytes) + moveable_inst_bytes + 16u;
			char *mem = (char *)safe_malloc_aligned_memory(track_data.instance_memory_pool, (int)total_bytes, 16);

			track_data.moveable_objects = (TRACK_MOVEABLE_OBJECT *)mem;
			moveable_cursor = align16_ptr(mem + arr_bytes);
			track_data.number_of_moveable_objects = 0;
		}

		/* Partition sector->objects[] and sector->shared_objects[] slices out of objects_memory_allocated. */
		for (i = 0; i < track_data.number_of_sectors; i++)
		{
			TRACK_SECTOR *sector = &track_data.sectors[i];

			if (sector->number_of_objects > 0)
			{
				sector->objects = (TRACK_SECTOR_OBJECT *)objects_cursor;
				objects_cursor += (size_t)sector->number_of_objects * sizeof(TRACK_SECTOR_OBJECT);
				sector->number_of_objects = 0;
			}
		}
		objects_cursor = align16_ptr(objects_cursor);

		for (i = 0; i < track_data.number_of_sectors; i++)
		{
			TRACK_SECTOR *sector = &track_data.sectors[i];

			if (sector->number_of_shared_objects > 0)
			{
				sector->shared_objects = (TRACK_SECTOR_OBJECT *)objects_cursor;
				objects_cursor += (size_t)sector->number_of_shared_objects * sizeof(TRACK_SECTOR_OBJECT);
				sector->number_of_shared_objects = 0;
			}
		}
		objects_cursor = align16_ptr(objects_cursor);

		/* Pass 2: assign detail/normal placements to sectors and construct huge objects. */
		for (i = 0; i < objects_scene->number_of_placements; i++)
		{
			TRACK_OBJECT_PLACEMENT *p = &objects_scene->placements[i];
			uint32_t sub_bits = 0;
			TRACK_OBJECT_TYPES obj_type;

			if ((p->data_8 & 1) && !track_data.data_100)
				continue;

			memcpy(&sub_bits, &p->sub_object, sizeof(sub_bits));
			obj_type = get_track_object_type(sub_bits >> 16);

			if (obj_type == TRACK_OBJECT_TYPE_DETAIL)
			{
				TRACK_SECTOR *sector = get_track_sector_from_position(p->x, p->z);

				if (sector)
				{
					int idx = (int)sector->number_of_shared_objects;

					sector->shared_objects[idx].instance = (TRACK_OBJECT_INSTANCE *)p;
					sector->shared_objects[idx].essential = 0;
					sector->number_of_shared_objects++;
				}
			}
			else if (obj_type == TRACK_OBJECT_TYPE_NORMAL ||
				obj_type == TRACK_OBJECT_TYPE_4 ||
				obj_type == TRACK_OBJECT_TYPE_5)
			{
				unsigned int flag4 = (obj_type == TRACK_OBJECT_TYPE_4) ? 1u : 0u;
				unsigned int flag5 = (obj_type == TRACK_OBJECT_TYPE_5) ? 1u : 0u;
				float max_lod = get_object_3d_maximum_lod_distance(p->object);

				if (max_lod == 0.0f || max_lod > TRACK_HUGE_OBJECT_LOD_THRESHOLD)
				{
					TRACK_OBJECT_INSTANCE *inst;

					size_used = 0;
					inst = construct_3d_object_using_memory(p->object, huge_cursor, &size_used);
					track_data.huge_objects[track_data.number_of_huge_objects] = inst;
					huge_cursor = align16_ptr(huge_cursor + size_used);
					get_4d_transformation_matrix(&inst->vp, -p->heading, -p->pitch, p->roll, p->x, p->y, p->z);
					inst->data_70_5 = (inst->data_70_5 & ~1u) | (flag4 & 1u);
					inst->data_70_5 = (inst->data_70_5 & ~4u) | ((flag5 & 1u) << 2);
					track_data.number_of_huge_objects++;
				}
				else
				{
					TRACK_SECTOR *sector = get_track_sector_from_position(p->x, p->z);

					if (sector)
					{
						int idx = sector->number_of_objects;

						sector->objects[idx].instance = (TRACK_OBJECT_INSTANCE *)p;
						sector->objects[idx].essential = (p->data_8 & 2) ? 1u : 0u;
						sector->number_of_objects++;
					}
				}
			}
		}

		/* Pass 3: construct moveable objects (and any multi-fragment children). */
		for (i = 0; i < objects_scene->number_of_placements; i++)
		{
			TRACK_OBJECT_PLACEMENT *p = &objects_scene->placements[i];
			uint32_t sub_bits = 0;

			if ((p->data_8 & 1) && !track_data.data_100)
				continue;

			memcpy(&sub_bits, &p->sub_object, sizeof(sub_bits));
			if (get_track_object_type(sub_bits >> 16) != TRACK_OBJECT_TYPE_MOVEABLE)
				continue;

			{
				int num_frags = get_track_object_number_of_fragments(p->object);
				int f;

				for (f = 0; f < num_frags; f++)
				{
					TRACK_OBJECT_PLACEMENT *frag = NULL;
					object_3d_id_number frag_obj;
					VIEWPOINT parent_vp;
					TRACK_OBJECT_INSTANCE *inst;
					TRACK_MOVEABLE_OBJECT *m = &track_data.moveable_objects[track_data.number_of_moveable_objects];

					if (num_frags == 1)
					{
						frag_obj = p->object;
					}
					else
					{
						frag = get_track_object_fragment(p->object, f);
						frag_obj = frag->object;
					}

					get_4d_transformation_matrix(&parent_vp, -p->heading, -p->pitch, p->roll, p->x, p->y, p->z);

					m->data_c = (int)(((uint32_t)track_data.database_id & 0x00000fffu) |
						0x0000a000u | (sub_bits & 0xffff0000u));

					size_used = 0;
					inst = construct_3d_object_using_memory(frag_obj, moveable_cursor, &size_used);
					moveable_cursor = align16_ptr(moveable_cursor + size_used);

					m->instance = inst;
					m->index = i;
					m->prev = NULL;
					m->next = NULL;
					m->sector = NULL;

					if (num_frags == 1)
					{
						copy_matrix(&inst->vp, &parent_vp);
						m->has_parent = 0;
						m->parent_index = 0;
						m->data_a = 0;
					}
					else
					{
						VIEWPOINT frag_vp;

						get_4d_transformation_matrix(&frag_vp, -frag->heading, -frag->pitch, frag->roll,
							frag->x, frag->y, frag->z);
						multiply_4d_matrix_matrix(&inst->vp, &frag_vp, &parent_vp);
						m->has_parent = 1;
						m->parent_index = (unsigned int)f & 0xffu;
						m->data_a = (unsigned int)num_frags & 0xffu;
					}

					track_data.number_of_moveable_objects++;
				}
			}
		}

		/* Construct animating objects from animations_scene cameras. */
		if (animations_scene)
		{
			for (i = 0; i < (int)animations_scene->number_of_cameras; i++)
			{
				char *cam_name = get_object_3d_camera_name_from_id(animations_scene->cameras[i].id);
				object_3d_id_number obj_id = get_object_3d_id_from_name(track_data.database_id, cam_name);
				LD_OBJECT_3D_DATABASE *db;
				OBJECT_3D_CAMERA *cam;
				TRACK_OBJECT_INSTANCE *inst;
				TRACK_ANIMATING_OBJECT *anim;
				object_3d_id_number coverage_id;

				if (!OBJECT_3D_ID_VALID(obj_id))
				{
					set_error_location(TRACK_LD_FILE_PATH, 0x495, 0);
					error_printf(
						"Artist error:\n\nThere is an animated object, which is supposed to be constructed as\n\n'%s'\n\nBut this object does not exist",
						cam_name);
				}

				db = func_438680(obj_id);
				cam = &db->cameras[animations_scene->cameras[i].index];

				size_used = 0;
				inst = construct_3d_object_using_memory(obj_id, animating_cursor, &size_used);
				animating_cursor = align16_ptr(animating_cursor + size_used);

				anim = &track_data.animating_objects[track_data.number_of_animating_objects];
				anim->type = (int)get_track_animating_object_type_from_name(cam_name);
				anim->instance = inst;
				anim->t = 0.0f;
				anim->data_c = 0.0f;
				anim->data_10 = 0.0f;
				anim->camera = (TRACK_ANIMATION *)cam;

				if (func_434510(obj_id))
				{
					func_434670(inst, 0.0f);
					inst->data_71_0 = 0;
					anim->data_10 = func_434530(obj_id);
				}

				coverage_id = anim->camera->id;
				if (!OBJECT_3D_ID_VALID(coverage_id))
				{
					anim->continuous = 1;
					anim->currently_animating = 1;
					inst->visible = 1;
				}
				else
				{
					anim->continuous = 0;
					anim->currently_animating = 0;
					inst->visible = 0;
				}

				anim->last_update_in_trigger_area = 0;
				anim->time_elapsed_since_last_trigger = 60.0f;
				(void)get_object_3d_camera_viewpoint(cam, 0.0f, &inst->vp);
				track_data.number_of_animating_objects++;
			}
		}

		/* Construct all normal sector object instances and link joint-animated ones into timed_objects. */
		for (z = 0; z < track_data.sector_grid_height; z++)
		{
			for (x = 0; x < track_data.sector_grid_width; x++)
			{
				TRACK_SECTOR *sector = track_data.sector_grid[z][x];

				for (i = 0; i < sector->number_of_objects; i++)
				{
					TRACK_OBJECT_PLACEMENT *p = (TRACK_OBJECT_PLACEMENT *)sector->objects[i].instance;
					TRACK_OBJECT_INSTANCE *inst;
					uint32_t sub_bits = 0;
					TRACK_OBJECT_TYPES obj_type;
					int sx = 0;
					int sz = 0;

					(void)get_track_sector_indices_from_position(p->x, p->z, &sx, &sz);
					if (!get_object_3d_bounding_box(p->object))
					{
						set_error_location(TRACK_LD_FILE_PATH, 0x4e6, 0);
						error_printf(
							" ---- Artist error:\n\nTrack: %s\n\nTrack side object has no bounding box\n\nObject name: %s\n\nPosition in Maya: %f, %f\n\nThis happens when there is a complex hierarchy in the object\nrather than just an LOD node with a single mesh node for each LOD\n\n",
							track_name,
							get_object_3d_name_from_id(p->object),
							(double)(-p->x),
							(double)p->z);
					}

					size_used = 0;
					inst = construct_3d_object_using_memory(p->object, objects_cursor, &size_used);
					sector->objects[i].instance = inst;
					objects_cursor = align16_ptr(objects_cursor + size_used);
					get_4d_transformation_matrix(&inst->vp, -p->heading, -p->pitch, p->roll, p->x, p->y, p->z);

					memcpy(&sub_bits, &p->sub_object, sizeof(sub_bits));
					obj_type = get_track_object_type(sub_bits >> 16);
					if (obj_type == TRACK_OBJECT_TYPE_4)
						inst->data_70_5 |= 1u;
					if (obj_type == TRACK_OBJECT_TYPE_5)
						inst->data_70_5 |= 4u;

					if (func_434510(inst->object))
					{
						TRACK_TIMED_OBJECT *timed = (TRACK_TIMED_OBJECT *)&sector->objects[i];

						timed->time = 0.0f;
						timed->period = func_434530(inst->object);
						timed->next = track_data.timed_objects;
						track_data.timed_objects = timed;
					}
				}
			}
		}

		/* Construct all detail (shared) sector object instances and track max LOD view distance. */
		for (z = 0; z < track_data.sector_grid_height; z++)
		{
			for (x = 0; x < track_data.sector_grid_width; x++)
			{
				TRACK_SECTOR *sector = track_data.sector_grid[z][x];

				for (i = 0; i < (int)sector->number_of_shared_objects; i++)
				{
					TRACK_OBJECT_PLACEMENT *p = (TRACK_OBJECT_PLACEMENT *)sector->shared_objects[i].instance;
					TRACK_OBJECT_INSTANCE *inst;
					float lod_dist;

					size_used = 0;
					inst = construct_3d_object_using_memory(p->object, objects_cursor, &size_used);
					sector->shared_objects[i].instance = inst;
					objects_cursor = align16_ptr(objects_cursor + size_used);
					inst->data_70_5 |= 3u; /* bits 5 and 6 (0x20 | 0x40) */
					get_4d_transformation_matrix(&inst->vp, -p->heading, -p->pitch, p->roll, p->x, p->y, p->z);

					lod_dist = get_object_3d_maximum_lod_distance(p->object);
					if (lod_dist > max_detail_dist)
						max_detail_dist = lod_dist;
				}
			}
		}

		if (max_detail_dist > TRACK_DETAIL_MAX_VIEW_DISTANCE)
		{
			set_error_location(TRACK_LD_FILE_PATH, 0x532, 0);
			error_printf(
				"Artist error\n\nDetail objects max view distance is %f\n\nThe maximum allowed is %f",
				(double)max_detail_dist,
				(double)TRACK_DETAIL_MAX_VIEW_DISTANCE);
		}
		track_data.detail_objects_maximum_view_distance = max_detail_dist;
	}

	/* Track light flares */
	track_lights.flare_texture = NULL;
	if (OBJECT_3D_ID_VALID(track_data.data_1d0))
		initialise_track_light_flares();

	/* Compute sector bounding spheres, cull empty sectors, and flag sectors crossed by occluders. */
	for (z = 0; z < track_data.sector_grid_height; z++)
	{
		for (x = 0; x < track_data.sector_grid_width; x++)
		{
			TRACK_SECTOR *sector = track_data.sector_grid[z][x];
			float sxmin = FLT_MAX;
			float sxmax = -FLT_MAX;
			float symin = FLT_MAX;
			float symax = -FLT_MAX;
			float szmin = FLT_MAX;
			float szmax = -FLT_MAX;
			float cx;
			float cz;
			float xmin2;
			float xmax2;
			float ymin2;
			float ymax2;
			float zmin2;
			float zmax2;
			float max_x2;
			float max_y2;
			float max_z2;

			if (sector->base_object)
			{
				LD_OBJECT_3D_BOUNDS *bb = get_object_3d_bounding_box(sector->base_object->object);

				if (bb)
				{
					if (bb->xmin < sxmin) sxmin = bb->xmin;
					if (bb->xmax > sxmax) sxmax = bb->xmax;
					if (bb->ymin < symin) symin = bb->ymin;
					if (bb->ymax > symax) symax = bb->ymax;
					if (bb->zmin < szmin) szmin = bb->zmin;
					if (bb->zmax > szmax) szmax = bb->zmax;
				}
			}
			else
			{
				sxmin = -track_data.sector_size;
				sxmax = track_data.sector_size;
				symin = 0.0f;
				symax = 0.0f;
				szmin = -track_data.sector_size;
				szmax = track_data.sector_size;
			}

			cx = (float)x * track_data.sector_size + track_data.sector_position_x + track_data.sector_size * 0.5f;
			cz = (float)z * track_data.sector_size + track_data.sector_position_z + track_data.sector_size * 0.5f;

			for (i = 0; i < sector->number_of_objects; i++)
			{
				TRACK_OBJECT_INSTANCE *inst = sector->objects[i].instance;
				LD_OBJECT_3D_BOUNDS *bb = get_object_3d_bounding_box(inst->object);
				VIEWPOINT rel_mat;
				VECTOR corners[8];
				int c;

				if (!bb)
					continue;

				copy_matrix(&rel_mat, &inst->vp);
				rel_mat.position.x -= cx;
				rel_mat.position.z -= cz;

				corners[0] = (VECTOR){ bb->xmin, bb->ymin, bb->zmin, 1.0f };
				corners[1] = (VECTOR){ bb->xmax, bb->ymin, bb->zmin, 1.0f };
				corners[2] = (VECTOR){ bb->xmin, bb->ymax, bb->zmin, 1.0f };
				corners[3] = (VECTOR){ bb->xmax, bb->ymax, bb->zmin, 1.0f };
				corners[4] = (VECTOR){ bb->xmin, bb->ymin, bb->zmax, 1.0f };
				corners[5] = (VECTOR){ bb->xmax, bb->ymin, bb->zmax, 1.0f };
				corners[6] = (VECTOR){ bb->xmin, bb->ymax, bb->zmax, 1.0f };
				corners[7] = (VECTOR){ bb->xmax, bb->ymax, bb->zmax, 1.0f };

				for (c = 0; c < 8; c++)
				{
					multiply_4d_matrix_vector(&corners[c], &rel_mat, &corners[c]);
					if (corners[c].x < sxmin) sxmin = corners[c].x;
					if (corners[c].x > sxmax) sxmax = corners[c].x;
					if (corners[c].y < symin) symin = corners[c].y;
					if (corners[c].y > symax) symax = corners[c].y;
					if (corners[c].z < szmin) szmin = corners[c].z;
					if (corners[c].z > szmax) szmax = corners[c].z;
				}
			}

			xmin2 = sxmin * sxmin;
			xmax2 = sxmax * sxmax;
			ymin2 = symin * symin;
			ymax2 = symax * symax;
			zmin2 = szmin * szmin;
			zmax2 = szmax * szmax;

			max_x2 = (xmin2 > xmax2) ? xmin2 : xmax2;
			max_y2 = (ymin2 > ymax2) ? ymin2 : ymax2;
			max_z2 = (zmin2 > zmax2) ? zmin2 : zmax2;

			sector->radius = sqrtf(max_x2 + max_y2 + max_z2);
			sector->occlusion_radius = sqrtf(max_x2 + max_z2);

			if (!sector->base_object &&
				sector->number_of_objects == 0 &&
				!sector->camera_flashes &&
				sector->number_of_shared_objects == 0 &&
				!sector->reflection_object &&
				!sector->moveable_objects &&
				!sector->lights)
			{
				track_data.sector_grid[z][x] = NULL;
				continue;
			}

			/* Cohen-Sutherland 2D line clip of each occluder against sector's XZ box. */
			{
				float bxmin = cx - sector->occlusion_radius;
				float bxmax = cx + sector->occlusion_radius;
				float bzmin = cz - sector->occlusion_radius;
				float bzmax = cz + sector->occlusion_radius;
				int o;

				for (o = 0; o < track_occlusion_info.number_of_occluders; o++)
				{
					float x1 = track_occlusion_info.occluders[o].point1.x;
					float z1 = track_occlusion_info.occluders[o].point1.z;
					float x2 = track_occlusion_info.occluders[o].point2.x;
					float z2 = track_occlusion_info.occluders[o].point2.z;
					int c1 = compute_rect_outcode(x1, z1, bxmin, bzmin, bxmax, bzmax);
					int c2 = compute_rect_outcode(x2, z2, bxmin, bzmin, bxmax, bzmax);

					if ((c1 & c2) != 0)
						continue;
					if ((c1 | c2) == 0)
					{
						sector->occlude_objects = 1;
						continue;
					}

					/* Clip against XMIN */
					if ((c1 & c2) == 0 && ((c1 | c2) & TRACK_OUTSIDE_XMIN))
					{
						if (c1 & TRACK_OUTSIDE_XMIN)
						{
							z1 = z2 + (z2 - z1) * ((bxmin - x2) / (x2 - x1));
							x1 = bxmin;
							c1 = compute_rect_outcode(x1, z1, bxmin, bzmin, bxmax, bzmax);
						}
						else if (c2 & TRACK_OUTSIDE_XMIN)
						{
							z2 = z1 + (z1 - z2) * ((bxmin - x1) / (x1 - x2));
							x2 = bxmin;
							c2 = compute_rect_outcode(x2, z2, bxmin, bzmin, bxmax, bzmax);
						}
					}

					/* Clip against XMAX */
					if ((c1 & c2) == 0 && ((c1 | c2) & TRACK_OUTSIDE_XMAX))
					{
						if (c1 & TRACK_OUTSIDE_XMAX)
						{
							z1 = z2 + (z2 - z1) * ((bxmax - x2) / (x2 - x1));
							x1 = bxmax;
							c1 = compute_rect_outcode(x1, z1, bxmin, bzmin, bxmax, bzmax);
						}
						else if (c2 & TRACK_OUTSIDE_XMAX)
						{
							z2 = z1 + (z1 - z2) * ((bxmax - x1) / (x1 - x2));
							x2 = bxmax;
							c2 = compute_rect_outcode(x2, z2, bxmin, bzmin, bxmax, bzmax);
						}
					}

					/* Clip against ZMIN */
					if ((c1 & c2) == 0 && ((c1 | c2) & TRACK_OUTSIDE_ZMIN))
					{
						if (c1 & TRACK_OUTSIDE_ZMIN)
						{
							x1 = x2 + (x2 - x1) * ((bzmin - z2) / (z2 - z1));
							z1 = bzmin;
							c1 = compute_rect_outcode(x1, z1, bxmin, bzmin, bxmax, bzmax);
						}
						else if (c2 & TRACK_OUTSIDE_ZMIN)
						{
							x2 = x1 + (x1 - x2) * ((bzmin - z1) / (z1 - z2));
							z2 = bzmin;
							c2 = compute_rect_outcode(x2, z2, bxmin, bzmin, bxmax, bzmax);
						}
					}

					/* Clip against ZMAX */
					if ((c1 & c2) == 0 && ((c1 | c2) & TRACK_OUTSIDE_ZMAX))
					{
						if (c1 & TRACK_OUTSIDE_ZMAX)
						{
							x1 = x2 + (x2 - x1) * ((bzmax - z2) / (z2 - z1));
							z1 = bzmax;
							c1 = compute_rect_outcode(x1, z1, bxmin, bzmin, bxmax, bzmax);
						}
						else if (c2 & TRACK_OUTSIDE_ZMAX)
						{
							x2 = x1 + (x1 - x2) * ((bzmax - z1) / (z1 - z2));
							z2 = bzmax;
							c2 = compute_rect_outcode(x2, z2, bxmin, bzmin, bxmax, bzmax);
						}
					}

					if ((c1 & c2) == 0)
						sector->occlude_objects = 1;
				}
			}
		}
	}

	initialise_track_leaf_areas();
	if (OBJECT_3D_ID_VALID(track_data.objects_id))
		initialise_track_light_areas();
	reset_track_moveable_objects();
	initialise_track_camera_flashes(track_data.base_scene);
	func_461960();
	initialise_track_objects_texture_transforms();
	if (track_particle_effects_enabled)
		find_track_particle_effects();
	initialise_track_boundary_types();
	initialise_track_lighting_conditions();
	check_track_unused_objects();
	initialise_track_environment_configuration(track_name);
	set_snow_density(track_snow_density);
	track_system_track_loaded = 1;
	create_track_particle_emitters();
}

/* Dec20: 0x00461960 */
void func_461960(void)
{
	int x;
	int z;

	initialise_track_texture_lists();
	initialise_track_animated_textures();

	for (z = 0; z < track_data.sector_grid_height; z++)
	{
		TRACK_SECTOR **row = track_data.sector_grid[z];

		for (x = 0; x < track_data.sector_grid_width; x++)
		{
			if (row[x])
				row[x]->tyremarks = NULL;
		}
	}
}

/* Dec20: 0x004619d0 */
void func_4619d0(void)
{
	int x;
	int z;

	if (track_data.number_of_sectors)
	{
		for (z = 0; z < track_data.sector_grid_height; z++)
		{
			for (x = 0; x < track_data.sector_grid_width; x++)
			{
				TRACK_SECTOR *sector = get_track_sector_from_sector_indices(x, z);

				if (sector)
					destroy_track_sector_quadtree(sector);
			}
		}

		if (track_data.objects_memory_allocated)
		{
			safe_free(track_data.instance_memory_pool, track_data.objects_memory_allocated);
			track_data.objects_memory_allocated = NULL;
		}
		if (track_data.sector_grid)
		{
			safe_free(track_data.instance_memory_pool, track_data.sector_grid);
			track_data.sector_grid = NULL;
		}
		track_data.number_of_sectors = 0;
		track_data.sectors = NULL;
		track_data.sectors = NULL;
	}

	if (track_light_areas_memory)
	{
		safe_free(track_data.memory_pool, track_light_areas_memory);
		track_light_areas_memory = NULL;
	}
	track_data.number_of_timed_objects = 0;
	track_data.timed_objects = NULL;

	if (track_data.moveable_objects)
	{
		safe_free(track_data.instance_memory_pool, track_data.moveable_objects);
		track_data.moveable_objects = NULL;
		track_data.number_of_moveable_objects = 0;
	}
	if (track_data.huge_objects)
	{
		safe_free(track_data.instance_memory_pool, track_data.huge_objects);
		track_data.huge_objects = NULL;
		track_data.number_of_huge_objects = 0;
	}
	if (track_data.animating_objects)
	{
		safe_free(track_data.instance_memory_pool, track_data.animating_objects);
		track_data.animating_objects = NULL;
		track_data.number_of_animating_objects = 0;
	}

	track_data.number_of_detail_objects = 0;
	if (OBJECT_3D_ID_VALID(track_data.database_id))
		func_43aaa0(track_data.database_memory_pool, track_data.database_id, 0);

	if (track_lights.number_of_lights)
	{
		if (track_lights.lights)
			safe_free(track_data.memory_pool, track_lights.lights);
		track_lights.lights = NULL;
		track_lights.number_of_lights = 0;
		track_lights.flare_texture = NULL;
	}

	track_data.data_1d0 = INVALID_OBJECT_3D_ID;
	track_data.data_1d4 = INVALID_OBJECT_3D_ID;
	track_data.horizon_id = INVALID_OBJECT_3D_ID;
	track_data.mini_horizon_id = INVALID_OBJECT_3D_ID;
	track_data.base_id = INVALID_OBJECT_3D_ID;
	track_data.reflection_id = INVALID_OBJECT_3D_ID;
	track_data.objects_id = INVALID_OBJECT_3D_ID;
	track_data.animations_id = INVALID_OBJECT_3D_ID;
	track_data.database_id = INVALID_OBJECT_3D_ID;

	track_data.base_scene = NULL;
	track_data.objects_scene = NULL;
	track_data.reflection_scene = NULL;
	track_data.animations_scene = NULL;
	track_light_flares_scene = NULL;
	track_falling_leaves_scene = NULL;
	track_data.data_174 = 0;
	track_data.data_178 = 0;

	if (track_data.horizon_textures)
		reset_texture_list(track_data.horizon_textures);
	if (track_data.track_textures)
		reset_texture_list(track_data.track_textures);
	if (track_data.track_objects_textures)
		reset_texture_list(track_data.track_objects_textures);
	if (track_data.mini_horizon_textures)
		reset_texture_list(track_data.mini_horizon_textures);
	if (track_data.track_reflection_textures)
		reset_texture_list(track_data.track_reflection_textures);
	if (track_data.track_translucent_textures)
		reset_texture_list(track_data.track_translucent_textures);

	destroy_track_particle_emitters();
	deinitialise_leaf_areas();

	track_data.number_of_camera_flashes = 0;
	if (track_data.camera_flashes_info_array)
	{
		safe_free(track_data.instance_memory_pool, track_data.camera_flashes_info_array);
		track_data.camera_flashes_info_array = NULL;
	}
	if (track_data.camera_flashes_array)
	{
		safe_free(track_data.instance_memory_pool, track_data.camera_flashes_array);
		track_data.camera_flashes_array = NULL;
	}

	track_data.sector_grid_height = 0;
	track_data.sector_grid_width = 0;
	track_system_track_loaded = 0;
}

/* Dec20: 0x00461c70 */
void initialise_track_light_areas(void)
{
	LD_OBJECT_3D_SCENE *scene = func_4386b0(track_data.objects_id);
	LD_OBJECT_3D_DATABASE *db = func_438680(track_data.objects_id);
	int pass;
	int total_areas = 0;
	TRACK_LIGHT_AREA *cursor = NULL;

	if (!scene || !db)
		return;

	for (pass = 0; pass < 2; pass++)
	{
		int z;

		cursor = NULL;
		if (pass == 1 && total_areas > 0)
		{
			track_light_areas_memory = (TRACK_LIGHT_AREA *)safe_malloc_aligned_memory(
				track_data.memory_pool, total_areas * (int)sizeof(TRACK_LIGHT_AREA), 0);
			cursor = track_light_areas_memory;
		}

		total_areas = 0;
		for (z = 0; z < track_data.sector_grid_height; z++)
		{
			int x;

			for (x = 0; x < track_data.sector_grid_width; x++)
			{
				TRACK_SECTOR *sector = get_track_sector_from_sector_indices(x, z);
				float sxmin;
				float szmin;
				float sxmax;
				float szmax;
				int l;

				if (!sector || !sector->base_object)
					continue;

				sector->light_areas = NULL;
				if (pass == 1)
				{
					if (sector->number_of_light_areas == 0)
						continue;
					sector->light_areas = cursor;
					cursor += sector->number_of_light_areas;
				}

				sxmin = (float)x * track_data.sector_size + track_data.sector_position_x;
				szmin = (float)z * track_data.sector_size + track_data.sector_position_z;
				sxmax = sxmin + track_data.sector_size;
				szmax = szmin + track_data.sector_size;
				sector->number_of_light_areas = 0;

				for (l = 0; l < (int)scene->number_of_lights; l++)
				{
					LD_SCENE_LIGHT *light = &scene->lights[l];
					TRACK_COVERAGE_MESH *mesh;
					TRACK_LIGHT_TRIANGLE *tris;
					int t;

					if (light->coverage_mesh == -1)
						continue;

					mesh = &db->coverage_meshes[light->coverage_mesh];
					tris = (TRACK_LIGHT_TRIANGLE *)mesh->triangles;

					for (t = 0; t < mesh->number_of_triangles; t++)
					{
						float xs[3];
						float zs[3];
						int and_code = 0x0f;
						int or_code = 0;
						int v;

						xs[0] = tris[t].x1;
						xs[1] = tris[t].x2;
						xs[2] = tris[t].x3;
						zs[0] = tris[t].z1;
						zs[1] = tris[t].z2;
						zs[2] = tris[t].z3;

						for (v = 0; v < 3; v++)
						{
							int code = compute_rect_outcode(xs[v], zs[v], sxmin, szmin, sxmax, szmax);
							or_code |= code;
							and_code &= code;
						}

						if (and_code != 0)
							continue;

						if (is_light_triangle_in_sector(or_code, xs, zs, sxmin, szmin, sxmax, szmax))
						{
							if (pass == 1)
							{
								int idx = (int)sector->number_of_light_areas;
								sector->light_areas[idx].triangle = &tris[t];
								sector->light_areas[idx].light = (struct SCENE_LIGHT *)light;
							}
							sector->number_of_light_areas++;
							total_areas++;
						}
					}
				}
			}
		}
	}
}

/* Dec20: 0x00461f60 */
int is_light_triangle_in_sector(int or_outcode, float *xs, float *zs, float xmin, float zmin, float xmax, float zmax)
{
	VECTOR sector_edges[4][2];
	VECTOR tri_edges[3][2];
	int i;
	int j;

	if (or_outcode == 0)
		return 1;

	sector_edges[0][0] = (VECTOR){ xmin, 0.0f, zmin, 0.0f };
	sector_edges[0][1] = (VECTOR){ xmax, 0.0f, zmin, 0.0f };
	sector_edges[1][0] = (VECTOR){ xmin, 0.0f, zmax, 0.0f };
	sector_edges[1][1] = (VECTOR){ xmax, 0.0f, zmax, 0.0f };
	sector_edges[2][0] = (VECTOR){ xmin, 0.0f, zmin, 0.0f };
	sector_edges[2][1] = (VECTOR){ xmin, 0.0f, zmax, 0.0f };
	sector_edges[3][0] = (VECTOR){ xmax, 0.0f, zmin, 0.0f };
	sector_edges[3][1] = (VECTOR){ xmax, 0.0f, zmax, 0.0f };

	tri_edges[0][0] = (VECTOR){ xs[0], 0.0f, zs[0], 0.0f };
	tri_edges[0][1] = (VECTOR){ xs[1], 0.0f, zs[1], 0.0f };
	tri_edges[1][0] = (VECTOR){ xs[1], 0.0f, zs[1], 0.0f };
	tri_edges[1][1] = (VECTOR){ xs[2], 0.0f, zs[2], 0.0f };
	tri_edges[2][0] = (VECTOR){ xs[2], 0.0f, zs[2], 0.0f };
	tri_edges[2][1] = (VECTOR){ xs[0], 0.0f, zs[0], 0.0f };

	for (i = 0; i < 3; i++)
	{
		for (j = 0; j < 4; j++)
		{
			VECTOR intercept;
			float t = 0.0f;
			float s = 0.0f;

			if (infinite_line_line_2d_intercept(
				tri_edges[i][0], tri_edges[i][1],
				sector_edges[j][0], sector_edges[j][1],
				&intercept, &t, &s))
			{
				if (t >= 0.0f && t <= 1.0f && s >= 0.0f && s <= 1.0f)
					return 1;
			}
		}
	}
	return 0;
}

/* Dec20: 0x004621b0 */
void initialise_track_lighting_conditions(void)
{
	object_3d_id_number sun_id;
	LD_SCENE_LIGHT *sun_light;

	track_data.sun_flare_visible = 0;
	if (!OBJECT_3D_ID_VALID(track_data.objects_id))
		return;

	sun_id = get_object_3d_light_id_from_name(track_data.objects_id, "SUNLIGHT");

	/* Default lighting (magenta fallback matching original binary). */
	track_data.light_ambient_colour.r = 128;
	track_data.light_ambient_colour.g = 0;
	track_data.light_ambient_colour.b = 128;
	track_data.light_ambient_colour.a = 128;

	track_data.light_diffuse_colour.r = 128;
	track_data.light_diffuse_colour.g = 0;
	track_data.light_diffuse_colour.b = 128;
	track_data.light_diffuse_colour.a = 0;

	track_data.light_direction.x = 0.0f;
	track_data.light_direction.y = -1.0f;
	track_data.light_direction.z = 0.0f;
	track_data.light_direction.w = 0.0f;
	track_data.light_flare_direction = track_data.light_direction;

	if (!OBJECT_3D_ID_VALID(sun_id))
		return;

	sun_light = get_3d_scene_light(track_data.objects_id, (unsigned int)sun_id, 0);
	if (sun_light)
	{
		track_data.light_ambient_colour.r = (unsigned char)(int)(sun_light->ambient.r * 255.0f);
		track_data.light_ambient_colour.g = (unsigned char)(int)(sun_light->ambient.g * 255.0f);
		track_data.light_ambient_colour.b = (unsigned char)(int)(sun_light->ambient.b * 255.0f);
		track_data.light_ambient_colour.a = (unsigned char)(int)(sun_light->ambient.a * 255.0f);

		track_data.light_diffuse_colour.r = (unsigned char)(int)(sun_light->diffuse.r * 255.0f);
		track_data.light_diffuse_colour.g = (unsigned char)(int)(sun_light->diffuse.g * 255.0f);
		track_data.light_diffuse_colour.b = (unsigned char)(int)(sun_light->diffuse.b * 255.0f);
		track_data.light_diffuse_colour.a = (unsigned char)(int)(sun_light->diffuse.a * 255.0f);

		track_data.light_direction = sun_light->direction;
		track_data.data_1f8 = track_data.light_diffuse_colour;
	}

	track_data.light_flare_direction = track_data.light_direction;

	if (!OBJECT_3D_ID_VALID(track_data.horizon_id))
		return;

	{
		LD_SCENE_LIGHT *horizon_sun = get_3d_scene_light(track_data.horizon_id, (unsigned int)sun_id, 0);

		if (horizon_sun)
		{
			VECTOR flare_dir;

			flare_dir.x = -horizon_sun->position.x;
			flare_dir.y = -horizon_sun->position.y;
			flare_dir.z = -horizon_sun->position.z;
			flare_dir.w = 0.0f;
			vector_xyz_normalise_function(&flare_dir, &flare_dir);
			(void)vector_xyz_dot_product_function(&flare_dir, &horizon_sun->direction);

			track_data.light_flare_direction = flare_dir;
			track_data.light_flare_colour.r = (unsigned char)(int)(horizon_sun->diffuse.r * 255.0f);
			track_data.light_flare_colour.g = (unsigned char)(int)(horizon_sun->diffuse.g * 255.0f);
			track_data.light_flare_colour.b = (unsigned char)(int)(horizon_sun->diffuse.b * 255.0f);
			track_data.light_flare_colour.a = 255;
			track_data.sun_flare_visible = 1;
		}
	}

	{
		object_3d_id_number spec_id = get_object_3d_light_id_from_name(track_data.objects_id, "SPECULAR_REFLECTION");

		if (OBJECT_3D_ID_VALID(spec_id))
		{
			LD_SCENE_LIGHT *spec_light = get_3d_scene_light(track_data.horizon_id, (unsigned int)spec_id, 0);

			if (spec_light)
			{
				track_data.data_1f8.r = (unsigned char)(int)(spec_light->diffuse.r * 255.0f);
				track_data.data_1f8.g = (unsigned char)(int)(spec_light->diffuse.g * 255.0f);
				track_data.data_1f8.b = (unsigned char)(int)(spec_light->diffuse.b * 255.0f);
				track_data.data_1f8.a = (unsigned char)(int)(spec_light->diffuse.a * 255.0f);
			}
		}
	}
}

/* Dec20: 0x00462640 */
void initialise_track_environment_configuration(char *track_name)
{
	char cfg_path[256];
	char line[256];
	MEMORY_FILE *mf;
	int caps;

	track_data.sun_flare_size = 0.25f;
	track_data.fog_start = 45.0f;
	track_data.fog_end = 550.0f;
	track_data.car_headlight_strength = 1.0f;
	track_data.wetness = 0.0f;
	track_data.heathaze_strength = 0.0f;
	track_snow_density = 0.0f;
	track_data.data_244 = 0;

	track_data.fog_colour.r = 0;
	track_data.fog_colour.g = 0;
	track_data.fog_colour.b = 0;
	track_data.fog_colour.a = 0;

	caps = func_4144f0();
	if (caps == 1 || caps == 2)
		track_data.pc_full_fog_flag = 0;
	else
		track_data.pc_full_fog_flag = 1;

	safe_sprintf(cfg_path, sizeof(cfg_path), "%s\\configs\\%s.cfg", get_track_base_directory(), track_name);
	mf = safe_memory_file_open(track_data.memory_pool, cfg_path);
	if (!mf)
		return;

	while (sgets(line, sizeof(line), mf))
	{
		char *p;

		if (strncmp(line, "//", 2) == 0)
			continue;

		for (p = line; *p != '\0'; p++)
			*p = (char)toupper((unsigned char)*p);

		if (strncmp(line, "FOG", 3) == 0)
		{
			float alpha = 0.0f;
			int r = 0;
			int g = 0;
			int b = 0;

			sscanf(line, "FOG: %f %d %d %d", &alpha, &r, &g, &b);
			track_data.fog_colour.r = (unsigned char)r;
			track_data.fog_colour.g = (unsigned char)g;
			track_data.fog_colour.b = (unsigned char)b;
			track_data.fog_colour.a = (unsigned char)(int)(alpha * 255.0f);
		}
		else if (strncmp(line, "CAR_HEADLIGHT_STRENGTH", 22) == 0)
		{
			sscanf(line, "CAR_HEADLIGHT_STRENGTH: %f", &track_data.car_headlight_strength);
		}
		else if (strncmp(line, "TRACK_WETNESS", 13) == 0)
		{
			sscanf(line, "TRACK_WETNESS: %f", &track_data.wetness);
		}
		else if (strncmp(line, "SUN_FLARE_SIZE", 14) == 0)
		{
			sscanf(line, "SUN_FLARE_SIZE: %f", &track_data.sun_flare_size);
			if (track_data.sun_flare_size < 0.0001f)
				track_data.sun_flare_size = 0.0001f;
		}
		else if (strncmp(line, "HEAT_HAZE_STRENGTH", 18) == 0)
		{
			sscanf(line, "HEAT_HAZE_STRENGTH: %f", &track_data.heathaze_strength);
		}
		else if (strncmp(line, "SNOW_DENSITY", 12) == 0)
		{
			sscanf(line, "SNOW_DENSITY: %f", &track_snow_density);
			memcpy(&track_data.data_244, &track_snow_density, sizeof(float));
		}
	}

	safe_memory_file_close(track_data.memory_pool, mf);
}

/* Dec20: 0x00462980 */
void initialise_track_camera_flashes(TRACK_OBJECT_3D_SCENE *base_scene_raw)
{
	LD_OBJECT_3D_SCENE *base_scene = (LD_OBJECT_3D_SCENE *)base_scene_raw;
	LD_CAMERA_FLASH_DATA *flash_data;
	int num_sectors_with_flashes = 0;
	int total_flashes = 0;
	int info_cursor = 0;
	int flash_cursor = 0;
	int i;

	if (!base_scene || !base_scene->camera_flashes)
		return;

	flash_data = base_scene->camera_flashes;

	/* Pass 1: count flashes per sector (temporarily stored as uintptr_t in sector->camera_flashes). */
	for (i = 0; i < flash_data->number_of_flashes; i++)
	{
		float fx = flash_data->positions[i * 3 + 0];
		float fz = flash_data->positions[i * 3 + 2];
		TRACK_SECTOR *sector = get_track_sector_from_position(fx, fz);

		if (sector)
		{
			uintptr_t count = (uintptr_t)sector->camera_flashes;
			sector->camera_flashes = (TRACK_CAMERA_FLASH_LIST *)(count + 1u);
		}
		else
		{
			set_error_location(TRACK_LD_FILE_PATH, 0xa58, 0);
			error_printf("Unable to find a track sector to put camera flashes");
		}
	}

	for (i = 0; i < track_data.number_of_sectors; i++)
	{
		uintptr_t count = (uintptr_t)track_data.sectors[i].camera_flashes;

		if (count != 0)
		{
			num_sectors_with_flashes++;
			total_flashes += (int)count;
		}
	}

	track_data.number_of_camera_flashes = total_flashes;
	if (num_sectors_with_flashes == 0 || total_flashes == 0)
	{
		track_data.camera_flashes_info_array = NULL;
		track_data.camera_flashes_array = NULL;
		return;
	}

	track_data.camera_flashes_info_array = safe_malloc_aligned_memory(
		track_data.instance_memory_pool,
		num_sectors_with_flashes * (int)sizeof(TRACK_CAMERA_FLASH_LIST),
		0);
	track_data.camera_flashes_array = (TRACK_CAMERA_FLASH *)safe_malloc_aligned_memory(
		track_data.instance_memory_pool,
		total_flashes * (int)sizeof(TRACK_CAMERA_FLASH),
		0);

	/* Pass 2: assign per-sector flash list slices and copy coordinates + initial random delay. */
	for (i = 0; i < track_data.number_of_sectors; i++)
	{
		TRACK_SECTOR *sector = &track_data.sectors[i];
		uintptr_t count = (uintptr_t)sector->camera_flashes;
		TRACK_CAMERA_FLASH_LIST *info_array = (TRACK_CAMERA_FLASH_LIST *)track_data.camera_flashes_info_array;
		TRACK_CAMERA_FLASH_LIST *list;
		int out_idx;
		int j;

		if (count == 0)
			continue;

		list = &info_array[info_cursor++];
		list->number_of_flashes = (int)count;
		list->flashes = &track_data.camera_flashes_array[flash_cursor];
		sector->camera_flashes = list;
		flash_cursor += (int)count;

		out_idx = 0;
		for (j = 0; j < flash_data->number_of_flashes; j++)
		{
			float fx = flash_data->positions[j * 3 + 0];
			float fy = flash_data->positions[j * 3 + 1];
			float fz = flash_data->positions[j * 3 + 2];
			TRACK_SECTOR *target = get_track_sector_from_position(fx, fz);

			if (target == sector && out_idx < list->number_of_flashes)
			{
				TRACK_CAMERA_FLASH *dst = &list->flashes[out_idx++];

				dst->x = fx;
				dst->y = fy;
				dst->z = fz;
				dst->delta_time = (float)TRACK_RANDOM_NUMBER() * (1.0f / 32767.0f) * 8.1f;
			}
		}
	}
}

/* Dec20: 0x00462bd0 */
void initialise_track_objects_texture_transforms(void)
{
	int i;
	int x;
	int z;

	initialise_track_texture_transformations();

	for (i = 0; i < track_data.number_of_huge_objects; i++)
		set_track_object_texture_transforms(track_data.huge_objects[i]);

	for (i = 0; i < track_data.number_of_animating_objects; i++)
		set_track_object_texture_transforms(track_data.animating_objects[i].instance);

	for (z = 0; z < track_data.sector_grid_height; z++)
	{
		for (x = 0; x < track_data.sector_grid_width; x++)
		{
			TRACK_SECTOR *sector = track_data.sector_grid[z][x];

			if (!sector)
				continue;

			for (i = 0; i < sector->number_of_objects; i++)
				set_track_object_texture_transforms(sector->objects[i].instance);

			{
				TRACK_MOVEABLE_OBJECT *m = sector->moveable_objects;

				while (m)
				{
					set_track_object_texture_transforms(m->instance);
					m = m->next;
				}
			}
		}
	}
}

/* Dec20: 0x00462d00 */
void initialise_track_animated_textures(void)
{
	char tex_name[256];
	int i;
	int j;

	for (i = 0; i < NUMBER_OF_TRACK_ANIMATED_TEXTURES; i++)
	{
		TRACK_ANIMATED_TEXTURE *anim = &track_data.animated_textures[i];
		object_3d_id_number target_id;

		anim->db = (TRACK_OBJECT_3D_DATABASE *)func_438680(track_data.database_id);
		anim->target_texture_index = -1;
		anim->current_index = 0;
		anim->number_of_source_textures = 0;
		anim->delta_time_counter = 0.0f;

		switch (i)
		{
			case 0:
				anim->time_period = 0.25f;
				break;
			case 1:
				anim->time_period = 0.125f;
				break;
			case 2:
				anim->time_period = 0.375f;
				break;
			case 3:
				anim->time_period = 0.1f;
				break;
			case 4:
			case 5:
			case 6:
				anim->time_period = 0.06f;
				break;
			case 7:
				anim->time_period = 3.0f;
				break;
			case 8:
				anim->time_period = 0.1875f;
				break;
			default:
				anim->time_period = 0.25f;
				break;
		}

		for (j = 0; j < TRACK_ANIMATED_TEXTURE_SOURCES; j++)
			anim->source_texture_indices[j] = -1;

		safe_sprintf(tex_name, sizeof(tex_name), "ANIMATED%d", i + 1);
		target_id = get_object_3d_texture_id_from_name(track_data.database_id, tex_name);
		if (OBJECT_3D_ID_VALID(target_id))
		{
			TEXTURE *target_tex = get_object_3d_texture_ptr_from_id(target_id);
			int in_objects = get_texture_in_texture_list(track_data.track_objects_textures, target_tex) ? 1 : 0;
			int in_translucent = get_texture_in_texture_list(track_data.track_translucent_textures, target_tex) ? 1 : 0;

			anim->target_texture_index = (int)((unsigned int)target_id >> 16);

			for (j = 0; j < TRACK_ANIMATED_TEXTURE_SOURCES; j++)
			{
				object_3d_id_number src_id;

				safe_sprintf(tex_name, sizeof(tex_name), "ANIMATED%d_%d", i + 1, j + 1);
				src_id = get_object_3d_texture_id_from_name(track_data.database_id, tex_name);
				if (OBJECT_3D_ID_VALID(src_id))
				{
					TEXTURE *src_tex = get_object_3d_texture_ptr_from_id(src_id);

					anim->number_of_source_textures = j + 1;
					anim->source_texture_indices[j] = (int)((unsigned int)src_id >> 16);

					if (in_objects)
						add_texture_to_texture_list(track_data.track_objects_textures, src_tex);
					if (in_translucent)
						add_texture_to_texture_list(track_data.track_translucent_textures, src_tex);
				}
				else
				{
					anim->source_texture_indices[j] = -1;
				}
			}
		}
	}
}

/* Dec20: 0x00463000 */
void initialise_track_light_flares(void)
{
	LD_OBJECT_3D_SCENE *scene = track_light_flares_scene;
	TRACK_LIGHT *cursor;
	int num_lights;
	int i;

	if (!scene)
	{
		track_lights.flare_texture = NULL;
		return;
	}

	num_lights = scene->number_of_placements;
	track_lights.number_of_lights = num_lights;
	if (num_lights > 0)
	{
		track_lights.lights = (TRACK_LIGHT *)safe_malloc_aligned_memory(
			track_data.memory_pool, num_lights * (int)sizeof(TRACK_LIGHT), 0);
	}
	else
	{
		track_lights.lights = NULL;
	}

	/* Pass 1: count lights per sector. */
	for (i = 0; i < num_lights; i++)
	{
		TRACK_OBJECT_PLACEMENT *p = &scene->placements[i];
		TRACK_SECTOR *sector = get_track_sector_from_position(p->x, p->z);

		if (sector)
			sector->data_20++;
	}

	/* Assign per-sector slices inside track_lights.lights and reset counts for Pass 2. */
	cursor = track_lights.lights;
	for (i = 0; i < track_data.number_of_sectors; i++)
	{
		TRACK_SECTOR *sec = &track_data.sectors[i];

		if (sec->data_20 > 0)
		{
			sec->lights = cursor;
			cursor += sec->data_20;
			sec->data_20 = 0;
		}
	}

	/* Pass 2: fill each sector's TRACK_LIGHT entries. */
	for (i = 0; i < num_lights; i++)
	{
		TRACK_OBJECT_PLACEMENT *p = &scene->placements[i];
		TRACK_SECTOR *sector = get_track_sector_from_position(p->x, p->z);

		if (sector)
		{
			TRACK_LIGHT *dst = &sector->lights[sector->data_20];

			dst->x = p->x;
			dst->y = p->y;
			dst->z = p->z;
			dst->data_c = p->heading;
			sector->data_20++;
		}
	}

	track_lights.flare_texture = get_object_3d_texture_from_name(track_data.database_id, "TRACK_LIGHT_FLARE");
}

/* Dec20: 0x00463160 */
void initialise_track_leaf_areas(void)
{
	LD_OBJECT_3D_SCENE *scene = track_falling_leaves_scene;
	int num_areas;
	int i;

	if (!scene)
	{
		set_number_of_leaf_areas(0);
		return;
	}

	num_areas = scene->number_of_placements;
	initialise_leaf_areas(num_areas);
	set_number_of_leaf_areas(num_areas);

	for (i = 0; i < num_areas; i++)
	{
		TRACK_OBJECT_PLACEMENT *p = &scene->placements[i];
		LD_OBJECT_3D_BOUNDS *bb;
		VIEWPOINT mat;
		VECTOR centre;
		VECTOR pos;
		VECTOR x_vec;
		VECTOR y_vec;
		VECTOR z_vec;

		get_4d_transformation_matrix(&mat, -p->heading, -p->pitch, p->roll, p->x, p->y, p->z);
		bb = get_object_3d_bounding_box(p->object);
		if (!bb)
			continue;

		centre.x = (bb->xmin + bb->xmax) * 0.5f;
		centre.y = (bb->ymin + bb->ymax) * 0.5f;
		centre.z = (bb->zmin + bb->zmax) * 0.5f;
		centre.w = 0.0f;
		multiply_4d_matrix_vector(&centre, &mat, &centre);

		pos.x = mat.position.x + centre.x;
		pos.y = mat.position.y + centre.y;
		pos.z = mat.position.z + centre.z;
		pos.w = mat.position.w + centre.w;

		x_vec = (VECTOR){ bb->xmax, 0.0f, 0.0f, 0.0f };
		y_vec = (VECTOR){ 0.0f, bb->ymax, 0.0f, 0.0f };
		z_vec = (VECTOR){ 0.0f, 0.0f, bb->zmax, 0.0f };

		multiply_4d_matrix_vector(&x_vec, &mat, &x_vec);
		multiply_4d_matrix_vector(&y_vec, &mat, &y_vec);
		multiply_4d_matrix_vector(&z_vec, &mat, &z_vec);

		/* Original call order: set_leaf_area(i, &pos, &z_vec, &y_vec, &x_vec). */
		set_leaf_area(i, &pos, &z_vec, &y_vec, &x_vec);
		reset_leaf_area(i);
	}
}
