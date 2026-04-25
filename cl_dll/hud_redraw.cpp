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
// hud_redraw.cpp
//
#include <cmath>

#include "hud.h"
#include "hud_asset_manifest.h"
#include "cl_util.h"
#include "const.h"
#include "triangleapi.h"

#if USE_VGUI
#include "vgui_TeamFortressViewport.h"
#endif

#define MAX_LOGO_FRAMES 56

int grgLogoFrame[MAX_LOGO_FRAMES] =
{
	1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 13, 13, 13, 13, 13, 12, 11, 10, 9, 8, 14, 15,
	16, 17, 18, 19, 20, 20, 20, 20, 20, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 
	29, 29, 29, 29, 29, 28, 27, 26, 25, 24, 30, 31 
};

extern int g_iVisibleMouse;

float HUD_GetFOV( void );
float g_smoothedWeaponFOV = 0.0f;

extern cvar_t *sensitivity;
// Global camera FOV easing rate (1/seconds).
// Higher values start faster and settle sooner (ease-out/log-like feel).
// This applies to all weapon-driven FOV changes (Glock ADS, snipers, crossbow, etc.).
#define WEAPON_FOV_EASE_RATE	12.0f

extern float g_flSniperAdsBlend;

namespace
{
bool DrawSpriteScaledTriAPI( int spriteIndex, int x, int y, int width, int height, int r, int g, int b, int drawMode, bool preserveColor )
{
	if( !gEngfuncs.pTriAPI )
	{
		return false;
	}

	const HSPRITE spriteHandle = gHUD.GetSprite( spriteIndex );
	if( !spriteHandle )
	{
		return false;
	}

	model_s *pSpriteModel = (model_s *)gEngfuncs.GetSpritePointer( spriteHandle );
	if( !pSpriteModel || !gEngfuncs.pTriAPI->SpriteTexture( pSpriteModel, 0 ) )
	{
		return false;
	}

	const int textureWidth = Q_max( SPR_Width( spriteHandle, 0 ), 1 );
	const int textureHeight = Q_max( SPR_Height( spriteHandle, 0 ), 1 );
	const wrect_t& rect = gHUD.GetSpriteRect( spriteIndex );
	const float u0 = (float)rect.left / (float)textureWidth;
	const float v0 = (float)rect.top / (float)textureHeight;
	const float u1 = (float)rect.right / (float)textureWidth;
	const float v1 = (float)rect.bottom / (float)textureHeight;
	const int renderMode = ( drawMode == HUD_SPRITE_DRAW_ADDITIVE ) ? kRenderTransAdd :
		( drawMode == HUD_SPRITE_DRAW_HOLES ) ? kRenderTransTexture : kRenderNormal;
	const int rawWidth = gEngfuncs.GetWindowCenterX ? gEngfuncs.GetWindowCenterX() * 2 : ScreenWidth;
	const int rawHeight = gEngfuncs.GetWindowCenterY ? gEngfuncs.GetWindowCenterY() * 2 : ScreenHeight;
	const float scaleX = ( ScreenWidth > 0 ) ? ( (float)rawWidth / (float)ScreenWidth ) : 1.0f;
	const float scaleY = ( ScreenHeight > 0 ) ? ( (float)rawHeight / (float)ScreenHeight ) : 1.0f;
	const float x0 = (float)x * scaleX;
	const float y0 = (float)y * scaleY;
	const float x1 = (float)( x + width ) * scaleX;
	const float y1 = (float)( y + height ) * scaleY;

	gEngfuncs.pTriAPI->RenderMode( renderMode );
	gEngfuncs.pTriAPI->CullFace( TRI_NONE );
	if( preserveColor )
	{
		r = g = b = 255;
	}

	gEngfuncs.pTriAPI->Color4ub( (unsigned char)r, (unsigned char)g, (unsigned char)b, 255 );
	gEngfuncs.pTriAPI->Brightness( 1.0f );
	gEngfuncs.pTriAPI->Begin( TRI_QUADS );
	gEngfuncs.pTriAPI->TexCoord2f( u0, v0 );
	gEngfuncs.pTriAPI->Vertex3f( x0, y0, 0.0f );
	gEngfuncs.pTriAPI->TexCoord2f( u1, v0 );
	gEngfuncs.pTriAPI->Vertex3f( x1, y0, 0.0f );
	gEngfuncs.pTriAPI->TexCoord2f( u1, v1 );
	gEngfuncs.pTriAPI->Vertex3f( x1, y1, 0.0f );
	gEngfuncs.pTriAPI->TexCoord2f( u0, v1 );
	gEngfuncs.pTriAPI->Vertex3f( x0, y1, 0.0f );
	gEngfuncs.pTriAPI->End();
	gEngfuncs.pTriAPI->RenderMode( kRenderNormal );
	return true;
}
}

