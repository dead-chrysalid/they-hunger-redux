/*
mesh_vis.h - what can be seen from where in a map from Blender
*/
#pragma once
#ifndef MESH_VIS_H
#define MESH_VIS_H

struct mesh_s;

// Works it out in the background, or takes what was saved next to the map
void MeshVis_Start( const struct mesh_s *mesh, const char *map );
// Before the triangles are freed
void MeshVis_Stop( void );
qboolean MeshVis_Ready( void );
// The places that can be seen from around a point. NULL: not known, everything counts as seen
byte *MeshVis_Seen( const vec3_t org, qboolean merge );
// number: of the entity, to remember where it is
qboolean MeshVis_Meanwhile( const vec3_t mins, const vec3_t maxs );
qboolean MeshVis_IsSet( const byte *set );
void MeshVis_Explain( const vec3_t eye );
const char *MeshVis_Why( const byte *set, int number, const vec3_t mins, const vec3_t maxs );
qboolean MeshVis_BoxSeen( const byte *set, int number, const vec3_t mins, const vec3_t maxs );
// Points of an object, for learning
#define VIS_SET_BYTES	1024	// at most
#define VIS_TARGET_POINTS	96
typedef struct
{
	int	number;		// of the entity
	int	count;
	vec3_t	at[VIS_TARGET_POINTS];
} vis_target_t;
// Looks from all these places at all these objects, adds what counted as hidden, and saves it. Returns how often that was
int MeshVis_Learn( const vec3_t *eyes, int numeyes, const vis_target_t *targets, int numtargets, uint seed );
// Only what the file says, without looking again in the game: for tests
void MeshVis_Strict( qboolean strict );
// Can a lamp there light anything that is seen from the eye?
qboolean MeshVis_LightMatters( const vec3_t eye, const vec3_t light );
void MeshVis_Init( void );
void SV_VisCheckInit( void );	// sv_vischeck.c
void SV_VisCheckFrame( void );

#endif
