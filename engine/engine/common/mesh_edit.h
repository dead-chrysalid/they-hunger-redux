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

// an object of the file that somebody has moved, turned or removed. Everything is in units of its zone
typedef struct
{
	char	object[64];
	char	zone[32];
	vec3_t	place;		// its middle in the file. For tools/map_edits.py, which finds it again when the map was built anew
	vec3_t	pivot;		// what it turns around: its middle when it was taken
	vec3_t	shift;
	vec3_t	turn;		// pitch, yaw, roll
	qboolean	gone;
} edit_move_t;

// for mesh_map.c, which makes the map
const edit_move_t *MapEdit_Move( const char *object, const char *zone );	// NULL: it is where the file has it
void MapEdit_MovePoint( const edit_move_t *move, const vec3_t offset, vec3_t point );	// offset: of the zone
void MapEdit_MoveDirection( const edit_move_t *move, vec3_t direction );
void MapEdit_MoveAngles( const edit_move_t *move, vec3_t angles );	// of an entity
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
void SV_EditSetObject( struct edict_s *ent, int object );	// numbers of map_layout_t.objects
void SV_EditObject( int object, const vec3_t delta, const float *angles, qboolean gone );	// angles: NULL if it does not turn
// which entity is which object, kept with a saved game

qboolean MapEdit_ObjectName( int object, const char **name, const char **zone, vec3_t origin, vec3_t angles );	// false: there are no more
qboolean MapEdit_ObjectGone( int object );
qboolean MapEdit_ZoneName( int zone, const char **name );
void MapEdit_Detach( void );	// what was known of the map is about to be freed
int SV_EditPick( const vec3_t start, const vec3_t end, float *fraction );	// the first one that has a model or is an item, or -1
qboolean SV_EditObjectBox( int object, vec3_t mins, vec3_t maxs );
void SV_EditProp( int slot, int model, const char *entity );	// takes the place of what was there. NULL: remove it
// the first thing with a model from the map on this line: the number of the model, or 0. zone: may be empty
int SV_EditTrace( const vec3_t start, const vec3_t end, float *fraction, vec3_t normal, vec3_t origin, char *zone, size_t size );

#endif//MESH_EDIT_H
