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
#if !OEM_BUILD && !HLDEMO_BUILD

#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "player.h"
#include "monsters.h"
#include "weapons.h"
#include "nodes.h"
#include "effects.h"
#include "customentity.h"
#include "gamerules.h"
#include "hud_effects_shared.h"
#include "melee_impact_shared.h"
#include "chainsaw_massacre_shared.h"
#include "pm_shared.h"

#define	CHAINSAW_PRIMARY_VOLUME			450
#define	CHAINSAW_BODYHIT_VOLUME			128
#define	CHAINSAW_WALLHIT_VOLUME			512
#define CHAINSAW_RANGE					60.0f
#define CHAINSAW_HITBOX_HALF_WIDTH		30.0f
#define CHAINSAW_HITBOX_HALF_HEIGHT		30.0f

#define CHAINSAW_DRAW_INTERVAL			1.53f
#define CHAINSAW_DRAW_SOUND_DELAY		( 8.0f / 30.0f )
#define CHAINSAW_IDLE_INTERVAL			5.03f
#define CHAINSAW_EMPTY_INTERVAL			1.70f
#define CHAINSAW_PRIMARY_START_INTERVAL	0.53f
#define CHAINSAW_PRIMARY_LOOP_INTERVAL	0.10f
#define CHAINSAW_PRIMARY_TICK_INTERVAL	CHAINSAW_PRIMARY_LOOP_INTERVAL
#define CHAINSAW_SECONDARY_ANIM_INTERVAL	1.53f
#define CHAINSAW_SECONDARY_LOCK_INTERVAL	( 18.0f / 45.0f )
#define CHAINSAW_SECONDARY_TICK_DELAY	( 6.0f / 45.0f )
#define CHAINSAW_SPRINT_IN_INTERVAL		0.320f
#define CHAINSAW_SPRINT_RUN_INTERVAL		0.593f
#define CHAINSAW_SPRINT_OUT_INTERVAL		0.320f

#define CHAINSAW_SOUND_CHANNEL			CHAN_WEAPON

#define CHAINSAW_PRIMARY_DAMAGE_SCALE	0.8f
#define CHAINSAW_SECONDARY_DAMAGE_SCALE	1.0f
#define CHAINSAW_BLOOD_DAMAGE_SCALE		8.0f
#define CHAINSAW_DAMAGE_TYPE			( DMG_SLASH | DMG_CLUB | DMG_ALWAYSGIB )
#define CHAINSAW_KILL_OVERLAY_FADE_IN	0.08f
#define CHAINSAW_KILL_OVERLAY_HOLD		0.3f
#define CHAINSAW_KILL_OVERLAY_FADE_OUT	2.1f

static const char * const g_pszChainsawSounds[] =
{
	"weapons/chainsaw/chainsaw_idle.wav",
	"weapons/chainsaw/chainsaw_draw.wav",
	"weapons/chainsaw/chainsaw_draw1.wav",
	"weapons/chainsaw/chainsaw_attack1_start.wav",
	"weapons/chainsaw/chainsaw_attack1_loop.wav",
	"weapons/chainsaw/chainsaw_attack1_end.wav",
	"weapons/chainsaw/chainsaw_reload.wav",
	"weapons/chainsaw/chainsaw_slash1.wav",
	"weapons/chainsaw/chainsaw_slash2.wav",
	"weapons/chainsaw/chainsaw_slash3.wav",
	"weapons/chainsaw/chainsaw_slash4.wav"
};

static void PlayChainsawSound( CBasePlayer *pPlayer, const char *pszSound )
{
	if( !pPlayer || !pszSound )
		return;

	EMIT_SOUND_DYN( ENT( pPlayer->pev ), CHAINSAW_SOUND_CHANNEL, pszSound, 1.0f, ATTN_NORM, 0, PITCH_NORM );
}

static void PlayChainsawHum( CBasePlayer *pPlayer )
{
	if( !pPlayer )
		return;

	EMIT_SOUND( ENT( pPlayer->pev ), CHAN_STATIC, "weapons/chainsaw/chainsaw_idle.wav", 1.0f, ATTN_NORM );
}

static void StopChainsawSounds( CBasePlayer *pPlayer, BOOL preserveHum = FALSE )
{
	if( !pPlayer )
		return;

	for( int i = 0; i < ARRAYSIZE( g_pszChainsawSounds ); ++i )
	{
		STOP_SOUND( ENT( pPlayer->pev ), CHAINSAW_SOUND_CHANNEL, g_pszChainsawSounds[i] );
#if CHAINSAW_SOUND_CHANNEL != CHAN_STATIC
		if( !preserveHum || i != 0 )
			STOP_SOUND( ENT( pPlayer->pev ), CHAN_STATIC, g_pszChainsawSounds[i] );
#endif
	}
}

enum chainsaw_e
{
	CHAINSAW_IDLE1 = 0,
	CHAINSAW_DRAW,
	CHAINSAW_DRAW_EMPTY,
	CHAINSAW_ATTACK1_START,
	CHAINSAW_ATTACK1_LOOP,
	CHAINSAW_ATTACK1_END,
	CHAINSAW_RELOAD,
	CHAINSAW_SLASH1,
	CHAINSAW_SLASH2,
	CHAINSAW_SLASH3,
	CHAINSAW_SLASH4,
	CHAINSAW_EMPTY,
	CHAINSAW_SPRINT_IN,
	CHAINSAW_SPRINT_RUN,
	CHAINSAW_SPRINT_OUT
};

enum chainsaw_attack_state
{
	CHAINSAW_ATTACK_OFF = 0,
	CHAINSAW_ATTACK_STARTING,
	CHAINSAW_ATTACK_LOOPING
};

