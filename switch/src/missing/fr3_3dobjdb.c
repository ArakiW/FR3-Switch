/* Decompiled from retail Oct06 fr3.exe: 114_3dload.asm (\modules5\3d\3dobjdb.c)
 * Dec20 range 0x00438310..0x0043b77d (Oct06 delta +0x160).
 * 64-bit LP64 clean: unpacks ILP32 disk structs from 3dobjs.xbx & 3dobjdb.bin
 * into canonical LP64 OBJECT_3D_DATABASE / OBJECT_3D_SCENE / OBJECT_3D_GEOMETRY /
 * SUB_OBJECT_DATA / OBJECT_3D_CAMERA / SCENE_3D_JOINT structs with _Static_assert proofs.
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <windows.h>
#include <debug.h>
#include <memalloc.h>
#include <safemem.h>
#include <safestr.h>
#include <files.h>
#include <obj3d.h>
#include <vector.h>
#include <matrix.h>
#include <3dcamera.h>

#define MAX_3D_DATABASES 16
#define MAX_ASYNC_3D_LOADS 4
#define MAX_SCENE_TEX_TRANSFORMS 256

typedef struct {
    unsigned short flags;
    unsigned short texture;
    unsigned short number_of_points;
    unsigned short number_of_strips;
    unsigned short first_vertex;
    unsigned short number_of_vertices;
    unsigned short first_index;
    unsigned short number_of_indices;
} OBJECT_3D_SURFACE;

typedef struct {
    float xmin, xmax, ymin, ymax, zmin, zmax;
} OBJECT_3D_BOUNDS;

typedef struct {
    unsigned short number_of_surfaces;
    unsigned short flags;
    unsigned short *indices;
    OBJECT_3D_SURFACE *surfaces;
    char *points;
} OBJECT_3D_SURFACES_LP64;

/* Canonical LP64 OBJECT_3D_GEOMETRY (sizeof == 0x80) */
typedef struct {
    char unknown_0[0xc];
    float radius;
    OBJECT_3D_BOUNDS bounds;
    OBJECT_3D_SURFACES_LP64 opaque;
    OBJECT_3D_SURFACES_LP64 translucent;
    void *vertex_buffer;
    void *index_buffer;
    int unknown_50;
    int unknown_54;
} OBJECT_3D_GEOMETRY;

_Static_assert(__builtin_offsetof(OBJECT_3D_GEOMETRY, radius) == 0x0c, "GEOM.radius");
_Static_assert(__builtin_offsetof(OBJECT_3D_GEOMETRY, bounds) == 0x10, "GEOM.bounds");
_Static_assert(__builtin_offsetof(OBJECT_3D_GEOMETRY, opaque) == 0x28, "GEOM.opaque");
_Static_assert(__builtin_offsetof(OBJECT_3D_GEOMETRY, translucent) == 0x48, "GEOM.translucent");
_Static_assert(__builtin_offsetof(OBJECT_3D_GEOMETRY, vertex_buffer) == 0x68, "GEOM.vb");
_Static_assert(__builtin_offsetof(OBJECT_3D_GEOMETRY, index_buffer) == 0x70, "GEOM.ib");
_Static_assert(sizeof(OBJECT_3D_GEOMETRY) == 0x80, "GEOM sizeof");

typedef struct {
    unsigned short index;
    unsigned short sub_object;
} SUB_OBJECT_INDEX;

/* Canonical LP64 SUB_OBJECT_DATA / OBJECT_3D_SCENE_OBJECT (sizeof == 0x38) */
typedef struct SUB_OBJECT_DATA {
    object_3d_id_number geometry_id;
    unsigned char number_of_sub_objects;
    unsigned char number_of_named_sub_objects : 6;
    unsigned char visible : 1;
    unsigned char contributes_to_collision : 1;
    unsigned char named : 1;
    unsigned char unknown_6_1 : 7;
    unsigned char billboard : 1;
    unsigned char unknown_7_1 : 7;
    SUB_OBJECT_INDEX *sub_object_indices;
    float x, y, z;
    float heading, pitch, roll;
    struct SUB_OBJECT_DATA *parent;
    struct SUB_OBJECT_DATA *sub_objects;
} SUB_OBJECT_DATA;

_Static_assert(__builtin_offsetof(SUB_OBJECT_DATA, sub_object_indices) == 0x08, "SUBOBJ.indices");
_Static_assert(__builtin_offsetof(SUB_OBJECT_DATA, x) == 0x10, "SUBOBJ.x");
_Static_assert(__builtin_offsetof(SUB_OBJECT_DATA, parent) == 0x28, "SUBOBJ.parent");
_Static_assert(__builtin_offsetof(SUB_OBJECT_DATA, sub_objects) == 0x30, "SUBOBJ.sub_objects");
_Static_assert(sizeof(SUB_OBJECT_DATA) == 0x38, "SUBOBJ sizeof");

typedef struct {
    float x1, z1, x2, z2, x3, z3;
} COVERAGE_TRIANGLE;

typedef struct {
    int number_of_triangles;
    COVERAGE_TRIANGLE *triangles;
} COVERAGE_MESH;

typedef struct {
    unsigned int id;
    float data[6];
} SCENE_BOUNDARY_LINE;

typedef struct {
    int number_of_lines;
    SCENE_BOUNDARY_LINE *lines;
} SCENE_BOUNDARY;

typedef struct {
    float x, y, z;
} VECTOR3_3D;

typedef struct {
    int number_of_points;
    VECTOR3_3D *points;
} SCENE_BOUNDARY_POINTS;

typedef struct {
    unsigned int id;
    int index;
} SCENE_CAMERA_INDEX;

typedef struct {
    object_3d_id_number object;
    unsigned int sub_object;
    int data_8;
    float x, y, z;
    float heading, pitch, roll;
} SCENE_LINK;
_Static_assert(sizeof(SCENE_LINK) == 0x24, "SCENE_LINK sizeof");

typedef struct {
    VECTOR direction;
    VECTOR colour_unused;
    VECTOR position;
    VECTOR colour;
    VECTOR ambient;
    float squared_range;
    unsigned int light_index;
    int coverage_mesh;
} SCENE_LIGHT_DATA;
_Static_assert(sizeof(SCENE_LIGHT_DATA) == 0x5c, "SCENE_LIGHT_DATA sizeof");

typedef struct {
    unsigned int id;
    float data[6];
} SCENE_LOCATOR;
_Static_assert(sizeof(SCENE_LOCATOR) == 0x1c, "SCENE_LOCATOR sizeof");

typedef struct {
    unsigned int id;
    unsigned int scene_id;
} SCENE_SKEL_ANIM;
_Static_assert(sizeof(SCENE_SKEL_ANIM) == 0x08, "SCENE_SKEL_ANIM sizeof");

/* Matches modules5/3d/3djoint.c SCENE_3D_JOINT */
typedef struct SCENE_3D_JOINT {
    unsigned int unknown_0_0 : 1;
    unsigned int rotation_order : 4;
    unsigned int unknown_0_5 : 27;
    int index;
    object_3d_id_number id;
    int number_of_children;
    OBJECT_3D_ANIMATION *animation;
    VIEWPOINT bind_pose;
    VECTOR orientation[3];
    float x, y, z;
    float orientation_heading;
    float orientation_pitch;
    float orientation_roll;
    struct SCENE_3D_JOINT *children;
} SCENE_3D_JOINT;

/* Full LP64 OBJECT_3D_CAMERA (matches include/3dcamera.h, sizeof == 0x70) */
typedef struct {
    float x, y, z;
    float heading, pitch, roll;
    float focal_length;
    int position_control;
    int orientation_control;
    int zoom_control;
    int data_28[5];
    float min_field_of_view;
    float max_field_of_view;
    int data_44[4];
    unsigned int coverage_mesh_id;
    int unknown_58;
    float animation_timelength;
    OBJECT_3D_ANIMATION *animation;
    char *text;
} FULL_3D_CAMERA;
_Static_assert(__builtin_offsetof(FULL_3D_CAMERA, coverage_mesh_id) == 0x54, "CAM.cov");
_Static_assert(__builtin_offsetof(FULL_3D_CAMERA, animation) == 0x60, "CAM.anim");
_Static_assert(__builtin_offsetof(FULL_3D_CAMERA, text) == 0x68, "CAM.text");
_Static_assert(sizeof(FULL_3D_CAMERA) == 0x70, "CAM sizeof");

/* Canonical LP64 OBJECT_3D_SCENE (sizeof == 0x98) */
typedef struct {
    object_3d_id_number geometry_id;         /* 0x00 */
    short shadow_geometry;                   /* 0x04 */
    short collision_geometry;                /* 0x06 */
    short number_of_scene_links;             /* 0x08 */
    short total_number_of_sub_objects;       /* 0x0a */
    short number_of_joints;                  /* 0x0c */
    unsigned char number_of_texture_liveries;/* 0x0e */
    unsigned char number_of_texture_transforms;/* 0x0f */
    unsigned char number_of_cameras;         /* 0x10 */
    unsigned char number_of_approximations;  /* 0x11 */
    unsigned char number_of_lod_thresholds;  /* 0x12 */
    unsigned char number_of_root_joints;     /* 0x13 */
    unsigned char number_of_named_approximations; /* 0x14 */
    unsigned char number_of_sub_object_table_entries; /* 0x15 */
    unsigned char number_of_named_sub_objects; /* 0x16 */
    unsigned char number_of_lights : 6;      /* 0x17 */
    unsigned char has_boundary : 1;
    unsigned char no_hierarchy : 1;
    unsigned char number_of_locators;        /* 0x18 */
    unsigned char number_of_skel_anims;      /* 0x19 */
    unsigned char pad_1a[6];
    int *texture_liveries;                   /* 0x20 (o32 0x1c) */
    object_3d_id_number *texture_transform_ids; /* 0x28 (o32 0x20) */
    SCENE_BOUNDARY *boundary;                /* 0x30 (o32 0x24) */
    SCENE_BOUNDARY_POINTS *boundary_points;  /* 0x38 (o32 0x28) */
    SCENE_CAMERA_INDEX *cameras;             /* 0x40 (o32 0x2c) */
    SCENE_LINK *scene_links;                 /* 0x48 (o32 0x30) */
    void *sub_object_table;                  /* 0x50 (o32 0x34) */
    SCENE_LIGHT_DATA *lights;                /* 0x58 (o32 0x38) */
    SCENE_3D_JOINT *joints;                  /* 0x60 (o32 0x3c) */
    SCENE_LOCATOR *locators;                 /* 0x68 (o32 0x40) */
    SCENE_SKEL_ANIM *skel_anims;             /* 0x70 (o32 0x44) */
    float radius;                            /* 0x78 (o32 0x48) */
    float maximum_approximation_distance;    /* 0x7c (o32 0x4c) */
    float *lod_thresholds;                   /* 0x80 (o32 0x50) */
    SUB_OBJECT_INDEX *sub_object_indices;    /* 0x88 (o32 0x54) */
    union {
        SUB_OBJECT_DATA *sub_objects;
        object_3d_id_number *geometry_ids;
    } hierarchy;                             /* 0x90 (o32 0x58) */
} OBJECT_3D_SCENE;

