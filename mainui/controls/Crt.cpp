/*
Crt.cpp -- old-TV look for the menus (see Crt.h)
*/
#include "extdll_menu.h"
#include "BaseMenu.h"
#include "Utils.h"
#include "Crt.h"

#include <math.h>
#include <stdio.h>

static float CrtStrength( void )
{
	const float s = EngFuncs::GetCvarFloat( "hud_crt" );
	// the cvar is created by the client; before that the look is on
	return EngFuncs::GetCvarString( "hud_crt" )[0] ? bound( 0.0f, s, 2.0f ) : 1.0f;
}

// Shapes share the text raster (engine cvar hud_text_lines): rectangles snap to
// whole "TV pixels" so rules, arrows and bars have the same coarse edge.
int CrtPixel( void )
{
	const float lines = EngFuncs::GetCvarFloat( "hud_text_lines" );
	if( lines < 120.0f || ScreenHeight <= 0 )
		return 1;
	return Q_max( 1, (int)( ScreenHeight / lines + 0.5f ));
}

static int CrtSnap( int v, int k ) { return v >= 0 ? v / k * k : -(( -v + k - 1 ) / k * k ); }

void CrtFillRect( int x, int y, int w, int h, unsigned int color )
{
	const int k = CrtPixel();
	const int x0 = CrtSnap( x, k ), y0 = CrtSnap( y, k );
	const int x1 = Q_max( x0 + k, CrtSnap( x + w + k / 2, k )), y1 = Q_max( y0 + k, CrtSnap( y + h + k / 2, k ));
	UI_FillRect( x0, y0, x1 - x0, y1 - y0, color );
}

static float CrtHash( float x )
{
	const float s = sinf( x * 12.9898f ) * 43758.5453f;
	return s - floorf( s );
}

static float CrtSeconds( void )
{
	return uiStatic.realTime * 0.001f;
}

int CrtString( HFont font, Point pos, Size size, const char *text, unsigned int color,
	int charH, uint justify, uint flags )
{
	if( !text || !*text )
		return 0;
	const float s = CrtStrength();
	int r, g, b, a;
	UnpackRGBA( r, g, b, a, color );
	const float t = CrtSeconds();
	const float flicker = 1.0f - s * ( 0.03f * ( 0.5f + 0.5f * sinf( t * 45.9f )) + ( CrtHash( floorf( t * 12.0f )) > 0.97f ? 0.07f : 0.0f ));
	a = (int)( a * flicker );
	if( s > 0.0f )
	{
		const int o = Q_max( 1, (int)( 1.6f * uiStatic.scaleY * s + 0.5f ));
		const int fa = (int)( a * 0.55f );
		flags &= ~ETF_SHADOW;
		UI_DrawString( font, Point( pos.x - o, pos.y ), size, text, PackRGBA( r, 20, 10, fa ), charH, justify, flags | ETF_FORCECOL | ETF_ADDITIVE );
		UI_DrawString( font, Point( pos.x + o, pos.y ), size, text, PackRGBA( 10, 40, b, fa ), charH, justify, flags | ETF_FORCECOL | ETF_ADDITIVE );
	}
	return UI_DrawString( font, pos, size, text, PackRGBA( r, g, b, a ), charH, justify, flags | ETF_FORCECOL );
}

void CrtTriangle( int cx, int cy, int size, int direction, unsigned int color, bool filled )
{
	// rows (or columns) of whole TV pixels from base to tip
	const int k = CrtPixel();
	const int half = size / 2;
	const int depth = Q_max( 2 * k, size * 6 / 10 );
	const int line = Q_max( k, CrtSnap( (int)( 2.0f * uiStatic.scaleY ), k ));
	cx = CrtSnap( cx, k ); cy = CrtSnap( cy, k );
	for( int i = 0; i <= depth; i += k )
	{
		const int span = CrtSnap( half * ( depth - i ) / depth, k );
		const bool edge = filled || i == 0 || i >= depth - line;
		switch( direction )
		{
		case CRT_TRI_UP:
		case CRT_TRI_DOWN:
		{
			const int y = CrtSnap( direction == CRT_TRI_UP ? cy + depth / 2 - i : cy - depth / 2 + i, k );
			if( edge )
				UI_FillRect( cx - span, y, span * 2 + k, k, color );
			else
			{
				UI_FillRect( cx - span, y, line, k, color );
				UI_FillRect( cx + span + k - line, y, line, k, color );
			}
			break;
		}
		default:
		{
			const int x = CrtSnap( direction == CRT_TRI_LEFT ? cx + depth / 2 - i : cx - depth / 2 + i, k );
			if( edge )
				UI_FillRect( x, cy - span, k, span * 2 + k, color );
			else
			{
				UI_FillRect( x, cy - span, k, line, color );
				UI_FillRect( x, cy + span + k - line, k, line, color );
			}
			break;
		}
		}
	}
}