LINK_ENTITY_TO_CLASS( weapon_chainsaw, CChainsaw )

// Refine a hull strike against BSP geometry using the original melee trace.
static void FindHullIntersection( const Vector &vecSrc, TraceResult &tr, float *mins, float *maxs, edict_t *pEntity )
{
	const Vector hullEnd = vecSrc + ( tr.vecEndPos - vecSrc ) * 2.0f;
	TraceResult candidate;
	UTIL_TraceLine( vecSrc, hullEnd, dont_ignore_monsters, pEntity, &candidate );
	if( candidate.flFraction < 1.0f ) { tr = candidate; return; }
	float distance = 1e6f;
	float *bounds[] = { mins, maxs };
	for( int x = 0; x < 2; ++x )
		for( int y = 0; y < 2; ++y )
			for( int z = 0; z < 2; ++z )
			{
				const Vector end = hullEnd + Vector( bounds[x][0], bounds[y][1], bounds[z][2] );
				UTIL_TraceLine( vecSrc, end, dont_ignore_monsters, pEntity, &candidate );
				const float hitDistance = (candidate.vecEndPos - vecSrc).Length();
				if( candidate.flFraction < 1.0f && hitDistance < distance )
				{
					tr = candidate;
					distance = hitDistance;
				}
			}
}

void CChainsaw::Spawn()
{
	SetThink( NULL );
	pev->nextthink = 0;
	m_fSecondaryTickPending = FALSE;
	m_flMassacreStart = m_flMassacreEnd = 0.0f;
	m_fMassacreActivated = FALSE;
	m_fMassacreRevved = FALSE;
	pev->classname = MAKE_STRING( "weapon_chainsaw" );
	Precache();
	m_iId = WEAPON_CHAINSAW;
	SET_MODEL( ENT( pev ), "models/weapons/world/w_chainsaw.mdl" );

	m_iDefaultAmmo = CHAINSAW_DEFAULT_GIVE;
	m_iClip = WEAPON_NOCLIP;
	m_fInAttack = CHAINSAW_ATTACK_OFF;
	m_flNextPrimaryHit = 0.0f;
	m_flNextPrimaryLoop = 0.0f;
	m_flDeploySoundTime = 0.0f;
	m_flNextIdleSound = 0.0f;
	m_iSecondarySwing = 0;
	m_fSecondaryTickPending = FALSE;
	m_fDeploySoundPending = FALSE;
	m_fInSprint = FALSE;
	m_fUnderwater = FALSE;

	FallInit();// get ready to fall down.
}

void CChainsaw::Precache( void )
{
	PRECACHE_SOUND( SH_MASSACRE_SOUND );
	m_iId = WEAPON_CHAINSAW;
	PRECACHE_MODEL( "models/weapons/world/w_chainsaw.mdl" );
	PRECACHE_MODEL( "models/weapons/view/v_chainsaw.mdl" );

	PRECACHE_MODEL( "models/weapons/ammo/w_9mmclip.mdl" );
	PRECACHE_SOUND( "items/9mmclip1.wav" );

	PRECACHE_SOUND( "weapons/357_cock1.wav" );
	PRECACHE_SOUND( "weapons/cbar_hit1.wav" );
	PRECACHE_SOUND( "weapons/cbar_hit2.wav" );
	PRECACHE_SOUND( SH_MELEE_METAL_SOUND );
	PRECACHE_SOUND( "weapons/cbar_hitbod1.wav" );
	PRECACHE_SOUND( "weapons/cbar_hitbod2.wav" );
	PRECACHE_SOUND( "weapons/cbar_hitbod3.wav" );
	PRECACHE_SOUND( "kelly/cbar_hitkelly1.wav" );
	PRECACHE_SOUND( "kelly/cbar_hitkelly2.wav" );
	PRECACHE_SOUND( "kelly/cbar_hitkelly3.wav" );

	PRECACHE_SOUND( "weapons/chainsaw/chainsaw_idle.wav" );
	PRECACHE_SOUND( "weapons/chainsaw/chainsaw_draw.wav" );
	PRECACHE_SOUND( "weapons/chainsaw/chainsaw_draw1.wav" );
	PRECACHE_SOUND( "weapons/chainsaw/chainsaw_attack1_start.wav" );
	PRECACHE_SOUND( "weapons/chainsaw/chainsaw_attack1_loop.wav" );
	PRECACHE_SOUND( "weapons/chainsaw/chainsaw_attack1_end.wav" );
	PRECACHE_SOUND( "weapons/chainsaw/chainsaw_reload.wav" );
	PRECACHE_SOUND( "weapons/chainsaw/chainsaw_slash1.wav" );
	PRECACHE_SOUND( "weapons/chainsaw/chainsaw_slash2.wav" );
	PRECACHE_SOUND( "weapons/chainsaw/chainsaw_slash3.wav" );
	PRECACHE_SOUND( "weapons/chainsaw/chainsaw_slash4.wav" );
}

BOOL CChainsaw::Deploy( void )
{
	const BOOL result = DefaultDeploy( "models/weapons/view/v_chainsaw.mdl", "models/weapons/world/w_chainsaw.mdl", CHAINSAW_DRAW, "crowbar" );
	if( result )
	{
		StopChainsawSounds( m_pPlayer );
		m_fInAttack = CHAINSAW_ATTACK_OFF;
		m_fSecondaryTickPending = FALSE;
		m_fDeploySoundPending = TRUE;
		m_flDeploySoundTime = gpGlobals->time + CHAINSAW_DRAW_SOUND_DELAY;
		m_flNextIdleSound = gpGlobals->time + CHAINSAW_DRAW_INTERVAL;
		m_fInSprint = FALSE;
		m_fUnderwater = FALSE;
		SetThink( &CChainsaw::DeploySoundThink );
		pev->nextthink = m_flDeploySoundTime;
		m_pPlayer->m_flNextAttack = UTIL_WeaponTimeBase() + CHAINSAW_DRAW_INTERVAL;
		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + CHAINSAW_DRAW_INTERVAL;
	}
	return result;
}

