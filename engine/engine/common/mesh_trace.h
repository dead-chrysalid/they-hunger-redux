/*
mesh_trace.h - collision with triangles
*/
#ifndef MESH_TRACE_H
#define MESH_TRACE_H

#include "com_model.h"
#include "pm_defs.h"

// flags of a triangle
#define MESH_SKY		BIT( 0 )
#define MESH_CLIP		BIT( 1 )	// stops things with a size, not points: as the CLIP texture does
#define MESH_FENCE		BIT( 2 )	// a card with holes, not the surface of something solid
#define MESH_BACKS		BIT( 30 )	// what to ignore: the back of every surface

struct mesh_s;
typedef struct mesh_s mesh_t;

mesh_t *Mesh_Build( poolhandle_t pool, const model_t *mod );

// A map that is edited: a mesh of parts, so that one can change without the others. first: relative to the model.
// Stop MeshVis before changing something
mesh_t *Mesh_BuildPart( poolhandle_t pool, const model_t *mod, int first, int numsurfaces );
void Mesh_Join( mesh_t *mesh, mesh_t *part );	// becomes its last part
qboolean Mesh_HasPart( const mesh_t *mesh, int part );
void Mesh_RebuildPart( mesh_t *mesh, int part, const model_t *mod, int first, int numsurfaces );
void Mesh_MovePart( mesh_t *mesh, int part, const vec3_t delta );
void Mesh_PartBounds( const mesh_t *mesh, int part, vec3_t mins, vec3_t maxs );

// let a hull use the triangles instead of its clipnodes. Its size is clip_mins and clip_maxs
void Mesh_SetHull( hull_t *hull, mesh_t *mesh );
mesh_t *Mesh_ForHull( const hull_t *hull );

// the same as PM_RecursiveHullCheck and PM_HullPointContents
void Mesh_HullTrace( const hull_t *hull, const vec3_t p1, const vec3_t p2, pmtrace_t *trace );
int Mesh_HullContents( const hull_t *hull, const vec3_t p );

// index of the first surface on the line, relative to the model, or -1
int Mesh_LineSurface( const mesh_t *mesh, const vec3_t p1, const vec3_t p2, float *fraction );

int Mesh_NumTriangles( const mesh_t *mesh );

// for mesh_vis.c, from any thread
float Mesh_Line( const mesh_t *mesh, const vec3_t p1, const vec3_t p2 );	// how far one can see, 0 to 1
qboolean Mesh_IsOpen( const mesh_t *mesh, const vec3_t p );
int Mesh_FrontsAround( const mesh_t *mesh, const vec3_t p );	// of 14 lines in all directions, how many end at the front of a surface
void Mesh_Bounds( const mesh_t *mesh, vec3_t mins, vec3_t maxs );
uint Mesh_Hash( const mesh_t *mesh );
int Mesh_TriangleBox( const mesh_t *mesh, int index, vec3_t mins, vec3_t maxs );	// its flags

#endif//MESH_TRACE_H
