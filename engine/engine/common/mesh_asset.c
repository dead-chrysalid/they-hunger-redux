/*
mesh_asset.c - the library of things that the map editor can place: reads it, adds to it, draws the pictures of it
*/
#include "common.h"
#include "mod_local.h"
#include "xash3d_mathlib.h"
#include "mesh_map.h"
#include "mesh_asset.h"
#include "gltf.h"

#define ASSET_MAX		4096
#define ASSET_MAX_IMPORTS	256

static struct
{
	asset_t	*list[ASSET_MAX];		// a number stays valid until the game ends
	int	count;
	byte	*pictures;		// RGBA, ASSET_COLUMNS in each row
	int	numcells, rows;
	int	serial;
	char	imports[ASSET_MAX_IMPORTS][64];
	int	numimports;
} library;

static const char	*const asset_places[] = { "floor", "wall", "ceiling" };

/*
------------------------------------------------------------------------------
	key=value;key=value
------------------------------------------------------------------------------
*/
const char *Asset_Key( const char *keys, const char *key )
{
	static char	value[4][128];
	static int	turn;
	const size_t	length = Q_strlen( key );

	while( *keys )
	{
		const char	*end = Q_strchr( keys, ';' );

		if( !end ) end = keys + Q_strlen( keys );
		if( !Q_strncmp( keys, key, length ) && keys[length] == '=' )
		{
			char	*out = value[turn++ & 3];

			Q_strncpy( out, keys + length + 1, Q_min( sizeof( value[0] ), (size_t)( end - keys - length )));
			return out;
		}
		keys = *end ? end + 1 : end;
	}
	return NULL;
}

void Asset_SetKey( char *keys, size_t size, const char *key, const char *value )
{
	const size_t	length = Q_strlen( key );
	char		*p = keys, clean[128];
	int		i;

	while( *p )
	{
		char	*end = Q_strchr( p, ';' );

		end = end ? end + 1 : p + Q_strlen( p );
		if( !Q_strncmp( p, key, length ) && p[length] == '=' ) memmove( p, end, Q_strlen( end ) + 1 );
		else p = end;
	}
	if( !value[0] || !key[0] ) return;
	Q_strncpy( clean, value, sizeof( clean ));
	for( i = 0; clean[i]; i++ )
		if( Q_strchr( ";=\"\\", clean[i] )) clean[i] = ' ';
	if( Q_strlen( keys ) + length + Q_strlen( clean ) + 3 > size ) return;
	Q_strncat( keys, va( "%s=%s;", key, clean ), size );
}

/*
------------------------------------------------------------------------------
	files
------------------------------------------------------------------------------
*/
qboolean Asset_IsWorld( const asset_t *a )
{
	return !Q_strcmp( a->classname, "world" );
}

static int Asset_Place( const char *text )
{
	int	i;

	for( i = 0; i < (int)ARRAYSIZE( asset_places ); i++ )
		if( !Q_stricmp( text, asset_places[i] )) return i;
	return ASSET_FLOOR;
}

static void Asset_Unload( asset_t *a )
{
	if( a->faces ) Z_Free( a->faces );
	if( a->textures ) Z_Free( a->textures );
	if( a->file ) Mem_Free( a->file );
	a->faces = NULL;
	a->textures = NULL;
	a->file = NULL;
	a->numfaces = a->numtextures = 0;
}

