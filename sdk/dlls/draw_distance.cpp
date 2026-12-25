// The last fallback against too much of everything: what is farther away than rt_draw_distance is not sent to the client, whatever
// the visibility says. Only monsters, items, models, sprites and beams; the map with all its doors and trains always stays, the
// player and whoever plays in a scene, too.
//
// The distance counts from the box, and from what is larger than DISTANCE_SIZE it is so much longer: things vanish when they look
// equally small. Corpses and loose objects are sent anyway, because the renderer does their physics and would begin it again;
// they are not drawn there, neither are effects that only the client knows (engine/ref/gl/gl_distance.c).

#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "monsters.h"
#include "studio.h"
#include "animation.h"
#include "draw_distance.h"

#include <string.h>

#define DISTANCE_SIZE	128.0f	// as in gl_distance.c
#define DISTANCE_BACK	0.95f	// what was left out comes back here, so that nothing flickers at the border
#define DISTANCE_FADE	0.85f	// from here on sprites and beams fade
#define MAX_ENTITIES	8192
#define MAX_MODELS	4096

static Vector s_eyes, s_skyEyes;
static float s_limit;
static byte s_left[MAX_ENTITIES];		// left out the last time

void DrawDistance_Eyes( const Vector &eyes, BOOL sky )
{
	if( sky )
	{
		s_skyEyes = eyes;
		return;
	}
	s_eyes = eyes;
	s_limit = CVAR_GET_FLOAT( "rt_draw_distance" );	// of the renderer, gl_rt_cvars.h. Without one everything is sent
}

// Many models have no box of their own in the game
static float ModelSize( edict_t *ent )
{
	static float sizes[MAX_MODELS];
	static int names[MAX_MODELS];
	const int index = ent->v.modelindex;
	const char *name = STRING( ent->v.model );
	const char *end = strrchr( name, '.' );

	if( end && !strcmp( end, ".spr" ))
		return 64.0f;
	if( index <= 0 || index >= MAX_MODELS )
		return 0.0f;
	if( names[index] != ent->v.model )
	{
		Vector mins, maxs;
		names[index] = ent->v.model;
		sizes[index] = 0.0f;
		const studiohdr_t *model = (const studiohdr_t *)GET_MODEL_PTR( ent );
		if( model && model->numseq > 0 && ExtractBbox( (void *)model, 0, mins, maxs ))
			sizes[index] = ( maxs - mins ).Length();
	}
	return sizes[index];
}

static BOOL AlwaysStays( edict_t *ent )
{
	const char *name = STRING( ent->v.model );
	const char *end = strrchr( name, '.' );

	if( name[0] == '*' || ( end && !strcmp( end, ".bsp" )) || ent->v.solid == SOLID_BSP || ( ent->v.flags & FL_CLIENT ))
		return TRUE;
	if( FClassnameIs( ent, "env_sky" ) || FClassnameIs( ent, "cine_actor" ))
		return TRUE;
	CBaseEntity *entity = CBaseEntity::Instance( ent );
	CBaseMonster *monster = entity ? entity->MyMonsterPointer() : NULL;
	return monster && ( monster->m_pCine || monster->m_MonsterState == MONSTERSTATE_SCRIPT );
}

float DrawDistance_Share( edict_t *ent, int e, BOOL sky )
{
	if( s_limit <= 0.0f || e >= MAX_ENTITIES )
		return 1.0f;
	// what hangs on something goes with it
	if( ent->v.movetype == MOVETYPE_FOLLOW && !FNullEnt( ent->v.aiment ))
	{
		ent = ent->v.aiment;
		e = ENTINDEX( ent );
		if( e >= MAX_ENTITIES )
			return 1.0f;
	}

	const Vector &eyes = sky ? s_skyEyes : s_eyes;
	Vector away;
	for( int i = 0; i < 3; i++ )
		away[i] = Q_max( 0.0f, Q_max( ent->v.absmin[i] - eyes[i], eyes[i] - ent->v.absmax[i] ));
	const float distance = away.Length();
	const float border = s_left[e] ? DISTANCE_BACK : 1.0f;
	const BOOL thin = ( ent->v.flags & FL_CUSTOMENTITY ) || ent->v.rendermode != kRenderNormal;

	if( distance <= s_limit * ( thin ? DISTANCE_FADE : border ))
	{
		s_left[e] = 0;
		return 1.0f;
	}
	float size = ( ent->v.absmax - ent->v.absmin ).Length();
	if( !( ent->v.flags & FL_CUSTOMENTITY ))
		size = Q_max( size, ModelSize( ent ) * ( ent->v.scale > 0.0f ? ent->v.scale : 1.0f ));
	const float limit = s_limit * Q_max( 1.0f, size / DISTANCE_SIZE );

	if( distance <= limit * ( thin ? DISTANCE_FADE : border ) || AlwaysStays( ent ))
	{
		s_left[e] = 0;
		return 1.0f;
	}
	if( thin && distance < limit )
	{
		s_left[e] = 0;
		return Q_max( 0.004f, ( limit - distance ) / ( limit * ( 1.0f - DISTANCE_FADE )));
	}
	s_left[e] = 1;
	return 0.0f;
}