void CChainsaw::DeploySoundThink( void )
{
	SetThink( NULL );
	pev->nextthink = 0;
	m_fDeploySoundPending = FALSE;

	if( !m_pPlayer || m_pPlayer->m_pActiveItem != this ||
		!m_pPlayer->IsAlive() || m_pPlayer->pev->waterlevel == 3 || !HasAmmo() )
		return;

	PlayChainsawSound( m_pPlayer, "weapons/chainsaw/chainsaw_draw.wav" );
}

void CChainsaw::AttachToPlayer( CBasePlayer *pPlayer )
{
	CBasePlayerWeapon::AttachToPlayer( pPlayer );

	if( m_fDeploySoundPending && pPlayer && pPlayer->m_pActiveItem == this )
	{
		SetThink( &CChainsaw::DeploySoundThink );
		pev->nextthink = Q_max( gpGlobals->time + 0.01f, m_flDeploySoundTime );
	}
}

int CChainsaw::AddToPlayer( CBasePlayer *pPlayer )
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

void CChainsaw::Holster( int skiplocal /* = 0 */ )
{
	EndMassacre(); // Also handles death, stripping weapons and forced transitions.
	StopChainsawSounds( m_pPlayer );
	SetThink( NULL );
	pev->nextthink = 0;
	m_fSecondaryTickPending = FALSE;
	m_fDeploySoundPending = FALSE;
	m_flNextIdleSound = 0.0f;
	m_fInSprint = FALSE;
	m_fUnderwater = FALSE;
	m_pPlayer->m_flNextAttack = UTIL_WeaponTimeBase() + 0.5f;
	m_fInAttack = CHAINSAW_ATTACK_OFF;
	CBasePlayerWeapon::Holster( skiplocal );
}

void CChainsaw::PrepareQuickItemUse( void )
{
	// Cancel action audio/damage, but keep the background motor running like Tesla.
	StopChainsawSounds( m_pPlayer, TRUE );
	SetThink( NULL );
	pev->nextthink = 0;
	m_fInAttack = CHAINSAW_ATTACK_OFF;
	m_fSecondaryTickPending = FALSE;
	m_fDeploySoundPending = FALSE;
	m_fInSprint = FALSE;
	SendWeaponAnim( HasAmmo() && m_pPlayer->pev->waterlevel != 3 ? CHAINSAW_IDLE1 : CHAINSAW_EMPTY );
	m_flTimeWeaponIdle = UTIL_WeaponTimeBase();
}

int CChainsaw::GetItemInfo( ItemInfo *p )
{
	p->pszName = "weapon_chainsaw";
	p->pszAmmo1 = "FUEL";
	p->iMaxAmmo1 = 100;
	p->pszAmmo2 = NULL;
	p->iMaxAmmo2 = -1;
	p->iMaxClip = WEAPON_NOCLIP;
	p->iSlot = 0;
	p->iPosition = 3;
	p->iId = m_iId = WEAPON_CHAINSAW;
	p->iFlags = 0;
	p->iWeight = CHAINSAW_WEIGHT;

	return 1;
}

BOOL CChainsaw::HasAmmo( void )
{
	if( m_pPlayer->m_rgAmmo[m_iPrimaryAmmoType] <= 0 )
		return FALSE;

	return TRUE;
}

BOOL CChainsaw::UseAmmo( int count )
{
	if( count <= 0 )
		return TRUE;

	if( g_pGameRules->IsBustingGame() )
		return TRUE;

	if( m_pPlayer->m_rgAmmo[m_iPrimaryAmmoType] <= 0 )
		return FALSE;

	const int used = Q_min( count, m_pPlayer->m_rgAmmo[m_iPrimaryAmmoType] );
	m_pPlayer->m_rgAmmo[m_iPrimaryAmmoType] -= used;
	return used == count;
}

BOOL CChainsaw::IsMassacreRunning( void ) const
{
	return SH_MassacreRunning( m_flMassacreStart, m_flMassacreEnd, gpGlobals->time );
}

BOOL CChainsaw::IsMassacreActive( void ) const
{
	return SH_MassacreActive( m_flMassacreStart, m_flMassacreEnd, gpGlobals->time );
}

float CChainsaw::MassacreRemaining( void ) const
{
	return SH_MassacreRemaining( m_flMassacreStart, m_flMassacreEnd, gpGlobals->time );
}