static qboolean Asset_ReadFacts( asset_t *a )
{
	char	*text = (char *)FS_LoadFile( va( "assets/%s.json", a->name ), NULL, false );
	const char *check = text;
	char	word[32] = "";
	json_t	json;
	int	list, i, token;

	if( !text ) return false;
	if( Json_CheckValue( &check, 0 ) || !Json_Parse( &json, text ))
	{
		Con_Printf( S_ERROR "assets/%s.json is damaged\n", a->name );
		Mem_Free( text );
		return false;
	}
	Json_String( &json, 0, "class", a->classname, sizeof( a->classname ));
	if( !a->classname[0] ) Q_strncpy( a->classname, "world", sizeof( a->classname ));
	Json_String( &json, 0, "on", word, sizeof( word ));
	a->on = Asset_Place( word );
	Json_String( &json, 0, "model", a->model, sizeof( a->model ));
	a->solid = Json_Float( &json, 0, "solid", 1.0f ) != 0.0f;
	a->own = Json_Float( &json, 0, "own", 0.0f ) != 0.0f;
	Json_Vector( &json, Json_Get( &json, 0, "pivot" ), a->pivot );
	Json_Vector( &json, Json_Get( &json, 0, "mins" ), a->mins );
	Json_Vector( &json, Json_Get( &json, 0, "maxs" ), a->maxs );

	list = Json_Get( &json, 0, "keys" );
	token = list + 1;
	for( i = 0; list >= 0 && i < Json_Size( &json, list ); i++ )
	{
		char	key[64], value[128];

		Json_Text( &json, token, key, sizeof( key ));
		if( !Json_Text( &json, token + 1, value, sizeof( value ))) Q_snprintf( value, sizeof( value ), "%.7g", Json_Number( &json, token + 1, 0.0f ));
		Asset_SetKey( a->keys, sizeof( a->keys ), key, value );
		token = Json_Skip( &json, token + 1 );
	}
	list = Json_Get( &json, 0, "lights" );
	for( i = 0; list >= 0 && i < Json_Count( &json, list ) && a->numlights < ASSET_MAX_LIGHTS; i++ )
	{
		asset_light_t	*l = &a->lights[a->numlights++];
		int		cones;

		token = Json_Item( &json, list, i );
		VectorSet( l->color, 255.0f, 255.0f, 255.0f );
		Json_Vector( &json, Json_Get( &json, token, "at" ), l->at );
		Json_Vector( &json, Json_Get( &json, token, "color" ), l->color );
		l->strength = Json_Float( &json, token, "strength", 20.0f );
		l->radius = Json_Float( &json, token, "radius", 2.0f );
		l->style = Json_Float( &json, token, "style", 0.0f );
		cones = Json_Get( &json, token, "cones" );
		if( Json_Vector( &json, Json_Get( &json, token, "forward" ), l->forward ) && Json_Count( &json, cones ) == 2 )
		{
			l->cones[0] = Json_Number( &json, cones + 1, 0.0f );
			l->cones[1] = Json_Number( &json, cones + 2, 0.0f );
		}
	}
	Json_Free( &json );
	Mem_Free( text );
	return true;
}

static void Asset_WriteFacts( const asset_t *a )
{
	static char	text[8192];
	const size_t	size = sizeof( text );
	const char	*key = a->keys;
	int		i, count = 0;

	Q_snprintf( text, size, "{\n \"class\": \"%s\",\n \"on\": \"%s\"", a->classname, asset_places[a->on] );
	if( a->own ) Q_strncat( text, ",\n \"own\": 1", size );
	if( !a->solid ) Q_strncat( text, ",\n \"solid\": 0", size );
	if( a->model[0] ) Q_strncat( text, va( ",\n \"model\": \"%s\"", a->model ), size );
	if( !VectorIsNull( a->pivot )) Q_strncat( text, va( ",\n \"pivot\": [%.6g, %.6g, %.6g]", a->pivot[0], a->pivot[1], a->pivot[2] ), size );
	while( *key )
	{
		const char	*is = Q_strchr( key, '=' ), *end = Q_strchr( key, ';' );

		if( !is || !end || is > end ) break;
		Q_strncat( text, va( "%s\"%.*s\": \"%.*s\"", count++ ? ", " : ",\n \"keys\": {", (int)( is - key ), key, (int)( end - is - 1 ), is + 1 ), size );
		key = end + 1;
	}
	if( count ) Q_strncat( text, "}", size );
	for( i = 0; i < a->numlights; i++ )
	{
		const asset_light_t	*l = &a->lights[i];

		Q_strncat( text, va( "%s\n  {\"at\": [%.6g, %.6g, %.6g], \"color\": [%.4g, %.4g, %.4g], \"strength\": %.5g, \"radius\": %.4g", i ? "," : ",\n \"lights\": [",
			l->at[0], l->at[1], l->at[2], l->color[0], l->color[1], l->color[2], l->strength, l->radius ), size );
		if( l->cones[1] > 0.0f )
			Q_strncat( text, va( ", \"forward\": [%.4g, %.4g, %.4g], \"cones\": [%.4g, %.4g]", l->forward[0], l->forward[1], l->forward[2], l->cones[0], l->cones[1] ), size );
		if( l->style ) Q_strncat( text, va( ", \"style\": %i", l->style ), size );
		Q_strncat( text, "}", size );
	}
	if( a->numlights ) Q_strncat( text, "\n ]", size );
	Q_strncat( text, va( ",\n \"mins\": [%.6g, %.6g, %.6g],\n \"maxs\": [%.6g, %.6g, %.6g],\n \"faces\": %i\n}\n", a->mins[0], a->mins[1], a->mins[2],
		a->maxs[0], a->maxs[1], a->maxs[2], a->numfaces ), size );
	FS_WriteFile( va( "assets/%s.json", a->name ), text, Q_strlen( text ));
}

