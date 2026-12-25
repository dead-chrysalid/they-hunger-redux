/*
mesh_edit.c - changing a map while the game runs

What was edited is a small document: where the areas of the map are, tunnels, closed holes (map.json). Map_Apply compares it
with the map in memory and changes what is different: faces, collision, entities, what the renderer has. Dragging, undo and
loading all end there. While something is edited all counts as seen, and the light is not baked: MapEdit_Finish does that.
*/
#include "common.h"
#include "client.h"
#include "server.h"
#include "ref_common.h"
#include "mod_local.h"
#include "xash3d_mathlib.h"
#include "mesh_edit.h"
#include "mesh_map.h"
#include "mesh_shape.h"
#include "mesh_asset.h"
#include "mesh_trace.h"
#include "mesh_vis.h"
#include "nav_build.h"
#include "gltf.h"

#define EDIT_FORMAT		2	// 2: with things that are placed
#define EDIT_MAX_WAYS	96
#define EDIT_MAX_PATCHES	512
#define EDIT_MAX_HOLES	256
#define EDIT_MAX_UNDO	200
#define EDIT_MAX_FACES	4096	// of one tunnel
#define EDIT_MAX_CAPS	256	// faces of a wall that was opened
#define EDIT_MAX_WATERS	256
#define EDIT_MAX_PROPS	1024
#define EDIT_MAX_MOVES	2048
#define EDIT_MAX_GROUP	256
#define EDIT_MAX_TEXTURES	1024	// of things, that the map did not have
#define EDIT_GHOST_FACES	ASSET_MAX_FACES	// the last ones of the things: what hangs at the mouse
#define EDIT_MAX_TAKEN	768.0f	// larger is no thing, but a room
#define HOLE_SIZE		4.0f	// smaller ones are cracks that nobody sees
#define OPENING_SIZE	24.0f	// nothing smaller is meant for a tunnel
#define STUB		48.0f	// a tunnel goes straight on for this long before it turns
#define WATER_OVERLAP	2.0f
#define HIDDEN		( TEX_NODRAW|TEX_NOTSOLID )

typedef struct
{
	char	texture[16];	// empty: there is none
	float	uv[2][2];
	float	along[2];
} edit_rim_t;

// all places are relative to the zone, so that they move with it
typedef struct
{
	int		zone;		// -1: of nothing that moves
	int		count;
	vec3_t		points[SHAPE_MAX_LOOP];
	edit_rim_t	rims[SHAPE_MAX_LOOP];
	int		numcaps;		// faces that were in the way: their middles
	vec3_t		caps[EDIT_MAX_CAPS];
} edit_outline_t;

typedef struct
{
	edit_outline_t	ends[2];
	int		numpath;
	vec3_t		path[SHAPE_MAX_PATH];
	int		walls;		// see map_edit_way_t
	char		texture[16];
	qboolean		water;
	float		level;
	char		liquid[16];	// its texture
	char		like[224];	// what else the water next to it has: key=value;key=value
} edit_way_t;

typedef struct
{
	edit_outline_t	edge;
	qboolean		water;
	char		liquid[16];
	char		like[224];
} edit_patch_t;

// a thing of the library
typedef struct
{
	char	asset[64];
	int	zone;
	vec3_t	origin;		// in the zone
	float	turn;		// degrees around the upright axis
	char	keys[256];	// key=value;key=value: what is different from the asset
	int	slot;		// for entities: the number of their model. -1: it is a part of the walls
} edit_prop_t;

typedef struct
{
	edit_zone_t	zones[MAP_MAX_ZONES];
	int		numzones;
	edit_way_t	ways[EDIT_MAX_WAYS];
	int		numways;
	edit_patch_t	patches[EDIT_MAX_PATCHES];
	int		numpatches;
	edit_prop_t	props[EDIT_MAX_PROPS];
	int		numprops;
	edit_move_t	moves[EDIT_MAX_MOVES];
	int		nummoves;
} edit_doc_t;

// see docs/trees.md
typedef struct
{
	int		object;		// or -1
	char		kind[32];
	float		scale, tall, trunk;
	uint		seed;
	vec3_t		origin, angles;
} edit_tree_t;

#define TREE_CLASS		"th_tree"

// an object of the file, as it is in the running game
typedef struct
{
	vec3_t		origin, angles;	// as the file has them, in the zone
	edit_move_t	move;		// what was done to it
	qboolean		moved;
	shape_face_t	*faces;		// as the file has them. Only when it was touched
	word		*flags;
	int		tree;			// number + 1 in now.trees
} edit_object_t;

// the faces that a thing has now. Compared as a whole, so there are no gaps in it
typedef struct
{
	const asset_t	*asset;
	vec3_t		origin;
	float		turn;
	int		first, count;
	int		hidden;
	int		unused;
} edit_put_t;

typedef struct
{
	edit_put_t	put;
	edit_prop_t	is;		// what the entity was made from
	qboolean		failed;
} edit_slot_t;

static edit_doc_t	doc;

// what the running game has
static struct
{
	model_t		*world;
	char		map[MAX_QPATH];
	qboolean		editable;
	map_layout_t	layout;
	vec3_t		offsets[MAP_MAX_ZONES];	// where the zones are
	vec3_t		entities[MAP_MAX_ZONES];	// where they are in the text of the entities
	word		*flags;			// TEX_ of the faces in the files
	byte		*hidden;			// 0 or 1 for each of them
	int		numfaces;			// that were added to the walls
	int		numvolumes;
	qboolean		live[MAP_MAX_ZONES + 1];	// drawn as something that moves. The last one: the faces that were added
	qboolean		editing;			// changed since the last bake
	int		wayfaces[EDIT_MAX_WAYS];
	edit_put_t	props[EDIT_MAX_PROPS];
	int		numpropfaces;
	edit_slot_t	slots[MAP_MAX_SLOTS];
	int		numparts;			// faces of those
	edit_put_t	ghost;
	int		filetextures;		// how many textures the file of the map has
	const asset_texture_t	*pictures[EDIT_MAX_TEXTURES];	// of the others
	int		geometry;			// counts changes
	edit_object_t	*objects;			// as many as the layout has
	edit_tree_t	*trees;			// th_tree, the renderer draws them
	int		numtrees;
	qboolean		treesold;			// one of them has moved
	int		numobjects;
	qboolean		untouched[MAP_MAX_ZONES];	// the collision does not know yet what was moved there
	qboolean		textold;			// the text of the entities, too
} now;

// what is in memory at one time, for searching
typedef struct
{
	shape_loops_t	loops;
	int		geometry;
	qboolean		valid;
} edit_loops_t;

typedef struct
{
	int		model;
	int		zone;
	vec3_t		origin;
	char		like[224];
} edit_water_t;

typedef struct
{
	edit_outline_t	edge;		// in the world
	vec3_t		center, normal;
	float		size;
	qboolean		water;
	edit_water_t	liquid;		// for water
} edit_hole_t;

static struct
{
	char		*undo[EDIT_MAX_UNDO], *redo[EDIT_MAX_UNDO];
	char		undotext[EDIT_MAX_UNDO][64], redotext[EDIT_MAX_UNDO][64];
	int		numundo, numredo;
	char		*before;			// a change that goes on
	edit_loops_t	walls;
	edit_hole_t	*holes;
	int		numholes;
	qboolean		searched;
	edit_hole_t	hover, chosen;
	qboolean		hovers, chooses;
	int		aimface;		// or -1
	int		steps;		// since the last step for undo
	double		time, longest;
	vec3_t		aim;
	int		hoverface;		// the wall it was made from
	int		hovergeometry;
	edit_water_t	waters[EDIT_MAX_WATERS];
	int		numwaters;
	char		message[256];
	int		messages;
	int		serial;
	char		*saved;			// as in the file

	struct
	{
		int	asset;			// or -1
		qboolean	shown;
		vec3_t	origin;
		float	turn;
		float	added;			// by the user, to how it stands on its own
		int	zone;
		char	keys[256];
		vec3_t	ray[2];			// the last one
		float	grid;
		qboolean	pulled;			// by an arrow, not by the mouse
	} ghost;				// what will be placed
	int		moving;			// the thing that is moved: the ghost takes its place. Or -1
	int		aimprop;			// or -1
	int		lastprop;			// the last one that was placed, or -1
	int		taken[ASSET_MAX_FACES];	// faces that will be an asset
	int		numtaken, takenmodel, takengeometry;
	vec3_t		takenmins, takenmaxs, takenorigin, takenfront;
	qboolean		scanned;			// the window has asked for the library
	int		object, pointed;		// or -1
	int		group[EDIT_MAX_GROUP];	// what else is selected
	int		numgroup;
} edit;

static void Edit_Apply( void );
typedef struct
{
	vec3_t	point, normal;
	int	zone;
	int	face;		// of the world, or -1
	int	model;		// of an entity, or 0
	vec3_t	origin;		// of that entity
	float	away;
} edit_aim_t;
static qboolean Edit_AimAt( const vec3_t start, const vec3_t direction, float length, edit_aim_t *out );
static qboolean Edit_ReadVector( int first, vec3_t out );
static void Edit_ObjectPlace( int object, const edit_move_t *move, vec3_t origin, vec3_t angles );
static void Edit_ObjectCollision( void );
static void Edit_KnowObjects( void );
static void Edit_ForgetObjects( void );
static void Edit_GhostOff( void );

static void Edit_CountStep( double start )
{
	edit.steps++;
	edit.time += Sys_DoubleTime() - start;
	edit.longest = Q_max( edit.longest, Sys_DoubleTime() - start );
}

static void Edit_Say( const char *format, ... )
{
	va_list	args;

	va_start( args, format );
	Q_vsnprintf( edit.message, sizeof( edit.message ), format, args );
	va_end( args );
	edit.messages++;
	Con_Printf( "Map: %s\n", edit.message );
}

/*
------------------------------------------------------------------------------
	map.json
------------------------------------------------------------------------------
*/
typedef struct
{
	char	*text;
	size_t	size, room;
} edit_text_t;

static void Text_Add( edit_text_t *t, const char *format, ... )
{
	char	line[1024];
	va_list	args;
	size_t	length;

	va_start( args, format );
	Q_vsnprintf( line, sizeof( line ), format, args );
	va_end( args );
	length = Q_strlen( line );
	if( t->size + length + 1 > t->room )
	{
		t->room = Q_max( t->room * 2, t->size + length + 4096 );
		t->text = Z_Realloc( t->text, t->room );
	}
	memcpy( t->text + t->size, line, length + 1 );
	t->size += length;
}

static void Text_Points( edit_text_t *t, const char *name, const vec3_t *points, int count )
{
	int	i;

	Text_Add( t, "\"%s\": [", name );
	for( i = 0; i < count; i++ )
		Text_Add( t, "%s%.7g,%.7g,%.7g", i ? ", " : "", points[i][0], points[i][1], points[i][2] );
	Text_Add( t, "]" );
}

static void Text_Outline( edit_text_t *t, const char *name, const edit_outline_t *o )
{
	int	i;

	Text_Add( t, "\"%s\": {\n\t\t\t\"zone\": \"%s\",\n\t\t\t", name, o->zone >= 0 ? doc.zones[o->zone].name : "" );
	Text_Points( t, "points", o->points, o->count );
	Text_Add( t, ",\n\t\t\t\"rims\": [" );
	for( i = 0; i < o->count; i++ )
	{
		const edit_rim_t	*r = &o->rims[i];

		Text_Add( t, "%s[\"%s\", %.6g,%.6g, %.6g,%.6g, %.6g,%.6g]", i ? ", " : "", r->texture, r->uv[0][0], r->uv[0][1],
			r->uv[1][0], r->uv[1][1], r->along[0], r->along[1] );
	}
	Text_Add( t, "]" );
	if( o->numcaps )
	{
		Text_Add( t, ",\n\t\t\t" );
		Text_Points( t, "opened", o->caps, o->numcaps );
	}
	Text_Add( t, "\n\t\t}" );
}

static char *Edit_Write( void )
{
	edit_text_t	t = { NULL };
	int		i;

	Text_Add( &t, "{\n\t\"format\": %i,\n\t\"zones\": [", doc.numprops || doc.nummoves ? EDIT_FORMAT : 1 );
	for( i = 0; i < doc.numzones; i++ )
	{
		const edit_zone_t	*z = &doc.zones[i];

		Text_Add( &t, "%s\n\t\t{\"name\": \"%s\", \"file\": \"%s\", \"root\": \"%s\", \"offset\": [%.7g, %.7g, %.7g]}", i ? "," : "",
			z->name, z->file, z->root, z->offset[0], z->offset[1], z->offset[2] );
	}
	Text_Add( &t, "\n\t],\n\t\"ways\": [" );
	for( i = 0; i < doc.numways; i++ )
	{
		const edit_way_t	*w = &doc.ways[i];

		Text_Add( &t, "%s\n\t{\n\t\t", i ? "," : "" );
		Text_Outline( &t, "from", &w->ends[0] );
		Text_Add( &t, ",\n\t\t" );
		Text_Outline( &t, "to", &w->ends[1] );
		Text_Add( &t, ",\n\t\t" );
		Text_Points( &t, "path", w->path, w->numpath );
		Text_Add( &t, ",\n\t\t\"walls\": %i, \"texture\": \"%s\"", w->walls, w->texture );
		if( w->water ) Text_Add( &t, ",\n\t\t\"water\": {\"level\": %.7g, \"texture\": \"%s\", \"like\": \"%s\"}", w->level, w->liquid, w->like );
		Text_Add( &t, "\n\t}" );
	}
	Text_Add( &t, "\n\t],\n\t\"patches\": [" );
	for( i = 0; i < doc.numpatches; i++ )
	{
		const edit_patch_t	*p = &doc.patches[i];

		Text_Add( &t, "%s\n\t{\n\t\t", i ? "," : "" );
		Text_Outline( &t, "edge", &p->edge );
		if( p->water ) Text_Add( &t, ",\n\t\t\"water\": {\"texture\": \"%s\", \"like\": \"%s\"}", p->liquid, p->like );
		Text_Add( &t, "\n\t}" );
	}
	if( doc.numprops ) Text_Add( &t, "\n\t],\n\t\"props\": [" );
	for( i = 0; i < doc.numprops; i++ )
	{
		const edit_prop_t	*p = &doc.props[i];

		Text_Add( &t, "%s\n\t\t{\"asset\": \"%s\", \"zone\": \"%s\", \"at\": [%.7g, %.7g, %.7g], \"turn\": %.6g", i ? "," : "", p->asset,
			p->zone >= 0 ? doc.zones[p->zone].name : "", p->origin[0], p->origin[1], p->origin[2], p->turn );
		if( p->keys[0] ) Text_Add( &t, ", \"keys\": \"%s\"", p->keys );
		if( p->slot >= 0 ) Text_Add( &t, ", \"slot\": %i", p->slot );
		Text_Add( &t, "}" );
	}
	if( doc.nummoves ) Text_Add( &t, "\n\t],\n\t\"moves\": [" );
	for( i = 0; i < doc.nummoves; i++ )
	{
		const edit_move_t	*m = &doc.moves[i];

		Text_Add( &t, "%s\n\t\t{\"object\": \"%s\", \"zone\": \"%s\", \"place\": [%.7g, %.7g, %.7g], \"pivot\": [%.7g, %.7g, %.7g]", i ? "," : "", m->object, m->zone,
			m->place[0], m->place[1], m->place[2], m->pivot[0], m->pivot[1], m->pivot[2] );
		if( m->gone ) Text_Add( &t, ", \"gone\": 1" );
		Text_Add( &t, ", \"shift\": [%.7g, %.7g, %.7g], \"turn\": [%.6g, %.6g, %.6g]}", m->shift[0], m->shift[1], m->shift[2], m->turn[0], m->turn[1], m->turn[2] );
	}
	Text_Add( &t, "\n\t]\n}\n" );
	return t.text;
}

static int Edit_ZoneByName( const char *name )
{
	int	i;

	for( i = 0; i < doc.numzones; i++ )
		if( !Q_strcmp( doc.zones[i].name, name )) return i;
	return -1;
}

static int Edit_ReadPoints( const json_t *json, int list, vec3_t *out, int max )
{
	const int	count = Q_min( Json_Count( json, list ) / 3, max );
	int	i, token = list + 1;	// numbers are one token each

	for( i = 0; i < count * 3; i++ )
		out[i / 3][i % 3] = Json_Number( json, token + i, 0.0f );
	return count;
}

static void Edit_ReadOutline( const json_t *json, int object, edit_outline_t *o )
{
	const int	rims = Json_Get( json, object, "rims" );
	char	zone[32];
	int	i, token = rims + 1;

	memset( o, 0, sizeof( *o ));
	Json_String( json, object, "zone", zone, sizeof( zone ));
	o->zone = Edit_ZoneByName( zone );
	o->count = Edit_ReadPoints( json, Json_Get( json, object, "points" ), o->points, SHAPE_MAX_LOOP );
	o->numcaps = Edit_ReadPoints( json, Json_Get( json, object, "opened" ), o->caps, EDIT_MAX_CAPS );
	for( i = 0; i < Q_min( Json_Count( json, rims ), o->count ); i++ )
	{
		edit_rim_t	*r = &o->rims[i];

		if( Json_Count( json, token ) == 7 )
		{
			Json_Text( json, token + 1, r->texture, sizeof( r->texture ));
			r->uv[0][0] = Json_Number( json, token + 2, 0.0f );
			r->uv[0][1] = Json_Number( json, token + 3, 0.0f );
			r->uv[1][0] = Json_Number( json, token + 4, 0.0f );
			r->uv[1][1] = Json_Number( json, token + 5, 0.0f );
			r->along[0] = Json_Number( json, token + 6, 0.0f );
			r->along[1] = Json_Number( json, token + 7, 0.0f );
		}
		token = Json_Skip( json, token );
	}
}

static qboolean Edit_Read( const char *text )
{
	const char	*check = text, *problem = Json_CheckValue( &check, 0 );
	json_t		json;
	int		list, i, token;

	memset( &doc, 0, sizeof( doc ));
	if( problem )
	{
		Con_Printf( S_ERROR "map.json, line %i: %s\n", Json_Line( text, check - text ), problem );
		return false;
	}
	if( !Json_Parse( &json, text )) return false;
	if( Json_Float( &json, 0, "format", 0.0f ) > EDIT_FORMAT )
		Con_Printf( S_WARN "map.json was written by a newer version of the game\n" );

	list = Json_Get( &json, 0, "zones" );
	for( i = 0; i < Json_Count( &json, list ) && doc.numzones < MAP_MAX_ZONES; i++ )
	{
		edit_zone_t	*z = &doc.zones[doc.numzones++];

		token = Json_Item( &json, list, i );
		Json_String( &json, token, "name", z->name, sizeof( z->name ));
		Json_String( &json, token, "file", z->file, sizeof( z->file ));
		Json_String( &json, token, "root", z->root, sizeof( z->root ));
		Json_Vector( &json, Json_Get( &json, token, "offset" ), z->offset );
	}
	list = Json_Get( &json, 0, "ways" );
	for( i = 0; i < Json_Count( &json, list ) && doc.numways < EDIT_MAX_WAYS; i++ )
	{
		edit_way_t	*w = &doc.ways[doc.numways];
		int		water;

		token = Json_Item( &json, list, i );
		Edit_ReadOutline( &json, Json_Get( &json, token, "from" ), &w->ends[0] );
		Edit_ReadOutline( &json, Json_Get( &json, token, "to" ), &w->ends[1] );
		if( w->ends[0].count < 3 || w->ends[1].count < 3 ) continue;
		w->numpath = Edit_ReadPoints( &json, Json_Get( &json, token, "path" ), w->path, SHAPE_MAX_PATH );
		w->walls = Json_Float( &json, token, "walls", 0.0f );
		Json_String( &json, token, "texture", w->texture, sizeof( w->texture ));
		water = Json_Get( &json, token, "water" );
		if( water >= 0 )
		{
			w->water = true;
			w->level = Json_Float( &json, water, "level", 0.0f );
			Json_String( &json, water, "texture", w->liquid, sizeof( w->liquid ));
			Json_String( &json, water, "like", w->like, sizeof( w->like ));
		}
		doc.numways++;
	}
	list = Json_Get( &json, 0, "patches" );
	for( i = 0; i < Json_Count( &json, list ) && doc.numpatches < EDIT_MAX_PATCHES; i++ )
	{
		edit_patch_t	*p = &doc.patches[doc.numpatches];
		int		water;

		token = Json_Item( &json, list, i );
		Edit_ReadOutline( &json, Json_Get( &json, token, "edge" ), &p->edge );
		if( p->edge.count < 3 ) continue;
		water = Json_Get( &json, token, "water" );
		if( water >= 0 )
		{
			p->water = true;
			Json_String( &json, water, "texture", p->liquid, sizeof( p->liquid ));
			Json_String( &json, water, "like", p->like, sizeof( p->like ));
		}
		doc.numpatches++;
	}
	list = Json_Get( &json, 0, "props" );
	for( i = 0, token = list + 1; i < Json_Count( &json, list ) && doc.numprops < EDIT_MAX_PROPS; i++, token = Json_Skip( &json, token ))
	{
		edit_prop_t	*p = &doc.props[doc.numprops];
		char		zone[32] = "";

		Json_String( &json, token, "asset", p->asset, sizeof( p->asset ));
		if( !p->asset[0] ) continue;
		Json_String( &json, token, "zone", zone, sizeof( zone ));
		p->zone = Edit_ZoneByName( zone );
		Json_Vector( &json, Json_Get( &json, token, "at" ), p->origin );
		p->turn = Json_Float( &json, token, "turn", 0.0f );
		Json_String( &json, token, "keys", p->keys, sizeof( p->keys ));
		p->slot = bound( -1, (int)Json_Float( &json, token, "slot", -1.0f ), MAP_MAX_SLOTS - 1 );
		doc.numprops++;
	}
	list = Json_Get( &json, 0, "moves" );
	for( i = 0, token = list + 1; i < Json_Count( &json, list ) && doc.nummoves < EDIT_MAX_MOVES; i++, token = Json_Skip( &json, token ))
	{
		edit_move_t	*m = &doc.moves[doc.nummoves];

		Json_String( &json, token, "object", m->object, sizeof( m->object ));
		Json_String( &json, token, "zone", m->zone, sizeof( m->zone ));
		Json_Vector( &json, Json_Get( &json, token, "place" ), m->place );
		Json_Vector( &json, Json_Get( &json, token, "pivot" ), m->pivot );
		Json_Vector( &json, Json_Get( &json, token, "shift" ), m->shift );
		Json_Vector( &json, Json_Get( &json, token, "turn" ), m->turn );
		m->gone = Json_Float( &json, token, "gone", 0.0f ) != 0.0f;
		if( m->object[0] ) doc.nummoves++;
	}
	Json_Free( &json );
	if( !doc.numzones ) Con_Printf( S_ERROR "map.json has no zones\n" );
	return doc.numzones > 0;
}

qboolean MapEdit_Load( const char *map )
{
	char	*text = (char *)FS_LoadFile( va( "maps/%s/source/map.json", map ), NULL, false );
	qboolean	good;

	if( !text ) return false;
	good = Edit_Read( text );
	Mem_Free( text );
	return good;
}

int MapEdit_NumZones( void )
{
	return doc.numzones;
}

const edit_zone_t *MapEdit_Zone( int index )
{
	return &doc.zones[index];
}

/*
------------------------------------------------------------------------------
	places
------------------------------------------------------------------------------
*/
static const float *Edit_Offset( int zone )
{
	return zone >= 0 ? doc.zones[zone].offset : vec3_origin;
}

static void Edit_ToWorld( const edit_outline_t *in, vec3_t *out )
{
	int	i;

	for( i = 0; i < in->count; i++ )
		VectorAdd( in->points[i], Edit_Offset( in->zone ), out[i] );
}

static int Edit_ZoneOfFace( int face )
{
	int	i;

	for( i = 0; i < now.layout.numzones; i++ )
		if( face >= now.layout.zones[i].firstface && face < now.layout.zones[i].firstface + now.layout.zones[i].numfaces ) return i;
	return -1;
}

static void Edit_FacePoints( const model_t *mod, int face, vec3_t v[3] )
{
	static const int	order[3] = { 0, 2, 1 };	// as in Map_AddFace
	const msurface_t	*surf = &mod->surfaces[face];
	int		i;

	for( i = 0; i < 3; i++ )
	{
		const int	e = mod->surfedges[surf->firstedge + i];

		VectorCopy( mod->vertexes[e >= 0 ? mod->edges[e].v[0] : mod->edges[-e].v[1]].position, v[order[i]] );
	}
}

