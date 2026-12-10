#include "chainsaw_massacre_shared.h"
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
// hud_redraw.cpp
//
#include <cmath>

#include "hud.h"
#include "cl_util.h"
#include "const.h"
#include "pm_shared.h"

#if USE_VGUI
#include "vgui_TeamFortressViewport.h"
#endif

#define MAX_LOGO_FRAMES 56

int grgLogoFrame[MAX_LOGO_FRAMES] =
{
	1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 13, 13, 13, 13, 13, 12, 11, 10, 9, 8, 14, 15,
	16, 17, 18, 19, 20, 20, 20, 20, 20, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 
	29, 29, 29, 29, 29, 28, 27, 26, 25, 24, 30, 31 
};

extern int g_iVisibleMouse;

float HUD_GetFOV( void );
float g_smoothedWeaponFOV = 0.0f;
extern float g_flScopeEntryFade;
extern float g_flSniperAdsBlend;

extern cvar_t *sensitivity;
// Global camera FOV easing rate (1/seconds).
// Higher values start faster and settle sooner (ease-out/log-like feel).
// This applies to all weapon-driven FOV changes (Glock ADS, snipers, crossbow, etc.).
#define WEAPON_FOV_EASE_RATE	12.0f

static float HitMarkerSmoothStep( float flValue )
{
	flValue = Q_max( 0.0f, Q_min( flValue, 1.0f ) );
	return flValue * flValue * ( 3.0f - 2.0f * flValue );
}

static float HitMarkerLerp( float flStart, float flEnd, float flFraction )
{
	return flStart + ( flEnd - flStart ) * HitMarkerSmoothStep( flFraction );
}

static float HitMarkerGetSetting( const cvar_t *pCvar, float flFallback, float flMinimum, float flMaximum )
{
	float flValue = pCvar ? pCvar->value : flFallback;
	if( flValue != flValue )
		flValue = flFallback;
	return Q_max( flMinimum, Q_min( flValue, flMaximum ) );
}

static int HitMarkerGetColor( const cvar_t *pCvar, int iFallback )
{
	return (int)( HitMarkerGetSetting( pCvar, (float)iFallback, 0.0f, 255.0f ) + 0.5f );
}

static float HitMarkerGetAlpha( float flAge, float flFadeInTime, float flPopTime, float flFadeOutTime )
{
	const float flAnimationTime = flPopTime + flFadeOutTime;
	const float flEffectiveFadeInTime = Q_min( flFadeInTime, flPopTime );

	if( flAge < 0.0f || flAge >= flAnimationTime )
		return 0.0f;

	if( flEffectiveFadeInTime > 0.0f && flAge < flEffectiveFadeInTime )
		return HitMarkerSmoothStep( flAge / flEffectiveFadeInTime );

	if( flAge <= flPopTime )
		return 1.0f;

	if( flFadeOutTime <= 0.0f )
		return 0.0f;

	const float flFadeFraction = ( flAge - flPopTime ) / flFadeOutTime;
	return 1.0f - HitMarkerSmoothStep( flFadeFraction );
}

static float HitMarkerGetScale( float flAge, float flPopTime, float flFadeOutTime, float flStartScale, float flPeakScale, float flEndScale )
{
	if( flAge < 0.0f )
		return 0.0f;

	if( flPopTime > 0.0f && flAge < flPopTime )
		return HitMarkerLerp( flStartScale, flPeakScale, flAge / flPopTime );

	if( flFadeOutTime <= 0.0f )
		return flEndScale;

	const float flShrinkFraction = ( flAge - flPopTime ) / flFadeOutTime;
	return HitMarkerLerp( flPeakScale, flEndScale, flShrinkFraction );
}

extern float g_flSniperAdsBlend;

CHudScreenOverlays::CHudScreenOverlays()
{
	m_iBloodOverlay = -1;
	m_iVeinsOverlay = -1;
	m_iMassacreOverlay = -1;
	Reset();
}

int CHudScreenOverlays::Init( void )
{
	Reset();
	return 1;
}

int CHudScreenOverlays::VidInit( void )
{
	m_iBloodOverlay = gHUD.GetSpriteIndex( "screen_overlay/blood" );
	m_iVeinsOverlay = gHUD.GetSpriteIndex( "screen_overlay/veins" );
	m_iMassacreOverlay = gHUD.GetSpriteIndex( "screen_overlay/massacre" );
	Reset();
	return 1;
}

void CHudScreenOverlays::Reset( void )
{
	for( int i = 0; i < MAX_ACTIVE_OVERLAYS; ++i )
	{
		m_Overlays[i].effectId = HUD_SCREEN_OVERLAY_NONE;
		m_Overlays[i].alpha = 0;
		m_Overlays[i].startTime = 0.0f;
		m_Overlays[i].fadeInTime = 0.0f;
		m_Overlays[i].holdTime = 0.0f;
		m_Overlays[i].fadeOutTime = 0.0f;
		m_Overlays[i].pulseAlpha = 0;
		m_Overlays[i].pulseCount = 0;
		m_Overlays[i].pulseTimes[0] = 0.0f;
		m_Overlays[i].pulseTimes[1] = 0.0f;
		m_Overlays[i].pulseDuration = 0.0f;
	}
}

