/*
nav_build.c - where monsters can walk in a map from Blender

A box of the size of a monster is put on the ground wherever the map has something, and takes steps of 16 units to four sides, with the rules
of sv_move.c. So what is found is what the monsters of the game can really do. Doors, crates and other things that may move do not stop it:
the places remember what stands in them. Places next to each other become rectangles, and those are saved as world.nav
next to world.glb (shared/nav_file.h). It takes some seconds in the background, a thread for each size.

"nav_ready" counts how often there was a new file for this map: the game reads it then (sdk/dlls/navmesh.cpp).
*/

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#undef GetObject
#include <stdio.h>
#include "common.h"
#include "xash3d_mathlib.h"
#include "server.h"
#include "mod_local.h"
#include "mesh_trace.h"
#include "nav_build.h"
#include "../../../shared/nav_file.h"

#define NAV_STEP		18.0f	// sv_stepsize
#define NAV_SLOPE		0.7f
#define NAV_MAX_PLACES	4000000
#define NAV_MAX_SIDE	24	// of a rectangle
#define NAV_UNEVEN		6.0f	// how much the ground may differ from a flat rectangle
#define NAV_BUCKET		( NAV_GRID * 32.0f )
#define NAV_FROM_SAVE	0x5A5A5A5Au	// for the hash of a file that was made from a saved game: things are gone there that a new game has
#define NAV_NARROW		24	// steps through a passage that lies beside the grid

typedef struct
{
	hull_t	hull;		// of its triangles
	vec3_t	origin, mins, maxs;
	qboolean	box;		// no triangles: only its box counts
	qboolean	turned;
	matrix4x4	matrix;
	int	moves;		// its number in the file, or -1
	int	model;
} nav_solid_t;

typedef struct
{
	vec3_t	at;
	int	x, y;
	int	to[4];		// where a step leads, -1: nowhere
	int	drop[4];
	byte	dropfar[4];
	int	next;		// with the same hash
	short	on, in[2];
	short	beside;		// not on the grid
	int	area;
	int	room;		// steps to the edge
} nav_place_t;

typedef struct
{
	int		size;
	vec3_t		mins, maxs;
	float		dropmost;
	nav_place_t	*places;
	int		numplaces, maxplaces;
	int		*hash;
	nav_area_t	*areas;
	int		numareas, maxareas;
	nav_link_t	*links;
	int		numlinks, maxlinks;
} nav_work_t;

#define NAV_HASH	( 1 << 18 )

static struct
{
	const mesh_t	*mesh;
	hull_t		hull;
	char		map[MAX_QPATH], path[MAX_QPATH];
	qboolean		tried;		// for this map
	qboolean		missing;		// there is no file that fits
	nav_header_t	head;
	nav_solid_t	*solids;
	int		numsolids;
	nav_object_t	*objects;
	int		*bucketfirst, *bucketlist;	// solids near a place
	int		low[2], count[2];
	vec3_t		*seeds;
	int		numseeds;
	float		( *trunks )[5];	// of trees (th_tree): place, half of the width, height
	int		numtrunks;
	nav_work_t	work[NAV_SIZES];
	HANDLE		threads[NAV_SIZES];
	volatile LONG	cancel, finished;
	double		started;
} nav;

static CVAR_DEFINE_AUTO( nav_ready, "0", 0, "counts how often there was a new world.nav, for the game" );

/*
------------------------------------------------------------------------------
	collision, from any thread
------------------------------------------------------------------------------
*/
#define NAV_FIXED	BIT( 0 )
#define NAV_MOVES	BIT( 1 )

typedef struct
{
	float	fraction;
	qboolean	startsolid;
	vec3_t	normal;
	int	solid;		// -1: the map
} nav_trace_t;

static void Nav_HullTrace( const hull_t *from, const vec3_t mins, const vec3_t maxs, const vec3_t a, const vec3_t b, pmtrace_t *tr )
{
	hull_t	hull = *from;

	VectorCopy( mins, hull.clip_mins );
	VectorCopy( maxs, hull.clip_maxs );
	memset( tr, 0, sizeof( *tr ));
	Mesh_HullTrace( &hull, a, b, tr );
}

// as SV_ClipMoveToEntity: the way is turned, the box of the monster is not
static void Nav_ToLocal( const nav_solid_t *s, const vec3_t at, vec3_t out )
{
	if( s->turned ) Matrix4x4_VectorITransform( s->matrix, at, out );
	else VectorSubtract( at, s->origin, out );
}

static int Nav_Near( const vec3_t p, const int **list )
{
	const int	x = (int)floorf( p[0] / NAV_BUCKET ) - nav.low[0], y = (int)floorf( p[1] / NAV_BUCKET ) - nav.low[1];
	int	i;

	if( x < 0 || y < 0 || x >= nav.count[0] || y >= nav.count[1] ) return 0;
	i = y * nav.count[0] + x;
	*list = nav.bucketlist + nav.bucketfirst[i];
	return nav.bucketfirst[i + 1] - nav.bucketfirst[i];
}

// a point when there is no size
static void Nav_Trace( const vec3_t mins, const vec3_t maxs, const vec3_t a, const vec3_t b, int what, nav_trace_t *out )
{
	const int	*list;
	pmtrace_t	tr;
	int	i, k, n;

	Nav_HullTrace( &nav.hull, mins, maxs, a, b, &tr );
	out->fraction = tr.fraction;
	out->startsolid = tr.startsolid;
	VectorCopy( tr.plane.normal, out->normal );
	out->solid = -1;
	n = Nav_Near( a, &list );
	for( i = 0; i < n; i++ )
	{
		const nav_solid_t	*s = &nav.solids[list[i]];
		vec3_t		la, lb;

		if( s->box || !FBitSet( what, s->moves >= 0 ? NAV_MOVES : NAV_FIXED )) continue;
		for( k = 0; k < 3; k++ )
			if( Q_max( a[k], b[k] ) + maxs[k] < s->mins[k] - 1.0f || Q_min( a[k], b[k] ) + mins[k] > s->maxs[k] + 1.0f ) break;
		if( k < 3 ) continue;
		Nav_ToLocal( s, a, la );
		Nav_ToLocal( s, b, lb );
		Nav_HullTrace( &s->hull, mins, maxs, la, lb, &tr );
		if( tr.startsolid ) out->startsolid = true;
		if( tr.fraction < out->fraction )
		{
			out->fraction = tr.fraction;
			if( s->turned ) Matrix4x4_VectorRotate( s->matrix, tr.plane.normal, out->normal );
			else VectorCopy( tr.plane.normal, out->normal );
			out->solid = list[i];
		}
	}
}