// Think
void CHud::Think( void )
{
#if USE_VGUI
	m_scrinfo.iSize = sizeof(m_scrinfo);
	GetScreenInfo(&m_scrinfo);
#endif

	int newfov;
	HUDLIST *pList = m_pHudList;

	while( pList )
	{
		if( pList->p->m_iFlags & HUD_ACTIVE )
			pList->p->Think();
		pList = pList->pNext;
	}

	// Update Hit Marker Alpha
	float flTarget = 0.0f;
	if ( m_flTime < m_flHitMarkerTime + 0.15f )
		flTarget = 1.0f;

	float flDt = (float)m_flTimeDelta;
	if ( flDt > 0.0f )
	{
		float flRate = ( flTarget > m_flHitMarkerAlpha ) ? 25.0f : 8.0f; // Rapid fade-in, slower fade-out
		m_flHitMarkerAlpha += ( flTarget - m_flHitMarkerAlpha ) * ( 1.0f - expf( -flRate * flDt ) );
	}

	newfov = HUD_GetFOV();
	const int defaultFov = Q_max( (int)default_fov->value, 90 );
	const int targetFov = ( newfov == 0 ) ? defaultFov : newfov;

	// Keep camera FOV transitions smooth globally for any weapon zoom state change.
	if( g_smoothedWeaponFOV <= 0.0f )
	{
		g_smoothedWeaponFOV = (float)targetFov;
	}

	flDt = (float)m_flTimeDelta;
	if( flDt > 0.0f )
	{
		// Exponential ease-out that is stable under variable frametimes.
		const float flAlpha = 1.0f - expf( -WEAPON_FOV_EASE_RATE * flDt );
		g_smoothedWeaponFOV += ( (float)targetFov - g_smoothedWeaponFOV ) * flAlpha;
	}

	if( fabsf( g_smoothedWeaponFOV - (float)targetFov ) < 0.01f )
	{
		g_smoothedWeaponFOV = (float)targetFov;
	}

	m_iFOV = (int)( g_smoothedWeaponFOV + 0.5f );

	// the clients fov is actually set in the client data update section of the hud
	// Set a new sensitivity
	if( m_iFOV == default_fov->value )
	{
		// reset to saved sensitivity
		m_flMouseSensitivity = 0;
	}
	else
	{
		// set a new sensitivity that is proportional to the change from the FOV default
		m_flMouseSensitivity = sensitivity->value * ((float)m_iFOV / Q_max( default_fov->value, 90 )) * CVAR_GET_FLOAT("zoom_sensitivity_ratio");
	}

	// think about default fov
	if( m_iFOV == 0 )
	{
		// only let players adjust up in fov,  and only if they are not overriden by something else
		m_iFOV = Q_max( default_fov->value, 90 );  
	}

	if( gEngfuncs.IsSpectateOnly() )
	{
		m_iFOV = gHUD.m_Spectator.GetFOV(); // default_fov->value;
	}
}