void CChainsaw::BeginMassacre( void )
{
	if( !m_pPlayer || !m_pPlayer->IsAlive() || IsMassacreRunning() || !HasAmmo() ||
		m_pPlayer->pev->waterlevel == 3 || m_pPlayer->m_flQuickItemEnd > 0.0f ||
		!m_pPlayer->HasStamina( m_pPlayer->GetMaxStamina() ) ) return;
	// Require a full bar, then drain it alongside the fixed ten-second timer.
	// Additional costs such as jumping do not shorten the rage duration.
	m_flMassacreStart = gpGlobals->time;
	m_flMassacreEnd = gpGlobals->time + SH_MASSACRE_DURATION;
	m_pPlayer->m_flStaminaRegenStart = m_flMassacreEnd;
	m_fMassacreActivated = FALSE;
	m_fMassacreRevved = FALSE;
	StopChainsawSounds( m_pPlayer, TRUE );
	SetThink( NULL );
	pev->nextthink = 0;
	m_fInAttack = CHAINSAW_ATTACK_OFF;
	m_fSecondaryTickPending = m_fDeploySoundPending = m_fInSprint = FALSE;
	m_pPlayer->m_fWasSprinting = FALSE;
	m_pPlayer->pev->iuser4 |= PM_PLAYER_MASSACRE_LOCKED;
	m_pPlayer->pev->iuser4 &= ~PM_PLAYER_MASSACRE_CHARGING;
	SendWeaponAnim( CHAINSAW_RELOAD );
	m_flNextPrimaryAttack = m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + SH_MASSACRE_RELOAD_DURATION;
	m_flTimeWeaponIdle = m_flNextPrimaryAttack;
	m_pPlayer->SendStaminaUpdate( TRUE );
}

void CChainsaw::UpdateMassacre( void )
{
	if( m_flMassacreEnd <= 0.0f ) return;
	if( !m_pPlayer || !m_pPlayer->IsAlive() || m_pPlayer->m_pActiveItem != this || !IsMassacreRunning() || !HasAmmo() ||
		m_pPlayer->pev->waterlevel == 3 )
	{
		EndMassacre();
		return;
	}
	m_pPlayer->m_flStaminaRegenStart = m_flMassacreEnd;
	// Forced movement begins with the swings, after the full rev animation.
	if( gpGlobals->time >= m_flMassacreStart + SH_MASSACRE_RELOAD_DURATION )
		m_pPlayer->pev->iuser4 |= PM_PLAYER_MASSACRE_CHARGING;
	m_pPlayer->m_flStamina = Q_min( m_pPlayer->m_flStamina,
		m_pPlayer->GetMaxStamina() * MassacreRemaining() );
	if( !m_fMassacreRevved && gpGlobals->time >= m_flMassacreStart + SH_MASSACRE_REV_DELAY )
	{
		m_fMassacreRevved = TRUE;
		PlayChainsawSound( m_pPlayer, "weapons/chainsaw/chainsaw_reload.wav" );
	}
	if( !m_fMassacreActivated && IsMassacreActive() )
	{
		m_fMassacreActivated = TRUE;
		const float remaining = m_flMassacreEnd - gpGlobals->time;
		const float fadeIn = Q_min( SH_MASSACRE_FADE_IN, remaining * 0.5f );
		const float fadeOut = Q_min( SH_MASSACRE_FADE_OUT, remaining - fadeIn );
		UTIL_ScreenOverlay( m_pPlayer, HUD_SCREEN_OVERLAY_MASSACRE, 220,
			fadeIn, Q_max( 0.0f, remaining - fadeIn - fadeOut ), fadeOut );
		EMIT_SOUND( m_pPlayer->edict(), CHAN_STREAM, SH_MASSACRE_SOUND, 1.0f, ATTN_NONE );
		m_pPlayer->SendWeaponAbilityUpdate( TRUE );
	}
}

void CChainsaw::EndMassacre( void )
{
	if( m_flMassacreEnd <= 0.0f ) return;
	if( m_pPlayer && gpGlobals->time >= m_flMassacreEnd )
		m_pPlayer->ConsumeStamina( m_pPlayer->GetStamina(), FALSE );
	SetThink( NULL );
	pev->nextthink = 0;
	m_fSecondaryTickPending = FALSE;
	m_flMassacreStart = m_flMassacreEnd = 0.0f;
	m_fMassacreActivated = FALSE;
	m_fMassacreRevved = FALSE;
	if( m_pPlayer )
	{
		m_pPlayer->pev->iuser4 &= ~( PM_PLAYER_MASSACRE_LOCKED | PM_PLAYER_MASSACRE_CHARGING );
		STOP_SOUND( m_pPlayer->edict(), CHAN_STREAM, SH_MASSACRE_SOUND );
		UTIL_ScreenOverlay( m_pPlayer, HUD_SCREEN_OVERLAY_MASSACRE, 0, 0, 0, 0 );
		m_pPlayer->SendWeaponAbilityUpdate( TRUE );
		m_pPlayer->SendStaminaUpdate( TRUE );
	}
}

