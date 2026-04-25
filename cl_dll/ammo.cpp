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

#include <string.h>
#include <stdio.h>

#include "ammohistory.h"
#include "../game_shared/weapon_spread_shared.h"
#if USE_VGUI
#include "vgui_TeamFortressViewport.h"
#endif

#include <math.h>

int CL_ButtonBits( int bResetState );
float HUD_GetFOV( void );

WEAPON *gpActiveSel;	// NULL means off, 1 means just the menu bar, otherwise
						// this points to the active weapon menu item
WEAPON *gpLastSel;		// Last weapon menu selection 

client_sprite_t *GetSpriteList(client_sprite_t *pList, const char *psz, int iRes, int iCount);

WeaponsResource gWR;

int g_weaponselect = 0;

static float CrosshairGetTime()
{
	return gEngfuncs.GetClientTime();
}

static int CrosshairGetDefaultFOV()
{
	return Q_max( 90, (int)CVAR_GET_FLOAT( "default_fov" ) );
}

static bool CrosshairWeaponUsesDynamicSpread( int iWeaponId )
{
	return ( WeaponSpreadGetTuning( iWeaponId ).flags & WEAPON_SPREAD_DYNAMIC_CROSSHAIR ) != 0;
}

static bool CrosshairIsSprintActive()
{
	cl_entity_t *pPlayer = gEngfuncs.GetLocalPlayer();

	if( !pPlayer )
		return false;

	if( !( CL_ButtonBits( 0 ) & IN_RUN ) )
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
	if( !pWeapon || !CrosshairIsADSActive() )
		return false;

	if( pWeapon->iId != WEAPON_CROSSBOW && pWeapon->iId != WEAPON_SNIPER && pWeapon->iId != WEAPON_TFCSNIPER )
		return false;

	return pWeapon->hZoomedCrosshair != 0;
}

static void CrosshairUpdateEngineOverlay( WEAPON *pWeapon )
{
	wrect_t nullrc = {0,};

	if( !pWeapon || ( gHUD.m_iHideHUDDisplay & ( HIDEHUD_WEAPONS | HIDEHUD_ALL ) ) || !CrosshairShouldUseScopeOverlay( pWeapon ) )
	{
		SetCrosshair( 0, nullrc, 0, 0, 0 );
		return;
	}

	const int iColor = ( gHUD.m_iHideHUDDisplay & HIDEHUD_NOHEV ) ? 16 : 255;
	SetCrosshair( pWeapon->hZoomedCrosshair, pWeapon->rcZoomedCrosshair, 255, iColor, iColor );
}

static void CrosshairFillRectOverdraw( int x, int y, int w, int h, int r, int g, int b, int a )
{
	if( w <= 0 || h <= 0 || a <= 0 )
		return;

	const int iPassCount = 4;

	for( int iPass = 0; iPass < iPassCount; ++iPass )
	{
		FillRGBA( x, y, w, h, r, g, b, a );
	}
}

static void CrosshairDrawHorizontalBarSubpixel( float flX, int iY, int iLength, int iThickness, int r, int g, int b, int a )
{
	const int iBaseX = (int)floorf( flX );
	const float flFrac = flX - (float)iBaseX;
	const int iPrimaryAlpha = (int)( (float)a * ( 1.0f - flFrac ) + 0.5f );
	const int iSecondaryAlpha = a - iPrimaryAlpha;

	CrosshairFillRectOverdraw( iBaseX, iY, iLength, iThickness, r, g, b, iPrimaryAlpha );
	if( iSecondaryAlpha > 0 )
	{
		CrosshairFillRectOverdraw( iBaseX + 1, iY, iLength, iThickness, r, g, b, iSecondaryAlpha );
	}
}

static void CrosshairDrawVerticalBarSubpixel( int iX, float flY, int iThickness, int iLength, int r, int g, int b, int a )
{
	const int iBaseY = (int)floorf( flY );
	const float flFrac = flY - (float)iBaseY;
	const int iPrimaryAlpha = (int)( (float)a * ( 1.0f - flFrac ) + 0.5f );
	const int iSecondaryAlpha = a - iPrimaryAlpha;

	CrosshairFillRectOverdraw( iX, iBaseY, iThickness, iLength, r, g, b, iPrimaryAlpha );
	if( iSecondaryAlpha > 0 )
	{
		CrosshairFillRectOverdraw( iX, iBaseY + 1, iThickness, iLength, r, g, b, iSecondaryAlpha );
	}
}

