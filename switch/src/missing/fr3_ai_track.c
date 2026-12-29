/* \fr3\source\ai_track\ai_track.c: AI track / racing-line spline loader & queries.
 * Decompiled from docs/disasm/559_ai_track.asm (Dec20 range 0x00527c10..0x0052a648)
 * into clean LP64-safe C11 for Nintendo Switch (AArch64).
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <float.h>
#include <debug.h>
#include <safemem.h>
#include <safestr.h>
#include <files.h>
#include <gamepool.h>
#include <file_tag.h>
#include <vector.h>

#define GAME_POOL_AI_TRACK 2

/* Canonical LP64 TRACK_DATA prefix (0x00..0xaf) matching tools/lp64_unify.py,
 * followed by private ai_track-only pointers & metadata at offset >= 0xb0.
 */
typedef struct
{
	VECTOR *vertices;                       /* 0x00 (o32 0x00) */
	VECTOR *tangents;                       /* 0x08 (o32 0x08) */
	char _lp64_pad_10[0x8];                 /* 0x10..0x17 */
	VECTOR pit_sphere_position;             /* 0x18..0x27 (o32 0x14..0x23) */
	float *interpolants;                    /* 0x28 (o32 0x24) */
	float *widths;                          /* 0x30 (o32 0x28) */
	float *racing_line_offsets;             /* 0x38 (o32 0x2c) */
	float *radii;                           /* 0x40 (o32 0x30) */
	float *cambers;                         /* 0x48 (o32 0x34) */
	char _lp64_pad_50[0x8];                 /* 0x50..0x57 */
	float vertex_distance;                  /* 0x58 (o32 0x40) */
	float num_vertices_float;               /* 0x5c (o32 0x44) */
	float length;                           /* 0x60 (o32 0x48) */
	float one_over_length;                  /* 0x64 (o32 0x4c) */
	float pitlane_length;                   /* 0x68 (o32 0x50) */
	float pit_speed_limit;                  /* 0x6c (o32 0x54) */
	float garage_line_length;               /* 0x70 (o32 0x58) */
	float ai_pit_start_interpolant;         /* 0x74 (o32 0x5c) */
	float ai_pit_end_interpolant;           /* 0x78 (o32 0x60) */
	float ai_query_interpolant;             /* 0x7c (o32 0x64) */
	float unused_68;                        /* 0x80 (o32 0x68) */
	float player_pit_end_interpolant;       /* 0x84 (o32 0x6c) */
	float garage_stop_interpolant;          /* 0x88 (o32 0x70) */
	float speed_limit_zone_interpolant;     /* 0x8c (o32 0x74) */
	float garage_start_interpolant;         /* 0x90 (o32 0x78) */
	float garage_end_interpolant;           /* 0x94 (o32 0x7c) */
	float garage_width;                     /* 0x98 (o32 0x80) */
	float track_edge_modifier;              /* 0x9c (o32 0x84) */
	float flying_lap_start_interpolant;     /* 0xa0 (o32 0x88) */
	float unused_8c;                        /* 0xa4 (o32 0x8c) */
	float pit_sphere_radius;                /* 0xa8 (o32 0x90) */
	int number_of_vertices;                 /* 0xac (o32 0x94) */

	/* Private ai_track.c fields (never accessed by external TUs) */
	VECTOR *normals;                        /* o32 0x04 */
	VECTOR *pitlane_points;                 /* o32 0x0c */
	VECTOR *garage_points;                  /* o32 0x10 */
	float *pitlane_interpolants;            /* o32 0x38 */
	float *garage_interpolants;             /* o32 0x3c */
	int num_pitlane_points;                 /* o32 0x98 */
	int num_garage_points;                  /* o32 0x9c */
	int unused_a0;                          /* o32 0xa0 */
	int reverse_sign;                       /* o32 0xa4 */
	int unused_a8;                          /* o32 0xa8 */
} AI_TRACK_DATA;

_Static_assert(__builtin_offsetof(AI_TRACK_DATA, vertices) == 0x00, "LP64 offset mismatch: AI_TRACK_DATA.vertices");
_Static_assert(__builtin_offsetof(AI_TRACK_DATA, tangents) == 0x08, "LP64 offset mismatch: AI_TRACK_DATA.tangents");
_Static_assert(__builtin_offsetof(AI_TRACK_DATA, interpolants) == 0x28, "LP64 offset mismatch: AI_TRACK_DATA.interpolants");
_Static_assert(__builtin_offsetof(AI_TRACK_DATA, widths) == 0x30, "LP64 offset mismatch: AI_TRACK_DATA.widths");
_Static_assert(__builtin_offsetof(AI_TRACK_DATA, racing_line_offsets) == 0x38, "LP64 offset mismatch: AI_TRACK_DATA.racing_line_offsets");
_Static_assert(__builtin_offsetof(AI_TRACK_DATA, radii) == 0x40, "LP64 offset mismatch: AI_TRACK_DATA.radii");
_Static_assert(__builtin_offsetof(AI_TRACK_DATA, cambers) == 0x48, "LP64 offset mismatch: AI_TRACK_DATA.cambers");
_Static_assert(__builtin_offsetof(AI_TRACK_DATA, vertex_distance) == 0x58, "LP64 offset mismatch: AI_TRACK_DATA.vertex_distance");
_Static_assert(__builtin_offsetof(AI_TRACK_DATA, length) == 0x60, "LP64 offset mismatch: AI_TRACK_DATA.length");
_Static_assert(__builtin_offsetof(AI_TRACK_DATA, one_over_length) == 0x64, "LP64 offset mismatch: AI_TRACK_DATA.one_over_length");
_Static_assert(__builtin_offsetof(AI_TRACK_DATA, number_of_vertices) == 0xac, "LP64 offset mismatch: AI_TRACK_DATA.number_of_vertices");
_Static_assert(__builtin_offsetof(AI_TRACK_DATA, normals) == 0xb0, "LP64 offset mismatch: AI_TRACK_DATA public prefix size != 0xb0");

