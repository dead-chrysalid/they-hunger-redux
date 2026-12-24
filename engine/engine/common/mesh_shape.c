/*
mesh_shape.c - outlines, tunnels and patches for the map editor. See mesh_edit.c
*/
#include "common.h"
#include "mesh_shape.h"

#define WELD		0.15f	// points this close are one
#define WELD_CELL		1.0f
#define LINE_CELL		64.0f

/*
------------------------------------------------------------------------------
	where surfaces end

	In a closed surface every edge has a second triangle on its other side, that goes along it the other way. The maps
	have corners in the middle of edges of other triangles, so all edges are cut there first.
------------------------------------------------------------------------------
*/
typedef struct
{
	int	*heads, *next;
	uint	mask;
	float	cell;
} shape_grid_t;

typedef struct
{
	int	from, to;
	int	count;		// triangles along this direction, without the sky
	int	id;
	qboolean	sky;		// in one of both directions
} shape_edge_t;

typedef struct
{
	vec3_t		*points;
	int		numpoints;
	shape_grid_t	near_, lines;
	shape_edge_t	*edges;
	uint		edgemask;
	int		numedges;
	int		*stamps;
	int		stamp;
} shape_weld_t;

static uint Shape_Hash( int a, int b, int c )
{
	uint	h = (uint)a * 73856093u ^ (uint)b * 19349663u ^ (uint)c * 83492791u;

	h ^= h >> 15;
	h *= 2246822519u;
	return h ^ ( h >> 13 );
}

static uint Shape_Power( int count )
{
	uint	size = 256;

	while( size < (uint)count ) size *= 2;
	return size;
}

static void Shape_NewGrid( shape_grid_t *g, int count, float cell )
{
	const uint	size = Shape_Power( count * 2 );

	g->heads = Z_Malloc( size * sizeof( int ));
	memset( g->heads, 0xff, size * sizeof( int ));
	g->next = Z_Malloc( Q_max( count, 1 ) * sizeof( int ));
	g->mask = size - 1;
	g->cell = cell;
}

static int *Shape_Cell( const shape_grid_t *g, const vec3_t p, int x, int y, int z )
{
	return &g->heads[Shape_Hash((int)floorf( p[0] / g->cell ) + x, (int)floorf( p[1] / g->cell ) + y, (int)floorf( p[2] / g->cell ) + z ) & g->mask];
}

static void Shape_Put( shape_grid_t *g, const vec3_t p, int number )
{
	int	*head = Shape_Cell( g, p, 0, 0, 0 );

	g->next[number] = *head;
	*head = number;
}

static int Shape_WeldPoint( shape_weld_t *w, const vec3_t p )
{
	int	x, y, z, i;

	for( x = -1; x <= 1; x++ )
	for( y = -1; y <= 1; y++ )
	for( z = -1; z <= 1; z++ )
	{
		// a cell is much larger than the distance, so most neighbours can't have it
		const float	at[3] = { p[0] + x * WELD, p[1] + y * WELD, p[2] + z * WELD };

		if(( x || y || z ) && floorf( at[0] / WELD_CELL ) == floorf( p[0] / WELD_CELL ) + 0 && floorf( at[1] / WELD_CELL ) == floorf( p[1] / WELD_CELL )
			&& floorf( at[2] / WELD_CELL ) == floorf( p[2] / WELD_CELL )) continue;
		for( i = *Shape_Cell( &w->near_, at, 0, 0, 0 ); i >= 0; i = w->near_.next[i] )
			if( fabsf( w->points[i][0] - p[0] ) < WELD && fabsf( w->points[i][1] - p[1] ) < WELD && fabsf( w->points[i][2] - p[2] ) < WELD )
				return i;
	}
	VectorCopy( p, w->points[w->numpoints] );
	Shape_Put( &w->near_, p, w->numpoints );
	return w->numpoints++;
}

static shape_edge_t *Shape_Edge( shape_weld_t *w, int from, int to, qboolean add )
{
	uint	h = Shape_Hash( from, to, 7 ) & w->edgemask;

	for( ; w->edges[h].count >= 0; h = ( h + 1 ) & w->edgemask )
		if( w->edges[h].from == from && w->edges[h].to == to ) return &w->edges[h];
	if( !add ) return NULL;
	if( (uint)( w->numedges + 1 ) * 2 > w->edgemask )
	{
		shape_edge_t	*old = w->edges;
		const uint	oldsize = w->edgemask + 1;
		uint		i;

		w->edgemask = oldsize * 2 - 1;
		w->edges = Z_Malloc( oldsize * 2 * sizeof( shape_edge_t ));
		for( i = 0; i < oldsize * 2; i++ ) w->edges[i].count = -1;
		for( i = 0; i < oldsize; i++ )
		{
			if( old[i].count < 0 ) continue;
			for( h = Shape_Hash( old[i].from, old[i].to, 7 ) & w->edgemask; w->edges[h].count >= 0; h = ( h + 1 ) & w->edgemask );
			w->edges[h] = old[i];
		}
		Z_Free( old );
		return Shape_Edge( w, from, to, true );
	}
	w->numedges++;
	w->edges[h].from = from;
	w->edges[h].to = to;
	w->edges[h].count = 0;
	w->edges[h].id = -1;
	w->edges[h].sky = false;
	return &w->edges[h];
}

static void Shape_AddEdge( shape_weld_t *w, int from, int to, const shape_tri_t *tri )
{
	shape_edge_t	*e = Shape_Edge( w, from, to, true );

	if( tri->sky )
	{
		e->sky = true;
		Shape_Edge( w, to, from, true )->sky = true;
		return;
	}
	e->count++;
	e->id = tri->id;
}