static void CrosshairDrawDynamicBars( WEAPON *pWeapon, float flSpread, const WeaponSpreadTuning& tuning )
{
	if( !pWeapon || !CrosshairWeaponUsesDynamicSpread( pWeapon->iId ) || CrosshairShouldUseScopeOverlay( pWeapon ) )
		return;

	const int iCenterX = ScreenWidth / 2;
	const int iCenterY = ScreenHeight / 2;
	const int iThickness = ( ScreenHeight >= 1080 ) ? 2 : 1;
	const int iBaseLength = ( ScreenHeight >= 1080 ) ? 5 : 4;
	const int iDotSize = ( ScreenHeight >= 1080 ) ? 3 : 2;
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
	const int iLength = iBaseLength + (int)( WeaponSpreadClamp( flPixelSpread * 0.12f, 0.0f, ( ScreenHeight >= 1080 ) ? 8.0f : 6.0f ) + 0.5f );
	const bool bDrawDotOnly = flSpread <= 0.002f || tuning.maxSpread <= 0.0f;
	int r, g, b;

	if( gHUD.m_iHideHUDDisplay & HIDEHUD_NOHEV )
		UnpackRGB( r, g, b, RGB_REDISH );
	else
		UnpackRGB( r, g, b, RGB_YELLOWISH );

	if( !bDrawDotOnly && flGap > 0.0f )
	{
		const int iBarY = iCenterY - ( iThickness / 2 );
		const int iBarX = iCenterX - ( iThickness / 2 );
		CrosshairDrawHorizontalBarSubpixel( (float)iCenterX - flGap - (float)iLength, iBarY, iLength, iThickness, r, g, b, 255 );
		CrosshairDrawHorizontalBarSubpixel( (float)iCenterX + flGap + 1.0f, iBarY, iLength, iThickness, r, g, b, 255 );
		CrosshairDrawVerticalBarSubpixel( iBarX, (float)iCenterY - flGap - (float)iLength, iThickness, iLength, r, g, b, 255 );
		CrosshairDrawVerticalBarSubpixel( iBarX, (float)iCenterY + flGap + 1.0f, iThickness, iLength, r, g, b, 255 );
	}

	if( bDrawDotOnly )
	{
		CrosshairFillRectOverdraw( iCenterX - ( iDotSize / 2 ), iCenterY - ( iDotSize / 2 ), iDotSize, iDotSize, r, g, b, 255 );
	}
}

static void UpdateWeaponHistoryGap( const wrect_t& rect )
{
	const int height = rect.bottom - rect.top;
	if( height > 0 )
	{
		gHR.iHistoryGap = Q_max( gHR.iHistoryGap, height );
	}
}

static int LoadWeaponManifestEntries( const char *weaponName, HudAssetEntry **outEntries )
{
	if( outEntries )
	{
		*outEntries = NULL;
	}

	if( !weaponName || !weaponName[0] || !outEntries )
	{
		return 0;
	}

	char manifestPath[256];
	sprintf( manifestPath, "sprites/hud/weapons/%s.json", weaponName );

	int count = Hud_LoadAssetManifestFile( manifestPath, outEntries );
	if( count > 0 )
	{
		return count;
	}

	sprintf( manifestPath, "sprites/%s.json", weaponName );
	return Hud_LoadAssetManifestFile( manifestPath, outEntries );
}

static void TryLoadWeaponManifestSprite( const HudAssetEntry *entries, int count, const char *id, HSPRITE& sprite, wrect_t& rect )
{
	if( sprite )
	{
		return;
	}

	HSPRITE loadedSprite = 0;
	wrect_t loadedRect;
	memset( &loadedRect, 0, sizeof( loadedRect ) );

	if( Hud_LoadManifestSpriteById( entries, count, id, &loadedSprite, &loadedRect ) )
	{
		sprite = loadedSprite;
		rect = loadedRect;
		UpdateWeaponHistoryGap( rect );
	}
}

static void TryLoadLegacyWeaponSprite( client_sprite_t *pList, int iRes, int iCount, const char *name, HSPRITE& sprite, wrect_t& rect )
{
	if( sprite )
	{
		return;
	}

	client_sprite_t *p = GetSpriteList( pList, name, iRes, iCount );
	if( !p )
	{
		return;
	}

	char path[256];
	sprintf( path, "sprites/%s.spr", p->szSprite );
	sprite = SPR_Load( path );
	rect = p->rc;
	UpdateWeaponHistoryGap( rect );
}

