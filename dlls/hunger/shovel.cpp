/***
*
*	Copyright (c) 1996-2001, Valve LLC. All rights reserved.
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

#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "monsters.h"
#include "weapons.h"
#include "nodes.h"
#include "player.h"
#include "gamerules.h"

#define	SHOVEL_BODYHIT_VOLUME 128
#define	SHOVEL_WALLHIT_VOLUME 512
#define	SHOVEL_DRAW_INTERVAL ( 50.0f / 30.0f )
#define	SHOVEL_ATTACK_START_INTERVAL ( 26.0f / 30.0f )
#define	SHOVEL_ATTACK_IDLE_INTERVAL ( 1.0f / 30.0f )
#define	SHOVEL_ATTACK_SWING_INTERVAL ( 54.0f / 30.0f )
#define	SHOVEL_ATTACK_SWING_DAMAGE_DELAY ( 4.0f / 30.0f )
#define	SHOVEL_LIGHT_ATTACK_INTERVAL ( 27.0f / 32.0f )
#define	SHOVEL_LIGHT_ATTACK_DAMAGE_DELAY ( 8.0f / 32.0f )
#define	SHOVEL_PRIMARY_DAMAGE_SCALE 2.2f
#define	SHOVEL_LIGHT_DAMAGE_SCALE 1.0f
#define	SHOVEL_RANGE 56.0f
#define	SHOVEL_LIGHT_RANGE 72.0f
#define	SHOVEL_LIGHT_HITBOX_HALF_WIDTH 64.0f
#define	SHOVEL_LIGHT_HITBOX_HALF_HEIGHT 36.0f

extern void FindHullIntersection( const Vector &vecSrc, TraceResult &tr, float *mins, float *maxs, edict_t *pEntity );

LINK_ENTITY_TO_CLASS( weapon_th_shovel, CWeaponEinarShovel )

enum shovel_e
{
	SHOVEL_DRAW = 0,
	SHOVEL_ATTACK_START,
	SHOVEL_ATTACK_IDLE,
	SHOVEL_ATTACK_SWING,
	SHOVEL_LIGHT_ATTACK,
	SHOVEL_IDLE,
	SHOVEL_HOLSTER
};

enum shovel_attack_state
{
	SHOVEL_ATTACK_OFF = 0,
	SHOVEL_ATTACK_STARTING,
	SHOVEL_ATTACK_IDLE_QUEUED_SWING,
	SHOVEL_ATTACK_IDLING,
	SHOVEL_ATTACK_SWINGING,
	SHOVEL_ATTACK_LIGHT
};

static float ShovelDamage( BOOL fPrimary, float flDamageScale )
{
	float flDmg;

	if( g_pGameRules->IsMultiplayer() )
		flDmg = gSkillData.plrDmgMelee * ( fPrimary ? 1.6f : 1.2f );
	else
		flDmg = gSkillData.plrDmgMelee * ( fPrimary ? 1.2f : 1.0f );

	return flDmg * flDamageScale;
}

static BOOL PointInsideShovelHitbox( const Vector &vecPoint, const Vector &vecSrc, const Vector &vecForward, const Vector &vecRight, const Vector &vecUp, float flRange, float flHalfWidth, float flHalfHeight )
{
	const Vector vecCenter = vecSrc + vecForward * ( flRange * 0.5f );
	const Vector vecDelta = vecPoint - vecCenter;
	const float flForward = DotProduct( vecDelta, vecForward );
	const float flRight = DotProduct( vecDelta, vecRight );
	const float flUp = DotProduct( vecDelta, vecUp );

	return fabs( flForward ) <= flRange * 0.5f
		&& fabs( flRight ) <= flHalfWidth
		&& fabs( flUp ) <= flHalfHeight;
}

void CWeaponEinarShovel::Spawn()
{
	Precache();
	m_iId = WEAPON_SHOVEL;
	SET_MODEL( ENT( pev ), "models/weapons/world/w_shovel.mdl" );
	m_iClip = -1;
	m_fInAttack = SHOVEL_ATTACK_OFF;
	m_flAttackStateTime = 0.0f;

	FallInit();// get ready to fall down.
}

void CWeaponEinarShovel::Precache()
{
	PRECACHE_MODEL( "models/weapons/view/v_shovel.mdl" );
	PRECACHE_MODEL( "models/weapons/world/w_shovel.mdl" );
	PRECACHE_MODEL( "models/weapons/player/p_shovel.mdl" );

	PRECACHE_SOUND( "weapons/sledgehammer/sledgehammer_grab.wav" );
	PRECACHE_SOUND( "weapons/sledgehammer/sledgehammer_swing.wav" );
	PRECACHE_SOUND( "weapons/cbar_hit1.wav" );
	PRECACHE_SOUND( "weapons/cbar_hit2.wav" );
	PRECACHE_SOUND( "weapons/cbar_hitbod1.wav" );
	PRECACHE_SOUND( "weapons/cbar_hitbod2.wav" );
	PRECACHE_SOUND( "weapons/cbar_hitbod3.wav" );
	PRECACHE_SOUND( "weapons/cbar_miss1.wav" );

	PRECACHE_SOUND( "kelly/cbar_hitkelly1.wav" );
	PRECACHE_SOUND( "kelly/cbar_hitkelly2.wav" );
	PRECACHE_SOUND( "kelly/cbar_hitkelly3.wav" );
}

int CWeaponEinarShovel::GetItemInfo( ItemInfo *p )
{
	p->pszName = STRING( pev->classname );
	p->pszAmmo1 = NULL;
	p->iMaxAmmo1 = -1;
	p->pszAmmo2 = NULL;
	p->iMaxAmmo2 = -1;
	p->iMaxClip = WEAPON_NOCLIP;
	p->iSlot = 0;
	p->iPosition = 1;
	p->iId = WEAPON_SHOVEL;
	p->iWeight = SHOVEL_WEIGHT;
	return 1;
}

int CWeaponEinarShovel::AddToPlayer( CBasePlayer *pPlayer )
{
	if( CBasePlayerWeapon::AddToPlayer( pPlayer ) )
	{
		MESSAGE_BEGIN( MSG_ONE, gmsgWeapPickup, NULL, pPlayer->pev );
			WRITE_BYTE( m_iId );
		MESSAGE_END();
		return TRUE;
	}
	return FALSE;
}

BOOL CWeaponEinarShovel::Deploy()
{
	const BOOL result = DefaultDeploy( "models/weapons/view/v_shovel.mdl", "models/weapons/player/p_shovel.mdl", SHOVEL_DRAW, "crowbar" );
	if( result )
	{
		m_fInAttack = SHOVEL_ATTACK_OFF;
		m_flAttackStateTime = 0.0f;
		m_pPlayer->m_flNextAttack = UTIL_WeaponTimeBase() + SHOVEL_DRAW_INTERVAL;
#if MELEE_IDLE_ANIM
		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + SHOVEL_DRAW_INTERVAL;
#endif
	}
	return result;
}

void CWeaponEinarShovel::Holster( int skiplocal /* = 0 */ )
{
	SetThink( NULL );
	pev->nextthink = 0;
	m_fInAttack = SHOVEL_ATTACK_OFF;
	m_flAttackStateTime = 0.0f;
	m_pPlayer->m_flNextAttack = UTIL_WeaponTimeBase() + 0.5f;
	SendWeaponAnim( SHOVEL_HOLSTER );
}