/*
------------------------------------------------------------------------------
	the shape
------------------------------------------------------------------------------
*/
static void Asset_Transform( const float m[16], const float in[3], vec3_t out )
{
	float	p[3];
	int	i;

	for( i = 0; i < 3; i++ )
		p[i] = m[i] * in[0] + m[4 + i] * in[1] + m[8 + i] * in[2] + m[12 + i];
	Map_Point( p, out );
}

static int Asset_Texture( asset_t *a, const cgltf_data *gltf, const cgltf_material *material )
{
	static const float	plain[4] = { 0.6f, 0.6f, 0.6f, 1.0f };
	const cgltf_texture	*picture = material ? material->pbr_metallic_roughness.base_color_texture.texture : NULL;
	const int		index = material ? material - gltf->materials : (int)gltf->materials_count;
	asset_texture_t	*t = &a->textures[index];
	const char	*extension;
	char		*dot;

	if( t->width ) return index;
	t->width = t->height = 64;
	t->number = -1;
	Q_strncpy( t->name, material && material->name && material->name[0] ? material->name : "plain", sizeof( t->name ));
	Q_strnlwr( t->name, t->name, sizeof( t->name ));
	dot = Q_strrchr( t->name, '.' );
	if( dot && Q_strlen( dot ) == 4 && Q_isdigit( dot + 1 )) *dot = 0;	// a copy in Blender
	t->flags = Map_ToolFlags( t->name );
	extension = Gltf_Image( picture ? picture->image : NULL, &t->bytes, &t->size, &t->width, &t->height );
	if( extension ) Q_strncpy( t->extension, extension, sizeof( t->extension ));
	else
	{
		t->bytes = NULL;
		t->size = 0;
		t->width = t->height = 64;
	}
	Gltf_Color( material ? material->pbr_metallic_roughness.base_color_factor : plain, t->color );
	return index;
}

