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
// Message.cpp
//
// implementation of CHudMessage class
//

#include "hud.h"
#include "cl_util.h"
#include <string.h>
#include <stdio.h>
#include "parsemsg.h"
#include "ammohistory.h"
#include "hud_text.h"
#include "hud_v6.h"
#include <math.h>

static int MessageFontHeight( void )
{
	if( HudTextAvailable( HUD_TEXT_STYLE_MEDIUM ))
		return HudTextHeight( HUD_TEXT_STYLE_MEDIUM );
	return gHUD.m_scrinfo.iCharHeight;
}

static int MessageCharWidth( int ch )
{
	if( HudTextAvailable( HUD_TEXT_STYLE_MEDIUM ))
		return HudTextCharWidth( HUD_TEXT_STYLE_MEDIUM, ch );
	return gHUD.m_scrinfo.charWidths[(unsigned char)ch];
}

static int DrawMessageChar( int x, int y, int ch, int r, int g, int b )
{
	if( HudTextAvailable( HUD_TEXT_STYLE_MEDIUM ))
		return HudTextDrawCharacter( HUD_TEXT_STYLE_MEDIUM, x, y, ch, r, g, b );
	return TextMessageDrawChar( x, y, ch, r, g, b );
}

DECLARE_MESSAGE( m_Message, HudText )
DECLARE_MESSAGE( m_Message, GameTitle )

// 1 Global client_textmessage_t for custom messages that aren't in the titles.txt
const char *g_pCustomName = "Custom";

namespace
{
struct HudMessageLine
{
	const char *start;
	int length;
	unsigned int style;
	int width;
	int height;
};

float MessageClamp01( float value )
{
	return Q_max( 0.0f, Q_min( value, 1.0f ));
}

int MessageCvarByte( const char *name, int fallback )
{
	return HudV6CvarInt( name, fallback, 0, 255 );
}

bool MessageIsSaveFeedback( const char *text )
{
	if( !text )
		return false;

	while( *text == '#' || *text == ' ' || *text == '\t' )
		text++;

	return !stricmp( text, "GAMESAVED" ) || !stricmp( text, "SAVED" ) ||
		!stricmp( text, "SAVED..." );
}

bool MessageIsGenericCampaignTitle( const char *text )
{
	if( !text )
		return false;

	while( *text == '#' || *text == ' ' || *text == '\t' )
		text++;

	char normalized[64];
	strlcpy( normalized, text, sizeof( normalized ));
	size_t length = strlen( normalized );
	while( length > 0 && ( normalized[length - 1] == ' ' ||
		normalized[length - 1] == '\t' || normalized[length - 1] == '\r' ||
		normalized[length - 1] == '\n' ))
	{
		normalized[--length] = '\0';
	}

	return !stricmp( normalized, "They Hunger" ) ||
		!stricmp( normalized, "They Hunger 2" ) ||
		!stricmp( normalized, "They Hunger 3" );
}

unsigned int MessageLineStyle( int lineCount, int lineIndex, int length )
{
	if( lineCount <= 4 )
	{
		if( lineIndex == 0 && length <= 30 && HudTextAvailable( HUD_TEXT_STYLE_DISPLAY ))
			return HUD_TEXT_STYLE_DISPLAY;
		if( length <= 42 && HudTextAvailable( HUD_TEXT_STYLE_LARGE ))
			return HUD_TEXT_STYLE_LARGE;
	}

	if( HudTextAvailable( HUD_TEXT_STYLE_MEDIUM ))
		return HUD_TEXT_STYLE_MEDIUM;
	return HUD_TEXT_STYLE_DEFAULT;
}

int MessageMeasureLine( unsigned int style, const char *start, int length )
{
	int width = 0;
	for( int i = 0; i < length; ++i )
	{
		const unsigned char ch = (unsigned char)start[i];
		width += HudTextAvailable( style )
			? HudTextCharWidth( style, ch )
			: gHUD.m_scrinfo.charWidths[ch];
	}
	return width;
}

void MessageDrawLine( unsigned int style, int x, int y, const char *text,
	int red, int green, int blue, int alpha )
{
	if( HudTextAvailable( style ))
	{
		HudTextDrawString( style, x, y, ScreenWidth, text,
			red, green, blue, alpha, false );
		return;
	}

	for( const unsigned char *cursor = (const unsigned char *)text; *cursor; ++cursor )
		x += DrawMessageChar( x, y, *cursor, red, green, blue );
}
}

