/*
mesh_trace.c - collision with triangles

Points hit the triangle itself. Things with a size are a point that moves past the triangle grown by their shape. The
contact and its normal are exact, and a move stops DIST_EPSILON before the surface: the movement code relies on both.
*/

#include "common.h"
#include "xash3d_mathlib.h"
#include "mod_local.h"
#include "pm_local.h"
#include "mesh_trace.h"
#include <emmintrin.h>
#include "mesh_map.h"

#define MESH_LEAF_TRIS	4
#define MESH_STACK		64
#define MESH_BINS		12
#define EDGE_TOLERANCE	0.01f	// so that a point does not slip through between two triangles

typedef struct
{
	vec3_t	v[3];
	vec3_t	normal;
	int	surface;
	int	flags;
} mesh_tri_t;

typedef struct
{
	vec3_t	mins;
	int	first;		// triangle, or child: the second one follows it
	vec3_t	maxs;
	int	count;		// triangles, 0 for a node with children
} mesh_node_t;

struct mesh_s
{
	mesh_t		*next;		// a map that is edited is made of parts, each with a tree of its own
	poolhandle_t	pool;
	int		numtris;
	int		numnodes;
	mesh_tri_t	*tris;
	mesh_node_t	*nodes;
	qboolean		world;
	qboolean		sky;		// has any
};

typedef struct
{
	vec3_t	start;
	vec3_t	move;
	vec3_t	size;		// half of the box
	__m128	low, high, wide;	// for Mesh_SweepHitsBox: what to add to a box, and 1 / move
	qboolean	point;
	qboolean	onlyfront;	// a line that comes from inside of something: out of it, and what comes then
	qboolean	startsolid;
	qboolean	allsolid;
	float	fraction;	// how far it can go
	float	contact;	// when it touches the first one, that is a bit later
	vec3_t	normal;		// of what is touched first
	const mesh_tri_t	*tri;
} mesh_sweep_t;

static mclipnode_t	mesh_clipnode[2];	// only its address matters
static uint		mesh_changes = 1;	// counts what was built, joined and moved

void Mesh_SetHull( hull_t *hull, mesh_t *mesh )
{
	hull->clipnodes = mesh_clipnode;
	hull->planes = (mplane_t *)mesh;
}

mesh_t *Mesh_ForHull( const hull_t *hull )
{
	return hull && hull->clipnodes == mesh_clipnode ? (mesh_t *)hull->planes : NULL;
}

int Mesh_NumTriangles( const mesh_t *mesh )
{
	int	count = 0;

	for( ; mesh; mesh = mesh->next )
		count += mesh->numtris;
	return count;
}

/*
------------------------------------------------------------------------------
	tree of boxes
------------------------------------------------------------------------------
*/
static float Mesh_BoxArea( const vec3_t mins, const vec3_t maxs )
{
	vec3_t	size;

	VectorSubtract( maxs, mins, size );
	return size[0] * size[1] + size[1] * size[2] + size[2] * size[0];
}

static void Mesh_AddTri( const mesh_tri_t *tri, vec3_t mins, vec3_t maxs )
{
	int	i;

	for( i = 0; i < 3; i++ )
		AddPointToBounds( tri->v[i], mins, maxs );
}

static float Mesh_Center( const mesh_tri_t *tri, int axis )
{
	return ( tri->v[0][axis] + tri->v[1][axis] + tri->v[2][axis] ) * ( 1.0f / 3.0f );
}

static void Mesh_Split( mesh_t *mesh, int index, int depth )
{
	mesh_node_t	*node = &mesh->nodes[index];
	const int		first = node->first, count = node->count;
	mesh_tri_t	*tris = mesh->tris + first;
	float		best = 1e30f, bestdist = 0.0f;
	int		i, j, axis, bestaxis = -1, left;

	ClearBounds( node->mins, node->maxs );
	for( i = 0; i < count; i++ )
		Mesh_AddTri( &tris[i], node->mins, node->maxs );
	if( count <= MESH_LEAF_TRIS || depth >= MESH_STACK - 2 )
		return;

	for( axis = 0; axis < 3; axis++ )
	{
		struct { vec3_t mins, maxs; int count; } bins[MESH_BINS];
		float	low = 1e30f, high = -1e30f, scale, cost[MESH_BINS];
		vec3_t	mins, maxs;
		int	n;

		for( i = 0; i < count; i++ )
		{
			const float	center = Mesh_Center( &tris[i], axis );

			low = Q_min( low, center );
			high = Q_max( high, center );
		}
		if( high - low < 0.01f ) continue;
		scale = MESH_BINS / ( high - low );

		for( i = 0; i < MESH_BINS; i++ )
		{
			ClearBounds( bins[i].mins, bins[i].maxs );
			bins[i].count = 0;
		}
		for( i = 0; i < count; i++ )
		{
			j = bound( 0, (int)(( Mesh_Center( &tris[i], axis ) - low ) * scale ), MESH_BINS - 1 );
			Mesh_AddTri( &tris[i], bins[j].mins, bins[j].maxs );
			bins[j].count++;
		}

		// cost[i]: split before bin i
		ClearBounds( mins, maxs );
		for( i = 0, n = 0; i < MESH_BINS - 1; i++ )
		{
			if( bins[i].count )
			{
				AddPointToBounds( bins[i].mins, mins, maxs );
				AddPointToBounds( bins[i].maxs, mins, maxs );
				n += bins[i].count;
			}
			cost[i + 1] = n ? n * Mesh_BoxArea( mins, maxs ) : 1e30f;
		}
		ClearBounds( mins, maxs );
		for( i = MESH_BINS - 1, n = 0; i > 0; i-- )
		{
			if( bins[i].count )
			{
				AddPointToBounds( bins[i].mins, mins, maxs );
				AddPointToBounds( bins[i].maxs, mins, maxs );
				n += bins[i].count;
			}
			if( n && cost[i] + n * Mesh_BoxArea( mins, maxs ) < best )
			{
				best = cost[i] + n * Mesh_BoxArea( mins, maxs );
				bestaxis = axis;
				bestdist = low + i / scale;
			}
		}
	}

	left = 0;
	if( bestaxis >= 0 )
	{
		for( i = 0; i < count; i++ )
		{
			if( Mesh_Center( &tris[i], bestaxis ) < bestdist )
			{
				const mesh_tri_t	swap = tris[i];

				tris[i] = tris[left];
				tris[left++] = swap;
			}
		}
	}
	if( left == 0 || left == count )
		left = count / 2;	// all in one place

	i = mesh->numnodes;
	mesh->numnodes += 2;
	node->first = i;
	node->count = 0;
	mesh->nodes[i].first = first;
	mesh->nodes[i].count = left;
	mesh->nodes[i + 1].first = first + left;
	mesh->nodes[i + 1].count = count - left;
	Mesh_Split( mesh, i, depth + 1 );
	Mesh_Split( mesh, i + 1, depth + 1 );
}