_Static_assert(__builtin_offsetof(OBJECT_3D_SCENE, texture_liveries) == 0x20, "SCENE.liveries");
_Static_assert(__builtin_offsetof(OBJECT_3D_SCENE, cameras) == 0x40, "SCENE.cameras");
_Static_assert(__builtin_offsetof(OBJECT_3D_SCENE, lights) == 0x58, "SCENE.lights");
_Static_assert(__builtin_offsetof(OBJECT_3D_SCENE, joints) == 0x60, "SCENE.joints");
_Static_assert(__builtin_offsetof(OBJECT_3D_SCENE, locators) == 0x68, "SCENE.locators");
_Static_assert(__builtin_offsetof(OBJECT_3D_SCENE, skel_anims) == 0x70, "SCENE.skel_anims");
_Static_assert(__builtin_offsetof(OBJECT_3D_SCENE, radius) == 0x78, "SCENE.radius");
_Static_assert(__builtin_offsetof(OBJECT_3D_SCENE, lod_thresholds) == 0x80, "SCENE.lod");
_Static_assert(__builtin_offsetof(OBJECT_3D_SCENE, hierarchy) == 0x90, "SCENE.hierarchy");
_Static_assert(sizeof(OBJECT_3D_SCENE) == 0x98, "SCENE sizeof");

/* Canonical LP64 OBJECT_3D_DATABASE (sizeof == 0x1e0) */
typedef struct {
    int loaded;                              /* 0x000 (o32 0x000) */
    int id;                                  /* 0x004 (o32 0x004) */
    int ready;                               /* 0x008 (o32 0x008) */
    int unload_pending;                      /* 0x00c (o32 0x00c) */
    MEMORY_POOL pool;                        /* 0x010 (o32 0x010) */
    int pad_014;                             /* 0x014 (o32 0x014) */
    void *objects_file_mem;                  /* 0x018 (o32 0x018) */
    OBJECT_3D_SCENE *scenes;                 /* 0x020 (o32 0x01c) */
    OBJECT_3D_GEOMETRY *geometries;          /* 0x028 (o32 0x020) */
    FULL_3D_CAMERA *cameras;                 /* 0x030 (o32 0x024) */
    COVERAGE_MESH *coverage_meshes;          /* 0x038 (o32 0x028) */
    SCENE_LINK *scene_links_pool;            /* 0x040 (o32 0x02c) */
    SCENE_LIGHT_DATA *lights_pool;           /* 0x048 (o32 0x030) */
    SCENE_BOUNDARY *boundaries_pool;         /* 0x050 (o32 0x034) */
    SCENE_BOUNDARY_LINE *boundary_lines_pool;/* 0x058 (o32 0x038) */
    SCENE_3D_JOINT *joints_pool;             /* 0x060 (o32 0x03c) */
    SCENE_LOCATOR *locators_pool;            /* 0x068 (o32 0x040) */
    SCENE_SKEL_ANIM *skel_anims_pool;        /* 0x070 (o32 0x044) */
    OBJECT_3D_ANIMATION *anim_sets_pool;     /* 0x078 (o32 0x048) */
    OBJECT_3D_ANIMATION_CHANNEL *anim_channels_pool; /* 0x080 (o32 0x04c) */
    OBJECT_3D_KEYFRAME *anim_keyframes_pool; /* 0x088 (o32 0x050) */
    VECTOR3_3D *boundary_points_pool;        /* 0x090 (o32 0x054) */
    SCENE_BOUNDARY_POINTS *boundaries2_pool; /* 0x098 (o32 0x058) */
    SCENE_CAMERA_INDEX *camera_indices_pool; /* 0x0a0 (o32 0x05c) */
    SUB_OBJECT_DATA *sub_objects_pool;       /* 0x0a8 (o32 0x060) */
    SUB_OBJECT_INDEX *sub_object_indices_pool;/* 0x0b0 (o32 0x064) */
    object_3d_id_number *flat_geoms_pool;    /* 0x0b8 (o32 0x068) */
    char *quick_sub_object_search_pool;      /* 0x0c0 (o32 0x06c) */
    float *lod_thresholds_pool;              /* 0x0c8 (o32 0x070) */
    int *texture_liveries_pool;              /* 0x0d0 (o32 0x074) */
    unsigned int number_of_geometries;       /* 0x0d8 (o32 0x078) */
    unsigned int pad_0dc;
    void *surfaces_data;                     /* 0x0e0 (o32 0x07c) */
    void *indices_data;                      /* 0x0e8 (o32 0x080) */
    void *points_file_mem;                   /* 0x0f0 (o32 0x084) */
    char *information;                       /* 0x0f8 (o32 0x088) */
    char **scene_names;                      /* 0x100 (o32 0x08c) */
    char **sub_object_names;                 /* 0x108 (o32 0x090) */
    char **livery_names;                     /* 0x110 (o32 0x094) */
    char **texture_transform_names;          /* 0x118 (o32 0x098) */
    char **scene_link_type_names;            /* 0x120 (o32 0x09c) */
    char **camera_names;                     /* 0x128 (o32 0x0a0) */
    char **light_names;                      /* 0x130 (o32 0x0a4) */
    char **boundary_type_names;              /* 0x138 (o32 0x0a8) */
    char **joint_names;                      /* 0x140 (o32 0x0ac) */
    char **locator_names;                    /* 0x148 (o32 0x0b0) */
    char **skeletal_animation_names;         /* 0x150 (o32 0x0b4) */
    char *camera_strings_pool;               /* 0x158 (o32 0x0b8) */
    int number_of_scene_names;               /* 0x160 (o32 0x0bc) */
    int number_of_sub_object_names;          /* 0x164 (o32 0x0c0) */
    int number_of_livery_names;              /* 0x168 (o32 0x0c4) */
    int number_of_texture_transform_names;   /* 0x16c (o32 0x0c8) */
    int number_of_scene_link_type_names;     /* 0x170 (o32 0x0cc) */
    int number_of_camera_names;              /* 0x174 (o32 0x0d0) */
    int number_of_light_names;               /* 0x178 (o32 0x0d4) */
    int number_of_boundary_type_names;       /* 0x17c (o32 0x0d8) */
    int number_of_joint_names;               /* 0x180 (o32 0x0dc) */
    int number_of_locator_names;             /* 0x184 (o32 0x0e0) */
    int number_of_skeletal_animation_names;  /* 0x188 (o32 0x0e4) */
    int number_of_coverage_meshes;           /* 0x18c (o32 0x0e8) */
    int number_of_palettes;                  /* 0x190 (o32 0x0ec) */
    int number_of_textures;                  /* 0x194 (o32 0x0f0) */
    int unknown_f4;                          /* 0x198 (o32 0x0f4) */
    int pad_19c;
    void **textures;                         /* 0x1a0 (o32 0x0f8) */
    int unknown_fc;                          /* 0x1a8 (o32 0x0fc) */
    int pad_1ac;
    void *texture_information;               /* 0x1b0 (o32 0x100) */
    void *palettes;                          /* 0x1b8 (o32 0x104) */
    char **texture_names;                    /* 0x1c0 (o32 0x108) */
    void *texture_name_hashes;               /* 0x1c8 (o32 0x10c) */
    void **texture_hash_table;               /* 0x1d0 (o32 0x110) */
    object_3d_id_number *texture_transform_ids_pool; /* 0x1d8 (o32 0x114) */
} OBJECT_3D_DATABASE;

_Static_assert(__builtin_offsetof(OBJECT_3D_DATABASE, scenes) == 0x20, "DB.scenes");
_Static_assert(__builtin_offsetof(OBJECT_3D_DATABASE, geometries) == 0x28, "DB.geoms");
_Static_assert(__builtin_offsetof(OBJECT_3D_DATABASE, cameras) == 0x30, "DB.cameras");
_Static_assert(__builtin_offsetof(OBJECT_3D_DATABASE, coverage_meshes) == 0x38, "DB.cov");
_Static_assert(__builtin_offsetof(OBJECT_3D_DATABASE, number_of_geometries) == 0xd8, "DB.ngeoms");
_Static_assert(__builtin_offsetof(OBJECT_3D_DATABASE, information) == 0xf8, "DB.info");
_Static_assert(__builtin_offsetof(OBJECT_3D_DATABASE, textures) == 0x1a0, "DB.textures");
_Static_assert(__builtin_offsetof(OBJECT_3D_DATABASE, texture_transform_ids_pool) == 0x1d8, "DB.ttids");
_Static_assert(sizeof(OBJECT_3D_DATABASE) == 0x1e0, "DB sizeof");

typedef struct {
    MEMORY_POOL pool;
    int in_use;
    int status;
    object_3d_id_number db_id;
    OBJECT_3D_DATABASE *db;
    void *bininfo_data;
    void *textures_data;
    void *objs_data;
    void *objsp_data;
    void *db_bin_data;
    void *bininfo_handle;
    void *textures_handle;
    void *objs_handle;
    void *objsp_handle;
    void *db_bin_handle;
} ASYNC_3D_LOAD;

/* External engine functions */
extern void *add_asynchronous_file_load(MEMORY_POOL pool, char *filename, int compressed, void *unused);
extern void *get_asynchronous_file_data(void *handle);
extern int is_asynchronous_file_load_finished(void *handle);
extern void cancel_asynchronous_file_load(void *handle);
extern void add_asynchronous_file_update(void (*fn)(void *), void *user_data);
extern void remove_asynchronous_file_update(void (*fn)(void *));
extern void update_asynchronous_file_system(int mode);
extern void asynchronous_file_system_idle(void);
extern int free_file_memory(MEMORY_POOL pool, void *data);
extern void func_413b20(void (*release)(void), void (*restore)(void));
extern void abort_rendering_system(void);
extern char *initialise_3d_objects_info(MEMORY_POOL pool, OBJECT_3D_DATABASE *db, char *file_mem);
extern void deinitialise_3d_objects_info(MEMORY_POOL pool, OBJECT_3D_DATABASE *db);
extern void load_object_3d_textures(MEMORY_POOL pool, OBJECT_3D_DATABASE *db, void *void_data, unsigned int storage);
extern void unload_object_3d_textures(MEMORY_POOL pool, OBJECT_3D_DATABASE *db);
extern void create_object_3d_database_buffers(MEMORY_POOL pool, OBJECT_3D_DATABASE *db);
extern void destroy_object_3d_database_buffers(MEMORY_POOL pool, OBJECT_3D_DATABASE *db);
extern void initialise_scene_visible_sub_objects(object_3d_id_number scene_id);
extern void initialise_scene_bounding_sub_objects(object_3d_id_number scene_id);
extern char *initialise_scene_quick_sub_object_search(object_3d_id_number scene_id, char *memory_ptr, int *unique_mem, int *total_mem);
extern void set_scene_3d_joint_bind_pose(SCENE_3D_JOINT *joint);
extern void FUN_00434f60(VIEWPOINT *m, int rotation_order, float heading, float pitch, float roll, float x, float y, float z);
extern void engine_bezier_create(ANIMATION_CURVE *animCurve, float *x, float *y);
extern void engine_hermite_create(ANIMATION_CURVE *animCurve, float *x, float *y);
extern OBJECT_3D_SURFACE *func_440ec0(OBJECT_3D_SURFACE *surface);

