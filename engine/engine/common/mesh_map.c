/*
mesh_map.c - maps made in Blender

Turns maps/<name>/world.glb into a BSP2 file in memory. There is no tree in it: one leaf holds the whole map, and
everything collides with the triangles (mesh_trace.c). See Documentation/mesh-maps.md.
*/
#include "common.h"
#include "mod_local.h"
#include "xash3d_mathlib.h"
#include "mesh_map.h"
#include "mesh_edit.h"
#include "gltf.h"
#include "world_size.h"
#include "wadfile.h"

#define MAP_MAX_TEXTURES	1024
// of the 4096 models of the engine. What the editor adds comes on top, the rest is for monsters, weapons and sprites
#define MAP_MAX_MODELS	3300
// Blender counts 683 lumen for each watt, but nobody means that: lamps of 100 to 1000 W are usual there. With MAP_LAMP_SCALE a
// lamp of 40 W is as bright as a common one of the campaign (_light 70). The game adapts to a sun as it is
#define MAP_SUN_SCALE	( 255.0f / 7000.0f )	// the same for the sun, see rt_sun
#define MAP_FAR		1048576.0f
#define MAP_MAX_FILES	32
// what the editor can add while the game runs
#define MAP_SPARE_FACES	12288
#define MAP_SPARE_WATER	4096
#define MAP_SPARE_MODELS	48
#define MAP_PROP_FACES	24576	// things that are placed: those of the world
#define MAP_PART_FACES	8192	// and those that are entities

typedef struct
{
	byte	*data;
	size_t	size, room;
} lump_t;

typedef struct
{
	const cgltf_material	*material;
	const byte	*bytes;		// the picture
	int		size;
	int		width, height;
	int		flags;		// TEX_
	char		name[16];
	dmappicture_t	picture;
} map_texture_t;

// one .glb
typedef struct
{
	char		name[MAX_QPATH];
	cgltf_data	*gltf;
	byte		*file;
	int		*owners;		// per node: the node of the entity it is a part of, or -1 for the world
	json_t		*extras;		// per node
	int		*zones;		// per node: which zone of the map, or -1
	char		zonenames[MAP_MAX_ZONES][32];
	int		numzones;
} map_file_t;

typedef struct
{
	const char	*path;
	map_file_t	files[MAP_MAX_FILES];
	int		numfiles;
	const map_file_t	*from;		// the one that is read now
	vec3_t		offset;		// where its zone is
	const edit_move_t	*move;		// of the object that is read now, or NULL
	lump_t		objects;		// map_object_t
	map_layout_t	layout;
	vec3_t		offsets[MAP_MAX_ZONES];
	qboolean		editable;
	lump_t		lumps[HEADER_LUMPS];
	map_texture_t	textures[MAP_MAX_TEXTURES];
	int		numtextures;
	char		wads[MAX_TOKEN];
	int		skipped;
} map_compiler_t;

static struct
{
	char	path[MAX_QPATH];
	int	time;
	byte	*data;
	size_t	size;
	map_layout_t	layout;
} map_last;

/*
------------------------------------------------------------------------------
	output
------------------------------------------------------------------------------
*/
static void *Lump_Add( lump_t *lump, const void *data, size_t size )
{
	if( lump->size + size > lump->room )
	{
		lump->room = Q_max( lump->room * 2, lump->size + size + 4096 );
		lump->data = Z_Realloc( lump->data, lump->room );
	}
	if( data ) memcpy( lump->data + lump->size, data, size );
	else memset( lump->data + lump->size, 0, size );
	lump->size += size;
	return lump->data + lump->size - size;
}

static void Map_Write( map_compiler_t *c, const char *text )
{
	Lump_Add( &c->lumps[LUMP_ENTITIES], text, Q_strlen( text ));
}

// quotes would end the value
static void Map_WriteKey( map_compiler_t *c, const char *key, const char *value )
{
	char	line[MAX_TOKEN * 2], *p;

	Q_snprintf( line, sizeof( line ), "%s\n%s", key, value );
	for( p = line; *p; p++ )
		if( *p == '"' ) *p = '\'';
	p = Q_strchr( line, '\n' );
	*p = 0;
	Map_Write( c, "\"" );
	Map_Write( c, line );
	Map_Write( c, "\" \"" );
	Map_Write( c, p + 1 );
	Map_Write( c, "\"\n" );
}

/*
------------------------------------------------------------------------------
	places. Blender's -Y is the front, as for characters, and becomes +X
------------------------------------------------------------------------------
*/
void Map_Point( const float in[3], vec3_t out )
{
	int	i;

	out[0] = in[2] * GLTF_UNITS;
	out[1] = in[0] * GLTF_UNITS;
	out[2] = in[1] * GLTF_UNITS;
	// metres and back leave a rest: what was on the grid of a map editor is on it again, so that nobody stands in the floor
	for( i = 0; i < 3; i++ )
	{
		float	grid = Q_rint( out[i] * 16.0f ) / 16.0f;

		if( fabsf( out[i] - grid ) < 0.004f ) out[i] = grid;
	}
}

static void Map_Transform( const map_compiler_t *c, const float m[16], const float in[3], vec3_t out )
{
	float	p[3];
	int	i;

	for( i = 0; i < 3; i++ )
		p[i] = m[i] * in[0] + m[4 + i] * in[1] + m[8 + i] * in[2] + m[12 + i];
	Map_Point( p, out );
	VectorAdd( out, c->offset, out );
	if( c->move ) MapEdit_MovePoint( c->move, c->offset, out );
}

// what the editor did with it, or with what it hangs on
static const edit_move_t *Map_FindMove( const map_compiler_t *c, const cgltf_node *node )
{
	const int	zone = c->from->zones[node - c->from->gltf->nodes];

	if( !c->editable || zone < 0 ) return NULL;
	for( ; node; node = node->parent )
	{
		const edit_move_t	*move = node->name ? MapEdit_Move( node->name, c->layout.zones[zone].name ) : NULL;

		if( move ) return move;
	}
	return NULL;
}

