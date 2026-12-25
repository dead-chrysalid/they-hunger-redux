/*
mesh_vis.c - what can be seen from where in a map from Blender

The compiler of the original maps worked that out for the engine: monsters and doors that nobody can see are not sent to
the client and not drawn, and monsters far away sleep. Here the map is divided into cubes, and each cube into the rooms that
have a part of it. Lines between them tell which ones see each other. Doors count as open. It takes some seconds in the background, a minute and more in a mega map; until then what is
near counts as seen.

Some lines between any two places find what is easy to see, not a narrow view past a corner or through a window. What is missing then
lies next to something that was found: around everything that a place sees there are many more lines, until nothing is found any more.
After that "vis_learn" looks from places where a player can stand at the objects of the map, and adds what was missing. And in the game one line
goes to each hidden object from time to time: if it arrives, the object is shown, and the two places see each other from then on.
"vis_check" compares the result with what a player sees (sv_vischeck.c, tools/vis_check.py).
The result is saved as world.vis next to world.glb, and made again when the triangles change.
*/

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#undef GetObject
#include "common.h"
#include "xash3d_mathlib.h"
#include "mod_local.h"
#include "mesh_trace.h"
#include "mesh_vis.h"
#include "frame_log.h"

#define VIS_MAGIC		(('S'<<24)+('I'<<16)+('V'<<8)+'M')
#define VIS_VERSION		6
#define VIS_CELL		192.0f	// at least
#define VIS_MAX_PLACES	7000	// larger maps get larger cubes
#define VIS_SAMPLES		8	// points in a place that are saved
#define VIS_POINTS		40	// while it is worked out
#define VIS_LINES		6	// between any two places
#define VIS_BORDER_LINES	64	// where a neighbour is seen
#define VIS_NEIGHBOURS	40
#define VIS_ROUNDS		8
#define VIS_ROOMS		8	// places in a cube
#define VIS_FRONTS		3	// fewer lines of 14 that end at the front of a surface: outside of the map
#define VIS_INSIDE		6	// at least so many: inside, for a point of a room
#define VIS_LATTICE		5
#define VIS_RINGS		3	// so many cubes around one without a room
#define VIS_LISTED		48
#define VIS_THREADS		4	// the game goes on meanwhile
#define VIS_MOST_THREADS	32	// without a game
#define VIS_MEANWHILE	3072.0f	// seen as long as nothing is known
#define VIS_ASK_FRAMES	12	// a hidden object is looked for again after so many frames
#define VIS_LEARN_LINES	24	// to an object
#define VIS_LEARN_PLACES	4000	// to others where somebody can stand
#define VIS_MOVED		8.0f	// less than that: where it is needs no new answer
#define VIS_LOST		4096.0f	// so far away from the map nothing is ever seen
#define VIS_NEAR		384.0f	// always seen: their shadows and reflections may come around the corner

typedef struct
{
	int	magic, version;
	uint	hash;
	float	size;
	int	low[3], count[3];
	int	numplaces;
	int	rounds;
} vis_header_t;

typedef struct
{
	float	at[3];
} vis_point_t;

typedef struct
{
	vis_point_t	points[VIS_ROOMS][VIS_SAMPLES];
	byte		numpoints[VIS_ROOMS];
	byte		rooms;
	byte		air;		// nothing in it
} vis_cell_t;

// where something is, until it moves
typedef struct
{
	vec3_t	mins, maxs;
	int	count;		// -1: in too many places
	int	places[VIS_LISTED];
} vis_thing_t;

static struct
{
	const mesh_t	*mesh;
	char		path[MAX_QPATH];
	vis_header_t	head;
	int		numcells;
	int		*first;		// of the places in a cell
	byte		*rooms;		// how many there are. Eight cells of empty air share one
	vis_point_t	*points;		// VIS_SAMPLES for each place
	byte		*numpoints;
	int		rowbytes;
	byte		*rows;
	HANDLE		thread;
	volatile LONG	next, cancel, finished;
	qboolean		ready;
	qboolean		known;		// the set is that of the eye
	double		started;
	// while the open cells are looked for
	vis_cell_t	*found;
	// while it is worked out what they see
	vis_point_t	*more;		// VIS_POINTS for each place
	byte		*nummore;
	int		*cellof;		// the first cell of a place
	int		*near_;		// VIS_NEIGHBOURS for each place, -1: no more
	byte		*rowsbefore;	// of the round before
	byte		*tested;		// pairs that had all their lines
	volatile LONG	added;
	vis_thing_t	*things;
	int		numthings;
} vis;

static byte	*vis_set;
static vec3_t	vis_eye;
static qboolean	vis_strict;	// only what the file says

// for the lamps: what the camera sees of places with walls or ground, light in empty air doesn't show
#define VIS_LAMPS		4096	// remembered
#define VIS_LAMP_WAYS	8	// places in the list that one can be in
static byte	*vis_view, *vis_solid;
static vec3_t	vis_camera;
static qboolean	vis_viewed;
static uint	vis_views;	// counts the changes of vis_view
static struct
{
	vec3_t	at;
	int	count;
	uint	answered;	// for this view
	qboolean	matters;
	int	rooms[VIS_ROOMS];
} vis_lamps[VIS_LAMPS];

static uint Vis_Random( uint *seed )
{
	*seed ^= *seed << 13;
	*seed ^= *seed >> 17;
	*seed ^= *seed << 5;
	return *seed;
}

static int Vis_CellAt( const float *p )
{
	int	i, c[3];

	for( i = 0; i < 3; i++ )
	{
		c[i] = (int)floorf( p[i] / vis.head.size ) - vis.head.low[i];
		if( c[i] < 0 || c[i] >= vis.head.count[i] ) return -1;
	}
	return ( c[2] * vis.head.count[1] + c[1] ) * vis.head.count[0] + c[0];
}

// The rooms that have a part of a cube, and points in them
static void Vis_FindRooms( int cell, vis_cell_t *out )
{
	enum { n = VIS_LATTICE, total = VIS_LATTICE * VIS_LATTICE * VIS_LATTICE };
	const int	c[3] = { cell % vis.head.count[0], cell / vis.head.count[0] % vis.head.count[1], cell / vis.head.count[0] / vis.head.count[1] };
	const int	step[3] = { 1, n, n * n };
	vec3_t		p[total];
	int		room[total], size[total], order[total];
	uint		seed = cell * 2654435761u + 1;
	int		i, j, k, any = 0;

	for( i = 0; i < total; i++ )
	{
		const int	at[3] = { i % n, i / n % n, i / n / n };

		for( j = 0; j < 3; j++ )
			p[i][j] = ( vis.head.low[j] + c[j] + ( at[j] + 0.2f + 0.6f * ( Vis_Random( &seed ) % 1000 ) * 0.001f ) / n ) * vis.head.size;
		// What is outside of the map sees half of the world. Nobody is there. Each point is asked: at the edge of the map
		// some of a cube are outside, and one can look out through the back of a wall
		room[i] = Mesh_IsOpen( vis.mesh, p[i] ) && Mesh_FrontsAround( vis.mesh, p[i] ) >= VIS_INSIDE ? i : -1;
		any += room[i] >= 0;
		size[i] = 0;
		order[i] = i;
	}
	if( !any ) return;

	// next to each other, or diagonally: around a pillar it is the same room
	for( k = 1; k < 27; k++ )
	{
		const int	d[3] = { k % 3 - 1, k / 3 % 3 - 1, k / 9 - 1 };

		if( d[0] + d[1] * 3 + d[2] * 9 <= 0 ) continue;
		for( i = 0; i < total; i++ )
		{
			const int	at[3] = { i % n + d[0], i / n % n + d[1], i / n / n + d[2] };
			int		from, to;

			if( room[i] < 0 || at[0] < 0 || at[0] >= n || at[1] < 0 || at[1] >= n || at[2] < 0 || at[2] >= n ) continue;
			j = i + d[0] * step[0] + d[1] * step[1] + d[2] * step[2];
			if( room[j] < 0 || room[i] == room[j] || Mesh_Line( vis.mesh, p[i], p[j] ) < 1.0f ) continue;
			from = room[j], to = room[i];
			for( j = 0; j < total; j++ )
				if( room[j] == from ) room[j] = to;
		}
	}
	for( i = 0; i < total; i++ )
		if( room[i] >= 0 ) size[room[i]]++;
	for( i = total - 1; i > 0; i-- )
	{
		j = Vis_Random( &seed ) % ( i + 1 );
		k = order[i], order[i] = order[j], order[j] = k;
	}
	while( out->rooms < VIS_ROOMS )
	{
		for( i = 1, j = 0; i < total; i++ )
			if( size[i] > size[j] ) j = i;
		if( !size[j] ) break;
		size[j] = 0;
		// the last one takes all that is left
		for( i = 0; i < total && out->numpoints[out->rooms] < VIS_SAMPLES; i++ )
		{
			k = order[i];
			if( room[k] < 0 || ( room[k] != j && ( out->rooms < VIS_ROOMS - 1 || !size[room[k]] ))) continue;
			VectorCopy( p[k], out->points[out->rooms][out->numpoints[out->rooms]].at );
			out->numpoints[out->rooms]++;
		}
		out->rooms++;
	}
}

