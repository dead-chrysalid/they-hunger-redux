/*
nav_file.h - maps/<map>/world.nav: where monsters can walk. Made by engine/engine/common/nav_build.c, read by sdk/dlls/navmesh.cpp

nav_header_t, nav_object_t[numobjects], and for each size nav_area_t[numareas], nav_link_t[numlinks]

The ground is a grid of 16 units, fixed in the world: x = 16 * number. An area is a rectangle of places of the grid between which a monster of
that size can walk straight in all directions. Positions are those of the origin of a monster: the middle of its feet.
*/
#ifndef NAV_FILE_H
#define NAV_FILE_H

#define NAV_MAGIC		(('V'<<24)+('A'<<16)+('N'<<8)+'M')
#define NAV_VERSION		5
#define NAV_SIZES		3	// small, human, large
#define NAV_GRID		16.0f

typedef struct
{
	int	magic, version;
	unsigned int	hash;		// of the triangles and the objects of the map
	int	numobjects;
	int	numareas[NAV_SIZES];
	int	numlinks[NAV_SIZES];
} nav_header_t;

// something that may move or vanish: door, crate, train, wall with a name
typedef struct
{
	int	model;		// "*model"
	float	origin[3], angles[3];	// where it was
	float	mins[3], maxs[3];	// in the world
} nav_object_t;

typedef struct
{
	int	x, y;		// of the first place, in units of the grid
	unsigned short	w, h;		// how many places
	float	z[4];		// at the corners: low x low y, high x low y, low x high y, high x high y
	short	on;		// the object it stands on, or -1: only there as long as that is
	short	in[2];		// objects that stand in it, or -1
	short	pad;
	int	part;		// areas without any connection have different ones
	int	firstlink, numlinks;
} nav_area_t;

#define NAV_WALK	0
#define NAV_DROP	1	// down a ledge, only this way

typedef struct
{
	int	to;
	unsigned char	side;	// 0 +x, 1 +y, 2 -x, 3 -y
	unsigned char	kind;
	unsigned char	far_;	// so many places of the grid away, 1 for a step
	unsigned char	pad;
	unsigned short	low, high;	// the places along this side, counted from the first of this area
} nav_link_t;

#endif//NAV_FILE_H
