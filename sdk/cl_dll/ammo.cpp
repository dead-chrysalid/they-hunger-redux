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
// Ammo.cpp
//
// implementation of CHudAmmo class
//

#include "hud.h"
#include "hud_asset_manifest.h"
#include "cl_util.h"
#include "parsemsg.h"
#include "pm_shared.h"

#ifndef WEAPON_GLOCK
#define WEAPON_GLOCK 2
#endif
#ifndef WEAPON_TAURUS
#define WEAPON_TAURUS 21
#endif
#ifndef WEAPON_PYTHON
#define WEAPON_PYTHON 3
#endif
#ifndef WEAPON_CROSSBOW
#define WEAPON_CROSSBOW 6
#endif
#ifndef WEAPON_SNIPER
#define WEAPON_SNIPER 19
#endif
#ifndef WEAPON_TFCSNIPER
#define WEAPON_TFCSNIPER 20
#endif
#ifndef WEAPON_HANDGRENADE
#define WEAPON_HANDGRENADE 12
#endif
#ifndef WEAPON_SATCHEL
#define WEAPON_SATCHEL 14
#endif
#ifndef WEAPON_SNARK
#define WEAPON_SNARK 15
#endif

#include <string.h>
#include <stdio.h>

#include "ammohistory.h"
#include "hud_text.h"
#include "hud_v6.h"
#include "../game_shared/weapon_spread_shared.h"
#include "guide_progress.h"
#if USE_VGUI
#include "vgui_TeamFortressViewport.h"
#endif

#include <math.h>
#include "turret_hud.h"

int CL_ButtonBits( int bResetState );
float HUD_GetFOV( void );
extern float g_flSniperAdsBlend;
extern int g_iPlayerMoveFlags;

WEAPON *gpActiveSel;	// NULL means off, 1 means just the menu bar, otherwise
						// this points to the active weapon menu item
WEAPON *gpLastSel;		// Last weapon menu selection 
static int g_iWeaponMenuDisplaySlot = -1;

client_sprite_t *GetSpriteList(client_sprite_t *pList, const char *psz, int iRes, int iCount);

WeaponsResource gWR;

int g_weaponselect = 0;

#define CROSSHAIR_BAR_MIN_LENGTH_DEFAULT "4"
#define CROSSHAIR_BAR_MAX_LENGTH_DEFAULT "14"
#define CROSSHAIR_BAR_THICKNESS_DEFAULT "1"
#define CROSSHAIR_BAR_OPACITY_DEFAULT "128"
#define CROSSHAIR_DOT_GAP_THRESHOLD_DEFAULT "2"
#define CROSSHAIR_DOT_SIZE_DEFAULT "2"
#define CROSSHAIR_COLOR_RED_DEFAULT "255"
#define CROSSHAIR_COLOR_GREEN_DEFAULT "160"
#define CROSSHAIR_COLOR_BLUE_DEFAULT "0"
#define CROSSHAIR_BAR_MIN_LENGTH_DEFAULT_INT 4
#define CROSSHAIR_BAR_MAX_LENGTH_DEFAULT_INT 14
#define CROSSHAIR_BAR_THICKNESS_DEFAULT_INT 1
#define CROSSHAIR_BAR_OPACITY_DEFAULT_INT 128
#define CROSSHAIR_DOT_GAP_THRESHOLD_DEFAULT_INT 2
#define CROSSHAIR_DOT_SIZE_DEFAULT_INT 2
#define CROSSHAIR_COLOR_RED_DEFAULT_INT 255
#define CROSSHAIR_COLOR_GREEN_DEFAULT_INT 160
#define CROSSHAIR_COLOR_BLUE_DEFAULT_INT 0
#define SCOPE_CROSSHAIR_SCALE_DEFAULT "1"
#define SCOPE_CROSSHAIR_SIZE_DEFAULT "0"
#define SCOPE_CROSSHAIR_SCREEN_FRACTION 0.90f
#define SCOPE_CROSSHAIR_FIT_PADDING 8
#define WEAPON_SPREAD_CVAR_NAME_LENGTH 64
#define WEAPON_SPREAD_CVAR_VALUE_LENGTH 16
#define WEAPON_SPREAD_CVAR_COUNT 6
#define HUD_V6_WEAPON_SLOTS 4

#define AMMO_COUNTER_OFFSET_X 10
#define AMMO_COUNTER_OFFSET_Y 10
#define AMMO_COUNTER_WIDTH 220
#define AMMO_COUNTER_HEIGHT 76
#define AMMO_COUNTER_BACKGROUND_ALPHA 245
#define AMMO_COUNTER_DIGIT_WIDTH 15
#define AMMO_COUNTER_DIGIT_HEIGHT 26
#define AMMO_COUNTER_CURRENT_X 40
#define AMMO_COUNTER_CURRENT_Y 20
#define AMMO_COUNTER_CURRENT_SCALE 1.33f
#define AMMO_COUNTER_CURRENT_ALPHA 220
#define AMMO_COUNTER_CURRENT_RED 196
#define	AMMO_COUNTER_CURRENT_GREEN 196
#define	AMMO_COUNTER_CURRENT_BLUE 196
#define AMMO_COUNTER_TOTAL_X 110
#define AMMO_COUNTER_TOTAL_Y 18
#define AMMO_COUNTER_TOTAL_SCALE 0.75f
#define AMMO_COUNTER_TOTAL_ALPHA 220
#define AMMO_COUNTER_TOTAL_RED 196
#define	AMMO_COUNTER_TOTAL_GREEN 196
#define	AMMO_COUNTER_TOTAL_BLUE 196
#define AMMO_COUNTER_ICON_X 150
#define AMMO_COUNTER_ICON_Y 20
#define AMMO_COUNTER_ICON_WIDTH 40
#define AMMO_COUNTER_ICON_HEIGHT 40
#define AMMO_COUNTER_ICON_ALPHA 255

struct WeaponSpreadClientCvarSet
{
	int weaponId;
	char minName[WEAPON_SPREAD_CVAR_NAME_LENGTH];
	char maxName[WEAPON_SPREAD_CVAR_NAME_LENGTH];
	char focusName[WEAPON_SPREAD_CVAR_NAME_LENGTH];
	char shotAddName[WEAPON_SPREAD_CVAR_NAME_LENGTH];
	char sprintMaxAddFractionName[WEAPON_SPREAD_CVAR_NAME_LENGTH];
	char adsMinAddName[WEAPON_SPREAD_CVAR_NAME_LENGTH];
	char adsMaxAddName[WEAPON_SPREAD_CVAR_NAME_LENGTH];
	char adsFocusAddName[WEAPON_SPREAD_CVAR_NAME_LENGTH];
	char adsShotAddName[WEAPON_SPREAD_CVAR_NAME_LENGTH];
	char enabledName[WEAPON_SPREAD_CVAR_NAME_LENGTH];
	char minDefault[WEAPON_SPREAD_CVAR_VALUE_LENGTH];
	char maxDefault[WEAPON_SPREAD_CVAR_VALUE_LENGTH];
	char focusDefault[WEAPON_SPREAD_CVAR_VALUE_LENGTH];
	char shotAddDefault[WEAPON_SPREAD_CVAR_VALUE_LENGTH];
	char sprintMaxAddFractionDefault[WEAPON_SPREAD_CVAR_VALUE_LENGTH];
	char adsMinAddDefault[WEAPON_SPREAD_CVAR_VALUE_LENGTH];
	char adsMaxAddDefault[WEAPON_SPREAD_CVAR_VALUE_LENGTH];
	char adsFocusAddDefault[WEAPON_SPREAD_CVAR_VALUE_LENGTH];
	char adsShotAddDefault[WEAPON_SPREAD_CVAR_VALUE_LENGTH];
	char enabledDefault[WEAPON_SPREAD_CVAR_VALUE_LENGTH];
	cvar_t *minSpread;
	cvar_t *maxSpread;
	cvar_t *focusRate;
	cvar_t *shotSpreadAdd;
	cvar_t *sprintMaxSpreadAddFraction;
	cvar_t *adsMinSpreadAdd;
	cvar_t *adsMaxSpreadAdd;
	cvar_t *adsFocusRateAdd;
	cvar_t *adsShotSpreadAddAdd;
	cvar_t *enabled;
};

static WeaponSpreadClientCvarSet g_WeaponSpreadCvars[WEAPON_SPREAD_CVAR_COUNT];

static int CrosshairGetCvarPositiveInt( const char *pszCvarName, int iDefaultValue )
{
	const float flValue = CVAR_GET_FLOAT( pszCvarName );
	const int iValue = (int)( flValue + 0.5f );

	return Q_max( 1, iValue > 0 ? iValue : iDefaultValue );
}

static int CrosshairGetCvarAlpha( const char *pszCvarName, int iDefaultValue )
{
	const float flValue = CVAR_GET_FLOAT( pszCvarName );
	const int iValue = (int)( flValue + 0.5f );
	int iAlpha = iValue;

	if( iAlpha < 0 )
		iAlpha = iDefaultValue;
	if( iAlpha < 0 )
		iAlpha = 0;
	if( iAlpha > 255 )
		iAlpha = 255;

	return iAlpha;
}

static int CrosshairGetCvarColor( const char *pszCvarName, int iDefaultValue )
{
	const float flValue = CVAR_GET_FLOAT( pszCvarName );
	if( flValue != flValue )
		return iDefaultValue;
	return Q_max( 0, Q_min( (int)( flValue + 0.5f ), 255 ) );
}

static float CrosshairGetTime()
{
	return gEngfuncs.GetClientTime();
}

static int CrosshairGetDefaultFOV()
{
	return Q_max( 90, (int)CVAR_GET_FLOAT( "default_fov" ) );
}

static float CrosshairGetCvarFloatDefault( const cvar_t *pCvar, float flDefault )
{
	return pCvar ? pCvar->value : flDefault;
}

static float CrosshairGetCvarFloatDefaultByName( const char *pszName, float flDefault )
{
	// Spread cvars are also registered by the server DLL. Resolve them for
	// each read so a save/load transition cannot leave client-side pointers
	// aimed into an unloaded server module.
	return CrosshairGetCvarFloatDefault( gEngfuncs.pfnGetCvarPointer( pszName ), flDefault );
}

static float CrosshairGetPositiveCvarFloatByName( const char *pszName, float flDefault )
{
	return WeaponSpreadMax( CrosshairGetCvarFloatDefaultByName( pszName, flDefault ), 0.0f );
}

static void CrosshairRegisterWeaponSpreadCvar( cvar_t **ppCvar, char *pszName, int iNameSize, char *pszDefault, int iDefaultSize,
	const char *pszWeaponName, const char *pszValueName, float flDefaultValue )
{
	safe_snprintf( pszName, iNameSize, "cl_spread_%s_%s", pszWeaponName, pszValueName );
	safe_snprintf( pszDefault, iDefaultSize, "%.4g", flDefaultValue );
	*ppCvar = CVAR_CREATE( pszName, pszDefault, FCVAR_ARCHIVE );
}

static void CrosshairRegisterWeaponSpreadCvarsForSlot( WeaponSpreadClientCvarSet *pSlot, int iWeaponId )
{
	const char *pszWeaponName = WeaponSpreadGetShortName( iWeaponId );
	const WeaponSpreadTuning tuning = WeaponSpreadGetTuning( iWeaponId );

	pSlot->weaponId = iWeaponId;

	CrosshairRegisterWeaponSpreadCvar( &pSlot->minSpread, pSlot->minName, sizeof( pSlot->minName ), pSlot->minDefault, sizeof( pSlot->minDefault ),
		pszWeaponName, "min", tuning.minSpread );
	CrosshairRegisterWeaponSpreadCvar( &pSlot->maxSpread, pSlot->maxName, sizeof( pSlot->maxName ), pSlot->maxDefault, sizeof( pSlot->maxDefault ),
		pszWeaponName, "max", tuning.maxSpread );
	CrosshairRegisterWeaponSpreadCvar( &pSlot->focusRate, pSlot->focusName, sizeof( pSlot->focusName ), pSlot->focusDefault, sizeof( pSlot->focusDefault ),
		pszWeaponName, "focus", tuning.focusRate );
	CrosshairRegisterWeaponSpreadCvar( &pSlot->shotSpreadAdd, pSlot->shotAddName, sizeof( pSlot->shotAddName ), pSlot->shotAddDefault, sizeof( pSlot->shotAddDefault ),
		pszWeaponName, "shot_add", tuning.shotSpreadAdd );
	CrosshairRegisterWeaponSpreadCvar( &pSlot->sprintMaxSpreadAddFraction, pSlot->sprintMaxAddFractionName, sizeof( pSlot->sprintMaxAddFractionName ),
		pSlot->sprintMaxAddFractionDefault, sizeof( pSlot->sprintMaxAddFractionDefault ), pszWeaponName, "sprint_max_add_frac", tuning.sprintMaxSpreadAddFraction );
	CrosshairRegisterWeaponSpreadCvar( &pSlot->adsMinSpreadAdd, pSlot->adsMinAddName, sizeof( pSlot->adsMinAddName ), pSlot->adsMinAddDefault, sizeof( pSlot->adsMinAddDefault ),
		pszWeaponName, "ads_min_add", tuning.ads.minSpreadAdd );
	CrosshairRegisterWeaponSpreadCvar( &pSlot->adsMaxSpreadAdd, pSlot->adsMaxAddName, sizeof( pSlot->adsMaxAddName ), pSlot->adsMaxAddDefault, sizeof( pSlot->adsMaxAddDefault ),
		pszWeaponName, "ads_max_add", tuning.ads.maxSpreadAdd );
	CrosshairRegisterWeaponSpreadCvar( &pSlot->adsFocusRateAdd, pSlot->adsFocusAddName, sizeof( pSlot->adsFocusAddName ), pSlot->adsFocusAddDefault, sizeof( pSlot->adsFocusAddDefault ),
		pszWeaponName, "ads_focus_add", tuning.ads.focusRateAdd );
	CrosshairRegisterWeaponSpreadCvar( &pSlot->adsShotSpreadAddAdd, pSlot->adsShotAddName, sizeof( pSlot->adsShotAddName ), pSlot->adsShotAddDefault, sizeof( pSlot->adsShotAddDefault ),
		pszWeaponName, "ads_shot_add", tuning.ads.shotSpreadAddAdd );
	CrosshairRegisterWeaponSpreadCvar( &pSlot->enabled, pSlot->enabledName, sizeof( pSlot->enabledName ), pSlot->enabledDefault, sizeof( pSlot->enabledDefault ),
		pszWeaponName, "enabled", ( tuning.flags & WEAPON_SPREAD_DYNAMIC_CROSSHAIR ) ? 1.0f : 0.0f );
}

static void CrosshairRegisterWeaponSpreadCvars( void )
{
	static const int weaponIds[WEAPON_SPREAD_CVAR_COUNT] =
	{
		WEAPON_GLOCK,
		WEAPON_PYTHON,
		WEAPON_TAURUS,
		WEAPON_MP5,
		WEAPON_SHOTGUN,
		WEAPON_SNIPER
	};

	for( int i = 0; i < WEAPON_SPREAD_CVAR_COUNT; ++i )
		CrosshairRegisterWeaponSpreadCvarsForSlot( &g_WeaponSpreadCvars[i], weaponIds[i] );
}

static WeaponSpreadClientCvarSet *CrosshairFindWeaponSpreadCvars( int iWeaponId )
{
	for( int i = 0; i < WEAPON_SPREAD_CVAR_COUNT; ++i )
	{
		if( g_WeaponSpreadCvars[i].weaponId == iWeaponId )
			return &g_WeaponSpreadCvars[i];
	}

	return NULL;
}