bool CHudScreenOverlays::IsOverlayActive( const screen_overlay_t& overlay, float flTime ) const
{
	if( overlay.effectId == HUD_SCREEN_OVERLAY_NONE || overlay.alpha <= 0 )
		return false;

	const float flDuration = overlay.fadeInTime + overlay.holdTime + overlay.fadeOutTime;
	return flTime < overlay.startTime + flDuration;
}

int CHudScreenOverlays::GetSpriteForEffect( int effectId ) const
{
	switch( effectId )
	{
	case HUD_SCREEN_OVERLAY_BLOOD:
		return m_iBloodOverlay;
	case HUD_SCREEN_OVERLAY_VEINS:
		return m_iVeinsOverlay;
	case HUD_SCREEN_OVERLAY_MASSACRE:
		return m_iMassacreOverlay;
	default:
		return -1;
	}
}

void CHudScreenOverlays::TriggerOverlay( int effectId, int alpha, float fadeInTime, float holdTime, float fadeOutTime, int pulseAlpha, int pulseCount, float pulse1Time, float pulse2Time, float pulseDuration )
{
    if( effectId == HUD_SCREEN_OVERLAY_NONE ) return;
    if( alpha <= 0 )
    {
        for( int i = 0; i < MAX_ACTIVE_OVERLAYS; ++i )
            if( m_Overlays[i].effectId == effectId )
                m_Overlays[i].effectId = HUD_SCREEN_OVERLAY_NONE;
        return;
    }

	if( fadeInTime < 0.0f )
		fadeInTime = 0.0f;
	if( holdTime < 0.0f )
		holdTime = 0.0f;
	if( fadeOutTime < 0.0f )
		fadeOutTime = 0.0f;
	if( pulseAlpha < 0 )
		pulseAlpha = 0;
	if( pulseAlpha > 255 )
		pulseAlpha = 255;
	if( pulseCount < 0 )
		pulseCount = 0;
	if( pulseCount > 2 )
		pulseCount = 2;
	if( pulse1Time < 0.0f )
		pulse1Time = 0.0f;
	if( pulse2Time < 0.0f )
		pulse2Time = 0.0f;
	if( pulseDuration < 0.0f )
		pulseDuration = 0.0f;

	int slot = -1;
	for( int i = 0; i < MAX_ACTIVE_OVERLAYS; ++i )
	{
		if( m_Overlays[i].effectId == effectId )
		{
			slot = i;
			break;
		}
	}

	if( slot < 0 )
	{
		for( int i = 0; i < MAX_ACTIVE_OVERLAYS; ++i )
		{
			if( !IsOverlayActive( m_Overlays[i], gHUD.m_flTime ) )
			{
				slot = i;
				break;
			}
		}
	}

	if( slot < 0 )
	{
		slot = 0;
		for( int i = 1; i < MAX_ACTIVE_OVERLAYS; ++i )
		{
			if( m_Overlays[i].startTime < m_Overlays[slot].startTime )
				slot = i;
		}
	}

	m_Overlays[slot].effectId = effectId;
	m_Overlays[slot].alpha = Q_max( 0, Q_min( alpha, 255 ) );
	m_Overlays[slot].startTime = gHUD.m_flTime;
	m_Overlays[slot].fadeInTime = fadeInTime;
	m_Overlays[slot].holdTime = holdTime;
	m_Overlays[slot].fadeOutTime = fadeOutTime;
	m_Overlays[slot].pulseAlpha = pulseAlpha;
	m_Overlays[slot].pulseCount = pulseCount;
	m_Overlays[slot].pulseTimes[0] = pulse1Time;
	m_Overlays[slot].pulseTimes[1] = pulse2Time;
	m_Overlays[slot].pulseDuration = pulseDuration;
}