void WeaponsResource::LoadAllWeaponSprites( void )
{
	for( int i = 0; i < MAX_WEAPONS; i++ )
	{
		if( rgWeapons[i].iId )
			LoadWeaponSprites( &rgWeapons[i] );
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
	int iRes;

	iRes = GetSpriteRes( ScreenWidth, ScreenHeight );

	char sz[256];

	if( !pWeapon )
		return;

	memset( &pWeapon->rcActive, 0, sizeof(wrect_t) );
	memset( &pWeapon->rcInactive, 0, sizeof(wrect_t) );
	memset( &pWeapon->rcAmmo, 0, sizeof(wrect_t) );
	memset( &pWeapon->rcAmmo2, 0, sizeof(wrect_t) );
	memset( &pWeapon->rcCrosshair, 0, sizeof(wrect_t) );
	memset( &pWeapon->rcAutoaim, 0, sizeof(wrect_t) );
	memset( &pWeapon->rcZoomedCrosshair, 0, sizeof(wrect_t) );
	memset( &pWeapon->rcZoomedAutoaim, 0, sizeof(wrect_t) );
	pWeapon->hInactive = 0;
	pWeapon->hActive = 0;
	pWeapon->hAmmo = 0;
	pWeapon->hAmmo2 = 0;
	pWeapon->hCrosshair = 0;
	pWeapon->hAutoaim = 0;
	pWeapon->hZoomedCrosshair = 0;
	pWeapon->hZoomedAutoaim = 0;

	HudAssetEntry *manifestEntries = NULL;
	const int manifestCount = LoadWeaponManifestEntries( pWeapon->szName, &manifestEntries );

	TryLoadWeaponManifestSprite( manifestEntries, manifestCount, "crosshair", pWeapon->hCrosshair, pWeapon->rcCrosshair );
	TryLoadWeaponManifestSprite( manifestEntries, manifestCount, "autoaim", pWeapon->hAutoaim, pWeapon->rcAutoaim );
	TryLoadWeaponManifestSprite( manifestEntries, manifestCount, "zoom", pWeapon->hZoomedCrosshair, pWeapon->rcZoomedCrosshair );
	TryLoadWeaponManifestSprite( manifestEntries, manifestCount, "zoom_autoaim", pWeapon->hZoomedAutoaim, pWeapon->rcZoomedAutoaim );
	TryLoadWeaponManifestSprite( manifestEntries, manifestCount, "weapon", pWeapon->hInactive, pWeapon->rcInactive );
	TryLoadWeaponManifestSprite( manifestEntries, manifestCount, "weapon_s", pWeapon->hActive, pWeapon->rcActive );
	TryLoadWeaponManifestSprite( manifestEntries, manifestCount, "ammo", pWeapon->hAmmo, pWeapon->rcAmmo );
	TryLoadWeaponManifestSprite( manifestEntries, manifestCount, "ammo2", pWeapon->hAmmo2, pWeapon->rcAmmo2 );
	Hud_FreeAssetManifestEntries( manifestEntries );

	sprintf( sz, "sprites/%s.txt", pWeapon->szName );
	int legacyCount = 0;
	client_sprite_t *pList = SPR_GetList( sz, &legacyCount );

	if( pList )
	{
		TryLoadLegacyWeaponSprite( pList, iRes, legacyCount, "crosshair", pWeapon->hCrosshair, pWeapon->rcCrosshair );
		TryLoadLegacyWeaponSprite( pList, iRes, legacyCount, "autoaim", pWeapon->hAutoaim, pWeapon->rcAutoaim );
		TryLoadLegacyWeaponSprite( pList, iRes, legacyCount, "zoom", pWeapon->hZoomedCrosshair, pWeapon->rcZoomedCrosshair );
		TryLoadLegacyWeaponSprite( pList, iRes, legacyCount, "zoom_autoaim", pWeapon->hZoomedAutoaim, pWeapon->rcZoomedAutoaim );
		TryLoadLegacyWeaponSprite( pList, iRes, legacyCount, "weapon", pWeapon->hInactive, pWeapon->rcInactive );
		TryLoadLegacyWeaponSprite( pList, iRes, legacyCount, "weapon_s", pWeapon->hActive, pWeapon->rcActive );
		TryLoadLegacyWeaponSprite( pList, iRes, legacyCount, "ammo", pWeapon->hAmmo, pWeapon->rcAmmo );
		TryLoadLegacyWeaponSprite( pList, iRes, legacyCount, "ammo2", pWeapon->hAmmo2, pWeapon->rcAmmo2 );
	}

	if( !pWeapon->hZoomedCrosshair )
	{
		pWeapon->hZoomedCrosshair = pWeapon->hCrosshair; //default to non-zoomed crosshair
		pWeapon->rcZoomedCrosshair = pWeapon->rcCrosshair;
	}

	if( !pWeapon->hZoomedAutoaim )
	{
		pWeapon->hZoomedAutoaim = pWeapon->hZoomedCrosshair;  //default to zoomed crosshair
		pWeapon->rcZoomedAutoaim = pWeapon->rcZoomedCrosshair;
	}
}

// Returns the first weapon for a given slot.
WEAPON *WeaponsResource::GetFirstPos( int iSlot )
{
	WEAPON *pret = NULL;

	for( int i = 0; i < MAX_WEAPON_POSITIONS; i++ )
	{
		if ( rgSlots[iSlot][i] && HasAmmo( rgSlots[iSlot][i] ) )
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
	
	if ( !p || !gWR.HasAmmo( p ) )
		return GetNextActivePos( iSlot, iSlotPos + 1 );

	return p;
}

int giBucketHeight, giBucketWidth, giABHeight, giABWidth; // Ammo Bar width and height

HSPRITE ghsprBuckets;					// Sprite for top row of weapons menu

DECLARE_MESSAGE( m_Ammo, CurWeapon )	// Current weapon and clip
DECLARE_MESSAGE( m_Ammo, WeaponList )	// new weapon type
DECLARE_MESSAGE( m_Ammo, AmmoX )		// update known ammo type's count
DECLARE_MESSAGE( m_Ammo, AmmoPickup )	// flashes an ammo pickup record
DECLARE_MESSAGE( m_Ammo, WeapPickup )    // flashes a weapon pickup record
DECLARE_MESSAGE( m_Ammo, HideWeapon )	// hides the weapon, ammo, and crosshair displays temporarily
DECLARE_MESSAGE( m_Ammo, ItemPickup )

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

int CHudAmmo::Init( void )
{
	gHUD.AddHudElem( this );

	HOOK_MESSAGE( CurWeapon );
	HOOK_MESSAGE( WeaponList );
	HOOK_MESSAGE( AmmoPickup );
	HOOK_MESSAGE( WeapPickup );
	HOOK_MESSAGE( ItemPickup );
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

	Reset();

	CVAR_CREATE( "hud_drawhistory_time", HISTORY_DRAW_TIME, 0 );
	CVAR_CREATE( "hud_fastswitch", "0", FCVAR_ARCHIVE );		// controls whether or not weapons can be selected in one keypress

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
	gHUD.m_iHideHUDDisplay = 0;

	gWR.Reset();
	gHR.Reset();
	memset( m_flSpreadBase, 0, sizeof( m_flSpreadBase ) );
	memset( m_flSpreadLastUpdate, 0, sizeof( m_flSpreadLastUpdate ) );

	//VidInit();
	wrect_t nullrc = {0,};
	SetCrosshair( 0, nullrc, 0, 0, 0 ); // reset crosshair
	m_pWeapon = NULL; // reset last weapon
}

int CHudAmmo::VidInit( void )
{
	gWR.LoadAllWeaponSprites();

	// a1ba: Force load a dot crosshair from the common crosshairs sprite.
	// We use standard coordinates for the 357 dot as a reliable fallback.
	m_hDot = SPR_Load( "sprites/crosshairs.spr" );
	m_rcDot.left = 48;
	m_rcDot.top = 0;
	m_rcDot.right = 72;
	m_rcDot.bottom = 24;

	// Load sprites for buckets (top row of weapon menu)
	m_HUD_bucket0 = gHUD.GetSpriteIndex( "bucket1" );
	m_HUD_selection = gHUD.GetSpriteIndex( "selection" );

	ghsprBuckets = gHUD.GetSprite( m_HUD_bucket0 );
	giBucketWidth = gHUD.GetSpriteRect( m_HUD_bucket0 ).right - gHUD.GetSpriteRect( m_HUD_bucket0 ).left;
	giBucketHeight = gHUD.GetSpriteRect( m_HUD_bucket0 ).bottom - gHUD.GetSpriteRect( m_HUD_bucket0 ).top;

	gHR.iHistoryGap = gHUD.GetSpriteRect( m_HUD_bucket0 ).bottom - gHUD.GetSpriteRect( m_HUD_bucket0 ).top;

	// If we've already loaded weapons, let's get new sprites
	gWR.LoadAllWeaponSprites();

	const int res = GetSpriteRes( ScreenWidth, ScreenHeight );
	int factor;
	if( res >= 2560 )
		factor = 4;
	else if( res >= 1280 )
		factor = 3;
	else if( res >= 640 )
		factor = 2;
	else
		factor = 1;

	giABWidth = 10 * factor;
	giABHeight = 2 * factor;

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

	if( !gpActiveSel )
		return;

	// has the player selected one?
	if( gHUD.m_iKeyBits & IN_ATTACK )
	{
		if( gpActiveSel != (WEAPON *) 1 )
		{
			ServerCmd( gpActiveSel->szName );
			g_weaponselect = gpActiveSel->iId;
		}

		gpLastSel = gpActiveSel;
		gpActiveSel = NULL;
		gHUD.m_iKeyBits &= ~IN_ATTACK;

		PlaySound( "common/wpn_select.wav", 1 );
	}

}

void CHudAmmo::UpdateWeaponSpread( int iWeaponId, float flNow )
{
	if( iWeaponId <= 0 || iWeaponId >= MAX_WEAPONS )
		return;

	const WeaponSpreadTuning tuning = WeaponSpreadGetTuning( iWeaponId );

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
	UpdateWeaponSpread( iWeaponId, flNow );
	return WeaponSpreadGetCurrent(
		m_flSpreadBase[iWeaponId],
		WeaponSpreadGetTuning( iWeaponId ),
		CrosshairIsADSActive(),
		CrosshairIsSprintActive() );
}

void CHudAmmo::NotifyWeaponFired( int iWeaponId, float flPreShotSpread, float flPostShotSpread )
{
	if( !CrosshairWeaponUsesDynamicSpread( iWeaponId ) )
		return;

	const float flNow = CrosshairGetTime();
	const WeaponSpreadTuning tuning = WeaponSpreadGetTuning( iWeaponId );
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

void CHudAmmo::DrawCrosshairOverlay( void )
{
	if( ( gHUD.m_iHideHUDDisplay & ( HIDEHUD_WEAPONS | HIDEHUD_ALL ) ) || !m_pWeapon )
	{
		CrosshairUpdateEngineOverlay( NULL );
		return;
	}

	CrosshairUpdateEngineOverlay( m_pWeapon );

	if( CrosshairWeaponUsesDynamicSpread( m_pWeapon->iId ) && !CrosshairShouldUseScopeOverlay( m_pWeapon ) )
	{
		const float flNow = CrosshairGetTime();
		const WeaponSpreadTuning tuning = WeaponSpreadGetTuning( m_pWeapon->iId );
		const float flSpread = GetWeaponSpread( m_pWeapon->iId, flNow );
		CrosshairDrawDynamicBars( m_pWeapon, flSpread, tuning );
	}
}

//
// Helper function to return a Ammo pointer from id
//
HSPRITE* WeaponsResource::GetAmmoPicFromWeapon( int iAmmoId, wrect_t& rect )
{
	for( int i = 0; i < MAX_WEAPONS; i++ )
	{
		if( rgWeapons[i].iAmmoType == iAmmoId )
		{
			rect = rgWeapons[i].rcAmmo;
			return &rgWeapons[i].hAmmo;
		}
		else if( rgWeapons[i].iAmmo2Type == iAmmoId )
		{
			rect = rgWeapons[i].rcAmmo2;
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

	if( iSlot > MAX_WEAPON_SLOTS )
		return;

	if( gHUD.m_fPlayerDead || gHUD.m_iHideHUDDisplay & ( HIDEHUD_WEAPONS | HIDEHUD_ALL ) )
		return;

	if ( !( gHUD.m_iWeaponBits & ( 1 << ( WEAPON_SUIT ) ) ) )
		return;

	if( ! ( gHUD.m_iWeaponBits & ~( 1 << ( WEAPON_SUIT ) ) ) )
		return;

	WEAPON *p = NULL;
	bool fastSwitch = CVAR_GET_FLOAT( "hud_fastswitch" ) != 0;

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
				return;
			}
		}
	}
	else
	{
		PlaySound( "common/wpn_moveselect.wav", 1 );
		if ( gpActiveSel )
			p = GetNextActivePos( gpActiveSel->iSlot, gpActiveSel->iSlotPos );
		if ( !p )
			p = GetFirstPos( iSlot );
	}

	
	if ( !p )  // no selection found
	{
		// just display the weapon list, unless fastswitch is on just ignore it
		if ( !fastSwitch )
			gpActiveSel = (WEAPON *)1;
		else
			gpActiveSel = NULL;
	}
	else 
		gpActiveSel = p;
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
	int iCount = READ_BYTE();

	gWR.SetAmmo( iIndex, abs( iCount ) );

	return 1;
}

int CHudAmmo::MsgFunc_AmmoPickup( const char *pszName, int iSize, void *pbuf )
{
	BEGIN_READ( pbuf, iSize );
	int iIndex = READ_BYTE();
	int iCount = READ_BYTE();

	// Add ammo to the history
	gHR.AddToHistory( HISTSLOT_AMMO, iIndex, abs( iCount ) );

	return 1;
}

int CHudAmmo::MsgFunc_WeapPickup( const char *pszName, int iSize, void *pbuf )
{
	BEGIN_READ( pbuf, iSize );
	int iIndex = READ_BYTE();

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

	CrosshairUpdateEngineOverlay( m_pWeapon );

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
	gWR.SelectSlot(iSlot, FALSE, 1);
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
		PlaySound( "common/wpn_hudoff.wav", 1 );
	}
	else
		ClientCmd( "escape" );
}


// Selects the next item in the weapon menu
void CHudAmmo::UserCmd_NextWeapon( void )
{
	if( gHUD.m_fPlayerDead || ( gHUD.m_iHideHUDDisplay & ( HIDEHUD_WEAPONS | HIDEHUD_ALL ) ) )
		return;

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
		for( ; slot < MAX_WEAPON_SLOTS; slot++ )
		{
			for( ; pos < MAX_WEAPON_POSITIONS; pos++ )
			{
				WEAPON *wsp = gWR.GetWeaponSlot( slot, pos );

				if( wsp && gWR.HasAmmo( wsp ) )
				{
					gpActiveSel = wsp;
					return;
				}
			}

			pos = 0;
		}

		slot = 0;  // start looking from the first slot again
	}

	gpActiveSel = NULL;
}

