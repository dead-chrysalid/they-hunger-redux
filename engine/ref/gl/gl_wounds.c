/*
gl_wounds.c - impact wounds and procedural flinch on studio models

A hit (r_impact, sent by the client DLL for every hit on a bleeding monster)
first waits as a ray. The next time the model is drawn, the studio renderer finds
where that ray meets the skinned mesh and offers the point with the bone that
carries it; one frame later it becomes a wound stored in that bone's space, so it
follows the animation and the ragdoll. Wounds are drawn as spheres of damage: the
studio renderer writes the damage per vertex (subdividing big triangles near a
wound) and RayTracedGL1 opens the skin where the damage beats a noise threshold.

The flinch is visual only: a short kick on the hit bone and its parents around
the axis of the shot's torque, so every hit reads even when the monster keeps
walking.
*/

#include "gl_local.h"
#include "gl_wounds.h"

#define WOUND_RECORDS 64
#define WOUND_PENDING 8
#define WOUND_FLINCH  6
#define WOUND_PENDING_LIFE 1.0
#define WOUND_FORGET_TIME  30.0

enum
{
	IMPACT_BULLET,
	IMPACT_SLASH,
	IMPACT_CLUB,
	IMPACT_BLAST,
};

typedef struct
{
	int    bone;
	vec3_t local;
	float  radius;
	float  strength;
} wound_t;

typedef struct
{
	qboolean active;
	qboolean tested;
	double   time;
	vec3_t   pos, dir;
	float    radius, strength;
	float    bestDist, bestMiss;
	int      bone;
	vec3_t   local;
} wound_pending_t;

typedef struct
{
	qboolean active;
	double   start;
	vec3_t   pos, dir;
	float    degrees;
	int      bone;
} wound_flinch_t;

typedef struct
{
	int             entity;
	model_t        *model;
	int             numbones;
	double          lastSeen;
	double          lastHit;
	int             numwounds;
	wound_t         wounds[WOUND_MAX_SPHERES];
	wound_pending_t pending[WOUND_PENDING];
	wound_flinch_t  flinch[WOUND_FLINCH];
	int             revision;	// changes whenever the wound set does
} wound_record_t;
static int s_woundRevision;

static wound_record_t s_records[WOUND_RECORDS];
static int            s_texture;
static qboolean       s_registered;

static cvar_t *r_wounds;
static cvar_t *r_wound_size;
static cvar_t *r_wound_tess;
static cvar_t *r_wound_tile;
static cvar_t *r_flinch;
static cvar_t *r_flinch_scale;
static cvar_t *r_flinch_min;
static cvar_t *r_flinch_max;
static cvar_t *r_flinch_body;
static cvar_t *r_flinch_time;
static cvar_t *r_flinch_stack;
static cvar_t *r_wound_debug;
static cvar_t *r_wound_depth;
static cvar_t *r_wound_bright;

static wound_record_t *R_WoundsFind( int entity )
{
	int i;
	if( entity <= 0 )
		return NULL;
	for( i = 0; i < WOUND_RECORDS; i++ )
		if( s_records[i].entity == entity )
			return &s_records[i];
	return NULL;
}

static wound_record_t *R_WoundsAlloc( int entity )
{
	wound_record_t *r = R_WoundsFind( entity ), *oldest = &s_records[0];
	int i;

	// a slot not seen for a long time belongs to a removed entity whose index came back
	if( r && gpGlobals->time - Q_max( r->lastSeen, r->lastHit ) > WOUND_FORGET_TIME )
		memset( r, 0, sizeof( *r ));
	else if( r )
		return r;

	for( i = 0; i < WOUND_RECORDS; i++ )
	{
		if( !s_records[i].entity )
		{
			oldest = &s_records[i];
			break;
		}
		if( s_records[i].lastHit < oldest->lastHit )
			oldest = &s_records[i];
	}
	memset( oldest, 0, sizeof( *oldest ));
	oldest->entity = entity;
	return oldest;
}