// adds the parts of an edge between the points that lie on it
static void Shape_CutEdge( shape_weld_t *w, int from, int to, const shape_tri_t *tri )
{
	const float	*a = w->points[from], *b = w->points[to];
	struct { float t; int point; } on[256];
	int		count = 0, i, j, k, steps;
	float		length, t;
	vec3_t		dir;

	VectorSubtract( b, a, dir );
	length = VectorNormalizeLength( dir );
	steps = (int)( length / 8.0f ) + 1;
	w->stamp++;

	for( i = 0; i <= steps; i++ )
	{
		vec3_t	p;

		VectorMA( a, length * i / steps, dir, p );
		for( j = 0; j < 8; j++ )
		{
			const float	at[3] = { p[0] + ( j & 1 ? 4.0f : -4.0f ), p[1] + ( j & 2 ? 4.0f : -4.0f ), p[2] + ( j & 4 ? 4.0f : -4.0f ) };
			const int		*head = Shape_Cell( &w->lines, at, 0, 0, 0 );

			if( w->stamps[head - w->lines.heads] == w->stamp ) continue;
			w->stamps[head - w->lines.heads] = w->stamp;
			for( k = *head; k >= 0; k = w->lines.next[k] )
			{
				vec3_t	to_, away;

				if( k == from || k == to ) continue;
				VectorSubtract( w->points[k], a, to_ );
				t = DotProduct( to_, dir );
				if( t <= WELD || t >= length - WELD ) continue;
				VectorMA( to_, -t, dir, away );
				if( DotProduct( away, away ) >= WELD * WELD || count == ARRAYSIZE( on )) continue;
				on[count].t = t;
				on[count++].point = k;
			}
		}
	}
	for( i = 1; i < count; i++ )
	{
		const float	key = on[i].t;
		const int		point = on[i].point;

		for( j = i; j > 0 && on[j - 1].t > key; j-- ) on[j] = on[j - 1];
		on[j].t = key;
		on[j].point = point;
	}
	for( i = 0; i <= count; i++ )
	{
		const int	u = i ? on[i - 1].point : from, v = i < count ? on[i].point : to;

		if( u != v ) Shape_AddEdge( w, u, v, tri );
	}
}

static int Shape_LargerLoop( const void *a, const void *b )
{
	const float	d = ((const shape_loop_t *)b )->size - ((const shape_loop_t *)a )->size;

	return d > 0.0f ? 1 : d < 0.0f ? -1 : 0;
}

static void Shape_AddLoop( shape_loops_t *out, const shape_weld_t *w, const int *path, const int *ids, int count, qboolean closed )
{
	shape_loop_t	*loop;
	vec3_t		mins, maxs, size;
	int		i;

	if( count < ( closed ? 3 : 2 )) return;
	out->loops = Z_Realloc( out->loops, ( out->numloops + 1 ) * sizeof( shape_loop_t ));
	loop = &out->loops[out->numloops++];
	loop->first = out->numpoints;
	loop->count = count;
	loop->closed = closed;
	ClearBounds( mins, maxs );
	for( i = 0; i < count; i++ )
	{
		VectorCopy( w->points[path[i]], out->points[out->numpoints] );
		out->ids[out->numpoints++] = ids[i];
		AddPointToBounds( w->points[path[i]], mins, maxs );
	}
	VectorSubtract( maxs, mins, size );
	VectorAverage( mins, maxs, loop->center );
	loop->size = VectorLength( size );
}

// A hole that touches the sky has no edge there. Goes on from the last point of a way to its first, straight along the sky.
// Returns the new length, or 0
static int Shape_AlongSky( const shape_weld_t *w, const int *first, const int *next, const int *to, int *path, int *ids, int length )
{
	const float	*end = w->points[path[0]];
	const float	direct = VectorDistance( w->points[path[length - 1]], end );
	float		way = 0.0f;
	int		steps, e;

	for( steps = 0; steps < 16; steps++ )
	{
		const int	at = path[length - 1];
		float	best = VectorDistance( w->points[at], end );
		int	nearest = -1;

		for( e = first[at]; e >= 0; e = next[e] )
		{
			const float	left = VectorDistance( w->points[to[e]], end );

			if( left >= best ) continue;
			best = left;
			nearest = to[e];
		}
		if( nearest < 0 ) return 0;
		way += VectorDistance( w->points[at], w->points[nearest] );
		if( way + best > direct * 1.01f + WELD ) return 0;
		ids[length - 1] = -1;
		if( nearest == path[0] ) return length;
		path[length++] = nearest;
	}
	return 0;
}

