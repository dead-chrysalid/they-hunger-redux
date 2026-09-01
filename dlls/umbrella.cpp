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

#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "monsters.h"
#include "weapons.h"
#include "nodes.h"
#include "player.h"
#include "gamerules.h"
#include "pm_shared.h"

#define	UMBRELLA_BODYHIT_VOLUME 128
#define	UMBRELLA_WALLHIT_VOLUME 512
#define UMBRELLA_RANGE 48.0f
#define UMBRELLA_DAMAGE_SCALE 1.3f
#define UMBRELLA_DRAW_INTERVAL 1.0f
#define UMBRELLA_FIRST_DRAW_INTERVAL 2.5f
#define UMBRELLA_LIGHT_WINDUP_INTERVAL ( 12.0f / 34.0f )
#define UMBRELLA_LIGHT_HIT1_START_INTERVAL ( 5.0f / 27.0f )
#define UMBRELLA_LIGHT_HIT1_SWING_INTERVAL ( 4.0f / 46.0f )
#define UMBRELLA_LIGHT_HIT1_IMPACT_INTERVAL ( 10.0f / 34.0f )
#define UMBRELLA_LIGHT_HIT2_START_INTERVAL ( 4.0f / 27.0f )
#define UMBRELLA_LIGHT_HIT2_SWING_INTERVAL ( 5.0f / 46.0f )
#define UMBRELLA_LIGHT_HIT2_IMPACT_INTERVAL ( 8.0f / 34.0f )
#define UMBRELLA_LIGHT_COMBO_DELAY 0.35f
#define UMBRELLA_LIGHT_DRAW_INTERVAL ( 22.0f / 30.0f )
#define UMBRELLA_STRONG_START_INTERVAL ( 16.0f / 16.0f )
#define UMBRELLA_STRONG_HIT_START_INTERVAL ( 3.0f / 30.0f )
#define UMBRELLA_STRONG_HIT_SWING_INTERVAL ( 28.0f / 26.0f )
#define UMBRELLA_STRONG_HIT_IMPACT_INTERVAL ( 35.0f / 27.0f )
#define UMBRELLA_STRONG_DAMAGE_SCALE 1.7f
#define UMBRELLA_STRONG_SPEED_SCALE 0.7f
#define UMBRELLA_STRONG_BASE_SPEED_FALLBACK 210.0f
#define UMBRELLA_STRONG_FOV 90
#define UMBRELLA_STRONG_DASH_SPEED 240.0f
#define UMBRELLA_STRONG_DASH_DURATION 0.1f
#define UMBRELLA_FIDGET_INTERVAL_MIN 2.0f
#define UMBRELLA_FIDGET_INTERVAL_MAX 3.0f

LINK_ENTITY_TO_CLASS( weapon_umbrella, CUmbrella )
LINK_ENTITY_TO_CLASS( weapon_crowbar, CUmbrella ) // compatibility alias for existing maps and saves

enum umbrella_e
{
	UMBRELLA_IDLE = 0,
	UMBRELLA_DRAW,
	UMBRELLA_HOLSTER,
	UMBRELLA_FIDGET1,
	UMBRELLA_FIDGET2,
	UMBRELLA_FIDGET3,
	UMBRELLA_DRAW_FIRST,
	UMBRELLA_STRONG_START,
	UMBRELLA_STRONG_IDLE,
	UMBRELLA_STRONG_HIT_START,
	UMBRELLA_STRONG_HIT_SWING,
	UMBRELLA_STRONG_HIT_IMPACT,
	UMBRELLA_LIGHT_WINDUP,
	UMBRELLA_LIGHT_DRAW,
	UMBRELLA_LIGHT_HIT1_START,
	UMBRELLA_LIGHT_HIT1_SWING,
	UMBRELLA_LIGHT_HIT1_IMPACT,
	UMBRELLA_LIGHT_HIT2_START,
	UMBRELLA_LIGHT_HIT2_SWING,
	UMBRELLA_LIGHT_HIT2_IMPACT
};

enum umbrella_strong_state_e
{
	UMBRELLA_STRONG_STATE_OFF = 0,
	UMBRELLA_STRONG_STATE_STARTING,
	UMBRELLA_STRONG_STATE_HOLDING,
	UMBRELLA_STRONG_STATE_RELEASING
};

