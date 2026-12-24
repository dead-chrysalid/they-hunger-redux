/***
*
*	Copyright (c) 1996-2002, Valve LLC. All rights reserved.
*	
*	This product contains software technology licensed from Id 
*	Software, Inc. ("Id Technology").  Id Technology (c) 1996 Id Software, Inc. 
*	All Rights Reserved.
*
*   Use, distribution, and modification of this source code and/or resulting
*   object code is restricted to non-commercial enhancements to products from
*   Valve LLC.  All other use, distribution, or modification is prohibited
*   without written permission from Valve LLC.
*
****/
/*

===== combat.cpp ========================================================

  functions dealing with damage infliction & death

*/

#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "fire.h"
#include "regress.h"
#include "monsters.h"
#include "soundent.h"
#include "decals.h"
#include "animation.h"
#include "weapons.h"
#include "player.h"
#include "func_break.h"
#include "game.h"
#include "gamerules.h"
#include "ballistic_bullet.h"
#include "guide_progress.h"
#include "dismemberment.h"
#include "studio.h"
#include "skel.h"

extern DLL_GLOBAL Vector		g_vecAttackDir;
extern DLL_GLOBAL int			g_iSkillLevel;
extern int gmsgHitMarker;
extern int gmsgRosterTrail;
extern int gmsgTeslaShot;
extern int gmsgImpactHit;

// Hit on a bleeding monster or corpse: the client sprays blood, opens a wound on the
// model and kicks its bones (weapon_fx.cpp, gl_wounds.c). Replaces the classic
// blood sprite; floor and wall blood still comes from TraceBleed.
enum { IMPACT_KIND_BULLET, IMPACT_KIND_SLASH, IMPACT_KIND_CLUB, IMPACT_KIND_BLAST };

static BOOL SendImpactHit( CBaseEntity *victim, const Vector &point, const Vector &direction, float damage, int bitsDamageType )
{
	const int blood = victim ? victim->BloodColor() : DONT_BLEED;
	if( !gmsgImpactHit || blood == DONT_BLEED || damage <= 0.0f )
		return FALSE;
	int kind = IMPACT_KIND_BULLET;
	if( bitsDamageType & DMG_BLAST )
		kind = IMPACT_KIND_BLAST;
	else if( bitsDamageType & DMG_CLUB )
		kind = IMPACT_KIND_CLUB;
	else if( bitsDamageType & DMG_SLASH )
		kind = IMPACT_KIND_SLASH;
	const Vector dir = direction.Normalize();
	MESSAGE_BEGIN( MSG_PVS, gmsgImpactHit, point );
		WRITE_SHORT( victim->entindex() );
		WRITE_COORD( point.x ); WRITE_COORD( point.y ); WRITE_COORD( point.z );
		WRITE_CHAR( (int)( dir.x * 127.0f ));
		WRITE_CHAR( (int)( dir.y * 127.0f ));
		WRITE_CHAR( (int)( dir.z * 127.0f ));
		WRITE_BYTE( (int)Q_min( 255.0f, damage ));
		WRITE_BYTE( kind );
		WRITE_BYTE( blood & 0xFF );
	MESSAGE_END();
	return TRUE;
}

extern Vector VecBModelOrigin( entvars_t *pevBModel );
extern entvars_t *g_pevLastInflictor;

#define GERMAN_GIB_COUNT		4
#define	HUMAN_GIB_COUNT			6
#define ALIEN_GIB_COUNT			4

#define TESLA_CHAIN_TARGETS		2
#define TESLA_CHAIN_RADIUS		240.0f

static void DrawTeslaArc( const Vector &vecStart, const Vector &vecEnd )
{
	MESSAGE_BEGIN( MSG_BROADCAST, SVC_TEMPENTITY );
		WRITE_BYTE( TE_BEAMPOINTS );
		WRITE_COORD( vecStart.x );
		WRITE_COORD( vecStart.y );
		WRITE_COORD( vecStart.z );
		WRITE_COORD( vecEnd.x );
		WRITE_COORD( vecEnd.y );
		WRITE_COORD( vecEnd.z );
		WRITE_SHORT( g_sModelIndexLaser );
		WRITE_BYTE( 0 );   // start frame
		WRITE_BYTE( 24 );  // frame rate
		WRITE_BYTE( 2 );   // life, tenths of a second
		WRITE_BYTE( 12 );  // width
		WRITE_BYTE( 24 );  // noise
		WRITE_BYTE( 40 );
		WRITE_BYTE( 170 );
		WRITE_BYTE( 255 );
		WRITE_BYTE( 255 ); // brightness
		WRITE_BYTE( 30 );  // scroll speed
	MESSAGE_END();
}

void ApplyTeslaChainDamage(
	CBaseEntity *pShooter,
	entvars_t *pevAttacker,
	CBaseEntity *pPrimaryTarget,
	const Vector &vecImpact )
{
	if( !pPrimaryTarget || !pPrimaryTarget->MyMonsterPointer() || !pevAttacker )
		return;

	CBaseEntity *pAttackerEntity = CBaseEntity::Instance( pevAttacker );
	CBaseMonster *pAttackerMonster = pAttackerEntity ? pAttackerEntity->MyMonsterPointer() : NULL;
	if( !pAttackerMonster || pAttackerMonster->IRelationship( pPrimaryTarget ) <= R_NO )
		return;

	CBaseEntity *usedTargets[TESLA_CHAIN_TARGETS + 1];
	usedTargets[0] = pPrimaryTarget;
	int usedCount = 1;
	CBaseEntity *pCurrentTarget = pPrimaryTarget;
	Vector vecCurrent = vecImpact;
	const float chainDamage[TESLA_CHAIN_TARGETS] = { 18.0f, 10.0f };

	for( int chain = 0; chain < TESLA_CHAIN_TARGETS; ++chain )
	{
		CBaseEntity *pCandidate = NULL;
		CBaseEntity *pBestTarget = NULL;
		Vector vecBestTarget;
		float flBestDistance = TESLA_CHAIN_RADIUS + 1.0f;

		while( ( pCandidate = UTIL_FindEntityInSphere( pCandidate, vecCurrent, TESLA_CHAIN_RADIUS ) ) != NULL )
		{
			CBaseMonster *pCandidateMonster = pCandidate->MyMonsterPointer();
			if( !pCandidateMonster || !pCandidateMonster->IsAlive() ||
				pCandidate->pev->takedamage == DAMAGE_NO ||
				pAttackerMonster->IRelationship( pCandidate ) <= R_NO )
				continue;

			BOOL alreadyUsed = FALSE;
			for( int used = 0; used < usedCount; ++used )
			{
				if( usedTargets[used] == pCandidate )
				{
					alreadyUsed = TRUE;
					break;
				}
			}
			if( alreadyUsed )
				continue;

			const Vector vecCandidate = pCandidate->BodyTarget( vecCurrent );
			const float flDistance = ( vecCandidate - vecCurrent ).Length();
			if( flDistance >= flBestDistance )
				continue;

			TraceResult trSight;
			UTIL_TraceLine( vecCurrent, vecCandidate, dont_ignore_monsters,
				pCurrentTarget->edict(), &trSight );
			if( trSight.flFraction < 1.0f && trSight.pHit != pCandidate->edict() )
				continue;

			pBestTarget = pCandidate;
			vecBestTarget = vecCandidate;
			flBestDistance = flDistance;
		}

		if( !pBestTarget )
			break;

		DrawTeslaArc( vecCurrent, vecBestTarget );
		if( chain == 0 )
		{
			UTIL_EmitAmbientSound( pShooter ? pShooter->edict() : ENT( pevAttacker ),
				vecBestTarget, "debris/zap4.wav", 0.45f, ATTN_NORM, 0,
				RANDOM_LONG( 112, 124 ) );
		}

		TraceResult trDamage;
		memset( &trDamage, 0, sizeof( trDamage ) );
		trDamage.flFraction = 1.0f;
		trDamage.vecEndPos = vecBestTarget;
		trDamage.pHit = pBestTarget->edict();
		trDamage.iHitgroup = HITGROUP_GENERIC;
		const Vector vecDirection = ( vecBestTarget - vecCurrent ).Normalize();
		ClearMultiDamage();
		pBestTarget->TraceAttack( pevAttacker, chainDamage[chain], vecDirection,
			&trDamage, DMG_SHOCK | DMG_NEVERGIB );
		ApplyMultiDamage( pShooter ? pShooter->pev : pevAttacker, pevAttacker );
		ClearMultiDamage();

		usedTargets[usedCount++] = pBestTarget;
		pCurrentTarget = pBestTarget;
		vecCurrent = vecBestTarget;
	}
}


// HACKHACK -- The gib velocity equations don't work
void CGib::LimitVelocity( void )
{
	float length = pev->velocity.Length();

	// ceiling at 1500.  The gib velocity equation is not bounded properly.  Rather than tune it
	// in 3 separate places again, I'll just limit it here.
	if( length > 1500.0f )
		pev->velocity = pev->velocity.Normalize() * 1500.0f;		// This should really be sv_maxvelocity * 0.75 or something
}