void CWeaponEinarShovel::ItemPostFrame()
{
	UpdateSpreadRecovery();

	const float flNow = UTIL_WeaponTimeBase();
	const BOOL fPrimaryDown = ( m_pPlayer->pev->button & IN_ATTACK ) != 0;
	const BOOL fSecondaryDown = ( m_pPlayer->pev->button & IN_ATTACK2 ) != 0;

	if( m_fInAttack != SHOVEL_ATTACK_OFF )
	{
		AdvanceAttackState( fPrimaryDown );
		return;
	}

	if( fSecondaryDown )
	{
		if( m_flNextSecondaryAttack <= flNow )
		{
			SecondaryAttack();
			m_pPlayer->pev->button &= ~IN_ATTACK2;
		}
		return;
	}

	if( fPrimaryDown )
	{
		if( m_flNextPrimaryAttack <= flNow )
			PrimaryAttack();
		return;
	}

	m_fFireOnEmpty = FALSE;

	if( !IsUseable() && m_flNextPrimaryAttack < gpGlobals->time )
	{
		if( !( iFlags() & ITEM_FLAG_NOAUTOSWITCHEMPTY ) && g_pGameRules->GetNextBestWeapon( m_pPlayer, this ) )
		{
			m_flNextPrimaryAttack = gpGlobals->time + 0.3f;
			return;
		}
	}

	WeaponIdle();
}