enum umbrella_light_state_e
{
	UMBRELLA_LIGHT_STATE_OFF = 0,
	UMBRELLA_LIGHT_STATE_WINDUP,
	UMBRELLA_LIGHT_STATE_HIT1_START,
	UMBRELLA_LIGHT_STATE_HIT1_RECOVERY,
	UMBRELLA_LIGHT_STATE_HIT2_START,
	UMBRELLA_LIGHT_STATE_HIT2_RECOVERY,
	UMBRELLA_LIGHT_STATE_HIT1_DELAY,
	UMBRELLA_LIGHT_STATE_HIT2_DELAY,
	UMBRELLA_LIGHT_STATE_DRAW
};

void CUmbrella::Spawn()
{
	Precache();
	pev->classname = MAKE_STRING( "weapon_umbrella" );
	m_iId = WEAPON_UMBRELLA;
	SET_MODEL( ENT( pev ), "models/weapons/world/w_umbrella.mdl" );
	m_iClip = -1;
	m_fPlayFirstDraw = FALSE;
	m_fCanFidget = FALSE;
	m_iStrongState = UMBRELLA_STRONG_STATE_OFF;
	m_fStrongQueuedRelease = FALSE;
	m_iLightState = UMBRELLA_LIGHT_STATE_OFF;
	m_fStrongMoveSlowApplied = FALSE;
	m_flStrongOldMaxSpeed = 0.0f;
	m_fStrongFOVApplied = FALSE;
	m_flStrongDashEndTime = 0.0f;
	m_vecStrongDashDir = Vector( 0, 0, 0 );

	FallInit();// get ready to fall down.
}