static WeaponSpreadTuning CrosshairGetWeaponSpreadTuningFromCvars( int iWeaponId )
{
	WeaponSpreadTuning tuning = WeaponSpreadGetTuning( iWeaponId );
	WeaponSpreadClientCvarSet *pCvars = CrosshairFindWeaponSpreadCvars( iWeaponId );

	if( !pCvars )
		return tuning;

	tuning.minSpread = CrosshairGetPositiveCvarFloatByName( pCvars->minName, tuning.minSpread );
	tuning.maxSpread = CrosshairGetPositiveCvarFloatByName( pCvars->maxName, tuning.maxSpread );
	tuning.focusRate = CrosshairGetPositiveCvarFloatByName( pCvars->focusName, tuning.focusRate );
	tuning.shotSpreadAdd = CrosshairGetPositiveCvarFloatByName( pCvars->shotAddName, tuning.shotSpreadAdd );
	tuning.sprintMaxSpreadAddFraction = CrosshairGetPositiveCvarFloatByName( pCvars->sprintMaxAddFractionName, tuning.sprintMaxSpreadAddFraction );
	tuning.ads.minSpreadAdd = CrosshairGetCvarFloatDefaultByName( pCvars->adsMinAddName, tuning.ads.minSpreadAdd );
	tuning.ads.maxSpreadAdd = CrosshairGetCvarFloatDefaultByName( pCvars->adsMaxAddName, tuning.ads.maxSpreadAdd );
	tuning.ads.focusRateAdd = CrosshairGetCvarFloatDefaultByName( pCvars->adsFocusAddName, tuning.ads.focusRateAdd );
	tuning.ads.shotSpreadAddAdd = CrosshairGetCvarFloatDefaultByName( pCvars->adsShotAddName, tuning.ads.shotSpreadAddAdd );

	if( CrosshairGetCvarFloatDefaultByName( pCvars->enabledName, ( tuning.flags & WEAPON_SPREAD_DYNAMIC_CROSSHAIR ) ? 1.0f : 0.0f ) > 0.0f )
		tuning.flags |= WEAPON_SPREAD_DYNAMIC_CROSSHAIR;
	else
		tuning.flags &= ~WEAPON_SPREAD_DYNAMIC_CROSSHAIR;

	return tuning;
}

static bool CrosshairWeaponUsesDynamicSpread( int iWeaponId )
{
	return ( CrosshairGetWeaponSpreadTuningFromCvars( iWeaponId ).flags & WEAPON_SPREAD_DYNAMIC_CROSSHAIR ) != 0;
}

static bool CrosshairIsSprintActive()
{
	cl_entity_t *pPlayer = gEngfuncs.GetLocalPlayer();

	if( !pPlayer )
		return false;

	if( !( CL_ButtonBits( 0 ) & IN_RUN ) || !( CL_ButtonBits( 0 ) & IN_FORWARD ) )
		return false;

	if( g_iPlayerMoveFlags & PM_PLAYER_SPRINT_DISABLED )
		return false;

	if( pPlayer->curstate.onground == -1 || pPlayer->curstate.usehull == 1 )
		return false;

	return true;
}

static bool CrosshairIsADSActive()
{
	const int iDefaultFOV = CrosshairGetDefaultFOV();
	const float flTargetFOV = HUD_GetFOV();
	const int iTargetFOV = ( flTargetFOV <= 0.0f ) ? iDefaultFOV : (int)( flTargetFOV + 0.5f );

	return iTargetFOV < iDefaultFOV;
}

static bool CrosshairShouldUseScopeOverlay( WEAPON *pWeapon )
{
	if( !pWeapon || g_flSniperAdsBlend <= 0.0f )
		return false;

	// These historic client IDs now belong to AWP and G3SG1.
	if( pWeapon->iId != WEAPON_SNIPER && pWeapon->iId != WEAPON_TFCSNIPER )
		return false;

	return pWeapon->hZoomedCrosshair != 0;
}

static void CrosshairClearEngineOverlay( void )
{
	wrect_t nullrc = {0,};

	SetCrosshair( 0, nullrc, 0, 0, 0 );
}

static int CrosshairComputeDynamicBarLength( float flSpread )
{
	const int iMinLength = CrosshairGetCvarPositiveInt( "hud_crosshair_bar_min_length", CROSSHAIR_BAR_MIN_LENGTH_DEFAULT_INT );
	int iMaxLength = CrosshairGetCvarPositiveInt( "hud_crosshair_bar_max_length", CROSSHAIR_BAR_MAX_LENGTH_DEFAULT_INT );
	const float flMinLengthSpread = 0.0f;
	const float flMaxLengthSpread = 0.15f;
	const float flRange = flMaxLengthSpread - flMinLengthSpread;
	const float flSpreadFraction = WeaponSpreadClamp( ( flSpread - flMinLengthSpread ) / flRange, 0.0f, 1.0f );

	if( iMaxLength < iMinLength )
		iMaxLength = iMinLength;

	return iMinLength + (int)( (float)( iMaxLength - iMinLength ) * flSpreadFraction + 0.5f );
}

static int CrosshairGetSpriteWidth( int iSprite )
{
	int iWidth = gHUD.GetSpriteLogicalWidth( iSprite );
	if( iWidth <= 0 )
	{
		const wrect_t& rect = gHUD.GetSpriteRect( iSprite );
		iWidth = rect.right - rect.left;
	}

	return iWidth;
}

static int CrosshairGetSpriteHeight( int iSprite )
{
	int iHeight = gHUD.GetSpriteLogicalHeight( iSprite );
	if( iHeight <= 0 )
	{
		const wrect_t& rect = gHUD.GetSpriteRect( iSprite );
		iHeight = rect.bottom - rect.top;
	}

	return iHeight;
}

static void CrosshairDrawSpriteWeighted( int iSprite, int iX, int iY, int iWidth, int iHeight, int iFlags, int r, int g, int b, int iAlpha, float flWeight )
{
	if( flWeight <= 0.0f || iAlpha <= 0 )
		return;

	if( flWeight > 1.0f )
		flWeight = 1.0f;

	const int iWeightedAlpha = (int)( (float)iAlpha * flWeight + 0.5f );

	if( iWeightedAlpha <= 0 )
		return;

	gHUD.DrawSpriteTransformed( iSprite, iX, iY, iWidth, iHeight, iFlags, r, g, b, iWeightedAlpha );
}

static void CrosshairDrawSpriteSubpixelX( int iSprite, float flX, int iY, int iWidth, int iHeight, int iFlags, int r, int g, int b, int iAlpha )
{
	const int iBaseX = (int)floorf( flX );
	const float flFrac = flX - (float)iBaseX;

	if( flFrac <= 0.001f )
	{
		CrosshairDrawSpriteWeighted( iSprite, iBaseX, iY, iWidth, iHeight, iFlags, r, g, b, iAlpha, 1.0f );
		return;
	}

	CrosshairDrawSpriteWeighted( iSprite, iBaseX, iY, iWidth, iHeight, iFlags, r, g, b, iAlpha, 1.0f - flFrac );
	CrosshairDrawSpriteWeighted( iSprite, iBaseX + 1, iY, iWidth, iHeight, iFlags, r, g, b, iAlpha, flFrac );
}

static void CrosshairDrawSpriteSubpixelY( int iSprite, int iX, float flY, int iWidth, int iHeight, int iFlags, int r, int g, int b, int iAlpha )
{
	const int iBaseY = (int)floorf( flY );
	const float flFrac = flY - (float)iBaseY;

	if( flFrac <= 0.001f )
	{
		CrosshairDrawSpriteWeighted( iSprite, iX, iBaseY, iWidth, iHeight, iFlags, r, g, b, iAlpha, 1.0f );
		return;
	}

	CrosshairDrawSpriteWeighted( iSprite, iX, iBaseY, iWidth, iHeight, iFlags, r, g, b, iAlpha, 1.0f - flFrac );
	CrosshairDrawSpriteWeighted( iSprite, iX, iBaseY + 1, iWidth, iHeight, iFlags, r, g, b, iAlpha, flFrac );
}

static void CrosshairDrawDynamicBars( CHudAmmo *pAmmo, WEAPON *pWeapon, float flSpread )
{
	if( !pWeapon || !CrosshairWeaponUsesDynamicSpread( pWeapon->iId ) || CrosshairShouldUseScopeOverlay( pWeapon ) )
		return;

	if( !pAmmo || pAmmo->GetCrosshairLeafSpriteIndex() < 0 )
		return;

	const int iCenterX = ScreenWidth / 2;
	const int iCenterY = ScreenHeight / 2;
	const float flDegToRad = 0.01745329252f;
	const int iReferenceFOV = CrosshairGetDefaultFOV();
	const float flFovX = (float)( iReferenceFOV * flDegToRad );
	const float flHalfTanX = tanf( flFovX * 0.5f );
	const float flAspect = ( ScreenHeight > 0 ) ? ( (float)ScreenWidth / (float)ScreenHeight ) : 1.0f;
	const float flFovY = 2.0f * atanf( flHalfTanX / flAspect );
	const float flPixelsPerUnitX = ( ScreenWidth * 0.5f ) / WeaponSpreadMax( tanf( flFovX * 0.5f ), 0.001f );
	const float flPixelsPerUnitY = ( ScreenHeight * 0.5f ) / WeaponSpreadMax( tanf( flFovY * 0.5f ), 0.001f );
	const float flPixelSpread = flSpread * ( ( flPixelsPerUnitX + flPixelsPerUnitY ) * 0.20f );
	const float flGap = flPixelSpread;
	const int iLength = CrosshairComputeDynamicBarLength( flSpread );
	const int iCrosshairLeaf = pAmmo->GetCrosshairLeafSpriteIndex();
	const int iCrosshairDot = pAmmo->GetCrosshairDotSpriteIndex();
	const int iThickness = CrosshairGetCvarPositiveInt( "hud_crosshair_bar_thickness", CROSSHAIR_BAR_THICKNESS_DEFAULT_INT );
	const int iAlpha = CrosshairGetCvarAlpha( "hud_crosshair_bar_opacity", CROSSHAIR_BAR_OPACITY_DEFAULT_INT );
	const int iDotGapThreshold = CrosshairGetCvarPositiveInt( "hud_crosshair_dot_gap_threshold", CROSSHAIR_DOT_GAP_THRESHOLD_DEFAULT_INT );
	const int iHalfThickness = iThickness / 2;
	const int r = CrosshairGetCvarColor(
		"hud_crosshair_color_red", CROSSHAIR_COLOR_RED_DEFAULT_INT );
	const int g = CrosshairGetCvarColor(
		"hud_crosshair_color_green", CROSSHAIR_COLOR_GREEN_DEFAULT_INT );
	const int b = CrosshairGetCvarColor(
		"hud_crosshair_color_blue", CROSSHAIR_COLOR_BLUE_DEFAULT_INT );

	if( iCrosshairDot >= 0 && flGap <= (float)iDotGapThreshold )
	{
		const int iDotSize = CrosshairGetCvarPositiveInt( "hud_crosshair_dot_size", CROSSHAIR_DOT_SIZE_DEFAULT_INT );
		const int iDotWidth = iDotSize;
		const int iDotHeight = iDotSize;

		gHUD.DrawSpriteScaled( iCrosshairDot, iCenterX - ( iDotWidth / 2 ), iCenterY - ( iDotHeight / 2 ), iDotWidth, iDotHeight, r, g, b, iAlpha );
		return;
	}

	CrosshairDrawSpriteSubpixelX( iCrosshairLeaf, (float)iCenterX - flGap - (float)iLength, iCenterY - iHalfThickness, iLength, iThickness, HUDSPR_ROT_180, r, g, b, iAlpha );
	CrosshairDrawSpriteSubpixelX( iCrosshairLeaf, (float)iCenterX + flGap, iCenterY - iHalfThickness, iLength, iThickness, HUDSPR_ROT_0, r, g, b, iAlpha );
	CrosshairDrawSpriteSubpixelY( iCrosshairLeaf, iCenterX - iHalfThickness, (float)iCenterY - flGap - (float)iLength, iThickness, iLength, HUDSPR_ROT_270, r, g, b, iAlpha );
	CrosshairDrawSpriteSubpixelY( iCrosshairLeaf, iCenterX - iHalfThickness, (float)iCenterY + flGap, iThickness, iLength, HUDSPR_ROT_90, r, g, b, iAlpha );
}

// Mounted gun: the spread bars at the gun's cone, warming from the crosshair
// colour to orange with barrel heat; red and blinking while overheated.
static void CrosshairDrawTurret( CHudAmmo *pAmmo )
{
	if( !pAmmo || pAmmo->GetCrosshairLeafSpriteIndex() < 0 )
		return;
	const int iCenterX = ScreenWidth / 2;
	const int iCenterY = ScreenHeight / 2;
	const float flDegToRad = 0.01745329252f;
	const float flFovX = (float)( CrosshairGetDefaultFOV() * flDegToRad );
	const float flHalfTanX = tanf( flFovX * 0.5f );
	const float flAspect = ( ScreenHeight > 0 ) ? ( (float)ScreenWidth / (float)ScreenHeight ) : 1.0f;
	const float flFovY = 2.0f * atanf( flHalfTanX / flAspect );
	const float flPixelsPerUnitX = ( ScreenWidth * 0.5f ) / WeaponSpreadMax( flHalfTanX, 0.001f );
	const float flPixelsPerUnitY = ( ScreenHeight * 0.5f ) / WeaponSpreadMax( tanf( flFovY * 0.5f ), 0.001f );
	const float flGap = Q_max( 3.0f, g_Turret.spread * ( ( flPixelsPerUnitX + flPixelsPerUnitY ) * 0.20f ));
	const int iLength = CrosshairComputeDynamicBarLength( g_Turret.spread ) + 2;
	const int iLeaf = pAmmo->GetCrosshairLeafSpriteIndex();
	const int iThickness = CrosshairGetCvarPositiveInt( "hud_crosshair_bar_thickness", CROSSHAIR_BAR_THICKNESS_DEFAULT_INT );
	const int iHalfThickness = iThickness / 2;
	int iAlpha = CrosshairGetCvarAlpha( "hud_crosshair_bar_opacity", CROSSHAIR_BAR_OPACITY_DEFAULT_INT );
	int r = CrosshairGetCvarColor( "hud_crosshair_color_red", CROSSHAIR_COLOR_RED_DEFAULT_INT );
	int g = CrosshairGetCvarColor( "hud_crosshair_color_green", CROSSHAIR_COLOR_GREEN_DEFAULT_INT );
	int b = CrosshairGetCvarColor( "hud_crosshair_color_blue", CROSSHAIR_COLOR_BLUE_DEFAULT_INT );
	if( g_Turret.overheated )
	{
		r = 230; g = 40; b = 30;
		const float blink = 0.5f + 0.5f * sinf( CrosshairGetTime() * 14.0f );
		iAlpha = (int)( iAlpha * ( 0.35f + 0.65f * blink ));
	}
	else if( g_Turret.heat > 0.4f )
	{
		const float k = Q_min( 1.0f, ( g_Turret.heat - 0.4f ) / 0.6f );
		r = (int)( r + ( 255 - r ) * k );
		g = (int)( g + ( 120 - g ) * k );
		b = (int)( b + ( 30 - b ) * k );
	}
	CrosshairDrawSpriteSubpixelX( iLeaf, (float)iCenterX - flGap - (float)iLength, iCenterY - iHalfThickness, iLength, iThickness, HUDSPR_ROT_180, r, g, b, iAlpha );
	CrosshairDrawSpriteSubpixelX( iLeaf, (float)iCenterX + flGap, iCenterY - iHalfThickness, iLength, iThickness, HUDSPR_ROT_0, r, g, b, iAlpha );
	CrosshairDrawSpriteSubpixelY( iLeaf, iCenterX - iHalfThickness, (float)iCenterY - flGap - (float)iLength, iThickness, iLength, HUDSPR_ROT_270, r, g, b, iAlpha );
	CrosshairDrawSpriteSubpixelY( iLeaf, iCenterX - iHalfThickness, (float)iCenterY + flGap, iThickness, iLength, HUDSPR_ROT_90, r, g, b, iAlpha );
}

static void UpdateWeaponHistoryGap( const wrect_t& rect )
{
	const int height = rect.bottom - rect.top;
	if( height > 0 )
	{
		gHR.iHistoryGap = Q_max( gHR.iHistoryGap, height );
	}
}

static void BuildWeaponManifestId( const char *weaponName, const char *assetName, char *outId, size_t outIdSize )
{
	if( !outId || outIdSize == 0 )
	{
		return;
	}

	outId[0] = '\0';

	if( !weaponName || !weaponName[0] || !assetName || !assetName[0] )
	{
		return;
	}

	snprintf( outId, outIdSize, "weapon/%s/%s", weaponName, assetName );
}

static void BuildAmmoManifestId( const char *ammoName, char *outId, size_t outIdSize )
{
	if( !outId || outIdSize == 0 )
	{
		return;
	}

	outId[0] = '\0';

	if( !ammoName || !ammoName[0] )
	{
		return;
	}

	snprintf( outId, outIdSize, "ammo/%s", ammoName );
}

static void FillWeaponLogicalRect( const wrect_t& rect, const HudAssetEntry *entry, wrect_t& logicalRect )
{
	logicalRect.left = 0;
	logicalRect.top = 0;
	logicalRect.right = entry && entry->logicalWidth > 0 ? entry->logicalWidth : ( rect.right - rect.left );
	logicalRect.bottom = entry && entry->logicalHeight > 0 ? entry->logicalHeight : ( rect.bottom - rect.top );
}

