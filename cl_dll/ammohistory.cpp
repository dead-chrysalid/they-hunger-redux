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
//  ammohistory.cpp
//


#include "hud.h"
#include "cl_util.h"
#include "parsemsg.h"

#include <string.h>
#include <stdio.h>

#include "ammohistory.h"

HistoryResource gHR;

namespace
{
const int PICKUP_HISTORY_WIDGET_WIDTH = 175;
const int PICKUP_HISTORY_ITEM_HEIGHT = 40;
const int PICKUP_HISTORY_WEAPON_HEIGHT = 45;
const int PICKUP_HISTORY_WIDGET_HEIGHT = PICKUP_HISTORY_WEAPON_HEIGHT * MAX_HISTORY;
const int PICKUP_HISTORY_ICON_PADDING_X = 8;
const int PICKUP_HISTORY_ITEM_ICON_SIZE = 28;
const int PICKUP_HISTORY_ITEM_AMOUNT_X = 46;
const int PICKUP_HISTORY_ITEM_AMOUNT_HEIGHT = 22;
const float PICKUP_HISTORY_ANIM_TIME = 0.28f;
const float PICKUP_HISTORY_FADE_TIME = 0.28f;
const float PICKUP_HISTORY_CLEAR_INTERVAL = 0.5f;

float ClampUnit( float value )
{
	if( value <= 0.0f )
		return 0.0f;
	if( value >= 1.0f )
		return 1.0f;
	return value;
}

float SmoothStep( float value )
{
	value = ClampUnit( value );
	return value * value * ( 3.0f - ( 2.0f * value ) );
}

int LerpInt( float from, float to, float t )
{
	const float value = from + ( ( to - from ) * t );
	return (int)( value >= 0.0f ? value + 0.5f : value - 0.5f );
}

int ScaleAlpha( int alpha, float scale )
{
	scale = ClampUnit( scale );
	alpha = (int)( (float)alpha * scale + 0.5f );
	return Q_max( 0, Q_min( alpha, 255 ) );
}

float GetHistoryInitialHoldTime()
{
	const float duration = CVAR_GET_FLOAT( "hud_drawhistory_time" );
	return duration > 0.0f ? duration : 0.1f;
}

float GetHistoryClearInterval()
{
	const float duration = CVAR_GET_FLOAT( "hud_pickuphistory_clear_interval" );
	return duration >= 0.0f ? duration : PICKUP_HISTORY_CLEAR_INTERVAL;
}

int GetPickupHistoryWidgetX()
{
	int x = ( ScreenWidth / 2 ) + (int)CVAR_GET_FLOAT( "hud_pickuphistory_x_offset" );
	if( x < 0 )
		x = 0;
	if( x + PICKUP_HISTORY_WIDGET_WIDTH > ScreenWidth )
		x = Q_max( 0, ScreenWidth - PICKUP_HISTORY_WIDGET_WIDTH );
	return x;
}

int GetPickupHistoryWidgetY()
{
	int y = ( ( ScreenHeight - PICKUP_HISTORY_WIDGET_HEIGHT ) / 2 ) + (int)CVAR_GET_FLOAT( "hud_pickuphistory_y_offset" );
	if( y < 0 )
		y = 0;
	if( y + PICKUP_HISTORY_WIDGET_HEIGHT > ScreenHeight )
		y = Q_max( 0, ScreenHeight - PICKUP_HISTORY_WIDGET_HEIGHT );
	return y;
}

void ComputeContainedRect( int contentWidth, int contentHeight, int boundsX, int boundsY, int boundsWidth, int boundsHeight, float scale, int& outX, int& outY, int& outWidth, int& outHeight )
{
	outX = boundsX;
	outY = boundsY;
	outWidth = 0;
	outHeight = 0;

	if( contentWidth <= 0 || contentHeight <= 0 || boundsWidth <= 0 || boundsHeight <= 0 )
		return;

	const float fScaleX = (float)boundsWidth / (float)contentWidth;
	const float fScaleY = (float)boundsHeight / (float)contentHeight;
	float fScale = fScaleX < fScaleY ? fScaleX : fScaleY;
	if( scale > 0.0f )
		fScale *= scale;

	int width = (int)( (float)contentWidth * fScale + 0.5f );
	int height = (int)( (float)contentHeight * fScale + 0.5f );
	width = Q_max( 1, Q_min( width, boundsWidth ) );
	height = Q_max( 1, Q_min( height, boundsHeight ) );

	outWidth = width;
	outHeight = height;
	outX = boundsX + ( boundsWidth - width ) / 2;
	outY = boundsY + ( boundsHeight - height ) / 2;
}

void DrawPickupHudSprite( HSPRITE sprite, const wrect_t& rect, int preserveColor, int x, int y, int width, int height, int alpha )
{
	if( !sprite || width <= 0 || height <= 0 || alpha <= 0 )
		return;

	int r = 255;
	int g = 255;
	int b = 255;
	if( preserveColor )
	{
		r = g = b = 255;
	}

	SPR_DrawTrans( sprite, 0, x, y, width, height, &rect, HUDSPR_ROT_0, r, g, b, alpha );
	HUD_ResetRenderState();
}

void DrawPickupSpriteContained( HSPRITE sprite, const wrect_t& rect, const wrect_t& logicalRect, int preserveColor, int boundsX, int boundsY, int boundsWidth, int boundsHeight, float scale, int alpha )
{
	if( !sprite || alpha <= 0 )
		return;

	const int sourceWidth = WeaponHudSpriteWidth( rect, logicalRect );
	const int sourceHeight = WeaponHudSpriteHeight( rect, logicalRect );
	int drawX, drawY, drawWidth, drawHeight;

	ComputeContainedRect( sourceWidth, sourceHeight, boundsX, boundsY, boundsWidth, boundsHeight, scale, drawX, drawY, drawWidth, drawHeight );
	DrawPickupHudSprite( sprite, rect, preserveColor, drawX, drawY, drawWidth, drawHeight, alpha );
}

int GetHudSpriteWidth( int spriteIndex )
{
	int width = gHUD.GetSpriteLogicalWidth( spriteIndex );
	if( width <= 0 )
	{
		const wrect_t& rect = gHUD.GetSpriteRect( spriteIndex );
		width = rect.right - rect.left;
	}

	return width;
}

int GetHudSpriteHeight( int spriteIndex )
{
	int height = gHUD.GetSpriteLogicalHeight( spriteIndex );
	if( height <= 0 )
	{
		const wrect_t& rect = gHUD.GetSpriteRect( spriteIndex );
		height = rect.bottom - rect.top;
	}

	return height;
}

void DrawHudSpriteIndexContained( int spriteIndex, int boundsX, int boundsY, int boundsWidth, int boundsHeight, int alpha )
{
	if( spriteIndex < 0 || alpha <= 0 )
		return;

	const int sourceWidth = GetHudSpriteWidth( spriteIndex );
	const int sourceHeight = GetHudSpriteHeight( spriteIndex );
	int drawX, drawY, drawWidth, drawHeight;

	ComputeContainedRect( sourceWidth, sourceHeight, boundsX, boundsY, boundsWidth, boundsHeight, 1.0f, drawX, drawY, drawWidth, drawHeight );
	if( drawWidth <= 0 || drawHeight <= 0 )
		return;

	SPR_DrawTrans( gHUD.GetSprite( spriteIndex ), 0, drawX, drawY, drawWidth, drawHeight, &gHUD.GetSpriteRect( spriteIndex ), HUDSPR_ROT_0, 255, 255, 255, alpha );
	HUD_ResetRenderState();
}

int GetPickupAmountDigitSprite( int digit )
{
	if( digit < 0 || digit > 9 )
		return -1;

	char digitName[32];
	snprintf( digitName, sizeof( digitName ), "number_%d", digit );
	return gHUD.GetSpriteIndex( digitName );
}

void DrawPickupAmountDigits( int x, int y, int recordHeight, int value, int alpha )
{
	if( value <= 0 || alpha <= 0 )
		return;

	if( value > 999 )
		value = 999;

	const int digit0Sprite = GetPickupAmountDigitSprite( 0 );
	if( digit0Sprite < 0 )
		return;

	const int sourceWidth = Q_max( 1, GetHudSpriteWidth( digit0Sprite ) );
	const int sourceHeight = Q_max( 1, GetHudSpriteHeight( digit0Sprite ) );
	const int digitHeight = PICKUP_HISTORY_ITEM_AMOUNT_HEIGHT;
	const int digitWidth = Q_max( 1, ( sourceWidth * digitHeight + ( sourceHeight / 2 ) ) / sourceHeight );
	const int digitY = y + ( recordHeight - digitHeight ) / 2;
	int digits[3];
	int digitCount = 0;

	if( value >= 100 )
		digits[digitCount++] = ( value / 100 ) % 10;
	if( value >= 10 )
		digits[digitCount++] = ( value / 10 ) % 10;
	digits[digitCount++] = value % 10;

	for( int i = 0; i < digitCount; ++i )
	{
		const int spriteIndex = GetPickupAmountDigitSprite( digits[i] );
		if( spriteIndex >= 0 )
		{
			gHUD.DrawSpriteScaled( spriteIndex, x + ( i * digitWidth ), digitY, digitWidth, digitHeight, 255, 255, 255, alpha );
		}
	}
}

int FindPickupItemSprite( const char *name )
{
	if( !name || !name[0] )
		return -1;

	int spriteIndex = gHUD.GetSpriteIndex( name );
	if( spriteIndex >= 0 )
		return spriteIndex;

	struct ItemSpriteAlias
	{
		const char *itemName;
		const char *spriteName;
	};

	static const ItemSpriteAlias aliases[] =
	{
		{ "item_healthkit", "healthkit_on" },
		{ "item_battery", "health_device_body" },
		{ "item_longjump", "health_device_flashlight_light" }
	};

	for( int i = 0; i < (int)( sizeof( aliases ) / sizeof( aliases[0] ) ); ++i )
	{
		if( stricmp( name, aliases[i].itemName ) )
			continue;

		spriteIndex = gHUD.GetSpriteIndex( aliases[i].spriteName );
		if( spriteIndex >= 0 )
			return spriteIndex;
	}

	return -1;
}
}

