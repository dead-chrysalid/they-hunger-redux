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
// ammohistory.h
//
#pragma once
#if !defined(AMMOHISTORY_H)
#define AMMOHISTORY_H

#if defined(min)
#undef min
#endif
#if defined(max)
#undef max
#endif
#if defined(fabs)
#pragma push_macro("fabs")
#undef fabs
#define HUD_V6_RESTORE_FABS_MACRO
#endif
#include "hud_v6_toast_logic.h"
#if defined(HUD_V6_RESTORE_FABS_MACRO)
#pragma pop_macro("fabs")
#undef HUD_V6_RESTORE_FABS_MACRO
#endif

// this is the max number of items in each bucket
#define MAX_WEAPON_POSITIONS		MAX_WEAPON_SLOTS

struct HudAssetEntry;

class WeaponsResource
{
private:
	// Information about weapons & ammo
	WEAPON		rgWeapons[MAX_WEAPONS];	// Weapons Array

	// counts of weapons * ammo
	WEAPON*		rgSlots[MAX_WEAPON_SLOTS + 1][MAX_WEAPON_POSITIONS + 1];	// The slots currently in use by weapons.  The value is a pointer to the weapon;  if it's NULL, no weapon is there
	int			riAmmo[MAX_AMMO_TYPES];					// count of each ammo type
	AMMO_SPRITE	rgAmmoSprites[MAX_AMMO_TYPES];
	int			iRememberedWeaponBits;

public:
	void Init( void )
	{
		memset( rgWeapons, 0, sizeof rgWeapons );
		memset( rgAmmoSprites, 0, sizeof rgAmmoSprites );
		Reset();
	}

	void Reset( void )
	{
		iOldWeaponBits = 0;
		iRememberedWeaponBits = 0;
		memset( rgSlots, 0, sizeof rgSlots );
		memset( riAmmo, 0, sizeof riAmmo );
	}

///// WEAPON /////
	int			iOldWeaponBits;

	WEAPON *GetWeapon( int iId ) { return &rgWeapons[iId]; }
	void AddWeapon( WEAPON *wp ) 
	{ 
		rgWeapons[wp->iId] = *wp;	
		LoadWeaponSprites( &rgWeapons[wp->iId] );
	}

	void PickupWeapon( WEAPON *wp );
	void DropWeapon( WEAPON *wp );

	void DropAllWeapons( void )
	{
		iRememberedWeaponBits = 0;
		memset( rgSlots, 0, sizeof rgSlots );
	}

	WEAPON* GetWeaponSlot( int slot, int pos ) { return rgSlots[slot][pos]; }
	WEAPON* GetFirstWeapon( int iSlot );

	void LoadWeaponSprites( WEAPON* wp );
	void LoadAllWeaponSprites( void );
	void LoadAmmoSprites( const HudAssetEntry *entries, int count );
	void RegisterAmmoSpriteName( int iAmmoId, const char *name );
	const char *GetAmmoName( int iAmmoId ) const
	{
		if( iAmmoId <= 0 || iAmmoId >= MAX_AMMO_TYPES || !rgAmmoSprites[iAmmoId].szName[0] )
			return "";

		return rgAmmoSprites[iAmmoId].szName;
	}
	void AssignAmmoSpriteToWeapon( WEAPON *wp );
	WEAPON* GetFirstPos( int iSlot );
	void SelectSlot( int iSlot, int fAdvance, int iDirection );
	WEAPON* GetNextActivePos( int iSlot, int iSlotPos );

	int HasAmmo( WEAPON *p );

///// AMMO /////
	AMMO GetAmmo( int iId ) { return iId; }

	void SetAmmo( int iId, int iCount ) { riAmmo[ iId ] = iCount;	}

	int CountAmmo( int iId );

	HSPRITE* GetAmmoPicFromWeapon( int iAmmoId, wrect_t& rect, wrect_t *logicalRect = NULL, int *preserveColor = NULL );
};

extern WeaponsResource gWR;

#define DEFAULT_HISTORY 12
#define MAX_HISTORY 32
#define SAVE_ZOMBIE_FRAME_COUNT 15
enum {
	HISTSLOT_EMPTY,
	HISTSLOT_AMMO,
	HISTSLOT_WEAP,
	HISTSLOT_ITEM
};

class HistoryResource
{
private:
	HudV6ToastQueue m_ToastQueue;
	int m_iSaveZombieFrames[SAVE_ZOMBIE_FRAME_COUNT];
	float m_flSaveZombieStartTime;
	int m_iToastSprites[HUD_V6_TOAST_ICON_COUNT];

	void AddLine( const char *text, float createTime, HudV6ToastIcon icon );
	void AddWrappedText( const char *text, HudV6ToastIcon icon,
		bool uppercase = true );
	void ExpireLines( float time );
	void StartSaveZombie();
	void DrawSaveZombie( float time );

public:
	HistoryResource()
	{
		for( int i = 0; i < SAVE_ZOMBIE_FRAME_COUNT; ++i )
			m_iSaveZombieFrames[i] = -1;
		m_flSaveZombieStartTime = -1.0f;
		for( int i = 0; i < HUD_V6_TOAST_ICON_COUNT; ++i )
			m_iToastSprites[i] = -1;
		iHistoryGap = 0;
		iCurrentHistorySlot = 0;
	}

	void Init( void )
	{
		Reset();
	}

	void VidInit( void );

	void Reset( void )
	{
		m_ToastQueue.Reset();
		m_flSaveZombieStartTime = -1.0f;
		iCurrentHistorySlot = 0;
	}

	int iHistoryGap;
	int iCurrentHistorySlot;

	void AddToHistory( int iType, int iId, int iCount = 0 );
	void AddToHistory( int iType, const char *szName, int iCount = 0 );
	void ShowGuideUnlock( bool weapon );
	void ShowSaveFeedback();

	void CheckClearHistory( void );
	int DrawAmmoHistory( float flTime );
};

extern HistoryResource gHR;
#endif // AMMOHISTORY_H
