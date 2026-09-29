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

enum HudWeaponAbilityKind
{
	HUD_WEAPON_ABILITY_NONE = 0,
	HUD_WEAPON_ABILITY_SILENCER,
	HUD_WEAPON_ABILITY_LASER,
	HUD_WEAPON_ABILITY_STEALTH,
	HUD_WEAPON_ABILITY_SIGHT,
	HUD_WEAPON_ABILITY_MASSACRE,
	HUD_WEAPON_ABILITY_KIND_COUNT
};

DECLARE_MESSAGE( m_Health, Health )
DECLARE_MESSAGE( m_Health, Damage )
DECLARE_MESSAGE( m_Health, BossHealth )
DECLARE_MESSAGE( m_Health, ItemSlot )
DECLARE_MESSAGE( m_Health, WpnAbility )
DECLARE_MESSAGE( m_Health, GrenadeCook )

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

extern int giDmgFlags[NUM_DMG_TYPES];

namespace
{
void ResetTutorialsCommand()
{
	gHUD.m_Health.ResetTutorials();
}

void DrawHealthText( unsigned int style, int x, int y, const char *text,
	int r = HUD_V6_TEXT_R, int g = HUD_V6_TEXT_G, int b = HUD_V6_TEXT_B, int alpha = 255 )
{
	if( !text || !text[0] )
		return;

	if( HudTextAvailable( style ))
	{
		HudTextDrawString( style, x, y, ScreenWidth, text, r, g, b, alpha, false );
		return;
	}

	for( const unsigned char *cursor = (const unsigned char *)text; *cursor; ++cursor )
		x += gEngfuncs.pfnDrawCharacter( x, y, *cursor, r * alpha / 255, g * alpha / 255, b * alpha / 255 );
}

const char *GetHazardSpriteName( int index )
{
	static const char *sprites[NUM_DMG_TYPES] =
	{
		"hud_v7/hazard_poison",
		"hud_v7/hazard_caustic",
		"hud_v7/hazard_entropy",
		"hud_v7/hazard_exclamation",
		"hud_v7/hazard_fire",
		"hud_v7/hazard_poison",
		"hud_v7/hazard_radiation",
		"hud_v7/hazard_electricity",
		"hud_v7/hazard_mechanical",
		"hud_v7/hazard_poison",
		"hud_v7/hazard_explosion",
		"hud_v7/hazard_entropy"
	};
	return index >= 0 && index < NUM_DMG_TYPES ? sprites[index] : "";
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
		"hud_v7_status_hazard_cycle_time", 0.5f, 0.05f, 10.0f );
	const int cycle = Q_max( 0, (int)floorf( time / cycleTime ));
	return active[cycle % count];
}

float GetHazardLifetime()
{
	return HudV6CvarFloat(
		"hud_v7_status_hazard_lifetime", 2.0f, 0.05f, 30.0f );
}

float GetStatusWidgetScale()
{
	return HudV6CvarFloat( "hud_v7_status_scale", 1.0f, 0.25f, 4.0f );
}

int StatusLocalValue( const char *name, int fallback, int minimum, int maximum,
	float widgetScale )
{
	return HudV6ScaleValue(
		(float)HudV6CvarInt( name, fallback, minimum, maximum ) * widgetScale );
}

int HealthSpriteWidth( int spriteIndex )
{
	if( spriteIndex < 0 )
		return 0;
	const int logicalWidth = gHUD.GetSpriteLogicalWidth( spriteIndex );
	if( logicalWidth > 0 )
		return logicalWidth;
	const wrect_t& rect = gHUD.GetSpriteRect( spriteIndex );
	return rect.right - rect.left;
}

int HealthSpriteHeight( int spriteIndex )
{
	if( spriteIndex < 0 )
		return 0;
	const int logicalHeight = gHUD.GetSpriteLogicalHeight( spriteIndex );
	if( logicalHeight > 0 )
		return logicalHeight;
	const wrect_t& rect = gHUD.GetSpriteRect( spriteIndex );
	return rect.bottom - rect.top;
}