// facts: also what the file itself says about it, for a new one
static qboolean Asset_Read( asset_t *a, const byte *file, size_t size, qboolean facts )
{
	cgltf_options	options = { cgltf_file_type_glb };
	cgltf_data	*gltf = NULL;
	vec3_t		mins, maxs, shift;
	size_t		n, p, c;
	int		count = 0, i;

	if( cgltf_parse( &options, file, size, &gltf ) != cgltf_result_success ) return false;
	if( cgltf_load_buffers( &options, gltf, NULL ) != cgltf_result_success || cgltf_validate( gltf ) != cgltf_result_success )
	{
		cgltf_free( gltf );
		return false;
	}
	for( n = 0; n < gltf->nodes_count; n++ )
		for( p = 0; gltf->nodes[n].mesh && p < gltf->nodes[n].mesh->primitives_count; p++ )
			count += (int)( Gltf_NumCorners( &gltf->nodes[n].mesh->primitives[p] ) / 3 );
	if( !count || count > ASSET_MAX_FACES )
	{
		if( count ) Con_Printf( S_ERROR "assets/%s.glb has %i triangles, %i are possible\n", a->name, count, ASSET_MAX_FACES );
		cgltf_free( gltf );
		return false;
	}
	a->faces = Z_Calloc( count * sizeof( *a->faces ));
	a->numtextures = (int)gltf->materials_count + 1;
	a->textures = Z_Calloc( a->numtextures * sizeof( *a->textures ));
	for( i = 0; i < a->numtextures; i++ ) a->textures[i].number = -1;
	ClearBounds( mins, maxs );
	for( n = 0; n < gltf->nodes_count; n++ )
	{
		const cgltf_node	*node = &gltf->nodes[n];
		json_t		extras = { NULL };
		float		m[16];

		cgltf_node_transform_world( node, m );
		for( p = 0; node->mesh && p < node->mesh->primitives_count; p++ )
		{
			const cgltf_primitive	*prim = &node->mesh->primitives[p];
			const int			texture = Asset_Texture( a, gltf, prim->material );

			for( c = 0; c + 2 < Gltf_NumCorners( prim ); c += 3 )
			{
				shape_face_t	*f = &a->faces[a->numfaces];
				vec3_t		x, y, normal;

				Gltf_Triangle( prim, c, Gltf_IsMirrored( m ), f->v, f->uv );
				for( i = 0; i < 3; i++ )
				{
					Asset_Transform( m, f->v[i], f->v[i] );
					f->uv[i][0] *= a->textures[texture].width;
					f->uv[i][1] *= a->textures[texture].height;
				}
				VectorSubtract( f->v[1], f->v[0], x );
				VectorSubtract( f->v[2], f->v[0], y );
				CrossProduct( x, y, normal );
				if( VectorLength( normal ) < 0.0001f ) continue;	// a line
				for( i = 0; i < 3; i++ ) AddPointToBounds( f->v[i], mins, maxs );
				f->texture = texture;
				a->numfaces++;
			}
		}
		if( !facts || !Json_Parse( &extras, node->extras.data )) extras.count = 0;
		if( extras.count && !a->classname[0] && Json_String( &extras, 0, "classname", a->classname, sizeof( a->classname )))
		{
			int	token = 1;

			for( i = 0; i < Json_Size( &extras, 0 ); i++ )
			{
				char	key[64], value[128];

				Json_Text( &extras, token, key, sizeof( key ));
				if( !Json_Text( &extras, token + 1, value, sizeof( value ))) Q_snprintf( value, sizeof( value ), "%.7g", Json_Number( &extras, token + 1, 0.0f ));
				if( Q_strcmp( key, "classname" ) && Q_strcmp( key, "origin" ) && Q_strcmp( key, "solid" )) Asset_SetKey( a->keys, sizeof( a->keys ), key, value );
				token = Json_Skip( &extras, token + 1 );
			}
		}
		if( extras.count && Json_Float( &extras, 0, "solid", 1.0f ) == 0.0f ) a->solid = false;
		if( facts && node->light && node->light->type != cgltf_light_type_directional && a->numlights < ASSET_MAX_LIGHTS )
		{
			asset_light_t	*l = &a->lights[a->numlights++];

			Map_Point( m + 12, l->at );
			for( i = 0; i < 3; i++ ) l->color[i] = node->light->color[i] * 255.0f;
			l->strength = node->light->intensity * MAP_LAMP_SCALE;
			l->radius = 2.0f;
			if( node->light->type == cgltf_light_type_spot )
			{
				VectorSet( l->forward, -m[10], -m[8], -m[9] );
				VectorNormalize( l->forward );
				l->cones[0] = RAD2DEG( node->light->spot_inner_cone_angle );
				l->cones[1] = RAD2DEG( node->light->spot_outer_cone_angle );
			}
		}
		Json_Free( &extras );
	}
	// the origin: in the middle, at the bottom
	VectorSet( shift, ( mins[0] + maxs[0] ) * 0.5f, ( mins[1] + maxs[1] ) * 0.5f, mins[2] );
	if( VectorLength( shift ) > 0.05f )
	{
		for( n = 0; n < (size_t)a->numfaces; n++ )
			for( i = 0; i < 3; i++ ) VectorSubtract( a->faces[n].v[i], shift, a->faces[n].v[i] );
		for( i = 0; facts && i < a->numlights; i++ ) VectorSubtract( a->lights[i].at, shift, a->lights[i].at );
		VectorSubtract( mins, shift, mins );
		VectorSubtract( maxs, shift, maxs );
	}
	VectorCopy( mins, a->mins );
	VectorCopy( maxs, a->maxs );
	cgltf_free( gltf );
	return a->numfaces > 0;
}

qboolean Asset_Load( asset_t *a )
{
	fs_offset_t	size;

	if( a->faces ) return true;
	if( a->failed || a->gone ) return false;
	a->file = FS_LoadFile( va( "assets/%s.glb", a->name ), &size, false );
	if( a->file && Asset_Read( a, a->file, size, false )) return true;
	Con_Printf( S_ERROR "assets/%s.glb is %s\n", a->name, a->file ? "damaged, or not a .glb file" : "missing" );
	Asset_Unload( a );
	a->failed = true;
	return false;
}