// Selects the previous item in the menu
void CHudAmmo::UserCmd_PrevWeapon( void )
{
	if( gHUD.m_fPlayerDead || ( gHUD.m_iHideHUDDisplay & ( HIDEHUD_WEAPONS | HIDEHUD_ALL ) ) )
		return;

	if( !gpActiveSel || gpActiveSel == (WEAPON*) 1 )
		gpActiveSel = m_pWeapon;

	int pos = MAX_WEAPON_POSITIONS - 1;
	int slot = MAX_WEAPON_SLOTS - 1;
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

				if( wsp && gWR.HasAmmo( wsp ) )
				{
					gpActiveSel = wsp;
					return;
				}
			}

			pos = MAX_WEAPON_POSITIONS - 1;
		}
		
		slot = MAX_WEAPON_SLOTS - 1;
	}

	gpActiveSel = NULL;
}

//-------------------------------------------------------------------------
// Drawing code
//-------------------------------------------------------------------------
int CHudAmmo::Draw( float flTime )
{
	int a, x, y, r, g, b;
	int AmmoWidth;

	if( !( gHUD.m_iWeaponBits & ( 1 << ( WEAPON_SUIT ) ) ) )
		return 1;

	if( ( gHUD.m_iHideHUDDisplay & ( HIDEHUD_WEAPONS | HIDEHUD_ALL ) ) )
		return 1;

	// Draw Weapon Menu
	DrawWList( flTime );

	// Draw ammo pickup history
	gHR.DrawAmmoHistory( flTime );

	if( !( m_iFlags & HUD_ACTIVE ) )
		return 0;

	if( !m_pWeapon )
		return 0;

	WEAPON *pw = m_pWeapon; // shorthand

	// SPR_Draw Ammo
	if( ( pw->iAmmoType < 0 ) && ( pw->iAmmo2Type < 0 ) )
		return 0;

	int iFlags = DHN_DRAWZERO; // draw 0 values

	AmmoWidth = gHUD.GetSpriteRect( gHUD.m_HUD_number_0 ).right - gHUD.GetSpriteRect( gHUD.m_HUD_number_0 ).left;

	a = (int)Q_max( MIN_ALPHA, m_fFade );

	if( m_fFade > 0 )
		m_fFade -= ( (float)gHUD.m_flTimeDelta * 20.0f );

	if( gHUD.m_iHideHUDDisplay & HIDEHUD_NOHEV )
	{
		UnpackRGB( r, g, b, RGB_REDISH );
	}
	else
	{
		UnpackRGB( r, g, b, RGB_YELLOWISH );
	}

	ScaleColors( r, g, b, a );

	// Does this weapon have a clip?
	y = ScreenHeight - gHUD.m_iFontHeight - gHUD.m_iFontHeight / 2;
	y += gHUD.m_iHudNumbersYOffset; // a1ba: fix HL25 HUD vertical inconsistensy

	// Does weapon have any ammo at all?
	if( m_pWeapon->iAmmoType > 0 )
	{
		int iIconWidth = m_pWeapon->rcAmmo.right - m_pWeapon->rcAmmo.left;

		if( pw->iClip >= 0 )
		{
			// room for the number and the '|' and the current ammo
			x = ScreenWidth - ( 8 * AmmoWidth ) - iIconWidth;
			x = gHUD.DrawHudNumber( x, y, iFlags | DHN_3DIGITS, pw->iClip, r, g, b );

			/*wrect_t rc;
			rc.top = 0;
			rc.left = 0;
			rc.right = AmmoWidth;
			rc.bottom = 100;*/

			int iBarWidth =  AmmoWidth / 10;

			x += AmmoWidth / 2;

			if( gHUD.m_iHideHUDDisplay & HIDEHUD_NOHEV )
			{
				UnpackRGB( r, g, b, RGB_REDISH );
			}
			else
			{
				UnpackRGB( r, g, b, RGB_YELLOWISH );
			}

			// draw the | bar
			FillRGBA( x, y, iBarWidth, gHUD.m_iFontHeight, r, g, b, a );

			x += iBarWidth + AmmoWidth / 2;

			// GL Seems to need this
			ScaleColors( r, g, b, a );
			x = gHUD.DrawHudNumber( x, y, iFlags | DHN_3DIGITS, gWR.CountAmmo( pw->iAmmoType ), r, g, b );
		}
		else
		{
			// SPR_Draw a bullets only line
			x = ScreenWidth - 4 * AmmoWidth - iIconWidth;
			x = gHUD.DrawHudNumber( x, y, iFlags | DHN_3DIGITS, gWR.CountAmmo( pw->iAmmoType ), r, g, b );
		}

		// Draw the ammo Icon
		int iOffset = ( m_pWeapon->rcAmmo.bottom - m_pWeapon->rcAmmo.top ) / 8;
		SPR_Set( m_pWeapon->hAmmo, r, g, b );
		SPR_DrawAdditive( 0, x, y - iOffset, &m_pWeapon->rcAmmo );
	}

	// Does weapon have seconday ammo?
	if( pw->iAmmo2Type > 0 )
	{
		int iIconWidth = m_pWeapon->rcAmmo2.right - m_pWeapon->rcAmmo2.left;

		// Do we have secondary ammo?
		if( ( pw->iAmmo2Type != 0 ) && ( gWR.CountAmmo( pw->iAmmo2Type ) > 0 ) )
		{
			y -= gHUD.m_iFontHeight + gHUD.m_iFontHeight / 4;
			x = ScreenWidth - 4 * AmmoWidth - iIconWidth;
			x = gHUD.DrawHudNumber( x, y, iFlags | DHN_3DIGITS, gWR.CountAmmo( pw->iAmmo2Type ), r, g, b );

			// Draw the ammo Icon
			SPR_Set( m_pWeapon->hAmmo2, r, g, b );
			int iOffset = ( m_pWeapon->rcAmmo2.bottom - m_pWeapon->rcAmmo2.top) / 8;
			SPR_DrawAdditive(0, x, y - iOffset, &m_pWeapon->rcAmmo2 );
		}
	}
	return 1;
}

