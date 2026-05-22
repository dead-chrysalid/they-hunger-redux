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

#define	CROWBAR_BODYHIT_VOLUME 128
#define	CROWBAR_WALLHIT_VOLUME 512
#define CROWBAR_RANGE 48.0f
#define CROWBAR_DAMAGE_SCALE 1.3f
#define CROWBAR_DRAW_INTERVAL 1.0f
#define CROWBAR_FIRST_DRAW_INTERVAL 2.5f
#define CROWBAR_LIGHT_WINDUP_INTERVAL ( 12.0f / 34.0f )
#define CROWBAR_LIGHT_HIT1_START_INTERVAL ( 5.0f / 27.0f )
#define CROWBAR_LIGHT_HIT1_SWING_INTERVAL ( 4.0f / 34.0f )
#define CROWBAR_LIGHT_HIT1_IMPACT_INTERVAL ( 10.0f / 34.0f )
#define CROWBAR_LIGHT_HIT2_START_INTERVAL ( 4.0f / 27.0f )
#define CROWBAR_LIGHT_HIT2_SWING_INTERVAL ( 5.0f / 34.0f )
#define CROWBAR_LIGHT_HIT2_IMPACT_INTERVAL ( 8.0f / 34.0f )
#define CROWBAR_LIGHT_COMBO_DELAY 0.35f
#define CROWBAR_LIGHT_DRAW_INTERVAL ( 22.0f / 30.0f )
#define CROWBAR_STRONG_START_INTERVAL ( 16.0f / 16.0f )
#define CROWBAR_STRONG_HIT_START_INTERVAL ( 3.0f / 30.0f )
#define CROWBAR_STRONG_HIT_SWING_INTERVAL ( 28.0f / 26.0f )
#define CROWBAR_STRONG_HIT_IMPACT_INTERVAL ( 35.0f / 27.0f )
#define CROWBAR_STRONG_DAMAGE_SCALE 1.7f
#define CROWBAR_STRONG_SPEED_SCALE 0.7f
#define CROWBAR_STRONG_BASE_SPEED_FALLBACK 210.0f
#define CROWBAR_STRONG_FOV 94
#define CROWBAR_STRONG_DASH_SPEED 240.0f
#define CROWBAR_STRONG_DASH_DURATION 0.1f
#define CROWBAR_FIDGET_INTERVAL_MIN 2.0f
#define CROWBAR_FIDGET_INTERVAL_MAX 3.0f

LINK_ENTITY_TO_CLASS( weapon_crowbar, CCrowbar )

enum crowbar_e
{
	CROWBAR_IDLE = 0,
	CROWBAR_DRAW,
	CROWBAR_HOLSTER,
	CROWBAR_FIDGET1,
	CROWBAR_FIDGET2,
	CROWBAR_FIDGET3,
	CROWBAR_DRAW_FIRST,
	CROWBAR_STRONG_START,
	CROWBAR_STRONG_IDLE,
	CROWBAR_STRONG_HIT_START,
	CROWBAR_STRONG_HIT_SWING,
	CROWBAR_STRONG_HIT_IMPACT,
	CROWBAR_LIGHT_WINDUP,
	CROWBAR_LIGHT_DRAW,
	CROWBAR_LIGHT_HIT1_START,
	CROWBAR_LIGHT_HIT1_SWING,
	CROWBAR_LIGHT_HIT1_IMPACT,
	CROWBAR_LIGHT_HIT2_START,
	CROWBAR_LIGHT_HIT2_SWING,
	CROWBAR_LIGHT_HIT2_IMPACT
};

enum crowbar_strong_state_e
{
	CROWBAR_STRONG_STATE_OFF = 0,
	CROWBAR_STRONG_STATE_STARTING,
	CROWBAR_STRONG_STATE_HOLDING,
	CROWBAR_STRONG_STATE_RELEASING
};

enum crowbar_light_state_e
{
	CROWBAR_LIGHT_STATE_OFF = 0,
	CROWBAR_LIGHT_STATE_WINDUP,
	CROWBAR_LIGHT_STATE_HIT1_START,
	CROWBAR_LIGHT_STATE_HIT1_RECOVERY,
	CROWBAR_LIGHT_STATE_HIT2_START,
	CROWBAR_LIGHT_STATE_HIT2_RECOVERY,
	CROWBAR_LIGHT_STATE_HIT1_DELAY,
	CROWBAR_LIGHT_STATE_HIT2_DELAY,
	CROWBAR_LIGHT_STATE_DRAW
};