static void Edit_FaceCenter( int face, vec3_t out )
{
	vec3_t	v[3];

	Edit_FacePoints( now.world, face, v );
	VectorAdd( v[0], v[1], out );
	VectorAdd( out, v[2], out );
	VectorScale( out, 1.0f / 3.0f, out );
}

static int Edit_Texture( const char *name )
{
	int	i;

	for( i = 0; name[0] && i < now.world->numtextures; i++ )
		if( now.world->textures[i] && !Q_stricmp( now.world->textures[i]->name, name )) return i;
	return -1;
}

static void Edit_FindWaters( void )
{
	char		key[MAX_TOKEN], value[MAX_TOKEN], *text = now.world->entities;
	edit_water_t	water;
	qboolean		is = false;

	edit.numwaters = 0;
	while(( text = COM_ParseFile( text, key, sizeof( key ))) != NULL )
	{
		if( key[0] == '{' )
		{
			memset( &water, 0, sizeof( water ));
			water.zone = -1;
			is = false;
			continue;
		}
		if( key[0] == '}' )
		{
			if( is && water.model > 0 && ( water.model < now.layout.firstmodel || !now.editable ) && edit.numwaters < EDIT_MAX_WATERS )
				edit.waters[edit.numwaters++] = water;
			continue;
		}
		if(( text = COM_ParseFile( text, value, sizeof( value ))) == NULL ) break;
		if( !Q_strcmp( key, "classname" )) is = !Q_strcmp( value, "func_water" );
		else if( !Q_strcmp( key, "model" ) && value[0] == '*' ) water.model = Q_atoi( value + 1 );
		else if( !Q_strcmp( key, "origin" )) Q_atov( water.origin, value, 3 );
		else if( !Q_strcmp( key, "_zone" )) water.zone = Edit_ZoneByName( value );
		else if( Q_strcmp( key, "targetname" ) && Q_strcmp( key, "was" ) && !Q_strchr( value, ';' ) && !Q_strchr( value, '\\' ))
		{
			Q_strncat( water.like, va( "%s=%s;", key, value ), sizeof( water.like ));
		}
	}
}

static model_t *Edit_Model( int number )
{
	return Mod_FindName( va( "*%i", number ), false );
}

static const edit_water_t *Edit_WaterAt( const vec3_t p )
{
	int	i;

	for( i = 0; i < edit.numwaters; i++ )
	{
		const model_t	*mod = Edit_Model( edit.waters[i].model );
		vec3_t		local;

		VectorSubtract( p, edit.waters[i].origin, local );
		if( BoundsIntersect( local, local, mod->mins, mod->maxs ) && Mesh_HullContents( &mod->hulls[0], local ) == CONTENTS_SOLID ) return &edit.waters[i];
	}
	return NULL;
}

static float Edit_WaterLevel( const edit_water_t *water )
{
	return Edit_Model( water->model )->maxs[2] - 1.0f + water->origin[2];	// see Mod_LoadSubmodels
}

static const char *Edit_WaterTexture( const edit_water_t *water )
{
	const model_t	*mod = Edit_Model( water->model );
	int		i, any = -1;

	for( i = 0; i < mod->nummodelsurfaces; i++ )
	{
		const msurface_t	*surf = &mod->surfaces[mod->firstmodelsurface + i];

		if( FBitSet( surf->texinfo->flags, TEX_NODRAW )) continue;
		if( surf->plane->normal[2] > 0.9f ) return surf->texinfo->texture->name;
		any = i;
	}
	return any >= 0 ? mod->surfaces[mod->firstmodelsurface + any].texinfo->texture->name : "";
}

/*
------------------------------------------------------------------------------
	outlines of openings and holes
------------------------------------------------------------------------------
*/
// Does this face close something? 0: no, 1: yes, 2: yes, but nobody looks at its edges
static int Edit_IsWall( int face )
{
	const msurface_t	*surf = &now.world->surfaces[face];
	const int		flags = surf->texinfo->flags;

	if( now.editable && face >= now.layout.firstprop ) return 0;	// a thing
	if(( flags & HIDDEN ) == HIDDEN || FBitSet( flags, TEX_CLIP|TEX_NOTSOLID ) || FBitSet( surf->flags, SURF_DRAWTURB )) return 0;
	if( surf->texinfo->texture->name[0] == '{' ) return 0;
	return FBitSet( surf->flags, SURF_DRAWSKY ) || FBitSet( flags, TEX_NODRAW ) ? 2 : 1;
}

static int Edit_NumWalls( void )
{
	return now.editable ? now.layout.firstspare + now.numfaces : now.world->nummodelsurfaces;
}

// skip: faces to leave out. plane: only the faces in it
static void Edit_FindLoops( const byte *skip, int planeof, shape_loops_t *out )
{
	const int		count = Edit_NumWalls(), zone = planeof >= 0 ? Edit_ZoneOfFace( planeof ) : -1;
	const mplane_t	*plane = planeof >= 0 ? now.world->surfaces[planeof].plane : NULL;
	shape_tri_t	*tris = Z_Malloc( Q_max( count, 1 ) * sizeof( *tris ));
	int		i, n = 0;

	for( i = 0; i < count; i++ )
	{
		const int	kind = Edit_IsWall( i );

		if( !kind || ( skip && skip[i] )) continue;
		if( plane )
		{
			const mplane_t	*other = now.world->surfaces[i].plane;

			if( Edit_ZoneOfFace( i ) != zone || DotProduct( plane->normal, other->normal ) < 0.9995f ) continue;
			Edit_FacePoints( now.world, i, tris[n].v );
			if( fabsf( DotProduct( tris[n].v[0], plane->normal ) - plane->dist ) > 0.25f ) continue;
		}
		else Edit_FacePoints( now.world, i, tris[n].v );
		tris[n].id = i;
		tris[n++].sky = plane ? false : kind == 2;
	}
	Shape_FindLoops( tris, n, out );
	Z_Free( tris );
}

static const shape_loops_t *Edit_Loops( void )
{
	if( !edit.walls.valid || edit.walls.geometry != now.geometry )
	{
		Shape_FreeLoops( &edit.walls.loops );
		Edit_FindLoops( NULL, -1, &edit.walls.loops );
		edit.walls.geometry = now.geometry;
		edit.walls.valid = true;
	}
	return &edit.walls.loops;
}

// the texture along an edge of this face, for what is put there
static void Edit_Rim( int face, const vec3_t a, const vec3_t b, edit_rim_t *out )
{
	const msurface_t	*surf;
	vec3_t		edge, away, center;
	int		i;

	memset( out, 0, sizeof( *out ));
	if( face < 0 ) return;
	surf = &now.world->surfaces[face];
	if( FBitSet( surf->flags, SURF_DRAWSKY|SURF_NODRAW )) return;
	Q_strncpy( out->texture, surf->texinfo->texture->name, sizeof( out->texture ));
	VectorSubtract( b, a, edge );
	CrossProduct( edge, surf->plane->normal, away );
	if( VectorNormalizeLength( away ) < 0.001f ) return;
	Edit_FaceCenter( face, center );
	VectorSubtract( center, a, center );
	if( DotProduct( away, center ) > 0.0f ) VectorNegate( away, away );
	for( i = 0; i < 2; i++ )
	{
		const float	*v = surf->texinfo->vecs[i];

		out->uv[0][i] = DotProduct( a, v ) + v[3];
		out->uv[1][i] = DotProduct( b, v ) + v[3];
		out->along[i] = DotProduct( away, v );
	}
}

// The corners of a loop with what is next to them. False when it is too much
static qboolean Edit_TakeLoop( const shape_loops_t *loops, const shape_loop_t *loop, edit_hole_t *out )
{
	const vec3_t	*points = (const vec3_t *)loops->points + loop->first;
	const int		*ids = loops->ids + loop->first;
	int		*keep = Z_Malloc( Q_max( loop->count, 1 ) * sizeof( int ));
	const int		count = Shape_Corners( points, loop->count, keep );
	qboolean		good = loop->closed && count >= 3 && count <= SHAPE_MAX_LOOP;
	int		votes[MAP_MAX_ZONES + 1] = { 0 }, i, best = 0;

	memset( out, 0, sizeof( *out ));
	if( good )
	{
		vec3_t	mins, maxs;

		ClearBounds( mins, maxs );
		out->edge.count = count;
		for( i = 0; i < count; i++ )
		{
			VectorCopy( points[keep[i]], out->edge.points[i] );
			AddPointToBounds( points[keep[i]], mins, maxs );
			votes[Edit_ZoneOfFace( ids[keep[i]] ) + 1]++;
		}
		for( i = 0; i < count; i++ )
			Edit_Rim( ids[keep[i]], out->edge.points[i], out->edge.points[( i + 1 ) % count], &out->edge.rims[i] );
		for( i = 1; i <= MAP_MAX_ZONES; i++ )
			if( votes[i] > votes[best] || !best ) best = votes[i] ? i : best;
		out->edge.zone = best - 1;
		Shape_Normal( out->edge.points, count, out->normal );
		Shape_Center( out->edge.points, count, out->center );
		out->size = VectorDistance( mins, maxs );
	}
	Z_Free( keep );
	return good;
}

// from the world to the zone
static void Edit_StoreOutline( const edit_outline_t *in, edit_outline_t *out )
{
	int	i;

	*out = *in;
	for( i = 0; i < out->count; i++ )
		VectorSubtract( out->points[i], Edit_Offset( out->zone ), out->points[i] );
	for( i = 0; i < out->numcaps; i++ )
		VectorSubtract( out->caps[i], Edit_Offset( out->zone ), out->caps[i] );
}

// Something that is pushed into a wall or stands on the floor ends there, but nobody can look through: a surface is right behind it
#define COVER_DISTANCE	4.0f
static qboolean Edit_FillIsCovered( const vec3_t *points, int count )
{
	int	fill[SHAPE_MAX_LOOP * 3], i, j, k;
	const int	triangles = Shape_Fill( points, count, fill );

	for( i = 0; i < triangles; i++ )
	{
		const float	*v[3] = { points[fill[i * 3]], points[fill[i * 3 + 1]], points[fill[i * 3 + 2]] };
		vec3_t		a, b, normal;

		VectorSubtract( v[1], v[0], a );
		VectorSubtract( v[2], v[0], b );
		CrossProduct( a, b, normal );
		if( VectorNormalizeLength( normal ) < 1.0f ) continue;	// too thin to look through
		for( j = 0; j < 4; j++ )
		{
			vec3_t	p, front, back;
			float	fraction = 1.0f;

			// the middle, and three points nearer to the corners
			for( k = 0; k < 3; k++ )
			{
				p[k] = ( v[0][k] + v[1][k] + v[2][k] ) / 3.0f;
				if( j ) p[k] += ( v[j - 1][k] - p[k] ) * 0.7f;
			}
			VectorMA( p, COVER_DISTANCE, normal, front );
			VectorMA( p, -COVER_DISTANCE, normal, back );
			if( !Mod_LineSurface( now.world, front, back, &fraction ) && !Mod_LineSurface( now.world, back, front, &fraction ))
				return false;
		}
	}
	return triangles > 0;
}

// the same for an outline that goes around corners: every surface that ends at it runs into another one
static qboolean Edit_IsCovered( const shape_loops_t *loops, const shape_loop_t *l )
{
	const vec3_t	*points = (const vec3_t *)loops->points + l->first;
	int		i, j;

	if( l->count <= SHAPE_MAX_LOOP && Edit_FillIsCovered( points, l->count )) return true;
	for( i = 0; i < l->count; i++ )
	{
		const float	*a = points[i], *b = points[( i + 1 ) % l->count];
		const int		face = loops->ids[l->first + i];
		vec3_t		v[3], middle, edge, out;

		if( face < 0 ) return false;
		Edit_FacePoints( now.world, face, v );
		for( j = 0; j < 3; j++ )
			middle[j] = ( v[0][j] + v[1][j] + v[2][j] ) / 3.0f;
		VectorSubtract( b, a, edge );
		if( VectorNormalizeLength( edge ) < 1.0f ) continue;
		VectorSubtract( a, middle, out );
		VectorMA( out, -DotProduct( out, edge ), edge, out );
		if( VectorNormalizeLength( out ) < 0.01f ) continue;
		for( j = 1; j < 4; j++ )
		{
			vec3_t	p, inside, outside;
			float	fraction = 1.0f;

			VectorLerp( a, j * 0.25f, b, p );
			VectorMA( p, -COVER_DISTANCE, out, inside );
			VectorMA( p, COVER_DISTANCE, out, outside );
			if( !Mod_LineSurface( now.world, inside, outside, &fraction ) && !Mod_LineSurface( now.world, outside, inside, &fraction ))
				return false;
		}
	}
	return true;
}

static int Edit_Aim( const vec3_t start, const vec3_t direction, float *fraction )
{
	const msurface_t	*surf;
	vec3_t		end;

	VectorMA( start, 131072.0f, direction, end );
	surf = Mod_LineSurface( now.world, start, end, fraction );
	edit.aimface = surf ? surf - now.world->surfaces : -1;
	VectorMA( start, 131072.0f * *fraction, direction, edit.aim );
	return edit.aimface;
}

/*
What the line points at: an opening that is there already, or a flat wall that ends a corridor and can be opened. For a wall
the outline is only good to look at: Edit_OpenWall makes the one that is used
*/
static void Edit_Hover( const vec3_t start, const vec3_t direction )
{
	const shape_loops_t	*loops = Edit_Loops();
	const shape_loop_t	*best = NULL;
	shape_loops_t	flat;
	float		fraction = 1.0f, nearest = 1e30f;
	int		i, face;

	face = Edit_Aim( start, direction, &fraction );
	for( i = 0; i < loops->numloops && loops->loops[i].size >= OPENING_SIZE; i++ )
	{
		const shape_loop_t	*l = &loops->loops[i];
		float		away;

		if( !l->closed || l->count > SHAPE_MAX_LOOP ) continue;
		away = Shape_LineHits( (const vec3_t *)loops->points + l->first, l->count, start, direction );
		if( away >= 0.0f && away < nearest && away <= fraction * 131072.0f + 1.0f
			&& !Edit_IsCovered( loops, l ))
		{
			nearest = away;
			best = l;
		}
	}
	if( best )
	{
		edit.hovers = Edit_TakeLoop( loops, best, &edit.hover );
		edit.hoverface = -1;
		return;
	}
	if( face < 0 || Edit_IsWall( face ) != 1 )
	{
		edit.hovers = false;
		return;
	}
	if( edit.hovers && edit.hoverface == face && edit.hovergeometry == now.geometry ) return;

	edit.hovers = false;
	edit.hoverface = face;
	edit.hovergeometry = now.geometry;
	Edit_FindLoops( NULL, face, &flat );
	for( i = 0; i < flat.numloops; i++ )
	{
		const shape_loop_t	*l = &flat.loops[i];

		// the smallest one around that point
		if( l->closed && l->count <= SHAPE_MAX_LOOP && Shape_LineHits( (const vec3_t *)flat.points + l->first, l->count, start, direction ) >= 0.0f ) best = l;
	}
	if( best && best->size >= OPENING_SIZE && Edit_TakeLoop( &flat, best, &edit.hover ))
	{
		const int	count = Edit_NumWalls();
		vec3_t	normal;

		VectorCopy( now.world->surfaces[face].plane->normal, normal );
		VectorCopy( normal, edit.hover.normal );
		edit.hovers = true;
		for( i = 0; i < count; i++ )
		{
			const mplane_t	*other = now.world->surfaces[i].plane;
			vec3_t		center, back;

			if( Edit_IsWall( i ) != 1 || DotProduct( normal, other->normal ) < 0.9995f || Edit_ZoneOfFace( i ) != Edit_ZoneOfFace( face )) continue;
			Edit_FaceCenter( i, center );
			if( fabsf( DotProduct( center, normal ) - now.world->surfaces[face].plane->dist ) > 0.25f ) continue;
			VectorAdd( center, normal, center );
			VectorNegate( normal, back );
			if( Shape_LineHits( (const vec3_t *)edit.hover.edge.points, edit.hover.edge.count, center, back ) < 0.0f ) continue;
			if( edit.hover.edge.numcaps == EDIT_MAX_CAPS )
			{
				edit.hovers = false;	// a hillside
				break;
			}
			VectorSubtract( center, normal, edit.hover.edge.caps[edit.hover.edge.numcaps] );
			edit.hover.edge.numcaps++;
		}
	}
	Shape_FreeLoops( &flat );
}

// marks the faces of the zone that are at these places
static int Edit_MarkCaps( const edit_outline_t *o, const vec3_t offset, byte *marks )
{
	const int	first = o->zone >= 0 ? now.layout.zones[o->zone].firstface : 0;
	const int	count = o->zone >= 0 ? now.layout.zones[o->zone].numfaces : 0;
	int	i, j, found = 0;

	if( !o->numcaps ) return 0;
	for( i = first; i < first + count; i++ )
	{
		vec3_t	center, at;

		Edit_FaceCenter( i, center );
		VectorSubtract( center, offset, center );
		for( j = 0; j < o->numcaps; j++ )
		{
			VectorSubtract( center, o->caps[j], at );
			if( fabsf( at[0] ) < 0.05f && fabsf( at[1] ) < 0.05f && fabsf( at[2] ) < 0.05f )
			{
				marks[i] = 1;
				found++;
				break;
			}
		}
	}
	return found;
}

// the hole that is there when the wall is gone
static qboolean Edit_OpenWall( edit_hole_t *hole )
{
	byte		*marks;
	shape_loops_t	loops;
	edit_hole_t	opened;
	vec3_t		center, back;
	int		i;
	qboolean		good = false;

	if( !hole->edge.numcaps ) return true;
	if( hole->edge.zone < 0 ) return false;
	marks = Z_Calloc( Edit_NumWalls() + 1 );
	Edit_MarkCaps( &hole->edge, vec3_origin, marks );
	Edit_FindLoops( marks, -1, &loops );
	VectorMA( hole->edge.caps[0], 1.0f, hole->normal, center );
	VectorNegate( hole->normal, back );
	for( i = 0; i < loops.numloops; i++ )
	{
		const shape_loop_t	*l = &loops.loops[i];
		const float	away = l->closed ? Shape_LineHits( (const vec3_t *)loops.points + l->first, l->count, center, back ) : -1.0f;

		if( away < 0.0f || away > 4.0f || !Edit_TakeLoop( &loops, l, &opened )) continue;
		if( DotProduct( opened.normal, hole->normal ) < 0.7f ) continue;
		opened.edge.zone = hole->edge.zone;
		opened.edge.numcaps = hole->edge.numcaps;
		memcpy( opened.edge.caps, hole->edge.caps, sizeof( opened.edge.caps ));
		*hole = opened;
		good = true;
	}
	Shape_FreeLoops( &loops );
	Z_Free( marks );
	return good;
}

// water that the points are a corner of
static const edit_water_t *Edit_WaterOf( const vec3_t p )
{
	int	i, j, k;

	for( i = 0; i < edit.numwaters; i++ )
	{
		const model_t	*mod = Edit_Model( edit.waters[i].model );

		for( j = 0; j < mod->nummodelsurfaces; j++ )
		{
			vec3_t	v[3];

			Edit_FacePoints( mod, mod->firstmodelsurface + j, v );
			for( k = 0; k < 3; k++ )
			{
				VectorAdd( v[k], edit.waters[i].origin, v[k] );
				if( VectorDistance( v[k], p ) < 0.3f ) return &edit.waters[i];
			}
		}
	}
	return NULL;
}

// wide enough that something can be seen or fall through
static qboolean Edit_IsHole( const edit_hole_t *hole )
{
	int	fill[SHAPE_MAX_LOOP * 3], i;
	const int	triangles = Shape_Fill( (const vec3_t *)hole->edge.points, hole->edge.count, fill );
	float	area = 0.0f;

	for( i = 0; i < triangles; i++ )
	{
		vec3_t	a, b, cross;

		VectorSubtract( hole->edge.points[fill[i * 3 + 1]], hole->edge.points[fill[i * 3]], a );
		VectorSubtract( hole->edge.points[fill[i * 3 + 2]], hole->edge.points[fill[i * 3]], b );
		CrossProduct( a, b, cross );
		area += VectorLength( cross ) * 0.5f;
	}
	return hole->size >= HOLE_SIZE && area > hole->size * 0.5f;
}

static void Edit_SearchHoles( void )
{
	const shape_loops_t	*loops = Edit_Loops();
	int		i, j, w, small = 0;

	if( !edit.holes ) edit.holes = Z_Malloc( EDIT_MAX_HOLES * sizeof( *edit.holes ));
	edit.numholes = 0;
	edit.searched = true;
	for( i = 0; i < loops->numloops && edit.numholes < EDIT_MAX_HOLES; i++ )
	{
		if( loops->loops[i].size < HOLE_SIZE ) break;
		if( Edit_TakeLoop( loops, &loops->loops[i], &edit.holes[edit.numholes] ) && Edit_IsHole( &edit.holes[edit.numholes] ))
		{
			if( !Edit_IsCovered( loops, &loops->loops[i] )) edit.numholes++;
		}
		else
		{
			const shape_loop_t	*l = &loops->loops[i];

			Con_Reportf( "a crack of %.1f units at %g %g %g, %i points%s\n", l->size, l->center[0], l->center[1], l->center[2], l->count, l->closed ? "" : ", open" );
			small++;
		}
	}
	for( w = 0; w < edit.numwaters; w++ )
	{
		const model_t	*mod = Edit_Model( edit.waters[w].model );
		shape_tri_t	*tris = Z_Calloc( Q_max( mod->nummodelsurfaces, 1 ) * sizeof( *tris ));
		shape_loops_t	open;

		for( i = 0; i < mod->nummodelsurfaces; i++ )
		{
			Edit_FacePoints( mod, mod->firstmodelsurface + i, tris[i].v );
			for( j = 0; j < 3; j++ )
				VectorAdd( tris[i].v[j], edit.waters[w].origin, tris[i].v[j] );
			tris[i].id = mod->firstmodelsurface + i;
		}
		Shape_FindLoops( tris, mod->nummodelsurfaces, &open );
		for( i = 0; i < open.numloops && edit.numholes < EDIT_MAX_HOLES; i++ )
		{
			edit_hole_t	*hole = &edit.holes[edit.numholes];

			if( open.loops[i].size < HOLE_SIZE || !Edit_TakeLoop( &open, &open.loops[i], hole )) continue;
			hole->edge.zone = edit.waters[w].zone;
			hole->water = true;
			hole->liquid = edit.waters[w];
			for( j = 0; j < doc.numpatches; j++ )
			{
				vec3_t	p;

				if( !doc.patches[j].water ) continue;
				VectorAdd( doc.patches[j].edge.points[0], Edit_Offset( doc.patches[j].edge.zone ), p );
				if( VectorDistance( p, hole->edge.points[0] ) < 0.5f ) break;	// that one is closed
			}
			if( j == doc.numpatches && Edit_IsHole( hole )) edit.numholes++;
		}
		Shape_FreeLoops( &open );
		Z_Free( tris );
	}
	if( edit.numholes ) Edit_Say( "%i holes found", edit.numholes );
	else Edit_Say( "no holes" );
	if( small ) Con_Reportf( "%i more that are only cracks, or too odd to fill\n", small );
}

/*
------------------------------------------------------------------------------
	from the document to the running map
------------------------------------------------------------------------------
*/
static void Edit_Rims( const edit_outline_t *in, const edit_way_t *way, shape_rim_t *out )
{
	int	i;

	for( i = 0; i < in->count; i++ )
	{
		out[i].texture = Edit_Texture( in->rims[i].texture );
		memcpy( out[i].uv, in->rims[i].uv, sizeof( out[i].uv ));
		memcpy( out[i].along, in->rims[i].along, sizeof( out[i].along ));
		if( way && way->walls == 3 && Edit_Texture( way->texture ) >= 0 ) out[i].texture = Edit_Texture( way->texture );
	}
}

