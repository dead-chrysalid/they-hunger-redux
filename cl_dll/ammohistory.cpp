/***
*
*	Copyright (c) 1996-2002, Valve LLC. All rights reserved.
*
****/
//
// ammohistory.cpp - HUD v6 pickup toast history
//

#include "hud.h"
#include "cl_util.h"
#include "parsemsg.h"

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

void DrawToastText( int x, int y, const char *text, int alpha )
{
	const unsigned int style = ToastTextStyle();
	if( HudTextAvailable( style ))
	{
		HudTextDrawString( style, x, y, ScreenWidth, text,
			255, 255, 255, alpha, false );
		return;
	}

	for( const unsigned char *cursor = (const unsigned char *)text; *cursor; ++cursor )
		x += gEngfuncs.pfnDrawCharacter( x, y, *cursor,
			alpha, alpha, alpha );
}

float SmoothStep( float value )
{
	value = Q_max( 0.0f, Q_min( 1.0f, value ));
	return value * value * ( 3.0f - 2.0f * value );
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
	else if( !stricmp( name, "item_evilrat" ))
		strlcpy( out, "EVIL RAT", outSize );
	else if( !stricmp( name, "item_battery" ))
		strlcpy( out, "BATTERY", outSize );
	else if( !stricmp( name, "item_longjump" ))
		strlcpy( out, "LONG JUMP", outSize );
	else
		HudV6ReadableName( name, "item_", out, outSize );
}

bool IsHealingItem( const char *name )
{
	return name && ( !stricmp( name, "item_adrenaline" ) ||
		!stricmp( name, "item_healthkit" ) || !stricmp( name, "health" ) ||
		!stricmp( name, "weapon_syringe" ) ||
		!stricmp( name, "weapon_th_medkit" ) );
}
}

void HistoryResource::VidInit( void )
{
	static const char *spriteNames[HUD_V6_TOAST_ICON_COUNT] =
	{
		"toast/weapon",
		"toast/ammo",
		"toast/item",
		"toast/healing",
		"toast/guide"
	};
	for( int i = 0; i < HUD_V6_TOAST_ICON_COUNT; ++i )
		m_iToastSprites[i] = gHUD.GetSpriteIndex( spriteNames[i] );

	char spriteName[64];
	for( int i = 0; i < SAVE_ZOMBIE_FRAME_COUNT; ++i )
	{
		snprintf( spriteName, sizeof( spriteName ),
			"save_zombie/frame_%02d", i + 1 );
		m_iSaveZombieFrames[i] = gHUD.GetSpriteIndex( spriteName );
	}
}

void HistoryResource::AddLine( const char *text, float createTime,
	HudV6ToastIcon icon )
{
	const int visibleLimit = HudV6CvarInt(
		"hud_v6_toast_visible_rows", DEFAULT_HISTORY, 1, MAX_HISTORY );
	m_ToastQueue.Add( text, createTime, visibleLimit, icon );
	iCurrentHistorySlot = m_ToastQueue.ActiveCount();
}

void HistoryResource::AddWrappedText( const char *text, HudV6ToastIcon icon,
	bool uppercase )
{
	if( !text || !text[0] )
		return;

	char normalized[1024];
	strlcpy( normalized, text, sizeof( normalized ));
	if( uppercase )
		HudV6Uppercase( normalized );

	const float createTime = gHUD.m_flTime;
	const float widthFraction = HudV6CvarFloat(
		"hud_v6_toast_max_width_fraction", 0.45f, 0.1f, 0.9f );
	const int iconSize = Q_max( 1,
		(int)( ToastLineHeight() * 0.72f + 0.5f ));
	const int iconGap = Q_max( 4, iconSize / 2 );
	const int maximumWidth = Q_max( 1,
		(int)( ScreenWidth * widthFraction + 0.5f ) - iconSize - iconGap );
	const std::vector<std::string> rows =
		HudV6ToastWrap( normalized, maximumWidth, MeasureToastText );
	for( const std::string& row : rows )
		AddLine( row.c_str(), createTime, icon );
}

void HistoryResource::ExpireLines( float time )
{
	const float lifetime = HudV6CvarFloat(
		"hud_v6_toast_lifetime", 8.0f, 0.05f, 120.0f );
	const int visibleLimit = HudV6CvarInt(
		"hud_v6_toast_visible_rows", DEFAULT_HISTORY, 1, MAX_HISTORY );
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
		snprintf( formatted, sizeof( formatted ), "%-3d %s",
			HudV6ClampCount( abs( iCount )), name );
		AddWrappedText( formatted, HUD_V6_TOAST_ICON_AMMO );
		return;
	}

	if( iType == HISTSLOT_WEAP )
	{
		WEAPON *weapon = gWR.GetWeapon( iId );
		if( !weapon || !weapon->iId )
			return;
		HudV6WeaponName( weapon->szName, name, sizeof( name ));
		snprintf( formatted, sizeof( formatted ), "%s", name );
		AddWrappedText( formatted, HUD_V6_TOAST_ICON_WEAPON );
	}
}

void HistoryResource::AddToHistory( int iType, const char *szName, int iCount )
{
	if( iType != HISTSLOT_ITEM || !szName || !szName[0] )
		return;

	char name[128];
	char formatted[256];
	CopyItemName( szName, name, sizeof( name ));
	snprintf( formatted, sizeof( formatted ), "%-3d %s",
		HudV6ClampCount( iCount > 0 ? iCount : 1 ), name );
	AddWrappedText( formatted, IsHealingItem( szName )
		? HUD_V6_TOAST_ICON_HEALING : HUD_V6_TOAST_ICON_ITEM );
}

