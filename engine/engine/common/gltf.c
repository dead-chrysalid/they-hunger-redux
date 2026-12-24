/*
gltf.c - reading glTF 2.0 files, shared by characters (mod_skel.c) and maps (mesh_map.c)
*/
#include "common.h"

#define CGLTF_IMPLEMENTATION
#ifdef _MSC_VER
#pragma warning( push )
#pragma warning( disable : 4244 4267 4996 )
#endif
#include "cgltf.h"
#ifdef _MSC_VER
#pragma warning( pop )
#endif
#undef CGLTF_IMPLEMENTATION
#include "gltf.h"

STATIC_ASSERT( sizeof( json_token_t ) == sizeof( jsmntok_t ), "json_token_t has to be a jsmntok_t" );

/*
==============================================================================

	JSON (glTF "extras")

==============================================================================
*/
int Json_Line( const char *text, unsigned int position )
{
	int	line = 1;

	for( ; position > 0 && *text; position--, text++ )
		if( *text == '\n' ) line++;
	return line;
}

// The tokenizer lets missing and stray commas pass and then loses what follows. Settings are written by hand, so
// check them first. Returns where the text goes wrong, or NULL.
const char *Json_Space( const char *p )
{
	while( *p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' ) p++;
	return p;
}

static const char *Json_CheckString( const char **text )
{
	const char	*p = *text;

	if( *p != '"' ) return p;
	for( p++; *p != '"'; p++ )
	{
		if( !*p || *p == '\n' ) return *text;
		if( *p == '\\' && !*++p ) return *text;
	}
	*text = p + 1;
	return NULL;
}

const char *Json_CheckValue( const char **text, int depth )
{
	const char	*p = Json_Space( *text ), *wrong;
	char		*end;

	if( depth > 32 ) return p;
	if( *p == '"' )
	{
		wrong = Json_CheckString( &p );
		if( wrong ) return wrong;
	}
	else if( *p == '{' || *p == '[' )
	{
		const char	close = *p == '{' ? '}' : ']';

		p = Json_Space( p + 1 );
		while( *p != close )
		{
			if( close == '}' )
			{
				wrong = Json_CheckString( &p );
				if( wrong ) return wrong;
				p = Json_Space( p );
				if( *p != ':' ) return p;
				p++;
			}
			wrong = Json_CheckValue( &p, depth + 1 );
			if( wrong ) return wrong;
			p = Json_Space( p );
			if( *p == close ) break;
			if( *p != ',' ) return p;
			p = Json_Space( p + 1 );
			if( *p == close ) return p;
		}
		p++;
	}
	else if( !Q_strncmp( p, "true", 4 ) || !Q_strncmp( p, "null", 4 )) p += 4;
	else if( !Q_strncmp( p, "false", 5 )) p += 5;
	else
	{
		if( *p != '-' && ( *p < '0' || *p > '9' )) return p;
		strtod( p, &end );
		if( end == p ) return p;
		p = end;
	}
	*text = p;
	return NULL;
}

qboolean Json_Parse( json_t *json, const char *text )
{
	jsmn_parser	parser;
	size_t		length;

	memset( json, 0, sizeof( *json ));
	if( !text ) return false;

	length = Q_strlen( text );
	jsmn_init( &parser );
	json->count = jsmn_parse( &parser, text, length, NULL, 0 );
	if( json->count <= 0 )
	{
		json->count = 0;
		return false;
	}

	json->text = text;
	json->tokens = Z_Malloc( json->count * sizeof( json_token_t ));
	jsmn_init( &parser );
	if( jsmn_parse( &parser, text, length, (jsmntok_t *)json->tokens, json->count ) <= 0 )
	{
		json->count = 0;
		return false;
	}
	return true;
}

void Json_Free( json_t *json )
{
	if( json->tokens ) Z_Free( json->tokens );
	if( json->owned ) Z_Free( json->owned );
	memset( json, 0, sizeof( *json ));
}

// first token after a value and everything inside it
int Json_Skip( const json_t *json, int token )
{
	const int	end = json->tokens[token].end;

	for( token++; token < json->count && json->tokens[token].start < end; token++ );
	return token;
}

int Json_Get( const json_t *json, int object, const char *key )
{
	const int	length = Q_strlen( key );
	int	i, token;

	if( object < 0 || object >= json->count || json->tokens[object].type != JSMN_OBJECT )
		return -1;

	for( i = 0, token = object + 1; i < json->tokens[object].size && token + 1 < json->count; i++ )
	{
		const json_token_t *name = &json->tokens[token];

		if( name->end - name->start == length && !Q_strncmp( json->text + name->start, key, length ))
			return token + 1;
		token = Json_Skip( json, token + 1 );
	}
	return -1;
}

int Json_Count( const json_t *json, int array )
{
	if( array < 0 || array >= json->count || json->tokens[array].type != JSMN_ARRAY )
		return 0;
	return json->tokens[array].size;
}

int Json_Item( const json_t *json, int array, int index )
{
	int	token;

	if( index < 0 || index >= Json_Count( json, array ))
		return -1;
	for( token = array + 1; index > 0; index-- )
		token = Json_Skip( json, token );
	return token;
}

float Json_Number( const json_t *json, int token, float def )
{
	const char	*text;

	if( token < 0 || token >= json->count || json->tokens[token].type != JSMN_PRIMITIVE )
		return def;

	text = json->text + json->tokens[token].start;
	if( *text == 't' ) return 1.0f;
	if( *text == 'f' ) return 0.0f;
	if( *text == 'n' ) return def;
	return (float)atof( text );
}

float Json_Float( const json_t *json, int object, const char *key, float def )
{
	return Json_Number( json, Json_Get( json, object, key ), def );
}

qboolean Json_Vector( const json_t *json, int array, vec3_t out )
{
	int	i;

	if( Json_Count( json, array ) != 3 )
		return false;
	for( i = 0; i < 3; i++ )
		out[i] = Json_Number( json, Json_Item( json, array, i ), 0.0f );
	return true;
}

qboolean Json_Text( const json_t *json, int token, char *out, size_t size )
{
	string	text;
	int	length;

	out[0] = 0;
	if( token < 0 || token >= json->count || json->tokens[token].type != JSMN_STRING )
		return false;

	length = Q_min( json->tokens[token].end - json->tokens[token].start, (int)sizeof( text ) - 1 );
	memcpy( text, json->text + json->tokens[token].start, length );
	text[length] = 0;
	cgltf_decode_string( text );
	Q_strncpy( out, text, size );
	return true;
}

qboolean Json_String( const json_t *json, int object, const char *key, char *out, size_t size )
{
	return Json_Text( json, Json_Get( json, object, key ), out, size );
}

int Json_Size( const json_t *json, int object )
{
	return Json_IsObject( json, object ) ? json->tokens[object].size : 0;
}

qboolean Json_IsObject( const json_t *json, int token )
{
	return token >= 0 && token < json->count && json->tokens[token].type == JSMN_OBJECT;
}

// one object with the members of both. Where a key is in both, the first one counts
void Json_Merge( json_t *out, const json_t *a, int objecta, const json_t *b, int objectb )
{
	const json_t	*from[2] = { a, b };
	const int		object[2] = { objecta, objectb };
	json_t		merged;
	char		*text, *end;
	size_t		size = 4;
	int		i;

	for( i = 0; i < 2; i++ )
	{
		if( Json_IsObject( from[i], object[i] ))
			size += from[i]->tokens[object[i]].end - from[i]->tokens[object[i]].start;
	}

	end = text = Z_Calloc( size );
	*end++ = '{';
	for( i = 0; i < 2; i++ )
	{
		const json_token_t	*token;

		if( !Json_IsObject( from[i], object[i] )) continue;
		token = &from[i]->tokens[object[i]];
		if( token->size < 1 ) continue;
		if( end > text + 1 ) *end++ = ',';
		memcpy( end, from[i]->text + token->start + 1, token->end - token->start - 2 );
		end += token->end - token->start - 2;
	}
	*end = '}';

	Json_Parse( &merged, text );
	merged.owned = text;
	Json_Free( out );
	*out = merged;
}

// a misspelt key would otherwise do nothing without a word
void Json_CheckKeys( const char *file, const json_t *json, int object, const char *const *known, const char *place )
{
	int	i, k, token = object + 1;

	for( i = 0; Json_IsObject( json, object ) && i < json->tokens[object].size; i++ )
	{
		char	key[64];

		Json_Text( json, token, key, sizeof( key ));
		for( k = 0; known[k] && Q_strcmp( known[k], key ); k++ );
		if( !known[k] )
			Con_Printf( S_WARN "%s: line %d: unknown setting \"%s\"%s%s\n", file, Json_Line( json->text, json->tokens[token].start ), key, place[0] ? " of " : "", place );
		token = Json_Skip( json, token + 1 );
	}
}

/*
==============================================================================

	pictures

==============================================================================
*/
static qboolean Gltf_JpegSize( const byte *bytes, int size, int *width, int *height )
{
	int	i = 2;

	if( size < 4 || bytes[0] != 0xFF || bytes[1] != 0xD8 )
		return false;
	while( i + 9 < size && bytes[i] == 0xFF )
	{
		const int	marker = bytes[i + 1];

		if( marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC )
		{
			*height = ( bytes[i + 5] << 8 ) | bytes[i + 6];
			*width = ( bytes[i + 7] << 8 ) | bytes[i + 8];
			return true;
		}
		i += 2 + (( bytes[i + 2] << 8 ) | bytes[i + 3] );
	}
	return false;
}

const cgltf_accessor *Gltf_Attribute( const cgltf_primitive *prim, cgltf_attribute_type type, int index )
{
	size_t	i;

	for( i = 0; i < prim->attributes_count; i++ )
		if( prim->attributes[i].type == type && prim->attributes[i].index == index ) return prim->attributes[i].data;
	return NULL;
}

size_t Gltf_NumCorners( const cgltf_primitive *prim )
{
	const cgltf_accessor	*points = Gltf_Attribute( prim, cgltf_attribute_type_position, 0 );

	if( !points || prim->type != cgltf_primitive_type_triangles ) return 0;
	return prim->indices ? prim->indices->count : points->count;
}

qboolean Gltf_IsMirrored( const float m[16] )
{
	return m[0] * ( m[5] * m[10] - m[6] * m[9] ) - m[4] * ( m[1] * m[10] - m[2] * m[9] ) + m[8] * ( m[1] * m[6] - m[2] * m[5] ) < 0.0f;
}

void Gltf_Triangle( const cgltf_primitive *prim, size_t first, qboolean turned, vec3_t points[3], float uv[3][2] )
{
	const cgltf_texture_view	*view = prim->material ? &prim->material->pbr_metallic_roughness.base_color_texture : NULL;
	const cgltf_accessor	*positions = Gltf_Attribute( prim, cgltf_attribute_type_position, 0 );
	const cgltf_accessor	*uvs = Gltf_Attribute( prim, cgltf_attribute_type_texcoord, view ? view->texcoord : 0 );
	int			i;

	for( i = 0; i < 3; i++ )
	{
		const int		corner = turned ? 2 - i : i;
		const size_t	index = prim->indices ? cgltf_accessor_read_index( prim->indices, first + i ) : first + i;

		VectorClear( points[corner] );
		uv[corner][0] = uv[corner][1] = 0.0f;
		cgltf_accessor_read_float( positions, index, points[corner], 3 );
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
}

// the extension of a PNG or JPEG inside the file, or NULL
const char *Gltf_Image( const cgltf_image *image, const byte **bytes, int *size, int *width, int *height )
{
	const byte	*b = image && image->buffer_view ? cgltf_buffer_view_data( image->buffer_view ) : NULL;

	*bytes = b;
	*size = b ? (int)image->buffer_view->size : 0;
	if( *size >= 24 && !memcmp( b, "\x89PNG", 4 ))
	{
		*width = ( b[16] << 24 ) | ( b[17] << 16 ) | ( b[18] << 8 ) | b[19];
		*height = ( b[20] << 24 ) | ( b[21] << 16 ) | ( b[22] << 8 ) | b[23];
		return "png";
	}
	return b && Gltf_JpegSize( b, *size, width, height ) ? "jpg" : NULL;
}

// a colour of glTF, which is linear, as one of a picture
void Gltf_Color( const float *linear, byte out[4] )
{
	int	k;

	for( k = 0; k < 4; k++ )
	{
		float	value = bound( 0.0f, linear[k], 1.0f );

		if( k < 3 ) value = value <= 0.0031308f ? value * 12.92f : 1.055f * powf( value, 1.0f / 2.4f ) - 0.055f;
		out[k] = (byte)( value * 255.0f + 0.5f );
	}
}