static void Edit_Plain( shape_face_t *faces, int count )
{
	int	i, j, texture = 0;

	// nothing next to it had a texture: take any that is a wall
	for( i = 0; i < now.world->numtextures; i++ )
	{
		const texture_t	*t = now.world->textures[i];

		if( t && t->name[0] && !Q_strchr( "!*{", t->name[0] ) && Q_strncmp( t->name, "sky", 3 )) { texture = i; break; }
	}
	for( i = 0; i < count; i++ )
	{
		if( faces[i].texture >= 0 ) continue;
		faces[i].texture = texture;
		for( j = 0; j < 3; j++ )
		{
			faces[i].uv[j][0] = faces[i].v[j][0] + faces[i].v[j][1];
			faces[i].uv[j][1] = -faces[i].v[j][2];
		}
	}
}

// fills an outline with what is on its edge
static int Edit_Patch( const edit_outline_t *edge, shape_face_t *out, int maxfaces )
{
	vec3_t		points[SHAPE_MAX_LOOP], normal, dir, away;
	int		fill[SHAPE_MAX_LOOP * 3], triangles, i, j, k, best = -1;
	float		length = 0.0f;
	const edit_rim_t	*r;

	Edit_ToWorld( edge, points );
	triangles = Q_min( Shape_Fill( (const vec3_t *)points, edge->count, fill ), maxfaces );
	Shape_Normal( (const vec3_t *)points, edge->count, normal );
	for( i = 0; i < edge->count; i++ )
	{
		const float	l = VectorDistance( points[i], points[( i + 1 ) % edge->count] );

		if( l > length && Edit_Texture( edge->rims[i].texture ) >= 0 )
		{
			length = l;
			best = i;
		}
	}
	for( i = 0; i < triangles; i++ )
	{
		out[i].texture = -1;
		for( j = 0; j < 3; j++ )
			VectorCopy( points[fill[i * 3 + j]], out[i].v[j] );
	}
	if( best < 0 ) return triangles;

	r = &edge->rims[best];
	VectorSubtract( points[( best + 1 ) % edge->count], points[best], dir );
	VectorNormalize( dir );
	CrossProduct( normal, dir, away );	// into the hole
	for( i = 0; i < triangles; i++ )
	{
		out[i].texture = Edit_Texture( r->texture );
		for( j = 0; j < 3; j++ )
		{
			vec3_t	d;

			VectorSubtract( out[i].v[j], points[best], d );
			for( k = 0; k < 2; k++ )
				out[i].uv[j][k] = r->uv[0][k] + ( r->uv[1][k] - r->uv[0][k] ) * DotProduct( d, dir ) / length + r->along[k] * DotProduct( d, away );
		}
	}
	return triangles;
}

static int Edit_Tunnel( const edit_way_t *way, qboolean closed, shape_face_t *out, int maxfaces )
{
	static vec3_t	points[2][SHAPE_MAX_LOOP];
	static shape_rim_t	rims[2][SHAPE_MAX_LOOP];
	shape_end_t	ends[2];
	int		i;

	for( i = 0; i < 2; i++ )
	{
		Edit_ToWorld( &way->ends[i], points[i] );
		Edit_Rims( &way->ends[i], way, rims[i] );
		ends[i].points = (const vec3_t *)points[i];
		ends[i].rims = rims[i];
		ends[i].count = way->ends[i].count;
	}
	return Shape_Tunnel( &ends[0], &ends[1], (const vec3_t *)way->path, way->numpath, way->walls, closed ? WATER_OVERLAP : 0.0f, closed, out, maxfaces );
}

static void Edit_PutFace( int face, const shape_face_t *f, int flags )
{
	Mod_EditFace( now.world, face, f->v, f->uv, f->texture, flags );
}

// Sky and invisible walls that a tunnel goes through get a hole there
static int Edit_CutSky( int way, byte *hidden, int used )
{
	shape_box_t	box;
	int		part, i, j, k;

	for( part = 0; Shape_TunnelBox( part, &box ); part++ )
	{
		const int	added = now.layout.firstspare + used;

		// the openings are walls themselves, and what is flush with them stays
		if( part == 0 ) box.dist[1] -= 0.5f;
		if( part == doc.ways[way].numpath ) box.dist[0] -= 0.5f;
		for( i = 0; i < added; i++ )
		{
			const msurface_t	*surf = &now.world->surfaces[i];
			const int		flags = i < now.layout.firstspare ? now.flags[i] : surf->texinfo->flags;
			vec3_t		v[3], left[64][3];
			int		pieces;

			if( i < now.layout.firstspare ? hidden[i] : ( flags & HIDDEN ) == HIDDEN ) continue;
			if( !FBitSet( surf->flags, SURF_DRAWSKY ) && !FBitSet( flags, TEX_CLIP )) continue;
			Edit_FacePoints( now.world, i, v );
			pieces = Shape_CutBox( (const vec3_t *)v, &box, left, ARRAYSIZE( left ));
			if( pieces < 0 || used + pieces > now.layout.numspare ) continue;
			for( j = 0; j < pieces; j++ )
			{
				shape_face_t	f;

				memcpy( f.v, left[j], sizeof( f.v ));
				f.texture = 0;
				while( f.texture < now.world->numtextures - 1 && now.world->textures[f.texture] != surf->texinfo->texture ) f.texture++;
				for( k = 0; k < 3; k++ )
				{
					f.uv[k][0] = DotProduct( f.v[k], surf->texinfo->vecs[0] ) + surf->texinfo->vecs[0][3];
					f.uv[k][1] = DotProduct( f.v[k], surf->texinfo->vecs[1] ) + surf->texinfo->vecs[1][3];
				}
				Edit_PutFace( now.layout.firstspare + used++, &f, flags & ~TEX_SPECIAL );
			}
			if( i < now.layout.firstspare ) hidden[i] = 1;
			else Mod_EditFace( now.world, i, NULL, NULL, 0, 0 );
		}
	}
	return used;
}

static void Edit_SetModel( int number, int first, int count )
{
	model_t	*mod = Edit_Model( number );
	dmodel_t	*sub = &now.world->submodels[number];
	mesh_t	*mesh;
	int	i;

	mod->firstmodelsurface = sub->firstface = first;
	mod->nummodelsurfaces = sub->numfaces = count;
	ClearBounds( mod->mins, mod->maxs );
	for( i = first; i < first + count; i++ )
	{
		AddPointToBounds( mod->surfaces[i].info->mins, mod->mins, mod->maxs );
		AddPointToBounds( mod->surfaces[i].info->maxs, mod->mins, mod->maxs );
	}
	if( !count )
	{
		VectorClear( mod->mins );
		VectorClear( mod->maxs );
	}
	for( i = 0; i < 3; i++ )
	{
		mod->mins[i] -= 1.0f;
		mod->maxs[i] += 1.0f;
	}
	VectorCopy( mod->mins, sub->mins );
	VectorCopy( mod->maxs, sub->maxs );
	mod->radius = RadiusFromBounds( mod->mins, mod->maxs );
	mod->flags |= MODEL_LIQUID;
	mesh = Mesh_ForHull( &mod->hulls[0] );
	if( mesh ) Mesh_RebuildPart( mesh, 0, mod, 0, count );
}

// "key=value;" as lines of an entity
static void Edit_WriteLike( char *out, size_t size, const char *like )
{
	while( *like )
	{
		const char	*is = Q_strchr( like, '=' ), *end = Q_strchr( like, ';' );

		if( !is || !end || is > end ) break;
		Q_strncat( out, va( "\"%.*s\" \"%.*s\"\n", (int)( is - like ), like, (int)( end - is - 1 ), is + 1 ), size );
		like = end + 1;
	}
}

static const char *Edit_WaterText( int model, const char *like )
{
	static char	text[1024];

	Q_snprintf( text, sizeof( text ), "{\n\"classname\" \"func_water\"\n\"model\" \"*%i\"\n\"origin\" \"0 0 0\"\n", model );
	Edit_WriteLike( text, sizeof( text ), like );
	if( !Q_strstr( like, "skin=" )) Q_strncat( text, "\"skin\" \"-3\"\n", sizeof( text ));
	Q_strncat( text, "}\n", sizeof( text ));
	return text;
}

// ways with water, then holes in water
static const char *Edit_VolumeLike( int index )
{
	int	i;

	for( i = 0; i < doc.numways; i++ )
		if( doc.ways[i].water && !index-- ) return doc.ways[i].like;
	for( i = 0; i < doc.numpatches; i++ )
		if( doc.patches[i].water && !index-- ) return doc.patches[i].like;
	return NULL;
}

int MapEdit_NumVolumes( void )
{
	int	count = 0;

	while( Edit_VolumeLike( count )) count++;
	return count;
}

const char *MapEdit_VolumeEntity( int index, int model )
{
	return Edit_WaterText( model, Edit_VolumeLike( index ));
}

static void Edit_PutVolumes( qboolean loading )
{
	static shape_face_t	faces[EDIT_MAX_FACES];
	int		used = 0, volume = 0, before = now.numvolumes, i, j, w, count;
	const int		first = now.layout.firstwater;

	for( i = 0; i < doc.numways && volume < now.layout.nummodels; i++ )
	{
		const edit_way_t	*way = &doc.ways[i];
		const int		liquid = Edit_Texture( way->liquid );

		if( !way->water ) continue;
		count = Edit_Tunnel( way, true, faces, EDIT_MAX_FACES );
		count = Shape_CutLevel( faces, count, EDIT_MAX_FACES, way->level, liquid );
		count = Q_min( count, now.layout.numwater - used );
		for( j = 0; j < count; j++ )
		{
			const qboolean	surface = faces[j].texture >= 0;

			if( !surface ) faces[j].texture = Q_max( liquid, 0 );
			Edit_PutFace( first + used + j, &faces[j], surface ? 0 : TEX_NODRAW );
		}
		Edit_SetModel( now.layout.firstmodel + volume, first + used, count );
		used += count;
		volume++;
	}
	// a hole in water: once to look at, and once as a part of that water, for who swims
	for( i = 0; i < doc.numpatches && volume < now.layout.nummodels; i++ )
	{
		const edit_patch_t	*p = &doc.patches[i];

		if( !p->water ) continue;
		count = Q_min( Edit_Patch( &p->edge, faces, EDIT_MAX_FACES ), now.layout.numwater - used );
		for( j = 0; j < count; j++ )
		{
			if( faces[j].texture < 0 ) faces[j].texture = Q_max( Edit_Texture( p->liquid ), 0 );
			Edit_PutFace( first + used + j, &faces[j], 0 );
		}
		Edit_SetModel( now.layout.firstmodel + volume, first + used, count );
		used += count;
		volume++;
	}
	for( w = 0; w < edit.numwaters; w++ )
	{
		model_t	*mod = Edit_Model( edit.waters[w].model );
		mesh_t	*mesh = Mesh_ForHull( &mod->hulls[0] );
		const int	start = used;

		for( i = 0; mesh && i < doc.numpatches; i++ )
		{
			vec3_t	p;

			if( !doc.patches[i].water ) continue;
			VectorAdd( doc.patches[i].edge.points[0], Edit_Offset( doc.patches[i].edge.zone ), p );
			if( Edit_WaterOf( p ) != &edit.waters[w] ) continue;
			count = Q_min( Edit_Patch( &doc.patches[i].edge, faces, EDIT_MAX_FACES ), now.layout.numwater - used );
			for( j = 0; j < count; j++ )
			{
				int	k;

				for( k = 0; k < 3; k++ )
					VectorSubtract( faces[j].v[k], edit.waters[w].origin, faces[j].v[k] );
				faces[j].texture = 0;
				Edit_PutFace( first + used++, &faces[j], 0 );
			}
		}
		if( !mesh || ( used == start && !Mesh_HasPart( mesh, 1 ))) continue;
		if( !Mesh_HasPart( mesh, 1 )) Mesh_Join( mesh, Mesh_BuildPart( now.world->mempool, mod, start - mod->firstmodelsurface, used - start ));
		else Mesh_RebuildPart( mesh, 1, mod, start - mod->firstmodelsurface, used - start );
	}
	if( used && !loading ) Mod_EditPolys( now.world, first, used );
	for( i = volume; i < before; i++ )
		Edit_SetModel( now.layout.firstmodel + i, first, 0 );
	now.numvolumes = volume;
	if( loading ) return;
	for( i = 0; i < Q_max( volume, before ); i++ )
		SV_EditWater( now.layout.firstmodel + i, i < volume ? MapEdit_VolumeEntity( i, now.layout.firstmodel + i ) : NULL );
}

// what the renderer gets in every frame, and what it keeps
static void Edit_TellRenderer( qboolean rebuild )
{
	int	ranges[MAP_MAX_ZONES + 2][2], count = 0, i;

	if( !now.world || !ref.initialized || !ref.dllFuncs.RT_MapPieces ) return;
	for( i = 0; i < now.layout.numzones; i++ )
	{
		if( !now.live[i] ) continue;
		ranges[count][0] = now.layout.zones[i].firstface;
		ranges[count++][1] = now.layout.zones[i].numfaces;
	}
	if( now.live[MAP_MAX_ZONES] )
	{
		ranges[count][0] = now.layout.firstspare;
		ranges[count++][1] = now.layout.numspare + now.layout.numprop - EDIT_GHOST_FACES;
	}
	if( now.ghost.count )
	{
		ranges[count][0] = now.ghost.first;
		ranges[count++][1] = now.ghost.count;
	}
	ref.dllFuncs.RT_MapPieces((const int (*)[2])ranges, count, now.layout.firstspare, now.editing, rebuild );
}

// the text of the entities has their places: for lamps, plants, and what is made from it later
static void Edit_MoveText( void )
{
	const char	*in = now.world->entities, *block;
	edit_text_t	t = { NULL };
	qboolean		any = false;
	int		i;

	for( i = 0; i < doc.numzones; i++ )
		if( !VectorCompare( now.offsets[i], now.entities[i] )) any = true;
	if( !any && !now.textold ) return;
	now.textold = false;

	while(( block = Q_strchr( in, '{' )) != NULL )
	{
		const char	*end = Q_strchr( block, '}' ), *zone, *origin, *number;
		size_t		room;

		if( !end ) break;
		room = t.size + ( end - block ) + 128;
		if( room > t.room )
		{
			t.room = Q_max( t.room * 2, room + 65536 );
			t.text = Z_Realloc( t.text, t.room );
		}
		zone = Q_strstr( block, "\"_zone\" \"" );
		origin = Q_strstr( block, "\"origin\" \"" );
		if( zone && zone < end && origin && origin < end )
		{
			char	name[32];
			int	z;

			Q_strncpy( name, zone + 9, sizeof( name ));
			if( Q_strchr( name, '"' )) *Q_strchr( name, '"' ) = 0;
			z = Edit_ZoneByName( name );
			number = Q_strstr( block, "\"_object\" \"" );
			if( number && number < end && Q_atoi( number + 11 ) < now.numobjects )
			{
				const int		object = Q_atoi( number + 11 );
				const char	*rest = Q_strchr( origin + 10, '"' );
				vec3_t		p, angles;

				Edit_ObjectPlace( object, now.objects[object].moved ? &now.objects[object].move : NULL, p, angles );
				if( now.objects[object].moved && now.objects[object].move.gone ) VectorSet( p, 0.0f, 0.0f, -1000000.0f );	// a lamp nobody sees, until the next start
				memcpy( t.text + t.size, block, origin - block );
				t.size += origin - block;
				t.size += Q_snprintf( t.text + t.size, 96, "\"origin\" \"%.7g %.7g %.7g", p[0], p[1], p[2] );
				block = rest;
			}
			else if( z >= 0 && !VectorCompare( now.offsets[z], now.entities[z] ))
			{
				vec3_t		p;
				const char	*rest = Q_strchr( origin + 10, '"' );

				Q_atov( p, origin + 10, 3 );
				VectorAdd( p, now.offsets[z], p );
				VectorSubtract( p, now.entities[z], p );
				memcpy( t.text + t.size, block, origin - block );
				t.size += origin - block;
				t.size += Q_snprintf( t.text + t.size, 96, "\"origin\" \"%.7g %.7g %.7g", p[0], p[1], p[2] );
				block = rest;
			}
		}
		memcpy( t.text + t.size, block, end + 1 - block );
		t.size += end + 1 - block;
		t.text[t.size++] = '\n';
		in = end + 1;
	}
	if( t.text )
	{
		char	*old = now.world->entities, *text = Mem_Calloc( now.world->mempool, t.size + 1 );

		memcpy( text, t.text, t.size );
		now.world->entities = text;
		for( i = 1; i < now.world->numsubmodels; i++ )
			Edit_Model( i )->entities = text;
		Mem_Free( old );
		Z_Free( t.text );
	}
	for( i = 0; i < doc.numzones; i++ )
		VectorCopy( now.offsets[i], now.entities[i] );
	Edit_FindWaters();
}

/*
------------------------------------------------------------------------------
	things that are placed (mesh_asset.c). Those of the class "world" become faces of the world. The others are entities
	with a model of their own: its number is their "slot", so that a saved game finds it again
------------------------------------------------------------------------------
*/
// around the upright axis. Quarters are exact
static void Edit_Turn( const vec3_t in, float turn, vec3_t out )
{
	const float	quarters = turn / 90.0f;
	float		cs = cosf( DEG2RAD( turn )), sn = sinf( DEG2RAD( turn )), x = in[0];

	if( fabsf( quarters - Q_rint( quarters )) < 0.0001f )
	{
		cs = Q_rint( cs );
		sn = Q_rint( sn );
	}
	out[0] = cs * x - sn * in[1];
	out[1] = sn * x + cs * in[1];
	out[2] = in[2];
}

static float Edit_Degrees( float turn )
{
	turn = fmodf( turn, 360.0f );
	return turn < 0.0f ? turn + 360.0f : turn;
}

static asset_t *Edit_Asset( const edit_prop_t *prop )
{
	return Asset_Get( Asset_Find( prop->asset ));
}

static void Edit_PropPlace( const edit_prop_t *prop, vec3_t out )
{
	VectorAdd( prop->origin, Edit_Offset( prop->zone ), out );
}

static void Edit_PropBox( const asset_t *a, float turn, vec3_t mins, vec3_t maxs )
{
	int	i;

	ClearBounds( mins, maxs );
	for( i = 0; i < 8; i++ )
	{
		vec3_t	p = { i & 1 ? a->maxs[0] : a->mins[0], i & 2 ? a->maxs[1] : a->mins[1], i & 4 ? a->maxs[2] : a->mins[2] };

		Edit_Turn( p, turn, p );
		AddPointToBounds( p, mins, maxs );
	}
}

// a picture that the file of the map does not have, for mesh_export.c
const dmappicture_t *MapEdit_Picture( int texture, const byte **bytes )
{
	static dmappicture_t	picture;
	const asset_texture_t	*t;

	if( texture < now.filetextures || texture - now.filetextures >= EDIT_MAX_TEXTURES ) return NULL;
	t = now.pictures[texture - now.filetextures];
	*bytes = t->bytes;
	picture.size = t->size;
	memcpy( picture.color, t->color, sizeof( picture.color ));
	Q_strncpy( picture.extension, t->extension, sizeof( picture.extension ));
	return &picture;
}

static qboolean Edit_SamePicture( int texture, const asset_texture_t *t )
{
	const map_layout_t	*layout = Map_Layout( now.world->name );
	const dmappicture_t	*picture;
	const byte		*bytes;

	picture = MapEdit_Picture( texture, &bytes );
	if( !picture )
	{
		const dextrahdr_t	*extra;

		if( !layout ) return false;
		extra = (const dextrahdr_t *)( layout->bsp + sizeof( dheader_t ));
		bytes = layout->bsp + extra->lumps[LUMP_MAPPICTURES].fileofs;
		picture = (const dmappicture_t *)bytes + texture;
		bytes += picture->offset;
	}
	return picture->size == t->size && !memcmp( picture->color, t->color, 3 ) && ( !t->size || !memcmp( bytes, t->bytes, t->size ));
}

// the shape and the textures of it, for this map
static qboolean Edit_UseAsset( asset_t *a )
{
	int	i, j;

	if( !a || !Asset_Load( a )) return false;
	for( i = 0; i < a->numtextures; i++ )
	{
		asset_texture_t	*t = &a->textures[i];
		char		name[16];
		int		same = 0;

		if( t->number >= 0 || !t->width ) continue;
		Q_strncpy( name, t->name, sizeof( name ));
		for( j = 0; j < now.world->numtextures; j++ )
		{
			const texture_t	*other = now.world->textures[j];

			if( !other || Q_stricmp( other->name, name )) continue;
			// those of the game are known by their name. Others may be called "Material" twice
			if( other->width == t->width && other->height == t->height && ( !a->own || Edit_SamePicture( j, t ))) break;
			Q_snprintf( name, sizeof( name ), "%.11s.%03i", t->name, ++same );
			j = -1;
		}
		if( j == now.world->numtextures )
		{
			if( j - now.filetextures >= EDIT_MAX_TEXTURES )
			{
				t->number = 0;
				continue;
			}
			now.pictures[j - now.filetextures] = t;
			j = Mod_AddTexture( now.world, name, t->width, t->height, t->extension, t->bytes, t->size, t->color );
		}
		t->number = j;
	}
	return true;
}

// pivot: what the faces are measured from, or NULL
static void Edit_PutAsset( const asset_t *a, const vec3_t origin, float turn, const float *pivot, int first, int flags )
{
	int	i, j;

	for( i = 0; i < a->numfaces; i++ )
	{
		const asset_texture_t	*t = &a->textures[a->faces[i].texture];
		shape_face_t		f = a->faces[i];

		for( j = 0; j < 3; j++ )
		{
			if( pivot ) VectorSubtract( f.v[j], pivot, f.v[j] );
			Edit_Turn( f.v[j], turn, f.v[j] );
			VectorAdd( f.v[j], origin, f.v[j] );
		}
		f.texture = t->number;
		Edit_PutFace( first + i, &f, flags | t->flags );
	}
}

static void Edit_ClearFaces( int first, int count )
{
	int	i;

	for( i = first; i < first + count; i++ )
		Mod_EditFace( now.world, i, NULL, NULL, 0, 0 );
}

// what one key of it is: its own, or that of the asset
static const char *Edit_PropKey( const edit_prop_t *prop, const asset_t *a, const char *key )
{
	const char	*own = Asset_Key( prop->keys, key );

	return own ? own : Asset_Key( a->keys, key );
}

static void Edit_WriteKeys( char *out, size_t size, const char *keys, const char *without )
{
	while( *keys )
	{
		const char	*is = Q_strchr( keys, '=' ), *end = Q_strchr( keys, ';' );
		char		key[64];

		if( !is || !end || is > end ) break;
		Q_strncpy( key, keys, Q_min( sizeof( key ), (size_t)( is - keys + 1 )));
		// what is written elsewhere, and what is only for the editor
		if( Q_strcmp( key, "angle" ) && Q_strcmp( key, "angles" ) && Q_strcmp( key, "lamp" ) && !( without && Asset_Key( without, key )))
			Q_strncat( out, va( "\"%s\" \"%.*s\"\n", key, (int)( end - is - 1 ), is + 1 ), size );
		keys = end + 1;
	}
}

int MapEdit_NumProps( void )
{
	return doc.numprops;
}

const char *MapEdit_PropEntity( int index, int firstslot )
{
	static char		text[2048];
	const edit_prop_t	*prop = &doc.props[index];
	const asset_t	*a = prop->slot >= 0 ? Edit_Asset( prop ) : NULL;
	const char	*angle;
	vec3_t		origin, pivot;

	if( !a ) return NULL;
	Edit_PropPlace( prop, origin );
	Edit_Turn( a->pivot, prop->turn, pivot );
	VectorAdd( origin, pivot, origin );
	if( Edit_IsTree( a )) Q_snprintf( text, sizeof( text ), "{\n\"classname\" \"%s\"\n\"origin\" \"%.7g %.7g %.7g\"\n\"_prop\" \"%i\"\n", a->classname, origin[0], origin[1], origin[2], prop->slot );
	else Q_snprintf( text, sizeof( text ), "{\n\"classname\" \"%s\"\n\"model\" \"*%i\"\n\"origin\" \"%.7g %.7g %.7g\"\n\"_prop\" \"%i\"\n", a->classname,
		firstslot + prop->slot, origin[0], origin[1], origin[2], prop->slot );
	if( prop->zone >= 0 ) Q_strncat( text, va( "\"_zone\" \"%s\"\n", doc.zones[prop->zone].name ), sizeof( text ));
	// the model is turned already. The angle says where a door goes; -1 and -2 are up and down
	angle = Edit_PropKey( prop, a, "angle" );
	if( angle ) Q_strncat( text, va( "\"angle\" \"%.6g\"\n", Q_atof( angle ) < 0.0f ? Q_atof( angle ) : Edit_Degrees( Q_atof( angle ) + prop->turn )), sizeof( text ));
	Edit_WriteKeys( text, sizeof( text ), a->keys, prop->keys );
	Edit_WriteKeys( text, sizeof( text ), prop->keys, NULL );
	Q_strncat( text, "}\n", sizeof( text ));
	return text;
}