static const float *Mesh_SurfaceVertex( const model_t *mod, const msurface_t *surf, int i )
{
	const int	e = mod->surfedges[surf->firstedge + i];

	return mod->vertexes[e >= 0 ? mod->edges[e].v[0] : mod->edges[-e].v[1]].position;
}

static void Mesh_Fill( mesh_t *mesh, const model_t *mod, int first, int numsurfaces )
{
	int	i, j, count = 0;

	for( i = first; i < first + numsurfaces; i++ )
		count += Q_max( 0, mod->surfaces[mod->firstmodelsurface + i].numedges - 2 );

	mesh->sky = false;
	mesh->numtris = 0;
	mesh->tris = Mem_Malloc( mesh->pool, Q_max( count, 1 ) * sizeof( mesh_tri_t ));

	for( i = first; i < first + numsurfaces; i++ )
	{
		const msurface_t	*surf = &mod->surfaces[mod->firstmodelsurface + i];
		const char	*texture = surf->texinfo && surf->texinfo->texture ? surf->texinfo->texture->name : "";
		const int		tool = surf->texinfo ? surf->texinfo->flags : 0;
		int		bits = 0;

		if( FBitSet( tool, TEX_NOTSOLID ) || ( mesh->world && FBitSet( surf->flags, SURF_DRAWTURB )))
			continue;
		if( FBitSet( surf->flags, SURF_DRAWSKY ))
		{
			SetBits( bits, MESH_SKY );
			mesh->sky = true;
		}
		if( FBitSet( tool, TEX_CLIP )) SetBits( bits, MESH_CLIP );
		if( texture[0] == '{' ) SetBits( bits, MESH_FENCE );

		for( j = 2; j < surf->numedges; j++ )
		{
			mesh_tri_t	*tri = &mesh->tris[mesh->numtris];
			vec3_t		a, b;

			VectorCopy( Mesh_SurfaceVertex( mod, surf, 0 ), tri->v[0] );
			VectorCopy( Mesh_SurfaceVertex( mod, surf, j - 1 ), tri->v[1] );
			VectorCopy( Mesh_SurfaceVertex( mod, surf, j ), tri->v[2] );
			VectorSubtract( tri->v[1], tri->v[0], a );
			VectorSubtract( tri->v[2], tri->v[0], b );
			CrossProduct( a, b, tri->normal );
			if( VectorLength( tri->normal ) < 0.001f )
				continue;	// a line

			// the plane of the surface is better than one from a thin triangle
			if( FBitSet( surf->flags, SURF_PLANEBACK )) VectorNegate( surf->plane->normal, tri->normal );
			else VectorCopy( surf->plane->normal, tri->normal );
			tri->surface = i;
			tri->flags = bits;
			mesh->numtris++;
		}
	}

	mesh->nodes = Mem_Calloc( mesh->pool, Q_max( mesh->numtris * 2, 1 ) * sizeof( mesh_node_t ));
	mesh->numnodes = 1;
	mesh->nodes[0].count = mesh->numtris;
	Mesh_Split( mesh, 0, 0 );
}

mesh_t *Mesh_BuildPart( poolhandle_t pool, const model_t *mod, int first, int numsurfaces )
{
	mesh_t	*mesh = Mem_Calloc( pool, sizeof( *mesh ));

	mesh->pool = pool;
	mesh->world = mod->name[0] != '*';
	mesh_changes++;
	Mesh_Fill( mesh, mod, first, numsurfaces );
	return mesh;
}

mesh_t *Mesh_Build( poolhandle_t pool, const model_t *mod )
{
	return Mesh_BuildPart( pool, mod, 0, mod->nummodelsurfaces );
}

void Mesh_Join( mesh_t *mesh, mesh_t *part )
{
	while( mesh->next ) mesh = mesh->next;
	mesh->next = part;
	mesh_changes++;
}

static mesh_t *Mesh_Part( mesh_t *mesh, int part )
{
	for( ; mesh && part > 0; part-- ) mesh = mesh->next;
	return mesh;
}

qboolean Mesh_HasPart( const mesh_t *mesh, int part )
{
	return Mesh_Part( (mesh_t *)mesh, part ) != NULL;
}

void Mesh_RebuildPart( mesh_t *mesh, int part, const model_t *mod, int first, int numsurfaces )
{
	mesh = Mesh_Part( mesh, part );
	if( !mesh ) return;
	Mem_Free( mesh->tris );
	Mem_Free( mesh->nodes );
	mesh_changes++;
	Mesh_Fill( mesh, mod, first, numsurfaces );
}