/* Strong global definition overriding weak stub in fr3_todo_stubs.c */
AI_TRACK_DATA *data_8f9e70 = NULL;

/* External engine helpers */
extern float normalise_interpolant(float interpolant);
extern void get_spline_indices_from_base_index(int *indices, int max_index);
extern void get_1d_float_from_catmull_rom_spline(float *value, float p1, float p2, float p3, float p4, float u);
extern void get_3d_vector_from_catmull_rom_spline(VECTOR *vertex, VECTOR *p1, VECTOR *p2, VECTOR *p3, VECTOR *p4, float u);
extern void vector_xyz_safe_normalise_function(VECTOR *result, VECTOR *vector);
extern float vector_xz_range(VECTOR *v1, VECTOR *v2);
extern float vector_xyz_sqr_range(VECTOR *v1, VECTOR *v2);
extern int get_2d_distance_and_intercept_of_point_and_line(VECTOR *A, VECTOR *B, VECTOR *point, VECTOR *intercept, float *distance);
extern void FUN_0042acf0(VECTOR *v, float angle);
extern int get_3d_ground_elevation(VECTOR position, int unused, float *height, VECTOR *normal, void *ground_cache);

/* Forward declarations */
void FUN_0052a090(void);
void func_5296c0(float interpolant, int vertex, float offset, VECTOR *position);
int func_528750(float interpolant, int vertex);
void func_529620(float interpolant, int vertex, VECTOR *position);
void FUN_005298c0(float interpolant, int vertex, VECTOR *normal);

static float clamp_float(float x, float lo, float hi)
{
	if (x < lo)
		return lo;
	if (x > hi)
		return hi;
	return x;
}

static VECTOR offset_vertex(const AI_TRACK_DATA *track, int idx, float offset)
{
	VECTOR v;
	const VECTOR *base = &track->vertices[idx];
	const VECTOR *norm = &track->normals[idx];

	v.x = base->x + norm->x * offset;
	v.y = base->y + norm->y * offset;
	v.z = base->z + norm->z * offset;
	v.w = base->w + norm->w * offset;
	return v;
}

/* Dec20: 0x00527c10 */
AI_TRACK_DATA *FUN_00527c10(void)
{
	AI_TRACK_DATA *track = (AI_TRACK_DATA *)safe_malloc_aligned_memory(
		get_game_memory_pool(GAME_POOL_AI_TRACK), (int)sizeof(AI_TRACK_DATA), 0);

	if (track)
		memset(track, 0, sizeof(AI_TRACK_DATA));
	return track;
}

/* Dec20: 0x00527c40 */
void FUN_00527c40(AI_TRACK_DATA *track)
{
	MEMORY_POOL pool;

	if (!track)
		return;
	pool = get_game_memory_pool(GAME_POOL_AI_TRACK);
	if (track->vertices)
		safe_free(pool, track->vertices);
	if (track->normals)
		safe_free(pool, track->normals);
	if (track->tangents)
		safe_free(pool, track->tangents);
	if (track->interpolants)
		safe_free(pool, track->interpolants);
	if (track->widths)
		safe_free(pool, track->widths);
	if (track->racing_line_offsets)
		safe_free(pool, track->racing_line_offsets);
	if (track->radii)
		safe_free(pool, track->radii);
	if (track->cambers)
		safe_free(pool, track->cambers);
	if (track->pitlane_points)
		safe_free(pool, track->pitlane_points);
	if (track->pitlane_interpolants)
		safe_free(pool, track->pitlane_interpolants);
	if (track->garage_points)
		safe_free(pool, track->garage_points);
	if (track->garage_interpolants)
		safe_free(pool, track->garage_interpolants);
	safe_free(pool, track);
}

/* Dec20: 0x00527d90 */
int FUN_00527d90(TAG_MEMORY_FILE *file_ptr, AI_TRACK_DATA *track)
{
	char str_buf[256];

	while (1)
	{
		int next_tag = check_next_file_tag(file_ptr, FILE_TAG_APPLICATION_DATABASE);
		int tag;

		if (next_tag == FILE_TAG_TRACK_TOOL_DATA || next_tag == FILE_TAG_END || next_tag == FILE_TAG_INVALID)
			break;

		tag = get_next_file_tag(file_ptr, FILE_TAG_APPLICATION_DATABASE);
		switch (tag)
		{
			case FILE_TAG_TRACK_TOOL_HEADER:
				break;

			case FILE_TAG_TRACK_TOOL_CREATION_DATE:
			case FILE_TAG_TRACK_TOOL_SCENE_NAME:
				get_next_file_string(file_ptr, str_buf, sizeof(str_buf));
				break;

			case FILE_TAG_TRACK_TOOL_TIMESTAMP:
			case FILE_TAG_TRACK_TOOL_VERSION_NUMBER:
				(void)get_next_file_int(file_ptr);
				break;

			case FILE_TAG_TRACK_TOOL_TOLERANCE:
				(void)get_next_file_float(file_ptr);
				break;

			case FILE_TAG_TRACK_TOOL_REVERSE_FLAG:
			{
				int rev = get_next_file_int(file_ptr);
				track->reverse_sign = 1 - 2 * rev;
				break;
			}

			default:
				set_error_location("\\fr3\\source\\ai_track\\ai_track.c", 0xd3, 0);
				error_printf("AI_TRACK: load header encountered an unknown data file tag %d", tag);
				break;
		}
	}
	return 1;
}

