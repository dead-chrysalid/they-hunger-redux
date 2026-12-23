/*
mesh_map.c - maps made in Blender

Turns maps/<name>/world.glb into a BSP2 file in memory. There is no tree in it: one leaf holds the whole map, and
everything collides with the triangles (mesh_trace.c). See Documentation/mesh-maps.md.
*/
#include "common.h"
#include "mod_local.h"
#include "xash3d_mathlib.h"
#include "mesh_map.h"
#include "gltf.h"
#include "world_size.h"
#include "wadfile.h"

#define MAP_MAX_TEXTURES	1024
#define MAP_MAX_MODELS	1024
// Blender counts 683 lumen for each watt, but nobody means that: lamps of 100 to 1000 W are usual there. With this a lamp
// of 40 W is as bright as a common one of the campaign (_light 70). The game adapts to a sun as it is
#define MAP_LIGHT_SCALE	( 255.0f / 100000.0f )	// lumen to the fourth number of _light
#define MAP_SUN_SCALE	( 255.0f / 7000.0f )	// the same for the sun, see rt_sun
#define MAP_FAR		1048576.0f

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

typedef struct
{
	const char	*path;
	cgltf_data	*gltf;
	lump_t		lumps[HEADER_LUMPS];
	map_texture_t	textures[MAP_MAX_TEXTURES];
	int		numtextures;
	int		*owners;		// per node: the node of the entity it is a part of, or -1 for the world
	json_t		*extras;		// per node
	char		wads[MAX_TOKEN];
	int		skipped;
} map_compiler_t;