static DWORD WINAPI Vis_FindOpen( void *unused )
{
	int	i;

	while( !vis.cancel && ( i = InterlockedIncrement( &vis.next ) - 1 ) < vis.numcells )
		Vis_FindRooms( i, vis.found + i );
	return 0;
}

// Everything on the way is seen, too. In a cube with several rooms nobody knows which one the line went through
static void Vis_Mark( byte *row, const float *a, const float *b, float fraction )
{
	const float	size = vis.head.size;
	int		cell[3], step[3], i, index;
	float		next[3], delta[3];

	for( i = 0; i < 3; i++ )
	{
		const float	move = ( b[i] - a[i] ) / size, from = a[i] / size - vis.head.low[i];

		cell[i] = (int)floorf( from );
		step[i] = move > 0.0f ? 1 : -1;
		delta[i] = move != 0.0f ? fabsf( 1.0f / move ) : 1e30f;
		next[i] = move != 0.0f ? ( move > 0.0f ? cell[i] + 1 - from : from - cell[i] ) * delta[i] : 1e30f;
	}
	while( 1 )
	{
		for( i = 0; i < 3; i++ )
			if( cell[i] < 0 || cell[i] >= vis.head.count[i] ) return;
		index = ( cell[2] * vis.head.count[1] + cell[1] ) * vis.head.count[0] + cell[0];
		if( vis.rooms[index] == 1 )
		{
			index = vis.first[index];
			SetBits( row[index >> 3], 1 << ( index & 7 ));
		}
		i = next[0] < next[1] ? ( next[0] < next[2] ? 0 : 2 ) : ( next[1] < next[2] ? 1 : 2 );
		if( next[i] > fraction ) return;
		cell[i] += step[i];
		next[i] += delta[i];
	}
}

// Many points in a place: whatever can be reached from those that are known
static DWORD WINAPI Vis_FindPoints( void *unused )
{
	int	i, j, k;

	while( !vis.cancel && ( i = InterlockedIncrement( &vis.next ) - 1 ) < vis.head.numplaces )
	{
		vis_point_t	*points = vis.more + i * VIS_POINTS;
		const int		cell = vis.cellof[i], c[3] = { cell % vis.head.count[0], cell / vis.head.count[0] % vis.head.count[1], cell / vis.head.count[0] / vis.head.count[1] };
		const float	size = vis.head.size * ( vis.found[cell].air == 2 ? 2.0f : 1.0f );
		uint		seed = i * 2654435761u + 99;
		int		count = vis.numpoints[i], tries;

		memcpy( points, vis.points + i * VIS_SAMPLES, count * sizeof( *points ));
		for( tries = 0; tries < 400 && count < VIS_POINTS; tries++ )
		{
			vec3_t	p;

			for( j = 0; j < 3; j++ )
				p[j] = ( vis.head.low[j] + c[j] ) * vis.head.size + size * ( Vis_Random( &seed ) % 65536 ) / 65536.0f;
			if( !Mesh_IsOpen( vis.mesh, p )) continue;
			for( k = count - 1; k >= 0 && Mesh_Line( vis.mesh, p, points[k].at ) < 1.0f; k-- );
			if( k < 0 || Mesh_FrontsAround( vis.mesh, p ) < VIS_INSIDE ) continue;
			VectorCopy( p, points[count].at );
			count++;
		}
		vis.nummore[i] = count;
	}
	return 0;
}

// The places around each place that can be seen from it
static DWORD WINAPI Vis_FindNeighbours( void *unused )
{
	int	i, j, k, n;

	while( !vis.cancel && ( i = InterlockedIncrement( &vis.next ) - 1 ) < vis.head.numplaces )
	{
		const int	cell = vis.cellof[i], c[3] = { cell % vis.head.count[0], cell / vis.head.count[0] % vis.head.count[1], cell / vis.head.count[0] / vis.head.count[1] };
		const int	wide = vis.found[cell].air == 2 ? 2 : 1;
		int	*list = vis.near_ + i * VIS_NEIGHBOURS, count = 0, to[3];

		for( to[2] = c[2] - 1; to[2] <= c[2] + wide; to[2]++ )
		{
			for( to[1] = c[1] - 1; to[1] <= c[1] + wide; to[1]++ )
			{
				for( to[0] = c[0] - 1; to[0] <= c[0] + wide; to[0]++ )
				{
					for( k = 0; k < 3 && to[k] >= 0 && to[k] < vis.head.count[k]; k++ );
					if( k < 3 ) continue;
					n = ( to[2] * vis.head.count[1] + to[1] ) * vis.head.count[0] + to[0];
					for( j = vis.first[n]; j < vis.first[n] + vis.rooms[n] && count < VIS_NEIGHBOURS; j++ )
					{
						if( j == i ) continue;
						for( k = 0; k < count && list[k] != j; k++ );
						if( k == count ) list[count++] = j;
					}
				}
			}
		}
		for( ; count < VIS_NEIGHBOURS; count++ ) list[count] = -1;
	}
	return 0;
}