void CGib::SpawnStickyGibs( entvars_t *pevVictim, Vector vecOrigin, int cGibs )
{
	int i;

	for( i = 0; i < cGibs; i++ )
	{
		CGib *pGib = GetClassPtr( (CGib *)NULL );

		pGib->Spawn( "models/stickygib.mdl" );
		pGib->pev->body = RANDOM_LONG( 0, 2 );

		if( pevVictim )
		{
			pGib->pev->origin.x = vecOrigin.x + RANDOM_FLOAT( -3.0f, 3.0f );
			pGib->pev->origin.y = vecOrigin.y + RANDOM_FLOAT( -3.0f, 3.0f );
			pGib->pev->origin.z = vecOrigin.z + RANDOM_FLOAT( -3.0f, 3.0f );

			/*
			pGib->pev->origin.x = pevVictim->absmin.x + pevVictim->size.x * ( RANDOM_FLOAT( 0, 1 ) );
			pGib->pev->origin.y = pevVictim->absmin.y + pevVictim->size.y * ( RANDOM_FLOAT( 0, 1 ) );
			pGib->pev->origin.z = pevVictim->absmin.z + pevVictim->size.z * ( RANDOM_FLOAT( 0, 1 ) );
			*/

			// make the gib fly away from the attack vector
			pGib->pev->velocity = g_vecAttackDir * -1.0f;

			// mix in some noise
			pGib->pev->velocity.x += RANDOM_FLOAT( -0.15f, 0.15f );
			pGib->pev->velocity.y += RANDOM_FLOAT( -0.15f, 0.15f );
			pGib->pev->velocity.z += RANDOM_FLOAT( -0.15f, 0.15f );

			pGib->pev->velocity = pGib->pev->velocity * 900.0f;

			pGib->pev->avelocity.x = RANDOM_FLOAT( 250.0f, 400.0f );
			pGib->pev->avelocity.y = RANDOM_FLOAT( 250.0f, 400.0f );

			// copy owner's blood color
			pGib->m_bloodColor = ( CBaseEntity::Instance( pevVictim ) )->BloodColor();

			if( pevVictim->health > -50 )
			{
				pGib->pev->velocity = pGib->pev->velocity * 0.7f;
			}
			else if( pevVictim->health > -200 )
			{
				pGib->pev->velocity = pGib->pev->velocity * 2.0f;
			}
			else
			{
				pGib->pev->velocity = pGib->pev->velocity * 4.0f;
			}

			pGib->pev->movetype = MOVETYPE_TOSS;
			pGib->pev->solid = SOLID_BBOX;
			UTIL_SetSize( pGib->pev, Vector( 0, 0, 0 ), Vector( 0, 0, 0 ) );
			pGib->SetTouch( &CGib::StickyGibTouch );
			pGib->SetThink( NULL );
		}
		pGib->LimitVelocity();
	}
}

void CGib::SpawnHeadGib( entvars_t *pevVictim )
{
	CGib *pGib = GetClassPtr( (CGib *)NULL );

	pGib->Spawn( "models/hgibs.mdl" );// throw one head
	pGib->pev->body = 0;

	if( pevVictim )
	{
		pGib->pev->origin = pevVictim->origin + pevVictim->view_ofs;

		edict_t *pentPlayer = FIND_CLIENT_IN_PVS( pGib->edict() );

		if( RANDOM_LONG( 0, 100 ) <= 5 && pentPlayer )
		{
			// 5% chance head will be thrown at player's face.
			entvars_t *pevPlayer;

			pevPlayer = VARS( pentPlayer );
			pGib->pev->velocity = ( ( pevPlayer->origin + pevPlayer->view_ofs ) - pGib->pev->origin ).Normalize() * 300.0f;
			pGib->pev->velocity.z += 100.0f;
		}
		else
		{
			pGib->pev->velocity = Vector( RANDOM_FLOAT( -100.0f, 100.0f ), RANDOM_FLOAT( -100.0f, 100.0f ), RANDOM_FLOAT( 200.0f, 300.0f ) );
		}

		pGib->pev->avelocity.x = RANDOM_FLOAT( 100.0f, 200.0f );
		pGib->pev->avelocity.y = RANDOM_FLOAT( 100.0f, 300.0f );

		// copy owner's blood color
		pGib->m_bloodColor = ( CBaseEntity::Instance( pevVictim ) )->BloodColor();

		if( pevVictim->health > -50 )
		{
			pGib->pev->velocity = pGib->pev->velocity * 0.7f;
		}
		else if( pevVictim->health > -200 )
		{
			pGib->pev->velocity = pGib->pev->velocity * 2.0f;
		}
		else
		{
			pGib->pev->velocity = pGib->pev->velocity * 4.0f;
		}
	}
	pGib->LimitVelocity();
}

void CGib::SpawnRandomGibs( entvars_t *pevVictim, int cGibs, int human )
{
	int cSplat;

	for( cSplat = 0; cSplat < cGibs; cSplat++ )
	{
		CGib *pGib = GetClassPtr( (CGib *)NULL );

		if( human )
		{
			// human pieces
			pGib->Spawn( "models/hgibs.mdl" );
			pGib->pev->body = RANDOM_LONG( 1, HUMAN_GIB_COUNT - 1 );// start at one to avoid throwing random amounts of skulls (0th gib)
		}
		else
		{
			// aliens
			pGib->Spawn( "models/effects/agibs.mdl" );
			pGib->pev->body = RANDOM_LONG( 0, ALIEN_GIB_COUNT - 1 );
		}

		if( pevVictim )
		{
			// spawn the gib somewhere in the monster's bounding volume
			pGib->pev->origin.x = pevVictim->absmin.x + pevVictim->size.x * ( RANDOM_FLOAT( 0.0f, 1.0f ) );
			pGib->pev->origin.y = pevVictim->absmin.y + pevVictim->size.y * ( RANDOM_FLOAT( 0.0f, 1.0f ) );
			pGib->pev->origin.z = pevVictim->absmin.z + pevVictim->size.z * ( RANDOM_FLOAT( 0.0f, 1.0f ) ) + 1.0f;	// absmin.z is in the floor because the engine subtracts 1 to enlarge the box

			// make the gib fly away from the attack vector
			pGib->pev->velocity = g_vecAttackDir * -1.0f;

			// mix in some noise
			pGib->pev->velocity.x += RANDOM_FLOAT( -0.25f, 0.25f );
			pGib->pev->velocity.y += RANDOM_FLOAT( -0.25f, 0.25f );
			pGib->pev->velocity.z += RANDOM_FLOAT( -0.25f, 0.25f );

			pGib->pev->velocity = pGib->pev->velocity * RANDOM_FLOAT( 300.0f, 400.0f );

			pGib->pev->avelocity.x = RANDOM_FLOAT( 100.0f, 200.0f );
			pGib->pev->avelocity.y = RANDOM_FLOAT( 100.0f, 300.0f );

			// copy owner's blood color
			pGib->m_bloodColor = ( CBaseEntity::Instance( pevVictim ) )->BloodColor();

			if( pevVictim->health > -50 )
			{
				pGib->pev->velocity = pGib->pev->velocity * 0.7f;
			}
			else if( pevVictim->health > -200 )
			{
				pGib->pev->velocity = pGib->pev->velocity * 2.0f;
			}
			else
			{
				pGib->pev->velocity = pGib->pev->velocity * 4.0f;
			}

			pGib->pev->solid = SOLID_BBOX;
			UTIL_SetSize( pGib->pev, Vector( 0, 0, 0 ), Vector( 0, 0, 0 ) );
		}
		pGib->LimitVelocity();
	}
}

BOOL CBaseMonster::HasHumanGibs( void )
{
	int myClass = Classify();

	if( myClass == CLASS_HUMAN_MILITARY ||
		myClass == CLASS_PLAYER_ALLY ||
		myClass == CLASS_HUMAN_PASSIVE ||
		myClass == CLASS_PLAYER )

		 return TRUE;

	return FALSE;
}

BOOL CBaseMonster::HasAlienGibs( void )
{
	int myClass = Classify();

	if( myClass == CLASS_ALIEN_MILITARY ||
		myClass == CLASS_ALIEN_MONSTER ||
		myClass == CLASS_ALIEN_PASSIVE ||
		myClass == CLASS_INSECT ||
		myClass == CLASS_ALIEN_PREDATOR ||
		myClass == CLASS_ALIEN_PREY ||
		myClass == CLASS_SKELETON )

		return TRUE;

	return FALSE;
}

void CBaseMonster::FadeMonster( void )
{
	StopAnimation();
	pev->velocity = g_vecZero;
	pev->movetype = MOVETYPE_NONE;
	pev->avelocity = g_vecZero;
	pev->animtime = gpGlobals->time;
	pev->effects |= EF_NOINTERP;
	SUB_StartFadeOut();
}

//=========================================================
// GibMonster - create some gore and get rid of a monster's
// model.
//=========================================================
void CBaseMonster::GibMonster( void )
{
	TraceResult	tr;
	BOOL		gibbed = FALSE;

	EMIT_SOUND( ENT( pev ), CHAN_WEAPON, "common/bodysplat.wav", 1, ATTN_NORM );

	// only humans throw skulls !!!UNDONE - eventually monsters will have their own sets of gibs
	if( HasHumanGibs() )
	{
		if( CVAR_GET_FLOAT( "violence_hgibs" ) != 0 )	// Only the player will ever get here
		{
			CGib::SpawnHeadGib( pev );
			CGib::SpawnRandomGibs( pev, 4, 1 );	// throw some human gibs.
		}
		gibbed = TRUE;
	}
	else if( HasAlienGibs() )
	{
		if( CVAR_GET_FLOAT( "violence_agibs" ) != 0 )	// Should never get here, but someone might call it directly
		{
			CGib::SpawnRandomGibs( pev, 4, 0 );	// Throw alien gibs
		}
		gibbed = TRUE;
	}

	if( !IsPlayer() )
	{
		if( gibbed )
		{
			// don't remove players!
			SetThink( &CBaseEntity::SUB_Remove );
			pev->nextthink = gpGlobals->time;
		}
		else
		{
			FadeMonster();
		}
	}
}

