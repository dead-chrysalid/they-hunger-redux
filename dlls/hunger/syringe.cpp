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
#include "hud_effects_shared.h"

#define SYRINGE_VIEW_MODEL "models/weapons/view/v_syringe.mdl"
#define SYRINGE_WORLD_MODEL "models/weapons/world/w_syringe.mdl"

#define SYRINGE_DRAW_INTERVAL ( 30.0f / 30.0f )
#define SYRINGE_USE_INTERVAL 3.5f
#define SYRINGE_ANIMATION_FRAMES 104.0f
#define SYRINGE_FRAME_TIME ( SYRINGE_USE_INTERVAL / SYRINGE_ANIMATION_FRAMES )
#define SYRINGE_HEAL_FRAME 70.0f
#define SYRINGE_OVERLAY_START_FRAME 40.0f
#define SYRINGE_OVERLAY_PEAK_FRAME 90.0f
#define SYRINGE_OVERLAY_HEARTBEAT1_FRAME 70.0f
#define SYRINGE_OVERLAY_HEARTBEAT2_FRAME 76.0f
#define SYRINGE_OVERLAY_FADE_IN ( ( SYRINGE_OVERLAY_PEAK_FRAME - SYRINGE_OVERLAY_START_FRAME ) * SYRINGE_FRAME_TIME )
#define SYRINGE_OVERLAY_FADE_OUT 0.7f
#define SYRINGE_OVERLAY_BASE_ALPHA 76
#define SYRINGE_OVERLAY_PULSE_ALPHA 198
#define SYRINGE_OVERLAY_PULSE_DURATION 0.24f

#define SYRINGE_HEAL_TIME ( SYRINGE_HEAL_FRAME * SYRINGE_FRAME_TIME )
#define SYRINGE_OVERLAY_START_TIME ( SYRINGE_OVERLAY_START_FRAME * SYRINGE_FRAME_TIME )
#define SYRINGE_OVERLAY_HOLD_TIME 0.0f
#define SYRINGE_OVERLAY_HEARTBEAT1_TIME ( ( SYRINGE_OVERLAY_HEARTBEAT1_FRAME * SYRINGE_FRAME_TIME ) - SYRINGE_OVERLAY_START_TIME )
#define SYRINGE_OVERLAY_HEARTBEAT2_TIME ( ( SYRINGE_OVERLAY_HEARTBEAT2_FRAME * SYRINGE_FRAME_TIME ) - SYRINGE_OVERLAY_START_TIME )

enum syringe_e
{
	SYRINGE_DRAW = 0,
	SYRINGE_IDLE,
	SYRINGE_USE,
	SYRINGE_HOLSTER
};

LINK_ENTITY_TO_CLASS( weapon_syringe, CWeaponSyringe )
LINK_ENTITY_TO_CLASS( weapon_th_medkit, CWeaponSyringe )

void CWeaponSyringe::Spawn()
{
	pev->classname = MAKE_STRING( "weapon_syringe" );
	Precache();
	m_iId = WEAPON_SYRINGE;
	SET_MODEL( ENT( pev ), SYRINGE_WORLD_MODEL );

	m_iDefaultAmmo = SYRINGE_DEFAULT_GIVE;

	FallInit();// get ready to fall down.
}

void CWeaponSyringe::Precache()
{
	PRECACHE_MODEL( SYRINGE_VIEW_MODEL );
	PRECACHE_MODEL( SYRINGE_WORLD_MODEL );

	PRECACHE_SOUND( "items/9mmclip1.wav" );

	PRECACHE_SOUND( "items/medshotno1.wav" );
	PRECACHE_SOUND( "weapons/syringe/syringe_inject.wav" );
	PRECACHE_SOUND( "weapons/syringe/syringe_sleeve.wav" );
}

int CWeaponSyringe::GetItemInfo( ItemInfo *p )
{
	p->pszName = STRING( pev->classname );
	p->pszAmmo1 = "health";
	p->iMaxAmmo1 = SYRINGE_MAX_CARRY;
	p->pszAmmo2 = NULL;
	p->iMaxAmmo2 = -1;
	p->iMaxClip = WEAPON_NOCLIP;
	p->iSlot = 4;
	p->iPosition = 4;
	p->iId = m_iId = WEAPON_SYRINGE;
	p->iWeight = SYRINGE_WEIGHT;
	p->iFlags = ITEM_FLAG_LIMITINWORLD | ITEM_FLAG_EXHAUSTIBLE;

	return 1;
}

int CWeaponSyringe::AddToPlayer( CBasePlayer *pPlayer )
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

int CWeaponSyringe::AddDuplicate( CBasePlayerItem *pOriginal )
{
	CBasePlayerWeapon *pWeapon = (CBasePlayerWeapon *)pOriginal;
	return pWeapon->m_pPlayer->GiveAmmo( 1, (char *)pszAmmo1(), iMaxAmmo1() ) != -1;
}

BOOL CWeaponSyringe::Deploy()
{
	const BOOL result = DefaultDeploy( SYRINGE_VIEW_MODEL, SYRINGE_WORLD_MODEL, SYRINGE_DRAW, "trip" );
	if( result )
	{
		m_fInAttack = 0;
		SetThink( NULL );
		pev->nextthink = 0;
		m_pPlayer->m_flNextAttack = UTIL_WeaponTimeBase() + SYRINGE_DRAW_INTERVAL;
		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + SYRINGE_DRAW_INTERVAL;
	}
	return result;
}