static void R_WoundsImpact_f( void )
{
	wound_record_t *r;
	vec3_t pos, dir;
	float damage, degrees;
	int entity, kind, i;
	qboolean noWound;

	if( gEngfuncs.Cmd_Argc() < 9 )
	{
		gEngfuncs.Con_Printf( "usage: r_impact <entity> <x y z> <dir x y z> <damage> [kind]\n" );
		return;
	}

	entity = Q_atoi( gEngfuncs.Cmd_Argv( 1 ));
	for( i = 0; i < 3; i++ )
	{
		pos[i] = Q_atof( gEngfuncs.Cmd_Argv( 2 + i ));
		dir[i] = Q_atof( gEngfuncs.Cmd_Argv( 5 + i ));
	}
	damage = Q_atof( gEngfuncs.Cmd_Argv( 8 ));
	kind = gEngfuncs.Cmd_Argc() > 9 ? Q_atoi( gEngfuncs.Cmd_Argv( 9 )) : IMPACT_BULLET;
	// 16: no flesh to open (alien blood), only the flinch
	noWound = ( kind & 16 ) != 0;
	kind &= 15;
	if( VectorNormalizeLength( dir ) < 0.001f || damage <= 0.0f )
		return;

	r = R_WoundsAlloc( entity );
	if( !r )
		return;
	if( r_wound_debug->value )
		gEngfuncs.Con_Printf( "impact: entity %d at %.1f %.1f %.1f damage %.0f kind %d\n", entity, pos[0], pos[1], pos[2], damage, kind );
	r->lastHit = gpGlobals->time;

	if( r_wounds->value > 0.0f && !noWound )
	{
		wound_pending_t *p = &r->pending[0];
		for( i = 0; i < WOUND_PENDING; i++ )
		{
			if( !r->pending[i].active )
			{
				p = &r->pending[i];
				break;
			}
			if( r->pending[i].time < p->time )
				p = &r->pending[i];
		}
		memset( p, 0, sizeof( *p ));
		p->active = true;
		p->time = gpGlobals->time;
		VectorCopy( pos, p->pos );
		VectorCopy( dir, p->dir );
		p->bestDist = p->bestMiss = 1e9f;
		p->bone = -1;

		// bigger rounds tear bigger holes; blunt hits mostly bruise and bleed
		p->radius = bound( 3.0f, 2.6f + damage * 0.05f, 6.5f );
		p->strength = 1.0f;
		if( kind == IMPACT_SLASH )
			p->radius *= 1.2f;
		else if( kind == IMPACT_CLUB )
		{
			p->radius *= 1.4f;
			p->strength = 0.55f;
		}
		else if( kind == IMPACT_BLAST )
			p->radius = bound( 5.0f, damage * 0.12f, 12.0f );
		p->radius *= Q_max( 0.1f, r_wound_size->value );
	}

	// light hits (handguns 7-15 damage, melee) still get most of the kick; damage only adds on top
	degrees = bound( r_flinch_min->value, r_flinch_min->value + damage * 0.35f, Q_max( r_flinch_min->value, r_flinch_max->value ));
	if( kind == IMPACT_CLUB || kind == IMPACT_BLAST )
		degrees *= 1.3f;
	else if( kind == IMPACT_SLASH )
		degrees *= 1.15f;
	degrees *= Q_max( 0.0f, r_flinch_scale->value );
	// shotgun pellets land together: they add to the flinch already started instead of
	// stacking full kicks (which spun zombies over)
	if( r_flinch->value > 0.0f && degrees > 0.01f )
	{
		for( i = 0; i < WOUND_FLINCH; i++ )
		{
			wound_flinch_t *g = &r->flinch[i];
			if( g->active && gpGlobals->time - g->start < 0.06 )
			{
				const float cap = Q_max( r_flinch_min->value, r_flinch_max->value ) * Q_max( 0.0f, r_flinch_scale->value ) * 1.3f;
				g->degrees = Q_min( cap, g->degrees + degrees * 0.12f );
				degrees = 0.0f;
				break;
			}
		}
	}
	// rapid fire: a hit landing while earlier kicks still play kicks less, so a burst
	// reads as a shudder instead of full kicks piling up
	if( r_flinch->value > 0.0f && degrees > 0.01f )
	{
		const float tau = Q_max( 0.01f, r_flinch_time->value );
		float overlap = 0.0f;
		for( i = 0; i < WOUND_FLINCH; i++ )
		{
			const wound_flinch_t *g = &r->flinch[i];
			const float age = gpGlobals->time - g->start;
			if( g->active && age >= 0.0f && age < tau * 7.0f )
				overlap += expf( -age / ( tau * 2.5f ));
		}
		degrees /= 1.0f + 0.8f * overlap;
	}
	if( r_flinch->value > 0.0f && degrees > 0.01f )
	{
		wound_flinch_t *f = &r->flinch[0];
		for( i = 0; i < WOUND_FLINCH; i++ )
		{
			if( !r->flinch[i].active )
			{
				f = &r->flinch[i];
				break;
			}
			if( r->flinch[i].start < f->start )
				f = &r->flinch[i];
		}
		f->active = true;
		f->start = gpGlobals->time;
		f->degrees = degrees;
		f->bone = -1;
		VectorCopy( pos, f->pos );
		VectorCopy( dir, f->dir );
	}
}