extern OBJECT_3D_SURFACE *data_7ba4ec;
extern int data_7ba4b8;

/* Strong globals (override weak stubs) */
VECTOR data_751a1c = { 1.0f, 1.0f, 1.0f, 1.0f };
static float s_light_extra[6];
void *data_58faac = NULL;
OBJECT_3D_DATABASE data_751b40[MAX_3D_DATABASES];

static ASYNC_3D_LOAD s_async_loads[MAX_ASYNC_3D_LOADS];
static int s_next_db_gen = 0;
static int s_db_system_initialised = 0;
static int s_joint_counter = 0;

/* Temporary cursors used during parse_3d_database (mirrors 0x752cc0..0x752d08) */
static OBJECT_3D_DATABASE *s_cur_db = NULL;
static object_3d_id_number s_cur_db_id = 0;
static SCENE_CAMERA_INDEX *s_cur_cam_idx = NULL;
static SCENE_LINK *s_cur_scene_link = NULL;
static SCENE_LIGHT_DATA *s_cur_light = NULL;
static SUB_OBJECT_DATA *s_cur_sub_obj = NULL;
static SUB_OBJECT_INDEX *s_cur_sub_idx = NULL;
static object_3d_id_number *s_cur_flat_geom = NULL;
static int *s_cur_livery = NULL;
static float *s_cur_lod = NULL;
static SCENE_BOUNDARY *s_cur_bound = NULL;
static SCENE_BOUNDARY_LINE *s_cur_bound_line = NULL;
static SCENE_BOUNDARY_POINTS *s_cur_bound2 = NULL;
static VECTOR3_3D *s_cur_bound_pt = NULL;
static SCENE_3D_JOINT *s_cur_joint = NULL;
static SCENE_LOCATOR *s_cur_locator = NULL;
static SCENE_SKEL_ANIM *s_cur_skel_anim = NULL;
static SUB_OBJECT_DATA *s_scene_sub_cur = NULL;
static SUB_OBJECT_INDEX *s_scene_subidx_cur = NULL;

static inline uint32_t rd_u32(const unsigned char **p) {
    uint32_t v;
    memcpy(&v, *p, 4);
    *p += 4;
    return v;
}
static inline int32_t rd_i32(const unsigned char **p) {
    return (int32_t)rd_u32(p);
}
static inline uint16_t rd_u16(const unsigned char **p) {
    uint16_t v;
    memcpy(&v, *p, 2);
    *p += 2;
    return v;
}
static inline float rd_f32(const unsigned char **p) {
    float v;
    memcpy(&v, *p, 4);
    *p += 4;
    return v;
}
static inline object_3d_id_number make_id(object_3d_id_number base_db_id, unsigned int type, unsigned int index) {
    return (object_3d_id_number)((base_db_id & 0x0FFFu) | ((type & 0xFu) << 12) | ((index & 0xFFFFu) << 16));
}

/* Forward declarations */
void func_43aaa0(MEMORY_POOL pool, object_3d_id_number id, int deferred);
OBJECT_3D_SURFACE *func_43a8a0(OBJECT_3D_SURFACE *surface);
static void async_3d_load_update(void *unused);

/* FUNCTION: 0x438310 */
void func_438310(void) {
    data_751a1c.x = 1.0f;
    data_751a1c.y = 1.0f;
    data_751a1c.z = 1.0f;
    data_751a1c.w = 1.0f;
    s_light_extra[0] = 1.0f;
    s_light_extra[1] = 1.0f;
}

/* FUNCTION: 0x438390 */
void func_438390(float r, float g, float b, float a) {
    data_751a1c.x = r;
    data_751a1c.y = g;
    data_751a1c.z = b;
    data_751a1c.w = a;
}

/* FUNCTION: 0x4383c0 */
void func_4383c0(void) {
    data_58faac = NULL;
}

/* FUNCTION: 0x4383d0 */
void func_4383d0(void *light) {
    data_58faac = light;
    if (light) {
        *(int *)((char *)light + 0x3c) = 0;
        *(int *)((char *)light + 0x40) = 0;
    }
}

static void release_all_3d_databases(void) {
    MEMORY_POOL tmp = get_temporary_memory_pool();
    for (int i = 0; i < MAX_3D_DATABASES; i++) {
        if (data_751b40[i].loaded) {
            destroy_object_3d_database_buffers(tmp, &data_751b40[i]);
        }
    }
}

static void restore_all_3d_databases(void) {
    for (int i = 0; i < MAX_3D_DATABASES; i++) {
        if (data_751b40[i].loaded) {
            create_object_3d_database_buffers(data_751b40[i].pool, &data_751b40[i]);
        }
    }
}

/* FUNCTION: 0x438400 */
void func_438400(void) {
    s_next_db_gen = 0;
    memset(data_751b40, 0, sizeof(data_751b40));
    memset(s_async_loads, 0, sizeof(s_async_loads));
    add_asynchronous_file_update(async_3d_load_update, NULL);
    func_413b20(release_all_3d_databases, restore_all_3d_databases);
    s_db_system_initialised = 1;
}

/* FUNCTION: 0x438480 */
void func_438480(void) {
    remove_asynchronous_file_update(async_3d_load_update);
    for (int i = 0; i < MAX_3D_DATABASES; i++) {
        if (data_751b40[i].loaded) {
            object_3d_id_number id = (object_3d_id_number)((data_751b40[i].id & 0xff) | ((i & 0xf) << 8));
            func_43aaa0(data_751b40[i].pool, id, 0);
        }
    }
    s_db_system_initialised = 0;
}

static OBJECT_3D_DATABASE *alloc_database_slot(object_3d_id_number *out_id) {
    for (int i = 0; i < MAX_3D_DATABASES; i++) {
        if (!data_751b40[i].loaded) {
            OBJECT_3D_DATABASE *db = &data_751b40[i];
            int gen = s_next_db_gen++;
            while (s_next_db_gen >= 0xff) s_next_db_gen -= 0xff;
            memset(db, 0, sizeof(*db));
            db->loaded = 1;
            db->id = gen;
            db->ready = 0;
            db->unload_pending = 0;
            *out_id = (object_3d_id_number)((gen & 0xff) | ((i & 0xf) << 8));
            return db;
        }
    }
    set_error_location("\\modules5\\3d\\3dobjdb.c", 0x191, 0);
    error_printf("Trying to load a 3d object database, but no free databases!");
    *out_id = -1;
    return NULL;
}

/* FUNCTION: 0x438680 */
OBJECT_3D_DATABASE *func_438680(object_3d_id_number id) {
    int slot = ((unsigned int)id >> 8) & 0xf;
    return &data_751b40[slot];
}

/* FUNCTION: 0x4386b0 */
OBJECT_3D_SCENE *func_4386b0(object_3d_id_number id) {
    int slot = ((unsigned int)id >> 8) & 0xf;
    unsigned int idx = (unsigned int)id >> 16;
    if (!data_751b40[slot].scenes) return NULL;
    return &data_751b40[slot].scenes[idx];
}

/* FUNCTION: 0x4386f0 */
OBJECT_3D_GEOMETRY *func_4386f0(object_3d_id_number id) {
    unsigned int idx = (unsigned int)id >> 16;
    if (!idx) return NULL;
    int slot = ((unsigned int)id >> 8) & 0xf;
    if (!data_751b40[slot].geometries) return NULL;
    return &data_751b40[slot].geometries[idx];
}

static ASYNC_3D_LOAD *alloc_async_slot(void) {
    for (int i = 0; i < MAX_ASYNC_3D_LOADS; i++) {
        if (!s_async_loads[i].in_use) {
            return &s_async_loads[i];
        }
    }
    return NULL;
}

static ASYNC_3D_LOAD *find_async_slot(object_3d_id_number id) {
    for (int i = 0; i < MAX_ASYNC_3D_LOADS; i++) {
        if (s_async_loads[i].in_use && s_async_loads[i].db_id == id) {
            return &s_async_loads[i];
        }
    }
    return NULL;
}

extern void fr3_switch_log(const char *fmt, ...);

/* FUNCTION: 0x4387a0 */
object_3d_id_number func_4387a0(MEMORY_POOL pool, char *filename) {
    char path[512];
    ASYNC_3D_LOAD *slot = alloc_async_slot();
    if (!slot) return -1;
    memset(slot, 0, sizeof(*slot));
    slot->pool = pool;
    slot->in_use = 1;
    slot->status = 1;
    slot->db = alloc_database_slot(&slot->db_id);
    if (!slot->db) {
        slot->in_use = 0;
        return -1;
    }
    slot->db->ready = 0;

    safe_sprintf(path, sizeof(path), "%s\\%s", filename, "bininfo.bin");
    slot->bininfo_handle = add_asynchronous_file_load(pool, path, 0, 0);

    safe_sprintf(path, sizeof(path), "%s\\%s", filename, "textures.dxt");
    slot->textures_handle = add_asynchronous_file_load(pool, path, 1, 0);

    safe_sprintf(path, sizeof(path), "%s\\%s", filename, "3dobjs.xbx");
    slot->objs_handle = add_asynchronous_file_load(pool, path, 1, 0);

    safe_sprintf(path, sizeof(path), "%s\\%s", filename, "3dobjsp.xbx");
    slot->objsp_handle = add_asynchronous_file_load(pool, path, 1, 0);

    safe_sprintf(path, sizeof(path), "%s\\%s", filename, "3dobjdb.bin");
    slot->db_bin_handle = add_asynchronous_file_load(pool, path, 0, 0);

    return slot->db_id;
}

/* FUNCTION: 0x438950 */
int func_438950(object_3d_id_number id) {
    return func_438680(id)->ready != 0;
}

/* FUNCTION: 0x438740 */
object_3d_id_number func_438740(MEMORY_POOL pool, char *filename) {
    set_error_location("\\modules5\\3d\\3dobjdb.c", 0x20d, 0);
    object_3d_id_number id = func_4387a0(pool, filename);
    while (!func_438950(id)) {
        update_asynchronous_file_system(1);
        asynchronous_file_system_idle();
        Sleep(5);
    }
    return id;
}