static qboolean Nav_Touches( const nav_work_t *w, const nav_solid_t *s, const vec3_t at )
{
	pmtrace_t	tr;
	vec3_t	local;
	int	k;

	for( k = 0; k < 3; k++ )
		if( at[k] + w->maxs[k] <= s->mins[k] || at[k] + w->mins[k] >= s->maxs[k] ) return false;
	if( s->box ) return true;
	Nav_ToLocal( s, at, local );
	Nav_HullTrace( &s->hull, w->mins, w->maxs, local, local, &tr );
	return tr.startsolid;
}

static float Nav_Rise( const vec3_t normal, const vec3_t from, const vec3_t to )
{
	if( normal[2] < NAV_SLOPE ) return 0.0f;
	return -( normal[0] * ( to[0] - from[0] ) + normal[1] * ( to[1] - from[1] )) / normal[2];
}

// the same as SV_CheckSlope in sv_move.c. on: becomes the object that holds a corner
static qboolean Nav_CheckBottom( const nav_work_t *w, const vec3_t at, int what, int *on )
{
	const float	reach = w->maxs[0] * 1.4143f, top = Q_max( NAV_STEP, Q_min( NAV_STEP + reach, w->maxs[2] - 1.0f ));
	vec3_t		start, stop, middle, normal, hit;
	nav_trace_t	tr;
	int		i, bad = 0;

	for( i = 0; i < 9; i++ )
	{
		// 0 the middle, 1 to 4 the corners, 5 to 8 a bit further in: a corner above a slit in the ground
		const int		corner = ( i - 1 ) & 3;
		const float	in = i > 4 ? 0.6f : 1.0f;

		if( i > 4 && !FBitSet( bad, 1 << corner )) continue;
		VectorCopy( at, start );
		if( i ) start[0] += in * ( FBitSet( corner, 1 ) ? w->maxs[0] : w->mins[0] );
		if( i ) start[1] += in * ( FBitSet( corner, 2 ) ? w->maxs[1] : w->mins[1] );
		VectorCopy( start, stop );
		start[2] += i ? top : NAV_STEP;
		stop[2] -= NAV_STEP + ( i ? reach : 0.0f );
		Nav_Trace( vec3_origin, vec3_origin, start, stop, what, &tr );
		VectorLerp( start, tr.fraction, stop, hit );
		if( !i )
		{
			int	k;

			for( k = 0; k < 4 && tr.fraction == 1.0f; k++ )
			{
				// the middle may be above a slit, too: between two steps of an open staircase
				const float	x = !k ? 5.0f : k == 1 ? -5.0f : 0.0f, y = k == 2 ? 5.0f : k == 3 ? -5.0f : 0.0f;
				const vec3_t	from = { start[0] + x, start[1] + y, start[2] }, to = { stop[0] + x, stop[1] + y, stop[2] };

				Nav_Trace( vec3_origin, vec3_origin, from, to, what, &tr );
				VectorLerp( from, tr.fraction, to, hit );
			}
			if( tr.fraction == 1.0f ) return false;
			VectorCopy( hit, middle );
			VectorCopy( tr.normal, normal );
			continue;
		}
		if( tr.fraction < 1.0f )
		{
			if( tr.solid >= 0 && nav.solids[tr.solid].moves >= 0 && *on < 0 ) *on = nav.solids[tr.solid].moves;
			if( hit[2] >= middle[2] - NAV_STEP ) continue;
			if( hit[2] >= middle[2] + Nav_Rise( normal, middle, hit ) - NAV_STEP ) continue;
			if( hit[2] >= middle[2] + Nav_Rise( tr.normal, middle, hit ) - NAV_STEP ) continue;
		}
		VectorSet( stop, middle[0], middle[1], start[2] );
		Nav_Trace( vec3_origin, vec3_origin, stop, start, what, &tr );
		if( tr.fraction < 1.0f ) continue;
		if( i > 4 ) return false;
		SetBits( bad, 1 << corner );
	}
	return true;
}

/*
------------------------------------------------------------------------------
	places
------------------------------------------------------------------------------
*/
static uint Nav_HashOf( int x, int y )
{
	return (( (uint)x * 73856093u ) ^ ( (uint)y * 19349663u )) >> 3 & ( NAV_HASH - 1 );
}

static int Nav_Find( const nav_work_t *w, int x, int y, float z )
{
	int	i;

	for( i = w->hash[Nav_HashOf( x, y )]; i >= 0; i = w->places[i].next )
		if( w->places[i].x == x && w->places[i].y == y && !w->places[i].beside && fabsf( w->places[i].at[2] - z ) < NAV_STEP ) return i;
	return -1;
}

static int Nav_FindBeside( const nav_work_t *w, int x, int y, const vec3_t at )
{
	int	i;

	for( i = w->hash[Nav_HashOf( x, y )]; i >= 0; i = w->places[i].next )
	{
		const nav_place_t	*p = &w->places[i];

		if( p->x == x && p->y == y && p->beside && p->at[0] == at[0] && p->at[1] == at[1] && fabsf( p->at[2] - at[2] ) < NAV_STEP ) return i;
	}
	return -1;
}

typedef struct
{
	vec3_t	at;
	short	on, in[2];
} nav_stand_t;

#define STAND_YES	0
#define STAND_NOT	1	// something is in the way
#define STAND_EDGE	2	// no ground

// a body comes from the height z to this place, up or down a step
static int Nav_Stand( const nav_work_t *w, float x, float y, float z, float up, float down, nav_stand_t *s )
{
	vec3_t		start = { x, y, z + up }, stop = { x, y, z - down };
	const int		*list;
	nav_trace_t	tr, all;
	float		height = -1e30f;
	int		i, n, count, on = -1;

	Nav_Trace( w->mins, w->maxs, start, stop, NAV_FIXED, &tr );
	if( tr.startsolid )
	{
		start[2] = z;
		Nav_Trace( w->mins, w->maxs, start, stop, NAV_FIXED, &tr );
		if( tr.startsolid ) return STAND_NOT;
	}
	if( tr.fraction < 1.0f ) height = start[2] + ( stop[2] - start[2] ) * tr.fraction;
	n = Nav_Near( start, &list );
	if( n )
	{
		// onto something that may move
		Nav_Trace( w->mins, w->maxs, start, stop, NAV_FIXED|NAV_MOVES, &all );
		if( !all.startsolid && all.fraction < 1.0f && all.solid >= 0 && nav.solids[all.solid].moves >= 0
			&& start[2] + ( stop[2] - start[2] ) * all.fraction > height + 0.5f )
		{
			height = start[2] + ( stop[2] - start[2] ) * all.fraction;
			on = nav.solids[all.solid].moves;
		}
	}
	if( height < -1e29f ) return STAND_EDGE;
	VectorSet( s->at, x, y, height );
	if( on < 0 && !Nav_CheckBottom( w, s->at, NAV_FIXED, &on ))
	{
		if( !n || !Nav_CheckBottom( w, s->at, NAV_FIXED|NAV_MOVES, &on )) return STAND_EDGE;
	}
	else if( on >= 0 && !Nav_CheckBottom( w, s->at, NAV_FIXED|NAV_MOVES, &on )) return STAND_EDGE;

	s->on = on;
	s->in[0] = s->in[1] = -1;
	for( i = count = 0; i < n; i++ )
	{
		const nav_solid_t	*o = &nav.solids[list[i]];

		if( o->moves == on && on >= 0 ) continue;
		if( o->moves < 0 && !o->box ) continue;	// was in the way already
		if( !Nav_Touches( w, o, s->at )) continue;
		if( o->moves < 0 ) return STAND_NOT;
		if( count < 2 ) s->in[count++] = o->moves;
	}
	return STAND_YES;
}

