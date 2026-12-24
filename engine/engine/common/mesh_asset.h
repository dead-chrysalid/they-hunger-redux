/*
mesh_asset.h - the library of things that the map editor can place. See docs/map-editor.md

One thing is assets/<category>/<name>.glb with its shape, .json with what it is, and .png with a picture. Its front looks
to +X, and its origin is in the middle at the bottom.
*/
#ifndef MESH_ASSET_H
#define MESH_ASSET_H

#include "com_model.h"
#include "mesh_shape.h"

#define ASSET_MAX_LIGHTS	4
#define ASSET_MAX_FACES	4096
#define ASSET_PICTURE	96	// pixels
#define ASSET_COLUMNS	24	// pictures next to each other in the large one

enum { ASSET_FLOOR, ASSET_WALL, ASSET_CEILING };

typedef struct
{
	vec3_t	at, forward;
	float	color[3];		// 0 to 255
	float	strength;		// fourth number of _light
	float	radius;
	float	cones[2];		// degrees. 0: shines to all sides
	int	style;
} asset_light_t;

typedef struct
{
	char		name[16];
	char		extension[4];
	const byte	*bytes;		// the picture, or NULL
	int		size;
	byte		color[4];
	int		width, height;
	int		flags;		// TEX_
	int		number;		// in the map that runs, or -1
} asset_texture_t;

typedef struct
{
	char		name[64];		// category/name
	char		classname[32];	// "world": it becomes a part of the walls
	char		model[64];	// a .mdl that the entity has
	char		keys[256];	// key=value;key=value
	int		on;
	qboolean		solid;
	qboolean		own;		// somebody added it: its textures may have the name of others
	qboolean		gone;		// the files were deleted
	vec3_t		pivot;		// what it turns around
	asset_light_t	lights[ASSET_MAX_LIGHTS];
	int		numlights;
	vec3_t		mins, maxs;
	int		cell;		// of its picture, or -1

	// from the .glb, when it is needed
	shape_face_t	*faces;		// their textures are numbers in this list
	int		numfaces;
	asset_texture_t	*textures;
	int		numtextures;
	byte		*file;
	qboolean		failed;
} asset_t;

void Asset_Scan( void );		// looks what is there. Needed for the window, not for playing
int Asset_Count( void );
asset_t *Asset_Get( int index );
int Asset_Find( const char *name );	// -1: there is none
qboolean Asset_Load( asset_t *a );	// its shape
void Asset_NewMap( void );		// numbers of textures are not valid any more
qboolean Asset_IsWorld( const asset_t *a );
const char *Asset_Key( const char *keys, const char *key );	// NULL: it is not there
void Asset_SetKey( char *keys, size_t size, const char *key, const char *value );	// empty value: remove it
const byte *Asset_Pictures( int *width, int *height, int *serial );

// what lies in assets/import
int Asset_NumImports( void );
const char *Asset_ImportName( int index );

// A new thing from a .glb. like: what it is, or NULL if the file says so. Returns its number, or -1 after a message in "problem"
int Asset_Make( const char *name, const byte *glb, size_t size, const asset_t *like, int on, const char **problem );
int Asset_Import( const char *file, const char *name, int on, const char **problem );

#endif//MESH_ASSET_H
