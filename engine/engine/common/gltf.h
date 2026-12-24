/*
gltf.h - reading glTF 2.0 files
*/
#ifndef GLTF_H
#define GLTF_H

#include "cgltf.h"
#include "xash3d_mathlib.h"

#define GLTF_UNITS		( 1.0f / 0.0254f )	// game units (inches) in a metre

// the "extras" of glTF, and settings files
typedef struct
{
	int		type;
	int		start, end;
	int		size;
	int		parent;
} json_token_t;

typedef struct
{
	const char	*text;
	json_token_t	*tokens;
	int		count;
	char		*owned;		// freed together with the tokens
} json_t;

int Json_Line( const char *text, unsigned int position );
const char *Json_Space( const char *p );
const char *Json_CheckValue( const char **text, int depth );
qboolean Json_Parse( json_t *json, const char *text );
void Json_Free( json_t *json );
int Json_Skip( const json_t *json, int token );
int Json_Get( const json_t *json, int object, const char *key );
int Json_Count( const json_t *json, int array );
int Json_Item( const json_t *json, int array, int index );
float Json_Number( const json_t *json, int token, float def );
float Json_Float( const json_t *json, int object, const char *key, float def );
qboolean Json_Vector( const json_t *json, int array, vec3_t out );
qboolean Json_Text( const json_t *json, int token, char *out, size_t size );
qboolean Json_String( const json_t *json, int object, const char *key, char *out, size_t size );
qboolean Json_IsObject( const json_t *json, int token );
void Json_Merge( json_t *out, const json_t *a, int objecta, const json_t *b, int objectb );
void Json_CheckKeys( const char *file, const json_t *json, int object, const char *const *known, const char *place );
int Json_Size( const json_t *json, int object );

// the triangles of a mesh, which begin at every third corner. turned: the object is mirrored, so they go around the other way
const cgltf_accessor *Gltf_Attribute( const cgltf_primitive *prim, cgltf_attribute_type type, int index );
size_t Gltf_NumCorners( const cgltf_primitive *prim );	// 0: these are no triangles
void Gltf_Triangle( const cgltf_primitive *prim, size_t first, qboolean turned, vec3_t points[3], float uv[3][2] );
qboolean Gltf_IsMirrored( const float m[16] );

const char *Gltf_Image( const cgltf_image *image, const byte **bytes, int *size, int *width, int *height );
void Gltf_Color( const float *linear, byte out[4] );

#endif//GLTF_H