static int Nav_Add( nav_work_t *w, int x, int y, const nav_stand_t *s, qboolean beside )
{
	const uint	hash = Nav_HashOf( x, y );
	nav_place_t	*p;
	int		i;

	if( w->numplaces == w->maxplaces )
	{
		const int	more = w->maxplaces ? w->maxplaces * 2 : 65536;

		p = more > NAV_MAX_PLACES * 2 ? NULL : realloc( w->places, more * sizeof( *p ));
		if( !p ) return -1;
		w->places = p;
		w->maxplaces = more;
	}
	p = &w->places[w->numplaces];
	memset( p, 0, sizeof( *p ));
	VectorCopy( s->at, p->at );
	p->x = x;
	p->y = y;
	for( i = 0; i < 4; i++ ) p->to[i] = p->drop[i] = -1;
	p->on = s->on;
	p->in[0] = s->in[0];
	p->in[1] = s->in[1];
	p->beside = beside;
	p->area = -1;
	p->next = w->hash[hash];
	w->hash[hash] = w->numplaces;
	return w->numplaces++;
}

static const int nav_dx[4] = { 1, 0, -1, 0 }, nav_dy[4] = { 0, 1, 0, -1 };

// a passage that is too narrow for the grid: some units to the side of it, until the grid fits again
static void Nav_Squeeze( nav_work_t *w, int from, int side )
{
	static const float	offsets[4] = { 8, -8, 4, -4 };
	const vec3_t	begin = { w->places[from].at[0], w->places[from].at[1], w->places[from].at[2] };
	const int		x = w->places[from].x, y = w->places[from].y, dx = nav_dx[side], dy = nav_dy[side];
	int		k, n, i;

	for( k = 0; k < 4; k++ )
	{
		const float	ox = dy ? offsets[k] : 0.0f, oy = dx ? offsets[k] : 0.0f;
		nav_stand_t	way[NAV_NARROW], s;
		int		before, last = -1;

		if( Nav_Stand( w, begin[0] + ox, begin[1] + oy, begin[2], NAV_STEP, NAV_STEP, &s ) != STAND_YES ) continue;
		for( n = 0; n < NAV_NARROW; n++ )
		{
			const float	z = n ? way[n - 1].at[2] : s.at[2];
			nav_stand_t	grid;

			// it is only narrow as long as the middle does not fit
			if( n && Nav_Stand( w, begin[0] + dx * NAV_GRID * ( n + 1 ), begin[1] + dy * NAV_GRID * ( n + 1 ), z, NAV_STEP, NAV_STEP, &grid ) == STAND_YES )
			{
				nav_stand_t	corner;

				// first past the narrow part, then to the side
				if( Nav_Stand( w, begin[0] + dx * NAV_GRID * ( n + 1 ) + ox, begin[1] + dy * NAV_GRID * ( n + 1 ) + oy, z, NAV_STEP, NAV_STEP, &corner ) != STAND_YES ) break;
				last = Nav_Find( w, x + dx * ( n + 1 ), y + dy * ( n + 1 ), grid.at[2] );
				if( last < 0 ) last = Nav_Add( w, x + dx * ( n + 1 ), y + dy * ( n + 1 ), &grid, false );
				break;
			}
			if( Nav_Stand( w, begin[0] + dx * NAV_GRID * ( n + 1 ) + ox, begin[1] + dy * NAV_GRID * ( n + 1 ) + oy, z, NAV_STEP, NAV_STEP, &way[n] ) != STAND_YES ) break;
		}
		if( last < 0 || w->places[last].beside ) continue;
		for( i = 0, before = from; i < n; i++ )
		{
			int	here = Nav_FindBeside( w, x + dx * ( i + 1 ), y + dy * ( i + 1 ), way[i].at );

			if( here < 0 ) here = Nav_Add( w, x + dx * ( i + 1 ), y + dy * ( i + 1 ), &way[i], true );
			if( here < 0 ) return;
			if( w->places[before].to[side] < 0 ) w->places[before].to[side] = here;
			if( w->places[here].to[( side + 2 ) & 3] < 0 ) w->places[here].to[( side + 2 ) & 3] = before;
			before = here;
		}
		if( w->places[before].to[side] < 0 ) w->places[before].to[side] = last;
		if( w->places[last].to[( side + 2 ) & 3] < 0 ) w->places[last].to[( side + 2 ) & 3] = before;
		return;
	}
}

// over the edge, and what is below
static void Nav_Drop( nav_work_t *w, int from, int side )
{
	const vec3_t	at = { w->places[from].at[0], w->places[from].at[1], w->places[from].at[2] };
	const int		x = w->places[from].x, y = w->places[from].y;
	int		k, to;

	for( k = 1; k <= 4; k++ )
	{
		vec3_t		start = { at[0], at[1], at[2] + 1.0f }, stop = { at[0] + nav_dx[side] * NAV_GRID * k, at[1] + nav_dy[side] * NAV_GRID * k, at[2] + 1.0f };
		nav_trace_t	tr;
		nav_stand_t	s;

		Nav_Trace( w->mins, w->maxs, start, stop, NAV_FIXED|NAV_MOVES, &tr );
		if( tr.startsolid || tr.fraction < 1.0f ) return;
		if( Nav_Stand( w, stop[0], stop[1], at[2], 1.0f, w->dropmost, &s ) != STAND_YES ) continue;
		if( s.at[2] > at[2] - NAV_STEP || s.on >= 0 || s.in[0] >= 0 ) continue;
		to = Nav_Find( w, x + nav_dx[side] * k, y + nav_dy[side] * k, s.at[2] );
		if( to < 0 ) to = Nav_Add( w, x + nav_dx[side] * k, y + nav_dy[side] * k, &s, false );
		if( to < 0 || w->places[to].beside ) return;
		w->places[from].drop[side] = to;
		w->places[from].dropfar[side] = k;
		return;
	}
}