void R_WoundsInit( void )
{
	if( s_registered )
		return;
	r_wounds = gEngfuncs.Cvar_Get( "r_wounds", "1", FCVAR_ARCHIVE, "Hits open the skin of monsters" );
	r_wound_size = gEngfuncs.Cvar_Get( "r_wound_size", "1", FCVAR_ARCHIVE, "Wound size multiplier" );
	r_wound_tess = gEngfuncs.Cvar_Get( "r_wound_tess", "1.5", FCVAR_ARCHIVE, "Triangles near wounds are split down to this edge length" );
	r_wound_tile = gEngfuncs.Cvar_Get( "r_wound_tile", "3", FCVAR_ARCHIVE, "Flesh texture repeats per skin texture" );
	r_flinch = gEngfuncs.Cvar_Get( "r_flinch", "1", FCVAR_ARCHIVE, "Hits kick the bones of monsters" );
	r_flinch_scale = gEngfuncs.Cvar_Get( "r_flinch_scale", "1", FCVAR_ARCHIVE, "Flinch strength multiplier" );
	// read by the decal upload (gl_decals.c); created here so config.cfg can set them at startup
	gEngfuncs.Cvar_Get( "r_blood_decal_tint", "1", FCVAR_ARCHIVE, "Recolor red blood decals to match the blood particles" );
	gEngfuncs.Cvar_Get( "r_blood_decal_wet", "0.85", FCVAR_ARCHIVE, "How wet and glossy blood decals look" );
	r_flinch_min = gEngfuncs.Cvar_Get( "r_flinch_min", "22", FCVAR_ARCHIVE, "Flinch of the lightest hit, degrees" );
	r_flinch_max = gEngfuncs.Cvar_Get( "r_flinch_max", "40", FCVAR_ARCHIVE, "Flinch of the heaviest hit, degrees" );
	r_flinch_body = gEngfuncs.Cvar_Get( "r_flinch_body", "0.6", FCVAR_ARCHIVE, "How much the whole upper body leans with a hit" );
	r_flinch_time = gEngfuncs.Cvar_Get( "r_flinch_time", "0.1", FCVAR_ARCHIVE, "Seconds from a hit to the flinch peak" );
	r_flinch_stack = gEngfuncs.Cvar_Get( "r_flinch_stack", "45", FCVAR_ARCHIVE, "Most degrees overlapping hits can bend a monster together (rapid fire)" );
	r_wound_debug = gEngfuncs.Cvar_Get( "r_wound_debug", "0", 0, "Log impacts, placed wounds and flinches" );
	r_wound_depth = gEngfuncs.Cvar_Get( "r_wound_depth", "1.6", FCVAR_ARCHIVE, "How deep a wound sinks into the model, units" );
	r_wound_bright = gEngfuncs.Cvar_Get( "r_wound_bright", "1", FCVAR_ARCHIVE, "Flesh brightness" );
	gEngfuncs.Cmd_AddCommand( "r_impact", R_WoundsImpact_f, "Hit a studio model: wound and flinch" );
	s_registered = true;
}

void R_WoundsShutdown( void )
{
	if( s_registered )
		gEngfuncs.Cmd_RemoveCommand( "r_impact" );
	s_registered = false;
	memset( s_records, 0, sizeof( s_records ));
	s_texture = 0;
}

void R_WoundsNewMap( void )
{
	memset( s_records, 0, sizeof( s_records ));
	s_texture = GL_LoadTexture( "sprites/fx/flesh.png", NULL, 0, 0 );
	gEngfuncs.Con_Printf( "wounds: flesh texture %d \"%s\"\n", s_texture, R_WoundsTextureName() ? R_WoundsTextureName() : "(none)" );
}