// an object for the editor. Its faces are the last ones that were added
static void Map_AddObject( map_compiler_t *c, const cgltf_node *node, const char *classname, int model, int firstface, const vec3_t origin, const vec3_t angles )
{
	const cgltf_node	*owner = node->parent;
	map_object_t	*o;
	int		i, zone = c->from->zones[node - c->from->gltf->nodes];

	if( !c->editable || !node->name || !node->name[0] || zone < 0 ) return;
	o = Lump_Add( &c->objects, NULL, sizeof( *o ));
	memset( o, 0, sizeof( *o ));
	Q_strncpy( o->name, node->name, sizeof( o->name ));
	Q_strncpy( o->classname, classname, sizeof( o->classname ));
	o->zone = zone;
	o->model = model;
	o->owner = -1;
	o->firstface = firstface;
	o->numfaces = c->lumps[LUMP_FACES].size / sizeof( dface32_t ) - firstface;
	VectorCopy( origin, o->origin );
	VectorCopy( angles, o->angles );
	if( owner && owner->name && ( owner->mesh || c->from->owners[owner - c->from->gltf->nodes] >= 0 ))
	{
		const map_object_t	*all = (map_object_t *)c->objects.data;
		const int		count = c->objects.size / sizeof( *all ) - 1;

		for( i = 0; i < count && o->owner < 0; i++ )
			if( all[i].zone == zone && !Q_strcmp( all[i].name, owner->name )) o->owner = i;
	}
	ClearBounds( o->mins, o->maxs );
	for( i = firstface * 3; i < ( firstface + o->numfaces ) * 3; i++ )
	{
		vec3_t	p;

		VectorAdd((( dvertex_t *)c->lumps[LUMP_VERTEXES].data )[i].point, origin, p );
		AddPointToBounds( p, o->mins, o->maxs );
	}
	if( !o->numfaces )
	{
		VectorCopy( origin, o->mins );
		VectorCopy( origin, o->maxs );
	}
}

// where something looks to, whose own front is this axis of glTF
static void Map_Direction( const float m[16], int axis, float sign, vec3_t out )
{
	VectorSet( out, m[axis * 4 + 2] * sign, m[axis * 4] * sign, m[axis * 4 + 1] * sign );
	VectorNormalize( out );
}

// pitch: positive is down
static void Map_Angles( const vec3_t forward, vec3_t angles )
{
	const float	flat = sqrtf( forward[0] * forward[0] + forward[1] * forward[1] );

	angles[0] = RAD2DEG( atan2f( -forward[2], flat ));
	angles[1] = flat > 0.0001f ? RAD2DEG( atan2f( forward[1], forward[0] )) : 0.0f;
	angles[2] = 0.0f;
	if( angles[1] < -0.01f ) angles[1] += 360.0f;
}

/*
------------------------------------------------------------------------------
	materials
------------------------------------------------------------------------------
*/
static const struct { const char *name; int flags; } map_tools[] =
{
	{ "clip", TEX_NODRAW|TEX_CLIP },
	{ "null", TEX_NODRAW },
	{ "nodraw", TEX_NODRAW },
	{ "trigger", TEX_NODRAW },
	{ "aaatrigger", TEX_NODRAW },
};

int Map_ToolFlags( const char *material )
{
	int	i;

	for( i = 0; i < (int)ARRAYSIZE( map_tools ); i++ )
		if( !Q_strcmp( material, map_tools[i].name )) return map_tools[i].flags;
	return 0;
}

// a texture of the wads, for a material that only has its name
static qboolean Map_FindInWads( map_compiler_t *c, map_texture_t *texture )
{
	search_t	*wads = FS_Search( "*.wad", true, false );
	qboolean	found = false;
	int	i;

	for( i = 0; wads && i < wads->numfilenames && !found; i++ )
	{
		byte	*mip = FS_LoadFile( va( "%s/%s.mip", wads->filenames[i], texture->name ), NULL, false );

		if( !mip ) continue;
		texture->width = ((mip_t *)mip )->width;
		texture->height = ((mip_t *)mip )->height;
		if( !Q_stristr( c->wads, wads->filenames[i] ))
		{
			Q_strncat( c->wads, wads->filenames[i], sizeof( c->wads ));
			Q_strncat( c->wads, ";", sizeof( c->wads ));
		}
		Mem_Free( mip );
		found = true;
	}
	if( wads ) Mem_Free( wads );
	return found;
}

static int Map_Texture( map_compiler_t *c, const cgltf_material *material )
{
	static const float	plain[4] = { 0.6f, 0.6f, 0.6f, 1.0f };
	const cgltf_texture	*picture = material ? material->pbr_metallic_roughness.base_color_texture.texture : NULL;
	map_texture_t	*texture;
	char		name[64], *dot, *label;
	const char	*extension;
	int		i;

	for( i = 0; i < c->numtextures; i++ )
		if( c->textures[i].material == material ) return i;
	if( c->numtextures == MAP_MAX_TEXTURES ) return 0;

	texture = &c->textures[c->numtextures++];
	texture->material = material;
	texture->width = texture->height = 64;
	Q_strncpy( name, material && material->name && material->name[0] ? material->name : "plain", sizeof( name ));
	Q_strnlwr( name, name, sizeof( name ));
	// a copy in Blender is called name.001
	dot = Q_strrchr( name, '.' );
	if( dot && Q_strlen( dot ) == 4 && Q_isdigit( dot + 1 )) *dot = 0;
	if(( label = Q_strrchr( name, '@' )) && label > name )
	{
		*label++ = 0;
		Q_strncpy( texture->picture.label, label, sizeof( texture->picture.label ));
	}
	if( Q_strlen( name ) >= sizeof( texture->name ))
		Con_Printf( S_WARN "%s: the name of material \"%s\" is cut to 15 letters\n", c->path, name );
	Q_strncpy( texture->name, name, sizeof( texture->name ));

	texture->flags = Map_ToolFlags( name );

	extension = Gltf_Image( picture ? picture->image : NULL, &texture->bytes, &texture->size, &texture->width, &texture->height );
	if( extension )
	{
		Q_strncpy( texture->picture.extension, extension, sizeof( texture->picture.extension ));
		texture->picture.size = texture->size;
	}
	else
	{
		texture->size = 0;
		if( picture )
			Con_Printf( S_WARN "%s: material \"%s\" has a color image that is neither PNG nor JPEG\n", c->path, name );
		else if( !texture->flags ) Map_FindInWads( c, texture );
	}
	Gltf_Color( material ? material->pbr_metallic_roughness.base_color_factor : plain, texture->picture.color );

	for( i = 0; i < c->numtextures - 1; i++ )
	{
		const map_texture_t	*other = &c->textures[i];

		if( Q_strcmp( other->name, texture->name ) || Q_strcmp( other->picture.label, texture->picture.label )) continue;
		if( other->size == texture->size && !memcmp( other->picture.color, texture->picture.color, sizeof( texture->picture.color ))
			&& ( !texture->size || !memcmp( other->bytes, texture->bytes, texture->size )))
		{
			// joined maps bring the same material twice. It must be one: series like +0name look for their parts by name
			c->numtextures--;
			memset( texture, 0, sizeof( *texture ));
			return i;
		}
		// Material and Material.001 are often two different things
		if( material && material->name )
		{
			Q_strncpy( texture->name, material->name, sizeof( texture->name ));
			Q_strnlwr( texture->name, texture->name, sizeof( texture->name ));
		}
		break;
	}
	return (int)( texture - c->textures );
}

