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
#include "soundent.h"
#include "gamerules.h"

#define AP9_ADS_FOV				65
#define AP9_ADS_SPEED_MULTIPLIER		0.5f
#define AP9_ADS_BASE_SPEED_FALLBACK		210.0f
#define AP9_SPRINT_SPEED_SCALE			1.55f

enum ap9_e
{
	AP9_IDLE = 0,
	AP9_RELOAD,
	AP9_DRAW,
	AP9_SHOOT1,
	AP9_SHOOT2,
	AP9_SHOOT3
};

LINK_ENTITY_TO_CLASS( weapon_th_ap9, CWeaponEinarAP9 )

void CWeaponEinarAP9::Spawn()
{
	Precache();
	SET_MODEL( ENT( pev ), "models/weapons/world/w_ap9.mdl" );
	m_iId = WEAPON_AP9;

	m_iDefaultAmmo = AP9_DEFAULT_GIVE;

	m_iBurstShots = 0;
	m_fInADS = FALSE;
	m_fADSMoveSlowApplied = FALSE;
	m_flADSOldMaxSpeed = 0.0f;
	ResetSpread();

	FallInit();// get ready to fall down.
}

void CWeaponEinarAP9::Precache()
{
	PRECACHE_MODEL( "models/weapons/view/v_ap9.mdl" );
	PRECACHE_MODEL( "models/weapons/world/w_ap9.mdl" );
	PRECACHE_MODEL( "models/weapons/player/p_ap9.mdl" );

	m_iShell = PRECACHE_MODEL( "models/shell.mdl" );// brass shellTE_MODEL

	PRECACHE_MODEL( "models/weapons/ammo/w_ap9clip.mdl" );
	PRECACHE_SOUND( "items/9mmclip1.wav" );

	PRECACHE_SOUND( "weapons/stenmk2_boltpull.wav" );
	PRECACHE_SOUND( "weapons/stenmk2_clipin.wav" );
	PRECACHE_SOUND( "weapons/stenmk2_clipout.wav" );
	PRECACHE_SOUND( "weapons/ap9_fire.wav" );

	m_usFireAP9 = PRECACHE_EVENT( 1, "events/ap9.sc" );
}

int CWeaponEinarAP9::GetItemInfo( ItemInfo *p )
{
	p->pszName = STRING( pev->classname );
	p->pszAmmo1 = "ap9";
	p->iMaxAmmo1 = AP9_MAX_CARRY;
	p->pszAmmo2 = NULL;
	p->iMaxAmmo2 = -1;
	p->iMaxClip = AP9_MAX_CLIP;
	p->iSlot = 1;
	p->iPosition = 2;
	p->iFlags = 0;
	p->iId = m_iId = WEAPON_AP9;
	p->iWeight = AP9_WEIGHT;

	return 1;
}

int CWeaponEinarAP9::AddToPlayer( CBasePlayer *pPlayer )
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

BOOL CWeaponEinarAP9::Deploy()
{
	m_iBurstShots = 0;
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
	return DefaultDeploy( "models/weapons/view/v_ap9.mdl", "models/weapons/player/p_ap9.mdl", AP9_DRAW, "onehanded" );
}

void CWeaponEinarAP9::Holster( int skiplocal /*= 0*/ )
{
	if( !m_pPlayer )
		return;

	m_pPlayer->m_flNextAttack = UTIL_WeaponTimeBase() + 0.5f;
	m_iBurstShots = 0;
	m_fInADS = FALSE;
	if( m_fADSMoveSlowApplied )
	{
		m_pPlayer->pev->maxspeed = 0;
		m_fADSMoveSlowApplied = FALSE;
		m_flADSOldMaxSpeed = 0.0f;
	}
	m_pPlayer->pev->fov = m_pPlayer->m_iFOV = 0;
}