void Mesh_MovePart( mesh_t *mesh, int part, const vec3_t delta )
{
	int	i, j;

	mesh = Mesh_Part( mesh, part );
	if( !mesh || !mesh->numtris ) return;
	mesh_changes++;
	for( i = 0; i < mesh->numtris; i++ )
		for( j = 0; j < 3; j++ )
			VectorAdd( mesh->tris[i].v[j], delta, mesh->tris[i].v[j] );
	for( i = 0; i < mesh->numnodes; i++ )
	{
		VectorAdd( mesh->nodes[i].mins, delta, mesh->nodes[i].mins );
		VectorAdd( mesh->nodes[i].maxs, delta, mesh->nodes[i].maxs );
	}
}

void Mesh_PartBounds( const mesh_t *mesh, int part, vec3_t mins, vec3_t maxs )
{
	mesh = Mesh_Part( (mesh_t *)mesh, part );
	ClearBounds( mins, maxs );
	if( !mesh || !mesh->numtris ) return;
	VectorCopy( mesh->nodes[0].mins, mins );
	VectorCopy( mesh->nodes[0].maxs, maxs );
}

/*
------------------------------------------------------------------------------
	moving a box or a point
------------------------------------------------------------------------------
*/
// All three axes at once: this is what most of the time of a trace goes into, and of working out what can be seen
static qboolean Mesh_SweepHitsBox( const mesh_sweep_t *s, const vec3_t mins, const vec3_t maxs, float *enter )
{
	// both are followed by a number in a mesh_node_t
	const __m128	mask = _mm_castsi128_ps( _mm_set_epi32( 0, -1, -1, -1 ));
	const __m128	a = _mm_mul_ps( _mm_add_ps( _mm_and_ps( _mm_loadu_ps( mins ), mask ), s->low ), s->wide );
	const __m128	b = _mm_mul_ps( _mm_add_ps( _mm_and_ps( _mm_loadu_ps( maxs ), mask ), s->high ), s->wide );
	__m128		in = _mm_min_ps( a, b ), out = _mm_max_ps( a, b );

	in = _mm_max_ps( in, _mm_movehl_ps( in, in ));
	in = _mm_max_ss( in, _mm_shuffle_ps( in, in, 1 ));
	in = _mm_max_ss( in, _mm_setzero_ps( ));
	out = _mm_min_ps( _mm_or_ps( out, _mm_andnot_ps( mask, _mm_set1_ps( 1e30f ))), _mm_set1_ps( s->contact ));
	out = _mm_min_ps( out, _mm_movehl_ps( out, out ));
	out = _mm_min_ss( out, _mm_shuffle_ps( out, out, 1 ));
	*enter = _mm_cvtss_f32( in );
	return _mm_comile_ss( in, out );
}

/*
------------------------------------------------------------------------------
	moving something with a size

	A true box would stay 22 units away from a diagonal wall and hover above slopes. The compiler of the original maps
	avoided that: there, a player is 16 units from any wall, and the middle of the feet is on the slope. The same
	comes from choosing the shape by the triangle:
		flat floors and ceilings	the box, but 16 units from slanted edges, too
		slopes one can walk on	a thin capsule: the feet are nearly a point
		walls, steep slopes		a capsule as wide as the box
	For each triangle the shape is fixed, so the places where one can be do not depend on how one got there.

	Who slides along a corner touches two surfaces all the time, and numbers are rounded. So being TOUCH_SLOP inside
	of something is still outside, and a move that is parallel to a surface up to rounding doesn't run into it.
------------------------------------------------------------------------------
*/
#define FLAT_NORMAL		0.9995f
#define WALK_NORMAL		0.7f
#define FOOT_RADIUS		4.0f
#define TOUCH_SLOP		0.02f
#define EDGE_LATER		0.0001f	// when a surface and an edge are touched at once, it's the surface
#define PARALLEL		0.00001f	// how much of a move goes toward the surface

typedef struct
{
	vec3_t	v[3];		// relative to the start
	float	radius;
	float	reach;		// half length of the line inside the capsule, or half height of the box
	float	time;		// 0-1, of the contact
	float	parallel;		// a move toward a surface that is not longer is none
	qboolean	face;		// touched the triangle itself and not its edge
	vec3_t	normal;
} mesh_hit_t;

static void Mesh_Contact( mesh_hit_t *h, float time, const vec3_t normal )
{
	if( time < 0.0f || time >= h->time ) return;
	h->time = time;
	VectorCopy( normal, h->normal );
}

// squared distance of two lines from a to a + u and b to b + v
static float Mesh_LineDistance( const vec3_t a, const vec3_t u, const vec3_t b, const vec3_t v )
{
	const float	uu = DotProduct( u, u ), vv = DotProduct( v, v ), uv = DotProduct( u, v );
	const float	det = uu * vv - uv * uv;
	vec3_t		w;
	float		s = 0.0f, t, uw, vw;

	VectorSubtract( a, b, w );
	uw = DotProduct( u, w );
	vw = DotProduct( v, w );
	if( det > 1e-6f * uu * vv ) s = bound( 0.0f, ( uv * vw - vv * uw ) / det, 1.0f );
	t = vv > 0.0f ? ( uv * s + vw ) / vv : 0.0f;
	if( t < 0.0f || t > 1.0f )
	{
		t = bound( 0.0f, t, 1.0f );
		s = uu > 0.0f ? bound( 0.0f, ( uv * t - uw ) / uu, 1.0f ) : 0.0f;
	}
	w[0] += u[0] * s - v[0] * t;
	w[1] += u[1] * s - v[1] * t;
	w[2] += u[2] * s - v[2] * t;
	return DotProduct( w, w );
}