static void Map_WriteTextures( map_compiler_t *c, lump_t *pictures )
{
	lump_t	*lump = &c->lumps[LUMP_TEXTURES];
	int	i, offset;

	Lump_Add( lump, &c->numtextures, sizeof( int ));
	offset = (int)( sizeof( int ) * ( 1 + c->numtextures ));
	for( i = 0; i < c->numtextures; i++, offset += sizeof( mip_t ))
		Lump_Add( lump, &offset, sizeof( offset ));
	for( i = 0; i < c->numtextures; i++ )
	{
		mip_t	mip;

		memset( &mip, 0, sizeof( mip ));
		Q_strncpy( mip.name, c->textures[i].name, sizeof( mip.name ));
		mip.width = c->textures[i].width;
		mip.height = c->textures[i].height;
		Lump_Add( lump, &mip, sizeof( mip ));
	}

	offset = c->numtextures * sizeof( dmappicture_t );
	for( i = 0; i < c->numtextures; i++ )
	{
		c->textures[i].picture.offset = offset;
		offset += c->textures[i].size;
		Lump_Add( pictures, &c->textures[i].picture, sizeof( dmappicture_t ));
	}
	for( i = 0; i < c->numtextures; i++ )
		if( c->textures[i].size ) Lump_Add( pictures, c->textures[i].bytes, c->textures[i].size );
}

/*
------------------------------------------------------------------------------
	triangles. Each is a face with a texture mapping of its own, so any UV map can be written
------------------------------------------------------------------------------
*/
qboolean Map_FacePlane( const vec3_t v[3], const float uv[3][2], const double size[2], dplane_t *plane, float vecs[2][4] )
{
	double	a[3], b[3], n[3], aa, ab, bb, det, length;
	int	i, j, axis = 0;

	for( i = 0; i < 3; i++ )
	{
		a[i] = (double)v[1][i] - v[0][i];
		b[i] = (double)v[2][i] - v[0][i];
	}
	n[0] = a[1] * b[2] - a[2] * b[1];
	n[1] = a[2] * b[0] - a[0] * b[2];
	n[2] = a[0] * b[1] - a[1] * b[0];
	length = sqrt( n[0] * n[0] + n[1] * n[1] + n[2] * n[2] );
	aa = a[0] * a[0] + a[1] * a[1] + a[2] * a[2];
	bb = b[0] * b[0] + b[1] * b[1] + b[2] * b[2];
	ab = a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
	det = aa * bb - ab * ab;
	if( length < 0.001 || length < 0.0001 * Q_max( aa, bb )) return false;	// a line

	memset( plane, 0, sizeof( *plane ));
	for( i = 0; i < 3; i++ )
	{
		plane->normal[i] = n[i] / length;
		if( fabsf( plane->normal[i] ) > fabsf( plane->normal[axis] )) axis = i;
	}
	if( fabsf( plane->normal[axis] ) > 0.999999f )
	{
		const float	sign = plane->normal[axis] > 0.0f ? 1.0f : -1.0f;

		VectorClear( plane->normal );
		plane->normal[axis] = sign;
	}
	plane->dist = DotProduct( plane->normal, v[0] );
	plane->type = PlaneTypeForNormal( plane->normal );

	for( i = 0; i < 2; i++ )
	{
		// whole repeats don't change the picture, and small numbers are more precise
		const double	whole = floor( Q_min( uv[0][i], Q_min( uv[1][i], uv[2][i] )));
		const double	d1 = ( (double)uv[1][i] - uv[0][i] ) * size[i], d2 = ( (double)uv[2][i] - uv[0][i] ) * size[i];
		const double	ka = ( d1 * bb - d2 * ab ) / det, kb = ( d2 * aa - d1 * ab ) / det;
		double		offset = ( uv[0][i] - whole ) * size[i];

		for( j = 0; j < 3; j++ )
		{
			vecs[i][j] = ka * a[j] + kb * b[j];
			offset -= (double)vecs[i][j] * v[0][j];
		}
		vecs[i][3] = offset;
	}
	if( VectorIsNull( vecs[0] ) || VectorIsNull( vecs[1] ))
	{
		// nothing is unwrapped here: one texel per unit
		memset( vecs, 0, sizeof( float ) * 8 );
		vecs[0][axis == 0 ? 1 : 0] = 1.0f;
		vecs[1][axis == 2 ? 1 : 2] = -1.0f;
	}
	return true;
}

static void Map_AddFace( map_compiler_t *c, const vec3_t v[3], const dplane_t *plane, const float vecs[2][4], int texture, int flags )
{
	const int		face = c->lumps[LUMP_FACES].size / sizeof( dface32_t );
	dtexinfo_t	info;
	dface32_t		out;
	int		i;

	memset( &info, 0, sizeof( info ));
	info.miptex = texture;
	info.faceinfo = -1;
	info.flags = TEX_SPECIAL|c->textures[texture].flags|flags;
	memcpy( info.vecs, vecs, sizeof( info.vecs ));

	memset( &out, 0, sizeof( out ));
	out.planenum = face;
	out.texinfo = face;
	out.firstedge = c->lumps[LUMP_SURFEDGES].size / sizeof( dsurfedge_t );
	out.numedges = 3;
	memset( out.styles, 255, sizeof( out.styles ));
	out.lightofs = -1;

	for( i = 0; i < 3; i++ )
	{
		static const int	order[3] = { 0, 2, 1 };	// seen from the front, the points of a BSP go clockwise
		const int		first = face * 3;
		dedge32_t		edge = {{ first + i, first + ( i + 1 ) % 3 }};
		dsurfedge_t	number = c->lumps[LUMP_EDGES].size / sizeof( dedge32_t );
		dvertex_t		vertex;

		VectorCopy( v[order[i]], vertex.point );
		Lump_Add( &c->lumps[LUMP_VERTEXES], &vertex, sizeof( vertex ));
		Lump_Add( &c->lumps[LUMP_EDGES], &edge, sizeof( edge ));
		Lump_Add( &c->lumps[LUMP_SURFEDGES], &number, sizeof( number ));
	}
	Lump_Add( &c->lumps[LUMP_PLANES], plane, sizeof( *plane ));
	Lump_Add( &c->lumps[LUMP_TEXINFO], &info, sizeof( info ));
	Lump_Add( &c->lumps[LUMP_FACES], &out, sizeof( out ));
}

static void Map_AddTriangle( map_compiler_t *c, vec3_t v[3], const float uv[3][2], int texture, int flags )
{
	const double	size[2] = { c->textures[texture].width, c->textures[texture].height };
	dplane_t		plane;
	float		vecs[2][4];

	if( Map_FacePlane( (const vec3_t *)v, uv, size, &plane, vecs )) Map_AddFace( c, (const vec3_t *)v, &plane, vecs, texture, flags );
	else c->skipped++;
}

