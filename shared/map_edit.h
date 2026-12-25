/*
map_edit.h - what the engine tells the editor (F10) about the map that is edited. See docs/map-editor.md

The engine has the map and changes it: engine/engine/common/mesh_edit.c. The editor draws, and sends console commands
"map_edit ...". Positions are game units.
*/
#ifndef MAP_EDIT_H
#define MAP_EDIT_H

#ifdef __cplusplus
extern "C" {
#endif

typedef float map_point_t[3];

typedef struct
{
	const char	*name;
	map_point_t	offset;		// how far it was moved
	map_point_t	mins, maxs;
} map_edit_zone_t;

// an opening, or a hole
typedef struct
{
	const map_point_t	*points;		// go around it
	int		count;
	map_point_t	center;
	map_point_t	normal;		// into the room
	float		size;		// from corner to corner
	const char	*zone;		// may be NULL
	int		water;		// in the surface of water
} map_edit_outline_t;

// a tunnel between two openings
typedef struct
{
	map_edit_outline_t	ends[2];
	const map_point_t	*path;		// the points between them
	int		numpath;
	int		walls;		// textures: 0 of the first end, 1 of the second, 2 half and half, 3 one for all
	const char	*texture;		// for 3
	int		water;
	float		level;		// up to where the water is
	int		faces;
} map_edit_way_t;

// one of the library: assets/<name>.glb
typedef struct
{
	const char	*name;		// category/name
	const char	*classname;	// "world": a part of the walls
	int		cell;		// its picture, in rows
	int		lights;
	int		on;		// 0: stands on the floor, 1: hangs on a wall, 2: on the ceiling
	map_point_t	size;
} map_edit_asset_t;

// one that was placed
typedef struct
{
	const char	*asset;
	const char	*classname;
	int		missing;		// it is not in the library
	int		zone;		// or -1
	map_point_t	origin;
	float		turn;
	map_point_t	corners[8];
	const char	*keys;		// key=value;key=value: its own
	const char	*assetkeys;
	int		lights;
} map_edit_prop_t;

// an object of the file that is selected, or that was changed
typedef struct
{
	const char	*name;
	const char	*classname;	// empty: a part of the walls
	const char	*zone;
	map_point_t	pivot;		// where it is now
	map_point_t	shift, turn;	// what was done to it: pitch, yaw, roll
	map_point_t	corners[8];
	int		changed, gone;
	int		number;		// for map_edit object select
} map_edit_object_t;

typedef struct map_edit_state_s
{
	int		serial;		// changes with everything below
	int		kind;		// of the map. 0: cannot be edited, 1: can be made editable, 2: is
	int		changed;		// the light and the visibility are not made for it yet
	int		preview;		// parts of it are drawn as in the editor, without baked light
	const char	*undo, *redo;	// what they would do, or NULL
	const char	*message;		// the last one
	int		messages;		// how many there were

	const map_edit_zone_t	*zones;
	int			numzones;
	const map_edit_way_t	*ways;
	int			numways;
	const map_edit_outline_t	*patches;		// closed holes
	int			numpatches;
	const map_edit_outline_t	*holes;		// found by the last search
	int			numholes;
	int			searched;		// there was one

	const map_edit_outline_t	*hover;		// the opening that was pointed at last, or NULL
	const map_edit_outline_t	*chosen;		// the first end of a new way, or NULL
	int			aimzone;		// what map_edit aim or hover hit, or -1
	map_point_t		aim;
	const char		*aimtexture;

	const map_edit_prop_t	*props;		// what was placed
	int			numprops;
	int			aimprop;		// what map_edit at hit, or -1
	int			lastprop;		// the newest one, or -1
	const char		*ghost;		// the asset that follows the mouse, or NULL
	int			ghostshown;	// there is a place for it
	int			taken;		// triangles that were clicked for a new asset
	map_point_t		takenmins, takenmaxs;

	int			scanned;		// the library was read: map_edit assets
	const map_edit_asset_t	*assets;
	int			numassets;
	const char *const		*imports;		// files in assets/import
	int			numimports;
	const unsigned char		*pictures;		// RGBA, all in one
	int			pictureswidth, picturesheight, picturesserial;
	int			columns, picture;	// pictures in a row, and pixels of one

	const map_edit_object_t	*object;		// what is selected, or NULL
	const map_edit_object_t	*others;		// what else is selected and moves along
	int			numothers;
	const map_edit_object_t	*pointed;		// what map_edit object at hit last, or NULL
	const map_edit_object_t	*changes;		// all that were moved, turned or removed
	int			numchanges;
} map_edit_state_t;

#ifdef __cplusplus
}
#endif

#endif//MAP_EDIT_H