/* FUNCTION: 0x43a8a0 */
OBJECT_3D_SURFACE *func_43a8a0(OBJECT_3D_SURFACE *surface) {
    unsigned char *b = (unsigned char *)surface;
    unsigned char *p = b + 0x10;
    if (b[1] & 0x08) p += 0x14;
    if (b[1] & 0x01) p += 4;
    if (surface->texture == 0xffff || (b[0] & 0x02) || (b[0] & 0x04)) p += 4;
    if (b[0] & 0x08) p += 4;
    if (b[0] & 0x10) p += 4;
    if (b[0] & 0x40) p += 4;
    if (b[0] & 0x80) p += 4;
    return (OBJECT_3D_SURFACE *)p;
}

static const unsigned char *parse_joint_recursive(SCENE_3D_JOINT *joint, const unsigned char *p) {
    uint32_t flags_raw = rd_u32(&p);
    memcpy(joint, &flags_raw, 4);
    joint->index = rd_i32(&p);
    int32_t name_idx = rd_i32(&p);
    joint->number_of_children = rd_i32(&p);
    int32_t anim_idx = rd_i32(&p);
    /* Temporarily store anim_idx as intptr_t; resolved after anim_sets_pool is loaded! */
    joint->animation = (OBJECT_3D_ANIMATION *)(intptr_t)anim_idx;

    joint->bind_pose.xv.x = rd_f32(&p);
    joint->bind_pose.xv.y = rd_f32(&p);
    joint->bind_pose.xv.z = rd_f32(&p);
    joint->bind_pose.xv.w = rd_f32(&p);
    joint->bind_pose.yv.x = rd_f32(&p);
    joint->bind_pose.yv.y = rd_f32(&p);
    joint->bind_pose.yv.z = rd_f32(&p);
    joint->bind_pose.yv.w = rd_f32(&p);
    joint->bind_pose.zv.x = rd_f32(&p);
    joint->bind_pose.zv.y = rd_f32(&p);
    joint->bind_pose.zv.z = rd_f32(&p);
    joint->bind_pose.zv.w = rd_f32(&p);
    joint->bind_pose.position.x = rd_f32(&p);
    joint->bind_pose.position.y = rd_f32(&p);
    joint->bind_pose.position.z = rd_f32(&p);
    joint->bind_pose.position.w = rd_f32(&p);

    set_scene_3d_joint_bind_pose(joint);

    joint->x = rd_f32(&p);
    joint->y = rd_f32(&p);
    joint->z = rd_f32(&p);
    joint->orientation_heading = rd_f32(&p);
    joint->orientation_pitch = rd_f32(&p);
    joint->orientation_roll = rd_f32(&p);

    VIEWPOINT orient_m;
    FUN_00434f60(&orient_m, joint->rotation_order,
                 joint->orientation_heading, joint->orientation_pitch, joint->orientation_roll,
                 0.0f, 0.0f, 0.0f);
    joint->orientation[0] = orient_m.xv;
    joint->orientation[1] = orient_m.yv;
    joint->orientation[2] = orient_m.zv;

    if (name_idx == -1) {
        joint->id = -1;
    } else {
        joint->id = make_id(s_cur_db_id, 0x0c, (unsigned int)name_idx);
    }

    s_joint_counter++;
    joint->children = NULL;
    if (joint->number_of_children > 0) {
        joint->children = s_cur_joint;
        s_cur_joint += joint->number_of_children;
        for (int i = 0; i < joint->number_of_children; i++) {
            p = parse_joint_recursive(&joint->children[i], p);
        }
    }
    return p;
}

static const unsigned char *parse_sub_object_recursive(const unsigned char *p, SUB_OBJECT_DATA *parent, SUB_OBJECT_DATA *dst) {
    dst->parent = parent;
    uint32_t geom_idx = rd_u32(&p);
    dst->geometry_id = make_id(s_cur_db_id, 3, geom_idx);

    uint32_t flags = rd_u32(&p);
    dst->visible = flags & 1;
    dst->billboard = (flags >> 1) & 1;
    dst->named = 0;
    dst->contributes_to_collision = 0;

    dst->x = rd_f32(&p);
    dst->y = rd_f32(&p);
    dst->z = rd_f32(&p);
    dst->heading = rd_f32(&p);
    dst->pitch = rd_f32(&p);
    dst->roll = rd_f32(&p);

    uint32_t num_named = rd_u32(&p);
    dst->number_of_named_sub_objects = (unsigned char)(num_named & 0x3f);
    dst->sub_object_indices = NULL;
    if (num_named > 0) {
        dst->sub_object_indices = s_scene_subidx_cur;
        s_scene_subidx_cur += dst->number_of_named_sub_objects;
        for (unsigned int i = 0; i < dst->number_of_named_sub_objects; i++) {
            uint32_t name_i = rd_u32(&p);
            uint32_t sub_i = rd_u32(&p);
            dst->sub_object_indices[i].index = (unsigned short)name_i;
            dst->sub_object_indices[i].sub_object = (unsigned short)sub_i;
        }
    }

    uint32_t num_children = rd_u32(&p);
    dst->number_of_sub_objects = (unsigned char)num_children;
    dst->sub_objects = NULL;
    if (num_children > 0) {
        dst->sub_objects = s_scene_sub_cur;
        s_scene_sub_cur += dst->number_of_sub_objects;
        for (unsigned int i = 0; i < dst->number_of_sub_objects; i++) {
            p = parse_sub_object_recursive(p, dst, &dst->sub_objects[i]);
        }
    }
    return p;
}

static void add_unique_tex_transform(object_3d_id_number *list, int *count, object_3d_id_number id) {
    unsigned int idx = (unsigned int)id >> 16;
    for (int i = 0; i < *count; i++) {
        if (((unsigned int)list[i] >> 16) == idx) return;
    }
    if (*count < MAX_SCENE_TEX_TRANSFORMS) {
        list[*count] = id;
        (*count)++;
    }
}

static void collect_geom_tex_transforms(object_3d_id_number geom_id, object_3d_id_number *list, int *count) {
    OBJECT_3D_GEOMETRY *geom = func_4386f0(geom_id);
    if (!geom) return;

    data_7ba4ec = geom->opaque.surfaces;
    for (int i = 0; i < geom->opaque.number_of_surfaces; i++) {
        func_440ec0(data_7ba4ec);
        if (((unsigned char *)data_7ba4ec)[1] & 1) {
            object_3d_id_number tt_id = make_id(geom_id, 9, (unsigned int)data_7ba4b8);
            add_unique_tex_transform(list, count, tt_id);
        }
        data_7ba4ec = func_43a8a0(data_7ba4ec);
    }

    data_7ba4ec = geom->translucent.surfaces;
    for (int i = 0; i < geom->translucent.number_of_surfaces; i++) {
        func_440ec0(data_7ba4ec);
        if (((unsigned char *)data_7ba4ec)[1] & 1) {
            object_3d_id_number tt_id = make_id(geom_id, 9, (unsigned int)data_7ba4b8);
            add_unique_tex_transform(list, count, tt_id);
        }
        data_7ba4ec = func_43a8a0(data_7ba4ec);
    }
}

static void collect_subobj_tex_transforms(SUB_OBJECT_DATA *sub, object_3d_id_number *list, int *count) {
    collect_geom_tex_transforms(sub->geometry_id, list, count);
    for (int i = 0; i < sub->number_of_sub_objects; i++) {
        collect_subobj_tex_transforms(&sub->sub_objects[i], list, count);
    }
}

static void build_scene_texture_transform_lists(MEMORY_POOL pool, OBJECT_3D_DATABASE *db, int num_scenes) {
    object_3d_id_number temp_ids[MAX_SCENE_TEX_TRANSFORMS];
    object_3d_id_number *pool_buf = NULL;
    db->texture_transform_ids_pool = NULL;

    for (int pass = 0; pass < 2; pass++) {
        int total = 0;
        for (int s = 0; s < num_scenes; s++) {
            OBJECT_3D_SCENE *scene = &db->scenes[s];
            int count = 0;
            if (scene->number_of_lod_thresholds) {
                for (int k = 0; k < scene->number_of_lod_thresholds; k++) {
                    if (scene->no_hierarchy)
                        collect_geom_tex_transforms(scene->hierarchy.geometry_ids[k], temp_ids, &count);
                    else
                        collect_subobj_tex_transforms(&scene->hierarchy.sub_objects[k], temp_ids, &count);
                }
            } else if (scene->no_hierarchy) {
                for (int k = 0; k < scene->number_of_approximations; k++) {
                    collect_geom_tex_transforms(scene->hierarchy.geometry_ids[k], temp_ids, &count);
                }
            } else {
                collect_geom_tex_transforms(scene->geometry_id, temp_ids, &count);
                for (int k = 0; k < scene->number_of_approximations; k++) {
                    collect_subobj_tex_transforms(&scene->hierarchy.sub_objects[k], temp_ids, &count);
                }
            }
            if (pass == 1) {
                scene->number_of_texture_transforms = (unsigned char)count;
                if (count > 0) {
                    scene->texture_transform_ids = pool_buf + total;
                    memcpy(scene->texture_transform_ids, temp_ids, (size_t)count * sizeof(object_3d_id_number));
                } else {
                    scene->texture_transform_ids = NULL;
                }
            }
            total += count;
        }
        if (pass == 0) {
            if (total == 0) return;
            pool_buf = (object_3d_id_number *)safe_malloc_aligned_memory(pool, total * (int)sizeof(object_3d_id_number), 0);
            db->texture_transform_ids_pool = pool_buf;
        }
    }
}

static char *align4_ptr(char *p) {
    return (char *)(((uintptr_t)p + 3u) & ~(uintptr_t)3u);
}

