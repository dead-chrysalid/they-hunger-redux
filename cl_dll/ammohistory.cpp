/***
*
*	Copyright (c) 1996-2002, Valve LLC. All rights reserved.
*
****/
//
// ammohistory.cpp - HUD v6 unified toast console
//

#include "hud.h"
#include "cl_util.h"
#include "parsemsg.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "ammohistory.h"
#include "hud_text.h"
#include "hud_v6.h"

HistoryResource gHR;

namespace
{
const float TOAST_CHARACTER_TIME = 0.02f;
const float TOAST_HOLD_TIME = 8.0f;
const int TOAST_HORIZONTAL_PADDING = 8;
const int TOAST_VERTICAL_PADDING = 4;
const int TOAST_BOTTOM_OFFSET = 216;
const int TOAST_MIN_WIDTH = 300;

int MeasureToastText( const char *text )
{
	if( HudTextAvailable( HUD_TEXT_STYLE_MEDIUM ))
		return HudTextMeasureString( HUD_TEXT_STYLE_MEDIUM, text, NULL );

	int width = 0;
	if( text )
	{
		for( const unsigned char *cursor = (const unsigned char *)text; *cursor; ++cursor )
			width += gHUD.m_scrinfo.charWidths[*cursor];
	}
	return width;
}

int ToastLineHeight()
{
	if( HudTextAvailable( HUD_TEXT_STYLE_MEDIUM ))
		return Q_max( 1, HudTextHeight( HUD_TEXT_STYLE_MEDIUM ));
	return Q_max( 1, gHUD.m_scrinfo.iCharHeight );
}

void DrawToastText( int x, int y, const char *text )
{
	if( HudTextAvailable( HUD_TEXT_STYLE_MEDIUM ))
	{
		HudTextDrawString( HUD_TEXT_STYLE_MEDIUM, x, y, ScreenWidth, text,
			HUD_V6_TEXT_R, HUD_V6_TEXT_G, HUD_V6_TEXT_B, 255, false );
		return;
	}

	for( const unsigned char *cursor = (const unsigned char *)text; *cursor; ++cursor )
		x += gEngfuncs.pfnDrawCharacter( x, y, *cursor,
			HUD_V6_TEXT_R, HUD_V6_TEXT_G, HUD_V6_TEXT_B );
}

void TrimText( char *text )
{
	if( !text )
		return;

	char *start = text;
	while( *start && isspace((unsigned char)*start ))
		start++;
	if( start != text )
		memmove( text, start, strlen( start ) + 1 );

	size_t length = strlen( text );
	while( length > 0 && isspace((unsigned char)text[length - 1] ))
		text[--length] = '\0';
}

void GetLevelBaseName( const char *path, char *out, size_t outSize )
{
	if( !out || outSize == 0 )
		return;

	out[0] = '\0';
	if( !path || !path[0] )
		return;

	const char *base = path;
	for( const char *cursor = path; *cursor; ++cursor )
	{
		if( *cursor == '/' || *cursor == '\\' )
			base = cursor + 1;
	}

	strlcpy( out, base, outSize );
	char *extension = strrchr( out, '.' );
	if( extension )
		*extension = '\0';
}

bool ExtractWorldspawnValue( const char *entities, int entityLength,
	const char *key, char *out, size_t outSize )
{
	if( !entities || entityLength <= 0 || !key || !out || outSize == 0 )
		return false;

	out[0] = '\0';
	const char *worldEnd = (const char *)memchr( entities, '}', entityLength );
	if( !worldEnd )
		worldEnd = entities + entityLength;

	char needle[128];
	snprintf( needle, sizeof( needle ), "\"%s\"", key );
	const char *found = strstr( entities, needle );
	if( !found || found >= worldEnd )
		return false;

	const char *cursor = found + strlen( needle );
	while( cursor < worldEnd && isspace((unsigned char)*cursor ))
		cursor++;
	if( cursor >= worldEnd || *cursor != '"' )
		return false;

	cursor++;
	size_t write = 0;
	while( cursor < worldEnd && *cursor && *cursor != '"' && write + 1 < outSize )
		out[write++] = *cursor++;
	out[write] = '\0';
	TrimText( out );
	return out[0] != '\0';
}

void CopyItemName( const char *name, char *out, size_t outSize )
{
	if( !name )
	{
		out[0] = '\0';
		return;
	}

	if( !stricmp( name, "item_healthkit" ) || !stricmp( name, "health" ))
		strlcpy( out, "SYRINGE", outSize );
	else if( !stricmp( name, "item_battery" ))
		strlcpy( out, "BATTERY", outSize );
	else if( !stricmp( name, "item_longjump" ))
		strlcpy( out, "LONG JUMP", outSize );
	else
		HudV6ReadableName( name, "item_", out, outSize );
}
}

void HistoryResource::VidInit( void )
{
	// The HUD v6 console uses procedural backgrounds and TrueType text only.
}

