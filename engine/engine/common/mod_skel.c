/*
mod_skel.c - glTF 2.0 loader for modern skeletal models

Compiles a .glb into a studiohdr_t with a skel_header_t extension (see skel.h).
The format is documented in Documentation/skeletal-animation.md.
*/
#include "common.h"
#include "mod_local.h"
#include "studio.h"
#include "skel.h"
#include "skel_pose.h"
#include "client.h"
#include "server.h"
#include "ref_common.h"

#define CGLTF_IMPLEMENTATION
#ifdef _MSC_VER
#pragma warning( push )
#pragma warning( disable : 4244 4267 4996 )
#endif
#include "cgltf.h"
#ifdef _MSC_VER
#pragma warning( pop )
#endif

#define SKEL_UNITS		( 1.0f / 0.0254f )	// game units (inches) in a metre
#define SKEL_MAX_MATERIALS	64
#define SKEL_MAX_MODELS	( MAXSTUDIOBODYPARTS * MAXSTUDIOMODELS )
#define SKEL_MAX_STRIP	1024
#define SKEL_MAX_SOURCES	8		// the model and the files it takes animations from
#define SKEL_SETTINGS	".anim.json"	// readable settings beside a .glb

// names in the order of the game's activity.h, without ACT_
static const char *skel_activities[] =
{
	"RESET", "IDLE", "GUARD", "WALK", "RUN", "FLY", "SWIM", "HOP", "LEAP", "FALL", "LAND",
	"STRAFE_LEFT", "STRAFE_RIGHT", "ROLL_LEFT", "ROLL_RIGHT", "TURN_LEFT", "TURN_RIGHT", "CROUCH",
	"CROUCHIDLE", "STAND", "USE", "SIGNAL1", "SIGNAL2", "SIGNAL3", "TWITCH", "COWER", "SMALL_FLINCH",
	"BIG_FLINCH", "RANGE_ATTACK1", "RANGE_ATTACK2", "MELEE_ATTACK1", "MELEE_ATTACK2", "RELOAD", "ARM",
	"DISARM", "EAT", "DIESIMPLE", "DIEBACKWARD", "DIEFORWARD", "DIEVIOLENT", "BARNACLE_HIT",
	"BARNACLE_PULL", "BARNACLE_CHOMP", "BARNACLE_CHEW", "SLEEP", "INSPECT_FLOOR", "INSPECT_WALL",
	"IDLE_ANGRY", "WALK_HURT", "RUN_HURT", "HOVER", "GLIDE", "FLY_LEFT", "FLY_RIGHT", "DETECT_SCENT",
	"SNIFF", "BITE", "THREAT_DISPLAY", "FEAR_DISPLAY", "EXCITED", "SPECIAL_ATTACK1",
	"SPECIAL_ATTACK2", "COMBAT_IDLE", "WALK_SCARED", "RUN_SCARED", "VICTORY_DANCE", "DIE_HEADSHOT",
	"DIE_CHESTSHOT", "DIE_GUTSHOT", "DIE_BACKSHOT", "FLINCH_HEAD", "FLINCH_CHEST", "FLINCH_STOMACH",
	"FLINCH_LEFTARM", "FLINCH_RIGHTARM", "FLINCH_LEFTLEG", "FLINCH_RIGHTLEG",
};

/*
==============================================================================

	JSON (glTF "extras")

==============================================================================
*/
typedef struct
{
	const char	*text;
	jsmntok_t		*tokens;
	int		count;
	char		*owned;		// freed together with the tokens
} json_t;

static int Json_Line( const char *text, unsigned int position )
{
	int	line = 1;

	for( ; position > 0 && *text; position--, text++ )
		if( *text == '\n' ) line++;
	return line;
}

// The tokenizer lets missing and stray commas pass and then loses what follows. Settings are written by hand, so
// check them first. Returns where the text goes wrong, or NULL.
static const char *Json_Space( const char *p )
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

static const char *Json_CheckValue( const char **text, int depth )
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

static qboolean Json_Parse( json_t *json, const char *text )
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
	json->tokens = Z_Malloc( json->count * sizeof( jsmntok_t ));
	jsmn_init( &parser );
	if( jsmn_parse( &parser, text, length, json->tokens, json->count ) <= 0 )
	{
		json->count = 0;
		return false;
	}
	return true;
}

static void Json_Free( json_t *json )
{
	if( json->tokens ) Z_Free( json->tokens );
	if( json->owned ) Z_Free( json->owned );
	memset( json, 0, sizeof( *json ));
}

// first token after a value and everything inside it
static int Json_Skip( const json_t *json, int token )
{
	const int	end = json->tokens[token].end;

	for( token++; token < json->count && json->tokens[token].start < end; token++ );
	return token;
}

static int Json_Get( const json_t *json, int object, const char *key )
{
	const int	length = Q_strlen( key );
	int	i, token;

	if( object < 0 || object >= json->count || json->tokens[object].type != JSMN_OBJECT )
		return -1;

	for( i = 0, token = object + 1; i < json->tokens[object].size && token + 1 < json->count; i++ )
	{
		const jsmntok_t *name = &json->tokens[token];

		if( name->end - name->start == length && !Q_strncmp( json->text + name->start, key, length ))
			return token + 1;
		token = Json_Skip( json, token + 1 );
	}
	return -1;
}

static int Json_Count( const json_t *json, int array )
{
	if( array < 0 || array >= json->count || json->tokens[array].type != JSMN_ARRAY )
		return 0;
	return json->tokens[array].size;
}

static int Json_Item( const json_t *json, int array, int index )
{
	int	token;

	if( index < 0 || index >= Json_Count( json, array ))
		return -1;
	for( token = array + 1; index > 0; index-- )
		token = Json_Skip( json, token );
	return token;
}

static float Json_Number( const json_t *json, int token, float def )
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

static float Json_Float( const json_t *json, int object, const char *key, float def )
{
	return Json_Number( json, Json_Get( json, object, key ), def );
}

static qboolean Json_Vector( const json_t *json, int array, vec3_t out )
{
	int	i;

	if( Json_Count( json, array ) != 3 )
		return false;
	for( i = 0; i < 3; i++ )
		out[i] = Json_Number( json, Json_Item( json, array, i ), 0.0f );
	return true;
}

static qboolean Json_Text( const json_t *json, int token, char *out, size_t size )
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

static qboolean Json_String( const json_t *json, int object, const char *key, char *out, size_t size )
{
	return Json_Text( json, Json_Get( json, object, key ), out, size );
}

static qboolean Json_IsObject( const json_t *json, int token )
{
	return token >= 0 && token < json->count && json->tokens[token].type == JSMN_OBJECT;
}

// one object with the members of both. Where a key is in both, the first one counts
static void Json_Merge( json_t *out, const json_t *a, int objecta, const json_t *b, int objectb )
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
		const jsmntok_t	*token;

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
static void Json_CheckKeys( const char *file, const json_t *json, int object, const char *const *known, const char *place )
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

	COMPILER

==============================================================================
*/
typedef struct
{
	const cgltf_node	*node;
	char		name[MAXSTUDIONAME];
	int		parent;
	matrix3x4		bind;		// joint to model space
	matrix3x4		poseToBone;
	vec3_t		restpos;		// parent-relative
	vec4_t		restquat;
	vec3_t		mins, maxs;	// vertices that follow the joint, in joint space
	qboolean		used;
} skel_joint_t;

// a .glb and the settings beside it. The first is the model, the others only lend it animations
typedef struct
{
	char		name[MAX_QPATH + 16];
	char		settings[MAX_QPATH + 16];
	byte		*buffer;		// NULL when the caller owns it
	cgltf_data	*gltf;
	json_t		side;
} skel_source_t;

typedef struct
{
	const skel_source_t	*source;
	const cgltf_animation	*anim;		// NULL: a still model
	json_t		json;
	float		start;		// time of the first key. Blender counts frames from 1, so its clips begin late
	char		name[MAXSTUDIONAME];
} skel_anim_t;

// everything a model was made from, to notice changes
typedef struct
{
	char		path[MAX_QPATH + 16];
	int		time;		// -1: does not exist (yet)
} skel_file_t;

typedef struct
{
	int		count;
	skel_file_t	file[SKEL_MAX_SOURCES * 2];
} skel_files_t;

typedef struct
{
	const char	*name;		// file name for messages
	cgltf_data	*gltf;
	json_t		json;
	int		root;		// object with the model settings, -1 when there are none

	skel_source_t	sources[SKEL_MAX_SOURCES];
	int		numsources;
	skel_anim_t	*anims;
	int		numanims;
	skel_files_t	files;
	qboolean		strict;		// refuse a model with broken settings

	// from the settings, to correct a file without exporting it again
	qboolean		placed;		// the next two do something
	float		scale;
	matrix3x4		place;

	byte		*data;
	int		size, capacity;

	skel_joint_t	joints[MAXSTUDIOBONES];
	int		numjoints;

	const cgltf_material *materials[SKEL_MAX_MATERIALS];
	int		nummaterials;
} skel_compiler_t;

static qboolean Skel_Error( const skel_compiler_t *c, const char *fmt, ... )
{
	char	text[256];
	va_list	args;

	va_start( args, fmt );
	Q_vsnprintf( text, sizeof( text ), fmt, args );
	va_end( args );
	Con_Printf( S_ERROR "%s: %s\n", c->name, text );
	return false;
}

// appends zeroed space, returns its offset
static int Skel_Alloc( skel_compiler_t *c, int bytes )
{
	const int	offset = ( c->size + 3 ) & ~3;

	if( offset + bytes > c->capacity )
	{
		const int	capacity = Q_max( c->capacity * 2, offset + bytes + 65536 );

		c->data = Mem_Realloc( host.mempool, c->data, capacity );
		memset( c->data + c->capacity, 0, capacity - c->capacity );
		c->capacity = capacity;
	}
	c->size = offset + bytes;
	return offset;
}

// valid until the next Skel_Alloc
#define AT( type, offset )	((type *)( c->data + ( offset )))
#define HDR		AT( studiohdr_t, 0 )
#define SKEL		AT( skel_header_t, HDR->studiohdr2index )

/*
------------------------------------------------------------------------------
	glTF is Y up, Z forward, X left in metres. The game is X forward, Y left,
	Z up in inches: an even permutation of the axes, so rotations keep their sign.
------------------------------------------------------------------------------
*/
static void Skel_Position( const float *in, vec3_t out )
{
	const float	x = in[0], y = in[1], z = in[2];

	out[0] = z * SKEL_UNITS;
	out[1] = x * SKEL_UNITS;
	out[2] = y * SKEL_UNITS;
}

static void Skel_Direction( const float *in, vec3_t out )
{
	const float	x = in[0], y = in[1], z = in[2];

	out[0] = z;
	out[1] = x;
	out[2] = y;
}

static void Skel_Rotation( const float *in, vec4_t out )
{
	Skel_Direction( in, out );
	out[3] = in[3];
}

static void Skel_Matrix( const float *in, matrix3x4 out )
{
	static const int	axis[3] = { 2, 0, 1 };
	int	i, j;

	for( i = 0; i < 3; i++ )
	{
		for( j = 0; j < 3; j++ )
			out[i][j] = in[axis[j] * 4 + axis[i]];
		out[i][3] = in[12 + axis[i]] * SKEL_UNITS;
	}
}

// how much a transform enlarges. false when it also stretches or mirrors
static qboolean Skel_UniformScale( const matrix3x4 m, float *scale )
{
	float	length[3], average;
	vec3_t	side, axis[3];
	int	i, j;

	for( i = 0; i < 3; i++ )
	{
		for( j = 0; j < 3; j++ )
			axis[i][j] = m[j][i];
		length[i] = VectorLength( axis[i] );
	}
	average = ( length[0] + length[1] + length[2] ) / 3.0f;
	*scale = fabsf( average - 1.0f ) < 0.001f ? 1.0f : average;
	if( average < 0.00001f ) return false;

	CrossProduct( axis[0], axis[1], side );
	if( DotProduct( side, axis[2] ) <= 0.0f ) return false;
	for( i = 0; i < 3; i++ )
		if( fabsf( length[i] / average - 1.0f ) > 0.01f ) return false;
	return true;
}

// divides the rotation part, the origin stays
static void Skel_RemoveScale( matrix3x4 m, float scale )
{
	int	i, j;

	if( scale == 1.0f ) return;
	for( i = 0; i < 3; i++ )
		for( j = 0; j < 3; j++ )
			m[i][j] /= scale;
}

static void Skel_NodeWorld( const cgltf_node *node, matrix3x4 out )
{
	float	m[16];

	if( !node )
	{
		Matrix3x4_LoadIdentity( out );
		return;
	}
	cgltf_node_transform_world( node, m );
	Skel_Matrix( m, out );
}

static void Skel_InvertMatrix( const matrix3x4 in, matrix3x4 out )
{
	int	i, j;

	for( i = 0; i < 3; i++ )
	{
		for( j = 0; j < 3; j++ )
			out[i][j] = in[j][i];
		out[i][3] = -( in[0][i] * in[0][3] + in[1][i] * in[1][3] + in[2][i] * in[2][3] );
	}
}

static void Skel_MatrixToQuat( const matrix3x4 m, vec4_t q )
{
	const float	trace = m[0][0] + m[1][1] + m[2][2];
	float		s;

	if( trace > 0.0f )
	{
		s = sqrtf( trace + 1.0f ) * 2.0f;
		q[3] = 0.25f * s;
		q[0] = ( m[2][1] - m[1][2] ) / s;
		q[1] = ( m[0][2] - m[2][0] ) / s;
		q[2] = ( m[1][0] - m[0][1] ) / s;
	}
	else
	{
		const int	i = ( m[0][0] > m[1][1] && m[0][0] > m[2][2] ) ? 0 : ( m[1][1] > m[2][2] ? 1 : 2 );
		const int	j = ( i + 1 ) % 3, k = ( i + 2 ) % 3;

		s = sqrtf( Q_max( 1.0f + m[i][i] - m[j][j] - m[k][k], 1e-8f )) * 2.0f;
		q[i] = 0.25f * s;
		q[3] = ( m[k][j] - m[j][k] ) / s;
		q[j] = ( m[j][i] + m[i][j] ) / s;
		q[k] = ( m[k][i] + m[i][k] ) / s;
	}
}

static int Skel_FindJoint( const skel_compiler_t *c, const char *name )
{
	int	i;

	for( i = 0; i < c->numjoints; i++ )
	{
		if( !Q_stricmp( c->joints[i].name, name ))
			return i;
	}
	return -1;
}

static int Skel_JointForNode( const skel_compiler_t *c, const cgltf_node *node )
{
	int	i;

	for( i = 0; i < c->numjoints; i++ )
	{
		if( c->joints[i].node == node )
			return i;
	}
	return -1;
}