void Shape_FindLoops( const shape_tri_t *tris, int count, shape_loops_t *out )
{
	shape_weld_t	w = { NULL };
	int		(*corners)[3] = Z_Malloc( Q_max( count, 1 ) * sizeof( *corners ));
	int		*first, *next, *to, *ids, *path, *pathids, *where;
	int		*skyfirst, *skynext, *skyto;
	int		*starts;
	int		i, j, n, numopen = 0, numsky = 0;
	uint		k;

	memset( out, 0, sizeof( *out ));
	w.points = Z_Malloc( Q_max( count * 3, 1 ) * sizeof( vec3_t ));
	Shape_NewGrid( &w.near_, count * 3, WELD_CELL );
	for( i = 0; i < count; i++ )
		for( j = 0; j < 3; j++ )
			corners[i][j] = Shape_WeldPoint( &w, tris[i].v[j] );

	Shape_NewGrid( &w.lines, w.numpoints, LINE_CELL );
	for( i = 0; i < w.numpoints; i++ )
		Shape_Put( &w.lines, w.points[i], i );
	w.stamps = Z_Calloc(( w.lines.mask + 1 ) * sizeof( int ));
	w.edgemask = Shape_Power( count * 8 ) - 1;
	w.edges = Z_Malloc(( w.edgemask + 1 ) * sizeof( shape_edge_t ));
	for( k = 0; k <= w.edgemask; k++ ) w.edges[k].count = -1;
	for( i = 0; i < count; i++ )
		for( j = 0; j < 3; j++ )
			if( corners[i][j] != corners[i][( j + 1 ) % 3] )
				Shape_CutEdge( &w, corners[i][j], corners[i][( j + 1 ) % 3], &tris[i] );

	// the open ones, turned around: from each point a list of where they go
	for( k = 0; k <= w.edgemask; k++ )
	{
		if( w.edges[k].count > 0 ) numopen++;
		if( w.edges[k].count >= 0 && w.edges[k].sky ) numsky++;
	}
	first = Z_Malloc( Q_max( w.numpoints, 1 ) * sizeof( int ));
	memset( first, 0xff, w.numpoints * sizeof( int ));
	where = Z_Malloc( Q_max( w.numpoints, 1 ) * sizeof( int ));
	memset( where, 0xff, w.numpoints * sizeof( int ));
	next = Z_Malloc(( numopen + 1 ) * sizeof( int ));
	to = Z_Malloc(( numopen + 1 ) * sizeof( int ));
	ids = Z_Malloc(( numopen + 1 ) * sizeof( int ));
	skyfirst = Z_Malloc( Q_max( w.numpoints, 1 ) * sizeof( int ));
	memset( skyfirst, 0xff, w.numpoints * sizeof( int ));
	skynext = Z_Malloc(( numsky + 1 ) * sizeof( int ));
	skyto = Z_Malloc(( numsky + 1 ) * sizeof( int ));
	numopen = numsky = 0;
	for( k = 0; k <= w.edgemask; k++ )
	{
		const shape_edge_t	*e = &w.edges[k], *other;

		if( e->count >= 0 && e->sky )
		{
			skyto[numsky] = e->to;
			skynext[numsky] = skyfirst[e->from];
			skyfirst[e->from] = numsky++;
		}
		if( e->count <= 0 || e->sky ) continue;
		other = Shape_Edge( &w, e->to, e->from, false );
		if( other && other->count >= e->count ) continue;
		to[numopen] = e->from;
		ids[numopen] = e->id;
		next[numopen] = first[e->to];
		first[e->to] = numopen++;
	}

	// a way along the sky can add 16 points, and there is at least one edge for each way
	out->points = Z_Malloc(( numopen * 18 + 1 ) * sizeof( vec3_t ));
	out->ids = Z_Malloc(( numopen * 18 + 1 ) * sizeof( int ));
	path = Z_Malloc(( numopen + 20 ) * sizeof( int ));
	pathids = Z_Malloc(( numopen + 20 ) * sizeof( int ));
	// ways with a start before those that go around
	starts = Z_Calloc( Q_max( w.numpoints, 1 ) * sizeof( int ));
	for( i = 0; i < w.numpoints; i++ )
	{
		for( j = first[i]; j >= 0; j = next[j] )
		{
			starts[i]++;
			starts[to[j]]--;
		}
	}
	for( n = 0; n < w.numpoints * 2; n++ )
	{
		i = n % w.numpoints;
		if( n < w.numpoints && starts[i] <= 0 ) continue;
		while( first[i] >= 0 )
		{
			int	length = 1, e;

			path[0] = i;
			where[i] = 0;
			while(( e = first[path[length - 1]] ) >= 0 )
			{
				const int	p = to[e];

				first[path[length - 1]] = next[e];
				pathids[length - 1] = ids[e];
				if( where[p] >= 0 )
				{
					// back at a point of the way: that part is a loop
					const int	start = where[p];

					Shape_AddLoop( out, &w, path + start, pathids + start, length - start, true );
					for( j = start + 1; j < length; j++ ) where[path[j]] = -1;
					length = start + 1;
					if( !start ) break;
					continue;
				}
				where[p] = length;
				path[length++] = p;
			}
			pathids[length - 1] = -1;
			for( j = 0; j < length; j++ ) where[path[j]] = -1;
			for( j = length - 3; j >= 0; j-- )
			{
				const int	closed = Shape_AlongSky( &w, skyfirst, skynext, skyto, path + j, pathids + j, length - j );

				if( !closed ) continue;
				Shape_AddLoop( out, &w, path + j, pathids + j, closed, true );
				length = j + 1;
				pathids[j] = -1;
				j = length - 2;
			}
			if( length > 1 ) Shape_AddLoop( out, &w, path, pathids, length, false );
		}
	}
	if( out->numloops ) qsort( out->loops, out->numloops, sizeof( shape_loop_t ), Shape_LargerLoop );

	Z_Free( corners );
	Z_Free( w.points );
	Z_Free( w.near_.heads );
	Z_Free( w.near_.next );
	Z_Free( w.lines.heads );
	Z_Free( w.lines.next );
	Z_Free( w.stamps );
	Z_Free( w.edges );
	Z_Free( first );
	Z_Free( where );
	Z_Free( starts );
	Z_Free( skyfirst );
	Z_Free( skynext );
	Z_Free( skyto );
	Z_Free( next );
	Z_Free( to );
	Z_Free( ids );
	Z_Free( path );
	Z_Free( pathids );
}

void Shape_FreeLoops( shape_loops_t *loops )
{
	if( loops->points ) Z_Free( loops->points );
	if( loops->ids ) Z_Free( loops->ids );
	if( loops->loops ) Z_Free( loops->loops );
	memset( loops, 0, sizeof( *loops ));
}