const char *R_WoundsTextureName( void )
{
	gl_texture_t *tex;
	if( s_texture <= 0 )
		return NULL;
	tex = R_GetTexture( s_texture );
	return tex && tex->name[0] ? tex->name : NULL;
}

qboolean R_WoundsDebug( void )
{
	return r_wound_debug && r_wound_debug->value;
}

float R_WoundsTessEdge( void )
{
	return Q_max( 0.5f, r_wound_tess->value );
}

float R_WoundsDepth( void )
{
	return Q_max( 0.0f, r_wound_depth->value );
}

float R_WoundsBrightness( void )
{
	return bound( 0.0f, r_wound_bright->value, 2.0f );
}

float R_WoundsTile( void )
{
	return Q_max( 0.1f, r_wound_tile->value );
}

// --- flinch ---------------------------------------------------------------------------

static void R_WoundsRotationMatrix( const vec3_t axis, float radians, float m[3][3] )
{
	const float c = cosf( radians ), s = sinf( radians ), t = 1.0f - c;
	const float x = axis[0], y = axis[1], z = axis[2];
	m[0][0] = t * x * x + c;     m[0][1] = t * x * y - s * z; m[0][2] = t * x * z + s * y;
	m[1][0] = t * x * y + s * z; m[1][1] = t * y * y + c;     m[1][2] = t * y * z - s * x;
	m[2][0] = t * x * z - s * y; m[2][1] = t * y * z + s * x; m[2][2] = t * z * z + c;
}

static qboolean R_WoundsInSubtree( const mstudiobone_t *bones, int bone, int root )
{
	int guard = 0;
	for( ; bone >= 0 && guard < MAXSTUDIOBONES; bone = bones[bone].parent, guard++ )
		if( bone == root )
			return true;
	return false;
}

// rotate the bone and everything below it about its joint
static void R_WoundsRotateSubtree( studiohdr_t *header, matrix3x4 *pose, int root, const vec3_t axis, float radians )
{
	const mstudiobone_t *bones = (const mstudiobone_t *)((const byte *)header + header->boneindex );
	float rot[3][3];
	vec3_t pivot;
	int i, j, k;

	pivot[0] = pose[root][0][3];
	pivot[1] = pose[root][1][3];
	pivot[2] = pose[root][2][3];
	R_WoundsRotationMatrix( axis, radians, rot );

	for( i = 0; i < header->numbones; i++ )
	{
		float m[3][3];
		vec3_t o;

		if( !R_WoundsInSubtree( bones, i, root ))
			continue;
		for( j = 0; j < 3; j++ )
			for( k = 0; k < 3; k++ )
				m[j][k] = rot[j][0] * pose[i][0][k] + rot[j][1] * pose[i][1][k] + rot[j][2] * pose[i][2][k];
		for( j = 0; j < 3; j++ )
			o[j] = pose[i][j][3] - pivot[j];
		for( j = 0; j < 3; j++ )
		{
			for( k = 0; k < 3; k++ )
				pose[i][j][k] = m[j][k];
			pose[i][j][3] = pivot[j] + rot[j][0] * o[0] + rot[j][1] * o[1] + rot[j][2] * o[2];
		}
	}
}

static int R_WoundsNearestBone( studiohdr_t *header, const matrix3x4 *pose, const vec3_t pos )
{
	const mstudiobone_t *bones = (const mstudiobone_t *)((const byte *)header + header->boneindex );
	float best = 1e18f;
	int i, bone = -1;

	for( i = 0; i < header->numbones; i++ )
	{
		vec3_t d;
		float dist;
		// a bone with children is a joint; the end bones of fingers and toes are not worth it
		d[0] = pose[i][0][3] - pos[0];
		d[1] = pose[i][1][3] - pos[1];
		d[2] = pose[i][2][3] - pos[2];
		dist = DotProduct( d, d );
		if( bones[i].parent >= 0 && dist < best )
		{
			best = dist;
			bone = i;
		}
	}
	return bone;
}