void CCrowbar::Spawn()
{
	Precache();
	m_iId = WEAPON_CROWBAR;
	SET_MODEL( ENT( pev ), "models/w_crowbar.mdl" );
	m_iClip = -1;
	m_iSwing = 0;
	m_fPlayFirstDraw = FALSE;
	m_fCanFidget = FALSE;
	m_iStrongState = CROWBAR_STRONG_STATE_OFF;
	m_fStrongQueuedRelease = FALSE;
	m_iLightState = CROWBAR_LIGHT_STATE_OFF;
	m_fStrongMoveSlowApplied = FALSE;
	m_flStrongOldMaxSpeed = 0.0f;
	m_fStrongFOVApplied = FALSE;
	m_flStrongDashEndTime = 0.0f;
	m_vecStrongDashDir = Vector( 0, 0, 0 );

	FallInit();// get ready to fall down.
}

void CCrowbar::Precache( void )
{
	PRECACHE_MODEL( "models/v_crowbar.mdl" );
	PRECACHE_MODEL( "models/w_crowbar.mdl" );
	PRECACHE_MODEL( "models/p_crowbar.mdl" );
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

int CCrowbar::GetItemInfo( ItemInfo *p )
{
	p->pszName = STRING( pev->classname );
	p->pszAmmo1 = NULL;
	p->iMaxAmmo1 = -1;
	p->pszAmmo2 = NULL;
	p->iMaxAmmo2 = -1;
	p->iMaxClip = WEAPON_NOCLIP;
	p->iSlot = 0;
	p->iPosition = 0;
	p->iId = WEAPON_CROWBAR;
	p->iWeight = CROWBAR_WEIGHT;
	return 1;
}

int CCrowbar::AddToPlayer( CBasePlayer *pPlayer )
{
	if( CBasePlayerWeapon::AddToPlayer( pPlayer ) )
	{
		m_fPlayFirstDraw = TRUE;
		m_fCanFidget = FALSE;
		m_iStrongState = CROWBAR_STRONG_STATE_OFF;
		m_fStrongQueuedRelease = FALSE;
		m_iLightState = CROWBAR_LIGHT_STATE_OFF;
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

BOOL CCrowbar::Deploy()
{
	const BOOL fFirstDraw = m_fPlayFirstDraw;
	const int iAnim = fFirstDraw ? CROWBAR_DRAW_FIRST : CROWBAR_DRAW;
	const float flDeployTime = fFirstDraw ? CROWBAR_FIRST_DRAW_INTERVAL : CROWBAR_DRAW_INTERVAL;
	const BOOL result = DefaultDeploy( "models/v_crowbar.mdl", "models/p_crowbar.mdl", iAnim, "crowbar" );

	if( result )
	{
		ClearStrongChargeModifiers();
		m_fPlayFirstDraw = FALSE;
		m_fCanFidget = FALSE;
		m_iStrongState = CROWBAR_STRONG_STATE_OFF;
		m_fStrongQueuedRelease = FALSE;
		m_iLightState = CROWBAR_LIGHT_STATE_OFF;
		m_flStrongDashEndTime = 0.0f;
		m_vecStrongDashDir = Vector( 0, 0, 0 );
		m_pPlayer->m_flNextAttack = UTIL_WeaponTimeBase() + flDeployTime;
#if CROWBAR_IDLE_ANIM
		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + flDeployTime;
#endif
	}

	return result;
}

void CCrowbar::Holster( int skiplocal /* = 0 */ )
{
	ClearStrongChargeModifiers();
	SetThink( NULL );
	pev->nextthink = 0;
	m_fCanFidget = FALSE;
	m_iStrongState = CROWBAR_STRONG_STATE_OFF;
	m_fStrongQueuedRelease = FALSE;
	m_iLightState = CROWBAR_LIGHT_STATE_OFF;
	m_flStrongDashEndTime = 0.0f;
	m_vecStrongDashDir = Vector( 0, 0, 0 );
	m_pPlayer->m_flNextAttack = UTIL_WeaponTimeBase() + 0.5f;
	SendWeaponAnim( CROWBAR_HOLSTER );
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

void CCrowbar::PrimaryAttack()
{
	if( m_iStrongState != CROWBAR_STRONG_STATE_OFF || m_iLightState != CROWBAR_LIGHT_STATE_OFF )
		return;

	const float flNow = UTIL_WeaponTimeBase();
	SendWeaponAnim( CROWBAR_LIGHT_WINDUP );
	m_pPlayer->SetAnimation( PLAYER_ATTACK1 );

	m_iLightState = CROWBAR_LIGHT_STATE_WINDUP;
	m_fCanFidget = FALSE;

	m_flNextPrimaryAttack = flNow + CROWBAR_LIGHT_WINDUP_INTERVAL;
	m_flNextSecondaryAttack = m_flNextPrimaryAttack;
#if CROWBAR_IDLE_ANIM
	m_flTimeWeaponIdle = m_flNextPrimaryAttack;
#endif

#if !CLIENT_DLL
	SetThink( &CCrowbar::LightWindupComplete );
	pev->nextthink = gpGlobals->time + CROWBAR_LIGHT_WINDUP_INTERVAL;
#endif
}

void CCrowbar::LightWindupComplete()
{
	SetThink( NULL );
	pev->nextthink = 0;

	if( m_iLightState != CROWBAR_LIGHT_STATE_WINDUP )
		return;

	StartLightHit( 1 );
}

void CCrowbar::StartLightHit( int iHit )
{
	const float flNow = UTIL_WeaponTimeBase();
	const float flDelay = ( iHit == 2 ) ? CROWBAR_LIGHT_HIT2_START_INTERVAL : CROWBAR_LIGHT_HIT1_START_INTERVAL;

	SendWeaponAnim( ( iHit == 2 ) ? CROWBAR_LIGHT_HIT2_START : CROWBAR_LIGHT_HIT1_START );
	m_pPlayer->SetAnimation( PLAYER_ATTACK1 );

	m_iLightState = ( iHit == 2 ) ? CROWBAR_LIGHT_STATE_HIT2_START : CROWBAR_LIGHT_STATE_HIT1_START;
	m_fCanFidget = FALSE;
	m_flNextPrimaryAttack = flNow + flDelay;
	m_flNextSecondaryAttack = m_flNextPrimaryAttack;
#if CROWBAR_IDLE_ANIM
	m_flTimeWeaponIdle = m_flNextPrimaryAttack;
#endif

#if !CLIENT_DLL
	SetThink( &CCrowbar::LightSwingImpact );
	pev->nextthink = gpGlobals->time + flDelay;
#endif
}

void CCrowbar::LightSwingImpact()
{
	SetThink( NULL );
	pev->nextthink = 0;

	const BOOL fSecondHit = m_iLightState == CROWBAR_LIGHT_STATE_HIT2_START;
	if( m_iLightState != CROWBAR_LIGHT_STATE_HIT1_START && m_iLightState != CROWBAR_LIGHT_STATE_HIT2_START )
		return;

	const BOOL fDidHit = Swing( 0, FALSE, FALSE );
	const float flRecoveryTime = fSecondHit ?
		( fDidHit ? CROWBAR_LIGHT_HIT2_IMPACT_INTERVAL : CROWBAR_LIGHT_HIT2_SWING_INTERVAL ) :
		( fDidHit ? CROWBAR_LIGHT_HIT1_IMPACT_INTERVAL : CROWBAR_LIGHT_HIT1_SWING_INTERVAL );

	SendWeaponAnim( fSecondHit ?
		( fDidHit ? CROWBAR_LIGHT_HIT2_IMPACT : CROWBAR_LIGHT_HIT2_SWING ) :
		( fDidHit ? CROWBAR_LIGHT_HIT1_IMPACT : CROWBAR_LIGHT_HIT1_SWING ) );

	m_iLightState = fSecondHit ? CROWBAR_LIGHT_STATE_HIT2_RECOVERY : CROWBAR_LIGHT_STATE_HIT1_RECOVERY;
	m_flNextPrimaryAttack = UTIL_WeaponTimeBase() + flRecoveryTime;
	m_flNextSecondaryAttack = m_flNextPrimaryAttack;
#if CROWBAR_IDLE_ANIM
	m_flTimeWeaponIdle = m_flNextPrimaryAttack;
#endif

#if !CLIENT_DLL
	SetThink( &CCrowbar::LightRecoveryComplete );
	pev->nextthink = gpGlobals->time + flRecoveryTime;
#endif
}

void CCrowbar::LightRecoveryComplete()
{
	SetThink( NULL );
	pev->nextthink = 0;

	if( m_iLightState != CROWBAR_LIGHT_STATE_HIT1_RECOVERY && m_iLightState != CROWBAR_LIGHT_STATE_HIT2_RECOVERY )
		return;

	if( m_pPlayer->pev->button & IN_ATTACK )
	{
		StartLightComboDelay( m_iLightState == CROWBAR_LIGHT_STATE_HIT2_RECOVERY ? 2 : 1 );
		return;
	}

	StartLightDraw();
}

void CCrowbar::StartLightComboDelay( int iHit )
{
	const float flNow = UTIL_WeaponTimeBase();

	m_iLightState = ( iHit == 2 ) ? CROWBAR_LIGHT_STATE_HIT2_DELAY : CROWBAR_LIGHT_STATE_HIT1_DELAY;
	m_flNextPrimaryAttack = flNow + CROWBAR_LIGHT_COMBO_DELAY;
	m_flNextSecondaryAttack = m_flNextPrimaryAttack;
#if CROWBAR_IDLE_ANIM
	m_flTimeWeaponIdle = m_flNextPrimaryAttack;
#endif

#if !CLIENT_DLL
	SetThink( &CCrowbar::LightComboDelayComplete );
	pev->nextthink = gpGlobals->time + CROWBAR_LIGHT_COMBO_DELAY;
#endif
}

void CCrowbar::LightComboDelayComplete()
{
	SetThink( NULL );
	pev->nextthink = 0;

	if( m_iLightState != CROWBAR_LIGHT_STATE_HIT1_DELAY && m_iLightState != CROWBAR_LIGHT_STATE_HIT2_DELAY )
		return;

	if( m_pPlayer->pev->button & IN_ATTACK )
	{
		StartLightHit( m_iLightState == CROWBAR_LIGHT_STATE_HIT2_DELAY ? 1 : 2 );
		return;
	}

	StartLightDraw();
}

void CCrowbar::StartLightDraw()
{
	const float flNow = UTIL_WeaponTimeBase();

	SendWeaponAnim( CROWBAR_LIGHT_DRAW );
	m_iLightState = CROWBAR_LIGHT_STATE_DRAW;
	m_flNextPrimaryAttack = flNow + CROWBAR_LIGHT_DRAW_INTERVAL;
	m_flNextSecondaryAttack = m_flNextPrimaryAttack;
#if CROWBAR_IDLE_ANIM
	m_flTimeWeaponIdle = m_flNextPrimaryAttack;
#endif

#if !CLIENT_DLL
	SetThink( &CCrowbar::LightDrawComplete );
	pev->nextthink = gpGlobals->time + CROWBAR_LIGHT_DRAW_INTERVAL;
#endif
}

void CCrowbar::LightDrawComplete()
{
	SetThink( NULL );
	pev->nextthink = 0;

	if( m_iLightState != CROWBAR_LIGHT_STATE_DRAW )
		return;

	m_iLightState = CROWBAR_LIGHT_STATE_OFF;
	m_fCanFidget = FALSE;
	m_flNextPrimaryAttack = UTIL_WeaponTimeBase() + 0.05f;
	m_flNextSecondaryAttack = m_flNextPrimaryAttack;
#if CROWBAR_IDLE_ANIM
	m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + CROWBAR_FIDGET_INTERVAL_MIN;
#endif
}

void CCrowbar::SecondaryAttack()
{
	if( m_iStrongState != CROWBAR_STRONG_STATE_OFF || m_iLightState != CROWBAR_LIGHT_STATE_OFF )
		return;

	const float flNow = UTIL_WeaponTimeBase();
	SendWeaponAnim( CROWBAR_STRONG_START );

	m_iStrongState = CROWBAR_STRONG_STATE_STARTING;
	m_fStrongQueuedRelease = FALSE;
	m_fCanFidget = FALSE;
	ApplyStrongChargeModifiers();

	m_flNextPrimaryAttack = flNow + CROWBAR_STRONG_START_INTERVAL;
	m_flNextSecondaryAttack = m_flNextPrimaryAttack;
#if CROWBAR_IDLE_ANIM
	m_flTimeWeaponIdle = m_flNextPrimaryAttack;
#endif

#if !CLIENT_DLL
	SetThink( &CCrowbar::StrongStartComplete );
	pev->nextthink = gpGlobals->time + CROWBAR_STRONG_START_INTERVAL;
#endif
}

void CCrowbar::ItemPreFrame( void )
{
	ApplyStrongDash();

	if( m_iStrongState == CROWBAR_STRONG_STATE_STARTING || m_iStrongState == CROWBAR_STRONG_STATE_HOLDING )
	{
		ApplyStrongChargeModifiers();
	}
}

void CCrowbar::ItemPostFrame( void )
{
	const float flNow = UTIL_WeaponTimeBase();
	const BOOL fSecondaryDown = ( m_pPlayer->pev->button & IN_ATTACK2 ) != 0;
	const BOOL fSecondaryReleased = ( m_pPlayer->m_afButtonReleased & IN_ATTACK2 ) != 0;

	if( m_iStrongState != CROWBAR_STRONG_STATE_OFF )
	{
		if( m_iStrongState == CROWBAR_STRONG_STATE_STARTING || m_iStrongState == CROWBAR_STRONG_STATE_HOLDING )
		{
			ApplyStrongChargeModifiers();
		}

		if( fSecondaryReleased || !fSecondaryDown )
		{
			if( m_iStrongState == CROWBAR_STRONG_STATE_STARTING )
			{
				m_fStrongQueuedRelease = TRUE;
			}
			else if( m_iStrongState == CROWBAR_STRONG_STATE_HOLDING )
			{
				ReleaseStrongAttack();
			}
		}

		return;
	}

	if( m_iLightState != CROWBAR_LIGHT_STATE_OFF )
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

void CCrowbar::StrongStartComplete()
{
	SetThink( NULL );
	pev->nextthink = 0;

	if( m_iStrongState != CROWBAR_STRONG_STATE_STARTING )
		return;

	ApplyStrongChargeModifiers();

	if( m_fStrongQueuedRelease || !( m_pPlayer->pev->button & IN_ATTACK2 ) )
	{
		ReleaseStrongAttack();
		return;
	}

	SendWeaponAnim( CROWBAR_STRONG_IDLE );
	m_iStrongState = CROWBAR_STRONG_STATE_HOLDING;
	m_flNextPrimaryAttack = UTIL_WeaponTimeBase() + 0.1f;
	m_flNextSecondaryAttack = m_flNextPrimaryAttack;
#if CROWBAR_IDLE_ANIM
	m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + 1000.0f;
#endif
}

void CCrowbar::ReleaseStrongAttack()
{
	if( m_iStrongState == CROWBAR_STRONG_STATE_OFF || m_iStrongState == CROWBAR_STRONG_STATE_RELEASING )
		return;

	const float flNow = UTIL_WeaponTimeBase();

	ClearStrongChargeModifiers();
	StrongDashForward();
	SendWeaponAnim( CROWBAR_STRONG_HIT_START );
	m_pPlayer->SetAnimation( PLAYER_ATTACK1 );

	m_iStrongState = CROWBAR_STRONG_STATE_RELEASING;
	m_fStrongQueuedRelease = FALSE;
	m_fCanFidget = FALSE;

	const float flRecoveryTime = CROWBAR_STRONG_HIT_START_INTERVAL + CROWBAR_STRONG_HIT_IMPACT_INTERVAL;
	m_flNextPrimaryAttack = flNow + flRecoveryTime;
	m_flNextSecondaryAttack = m_flNextPrimaryAttack;
#if CROWBAR_IDLE_ANIM
	m_flTimeWeaponIdle = m_flNextPrimaryAttack;
#endif

#if !CLIENT_DLL
	SetThink( &CCrowbar::StrongSwingImpact );
	pev->nextthink = gpGlobals->time + CROWBAR_STRONG_HIT_START_INTERVAL;
#endif
}

void CCrowbar::StrongSwingImpact()
{
	SetThink( NULL );
	pev->nextthink = 0;

	Swing( 0, TRUE );
}

void CCrowbar::FinishStrongAttack( float flRecoveryTime )
{
	const float flNow = UTIL_WeaponTimeBase();

	ClearStrongChargeModifiers();
	m_iStrongState = CROWBAR_STRONG_STATE_OFF;
	m_fStrongQueuedRelease = FALSE;
	m_fCanFidget = FALSE;
	m_flNextPrimaryAttack = flNow + flRecoveryTime;
	m_flNextSecondaryAttack = m_flNextPrimaryAttack;
#if CROWBAR_IDLE_ANIM
	m_flTimeWeaponIdle = m_flNextPrimaryAttack;
#endif
}

void CCrowbar::ApplyStrongChargeModifiers( void )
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
			flBaseSpeed = CROWBAR_STRONG_BASE_SPEED_FALLBACK;
		}

		m_flStrongOldMaxSpeed = flBaseSpeed;
		m_fStrongMoveSlowApplied = TRUE;
	}

	const float flDesiredSpeed = m_flStrongOldMaxSpeed * CROWBAR_STRONG_SPEED_SCALE;
	if( m_pPlayer->pev->maxspeed < flDesiredSpeed - 0.5f || m_pPlayer->pev->maxspeed > flDesiredSpeed + 0.5f )
	{
		m_pPlayer->pev->maxspeed = flDesiredSpeed;
	}

	if( m_pPlayer->m_iFOV != CROWBAR_STRONG_FOV || m_pPlayer->pev->fov != CROWBAR_STRONG_FOV )
	{
		m_pPlayer->pev->fov = m_pPlayer->m_iFOV = CROWBAR_STRONG_FOV;
	}
	m_fStrongFOVApplied = TRUE;
}

void CCrowbar::ClearStrongChargeModifiers( void )
{
	if( m_pPlayer )
	{
		m_pPlayer->pev->iuser4 &= ~PM_PLAYER_DISABLE_SPRINT;

		if( m_fStrongMoveSlowApplied )
		{
			m_pPlayer->pev->maxspeed = 0;
		}

		if( m_fStrongFOVApplied && m_pPlayer->m_iFOV == CROWBAR_STRONG_FOV )
		{
			m_pPlayer->pev->fov = m_pPlayer->m_iFOV = 0;
		}
	}

	m_fStrongMoveSlowApplied = FALSE;
	m_flStrongOldMaxSpeed = 0.0f;
	m_fStrongFOVApplied = FALSE;
}

void CCrowbar::StrongDashForward( void )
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
	m_flStrongDashEndTime = gpGlobals->time + CROWBAR_STRONG_DASH_DURATION;
	ApplyStrongDash();
}

void CCrowbar::ApplyStrongDash( void )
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
	if( flCurrentSpeed < CROWBAR_STRONG_DASH_SPEED )
	{
		const float flSpeedToAdd = CROWBAR_STRONG_DASH_SPEED - flCurrentSpeed;
		m_pPlayer->pev->velocity.x += m_vecStrongDashDir.x * flSpeedToAdd;
		m_pPlayer->pev->velocity.y += m_vecStrongDashDir.y * flSpeedToAdd;
	}
}