/* Dec20: 0x00527e90 */
int FUN_00527e90(TAG_MEMORY_FILE *file_ptr, AI_TRACK_DATA *track)
{
	VECTOR ground_normal = {0.0f, 1.0f, 0.0f, 0.0f};
	MEMORY_POOL pool = get_game_memory_pool(GAME_POOL_AI_TRACK);
	int i;

	while (1)
	{
		int tag = get_next_file_tag(file_ptr, FILE_TAG_APPLICATION_DATABASE);

		if (tag == FILE_TAG_END)
			break;

		switch (tag)
		{
			case FILE_TAG_TRACK_TOOL_DATA:
				break;

			case FILE_TAG_TRACK_TOOL_NUM_RACING_LINE_POINTS:
			{
				int n = get_next_file_int(file_ptr);

				track->number_of_vertices = n;
				track->vertices = (VECTOR *)safe_malloc_aligned_memory(pool, n * (int)sizeof(VECTOR), 0);
				memset(track->vertices, 0, (size_t)n * sizeof(VECTOR));
				track->normals = (VECTOR *)safe_malloc_aligned_memory(pool, n * (int)sizeof(VECTOR), 0);
				memset(track->normals, 0, (size_t)n * sizeof(VECTOR));
				track->tangents = (VECTOR *)safe_malloc_aligned_memory(pool, n * (int)sizeof(VECTOR), 0);
				memset(track->tangents, 0, (size_t)n * sizeof(VECTOR));
				track->widths = (float *)safe_malloc_aligned_memory(pool, n * (int)sizeof(float), 0);
				memset(track->widths, 0, (size_t)n * sizeof(float));
				track->racing_line_offsets = (float *)safe_malloc_aligned_memory(pool, n * (int)sizeof(float), 0);
				memset(track->racing_line_offsets, 0, (size_t)n * sizeof(float));
				track->interpolants = (float *)safe_malloc_aligned_memory(pool, n * (int)sizeof(float), 0);
				memset(track->interpolants, 0, (size_t)n * sizeof(float));
				track->radii = (float *)safe_malloc_aligned_memory(pool, n * (int)sizeof(float), 0);
				memset(track->radii, 0, (size_t)n * sizeof(float));
				track->cambers = (float *)safe_malloc_aligned_memory(pool, n * (int)sizeof(float), 0);
				memset(track->cambers, 0, (size_t)n * sizeof(float));
				break;
			}

			case FILE_TAG_TRACK_TOOL_NUM_PITLANE_POINTS:
			{
				int n = get_next_file_int(file_ptr);

				track->num_pitlane_points = n;
				track->pitlane_points = (VECTOR *)safe_malloc_aligned_memory(pool, n * (int)sizeof(VECTOR), 0);
				memset(track->pitlane_points, 0, (size_t)n * sizeof(VECTOR));
				track->pitlane_interpolants = (float *)safe_malloc_aligned_memory(pool, n * (int)sizeof(float), 0);
				memset(track->pitlane_interpolants, 0, (size_t)n * sizeof(float));
				break;
			}

			case FILE_TAG_TRACK_TOOL_NUM_GARAGE_LINE_POINTS:
			{
				int n = get_next_file_int(file_ptr);

				track->num_garage_points = n;
				track->garage_points = (VECTOR *)safe_malloc_aligned_memory(pool, n * (int)sizeof(VECTOR), 0);
				memset(track->garage_points, 0, (size_t)n * sizeof(VECTOR));
				track->garage_interpolants = (float *)safe_malloc_aligned_memory(pool, n * (int)sizeof(float), 0);
				memset(track->garage_interpolants, 0, (size_t)n * sizeof(float));
				break;
			}

			case FILE_TAG_TRACK_TOOL_RACING_LINE_POINTS_START:
				for (i = 0; i < track->number_of_vertices; i++)
				{
					float height = 0.0f;

					track->vertices[i].x = get_next_file_float(file_ptr);
					(void)get_next_file_float(file_ptr);
					track->vertices[i].z = get_next_file_float(file_ptr);
					get_3d_ground_elevation(track->vertices[i], 0, &height, &ground_normal, NULL);
					track->vertices[i].y = height;

					track->normals[i].x = get_next_file_float(file_ptr);
					track->normals[i].y = get_next_file_float(file_ptr);
					track->normals[i].z = get_next_file_float(file_ptr);
					vector_xyz_normalise_function(&track->normals[i], &track->normals[i]);

					track->tangents[i].x = get_next_file_float(file_ptr);
					track->tangents[i].y = get_next_file_float(file_ptr);
					track->tangents[i].z = get_next_file_float(file_ptr);
					vector_xyz_normalise_function(&track->tangents[i], &track->tangents[i]);

					track->widths[i] = get_next_file_float(file_ptr);
					track->racing_line_offsets[i] = get_next_file_float(file_ptr);
					track->radii[i] = get_next_file_float(file_ptr);
				}
				(void)get_next_file_tag(file_ptr, FILE_TAG_APPLICATION_DATABASE);
				break;

			case FILE_TAG_TRACK_TOOL_PITLANE_POINTS_START:
				for (i = 0; i < track->num_pitlane_points; i++)
				{
					float height = 0.0f;

					track->pitlane_points[i].x = get_next_file_float(file_ptr);
					(void)get_next_file_float(file_ptr);
					track->pitlane_points[i].z = get_next_file_float(file_ptr);
					get_3d_ground_elevation(track->pitlane_points[i], 0, &height, &ground_normal, NULL);
					track->pitlane_points[i].y = height;
				}
				(void)get_next_file_tag(file_ptr, FILE_TAG_APPLICATION_DATABASE);
				break;

			case FILE_TAG_TRACK_TOOL_GARAGE_LINE_POINTS_START:
				for (i = 0; i < track->num_garage_points; i++)
				{
					float height = 0.0f;

					track->garage_points[i].x = get_next_file_float(file_ptr);
					(void)get_next_file_float(file_ptr);
					track->garage_points[i].z = get_next_file_float(file_ptr);
					get_3d_ground_elevation(track->garage_points[i], 0, &height, &ground_normal, NULL);
					track->garage_points[i].y = height;
				}
				(void)get_next_file_tag(file_ptr, FILE_TAG_APPLICATION_DATABASE);
				break;

			case FILE_TAG_TRACK_TOOL_RACING_LINE_LENGTH:
				track->length = get_next_file_float(file_ptr);
				track->one_over_length = 1.0f / track->length;
				break;

			case FILE_TAG_TRACK_TOOL_PITLANE_LENGTH:
				track->pitlane_length = get_next_file_float(file_ptr);
				break;

			case FILE_TAG_TRACK_TOOL_PIT_SPEED_LIMIT:
				track->pit_speed_limit = get_next_file_float(file_ptr);
				break;

			case FILE_TAG_TRACK_TOOL_GARAGE_LINE_LENGTH:
				track->garage_line_length = get_next_file_float(file_ptr);
				break;

			case FILE_TAG_TRACK_TOOL_AI_PIT_START_INTERPOLANT:
				track->ai_pit_start_interpolant = get_next_file_float(file_ptr);
				break;

			case FILE_TAG_TRACK_TOOL_AI_PIT_END_INTERPOLANT:
				track->ai_pit_end_interpolant = get_next_file_float(file_ptr);
				break;

			case FILE_TAG_TRACK_TOOL_AI_QUERY_INTERPOLANT:
				track->ai_query_interpolant = get_next_file_float(file_ptr);
				break;

			case FILE_TAG_TRACK_TOOL_PLAYER_PIT_END_INTERPOLANT:
				track->player_pit_end_interpolant = get_next_file_float(file_ptr);
				break;

			case FILE_TAG_TRACK_TOOL_GARAGE_STOP_INTERPOLANT:
				track->garage_stop_interpolant = get_next_file_float(file_ptr);
				break;

			case FILE_TAG_TRACK_TOOL_SPEED_LIMIT_ZONE_INTERPOLANT:
				track->speed_limit_zone_interpolant = get_next_file_float(file_ptr);
				break;

			case FILE_TAG_TRACK_TOOL_GARAGE_START_INTERPOLANT:
				track->garage_start_interpolant = get_next_file_float(file_ptr);
				break;

			case FILE_TAG_TRACK_TOOL_GARAGE_END_INTERPOLANT:
				track->garage_end_interpolant = get_next_file_float(file_ptr);
				break;

			case FILE_TAG_TRACK_TOOL_GARAGE_WIDTH:
				track->garage_width = get_next_file_float(file_ptr);
				break;

			case FILE_TAG_TRACK_TOOL_TRACK_EDGE_MODIFIER:
				track->track_edge_modifier = get_next_file_float(file_ptr);
				break;

			case FILE_TAG_TRACK_TOOL_FLYING_LAP_START_INTERPOLANT:
				track->flying_lap_start_interpolant = get_next_file_float(file_ptr);
				break;

			case FILE_TAG_TRACK_TOOL_PIT_SPHERE_POSITION:
				track->pit_sphere_position.x = get_next_file_float(file_ptr);
				track->pit_sphere_position.y = get_next_file_float(file_ptr);
				track->pit_sphere_position.z = get_next_file_float(file_ptr);
				break;

			case FILE_TAG_TRACK_TOOL_PIT_SPHERE_RADIUS:
				track->pit_sphere_radius = get_next_file_float(file_ptr);
				break;

			default:
				set_error_location("\\fr3\\source\\ai_track\\ai_track.c", 0x245, 0);
				error_printf("AI_TRACK: load data encountered an unknown data file tag %d", tag);
				break;
		}
	}

	close_tag_memory_file(pool, file_ptr);
	if (track->number_of_vertices > 0)
	{
		float inv_n = 1.0f / (float)track->number_of_vertices;

		track->num_vertices_float = (float)track->number_of_vertices;
		track->vertex_distance = track->length / (float)track->number_of_vertices;
		for (i = 0; i < track->number_of_vertices; i++)
			track->interpolants[i] = (float)i * inv_n;
	}
	return 1;
}