// p is on the plane of the triangle, or its shadow on it is meant
static qboolean Mesh_InTriangle( const vec3_t v[3], const vec3_t normal, const vec3_t p )
{
	float	sign = 0.0f;
	int	i;

	for( i = 0; i < 3; i++ )
	{
		vec3_t	edge, to, cross;
		float	side;

		VectorSubtract( v[( i + 1 ) % 3], v[i], edge );
		VectorSubtract( p, v[i], to );
		CrossProduct( edge, to, cross );
		side = DotProduct( cross, normal );
		if( side * sign < 0.0f ) return false;
		if( side != 0.0f ) sign = side;
	}
	return true;
}

// does the capsule at this place touch the triangle?
static qboolean Mesh_CapsuleTouches( const mesh_hit_t *h, const vec3_t normal, const vec3_t place )
{
	vec3_t	line = { 0.0f, 0.0f, h->reach * 2.0f }, low = { place[0], place[1], place[2] - h->reach }, edge;
	float	d1 = DotProduct( low, normal ) - DotProduct( h->v[0], normal ), d2 = d1 + line[2] * normal[2];
	const float	radius = h->radius - TOUCH_SLOP;
	int	i;

	if( Q_min( d1, d2 ) >= radius || Q_max( d1, d2 ) <= -radius ) return false;
	for( i = 0; i < 3; i++ )
	{
		VectorSubtract( h->v[( i + 1 ) % 3], h->v[i], edge );
		if( Mesh_LineDistance( low, line, h->v[i], edge ) < radius * radius ) return true;
	}
	// not near an edge, so the middle of the triangle is what is left
	if( Mesh_InTriangle( h->v, normal, low ) && fabsf( d1 ) < radius ) return true;
	low[2] += line[2];
	if( Mesh_InTriangle( h->v, normal, low ) && fabsf( d2 ) < radius ) return true;
	if( d1 * d2 >= 0.0f ) return false;
	low[2] -= line[2] * d2 / ( d2 - d1 );
	return Mesh_InTriangle( h->v, normal, low );
}

// The place moves along move. Contact with a line of this radius, from a to a + edge
static void Mesh_HitLine( mesh_hit_t *h, const vec3_t move, const vec3_t a, const vec3_t edge )
{
	const float	ee = DotProduct( edge, edge ), me = DotProduct( move, edge ), ae = -DotProduct( a, edge );
	const float	aa = ee * DotProduct( move, move ) - me * me;
	const float	bb = -ee * DotProduct( a, move ) - ae * me;
	const float	cc = ee * ( DotProduct( a, a ) - h->radius * h->radius ) - ae * ae;
	const float	root = bb * bb - aa * cc;
	float		t, along;
	vec3_t		normal;

	if( ee < 1e-6f || aa <= 1e-6f * ee || -bb <= h->parallel * h->radius * ee || root < 0.0f ) return;
	if( cc < -2.0f * TOUCH_SLOP * h->radius * ee ) return;	// inside
	t = cc > 0.0f ? ( -bb - sqrtf( root )) / aa : 0.0f;
	along = ( ae + t * me ) / ee;
	if( t >= h->time || along < 0.0f || along > 1.0f ) return;
	normal[0] = t * move[0] - a[0] - along * edge[0];
	normal[1] = t * move[1] - a[1] - along * edge[1];
	normal[2] = t * move[2] - a[2] - along * edge[2];
	VectorNormalize( normal );
	Mesh_Contact( h, t, normal );
}

static void Mesh_HitCorner( mesh_hit_t *h, const vec3_t move, const vec3_t a )
{
	const float	aa = DotProduct( move, move ), bb = -DotProduct( a, move );
	const float	cc = DotProduct( a, a ) - h->radius * h->radius, root = bb * bb - aa * cc;
	float		t;
	vec3_t		normal;

	if( cc < -2.0f * TOUCH_SLOP * h->radius || -bb <= h->parallel * h->radius || root < 0.0f ) return;
	t = cc > 0.0f ? ( -bb - sqrtf( root )) / aa : 0.0f;
	if( t >= h->time ) return;
	VectorScale( move, t, normal );
	VectorSubtract( normal, a, normal );
	VectorNormalize( normal );
	Mesh_Contact( h, t, normal );
}

// the upright side above and below an edge
static void Mesh_HitSide( mesh_hit_t *h, const vec3_t move, const vec3_t a, const vec3_t edge )
{
	const float	flat = edge[0] * edge[0] + edge[1] * edge[1], length = sqrtf( flat );
	vec3_t		normal;
	float		distance, toward, t, u;

	if( length < 0.001f ) return;
	VectorSet( normal, edge[1] / length, -edge[0] / length, 0.0f );
	distance = -DotProduct( a, normal );
	if( distance < 0.0f )
	{
		VectorNegate( normal, normal );
		distance = -distance;
	}
	toward = -DotProduct( move, normal );
	if( distance < h->radius - TOUCH_SLOP || toward <= h->parallel ) return;
	t = Q_max( distance - h->radius, 0.0f ) / toward;
	if( t >= h->time ) return;
	u = (( t * move[0] - a[0] ) * edge[0] + ( t * move[1] - a[1] ) * edge[1] ) / flat;
	if( u < 0.0f || u > 1.0f ) return;
	if( fabsf( t * move[2] - a[2] - u * edge[2] ) > h->reach ) return;
	Mesh_Contact( h, t, normal );
}