static void Nav_Walk( nav_work_t *w, int *done )
{
	for( ; *done < w->numplaces && w->numplaces < NAV_MAX_PLACES && !nav.cancel; ( *done )++ )
	{
		const int	here = *done;
		int	i;

		if( w->places[here].beside ) continue;	// has its ways already
		for( i = 0; i < 4; i++ )
		{
			const nav_place_t	p = w->places[here];
			const int		x = p.x + nav_dx[i], y = p.y + nav_dy[i];
			nav_stand_t	s;
			int		result, to;

			if( p.to[i] >= 0 ) continue;
			result = Nav_Stand( w, x * NAV_GRID, y * NAV_GRID, p.at[2], NAV_STEP, NAV_STEP, &s );
			if( result == STAND_YES )
			{
				to = Nav_Find( w, x, y, s.at[2] );
				if( to < 0 ) to = Nav_Add( w, x, y, &s, false );
				w->places[here].to[i] = to;
				continue;
			}
			if( result == STAND_EDGE ) Nav_Drop( w, here, i );
			else Nav_Squeeze( w, here, i );
		}
	}
}

/*
------------------------------------------------------------------------------
	rectangles
------------------------------------------------------------------------------
*/
static int Nav_Both( const nav_work_t *w, int from, int side )
{
	const int	to = w->places[from].to[side];

	return to >= 0 && w->places[to].to[( side + 2 ) & 3] == from ? to : -1;
}

static qboolean Nav_Alike( const nav_place_t *a, const nav_place_t *b )
{
	return a->on == b->on && a->in[0] == b->in[0] && a->in[1] == b->in[1] && !a->beside && !b->beside;
}

// how far it is to the next edge. Rectangles begin where that is most
static void Nav_Rooms( nav_work_t *w )
{
	int	i, k, round;
	qboolean	more = true;

	for( i = 0; i < w->numplaces; i++ ) w->places[i].room = 1;
	for( round = 1; more && round <= NAV_MAX_SIDE / 2; round++ )
	{
		more = false;
		for( i = 0; i < w->numplaces; i++ )
		{
			nav_place_t	*p = &w->places[i];

			if( p->room != round ) continue;
			for( k = 0; k < 4; k++ )
			{
				const int	to = Nav_Both( w, i, k );

				if( to < 0 || w->places[to].room < round || !Nav_Alike( p, &w->places[to] )) break;
			}
			if( k == 4 )
			{
				p->room = round + 1;
				more = true;
			}
		}
	}
}

typedef struct
{
	int	w, h;
	int	at[NAV_MAX_SIDE][NAV_MAX_SIDE];	// y, x
} nav_rect_t;

static qboolean Nav_IsFlat( const nav_work_t *w, const nav_rect_t *r )
{
	const float	a = w->places[r->at[0][0]].at[2], b = w->places[r->at[0][r->w - 1]].at[2];
	const float	c = w->places[r->at[r->h - 1][0]].at[2], d = w->places[r->at[r->h - 1][r->w - 1]].at[2];
	int		x, y;

	for( y = 0; y < r->h; y++ )
	{
		const float	fy = r->h > 1 ? (float)y / ( r->h - 1 ) : 0.0f;

		for( x = 0; x < r->w; x++ )
		{
			const float	fx = r->w > 1 ? (float)x / ( r->w - 1 ) : 0.0f;
			const float	z = ( a + ( b - a ) * fx ) * ( 1.0f - fy ) + ( c + ( d - c ) * fx ) * fy;

			if( fabsf( w->places[r->at[y][x]].at[2] - z ) > NAV_UNEVEN ) return false;
		}
	}
	return true;
}

static qboolean Nav_Grow( nav_work_t *w, nav_rect_t *r, int side )
{
	static nav_rect_t	unused;
	const qboolean	wide = !( side & 1 );
	const int		length = wide ? r->h : r->w;
	int		line[NAV_MAX_SIDE], i, x, y;
	nav_rect_t	bigger;

	(void)unused;
	if(( wide ? r->w : r->h ) >= NAV_MAX_SIDE ) return false;
	for( i = 0; i < length; i++ )
	{
		const int	from = side == 0 ? r->at[i][r->w - 1] : side == 2 ? r->at[i][0] : side == 1 ? r->at[r->h - 1][i] : r->at[0][i];
		const int	to = Nav_Both( w, from, side );

		if( to < 0 || w->places[to].area >= 0 || !Nav_Alike( &w->places[from], &w->places[to] )) return false;
		if( i && Nav_Both( w, line[i - 1], wide ? 1 : 0 ) != to ) return false;
		line[i] = to;
	}
	bigger.w = r->w + wide;
	bigger.h = r->h + !wide;
	for( y = 0; y < r->h; y++ )
		for( x = 0; x < r->w; x++ ) bigger.at[y + ( side == 3 )][x + ( side == 2 )] = r->at[y][x];
	for( i = 0; i < length; i++ )
	{
		if( wide ) bigger.at[i][side == 0 ? r->w : 0] = line[i];
		else bigger.at[side == 1 ? r->h : 0][i] = line[i];
	}
	if( !Nav_IsFlat( w, &bigger )) return false;
	*r = bigger;
	return true;
}

static int Nav_AddArea( nav_work_t *w, const nav_rect_t *r )
{
	const nav_place_t	*first = &w->places[r->at[0][0]];
	nav_area_t	*a;
	int		x, y;

	if( w->numareas == w->maxareas )
	{
		w->maxareas = w->maxareas ? w->maxareas * 2 : 4096;
		w->areas = realloc( w->areas, w->maxareas * sizeof( *a ));
	}
	a = &w->areas[w->numareas];
	memset( a, 0, sizeof( *a ));
	a->x = first->x;
	a->y = first->y;
	a->w = r->w;
	a->h = r->h;
	a->z[0] = first->at[2];
	a->z[1] = w->places[r->at[0][r->w - 1]].at[2];
	a->z[2] = w->places[r->at[r->h - 1][0]].at[2];
	a->z[3] = w->places[r->at[r->h - 1][r->w - 1]].at[2];
	a->on = first->on;
	a->in[0] = first->in[0];
	a->in[1] = first->in[1];
	if( first->beside )
	{
		// where it really is, in eighths
		a->pad = (short)(( (int)( first->at[0] - first->x * NAV_GRID ) + 64 ) << 8 | ( (int)( first->at[1] - first->y * NAV_GRID ) + 64 ));
	}
	for( y = 0; y < r->h; y++ )
		for( x = 0; x < r->w; x++ ) w->places[r->at[y][x]].area = w->numareas;
	return w->numareas++;
}

