/*
mesh_map.h - maps made in Blender
*/
#ifndef MESH_MAP_H
#define MESH_MAP_H

#include "bspfile.h"

// The map maps/<name>.bsp can also be maps/<name>/world.glb. It is turned into the format of a BSP2 file when it is
// loaded, so everything that reads maps works with it. These two take the place of the FS_ functions for any file.
byte *Map_LoadFile( const char *path, fs_offset_t *length, qboolean gamedironly );
int Map_FileTime( const char *path, qboolean gamedironly );
qboolean Map_IsMesh( const char *path );	// is this map a .glb?

// extra lump: one of these per texture, then the pictures
typedef struct
{
	int	offset;		// in the lump
	int	size;		// 0: only a color
	byte	color[4];
	char	extension[4];
} dmappicture_t;

#endif//MESH_MAP_H