void CChainsaw::ItemPostFrame( void )
{
	UpdateSpreadRecovery();

	const float flNow = UTIL_WeaponTimeBase();
	if( ( m_pPlayer->m_afButtonPressed & IN_ALT1 ) &&
		m_flNextPrimaryAttack <= flNow && m_flNextSecondaryAttack <= flNow )
		BeginMassacre();
	const BOOL massacre = IsMassacreRunning();
	// Let the reload play exactly once even though the rage starts at frame 30.
	if( massacre && gpGlobals->time < m_flMassacreStart + SH_MASSACRE_RELOAD_DURATION ) return;
	const BOOL fPrimaryDown = !massacre && ( m_pPlayer->pev->button & IN_ATTACK ) != 0;
	const BOOL fSecondaryDown = massacre || ( m_pPlayer->pev->button & IN_ATTACK2 ) != 0;
	const BOOL fUnderwater = m_pPlayer->pev->waterlevel == 3;

	if( fUnderwater )
	{
		if( !m_fUnderwater )
		{
			if( m_fInAttack != CHAINSAW_ATTACK_OFF )
				EndAttack( FALSE );
			StopChainsawSounds( m_pPlayer );
			SetThink( NULL );
			pev->nextthink = 0;
			m_fSecondaryTickPending = FALSE;
			m_fDeploySoundPending = FALSE;
			m_flNextIdleSound = 0.0f;
			m_fInSprint = FALSE;
			m_fUnderwater = TRUE;
			SendWeaponAnim( CHAINSAW_EMPTY );
		}
		m_flNextPrimaryAttack = m_flNextSecondaryAttack = flNow + 0.1f;
		m_flTimeWeaponIdle = flNow + CHAINSAW_EMPTY_INTERVAL;
		return;
	}

	if( m_fUnderwater )
	{
		m_fUnderwater = FALSE;
		SendWeaponAnim( HasAmmo() ? CHAINSAW_IDLE1 : CHAINSAW_EMPTY );
		m_flNextIdleSound = HasAmmo() ? gpGlobals->time : 0.0f;
		m_flTimeWeaponIdle = flNow;
	}

	if( HasAmmo() && gpGlobals->time >= m_flNextIdleSound )
	{
		PlayChainsawHum( m_pPlayer );
		m_flNextIdleSound = gpGlobals->time + CHAINSAW_IDLE_INTERVAL;
	}
	else if( !HasAmmo() && m_flNextIdleSound != 0.0f )
	{
		STOP_SOUND( ENT( m_pPlayer->pev ), CHAN_STATIC, "weapons/chainsaw/chainsaw_idle.wav" );
		m_flNextIdleSound = 0.0f;
	}

	const BOOL fSprinting = m_pPlayer->m_fWasSprinting;
	if( fSprinting )
	{
		if( !m_fInSprint )
		{
			StopChainsawSounds( m_pPlayer, TRUE );
			if( m_fInAttack != CHAINSAW_ATTACK_OFF )
				EndAttack( FALSE );
			if( m_fSecondaryTickPending )
			{
				SetThink( NULL );
				pev->nextthink = 0;
				m_fSecondaryTickPending = FALSE;
			}
			m_fInSprint = TRUE;
			SendWeaponAnim( CHAINSAW_SPRINT_IN );
			m_flNextPrimaryAttack = m_flNextSecondaryAttack = flNow + CHAINSAW_SPRINT_IN_INTERVAL;
			m_flTimeWeaponIdle = flNow + CHAINSAW_SPRINT_IN_INTERVAL;
		}
		else if( m_flTimeWeaponIdle <= flNow )
		{
			SendWeaponAnim( CHAINSAW_SPRINT_RUN );
			m_flTimeWeaponIdle = flNow + CHAINSAW_SPRINT_RUN_INTERVAL;
		}
		return;
	}

	if( m_fInSprint )
	{
		m_fInSprint = FALSE;
		SendWeaponAnim( CHAINSAW_SPRINT_OUT );
		// Return-to-ready is cosmetic: attacks can interrupt it like roster weapons.
		m_flNextPrimaryAttack = m_flNextSecondaryAttack = flNow;
		m_flTimeWeaponIdle = flNow + CHAINSAW_SPRINT_OUT_INTERVAL;
	}

	if( fSecondaryDown && m_flNextSecondaryAttack <= flNow )
	{
		if( m_fInAttack != CHAINSAW_ATTACK_OFF )
			EndAttack( FALSE );

		SecondaryAttack();
		m_pPlayer->pev->button &= ~IN_ATTACK2;
		return;
	}

	if( fPrimaryDown )
	{
		if( m_flNextPrimaryAttack <= flNow )
			PrimaryAttack();
		return;
	}

	if( m_fInAttack != CHAINSAW_ATTACK_OFF )
	{
		EndAttack( TRUE );
		return;
	}

	if( fSecondaryDown )
		return;

	m_fFireOnEmpty = FALSE;

	if( !massacre && !IsUseable() && m_flNextPrimaryAttack < gpGlobals->time )
	{
		if( !( iFlags() & ITEM_FLAG_NOAUTOSWITCHEMPTY ) && g_pGameRules->GetNextBestWeapon( m_pPlayer, this ) )
		{
			m_flNextPrimaryAttack = gpGlobals->time + 0.3f;
			return;
		}
	}

	WeaponIdle();
}