int CHudScreenOverlays::DrawTopmost( float flTime )
{
	for( int i = 0; i < MAX_ACTIVE_OVERLAYS; ++i )
	{
		screen_overlay_t& overlay = m_Overlays[i];
		if( !IsOverlayActive( overlay, flTime ) )
		{
			overlay.effectId = HUD_SCREEN_OVERLAY_NONE;
			continue;
		}

		const int sprite = GetSpriteForEffect( overlay.effectId );
		if( sprite < 0 )
			continue;

		const float flAge = flTime - overlay.startTime;
		float flAlphaScale = 1.0f;

		if( overlay.fadeInTime > 0.0f && flAge < overlay.fadeInTime )
		{
			flAlphaScale = flAge / overlay.fadeInTime;
		}
		else if( overlay.fadeOutTime > 0.0f && flAge > overlay.fadeInTime + overlay.holdTime )
		{
			const float flFadeOutAge = flAge - overlay.fadeInTime - overlay.holdTime;
			flAlphaScale = 1.0f - flFadeOutAge / overlay.fadeOutTime;
		}

        if( overlay.effectId == HUD_SCREEN_OVERLAY_MASSACRE )
        {
            if( gHUD.m_fPlayerDead || gHUD.m_iIntermission || g_iUser1 != OBS_NONE )
            {
                overlay.effectId = HUD_SCREEN_OVERLAY_NONE;
                continue;
            }
            flAlphaScale *= SH_MassacreHeartbeat( flAge );
        }
		int alpha = (int)( (float)overlay.alpha * Q_max( 0.0f, Q_min( flAlphaScale, 1.0f ) ) + 0.5f );
		if( overlay.pulseAlpha > alpha && overlay.pulseCount > 0 && overlay.pulseDuration > 0.0f )
		{
			float flPulseScale = 0.0f;
			const float flHalfPulseDuration = overlay.pulseDuration * 0.5f;

			for( int pulseIndex = 0; pulseIndex < overlay.pulseCount; ++pulseIndex )
			{
				const float flPulseAge = fabs( flAge - overlay.pulseTimes[pulseIndex] );
				if( flPulseAge < flHalfPulseDuration )
					flPulseScale = Q_max( flPulseScale, 1.0f - flPulseAge / flHalfPulseDuration );
			}

			if( flPulseScale > 0.0f )
				alpha += (int)( (float)( overlay.pulseAlpha - alpha ) * flPulseScale + 0.5f );
		}

		if( alpha <= 0 )
			continue;

		gHUD.DrawSpriteScaled( sprite, 0, 0, ScreenWidth, ScreenHeight, 255, 255, 255, alpha );
	}

	return 1;
}

int CHud::DrawKillEffectVignette( float flTime )
{
	if( m_flKillEffectTime < 0.0f || ( m_pCvarKillFxVignette && m_pCvarKillFxVignette->value == 0.0f ) )
		return 1;

	const float fadeInTime = HitMarkerGetSetting( m_pCvarKillFxFadeInTime, 0.025f, 0.0f, 3.0f );
	const float holdTime = HitMarkerGetSetting( m_pCvarKillFxHoldTime, 0.04f, 0.0f, 3.0f );
	const float fadeOutTime = HitMarkerGetSetting( m_pCvarKillFxFadeOutTime, 0.32f, 0.0f, 5.0f );
	const float totalTime = fadeInTime + holdTime + fadeOutTime;
	const float age = flTime - m_flKillEffectTime;

	if( age < 0.0f || age >= totalTime )
	{
		m_flKillEffectTime = -1.0f;
		return 1;
	}

	float envelope = 1.0f;
	if( fadeInTime > 0.0f && age < fadeInTime )
		envelope = HitMarkerSmoothStep( age / fadeInTime );
	else if( fadeOutTime > 0.0f && age > fadeInTime + holdTime )
		envelope = 1.0f - HitMarkerSmoothStep( ( age - fadeInTime - holdTime ) / fadeOutTime );

	const int peakAlpha = (int)HitMarkerGetSetting( m_pCvarKillFxVignetteAlpha, 52.0f, 0.0f, 255.0f );
	const float size = HitMarkerGetSetting( m_pCvarKillFxVignetteSize, 0.18f, 0.02f, 0.5f );
	const int width = Q_max( 1, (int)( ScreenWidth * size ) );
	const int height = Q_max( 1, (int)( ScreenHeight * size ) );
	const int bands = 20;

	for( int i = 0; i < bands; ++i )
	{
		const float edgeScale = 1.0f - ( (float)i + 0.5f ) / (float)bands;
		const int alpha = (int)( peakAlpha * envelope * edgeScale * edgeScale + 0.5f );
		if( alpha <= 0 )
			continue;

		const int x0 = i * width / bands;
		const int x1 = ( i + 1 ) * width / bands;
		const int y0 = i * height / bands;
		const int y1 = ( i + 1 ) * height / bands;

		gEngfuncs.pfnFillRGBABlend( x0, 0, Q_max( 1, x1 - x0 ), ScreenHeight, 0, 0, 0, alpha );
		gEngfuncs.pfnFillRGBABlend( ScreenWidth - x1, 0, Q_max( 1, x1 - x0 ), ScreenHeight, 0, 0, 0, alpha );
		gEngfuncs.pfnFillRGBABlend( 0, y0, ScreenWidth, Q_max( 1, y1 - y0 ), 0, 0, 0, alpha );
		gEngfuncs.pfnFillRGBABlend( 0, ScreenHeight - y1, ScreenWidth, Q_max( 1, y1 - y0 ), 0, 0, 0, alpha );
	}

	return 1;
}

