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

// special deathmatch shotgun spreads
#define VECTOR_CONE_DM_SHOTGUN	Vector( 0.08716, 0.04362, 0.00 )// 10 degrees by 5 degrees
#define VECTOR_CONE_DM_DOUBLESHOTGUN Vector( 0.17365, 0.04362, 0.00 ) // 20 degrees by 5 degrees

#define SHOTGUN_ADS_FOV		65
#define SHOTGUN_ADS_SPEED_MULTIPLIER	0.5f
#define SHOTGUN_ADS_BASE_SPEED_FALLBACK	210.0f
#define SHOTGUN_SPRINT_SPEED_SCALE	1.55f

enum shotgun_e
{
	SHOTGUN_IDLE = 0,
	SHOTGUN_FIRE2,
	SHOTGUN_FIRE,
	SHOTGUN_RELOAD,
	SHOTGUN_AFTER_RELOAD,
	SHOTGUN_START_RELOAD,
	SHOTGUN_DRAW
};

LINK_ENTITY_TO_CLASS( weapon_shotgun, CShotgun )

void CShotgun::Spawn()
{
	Precache();
	m_iId = WEAPON_SHOTGUN;
	m_fInADS = FALSE;
	m_fADSMoveSlowApplied = FALSE;
	m_fReloadExitRequested = FALSE;
	m_flADSOldMaxSpeed = 0.0f;
	ResetSpread();
	SET_MODEL( ENT( pev ), "models/w_shotgun.mdl" );

	m_iDefaultAmmo = SHOTGUN_DEFAULT_GIVE;

	FallInit();// get ready to fall
}

void CShotgun::Precache( void )
{
	PRECACHE_MODEL( "models/v_shotgun.mdl" );
	PRECACHE_MODEL( "models/w_shotgun.mdl" );
	PRECACHE_MODEL( "models/p_shotgun.mdl" );

	m_iShell = PRECACHE_MODEL( "models/shotgunshell.mdl" );// shotgun shell

	PRECACHE_SOUND( "items/9mmclip1.wav" );

	PRECACHE_SOUND( "weapons/dbarrel1.wav" );//shotgun
	PRECACHE_SOUND( "weapons/sbarrel1.wav" );//shotgun

	PRECACHE_SOUND( "weapons/reload1.wav" );	// shotgun reload
	PRECACHE_SOUND( "weapons/reload3.wav" );	// shotgun reload

	//PRECACHE_SOUND( "weapons/sshell1.wav" );	// shotgun reload - played on client
	//PRECACHE_SOUND( "weapons/sshell3.wav" );	// shotgun reload - played on client
	
	PRECACHE_SOUND( "weapons/357_cock1.wav" ); // gun empty sound
	PRECACHE_SOUND( "weapons/scock1.wav" );	// cock gun

	m_usSingleFire = PRECACHE_EVENT( 1, "events/shotgun1.sc" );
	m_usDoubleFire = PRECACHE_EVENT( 1, "events/shotgun2.sc" );
}

int CShotgun::AddToPlayer( CBasePlayer *pPlayer )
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

int CShotgun::GetItemInfo( ItemInfo *p )
{
	p->pszName = STRING( pev->classname );
	p->pszAmmo1 = "buckshot";
	p->iMaxAmmo1 = BUCKSHOT_MAX_CARRY;
	p->pszAmmo2 = NULL;
	p->iMaxAmmo2 = -1;
	p->iMaxClip = SHOTGUN_MAX_CLIP;
	p->iSlot = 2;
	p->iPosition = 1;
	p->iFlags = 0;
	p->iId = m_iId = WEAPON_SHOTGUN;
	p->iWeight = SHOTGUN_WEIGHT;

	return 1;
}

BOOL CShotgun::Deploy()
{
	m_fInADS = FALSE;
	m_fReloadExitRequested = FALSE;
	if( m_pPlayer )
	{
		m_pPlayer->pev->fov = m_pPlayer->m_iFOV = 0;
		if( m_pPlayer->pev->maxspeed > 1.0f )
		{
			m_flADSOldMaxSpeed = m_pPlayer->pev->maxspeed;
		}
		m_fADSMoveSlowApplied = FALSE;
	}
	return DefaultDeploy( "models/v_shotgun.mdl", "models/p_shotgun.mdl", SHOTGUN_DRAW, "shotgun" );
}

void CShotgun::Holster( int skiplocal /*= 0*/ )
{
	if( !m_pPlayer )
		return;

	m_pPlayer->m_flNextAttack = UTIL_WeaponTimeBase() + 0.5f;
	m_fInADS = FALSE;
	m_fReloadExitRequested = FALSE;
	if( m_fADSMoveSlowApplied )
	{
		m_pPlayer->pev->maxspeed = 0;
		m_fADSMoveSlowApplied = FALSE;
		m_flADSOldMaxSpeed = 0.0f;
	}
	m_pPlayer->pev->fov = m_pPlayer->m_iFOV = 0;
}

