/*
HudFont.cpp - engine callbacks for drawing classic HUD text with mainui fonts
*/
#include "extdll_menu.h"
#include "BaseMenu.h"
#include "Utils.h"
#include "font/FontManager.h"
#include "font/BaseFontBackend.h"

#if defined __ANDROID__ || defined CS16CLIENT
#define DEFAULT_HUD_MENUFONT "RobotoCondensed"
#define DEFAULT_HUD_WEIGHT   1000
#else
#define DEFAULT_HUD_MENUFONT "Trebuchet MS"
#define DEFAULT_HUD_WEIGHT   500
#endif

#define HUD_TRUETYPE_MIN_SIZE 4.0f
#define HUD_TRUETYPE_MAX_SIZE 96.0f

static int s_iHudFontTall;
static char s_szHudFontName[256];

static bool UIHudFontSharesMenuHandle( HFont font )
{
	return font && ( font == uiStatic.hDefaultFont
		|| font == uiStatic.hSmallFont
		|| font == uiStatic.hBigFont
		|| font == uiStatic.hConsoleFont
		|| font == uiStatic.hBoldFont
		|| font == uiStatic.hLightBlur
		|| font == uiStatic.hHeavyBlur );
}

static float UIHudClampedSize( void )
{
	float size = EngFuncs::GetCvarFloat( "hud_truetype_size" );
	float clamped = size;

	if( clamped < HUD_TRUETYPE_MIN_SIZE )
		clamped = HUD_TRUETYPE_MIN_SIZE;
	else if( clamped > HUD_TRUETYPE_MAX_SIZE )
		clamped = HUD_TRUETYPE_MAX_SIZE;

	if( size != clamped )
		EngFuncs::CvarSetValue( "hud_truetype_size", clamped );

	return clamped;
}

static bool UIEnsureHudFont( void )
{
	const char *fontName;
	float scale;
	float hudSize;
	int tall;

	if( !g_FontMgr )
		return false;

	fontName = uiMenuFont[0] ? uiMenuFont : DEFAULT_HUD_MENUFONT;
	scale = uiStatic.scaleY > 0.0f ? uiStatic.scaleY : 1.0f;
	hudSize = UIHudClampedSize();
	tall = (int)( hudSize * scale + 0.5f );
	if( tall < 1 )
		tall = 1;

	if( uiStatic.hHudFont > 0 && s_iHudFontTall == tall && !stricmp( s_szHudFontName, fontName ))
		return g_FontMgr->GetIFontFromHandle( uiStatic.hHudFont ) != NULL;

	if( uiStatic.hHudFont > 0 && !UIHudFontSharesMenuHandle( uiStatic.hHudFont ))
		g_FontMgr->DeleteFont( uiStatic.hHudFont );

	uiStatic.hHudFont = 0;
	s_iHudFontTall = 0;
	s_szHudFontName[0] = '\0';

	uiStatic.hHudFont = CFontBuilder( fontName, tall, DEFAULT_HUD_WEIGHT )
		.SetFlags( FONT_HUD )
		.Create();

	if( uiStatic.hHudFont <= 0 )
	{
		uiStatic.hHudFont = 0;
		return false;
	}

	s_iHudFontTall = tall;
	Q_strncpy( s_szHudFontName, fontName, sizeof( s_szHudFontName ));
	Con_DPrintf( "UI: HUD TrueType font initialized as %s %.1fpx (handle %i)\n", fontName, (float)tall, uiStatic.hHudFont );

	return true;
}

int UI_DrawHudCharacter( int x, int y, int ch, int r, int g, int b )
{
	CBaseFont *font;
	unsigned int color;

	if( !UIEnsureHudFont() )
		return 0;

	font = g_FontMgr->GetIFontFromHandle( uiStatic.hHudFont );
	if( !font )
		return 0;

	color = PackRGBA( r, g, b, 255 );
	return font->DrawCharacter( ch, Point( x, y ), font->GetTall(), color, false );
}

int UI_GetHudFontHeight( void )
{
	CBaseFont *font;

	if( !UIEnsureHudFont() )
		return 0;

	font = g_FontMgr->GetIFontFromHandle( uiStatic.hHudFont );
	if( !font )
		return 0;

	return font->GetHeight();
}

int UI_GetHudCharWidth( int ch )
{
	CBaseFont *font;
	int a, b, c;

	if( !UIEnsureHudFont() )
		return 0;

	font = g_FontMgr->GetIFontFromHandle( uiStatic.hHudFont );
	if( !font )
		return 0;

	font->GetCharABCWidths( ch, a, b, c );
	return a + b + c;
}