/*
------------------------------------------------------------------------------
	outlines
------------------------------------------------------------------------------
*/
int Shape_Corners( const vec3_t *points, int count, int *keep )
{
	int	i, n = 0;

	for( i = 0; i < count; i++ )
	{
		const float	*before = points[n ? keep[n - 1] : count - 1], *here = points[i], *after = points[( i + 1 ) % count];
		vec3_t		a, b, away;

		VectorSubtract( here, before, a );
		VectorSubtract( after, before, b );
		if( DotProduct( a, a ) < WELD * WELD ) continue;
		VectorNormalize( b );
		VectorMA( a, -DotProduct( a, b ), b, away );
		if( DotProduct( away, away ) < WELD * WELD ) continue;
		keep[n++] = i;
	}
	return n;
}

void Shape_Normal( const vec3_t *points, int count, vec3_t normal )
{
	int	i;

	VectorClear( normal );
	for( i = 0; i < count; i++ )
	{
		vec3_t	a, b, cross;

		VectorSubtract( points[i], points[0], a );
		VectorSubtract( points[( i + 1 ) % count], points[0], b );
		CrossProduct( a, b, cross );
		VectorAdd( normal, cross, normal );
	}
	VectorNormalize( normal );
}

// two directions across: the second one is as far up as possible
static void Shape_Axes( const vec3_t forward, vec3_t right, vec3_t up )
{
	const vec3_t	reference = { 0.0f, 0.0f, 1.0f }, other = { 1.0f, 0.0f, 0.0f };

	CrossProduct( forward, fabsf( forward[2] ) > 0.9f ? other : reference, right );
	VectorNormalize( right );
	CrossProduct( right, forward, up );
}

void Shape_Center( const vec3_t *points, int count, vec3_t center )
{
	vec3_t	normal, axes[2];
	int	i, a;

	Shape_Normal( points, count, normal );
	if( VectorIsNull( normal )) normal[2] = 1.0f;
	Shape_Axes( normal, axes[0], axes[1] );
	VectorClear( center );
	for( i = 0; i < count; i++ )
		VectorMA( center, DotProduct( points[i], normal ) / count, normal, center );
	for( a = 0; a < 2; a++ )
	{
		float	low = 1e30f, high = -1e30f;

		for( i = 0; i < count; i++ )
		{
			const float	d = DotProduct( points[i], axes[a] );

			low = Q_min( low, d );
			high = Q_max( high, d );
		}
		VectorMA( center, ( low + high ) * 0.5f, axes[a], center );
	}
}

static float Shape_Area( const float *a, const float *b, const float *c )
{
	return ( b[0] - a[0] ) * ( c[1] - a[1] ) - ( b[1] - a[1] ) * ( c[0] - a[0] );
}

int Shape_Fill( const vec3_t *points, int count, int *out )
{
	float	flat[SHAPE_MAX_LOOP][2];
	int	left[SHAPE_MAX_LOOP], i, j, n = 0, triangles = 0;
	vec3_t	normal, right, up;

	if( count < 3 || count > SHAPE_MAX_LOOP ) return 0;
	Shape_Normal( points, count, normal );
	if( VectorIsNull( normal )) return 0;
	Shape_Axes( normal, right, up );
	for( i = 0; i < count; i++ )
	{
		vec3_t	p;

		VectorSubtract( points[i], points[0], p );
		// seen from the front: counterclockwise
		flat[i][0] = -DotProduct( p, right );
		flat[i][1] = DotProduct( p, up );
		left[n++] = i;
	}

	while( n > 2 )
	{
		int	best = -1;
		float	bestshape = -1.0f;

		for( i = 0; i < n; i++ )
		{
			const float	*a = flat[left[( i + n - 1 ) % n]], *b = flat[left[i]], *c = flat[left[( i + 1 ) % n]];
			const float	area = Shape_Area( a, b, c );
			const float	ab = ( b[0] - a[0] ) * ( b[0] - a[0] ) + ( b[1] - a[1] ) * ( b[1] - a[1] ), bc = ( c[0] - b[0] ) * ( c[0] - b[0] ) + ( c[1] - b[1] ) * ( c[1] - b[1] );
			const float	ca = ( c[0] - a[0] ) * ( c[0] - a[0] ) + ( c[1] - a[1] ) * ( c[1] - a[1] ), longest = Q_max( ab, Q_max( bc, ca ));
			float		shape;

			if( fabsf( area ) <= 0.0001f * longest || longest < 0.0001f )
			{
				best = i;	// on a straight line: nothing to fill
				bestshape = 1e30f;
				break;
			}
			if( area < 0.0f ) continue;
			for( j = 0; j < n; j++ )
			{
				const float	*p = flat[left[j]];

				if( j == i || j == ( i + 1 ) % n || j == ( i + n - 1 ) % n ) continue;
				if( Shape_Area( a, b, p ) >= 0.0f && Shape_Area( b, c, p ) >= 0.0f && Shape_Area( c, a, p ) >= 0.0f ) break;
			}
			if( j < n ) continue;
			shape = area / longest;
			if( shape > bestshape )
			{
				bestshape = shape;
				best = i;
			}
		}
		if( best < 0 ) break;	// it crosses itself
		if( bestshape < 1e29f )
		{
			out[triangles * 3] = left[( best + n - 1 ) % n];
			out[triangles * 3 + 1] = left[best];
			out[triangles * 3 + 2] = left[( best + 1 ) % n];
			triangles++;
		}
		for( j = best; j < n - 1; j++ ) left[j] = left[j + 1];
		n--;
	}
	return triangles;
}

