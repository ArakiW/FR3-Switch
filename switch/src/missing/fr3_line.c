/* \modules5\graphics\pc\line.c - Functional C11/LP64 decompilation from retail Oct06 fr3.exe (55_line.asm). */

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <math.h>
#include <rgb.h>
#include <screen.h>
#include <vertex.h>
#include <clip.h>
#include <d3dvert.h>
#include <fpu.h>
#include <vector.h>
#include <ui_sys.h>

extern void *data_58cf68;
extern int data_58c968;
extern double depth_centre;
extern double depth_lower;
extern double depth_add;

extern int func_417d80(void *screen);
extern int func_417fa0(void *screen);
extern unsigned char *func_417fb0(void *screen);
extern int func_418020(void *screen);
extern unsigned int func_41aaf0(RGB_COLOUR colour);
extern D3D_VERTEX *func_416b60(void);
extern void func_415450(void);
extern void set_d3d_alpha_fog_zbuffer(int alpha, int fog, int zbuffer, int zbuffer_write);
extern void set_d3d_render_state(int state, unsigned long value);
extern int set_d3d_render_state_without_flush(int state, unsigned long value);
extern void set_d3d_texture_stage_state(int stage, int state, unsigned long value);
extern void set_d3d_texture_stage_state_without_flush(int stage, int state, unsigned long value);
extern void set_d3d_sampler_state_without_flush(int stage, int state, unsigned long value);
extern void set_d3d_texture_without_flush(int stage, void *texture);
extern void draw_flat_polygon(VERTEX *polygon, unsigned long colour, unsigned long specular);
extern void draw_vertex_list(VERTEX *polygon);
extern void vector_xyz_safe_normalise_function(VECTOR *result, VECTOR *v);

int generate_2d_outcode(float x, float y)
{
	float right = ui_viewport.x2 - x;
	float left = x - ui_viewport.x1;
	float bottom = ui_viewport.y2 - y;
	float top = y - ui_viewport.y1;
	unsigned int ileft, itop, iright, ibottom;

	memcpy(&ileft, &left, 4);
	memcpy(&itop, &top, 4);
	memcpy(&iright, &right, 4);
	memcpy(&ibottom, &bottom, 4);

	ileft = (ileft >> 31) & 1u;
	itop = (itop & 0x80000000u) >> 30;
	iright = (iright >> 29) & 4u;
	ibottom = (ibottom & 0x80000000u) >> 28;
	return (int)(ileft | itop | iright | ibottom);
}

static void clip_2d_line_xmin(float *x1, float *y1, float *x2, float *y2)
{
	float t = (ui_viewport.x1 - *x2) / (*x2 - *x1);
	*x1 = ui_viewport.x1;
	*y1 = (*y2 - *y1) * t + *y2;
}

static void clip_2d_line_xmax(float *x1, float *y1, float *x2, float *y2)
{
	float t = (ui_viewport.x2 - *x2) / (*x2 - *x1);
	*x1 = ui_viewport.x2;
	*y1 = (*y2 - *y1) * t + *y2;
}

static void clip_2d_line_ymin(float *x1, float *y1, float *x2, float *y2)
{
	float t = (ui_viewport.y1 - *y2) / (*y2 - *y1);
	*x1 = (*x2 - *x1) * t + *x2;
	*y1 = ui_viewport.y1;
}

static void clip_2d_line_ymax(float *x1, float *y1, float *x2, float *y2)
{
	float t = (ui_viewport.y2 - *y2) / (*y2 - *y1);
	*x1 = (*x2 - *x1) * t + *x2;
	*y1 = ui_viewport.y2;
}

int clip_2d_line(float *x1, float *y1, float *x2, float *y2)
{
	int out1 = generate_2d_outcode(*x1, *y1);
	int out2 = generate_2d_outcode(*x2, *y2);

	if (out1 & out2)
		return 0;
	if (!(out1 | out2))
		return 1;

	if (*x1 < ui_viewport.x1) clip_2d_line_xmin(x1, y1, x2, y2);
	if (*x2 < ui_viewport.x1) clip_2d_line_xmin(x2, y2, x1, y1);
	if (*x1 > ui_viewport.x2) clip_2d_line_xmax(x1, y1, x2, y2);
	if (*x2 > ui_viewport.x2) clip_2d_line_xmax(x2, y2, x1, y1);
	if (*y1 < ui_viewport.y1) clip_2d_line_ymin(x1, y1, x2, y2);
	if (*y2 < ui_viewport.y1) clip_2d_line_ymin(x2, y2, x1, y1);
	if (*y1 > ui_viewport.y2) clip_2d_line_ymax(x1, y1, x2, y2);
	if (*y2 > ui_viewport.y2) clip_2d_line_ymax(x2, y2, x1, y1);

	out1 = generate_2d_outcode(*x1, *y1);
	out2 = generate_2d_outcode(*x2, *y2);
	return (out1 | out2) == 0;
}