void HistoryResource::ClearRecord( HIST_ITEM& item )
{
	memset( &item, 0, sizeof( item ) );
}

int HistoryResource::GetRecordHeight( const HIST_ITEM& item ) const
{
	return item.type == HISTSLOT_WEAP ? PICKUP_HISTORY_WEAPON_HEIGHT : PICKUP_HISTORY_ITEM_HEIGHT;
}

int HistoryResource::GetRecordTop( int index ) const
{
	int y = 0;

	for( int i = 0; i < index && i < iCurrentHistorySlot; ++i )
	{
		y += GetRecordHeight( rgAmmoHistory[i] );
	}

	return y;
}

bool HistoryResource::EnsurePendingCapacity( int capacity )
{
	if( capacity <= m_iPendingHistoryCapacity )
		return true;

	int newCapacity = m_iPendingHistoryCapacity > 0 ? m_iPendingHistoryCapacity * 2 : 32;
	while( newCapacity < capacity )
	{
		newCapacity *= 2;
	}

	HIST_ITEM *grown = new HIST_ITEM[newCapacity];
	for( int i = 0; i < m_iPendingHistoryCount; ++i )
	{
		grown[i] = m_PendingHistory[i];
	}

	delete[] m_PendingHistory;
	m_PendingHistory = grown;
	m_iPendingHistoryCapacity = newCapacity;
	return true;
}

