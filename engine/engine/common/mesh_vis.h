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
qboolean MeshVis_BoxSeen( const byte *set, int number, const vec3_t mins, const vec3_t maxs );
// Can a lamp there light anything that is seen from the eye?
qboolean MeshVis_LightMatters( const vec3_t eye, const vec3_t light );
void MeshVis_Init( void );
void SV_VisCheckInit( void );	// sv_vischeck.c
void SV_VisCheckFrame( void );

#endif
