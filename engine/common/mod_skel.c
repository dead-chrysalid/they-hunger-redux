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
} json_t;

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
	jsmn_parse( &parser, text, length, json->tokens, json->count );
	return true;
}

static void Json_Free( json_t *json )
{
	if( json->tokens ) Z_Free( json->tokens );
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

typedef struct
{
	const char	*name;		// file name for messages
	cgltf_data	*gltf;
	json_t		json;
	int		root;		// hunger_model token, -1 when the file has none

	byte		*data;
	int		size, capacity;

	skel_joint_t	joints[MAXSTUDIOBONES];
	int		numjoints;
	matrix3x4		prefix;		// transform above the root joint
	vec4_t		prefixquat;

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

static qboolean Skel_LoadJoints( skel_compiler_t *c )
{
	cgltf_data	*gltf = c->gltf;
	size_t		n, s, j;
	int		i, placed = -1;

	Matrix3x4_LoadIdentity( c->prefix );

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
			if( node->has_scale && ( fabsf( node->scale[0] - 1.0f ) > 0.001f || fabsf( node->scale[1] - 1.0f ) > 0.001f || fabsf( node->scale[2] - 1.0f ) > 0.001f ))
				return Skel_Error( c, "joint \"%s\" is scaled, apply the scale before exporting", node->name );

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
		c->prefixquat[3] = 1.0f;
		Matrix3x4_LoadIdentity( c->joints[0].bind );
		Matrix3x4_LoadIdentity( c->joints[0].poseToBone );
		c->numjoints = 1;
		return true;
	}

	for( i = 0; i < c->numjoints; i++ )
	{
		skel_joint_t	*joint = &c->joints[i];
		float		m[16];
		matrix3x4		local;
		qboolean		found = false;

		if( joint->parent < 0 && joint->node->parent )
		{
			matrix3x4 above;

			cgltf_node_transform_world( joint->node->parent, m );
			Skel_Matrix( m, above );
			if( fabsf( above[0][0] * above[0][0] + above[1][0] * above[1][0] + above[2][0] * above[2][0] - 1.0f ) > 0.001f )
				return Skel_Error( c, "the node above the root joint is scaled, apply the scale before exporting" );
			Matrix3x4_Copy( c->prefix, above );
		}

		cgltf_node_transform_local( joint->node, m );
		Skel_Matrix( m, local );
		if( joint->parent < 0 )
		{
			matrix3x4 world;

			Matrix3x4_ConcatTransforms( world, c->prefix, local );
			Matrix3x4_Copy( local, world );
		}
		Matrix3x4_OriginFromMatrix( local, joint->restpos );
		Skel_MatrixToQuat( local, joint->restquat );

		for( s = 0; s < gltf->skins_count && !found; s++ )
		{
			for( j = 0; j < gltf->skins[s].joints_count && gltf->skins[s].inverse_bind_matrices; j++ )
			{
				if( gltf->skins[s].joints[j] != joint->node )
					continue;
				cgltf_accessor_read_float( gltf->skins[s].inverse_bind_matrices, j, m, 16 );
				Skel_Matrix( m, joint->poseToBone );
				Skel_InvertMatrix( joint->poseToBone, joint->bind );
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
	Skel_MatrixToQuat( c->prefix, c->prefixquat );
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
		int			offset, size;

		if( !bytes )
		{
			Con_Printf( S_WARN "%s: material \"%s\" has no embedded color image\n", c->name, AT( mstudiotexture_t, HDR->textureindex )[i].name );
			continue;
		}

		size = (int)image->buffer_view->size;
		if( size < 24 || memcmp( bytes, "\x89PNG", 4 ))
		{
			Con_Printf( S_WARN "%s: the image of material \"%s\" is not a PNG\n", c->name, AT( mstudiotexture_t, HDR->textureindex )[i].name );
			continue;
		}

		offset = Skel_Alloc( c, size );
		memcpy( c->data + offset, bytes, size );
		AT( mstudiotexture_t, HDR->textureindex )[i].width = ( bytes[16] << 24 ) | ( bytes[17] << 16 ) | ( bytes[18] << 8 ) | bytes[19];
		AT( mstudiotexture_t, HDR->textureindex )[i].height = ( bytes[20] << 24 ) | ( bytes[21] << 16 ) | ( bytes[22] << 8 ) | bytes[23];
		AT( skel_texture_t, SKEL->textureindex )[i].dataindex = offset;
		AT( skel_texture_t, SKEL->textureindex )[i].datasize = size;
		Q_strncpy( AT( skel_texture_t, SKEL->textureindex )[i].extension, "png", 8 );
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
		matrix3x4		place;

		Matrix3x4_LoadIdentity( place );
		if( node && !skin )
		{
			float	world[16];

			cgltf_node_transform_world( node, world );
			Skel_Matrix( world, place );
		}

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
		Skel_Error( c, "\"%s\" has %d vertices, the limit is %d", meshes[0]->name, numvertices, MAXSTUDIOVERTS );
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

static qboolean Skel_WriteBodyparts( skel_compiler_t *c )
{
	const int		groups = Json_Get( &c->json, c->root, "bodygroups" );
	const int		numparts = Q_max( Json_Count( &c->json, groups ), 1 );
	const cgltf_mesh	**all;
	int		parts, models, i, j, base = 1, total = 0;
	size_t		n;
	qboolean		result = true;

	if( numparts > MAXSTUDIOBODYPARTS )
		return Skel_Error( c, "more than %d bodygroups", MAXSTUDIOBODYPARTS );

	for( i = 0; i < Json_Count( &c->json, groups ); i++ )
		total += Json_Count( &c->json, Json_Get( &c->json, Json_Item( &c->json, groups, i ), "models" ));
	total = Q_max( total, 1 );
	if( total > SKEL_MAX_MODELS )
		return Skel_Error( c, "too many bodygroup models" );

	// studio readers expect the models right behind the bodyparts
	parts = Skel_Alloc( c, numparts * sizeof( mstudiobodyparts_t ) + total * sizeof( mstudiomodel_t ));
	models = parts + numparts * sizeof( mstudiobodyparts_t );
	HDR->numbodyparts = numparts;
	HDR->bodypartindex = parts;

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
static qboolean Skel_WriteTrack( skel_compiler_t *c, int track, const cgltf_animation_channel *channel, int joint )
{
	const cgltf_animation_sampler	*sampler = channel->sampler;
	const qboolean	rotation = channel->target_path == cgltf_animation_path_type_rotation;
	const qboolean	cubic = sampler->interpolation == cgltf_interpolation_type_cubic_spline;
	const int		size = rotation ? 4 : 3;
	const int		numkeys = (int)sampler->input->count;
	const int		numvalues = cubic ? numkeys * 3 : numkeys;
	int		times, values, i;

	if( numkeys < 1 || (int)sampler->output->count != numvalues )
		return Skel_Error( c, "joint \"%s\" has a broken animation channel", c->joints[joint].name );

	times = Skel_Alloc( c, numkeys * sizeof( float ));
	values = Skel_Alloc( c, numvalues * size * sizeof( float ));

	for( i = 0; i < numkeys; i++ )
		cgltf_accessor_read_float( sampler->input, i, AT( float, times ) + i, 1 );

	for( i = 0; i < numvalues; i++ )
	{
		const qboolean	tangent = cubic && ( i % 3 ) != 1;
		float		in[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
		float		*out = AT( float, values ) + i * size;

		cgltf_accessor_read_float( sampler->output, i, in, size );
		if( rotation )
		{
			Skel_Rotation( in, out );
			if( c->joints[joint].parent < 0 ) Skel_QuatMul( c->prefixquat, out, out );
		}
		else
		{
			Skel_Position( in, out );
			if( c->joints[joint].parent < 0 )
			{
				vec3_t	local;

				VectorCopy( out, local );
				if( tangent ) Matrix3x4_VectorRotate( c->prefix, local, out );
				else Matrix3x4_VectorTransform( c->prefix, local, out );
			}
		}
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

static int Skel_CompareEvents( const void *a, const void *b )
{
	return ((const mstudioevent_t *)a)->frame - ((const mstudioevent_t *)b)->frame;
}

static int Skel_FindClip( const skel_compiler_t *c, const char *name )
{
	size_t	i;

	for( i = 0; i < c->gltf->animations_count; i++ )
	{
		if( c->gltf->animations[i].name && !Q_stricmp( c->gltf->animations[i].name, name ))
			return (int)i;
	}
	return -1;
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
			Con_Printf( S_WARN "%s: blend of \"%s\" has an unknown clip\n", c->name, c->gltf->animations[index].name );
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

static qboolean Skel_WriteAnimations( skel_compiler_t *c )
{
	const int	count = Q_max( (int)c->gltf->animations_count, 1 );
	int	sequences, extra, clips, zero, i;
	size_t	n;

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
		const cgltf_animation	*anim = c->gltf->animations_count ? &c->gltf->animations[i] : NULL;
		mstudioseqdesc_t	*desc;
		skel_sequence_t	*seq;
		json_t		json;
		int		tracks, events, numevents, k;
		float		duration = 0.0f, fps, speed;
		char		mask[MAXSTUDIONAME];
		qboolean		additive;

		tracks = Skel_Alloc( c, c->numjoints * 2 * sizeof( skel_track_t ));
		AT( skel_clip_t, clips )[i].trackindex = tracks;

		for( n = 0; anim && n < anim->channels_count; n++ )
		{
			const cgltf_animation_channel	*channel = &anim->channels[n];
			const cgltf_accessor	*input = channel->sampler->input;
			const int			joint = Skel_JointForNode( c, channel->target_node );
			float			last = 0.0f;

			if( input->count ) cgltf_accessor_read_float( input, input->count - 1, &last, 1 );
			duration = Q_max( duration, last );

			if( joint < 0 || ( channel->target_path != cgltf_animation_path_type_rotation && channel->target_path != cgltf_animation_path_type_translation ))
				continue; // scale and morph channels have no place in a rigid skeleton
			if( !Skel_WriteTrack( c, tracks + ( joint * 2 + ( channel->target_path == cgltf_animation_path_type_rotation )) * sizeof( skel_track_t ), channel, joint ))
				return false;
		}

		Json_Parse( &json, anim ? anim->extras.data : NULL );
		duration = Q_max( Json_Float( &json, 0, "duration", duration ), 0.01f );
		fps = Q_max( Json_Float( &json, 0, "fps", 30.0f ), 1.0f );
		speed = Json_Float( &json, 0, "speed", 0.0f );
		additive = Json_Float( &json, 0, "additive", 0.0f ) != 0.0f;

		numevents = Json_Count( &json, Json_Get( &json, 0, "events" ));
		events = Skel_Alloc( c, numevents * sizeof( mstudioevent_t ));

		if( anim && anim->name ) Q_strncpy( AT( skel_clip_t, clips )[i].name, anim->name, MAXSTUDIONAME );
		else Q_snprintf( AT( skel_clip_t, clips )[i].name, MAXSTUDIONAME, "sequence%02d", i );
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
		Json_Free( &json );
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

static qboolean Skel_Compile( skel_compiler_t *c )
{
	const cgltf_scene	*scene = c->gltf->scene ? c->gltf->scene : c->gltf->scenes;
	int		i, hull;

	c->root = -1;
	if( scene && Json_Parse( &c->json, scene->extras.data ))
		c->root = Json_Get( &c->json, 0, "hunger_model" );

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

returns a studio header in host.mempool, or NULL
=================
*/
static studiohdr_t *Skel_CompileModel( const char *name, const void *buffer, size_t length )
{
	cgltf_options	options;
	skel_compiler_t	*c;
	studiohdr_t	*result = NULL;

	c = Mem_Calloc( host.mempool, sizeof( *c ));
	c->name = name;
	memset( &options, 0, sizeof( options ));
	options.type = cgltf_file_type_glb;

	if( cgltf_parse( &options, buffer, length, &c->gltf ) != cgltf_result_success )
		Skel_Error( c, "not a valid binary glTF file" );
	else if( cgltf_load_buffers( &options, c->gltf, NULL ) != cgltf_result_success || cgltf_validate( c->gltf ) != cgltf_result_success )
		Skel_Error( c, "the glTF data is damaged or not embedded" );
	else if( Skel_Compile( c ))
		result = (studiohdr_t *)c->data;

	if( !result && c->data ) Mem_Free( c->data );
	Json_Free( &c->json );
	if( c->gltf ) cgltf_free( c->gltf );
	Mem_Free( c );
	return result;
}

/*
=================
Mod_LoadSkelModel
=================
*/
void Mod_LoadSkelModel( model_t *mod, const void *buffer, size_t length, qboolean *loaded )
{
	studiohdr_t	*phdr;

	if( loaded ) *loaded = false;
	mod->mempool = Mem_AllocPool( va( "^2%s^7", mod->name ));
	mod->type = mod_studio;

	phdr = Skel_CompileModel( mod->name, buffer, length );
	if( !phdr ) return;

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
	if( loaded ) *loaded = true;
}

/*
=================
Mod_GetSkelBounds
=================
*/
qboolean Mod_GetSkelBounds( const char *name, const void *buffer, size_t length, vec3_t mins, vec3_t maxs )
{
	studiohdr_t	*phdr = Skel_CompileModel( name, buffer, length );

	if( !phdr ) return false;
	VectorCopy( phdr->bbmin, mins );
	VectorCopy( phdr->bbmax, maxs );
	Mem_Free( phdr );
	return true;
}