// "joint" of a metadata entry
static int Skel_JointKey( const skel_compiler_t *c, int object, const char *key )
{
	char	name[MAXSTUDIONAME];
	int	joint;

	if( !Json_String( &c->json, object, key, name, sizeof( name )))
		return -1;
	joint = Skel_FindJoint( c, name );
	if( joint < 0 )
		Con_Printf( S_WARN "%s: metadata names the joint \"%s\", which does not exist\n", c->name, name );
	return joint;
}

/*
------------------------------------------------------------------------------
	skeleton
------------------------------------------------------------------------------
*/
static qboolean Skel_IsJoint( const cgltf_data *gltf, const cgltf_node *node )
{
	size_t	i, j;

	for( i = 0; i < gltf->skins_count; i++ )
	{
		for( j = 0; j < gltf->skins[i].joints_count; j++ )
		{
			if( gltf->skins[i].joints[j] == node )
				return true;
		}
	}
	return false;
}

// nodes between two joints have to be joints as well, or their transforms are lost
static qboolean Skel_NeedsJoint( const cgltf_data *gltf, const cgltf_node *node )
{
	const cgltf_node	*up;
	size_t		i, j;

	if( Skel_IsJoint( gltf, node ))
		return true;

	for( up = node->parent; up && !Skel_IsJoint( gltf, up ); up = up->parent );
	if( !up ) return false;

	for( i = 0; i < gltf->skins_count; i++ )
	{
		for( j = 0; j < gltf->skins[i].joints_count; j++ )
		{
			for( up = gltf->skins[i].joints[j]->parent; up; up = up->parent )
				if( up == node ) return true;
		}
	}
	return false;
}

// Mesh and bind pose may be in other units than the skeleton stands in: a skeleton made in centimetres often
// hangs under a node that shrinks it a hundred times. This is what the mesh has to be multiplied with.
static float Skel_SkinScale( const cgltf_skin *skin )
{
	float	m[16], node, bind;
	matrix3x4	world, inverse;

	if( !skin || !skin->inverse_bind_matrices || !skin->joints_count )
		return 1.0f;
	Skel_NodeWorld( skin->joints[0], world );
	Skel_UniformScale( world, &node );
	cgltf_accessor_read_float( skin->inverse_bind_matrices, 0, m, 16 );
	Skel_Matrix( m, inverse );
	Skel_UniformScale( inverse, &bind );
	node *= bind;
	return fabsf( node - 1.0f ) < 0.001f ? 1.0f : node;
}

static qboolean Skel_LoadJoints( skel_compiler_t *c )
{
	cgltf_data	*gltf = c->gltf;
	size_t		n, s, j;
	int		i, placed = -1;

	// parents first, otherwise in file order
	while( placed != c->numjoints )
	{
		placed = c->numjoints;
		for( n = 0; n < gltf->nodes_count; n++ )
		{
			const cgltf_node	*node = &gltf->nodes[n];
			skel_joint_t	*joint;
			int		parent = -1;

			if( Skel_JointForNode( c, node ) >= 0 || !Skel_NeedsJoint( gltf, node ))
				continue;
			if( node->parent && Skel_NeedsJoint( gltf, node->parent ))
			{
				parent = Skel_JointForNode( c, node->parent );
				if( parent < 0 ) continue; // next pass
			}

			if( c->numjoints >= MAXSTUDIOBONES )
				return Skel_Error( c, "more than %d joints", MAXSTUDIOBONES );

			joint = &c->joints[c->numjoints++];
			joint->node = node;
			joint->parent = parent;
			if( node->name ) Q_strncpy( joint->name, node->name, sizeof( joint->name ));
			else Q_snprintf( joint->name, sizeof( joint->name ), "joint%02d", c->numjoints - 1 );
		}
	}

	if( !c->numjoints )
	{
		// no skin: a prop on one bone
		Q_strncpy( c->joints[0].name, "root", sizeof( c->joints[0].name ));
		c->joints[0].parent = -1;
		c->joints[0].restquat[3] = 1.0f;
		Matrix3x4_LoadIdentity( c->joints[0].bind );
		Matrix3x4_LoadIdentity( c->joints[0].poseToBone );
		c->numjoints = 1;
		return true;
	}

	for( i = 0; i < c->numjoints; i++ )
	{
		skel_joint_t	*joint = &c->joints[i];
		float		m[16], above, own;
		matrix3x4		local, world;
		qboolean		found = false;

		Skel_NodeWorld( joint->node, world );
		if( !Skel_UniformScale( world, &own ))
			return Skel_Error( c, "joint \"%s\" is stretched or mirrored, apply the scale of the armature before exporting", joint->name );
		Skel_NodeWorld( joint->node->parent, world );
		Skel_UniformScale( world, &above );

		cgltf_node_transform_local( joint->node, m );
		Skel_Matrix( m, local );
		if( joint->parent < 0 )
		{
			matrix3x4	root;

			Matrix3x4_ConcatTransforms( root, world, local );
			Matrix3x4_Copy( local, root );
			if( c->placed )
			{
				Matrix3x4_ConcatTransforms( local, c->place, root );
				own *= c->scale;
			}
			Skel_RemoveScale( local, own );
		}
		else
		{
			// sizes end up in the distances between joints
			above *= c->scale;
			for( j = 0; j < 3 && above != 1.0f; j++ )
				local[j][3] *= above;
			Skel_UniformScale( local, &own );
			Skel_RemoveScale( local, own );
		}
		Matrix3x4_OriginFromMatrix( local, joint->restpos );
		Skel_MatrixToQuat( local, joint->restquat );

		for( s = 0; s < gltf->skins_count && !found; s++ )
		{
			const float	scale = Skel_SkinScale( &gltf->skins[s] );

			for( j = 0; j < gltf->skins[s].joints_count && gltf->skins[s].inverse_bind_matrices; j++ )
			{
				if( gltf->skins[s].joints[j] != joint->node )
					continue;
				cgltf_accessor_read_float( gltf->skins[s].inverse_bind_matrices, j, m, 16 );
				Skel_Matrix( m, joint->poseToBone );
				if( !Skel_UniformScale( joint->poseToBone, &own ))
					return Skel_Error( c, "joint \"%s\" is stretched or mirrored in the bind pose", joint->name );
				if( own != 1.0f )
				{
					Skel_RemoveScale( joint->poseToBone, own );
					Matrix3x4_SetOrigin( joint->poseToBone, joint->poseToBone[0][3] / own, joint->poseToBone[1][3] / own, joint->poseToBone[2][3] / own );
				}
				Skel_InvertMatrix( joint->poseToBone, joint->bind );
				if( scale != 1.0f || c->placed )
				{
					Matrix3x4_SetOrigin( joint->bind, joint->bind[0][3] * scale, joint->bind[1][3] * scale, joint->bind[2][3] * scale );
					Matrix3x4_ConcatTransforms( world, c->place, joint->bind );
					Skel_RemoveScale( world, c->scale );
					Matrix3x4_Copy( joint->bind, world );
					Skel_InvertMatrix( joint->bind, joint->poseToBone );
				}
				found = true;
				break;
			}
		}

		if( !found )
		{
			// the rest pose is the bind pose
			if( joint->parent < 0 ) Matrix3x4_Copy( joint->bind, local );
			else Matrix3x4_ConcatTransforms( joint->bind, c->joints[joint->parent].bind, local );
			Skel_InvertMatrix( joint->bind, joint->poseToBone );
		}
	}
	return true;
}

static void Skel_WriteJoints( skel_compiler_t *c )
{
	const int		bones = Skel_Alloc( c, c->numjoints * ( sizeof( mstudiobone_t ) + sizeof( mstudioboneinfo_t )));
	const int		rest = Skel_Alloc( c, c->numjoints * 7 * sizeof( float ));
	mstudiobone_t	*bone = AT( mstudiobone_t, bones );
	mstudioboneinfo_t	*info = (mstudioboneinfo_t *)( bone + c->numjoints );
	int		i, j;

	HDR->numbones = c->numjoints;
	HDR->boneindex = bones;
	SKEL->restindex = rest;

	for( i = 0; i < c->numjoints; i++ )
	{
		const skel_joint_t	*joint = &c->joints[i];
		matrix3x4		local;
		float		*out = AT( float, rest ) + i * 7;

		Q_strncpy( bone[i].name, joint->name, sizeof( bone[i].name ));
		bone[i].parent = joint->parent;
		for( j = 0; j < 6; j++ )
			bone[i].bonecontroller[j] = -1;

		// the studio default pose is the bind pose, as decompilers and the gore code expect
		if( joint->parent < 0 ) Matrix3x4_Copy( local, joint->bind );
		else Matrix3x4_ConcatTransforms( local, c->joints[joint->parent].poseToBone, joint->bind );
		for( j = 0; j < 3; j++ )
			bone[i].value[j] = local[j][3];
		bone[i].value[3] = atan2f( local[2][1], local[2][2] );
		bone[i].value[4] = atan2f( -local[2][0], sqrtf( local[0][0] * local[0][0] + local[1][0] * local[1][0] ));
		bone[i].value[5] = atan2f( local[1][0], local[0][0] );

		memcpy( info[i].poseToBone, joint->poseToBone, sizeof( info[i].poseToBone ));
		VectorCopy( joint->restpos, out );
		memcpy( out + 3, joint->restquat, sizeof( vec4_t ));
	}
}

/*
------------------------------------------------------------------------------
	materials: the encoded images stay in the block until the renderer has them
------------------------------------------------------------------------------
*/
static int Skel_MaterialIndex( skel_compiler_t *c, const cgltf_material *material )
{
	int	i;

	for( i = 0; i < c->nummaterials; i++ )
	{
		if( c->materials[i] == material )
			return i;
	}
	if( c->nummaterials == SKEL_MAX_MATERIALS )
		return 0;
	c->materials[c->nummaterials] = material;
	return c->nummaterials++;
}

static const cgltf_material *Skel_FindMaterial( const skel_compiler_t *c, const char *name )
{
	size_t	i;

	for( i = 0; i < c->gltf->materials_count; i++ )
	{
		if( c->gltf->materials[i].name && !Q_stricmp( c->gltf->materials[i].name, name ))
			return &c->gltf->materials[i];
	}
	return NULL;
}

static void Skel_WriteMaterials( skel_compiler_t *c )
{
	const int	families = Json_Get( &c->json, c->root, "skins" );
	const int	numfamilies = Json_Count( &c->json, families ) + 1;
	const int	numrefs = c->nummaterials;
	int	textures, extra, skins;
	int	i, j;

	// skin 0 is the materials as they are, further skins replace them by name
	skins = Skel_Alloc( c, numfamilies * numrefs * sizeof( short ));
	for( i = 0; i < numfamilies; i++ )
	{
		const int	list = Json_Item( &c->json, families, i - 1 );

		for( j = 0; j < numrefs; j++ )
		{
			char	name[64];
			int	texture = j;

			if( i > 0 && Json_Text( &c->json, Json_Item( &c->json, list, j ), name, sizeof( name )))
			{
				const cgltf_material *material = Skel_FindMaterial( c, name );
				if( material ) texture = Skel_MaterialIndex( c, material );
			}
			AT( short, skins )[i * numrefs + j] = texture;
		}
	}
	HDR->numskinfamilies = numfamilies;
	HDR->numskinref = numrefs;
	HDR->skinindex = skins;

	textures = Skel_Alloc( c, c->nummaterials * sizeof( mstudiotexture_t ));
	extra = Skel_Alloc( c, c->nummaterials * sizeof( skel_texture_t ));
	HDR->numtextures = c->nummaterials;
	HDR->textureindex = textures;
	SKEL->textureindex = extra;

	for( i = 0; i < c->nummaterials; i++ )
	{
		const cgltf_material	*material = c->materials[i];
		mstudiotexture_t		*texture = AT( mstudiotexture_t, textures ) + i;

		if( material && material->name ) Q_strncpy( texture->name, material->name, sizeof( texture->name ));
		else Q_snprintf( texture->name, sizeof( texture->name ), "material%02d", i );
		texture->width = texture->height = 1;
		texture->flags = STUDIO_NF_UV_COORDS;
		if( !material ) continue;
		if( material->alpha_mode == cgltf_alpha_mode_mask ) SetBits( texture->flags, STUDIO_NF_MASKED );
		if( material->double_sided ) SetBits( texture->flags, STUDIO_NF_TWOSIDE );
		if( material->unlit ) SetBits( texture->flags, STUDIO_NF_FULLBRIGHT );
	}
}

static qboolean Skel_JpegSize( const byte *bytes, int size, int *width, int *height )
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

// has to be the last thing in the block
static void Skel_WriteImages( skel_compiler_t *c )
{
	int	i;

	i = Skel_Alloc( c, 0 );
	HDR->texturedataindex = i;

	for( i = 0; i < c->nummaterials; i++ )
	{
		const cgltf_material	*material = c->materials[i];
		const cgltf_texture		*texture = material ? material->pbr_metallic_roughness.base_color_texture.texture : NULL;
		const cgltf_image		*image = texture ? texture->image : NULL;
		const byte		*bytes = image && image->buffer_view ? cgltf_buffer_view_data( image->buffer_view ) : NULL;
		const int			size = bytes ? (int)image->buffer_view->size : 0;
		const char		*extension = NULL;
		int			offset, width = 0, height = 0, k;

		if( size >= 24 && !memcmp( bytes, "\x89PNG", 4 ))
		{
			extension = "png";
			width = ( bytes[16] << 24 ) | ( bytes[17] << 16 ) | ( bytes[18] << 8 ) | bytes[19];
			height = ( bytes[20] << 24 ) | ( bytes[21] << 16 ) | ( bytes[22] << 8 ) | bytes[23];
		}
		else if( Skel_JpegSize( bytes, size, &width, &height ))
			extension = "jpg";

		if( !extension )
		{
			// a material without an image is one plain color
			byte	*color = AT( skel_texture_t, SKEL->textureindex )[i].color;

			if( material && material->pbr_metallic_roughness.base_color_texture.texture )
				Con_Printf( S_WARN "%s: material \"%s\" has a color image that is neither PNG nor JPEG\n", c->name, AT( mstudiotexture_t, HDR->textureindex )[i].name );
			for( k = 0; k < 4; k++ )
			{
				float	value = material ? bound( 0.0f, material->pbr_metallic_roughness.base_color_factor[k], 1.0f ) : ( k == 3 ? 1.0f : 0.6f );

				if( k < 3 ) value = value <= 0.0031308f ? value * 12.92f : 1.055f * powf( value, 1.0f / 2.4f ) - 0.055f;
				color[k] = (byte)( value * 255.0f + 0.5f );
			}
			continue;
		}

		offset = Skel_Alloc( c, size );
		memcpy( c->data + offset, bytes, size );
		AT( mstudiotexture_t, HDR->textureindex )[i].width = width;
		AT( mstudiotexture_t, HDR->textureindex )[i].height = height;
		AT( skel_texture_t, SKEL->textureindex )[i].dataindex = offset;
		AT( skel_texture_t, SKEL->textureindex )[i].datasize = size;
		Q_strncpy( AT( skel_texture_t, SKEL->textureindex )[i].extension, extension, 4 );
	}
}