// Think
void CHud::Think( void )
{
#if USE_VGUI
	m_scrinfo.iSize = sizeof(m_scrinfo);
	GetScreenInfo(&m_scrinfo);
#endif

	int newfov;
	HUDLIST *pList = m_pHudList;

	while( pList )
	{
		if( pList->p->m_iFlags & HUD_ACTIVE )
			pList->p->Think();
		pList = pList->pNext;
	}

	float flDt = (float)m_flTimeDelta;
	newfov = HUD_GetFOV();
	const int defaultFov = Q_max( (int)default_fov->value, 90 );
	extern int V_WeaponPoseFreezeFov( void );
	const int frozenFov = V_WeaponPoseFreezeFov();
	const int targetFov = g_flSniperAdsBlend > 0.0f ? 25 : frozenFov > 0 ? frozenFov : (( newfov == 0 ) ? defaultFov : newfov);

	// Keep camera FOV transitions smooth globally for any weapon zoom state change.
	if( g_smoothedWeaponFOV <= 0.0f )
	{
		g_smoothedWeaponFOV = (float)targetFov;
	}

	flDt = (float)m_flTimeDelta;
	if( flDt > 0.0f )
	{
		// Exponential ease-out that is stable under variable frametimes.
		const float flAlpha = 1.0f - expf( -WEAPON_FOV_EASE_RATE * flDt );
		g_smoothedWeaponFOV += ( (float)targetFov - g_smoothedWeaponFOV ) * flAlpha;
	}

	if( fabsf( g_smoothedWeaponFOV - (float)targetFov ) < 0.01f )
	{
		g_smoothedWeaponFOV = (float)targetFov;
	}

	m_iFOV = (int)( g_smoothedWeaponFOV + 0.5f );

	// the clients fov is actually set in the client data update section of the hud
	// Set a new sensitivity
	if( m_iFOV == default_fov->value )
	{
		// reset to saved sensitivity
		m_flMouseSensitivity = 0;
	}
	else
	{
		// set a new sensitivity that is proportional to the change from the FOV default
		m_flMouseSensitivity = sensitivity->value * ((float)m_iFOV / Q_max( default_fov->value, 90 )) * CVAR_GET_FLOAT("zoom_sensitivity_ratio");
	}

	// think about default fov
	if( m_iFOV == 0 )
	{
		// only let players adjust up in fov,  and only if they are not overriden by something else
		m_iFOV = Q_max( default_fov->value, 90 );  
	}

	if( gEngfuncs.IsSpectateOnly() )
	{
		m_iFOV = gHUD.m_Spectator.GetFOV(); // default_fov->value;
	}
}

