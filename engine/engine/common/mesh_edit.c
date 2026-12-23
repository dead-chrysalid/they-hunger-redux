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
#include "mesh_trace.h"
#include "mesh_vis.h"
#include "gltf.h"

#define EDIT_FORMAT		1
#define EDIT_MAX_WAYS	96
#define EDIT_MAX_PATCHES	512
#define EDIT_MAX_HOLES	256
#define EDIT_MAX_UNDO	200
#define EDIT_MAX_FACES	4096	// of one tunnel
#define EDIT_MAX_CAPS	256	// faces of a wall that was opened
#define EDIT_MAX_WATERS	256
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

typedef struct
{
	edit_zone_t	zones[MAP_MAX_ZONES];
	int		numzones;
	edit_way_t	ways[EDIT_MAX_WAYS];
	int		numways;
	edit_patch_t	patches[EDIT_MAX_PATCHES];
	int		numpatches;
} edit_doc_t;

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
	int		geometry;			// counts changes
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
} edit;

static void Edit_Apply( void );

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

	Text_Add( &t, "{\n\t\"format\": %i,\n\t\"zones\": [", EDIT_FORMAT );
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
	int	ranges[MAP_MAX_ZONES + 1][2], count = 0, i;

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
		ranges[count++][1] = now.layout.numspare;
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
	if( !any ) return;

	while(( block = Q_strchr( in, '{' )) != NULL )
	{
		const char	*end = Q_strchr( block, '}' ), *zone, *origin;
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
			if( z >= 0 && !VectorCompare( now.offsets[z], now.entities[z] ))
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

static void Edit_WorldBounds( void )
{
	int	i;

	if( !now.layout.numzones ) return;
	ClearBounds( now.world->mins, now.world->maxs );
	for( i = 0; i <= now.layout.numzones; i++ )
	{
		vec3_t	mins, maxs;

		Mesh_PartBounds( Mesh_ForHull( &now.world->hulls[0] ), i, mins, maxs );
		if( mins[0] > maxs[0] ) continue;
		AddPointToBounds( mins, now.world->mins, now.world->maxs );
		AddPointToBounds( maxs, now.world->mins, now.world->maxs );
	}
}

static void Edit_Put( qboolean loading )
{
	static shape_face_t	faces[EDIT_MAX_FACES];
	mesh_t		*mesh = loading ? NULL : Mesh_ForHull( &now.world->hulls[0] );
	byte		*hidden;
	qboolean		dirty[MAP_MAX_ZONES] = { false }, rebuild = false, water = loading;
	int		i, j, used = 0, count, before = now.numfaces;

	if( !loading )
	{
		MeshVis_Stop();	// it reads the triangles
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
	Edit_WorldBounds();
	Edit_TellRenderer( rebuild );
}

static void Edit_Apply( void )
{
	const double	start = Sys_DoubleTime();

	Edit_Put( false );
	edit.steps++;
	edit.time += Sys_DoubleTime() - start;
	edit.longest = Q_max( edit.longest, Sys_DoubleTime() - start );
}

void MapEdit_Attach( model_t *world )
{
	const map_layout_t	*layout = Map_Layout( world->name );
	int		i;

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
	edit.aimface = -1;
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
	Edit_Put( true );
	Mod_EditPolys( world, now.layout.firstwater, now.layout.numwater );	// the renderer does it for the others when the map starts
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
	edit.numholes = 0;
	Edit_Apply();
	Edit_MoveText();
	Edit_Save();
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
		state.aimzone = Edit_ZoneOfFace( edit.aimface );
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
	Con_Printf( " %i patches, %i faces added, %i steps to undo\n", s->numpatches, now.numfaces, edit.numundo );
}

static qboolean Edit_ReadVector( int first, vec3_t out )
{
	int	i;

	if( Cmd_Argc() < first + 3 ) return false;
	for( i = 0; i < 3; i++ ) out[i] = Q_atof( Cmd_Argv( first + i ));
	return true;
}

static void MapEdit_f( void )
{
	const char	*what = Cmd_Argv( 1 );
	const int		number = Q_atoi( Cmd_Argv( 2 ));
	vec3_t		at, direction;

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
		edit.hovers = edit.chooses = false;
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
	else Con_Printf( "map_edit: status, create, zone, done, aim, hover, go, choose, cancel, way, holes, close, open, undo, redo, finish, export\n" );
}

void MapEdit_Init( void )
{
	Cmd_AddCommand( "map_edit", MapEdit_f, "change a map from a .glb while it runs, see docs/map-editor.md" );
}