static void Mesh_HitCapsule( mesh_hit_t *h, const vec3_t move, const vec3_t normal )
{
	const float	distance = -DotProduct( h->v[0], normal ), side = distance >= 0.0f ? 1.0f : -1.0f;
	const float	offset = h->radius + h->reach * fabsf( normal[2] ), toward = -DotProduct( move, normal ) * side;
	int		i, k;

	if( fabsf( distance ) >= offset - TOUCH_SLOP && toward > h->parallel )
	{
		const float	t = Q_max( fabsf( distance ) - offset, 0.0f ) / toward;
		vec3_t		contact, out;

		VectorScale( normal, side, out );
		VectorMAM( t, move, -h->radius, out, contact );
		contact[2] -= out[2] > 0.0f ? h->reach : out[2] < 0.0f ? -h->reach : 0.0f;
		if( Mesh_InTriangle( h->v, normal, contact )) Mesh_Contact( h, t, out );
		h->face = h->time < 1.0f;
		if( h->face ) return;	// its edges come later
	}

	for( i = 0; i < 3; i++ )
	{
		vec3_t	edge, a, up = { 0.0f, 0.0f, h->reach * 2.0f };

		VectorSubtract( h->v[( i + 1 ) % 3], h->v[i], edge );
		VectorCopy( h->v[i], a );
		if( h->reach > 0.0f ) Mesh_HitSide( h, move, a, edge );
		a[2] -= h->reach;
		if( h->reach > 0.0f ) Mesh_HitLine( h, move, a, up );
		for( k = 0; k < ( h->reach > 0.0f ? 2 : 1 ); k++, a[2] += up[2] )
		{
			Mesh_HitLine( h, move, a, edge );
			Mesh_HitCorner( h, move, a );
		}
	}
}

typedef struct
{
	float	enter, leave;
	qboolean	startout, endout;
	vec3_t	normal;
} mesh_clip_t;

// false when the move stays on the outside of the plane
static qboolean Mesh_ClipPlane( mesh_clip_t *c, const vec3_t move, const vec3_t normal, float distance, float parallel )
{
	const float	toward = -DotProduct( move, normal );
	float		d1 = -distance, d2 = d1 - toward;

	if( d1 < 0.0f && d1 >= -TOUCH_SLOP )
	{
		// on the surface
		if( toward <= parallel ) d1 = d2 = 0.0f;
		else d1 = 0.0f;
	}
	else if( d1 >= 0.0f && toward <= parallel ) d2 = d1;

	if( d1 >= 0.0f ) c->startout = true;
	if( d2 >= 0.0f ) c->endout = true;
	if( d1 >= 0.0f && d2 >= 0.0f ) return false;
	if( d1 < 0.0f && d2 < 0.0f ) return true;

	if( d1 > d2 )
	{
		if( d1 / ( d1 - d2 ) > c->enter )
		{
			c->enter = d1 / ( d1 - d2 );
			VectorCopy( normal, c->normal );
		}
	}
	else c->leave = Q_min( c->leave, d1 / ( d1 - d2 ));
	return true;
}

// A flat face grows by the radius to all sides, with square corners. True when the shape touches it from the start
static qboolean Mesh_HitFlat( mesh_hit_t *h, const vec3_t size, const vec3_t move, qboolean *endtouches )
{
	mesh_clip_t	c = { -1.0f, 1.0f };
	int		i, axis;

	for( axis = 0; axis < 3; axis++ )
	{
		const float	grow = size[axis];
		vec3_t		normal = { 0.0f, 0.0f, 0.0f };

		normal[axis] = 1.0f;
		if( !Mesh_ClipPlane( &c, move, normal, Q_max( h->v[0][axis], Q_max( h->v[1][axis], h->v[2][axis] )) + grow, h->parallel )) return false;
		normal[axis] = -1.0f;
		if( !Mesh_ClipPlane( &c, move, normal, grow - Q_min( h->v[0][axis], Q_min( h->v[1][axis], h->v[2][axis] )), h->parallel )) return false;
	}
	for( i = 0; i < 3; i++ )
	{
		const float	*a = h->v[i], *b = h->v[( i + 1 ) % 3], *third = h->v[( i + 2 ) % 3];
		vec3_t		normal = { b[1] - a[1], a[0] - b[0], 0.0f };

		VectorNormalize( normal );
		if( DotProduct( third, normal ) > DotProduct( a, normal )) VectorNegate( normal, normal );
		if( !Mesh_ClipPlane( &c, move, normal, DotProduct( a, normal ) + h->radius, h->parallel )) return false;
	}
	if( !c.startout )
	{
		*endtouches = !c.endout;
		return true;
	}
	if( c.enter >= 0.0f && c.enter < c.leave ) Mesh_Contact( h, c.enter, c.normal );
	h->face = fabsf( h->normal[2] ) > 0.5f;
	return false;
}