/* Dec20: 0x00528640 */
void func_528640(char *track_name)
{
	char rel_path[256];
	char full_path[256];
	AI_TRACK_DATA *track;
	TAG_MEMORY_FILE *file_ptr;

	safe_strcpy(rel_path, sizeof(rel_path), "TRACKS\\");
	safe_strcat(rel_path, sizeof(rel_path), track_name);
	track = FUN_00527c10();

	safe_strcpy(full_path, sizeof(full_path), "data\\ascii\\");
	safe_strcat(full_path, sizeof(full_path), rel_path);
	safe_strcat(full_path, sizeof(full_path), ".dat");
	if (!file_exists(full_path))
		safe_strcpy(rel_path, sizeof(rel_path), "ai_dflt");

	file_ptr = load_tag_memory_file(
		get_game_memory_pool(GAME_POOL_AI_TRACK),
		rel_path,
		TAG_FILE_ASCII,
		application_file_tags,
		NUMBER_OF_APPLICATION_FILE_TAGS);
	FUN_00527d90(file_ptr, track);
	FUN_00527e90(file_ptr, track);
	if (track->number_of_vertices > 0 && track->radii)
		track->radii[track->number_of_vertices - 1] = track->radii[0];
	data_8f9e70 = track;
	FUN_0052a090();
}

/* Dec20: 0x00528740 */
void func_528740(void)
{
	FUN_00527c40(data_8f9e70);
	data_8f9e70 = NULL;
}

/* Dec20: 0x00528750 */
int func_528750(float interpolant, int vertex)
{
	AI_TRACK_DATA *track = data_8f9e70;
	int lo;
	int hi;
	float *interpolants;

	(void)vertex;
	if (!track || track->number_of_vertices <= 1 || !track->interpolants)
		return 0;

	lo = 0;
	hi = track->number_of_vertices - 1;
	interpolants = track->interpolants;

	if (interpolant >= interpolants[hi])
		return hi;
	if (interpolant <= interpolants[0])
		return 0;

	while (lo < hi)
	{
		int mid = (lo + hi) >> 1;

		if (interpolant < interpolants[mid])
			hi = mid;
		else if (interpolant < interpolants[mid + 1])
			return mid;
		else
			lo = mid + 1;
	}
	return lo;
}