//=========================================================
// GetDeathActivity - determines the best type of death
// anim to play.
//=========================================================
Activity CBaseMonster::GetDeathActivity( void )
{
	Activity	deathActivity;
	BOOL		fTriedDirection;
	float		flDot;
	TraceResult	tr;
	Vector		vecSrc;

	if( pev->deadflag != DEAD_NO )
	{
		// don't run this while dying.
		return m_IdealActivity;
	}

	vecSrc = Center();

	fTriedDirection = FALSE;
	deathActivity = ACT_DIESIMPLE;// in case we can't find any special deaths to do.

	UTIL_MakeVectors( pev->angles );
	flDot = DotProduct( gpGlobals->v_forward, g_vecAttackDir * -1.0f );

	switch( m_LastHitGroup )
	{
		// try to pick a region-specific death.
	case HITGROUP_HEAD:
		deathActivity = ACT_DIE_HEADSHOT;
		break;
	case HITGROUP_STOMACH:
		deathActivity = ACT_DIE_GUTSHOT;
		break;
	case HITGROUP_GENERIC:
		// try to pick a death based on attack direction
		fTriedDirection = TRUE;
		if( flDot > 0.3f )
		{
			deathActivity = ACT_DIEFORWARD;
		}
		else if( flDot <= -0.3f )
		{
			deathActivity = ACT_DIEBACKWARD;
		}
		break;
	default:
		// try to pick a death based on attack direction
		fTriedDirection = TRUE;

		if( flDot > 0.3f )
		{
			deathActivity = ACT_DIEFORWARD;
		}
		else if( flDot <= -0.3f )
		{
			deathActivity = ACT_DIEBACKWARD;
		}
		break;
	}

	// can we perform the prescribed death?
	if( LookupActivity( deathActivity ) == ACTIVITY_NOT_AVAILABLE )
	{
		// no! did we fail to perform a directional death? 
		if( fTriedDirection )
		{
			// if yes, we're out of options. Go simple.
			deathActivity = ACT_DIESIMPLE;
		}
		else
		{
			// cannot perform the ideal region-specific death, so try a direction.
			if( flDot > 0.3f )
			{
				deathActivity = ACT_DIEFORWARD;
			}
			else if( flDot <= -0.3f )
			{
				deathActivity = ACT_DIEBACKWARD;
			}
		}
	}

	if( LookupActivity( deathActivity ) == ACTIVITY_NOT_AVAILABLE )
	{
		// if we're still invalid, simple is our only option.
		deathActivity = ACT_DIESIMPLE;
	}

	if( deathActivity == ACT_DIEFORWARD )
	{
		// make sure there's room to fall forward
		UTIL_TraceHull( vecSrc, vecSrc + gpGlobals->v_forward * 64.0f, dont_ignore_monsters, head_hull, edict(), &tr );

		if( tr.flFraction != 1.0f )
		{
			deathActivity = ACT_DIESIMPLE;
		}
	}

	if( deathActivity == ACT_DIEBACKWARD )
	{
		// make sure there's room to fall backward
		UTIL_TraceHull( vecSrc, vecSrc - gpGlobals->v_forward * 64.0f, dont_ignore_monsters, head_hull, edict(), &tr );

		if( tr.flFraction != 1.0f )
		{
			deathActivity = ACT_DIESIMPLE;
		}
	}

	return deathActivity;
}

//=========================================================
// GetSmallFlinchActivity - determines the best type of flinch
// anim to play.
//=========================================================
Activity CBaseMonster::GetSmallFlinchActivity( void )
{
	Activity	flinchActivity;
	// BOOL		fTriedDirection;
	//float		flDot;

	// fTriedDirection = FALSE;
	UTIL_MakeVectors( pev->angles );
	//flDot = DotProduct( gpGlobals->v_forward, g_vecAttackDir * -1.0f );

	switch( m_LastHitGroup )
	{
		// pick a region-specific flinch
	case HITGROUP_HEAD:
		flinchActivity = ACT_FLINCH_HEAD;
		break;
	case HITGROUP_STOMACH:
		flinchActivity = ACT_FLINCH_STOMACH;
		break;
	case HITGROUP_LEFTARM:
		flinchActivity = ACT_FLINCH_LEFTARM;
		break;
	case HITGROUP_RIGHTARM:
		flinchActivity = ACT_FLINCH_RIGHTARM;
		break;
	case HITGROUP_LEFTLEG:
		flinchActivity = ACT_FLINCH_LEFTLEG;
		break;
	case HITGROUP_RIGHTLEG:
		flinchActivity = ACT_FLINCH_RIGHTLEG;
		break;
	case HITGROUP_GENERIC:
	default:
		// just get a generic flinch.
		flinchActivity = ACT_SMALL_FLINCH;
		break;
	}

	// do we have a sequence for the ideal activity?
	if( LookupActivity( flinchActivity ) == ACTIVITY_NOT_AVAILABLE )
	{
		flinchActivity = ACT_SMALL_FLINCH;
	}

	return flinchActivity;
}


BOOL CBaseMonster::SupportsRagdoll( void )
{
	if( m_fRagdoll ) return TRUE;
	if( sv_ragdolls->value == 0 || g_pGameRules->IsMultiplayer() || !( pev->flags & FL_MONSTER ) || IsPlayer() ) return FALSE;
	// flying monsters on modern models drop out of the air as ragdolls
	const BOOL flier = pev->movetype == MOVETYPE_FLY && Skel_FromStudio( (const studiohdr_t *)GET_MODEL_PTR( edict() ) ) != NULL;
	if( pev->movetype != MOVETYPE_STEP && pev->movetype != MOVETYPE_WALK && !flier ) return FALSE;
	// These actors have scripted destruction, explosions, or map-specific death logic.
	if( FClassnameIs( pev, "monster_gargantua" ) || FClassnameIs( pev, "monster_bigmomma" ) ||
		FClassnameIs( pev, "monster_th_boss" ) || FClassnameIs( pev, "monster_th_cyberfranklin" ) ||
		FClassnameIs( pev, "monster_turret" ) || FClassnameIs( pev, "monster_miniturret" ) ||
		FClassnameIs( pev, "monster_sentry" ) || FClassnameIs( pev, "monster_furniture" ) ||
		FClassnameIs( pev, "monster_generic" ) || FClassnameIs( pev, "monster_gman" ) ) return FALSE;
	return TRUE;
}

void CBaseMonster::BecomeDead( void )
{
	pev->takedamage = DAMAGE_YES;// don't let autoaim aim at corpses.

	// give the corpse half of the monster's original maximum health. 
	pev->health = pev->max_health / 2;
	pev->max_health = 5; // max_health now becomes a counter for how many blood decals the corpse can place.

	// make the corpse fly away from the attack vector
	if( m_fRagdoll )
	{
		// Gameplay death schedules, triggers and weapon drops still run. The
		// client owns the corpse pose; its obsolete server hull must not block players.
		pev->solid = SOLID_NOT;
		pev->movetype = MOVETYPE_NONE;
		pev->velocity = g_vecZero;
		return;
	}
	pev->movetype = MOVETYPE_TOSS;
	if (corpsephysics.value &&
			// affect only dying monsters, not initially dead ones
			m_IdealMonsterState == MONSTERSTATE_DEAD)
	{
		pev->flags &= ~FL_ONGROUND;
		pev->origin.z += 2.0f;
		pev->velocity = g_vecAttackDir * -1.0f;
		pev->velocity = pev->velocity * RANDOM_FLOAT( 300.0f, 400.0f );
	}

}

BOOL CBaseMonster::ShouldGibMonster( int iGib )
{
	if( ( iGib == GIB_NORMAL && pev->health < GIB_HEALTH_VALUE ) || ( iGib == GIB_ALWAYS ) )
		return TRUE;

	return FALSE;
}

void CBaseMonster::CallGibMonster( void )
{
	BOOL fade = FALSE;

	if( HasHumanGibs() )
	{
		if( CVAR_GET_FLOAT( "violence_hgibs" ) == 0.0f )
			fade = TRUE;
	}
	else if( HasAlienGibs() )
	{
		if( CVAR_GET_FLOAT( "violence_agibs" ) == 0.0f )
			fade = TRUE;
	}

	pev->takedamage = DAMAGE_NO;
	pev->solid = SOLID_NOT;// do something with the body. while monster blows up

	if( fade )
	{
		FadeMonster();
	}
	else
	{
		pev->effects = EF_NODRAW; // make the model invisible.
		GibMonster();
	}

	pev->deadflag = DEAD_DEAD;
	FCheckAITrigger();

	// don't let the status bar glitch for players.with <0 health.
	if( pev->health < -99 )
	{
		pev->health = 0;
	}

	if( ShouldFadeOnDeath() && !fade )
		UTIL_Remove( this );
}

/*
============
Killed
============
*/
void CBaseMonster::Killed( entvars_t *pevAttacker, int iGib )
{
	//unsigned int	cCount = 0;
	//BOOL		fDone = FALSE;

	if( HasMemory( bits_MEMORY_KILLED ) )
	{
		if( ShouldGibMonster( iGib ) )
			CallGibMonster();
		return;
	}

	Remember( bits_MEMORY_KILLED );
	Regress_Event( "dead", STRING( pev->classname ), STRING( pev->targetname ));

	// clear the deceased's sound channels.(may have been firing or reloading when killed)
	EMIT_SOUND( ENT( pev ), CHAN_WEAPON, "common/null.wav", 1, ATTN_NORM );
	m_IdealMonsterState = MONSTERSTATE_DEAD;
	// Make sure this condition is fired too (TakeDamage breaks out before this happens on death)
	SetConditions( bits_COND_LIGHT_DAMAGE );

	// tell owner ( if any ) that we're dead.This is mostly for MonsterMaker functionality.
	CBaseEntity *pOwner = CBaseEntity::Instance( pev->owner );
	if( pOwner )
	{
		pOwner->DeathNotice( pev );
	}

	if( ShouldGibMonster( iGib ) )
	{
		CallGibMonster();
		return;
	}
	else if( pev->flags & FL_MONSTER )
	{
		if( SupportsRagdoll() )
		{
			m_fRagdoll = TRUE;
			m_flRagdollTime = gpGlobals->time;
			const float deathSpeed = CVAR_GET_FLOAT( "sv_ragdoll_death_speed" );
			const float deathLift = CVAR_GET_FLOAT( "sv_ragdoll_death_lift" );
			const float strength = ( m_bitsDamageType & DMG_BLAST ) ? 260.0f : deathSpeed;
			m_vecRagdollVelocity = pev->velocity - g_vecAttackDir * strength;
			m_vecRagdollVelocity.z += ( m_bitsDamageType & DMG_BLAST ) ? 100.0f : deathLift;

			// the killing hit shoves the body where it landed; the renderer holds the impulse
			// until the ragdoll exists
			if( !( m_bitsDamageType & DMG_BLAST ) && m_flKillHitTime > 0.0f &&
				gpGlobals->time - m_flKillHitTime < 0.1f && m_flKillHitDamage > 0.0f &&
				m_vecKillHitDir.Length() > 0.001f )
			{
				const float scale = CVAR_GET_FLOAT( "sv_kill_push" );
				const float pushMin = CVAR_GET_FLOAT( "sv_kill_push_min" );
				const float pushMax = Q_max( pushMin, CVAR_GET_FLOAT( "sv_kill_push_max" ));
				const float strength = Q_min( pushMax, Q_max( pushMin, pushMin - 40.0f + m_flKillHitDamage * CVAR_GET_FLOAT( "sv_kill_push_damage" ))) *
					( scale > 0.0f ? scale : 0.0f );
				const Vector kick = m_vecKillHitDir.Normalize() * strength;
				char command[256];
				snprintf( command, sizeof( command ), "ragdoll_impulse %d %.3f %.3f %.3f %.3f %.3f %.3f 40\n",
					entindex(), m_vecKillHitPos.x, m_vecKillHitPos.y, m_vecKillHitPos.z, kick.x, kick.y, kick.z );
				if( strength > 0.0f )
				{
					SERVER_COMMAND( command );
					ALERT( at_aiconsole, "kill push: entity %d damage %.0f strength %.0f\n", entindex(), m_flKillHitDamage, strength );
				}
			}
		}
		SetTouch( NULL );
		BecomeDead();
	}

	// don't let the status bar glitch for players.with <0 health.
	if( pev->health < -99 )
	{
		pev->health = 0;
	}

	//pev->enemy = ENT( pevAttacker );//why? (sjb)

	m_IdealMonsterState = MONSTERSTATE_DEAD;
}