int MapEdit_PropFaces( int index, int *first, int *zone, const char **name )
{
	*zone = doc.props[index].zone;
	*name = doc.props[index].asset;
	*first = now.props[index].first;
	return doc.props[index].slot < 0 ? now.props[index].count : 0;
}

static void Edit_LampText( edit_text_t *t, const asset_t *a, const vec3_t origin, float turn, int zone, const char *lamp )
{
	const float	scale = lamp ? Q_atof( lamp ) : 1.0f;
	int		i;

	for( i = 0; i < a->numlights && scale > 0.0f; i++ )
	{
		const asset_light_t	*l = &a->lights[i];
		vec3_t		p;

		Edit_Turn( l->at, turn, p );
		VectorAdd( p, origin, p );
		Text_Add( t, "{\n\"classname\" \"%s\"\n\"origin\" \"%.7g %.7g %.7g\"\n\"_light\" \"%.4g %.4g %.4g %.6g\"\n\"_radius\" \"%.4g\"\n", l->cones[1] > 0.0f ? "light_spot" : "light",
			p[0], p[1], p[2], l->color[0], l->color[1], l->color[2], l->strength * scale, l->radius );
		if( zone >= 0 ) Text_Add( t, "\"_zone\" \"%s\"\n", doc.zones[zone].name );
		if( l->style ) Text_Add( t, "\"style\" \"%i\"\n", l->style );
		if( l->cones[1] > 0.0f )
		{
			vec3_t	forward;

			Edit_Turn( l->forward, turn, forward );
			Text_Add( t, "\"pitch\" \"%.4g\"\n\"angle\" \"%.4g\"\n\"_cone\" \"%.4g\"\n\"_cone2\" \"%.4g\"\n", RAD2DEG( asinf( bound( -1.0f, forward[2], 1.0f ))),
				Edit_Degrees( RAD2DEG( atan2f( forward[1], forward[0] ))), l->cones[0], l->cones[1] );
		}
		Text_Add( t, "}\n" );
	}
}

const char *MapEdit_PropLights( qboolean preview )
{
	static edit_text_t	t;
	int		i;

	t.size = 0;
	Text_Add( &t, "\n" );
	for( i = 0; i < doc.numprops; i++ )
	{
		const edit_prop_t	*prop = &doc.props[i];
		const asset_t	*a = Edit_Asset( prop );
		vec3_t		origin;

		if( !a || ( preview && i == edit.moving )) continue;
		Edit_PropPlace( prop, origin );
		Edit_LampText( &t, a, origin, prop->turn, prop->zone, Asset_Key( prop->keys, "lamp" ));
	}
	if( preview && edit.ghost.shown )
		Edit_LampText( &t, Asset_Get( edit.ghost.asset ), edit.ghost.origin, edit.ghost.turn, -1, Asset_Key( edit.ghost.keys, "lamp" ));
	return t.text;
}

static void Edit_TellLights( void )
{
	if( ref.initialized && ref.dllFuncs.RT_PlacedLights ) ref.dllFuncs.RT_PlacedLights( MapEdit_PropLights( true ));
}

static void Edit_SetPart( int number, int first, int count )
{
	model_t	*mod = Edit_Model( number );
	int	i;

	Edit_SetModel( number, first, count );
	ClearBits( mod->flags, MODEL_LIQUID|MODEL_TRANSPARENT|MODEL_CONVEYOR );
	SetBits( mod->flags, MODEL_HAS_ORIGIN );
	for( i = first; i < first + count; i++ )
	{
		if( FBitSet( mod->surfaces[i].flags, SURF_CONVEYOR )) SetBits( mod->flags, MODEL_CONVEYOR );
		if( FBitSet( mod->surfaces[i].flags, SURF_TRANSPARENT )) SetBits( mod->flags, MODEL_TRANSPARENT );
		if( FBitSet( mod->surfaces[i].flags, SURF_DRAWTURB )) SetBits( mod->flags, MODEL_LIQUID );
	}
}

static qboolean Edit_SameProp( const edit_prop_t *a, const edit_prop_t *b )
{
	return !Q_strcmp( a->asset, b->asset ) && !Q_strcmp( a->keys, b->keys ) && a->zone == b->zone && VectorCompareEpsilon( a->origin, b->origin, 0.001f )
		&& fabsf( a->turn - b->turn ) < 0.001f;
}

// Only what is different from before. Returns whether walls are
static qboolean Edit_PutProps( qboolean loading )
{
	const int		room = now.layout.numprop - EDIT_GHOST_FACES;
	int		i, used = 0, parts = 0, bySlot[MAP_MAX_SLOTS];
	qboolean		changed = false;

	if( !doc.numprops && !now.numpropfaces && !now.numparts ) return false;
	for( i = 0; i < MAP_MAX_SLOTS; i++ ) bySlot[i] = -1;
	for( i = 0; i < doc.numprops; i++ )
	{
		const edit_prop_t	*prop = &doc.props[i];
		asset_t		*a = Edit_Asset( prop );
		edit_put_t	want = { NULL };

		if( prop->slot >= 0 )
		{
			bySlot[prop->slot] = i;
			now.props[i] = want;
			continue;
		}
		if( Edit_UseAsset( a ) && used + a->numfaces <= room )
		{
			want.asset = a;
			want.first = used + now.layout.firstprop;
			want.count = a->numfaces;
			want.turn = prop->turn;
			want.hidden = i == edit.moving;
			Edit_PropPlace( prop, want.origin );
		}
		else if( !now.props[i].asset ) Con_Printf( S_WARN "Map: %s: %s\n", prop->asset, a ? "there is no room left for it" : "it is not in the folder assets" );
		used += want.count;
		if( memcmp( &want, &now.props[i], sizeof( want )))
		{
			edit_put_t	was = now.props[i];
			vec3_t		delta;

			now.props[i] = want;
			changed = true;
			VectorSubtract( want.origin, was.origin, delta );
			VectorCopy( want.origin, was.origin );
			if( !loading && !want.hidden && !memcmp( &want, &was, sizeof( want )))
			{
				Mod_EditMove( now.world, want.first, want.count, delta );	// its area is moved
				continue;
			}
			if( want.hidden ) Edit_ClearFaces( want.first, want.count );
			else if( want.asset ) Edit_PutAsset( a, want.origin, want.turn, NULL, want.first, a->solid ? 0 : TEX_NOTSOLID );
			if( !loading ) Mod_EditPolys( now.world, want.first, want.count );
		}
	}
	for( ; i < EDIT_MAX_PROPS && now.props[i].asset; i++ ) memset( &now.props[i], 0, sizeof( now.props[i] ));
	if( used != now.numpropfaces ) changed = true;
	if( changed )
	{
		if( used < now.numpropfaces )
		{
			Edit_ClearFaces( now.layout.firstprop + used, now.numpropfaces - used );
			if( !loading ) Mod_EditPolys( now.world, now.layout.firstprop + used, now.numpropfaces - used );
		}
		now.numpropfaces = used;
	}

	used = 0;
	for( i = 0; i < MAP_MAX_SLOTS; i++ )
	{
		edit_slot_t	*slot = &now.slots[i];
		edit_prop_t	want;
		edit_put_t	put = { NULL };
		asset_t		*a;

		memset( &want, 0, sizeof( want ));
		if( bySlot[i] >= 0 && bySlot[i] != edit.moving ) want = doc.props[bySlot[i]];
		a = want.asset[0] ? Edit_Asset( &want ) : NULL;
		if( !a ) memset( &want, 0, sizeof( want ));
		else
		{
			if( !Edit_UseAsset( a ) || used + a->numfaces > now.layout.numpart )
			{
				if( !slot->failed ) Con_Printf( S_WARN "Map: %s: there is no room left for it\n", want.asset );
				memset( &want, 0, sizeof( want ));
				a = NULL;
				slot->failed = true;
			}
			else
			{
				put.asset = a;
				put.first = used + now.layout.firstpart;
				put.count = a->numfaces;
				put.turn = want.turn;
			}
		}
		used += put.count;
		if( memcmp( &put, &slot->put, sizeof( put )))
		{
			slot->put = put;
			if( put.count )
			{
				Edit_PutAsset( a, vec3_origin, put.turn, a->pivot, put.first, 0 );
				if( !loading ) Mod_EditPolys( now.world, put.first, put.count );
			}
			if( Edit_IsTree( a )) put.count = 0;	// the renderer draws it
			Edit_SetPart( now.layout.firstslot + i, put.count ? put.first : now.layout.firstpart, put.count );
			parts++;
		}
		// a new entity in the place of the old one. One that only moved with its area is where it should be already
		if( !Edit_SameProp( &want, &slot->is ))
		{
			if( Edit_IsTree( a ) || Edit_IsTree( slot->is.asset[0] ? Edit_Asset( &slot->is ) : NULL )) now.treesold = true;
			slot->is = want;
			if( !loading ) SV_EditProp( i, now.layout.firstslot + i, a ? MapEdit_PropEntity( bySlot[i], now.layout.firstslot ) : NULL );
		}
	}
	now.numparts = used;
	return changed;
}

// what follows the mouse. It is only seen: nothing collides with it
static void Edit_PutGhost( void )
{
	const int		first = now.layout.firstprop + now.layout.numprop - EDIT_GHOST_FACES;
	const double	start = Sys_DoubleTime();
	asset_t		*a = edit.ghost.shown ? Asset_Get( edit.ghost.asset ) : NULL;
	edit_put_t	want = { NULL };

	if( a && Edit_UseAsset( a ))
	{
		want.asset = a;
		want.first = first;
		want.count = a->numfaces;
		want.turn = edit.ghost.turn;
		VectorCopy( edit.ghost.origin, want.origin );
	}
	if( !memcmp( &want, &now.ghost, sizeof( want ))) return;
	if( want.count ) Edit_PutAsset( a, want.origin, want.turn, NULL, first, TEX_NOTSOLID );
	if( want.count < now.ghost.count ) Edit_ClearFaces( first + want.count, now.ghost.count - want.count );
	Mod_EditPolys( now.world, first, Q_max( want.count, now.ghost.count ));
	now.ghost = want;
	Edit_TellLights();
	Edit_TellRenderer( false );
	Edit_CountStep( start );
}

static void Edit_PutObjects( qboolean *rebuild );

static void Edit_WorldBounds( void )
{
	int	i;

	if( !now.layout.numzones ) return;
	ClearBounds( now.world->mins, now.world->maxs );
	for( i = 0; i <= now.layout.numzones + 1; i++ )
	{
		vec3_t	mins, maxs;

		Mesh_PartBounds( Mesh_ForHull( &now.world->hulls[0] ), i, mins, maxs );
		if( mins[0] > maxs[0] ) continue;
		AddPointToBounds( mins, now.world->mins, now.world->maxs );
		AddPointToBounds( maxs, now.world->mins, now.world->maxs );
	}
}

static void Edit_AddTree( char **at, size_t *room, const edit_tree_t *t, const vec3_t origin, float yaw )
{
	const int	used = Q_snprintf( *at, *room, "tree %s %.3f %.3f %.3f %.3f %.5g %.3f %u\n", t->kind, origin[0], origin[1], origin[2], yaw, t->scale, t->tall, t->seed );

	if( used <= 0 || (size_t)used >= *room ) return;
	*at += used;
	*room -= used;
}

static void Edit_TreeOfKeys( const char *assetkeys, const char *keys, edit_tree_t *t )
{
	const char	*names[] = { "tree", "scale", "tall", "seed", "trunk" };
	int		i;

	memset( t, 0, sizeof( *t ));
	t->object = -1;
	t->scale = 1.0f;
	for( i = 0; i < ARRAYSIZE( names ); i++ )
	{
		const char	*value = keys ? Asset_Key( keys, names[i] ) : NULL;

		if( !value ) value = Asset_Key( assetkeys, names[i] );
		if( !value ) continue;
		if( i == 0 ) Q_strncpy( t->kind, value, sizeof( t->kind ));
		else if( i == 1 ) t->scale = Q_atof( value );
		else if( i == 2 ) t->tall = Q_atof( value );
		else if( i == 3 ) t->seed = (uint)strtoul( value, NULL, 10 );
		else t->trunk = Q_atof( value );
	}
}

// the trees of the map: from its entities, once
static void Edit_FindTrees( void )
{
	char	*text = now.world->entities;
	string	key, value, classname, prop;
	edit_tree_t	t;
	int	room = 0;

	while(( text = COM_ParseFile( text, key, sizeof( key ))) != NULL )
	{
		if( key[0] == '{' )
		{
			classname[0] = prop[0] = '\0';
			memset( &t, 0, sizeof( t ));
			t.object = -1;
			t.scale = 1.0f;
			continue;
		}
		if( key[0] == '}' )
		{
			if( Q_strcmp( classname, TREE_CLASS ) || prop[0] || !t.kind[0] ) continue;
			if( now.numtrees == room )
			{
				room = room ? room * 2 : 1024;
				now.trees = Z_Realloc( now.trees, room * sizeof( *now.trees ));
			}
			if( t.object >= now.numobjects || !now.objects ) t.object = -1;
			if( t.object >= 0 ) now.objects[t.object].tree = now.numtrees + 1;
			now.trees[now.numtrees++] = t;
			continue;
		}
		if(( text = COM_ParseFile( text, value, sizeof( value ))) == NULL ) break;
		if( !Q_strcmp( key, "classname" )) Q_strncpy( classname, value, sizeof( classname ));
		else if( !Q_strcmp( key, "_prop" )) Q_strncpy( prop, value, sizeof( prop ));
		else if( !Q_strcmp( key, "_object" )) t.object = Q_atoi( value );
		else if( !Q_strcmp( key, "tree" )) Q_strncpy( t.kind, value, sizeof( t.kind ));
		else if( !Q_strcmp( key, "scale" )) t.scale = Q_atof( value );
		else if( !Q_strcmp( key, "tall" )) t.tall = Q_atof( value );
		else if( !Q_strcmp( key, "trunk" )) t.trunk = Q_atof( value );
		else if( !Q_strcmp( key, "seed" )) t.seed = (uint)strtoul( value, NULL, 10 );
		else if( !Q_strcmp( key, "origin" )) Q_atov( t.origin, value, 3 );
		else if( !Q_strcmp( key, "angles" )) Q_atov( t.angles, value, 3 );
	}
}

static qboolean Edit_IsTree( const asset_t *a )
{
	return a && !Q_strcmp( a->classname, TREE_CLASS );
}

// all trees as they stand now, for the renderer
static void Edit_TellTrees( void )
{
	const size_t	size = ( now.numtrees + doc.numprops ) * 128 + 1;
	char		*text, *at;
	size_t		room = size;
	int		i;

	if( !ref.initialized || !ref.dllFuncs.RT_PlacedTrees ) return;
	at = text = Z_Calloc( size );
	for( i = 0; i < now.numtrees; i++ )
	{
		const edit_tree_t	*t = &now.trees[i];
		vec3_t		origin, angles;

		VectorCopy( t->origin, origin );
		VectorCopy( t->angles, angles );
		if( t->object >= 0 )
		{
			const edit_object_t	*is = &now.objects[t->object];

			if( is->moved && is->move.gone ) continue;
			Edit_ObjectPlace( t->object, is->moved ? &is->move : NULL, origin, angles );
		}
		Edit_AddTree( &at, &room, t, origin, angles[1] );
	}
	for( i = 0; i < doc.numprops && now.editable; i++ )
	{
		const asset_t	*a = Edit_Asset( &doc.props[i] );
		edit_tree_t	t;
		vec3_t		origin;

		if( !Edit_IsTree( a ) || i == edit.moving ) continue;
		Edit_TreeOfKeys( a->keys, doc.props[i].keys, &t );
		Edit_PropPlace( &doc.props[i], origin );
		Edit_AddTree( &at, &room, &t, origin, doc.props[i].turn );
	}
	ref.dllFuncs.RT_PlacedTrees( text );
	Z_Free( text );
	now.treesold = false;
}

static void Edit_Put( qboolean loading )
{
	static shape_face_t	faces[EDIT_MAX_FACES];
	mesh_t		*mesh = loading ? NULL : Mesh_ForHull( &now.world->hulls[0] );
	byte		*hidden;
	qboolean		dirty[MAP_MAX_ZONES] = { false }, rebuild = false, water = loading, props;
	int		i, j, used = 0, count, before = now.numfaces;

	if( !loading )
	{
		MeshVis_Stop();	// it reads the triangles
		Nav_Stop();
		if( !now.editing )
		{
			now.editing = true;
			rebuild = true;	// without baked light from now on
		}
	}

	for( i = 0; i < now.layout.numzones; i++ )
	{
		const map_zone_t	*zone = &now.layout.zones[i];
		vec3_t		delta, mins, maxs;

		VectorSubtract( doc.zones[i].offset, now.offsets[i], delta );
		if( VectorIsNull( delta )) continue;
		Mesh_PartBounds( mesh, i, mins, maxs );
		Mod_EditMove( now.world, zone->firstface, zone->numfaces, delta );
		Mesh_MovePart( mesh, i, delta );
		SV_EditMoveZone( zone->name, mins, maxs, delta );
		VectorCopy( doc.zones[i].offset, now.offsets[i] );
		if( now.numtrees ) now.treesold = true;
		if( !now.live[i] ) now.live[i] = rebuild = true;
		for( j = 0; j < edit.numwaters; j++ )
			if( edit.waters[j].zone == i ) VectorAdd( edit.waters[j].origin, delta, edit.waters[j].origin );
	}

	// what is added, and what is gone because of it
	hidden = Z_Calloc( now.layout.firstspare + 1 );
	for( i = 0; i < doc.numways; i++ )
	{
		for( j = 0; j < 2; j++ )
			Edit_MarkCaps( &doc.ways[i].ends[j], Edit_Offset( doc.ways[i].ends[j].zone ), hidden );
	}
	for( i = 0; i < doc.numpatches; i++ )
	{
		if( doc.patches[i].water ) continue;
		count = Edit_Patch( &doc.patches[i].edge, faces, Q_min( EDIT_MAX_FACES, now.layout.numspare - used ));
		Edit_Plain( faces, count );
		for( j = 0; j < count; j++ )
			Edit_PutFace( now.layout.firstspare + used++, &faces[j], 0 );
	}
	for( i = 0; i < doc.numways; i++ )
	{
		count = Edit_Tunnel( &doc.ways[i], false, faces, Q_min( EDIT_MAX_FACES, now.layout.numspare - used ));
		Edit_Plain( faces, count );
		now.wayfaces[i] = count;
		for( j = 0; j < count; j++ )
			Edit_PutFace( now.layout.firstspare + used++, &faces[j], 0 );
		used = Edit_CutSky( i, hidden, used );
	}
	for( i = used; i < before; i++ )
		Mod_EditFace( now.world, now.layout.firstspare + i, NULL, NULL, 0, 0 );
	now.numfaces = used;
	if( used && !now.live[MAP_MAX_ZONES] && !loading ) now.live[MAP_MAX_ZONES] = rebuild = true;

	for( i = 0; i < now.layout.firstspare; i++ )
	{
		if( hidden[i] == now.hidden[i] ) continue;
		now.hidden[i] = hidden[i];
		Mod_EditFlags( now.world, i, hidden[i] ? now.flags[i] | HIDDEN : now.flags[i] );
		dirty[Edit_ZoneOfFace( i )] = true;
	}
	Z_Free( hidden );

	water |= now.numvolumes || MapEdit_NumVolumes();
	if( water ) Edit_PutVolumes( loading );
	props = Edit_PutProps( loading );
	if( !loading ) Edit_PutObjects( &rebuild );
	Edit_TellLights();
	now.geometry++;
	edit.serial++;
	if( loading ) return;	// the collision comes next

	for( i = 0; i < now.layout.numzones; i++ )
	{
		if( !dirty[i] ) continue;
		Mesh_RebuildPart( mesh, i, now.world, now.layout.zones[i].firstface, now.layout.zones[i].numfaces );
		if( !now.live[i] ) now.live[i] = rebuild = true;
	}
	if( used || before )
	{
		Mesh_RebuildPart( mesh, now.layout.numzones, now.world, now.layout.firstspare, used );
		Mod_EditPolys( now.world, now.layout.firstspare, Q_max( used, before ));
	}
	if( props )
	{
		Mesh_RebuildPart( mesh, now.layout.numzones + 1, now.world, now.layout.firstprop, now.numpropfaces );
		if( !now.live[MAP_MAX_ZONES] ) now.live[MAP_MAX_ZONES] = rebuild = true;
	}
	Edit_WorldBounds();
	Edit_TellRenderer( rebuild );
}

static void Edit_Apply( void )
{
	const double	start = Sys_DoubleTime();

	Edit_Put( false );
	Edit_CountStep( start );
}

// The window is still drawn while the next map is read, and must not look at names that are gone
void MapEdit_Detach( void )
{
	Edit_ForgetObjects();
	now.world = NULL;
	now.editable = false;
	now.layout.objects = NULL;
	now.layout.numobjects = now.layout.numzones = 0;
	edit.object = edit.pointed = edit.aimface = edit.aimprop = -1;
	edit.numgroup = edit.numholes = 0;
	edit.serial++;
}

qboolean MapEdit_ObjectName( int object, const char **name, const char **zone, vec3_t origin, vec3_t angles )
{
	if( object < 0 || object >= now.numobjects ) return false;
	*name = now.layout.objects[object].name;
	*zone = doc.zones[now.layout.objects[object].zone].name;
	Edit_ObjectPlace( object, now.objects[object].moved ? &now.objects[object].move : NULL, origin, angles );
	return true;
}

qboolean MapEdit_ObjectGone( int object )
{
	return now.objects[object].moved && now.objects[object].move.gone;
}

qboolean MapEdit_ZoneName( int zone, const char **name )
{
	if( !now.editable || zone >= doc.numzones ) return false;
	*name = doc.zones[zone].name;
	return true;
}

void MapEdit_Attach( model_t *world )
{
	const map_layout_t	*layout = Map_Layout( world->name );
	int		i;

	Edit_ForgetObjects();
	if( now.flags ) Z_Free( now.flags );
	if( now.hidden ) Z_Free( now.hidden );
	for( i = 0; i < edit.numundo; i++ ) Z_Free( edit.undo[i] );
	for( i = 0; i < edit.numredo; i++ ) Z_Free( edit.redo[i] );
	if( edit.before ) Z_Free( edit.before );
	if( edit.saved ) Z_Free( edit.saved );
	if( edit.holes ) Z_Free( edit.holes );
	Shape_FreeLoops( &edit.walls.loops );
	i = edit.serial;
	memset( &now, 0, sizeof( now ));
	memset( &edit, 0, sizeof( edit ));
	edit.serial = i + 1;
	edit.aimface = edit.moving = edit.aimprop = edit.lastprop = edit.ghost.asset = edit.object = edit.pointed = -1;
	Asset_NewMap();
	if( ref.initialized && ref.dllFuncs.RT_PlacedLights ) ref.dllFuncs.RT_PlacedLights( NULL );
	if( ref.initialized && ref.dllFuncs.RT_PlacedTrees ) ref.dllFuncs.RT_PlacedTrees( NULL );
	if( ref.initialized && ref.dllFuncs.RT_MapPieces ) ref.dllFuncs.RT_MapPieces( NULL, 0, 0, false, false );
	if( !layout ) return;

	now.world = world;
	now.layout = *layout;
	now.editable = layout->numspare > 0;
	Q_strncpy( now.map, world->name + 5, sizeof( now.map ));
	COM_StripExtension( now.map );
	if( !now.editable )
	{
		memset( &doc, 0, sizeof( doc ));
		Edit_FindWaters();
		Edit_FindTrees();
		Edit_TellTrees();
		return;
	}
	for( i = 0; i < doc.numzones; i++ )
	{
		VectorCopy( doc.zones[i].offset, now.offsets[i] );
		VectorCopy( doc.zones[i].offset, now.entities[i] );
	}
	now.flags = Z_Malloc( now.layout.firstspare * sizeof( word ) + 1 );
	now.hidden = Z_Calloc( now.layout.firstspare + 1 );
	for( i = 0; i < now.layout.firstspare; i++ )
		now.flags[i] = world->surfaces[i].texinfo->flags;
	if( refState.max_surfaces < EDIT_MAX_FACES )
	{
		refState.draw_surfaces = Z_Realloc( refState.draw_surfaces, EDIT_MAX_FACES * sizeof( sortedface_t ));
		refState.max_surfaces = EDIT_MAX_FACES;
	}
	Edit_FindWaters();
	now.filetextures = world->numtextures;
	Edit_KnowObjects();
	Edit_FindTrees();
	Edit_TellTrees();
	Edit_Put( true );
	Mod_EditPolys( world, now.layout.firstwater, now.layout.numwater + now.layout.numpart );	// the renderer does it for the others when the map starts
	edit.saved = Edit_Write();
}

