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
#include "hud_text.h"
#include "hud_v6.h"
#include "parsemsg.h"
#include <string.h>

#include "mobility_int.h"

DECLARE_MESSAGE( m_Health, Health )
DECLARE_MESSAGE( m_Health, Damage )

#define INCOMING_DAMAGE_FADE_IN_TIME 0.08f
#define INCOMING_DAMAGE_FADE_OUT_TIME 1.4f
#define INCOMING_CLAW_ALPHA 204
#define INCOMING_BULLET_ALPHA 255
#define INCOMING_DAMAGE_GENERAL_MIN_ALPHA 153
#define INCOMING_DAMAGE_GENERAL_HIGH_ALPHA 230
#define INCOMING_DAMAGE_GENERAL_MAX_ALPHA 255
#define INCOMING_DAMAGE_GENERAL_HIGH_DAMAGE 20.0f
#define INCOMING_DAMAGE_GENERAL_FULL_DAMAGE 30.0f
#define INCOMING_BULLET_SCREEN_HEIGHT_SCALE ( 400.0f / 941.0f )
#define INCOMING_BULLET_PLACEMENT_ATTEMPTS 12
#define INCOMING_BULLET_MIN_SPACING_SCALE 0.55f
#define INCOMING_BULLET_MIN_Y 0.18f
#define INCOMING_BULLET_MAX_Y 0.82f
#define INCOMING_BULLET_LEFT_MIN_X 0.10f
#define INCOMING_BULLET_LEFT_MAX_X 0.40f
#define INCOMING_BULLET_RIGHT_MIN_X 0.60f
#define INCOMING_BULLET_RIGHT_MAX_X 0.90f

#ifndef WEAPON_SYRINGE
#define WEAPON_SYRINGE 23
#endif
#ifndef WEAPON_HANDGRENADE
#define WEAPON_HANDGRENADE 12
#endif

extern int giDmgFlags[NUM_DMG_TYPES];