static object_3d_id_number parse_3d_database(MEMORY_POOL pool, ASYNC_3D_LOAD *async) {
    OBJECT_3D_DATABASE *db = async->db;
    s_cur_db = db;
    s_cur_db_id = async->db_id;
    db->pool = pool;

    /* 1. bininfo.bin -> string tables */
    initialise_3d_objects_info(pool, db, (char *)async->bininfo_data);

    /* 2. textures.dxt -> GPU textures (storage = 2 = TEXTURE_DATA_COMPRESSED) */
    load_object_3d_textures(pool, db, async->textures_data, 2);

    /* 3. 3dobjs.xbx + 3dobjsp.xbx -> unpack ILP32 DiskGeom32 into LP64 OBJECT_3D_GEOMETRY */
    db->points_file_mem = NULL;
    db->objects_file_mem = async->objs_data;
    unsigned char *objs_base = (unsigned char *)async->objs_data;
    int32_t num_geoms = 0;
    memcpy(&num_geoms, objs_base, 4);
    db->number_of_geometries = (unsigned int)num_geoms;

    unsigned char *disk_geoms = objs_base + 4;
    OBJECT_3D_SURFACE *surf_stream = (OBJECT_3D_SURFACE *)(disk_geoms + (size_t)num_geoms * 0x58);
    db->surfaces_data = surf_stream;

    OBJECT_3D_GEOMETRY *geoms = NULL;
    if (num_geoms > 0) {
        geoms = (OBJECT_3D_GEOMETRY *)safe_malloc_aligned_memory(pool, num_geoms * (int)sizeof(OBJECT_3D_GEOMETRY), 0);
        memset(geoms, 0, (size_t)num_geoms * sizeof(OBJECT_3D_GEOMETRY));
    }
    db->geometries = geoms;

    int total_surfaces = 0;
    for (int i = 0; i < num_geoms; i++) {
        unsigned char *dg = disk_geoms + (size_t)i * 0x58;
        memcpy(geoms[i].unknown_0, dg, 0x28); /* unknown_0[0xc], radius, bounds[6] */
        memcpy(&geoms[i].opaque.number_of_surfaces, dg + 0x28, 2);
        memcpy(&geoms[i].opaque.flags, dg + 0x2a, 2);
        memcpy(&geoms[i].translucent.number_of_surfaces, dg + 0x38, 2);
        memcpy(&geoms[i].translucent.flags, dg + 0x3a, 2);
        memcpy(&geoms[i].unknown_50, dg + 0x50, 4);
        memcpy(&geoms[i].unknown_54, dg + 0x54, 4);
        total_surfaces += geoms[i].opaque.number_of_surfaces + geoms[i].translucent.number_of_surfaces;
    }

    /* Advance past all packed surface headers to find indices stream */
    OBJECT_3D_SURFACE *surf_end = surf_stream;
    for (int i = 0; i < total_surfaces; i++) {
        surf_end = func_43a8a0(surf_end);
    }
    db->indices_data = surf_end;
    db->points_file_mem = async->objsp_data;

    OBJECT_3D_SURFACE *cur_surf = surf_stream;
    unsigned char *cur_idx = (unsigned char *)surf_end;
    char *cur_pts = (char *)async->objsp_data;

    for (int i = 0; i < num_geoms; i++) {
        /* Opaque surfaces */
        if (geoms[i].opaque.number_of_surfaces == 0) {
            geoms[i].opaque.indices = NULL;
            geoms[i].opaque.surfaces = NULL;
            geoms[i].opaque.points = NULL;
        } else {
            geoms[i].opaque.surfaces = cur_surf;
            geoms[i].opaque.indices = (unsigned short *)cur_idx;
            geoms[i].opaque.points = cur_pts;
            for (int s = 0; s < geoms[i].opaque.number_of_surfaces; s++) {
                unsigned char *sb = (unsigned char *)cur_surf;
                int nstrips = cur_surf->number_of_strips;
                for (int k = 0; k < nstrips; k++) {
                    unsigned short slen;
                    memcpy(&slen, cur_idx, 2);
                    cur_idx += 2 + (int)slen * 2;
                }
                int npts = cur_surf->number_of_points;
                cur_pts = align4_ptr(cur_pts + npts * 12);
                if (sb[1] & 0x08) cur_pts = align4_ptr(cur_pts + npts * 20);
                cur_pts = align4_ptr(cur_pts + npts * 4);
                if (cur_surf->texture != 0xffff) cur_pts = align4_ptr(cur_pts + npts * 4);
                if (sb[0] & 0x80) cur_pts = align4_ptr(cur_pts + npts * 4);
                if (sb[0] & 0x40) cur_pts = align4_ptr(cur_pts + npts * 4);
                cur_surf = func_43a8a0(cur_surf);
            }
        }
        /* Translucent surfaces */
        if (geoms[i].translucent.number_of_surfaces == 0) {
            geoms[i].translucent.indices = NULL;
            geoms[i].translucent.surfaces = NULL;
            geoms[i].translucent.points = NULL;
        } else {
            geoms[i].translucent.indices = (unsigned short *)cur_idx;
            geoms[i].translucent.surfaces = cur_surf;
            geoms[i].translucent.points = cur_pts;
            for (int s = 0; s < geoms[i].translucent.number_of_surfaces; s++) {
                unsigned char *sb = (unsigned char *)cur_surf;
                int nstrips = cur_surf->number_of_strips;
                for (int k = 0; k < nstrips; k++) {
                    unsigned short slen;
                    memcpy(&slen, cur_idx, 2);
                    cur_idx += 2 + (int)slen * 2;
                }
                int npts = cur_surf->number_of_points;
                cur_pts = align4_ptr(cur_pts + npts * 12);
                if (sb[1] & 0x08) cur_pts = align4_ptr(cur_pts + npts * 20);
                cur_pts = align4_ptr(cur_pts + npts * 4);
                if (cur_surf->texture != 0xffff) cur_pts = align4_ptr(cur_pts + npts * 4);
                if (sb[0] & 0x40) cur_pts = align4_ptr(cur_pts + npts * 4);
                if (sb[0] & 0x80) cur_pts = align4_ptr(cur_pts + npts * 4);
                cur_surf = func_43a8a0(cur_surf);
            }
        }
    }

    /* Clear bit 0x20 on opaque flags byte for all geometries */
    for (int i = 0; i < num_geoms; i++) {
        geoms[i].opaque.flags &= (unsigned short)~0x0020u;
    }

    /* 4. Parse 3dobjdb.bin */
    const unsigned char *p = (const unsigned char *)async->db_bin_data;
    int32_t version = rd_i32(&p);
    int32_t num_scenes = rd_i32(&p);
    int32_t total_cam_indices = rd_i32(&p);
    int32_t total_scene_links = rd_i32(&p);
    int32_t total_lights = rd_i32(&p);
    int32_t total_boundaries = rd_i32(&p);
    int32_t total_boundary_lines = rd_i32(&p);
    int32_t total_boundaries2 = rd_i32(&p);
    int32_t total_boundary2_pts = rd_i32(&p);
    int32_t total_sub_objects = rd_i32(&p);
    int32_t total_sub_indices = rd_i32(&p);
    int32_t total_flat_geoms = rd_i32(&p);
    int32_t total_liveries = rd_i32(&p);
    int32_t total_lods = rd_i32(&p);
    int32_t total_joints = rd_i32(&p);
    int32_t total_anim_sets = rd_i32(&p);
    int32_t total_locators = rd_i32(&p);
    int32_t total_skel_anims = (version > 0x11) ? rd_i32(&p) : 0;

    db->scenes = (OBJECT_3D_SCENE *)safe_malloc_aligned_memory(pool, (num_scenes + 1) * (int)sizeof(OBJECT_3D_SCENE), 0);
    memset(db->scenes, 0, (size_t)(num_scenes + 1) * sizeof(OBJECT_3D_SCENE));

    db->camera_indices_pool = total_cam_indices ? (SCENE_CAMERA_INDEX *)safe_malloc_aligned_memory(pool, total_cam_indices * (int)sizeof(SCENE_CAMERA_INDEX), 0) : NULL;
    db->scene_links_pool = total_scene_links ? (SCENE_LINK *)safe_malloc_aligned_memory(pool, total_scene_links * (int)sizeof(SCENE_LINK), 0) : NULL;
    db->lights_pool = total_lights ? (SCENE_LIGHT_DATA *)safe_malloc_aligned_memory(pool, total_lights * (int)sizeof(SCENE_LIGHT_DATA), 0) : NULL;
    if (total_boundaries) {
        db->boundary_lines_pool = (SCENE_BOUNDARY_LINE *)safe_malloc_aligned_memory(pool, total_boundary_lines * (int)sizeof(SCENE_BOUNDARY_LINE), 0);
        db->boundaries_pool = (SCENE_BOUNDARY *)safe_malloc_aligned_memory(pool, total_boundaries * (int)sizeof(SCENE_BOUNDARY), 0);
    }
    if (total_boundaries2) {
        db->boundary_points_pool = (VECTOR3_3D *)safe_malloc_aligned_memory(pool, total_boundary2_pts * (int)sizeof(VECTOR3_3D), 0);
        db->boundaries2_pool = (SCENE_BOUNDARY_POINTS *)safe_malloc_aligned_memory(pool, total_boundaries2 * (int)sizeof(SCENE_BOUNDARY_POINTS), 0);
    }
    db->sub_objects_pool = total_sub_objects ? (SUB_OBJECT_DATA *)safe_malloc_aligned_memory(pool, total_sub_objects * (int)sizeof(SUB_OBJECT_DATA), 0) : NULL;
    db->sub_object_indices_pool = total_sub_indices ? (SUB_OBJECT_INDEX *)safe_malloc_aligned_memory(pool, total_sub_indices * (int)sizeof(SUB_OBJECT_INDEX), 0) : NULL;
    db->flat_geoms_pool = total_flat_geoms ? (object_3d_id_number *)safe_malloc_aligned_memory(pool, total_flat_geoms * (int)sizeof(object_3d_id_number), 0) : NULL;
    db->texture_liveries_pool = total_liveries ? (int *)safe_malloc_aligned_memory(pool, total_liveries * (int)sizeof(int), 0) : NULL;
    db->lod_thresholds_pool = total_lods ? (float *)safe_malloc_aligned_memory(pool, total_lods * (int)sizeof(float), 0) : NULL;
    db->joints_pool = total_joints ? (SCENE_3D_JOINT *)safe_malloc_aligned_memory(pool, total_joints * (int)sizeof(SCENE_3D_JOINT), 0) : NULL;
    db->locators_pool = total_locators ? (SCENE_LOCATOR *)safe_malloc_aligned_memory(pool, total_locators * (int)sizeof(SCENE_LOCATOR), 0) : NULL;
    db->skel_anims_pool = total_skel_anims ? (SCENE_SKEL_ANIM *)safe_malloc_aligned_memory(pool, total_skel_anims * (int)sizeof(SCENE_SKEL_ANIM), 0) : NULL;

    s_cur_cam_idx = db->camera_indices_pool;
    s_cur_scene_link = db->scene_links_pool;
    s_cur_light = db->lights_pool;
    s_cur_sub_obj = db->sub_objects_pool;
    s_cur_sub_idx = db->sub_object_indices_pool;
    s_cur_flat_geom = db->flat_geoms_pool;
    s_cur_livery = db->texture_liveries_pool;
    s_cur_lod = db->lod_thresholds_pool;
    s_cur_bound = db->boundaries_pool;
    s_cur_bound_line = db->boundary_lines_pool;
    s_cur_bound2 = db->boundaries2_pool;
    s_cur_bound_pt = db->boundary_points_pool;
    s_cur_joint = db->joints_pool;
    s_cur_locator = db->locators_pool;
    s_cur_skel_anim = db->skel_anims_pool;

    for (int sc = 0; sc < num_scenes; sc++) {
        for (int k = 0; k < 4; k++) {
            if (rd_i32(&p) != -1) {
                set_error_location("\\modules5\\3d\\3dobjdb.c", 0x555, 0);
                error_printf("3d objects scene definitions file is corrupted");
            }
        }
        int32_t scene_index = rd_i32(&p);
        object_3d_id_number scene_id = (object_3d_id_number)((s_cur_db_id & 0x0000FFFFu) | (((unsigned int)scene_index & 0xFFFFu) << 16));
        OBJECT_3D_SCENE *scene = &db->scenes[scene_index];

        /* Lights */
        uint32_t nlights = rd_u32(&p);
        scene->number_of_lights = (unsigned char)(nlights & 0x3f);
        if (scene->number_of_lights > 0) {
            scene->lights = s_cur_light;
            s_cur_light += scene->number_of_lights;
            for (unsigned int i = 0; i < scene->number_of_lights; i++) {
                SCENE_LIGHT_DATA *lt = &scene->lights[i];
                lt->direction.x = rd_f32(&p); lt->direction.y = rd_f32(&p); lt->direction.z = rd_f32(&p); lt->direction.w = 0.0f;
                lt->colour_unused.x = rd_f32(&p); lt->colour_unused.y = rd_f32(&p); lt->colour_unused.z = rd_f32(&p); lt->colour_unused.w = 0.0f;
                lt->colour.x = rd_f32(&p); lt->colour.y = rd_f32(&p); lt->colour.z = rd_f32(&p); lt->colour.w = rd_f32(&p);
                lt->ambient.x = rd_f32(&p); lt->ambient.y = rd_f32(&p); lt->ambient.z = rd_f32(&p); lt->ambient.w = rd_f32(&p);
                lt->colour_unused.w = rd_f32(&p);
                lt->light_index = rd_u32(&p);
                lt->coverage_mesh = rd_i32(&p);
                lt->squared_range = rd_f32(&p);
                lt->position.x = rd_f32(&p); lt->position.y = rd_f32(&p); lt->position.z = rd_f32(&p); lt->position.w = 0.0f;
            }
        }

        /* Boundary lines */
        int32_t nblines = rd_i32(&p);
        if (nblines != 0) {
            scene->has_boundary = 1;
            scene->boundary = s_cur_bound++;
            scene->boundary->number_of_lines = nblines;
            scene->boundary->lines = s_cur_bound_line;
            s_cur_bound_line += nblines;
            for (int i = 0; i < nblines; i++) {
                uint32_t btype = rd_u32(&p);
                scene->boundary->lines[i].id = make_id(s_cur_db_id, 0x0b, btype);
                for (int f = 0; f < 6; f++) scene->boundary->lines[i].data[f] = rd_f32(&p);
            }
        } else {
            scene->has_boundary = 0;
            scene->boundary = NULL;
        }

        /* Boundary 2 points */
        int32_t nbpts = rd_i32(&p);
        if (nbpts != 0) {
            scene->boundary_points = s_cur_bound2++;
            scene->boundary_points->number_of_points = nbpts;
            scene->boundary_points->points = s_cur_bound_pt;
            for (int i = 0; i < nbpts; i++) {
                s_cur_bound_pt[i].x = rd_f32(&p);
                s_cur_bound_pt[i].y = rd_f32(&p);
                s_cur_bound_pt[i].z = rd_f32(&p);
            }
            s_cur_bound_pt += nbpts;
        } else {
            scene->boundary_points = NULL;
        }

        /* Cameras */
        uint32_t ncams = rd_u32(&p);
        scene->number_of_cameras = (unsigned char)ncams;
        scene->cameras = NULL;
        if (scene->number_of_cameras > 0) {
            scene->cameras = s_cur_cam_idx;
            s_cur_cam_idx += scene->number_of_cameras;
            for (int i = 0; i < scene->number_of_cameras; i++) {
                uint32_t cname = rd_u32(&p);
                int32_t cidx = rd_i32(&p);
                scene->cameras[i].id = make_id(s_cur_db_id, 6, cname);
                scene->cameras[i].index = cidx;
            }
        }

        /* Scene links (placements) */
        uint32_t nlinks = rd_u32(&p);
        scene->number_of_scene_links = (short)nlinks;
        scene->scene_links = NULL;
        if (scene->number_of_scene_links > 0) {
            scene->scene_links = s_cur_scene_link;
            for (int i = 0; i < scene->number_of_scene_links; i++) {
                SCENE_LINK *lk = s_cur_scene_link++;
                uint32_t obj_idx = rd_u32(&p);
                uint16_t type_idx = rd_u16(&p);
                uint16_t flags_16 = rd_u16(&p);
                lk->object = make_id(s_cur_db_id, 2, obj_idx);
                lk->sub_object = make_id(s_cur_db_id, 0x0a, type_idx);
                lk->data_8 = flags_16;
                lk->x = rd_f32(&p); lk->y = rd_f32(&p); lk->z = rd_f32(&p);
                lk->heading = rd_f32(&p); lk->pitch = rd_f32(&p); lk->roll = rd_f32(&p);
            }
        }

        /* Scene flags */
        uint32_t sc_flags = rd_u32(&p);
        scene->no_hierarchy = sc_flags & 1;

        /* Locators (flag bit 2) */
        if (sc_flags & 4) {
            int32_t nloc = rd_i32(&p);
            scene->number_of_locators = (unsigned char)nloc;
            scene->locators = s_cur_locator;
            for (int i = 0; i < nloc; i++) {
                SCENE_LOCATOR *loc = s_cur_locator++;
                for (int f = 0; f < 6; f++) loc->data[f] = rd_f32(&p);
                uint32_t loc_name = rd_u32(&p);
                loc->id = make_id(s_cur_db_id, 0x0d, loc_name);
            }
        }

        /* Joints (flag bit 1) */
        if (sc_flags & 2) {
            scene->number_of_joints = (short)rd_u32(&p);
            scene->number_of_root_joints = (unsigned char)rd_u32(&p);
            scene->joints = s_cur_joint;
            s_cur_joint += scene->number_of_root_joints;
            for (int i = 0; i < scene->number_of_root_joints; i++) {
                p = parse_joint_recursive(&scene->joints[i], p);
            }
        }

        /* Skeletal animations (flag bit 3) */
        scene->number_of_skel_anims = 0;
        if (sc_flags & 8) {
            scene->number_of_skel_anims = (unsigned char)rd_u32(&p);
            scene->skel_anims = s_cur_skel_anim;
            s_cur_skel_anim += scene->number_of_skel_anims;
            for (int i = 0; i < scene->number_of_skel_anims; i++) {
                uint32_t anim_name = rd_u32(&p);
                uint32_t anim_scene = rd_u32(&p);
                scene->skel_anims[i].id = make_id(s_cur_db_id, 0x0e, anim_name);
                scene->skel_anims[i].scene_id = make_id(s_cur_db_id, 2, anim_scene);
            }
        }

        /* LOD thresholds */
        scene->lod_thresholds = NULL;
        scene->number_of_lod_thresholds = (unsigned char)rd_u32(&p);
        if (scene->number_of_lod_thresholds > 0) {
            scene->lod_thresholds = s_cur_lod;
            for (int i = 0; i < scene->number_of_lod_thresholds; i++) {
                scene->lod_thresholds[i] = rd_f32(&p);
            }
            s_cur_lod += scene->number_of_lod_thresholds;
        }

        /* Sub-object counts for this scene */
        int32_t sc_total_subs = rd_i32(&p);
        int32_t sc_named_subs = rd_i32(&p);
        s_scene_sub_cur = NULL;
        s_scene_subidx_cur = NULL;
        if (sc_named_subs > 0) {
            s_scene_subidx_cur = s_cur_sub_idx;
            s_cur_sub_idx += sc_named_subs;
        }
        if (sc_total_subs > 0) {
            s_scene_sub_cur = s_cur_sub_obj;
            s_cur_sub_obj += sc_total_subs;
        }
        scene->number_of_named_sub_objects = (unsigned char)sc_named_subs;
        scene->total_number_of_sub_objects = (short)sc_total_subs;

        /* Texture liveries */
        scene->texture_liveries = NULL;
        scene->number_of_texture_liveries = (unsigned char)rd_u32(&p);
        if (scene->number_of_texture_liveries > 0) {
            scene->texture_liveries = s_cur_livery;
            s_cur_livery += scene->number_of_texture_liveries;
            for (int i = 0; i < scene->number_of_texture_liveries; i++) {
                scene->texture_liveries[i] = rd_i32(&p);
            }
        }

        /* Main geometry, shadow geometry, collision geometry */
        uint32_t main_geom = rd_u32(&p);
        scene->geometry_id = make_id(s_cur_db_id, 3, main_geom);
        scene->shadow_geometry = (short)rd_u32(&p);
        if (scene->shadow_geometry > 0 && scene->shadow_geometry < num_geoms) {
            db->geometries[scene->shadow_geometry].opaque.flags |= 0x0020u;
        }
        scene->collision_geometry = (short)rd_u32(&p);

        /* Named root approximations */
        scene->sub_object_indices = NULL;
        scene->number_of_named_approximations = (unsigned char)rd_u32(&p);
        if (scene->number_of_named_approximations > 0) {
            scene->sub_object_indices = s_scene_subidx_cur;
            s_scene_subidx_cur += scene->number_of_named_approximations;
            for (int i = 0; i < scene->number_of_named_approximations; i++) {
                uint32_t name_i = rd_u32(&p);
                uint32_t sub_i = rd_u32(&p);
                scene->sub_object_indices[i].index = (unsigned short)name_i;
                scene->sub_object_indices[i].sub_object = (unsigned short)sub_i;
            }
        }

        /* Approximations / hierarchy */
        scene->number_of_approximations = (unsigned char)rd_u32(&p);
        if (scene->number_of_approximations > 0) {
            if (scene->no_hierarchy) {
                scene->hierarchy.geometry_ids = s_cur_flat_geom;
                s_cur_flat_geom += scene->number_of_approximations;
                for (int i = 0; i < scene->number_of_approximations; i++) {
                    uint32_t gidx = rd_u32(&p);
                    scene->hierarchy.geometry_ids[i] = make_id(s_cur_db_id, 3, gidx);
                }
            } else {
                scene->hierarchy.sub_objects = s_scene_sub_cur;
                s_scene_sub_cur += scene->number_of_approximations;
                for (int i = 0; i < scene->number_of_approximations; i++) {
                    p = parse_sub_object_recursive(p, NULL, &scene->hierarchy.sub_objects[i]);
                }
            }
        }

        initialise_scene_visible_sub_objects(scene_id);
        initialise_scene_bounding_sub_objects(scene_id);
    }

    /* Quick sub-object search tables across all scenes */
    db->quick_sub_object_search_pool = NULL;
    int quick_total = 0;
    for (int sc = 0; sc < num_scenes; sc++) {
        int u_mem = 0, t_mem = 0;
        initialise_scene_quick_sub_object_search(make_id(s_cur_db_id, 2, (unsigned int)sc), NULL, &u_mem, &t_mem);
        quick_total += u_mem + t_mem;
    }
    if (quick_total > 0) {
        char *qmem = (char *)safe_malloc_aligned_memory(pool, quick_total, 0);
        db->quick_sub_object_search_pool = qmem;
        for (int sc = 0; sc < num_scenes; sc++) {
            qmem = initialise_scene_quick_sub_object_search(make_id(s_cur_db_id, 2, (unsigned int)sc), qmem, NULL, NULL);
        }
    }

    /* Scene texture transform ID lists */
    build_scene_texture_transform_lists(pool, db, num_scenes);

    /* Animation sets (curves for joints & cameras) */
    if (total_anim_sets > 0) {
        int32_t total_channels = rd_i32(&p);
        int32_t total_keyframes = rd_i32(&p);

        db->anim_sets_pool = (OBJECT_3D_ANIMATION *)safe_malloc_aligned_memory(pool, total_anim_sets * (int)sizeof(OBJECT_3D_ANIMATION), 0);
        db->anim_channels_pool = (OBJECT_3D_ANIMATION_CHANNEL *)safe_malloc_aligned_memory(pool, total_channels * (int)sizeof(OBJECT_3D_ANIMATION_CHANNEL), 0);
        db->anim_keyframes_pool = (OBJECT_3D_KEYFRAME *)safe_malloc_aligned_memory(pool, total_keyframes * (int)sizeof(OBJECT_3D_KEYFRAME), 0);

        int ch_off = 0;
        for (int i = 0; i < total_anim_sets; i++) {
            int32_t nch = rd_i32(&p);
            db->anim_sets_pool[i].number_of_channels = nch;
            db->anim_sets_pool[i].channels = &db->anim_channels_pool[ch_off];
            ch_off += nch;
        }
        int kf_off = 0;
        for (int i = 0; i < total_channels; i++) {
            uint16_t nkf = rd_u16(&p);
            unsigned char d4 = *p++;
            unsigned char tp = *p++;
            db->anim_channels_pool[i].number_of_keyframes = nkf;
            db->anim_channels_pool[i].current_keyframe = 0;
            db->anim_channels_pool[i].data_4 = d4;
            db->anim_channels_pool[i].type = tp;
            db->anim_channels_pool[i].keyframes = &db->anim_keyframes_pool[kf_off];
            kf_off += nkf;
        }
        for (int i = 0; i < total_keyframes; i++) {
            OBJECT_3D_KEYFRAME *kf = &db->anim_keyframes_pool[i];
            kf->time = rd_f32(&p);
            kf->value = rd_f32(&p);
            /* Raw tangents temporarily stored inside curve fields, matching 0x43a0a0..0x43a0d7 */
            kf->curve.fX1 = rd_f32(&p);        /* in_tx @ +0x0c (temporarily) */
            kf->curve.fX4 = rd_f32(&p);        /* in_ty @ +0x10 */
            kf->curve.fCoeff[0] = rd_f32(&p);  /* out_tx @ +0x14 */
            kf->curve.fCoeff[1] = rd_f32(&p);  /* out_ty @ +0x18 */
        }
        /* Wait: re-verify raw keyframe layout at 0x43a090..0x43a29a:
         * On disk each keyframe is 6 floats: time(+0), value(+4), in_dx(+8), in_dy(+c), out_dx(+10), out_dy(+14)!
         * Wait: in OBJECT_3D_KEYFRAME: +0=time, +4=value, +8=flags(4B), +0xc=fX1, +0x10=fX4, +0x14=fCoeff[0], ...
         * Look at 0x43a09c..0x43a0d7: it wrote the 6 floats to +0x00, +0x04, +0x08, +0x0c, +0x10, +0x14 of kf!
         * Then at 0x43a135..0x43a29a it reads kf[j] (+0, +4, +0x10, +0x14) and kf[j+1] (+0, +4, +8, +0xc)
         * BEFORE overwriting kf[j].curve at +0x08! Let's use clean temp storage so we don't alias curve bytes! */
        /* Note: we already read all 6 floats into temporary fields; let's re-unpack cleanly! */
        const unsigned char *kf_disk = p - (size_t)total_keyframes * 24;
        for (int c = 0; c < total_channels; c++) {
            OBJECT_3D_ANIMATION_CHANNEL *ch = &db->anim_channels_pool[c];
            ptrdiff_t base_kf = ch->keyframes - db->anim_keyframes_pool;
            for (int j = 0; j < (int)ch->number_of_keyframes - 1; j++) {
                float k0[6], k1[6];
                memcpy(k0, kf_disk + (size_t)(base_kf + j) * 24, 24);
                memcpy(k1, kf_disk + (size_t)(base_kf + j + 1) * 24, 24);
                OBJECT_3D_KEYFRAME *kf = &ch->keyframes[j];
                kf->time = k0[0];
                kf->value = k0[1];
                memset(&kf->curve, 0, sizeof(kf->curve));
                if (k0[4] == 0.0f && k0[5] == 0.0f) {
                    kf->curve.is_step = 1;
                    kf->curve.is_weighted = 0;
                } else {
                    float cx[4], cy[4];
                    const float third = 1.0f / 3.0f;
                    cx[0] = k0[0];
                    cy[0] = k0[1];
                    cx[1] = k0[0] + k0[4] * third;
                    cy[1] = k0[1] + k0[5] * third;
                    cx[3] = k1[0];
                    cy[3] = k1[1];
                    cx[2] = k1[0] - k1[2] * third;
                    cy[2] = k1[1] - k1[3] * third;
                    kf->curve.is_step = 0;
                    kf->curve.is_weighted = ch->data_4 & 1;
                    if (kf->curve.is_weighted)
                        engine_bezier_create(&kf->curve, cx, cy);
                    else
                        engine_hermite_create(&kf->curve, cx, cy);
                }
            }
            if (ch->number_of_keyframes > 0) {
                float kl[6];
                int last = ch->number_of_keyframes - 1;
                memcpy(kl, kf_disk + (size_t)(base_kf + last) * 24, 24);
                ch->keyframes[last].time = kl[0];
                ch->keyframes[last].value = kl[1];
                memset(&ch->keyframes[last].curve, 0, sizeof(ch->keyframes[last].curve));
            }
        }
    }

    /* Resolve joint animation indices -> OBJECT_3D_ANIMATION * pointers */
    for (int i = 0; i < total_joints; i++) {
        int32_t anim_idx = (int32_t)(intptr_t)db->joints_pool[i].animation;
        if (anim_idx == -1 || !db->anim_sets_pool)
            db->joints_pool[i].animation = NULL;
        else
            db->joints_pool[i].animation = &db->anim_sets_pool[anim_idx];
    }

    /* Coverage meshes */
    int32_t num_cov = rd_i32(&p);
    int32_t total_cov_tris = rd_i32(&p);
    db->number_of_coverage_meshes = num_cov;
    if (num_cov > 0) {
        db->coverage_meshes = (COVERAGE_MESH *)safe_malloc_aligned_memory(pool, num_cov * (int)sizeof(COVERAGE_MESH), 0);
        COVERAGE_TRIANGLE *tri_pool = (COVERAGE_TRIANGLE *)safe_malloc_aligned_memory(pool, total_cov_tris * (int)sizeof(COVERAGE_TRIANGLE), 0);
        COVERAGE_TRIANGLE *tri_cur = tri_pool;
        for (int i = 0; i < num_cov; i++) {
            int32_t ntris = rd_i32(&p);
            db->coverage_meshes[i].number_of_triangles = ntris;
            db->coverage_meshes[i].triangles = tri_cur;
            for (int t = 0; t < ntris; t++) {
                tri_cur[t].x1 = rd_f32(&p);
                tri_cur[t].z1 = rd_f32(&p);
                tri_cur[t].x2 = rd_f32(&p);
                tri_cur[t].z2 = rd_f32(&p);
                tri_cur[t].x3 = rd_f32(&p);
                tri_cur[t].z3 = rd_f32(&p);
            }
            tri_cur += ntris;
        }
    } else {
        db->coverage_meshes = NULL;
    }

    /* Cameras */
    int32_t num_cams = rd_i32(&p);
    int32_t total_cam_str_bytes = rd_i32(&p);
    if (num_cams > 0) {
        db->cameras = (FULL_3D_CAMERA *)safe_malloc_aligned_memory(pool, num_cams * (int)sizeof(FULL_3D_CAMERA), 0);
        memset(db->cameras, 0, (size_t)num_cams * sizeof(FULL_3D_CAMERA));
        db->camera_strings_pool = total_cam_str_bytes ? (char *)safe_malloc_aligned_memory(pool, total_cam_str_bytes, 0) : NULL;
        char *str_cur = db->camera_strings_pool;
        for (int i = 0; i < num_cams; i++) {
            FULL_3D_CAMERA *cam = &db->cameras[i];
            uint32_t cov_idx = rd_u32(&p);
            cam->coverage_mesh_id = (s_cur_db_id & 0x0000FFFFu) | ((cov_idx & 0xFFFFu) << 16);
            cam->unknown_58 = rd_i32(&p);
            int32_t slen = rd_i32(&p);
            if (slen > 0 && str_cur) {
                cam->text = str_cur;
                memcpy(str_cur, p, (size_t)slen);
                p += slen;
                str_cur += slen;
            } else {
                cam->text = NULL;
            }
            int32_t anim_idx = rd_i32(&p);
            cam->animation = NULL;
            cam->animation_timelength = 0.0f;
            if (anim_idx != -1 && db->anim_sets_pool) {
                cam->animation = &db->anim_sets_pool[anim_idx];
                float max_t = 0.0f;
                for (int c = 0; c < cam->animation->number_of_channels; c++) {
                    OBJECT_3D_ANIMATION_CHANNEL *ch = &cam->animation->channels[c];
                    if (ch->number_of_keyframes > 0) {
                        float t = ch->keyframes[ch->number_of_keyframes - 1].time;
                        if (t > max_t) max_t = t;
                    }
                }
                cam->animation_timelength = max_t;
            }
            cam->position_control = rd_i32(&p);
            cam->orientation_control = rd_i32(&p);
            cam->zoom_control = rd_i32(&p);
            for (int k = 0; k < 5; k++) cam->data_28[k] = rd_i32(&p);
            cam->min_field_of_view = rd_f32(&p);
            cam->max_field_of_view = rd_f32(&p);
            for (int k = 0; k < 4; k++) cam->data_44[k] = rd_i32(&p);
            cam->x = rd_f32(&p);
            cam->y = rd_f32(&p);
            cam->z = rd_f32(&p);
            cam->heading = rd_f32(&p);
            cam->pitch = rd_f32(&p);
            cam->roll = rd_f32(&p);
            cam->focal_length = rd_f32(&p);
        }
    }

    /* 5. Build GPU vertex & index buffers for all geometries in database */
    create_object_3d_database_buffers(pool, db);

    s_cur_db_id = (object_3d_id_number)((s_cur_db_id & 0x0FFFu) | 0x1000u);
    db->ready = 1;
    return s_cur_db_id;
}

