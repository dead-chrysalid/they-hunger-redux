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
#include "weapons.h"
#include "monsters.h"
#include "player.h"
#include "gamerules.h"
#include "shake.h"

// Sniper ADS uses a tighter zoom than pistols.
#define TFCSNIPER_ADS_FOV			20
#define TFCSNIPER_ADS_SPEED_MULTIPLIER		0.5f
#define TFCSNIPER_ADS_BASE_SPEED_FALLBACK	210.0f
#define TFCSNIPER_SPRINT_SPEED_SCALE		1.55f

enum tfcsniper_e
{
	TFCSNIPER_IDLE = 0,
	TFCSNIPER_SHOOT1,
	TFCSNIPER_INSERT,
	TFCSNIPER_AFTER_RELOAD,
	TFCSNIPER_START_RELOAD,
	TFCSNIPER_DRAW
};

LINK_ENTITY_TO_CLASS( weapon_einar1, CWeaponEinarTFCSniper )

int CWeaponEinarTFCSniper::AddToPlayer( CBasePlayer *pPlayer )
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

int CWeaponEinarTFCSniper::GetItemInfo( ItemInfo *p )
{
	p->pszName = STRING( pev->classname );
	p->pszAmmo1 = "bullets";
	p->iMaxAmmo1 = SNIPER_MAX_CARRY;
	p->pszAmmo2 = NULL;
	p->iMaxAmmo2 = -1;
	p->iMaxClip = SNIPER_MAX_CLIP;
	p->iFlags = 0;
	p->iSlot = 2;
	p->iPosition = 4;
	p->iId = m_iId = WEAPON_TFCSNIPER;
	p->iWeight = SNIPER_WEIGHT;

	return 1;
}

void CWeaponEinarTFCSniper::Spawn()
{
	Precache();
	m_iId = WEAPON_TFCSNIPER;
	SET_MODEL( ENT( pev ), "models/w_mosin.mdl" );

	m_fInADS = FALSE;
	m_fADSMoveSlowApplied = FALSE;
	m_fReloadExitRequested = FALSE;
	m_flADSOldMaxSpeed = 0.0f;
	m_fInZoom = 0;
	m_flNextReload = 0.0f;
	ResetSpread();

	m_iDefaultAmmo = SNIPER_DEFAULT_GIVE;

	FallInit();// get ready to fall down.
}

void CWeaponEinarTFCSniper::Precache()
{
	PRECACHE_MODEL( "models/v_mosin.mdl" );
	PRECACHE_MODEL( "models/w_mosin.mdl" );
	PRECACHE_MODEL( "models/p_sniper.mdl" );

	PRECACHE_SOUND( "weapons/mosin-1.wav" );
	PRECACHE_SOUND( "weapons/mosin_insert.wav" );
	PRECACHE_SOUND( "weapons/mosin_after_reload.wav" );
	PRECACHE_SOUND( "weapons/mosin_start_reload.wav" );

	PRECACHE_SOUND( "weapons/dial_in.wav" );
	PRECACHE_SOUND( "weapons/dial_out.wav" );

	m_usFireSniper = PRECACHE_EVENT( 1, "events/sniper2.sc" );
}

BOOL CWeaponEinarTFCSniper::Deploy()
{
	m_fInSpecialReload = 0;
	m_fInADS = FALSE;
	m_fInZoom = 0;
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
	return DefaultDeploy( "models/v_mosin.mdl", "models/p_sniper.mdl", TFCSNIPER_DRAW, "bow" );
}

void CWeaponEinarTFCSniper::Holster( int skiplocal /* = 0 */ )
{
	m_fInReload = FALSE;// cancel any reload in progress.
	m_fReloadExitRequested = FALSE;

	if( !m_pPlayer )
		return;

	// Cleanly exit ADS on holster.
	if( m_fInADS )
	{
		EMIT_SOUND( ENT( m_pPlayer->pev ), CHAN_ITEM, "weapons/dial_out.wav", 1.0f, ATTN_NORM );
		m_fInADS = FALSE;
		m_fInZoom = 0;
		m_pPlayer->pev->fov = m_pPlayer->m_iFOV = 0;
	}
	if( m_fADSMoveSlowApplied )
	{
		m_pPlayer->pev->maxspeed = 0;
		m_fADSMoveSlowApplied = FALSE;
		m_flADSOldMaxSpeed = 0.0f;
	}

	m_pPlayer->m_flNextAttack = UTIL_WeaponTimeBase() + 0.5f;
}