void DrawHealthSpriteCrop( int spriteIndex, int x, int y, int width, int height,
	float visibleFraction, int r, int g, int b, int alpha )
{
	if( spriteIndex < 0 || width <= 0 || height <= 0 || visibleFraction <= 0.0f )
		return;

	visibleFraction = Q_max( 0.0f, Q_min( visibleFraction, 1.0f ));
	wrect_t source = gHUD.GetSpriteRect( spriteIndex );
	const int sourceWidth = source.right - source.left;
	if( sourceWidth <= 0 )
		return;

	const int croppedSourceWidth = Q_max( 1, (int)( sourceWidth * visibleFraction + 0.5f ));
	const int croppedWidth = Q_max( 1, (int)( width * visibleFraction + 0.5f ));
	source.right = source.left + croppedSourceWidth;
	SPR_DrawTrans( gHUD.GetSprite( spriteIndex ), 0, x, y, croppedWidth, height,
		&source, HUDSPR_ROT_0, r, g, b, alpha );
	HUD_ResetRenderState();
}

void DrawHealthSpriteCropRight( int spriteIndex, int x, int y, int width, int height,
	float visibleFraction, int r, int g, int b, int alpha )
{
	if( spriteIndex < 0 || width <= 0 || height <= 0 || visibleFraction <= 0.0f )
		return;

	visibleFraction = Q_max( 0.0f, Q_min( visibleFraction, 1.0f ) );
	wrect_t source = gHUD.GetSpriteRect( spriteIndex );
	const int sourceWidth = source.right - source.left;
	if( sourceWidth <= 0 )
		return;

	const int croppedSourceWidth = Q_max( 1, (int)( sourceWidth * visibleFraction + 0.5f ) );
	const int croppedWidth = Q_max( 1, (int)( width * visibleFraction + 0.5f ) );
	source.left = source.right - croppedSourceWidth;
	SPR_DrawTrans( gHUD.GetSprite( spriteIndex ), 0, x + width - croppedWidth, y,
		croppedWidth, height, &source, HUDSPR_ROT_0, r, g, b, alpha );
	HUD_ResetRenderState();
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
	HOOK_MESSAGE( BossHealth );
	HOOK_MESSAGE( ItemSlot );
	HOOK_MESSAGE( GrenadeCook );
	CVAR_CREATE( "hud_tutorials", "1", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_tutorials_seen", "0", FCVAR_ARCHIVE );
	gEngfuncs.pfnAddCommand( "tutorials_reset", ResetTutorialsCommand );
	m_flItemHintsLastTime = -1.0f;
	m_flGrenadeCookEnd = m_flTutorialEnd = 0.0f;
	m_iTutorialKind = m_iTutorialPending = 0;
	HOOK_MESSAGE( WpnAbility );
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
	m_HUD_healthBar = -1;
	for( int i = 0; i < 3; ++i )
	{
		m_HUD_quickItems[i] = -1;
		m_iQuickItemCounts[i] = 0;
	}
	m_iSelectedQuickItem = -1;
	m_iPreviousQuickItem = -1;
	m_flQuickItemTransitionStart = -1.0f;
	m_bQuickItemStateReceived = false;
	for( int ability = 0; ability < HUD_WEAPON_ABILITY_COUNT; ++ability )
		for( int state = 0; state < 2; ++state )
			m_HUD_weaponAbilities[ability][state] = -1;
	m_iWeaponAbilityKind = 0;
	m_bWeaponAbilityActive = false;
	m_flStealthChromaticIntensity = 0.0f;
	m_HUD_bossBar = -1;
	for( int i = 0; i < BOSS_HEALTH_KIND_COUNT; ++i )
		m_HUD_bossPortraits[i] = -1;
	for( int i = 0; i < NUM_DMG_TYPES; ++i )
		m_HUD_hazards[i] = -1;

	memset( m_dmg, 0, sizeof(DAMAGE_IMAGE) * NUM_DMG_TYPES );
	ResetIncomingDamageEffects();
	m_iBossKind = BOSS_HEALTH_NONE;
	m_flBossTargetHealth = 0.0f;
	m_flBossDisplayedHealth = 0.0f;
	m_flBossAlpha = 0.0f;
	m_flBossHideTime = 0.0f;
	m_flBossLastDrawTime = -1.0f;
	m_iSelectedQuickItem = -1;
	for( int i = 0; i < 3; ++i )
		m_iQuickItemCounts[i] = 0;

	gHUD.AddHudElem( this );
	return 1;
}

void CHudHealth::Reset( void )
{
	m_flItemHintsLastTime = -1.0f;
	m_flGrenadeCookEnd = m_flTutorialEnd = 0.0f;
	m_iTutorialPending = m_iTutorialKind = 0;
	SetStealthChromaticIntensity( 0.0f );
	SetVisionSelectiveColorActive( false );
	m_iSelectedQuickItem = m_iPreviousQuickItem = -1;
	m_flQuickItemTransitionStart = -1.0f;
	m_bQuickItemStateReceived = false;
	memset( m_iQuickItemCounts, 0, sizeof( m_iQuickItemCounts ) );
	m_iWeaponAbilityKind = 0;
	m_bWeaponAbilityActive = false;
	m_flStealthChromaticIntensity = 0.0f;
	m_bitsDamage = 0;
	memset( m_dmg, 0, sizeof(DAMAGE_IMAGE) * NUM_DMG_TYPES );
	ResetIncomingDamageEffects();
	m_iBossKind = BOSS_HEALTH_NONE;
	m_flBossTargetHealth = 0.0f;
	m_flBossDisplayedHealth = 0.0f;
	m_flBossAlpha = 0.0f;
	m_flBossHideTime = 0.0f;
	m_flBossLastDrawTime = -1.0f;
}

int CHudHealth::VidInit( void )
{
	// Map changes reset client time; never carry old deadlines into the new map.
	m_flGrenadeCookEnd = m_flTutorialEnd = 0.0f;
	m_iTutorialPending = m_iTutorialKind = 0;
	m_flItemHintsLastTime = -1.0f;
	m_HUD_damageClaws[DAMAGE_SIDE_LEFT] = gHUD.GetSpriteIndex( "damage_effect/claws_left" );
	m_HUD_damageClaws[DAMAGE_SIDE_RIGHT] = gHUD.GetSpriteIndex( "damage_effect/claws_right" );
	for( int i = 0; i < DAMAGE_BULLET_VARIANT_COUNT; ++i )
	{
		char spriteName[64];
		sprintf( spriteName, "damage_effect/bullet_%d", i + 1 );
		m_HUD_damageBullets[i] = gHUD.GetSpriteIndex( spriteName );
	}
	m_HUD_damageGeneral = gHUD.GetSpriteIndex( "damage_effect/general" );
	m_HUD_healthBar = gHUD.GetSpriteIndex( "hud_v7/healthbar" );
	m_HUD_quickItems[0] = gHUD.GetSpriteIndex( "item/adrenaline" );
	m_HUD_quickItems[1] = gHUD.GetSpriteIndex( "item/grenade" );
	m_HUD_quickItems[2] = gHUD.GetSpriteIndex( "item/evil_rat" );
	m_HUD_weaponAbilities[0][0] = gHUD.GetSpriteIndex( "ability/silencer_off" );
	m_HUD_weaponAbilities[0][1] = gHUD.GetSpriteIndex( "ability/silencer_on" );
	m_HUD_weaponAbilities[1][0] = gHUD.GetSpriteIndex( "ability/laser_off" );
	m_HUD_weaponAbilities[1][1] = gHUD.GetSpriteIndex( "ability/laser_on" );
	m_HUD_weaponAbilities[2][0] = gHUD.GetSpriteIndex( "ability/stealth_off" );
	m_HUD_weaponAbilities[2][1] = gHUD.GetSpriteIndex( "ability/stealth_on" );
	m_HUD_weaponAbilities[3][0] = gHUD.GetSpriteIndex( "ability/sight_off" );
	m_HUD_weaponAbilities[3][1] = gHUD.GetSpriteIndex( "ability/sight_on" );
    m_HUD_weaponAbilities[4][0] = gHUD.GetSpriteIndex( "ability/massacre_off" );
    m_HUD_weaponAbilities[4][1] = gHUD.GetSpriteIndex( "ability/massacre_on" );
	m_HUD_bossBar = gHUD.GetSpriteIndex( "boss/healthbar" );
	m_HUD_bossPortraits[BOSS_HEALTH_COPTER] = gHUD.GetSpriteIndex( "boss/copter" );
	m_HUD_bossPortraits[BOSS_HEALTH_FRANKLIN] = gHUD.GetSpriteIndex( "boss/franklin" );
	m_HUD_bossPortraits[BOSS_HEALTH_SHERIFF] = gHUD.GetSpriteIndex( "boss/sheriff" );
	for( int i = 0; i < NUM_DMG_TYPES; ++i )
		m_HUD_hazards[i] = gHUD.GetSpriteIndex( GetHazardSpriteName( i ));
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

int CHudHealth::MsgFunc_BossHealth( const char *pszName, int iSize, void *pbuf )
{
	if( !pbuf || iSize != BOSS_HEALTH_MESSAGE_SIZE )
		return 1;

	BEGIN_READ( pbuf, iSize );
	const int kind = READ_BYTE();
	const int health = READ_BYTE();
	const float now = gEngfuncs.GetClientTime();
	if( kind <= BOSS_HEALTH_NONE || kind >= BOSS_HEALTH_KIND_COUNT )
	{
		if( m_iBossKind != BOSS_HEALTH_NONE )
		{
			m_flBossTargetHealth = 0.0f;
			m_flBossHideTime = now + 1.0f;
		}
		return 1;
	}

	const float fraction = (float)health / 255.0f;
	if( kind != m_iBossKind )
	{
		m_iBossKind = kind;
		m_flBossDisplayedHealth = fraction;
		m_flBossAlpha = 0.0f;
		m_flBossLastDrawTime = now;
	}
	m_flBossTargetHealth = fraction;
	m_flBossHideTime = 0.0f;
	m_iFlags |= HUD_ACTIVE;
	return 1;
}

int CHudHealth::MsgFunc_ItemSlot( const char *pszName, int iSize, void *pbuf )
{
	if( !pbuf || iSize != 4 )
		return 1;
	BEGIN_READ( pbuf, iSize );
	// Q_min/Q_max evaluate operands repeatedly. Read the wire byte exactly once.
	const int selected = READ_BYTE();
	for( int i = 0; i < 3; ++i )
		m_iQuickItemCounts[i] = READ_BYTE();
	const int requested = Q_max( 0, Q_min( 2, selected ) );
	if( m_iQuickItemCounts[0] + m_iQuickItemCounts[1] + m_iQuickItemCounts[2] > 0 )
		m_iTutorialPending |= 1;
	const int ownedSelection = m_iQuickItemCounts[requested] > 0 ? requested : NextOwnedQuickItem( requested );
	SelectQuickItem( ownedSelection, m_bQuickItemStateReceived );
	m_bQuickItemStateReceived = true;
	m_iFlags |= HUD_ACTIVE;
	return 1;
}

void CHudHealth::CycleQuickItemPrediction( void )
{
	SelectQuickItem( NextOwnedQuickItem( m_iSelectedQuickItem ), true );
	m_iFlags |= HUD_ACTIVE;
}

int CHudHealth::MsgFunc_GrenadeCook( const char *pszName, int iSize, void *pbuf )
{
	if( iSize != 2 ) return 1;
	BEGIN_READ( pbuf, iSize );
	const int milliseconds = READ_SHORT();
	m_flGrenadeCookEnd = milliseconds > 0 ? gEngfuncs.GetClientTime() + milliseconds / 1000.0f : 0.0f;
	return 1;
}

void CHudHealth::DrawItemHints( float time )
{
	if( m_flItemHintsLastTime >= 0.0f && time < m_flItemHintsLastTime )
	{
		m_flTutorialEnd = m_flGrenadeCookEnd = 0.0f;
		m_iTutorialKind = 0;
	}
	m_flItemHintsLastTime = time;
	if( m_iHealth <= 0 ) return;
	const unsigned int style = HudV6FontStyle( "hud_tutorial_font_size", 28 );
	const float remaining = m_flGrenadeCookEnd - time;
	if( remaining > 0.0f )
	{
		const int width = HudV6ScaleValue( 96.0f );
		const int x = ( ScreenWidth - width ) / 2;
		const int y = ScreenHeight * 0.60f;
		char text[32];
		snprintf( text, sizeof( text ), "GRENADE  %.1fs", remaining );
		DrawHealthText( HudV6FontStyle( "hud_grenade_font_size", 16 ), x, y, text, 225, 215, 195, 220 );
		const int height = Q_max( 2, HudV6ScaleValue( 3.0f ) );
		gEngfuncs.pfnFillRGBABlend( x, y + HudV6ScaleValue( 22.0f ), width, height, 30, 30, 30, 190 );
		const int fillWidth = (int)( width * Q_max( 0.0f, Q_min( 1.0f, remaining / 3.0f ) ) );
		if( fillWidth > 0 )
			gEngfuncs.pfnFillRGBABlend( x, y + HudV6ScaleValue( 22.0f ),
				fillWidth, height, 225, remaining < 1.0f ? 80 : 185, 90, 220 );
		return;
	}
	if( !gEngfuncs.pfnGetCvarFloat( "hud_tutorials" ) ) return;
	int seen = (int)gEngfuncs.pfnGetCvarFloat( "hud_tutorials_seen" );
	m_iTutorialPending &= ~seen;
	if( time >= m_flTutorialEnd && m_iTutorialPending )
	{
		for( int i = 0; i < HUD_WEAPON_ABILITY_KIND_COUNT; ++i )
		{
			if( !( m_iTutorialPending & ( 1 << i ) ) ) continue;
			m_iTutorialKind = i;
			m_iTutorialPending &= ~( 1 << i );
			m_flTutorialEnd = time + 7.0f;
			gEngfuncs.Cvar_SetValue( "hud_tutorials_seen", (float)( seen | ( 1 << i ) ) );
			break;
		}
	}
	if( time >= m_flTutorialEnd ) return;
	char text[256], useKey[64], cycleKey[64], abilityKey[64];
	const char *binding = gEngfuncs.Key_LookupBinding( "lastinv" );
	snprintf( useKey, sizeof( useKey ), "%s", binding && binding[0] && binding[0] != '<' ? binding : "unbound" );
	binding = gEngfuncs.Key_LookupBinding( "slot5" );
	if( !binding || !binding[0] || binding[0] == '<' ) binding = gEngfuncs.Key_LookupBinding( "cycleitem" );
	snprintf( cycleKey, sizeof( cycleKey ), "%s", binding && binding[0] && binding[0] != '<' ? binding : "unbound" );
	binding = gEngfuncs.Key_LookupBinding( "weaponability" );
	if( !binding || !binding[0] || binding[0] == '<' ) binding = gEngfuncs.Key_LookupBinding( "alt1" );
	snprintf( abilityKey, sizeof( abilityKey ), "%s", binding && binding[0] && binding[0] != '<' ? binding : "unbound" );
	const char *abilities[] = { "", "Toggle suppressor", "Toggle laser", "Toggle stealth", "Toggle Hunter's sight", "Activate Chainsaw Massacre (full stamina)" };
	if( m_iTutorialKind == 0 )
		snprintf( text, sizeof( text ), "[%s] Use item   |   [%s] Change item", useKey, cycleKey );
	else
		snprintf( text, sizeof( text ), "[%s] %s", abilityKey, abilities[m_iTutorialKind] );
	const float fade = Q_max( 0.0f, Q_min( 1.0f, Q_min( ( m_flTutorialEnd - time ) / 0.7f, ( time - ( m_flTutorialEnd - 7.0f ) ) / 0.35f ) ) );
	const int width = HudTextAvailable( style ) ? HudTextMeasureString( style, text, NULL ) : gHUD.DrawHudStringLen( text );
	DrawHealthText( style, Q_max( 12, ( ScreenWidth - width ) / 2 ), ScreenHeight * 0.76f,
		text, 215, 215, 205, (int)( 220 * fade ) );
}

void CHudHealth::ResetTutorials( void )
{
	gEngfuncs.Cvar_SetValue( "hud_tutorials_seen", 0.0f );
	m_flTutorialEnd = 0.0f;
	m_iTutorialKind = 0;
	m_iTutorialPending = 0;
	if( m_iQuickItemCounts[0] + m_iQuickItemCounts[1] + m_iQuickItemCounts[2] > 0 )
		m_iTutorialPending |= 1;
	if( m_iWeaponAbilityKind > 0 ) m_iTutorialPending |= 1 << m_iWeaponAbilityKind;
	gEngfuncs.Con_Printf( "Tutorials reset. Item and weapon hints will appear again.\n" );
}

int CHudHealth::MsgFunc_WpnAbility( const char *pszName, int iSize, void *pbuf )
{
	if( !pbuf || iSize != 2 )
		return 1;
	BEGIN_READ( pbuf, iSize );
	const int kind = READ_BYTE();
	m_iWeaponAbilityKind = kind >= HUD_WEAPON_ABILITY_NONE && kind < HUD_WEAPON_ABILITY_KIND_COUNT
		? kind : HUD_WEAPON_ABILITY_NONE;
	m_bWeaponAbilityActive = READ_BYTE() != 0;
	if( m_iWeaponAbilityKind ) m_iTutorialPending |= 1 << m_iWeaponAbilityKind;
	m_iFlags |= HUD_ACTIVE;
	return 1;
}

void CHudHealth::SetStealthChromaticIntensity( float intensity )
{
	cvar_t *cvar = gEngfuncs.pfnGetCvarPointer( "_rt_stealth_chraber" );
	if( cvar )
		gEngfuncs.Cvar_SetValue( "_rt_stealth_chraber", Q_max( 0.0f, intensity ) );
}

void CHudHealth::SetVisionSelectiveColorActive( bool active )
{
	cvar_t *cvar = gEngfuncs.pfnGetCvarPointer( "_rt_vision_selective" );
	if( cvar )
		gEngfuncs.Cvar_SetValue( "_rt_vision_selective", active ? 1.0f : 0.0f );
}

void CHudHealth::Think( void )
{
	const bool visionAbilityActive =
		( m_iWeaponAbilityKind == HUD_WEAPON_ABILITY_STEALTH ||
		  m_iWeaponAbilityKind == HUD_WEAPON_ABILITY_SIGHT ) &&
		m_bWeaponAbilityActive;
	const float target = visionAbilityActive ? 1.0f : 0.0f;
	SetVisionSelectiveColorActive( visionAbilityActive );
	const float duration = visionAbilityActive ? 0.35f : 0.5f;
	const float delta = Q_max( 0.0f, Q_min( (float)gHUD.m_flTimeDelta, 0.1f ) );
	const float step = duration > 0.0f ? delta / duration : 1.0f;
	if( m_flStealthChromaticIntensity < target )
		m_flStealthChromaticIntensity = Q_min( target, m_flStealthChromaticIntensity + step );
	else if( m_flStealthChromaticIntensity > target )
		m_flStealthChromaticIntensity = Q_max( target, m_flStealthChromaticIntensity - step );
	SetStealthChromaticIntensity( m_flStealthChromaticIntensity );
}

int CHudHealth::NextOwnedQuickItem( int current ) const
{
	for( int offset = 1; offset <= 3; ++offset )
	{
		const int item = ( current + offset + 3 ) % 3;
		if( m_iQuickItemCounts[item] > 0 )
			return item;
	}
	return -1;
}

void CHudHealth::SelectQuickItem( int item, bool animate )
{
	if( item == m_iSelectedQuickItem ) return;
	m_iPreviousQuickItem = m_iSelectedQuickItem;
	m_iSelectedQuickItem = item;
	m_flQuickItemTransitionStart = animate ? gHUD.m_flTime : -1.0f;
}

void CHudHealth::DrawBossHealth( float fTime )
{
	if( m_iBossKind <= BOSS_HEALTH_NONE || m_iBossKind >= BOSS_HEALTH_KIND_COUNT ||
		m_iHealth <= 0 )
	{
		return;
	}

	float frameTime = m_flBossLastDrawTime >= 0.0f ? fTime - m_flBossLastDrawTime : 0.0f;
	frameTime = Q_max( 0.0f, Q_min( frameTime, 0.1f ) );
	m_flBossLastDrawTime = fTime;
	const float healthResponse = Q_min( 1.0f, frameTime * 7.0f );
	m_flBossDisplayedHealth +=
		( m_flBossTargetHealth - m_flBossDisplayedHealth ) * healthResponse;

	if( m_flBossHideTime > 0.0f && fTime >= m_flBossHideTime )
		m_flBossAlpha = Q_max( 0.0f, m_flBossAlpha - frameTime * 2.5f );
	else
		m_flBossAlpha = Q_min( 1.0f, m_flBossAlpha + frameTime * 6.0f );

	if( m_flBossAlpha <= 0.0f && m_flBossHideTime > 0.0f && fTime >= m_flBossHideTime )
	{
		m_iBossKind = BOSS_HEALTH_NONE;
		m_flBossHideTime = 0.0f;
		return;
	}

	const int portrait = m_HUD_bossPortraits[m_iBossKind];
	if( portrait < 0 || m_HUD_bossBar < 0 )
		return;

	const float widgetScale = HudV6CvarFloat( "hud_boss_scale", 1.0f, 0.25f, 3.0f );
	const float portraitScale = HudV6CvarFloat( "hud_boss_portrait_scale", 1.0f, 0.25f, 4.0f );
	const float barScale = HudV6CvarFloat( "hud_boss_bar_scale", 1.0f, 0.25f, 4.0f );
	const int right = HudV6DesignValue( "hud_boss_right", 24, 0, 1024 );
	const int top = HudV6DesignValue( "hud_boss_top", 24, 0, 1024 );
	const int portraitSize = Q_max( 1, HudV6ScaleValue(
		(float)HudV6CvarInt( "hud_boss_portrait_size", 104, 32, 320 ) * widgetScale * portraitScale ) );
	const int barWidth = Q_max( 1, HudV6ScaleValue(
		(float)HudV6CvarInt( "hud_boss_bar_width", 300, 64, 900 ) * widgetScale * barScale ) );
	const int barHeight = Q_max( 1, HudV6ScaleValue(
		(float)HudV6CvarInt( "hud_boss_bar_height", 15, 4, 90 ) * widgetScale * barScale ) );
	const int gap = Q_max( 0, HudV6ScaleValue(
		(float)HudV6CvarInt( "hud_boss_gap", 10, 0, 128 ) * widgetScale ) );
	const int portraitX = ScreenWidth - right - portraitSize;
	const int portraitY = top;
	const int barX = portraitX - gap - barWidth;
	const int barY = portraitY + ( portraitSize - barHeight ) / 2;
	const int alpha = Q_max( 0, Q_min( 255, (int)( m_flBossAlpha * 255.0f + 0.5f ) ) );
	const float visibleHealth = Q_max( 0.0f, Q_min( m_flBossDisplayedHealth, 1.0f ) );

	DrawHealthSpriteCropRight( m_HUD_bossBar, barX, barY,
		barWidth, barHeight, 1.0f, 24, 26, 30, alpha );
	DrawHealthSpriteCropRight( m_HUD_bossBar, barX, barY,
		barWidth, barHeight, visibleHealth, 255, 255, 255, alpha );
	gHUD.DrawSpriteScaled( portrait, portraitX, portraitY,
		portraitSize, portraitSize, 255, 255, 255, alpha );
}

int CHudHealth::Draw( float flTime )
{
	if( ( gHUD.m_iHideHUDDisplay & HIDEHUD_HEALTH ) || gEngfuncs.IsSpectateOnly() )
		return 1;

	DrawDamage( flTime );
	DrawBossHealth( flTime );
	DrawItemHints( flTime );

	if( !( gHUD.m_iWeaponBits & ( 1 << ( WEAPON_SUIT ) ) ) )
		return 1;

	const float widgetScale = GetStatusWidgetScale();
	const int widgetX = HudV6DesignValue( "hud_v7_status_x", 16, 0, 1024 );
	const int widgetBottom = HudV6DesignValue( "hud_v7_status_bottom", 16, 0, 1024 );
	const int widgetHeight = StatusLocalValue(
		"hud_v7_status_height", 96, 32, 512, widgetScale );
	const int widgetY = ScreenHeight - widgetBottom - widgetHeight;
	const int hazard = GetActiveHazardIndex( m_bitsDamage, flTime );
	if( hazard < 0 )
	{
		const unsigned int stateStyle = HudV6FontStyle(
			"hud_v7_status_health_font_size", 22 );
		char state[16];
		snprintf( state, sizeof( state ), "%d", HudV6ClampCount( m_iHealth ));
		const int stateX = widgetX + StatusLocalValue(
			"hud_v7_status_health_x", 12, -256, 1024, widgetScale );
		const int stateY = widgetY + StatusLocalValue(
			"hud_v7_status_health_y", 72, -256, 512, widgetScale );
		DrawHealthText( stateStyle, stateX, stateY, state, 255, 255, 255 );
	}
	else
	{
		const float blinkTime = HudV6CvarFloat(
			"hud_v7_status_hazard_blink_time", 0.25f, 0.02f, 10.0f );
		const bool visible = ( (int)floorf( flTime / blinkTime ) & 1 ) == 0;
		const int sprite = m_HUD_hazards[hazard];
		if( visible && sprite >= 0 )
		{
			const float hazardScale = HudV6CvarFloat(
				"hud_v7_status_hazard_icon_scale", 0.055f, 0.005f, 1.0f );
			const int hazardX = widgetX + StatusLocalValue(
				"hud_v7_status_hazard_icon_x", 12, -256, 1024, widgetScale );
			const int hazardY = widgetY + StatusLocalValue(
				"hud_v7_status_hazard_icon_y", 72, -256, 512, widgetScale );
			const int hazardWidth = Q_max( 1, HudV6ScaleValue(
				(float)HealthSpriteWidth( sprite ) * widgetScale * hazardScale ));
			const int hazardHeight = Q_max( 1, HudV6ScaleValue(
				(float)HealthSpriteHeight( sprite ) * widgetScale * hazardScale ));
			gHUD.DrawSpriteScaled( sprite, hazardX, hazardY,
				hazardWidth, hazardHeight, 255, 255, 255, 255 );
		}
	}

	const float barScale = HudV6CvarFloat(
		"hud_v7_status_bar_scale", 0.18f, 0.01f, 4.0f );
	const int barX = widgetX + StatusLocalValue(
		"hud_v7_status_bar_x", 55, -256, 1024, widgetScale );
	const int barY = widgetY + StatusLocalValue(
		"hud_v7_status_bar_y", 78, -256, 512, widgetScale );
	const int barWidth = Q_max( 1, HudV6ScaleValue(
		(float)HealthSpriteWidth( m_HUD_healthBar ) * widgetScale * barScale ));
	const int barHeight = Q_max( 1, HudV6ScaleValue(
		(float)HealthSpriteHeight( m_HUD_healthBar ) * widgetScale * barScale ));
	const float healthFraction = (float)Q_max( 0, Q_min( m_iHealth, 100 )) / 100.0f;
	DrawHealthSpriteCrop( m_HUD_healthBar, barX, barY,
		barWidth, barHeight, 1.0f, 0, 0, 0, 160 );
	DrawHealthSpriteCrop( m_HUD_healthBar, barX, barY,
		barWidth, barHeight, healthFraction, 255, 255, 255, 255 );

	if( m_iWeaponAbilityKind > HUD_WEAPON_ABILITY_NONE &&
		m_iWeaponAbilityKind < HUD_WEAPON_ABILITY_KIND_COUNT )
	{
		const float abilityScale = HudV6CvarFloat(
			"hud_v7_status_ability_icon_scale", 0.55f, 0.01f, 4.0f );
		const int abilityX = widgetX + StatusLocalValue(
			"hud_v7_status_ability_icon_x", 218, -256, 1024, widgetScale );
		const int abilityY = widgetY + StatusLocalValue(
			"hud_v7_status_ability_icon_y", 42, -256, 512, widgetScale );
		const int sprite = m_HUD_weaponAbilities[m_iWeaponAbilityKind - 1]
			[m_bWeaponAbilityActive ? 1 : 0];
		if( sprite >= 0 )
		{
			const int width = Q_max( 1, HudV6ScaleValue(
				(float)HealthSpriteWidth( sprite ) * widgetScale * abilityScale ) );
			const int height = Q_max( 1, HudV6ScaleValue(
				(float)HealthSpriteHeight( sprite ) * widgetScale * abilityScale ) );
			gHUD.DrawSpriteScaled( sprite, abilityX, abilityY,
				width, height, 255, 255, 255, 255 );
		}
	}

	if( m_iSelectedQuickItem < 0 || m_iSelectedQuickItem >= 3 ||
		m_iQuickItemCounts[m_iSelectedQuickItem] <= 0 )
		return 1;

	const float itemScale = HudV6CvarFloat(
		"hud_v7_status_item_icon_scale", 0.36f, 0.01f, 4.0f );
	const int itemX = widgetX + StatusLocalValue(
		"hud_v7_status_item_icon_x", 218, -256, 1024, widgetScale );
	const int itemY = widgetY + StatusLocalValue(
		"hud_v7_status_item_icon_y", 69, -256, 512, widgetScale );
	const unsigned int itemStyle = HudV6FontStyle(
		"hud_v7_status_item_count_font_size", 22 );
	const int itemCountX = widgetX + StatusLocalValue(
		"hud_v7_status_item_count_x", 244, -256, 1024, widgetScale );
	const int itemCountY = widgetY + StatusLocalValue(
		"hud_v7_status_item_count_y", 72, -256, 512, widgetScale );
	const float transitionTime = 0.22f;
	const float elapsed = flTime - m_flQuickItemTransitionStart;
	const bool transitioning = m_flQuickItemTransitionStart >= 0.0f && elapsed >= 0.0f && elapsed < transitionTime;
	const float progress = transitioning ? elapsed / transitionTime : 1.0f;
	const float eased = progress * progress * ( 3.0f - 2.0f * progress );
	const int travel = Q_max( 1, HudV6ScaleValue( 22.0f * widgetScale ) );
	for( int pass = transitioning ? 0 : 1; pass < 2; ++pass )
	{
		const bool incoming = pass == 1;
		const int item = incoming ? m_iSelectedQuickItem : m_iPreviousQuickItem;
		if( item < 0 || item >= 3 || m_iQuickItemCounts[item] <= 0 )
			continue;
		const int alpha = (int)( 255.0f * ( incoming ? eased : 1.0f - eased ) );
		const int offset = (int)( travel * ( incoming ? eased - 1.0f : eased ) );
		const int sprite = m_HUD_quickItems[item];
		const int width = Q_max( 1, HudV6ScaleValue( (float)HealthSpriteWidth( sprite ) * widgetScale * itemScale ) );
		const int height = Q_max( 1, HudV6ScaleValue( (float)HealthSpriteHeight( sprite ) * widgetScale * itemScale ) );
		gHUD.DrawSpriteScaled( sprite, itemX, itemY + offset, width, height, 255, 255, 255, alpha );
		char count[16];
		snprintf( count, sizeof( count ), "%d", HudV6ClampCount( m_iQuickItemCounts[item] ) );
		DrawHealthText( itemStyle, itemCountX, itemCountY + offset, count, 255, 255, 255, alpha );
	}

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
