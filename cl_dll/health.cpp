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
// Health.cpp
//
// implementation of CHudHealth class
//

#include <stdio.h>
#include <stdlib.h>
#include <cmath>

#include "hud.h"
#include "ammohistory.h"
#include "cl_util.h"
#include "parsemsg.h"
#include <string.h>

#include "mobility_int.h"

DECLARE_MESSAGE( m_Health, Health )
DECLARE_MESSAGE( m_Health, Damage )

#define PAIN_NAME "sprites/%d_pain.spr"
#define DAMAGE_NAME "sprites/%d_dmg.spr"
#define HEALTH_DEVICE_OFFSET_X 0
#define HEALTH_DEVICE_OFFSET_Y 0
#define HEALTH_DEVICE_WIDTH 148
#define HEALTH_DEVICE_HEIGHT 111
#define HEALTH_DEVICE_BACKGROUND_ALPHA 255
#define HEALTH_HEARTRATE_ALPHA 255
#define HEALTH_HEARTRATE_EFFECT_START_X 5
#define HEALTH_HEARTRATE_EFFECT_END_X 110
#define HEALTH_HEARTRATE_EFFECT_Y 22
#define HEALTH_HEARTRATE_EFFECT_WIDTH 31
#define HEALTH_HEARTRATE_EFFECT_HEIGHT 37
#define HEALTH_HEARTRATE_EFFECT_ALPHA 255
#define HEALTH_HEARTRATE_EFFECT_PERIOD 1.75f
#define HEALTH_HEARTRATE_EFFECT_RESET_WAIT 1.0f
#define HEALTH_FLASHLIGHT_X -2
#define HEALTH_FLASHLIGHT_Y 0
#define HEALTH_FLASHLIGHT_WIDTH 0
#define HEALTH_FLASHLIGHT_HEIGHT 0
#define HEALTH_FLASHLIGHT_ALPHA 96
#define HEALTH_DIGIT_100_X 79
#define HEALTH_DIGIT_100_Y 61
#define HEALTH_DIGIT_100_WIDTH 13
#define HEALTH_DIGIT_100_HEIGHT 22
#define HEALTH_DIGIT_100_ALPHA 96
#define HEALTH_DIGIT_10_X 94
#define HEALTH_DIGIT_10_Y 61
#define HEALTH_DIGIT_10_WIDTH 13
#define HEALTH_DIGIT_10_HEIGHT 22
#define HEALTH_DIGIT_10_ALPHA 96
#define HEALTH_DIGIT_1_X 108
#define HEALTH_DIGIT_1_Y 61
#define HEALTH_DIGIT_1_WIDTH 13
#define HEALTH_DIGIT_1_HEIGHT 22
#define HEALTH_DIGIT_1_ALPHA 96
#define HEALTH_VALUE_ANIMATION_TIME 1.0f
#define HEALTHKIT_AMMO_DIGIT_X 62
#define HEALTHKIT_AMMO_DIGIT_Y 61
#define HEALTHKIT_AMMO_DIGIT_WIDTH 13
#define HEALTHKIT_AMMO_DIGIT_HEIGHT 22
#define HEALTHKIT_AMMO_DIGIT_ALPHA 96
#define DAMAGE_WIDGET_SCALE_DEFAULT "1.0"
#define DAMAGE_WIDGET_X_DEFAULT "156"
#define DAMAGE_WIDGET_Y_DEFAULT "8"
#define DAMAGE_ICON_LOGICAL_SIZE 64
#define DAMAGE_ICON_GAP 4
#define DAMAGE_ICON_PULSE_SPEED 6.0f
#define DAMAGE_ICON_MIN_OPACITY 0.4f

#ifndef WEAPON_SYRINGE
#define WEAPON_SYRINGE 23
#endif