//
// Draws the ammo bar on the hud
//
int DrawBar( int x, int y, int width, int height, float f )
{
	int r, g, b;

	if( f < 0 )
		f = 0;
	if( f > 1 )
		f = 1;

	if( f )
	{
		int w = f * width;

		// Always show at least one pixel if we have ammo.
		if( w <= 0 )
			w = 1;
		UnpackRGB( r, g, b, RGB_GREENISH );
		FillRGBA( x, y, w, height, r, g, b, 255 );
		x += w;
		width -= w;
	}
	if( gHUD.m_iHideHUDDisplay & HIDEHUD_NOHEV )
		UnpackRGB( r, g, b, RGB_REDISH );
	else
		UnpackRGB( r, g, b, RGB_YELLOWISH );

	FillRGBA( x, y, width, height, r, g, b, 128 );

	return ( x + width );
}

void DrawAmmoBar( WEAPON *p, int x, int y, int width, int height )
{
	if( !p )
		return;

	if( p->iAmmoType != -1 )
	{
		if( !gWR.CountAmmo( p->iAmmoType ) )
			return;

		float f = (float)gWR.CountAmmo( p->iAmmoType ) / (float)p->iMax1;
		
		x = DrawBar( x, y, width, height, f );

		// Do we have secondary ammo too?
		if( p->iAmmo2Type != -1 )
		{
			f = (float)gWR.CountAmmo( p->iAmmo2Type ) / (float)p->iMax2;

			x += 5; //!!!

			DrawBar( x, y, width, height, f );
		}
	}
}