void HistoryResource::QueueRecord( const HIST_ITEM& item )
{
	if( !EnsurePendingCapacity( m_iPendingHistoryCount + 1 ) )
		return;

	m_PendingHistory[m_iPendingHistoryCount++] = item;
	const float nextClear = gHUD.m_flTime + ( m_bHistoryClearing ? GetHistoryClearInterval() : GetHistoryInitialHoldTime() );
	m_flNextHistoryClearTime = Q_max( m_flNextHistoryClearTime, nextClear );
}

bool HistoryResource::PopQueuedRecord( HIST_ITEM& item )
{
	if( m_iPendingHistoryCount <= 0 )
		return false;

	item = m_PendingHistory[0];
	for( int i = 1; i < m_iPendingHistoryCount; ++i )
	{
		m_PendingHistory[i - 1] = m_PendingHistory[i];
	}

	m_iPendingHistoryCount--;
	return true;
}

void HistoryResource::InsertVisibleRecord( const HIST_ITEM& item )
{
	const float now = gHUD.m_flTime;
	int oldTops[MAX_HISTORY];
	for( int i = 0; i < iCurrentHistorySlot; ++i )
	{
		oldTops[i] = GetRecordTop( i );
	}

	if( iCurrentHistorySlot >= MAX_HISTORY )
	{
		m_LeavingHistory = rgAmmoHistory[MAX_HISTORY - 1];
		m_LeavingHistory.MoveStartTime = now;
		m_LeavingHistory.MoveFromY = (float)oldTops[MAX_HISTORY - 1];
	}

	const int copyCount = Q_min( iCurrentHistorySlot, MAX_HISTORY - 1 );
	for( int i = copyCount - 1; i >= 0; --i )
	{
		rgAmmoHistory[i + 1] = rgAmmoHistory[i];
		rgAmmoHistory[i + 1].MoveStartTime = now;
		rgAmmoHistory[i + 1].MoveFromY = (float)oldTops[i];
	}

	rgAmmoHistory[0] = item;
	rgAmmoHistory[0].CreateTime = now;
	rgAmmoHistory[0].MoveStartTime = now;
	rgAmmoHistory[0].MoveFromY = (float)-GetRecordHeight( rgAmmoHistory[0] );

	if( iCurrentHistorySlot < MAX_HISTORY )
	{
		iCurrentHistorySlot++;
	}
}