void CChainsaw::PrimaryAttack( void )
{
	const float flNow = UTIL_WeaponTimeBase();

	if( m_pPlayer->pev->waterlevel == 3 )
	{
		if( m_fInAttack != CHAINSAW_ATTACK_OFF )
			EndAttack( TRUE );
		else
		{
			StopChainsawSounds( m_pPlayer );
			PlayEmptySound();
		}

		m_flNextPrimaryAttack = m_flNextSecondaryAttack = flNow + 0.2f;
		m_flTimeWeaponIdle = flNow + CHAINSAW_EMPTY_INTERVAL;
		return;
	}

	if( m_fInAttack == CHAINSAW_ATTACK_OFF )
	{
		if( !HasAmmo() )
		{
			StopChainsawSounds( m_pPlayer );
			SendWeaponAnim( CHAINSAW_EMPTY );
			PlayEmptySound();
			m_flNextPrimaryAttack = m_flNextSecondaryAttack = flNow + 0.2f;
			m_flTimeWeaponIdle = flNow + CHAINSAW_EMPTY_INTERVAL;
			return;
		}

		m_pPlayer->m_iWeaponVolume = CHAINSAW_PRIMARY_VOLUME;
		m_pPlayer->SetAnimation( PLAYER_ATTACK1 );
		SendWeaponAnim( CHAINSAW_ATTACK1_START, 0 );
		PlayChainsawSound( m_pPlayer, "weapons/chainsaw/chainsaw_attack1_start.wav" );

		m_fInAttack = CHAINSAW_ATTACK_STARTING;
		m_flNextPrimaryHit = flNow + CHAINSAW_PRIMARY_START_INTERVAL;
		m_flNextPrimaryLoop = flNow + CHAINSAW_PRIMARY_START_INTERVAL;
		m_flNextPrimaryAttack = m_flNextPrimaryLoop;
		m_flNextSecondaryAttack = flNow + CHAINSAW_SECONDARY_LOCK_INTERVAL;
		m_flTimeWeaponIdle = flNow + CHAINSAW_PRIMARY_START_INTERVAL;
		return;
	}

	if( m_fInAttack == CHAINSAW_ATTACK_STARTING )
	{
		if( flNow < m_flNextPrimaryLoop )
		{
			m_flNextPrimaryAttack = m_flNextPrimaryLoop;
			return;
		}

		if( !HasAmmo() )
		{
			EndAttack( TRUE );
			return;
		}

		UseAmmo( 1 );
		SendWeaponAnim( CHAINSAW_ATTACK1_LOOP, 0 );
		PlayChainsawSound( m_pPlayer, "weapons/chainsaw/chainsaw_attack1_loop.wav" );
		m_fInAttack = CHAINSAW_ATTACK_LOOPING;
		m_flNextPrimaryLoop = flNow + CHAINSAW_PRIMARY_LOOP_INTERVAL;
		m_flNextPrimaryHit = flNow;
	}

	if( m_fInAttack == CHAINSAW_ATTACK_LOOPING )
	{
		if( flNow >= m_flNextPrimaryLoop )
		{
			if( !HasAmmo() )
			{
				EndAttack( TRUE );
				return;
			}

			UseAmmo( 1 );
			SendWeaponAnim( CHAINSAW_ATTACK1_LOOP, 0 );
			PlayChainsawSound( m_pPlayer, "weapons/chainsaw/chainsaw_attack1_loop.wav" );
			m_flNextPrimaryLoop = flNow + CHAINSAW_PRIMARY_LOOP_INTERVAL;
		}

		if( flNow >= m_flNextPrimaryHit )
		{
			m_pPlayer->SetAnimation( PLAYER_ATTACK1 );
			ChainsawAttack( CHAINSAW_PRIMARY_DAMAGE_SCALE, FALSE );
			m_flNextPrimaryHit = flNow + CHAINSAW_PRIMARY_TICK_INTERVAL;
		}
	}

	if( !m_iClip && m_pPlayer->m_rgAmmo[m_iPrimaryAmmoType] <= 0 )
		// HEV suit - indicate out of ammo condition
		m_pPlayer->SetSuitUpdate( "!HEV_AMO0", FALSE, 0 );

	m_flNextPrimaryAttack = Q_min( m_flNextPrimaryHit, m_flNextPrimaryLoop );
	m_flNextSecondaryAttack = flNow + CHAINSAW_SECONDARY_LOCK_INTERVAL;
	m_flTimeWeaponIdle = flNow + CHAINSAW_PRIMARY_LOOP_INTERVAL;
}

void CChainsaw::SecondaryAttack( void )
{
	const float flNow = UTIL_WeaponTimeBase();

	if( m_pPlayer->pev->waterlevel == 3 || !HasAmmo() )
	{
		StopChainsawSounds( m_pPlayer );
		SendWeaponAnim( CHAINSAW_EMPTY );
		PlayEmptySound();
		m_flNextPrimaryAttack = m_flNextSecondaryAttack = flNow + 0.2f;
		m_flTimeWeaponIdle = flNow + CHAINSAW_EMPTY_INTERVAL;
		return;
	}

	const int iAnim = CHAINSAW_SLASH1 + ( m_iSecondarySwing++ % 4 );
	const char *pszSlashSound = g_pszChainsawSounds[7 + ( iAnim - CHAINSAW_SLASH1 )];
	SendWeaponAnim( iAnim, 0 );
	PlayChainsawSound( m_pPlayer, pszSlashSound );
	m_pPlayer->SetAnimation( PLAYER_ATTACK1 );
	m_pPlayer->m_iWeaponVolume = CHAINSAW_PRIMARY_VOLUME;

	UseAmmo( 1 );
	ChainsawAttack( CHAINSAW_SECONDARY_DAMAGE_SCALE, TRUE );

	m_fSecondaryTickPending = TRUE;
	SetThink( &CChainsaw::SecondaryAttackTick );
	pev->nextthink = gpGlobals->time + CHAINSAW_SECONDARY_TICK_DELAY;

	m_flNextPrimaryAttack = m_flNextSecondaryAttack = flNow + CHAINSAW_SECONDARY_LOCK_INTERVAL;
	m_flTimeWeaponIdle = flNow + CHAINSAW_SECONDARY_ANIM_INTERVAL;
	if( IsMassacreRunning() && !HasAmmo() ) EndMassacre();
}

void CChainsaw::SecondaryAttackTick( void )
{
	if( !m_fSecondaryTickPending )
		return;

	m_fSecondaryTickPending = FALSE;
	SetThink( NULL );
	pev->nextthink = 0;

	if( !m_pPlayer || m_pPlayer->m_pActiveItem != this ||
		!m_pPlayer->IsAlive() || m_pPlayer->pev->waterlevel == 3 ||
		m_pPlayer->m_fWasSprinting )
		return;

	// If this was a one-fuel swing, the second damage pass is intentionally free.
	if( HasAmmo() )
		UseAmmo( 1 );

	m_pPlayer->SetAnimation( PLAYER_ATTACK1 );
	ChainsawAttack( CHAINSAW_SECONDARY_DAMAGE_SCALE, TRUE );
	if( IsMassacreRunning() && !HasAmmo() ) EndMassacre();
}