void CWeaponEinarShovel::PrimaryAttack()
{
	const float flNow = UTIL_WeaponTimeBase();

	SendWeaponAnim( SHOVEL_ATTACK_START );
	m_pPlayer->SetAnimation( PLAYER_ATTACK1 );

	m_fInAttack = SHOVEL_ATTACK_STARTING;
	m_flAttackStateTime = flNow + SHOVEL_ATTACK_START_INTERVAL;
	m_flNextPrimaryAttack = m_flNextSecondaryAttack = m_flAttackStateTime;
#if MELEE_IDLE_ANIM
	m_flTimeWeaponIdle = m_flAttackStateTime;
#endif
}

void CWeaponEinarShovel::SecondaryAttack()
{
	const float flNow = UTIL_WeaponTimeBase();

	SendWeaponAnim( SHOVEL_LIGHT_ATTACK );
	m_pPlayer->SetAnimation( PLAYER_ATTACK1 );

	m_fInAttack = SHOVEL_ATTACK_LIGHT;
	m_flAttackStateTime = flNow + SHOVEL_LIGHT_ATTACK_INTERVAL;
	m_flNextPrimaryAttack = m_flNextSecondaryAttack = m_flAttackStateTime;
#if MELEE_IDLE_ANIM
	m_flTimeWeaponIdle = m_flAttackStateTime;
#endif

	SetThink( &CWeaponEinarShovel::SecondaryAttackImpact );
	pev->nextthink = gpGlobals->time + SHOVEL_LIGHT_ATTACK_DAMAGE_DELAY;
}

void CWeaponEinarShovel::AdvanceAttackState( BOOL fPrimaryDown )
{
	const float flNow = UTIL_WeaponTimeBase();

	switch( m_fInAttack )
	{
	case SHOVEL_ATTACK_STARTING:
		if( flNow < m_flAttackStateTime )
			return;

		SendWeaponAnim( SHOVEL_ATTACK_IDLE );
		if( fPrimaryDown )
		{
			m_fInAttack = SHOVEL_ATTACK_IDLING;
			m_flAttackStateTime = 0.0f;
			m_flNextPrimaryAttack = m_flNextSecondaryAttack = flNow + 0.1f;
#if MELEE_IDLE_ANIM
			m_flTimeWeaponIdle = flNow + 0.1f;
#endif
		}
		else
		{
			m_fInAttack = SHOVEL_ATTACK_IDLE_QUEUED_SWING;
			m_flAttackStateTime = flNow + SHOVEL_ATTACK_IDLE_INTERVAL;
			m_flNextPrimaryAttack = m_flNextSecondaryAttack = m_flAttackStateTime;
#if MELEE_IDLE_ANIM
			m_flTimeWeaponIdle = m_flAttackStateTime;
#endif
		}
		return;

	case SHOVEL_ATTACK_IDLE_QUEUED_SWING:
		if( flNow >= m_flAttackStateTime )
			StartPrimarySwing();
		return;

	case SHOVEL_ATTACK_IDLING:
		if( !fPrimaryDown )
			StartPrimarySwing();
		return;

	case SHOVEL_ATTACK_SWINGING:
	case SHOVEL_ATTACK_LIGHT:
		if( flNow >= m_flAttackStateTime )
			FinishAttackState();
		return;
	}
}

void CWeaponEinarShovel::StartPrimarySwing()
{
	const float flNow = UTIL_WeaponTimeBase();

	SendWeaponAnim( SHOVEL_ATTACK_SWING );
	m_pPlayer->SetAnimation( PLAYER_ATTACK1 );

	m_fInAttack = SHOVEL_ATTACK_SWINGING;
	m_flAttackStateTime = flNow + SHOVEL_ATTACK_SWING_INTERVAL;
	m_flNextPrimaryAttack = m_flNextSecondaryAttack = m_flAttackStateTime;
#if MELEE_IDLE_ANIM
	m_flTimeWeaponIdle = m_flAttackStateTime;
#endif

	SetThink( &CWeaponEinarShovel::SwingImpact );
	pev->nextthink = gpGlobals->time + SHOVEL_ATTACK_SWING_DAMAGE_DELAY;
}

void CWeaponEinarShovel::FinishAttackState()
{
	m_fInAttack = SHOVEL_ATTACK_OFF;
	m_flAttackStateTime = 0.0f;
	m_flNextPrimaryAttack = m_flNextSecondaryAttack = UTIL_WeaponTimeBase();
}

