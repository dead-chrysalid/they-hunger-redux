/*
mesh_edit.h - changing a map while the game runs. See docs/map-editor.md

What is edited is maps/<name>/source/map.json: which .glb files the map is made of, where their areas are, tunnels between
them, and closed holes. The files themselves stay as they are.
*/
#ifndef MESH_EDIT_H
#define MESH_EDIT_H

#include "com_model.h"
#include "map_edit.h"

struct mesh_s;

typedef struct
{
	char	name[32];
	char	file[64];		// in the folder source
	char	root[32];		// the zone of the file, or everything in it
	vec3_t	offset;
} edit_zone_t;

// for mesh_map.c, which makes the map
qboolean MapEdit_Load( const char *map );
int MapEdit_NumZones( void );
const edit_zone_t *MapEdit_Zone( int index );
int MapEdit_NumVolumes( void );
const char *MapEdit_VolumeEntity( int index, int model );	// water of the tunnels

int MapEdit_NumProps( void );				// things that are placed
const char *MapEdit_PropEntity( int index, int firstslot );	// NULL: it is a part of the walls
int MapEdit_PropFaces( int index, int *first, int *zone, const char **name );	// 0: it is an entity
const char *MapEdit_PropLights( qboolean preview );	// their lamps, as text of entities
struct dmappicture_s;
const struct dmappicture_s *MapEdit_Picture( int texture, const byte **bytes );	// NULL: it is from the file of the map

// for mod_bmodel.c. Attach puts in what is not in the files
void MapEdit_Attach( model_t *world );
struct mesh_s *MapEdit_BuildCollision( model_t *world );

const map_edit_state_t *MapEdit_State( void );
void MapEdit_Init( void );

// sv_edit.c: the entities in the running game
void SV_EditSetZone( struct edict_s *ent, const char *zone );
void SV_EditMoveZone( const char *zone, const vec3_t mins, const vec3_t maxs, const vec3_t delta );
void SV_EditGo( const vec3_t origin, const float *lookat );	// the player
void SV_EditWater( int model, const char *entity );	// NULL: remove it
void SV_EditSetProp( struct edict_s *ent, int slot );
void SV_EditProp( int slot, int model, const char *entity );	// takes the place of what was there. NULL: remove it
// the first thing with a model from the map on this line: the number of the model, or 0. zone: may be empty
int SV_EditTrace( const vec3_t start, const vec3_t end, float *fraction, vec3_t normal, vec3_t origin, char *zone, size_t size );

#endif//MESH_EDIT_H
