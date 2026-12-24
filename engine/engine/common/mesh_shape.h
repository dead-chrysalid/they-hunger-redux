/*
mesh_shape.h - outlines, tunnels and patches for the map editor. Only geometry: nothing here knows the map
*/
#ifndef MESH_SHAPE_H
#define MESH_SHAPE_H

#include "xash3d_types.h"
#include "const.h"
#include "com_model.h"
#include "xash3d_mathlib.h"

#define SHAPE_MAX_LOOP	128
#define SHAPE_MAX_PATH	32

typedef struct
{
	vec3_t	v[3];
	int	id;
	qboolean	sky;	// closes a hole, but has none itself
} shape_tri_t;

// where a surface ends. The points go around so that a face made of them looks to the same side as the surface next to it
typedef struct
{
	int	first, count;	// in points
	qboolean	closed;
	float	size;		// from corner to corner of its box
	vec3_t	center;
} shape_loop_t;

typedef struct
{
	vec3_t	*points;
	int	*ids;		// of the triangle at the edge from this point to the next, or -1
	int	numpoints;
	shape_loop_t	*loops;	// the largest first
	int	numloops;
} shape_loops_t;

void Shape_FindLoops( const shape_tri_t *tris, int count, shape_loops_t *out );
void Shape_FreeLoops( shape_loops_t *loops );

// leaves out points in the middle of a straight line. keep[]: the numbers of those that stay. Returns their count
int Shape_Corners( const vec3_t *points, int count, int *keep );
void Shape_Normal( const vec3_t *points, int count, vec3_t normal );
void Shape_Center( const vec3_t *points, int count, vec3_t center );	// of the box around them in their plane

// Fills an outline with triangles: three numbers of points for each. Returns the number of triangles
int Shape_Fill( const vec3_t *points, int count, int *out );

// A line that passes through the filled outline: returns how far, or -1
float Shape_LineHits( const vec3_t *points, int count, const vec3_t start, const vec3_t direction );

// the texture at an edge, in texels
typedef struct
{
	int	texture;		// -1: there is none
	float	uv[2][2];		// at both ends of the edge
	float	along[2];		// how it changes per unit on the way out of the room
} shape_rim_t;

typedef struct
{
	const vec3_t	*points;		// as in shape_loop_t
	const shape_rim_t	*rims;		// at the edge from this point to the next
	int		count;
} shape_end_t;

typedef struct
{
	vec3_t	v[3];
	float	uv[3][2];
	int	texture;
} shape_face_t;

// A tunnel from one opening to another by way of these points. rims: 0 - textures of the first end, 1 - of the second, 2 - half and half.
// overlap: how far the ends reach into the rooms. closed: with a wall at both ends, for water. Returns the number of faces
int Shape_Tunnel( const shape_end_t *a, const shape_end_t *b, const vec3_t *path, int numpath, int rims, float overlap, qboolean closed,
	shape_face_t *out, int maxfaces );

// The space of the last tunnel between two of its points, as a box: six planes that look out of it. False if there is none
typedef struct
{
	vec3_t	normal[6];
	float	dist[6];
} shape_box_t;
qboolean Shape_TunnelBox( int part, shape_box_t *box );

// Cuts a box out of a triangle. Returns the number of triangles that are left, or -1 if it isn't touched
int Shape_CutBox( const vec3_t v[3], const shape_box_t *box, vec3_t (*out)[3], int maxfaces );

// Takes away what is above a height from a closed volume, and closes it there with this texture. Returns the number of faces
int Shape_CutLevel( shape_face_t *faces, int count, int maxfaces, float level, int texture );

#endif//MESH_SHAPE_H
