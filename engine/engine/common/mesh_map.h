/*
mesh_map.h - maps made in Blender, and by the map editor
*/
#ifndef MESH_MAP_H
#define MESH_MAP_H

#include "bspfile.h"
#include "com_model.h"

// The map maps/<name>.bsp can also be maps/<name>/world.glb, or maps/<name>/source/map.json (mesh_edit.h). It is turned into
// the format of a BSP2 file when it is loaded, so everything that reads maps works with it. These two take the place of the
// FS_ functions for any file.
byte *Map_LoadFile( const char *path, fs_offset_t *length, qboolean gamedironly );
int Map_FileTime( const char *path, qboolean gamedironly );
qboolean Map_IsMesh( const char *path );	// is this map a .glb?

// extra lump: one of these per texture, then the pictures
typedef struct dmappicture_s
{
	int	offset;		// in the lump
	int	size;		// 0: only a color
	byte	color[4];
	char	extension[4];
	// joined maps: a material "name@label" is the texture "name" for the game. Only the renderer knows the label, so that
	// the same texture can have other settings in one part of the map
	char	label[16];
} dmappicture_t;

#define MAP_MAX_ZONES	64
#define MAP_MAX_SLOTS	256	// things in a map that are entities, see mesh_edit.c
// candela to the fourth number of _light: 4 pi lumen, and 100000 lumen are 255
#define MAP_LAMP_SCALE	( 4.0f * M_PI_F * 255.0f / 100000.0f )

// An area of the map: usually what one original map was. Its faces follow each other in the world
typedef struct
{
	char	name[32];
	int	firstface, numfaces;
} map_zone_t;

// An object of the file: what the editor can take hold of. One without a name is not in the list
typedef struct
{
	char	name[64];
	char	classname[32];	// empty: a part of the walls
	int	zone;		// or -1
	int	firstface, numfaces;	// of the world, or of its model. 0: it has no shape of its own
	int	model;		// or 0
	int	owner;		// a lamp that hangs on another object: that one, or -1
	vec3_t	origin;		// in the world
	vec3_t	angles;
	vec3_t	mins, maxs;		// around its faces, in the world
} map_object_t;

// what the faces and models of the last map are
typedef struct
{
	map_zone_t	zones[MAP_MAX_ZONES];
	int		numzones;
	int		firstspare, numspare;	// faces that nothing uses yet, for the editor. The last ones of the world
	int		firstwater, numwater;	// for volumes of water: these are not in the world
	int		firstmodel, nummodels;	// models without faces, for that water
	int		firstprop, numprop;		// faces of the world for things that are placed
	int		firstpart, numpart;		// the same for entities: these are not in the world
	int		firstslot;		// their models, MAP_MAX_SLOTS
	const map_object_t	*objects;
	int		numobjects;
	const byte	*bsp;			// the file, for the pictures
} map_layout_t;

void Map_Forget( void );	// read the files again
const map_layout_t *Map_Layout( const char *path );	// NULL: not a .glb, or not loaded

void Map_Point( const float in[3], vec3_t out );	// from glTF to the game
int Map_ToolFlags( const char *material );	// TEX_ of clip, null and such

// The plane and the texture mapping of a triangle. size: of the picture. False if it has no area
qboolean Map_FacePlane( const vec3_t v[3], const float uv[3][2], const double size[2], dplane_t *plane, float vecs[2][4] );

// mesh_export.c: writes what is in memory. numfaces: how many of the spare ones are used. numvolumes: of the models for water
qboolean Map_WriteGlb( const char *path, const model_t *world, const map_layout_t *layout, int numfaces, int numvolumes );
// a .glb of only these faces, turned by quarters. Returns the file, for Z_Free
byte *Map_MakeGlb( const model_t *world, const map_layout_t *layout, const int *faces, int count, const vec3_t origin, int quarters, size_t *size );

#endif//MESH_MAP_H
