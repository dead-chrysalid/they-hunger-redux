/*
stamina.cpp - smooth center-out stamina HUD
*/

#include "hud.h"
#include "cl_util.h"
#include "parsemsg.h"
#include "hud_text.h"
#include "hud_v6.h"
#include "pm_shared.h"

#include <math.h>

DECLARE_MESSAGE( m_Stamina, Stamina )

namespace
{
struct StaminaHudCvarDefinition
{
	const char *name;
	const char *defaultValue;
};

const StaminaHudCvarDefinition g_StaminaHudCvars[] =
{
	{ "hud_stamina_enabled", "1" },
	{ "hud_stamina_x_offset", "0" },
	{ "hud_stamina_bottom", "10" },
	{ "hud_stamina_width", "260" },
	{ "hud_stamina_thickness", "3" },
	{ "hud_stamina_smoothing", "14" },
	{ "hud_stamina_fade_response", "12" },
	{ "hud_stamina_low_threshold", "0.30" },
	{ "hud_stamina_color_red", "236" },
	{ "hud_stamina_color_green", "207" },
	{ "hud_stamina_color_blue", "135" },
	{ "hud_stamina_color_alpha", "230" },
	{ "hud_oxygen_color_red", "72" },
	{ "hud_oxygen_color_green", "176" },
	{ "hud_oxygen_color_blue", "255" },
	{ "hud_oxygen_color_alpha", "245" },
	{ "hud_stamina_background_red", "8" },
	{ "hud_stamina_background_green", "8" },
	{ "hud_stamina_background_blue", "10" },
	{ "hud_stamina_background_alpha", "150" },
	{ "hud_stamina_low_pulse_period", "0.85" },
	{ "hud_stamina_low_pulse_min_alpha", "105" },
	{ "hud_stamina_depleted_color_red", "225" },
	{ "hud_stamina_depleted_color_green", "28" },
	{ "hud_stamina_depleted_color_blue", "24" },
	{ "hud_stamina_depleted_pulse_period", "0.65" },
	{ "hud_stamina_depleted_alpha_min", "55" },
	{ "hud_stamina_depleted_alpha_max", "220" },
};

int StaminaCvarInt( const char *name, int fallback )
{
	return HudV6CvarInt( name, fallback, 0, 255 );
}

float StaminaPulse( float flTime, float flPeriod )
{
	const float flSafePeriod = Q_max( 0.05f, flPeriod );
	const float flPhase = flTime * ( 6.28318530718f / flSafePeriod );
	return 0.5f - 0.5f * cosf( flPhase );
}

int StaminaLerpByte( int from, int to, float amount )
{
	const int value = (int)( (float)from + (float)( to - from ) * amount + 0.5f );
	return Q_max( 0, Q_min( value, 255 ) );
}

void StaminaDrawSubpixelBar( int x, int y, int width, int height, float fraction,
	int red, int green, int blue, int alpha )
{
	const float fillWidth = (float)width * Q_max( 0.0f, Q_min( fraction, 1.0f ) );
	if( fillWidth <= 0.0001f )
		return;

	const float left = (float)x + ( (float)width - fillWidth ) * 0.5f;
	const float right = left + fillWidth;
	const int fullStart = Q_max( x, (int)ceilf( left - 0.0001f ) );
	const int fullEnd = Q_min( x + width, (int)floorf( right + 0.0001f ) );

	if( fullEnd > fullStart )
	{
		gEngfuncs.pfnFillRGBABlend( fullStart, y, fullEnd - fullStart, height,
			red, green, blue, alpha );
	}

	const int leftPixel = fullStart - 1;
	const float leftCoverage = (float)fullStart - left;
	if( leftPixel >= x && leftCoverage > 0.0001f )
	{
		gEngfuncs.pfnFillRGBABlend( leftPixel, y, 1, height, red, green, blue,
			Q_max( 0, Q_min( (int)( (float)alpha * leftCoverage + 0.5f ), 255 ) ) );
	}

	const int rightPixel = fullEnd;
	const float rightCoverage = right - (float)fullEnd;
	if( rightPixel < x + width && rightCoverage > 0.0001f )
	{
		gEngfuncs.pfnFillRGBABlend( rightPixel, y, 1, height, red, green, blue,
			Q_max( 0, Q_min( (int)( (float)alpha * rightCoverage + 0.5f ), 255 ) ) );
	}
}
}

int CHudStamina::Init( void )
{
	for( int i = 0; i < (int)( sizeof( g_StaminaHudCvars ) / sizeof( g_StaminaHudCvars[0] )); ++i )
		CVAR_CREATE( g_StaminaHudCvars[i].name, g_StaminaHudCvars[i].defaultValue, FCVAR_ARCHIVE );

	HOOK_MESSAGE( Stamina );
	m_iFlags = HUD_ACTIVE;
	Reset();
	gHUD.AddHudElem( this );
	return 1;
}