/* Dec20: 0x005287d0 */
int FUN_005287d0(float interpolant, int start_vertex)
{
	AI_TRACK_DATA *track = data_8f9e70;
	int n;
	int cur;
	int next;
	int wrapped = 0;
	int guard;

	if (!track || track->num_pitlane_points <= 0 || !track->pitlane_interpolants)
		return 0;

	n = track->num_pitlane_points;
	cur = start_vertex;
	while (cur >= n)
		cur -= n;
	while (cur < 0)
		cur += n;
	next = cur + 1;
	while (next >= n)
		next -= n;

	for (guard = 0; guard < n + 2; guard++)
	{
		if (interpolant >= track->pitlane_interpolants[cur] &&
			interpolant <= track->pitlane_interpolants[next])
			return cur;
		if (wrapped)
			return cur;
		if (interpolant >= track->pitlane_interpolants[n - 1])
		{
			wrapped = 1;
			cur = n - 1;
		}
		else
		{
			cur = next;
			next++;
			if (next >= n)
				next -= n;
		}
	}
	return cur;
}

/* Dec20: 0x00528890 */
int FUN_00528890(float interpolant, int start_vertex)
{
	AI_TRACK_DATA *track = data_8f9e70;
	int n;
	int cur;
	int next;
	int wrapped = 0;
	int guard;

	if (!track || track->num_garage_points <= 0 || !track->garage_interpolants)
		return 0;

	n = track->num_garage_points;
	cur = start_vertex;
	while (cur >= n)
		cur -= n;
	while (cur < 0)
		cur += n;
	next = cur + 1;
	while (next >= n)
		next -= n;

	for (guard = 0; guard < n + 2; guard++)
	{
		if (interpolant >= track->garage_interpolants[cur] &&
			interpolant <= track->garage_interpolants[next])
			return cur;
		if (wrapped)
			return cur;
		if (interpolant >= track->garage_interpolants[n - 1])
		{
			wrapped = 1;
			cur = n - 1;
		}
		else
		{
			cur = next;
			next++;
			if (next >= n)
				next -= n;
		}
	}
	return cur;
}

/* Dec20: 0x00528950 */
void func_528950(float interpolant, int vertex, VECTOR *position)
{
	AI_TRACK_DATA *track = data_8f9e70;
	int indices[4];
	VECTOR p[4];
	float u;
	int k;

	indices[1] = vertex;
	get_spline_indices_from_base_index(indices, track->number_of_vertices);
	for (k = 0; k < 4; k++)
		p[k] = offset_vertex(track, indices[k], track->racing_line_offsets[indices[k]]);

	u = normalise_interpolant((interpolant - track->interpolants[indices[1]]) * track->num_vertices_float);
	get_3d_vector_from_catmull_rom_spline(position, &p[0], &p[1], &p[2], &p[3], u);
}

/* Dec20: 0x00528bd0 */
void get_position_with_offset_on_racing_line(float param, int start_vertex, float offset, VECTOR *position, int limiting_flag)
{
	AI_TRACK_DATA *track = data_8f9e70;
	int indices[4];
	VECTOR p[4];
	float limit;
	float u;
	int k;

	indices[1] = start_vertex;
	get_spline_indices_from_base_index(indices, track->number_of_vertices);
	if (limiting_flag)
		limit = track->widths[start_vertex] * 0.5f - 1.0f;
	else
		limit = 50.0f;

	for (k = 0; k < 4; k++)
	{
		float total_offset = clamp_float(track->racing_line_offsets[indices[k]] + offset, -limit, limit);

		p[k] = offset_vertex(track, indices[k], total_offset);
	}

	u = normalise_interpolant((param - track->interpolants[indices[1]]) * track->num_vertices_float);
	get_3d_vector_from_catmull_rom_spline(position, &p[0], &p[1], &p[2], &p[3], u);
}

/* Dec20: 0x00528fc0 */
void func_528fc0(float interpolant, int vertex, float offset, VECTOR *position)
{
	AI_TRACK_DATA *track = data_8f9e70;
	int indices[4];
	VECTOR p[4];
	float u;
	int k;

	indices[1] = vertex;
	get_spline_indices_from_base_index(indices, track->number_of_vertices);
	for (k = 0; k < 4; k++)
		p[k] = offset_vertex(track, indices[k], track->racing_line_offsets[indices[k]] + offset);

	u = normalise_interpolant((interpolant - track->interpolants[indices[1]]) * track->num_vertices_float);
	get_3d_vector_from_catmull_rom_spline(position, &p[0], &p[1], &p[2], &p[3], u);
}

/* Dec20: 0x005291f0 */
void FUN_005291f0(float interpolant, int vertex, VECTOR *tangent)
{
	AI_TRACK_DATA *track = data_8f9e70;
	int indices[4];
	VECTOR p[4];
	VECTOR v1;
	VECTOR v2;
	float step;
	float u;
	float u_max;
	int k;

	step = track->one_over_length * 5.0f;
	if (step <= 0.001f)
		step = 0.001f;

	indices[1] = vertex;
	get_spline_indices_from_base_index(indices, track->number_of_vertices);
	for (k = 0; k < 4; k++)
		p[k] = offset_vertex(track, indices[k], track->racing_line_offsets[indices[k]]);

	u = normalise_interpolant((interpolant - track->interpolants[indices[1]]) * track->num_vertices_float);
	u_max = 1.0f - step;
	if (u < u_max)
	{
		get_3d_vector_from_catmull_rom_spline(&v1, &p[0], &p[1], &p[2], &p[3], u);
		get_3d_vector_from_catmull_rom_spline(&v2, &p[0], &p[1], &p[2], &p[3], u + step);
	}
	else
	{
		get_3d_vector_from_catmull_rom_spline(&v1, &p[0], &p[1], &p[2], &p[3], u_max);
		get_3d_vector_from_catmull_rom_spline(&v2, &p[0], &p[1], &p[2], &p[3], 1.0f);
	}

	tangent->x = v2.x - v1.x;
	tangent->y = v2.y - v1.y;
	tangent->z = v2.z - v1.z;
	tangent->w = v2.w - v1.w;
	vector_xyz_safe_normalise_function(tangent, tangent);
}

/* Dec20: 0x005295d0 */
void func_5295d0(float interpolant, int vertex, VECTOR *normal)
{
	float ox;
	float oy;
	float oz;

	FUN_005291f0(interpolant, vertex, normal);
	ox = normal->x;
	oy = normal->y;
	oz = normal->z;
	normal->x = oz;
	normal->y = oy;
	normal->z = -ox;
	normal->w = 0.0f;
}