// Redraw
// step through the local data,  placing the appropriate graphics & text as appropriate
// returns 1 if they've changed, 0 otherwise
int CHud::Redraw( float flTime, int intermission )
{
	m_fOldTime = m_flTime;	// save time of previous redraw
	m_flTime = flTime;
	m_flTimeDelta = (double)( m_flTime - m_fOldTime );
	static float m_flShotTime = 0;

	// Clock was reset, reset delta
	if( m_flTimeDelta < 0 )
		m_flTimeDelta = 0;

#if USE_VGUI
	// Bring up the scoreboard during intermission
	if (gViewPort)
	{
		if( m_iIntermission && !intermission )
		{
			// Have to do this here so the scoreboard goes away
			m_iIntermission = intermission;
			gViewPort->HideCommandMenu();
			gViewPort->HideScoreBoard();
			gViewPort->UpdateSpectatorPanel();
		}
		else if( !m_iIntermission && intermission )
		{
			m_iIntermission = intermission;
			gViewPort->HideCommandMenu();
			gViewPort->HideVGUIMenu();
#if !USE_NOVGUI_SCOREBOARD
			gViewPort->ShowScoreBoard();
#endif
			gViewPort->UpdateSpectatorPanel();
			// Take a screenshot if the client's got the cvar set
			if( CVAR_GET_FLOAT( "hud_takesshots" ) != 0 )
				m_flShotTime = flTime + 1.0;	// Take a screenshot in a second
		}
	}
#else
	if( !m_iIntermission && intermission )
	{
		// Take a screenshot if the client's got the cvar set
		if( CVAR_GET_FLOAT( "hud_takesshots" ) != 0 )
			m_flShotTime = flTime + 1.0f;	// Take a screenshot in a second
	}
#endif
	if( m_flShotTime && m_flShotTime < flTime )
	{
		gEngfuncs.pfnClientCmd( "snapshot\n" );
		m_flShotTime = 0;
	}

	m_iIntermission = intermission;

	// if no redrawing is necessary
	// return 0;

	m_iHudNumbersYOffset = IsHL25() ? m_iFontHeight * 0.2 : 0;

	if( m_pCvarDraw->value && !intermission )
		m_Health.DrawDamageEffects( flTime );

	if( m_pCvarDraw->value )
	{
		HUDLIST *pList = m_pHudList;

		while( pList )
		{
			if( !intermission )
			{
				if ( ( pList->p->m_iFlags & HUD_ACTIVE ) && !( m_iHideHUDDisplay & HIDEHUD_ALL ) )
					pList->p->Draw( flTime );
			}
			else
			{
				// it's an intermission,  so only draw hud elements that are set to draw during intermissions
				if( pList->p->m_iFlags & HUD_INTERMISSION )
					pList->p->Draw( flTime );
			}

			pList = pList->pNext;
		}
	}

	// are we in demo mode? do we need to draw the logo in the top corner?
	if( m_iLogo )
	{
		int x, y, i;

		if( m_hsprLogo == 0 )
			m_hsprLogo = LoadSprite( "sprites/%d_logo.spr" );

		SPR_Set( m_hsprLogo, 250, 250, 250 );

		x = SPR_Width( m_hsprLogo, 0 );
		x = ScreenWidth - x;
		y = SPR_Height( m_hsprLogo, 0 ) / 2;

		// Draw the logo at 20 fps
		int iFrame = (int)( flTime * 20 ) % MAX_LOGO_FRAMES;
		i = grgLogoFrame[iFrame] - 1;

		SPR_DrawAdditive( i, x, y, NULL );
	}

	/*
	if( g_iVisibleMouse )
	{
		void IN_GetMousePos( int *mx, int *my );
		int mx, my;

		IN_GetMousePos( &mx, &my );

		if( m_hsprCursor == 0 )
		{
			m_hsprCursor = SPR_Load( "sprites/cursor.spr" );
		}

		SPR_Set( m_hsprCursor, 250, 250, 250 );

		// Draw the logo at 20 fps
		SPR_DrawAdditive( 0, mx, my, NULL );
	}
	*/

	const float flHitMarkerAge = m_flHitMarkerTime >= 0.0f ? flTime - m_flHitMarkerTime : -1.0f;
	const bool bHeadshot = ( m_iLastHitGroup == 1 );
	const float flMarkerLength = HitMarkerGetSetting( m_pCvarHitMarkerLength, 14.0f, 1.0f, 128.0f );
	const float flBaseGap = HitMarkerGetSetting( m_pCvarHitMarkerGap, 7.0f, 0.0f, 128.0f );
	const float flOpacity = HitMarkerGetSetting( m_pCvarHitMarkerOpacity, 1.0f, 0.0f, 1.0f );
	const float flStartScale = HitMarkerGetSetting( m_pCvarHitMarkerStartScale, 0.8f, 0.0f, 4.0f );
	const float flPeakScale = HitMarkerGetSetting( m_pCvarHitMarkerPeakScale, 1.0f, 0.0f, 4.0f );
	const float flEndScale = HitMarkerGetSetting( m_pCvarHitMarkerEndScale, 0.7f, 0.0f, 4.0f );
	const float flPopTime = HitMarkerGetSetting( m_pCvarHitMarkerPopTime, 0.05f, 0.0f, 2.0f );
	const float flFadeInTime = HitMarkerGetSetting( m_pCvarHitMarkerFadeInTime, 0.025f, 0.0f, 2.0f );
	const float flFadeOutTime = HitMarkerGetSetting( m_pCvarHitMarkerFadeOutTime, 0.28f, 0.0f, 2.0f );
	const float flAnimationTime = flPopTime + flFadeOutTime;
	m_flHitMarkerAlpha = HitMarkerGetAlpha( flHitMarkerAge, flFadeInTime, flPopTime, flFadeOutTime ) * flOpacity;

	if( flHitMarkerAge >= flAnimationTime || flHitMarkerAge < 0.0f )
		m_flHitMarkerTime = -1.0f;

	if( m_pCvarHitMarker->value && m_flHitMarkerAlpha > 0.01f )
	{
		int alpha = (int)( m_flHitMarkerAlpha * 255 );
		if( alpha <= 0 ) return 1;

		const int centerX = ScreenWidth / 2;
		const int centerY = ScreenHeight / 2;
		const float flMarkerScale = HitMarkerGetScale( flHitMarkerAge, flPopTime, flFadeOutTime, flStartScale, flPeakScale, flEndScale );
		const int width = Q_max( 1, (int)( flMarkerLength * flMarkerScale + 0.5f ) );
		const int height = width;
		const int offset = Q_max( 0, (int)( flBaseGap * flMarkerScale + 0.5f ) );
		const int marker = m_HUD_hitmarker;
		const int r = HitMarkerGetColor(
			bHeadshot ? m_pCvarHitMarkerHeadRed : m_pCvarHitMarkerBodyRed,
			bHeadshot ? 255 : 246 );
		const int g = HitMarkerGetColor(
			bHeadshot ? m_pCvarHitMarkerHeadGreen : m_pCvarHitMarkerBodyGreen,
			bHeadshot ? 153 : 0 );
		const int b = HitMarkerGetColor(
			bHeadshot ? m_pCvarHitMarkerHeadBlue : m_pCvarHitMarkerBodyBlue, 0 );

		if( marker >= 0 )
		{
			DrawSpriteTransformed( marker, centerX + offset, centerY - offset - height, width, height, HUDSPR_ROT_0, r, g, b, alpha );
			DrawSpriteTransformed( marker, centerX + offset, centerY + offset, width, height, HUDSPR_ROT_90, r, g, b, alpha );
			DrawSpriteTransformed( marker, centerX - offset - width, centerY + offset, width, height, HUDSPR_ROT_180, r, g, b, alpha );
			DrawSpriteTransformed( marker, centerX - offset - width, centerY - offset - height, width, height, HUDSPR_ROT_270, r, g, b, alpha );
		}
	}

	if( g_flSniperAdsBlend > 0.0f )
	{
		int alpha = (int)( g_flSniperAdsBlend * 255.0f );
		if( alpha > 0 )
		{
			int cx = ScreenWidth / 2;
			int cy = ScreenHeight / 2;
			int radius = (int)( ScreenHeight * 0.45f ); // 90% of screen height diameter
			int topY = cy - radius;
			int bottomY = cy + radius;

			// Top and bottom solid bars
			if( topY > 0 )
				gEngfuncs.pfnFillRGBABlend( 0, 0, ScreenWidth, topY, 0, 0, 0, alpha );
			if( bottomY < ScreenHeight )
				gEngfuncs.pfnFillRGBABlend( 0, bottomY, ScreenWidth, ScreenHeight - bottomY, 0, 0, 0, alpha );

			// Middle area - left and right sides
			int step = ( ScreenHeight >= 1080 ) ? 4 : ( ScreenHeight >= 720 ? 2 : 1 );
			float r2 = (float)( radius * radius );

			for( int y = topY; y < bottomY; y += step )
			{
				int h = Q_min( step, bottomY - y );
				int dy = y + h / 2 - cy;
				float dy2 = (float)( dy * dy );
				float val = r2 - dy2;
				int dx = val > 0.0f ? (int)sqrtf( val ) : 0;

				int leftWidth = cx - dx;
				if( leftWidth > 0 )
					gEngfuncs.pfnFillRGBABlend( 0, y, leftWidth, h, 0, 0, 0, alpha );
				
				int rightX = cx + dx;
				if( rightX < ScreenWidth )
					gEngfuncs.pfnFillRGBABlend( rightX, y, ScreenWidth - rightX, h, 0, 0, 0, alpha );
			}
		}
	}

	gHUD.m_Ammo.DrawCrosshairOverlay();
	m_ScreenOverlays.DrawTopmost( flTime );
	PlayPendingKillEffectSound( flTime );
	DrawKillEffectVignette( flTime );
	if( !m_fPlayerDead && !intermission && g_iUser1 == OBS_NONE && g_flScopeEntryFade > 0.0f )
		gEngfuncs.pfnFillRGBABlend( 0, 0, ScreenWidth, ScreenHeight, 0, 0, 0,
			(int)(255.0f * g_flScopeEntryFade) );

	return 1;
}