namespace
{
int GetSyringeAmmoCount()
{
	WEAPON *pSyringe = gWR.GetWeapon( WEAPON_SYRINGE );
	if( !pSyringe || pSyringe->iId != WEAPON_SYRINGE || pSyringe->iAmmoType <= 0 || pSyringe->iAmmoType >= MAX_AMMO_TYPES )
	{
		return 0;
	}

	return gWR.CountAmmo( pSyringe->iAmmoType );
}

int GetDynamiteAmmoCount()
{
	WEAPON *pDynamite = gWR.GetWeapon( WEAPON_HANDGRENADE );
	if( !pDynamite || pDynamite->iId != WEAPON_HANDGRENADE ||
		pDynamite->iAmmoType <= 0 || pDynamite->iAmmoType >= MAX_AMMO_TYPES )
	{
		return 0;
	}

	return gWR.CountAmmo( pDynamite->iAmmoType );
}

int HealthTextHeight( unsigned int style )
{
	if( HudTextAvailable( style ))
		return Q_max( 1, HudTextHeight( style ));
	return Q_max( 1, gHUD.m_scrinfo.iCharHeight );
}

int HealthTextWidth( unsigned int style, const char *text )
{
	if( HudTextAvailable( style ))
		return HudTextMeasureString( style, text, NULL );

	int width = 0;
	if( text )
	{
		for( const unsigned char *cursor = (const unsigned char *)text; *cursor; ++cursor )
			width += gHUD.m_scrinfo.charWidths[*cursor];
	}
	return width;
}

void DrawHealthText( unsigned int style, int x, int y, const char *text,
	int r = HUD_V6_TEXT_R, int g = HUD_V6_TEXT_G, int b = HUD_V6_TEXT_B )
{
	if( !text || !text[0] )
		return;

	if( HudTextAvailable( style ))
	{
		HudTextDrawString( style, x, y, ScreenWidth, text, r, g, b, 255, false );
		return;
	}

	for( const unsigned char *cursor = (const unsigned char *)text; *cursor; ++cursor )
		x += gEngfuncs.pfnDrawCharacter( x, y, *cursor, r, g, b );
}

void DrawItemCounterV6( int x, int y, int panelWidth, int panelHeight,
	int count, const char *label )
{
	char amount[16];
	snprintf( amount, sizeof( amount ), "%d", HudV6ClampCount( count ));

	const int paddingX = HudV6DesignValue(
		"hud_v6_item_padding_x", 8, 0, 128 );
	const int amountY = HudV6DesignValue(
		"hud_v6_item_amount_y", 4, -128, 256 );
	const int labelY = HudV6DesignValue(
		"hud_v6_item_label_y", 34, -128, 256 );
	const unsigned int amountStyle = HudV6FontStyle(
		"hud_v6_item_amount_font_size", 36 );
	const unsigned int labelStyle = HudV6FontStyle(
		"hud_v6_item_label_font_size", 18 );

	HudV6DrawGradient( x, y, panelWidth, panelHeight, HUD_V6_GRADIENT_LEFT_TO_RIGHT );
	DrawHealthText( amountStyle, x + paddingX, y + amountY, amount );
	DrawHealthText( labelStyle, x + paddingX, y + labelY, label );
}

const char *GetHazardCode( int index )
{
	static const char *codes[NUM_DMG_TYPES] =
	{
		"PSN", "ACD", "ICE", "O2!", "FIR", "GAS",
		"RAD", "ELC", "CAL", "TRQ", "CON", "HAL"
	};
	return index >= 0 && index < NUM_DMG_TYPES ? codes[index] : "";
}

int GetActiveHazardIndex( long bitsDamage, float time )
{
	int active[NUM_DMG_TYPES];
	int count = 0;
	for( int i = 0; i < NUM_DMG_TYPES; ++i )
	{
		if( bitsDamage & giDmgFlags[i] )
			active[count++] = i;
	}

	if( count <= 0 )
		return -1;

	const float cycleTime = HudV6CvarFloat(
		"hud_v6_health_hazard_cycle_time", 0.5f, 0.05f, 10.0f );
	const int cycle = Q_max( 0, (int)floorf( time / cycleTime ));
	return active[cycle % count];
}

float GetHazardLifetime()
{
	return HudV6CvarFloat(
		"hud_v6_health_hazard_lifetime", 2.0f, 0.05f, 30.0f );
}

void DrawHealthBarSegments( int x, int y, int width, int height, int health )
{
	static const int colors[4][3] =
	{
		{ HUD_V6_DARK_RED_R, HUD_V6_DARK_RED_G, HUD_V6_DARK_RED_B },
		{ HUD_V6_RED_R, HUD_V6_RED_G, HUD_V6_RED_B },
		{ HUD_V6_PINK_R, HUD_V6_PINK_G, HUD_V6_PINK_B },
		{ HUD_V6_TEXT_R, HUD_V6_TEXT_G, HUD_V6_TEXT_B }
	};

	health = Q_max( 0, Q_min( health, 100 ));
	const int visibleWidth = ( width * health ) / 100;
	for( int i = 0; i < 4; ++i )
	{
		const int segmentStart = ( width * i ) / 4;
		const int segmentEnd = ( width * ( i + 1 )) / 4;
		const int drawEnd = Q_min( segmentEnd, visibleWidth );
		if( drawEnd <= segmentStart )
			continue;

		gEngfuncs.pfnFillRGBABlend(
			x + segmentStart, y, drawEnd - segmentStart, height,
			colors[i][0], colors[i][1], colors[i][2], 255 );
	}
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

int CHudHealth::Init( void )
{
	HOOK_MESSAGE( Health );
	HOOK_MESSAGE( Damage );
	m_iHealth = 100;
	m_iFlags = 0;
	m_bitsDamage = 0;
	for( int i = 0; i < DAMAGE_SIDE_COUNT; ++i )
	{
		m_HUD_damageClaws[i] = -1;
	}
	for( int i = 0; i < DAMAGE_BULLET_VARIANT_COUNT; ++i )
	{
		m_HUD_damageBullets[i] = -1;
	}
	m_HUD_damageGeneral = -1;

	memset( m_dmg, 0, sizeof(DAMAGE_IMAGE) * NUM_DMG_TYPES );
	ResetIncomingDamageEffects();

	gHUD.AddHudElem( this );
	return 1;
}

void CHudHealth::Reset( void )
{
	m_bitsDamage = 0;
	memset( m_dmg, 0, sizeof(DAMAGE_IMAGE) * NUM_DMG_TYPES );
	ResetIncomingDamageEffects();
}

int CHudHealth::VidInit( void )
{
	m_HUD_damageClaws[DAMAGE_SIDE_LEFT] = gHUD.GetSpriteIndex( "damage_effect/claws_left" );
	m_HUD_damageClaws[DAMAGE_SIDE_RIGHT] = gHUD.GetSpriteIndex( "damage_effect/claws_right" );
	for( int i = 0; i < DAMAGE_BULLET_VARIANT_COUNT; ++i )
	{
		char spriteName[64];
		sprintf( spriteName, "damage_effect/bullet_%d", i + 1 );
		m_HUD_damageBullets[i] = gHUD.GetSpriteIndex( spriteName );
	}
	m_HUD_damageGeneral = gHUD.GetSpriteIndex( "damage_effect/general" );
	ResetIncomingDamageEffects();

	return 1;
}

int CHudHealth::MsgFunc_Health( const char *pszName, int iSize, void *pbuf )
{
	// TODO: update local health data
	BEGIN_READ( pbuf, iSize );
	int x = READ_BYTE();

	m_iFlags |= HUD_ACTIVE;

	if( x != m_iHealth )
		m_iHealth = x;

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

	long damageIconBits = 0;
	for( int i = 0; i < NUM_DMG_TYPES; ++i )
	{
		damageIconBits |= bitsDamage & giDmgFlags[i];
	}
	UpdateTiles( gHUD.m_flTime, damageIconBits );

	// Actually took damage?
	if( damageTaken > 0 || armor > 0 )
	{
		TriggerIncomingDamage( damageTaken + armor, bitsDamage, vecFrom, gHUD.m_flTime );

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

int CHudHealth::Draw( float flTime )
{
	if( ( gHUD.m_iHideHUDDisplay & HIDEHUD_HEALTH ) || gEngfuncs.IsSpectateOnly() )
		return 1;

	DrawDamage( flTime );

	if( !( gHUD.m_iWeaponBits & ( 1 << ( WEAPON_SUIT ) ) ) )
		return 1;

	const unsigned int stateStyle = HudV6FontStyle(
		"hud_v6_health_state_font_size", 36 );
	const unsigned int bracketStyle = HudV6FontStyle(
		"hud_v6_health_bracket_font_size", 36 );
	const int stateHeight = HealthTextHeight( stateStyle );
	const int bracketHeight = HealthTextHeight( bracketStyle );
	const int stackX = HudV6DesignValue( "hud_v6_stack_x", 8, 0, 512 );
	const int stackBottom = HudV6DesignValue( "hud_v6_stack_bottom", 8, 0, 512 );
	const int panelHeight = HudV6DesignValue(
		"hud_v6_stack_panel_height", 55, 24, 256 );
	const int panelGap = HudV6DesignValue( "hud_v6_stack_gap", 4, 0, 128 );
	const int itemWidth = HudV6DesignValue( "hud_v6_item_width", 112, 32, 512 );
	const int healthPanelWidth = HudV6DesignValue(
		"hud_v6_health_width", 306, 96, 1024 );
	const int healthX = stackX;
	const int healthY = ScreenHeight - stackBottom - panelHeight;
	const int counterY2 = healthY - panelGap - panelHeight;
	const int counterY1 = counterY2 - panelGap - panelHeight;

	DrawItemCounterV6(
		stackX, counterY1, itemWidth, panelHeight, GetSyringeAmmoCount(), "SYRINGE" );
	DrawItemCounterV6(
		stackX, counterY2, itemWidth, panelHeight, GetDynamiteAmmoCount(), "DYNAMITE" );

	HudV6DrawGradient(
		healthX, healthY, healthPanelWidth, panelHeight,
		HUD_V6_GRADIENT_LEFT_TO_RIGHT );

	char state[16];
	snprintf( state, sizeof( state ), "%d", HudV6ClampCount( m_iHealth ));
	const int hazard = GetActiveHazardIndex( m_bitsDamage, flTime );
	if( hazard >= 0 )
	{
		const float blinkTime = HudV6CvarFloat(
			"hud_v6_health_hazard_blink_time", 0.25f, 0.02f, 10.0f );
		const bool visible = ( (int)floorf( flTime / blinkTime ) & 1 ) == 0;
		strlcpy( state, visible ? GetHazardCode( hazard ) : "", sizeof( state ));
	}
	const int stateWidth = HudV6DesignValue(
		"hud_v6_health_state_width", 60, 16, 384 );
	const int stateYOffset = HudV6DesignValue(
		"hud_v6_health_state_y_offset", 0, -128, 128 );
	const int stateTextWidth = HealthTextWidth( stateStyle, state );
	const int stateX = healthX + Q_max( 0, ( stateWidth - stateTextWidth ) / 2 );
	const int stateY = healthY + ( panelHeight - stateHeight ) / 2 + stateYOffset;
	DrawHealthText( stateStyle, stateX, stateY, state );

	const int stateToBracketGap = HudV6DesignValue(
		"hud_v6_health_state_to_bracket_gap", 10, 0, 256 );
	const int bracketBarGap = HudV6DesignValue(
		"hud_v6_health_bracket_bar_gap", 3, 0, 128 );
	const int rightPadding = HudV6DesignValue(
		"hud_v6_health_padding_right", 8, 0, 256 );
	const int bracketX = healthX + stateWidth + stateToBracketGap;
	const int bracketY = healthY + ( panelHeight - bracketHeight ) / 2;
	const int leftBracketWidth = HealthTextWidth( bracketStyle, "[" );
	const int rightBracketWidth = HealthTextWidth( bracketStyle, "]" );
	const int barX = bracketX + leftBracketWidth + bracketBarGap;
	const int barRight = healthX + healthPanelWidth - rightPadding
		- rightBracketWidth - bracketBarGap;
	const int barWidth = Q_max( 1, barRight - barX );
	const int barHeight = HudV6DesignValue(
		"hud_v6_health_bar_height", 3, 1, 64 );
	const int barYOffset = HudV6DesignValue(
		"hud_v6_health_bar_y_offset", 0, -128, 128 );
	const int barY = bracketY + bracketHeight / 2 - barHeight / 2 + barYOffset;

	DrawHealthText(
		bracketStyle, bracketX, bracketY, "[",
		HUD_V6_DARK_RED_R, HUD_V6_DARK_RED_G, HUD_V6_DARK_RED_B );
	DrawHealthBarSegments( barX, barY, barWidth, barHeight, m_iHealth );
	DrawHealthText(
		bracketStyle, barRight + bracketBarGap, bracketY, "]",
		HUD_V6_TEXT_R, HUD_V6_TEXT_G, HUD_V6_TEXT_B );

	return 1;
}

int CHudHealth::ChooseClawDamageSide( float fTime ) const
{
	int activeCount[DAMAGE_SIDE_COUNT] = { 0, 0 };
	for( int i = 0; i < MAX_ACTIVE_CLAW_EFFECTS; ++i )
	{
		const INCOMING_DAMAGE_FADE& effect = m_ClawDamage[i];
		if( !effect.bActive || GetFadingEffectAlpha( effect, fTime ) <= 0.0f )
			continue;

		if( effect.iSprite == m_HUD_damageClaws[DAMAGE_SIDE_LEFT] )
			activeCount[DAMAGE_SIDE_LEFT]++;
		else if( effect.iSprite == m_HUD_damageClaws[DAMAGE_SIDE_RIGHT] )
			activeCount[DAMAGE_SIDE_RIGHT]++;
	}

	if( activeCount[DAMAGE_SIDE_LEFT] < activeCount[DAMAGE_SIDE_RIGHT] )
		return DAMAGE_SIDE_LEFT;
	if( activeCount[DAMAGE_SIDE_RIGHT] < activeCount[DAMAGE_SIDE_LEFT] )
		return DAMAGE_SIDE_RIGHT;

	return gEngfuncs.pfnRandomLong( DAMAGE_SIDE_LEFT, DAMAGE_SIDE_RIGHT );
}

int CHudHealth::CalcDamageSide( vec3_t vecFrom, bool preferAvailableClawSide, float fTime )
{
	vec3_t forward, right, up;
	vec3_t vecOrigin, vecAngles;

	if( !vecFrom[0] && !vecFrom[1] && !vecFrom[2] )
	{
		return preferAvailableClawSide ? ChooseClawDamageSide( fTime ) : gEngfuncs.pfnRandomLong( DAMAGE_SIDE_LEFT, DAMAGE_SIDE_RIGHT );
	}

	memcpy( vecOrigin, gHUD.m_vecOrigin, sizeof(vec3_t) );
	memcpy( vecAngles, gHUD.m_vecAngles, sizeof(vec3_t) );

	VectorSubtract( vecFrom, vecOrigin, vecFrom );

	if( vecFrom.Length() <= 0.001f )
	{
		return preferAvailableClawSide ? ChooseClawDamageSide( fTime ) : gEngfuncs.pfnRandomLong( DAMAGE_SIDE_LEFT, DAMAGE_SIDE_RIGHT );
	}

	vecFrom = vecFrom.Normalize();
	AngleVectors( vecAngles, forward, right, up );

	const float side = DotProduct( vecFrom, right );
	if( side > 0.3f )
		return DAMAGE_SIDE_RIGHT;
	if( side < -0.3f )
		return DAMAGE_SIDE_LEFT;

	// Hits centered in the front or rear hemisphere have no useful lateral side.
	return preferAvailableClawSide ? ChooseClawDamageSide( fTime ) : gEngfuncs.pfnRandomLong( DAMAGE_SIDE_LEFT, DAMAGE_SIDE_RIGHT );
}

float CHudHealth::GetFadingEffectAlpha( const INCOMING_DAMAGE_FADE& effect, float fTime ) const
{
	if( !effect.bActive )
		return 0.0f;

	const float age = fTime - effect.fStartTime;
	if( age <= 0.0f )
		return effect.fStartAlpha;

	if( age < INCOMING_DAMAGE_FADE_IN_TIME )
	{
		const float fraction = age / INCOMING_DAMAGE_FADE_IN_TIME;
		return effect.fStartAlpha + ( effect.fPeakAlpha - effect.fStartAlpha ) * fraction;
	}

	const float fadeOutAge = age - INCOMING_DAMAGE_FADE_IN_TIME;
	if( fadeOutAge < INCOMING_DAMAGE_FADE_OUT_TIME )
	{
		return effect.fPeakAlpha * ( 1.0f - fadeOutAge / INCOMING_DAMAGE_FADE_OUT_TIME );
	}

	return 0.0f;
}

void CHudHealth::TriggerFadingEffect( INCOMING_DAMAGE_FADE& effect, int sprite, int targetAlpha, float fTime, bool onlyIfStronger )
{
	if( sprite < 0 || targetAlpha <= 0 )
		return;

	const float currentAlpha = GetFadingEffectAlpha( effect, fTime );
	if( onlyIfStronger && effect.bActive && currentAlpha >= (float)targetAlpha )
		return;

	effect.iSprite = sprite;
	effect.fStartTime = fTime;
	effect.fStartAlpha = currentAlpha;
	effect.fPeakAlpha = (float)Q_max( 0, Q_min( targetAlpha, 255 ) );
	effect.bActive = true;
}

void CHudHealth::SpawnClawEffect( int side, float fTime )
{
	int slot = -1;
	for( int i = 0; i < MAX_ACTIVE_CLAW_EFFECTS; ++i )
	{
		if( !m_ClawDamage[i].bActive || GetFadingEffectAlpha( m_ClawDamage[i], fTime ) <= 0.0f )
		{
			slot = i;
			break;
		}
	}

	if( slot < 0 )
	{
		slot = 0;
		for( int i = 1; i < MAX_ACTIVE_CLAW_EFFECTS; ++i )
		{
			if( m_ClawDamage[i].fStartTime < m_ClawDamage[slot].fStartTime )
				slot = i;
		}
	}

	// A free slot starts a distinct fade. Recycle the oldest only when all slots are busy.
	m_ClawDamage[slot].bActive = false;
	TriggerFadingEffect( m_ClawDamage[slot], m_HUD_damageClaws[side], INCOMING_CLAW_ALPHA, fTime, false );
}

void CHudHealth::SpawnBulletHole( int side, float fTime )
{
	int slot = -1;
	for( int i = 0; i < MAX_ACTIVE_BULLET_HOLES; ++i )
	{
		if( !m_BulletHoles[i].bActive || fTime >= m_BulletHoles[i].fStartTime + INCOMING_DAMAGE_FADE_IN_TIME + INCOMING_DAMAGE_FADE_OUT_TIME )
		{
			slot = i;
			break;
		}
	}

	if( slot < 0 )
	{
		slot = 0;
		for( int i = 1; i < MAX_ACTIVE_BULLET_HOLES; ++i )
		{
			if( m_BulletHoles[i].fStartTime < m_BulletHoles[slot].fStartTime )
				slot = i;
		}
	}

	const int variant = gEngfuncs.pfnRandomLong( 0, DAMAGE_BULLET_VARIANT_COUNT - 1 );
	INCOMING_BULLET_HOLE& bullet = m_BulletHoles[slot];
	bullet.iSprite = m_HUD_damageBullets[variant];
	bullet.fStartTime = fTime;

	const float minX = side == DAMAGE_SIDE_LEFT ? INCOMING_BULLET_LEFT_MIN_X : INCOMING_BULLET_RIGHT_MIN_X;
	const float maxX = side == DAMAGE_SIDE_LEFT ? INCOMING_BULLET_LEFT_MAX_X : INCOMING_BULLET_RIGHT_MAX_X;
	const float minSpacing = (float)ScreenHeight * INCOMING_BULLET_SCREEN_HEIGHT_SCALE * INCOMING_BULLET_MIN_SPACING_SCALE;

	for( int attempt = 0; attempt < INCOMING_BULLET_PLACEMENT_ATTEMPTS; ++attempt )
	{
		const float candidateX = gEngfuncs.pfnRandomFloat( minX, maxX );
		const float candidateY = gEngfuncs.pfnRandomFloat( INCOMING_BULLET_MIN_Y, INCOMING_BULLET_MAX_Y );
		bool positionAvailable = true;

		for( int i = 0; i < MAX_ACTIVE_BULLET_HOLES; ++i )
		{
			if( i == slot || !m_BulletHoles[i].bActive || fTime >= m_BulletHoles[i].fStartTime + INCOMING_DAMAGE_FADE_IN_TIME + INCOMING_DAMAGE_FADE_OUT_TIME )
				continue;

			const float dx = ( candidateX - m_BulletHoles[i].fCenterX ) * (float)ScreenWidth;
			const float dy = ( candidateY - m_BulletHoles[i].fCenterY ) * (float)ScreenHeight;
			if( dx * dx + dy * dy < minSpacing * minSpacing )
			{
				positionAvailable = false;
				break;
			}
		}

		bullet.fCenterX = candidateX;
		bullet.fCenterY = candidateY;
		if( positionAvailable )
			break;
	}

	bullet.bActive = bullet.iSprite >= 0;
}

void CHudHealth::TriggerIncomingDamage( int damage, long bitsDamage, vec3_t vecFrom, float fTime )
{
	if( bitsDamage & DMG_BULLET )
	{
		SpawnBulletHole( CalcDamageSide( vecFrom, false, fTime ), fTime );
		return;
	}

	if( bitsDamage & ( DMG_SLASH | DMG_CLUB ) )
	{
		const int side = CalcDamageSide( vecFrom, true, fTime );
		SpawnClawEffect( side, fTime );
		return;
	}

	int targetAlpha = INCOMING_DAMAGE_GENERAL_MAX_ALPHA;
	if( damage < INCOMING_DAMAGE_GENERAL_HIGH_DAMAGE )
	{
		const float damageScale = Q_max( 0.0f, (float)damage / INCOMING_DAMAGE_GENERAL_HIGH_DAMAGE );
		targetAlpha = INCOMING_DAMAGE_GENERAL_MIN_ALPHA + (int)( ( INCOMING_DAMAGE_GENERAL_HIGH_ALPHA - INCOMING_DAMAGE_GENERAL_MIN_ALPHA ) * damageScale + 0.5f );
	}
	else if( damage < INCOMING_DAMAGE_GENERAL_FULL_DAMAGE )
	{
		const float damageScale = ( (float)damage - INCOMING_DAMAGE_GENERAL_HIGH_DAMAGE ) / ( INCOMING_DAMAGE_GENERAL_FULL_DAMAGE - INCOMING_DAMAGE_GENERAL_HIGH_DAMAGE );
		targetAlpha = INCOMING_DAMAGE_GENERAL_HIGH_ALPHA + (int)( ( INCOMING_DAMAGE_GENERAL_MAX_ALPHA - INCOMING_DAMAGE_GENERAL_HIGH_ALPHA ) * damageScale + 0.5f );
	}
	TriggerFadingEffect( m_GeneralDamage, m_HUD_damageGeneral, targetAlpha, fTime, true );
}

void CHudHealth::DrawFadingEffectFullscreen( INCOMING_DAMAGE_FADE& effect, float fTime )
{
	if( !effect.bActive )
		return;

	const float alpha = GetFadingEffectAlpha( effect, fTime );
	if( alpha <= 0.0f )
	{
		if( fTime >= effect.fStartTime + INCOMING_DAMAGE_FADE_IN_TIME + INCOMING_DAMAGE_FADE_OUT_TIME )
			effect.bActive = false;
		return;
	}

	gHUD.DrawSpriteScaled( effect.iSprite, 0, 0, ScreenWidth, ScreenHeight, 255, 255, 255, (int)( alpha + 0.5f ) );
}

int CHudHealth::DrawDamageEffects( float fTime )
{
	if( ( gHUD.m_iHideHUDDisplay & ( HIDEHUD_HEALTH | HIDEHUD_ALL ) ) || gEngfuncs.IsSpectateOnly() )
		return 1;

	DrawFadingEffectFullscreen( m_GeneralDamage, fTime );
	for( int i = 0; i < MAX_ACTIVE_CLAW_EFFECTS; ++i )
	{
		DrawFadingEffectFullscreen( m_ClawDamage[i], fTime );
	}

	const int bulletSize = Q_max( 1, (int)( (float)ScreenHeight * INCOMING_BULLET_SCREEN_HEIGHT_SCALE + 0.5f ) );
	for( int i = 0; i < MAX_ACTIVE_BULLET_HOLES; ++i )
	{
		INCOMING_BULLET_HOLE& bullet = m_BulletHoles[i];
		if( !bullet.bActive )
			continue;

		const float age = fTime - bullet.fStartTime;
		float alpha = 0.0f;
		if( age < 0.0f )
		{
			continue;
		}
		else if( age < INCOMING_DAMAGE_FADE_IN_TIME )
		{
			alpha = (float)INCOMING_BULLET_ALPHA * age / INCOMING_DAMAGE_FADE_IN_TIME;
		}
		else if( age < INCOMING_DAMAGE_FADE_IN_TIME + INCOMING_DAMAGE_FADE_OUT_TIME )
		{
			const float fadeOutAge = age - INCOMING_DAMAGE_FADE_IN_TIME;
			alpha = (float)INCOMING_BULLET_ALPHA * ( 1.0f - fadeOutAge / INCOMING_DAMAGE_FADE_OUT_TIME );
		}
		else
		{
			bullet.bActive = false;
			continue;
		}

		if( alpha <= 0.0f )
			continue;

		const int x = (int)( bullet.fCenterX * (float)ScreenWidth + 0.5f ) - bulletSize / 2;
		const int y = (int)( bullet.fCenterY * (float)ScreenHeight + 0.5f ) - bulletSize / 2;
		gHUD.DrawSpriteScaled( bullet.iSprite, x, y, bulletSize, bulletSize, 255, 255, 255, (int)( alpha + 0.5f ) );
	}

	return 1;
}

void CHudHealth::ResetIncomingDamageEffects( void )
{
	memset( m_ClawDamage, 0, sizeof( m_ClawDamage ) );
	memset( &m_GeneralDamage, 0, sizeof( m_GeneralDamage ) );
	memset( m_BulletHoles, 0, sizeof( m_BulletHoles ) );
}

int CHudHealth::DrawDamage( float flTime )
{
	if( !m_bitsDamage )
		return 1;

	for( int i = 0; i < NUM_DMG_TYPES; ++i )
	{
		if( !( m_bitsDamage & giDmgFlags[i] ) || m_dmg[i].fExpire > flTime )
			continue;

		m_dmg[i].fExpire = 0;
		m_dmg[i].fBaseline = 0;
		m_dmg[i].iStackPosition = 0;
		m_bitsDamage &= ~giDmgFlags[i];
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
			pdmg->fExpire = flTime + GetHazardLifetime(); // extend the duration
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
			pdmg->fExpire = flTime + GetHazardLifetime();
			pdmg->fBaseline = flTime;
		}
	}

	// damage bits are only turned on here;  they are turned off when the draw time has expired (in DrawDamage())
	m_bitsDamage |= bitsDamage;
}