static void Map_AddMesh( map_compiler_t *c, const cgltf_node *node, const vec3_t origin )
{
	const json_t	*extras = &c->from->extras[node - c->from->gltf->nodes];
	const int		flags = Json_Float( extras, 0, "solid", 1.0f ) != 0.0f ? 0 : TEX_NOTSOLID;
	float		m[16];
	size_t		p, n;

	cgltf_node_transform_world( node, m );
	for( p = 0; p < node->mesh->primitives_count; p++ )
	{
		const cgltf_primitive	*prim = &node->mesh->primitives[p];
		const int			texture = Map_Texture( c, prim->material );
		const size_t		count = Gltf_NumCorners( prim );

		for( n = 0; n + 2 < count; n += 3 )
		{
			vec3_t	v[3];
			float	uv[3][2];
			int	i;

			Gltf_Triangle( prim, n, Gltf_IsMirrored( m ), v, uv );
			for( i = 0; i < 3; i++ )
			{
				Map_Transform( c, m, v[i], v[i] );
				VectorSubtract( v[i], origin, v[i] );
			}
			Map_AddTriangle( c, v, uv, texture, flags );
		}
	}
}

static int Map_NumFaces( const map_compiler_t *c )
{
	return c->lumps[LUMP_FACES].size / sizeof( dface32_t );
}

static void Map_UseFile( map_compiler_t *c, const map_file_t *file, int zone )
{
	c->from = file;
	VectorClear( c->offset );
	if( zone >= 0 ) VectorCopy( c->offsets[zone], c->offset );
}

// a model of the faces since this one
static void Map_CloseModel( map_compiler_t *c, int first, int bounded, const vec3_t origin )
{
	dmodel_t	*model = Lump_Add( &c->lumps[LUMP_MODELS], NULL, sizeof( dmodel_t ));
	int	i;

	ClearBounds( model->mins, model->maxs );
	for( i = first * 3; i < bounded * 3; i++ )
		AddPointToBounds(((dvertex_t *)c->lumps[LUMP_VERTEXES].data )[i].point, model->mins, model->maxs );
	if( bounded == first )
	{
		VectorClear( model->mins );
		VectorClear( model->maxs );
	}
	VectorCopy( origin, model->origin );
	for( i = 1; i < MAX_MAP_HULLS; i++ )
		model->headnode[i] = -1;	// the triangles take their place
	model->firstface = first;
	model->numfaces = Map_NumFaces( c ) - first;
	model->visleafs = 1;
}

// the faces of an entity. Returns false when it has none
static qboolean Map_AddModel( map_compiler_t *c, int owner, const vec3_t origin )
{
	const cgltf_data	*gltf = c->from->gltf;
	const int		first = Map_NumFaces( c );
	size_t		i;

	for( i = 0; i < gltf->nodes_count; i++ )
		if( c->from->owners[i] == owner && gltf->nodes[i].mesh ) Map_AddMesh( c, &gltf->nodes[i], origin );
	if( Map_NumFaces( c ) == first ) return false;
	Map_CloseModel( c, first, Map_NumFaces( c ), origin );
	return true;
}

// the walls: zone after zone, and room for more
static qboolean Map_AddWorld( map_compiler_t *c )
{
	static const vec3_t	nothing[3];
	const dplane_t	plane = {{ 0.0f, 0.0f, 1.0f }, 0.0f, PLANE_Z };
	const float	vecs[2][4] = {{ 1.0f }, { 0.0f, 1.0f }};
	int		z, f, used;
	size_t		i;

	for( z = 0; z < c->layout.numzones; z++ )
	{
		c->layout.zones[z].firstface = Map_NumFaces( c );
		for( f = 0; f < c->numfiles; f++ )
		{
			const map_file_t	*file = &c->files[f];

			Map_UseFile( c, file, z );
			for( i = 0; i < file->gltf->nodes_count; i++ )
			{
				const cgltf_node	*node = &file->gltf->nodes[i];
				const int		first = Map_NumFaces( c );

				if( file->owners[i] >= 0 || file->zones[i] != z || !node->mesh ) continue;
				c->move = Map_FindMove( c, node );
				if( !c->move || !c->move->gone ) Map_AddMesh( c, node, vec3_origin );
				c->move = NULL;
				Map_AddObject( c, node, "", 0, first, vec3_origin, vec3_origin );
			}
		}
		c->layout.zones[z].numfaces = Map_NumFaces( c ) - c->layout.zones[z].firstface;
	}
	used = Map_NumFaces( c );
	if( !used ) return false;
	c->layout.firstspare = used;
	if( c->editable )
	{
		c->layout.numspare = MAP_SPARE_FACES;
		for( f = 0; f < MAP_SPARE_FACES; f++ )
			Map_AddFace( c, nothing, &plane, vecs, 0, TEX_NODRAW|TEX_NOTSOLID );
		c->layout.firstprop = Map_NumFaces( c );
		c->layout.numprop = MAP_PROP_FACES;
		for( f = 0; f < MAP_PROP_FACES; f++ )
			Map_AddFace( c, nothing, &plane, vecs, 0, TEX_NODRAW|TEX_NOTSOLID );
	}
	Map_CloseModel( c, 0, used, vec3_origin );
	if( c->editable )
	{
		c->layout.firstwater = Map_NumFaces( c );
		c->layout.numwater = MAP_SPARE_WATER;
		for( f = 0; f < MAP_SPARE_WATER; f++ )
			Map_AddFace( c, nothing, &plane, vecs, 0, TEX_NODRAW|TEX_NOTSOLID );
		c->layout.firstpart = Map_NumFaces( c );
		c->layout.numpart = MAP_PART_FACES;
		for( f = 0; f < MAP_PART_FACES; f++ )
			Map_AddFace( c, nothing, &plane, vecs, 0, TEX_NODRAW|TEX_NOTSOLID );
	}
	return true;
}

/*
------------------------------------------------------------------------------
	entities: custom properties of the objects
------------------------------------------------------------------------------
*/
// a number, text, or list as the value of a key
static qboolean Map_Value( const json_t *json, int token, char *out, size_t size )
{
	const int	type = token >= 0 ? json->tokens[token].type : 0;
	int	i;

	out[0] = 0;
	if( Json_Text( json, token, out, size )) return true;
	if( type == 4 )	// a number, true or false
	{
		const char	*text = json->text + json->tokens[token].start;

		if( *text == 'n' ) return false;
		Q_snprintf( out, size, "%.7g", Json_Number( json, token, 0.0f ));
		return true;
	}
	for( i = 0; i < Json_Count( json, token ); i++ )
		Q_strncat( out, va( i ? " %.7g" : "%.7g", Json_Number( json, Json_Item( json, token, i ), 0.0f )), size );
	return i > 0;
}

static qboolean Map_HasKey( const json_t *extras, const char *key )
{
	return Json_Get( extras, 0, key ) >= 0;
}