void ScaleColors( int &r, int &g, int &b, int a )
{
	float x = (float)a / 255;
	r = (int)( r * x );
	g = (int)( g * x );
	b = (int)( b * x );
}

const unsigned char colors[8][3] =
{
{127, 127, 127}, // additive cannot be black
{255,   0,   0},
{  0, 255,   0},
{255, 255,   0},
{  0,   0, 255},
{  0, 255, 255},
{255,   0, 255},
{240, 180,  24}
};

int CHud::DrawHudString( int xpos, int ypos, int iMaxX, const char *szIt, int r, int g, int b )
{
	if( HudTextAvailable( HUD_TEXT_STYLE_MEDIUM ))
		return HudTextDrawString( HUD_TEXT_STYLE_MEDIUM, xpos, ypos, iMaxX, szIt, r, g, b );

	if( hud_textmode->value == 2 )
	{
		gEngfuncs.pfnDrawSetTextColor( r / 255.0, g / 255.0, b / 255.0 );
		return gEngfuncs.pfnDrawConsoleString( xpos, ypos, (char*) szIt );
	}

	// xash3d: reset unicode state
	TextMessageDrawChar( 0, 0, 0, 0, 0, 0 );

	// draw the string until we hit the null character or a newline character
	for( ; *szIt != 0 && *szIt != '\n'; szIt++ )
	{
		int w = gHUD.m_scrinfo.charWidths['M'];
		if( xpos + w  > iMaxX )
			return xpos;
		if( ( *szIt == '^' ) && ( *( szIt + 1 ) >= '0') && ( *( szIt + 1 ) <= '7') )
		{
			szIt++;
			r = colors[*szIt - '0'][0];
			g = colors[*szIt - '0'][1];
			b = colors[*szIt - '0'][2];
			if( !*(++szIt) )
				return xpos;
		}
		int c = (unsigned int)(unsigned char)*szIt;

		xpos += TextMessageDrawChar( xpos, ypos, c, r, g, b );
	}

	return xpos;
}