void CWeaponEinarAP9::SecondaryAttack()
{
	if( !m_fInADS )
	{
		m_fInADS = TRUE;
		m_pPlayer->pev->fov = m_pPlayer->m_iFOV = AP9_ADS_FOV;
		if( !m_fADSMoveSlowApplied )
		{
			float flBaseSpeed = m_pPlayer->pev->maxspeed;
			if( flBaseSpeed <= 1.0f && m_flADSOldMaxSpeed > 1.0f )
			{
				flBaseSpeed = m_flADSOldMaxSpeed;
			}
			if( flBaseSpeed <= 1.0f )
			{
				flBaseSpeed = AP9_ADS_BASE_SPEED_FALLBACK;
			}
			if( flBaseSpeed > 1.0f )
			{
				m_flADSOldMaxSpeed = flBaseSpeed;
				m_fADSMoveSlowApplied = TRUE;
			}
		}
		if( !m_fInReload && m_flNextPrimaryAttack <= UTIL_WeaponTimeBase() )
			SendWeaponAnim( AP9_IDLE, UseDecrement() );
	}

	m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + 0.1f;
	if( !m_fInReload && m_flNextPrimaryAttack <= UTIL_WeaponTimeBase() )
		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + 0.2f;
}

void CWeaponEinarAP9::PrimaryAttack()
{
	if( m_fInADS )
	{
		if( m_iClip <= 0 )
		{
			m_iBurstShots = 0;
			AP9Fire( 0.035f, 0.6f, FALSE );
			return;
		}

		m_iBurstShots += 2;
		AP9Fire( 0.035f, 0.6f, FALSE );
		m_pPlayer->m_flNextAttack = UTIL_WeaponTimeBase() + 0.0625f;
		return;
	}

	AP9Fire( 0.0f, 0.0625f, TRUE );
}