void CWeaponSyringe::Holster(int skiplocal /*= 0*/)
{
	m_fInAttack = 0;
	SetThink( NULL );
	pev->nextthink = 0;
	m_pPlayer->m_flNextAttack = UTIL_WeaponTimeBase() + 0.5f;
	SendWeaponAnim( SYRINGE_HOLSTER );
}

void CWeaponSyringe::PrimaryAttack()
{
	if( m_pPlayer->pev->health >= m_pPlayer->pev->max_health
		|| m_pPlayer->m_rgAmmo[m_iPrimaryAmmoType] <= 0 )
	{
		if( m_fFireOnEmpty )
		{
			PlayEmptySound();
			m_flNextPrimaryAttack = m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + 1.0f;
		}
		return;
	}

	if( m_fInAttack )
		return;

	Use();
}

void CWeaponSyringe::SecondaryAttack()
{
}

void CWeaponSyringe::Use()
{
	SendWeaponAnim( SYRINGE_USE, 0 );
	m_fInAttack = 1;
	m_flNextPrimaryAttack = m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + SYRINGE_USE_INTERVAL + SYRINGE_DRAW_INTERVAL;
	m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + SYRINGE_USE_INTERVAL;

	SetThink( &CWeaponSyringe::InjectionOverlayThink );
	pev->nextthink = gpGlobals->time + Q_max( 0.0f, SYRINGE_OVERLAY_START_TIME );
}

void CWeaponSyringe::InjectionOverlayThink()
{
	SetThink( NULL );
	pev->nextthink = 0;

	if( !m_pPlayer || !m_fInAttack )
		return;

	UTIL_ScreenOverlay( m_pPlayer, HUD_SCREEN_OVERLAY_VEINS, SYRINGE_OVERLAY_BASE_ALPHA, SYRINGE_OVERLAY_FADE_IN, SYRINGE_OVERLAY_HOLD_TIME, SYRINGE_OVERLAY_FADE_OUT,
		SYRINGE_OVERLAY_PULSE_ALPHA, 2, SYRINGE_OVERLAY_HEARTBEAT1_TIME, SYRINGE_OVERLAY_HEARTBEAT2_TIME, SYRINGE_OVERLAY_PULSE_DURATION );

	SetThink( &CWeaponSyringe::InjectionHealThink );
	pev->nextthink = gpGlobals->time + Q_max( 0.0f, SYRINGE_HEAL_TIME - SYRINGE_OVERLAY_START_TIME );
}

void CWeaponSyringe::InjectionHealThink()
{
	if( !m_pPlayer || !m_fInAttack )
	{
		SetThink( NULL );
		pev->nextthink = 0;
		return;
	}

	Heal();

	SetThink( &CWeaponSyringe::InjectionDeployThink );
	pev->nextthink = gpGlobals->time + Q_max( 0.0f, SYRINGE_USE_INTERVAL - SYRINGE_HEAL_TIME );
}

void CWeaponSyringe::InjectionDeployThink()
{
	SetThink( NULL );
	pev->nextthink = 0;
	m_fInAttack = 0;

	if( !m_pPlayer )
		return;

	SendWeaponAnim( SYRINGE_DRAW, 0 );

	const float flNow = UTIL_WeaponTimeBase();
	m_pPlayer->m_flNextAttack = flNow + SYRINGE_DRAW_INTERVAL;
	m_flNextPrimaryAttack = m_flNextSecondaryAttack = flNow + SYRINGE_DRAW_INTERVAL;
	m_flTimeWeaponIdle = flNow + SYRINGE_DRAW_INTERVAL;
}

void CWeaponSyringe::Heal()
{
	if( !m_pPlayer || m_pPlayer->m_rgAmmo[m_iPrimaryAmmoType] <= 0 )
		return;

	m_pPlayer->m_rgAmmo[m_iPrimaryAmmoType]--;

	m_pPlayer->TakeHealth( 45, DMG_GENERIC );
	m_pPlayer->m_iWeaponVolume = NORMAL_GUN_VOLUME;

	if( m_pPlayer->m_rgAmmo[m_iPrimaryAmmoType] <= 0 )
		// HEV suit - indicate out of ammo condition
		m_pPlayer->SetSuitUpdate( "!HEV_AMO0", FALSE, 0 );
}

void CWeaponSyringe::Reload()
{
	SecondaryAttack();
}

void CWeaponSyringe::WeaponIdle()
{
	ResetEmptySound();

	if( m_flTimeWeaponIdle > UTIL_WeaponTimeBase() )
		return;

	if( m_fInAttack )
		return;

	SendWeaponAnim( SYRINGE_IDLE, 0 );
	m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + 20.0f;
}

BOOL CWeaponSyringe::PlayEmptySound()
{
	if( m_iPlayEmptySound )
	{
		EMIT_SOUND( ENT( m_pPlayer->pev ), CHAN_WEAPON, "items/medshotno1.wav", 0.8, ATTN_NORM );
		m_iPlayEmptySound = 0;
	}
	return 0;
}