int CHudMessage::Init( void )
{
	CVAR_CREATE( "hud_message_enabled", "1", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_message_panel_alpha", "108", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_message_accent_red", "205", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_message_accent_green", "34", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_message_accent_blue", "45", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_message_accent_alpha", "235", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_message_glitch", "1", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_message_y_offset", "-28", FCVAR_ARCHIVE );

	HOOK_MESSAGE( HudText );
	HOOK_MESSAGE( GameTitle );

	gHUD.AddHudElem( this );

	Reset();

	return 1;
}

int CHudMessage::VidInit( void )
{
	m_HUD_title_half = gHUD.GetSpriteIndex( "title_half" );
	m_HUD_title_life = gHUD.GetSpriteIndex( "title_life" );

	return 1;
}

void CHudMessage::Reset( void )
{
	memset( m_pMessages, 0, sizeof(m_pMessages[0]) * maxHUDMessages );
	memset( m_startTime, 0, sizeof(m_startTime[0]) * maxHUDMessages );
	memset( m_CustomMessages, 0, sizeof( m_CustomMessages ));
	memset( m_CustomText, 0, sizeof( m_CustomText ));

	m_gameTitleTime = 0;
	m_pGameTitle = NULL;
}

float CHudMessage::FadeBlend( float fadein, float fadeout, float hold, float localTime )
{
	float fadeTime = fadein + hold;
	float fadeBlend;

	if( localTime < 0.0f )
		return 0;

	if( localTime < fadein )
	{
		fadeBlend = 1.0f - ( ( fadein - localTime ) / fadein );
	}
	else if( localTime > fadeTime )
	{
		if( fadeout > 0.0f )
			fadeBlend = 1.0f - ( ( localTime - fadeTime ) / fadeout );
		else
			fadeBlend = 0.0f;
	}
	else
		fadeBlend = 1.0f;

	return fadeBlend;
}


int CHudMessage::XPosition( float x, int width, int totalWidth )
{
	int xPos;

	if( x == -1.0f )
	{
		xPos = ( ScreenWidth - width ) / 2;
	}
	else
	{
		if( x < 0.0f )
			xPos = ( 1.0f + x ) * ScreenWidth - totalWidth;	// Alight right
		else
			xPos = x * ScreenWidth;
	}

	if( xPos + width > ScreenWidth )
		xPos = ScreenWidth - width;
	else if( xPos < 0 )
		xPos = 0;

	return xPos;
}

int CHudMessage::YPosition( float y, int height )
{
	int yPos;

	if( y == -1 )	// Centered?
		yPos = ( ScreenHeight - height ) * 0.5f;
	else
	{
		// Alight bottom?
		if ( y < 0 )
			yPos = ( 1.0f + y ) * ScreenHeight - height;	// Alight bottom
		else // align top
			yPos = y * ScreenHeight;
	}

	if ( yPos + height > ScreenHeight )
		yPos = ScreenHeight - height;
	else if ( yPos < 0 )
		yPos = 0;

	return yPos;
}

void CHudMessage::MessageScanNextChar( void )
{
	int srcRed, srcGreen, srcBlue, destRed = 0, destGreen = 0, destBlue = 0;
	int blend;

	srcRed = m_parms.pMessage->r1;
	srcGreen = m_parms.pMessage->g1;
	srcBlue = m_parms.pMessage->b1;
	blend = 0;	// Pure source

	switch( m_parms.pMessage->effect )
	{
	// Fade-in / Fade-out
	case 0:
	case 1:
		destRed = destGreen = destBlue = 0;
		blend = m_parms.fadeBlend;
		break;
	case 2:
		m_parms.charTime += m_parms.pMessage->fadein;
		if( m_parms.charTime > m_parms.time )
		{
			srcRed = srcGreen = srcBlue = 0;
			blend = 0;	// pure source
		}
		else
		{
			float deltaTime = m_parms.time - m_parms.charTime;

			destRed = destGreen = destBlue = 0;
			if( m_parms.time > m_parms.fadeTime )
			{
				blend = m_parms.fadeBlend;
			}
			else if( deltaTime > m_parms.pMessage->fxtime )
			{
				blend = 0;	// pure dest
			}
			else
			{
				destRed = m_parms.pMessage->r2;
				destGreen = m_parms.pMessage->g2;
				destBlue = m_parms.pMessage->b2;
				blend = 255 - ( deltaTime * ( 1.0f / m_parms.pMessage->fxtime) * 255.0f + 0.5f );
			}
		}
		break;
	}
	if( blend > 255 )
		blend = 255;
	else if( blend < 0 )
		blend = 0;

	m_parms.r = ( ( srcRed * ( 255 - blend ) ) + ( destRed * blend ) ) >> 8;
	m_parms.g = ( ( srcGreen * (255 - blend ) ) + ( destGreen * blend ) ) >> 8;
	m_parms.b = ( ( srcBlue * ( 255 - blend ) ) + ( destBlue * blend ) ) >> 8;

	if( m_parms.pMessage->effect == 1 && m_parms.charTime != 0 )
	{
		if( m_parms.x >= 0 && m_parms.y >= 0 && ( m_parms.x + MessageCharWidth( m_parms.text )) <= ScreenWidth )
			DrawMessageChar( m_parms.x, m_parms.y, m_parms.text, m_parms.pMessage->r2, m_parms.pMessage->g2, m_parms.pMessage->b2 );
	}
}

void CHudMessage::MessageScanStart( void )
{
	switch( m_parms.pMessage->effect )
	{
	// Fade-in / out with flicker
	case 1:
	case 0:
		m_parms.fadeTime = m_parms.pMessage->fadein + m_parms.pMessage->holdtime;
		

		if( m_parms.time < m_parms.pMessage->fadein )
		{
			m_parms.fadeBlend = ( ( m_parms.pMessage->fadein - m_parms.time ) * ( 1.0f / m_parms.pMessage->fadein ) * 255 );
		}
		else if( m_parms.time > m_parms.fadeTime )
		{
			if( m_parms.pMessage->fadeout > 0 )
				m_parms.fadeBlend = ( ( ( m_parms.time - m_parms.fadeTime ) / m_parms.pMessage->fadeout) * 255);
			else
				m_parms.fadeBlend = 255; // Pure dest (off)
		}
		else
			m_parms.fadeBlend = 0;	// Pure source (on)
		m_parms.charTime = 0;

		if( m_parms.pMessage->effect == 1 && ( rand() % 100 ) < 10 )
			m_parms.charTime = 1;
		break;
	case 2:
		m_parms.fadeTime = (m_parms.pMessage->fadein * m_parms.length) + m_parms.pMessage->holdtime;
		
		if ( m_parms.time > m_parms.fadeTime && m_parms.pMessage->fadeout > 0 )
			m_parms.fadeBlend = ( ( ( m_parms.time - m_parms.fadeTime ) / m_parms.pMessage->fadeout ) * 255 );
		else
			m_parms.fadeBlend = 0;
		break;
	}
}


void CHudMessage::MessageDrawScan( client_textmessage_t *pMessage, float time )
{
	if( !pMessage || !pMessage->pMessage ||
		HudV6CvarFloat( "hud_message_enabled", 1.0f, 0.0f, 1.0f ) <= 0.0f )
		return;

	HudMessageLine lines[32];
	int lineCount = 0;
	int totalCharacters = 0;
	const char *cursor = pMessage->pMessage;
	while( *cursor && lineCount < (int)( sizeof( lines ) / sizeof( lines[0] )))
	{
		const char *lineStart = cursor;
		while( *cursor && *cursor != '\n' )
			cursor++;

		int length = (int)( cursor - lineStart );
		if( length > 0 && lineStart[length - 1] == '\r' )
			length--;

		lines[lineCount].start = lineStart;
		lines[lineCount].length = length;
		totalCharacters += length;
		lineCount++;
		if( *cursor == '\n' )
			cursor++;
	}

	if( lineCount <= 0 || totalCharacters <= 0 )
		return;

	int maximumWidth = 0;
	int totalHeight = 0;
	for( int i = 0; i < lineCount; ++i )
	{
		lines[i].style = MessageLineStyle( lineCount, i, lines[i].length );
		lines[i].width = MessageMeasureLine( lines[i].style, lines[i].start, lines[i].length );
		lines[i].height = HudTextAvailable( lines[i].style )
			? HudTextHeight( lines[i].style )
			: MessageFontHeight();
		maximumWidth = Q_max( maximumWidth, lines[i].width );
		totalHeight += lines[i].height;
		if( i + 1 < lineCount )
			totalHeight += Q_max( 3, lines[i].height / 6 );
	}

	const float scanDuration = pMessage->effect == 2
		? Q_max( 0.001f, pMessage->fadein ) * totalCharacters
		: Q_max( 0.001f, pMessage->fadein );
	const float fadeStart = scanDuration + pMessage->holdtime;
	float alpha = 1.0f;
	if( pMessage->effect == 0 || pMessage->effect == 1 )
		alpha = FadeBlend( pMessage->fadein, pMessage->fadeout, pMessage->holdtime, time );
	else if( time > fadeStart )
		alpha = pMessage->fadeout > 0.0f
			? 1.0f - ( time - fadeStart ) / pMessage->fadeout
			: 0.0f;
	alpha = MessageClamp01( alpha );
	if( pMessage->effect == 1 )
		alpha *= 0.88f + 0.12f * fabsf( sinf( time * 31.0f ));
	if( alpha <= 0.001f )
		return;

	const float entrance = MessageClamp01( time / 0.18f );
	const float ease = 1.0f - ( 1.0f - entrance ) * ( 1.0f - entrance );
	const int paddingX = Q_max( 20, ScreenWidth / 80 );
	const int paddingY = Q_max( 12, ScreenHeight / 90 );
	const int panelWidth = Q_min( ScreenWidth, maximumWidth + paddingX * 2 );
	const int panelHeight = totalHeight + paddingY * 2;
	const int panelX = XPosition( pMessage->x, panelWidth, panelWidth );
	int panelY = YPosition( pMessage->y, panelHeight ) +
		HudV6DesignValue( "hud_message_y_offset", -28, -1024, 1024 );
	panelY = Q_max( 0, Q_min( panelY, ScreenHeight - panelHeight ));

	const int panelAlpha = (int)( MessageCvarByte( "hud_message_panel_alpha", 108 ) *
		alpha * ease + 0.5f );
	gEngfuncs.pfnFillRGBABlend( panelX, panelY, panelWidth, panelHeight,
		4, 5, 7, panelAlpha );

	const int accentRed = MessageCvarByte( "hud_message_accent_red", 205 );
	const int accentGreen = MessageCvarByte( "hud_message_accent_green", 34 );
	const int accentBlue = MessageCvarByte( "hud_message_accent_blue", 45 );
	const int accentAlpha = MessageCvarByte( "hud_message_accent_alpha", 235 );
	const int accentWidth = Q_max( 1, (int)( panelWidth * ease + 0.5f ));
	const int accentX = panelX + ( panelWidth - accentWidth ) / 2;
	gEngfuncs.pfnFillRGBABlend( accentX, panelY, accentWidth, 2,
		accentRed, accentGreen, accentBlue, (int)( accentAlpha * alpha + 0.5f ) );

	int revealedCharacters = totalCharacters;
	if( pMessage->effect == 2 )
		revealedCharacters = Q_max( 0, Q_min( totalCharacters,
			(int)( time / Q_max( 0.001f, pMessage->fadein ) ) + 1 ));

	const bool glitchEnabled = HudV6CvarFloat(
		"hud_message_glitch", 1.0f, 0.0f, 1.0f ) > 0.0f;
	const bool glitchFrame = glitchEnabled &&
		( time < 0.16f || ( pMessage->fadeout > 0.0f && time > fadeStart ));
	int textY = panelY + paddingY;
	int characterBase = 0;
	for( int i = 0; i < lineCount; ++i )
	{
		const int visibleLength = Q_max( 0, Q_min( lines[i].length,
			revealedCharacters - characterBase ));
		characterBase += lines[i].length;
		if( visibleLength > 0 )
		{
			char visible[1024];
			const int copyLength = Q_min( visibleLength, (int)sizeof( visible ) - 1 );
			memcpy( visible, lines[i].start, copyLength );
			visible[copyLength] = '\0';

			const int textX = Q_max( 0, XPosition( pMessage->x, lines[i].width, maximumWidth ));
			const int lineAlpha = (int)( 255.0f * alpha * ( i == 0 ? 1.0f : 0.88f ) + 0.5f );
			if( glitchFrame )
			{
				const int ghostAlpha = (int)( 72.0f * alpha + 0.5f );
				MessageDrawLine( lines[i].style, textX - 2, textY, visible,
					accentRed, accentGreen, accentBlue, ghostAlpha );
				MessageDrawLine( lines[i].style, textX + 2, textY, visible,
					56, 190, 225, ghostAlpha / 2 );
			}
			MessageDrawLine( lines[i].style, textX, textY, visible,
				pMessage->r1, pMessage->g1, pMessage->b1, lineAlpha );
		}

		textY += lines[i].height;
		if( i + 1 < lineCount )
			textY += Q_max( 3, lines[i].height / 6 );
	}
}

int CHudMessage::Draw( float fTime )
{
	int i, drawn;
	client_textmessage_t *pMessage;
	float endTime = 0.0f;

	drawn = 0;

	if( m_gameTitleTime > 0 )
	{
		float localTime = gHUD.m_flTime - m_gameTitleTime;
		float brightness;

		// Maybe timer isn't set yet
		if( m_gameTitleTime > gHUD.m_flTime )
			m_gameTitleTime = gHUD.m_flTime;

		if( localTime > ( m_pGameTitle->fadein + m_pGameTitle->holdtime + m_pGameTitle->fadeout ) )
			m_gameTitleTime = 0;
		else
		{
			brightness = FadeBlend( m_pGameTitle->fadein, m_pGameTitle->fadeout, m_pGameTitle->holdtime, localTime );

			int halfWidth = gHUD.GetSpriteRect( m_HUD_title_half ).right - gHUD.GetSpriteRect( m_HUD_title_half ).left;
			int fullWidth = halfWidth + gHUD.GetSpriteRect( m_HUD_title_life ).right - gHUD.GetSpriteRect( m_HUD_title_life ).left;
			int fullHeight = gHUD.GetSpriteRect( m_HUD_title_half ).bottom - gHUD.GetSpriteRect( m_HUD_title_half ).top;

			int x = XPosition( m_pGameTitle->x, fullWidth, fullWidth );
			int y = YPosition( m_pGameTitle->y, fullHeight );

			SPR_Set( gHUD.GetSprite( m_HUD_title_half ), brightness * m_pGameTitle->r1, brightness * m_pGameTitle->g1, brightness * m_pGameTitle->b1 );
			SPR_DrawAdditive( 0, x, y, &gHUD.GetSpriteRect( m_HUD_title_half ) );

			SPR_Set( gHUD.GetSprite( m_HUD_title_life ), brightness * m_pGameTitle->r1, brightness * m_pGameTitle->g1, brightness * m_pGameTitle->b1 );
			SPR_DrawAdditive( 0, x + halfWidth, y, &gHUD.GetSpriteRect( m_HUD_title_life ) );

			drawn = 1;
		}
	}
	// Fixup level transitions
	for( i = 0; i < maxHUDMessages; i++ )
	{
		// Assume m_parms.time contains last time
		if( m_pMessages[i] )
		{
			// pMessage = m_pMessages[i];
			if( m_startTime[i] > gHUD.m_flTime )
				m_startTime[i] = gHUD.m_flTime + m_parms.time - m_startTime[i] + 0.2f;	// Server takes 0.2 seconds to spawn, adjust for this
		}
	}

	for( i = 0; i < maxHUDMessages; i++ )
	{
		if( m_pMessages[i] )
		{
			pMessage = m_pMessages[i];

			// This is when the message is over
			switch( pMessage->effect )
			{
			case 0:
			case 1:
				endTime = m_startTime[i] + pMessage->fadein + pMessage->fadeout + pMessage->holdtime;
				break;

			// Fade in is per character in scanning messages
			case 2:
				endTime = m_startTime[i] + ( pMessage->fadein * strlen( pMessage->pMessage ) ) + pMessage->fadeout + pMessage->holdtime;
				break;
			}

			if( fTime <= endTime )
			{
				float messageTime = fTime - m_startTime[i];

				// Draw the message
				// effect 0 is fade in/fade out
				// effect 1 is flickery credits
				// effect 2 is write out (training room)
				MessageDrawScan( pMessage, messageTime );

				drawn++;
			}
			else
			{
				// The message is over
				m_pMessages[i] = NULL;
			}
		}
	}

	// Remember the time -- to fix up level transitions
	m_parms.time = gHUD.m_flTime;
	// Don't call until we get another message
	if( !drawn )
		m_iFlags &= ~HUD_ACTIVE;

	return 1;
}

void CHudMessage::MessageAdd( const char *pName, float time )
{
	if( !pName || !pName[0] )
		return;

	const char *lookupName = pName[0] == '#' ? pName + 1 : pName;
	client_textmessage_t *message = TextMessageGet( lookupName );
	if( MessageIsGenericCampaignTitle( lookupName ) ||
		( message && MessageIsGenericCampaignTitle( message->pMessage )))
		return;

	if( MessageIsSaveFeedback( lookupName ) ||
		( message && MessageIsSaveFeedback( message->pMessage )))
	{
		gHR.ShowSaveFeedback();
		return;
	}

	int slot = -1;
	for( int i = 0; i < maxHUDMessages; ++i )
	{
		if( !m_pMessages[i] )
		{
			slot = i;
			break;
		}
	}
	if( slot < 0 )
		return;

	if( !message )
	{
		client_textmessage_t& custom = m_CustomMessages[slot];
		memset( &custom, 0, sizeof( custom ));
		custom.effect = 2;
		custom.r1 = 238;
		custom.g1 = 241;
		custom.b1 = 245;
		custom.a1 = 255;
		custom.r2 = 205;
		custom.g2 = 34;
		custom.b2 = 45;
		custom.a2 = 255;
		custom.x = -1.0f;
		custom.y = 0.42f;
		custom.fadein = 0.018f;
		custom.fadeout = 0.7f;
		custom.fxtime = 0.08f;
		custom.holdtime = 2.6f;
		custom.pName = g_pCustomName;
		strlcpy( m_CustomText[slot], pName, sizeof( m_CustomText[slot] ));
		custom.pMessage = m_CustomText[slot];
		message = &custom;
	}

	for( int i = 0; i < maxHUDMessages; ++i )
	{
		if( !m_pMessages[i] )
			continue;

		if( !strcmp( message->pMessage, m_pMessages[i]->pMessage ))
		{
			m_startTime[i] = time;
			m_iFlags |= HUD_ACTIVE;
			return;
		}

		if( fabsf( message->x - m_pMessages[i]->x ) < 0.0001f &&
			fabsf( message->y - m_pMessages[i]->y ) < 0.0001f )
		{
			m_pMessages[i] = NULL;
		}
	}

	m_pMessages[slot] = message;
	m_startTime[slot] = time;
	m_parms.time = time;
	m_iFlags |= HUD_ACTIVE;
}

int CHudMessage::MsgFunc_HudText( const char *pszName,  int iSize, void *pbuf )
{
	BEGIN_READ( pbuf, iSize );

	char *pString = READ_STRING();

	MessageAdd( pString, gHUD.m_flTime );

	return 1;
}

int CHudMessage::MsgFunc_GameTitle( const char *pszName,  int iSize, void *pbuf )
{
	m_pGameTitle = TextMessageGet( "GAMETITLE" );
	if( m_pGameTitle != NULL )
	{
		m_gameTitleTime = gHUD.m_flTime;

		// Turn on drawing
		if( !( m_iFlags & HUD_ACTIVE ) )
			m_iFlags |= HUD_ACTIVE;
	}

	return 1;
}

void CHudMessage::MessageAdd( client_textmessage_t * newMessage )
{
	if( !newMessage || !newMessage->pMessage )
		return;
	if( MessageIsGenericCampaignTitle( newMessage->pMessage ))
		return;

	if( MessageIsSaveFeedback( newMessage->pMessage ))
	{
		gHR.ShowSaveFeedback();
		return;
	}

	for( int i = 0; i < maxHUDMessages; ++i )
	{
		if( !m_pMessages[i] )
		{
			m_pMessages[i] = newMessage;
			m_startTime[i] = gHUD.m_flTime;
			m_parms.time = gHUD.m_flTime;
			m_iFlags |= HUD_ACTIVE;
			return;
		}
	}
}