mesh_t *MapEdit_BuildCollision( model_t *world )
{
	mesh_t	*mesh;
	int	i;

	if( !now.editable || now.world != world ) return Mesh_Build( world->mempool, world );
	mesh = Mesh_BuildPart( world->mempool, world, now.layout.zones[0].firstface, now.layout.zones[0].numfaces );
	for( i = 1; i < now.layout.numzones; i++ )
		Mesh_Join( mesh, Mesh_BuildPart( world->mempool, world, now.layout.zones[i].firstface, now.layout.zones[i].numfaces ));
	Mesh_Join( mesh, Mesh_BuildPart( world->mempool, world, now.layout.firstspare, now.numfaces ));
	Mesh_Join( mesh, Mesh_BuildPart( world->mempool, world, now.layout.firstprop, now.numpropfaces ));
	return mesh;
}

/*
------------------------------------------------------------------------------
	undo, saving
------------------------------------------------------------------------------
*/
static void Edit_Push( char **list, char (*texts)[64], int *count, char *state, const char *text )
{
	if( *count == EDIT_MAX_UNDO )
	{
		Z_Free( list[0] );
		memmove( list, list + 1, ( EDIT_MAX_UNDO - 1 ) * sizeof( *list ));
		memmove( texts, texts + 1, ( EDIT_MAX_UNDO - 1 ) * sizeof( *texts ));
		( *count )--;
	}
	list[*count] = state;
	Q_strncpy( texts[*count], text, sizeof( *texts ));
	( *count )++;
}

static qboolean Edit_Save( void )
{
	char	path[MAX_QPATH], *text;

	Q_snprintf( path, sizeof( path ), "maps/%s/source/map.json", now.map );
	text = Edit_Write();
	if( edit.saved && !Q_strcmp( text, edit.saved ))
	{
		Z_Free( text );
		return true;
	}
	// first next to it: a full disk must not cost the old one
	if( !FS_WriteFile( va( "maps/%s/source/map.new", now.map ), text, Q_strlen( text )))
	{
		Edit_Say( "cannot write %s", path );
		Z_Free( text );
		return false;
	}
	FS_Delete( va( "maps/%s/source/map.bak", now.map ));
	FS_Rename( path, va( "maps/%s/source/map.bak", now.map ));
	if( !FS_Rename( va( "maps/%s/source/map.new", now.map ), path )) FS_WriteFile( path, text, Q_strlen( text ));
	if( edit.saved ) Z_Free( edit.saved );
	edit.saved = text;
	Map_Forget();
	return true;
}

// Before anything is changed. Until Edit_Done it is one step
static void Edit_Begin( void )
{
	if( !edit.before ) edit.before = Edit_Write();
}

static void Edit_Done( const char *what )
{
	char	*after;
	int	i;

	if( !edit.before ) return;
	Edit_ObjectCollision();
	if( edit.ghost.pulled )
	{
		edit.ghost.pulled = false;
		Edit_GhostOff();
	}
	if( edit.steps ) Con_Reportf( "Map: %i steps, %.1f ms each, the longest %.1f ms\n", edit.steps, edit.time * 1000.0 / edit.steps, edit.longest * 1000.0 );
	edit.steps = 0;
	edit.time = edit.longest = 0.0;
	after = Edit_Write();
	if( Q_strcmp( edit.before, after ))
	{
		Edit_Push( edit.undo, edit.undotext, &edit.numundo, edit.before, what );
		for( i = 0; i < edit.numredo; i++ ) Z_Free( edit.redo[i] );
		edit.numredo = 0;
		Edit_MoveText();
		Edit_Save();
		if( edit.searched ) edit.searched = false, edit.numholes = 0;
		if( now.treesold ) Edit_TellTrees();	// growing them again takes a moment: not while something is dragged
	if( ref.initialized && ref.dllFuncs.RT_MapEntities ) ref.dllFuncs.RT_MapEntities();
	}
	else Z_Free( edit.before );
	edit.before = NULL;
	edit.serial++;
	Z_Free( after );
}

static void Edit_Step( qboolean back )
{
	char	**from = back ? edit.undo : edit.redo, (*fromtext)[64] = back ? edit.undotext : edit.redotext;
	int	*count = back ? &edit.numundo : &edit.numredo;
	char	*state, *present, what[64];

	if( edit.moving >= 0 ) Edit_GhostOff();
	if( edit.before ) Edit_Done( "change" );
	if( !*count )
	{
		Edit_Say( back ? "nothing to undo" : "nothing to redo" );
		return;
	}
	( *count )--;
	state = from[*count];
	Q_strncpy( what, fromtext[*count], sizeof( what ));
	present = Edit_Write();
	if( !Edit_Read( state )) Edit_Read( present );
	if( back ) Edit_Push( edit.redo, edit.redotext, &edit.numredo, present, what );
	else Edit_Push( edit.undo, edit.undotext, &edit.numundo, present, what );
	Z_Free( state );
	edit.hovers = edit.chooses = edit.searched = false;
	edit.numholes = edit.numtaken = 0;
	edit.aimprop = edit.lastprop = -1;
	Edit_Apply();
	Edit_ObjectCollision();
	Edit_MoveText();
	Edit_Save();
	if( now.treesold ) Edit_TellTrees();	// growing them again takes a moment: not while something is dragged
	if( ref.initialized && ref.dllFuncs.RT_MapEntities ) ref.dllFuncs.RT_MapEntities();
	Edit_Say( back ? "undone: %s" : "redone: %s", what );
}

/*
------------------------------------------------------------------------------
	tools
------------------------------------------------------------------------------
*/
static void Edit_MoveZoneTo( int zone, const vec3_t offset )
{
	vec3_t	delta;
	int	i, j;

	VectorSubtract( offset, doc.zones[zone].offset, delta );
	if( VectorIsNull( delta )) return;
	Edit_Begin();
	VectorCopy( offset, doc.zones[zone].offset );
	// the tunnels follow: the more, the nearer that end is
	for( i = 0; i < doc.numways; i++ )
	{
		edit_way_t	*way = &doc.ways[i];

		for( j = 0; j < way->numpath; j++ )
		{
			const float	part = ( j + 1.0f ) / ( way->numpath + 1.0f );
			const float	share = ( way->ends[0].zone == zone ? 1.0f - part : 0.0f ) + ( way->ends[1].zone == zone ? part : 0.0f );

			VectorMA( way->path[j], share, delta, way->path[j] );
		}
		if( way->water && way->ends[0].zone == zone ) way->level += delta[2];
	}
	Edit_Apply();
}

static void Edit_SetWater( edit_way_t *way, qboolean on )
{
	const edit_water_t	*water = NULL;
	int		end, i;

	way->water = false;
	if( !on ) return;
	if( !edit.numwaters )
	{
		Edit_Say( "there is no water in this map that it could be like" );
		return;
	}
	for( end = 0; end < 2 && !water; end++ )
	{
		vec3_t	points[SHAPE_MAX_LOOP], center, normal, p;
		float	low = 1e30f;

		// just inside of the room, low in the opening
		Edit_ToWorld( &way->ends[end], points );
		Shape_Center( (const vec3_t *)points, way->ends[end].count, center );
		Shape_Normal( (const vec3_t *)points, way->ends[end].count, normal );
		for( i = 0; i < way->ends[end].count; i++ ) low = Q_min( low, points[i][2] );
		VectorMA( center, 4.0f, normal, p );
		water = Edit_WaterAt( p );
		p[2] = low + 2.0f;
		if( !water ) water = Edit_WaterAt( p );
		if( water ) way->level = Edit_WaterLevel( water );
	}
	if( !water )
	{
		vec3_t	points[SHAPE_MAX_LOOP], center;
		float	best = 1e30f;

		// none at both ends: like the nearest, and half full
		Edit_ToWorld( &way->ends[0], points );
		Shape_Center( (const vec3_t *)points, way->ends[0].count, center );
		way->level = center[2];
		for( i = 0; i < edit.numwaters; i++ )
		{
			const float	away = VectorDistance( edit.waters[i].origin, center );

			if( away < best )
			{
				best = away;
				water = &edit.waters[i];
			}
		}
	}
	way->water = true;
	Q_strncpy( way->liquid, Edit_WaterTexture( water ), sizeof( way->liquid ));
	Q_strncpy( way->like, water->like, sizeof( way->like ));
}

static void Edit_Connect( void )
{
	edit_way_t	*way;
	vec3_t		centers[2], normals[2], dir;
	float		length;
	int		i;

	if( !edit.hovers )
	{
		Edit_Say( "point at an opening, or at the wall that closes a corridor" );
		return;
	}
	if( !Edit_OpenWall( &edit.hover ))
	{
		Edit_Say( "this wall has no clear outline" );
		return;
	}
	if( !edit.chooses )
	{
		edit.chosen = edit.hover;
		edit.chooses = true;
		edit.serial++;
		return;
	}
	if( VectorDistance( edit.chosen.center, edit.hover.center ) < 1.0f )
	{
		edit.chooses = false;	// the same one again: not this one
		edit.serial++;
		return;
	}
	if( doc.numways == EDIT_MAX_WAYS )
	{
		Edit_Say( "there are too many tunnels" );
		return;
	}

	Edit_Begin();
	way = &doc.ways[doc.numways++];
	memset( way, 0, sizeof( *way ));
	Edit_StoreOutline( &edit.chosen.edge, &way->ends[0] );
	Edit_StoreOutline( &edit.hover.edge, &way->ends[1] );
	VectorCopy( edit.chosen.center, centers[0] );
	VectorCopy( edit.hover.center, centers[1] );
	VectorCopy( edit.chosen.normal, normals[0] );
	VectorCopy( edit.hover.normal, normals[1] );
	VectorSubtract( centers[1], centers[0], dir );
	length = VectorNormalizeLength( dir );
	// the normals look into the rooms, the tunnel goes the other way
	if( length > 1.0f && ( DotProduct( dir, normals[0] ) > -0.97f || DotProduct( dir, normals[1] ) < 0.97f ))
	{
		const float	stub = Q_min( STUB, length * 0.3f );

		for( i = 0; i < 2; i++ )
			VectorMA( centers[i], -stub, normals[i], way->path[i] );
		way->numpath = 2;
	}
	{
		// when there is water at one of them, it goes through
		vec3_t	p;

		for( i = 0; i < 2; i++ )
		{
			VectorMA( centers[i], 4.0f, normals[i], p );
			if( Edit_WaterAt( p )) break;
		}
		if( i < 2 ) Edit_SetWater( way, true );
	}
	edit.hovers = edit.chooses = false;
	Edit_Apply();
	Edit_Done( "tunnel" );
	Edit_Say( "tunnel %i: %i faces, %.0f units long%s", doc.numways, now.wayfaces[doc.numways - 1], length, way->water ? ", with water" : "" );
}

static qboolean Edit_CloseHole( int index )
{
	const edit_hole_t	*hole = &edit.holes[index];
	edit_patch_t	*patch;

	if( doc.numpatches == EDIT_MAX_PATCHES )
	{
		Edit_Say( "there are too many closed holes" );
		return false;
	}
	patch = &doc.patches[doc.numpatches++];
	memset( patch, 0, sizeof( *patch ));
	Edit_StoreOutline( &hole->edge, &patch->edge );
	if( hole->water )
	{
		patch->water = true;
		Q_strncpy( patch->liquid, Edit_WaterTexture( &hole->liquid ), sizeof( patch->liquid ));
		Q_strncpy( patch->like, hole->liquid.like, sizeof( patch->like ));
	}
	return true;
}

// light and visibility for how it is now
static void Edit_Finish( void )
{
	if( edit.ghost.asset >= 0 ) Edit_GhostOff();
	if( edit.before ) Edit_Done( "change" );
	if( !now.editing )
	{
		Edit_Say( "light and visibility are up to date" );
		return;
	}
	now.editing = false;
	memset( now.live, 0, sizeof( now.live ));
	Edit_TellRenderer( true );
	MeshVis_Start( Mesh_ForHull( &now.world->hulls[0] ), now.world->name );
	Nav_Again();
	edit.serial++;
	Edit_Say( "light and visibility are made in the background" );
}

// Makes the source of a map that is only a world.glb
static void Edit_Create( void )
{
	fs_offset_t	size;
	byte		*file;
	char		*text;
	int		i;

	if( now.editable )
	{
		Edit_Say( "%s can be edited already", now.map );
		return;
	}
	file = FS_LoadFile( va( "maps/%s/world.glb", now.map ), &size, false );
	if( !file )
	{
		Edit_Say( "maps/%s/world.glb is missing", now.map );
		return;
	}
	memset( &doc, 0, sizeof( doc ));
	doc.numzones = now.layout.numzones;
	for( i = 0; i < doc.numzones; i++ )
	{
		Q_strncpy( doc.zones[i].name, now.layout.zones[i].name, sizeof( doc.zones[i].name ));
		Q_strncpy( doc.zones[i].root, doc.numzones > 1 ? now.layout.zones[i].name : "", sizeof( doc.zones[i].root ));
		Q_strncpy( doc.zones[i].file, "base.glb", sizeof( doc.zones[i].file ));
	}
	text = Edit_Write();
	if( FS_WriteFile( va( "maps/%s/source/base.glb", now.map ), file, size ) && FS_WriteFile( va( "maps/%s/source/map.json", now.map ), text, Q_strlen( text )))
	{
		Edit_Say( "%s can be edited now. It starts again for that", now.map );
		Cbuf_AddText( va( "map %s\n", now.map ));
	}
	else Edit_Say( "cannot write maps/%s/source", now.map );
	Mem_Free( file );
	Z_Free( text );
}

/*
------------------------------------------------------------------------------
	for the editor
------------------------------------------------------------------------------
*/
/*
------------------------------------------------------------------------------
	objects of the file that were moved, turned or removed. The list goes by their names, so that it still fits when the map
	is made again. mesh_map.c does the same when the map is loaded; here it is done to what is in memory
------------------------------------------------------------------------------
*/
static void Edit_MoveMatrix( const edit_move_t *move, matrix3x4 out )
{
	Matrix3x4_CreateFromEntity( out, move->turn, vec3_origin, 1.0f );
}

void MapEdit_MoveDirection( const edit_move_t *move, vec3_t direction )
{
	matrix3x4	m;
	vec3_t	in;

	if( VectorIsNull( move->turn )) return;
	Edit_MoveMatrix( move, m );
	VectorCopy( direction, in );
	Matrix3x4_VectorRotate( m, in, direction );
}

void MapEdit_MovePoint( const edit_move_t *move, const vec3_t offset, vec3_t point )
{
	vec3_t	p;

	VectorSubtract( point, offset, p );
	VectorSubtract( p, move->pivot, p );
	MapEdit_MoveDirection( move, p );
	VectorAdd( p, move->pivot, p );
	VectorAdd( p, move->shift, p );
	VectorAdd( p, offset, point );
}

void MapEdit_MoveAngles( const edit_move_t *move, vec3_t angles )
{
	matrix3x4	turn, is, both;

	if( VectorIsNull( move->turn )) return;
	Edit_MoveMatrix( move, turn );
	Matrix3x4_CreateFromEntity( is, angles, vec3_origin, 1.0f );
	Matrix3x4_ConcatTransforms( both, turn, is );
	Matrix3x4_AnglesFromMatrix( both, angles );
}

static edit_move_t *Edit_FindMove( const char *object, const char *zone )
{
	int	i;

	for( i = 0; i < doc.nummoves; i++ )
		if( doc.moves[i].object[0] == object[0] && !Q_strcmp( doc.moves[i].object, object ) && !Q_strcmp( doc.moves[i].zone, zone )) return &doc.moves[i];
	return NULL;
}

const edit_move_t *MapEdit_Move( const char *object, const char *zone )
{
	return Edit_FindMove( object, zone );
}

// its own, or that of what it hangs on
static const edit_move_t *Edit_ObjectMove( int object )
{
	int	i;

	for( i = object; i >= 0; i = now.layout.objects[i].owner )
	{
		const map_object_t	*o = &now.layout.objects[i];
		const edit_move_t	*move = Edit_FindMove( o->name, doc.zones[o->zone].name );

		if( move ) return move;
	}
	return NULL;
}

// where something was before this move
static void Edit_Unmove( const edit_move_t *move, vec3_t point, qboolean direction )
{
	matrix3x4	m;
	vec3_t	p;

	Edit_MoveMatrix( move, m );
	VectorCopy( point, p );
	if( !direction )
	{
		VectorSubtract( p, move->shift, p );
		VectorSubtract( p, move->pivot, p );
	}
	Matrix3x4_VectorIRotate( m, p, point );
	if( !direction ) VectorAdd( point, move->pivot, point );
}

// its triangles as the file has them: in the zone, or from its own origin when it is an entity
static const shape_face_t *Edit_ObjectFaces( int object )
{
	const map_object_t	*o = &now.layout.objects[object];
	edit_object_t	*is = &now.objects[object];
	int		i, j, k;

	if( is->faces || !o->numfaces ) return is->faces;
	is->faces = Z_Malloc( o->numfaces * sizeof( shape_face_t ));
	is->flags = Z_Malloc( o->numfaces * sizeof( word ));
	for( i = 0; i < o->numfaces; i++ )
	{
		const int		face = o->firstface + i;
		const mtexinfo_t	*tex = now.world->surfaces[face].texinfo;
		shape_face_t	*f = &is->faces[i];

		memset( f, 0, sizeof( *f ));
		is->flags[i] = o->model ? tex->flags & ~TEX_SPECIAL : now.flags[face] & ~TEX_SPECIAL;
		Edit_FacePoints( now.world, face, f->v );
		for( j = 0; j < now.world->numtextures && now.world->textures[j] != tex->texture; j++ );
		f->texture = j < now.world->numtextures ? j : 0;
		for( j = 0; j < 3; j++ )
		{
			for( k = 0; k < 2; k++ ) f->uv[j][k] = DotProduct( f->v[j], tex->vecs[k] ) + tex->vecs[k][3];
			if( !o->model ) VectorSubtract( f->v[j], Edit_Offset( o->zone ), f->v[j] );
			if( is->moved ) Edit_Unmove( &is->move, f->v[j], o->model != 0 );
		}
	}
	return is->faces;
}

static qboolean Edit_SameMove( const edit_move_t *a, const edit_move_t *b )
{
	return a->gone == b->gone && VectorCompareEpsilon( a->pivot, b->pivot, 0.001f ) && VectorCompareEpsilon( a->shift, b->shift, 0.001f )
		&& VectorCompareEpsilon( a->turn, b->turn, 0.001f );
}

// where its origin would be now
static void Edit_ObjectPlace( int object, const edit_move_t *move, vec3_t origin, vec3_t angles )
{
	const edit_object_t	*is = &now.objects[object];

	VectorAdd( is->origin, Edit_Offset( now.layout.objects[object].zone ), origin );
	VectorCopy( is->angles, angles );
	if( !move ) return;
	MapEdit_MovePoint( move, Edit_Offset( now.layout.objects[object].zone ), origin );
	if( angles[1] >= 0.0f ) MapEdit_MoveAngles( move, angles );
}

// Returns whether a wall is another one now
static qboolean Edit_PutObject( int object, const edit_move_t *move )
{
	static const edit_move_t	nothing;
	const map_object_t		*o = &now.layout.objects[object];
	edit_object_t		*is = &now.objects[object];
	const edit_move_t		*want = move ? move : &nothing;
	const shape_face_t		*faces;
	vec3_t			from, to, before, angles;
	matrix3x4			m;
	int			i, j;

	if( Edit_SameMove( want, &is->move )) return false;
	faces = Edit_ObjectFaces( object );
	Edit_ObjectPlace( object, is->moved ? &is->move : NULL, from, before );
	Edit_ObjectPlace( object, move, to, angles );
	if( faces && ( !o->model || !VectorCompareEpsilon( want->turn, is->move.turn, 0.001f )))
	{
		Edit_MoveMatrix( want, m );
		for( i = 0; i < o->numfaces; i++ )
		{
			shape_face_t	f = faces[i];
			int		flags = is->flags[i];

			for( j = 0; j < 3; j++ )
			{
				if( o->model ) Matrix3x4_VectorRotate( m, faces[i].v[j], f.v[j] );
				else
				{
					VectorAdd( f.v[j], Edit_Offset( o->zone ), f.v[j] );
					if( move ) MapEdit_MovePoint( move, Edit_Offset( o->zone ), f.v[j] );
				}
			}
			if( !o->model && ( want->gone || now.hidden[o->firstface + i] )) flags |= HIDDEN;
			Edit_PutFace( o->firstface + i, &f, flags );
		}
		Mod_EditPolys( now.world, o->firstface, o->numfaces );
		if( o->model )
		{
			const int	kept = Edit_Model( o->model )->flags;

			Edit_SetModel( o->model, o->firstface, o->numfaces );
			Edit_Model( o->model )->flags = kept;
		}
	}
	VectorSubtract( to, from, to );
	if( o->classname[0] ) SV_EditObject( object, to, o->model || VectorCompareEpsilon( before, angles, 0.001f ) ? NULL : angles, want->gone );
	is->move = *want;
	is->moved = move != NULL;
	now.textold = true;
	if( is->tree ) now.treesold = true;
	return !o->classname[0] && o->numfaces;
}

static void Edit_PutObjects( qboolean *rebuild )
{
	int	i;

	if( !now.objects ) return;
	for( i = 0; i < now.layout.numobjects; i++ )
	{
		const map_object_t	*o = &now.layout.objects[i];

		if( !doc.nummoves && !now.objects[i].moved ) continue;
		if( !Edit_PutObject( i, Edit_ObjectMove( i ))) continue;
		now.untouched[o->zone] = true;	// the collision comes when it is let go
		if( !now.live[o->zone] ) now.live[o->zone] = *rebuild = true;
	}
}

static void Edit_ObjectCollision( void )
{
	int	i;

	for( i = 0; i < now.layout.numzones; i++ )
	{
		if( !now.untouched[i] ) continue;
		now.untouched[i] = false;
		Mesh_RebuildPart( Mesh_ForHull( &now.world->hulls[0] ), i, now.world, now.layout.zones[i].firstface, now.layout.zones[i].numfaces );
		now.geometry++;
	}
}

static void Edit_ForgetObjects( void )
{
	int	i;

	for( i = 0; now.objects && i < now.numobjects; i++ )
	{
		if( now.objects[i].faces ) Z_Free( now.objects[i].faces );
		if( now.objects[i].flags ) Z_Free( now.objects[i].flags );
	}
	if( now.objects ) Z_Free( now.objects );
	if( now.trees ) Z_Free( now.trees );
	now.objects = NULL;
	now.trees = NULL;
	now.numtrees = 0;
	now.numobjects = 0;
}

// the map was loaded: what is where the file has it, and what is moved already
static void Edit_KnowObjects( void )
{
	int	i;

	now.numobjects = now.layout.numobjects;
	now.objects = Z_Calloc( now.numobjects * sizeof( edit_object_t ) + 1 );
	for( i = 0; i < now.numobjects; i++ )
	{
		const map_object_t	*o = &now.layout.objects[i];
		edit_object_t	*is = &now.objects[i];
		const edit_move_t	*move = Edit_ObjectMove( i );

		VectorSubtract( o->origin, Edit_Offset( o->zone ), is->origin );
		VectorCopy( o->angles, is->angles );
		if( !move ) continue;
		is->move = *move;
		is->moved = true;
		if( move->gone ) continue;	// nothing of it is there
		Edit_Unmove( move, is->origin, false );
		if( is->angles[1] >= 0.0f )
		{
			matrix3x4	turn, back, angles, both;

			Edit_MoveMatrix( move, turn );
			Matrix3x4_Transpose( back, turn );
			Matrix3x4_CreateFromEntity( angles, is->angles, vec3_origin, 1.0f );
			Matrix3x4_ConcatTransforms( both, back, angles );
			Matrix3x4_AnglesFromMatrix( both, is->angles );
		}
	}
	for( i = 0; i < doc.nummoves; i++ )
	{
		int	j;

		for( j = 0; j < now.numobjects; j++ )
			if( !Q_strcmp( now.layout.objects[j].name, doc.moves[i].object ) && !Q_strcmp( doc.zones[now.layout.objects[j].zone].name, doc.moves[i].zone )) break;
		if( j == now.numobjects ) Con_Printf( S_WARN "Map: %s/%s was moved in the editor, but the map does not have it any more\n", doc.moves[i].zone, doc.moves[i].object );
	}
}