/* Dec20: 0x00529620 */
void func_529620(float interpolant, int vertex, VECTOR *position)
{
	AI_TRACK_DATA *track = data_8f9e70;
	int indices[4];
	float u;

	indices[1] = vertex;
	get_spline_indices_from_base_index(indices, track->number_of_vertices);
	u = normalise_interpolant((interpolant - track->interpolants[indices[1]]) * track->num_vertices_float);
	get_3d_vector_from_catmull_rom_spline(
		position,
		&track->vertices[indices[0]],
		&track->vertices[indices[1]],
		&track->vertices[indices[2]],
		&track->vertices[indices[3]],
		u);
}

/* Dec20: 0x005296c0 */
void func_5296c0(float interpolant, int vertex, float offset, VECTOR *position)
{
	AI_TRACK_DATA *track = data_8f9e70;
	int indices[4];
	VECTOR p[4];
	float u;
	int k;

	indices[1] = vertex;
	get_spline_indices_from_base_index(indices, track->number_of_vertices);
	for (k = 0; k < 4; k++)
		p[k] = offset_vertex(track, indices[k], offset);

	u = normalise_interpolant((interpolant - track->interpolants[indices[1]]) * track->num_vertices_float);
	get_3d_vector_from_catmull_rom_spline(position, &p[0], &p[1], &p[2], &p[3], u);
}

/* Dec20: 0x005298c0 */
void FUN_005298c0(float interpolant, int vertex, VECTOR *normal)
{
	AI_TRACK_DATA *track = data_8f9e70;
	int indices[4];
	float u;

	indices[1] = vertex;
	get_spline_indices_from_base_index(indices, track->number_of_vertices);
	u = normalise_interpolant((interpolant - track->interpolants[indices[1]]) * track->num_vertices_float);
	get_3d_vector_from_catmull_rom_spline(
		normal,
		&track->normals[indices[0]],
		&track->normals[indices[1]],
		&track->normals[indices[2]],
		&track->normals[indices[3]],
		u);
	vector_xyz_safe_normalise_function(normal, normal);
}

/* Dec20: 0x00529960 */
void func_529960(float interpolant, int vertex, VECTOR *tangent)
{
	float ox;
	float oy;
	float oz;

	FUN_005298c0(interpolant, vertex, tangent);
	ox = tangent->x;
	oy = tangent->y;
	oz = tangent->z;
	tangent->x = oz;
	tangent->y = oy;
	tangent->z = -ox;
	tangent->w = 0.0f;
}

/* Dec20: 0x005299b0 */
void FUN_005299b0(float interpolant, VECTOR *position)
{
	AI_TRACK_DATA *track = data_8f9e70;
	int n = track->num_pitlane_points;
	int i1 = FUN_005287d0(interpolant, 0);
	int i0;
	int i2;
	int i3;
	float denom;
	float u;

	if (n <= 0 || !track->pitlane_points)
		return;
	i0 = (i1 - 1 > 0) ? (i1 - 1) : 0;
	i2 = (i1 + 1 < n) ? (i1 + 1) : (n - 1);
	i3 = (i1 + 2 < n) ? (i1 + 2) : (n - 1);
	denom = track->pitlane_interpolants[i2] - track->pitlane_interpolants[i1];
	u = normalise_interpolant(denom != 0.0f ? (interpolant - track->pitlane_interpolants[i1]) / denom : 0.0f);
	get_3d_vector_from_catmull_rom_spline(
		position,
		&track->pitlane_points[i0],
		&track->pitlane_points[i1],
		&track->pitlane_points[i2],
		&track->pitlane_points[i3],
		u);
}

/* Dec20: 0x00529a90 */
void FUN_00529a90(float interpolant, VECTOR *tangent)
{
	AI_TRACK_DATA *track = data_8f9e70;
	int n = track->num_pitlane_points;
	float step;
	int i1;
	int i0;
	int i2;
	int i3;
	float denom;
	float u;
	float u_max;
	VECTOR v1;
	VECTOR v2;

	if (n <= 0 || !track->pitlane_points)
		return;
	step = (track->pitlane_length != 0.0f) ? (5.0f / track->pitlane_length) : 0.001f;
	if (step <= 0.001f)
		step = 0.001f;

	i1 = FUN_005287d0(interpolant, 0);
	i0 = (i1 - 1 > 0) ? (i1 - 1) : 0;
	i2 = (i1 + 1 < n) ? (i1 + 1) : (n - 1);
	i3 = (i1 + 2 < n) ? (i1 + 2) : (n - 1);
	denom = track->pitlane_interpolants[i2] - track->pitlane_interpolants[i1];
	u = normalise_interpolant(denom != 0.0f ? (interpolant - track->pitlane_interpolants[i1]) / denom : 0.0f);
	u_max = 1.0f - step;
	if (u < u_max)
	{
		get_3d_vector_from_catmull_rom_spline(&v1, &track->pitlane_points[i0], &track->pitlane_points[i1], &track->pitlane_points[i2], &track->pitlane_points[i3], u);
		get_3d_vector_from_catmull_rom_spline(&v2, &track->pitlane_points[i0], &track->pitlane_points[i1], &track->pitlane_points[i2], &track->pitlane_points[i3], u + step);
	}
	else
	{
		get_3d_vector_from_catmull_rom_spline(&v1, &track->pitlane_points[i0], &track->pitlane_points[i1], &track->pitlane_points[i2], &track->pitlane_points[i3], u_max);
		get_3d_vector_from_catmull_rom_spline(&v2, &track->pitlane_points[i0], &track->pitlane_points[i1], &track->pitlane_points[i2], &track->pitlane_points[i3], 1.0f);
	}

	tangent->x = v2.x - v1.x;
	tangent->y = v2.y - v1.y;
	tangent->z = v2.z - v1.z;
	tangent->w = v2.w - v1.w;
	vector_xyz_safe_normalise_function(tangent, tangent);
}