void CWeaponEinarAP9::AP9Fire( float flSpread, float flCycleTime, BOOL fUseAutoAim )
{
	int iBulletType;

	if( m_iClip <= 0 )
	{
		if( m_fFireOnEmpty )
		{
			PlayEmptySound();
			m_flNextPrimaryAttack = m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + 0.2f;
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

#if CLIENT_DLL
	if( bIsMultiplayer() )
#else
	if( g_pGameRules->IsMultiplayer() )
#endif
		iBulletType = BULLET_PLAYER_9MM;
	else
		iBulletType = BULLET_PLAYER_MP5;
	flSpread = GetCurrentSpread();
	vecAiming = GetRecoilAdjustedAimVector( vecAiming );
	m_pPlayer->FireBulletsPlayer( 1, vecSrc, vecAiming, Vector( flSpread, flSpread, flSpread ), 8192, iBulletType, 0, m_pPlayer->pev, m_pPlayer->random_seed );
	ApplyShotSpreadKick();
	ApplyShotRecoilKick();
	const float flPostShotSpread = GetCurrentSpread();

	PLAYBACK_EVENT_FULL( flags, m_pPlayer->edict(), m_usFireAP9, 0.0, g_vecZero, g_vecZero, flSpread, flPostShotSpread, 0, m_pPlayer->random_seed, fUseAutoAim, 0 );

	if( !m_iClip && m_pPlayer->m_rgAmmo[m_iPrimaryAmmoType] <= 0 )
		// HEV suit - indicate out of ammo condition
		m_pPlayer->SetSuitUpdate( "!HEV_AMO0", FALSE, 0 );

	m_flNextPrimaryAttack = m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + flCycleTime;

	m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + UTIL_SharedRandomFloat( m_pPlayer->random_seed, 10, 15 );
}

void CWeaponEinarAP9::Reload()
{
	if( m_fInADS )
	{
		m_iBurstShots = 0;
		m_fInADS = FALSE;
		m_pPlayer->pev->fov = m_pPlayer->m_iFOV = 0;
		if( m_fADSMoveSlowApplied )
		{
			m_pPlayer->pev->maxspeed = 0;
			m_fADSMoveSlowApplied = FALSE;
			m_flADSOldMaxSpeed = 0.0f;
		}
	}

	if( m_pPlayer->m_rgAmmo[m_iPrimaryAmmoType] <= 0 || m_iClip == AP9_MAX_CLIP )
		return;

	if( DefaultReload( AP9_MAX_CLIP, AP9_RELOAD, 1.8 ) )
	{
#if CLIENT_DLL
		if( !bIsMultiplayer() )
#else
		if( !g_pGameRules->IsMultiplayer() )
#endif
			m_flNextPrimaryAttack = m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + 2.9f;
		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + UTIL_SharedRandomFloat( m_pPlayer->random_seed, 10, 15 );
	}
}

void CWeaponEinarAP9::ItemPostFrame()
{
	if( m_pPlayer && m_pPlayer->IsSprintRequested() )
	{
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
				flBaseSpeed = AP9_ADS_BASE_SPEED_FALLBACK;
			}

			m_flADSOldMaxSpeed = flBaseSpeed;
			m_fADSMoveSlowApplied = TRUE;
		}

		const BOOL bSprintActive = m_pPlayer->IsSprintRequested();
		const float flSprintScale = bSprintActive ? AP9_SPRINT_SPEED_SCALE : 1.0f;
		const float flDesiredSpeed = m_flADSOldMaxSpeed * AP9_ADS_SPEED_MULTIPLIER * flSprintScale;

		if( m_pPlayer->pev->maxspeed < flDesiredSpeed - 0.5f || m_pPlayer->pev->maxspeed > flDesiredSpeed + 0.5f )
		{
			m_pPlayer->pev->maxspeed = flDesiredSpeed;
		}
	}

	if( m_pPlayer && m_fInADS && ( !( m_pPlayer->pev->button & IN_ATTACK2 ) || m_pPlayer->IsSprintRequested() ) )
	{
		m_iBurstShots = 0;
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

void CWeaponEinarAP9::WeaponIdle()
{
	ResetEmptySound();

	m_pPlayer->GetAutoaimVector( AUTOAIM_5DEGREES );

	if( m_iBurstShots >= 2 )
	{
		if( m_pPlayer->m_flNextAttack > UTIL_WeaponTimeBase() )
			return;
		if( m_iClip <= 0 )
		{
			m_iBurstShots = 0;
			return;
		}
		m_iBurstShots += 2;
		AP9Fire( 0.035f, 0.6f, FALSE );
		m_pPlayer->m_flNextAttack = UTIL_WeaponTimeBase() + 0.0625f;
		if( m_iBurstShots >= 6 )
			m_iBurstShots = 0;
	}

	if( m_fInADS )
	{
		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + 0.2f;
		return;
	}

	if( m_flTimeWeaponIdle > UTIL_WeaponTimeBase() )
		return;

	if( m_iClip )
	{
		SendWeaponAnim( AP9_IDLE );

		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + 20.0f; // how long till we do this again.
	}
}

class CAP9Ammo : public CBasePlayerAmmo
{
	void Spawn()
	{
		Precache();
		SET_MODEL( ENT( pev ), "models/weapons/ammo/w_ap9clip.mdl" );
		CBasePlayerAmmo::Spawn();
	}
	void Precache(void)
	{
		PRECACHE_MODEL( "models/weapons/ammo/w_ap9clip.mdl" );
		PRECACHE_SOUND( "items/9mmclip1.wav" );
	}
	BOOL AddAmmo( CBaseEntity *pOther )
	{
		int bResult = ( pOther->GiveAmmo( AMMO_AP9_GIVE, "ap9", AP9_MAX_CARRY ) != -1 );
		if( bResult )
		{
			EMIT_SOUND( ENT( pev ), CHAN_ITEM, "items/9mmclip1.wav", 1, ATTN_NORM );
		}
		return bResult;
	}
};
LINK_ENTITY_TO_CLASS( ammo_th_ap9, CAP9Ammo )