// Redraw
// step through the local data,  placing the appropriate graphics & text as appropriate
// returns 1 if they've changed, 0 otherwise
int CHud::Redraw( float flTime, int intermission )
{
	m_fOldTime = m_flTime;	// save time of previous redraw
	m_flTime = flTime;
	m_flTimeDelta = (double)( m_flTime - m_fOldTime );
	static float m_flShotTime = 0;

	// Clock was reset, reset delta
	if( m_flTimeDelta < 0 )
		m_flTimeDelta = 0;

#if USE_VGUI
	// Bring up the scoreboard during intermission
	if (gViewPort)
	{
		if( m_iIntermission && !intermission )
		{
			// Have to do this here so the scoreboard goes away
			m_iIntermission = intermission;
			gViewPort->HideCommandMenu();
			gViewPort->HideScoreBoard();
			gViewPort->UpdateSpectatorPanel();
		}
		else if( !m_iIntermission && intermission )
		{
			m_iIntermission = intermission;
			gViewPort->HideCommandMenu();
			gViewPort->HideVGUIMenu();
#if !USE_NOVGUI_SCOREBOARD
			gViewPort->ShowScoreBoard();
#endif
			gViewPort->UpdateSpectatorPanel();
			// Take a screenshot if the client's got the cvar set
			if( CVAR_GET_FLOAT( "hud_takesshots" ) != 0 )
				m_flShotTime = flTime + 1.0;	// Take a screenshot in a second
		}
	}
#else
	if( !m_iIntermission && intermission )
	{
		// Take a screenshot if the client's got the cvar set
		if( CVAR_GET_FLOAT( "hud_takesshots" ) != 0 )
			m_flShotTime = flTime + 1.0f;	// Take a screenshot in a second
	}
#endif
	if( m_flShotTime && m_flShotTime < flTime )
	{
		gEngfuncs.pfnClientCmd( "snapshot\n" );
		m_flShotTime = 0;
	}

	m_iIntermission = intermission;

	// if no redrawing is necessary
	// return 0;

	m_iHudNumbersYOffset = IsHL25() ? m_iFontHeight * 0.2 : 0;

	if( m_pCvarDraw->value )
	{
		HUDLIST *pList = m_pHudList;

		while( pList )
		{
			if( !intermission )
			{
				if ( ( pList->p->m_iFlags & HUD_ACTIVE ) && !( m_iHideHUDDisplay & HIDEHUD_ALL ) )
					pList->p->Draw( flTime );
			}
			else
			{
				// it's an intermission,  so only draw hud elements that are set to draw during intermissions
				if( pList->p->m_iFlags & HUD_INTERMISSION )
					pList->p->Draw( flTime );
			}

			pList = pList->pNext;
		}
	}

	// are we in demo mode? do we need to draw the logo in the top corner?
	if( m_iLogo )
	{
		int x, y, i;

		if( m_hsprLogo == 0 )
			m_hsprLogo = LoadSprite( "sprites/%d_logo.spr" );

		SPR_Set( m_hsprLogo, 250, 250, 250 );

		x = SPR_Width( m_hsprLogo, 0 );
		x = ScreenWidth - x;
		y = SPR_Height( m_hsprLogo, 0 ) / 2;

		// Draw the logo at 20 fps
		int iFrame = (int)( flTime * 20 ) % MAX_LOGO_FRAMES;
		i = grgLogoFrame[iFrame] - 1;

		SPR_DrawAdditive( i, x, y, NULL );
	}

	/*
	if( g_iVisibleMouse )
	{
		void IN_GetMousePos( int *mx, int *my );
		int mx, my;

		IN_GetMousePos( &mx, &my );

		if( m_hsprCursor == 0 )
		{
			m_hsprCursor = SPR_Load( "sprites/cursor.spr" );
		}

		SPR_Set( m_hsprCursor, 250, 250, 250 );

		// Draw the logo at 20 fps
		SPR_DrawAdditive( 0, mx, my, NULL );
	}
	*/

	if( m_pCvarHitMarker->value && m_flHitMarkerAlpha > 0.01f )
	{
		int alpha = (int)( m_flHitMarkerAlpha * 255 );
		if( alpha <= 0 ) return 1;

		const int centerX = ScreenWidth / 2;
		const int centerY = ScreenHeight / 2;
		int r = 100, g = 0, b = 0;
		int lineLength = 6;
		int offset = 9;
		int thickness = 2;

		if( m_iLastHitGroup == 1 )
		{
			// Headshot
			r = 255; g = 0; b = 0;
		}

		bool bOneShot = (m_iLastHitFlags & (1 << 0)) != 0;
		bool bDead = (m_iLastHitHpPercent <= 0);

		if( bOneShot )
		{
			thickness = 2;
			lineLength = 9;
		}

		bool drawTR = false;
		bool drawBL = false;
		bool drawTL = false;
		bool drawBR = false;

		if( bDead || bOneShot )
		{
			drawTR = drawBL = drawTL = drawBR = true;
		}
		else
		{
			if( m_iLastHitHpPercent < 100 ) drawTR = true;
			if( m_iLastHitHpPercent < 66 )  drawBL = true;
			if( m_iLastHitHpPercent < 33 )  drawTL = true;
		}

		// Draw foreground markers (High overdraw to force solid color and max brightness)
		for( int i = 0; i < lineLength; ++i )
		{
			for( int t = 0; t < thickness; ++t )
			{
				int th = t - (thickness / 2);
				int size = 2;

				for ( int redraw = 0; redraw < 5; ++redraw )
				{
					if( drawTR ) gEngfuncs.pfnFillRGBA( centerX + offset + i + th, centerY - offset - i, size, size, r, g, b, alpha );
					if( drawBL ) gEngfuncs.pfnFillRGBA( centerX - offset - i + th, centerY + offset + i, size, size, r, g, b, alpha );
					if( drawTL ) gEngfuncs.pfnFillRGBA( centerX - offset - i + th, centerY - offset - i, size, size, r, g, b, alpha );
					if( drawBR ) gEngfuncs.pfnFillRGBA( centerX + offset + i + th, centerY + offset + i, size, size, r, g, b, alpha );
				}
			}
		}
	}

	if( g_flSniperAdsBlend > 0.0f )
	{
		int alpha = (int)( g_flSniperAdsBlend * 255.0f );
		if( alpha > 0 )
		{
			int cx = ScreenWidth / 2;
			int cy = ScreenHeight / 2;
			int radius = (int)( ScreenHeight * 0.45f ); // 90% of screen height diameter
			int topY = cy - radius;
			int bottomY = cy + radius;

			// Top and bottom solid bars
			if( topY > 0 )
				gEngfuncs.pfnFillRGBABlend( 0, 0, ScreenWidth, topY, 0, 0, 0, alpha );
			if( bottomY < ScreenHeight )
				gEngfuncs.pfnFillRGBABlend( 0, bottomY, ScreenWidth, ScreenHeight - bottomY, 0, 0, 0, alpha );

			// Middle area - left and right sides
			int step = ( ScreenHeight >= 1080 ) ? 4 : ( ScreenHeight >= 720 ? 2 : 1 );
			float r2 = (float)( radius * radius );

			for( int y = topY; y < bottomY; y += step )
			{
				int h = Q_min( step, bottomY - y );
				int dy = y + h / 2 - cy;
				float dy2 = (float)( dy * dy );
				float val = r2 - dy2;
				int dx = val > 0.0f ? (int)sqrtf( val ) : 0;

				int leftWidth = cx - dx;
				if( leftWidth > 0 )
					gEngfuncs.pfnFillRGBABlend( 0, y, leftWidth, h, 0, 0, 0, alpha );
				
				int rightX = cx + dx;
				if( rightX < ScreenWidth )
					gEngfuncs.pfnFillRGBABlend( rightX, y, ScreenWidth - rightX, h, 0, 0, 0, alpha );
			}
		}
	}

	gHUD.m_Ammo.DrawCrosshairOverlay();

	return 1;
}