static void unload_database_now(MEMORY_POOL pool, object_3d_id_number id) {
    OBJECT_3D_DATABASE *db = func_438680(id);
    s_cur_db = db;
    abort_rendering_system();
    destroy_object_3d_database_buffers(pool, db);

    if (db->texture_transform_ids_pool) { safe_free(pool, db->texture_transform_ids_pool); db->texture_transform_ids_pool = NULL; }
    if (db->coverage_meshes) {
        if (db->coverage_meshes[0].triangles) safe_free(pool, db->coverage_meshes[0].triangles);
        safe_free(pool, db->coverage_meshes);
        db->coverage_meshes = NULL;
    }
    if (db->camera_indices_pool) { safe_free(pool, db->camera_indices_pool); db->camera_indices_pool = NULL; }
    if (db->camera_strings_pool) { safe_free(pool, db->camera_strings_pool); db->camera_strings_pool = NULL; }
    if (db->anim_sets_pool) { safe_free(pool, db->anim_sets_pool); db->anim_sets_pool = NULL; }
    if (db->anim_channels_pool) { safe_free(pool, db->anim_channels_pool); db->anim_channels_pool = NULL; }
    if (db->anim_keyframes_pool) { safe_free(pool, db->anim_keyframes_pool); db->anim_keyframes_pool = NULL; }
    if (db->scene_links_pool) { safe_free(pool, db->scene_links_pool); db->scene_links_pool = NULL; }
    if (db->lights_pool) { safe_free(pool, db->lights_pool); db->lights_pool = NULL; }
    if (db->boundary_points_pool) { safe_free(pool, db->boundary_points_pool); db->boundary_points_pool = NULL; }
    if (db->boundaries2_pool) { safe_free(pool, db->boundaries2_pool); db->boundaries2_pool = NULL; }
    if (db->boundaries_pool) { safe_free(pool, db->boundaries_pool); db->boundaries_pool = NULL; }
    if (db->boundary_lines_pool) { safe_free(pool, db->boundary_lines_pool); db->boundary_lines_pool = NULL; }
    if (db->sub_objects_pool) { safe_free(pool, db->sub_objects_pool); db->sub_objects_pool = NULL; }
    if (db->sub_object_indices_pool) { safe_free(pool, db->sub_object_indices_pool); db->sub_object_indices_pool = NULL; }
    if (db->flat_geoms_pool) { safe_free(pool, db->flat_geoms_pool); db->flat_geoms_pool = NULL; }
    if (db->quick_sub_object_search_pool) { safe_free(pool, db->quick_sub_object_search_pool); db->quick_sub_object_search_pool = NULL; }
    if (db->texture_liveries_pool) { safe_free(pool, db->texture_liveries_pool); db->texture_liveries_pool = NULL; }
    if (db->lod_thresholds_pool) { safe_free(pool, db->lod_thresholds_pool); db->lod_thresholds_pool = NULL; }
    if (db->joints_pool) { safe_free(pool, db->joints_pool); db->joints_pool = NULL; }
    if (db->locators_pool) { safe_free(pool, db->locators_pool); db->locators_pool = NULL; }
    if (db->skel_anims_pool) { safe_free(pool, db->skel_anims_pool); db->skel_anims_pool = NULL; }
    if (db->scenes) { safe_free(pool, db->scenes); db->scenes = NULL; }
    if (db->geometries) { safe_free(pool, db->geometries); db->geometries = NULL; }
    if (db->cameras) { safe_free(pool, db->cameras); db->cameras = NULL; }
    if (db->objects_file_mem) { free_file_memory(pool, db->objects_file_mem); db->objects_file_mem = NULL; }
    db->surfaces_data = NULL;
    db->indices_data = NULL;
    if (db->points_file_mem) { free_file_memory(pool, db->points_file_mem); db->points_file_mem = NULL; }
    unload_object_3d_textures(pool, db);
    deinitialise_3d_objects_info(pool, db);
    memset(db, 0, sizeof(*db));
    s_cur_db = NULL;
}