void CWeaponEinarTFCSniper::PrimaryAttack()
{
	float flSpread;
	int iDmg;

	// don't fire underwater
	if( m_pPlayer->pev->waterlevel == 3 || m_iClip <= 0 )
	{
		if( m_fFireOnEmpty )
		{
			PlayEmptySound();
			m_flNextPrimaryAttack = UTIL_WeaponTimeBase() + 0.25f;
		}
		if( m_flTimeWeaponIdle > UTIL_WeaponTimeBase() )
		{
			SendWeaponAnim( TFCSNIPER_IDLE );
			m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + UTIL_SharedRandomFloat( m_pPlayer->random_seed, 15, 20 );
		}
		return;
	}

	m_pPlayer->m_iWeaponVolume = LOUD_GUN_VOLUME;
	m_pPlayer->m_iWeaponFlash = BRIGHT_GUN_FLASH;

	m_iClip--;

	m_pPlayer->pev->effects = (int)( m_pPlayer->pev->effects ) | EF_MUZZLEFLASH;

	// player "shoot" animation
	m_pPlayer->SetAnimation( PLAYER_ATTACK1 );

	UTIL_MakeVectors( m_pPlayer->pev->v_angle + m_pPlayer->pev->punchangle );

	Vector vecSrc = m_pPlayer->GetGunPosition();
	Vector vecAiming = gpGlobals->v_forward;

#if CLIENT_DLL
	if( bIsMultiplayer() )
#else   
	if( g_pGameRules->IsMultiplayer() )
#endif
	{
		iDmg = m_fInZoom ? 80 : 40;
	}
	else
	{
		iDmg = 0;
	}

	flSpread = GetCurrentSpread();
	vecAiming = GetRecoilAdjustedAimVector( vecAiming );
	m_pPlayer->FireBulletsPlayer( 1, vecSrc, vecAiming, Vector( flSpread, flSpread, flSpread ), 8192, BULLET_PLAYER_357, 0, 0, m_pPlayer->pev, m_pPlayer->random_seed );
	ApplyShotSpreadKick();
	ApplyShotRecoilKick();
	const float flPostShotSpread = GetCurrentSpread();

        int flags;
#if CLIENT_WEAPONS
	flags = FEV_NOTHOST;
#else
	flags = 0;
#endif

	PLAYBACK_EVENT_FULL( flags, m_pPlayer->edict(), m_usFireSniper, 0.0, g_vecZero, g_vecZero, flSpread, flPostShotSpread, 0, m_pPlayer->random_seed, m_fInZoom, 0 );

	if( !m_iClip && m_pPlayer->m_rgAmmo[m_iPrimaryAmmoType] <= 0 )
		// HEV suit - indicate out of ammo condition
		m_pPlayer->SetSuitUpdate( "!HEV_AMO0", FALSE, 0 );

	m_flNextPrimaryAttack = m_flNextSecondaryAttack = m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + 1.75f;
	m_fInSpecialReload = 0;
}

void CWeaponEinarTFCSniper::SecondaryAttack()
{
	if( m_fInSpecialReload != 0 || m_fInReload )
	{
		m_fReloadExitRequested = FALSE;
		m_fInSpecialReload = 0;
		m_fInReload = FALSE;
		m_flNextReload = 0.0f;
	}

	if( !m_fInADS )
	{
		EMIT_SOUND( ENT( m_pPlayer->pev ), CHAN_ITEM, "weapons/dial_in.wav", 1.0f, ATTN_NORM );
		m_fInADS = TRUE;
		m_fInZoom = 1;
		m_pPlayer->pev->fov = m_pPlayer->m_iFOV = TFCSNIPER_ADS_FOV;
		if( !m_fADSMoveSlowApplied )
		{
			float flBaseSpeed = m_pPlayer->pev->maxspeed;
			if( flBaseSpeed <= 1.0f && m_flADSOldMaxSpeed > 1.0f )
			{
				flBaseSpeed = m_flADSOldMaxSpeed;
			}
			if( flBaseSpeed <= 1.0f )
			{
				flBaseSpeed = TFCSNIPER_ADS_BASE_SPEED_FALLBACK;
			}
			if( flBaseSpeed > 1.0f )
			{
				m_flADSOldMaxSpeed = flBaseSpeed;
				m_fADSMoveSlowApplied = TRUE;
			}
		}
	}

	pev->nextthink = UTIL_WeaponTimeBase() + 0.11f;
	m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + 0.1f;
	m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + 0.2f;
}

