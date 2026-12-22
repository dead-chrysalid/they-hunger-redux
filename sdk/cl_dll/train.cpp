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
// Train.cpp
//
// implementation of CHudAmmo class
//

#include "hud.h"
#include "cl_util.h"
#include <string.h>
#include <stdio.h>
#include "parsemsg.h"

DECLARE_MESSAGE( m_Train, Train )

int CHudTrain::Init( void )
{
	HOOK_MESSAGE( Train );

	m_iPos = 0;
	memset( m_iSprites, -1, sizeof( m_iSprites ) );
	m_iFlags = 0;
	gHUD.AddHudElem( this );

	return 1;
}

int CHudTrain::VidInit( void )
{
	static const char *spriteNames[] = {
		"train_back",
		"train_stop",
		"train_forward1",
		"train_forward2",
		"train_forward3"
	};

	for( int i = 0; i < 5; ++i )
		m_iSprites[i] = gHUD.GetSpriteIndex( spriteNames[i] );

	return 1;
}

int CHudTrain::Draw( float fTime )
{
	const int spriteIndex = m_iPos - 1;
	if( spriteIndex >= 0 && spriteIndex < 5 && m_iSprites[spriteIndex] >= 0 )
	{
		int r, g, b, x, y;

		if( gHUD.m_iHideHUDDisplay & HIDEHUD_NOHEV )
		{
			UnpackRGB( r, g, b, RGB_REDISH );
		}
		else
		{
			UnpackRGB( r, g, b, RGB_YELLOWISH );
		}

		// This should show up to the right and part way up the armor number
		const int width = gHUD.GetSpriteLogicalWidth( m_iSprites[spriteIndex] );
		const int height = gHUD.GetSpriteLogicalHeight( m_iSprites[spriteIndex] );
		y = ScreenHeight - height - gHUD.m_iFontHeight;
		x = ScreenWidth / 3 + width / 4;

		gHUD.DrawSprite( m_iSprites[spriteIndex], x, y, r, g, b, 255 );
	}

	return 1;
}

int CHudTrain::MsgFunc_Train( const char *pszName, int iSize, void *pbuf )
{
	BEGIN_READ( pbuf, iSize );

	// update Train data
	m_iPos = READ_BYTE();

	if( m_iPos )
		m_iFlags |= HUD_ACTIVE;
	else
		m_iFlags &= ~HUD_ACTIVE;

	return 1;
}