static void Nav_AddLink( nav_work_t *w, int from, int to, int side, int kind, int far_, int place )
{
	nav_area_t	*a = &w->areas[from];
	nav_link_t	*l;
	int		i;

	for( i = a->firstlink; i < w->numlinks; i++ )
	{
		l = &w->links[i];
		if( l->to == to && l->side == side && l->kind == kind && l->far_ == far_ && l->high == place - 1 )
		{
			l->high = place;
			return;
		}
	}
	if( w->numlinks == w->maxlinks )
	{
		w->maxlinks = w->maxlinks ? w->maxlinks * 2 : 16384;
		w->links = realloc( w->links, w->maxlinks * sizeof( *l ));
	}
	l = &w->links[w->numlinks++];
	memset( l, 0, sizeof( *l ));
	l->to = to;
	l->side = side;
	l->kind = kind;
	l->far_ = far_;
	l->low = l->high = place;
	a->numlinks++;
}

static int Nav_PartOf( int *parts, int i )
{
	while( parts[i] != i ) i = parts[i] = parts[parts[i]];
	return i;
}

static void Nav_Rectangles( nav_work_t *w )
{
	nav_rect_t	*r = malloc( sizeof( *r ));
	int		room, i, k, n, *first, *corner, *parts;

	Nav_Rooms( w );
	corner = malloc( Q_max( w->numplaces, 1 ) * sizeof( int ));
	first = corner;
	n = 0;
	for( room = NAV_MAX_SIDE; room > 0 && !nav.cancel; room-- )
	{
		for( i = 0; i < w->numplaces; i++ )
		{
			int	open = 15;

			if( w->places[i].room != room || w->places[i].area >= 0 ) continue;
			r->w = r->h = 1;
			r->at[0][0] = i;
			for( k = 0; open && !w->places[i].beside; k = ( k + 1 ) & 3 )
				if( FBitSet( open, 1 << k ) && !Nav_Grow( w, r, k )) ClearBits( open, 1 << k );
			corner[n++] = r->at[0][0];
			Nav_AddArea( w, r );
		}
	}
	if( nav.cancel ) goto done;
	for( i = 0; i < w->numareas; i++ )
	{
		nav_area_t	*a = &w->areas[i];
		int		side;

		a->firstlink = w->numlinks;
		for( side = 0; side < 4; side++ )
		{
			// along this side
			const int	length = side & 1 ? a->w : a->h;
			int	at = first[i], m;

			if( side == 0 ) for( m = 1; m < a->w; m++ ) at = w->places[at].to[0];
			if( side == 1 ) for( m = 1; m < a->h; m++ ) at = w->places[at].to[1];
			for( m = 0; m < length; m++ )
			{
				const nav_place_t	*p = &w->places[at];

				if( p->to[side] >= 0 ) Nav_AddLink( w, i, w->places[p->to[side]].area, side, NAV_WALK, 1, m );
				else if( p->drop[side] >= 0 ) Nav_AddLink( w, i, w->places[p->drop[side]].area, side, NAV_DROP, p->dropfar[side], m );
				at = p->to[side & 1 ? 0 : 1];
			}
		}
	}
	parts = malloc( Q_max( w->numareas, 1 ) * sizeof( int ));
	for( i = 0; i < w->numareas; i++ ) parts[i] = i;
	for( i = 0; i < w->numareas; i++ )
		for( k = 0; k < w->areas[i].numlinks; k++ )
			parts[Nav_PartOf( parts, i )] = Nav_PartOf( parts, w->links[w->areas[i].firstlink + k].to );
	for( i = 0; i < w->numareas; i++ ) w->areas[i].part = Nav_PartOf( parts, i );
	free( parts );
done:
	free( corner );
	free( r );
}

static DWORD WINAPI Nav_Work( void *which )
{
	nav_work_t	*w = which;
	int		i, k, h, done = 0;

	w->hash = malloc( NAV_HASH * sizeof( int ));
	for( i = 0; i < NAV_HASH; i++ ) w->hash[i] = -1;
	for( i = 0; i < nav.numseeds && !nav.cancel; i++ )
	{
		static const float	up[] = { 1, 18, 37, -18 };

		for( k = 0; k < 4; k++ )
		{
			const int	x = (int)floorf( nav.seeds[i][0] / NAV_GRID ) + ( k & 1 ), y = (int)floorf( nav.seeds[i][1] / NAV_GRID ) + ( k >> 1 );

			for( h = 0; h < 4; h++ )
			{
				nav_stand_t	s;

				if( Nav_Stand( w, x * NAV_GRID, y * NAV_GRID, nav.seeds[i][2] + up[h], 0.0f, 600.0f, &s ) != STAND_YES ) continue;
				if( Nav_Find( w, x, y, s.at[2] ) < 0 ) Nav_Add( w, x, y, &s, false );
				break;
			}
		}
		Nav_Walk( w, &done );
	}
	if( !nav.cancel ) Nav_Rectangles( w );
	if( !nav.cancel ) InterlockedIncrement( &nav.finished );
	return 0;
}

/*
------------------------------------------------------------------------------
	the map
------------------------------------------------------------------------------
*/
static uint Nav_HashString( uint hash, const char *s )
{
	for( ; *s; s++ ) hash = ( hash ^ (byte)*s ) * 16777619u;
	return ( hash ^ 1 ) * 16777619u;
}