namespace
{
int GetHudSpriteWidth( int spriteIndex )
{
	int width = gHUD.GetSpriteLogicalWidth( spriteIndex );
	if( width <= 0 )
	{
		const wrect_t& rect = gHUD.GetSpriteRect( spriteIndex );
		width = rect.right - rect.left;
	}

	return width;
}

int GetHudSpriteHeight( int spriteIndex )
{
	int height = gHUD.GetSpriteLogicalHeight( spriteIndex );
	if( height <= 0 )
	{
		const wrect_t& rect = gHUD.GetSpriteRect( spriteIndex );
		height = rect.bottom - rect.top;
	}

	return height;
}

void GetHeartrateColor( int health, int& r, int& g, int& b )
{
	if( health < 0 )
	{
		health = 0;
	}

	if( health > 100 )
	{
		health = 100;
	}

	if( health >= 50 )
	{
		const int t = 100 - health;
		r = ( 255 * t ) / 50;
		g = 255;
		b = 0;
	}
	else
	{
		const int t = 50 - health;
		r = 255;
		g = 255 - ( 255 * t ) / 50;
		b = 0;
	}
}

float GetHealthUrgency( int health )
{
	if( health < 0 )
	{
		health = 0;
	}

	if( health > 100 )
	{
		health = 100;
	}

	return (float)( 100 - health ) / 100.0f;
}

int GetHeartrateEffectX( float time, int health )
{
	if( HEALTH_HEARTRATE_EFFECT_PERIOD <= 0.0f )
	{
		return HEALTH_HEARTRATE_EFFECT_START_X;
	}

	const float urgency = GetHealthUrgency( health );
	const float speedScale = 1.0f + urgency * 2.0f;
	const float slidePeriod = HEALTH_HEARTRATE_EFFECT_PERIOD / speedScale;
	const float resetWait = Q_max( HEALTH_HEARTRATE_EFFECT_RESET_WAIT, 0.0f ) / speedScale;
	const float totalPeriod = slidePeriod + resetWait;
	const float cycle = time / totalPeriod;
	const float cycleTime = ( cycle - floorf( cycle ) ) * totalPeriod;
	if( cycleTime >= slidePeriod )
	{
		return HEALTH_HEARTRATE_EFFECT_END_X;
	}

	const float phase = cycleTime / slidePeriod;
	const float x = (float)HEALTH_HEARTRATE_EFFECT_START_X + (float)( HEALTH_HEARTRATE_EFFECT_END_X - HEALTH_HEARTRATE_EFFECT_START_X ) * phase;
	return (int)( x + 0.5f );
}

int RoundedHealth( float health )
{
	if( health < 0.0f )
	{
		health = 0.0f;
	}

	return (int)( health + 0.5f );
}

void DrawHudSpriteTinted( int spriteIndex, int x, int y, int width, int height, int r, int g, int b, int alpha )
{
	if( spriteIndex < 0 || width <= 0 || height <= 0 || alpha <= 0 )
	{
		return;
	}

	SPR_DrawTrans( gHUD.GetSprite( spriteIndex ), 0, x, y, width, height, &gHUD.GetSpriteRect( spriteIndex ), HUDSPR_ROT_0, r, g, b, alpha );
	HUD_ResetRenderState();
}

void DrawHealthDigitSlot( int widgetX, int widgetY, int digit, int slotX, int slotY, int slotWidth, int slotHeight, int alpha )
{
	if( digit < 0 || digit > 9 || slotWidth <= 0 || slotHeight <= 0 || alpha <= 0 )
	{
		return;
	}

	gHUD.DrawSpriteScaled( gHUD.m_HUD_number_0 + digit, widgetX + slotX, widgetY + slotY, slotWidth, slotHeight, 255, 255, 255, alpha );
}

void DrawHealthDigits( int widgetX, int widgetY, int health )
{
	if( health < 0 )
	{
		health = 0;
	}

	if( health > 999 )
	{
		health = 999;
	}

	if( health >= 100 )
	{
		DrawHealthDigitSlot( widgetX, widgetY, ( health / 100 ) % 10, HEALTH_DIGIT_100_X, HEALTH_DIGIT_100_Y, HEALTH_DIGIT_100_WIDTH, HEALTH_DIGIT_100_HEIGHT, HEALTH_DIGIT_100_ALPHA );
	}

	DrawHealthDigitSlot( widgetX, widgetY, ( health / 10 ) % 10, HEALTH_DIGIT_10_X, HEALTH_DIGIT_10_Y, HEALTH_DIGIT_10_WIDTH, HEALTH_DIGIT_10_HEIGHT, HEALTH_DIGIT_10_ALPHA );
	DrawHealthDigitSlot( widgetX, widgetY, health % 10, HEALTH_DIGIT_1_X, HEALTH_DIGIT_1_Y, HEALTH_DIGIT_1_WIDTH, HEALTH_DIGIT_1_HEIGHT, HEALTH_DIGIT_1_ALPHA );
}

int GetSyringeAmmoCount()
{
	WEAPON *pSyringe = gWR.GetWeapon( WEAPON_SYRINGE );
	if( !pSyringe || pSyringe->iId != WEAPON_SYRINGE || pSyringe->iAmmoType <= 0 || pSyringe->iAmmoType >= MAX_AMMO_TYPES )
	{
		return 0;
	}

	return gWR.CountAmmo( pSyringe->iAmmoType );
}

void DrawHealthkitAmmoDigit( int widgetX, int widgetY, int ammo )
{
	if( ammo <= 0 )
	{
		return;
	}

	if( ammo > 9 )
	{
		ammo = 9;
	}

	DrawHealthDigitSlot(
		widgetX,
		widgetY,
		ammo,
		HEALTHKIT_AMMO_DIGIT_X,
		HEALTHKIT_AMMO_DIGIT_Y,
		HEALTHKIT_AMMO_DIGIT_WIDTH,
		HEALTHKIT_AMMO_DIGIT_HEIGHT,
		HEALTHKIT_AMMO_DIGIT_ALPHA );
}
}