void CShotgun::PrimaryAttack()
{
	// don't fire underwater
	if( m_pPlayer->pev->waterlevel == 3 )
	{
		PlayEmptySound();
		m_flNextPrimaryAttack = UTIL_WeaponTimeBase() + 0.15f;
		return;
	}

	if( m_iClip <= 0 )
	{
		Reload();
		if( m_iClip == 0 )
			PlayEmptySound();
		return;
	}

	m_pPlayer->m_iWeaponVolume = LOUD_GUN_VOLUME;
	m_pPlayer->m_iWeaponFlash = NORMAL_GUN_FLASH;

	m_iClip--;

	int flags;
#if CLIENT_WEAPONS
	flags = FEV_NOTHOST;
#else
	flags = 0;
#endif
	m_pPlayer->pev->effects = (int)( m_pPlayer->pev->effects ) | EF_MUZZLEFLASH;

	// player "shoot" animation
	m_pPlayer->SetAnimation( PLAYER_ATTACK1 );

	Vector vecSrc = m_pPlayer->GetGunPosition();
	Vector vecAiming = m_pPlayer->GetAutoaimVector( AUTOAIM_5DEGREES );
	const float flSpread = GetCurrentSpread();
	vecAiming = GetRecoilAdjustedAimVector( vecAiming );
	m_pPlayer->FireBulletsPlayer( 6, vecSrc, vecAiming, Vector( flSpread, flSpread, flSpread ), 2048, BULLET_PLAYER_BUCKSHOT, 0, 0, m_pPlayer->pev, m_pPlayer->random_seed );
	ApplyShotSpreadKick();
	ApplyShotRecoilKick();
	const float flPostShotSpread = GetCurrentSpread();

	PLAYBACK_EVENT_FULL( flags, m_pPlayer->edict(), m_usSingleFire, 0.0, g_vecZero, g_vecZero, flSpread, flPostShotSpread, 0, m_pPlayer->random_seed, 0, 0 );

	if( !m_iClip && m_pPlayer->m_rgAmmo[m_iPrimaryAmmoType] <= 0 )
		// HEV suit - indicate out of ammo condition
		m_pPlayer->SetSuitUpdate( "!HEV_AMO0", FALSE, 0 );

	m_flNextPrimaryAttack = UTIL_WeaponTimeBase() + 0.75f;
	m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + 0.75f;
	if( m_iClip != 0 )
		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + 5.0f;
	else
		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + 0.75f;
	m_fInSpecialReload = 0;
}

void CShotgun::SecondaryAttack( void )
{
	if( m_fInSpecialReload != 0 || m_fInReload || CBasePlayerWeapon::m_fInReload )
	{
		m_fReloadExitRequested = FALSE;
		m_fInSpecialReload = 0;
		m_fInReload = FALSE;
		CBasePlayerWeapon::m_fInReload = FALSE;
		m_flNextReload = 0.0f;
	}

	if( !m_fInADS )
	{
		m_fInADS = TRUE;
		m_pPlayer->pev->fov = m_pPlayer->m_iFOV = SHOTGUN_ADS_FOV;
		if( !m_fADSMoveSlowApplied )
		{
			float flBaseSpeed = m_pPlayer->pev->maxspeed;
			if( flBaseSpeed <= 1.0f && m_flADSOldMaxSpeed > 1.0f )
			{
				flBaseSpeed = m_flADSOldMaxSpeed;
			}
			if( flBaseSpeed <= 1.0f )
			{
				flBaseSpeed = SHOTGUN_ADS_BASE_SPEED_FALLBACK;
			}
			if( flBaseSpeed > 1.0f )
			{
				m_flADSOldMaxSpeed = flBaseSpeed;
				m_fADSMoveSlowApplied = TRUE;
			}
		}
		SendWeaponAnim( SHOTGUN_IDLE );
	}

	m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + 0.1f;
	m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + 5.0f;
}

void CShotgun::Reload( void )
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

	if( m_pPlayer->m_rgAmmo[m_iPrimaryAmmoType] <= 0 || m_iClip == SHOTGUN_MAX_CLIP )
		return;

	// don't start reloading until recoil is done. Once the special reload
	// sequence has begun, m_flTimeWeaponIdle controls shell insertion timing.
	if( m_fInSpecialReload == 0 && m_flNextPrimaryAttack > UTIL_WeaponTimeBase() )
		return;

	// Cannot interrupt finishing part of reload with another reload iteration
	if( m_fInSpecialReload == 3 )
		return;

	// check to see if we're ready to reload
	if( m_fInSpecialReload == 0 )
	{
		SendWeaponAnim( SHOTGUN_START_RELOAD );
		m_fInSpecialReload = 1;
		m_pPlayer->m_flNextAttack = UTIL_WeaponTimeBase() + 0.6f;
		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + 0.6f;
		m_flNextPrimaryAttack = UTIL_WeaponTimeBase() + 1.0f;
		m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + 1.0f;
		return;
	}
	else if( m_fInSpecialReload == 1 )
	{
		if( m_flTimeWeaponIdle > UTIL_WeaponTimeBase() )
			return;
		// was waiting for gun to move to side
		m_fInSpecialReload = 2;

		SendWeaponAnim( SHOTGUN_RELOAD );

		m_flNextReload = UTIL_WeaponTimeBase() + 0.67f;
		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + 0.67f;
	}
	else if( m_fInSpecialReload == 2 )
	{
		// Add them to the clip
		m_iClip += 1;
		m_pPlayer->m_rgAmmo[m_iPrimaryAmmoType] -= 1;
		m_fInSpecialReload = 1;
	}
}

