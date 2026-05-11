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
#pragma once
#if !defined(__AMMO_H__)
#define __AMMO_H__

#define MAX_WEAPON_NAME 128
#define MAX_AMMO_NAME 64

#define WEAPON_FLAGS_SELECTONEMPTY	1

#define WEAPON_IS_ONTARGET 0x40

struct WEAPON
{
	char	szName[MAX_WEAPON_NAME];
	char	szAmmo1Name[MAX_AMMO_NAME];
	char	szAmmo2Name[MAX_AMMO_NAME];
	int		iAmmoType;
	int		iAmmo2Type;
	int		iMax1;
	int		iMax2;
	int		iSlot;
	int		iSlotPos;
	int		iFlags;
	int		iId;
	int		iClip;

	int		iCount;		// # of itesm in plist

	HSPRITE hActive;
	wrect_t rcActive;
	wrect_t rcActiveLogical;
	int bActivePreserveColor;
	HSPRITE hInactive;
	wrect_t rcInactive;
	wrect_t rcInactiveLogical;
	int bInactivePreserveColor;
	HSPRITE hMenuIcon;
	wrect_t rcMenuIcon;
	wrect_t rcMenuIconLogical;
	int bMenuIconPreserveColor;
	HSPRITE hMenuShadow;
	wrect_t rcMenuShadow;
	wrect_t rcMenuShadowLogical;
	int bMenuShadowPreserveColor;
	HSPRITE	hAmmo;
	wrect_t rcAmmo;
	wrect_t rcAmmoLogical;
	int bAmmoPreserveColor;
	HSPRITE hAmmo2;
	wrect_t rcAmmo2;
	wrect_t rcAmmo2Logical;
	int bAmmo2PreserveColor;
	HSPRITE hCrosshair;
	wrect_t rcCrosshair;
	wrect_t rcCrosshairLogical;
	int bCrosshairPreserveColor;
	HSPRITE hAutoaim;
	wrect_t rcAutoaim;
	wrect_t rcAutoaimLogical;
	int bAutoaimPreserveColor;
	HSPRITE hZoomedCrosshair;
	wrect_t rcZoomedCrosshair;
	wrect_t rcZoomedCrosshairLogical;
	int bZoomedCrosshairPreserveColor;
	HSPRITE hZoomedAutoaim;
	wrect_t rcZoomedAutoaim;
	wrect_t rcZoomedAutoaimLogical;
	int bZoomedAutoaimPreserveColor;
};

typedef int AMMO;

struct AMMO_SPRITE
{
	char szName[MAX_AMMO_NAME];
	HSPRITE hSprite;
	wrect_t rc;
	wrect_t rcLogical;
	int bPreserveColor;
};

inline int WeaponHudSpriteWidth( const wrect_t& rect, const wrect_t& logicalRect )
{
	const int logicalWidth = logicalRect.right - logicalRect.left;
	return logicalWidth > 0 ? logicalWidth : ( rect.right - rect.left );
}

inline int WeaponHudSpriteHeight( const wrect_t& rect, const wrect_t& logicalRect )
{
	const int logicalHeight = logicalRect.bottom - logicalRect.top;
	return logicalHeight > 0 ? logicalHeight : ( rect.bottom - rect.top );
}
#endif