int giDmgFlags[NUM_DMG_TYPES] =
{
	DMG_POISON,
	DMG_ACID,
	DMG_FREEZE|DMG_SLOWFREEZE,
	DMG_DROWN,
	DMG_BURN|DMG_SLOWBURN,
	DMG_NERVEGAS, 
	DMG_RADIATION,
	DMG_SHOCK,
	DMG_CALTROP,
	DMG_TRANQ,
	DMG_CONCUSS,
	DMG_HALLUC
};

const char *giDmgSpriteNames[NUM_DMG_TYPES] =
{
	"dmg_poison",
	"dmg_chem",
	"dmg_cold",
	"dmg_drown",
	"dmg_heat",
	"dmg_gas",
	"dmg_rad",
	"dmg_shock",
	"dmg_caltrop",
	"dmg_tranq",
	"dmg_concuss",
	"dmg_halluc"
};

int CHudHealth::Init( void )
{
	HOOK_MESSAGE( Health );
	HOOK_MESSAGE( Damage );
	m_iHealth = 100;
	m_flDisplayedHealthStart = (float)m_iHealth;
	m_flDisplayedHealthTarget = (float)m_iHealth;
	m_flDisplayedHealthStartTime = 0.0f;
	m_bHealthInitialized = false;
	m_fFade = 0;
	m_iFlags = 0;
	m_bitsDamage = 0;
	m_fAttackFront = m_fAttackRear = m_fAttackRight = m_fAttackLeft = 0;
	for( int i = 0; i < NUM_DMG_TYPES; ++i )
	{
		m_HUD_damageIcons[i] = -1;
	}

	memset( m_dmg, 0, sizeof(DAMAGE_IMAGE) * NUM_DMG_TYPES );

	CVAR_CREATE( "hud_dmg_environmental_scale", DAMAGE_WIDGET_SCALE_DEFAULT, FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_dmg_environmental_x", DAMAGE_WIDGET_X_DEFAULT, FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_dmg_environmental_y", DAMAGE_WIDGET_Y_DEFAULT, FCVAR_ARCHIVE );

	gHUD.AddHudElem( this );
	return 1;
}

void CHudHealth::SetDisplayedHealth( int health, float flTime )
{
	m_flDisplayedHealthStart = (float)health;
	m_flDisplayedHealthTarget = (float)health;
	m_flDisplayedHealthStartTime = flTime;
	m_bHealthInitialized = true;
}