void CWeaponEinarShovel::Smack()
{
	DecalGunshot( &m_trHit, BULLET_PLAYER_MELEE );
}

void CWeaponEinarShovel::SwingImpact()
{
	SetThink( NULL );
	pev->nextthink = 0;
	Swing();
}

void CWeaponEinarShovel::SecondaryAttackImpact()
{
	SetThink( NULL );
	pev->nextthink = 0;
	SendMeleeFeedback( m_pPlayer, MELEE_FEEDBACK_SHOVEL_SECONDARY );
	if( !LightSwing() )
		EMIT_SOUND_DYN( ENT( m_pPlayer->pev ), CHAN_WEAPON, "weapons/cbar_miss1.wav", 1, ATTN_NORM, 0, 94 + RANDOM_LONG( 0, 0xF ) );
}

void CWeaponEinarShovel::Swing()
{
	SendMeleeFeedback( m_pPlayer, MELEE_FEEDBACK_SHOVEL_PRIMARY );
	ShovelAttack( TRUE, SHOVEL_PRIMARY_DAMAGE_SCALE, SHOVEL_RANGE, SHOVEL_LIGHT_RANGE, SHOVEL_LIGHT_HITBOX_HALF_WIDTH, SHOVEL_LIGHT_HITBOX_HALF_HEIGHT );
}

BOOL CWeaponEinarShovel::FindShovelDecalTrace( TraceResult &tr, Vector &vecSrc, Vector &vecEnd, float flRange )
{
	UTIL_MakeVectors( m_pPlayer->pev->v_angle );
	vecSrc = m_pPlayer->GetGunPosition();
	vecEnd = vecSrc + gpGlobals->v_forward * flRange;

	memset( &tr, 0, sizeof( tr ) );
	tr.flFraction = 1.0f;

	TraceResult candidate;
	UTIL_TraceLine( vecSrc, vecEnd, dont_ignore_monsters, ENT( m_pPlayer->pev ), &candidate );
	if( candidate.flFraction < tr.flFraction )
		tr = candidate;

#if !CLIENT_DLL
	if( tr.flFraction >= 1.0f )
	{
		UTIL_TraceHull( vecSrc, vecEnd, dont_ignore_monsters, head_hull, ENT( m_pPlayer->pev ), &candidate );
		if( candidate.flFraction < tr.flFraction )
		{
			CBaseEntity *pHit = CBaseEntity::Instance( candidate.pHit );
			if( !pHit || pHit->IsBSPModel() )
				FindHullIntersection( vecSrc, candidate, VEC_DUCK_HULL_MIN, VEC_DUCK_HULL_MAX, m_pPlayer->edict() );
			tr = candidate;
		}
	}
#endif

	return tr.flFraction < 1.0f;
}

BOOL CWeaponEinarShovel::EntityIntersectsShovelHitbox( CBaseEntity *pEntity, const Vector &vecSrc, const Vector &vecForward, const Vector &vecRight, const Vector &vecUp, float flRange, float flHalfWidth, float flHalfHeight )
{
	if( !pEntity )
		return FALSE;

	if( PointInsideShovelHitbox( pEntity->Center(), vecSrc, vecForward, vecRight, vecUp, flRange, flHalfWidth, flHalfHeight )
		|| PointInsideShovelHitbox( pEntity->BodyTarget( vecSrc ), vecSrc, vecForward, vecRight, vecUp, flRange, flHalfWidth, flHalfHeight )
		|| PointInsideShovelHitbox( pEntity->pev->origin, vecSrc, vecForward, vecRight, vecUp, flRange, flHalfWidth, flHalfHeight ) )
		return TRUE;

	const Vector vecCenter = vecSrc + vecForward * ( flRange * 0.5f );
	if( vecCenter.x >= pEntity->pev->absmin.x && vecCenter.x <= pEntity->pev->absmax.x
		&& vecCenter.y >= pEntity->pev->absmin.y && vecCenter.y <= pEntity->pev->absmax.y
		&& vecCenter.z >= pEntity->pev->absmin.z && vecCenter.z <= pEntity->pev->absmax.z )
		return TRUE;

	for( int x = 0; x < 2; ++x )
	{
		for( int y = 0; y < 2; ++y )
		{
			for( int z = 0; z < 2; ++z )
			{
				const Vector vecCorner(
					x ? pEntity->pev->absmax.x : pEntity->pev->absmin.x,
					y ? pEntity->pev->absmax.y : pEntity->pev->absmin.y,
					z ? pEntity->pev->absmax.z : pEntity->pev->absmin.z );

				if( PointInsideShovelHitbox( vecCorner, vecSrc, vecForward, vecRight, vecUp, flRange, flHalfWidth, flHalfHeight ) )
					return TRUE;
			}
		}
	}

	return FALSE;
}

