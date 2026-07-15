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
//
//  hud_msg.cpp
//

#include "hud.h"
#include "cl_util.h"
#include "parsemsg.h"
#include "r_efx.h"
#include "view.h"
#include "../game_shared/melee_fx_shared.h"

#define MAX_CLIENTS 32

extern float g_lastFOV;			// Vit_amiN
extern float g_smoothedWeaponFOV;

/// USER-DEFINED SERVER MESSAGE HANDLERS

int CHud::MsgFunc_ResetHUD( const char *pszName, int iSize, void *pbuf )
{
	ASSERT( iSize == 0 );

	// clear all hud data
	HUDLIST *pList = m_pHudList;

	while( pList )
	{
		if( pList->p )
			pList->p->Reset();
		pList = pList->pNext;
	}

	// reset sensitivity
	m_flMouseSensitivity = 0;

	// reset concussion effect
	m_iConcussionEffect = 0;
	m_ScreenOverlays.Reset();
	m_flHitMarkerTime = -1.0f;
	m_flHitMarkerAlpha = 0.0f;
	m_flKillEffectTime = -1.0f;
	m_flKillEffectSoundTime = -1.0f;

	// Vit_amiN: reset the FOV
	m_iFOV = 0;	// default_fov
	g_lastFOV = 0.0f;
	g_smoothedWeaponFOV = 0.0f;

	return 1;
}

void CAM_ToFirstPerson( void );

void CHud::MsgFunc_ViewMode( const char *pszName, int iSize, void *pbuf )
{
	CAM_ToFirstPerson();
}

void CHud::MsgFunc_InitHUD( const char *pszName, int iSize, void *pbuf )
{
	// prepare all hud data
	HUDLIST *pList = m_pHudList;

	while( pList )
	{
		if( pList->p )
			pList->p->InitHUDData();
		pList = pList->pNext;
	}
}

int CHud::MsgFunc_GameMode( const char *pszName, int iSize, void *pbuf )
{
	BEGIN_READ( pbuf, iSize );
	m_Teamplay = READ_BYTE();

	if( m_Teamplay )
		ClientCmd( "richpresence_gamemode Teamplay\n" );
	else
		ClientCmd( "richpresence_gamemode\n" );
	ClientCmd( "richpresence_update\n" );
	return 1;
}

int CHud::MsgFunc_Damage( const char *pszName, int iSize, void *pbuf )
{
	int		armor, blood;
	Vector	from;
	int		i;
	float	count;

	BEGIN_READ( pbuf, iSize );
	armor = READ_BYTE();
	blood = READ_BYTE();

	for( i = 0; i < 3; i++)
		from[i] = READ_COORD();

	count = ( blood * 0.5 ) + ( armor * 0.5 );

	if( count < 10 )
		count = 10;

	// TODO: kick viewangles,  show damage visually
	return 1;
}

int CHud::MsgFunc_Concuss( const char *pszName, int iSize, void *pbuf )
{
	int r, g, b;
	BEGIN_READ( pbuf, iSize );
	m_iConcussionEffect = READ_BYTE();
	if( m_iConcussionEffect )
	{
		if( m_iHideHUDDisplay & HIDEHUD_NOHEV )
			UnpackRGB( r, g, b, RGB_REDISH );
		else
			UnpackRGB( r, g, b, RGB_YELLOWISH );
		this->m_StatusIcons.EnableIcon( "dmg_concuss", r, g, b );
	}
	else
		this->m_StatusIcons.DisableIcon( "dmg_concuss" );
	return 1;
}

int CHud::MsgFunc_HitMarker( const char *pszName, int iSize, void *pbuf )
{
	BEGIN_READ( pbuf, iSize );
	m_iLastHitGroup = READ_BYTE();
	m_iLastHitHpPercent = READ_BYTE();
	m_iLastHitFlags = READ_BYTE();

	m_flHitMarkerTime = m_flTime;
	m_flHitMarkerAlpha = 0.0f;

	// Play hit sound locally
	gEngfuncs.pfnPlaySoundByName( "weapons/bullet_hit1.wav", 1.0 );

	// Logging
	if( m_pCvarHitLogs->value )
	{
		gEngfuncs.Con_Printf( "Hit! HP: %d%%, Group: %d, Flags: %d\n", m_iLastHitHpPercent, m_iLastHitGroup, m_iLastHitFlags );
	}

	return 1;
}