// One round along the borders of what is seen
static DWORD WINAPI Vis_FindBorders( void *unused )
{
	const int	n = vis.head.numplaces, words = vis.rowbytes;
	byte	*ask = malloc( words );
	int	i, j, k, s;

	while( ask && !vis.cancel && ( i = InterlockedIncrement( &vis.next ) - 1 ) < n )
	{
		byte		*row = vis.rows + (size_t)i * vis.rowbytes, *tested = vis.tested + (size_t)i * vis.rowbytes;
		const byte	*before = vis.rowsbefore + (size_t)i * vis.rowbytes;
		uint		seed = i * 2654435761u + 17;
		int		added = 0;

		memset( ask, 0, words );
		for( k = 0; k < VIS_NEIGHBOURS && vis.near_[i * VIS_NEIGHBOURS + k] >= 0; k++ )
		{
			const byte	*other = vis.rowsbefore + (size_t)vis.near_[i * VIS_NEIGHBOURS + k] * vis.rowbytes;

			for( j = 0; j < words; j++ ) ask[j] |= other[j];
		}
		for( j = 0; j < n; j++ )
		{
			if( !before[j >> 3] ) { j |= 7; continue; }
			if( !FBitSet( before[j >> 3], 1 << ( j & 7 ))) continue;
			for( k = 0; k < VIS_NEIGHBOURS && vis.near_[j * VIS_NEIGHBOURS + k] >= 0; k++ )
			{
				const int	other = vis.near_[j * VIS_NEIGHBOURS + k];

				SetBits( ask[other >> 3], 1 << ( other & 7 ));
			}
		}
		for( j = 0; j < words; j++ ) ask[j] &= ~( before[j] | tested[j] );
		for( j = 0; j < i && !vis.cancel; j++ )	// the others ask for this one
		{
			if( !ask[j >> 3] ) { j |= 7; continue; }
			if( !FBitSet( ask[j >> 3], 1 << ( j & 7 ))) continue;
			SetBits( tested[j >> 3], 1 << ( j & 7 ));
			for( s = 0; s < VIS_BORDER_LINES && !FBitSet( row[j >> 3], 1 << ( j & 7 )); s++ )
			{
				const float	*from = vis.more[i * VIS_POINTS + Vis_Random( &seed ) % vis.nummore[i]].at;
				const float	*to = vis.more[j * VIS_POINTS + Vis_Random( &seed ) % vis.nummore[j]].at;
				const float	clear = Mesh_Line( vis.mesh, from, to );

				if( clear < 1.0f ) continue;
				Vis_Mark( row, from, to, clear );
				SetBits( row[j >> 3], 1 << ( j & 7 ));
			}
			added += FBitSet( row[j >> 3], 1 << ( j & 7 )) != 0;
		}
		InterlockedExchangeAdd( &vis.added, added );
	}
	free( ask );
	return 0;
}

// who is seen sees
static void Vis_BothWays( void )
{
	int	i, j;

	for( i = 0; i < vis.head.numplaces && !vis.cancel; i++ )
	{
		byte	*row = vis.rows + (size_t)i * vis.rowbytes;

		for( j = 0; j < i; j++ )
		{
			byte	*other = vis.rows + (size_t)j * vis.rowbytes;

			if( FBitSet( row[j >> 3], 1 << ( j & 7 )) || FBitSet( other[i >> 3], 1 << ( i & 7 )))
			{
				SetBits( row[j >> 3], 1 << ( j & 7 ));
				SetBits( other[i >> 3], 1 << ( i & 7 ));
			}
		}
	}
}

static DWORD WINAPI Vis_FindSeen( void *unused )
{
	const int	n = vis.head.numplaces;
	int		*order = malloc( n * sizeof( int ));
	int		i, j, k, s;

	for( i = 0; i < n; i++ ) order[i] = i;
	while( !vis.cancel && ( i = InterlockedIncrement( &vis.next ) - 1 ) < n )
	{
		byte	*row = vis.rows + (size_t)i * vis.rowbytes;
		uint	seed = i * 2654435761u + 7;

		for( j = n - 1; j > 0; j-- )
		{
			k = Vis_Random( &seed ) % ( j + 1 );
			s = order[j], order[j] = order[k], order[k] = s;
		}
		SetBits( row[i >> 3], 1 << ( i & 7 ));
		for( s = 0; s < VIS_LINES && !vis.cancel; s++ )
		{
			const float	*from = vis.more[i * VIS_POINTS + Vis_Random( &seed ) % vis.nummore[i]].at;

			for( k = 0; k < n; k++ )
			{
				const float	*to;
				float		clear;

				j = order[k];
				if( FBitSet( row[j >> 3], 1 << ( j & 7 ))) continue;
				to = vis.more[j * VIS_POINTS + Vis_Random( &seed ) % vis.nummore[j]].at;
				clear = Mesh_Line( vis.mesh, from, to );
				Vis_Mark( row, from, to, clear );
				if( clear >= 1.0f ) SetBits( row[j >> 3], 1 << ( j & 7 ));
			}
		}
	}
	free( order );
	return 0;
}

// How far it is: only without a game, where nothing else says it
static void Vis_Say( const char *what )
{
	if( Host_IsDedicated( )) fprintf( stdout, "vis: %s, %.0f sec\n", what, Sys_DoubleTime() - vis.started ), fflush( stdout );
}

static qboolean Vis_Together( LPTHREAD_START_ROUTINE work )
{
	SYSTEM_INFO	info;
	HANDLE		threads[VIS_MOST_THREADS];
	int		i, count = 0, want;

	GetSystemInfo( &info );
	if( Host_IsDedicated( )) want = bound( 1, (int)info.dwNumberOfProcessors - 4, VIS_MOST_THREADS );
	else want = bound( 1, (int)info.dwNumberOfProcessors / 2 - 1, VIS_THREADS );
	vis.next = 0;
	for( i = 0; i < want; i++ )
	{
		threads[count] = CreateThread( NULL, 0, work, NULL, 0, NULL );
		if( !threads[count] ) continue;
		SetThreadPriority( threads[count++], THREAD_PRIORITY_LOWEST );	// the game goes first
	}
	if( !count ) work( NULL );
	else WaitForMultipleObjects( count, threads, TRUE, INFINITE );
	for( i = 0; i < count; i++ ) CloseHandle( threads[i] );
	return !vis.cancel;
}

static void Vis_Grid( float size )
{
	vec3_t	mins, maxs;
	int	i;

	Mesh_Bounds( vis.mesh, mins, maxs );
	vis.head.size = size;
	vis.numcells = 1;
	for( i = 0; i < 3; i++ )
	{
		vis.head.low[i] = (int)floorf( mins[i] / size );
		vis.head.count[i] = (int)floorf( maxs[i] / size ) - vis.head.low[i] + 1;
		vis.numcells *= vis.head.count[i];
	}
}

// The cells that a triangle touches
static qboolean Vis_TriangleCells( int tri, int *low, int *high )
{
	vec3_t	mins, maxs;
	int	i;
	const int	flags = Mesh_TriangleBox( vis.mesh, tri, mins, maxs );

	for( i = 0; i < 3; i++ )
	{
		low[i] = Q_max( (int)floorf(( mins[i] - 1.0f ) / vis.head.size ) - vis.head.low[i], 0 );
		high[i] = Q_min( (int)floorf(( maxs[i] + 1.0f ) / vis.head.size ) - vis.head.low[i], vis.head.count[i] - 1 );
	}
	return !FBitSet( flags, MESH_SKY|MESH_CLIP );
}

// Empty air is seen as large blocks
static void Vis_FindAir( void )
{
	int	i, k, c[3], low[3], high[3];

	for( i = 0; i < vis.numcells; i++ ) vis.found[i].air = vis.found[i].rooms == 1;
	for( i = 0; i < Mesh_NumTriangles( vis.mesh ); i++ )
	{
		Vis_TriangleCells( i, low, high );
		for( c[2] = low[2]; c[2] <= high[2]; c[2]++ )
			for( c[1] = low[1]; c[1] <= high[1]; c[1]++ )
				for( c[0] = low[0]; c[0] <= high[0]; c[0]++ )
					vis.found[( c[2] * vis.head.count[1] + c[1] ) * vis.head.count[0] + c[0]].air = false;
	}
	for( i = 0; i < vis.numcells; i++ )
	{
		const int	at[3] = { i % vis.head.count[0], i / vis.head.count[0] % vis.head.count[1], i / vis.head.count[0] / vis.head.count[1] };
		int	cells[8];

		if( !vis.found[i].air || FBitSet( at[0] | at[1] | at[2], 1 )) continue;
		for( k = 0; k < 8; k++ )
		{
			const int	to[3] = { at[0] + ( k & 1 ), at[1] + ( k >> 1 & 1 ), at[2] + ( k >> 2 ) };

			if( to[0] >= vis.head.count[0] || to[1] >= vis.head.count[1] || to[2] >= vis.head.count[2] ) break;
			cells[k] = ( to[2] * vis.head.count[1] + to[1] ) * vis.head.count[0] + to[0];
			if( vis.found[cells[k]].air != 1 ) break;
		}
		if( k < 8 ) continue;
		// the first one has a point of most of them
		for( k = 0; k < 8; k++ )
		{
			vis.found[cells[k]].air = k ? 3 : 2;
			if( k && k <= VIS_SAMPLES ) vis.found[i].points[0][k - 1] = vis.found[cells[k]].points[0][0];
		}
		vis.found[i].numpoints[0] = VIS_SAMPLES;
	}
}