void HistoryResource::FillVisibleFromQueue( bool delayClear )
{
	bool inserted = false;

	while( iCurrentHistorySlot < MAX_HISTORY && m_iPendingHistoryCount > 0 )
	{
		HIST_ITEM item;
		if( !PopQueuedRecord( item ) )
			break;

		InsertVisibleRecord( item );
		inserted = true;
	}

	if( inserted && delayClear )
	{
		const float nextClear = gHUD.m_flTime + ( m_bHistoryClearing ? GetHistoryClearInterval() : GetHistoryInitialHoldTime() );
		m_flNextHistoryClearTime = Q_max( m_flNextHistoryClearTime, nextClear );
	}
}

void HistoryResource::ClearBottomRecord( void )
{
	if( iCurrentHistorySlot <= 0 )
		return;

	const int index = iCurrentHistorySlot - 1;
	m_LeavingHistory = rgAmmoHistory[index];
	m_LeavingHistory.MoveStartTime = gHUD.m_flTime;
	m_LeavingHistory.MoveFromY = (float)GetRecordTop( index );
	ClearRecord( rgAmmoHistory[index] );
	iCurrentHistorySlot--;
}

void HistoryResource::AdvanceHistory( float flTime )
{
	FillVisibleFromQueue( true );

	if( m_LeavingHistory.type )
		return;

	if( iCurrentHistorySlot <= 0 && m_iPendingHistoryCount <= 0 )
	{
		m_flNextHistoryClearTime = 0.0f;
		m_bHistoryClearing = false;
		return;
	}

	if( m_flNextHistoryClearTime <= 0.0f )
	{
		m_flNextHistoryClearTime = flTime + ( m_bHistoryClearing ? GetHistoryClearInterval() : GetHistoryInitialHoldTime() );
	}

	if( flTime < m_flNextHistoryClearTime )
		return;

	m_bHistoryClearing = true;

	if( iCurrentHistorySlot >= MAX_HISTORY && m_iPendingHistoryCount > 0 )
	{
		HIST_ITEM item;
		if( PopQueuedRecord( item ) )
		{
			InsertVisibleRecord( item );
		}
	}
	else
	{
		ClearBottomRecord();
	}

	if( iCurrentHistorySlot > 0 || m_iPendingHistoryCount > 0 )
	{
		m_flNextHistoryClearTime = flTime + GetHistoryClearInterval();
	}
	else
	{
		m_flNextHistoryClearTime = 0.0f;
		m_bHistoryClearing = false;
	}
}

void HistoryResource::AddToHistory( int iType, int iId, int iCount )
{
	HIST_ITEM item;
	ClearRecord( item );

	if( iType == HISTSLOT_AMMO )
	{
		if( !iCount )
			return;

		item.type = HISTSLOT_AMMO;
		item.iId = iId;
		item.iCount = iCount < 0 ? -iCount : iCount;
		QueueRecord( item );
		return;
	}

	if( iType == HISTSLOT_WEAP )
	{
		item.type = HISTSLOT_WEAP;
		item.iId = iId;
		QueueRecord( item );
	}
}

void HistoryResource::AddToHistory( int iType, const char *szName, int iCount )
{
	if( iType != HISTSLOT_ITEM )
		return;

	const int spriteIndex = FindPickupItemSprite( szName );
	if( spriteIndex < 0 )
		return;

	HIST_ITEM item;
	ClearRecord( item );
	item.type = HISTSLOT_ITEM;
	item.iId = spriteIndex;
	item.iCount = iCount > 0 ? iCount : 1;
	QueueRecord( item );
}

void HistoryResource::CheckClearHistory( void )
{
	if( m_iPendingHistoryCount > 0 || m_LeavingHistory.type )
		return;

	for( int i = 0; i < iCurrentHistorySlot; i++ )
	{
		if( rgAmmoHistory[i].type )
			return;
	}

	iCurrentHistorySlot = 0;
	m_flNextHistoryClearTime = 0.0f;
	m_bHistoryClearing = false;
}