static void Map_WriteExtras( map_compiler_t *c, const json_t *extras )
{
	int	i, token = 1;

	for( i = 0; i < Json_Size( extras, 0 ); i++ )
	{
		char	key[64], value[MAX_TOKEN];

		Json_Text( extras, token, key, sizeof( key ));
		if( Map_Value( extras, token + 1, value, sizeof( value )) && Q_strcmp( key, "solid" )
			&& !( c->move && ( !Q_strcmp( key, "origin" ) || !Q_strcmp( key, "angles" ) || ( !Q_strcmp( key, "angle" ) && Q_atof( value ) >= 0.0f ))))	// see Map_WriteEntity
			Map_WriteKey( c, key, value );
		token = Json_Skip( extras, token + 1 );
	}
}

static void Map_WriteLight( map_compiler_t *c, const cgltf_light *light, const float m[16], const json_t *extras )
{
	const qboolean	sun = light->type == cgltf_light_type_directional;
	vec3_t		forward, angles;

	if( !Map_HasKey( extras, "classname" ))
		Map_WriteKey( c, "classname", sun ? "light_environment" : light->type == cgltf_light_type_spot ? "light_spot" : "light" );
	if( !Map_HasKey( extras, "_light" ))
	{
		// candela to lumen, as the light editor does
		const float	scale = sun ? MAP_SUN_SCALE : MAP_LAMP_SCALE;

		Map_WriteKey( c, "_light", va( "%.4g %.4g %.4g %.7g", light->color[0] * 255.0f, light->color[1] * 255.0f, light->color[2] * 255.0f, light->intensity * scale ));
	}
	if( light->type == cgltf_light_type_point ) return;

	// a light of glTF shines along its -Z
	Map_Direction( m, 2, -1.0f, forward );
	if( c->move ) MapEdit_MoveDirection( c->move, forward );
	Map_Angles( forward, angles );
	if( !Map_HasKey( extras, "pitch" )) Map_WriteKey( c, "pitch", va( "%.4g", -angles[0] ));
	if( !Map_HasKey( extras, "angle" )) Map_WriteKey( c, "angle", va( "%.4g", angles[1] ));
	if( sun ) return;
	if( !Map_HasKey( extras, "_cone" )) Map_WriteKey( c, "_cone", va( "%.4g", RAD2DEG( light->spot_inner_cone_angle )));
	if( !Map_HasKey( extras, "_cone2" )) Map_WriteKey( c, "_cone2", va( "%.4g", RAD2DEG( light->spot_outer_cone_angle )));
}

static void Map_WriteEntity( map_compiler_t *c, int index, int *models )
{
	const cgltf_node	*node = &c->from->gltf->nodes[index];
	const json_t	*extras = &c->from->extras[index];
	const char	*name = node->name ? node->name : "";
	const int		firstface = Map_NumFaces( c );
	char		classname[64], value[64];
	float		m[16];
	vec3_t		origin, forward, angles;
	int		model = 0;

	cgltf_node_transform_world( node, m );
	Map_Point( m + 12, origin );
	VectorAdd( origin, c->offset, origin );
	if( !node->mesh && Json_String( extras, 0, "origin", value, sizeof( value ))) Q_atov( origin, value, 3 );	// a shape is measured from its node, to the last bit: the baked light goes by that
	Json_String( extras, 0, "classname", classname, sizeof( classname ));
	Map_Direction( m, 2, 1.0f, forward );
	Map_Angles( forward, angles );
	if( Json_String( extras, 0, "angles", value, sizeof( value ))) Q_atov( angles, value, 3 );
	else if( Map_HasKey( extras, "angle" )) VectorSet( angles, 0.0f, Json_Float( extras, 0, "angle", 0.0f ), 0.0f );
	c->move = Map_FindMove( c, node );
	if( c->move )
	{
		if( c->move->gone )
		{
			c->move = NULL;
			Map_AddObject( c, node, classname[0] ? classname : "light", 0, firstface, origin, angles );
			return;
		}
		MapEdit_MovePoint( c->move, c->offset, origin );
		if( angles[1] >= 0.0f ) MapEdit_MoveAngles( c->move, angles );	// -1 and -2: up and down
	}

	Map_Write( c, "{\n" );
	Map_WriteExtras( c, extras );
	if( c->editable && c->from->zones[index] >= 0 ) Map_WriteKey( c, "_zone", c->layout.zones[c->from->zones[index]].name );
	if( node->light ) Map_WriteLight( c, node->light, m, extras );
	if( c->move || !Map_HasKey( extras, "origin" ))
		Map_WriteKey( c, "origin", va( "%.7g %.7g %.7g", origin[0], origin[1], origin[2] ));

	if( *models == MAP_MAX_MODELS && node->mesh )
	{
		static const char	*warned;
		if( warned != c->path ) Con_Printf( S_ERROR "%s: more than %i entities with a shape, the rest has none\n", c->path, MAP_MAX_MODELS - 1 );
		warned = c->path;
	}
	if( *models < MAP_MAX_MODELS && Map_AddModel( c, index, origin ))
	{
		model = *models;
		Map_WriteKey( c, "model", va( "*%i", *models ));
		( *models )++;
		if( !Q_strcmp( classname, "func_water" ) && !Map_HasKey( extras, "skin" )) Map_WriteKey( c, "skin", "-3" );
	}
	else if( !node->light )
	{
		if( !Q_strncmp( classname, "func_", 5 ) || !Q_strncmp( classname, "trigger_", 8 ))
			if( Q_strcmp( classname, "trigger_auto" ) && Q_strcmp( classname, "trigger_relay" ) && Q_strcmp( classname, "trigger_changetarget" ) && Q_strcmp( classname, "trigger_camera" ))
				Con_DPrintf( S_WARN "%s: \"%s\" is a %s without a mesh\n", c->path, name, classname );
		if( !c->move && !Map_HasKey( extras, "angles" ) && !Map_HasKey( extras, "angle" ) && ( fabsf( angles[0] ) > 0.01f || fabsf( angles[1] ) > 0.01f ))
			Map_WriteKey( c, "angles", va( "%.5g %.5g 0", angles[0], angles[1] ));
	}
	if( c->move )
	{
		if( !node->light && angles[1] >= 0.0f && ( !model || Map_HasKey( extras, "angles" ) || Map_HasKey( extras, "angle" )))
			Map_WriteKey( c, "angles", va( "%.5g %.5g %.5g", angles[0], angles[1], angles[2] ));
	}
	if( c->editable && node->name && node->name[0] ) Map_WriteKey( c, "_object", va( "%i", (int)( c->objects.size / sizeof( map_object_t ))));
	Map_Write( c, "}\n" );
	Map_AddObject( c, node, classname[0] ? classname : "light", model, firstface, origin, angles );
	c->move = NULL;
}