float Shape_LineHits( const vec3_t *points, int count, const vec3_t start, const vec3_t direction )
{
	int	fill[SHAPE_MAX_LOOP * 3], triangles = Shape_Fill( points, count, fill ), i, j;
	float	best = -1.0f;

	for( i = 0; i < triangles; i++ )
	{
		const float	*v[3] = { points[fill[i * 3]], points[fill[i * 3 + 1]], points[fill[i * 3 + 2]] };
		vec3_t		a, b, normal, hit;
		float		toward, t;

		VectorSubtract( v[1], v[0], a );
		VectorSubtract( v[2], v[0], b );
		CrossProduct( a, b, normal );
		toward = DotProduct( normal, direction );
		if( fabsf( toward ) < 0.00001f ) continue;
		t = ( DotProduct( normal, v[0] ) - DotProduct( normal, start )) / toward;
		if( t < 0.0f || ( best >= 0.0f && t >= best )) continue;
		VectorMA( start, t, direction, hit );
		for( j = 0; j < 3; j++ )
		{
			vec3_t	edge, to, cross;

			VectorSubtract( v[( j + 1 ) % 3], v[j], edge );
			VectorSubtract( hit, v[j], to );
			CrossProduct( edge, to, cross );
			if( DotProduct( cross, normal ) < 0.0f ) break;
		}
		if( j == 3 ) best = t;
	}
	return best;
}

/*
------------------------------------------------------------------------------
	tunnels
------------------------------------------------------------------------------
*/
typedef struct { float at[2]; } shape_flat_t;

static vec3_t	rings[SHAPE_MAX_PATH + 2][SHAPE_MAX_LOOP * 2];
static int	lastrings, lastpairs;

// Which corners of both ends belong together: goes around both at once, so that the lines between them are short
static int Shape_Match( const shape_flat_t *a, int n, const shape_flat_t *b, int m, int (*pairs)[2] )
{
	const int		width = m + 1;
	float		*cost = Z_Malloc(( n + 1 ) * width * sizeof( float )), best = 1e30f;
	byte		*step = Z_Malloc(( n + 1 ) * width ), *beststep = Z_Malloc(( n + 1 ) * width );
	int		shift, bestshift = 0, i, j, count = 0;

	#define APART( i, j ) ( hypotf( a[( i ) % n].at[0] - b[( j ) % m].at[0], a[( i ) % n].at[1] - b[( j ) % m].at[1] ))
	for( shift = 0; shift < m; shift++ )
	{
		for( i = 0; i <= n; i++ )
		{
			for( j = 0; j <= m; j++ )
			{
				float	c = i || j ? 1e30f : 0.0f;
				byte	s = 0;

				if( i && j && cost[( i - 1 ) * width + j - 1] < c ) c = cost[( i - 1 ) * width + j - 1], s = 1;
				if( i && cost[( i - 1 ) * width + j] + 0.05f < c ) c = cost[( i - 1 ) * width + j] + 0.05f, s = 2;
				if( j && cost[i * width + j - 1] + 0.05f < c ) c = cost[i * width + j - 1] + 0.05f, s = 3;
				cost[i * width + j] = c + APART( i, j + shift );
				step[i * width + j] = s;
			}
		}
		if( cost[n * width + m] < best )
		{
			best = cost[n * width + m];
			bestshift = shift;
			memcpy( beststep, step, ( n + 1 ) * width );
		}
	}
	#undef APART
	for( i = n, j = m; i > 0 || j > 0; )
	{
		const byte	s = beststep[i * width + j];

		// the last one is the first one again: it is not needed
		if( i != n || j != m )
		{
			pairs[count][0] = i % n;
			pairs[count++][1] = ( j + bestshift ) % m;
		}
		if( s != 3 ) i--;
		if( s != 2 ) j--;
	}
	pairs[count][0] = 0;
	pairs[count++][1] = bestshift % m;
	for( i = 0; i < count / 2; i++ )
	{
		const int	p0 = pairs[i][0], p1 = pairs[i][1];

		pairs[i][0] = pairs[count - 1 - i][0];
		pairs[i][1] = pairs[count - 1 - i][1];
		pairs[count - 1 - i][0] = p0;
		pairs[count - 1 - i][1] = p1;
	}
	Z_Free( cost );
	Z_Free( step );
	Z_Free( beststep );
	return count;
}

static void Shape_Flatten( const vec3_t p, const vec3_t center, const vec3_t right, const vec3_t up, shape_flat_t *out )
{
	vec3_t	d;

	VectorSubtract( p, center, d );
	out->at[0] = DotProduct( d, right );
	out->at[1] = DotProduct( d, up );
}

static float Shape_Reach( const shape_flat_t *f, int count )
{
	float	reach = 1.0f;
	int	i;

	for( i = 0; i < count; i++ )
		reach = Q_max( reach, Q_max( fabsf( f[i].at[0] ), fabsf( f[i].at[1] )));
	return reach;
}

static int Shape_AddFace( shape_face_t *out, int count, int maxfaces, const float *a, const float *b, const float *c,
	const float *ua, const float *ub, const float *uc, int texture )
{
	vec3_t	ab, ac, cross;
	float	longest;
	int	i;

	VectorSubtract( b, a, ab );
	VectorSubtract( c, a, ac );
	CrossProduct( ab, ac, cross );
	longest = Q_max( DotProduct( ab, ab ), DotProduct( ac, ac ));
	if( count >= maxfaces || VectorLength( cross ) < 0.0005f * longest || longest < 0.0001f ) return count;
	VectorCopy( a, out[count].v[0] );
	VectorCopy( b, out[count].v[1] );
	VectorCopy( c, out[count].v[2] );
	for( i = 0; i < 2; i++ )
	{
		out[count].uv[0][i] = ua ? ua[i] : 0.0f;
		out[count].uv[1][i] = ub ? ub[i] : 0.0f;
		out[count].uv[2][i] = uc ? uc[i] : 0.0f;
	}
	out[count].texture = texture;
	return count + 1;
}

