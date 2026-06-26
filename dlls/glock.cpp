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

#define GLOCK_MODEL_DEFAULT	"models/w_9mmhandgun.mdl"
#define GLOCK_ADS_FOV		65
#define GLOCK_ADS_SPEED_MULTIPLIER	0.5f
#define GLOCK_ADS_BASE_SPEED_FALLBACK	210.0f
#define GLOCK_SPRINT_SPEED_SCALE	1.55f

enum glock_e
{
	GLOCK_IDLE1 = 0,
	GLOCK_IDLE2,
	GLOCK_IDLE3,
	GLOCK_SHOOT,
	GLOCK_SHOOT_EMPTY,
	GLOCK_RELOAD,
	GLOCK_RELOAD_NOT_EMPTY,
	GLOCK_DRAW,
	GLOCK_HOLSTER
};

LINK_ENTITY_TO_CLASS( weapon_glock, CGlock )
LINK_ENTITY_TO_CLASS( weapon_9mmhandgun, CGlock )

void CGlock::Spawn()
{
	pev->classname = MAKE_STRING( "weapon_9mmhandgun" ); // hack to allow for old names
	Precache();
	m_iId = WEAPON_GLOCK;
	m_fInADS = FALSE;
	m_fADSMoveSlowApplied = FALSE;
	m_flADSOldMaxSpeed = 0.0f;
	ResetSpread();

	pev->body = 0;
	SET_MODEL( ENT( pev ), GLOCK_MODEL_DEFAULT );

	m_iDefaultAmmo = GLOCK_DEFAULT_GIVE;

	FallInit();// get ready to fall down.
}

void CGlock::Precache()
{
	PRECACHE_MODEL( "models/v_9mmhandgun.mdl" );
	PRECACHE_MODEL( "models/w_9mmhandgun.mdl" );
	PRECACHE_MODEL( "models/p_9mmhandgun.mdl" );

	m_iShell = PRECACHE_MODEL( "models/shell.mdl" );// brass shell

	PRECACHE_SOUND( "items/9mmclip1.wav" );
	PRECACHE_SOUND( "items/9mmclip2.wav" );

	PRECACHE_SOUND( "weapons/pl_gun1.wav" );//silenced handgun
	PRECACHE_SOUND( "weapons/pl_gun2.wav" );//silenced handgun
	PRECACHE_SOUND( "weapons/pl_gun3.wav" );//handgun

	m_usFireGlock1 = PRECACHE_EVENT( 1, "events/glock1.sc" );
	m_usFireGlock2 = PRECACHE_EVENT( 1, "events/glock2.sc" );
}

int CGlock::GetItemInfo( ItemInfo *p )
{
	p->pszName = STRING( pev->classname );
	p->pszAmmo1 = "9mm";
	p->iMaxAmmo1 = _9MM_MAX_CARRY;
	p->pszAmmo2 = NULL;
	p->iMaxAmmo2 = -1;
	p->iMaxClip = GLOCK_MAX_CLIP;
	p->iSlot = 1;
	p->iPosition = 0;
	p->iFlags = 0;
	p->iId = m_iId = WEAPON_GLOCK;
	p->iWeight = GLOCK_WEIGHT;

	return 1;
}

int CGlock::AddToPlayer( CBasePlayer *pPlayer )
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

BOOL CGlock::Deploy()
{
	m_fInADS = FALSE;
	if( m_pPlayer )
	{
		m_pPlayer->pev->fov = m_pPlayer->m_iFOV = 0;
		if( m_pPlayer->pev->maxspeed > 1.0f )
		{
			m_flADSOldMaxSpeed = m_pPlayer->pev->maxspeed;
		}
		m_fADSMoveSlowApplied = FALSE;
	}
	return DefaultDeploy( "models/v_9mmhandgun.mdl", "models/p_9mmhandgun.mdl", GLOCK_DRAW, "onehanded", UseDecrement(), pev->body );
}

void CGlock::Holster( int skiplocal /*= 0*/ )
{
	if( !m_pPlayer )
		return;

	m_pPlayer->m_flNextAttack = UTIL_WeaponTimeBase() + 0.5f;
	SendWeaponAnim( GLOCK_HOLSTER );
	m_fInADS = FALSE;
	if( m_fADSMoveSlowApplied )
	{
		m_pPlayer->pev->maxspeed = 0;
		m_fADSMoveSlowApplied = FALSE;
		m_flADSOldMaxSpeed = 0.0f;
	}
	m_pPlayer->pev->fov = m_pPlayer->m_iFOV = 0;
}