/*
------------------------------------------------------------------------------
	the whole file
------------------------------------------------------------------------------
*/
static byte *Map_Finish( map_compiler_t *c, lump_t *pictures, size_t *size )
{
	const dmodel_t	*world = (dmodel_t *)c->lumps[LUMP_MODELS].data;
	dplane_t		far_ = {{ 0.0f, 0.0f, 1.0f }, -MAP_FAR, PLANE_Z };
	dnode32_t		node;
	dleaf32_t		leafs[2];
	dheader_t		header;
	dextrahdr_t	extra;
	lump_t		file;
	int		i;

	memset( &node, 0, sizeof( node ));
	memset( leafs, 0, sizeof( leafs ));
	node.planenum = c->lumps[LUMP_PLANES].size / sizeof( dplane_t );
	Lump_Add( &c->lumps[LUMP_PLANES], &far_, sizeof( far_ ));
	node.children[0] = -2;	// everything is in the second leaf
	node.children[1] = -1;
	node.firstface = world->firstface;
	node.numfaces = world->numfaces;
	leafs[0].contents = CONTENTS_SOLID;
	leafs[1].contents = CONTENTS_EMPTY;
	leafs[0].visofs = leafs[1].visofs = -1;
	leafs[1].nummarksurfaces = world->numfaces;
	for( i = 0; i < 3; i++ )
	{
		node.mins[i] = leafs[1].mins[i] = -MAP_FAR;
		node.maxs[i] = leafs[1].maxs[i] = MAP_FAR;
	}
	Lump_Add( &c->lumps[LUMP_NODES], &node, sizeof( node ));
	Lump_Add( &c->lumps[LUMP_LEAFS], leafs, sizeof( leafs ));
	for( i = 0; i < world->numfaces; i++ )
	{
		dmarkface32_t	mark = world->firstface + i;

		Lump_Add( &c->lumps[LUMP_MARKSURFACES], &mark, sizeof( mark ));
	}

	memset( &header, 0, sizeof( header ));
	memset( &extra, 0, sizeof( extra ));
	memset( &file, 0, sizeof( file ));
	header.version = QBSP2_VERSION;
	extra.id = IDEXTRAHEADER;
	extra.version = EXTRA_VERSION;
	Lump_Add( &file, &header, sizeof( header ));
	Lump_Add( &file, &extra, sizeof( extra ));
	for( i = 0; i < HEADER_LUMPS; i++ )
	{
		header.lumps[i].fileofs = file.size;
		header.lumps[i].filelen = c->lumps[i].size;
		if( c->lumps[i].size ) Lump_Add( &file, c->lumps[i].data, ( c->lumps[i].size + 3 ) & ~3 );
	}
	extra.lumps[LUMP_MAPPICTURES].fileofs = file.size;
	extra.lumps[LUMP_MAPPICTURES].filelen = pictures->size;
	Lump_Add( &file, pictures->data, pictures->size );
	memcpy( file.data, &header, sizeof( header ));
	memcpy( file.data + sizeof( header ), &extra, sizeof( extra ));
	*size = file.size;
	return file.data;
}

// where something is that was not put into a zone
static int Map_NearestZone( const map_file_t *file, const vec3_t *mins, const vec3_t *maxs, const cgltf_node *node )
{
	const char	*name = node->name ? node->name : "";
	float		m[16], best = 1e30f;
	vec3_t		p;
	int		i, j, zone = 0;

	for( i = 0; i < file->numzones; i++ )
	{
		const size_t	length = Q_strlen( file->zonenames[i] );

		if( !Q_strncmp( name, file->zonenames[i], length ) && ( name[length] == ' ' || name[length] == '_' || !name[length] )) return i;
	}
	cgltf_node_transform_world( node, m );
	Map_Point( m + 12, p );
	for( i = 0; i < file->numzones; i++ )
	{
		float	away = 0.0f, large = 0.0f;

		for( j = 0; j < 3; j++ )
		{
			const float	d = Q_max( 0.0f, Q_max( mins[i][j] - p[j], p[j] - maxs[i][j] ));

			away += d * d;
			large += maxs[i][j] - mins[i][j];
		}
		away = sqrtf( away ) + large * 0.0001f;	// inside of several: the smallest
		if( away < best )
		{
			best = away;
			zone = i;
		}
	}
	return zone;
}

// Zones are the objects at the top that hold both walls and entities: tools/blender_map.py makes one for each map
static void Map_FindZones( map_compiler_t *c, map_file_t *file, const char *whole )
{
	const cgltf_data	*gltf = file->gltf;
	const int		numnodes = (int)gltf->nodes_count;
	int		*tops = Z_Malloc( Q_max( numnodes, 1 ) * sizeof( int ));
	byte		*has = Z_Calloc( Q_max( numnodes, 1 ));
	vec3_t		mins[MAP_MAX_ZONES], maxs[MAP_MAX_ZONES];
	int		*zoneof = Z_Malloc( Q_max( numnodes, 1 ) * sizeof( int ));
	int		i, j;

	for( i = 0; i < numnodes; i++ )
	{
		const cgltf_node	*node = &gltf->nodes[i];

		while( node->parent ) node = node->parent;
		tops[i] = node - gltf->nodes;
		zoneof[i] = -1;
		if( file->owners[i] < 0 && gltf->nodes[i].mesh ) has[tops[i]] |= 1;
		if( file->owners[i] == i ) has[tops[i]] |= 2;
	}
	for( i = 0; i < numnodes; i++ )
	{
		const cgltf_node	*node = &gltf->nodes[i];

		if( node->parent || node->mesh || node->light || file->owners[i] == i || has[i] != 3 || file->numzones == MAP_MAX_ZONES ) continue;
		ClearBounds( mins[file->numzones], maxs[file->numzones] );
		Q_strncpy( file->zonenames[file->numzones], node->name && node->name[0] ? node->name : va( "zone%i", file->numzones + 1 ), sizeof( file->zonenames[0] ));
		zoneof[i] = file->numzones++;
	}
	if( !file->numzones )
	{
		Q_strncpy( file->zonenames[file->numzones++], whole, sizeof( file->zonenames[0] ));
		for( i = 0; i < numnodes; i++ ) file->zones[i] = 0;
	}
	else
	{
		for( i = 0; i < numnodes; i++ )
		{
			const cgltf_node	*node = &gltf->nodes[i];
			size_t		p;
			float		m[16];

			file->zones[i] = zoneof[tops[i]];
			if( file->zones[i] < 0 || !node->mesh || file->owners[i] >= 0 ) continue;
			cgltf_node_transform_world( node, m );
			for( p = 0; p < node->mesh->primitives_count; p++ )
			{
				const cgltf_accessor	*points = Gltf_Attribute( &node->mesh->primitives[p], cgltf_attribute_type_position, 0 );

				for( j = 0; points && points->has_min && points->has_max && j < 8; j++ )
				{
					const float	corner[3] = { ( j & 1 ? points->max : points->min )[0], ( j & 2 ? points->max : points->min )[1], ( j & 4 ? points->max : points->min )[2] };
					vec3_t		at;

					Map_Transform( c, m, corner, at );
					AddPointToBounds( at, mins[file->zones[i]], maxs[file->zones[i]] );
				}
			}
		}
		for( i = 0; i < numnodes; i++ )
			if( file->zones[i] < 0 ) file->zones[i] = Map_NearestZone( file, (const vec3_t *)mins, (const vec3_t *)maxs, &gltf->nodes[tops[i]] );
	}
	Z_Free( tops );
	Z_Free( zoneof );
	Z_Free( has );
}