//
// fade out - slowly fades a entity out, then removes it.
//
// DON'T USE ME FOR GIBS AND STUFF IN MULTIPLAYER! 
// SET A FUTURE THINK AND A RENDERMODE!!
void CBaseEntity::SUB_StartFadeOut( void )
{
	if( pev->rendermode == kRenderNormal )
	{
		pev->renderamt = 255;
		pev->rendermode = kRenderTransTexture;
	}

	pev->solid = SOLID_NOT;
	pev->avelocity = g_vecZero;

	pev->nextthink = gpGlobals->time + 0.1f;
	SetThink( &CBaseEntity::SUB_FadeOut );
}

void CBaseEntity::SUB_FadeOut( void )
{
	if( pev->renderamt > 7 )
	{
		pev->renderamt -= 7;
		pev->nextthink = gpGlobals->time + 0.1f;
	}
	else 
	{
		pev->renderamt = 0;
		pev->nextthink = gpGlobals->time + 0.2f;
		SetThink( &CBaseEntity::SUB_Remove );
	}
}

//=========================================================
// WaitTillLand - in order to emit their meaty scent from
// the proper location, gibs should wait until they stop 
// bouncing to emit their scent. That's what this function
// does.
//=========================================================
void CGib::WaitTillLand( void )
{
	if( !IsInWorld() )
	{
		UTIL_Remove( this );
		return;
	}

	if( pev->velocity == g_vecZero )
	{
		SetThink( &CBaseEntity::SUB_StartFadeOut );
		pev->nextthink = gpGlobals->time + m_lifeTime;

		// If you bleed, you stink!
		if( m_bloodColor != DONT_BLEED )
		{
			// ok, start stinkin!
			CSoundEnt::InsertSound( bits_SOUND_MEAT, pev->origin, 384, 25 );
		}
	}
	else
	{
		// wait and check again in another half second.
		pev->nextthink = gpGlobals->time + 0.5f;
	}
}

//
// Gib bounces on the ground or wall, sponges some blood down, too!
//
void CGib::BounceGibTouch( CBaseEntity *pOther )
{
	Vector	vecSpot;
	TraceResult	tr;

	//if( RANDOM_LONG( 0, 1 ) )
	//	return;// don't bleed everytime

	if( pev->flags & FL_ONGROUND )
	{
		pev->velocity = pev->velocity * 0.9f;
		pev->angles.x = 0.0f;
		pev->angles.z = 0.0f;
		pev->avelocity.x = 0.0f;
		pev->avelocity.z = 0.0f;
	}
	else
	{
		if( m_cBloodDecals > 0 && m_bloodColor != DONT_BLEED )
		{
			vecSpot = pev->origin + Vector( 0.0f, 0.0f, 8.0f );//move up a bit, and trace down.
			UTIL_TraceLine( vecSpot, vecSpot + Vector( 0.0f, 0.0f, -24.0f ), ignore_monsters, ENT( pev ), &tr );

			UTIL_BloodDecalTrace( &tr, m_bloodColor );

			m_cBloodDecals--; 
		}

		if( m_material != matNone && RANDOM_LONG( 0, 2 ) == 0 )
		{
			float volume;
			float zvel = fabs( pev->velocity.z );

			volume = 0.8f * Q_min( 1.0f, zvel / 450.0f );

			CBreakable::MaterialSoundRandom( edict(), (Materials)m_material, volume );
		}
	}
}

//
// Sticky gib puts blood on the wall and stays put. 
//
void CGib::StickyGibTouch( CBaseEntity *pOther )
{
	Vector	vecSpot;
	TraceResult	tr;

	SetThink( &CBaseEntity::SUB_Remove );
	pev->nextthink = gpGlobals->time + 10.0f;

	if( !FClassnameIs( pOther->pev, "worldspawn" ) )
	{
		pev->nextthink = gpGlobals->time;
		return;
	}

	UTIL_TraceLine( pev->origin, pev->origin + pev->velocity * 32.0f,  ignore_monsters, ENT( pev ), &tr );

	UTIL_BloodDecalTrace( &tr, m_bloodColor );

	pev->velocity = tr.vecPlaneNormal * -1.0f;
	pev->angles = UTIL_VecToAngles( pev->velocity );
	pev->velocity = g_vecZero;
	pev->avelocity = g_vecZero;
	pev->movetype = MOVETYPE_NONE;
}

//
// Throw a chunk
//
void CGib::Spawn( const char *szGibModel )
{
	pev->movetype = MOVETYPE_BOUNCE;
	pev->friction = 0.55f; // deading the bounce a bit

	// sometimes an entity inherits the edict from a former piece of glass,
	// and will spawn using the same render FX or rendermode! bad!
	pev->renderamt = 255;
	pev->rendermode = kRenderNormal;
	pev->renderfx = kRenderFxNone;
	pev->solid = SOLID_SLIDEBOX;/// hopefully this will fix the VELOCITY TOO LOW crap
	pev->classname = MAKE_STRING( "gib" );

	SET_MODEL( ENT( pev ), szGibModel );
	UTIL_SetSize( pev, Vector( 0, 0, 0 ), Vector( 0, 0, 0 ) );

	pev->nextthink = gpGlobals->time + 4.0f;
	m_lifeTime = 25;
	SetThink( &CGib::WaitTillLand );
	SetTouch( &CGib::BounceGibTouch );

	m_material = matNone;
	m_cBloodDecals = 5;// how many blood decals this gib can place (1 per bounce until none remain). 
}

// take health
int CBaseMonster::TakeHealth( float flHealth, int bitsDamageType )
{
	if( !pev->takedamage )
		return 0;

	// clear out any damage types we healed.
	// UNDONE: generic health should not heal any
	// UNDONE: time-based damage

	m_bitsDamageType &= ~( bitsDamageType & ~DMG_TIMEBASED );

	return CBaseEntity::TakeHealth( flHealth, bitsDamageType );
}