void Asset_NewMap( void )
{
	int	i, j;

	for( i = 0; i < library.count; i++ )
		for( j = 0; j < library.list[i]->numtextures; j++ ) library.list[i]->textures[j].number = -1;
}

/*
------------------------------------------------------------------------------
	pictures
------------------------------------------------------------------------------
*/
// from +X, a little from the side and from above. The same as in tools/assets.py
static void Asset_Draw( asset_t *a, byte *out )
{
	enum { BIG = ASSET_PICTURE * 2 };
	static float	depth[BIG][BIG], color[BIG][BIG][4];
	const float	yaw = DEG2RAD( 32.0f ), pitch = DEG2RAD( a->on == ASSET_CEILING ? -20.0f : 24.0f );
	const vec3_t	toward = { cosf( pitch ) * cosf( yaw ), cosf( pitch ) * sinf( yaw ), sinf( pitch ) };
	const vec3_t	right = { -sinf( yaw ), cosf( yaw ), 0.0f }, sun = { 0.45f, -0.35f, 0.82f };
	float		low[2] = { 1e30f, 1e30f }, high[2] = { -1e30f, -1e30f }, scale;
	rgbdata_t		**pictures = Z_Calloc( a->numtextures * sizeof( *pictures ));
	vec3_t		up;
	int		i, j, x, y;

	CrossProduct( toward, right, up );
	for( i = 0; i < a->numfaces * 3; i++ )
	{
		const float	*v = a->faces[i / 3].v[i % 3], p[2] = { DotProduct( v, right ), DotProduct( v, up ) };

		for( j = 0; j < 2; j++ )
		{
			low[j] = Q_min( low[j], p[j] );
			high[j] = Q_max( high[j], p[j] );
		}
	}
	scale = BIG * 0.9f / Q_max( 1.0f, Q_max( high[0] - low[0], high[1] - low[1] ));
	for( i = 0; i < BIG * BIG; i++ ) depth[0][i] = -1e30f;
	memset( color, 0, sizeof( color ));
	for( i = 0; i < a->numtextures; i++ )
	{
		const asset_texture_t	*t = &a->textures[i];

		if( !t->size ) continue;
		pictures[i] = FS_LoadImage( va( "#%s.%s", t->name, t->extension ), t->bytes, t->size );
		if( pictures[i] ) Image_Process( &pictures[i], 0, 0, IMAGE_FORCE_RGBA, 0.0f );
	}
	for( i = 0; i < a->numfaces; i++ )
	{
		const shape_face_t	*f = &a->faces[i];
		const asset_texture_t	*t = &a->textures[f->texture];
		const rgbdata_t	*pic = pictures[f->texture];
		vec3_t		e1, e2, normal;
		float		s[3][3], area, shade;
		int		x0, x1, y0, y1;

		if( FBitSet( t->flags, TEX_NODRAW )) continue;
		VectorSubtract( f->v[1], f->v[0], e1 );
		VectorSubtract( f->v[2], f->v[0], e2 );
		CrossProduct( e1, e2, normal );
		VectorNormalize( normal );
		if( DotProduct( normal, toward ) <= 0.0f )
		{
			if( t->name[0] != '{' ) continue;
			VectorNegate( normal, normal );
		}
		shade = Q_strchr( t->name, '~' ) ? 1.0f : 0.62f + 0.42f * Q_max( 0.0f, DotProduct( normal, sun ));
		for( j = 0; j < 3; j++ )
		{
			s[j][0] = ( DotProduct( f->v[j], right ) - ( low[0] + high[0] ) * 0.5f ) * scale + BIG * 0.5f;
			s[j][1] = BIG * 0.5f - ( DotProduct( f->v[j], up ) - ( low[1] + high[1] ) * 0.5f ) * scale;
			s[j][2] = DotProduct( f->v[j], toward );
		}
		area = ( s[1][0] - s[0][0] ) * ( s[2][1] - s[0][1] ) - ( s[2][0] - s[0][0] ) * ( s[1][1] - s[0][1] );
		if( fabsf( area ) < 0.000001f ) continue;
		x0 = Q_max( 0, (int)floorf( Q_min( s[0][0], Q_min( s[1][0], s[2][0] ))));
		y0 = Q_max( 0, (int)floorf( Q_min( s[0][1], Q_min( s[1][1], s[2][1] ))));
		x1 = Q_min( BIG - 1, (int)ceilf( Q_max( s[0][0], Q_max( s[1][0], s[2][0] ))));
		y1 = Q_min( BIG - 1, (int)ceilf( Q_max( s[0][1], Q_max( s[1][1], s[2][1] ))));
		for( y = y0; y <= y1; y++ )
		{
			for( x = x0; x <= x1; x++ )
			{
				const float	px = x + 0.5f - s[0][0], py = y + 0.5f - s[0][1];
				const float	w1 = ( px * ( s[2][1] - s[0][1] ) - ( s[2][0] - s[0][0] ) * py ) / area;
				const float	w2 = (( s[1][0] - s[0][0] ) * py - px * ( s[1][1] - s[0][1] )) / area, w0 = 1.0f - w1 - w2;
				const float	z = w0 * s[0][2] + w1 * s[1][2] + w2 * s[2][2];
				const byte	*texel = t->color;

				if( w0 < -0.001f || w1 < -0.001f || w2 < -0.001f || z <= depth[y][x] ) continue;
				if( pic )
				{
					float	u = ( w0 * f->uv[0][0] + w1 * f->uv[1][0] + w2 * f->uv[2][0] ) / t->width;
					float	v = ( w0 * f->uv[0][1] + w1 * f->uv[1][1] + w2 * f->uv[2][1] ) / t->height;

					u -= floorf( u );
					v -= floorf( v );
					texel = pic->buffer + ( Q_min( (int)( v * pic->height ), pic->height - 1 ) * pic->width + Q_min( (int)( u * pic->width ), pic->width - 1 )) * 4;
					if( FBitSet( pic->flags, IMAGE_HAS_ALPHA ) && texel[3] < 128 ) continue;
				}
				depth[y][x] = z;
				for( j = 0; j < 3; j++ ) color[y][x][j] = Q_min( 255.0f, texel[j] * shade * 1.25f + 8.0f );
				color[y][x][3] = 1.0f;
			}
		}
	}
	for( y = 0; y < ASSET_PICTURE; y++ )
	{
		for( x = 0; x < ASSET_PICTURE; x++, out += 4 )
		{
			static const float	back[3] = { 52.0f, 56.0f, 64.0f };

			for( j = 0; j < 3; j++ )
			{
				float	sum = 0.0f;

				for( i = 0; i < 4; i++ )
				{
					const float	*c = color[y * 2 + ( i >> 1 )][x * 2 + ( i & 1 )];

					sum += c[3] > 0.0f ? c[j] : back[j];
				}
				out[j] = (byte)( sum * 0.25f );
			}
			out[3] = 255;
		}
	}
	for( i = 0; i < a->numtextures; i++ )
		if( pictures[i] ) FS_FreeImage( pictures[i] );
	Z_Free( pictures );
}