void ScaleColors( int &r, int &g, int &b, int a )
{
	float x = (float)a / 255;
	r = (int)( r * x );
	g = (int)( g * x );
	b = (int)( b * x );
}

const unsigned char colors[8][3] =
{
{127, 127, 127}, // additive cannot be black
{255,   0,   0},
{  0, 255,   0},
{255, 255,   0},
{  0,   0, 255},
{  0, 255, 255},
{255,   0, 255},
{240, 180,  24}
};

int CHud::DrawHudString( int xpos, int ypos, int iMaxX, const char *szIt, int r, int g, int b )
{
	if( hud_textmode->value == 2 )
	{
		gEngfuncs.pfnDrawSetTextColor( r / 255.0, g / 255.0, b / 255.0 );
		return gEngfuncs.pfnDrawConsoleString( xpos, ypos, (char*) szIt );
	}

	// xash3d: reset unicode state
	TextMessageDrawChar( 0, 0, 0, 0, 0, 0 );

	// draw the string until we hit the null character or a newline character
	for( ; *szIt != 0 && *szIt != '\n'; szIt++ )
	{
		int w = gHUD.m_scrinfo.charWidths['M'];
		if( xpos + w  > iMaxX )
			return xpos;
		if( ( *szIt == '^' ) && ( *( szIt + 1 ) >= '0') && ( *( szIt + 1 ) <= '7') )
		{
			szIt++;
			r = colors[*szIt - '0'][0];
			g = colors[*szIt - '0'][1];
			b = colors[*szIt - '0'][2];
			if( !*(++szIt) )
				return xpos;
		}
		int c = (unsigned int)(unsigned char)*szIt;

		xpos += TextMessageDrawChar( xpos, ypos, c, r, g, b );
	}

	return xpos;
}