void HistoryResource::ShowGuideUnlock( bool weapon )
{
	AddWrappedText( weapon ? "NEW WEAPON GUIDE ENTRY" : "NEW BESTIARY ENTRY",
		HUD_V6_TOAST_ICON_GUIDE );
}

void HistoryResource::ShowSaveFeedback()
{
	StartSaveZombie();
}

void HistoryResource::StartSaveZombie()
{
	if( HudV6CvarInt( "hud_save_zombie_enabled", 1, 0, 1 ) <= 0 )
		return;

	m_flSaveZombieStartTime = gHUD.m_flTime;
}

void HistoryResource::DrawSaveZombie( float time )
{
	if( m_flSaveZombieStartTime < 0.0f )
		return;

	if( HudV6CvarInt( "hud_save_zombie_enabled", 1, 0, 1 ) <= 0 )
	{
		m_flSaveZombieStartTime = -1.0f;
		return;
	}

	if( time < m_flSaveZombieStartTime )
		m_flSaveZombieStartTime = time;

	const float duration = HudV6CvarFloat(
		"hud_save_zombie_duration", 1.25f, 0.10f, 10.0f );
	const float elapsed = time - m_flSaveZombieStartTime;
	if( elapsed >= duration )
	{
		m_flSaveZombieStartTime = -1.0f;
		return;
	}

	if( gHUD.m_iHideHUDDisplay & HIDEHUD_ALL )
		return;

	const int frame = Q_min( SAVE_ZOMBIE_FRAME_COUNT - 1,
		(int)( elapsed * SAVE_ZOMBIE_FRAME_COUNT / duration ));
	const int sprite = m_iSaveZombieFrames[frame];
	if( sprite < 0 )
		return;

	const int size = Q_max( 1, HudV6DesignValue(
		"hud_save_zombie_size", 128, 16, 1024 ));
	const int right = HudV6DesignValue(
		"hud_save_zombie_right", 16, 0, 1024 );
	const int bottom = HudV6DesignValue(
		"hud_save_zombie_bottom", 16, 0, 1024 );
	const int x = Q_max( 0, ScreenWidth - right - size );
	const int y = Q_max( 0, ScreenHeight - bottom - size );

	float alpha = HudV6CvarFloat(
		"hud_save_zombie_opacity", 1.0f, 0.0f, 1.0f );
	const float fadeOut = Q_min( duration, HudV6CvarFloat(
		"hud_save_zombie_fade_out", 0.20f, 0.0f, 3.0f ));
	const float remaining = duration - elapsed;
	if( fadeOut > 0.0f && remaining < fadeOut )
		alpha *= Q_max( 0.0f, remaining / fadeOut );

	gHUD.DrawSpriteScaled( sprite, x, y, size, size,
		255, 255, 255, (int)( alpha * 255.0f + 0.5f ));
}

void HistoryResource::CheckClearHistory( void )
{
	ExpireLines( gHUD.m_flTime );
}

int HistoryResource::DrawAmmoHistory( float flTime )
{
	ExpireLines( flTime );
	DrawSaveZombie( flTime );
	const int lineCount = m_ToastQueue.ActiveCount();
	if( lineCount <= 0 || ( gHUD.m_iHideHUDDisplay & HIDEHUD_ALL ))
		return 1;

	const int lineHeight = ToastLineHeight();
	const int iconSize = Q_max( 1, (int)( lineHeight * 0.72f + 0.5f ));
	const int iconGap = Q_max( 4, iconSize / 2 );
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
	const float lifetime = HudV6CvarFloat(
		"hud_v6_toast_lifetime", 8.0f, 0.05f, 120.0f );
	const float fadeInTime = Q_min( lifetime * 0.5f,
		Q_max( 0.05f, Q_min( 0.75f, characterTime * 10.0f )));
	const float fadeOutTime = Q_min( lifetime * 0.5f, 0.30f );
	const int travel = Q_max( 8, iconSize );

	const std::vector<int> drawOrder = m_ToastQueue.BuildDrawOrder();

	for( int row = 0; row < static_cast<int>( drawOrder.size() ); ++row )
	{
		const HudV6ToastLine& line = m_ToastQueue.ActiveAt( drawOrder[row] );
		const float elapsed = Q_max( 0.0f, flTime - line.activationTime );
		const float remaining = Q_max( 0.0f, lifetime - elapsed );
		const float inAmount = fadeInTime > 0.0f
			? SmoothStep( elapsed / fadeInTime ) : 1.0f;
		const float outAmount = fadeOutTime > 0.0f
			? SmoothStep( remaining / fadeOutTime ) : 1.0f;
		const float alphaAmount = Q_min( inAmount, outAmount );
		const int alpha = Q_max( 0, Q_min( 255,
			(int)( alphaAmount * 255.0f + 0.5f )));
		const int offset = elapsed < fadeInTime
			? (int)( -travel * ( 1.0f - inAmount ) + 0.5f )
			: ( remaining < fadeOutTime
				? (int)( travel * ( 1.0f - outAmount ) + 0.5f ) : 0 );
		const int rowY = y + row * rowPitch;
		const int iconY = rowY + ( lineHeight - iconSize ) / 2;
		const int sprite = line.icon >= 0 && line.icon < HUD_V6_TOAST_ICON_COUNT
			? m_iToastSprites[line.icon] : -1;
		if( sprite >= 0 )
			gHUD.DrawSpriteScaled( sprite, x + offset, iconY,
				iconSize, iconSize, 255, 255, 255, alpha );
		DrawToastText( x + offset + iconSize + iconGap, rowY,
			line.text.c_str(), alpha );
	}

	return 1;
}