void CCrowbar::Smack()
{
	DecalGunshot( &m_trHit, BULLET_PLAYER_CROWBAR );
}

void CCrowbar::SwingAgain( void )
{
	Swing( 0, FALSE );
}

int CCrowbar::Swing( int /*fFirst*/, BOOL fStrong, BOOL fDelaySmack )
{
	int fDidHit = FALSE;

	TraceResult tr;

	UTIL_MakeVectors( m_pPlayer->pev->v_angle );
	Vector vecSrc = m_pPlayer->GetGunPosition();
	Vector vecEnd = vecSrc + gpGlobals->v_forward * CROWBAR_RANGE;

	UTIL_TraceLine( vecSrc, vecEnd, dont_ignore_monsters, ENT( m_pPlayer->pev ), &tr );

#if !CLIENT_DLL
	if( tr.flFraction >= 1.0f )
	{
		UTIL_TraceHull( vecSrc, vecEnd, dont_ignore_monsters, head_hull, ENT( m_pPlayer->pev ), &tr );
		if( tr.flFraction < 1.0f )
		{
			// Calculate the point of intersection of the line (or hull) and the object we hit
			// This is and approximation of the "best" intersection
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
			SendWeaponAnim( CROWBAR_STRONG_HIT_SWING );
			FinishStrongAttack( CROWBAR_STRONG_HIT_SWING_INTERVAL );
		}
		EMIT_SOUND_DYN( ENT( m_pPlayer->pev ), CHAN_WEAPON, "weapons/cbar_miss1.wav", 1, ATTN_NORM, 0, 94 + RANDOM_LONG( 0, 0xF ) );
	}
	else
	{
		if( fStrong )
			SendWeaponAnim( CROWBAR_STRONG_HIT_IMPACT );

#if !CLIENT_DLL
		// hit
		fDidHit = TRUE;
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
				flDmg = gSkillData.plrDmgCrowbar * 1.4f;
			}
			else
			{
				flDmg = gSkillData.plrDmgCrowbar;
			}
			flDmg *= fStrong ? CROWBAR_STRONG_DAMAGE_SCALE : CROWBAR_DAMAGE_SCALE;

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

				m_pPlayer->m_iWeaponVolume = CROWBAR_BODYHIT_VOLUME;

				if( !pEntity->IsAlive() )
				{
					if( fStrong )
						FinishStrongAttack( CROWBAR_STRONG_HIT_IMPACT_INTERVAL );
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
			float fvolbar = TEXTURETYPE_PlaySound( &tr, vecSrc, vecSrc + ( vecEnd - vecSrc ) * 2.0f, BULLET_PLAYER_CROWBAR );

			if( g_pGameRules->IsMultiplayer() )
			{
				// override the volume here, cause we don't play texture sounds in multiplayer, 
				// and fvolbar is going to be 0 from the above call.

				fvolbar = 1.0f;
			}

			// also play crowbar strike
			switch( RANDOM_LONG( 0, 1 ) )
			{
			case 0:
				EMIT_SOUND_DYN( ENT( m_pPlayer->pev ), CHAN_ITEM, "weapons/cbar_hit1.wav", fvolbar, ATTN_NORM, 0, 98 + RANDOM_LONG( 0, 3 ) ); 
				break;
			case 1:
				EMIT_SOUND_DYN( ENT( m_pPlayer->pev ), CHAN_ITEM, "weapons/cbar_hit2.wav", fvolbar, ATTN_NORM, 0, 98 + RANDOM_LONG( 0, 3 ) );
				break;
			}

			// delay the decal a bit
			m_trHit = tr;
			if( !fDelaySmack )
			{
				Smack();
			}
		}

		m_pPlayer->m_iWeaponVolume = (int)( flVol * CROWBAR_WALLHIT_VOLUME );

		if( fDelaySmack )
		{
			SetThink( &CCrowbar::Smack );
			pev->nextthink = gpGlobals->time + 0.2f;
		}
#endif
		if( fStrong )
			FinishStrongAttack( CROWBAR_STRONG_HIT_IMPACT_INTERVAL );
	}
	return fDidHit;
}