static void UpdateWeaponHistoryGap( const wrect_t& rect, const wrect_t& logicalRect )
{
	const int height = WeaponHudSpriteHeight( rect, logicalRect );
	if( height > 0 )
	{
		gHR.iHistoryGap = Q_max( gHR.iHistoryGap, height );
	}
}

static void FillAmmoLogicalRect( const wrect_t& rect, const HudAssetEntry *entry, wrect_t& logicalRect )
{
	FillWeaponLogicalRect( rect, entry, logicalRect );
}

static void TryLoadWeaponSharedManifestSprite( const HudAssetEntry *entries, int count, const char *weaponName, const char *assetName, HSPRITE& sprite, wrect_t& rect, wrect_t& logicalRect, int& preserveColor )
{
	if( sprite || !entries || count <= 0 )
	{
		return;
	}

	char manifestId[256];
	BuildWeaponManifestId( weaponName, assetName, manifestId, sizeof( manifestId ) );

	const HudAssetEntry *entry = Hud_FindAssetManifestEntryById( entries, count, manifestId );
	if( !entry )
	{
		return;
	}

	HSPRITE loadedSprite = 0;
	wrect_t loadedRect;
	memset( &loadedRect, 0, sizeof( loadedRect ) );

	if( Hud_LoadManifestSpriteById( entries, count, manifestId, &loadedSprite, &loadedRect ) )
	{
		sprite = loadedSprite;
		rect = loadedRect;
		FillWeaponLogicalRect( rect, entry, logicalRect );
		preserveColor = entry->preserveColor;
		UpdateWeaponHistoryGap( rect, logicalRect );
	}
}

static void TryLoadAmmoManifestSprite( const HudAssetEntry *entries, int count, AMMO_SPRITE& ammoSprite )
{
	if( ammoSprite.hSprite || !entries || count <= 0 || !ammoSprite.szName[0] )
	{
		return;
	}

	char manifestId[256];
	BuildAmmoManifestId( ammoSprite.szName, manifestId, sizeof( manifestId ) );

	const HudAssetEntry *entry = Hud_FindAssetManifestEntryById( entries, count, manifestId );
	if( !entry )
	{
		return;
	}

	HSPRITE loadedSprite = 0;
	wrect_t loadedRect;
	memset( &loadedRect, 0, sizeof( loadedRect ) );

	if( Hud_LoadManifestSpriteById( entries, count, manifestId, &loadedSprite, &loadedRect ) )
	{
		ammoSprite.hSprite = loadedSprite;
		ammoSprite.rc = loadedRect;
		FillAmmoLogicalRect( loadedRect, entry, ammoSprite.rcLogical );
		ammoSprite.bPreserveColor = entry->preserveColor;
		UpdateWeaponHistoryGap( ammoSprite.rc, ammoSprite.rcLogical );
	}
}

static void DrawWeaponHudSprite( HSPRITE sprite, const wrect_t& rect, const wrect_t& logicalRect, int preserveColor, int x, int y, int r, int g, int b, int a, int forcedWidth = 0, int forcedHeight = 0 )
{
	if( !sprite )
	{
		return;
	}

	if( preserveColor )
	{
		const int iDerivedAlpha = Q_max( r, Q_max( g, b ) );
		a = Q_min( a, iDerivedAlpha > 0 ? iDerivedAlpha : 255 );
		r = g = b = 255;
	}

	int width = forcedWidth > 0 ? forcedWidth : WeaponHudSpriteWidth( rect, logicalRect );
	int height = forcedHeight > 0 ? forcedHeight : WeaponHudSpriteHeight( rect, logicalRect );

	SPR_DrawTrans( sprite, 0, x, y, width, height, &rect, HUDSPR_ROT_0, r, g, b, a );
	HUD_ResetRenderState();
}

static int CrosshairGetScopeCrosshairMaxDimension( void )
{
	const int iExplicitSize = (int)( CVAR_GET_FLOAT( "hud_scope_crosshair_size" ) + 0.5f );
	if( iExplicitSize > 0 )
	{
		return iExplicitSize;
	}

	float flScale = CVAR_GET_FLOAT( "hud_scope_crosshair_scale" );
	if( flScale <= 0.0f )
	{
		flScale = 1.0f;
	}
	if( flScale > 4.0f )
	{
		flScale = 4.0f;
	}

	return Q_max( 1, (int)( (float)ScreenHeight * SCOPE_CROSSHAIR_SCREEN_FRACTION * flScale + 0.5f ) + SCOPE_CROSSHAIR_FIT_PADDING );
}

static void CrosshairComputeScopeOverlayRect( const WEAPON *pWeapon, int& x, int& y, int& width, int& height )
{
	x = ScreenWidth / 2;
	y = ScreenHeight / 2;
	width = 0;
	height = 0;

	if( !pWeapon )
	{
		return;
	}

	const int sourceWidth = WeaponHudSpriteWidth( pWeapon->rcZoomedCrosshair, pWeapon->rcZoomedCrosshairLogical );
	const int sourceHeight = WeaponHudSpriteHeight( pWeapon->rcZoomedCrosshair, pWeapon->rcZoomedCrosshairLogical );
	const int maxDimension = CrosshairGetScopeCrosshairMaxDimension();

	if( sourceWidth <= 0 || sourceHeight <= 0 || maxDimension <= 0 )
	{
		return;
	}

	if( sourceWidth >= sourceHeight )
	{
		width = maxDimension;
		height = Q_max( 1, ( sourceHeight * maxDimension + ( sourceWidth / 2 ) ) / sourceWidth );
	}
	else
	{
		height = maxDimension;
		width = Q_max( 1, ( sourceWidth * maxDimension + ( sourceHeight / 2 ) ) / sourceHeight );
	}

	x = ( ScreenWidth - width ) / 2;
	y = ( ScreenHeight - height ) / 2;
}

static void CrosshairDrawScopeOverlay( WEAPON *pWeapon )
{
	if( !CrosshairShouldUseScopeOverlay( pWeapon ) )
	{
		return;
	}

	float flBlend = g_flSniperAdsBlend;
	if( flBlend <= 0.0f )
	{
		return;
	}
	if( flBlend > 1.0f )
	{
		flBlend = 1.0f;
	}

	int x, y, width, height;
	CrosshairComputeScopeOverlayRect( pWeapon, x, y, width, height );
	if( width <= 0 || height <= 0 )
	{
		return;
	}

	const int alpha = (int)( flBlend * 255.0f + 0.5f );
	if( alpha <= 0 )
	{
		return;
	}

	int r = 255;
	int g = 255;
	int b = 255;
	if( gHUD.m_iHideHUDDisplay & HIDEHUD_NOHEV )
	{
		g = 16;
		b = 16;
	}

	DrawWeaponHudSprite(
		pWeapon->hZoomedCrosshair,
		pWeapon->rcZoomedCrosshair,
		pWeapon->rcZoomedCrosshairLogical,
		pWeapon->bZoomedCrosshairPreserveColor,
		x,
		y,
		r,
		g,
		b,
		alpha,
		width,
		height );
}

static int ComputeScaledSpriteHeightForWidth( int spriteWidth, int spriteHeight, int targetWidth )
{
	if( spriteWidth <= 0 || spriteHeight <= 0 || targetWidth <= 0 )
	{
		return 0;
	}

	return Q_max( 1, ( spriteHeight * targetWidth + ( spriteWidth / 2 ) ) / spriteWidth );
}

static int GetHudSpriteWidth( int spriteIndex )
{
	int width = gHUD.GetSpriteLogicalWidth( spriteIndex );
	if( width <= 0 )
	{
		const wrect_t& rect = gHUD.GetSpriteRect( spriteIndex );
		width = rect.right - rect.left;
	}

	return width;
}

static int GetHudSpriteHeight( int spriteIndex )
{
	int height = gHUD.GetSpriteLogicalHeight( spriteIndex );
	if( height <= 0 )
	{
		const wrect_t& rect = gHUD.GetSpriteRect( spriteIndex );
		height = rect.bottom - rect.top;
	}

	return height;
}

static void ComputeContainedRect( int contentWidth, int contentHeight, int boundsX, int boundsY, int boundsWidth, int boundsHeight, float scale, int& outX, int& outY, int& outWidth, int& outHeight, bool clampToBounds = true )
{
	outX = boundsX;
	outY = boundsY;
	outWidth = 0;
	outHeight = 0;

	if( contentWidth <= 0 || contentHeight <= 0 || boundsWidth <= 0 || boundsHeight <= 0 )
	{
		return;
	}

	const float fScaleX = (float)boundsWidth / (float)contentWidth;
	const float fScaleY = (float)boundsHeight / (float)contentHeight;
	float fScale = fScaleX < fScaleY ? fScaleX : fScaleY;
	if( scale > 0.0f )
	{
		fScale *= scale;
	}

	int width = (int)( contentWidth * fScale + 0.5f );
	int height = (int)( contentHeight * fScale + 0.5f );
	if( clampToBounds )
	{
		width = Q_min( width, boundsWidth );
		height = Q_min( height, boundsHeight );
	}
	width = Q_max( 1, width );
	height = Q_max( 1, height );

	outWidth = width;
	outHeight = height;
	outX = boundsX + ( boundsWidth - width ) / 2;
	outY = boundsY + ( boundsHeight - height ) / 2;
}

static int ScaleWeaponSelectMenuValue( int value, float scale )
{
	if( value <= 0 )
	{
		return 0;
	}

	return Q_max( 1, (int)( (float)value * scale + 0.5f ) );
}

static int ScaleWeaponSelectMenuCoordinate( float value, float scale )
{
	const float scaledValue = value * scale;
	return (int)( scaledValue + ( scaledValue >= 0.0f ? 0.5f : -0.5f ) );
}

static float GetWeaponSelectMenuElementScale( const char *cvarName )
{
	float scale = CVAR_GET_FLOAT( cvarName );
	if( scale < 0.0f )
	{
		scale = 0.0f;
	}
	if( scale > 4.0f )
	{
		scale = 4.0f;
	}

	return scale;
}

static float GetWeaponSelectMenuScale( void )
{
	float scale = CVAR_GET_FLOAT( "hud_weaponselect_scale" );
	if( scale < 0.5f )
	{
		scale = 0.5f;
	}
	if( scale > 2.0f )
	{
		scale = 2.0f;
	}

	return scale;
}

// Element coordinates are center points in the unscaled 170x45 weapon card.
static const int WEAPON_MENU_AMMO_COUNT_BASE_HEIGHT = 35;
static const int WEAPON_MENU_AMMO_ICON_BASE_SIZE = 24;
static const int WEAPON_MENU_NO_AMMO_WEAPON_ALPHA = 105;

static void DrawAmmoCounterDigitSlot( const int *digitSprites, int widgetX, int widgetY, int digit, int slotX, int slotY, int width, int height, int r, int g, int b, int alpha )
{
	if( !digitSprites || digit < 0 || digit > 9 || width <= 0 || height <= 0 || alpha <= 0 )
	{
		return;
	}

	const int spriteIndex = digitSprites[digit];
	if( spriteIndex < 0 )
	{
		return;
	}

	SPR_DrawTrans(
		gHUD.GetSprite( spriteIndex ),
		0,
		widgetX + slotX,
		widgetY + slotY,
		width,
		height,
		&gHUD.GetSpriteRect( spriteIndex ),
		HUDSPR_ROT_0,
		r,
		g,
		b,
		alpha );
	HUD_ResetRenderState();
}

static void DrawAmmoCounterDigits(
	const int *digitSprites,
	int widgetX,
	int widgetY,
	int value,
	int groupX,
	int groupY,
	float scale,
	int r,
	int g,
	int b,
	int alpha,
	bool centerInBox = false )
{
	if( value < 0 )
	{
		return;
	}

	if( value > 999 )
	{
		value = 999;
	}

	if( scale <= 0.0f )
	{
		return;
	}

	const int digitWidth = Q_max( 1, (int)( (float)AMMO_COUNTER_DIGIT_WIDTH * scale + 0.5f ) );
	const int digitHeight = Q_max( 1, (int)( (float)AMMO_COUNTER_DIGIT_HEIGHT * scale + 0.5f ) );
	const int digitCount = value >= 100 ? 3 : 2;
	const int boxWidth = digitWidth * 3;
	const int textWidth = digitWidth * digitCount;
	const int centeredOffset = centerInBox ? ( boxWidth - textWidth ) / 2 : 0;
	const int slot100X = groupX + centeredOffset;
	const int slot10X = centerInBox ? ( groupX + centeredOffset + ( value >= 100 ? digitWidth : 0 ) ) : ( groupX + digitWidth );
	const int slot1X = centerInBox ? ( slot10X + digitWidth ) : ( groupX + ( digitWidth * 2 ) );

	if( value >= 100 )
	{
		DrawAmmoCounterDigitSlot( digitSprites, widgetX, widgetY, ( value / 100 ) % 10, slot100X, groupY, digitWidth, digitHeight, r, g, b, alpha );
	}

	DrawAmmoCounterDigitSlot( digitSprites, widgetX, widgetY, ( value / 10 ) % 10, slot10X, groupY, digitWidth, digitHeight, r, g, b, alpha );
	DrawAmmoCounterDigitSlot( digitSprites, widgetX, widgetY, value % 10, slot1X, groupY, digitWidth, digitHeight, r, g, b, alpha );
}

static void DrawAmmoCounterSprite( int spriteIndex, int x, int y, int width, int height )
{
	if( spriteIndex < 0 || width <= 0 || height <= 0 )
	{
		return;
	}

	SPR_DrawTrans(
		gHUD.GetSprite( spriteIndex ),
		0,
		x,
		y,
		width,
		height,
		&gHUD.GetSpriteRect( spriteIndex ),
		HUDSPR_ROT_0,
		255,
		255,
		255,
		AMMO_COUNTER_BACKGROUND_ALPHA );
	HUD_ResetRenderState();
}

static void DrawAmmoCounterIcon( WEAPON *pWeapon, int widgetX, int widgetY )
{
	if( !pWeapon || !pWeapon->hAmmo )
	{
		return;
	}

	const int sourceWidth = WeaponHudSpriteWidth( pWeapon->rcAmmo, pWeapon->rcAmmoLogical );
	const int sourceHeight = WeaponHudSpriteHeight( pWeapon->rcAmmo, pWeapon->rcAmmoLogical );
	int iconX, iconY, iconWidth, iconHeight;

	ComputeContainedRect(
		sourceWidth,
		sourceHeight,
		widgetX + AMMO_COUNTER_ICON_X,
		widgetY + AMMO_COUNTER_ICON_Y,
		AMMO_COUNTER_ICON_WIDTH,
		AMMO_COUNTER_ICON_HEIGHT,
		1.0f,
		iconX,
		iconY,
		iconWidth,
		iconHeight );

	if( iconWidth <= 0 || iconHeight <= 0 )
	{
		return;
	}

	SPR_DrawTrans(
		pWeapon->hAmmo,
		0,
		iconX,
		iconY,
		iconWidth,
		iconHeight,
		&pWeapon->rcAmmo,
		HUDSPR_ROT_0,
		255,
		255,
		255,
		AMMO_COUNTER_ICON_ALPHA );
	HUD_ResetRenderState();
}

static void DrawWeaponMenuSpriteLayer( HSPRITE sprite, const wrect_t& rect, const wrect_t& logicalRect, int preserveColor, int drawX, int drawY, int drawWidth, int drawHeight, int yOffset, int alpha )
{
	if( !sprite )
	{
		return;
	}

	DrawWeaponHudSprite( sprite, rect, logicalRect, preserveColor, drawX, drawY + yOffset, 255, 255, 255, alpha, drawWidth, drawHeight );
}

static void ComputeWeaponMenuIconRect( WEAPON *pWeapon, int x, int y, int cardWidth, int cardHeight, float iconScale, float menuScale, int& drawX, int& drawY, int& drawWidth, int& drawHeight )
{
	drawX = x;
	drawY = y;
	drawWidth = 0;
	drawHeight = 0;

	if( !pWeapon || !pWeapon->hMenuIcon )
	{
		return;
	}

	const int sourceWidth = WeaponHudSpriteWidth( pWeapon->rcMenuIcon, pWeapon->rcMenuIconLogical );
	const int sourceHeight = WeaponHudSpriteHeight( pWeapon->rcMenuIcon, pWeapon->rcMenuIconLogical );
	const int paddingX = ScaleWeaponSelectMenuValue( 10, menuScale );
	const int paddingY = ScaleWeaponSelectMenuValue( 6, menuScale );
	const int boundsX = x + paddingX;
	const int boundsY = y + paddingY;
	const int boundsWidth = Q_max( 1, cardWidth - ( paddingX * 2 ) );
	const int boundsHeight = Q_max( 1, cardHeight - ( paddingY * 2 ) );

	ComputeContainedRect( sourceWidth, sourceHeight, boundsX, boundsY, boundsWidth, boundsHeight, iconScale, drawX, drawY, drawWidth, drawHeight, false );
}