void R_WoundsFlinch( cl_entity_t *e, studiohdr_t *header, matrix3x4 *pose )
{
	static const float chainWeight[3] = { 1.0f, 0.7f, 0.45f };
	const mstudiobone_t *bones;
	wound_record_t *r;
	float tau, stackScale;
	int i;

	if( !e || !header || !r_flinch || r_flinch->value <= 0.0f || e->player || e->curstate.iuser3 )
		return;
	r = R_WoundsFind( e->index );
	if( !r )
		return;

	bones = (const mstudiobone_t *)((const byte *)header + header->boneindex );
	tau = Q_max( 0.01f, r_flinch_time->value );

	// overlapping kicks share one budget: their sum never bends past r_flinch_stack
	{
		float total = 0.0f;
		for( i = 0; i < WOUND_FLINCH; i++ )
		{
			const wound_flinch_t *f = &r->flinch[i];
			const float age = gpGlobals->time - f->start;
			if( f->active && age >= 0.0f && age <= tau * 7.0f )
			{
				const float x = age / tau;
				total += f->degrees * x * expf( 1.0f - x );
			}
		}
		stackScale = 1.0f;
		if( r_flinch_stack->value > 0.0f && total > r_flinch_stack->value )
			stackScale = r_flinch_stack->value / total;
	}

	for( i = 0; i < WOUND_FLINCH; i++ )
	{
		wound_flinch_t *f = &r->flinch[i];
		int chain[3], count = 0, bone, k;
		float age, x, amount;

		if( !f->active )
			continue;
		age = gpGlobals->time - f->start;
		if( age < 0.0f || age > tau * 7.0f )
		{
			f->active = false;
			continue;
		}
		if( f->bone < 0 || f->bone >= header->numbones )
		{
			f->bone = R_WoundsNearestBone( header, pose, f->pos );
			if( r_wound_debug->value )
				gEngfuncs.Con_Printf( "flinch: entity %d bone %d (%s) %.0f degrees\n", e->index, f->bone,
					f->bone >= 0 ? bones[f->bone].name : "-", f->degrees );
		}
		if( f->bone < 0 )
		{
			f->active = false;
			continue;
		}

		// a fast kick that peaks at tau and settles: (t/tau) e^(1 - t/tau)
		x = age / tau;
		amount = DEG2RAD( f->degrees ) * x * expf( 1.0f - x ) * stackScale;

		// the hit bone turns about its joint, its parents follow less; the root stays
		for( bone = f->bone; bone >= 0 && count < 3 && bones[bone].parent >= 0; bone = bones[bone].parent )
			chain[count++] = bone;

		// the whole upper body leans with every hit: the bone just below the root on the way
		// to the hit turns too (a spine for torso and limb hits), unless it is in the chain already
		{
			int body = f->bone, guard = 0;
			while( body >= 0 && bones[body].parent >= 0 && bones[bones[body].parent].parent >= 0 && guard++ < MAXSTUDIOBONES )
				body = bones[body].parent;
			if( body >= 0 && bones[body].parent >= 0 && ( count == 0 || chain[count - 1] != body ) &&
				!( count > 1 && chain[count - 2] == body ))
			{
				vec3_t lever, axis;
				lever[0] = f->pos[0] - pose[body][0][3];
				lever[1] = f->pos[1] - pose[body][1][3];
				lever[2] = f->pos[2] - pose[body][2][3];
				CrossProduct( lever, f->dir, axis );
				if( VectorNormalizeLength( axis ) > 0.01f )
					R_WoundsRotateSubtree( header, pose, body, axis, amount * Q_max( 0.0f, r_flinch_body->value ));
			}
		}

		// parents first: their turn moves the joints further down
		for( k = count - 1; k >= 0; k-- )
		{
			const int b = chain[k];
			vec3_t lever, axis;
			lever[0] = f->pos[0] - pose[b][0][3];
			lever[1] = f->pos[1] - pose[b][1][3];
			lever[2] = f->pos[2] - pose[b][2][3];
			// torque axis: the push at the hit point turns the bone about its joint
			CrossProduct( lever, f->dir, axis );
			if( VectorNormalizeLength( axis ) < 0.01f )
				continue;
			R_WoundsRotateSubtree( header, pose, b, axis, amount * chainWeight[k] );
		}
	}
}

// --- wounds ---------------------------------------------------------------------------