int CHud::MsgFunc_ScreenOverlay( const char *pszName, int iSize, void *pbuf )
{
	BEGIN_READ( pbuf, iSize );

	const int effectId = READ_BYTE();
	const int alpha = READ_BYTE();
	const float fadeInTime = (float)READ_SHORT() / 1000.0f;
	const float holdTime = (float)READ_SHORT() / 1000.0f;
	const float fadeOutTime = (float)READ_SHORT() / 1000.0f;
	int pulseAlpha = 0;
	int pulseCount = 0;
	float pulse1Time = 0.0f;
	float pulse2Time = 0.0f;
	float pulseDuration = 0.0f;

	if( iSize >= 16 )
	{
		pulseAlpha = READ_BYTE();
		pulseCount = READ_BYTE();
		pulse1Time = (float)READ_SHORT() / 1000.0f;
		pulse2Time = (float)READ_SHORT() / 1000.0f;
		pulseDuration = (float)READ_SHORT() / 1000.0f;
	}

	m_ScreenOverlays.TriggerOverlay( effectId, alpha, fadeInTime, holdTime, fadeOutTime, pulseAlpha, pulseCount, pulse1Time, pulse2Time, pulseDuration );
	return 1;
}

int CHud::MsgFunc_MeleeFX( const char *pszName, int iSize, void *pbuf )
{
	BEGIN_READ( pbuf, iSize );

	const int iEffect = READ_BYTE();
	const unsigned int iRandomSeed = (unsigned int)READ_LONG();

	V_ApplyMeleeFeedback( iEffect, iRandomSeed );
	return 1;
}

void CHud::TriggerKillEffect( void )
{
	if( m_pCvarKillFxEnable && m_pCvarKillFxEnable->value == 0.0f )
		return;

	m_flKillEffectTime = m_flTime;
	m_flKillEffectSoundTime = -1.0f;

	if( !m_pCvarKillFxSound || m_pCvarKillFxSound->value != 0.0f )
	{
		const float delay = m_pCvarKillFxSoundDelay ? m_pCvarKillFxSoundDelay->value : 0.05f;
		m_flKillEffectSoundTime = m_flTime + Q_max( 0.0f, Q_min( delay, 1.0f ) );
	}

	if( !m_pCvarKillFxDistortion || m_pCvarKillFxDistortion->value != 0.0f )
		ClientCmd( "rt_killfx_trigger\n" );
}

void CHud::PlayPendingKillEffectSound( float flTime )
{
	if( m_flKillEffectSoundTime < 0.0f || flTime < m_flKillEffectSoundTime )
		return;

	m_flKillEffectSoundTime = -1.0f;
	if( m_pCvarKillFxSound && m_pCvarKillFxSound->value == 0.0f )
		return;

	const float volumeSetting = m_pCvarKillFxSoundVolume ? m_pCvarKillFxSoundVolume->value : 1.0f;
	const float volume = Q_max( 0.0f, Q_min( volumeSetting, 1.0f ) );
	const float boostSetting = m_pCvarKillFxSoundBoost ? m_pCvarKillFxSoundBoost->value : 3.2f;
	const float boost = Q_max( 1.0f, Q_min( boostSetting, 16.0f ) );
	char command[128];
	snprintf( command, sizeof( command ), "playvol_local ui/kill_effect.wav %.3f %.3f\n", volume, boost );
	ClientCmd( command );
}

int CHud::MsgFunc_KillEffect( const char *pszName, int iSize, void *pbuf )
{
	BEGIN_READ( pbuf, iSize );
	READ_BYTE(); // reserved for future kill-effect variants
	TriggerKillEffect();
	return 1;
}