static void cancel_async_load(ASYNC_3D_LOAD *slot) {
    if (slot->bininfo_handle) { cancel_asynchronous_file_load(slot->bininfo_handle); slot->bininfo_handle = 0; }
    if (slot->textures_handle) { cancel_asynchronous_file_load(slot->textures_handle); slot->textures_handle = 0; }
    if (slot->objs_handle) { cancel_asynchronous_file_load(slot->objs_handle); slot->objs_handle = 0; }
    if (slot->objsp_handle) { cancel_asynchronous_file_load(slot->objsp_handle); slot->objsp_handle = 0; }
    if (slot->db_bin_handle) { cancel_asynchronous_file_load(slot->db_bin_handle); slot->db_bin_handle = 0; }

    if (slot->bininfo_data) { safe_free(slot->pool, slot->bininfo_data); slot->bininfo_data = NULL; }
    if (slot->textures_data) { safe_free(slot->pool, slot->textures_data); slot->textures_data = NULL; }
    if (slot->objs_data) { safe_free(slot->pool, slot->objs_data); slot->objs_data = NULL; }
    if (slot->objsp_data) { safe_free(slot->pool, slot->objsp_data); slot->objsp_data = NULL; }
    if (slot->db_bin_data) { safe_free(slot->pool, slot->db_bin_data); slot->db_bin_data = NULL; }

    if (slot->db) {
        memset(slot->db, 0, sizeof(*slot->db));
        slot->db = NULL;
    }
    slot->db_id = -1;
    slot->status = 0;
    slot->in_use = 0;
}