void HistoryResource::DrawRecord( const HIST_ITEM& item, int x, int y, int alpha )
{
	if( item.type == HISTSLOT_EMPTY || alpha <= 0 )
		return;

	const int recordHeight = GetRecordHeight( item );

	if( item.type == HISTSLOT_WEAP )
	{
		WEAPON *weap = gWR.GetWeapon( item.iId );
		if( !weap || !weap->iId )
			return;

		HSPRITE sprite = weap->hMenuIcon;
		wrect_t rect = weap->rcMenuIcon;
		wrect_t logicalRect = weap->rcMenuIconLogical;
		int preserveColor = weap->bMenuIconPreserveColor;

		if( !sprite )
		{
			sprite = weap->hInactive;
			rect = weap->rcInactive;
			logicalRect = weap->rcInactiveLogical;
			preserveColor = weap->bInactivePreserveColor;
		}

		DrawPickupSpriteContained(
			sprite,
			rect,
			logicalRect,
			preserveColor,
			x + 4,
			y + 3,
			PICKUP_HISTORY_WIDGET_WIDTH - 8,
			recordHeight - 6,
			1.0f,
			alpha );
		return;
	}

	if( item.type == HISTSLOT_AMMO )
	{
		wrect_t rect;
		wrect_t logicalRect;
		int preserveColor = 0;
		HSPRITE *sprite = gWR.GetAmmoPicFromWeapon( item.iId, rect, &logicalRect, &preserveColor );
		if( sprite && *sprite )
		{
			const int iconY = y + ( recordHeight - PICKUP_HISTORY_ITEM_ICON_SIZE ) / 2;
			DrawPickupSpriteContained(
				*sprite,
				rect,
				logicalRect,
				preserveColor,
				x + PICKUP_HISTORY_ICON_PADDING_X,
				iconY,
				PICKUP_HISTORY_ITEM_ICON_SIZE,
				PICKUP_HISTORY_ITEM_ICON_SIZE,
				1.0f,
				alpha );
		}
	}
	else if( item.type == HISTSLOT_ITEM )
	{
		const int iconY = y + ( recordHeight - PICKUP_HISTORY_ITEM_ICON_SIZE ) / 2;
		DrawHudSpriteIndexContained(
			item.iId,
			x + PICKUP_HISTORY_ICON_PADDING_X,
			iconY,
			PICKUP_HISTORY_ITEM_ICON_SIZE,
			PICKUP_HISTORY_ITEM_ICON_SIZE,
			alpha );
	}

	DrawPickupAmountDigits( x + PICKUP_HISTORY_ITEM_AMOUNT_X, y, recordHeight, item.iCount, alpha );
}

//
// Draw pickup history
//
int HistoryResource::DrawAmmoHistory( float flTime )
{
	AdvanceHistory( flTime );

	const int widgetX = GetPickupHistoryWidgetX();
	const int widgetY = GetPickupHistoryWidgetY();

	if( m_LeavingHistory.type )
	{
		const float t = ( flTime - m_LeavingHistory.MoveStartTime ) / PICKUP_HISTORY_ANIM_TIME;
		if( t >= 1.0f )
		{
			ClearRecord( m_LeavingHistory );
		}
		else
		{
			const float eased = SmoothStep( t );
			const int y = widgetY + LerpInt( m_LeavingHistory.MoveFromY, m_LeavingHistory.MoveFromY + (float)GetRecordHeight( m_LeavingHistory ), eased );
			const int alpha = ScaleAlpha( 255, 1.0f - t );
			DrawRecord( m_LeavingHistory, widgetX, y, alpha );
		}
	}

	for( int i = iCurrentHistorySlot - 1; i >= 0; --i )
	{
		HIST_ITEM& item = rgAmmoHistory[i];
		const float moveT = ( flTime - item.MoveStartTime ) / PICKUP_HISTORY_ANIM_TIME;
		const float fadeIn = ( flTime - item.CreateTime ) / PICKUP_HISTORY_FADE_TIME;
		const int targetY = GetRecordTop( i );
		const int y = widgetY + LerpInt( item.MoveFromY, (float)targetY, SmoothStep( moveT ) );
		const int alpha = ScaleAlpha( 255, fadeIn );

		DrawRecord( item, widgetX, y, alpha );
	}

	return 1;
}