float CHudHealth::GetDisplayedHealth( float flTime ) const
{
	if( HEALTH_VALUE_ANIMATION_TIME <= 0.0f )
	{
		return m_flDisplayedHealthTarget;
	}

	const float flElapsed = flTime - m_flDisplayedHealthStartTime;
	if( flElapsed <= 0.0f )
	{
		return m_flDisplayedHealthStart;
	}

	if( flElapsed >= HEALTH_VALUE_ANIMATION_TIME )
	{
		return m_flDisplayedHealthTarget;
	}

	const float flFraction = flElapsed / HEALTH_VALUE_ANIMATION_TIME;
	return m_flDisplayedHealthStart + ( m_flDisplayedHealthTarget - m_flDisplayedHealthStart ) * flFraction;
}

bool CHudHealth::IsHealthAnimating( float flTime ) const
{
	if( HEALTH_VALUE_ANIMATION_TIME <= 0.0f || m_flDisplayedHealthStart == m_flDisplayedHealthTarget )
	{
		return false;
	}

	const float flElapsed = flTime - m_flDisplayedHealthStartTime;
	return flElapsed >= 0.0f && flElapsed < HEALTH_VALUE_ANIMATION_TIME;
}

void CHudHealth::StartHealthAnimation( int health, float flTime )
{
	if( !m_bHealthInitialized )
	{
		SetDisplayedHealth( health, flTime );
		return;
	}

	m_flDisplayedHealthStart = GetDisplayedHealth( flTime );
	m_flDisplayedHealthTarget = (float)health;
	m_flDisplayedHealthStartTime = flTime;
}

void CHudHealth::Reset( void )
{
	// make sure the pain compass is cleared when the player respawns
	m_fAttackFront = m_fAttackRear = m_fAttackRight = m_fAttackLeft = 0;

	// force all the flashing damage icons to expire
	m_bitsDamage = 0;
	memset( m_dmg, 0, sizeof(DAMAGE_IMAGE) * NUM_DMG_TYPES );

	m_flDisplayedHealthStart = (float)m_iHealth;
	m_flDisplayedHealthTarget = (float)m_iHealth;
	m_flDisplayedHealthStartTime = gHUD.m_flTime;
	m_bHealthInitialized = false;
}

int CHudHealth::VidInit( void )
{
	m_hSprite = 0;

	for( int i = 0; i < NUM_DMG_TYPES; ++i )
	{
		m_HUD_damageIcons[i] = gHUD.GetSpriteIndex( giDmgSpriteNames[i] );
	}
	m_HUD_healthDevice = gHUD.GetSpriteIndex( "health_device_body" );
	if( m_HUD_healthDevice < 0 )
	{
		m_HUD_healthDevice = gHUD.GetSpriteIndex( "health_device" );
	}
	m_HUD_healthDeviceBackground = gHUD.GetSpriteIndex( "health_device_background" );
	m_HUD_healthDeviceHeartrate = gHUD.GetSpriteIndex( "health_device_heartrate" );
	m_HUD_healthDeviceHeartrateEffect = gHUD.GetSpriteIndex( "health_device_heartrate_effect" );
	m_HUD_healthDeviceFlashlightKnobOff = gHUD.GetSpriteIndex( "health_device_flashlight_knob_off" );
	m_HUD_healthDeviceFlashlightKnobOn = gHUD.GetSpriteIndex( "health_device_flashlight_knob_on" );
	m_HUD_healthDeviceFlashlightLight = gHUD.GetSpriteIndex( "health_device_flashlight_light" );
	m_HUD_healthkitOff = gHUD.GetSpriteIndex( "healthkit_off" );
	m_HUD_healthkitOn = gHUD.GetSpriteIndex( "healthkit_on" );

	return 1;
}

int CHudHealth::MsgFunc_Health( const char *pszName, int iSize, void *pbuf )
{
	// TODO: update local health data
	BEGIN_READ( pbuf, iSize );
	int x = READ_BYTE();

	m_iFlags |= HUD_ACTIVE;

	// Only update the fade if we've changed health
	if( x != m_iHealth )
	{
		StartHealthAnimation( x, gHUD.m_flTime );
		m_fFade = FADE_TIME;
		m_iHealth = x;
	}
	else if( !m_bHealthInitialized )
	{
		SetDisplayedHealth( x, gHUD.m_flTime );
	}

	return 1;
}