//
// Draw Weapon Menu
//
int CHudAmmo::DrawWList( float flTime )
{
	int r, g, b, x, y, a, i;

	if( !gpActiveSel )
		return 0;

	int iActiveSlot;

	if( gpActiveSel == (WEAPON *) 1 )
		iActiveSlot = -1;	// current slot has no weapons
	else 
		iActiveSlot = gpActiveSel->iSlot;

	x = 10; //!!!
	y = 10; //!!!

	// Ensure that there are available choices in the active slot
	if( iActiveSlot > 0 )
	{
		if( !gWR.GetFirstPos( iActiveSlot ) )
		{
			gpActiveSel = (WEAPON *) 1;
			iActiveSlot = -1;
		}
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
			a = 192;

		ScaleColors( r, g, b, 255 );
		SPR_Set( gHUD.GetSprite( m_HUD_bucket0 + i ), r, g, b );

		// make active slot wide enough to accomodate gun pictures
		if( i == iActiveSlot )
		{
			WEAPON *p = gWR.GetFirstPos( iActiveSlot );
			if( p )
				iWidth = p->rcActive.right - p->rcActive.left;
			else
				iWidth = giBucketWidth;
		}
		else
			iWidth = giBucketWidth;

		SPR_DrawAdditive( 0, x, y, &gHUD.GetSpriteRect( m_HUD_bucket0 + i ) );
		
		x += iWidth + 5;
	}

	a = 128; //!!!
	x = 10;

	// Draw all of the buckets
	for( i = 0; i < MAX_WEAPON_SLOTS; i++ )
	{
		y = giBucketHeight + 10;

		// If this is the active slot, draw the bigger pictures,
		// otherwise just draw boxes
		if( i == iActiveSlot )
		{
			WEAPON *p = gWR.GetFirstPos( i );
			int iWidth = giBucketWidth;
			if( p )
				iWidth = p->rcActive.right - p->rcActive.left;

			for( int iPos = 0; iPos < MAX_WEAPON_POSITIONS; iPos++ )
			{
				p = gWR.GetWeaponSlot( i, iPos );

				if( !p || !p->iId )
					continue;

				if( gHUD.m_iHideHUDDisplay & HIDEHUD_NOHEV )
					UnpackRGB( r, g, b, RGB_REDISH );
				else
					UnpackRGB( r, g, b, RGB_YELLOWISH );

				// if active, then we must have ammo.
				if( gpActiveSel == p )
				{
					SPR_Set( p->hActive, r, g, b );
					SPR_DrawAdditive( 0, x, y, &p->rcActive );

					SPR_Set( gHUD.GetSprite( m_HUD_selection ), r, g, b );
					SPR_DrawAdditive( 0, x, y, &gHUD.GetSpriteRect( m_HUD_selection ) );
				}
				else
				{
					// Draw Weapon if Red if no ammo
					if( gWR.HasAmmo( p ) )
						ScaleColors( r, g, b, 192 );
					else
					{
						UnpackRGB( r, g, b, RGB_REDISH );
						ScaleColors( r, g, b, 128 );
					}

					SPR_Set( p->hInactive, r, g, b );
					SPR_DrawAdditive( 0, x, y, &p->rcInactive );
				}

				// Draw Ammo Bar
				DrawAmmoBar( p, x + giABWidth / 2, y, giABWidth, giABHeight );
				
				y += p->rcActive.bottom - p->rcActive.top + 5;
			}

			x += iWidth + 5;
		}
		else
		{
			// Draw Row of weapons.
			if( gHUD.m_iHideHUDDisplay & HIDEHUD_NOHEV )
				UnpackRGB( r, g, b, RGB_REDISH );
			else
				UnpackRGB( r, g, b, RGB_YELLOWISH );

			for( int iPos = 0; iPos < MAX_WEAPON_POSITIONS; iPos++ )
			{
				WEAPON *p = gWR.GetWeaponSlot( i, iPos );

				if( !p || !p->iId )
					continue;

				if( gWR.HasAmmo( p ) )
				{
					if( gHUD.m_iHideHUDDisplay & HIDEHUD_NOHEV )
						UnpackRGB( r, g, b, RGB_REDISH );
					else
						UnpackRGB( r, g, b, RGB_YELLOWISH );
					a = 128;
				}
				else
				{
					UnpackRGB( r, g, b, RGB_REDISH );
					a = 96;
				}

				FillRGBA( x, y, giBucketWidth, giBucketHeight, r, g, b, a );

				y += giBucketHeight + 5;
			}

			x += giBucketWidth + 5;
		}
	}

	return 1;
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
