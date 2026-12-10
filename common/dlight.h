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
#if !defined(DLIGHT_H)
#define DLIGHT_H

typedef struct dlight_s
{
	vec3_t		origin;
	float		radius;
	color24		color;
	float		die;	// stop lighting after this time
	float		decay;	// drop this each second
	float		minlight;	// don't add when contributing less
	int		key;
	qboolean		dark;	// subtracts light instead of adding
	float		intensity;	// ray-traced intensity multiplier
} dlight_t;

// Short flashes (muzzle, bullet impact) allocate their lights with a key from this
// range; the ray-traced renderer leaves them out of volumetric scattering.
#define DLIGHT_KEY_FLASH_BASE	0x7FFF0000
#define DLIGHT_KEY_FLASH_COUNT	16
#define DLIGHT_IS_FLASH_KEY( k )	( (k) >= DLIGHT_KEY_FLASH_BASE && (k) < DLIGHT_KEY_FLASH_BASE + DLIGHT_KEY_FLASH_COUNT )

#endif//DLIGHT_H