int CHudHealth::MsgFunc_Damage( const char *pszName, int iSize, void *pbuf )
{
	BEGIN_READ( pbuf, iSize );

	int armor = READ_BYTE();	// armor
	int damageTaken = READ_BYTE();	// health
	long bitsDamage = READ_LONG(); // damage bits

	vec3_t vecFrom;

	for( int i = 0; i < 3; i++ )
		vecFrom[i] = READ_COORD();

	UpdateTiles( gHUD.m_flTime, bitsDamage );

	// Actually took damage?
	if( damageTaken > 0 || armor > 0 )
	{
		CalcDamageDirection( vecFrom );

                if( gMobileEngfuncs && damageTaken > 0 )
                {
			float time = damageTaken * 4.0f;

			if( time > 200.0f )
				time = 200.0f;
			gMobileEngfuncs->pfnVibrate( time, 0 );
                }
	}

	return 1;
}

// Returns back a color from the
// Green <-> Yellow <-> Red ramp
void CHudHealth::GetPainColor( int &r, int &g, int &b )
{
#if 0
	int iHealth = m_iHealth;

	if( iHealth > 25 )
		iHealth -= 25;
	else if( iHealth < 0 )
		iHealth = 0;

	g = iHealth * 255 / 100;
	r = 255 - g;
	b = 0;
#else
	if( m_iHealth > 25 )
	{
		if( gHUD.m_iHideHUDDisplay & HIDEHUD_NOHEV )
		{
			UnpackRGB( r, g, b, RGB_REDISH );
		}
		else
		{
			UnpackRGB( r, g, b, RGB_YELLOWISH );
		}
	}
	else
	{
		r = 250;
		g = 0;
		b = 0;
	}
#endif
}