void HistoryResource::AddLine( const char *text, float createTime )
{
	if( !text || !text[0] )
		return;

	if( m_iLineCount >= MAX_HISTORY )
	{
		for( int i = 1; i < MAX_HISTORY; ++i )
			m_Lines[i - 1] = m_Lines[i];
		m_iLineCount = MAX_HISTORY - 1;
	}

	TOAST_LINE& line = m_Lines[m_iLineCount++];
	memset( &line, 0, sizeof( line ));
	line.CreateTime = createTime;
	strlcpy( line.text, text, sizeof( line.text ));
	iCurrentHistorySlot = m_iLineCount;
}

void HistoryResource::AddWrappedText( const char *text )
{
	if( !text || !text[0] )
		return;

	char normalized[1024];
	strlcpy( normalized, text, sizeof( normalized ));
	HudV6Uppercase( normalized );

	const float createTime = gHUD.m_flTime;
	const int padding = HudV6Scale( TOAST_HORIZONTAL_PADDING );
	const int maximumWidth = Q_max( 1, ( ScreenWidth * 45 ) / 100 - ( padding * 2 ));
	char *cursor = normalized;

	while( cursor && *cursor )
	{
		char *newline = strchr( cursor, '\n' );
		if( newline )
			*newline = '\0';

		char source[512];
		strlcpy( source, cursor, sizeof( source ));
		TrimText( source );

		char *remaining = source;
		while( remaining[0] )
		{
			if( MeasureToastText( remaining ) <= maximumWidth )
			{
				AddLine( remaining, createTime );
				break;
			}

			int fit = 0;
			int lastSpace = -1;
			char probe[512];
			for( int i = 1; remaining[i - 1] && i < (int)sizeof( probe ); ++i )
			{
				memcpy( probe, remaining, i );
				probe[i] = '\0';
				if( isspace((unsigned char)remaining[i - 1] ))
					lastSpace = i - 1;
				if( MeasureToastText( probe ) > maximumWidth )
					break;
				fit = i;
			}

			int cut = lastSpace > 0 && lastSpace <= fit ? lastSpace : fit;
			if( cut <= 0 )
				cut = 1;

			char row[512];
			memcpy( row, remaining, cut );
			row[cut] = '\0';
			TrimText( row );
			if( row[0] )
				AddLine( row, createTime );

			remaining += cut;
			while( *remaining && isspace((unsigned char)*remaining ))
				remaining++;
		}

		cursor = newline ? newline + 1 : NULL;
	}
}

void HistoryResource::AddSystemText( const char *text )
{
	if( !text || !text[0] )
		return;

	char formatted[1024];
	snprintf( formatted, sizeof( formatted ), "> %s", text );
	AddWrappedText( formatted );
}

void HistoryResource::LoadEpisodeTitle( const char *levelName )
{
	m_szEpisodeTitle[0] = '\0';
	if( !levelName || !levelName[0] )
		return;

	int fileLength = 0;
	byte *file = gEngfuncs.COM_LoadFile( levelName, 5, &fileLength );
	if( file && fileLength >= 12 )
	{
		int entityOffset = 0;
		int entityLength = 0;
		memcpy( &entityOffset, file + 4, sizeof( entityOffset ));
		memcpy( &entityLength, file + 8, sizeof( entityLength ));
		if( entityOffset >= 0 && entityLength > 0
			&& entityOffset <= fileLength && entityLength <= fileLength - entityOffset )
		{
			const char *entities = (const char *)( file + entityOffset );
			if( !ExtractWorldspawnValue( entities, entityLength,
				"chaptertitle", m_szEpisodeTitle, sizeof( m_szEpisodeTitle )))
			{
				ExtractWorldspawnValue( entities, entityLength,
					"message", m_szEpisodeTitle, sizeof( m_szEpisodeTitle ));
			}
		}
	}
	if( file )
		gEngfuncs.COM_FreeFile( file );

	if( !m_szEpisodeTitle[0] )
		GetLevelBaseName( levelName, m_szEpisodeTitle, sizeof( m_szEpisodeTitle ));
	HudV6Uppercase( m_szEpisodeTitle );
}

void HistoryResource::CheckMapAnnouncement()
{
	const char *levelName = gEngfuncs.pfnGetLevelName();
	if( !levelName || !levelName[0] || !stricmp( levelName, m_szLevelName ))
		return;

	Reset();
	strlcpy( m_szLevelName, levelName, sizeof( m_szLevelName ));
	LoadEpisodeTitle( levelName );

	char mapBase[64];
	GetLevelBaseName( levelName, mapBase, sizeof( mapBase ));
	if( !stricmp( mapBase, "menu" ))
		return;

	char announcement[256];
	snprintf( announcement, sizeof( announcement ), "> NOW PLAYING: %s", m_szEpisodeTitle );
	AddWrappedText( announcement );
	m_bSuppressChapterTitle = true;
}