static void Asset_AddPicture( asset_t *a )
{
	const int	stride = ASSET_COLUMNS * ASSET_PICTURE * 4;
	rgbdata_t	*pic = NULL;
	byte	pixels[ASSET_PICTURE * ASSET_PICTURE * 4];
	int	y;

	if( FS_FileExists( va( "assets/%s.png", a->name ), false ))
	{
		pic = FS_LoadImage( va( "assets/%s.png", a->name ), NULL, 0 );
		if( pic ) Image_Process( &pic, 0, 0, IMAGE_FORCE_RGBA, 0.0f );
		if( pic && ( pic->width != ASSET_PICTURE || pic->height != ASSET_PICTURE || pic->type != PF_RGBA_32 ))
		{
			FS_FreeImage( pic );
			pic = NULL;
		}
	}
	if( pic )
	{
		memcpy( pixels, pic->buffer, sizeof( pixels ));
		FS_FreeImage( pic );
	}
	else if( Asset_Load( a ))
	{
		rgbdata_t	made = { 0 };

		Asset_Draw( a, pixels );
		made.width = made.height = ASSET_PICTURE;
		made.depth = 1;
		made.type = PF_RGBA_32;
		made.flags = IMAGE_HAS_COLOR|IMAGE_HAS_ALPHA;
		made.buffer = pixels;
		made.size = sizeof( pixels );
		Image_AddCmdFlags( IL_ALLOW_OVERWRITE );
		FS_SaveImage( va( "assets/%s.png", a->name ), &made );
	}
	else memset( pixels, 64, sizeof( pixels ));

	if( a->cell < 0 ) a->cell = library.numcells++;
	if( a->cell / ASSET_COLUMNS >= library.rows )
	{
		library.pictures = Z_Realloc( library.pictures, ( library.rows + 8 ) * ASSET_PICTURE * stride );
		memset( library.pictures + library.rows * ASSET_PICTURE * stride, 0, 8 * ASSET_PICTURE * stride );
		library.rows += 8;
	}
	for( y = 0; y < ASSET_PICTURE; y++ )
		memcpy( library.pictures + ( a->cell / ASSET_COLUMNS * ASSET_PICTURE + y ) * stride + a->cell % ASSET_COLUMNS * ASSET_PICTURE * 4,
			pixels + y * ASSET_PICTURE * 4, ASSET_PICTURE * 4 );
	library.serial++;
}