static map_file_t *Map_ReadFile( map_compiler_t *c, const char *name, const char *whole )
{
	map_file_t	*file;
	cgltf_options	options;
	fs_offset_t	size;
	int		i;

	for( i = 0; i < c->numfiles; i++ )
		if( !Q_stricmp( c->files[i].name, name )) return &c->files[i];
	if( c->numfiles == MAP_MAX_FILES ) return NULL;
	file = &c->files[c->numfiles];
	Q_strncpy( file->name, name, sizeof( file->name ));
	file->file = FS_LoadFile( name, &size, false );
	if( !file->file )
	{
		Con_Printf( S_ERROR "%s is missing\n", name );
		return NULL;
	}
	memset( &options, 0, sizeof( options ));
	options.type = cgltf_file_type_glb;
	if( cgltf_parse( &options, file->file, size, &file->gltf ) != cgltf_result_success )
		Con_Printf( S_ERROR "%s is not a valid binary glTF file\n", name );
	else if( cgltf_load_buffers( &options, file->gltf, NULL ) != cgltf_result_success || cgltf_validate( file->gltf ) != cgltf_result_success )
		Con_Printf( S_ERROR "%s: the glTF data is damaged or not embedded\n", name );
	else
	{
		const int	numnodes = (int)file->gltf->nodes_count;

		c->numfiles++;
		file->owners = Z_Calloc( Q_max( numnodes, 1 ) * sizeof( int ));
		file->extras = Z_Calloc( Q_max( numnodes, 1 ) * sizeof( json_t ));
		file->zones = Z_Calloc( Q_max( numnodes, 1 ) * sizeof( int ));
		for( i = 0; i < numnodes; i++ )
			Json_Parse( &file->extras[i], file->gltf->nodes[i].extras.data );
		for( i = 0; i < numnodes; i++ )
		{
			const cgltf_node	*node = &file->gltf->nodes[i];

			for( ; node && !Map_HasKey( &file->extras[node - file->gltf->nodes], "classname" ); node = node->parent );
			file->owners[i] = node ? node - file->gltf->nodes : -1;
		}
		Map_FindZones( c, file, whole );
		return file;
	}
	if( file->gltf ) cgltf_free( file->gltf );
	Mem_Free( file->file );
	memset( file, 0, sizeof( *file ));
	return NULL;
}

// The zones of the map: those of world.glb, or what the source says
static qboolean Map_ReadZones( map_compiler_t *c, const char *map )
{
	int	i, j, k;

	if( !c->editable )
	{
		map_file_t	*file = Map_ReadFile( c, c->path, map );

		if( !file ) return false;
		c->layout.numzones = file->numzones;
		for( i = 0; i < file->numzones; i++ )
			Q_strncpy( c->layout.zones[i].name, file->zonenames[i], sizeof( c->layout.zones[i].name ));
		return true;
	}
	for( i = 0; i < MapEdit_NumZones(); i++ )
	{
		const edit_zone_t	*zone = MapEdit_Zone( i );

		Map_ReadFile( c, va( "maps/%s/source/%s", map, zone->file ), map );
		Q_strncpy( c->layout.zones[i].name, zone->name, sizeof( c->layout.zones[i].name ));
		VectorCopy( zone->offset, c->offsets[i] );
	}
	c->layout.numzones = MapEdit_NumZones();
	for( i = 0; i < c->numfiles; i++ )
	{
		map_file_t	*file = &c->files[i];
		int		number[MAP_MAX_ZONES];

		// from the zones of the file to those of the map
		for( j = 0; j < file->numzones; j++ )
		{
			number[j] = -1;
			for( k = 0; k < MapEdit_NumZones(); k++ )
			{
				const edit_zone_t	*zone = MapEdit_Zone( k );

				if( !Q_stricmp( zone->file, COM_FileWithoutPath( file->name )) && ( !zone->root[0] || !Q_strcmp( zone->root, file->zonenames[j] ))) number[j] = k;
			}
			if( number[j] < 0 ) Con_Printf( S_WARN "%s: the zone \"%s\" is not in map.json, it is left out\n", file->name, file->zonenames[j] );
		}
		for( j = 0; j < (int)file->gltf->nodes_count; j++ )
			file->zones[j] = number[file->zones[j]];
	}
	return c->numfiles > 0;
}