int CHudHealth::Draw( float flTime )
{
	int r, g, b;
	int a = 0, x, y;

	if( ( gHUD.m_iHideHUDDisplay & HIDEHUD_HEALTH ) || gEngfuncs.IsSpectateOnly() )
		return 1;

	if( !m_hSprite )
		m_hSprite = LoadSprite( PAIN_NAME );

	// Has health changed? Flash the health #
	if( m_fFade )
	{
		m_fFade -= ( (float)gHUD.m_flTimeDelta * 20.0f );
		if( m_fFade <= 0 )
		{
			a = MIN_ALPHA;
			m_fFade = 0;
		}

		// Fade the health number back to dim
		a = MIN_ALPHA + ( m_fFade / FADE_TIME ) * 128;
	}
	else
		a = MIN_ALPHA;

	// If health is getting low, make it bright red
	if( m_iHealth <= 15 )
		a = 255;

	GetPainColor( r, g, b );
	ScaleColors( r, g, b, a );

	// Only draw health if we have the suit.
	if( gHUD.m_iWeaponBits & ( 1 << ( WEAPON_SUIT ) ) )
	{
		const int HealthDeviceWidth = GetHudSpriteWidth( m_HUD_healthDevice );
		const int HealthDeviceHeight = GetHudSpriteHeight( m_HUD_healthDevice );

		const int WidgetWidth = HEALTH_DEVICE_WIDTH > 0 ? HEALTH_DEVICE_WIDTH : HealthDeviceWidth;
		const int WidgetHeight = HEALTH_DEVICE_HEIGHT > 0 ? HEALTH_DEVICE_HEIGHT : HealthDeviceHeight;

		x = HEALTH_DEVICE_OFFSET_X;
		y = ScreenHeight - WidgetHeight - HEALTH_DEVICE_OFFSET_Y;

		const float flDisplayHealth = GetDisplayedHealth( flTime );
		const int iDisplayHealth = RoundedHealth( flDisplayHealth );

		int heartrateR, heartrateG, heartrateB;
		GetHeartrateColor( iDisplayHealth, heartrateR, heartrateG, heartrateB );

		DrawHudSpriteTinted( m_HUD_healthDeviceBackground, x, y, WidgetWidth, WidgetHeight, heartrateR, heartrateG, heartrateB, HEALTH_DEVICE_BACKGROUND_ALPHA );

		if( !IsHealthAnimating( flTime ) )
		{
			float flHeartrateEffectTime = flTime;
			if( m_flDisplayedHealthStart != m_flDisplayedHealthTarget )
			{
				flHeartrateEffectTime = Q_max( 0.0f, flTime - ( m_flDisplayedHealthStartTime + HEALTH_VALUE_ANIMATION_TIME ) );
			}

			DrawHudSpriteTinted(
				m_HUD_healthDeviceHeartrateEffect,
				x + GetHeartrateEffectX( flHeartrateEffectTime, iDisplayHealth ),
				y + HEALTH_HEARTRATE_EFFECT_Y,
				HEALTH_HEARTRATE_EFFECT_WIDTH,
				HEALTH_HEARTRATE_EFFECT_HEIGHT,
				heartrateR,
				heartrateG,
				heartrateB,
				HEALTH_HEARTRATE_EFFECT_ALPHA );
		}

		gHUD.DrawSpriteScaled( m_HUD_healthDevice, x, y, WidgetWidth, WidgetHeight, 255, 255, 255 );
		DrawHudSpriteTinted( m_HUD_healthDeviceHeartrate, x, y, WidgetWidth, WidgetHeight, heartrateR, heartrateG, heartrateB, HEALTH_HEARTRATE_ALPHA );

		const int FlashlightWidth = HEALTH_FLASHLIGHT_WIDTH > 0 ? HEALTH_FLASHLIGHT_WIDTH : WidgetWidth;
		const int FlashlightHeight = HEALTH_FLASHLIGHT_HEIGHT > 0 ? HEALTH_FLASHLIGHT_HEIGHT : WidgetHeight;
		const bool bFlashlightOn = gHUD.m_Flash.IsOn();
		gHUD.DrawSpriteScaled( bFlashlightOn ? m_HUD_healthDeviceFlashlightKnobOn : m_HUD_healthDeviceFlashlightKnobOff, x + HEALTH_FLASHLIGHT_X, y + HEALTH_FLASHLIGHT_Y, FlashlightWidth, FlashlightHeight, 255, 255, 255 );
		if( bFlashlightOn )
		{
			gHUD.DrawSpriteScaled( m_HUD_healthDeviceFlashlightLight, x + HEALTH_FLASHLIGHT_X, y + HEALTH_FLASHLIGHT_Y, FlashlightWidth, FlashlightHeight, 255, 255, 255, HEALTH_FLASHLIGHT_ALPHA );
		}

		DrawHealthDigits( x, y, iDisplayHealth );

		if( gHUD.m_iWeaponBits & ( 1 << WEAPON_SYRINGE ) )
		{
			const int iSyringeAmmo = GetSyringeAmmoCount();
			gHUD.DrawSpriteScaled( iSyringeAmmo > 0 ? m_HUD_healthkitOn : m_HUD_healthkitOff, x, y, WidgetWidth, WidgetHeight, 255, 255, 255 );
			DrawHealthkitAmmoDigit( x, y, iSyringeAmmo );
		}
	}

	DrawDamage( flTime );
	return DrawPain( flTime );
}