void CWeaponEinarTFCSniper::Reload()
{
	if( m_fInADS )
	{
		EMIT_SOUND( ENT( m_pPlayer->pev ), CHAN_ITEM, "weapons/dial_out.wav", 1.0f, ATTN_NORM );
		m_fInADS = FALSE;
		m_fInZoom = 0;
		m_pPlayer->pev->fov = m_pPlayer->m_iFOV = 0;
		if( m_fADSMoveSlowApplied )
		{
			m_pPlayer->pev->maxspeed = 0;
			m_fADSMoveSlowApplied = FALSE;
			m_flADSOldMaxSpeed = 0.0f;
		}
	}

	if( m_pPlayer->m_rgAmmo[m_iPrimaryAmmoType] <= 0 || m_iClip == SNIPER_MAX_CLIP )
		return;

	// don't reload until recoil is done
	if( m_flNextPrimaryAttack > UTIL_WeaponTimeBase() )
		return;

	// Cannot interrupt finishing part of reload with another reload iteration
	if( m_fInSpecialReload == 3 )
		return;

	// check to see if we're ready to reload
	if( m_fInSpecialReload == 0 )
	{
		SendWeaponAnim( TFCSNIPER_START_RELOAD );
		m_fInSpecialReload = 1;
		m_pPlayer->m_flNextAttack = UTIL_WeaponTimeBase() + 0.15f;
		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + 0.15f;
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

		SendWeaponAnim( TFCSNIPER_INSERT );

		m_flNextReload = UTIL_WeaponTimeBase() + 0.5f;
		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + 0.5f;
	}
	else if( m_fInSpecialReload == 2 )
	{
		// Add them to the clip
		m_iClip += 1;
		m_pPlayer->m_rgAmmo[m_iPrimaryAmmoType] -= 1;
		m_fInSpecialReload = 1;
	}
}

void CWeaponEinarTFCSniper::ItemPostFrame()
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
				flBaseSpeed = TFCSNIPER_ADS_BASE_SPEED_FALLBACK;
			}

			m_flADSOldMaxSpeed = flBaseSpeed;
			m_fADSMoveSlowApplied = TRUE;
		}

		const BOOL bSprintActive =
			( m_pPlayer->pev->button & IN_RUN ) &&
			( m_pPlayer->pev->flags & FL_ONGROUND ) &&
			!( m_pPlayer->pev->flags & FL_DUCKING );
		const float flSprintScale = bSprintActive ? TFCSNIPER_SPRINT_SPEED_SCALE : 1.0f;
		const float flDesiredSpeed = m_flADSOldMaxSpeed * TFCSNIPER_ADS_SPEED_MULTIPLIER * flSprintScale;

		if( m_pPlayer->pev->maxspeed < flDesiredSpeed - 0.5f || m_pPlayer->pev->maxspeed > flDesiredSpeed + 0.5f )
		{
			m_pPlayer->pev->maxspeed = flDesiredSpeed;
		}
	}

	if( m_pPlayer && m_fInADS && ( !( m_pPlayer->pev->button & IN_ATTACK2 ) || ( m_pPlayer->pev->button & IN_RUN ) ) )
	{
		EMIT_SOUND( ENT( m_pPlayer->pev ), CHAN_ITEM, "weapons/dial_out.wav", 1.0f, ATTN_NORM );
		m_fInADS = FALSE;
		m_fInZoom = 0;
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
			SendWeaponAnim( TFCSNIPER_AFTER_RELOAD );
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
		SendWeaponAnim( TFCSNIPER_AFTER_RELOAD );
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

void CWeaponEinarTFCSniper::WeaponIdle()
{
	ResetEmptySound();

	// Keep the weapon visually steady while aiming down sights.
	if( m_fInADS )
	{
		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + 0.2f;
		return;
	}

	if( m_flTimeWeaponIdle < UTIL_WeaponTimeBase() )
	{
		if( m_iClip == 0 && m_fInSpecialReload == 0 && m_pPlayer->m_rgAmmo[m_iPrimaryAmmoType] )
		{
			Reload();
		}
		else if( m_fInSpecialReload != 0 )
		{
			if( m_fInSpecialReload != 3 && m_iClip != SNIPER_MAX_CLIP && m_pPlayer->m_rgAmmo[m_iPrimaryAmmoType] )
			{
				Reload();
			}
			else
			{
				if( m_fInSpecialReload != 3 )
				{
					// reload debounce has timed out
					SendWeaponAnim( TFCSNIPER_AFTER_RELOAD );
					m_fInSpecialReload = 3;
					m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + 0.6f;
				}
				else
				{
					// After reload animation has finished
					m_fInSpecialReload = 0;
					m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + 0.5f;
				}
			}
		}
		else
		{
			SendWeaponAnim( TFCSNIPER_IDLE, 1 );
			m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + UTIL_SharedRandomFloat( m_pPlayer->random_seed, 15, 20 );
		}
	}
}