static struct
{
	char	path[MAX_QPATH];
	int	time;
	byte	*data;
	size_t	size;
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
static void Map_Point( const float in[3], vec3_t out )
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

static void Map_Transform( const float m[16], const float in[3], vec3_t out )
{
	float	p[3];
	int	i;

	for( i = 0; i < 3; i++ )
		p[i] = m[i] * in[0] + m[4 + i] * in[1] + m[8 + i] * in[2] + m[12 + i];
	Map_Point( p, out );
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
	char		name[64], *dot;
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
	if( Q_strlen( name ) >= sizeof( texture->name ))
		Con_Printf( S_WARN "%s: the name of material \"%s\" is cut to 15 letters\n", c->path, name );
	Q_strncpy( texture->name, name, sizeof( texture->name ));

	for( i = 0; i < (int)ARRAYSIZE( map_tools ); i++ )
		if( !Q_strcmp( name, map_tools[i].name )) texture->flags = map_tools[i].flags;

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

		if( Q_strcmp( other->name, texture->name )) continue;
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
static void Map_AddTriangle( map_compiler_t *c, vec3_t v[3], const float uv[3][2], int texture, int flags )
{
	const map_texture_t	*t = &c->textures[texture];
	const int		face = c->lumps[LUMP_FACES].size / sizeof( dface32_t );
	const double	size[2] = { t->width, t->height };
	double		a[3], b[3], n[3], aa, ab, bb, det, length;
	dplane_t		plane;
	dtexinfo_t	info;
	dface32_t		out;
	int		i, j, axis = 0;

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
	if( length < 0.001 || length < 0.0001 * Q_max( aa, bb ))
	{
		c->skipped++;	// a line
		return;
	}

	memset( &plane, 0, sizeof( plane ));
	for( i = 0; i < 3; i++ )
	{
		plane.normal[i] = n[i] / length;
		if( fabsf( plane.normal[i] ) > fabsf( plane.normal[axis] )) axis = i;
	}
	if( fabsf( plane.normal[axis] ) > 0.999999f )
	{
		const float	sign = plane.normal[axis] > 0.0f ? 1.0f : -1.0f;

		VectorClear( plane.normal );
		plane.normal[axis] = sign;
	}
	plane.dist = DotProduct( plane.normal, v[0] );
	plane.type = PlaneTypeForNormal( plane.normal );

	memset( &info, 0, sizeof( info ));
	info.miptex = texture;
	info.faceinfo = -1;
	info.flags = TEX_SPECIAL|t->flags|flags;
	for( i = 0; i < 2; i++ )
	{
		// whole repeats don't change the picture, and small numbers are more precise
		const double	whole = floor( Q_min( uv[0][i], Q_min( uv[1][i], uv[2][i] )));
		const double	d1 = ( (double)uv[1][i] - uv[0][i] ) * size[i], d2 = ( (double)uv[2][i] - uv[0][i] ) * size[i];
		const double	ka = ( d1 * bb - d2 * ab ) / det, kb = ( d2 * aa - d1 * ab ) / det;
		double		offset = ( uv[0][i] - whole ) * size[i];

		for( j = 0; j < 3; j++ )
		{
			info.vecs[i][j] = ka * a[j] + kb * b[j];
			offset -= (double)info.vecs[i][j] * v[0][j];
		}
		info.vecs[i][3] = offset;
	}
	if( VectorIsNull( info.vecs[0] ) || VectorIsNull( info.vecs[1] ))
	{
		// nothing is unwrapped here: one texel per unit
		memset( info.vecs, 0, sizeof( info.vecs ));
		info.vecs[0][axis == 0 ? 1 : 0] = 1.0f;
		info.vecs[1][axis == 2 ? 1 : 2] = -1.0f;
	}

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
	Lump_Add( &c->lumps[LUMP_PLANES], &plane, sizeof( plane ));
	Lump_Add( &c->lumps[LUMP_TEXINFO], &info, sizeof( info ));
	Lump_Add( &c->lumps[LUMP_FACES], &out, sizeof( out ));
}

static const cgltf_accessor *Map_Attribute( const cgltf_primitive *prim, cgltf_attribute_type type, int index )
{
	size_t	i;

	for( i = 0; i < prim->attributes_count; i++ )
		if( prim->attributes[i].type == type && prim->attributes[i].index == index ) return prim->attributes[i].data;
	return NULL;
}

static void Map_AddMesh( map_compiler_t *c, const cgltf_node *node, const vec3_t origin )
{
	const json_t	*extras = &c->extras[node - c->gltf->nodes];
	const int		flags = Json_Float( extras, 0, "solid", 1.0f ) != 0.0f ? 0 : TEX_NOTSOLID;
	float		m[16], turned;
	size_t		p, n;

	cgltf_node_transform_world( node, m );
	turned = m[0] * ( m[5] * m[10] - m[6] * m[9] ) - m[4] * ( m[1] * m[10] - m[2] * m[9] ) + m[8] * ( m[1] * m[6] - m[2] * m[5] );

	for( p = 0; p < node->mesh->primitives_count; p++ )
	{
		const cgltf_primitive	*prim = &node->mesh->primitives[p];
		const cgltf_accessor	*points = Map_Attribute( prim, cgltf_attribute_type_position, 0 );
		const cgltf_texture_view	*view = prim->material ? &prim->material->pbr_metallic_roughness.base_color_texture : NULL;
		const cgltf_accessor	*uvs = Map_Attribute( prim, cgltf_attribute_type_texcoord, view ? view->texcoord : 0 );
		const int			texture = Map_Texture( c, prim->material );
		const size_t		count = !points ? 0 : prim->indices ? prim->indices->count : points->count;

		if( prim->type != cgltf_primitive_type_triangles ) continue;
		for( n = 0; n + 2 < count; n += 3 )
		{
			vec3_t	v[3];
			float	uv[3][2] = { 0 };
			int	i;

			for( i = 0; i < 3; i++ )
			{
				const int		corner = turned < 0.0f ? 2 - i : i;
				const size_t	index = prim->indices ? cgltf_accessor_read_index( prim->indices, n + i ) : n + i;
				float		value[3] = { 0 };

				cgltf_accessor_read_float( points, index, value, 3 );
				Map_Transform( m, value, v[corner] );
				VectorSubtract( v[corner], origin, v[corner] );
				if( !uvs ) continue;
				cgltf_accessor_read_float( uvs, index, uv[corner], 2 );
				if( view && view->has_transform )
				{
					const float	x = uv[corner][0] * view->transform.scale[0], y = uv[corner][1] * view->transform.scale[1];
					const float	cs = cosf( view->transform.rotation ), sn = sinf( view->transform.rotation );

					uv[corner][0] = view->transform.offset[0] + cs * x + sn * y;
					uv[corner][1] = view->transform.offset[1] - sn * x + cs * y;
				}
			}
			Map_AddTriangle( c, v, uv, texture, flags );
		}
	}
}

// the faces of an entity, or of the world (-1). Returns false when it has none
static qboolean Map_AddModel( map_compiler_t *c, int owner, const vec3_t origin )
{
	dmodel_t	*model;
	size_t	i;
	int	first = c->lumps[LUMP_FACES].size / sizeof( dface32_t ), firstvertex = c->lumps[LUMP_VERTEXES].size / sizeof( dvertex_t );
	int	count;

	for( i = 0; i < c->gltf->nodes_count; i++ )
		if( c->owners[i] == owner && c->gltf->nodes[i].mesh ) Map_AddMesh( c, &c->gltf->nodes[i], origin );

	count = c->lumps[LUMP_FACES].size / sizeof( dface32_t ) - first;
	if( !count ) return false;
	model = Lump_Add( &c->lumps[LUMP_MODELS], NULL, sizeof( dmodel_t ));
	ClearBounds( model->mins, model->maxs );
	for( i = firstvertex; i < c->lumps[LUMP_VERTEXES].size / sizeof( dvertex_t ); i++ )
		AddPointToBounds(((dvertex_t *)c->lumps[LUMP_VERTEXES].data )[i].point, model->mins, model->maxs );
	VectorCopy( origin, model->origin );
	for( i = 1; i < MAX_MAP_HULLS; i++ )
		model->headnode[i] = -1;	// the triangles take their place
	model->firstface = first;
	model->numfaces = count;
	model->visleafs = 1;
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
		if( Map_Value( extras, token + 1, value, sizeof( value )) && Q_strcmp( key, "solid" ))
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
		const float	scale = sun ? MAP_SUN_SCALE : 4.0f * M_PI_F * MAP_LIGHT_SCALE;

		Map_WriteKey( c, "_light", va( "%.4g %.4g %.4g %.7g", light->color[0] * 255.0f, light->color[1] * 255.0f, light->color[2] * 255.0f, light->intensity * scale ));
	}
	if( light->type == cgltf_light_type_point ) return;

	// a light of glTF shines along its -Z
	Map_Direction( m, 2, -1.0f, forward );
	Map_Angles( forward, angles );
	if( !Map_HasKey( extras, "pitch" )) Map_WriteKey( c, "pitch", va( "%.4g", -angles[0] ));
	if( !Map_HasKey( extras, "angle" )) Map_WriteKey( c, "angle", va( "%.4g", angles[1] ));
	if( sun ) return;
	if( !Map_HasKey( extras, "_cone" )) Map_WriteKey( c, "_cone", va( "%.4g", RAD2DEG( light->spot_inner_cone_angle )));
	if( !Map_HasKey( extras, "_cone2" )) Map_WriteKey( c, "_cone2", va( "%.4g", RAD2DEG( light->spot_outer_cone_angle )));
}

static void Map_WriteEntity( map_compiler_t *c, int index, int *models )
{
	const cgltf_node	*node = &c->gltf->nodes[index];
	const json_t	*extras = &c->extras[index];
	const char	*name = node->name ? node->name : "";
	char		classname[64];
	float		m[16];
	vec3_t		origin, forward, angles;

	cgltf_node_transform_world( node, m );
	Map_Point( m + 12, origin );
	Json_String( extras, 0, "classname", classname, sizeof( classname ));

	Map_Write( c, "{\n" );
	Map_WriteExtras( c, extras );
	if( node->light ) Map_WriteLight( c, node->light, m, extras );
	if( !Map_HasKey( extras, "origin" ))
		Map_WriteKey( c, "origin", va( "%.7g %.7g %.7g", origin[0], origin[1], origin[2] ));

	if( *models < MAP_MAX_MODELS && Map_AddModel( c, index, origin ))
	{
		Map_WriteKey( c, "model", va( "*%i", *models ));
		( *models )++;
		if( !Q_strcmp( classname, "func_water" ) && !Map_HasKey( extras, "skin" )) Map_WriteKey( c, "skin", "-3" );
	}
	else if( !node->light )
	{
		if( !Q_strncmp( classname, "func_", 5 ) || !Q_strncmp( classname, "trigger_", 8 ))
			if( Q_strcmp( classname, "trigger_auto" ) && Q_strcmp( classname, "trigger_relay" ) && Q_strcmp( classname, "trigger_changetarget" ) && Q_strcmp( classname, "trigger_camera" ))
				Con_DPrintf( S_WARN "%s: \"%s\" is a %s without a mesh\n", c->path, name, classname );
		Map_Direction( m, 2, 1.0f, forward );
		Map_Angles( forward, angles );
		if( !Map_HasKey( extras, "angles" ) && !Map_HasKey( extras, "angle" ) && ( fabsf( angles[0] ) > 0.01f || fabsf( angles[1] ) > 0.01f ))
			Map_WriteKey( c, "angles", va( "%.5g %.5g 0", angles[0], angles[1] ));
	}
	Map_Write( c, "}\n" );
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

static byte *Map_Build( map_compiler_t *c, size_t *size )
{
	const cgltf_scene	*scene = c->gltf->scene ? c->gltf->scene : c->gltf->scenes;
	const int		numnodes = (int)c->gltf->nodes_count;
	const dedge32_t	unused = {{ 0, 0 }};
	lump_t		pictures = { NULL }, points = { NULL };
	json_t		worldkeys;
	int		i, models = 1, entities = 0;
	byte		*file = NULL;

	c->owners = Z_Calloc( Q_max( numnodes, 1 ) * sizeof( int ));
	c->extras = Z_Calloc( Q_max( numnodes, 1 ) * sizeof( json_t ));
	for( i = 0; i < numnodes; i++ )
		Json_Parse( &c->extras[i], c->gltf->nodes[i].extras.data );
	for( i = 0; i < numnodes; i++ )
	{
		const cgltf_node	*node = &c->gltf->nodes[i];

		for( ; node && !Map_HasKey( &c->extras[node - c->gltf->nodes], "classname" ); node = node->parent );
		c->owners[i] = node ? node - c->gltf->nodes : -1;
	}

	Lump_Add( &c->lumps[LUMP_EDGES], &unused, sizeof( unused ));	// the first edge can't be used
	if( !Map_AddModel( c, -1, vec3_origin ))
	{
		Con_Printf( S_ERROR "%s: there is no mesh for the world. Objects with a \"classname\" are entities\n", c->path );
	}
	else
	{
		lump_t	*lump = &c->lumps[LUMP_ENTITIES];
		lump_t	head;
		int	settings = -1;

		for( i = 0; i < numnodes; i++ )
		{
			char	classname[64] = "";

			if( c->owners[i] != i && !c->gltf->nodes[i].light ) continue;
			Json_String( &c->extras[i], 0, "classname", classname, sizeof( classname ));
			if( !Q_strcmp( classname, "worldspawn" ))
			{
				// a map that was joined from several has the settings of each
				if( settings < 0 ) settings = i;
				else Con_Printf( S_WARN "%s: the map has the settings of \"%s\", those of \"%s\" are ignored\n", c->path,
					c->gltf->nodes[settings].name, c->gltf->nodes[i].name );
				continue;
			}
			Map_WriteEntity( c, i, &models );
			entities++;
		}
		// the wads are known only now, but the world comes first
		points = *lump;
		memset( lump, 0, sizeof( *lump ));
		// an object with the class worldspawn, or the properties of the scene
		Json_Parse( &worldkeys, settings >= 0 ? c->gltf->nodes[settings].extras.data : scene ? scene->extras.data : NULL );
		Map_Write( c, "{\n" );
		if( settings < 0 ) Map_WriteKey( c, "classname", "worldspawn" );
		Map_WriteExtras( c, &worldkeys );
		if( !Map_HasKey( &worldkeys, "MaxRange" ))
		{
			const dmodel_t	*world = (const dmodel_t *)c->lumps[LUMP_MODELS].data;
			vec3_t		size;

			// as far as one can see
			VectorSubtract( world->maxs, world->mins, size );
			Map_WriteKey( c, "MaxRange", va( "%.0f", Q_max( 4096.0f, ceilf( VectorLength( size )))));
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
			(int)( c->lumps[LUMP_FACES].size / sizeof( dface32_t )), c->numtextures, entities, models - 1 );
		if( c->skipped ) Con_Reportf( "%s: left out %i triangles without an area\n", c->path, c->skipped );
		if( head.size ) file = Map_Finish( c, &pictures, size );
	}

	for( i = 0; i < numnodes; i++ )
		Json_Free( &c->extras[i] );
	for( i = 0; i < HEADER_LUMPS; i++ )
		if( c->lumps[i].data ) Z_Free( c->lumps[i].data );
	if( pictures.data ) Z_Free( pictures.data );
	if( points.data ) Z_Free( points.data );
	Z_Free( c->owners );
	Z_Free( c->extras );
	return file;
}

static qboolean Map_SourcePath( const char *path, char *out, size_t size )
{
	if( Q_strnicmp( path, "maps/", 5 ) || Q_stricmp( COM_FileExtension( path ), "bsp" )) return false;
	Q_strncpy( out, path, size );
	COM_StripExtension( out );
	Q_strncat( out, "/world.glb", size );
	return true;
}

qboolean Map_IsMesh( const char *path )
{
	char	source[MAX_QPATH];

	return Map_SourcePath( path, source, sizeof( source )) && FS_FileExists( source, false );
}

int Map_FileTime( const char *path, qboolean gamedironly )
{
	char	source[MAX_QPATH];

	if( Map_SourcePath( path, source, sizeof( source )) && FS_FileExists( source, false ))
		return FS_FileTime( source, false );
	return FS_FileTime( path, gamedironly );
}

byte *Map_LoadFile( const char *path, fs_offset_t *length, qboolean gamedironly )
{
	char		source[MAX_QPATH];
	cgltf_options	options;
	map_compiler_t	*c;
	fs_offset_t	filesize;
	double		started = Sys_DoubleTime();
	byte		*file, *copy;
	int		time;

	if( !Map_SourcePath( path, source, sizeof( source )) || !FS_FileExists( source, false ))
		return FS_LoadFile( path, length, gamedironly );

	// it is asked for several times while a map starts
	time = FS_FileTime( source, false );
	if( !map_last.data || map_last.time != time || Q_stricmp( map_last.path, source ))
	{
		if( map_last.data ) Z_Free( map_last.data );
		memset( &map_last, 0, sizeof( map_last ));
		file = FS_LoadFile( source, &filesize, false );
		if( !file ) return NULL;

		c = Z_Calloc( sizeof( *c ));
		c->path = source;
		memset( &options, 0, sizeof( options ));
		options.type = cgltf_file_type_glb;
		if( cgltf_parse( &options, file, filesize, &c->gltf ) != cgltf_result_success )
			Con_Printf( S_ERROR "%s is not a valid binary glTF file\n", source );
		else if( cgltf_load_buffers( &options, c->gltf, NULL ) != cgltf_result_success || cgltf_validate( c->gltf ) != cgltf_result_success )
			Con_Printf( S_ERROR "%s: the glTF data is damaged or not embedded\n", source );
		else map_last.data = Map_Build( c, &map_last.size );
		if( c->gltf ) cgltf_free( c->gltf );
		Z_Free( c );
		Mem_Free( file );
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