void CHudHealth::CalcDamageDirection( vec3_t vecFrom )
{
	vec3_t forward, right, up;
	float side, front;
	vec3_t vecOrigin, vecAngles;

	if( !vecFrom[0] && !vecFrom[1] && !vecFrom[2] )
	{
		m_fAttackFront = m_fAttackRear = m_fAttackRight = m_fAttackLeft = 0;
		return;
	}

	memcpy( vecOrigin, gHUD.m_vecOrigin, sizeof(vec3_t) );
	memcpy( vecAngles, gHUD.m_vecAngles, sizeof(vec3_t) );

	VectorSubtract( vecFrom, vecOrigin, vecFrom );

	float flDistToTarget = vecFrom.Length();

	vecFrom = vecFrom.Normalize();
	AngleVectors( vecAngles, forward, right, up );

	front = DotProduct( vecFrom, right );
	side = DotProduct( vecFrom, forward );

	if( flDistToTarget <= 50 )
	{
		m_fAttackFront = m_fAttackRear = m_fAttackRight = m_fAttackLeft = 1;
	}
	else 
	{
		if( side > 0.0f )
		{
			if( side > 0.3f )
				m_fAttackFront = Q_max( m_fAttackFront, side );
		}
		else
		{
			float f = fabs( side );
			if( f > 0.3f )
				m_fAttackRear = Q_max( m_fAttackRear, f );
		}

		if( front > 0.0f )
		{
			if( front > 0.3f )
				m_fAttackRight = Q_max( m_fAttackRight, front );
		}
		else
		{
			float f = fabs( front );
			if( f > 0.3f )
				m_fAttackLeft = Q_max( m_fAttackLeft, f );
		}
	}
}

int CHudHealth::DrawPain( float flTime )
{
	if( !( m_fAttackFront || m_fAttackRear || m_fAttackLeft || m_fAttackRight) )
		return 1;

	int r, g, b;
	int x, y, a, shade;

	// TODO:  get the shift value of the health
	a = 255;	// max brightness until then

	float fFade = gHUD.m_flTimeDelta * 2;

	// SPR_Draw top
	if( m_fAttackFront > 0.4f )
	{
		GetPainColor( r, g, b );
		shade = a * Q_max( m_fAttackFront, 0.5f );
		ScaleColors( r, g, b, shade );
		SPR_Set( m_hSprite, r, g, b );

		x = ScreenWidth / 2 - SPR_Width( m_hSprite, 0 ) / 2;
		y = ScreenHeight / 2 - SPR_Height( m_hSprite, 0 ) * 3;
		SPR_DrawAdditive( 0, x, y, NULL );
		m_fAttackFront = Q_max( 0, m_fAttackFront - fFade );
	} else
		m_fAttackFront = 0;

	if( m_fAttackRight > 0.4f )
	{
		GetPainColor( r, g, b );
		shade = a * Q_max( m_fAttackRight, 0.5f );
		ScaleColors( r, g, b, shade );
		SPR_Set( m_hSprite, r, g, b );

		x = ScreenWidth / 2 + SPR_Width( m_hSprite, 1 ) * 2;
		y = ScreenHeight / 2 - SPR_Height( m_hSprite,1 ) / 2;
		SPR_DrawAdditive( 1, x, y, NULL );
		m_fAttackRight = Q_max( 0, m_fAttackRight - fFade );
	}
	else
		m_fAttackRight = 0;

	if( m_fAttackRear > 0.4f )
	{
		GetPainColor( r, g, b );
		shade = a * Q_max( m_fAttackRear, 0.5f );
		ScaleColors( r, g, b, shade );
		SPR_Set( m_hSprite, r, g, b );

		x = ScreenWidth / 2 - SPR_Width( m_hSprite, 2 ) / 2;
		y = ScreenHeight / 2 + SPR_Height( m_hSprite, 2 ) * 2;
		SPR_DrawAdditive( 2, x, y, NULL );
		m_fAttackRear = Q_max( 0, m_fAttackRear - fFade );
	}
	else
		m_fAttackRear = 0;

	if( m_fAttackLeft > 0.4f )
	{
		GetPainColor( r, g, b );
		shade = a * Q_max( m_fAttackLeft, 0.5f );
		ScaleColors( r, g, b, shade );
		SPR_Set( m_hSprite, r, g, b );

		x = ScreenWidth / 2 - SPR_Width( m_hSprite, 3 ) * 3;
		y = ScreenHeight / 2 - SPR_Height( m_hSprite,3 ) / 2;
		SPR_DrawAdditive( 3, x, y, NULL );

		m_fAttackLeft = Q_max( 0, m_fAttackLeft - fFade );
	} else
		m_fAttackLeft = 0;

	return 1;
}