static int Vis_CountPlaces( void )
{
	int	i, count = 0;

	for( i = 0; i < vis.numcells; i++ )
		if( vis.found[i].air != 3 ) count += vis.found[i].rooms;
	return count;
}

static DWORD WINAPI Vis_Work( void *unused )
{
	float	size = VIS_CELL;
	vec3_t	mins, maxs;
	double	volume;
	int	i, j;

	// a huge map would need too many of them only to find out which ones are open
	Mesh_Bounds( vis.mesh, mins, maxs );
	volume = (double)( maxs[0] - mins[0] ) * ( maxs[1] - mins[1] ) * ( maxs[2] - mins[2] );
	while( volume / ( (double)size * size * size ) > VIS_MAX_PLACES * 40.0 ) size *= 1.25f;

	while( 1 )
	{
		Vis_Grid( size );
		vis.found = calloc( vis.numcells, sizeof( vis_cell_t ));
		if( !vis.found || !Vis_Together( Vis_FindOpen )) return 0;
		Vis_FindAir();
		vis.head.numplaces = Vis_CountPlaces();
		if( vis.head.numplaces <= VIS_MAX_PLACES ) break;
		free( vis.found );
		vis.found = NULL;
		size *= Q_max( 1.05f, cbrtf( (float)vis.head.numplaces / VIS_MAX_PLACES ));
	}
	if( !vis.head.numplaces ) return 0;

	vis.first = calloc( vis.numcells, sizeof( int ));
	vis.rooms = calloc( vis.numcells, 1 );
	vis.points = calloc( (size_t)vis.head.numplaces * VIS_SAMPLES, sizeof( vis_point_t ));
	vis.numpoints = malloc( vis.head.numplaces );
	vis.rowbytes = ( vis.head.numplaces + 7 ) >> 3;
	vis.rows = calloc( vis.head.numplaces, vis.rowbytes );
	if( !vis.first || !vis.rooms || !vis.points || !vis.numpoints || !vis.rows ) return 0;
	for( i = j = 0; i < vis.numcells; i++ )
	{
		int	k;

		vis.rooms[i] = vis.found[i].rooms;
		if( vis.found[i].air == 3 ) continue;
		if( vis.found[i].air == 2 )
		{
			const int	x = vis.head.count[0], xy = x * vis.head.count[1];

			for( k = 0; k < 8; k++ ) vis.first[i + ( k & 1 ) + ( k >> 1 & 1 ) * x + ( k >> 2 ) * xy] = j;
		}
		vis.first[i] = j;
		for( k = 0; k < vis.found[i].rooms; k++, j++ )
		{
			vis.numpoints[j] = vis.found[i].numpoints[k];
			memcpy( vis.points + j * VIS_SAMPLES, vis.found[i].points[k], sizeof( vis.found[i].points[k] ));
		}
	}
	vis.more = calloc( (size_t)vis.head.numplaces * VIS_POINTS, sizeof( *vis.more ));
	vis.nummore = calloc( vis.head.numplaces, 1 );
	vis.cellof = malloc( vis.head.numplaces * sizeof( int ));
	vis.near_ = malloc( (size_t)vis.head.numplaces * VIS_NEIGHBOURS * sizeof( int ));
	vis.rowsbefore = malloc( (size_t)vis.head.numplaces * vis.rowbytes );
	vis.tested = calloc( vis.head.numplaces, vis.rowbytes );
	if( !vis.more || !vis.nummore || !vis.cellof || !vis.near_ || !vis.rowsbefore || !vis.tested ) return 0;
	for( i = vis.numcells - 1; i >= 0; i-- )
		for( j = 0; j < vis.rooms[i]; j++ ) vis.cellof[vis.first[i] + j] = i;
	Vis_Say( va( "%i places of %g units", vis.head.numplaces, vis.head.size ));
	if( !Vis_Together( Vis_FindPoints ) || !Vis_Together( Vis_FindNeighbours )) return 0;
	Vis_Say( "points" );
	if( !Vis_Together( Vis_FindSeen )) return 0;
	Vis_BothWays();
	Vis_Say( "lines between all of them" );
	for( i = 0; i < VIS_ROUNDS; i++ )
	{
		memcpy( vis.rowsbefore, vis.rows, (size_t)vis.head.numplaces * vis.rowbytes );
		vis.added = 0;
		if( !Vis_Together( Vis_FindBorders )) return 0;
		Vis_BothWays();
		vis.head.rounds = i + 1;
		Vis_Say( va( "round %i: %i more", i + 1, (int)vis.added ));
		if( vis.added < vis.head.numplaces / 100 ) break;
	}
	if( !vis.cancel ) InterlockedExchange( &vis.finished, 1 );
	return 0;
}

// ---- file: the header, how many rooms each cube has and where they are, the points, and the rows with zeros counted ----
static void Vis_Save( void )
{
	const size_t	size = (size_t)vis.head.numplaces * vis.rowbytes, points = (size_t)vis.head.numplaces * VIS_SAMPLES * sizeof( vis_point_t );
	byte		*data = malloc( sizeof( vis.head ) + (size_t)vis.numcells * 5 + vis.head.numplaces + points + size * 2 ), *o = data;
	size_t		i;

	if( !data ) return;
	memcpy( o, &vis.head, sizeof( vis.head ));
	o += sizeof( vis.head );
	memcpy( o, vis.rooms, vis.numcells );
	o += vis.numcells;
	memcpy( o, vis.first, vis.numcells * sizeof( int ));
	o += vis.numcells * sizeof( int );
	memcpy( o, vis.numpoints, vis.head.numplaces );
	o += vis.head.numplaces;
	memcpy( o, vis.points, points );
	o += points;
	for( i = 0; i < size; i++ )
	{
		int	run;

		if(( *o++ = vis.rows[i] )) continue;
		for( run = 1; run < 255 && i + 1 < size && !vis.rows[i + 1]; run++, i++ );
		*o++ = run;
	}
	FS_WriteFile( vis.path, data, (fs_offset_t)( o - data ));
	free( data );
}

static void Vis_FreeWork( void )
{
	free( vis.found );
	free( vis.more );
	free( vis.nummore );
	free( vis.cellof );
	free( vis.near_ );
	free( vis.rowsbefore );
	free( vis.tested );
	vis.found = NULL;
	vis.more = NULL;
	vis.cellof = vis.near_ = NULL;
	vis.nummore = vis.rowsbefore = vis.tested = NULL;
}

static void Vis_FreePlaces( void )
{
	free( vis.first );
	free( vis.rooms );
	free( vis.points );
	free( vis.numpoints );
	free( vis.rows );
	vis.first = NULL;
	vis.points = NULL;
	vis.rooms = vis.numpoints = vis.rows = NULL;
}