static void DrawWeaponMenuIcon( WEAPON *pWeapon, int x, int y, int cardWidth, int cardHeight, bool bSelected, bool bDimmed, float menuScale )
{
	if( !pWeapon || !pWeapon->hMenuIcon )
	{
		return;
	}

	const float selectedScale = 1.1f;
	const float iconScale = bSelected ? selectedScale : 1.0f;
	const int iconOffsetY = bSelected ? -ScaleWeaponSelectMenuValue( 2, menuScale ) : 0;

	int drawX, drawY, drawWidth, drawHeight;
	ComputeWeaponMenuIconRect( pWeapon, x, y, cardWidth, cardHeight, iconScale, menuScale, drawX, drawY, drawWidth, drawHeight );
	if( drawWidth <= 0 || drawHeight <= 0 )
	{
		return;
	}

	const int alpha = bDimmed ? WEAPON_MENU_NO_AMMO_WEAPON_ALPHA : 255;
	DrawWeaponMenuSpriteLayer( pWeapon->hMenuIcon, pWeapon->rcMenuIcon, pWeapon->rcMenuIconLogical, pWeapon->bMenuIconPreserveColor, drawX, drawY, drawWidth, drawHeight, iconOffsetY, alpha );
}

static bool WeaponMenuHasUsableAmmo( const WEAPON *pWeapon )
{
	if( !pWeapon )
	{
		return false;
	}

	const bool usesPrimaryAmmo = pWeapon->iAmmoType > 0;
	const bool usesSecondaryAmmo = pWeapon->iAmmo2Type > 0;
	if( !usesPrimaryAmmo && !usesSecondaryAmmo )
	{
		return true;
	}

	if( pWeapon->iClip > 0 )
	{
		return true;
	}
	if( usesPrimaryAmmo && gWR.CountAmmo( pWeapon->iAmmoType ) > 0 )
	{
		return true;
	}
	if( usesSecondaryAmmo && gWR.CountAmmo( pWeapon->iAmmo2Type ) > 0 )
	{
		return true;
	}

	return false;
}

static bool WeaponMenuShouldRememberCard( const WEAPON *pWeapon )
{
	if( !pWeapon )
	{
		return false;
	}

	return pWeapon->iId == WEAPON_HANDGRENADE ||
		pWeapon->iId == WEAPON_SATCHEL ||
		pWeapon->iId == WEAPON_SNARK;
}

static bool WeaponMenuCanSelect( WEAPON *pWeapon )
{
	if( !pWeapon || pWeapon->iId <= 0 || pWeapon->iId >= MAX_WEAPONS )
	{
		return false;
	}

	if( !( gHUD.m_iWeaponBits & ( 1 << pWeapon->iId ) ) )
	{
		return false;
	}

	if( pWeapon->iSlot < 0 || pWeapon->iSlot >= HUD_V6_WEAPON_SLOTS )
	{
		return false;
	}

	return gWR.HasAmmo( pWeapon ) != 0;
}

void WeaponsResource::PickupWeapon( WEAPON *pWeapon )
{
	if( !pWeapon || pWeapon->iSlot < 0 || pWeapon->iSlot > MAX_WEAPON_SLOTS ||
		pWeapon->iSlotPos < 0 || pWeapon->iSlotPos > MAX_WEAPON_POSITIONS )
	{
		return;
	}

	rgSlots[pWeapon->iSlot][pWeapon->iSlotPos] = pWeapon;
	if( WeaponMenuShouldRememberCard( pWeapon ) )
	{
		iRememberedWeaponBits |= 1 << pWeapon->iId;
	}
}

void WeaponsResource::DropWeapon( WEAPON *pWeapon )
{
	if( !pWeapon || pWeapon->iSlot < 0 || pWeapon->iSlot > MAX_WEAPON_SLOTS ||
		pWeapon->iSlotPos < 0 || pWeapon->iSlotPos > MAX_WEAPON_POSITIONS )
	{
		return;
	}

	if( iRememberedWeaponBits & ( 1 << pWeapon->iId ) )
	{
		return;
	}

	rgSlots[pWeapon->iSlot][pWeapon->iSlotPos] = NULL;
}

static bool GetWeaponMenuAmmoStateInfo( const WEAPON *pWeapon, int& ammoType, int& maxAmmo )
{
	ammoType = -1;
	maxAmmo = -1;

	if( !pWeapon )
	{
		return false;
	}

	if( pWeapon->iAmmoType > 0 && pWeapon->iMax1 > 0 )
	{
		ammoType = pWeapon->iAmmoType;
		maxAmmo = pWeapon->iMax1;
		return true;
	}

	if( pWeapon->iAmmo2Type > 0 && pWeapon->iMax2 > 0 )
	{
		ammoType = pWeapon->iAmmo2Type;
		maxAmmo = pWeapon->iMax2;
		return true;
	}

	return false;
}

static int GetWeaponMenuAmmoCountFrame( const WEAPON *pWeapon )
{
	int ammoType;
	int maxAmmo;
	if( !GetWeaponMenuAmmoStateInfo( pWeapon, ammoType, maxAmmo ) )
	{
		return -1;
	}

	const int frameCount = CHudAmmo::WEAPON_SELECT_AMMO_COUNT_FRAMES;
	const int maxFrame = frameCount - 1;
	const int ammoCount = Q_max( 0, gWR.CountAmmo( ammoType ) );
	if( ammoCount <= 0 )
	{
		return 0;
	}

	int frame = ( ammoCount * maxFrame + maxAmmo - 1 ) / maxAmmo;
	if( frame < 0 )
	{
		frame = 0;
	}
	if( frame > maxFrame )
	{
		frame = maxFrame;
	}

	return frame;
}

static void DrawWeaponMenuAmmoCount( const WEAPON *pWeapon, const int *ammoCountSprites, int x, int y, float menuScale )
{
	const int frame = GetWeaponMenuAmmoCountFrame( pWeapon );
	if( !ammoCountSprites || frame < 0 || frame >= CHudAmmo::WEAPON_SELECT_AMMO_COUNT_FRAMES )
	{
		return;
	}

	const int spriteIndex = ammoCountSprites[frame];
	if( spriteIndex < 0 )
	{
		return;
	}

	const int sourceWidth = GetHudSpriteWidth( spriteIndex );
	const int sourceHeight = GetHudSpriteHeight( spriteIndex );
	if( sourceWidth <= 0 || sourceHeight <= 0 )
	{
		return;
	}

	const float elementScale = GetWeaponSelectMenuElementScale( "hud_weaponselect_ammo_count_scale" );
	if( elementScale <= 0.0f )
	{
		return;
	}

	const int centerX = x + ScaleWeaponSelectMenuCoordinate( CVAR_GET_FLOAT( "hud_weaponselect_ammo_count_x" ), menuScale );
	const int centerY = y + ScaleWeaponSelectMenuCoordinate( CVAR_GET_FLOAT( "hud_weaponselect_ammo_count_y" ), menuScale );
	const int drawHeight = Q_max( 1, (int)( (float)WEAPON_MENU_AMMO_COUNT_BASE_HEIGHT * menuScale * elementScale + 0.5f ) );
	const int drawWidth = Q_max( 1, ( sourceWidth * drawHeight + ( sourceHeight / 2 ) ) / sourceHeight );
	const int drawX = centerX - ( drawWidth / 2 );
	const int drawY = centerY - ( drawHeight / 2 );

	gHUD.DrawSpriteScaled( spriteIndex, drawX, drawY, drawWidth, drawHeight, 255, 255, 255, 255 );
}

static void DrawWeaponMenuAmmoIcon( WEAPON *pWeapon, int x, int y, float menuScale, bool bSelected )
{
	if( !pWeapon )
	{
		return;
	}

	HSPRITE sprite = pWeapon->hAmmo;
	wrect_t rect = pWeapon->rcAmmo;
	wrect_t logicalRect = pWeapon->rcAmmoLogical;
	int preserveColor = pWeapon->bAmmoPreserveColor;

	if( !sprite && pWeapon->hAmmo2 )
	{
		sprite = pWeapon->hAmmo2;
		rect = pWeapon->rcAmmo2;
		logicalRect = pWeapon->rcAmmo2Logical;
		preserveColor = pWeapon->bAmmo2PreserveColor;
	}

	if( !sprite )
	{
		return;
	}

	const int sourceWidth = WeaponHudSpriteWidth( rect, logicalRect );
	const int sourceHeight = WeaponHudSpriteHeight( rect, logicalRect );
	if( sourceWidth <= 0 || sourceHeight <= 0 )
	{
		return;
	}

	float elementScale = GetWeaponSelectMenuElementScale( "hud_weaponselect_ammo_icon_scale" );
	if( bSelected )
	{
		elementScale *= GetWeaponSelectMenuElementScale( "hud_weaponselect_ammo_icon_selected_scale" );
	}
	if( elementScale <= 0.0f )
	{
		return;
	}

	const int centerX = x + ScaleWeaponSelectMenuCoordinate( CVAR_GET_FLOAT( "hud_weaponselect_ammo_icon_x" ), menuScale );
	const int centerY = y + ScaleWeaponSelectMenuCoordinate( CVAR_GET_FLOAT( "hud_weaponselect_ammo_icon_y" ), menuScale );
	const int iconSize = Q_max( 1, (int)( (float)WEAPON_MENU_AMMO_ICON_BASE_SIZE * menuScale * elementScale + 0.5f ) );
	const int boundsX = centerX - ( iconSize / 2 );
	const int boundsY = centerY - ( iconSize / 2 );

	int drawX, drawY, drawWidth, drawHeight;
	ComputeContainedRect( sourceWidth, sourceHeight, boundsX, boundsY, iconSize, iconSize, 1.0f, drawX, drawY, drawWidth, drawHeight );
	if( drawWidth <= 0 || drawHeight <= 0 )
	{
		return;
	}

	const int r = bSelected ? 110 : 255;
	const int g = bSelected ? 110 : 255;
	const int b = bSelected ? 110 : 255;
	const int a = bSelected ? 220 : 255;
	const int drawPreserveColor = bSelected ? 0 : preserveColor;
	DrawWeaponHudSprite( sprite, rect, logicalRect, drawPreserveColor, drawX, drawY, r, g, b, a, drawWidth, drawHeight );
}

void WeaponsResource::LoadAllWeaponSprites( void )
{
	HudAssetEntry *sharedManifestEntries = NULL;
	const int sharedManifestCount = Hud_LoadAssetManifestFile( "sprites/hud.json", &sharedManifestEntries );

	LoadAmmoSprites( sharedManifestEntries, sharedManifestCount );
	Hud_FreeAssetManifestEntries( sharedManifestEntries );

	for( int i = 0; i < MAX_WEAPONS; i++ )
	{
		if( rgWeapons[i].iId )
			LoadWeaponSprites( &rgWeapons[i] );
	}
}

void WeaponsResource::RegisterAmmoSpriteName( int iAmmoId, const char *name )
{
	if( iAmmoId <= 0 || iAmmoId >= MAX_AMMO_TYPES || !name || !name[0] )
	{
		return;
	}

	if( !rgAmmoSprites[iAmmoId].szName[0] )
	{
		strlcpy( rgAmmoSprites[iAmmoId].szName, name, sizeof( rgAmmoSprites[iAmmoId].szName ) );
	}
}

void WeaponsResource::LoadAmmoSprites( const HudAssetEntry *entries, int count )
{
	for( int i = 0; i < MAX_AMMO_TYPES; ++i )
	{
		TryLoadAmmoManifestSprite( entries, count, rgAmmoSprites[i] );
	}
}

void WeaponsResource::AssignAmmoSpriteToWeapon( WEAPON *wp )
{
	if( !wp )
	{
		return;
	}

	if( wp->iAmmoType > 0 && wp->iAmmoType < MAX_AMMO_TYPES )
	{
		AMMO_SPRITE& ammoSprite = rgAmmoSprites[wp->iAmmoType];
		if( ammoSprite.hSprite )
		{
			wp->hAmmo = ammoSprite.hSprite;
			wp->rcAmmo = ammoSprite.rc;
			wp->rcAmmoLogical = ammoSprite.rcLogical;
			wp->bAmmoPreserveColor = ammoSprite.bPreserveColor;
		}
	}

	if( wp->iAmmo2Type > 0 && wp->iAmmo2Type < MAX_AMMO_TYPES )
	{
		AMMO_SPRITE& ammoSprite = rgAmmoSprites[wp->iAmmo2Type];
		if( ammoSprite.hSprite )
		{
			wp->hAmmo2 = ammoSprite.hSprite;
			wp->rcAmmo2 = ammoSprite.rc;
			wp->rcAmmo2Logical = ammoSprite.rcLogical;
			wp->bAmmo2PreserveColor = ammoSprite.bPreserveColor;
		}
	}
}

int WeaponsResource::CountAmmo( int iId ) 
{ 
	if( iId < 0 )
		return 0;

	return riAmmo[iId];
}

int WeaponsResource::HasAmmo( WEAPON *p )
{
	if( !p )
		return FALSE;

	// weapons with no max ammo can always be selected
	if( p->iMax1 == -1 )
		return TRUE;

	return ( p->iAmmoType == -1 ) || p->iClip > 0 || CountAmmo( p->iAmmoType ) 
		|| CountAmmo( p->iAmmo2Type ) || ( p->iFlags & WEAPON_FLAGS_SELECTONEMPTY );
}