static void sw_bresenham_line(int x0, int y0, int x1, int y1, unsigned int packed_colour, int bpp, int double_line)
{
	unsigned char *bits = func_417fb0(data_58cf68);
	int pitch = func_417fa0(data_58cf68);
	int dx = (x1 >= x0) ? (x1 - x0) : (x0 - x1);
	int dy = (y1 >= y0) ? (y1 - y0) : (y0 - y1);
	int sx = (x0 < x1) ? 1 : -1;
	int sy = (y0 < y1) ? 1 : -1;
	int err = dx - dy;

	if (!bits)
		return;

	for (;;)
	{
		if (bpp == 2)
		{
			((unsigned short *)(bits + y0 * pitch))[x0] = (unsigned short)packed_colour;
			if (double_line)
			{
				if (dx > dy && y0 > 0)
					((unsigned short *)(bits + (y0 - 1) * pitch))[x0] = (unsigned short)packed_colour;
				else if (dx <= dy && x0 > 0)
					((unsigned short *)(bits + y0 * pitch))[x0 - 1] = (unsigned short)packed_colour;
			}
		}
		else
		{
			((unsigned int *)(bits + y0 * pitch))[x0] = packed_colour;
			if (double_line)
			{
				if (dx > dy && y0 > 0)
					((unsigned int *)(bits + (y0 - 1) * pitch))[x0] = packed_colour;
				else if (dx <= dy && x0 > 0)
					((unsigned int *)(bits + y0 * pitch))[x0 - 1] = packed_colour;
			}
		}
		if (x0 == x1 && y0 == y1)
			break;
		int e2 = err * 2;
		if (e2 > -dy)
		{
			err -= dy;
			x0 += sx;
		}
		if (e2 < dx)
		{
			err += dx;
			y0 += sy;
		}
	}
}

void draw_line(float x1, float y1, float x2, float y2, RGB_COLOUR colour)
{
	if (data_58cf68 && func_418020(data_58cf68))
	{
		int ix1, iy1, ix2, iy2;
		unsigned int packed = func_41aaf0(colour);
		int bpp = func_417d80(data_58cf68);
		float_to_int(x1, &ix1);
		float_to_int(y1, &iy1);
		float_to_int(x2, &ix2);
		float_to_int(y2, &iy2);
		sw_bresenham_line(ix1, iy1, ix2, iy2, packed, bpp, 0);
		return;
	}

	if (!data_58c968)
		return;

	VERTEX verts[2];
	VERTEX *poly = verts;
	int ix1, iy1, ix2, iy2;
	int out1, out2;
	unsigned int diffuse, specular;

	memset(verts, 0, sizeof(verts));
	float_to_int(x1, &ix1);
	float_to_int(y1, &iy1);
	float_to_int(x2, &ix2);
	float_to_int(y2, &iy2);

	verts[0].i = (float)ix1;
	verts[0].j = (float)iy1;
	verts[0].z = 10.0f;
	verts[0].q = 0.1f;
	verts[0].next_vertex = &verts[1];
	out1 = generate_2d_outcode(x1, y1);
	verts[0].outcode = (unsigned char)out1;

	verts[1].i = (float)ix2;
	verts[1].j = (float)iy2;
	verts[1].z = 10.0f;
	verts[1].q = 0.1f;
	verts[1].next_vertex = NULL;
	out2 = generate_2d_outcode(x2, y2);
	verts[1].outcode = (unsigned char)out2;

	if (out1 & out2)
		return;
	if (out1 | out2)
	{
		clip_3d_coord = 0;
		poly = clip_3d_polygon(verts, (out1 | out2) & 0xff);
	}
	if (!poly || !poly->next_vertex)
		return;

	memcpy(&diffuse, &colour, 4);
	specular = 0xff000000u;

	set_d3d_alpha_fog_zbuffer(colour.a != 0xff ? 1 : 0, 0, 0, 0);
	set_d3d_render_state(0x1d, 0);
	set_d3d_texture_stage_state(0, 1, 1);

	{
		D3D_VERTEX *dst = func_416b60();
		VERTEX *v0 = poly;
		VERTEX *v1 = poly->next_vertex;

		dst[0].x = v0->i;
		dst[0].y = v0->j;
		dst[0].z = 0.1f;
		dst[0].rhw = 0.1f;
		dst[0].diffuse = diffuse;
		dst[0].specular = specular;

		dst[1].x = v1->i;
		dst[1].y = v1->j;
		dst[1].z = 0.1f;
		dst[1].rhw = 0.1f;
		dst[1].diffuse = diffuse;
		dst[1].specular = specular;

		func_415450();
	}
}