static void R_WoundsCommit( wound_record_t *r, wound_pending_t *p )
{
	wound_t *w = NULL;
	int i;

	r->revision = ++s_woundRevision;
	if( r_wound_debug->value )
		gEngfuncs.Con_Printf( "wound: entity %d bone %d local %.1f %.1f %.1f radius %.1f %s %.1f (%d wounds)\n",
			r->entity, p->bone, p->local[0], p->local[1], p->local[2], p->radius,
			p->bestDist < 1e8f ? "hit at" : "nearest vertex", p->bestDist < 1e8f ? p->bestDist : p->bestMiss, r->numwounds + 1 );

	// a hit on an open wound makes it bigger instead of stacking another
	for( i = 0; i < r->numwounds; i++ )
	{
		wound_t *o = &r->wounds[i];
		if( o->bone == p->bone && VectorDistance( o->local, p->local ) < 0.45f * Q_min( o->radius, p->radius ))
		{
			o->radius = Q_min( Q_max( o->radius, p->radius ) * 1.15f, p->radius * 2.0f );
			o->strength = Q_min( 1.5f, o->strength + 0.5f * p->strength );
			return;
		}
	}

	if( r->numwounds < WOUND_MAX_SPHERES )
		w = &r->wounds[r->numwounds++];
	else
	{
		// full: the smallest wound makes room
		w = &r->wounds[0];
		for( i = 1; i < r->numwounds; i++ )
			if( r->wounds[i].radius * r->wounds[i].strength < w->radius * w->strength )
				w = &r->wounds[i];
	}
	w->bone = p->bone;
	VectorCopy( p->local, w->local );
	w->radius = p->radius;
	w->strength = p->strength;
}

int R_WoundsRevision( cl_entity_t *e )
{
	const wound_record_t *r = e ? R_WoundsFind( e->index ) : NULL;
	return r ? r->revision : 0;
}

int R_WoundsSpheres( cl_entity_t *e, studiohdr_t *header, const matrix3x4 *pose, wound_sphere_t *out, int max )
{
	wound_record_t *r;
	int i, count = 0;

	if( !e || !header || e->player || !r_wounds || r_wounds->value <= 0.0f )
		return 0;
	r = R_WoundsFind( e->index );
	if( !r )
		return 0;

	// a different model: keep the wounds only when the skeleton is the same
	// (the headless and parts variants that replace a monster on death)
	if( r->model != e->model )
	{
		if( r->model && r->numbones != header->numbones )
			r->numwounds = 0, r->revision = ++s_woundRevision;
		r->model = e->model;
		r->numbones = header->numbones;
	}
	r->lastSeen = gpGlobals->time;

	for( i = 0; i < WOUND_PENDING; i++ )
	{
		wound_pending_t *p = &r->pending[i];
		if( !p->active )
			continue;
		if( p->tested && p->bone >= 0 && p->bone < header->numbones &&
			( p->bestDist < 1e8f || p->bestMiss < 8.0f ))
		{
			R_WoundsCommit( r, p );
			p->active = false;
		}
		else if( p->tested || gpGlobals->time - p->time > WOUND_PENDING_LIFE )
			p->active = false;
	}

	for( i = 0; i < r->numwounds && count < max; i++ )
	{
		const wound_t *w = &r->wounds[i];
		if( w->bone < 0 || w->bone >= header->numbones )
			continue;
		Matrix3x4_VectorTransform( pose[w->bone], w->local, out[count].center );
		out[count].radius = w->radius;
		out[count].strength = w->strength;
		count++;
	}
	return count;
}

int R_WoundsPendingCount( cl_entity_t *e )
{
	wound_record_t *r = e ? R_WoundsFind( e->index ) : NULL;
	int i, count = 0;
	if( !r )
		return 0;
	for( i = 0; i < WOUND_PENDING; i++ )
		if( r->pending[i].active )
			count = i + 1;
	return count;
}

qboolean R_WoundsPendingRay( cl_entity_t *e, int index, vec3_t origin, vec3_t dir, float *maxDist )
{
	wound_record_t *r = e ? R_WoundsFind( e->index ) : NULL;
	wound_pending_t *p;
	if( !r || index < 0 || index >= WOUND_PENDING )
		return false;
	p = &r->pending[index];
	if( !p->active )
		return false;
	p->tested = true;
	// start in front of the hitbox point: hitboxes and the mesh do not match exactly
	VectorMA( p->pos, -16.0f, p->dir, origin );
	VectorCopy( p->dir, dir );
	*maxDist = 40.0f;
	return true;
}

