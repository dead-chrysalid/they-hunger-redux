/*
gl_still.c - models that did not change since the last frame

A corpse at rest, a box or a weapon on the ground: bones, light and wounds are the same in every frame, but all vertices were turned, lit
and put together again each time. Here the finished ones are kept and handed to the renderer again. R_StudioDrawPoints makes a number out of
everything that they depend on; if it is another one, the model is drawn as ever.
*/
#include "gl_local.h"
#if XASH_RAYTRACING
#include "gl_still.h"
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
}

still_state_t R_StillBegin( int entity, const void *submodel, uint64_t key )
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
			if( s->numparts < 0 || still_bytes > STILL_BYTES ) return STILL_NOT;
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

void R_StillRecord( int mesh, const RgPrimitiveVertex *vertices, uint32_t numvertices, const uint32_t *indices, uint32_t numindices, const RgFloat2D *layer1 )
{
	const size_t	size = numvertices * ( sizeof( *vertices ) + ( layer1 ? sizeof( *layer1 ) : 0 )) + numindices * sizeof( *indices );
	still_part_t	*part;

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
	if( layer1 ) memcpy( part->layer1, layer1, numvertices * sizeof( *layer1 ));
}

// all parts of a mesh of the model, with the state that is set now
void R_StillDraw( int mesh, qboolean *wound )
{
	int	i;

	if( !still_now || !still_now->ready ) return;
	for( i = 0; i < still_now->numparts; i++ )
	{
		const still_part_t	*part = &still_now->parts[i];

		if( part->mesh != mesh ) continue;
		*wound = part->layer1 != NULL;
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