static qboolean Vis_Load( void )
{
	fs_offset_t		length;
	byte		*data = FS_LoadFile( vis.path, &length, true ), *p, *end;
	vis_header_t	head;
	size_t		i, size, points;
	qboolean		good = false;

	if( !data ) return false;
	if( length < sizeof( head )) goto done;
	memcpy( &head, data, sizeof( head ));
	if( head.magic != VIS_MAGIC || head.version != VIS_VERSION || head.hash != vis.head.hash || !( head.size >= VIS_CELL )
		|| head.numplaces <= 0 || head.numplaces > VIS_MAX_PLACES ) goto done;
	Vis_Grid( head.size );
	if( memcmp( head.low, vis.head.low, sizeof( head.low )) || memcmp( head.count, vis.head.count, sizeof( head.count ))) goto done;
	p = data + sizeof( head );
	end = data + length;
	points = (size_t)head.numplaces * VIS_SAMPLES * sizeof( vis_point_t );
	if( (size_t)( end - p ) < (size_t)vis.numcells * 5 + head.numplaces + points ) goto done;
	vis.head = head;
	vis.rowbytes = ( head.numplaces + 7 ) >> 3;
	size = (size_t)head.numplaces * vis.rowbytes;
	vis.first = malloc( vis.numcells * sizeof( int ));
	vis.rooms = malloc( vis.numcells );
	vis.numpoints = malloc( head.numplaces );
	vis.points = malloc( points );
	vis.rows = calloc( size, 1 );
	if( !vis.first || !vis.rooms || !vis.numpoints || !vis.points || !vis.rows ) goto done;
	memcpy( vis.rooms, p, vis.numcells );
	p += vis.numcells;
	memcpy( vis.first, p, vis.numcells * sizeof( int ));
	p += vis.numcells * sizeof( int );
	memcpy( vis.numpoints, p, head.numplaces );
	p += head.numplaces;
	memcpy( vis.points, p, points );
	p += points;
	for( i = 0; i < size && p < end; )
	{
		if( *p ) vis.rows[i++] = *p++;
		else if( p + 1 < end && p[1] ) i += p[1], p += 2;
		else break;
	}
	good = i == size;
	for( i = 0; good && i < (size_t)vis.numcells; i++ )
		good = vis.rooms[i] <= VIS_ROOMS && vis.first[i] >= 0 && vis.first[i] + vis.rooms[i] <= head.numplaces;
	for( i = 0; good && i < (size_t)head.numplaces; i++ )
		good = vis.numpoints[i] > 0 && vis.numpoints[i] <= VIS_SAMPLES;
done:
	Mem_Free( data );
	if( !good ) Vis_FreePlaces();
	return good;
}

void MeshVis_Stop( void )
{
	if( vis.thread )
	{
		InterlockedExchange( &vis.cancel, 1 );
		WaitForSingleObject( vis.thread, INFINITE );
		CloseHandle( vis.thread );
	}
	Vis_FreeWork();
	Vis_FreePlaces();
	free( vis.things );
	free( vis_set );
	free( vis_view );
	free( vis_solid );
	vis_set = vis_view = vis_solid = NULL;
	vis_viewed = false;
	memset( vis_lamps, 0, sizeof( vis_lamps ));
	memset( &vis, 0, sizeof( vis ));
}

static void Vis_Begin( void )
{
	int	i, j, c[3], low[3], high[3];

	vis_set = calloc( vis.rowbytes, 1 );
	vis_view = calloc( vis.rowbytes, 1 );
	vis_solid = calloc( vis.rowbytes, 1 );
	vis.ready = vis_set && vis_view && vis_solid;
	if( !vis.ready ) return;
	for( i = 0; i < Mesh_NumTriangles( vis.mesh ); i++ )
	{
		if( !Vis_TriangleCells( i, low, high )) continue;
		for( c[2] = low[2]; c[2] <= high[2]; c[2]++ )
		{
			for( c[1] = low[1]; c[1] <= high[1]; c[1]++ )
			{
				for( c[0] = low[0]; c[0] <= high[0]; c[0]++ )
				{
					const int	cell = ( c[2] * vis.head.count[1] + c[1] ) * vis.head.count[0] + c[0];

					for( j = vis.first[cell]; j < vis.first[cell] + vis.rooms[cell]; j++ ) SetBits( vis_solid[j >> 3], 1 << ( j & 7 ));
				}
			}
		}
	}
}

void MeshVis_Start( const mesh_t *mesh, const char *map )
{
	MeshVis_Stop();
	if( !Mesh_NumTriangles( mesh )) return;
	vis.mesh = mesh;
	Q_strncpy( vis.path, map, sizeof( vis.path ));
	COM_StripExtension( vis.path );
	Q_strncat( vis.path, "/world.vis", sizeof( vis.path ));
	vis.head.magic = VIS_MAGIC;
	vis.head.version = VIS_VERSION;
	vis.head.hash = Mesh_Hash( mesh );
	vis.started = Sys_DoubleTime();
	if( Vis_Load( ))
	{
		Vis_Begin();
		return;
	}
	Con_Printf( "%s: finding out what can be seen from where\n", vis.path );
	vis.thread = CreateThread( NULL, 0, Vis_Work, NULL, 0, NULL );
}

qboolean MeshVis_Ready( void )
{
	if( vis.ready || !vis.finished ) return vis.ready;
	WaitForSingleObject( vis.thread, INFINITE );
	CloseHandle( vis.thread );
	vis.thread = NULL;
	Vis_FreeWork();
	vis.finished = 0;
	Vis_Begin();
	if( !vis.ready ) return false;
	Vis_Save();
	Con_Printf( "%s: %i places of %g units, %i rounds, %.1f sec\n", vis.path, vis.head.numplaces, vis.head.size, vis.head.rounds, Sys_DoubleTime() - vis.started );
	return true;
}

// The rooms of a cube that a point is in. If none can be reached from there, it may be any of them
static int Vis_RoomsFrom( int cell, const float *p, int *out, int most )
{
	const int	first = vis.first[cell], end = first + vis.rooms[cell];
	int		i, k, count = 0;

	for( i = first; i < end && count < most; i++ )
	{
		for( k = 0; k < vis.numpoints[i] && Mesh_Line( vis.mesh, p, vis.points[i * VIS_SAMPLES + k].at ) < 1.0f; k++ );
		if( k < vis.numpoints[i] ) out[count++] = i;
	}
	return count;
}

static int Vis_RoomsAt( int cell, const float *p, int *out, int most )
{
	const int	first = vis.first[cell], end = first + vis.rooms[cell];
	int		i, count = 0;

	if( end - first > 1 && ( count = Vis_RoomsFrom( cell, p, out, most ))) return count;
	for( i = first; i < end && count < most; i++ ) out[count++] = i;
	return count;
}

// The eye can be in a corner from where no point of its own room is seen, but one of the room behind a door. So: also what
// is seen from some steps away
static int Vis_RoomsAround( int cell, const vec3_t eye, int *out )
{
	int	count = Vis_RoomsAt( cell, eye, out, VIS_ROOMS ), i, j, k;

	for( i = 0; i < 6 && count < vis.rooms[cell]; i++ )
	{
		vec3_t	p;
		int	more[VIS_ROOMS], found;

		VectorCopy( eye, p );
		p[i >> 1] += FBitSet( i, 1 ) ? 40.0f : -40.0f;
		if( Mesh_Line( vis.mesh, eye, p ) < 1.0f ) continue;
		found = Vis_RoomsAt( cell, p, more, VIS_ROOMS );
		for( j = 0; j < found; j++ )
		{
			for( k = 0; k < count && out[k] != more[j]; k++ );
			if( k == count ) out[count++] = more[j];
		}
	}
	return count;
}

// The view moves between two updates. Returns 0 outside of the map
static int Vis_GatherRooms( int cell, int own, const vec3_t org, int *out )
{
	// the cube next to it only if one can look into it: there may be a wall between
	return cell == own ? Vis_RoomsAround( cell, org, out ) : Vis_RoomsFrom( cell, org, out, VIS_ROOMS );
}

static void Vis_AddRow( byte *set, int room )
{
	const byte	*row = vis.rows + (size_t)room * vis.rowbytes;
	int		k;

	for( k = 0; k < vis.rowbytes; k++ ) set[k] |= row[k];
}