int Shape_Tunnel( const shape_end_t *a, const shape_end_t *b, const vec3_t *path, int numpath, int rims, float overlap, qboolean closed,
	shape_face_t *out, int maxfaces )
{
	static float	walked[SHAPE_MAX_PATH + 2][SHAPE_MAX_LOOP * 2];
	vec3_t		centers[SHAPE_MAX_PATH + 2], forward[SHAPE_MAX_PATH + 2], second[SHAPE_MAX_LOOP];
	shape_flat_t	flata[SHAPE_MAX_LOOP], flatb[SHAPE_MAX_LOOP], scaled[2][SHAPE_MAX_LOOP];
	int		pairs[SHAPE_MAX_LOOP * 2][2], numpairs, numrings, i, j, k, count = 0;
	float		length[SHAPE_MAX_PATH + 2];
	vec3_t		right, up, end;

	lastrings = 0;
	if( a->count < 3 || b->count < 3 || a->count > SHAPE_MAX_LOOP || b->count > SHAPE_MAX_LOOP || numpath > SHAPE_MAX_PATH ) return 0;
	// seen on the way through the tunnel, the second end goes around the other way
	for( i = 0; i < b->count; i++ ) VectorCopy( b->points[b->count - 1 - i], second[i] );

	Shape_Center( a->points, a->count, centers[0] );
	for( i = 0; i < numpath; i++ ) VectorCopy( path[i], centers[i + 1] );
	numrings = numpath + 2;
	Shape_Center( b->points, b->count, centers[numrings - 1] );

	// the outline looks into the room, the tunnel leads out
	Shape_Normal( a->points, a->count, forward[0] );
	VectorNegate( forward[0], forward[0] );
	Shape_Normal( b->points, b->count, forward[numrings - 1] );
	for( i = 1; i < numrings - 1; i++ )
	{
		vec3_t	in, on;

		VectorSubtract( centers[i], centers[i - 1], in );
		VectorSubtract( centers[i + 1], centers[i], on );
		VectorNormalize( in );
		VectorNormalize( on );
		VectorAdd( in, on, forward[i] );
		if( VectorLength( forward[i] ) < 0.1f ) VectorCopy( in, forward[i] );	// it turns back
		VectorNormalize( forward[i] );
	}
	length[0] = 0.0f;
	for( i = 1; i < numrings; i++ )
		length[i] = length[i - 1] + VectorDistance( centers[i], centers[i - 1] );
	if( length[numrings - 1] < 0.01f ) return 0;

	// the directions across the way: carried along, and upright wherever that is possible
	Shape_Axes( forward[0], right, up );
	for( i = 0; i < a->count; i++ ) Shape_Flatten( a->points[i], centers[0], right, up, &flata[i] );
	{
		vec3_t	rights[SHAPE_MAX_PATH + 2], ups[SHAPE_MAX_PATH + 2];

		VectorCopy( right, rights[0] );
		VectorCopy( up, ups[0] );
		for( i = 1; i < numrings; i++ )
		{
			if( fabsf( forward[i][2] ) <= 0.9f ) Shape_Axes( forward[i], rights[i], ups[i] );
			else
			{
				VectorMA( rights[i - 1], -DotProduct( rights[i - 1], forward[i] ), forward[i], rights[i] );
				if( VectorNormalizeLength( rights[i] ) < 0.1f ) Shape_Axes( forward[i], rights[i], ups[i] );
				else CrossProduct( rights[i], forward[i], ups[i] );
			}
		}
		for( i = 0; i < b->count; i++ )
			Shape_Flatten( second[i], centers[numrings - 1], rights[numrings - 1], ups[numrings - 1], &flatb[i] );
		// compare the shapes, not the sizes
		for( k = 0; k < 2; k++ )
		{
			const shape_flat_t	*f = k ? flatb : flata;
			const int		n = k ? b->count : a->count;
			const float	reach = Shape_Reach( f, n );

			for( i = 0; i < n; i++ )
			{
				scaled[k][i].at[0] = f[i].at[0] / reach;
				scaled[k][i].at[1] = f[i].at[1] / reach;
			}
		}
		numpairs = Shape_Match( scaled[0], a->count, scaled[1], b->count, pairs );

		for( i = 0; i < numrings; i++ )
		{
			const float	part = length[i] / length[numrings - 1];

			for( j = 0; j < numpairs; j++ )
			{
				float	*p = rings[i][j];

				if( i == 0 ) VectorMA( a->points[pairs[j][0]], -overlap, forward[0], p );
				else if( i == numrings - 1 ) VectorMA( second[pairs[j][1]], overlap, forward[i], p );
				else
				{
					float	across = flata[pairs[j][0]].at[0] * ( 1.0f - part ) + flatb[pairs[j][1]].at[0] * part;
					float	high = flata[pairs[j][0]].at[1] * ( 1.0f - part ) + flatb[pairs[j][1]].at[1] * part;
					vec3_t	in, offset, bend;
					float	half;

					VectorScale( rights[i], across, offset );
					VectorMA( offset, high, ups[i], offset );
					// in a bend the cut is slanted, and as much longer
					VectorSubtract( centers[i], centers[i - 1], in );
					VectorNormalize( in );
					half = DotProduct( in, forward[i] );
					VectorMA( in, -half, forward[i], bend );
					if( VectorNormalizeLength( bend ) > 0.001f )
					{
						const float	more = DotProduct( offset, bend ) * ( 1.0f / Q_max( half, 0.35f ) - 1.0f );

						VectorMA( offset, more, bend, offset );
					}
					VectorAdd( centers[i], offset, p );
				}
				walked[i][j] = i ? walked[i - 1][j] + VectorDistance( rings[i][j], rings[i - 1][j] ) : 0.0f;
			}
		}
	}

	lastrings = numrings;
	lastpairs = numpairs;
	for( j = 0; j < numpairs; j++ )
	{
		const int		n = ( j + 1 ) % numpairs;
		const int		edgea = pairs[j][0], edgeb = pairs[j][1];
		const shape_rim_t	*rim[2] = { NULL, NULL };
		float		edge[2] = { 1.0f, 1.0f };

		if( closed || !a->rims || !b->rims )
		{
			for( i = 0; i < numrings - 1; i++ )
			{
				count = Shape_AddFace( out, count, maxfaces, rings[i][j], rings[i][n], rings[i + 1][n], NULL, NULL, NULL, -1 );
				count = Shape_AddFace( out, count, maxfaces, rings[i][j], rings[i + 1][n], rings[i + 1][j], NULL, NULL, NULL, -1 );
			}
			continue;
		}

		// the wall next to this strip at both ends. A corner that becomes an edge has none there: take the one before it
		for( k = 0; k < a->count && !rim[0]; k++ )
		{
			const shape_rim_t	*r = &a->rims[( edgea - ( pairs[n][0] == edgea ) - k + a->count * 2 ) % a->count];

			if( r->texture < 0 ) continue;
			rim[0] = r;
			edge[0] = VectorDistance( a->points[r - a->rims], a->points[( r - a->rims + 1 ) % a->count] );
		}
		// the second end was turned around: its edge from here to the next point is that of the next point
		for( k = 0; k < b->count && !rim[1]; k++ )
		{
			const int		at = b->count - 1 - ( edgeb + 1 ) % b->count;
			const shape_rim_t	*r = &b->rims[( at + ( pairs[n][1] == edgeb ) + k ) % b->count];

			if( r->texture < 0 ) continue;
			rim[1] = r;
			edge[1] = VectorDistance( b->points[r - b->rims], b->points[( r - b->rims + 1 ) % b->count] );
		}
		if( !rim[0] && !rim[1] ) continue;
		for( k = 0; k < 2; k++ )
		{
			if( rim[k] ) continue;
			rim[k] = rim[!k];
			edge[k] = edge[!k];
		}

		for( i = 0; i < numrings - 1; i++ )
		{
			const qboolean	fromb = rims == 1 || ( rims == 2 && ( length[i] + length[i + 1] ) > length[numrings - 1] );
			const shape_rim_t	*r = rim[fromb];
			const int		ring = fromb ? numrings - 1 : 0;
			float		uv[4][2];	// here, here next, on next, on
			int		c;

			// A strip keeps the scale of the texture whatever its width is, and goes on where the wall ends
			for( c = 0; c < 4; c++ )
			{
				const int		at = c < 2 ? i : i + 1, corner = c == 1 || c == 2 ? n : j;
				const float	wide = VectorDistance( rings[at][n], rings[at][j] );
				const float	middle = ( walked[at][j] + walked[at][n] ) * 0.5f, whole = ( walked[ring][j] + walked[ring][n] ) * 0.5f;
				const float	away = fabsf( whole - middle );
				// seen from the second end the points come in the other order
				const float	side = ( corner == n ) != fromb ? 0.5f : -0.5f;
				int		axis;

				for( axis = 0; axis < 2; axis++ )
				{
					const float	across = ( r->uv[1][axis] - r->uv[0][axis] ) / Q_max( edge[fromb], 0.01f );

					uv[c][axis] = ( r->uv[0][axis] + r->uv[1][axis] ) * 0.5f + side * wide * across + away * r->along[axis];
				}
			}
			count = Shape_AddFace( out, count, maxfaces, rings[i][j], rings[i][n], rings[i + 1][n], uv[0], uv[1], uv[2], r->texture );
			count = Shape_AddFace( out, count, maxfaces, rings[i][j], rings[i + 1][n], rings[i + 1][j], uv[0], uv[2], uv[3], r->texture );
		}
	}

	if( closed )
	{
		int	fill[SHAPE_MAX_LOOP * 3], triangles;

		// both ends of the volume. Its walls look inside, so these do, too
		for( k = 0; k < 2; k++ )
		{
			vec3_t	ends[SHAPE_MAX_LOOP];
			const int	n = k ? b->count : a->count;

			for( i = 0; i < n; i++ )
			{
				// against the direction of the walls at this end
				if( k ) VectorMA( second[i], overlap, forward[numrings - 1], ends[i] );
				else VectorMA( a->points[n - 1 - i], -overlap, forward[0], ends[i] );
			}
			triangles = Shape_Fill( ends, n, fill );
			for( i = 0; i < triangles; i++ )
				count = Shape_AddFace( out, count, maxfaces, ends[fill[i * 3]], ends[fill[i * 3 + 1]], ends[fill[i * 3 + 2]], NULL, NULL, NULL, -1 );
		}
		// water is seen from outside
		for( i = 0; i < count; i++ )
		{
			VectorCopy( out[i].v[1], end );
			VectorCopy( out[i].v[2], out[i].v[1] );
			VectorCopy( end, out[i].v[2] );
		}
	}
	return count;
}