static void Mesh_SweepBoxTri( mesh_sweep_t *s, const mesh_tri_t *tri )
{
	const float	slope = fabsf( tri->normal[2] );
	const vec3_t	none = { 0.0f, 0.0f, 0.0f };
	qboolean		starttouches, endtouches = false;
	mesh_hit_t	h;
	float		into;
	int		i;

	for( i = 0; i < 3; i++ )
		VectorSubtract( tri->v[i], s->start, h.v[i] );
	h.radius = Q_min( s->size[0], s->size[1] );
	h.time = 1.0f;
	h.face = false;
	h.parallel = VectorLength( s->move ) * PARALLEL;
	VectorClear( h.normal );

	if( slope >= FLAT_NORMAL )
	{
		h.reach = s->size[2];
		starttouches = Mesh_HitFlat( &h, s->size, s->move, &endtouches );
	}
	else
	{
		h.radius = Q_min( h.radius, s->size[2] );
		if( slope >= WALK_NORMAL ) h.radius = Q_min( h.radius, FOOT_RADIUS );
		h.reach = s->size[2] - h.radius;
		starttouches = Mesh_CapsuleTouches( &h, tri->normal, none );
		if( starttouches ) endtouches = Mesh_CapsuleTouches( &h, tri->normal, s->move );
		else if( !VectorIsNull( s->move )) Mesh_HitCapsule( &h, s->move, tri->normal );
	}
	if( starttouches )
	{
		s->startsolid = true;
		if( endtouches ) s->allsolid = true;
		return;
	}
	if( h.time >= 1.0f ) return;

	// stop a bit before the surface, like the hulls of a BSP
	into = -DotProduct( s->move, h.normal );
	if( into <= 0.0f ) return;
	s->fraction = Q_min( s->fraction, Q_max( h.time - DIST_EPSILON / into, 0.0f ));

	// Close to a wall the fraction is 0 for all that is near. The normal has to be that of the wall and not of
	// an edge in it, which would be touched a bit later: they differ, and that wedges the player in a corner
	if( !h.face ) h.time += EDGE_LATER;
	if( h.time < s->contact )
	{
		s->contact = h.time;
		s->tri = tri;
		VectorCopy( h.normal, s->normal );
	}
}

static void Mesh_SweepPointTri( mesh_sweep_t *s, const mesh_tri_t *tri )
{
	const float	side = DotProduct( s->start, tri->normal ) - DotProduct( tri->v[0], tri->normal );
	const float	toward = DotProduct( s->move, tri->normal );
	const float	d1 = side >= 0.0f ? side : -side, d2 = side >= 0.0f ? side + toward : -side - toward;
	vec3_t		hit;
	float		f;
	int		i;

	if( d2 >= 0.0f ) return;	// does not reach the other side
	if( s->onlyfront && side < 0.0f ) return;
	f = d1 / ( d1 - d2 );
	VectorMA( s->start, f, s->move, hit );

	for( i = 0; i < 3; i++ )
	{
		vec3_t	edge, to, out, third;

		VectorSubtract( tri->v[( i + 1 ) % 3], tri->v[i], edge );
		VectorSubtract( hit, tri->v[i], to );
		CrossProduct( edge, tri->normal, out );
		VectorSubtract( tri->v[( i + 2 ) % 3], tri->v[i], third );
		if( DotProduct( third, out ) > 0.0f ) VectorNegate( out, out );
		if( DotProduct( to, out ) > EDGE_TOLERANCE * VectorLength( edge )) return;
	}

	s->fraction = Q_min( s->fraction, Q_max(( d1 - DIST_EPSILON ) / ( d1 - d2 ), 0.0f ));
	if( f < s->contact )
	{
		s->contact = f;
		s->tri = tri;
		VectorScale( tri->normal, side >= 0.0f ? 1.0f : -1.0f, s->normal );
	}
}

static void Mesh_SweepPart( const mesh_t *mesh, mesh_sweep_t *s, int ignore )
{
	int	stack[MESH_STACK], depth = 0, i;
	float	enter;

	if( !mesh->numtris || !Mesh_SweepHitsBox( s, mesh->nodes[0].mins, mesh->nodes[0].maxs, &enter ))
		return;
	stack[depth++] = 0;
	while( depth )
	{
		const mesh_node_t	*node = &mesh->nodes[stack[--depth]];

		if( node->count )
		{
			for( i = node->first; i < node->first + node->count; i++ )
			{
				if( FBitSet( mesh->tris[i].flags, ignore )) continue;
				if( s->point ) Mesh_SweepPointTri( s, &mesh->tris[i] );
				else Mesh_SweepBoxTri( s, &mesh->tris[i] );
			}
		}
		else
		{
			const mesh_node_t	*a = &mesh->nodes[node->first], *b = a + 1;
			float		entera, enterb;
			const qboolean	hita = Mesh_SweepHitsBox( s, a->mins, a->maxs, &entera );
			const qboolean	hitb = Mesh_SweepHitsBox( s, b->mins, b->maxs, &enterb );

			// the nearer one first
			if( hita && hitb )
			{
				stack[depth++] = entera <= enterb ? node->first + 1 : node->first;
				stack[depth++] = entera <= enterb ? node->first : node->first + 1;
			}
			else if( hita ) stack[depth++] = node->first;
			else if( hitb ) stack[depth++] = node->first + 1;
		}
	}
}

static void Mesh_Sweep( const mesh_t *mesh, mesh_sweep_t *s, const vec3_t start, const vec3_t end, const vec3_t size, int ignore )
{
	float	low[4] = { 0.0f }, high[4] = { 0.0f }, wide[4] = { 0.0f };
	int	i;

	VectorCopy( start, s->start );
	VectorSubtract( end, start, s->move );
	VectorCopy( size, s->size );
	for( i = 0; i < 3; i++ )
	{
		low[i] = -s->size[i] - DIST_EPSILON * 2.0f - s->start[i];
		high[i] = s->size[i] + DIST_EPSILON * 2.0f - s->start[i];
		// no move: a box that is beside it is infinitely far away
		wide[i] = s->move[i] != 0.0f ? 1.0f / s->move[i] : 1e30f;
	}
	s->low = _mm_loadu_ps( low );
	s->high = _mm_loadu_ps( high );
	s->wide = _mm_loadu_ps( wide );
	s->point = VectorIsNull( size );
	s->startsolid = s->allsolid = false;
	s->onlyfront = FBitSet( ignore, MESH_BACKS ) != 0;
	s->fraction = s->contact = 1.0f;
	s->tri = NULL;
	VectorClear( s->normal );
	for( ; mesh; mesh = mesh->next )
		Mesh_SweepPart( mesh, s, ignore );
}