int CHudHealth::DrawDamage( float flTime )
{
	int i;
	DAMAGE_IMAGE *pdmg;

	if( !m_bitsDamage )
		return 1;

	const float flPulse = (float)fabs( sin( flTime * DAMAGE_ICON_PULSE_SPEED ) );
	const float flOpacity = DAMAGE_ICON_MIN_OPACITY + ( 1.0f - DAMAGE_ICON_MIN_OPACITY ) * flPulse;
	const int alpha = (int)( flOpacity * 255.0f + 0.5f );
	const float flScale = Q_max( 0.1f, Q_min( CVAR_GET_FLOAT( "hud_dmg_environmental_scale" ), 10.0f ) );
	const int widgetX = (int)CVAR_GET_FLOAT( "hud_dmg_environmental_x" );
	const int widgetBottomOffset = (int)CVAR_GET_FLOAT( "hud_dmg_environmental_y" );
	const int stackStride = Q_max( 1, (int)( ( DAMAGE_ICON_LOGICAL_SIZE + DAMAGE_ICON_GAP ) * flScale + 0.5f ) );

	// check for bits that should be expired
	for( i = 0; i < NUM_DMG_TYPES; i++ )
	{
		if( m_bitsDamage & giDmgFlags[i] )
		{
			pdmg = &m_dmg[i];

			const int spriteIndex = m_HUD_damageIcons[i];
			if( spriteIndex >= 0 )
			{
				const int iconWidth = Q_max( 1, (int)( GetHudSpriteWidth( spriteIndex ) * flScale + 0.5f ) );
				const int iconHeight = Q_max( 1, (int)( GetHudSpriteHeight( spriteIndex ) * flScale + 0.5f ) );
				const int iconY = ScreenHeight - widgetBottomOffset - iconHeight - pdmg->iStackPosition * stackStride;
				gHUD.DrawSpriteScaled( spriteIndex, widgetX, iconY, iconWidth, iconHeight, 255, 255, 255, alpha );
			}

			pdmg->fExpire = Q_min( flTime + DMG_IMAGE_LIFE, pdmg->fExpire );

			if( pdmg->fExpire <= flTime		// when the time has expired
				&& flPulse < 0.05f )				// and the flash is at the low point of the cycle
			{
				const int expiredPosition = pdmg->iStackPosition;
				pdmg->fExpire = 0;
				pdmg->fBaseline = 0;
				pdmg->iStackPosition = 0;

				// Move every icon above the expired one down by one slot.
				for( int j = 0; j < NUM_DMG_TYPES; j++ )
				{
					pdmg = &m_dmg[j];
					if( pdmg->fExpire > 0 && pdmg->iStackPosition > expiredPosition )
						pdmg->iStackPosition--;
				}

				m_bitsDamage &= ~giDmgFlags[i];  // clear the bits
			}
		}
	}

	return 1;
}

void CHudHealth::UpdateTiles( float flTime, long bitsDamage )
{	
	DAMAGE_IMAGE *pdmg;

	// Which types are new?
	long bitsOn = ~m_bitsDamage & bitsDamage;

	for( int i = 0; i < NUM_DMG_TYPES; i++ )
	{
		pdmg = &m_dmg[i];

		// Is this one already on?
		if( m_bitsDamage & giDmgFlags[i] )
		{
			pdmg->fExpire = flTime + DMG_IMAGE_LIFE; // extend the duration
			if( !pdmg->fBaseline )
				pdmg->fBaseline = flTime;
		}

		// Are we just turning it on?
		if( bitsOn & giDmgFlags[i] )
		{
			// Put this one at the bottom and move every active icon up one slot.
			for( int j = 0; j < NUM_DMG_TYPES; j++ )
			{
				if( j != i && m_dmg[j].fExpire > 0 )
					m_dmg[j].iStackPosition++;
			}

			pdmg = &m_dmg[i];
			pdmg->iStackPosition = 0;
			pdmg->fExpire=flTime + DMG_IMAGE_LIFE;
			pdmg->fBaseline = flTime;
		}
	}

	// damage bits are only turned on here;  they are turned off when the draw time has expired (in DrawDamage())
	m_bitsDamage |= bitsDamage;
}