static BOOL PointInsideChainsawHitbox( const Vector &vecPoint, const Vector &vecSrc, const Vector &vecForward, const Vector &vecRight, const Vector &vecUp )
{
	const Vector vecCenter = vecSrc + vecForward * ( CHAINSAW_RANGE * 0.5f );
	const Vector vecDelta = vecPoint - vecCenter;
	const float flForward = DotProduct( vecDelta, vecForward );
	const float flRight = DotProduct( vecDelta, vecRight );
	const float flUp = DotProduct( vecDelta, vecUp );

	return fabs( flForward ) <= CHAINSAW_RANGE * 0.5f
		&& fabs( flRight ) <= CHAINSAW_HITBOX_HALF_WIDTH
		&& fabs( flUp ) <= CHAINSAW_HITBOX_HALF_HEIGHT;
}

static void SpawnChainsawBlood( CBaseEntity *pEntity, TraceResult *ptr, const Vector &vecDir, float flDamage )
{
	if( !pEntity || pEntity->BloodColor() == DONT_BLEED )
		return;

	const float flExtraBloodDamage = flDamage * ( CHAINSAW_BLOOD_DAMAGE_SCALE - 1.0f );
	SpawnBlood( ptr->vecEndPos, pEntity->BloodColor(), flExtraBloodDamage );
	pEntity->TraceBleed( flExtraBloodDamage, vecDir, ptr, CHAINSAW_DAMAGE_TYPE );
}

BOOL CChainsaw::FindChainsawDecalTrace( TraceResult &tr, Vector &vecSrc, Vector &vecEnd )
{
	UTIL_MakeVectors( m_pPlayer->pev->v_angle );
	vecSrc = m_pPlayer->GetGunPosition();
	vecEnd = vecSrc + gpGlobals->v_forward * CHAINSAW_RANGE;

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

BOOL CChainsaw::EntityIntersectsChainsawHitbox( CBaseEntity *pEntity, const Vector &vecSrc, const Vector &vecForward, const Vector &vecRight, const Vector &vecUp )
{
	if( !pEntity )
		return FALSE;

	if( PointInsideChainsawHitbox( pEntity->Center(), vecSrc, vecForward, vecRight, vecUp )
		|| PointInsideChainsawHitbox( pEntity->BodyTarget( vecSrc ), vecSrc, vecForward, vecRight, vecUp )
		|| PointInsideChainsawHitbox( pEntity->pev->origin, vecSrc, vecForward, vecRight, vecUp ) )
		return TRUE;

	const Vector vecCenter = vecSrc + vecForward * ( CHAINSAW_RANGE * 0.5f );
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

				if( PointInsideChainsawHitbox( vecCorner, vecSrc, vecForward, vecRight, vecUp ) )
					return TRUE;
			}
		}
	}

	return FALSE;
}

BOOL CChainsaw::IsEntityVisibleToChainsawHitbox( CBaseEntity *pEntity, const Vector &vecSrc )
{
	if( !pEntity )
		return FALSE;

	TraceResult tr;
	UTIL_TraceLine( vecSrc, pEntity->BodyTarget( vecSrc ), ignore_monsters, ENT( m_pPlayer->pev ), &tr );

	return tr.flFraction >= 1.0f || tr.pHit == ENT( pEntity->pev ) || tr.fStartSolid;
}