/*
------------------------------------------------------------------------------
	meshes
------------------------------------------------------------------------------
*/
typedef struct
{
	vec3_t			point;
	vec3_t			normal;
	vec3_t			sink;
	mstudioboneweight_t		weight;
} skel_vertex_t;

typedef struct
{
	int	vertex;
	short	uv[2];
} skel_corner_t;

static uint Skel_Hash( const void *data, int size )
{
	const byte	*bytes = data;
	uint		hash = 2166136261u;

	while( size-- ) hash = ( hash ^ *bytes++ ) * 16777619u;
	return hash;
}

// index of an equal item, appended when it is new. table holds index + 1
static int Skel_Unique( void *items, int *count, const void *item, int itemsize, int *table, uint mask )
{
	uint	slot = Skel_Hash( item, itemsize ) & mask;

	for( ; table[slot]; slot = ( slot + 1 ) & mask )
	{
		if( !memcmp( (byte *)items + ( table[slot] - 1 ) * itemsize, item, itemsize ))
			return table[slot] - 1;
	}
	memcpy( (byte *)items + *count * itemsize, item, itemsize );
	table[slot] = ++*count;
	return *count - 1;
}

typedef struct
{
	const int	*tris;		// three corners each, clockwise
	int	numtris;
	int	*stamp;		// -1: free, -2: written, otherwise the attempt that visited it
	int	*edges;		// hash of directed edges, triangle * 3 + corner + 1
	uint	mask;
} skel_strips_t;

static int Skel_EdgeTriangle( const skel_strips_t *s, int a, int b, int attempt )
{
	const int	key[2] = { a, b };
	uint	slot = Skel_Hash( key, sizeof( key )) & s->mask;

	for( ; s->edges[slot]; slot = ( slot + 1 ) & s->mask )
	{
		const int	edge = s->edges[slot] - 1, tri = edge / 3, corner = edge % 3;

		if( s->tris[tri * 3 + corner] == a && s->tris[tri * 3 + ( corner + 1 ) % 3] == b
			&& s->stamp[tri] != -2 && s->stamp[tri] != attempt )
			return edge;
	}
	return -1;
}

// longest strip from one corner of a triangle, returns the corner count
static int Skel_BuildStrip( skel_strips_t *s, int tri, int corner, int attempt, int *strip )
{
	int	count = 3, edge;

	strip[0] = s->tris[tri * 3 + corner];
	strip[1] = s->tris[tri * 3 + ( corner + 1 ) % 3];
	strip[2] = s->tris[tri * 3 + ( corner + 2 ) % 3];
	s->stamp[tri] = attempt;

	while( count < SKEL_MAX_STRIP )
	{
		// every other triangle of a strip runs backwards
		if( count & 1 ) edge = Skel_EdgeTriangle( s, strip[count - 1], strip[count - 2], attempt );
		else edge = Skel_EdgeTriangle( s, strip[count - 2], strip[count - 1], attempt );
		if( edge < 0 ) break;
		s->stamp[edge / 3] = attempt;
		strip[count++] = s->tris[edge / 3 * 3 + ( edge % 3 + 2 ) % 3];
	}
	return count;
}

// writes one primitive as studio triangle strips, returns their offset
static int Skel_WriteStrips( skel_compiler_t *c, const skel_corner_t *corners, const int *tris, int numtris )
{
	skel_strips_t	s;
	int		*strip = Z_Malloc( SKEL_MAX_STRIP * sizeof( int ));
	short		*commands = Z_Malloc(( numtris * 13 + 1 ) * sizeof( short ));
	int		length = 0, attempt = 0, i, k, offset;

	s.tris = tris;
	s.numtris = numtris;
	for( s.mask = 255; s.mask < (uint)numtris * 6; s.mask = s.mask * 2 + 1 );
	s.edges = Z_Calloc(( s.mask + 1 ) * sizeof( int ));
	s.stamp = Z_Malloc( numtris * sizeof( int ));

	for( i = 0; i < numtris; i++ )
	{
		s.stamp[i] = -1;
		for( k = 0; k < 3; k++ )
		{
			const int	key[2] = { tris[i * 3 + k], tris[i * 3 + ( k + 1 ) % 3] };
			uint	slot = Skel_Hash( key, sizeof( key )) & s.mask;

			for( ; s.edges[slot]; slot = ( slot + 1 ) & s.mask );
			s.edges[slot] = i * 3 + k + 1;
		}
	}

	for( i = 0; i < numtris; i++ )
	{
		int	best = 0, bestcount = 0, count;

		if( s.stamp[i] == -2 ) continue;
		for( k = 0; k < 3; k++ )
		{
			count = Skel_BuildStrip( &s, i, k, attempt++, strip );
			if( count > bestcount )
			{
				best = k;
				bestcount = count;
			}
		}

		count = Skel_BuildStrip( &s, i, best, attempt, strip );
		for( k = i; k < numtris; k++ )
			if( s.stamp[k] == attempt ) s.stamp[k] = -2;
		attempt++;

		commands[length++] = count;
		for( k = 0; k < count; k++ )
		{
			const skel_corner_t	*corner = &corners[strip[k]];

			commands[length++] = corner->vertex;
			commands[length++] = corner->vertex;
			commands[length++] = corner->uv[0];
			commands[length++] = corner->uv[1];
		}
	}
	commands[length++] = 0;

	offset = Skel_Alloc( c, length * sizeof( short ));
	memcpy( c->data + offset, commands, length * sizeof( short ));
	Z_Free( s.stamp );
	Z_Free( s.edges );
	Z_Free( commands );
	Z_Free( strip );
	return offset;
}

static const cgltf_accessor *Skel_Attribute( const cgltf_primitive *prim, cgltf_attribute_type type )
{
	size_t	i;

	for( i = 0; i < prim->attributes_count; i++ )
	{
		if( prim->attributes[i].type == type && prim->attributes[i].index == 0 )
			return prim->attributes[i].data;
	}
	return NULL;
}

static const cgltf_accessor *Skel_CustomAttribute( const cgltf_primitive *prim, const char *name )
{
	size_t	i;

	for( i = 0; i < prim->attributes_count; i++ )
	{
		if( prim->attributes[i].type == cgltf_attribute_type_custom && prim->attributes[i].name && !Q_strcmp( prim->attributes[i].name, name ))
			return prim->attributes[i].data;
	}
	return NULL;
}

// four weights that add up to 255, strongest first
static void Skel_ReadWeights( const skel_compiler_t *c, const cgltf_skin *skin, const cgltf_accessor *joints, const cgltf_accessor *weights, size_t index, mstudioboneweight_t *out )
{
	cgltf_uint	joint[4] = { 0 };
	float		weight[4] = { 0 }, total = 0.0f;
	int		i, j, sum = 0;

	cgltf_accessor_read_uint( joints, index, joint, 4 );
	cgltf_accessor_read_float( weights, index, weight, 4 );

	for( i = 0; i < 4; i++ )
	{
		for( j = i + 1; j < 4; j++ )
		{
			if( weight[j] > weight[i] )
			{
				const float	w = weight[i];
				const cgltf_uint	n = joint[i];

				weight[i] = weight[j]; joint[i] = joint[j];
				weight[j] = w; joint[j] = n;
			}
		}
		total += weight[i];
	}

	for( i = 0; i < 4; i++ )
	{
		const int	value = total > 0.0f ? (int)( weight[i] / total * 255.0f + 0.5f ) : ( i == 0 ? 255 : 0 );

		out->bone[i] = -1;
		out->weight[i] = 0;
		if( value <= 0 || joint[i] >= skin->joints_count )
			continue;
		out->weight[i] = value;
		out->bone[i] = Skel_JointForNode( c, skin->joints[joint[i]] );
		sum += value;
	}
	if( out->bone[0] < 0 ) out->bone[0] = 0;
	out->weight[0] += 255 - sum;
}

static const cgltf_node *Skel_MeshNode( const skel_compiler_t *c, const cgltf_mesh *mesh )
{
	size_t	i;

	for( i = 0; i < c->gltf->nodes_count; i++ )
	{
		if( c->gltf->nodes[i].mesh == mesh )
			return &c->gltf->nodes[i];
	}
	return NULL;
}

static qboolean Skel_IsMirrored( const matrix3x4 m )
{
	return m[0][0] * ( m[1][1] * m[2][2] - m[1][2] * m[2][1] )
		- m[0][1] * ( m[1][0] * m[2][2] - m[1][2] * m[2][0] )
		+ m[0][2] * ( m[1][0] * m[2][1] - m[1][1] * m[2][0] ) < 0.0f;
}