/* FUNCTION: 0x43aaa0 */
void func_43aaa0(MEMORY_POOL pool, object_3d_id_number id, int deferred) {
    OBJECT_3D_DATABASE *db = func_438680(id);
    s_cur_db = db;
    if (db->ready) {
        if (deferred) {
            db->unload_pending = 1;
            return;
        }
        unload_database_now(pool, id);
        return;
    }
    ASYNC_3D_LOAD *slot = find_async_slot(id);
    if (!slot) return;
    if (slot->status == 1) {
        cancel_async_load(slot);
    } else if (slot->status == 2) {
        set_error_location("\\modules5\\3d\\3dobjdb.c", 0xaa2, 0);
        error_printf("Illegal status of asynchronous 3d loading");
    } else if (slot->status == 3) {
        set_error_location("\\modules5\\3d\\3dobjdb.c", 0xaad, 0);
        error_printf("Trying to unload a previously unloaded object 3d database");
    } else {
        set_error_location("\\modules5\\3d\\3dobjdb.c", 0xab4, 0);
        error_printf("Unknown status of asynchronous 3d loading");
    }
}

static int poll_async_slot(ASYNC_3D_LOAD *slot) {
    if (!slot->bininfo_data && slot->bininfo_handle) {
        slot->bininfo_data = get_asynchronous_file_data(slot->bininfo_handle);
        if (slot->bininfo_data) {
            if (is_asynchronous_file_load_finished(slot->bininfo_handle))
                slot->bininfo_handle = 0;
            else {
                set_error_location("\\modules5\\3d\\3dobjdb.c", 0xcfc, 0);
                error_printf("Error loading database");
            }
        }
    }
    if (!slot->textures_data && slot->textures_handle) {
        slot->textures_data = get_asynchronous_file_data(slot->textures_handle);
        if (slot->textures_data) {
            if (is_asynchronous_file_load_finished(slot->textures_handle))
                slot->textures_handle = 0;
            else {
                set_error_location("\\modules5\\3d\\3dobjdb.c", 0xd0d, 0);
                error_printf("Error loading database");
            }
        }
    }
    if (!slot->objs_data && slot->objs_handle) {
        slot->objs_data = get_asynchronous_file_data(slot->objs_handle);
        if (slot->objs_data) {
            if (is_asynchronous_file_load_finished(slot->objs_handle))
                slot->objs_handle = 0;
            else {
                set_error_location("\\modules5\\3d\\3dobjdb.c", 0xd1e, 0);
                error_printf("Error loading database");
            }
        }
    }
    if (!slot->objsp_data && slot->objsp_handle) {
        slot->objsp_data = get_asynchronous_file_data(slot->objsp_handle);
        if (slot->objsp_data) {
            if (is_asynchronous_file_load_finished(slot->objsp_handle))
                slot->objsp_handle = 0;
            else {
                set_error_location("\\modules5\\3d\\3dobjdb.c", 0xd2f, 0);
                error_printf("Error loading database");
            }
        }
    }
    if (!slot->db_bin_data && slot->db_bin_handle) {
        slot->db_bin_data = get_asynchronous_file_data(slot->db_bin_handle);
        if (slot->db_bin_data) {
            if (is_asynchronous_file_load_finished(slot->db_bin_handle))
                slot->db_bin_handle = 0;
            else {
                set_error_location("\\modules5\\3d\\3dobjdb.c", 0xd40, 0);
                error_printf("Error loading database");
            }
        }
    }
    return (slot->bininfo_data && slot->textures_data && slot->objs_data && slot->objsp_data && slot->db_bin_data) ? 1 : 0;
}

static void async_3d_load_update(void *unused) {
    (void)unused;
    for (int i = 0; i < MAX_ASYNC_3D_LOADS; i++) {
        ASYNC_3D_LOAD *slot = &s_async_loads[i];
        if (!slot->in_use) continue;
        if (!poll_async_slot(slot)) continue;

        parse_3d_database(slot->pool, slot);
        /* Free textures.dxt and 3dobjdb.bin raw buffers; bininfo/3dobjs/3dobjsp stay owned by db */
        if (slot->textures_data) { safe_free(slot->pool, slot->textures_data); slot->textures_data = NULL; }
        if (slot->db_bin_data) { safe_free(slot->pool, slot->db_bin_data); slot->db_bin_data = NULL; }
        slot->bininfo_data = NULL;
        slot->objs_data = NULL;
        slot->objsp_data = NULL;
        slot->db->ready = 1;
        slot->db = NULL;
        slot->db_id = -1;
        slot->status = 0;
        slot->in_use = 0;
    }

    for (int i = 0; i < MAX_3D_DATABASES; i++) {
        if (data_751b40[i].loaded && data_751b40[i].ready && data_751b40[i].unload_pending) {
            object_3d_id_number id = (object_3d_id_number)((data_751b40[i].id & 0xff) | ((i & 0xf) << 8));
            func_43aaa0(data_751b40[i].pool, id, 0);
        }
    }
}