int DrawUtfString( int xpos, int ypos, int iMaxX, const char *szIt, int r, int g, int b )
{
	if (IsXashFWGS())
	{
		// xash3d: reset unicode state
		gEngfuncs.pfnVGUI2DrawCharacterAdditive( 0, 0, 0, 0, 0, 0, 0 );

		// draw the string until we hit the null character or a newline character
		for( ; *szIt != 0 && *szIt != '\n'; szIt++ )
		{
			int w = gHUD.m_scrinfo.charWidths['M'];
			if( xpos + w  > iMaxX )
				return xpos;
			if( ( *szIt == '^' ) && ( *( szIt + 1 ) >= '0') && ( *( szIt + 1 ) <= '7') )
			{
				szIt++;
				r = colors[*szIt - '0'][0];
				g = colors[*szIt - '0'][1];
				b = colors[*szIt - '0'][2];
				if( !*(++szIt) )
					return xpos;
			}
			int c = (unsigned int)(unsigned char)*szIt;
			xpos += gEngfuncs.pfnVGUI2DrawCharacterAdditive( xpos, ypos, c, r, g, b, 0 );
		}
		return xpos;
	}
	else
	{
		return gHUD.DrawHudString(xpos, ypos, iMaxX, szIt, r, g, b);
	}
}

int CHud::DrawHudStringLen( const char *szIt )
{
	int l = 0;
	for( ; *szIt != 0 && *szIt != '\n'; szIt++ )
	{
		l += gHUD.m_scrinfo.charWidths[(unsigned char)*szIt];
	}
	return l;
}

int CHud::DrawHudNumberString( int xpos, int ypos, int iMinX, int iNumber, int r, int g, int b )
{
	char szString[32];
	sprintf( szString, "%d", iNumber );
	return DrawHudStringReverse( xpos, ypos, iMinX, szString, r, g, b );
}

// draws a string from right to left (right-aligned)
int CHud::DrawHudStringReverse( int xpos, int ypos, int iMinX, const char *szString, int r, int g, int b )
{
	// find the end of the string
	for( const char *szIt = szString; *szIt != 0; szIt++ )
		xpos -= gHUD.m_scrinfo.charWidths[(unsigned char)*szIt];
	if( xpos < iMinX )
		xpos = iMinX;
	DrawHudString( xpos, ypos, gHUD.m_scrinfo.iWidth, szString, r, g, b );
	return xpos;
}