/*
============
TakeDamage

The damage is coming from inflictor, but get mad at attacker
This should be the only function that ever reduces health.
bitsDamageType indicates the type of damage sustained, ie: DMG_SHOCK

Time-based damage: only occurs while the monster is within the trigger_hurt.
When a monster is poisoned via an arrow etc it takes all the poison damage at once.

GLOBALS ASSUMED SET:  g_iSkillLevel
============
*/
int CBaseMonster::TakeDamage( entvars_t *pevInflictor, entvars_t *pevAttacker, float flDamage, int bitsDamageType )
{
	float	flTake;
	Vector	vecDir;

	if( !pev->takedamage )
		return 0;

	if( !IsAlive() )
	{
		return DeadTakeDamage( pevInflictor, pevAttacker, flDamage, bitsDamageType );
	}

	float flPreDamageHealth = pev->health;

	if( pev->deadflag == DEAD_NO )
	{
		// no pain sound during death animation.
		PainSound();// "Ouch!"
	}

	//!!!LATER - make armor consideration here!
	flTake = flDamage;

	// set damage type sustained
	m_bitsDamageType |= bitsDamageType;

	// grab the vector of the incoming attack. ( pretend that the inflictor is a little lower than it really is, so the body will tend to fly upward a bit).
	vecDir = Vector( 0, 0, 0 );
	if( !FNullEnt( pevInflictor ) )
	{
		CBaseEntity *pInflictor = CBaseEntity::Instance( pevInflictor );
		if( pInflictor )
		{
			vecDir = ( pInflictor->Center() - Vector ( 0, 0, 10 ) - Center() ).Normalize();
			vecDir = g_vecAttackDir = vecDir.Normalize();
		}
	}

	// add to the damage total for clients, which will be sent as a single
	// message at the end of the frame
	// todo: remove after combining shotgun blasts?
	if( IsPlayer() )
	{
		if( pevInflictor )
			pev->dmg_inflictor = ENT( pevInflictor );

		pev->dmg_take += flTake;

		// check for godmode or invincibility
		if( pev->flags & FL_GODMODE )
		{
			return 0;
		}
	}

	// if this is a player, move him around!
	if( ( !FNullEnt( pevInflictor ) ) && ( pev->movetype == MOVETYPE_WALK ) && ( !pevAttacker || pevAttacker->solid != SOLID_TRIGGER ) )
	{
		pev->velocity = pev->velocity + vecDir * -DamageForce( flDamage );
	}

	// do the damage
	pev->health -= flTake;

	bool bIsOneShot = (flPreDamageHealth >= pev->max_health && pev->health <= 0);

	if( gmsgHitMarker && !FNullEnt( pevAttacker ) && ( pevAttacker->flags & FL_CLIENT ) && pevAttacker != pev && pev->deadflag == DEAD_NO && !HasMemory( bits_MEMORY_KILLED ) )
	{
		MESSAGE_BEGIN( MSG_ONE, gmsgHitMarker, NULL, pevAttacker );
			WRITE_BYTE( m_LastHitGroup );

			int hpPercent = 0;
			if( pev->health > 0 )
			{
				float max_hp = pev->max_health > 0 ? pev->max_health : 100.0f;
				hpPercent = (int)((pev->health / max_hp) * 100);
			}
			WRITE_BYTE( hpPercent );

			int flags = 0;
			if( bIsOneShot ) flags |= (1 << 0);
			// axe strikes keep only the melee thwack (as on corpses): no hit-marker bullet sound
			const int weapon = DismembermentDamageWeapon( pevAttacker );
			if( ( bitsDamageType & DMG_SLASH ) && ( weapon == WEAPON_AXE || weapon == WEAPON_PYRAMIDAXE ))
				flags |= (1 << 1);
			WRITE_BYTE( flags );
		MESSAGE_END();
	}

	// HACKHACK Don't kill monsters in a script.  Let them break their scripts first
	if( m_MonsterState == MONSTERSTATE_SCRIPT )
	{
		SetConditions( bits_COND_LIGHT_DAMAGE );
		return 0;
	}

	if( pev->health <= 0 )
	{
		GuideProgress_NotifyEnemyKilled( pev, pevAttacker );

		g_pevLastInflictor = pevInflictor;

        // Use this lethal hit's damage type, not accumulated historical damage.
        if((bitsDamageType & DMG_BLAST) && !HasMemory(bits_MEMORY_KILLED) && DismembermentHasParts(pev))
            DismembermentKill(this,pevAttacker,HITGROUP_GENERIC,-vecDir,true);

		if( bitsDamageType & DMG_ALWAYSGIB )
		{
			Killed( pevAttacker, GIB_ALWAYS );
		}
		else if( bitsDamageType & DMG_NEVERGIB )
		{
			Killed( pevAttacker, GIB_NEVER );
		}
		else
		{
			Killed( pevAttacker, GIB_NORMAL );
		}

		g_pevLastInflictor = NULL;

		return 0;
	}

	// react to the damage (get mad)
	if( ( pev->flags & FL_MONSTER ) && !FNullEnt( pevAttacker ) )
	{
		if( pevAttacker->flags & ( FL_MONSTER | FL_CLIENT ) )
		{
			// only if the attack was a monster or client!
			// enemy's last known position is somewhere down the vector that the attack came from.
			if( pevInflictor )
			{
				if( m_hEnemy == 0 || pevInflictor == m_hEnemy->pev || !HasConditions( bits_COND_SEE_ENEMY ) )
				{
					m_vecEnemyLKP = pevInflictor->origin;
				}
			}
			else
			{
				m_vecEnemyLKP = pev->origin + ( g_vecAttackDir * 64.0f );
			}

			MakeIdealYaw( m_vecEnemyLKP );

			// add pain to the conditions 
			// !!!HACKHACK - fudged for now. Do we want to have a virtual function to determine what is light and 
			// heavy damage per monster class?
			if( flDamage > 0.0f )
			{
				SetConditions( bits_COND_LIGHT_DAMAGE );
			}

			if( flDamage >= 20.0f )
			{
				SetConditions( bits_COND_HEAVY_DAMAGE );
			}
		}
	}

	return 1;
}

//=========================================================
// DeadTakeDamage - takedamage function called when a monster's
// corpse is damaged.
//=========================================================
int CBaseMonster::DeadTakeDamage( entvars_t *pevInflictor, entvars_t *pevAttacker, float flDamage, int bitsDamageType )
{
    if(m_fRagdoll && (bitsDamageType & DMG_BLAST))return 1;
	Vector vecDir;

	// grab the vector of the incoming attack. ( pretend that the inflictor is a little lower than it really is, so the body will tend to fly upward a bit).
	vecDir = Vector( 0, 0, 0 );
	if( !FNullEnt( pevInflictor ) )
	{
		CBaseEntity *pInflictor = CBaseEntity::Instance( pevInflictor );
		if( pInflictor )
		{
			vecDir = ( pInflictor->Center() - Vector ( 0.0f, 0.0f, 10.0f ) - Center() ).Normalize();
			vecDir = g_vecAttackDir = vecDir.Normalize();
		}
	}

#if 0// turn this back on when the bounding box issues are resolved.

	pev->flags &= ~FL_ONGROUND;
	pev->origin.z += 1.0f;

	// let the damage scoot the corpse around a bit.
	if( !FNullEnt( pevInflictor ) && ( pevAttacker->solid != SOLID_TRIGGER ) )
	{
		pev->velocity = pev->velocity + vecDir * -DamageForce( flDamage );
	}
#endif
	// kill the corpse if enough damage was done to destroy the corpse and the damage is of a type that is allowed to destroy the corpse.
	if( bitsDamageType & DMG_GIB_CORPSE )
	{
		if( pev->health <= flDamage )
		{
			pev->health = -50;
			Killed( pevAttacker, GIB_ALWAYS );
			return 0;
		}
		// Accumulate corpse gibbing damage, so you can gib with multiple hits
		pev->health -= flDamage * 0.1f;
	}

	return 1;
}

float CBaseMonster::DamageForce( float damage )
{ 
	float force = damage * ( ( 32.0f * 32.0f * 72.0f ) / ( pev->size.x * pev->size.y * pev->size.z ) ) * 5.0f;

	if( force > 1000.0f ) 
	{
		force = 1000.0f;
	}

	return force;
}

//
// RadiusDamage - this entity is exploding, or otherwise needs to inflict damage upon entities within a certain range.
// 
// only damage ents that can clearly be seen by the explosion!
extern int gmsgWaterSplash;

static BOOL IsLiquidPoint( const Vector &p )
{
	const int c = UTIL_PointContents( p );
	return c == CONTENTS_WATER || c == CONTENTS_SLIME;
}

static void SendWaterSplash( const Vector &surface, float strength )
{
	if( !gmsgWaterSplash )
		return;
	// to everyone: a point on the surface is often in the water's leaf, which the map's vis
	// treats as a wall, so a PVS message from it would not reach a player above the water
	MESSAGE_BEGIN( MSG_BROADCAST, gmsgWaterSplash );
		WRITE_COORD( surface.x );
		WRITE_COORD( surface.y );
		WRITE_COORD( surface.z );
		WRITE_BYTE( (int)Q_max( 1.0f, Q_min( 255.0f, strength * 40.0f )));
	MESSAGE_END();
}

// a shot from the air that ends in water splashes where it went in
void WaterSplash_Line( const Vector &from, const Vector &to, float strength )
{
	Vector dry = from, wet = to;
	// the water of a map from Blender may end a little above the ground
	if( !IsLiquidPoint( wet ))
		wet = to - ( to - from ).Normalize() * 4.0f;
	if( IsLiquidPoint( from ) || !IsLiquidPoint( wet ))
		return;
	for( int i = 0; i < 14; ++i )
	{
		const Vector mid = ( dry + wet ) * 0.5f;
		if( IsLiquidPoint( mid ))
			wet = mid;
		else
			dry = mid;
	}
	SendWaterSplash(( dry + wet ) * 0.5f, strength );
}

// a blast at or near the surface throws up a column
void WaterSplash_Blast( const Vector &center, float damage )
{
	const float reach = Q_min( 96.0f, 24.0f + damage * 0.3f );
	Vector dry, wet;
	if( IsLiquidPoint( center ))
	{
		const Vector top = center + Vector( 0, 0, reach );
		if( IsLiquidPoint( top ))
			return; // too deep: only bubbles
		dry = top; wet = center;
	}
	else
	{
		const Vector bottom = center - Vector( 0, 0, reach );
		if( !IsLiquidPoint( bottom ))
			return;
		dry = center; wet = bottom;
	}
	for( int i = 0; i < 12; ++i )
	{
		const Vector mid = ( dry + wet ) * 0.5f;
		if( IsLiquidPoint( mid ))
			wet = mid;
		else
			dry = mid;
	}
	SendWaterSplash(( dry + wet ) * 0.5f, Q_min( 4.0f, 1.5f + damage / 80.0f ));
}

void RadiusDamage( Vector vecSrc, entvars_t *pevInflictor, entvars_t *pevAttacker, float flDamage, float flRadius, int iClassIgnore, int bitsDamageType )
{
	if( bitsDamageType & DMG_BLAST )
		WaterSplash_Blast( vecSrc, flDamage );
	if( bitsDamageType & DMG_BLAST )
		Fire_Blast( vecSrc, flRadius, CBaseEntity::Instance( pevAttacker ));
    if((bitsDamageType & DMG_BLAST) && flDamage>0 && flRadius>0 && !g_pGameRules->IsMultiplayer()) {
        char command[192];
        snprintf(command,sizeof(command),"ragdoll_blast %g %g %g %g %g\n",vecSrc.x,vecSrc.y,vecSrc.z+1,flRadius,Q_min(1800.0f,flDamage*12));
        SERVER_COMMAND(command);
    }
	CBaseEntity *pEntity = NULL;
	TraceResult	tr;
	float		flAdjustedDamage, falloff;
	Vector		vecSpot;

	if( flRadius )
		falloff = flDamage / flRadius;
	else
		falloff = 1.0f;

	int bInWater = ( UTIL_PointContents( vecSrc ) == CONTENTS_WATER );

	vecSrc.z += 1.0f;// in case grenade is lying on the ground

	if( !pevAttacker )
		pevAttacker = pevInflictor;

	// iterate on all entities in the vicinity.
	while( ( pEntity = UTIL_FindEntityInSphere( pEntity, vecSrc, flRadius ) ) != NULL )
	{
        CBaseMonster *corpse=pEntity->MyMonsterPointer();
        if((bitsDamageType & DMG_BLAST) && corpse && corpse->m_fRagdoll)continue;
		if( pEntity->pev->takedamage != DAMAGE_NO )
		{
			// UNDONE: this should check a damage mask, not an ignore
			if( iClassIgnore != CLASS_NONE && pEntity->Classify() == iClassIgnore )
			{
				// houndeyes don't hurt other houndeyes with their attack
				continue;
			}

			// blast's don't tavel into or out of water
			if( bInWater && pEntity->pev->waterlevel == 0 )
				continue;
			if( !bInWater && pEntity->pev->waterlevel == 3 )
				continue;

			vecSpot = pEntity->BodyTarget( vecSrc );

			UTIL_TraceLine( vecSrc, vecSpot, dont_ignore_monsters, ENT( pevInflictor ), &tr );

			if( tr.flFraction == 1.0f || tr.pHit == pEntity->edict() )
			{
				// the explosion can 'see' this entity, so hurt them!
				if( tr.fStartSolid )
				{
					// if we're stuck inside them, fixup the position and distance
					tr.vecEndPos = vecSrc;
					tr.flFraction = 0.0f;
				}

				// decrease damage for an ent that's farther from the bomb.
				flAdjustedDamage = ( vecSrc - tr.vecEndPos ).Length() * falloff;
				flAdjustedDamage = flDamage - flAdjustedDamage;

				if( flAdjustedDamage < 0.0f )
				{
					flAdjustedDamage = 0.0f;
				}

				// ALERT( at_console, "hit %s\n", STRING( pEntity->pev->classname ) );
				if( tr.flFraction != 1.0f )
				{
					ClearMultiDamage();
					pEntity->TraceAttack( pevInflictor, flAdjustedDamage, ( tr.vecEndPos - vecSrc ).Normalize(), &tr, bitsDamageType );
					ApplyMultiDamage( pevInflictor, pevAttacker );
				}
				else
				{
					pEntity->TakeDamage ( pevInflictor, pevAttacker, flAdjustedDamage, bitsDamageType );
				}
			}
		}
	}
}

