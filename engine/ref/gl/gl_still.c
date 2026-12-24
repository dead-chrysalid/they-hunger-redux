/*
gl_still.c - models that did not change since the last frame, and what never changes about the others

A corpse at rest, a box or a weapon on the ground: bones, light and wounds are the same in every frame, but all vertices were turned, lit
and put together again each time. Here the finished ones are kept and handed to the renderer again. R_StudioDrawPoints makes a number out of
everything that they depend on; if it is another one, the model is drawn as ever.
*/
#include "gl_local.h"
#if XASH_RAYTRACING
#include "gl_still.h"
void RT_ImScratchTriangles( const RgPrimitiveVertex *v, uint32_t vertexCount, const uint32_t *indices, uint32_t indexCount, const RgFloat2D *layer1 );
#include <stdlib.h>

#define STILL_SETS		512
#define STILL_WAYS		4
#define STILL_BYTES		( 96 << 20 )	// of vertices, at most
#define STILL_MESHES	32

typedef struct
{
	int		mesh;
	uint32_t		numvertices, numindices;
	RgPrimitiveVertex	*vertices;
	uint32_t		*indices;
	RgFloat2D		*layer1;		// wounds
} still_part_t;

typedef struct
{
	int		entity;
	const void	*submodel;
	uint64_t		key;
	int		frame;		// drawn for the last time
	qboolean		ready;
	int		numparts;
	size_t		bytes;
	still_part_t	*parts;
} still_t;

static still_t	still_all[STILL_SETS][STILL_WAYS];
static size_t	still_bytes;
static still_t	*still_now;	// is recorded or shown
static cvar_t	*r_still;

// ---- the triangles of the meshes ----
#define LAYOUTS		8192
static still_layout_t	still_layouts[LAYOUTS];
static int		still_numlayouts;

static void Still_ForgetLayouts( void )
{
	int	i;

	for( i = 0; still_numlayouts > 0 && i < LAYOUTS; i++ )
	{
		free( still_layouts[i].corners );
		free( still_layouts[i].indices );
	}
	if( still_numlayouts > 0 ) memset( still_layouts, 0, sizeof( still_layouts ));
	still_numlayouts = 0;
}

static qboolean Still_BuildLayout( still_layout_t *l, const short *commands, qboolean single )
{
	const short	*cmd = commands;
	int		*table = NULL, *next = NULL, i, k, total = 0, triangles = 0, buckets = 1;

	while(( i = *cmd++ ))
	{
		i = abs( i );
		total += i;
		triangles += Q_max( i - 2, 0 );
		cmd += i * 4;
	}
	while( buckets < total ) buckets <<= 1;
	l->corners = malloc( Q_max( total, 1 ) * sizeof( *l->corners ));
	l->indices = malloc( Q_max( triangles, 1 ) * 3 * sizeof( *l->indices ));
	table = malloc( buckets * sizeof( int ));
	next = malloc( Q_max( total, 1 ) * sizeof( int ));
	l->numcorners = l->numindices = 0;
	if( l->corners && l->indices && table && next )
	{
		memset( table, -1, buckets * sizeof( int ));
		cmd = commands;
		while(( i = *cmd++ ))
		{
			const qboolean	fan = i < 0;
			uint32_t		first = 0, before = 0, last = 0;

			i = abs( i );
			for( k = 0; k < i; k++, cmd += 4 )
			{
				const uint	bucket = (( (unsigned short)cmd[0] * 73856093u ) ^ ( (unsigned short)cmd[1] * 19349663u ) ^ ( (unsigned short)cmd[2] * 83492791u ) ^ ( (unsigned short)cmd[3] * 2654435761u )) >> 7 & ( buckets - 1 );
				int		c = -1;

				if( single ) for( c = table[bucket]; c >= 0 && memcmp( l->corners[c], cmd, sizeof( *l->corners )); c = next[c] );
				if( c < 0 )
				{
					c = l->numcorners++;
					memcpy( l->corners[c], cmd, sizeof( *l->corners ));
					next[c] = table[bucket];
					table[bucket] = c;
				}
				if( k == 0 ) first = c;
				if( k >= 2 )
				{
					// RTGL1's counter-clockwise strip / fan conversion
					uint32_t	*t = &l->indices[l->numindices];

					if( fan ) t[0] = first, t[1] = c, t[2] = last;
					else if( k & 1 ) t[0] = last, t[1] = c, t[2] = before;
					else t[0] = c, t[1] = last, t[2] = before;
					l->numindices += 3;
				}
				before = last;
				last = c;
			}
		}
	}
	else i = -1;
	free( table );
	free( next );
	if( i == 0 ) return true;
	free( l->corners );
	free( l->indices );
	memset( l, 0, sizeof( *l ));
	return false;
}