static int Edit_ObjectOfFace( int face )
{
	int	i;

	for( i = 0; i < now.numobjects; i++ )
	{
		const map_object_t	*o = &now.layout.objects[i];

		if( !o->model && o->numfaces && face >= o->firstface && face < o->firstface + o->numfaces ) return i;
	}
	return -1;
}

// around it, as it is now
static void Edit_ObjectBox( int object, vec3_t mins, vec3_t maxs )
{
	const map_object_t	*o = &now.layout.objects[object];
	vec3_t		origin, angles;
	int		i;

	Edit_ObjectPlace( object, now.objects[object].moved ? &now.objects[object].move : NULL, origin, angles );
	ClearBounds( mins, maxs );
	for( i = 0; i < o->numfaces; i++ )
	{
		AddPointToBounds( now.world->surfaces[o->firstface + i].info->mins, mins, maxs );
		AddPointToBounds( now.world->surfaces[o->firstface + i].info->maxs, mins, maxs );
	}
	if( o->numfaces && o->model )
	{
		VectorAdd( mins, origin, mins );
		VectorAdd( maxs, origin, maxs );
	}
	if( now.objects[object].tree )
	{
		const edit_tree_t	*t = &now.trees[now.objects[object].tree - 1];
		const float	half = Q_max( Q_max( t->trunk, t->tall * 0.03f ), 8.0f );

		VectorSet( mins, origin[0] - half, origin[1] - half, origin[2] );
		VectorSet( maxs, origin[0] + half, origin[1] + half, origin[2] + Q_max( t->tall, 64.0f ) * 0.8f );
	}
	else if( !o->numfaces && !SV_EditObjectBox( object, mins, maxs ))
	{
		for( i = 0; i < 3; i++ )
		{
			mins[i] = origin[i] - 8.0f;
			maxs[i] = origin[i] + 8.0f;
		}
	}
}

// the ground and the walls of an area, by their names. See separate() in tools/blender/areas.py
static qboolean Edit_IsShell( const char *name )
{
	static const char *const	ends[] = { " walls", " sky", " ground", " banks", " water", " channel", " passage" };
	const size_t	length = Q_strlen( name );
	int		i;

	for( i = 0; i < ARRAYSIZE( ends ); i++ )
		if( length > Q_strlen( ends[i] ) && !Q_strcmp( name + length - Q_strlen( ends[i] ), ends[i] )) return true;
	return false;
}

// -1: nothing that one can take hold of. why: what to tell
static qboolean Edit_RayMeets( const vec3_t start, const vec3_t end, const vec3_t mins, const vec3_t maxs, float *fraction )
{
	float	enter = 0.0f, leave = *fraction;
	int	j;

	for( j = 0; j < 3; j++ )
	{
		const float	d = fabsf( end[j] - start[j] ) < 0.0001f ? 0.0001f : end[j] - start[j];
		const float	t0 = ( mins[j] - start[j] ) / d, t1 = ( maxs[j] - start[j] ) / d;

		enter = Q_max( enter, Q_min( t0, t1 ));
		leave = Q_min( leave, Q_max( t0, t1 ));
	}
	if( enter > leave || enter <= 0.0f ) return false;
	*fraction = enter;
	return true;
}

static int Edit_PickObject( const vec3_t start, const vec3_t direction, const char **why )
{
	const float	length = 131072.0f;
	edit_aim_t	aim;
	vec3_t		end;
	float		fraction = 1.0f;
	int		i, found = -1, other;

	*why = "there is nothing to take hold of";
	if( Edit_AimAt( start, direction, length, &aim ))
	{
		fraction = aim.away / length;
		if( aim.model )
		{
			for( i = 0; i < now.numobjects && found < 0; i++ )
				if( now.layout.objects[i].model == aim.model ) found = i;
		}
		else found = Edit_ObjectOfFace( aim.face );
	}
	VectorMA( start, length, direction, end );
	other = SV_EditPick( start, end, &fraction );
	for( i = 0; i < now.numtrees; i++ )
	{
		const int	object = now.trees[i].object;
		vec3_t	mins, maxs;

		// nobody can get to most of them, so that they are no entities
		if( object < 0 || ( now.objects[object].moved && now.objects[object].move.gone )) continue;
		Edit_ObjectBox( object, mins, maxs );
		if( Edit_RayMeets( start, end, mins, maxs, &fraction )) other = object;
	}
	if( other >= 0 && other < now.numobjects ) return other;
	if( found < 0 ) return -1;
	if( !now.layout.objects[found].classname[0] && Edit_IsShell( now.layout.objects[found].name ))
	{
		*why = "this is a part of the walls";
		return -1;
	}
	return found;
}

static edit_move_t *Edit_AddMove( int object, const vec3_t pivot )
{
	const map_object_t	*o = &now.layout.objects[object];
	edit_move_t	*move = Edit_FindMove( o->name, doc.zones[o->zone].name );

	if( move ) return move;
	if( doc.nummoves >= EDIT_MAX_MOVES )
	{
		Edit_Say( "too many objects were moved in this map" );
		return NULL;
	}
	move = &doc.moves[doc.nummoves++];
	memset( move, 0, sizeof( *move ));
	Q_strncpy( move->object, o->name, sizeof( move->object ));
	Q_strncpy( move->zone, doc.zones[o->zone].name, sizeof( move->zone ));
	VectorCopy( pivot, move->pivot );
	if( o->numfaces )
	{
		vec3_t	mins, maxs;

		Edit_ObjectBox( object, mins, maxs );
		VectorAverage( mins, maxs, move->place );
		VectorSubtract( move->place, Edit_Offset( o->zone ), move->place );
	}
	else VectorCopy( now.objects[object].origin, move->place );
	return move;
}

// Takes hold of it: a place in the list, also for the lamps and the glow in it
static edit_move_t *Edit_HoldObject( int object )
{
	const map_object_t	*o = &now.layout.objects[object];
	edit_move_t	*move = Edit_FindMove( o->name, doc.zones[o->zone].name );
	vec3_t		mins, maxs, pivot;
	int		i, j;

	if( move ) return move;
	Edit_ObjectBox( object, mins, maxs );
	if( o->numfaces )
	{
		VectorAverage( mins, maxs, pivot );
		VectorSubtract( pivot, Edit_Offset( o->zone ), pivot );
	}
	else VectorCopy( now.objects[object].origin, pivot );
	if( Edit_AddMove( object, pivot ) == NULL ) return NULL;
	for( i = 0; i < 3; i++ )
	{
		mins[i] -= 14.0f;
		maxs[i] += 14.0f;
	}
	for( i = 0; o->numfaces && i < now.numobjects; i++ )
	{
		const map_object_t	*lamp = &now.layout.objects[i];
		vec3_t		at;

		if( i == object || lamp->zone != o->zone || lamp->numfaces || now.objects[i].moved ) continue;
		if( Q_strncmp( lamp->classname, "light", 5 ) && Q_strcmp( lamp->classname, "env_sprite" ) && Q_strcmp( lamp->classname, "env_glow" )) continue;
		if( !Q_strcmp( lamp->classname, "light_environment" )) continue;
		for( j = lamp->owner; j >= 0 && j != object; j = now.layout.objects[j].owner );
		if( j == object ) continue;	// it comes along anyway
		VectorAdd( now.objects[i].origin, Edit_Offset( o->zone ), at );
		if( BoundsIntersect( at, at, mins, maxs )) Edit_AddMove( i, pivot );
	}
	return Edit_FindMove( o->name, doc.zones[o->zone].name );
}

// one more, or no longer
static void Edit_GroupObject( int object, qboolean change )
{
	int	i;

	for( i = 0; i < edit.numgroup; i++ )
	{
		if( edit.group[i] != object ) continue;
		if( change ) edit.group[i] = edit.group[--edit.numgroup];
		return;
	}
	if( object == edit.object )
	{
		if( change && edit.numgroup ) edit.object = edit.group[--edit.numgroup];
		return;
	}
	if( edit.numgroup < EDIT_MAX_GROUP ) edit.group[edit.numgroup++] = object;
}

// Small things that stand against each other are often one thing: a desk, its drawers and what lies on it
static void Edit_GroupTouching( void )
{
	int	i, j, k, before = -1;

	while( before != edit.numgroup )
	{
		before = edit.numgroup;
		for( i = -1; i < before; i++ )
		{
			vec3_t	mins, maxs;

			Edit_ObjectBox( i < 0 ? edit.object : edit.group[i], mins, maxs );
			for( k = 0; k < 3; k++ )
			{
				mins[k] -= 1.1f;
				maxs[k] += 1.1f;
			}
			for( j = 0; j < now.numobjects; j++ )
			{
				const map_object_t	*o = &now.layout.objects[j];
				vec3_t		m, x, size;

				if( !o->numfaces || now.objects[j].move.gone || !Q_strncmp( o->classname, "trigger", 7 ) || !Q_strcmp( o->classname, "func_water" )) continue;
				if( FBitSet( now.world->surfaces[o->firstface].flags, SURF_NODRAW )) continue;	// a barrier
				Edit_ObjectBox( j, m, x );
				VectorSubtract( x, m, size );
				if( Q_max( Q_max( size[0], size[1] ), size[2] ) > 208.0f || !BoundsIntersect( m, x, mins, maxs )) continue;
				Edit_GroupObject( j, false );
			}
		}
	}
	edit.serial++;
	Edit_Say( edit.numgroup ? "%i more things selected" : "nothing small touches it", edit.numgroup );
}

// The numbers in doc.moves of everything that is selected, with the lamps that belong to it: those have the same middle
static int Edit_GroupMoves( int *out, int size )
{
	int	i, j, k, count = 0;

	for( i = -1; i < edit.numgroup; i++ )
	{
		const map_object_t	*o = &now.layout.objects[i < 0 ? edit.object : edit.group[i]];
		const edit_move_t	*move = Edit_FindMove( o->name, doc.zones[o->zone].name );

		for( j = 0; move && j < doc.nummoves; j++ )
		{
			if( &doc.moves[j] != move && ( Q_strcmp( doc.moves[j].zone, move->zone ) || !VectorCompare( doc.moves[j].pivot, move->pivot ))) continue;
			for( k = 0; k < count && out[k] != j; k++ );
			if( k == count && count < size ) out[count++] = j;
		}
	}
	return count;
}

// one of them goes there, and the others keep their place beside it
static void Edit_MoveGroup( const int *moves, int count, const edit_move_t *first, const vec3_t shift, const vec3_t turn )
{
	const edit_move_t	was = *first;
	edit_move_t	delta;
	matrix3x4		m0, back, m1, both;
	vec3_t		center;
	int		i;

	// from what it was to what it will be
	Matrix3x4_CreateFromEntity( m0, was.turn, vec3_origin, 1.0f );
	Matrix3x4_Transpose( back, m0 );
	Matrix3x4_CreateFromEntity( m1, turn, vec3_origin, 1.0f );
	Matrix3x4_ConcatTransforms( both, m1, back );
	VectorAdd( was.pivot, was.shift, center );
	VectorAdd( center, Edit_Offset( Edit_ZoneByName( was.zone )), center );
	memset( &delta, 0, sizeof( delta ));
	Matrix3x4_AnglesFromMatrix( both, delta.turn );
	for( i = 0; i < count; i++ )
	{
		edit_move_t	*move = &doc.moves[moves[i]];
		const float	*offset = Edit_Offset( Edit_ZoneByName( move->zone ));
		vec3_t		p, q;

		if( move == first || ( VectorCompare( move->pivot, was.pivot ) && VectorCompare( move->shift, was.shift ) && VectorCompare( move->turn, was.turn ) && !Q_strcmp( move->zone, was.zone )))
		{
			VectorCopy( shift, move->shift );
			VectorCopy( turn, move->turn );
			continue;
		}
		VectorAdd( move->pivot, move->shift, p );
		VectorAdd( p, offset, p );
		VectorSubtract( p, center, p );
		Matrix3x4_VectorRotate( both, p, q );
		VectorAdd( q, center, q );
		VectorAdd( q, shift, q );
		VectorSubtract( q, was.shift, q );
		VectorSubtract( q, offset, q );
		VectorSubtract( q, move->pivot, move->shift );
		MapEdit_MoveAngles( &delta, move->turn );
	}
}

static void Edit_ShowObject( int object, map_edit_object_t *out )
{
	const map_object_t	*o = &now.layout.objects[object];
	const edit_move_t	*move = Edit_FindMove( o->name, doc.zones[o->zone].name );
	vec3_t		mins, maxs, angles;
	int		i;

	memset( out, 0, sizeof( *out ));
	out->number = object;
	out->name = o->name;
	out->classname = o->classname;
	out->zone = now.layout.zones[o->zone].name;
	out->changed = move != NULL;
	Edit_ObjectBox( object, mins, maxs );
	for( i = 0; i < 8; i++ )
		VectorSet( out->corners[i], i & 1 ? maxs[0] : mins[0], i & 2 ? maxs[1] : mins[1], i & 4 ? maxs[2] : mins[2] );
	if( move )
	{
		out->gone = move->gone;
		VectorCopy( move->shift, out->shift );
		VectorCopy( move->turn, out->turn );
		VectorAdd( move->pivot, move->shift, out->pivot );
		VectorAdd( out->pivot, Edit_Offset( o->zone ), out->pivot );
	}
	else if( o->numfaces ) VectorAverage( mins, maxs, out->pivot );
	else Edit_ObjectPlace( object, NULL, out->pivot, angles );
}

static int Edit_SaveAsset( const char *name, const char *place );
static void Edit_TakeFace( int face );

// it becomes a thing of the library, which can be placed as often as one likes
static void Edit_CopyObject( int object )
{
	const map_object_t	*o = &now.layout.objects[object];
	vec3_t		origin, angles;
	char		name[64], *c;
	int		i, index;

	if( now.objects[object].tree )
	{
		const edit_tree_t	*t = &now.trees[now.objects[object].tree - 1];

		index = Asset_Find( va( "trees/%s", t->kind ));
		if( index < 0 )
		{
			Edit_Say( "trees/%s is not in the folder assets", t->kind );
			return;
		}
		Edit_ObjectPlace( object, now.objects[object].moved ? &now.objects[object].move : NULL, origin, angles );
		edit.object = edit.pointed = -1;
		Cbuf_AddText( va( "map_edit place \"trees/%s\" \"scale=%.4g;tall=%.4g;trunk=%.4g;\"\n", t->kind, t->scale, t->tall, t->trunk ));
		return;
	}
	if( !o->numfaces )
	{
		Edit_Say( "this one can not be copied, only things with a shape in the map" );
		return;
	}
	if( o->numfaces > ASSET_MAX_FACES )
	{
		Edit_Say( "this is too large" );
		return;
	}
	edit.numtaken = 0;
	edit.takengeometry = now.geometry;
	edit.takenmodel = o->model;
	VectorSet( edit.takenfront, 1.0f, 0.0f, 0.0f );
	for( i = 0; i < o->numfaces; i++ ) Edit_TakeFace( o->firstface + i );
	Edit_ObjectPlace( object, now.objects[object].moved ? &now.objects[object].move : NULL, origin, angles );
	if( o->model ) VectorCopy( origin, edit.takenorigin );
	else VectorClear( edit.takenorigin );
	Edit_ObjectBox( object, edit.takenmins, edit.takenmaxs );
	Q_snprintf( name, sizeof( name ), "copies/%.40s", o->name );
	for( c = name + 7; *c; c++ )
	{
		*c = Q_tolower( *c );
		if( !( *c >= 'a' && *c <= 'z' ) && !Q_isdigit( c )) *c = '_';
	}
	index = VectorIsNull( now.objects[object].move.turn ) ? Asset_Find( name ) : -1;	// it was copied before
	if( index < 0 ) index = Edit_SaveAsset( name, "floor" );
	if( index < 0 ) return;
	edit.numtaken = 0;
	edit.object = edit.pointed = -1;
	Cbuf_AddText( va( "map_edit place \"%s\"\n", Asset_Get( index )->name ));
}

// "map_edit object reach [text]": can the mouse take hold of everything? Aims at each object from all around, and says what it finds instead
static void Edit_ReachObjects( const char *only )
{
	int	i, j, k, reached = 0, all = 0;

	for( i = 0; i < now.numobjects; i++ )
	{
		const map_object_t	*o = &now.layout.objects[i];
		vec3_t	mins, maxs, middle, from, direction;
		const char	*why = "", *instead = "";
		qboolean	good = false;

		if( now.objects[i].moved && now.objects[i].move.gone ) continue;
		if( !o->classname[0] && Edit_IsShell( o->name )) continue;
		if( only[0] && !Q_strstr( o->name, only ) && !Q_strstr( o->classname, only )) continue;
		Edit_ObjectBox( i, mins, maxs );
		VectorAverage( mins, maxs, middle );
		all++;
		for( j = 0; j < 26 && !good; j++ )
		{
			const int	n = j < 13 ? j : j + 1;	// 13 is the middle itself
			const float	away = VectorDistance( mins, maxs ) * 0.5f + 40.0f;

			VectorSet( direction, n % 3 - 1, n / 3 % 3 - 1, n / 9 - 1 );
			VectorNormalize( direction );
			VectorMA( middle, -away, direction, from );
			k = Edit_PickObject( from, direction, &why );
			good = k == i;
			if( k >= 0 && !good ) instead = now.layout.objects[k].name;
		}
		if( good ) reached++;
		else Con_Printf( "NOT REACHED %s (%s), %.0f %.0f %.0f: %s, %s\n", o->name, o->classname, middle[0], middle[1], middle[2], why, instead );
	}
	Con_Printf( "REACH: %d of %d objects can be clicked\n", reached, all );
}

// map_edit object ...
static void Edit_Object_f( void )
{
	const char	*what = Cmd_Argv( 2 ), *why;
	vec3_t		at, direction, shift, turn;
	edit_move_t	*move;
	int		i, object, count, moves[EDIT_MAX_GROUP * 2];

	if( !Q_strcmp( what, "pick" ) || !Q_strcmp( what, "at" ))
	{
		object = -1;
		if( Edit_ReadVector( 3, at ) && Edit_ReadVector( 6, direction ))
		{
			VectorNormalize( direction );
			object = Edit_PickObject( at, direction, &why );
			if( object < 0 && what[0] == 'p' ) Edit_Say( "%s", why );
		}
		if( what[0] == 'p' )
		{
			if( Q_strcmp( Cmd_Argv( 9 ), "more" ) || edit.object < 0 )
			{
				edit.object = object;
				edit.numgroup = 0;
			}
			else if( object >= 0 ) Edit_GroupObject( object, true );
		}
		else if( edit.pointed == object ) return;
		edit.pointed = object;
		edit.serial++;
		return;
	}
	if( !Q_strcmp( what, "what" ))	// for tests: what a click would find, or on what it ends
	{
		edit_aim_t	aim;

		if( !Edit_ReadVector( 3, at ) || !Edit_ReadVector( 6, direction )) return;
		VectorNormalize( direction );
		object = Edit_PickObject( at, direction, &why );
		if( object >= 0 ) Con_Printf( "WHAT %s\n", now.layout.objects[object].name );
		else if( Edit_AimAt( at, direction, 131072.0f, &aim ) && aim.face >= 0 && Edit_ObjectOfFace( aim.face ) >= 0 )
			Con_Printf( "WHAT - %s\n", now.layout.objects[Edit_ObjectOfFace( aim.face )].name );
		else Con_Printf( "WHAT - %s\n", why );
		return;
	}
	if( !Q_strcmp( what, "reach" ))
	{
		Edit_ReachObjects( Cmd_Argv( 3 ));
		return;
	}
	if( !Q_strcmp( what, "select" ))
	{
		object = Q_isdigit( Cmd_Argv( 3 )) ? Q_atoi( Cmd_Argv( 3 )) : -1;
		for( i = 0; object < 0 && i < now.numobjects; i++ )
			if( !Q_stricmp( now.layout.objects[i].name, Cmd_Argv( 3 ))) object = i;
		edit.object = object < now.numobjects ? object : -1;
		edit.numgroup = 0;
		edit.serial++;
		if( edit.object < 0 ) Con_Printf( "there is no object \"%s\"\n", Cmd_Argv( 3 ));
		return;
	}
	if( !Q_strcmp( what, "none" ))
	{
		edit.object = edit.pointed = -1;
		edit.numgroup = 0;
		edit.serial++;
		return;
	}
	object = edit.object;
	if( object < 0 || object >= now.numobjects ) return;
	if( !Q_strcmp( what, "copy" ))
	{
		Edit_CopyObject( object );
		return;
	}
	if( !Q_strcmp( what, "touching" ))
	{
		Edit_GroupTouching();
		return;
	}
	if( Q_strcmp( what, "reset" ) && Q_strcmp( what, "delete" ) && (( Q_strcmp( what, "shift" ) && Q_strcmp( what, "turn" )) || !Edit_ReadVector( 3, at )))
	{
		Con_Printf( "map_edit object: at, pick, select, touching, none, shift, turn, copy, delete, reset\n" );
		return;
	}
	Edit_Begin();
	if( !Edit_HoldObject( object ))
	{
		Edit_Done( "change" );
		return;
	}
	for( i = 0; i < edit.numgroup; i++ ) Edit_HoldObject( edit.group[i] );
	move = Edit_FindMove( now.layout.objects[object].name, doc.zones[now.layout.objects[object].zone].name );
	count = Edit_GroupMoves( moves, EDIT_MAX_GROUP * 2 );

	if( what[0] == 'r' )
	{
		// from the end, so that the others keep their places
		for( i = doc.nummoves - 1; i >= 0; i-- )
		{
			int	j;

			for( j = 0; j < count && moves[j] != i; j++ );
			if( j == count ) continue;
			memmove( &doc.moves[i], &doc.moves[i + 1], ( doc.nummoves - i - 1 ) * sizeof( doc.moves[0] ));
			doc.nummoves--;
		}
		Edit_Apply();
		Edit_Done( "put back" );
		return;
	}
	if( what[0] == 'd' )
	{
		for( i = 0; i < count; i++ ) doc.moves[moves[i]].gone = true;
		edit.object = -1;
		edit.numgroup = 0;
		Edit_Apply();
		Edit_Done( "removed object" );
		return;
	}
	VectorCopy( move->shift, shift );
	VectorCopy( move->turn, turn );
	Edit_MoveGroup( moves, count, move, what[0] == 's' ? at : shift, what[0] == 't' ? at : turn );
	Edit_Apply();
}

static void Edit_ShowOutline( const edit_outline_t *in, const vec3_t *points, map_edit_outline_t *out )
{
	vec3_t	mins, maxs;
	int	i;

	memset( out, 0, sizeof( *out ));
	out->points = points;
	out->count = in->count;
	out->zone = in->zone >= 0 ? doc.zones[in->zone].name : NULL;
	Shape_Center( points, in->count, out->center );
	Shape_Normal( points, in->count, out->normal );
	ClearBounds( mins, maxs );
	for( i = 0; i < in->count; i++ ) AddPointToBounds( points[i], mins, maxs );
	out->size = VectorDistance( mins, maxs );
}

static void Edit_ShowHole( const edit_hole_t *hole, map_edit_outline_t *out )
{
	Edit_ShowOutline( &hole->edge, (const vec3_t *)hole->edge.points, out );
	VectorCopy( hole->normal, out->normal );
	out->water = hole->water;
}

static int Edit_PropOfFace( int face )
{
	int	i;

	for( i = 0; i < doc.numprops; i++ )
		if( now.props[i].count && face >= now.props[i].first && face < now.props[i].first + now.props[i].count ) return i;
	return -1;
}