/*
------------------------------------------------------------------------------
	cutting
------------------------------------------------------------------------------
*/
#define CUT_POINTS		16

qboolean Shape_TunnelBox( int part, shape_box_t *box )
{
	vec3_t	axes[3], from = { 0.0f }, to = { 0.0f };
	int	i, j, k;

	if( part < 0 || part + 1 >= lastrings ) return false;
	for( j = 0; j < lastpairs; j++ )
	{
		VectorAdd( from, rings[part][j], from );
		VectorAdd( to, rings[part + 1][j], to );
	}
	VectorSubtract( to, from, axes[0] );
	if( VectorNormalizeLength( axes[0] ) < 0.01f ) return false;
	Shape_Axes( axes[0], axes[1], axes[2] );
	for( i = 0; i < 3; i++ )
	{
		float	low = 1e30f, high = -1e30f;

		for( k = 0; k < 2; k++ )
		{
			for( j = 0; j < lastpairs; j++ )
			{
				const float	d = DotProduct( rings[part + k][j], axes[i] );

				low = Q_min( low, d );
				high = Q_max( high, d );
			}
		}
		VectorCopy( axes[i], box->normal[i * 2] );
		box->dist[i * 2] = high;
		VectorNegate( axes[i], box->normal[i * 2 + 1] );
		box->dist[i * 2 + 1] = -low;
	}
	return true;
}