// Places to begin at, and a number for the objects as the map has them, not as they are now
static uint Nav_ReadEntities( const model_t *world )
{
	char	*data = world->entities, key[256], token[2048], class_[128], model[64], origin[128], name[128], trunk[32], trunkheight[32];
	uint	hash = 2166136261u;
	int	most = 0, mosttrunks = 0;

	while(( data = COM_ParseFile( data, token, sizeof( token ))) && token[0] == '{' )
	{
		vec3_t	at = { 0.0f, 0.0f, 0.0f };

		class_[0] = model[0] = origin[0] = name[0] = trunk[0] = trunkheight[0] = 0;
		while(( data = COM_ParseFile( data, key, sizeof( key ))) && key[0] != '}' )
		{
			if( !( data = COM_ParseFile( data, token, sizeof( token )))) break;
			if( !Q_strcmp( key, "classname" )) Q_strncpy( class_, token, sizeof( class_ ));
			else if( !Q_strcmp( key, "model" )) Q_strncpy( model, token, sizeof( model ));
			else if( !Q_strcmp( key, "origin" )) Q_strncpy( origin, token, sizeof( origin ));
			else if( !Q_strcmp( key, "targetname" )) Q_strncpy( name, token, sizeof( name ));
			else if( !Q_strcmp( key, "trunk" )) Q_strncpy( trunk, token, sizeof( trunk ));
			else if( !Q_strcmp( key, "trunkheight" )) Q_strncpy( trunkheight, token, sizeof( trunkheight ));
		}
		if( !data ) break;
		if( origin[0] ) sscanf( origin, "%f %f %f", &at[0], &at[1], &at[2] );
		if( !Q_strcmp( class_, "th_tree" ))
		{
			// Its trunk is in the way (CTree in tree_colliders.cpp). From here and not from the running game, so that the file is the same whether
			// the game knows trees or not, and is made again when F10 has moved one. Without a trunk nobody can get there: nothing to begin at
			if( Q_atof( trunk ) <= 0.0f ) continue;
			if( nav.numtrunks == mosttrunks )
			{
				mosttrunks = mosttrunks ? mosttrunks * 2 : 1024;
				nav.trunks = realloc( nav.trunks, mosttrunks * sizeof( *nav.trunks ));
			}
			VectorCopy( at, nav.trunks[nav.numtrunks] );
			nav.trunks[nav.numtrunks][3] = Q_atof( trunk );
			nav.trunks[nav.numtrunks++][4] = Q_atof( trunkheight ) > 0.0f ? Q_atof( trunkheight ) : 128.0f;
			hash = Nav_HashString( Nav_HashString( Nav_HashString( Nav_HashString( hash, class_ ), origin ), trunk ), trunkheight );
			continue;
		}
		if( nav.numseeds + 2 > most )
		{
			most = most ? most * 2 : 4096;
			nav.seeds = realloc( nav.seeds, most * sizeof( vec3_t ));
		}
		if( model[0] == '*' )
		{
			const model_t	*mod = Mod_FindName( model, false );

			// triggers are switched off in tests
			if( Q_strncmp( class_, "trigger_", 8 ) && Q_strncmp( class_, "info_", 5 ))
			{
				hash = Nav_HashString( Nav_HashString( Nav_HashString( Nav_HashString( hash, class_ ), model ), origin ), name );
				if( mod && Mesh_ForHull( &mod->hulls[0] )) hash = ( hash ^ Mesh_Hash( Mesh_ForHull( &mod->hulls[0] ))) * 16777619u;
			}
			if( mod )
			{
				vec3_t	middle;

				VectorAverage( mod->mins, mod->maxs, middle );
				VectorAdd( middle, at, nav.seeds[nav.numseeds] );
				nav.numseeds++;
				VectorCopy( nav.seeds[nav.numseeds - 1], nav.seeds[nav.numseeds] );
				nav.seeds[nav.numseeds++][2] = mod->maxs[2] + at[2];
			}
		}
		else if( origin[0] )
		{
			VectorCopy( at, nav.seeds[nav.numseeds] );
			nav.numseeds++;
		}
	}
	return hash;
}

static qboolean Nav_IsSolid( const edict_t *ent )
{
	if( !Q_strcmp( SV_ClassName( ent ), "th_tree" )) return false;	// see Nav_ReadEntities
	if( FBitSet( ent->v.flags, FL_MONSTER|FL_CLIENT|FL_FAKECLIENT|FL_MONSTERCLIP|FL_KILLME )) return false;
	return ent->v.solid == SOLID_BSP || ( ent->v.solid == SOLID_BBOX && ent->v.movetype == MOVETYPE_NONE )
		|| ( ent->v.solid == SOLID_SLIDEBOX && !Q_strcmp( SV_ClassName( ent ), "tree_collider" ));
}

static qboolean Nav_Moves( const edict_t *ent )
{
	static const char	*const fixed[] = { "func_wall", "func_conveyor", "func_button", "func_rot_button", "func_tank", "func_friction", "func_illusionary",
		"tree_collider", "cycler", "cycler_sprite" };
	const char	*name = SV_ClassName( ent );
	int		i;

	for( i = 0; i < ARRAYSIZE( fixed ); i++ )
		if( !Q_strcmp( name, fixed[i] )) return ent->v.targetname && Q_strcmp( name, "func_button" ) && Q_strcmp( name, "func_rot_button" );
	return ent->v.solid == SOLID_BSP;
}