void CGlock::SecondaryAttack()
{
	if( !m_fInADS )
	{
		m_fInADS = TRUE;
		m_pPlayer->pev->fov = m_pPlayer->m_iFOV = GLOCK_ADS_FOV;
		if( !m_fADSMoveSlowApplied )
		{
			float flBaseSpeed = m_pPlayer->pev->maxspeed;
			if( flBaseSpeed <= 1.0f && m_flADSOldMaxSpeed > 1.0f )
			{
				flBaseSpeed = m_flADSOldMaxSpeed;
			}
			if( flBaseSpeed <= 1.0f )
			{
				// Matches the project run speed used in PM_CheckParamters.
				flBaseSpeed = GLOCK_ADS_BASE_SPEED_FALLBACK;
			}
			if( flBaseSpeed > 1.0f )
			{
				m_flADSOldMaxSpeed = flBaseSpeed;
				m_fADSMoveSlowApplied = TRUE;
			}
		}
		// Only snap to idle if no important animation (reload, fire) is in progress.
		if( !m_fInReload )
			SendWeaponAnim( GLOCK_IDLE1, UseDecrement() );
	}

	m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + 0.1f;
	if( !m_fInReload && m_flNextPrimaryAttack <= UTIL_WeaponTimeBase() )
		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + 60.0f / 16.0f;
}

void CGlock::PrimaryAttack()
{
	GlockFire( 0.0f, m_fInADS ? 0.4f : 0.3f, FALSE );
}

void CGlock::GlockFire( float flSpread, float flCycleTime, BOOL fUseAutoAim )
{
	if( m_iClip <= 0 )
	{
		if( m_fFireOnEmpty )
		{
			PlayEmptySound();
			m_flNextPrimaryAttack = UTIL_WeaponTimeBase() + 0.2f;
		}
		return;
	}

	m_iClip--;

	m_pPlayer->pev->effects = (int)( m_pPlayer->pev->effects ) | EF_MUZZLEFLASH;

	int flags;
#if CLIENT_WEAPONS
	flags = FEV_NOTHOST;
#else
	flags = 0;
#endif
	// player "shoot" animation
	m_pPlayer->SetAnimation( PLAYER_ATTACK1 );

	m_pPlayer->m_iWeaponVolume = NORMAL_GUN_VOLUME;
	m_pPlayer->m_iWeaponFlash = NORMAL_GUN_FLASH;

	Vector vecSrc = m_pPlayer->GetGunPosition();
	Vector vecAiming;

	if( fUseAutoAim )
	{
		vecAiming = m_pPlayer->GetAutoaimVector( AUTOAIM_10DEGREES );
	}
	else
	{
		vecAiming = gpGlobals->v_forward;
	}

	flSpread = GetCurrentSpread();
	vecAiming = GetRecoilAdjustedAimVector( vecAiming );
	m_pPlayer->FireBulletsPlayer( 1, vecSrc, vecAiming, Vector( flSpread, flSpread, flSpread ), 8192, BULLET_PLAYER_9MM, 0, 0, m_pPlayer->pev, m_pPlayer->random_seed );
	ApplyShotSpreadKick();
	ApplyShotRecoilKick();
	const float flPostShotSpread = GetCurrentSpread();

	PLAYBACK_EVENT_FULL( flags, m_pPlayer->edict(), fUseAutoAim ? m_usFireGlock1 : m_usFireGlock2, 0.0, g_vecZero, g_vecZero, flSpread, flPostShotSpread, 0, m_pPlayer->random_seed, ( m_iClip == 0 ) ? 1 : 0, 0 );

	m_flNextPrimaryAttack = m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + flCycleTime;

	if( !m_iClip && m_pPlayer->m_rgAmmo[m_iPrimaryAmmoType] <= 0 )
		// HEV suit - indicate out of ammo condition
		m_pPlayer->SetSuitUpdate( "!HEV_AMO0", FALSE, 0 );

	m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + UTIL_SharedRandomFloat( m_pPlayer->random_seed, 10, 15 );
}

void CGlock::Reload()
{
	if( m_fInADS )
	{
		m_fInADS = FALSE;
		m_pPlayer->pev->fov = m_pPlayer->m_iFOV = 0;
		if( m_fADSMoveSlowApplied )
		{
			m_pPlayer->pev->maxspeed = 0;
			m_fADSMoveSlowApplied = FALSE;
			m_flADSOldMaxSpeed = 0.0f;
		}
	}

	if( m_pPlayer->m_rgAmmo[m_iPrimaryAmmoType] <= 0 || m_iClip == GLOCK_MAX_CLIP )
                return;

	int iResult;

	if( m_iClip == 0 )
		iResult = DefaultReload( GLOCK_MAX_CLIP, GLOCK_RELOAD, 1.5f );
	else
		iResult = DefaultReload( GLOCK_MAX_CLIP, GLOCK_RELOAD_NOT_EMPTY, 1.5f );

	if( iResult )
		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + UTIL_SharedRandomFloat( m_pPlayer->random_seed, 10, 15 );
}

