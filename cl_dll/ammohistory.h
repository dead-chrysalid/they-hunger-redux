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

	void PickupWeapon( WEAPON *wp )
	{
		rgSlots[wp->iSlot][wp->iSlotPos] = wp;
	}

	void DropWeapon( WEAPON *wp )
	{
		rgSlots[wp->iSlot][wp->iSlotPos] = NULL;
	}

	void DropAllWeapons( void )
	{
		for( int i = 0; i < MAX_WEAPONS; i++ )
		{
			if( rgWeapons[i].iId )
				DropWeapon( &rgWeapons[i] );
		}
	}

	WEAPON* GetWeaponSlot( int slot, int pos ) { return rgSlots[slot][pos]; }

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

#define MAX_HISTORY 6
enum {
	HISTSLOT_EMPTY,
	HISTSLOT_AMMO,
	HISTSLOT_WEAP,
	HISTSLOT_ITEM
};

class HistoryResource
{
private:
	struct HIST_ITEM {
		int type;
		float CreateTime;
		float MoveStartTime;
		float MoveFromY;
		int iCount;
		int iId;
		char szName[64];
	};

	HIST_ITEM rgAmmoHistory[MAX_HISTORY];
	HIST_ITEM m_LeavingHistory;
	HIST_ITEM *m_PendingHistory;
	int m_iPendingHistoryCount;
	int m_iPendingHistoryCapacity;
	float m_flNextHistoryClearTime;
	bool m_bHistoryClearing;
	int m_HUD_pickupHistoryBackground;

	int GetRecordHeight( const HIST_ITEM& item ) const;
	int GetRecordTop( int index ) const;
	void ClearRecord( HIST_ITEM& item );
	bool EnsurePendingCapacity( int capacity );
	void QueueRecord( const HIST_ITEM& item );
	bool PopQueuedRecord( HIST_ITEM& item );
	void InsertVisibleRecord( const HIST_ITEM& item );
	void FillVisibleFromQueue( bool delayClear );
	void ClearBottomRecord( void );
	void AdvanceHistory( float flTime );
	void DrawRecord( const HIST_ITEM& item, int x, int y, int alpha );

public:
	HistoryResource() :
		m_PendingHistory( NULL ),
		m_iPendingHistoryCount( 0 ),
		m_iPendingHistoryCapacity( 0 ),
		m_flNextHistoryClearTime( 0.0f ),
		m_bHistoryClearing( false ),
		m_HUD_pickupHistoryBackground( -1 )
	{
		memset( rgAmmoHistory, 0, sizeof rgAmmoHistory );
		memset( &m_LeavingHistory, 0, sizeof m_LeavingHistory );
		iHistoryGap = 0;
		iCurrentHistorySlot = 0;
	}

	~HistoryResource()
	{
		delete[] m_PendingHistory;
	}

	void Init( void )
	{
		Reset();
	}

	void VidInit( void );

	void Reset( void )
	{
		memset( rgAmmoHistory, 0, sizeof rgAmmoHistory );
		memset( &m_LeavingHistory, 0, sizeof m_LeavingHistory );
		m_iPendingHistoryCount = 0;
		m_flNextHistoryClearTime = 0.0f;
		m_bHistoryClearing = false;
		iCurrentHistorySlot = 0;
	}

	int iHistoryGap;
	int iCurrentHistorySlot;

	void AddToHistory( int iType, int iId, int iCount = 0 );
	void AddToHistory( int iType, const char *szName, int iCount = 0 );

	void CheckClearHistory( void );
	int DrawAmmoHistory( float flTime );
};

extern HistoryResource gHR;
#endif // AMMOHISTORY_H