BOOL CWeaponEinarShovel::IsEntityVisibleToShovelHitbox( CBaseEntity *pEntity, const Vector &vecSrc )
{
	if( !pEntity )
		return FALSE;

	TraceResult tr;
	UTIL_TraceLine( vecSrc, pEntity->BodyTarget( vecSrc ), ignore_monsters, ENT( m_pPlayer->pev ), &tr );

	return tr.flFraction >= 1.0f || tr.pHit == ENT( pEntity->pev ) || tr.fStartSolid;
}

BOOL CWeaponEinarShovel::ShovelAttack( BOOL fPrimary, float flDamageScale, float flTraceRange, float flHitboxRange, float flHitboxHalfWidth, float flHitboxHalfHeight )
{
	Vector vecSrc;
	Vector vecEnd;
	TraceResult tr;
	const BOOL fHitDecalTrace = FindShovelDecalTrace( tr, vecSrc, vecEnd, flTraceRange );
	BOOL fHitBody = FALSE;

#if !CLIENT_DLL
	float flVol = 1.0f;
	BOOL fHitSkeleton = FALSE;

	UTIL_MakeVectors( m_pPlayer->pev->v_angle );
	const Vector vecForward = gpGlobals->v_forward;
	const Vector vecRight = gpGlobals->v_right;
	const Vector vecUp = gpGlobals->v_up;
	const Vector vecHitboxCenter = vecSrc + vecForward * ( flHitboxRange * 0.5f );
	const float flSearchRadius = sqrt( ( flHitboxRange * 0.5f ) * ( flHitboxRange * 0.5f )
		+ flHitboxHalfWidth * flHitboxHalfWidth
		+ flHitboxHalfHeight * flHitboxHalfHeight ) + 48.0f;
	const float flDmg = ShovelDamage( fPrimary, flDamageScale );

	CBaseEntity *pTraceEntity = fHitDecalTrace ? CBaseEntity::Instance( tr.pHit ) : NULL;
	if( pTraceEntity && pTraceEntity->pev->takedamage != DAMAGE_NO )
	{
		ClearMultiDamage();
		g_vecAttackDir = vecForward;
		pTraceEntity->TraceAttack( m_pPlayer->pev, flDmg, vecForward, &tr, DMG_CLUB );
		ApplyMultiDamage( m_pPlayer->pev, m_pPlayer->pev );

		if( pTraceEntity->Classify() != CLASS_NONE && pTraceEntity->Classify() != CLASS_MACHINE )
		{
			fHitBody = TRUE;
			fHitSkeleton |= pTraceEntity->Classify() == CLASS_SKELETON;
			m_pPlayer->m_iWeaponVolume = SHOVEL_BODYHIT_VOLUME;
			flVol = 0.1f;
		}
	}

	CBaseEntity *pEntity = NULL;
	while( ( pEntity = UTIL_FindEntityInSphere( pEntity, vecHitboxCenter, flSearchRadius ) ) != NULL )
	{
		if( pEntity == m_pPlayer || pEntity == pTraceEntity || pEntity->pev->takedamage == DAMAGE_NO )
			continue;

		if( !EntityIntersectsShovelHitbox( pEntity, vecSrc, vecForward, vecRight, vecUp, flHitboxRange, flHitboxHalfWidth, flHitboxHalfHeight ) )
			continue;

		if( !IsEntityVisibleToShovelHitbox( pEntity, vecSrc ) )
			continue;

		TraceResult hitTrace;
		memset( &hitTrace, 0, sizeof( hitTrace ) );
		hitTrace.flFraction = 1.0f;
		hitTrace.pHit = ENT( pEntity->pev );
		hitTrace.vecEndPos = pEntity->BodyTarget( vecSrc );
		hitTrace.iHitgroup = HITGROUP_GENERIC;

		ClearMultiDamage();
		g_vecAttackDir = vecForward;
		pEntity->TraceAttack( m_pPlayer->pev, flDmg, vecForward, &hitTrace, DMG_CLUB );
		ApplyMultiDamage( m_pPlayer->pev, m_pPlayer->pev );

		if( pEntity->Classify() != CLASS_NONE && pEntity->Classify() != CLASS_MACHINE )
		{
			fHitBody = TRUE;
			fHitSkeleton |= pEntity->Classify() == CLASS_SKELETON;
			m_pPlayer->m_iWeaponVolume = SHOVEL_BODYHIT_VOLUME;
			flVol = 0.1f;
		}
	}

	if( fHitBody )
	{
		if( fHitSkeleton )
		{
			switch( RANDOM_LONG( 0, 2 ) )
			{
			case 0:
				EMIT_SOUND( ENT( m_pPlayer->pev ), CHAN_ITEM, "kelly/cbar_hitkelly1.wav", 1, ATTN_NORM );
				break;
			case 1:
				EMIT_SOUND( ENT( m_pPlayer->pev ), CHAN_ITEM, "kelly/cbar_hitkelly2.wav", 1, ATTN_NORM );
				break;
			case 2:
				EMIT_SOUND( ENT( m_pPlayer->pev ), CHAN_ITEM, "kelly/cbar_hitkelly3.wav", 1, ATTN_NORM );
				break;
			}
		}
		else
		{
			switch( RANDOM_LONG( 0, 2 ) )
			{
			case 0:
				EMIT_SOUND( ENT( m_pPlayer->pev ), CHAN_ITEM, "weapons/cbar_hitbod1.wav", 1, ATTN_NORM );
				break;
			case 1:
				EMIT_SOUND( ENT( m_pPlayer->pev ), CHAN_ITEM, "weapons/cbar_hitbod2.wav", 1, ATTN_NORM );
				break;
			case 2:
				EMIT_SOUND( ENT( m_pPlayer->pev ), CHAN_ITEM, "weapons/cbar_hitbod3.wav", 1, ATTN_NORM );
				break;
			}
		}
	}

	CBaseEntity *pDecalEntity = fHitDecalTrace ? CBaseEntity::Instance( tr.pHit ) : NULL;
	const BOOL fHitWorld = fHitDecalTrace && ( !pDecalEntity || pDecalEntity->IsBSPModel() );

	if( fHitWorld )
	{
		float fvolbar = fHitBody ? 0.0f : TEXTURETYPE_PlaySound( &tr, vecSrc, vecSrc + ( vecEnd - vecSrc ) * 2.0f, BULLET_PLAYER_MELEE );

		if( g_pGameRules->IsMultiplayer() )
			fvolbar = 1.0f;

		if( !fHitBody )
		{
			switch( RANDOM_LONG( 0, 1 ) )
			{
			case 0:
				EMIT_SOUND_DYN( ENT( m_pPlayer->pev ), CHAN_ITEM, "weapons/cbar_hit1.wav", fvolbar, ATTN_NORM, 0, 98 + RANDOM_LONG( 0, 3 ) );
				break;
			case 1:
				EMIT_SOUND_DYN( ENT( m_pPlayer->pev ), CHAN_ITEM, "weapons/cbar_hit2.wav", fvolbar, ATTN_NORM, 0, 98 + RANDOM_LONG( 0, 3 ) );
				break;
			}
		}

		m_trHit = tr;
		SetThink( &CWeaponEinarShovel::Smack );
		pev->nextthink = gpGlobals->time + 0.2f;
	}

	m_pPlayer->m_iWeaponVolume = (int)( flVol * SHOVEL_WALLHIT_VOLUME );
#endif

	return fHitDecalTrace || fHitBody;
}

BOOL CWeaponEinarShovel::LightSwing()
{
	return ShovelAttack( FALSE, SHOVEL_LIGHT_DAMAGE_SCALE, SHOVEL_LIGHT_RANGE, SHOVEL_LIGHT_RANGE, SHOVEL_LIGHT_HITBOX_HALF_WIDTH, SHOVEL_LIGHT_HITBOX_HALF_HEIGHT );
}

#if MELEE_IDLE_ANIM
void CWeaponEinarShovel::WeaponIdle( void )
{
	if( m_flTimeWeaponIdle < UTIL_WeaponTimeBase() )
	{
		SendWeaponAnim( SHOVEL_IDLE );
		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + UTIL_SharedRandomFloat( m_pPlayer->random_seed, 10, 15 );
	}
}
#endif
