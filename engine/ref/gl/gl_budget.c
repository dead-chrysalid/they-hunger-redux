/*
gl_budget.c - how many pieces of geometry a frame has

Each part of each moving thing is a piece of its own for the renderer, and there is room for 8192 of them (and for so many vertices and
indices). More than three quarters of that are not drawn: when a frame wants more, the pieces that look smallest from the eyes are left out,
from the next frame on. The hands, the player and the map always stay. In the one frame before that, the renderer leaves out what comes last.

"r_pieces" says what the pieces of the next frame belong to, "r_pieces_max" sets another limit, for tests. r_cpu_profile and frame_log have
the number, too.
*/
#include "gl_local.h"
#if XASH_RAYTRACING
#include "gl_budget.h"
#include "gl_wounds.h"
#include <math.h>
#include <stdlib.h>

#define KINDS		512
#define BUDGET_PART		0.75f	// of the room that the renderer has
#define BUDGET_HANDS	256	// pieces that only the hands, the player and the map may use

typedef struct
{
	char	name[48];
	int	pieces, objects;
	uint	vertices, entity;
} kind_t;

static kind_t	kinds[KINDS];
static int	numkinds;

// how large a piece looks: size through distance, in steps of a quarter of its double
#define STEPS	64

typedef struct
{
	uint	pieces, vertices, indices;
} load_t;

static struct
{
	load_t	wanted;		// by this frame
	load_t	steps[STEPS];	// of it: what may be left out, by the step of its look
	uint	kept;
	int	least;		// pieces below this step are left out
	int	calm;		// frames since then
	qboolean	sorting;		// the last frame wanted much
	RgGeometryCounts	max;
	double	said;
} budget;

static cvar_t	*r_pieces_max, *r_pieces_count;
static int	listing;		// 1: the next frame, 2: this one

void R_Pieces_f( void )
{
	listing = 1;
}

// the others are only drawn over the picture, see IsRasterized of the renderer
static qboolean Budget_IsTraced( const RgMeshPrimitiveInfo *piece )
{
	if( FBitSet( piece->flags, RG_MESH_PRIMITIVE_SKY )) return false;
	if( FBitSet( piece->flags, RG_MESH_PRIMITIVE_GLASS|RG_MESH_PRIMITIVE_WATER|RG_MESH_PRIMITIVE_ACID )) return true;
	return !FBitSet( piece->flags, RG_MESH_PRIMITIVE_TRANSLUCENT ) && ( piece->color >> 24 ) >= 0.98f * 255.0f;
}

static void Budget_List( const RgMeshInfo *mesh, const RgMeshPrimitiveInfo *piece )
{
	const char	*name = mesh->pMeshName ? mesh->pMeshName : "-";
	int		i;

	for( i = 0; i < numkinds && Q_strncmp( kinds[i].name, name, sizeof( kinds[i].name ) - 1 ); i++ );
	if( i == KINDS ) return;
	if( i == numkinds )
	{
		memset( &kinds[numkinds++], 0, sizeof( *kinds ));
		Q_strncpy( kinds[i].name, name, sizeof( kinds[i].name ));
	}
	kinds[i].pieces++;
	kinds[i].vertices += piece->vertexCount;
	if( !kinds[i].objects || kinds[i].entity != (uint)mesh->uniqueObjectID ) kinds[i].objects++;
	kinds[i].entity = (uint)mesh->uniqueObjectID;
}

static int Budget_More( const void *a, const void *b )
{
	return ((const kind_t *)b)->pieces - ((const kind_t *)a)->pieces;
}

static void Budget_Add( load_t *load, const RgMeshPrimitiveInfo *piece )
{
	load->pieces++;
	load->vertices += piece->vertexCount + 2;		// the renderer begins at a multiple of 3
	load->indices += piece->indexCount + 2;
}

static qboolean Budget_IsFull( const load_t *load, float part )
{
	return load->pieces > part * budget.max.geometriesMax || load->vertices > part * budget.max.verticesMax || load->indices > part * budget.max.indicesMax;
}

static int Budget_Step( const RgMeshInfo *mesh, const RgMeshPrimitiveInfo *piece )
{
	const uint	step = Q_max( piece->vertexCount / 16, 1 );
	vec3_t		mins, maxs, middle, at;
	uint		i;
	int		k;

	ClearBounds( mins, maxs );
	for( i = 0; i < piece->vertexCount; i += step ) AddPointToBounds( piece->pVertices[i].position, mins, maxs );
	VectorAverage( mins, maxs, middle );
	for( k = 0; k < 3; k++ )
		at[k] = DotProduct( mesh->transform.matrix[k], middle ) + mesh->transform.matrix[k][3];
	// 1/1024 of its distance: the first step
	k = (int)( 4.0f * log2f( 1024.0f * (float)( VectorDistance( mins, maxs ) + 0.1f ) / ( VectorDistance( at, RI.vieworg ) + 16.0f )));
	return bound( 0, k, STEPS - 1 );
}