// A cube without a room, where somebody stands all the same: a narrow place that no point has hit. The rooms next to it that one can look
// into, or else the nearest ones. Without this all objects of the map were sent there, 9000 pieces of geometry
static int Vis_RoomsNear( const vec3_t eye, int *out )
{
	const int	own = Vis_CellAt( eye );
	int	c[3], at[3], d[3], ring, i, k, count = 0, nearest = -1;
	float	best = 0.0f;

	if( own < 0 ) return 0;
	c[0] = own % vis.head.count[0];
	c[1] = own / vis.head.count[0] % vis.head.count[1];
	c[2] = own / vis.head.count[0] / vis.head.count[1];
	for( ring = 1; ring <= VIS_RINGS && !count; ring++ )
	{
		for( d[2] = -ring; d[2] <= ring; d[2]++ )
		for( d[1] = -ring; d[1] <= ring; d[1]++ )
		for( d[0] = -ring; d[0] <= ring; d[0]++ )
		{
			int	cell;

			if( Q_max( Q_max( abs( d[0] ), abs( d[1] )), abs( d[2] )) != ring ) continue;
			for( k = 0; k < 3; k++ ) at[k] = c[k] + d[k];
			for( k = 0; k < 3 && at[k] >= 0 && at[k] < vis.head.count[k]; k++ );
			if( k < 3 ) continue;
			cell = ( at[2] * vis.head.count[1] + at[1] ) * vis.head.count[0] + at[0];
			if( count < VIS_ROOMS ) count += Vis_RoomsFrom( cell, eye, out + count, VIS_ROOMS - count );
			for( i = vis.first[cell]; !count && i < vis.first[cell] + vis.rooms[cell]; i++ )
			{
				const float	away = vis.numpoints[i] ? VectorDistance( eye, vis.points[i * VIS_SAMPLES].at ) : 0.0f;

				if( !vis.numpoints[i] || ( nearest >= 0 && away >= best )) continue;
				nearest = i;
				best = away;
			}
		}
	}
	if( !count && nearest >= 0 ) out[count++] = nearest;
	return count;
}

static int Vis_Gather( const vec3_t org, byte *set )
{
	const int	own = Vis_CellAt( org );
	int	i, j, k, cell, rooms[VIS_ROOMS], before[8], cells = 0, count = 0;
	vec3_t	p;

	// eyes that fly outside of the map see all of it. Only if they are in none of the rooms, it takes 14 lines
	if( own >= 0 && !Vis_RoomsFrom( own, org, rooms, 1 ) && Mesh_FrontsAround( vis.mesh, org ) < VIS_FRONTS ) return 0;

	for( i = 0; i < 8; i++ )
	{
		for( k = 0; k < 3; k++ )
			p[k] = org[k] + ( FBitSet( i, 1 << k ) ? 24.0f : -24.0f );
		cell = Vis_CellAt( p );
		if( cell < 0 ) continue;
		for( k = 0; k < cells && before[k] != cell; k++ );
		if( k < cells ) continue;
		before[cells++] = cell;
		for( j = Vis_GatherRooms( cell, own, org, rooms ) - 1; j >= 0; j--, count++ ) Vis_AddRow( set, rooms[j] );
	}
	if( !count )
		for( j = Vis_RoomsNear( org, rooms ) - 1; j >= 0; j--, count++ ) Vis_AddRow( set, rooms[j] );
	return count;
}

byte *MeshVis_Seen( const vec3_t org, qboolean merge )
{
	int	count;

	if( !MeshVis_Ready( ))
	{
		if( !merge ) VectorCopy( org, vis_eye );
		return NULL;
	}
	if( !merge )
	{
		// the game asks for every monster
		if( vis.known && VectorCompare( org, vis_eye )) return vis_set;
		memset( vis_set, 0, vis.rowbytes );
		VectorCopy( org, vis_eye );
	}
	count = Vis_Gather( org, vis_set );
	vis.known = count > 0 && !merge;
	return count ? vis_set : NULL;	// outside
}

qboolean MeshVis_LightMatters( const vec3_t eye, const vec3_t light )
{
	const uint	*bits = (const uint *)light;
	const int	words = vis.rowbytes >> 3;
	static uint	replace;
	int		i, k, slot, empty = -1;
	uint		hash;

	if( !MeshVis_Ready( ) || VectorDistance( eye, light ) < VIS_NEAR ) return true;
	if( !vis_viewed || !VectorCompare( eye, vis_camera ))
	{
		memset( vis_view, 0, vis.rowbytes );
		vis_viewed = Vis_Gather( eye, vis_view ) > 0;
		VectorCopy( eye, vis_camera );
		for( k = 0; k < vis.rowbytes; k++ ) vis_view[k] &= vis_solid[k];
		vis_views++;
	}
	if( !vis_viewed ) return true;

	hash = (( bits[0] * 73856093u ) ^ ( bits[1] * 19349663u ) ^ ( bits[2] * 83492791u )) >> 12;
	for( i = 0; i < VIS_LAMP_WAYS; i++ )
	{
		slot = ( hash + i ) & ( VIS_LAMPS - 1 );
		if( vis_lamps[slot].count && VectorCompare( vis_lamps[slot].at, light )) break;
		if( empty < 0 && !vis_lamps[slot].count ) empty = slot;
	}
	if( i == VIS_LAMP_WAYS )
	{
		const int	cell = Vis_CellAt( light );

		slot = empty >= 0 ? empty : ( hash + replace++ % VIS_LAMP_WAYS ) & ( VIS_LAMPS - 1 );
		vis_lamps[slot].answered = 0;
		VectorCopy( light, vis_lamps[slot].at );
		vis_lamps[slot].count = cell >= 0 ? Vis_RoomsAround( cell, light, vis_lamps[slot].rooms ) : 0;
		if( !vis_lamps[slot].count ) return true;
	}
	if( vis_lamps[slot].answered == vis_views ) return vis_lamps[slot].matters;
	vis_lamps[slot].answered = vis_views;
	vis_lamps[slot].matters = true;
	for( i = 0; i < vis_lamps[slot].count; i++ )
	{
		const byte	*row = vis.rows + (size_t)vis_lamps[slot].rooms[i] * vis.rowbytes;

		for( k = 0; k < words; k++ )
			if( FBitSet( ((const uint64_t *)row)[k], ((const uint64_t *)vis_view)[k] )) return true;
		for( k = words << 3; k < vis.rowbytes; k++ )
			if( FBitSet( row[k], vis_view[k] )) return true;
	}
	vis_lamps[slot].matters = false;
	return false;
}

// As long as MeshVis_Seen has no answer: near the place that it was asked for
qboolean MeshVis_Meanwhile( const vec3_t mins, const vec3_t maxs )
{
	int	i;

	if( vis.ready || !vis.thread ) return true;
	for( i = 0; i < 3; i++ )
		if( mins[i] > vis_eye[i] + VIS_MEANWHILE || maxs[i] < vis_eye[i] - VIS_MEANWHILE ) return false;
	return true;
}

qboolean MeshVis_IsSet( const byte *set )
{
	return set && set == vis_set;
}

// The rooms of a cube that a thing is in: those that can be reached from its corners and the middles of its sides, a little outside.
// A window belongs to both sides of its wall
// sure: only the ones it is certainly in
static int Vis_RoomsOfBox( int cell, const vec3_t mins, const vec3_t maxs, qboolean sure, int *out )
{
	const int	first = vis.first[cell], total = vis.rooms[cell];
	int	i, k, r, count = 0;
	byte	found[VIS_ROOMS] = { 0 };

	for( i = 0; i < 27 && ( sure || total > 1 ) && count < total; i++ )
	{
		const int	at[3] = { i % 3, i / 3 % 3, i / 9 };
		vec3_t	p;

		for( k = 0; k < 3; k++ )
			p[k] = at[k] == 0 ? mins[k] - 2.0f : at[k] == 1 ? maxs[k] + 2.0f : ( mins[k] + maxs[k] ) * 0.5f;
		if( !Mesh_IsOpen( vis.mesh, p )) continue;
		for( r = 0; r < total; r++ )
		{
			if( found[r] ) continue;
			for( k = 0; k < vis.numpoints[first + r] && Mesh_Line( vis.mesh, p, vis.points[( first + r ) * VIS_SAMPLES + k].at ) < 1.0f; k++ );
			if( k == vis.numpoints[first + r] ) continue;
			found[r] = true;
			count++;
		}
	}
	for( i = r = 0; r < total; r++ )
		if( found[r] || ( !count && !sure )) out[i++] = first + r;	// nobody knows: any of them
	return i;
}