void draw_line_virtual(float x1, float y1, float x2, float y2, RGB_COLOUR colour)
{
	float w = (float)get_screen_width(main_screen);
	float h = (float)get_screen_height(main_screen);
	draw_line(x1 * w, y1 * h, x2 * w, y2 * h, colour);
}

/* Draws a 2D thick solid line as a 4-vertex quad. */
void func_419590(float x1, float y1, float x2, float y2, RGB_COLOUR colour, float thickness)
{
	VECTOR normal;
	VERTEX verts[4];
	VERTEX *poly = verts;
	float dx, dy;
	unsigned int out0, out1, out2, out3;
	unsigned int out_or, out_and;
	unsigned int diffuse, specular;

	if (!data_58c968)
		return;

	memset(verts, 0, sizeof(verts));
	normal.x = y2 - y1;
	normal.y = x1 - x2;
	normal.z = 0.0f;
	normal.w = 0.0f;
	vector_xyz_safe_normalise_function(&normal, &normal);

	dx = normal.x * thickness;
	dy = normal.y * thickness;

	/* Quad order matches 0x419759..0x41985b: v0 -> v1 -> v3 -> v2 */
	verts[0].i = x1 - dx;
	verts[0].j = y1 - dy;
	verts[0].z = 10.0f;
	verts[0].q = 0.1f;
	verts[0].next_vertex = &verts[1];

	verts[1].i = x1 + dx;
	verts[1].j = y1 + dy;
	verts[1].z = 10.0f;
	verts[1].q = 0.1f;
	verts[1].next_vertex = &verts[3];

	verts[3].i = x2 + dx;
	verts[3].j = y2 + dy;
	verts[3].z = 10.0f;
	verts[3].q = 0.1f;
	verts[3].next_vertex = &verts[2];

	verts[2].i = x2 - dx;
	verts[2].j = y2 - dy;
	verts[2].z = 10.0f;
	verts[2].q = 0.1f;
	verts[2].next_vertex = NULL;

	out0 = (unsigned int)generate_2d_outcode(verts[0].i, verts[0].j);
	out1 = (unsigned int)generate_2d_outcode(verts[1].i, verts[1].j);
	out2 = (unsigned int)generate_2d_outcode(verts[2].i, verts[2].j);
	out3 = (unsigned int)generate_2d_outcode(verts[3].i, verts[3].j);

	verts[0].outcode = (unsigned char)out0;
	verts[1].outcode = (unsigned char)out1;
	verts[2].outcode = (unsigned char)out2;
	verts[3].outcode = (unsigned char)out3;

	out_and = out0 & out1 & out2 & out3;
	out_or = out0 | out1 | out2 | out3;
	if (out_and)
		return;

	if (out_or)
	{
		clip_3d_coord = 0;
		poly = clip_3d_polygon(verts, (int)(out_or & 0xffu));
	}
	if (!poly)
		return;

	memcpy(&diffuse, &colour, 4);
	specular = 0xff000000u;

	depth_add = depth_lower;
	set_d3d_alpha_fog_zbuffer(colour.a != 0xff ? 1 : 0, 0, 0, 0);
	set_d3d_render_state(0x1d, 0);
	set_d3d_texture_stage_state(0, 1, 1);
	draw_flat_polygon(poly, diffuse, specular);
	depth_add = depth_centre;
}

void draw_double_line(float x1, float y1, float x2, float y2, RGB_COLOUR colour)
{
	if (data_58cf68 && func_418020(data_58cf68))
	{
		int ix1, iy1, ix2, iy2;
		unsigned int packed = func_41aaf0(colour);
		int bpp = func_417d80(data_58cf68);
		float_to_int(x1, &ix1);
		float_to_int(y1, &iy1);
		float_to_int(x2, &ix2);
		float_to_int(y2, &iy2);
		sw_bresenham_line(ix1, iy1, ix2, iy2, packed, bpp, 1);
		return;
	}
	draw_line(x1, y1, x2, y2, colour);
}