/* Dec20: 0x00529c50 */
void FUN_00529c50(float interpolant, VECTOR *normal)
{
	FUN_00529a90(interpolant, normal);
	FUN_0042acf0(normal, 1.57079637f);
}

/* Dec20: 0x00529c80 */
void FUN_00529c80(float interpolant, VECTOR *position)
{
	AI_TRACK_DATA *track = data_8f9e70;
	int n = track->num_garage_points;
	int i1 = FUN_00528890(interpolant, 0);
	int i0;
	int i2;
	int i3;
	float denom;
	float u;

	if (n <= 0 || !track->garage_points)
		return;
	i0 = (i1 - 1 > 0) ? (i1 - 1) : 0;
	i2 = (i1 + 1 < n) ? (i1 + 1) : (n - 1);
	i3 = (i1 + 2 < n) ? (i1 + 2) : (n - 1);
	denom = track->garage_interpolants[i2] - track->garage_interpolants[i1];
	u = normalise_interpolant(denom != 0.0f ? (interpolant - track->garage_interpolants[i1]) / denom : 0.0f);
	get_3d_vector_from_catmull_rom_spline(
		position,
		&track->garage_points[i0],
		&track->garage_points[i1],
		&track->garage_points[i2],
		&track->garage_points[i3],
		u);
}

/* Dec20: 0x00529d60 */
float func_529d60(float interpolant, int vertex)
{
	AI_TRACK_DATA *track = data_8f9e70;
	int indices[4];
	float p0;
	float p1;
	float p2;
	float p3;
	float denom;
	float u;
	float result = 0.0f;

	indices[1] = vertex;
	get_spline_indices_from_base_index(indices, track->number_of_vertices);
	p0 = track->racing_line_offsets[indices[0]];
	p1 = track->racing_line_offsets[indices[1]];
	p2 = track->racing_line_offsets[indices[2]];
	p3 = track->racing_line_offsets[indices[3]];
	denom = track->interpolants[indices[2]] - track->interpolants[indices[1]];
	if (denom <= 0.0f)
		denom += 1.0f;
	u = normalise_interpolant((interpolant - track->interpolants[indices[1]]) / denom);
	get_1d_float_from_catmull_rom_spline(&result, p0, p1, p2, p3, u);
	return result;
}

/* Dec20: 0x00529e10 */
float FUN_00529e10(float interpolant, VECTOR *pos)
{
	VECTOR centre;
	VECTOR delta;
	VECTOR normal;
	int vertex;
	float dist;
	float dot;

	vertex = func_528750(interpolant, 0);
	func_529620(interpolant, vertex, &centre);
	dist = vector_xz_range(&centre, pos);
	delta.x = pos->x - centre.x;
	delta.y = pos->y - centre.y;
	delta.z = pos->z - centre.z;
	delta.w = pos->w - centre.w;
	FUN_005298c0(interpolant, vertex, &normal);
	dot = vector_xyz_dot_product_function(&delta, &normal);
	return (dot < 0.0f) ? -dist : dist;
}

/* Dec20: 0x00529ec0 */
float func_529ec0(float interpolant, int vertex, VECTOR *pos)
{
	VECTOR rl_pos;
	VECTOR delta;
	VECTOR normal;
	float dist;
	float dot;

	func_528950(interpolant, vertex, &rl_pos);
	dist = vector_xz_range(&rl_pos, pos);
	delta.x = pos->x - rl_pos.x;
	delta.y = pos->y - rl_pos.y;
	delta.z = pos->z - rl_pos.z;
	delta.w = pos->w - rl_pos.w;
	FUN_005298c0(interpolant, vertex, &normal);
	dot = vector_xyz_dot_product_function(&delta, &normal);
	return (dot < 0.0f) ? -dist : dist;
}

/* Dec20: 0x00529f70 */
float FUN_00529f70(float interpolant)
{
	return interpolant * data_8f9e70->length;
}

/* Dec20: 0x00529f90 */
float FUN_00529f90(float distance, int wrap)
{
	AI_TRACK_DATA *track = data_8f9e70;

	if (wrap && track->length > 0.0f)
	{
		while (distance > track->length)
			distance -= track->length;
		while (distance < 0.0f)
			distance += track->length;
	}
	return distance / track->length;
}

/* Dec20: 0x00529ff0 */
float FUN_00529ff0(float interpolant, int vertex)
{
	AI_TRACK_DATA *track = data_8f9e70;
	int indices[4];
	float u;
	float result = 0.0f;

	indices[1] = vertex;
	get_spline_indices_from_base_index(indices, track->number_of_vertices);
	u = normalise_interpolant((interpolant - track->interpolants[indices[1]]) * track->num_vertices_float);
	get_1d_float_from_catmull_rom_spline(
		&result,
		track->radii[indices[0]],
		track->radii[indices[1]],
		track->radii[indices[2]],
		track->radii[indices[3]],
		u);
	return result;
}

/* Dec20: 0x0052a090 */
void FUN_0052a090(void)
{
	AI_TRACK_DATA *track = data_8f9e70;
	VECTOR ground_normal = {0.0f, 1.0f, 0.0f, 0.0f};
	int prev_idx = -1;
	int i;

	if (!track)
		return;

	for (i = 0; i < track->number_of_vertices; i++)
	{
		float interp = clamp_float((float)i * (track->vertex_distance * track->one_over_length), 0.0f, 1.0f);
		float width = track->widths[i];
		int v = (prev_idx > 0) ? prev_idx : 0;
		VECTOR pos_pos;
		VECTOR pos_neg;
		float h_pos = 0.0f;
		float h_neg = 0.0f;
		float slope;

		func_5296c0(interp, v, width * 0.5f, &pos_pos);
		get_3d_ground_elevation(pos_pos, 0, &h_pos, &ground_normal, NULL);

		func_5296c0(interp, v, -width * 0.5f, &pos_neg);
		get_3d_ground_elevation(pos_neg, 0, &h_neg, &ground_normal, NULL);

		slope = (width != 0.0f) ? ((h_neg - h_pos) / width) : 0.0f;
		slope = clamp_float(slope, -1.0f, 1.0f);
		track->cambers[i] = (float)asin((double)slope);
		prev_idx++;
	}
}