static void Vis_SetPair( int a, int b )
{
	_InterlockedOr8( (volatile char *)&vis.rows[(size_t)a * vis.rowbytes + ( b >> 3 )], (char)( 1 << ( b & 7 )));
	_InterlockedOr8( (volatile char *)&vis.rows[(size_t)b * vis.rowbytes + ( a >> 3 )], (char)( 1 << ( a & 7 )));
}

// A line has reached a point of a thing that counted as hidden
static void Vis_Learn( const vec3_t eye, const vec3_t at, const vis_thing_t *thing )
{
	int		from[VIS_ROOMS], to[VIS_ROOMS], numfrom, numto = 0, i, j, k;
	const int	*places = to;
	int		cell = Vis_CellAt( eye );

	if( cell < 0 ) return;
	numfrom = Vis_RoomsAt( cell, eye, from, VIS_ROOMS );
	if( !numfrom ) numfrom = Vis_RoomsNear( eye, from );
	cell = Vis_CellAt( at );
	if( cell >= 0 ) numto = Vis_RoomsAt( cell, at, to, VIS_ROOMS );
	if( thing )
	{
		// the thing has to be in one of them
		for( i = k = 0; i < numto; i++ )
			for( j = 0; j < thing->count; j++ ) k |= thing->places[j] == to[i];
		if( !k ) places = thing->places, numto = thing->count;
	}
	for( i = 0; i < numfrom; i++ )
		for( j = 0; j < numto; j++ ) Vis_SetPair( from[i], places[j] );
}

static void Vis_FindThing( vis_thing_t *thing, const vec3_t mins, const vec3_t maxs )
{
	int	low[3], high[3], c[3], i, sure;

	VectorCopy( mins, thing->mins );
	VectorCopy( maxs, thing->maxs );
	thing->count = 0;
	for( i = 0; i < 3; i++ )
	{
		low[i] = (int)floorf(( mins[i] - 8.0f ) / vis.head.size ) - vis.head.low[i];
		high[i] = (int)floorf(( maxs[i] + 8.0f ) / vis.head.size ) - vis.head.low[i];
		if( low[i] < 0 || high[i] >= vis.head.count[i] || high[i] - low[i] > 3 )
		{
			thing->count = -1;	// partly outside, or huge
			return;
		}
	}
	// at a wall it touches cubes on the other side. They count only if nothing is certain
	for( sure = 1; sure >= 0 && !thing->count; sure-- )
	for( c[2] = low[2]; c[2] <= high[2]; c[2]++ )
	{
		for( c[1] = low[1]; c[1] <= high[1]; c[1]++ )
		{
			for( c[0] = low[0]; c[0] <= high[0]; c[0]++ )
			{
				const int	cell = ( c[2] * vis.head.count[1] + c[1] ) * vis.head.count[0] + c[0];

				if( thing->count + ( sure ? 0 : vis.rooms[cell] ) > VIS_LISTED - VIS_ROOMS )
				{
					thing->count = -1;
					return;
				}
				thing->count += Vis_RoomsOfBox( cell, mins, maxs, sure, thing->places + thing->count );
			}
		}
	}
	if( !thing->count ) thing->count = -1;	// inside of a wall
}

qboolean MeshVis_BoxSeen( const byte *set, int number, const vec3_t mins, const vec3_t maxs )
{
	vis_thing_t	*thing;
	float		away = 0.0f;
	int		i;

	for( i = 0; i < 3; i++ )
	{
		const float	d = Q_max( 0.0f, Q_max( mins[i] - vis_eye[i], vis_eye[i] - maxs[i] ));

		away += d * d;
	}
	if( away < VIS_NEAR * VIS_NEAR ) return true;
	// fallen out of the world
	for( i = 0; i < 3; i++ )
		if( maxs[i] < vis.head.low[i] * vis.head.size - VIS_LOST || mins[i] > ( vis.head.low[i] + vis.head.count[i] ) * vis.head.size + VIS_LOST ) return false;
	if( number >= vis.numthings )
	{
		const int	more = number + 512;

		thing = realloc( vis.things, more * sizeof( vis_thing_t ));
		if( !thing ) return true;
		memset( thing + vis.numthings, 0, ( more - vis.numthings ) * sizeof( vis_thing_t ));
		vis.things = thing;
		vis.numthings = more;
	}
	thing = &vis.things[number];
	if( thing->count )
	{
		// what moves a little is still in the same rooms
		const float	most = vis_strict ? 0.0f : VIS_MOVED;

		for( i = 0; i < 3; i++ )
			if( fabsf( mins[i] - thing->mins[i] ) > most || fabsf( maxs[i] - thing->maxs[i] ) > most ) thing->count = 0;
	}
	if( !thing->count )
	{
		static double	spent;
		const double	began = framelog_on ? Sys_DoubleTime() : 0.0;

		Vis_FindThing( thing, mins, maxs );
		if( framelog_on && ( spent += Sys_DoubleTime() - began ) > 0.001 )
		{
			FrameLog_Note( spent, "where things are", "" );
			spent = 0.0;
		}
	}
	if( thing->count < 0 ) return true;
	for( i = 0; i < thing->count; i++ )
		if( FBitSet( set[thing->places[i] >> 3], 1 << ( thing->places[i] & 7 ))) return true;
	if( !vis_strict && set == vis_set && vis.known && ( host.framecount + number ) % VIS_ASK_FRAMES == 0 )
	{
		static uint	seed = 4711;
		vec3_t		at;

		for( i = 0; i < 3; i++ ) at[i] = mins[i] + ( maxs[i] - mins[i] ) * ( Vis_Random( &seed ) % 1024 ) / 1023.0f;
		if( Mesh_Line( vis.mesh, vis_eye, at ) >= 1.0f && Mesh_IsOpen( vis.mesh, at ))
		{
			Vis_Learn( vis_eye, at, thing );
			vis.known = false;		// the set is made again
			return true;
		}
	}
	return false;
}

static int Vis_CountRow( const byte *row )
{
	int	i, count = 0;

	for( i = 0; i < vis.head.numplaces; i++ ) count += FBitSet( row[i >> 3], 1 << ( i & 7 )) != 0;
	return count;
}

// which rooms the eyes are in, and how many each of them sees
void MeshVis_Explain( const vec3_t eye )
{
	const int	own = Vis_CellAt( eye );
	int	i, j, k, cell, rooms[VIS_ROOMS], before[8], cells = 0, count, own_rooms = 0;
	vec3_t	p;

	Con_Printf( "eyes at %.0f %.0f %.0f, %i of %i rooms seen\n", eye[0], eye[1], eye[2], Vis_CountRow( vis_set ), vis.head.numplaces );
	for( i = 0; i < 8; i++ )
	{
		for( k = 0; k < 3; k++ ) p[k] = eye[k] + ( FBitSet( i, 1 << k ) ? 24.0f : -24.0f );
		cell = Vis_CellAt( p );
		for( k = 0; k < cells && before[k] != cell; k++ );
		if( cell < 0 || k < cells ) continue;
		before[cells++] = cell;
		count = Vis_GatherRooms( cell, own, eye, rooms );
		for( j = 0; j < count; j++ )
		{
			const float	*at = vis.points[rooms[j] * VIS_SAMPLES].at;

			Con_Printf( "  %s cube %i, room %i of %i near %.0f %.0f %.0f sees %i\n", cell == own ? "own" : "next", cell, rooms[j] - vis.first[cell] + 1, vis.rooms[cell],
				at[0], at[1], at[2], Vis_CountRow( vis.rows + (size_t)rooms[j] * vis.rowbytes ));
			own_rooms++;
		}
	}
	if( own_rooms ) return;
	count = Vis_RoomsNear( eye, rooms );
	for( j = 0; j < count; j++ )
	{
		const float	*at = vis.points[rooms[j] * VIS_SAMPLES].at;

		Con_Printf( "  own cube has no room, near is %i at %.0f %.0f %.0f, %s, sees %i\n", rooms[j], at[0], at[1], at[2],
			Mesh_Line( vis.mesh, eye, at ) < 1.0f ? "hidden" : "clear", Vis_CountRow( vis.rows + (size_t)rooms[j] * vis.rowbytes ));
	}
}