BOOL CChainsaw::ChainsawAttack( float flDamageScale, BOOL fPlayHitSounds )
{
	Vector vecSrc;
	Vector vecEnd;
	TraceResult tr;
	const BOOL fHitDecalTrace = FindChainsawDecalTrace( tr, vecSrc, vecEnd );
	BOOL fHitBody = FALSE;

#if !CLIENT_DLL
	float flVol = 1.0f;
	BOOL fHitSkeleton = FALSE;
	BOOL fHitWorld = FALSE;
	BOOL fTriggeredKillOverlay = FALSE;

	UTIL_MakeVectors( m_pPlayer->pev->v_angle );
	const Vector vecForward = gpGlobals->v_forward;
	const Vector vecRight = gpGlobals->v_right;
	const Vector vecUp = gpGlobals->v_up;
	const Vector vecHitboxCenter = vecSrc + vecForward * ( CHAINSAW_RANGE * 0.5f );
	const float flSearchRadius = sqrt( ( CHAINSAW_RANGE * 0.5f ) * ( CHAINSAW_RANGE * 0.5f )
		+ CHAINSAW_HITBOX_HALF_WIDTH * CHAINSAW_HITBOX_HALF_WIDTH
		+ CHAINSAW_HITBOX_HALF_HEIGHT * CHAINSAW_HITBOX_HALF_HEIGHT ) + 48.0f;

	CBaseEntity *pEntity = NULL;
	while( ( pEntity = UTIL_FindEntityInSphere( pEntity, vecHitboxCenter, flSearchRadius ) ) != NULL )
	{
		if( pEntity == m_pPlayer || pEntity->pev->takedamage == DAMAGE_NO )
			continue;

		if( !EntityIntersectsChainsawHitbox( pEntity, vecSrc, vecForward, vecRight, vecUp ) )
			continue;

		if( !IsEntityVisibleToChainsawHitbox( pEntity, vecSrc ) )
			continue;

		CBaseMonster *pMonster = pEntity->MyMonsterPointer();
		const BOOL fWasAlive = pEntity->pev->deadflag == DEAD_NO && pEntity->pev->health > 0;
		const BOOL fHadKilledMemory = pMonster && pMonster->HasMemory( bits_MEMORY_KILLED );
		const BOOL fCanTriggerKillOverlay = pEntity->Classify() != CLASS_NONE && pEntity->Classify() != CLASS_MACHINE;

		float flDmg;
		ClearMultiDamage();

		if( g_pGameRules->IsMultiplayer() )
			flDmg = gSkillData.plrDmgChainsaw * 1.2f;
		else
			flDmg = gSkillData.plrDmgChainsaw;

		flDmg *= flDamageScale * 1.5f;

		TraceResult hitTrace;
		memset( &hitTrace, 0, sizeof( hitTrace ) );
		hitTrace.flFraction = 1.0f;
		hitTrace.pHit = ENT( pEntity->pev );
		hitTrace.vecEndPos = pEntity->BodyTarget( vecSrc );
		hitTrace.iHitgroup = HITGROUP_GENERIC;

		g_vecAttackDir = vecForward;
		pEntity->TraceAttack( m_pPlayer->pev, flDmg, vecForward, &hitTrace, CHAINSAW_DAMAGE_TYPE );
		SpawnChainsawBlood( pEntity, &hitTrace, vecForward, flDmg );
		ApplyMultiDamage( m_pPlayer->pev, m_pPlayer->pev );

		if( !fTriggeredKillOverlay && fCanTriggerKillOverlay )
		{
			const BOOL fKilledByMonsterMemory = pMonster && !fHadKilledMemory && pMonster->HasMemory( bits_MEMORY_KILLED );
			const BOOL fKilledByHealth = fWasAlive && ( pEntity->pev->deadflag != DEAD_NO || pEntity->pev->health <= 0 );

			if( fKilledByMonsterMemory || fKilledByHealth )
			{
				UTIL_ScreenOverlay( m_pPlayer, HUD_SCREEN_OVERLAY_BLOOD, 54, CHAINSAW_KILL_OVERLAY_FADE_IN, CHAINSAW_KILL_OVERLAY_HOLD, CHAINSAW_KILL_OVERLAY_FADE_OUT );
				fTriggeredKillOverlay = TRUE;
			}
		}

		if( pEntity->Classify() != CLASS_NONE && pEntity->Classify() != CLASS_MACHINE )
		{
			fHitBody = TRUE;
			fHitSkeleton |= pEntity->Classify() == CLASS_SKELETON;
			m_pPlayer->m_iWeaponVolume = CHAINSAW_BODYHIT_VOLUME;
			flVol = 0.1f;
		}
	}

	if( fHitBody && fPlayHitSounds )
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
	fHitWorld = fHitDecalTrace && ( !pDecalEntity || pDecalEntity->IsBSPModel() );

	if( fHitWorld )
	{
		float fvolbar = fHitBody ? 0.0f : TEXTURETYPE_PlaySound( &tr, vecSrc, vecSrc + ( vecEnd - vecSrc ) * 2.0f, BULLET_PLAYER_MELEE );

		if( g_pGameRules->IsMultiplayer() )
			fvolbar = 1.0f;

		if( !fHitBody && fPlayHitSounds )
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

		DecalGunshot( &tr, BULLET_PLAYER_MELEE );
	}

	m_pPlayer->m_iWeaponVolume = (int)( flVol * CHAINSAW_WALLHIT_VOLUME );
#endif

	return fHitDecalTrace || fHitBody;
}

void CChainsaw::WeaponIdle( void )
{
	ResetEmptySound();

	if( m_flTimeWeaponIdle > UTIL_WeaponTimeBase() )
		return;

	if( HasAmmo() )
	{
		SendWeaponAnim( CHAINSAW_IDLE1 );
		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + CHAINSAW_IDLE_INTERVAL;
	}
	else
	{
		StopChainsawSounds( m_pPlayer );
		SendWeaponAnim( CHAINSAW_EMPTY );
		m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + CHAINSAW_EMPTY_INTERVAL;
	}
}

BOOL CChainsaw::CanHolster( void )
{
	if( IsMassacreRunning() ) return FALSE;
#if CLIENT_DLL
	return TRUE;
#else
	return !g_pGameRules->IsBustingGame();
#endif
}

void CChainsaw::EndAttack( BOOL fSendAnim )
{
	if( fSendAnim )
	{
		SendWeaponAnim( CHAINSAW_ATTACK1_END, 0 );
		PlayChainsawSound( m_pPlayer, "weapons/chainsaw/chainsaw_attack1_end.wav" );
	}

	m_fInAttack = CHAINSAW_ATTACK_OFF;
	m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + CHAINSAW_SECONDARY_ANIM_INTERVAL;
	m_flNextPrimaryAttack = m_flNextSecondaryAttack = UTIL_WeaponTimeBase() + 0.5f;
}

class CChainsawFuel : public CBasePlayerAmmo
{
	void Spawn( void )
	{ 
		pev->classname = MAKE_STRING( "ammo_chainsawfuel" );
		Precache();
		SET_MODEL( ENT( pev ), "models/weapons/ammo/w_gas.mdl" );
		CBasePlayerAmmo::Spawn();
	}

	void Precache( void )
	{
		PRECACHE_MODEL( "models/weapons/ammo/w_gas.mdl" );
		PRECACHE_SOUND( "player/pl_slosh1.wav" );
	}

	BOOL AddAmmo( CBaseEntity *pOther )
	{
		if( pOther->GiveAmmo( AMMO_GAS_GIVE, "gas", URANIUM_MAX_CARRY ) != -1 )
		{
			EMIT_SOUND( ENT( pev ), CHAN_ITEM, "player/pl_slosh1.wav", 1, ATTN_NORM );
			return TRUE;
		}
		return FALSE;
	}
};

// Fuel pickups are registered by the roster's FUEL ammo adapter.
#endif