/* Dec20: 0x0052a220 */
float func_52a220(VECTOR *position, int first_vertex, int last_vertex)
{
	AI_TRACK_DATA *track = data_8f9e70;
	int n;
	int end;
	int idx;
	int best1 = -1;
	int best2 = -1;
	float d1 = FLT_MAX;
	float d2 = FLT_MAX;
	float i1;
	float i2;
	int v_start;
	int v_end;
	VECTOR a;
	VECTOR b;
	VECTOR intercept;
	VECTOR seg;
	float dist_out;
	float seg_len;

	if (!track || track->number_of_vertices <= 0)
		return 0.0f;

	n = track->number_of_vertices;
	end = last_vertex;
	if (end < first_vertex)
		end += n;

	for (idx = first_vertex; idx <= end; idx++)
	{
		int v = idx % n;
		float sqr_dist;

		if (v < 0)
			v += n;
		sqr_dist = vector_xyz_sqr_range(position, &track->vertices[v]);
		if (sqr_dist < d1)
		{
			best2 = best1;
			d2 = d1;
			best1 = v;
			d1 = sqr_dist;
		}
		else if (sqr_dist < d2)
		{
			best2 = v;
			d2 = sqr_dist;
		}
	}

	if (best1 == -1)
		return 0.0f;
	if (best2 == -1)
		return track->interpolants[best1];

	i1 = track->interpolants[best1];
	i2 = track->interpolants[best2];
	if (fabsf(i1 - i2) < 0.5f)
	{
		if (i1 < i2)
		{
			v_start = best1;
			v_end = best2;
		}
		else
		{
			v_start = best2;
			v_end = best1;
		}
	}
	else
	{
		if (i1 < i2)
		{
			v_start = best2;
			v_end = best1;
		}
		else
		{
			v_start = best1;
			v_end = best2;
		}
	}

	a = track->vertices[v_start];
	b = track->vertices[v_end];
	dist_out = d2;
	get_2d_distance_and_intercept_of_point_and_line(&a, &b, position, &intercept, &dist_out);
	seg.x = intercept.x - a.x;
	seg.y = intercept.y - a.y;
	seg.z = intercept.z - a.z;
	seg.w = intercept.w - a.w;
	seg_len = clamp_float(vector_xyz_magnitude(&seg), 0.0f, track->vertex_distance);
	return track->interpolants[v_start] + seg_len * track->one_over_length;
}

/* Dec20: 0x0052a440 */
float FUN_0052a440(char *track_name)
{
	char rel_path[256];
	TAG_MEMORY_FILE *file_ptr;
	float length = -1.0f;

	safe_strcpy(rel_path, sizeof(rel_path), "TRACKS\\");
	safe_strcat(rel_path, sizeof(rel_path), track_name);
	file_ptr = load_tag_memory_file(
		get_game_memory_pool(GAME_POOL_AI_TRACK),
		rel_path,
		TAG_FILE_ASCII,
		application_file_tags,
		NUMBER_OF_APPLICATION_FILE_TAGS);
	while (1)
	{
		int tag = get_next_file_tag(file_ptr, FILE_TAG_APPLICATION_DATABASE);

		if (tag == FILE_TAG_END)
			break;
		if (tag == FILE_TAG_UNKNOWN_NUMBER || tag == FILE_TAG_UNKNOWN_ALPHA)
			(void)get_next_file_float(file_ptr);
		else if (tag == FILE_TAG_TRACK_TOOL_RACING_LINE_LENGTH)
			length = get_next_file_float(file_ptr);
	}
	close_tag_memory_file(get_game_memory_pool(GAME_POOL_AI_TRACK), file_ptr);
	return length;
}

/* Dec20: 0x0052a500 */
int FUN_0052a500(char *track_name)
{
	char rel_path[256];
	char str_buf[256];
	TAG_MEMORY_FILE *file_ptr;
	int reverse_flag = 0;

	safe_strcpy(rel_path, sizeof(rel_path), "TRACKS\\");
	safe_strcat(rel_path, sizeof(rel_path), track_name);
	file_ptr = load_tag_memory_file(
		get_game_memory_pool(GAME_POOL_AI_TRACK),
		rel_path,
		TAG_FILE_ASCII,
		application_file_tags,
		NUMBER_OF_APPLICATION_FILE_TAGS);

	while (1)
	{
		int next_tag = check_next_file_tag(file_ptr, FILE_TAG_APPLICATION_DATABASE);
		int tag;

		if (next_tag == FILE_TAG_TRACK_TOOL_DATA || next_tag == FILE_TAG_END || next_tag == FILE_TAG_INVALID)
			break;

		tag = get_next_file_tag(file_ptr, FILE_TAG_APPLICATION_DATABASE);
		switch (tag)
		{
			case FILE_TAG_TRACK_TOOL_HEADER:
				break;

			case FILE_TAG_TRACK_TOOL_CREATION_DATE:
			case FILE_TAG_TRACK_TOOL_SCENE_NAME:
				get_next_file_string(file_ptr, str_buf, sizeof(str_buf));
				break;

			case FILE_TAG_TRACK_TOOL_TIMESTAMP:
			case FILE_TAG_TRACK_TOOL_VERSION_NUMBER:
				(void)get_next_file_int(file_ptr);
				break;

			case FILE_TAG_TRACK_TOOL_TOLERANCE:
				(void)get_next_file_float(file_ptr);
				break;

			case FILE_TAG_TRACK_TOOL_REVERSE_FLAG:
				reverse_flag = get_next_file_int(file_ptr);
				break;

			default:
				set_error_location("\\fr3\\source\\ai_track\\ai_track.c", 0x87e, 0);
				error_printf("AI_TRACK: load header encountered an unknown data file tag %d", tag);
				break;
		}
	}

	close_tag_memory_file(get_game_memory_pool(GAME_POOL_AI_TRACK), file_ptr);
	return reverse_flag;
}