// both sides of a plane. in, out: CUT_POINTS
static void Shape_CutPlane( const vec3_t *points, int count, const vec3_t normal, float dist, vec3_t *front, int *numfront, vec3_t *back, int *numback )
{
	int	i;

	*numfront = *numback = 0;
	for( i = 0; i < count; i++ )
	{
		const float	*a = points[i], *b = points[( i + 1 ) % count];
		const float	da = DotProduct( a, normal ) - dist, db = DotProduct( b, normal ) - dist;

		if( da >= 0.0f && *numfront < CUT_POINTS ) { VectorCopy( a, front[*numfront] ); ( *numfront )++; }
		if( da <= 0.0f && *numback < CUT_POINTS ) { VectorCopy( a, back[*numback] ); ( *numback )++; }
		if( da * db < 0.0f && *numfront < CUT_POINTS && *numback < CUT_POINTS )
		{
			vec3_t	middle;

			VectorLerp( a, da / ( da - db ), b, middle );
			VectorCopy( middle, front[*numfront] );
			VectorCopy( middle, back[*numback] );
			( *numfront )++;
			( *numback )++;
		}
	}
}

static float Shape_PolygonArea( const vec3_t *points, int count )
{
	vec3_t	sum = { 0.0f }, a, b, cross;
	int	i;

	for( i = 2; i < count; i++ )
	{
		VectorSubtract( points[i - 1], points[0], a );
		VectorSubtract( points[i], points[0], b );
		CrossProduct( a, b, cross );
		VectorAdd( sum, cross, sum );
	}
	return VectorLength( sum ) * 0.5f;
}

int Shape_CutBox( const vec3_t v[3], const shape_box_t *box, vec3_t (*out)[3], int maxfaces )
{
	vec3_t	rest[CUT_POINTS], outside[6][CUT_POINTS], next[CUT_POINTS];
	int	count = 3, numoutside[6], i, j, total = 0;

	memcpy( rest, v, sizeof( vec3_t ) * 3 );
	for( i = 0; i < 6; i++ )
	{
		int	n;

		Shape_CutPlane( rest, count, box->normal[i], box->dist[i], outside[i], &numoutside[i], next, &n );
		if( n < 3 || Shape_PolygonArea( next, n ) < 0.1f ) return -1;
		memcpy( rest, next, n * sizeof( vec3_t ));
		count = n;
	}
	for( i = 0; i < 6; i++ )
	{
		for( j = 2; j < numoutside[i] && total < maxfaces; j++ )
		{
			VectorCopy( outside[i][0], out[total][0] );
			VectorCopy( outside[i][j - 1], out[total][1] );
			VectorCopy( outside[i][j], out[total][2] );
			if( Shape_PolygonArea( out[total], 3 ) > 0.01f ) total++;
		}
	}
	return total;
}

int Shape_CutLevel( shape_face_t *faces, int count, int maxfaces, float level, int texture )
{
	static const vec3_t	up = { 0.0f, 0.0f, 1.0f };
	shape_face_t	*old = Z_Malloc( Q_max( count, 1 ) * sizeof( *old ));
	shape_tri_t	*tris;
	shape_loops_t	loops;
	int		i, j, n = 0, below;

	memcpy( old, faces, count * sizeof( *old ));
	for( i = 0; i < count; i++ )
	{
		vec3_t	above[CUT_POINTS], under[CUT_POINTS];
		int	numabove, numunder;

		if( old[i].v[0][2] <= level && old[i].v[1][2] <= level && old[i].v[2][2] <= level )
		{
			if( n < maxfaces ) faces[n++] = old[i];
			continue;
		}
		Shape_CutPlane( (const vec3_t *)old[i].v, 3, up, level, above, &numabove, under, &numunder );
		for( j = 2; j < numunder; j++ )
			n = Shape_AddFace( faces, n, maxfaces, under[0], under[j - 1], under[j], NULL, NULL, NULL, old[i].texture );
	}
	Z_Free( old );
	if( n == count || !n ) return n;	// nothing is above

	below = n;
	tris = Z_Calloc( n * sizeof( *tris ));
	for( i = 0; i < n; i++ ) memcpy( tris[i].v, faces[i].v, sizeof( tris[i].v ));
	Shape_FindLoops( tris, below, &loops );
	for( i = 0; i < loops.numloops; i++ )
	{
		const shape_loop_t	*l = &loops.loops[i];
		const vec3_t	*points = (const vec3_t *)loops.points + l->first;
		int		fill[SHAPE_MAX_LOOP * 3], triangles, c;

		if( !l->closed || l->count > SHAPE_MAX_LOOP ) continue;
		triangles = Shape_Fill( points, l->count, fill );
		for( j = 0; j < triangles; j++ )
		{
			const float	*p[3];
			float		uv[3][2];

			for( c = 0; c < 3; c++ )
			{
				p[c] = points[fill[j * 3 + c]];
				uv[c][0] = p[c][0];
				uv[c][1] = -p[c][1];
			}
			n = Shape_AddFace( faces, n, maxfaces, p[0], p[1], p[2], uv[0], uv[1], uv[2], texture );
		}
	}
	Shape_FreeLoops( &loops );
	Z_Free( tris );
	return n;
}