static void Nav_TakeSolids( void )
{
	vec3_t	mins, maxs;
	int	i, k, x, y, pass, *fill = NULL;

	nav.solids = calloc( svgame.numEntities + nav.numtrunks, sizeof( *nav.solids ));
	nav.objects = calloc( svgame.numEntities, sizeof( *nav.objects ));
	for( i = svs.maxclients + 1; i < svgame.numEntities; i++ )
	{
		const edict_t	*ent = EDICT_NUM( i );
		const model_t	*mod;
		nav_solid_t	*s = &nav.solids[nav.numsolids];

		if( !SV_IsValidEdict( ent ) || !Nav_IsSolid( ent )) continue;
		mod = ent->v.solid == SOLID_BSP ? SV_ModelHandle( ent->v.modelindex ) : NULL;
		if( ent->v.solid == SOLID_BSP && ( !mod || mod->type != mod_brush || !Mesh_ForHull( &mod->hulls[0] ))) continue;
		VectorCopy( ent->v.origin, s->origin );
		VectorCopy( ent->v.absmin, s->mins );
		VectorCopy( ent->v.absmax, s->maxs );
		for( k = 0; k < 3; k++ )
		{
			// SV_LinkEdict makes the box one unit larger
			s->mins[k] += 1.0f;
			s->maxs[k] -= 1.0f;
		}
		s->box = !mod;
		if( mod && !VectorIsNull( ent->v.angles ))
		{
			// the box of a turned thing is as wide as its farthest corner from the origin: closer
			s->turned = true;
			Matrix4x4_CreateFromEntity( s->matrix, ent->v.angles, ent->v.origin, 1.0f );
			ClearBounds( s->mins, s->maxs );
			for( k = 0; k < 8; k++ )
			{
				const vec3_t	corner = { k & 1 ? mod->maxs[0] : mod->mins[0], k & 2 ? mod->maxs[1] : mod->mins[1], k & 4 ? mod->maxs[2] : mod->mins[2] };
				vec3_t	at;

				Matrix4x4_VectorTransform( s->matrix, corner, at );
				AddPointToBounds( at, s->mins, s->maxs );
			}
		}
		if( mod )
		{
			s->hull = mod->hulls[0];
			s->model = Q_atoi( mod->name + 1 );
		}
		s->moves = -1;
		if( mod && Nav_Moves( ent ) && nav.head.numobjects < 32000 )
		{
			nav_object_t	*o = &nav.objects[nav.head.numobjects];

			s->moves = nav.head.numobjects++;
			o->model = s->model;
			VectorCopy( s->origin, o->origin );
			VectorCopy( ent->v.angles, o->angles );
			VectorCopy( s->mins, o->mins );
			VectorCopy( s->maxs, o->maxs );
		}
		nav.numsolids++;
	}
	for( i = 0; i < nav.numtrunks; i++ )
	{
		const float	*t = nav.trunks[i];
		nav_solid_t	*s = &nav.solids[nav.numsolids++];

		VectorCopy( t, s->origin );
		VectorSet( s->mins, t[0] - t[3], t[1] - t[3], t[2] );
		VectorSet( s->maxs, t[0] + t[3], t[1] + t[3], t[2] + t[4] );
		s->box = true;
		s->moves = -1;
	}

	Mesh_Bounds( nav.mesh, mins, maxs );
	for( i = 0; i < 2; i++ )
	{
		nav.low[i] = (int)floorf( mins[i] / NAV_BUCKET ) - 1;
		nav.count[i] = (int)floorf( maxs[i] / NAV_BUCKET ) + 2 - nav.low[i];
	}
	nav.bucketfirst = calloc( nav.count[0] * nav.count[1] + 1, sizeof( int ));
	for( pass = 0; pass < 2; pass++ )
	{
		for( i = 0; i < nav.numsolids; i++ )
		{
			const nav_solid_t	*s = &nav.solids[i];
			const int		x0 = Q_max( (int)floorf(( s->mins[0] - 128.0f ) / NAV_BUCKET ) - nav.low[0], 0 );
			const int		x1 = Q_min( (int)floorf(( s->maxs[0] + 128.0f ) / NAV_BUCKET ) - nav.low[0], nav.count[0] - 1 );
			const int		y0 = Q_max( (int)floorf(( s->mins[1] - 128.0f ) / NAV_BUCKET ) - nav.low[1], 0 );
			const int		y1 = Q_min( (int)floorf(( s->maxs[1] + 128.0f ) / NAV_BUCKET ) - nav.low[1], nav.count[1] - 1 );

			for( y = y0; y <= y1; y++ )
			{
				for( x = x0; x <= x1; x++ )
				{
					if( pass ) nav.bucketlist[fill[y * nav.count[0] + x]++] = i;
					else nav.bucketfirst[y * nav.count[0] + x + 1]++;
				}
			}
		}
		if( pass ) break;
		for( i = 0; i < nav.count[0] * nav.count[1]; i++ ) nav.bucketfirst[i + 1] += nav.bucketfirst[i];
		nav.bucketlist = malloc( Q_max( nav.bucketfirst[nav.count[0] * nav.count[1]], 1 ) * sizeof( int ));
		fill = malloc(( nav.count[0] * nav.count[1] + 1 ) * sizeof( int ));
		memcpy( fill, nav.bucketfirst, ( nav.count[0] * nav.count[1] + 1 ) * sizeof( int ));
	}
	free( fill );
}

static void Nav_Free( void )
{
	int	i;

	for( i = 0; i < NAV_SIZES; i++ )
	{
		free( nav.work[i].places );
		free( nav.work[i].hash );
		free( nav.work[i].areas );
		free( nav.work[i].links );
	}
	free( nav.solids );
	free( nav.objects );
	free( nav.bucketfirst );
	free( nav.bucketlist );
	free( nav.seeds );
	free( nav.trunks );
	memset( &nav, 0, sizeof( nav ));
}

void Nav_Stop( void )
{
	int	i;

	InterlockedExchange( &nav.cancel, 1 );
	for( i = 0; i < NAV_SIZES; i++ )
	{
		if( !nav.threads[i] ) continue;
		WaitForSingleObject( nav.threads[i], INFINITE );
		CloseHandle( nav.threads[i] );
	}
	Nav_Free();
	nav.tried = true;		// what is there now is not final, or is about to go
}

void Nav_Again( void )
{
	nav.tried = false;
}

static void Nav_Save( void )
{
	size_t	size = sizeof( nav.head ) + nav.head.numobjects * sizeof( nav_object_t );
	byte	*data, *o;
	int	i;

	for( i = 0; i < NAV_SIZES; i++ )
	{
		nav.head.numareas[i] = nav.work[i].numareas;
		nav.head.numlinks[i] = nav.work[i].numlinks;
		size += nav.work[i].numareas * sizeof( nav_area_t ) + nav.work[i].numlinks * sizeof( nav_link_t );
	}
	data = o = malloc( size );
	if( !data ) return;
	memcpy( o, &nav.head, sizeof( nav.head ));
	o += sizeof( nav.head );
	memcpy( o, nav.objects, nav.head.numobjects * sizeof( nav_object_t ));
	o += nav.head.numobjects * sizeof( nav_object_t );
	for( i = 0; i < NAV_SIZES; i++ )
	{
		memcpy( o, nav.work[i].areas, nav.work[i].numareas * sizeof( nav_area_t ));
		o += nav.work[i].numareas * sizeof( nav_area_t );
		memcpy( o, nav.work[i].links, nav.work[i].numlinks * sizeof( nav_link_t ));
		o += nav.work[i].numlinks * sizeof( nav_link_t );
	}
	FS_WriteFile( nav.path, data, (fs_offset_t)size );
	free( data );
}