const still_layout_t *R_StillLayout( const short *commands, qboolean single )
{
	uint	at = (uint)(((size_t)commands >> 1 ) * 2654435761u ) >> 19;

	if( still_numlayouts > LAYOUTS / 2 ) Still_ForgetLayouts();
	for( ; still_layouts[at].commands; at = ( at + 1 ) & ( LAYOUTS - 1 ))
		if( still_layouts[at].commands == commands && still_layouts[at].single == single ) return &still_layouts[at];
	if( !Still_BuildLayout( &still_layouts[at], commands, single )) return NULL;
	still_layouts[at].commands = commands;
	still_layouts[at].single = single;
	still_numlayouts++;
	return &still_layouts[at];
}

// ---- models at rest ----
uint64_t R_StillHash( uint64_t hash, const void *data, size_t size )
{
	const byte	*p = data;

	for( ; size >= 8; size -= 8, p += 8 )
	{
		uint64_t	v;

		memcpy( &v, p, 8 );
		hash = ( hash ^ v ) * 0x9E3779B97F4A7C15ull;
		hash ^= hash >> 29;
	}
	for( ; size; size--, p++ ) hash = ( hash ^ *p ) * 0x100000001B3ull;
	return hash;
}

static void Still_Free( still_t *s )
{
	int	i;

	for( i = 0; i < s->numparts; i++ ) free( s->parts[i].vertices );	// one piece of memory for all
	free( s->parts );
	still_bytes -= s->bytes;
	s->parts = NULL;
	s->numparts = 0;
	s->bytes = 0;
	s->ready = false;
}

void R_StillForget( void )
{
	int	i;

	for( i = 0; i < STILL_SETS * STILL_WAYS; i++ ) Still_Free( &still_all[0][i] );
	memset( still_all, 0, sizeof( still_all ));
	still_now = NULL;
	Still_ForgetLayouts();
}

// r_studio_still 2: once a second, which models had to be made again
static void Still_Say( still_state_t state )
{
	static int	count[3], frames, frame;
	static double	next;
	static char	names[1024];

	if( frame != tr.realframecount ) frames++, frame = tr.realframecount;
	count[state]++;
	if( state != STILL_SHOW && Q_strlen( names ) < sizeof( names ) - 100 )
		Q_strncat( names, va( "%i %s, ", RI.currententity->index, RI.currentmodel->name ), sizeof( names ));
	if( gpGlobals->time < next && next < gpGlobals->time + 2.0 ) return;
	next = gpGlobals->time + 1.0;
	gEngfuncs.Con_Printf( "still: %.1f new, %.1f kept, %.1f shown in a frame, %i MB, %i layouts. New: %s\n", (float)count[0] / frames, (float)count[1] / frames,
		(float)count[2] / frames, (int)( still_bytes >> 20 ), still_numlayouts, names );
	memset( count, 0, sizeof( count ));
	names[0] = 0;
	frames = 0;
}

static still_state_t Still_Find( int entity, const void *submodel, uint64_t key )
{
	const uint	set = (uint)((( (uint64_t)(size_t)submodel >> 4 ) * 31u + entity ) * 2654435761u ) >> 23;
	still_t		*s = NULL, *oldest;
	int		i;

	still_now = NULL;
	if( !r_still ) r_still = gEngfuncs.Cvar_Get( "r_studio_still", "1", 0, "Keep the vertices of models that do not move" );
	if( !r_still->value || entity <= 0 ) return STILL_NOT;
	oldest = &still_all[set][0];
	for( i = 0; i < STILL_WAYS && !s; i++ )
	{
		still_t	*other = &still_all[set][i];

		if( other->entity == entity && other->submodel == submodel ) s = other;
		else if( other->frame < oldest->frame ) oldest = other;
	}
	if( s && s->key == key )
	{
		s->frame = tr.realframecount;
		if( !s->ready )
		{
			if( still_bytes > STILL_BYTES ) return STILL_NOT;
			Still_Free( s );
			s->parts = calloc( STILL_MESHES, sizeof( *s->parts ));
			if( !s->parts ) return STILL_NOT;
			still_now = s;
			return STILL_RECORD;	// the second time in a row
		}
		still_now = s;
		return STILL_SHOW;
	}
	if( !s ) s = oldest;
	Still_Free( s );
	s->entity = entity;
	s->submodel = submodel;
	s->key = key;
	s->frame = tr.realframecount;
	return STILL_NOT;
}

