/*
hud_text.cpp - semantic HUD text helpers over the API 10 character callbacks
*/
#include "hud.h"
#include "cl_util.h"
#include "hud_text.h"

static const unsigned char hudTextInlineColors[8][3] =
{
	{ 127, 127, 127 },
	{ 255,   0,   0 },
	{   0, 255,   0 },
	{ 255, 255,   0 },
	{   0,   0, 255 },
	{   0, 255, 255 },
	{ 255,   0, 255 },
	{ 240, 180,  24 }
};

static unsigned int HudTextStyle( unsigned int style )
{
	return style & HUD_TEXT_STYLE_MASK;
}

static void HudTextResetDecoder( unsigned int style )
{
	if( gEngfuncs.pfnVGUI2DrawCharacterAdditive )
		gEngfuncs.pfnVGUI2DrawCharacterAdditive( 0, 0, 0, 0, 0, 0, HudTextStyle( style ));
}

bool HudTextAvailable( unsigned int style )
{
	if( !gEngfuncs.pfnVGUI2DrawCharacterAdditive )
		return false;
	return gEngfuncs.pfnVGUI2DrawCharacterAdditive( 0, 0, 0, 0, 0, 0,
		HudTextStyle( style ) | HUD_TEXT_QUERY ) > 0;
}

int HudTextHeight( unsigned int style )
{
	if( !gEngfuncs.pfnVGUI2DrawCharacterAdditive )
		return 0;
	return gEngfuncs.pfnVGUI2DrawCharacterAdditive( 0, 0, 0, 0, 0, 0,
		HudTextStyle( style ) | HUD_TEXT_QUERY );
}

int HudTextCharWidth( unsigned int style, int ch )
{
	if( !HudTextAvailable( style ))
		return 0;
	HudTextResetDecoder( style );
	return gEngfuncs.pfnVGUI2DrawCharacterAdditive( 0, 0, ch, 0, 0, 0,
		HudTextStyle( style ) | HUD_TEXT_QUERY );
}

int HudTextMeasureString( unsigned int style, const char *text, int *height )
{
	int maxWidth = 0;
	int lineWidth = 0;
	int lines = 1;

	if( !HudTextAvailable( style ) || !text )
	{
		if( height )
			*height = 0;
		return 0;
	}

	HudTextResetDecoder( style );
	for( const unsigned char *p = (const unsigned char *)text; *p; ++p )
	{
		if( *p == '\n' )
		{
			maxWidth = Q_max( maxWidth, lineWidth );
			lineWidth = 0;
			lines++;
			HudTextResetDecoder( style );
			continue;
		}
		if( *p == '^' && p[1] >= '0' && p[1] <= '7' )
		{
			p++;
			continue;
		}
		lineWidth += gEngfuncs.pfnVGUI2DrawCharacterAdditive( 0, 0, *p, 0, 0, 0,
			HudTextStyle( style ) | HUD_TEXT_QUERY );
	}

	if( height )
		*height = lines * HudTextHeight( style );
	return Q_max( maxWidth, lineWidth );
}

int HudTextDrawCharacter( unsigned int style, int x, int y, int ch,
	int r, int g, int b, int alpha )
{
	if( !HudTextAvailable( style ))
		return 0;
	return gEngfuncs.pfnVGUI2DrawCharacterAdditive( x, y, ch, r, g, b,
		HUD_TEXT_REQUEST( HudTextStyle( style ), alpha ));
}

int HudTextDrawString( unsigned int style, int x, int y, int maxX, const char *text,
	int r, int g, int b, int alpha, bool inlineColors )
{
	const int startX = x;
	const int guardWidth = Q_max( 1, HudTextCharWidth( style, 'M' ));

	if( !HudTextAvailable( style ) || !text )
		return x;

	HudTextResetDecoder( style );
	for( const unsigned char *p = (const unsigned char *)text; *p && *p != '\n'; ++p )
	{
		if( inlineColors && *p == '^' && p[1] >= '0' && p[1] <= '7' )
		{
			const int color = p[1] - '0';
			r = hudTextInlineColors[color][0];
			g = hudTextInlineColors[color][1];
			b = hudTextInlineColors[color][2];
			p++;
			continue;
		}
		if( maxX > startX && x + guardWidth > maxX )
			break;
		x += gEngfuncs.pfnVGUI2DrawCharacterAdditive( x, y, *p, r, g, b,
			HUD_TEXT_REQUEST( HudTextStyle( style ), alpha ));
	}

	return x;
}

int HudTextDrawStringReverse( unsigned int style, int x, int y, int minX, const char *text,
	int r, int g, int b, int alpha, bool inlineColors )
{
	x -= HudTextMeasureString( style, text, NULL );
	if( x < minX )
		x = minX;
	HudTextDrawString( style, x, y, gHUD.m_scrinfo.iWidth, text, r, g, b, alpha, inlineColors );
	return x;
}