void CBaseMonster::RadiusDamage( entvars_t *pevInflictor, entvars_t *pevAttacker, float flDamage, int iClassIgnore, int bitsDamageType )
{
	::RadiusDamage( pev->origin, pevInflictor, pevAttacker, flDamage, flDamage * 2.5f, iClassIgnore, bitsDamageType );
}

void CBaseMonster::RadiusDamage( Vector vecSrc, entvars_t *pevInflictor, entvars_t *pevAttacker, float flDamage, int iClassIgnore, int bitsDamageType )
{
	::RadiusDamage( vecSrc, pevInflictor, pevAttacker, flDamage, flDamage * 2.5f, iClassIgnore, bitsDamageType );
}

//=========================================================
// CheckTraceHullAttack - expects a length to trace, amount 
// of damage to do, and damage type. Returns a pointer to
// the damaged entity in case the monster wishes to do
// other stuff to the victim (punchangle, etc)
//
// Used for many contact-range melee attacks. Bites, claws, etc.
//=========================================================
CBaseEntity* CBaseMonster::CheckTraceHullAttack( float flDist, int iDamage, int iDmgType )
{
	TraceResult tr;

	if( IsPlayer() )
		UTIL_MakeVectors( pev->angles );
	else
		UTIL_MakeAimVectors( pev->angles );

	Vector vecStart = pev->origin;
	vecStart.z += pev->size.z * 0.5f;
	Vector vecEnd = vecStart + ( gpGlobals->v_forward * flDist );

	UTIL_TraceHull( vecStart, vecEnd, dont_ignore_monsters, head_hull, ENT( pev ), &tr );

	if( tr.pHit )
	{
		CBaseEntity *pEntity = CBaseEntity::Instance( tr.pHit );

		if( iDamage > 0 )
		{
			pEntity->TakeDamage( pev, pev, iDamage, iDmgType );
		}

		return pEntity;
	}

	return NULL;
}

//=========================================================
// FInViewCone - returns true is the passed ent is in
// the caller's forward view cone. The dot product is performed
// in 2d, making the view cone infinitely tall. 
//=========================================================
BOOL CBaseMonster::FInViewCone( CBaseEntity *pEntity )
{
	Vector2D	vec2LOS;
	float	flDot;

	UTIL_MakeVectors( pev->angles );

	vec2LOS = ( pEntity->pev->origin - pev->origin ).Make2D();
	vec2LOS = vec2LOS.Normalize();

	flDot = DotProduct( vec2LOS, gpGlobals->v_forward.Make2D() );

	if( flDot > m_flFieldOfView )
	{
		return TRUE;
	}
	else
	{
		return FALSE;
	}
}

//=========================================================
// FInViewCone - returns true is the passed vector is in
// the caller's forward view cone. The dot product is performed
// in 2d, making the view cone infinitely tall. 
//=========================================================
BOOL CBaseMonster::FInViewCone( Vector *pOrigin )
{
	Vector2D	vec2LOS;
	float		flDot;

	UTIL_MakeVectors( pev->angles );

	vec2LOS = ( *pOrigin - pev->origin ).Make2D();
	vec2LOS = vec2LOS.Normalize();

	flDot = DotProduct( vec2LOS, gpGlobals->v_forward.Make2D() );

	if( flDot > m_flFieldOfView )
	{
		return TRUE;
	}
	else
	{
		return FALSE;
	}
}

//=========================================================
// FVisible - returns true if a line can be traced from
// the caller's eyes to the target
//=========================================================
BOOL CBaseEntity::FVisible( CBaseEntity *pEntity )
{
	TraceResult tr;
	Vector		vecLookerOrigin;
	Vector		vecTargetOrigin;

	if( !pEntity )
		return FALSE;
	if( !pEntity->pev )
		return FALSE;

	if( FBitSet( pEntity->pev->flags, FL_NOTARGET ) )
		return FALSE;

	// don't look through water
	if( ( pev->waterlevel != 3 && pEntity->pev->waterlevel == 3 ) 
		|| ( pev->waterlevel == 3 && pEntity->pev->waterlevel == 0 ) )
		return FALSE;

	vecLookerOrigin = pev->origin + pev->view_ofs;//look through the caller's 'eyes'
	vecTargetOrigin = pEntity->EyePosition();

	UTIL_TraceLine( vecLookerOrigin, vecTargetOrigin, ignore_monsters, ignore_glass, ENT( pev )/*pentIgnore*/, &tr );

	if( tr.flFraction != 1.0f )
	{
		return FALSE;// Line of sight is not established
	}
	else
	{
		return TRUE;// line of sight is valid.
	}
}

//=========================================================
// FVisible - returns true if a line can be traced from
// the caller's eyes to the target vector
//=========================================================
BOOL CBaseEntity::FVisible( const Vector &vecOrigin )
{
	TraceResult tr;
	Vector		vecLookerOrigin;

	vecLookerOrigin = EyePosition();//look through the caller's 'eyes'

	UTIL_TraceLine( vecLookerOrigin, vecOrigin, ignore_monsters, ignore_glass, ENT( pev )/*pentIgnore*/, &tr );

	if( tr.flFraction != 1.0f )
	{
		return FALSE;// Line of sight is not established
	}
	else
	{
		return TRUE;// line of sight is valid.
	}
}

/*
================
TraceAttack
================
*/
void CBaseEntity::TraceAttack(entvars_t *pevAttacker, float flDamage, Vector vecDir, TraceResult *ptr, int bitsDamageType)
{
	Vector vecOrigin = ptr->vecEndPos - vecDir * 4.0f;

	if( pev->takedamage )
	{
		AddMultiDamage( pevAttacker, this, flDamage, bitsDamageType );

		int blood = BloodColor();

		if( blood != DONT_BLEED )
		{
			SpawnBlood( vecOrigin, blood, flDamage );// a little surface blood.
			TraceBleed( flDamage, vecDir, ptr, bitsDamageType );
		}
	}
}

/*
//=========================================================
// TraceAttack
//=========================================================
void CBaseMonster::TraceAttack( entvars_t *pevAttacker, float flDamage, Vector vecDir, TraceResult *ptr, int bitsDamageType )
{
	Vector vecOrigin = ptr->vecEndPos - vecDir * 4.0f;

	ALERT( at_console, "%d\n", ptr->iHitgroup );

	if( pev->takedamage )
	{
		AddMultiDamage( pevAttacker, this, flDamage, bitsDamageType );

		int blood = BloodColor();

		if( blood != DONT_BLEED )
		{
			SpawnBlood( vecOrigin, blood, flDamage );// a little surface blood.
		}
	}
}
*/

//=========================================================
// TraceAttack
//=========================================================
void CBaseMonster::TraceAttack( entvars_t *pevAttacker, float flDamage, Vector vecDir, TraceResult *ptr, int bitsDamageType )
{
    if (m_fRagdoll && !g_pGameRules->IsMultiplayer()) {
        // The engine traces actual moved corpse colliders. Apply a local visual
        // impulse without re-running death/headless logic or destroying the body.
        const float strength = Q_min(400.0f,Q_max(35.0f,flDamage*3.0f));
        const Vector kick = vecDir.Normalize()*strength;
        char command[256];
        snprintf(command,sizeof(command),"ragdoll_impulse %d %.3f %.3f %.3f %.3f %.3f %.3f\n",
            entindex(),ptr->vecEndPos.x,ptr->vecEndPos.y,ptr->vecEndPos.z,kick.x,kick.y,kick.z);
        SERVER_COMMAND(command);
        if (!SendImpactHit(this,ptr->vecEndPos,vecDir,flDamage,bitsDamageType) && BloodColor()!=DONT_BLEED)
            SpawnBlood(ptr->vecEndPos,BloodColor(),Q_min(flDamage,30.0f));
        return;
    }
	if( pev->takedamage )
	{
		const BOOL attackingPlayer = pevAttacker && ( pevAttacker->flags & FL_CLIENT );
		int hitGroup = ptr->iHitgroup;
		// melee (umbrella, axes, chainsaw) gets no headshot bonus: only bullets do
		if( attackingPlayer && hitGroup == HITGROUP_HEAD &&
			( bitsDamageType & ( DMG_CLUB | DMG_SLASH )) && !( bitsDamageType & DMG_BULLET ))
			hitGroup = HITGROUP_GENERIC;
		m_LastHitGroup = hitGroup;

		switch( hitGroup )
		{
		case HITGROUP_GENERIC:
			break;
		case HITGROUP_HEAD:
			flDamage *= gSkillData.monHead;
			break;
		case HITGROUP_CHEST:
			flDamage *= gSkillData.monChest;
			break;
		case HITGROUP_STOMACH:
			flDamage *= gSkillData.monStomach;
			break;
		case HITGROUP_LEFTARM:
		case HITGROUP_RIGHTARM:
			flDamage *= gSkillData.monArm;
			break;
		case HITGROUP_LEFTLEG:
		case HITGROUP_RIGHTLEG:
			flDamage *= gSkillData.monLeg;
			break;
		default:
			break;
		}


		if( m_flKillHitTime != gpGlobals->time )
		{
			m_flKillHitTime = gpGlobals->time;
			m_flKillHitDamage = 0.0f;
			m_vecKillHitDir = g_vecZero;
			m_vecKillHitPos = ptr->vecEndPos;
		}
		else if( flDamage > m_flKillHitDamage * 0.5f )
			m_vecKillHitPos = ( m_vecKillHitPos + ptr->vecEndPos ) * 0.5f;
		m_flKillHitDamage += flDamage;
		m_vecKillHitDir = m_vecKillHitDir + vecDir.Normalize() * flDamage;

		if( !SendImpactHit( this, ptr->vecEndPos, vecDir, flDamage, bitsDamageType ))
			SpawnBlood( ptr->vecEndPos, BloodColor(), flDamage );// a little surface blood.
		TraceBleed( flDamage, vecDir, ptr, bitsDamageType );
		AddMultiDamage( pevAttacker, this, flDamage, bitsDamageType );
	}
}