int CHud::DrawHudNumber( int x, int y, int iFlags, int iNumber, int r, int g, int b )
{
	int iWidth = GetSpriteRect( m_HUD_number_0 ).right - GetSpriteRect( m_HUD_number_0 ).left;
	int k;
	
	if( iNumber > 0 )
	{
		// SPR_Draw 100's
		if( iNumber >= 100 )
		{
			k = iNumber / 100;
			SPR_Set( GetSprite( m_HUD_number_0 + k ), r, g, b );
			SPR_DrawAdditive( 0, x, y, &GetSpriteRect( m_HUD_number_0 + k ) );
			x += iWidth;
		}
		else if( iFlags & ( DHN_3DIGITS ) )
		{
			//SPR_DrawAdditive( 0, x, y, &rc );
			x += iWidth;
		}

		// SPR_Draw 10's
		if( iNumber >= 10 )
		{
			k = ( iNumber % 100 ) / 10;
			SPR_Set( GetSprite( m_HUD_number_0 + k ), r, g, b );
			SPR_DrawAdditive( 0, x, y, &GetSpriteRect( m_HUD_number_0 + k ) );
			x += iWidth;
		}
		else if( iFlags & ( DHN_3DIGITS | DHN_2DIGITS ) )
		{
			//SPR_DrawAdditive( 0, x, y, &rc );
			x += iWidth;
		}

		// SPR_Draw ones
		k = iNumber % 10;
		SPR_Set( GetSprite( m_HUD_number_0 + k ), r, g, b );
		SPR_DrawAdditive( 0,  x, y, &GetSpriteRect( m_HUD_number_0 + k ) );
		x += iWidth;
	}
	else if( iFlags & DHN_DRAWZERO )
	{
		SPR_Set( GetSprite( m_HUD_number_0 ), r, g, b );

		// SPR_Draw 100's
		if( iFlags & ( DHN_3DIGITS ) )
		{
			//SPR_DrawAdditive( 0, x, y, &rc );
			x += iWidth;
		}

		if( iFlags & ( DHN_3DIGITS | DHN_2DIGITS ) )
		{
			//SPR_DrawAdditive( 0, x, y, &rc );
			x += iWidth;
		}

		// SPR_Draw ones
		SPR_DrawAdditive( 0,  x, y, &GetSpriteRect( m_HUD_number_0 ) );
		x += iWidth;
	}

	return x;
}

int CHud::GetNumWidth( int iNumber, int iFlags )
{
	if( iFlags & ( DHN_3DIGITS ) )
		return 3;

	if( iFlags & ( DHN_2DIGITS ) )
		return 2;

	if( iNumber <= 0 )
	{
		if( iFlags & ( DHN_DRAWZERO ) )
			return 1;
		else
			return 0;
	}

	if( iNumber < 10 )
		return 1;

	if( iNumber < 100 )
		return 2;

	return 3;
}	

int CHud::GetSpriteLogicalWidth( int index ) const
{
	if( index < 0 || index >= m_iSpriteCount || !m_rgrcLogicalRects )
	{
		return 0;
	}

	return m_rgrcLogicalRects[index].right - m_rgrcLogicalRects[index].left;
}

int CHud::GetSpriteLogicalHeight( int index ) const
{
	if( index < 0 || index >= m_iSpriteCount || !m_rgrcLogicalRects )
	{
		return 0;
	}

	return m_rgrcLogicalRects[index].bottom - m_rgrcLogicalRects[index].top;
}

int CHud::GetSpriteDrawMode( int index ) const
{
	if( index < 0 || index >= m_iSpriteCount || !m_rgiSpriteDrawModes )
	{
		return HUD_SPRITE_DRAW_ADDITIVE;
	}

	return m_rgiSpriteDrawModes[index];
}