qboolean R_BudgetPiece( const RgMeshInfo *mesh, const RgMeshPrimitiveInfo *piece )
{
	int	step;

	if( !Budget_IsTraced( piece )) return true;
	if( listing == 2 ) Budget_List( mesh, piece );
	Budget_Add( &budget.wanted, piece );
	if( !budget.max.geometriesMax || FBitSet( piece->flags, RG_MESH_PRIMITIVE_FIRST_PERSON|RG_MESH_PRIMITIVE_FIRST_PERSON_VIEWER ) ||
		( WORLDMODEL && mesh->pMeshName == WORLDMODEL->name ))
	{
		budget.kept++;
		return true;
	}
	if( budget.sorting )
	{
		step = Budget_Step( mesh, piece );
		Budget_Add( &budget.steps[step], piece );
		if( step < budget.least ) return false;
	}
	// the hands come last
	if( budget.kept >= budget.max.geometriesMax - BUDGET_HANDS ) return false;
	budget.kept++;
	return true;
}

static void Budget_Next( void )
{
	const load_t	wanted = budget.wanted;
	load_t		left = wanted;
	int		least = 0;

	if( budget.sorting )
		for( ; least < STEPS && Budget_IsFull( &left, BUDGET_PART ); least++ )
		{
			left.pieces -= budget.steps[least].pieces;
			left.vertices -= budget.steps[least].vertices;
			left.indices -= budget.steps[least].indices;
		}
	// more at once, but back only slowly: nothing should flicker
	if( least >= budget.least ) budget.calm = 0;
	if( least > budget.least ) budget.least = least;
	else if( least < budget.least && ++budget.calm > 10 )
	{
		budget.least--;
		budget.calm = 0;
	}
	budget.sorting = budget.least > 0 || Budget_IsFull( &wanted, BUDGET_PART * 0.9f );
	if( wanted.pieces > budget.kept && gEngfuncs.pfnTime() > budget.said )
	{
		budget.said = gEngfuncs.pfnTime() + 10.0;
		gEngfuncs.Con_Printf( "Much to draw: %u pieces of geometry, the %u that look smallest are left out (r_pieces)\n", wanted.pieces, wanted.pieces - budget.kept );
	}
	r_pieces_count->value = (float)budget.kept;
	R_ProfCount( PROFC_PIECES, budget.kept );
	R_ProfCount( PROFC_PIECESLEFTOUT, wanted.pieces - budget.kept );
	R_ProfCount( PROFC_PIECEVERTS, wanted.vertices );
	memset( &budget.wanted, 0, sizeof( budget.wanted ));
	memset( budget.steps, 0, sizeof( budget.steps ));
	budget.kept = 0;
}

void R_BudgetFrame( void )
{
	RgGeometryCounts	c = { 0 };
	int		i;

	if( !r_pieces_max )
	{
		r_pieces_max = gEngfuncs.Cvar_Get( "r_pieces_max", "0", 0, "as if there was room for only so many pieces of geometry, for tests" );
		r_pieces_count = gEngfuncs.Cvar_Get( "r_pieces_count", "0", FCVAR_READ_ONLY, "pieces of geometry in the last frame" );
	}
	if( rgUtilGetGeometryCounts( rg_instance, &c ) != RG_RESULT_SUCCESS ) return;
	budget.max = c;
	if( r_pieces_max->value > BUDGET_HANDS ) budget.max.geometriesMax = Q_min( budget.max.geometriesMax, (uint)r_pieces_max->value );
	Budget_Next();
	if( listing == 2 )
	{
		qsort( kinds, numkinds, sizeof( *kinds ), Budget_More );
		gEngfuncs.Con_Printf( "PIECES %u of %u, map %u of %u, vertices %u of %u, indices %u of %u, the renderer left out %u\n", c.geometries, c.geometriesMax,
			c.mapGeometries, c.mapGeometriesMax, c.vertices, c.verticesMax, c.indices, c.indicesMax, c.leftOut );
		for( i = 0; i < Q_min( numkinds, 40 ); i++ )
			gEngfuncs.Con_Printf( "PIECES %5i of %3i x %s, %u vertices\n", kinds[i].pieces, kinds[i].objects, kinds[i].name, kinds[i].vertices );
		listing = 0;
	}
	if( listing == 1 )
	{
		listing = 2;
		numkinds = 0;
	}
}
#endif