/*
------------------------------------------------------------------------------
	what a place is made of
------------------------------------------------------------------------------
*/
// The first surface in any direction shows its back when the place is inside of something. 0: nothing there
static int Mesh_Side( const mesh_t *mesh, const vec3_t p, const vec3_t direction )
{
	mesh_sweep_t	s;
	vec3_t		end;

	VectorMA( p, 131072.0f, direction, end );
	Mesh_Sweep( mesh, &s, p, end, vec3_origin, MESH_FENCE|MESH_CLIP );
	if( !s.tri ) return 0;
	if( FBitSet( s.tri->flags, MESH_SKY )) return 1;	// open, whichever side it shows
	return DotProduct( s.tri->normal, direction ) > 0.0f ? -1 : 1;
}

// Shots that hit the sky end just behind it, and the game asks if they are in the sky
#define SKY_DEPTH		1.0f

static qboolean Mesh_NearSkyPart( const mesh_t *mesh, const vec3_t p )
{
	int	stack[MESH_STACK], depth = 0, i;

	if( !mesh->sky ) return false;
	stack[depth++] = 0;
	while( depth )
	{
		const mesh_node_t	*node = &mesh->nodes[stack[--depth]];

		for( i = 0; i < 3 && p[i] > node->mins[i] - SKY_DEPTH * 2.0f && p[i] < node->maxs[i] + SKY_DEPTH * 2.0f; i++ );
		if( i < 3 ) continue;
		if( !node->count )
		{
			stack[depth++] = node->first;
			stack[depth++] = node->first + 1;
			continue;
		}
		for( i = node->first; i < node->first + node->count; i++ )
		{
			const mesh_tri_t	*tri = &mesh->tris[i];

			if( FBitSet( tri->flags, MESH_SKY ) && fabsf( DotProduct( p, tri->normal ) - DotProduct( tri->v[0], tri->normal )) < SKY_DEPTH * 2.0f
				&& Mesh_InTriangle( tri->v, tri->normal, p )) return true;
		}
	}
	return false;
}

static qboolean Mesh_NearSky( const mesh_t *mesh, const vec3_t p )
{
	for( ; mesh; mesh = mesh->next )
		if( Mesh_NearSkyPart( mesh, p )) return true;
	return false;
}

static int Mesh_PointContents( const mesh_t *mesh, const vec3_t p )
{
	static const vec3_t	directions[3] = {{ 0.0137f, 0.0071f, 0.99988f }, { 0.0093f, -0.0191f, -0.99977f }, { 0.8213f, 0.5617f, 0.1003f }};
	int		side[3];

	if( Mesh_NearSky( mesh, p )) return CONTENTS_SKY;

	side[0] = Mesh_Side( mesh, p, directions[0] );
	side[1] = Mesh_Side( mesh, p, directions[1] );
	if( side[0] >= 0 && side[1] >= 0 ) return CONTENTS_EMPTY;
	if( side[0] * side[1] <= 0 )
	{
		side[2] = Mesh_Side( mesh, p, directions[2] );
		if( side[2] >= 0 ) return CONTENTS_EMPTY;
	}
	return CONTENTS_SOLID;
}

// The game asks in every frame if each thing that can fall, and each monster, is in water, and most of them lie still:
// the answers for the map are kept. Only for the thread of the game
static int Mesh_WorldContents( const mesh_t *mesh, const vec3_t p )
{
	static struct
	{
		const mesh_t	*mesh;
		uint		changes;
		vec3_t		at;
		int		contents;
	} known[16384], *k;
	const uint	*bits = (const uint *)p;

	k = &known[(( bits[0] * 73856093u ) ^ ( bits[1] * 19349663u ) ^ ( bits[2] * 83492791u )) >> 12 & 16383];
	if( k->mesh != mesh || k->changes != mesh_changes || memcmp( k->at, p, sizeof( k->at )))
	{
		k->contents = Mesh_PointContents( mesh, p );
		k->mesh = mesh;
		k->changes = mesh_changes;
		VectorCopy( p, k->at );
	}
	return k->contents;
}

int Mesh_HullContents( const hull_t *hull, const vec3_t p )
{
	const mesh_t	*mesh = Mesh_ForHull( hull );
	mesh_sweep_t	s;
	vec3_t		center, size;

	VectorAverage( hull->clip_mins, hull->clip_maxs, center );
	VectorSubtract( hull->clip_maxs, center, size );
	VectorAdd( p, center, center );

	if( !VectorIsNull( size ))
	{
		Mesh_Sweep( mesh, &s, center, center, size, 0 );
		if( s.startsolid ) return CONTENTS_SOLID;
	}
	return Mesh_WorldContents( mesh, center );
}

// A line hits the back of a surface. Does it come from inside? Things of fences are as solid as others, for the map a
// single card must not count
static qboolean Mesh_ComesFromInside( const mesh_t *mesh, const vec3_t start, const vec3_t move )
{
	mesh_sweep_t	s;
	vec3_t		end;

	if( mesh->world ) return Mesh_PointContents( mesh, start ) == CONTENTS_SOLID;
	VectorMA( start, -131072.0f / Q_max( VectorLength( move ), 0.001f ), move, end );
	Mesh_Sweep( mesh, &s, start, end, vec3_origin, MESH_CLIP );
	return s.tri && DotProduct( s.tri->normal, s.move ) > 0.0f;
}