void CUmbrella::Precache( void )
{
	PRECACHE_MODEL( "models/weapons/view/v_umbrella.mdl" );
	PRECACHE_MODEL( "models/weapons/world/w_umbrella.mdl" );
	PRECACHE_MODEL( "models/weapons/player/p_crowbar.mdl" );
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

int CUmbrella::GetItemInfo( ItemInfo *p )
{
	p->pszName = "weapon_umbrella";
	p->pszAmmo1 = NULL;
	p->iMaxAmmo1 = -1;
	p->pszAmmo2 = NULL;
	p->iMaxAmmo2 = -1;
	p->iMaxClip = WEAPON_NOCLIP;
	p->iSlot = 0;
	p->iPosition = 0;
	p->iId = WEAPON_UMBRELLA;
	p->iWeight = UMBRELLA_WEIGHT;
	return 1;
}

int CUmbrella::AddToPlayer( CBasePlayer *pPlayer )
{
	if( CBasePlayerWeapon::AddToPlayer( pPlayer ) )
	{
		m_fPlayFirstDraw = TRUE;
		m_fCanFidget = FALSE;
		m_iStrongState = UMBRELLA_STRONG_STATE_OFF;
		m_fStrongQueuedRelease = FALSE;
		m_iLightState = UMBRELLA_LIGHT_STATE_OFF;
		m_fStrongMoveSlowApplied = FALSE;
		m_flStrongOldMaxSpeed = 0.0f;
		m_fStrongFOVApplied = FALSE;
		m_flStrongDashEndTime = 0.0f;
		m_vecStrongDashDir = Vector( 0, 0, 0 );

		MESSAGE_BEGIN( MSG_ONE, gmsgWeapPickup, NULL, pPlayer->pev );
			WRITE_BYTE( m_iId );
		MESSAGE_END();
		return TRUE;
	}
	return FALSE;
}

BOOL CUmbrella::Deploy()
{
	const BOOL fFirstDraw = m_fPlayFirstDraw;
	const int iAnim = fFirstDraw ? UMBRELLA_DRAW_FIRST : UMBRELLA_DRAW;
	const float flDeployTime = fFirstDraw ? UMBRELLA_FIRST_DRAW_INTERVAL : UMBRELLA_DRAW_INTERVAL;
	const BOOL result = DefaultDeploy( "models/weapons/view/v_umbrella.mdl", "models/weapons/player/p_crowbar.mdl", iAnim, "crowbar" );

	if( result )
	{
		ClearStrongChargeModifiers();
		m_fPlayFirstDraw = FALSE;
		m_fCanFidget = FALSE;
		m_iStrongState = UMBRELLA_STRONG_STATE_OFF;
		m_fStrongQueuedRelease = FALSE;
		m_iLightState = UMBRELLA_LIGHT_STATE_OFF;
		m_flStrongDashEndTime = 0.0f;
		m_vecStrongDashDir = Vector( 0, 0, 0 );
		m_pPlayer->m_flNextAttack = UTIL_WeaponTimeBase() + flDeployTime;
#if MELEE_IDLE_ANIM
		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + flDeployTime;
#endif
	}

	return result;
}

void CUmbrella::Holster( int skiplocal /* = 0 */ )
{
	ClearStrongChargeModifiers();
	SetThink( NULL );
	pev->nextthink = 0;
	m_fCanFidget = FALSE;
	m_iStrongState = UMBRELLA_STRONG_STATE_OFF;
	m_fStrongQueuedRelease = FALSE;
	m_iLightState = UMBRELLA_LIGHT_STATE_OFF;
	m_flStrongDashEndTime = 0.0f;
	m_vecStrongDashDir = Vector( 0, 0, 0 );
	m_pPlayer->m_flNextAttack = UTIL_WeaponTimeBase() + 0.5f;
	SendWeaponAnim( UMBRELLA_HOLSTER );
}

void FindHullIntersection( const Vector &vecSrc, TraceResult &tr, float *mins, float *maxs, edict_t *pEntity )
{
	int		i, j, k;
	float		distance;
	float		*minmaxs[2] = {mins, maxs};
	TraceResult	tmpTrace;
	Vector		vecHullEnd = tr.vecEndPos;
	Vector		vecEnd;

	distance = 1e6f;

	vecHullEnd = vecSrc + ( ( vecHullEnd - vecSrc ) * 2.0f );
	UTIL_TraceLine( vecSrc, vecHullEnd, dont_ignore_monsters, pEntity, &tmpTrace );
	if( tmpTrace.flFraction < 1.0f )
	{
		tr = tmpTrace;
		return;
	}

	for( i = 0; i < 2; i++ )
	{
		for( j = 0; j < 2; j++ )
		{
			for( k = 0; k < 2; k++ )
			{
				vecEnd.x = vecHullEnd.x + minmaxs[i][0];
				vecEnd.y = vecHullEnd.y + minmaxs[j][1];
				vecEnd.z = vecHullEnd.z + minmaxs[k][2];

				UTIL_TraceLine( vecSrc, vecEnd, dont_ignore_monsters, pEntity, &tmpTrace );
				if( tmpTrace.flFraction < 1.0f )
				{
					float thisDistance = ( tmpTrace.vecEndPos - vecSrc ).Length();
					if( thisDistance < distance )
					{
						tr = tmpTrace;
						distance = thisDistance;
					}
				}
			}
		}
	}
}

void CUmbrella::PrimaryAttack()
{
	if( m_iStrongState != UMBRELLA_STRONG_STATE_OFF || m_iLightState != UMBRELLA_LIGHT_STATE_OFF )
		return;

	const float flNow = UTIL_WeaponTimeBase();
	SendWeaponAnim( UMBRELLA_LIGHT_WINDUP );
	m_pPlayer->SetAnimation( PLAYER_ATTACK1 );

	m_iLightState = UMBRELLA_LIGHT_STATE_WINDUP;
	m_fCanFidget = FALSE;

	m_flNextPrimaryAttack = flNow + UMBRELLA_LIGHT_WINDUP_INTERVAL;
	m_flNextSecondaryAttack = m_flNextPrimaryAttack;
#if MELEE_IDLE_ANIM
	m_flTimeWeaponIdle = m_flNextPrimaryAttack;
#endif

#if !CLIENT_DLL
	SetThink( &CUmbrella::LightWindupComplete );
	pev->nextthink = gpGlobals->time + UMBRELLA_LIGHT_WINDUP_INTERVAL;
#endif
}

void CUmbrella::LightWindupComplete()
{
	SetThink( NULL );
	pev->nextthink = 0;

	if( m_iLightState != UMBRELLA_LIGHT_STATE_WINDUP )
		return;

	StartLightHit( 1 );
}

void CUmbrella::StartLightHit( int iHit )
{
	const float flNow = UTIL_WeaponTimeBase();
	const float flDelay = ( iHit == 2 ) ? UMBRELLA_LIGHT_HIT2_START_INTERVAL : UMBRELLA_LIGHT_HIT1_START_INTERVAL;

	SendWeaponAnim( ( iHit == 2 ) ? UMBRELLA_LIGHT_HIT2_START : UMBRELLA_LIGHT_HIT1_START );
	m_pPlayer->SetAnimation( PLAYER_ATTACK1 );

	m_iLightState = ( iHit == 2 ) ? UMBRELLA_LIGHT_STATE_HIT2_START : UMBRELLA_LIGHT_STATE_HIT1_START;
	m_fCanFidget = FALSE;
	m_flNextPrimaryAttack = flNow + flDelay;
	m_flNextSecondaryAttack = m_flNextPrimaryAttack;
#if MELEE_IDLE_ANIM
	m_flTimeWeaponIdle = m_flNextPrimaryAttack;
#endif

#if !CLIENT_DLL
	SetThink( &CUmbrella::LightSwingImpact );
	pev->nextthink = gpGlobals->time + flDelay;
#endif
}

void CUmbrella::LightSwingImpact()
{
	SetThink( NULL );
	pev->nextthink = 0;

	const BOOL fSecondHit = m_iLightState == UMBRELLA_LIGHT_STATE_HIT2_START;
	if( m_iLightState != UMBRELLA_LIGHT_STATE_HIT1_START && m_iLightState != UMBRELLA_LIGHT_STATE_HIT2_START )
		return;

	const BOOL fDidHit = Swing( FALSE, FALSE );
	if( !fDidHit )
		SendMeleeFeedback( m_pPlayer, MELEE_FEEDBACK_UMBRELLA_MISS );

	const float flRecoveryTime = fSecondHit ?
		( fDidHit ? UMBRELLA_LIGHT_HIT2_IMPACT_INTERVAL : UMBRELLA_LIGHT_HIT2_SWING_INTERVAL ) :
		( fDidHit ? UMBRELLA_LIGHT_HIT1_IMPACT_INTERVAL : UMBRELLA_LIGHT_HIT1_SWING_INTERVAL );

	SendWeaponAnim( fSecondHit ?
		( fDidHit ? UMBRELLA_LIGHT_HIT2_IMPACT : UMBRELLA_LIGHT_HIT2_SWING ) :
		( fDidHit ? UMBRELLA_LIGHT_HIT1_IMPACT : UMBRELLA_LIGHT_HIT1_SWING ) );

	m_iLightState = fSecondHit ? UMBRELLA_LIGHT_STATE_HIT2_RECOVERY : UMBRELLA_LIGHT_STATE_HIT1_RECOVERY;
	m_flNextPrimaryAttack = UTIL_WeaponTimeBase() + flRecoveryTime;
	m_flNextSecondaryAttack = m_flNextPrimaryAttack;
#if MELEE_IDLE_ANIM
	m_flTimeWeaponIdle = m_flNextPrimaryAttack;
#endif

#if !CLIENT_DLL
	SetThink( &CUmbrella::LightRecoveryComplete );
	pev->nextthink = gpGlobals->time + flRecoveryTime;
#endif
}

void CUmbrella::LightRecoveryComplete()
{
	SetThink( NULL );
	pev->nextthink = 0;

	if( m_iLightState != UMBRELLA_LIGHT_STATE_HIT1_RECOVERY && m_iLightState != UMBRELLA_LIGHT_STATE_HIT2_RECOVERY )
		return;

	if( m_pPlayer->pev->button & IN_ATTACK )
	{
		StartLightComboDelay( m_iLightState == UMBRELLA_LIGHT_STATE_HIT2_RECOVERY ? 2 : 1 );
		return;
	}

	StartLightDraw();
}

void CUmbrella::StartLightComboDelay( int iHit )
{
	const float flNow = UTIL_WeaponTimeBase();

	m_iLightState = ( iHit == 2 ) ? UMBRELLA_LIGHT_STATE_HIT2_DELAY : UMBRELLA_LIGHT_STATE_HIT1_DELAY;
	m_flNextPrimaryAttack = flNow + UMBRELLA_LIGHT_COMBO_DELAY;
	m_flNextSecondaryAttack = m_flNextPrimaryAttack;
#if MELEE_IDLE_ANIM
	m_flTimeWeaponIdle = m_flNextPrimaryAttack;
#endif

#if !CLIENT_DLL
	SetThink( &CUmbrella::LightComboDelayComplete );
	pev->nextthink = gpGlobals->time + UMBRELLA_LIGHT_COMBO_DELAY;
#endif
}

void CUmbrella::LightComboDelayComplete()
{
	SetThink( NULL );
	pev->nextthink = 0;

	if( m_iLightState != UMBRELLA_LIGHT_STATE_HIT1_DELAY && m_iLightState != UMBRELLA_LIGHT_STATE_HIT2_DELAY )
		return;

	if( m_pPlayer->pev->button & IN_ATTACK )
	{
		StartLightHit( m_iLightState == UMBRELLA_LIGHT_STATE_HIT2_DELAY ? 1 : 2 );
		return;
	}

	StartLightDraw();
}

void CUmbrella::StartLightDraw()
{
	const float flNow = UTIL_WeaponTimeBase();

	SendWeaponAnim( UMBRELLA_LIGHT_DRAW );
	m_iLightState = UMBRELLA_LIGHT_STATE_DRAW;
	m_flNextPrimaryAttack = flNow + UMBRELLA_LIGHT_DRAW_INTERVAL;
	m_flNextSecondaryAttack = m_flNextPrimaryAttack;
#if MELEE_IDLE_ANIM
	m_flTimeWeaponIdle = m_flNextPrimaryAttack;
#endif

#if !CLIENT_DLL
	SetThink( &CUmbrella::LightDrawComplete );
	pev->nextthink = gpGlobals->time + UMBRELLA_LIGHT_DRAW_INTERVAL;
#endif
}

void CUmbrella::LightDrawComplete()
{
	SetThink( NULL );
	pev->nextthink = 0;

	if( m_iLightState != UMBRELLA_LIGHT_STATE_DRAW )
		return;

	m_iLightState = UMBRELLA_LIGHT_STATE_OFF;
	m_fCanFidget = FALSE;
	m_flNextPrimaryAttack = UTIL_WeaponTimeBase() + 0.05f;
	m_flNextSecondaryAttack = m_flNextPrimaryAttack;
#if MELEE_IDLE_ANIM
	m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + UMBRELLA_FIDGET_INTERVAL_MIN;
#endif
}

void CUmbrella::SecondaryAttack()
{
	if( m_iStrongState != UMBRELLA_STRONG_STATE_OFF || m_iLightState != UMBRELLA_LIGHT_STATE_OFF )
		return;

	const float flNow = UTIL_WeaponTimeBase();
	SendWeaponAnim( UMBRELLA_STRONG_START );

	m_iStrongState = UMBRELLA_STRONG_STATE_STARTING;
	m_fStrongQueuedRelease = FALSE;
	m_fCanFidget = FALSE;
	ApplyStrongChargeModifiers();

	m_flNextPrimaryAttack = flNow + UMBRELLA_STRONG_START_INTERVAL;
	m_flNextSecondaryAttack = m_flNextPrimaryAttack;
#if MELEE_IDLE_ANIM
	m_flTimeWeaponIdle = m_flNextPrimaryAttack;
#endif

#if !CLIENT_DLL
	SetThink( &CUmbrella::StrongStartComplete );
	pev->nextthink = gpGlobals->time + UMBRELLA_STRONG_START_INTERVAL;
#endif
}

void CUmbrella::ItemPreFrame( void )
{
	ApplyStrongDash();

	if( m_iStrongState == UMBRELLA_STRONG_STATE_STARTING || m_iStrongState == UMBRELLA_STRONG_STATE_HOLDING )
	{
		ApplyStrongChargeModifiers();
	}
}

void CUmbrella::ItemPostFrame( void )
{
	const float flNow = UTIL_WeaponTimeBase();
	const BOOL fSecondaryDown = ( m_pPlayer->pev->button & IN_ATTACK2 ) != 0;
	const BOOL fSecondaryReleased = ( m_pPlayer->m_afButtonReleased & IN_ATTACK2 ) != 0;

	if( m_iStrongState != UMBRELLA_STRONG_STATE_OFF )
	{
		if( m_iStrongState == UMBRELLA_STRONG_STATE_STARTING || m_iStrongState == UMBRELLA_STRONG_STATE_HOLDING )
		{
			ApplyStrongChargeModifiers();
		}

		if( fSecondaryReleased || !fSecondaryDown )
		{
			if( m_iStrongState == UMBRELLA_STRONG_STATE_STARTING )
			{
				m_fStrongQueuedRelease = TRUE;
			}
			else if( m_iStrongState == UMBRELLA_STRONG_STATE_HOLDING )
			{
				ReleaseStrongAttack();
			}
		}

		return;
	}

	if( m_iLightState != UMBRELLA_LIGHT_STATE_OFF )
	{
		return;
	}

	if( fSecondaryDown && m_flNextSecondaryAttack <= flNow )
	{
		SecondaryAttack();
		m_pPlayer->pev->button &= ~IN_ATTACK2;
		return;
	}

	CBasePlayerWeapon::ItemPostFrame();
}

void CUmbrella::StrongStartComplete()
{
	SetThink( NULL );
	pev->nextthink = 0;

	if( m_iStrongState != UMBRELLA_STRONG_STATE_STARTING )
		return;

	ApplyStrongChargeModifiers();

	if( m_fStrongQueuedRelease || !( m_pPlayer->pev->button & IN_ATTACK2 ) )
	{
		ReleaseStrongAttack();
		return;
	}

	SendWeaponAnim( UMBRELLA_STRONG_IDLE );
	m_iStrongState = UMBRELLA_STRONG_STATE_HOLDING;
	m_flNextPrimaryAttack = UTIL_WeaponTimeBase() + 0.1f;
	m_flNextSecondaryAttack = m_flNextPrimaryAttack;
#if MELEE_IDLE_ANIM
	m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + 1000.0f;
#endif
}

void CUmbrella::ReleaseStrongAttack()
{
	if( m_iStrongState == UMBRELLA_STRONG_STATE_OFF || m_iStrongState == UMBRELLA_STRONG_STATE_RELEASING )
		return;

	const float flNow = UTIL_WeaponTimeBase();

	ClearStrongChargeModifiers();
	StrongDashForward();
	SendWeaponAnim( UMBRELLA_STRONG_HIT_START );
	m_pPlayer->SetAnimation( PLAYER_ATTACK1 );

	m_iStrongState = UMBRELLA_STRONG_STATE_RELEASING;
	m_fStrongQueuedRelease = FALSE;
	m_fCanFidget = FALSE;

	const float flRecoveryTime = UMBRELLA_STRONG_HIT_START_INTERVAL + UMBRELLA_STRONG_HIT_IMPACT_INTERVAL;
	m_flNextPrimaryAttack = flNow + flRecoveryTime;
	m_flNextSecondaryAttack = m_flNextPrimaryAttack;
#if MELEE_IDLE_ANIM
	m_flTimeWeaponIdle = m_flNextPrimaryAttack;
#endif

#if !CLIENT_DLL
	SetThink( &CUmbrella::StrongSwingImpact );
	pev->nextthink = gpGlobals->time + UMBRELLA_STRONG_HIT_START_INTERVAL;
#endif
}

void CUmbrella::StrongSwingImpact()
{
	SetThink( NULL );
	pev->nextthink = 0;

	if( !Swing( TRUE ) )
		SendMeleeFeedback( m_pPlayer, MELEE_FEEDBACK_UMBRELLA_MISS );
}

void CUmbrella::FinishStrongAttack( float flRecoveryTime )
{
	const float flNow = UTIL_WeaponTimeBase();

	ClearStrongChargeModifiers();
	m_iStrongState = UMBRELLA_STRONG_STATE_OFF;
	m_fStrongQueuedRelease = FALSE;
	m_fCanFidget = FALSE;
	m_flNextPrimaryAttack = flNow + flRecoveryTime;
	m_flNextSecondaryAttack = m_flNextPrimaryAttack;
#if MELEE_IDLE_ANIM
	m_flTimeWeaponIdle = m_flNextPrimaryAttack;
#endif
}

void CUmbrella::ApplyStrongChargeModifiers( void )
{
	if( !m_pPlayer )
		return;

	m_pPlayer->pev->button &= ~IN_RUN;
	m_pPlayer->pev->iuser4 |= PM_PLAYER_DISABLE_SPRINT;

	if( !m_fStrongMoveSlowApplied )
	{
		float flBaseSpeed = m_pPlayer->pev->maxspeed;
		if( flBaseSpeed <= 1.0f && m_flStrongOldMaxSpeed > 1.0f )
		{
			flBaseSpeed = m_flStrongOldMaxSpeed;
		}
		if( flBaseSpeed <= 1.0f )
		{
			flBaseSpeed = UMBRELLA_STRONG_BASE_SPEED_FALLBACK;
		}

		m_flStrongOldMaxSpeed = flBaseSpeed;
		m_fStrongMoveSlowApplied = TRUE;
	}

	const float flDesiredSpeed = m_flStrongOldMaxSpeed * UMBRELLA_STRONG_SPEED_SCALE;
	if( m_pPlayer->pev->maxspeed < flDesiredSpeed - 0.5f || m_pPlayer->pev->maxspeed > flDesiredSpeed + 0.5f )
	{
		m_pPlayer->pev->maxspeed = flDesiredSpeed;
	}

	if( m_pPlayer->m_iFOV != UMBRELLA_STRONG_FOV || m_pPlayer->pev->fov != UMBRELLA_STRONG_FOV )
	{
		m_pPlayer->pev->fov = m_pPlayer->m_iFOV = UMBRELLA_STRONG_FOV;
	}
	m_fStrongFOVApplied = TRUE;
}

void CUmbrella::ClearStrongChargeModifiers( void )
{
	if( m_pPlayer )
	{
		m_pPlayer->pev->iuser4 &= ~PM_PLAYER_DISABLE_SPRINT;

		if( m_fStrongMoveSlowApplied )
		{
			m_pPlayer->pev->maxspeed = 0;
		}

		if( m_fStrongFOVApplied && m_pPlayer->m_iFOV == UMBRELLA_STRONG_FOV )
		{
			m_pPlayer->pev->fov = m_pPlayer->m_iFOV = 0;
		}
	}

	m_fStrongMoveSlowApplied = FALSE;
	m_flStrongOldMaxSpeed = 0.0f;
	m_fStrongFOVApplied = FALSE;
}

void CUmbrella::StrongDashForward( void )
{
	if( !m_pPlayer )
		return;

	UTIL_MakeVectors( Vector( 0, m_pPlayer->pev->v_angle.y, 0 ) );
	m_vecStrongDashDir = gpGlobals->v_forward;
	m_vecStrongDashDir.z = 0;

	if( m_vecStrongDashDir.Length() <= 0.01f )
	{
		m_flStrongDashEndTime = 0.0f;
		return;
	}

	m_vecStrongDashDir = m_vecStrongDashDir.Normalize();
	m_flStrongDashEndTime = gpGlobals->time + UMBRELLA_STRONG_DASH_DURATION;
	ApplyStrongDash();
}

void CUmbrella::ApplyStrongDash( void )
{
	if( !m_pPlayer || m_flStrongDashEndTime <= 0.0f )
		return;

	if( gpGlobals->time >= m_flStrongDashEndTime )
	{
		m_flStrongDashEndTime = 0.0f;
		m_vecStrongDashDir = Vector( 0, 0, 0 );
		return;
	}

	const float flCurrentSpeed =
		m_pPlayer->pev->velocity.x * m_vecStrongDashDir.x +
		m_pPlayer->pev->velocity.y * m_vecStrongDashDir.y;
	if( flCurrentSpeed < UMBRELLA_STRONG_DASH_SPEED )
	{
		const float flSpeedToAdd = UMBRELLA_STRONG_DASH_SPEED - flCurrentSpeed;
		m_pPlayer->pev->velocity.x += m_vecStrongDashDir.x * flSpeedToAdd;
		m_pPlayer->pev->velocity.y += m_vecStrongDashDir.y * flSpeedToAdd;
	}
}

void CUmbrella::Smack()
{
	DecalGunshot( &m_trHit, BULLET_PLAYER_MELEE );
}

int CUmbrella::Swing( BOOL fStrong, BOOL fDelaySmack )
{
	int fDidHit = FALSE;

	TraceResult tr;

	UTIL_MakeVectors( m_pPlayer->pev->v_angle );
	Vector vecSrc = m_pPlayer->GetGunPosition();
	Vector vecEnd = vecSrc + gpGlobals->v_forward * UMBRELLA_RANGE;

	UTIL_TraceLine( vecSrc, vecEnd, dont_ignore_monsters, ENT( m_pPlayer->pev ), &tr );

#if !CLIENT_DLL
	if( tr.flFraction >= 1.0f )
	{
		UTIL_TraceHull( vecSrc, vecEnd, dont_ignore_monsters, head_hull, ENT( m_pPlayer->pev ), &tr );
		if( tr.flFraction < 1.0f )
		{
			// Calculate the point of intersection of the line (or hull) and the object we hit
			// This is an approximation of the "best" intersection
			CBaseEntity *pHit = CBaseEntity::Instance( tr.pHit );
			if( !pHit || pHit->IsBSPModel() )
				FindHullIntersection( vecSrc, tr, VEC_DUCK_HULL_MIN, VEC_DUCK_HULL_MAX, m_pPlayer->edict() );
			vecEnd = tr.vecEndPos;	// This is the point on the actual surface (the hull could have hit space)
		}
	}
#endif

	if( tr.flFraction >= 1.0f )
	{
		if( fStrong )
		{
			SendWeaponAnim( UMBRELLA_STRONG_HIT_SWING );
			FinishStrongAttack( UMBRELLA_STRONG_HIT_SWING_INTERVAL );
		}
		EMIT_SOUND_DYN( ENT( m_pPlayer->pev ), CHAN_WEAPON, "weapons/cbar_miss1.wav", 1, ATTN_NORM, 0, 94 + RANDOM_LONG( 0, 0xF ) );
	}
	else
	{
		if( fStrong )
			SendWeaponAnim( UMBRELLA_STRONG_HIT_IMPACT );

#if !CLIENT_DLL
		// hit
		fDidHit = TRUE;
		SendMeleeFeedback( m_pPlayer, MELEE_FEEDBACK_UMBRELLA_HIT );

		CBaseEntity *pEntity = CBaseEntity::Instance( tr.pHit );

		// play thwack, smack, or dong sound
		float flVol = 1.0f;
		int fHitWorld = TRUE;

		if( pEntity )
		{
			float flDmg;
			ClearMultiDamage();

			if( g_pGameRules->IsMultiplayer() )
			{
				// more damage in multiplayer
				flDmg = gSkillData.plrDmgMelee * 1.4f;
			}
			else
			{
				flDmg = gSkillData.plrDmgMelee;
			}
			flDmg *= fStrong ? UMBRELLA_STRONG_DAMAGE_SCALE : UMBRELLA_DAMAGE_SCALE;

			pEntity->TraceAttack( m_pPlayer->pev, flDmg, gpGlobals->v_forward, &tr, DMG_CLUB );
			ApplyMultiDamage( m_pPlayer->pev, m_pPlayer->pev );

			if( pEntity->Classify() != CLASS_NONE && pEntity->Classify() != CLASS_MACHINE )
			{
				// Skeletons make different hit sounds.
				if( pEntity->Classify() == CLASS_SKELETON )
				{
					// play thwack or smack sound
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
					// play thwack or smack sound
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

				m_pPlayer->m_iWeaponVolume = UMBRELLA_BODYHIT_VOLUME;

				if( !pEntity->IsAlive() )
				{
					if( fStrong )
						FinishStrongAttack( UMBRELLA_STRONG_HIT_IMPACT_INTERVAL );
					return TRUE;
				}
				else
					flVol = 0.1f;

				fHitWorld = FALSE;
			}
		}

		// play texture hit sound
		// UNDONE: Calculate the correct point of intersection when we hit with the hull instead of the line

		if( fHitWorld )
		{
			float flHitVolume = TEXTURETYPE_PlaySound( &tr, vecSrc, vecSrc + ( vecEnd - vecSrc ) * 2.0f, BULLET_PLAYER_MELEE );

			if( g_pGameRules->IsMultiplayer() )
			{
				// override the volume here, cause we don't play texture sounds in multiplayer, 
				// and flHitVolume is going to be 0 from the above call.

				flHitVolume = 1.0f;
			}

			// also play umbrella strike
			switch( RANDOM_LONG( 0, 1 ) )
			{
			case 0:
				EMIT_SOUND_DYN( ENT( m_pPlayer->pev ), CHAN_ITEM, "weapons/cbar_hit1.wav", flHitVolume, ATTN_NORM, 0, 98 + RANDOM_LONG( 0, 3 ) ); 
				break;
			case 1:
				EMIT_SOUND_DYN( ENT( m_pPlayer->pev ), CHAN_ITEM, "weapons/cbar_hit2.wav", flHitVolume, ATTN_NORM, 0, 98 + RANDOM_LONG( 0, 3 ) );
				break;
			}

			// delay the decal a bit
			m_trHit = tr;
			if( !fDelaySmack )
			{
				Smack();
			}
		}

		m_pPlayer->m_iWeaponVolume = (int)( flVol * UMBRELLA_WALLHIT_VOLUME );

		if( fDelaySmack )
		{
			SetThink( &CUmbrella::Smack );
			pev->nextthink = gpGlobals->time + 0.2f;
		}
#endif
		if( fStrong )
			FinishStrongAttack( UMBRELLA_STRONG_HIT_IMPACT_INTERVAL );
	}
	return fDidHit;
}

#if MELEE_IDLE_ANIM
void CUmbrella::WeaponIdle( void )
{
	if( m_iStrongState != UMBRELLA_STRONG_STATE_OFF || m_iLightState != UMBRELLA_LIGHT_STATE_OFF )
		return;

	if( m_flTimeWeaponIdle < UTIL_WeaponTimeBase() )
	{
		if( !m_fCanFidget )
		{
			SendWeaponAnim( UMBRELLA_IDLE );
			m_fCanFidget = TRUE;
			m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + UTIL_SharedRandomFloat( m_pPlayer->random_seed, UMBRELLA_FIDGET_INTERVAL_MIN, UMBRELLA_FIDGET_INTERVAL_MAX );
			return;
		}

		switch( RANDOM_LONG( 0, 2 ) )
		{
		case 0:
			SendWeaponAnim( UMBRELLA_FIDGET1 );
			break;
		case 1:
			SendWeaponAnim( UMBRELLA_FIDGET2 );
			break;
		case 2:
			SendWeaponAnim( UMBRELLA_FIDGET3 );
			break;
		}

		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + UTIL_SharedRandomFloat( m_pPlayer->random_seed, UMBRELLA_FIDGET_INTERVAL_MIN, UMBRELLA_FIDGET_INTERVAL_MAX );
	}
}
#endif