void WeaponsResource::LoadWeaponSprites( WEAPON *pWeapon )
{
	if( !pWeapon )
		return;

	memset( &pWeapon->rcActive, 0, sizeof(wrect_t) );
	memset( &pWeapon->rcInactive, 0, sizeof(wrect_t) );
	memset( &pWeapon->rcAmmo, 0, sizeof(wrect_t) );
	memset( &pWeapon->rcAmmo2, 0, sizeof(wrect_t) );
	memset( &pWeapon->rcZoomedCrosshair, 0, sizeof(wrect_t) );
	memset( &pWeapon->rcActiveLogical, 0, sizeof(wrect_t) );
	memset( &pWeapon->rcInactiveLogical, 0, sizeof(wrect_t) );
	memset( &pWeapon->rcMenuIcon, 0, sizeof(wrect_t) );
	memset( &pWeapon->rcMenuIconLogical, 0, sizeof(wrect_t) );
	memset( &pWeapon->rcAmmoLogical, 0, sizeof(wrect_t) );
	memset( &pWeapon->rcAmmo2Logical, 0, sizeof(wrect_t) );
	memset( &pWeapon->rcZoomedCrosshairLogical, 0, sizeof(wrect_t) );
	pWeapon->hInactive = 0;
	pWeapon->hActive = 0;
	pWeapon->hMenuIcon = 0;
	pWeapon->hAmmo = 0;
	pWeapon->hAmmo2 = 0;
	pWeapon->hZoomedCrosshair = 0;
	pWeapon->bActivePreserveColor = 0;
	pWeapon->bInactivePreserveColor = 0;
	pWeapon->bMenuIconPreserveColor = 0;
	pWeapon->bAmmoPreserveColor = 0;
	pWeapon->bAmmo2PreserveColor = 0;
	pWeapon->bZoomedCrosshairPreserveColor = 0;

	HudAssetEntry *sharedManifestEntries = NULL;
	const int sharedManifestCount = Hud_LoadAssetManifestFile( "sprites/hud.json", &sharedManifestEntries );

	LoadAmmoSprites( sharedManifestEntries, sharedManifestCount );
	TryLoadWeaponSharedManifestSprite( sharedManifestEntries, sharedManifestCount, pWeapon->szName, "zoom", pWeapon->hZoomedCrosshair, pWeapon->rcZoomedCrosshair, pWeapon->rcZoomedCrosshairLogical, pWeapon->bZoomedCrosshairPreserveColor );
	TryLoadWeaponSharedManifestSprite( sharedManifestEntries, sharedManifestCount, pWeapon->szName, "weapon", pWeapon->hInactive, pWeapon->rcInactive, pWeapon->rcInactiveLogical, pWeapon->bInactivePreserveColor );
	TryLoadWeaponSharedManifestSprite( sharedManifestEntries, sharedManifestCount, pWeapon->szName, "weapon_s", pWeapon->hActive, pWeapon->rcActive, pWeapon->rcActiveLogical, pWeapon->bActivePreserveColor );
	TryLoadWeaponSharedManifestSprite( sharedManifestEntries, sharedManifestCount, pWeapon->szName, "icon", pWeapon->hMenuIcon, pWeapon->rcMenuIcon, pWeapon->rcMenuIconLogical, pWeapon->bMenuIconPreserveColor );
	AssignAmmoSpriteToWeapon( pWeapon );
	Hud_FreeAssetManifestEntries( sharedManifestEntries );

	if( !pWeapon->hMenuIcon )
	{
		if( pWeapon->hActive )
		{
			pWeapon->hMenuIcon = pWeapon->hActive;
			pWeapon->rcMenuIcon = pWeapon->rcActive;
			pWeapon->rcMenuIconLogical = pWeapon->rcActiveLogical;
			pWeapon->bMenuIconPreserveColor = pWeapon->bActivePreserveColor;
		}
		else if( pWeapon->hInactive )
		{
			pWeapon->hMenuIcon = pWeapon->hInactive;
			pWeapon->rcMenuIcon = pWeapon->rcInactive;
			pWeapon->rcMenuIconLogical = pWeapon->rcInactiveLogical;
			pWeapon->bMenuIconPreserveColor = pWeapon->bInactivePreserveColor;
		}
	}

	if( !pWeapon->hInactive && pWeapon->hMenuIcon )
	{
		pWeapon->hInactive = pWeapon->hMenuIcon;
		pWeapon->rcInactive = pWeapon->rcMenuIcon;
		pWeapon->rcInactiveLogical = pWeapon->rcMenuIconLogical;
		pWeapon->bInactivePreserveColor = pWeapon->bMenuIconPreserveColor;
	}

	if( !pWeapon->hActive && pWeapon->hMenuIcon )
	{
		pWeapon->hActive = pWeapon->hMenuIcon;
		pWeapon->rcActive = pWeapon->rcMenuIcon;
		pWeapon->rcActiveLogical = pWeapon->rcMenuIconLogical;
		pWeapon->bActivePreserveColor = pWeapon->bMenuIconPreserveColor;
	}

	if( !pWeapon->hMenuIcon )
	{
		gEngfuncs.Con_Printf( "HUD required weapon icon missing: weapon/%s/icon\n", pWeapon->szName );
	}
}

WEAPON *WeaponsResource::GetFirstWeapon( int iSlot )
{
	if( iSlot < 0 || iSlot >= MAX_WEAPON_SLOTS )
	{
		return NULL;
	}

	for( int i = 0; i < MAX_WEAPON_POSITIONS; ++i )
	{
		if( rgSlots[iSlot][i] && rgSlots[iSlot][i]->iId )
		{
			return rgSlots[iSlot][i];
		}
	}

	return NULL;
}

// Returns the first selectable weapon for a given slot.
WEAPON *WeaponsResource::GetFirstPos( int iSlot )
{
	WEAPON *pret = NULL;

	for( int i = 0; i < MAX_WEAPON_POSITIONS; i++ )
	{
		if ( WeaponMenuCanSelect( rgSlots[iSlot][i] ) )
		{
			pret = rgSlots[iSlot][i];
			break;
		}
	}

	return pret;
}

WEAPON* WeaponsResource::GetNextActivePos( int iSlot, int iSlotPos )
{
	if ( iSlotPos >= MAX_WEAPON_POSITIONS || iSlot >= MAX_WEAPON_SLOTS )
		return NULL;

	WEAPON *p = gWR.rgSlots[iSlot][iSlotPos + 1];
	
	if ( !WeaponMenuCanSelect( p ) )
		return GetNextActivePos( iSlot, iSlotPos + 1 );

	return p;
}

int giBucketHeight, giBucketWidth;
static const int WEAPON_BUCKET_BUTTON_SIZE = 24;
static const int WEAPON_BUCKET_GAP = 5;
static const int WEAPON_BUCKET_TOP_MARGIN = 10;
static const int WEAPON_CARD_WIDTH = 170;
static const int WEAPON_CARD_HEIGHT = 45;
static const int WEAPON_BUCKET_BELT_PAD = 8;
static const int WEAPON_BUCKET_BELT_RIGHT_EXTRA = 24;
static const int WEAPON_MENU_ORIGIN_X = 10;
static const int WEAPON_MENU_ORIGIN_Y = 10;

HSPRITE ghsprBuckets;					// Sprite for top row of weapons menu

DECLARE_MESSAGE( m_Ammo, CurWeapon )	// Current weapon and clip
DECLARE_MESSAGE( m_Ammo, WeaponList )	// new weapon type
DECLARE_MESSAGE( m_Ammo, AmmoX )		// update known ammo type's count
DECLARE_MESSAGE( m_Ammo, AmmoPickup )	// flashes an ammo pickup record
DECLARE_MESSAGE( m_Ammo, WeapPickup )    // flashes a weapon pickup record
DECLARE_MESSAGE( m_Ammo, HideWeapon )	// hides the weapon, ammo, and crosshair displays temporarily
DECLARE_MESSAGE( m_Ammo, ItemPickup )
DECLARE_MESSAGE( m_Ammo, PickupFx )

DECLARE_COMMAND( m_Ammo, Slot1 )
DECLARE_COMMAND( m_Ammo, Slot2 )
DECLARE_COMMAND( m_Ammo, Slot3 )
DECLARE_COMMAND( m_Ammo, Slot4 )
DECLARE_COMMAND( m_Ammo, Slot5 )
DECLARE_COMMAND( m_Ammo, Slot6 )
DECLARE_COMMAND( m_Ammo, Slot7 )
DECLARE_COMMAND( m_Ammo, Slot8 )
DECLARE_COMMAND( m_Ammo, Slot9 )
DECLARE_COMMAND( m_Ammo, Slot10 )
DECLARE_COMMAND( m_Ammo, Close )
DECLARE_COMMAND( m_Ammo, NextWeapon )
DECLARE_COMMAND( m_Ammo, PrevWeapon )

// width of ammo fonts
#define AMMO_SMALL_WIDTH 10
#define AMMO_LARGE_WIDTH 20

#define HISTORY_DRAW_TIME	"5"
#define WEAPON_SELECT_MENU_SCALE_DEFAULT "1.1"
#define WEAPON_SELECT_AMMO_COUNT_X_DEFAULT "7"
#define WEAPON_SELECT_AMMO_COUNT_Y_DEFAULT "22"
#define WEAPON_SELECT_AMMO_COUNT_SCALE_DEFAULT "1"
#define WEAPON_SELECT_AMMO_ICON_X_DEFAULT "23"
#define WEAPON_SELECT_AMMO_ICON_Y_DEFAULT "35"
#define WEAPON_SELECT_AMMO_ICON_SCALE_DEFAULT "0.7"
#define WEAPON_SELECT_AMMO_ICON_SELECTED_SCALE_DEFAULT "0.8"