static void ResolveHitscanImpact(
	CBaseEntity *pShooter,
	entvars_t *pevAttacker,
	CBaseEntity *pTarget,
	const Vector &vecSrc,
	const Vector &vecEnd,
	const Vector &vecDirection,
	TraceResult &trace,
	int iBulletType,
	float flDamage,
	int bitsDamageType,
	int iEffects,
	bool fDeferImpact )
{
	if( !pTarget )
		return;

	if( fDeferImpact && QueueDelayedHitscanImpact(
		pShooter,
		pevAttacker,
		vecSrc,
		vecEnd,
		vecDirection,
		trace,
		iBulletType,
		flDamage,
		bitsDamageType,
		iEffects ) )
	{
		return;
	}

	// The normal immediate path still combines pellets. If queuing failed while
	// deferred impacts are enabled, resolve this one independently so it cannot
	// leak into a later pending hit's multidamage accumulator.
	if( fDeferImpact )
	{
		ClearMultiDamage();
		gMultiDamage.type = DMG_BULLET | DMG_NEVERGIB;
	}

	pTarget->TraceAttack( pevAttacker, flDamage, vecDirection, &trace, bitsDamageType );

	if( iEffects & DELAYED_HITSCAN_EFFECT_TEXTURE_SOUND )
		TEXTURETYPE_PlaySound( &trace, vecSrc, vecEnd, iBulletType );

	if( iEffects & DELAYED_HITSCAN_EFFECT_GUNSHOT_DECAL )
		DecalGunshot( &trace, iBulletType );
	if( iEffects & DELAYED_HITSCAN_EFFECT_TESLA_DECAL )
		DecalTeslaShot( &trace );

	if( ( iEffects & DELAYED_HITSCAN_EFFECT_GLASS_DECAL ) && !FNullEnt( trace.pHit ) && VARS( trace.pHit )->rendermode != 0 )
		UTIL_DecalTrace( &trace, DECAL_GLASSBREAK1 + RANDOM_LONG( 0, 2 ) );

	if( fDeferImpact || ( iEffects & DELAYED_HITSCAN_EFFECT_TESLA_ARC ) )
	{
		ApplyMultiDamage( pShooter->pev, pevAttacker );
		ClearMultiDamage();
	}

	if( iEffects & DELAYED_HITSCAN_EFFECT_TESLA_ARC )
		ApplyTeslaChainDamage( pShooter, pevAttacker, pTarget, trace.vecEndPos );
}

/*
================
FireBullets

Go to the trouble of combining multiple pellets into a single damage call.

This version is used by Monsters.
================
*/
void CBaseEntity::FireBullets( ULONG cShots, Vector vecSrc, Vector vecDirShooting, Vector vecSpread, float flDistance, int iBulletType, int iDamage, entvars_t *pevAttacker )
{
	TraceResult tr;
	Vector vecRight = gpGlobals->v_right;
	Vector vecUp = gpGlobals->v_up;

	if( pevAttacker == NULL )
		pevAttacker = pev;  // the default attacker is ourselves

	if( BallisticBulletsEnabled( iBulletType ) )
	{
		float flDamage;
		int bitsDamageType = DMG_BULLET | DMG_NEVERGIB;

		if( iDamage )
		{
			flDamage = iDamage;
		}
		else
		{
			switch( iBulletType )
			{
			case BULLET_MONSTER_MP5:
				flDamage = gSkillData.monDmgMP5;
				break;
			case BULLET_MONSTER_12MM:
				flDamage = gSkillData.monDmg12MM;
				break;
			default:
				flDamage = gSkillData.monDmg9MM;
				break;
			}
		}

		for( ULONG iShot = 1; iShot <= cShots; iShot++ )
		{
			float x, y, z;
			do
			{
				x = RANDOM_FLOAT( -0.5f, 0.5f ) + RANDOM_FLOAT( -0.5f, 0.5f );
				y = RANDOM_FLOAT( -0.5f, 0.5f ) + RANDOM_FLOAT( -0.5f, 0.5f );
				z = x * x + y * y;
			} while( z > 1.0f );

			Vector vecDir = vecDirShooting + x * vecSpread.x * vecRight + y * vecSpread.y * vecUp;
			SpawnBallisticBullet( this, pevAttacker, vecSrc, vecDir, flDistance, iBulletType, flDamage, bitsDamageType );
		}

		return;
	}

	const bool fDeferImpact = HitscanImpactDelayEnabled();
	if( !fDeferImpact )
	{
		ClearMultiDamage();
		gMultiDamage.type = DMG_BULLET | DMG_NEVERGIB;
	}

	for( ULONG iShot = 1; iShot <= cShots; iShot++ )
	{
		// get circular gaussian spread
		float x, y, z;
		do {
			x = RANDOM_FLOAT( -0.5f, 0.5f ) + RANDOM_FLOAT( -0.5f, 0.5f );
			y = RANDOM_FLOAT( -0.5f, 0.5f ) + RANDOM_FLOAT( -0.5f, 0.5f );
			z = x * x + y * y;
		} while (z > 1);

		Vector vecDir = vecDirShooting +
						x * vecSpread.x * vecRight +
						y * vecSpread.y * vecUp;
		Vector vecEnd;

		vecEnd = vecSrc + vecDir * flDistance;
		UTIL_TraceLine( vecSrc, vecEnd, dont_ignore_monsters, ENT( pev )/*pentIgnore*/, &tr );
		WaterSplash_Line( vecSrc, tr.vecEndPos, 0.3f );

		Vector vecTracerSrc;

		if( IsPlayer() )
		{
			// adjust tracer position for player
			vecTracerSrc = vecSrc + Vector( 0.0f, 0.0f, -4.0f ) + gpGlobals->v_right * 2.0f + gpGlobals->v_forward * 16.0f;
		}
		else
		{
			vecTracerSrc = vecSrc;
		}

		MESSAGE_BEGIN( MSG_PAS, SVC_TEMPENTITY, vecTracerSrc );
			WRITE_BYTE( TE_TRACER );
			WRITE_COORD( vecTracerSrc.x );
			WRITE_COORD( vecTracerSrc.y );
			WRITE_COORD( vecTracerSrc.z );
			WRITE_COORD( tr.vecEndPos.x );
			WRITE_COORD( tr.vecEndPos.y );
			WRITE_COORD( tr.vecEndPos.z );
		MESSAGE_END();

		// The trace and tracer happen now. Damage and impact presentation use this
		// exact stored result after the distance-scaled travel delay.
		if( tr.flFraction != 1.0f )
		{
			CBaseEntity *pEntity = CBaseEntity::Instance( tr.pHit );
			float flDamage = 0.0f;
			int bitsDamageType = DMG_BULLET | DMG_NEVERGIB;
			int iEffects = DELAYED_HITSCAN_EFFECT_TEXTURE_SOUND | DELAYED_HITSCAN_EFFECT_GUNSHOT_DECAL;

			if( iDamage )
			{
				flDamage = iDamage;
			} 
			else switch( iBulletType )
			{
			default:
			case BULLET_MONSTER_9MM:
				flDamage = gSkillData.monDmg9MM;
				break;
			case BULLET_MONSTER_MP5:
				flDamage = gSkillData.monDmgMP5;
				break;
			case BULLET_MONSTER_12MM:
				flDamage = gSkillData.monDmg12MM;
				break;
			case BULLET_NONE: // FIX
				flDamage = 50.0f;
				bitsDamageType = DMG_CLUB;
				iEffects = DELAYED_HITSCAN_EFFECT_TEXTURE_SOUND | DELAYED_HITSCAN_EFFECT_GLASS_DECAL;
				break;
			}

			ResolveHitscanImpact( this, pevAttacker, pEntity, vecSrc, vecEnd, vecDir, tr,
				iBulletType, flDamage, bitsDamageType, iEffects, fDeferImpact );
		}
		// make bullet trails
		UTIL_BubbleTrail( vecSrc, tr.vecEndPos, (int)( ( flDistance * tr.flFraction ) / 64.0f ) );
	}
	if( !fDeferImpact )
		ApplyMultiDamage( pev, pevAttacker );
}