void R_WoundsOffer( cl_entity_t *e, int index, float dist, float miss, int bone, const vec3_t local )
{
	wound_record_t *r = e ? R_WoundsFind( e->index ) : NULL;
	wound_pending_t *p;
	if( !r || index < 0 || index >= WOUND_PENDING || bone < 0 )
		return;
	p = &r->pending[index];
	if( !p->active )
		return;
	if( dist < 1e8f )
	{
		if( dist >= p->bestDist )
			return;
		p->bestDist = dist;
	}
	else
	{
		// no triangle on the ray: the closest vertex, unless the ray found one
		if( p->bestDist < 1e8f || miss >= p->bestMiss )
			return;
		p->bestMiss = miss;
	}
	p->bone = bone;
	VectorCopy( local, p->local );
}

// ---- CPU profiler ----
qboolean r_prof_on;
static cvar_t *r_cpu_profile;
static double prof_time[PROF_SECTIONS], prof_peak[PROF_SECTIONS], prof_frameTime[PROF_SECTIONS];
static double prof_count[PROFC_COUNTERS];
static int prof_frames;
static double prof_next, prof_lastFrame;
static const char *prof_names[PROF_SECTIONS] = { "frame (wall)", "renderer", "rt submit", "studio models", "  bones+ragdoll", "  skin+light", "  meshes (all)", "    wound meshes", "  wound rays", "  flinch", "decals", "ragdoll step" };
static const char *prof_counter_names[PROFC_COUNTERS] = { "wound verts", "wound meshes", "plain meshes", "decals", "studio models", "pieces", "pieces left out", "piece verts" };

double R_ProfNow( void )
{
	return gEngfuncs.pfnTime();
}

void R_ProfAdd( int section, double seconds )
{
	prof_frameTime[section] += seconds;
}

void R_ProfCount( int counter, int n )
{
	if( r_prof_on )
		prof_count[counter] += n;
}

void R_ProfFrame( void )
{
	const double now = gEngfuncs.pfnTime();
	int i;
	if( !r_cpu_profile )
		r_cpu_profile = gEngfuncs.Cvar_Get( "r_cpu_profile", "0", 0, "Print renderer CPU section timings every 2 seconds" );
	if( r_prof_on && prof_lastFrame > 0.0 )
		prof_frameTime[PROF_FRAME] = now - prof_lastFrame;
	prof_lastFrame = now;
	if( r_prof_on )
	{
		for( i = 0; i < PROF_SECTIONS; i++ )
		{
			prof_time[i] += prof_frameTime[i];
			prof_peak[i] = Q_max( prof_peak[i], prof_frameTime[i] );
		}
		prof_frames++;
	}
	memset( prof_frameTime, 0, sizeof( prof_frameTime ));
	r_prof_on = r_cpu_profile->value != 0.0f;
	if( !r_prof_on || now < prof_next )
		return;
	prof_next = now + 2.0;
	if( prof_frames > 0 )
	{
		// also appended to <game>/cpu_profile.log, so a session needs no -log to be read back
		FILE *f = fopen( "HungerRedux/cpu_profile.log", "a" ); // relative to the runtime root (the launchers cd there)
		char line[160];
		Q_snprintf( line, sizeof( line ), "cpu profile, %d frames (avg / peak ms), map %s, time %.0f s:\n",
			prof_frames, WORLDMODEL ? WORLDMODEL->name : "", gpGlobals->time );
		gEngfuncs.Con_Printf( "%s", line );
		if( f ) fputs( line, f );
		for( i = 0; i < PROF_SECTIONS; i++ )
		{
			Q_snprintf( line, sizeof( line ), "  %-16s %7.2f / %7.2f\n", prof_names[i], prof_time[i] * 1000.0 / prof_frames, prof_peak[i] * 1000.0 );
			gEngfuncs.Con_Printf( "%s", line );
			if( f ) fputs( line, f );
		}
		for( i = 0; i < PROFC_COUNTERS; i++ )
		{
			Q_snprintf( line, sizeof( line ), "  %-16s %9.0f per frame\n", prof_counter_names[i], prof_count[i] / prof_frames );
			gEngfuncs.Con_Printf( "%s", line );
			if( f ) fputs( line, f );
		}
		if( f ) fclose( f );
	}
	memset( prof_time, 0, sizeof( prof_time ));
	memset( prof_peak, 0, sizeof( prof_peak ));
	memset( prof_count, 0, sizeof( prof_count ));
	prof_frames = 0;
}