static byte *Map_Build( map_compiler_t *c, const char *map, size_t *size )
{
	const dedge32_t	unused = {{ 0, 0 }};
	lump_t		pictures = { NULL }, points = { NULL };
	json_t		worldkeys;
	int		i, f, models = 1, entities = 0;
	byte		*file = NULL;

	Lump_Add( &c->lumps[LUMP_EDGES], &unused, sizeof( unused ));	// the first edge can't be used
	if( !Map_ReadZones( c, map ));
	else if( !Map_AddWorld( c ))
	{
		Con_Printf( S_ERROR "%s: there is no mesh for the world. Objects with a \"classname\" are entities\n", c->path );
	}
	else
	{
		lump_t		*lump = &c->lumps[LUMP_ENTITIES];
		lump_t		head;
		const cgltf_node	*settings = NULL;
		const cgltf_scene	*scene = c->files[0].gltf->scene ? c->files[0].gltf->scene : c->files[0].gltf->scenes;

		for( f = 0; f < c->numfiles; f++ )
		{
			const map_file_t	*from = &c->files[f];

			for( i = 0; i < (int)from->gltf->nodes_count; i++ )
			{
				const cgltf_node	*node = &from->gltf->nodes[i];
				char		classname[64] = "";

				if(( from->owners[i] != i && !node->light ) || from->zones[i] < 0 ) continue;
				Json_String( &from->extras[i], 0, "classname", classname, sizeof( classname ));
				if( !Q_strcmp( classname, "worldspawn" ))
				{
					// a map that was joined from several has the settings of each
					if( !settings ) settings = node;
					else Con_Printf( S_WARN "%s: the map has the settings of \"%s\", those of \"%s\" are ignored\n", c->path, settings->name, node->name );
					continue;
				}
				Map_UseFile( c, from, from->zones[i] );
				Map_WriteEntity( c, i, &models );
				entities++;
			}
		}
		if( c->editable )
		{
			c->layout.firstmodel = models;
			c->layout.nummodels = MAP_SPARE_MODELS;
			c->layout.firstslot = models + MAP_SPARE_MODELS;
			for( i = 0; i < MAP_SPARE_MODELS + MAP_MAX_SLOTS; i++ )
				Map_CloseModel( c, Map_NumFaces( c ), Map_NumFaces( c ), vec3_origin );
			for( i = 0; i < Q_min( MapEdit_NumVolumes(), MAP_SPARE_MODELS ); i++ )
				Map_Write( c, MapEdit_VolumeEntity( i, models + i ));
			for( i = 0; i < MapEdit_NumProps(); i++ )
			{
				const char	*text = MapEdit_PropEntity( i, c->layout.firstslot );

				if( text ) Map_Write( c, text );
			}
		}
		// the wads are known only now, but the world comes first
		points = *lump;
		memset( lump, 0, sizeof( *lump ));
		// an object with the class worldspawn, or the properties of the scene
		Json_Parse( &worldkeys, settings ? settings->extras.data : scene ? scene->extras.data : NULL );
		Map_Write( c, "{\n" );
		if( !settings ) Map_WriteKey( c, "classname", "worldspawn" );
		Map_WriteExtras( c, &worldkeys );
		if( !Map_HasKey( &worldkeys, "MaxRange" ))
		{
			const dmodel_t	*world = (const dmodel_t *)c->lumps[LUMP_MODELS].data;
			vec3_t		range;

			// as far as one can see
			VectorSubtract( world->maxs, world->mins, range );
			Map_WriteKey( c, "MaxRange", va( "%.0f", Q_max( 4096.0f, ceilf( VectorLength( range )))));
			for( i = 0; i < 3; i++ )
				if( world->mins[i] < -WORLD_LIMIT || world->maxs[i] > WORLD_LIMIT ) break;
			if( i < 3 ) Con_Printf( S_WARN "%s: the world is outside of the limits of %g units\n", c->path, WORLD_LIMIT );
		}
		if( c->wads[0] && !Map_HasKey( &worldkeys, "wad" )) Map_WriteKey( c, "wad", c->wads );
		Map_Write( c, "}\n" );
		Json_Free( &worldkeys );
		if( points.size ) Lump_Add( lump, points.data, points.size );
		Lump_Add( lump, NULL, 1 );
		head = *lump;

		Map_WriteTextures( c, &pictures );
		Con_Printf( "%s: %i triangles, %i materials, %i entities, %i of them with a mesh\n", c->path,
			Map_NumFaces( c ) - c->layout.numspare - c->layout.numwater - c->layout.numprop - c->layout.numpart, c->numtextures, entities, models - 1 );
		if( c->skipped ) Con_Reportf( "%s: left out %i triangles without an area\n", c->path, c->skipped );
		if( head.size ) file = Map_Finish( c, &pictures, size );
	}

	for( f = 0; f < c->numfiles; f++ )
	{
		map_file_t	*from = &c->files[f];

		for( i = 0; i < (int)from->gltf->nodes_count; i++ )
			Json_Free( &from->extras[i] );
		cgltf_free( from->gltf );
		Mem_Free( from->file );
		Z_Free( from->owners );
		Z_Free( from->extras );
		Z_Free( from->zones );
	}
	for( i = 0; i < HEADER_LUMPS; i++ )
		if( c->lumps[i].data ) Z_Free( c->lumps[i].data );
	if( pictures.data ) Z_Free( pictures.data );
	if( points.data ) Z_Free( points.data );
	return file;
}

// where the map is: maps/<name>/source/map.json, then maps/<name>/world.glb. 0: neither, 1: world.glb, 2: the source
static int Map_SourcePath( const char *path, char *out, size_t size, char *map, size_t mapsize )
{
	string	name;

	if( Q_strnicmp( path, "maps/", 5 ) || Q_stricmp( COM_FileExtension( path ), "bsp" )) return 0;
	Q_strncpy( name, path, sizeof( name ));
	COM_StripExtension( name );
	Q_strncpy( map, name + 5, mapsize );
	Q_snprintf( out, size, "%s/source/map.json", name );
	if( FS_FileExists( out, false )) return 2;
	Q_snprintf( out, size, "%s/world.glb", name );
	return FS_FileExists( out, false ) ? 1 : 0;
}

qboolean Map_IsMesh( const char *path )
{
	char	source[MAX_QPATH], map[MAX_QPATH];

	return Map_SourcePath( path, source, sizeof( source ), map, sizeof( map )) != 0;
}

int Map_FileTime( const char *path, qboolean gamedironly )
{
	char	source[MAX_QPATH], map[MAX_QPATH];
	const int	kind = Map_SourcePath( path, source, sizeof( source ), map, sizeof( map ));
	search_t	*files;
	int	i, time;

	if( !kind ) return FS_FileTime( path, gamedironly );
	time = FS_FileTime( source, false );
	if( kind == 1 ) return time;
	files = FS_Search( va( "maps/%s/source/*.glb", map ), true, false );
	for( i = 0; files && i < files->numfilenames; i++ )
		time = Q_max( time, FS_FileTime( files->filenames[i], false ));
	if( files ) Mem_Free( files );
	return time;
}

void Map_Forget( void )
{
	map_last.time = -2;
}

const map_layout_t *Map_Layout( const char *path )
{
	char	source[MAX_QPATH], map[MAX_QPATH];

	if( !map_last.data || !Map_SourcePath( path, source, sizeof( source ), map, sizeof( map )) || Q_stricmp( map_last.path, source )) return NULL;
	map_last.layout.bsp = map_last.data;
	return &map_last.layout;
}

byte *Map_LoadFile( const char *path, fs_offset_t *length, qboolean gamedironly )
{
	char		source[MAX_QPATH], map[MAX_QPATH];
	const int		kind = Map_SourcePath( path, source, sizeof( source ), map, sizeof( map ));
	map_compiler_t	*c;
	double		started = Sys_DoubleTime();
	byte		*copy;
	int		time;

	if( !kind ) return FS_LoadFile( path, length, gamedironly );

	// it is asked for several times while a map starts
	time = Map_FileTime( path, false );
	if( !map_last.data || map_last.time != time || Q_stricmp( map_last.path, source ))
	{
		MapEdit_Detach();
		if( map_last.data ) Z_Free( map_last.data );
		if( map_last.layout.objects ) Z_Free( (void *)map_last.layout.objects );
		memset( &map_last, 0, sizeof( map_last ));
		if( kind == 2 && !MapEdit_Load( map )) return NULL;

		c = Z_Calloc( sizeof( *c ));
		c->path = source;
		c->editable = kind == 2;
		map_last.data = Map_Build( c, map, &map_last.size );
		map_last.layout = c->layout;
		map_last.layout.objects = (map_object_t *)c->objects.data;
		map_last.layout.numobjects = c->objects.size / sizeof( map_object_t );
		Z_Free( c );
		if( !map_last.data ) return NULL;
		Q_strncpy( map_last.path, source, sizeof( map_last.path ));
		map_last.time = time;
		Con_Reportf( "%s: read in %.3f sec\n", source, Sys_DoubleTime() - started );
	}

	copy = Z_Malloc( map_last.size + 1 );
	memcpy( copy, map_last.data, map_last.size );
	copy[map_last.size] = 0;
	if( length ) *length = map_last.size;
	return copy;
}