static void Edit_ShowProps( map_edit_state_t *state )
{
	static map_edit_prop_t	props[EDIT_MAX_PROPS];
	static map_edit_asset_t	*assets;
	static const char		*imports[256];
	static int		room;
	int			i, j;

	state->props = props;
	state->numprops = doc.numprops;
	for( i = 0; i < doc.numprops; i++ )
	{
		const edit_prop_t	*prop = &doc.props[i];
		const asset_t	*a = Edit_Asset( prop );
		map_edit_prop_t	*out = &props[i];

		out->asset = prop->asset;
		out->zone = prop->zone;
		out->turn = prop->turn;
		out->keys = prop->keys;
		out->missing = !a;
		out->classname = a ? a->classname : "";
		out->assetkeys = a ? a->keys : "";
		out->lights = a ? a->numlights : 0;
		Edit_PropPlace( prop, out->origin );
		for( j = 0; j < 8; j++ )
		{
			vec3_t	p = { 0.0f };

			if( a ) VectorSet( p, j & 1 ? a->maxs[0] : a->mins[0], j & 2 ? a->maxs[1] : a->mins[1], j & 4 ? a->maxs[2] : a->mins[2] );
			Edit_Turn( p, prop->turn, p );
			VectorAdd( p, out->origin, out->corners[j] );
		}
	}
	state->scanned = edit.scanned;
	if( !edit.scanned ) return;
	if( Asset_Count() > room )
	{
		room = Asset_Count() + 256;
		assets = Z_Realloc( assets, room * sizeof( *assets ));
	}
	state->assets = assets;
	state->numassets = 0;
	for( i = 0; i < Asset_Count(); i++ )
	{
		const asset_t	*a = Asset_Get( i );
		map_edit_asset_t	*out = &assets[state->numassets];

		if( a->gone || a->cell < 0 ) continue;
		out->name = a->name;
		out->classname = a->classname;
		out->cell = a->cell;
		out->lights = a->numlights;
		out->on = a->on;
		for( j = 0; j < 3; j++ ) out->size[j] = a->maxs[j] - a->mins[j];
		state->numassets++;
	}
	state->imports = imports;
	state->numimports = Asset_NumImports();
	for( i = 0; i < state->numimports; i++ ) imports[i] = Asset_ImportName( i );
	state->columns = ASSET_COLUMNS;
	state->picture = ASSET_PICTURE;
	state->pictures = Asset_Pictures( &state->pictureswidth, &state->picturesheight, &state->picturesserial );
}

const map_edit_state_t *MapEdit_State( void )
{
	static map_edit_state_t	state;
	static map_edit_zone_t	zones[MAP_MAX_ZONES];
	static map_edit_way_t	ways[EDIT_MAX_WAYS];
	static map_edit_outline_t	patches[EDIT_MAX_PATCHES], holes[EDIT_MAX_HOLES], hover, chosen;
	static vec3_t		points[EDIT_MAX_WAYS][2][SHAPE_MAX_LOOP], edges[EDIT_MAX_PATCHES][SHAPE_MAX_LOOP];
	static int		shown = -1;
	int			i, j;

	state.message = edit.message;
	state.messages = edit.messages;
	state.undo = edit.numundo ? edit.undotext[edit.numundo - 1] : NULL;
	state.redo = edit.numredo ? edit.redotext[edit.numredo - 1] : NULL;
	state.changed = now.editing;
	state.preview = now.editing;
	state.hover = state.chosen = NULL;
	state.aimzone = -1;
	state.aimtexture = NULL;
	if( now.world && edit.aimface >= 0 )
	{
		const int	prop = Edit_PropOfFace( edit.aimface );

		state.aimzone = prop >= 0 ? doc.props[prop].zone : Edit_ZoneOfFace( edit.aimface );
		state.aimtexture = now.world->surfaces[edit.aimface].texinfo->texture->name;
		VectorCopy( edit.aim, state.aim );
	}
	if( edit.hovers )
	{
		Edit_ShowHole( &edit.hover, &hover );
		state.hover = &hover;
	}
	if( edit.chooses )
	{
		Edit_ShowHole( &edit.chosen, &chosen );
		state.chosen = &chosen;
	}
	state.aimprop = edit.aimprop;
	state.lastprop = edit.lastprop;
	state.ghost = edit.ghost.asset >= 0 && !edit.ghost.pulled ? Asset_Get( edit.ghost.asset )->name : NULL;
	state.ghostshown = edit.ghost.shown;
	state.taken = edit.takengeometry == now.geometry ? edit.numtaken : 0;
	VectorCopy( edit.takenmins, state.takenmins );
	VectorCopy( edit.takenmaxs, state.takenmaxs );
	if( shown == edit.serial ) return &state;

	state.serial = shown = edit.serial;
	state.kind = !now.world ? 0 : now.editable ? 2 : 1;
	state.zones = zones;
	state.numzones = now.world ? now.layout.numzones : 0;
	for( i = 0; i < state.numzones; i++ )
	{
		zones[i].name = now.layout.zones[i].name;
		VectorCopy( now.offsets[i], zones[i].offset );
		if( now.editable ) Mesh_PartBounds( Mesh_ForHull( &now.world->hulls[0] ), i, zones[i].mins, zones[i].maxs );
	}
	state.ways = ways;
	state.numways = doc.numways;
	for( i = 0; i < doc.numways; i++ )
	{
		for( j = 0; j < 2; j++ )
		{
			Edit_ToWorld( &doc.ways[i].ends[j], points[i][j] );
			Edit_ShowOutline( &doc.ways[i].ends[j], (const vec3_t *)points[i][j], &ways[i].ends[j] );
		}
		ways[i].path = (const map_point_t *)doc.ways[i].path;
		ways[i].numpath = doc.ways[i].numpath;
		ways[i].walls = doc.ways[i].walls;
		ways[i].texture = doc.ways[i].texture;
		ways[i].water = doc.ways[i].water;
		ways[i].level = doc.ways[i].level;
		ways[i].faces = now.wayfaces[i];
	}
	state.patches = patches;
	state.numpatches = doc.numpatches;
	for( i = 0; i < doc.numpatches; i++ )
	{
		Edit_ToWorld( &doc.patches[i].edge, edges[i] );
		Edit_ShowOutline( &doc.patches[i].edge, (const vec3_t *)edges[i], &patches[i] );
		patches[i].water = doc.patches[i].water;
	}
	state.holes = holes;
	state.numholes = edit.numholes;
	state.searched = edit.searched;
	for( i = 0; i < edit.numholes; i++ )
		Edit_ShowHole( &edit.holes[i], &holes[i] );
	Edit_ShowProps( &state );
	{
		static map_edit_object_t	object, pointed, *changes, others[EDIT_MAX_GROUP];
		static int		room;

		state.object = state.pointed = NULL;
		if( edit.object >= 0 && edit.object < now.numobjects ) Edit_ShowObject( edit.object, &object ), state.object = &object;
		if( edit.pointed >= 0 && edit.pointed < now.numobjects ) Edit_ShowObject( edit.pointed, &pointed ), state.pointed = &pointed;
		state.others = others;
		state.numothers = state.object ? edit.numgroup : 0;
		for( i = 0; i < state.numothers; i++ ) Edit_ShowObject( edit.group[i], &others[i] );
		if( doc.nummoves > room )
		{
			room = doc.nummoves + 64;
			changes = Z_Realloc( changes, room * sizeof( *changes ));
		}
		state.changes = changes;
		state.numchanges = 0;
		for( i = 0; i < now.numobjects && state.numchanges < doc.nummoves; i++ )
			if( now.objects[i].moved && Edit_FindMove( now.layout.objects[i].name, doc.zones[now.layout.objects[i].zone].name ))
				Edit_ShowObject( i, &changes[state.numchanges++] );
	}
	return &state;
}

static void Edit_Print( void )
{
	const map_edit_state_t	*s = MapEdit_State();
	int			i;

	Con_Printf( "Map %s: %s%s\n", now.map, s->kind == 2 ? "can be edited" : s->kind ? "is a .glb" : "cannot be edited", s->changed ? ", changed" : "" );
	for( i = 0; i < s->numzones; i++ )
		Con_Printf( " zone %i %s: %i faces at %g %g %g\n", i, s->zones[i].name, now.layout.zones[i].numfaces, s->zones[i].offset[0], s->zones[i].offset[1], s->zones[i].offset[2] );
	for( i = 0; i < s->numways; i++ )
		Con_Printf( " tunnel %i: %i faces, %i points, from %g %g %g to %g %g %g%s\n", i, s->ways[i].faces, s->ways[i].numpath,
			s->ways[i].ends[0].center[0], s->ways[i].ends[0].center[1], s->ways[i].ends[0].center[2],
			s->ways[i].ends[1].center[0], s->ways[i].ends[1].center[1], s->ways[i].ends[1].center[2], s->ways[i].water ? va( ", water at %g", s->ways[i].level ) : "" );
	for( i = 0; i < s->numholes; i++ )
		Con_Printf( " hole %i: %.0f units at %g %g %g, %s%s\n", i, s->holes[i].size, s->holes[i].center[0], s->holes[i].center[1], s->holes[i].center[2],
			s->holes[i].zone ? s->holes[i].zone : "", s->holes[i].water ? " water" : "" );
	for( i = 0; i < s->numprops; i++ )
		Con_Printf( " thing %i %s: %s at %g %g %g, turned %g, zone %s%s\n", i, s->props[i].asset, s->props[i].missing ? "missing" : s->props[i].classname,
			s->props[i].origin[0], s->props[i].origin[1], s->props[i].origin[2], s->props[i].turn, s->props[i].zone >= 0 ? doc.zones[s->props[i].zone].name : "none",
			s->props[i].keys[0] ? va( ", %s", s->props[i].keys ) : "" );
	for( i = 0; i < s->numchanges; i++ )
	{
		const map_edit_object_t	*o = &s->changes[i];

		if( o->gone ) Con_Printf( " object %s/%s: removed\n", o->zone, o->name );
		else Con_Printf( " object %s/%s: turned %g %g %g, box %.1f %.1f %.1f to %.1f %.1f %.1f\n", o->zone, o->name, o->turn[0], o->turn[1], o->turn[2],
			o->corners[0][0], o->corners[0][1], o->corners[0][2], o->corners[7][0], o->corners[7][1], o->corners[7][2] );
	}
	Con_Printf( " %i patches, %i faces added, %i faces of things, %i steps to undo\n", s->numpatches, now.numfaces, now.numpropfaces + now.numparts, edit.numundo );
}

static qboolean Edit_ReadVector( int first, vec3_t out )
{
	int	i;

	if( Cmd_Argc() < first + 3 ) return false;
	for( i = 0; i < 3; i++ ) out[i] = Q_atof( Cmd_Argv( first + i ));
	return true;
}

/*
------------------------------------------------------------------------------
	placing things
------------------------------------------------------------------------------
*/
// where a line hits a thing that was placed, solid or not
static int Edit_HitProp( const vec3_t start, const vec3_t direction, float *away )
{
	float	nearbox = *away;
	int	i, j, best = -1, box = -1;

	for( i = 0; i < doc.numprops; i++ )
	{
		const edit_prop_t	*prop = &doc.props[i];
		asset_t		*a = Edit_Asset( prop );
		vec3_t		origin, from, dir;
		float		enter = 0.0f, leave = *away;

		if( !a || i == edit.moving ) continue;
		Edit_PropPlace( prop, origin );
		VectorSubtract( start, origin, from );
		Edit_Turn( from, -prop->turn, from );
		Edit_Turn( direction, -prop->turn, dir );
		for( j = 0; j < 3; j++ )
		{
			const float	d = fabsf( dir[j] ) < 0.000001f ? 0.000001f : dir[j];
			const float	t0 = ( a->mins[j] - 0.5f - from[j] ) / d, t1 = ( a->maxs[j] + 0.5f - from[j] ) / d;

			enter = Q_max( enter, Q_min( t0, t1 ));
			leave = Q_min( leave, Q_max( t0, t1 ));
		}
		if( enter > leave || !Asset_Load( a )) continue;
		if( enter > 0.0f && enter < nearbox )
		{
			nearbox = enter;
			box = i;
		}
		for( j = 0; j < a->numfaces; j++ )
		{
			const vec3_t	*v = (const vec3_t *)a->faces[j].v;
			vec3_t		e1, e2, p, q, s;
			float		det, x, y, t;

			VectorSubtract( v[1], v[0], e1 );
			VectorSubtract( v[2], v[0], e2 );
			CrossProduct( dir, e2, p );
			det = DotProduct( e1, p );
			if( fabsf( det ) < 0.000001f ) continue;
			VectorSubtract( from, v[0], s );
			x = DotProduct( s, p ) / det;
			CrossProduct( s, e1, q );
			y = DotProduct( dir, q ) / det;
			t = DotProduct( e2, q ) / det;
			if( x < 0.0f || y < 0.0f || x + y > 1.0f || t < 0.0f || t > *away ) continue;
			*away = t;
			best = i;
		}
	}
	// next to something thin is good enough
	return best >= 0 ? best : box;
}


// walls, and models that stand around: a book lies on a desk
static qboolean Edit_AimAt( const vec3_t start, const vec3_t direction, float length, edit_aim_t *out )
{
	vec3_t		end, normal, origin;
	float		fraction = 1.0f, dist;
	msurface_t	*surf;
	char		zone[32] = "";
	int		model;

	memset( out, 0, sizeof( *out ));
	out->zone = out->face = -1;
	VectorMA( start, length, direction, end );
	surf = Mod_LineSurface( now.world, start, end, &fraction );
	if( surf && fraction < 1.0f )
	{
		out->face = surf - now.world->surfaces;
		VectorCopy( surf->plane->normal, out->normal );
		out->zone = Edit_ZoneOfFace( out->face );
		if( out->zone < 0 && Edit_PropOfFace( out->face ) >= 0 ) out->zone = doc.props[Edit_PropOfFace( out->face )].zone;
		dist = surf->plane->dist;
	}
	else fraction = 1.0f;
	model = SV_EditTrace( start, end, &fraction, normal, origin, zone, sizeof( zone ));
	if( model )
	{
		out->face = -1;
		out->model = model;
		out->zone = Edit_ZoneByName( zone );
		VectorCopy( normal, out->normal );
		VectorCopy( origin, out->origin );
	}
	if( out->face < 0 && !model ) return false;
	out->away = fraction * length;
	VectorMA( start, out->away, direction, out->point );
	// a line ends a little before the wall
	if( !model ) VectorMA( out->point, dist - DotProduct( out->point, out->normal ), out->normal, out->point );
	else VectorMA( out->point, -0.03125f, out->normal, out->point );
	// where two walls stand back to back, the line may find the other one
	if( DotProduct( out->normal, direction ) > 0.0f ) VectorNegate( out->normal, out->normal );
	if( out->zone < 0 )
	{
		float	best = 1e30f;
		int	i;

		// a tunnel, or something that came later: the smallest area around it
		for( i = 0; i < now.layout.numzones; i++ )
		{
			vec3_t	mins, maxs;

			Mesh_PartBounds( Mesh_ForHull( &now.world->hulls[0] ), i, mins, maxs );
			if( mins[0] > maxs[0] || !BoundsIntersect( out->point, out->point, mins, maxs ) || VectorDistance( mins, maxs ) >= best ) continue;
			best = VectorDistance( mins, maxs );
			out->zone = i;
		}
	}
	return true;
}

static float Edit_Grid( float value, float grid )
{
	return grid > 0.0f ? Q_rint( value / grid ) * grid : value;
}

// where this thing goes when the mouse points there. turn: what the user added
static void Edit_Stand( const asset_t *a, const edit_aim_t *aim, float turn, float grid, vec3_t origin, float *yaw )
{
	const qboolean	wall = fabsf( aim->normal[2] ) < 0.7f;
	vec3_t		mins, maxs;
	int		i;

	*yaw = Edit_Degrees( turn );
	VectorCopy( aim->point, origin );
	if( wall && a->on == ASSET_WALL )
	{
		// its back on the wall
		vec3_t	out = { aim->normal[0], aim->normal[1], 0.0f }, side;
		float	along;

		VectorNormalize( out );
		VectorSet( side, -out[1], out[0], 0.0f );
		*yaw = Edit_Degrees( turn + RAD2DEG( atan2f( out[1], out[0] )));
		if( fabsf( *yaw - Q_rint( *yaw )) < 0.01f ) *yaw = Q_rint( *yaw );
		Edit_PropBox( a, *yaw, mins, maxs );
		origin[2] = Edit_Grid( origin[2] - ( a->maxs[2] - a->mins[2] ) * 0.5f, grid );
		// a grid along a wall that is not straight would not be the one of the map
		along = DotProduct( origin, side );
		if( fabsf( out[0] ) > 0.999f || fabsf( out[1] ) > 0.999f ) VectorMA( origin, Edit_Grid( along, grid ) - along, side, origin );
		VectorMA( origin, turn == 0.0f ? -a->mins[0] : fabsf( out[0] ) > fabsf( out[1] ) ? ( out[0] > 0.0f ? -mins[0] : maxs[0] ) : ( out[1] > 0.0f ? -mins[1] : maxs[1] ), out, origin );
		return;
	}
	Edit_PropBox( a, *yaw, mins, maxs );
	if( wall )
	{
		// next to the wall, on the floor below
		edit_aim_t	floor;
		const vec3_t	down = { 0.0f, 0.0f, -1.0f };
		vec3_t		p;

		for( i = 0; i < 2; i++ )
			if( fabsf( aim->normal[i] ) < 0.001f ) origin[i] = Edit_Grid( origin[i], grid );
		VectorMA( origin, fabsf( aim->normal[0] ) * ( aim->normal[0] > 0.0f ? -mins[0] : maxs[0] ) + fabsf( aim->normal[1] ) * ( aim->normal[1] > 0.0f ? -mins[1] : maxs[1] ), aim->normal, origin );
		VectorCopy( origin, p );
		if( Edit_AimAt( p, down, 1024.0f, &floor )) origin[2] = floor.point[2];
		origin[2] -= a->mins[2];
		return;
	}
	for( i = 0; i < 2; i++ ) origin[i] = Edit_Grid( origin[i], grid );
	// a slope is somewhere else there
	if( fabsf( aim->normal[2] ) < 0.999f )
		origin[2] -= (( origin[0] - aim->point[0] ) * aim->normal[0] + ( origin[1] - aim->point[1] ) * aim->normal[1] ) / aim->normal[2];
	origin[2] -= aim->normal[2] > 0.0f ? a->mins[2] : a->maxs[2];
}

static void Edit_GhostOff( void )
{
	const qboolean	moved = edit.moving >= 0;

	edit.ghost.asset = -1;
	edit.ghost.shown = false;
	edit.moving = -1;
	Edit_PutGhost();
	if( moved ) Edit_Apply();
	edit.serial++;
}

static void Edit_GhostAt( const vec3_t start, const vec3_t direction, float grid )
{
	asset_t	*a = Asset_Get( edit.ghost.asset );
	edit_aim_t	aim;
	float	away;

	edit.ghost.grid = grid;
	VectorCopy( start, edit.ghost.ray[0] );
	VectorCopy( direction, edit.ghost.ray[1] );
	edit.aimface = -1;
	edit.aimprop = -1;
	if( a )
	{
		edit.ghost.shown = Edit_AimAt( start, direction, 8192.0f, &aim );
		if( edit.ghost.shown )
		{
			edit.ghost.zone = aim.zone;
			Edit_Stand( a, &aim, edit.ghost.added, grid, edit.ghost.origin, &edit.ghost.turn );
		}
		Edit_PutGhost();
		return;
	}
	if( Edit_AimAt( start, direction, 131072.0f, &aim ))
	{
		edit.aimface = aim.face;
		VectorCopy( aim.point, edit.aim );
		away = aim.away + 0.5f;
	}
	else away = 131072.0f;
	edit.aimprop = Edit_HitProp( start, direction, &away );
}

static qboolean Edit_CanAdd( const asset_t *a, int *slot )
{
	int	i;

	*slot = -1;
	if( doc.numprops == EDIT_MAX_PROPS )
	{
		Edit_Say( "there are too many things in this map, %i are possible", EDIT_MAX_PROPS );
		return false;
	}
	if( Asset_IsWorld( a ))
	{
		if( now.numpropfaces + a->numfaces <= now.layout.numprop - EDIT_GHOST_FACES ) return true;
		Edit_Say( "there is no room left for this many triangles" );
		return false;
	}
	for( *slot = 0; *slot < MAP_MAX_SLOTS; ( *slot )++ )
	{
		for( i = 0; i < doc.numprops && doc.props[i].slot != *slot; i++ );
		if( i == doc.numprops ) break;
	}
	if( *slot < MAP_MAX_SLOTS && now.numparts + a->numfaces <= now.layout.numpart) return true;
	Edit_Say( "there is no room left for things that move or break, %i are possible", MAP_MAX_SLOTS );
	return false;
}

// a new one, in the world. Returns its number, or -1
static int Edit_AddProp( asset_t *a, const vec3_t origin, float turn, int zone, const char *keys )
{
	edit_prop_t	*prop = &doc.props[doc.numprops];
	int		slot;

	if( !Edit_UseAsset( a ) || !Edit_CanAdd( a, &slot )) return -1;
	Edit_Begin();
	memset( prop, 0, sizeof( *prop ));
	Q_strncpy( prop->asset, a->name, sizeof( prop->asset ));
	Q_strncpy( prop->keys, keys, sizeof( prop->keys ));
	prop->zone = zone;
	prop->turn = Edit_Degrees( turn );
	prop->slot = slot;
	VectorSubtract( origin, Edit_Offset( zone ), prop->origin );
	return doc.numprops++;
}

static void Edit_PutDown( void )
{
	asset_t	*a = Asset_Get( edit.ghost.asset );
	const char	*title = a ? Q_strchr( a->name, '/' ) + 1 : "";

	if( !a || !edit.ghost.shown ) return;
	if( edit.moving >= 0 )
	{
		edit_prop_t	*prop = &doc.props[edit.moving];

		Edit_Begin();
		prop->zone = edit.ghost.zone;
		prop->turn = edit.ghost.turn;
		VectorSubtract( edit.ghost.origin, Edit_Offset( prop->zone ), prop->origin );
		edit.lastprop = edit.moving;
		Edit_GhostOff();
		Edit_Done( va( "moving %s", title ));
		return;
	}
	if( Edit_IsTree( a )) Asset_SetKey( edit.ghost.keys, sizeof( edit.ghost.keys ), "seed", va( "%i", COM_RandomLong( 1, 999999 )));	// each looks different
	edit.lastprop = Edit_AddProp( a, edit.ghost.origin, edit.ghost.turn, edit.ghost.zone, edit.ghost.keys );
	if( edit.lastprop < 0 ) return;
	Edit_Apply();
	Edit_Done( va( "placing %s", title ));
}

static void Edit_StartGhost( int asset, const char *keys, float turn )
{
	edit.ghost.asset = asset;
	edit.ghost.shown = false;
	edit.ghost.added = Edit_Degrees( turn );
	Q_strncpy( edit.ghost.keys, keys, sizeof( edit.ghost.keys ));
	edit.hovers = false;
	edit.aimprop = -1;
	edit.numtaken = 0;
	edit.serial++;
}

/*
Something of the map as an asset: what hangs together there. faces: the numbers are kept until the next change
*/
static void Edit_TakeFace( int face )
{
	if( edit.numtaken < ASSET_MAX_FACES ) edit.taken[edit.numtaken++] = face;
}