void CGlock::ItemPostFrame( void )
{
	if( m_pPlayer && ( m_pPlayer->pev->button & IN_RUN ) )
	{
		// Don't allow ADS activation attempts while sprint key is held.
		m_pPlayer->pev->button &= ~IN_ATTACK2;
	}

	if( m_pPlayer && m_fInADS )
	{
		if( !m_fADSMoveSlowApplied )
		{
			float flBaseSpeed = m_pPlayer->pev->maxspeed;
			if( flBaseSpeed <= 1.0f && m_flADSOldMaxSpeed > 1.0f )
			{
				flBaseSpeed = m_flADSOldMaxSpeed;
			}
			if( flBaseSpeed <= 1.0f )
			{
				flBaseSpeed = GLOCK_ADS_BASE_SPEED_FALLBACK;
			}

			m_flADSOldMaxSpeed = flBaseSpeed;
			m_fADSMoveSlowApplied = TRUE;
		}

		const BOOL bSprintActive =
			( m_pPlayer->pev->button & IN_RUN ) &&
			( m_pPlayer->pev->flags & FL_ONGROUND ) &&
			!( m_pPlayer->pev->flags & FL_DUCKING );
		const float flSprintScale = bSprintActive ? GLOCK_SPRINT_SPEED_SCALE : 1.0f;
		const float flDesiredSpeed = m_flADSOldMaxSpeed * GLOCK_ADS_SPEED_MULTIPLIER * flSprintScale;

		if( m_pPlayer->pev->maxspeed < flDesiredSpeed - 0.5f || m_pPlayer->pev->maxspeed > flDesiredSpeed + 0.5f )
		{
			m_pPlayer->pev->maxspeed = flDesiredSpeed;
		}
	}

	if( m_pPlayer && m_fInADS && ( !( m_pPlayer->pev->button & IN_ATTACK2 ) || ( m_pPlayer->pev->button & IN_RUN ) ) )
	{
		m_fInADS = FALSE;
		m_pPlayer->pev->fov = m_pPlayer->m_iFOV = 0;
		if( m_fADSMoveSlowApplied )
		{
			m_pPlayer->pev->maxspeed = 0;
			m_fADSMoveSlowApplied = FALSE;
			m_flADSOldMaxSpeed = 0.0f;
		}
	}

	CBasePlayerWeapon::ItemPostFrame();
}

void CGlock::WeaponIdle( void )
{
	ResetEmptySound();

	m_pPlayer->GetAutoaimVector( AUTOAIM_10DEGREES );

	// Keep the weapon visually steady while aiming down sights.
	if( m_fInADS )
	{
		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + 0.2f;
		return;
	}

	if( m_flTimeWeaponIdle > UTIL_WeaponTimeBase() )
		return;

	// only idle if the slid isn't back
	if( m_iClip != 0 )
	{
		int iAnim;
		float flRand = UTIL_SharedRandomFloat( m_pPlayer->random_seed, 0.0, 1.0 );

		if( flRand <= 0.3f + 0 * 0.75f )
		{
			iAnim = GLOCK_IDLE3;
			m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + 49.0f / 16.0f;
		}
		else if( flRand <= 0.6f + 0 * 0.875f )
		{
			iAnim = GLOCK_IDLE1;
			m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + 60.0f / 16.0f;
		}
		else
		{
			iAnim = GLOCK_IDLE2;
			m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + 40.0f / 16.0f;
		}

		SendWeaponAnim( iAnim, 1 );
	}
}

class CGlockAmmo : public CBasePlayerAmmo
{
	void Spawn()
	{ 
		Precache();
		SET_MODEL( ENT( pev ), "models/w_9mmclip.mdl" );
		CBasePlayerAmmo::Spawn();
	}

	void Precache()
	{
		PRECACHE_MODEL( "models/w_9mmclip.mdl" );
		PRECACHE_SOUND( "items/9mmclip1.wav" );
	}

	BOOL AddAmmo( CBaseEntity *pOther )
	{
		if( pOther->GiveAmmo( AMMO_GLOCKCLIP_GIVE, "9mm", _9MM_MAX_CARRY ) != -1 )
		{
			EMIT_SOUND( ENT( pev ), CHAN_ITEM, "items/9mmclip1.wav", 1, ATTN_NORM );
			return TRUE;
		}
		return FALSE;
	}
};

LINK_ENTITY_TO_CLASS( ammo_glockclip, CGlockAmmo )
LINK_ENTITY_TO_CLASS( ammo_9mmclip, CGlockAmmo )