const byte *Asset_Pictures( int *width, int *height, int *serial )
{
	*width = ASSET_COLUMNS * ASSET_PICTURE;
	*height = library.rows * ASSET_PICTURE;
	*serial = library.serial;
	return library.pictures;
}

/*
------------------------------------------------------------------------------
	the list
------------------------------------------------------------------------------
*/
int Asset_Count( void )
{
	return library.count;
}

asset_t *Asset_Get( int index )
{
	return index >= 0 && index < library.count ? library.list[index] : NULL;
}

static asset_t *Asset_New( const char *name )
{
	asset_t	*a;

	if( library.count == ASSET_MAX ) return NULL;
	a = library.list[library.count] = Z_Calloc( sizeof( *a ));
	Q_strncpy( a->name, name, sizeof( a->name ));
	a->cell = -1;
	a->solid = true;
	return a;
}

int Asset_Find( const char *name )
{
	asset_t	*a;
	int	i;

	for( i = 0; i < library.count; i++ )
		if( !Q_stricmp( library.list[i]->name, name )) return library.list[i]->gone ? -1 : i;
	if( !name[0] || Q_strstr( name, ".." ) || !FS_FileExists( va( "assets/%s.json", name ), false )) return -1;
	a = Asset_New( name );
	if( !a ) return -1;
	if( Asset_ReadFacts( a )) return library.count++;
	Z_Free( a );
	return -1;
}

// a .glb that somebody put there without anything else
static void Asset_Describe( asset_t *a )
{
	fs_offset_t	size;

	a->file = FS_LoadFile( va( "assets/%s.glb", a->name ), &size, false );
	if( !a->file || !Asset_Read( a, a->file, size, true ))
	{
		Con_Printf( S_ERROR "assets/%s.glb is damaged, or not a .glb file\n", a->name );
		Asset_Unload( a );
		a->gone = true;
		return;
	}
	a->own = true;
	if( !a->classname[0] ) Q_strncpy( a->classname, "world", sizeof( a->classname ));
	Asset_WriteFacts( a );
}

void Asset_Scan( void )
{
	const double	start = Sys_DoubleTime();
	search_t		*folders = FS_Search( "assets/*", true, false );
	const int		before = library.count;
	int		i, j;

	for( i = 0; i < library.count; i++ )
		library.list[i]->gone = !FS_FileExists( va( "assets/%s.glb", library.list[i]->name ), false );
	library.numimports = 0;
	for( i = 0; folders && i < folders->numfilenames; i++ )
	{
		const char	*folder = folders->filenames[i];
		search_t		*files;

		if( Q_strchr( folder, '.' )) continue;
		files = FS_Search( va( "%s/*.glb", folder ), true, false );
		for( j = 0; files && j < files->numfilenames; j++ )
		{
			char	name[64];

			if( !Q_stricmp( folder, "assets/import" ))
			{
				if( library.numimports < ASSET_MAX_IMPORTS )
					Q_strncpy( library.imports[library.numimports++], COM_FileWithoutPath( files->filenames[j] ), sizeof( library.imports[0] ));
				continue;
			}
			Q_strncpy( name, files->filenames[j] + 7, sizeof( name ));
			COM_StripExtension( name );
			if( Asset_Find( name ) < 0 && !FS_FileExists( va( "assets/%s.json", name ), false ))
			{
				asset_t	*a = Asset_New( name );

				if( !a ) break;
				Asset_Describe( a );
				if( a->gone ) Z_Free( a );
				else library.count++;
			}
		}
		if( files ) Mem_Free( files );
	}
	if( folders ) Mem_Free( folders );
	for( i = 0; i < library.count; i++ )
		if( library.list[i]->cell < 0 && !library.list[i]->gone ) Asset_AddPicture( library.list[i] );
	Con_Reportf( "Assets: %i, %i of them new, %.0f ms\n", library.count, library.count - before, ( Sys_DoubleTime() - start ) * 1000.0 );
}