// adds the primitives of some glTF meshes as one studio model
static qboolean Skel_WriteModel( skel_compiler_t *c, int model, const cgltf_mesh **meshes, int nummeshes )
{
	skel_vertex_t	*vertices;
	skel_corner_t	*corners;
	int		*vertextable, *cornertable, *map, *tris;
	int		numvertices = 0, numprims = 0, prim = 0, meshindex, offset, m, i, k;
	size_t		maxcorners = 0, maxindices = 0, total = 0, p, n;
	uint		mask;
	qboolean		result = false;

	for( m = 0; m < nummeshes; m++ )
	{
		for( p = 0; p < meshes[m]->primitives_count; p++ )
		{
			const cgltf_primitive	*src = &meshes[m]->primitives[p];
			const cgltf_accessor	*points = Skel_Attribute( src, cgltf_attribute_type_position );

			if( !points || src->type != cgltf_primitive_type_triangles )
				return Skel_Error( c, "mesh \"%s\" is not made of triangles", meshes[m]->name );
			total += points->count;
			maxcorners = Q_max( maxcorners, points->count );
			maxindices = Q_max( maxindices, src->indices ? src->indices->count : points->count );
			numprims++;
		}
	}
	if( !numprims ) return true;

	for( mask = 255; mask < total * 2; mask = mask * 2 + 1 );
	vertices = Z_Calloc( total * sizeof( *vertices ));
	corners = Z_Calloc( maxcorners * sizeof( *corners ));
	vertextable = Z_Calloc(( mask + 1 ) * sizeof( int ));
	cornertable = Z_Calloc(( mask + 1 ) * sizeof( int ));
	map = Z_Malloc( maxcorners * sizeof( int ));
	tris = Z_Malloc(( maxindices + 3 ) * sizeof( int ));

	meshindex = Skel_Alloc( c, numprims * sizeof( mstudiomesh_t ));
	AT( mstudiomodel_t, model )->nummesh = numprims;
	AT( mstudiomodel_t, model )->meshindex = meshindex;

	for( m = 0; m < nummeshes; m++ )
	{
		const cgltf_node	*node = Skel_MeshNode( c, meshes[m] );
		const cgltf_skin	*skin = node ? node->skin : NULL;
		const cgltf_node	*holder = node;
		matrix3x4		place;
		qboolean		mirrored;
		int		follow = 0;	// joint of a mesh without weights

		if( skin )
		{
			const float	scale = Skel_SkinScale( skin );

			Matrix3x4_LoadIdentity( place );
			place[0][0] = place[1][1] = place[2][2] = scale;
		}
		else
		{
			Skel_NodeWorld( node, place );
			for( ; holder; holder = holder->parent )
			{
				const int	joint = Skel_JointForNode( c, holder );

				if( joint < 0 || !c->joints[joint].node ) continue;
				follow = joint;
				break;
			}
		}
		if( c->placed )
		{
			matrix3x4	own;

			Matrix3x4_Copy( own, place );
			Matrix3x4_ConcatTransforms( place, c->place, own );
		}
		mirrored = Skel_IsMirrored( place );

		for( p = 0; p < meshes[m]->primitives_count; p++, prim++ )
		{
			const cgltf_primitive	*src = &meshes[m]->primitives[p];
			const cgltf_accessor	*points = Skel_Attribute( src, cgltf_attribute_type_position );
			const cgltf_accessor	*normals = Skel_Attribute( src, cgltf_attribute_type_normal );
			const cgltf_accessor	*sinks = Skel_CustomAttribute( src, "_SINK" );
			const cgltf_accessor	*uvs = Skel_Attribute( src, cgltf_attribute_type_texcoord );
			const cgltf_accessor	*joints = Skel_Attribute( src, cgltf_attribute_type_joints );
			const cgltf_accessor	*weights = Skel_Attribute( src, cgltf_attribute_type_weights );
			const size_t		count = src->indices ? src->indices->count : points->count;
			int			numcorners = 0, numtris = 0;

			memset( cornertable, 0, ( mask + 1 ) * sizeof( int ));

			for( n = 0; n < points->count; n++ )
			{
				skel_vertex_t	vertex;
				skel_corner_t	corner;
				float		value[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
				vec3_t		local;

				memset( &vertex, 0, sizeof( vertex ));
				memset( &corner, 0, sizeof( corner ));

				cgltf_accessor_read_float( points, n, value, 3 );
				Skel_Position( value, local );
				Matrix3x4_VectorTransform( place, local, vertex.point );

				VectorSet( value, 0.0f, 1.0f, 0.0f );
				if( normals ) cgltf_accessor_read_float( normals, n, value, 3 );
				Skel_Direction( value, local );
				Matrix3x4_VectorRotate( place, local, vertex.normal );
				VectorNormalize( vertex.normal );

				// without the attribute wounds are as deep as the settings say
				VectorScale( vertex.normal, 1000.0f, vertex.sink );
				if( sinks && cgltf_accessor_read_float( sinks, n, value, 3 ))
				{
					Skel_Position( value, local );
					Matrix3x4_VectorRotate( place, local, vertex.sink );
				}

				if( skin && joints && weights )
					Skel_ReadWeights( c, skin, joints, weights, n, &vertex.weight );
				else
				{
					vertex.weight.bone[0] = follow;
					vertex.weight.weight[0] = 255;
					vertex.weight.bone[1] = vertex.weight.bone[2] = vertex.weight.bone[3] = -1;
				}

				value[0] = value[1] = 0.0f;
				if( uvs ) cgltf_accessor_read_float( uvs, n, value, 2 );
				corner.uv[0] = (short)FloatToHalf( value[0] );
				corner.uv[1] = (short)FloatToHalf( value[1] );
				corner.vertex = Skel_Unique( vertices, &numvertices, &vertex, sizeof( vertex ), vertextable, mask );
				map[n] = Skel_Unique( corners, &numcorners, &corner, sizeof( corner ), cornertable, mask );
			}

			for( n = 0; n + 2 < count; n += 3 )
			{
				// glTF fronts are counter-clockwise, studio fronts clockwise
				tris[numtris * 3 + 0] = map[src->indices ? cgltf_accessor_read_index( src->indices, n ) : n];
				tris[numtris * 3 + 2] = map[src->indices ? cgltf_accessor_read_index( src->indices, n + 1 ) : n + 1];
				tris[numtris * 3 + 1] = map[src->indices ? cgltf_accessor_read_index( src->indices, n + 2 ) : n + 2];
				if( mirrored )
				{
					const int	swap = tris[numtris * 3 + 1];

					tris[numtris * 3 + 1] = tris[numtris * 3 + 2];
					tris[numtris * 3 + 2] = swap;
				}
				if( tris[numtris * 3] != tris[numtris * 3 + 1] && tris[numtris * 3] != tris[numtris * 3 + 2] && tris[numtris * 3 + 1] != tris[numtris * 3 + 2] )
					numtris++;
			}

			offset = Skel_WriteStrips( c, corners, tris, numtris );
			AT( mstudiomesh_t, meshindex )[prim].numtris = numtris;
			AT( mstudiomesh_t, meshindex )[prim].triindex = offset;
			AT( mstudiomesh_t, meshindex )[prim].skinref = Skel_MaterialIndex( c, src->material );
			AT( mstudiomesh_t, meshindex )[prim].numnorms = numvertices;
		}
	}

	if( numvertices > MAXSTUDIOVERTS )
	{
		Skel_Error( c, "mesh \"%s\" has %d vertices, the limit is %d: split or decimate it", meshes[0]->name ? meshes[0]->name : "?", numvertices, MAXSTUDIOVERTS );
		goto done;
	}

	// a normal for each vertex, so both share the weights. The sink vectors follow, see Skel_SinkVectors
	offset = Skel_Alloc( c, numvertices * ( 3 * sizeof( vec3_t ) + sizeof( mstudioboneweight_t ) + 1 ));
	{
		mstudiomodel_t	*out = AT( mstudiomodel_t, model );

		out->numverts = out->numnorms = numvertices;
		out->vertindex = offset;
		out->normindex = out->vertindex + numvertices * sizeof( vec3_t );
		out->blendvertinfoindex = out->blendnorminfoindex = out->normindex + 2 * numvertices * sizeof( vec3_t );
		out->vertinfoindex = out->norminfoindex = out->blendvertinfoindex + numvertices * sizeof( mstudioboneweight_t );

		for( i = 0; i < numvertices; i++ )
		{
			const skel_vertex_t	*vertex = &vertices[i];

			VectorCopy( vertex->point, AT( vec3_t, out->vertindex )[i] );
			VectorCopy( vertex->normal, AT( vec3_t, out->normindex )[i] );
			VectorCopy( vertex->sink, AT( vec3_t, out->normindex )[numvertices + i] );
			AT( mstudioboneweight_t, out->blendvertinfoindex )[i] = vertex->weight;
			AT( byte, out->vertinfoindex )[i] = vertex->weight.bone[0];

			for( k = 0; k < 4 && vertex->weight.bone[k] >= 0; k++ )
			{
				skel_joint_t	*joint = &c->joints[vertex->weight.bone[k]];
				vec3_t		local;

				if( vertex->weight.weight[k] < 64 ) continue;
				Matrix3x4_VectorTransform( joint->poseToBone, vertex->point, local );
				if( !joint->used ) ClearBounds( joint->mins, joint->maxs );
				joint->used = true;
				AddPointToBounds( local, joint->mins, joint->maxs );
			}
		}
	}
	result = true;
done:
	Z_Free( tris );
	Z_Free( map );
	Z_Free( cornertable );
	Z_Free( vertextable );
	Z_Free( corners );
	Z_Free( vertices );
	return result;
}

static const cgltf_mesh *Skel_FindMesh( const skel_compiler_t *c, const char *name )
{
	size_t	i;

	for( i = 0; i < c->gltf->meshes_count; i++ )
	{
		if( c->gltf->meshes[i].name && !Q_strcmp( c->gltf->meshes[i].name, name ))
			return &c->gltf->meshes[i];
	}
	return NULL;
}

static qboolean Skel_TooLargeForOne( const skel_compiler_t *c )
{
	size_t	i, j, total = 0;

	for( i = 0; i < c->gltf->meshes_count; i++ )
	{
		for( j = 0; j < c->gltf->meshes[i].primitives_count; j++ )
		{
			const cgltf_accessor *points = Skel_Attribute( &c->gltf->meshes[i].primitives[j], cgltf_attribute_type_position );
			if( points ) total += points->count;
		}
	}
	return total > MAXSTUDIOVERTS && c->gltf->meshes_count > 1 && c->gltf->meshes_count <= MAXSTUDIOBODYPARTS;
}

static qboolean Skel_WriteBodyparts( skel_compiler_t *c )
{
	const int		groups = Json_Get( &c->json, c->root, "bodygroups" );
	const qboolean	split = !Json_Count( &c->json, groups ) && Skel_TooLargeForOne( c );
	const int		numparts = split ? (int)c->gltf->meshes_count : Q_max( Json_Count( &c->json, groups ), 1 );
	const cgltf_mesh	**all;
	int		parts, models, i, j, base = 1, total = 0;
	size_t		n;
	qboolean		result = true;

	if( numparts > MAXSTUDIOBODYPARTS )
		return Skel_Error( c, "more than %d bodygroups", MAXSTUDIOBODYPARTS );

	for( i = 0; i < Json_Count( &c->json, groups ); i++ )
		total += Json_Count( &c->json, Json_Get( &c->json, Json_Item( &c->json, groups, i ), "models" ));
	total = split ? numparts : Q_max( total, 1 );
	if( total > SKEL_MAX_MODELS )
		return Skel_Error( c, "too many bodygroup models" );

	// studio readers expect the models right behind the bodyparts
	parts = Skel_Alloc( c, numparts * sizeof( mstudiobodyparts_t ) + total * sizeof( mstudiomodel_t ));
	models = parts + numparts * sizeof( mstudiobodyparts_t );
	HDR->numbodyparts = numparts;
	HDR->bodypartindex = parts;

	if( split )
	{
		// too much for one model, but each mesh fits
		for( i = 0; i < numparts && result; i++, models += sizeof( mstudiomodel_t ))
		{
			const cgltf_mesh	*mesh = &c->gltf->meshes[i];

			Q_snprintf( AT( mstudiobodyparts_t, parts )[i].name, 64, "body%d", i );
			AT( mstudiobodyparts_t, parts )[i].nummodels = AT( mstudiobodyparts_t, parts )[i].base = 1;
			AT( mstudiobodyparts_t, parts )[i].modelindex = models;
			Q_strncpy( AT( mstudiomodel_t, models )->name, mesh->name ? mesh->name : "body", 64 );
			result = Skel_WriteModel( c, models, &mesh, 1 );
		}
		return result;
	}

	if( !Json_Count( &c->json, groups ))
	{
		// a plain glTF file: everything is one body
		all = Z_Malloc( Q_max( c->gltf->meshes_count, 1 ) * sizeof( *all ));
		for( n = 0; n < c->gltf->meshes_count; n++ )
			all[n] = &c->gltf->meshes[n];
		Q_strncpy( AT( mstudiobodyparts_t, parts )->name, "body", 64 );
		AT( mstudiobodyparts_t, parts )->nummodels = AT( mstudiobodyparts_t, parts )->base = 1;
		AT( mstudiobodyparts_t, parts )->modelindex = models;
		Q_strncpy( AT( mstudiomodel_t, models )->name, "body", 64 );
		result = Skel_WriteModel( c, models, all, (int)c->gltf->meshes_count );
		Z_Free( all );
		return result;
	}

	for( i = 0; i < numparts && result; i++ )
	{
		const int	group = Json_Item( &c->json, groups, i );
		const int	list = Json_Get( &c->json, group, "models" );
		const int	count = Json_Count( &c->json, list );

		if( count < 1 )
			return Skel_Error( c, "bodygroup %d has no models", i );

		Json_String( &c->json, group, "name", AT( mstudiobodyparts_t, parts )[i].name, 64 );
		AT( mstudiobodyparts_t, parts )[i].nummodels = count;
		AT( mstudiobodyparts_t, parts )[i].base = base;
		AT( mstudiobodyparts_t, parts )[i].modelindex = models;
		base *= count;

		for( j = 0; j < count && result; j++, models += sizeof( mstudiomodel_t ))
		{
			const cgltf_mesh	*mesh;
			char		name[64];

			if( !Json_Text( &c->json, Json_Item( &c->json, list, j ), name, sizeof( name )))
			{
				Q_strncpy( AT( mstudiomodel_t, models )->name, "blank", 64 );
				continue;
			}
			mesh = Skel_FindMesh( c, name );
			if( !mesh ) return Skel_Error( c, "no mesh \"%s\"", name );
			Q_strncpy( AT( mstudiomodel_t, models )->name, name, 64 );
			result = Skel_WriteModel( c, models, &mesh, 1 );
		}
	}
	return result;
}

/*
------------------------------------------------------------------------------
	animations
------------------------------------------------------------------------------
*/
static float Skel_VectorDistance( const vec3_t a, const vec3_t b )
{
	vec3_t	d;

	VectorSubtract( a, b, d );
	return VectorLength( d );
}

// Another skeleton with the same joint names may have longer or shorter bones: keep the own ones.
// false when the joint should stay at its rest position.
static qboolean Skel_FitPositions( const skel_joint_t *joint, const vec3_t rest, float *values, int numvalues, qboolean cubic )
{
	const float	own = VectorLength( joint->restpos ), other = VectorLength( rest );
	const int		first = cubic ? 1 : 0, step = cubic ? 3 : 1;
	float		ratio;
	int		i;

	if( Skel_VectorDistance( joint->restpos, rest ) <= 0.05f * Q_max( own, 0.2f ))
		return true;
	for( i = first; i < numvalues; i += step )
		if( Skel_VectorDistance( values + i * 3, values + first * 3 ) > 0.01f * Q_max( other, 1.0f )) break;
	if( i >= numvalues ) return false;

	ratio = ( own > 0.5f && other > 0.5f ) ? own / other : 1.0f;
	for( i = 0; i < numvalues * 3; i++ )
		values[i] *= ratio;
	return true;
}

static qboolean Skel_WriteTrack( skel_compiler_t *c, const skel_anim_t *from, int track, const cgltf_animation_channel *channel, int joint )
{
	const cgltf_animation_sampler	*sampler = channel->sampler;
	const qboolean	rotation = channel->target_path == cgltf_animation_path_type_rotation;
	const qboolean	cubic = sampler->interpolation == cgltf_interpolation_type_cubic_spline;
	const qboolean	root = c->joints[joint].parent < 0;
	const int		size = rotation ? 4 : 3;
	const int		numkeys = (int)sampler->input->count;
	const int		numvalues = cubic ? numkeys * 3 : numkeys;
	matrix3x4		above;	// the transform this joint is animated under, in its own file
	vec4_t		turn;
	float		scale;
	int		times, values, i, k;

	if( numkeys < 1 || (int)sampler->output->count != numvalues )
		return Skel_Error( c, "joint \"%s\" has a broken animation channel", c->joints[joint].name );

	Skel_NodeWorld( channel->target_node->parent, above );
	if( !Skel_UniformScale( above, &scale ))
		return Skel_Error( c, "%s: the node above \"%s\" is stretched or mirrored, apply its scale before exporting", from->source->name, c->joints[joint].name );
	if( root && c->placed )
	{
		matrix3x4	own;

		Matrix3x4_Copy( own, above );
		Matrix3x4_ConcatTransforms( above, c->place, own );
	}
	scale *= c->scale;
	{
		matrix3x4	rigid;

		Matrix3x4_Copy( rigid, above );
		Skel_RemoveScale( rigid, scale );
		Skel_MatrixToQuat( rigid, turn );
	}

	times = Skel_Alloc( c, numkeys * sizeof( float ));
	values = Skel_Alloc( c, numvalues * size * sizeof( float ));

	for( i = 0; i < numkeys; i++ )
	{
		cgltf_accessor_read_float( sampler->input, i, AT( float, times ) + i, 1 );
		AT( float, times )[i] -= from->start;
	}

	for( i = 0; i < numvalues; i++ )
	{
		const qboolean	tangent = cubic && ( i % 3 ) != 1;
		float		in[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
		float		*out = AT( float, values ) + i * size;

		cgltf_accessor_read_float( sampler->output, i, in, size );
		if( rotation )
		{
			Skel_Rotation( in, out );
			if( root ) Skel_QuatMul( turn, out, out );
		}
		else
		{
			Skel_Position( in, out );
			if( root )
			{
				vec3_t	local;

				VectorCopy( out, local );
				if( tangent ) Matrix3x4_VectorRotate( above, local, out );
				else Matrix3x4_VectorTransform( above, local, out );
			}
			else if( scale != 1.0f )
			{
				for( k = 0; k < 3; k++ )
					out[k] *= scale;
			}
		}
	}

	if( !rotation && from->source != c->sources )
	{
		const float	*node = channel->target_node->translation;
		vec3_t		local, rest;

		Skel_Position( node, local );
		if( root ) Matrix3x4_VectorTransform( above, local, rest );
		else VectorScale( local, scale, rest );
		if( !Skel_FitPositions( &c->joints[joint], rest, AT( float, values ), numvalues, cubic ))
			return true;
	}

	AT( skel_track_t, track )->numkeys = numkeys;
	AT( skel_track_t, track )->timeindex = times;
	AT( skel_track_t, track )->valueindex = values;
	AT( skel_track_t, track )->interp = cubic ? SKEL_CUBIC : ( sampler->interpolation == cgltf_interpolation_type_step ? SKEL_STEP : SKEL_LINEAR );
	return true;
}

static int Skel_Activity( const skel_compiler_t *c, const json_t *json, int token )
{
	char	name[64];
	int	i;

	if( token < 0 ) return 0;
	if( !Json_Text( json, token, name, sizeof( name )))
		return (int)Json_Number( json, token, 0.0f );
	for( i = 0; i < (int)ARRAYSIZE( skel_activities ); i++ )
	{
		if( !Q_strnicmp( name, "ACT_", 4 ) && !Q_stricmp( name + 4, skel_activities[i] ))
			return i;
	}
	Con_Printf( S_WARN "%s: unknown activity \"%s\"\n", c->name, name );
	return 0;
}

// ignores what tools put before the names: "mixamorig:Hips" is "Hips"
static const char *Skel_PlainName( const char *name )
{
	const char	*colon = Q_strrchr( name, ':' );

	return colon ? colon + 1 : name;
}

static int Skel_JointForChannel( const skel_compiler_t *c, const skel_anim_t *from, const cgltf_node *node )
{
	int	i;

	if( from->source == c->sources )
		return Skel_JointForNode( c, node );
	if( !node || !node->name ) return -1;
	i = Skel_FindJoint( c, node->name );
	if( i >= 0 ) return i;
	for( i = 0; i < c->numjoints; i++ )
	{
		if( !Q_stricmp( Skel_PlainName( c->joints[i].name ), Skel_PlainName( node->name )))
			return i;
	}
	return -1;
}

// A walk that leaves the spot belongs to the game, which moves the entity itself. Returns the speed taken out.
static float Skel_KeepInPlace( skel_compiler_t *c, int tracks, float duration )
{
	int	joint, i, k;

	for( joint = 0; joint < c->numjoints; joint++ )
	{
		const skel_track_t	*track = AT( skel_track_t, tracks ) + joint * 2;
		const qboolean	cubic = track->interp == SKEL_CUBIC;
		const int		parent = c->joints[joint].parent;
		const float	*times;
		float		*values;
		vec3_t		travel, world;

		if( track->numkeys < 2 ) continue;
		times = AT( float, track->timeindex );
		values = AT( float, track->valueindex );
		k = cubic ? 3 : 1;
		VectorSubtract( values + ((( track->numkeys - 1 ) * k ) + ( cubic ? 1 : 0 )) * 3, values + ( cubic ? 3 : 0 ), travel );
		if( parent < 0 ) VectorCopy( travel, world );
		else Matrix3x4_VectorRotate( c->joints[parent].bind, travel, world );
		world[2] = 0.0f;
		if( VectorLength( world ) < 4.0f ) continue;
		if( parent < 0 ) VectorCopy( world, travel );
		else Matrix3x4_VectorRotate( c->joints[parent].poseToBone, world, travel );

		for( i = 0; i < track->numkeys; i++ )
		{
			const float	done = ( times[i] - times[0] ) / Q_max( times[track->numkeys - 1] - times[0], 0.001f );
			float		*value = values + ( i * k + ( cubic ? 1 : 0 )) * 3;
			int		axis;

			for( axis = 0; axis < 3; axis++ )
			{
				value[axis] -= travel[axis] * done;
				if( !cubic ) continue;
				value[axis - 3] -= travel[axis] / duration;
				value[axis + 3] -= travel[axis] / duration;
			}
		}
		return VectorLength( world ) / duration;
	}
	return 0.0f;
}

static int Skel_CompareEvents( const void *a, const void *b )
{
	return ((const mstudioevent_t *)a)->frame - ((const mstudioevent_t *)b)->frame;
}

static int Skel_FindClip( const skel_compiler_t *c, const char *name )
{
	int	i;

	for( i = 0; i < c->numanims; i++ )
	{
		if( !Q_stricmp( c->anims[i].name, name ))
			return i;
	}
	return -1;
}

static const cgltf_animation *Skel_FindAnimation( const cgltf_data *gltf, const char *name )
{
	size_t	i;

	for( i = 0; i < gltf->animations_count; i++ )
	{
		if( gltf->animations[i].name && !Q_strcmp( gltf->animations[i].name, name ))
			return &gltf->animations[i];
	}
	return NULL;
}

static float Skel_FirstKey( const cgltf_animation *anim )
{
	float	first = 1000000.0f, time;
	size_t	i;

	for( i = 0; i < anim->channels_count; i++ )
	{
		if( anim->channels[i].sampler->input->count && cgltf_accessor_read_float( anim->channels[i].sampler->input, 0, &time, 1 ))
			first = Q_min( first, time );
	}
	return anim->channels_count ? first : 0.0f;
}

static const char *const skel_animationkeys[] =
{
	"name", "skip", "in_place", "activity", "weight", "loop", "speed", "duration", "fps", "fade_in", "fade_out", "snap", "events", "mask",
	"additive", "blend", NULL
};

static const char *const skel_modelkeys[] =
{
	"scale", "turn", "offset", "animations", "animations_from", "eye", "hull", "bounds", "hitboxes", "attachments", "controllers",
	"masks", "springs", "bodygroups", "skins", "gore", NULL
};

// Which animations the model has and what the settings say about each. The model's own come first and win
// over one of the same name from another file.
static qboolean Skel_CollectAnimations( skel_compiler_t *c )
{
	size_t	total = 1, n;
	int	s, i;

	for( s = 0; s < c->numsources; s++ )
		total += c->sources[s].gltf->animations_count;
	c->anims = Z_Calloc( total * sizeof( *c->anims ));

	for( s = 0; s < c->numsources; s++ )
	{
		const skel_source_t	*source = &c->sources[s];
		const json_t	*side = &source->side;
		const int		list = Json_Get( side, 0, "animations" );
		int		token = list + 1;

		for( i = 0; Json_IsObject( side, list ) && i < side->tokens[list].size; i++ )
		{
			char	name[128];
			qboolean	found;

			Json_Text( side, token, name, sizeof( name ));
			found = Skel_FindAnimation( source->gltf, name ) != NULL;
			// the model's settings may also change a borrowed one
			for( n = 1; s == 0 && !found && n < (size_t)c->numsources; n++ )
				found = Skel_FindAnimation( c->sources[n].gltf, name ) != NULL;
			if( !found )
				Con_Printf( S_WARN "%s: settings for the animation \"%s\", which does not exist\n", source->settings, name );
			Json_CheckKeys( source->settings, side, token + 1, skel_animationkeys, name );
			token = Json_Skip( side, token + 1 );
		}

		for( n = 0; n < source->gltf->animations_count; n++ )
		{
			const cgltf_animation	*anim = &source->gltf->animations[n];
			skel_anim_t	*out = &c->anims[c->numanims];
			json_t		extras;

			memset( out, 0, sizeof( *out ));
			out->source = source;
			out->anim = anim;
			out->start = Skel_FirstKey( anim );
			if( anim->name ) Q_strncpy( out->name, anim->name, sizeof( out->name ));
			else Q_snprintf( out->name, sizeof( out->name ), "sequence%02d", (int)n );

			Json_Parse( &extras, anim->extras.data );
			Json_Merge( &out->json, side, Json_Get( side, list, anim->name ? anim->name : out->name ), &extras, 0 );
			Json_Free( &extras );
			if( s > 0 )
			{
				const json_t	*own = &c->sources[0].side;
				json_t		merged = { 0 };

				Json_Merge( &merged, own, Json_Get( own, Json_Get( own, 0, "animations" ), anim->name ? anim->name : out->name ), &out->json, 0 );
				Json_Free( &out->json );
				out->json = merged;
			}
			if( Json_Get( &out->json, 0, "name" ) >= 0 )
				Json_String( &out->json, 0, "name", out->name, sizeof( out->name ));

			if( Json_Float( &out->json, 0, "skip", 0.0f ) != 0.0f || ( s > 0 && Skel_FindClip( c, out->name ) >= 0 ))
			{
				Json_Free( &out->json );
				continue;
			}
			c->numanims++;
		}
	}

	if( !c->numanims )
	{
		memset( c->anims, 0, sizeof( *c->anims ));
		c->anims->source = c->sources;
		Q_strncpy( c->anims->name, "sequence00", sizeof( c->anims->name ));
		c->numanims = 1;
	}
	return true;
}

static void Skel_WriteBlendGrid( skel_compiler_t *c, const json_t *json, int blend, int index )
{
	const int	list = Json_Get( json, blend, "clips" );
	const int	nested = Json_Count( json, Json_Item( json, list, 0 ));
	const int	rows = nested ? Json_Count( json, list ) : 1;
	const int	columns = nested ? nested : Json_Count( json, list );
	const int	param = bound( 0, (int)Json_Float( json, blend, "param", 0.0f ), 1 );
	int	grid, i;
	mstudioseqdesc_t	*desc;
	skel_sequence_t	*seq;

	if( columns < 2 || rows * columns > SKEL_MAX_BLENDS )
	{
		grid = Skel_Alloc( c, sizeof( int32_t ));
		*AT( int32_t, grid ) = index;
		seq = AT( skel_sequence_t, SKEL->sequenceindex ) + index;
		seq->columns = seq->rows = 1;
		seq->clipindex = grid;
		AT( mstudioseqdesc_t, HDR->seqindex )[index].numblends = 1;
		return;
	}

	grid = Skel_Alloc( c, rows * columns * sizeof( int32_t ));
	for( i = 0; i < rows * columns; i++ )
	{
		const int	line = nested ? Json_Item( json, list, i / columns ) : list;
		char	name[64];
		int	clip = -1;

		if( Json_Text( json, Json_Item( json, line, i % columns ), name, sizeof( name )))
			clip = Skel_FindClip( c, name );
		if( clip < 0 )
			Con_Printf( S_WARN "%s: blend of \"%s\" has an unknown clip\n", c->name, c->anims[index].name );
		AT( int32_t, grid )[i] = clip < 0 ? index : clip;
	}

	desc = AT( mstudioseqdesc_t, HDR->seqindex ) + index;
	desc->numblends = rows * columns;
	for( i = 0; i < 2; i++ )
	{
		const int	start = Json_Get( json, blend, "start" ), end = Json_Get( json, blend, "end" );

		// a grid has a [column, row] pair of ranges, a line one range
		if( !nested && i != param ) continue;
		desc->blendtype[i] = STUDIO_ZR;
		desc->blendstart[i] = Json_Number( json, nested ? Json_Item( json, start, i ) : start, 0.0f );
		desc->blendend[i] = Json_Number( json, nested ? Json_Item( json, end, i ) : end, 1.0f );
	}

	seq = AT( skel_sequence_t, SKEL->sequenceindex ) + index;
	seq->clipindex = grid;
	// a single line can follow either blending value
	seq->columns = ( param && !nested ) ? rows : columns;
	seq->rows = ( param && !nested ) ? columns : rows;
}

static qboolean Skel_ChangesSize( const cgltf_animation_channel *channel )
{
	const cgltf_accessor	*values = channel->sampler->output;
	const float		*rest = channel->target_node->scale;
	size_t			i;

	if( channel->sampler->interpolation == cgltf_interpolation_type_cubic_spline )
		return false;
	for( i = 0; i < values->count; i++ )
	{
		vec3_t	value;

		cgltf_accessor_read_float( values, i, value, 3 );
		if( Skel_VectorDistance( value, rest ) > 0.02f * VectorLength( rest )) return true;
	}
	return false;
}

static qboolean Skel_WriteAnimations( skel_compiler_t *c )
{
	int	count, sequences, extra, clips, zero, i;
	size_t	n;

	if( !Skel_CollectAnimations( c )) return false;
	count = c->numanims;
	if( count > MAXSTUDIOSEQUENCES )
		return Skel_Error( c, "more than %d animations", MAXSTUDIOSEQUENCES );

	HDR->numseqgroups = 1;
	i = Skel_Alloc( c, sizeof( mstudioseqgroup_t ));
	HDR->seqgroupindex = i;
	Q_strncpy( AT( mstudioseqgroup_t, i )->label, "default", 32 );

	sequences = Skel_Alloc( c, count * sizeof( mstudioseqdesc_t ));
	extra = Skel_Alloc( c, count * sizeof( skel_sequence_t ));
	clips = Skel_Alloc( c, count * sizeof( skel_clip_t ));
	// legacy animation readers find empty tracks here, which is the bind pose
	zero = Skel_Alloc( c, c->numjoints * sizeof( mstudioanim_t ));

	HDR->numseq = count;
	HDR->seqindex = sequences;
	SKEL->sequenceindex = extra;
	SKEL->numclips = count;
	SKEL->clipindex = clips;

	for( i = 0; i < count; i++ )
	{
		const skel_anim_t	*from = &c->anims[i];
		const cgltf_animation	*anim = from->anim;
		mstudioseqdesc_t	*desc;
		skel_sequence_t	*seq;
		const json_t	json = from->json;	// freed with the others
		int		tracks, events, numevents, k, matched = 0;
		float		duration = 0.0f, fps, speed, travel = 0.0f;
		char		mask[MAXSTUDIONAME];
		qboolean		resized = false;
		qboolean		additive;

		tracks = Skel_Alloc( c, c->numjoints * 2 * sizeof( skel_track_t ));
		AT( skel_clip_t, clips )[i].trackindex = tracks;

		for( n = 0; anim && n < anim->channels_count; n++ )
		{
			const cgltf_animation_channel	*channel = &anim->channels[n];
			const cgltf_accessor	*input = channel->sampler->input;
			const int			joint = Skel_JointForChannel( c, from, channel->target_node );
			float			last = 0.0f;

			if( input->count ) cgltf_accessor_read_float( input, input->count - 1, &last, 1 );
			duration = Q_max( duration, last - from->start );

			if( joint >= 0 ) matched++;
			if( joint >= 0 && channel->target_path == cgltf_animation_path_type_scale )
				resized |= Skel_ChangesSize( channel );
			if( joint < 0 || ( channel->target_path != cgltf_animation_path_type_rotation && channel->target_path != cgltf_animation_path_type_translation ))
				continue; // scale and morph channels have no place in a rigid skeleton
			if( !Skel_WriteTrack( c, from, tracks + ( joint * 2 + ( channel->target_path == cgltf_animation_path_type_rotation )) * sizeof( skel_track_t ), channel, joint ))
				return false;
		}

		if( anim && anim->channels_count && !matched )
			Con_Printf( S_WARN "%s: animation \"%s\" of %s moves none of the joints\n", c->name, from->name, from->source->name );
		if( resized )
			Con_Printf( S_WARN "%s: animation \"%s\" changes the size of joints, which is ignored\n", c->name, from->name );
		duration = Q_max( Json_Float( &json, 0, "duration", duration ), 0.01f );
		fps = Q_max( Json_Float( &json, 0, "fps", 30.0f ), 1.0f );
		if( Json_Float( &json, 0, "in_place", 0.0f ) != 0.0f )
			travel = Skel_KeepInPlace( c, tracks, duration );
		speed = Json_Float( &json, 0, "speed", travel );
		additive = Json_Float( &json, 0, "additive", 0.0f ) != 0.0f;

		numevents = Json_Count( &json, Json_Get( &json, 0, "events" ));
		events = Skel_Alloc( c, numevents * sizeof( mstudioevent_t ));

		Q_strncpy( AT( skel_clip_t, clips )[i].name, from->name, MAXSTUDIONAME );
		AT( skel_clip_t, clips )[i].duration = duration;
		if( additive ) AT( skel_clip_t, clips )[i].flags = SKEL_ADDITIVE;

		desc = AT( mstudioseqdesc_t, sequences ) + i;
		Q_strncpy( desc->label, AT( skel_clip_t, clips )[i].name, sizeof( desc->label ));
		desc->numframes = Q_max( (int)( duration * fps + 0.5f ), 1 ) + 1;
		desc->fps = ( desc->numframes - 1 ) / duration;	// exact length whatever the rounding
		desc->animindex = zero;
		desc->activity = Skel_Activity( c, &json, Json_Get( &json, 0, "activity" ));
		desc->actweight = desc->activity ? Q_max( (int)Json_Float( &json, 0, "weight", 1.0f ), 1 ) : 0;
		desc->linearmovement[0] = speed * duration;
		if( Json_Float( &json, 0, "loop", 0.0f ) != 0.0f ) SetBits( desc->flags, STUDIO_LOOPING );
		if( Json_Float( &json, 0, "snap", 0.0f ) != 0.0f ) SetBits( desc->flags, STUDIO_SNAP );

		desc->numevents = numevents;
		desc->eventindex = events;
		for( k = 0; k < numevents; k++ )
		{
			const int		token = Json_Item( &json, Json_Get( &json, 0, "events" ), k );
			mstudioevent_t	*event = AT( mstudioevent_t, events ) + k;

			event->frame = (int)( Json_Float( &json, token, "time", 0.0f ) * desc->fps + 0.5f );
			event->frame = bound( 0, event->frame, desc->numframes - 1 );
			event->event = (int)Json_Float( &json, token, "event", 0.0f );
			Json_String( &json, token, "options", event->options, sizeof( event->options ));
		}
		if( numevents > 1 ) qsort( AT( mstudioevent_t, events ), numevents, sizeof( mstudioevent_t ), Skel_CompareEvents );

		seq = AT( skel_sequence_t, extra ) + i;
		seq->flags = additive ? SKEL_ADDITIVE : 0;
		seq->fadein = Q_max( Json_Float( &json, 0, "fade_in", 0.2f ), 0.0f );
		seq->fadeout = Q_max( Json_Float( &json, 0, "fade_out", 0.2f ), 0.0f );
		seq->mask = SKEL->nummasks > 0 ? 0 : -1;
		if( Json_String( &json, 0, "mask", mask, sizeof( mask )))
		{
			seq->mask = -1;
			for( k = 0; k < SKEL->nummasks; k++ )
				if( !Q_stricmp( AT( skel_mask_t, SKEL->maskindex )[k].name, mask )) seq->mask = k;
		}

		Skel_WriteBlendGrid( c, &json, Json_Get( &json, 0, "blend" ), i );
	}
	return true;
}

/*
------------------------------------------------------------------------------
	metadata
------------------------------------------------------------------------------
*/
static qboolean Skel_WriteControllers( skel_compiler_t *c )
{
	const int	list = Json_Get( &c->json, c->root, "controllers" );
	const int	count = Json_Count( &c->json, list );
	int	controls, extra, i, j, out = 0;

	if( count > MAXSTUDIOCONTROLLERS )
		return Skel_Error( c, "more than %d controllers", MAXSTUDIOCONTROLLERS );

	controls = Skel_Alloc( c, count * sizeof( mstudiobonecontroller_t ));
	extra = Skel_Alloc( c, count * sizeof( skel_controller_t ));

	for( i = 0; i < count; i++ )
	{
		const int			token = Json_Item( &c->json, list, i );
		const int			joint = Skel_JointKey( c, token, "joint" );
		mstudiobonecontroller_t	*control = AT( mstudiobonecontroller_t, controls ) + out;
		skel_controller_t		*more = AT( skel_controller_t, extra ) + out;
		vec3_t			axis = { 0.0f, 0.0f, 1.0f };
		int			major = 0;

		if( joint < 0 ) continue;
		Json_Vector( &c->json, Json_Get( &c->json, token, "axis" ), axis );
		VectorNormalize( axis );
		Json_String( &c->json, token, "name", more->name, sizeof( more->name ));

		// model axes at the bind pose, turned into the frame the joint rotates in
		if( c->joints[joint].parent < 0 ) VectorCopy( axis, more->axis );
		else Matrix3x4_VectorRotate( c->joints[c->joints[joint].parent].poseToBone, axis, more->axis );

		// game code picks the angle to track by the axis type
		for( j = 1; j < 3; j++ )
			if( fabsf( axis[j] ) > fabsf( axis[major] )) major = j;

		control->bone = joint;
		control->type = (int)Json_Float( &c->json, token, "move", 0.0f ) ? ( STUDIO_X << major ) : ( STUDIO_XR << major );
		control->start = Json_Float( &c->json, token, "start", 0.0f );
		control->end = Json_Float( &c->json, token, "end", 0.0f );
		control->index = (int)Json_Float( &c->json, token, "index", (float)out );
		if( control->start + 359.0f <= control->end ) SetBits( control->type, STUDIO_RLOOP );
		out++;
	}
	HDR->numbonecontrollers = out;
	HDR->bonecontrollerindex = controls;
	SKEL->controllerindex = extra;
	return true;
}

// the body part a joint name speaks of, or that of the joint above it
static int Skel_GuessHitgroup( const skel_compiler_t *c, int joint )
{
	static const struct { const char *word; int group; } words[] =
	{
		{ "head", 1 }, { "neck", 1 }, { "jaw", 1 }, { "skull", 1 },
		{ "forearm", 4 }, { "shoulder", 4 }, { "clavicle", 4 }, { "arm", 4 }, { "hand", 4 }, { "wrist", 4 }, { "finger", 4 }, { "thumb", 4 }, { "elbow", 4 },
		{ "thigh", 6 }, { "leg", 6 }, { "calf", 6 }, { "shin", 6 }, { "knee", 6 }, { "foot", 6 }, { "toe", 6 }, { "ankle", 6 },
		{ "hip", 3 }, { "pelvis", 3 }, { "belly", 3 }, { "stomach", 3 }, { "abdomen", 3 },
		{ "chest", 2 }, { "spine", 2 }, { "torso", 2 }, { "rib", 2 },
	};
	int	i;

	for( ; joint >= 0; joint = c->joints[joint].parent )
	{
		const char	*name = Skel_PlainName( c->joints[joint].name );
		const int		length = Q_strlen( name );
		qboolean		right;

		for( i = 0; i < (int)ARRAYSIZE( words ) && !Q_stristr( name, words[i].word ); i++ );
		if( i == (int)ARRAYSIZE( words ) || Q_stristr( name, "armature" )) continue;
		if( words[i].group < 4 ) return words[i].group;

		right = Q_stristr( name, "right" ) != NULL;
		if( !right && length > 2 && !Q_stristr( name, "left" ))
		{
			const char	last = name[length - 1], first = name[0];

			right = (( last == 'R' || last == 'r' ) && ( name[length - 2] == '.' || name[length - 2] == '_' || name[length - 2] == ' ' ))
				|| (( first == 'R' || first == 'r' ) && ( name[1] == '_' || name[1] == ' ' )) || Q_stristr( name, " R " ) || Q_stristr( name, "_R_" );
		}
		return words[i].group + ( right ? 1 : 0 );
	}
	return 0;
}

static qboolean Skel_WriteHitboxes( skel_compiler_t *c )
{
	const int	list = Json_Get( &c->json, c->root, "hitboxes" );
	const int	count = Json_Count( &c->json, list );
	int	boxes, i, out = 0;

	if( count > MAXSTUDIOBONES )
		return Skel_Error( c, "more than %d hitboxes", MAXSTUDIOBONES );

	boxes = Skel_Alloc( c, Q_max( count, c->numjoints ) * sizeof( mstudiobbox_t ));
	for( i = 0; i < count; i++ )
	{
		const int		token = Json_Item( &c->json, list, i );
		mstudiobbox_t	*box = AT( mstudiobbox_t, boxes ) + out;

		box->bone = Skel_JointKey( c, token, "joint" );
		if( box->bone < 0 || !Json_Vector( &c->json, Json_Get( &c->json, token, "min" ), box->bbmin ) || !Json_Vector( &c->json, Json_Get( &c->json, token, "max" ), box->bbmax ))
			continue;
		box->group = (int)Json_Float( &c->json, token, "group", 0.0f );
		out++;
	}

	// a model without metadata can still be shot: fit a box to each joint's vertices
	for( i = 0; !count && i < c->numjoints; i++ )
	{
		mstudiobbox_t	*box = AT( mstudiobbox_t, boxes ) + out;

		if( !c->joints[i].used ) continue;
		box->bone = i;
		box->group = Skel_GuessHitgroup( c, i );
		VectorCopy( c->joints[i].mins, box->bbmin );
		VectorCopy( c->joints[i].maxs, box->bbmax );
		out++;
	}
	HDR->numhitboxes = out;
	HDR->hitboxindex = boxes;
	return true;
}

static void Skel_WriteAttachments( skel_compiler_t *c )
{
	const int	list = Json_Get( &c->json, c->root, "attachments" );
	const int	count = Q_min( Json_Count( &c->json, list ), MAXSTUDIOATTACHMENTS );
	const int	attachments = Skel_Alloc( c, count * sizeof( mstudioattachment_t ));
	int	i, out = 0;

	for( i = 0; i < count; i++ )
	{
		const int		token = Json_Item( &c->json, list, i );
		mstudioattachment_t	*attachment = AT( mstudioattachment_t, attachments ) + out;

		attachment->bone = Skel_JointKey( c, token, "joint" );
		if( attachment->bone < 0 ) continue;
		Json_String( &c->json, token, "name", attachment->unused, MAXSTUDIONAME );
		Json_Vector( &c->json, Json_Get( &c->json, token, "position" ), attachment->org );
		out++;
	}
	HDR->numattachments = out;
	HDR->attachmentindex = attachments;
}

static void Skel_WriteMasks( skel_compiler_t *c )
{
	const int	list = Json_Get( &c->json, c->root, "masks" );
	const int	count = ( list >= 0 && c->json.tokens[list].type == JSMN_OBJECT ) ? c->json.tokens[list].size : 0;
	const int	masks = Skel_Alloc( c, count * sizeof( skel_mask_t ));
	int	i, j, token = list + 1;

	for( i = 0; i < count; i++ )
	{
		skel_mask_t	*mask = AT( skel_mask_t, masks ) + i;
		const int		joints = token + 1;

		Json_Text( &c->json, token, mask->name, sizeof( mask->name ));
		for( j = 0; j < Json_Count( &c->json, joints ); j++ )
		{
			char	name[MAXSTUDIONAME];
			int	joint = -1;

			if( Json_Text( &c->json, Json_Item( &c->json, joints, j ), name, sizeof( name )))
				joint = Skel_FindJoint( c, name );
			if( joint >= 0 ) mask->weight[joint] = 255;
		}
		for( j = 0; j < c->numjoints; j++ )
		{
			// the listed joints bring everything below them
			if( c->joints[j].parent >= 0 && mask->weight[c->joints[j].parent] )
				mask->weight[j] = 255;
		}
		token = Json_Skip( &c->json, joints );
	}
	SKEL->nummasks = count;
	SKEL->maskindex = masks;
}

static void Skel_WriteSprings( skel_compiler_t *c )
{
	const int	list = Json_Get( &c->json, c->root, "springs" );
	const int	count = Q_min( Json_Count( &c->json, list ), SKEL_MAX_SPRINGS );
	const int	springs = Skel_Alloc( c, count * sizeof( skel_spring_t ));
	int	i, out = 0;

	for( i = 0; i < count; i++ )
	{
		const int		token = Json_Item( &c->json, list, i );
		skel_spring_t	*spring = AT( skel_spring_t, springs ) + out;

		spring->bone = Skel_JointKey( c, token, "joint" );
		if( spring->bone < 0 ) continue;
		if( !Json_Vector( &c->json, Json_Get( &c->json, token, "tip" ), spring->tip ))
			VectorSet( spring->tip, Json_Float( &c->json, token, "length", 8.0f ), 0.0f, 0.0f );
		spring->stiffness = Json_Float( &c->json, token, "stiffness", 60.0f );
		spring->damping = Json_Float( &c->json, token, "damping", 5.0f );
		spring->gravity = Json_Float( &c->json, token, "gravity", 0.0f );
		spring->limit = DEG2RAD( Json_Float( &c->json, token, "limit", 30.0f ));
		out++;
	}
	SKEL->numsprings = out;
	SKEL->springindex = springs;
}

static void Skel_WriteGore( skel_compiler_t *c )
{
	const int	gore = Json_Get( &c->json, c->root, "gore" );
	const int	list = Json_Get( &c->json, gore, "parts" );
	const int	count = Json_Count( &c->json, list );
	const int	parts = Skel_Alloc( c, count * sizeof( skel_part_t ));
	int	i, j, out = 0;

	Json_String( &c->json, gore, "parts_model", SKEL->partsmodel, sizeof( SKEL->partsmodel ));
	for( i = 0; i < count; i++ )
	{
		const int		token = Json_Item( &c->json, list, i );
		skel_part_t	*part = AT( skel_part_t, parts ) + out;

		Json_String( &c->json, token, "bodygroup", part->bodygroup, sizeof( part->bodygroup ));
		part->bodypart = -1;
		for( j = 0; j < HDR->numbodyparts; j++ )
			if( !Q_strcmp( AT( mstudiobodyparts_t, HDR->bodypartindex )[j].name, part->bodygroup )) part->bodypart = j;
		part->hitgroup = (int)Json_Float( &c->json, token, "hitgroup", 0.0f );
		part->bone = Skel_JointKey( c, token, "joint" );
		part->stumpbone = Skel_JointKey( c, token, "stump_joint" );
		Json_Vector( &c->json, Json_Get( &c->json, token, "point" ), part->point );
		Json_Vector( &c->json, Json_Get( &c->json, token, "normal" ), part->normal );
		if( part->bodypart < 0 || part->bone < 0 || part->stumpbone < 0 )
		{
			memset( part, 0, sizeof( *part ));
			continue;
		}
		out++;
	}
	SKEL->numparts = out;
	SKEL->partindex = parts;
}

// what a sequence can cover, from its joints and the vertices around them
static void Skel_SequenceBounds( const skel_compiler_t *c, int sequence, vec3_t mins, vec3_t maxs )
{
	static float	pos[MAXSTUDIOBONES][3];
	static vec4_t	q[MAXSTUDIOBONES];
	static matrix3x4	world[MAXSTUDIOBONES];
	const mstudioseqdesc_t	*desc = SKEL_DATA( c->data, mstudioseqdesc_t, HDR->seqindex ) + sequence;
	const float	blend[2] = { 0.5f, 0.5f };
	const int		steps = bound( 1, desc->numframes / 4, 16 );
	int		step, i, k;

	ClearBounds( mins, maxs );
	for( step = 0; step <= steps; step++ )
	{
		Skel_SampleSequence( HDR, sequence, (float)step * ( desc->numframes - 1 ) / steps, blend, pos, q );
		for( i = 0; i < c->numjoints; i++ )
		{
			const skel_joint_t	*joint = &c->joints[i];
			matrix3x4		local;

			Matrix3x4_FromOriginQuat( local, q[i], pos[i] );
			if( joint->parent < 0 ) Matrix3x4_Copy( world[i], local );
			else Matrix3x4_ConcatTransforms( world[i], world[joint->parent], local );

			for( k = 0; joint->used && k < 8; k++ )
			{
				vec3_t	corner, point;

				corner[0] = ( k & 1 ) ? joint->mins[0] : joint->maxs[0];
				corner[1] = ( k & 2 ) ? joint->mins[1] : joint->maxs[1];
				corner[2] = ( k & 4 ) ? joint->mins[2] : joint->maxs[2];
				Matrix3x4_VectorTransform( world[i], corner, point );
				AddPointToBounds( point, mins, maxs );
			}
		}
	}
	if( mins[0] > maxs[0] )
	{
		VectorClear( mins );
		VectorClear( maxs );
	}
}

static void Skel_AddFile( skel_compiler_t *c, const char *path )
{
	skel_file_t	*file = &c->files.file[c->files.count];

	if( c->files.count == ARRAYSIZE( c->files.file )) return;
	Q_strncpy( file->path, path, sizeof( file->path ));
	file->time = FS_FileTime( path, false );
	c->files.count++;
}

// parses a .glb and the settings beside it
static qboolean Skel_LoadSource( skel_compiler_t *c, const char *name, const void *buffer, size_t length )
{
	skel_source_t	*source = &c->sources[c->numsources];
	cgltf_options	options;
	char		path[MAX_QPATH + 16];
	const char	*start, *after, *wrong;
	char		*text;

	memset( &options, 0, sizeof( options ));
	options.type = cgltf_file_type_glb;
	Q_strncpy( source->name, name, sizeof( source->name ));
	Skel_AddFile( c, name );

	Q_strncpy( path, name, sizeof( path ));
	COM_StripExtension( path );
	Q_strncat( path, SKEL_SETTINGS, sizeof( path ));
	Skel_AddFile( c, path );
	Q_strncpy( source->settings, path, sizeof( source->settings ));

	if( !buffer )
	{
		fs_offset_t	size;

		buffer = source->buffer = FS_LoadFile( name, &size, false );
		length = size;
		if( !buffer ) return Skel_Error( c, "takes animations from %s, which does not exist", name );
	}
	c->numsources++;

	if( cgltf_parse( &options, buffer, length, &source->gltf ) != cgltf_result_success )
		return Skel_Error( c, c->numsources > 1 ? "%s is not a valid binary glTF file" : "not a valid binary glTF file", name );
	if( cgltf_load_buffers( &options, source->gltf, NULL ) != cgltf_result_success || cgltf_validate( source->gltf ) != cgltf_result_success )
		return Skel_Error( c, c->numsources > 1 ? "the glTF data of %s is damaged or not embedded" : "the glTF data is damaged or not embedded", name );

	text = (char *)FS_LoadFile( path, NULL, false );
	if( !text ) return true;
	start = after = !Q_strncmp( text, "\xEF\xBB\xBF", 3 ) ? text + 3 : text;
	wrong = Json_CheckValue( &after, 0 );
	if( !wrong && *Json_Space( after )) wrong = Json_Space( after );
	if( wrong || !Json_Parse( &source->side, start ) || !Json_IsObject( &source->side, 0 ))
	{
		const int	line = wrong ? Json_Line( start, (unsigned int)( wrong - start )) : 1;

		Json_Free( &source->side );
		Mem_Free( text );
		Con_Printf( S_ERROR "%s: line %d: not valid JSON, look for a missing or extra comma, quote or bracket there or just before\n", path, line );
		return !c->strict;
	}
	source->side.owned = text;
	Json_CheckKeys( path, &source->side, 0, skel_modelkeys, "" );
	return true;
}

// The file beside the model comes first, then what the exporter wrote into the .glb
static qboolean Skel_LoadSettings( skel_compiler_t *c )
{
	const cgltf_scene	*scene = c->gltf->scene ? c->gltf->scene : c->gltf->scenes;
	json_t		embedded;
	vec3_t		offset = { 0.0f, 0.0f, 0.0f };
	float		turn;
	int		list, i, j;

	Json_Parse( &embedded, scene ? scene->extras.data : NULL );
	Json_Merge( &c->json, &c->sources[0].side, 0, &embedded, Json_Get( &embedded, 0, "hunger_model" ));
	Json_Free( &embedded );
	c->root = 0;

	c->scale = Json_Float( &c->json, c->root, "scale", 1.0f );
	if( c->scale <= 0.0f ) c->scale = 1.0f;
	turn = Json_Float( &c->json, c->root, "turn", 0.0f );
	Json_Vector( &c->json, Json_Get( &c->json, c->root, "offset" ), offset );
	c->placed = c->scale != 1.0f || turn != 0.0f || !VectorIsNull( offset );
	Matrix3x4_LoadIdentity( c->place );
	c->place[0][0] = c->place[1][1] = cosf( DEG2RAD( turn )) * c->scale;
	c->place[1][0] = sinf( DEG2RAD( turn )) * c->scale;
	c->place[0][1] = -c->place[1][0];
	c->place[2][2] = c->scale;
	for( j = 0; j < 3; j++ )
		c->place[j][3] = offset[j];

	list = Json_Get( &c->json, c->root, "animations_from" );
	for( i = 0; i < Json_Count( &c->json, list ); i++ )
	{
		char	name[MAX_QPATH], path[MAX_QPATH + 16];

		if( !Json_Text( &c->json, Json_Item( &c->json, list, i ), name, sizeof( name ))) continue;
		if( c->numsources == SKEL_MAX_SOURCES )
			return Skel_Error( c, "takes animations from more than %d files", SKEL_MAX_SOURCES - 1 );
		// a bare name is a file in the same folder
		path[0] = 0;
		if( !Q_strchr( name, '/' ))
		{
			COM_ExtractFilePath( c->name, path );
			if( path[0] ) Q_strncat( path, "/", sizeof( path ));
		}
		Q_strncat( path, name, sizeof( path ));
		if( !Skel_LoadSource( c, path, NULL, 0 )) return false;
	}
	return true;
}

static qboolean Skel_Compile( skel_compiler_t *c )
{
	int		i, hull;

	if( !Skel_LoadSettings( c )) return false;

	Skel_Alloc( c, sizeof( studiohdr_t ));
	i = Skel_Alloc( c, sizeof( skel_header_t ));
	HDR->ident = IDSTUDIOHEADER;
	HDR->version = STUDIO_VERSION;
	HDR->flags = STUDIO_HAS_BONEINFO|STUDIO_HAS_BONEWEIGHTS;
	HDR->studiohdr2index = i;
	Q_strncpy( HDR->name, c->name, sizeof( HDR->name ));
	SKEL->id = IDSKELHEADER;
	SKEL->version = SKEL_VERSION;

	if( !Skel_LoadJoints( c )) return false;
	Skel_WriteJoints( c );
	if( !Skel_WriteControllers( c )) return false;
	Skel_WriteMasks( c );
	Skel_WriteSprings( c );
	Skel_WriteAttachments( c );
	if( !Skel_WriteBodyparts( c )) return false;
	if( !Skel_WriteHitboxes( c )) return false;
	Skel_WriteGore( c );
	if( !Skel_WriteAnimations( c )) return false;
	Skel_WriteMaterials( c );
	HDR->length = c->size;

	for( i = 0; i < HDR->numseq; i++ )
	{
		mstudioseqdesc_t	*desc = AT( mstudioseqdesc_t, HDR->seqindex ) + i;

		Skel_SequenceBounds( c, i, desc->bbmin, desc->bbmax );
	}

	VectorCopy( AT( mstudioseqdesc_t, HDR->seqindex )->bbmin, HDR->bbmin );
	VectorCopy( AT( mstudioseqdesc_t, HDR->seqindex )->bbmax, HDR->bbmax );
	Json_Vector( &c->json, Json_Get( &c->json, c->root, "eye" ), HDR->eyeposition );
	hull = Json_Get( &c->json, c->root, "hull" );
	Json_Vector( &c->json, Json_Item( &c->json, hull, 0 ), HDR->min );
	Json_Vector( &c->json, Json_Item( &c->json, hull, 1 ), HDR->max );

	Skel_WriteImages( c );
	HDR->length = c->size;
	return true;
}

/*
=================
Skel_CompileModel

returns a studio header in host.mempool, or NULL. A strict one refuses broken settings.
files receives what the model depends on, also when it fails
=================
*/
static studiohdr_t *Skel_CompileModel( const char *name, const void *buffer, size_t length, qboolean strict, skel_files_t *files )
{
	skel_compiler_t	*c;
	studiohdr_t	*result = NULL;
	int		i;

	c = Mem_Calloc( host.mempool, sizeof( *c ));
	c->name = name;
	c->strict = strict;

	if( Skel_LoadSource( c, name, buffer, length ))
	{
		c->gltf = c->sources[0].gltf;
		if( Skel_Compile( c )) result = (studiohdr_t *)c->data;
	}

	if( files ) *files = c->files;
	if( !result && c->data ) Mem_Free( c->data );
	for( i = 0; i < c->numanims; i++ )
		Json_Free( &c->anims[i].json );
	if( c->anims ) Mem_Free( c->anims );
	for( i = 0; i < c->numsources; i++ )
	{
		Json_Free( &c->sources[i].side );
		if( c->sources[i].gltf ) cgltf_free( c->sources[i].gltf );
		if( c->sources[i].buffer ) Mem_Free( c->sources[i].buffer );
	}
	Json_Free( &c->json );
	Mem_Free( c );
	return result;
}

/*
==============================================================================

	LOADING AND RELOADING

A .glb may change while the game runs: the files each model was made from are
watched, and the model is compiled again when one of them is saved.

==============================================================================
*/
CVAR_DEFINE_AUTO( skel_watch, "1", FCVAR_ARCHIVE, "reload .glb models when their files change" );

#define SKEL_SETTLE		0.3	// seconds a file has to rest, it may still be written
#define SKEL_LOOK		0.02	// seconds between two files

typedef struct skel_watch_s
{
	struct skel_watch_s	*next;
	char		model[MAX_QPATH];
	skel_files_t	files;
	double		changed;		// 0: nothing to do
} skel_watch_t;

static skel_watch_t	*skel_watches;

static void Skel_Watch( const char *model, const skel_files_t *files )
{
	skel_watch_t	*watch;

	for( watch = skel_watches; watch && Q_stricmp( watch->model, model ); watch = watch->next );
	if( !watch )
	{
		watch = Z_Calloc( sizeof( *watch ));
		Q_strncpy( watch->model, model, sizeof( watch->model ));
		watch->next = skel_watches;
		skel_watches = watch;
	}
	watch->files = *files;
	watch->changed = 0.0;
}

// moves a compiled model into the memory of the model that uses it
static void Skel_Install( model_t *mod, studiohdr_t *phdr )
{
#if !XASH_DEDICATED
	if( !Host_IsDedicated( ))
		ref.dllFuncs.Mod_StudioLoadTextures( mod, phdr );
#endif

	// the encoded images are not needed any more
	phdr->length = phdr->texturedataindex;
	mod->cache.data = Mem_Malloc( mod->mempool, phdr->length );
	memcpy( mod->cache.data, phdr, phdr->length );
	Mem_Free( phdr );

	Mod_FinishStudioModel( mod );
	Con_Reportf( "%s: %d joints, %d clips, %d springs, %d bytes\n", mod->name, ((studiohdr_t *)mod->cache.data)->numbones,
		((studiohdr_t *)mod->cache.data)->numseq, Skel_FromStudio( mod->cache.data )->numsprings, ((studiohdr_t *)mod->cache.data)->length );
}

/*
=================
Mod_LoadSkelModel
=================
*/
void Mod_LoadSkelModel( model_t *mod, const void *buffer, size_t length, qboolean *loaded )
{
	skel_files_t	files;
	studiohdr_t	*phdr;

	if( loaded ) *loaded = false;
	mod->mempool = Mem_AllocPool( va( "^2%s^7", mod->name ));
	mod->type = mod_studio;

	phdr = Skel_CompileModel( mod->name, buffer, length, false, &files );
	if( !phdr ) return;

	Skel_Install( mod, phdr );
	Skel_Watch( mod->name, &files );
	if( loaded ) *loaded = true;
}

// entities keep playing the sequence of the same name
static void Skel_UpdateEntities( const model_t *mod, const studiohdr_t *old, const studiohdr_t *now )
{
	const mstudioseqdesc_t	*before = SKEL_DATA( old, mstudioseqdesc_t, old->seqindex );
	const mstudioseqdesc_t	*after = SKEL_DATA( now, mstudioseqdesc_t, now->seqindex );
	int	i, k;

	if( sv.state != ss_active ) return;
	for( i = 1; i < svgame.numEntities; i++ )
	{
		edict_t	*ent = EDICT_NUM( i );

		if( !SV_IsValidEdict( ent ) || SV_ModelHandle( ent->v.modelindex ) != mod )
			continue;
		for( k = now->numseq - 1; k > 0; k-- )
		{
			if( ent->v.sequence >= 0 && ent->v.sequence < old->numseq && !Q_stricmp( before[ent->v.sequence].label, after[k].label ))
				break;
		}
		ent->v.sequence = k;
		ent->v.gaitsequence = 0;
	}
	// the game remembers how long the sequence is and how fast it moves
	if( Cmd_Exists( "skel_reloaded" ))
		Cbuf_AddText( va( "skel_reloaded \"%s\"\n", mod->name ));
}

static qboolean Skel_Reload( model_t *mod )
{
	const double	start = Sys_DoubleTime();
	skel_files_t	files;
	studiohdr_t	*phdr, *old;
	fs_offset_t	length;
	byte		*buffer;

	buffer = FS_LoadFile( mod->name, &length, false );
	if( !buffer )
	{
		Con_Printf( S_ERROR "%s: no such file\n", mod->name );
		return false;
	}
	if( length < 20 || *(uint *)buffer != IDGLBHEADER )
	{
		Con_Printf( S_ERROR "%s is not a .glb file\n", mod->name );
		Mem_Free( buffer );
		return false;
	}

	phdr = Skel_CompileModel( mod->name, buffer, length, true, &files );
	Skel_Watch( mod->name, &files );
	if( !phdr )
	{
		Con_Printf( "%s: not reloaded, the game keeps the version it has\n", mod->name );
		Mem_Free( buffer );
		return false;
	}

	old = (studiohdr_t *)mod->cache.data;
#if !XASH_DEDICATED
	if( !Host_IsDedicated( ))
		ref.dllFuncs.Mod_ProcessRenderData( mod, false, NULL );
#endif
	// the old block stays in the model's pool until the model goes: something may still point into it
	Skel_Install( mod, phdr );
	Mod_ForgetChecksum( mod );
#if !XASH_DEDICATED
	if( !Host_IsDedicated( ))
		ref.dllFuncs.Mod_ProcessRenderData( mod, true, buffer );
#endif
	Mem_Free( buffer );
	Mod_ClearStudioCache();
	Skel_UpdateEntities( mod, old, (studiohdr_t *)mod->cache.data );
	Con_Printf( "%s: reloaded in %.0f ms\n", mod->name, ( Sys_DoubleTime() - start ) * 1000.0 );
	return true;
}

/*
=================
Mod_WatchSkelModels

Called every frame, looks at one file at a time and not too often
=================
*/
void Mod_WatchSkelModels( void )
{
	static skel_watch_t	*watch;
	static int	index;
	static double	next;
	skel_file_t	*file;
	model_t		*mod;
	int		time;

	if( !skel_watches || !skel_watch.value || ( host.realtime < next && next - host.realtime < 1.0 ))
		return;
	next = host.realtime + SKEL_LOOK;
	if( !watch || index >= watch->files.count )
	{
		if( watch && watch->changed > 0.0 && host.realtime - watch->changed > SKEL_SETTLE )
		{
			watch->changed = 0.0;
			mod = Mod_FindLoaded( watch->model );
			if( mod ) Skel_Reload( mod );
		}
		watch = ( watch && watch->next ) ? watch->next : skel_watches;
		index = 0;
	}

	file = &watch->files.file[index++];
	time = FS_FileTime( file->path, false );
	if( time == file->time ) return;
	file->time = time;
	// some programs remove a file before they write it again
	if( time != -1 || index % 2 == 0 ) watch->changed = host.realtime;
}

/*
=================
Mod_SkelReload_f
=================
*/
void Mod_SkelReload_f( void )
{
	skel_watch_t	*watch;
	int		count = 0;

	for( watch = skel_watches; watch; watch = watch->next )
	{
		model_t	*mod;

		if( Cmd_Argc() > 1 && !Q_stristr( watch->model, Cmd_Argv( 1 ))) continue;
		mod = Mod_FindLoaded( watch->model );
		if( !mod ) continue;
		Skel_Reload( mod );
		count++;
	}
	if( !count ) Con_Printf( "No loaded .glb model matches. Usage: skel_reload [part of the name]\n" );
}

/*
=================
Mod_GetSkelBounds
=================
*/
qboolean Mod_GetSkelBounds( const char *name, const void *buffer, size_t length, vec3_t mins, vec3_t maxs )
{
	studiohdr_t	*phdr = Skel_CompileModel( name, buffer, length, false, NULL );

	if( !phdr ) return false;
	VectorCopy( phdr->bbmin, mins );
	VectorCopy( phdr->bbmax, maxs );
	Mem_Free( phdr );
	return true;
}

/*
==============================================================================

	CONSOLE TOOLS

==============================================================================
*/
static studiohdr_t *Skel_CompileFile( const char *name )
{
	fs_offset_t	length;
	studiohdr_t	*phdr;
	byte		*buffer = FS_LoadFile( name, &length, false );

	if( !buffer )
	{
		Con_Printf( S_ERROR "%s: no such file\n", name );
		return NULL;
	}
	phdr = Skel_CompileModel( name, buffer, length, true, NULL );
	Mem_Free( buffer );
	return phdr;
}

/*
=================
Mod_SkelInfo_f
=================
*/
void Mod_SkelInfo_f( void )
{
	const char		*name = Cmd_Argv( 1 );
	const mstudioseqdesc_t	*desc;
	const mstudiobone_t	*bone;
	const mstudiotexture_t	*texture;
	const skel_texture_t	*image;
	studiohdr_t		*phdr;
	CRC32_t			crc;
	int			i;

	if( Cmd_Argc() < 2 )
	{
		Con_Printf( S_USAGE "skel_info <file.glb> [joints]\n" );
		return;
	}
	phdr = Skel_CompileFile( name );
	if( !phdr ) return;

	CRC32_Init( &crc );
	CRC32_ProcessBuffer( &crc, phdr, phdr->length );
	Con_Printf( "%s: %d joints, %d sequences, %d materials, %d bytes, checksum %08x\n", name,
		phdr->numbones, phdr->numseq, phdr->numtextures, phdr->length, CRC32_Final( crc ));
	Con_Printf( "  size %.0f x %.0f x %.0f units, feet at %.1f; %d hitboxes, %d attachments, %d controllers\n", phdr->bbmax[0] - phdr->bbmin[0],
		phdr->bbmax[1] - phdr->bbmin[1], phdr->bbmax[2] - phdr->bbmin[2], phdr->bbmin[2], phdr->numhitboxes, phdr->numattachments, phdr->numbonecontrollers );

	texture = SKEL_DATA( phdr, mstudiotexture_t, phdr->textureindex );
	image = SKEL_DATA( phdr, skel_texture_t, Skel_FromStudio( phdr )->textureindex );
	for( i = 0; i < phdr->numtextures; i++ )
	{
		if( image[i].datasize ) Con_Printf( "  material %s: %d x %d %s\n", texture[i].name, texture[i].width, texture[i].height, image[i].extension );
		else Con_Printf( "  material %s: plain color %d %d %d\n", texture[i].name, image[i].color[0], image[i].color[1], image[i].color[2] );
	}
	desc = SKEL_DATA( phdr, mstudioseqdesc_t, phdr->seqindex );
	for( i = 0; i < phdr->numseq; i++ )
	{
		const float	duration = ( desc[i].numframes - 1 ) / desc[i].fps;

		Con_Printf( "  sequence %s: %.2f s%s%s%s", desc[i].label, duration, FBitSet( desc[i].flags, STUDIO_LOOPING ) ? ", loops" : "",
			desc[i].activity > 0 && desc[i].activity < (int)ARRAYSIZE( skel_activities ) ? ", ACT_" : "",
			desc[i].activity > 0 && desc[i].activity < (int)ARRAYSIZE( skel_activities ) ? skel_activities[desc[i].activity] : "" );
		if( desc[i].linearmovement[0] ) Con_Printf( ", %.0f units/s", desc[i].linearmovement[0] / duration );
		if( desc[i].numevents ) Con_Printf( ", %d events", desc[i].numevents );
		Con_Printf( "\n" );
	}
	bone = SKEL_DATA( phdr, mstudiobone_t, phdr->boneindex );
	for( i = 0; i < phdr->numbones && Cmd_Argc() > 2; i++ )
		Con_Printf( "  joint %s%s%s\n", bone[i].name, bone[i].parent >= 0 ? " on " : "", bone[i].parent >= 0 ? bone[bone[i].parent].name : "" );
	Mem_Free( phdr );
}

typedef struct
{
	char	*text;
	int	length;
	int	capacity;
} skel_writer_t;

static void Skel_Write( skel_writer_t *w, const char *fmt, ... )
{
	va_list	args;
	int	length;

	if( w->capacity - w->length < 4096 )
	{
		w->capacity += 65536;
		w->text = Z_Realloc( w->text, w->capacity );
	}
	va_start( args, fmt );
	length = Q_vsnprintf( w->text + w->length, w->capacity - w->length, fmt, args );
	va_end( args );
	if( length > 0 ) w->length += length;
}

static const char *Skel_Quoted( const char *name )
{
	static char	text[4][MAXSTUDIONAME * 2 + 4];
	static int	turn;
	char		*out = text[turn = ( turn + 1 ) % 4], *start = out;

	for( *out++ = '"'; *name; name++ )
	{
		if( *name == '"' || *name == '\\' ) *out++ = '\\';
		*out++ = *name;
	}
	*out++ = '"';
	*out = 0;
	return start;
}

// does the animation carry the model away from where it starts?
static qboolean Skel_Travels( const studiohdr_t *hdr, int sequence )
{
	static float	pos[2][MAXSTUDIOBONES][3];
	static vec4_t	q[2][MAXSTUDIOBONES];
	static matrix3x4	world[2][MAXSTUDIOBONES];
	const mstudiobone_t	*bone = SKEL_DATA( hdr, mstudiobone_t, hdr->boneindex );
	const mstudioseqdesc_t	*desc = SKEL_DATA( hdr, mstudioseqdesc_t, hdr->seqindex ) + sequence;
	const float	blend[2] = { 0.5f, 0.5f };
	int		i, k;

	for( k = 0; k < 2; k++ )
		Skel_SampleSequence( hdr, sequence, k ? (float)( desc->numframes - 1 ) : 0.0f, blend, pos[k], q[k] );
	for( i = 0; i < hdr->numbones; i++ )
	{
		for( k = 0; k < 2; k++ )
		{
			matrix3x4	local;

			Matrix3x4_FromOriginQuat( local, q[k][i], pos[k][i] );
			if( bone[i].parent < 0 ) Matrix3x4_Copy( world[k][i], local );
			else Matrix3x4_ConcatTransforms( world[k][i], world[k][bone[i].parent], local );
		}
		if( Skel_VectorDistance( pos[0][i], pos[1][i] ) > 4.0f && hypotf( world[0][i][0][3] - world[1][i][0][3], world[0][i][1][3] - world[1][i][1][3] ) > 4.0f )
			return true;
	}
	return false;
}

/*
=================
Mod_SkelNew_f

Writes a first settings file for a model that has none, with everything that
can be guessed from the names
=================
*/
void Mod_SkelNew_f( void )
{
	static const struct { const char *word, *activity; qboolean loop; } guesses[] =
	{
		{ "idle", "ACT_IDLE", true }, { "walk", "ACT_WALK", true }, { "run", "ACT_RUN", true }, { "charge", "ACT_RUN", true },
		{ "attack", "ACT_MELEE_ATTACK1", false }, { "bite", "ACT_MELEE_ATTACK1", false }, { "slash", "ACT_MELEE_ATTACK1", false },
		{ "punch", "ACT_MELEE_ATTACK1", false }, { "swing", "ACT_MELEE_ATTACK1", false }, { "shoot", "ACT_RANGE_ATTACK1", false },
		{ "die", "ACT_DIESIMPLE", false }, { "death", "ACT_DIESIMPLE", false }, { "dying", "ACT_DIESIMPLE", false },
		{ "pain", "ACT_SMALL_FLINCH", false }, { "flinch", "ACT_SMALL_FLINCH", false }, { "hit", "ACT_SMALL_FLINCH", false },
		{ "turn", NULL, true }, { "fly", "ACT_FLY", true }, { "swim", "ACT_SWIM", true },
	};
	const char		*name = Cmd_Argv( 1 );
	const mstudioseqdesc_t	*desc;
	const mstudiobbox_t	*box;
	const mstudiobone_t	*bone;
	skel_writer_t		w = { 0 };
	studiohdr_t		*phdr;
	char			path[MAX_QPATH + 16];
	float			height;
	int			i, k;

	if( Cmd_Argc() != 2 )
	{
		Con_Printf( S_USAGE "skel_new <file.glb>\nwrites a settings file to start from\n" );
		return;
	}
	Q_strncpy( path, name, sizeof( path ));
	COM_StripExtension( path );
	Q_strncat( path, SKEL_SETTINGS, sizeof( path ));
	if( FS_FileExists( path, false ))
	{
		Con_Printf( "%s exists already, it was left alone\n", path );
		return;
	}
	phdr = Skel_CompileFile( name );
	if( !phdr ) return;

	height = phdr->bbmax[2] - phdr->bbmin[2];
	bone = SKEL_DATA( phdr, mstudiobone_t, phdr->boneindex );
	Skel_Write( &w, "{\n" );
	// hitboxes are in game units: with another scale they have to be fitted again, so leave them to the loader
	if( height > 0.0f && ( height < 20.0f || height > 200.0f ))
		Skel_Write( &w, "\t\"scale\": %.4g,\n", 72.0f / height );
	else
	{
		Skel_Write( &w, "\t\"scale\": 1,\n" );
		box = SKEL_DATA( phdr, mstudiobbox_t, phdr->hitboxindex );
		Skel_Write( &w, "\t\"hitboxes\": [\n" );
		for( i = 0; i < phdr->numhitboxes; i++ )
			Skel_Write( &w, "\t\t{\"joint\": %s, \"group\": %d, \"min\": [%.1f, %.1f, %.1f], \"max\": [%.1f, %.1f, %.1f]}%s\n", Skel_Quoted( bone[box[i].bone].name ), box[i].group,
				box[i].bbmin[0], box[i].bbmin[1], box[i].bbmin[2], box[i].bbmax[0], box[i].bbmax[1], box[i].bbmax[2], i + 1 < phdr->numhitboxes ? "," : "" );
		Skel_Write( &w, "\t],\n" );
	}

	desc = SKEL_DATA( phdr, mstudioseqdesc_t, phdr->seqindex );
	Skel_Write( &w, "\t\"animations\": {\n" );
	for( i = 0; i < phdr->numseq; i++ )
	{
		const char	*comma = "";

		Skel_Write( &w, "\t\t%s: {", Skel_Quoted( desc[i].label ));
		for( k = 0; k < (int)ARRAYSIZE( guesses ) && !Q_stristr( desc[i].label, guesses[k].word ); k++ );
		if( k < (int)ARRAYSIZE( guesses ) && !desc[i].activity && !FBitSet( desc[i].flags, STUDIO_LOOPING ))
		{
			if( guesses[k].activity )
			{
				Skel_Write( &w, "\"activity\": \"%s\"", guesses[k].activity );
				comma = ", ";
			}
			if( guesses[k].loop )
			{
				Skel_Write( &w, "%s\"loop\": true", comma );
				comma = ", ";
				if( Skel_Travels( phdr, i )) Skel_Write( &w, ", \"in_place\": true" );
			}
		}
		Skel_Write( &w, "}%s\n", i + 1 < phdr->numseq ? "," : "" );
	}
	Skel_Write( &w, "\t}\n}\n" );

	if( FS_WriteFile( path, w.text, w.length )) Con_Printf( "Wrote %s\n", path );
	else Con_Printf( S_ERROR "Can't write %s\n", path );
	Mem_Free( w.text );
	Mem_Free( phdr );
}