static void Edit_Take( const vec3_t start, const vec3_t direction, qboolean more )
{
	edit_aim_t	aim;
	vec3_t		size;
	float		away;
	int		i, j, k, done;

	if( !more || edit.takengeometry != now.geometry ) edit.numtaken = 0;
	edit.serial++;
	if( !Edit_AimAt( start, direction, 131072.0f, &aim ) || ( away = aim.away + 0.5f, Edit_HitProp( start, direction, &away ) >= 0 ))
	{
		if( !edit.numtaken ) Edit_Say( "click a thing that belongs to the map itself" );
		return;
	}
	if( edit.numtaken && ( aim.model != edit.takenmodel ))
	{
		Edit_Say( "this moves or breaks on its own, and can not be one thing with the rest" );
		return;
	}
	edit.takengeometry = now.geometry;
	edit.takenmodel = aim.model;
	if( !edit.numtaken ) VectorCopy( aim.normal, edit.takenfront );
	if( aim.model )
	{
		const model_t	*mod = Edit_Model( aim.model );

		VectorCopy( aim.origin, edit.takenorigin );
		if( mod->nummodelsurfaces > ASSET_MAX_FACES )
		{
			Edit_Say( "this is too large" );
			return;
		}
		edit.numtaken = 0;
		for( i = 0; i < mod->nummodelsurfaces; i++ ) Edit_TakeFace( mod->firstmodelsurface + i );
	}
	else
	{
		const map_zone_t	*zone = aim.zone >= 0 ? &now.layout.zones[aim.zone] : NULL;
		const int		before = edit.numtaken;
		byte		*in;

		VectorClear( edit.takenorigin );
		for( i = 0; i < edit.numtaken; i++ ) if( edit.taken[i] == aim.face ) return;
		if( !zone || aim.face < zone->firstface || aim.face >= zone->firstface + zone->numfaces ) return;
		in = Z_Calloc( zone->numfaces );
		for( i = 0; i < edit.numtaken; i++ )
			if( edit.taken[i] >= zone->firstface && edit.taken[i] < zone->firstface + zone->numfaces ) in[edit.taken[i] - zone->firstface] = 1;
		in[aim.face - zone->firstface] = 1;
		Edit_TakeFace( aim.face );
		// every triangle that has a corner together with one of them
		for( done = before; done < edit.numtaken && edit.numtaken < ASSET_MAX_FACES; done++ )
		{
			vec3_t	v[3], w[3];

			Edit_FacePoints( now.world, edit.taken[done], v );
			for( i = 0; i < zone->numfaces; i++ )
			{
				const msurface_t	*surf = &now.world->surfaces[zone->firstface + i];

				if( in[i] || FBitSet( surf->flags, SURF_NODRAW|SURF_DRAWSKY )) continue;
				if( !BoundsIntersect( surf->info->mins, surf->info->maxs, now.world->surfaces[edit.taken[done]].info->mins, now.world->surfaces[edit.taken[done]].info->maxs )) continue;
				Edit_FacePoints( now.world, zone->firstface + i, w );
				for( j = 0; j < 9 && !in[i]; j++ )
				{
					for( k = 0; k < 3 && fabsf( v[j / 3][k] - w[j % 3][k] ) < 0.05f; k++ );
					if( k < 3 ) continue;
					in[i] = 1;
					Edit_TakeFace( zone->firstface + i );
				}
			}
		}
		Z_Free( in );
	}
	ClearBounds( edit.takenmins, edit.takenmaxs );
	for( i = 0; i < edit.numtaken; i++ )
	{
		const mextrasurf_t	*info = now.world->surfaces[edit.taken[i]].info;

		AddPointToBounds( info->mins, edit.takenmins, edit.takenmaxs );
		AddPointToBounds( info->maxs, edit.takenmins, edit.takenmaxs );
	}
	VectorAdd( edit.takenmins, edit.takenorigin, edit.takenmins );
	VectorAdd( edit.takenmaxs, edit.takenorigin, edit.takenmaxs );
	VectorSubtract( edit.takenmaxs, edit.takenmins, size );
	if( edit.numtaken >= ASSET_MAX_FACES || VectorLength( size ) > EDIT_MAX_TAKEN )
	{
		edit.numtaken = 0;
		Edit_Say( "this hangs together with the walls of the room" );
	}
}

// what the text of the entities says about this model, and lamps in the box
static void Edit_TakeFacts( asset_t *like, int quarters )
{
	char		key[MAX_TOKEN], value[MAX_TOKEN], *text = now.world->entities;
	char		classname[64] = "", keys[256] = "";
	vec3_t		origin = { 0.0f }, bottom;
	asset_light_t	light;
	int		model = 0;

	VectorSet( bottom, ( edit.takenmins[0] + edit.takenmaxs[0] ) * 0.5f, ( edit.takenmins[1] + edit.takenmaxs[1] ) * 0.5f, edit.takenmins[2] );
	while(( text = COM_ParseFile( text, key, sizeof( key ))) != NULL )
	{
		if( key[0] == '{' )
		{
			classname[0] = keys[0] = 0;
			model = 0;
			VectorClear( origin );
			memset( &light, 0, sizeof( light ));
			light.radius = 2.0f;
			continue;
		}
		if( key[0] == '}' )
		{
			if( model && model == edit.takenmodel )
			{
				Q_strncpy( like->classname, classname, sizeof( like->classname ));
				Q_strncpy( like->keys, keys, sizeof( like->keys ));
				VectorSubtract( origin, bottom, like->pivot );
				Edit_Turn( like->pivot, quarters * 90.0f, like->pivot );
				if( quarters && Asset_Key( keys, "angle" ) && Q_atof( Asset_Key( keys, "angle" )) >= 0.0f )
					Asset_SetKey( like->keys, sizeof( like->keys ), "angle", va( "%g", Edit_Degrees( Q_atof( Asset_Key( keys, "angle" )) + quarters * 90.0f )));
			}
			if(( !Q_strcmp( classname, "light" ) || !Q_strcmp( classname, "light_spot" )) && light.strength > 0.0f && like->numlights < ASSET_MAX_LIGHTS )
			{
				vec3_t	mins, maxs;
				int	i;

				for( i = 0; i < 3; i++ )
				{
					mins[i] = edit.takenmins[i] - 14.0f;
					maxs[i] = edit.takenmaxs[i] + 14.0f;
				}
				if( BoundsIntersect( origin, origin, mins, maxs ))
				{
					VectorSubtract( origin, bottom, light.at );
					Edit_Turn( light.at, quarters * 90.0f, light.at );
					light.cones[0] = light.cones[1] = 0.0f;
					like->lights[like->numlights++] = light;
				}
			}
			continue;
		}
		if(( text = COM_ParseFile( text, value, sizeof( value ))) == NULL ) break;
		if( !Q_strcmp( key, "classname" )) Q_strncpy( classname, value, sizeof( classname ));
		else if( !Q_strcmp( key, "origin" )) Q_atov( origin, value, 3 );
		else if( !Q_strcmp( key, "model" )) model = value[0] == '*' ? Q_atoi( value + 1 ) : 0;
		else if( !Q_strcmp( key, "_light" )) sscanf( value, "%f %f %f %f", &light.color[0], &light.color[1], &light.color[2], &light.strength );
		else if( !Q_strcmp( key, "_radius" )) light.radius = Q_atof( value );
		else if( key[0] != '_' && Q_strcmp( key, "was" ) && Q_strcmp( key, "targetname" ) && Q_strcmp( key, "target" ) && Q_strcmp( key, "globalname" ))
			Asset_SetKey( keys, sizeof( keys ), key, value );
	}
}

static int Edit_SaveAsset( const char *name, const char *place )
{
	const int		on = !Q_stricmp( place, "wall" ) ? ASSET_WALL : !Q_stricmp( place, "ceiling" ) ? ASSET_CEILING : ASSET_FLOOR;
	const map_layout_t	*layout = Map_Layout( now.world->name );
	const char	*problem = "";
	asset_t		like;
	size_t		size = 0;
	byte		*glb;
	int		quarters = 0, index;
	vec3_t		origin;

	if( !edit.numtaken || edit.takengeometry != now.geometry || !layout )
	{
		Edit_Say( !layout ? "start the map again first" : "nothing is selected" );
		return -1;
	}
	// what was looked at becomes its front
	if( fabsf( edit.takenfront[0] ) + fabsf( edit.takenfront[1] ) > 0.7f )
		quarters = (int)Q_rint( 4.0f - RAD2DEG( atan2f( edit.takenfront[1], edit.takenfront[0] )) / 90.0f ) & 3;
	memset( &like, 0, sizeof( like ));
	Q_strncpy( like.classname, "world", sizeof( like.classname ));
	like.solid = true;
	Edit_TakeFacts( &like, quarters );
	if( edit.takenmodel && !Q_strcmp( like.classname, "world" )) VectorClear( like.pivot );
	VectorSet( origin, ( edit.takenmins[0] + edit.takenmaxs[0] ) * 0.5f, ( edit.takenmins[1] + edit.takenmaxs[1] ) * 0.5f, edit.takenmins[2] );
	VectorSubtract( origin, edit.takenorigin, origin );
	glb = Map_MakeGlb( now.world, layout, edit.taken, edit.numtaken, origin, quarters, &size );
	index = glb ? Asset_Make( name, glb, size, &like, on, &problem ) : -1;
	if( glb ) Z_Free( glb );
	if( index < 0 ) Edit_Say( "not saved: %s", problem );
	else Edit_Say( "saved as %s", Asset_Get( index )->name );
	edit.numtaken = 0;
	edit.serial++;
	return index;
}

// map_edit prop ...
static void Edit_Prop_f( void )
{
	const char	*part = Cmd_Argv( 3 );
	const int		number = !Q_strcmp( Cmd_Argv( 2 ), "last" ) ? edit.lastprop : Q_atoi( Cmd_Argv( 2 ));
	edit_prop_t	*prop;
	asset_t		*a;
	const char	*title;
	vec3_t		at;

	if( !Q_strcmp( Cmd_Argv( 2 ), "add" ))
	{
		const vec3_t	down = { 0.0f, 0.0f, -1.0f };
		edit_aim_t	aim;

		a = Asset_Get( Asset_Find( part ));
		if( !a )
		{
			Edit_Say( "there is no %s in the folder assets", part );
			return;
		}
		if( !Edit_ReadVector( 4, at )) return;
		at[2] += 1.0f;
		if( !Edit_AimAt( at, down, 4096.0f, &aim )) aim.zone = now.layout.numzones == 1 ? 0 : -1;
		at[2] -= 1.0f;
		edit.lastprop = Edit_AddProp( a, at, Q_atof( Cmd_Argv( 7 )), aim.zone, "" );
		if( edit.lastprop < 0 ) return;
		Edit_Apply();
		Edit_Done( va( "placing %s", Q_strchr( a->name, '/' ) + 1 ));
		return;
	}
	if( number < 0 || number >= doc.numprops || !Cmd_Argv( 2 )[0] )
	{
		Con_Printf( "map_edit prop add <asset> <x> <y> <z> [turn], prop <number> move|turn|key|copy|carry|delete\n" );
		return;
	}
	prop = &doc.props[number];
	a = Edit_Asset( prop );
	title = Q_strchr( prop->asset, '/' );
	title = title ? title + 1 : prop->asset;
	if( !Q_strcmp( part, "move" ) && Edit_ReadVector( 4, at ))
	{
		if( !a || !Edit_UseAsset( a )) return;
		Edit_Begin();
		VectorSubtract( at, Edit_Offset( prop->zone ), prop->origin );
		// until map_edit done it is only a picture
		if( edit.moving != number )
		{
			edit.moving = number;
			Edit_Apply();
		}
		edit.ghost.asset = Asset_Find( prop->asset );
		edit.ghost.shown = true;
		edit.ghost.turn = prop->turn;
		edit.ghost.pulled = true;
		Q_strncpy( edit.ghost.keys, prop->keys, sizeof( edit.ghost.keys ));
		VectorCopy( at, edit.ghost.origin );
		Edit_PutGhost();
		edit.serial++;
	}
	else if( !Q_strcmp( part, "turn" ))
	{
		Edit_Begin();
		prop->turn = Edit_Degrees( prop->turn + Q_atof( Cmd_Argv( 4 )));
		Edit_Apply();
		Edit_Done( va( "turning %s", title ));
	}
	else if( !Q_strcmp( part, "key" ) && Cmd_Argc() > 4 )
	{
		Edit_Begin();
		Asset_SetKey( prop->keys, sizeof( prop->keys ), Cmd_Argv( 4 ), Cmd_Argv( 5 ));
		Edit_Apply();
		Edit_Done( va( "settings of %s", title ));
	}
	else if( !Q_strcmp( part, "size" ) && Edit_IsTree( a ))
	{
		const float	size = bound( 0.1f, Q_atof( Cmd_Argv( 4 )), 10.0f );
		edit_tree_t	t;

		Edit_TreeOfKeys( a->keys, NULL, &t );
		Edit_Begin();
		Asset_SetKey( prop->keys, sizeof( prop->keys ), "tall", va( "%.4g", t.tall * size ));
		Asset_SetKey( prop->keys, sizeof( prop->keys ), "scale", va( "%.4g", t.scale * size ));
		if( t.trunk > 0.0f ) Asset_SetKey( prop->keys, sizeof( prop->keys ), "trunk", va( "%.4g", t.trunk * size ));
		Edit_Apply();
		Edit_Done( va( "size of %s", title ));
	}
	else if( !Q_strcmp( part, "copy" ) && a )
	{
		// the copy hangs at the mouse
		if( edit.ghost.asset >= 0 ) Edit_GhostOff();
		Edit_StartGhost( Asset_Find( prop->asset ), prop->keys, a->on == ASSET_WALL ? 0.0f : prop->turn );
	}
	else if( !Q_strcmp( part, "carry" ) && a )
	{
		if( edit.ghost.asset >= 0 ) Edit_GhostOff();
		Edit_StartGhost( Asset_Find( prop->asset ), prop->keys, a->on == ASSET_WALL ? 0.0f : prop->turn );
		edit.moving = number;
		Edit_Apply();
	}
	else if( !Q_strcmp( part, "delete" ))
	{
		char	what[64];

		if( edit.ghost.asset >= 0 ) Edit_GhostOff();
		Edit_Begin();
		Q_snprintf( what, sizeof( what ), "deleting %s", title );
		memmove( prop, prop + 1, ( doc.numprops - number - 1 ) * sizeof( *prop ));
		doc.numprops--;
		edit.aimprop = -1;
		edit.lastprop = -1;
		Edit_Apply();
		Edit_Done( what );
	}
}

// what has to do with the library. False: another command
static qboolean Edit_Asset_f( const char *what )
{
	vec3_t	start, direction;

	if( !Q_strcmp( what, "assets" ))
	{
		const char	*search = Cmd_Argv( 2 );
		int		i, shown = 0;

		Asset_Scan();
		edit.scanned = true;
		edit.serial++;
		if( !Q_strcmp( search, "quiet" )) return true;
		for( i = 0; i < Asset_Count(); i++ )
		{
			const asset_t	*a = Asset_Get( i );

			if( a->gone || ( search[0] && !Q_stristr( a->name, search ))) continue;
			Con_Printf( " %s: %s%s\n", a->name, a->classname, a->numlights ? ", with light" : "" );
			shown++;
		}
		Con_Printf( "%i things\n", shown );
	}
	else if( !Q_strcmp( what, "import" ))
	{
		const char	*problem = "", *place = Cmd_Argv( 4 );
		const int		on = !Q_stricmp( place, "wall" ) ? ASSET_WALL : !Q_stricmp( place, "ceiling" ) ? ASSET_CEILING : ASSET_FLOOR;
		const int		index = Asset_Import( Cmd_Argv( 2 ), Cmd_Argv( 3 ), on, &problem );

		if( index < 0 ) Edit_Say( "%s: %s", Cmd_Argv( 2 ), problem );
		else Edit_Say( "added as %s", Asset_Get( index )->name );
		edit.serial++;
	}
	else if( !now.editable ) return false;
	else if( !Q_strcmp( what, "place" ))
	{
		asset_t	*a = Asset_Get( Asset_Find( Cmd_Argv( 2 )));

		if( edit.ghost.asset >= 0 ) Edit_GhostOff();
		if( !Cmd_Argv( 2 )[0] ) return true;
		if( !a || !Edit_UseAsset( a )) Edit_Say( "%s is missing or damaged", Cmd_Argv( 2 ));
		else Edit_StartGhost( Asset_Find( a->name ), Cmd_Argv( 3 ), 0.0f );
	}
	else if( !Q_strcmp( what, "at" ))
	{
		if( Edit_ReadVector( 2, start ) && Edit_ReadVector( 5, direction ))
		{
			VectorNormalize( direction );
			Edit_GhostAt( start, direction, Q_atof( Cmd_Argv( 8 )));
		}
	}
	else if( !Q_strcmp( what, "turn" ))
	{
		edit.ghost.added = Edit_Degrees( edit.ghost.added + Q_atof( Cmd_Argv( 2 )));
		if( edit.ghost.asset >= 0 && edit.ghost.shown )
		{
			VectorCopy( edit.ghost.ray[0], start );
			VectorCopy( edit.ghost.ray[1], direction );
			Edit_GhostAt( start, direction, edit.ghost.grid );
		}
	}
	else if( !Q_strcmp( what, "put" )) Edit_PutDown();
	else if( !Q_strcmp( what, "take" ))
	{
		if( Edit_ReadVector( 2, start ) && Edit_ReadVector( 5, direction ))
		{
			VectorNormalize( direction );
			Edit_Take( start, direction, !Q_strcmp( Cmd_Argv( 8 ), "more" ));
		}
	}
	else if( !Q_strcmp( what, "save" )) Edit_SaveAsset( Cmd_Argv( 2 ), Cmd_Argv( 3 ));
	else if( !Q_strcmp( what, "prop" )) Edit_Prop_f();
	else return false;
	return true;
}

static void MapEdit_f( void )
{
	const char	*what = Cmd_Argv( 1 );
	const int		number = Q_atoi( Cmd_Argv( 2 ));
	vec3_t		at, direction;

	if( Edit_Asset_f( what )) return;
	if( !now.world )
	{
		Con_Printf( "Only maps from a .glb can be edited\n" );
		return;
	}
	if( !what[0] || !Q_strcmp( what, "status" ))
	{
		Edit_Print();
		return;
	}
	if( !Q_strcmp( what, "create" ))
	{
		Edit_Create();
		return;
	}
	if( !now.editable )
	{
		Edit_Say( "make it editable first" );
		return;
	}

	if( !Q_strcmp( what, "zone" ))
	{
		const int	zone = Q_isdigit( Cmd_Argv( 2 )) ? number : Edit_ZoneByName( Cmd_Argv( 2 ));

		if( zone >= 0 && zone < doc.numzones && Edit_ReadVector( 3, at )) Edit_MoveZoneTo( zone, at );
		else Con_Printf( "map_edit zone <name> <x> <y> <z>\n" );
	}
	else if( !Q_strcmp( what, "done" )) Edit_Done( Cmd_Argc() > 2 ? Cmd_Argv( 2 ) : "change" );
	else if( !Q_strcmp( what, "hover" ))
	{
		if( Edit_ReadVector( 2, at ) && Edit_ReadVector( 5, direction ))
		{
			VectorNormalize( direction );
			Edit_Hover( at, direction );
		}
		else edit.hovers = false;
	}
	else if( !Q_strcmp( what, "aim" ))
	{
		float	fraction = 1.0f;

		edit.hovers = false;
		if( Edit_ReadVector( 2, at ) && Edit_ReadVector( 5, direction ))
		{
			VectorNormalize( direction );
			Edit_Aim( at, direction, &fraction );
		}
	}
	else if( !Q_strcmp( what, "go" ))
	{
		// there, and look at a second place
		if( Edit_ReadVector( 2, at )) SV_EditGo( at, Edit_ReadVector( 5, direction ) ? direction : NULL );
	}
	else if( !Q_strcmp( what, "choose" )) Edit_Connect();
	else if( !Q_strcmp( what, "cancel" ))
	{
		if( edit.ghost.asset >= 0 ) Edit_GhostOff();
		edit.hovers = edit.chooses = false;
		edit.numtaken = 0;
		edit.serial++;
	}
	else if( !Q_strcmp( what, "way" ) && number >= 0 && number < doc.numways )
	{
		edit_way_t	*way = &doc.ways[number];
		const char	*part = Cmd_Argv( 3 );
		const int		index = Q_atoi( Cmd_Argv( 4 ));

		Edit_Begin();
		if( !Q_strcmp( part, "point" ) && index >= 0 && index < way->numpath && Edit_ReadVector( 5, at ))
		{
			VectorCopy( at, way->path[index] );
			Edit_Apply();
			return;	// it goes on: map_edit done
		}
		if( !Q_strcmp( part, "level" ))
		{
			way->level = Q_atof( Cmd_Argv( 4 ));
			Edit_Apply();
			return;
		}
		if( !Q_strcmp( part, "add" ) && way->numpath < SHAPE_MAX_PATH && index >= 0 && index <= way->numpath && Edit_ReadVector( 5, at ))
		{
			memmove( way->path[index + 1], way->path[index], ( way->numpath - index ) * sizeof( vec3_t ));
			VectorCopy( at, way->path[index] );
			way->numpath++;
			Edit_Apply();
			Edit_Done( "new point" );
		}
		else if( !Q_strcmp( part, "remove" ) && index >= 0 && index < way->numpath )
		{
			memmove( way->path[index], way->path[index + 1], ( way->numpath - index - 1 ) * sizeof( vec3_t ));
			way->numpath--;
			Edit_Apply();
			Edit_Done( "removed point" );
		}
		else if( !Q_strcmp( part, "straight" ))
		{
			way->numpath = 0;
			Edit_Apply();
			Edit_Done( "straight tunnel" );
		}
		else if( !Q_strcmp( part, "water" ))
		{
			Edit_SetWater( way, index != 0 );
			Edit_Apply();
			Edit_Done( way->water ? "water in the tunnel" : "no water in the tunnel" );
		}
		else if( !Q_strcmp( part, "walls" ))
		{
			way->walls = bound( 0, index, 3 );
			if( way->walls == 3 ) Q_strncpy( way->texture, Cmd_Argv( 5 ), sizeof( way->texture ));
			Edit_Apply();
			Edit_Done( "texture of the tunnel" );
		}
		else if( !Q_strcmp( part, "delete" ))
		{
			memmove( way, way + 1, ( doc.numways - number - 1 ) * sizeof( *way ));
			doc.numways--;
			Edit_Apply();
			Edit_Done( "deleted tunnel" );
		}
		else Edit_Done( "change" );
	}
	else if( !Q_strcmp( what, "object" )) Edit_Object_f();
	else if( !Q_strcmp( what, "holes" )) Edit_SearchHoles(), edit.serial++;
	else if( !Q_strcmp( what, "close" ))
	{
		const qboolean	all = !Q_strcmp( Cmd_Argv( 2 ), "all" );
		int		i, closed = 0;

		if( !all && ( number < 0 || number >= edit.numholes )) return;
		Edit_Begin();
		for( i = 0; i < edit.numholes; i++ )
			if( all || i == number ) closed += Edit_CloseHole( i );
		if( !all )
		{
			// the others stay in the list
			memmove( &edit.holes[number], &edit.holes[number + 1], ( edit.numholes - number - 1 ) * sizeof( *edit.holes ));
			edit.numholes--;
			i = edit.numholes;
			Edit_Apply();
			Edit_Done( "closed hole" );
			edit.searched = true;
			edit.numholes = i;
		}
		else
		{
			Edit_Apply();
			Edit_Done( "closed holes" );
		}
		edit.serial++;
		Edit_Say( closed == 1 ? "%i hole closed" : "%i holes closed", closed );
	}
	else if( !Q_strcmp( what, "open" ) && number >= 0 && number < doc.numpatches )
	{
		Edit_Begin();
		memmove( &doc.patches[number], &doc.patches[number + 1], ( doc.numpatches - number - 1 ) * sizeof( doc.patches[0] ));
		doc.numpatches--;
		Edit_Apply();
		Edit_Done( "opened hole" );
	}
	else if( !Q_strcmp( what, "undo" )) Edit_Step( true );
	else if( !Q_strcmp( what, "redo" )) Edit_Step( false );
	else if( !Q_strcmp( what, "finish" )) Edit_Finish();
	else if( !Q_strcmp( what, "export" ))
	{
		if( edit.before ) Edit_Done( "change" );
		if( !Map_Layout( now.world->name )) Edit_Say( "start the map again first" );
		else
		{
			map_layout_t	layout = *Map_Layout( now.world->name );
			char		path[MAX_QPATH];

			Q_snprintf( path, sizeof( path ), "maps/%s/world.glb", now.map );
			Edit_Say( Map_WriteGlb( path, now.world, &layout, now.numfaces, now.numvolumes ) ? "%s is written" : "cannot write %s", path );
		}
	}
	else Con_Printf( "map_edit: status, create, zone, done, aim, hover, go, choose, cancel, way, holes, close, open, object, assets, import, place, at, turn, put, prop, take, save, undo, redo, finish, export\n" );
}

void MapEdit_Init( void )
{
	edit.moving = edit.aimprop = edit.lastprop = edit.ghost.asset = edit.object = edit.pointed = -1;
	Cmd_AddCommand( "map_edit", MapEdit_f, "change a map from a .glb while it runs, see docs/map-editor.md" );
}