int CHudAmmo::Init( void )
{
	gHUD.AddHudElem( this );

	HOOK_MESSAGE( CurWeapon );
	HOOK_MESSAGE( WeaponList );
	HOOK_MESSAGE( AmmoPickup );
	HOOK_MESSAGE( WeapPickup );
	HOOK_MESSAGE( ItemPickup );
	HOOK_MESSAGE( PickupFx );
	HOOK_MESSAGE( HideWeapon );
	HOOK_MESSAGE( AmmoX );

	HOOK_COMMAND( "slot1", Slot1 );
	HOOK_COMMAND( "slot2", Slot2 );
	HOOK_COMMAND( "slot3", Slot3 );
	HOOK_COMMAND( "slot4", Slot4 );
	HOOK_COMMAND( "slot5", Slot5 );
	HOOK_COMMAND( "slot6", Slot6 );
	HOOK_COMMAND( "slot7", Slot7 );
	HOOK_COMMAND( "slot8", Slot8 );
	HOOK_COMMAND( "slot9", Slot9 );
	HOOK_COMMAND( "slot10", Slot10 );
	HOOK_COMMAND( "cancelselect", Close );
	HOOK_COMMAND( "invnext", NextWeapon );
	HOOK_COMMAND( "invprev", PrevWeapon );

	m_HUD_crosshairLeaf = -1;
	m_HUD_crosshairDot = -1;
	m_HUD_weaponCardBackground = -1;
	m_HUD_weaponCardGlow = -1;
	for( int i = 0; i < PICKUP_FX_CATEGORY_COUNT; ++i )
		m_HUD_pickupFx[i] = -1;
	Reset();

	CVAR_CREATE( "hud_fastswitch", "0", FCVAR_ARCHIVE );		// controls whether or not weapons can be selected in one keypress
	CVAR_CREATE( "hud_crosshair_bar_min_length", CROSSHAIR_BAR_MIN_LENGTH_DEFAULT, FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_crosshair_bar_max_length", CROSSHAIR_BAR_MAX_LENGTH_DEFAULT, FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_crosshair_bar_thickness", CROSSHAIR_BAR_THICKNESS_DEFAULT, FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_crosshair_bar_opacity", CROSSHAIR_BAR_OPACITY_DEFAULT, FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_crosshair_dot_gap_threshold", CROSSHAIR_DOT_GAP_THRESHOLD_DEFAULT, FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_crosshair_dot_size", CROSSHAIR_DOT_SIZE_DEFAULT, FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_crosshair_color_red", CROSSHAIR_COLOR_RED_DEFAULT, FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_crosshair_color_green", CROSSHAIR_COLOR_GREEN_DEFAULT, FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_crosshair_color_blue", CROSSHAIR_COLOR_BLUE_DEFAULT, FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_scope_crosshair_scale", SCOPE_CROSSHAIR_SCALE_DEFAULT, FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_scope_crosshair_size", SCOPE_CROSSHAIR_SIZE_DEFAULT, FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_pickup_fx", "1", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_pickup_fx_max_active", "3", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_pickup_fx_start_x", "0.53", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_pickup_fx_start_y", "0.54", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_pickup_fx_target_x", "0.035", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_pickup_fx_target_bottom", "0.055", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_pickup_fx_size", "0.125", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_pickup_fx_stack_spacing", "0.11", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_pickup_fx_start_scale", "0.28", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_pickup_fx_peak_scale", "0.65", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_pickup_fx_hold_scale", "0.62", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_pickup_fx_end_scale", "0.08", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_pickup_fx_pulse_time", "0.11", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_pickup_fx_settle_time", "0.32", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_pickup_fx_fly_time", "0.62", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_pickup_fx_arc_height", "0.025", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_pickup_fx_opacity", "1.00", FCVAR_ARCHIVE );
	CrosshairRegisterWeaponSpreadCvars();

	m_iFlags |= HUD_ACTIVE; //!!!

	gWR.Init();
	gHR.Init();

	return 1;
}

void CHudAmmo::Reset( void )
{
	m_fFade = 0;
	m_iFlags |= HUD_ACTIVE; //!!!

	gpActiveSel = NULL;
	g_iWeaponMenuDisplaySlot = -1;
	gHUD.m_iHideHUDDisplay = 0;

	gWR.Reset();
	gHR.Reset();
	memset( m_flSpreadBase, 0, sizeof( m_flSpreadBase ) );
	memset( m_flSpreadLastUpdate, 0, sizeof( m_flSpreadLastUpdate ) );
	ClearPickupFx();

	//VidInit();
	wrect_t nullrc = {0,};
	SetCrosshair( 0, nullrc, 0, 0, 0 ); // reset crosshair
	m_pWeapon = NULL; // reset last weapon
}

int CHudAmmo::VidInit( void )
{
	gWR.LoadAllWeaponSprites();

	m_HUD_crosshairLeaf = gHUD.GetSpriteIndex( "crosshair_leaf" );
	m_HUD_crosshairDot = gHUD.GetSpriteIndex( "crosshair_dot" );
	m_HUD_weaponCardBackground = gHUD.GetSpriteIndex( "hud_v7/weapon_card_background" );
	m_HUD_weaponCardGlow = gHUD.GetSpriteIndex( "hud_v7/weapon_card_glow" );
	m_HUD_pickupFx[PICKUP_FX_WEAPON] = gHUD.GetSpriteIndex( "pickup/weapon" );
	m_HUD_pickupFx[PICKUP_FX_CONSUMABLE] = gHUD.GetSpriteIndex( "pickup/consumable" );
	m_HUD_pickupFx[PICKUP_FX_AMMO] = gHUD.GetSpriteIndex( "pickup/ammo" );
	m_HUD_pickupFx[PICKUP_FX_HEALING] = gHUD.GetSpriteIndex( "pickup/healing" );
	gHR.VidInit();

	ghsprBuckets = 0;
	giBucketWidth = 0;
	giBucketHeight = 0;
	gHR.iHistoryGap = 0;

	// If we've already loaded weapons, let's get new sprites
	gWR.LoadAllWeaponSprites();

	return 1;
}

//
// Think:
//  Used for selection of weapon menu item.
//
void CHudAmmo::Think( void )
{
	if( gHUD.m_fPlayerDead )
		return;

	if( gHUD.m_iWeaponBits != gWR.iOldWeaponBits )
	{
		gWR.iOldWeaponBits = gHUD.m_iWeaponBits;

		for( int i = MAX_WEAPONS-1; i > 0; i-- )
		{
			WEAPON *p = gWR.GetWeapon( i );

			if( p && p->iId )
			{
				if( gHUD.m_iWeaponBits & ( 1 << p->iId ) )
					gWR.PickupWeapon( p );
				else
					gWR.DropWeapon( p );
			}
		}
	}

	if( gpActiveSel && gpActiveSel != (WEAPON *)1 && !WeaponMenuCanSelect( gpActiveSel ) )
	{
		g_iWeaponMenuDisplaySlot = gpActiveSel->iSlot;
		gpActiveSel = (WEAPON *)1;
	}

	if( !gpActiveSel )
		return;

	// has the player selected one?
	if( gHUD.m_iKeyBits & IN_ATTACK )
	{
		if( gpActiveSel != (WEAPON *)1 && WeaponMenuCanSelect( gpActiveSel ) )
		{
			ServerCmd( gpActiveSel->szName );
			g_weaponselect = gpActiveSel->iId;
		}

		gpLastSel = gpActiveSel;
		gpActiveSel = NULL;
		g_iWeaponMenuDisplaySlot = -1;
		gHUD.m_iKeyBits &= ~IN_ATTACK;

		PlaySound( "common/weapon_menu_apply.wav", 1 );
	}

}

void CHudAmmo::UpdateWeaponSpread( int iWeaponId, float flNow )
{
	if( iWeaponId <= 0 || iWeaponId >= MAX_WEAPONS )
		return;

	const WeaponSpreadTuning tuning = CrosshairGetWeaponSpreadTuningFromCvars( iWeaponId );

	if( !( tuning.flags & WEAPON_SPREAD_DYNAMIC_CROSSHAIR ) )
		return;

	if( m_flSpreadLastUpdate[iWeaponId] <= 0.0f || m_flSpreadLastUpdate[iWeaponId] > flNow )
	{
		m_flSpreadBase[iWeaponId] = WeaponSpreadGetBaseMinForState(
			tuning,
			CrosshairIsADSActive(),
			CrosshairIsSprintActive() );
		m_flSpreadLastUpdate[iWeaponId] = flNow;
		return;
	}

	const float flDeltaTime = flNow - m_flSpreadLastUpdate[iWeaponId];
	m_flSpreadLastUpdate[iWeaponId] = flNow;
	m_flSpreadBase[iWeaponId] = WeaponSpreadRecoverBase(
		m_flSpreadBase[iWeaponId],
		flDeltaTime,
		tuning,
		CrosshairIsADSActive(),
		CrosshairIsSprintActive() );
}

float CHudAmmo::GetWeaponSpread( int iWeaponId, float flNow )
{
	const WeaponSpreadTuning tuning = CrosshairGetWeaponSpreadTuningFromCvars( iWeaponId );

	UpdateWeaponSpread( iWeaponId, flNow );
	return WeaponSpreadGetCurrent(
		m_flSpreadBase[iWeaponId],
		tuning,
		CrosshairIsADSActive(),
		CrosshairIsSprintActive() );
}

void CHudAmmo::NotifyWeaponFired( int iWeaponId, float flPreShotSpread, float flPostShotSpread )
{
	if( !CrosshairWeaponUsesDynamicSpread( iWeaponId ) )
		return;

	const float flNow = CrosshairGetTime();
	const WeaponSpreadTuning tuning = CrosshairGetWeaponSpreadTuningFromCvars( iWeaponId );
	const bool bInADS = CrosshairIsADSActive();
	const bool bSprinting = CrosshairIsSprintActive();

	UpdateWeaponSpread( iWeaponId, flNow );

	const float flBaseFromPreShot = WeaponSpreadGetBaseForCurrent( flPreShotSpread, tuning, bInADS, bSprinting );
	const float flBaseAfterShot = WeaponSpreadApplyShotKickToBase(
		flBaseFromPreShot,
		WeaponSpreadGetEffectiveShotSpreadAdd( tuning, bInADS, bSprinting ),
		tuning,
		bInADS,
		bSprinting );
	(void)flPostShotSpread;
	m_flSpreadBase[iWeaponId] = flBaseAfterShot;
	m_flSpreadLastUpdate[iWeaponId] = flNow;
}

void CHudAmmo::NotifyRosterWeaponFired( int iWeaponId )
{
	const float flNow = CrosshairGetTime();
	const float flSpread = GetWeaponSpread( iWeaponId, flNow );
	NotifyWeaponFired( iWeaponId, flSpread, flSpread );
}

void CHudAmmo::DrawCrosshairOverlay( void )
{
	if( g_Turret.mounted && !( gHUD.m_iHideHUDDisplay & HIDEHUD_ALL ))
	{
		CrosshairClearEngineOverlay();
		CrosshairDrawTurret( this );
		return;
	}

	if( ( gHUD.m_iHideHUDDisplay & ( HIDEHUD_WEAPONS | HIDEHUD_ALL ) ) || !m_pWeapon )
	{
		CrosshairClearEngineOverlay();
		return;
	}

	CrosshairClearEngineOverlay();

	if( CrosshairShouldUseScopeOverlay( m_pWeapon ) )
	{
		CrosshairDrawScopeOverlay( m_pWeapon );
		return;
	}

	// Aiming (hold +attack2) always shows the spread crosshair; the crosshair
	// setting only decides whether hip fire shows it too.
	extern float g_flWeaponAimBlend;
	if( g_flWeaponAimBlend < 0.5f && CVAR_GET_FLOAT( "crosshair" ) <= 0.0f )
		return;

	if( CrosshairWeaponUsesDynamicSpread( m_pWeapon->iId ) )
	{
		const float flNow = CrosshairGetTime();
		const float flSpread = GetWeaponSpread( m_pWeapon->iId, flNow );
		CrosshairDrawDynamicBars( this, m_pWeapon, flSpread );
	}
}

//
// Helper function to return a Ammo pointer from id
//
HSPRITE* WeaponsResource::GetAmmoPicFromWeapon( int iAmmoId, wrect_t& rect, wrect_t *logicalRect, int *preserveColor )
{
	if( iAmmoId > 0 && iAmmoId < MAX_AMMO_TYPES && rgAmmoSprites[iAmmoId].hSprite )
	{
		rect = rgAmmoSprites[iAmmoId].rc;
		if( logicalRect )
			*logicalRect = rgAmmoSprites[iAmmoId].rcLogical;
		if( preserveColor )
			*preserveColor = rgAmmoSprites[iAmmoId].bPreserveColor;
		return &rgAmmoSprites[iAmmoId].hSprite;
	}

	for( int i = 0; i < MAX_WEAPONS; i++ )
	{
		if( rgWeapons[i].iAmmoType == iAmmoId )
		{
			rect = rgWeapons[i].rcAmmo;
			if( logicalRect )
				*logicalRect = rgWeapons[i].rcAmmoLogical;
			if( preserveColor )
				*preserveColor = rgWeapons[i].bAmmoPreserveColor;
			return &rgWeapons[i].hAmmo;
		}
		else if( rgWeapons[i].iAmmo2Type == iAmmoId )
		{
			rect = rgWeapons[i].rcAmmo2;
			if( logicalRect )
				*logicalRect = rgWeapons[i].rcAmmo2Logical;
			if( preserveColor )
				*preserveColor = rgWeapons[i].bAmmo2PreserveColor;
			return &rgWeapons[i].hAmmo2;
		}
	}

	return NULL;
}

// Menu Selection Code
void WeaponsResource::SelectSlot( int iSlot, int fAdvance, int iDirection )
{
	if( gHUD.m_Menu.m_fMenuDisplayed && ( fAdvance  == FALSE ) && ( iDirection == 1 ) )	
	{
		// menu is overriding slot use commands
		gHUD.m_Menu.SelectMenuItem( iSlot + 1 );  // slots are one off the key numbers
		return;
	}

	if( iSlot < 0 || iSlot >= HUD_V6_WEAPON_SLOTS )
		return;

	if( gHUD.m_fPlayerDead || gHUD.m_iHideHUDDisplay & ( HIDEHUD_WEAPONS | HIDEHUD_ALL ) )
		return;

	if ( !( gHUD.m_iWeaponBits & ( 1 << ( WEAPON_SUIT ) ) ) )
		return;

	if( !GetFirstWeapon( iSlot ) )
		return;

	WEAPON *p = NULL;
	bool fastSwitch = CVAR_GET_FLOAT( "hud_fastswitch" ) != 0;
	g_iWeaponMenuDisplaySlot = iSlot;

	if ( ( gpActiveSel == NULL ) || ( gpActiveSel == (WEAPON *) 1 ) || ( iSlot != gpActiveSel->iSlot ) )
	{
		PlaySound( "common/wpn_hudon.wav", 1 );
		p = GetFirstPos( iSlot );

		if ( p && fastSwitch ) // check for fast weapon switch mode
		{
			// if fast weapon switch is on, then weapons can be selected in a single keypress
			// but only if there is only one item in the bucket
			WEAPON *p2 = GetNextActivePos( p->iSlot, p->iSlotPos );
			if ( !p2 )
			{
				// only one active item in bucket, so change directly to weapon
				ServerCmd( p->szName );
				g_weaponselect = p->iId;
				g_iWeaponMenuDisplaySlot = -1;
				return;
			}
		}
	}
	else
	{
		PlaySound( "common/weapon_menu_select.wav", 1 );
		if ( gpActiveSel )
			p = GetNextActivePos( gpActiveSel->iSlot, gpActiveSel->iSlotPos );
		if ( !p )
			p = GetFirstPos( iSlot );
	}

	
	if ( !p )  // no selection found
	{
		// Keep the acquired cards visible without highlighting a selection.
		gpActiveSel = (WEAPON *)1;
	}
	else 
	{
		gpActiveSel = p;
		g_iWeaponMenuDisplaySlot = p->iSlot;
	}
}

//------------------------------------------------------------------------
// Message Handlers
//------------------------------------------------------------------------

//
// AmmoX  -- Update the count of a known type of ammo
// 
int CHudAmmo::MsgFunc_AmmoX( const char *pszName, int iSize, void *pbuf )
{
	BEGIN_READ( pbuf, iSize );

	int iIndex = READ_BYTE();
	int iCount = READ_SHORT();

	gWR.SetAmmo( iIndex, abs( iCount ) );

	return 1;
}

int CHudAmmo::MsgFunc_AmmoPickup( const char *pszName, int iSize, void *pbuf )
{
	BEGIN_READ( pbuf, iSize );
	int iIndex = READ_BYTE();
	int iCount = READ_SHORT();

	// Add ammo to the history
	gHR.AddToHistory( HISTSLOT_AMMO, iIndex, abs( iCount ) );

	return 1;
}

int CHudAmmo::MsgFunc_WeapPickup( const char *pszName, int iSize, void *pbuf )
{
	BEGIN_READ( pbuf, iSize );
	int iIndex = READ_BYTE();
	GuideProgress_UnlockWeapon( iIndex );

	// Add the weapon to the history
	gHR.AddToHistory( HISTSLOT_WEAP, iIndex );

	return 1;
}

int CHudAmmo::MsgFunc_ItemPickup( const char *pszName, int iSize, void *pbuf )
{
	BEGIN_READ( pbuf, iSize );
	const char *szName = READ_STRING();

	// Add the weapon to the history
	gHR.AddToHistory( HISTSLOT_ITEM, szName );

	return 1;
}

int CHudAmmo::MsgFunc_PickupFx( const char *pszName, int iSize, void *pbuf )
{
	BEGIN_READ( pbuf, iSize );
	QueuePickupFx( READ_BYTE() );
	return 1;
}

int CHudAmmo::MsgFunc_HideWeapon( const char *pszName, int iSize, void *pbuf )
{
	BEGIN_READ( pbuf, iSize );
	
	gHUD.m_iHideHUDDisplay = READ_BYTE();

	if( gEngfuncs.IsSpectateOnly() )
		return 1;

	if( gHUD.m_iHideHUDDisplay & ( HIDEHUD_WEAPONS | HIDEHUD_ALL ) )
	{
		gpActiveSel = NULL;
	}

	wrect_t nullrc = {0,};
	SetCrosshair( 0, nullrc, 0, 0, 0 );

	return 1;
}

// 
//  CurWeapon: Update hud state with the current weapon and clip count. Ammo
//  counts are updated with AmmoX. Server assures that the Weapon ammo type 
//  numbers match a real ammo type.
//
int CHudAmmo::MsgFunc_CurWeapon( const char *pszName, int iSize, void *pbuf )
{
	wrect_t nullrc = {0,};
	BEGIN_READ( pbuf, iSize );

	int iState = READ_BYTE();
	int iId = READ_CHAR();
	int iClip = READ_CHAR();

	if( iId < 1 )
	{
		SetCrosshair( 0, nullrc, 0, 0, 0 );
		return 1;
	}

	if( g_iUser1 != OBS_IN_EYE )
	{
		// Is player dead???
		if( ( iId == -1 ) && ( iClip == -1 ) )
		{
			gHUD.m_fPlayerDead = TRUE;
			gpActiveSel = NULL;
			return 1;
		}
		gHUD.m_fPlayerDead = FALSE;
	}

	WEAPON *pWeapon = gWR.GetWeapon( iId );

	if( !pWeapon )
		return 0;

	if( iClip < -1 )
		pWeapon->iClip = abs( iClip );
	else
		pWeapon->iClip = iClip;

	if( iState == 0 )	// we're not the current weapon, so update no more
		return 1;

	m_pWeapon = pWeapon;

	CrosshairClearEngineOverlay();

	m_fFade = 200.0f; //!!!
	m_iFlags |= HUD_ACTIVE;
	
	return 1;
}

//
// WeaponList -- Tells the hud about a new weapon type.
//
int CHudAmmo::MsgFunc_WeaponList( const char *pszName, int iSize, void *pbuf )
{
	BEGIN_READ( pbuf, iSize );

	WEAPON Weapon;

	strlcpy( Weapon.szName, READ_STRING(), sizeof( Weapon.szName ));

	Weapon.iAmmoType = (int)READ_CHAR();	
	
	Weapon.iMax1 = READ_BYTE();
	if( Weapon.iMax1 == 255 )
		Weapon.iMax1 = -1;

	Weapon.iAmmo2Type = READ_CHAR();
	Weapon.iMax2 = READ_BYTE();
	if( Weapon.iMax2 == 255 )
		Weapon.iMax2 = -1;

	Weapon.iSlot = READ_CHAR();
	Weapon.iSlotPos = READ_CHAR();
	Weapon.iId = READ_CHAR();
	Weapon.iFlags = READ_BYTE();
	Weapon.iClip = 0;
	strlcpy( Weapon.szAmmo1Name, READ_STRING(), sizeof( Weapon.szAmmo1Name ) );
	strlcpy( Weapon.szAmmo2Name, READ_STRING(), sizeof( Weapon.szAmmo2Name ) );

	if( Weapon.iId < 0 || Weapon.iId >= MAX_WEAPONS )
		return 0;
	if( Weapon.iSlot < 0 || Weapon.iSlot >= MAX_WEAPON_SLOTS + 1 )
		return 0;
	if( Weapon.iSlotPos < 0 || Weapon.iSlotPos >= MAX_WEAPON_POSITIONS + 1 )
		return 0;
	if( Weapon.iAmmoType < -1 || Weapon.iAmmoType >= MAX_AMMO_TYPES )
		return 0;
	if( Weapon.iAmmo2Type < -1 || Weapon.iAmmo2Type >= MAX_AMMO_TYPES )
		return 0;
	if( Weapon.iAmmoType >= 0 && Weapon.iMax1 == 0 )
		return 0;
	if( Weapon.iAmmo2Type >= 0 && Weapon.iMax2 == 0 )
		return 0;

	gWR.RegisterAmmoSpriteName( Weapon.iAmmoType, Weapon.szAmmo1Name );
	gWR.RegisterAmmoSpriteName( Weapon.iAmmo2Type, Weapon.szAmmo2Name );
	gWR.AddWeapon( &Weapon );

	return 1;
}

//------------------------------------------------------------------------
// Command Handlers
//------------------------------------------------------------------------
// Slot button pressed
void CHudAmmo::SlotInput( int iSlot )
{
#if USE_VGUI
	// Let the Viewport use it first, for menus
	if( gViewPort && gViewPort->SlotInput( iSlot ) )
		return;
#endif
	// number keys run inventory bindings (bind them on the inventory screen)
	gHUD.m_Inventory.SlotKey( iSlot );
}

void CHudAmmo::UserCmd_Slot1( void )
{
	SlotInput( 0 );
}

void CHudAmmo::UserCmd_Slot2( void )
{
	SlotInput( 1 );
}

void CHudAmmo::UserCmd_Slot3( void )
{
	SlotInput( 2 );
}

void CHudAmmo::UserCmd_Slot4( void )
{
	SlotInput( 3 );
}

void CHudAmmo::UserCmd_Slot5( void )
{
	// Update immediately, then let the authoritative ItemSlot message reconcile
	// counts and selection. This prevents a stale item icon on the HUD.
	SlotInput( 4 );
}

void CHudAmmo::UserCmd_Slot6( void )
{
	SlotInput( 5 );
}

void CHudAmmo::UserCmd_Slot7( void )
{
	SlotInput( 6 );
}

void CHudAmmo::UserCmd_Slot8( void )
{
	SlotInput( 7 );
}

void CHudAmmo::UserCmd_Slot9( void )
{
	SlotInput( 8 );
}

void CHudAmmo::UserCmd_Slot10( void )
{
	SlotInput( 9 );
}

void CHudAmmo::UserCmd_Close( void )
{
	if( gpActiveSel )
	{
		gpLastSel = gpActiveSel;
		gpActiveSel = NULL;
		g_iWeaponMenuDisplaySlot = -1;
		PlaySound( "common/wpn_hudoff.wav", 1 );
	}
	else
		ClientCmd( "escape" );
}


// Selects the next item in the weapon menu
void CHudAmmo::UserCmd_NextWeapon( void )
{
	gHUD.m_Inventory.CycleWeapon( 1 );
	return;
	if( gHUD.m_fPlayerDead || ( gHUD.m_iHideHUDDisplay & ( HIDEHUD_WEAPONS | HIDEHUD_ALL ) ) )
		return;

	const bool bWasSelecting = gpActiveSel && gpActiveSel != (WEAPON*)1;

	if( !gpActiveSel || gpActiveSel == (WEAPON*)1 )
		gpActiveSel = m_pWeapon;

	int pos = 0;
	int slot = 0;
	if ( gpActiveSel )
	{
		pos = gpActiveSel->iSlotPos + 1;
		slot = gpActiveSel->iSlot;
	}

	for( int loop = 0; loop <= 1; loop++ )
	{
		for( ; slot < HUD_V6_WEAPON_SLOTS; slot++ )
		{
			for( ; pos < MAX_WEAPON_POSITIONS; pos++ )
			{
				WEAPON *wsp = gWR.GetWeaponSlot( slot, pos );

				if( WeaponMenuCanSelect( wsp ) )
				{
					gpActiveSel = wsp;
					g_iWeaponMenuDisplaySlot = wsp->iSlot;
					PlaySound( bWasSelecting ? "common/weapon_menu_select.wav" : "common/wpn_hudon.wav", 1 );
					return;
				}
			}

			pos = 0;
		}

		slot = 0;  // start looking from the first slot again
	}

	gpActiveSel = NULL;
	g_iWeaponMenuDisplaySlot = -1;
}

// Selects the previous item in the menu
void CHudAmmo::UserCmd_PrevWeapon( void )
{
	gHUD.m_Inventory.CycleWeapon( -1 );
	return;
	if( gHUD.m_fPlayerDead || ( gHUD.m_iHideHUDDisplay & ( HIDEHUD_WEAPONS | HIDEHUD_ALL ) ) )
		return;

	const bool bWasSelecting = gpActiveSel && gpActiveSel != (WEAPON*)1;

	if( !gpActiveSel || gpActiveSel == (WEAPON*) 1 )
		gpActiveSel = m_pWeapon;

	int pos = MAX_WEAPON_POSITIONS - 1;
	int slot = HUD_V6_WEAPON_SLOTS - 1;
	if( gpActiveSel )
	{
		pos = gpActiveSel->iSlotPos - 1;
		slot = gpActiveSel->iSlot;
	}
	
	for( int loop = 0; loop <= 1; loop++ )
	{
		for( ; slot >= 0; slot-- )
		{
			for( ; pos >= 0; pos-- )
			{
				WEAPON *wsp = gWR.GetWeaponSlot( slot, pos );

				if( WeaponMenuCanSelect( wsp ) )
				{
					gpActiveSel = wsp;
					g_iWeaponMenuDisplaySlot = wsp->iSlot;
					PlaySound( bWasSelecting ? "common/weapon_menu_select.wav" : "common/wpn_hudon.wav", 1 );
					return;
				}
			}

			pos = MAX_WEAPON_POSITIONS - 1;
		}
		
		slot = HUD_V6_WEAPON_SLOTS - 1;
	}

	gpActiveSel = NULL;
	g_iWeaponMenuDisplaySlot = -1;
}

//-------------------------------------------------------------------------
// Drawing code
//-------------------------------------------------------------------------
static int HudV6MeasureText( unsigned int style, const char *text )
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

static void HudV6DrawText( unsigned int style, int x, int y, const char *text,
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

static void HudV6DrawTextRight( unsigned int style, int right, int y, const char *text,
	int r = HUD_V6_TEXT_R, int g = HUD_V6_TEXT_G, int b = HUD_V6_TEXT_B )
{
	HudV6DrawText( style, right - HudV6MeasureText( style, text ), y, text, r, g, b );
}

static void HudV6AmmoCounterName( WEAPON *weapon, char *out, size_t outSize )
{
	if( !weapon || !out || outSize == 0 )
		return;

	const int ammoType = weapon->iAmmoType > 0
		? weapon->iAmmoType : weapon->iAmmo2Type;
	const char *source = weapon->szAmmo1Name[0]
		? weapon->szAmmo1Name : gWR.GetAmmoName( ammoType );
	HudV6AmmoName( source, out, outSize );

	const char suffix[] = " AMMO";
	const size_t length = strlen( out );
	const size_t suffixLength = sizeof( suffix ) - 1;
	if( length > suffixLength && !stricmp( out + length - suffixLength, suffix ))
		out[length - suffixLength] = '\0';
}

static float HudV7StatusScale()
{
	return HudV6CvarFloat( "hud_v7_status_scale", 1.0f, 0.25f, 4.0f );
}

static int HudV7StatusLocal( const char *name, int fallback, int minimum,
	int maximum, float widgetScale )
{
	return HudV6ScaleValue(
		(float)HudV6CvarInt( name, fallback, minimum, maximum ) * widgetScale );
}

static void DrawStatusWeaponAmmoV7( WEAPON *weapon )
{
	if( !weapon )
		return;

	const float widgetScale = HudV7StatusScale();
	const int widgetX = HudV6DesignValue( "hud_v7_status_x", 16, 0, 1024 );
	const int widgetBottom = HudV6DesignValue( "hud_v7_status_bottom", 16, 0, 1024 );
	const int widgetHeight = HudV7StatusLocal(
		"hud_v7_status_height", 96, 32, 512, widgetScale );
	const int widgetY = ScreenHeight - widgetBottom - widgetHeight;

	if( weapon->hMenuIcon )
	{
		const float iconScale = HudV6CvarFloat(
			"hud_v7_status_weapon_icon_scale", 0.54f, 0.01f, 4.0f );
		const int drawX = widgetX + HudV7StatusLocal(
			"hud_v7_status_weapon_icon_x", 14, -256, 1024, widgetScale );
		const int drawY = widgetY + HudV7StatusLocal(
			"hud_v7_status_weapon_icon_y", 10, -256, 512, widgetScale );
		const int sourceWidth = WeaponHudSpriteWidth(
			weapon->rcMenuIcon, weapon->rcMenuIconLogical );
		const int sourceHeight = WeaponHudSpriteHeight(
			weapon->rcMenuIcon, weapon->rcMenuIconLogical );
		const int drawWidth = Q_max( 1, HudV6ScaleValue(
			(float)sourceWidth * widgetScale * iconScale ));
		const int drawHeight = Q_max( 1, HudV6ScaleValue(
			(float)sourceHeight * widgetScale * iconScale ));
		DrawWeaponHudSprite( weapon->hMenuIcon, weapon->rcMenuIcon,
			weapon->rcMenuIconLogical, weapon->bMenuIconPreserveColor,
			drawX, drawY, 255, 255, 255, 255, drawWidth, drawHeight );
	}

	const int ammoType = weapon->iAmmoType > 0
		? weapon->iAmmoType : weapon->iAmmo2Type;
	if( ammoType <= 0 )
		return;

	char ammoCount[32];
	const int reserve = HudV6ClampCount( gWR.CountAmmo( ammoType ));
	if( weapon->iClip >= 0 )
		snprintf( ammoCount, sizeof( ammoCount ), "%d | %d", reserve,
			HudV6ClampCount( weapon->iClip ));
	else
		snprintf( ammoCount, sizeof( ammoCount ), "%d", reserve );

	char ammoName[128];
	HudV6AmmoCounterName( weapon, ammoName, sizeof( ammoName ));
	const unsigned int countStyle = HudV6FontStyle(
		"hud_v7_status_ammo_count_font_size", 28 );
	const unsigned int slashStyle = HudV6FontStyle(
		"hud_v7_status_ammo_slash_font_size", 22 );
	const unsigned int nameStyle = HudV6FontStyle(
		"hud_v7_status_ammo_name_font_size", 18 );
	const int countX = widgetX + HudV7StatusLocal(
		"hud_v7_status_ammo_count_x", 120, -256, 1024, widgetScale );
	const int countY = widgetY + HudV7StatusLocal(
		"hud_v7_status_ammo_count_y", 20, -256, 512, widgetScale );
	const int slashX = widgetX + HudV7StatusLocal(
		"hud_v7_status_ammo_slash_x", 105, -256, 1024, widgetScale );
	const int slashY = widgetY + HudV7StatusLocal(
		"hud_v7_status_ammo_slash_y", 46, -256, 512, widgetScale );
	const int nameX = widgetX + HudV7StatusLocal(
		"hud_v7_status_ammo_name_x", 122, -256, 1024, widgetScale );
	const int nameY = widgetY + HudV7StatusLocal(
		"hud_v7_status_ammo_name_y", 48, -256, 512, widgetScale );
	HudV6DrawText( countStyle, countX, countY, ammoCount, 255, 255, 255 );
	HudV6DrawText( slashStyle, slashX, slashY, "/", 255, 255, 255 );
	HudV6DrawText( nameStyle, nameX, nameY, ammoName, 255, 255, 255 );
}

static float PickupFxClamp01( float value )
{
	return Q_max( 0.0f, Q_min( value, 1.0f ));
}

static float PickupFxSmoothStep( float value )
{
	const float t = PickupFxClamp01( value );
	return t * t * ( 3.0f - 2.0f * t );
}

static float PickupFxLerp( float from, float to, float amount )
{
	return from + ( to - from ) * amount;
}

void CHudAmmo::ClearPickupFx( void )
{
	for( int i = 0; i < PICKUP_FX_MAX_ACTIVE; ++i )
	{
		m_iPickupFxCategory[i] = PICKUP_FX_NONE;
		m_flPickupFxStartTime[i] = -1.0f;
	}
}

void CHudAmmo::QueuePickupFx( int category )
{
	if( category <= PICKUP_FX_NONE || category >= PICKUP_FX_CATEGORY_COUNT )
		return;

	const int maxActive = Q_max( 1, Q_min( PICKUP_FX_MAX_ACTIVE,
		(int)CVAR_GET_FLOAT( "hud_pickup_fx_max_active" )));
	int slot = -1;
	for( int i = 0; i < maxActive; ++i )
	{
		if( m_iPickupFxCategory[i] == PICKUP_FX_NONE )
		{
			slot = i;
			break;
		}
	}

	// At the three-icon cap, replace the oldest effect so the new pickup is
	// always acknowledged immediately.
	if( slot < 0 )
	{
		slot = 0;
		for( int i = 1; i < maxActive; ++i )
		{
			if( m_flPickupFxStartTime[i] < m_flPickupFxStartTime[slot] )
				slot = i;
		}
	}

	m_iPickupFxCategory[slot] = category;
	m_flPickupFxStartTime[slot] = gHUD.m_flTime;
}

void CHudAmmo::DrawPickupFx( float flTime )
{
	if( CVAR_GET_FLOAT( "hud_pickup_fx" ) <= 0.0f )
	{
		ClearPickupFx();
		return;
	}

	const float pulseGrowTime = Q_max( 0.001f, CVAR_GET_FLOAT( "hud_pickup_fx_pulse_time" ));
	const float pulseSettleTime = Q_max( 0.001f, CVAR_GET_FLOAT( "hud_pickup_fx_settle_time" ));
	const float flyTime = Q_max( 0.001f, CVAR_GET_FLOAT( "hud_pickup_fx_fly_time" ));
	const float flyStartTime = pulseGrowTime + pulseSettleTime;
	const float totalTime = flyStartTime + flyTime;
	const int maxActive = Q_max( 1, Q_min( PICKUP_FX_MAX_ACTIVE,
		(int)CVAR_GET_FLOAT( "hud_pickup_fx_max_active" )));
	const float startX = ScreenWidth * PickupFxClamp01( CVAR_GET_FLOAT( "hud_pickup_fx_start_x" ));
	const float startY = ScreenHeight * PickupFxClamp01( CVAR_GET_FLOAT( "hud_pickup_fx_start_y" ));
	const float targetX = ScreenWidth * PickupFxClamp01( CVAR_GET_FLOAT( "hud_pickup_fx_target_x" ));
	const float targetY = ScreenHeight * ( 1.0f - PickupFxClamp01( CVAR_GET_FLOAT( "hud_pickup_fx_target_bottom" )));
	const float baseSize = ScreenHeight * Q_max( 0.001f, CVAR_GET_FLOAT( "hud_pickup_fx_size" ));
	const float stackSpacing = ScreenHeight * Q_max( 0.0f, CVAR_GET_FLOAT( "hud_pickup_fx_stack_spacing" ));
	const float startScale = Q_max( 0.0f, CVAR_GET_FLOAT( "hud_pickup_fx_start_scale" ));
	const float peakScale = Q_max( 0.0f, CVAR_GET_FLOAT( "hud_pickup_fx_peak_scale" ));
	const float holdScale = Q_max( 0.0f, CVAR_GET_FLOAT( "hud_pickup_fx_hold_scale" ));
	const float endScale = Q_max( 0.0f, CVAR_GET_FLOAT( "hud_pickup_fx_end_scale" ));
	const float arcHeight = ScreenHeight * CVAR_GET_FLOAT( "hud_pickup_fx_arc_height" );
	const float opacity = PickupFxClamp01( CVAR_GET_FLOAT( "hud_pickup_fx_opacity" ));

	if( gHUD.m_iHideHUDDisplay & HIDEHUD_ALL )
		return;

	for( int slot = 0; slot < PICKUP_FX_MAX_ACTIVE; ++slot )
	{
		if( slot >= maxActive )
		{
			m_iPickupFxCategory[slot] = PICKUP_FX_NONE;
			m_flPickupFxStartTime[slot] = -1.0f;
			continue;
		}

		if( m_iPickupFxCategory[slot] == PICKUP_FX_NONE )
			continue;

		if( m_flPickupFxStartTime[slot] < 0.0f || flTime < m_flPickupFxStartTime[slot] )
			m_flPickupFxStartTime[slot] = flTime;

		const float elapsed = flTime - m_flPickupFxStartTime[slot];
		if( elapsed >= totalTime )
		{
			m_iPickupFxCategory[slot] = PICKUP_FX_NONE;
			m_flPickupFxStartTime[slot] = -1.0f;
			continue;
		}

		const int sprite = m_HUD_pickupFx[m_iPickupFxCategory[slot]];
		if( sprite < 0 )
			continue;

		// Fixed rows prevent existing effects from jumping when another pickup
		// starts or expires. Additional icons stack upward from the base row.
		const float stackOffset = -stackSpacing * slot;
		float centerX = startX;
		float centerY = startY + stackOffset;
		float scale;
		float alpha;

		if( elapsed < pulseGrowTime )
		{
			const float amount = PickupFxSmoothStep( elapsed / pulseGrowTime );
			scale = PickupFxLerp( startScale, peakScale, amount );
			alpha = 255.0f * amount;
		}
		else if( elapsed < flyStartTime )
		{
			const float amount = PickupFxSmoothStep(
				( elapsed - pulseGrowTime ) / pulseSettleTime );
			scale = PickupFxLerp( peakScale, holdScale, amount );
			alpha = 255.0f;
		}
		else
		{
			const float linearAmount = PickupFxClamp01(
				( elapsed - flyStartTime ) / flyTime );
			const float moveAmount = PickupFxSmoothStep( linearAmount );
			centerX = PickupFxLerp( startX, targetX, moveAmount );
			centerY = PickupFxLerp( startY + stackOffset, targetY + stackOffset, moveAmount )
				- sinf( moveAmount * 3.14159265f ) * arcHeight;
			scale = PickupFxLerp( holdScale, endScale, moveAmount );
			alpha = 255.0f * ( 1.0f - linearAmount );
		}

		const int drawSize = Q_max( 1, (int)( baseSize * scale + 0.5f ));
		gHUD.DrawSpriteScaled( sprite,
			(int)( centerX - drawSize * 0.5f + 0.5f ),
			(int)( centerY - drawSize * 0.5f + 0.5f ),
			drawSize, drawSize, 255, 255, 255,
			(int)( PickupFxClamp01( alpha / 255.0f ) * opacity * 255.0f + 0.5f ));
	}
}

int CHudAmmo::Draw( float flTime )
{
	// ammo, pickups and weapon selection are drawn by CHudInventory now;
	// this element only keeps the crosshair state (DrawCrosshairOverlay)
	return 1;

	if( !( gHUD.m_iWeaponBits & ( 1 << ( WEAPON_SUIT ) ) ) )
		return 1;

	if( ( gHUD.m_iHideHUDDisplay & ( HIDEHUD_WEAPONS | HIDEHUD_ALL ) ) )
		return 1;

	// Draw Weapon Menu
	DrawWList( flTime );

	if( !( m_iFlags & HUD_ACTIVE ) )
		return 0;

	if( !m_pWeapon )
		return 0;

	WEAPON *pw = m_pWeapon; // shorthand

	DrawStatusWeaponAmmoV7( pw );

	return 1;
}

//
// Draw Weapon Menu
//
static float g_flWeaponMenuSelectionY;
static float g_flWeaponMenuSelectionTime;
static bool g_bWeaponMenuSelectionInitialized;

static int HudV7WeaponLocal( const char *name, int fallback, int minimum,
	int maximum, float widgetScale )
{
	return HudV6ScaleValue(
		(float)HudV6CvarInt( name, fallback, minimum, maximum ) * widgetScale );
}

static void BuildWeaponCardAmmoText( const WEAPON *weapon, char *out, size_t outSize )
{
	if( !weapon || !out || outSize == 0 )
		return;
	int ammoType;
	int maxAmmo;
	if( !GetWeaponMenuAmmoStateInfo( weapon, ammoType, maxAmmo ) )
	{
		strlcpy( out, "0/0", outSize );
		return;
	}
	snprintf( out, outSize, "%d/%d",
		HudV6ClampCount( gWR.CountAmmo( ammoType )), HudV6ClampCount( maxAmmo ));
}

static void DrawWeaponCardV7( WEAPON *weapon, int backgroundSprite,
	int cardX, int cardY, int cardWidth, int cardHeight, float widgetScale )
{
	if( backgroundSprite >= 0 )
	{
		gHUD.DrawSpriteScaled( backgroundSprite, cardX, cardY,
			cardWidth, cardHeight, 255, 255, 255, 255 );
	}

	if( weapon && weapon->hMenuIcon )
	{
		const float iconScale = HudV6CvarFloat(
			"hud_v7_weapon_icon_scale", 0.27f, 0.01f, 4.0f );
		const int drawX = cardX + HudV7WeaponLocal(
			"hud_v7_weapon_icon_x", 8, -256, 512, widgetScale );
		const int drawY = cardY + HudV7WeaponLocal(
			"hud_v7_weapon_icon_y", 4, -256, 512, widgetScale );
		const int sourceWidth = WeaponHudSpriteWidth(
			weapon->rcMenuIcon, weapon->rcMenuIconLogical );
		const int sourceHeight = WeaponHudSpriteHeight(
			weapon->rcMenuIcon, weapon->rcMenuIconLogical );
		const int drawWidth = Q_max( 1, HudV6ScaleValue(
			(float)sourceWidth * widgetScale * iconScale ));
		const int drawHeight = Q_max( 1, HudV6ScaleValue(
			(float)sourceHeight * widgetScale * iconScale ));
		DrawWeaponHudSprite( weapon->hMenuIcon, weapon->rcMenuIcon,
			weapon->rcMenuIconLogical, weapon->bMenuIconPreserveColor,
			drawX, drawY, 255, 255, 255, 255, drawWidth, drawHeight );
	}

	char name[128];
	char ammo[32];
	HudV6WeaponName( weapon ? weapon->szName : "", name, sizeof( name ));
	BuildWeaponCardAmmoText( weapon, ammo, sizeof( ammo ));
	const unsigned int nameStyle = HudV6FontStyle(
		"hud_v7_weapon_name_font_size", 14 );
	const unsigned int ammoStyle = HudV6FontStyle(
		"hud_v7_weapon_ammo_font_size", 14 );
	const int nameX = cardX + HudV7WeaponLocal(
		"hud_v7_weapon_name_x", 7, -256, 512, widgetScale );
	const int nameY = cardY + HudV7WeaponLocal(
		"hud_v7_weapon_name_y", 31, -256, 512, widgetScale );
	const int ammoRight = cardX + cardWidth - HudV7WeaponLocal(
		"hud_v7_weapon_ammo_right", 7, -256, 512, widgetScale );
	const int ammoY = cardY + HudV7WeaponLocal(
		"hud_v7_weapon_ammo_y", 31, -256, 512, widgetScale );
	const int nameRoom = Q_max( 0, ammoRight - HudV6MeasureText( ammoStyle, ammo )
		- HudV6MeasureText( nameStyle, " " ) - nameX );
	while( name[0] && HudV6MeasureText( nameStyle, name ) > nameRoom )
		name[strlen( name ) - 1] = '\0';
	HudV6DrawText( nameStyle, nameX, nameY, name, 255, 255, 255 );
	HudV6DrawTextRight( ammoStyle, ammoRight, ammoY, ammo, 255, 255, 255 );
}

static int DrawWeaponMenuV7( float flTime, int cardBackgroundSprite,
	int cardGlowSprite )
{
	if( !gpActiveSel )
	{
		g_bWeaponMenuSelectionInitialized = false;
		return 0;
	}

	int activeSlot = gpActiveSel == (WEAPON *)1
		? g_iWeaponMenuDisplaySlot : gpActiveSel->iSlot;
	if( activeSlot < 0 || activeSlot >= HUD_V6_WEAPON_SLOTS
		|| !gWR.GetFirstWeapon( activeSlot ))
	{
		gpActiveSel = NULL;
		g_iWeaponMenuDisplaySlot = -1;
		return 0;
	}
	g_iWeaponMenuDisplaySlot = activeSlot;

	WEAPON *weapons[MAX_WEAPON_POSITIONS];
	int weaponCount = 0;
	for( int position = 0; position < MAX_WEAPON_POSITIONS; ++position )
	{
		WEAPON *weapon = gWR.GetWeaponSlot( activeSlot, position );
		if( !weapon || !weapon->iId )
			continue;
		weapons[weaponCount++] = weapon;
	}
	if( weaponCount <= 0 )
		return 0;

	const float widgetScale = HudV6CvarFloat(
		"hud_v7_weapon_scale", 1.0f, 0.25f, 4.0f );
	const int x = HudV6DesignValue( "hud_v7_weapon_x", 28, 0, 1024 );
	const int y = HudV6DesignValue( "hud_v7_weapon_y", 103, 0, 1024 );
	const unsigned int bucketStyle = HudV6FontStyle(
		"hud_v7_weapon_bucket_font_size", 18 );
	const int bucketX = x + HudV7WeaponLocal(
		"hud_v7_weapon_bucket_x", 3, -256, 512, widgetScale );
	const int bucketY = y + HudV7WeaponLocal(
		"hud_v7_weapon_bucket_y", 0, -256, 512, widgetScale );
	char bucketText[8];
	snprintf( bucketText, sizeof( bucketText ), "%d.", activeSlot + 1 );
	HudV6DrawText( bucketStyle, bucketX, bucketY, bucketText, 255, 255, 255 );

	const int cardsX = x + HudV7WeaponLocal(
		"hud_v7_weapon_cards_x", 0, -256, 512, widgetScale );
	const int cardsY = y + HudV7WeaponLocal(
		"hud_v7_weapon_cards_y", 16, -256, 512, widgetScale );
	if( cardBackgroundSprite < 0 || cardGlowSprite < 0 )
		return 0;
	const float cardScale = HudV6CvarFloat(
		"hud_v7_weapon_card_scale", 0.34f, 0.01f, 4.0f );
	const int cardWidth = Q_max( 1, HudV6ScaleValue(
		(float)GetHudSpriteWidth( cardBackgroundSprite )
			* widgetScale * cardScale ));
	const int cardHeight = Q_max( 1, HudV6ScaleValue(
		(float)GetHudSpriteHeight( cardBackgroundSprite )
			* widgetScale * cardScale ));
	const int cardGap = HudV7WeaponLocal(
		"hud_v7_weapon_card_gap", 8, 0, 256, widgetScale );
	const int cardPitch = cardHeight + cardGap;
	int selectedIndex = 0;
	for( int i = 0; i < weaponCount; ++i )
	{
		if( gpActiveSel == weapons[i] )
		{
			selectedIndex = i;
			break;
		}
	}
	const float targetY = (float)( cardsY + selectedIndex * cardPitch );
	const float deltaTime = flTime - g_flWeaponMenuSelectionTime;
	if( !g_bWeaponMenuSelectionInitialized || deltaTime < 0.0f || deltaTime > 0.5f )
	{
		g_flWeaponMenuSelectionY = targetY;
		g_bWeaponMenuSelectionInitialized = true;
	}
	else
	{
		const float response = HudV6CvarFloat(
			"hud_v7_weapon_selection_slide_speed", 18.0f, 1.0f, 60.0f );
		const float blend = 1.0f - expf( -response * deltaTime );
		g_flWeaponMenuSelectionY += ( targetY - g_flWeaponMenuSelectionY ) * blend;
		if( fabsf( targetY - g_flWeaponMenuSelectionY ) < 0.25f )
			g_flWeaponMenuSelectionY = targetY;
	}
	g_flWeaponMenuSelectionTime = flTime;
	const int selectionY = (int)( g_flWeaponMenuSelectionY + 0.5f );

	for( int i = 0; i < weaponCount; ++i )
	{
		DrawWeaponCardV7( weapons[i], cardBackgroundSprite,
			cardsX, cardsY + i * cardPitch,
			cardWidth, cardHeight, widgetScale );
	}

	const int glowWidth = Q_max( 1, HudV6ScaleValue(
		(float)GetHudSpriteWidth( cardGlowSprite )
			* widgetScale * cardScale ));
	const int glowHeight = Q_max( 1, HudV6ScaleValue(
		(float)GetHudSpriteHeight( cardGlowSprite )
			* widgetScale * cardScale ));
	gHUD.DrawSpriteScaled( cardGlowSprite,
		cardsX + ( cardWidth - glowWidth ) / 2,
		selectionY + ( cardHeight - glowHeight ) / 2,
		glowWidth, glowHeight, 255, 255, 255, 255 );

	return 1;
}

int CHudAmmo::DrawWList( float flTime )
{
	return DrawWeaponMenuV7(
		flTime, m_HUD_weaponCardBackground, m_HUD_weaponCardGlow );
#if 0
	int r, g, b, x, y, a, i;

	if( !gpActiveSel )
		return 0;

	int iActiveSlot;

	if( gpActiveSel == (WEAPON *)1 )
	{
		iActiveSlot = g_iWeaponMenuDisplaySlot;
	}
	else
	{
		iActiveSlot = gpActiveSel->iSlot;
		g_iWeaponMenuDisplaySlot = iActiveSlot;
	}

	const float flMenuScale = GetWeaponSelectMenuScale();
	const int iBucketButtonSize = ScaleWeaponSelectMenuValue( WEAPON_BUCKET_BUTTON_SIZE, flMenuScale );
	const int iBucketGap = ScaleWeaponSelectMenuValue( WEAPON_BUCKET_GAP, flMenuScale );
	const int iBucketTopMargin = ScaleWeaponSelectMenuValue( WEAPON_BUCKET_TOP_MARGIN, flMenuScale );
	const int iCardWidth = ScaleWeaponSelectMenuValue( WEAPON_CARD_WIDTH, flMenuScale );
	const int iCardHeight = ScaleWeaponSelectMenuValue( WEAPON_CARD_HEIGHT, flMenuScale );
	const int iBucketBeltPad = ScaleWeaponSelectMenuValue( WEAPON_BUCKET_BELT_PAD, flMenuScale );
	const int iBucketBeltRightExtra = ScaleWeaponSelectMenuValue( WEAPON_BUCKET_BELT_RIGHT_EXTRA, flMenuScale );

	x = ScaleWeaponSelectMenuValue( WEAPON_MENU_ORIGIN_X, flMenuScale ); //!!!
	y = ScaleWeaponSelectMenuValue( WEAPON_MENU_ORIGIN_Y, flMenuScale ); //!!!

	// The expanded slot may contain remembered cards without a selection.
	if( iActiveSlot < 0 || iActiveSlot >= MAX_WEAPON_SLOTS || !gWR.GetFirstWeapon( iActiveSlot ) )
	{
		gpActiveSel = (WEAPON *)1;
		g_iWeaponMenuDisplaySlot = -1;
		iActiveSlot = -1;
	}

	if( m_HUD_bucketBelt >= 0 )
	{
		const int beltWidth = iCardWidth + ( ( MAX_WEAPON_SLOTS - 1 ) * iBucketButtonSize ) +
			( ( MAX_WEAPON_SLOTS - 1 ) * iBucketGap ) + ( iBucketBeltPad * 2 ) +
			iBucketBeltRightExtra;
		const int beltHeight = ComputeScaledSpriteHeightForWidth(
			gHUD.GetSpriteLogicalWidth( m_HUD_bucketBelt ),
			gHUD.GetSpriteLogicalHeight( m_HUD_bucketBelt ),
			beltWidth );
		const int beltX = x - iBucketBeltPad;
		const int beltY = y + ( iBucketButtonSize - beltHeight ) / 2;

		gHUD.DrawSpriteScaled( m_HUD_bucketBelt, beltX, beltY, beltWidth, beltHeight, 255, 255, 255, 255 );
	}

	// Draw top line
	for( i = 0; i < MAX_WEAPON_SLOTS; i++ )
	{
		int iWidth;

		if( gHUD.m_iHideHUDDisplay & HIDEHUD_NOHEV )
			UnpackRGB( r, g, b, RGB_REDISH );
		else
			UnpackRGB( r, g, b, RGB_YELLOWISH );

		if( iActiveSlot == i )
			a = 255;
		else
			a = 255;

		// make active slot wide enough to accomodate gun pictures
		if( i == iActiveSlot )
			iWidth = iCardWidth;
		else
			iWidth = iBucketButtonSize;

		if( i != iActiveSlot )
		{
			const int bucketSprite = m_HUD_buckets[i] >= 0 ? m_HUD_buckets[i] : ( m_HUD_bucket0 >= 0 ? m_HUD_bucket0 + i : -1 );
			gHUD.DrawSpriteScaled( bucketSprite, x, y, iBucketButtonSize, iBucketButtonSize, r, g, b, a );
		}
		
		x += iWidth + iBucketGap;
	}

	a = 128; //!!!
	x = ScaleWeaponSelectMenuValue( WEAPON_MENU_ORIGIN_X, flMenuScale );

	// Draw all of the buckets
	for( i = 0; i < MAX_WEAPON_SLOTS; i++ )
	{
		y = iBucketButtonSize + iBucketTopMargin;

		// If this is the active slot, draw the bigger weapon pictures.
		if( i == iActiveSlot )
		{
			WEAPON *p = gWR.GetFirstPos( i );
			int iWidth = iCardWidth;
			int iFirstSlotY = y;
			int iLastSlotBottom = y;

			for( int iPos = 0; iPos < MAX_WEAPON_POSITIONS; iPos++ )
			{
				p = gWR.GetWeaponSlot( i, iPos );

				if( !p || !p->iId )
					continue;

				const bool bSelected = gpActiveSel == p;
				const bool bHasUsableAmmo = WeaponMenuHasUsableAmmo( p );

				if( m_HUD_weaponSlotBg >= 0 )
				{
					gHUD.DrawSpriteScaled( m_HUD_weaponSlotBg, x, y, iCardWidth, iCardHeight, 255, 255, 255, 255 );
				}

				DrawWeaponMenuIcon( p, x, y, iCardWidth, iCardHeight, bSelected, !bHasUsableAmmo, flMenuScale );

				if( bSelected )
				{
					gHUD.DrawSpriteScaled( m_HUD_selection, x, y, iCardWidth, iCardHeight, 255, 255, 255, 255 );
				}

				DrawWeaponMenuAmmoCount( p, m_HUD_weaponSelectAmmoCounts, x, y, flMenuScale );
				if( p->iSlot != MAX_WEAPON_SLOTS - 1 )
				{
					DrawWeaponMenuAmmoIcon( p, x, y, flMenuScale, bSelected );
				}
				if( !bHasUsableAmmo && m_HUD_weaponSelectNoAmmo >= 0 )
				{
					gHUD.DrawSpriteScaled( m_HUD_weaponSelectNoAmmo, x, y, iCardWidth, iCardHeight, 255, 255, 255, 255 );
				}
				
				iLastSlotBottom = y + iCardHeight;
				y += iCardHeight;
			}

			if( iLastSlotBottom > iFirstSlotY )
			{
				if( m_HUD_bucketTop >= 0 )
				{
					const int borderTopHeight = ComputeScaledSpriteHeightForWidth(
						gHUD.GetSpriteLogicalWidth( m_HUD_bucketTop ),
						gHUD.GetSpriteLogicalHeight( m_HUD_bucketTop ),
						iCardWidth );
					gHUD.DrawSpriteScaled( m_HUD_bucketTop, x, iFirstSlotY - borderTopHeight, iCardWidth, borderTopHeight, 255, 255, 255, 255 );
				}

				if( m_HUD_bucketBottom >= 0 )
				{
					const int borderBottomHeight = ComputeScaledSpriteHeightForWidth(
						gHUD.GetSpriteLogicalWidth( m_HUD_bucketBottom ),
						gHUD.GetSpriteLogicalHeight( m_HUD_bucketBottom ),
						iCardWidth );
					gHUD.DrawSpriteScaled( m_HUD_bucketBottom, x, iLastSlotBottom, iCardWidth, borderBottomHeight, 255, 255, 255, 255 );
				}
			}

			x += iWidth + iBucketGap;
		}
		else
		{
			x += iBucketButtonSize + iBucketGap;
		}
	}

	return 1;
#endif
}

/* =================================
	GetSpriteList

Finds and returns the matching 
sprite name 'psz' and resolution 'iRes'
in the given sprite list 'pList'
iCount is the number of items in the pList
================================= */
client_sprite_t *GetSpriteList( client_sprite_t *pList, const char *psz, int iRes, int iCount )
{
	if( !pList )
		return NULL;

	client_sprite_t *pBest = NULL;
	client_sprite_t *pExact = NULL;

	for( int i = 0; i < iCount; ++i )
	{
		client_sprite_t *p = &pList[i];
		if( strcmp( psz, p->szName ) )
			continue;

		if( p->iRes == iRes )
		{
			pExact = p;
			break;
		}

		if( !pBest || p->iRes > pBest->iRes )
		{
			pBest = p;
		}
	}

	return pExact ? pExact : pBest;
}