bool CHud::GetSpritePreserveColor( int index ) const
{
	if( index < 0 || index >= m_iSpriteCount || !m_rgiSpritePreserveColor )
	{
		return false;
	}

	return m_rgiSpritePreserveColor[index] != 0;
}

void CHud::DrawSprite( int index, int x, int y, int r, int g, int b )
{
	if( index < 0 || index >= m_iSpriteCount )
	{
		return;
	}

	if( GetSpritePreserveColor( index ) )
	{
		r = g = b = 255;
	}

	SPR_Set( GetSprite( index ), r, g, b );

	switch( GetSpriteDrawMode( index ) )
	{
	case HUD_SPRITE_DRAW_NORMAL:
		SPR_Draw( 0, x, y, &GetSpriteRect( index ) );
		break;
	case HUD_SPRITE_DRAW_HOLES:
		SPR_DrawHoles( 0, x, y, &GetSpriteRect( index ) );
		break;
	default:
		SPR_DrawAdditive( 0, x, y, &GetSpriteRect( index ) );
		break;
	}
}

void CHud::DrawSpriteScaled( int index, int x, int y, int width, int height, int r, int g, int b )
{
	if( index < 0 || index >= m_iSpriteCount )
	{
		return;
	}

	const int sourceWidth = GetSpriteRect( index ).right - GetSpriteRect( index ).left;
	const int sourceHeight = GetSpriteRect( index ).bottom - GetSpriteRect( index ).top;

	if( width <= 0 )
	{
		width = GetSpriteLogicalWidth( index );
	}

	if( height <= 0 )
	{
		height = GetSpriteLogicalHeight( index );
	}

	if( width <= 0 || height <= 0 )
	{
		return;
	}

	if( GetSpritePreserveColor( index ) )
	{
		r = g = b = 255;
	}

	SPR_Set( GetSprite( index ), r, g, b );

	if( ( width == sourceWidth && height == sourceHeight ) || !gEngfuncs.pfnSPR_DrawGeneric )
	{
		DrawSprite( index, x, y, r, g, b );
		return;
	}

	if( DrawSpriteScaledTriAPI( index, x, y, width, height, r, g, b, GetSpriteDrawMode( index ), GetSpritePreserveColor( index ) ) )
	{
		return;
	}

	DrawSprite( index, x, y, r, g, b );
}

void CHud::DrawAdditiveSprite( int index, int x, int y, int r, int g, int b )
{
	if( index < 0 || index >= m_iSpriteCount )
	{
		return;
	}

	SPR_Set( GetSprite( index ), r, g, b );
	SPR_DrawAdditive( 0, x, y, &GetSpriteRect( index ) );
}

void CHud::DrawAdditiveSpriteScaled( int index, int x, int y, int width, int height, int r, int g, int b )
{
	if( index < 0 || index >= m_iSpriteCount )
	{
		return;
	}

	const int oldMode = GetSpriteDrawMode( index );
	if( m_rgiSpriteDrawModes )
	{
		m_rgiSpriteDrawModes[index] = HUD_SPRITE_DRAW_ADDITIVE;
	}

	DrawSpriteScaled( index, x, y, width, height, r, g, b );

	if( m_rgiSpriteDrawModes )
	{
		m_rgiSpriteDrawModes[index] = oldMode;
	}
}

void CHud::DrawDarkRectangle( int x, int y, int wide, int tall )
{
	//gEngfuncs.pTriAPI->RenderMode( kRenderTransTexture );
	gEngfuncs.pfnFillRGBABlend( x, y, wide, tall, 0, 0, 0, 255 * 0.6 );
	FillRGBA( x + 1, y, wide - 1, 1, 255, 140, 0, 255 );
	FillRGBA( x, y, 1, tall - 1, 255, 140, 0, 255 );
	FillRGBA( x + wide - 1, y + 1, 1, tall - 1, 255, 140, 0, 255 );
	FillRGBA( x, y + tall - 1, wide - 1, 1, 255, 140, 0, 255 );
}