int Asset_NumImports( void )
{
	return library.numimports;
}

const char *Asset_ImportName( int index )
{
	return library.imports[index];
}

/*
------------------------------------------------------------------------------
	new ones
------------------------------------------------------------------------------
*/
// "Desk Lamp.glb" as desk_lamp. The category stays in front
static void Asset_CleanName( const char *in, char *out, size_t size )
{
	const char	*slash = Q_strchr( in, '/' );
	size_t		n = 0;

	if( !slash ) n = Q_strncpy( out, "other/", size );
	for( ; *in && n + 1 < size; in++ )
	{
		const char	c = Q_tolower( *in );

		if(( c >= 'a' && c <= 'z' ) || ( c >= '0' && c <= '9' ) || c == '-' || ( slash && in == slash )) out[n++] = c;
		else if( n && out[n - 1] != '_' && out[n - 1] != '/' ) out[n++] = '_';
	}
	while( n && out[n - 1] == '_' ) n--;
	out[n] = 0;
}

int Asset_Make( const char *name, const byte *glb, size_t size, const asset_t *like, int on, const char **problem )
{
	char	clean[56], free_[64];
	asset_t	*a;
	int	i;

	Asset_CleanName( name, clean, sizeof( clean ));
	if( !Q_strchr( clean, '/' )[1] || clean[0] == '/' )
	{
		*problem = "it needs a name";
		return -1;
	}
	Q_strncpy( free_, clean, sizeof( free_ ));
	for( i = 2; FS_FileExists( va( "assets/%s.glb", free_ ), false ) || FS_FileExists( va( "assets/%s.json", free_ ), false ); i++ )
		Q_snprintf( free_, sizeof( free_ ), "%s_%i", clean, i );
	a = Asset_New( free_ );
	if( !a )
	{
		*problem = "the library is full";
		return -1;
	}
	if( like )
	{
		Q_strncpy( a->classname, like->classname, sizeof( a->classname ));
		Q_strncpy( a->model, like->model, sizeof( a->model ));
		Q_strncpy( a->keys, like->keys, sizeof( a->keys ));
		VectorCopy( like->pivot, a->pivot );
		memcpy( a->lights, like->lights, sizeof( a->lights ));
		a->numlights = like->numlights;
		a->solid = like->solid;
	}
	a->on = on;
	a->own = !like || like->own;
	a->file = Mem_Malloc( host.mempool, size );
	memcpy( a->file, glb, size );
	if( !Asset_Read( a, a->file, size, !like ))
	{
		*problem = "this is not a .glb file with triangles, or it has more than 4096";
		Asset_Unload( a );
		Z_Free( a );
		return -1;
	}
	if( !a->classname[0] ) Q_strncpy( a->classname, "world", sizeof( a->classname ));
	if( !FS_WriteFile( va( "assets/%s.glb", a->name ), glb, size ))
	{
		*problem = "the folder assets can not be written";
		Asset_Unload( a );
		Z_Free( a );
		return -1;
	}
	Asset_WriteFacts( a );
	Asset_AddPicture( a );
	return library.count++;
}

int Asset_Import( const char *file, const char *name, int on, const char **problem )
{
	const qboolean	outside = Q_strchr( file, ':' ) || Q_strchr( file, '/' ) || Q_strchr( file, '\\' );
	fs_offset_t	size = 0;
	byte		*glb;
	int		index;

	if( Q_stricmp( COM_FileExtension( file ), "glb" ))
	{
		*problem = "only .glb files can be added";
		return -1;
	}
	glb = outside ? g_fsapi.LoadDirectFile( file, &size ) : FS_LoadFile( va( "assets/import/%s", file ), &size, false );
	if( !glb )
	{
		*problem = "there is no such file";
		return -1;
	}
	index = Asset_Make( name, glb, size, NULL, on, problem );
	Mem_Free( glb );
	return index;
}