int CHudStamina::VidInit( void )
{
	m_flLastDrawTime = -1.0f;
	return 1;
}

void CHudStamina::Reset( void )
{
	m_flTargetFraction = 1.0f;
	m_flDisplayedFraction = 1.0f;
	m_flVisibility = 0.0f;
	m_flLastDrawTime = -1.0f;
	m_iOxygenMode = 0;
	m_iFlags |= HUD_ACTIVE;
}

int CHudStamina::MsgFunc_Stamina( const char *pszName, int iSize, void *pbuf )
{
	BEGIN_READ( pbuf, iSize );
	const int currentValue = READ_SHORT();
	const int maximumValue = READ_SHORT();
	const int oxygenMode = iSize >= 5 ? READ_BYTE() : 0;
	const int current = Q_max( 0, currentValue );
	const int maximum = Q_max( 1, maximumValue );
	m_flTargetFraction = Q_max( 0.0f, Q_min( (float)current / (float)maximum, 1.0f ) );
	m_iOxygenMode = oxygenMode; // 0 stamina, 1 oxygen, 2 knife stealth, 3 Scout sight, 4 Chainsaw Massacre
	m_iFlags |= HUD_ACTIVE;
	return 1;
}

int CHudStamina::Draw( float flTime )
{
	// stamina and oxygen are shown as screen effects, not a bar
	return 1;
	if( HudV6CvarFloat( "hud_stamina_enabled", 1.0f, 0.0f, 1.0f ) <= 0.0f )
		return 1;

	if( gHUD.m_fPlayerDead || gHUD.m_iIntermission || g_iUser1 != OBS_NONE ||
		( gHUD.m_iHideHUDDisplay & HIDEHUD_ALL ) )
		return 1;

	if( m_flLastDrawTime < 0.0f || flTime < m_flLastDrawTime )
	{
		m_flLastDrawTime = flTime;
	}
	else
	{
		const float flDelta = Q_min( Q_max( flTime - m_flLastDrawTime, 0.0f ), 0.1f );
		const float flResponse = HudV6CvarFloat( "hud_stamina_smoothing", 14.0f, 0.1f, 60.0f );
		const float flBlend = 1.0f - expf( -flResponse * flDelta );
		m_flDisplayedFraction += ( m_flTargetFraction - m_flDisplayedFraction ) * flBlend;
		if( fabsf( m_flDisplayedFraction - m_flTargetFraction ) < 0.0005f )
			m_flDisplayedFraction = m_flTargetFraction;

		const float flVisibilityTarget = ( m_iOxygenMode || m_flTargetFraction < 0.9995f ) ? 1.0f : 0.0f;
		const float flFadeResponse = HudV6CvarFloat(
			"hud_stamina_fade_response", 12.0f, 0.1f, 60.0f );
		const float flFadeBlend = 1.0f - expf( -flFadeResponse * flDelta );
		m_flVisibility += ( flVisibilityTarget - m_flVisibility ) * flFadeBlend;
		if( fabsf( m_flVisibility - flVisibilityTarget ) < 0.001f )
			m_flVisibility = flVisibilityTarget;
		m_flLastDrawTime = flTime;
	}

	if( m_flVisibility <= 0.001f )
		return 1;

	const int width = Q_max( 1, HudV6DesignValue( "hud_stamina_width", 260, 16, 2048 ) );
	const int thickness = Q_max( 1, HudV6DesignValue( "hud_stamina_thickness", 3, 1, 64 ) );
	const int bottom = HudV6DesignValue( "hud_stamina_bottom", 10, 0, 1024 );
	const int xOffset = HudV6DesignValue( "hud_stamina_x_offset", 0, -1024, 1024 );
	const int centerX = ScreenWidth / 2 + xOffset;
	const int x = centerX - width / 2;
	const int y = Q_max( 0, ScreenHeight - bottom - thickness );

	int backgroundRed = StaminaCvarInt( "hud_stamina_background_red", 8 );
	int backgroundGreen = StaminaCvarInt( "hud_stamina_background_green", 8 );
	int backgroundBlue = StaminaCvarInt( "hud_stamina_background_blue", 10 );
	int backgroundAlpha = StaminaCvarInt( "hud_stamina_background_alpha", 150 );

	if( m_flTargetFraction <= 0.0001f )
	{
		const float pulse = StaminaPulse( flTime,
			HudV6CvarFloat( "hud_stamina_depleted_pulse_period", 0.65f, 0.05f, 10.0f ) );
		backgroundRed = StaminaLerpByte( backgroundRed,
			StaminaCvarInt( "hud_stamina_depleted_color_red", 225 ), pulse );
		backgroundGreen = StaminaLerpByte( backgroundGreen,
			StaminaCvarInt( "hud_stamina_depleted_color_green", 28 ), pulse );
		backgroundBlue = StaminaLerpByte( backgroundBlue,
			StaminaCvarInt( "hud_stamina_depleted_color_blue", 24 ), pulse );
		backgroundAlpha = StaminaLerpByte(
			StaminaCvarInt( "hud_stamina_depleted_alpha_min", 55 ),
			StaminaCvarInt( "hud_stamina_depleted_alpha_max", 220 ), pulse );
	}
	backgroundAlpha = (int)( (float)backgroundAlpha * m_flVisibility + 0.5f );

	gEngfuncs.pfnFillRGBABlend( x, y, width, thickness,
		backgroundRed, backgroundGreen, backgroundBlue, backgroundAlpha );

	const float fraction = Q_max( 0.0f, Q_min( m_flDisplayedFraction, 1.0f ) );
	if( fraction > 0.0001f )
	{
		int foregroundAlpha = m_iOxygenMode
			? StaminaCvarInt( "hud_oxygen_color_alpha", 245 )
			: StaminaCvarInt( "hud_stamina_color_alpha", 230 );
		const float lowThreshold = HudV6CvarFloat( "hud_stamina_low_threshold", 0.30f, 0.0f, 1.0f );
		if( m_flTargetFraction > 0.0001f && fraction <= lowThreshold )
		{
			const float pulse = StaminaPulse( flTime,
				HudV6CvarFloat( "hud_stamina_low_pulse_period", 0.85f, 0.05f, 10.0f ) );
			foregroundAlpha = StaminaLerpByte(
				StaminaCvarInt( "hud_stamina_low_pulse_min_alpha", 105 ), foregroundAlpha, pulse );
		}
		foregroundAlpha = (int)( (float)foregroundAlpha * m_flVisibility + 0.5f );
		int foregroundRed = StaminaCvarInt( "hud_stamina_color_red", 236 );
		int foregroundGreen = StaminaCvarInt( "hud_stamina_color_green", 207 );
		int foregroundBlue = StaminaCvarInt( "hud_stamina_color_blue", 135 );
		if( m_iOxygenMode == 1 )
		{
			foregroundRed = StaminaCvarInt( "hud_oxygen_color_red", 72 );
			foregroundGreen = StaminaCvarInt( "hud_oxygen_color_green", 176 );
			foregroundBlue = StaminaCvarInt( "hud_oxygen_color_blue", 255 );
		}
		else if( m_iOxygenMode == 2 )
		{
			foregroundRed = 255;
			foregroundGreen = 220;
			foregroundBlue = 40;
		}
		else if( m_iOxygenMode == 3 || m_iOxygenMode == 4 )
		{
			foregroundRed = 255;
			foregroundGreen = 48;
			foregroundBlue = 40;
		}

		StaminaDrawSubpixelBar( x, y, width, thickness, fraction,
			foregroundRed, foregroundGreen, foregroundBlue,
			foregroundAlpha );
	}

	if( m_iOxygenMode )
	{
		const unsigned int style = HUD_TEXT_STYLE_SMALL;
		const char *label = m_iOxygenMode == 2 ? "STEALTH" :
			( m_iOxygenMode == 4 ? "MASSACRE" : ( m_iOxygenMode == 3 ? "SIGHT" : "O2" ) );
		const int labelWidth = HudTextAvailable( style )
			? HudTextMeasureString( style, label, NULL )
			: (int)strlen( label ) * gHUD.m_scrinfo.charWidths[(unsigned char)'O'];
		const int labelHeight = HudTextAvailable( style )
			? HudTextHeight( style )
			: gHUD.m_scrinfo.iCharHeight;
		const int labelX = centerX - labelWidth / 2;
		const int labelY = Q_max( 0, y - labelHeight - 3 );
		const int labelAlpha = (int)( 220.0f * m_flVisibility + 0.5f );
		if( HudTextAvailable( style ) )
			HudTextDrawString( style, labelX, labelY, ScreenWidth, label,
				( m_iOxygenMode == 3 || m_iOxygenMode == 4 ) ? 255 : ( m_iOxygenMode == 2 ? 255 : 120 ),
				( m_iOxygenMode == 3 || m_iOxygenMode == 4 ) ? 48 : ( m_iOxygenMode == 2 ? 220 : 200 ),
				( m_iOxygenMode == 3 || m_iOxygenMode == 4 ) ? 40 : ( m_iOxygenMode == 2 ? 40 : 255 ),
				labelAlpha, false );
		else
			DrawConsoleString( labelX, labelY, label );
	}

	return 1;
}