still_state_t R_StillBegin( int entity, const void *submodel, uint64_t key )
{
	const still_state_t	state = key ? Still_Find( entity, submodel, key ) : STILL_NOT;

	if( r_still && r_still->value == 2.0f ) Still_Say( state );
	return state;
}

void R_StillRecord( int mesh, const RgPrimitiveVertex *vertices, uint32_t numvertices, const uint32_t *indices, uint32_t numindices, const RgFloat2D *layer1 )
{
	const size_t	size = numvertices * ( sizeof( *vertices ) + ( layer1 ? sizeof( *layer1 ) : 0 )) + numindices * sizeof( *indices );
	still_part_t	*part;
	uint32_t		i, k, buckets, *table;

	if( !still_now || still_now->ready ) return;
	if( still_now->numparts >= STILL_MESHES )
	{
		Still_Free( still_now );
		still_now = NULL;
		return;
	}
	part = &still_now->parts[still_now->numparts];
	part->vertices = malloc( size );
	if( !part->vertices )
	{
		Still_Free( still_now );
		still_now = NULL;
		return;
	}
	still_now->numparts++;
	still_now->bytes += size;
	still_bytes += size;
	part->mesh = mesh;
	part->numvertices = numvertices;
	part->numindices = numindices;
	memcpy( part->vertices, vertices, numvertices * sizeof( *vertices ));
	part->indices = (uint32_t *)( part->vertices + numvertices );
	memcpy( part->indices, indices, numindices * sizeof( *indices ));
	part->layer1 = layer1 ? (RgFloat2D *)( part->indices + numindices ) : NULL;
	if( !layer1 ) return;
	memcpy( part->layer1, layer1, numvertices * sizeof( *layer1 ));

	// a mesh with wounds comes as single triangles: those that are the same become one vertex
	if( !RT_CVAR_TO_BOOL( rt_norms_studio )) return;
	for( buckets = 64; buckets < numvertices * 2; buckets <<= 1 );
	table = calloc( buckets + numvertices, sizeof( *table ));
	if( !table ) return;
	for( i = k = 0; i < numvertices; i++ )
	{
		uint32_t	at = (uint32_t)( R_StillHash( R_StillHash( 1, &vertices[i], sizeof( *vertices )), &layer1[i], sizeof( *layer1 )) >> 20 ) & ( buckets - 1 );

		for( ; table[at]; at = ( at + 1 ) & ( buckets - 1 ))
			if( !memcmp( &part->vertices[table[at] - 1], &vertices[i], sizeof( *vertices )) && !memcmp( &part->layer1[table[at] - 1], &layer1[i], sizeof( *layer1 ))) break;
		if( !table[at] )
		{
			part->vertices[k] = vertices[i];
			part->layer1[k] = layer1[i];
			table[at] = ++k;
		}
		table[buckets + i] = table[at] - 1;
	}
	for( i = 0; i < numindices; i++ ) part->indices[i] = table[buckets + indices[i]];
	part->numvertices = k;
	free( table );
}

qboolean R_StillIsWound( int mesh )
{
	int	i;

	for( i = 0; still_now && i < still_now->numparts; i++ )
		if( still_now->parts[i].mesh == mesh ) return still_now->parts[i].layer1 != NULL;
	return false;
}

// all parts of a mesh of the model, with the state that is set now
void R_StillDraw( int mesh )
{
	int	i;

	if( !still_now || !still_now->ready ) return;
	for( i = 0; i < still_now->numparts; i++ )
	{
		const still_part_t	*part = &still_now->parts[i];

		if( part->mesh != mesh ) continue;
		if( part->layer1 ) RT_ImScratchTriangles( part->vertices, part->numvertices, part->indices, part->numindices, part->layer1 );
		else RT_DrawReady( part->vertices, part->numvertices, part->indices, part->numindices );
	}
}

void R_StillEnd( void )
{
	if( still_now ) still_now->ready = true;
	still_now = NULL;
}
#endif