int DrawUtfString( int xpos, int ypos, int iMaxX, const char *szIt, int r, int g, int b )
{
	if( HudTextAvailable( HUD_TEXT_STYLE_MEDIUM ))
		return HudTextDrawString( HUD_TEXT_STYLE_MEDIUM, xpos, ypos, iMaxX, szIt, r, g, b );

	if (IsXashFWGS())
	{
		// xash3d: reset unicode state
		gEngfuncs.pfnVGUI2DrawCharacterAdditive( 0, 0, 0, 0, 0, 0, 0 );

		// draw the string until we hit the null character or a newline character
		for( ; *szIt != 0 && *szIt != '\n'; szIt++ )
		{
			int w = gHUD.m_scrinfo.charWidths['M'];
			if( xpos + w  > iMaxX )
				return xpos;
			if( ( *szIt == '^' ) && ( *( szIt + 1 ) >= '0') && ( *( szIt + 1 ) <= '7') )
			{
				szIt++;
				r = colors[*szIt - '0'][0];
				g = colors[*szIt - '0'][1];
				b = colors[*szIt - '0'][2];
				if( !*(++szIt) )
					return xpos;
			}
			int c = (unsigned int)(unsigned char)*szIt;
			xpos += gEngfuncs.pfnVGUI2DrawCharacterAdditive( xpos, ypos, c, r, g, b, 0 );
		}
		return xpos;
	}
	else
	{
		return gHUD.DrawHudString(xpos, ypos, iMaxX, szIt, r, g, b);
	}
}

int CHud::DrawHudStringLen( const char *szIt )
{
	if( HudTextAvailable( HUD_TEXT_STYLE_MEDIUM ))
		return HudTextMeasureString( HUD_TEXT_STYLE_MEDIUM, szIt );

	int l = 0;
	for( ; *szIt != 0 && *szIt != '\n'; szIt++ )
	{
		l += gHUD.m_scrinfo.charWidths[(unsigned char)*szIt];
	}
	return l;
}

int CHud::DrawHudNumberString( int xpos, int ypos, int iMinX, int iNumber, int r, int g, int b )
{
	char szString[32];
	sprintf( szString, "%d", iNumber );
	return DrawHudStringReverse( xpos, ypos, iMinX, szString, r, g, b );
}

// draws a string from right to left (right-aligned)
int CHud::DrawHudStringReverse( int xpos, int ypos, int iMinX, const char *szString, int r, int g, int b )
{
	if( HudTextAvailable( HUD_TEXT_STYLE_MEDIUM ))
		return HudTextDrawStringReverse( HUD_TEXT_STYLE_MEDIUM, xpos, ypos, iMinX, szString, r, g, b );

	// find the end of the string
	for( const char *szIt = szString; *szIt != 0; szIt++ )
		xpos -= gHUD.m_scrinfo.charWidths[(unsigned char)*szIt];
	if( xpos < iMinX )
		xpos = iMinX;
	DrawHudString( xpos, ypos, gHUD.m_scrinfo.iWidth, szString, r, g, b );
	return xpos;
}