/*
================
FireBullets

Go to the trouble of combining multiple pellets into a single damage call.

This version is used by Players, uses the random seed generator to sync client and server side shots.
================
*/
Vector CBaseEntity::FireBulletsPlayer( ULONG cShots, Vector vecSrc, Vector vecDirShooting, Vector vecSpread, float flDistance, int iBulletType, float iDamage, entvars_t *pevAttacker, int shared_rand, int rosterTrail )
{
	// Roster guns provide explicit damage, including zero. Legacy callers use zero as a default sentinel.
	TraceResult tr;
	Vector vecRight = gpGlobals->v_right;
	Vector vecUp = gpGlobals->v_up;
	float x = 0.0f, y = 0.0f;
	//float z;

	if( pevAttacker == NULL )
		pevAttacker = pev;  // the default attacker is ourselves

	if( BallisticBulletsEnabled( iBulletType ) )
	{
		float flDamage;
		int bitsDamageType = DMG_BULLET | DMG_NEVERGIB;
		if( rosterTrail == 2 )
			bitsDamageType |= DMG_SHOCK;

		if( iDamage || rosterTrail )
		{
			flDamage = iDamage;
		}
		else
		{
			switch( iBulletType )
			{
			case BULLET_PLAYER_MP5:
				flDamage = gSkillData.plrDmgMP5;
				break;
			case BULLET_PLAYER_BUCKSHOT:
				flDamage = gSkillData.plrDmgBuckshot;
				break;
			case BULLET_PLAYER_357:
				flDamage = gSkillData.plrDmg357;
				break;
			default:
				flDamage = gSkillData.plrDmg9MM;
				break;
			}
		}

		for( ULONG iShot = 1; iShot <= cShots; iShot++ )
		{
			x = UTIL_SharedRandomFloat( shared_rand + iShot, -0.5f, 0.5f ) + UTIL_SharedRandomFloat( shared_rand + ( 1 + iShot ), -0.5f, 0.5f );
			y = UTIL_SharedRandomFloat( shared_rand + ( 2 + iShot ), -0.5f, 0.5f ) + UTIL_SharedRandomFloat( shared_rand + ( 3 + iShot ), -0.5f, 0.5f );

			Vector vecDir = vecDirShooting + x * vecSpread.x * vecRight + y * vecSpread.y * vecUp;
			SpawnBallisticBullet( this, pevAttacker, vecSrc, vecDir, flDistance, iBulletType, flDamage, bitsDamageType );
		}

		return Vector( x * vecSpread.x, y * vecSpread.y, 0.0f );
	}

	const bool fDeferImpact = HitscanImpactDelayEnabled();
	if( !fDeferImpact )
	{
		ClearMultiDamage();
		gMultiDamage.type = DMG_BULLET | DMG_NEVERGIB;
	}

	for( ULONG iShot = 1; iShot <= cShots; iShot++ )
	{
		//Use player's random seed.
		// get circular gaussian spread
		x = UTIL_SharedRandomFloat( shared_rand + iShot, -0.5f, 0.5f ) + UTIL_SharedRandomFloat( shared_rand + ( 1 + iShot ) , -0.5f, 0.5f );
		y = UTIL_SharedRandomFloat( shared_rand + ( 2 + iShot ), -0.5f, 0.5f ) + UTIL_SharedRandomFloat( shared_rand + ( 3 + iShot ), -0.5f, 0.5f );
		//z = x * x + y * y;

		Vector vecDir = vecDirShooting +
						x * vecSpread.x * vecRight +
						y * vecSpread.y * vecUp;
		Vector vecEnd;

		vecEnd = vecSrc + vecDir * flDistance;
		UTIL_TraceLine( vecSrc, vecEnd, dont_ignore_monsters, ENT( pev )/*pentIgnore*/, &tr );
		WaterSplash_Line( vecSrc, tr.vecEndPos, 0.3f );

		// Roster weapons do not run the legacy client firing events. Send the
		// authoritative endpoint for each pellet, using the existing client tracer.
		const int trailMessage = rosterTrail == 2 ? gmsgTeslaShot : gmsgRosterTrail;
		if( rosterTrail && trailMessage )
		{
			MESSAGE_BEGIN( MSG_PAS, trailMessage, vecSrc );
				WRITE_BYTE( entindex() );
				WRITE_COORD( vecSrc.x ); WRITE_COORD( vecSrc.y ); WRITE_COORD( vecSrc.z );
				WRITE_COORD( tr.vecEndPos.x ); WRITE_COORD( tr.vecEndPos.y ); WRITE_COORD( tr.vecEndPos.z );
				if( trailMessage == gmsgRosterTrail )
					WRITE_BYTE( iBulletType ); // the client's smoke trail strength
			MESSAGE_END();
		}
		// The event-side tracer is immediate. The server keeps this authoritative
		// result for damage and hit feedback after the simulated travel time.
		if( tr.flFraction != 1.0f )
		{
			CBaseEntity *pEntity = CBaseEntity::Instance( tr.pHit );
			float flDamage = 0.0f;
			int bitsDamageType = DMG_BULLET | DMG_NEVERGIB;
			int iEffects = DELAYED_HITSCAN_EFFECT_NONE;

			if( iDamage || rosterTrail )
			{
				flDamage = iDamage;
				iEffects = DELAYED_HITSCAN_EFFECT_TEXTURE_SOUND | DELAYED_HITSCAN_EFFECT_GUNSHOT_DECAL;
				if( rosterTrail == 2 )
				{
					bitsDamageType |= DMG_SHOCK;
					iEffects = DELAYED_HITSCAN_EFFECT_TEXTURE_SOUND |
						DELAYED_HITSCAN_EFFECT_TESLA_DECAL |
						DELAYED_HITSCAN_EFFECT_TESLA_ARC;
				}
			} 
			else switch( iBulletType )
			{
			default:
			case BULLET_PLAYER_9MM:
				flDamage = gSkillData.plrDmg9MM;
				break;
			case BULLET_PLAYER_MP5:
				flDamage = gSkillData.plrDmgMP5;
				break;
			case BULLET_PLAYER_BUCKSHOT:
				flDamage = gSkillData.plrDmgBuckshot;
				break;
			case BULLET_PLAYER_357:
				flDamage = gSkillData.plrDmg357;
				break;
			case BULLET_NONE: // FIX
				flDamage = 50.0f;
				bitsDamageType = DMG_CLUB;
				iEffects = DELAYED_HITSCAN_EFFECT_TEXTURE_SOUND | DELAYED_HITSCAN_EFFECT_GLASS_DECAL;
				break;
			}

			ResolveHitscanImpact( this, pevAttacker, pEntity, vecSrc, vecEnd, vecDir, tr,
				iBulletType, flDamage, bitsDamageType, iEffects, fDeferImpact );
		}
		// make bullet trails
		UTIL_BubbleTrail( vecSrc, tr.vecEndPos, (int)( ( flDistance * tr.flFraction ) / 64.0f ) );
	}
	if( !fDeferImpact )
		ApplyMultiDamage( pev, pevAttacker );

	return Vector( x * vecSpread.x, y * vecSpread.y, 0.0 );
}

void CBaseEntity::TraceBleed( float flDamage, Vector vecDir, TraceResult *ptr, int bitsDamageType )
{
	if( BloodColor() == DONT_BLEED )
		return;

	if( flDamage == 0 )
		return;

	if( !( bitsDamageType & ( DMG_CRUSH | DMG_BULLET | DMG_SLASH | DMG_BLAST | DMG_CLUB | DMG_MORTAR ) ) )
		return;

	// make blood decal on the wall! 
	TraceResult Bloodtr;
	Vector vecTraceDir; 
	float flNoise;
	int cCount;
	int i;

/*
	if( !IsAlive() )
	{
		// dealing with a dead monster. 
		if( pev->max_health <= 0 )
		{
			// no blood decal for a monster that has already decalled its limit.
			return; 
		}
		else
		{
			pev->max_health--;
		}
	}
*/
	if( flDamage < 10.0f )
	{
		flNoise = 0.1f;
		cCount = 1;
	}
	else if( flDamage < 25.0f )
	{
		flNoise = 0.2f;
		cCount = 2;
	}
	else
	{
		flNoise = 0.3f;
		cCount = 4;
	}

	for( i = 0; i < cCount; i++ )
	{
		vecTraceDir = vecDir * -1.0f;// trace in the opposite direction the shot came from (the direction the shot is going)

		vecTraceDir.x += RANDOM_FLOAT( -flNoise, flNoise );
		vecTraceDir.y += RANDOM_FLOAT( -flNoise, flNoise );
		vecTraceDir.z += RANDOM_FLOAT( -flNoise, flNoise );

		UTIL_TraceLine( ptr->vecEndPos, ptr->vecEndPos + vecTraceDir * -172.0f, ignore_monsters, ENT( pev ), &Bloodtr );

		if( Bloodtr.flFraction != 1.0f )
		{
			UTIL_BloodDecalTrace( &Bloodtr, BloodColor() );
		}
	}
}

//=========================================================
//=========================================================
void CBaseMonster::MakeDamageBloodDecal( int cCount, float flNoise, TraceResult *ptr, const Vector &vecDir )
{
	// make blood decal on the wall! 
	TraceResult Bloodtr;
	Vector vecTraceDir; 
	int i;

	if( !IsAlive() )
	{
		// dealing with a dead monster. 
		if( pev->max_health <= 0 )
		{
			// no blood decal for a monster that has already decalled its limit.
			return; 
		}
		else
		{
			pev->max_health--;
		}
	}

	for( i = 0; i < cCount; i++ )
	{
		vecTraceDir = vecDir;

		vecTraceDir.x += RANDOM_FLOAT( -flNoise, flNoise );
		vecTraceDir.y += RANDOM_FLOAT( -flNoise, flNoise );
		vecTraceDir.z += RANDOM_FLOAT( -flNoise, flNoise );

		UTIL_TraceLine( ptr->vecEndPos, ptr->vecEndPos + vecTraceDir * 172.0f, ignore_monsters, ENT( pev ), &Bloodtr );

/*
		MESSAGE_BEGIN( MSG_BROADCAST, SVC_TEMPENTITY );
			WRITE_BYTE( TE_SHOWLINE);
			WRITE_COORD( ptr->vecEndPos.x );
			WRITE_COORD( ptr->vecEndPos.y );
			WRITE_COORD( ptr->vecEndPos.z );

			WRITE_COORD( Bloodtr.vecEndPos.x );
			WRITE_COORD( Bloodtr.vecEndPos.y );
			WRITE_COORD( Bloodtr.vecEndPos.z );
		MESSAGE_END();
*/

		if( Bloodtr.flFraction != 1.0f )
		{
			UTIL_BloodDecalTrace( &Bloodtr, BloodColor() );
		}
	}
}
