/*
gl_budget.c - how many pieces of geometry a frame has

Each part of each moving thing is a piece of its own for the renderer, and there is room for 8192 of them. "r_pieces" says what the pieces
of the next frame belong to.
*/
#include "gl_local.h"
#if XASH_RAYTRACING
#include "gl_budget.h"
#include <stdlib.h>

#define KINDS	512

typedef struct
{
	char	name[48];
	int	pieces, objects;
	uint	vertices, entity;
} kind_t;

static kind_t	kinds[KINDS];
static int	numkinds;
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

qboolean R_BudgetPiece( const RgMeshInfo *mesh, const RgMeshPrimitiveInfo *piece )
{
	if( listing == 2 && Budget_IsTraced( piece )) Budget_List( mesh, piece );
	return true;
}

void R_BudgetFrame( void )
{
	RgGeometryCounts	c = { 0 };
	int		i;

	if( rgUtilGetGeometryCounts( rg_instance, &c ) != RG_RESULT_SUCCESS ) return;
	if( listing == 2 )
	{
		qsort( kinds, numkinds, sizeof( *kinds ), Budget_More );
		gEngfuncs.Con_Printf( "PIECES %u of %u, map %u of %u, vertices %u of %u, indices %u of %u, left out %u\n", c.geometries, c.geometriesMax,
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