void CShotgun::ItemPostFrame( void )
{
	const BOOL bWasInsertingReload = ( m_fInSpecialReload == 2 );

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
				flBaseSpeed = SHOTGUN_ADS_BASE_SPEED_FALLBACK;
			}

			m_flADSOldMaxSpeed = flBaseSpeed;
			m_fADSMoveSlowApplied = TRUE;
		}

		const BOOL bSprintActive =
			( m_pPlayer->pev->button & IN_RUN ) &&
			( m_pPlayer->pev->flags & FL_ONGROUND ) &&
			!( m_pPlayer->pev->flags & FL_DUCKING );
		const float flSprintScale = bSprintActive ? SHOTGUN_SPRINT_SPEED_SCALE : 1.0f;
		const float flDesiredSpeed = m_flADSOldMaxSpeed * SHOTGUN_ADS_SPEED_MULTIPLIER * flSprintScale;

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

	if( m_pPlayer && m_fInSpecialReload != 0 && ( m_pPlayer->pev->button & ( IN_ATTACK | IN_ATTACK2 ) ) )
	{
		m_fReloadExitRequested = TRUE;
	}

	if( m_pPlayer && m_fReloadExitRequested && m_fInSpecialReload != 0 )
	{
		if( m_fInSpecialReload == 1 && m_flTimeWeaponIdle <= UTIL_WeaponTimeBase() )
		{
			SendWeaponAnim( SHOTGUN_AFTER_RELOAD );
			m_fInSpecialReload = 3;
			m_flNextReload = 0.0f;
			m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + 0.6f;
			m_flNextPrimaryAttack = m_flTimeWeaponIdle;
			m_flNextSecondaryAttack = m_flTimeWeaponIdle;
		}

		m_pPlayer->pev->button &= ~( IN_ATTACK | IN_ATTACK2 | IN_RELOAD );
	}

	CBasePlayerWeapon::ItemPostFrame();

	if( m_pPlayer && m_fReloadExitRequested && bWasInsertingReload && m_fInSpecialReload == 1 )
	{
		SendWeaponAnim( SHOTGUN_AFTER_RELOAD );
		m_fInSpecialReload = 3;
		m_flNextReload = 0.0f;
		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + 0.6f;
		m_flNextPrimaryAttack = m_flTimeWeaponIdle;
		m_flNextSecondaryAttack = m_flTimeWeaponIdle;
	}
	else if( m_fInSpecialReload == 0 )
	{
		m_fReloadExitRequested = FALSE;
	}
}

void CShotgun::WeaponIdle( void )
{
	ResetEmptySound();

	m_pPlayer->GetAutoaimVector( AUTOAIM_5DEGREES );

	// Keep the weapon visually steady while aiming down sights.
	if( m_fInADS )
	{
		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + 0.2f;
		return;
	}

	if( m_flTimeWeaponIdle <  UTIL_WeaponTimeBase() )
	{
		if( m_iClip == 0 && m_fInSpecialReload == 0 && m_pPlayer->m_rgAmmo[m_iPrimaryAmmoType] )
		{
			Reload();
		}
		else if( m_fInSpecialReload != 0 )
		{
			if( m_fInSpecialReload != 3 && m_iClip != SHOTGUN_MAX_CLIP && m_pPlayer->m_rgAmmo[m_iPrimaryAmmoType] )
			{
				Reload();
			}
			else
			{
				if( m_fInSpecialReload != 3 )
				{
					// reload debounce has timed out
					SendWeaponAnim( SHOTGUN_AFTER_RELOAD );
					m_fInSpecialReload = 3;
					m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + 0.6f;
				}
				else
				{
					// After reload animation has finished
					m_fInSpecialReload = 0;
					m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + 1.5f;
				}
			}
		}
		else
		{
			SendWeaponAnim( SHOTGUN_IDLE );
			m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + 5.0f;
		}
	}
}

class CShotgunAmmo : public CBasePlayerAmmo
{
	void Spawn( void )
	{ 
		Precache();
		SET_MODEL( ENT( pev ), "models/w_shotbox.mdl" );
		CBasePlayerAmmo::Spawn();
	}
	void Precache( void )
	{
		PRECACHE_MODEL( "models/w_shotbox.mdl" );
		PRECACHE_SOUND( "items/9mmclip1.wav" );
	}
	BOOL AddAmmo( CBaseEntity *pOther ) 
	{ 
		if( pOther->GiveAmmo( AMMO_BUCKSHOTBOX_GIVE, "buckshot", BUCKSHOT_MAX_CARRY ) != -1 )
		{
			EMIT_SOUND( ENT( pev ), CHAN_ITEM, "items/9mmclip1.wav", 1, ATTN_NORM );
			return TRUE;
		}
		return FALSE;
	}
};

LINK_ENTITY_TO_CLASS( ammo_buckshot, CShotgunAmmo )