void Mesh_HullTrace( const hull_t *hull, const vec3_t p1, const vec3_t p2, pmtrace_t *trace )
{
	const mesh_t	*mesh = Mesh_ForHull( hull );
	mesh_sweep_t	s;
	vec3_t		center, size, start, end;
	const qboolean	point = VectorIsNull( hull->clip_mins ) && VectorIsNull( hull->clip_maxs );

	VectorAverage( hull->clip_mins, hull->clip_maxs, center );
	VectorSubtract( hull->clip_maxs, center, size );
	VectorAdd( p1, center, start );
	VectorAdd( p2, center, end );
	Mesh_Sweep( mesh, &s, start, end, size, point ? MESH_CLIP : 0 );

	// A box is stuck when it touches a triangle. What is deep inside of a door or a crate is stuck, too, but not
	// what is behind a wall of the map: there may be cards and open shapes, and nobody should get stuck next to them
	if( !s.startsolid && !mesh->world && Mesh_PointContents( mesh, start ) == CONTENTS_SOLID )
	{
		s.startsolid = true;
		s.allsolid = Mesh_PointContents( mesh, end ) == CONTENTS_SOLID;
	}

	// A shot or a blast that begins inside of something comes out of it, as in a .bsp: the back of a wall stops nobody
	if( point && s.tri && DotProduct( s.tri->normal, s.move ) > 0.0f && !FBitSet( s.tri->flags, MESH_SKY ) && Mesh_ComesFromInside( mesh, start, s.move ))
	{
		Mesh_Sweep( mesh, &s, start, end, size, MESH_CLIP|MESH_BACKS );
		s.startsolid = true;
		s.allsolid = false;	// it left
	}

	if( point && s.tri && FBitSet( s.tri->flags, MESH_SKY ))
		s.fraction = Q_min( 1.0f, s.fraction + ( DIST_EPSILON + SKY_DEPTH ) / Q_max( fabsf( DotProduct( s.move, s.normal )), 0.001f ));

	trace->startsolid = s.startsolid;
	trace->allsolid = s.allsolid;
	trace->inopen = !s.allsolid;
	trace->fraction = s.fraction;
	VectorLerp( p1, s.fraction, p2, trace->endpos );
	if( s.tri )
	{
		VectorCopy( s.normal, trace->plane.normal );
		trace->plane.dist = DotProduct( trace->endpos, s.normal );
	}
}

int Mesh_LineSurface( const mesh_t *mesh, const vec3_t p1, const vec3_t p2, float *fraction )
{
	mesh_sweep_t	s;

	Mesh_Sweep( mesh, &s, p1, p2, vec3_origin, MESH_CLIP );
	if( fraction ) *fraction = s.fraction;
	return s.tri ? s.tri->surface : -1;
}

float Mesh_Line( const mesh_t *mesh, const vec3_t p1, const vec3_t p2 )
{
	mesh_sweep_t	s;

	Mesh_Sweep( mesh, &s, p1, p2, vec3_origin, MESH_CLIP|MESH_FENCE );
	return s.fraction;
}

// Between and around the areas of a joined map there is nothing: from there one sees the backs of walls, or no end
int Mesh_FrontsAround( const mesh_t *mesh, const vec3_t p )
{
	int	i, count = 0;

	for( i = 0; i < 14; i++ )
	{
		// not exactly along the axes, where the edges are
		vec3_t		direction = { 0.0137f, 0.0211f, 0.0173f }, end;
		mesh_sweep_t	s;

		if( i < 6 ) direction[i >> 1] += FBitSet( i, 1 ) ? 1.0f : -1.0f;
		else
		{
			direction[0] += FBitSet( i - 6, 1 ) ? 0.577f : -0.577f;
			direction[1] += FBitSet( i - 6, 2 ) ? 0.577f : -0.577f;
			direction[2] += FBitSet( i - 6, 4 ) ? 0.577f : -0.577f;
		}
		VectorMA( p, 131072.0f, direction, end );
		Mesh_Sweep( mesh, &s, p, end, vec3_origin, MESH_FENCE|MESH_CLIP );
		count += s.tri && DotProduct( s.tri->normal, direction ) < 0.0f;
	}
	return count;
}

qboolean Mesh_IsOpen( const mesh_t *mesh, const vec3_t p )
{
	return Mesh_PointContents( mesh, p ) != CONTENTS_SOLID;
}

void Mesh_Bounds( const mesh_t *mesh, vec3_t mins, vec3_t maxs )
{
	VectorCopy( mesh->nodes[0].mins, mins );
	VectorCopy( mesh->nodes[0].maxs, maxs );
	for( mesh = mesh->next; mesh; mesh = mesh->next )
	{
		if( !mesh->numtris ) continue;
		AddPointToBounds( mesh->nodes[0].mins, mins, maxs );
		AddPointToBounds( mesh->nodes[0].maxs, mins, maxs );
	}
}

uint Mesh_Hash( const mesh_t *mesh )
{
	uint	hash = 2166136261u;
	int	i, j;

	for( ; mesh; mesh = mesh->next )
	{
		for( i = 0; i < mesh->numtris; i++ )
		{
			const uint	*v = (const uint *)mesh->tris[i].v;

			for( j = 0; j < 9; j++ ) hash = ( hash ^ v[j] ) * 16777619u;
			hash = ( hash ^ mesh->tris[i].flags ) * 16777619u;
		}
	}
	return hash;
}

int Mesh_TriangleBox( const mesh_t *mesh, int index, vec3_t mins, vec3_t maxs )
{
	const mesh_tri_t	*tri;

	for( ; mesh->next && index >= mesh->numtris; mesh = mesh->next )
		index -= mesh->numtris;
	tri = &mesh->tris[index];
	ClearBounds( mins, maxs );
	Mesh_AddTri( tri, mins, maxs );
	return tri->flags;
}