void HistoryResource::ExpireLines( float time )
{
	for( int i = 0; i < m_iLineCount; )
	{
		const float completeTime = m_Lines[i].CreateTime
			+ ( strlen( m_Lines[i].text ) * TOAST_CHARACTER_TIME );
		if( time < completeTime + TOAST_HOLD_TIME )
		{
			i++;
			continue;
		}

		for( int j = i + 1; j < m_iLineCount; ++j )
			m_Lines[j - 1] = m_Lines[j];
		m_iLineCount--;
	}
	iCurrentHistorySlot = m_iLineCount;
}

void HistoryResource::AddToHistory( int iType, int iId, int iCount )
{
	char name[128];
	char formatted[256];

	if( iType == HISTSLOT_AMMO )
	{
		if( !iCount )
			return;
		HudV6AmmoName( gWR.GetAmmoName( iId ), name, sizeof( name ));
		snprintf( formatted, sizeof( formatted ), "+ %-3d %s",
			HudV6ClampCount( abs( iCount )), name );
		AddWrappedText( formatted );
		return;
	}

	if( iType == HISTSLOT_WEAP )
	{
		WEAPON *weapon = gWR.GetWeapon( iId );
		if( !weapon || !weapon->iId )
			return;
		HudV6WeaponName( weapon->szName, name, sizeof( name ));
		snprintf( formatted, sizeof( formatted ), "+ %s", name );
		AddWrappedText( formatted );
	}
}

void HistoryResource::AddToHistory( int iType, const char *szName, int iCount )
{
	if( iType != HISTSLOT_ITEM || !szName || !szName[0] )
		return;

	char name[128];
	char formatted[256];
	CopyItemName( szName, name, sizeof( name ));
	snprintf( formatted, sizeof( formatted ), "+ %-3d %s",
		HudV6ClampCount( iCount > 0 ? iCount : 1 ), name );
	AddWrappedText( formatted );
}

void HistoryResource::AddHudText( const char *text )
{
	if( !text || !text[0] )
		return;

	char normalized[1024];
	strlcpy( normalized, text, sizeof( normalized ));
	TrimText( normalized );
	HudV6Uppercase( normalized );
	if( !normalized[0] )
		return;

	if( m_bSuppressChapterTitle && m_szEpisodeTitle[0]
		&& !stricmp( normalized, m_szEpisodeTitle ))
	{
		m_bSuppressChapterTitle = false;
		return;
	}

	if( !stricmp( normalized, "GAMESAVED" )
		|| !stricmp( normalized, "SAVED" )
		|| !stricmp( normalized, "SAVED..." ))
	{
		AddWrappedText( "> SAVED..." );
		return;
	}

	AddSystemText( normalized );
}

void HistoryResource::CheckClearHistory( void )
{
	ExpireLines( gHUD.m_flTime );
}

int HistoryResource::DrawAmmoHistory( float flTime )
{
	CheckMapAnnouncement();
	ExpireLines( flTime );
	if( m_iLineCount <= 0 || ( gHUD.m_iHideHUDDisplay & HIDEHUD_ALL ))
		return 1;

	const int lineHeight = ToastLineHeight();
	const int horizontalPadding = HudV6Scale( TOAST_HORIZONTAL_PADDING );
	const int verticalPadding = HudV6Scale( TOAST_VERTICAL_PADDING );
	const int maximumWidth = ( ScreenWidth * 45 ) / 100;
	int contentWidth = 0;
	for( int i = 0; i < m_iLineCount; ++i )
		contentWidth = Q_max( contentWidth, MeasureToastText( m_Lines[i].text ));

	const int panelWidth = Q_min( maximumWidth,
		Q_max( HudV6Scale( TOAST_MIN_WIDTH ), contentWidth + horizontalPadding * 2 ));
	const int panelHeight = m_iLineCount * lineHeight + verticalPadding * 2;
	const int x = HudV6Scale( 8 );
	const int bottom = ScreenHeight - HudV6Scale( TOAST_BOTTOM_OFFSET );
	const int y = Q_max( 0, bottom - panelHeight );

	HudV6DrawGradient( x, y, panelWidth, panelHeight, HUD_V6_GRADIENT_LEFT_TO_RIGHT );

	for( int i = 0; i < m_iLineCount; ++i )
	{
		const float elapsed = Q_max( 0.0f, flTime - m_Lines[i].CreateTime );
		int visibleCharacters = (int)( elapsed / TOAST_CHARACTER_TIME ) + 1;
		visibleCharacters = Q_min( visibleCharacters, (int)strlen( m_Lines[i].text ));

		char visible[256];
		memcpy( visible, m_Lines[i].text, visibleCharacters );
		visible[visibleCharacters] = '\0';
		DrawToastText( x + horizontalPadding,
			y + verticalPadding + i * lineHeight, visible );
	}

	return 1;
}