// Why it is sent, for vis_why: "" if it is not
const char *MeshVis_Why( const byte *set, int number, const vec3_t mins, const vec3_t maxs )
{
	const vis_thing_t	*thing;
	float		away = 0.0f;
	int		i, low, high;

	for( i = 0; i < 3; i++ )
	{
		const float	d = Q_max( 0.0f, Q_max( mins[i] - vis_eye[i], vis_eye[i] - maxs[i] ));

		away += d * d;
	}
	if( away < VIS_NEAR * VIS_NEAR ) return "near";
	if( !MeshVis_BoxSeen( set, number, mins, maxs )) return "";
	thing = &vis.things[number];
	if( thing->count >= 0 ) return "seen";
	for( i = 0; i < 3; i++ )
	{
		low = (int)floorf(( mins[i] - 8.0f ) / vis.head.size ) - vis.head.low[i];
		high = (int)floorf(( maxs[i] + 8.0f ) / vis.head.size ) - vis.head.low[i];
		if( low < 0 || high >= vis.head.count[i] ) return "outside of the map";
		if( high - low > 3 ) return "huge";
	}
	return "in a wall or in too many rooms";
}

void MeshVis_Strict( qboolean strict )
{
	vis_strict = strict;
}

// ---- learning from the places of the player ----
static struct
{
	const vec3_t	*eyes;
	int		numeyes;
	const vis_target_t	*targets;
	int		numtargets;
	uint		seed;
	volatile LONG	found;
} vis_learn;

static DWORD WINAPI Vis_LearnWork( void *unused )
{
	byte	*set = malloc( vis.rowbytes );
	int	i, j, k;

	while( set && !vis.cancel && ( i = InterlockedIncrement( &vis.next ) - 1 ) < vis_learn.numeyes )
	{
		const float	*eye = vis_learn.eyes[i];
		uint		seed = ( vis_learn.seed + i ) * 2654435761u + 5;
		int		found = 0;

		memset( set, 0, vis.rowbytes );
		if( !Vis_Gather( eye, set )) continue;
		for( j = 0; j < vis_learn.numtargets; j++ )
		{
			const vis_target_t	*t = &vis_learn.targets[j];
			const vis_thing_t	*thing = &vis.things[t->number];

			for( k = 0; k < thing->count && !FBitSet( set[thing->places[k] >> 3], 1 << ( thing->places[k] & 7 )); k++ );
			if( thing->count <= 0 || k < thing->count || !t->count ) continue;
			for( k = 0; k < VIS_LEARN_LINES; k++ )
			{
				const float	*at = t->at[Vis_Random( &seed ) % t->count];

				if( Mesh_Line( vis.mesh, eye, at ) < 1.0f ) continue;
				Vis_Learn( eye, at, thing );
				found++;
				break;
			}
		}
		// somebody can stand there, too
		for( j = 0; j < VIS_LEARN_PLACES; j++ )
		{
			const float	*at = vis_learn.eyes[Vis_Random( &seed ) % vis_learn.numeyes];
			const int		cell = Vis_CellAt( at );
			int		rooms[VIS_ROOMS], count;

			if( cell < 0 || !vis.rooms[cell] ) continue;
			for( k = 0; k < vis.rooms[cell] && FBitSet( set[( vis.first[cell] + k ) >> 3], 1 << (( vis.first[cell] + k ) & 7 )); k++ );
			if( k == vis.rooms[cell] || Mesh_Line( vis.mesh, eye, at ) < 1.0f ) continue;
			count = Vis_RoomsAt( cell, at, rooms, VIS_ROOMS );
			for( k = 0; k < count && !FBitSet( set[rooms[k] >> 3], 1 << ( rooms[k] & 7 )); k++ );
			if( k < count ) continue;
			Vis_Learn( eye, at, NULL );
			found++;
		}
		InterlockedExchangeAdd( &vis_learn.found, found );
	}
	free( set );
	return 0;
}

// BoxSeen was asked for all targets before: it knows where they are
int MeshVis_Learn( const vec3_t *eyes, int numeyes, const vis_target_t *targets, int numtargets, uint seed )
{
	if( !vis.ready || numeyes <= 0 ) return 0;
	vis_learn.eyes = eyes;
	vis_learn.numeyes = numeyes;
	vis_learn.targets = targets;
	vis_learn.numtargets = numtargets;
	vis_learn.seed = seed;
	vis_learn.found = 0;
	Vis_Together( Vis_LearnWork );
	vis.known = vis_viewed = false;
	Vis_Save();
	return vis_learn.found;
}

// How often is something hidden that can be seen? Lines between any two places tell it
static void Vis_Test_f( void )
{
	const int	wanted = Cmd_Argc() > 1 ? Q_atoi( Cmd_Argv( 1 )) : 200000;
	uint		seed = 12345;
	int		i, k, lines = 0, clear = 0, missed = 0;
	double		seen = 0.0;
	vec3_t		mins, maxs;

	if( !MeshVis_Ready( ))
	{
		Con_Printf( "vis_test: %s\n", vis.thread ? "not ready yet" : "not a map from Blender" );
		return;
	}
	Mesh_Bounds( vis.mesh, mins, maxs );
	for( i = 0; i < wanted; i++ )
	{
		vec3_t	p[2];
		int	rooms[2][VIS_ROOMS], count[2], cell, a, b;

		for( k = 0; k < 6; k++ )
			p[k / 3][k % 3] = mins[k % 3] + ( maxs[k % 3] - mins[k % 3] ) * ( Vis_Random( &seed ) % 65536 ) / 65536.0f;
		for( k = 0; k < 2; k++ )
		{
			cell = Vis_CellAt( p[k] );
			count[k] = cell >= 0 && Mesh_IsOpen( vis.mesh, p[k] ) ? Vis_RoomsAt( cell, p[k], rooms[k], VIS_ROOMS ) : 0;
		}
		if( !count[0] || !count[1] ) continue;
		lines++;
		for( k = a = 0; a < count[0]; a++ )
			for( b = 0; b < count[1]; b++ )
				if( FBitSet( vis.rows[(size_t)rooms[0][a] * vis.rowbytes + ( rooms[1][b] >> 3 )], 1 << ( rooms[1][b] & 7 ))) k = 1;
		seen += k;
		if( Mesh_Line( vis.mesh, p[0], p[1] ) < 1.0f ) continue;
		clear++;
		missed += !k;
	}
	Con_Printf( "vis_test: %i lines, %.2f%% clear, %.2f%% count as seen, %.3f%% of the clear ones missed\n", lines,
		100.0 * clear / Q_max( lines, 1 ), 100.0 * seen / Q_max( lines, 1 ), 100.0 * missed / Q_max( clear, 1 ));
}

void MeshVis_Init( void )
{
	SV_VisCheckInit();
	Cmd_AddCommand( "vis_test", Vis_Test_f, "check what counts as seen in a map from Blender: [lines]" );
}