int CHud::DrawHudNumber( int x, int y, int iFlags, int iNumber, int r, int g, int b )
{
	int iWidth = GetSpriteRect( m_HUD_number_0 ).right - GetSpriteRect( m_HUD_number_0 ).left;
	int k;
	
	if( iNumber > 0 )
	{
		// SPR_Draw 100's
		if( iNumber >= 100 )
		{
			k = iNumber / 100;
			SPR_Set( GetSprite( m_HUD_number_0 + k ), r, g, b );
			SPR_DrawAdditive( 0, x, y, &GetSpriteRect( m_HUD_number_0 + k ) );
			x += iWidth;
		}
		else if( iFlags & ( DHN_3DIGITS ) )
		{
			//SPR_DrawAdditive( 0, x, y, &rc );
			x += iWidth;
		}

		// SPR_Draw 10's
		if( iNumber >= 10 )
		{
			k = ( iNumber % 100 ) / 10;
			SPR_Set( GetSprite( m_HUD_number_0 + k ), r, g, b );
			SPR_DrawAdditive( 0, x, y, &GetSpriteRect( m_HUD_number_0 + k ) );
			x += iWidth;
		}
		else if( iFlags & ( DHN_3DIGITS | DHN_2DIGITS ) )
		{
			//SPR_DrawAdditive( 0, x, y, &rc );
			x += iWidth;
		}

		// SPR_Draw ones
		k = iNumber % 10;
		SPR_Set( GetSprite( m_HUD_number_0 + k ), r, g, b );
		SPR_DrawAdditive( 0,  x, y, &GetSpriteRect( m_HUD_number_0 + k ) );
		x += iWidth;
	}
	else if( iFlags & DHN_DRAWZERO )
	{
		SPR_Set( GetSprite( m_HUD_number_0 ), r, g, b );

		// SPR_Draw 100's
		if( iFlags & ( DHN_3DIGITS ) )
		{
			//SPR_DrawAdditive( 0, x, y, &rc );
			x += iWidth;
		}

		if( iFlags & ( DHN_3DIGITS | DHN_2DIGITS ) )
		{
			//SPR_DrawAdditive( 0, x, y, &rc );
			x += iWidth;
		}

		// SPR_Draw ones
		SPR_DrawAdditive( 0,  x, y, &GetSpriteRect( m_HUD_number_0 ) );
		x += iWidth;
	}

	return x;
}

int CHud::GetNumWidth( int iNumber, int iFlags )
{
	if( iFlags & ( DHN_3DIGITS ) )
		return 3;

	if( iFlags & ( DHN_2DIGITS ) )
		return 2;

	if( iNumber <= 0 )
	{
		if( iFlags & ( DHN_DRAWZERO ) )
			return 1;
		else
			return 0;
	}

	if( iNumber < 10 )
		return 1;

	if( iNumber < 100 )
		return 2;

	return 3;
}	

int CHud::GetSpriteLogicalWidth( int index ) const
{
	if( index < 0 || index >= m_iSpriteCount || !m_rgrcLogicalRects )
	{
		return 0;
	}

	return m_rgrcLogicalRects[index].right - m_rgrcLogicalRects[index].left;
}

int CHud::GetSpriteLogicalHeight( int index ) const
{
	if( index < 0 || index >= m_iSpriteCount || !m_rgrcLogicalRects )
	{
		return 0;
	}

	return m_rgrcLogicalRects[index].bottom - m_rgrcLogicalRects[index].top;
}

bool CHud::GetSpritePreserveColor( int index ) const
{
	if( index < 0 || index >= m_iSpriteCount || !m_rgiSpritePreserveColor )
	{
		return false;
	}

	return m_rgiSpritePreserveColor[index] != 0;
}

void CHud::DrawSprite( int index, int x, int y, int r, int g, int b, int a )
{
	if( index < 0 || index >= m_iSpriteCount )
	{
		return;
	}

	const wrect_t& rect = GetSpriteRect( index );
	const int width = rect.right - rect.left;
	const int height = rect.bottom - rect.top;
	DrawSpriteScaled( index, x, y, width, height, r, g, b, a );
}

void CHud::DrawSpriteScaled( int index, int x, int y, int width, int height, int r, int g, int b, int a )
{
	DrawSpriteTransformed( index, x, y, width, height, HUDSPR_ROT_0, r, g, b, a );
}

void CHud::DrawSpriteTransformed( int index, int x, int y, int width, int height, int flags, int r, int g, int b, int a )
{
	if( index < 0 || index >= m_iSpriteCount )
	{
		return;
	}

	const int sourceWidth = GetSpriteRect( index ).right - GetSpriteRect( index ).left;
	const int sourceHeight = GetSpriteRect( index ).bottom - GetSpriteRect( index ).top;

	if( width <= 0 )
	{
		width = GetSpriteLogicalWidth( index );
	}

	if( height <= 0 )
	{
		height = GetSpriteLogicalHeight( index );
	}

	if( width <= 0 || height <= 0 )
	{
		return;
	}

	if( GetSpritePreserveColor( index ) )
	{
		r = g = b = 255;
	}

	SPR_DrawTrans( GetSprite( index ), 0, x, y, width, height, &GetSpriteRect( index ), flags, r, g, b, a );
	HUD_ResetRenderState();
}

void CHud::DrawDarkRectangle( int x, int y, int wide, int tall )
{
	//gEngfuncs.pTriAPI->RenderMode( kRenderTransTexture );
	gEngfuncs.pfnFillRGBABlend( x, y, wide, tall, 0, 0, 0, 255 * 0.6 );
	FillRGBA( x + 1, y, wide - 1, 1, 255, 140, 0, 255 );
	FillRGBA( x, y, 1, tall - 1, 255, 140, 0, 255 );
	FillRGBA( x + wide - 1, y + 1, 1, tall - 1, 255, 140, 0, 255 );
	FillRGBA( x, y + tall - 1, wide - 1, 1, 255, 140, 0, 255 );
}
