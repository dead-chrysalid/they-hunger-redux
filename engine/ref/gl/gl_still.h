/*
gl_still.h - models that did not change since the last frame, see gl_still.c
*/
#pragma once
#ifndef GL_STILL_H
#define GL_STILL_H

typedef enum { STILL_NOT, STILL_RECORD, STILL_SHOW } still_state_t;

uint64_t R_StillHash( uint64_t hash, const void *data, size_t size );
// key: of everything that the vertices depend on. Then either Record or Draw for each mesh, and End
still_state_t R_StillBegin( int entity, const void *submodel, uint64_t key );
void R_StillRecord( int mesh, const RgPrimitiveVertex *vertices, uint32_t numvertices, const uint32_t *indices, uint32_t numindices, const RgFloat2D *layer1 );
void R_StillDraw( int mesh, qboolean *wound );
void R_StillEnd( void );
void R_StillForget( void );

#endif
