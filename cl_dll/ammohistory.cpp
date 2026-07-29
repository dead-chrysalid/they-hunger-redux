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
unsigned int ToastTextStyle()
{
	return HudV6FontStyle( "hud_v6_toast_font_size", 28 );
}

int MeasureToastText( const char *text )
{
	const unsigned int style = ToastTextStyle();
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

int ToastLineHeight()
{
	const unsigned int style = ToastTextStyle();
	if( HudTextAvailable( style ))
		return Q_max( 1, HudTextHeight( style ));
	return Q_max( 1, gHUD.m_scrinfo.iCharHeight );
}

void DrawToastText( int x, int y, const char *text )
{
	const unsigned int style = ToastTextStyle();
	if( HudTextAvailable( style ))
	{
		HudTextDrawString( style, x, y, ScreenWidth, text,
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
	const int visibleLimit = HudV6CvarInt(
		"hud_v6_toast_visible_rows", MAX_HISTORY, 1, MAX_HISTORY );
	m_ToastQueue.Add( text, createTime, visibleLimit );
	iCurrentHistorySlot = m_ToastQueue.ActiveCount();
}

void HistoryResource::AddWrappedText( const char *text )
{
	if( !text || !text[0] )
		return;

	char normalized[1024];
	strlcpy( normalized, text, sizeof( normalized ));
	HudV6Uppercase( normalized );

	const float createTime = gHUD.m_flTime;
	const float widthFraction = HudV6CvarFloat(
		"hud_v6_toast_max_width_fraction", 0.45f, 0.1f, 0.9f );
	const int maximumWidth = Q_max( 1, (int)( ScreenWidth * widthFraction + 0.5f ));
	const std::vector<std::string> rows =
		HudV6ToastWrap( normalized, maximumWidth, MeasureToastText );
	for( const std::string& row : rows )
		AddLine( row.c_str(), createTime );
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
	const float lifetime = HudV6CvarFloat(
		"hud_v6_toast_lifetime", 8.0f, 0.05f, 120.0f );
	const int visibleLimit = HudV6CvarInt(
		"hud_v6_toast_visible_rows", MAX_HISTORY, 1, MAX_HISTORY );
	m_ToastQueue.Update( time, lifetime, visibleLimit );
	iCurrentHistorySlot = m_ToastQueue.ActiveCount();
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
	const int lineCount = m_ToastQueue.ActiveCount();
	if( lineCount <= 0 || ( gHUD.m_iHideHUDDisplay & HIDEHUD_ALL ))
		return 1;

	const int lineHeight = ToastLineHeight();
	const int lineGap = HudV6DesignValue(
		"hud_v6_toast_line_gap", 0, 0, 64 );
	const int rowPitch = lineHeight + lineGap;
	const int blockHeight = lineCount * lineHeight
		+ Q_max( 0, lineCount - 1 ) * lineGap;
	const int x = HudV6DesignValue( "hud_v6_toast_x", 8, 0, 1024 );
	const int bottom = ScreenHeight - HudV6DesignValue(
		"hud_v6_toast_bottom", 216, 0, 1024 );
	const int y = Q_max( 0, bottom - blockHeight );
	const float characterTime = HudV6CvarFloat(
		"hud_v6_toast_character_time", 0.02f, 0.001f, 1.0f );

	const std::vector<int> drawOrder = m_ToastQueue.BuildDrawOrder();

	for( int row = 0; row < static_cast<int>( drawOrder.size() ); ++row )
	{
		const HudV6ToastLine& line = m_ToastQueue.ActiveAt( drawOrder[row] );
		const float elapsed = Q_max( 0.0f, flTime - line.activationTime );
		int visibleCharacters = (int)( elapsed / characterTime ) + 1;
		visibleCharacters = Q_min( visibleCharacters, (int)line.text.size() );

		char visible[256];
		memcpy( visible, line.text.data(), visibleCharacters );
		visible[visibleCharacters] = '\0';
		DrawToastText( x, y + row * rowPitch, visible );
	}

	return 1;
}
