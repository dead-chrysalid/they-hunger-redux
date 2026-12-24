/*
gl_still.h - models that did not change since the last frame, see gl_still.c
*/
#pragma once
#ifndef GL_STILL_H
#define GL_STILL_H

// The corners of a mesh of a model, each one once, and its triangles. The same in every frame
typedef struct
{
	const short	*commands;
	qboolean		single;
	int		numcorners, numindices;
	short		( *corners )[4];	// vertex, normal, s, t
	uint32_t		*indices;
} still_layout_t;

// single: corners that are the same share one vertex. NULL: no memory
const still_layout_t *R_StillLayout( const short *commands, qboolean single );

typedef enum { STILL_NOT, STILL_RECORD, STILL_SHOW } still_state_t;

uint64_t R_StillHash( uint64_t hash, const void *data, size_t size );
// key: of everything that the vertices depend on. Then either Record or Draw for each mesh, and End
still_state_t R_StillBegin( int entity, const void *submodel, uint64_t key );
void R_StillRecord( int mesh, const RgPrimitiveVertex *vertices, uint32_t numvertices, const uint32_t *indices, uint32_t numindices, const RgFloat2D *layer1 );
qboolean R_StillIsWound( int mesh );
void R_StillDraw( int mesh );
void R_StillEnd( void );
void R_StillForget( void );

#endif