typedef struct
{
	float x;
	float y;
	float width;
	float alpha;
} THICK_LINE_POINT;

void draw_textured_thick_poly_line(int count, THICK_LINE_POINT *points, RGB_COLOUR colour, void *texture)
{
	VERTEX verts[96];
	int i;

	if (!data_58c968 || count <= 1 || !points)
		return;
	if (count > 48)
		count = 48;

	set_d3d_alpha_fog_zbuffer(1, 0, 0, 0);
	set_d3d_render_state_without_flush(0x16, 1); /* D3DRS_CULLMODE = NONE */
	set_d3d_render_state_without_flush(0x0f, 0); /* D3DRS_ALPHATESTENABLE = 0 */
	set_d3d_render_state_without_flush(0x1d, 0); /* D3DRS_SPECULARENABLE = 0 */
	set_d3d_render_state_without_flush(0xa8, 0xf); /* D3DRS_COLORWRITEENABLE = RGBA */
	set_d3d_sampler_state_without_flush(0, 7, 0);
	set_d3d_sampler_state_without_flush(0, 6, 2);
	set_d3d_sampler_state_without_flush(0, 5, 2);
	if (texture)
		set_d3d_texture_without_flush(0, texture);
	set_d3d_texture_stage_state_without_flush(0, 1, 4);
	set_d3d_texture_stage_state_without_flush(0, 2, 2);
	set_d3d_texture_stage_state_without_flush(0, 3, 0);
	set_d3d_texture_stage_state_without_flush(0, 4, 4);
	set_d3d_texture_stage_state_without_flush(0, 5, 2);
	set_d3d_texture_stage_state_without_flush(0, 6, 0);
	set_d3d_texture_stage_state_without_flush(1, 1, 1);
	set_d3d_texture_stage_state_without_flush(1, 4, 1);
	set_d3d_render_state_without_flush(0x13, 5);
	set_d3d_render_state_without_flush(0x14, 6);

	memset(verts, 0, sizeof(VERTEX) * (size_t)(count * 2));

	for (i = 0; i < count; i++)
	{
		VECTOR dir = {0.0f, 0.0f, 0.0f, 0.0f};
		float half_w = points[i].width * 0.5f;
		unsigned char a = (unsigned char)(points[i].alpha * 255.0f);
		VERTEX *v_left = &verts[i * 2];
		VERTEX *v_right = &verts[i * 2 + 1];

		if (i == 0)
		{
			dir.x = points[1].x - points[0].x;
			dir.y = points[1].y - points[0].y;
			vector_xyz_safe_normalise_function(&dir, &dir);
		}
		else if (i == count - 1)
		{
			dir.x = points[i].x - points[i - 1].x;
			dir.y = points[i].y - points[i - 1].y;
			vector_xyz_safe_normalise_function(&dir, &dir);
		}
		else
		{
			VECTOR d1 = {points[i].x - points[i - 1].x, points[i].y - points[i - 1].y, 0.0f, 0.0f};
			VECTOR d2 = {points[i + 1].x - points[i].x, points[i + 1].y - points[i].y, 0.0f, 0.0f};
			vector_xyz_safe_normalise_function(&d1, &d1);
			vector_xyz_safe_normalise_function(&d2, &d2);
			dir.x = d1.x + d2.x;
			dir.y = d1.y + d2.y;
			vector_xyz_safe_normalise_function(&dir, &dir);
		}

		v_left->i = points[i].x + dir.y * half_w;
		v_left->j = points[i].y - dir.x * half_w;
		v_left->z = 10.0f;
		v_left->q = 0.1f;
		v_left->u = 0.0f;
		v_left->v = 0.5f;
		v_left->colour1.b = colour.b;
		v_left->colour1.g = colour.g;
		v_left->colour1.r = colour.r;
		v_left->colour1.a = a;
		v_left->next_vertex = v_right;

		v_right->i = points[i].x - dir.y * half_w;
		v_right->j = points[i].y + dir.x * half_w;
		v_right->z = 10.0f;
		v_right->q = 0.1f;
		v_right->u = 1.0f;
		v_right->v = 0.5f;
		v_right->colour1.b = colour.b;
		v_right->colour1.g = colour.g;
		v_right->colour1.r = colour.r;
		v_right->colour1.a = a;
		v_right->next_vertex = (i + 1 < count) ? &verts[(i + 1) * 2] : NULL;
	}

	draw_vertex_list(verts);
	set_d3d_render_state_without_flush(0x0e, 1);
}