// look: is there a file? Otherwise make one
static void Nav_Begin( qboolean look, qboolean loaded )
{
	static const vec3_t	mins[NAV_SIZES] = {{ -12, -12, 0 }, { -16, -16, 0 }, { -32, -32, 0 }}, maxs[NAV_SIZES] = {{ 12, 12, 24 }, { 16, 16, 72 }, { 32, 32, 64 }};
	static const float	drops[NAV_SIZES] = { 200, 160, 100 };
	const model_t	*world = sv.worldmodel;
	fs_offset_t	length;
	byte		*file;
	int		i;

	Nav_Stop();
	nav.mesh = Mesh_ForHull( &world->hulls[0] );
	if( !nav.mesh || !FBitSet( world->flags, MODEL_MESH ) || !Mesh_NumTriangles( nav.mesh )) return;
	nav.started = Sys_DoubleTime();
	nav.hull = world->hulls[0];
	Q_strncpy( nav.path, world->name, sizeof( nav.path ));
	COM_StripExtension( nav.path );
	Q_strncat( nav.path, "/world.nav", sizeof( nav.path ));
	nav.head.magic = NAV_MAGIC;
	nav.head.version = NAV_VERSION;
	nav.head.hash = Nav_ReadEntities( world ) ^ Mesh_Hash( nav.mesh );

	file = look ? FS_LoadFile( nav.path, &length, true ) : NULL;
	if( file )
	{
		const nav_header_t	*head = (const nav_header_t *)file;
		const qboolean	good = length > sizeof( *head ) && head->magic == NAV_MAGIC && head->version == NAV_VERSION
			&& ( head->hash == nav.head.hash || ( loaded && head->hash == ( nav.head.hash ^ NAV_FROM_SAVE )));

		Mem_Free( file );
		if( good )
		{
			Con_Reportf( "%s: there after %.1f ms\n", nav.path, ( Sys_DoubleTime() - nav.started ) * 1000.0 );
			Nav_Free();
			nav.tried = true;
			Cvar_SetValue( "nav_ready", nav_ready.value + 1 );
			return;
		}
	}
	if( look )
	{
		Con_Reportf( "%s: none for this version of the map, looked for %.1f ms\n", nav.path, ( Sys_DoubleTime() - nav.started ) * 1000.0 );
		Nav_Free();
		nav.missing = true;
		return;
	}
	if( loaded ) nav.head.hash ^= NAV_FROM_SAVE;
	Con_Printf( "%s: finding out where monsters can walk\n", nav.path );
	Nav_TakeSolids();
	for( i = 0; i < NAV_SIZES; i++ )
	{
		nav.work[i].size = i;
		VectorCopy( mins[i], nav.work[i].mins );
		VectorCopy( maxs[i], nav.work[i].maxs );
		nav.work[i].dropmost = drops[i];
		nav.threads[i] = CreateThread( NULL, 0, Nav_Work, &nav.work[i], 0, NULL );
		if( nav.threads[i] ) SetThreadPriority( nav.threads[i], THREAD_PRIORITY_LOWEST );	// the game goes first
	}
}

void Nav_Frame( void )
{
	static int	spawncount;
	static qboolean	loaded;
	int		i;

	if( sv.state != ss_active || !sv.worldmodel ) return;
	if( spawncount != svs.spawncount )
	{
		// another map, or the same one again
		spawncount = svs.spawncount;
		Nav_Again();
		loaded = sv.loadgame;
	}
	if( nav.finished < NAV_SIZES )
	{
		// things have fallen to the ground and trains are at their first place after a moment
		if( !nav.tried && !nav.missing ) Nav_Begin( true, loaded );
		else if( !nav.tried && sv.time > 1.5 ) Nav_Begin( false, loaded );
		return;
	}
	for( i = 0; i < NAV_SIZES; i++ )
	{
		WaitForSingleObject( nav.threads[i], INFINITE );
		CloseHandle( nav.threads[i] );
		nav.threads[i] = NULL;
	}
	Nav_Save();
	Con_Printf( "%s: %i, %i and %i places in %i, %i and %i areas, %i objects, %i trunks, %.1f sec\n", nav.path, nav.work[0].numplaces, nav.work[1].numplaces, nav.work[2].numplaces,
		nav.work[0].numareas, nav.work[1].numareas, nav.work[2].numareas, nav.head.numobjects, nav.numtrunks, Sys_DoubleTime() - nav.started );
	Nav_Free();
	nav.tried = true;
	Cvar_SetValue( "nav_ready", nav_ready.value + 1 );
}

static void Nav_Build_f( void )
{
	if( SV_Active( )) Nav_Begin( false, false );
}

// nav_try <size> <x> <y> <z>: what this file thinks of one place, to compare with the game (test_steps)
static void Nav_Try_f( void )
{
	nav_work_t	w = { 0 };
	nav_stand_t	s;
	nav_trace_t	tr;
	vec3_t	p, a, b;
	int	i, k, on = -1;

	if( Cmd_Argc() < 5 || !SV_Active() ) return;
	Nav_Begin( false, false );
	for( i = 0; i < NAV_SIZES; i++ ) if( nav.threads[i] ) WaitForSingleObject( nav.threads[i], INFINITE );
	w = nav.work[Q_atoi( Cmd_Argv( 1 )) % NAV_SIZES];
	for( i = 0; i < 3; i++ ) p[i] = Q_atof( Cmd_Argv( 2 + i ));
	i = Nav_Stand( &w, p[0], p[1], p[2], NAV_STEP, NAV_STEP, &s );
	Con_Printf( "nav_try: %s at %.2f, on %i in %i %i\n", i == STAND_YES ? "stands" : i == STAND_NOT ? "blocked" : "edge", s.at[2], s.on, s.in[0], s.in[1] );
	Con_Printf( "nav_try: bottom fixed %i all %i\n", Nav_CheckBottom( &w, s.at, NAV_FIXED, &on ), Nav_CheckBottom( &w, s.at, NAV_FIXED|NAV_MOVES, &on ));
	for( k = 0; k < 4; k++ )
	{
		VectorSet( a, s.at[0] + ( k & 1 ? w.maxs[0] : w.mins[0] ), s.at[1] + ( k & 2 ? w.maxs[1] : w.mins[1] ), s.at[2] + 40.0f );
		VectorCopy( a, b );
		b[2] -= 81.0f;
		Nav_Trace( vec3_origin, vec3_origin, a, b, NAV_FIXED|NAV_MOVES, &tr );
		Con_Printf( "nav_try: corner %.0f %.0f: solid %i fraction %.3f z %.2f by %s*%i", a[0], a[1], tr.startsolid, tr.fraction, 40.0f - 81.0f * tr.fraction,
			tr.solid < 0 ? "map " : nav.solids[tr.solid].moves >= 0 ? "moving " : "fixed ", tr.solid < 0 ? 0 : nav.solids[tr.solid].model );
		VectorSet( b, s.at[0], s.at[1], a[2] );
		Nav_Trace( vec3_origin, vec3_origin, b, a, NAV_FIXED|NAV_MOVES, &tr );
		Con_Printf( "; to the side %.3f by *%i\n", tr.fraction, tr.solid < 0 ? 0 : nav.solids[tr.solid].model );
	}
}

void Nav_Init( void )
{
	Cmd_AddCommand( "nav_try", Nav_Try_f, "for tests: can a monster stand there? <size 0-2> <x> <y> <z>" );
	Cvar_RegisterVariable( &nav_ready );
	Cmd_AddCommand( "nav_build", Nav_Build_f, "find out again where monsters can walk in this map" );
}