#if CROWBAR_IDLE_ANIM
void CCrowbar::WeaponIdle( void )
{
	if( m_iStrongState != CROWBAR_STRONG_STATE_OFF || m_iLightState != CROWBAR_LIGHT_STATE_OFF )
		return;

	if( m_flTimeWeaponIdle < UTIL_WeaponTimeBase() )
	{
		if( !m_fCanFidget )
		{
			SendWeaponAnim( CROWBAR_IDLE );
			m_fCanFidget = TRUE;
			m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + UTIL_SharedRandomFloat( m_pPlayer->random_seed, CROWBAR_FIDGET_INTERVAL_MIN, CROWBAR_FIDGET_INTERVAL_MAX );
			return;
		}

		switch( RANDOM_LONG( 0, 2 ) )
		{
		case 0:
			SendWeaponAnim( CROWBAR_FIDGET1 );
			break;
		case 1:
			SendWeaponAnim( CROWBAR_FIDGET2 );
			break;
		case 2:
			SendWeaponAnim( CROWBAR_FIDGET3 );
			break;
		}

		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + UTIL_SharedRandomFloat( m_pPlayer->random_seed, CROWBAR_FIDGET_INTERVAL_MIN, CROWBAR_FIDGET_INTERVAL_MAX );
	}
}
#endif