void CrtSegmentBar( int x, int y, int w, int h, int segments, float fraction, unsigned int color )
{
	// a TV volume bar: lit blocks up to the value, dim blocks after it
	if( w <= 0 || h <= 0 )
		return;
	segments = Q_max( 1, segments );
	const int k = CrtPixel();
	int gap = Q_max( 1, Q_min( k, (int)( 3.0f * uiStatic.scaleX ) ) );
	// Shrink segment count if the bar is narrow so segments never overflow x + w
	while( segments > 4 && ( w - gap * ( segments - 1 ) ) / segments < Q_max( 2, k ) )
		segments -= 2;
	if( ( w - gap * ( segments - 1 ) ) / segments < 1 )
		gap = 1;
	const int cell = Q_max( 1, ( w - gap * ( segments - 1 ) ) / segments );
	const int usedW = segments * cell + ( segments - 1 ) * gap;
	const int startX = x + Q_max( 0, ( w - usedW ) / 2 );
	const int lit = (int)( fraction * segments + 0.5f );
	int r, g, b, a;
	UnpackRGBA( r, g, b, a, color );
	for( int i = 0; i < segments; ++i )
	{
		const int sx = startX + i * ( cell + gap );
		if( sx + cell > x + w )
			break;
		if( i < lit )
			UI_FillRect( sx, y, cell, h, color );
		else
			UI_FillRect( sx, y + h / 3, cell, h - h / 3, PackRGBA( r, g, b, a / 5 ) );
	}
}

void CrtStatic( float strength )
{
	const float s = CrtStrength() * strength;
	if( s <= 0.0f )
		return;
	const float t = CrtSeconds();
	const int frame = (int)( t * 24.0f );
	const int dot = Q_max( 2, (int)( 2.0f * uiStatic.scaleY ));
	const int count = 700;
	for( int i = 0; i < count; ++i )
	{
		const float hx = CrtHash( i * 3.17f + frame * 1.31f );
		const float hy = CrtHash( i * 7.71f + frame * 0.73f );
		const float hv = CrtHash( i * 1.93f + frame * 2.11f );
		const int v = 120 + (int)( hv * 135 );
		UI_FillRect( (int)( hx * ScreenWidth ), (int)( hy * ScreenHeight ), dot * ( 1 + ( i & 3 )), dot,
			PackRGBA( v, v, v, (int)( 255 * s * ( 0.05f + 0.10f * hv ))));
	}
}

void CrtOverlay( void )
{
	const float s = CrtStrength();
	if( s <= 0.0f )
		return;
	const float t = CrtSeconds();
	// scanlines, crawling slowly
	const int period = Q_max( 2, (int)( 3.0f * uiStatic.scaleY + 0.5f ));
	const int phase = (int)( t * 18.0f ) % period;
	const unsigned int line = PackRGBA( 0, 0, 0, (int)( 60 * Q_min( 1.0f, s )));
	for( int y = phase; y < ScreenHeight; y += period )
		UI_FillRect( 0, y, ScreenWidth, 1, line );
	// (the tracking band is the renderer's job now: EfVhs.comp)
	// vignette
	const int steps = 16;
	const int depthX = ScreenWidth / 7, depthY = ScreenHeight / 6;
	for( int i = 0; i < steps; ++i )
	{
		const float k = 1.0f - (float)i / steps;
		const unsigned int c = PackRGBA( 0, 0, 0, bound( 0, (int)( 255 * s * k * k / steps * 2.6f ), 255 ));
		const int bx = depthX * i / steps, byy = depthY * i / steps;
		const int sx = Q_max( 1, depthX / steps ), sy = Q_max( 1, depthY / steps );
		UI_FillRect( bx, 0, sx, ScreenHeight, c );
		UI_FillRect( ScreenWidth - bx - sx, 0, sx, ScreenHeight, c );
		UI_FillRect( 0, byy, ScreenWidth, sy, c );
		UI_FillRect( 0, ScreenHeight - byy - sy, ScreenWidth, sy, c );
	}
}

void CrtVcrOsd( bool paused )
{
	HFont font = uiStatic.hMenuFont ? uiStatic.hMenuFont : uiStatic.hBigFont;
	const int ch = (int)( 34 * uiStatic.scaleY );
	const int margin = (int)( 44 * uiStatic.scaleY );
	const int h = (int)( 40 * uiStatic.scaleY );
	const float t = CrtSeconds();
	const bool blink = fmodf( t, 1.0f ) < 0.6f;
	const int icon = (int)( 26 * uiStatic.scaleY );
	if( paused )
	{
		// PAUSE with two bars, top left, blinking like a real deck
		if( blink )
		{
			const int bw = Q_max( 3, icon / 3 );
			CrtFillRect( margin, margin + ( h - icon ) / 2, bw, icon, CRT_COL_WHITE );
			CrtFillRect( margin + bw * 2, margin + ( h - icon ) / 2, bw, icon, CRT_COL_WHITE );
		}
		CrtString( font, Point( margin + icon + (int)( 16 * uiStatic.scaleX ), margin ), Size( ScreenWidth / 2, h ),
			"PAUSE", CRT_COL_WHITE, ch, QM_LEFT );
	}
	else
	{
		CrtString( font, Point( ScreenWidth / 2, margin ), Size( ScreenWidth / 2 - margin - icon - (int)( 16 * uiStatic.scaleX ), h ),
			"PLAY", CRT_COL_WHITE, ch, QM_RIGHT );
		CrtTriangle( ScreenWidth - margin - icon / 2, margin + h / 2, icon, CRT_TRI_RIGHT, CRT_COL_WHITE, true );
	}
	// tape counter, bottom right
	const int seconds = (int)t;
	char counter[32];
	snprintf( counter, sizeof( counter ), "SP  %d:%02d:%02d", seconds / 3600, ( seconds / 60 ) % 60, seconds % 60 );
	CrtString( font, Point( ScreenWidth / 2, ScreenHeight - margin - h ), Size( ScreenWidth / 2 - margin, h ),
		counter, CRT_COL_DIM, ch, QM_RIGHT );
}
